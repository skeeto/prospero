// inbox: messages from outside come to the agent that asked for them
//
// It offers the tool inbox {stop?}. Once an agent calls it, all that is
// published to an ntfy topic (https://ntfy.sh, or a server of your own)
// comes to that session as a notice, which starts a turn if the session
// is idle (within [tools] auto_resume), also when it isn't open. That
// may be a message from your phone, a line that a build elsewhere posts
// once it's done (curl -d done https://ntfy.sh/TOPIC), or mail, which
// ntfy.sh publishes when it's sent to ntfy-TOPIC@ntfy.sh. They come to
// one session at a time, the last that asked, until it stops them or is
// deleted.
//
// The waiting is prospero_service's, which Prospero calls again and
// again: each call subscribes to the topic, and tells the session of
// what comes until the call's time is up. The tool runs in an instance
// of its own, so the two share files, in the plugin's folder:
//
//     session   the id of the session that has the messages
//     seen      when the last message told was sent, in seconds since
//               1970, and the ids of those told since that second began
//
// Each call asks ntfy for all since seen, so nothing is lost between two
// calls, nor while Prospero isn't running, as long as ntfy keeps it (12
// hours, by default). A message is noted there once it's told, so one may
// be told twice, if the call ends in between, but none is left out. Only
// one that was scheduled may be: ntfy publishes it a few seconds late,
// with the time it was due, so if that's between two calls, and a later
// message was told already, it isn't asked for.
//
// Whoever knows the topic can write to your agent. It's told that such
// text comes from outside (PROSPERO_OUTSIDE), which helps, and is no
// protection. So make the topic hard to guess, mind what that session
// may do without asking, and don't use the ntfy plugin's topic, or its
// news of each turn's end would start another turn. Settings:
//
//     [plugin inbox]
//     hosts         = ntfy.sh
//     setting.topic = prospero-SOMETHING-HARD-TO-GUESS
//
// or, for a server of your own that needs an access token:
//
//     [plugin inbox]
//     hosts          = ntfy.example.com
//     setting.server = https://ntfy.example.com
//     setting.topic  = prospero-inbox
//     setting.token  = env:NTFY_TOKEN
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o inbox.wasm inbox.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero_util.h"

prospero_manifest("inbox.json");

enum {
    PAUSE_MS     = 60000,    // until it looks again, with nobody to tell now
    REOPEN_MS    = 5000,     // until it subscribes again, after ntfy ended it
    CLOCK_SLACK  = 10,       // seconds this clock may be ahead of ntfy's
    LINE_LIMIT   = 1 << 16,  // a message's bytes, as JSON
    NOTICE_LIMIT = 1 << 14,  // Prospero's limit on a notice's bytes
    ERROR_CUT    = 512,      // an error response's bytes shown
};


// Settings

static Arena perm;  // conf's strings, for the life of the instance
static struct {
    Str url;        // the topic's, as SERVER/TOPIC
    b32 hastoken;
} conf;

// Whether s is an ntfy topic: 1 to 64 letters, digits, - and _.
static b32 topicword(Str s)
{
    if (!s.len || s.len>64) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
              c=='-' || c=='_')) {
            return 0;
        }
    }
    return 1;
}

int prospero_init(int len)
{
    (void)len;  // read in place (INPUT)
    perm = newarena();
    Str server = jsontext(&perm, INPUT, S("/config/server"));
    for (; server.len && server.data[server.len-1]=='/'; server.len--) {}
    server = server.len ? server : S("https://ntfy.sh");
    if (server.len>200 ||
            (!startswith(server, S("https://")) && !startswith(server, S("http://")))) {
        return reply(S("setting.server must be an ntfy server's address, "
                       "as https://ntfy.sh"), 1);
    }
    Str topic = jsontext(&perm, INPUT, S("/config/topic"));
    if (!topicword(topic)) {
        return reply(S("setting.topic must be an ntfy topic: 1 to 64 letters, "
                       "digits, - and _"), 1);
    }
    Out url = newout(&perm);
    print(&url, server);
    printu8(&url, '/');
    print(&url, topic);
    conf.url      = outstr(&url);
    conf.hastoken = hassecret(perm, S("token"));
    return 0;
}


// What the tool and the service share

// Replace the file name with s. Returns 0 or an error.
static i32 put(Str name, Str s)
{
    return prospero_fs_write((char *)name.data, (i32)name.len, s.data, (i32)s.len,
                             PROSPERO_REPLACE);
}

// Whether f couldn't be read, though it may be there.
static b32 failed(File f)
{
    return f.err && f.err!=PROSPERO_ENOTFOUND;
}

// Seconds since 1970, a little early, in case ntfy's clock is behind.
static i64 now(void)
{
    return prospero_time()/1000000000 - CLOCK_SLACK;
}

// What the file seen has at first: only what is sent from now on is told.
static Str fromnow(Arena *a)
{
    Out o = newout(a);
    printi64(&o, now());
    return outstr(&o);
}


// The tool: who has the messages

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    Str   sid     = jsontext(&scratch, INPUT, S("/sid"));
    File  session = fsread(&scratch, S("session"));
    File  seen    = fsread(&scratch, S("seen"));
    Str   had     = session.text;
    if (!sid.len) {
        return reply(S("inbox: no session for the messages to come to"), 1);
    } else if (failed(session) || failed(seen)) {
        return reply(S("inbox: couldn't read the files in the plugin's folder"), 1);
    } else if (jsonbool(scratch, INPUT, S("/input/stop"), 0)) {
        if (equals(had, sid) && prospero_fs_remove(prospero_lit("session"))) {
            return reply(S("inbox: they still come to this session, as a file in the "
                           "plugin's folder couldn't be removed"), 1);
        }
        return reply(S("No messages come to this session."), 0);
    } else if (jsontext(&scratch, INPUT, S("/parent")).len) {
        return reply(S("inbox: not for a subagent, whose session ends with its report. "
                       "Say in yours that the agent you work for should call it."), 1);
    }

    // Which Prospero calls the service: no other can reach a session that
    // is open in this one
    Str by = jsontext(&scratch, INPUT, S("/service"));
    if (!by.len) {
        return reply(S("inbox: this Prospero is too old for it, as it calls no plugin's "
                       "service: no message would come"), 1);
    }

    // Those from now on, unless a session has them: then those that it
    // wasn't told of yet come to this one
    b32 again = seen.text.len && (had.len || parseint(cut(seen.text, ' ').head, 0)>=now());
    if ((!again && put(S("seen"), fromnow(&scratch))) || put(S("session"), sid)) {
        return reply(S("inbox: couldn't write to the plugin's folder"), 1);
    }

    Out o = newout(&scratch);
    print(&o, S("What is published to "));
    print(&o, conf.url);
    print(&o, had.len && !equals(had, sid) ?
              S(" comes to this session now, no longer to another. ") :
              S(" comes to this session from now on. "));
    print(&o, equals(by, S("here")) ?
              S("Each message is a notice, which starts a new turn if yours has "
                "ended: if there is nothing else to do, end your turn now.") :
              equals(by, S("elsewhere")) ?
              S("But none can while it's open here, as another Prospero on this "
                "computer waits for them: tell the user that they come once that "
                "one has quit, or this session is closed here.") :
              S("But none can during this run: they come once it's over, for as "
                "long as Prospero is open, its window or a host."));
    return reply(outstr(&o), 0);
}


// The service: the topic's messages, to the session that has them

// Tell the session of a message, as ntfy sent it. Returns 0, or an error
// of prospero_notify's.
static i32 tell(Arena scratch, Str sid, Str message)
{
    Str title = jsontext(&scratch, message, S("/title"));
    Str body  = jsontext(&scratch, message, S("/message"));
    Str file  = jsontext(&scratch, message, S("/attachment/url"));
    Out o     = newout(&scratch);
    if (title.len) {
        print(&o, title);
        print(&o, S("\n\n"));
    }
    print(&o, body);
    if (file.len) {
        print(&o, S("\n\nAttached: "));
        print(&o, file);
    }
    Str text = cututf8(outstr(&o), NOTICE_LIMIT);
    return prospero_notify((char *)sid.data, (i32)sid.len, text.data, (i32)text.len,
                           PROSPERO_WAKE|PROSPERO_OUTSIDE);
}

// A line of the stream, an event: a message, or another, such as the
// keepalive that comes every 45 seconds. Returns 0 to read on, else what
// the service's call returns.
static i32 online(Arena scratch, Str line)
{
    static b32 refused;  // said so in the log
    if (!equals(jsontext(&scratch, line, S("/event")), S("message"))) {
        return 0;
    }

    // Both read anew, as the tool may have written them since the last.
    // Those since the second of the last one told include it, and any
    // others told then
    Str  id      = jsontext(&scratch, line, S("/id"));
    i64  sent    = jsonint(scratch, line, S("/time"), 0);
    File seen    = fsread(&scratch, S("seen"));
    File session = fsread(&scratch, S("session"));
    Cut  last    = cut(seen.text, ' ');
    if (seen.err || failed(session)) {
        return seen.err ? seen.err : session.err;
    } else if (contains(last.tail, id)) {
        return 0;
    }

    Str sid = session.text;
    i32 r   = sid.len ? tell(scratch, sid, line) : PROSPERO_ENOTFOUND;
    if (r == PROSPERO_ENOTFOUND) {
        return PAUSE_MS;  // it stopped them, or was deleted
    } else if (r==PROSPERO_EDENIED || r==PROSPERO_ELIMIT) {
        if (!refused) {
            logstr(PROSPERO_WARN, S("a message waits, as its session can't be told now: "
                                    "it's archived, in the Trash or open in another "
                                    "Prospero, has 8 notices to read, or is too long "
                                    "to take more"));
        }
        refused = 1;
        return PAUSE_MS;
    } else if (r<0 && r!=PROSPERO_EINVAL) {  // as for one without text
        return r;
    }
    refused = 0;

    // Noted now, not once the call's time is up, as it can write nothing
    // then. One sent before the last, but late to come, keeps its time.
    Out o = newout(&scratch);
    if (sent > parseint(last.head, 0)) {
        printi64(&o, sent);
    } else {
        print(&o, seen.text);
    }
    printu8(&o, ' ');
    print(&o, id);
    return put(S("seen"), outstr(&o));
}

// Subscribe to the topic, for what came since the last message told.
// Returns a handle, or an error, the reply saying why.
static i32 subscribe(Arena scratch)
{
    // Written back as it is: were a message told that can't be noted, each
    // call would tell it again
    File seen = fsread(&scratch, S("seen"));
    Str  last = seen.text.len ? seen.text : fromnow(&scratch);
    i32  err  = failed(seen) ? seen.err : put(S("seen"), last);
    if (err) {
        return reply(S("the file seen in the plugin's folder can't be read and written"), err);
    }

    Out u = newout(&scratch);
    print(&u, conf.url);
    print(&u, S("/json?since="));
    printi64(&u, parseint(cut(last, ' ').head, now()));

    Out q = newout(&scratch);
    print(&q, S("{\"url\": "));
    printjson(&q, outstr(&u));
    print(&q, conf.hastoken ? S(", \"headers\": {\"authorization\": \"Bearer {{token}}\"}}") :
                              S("}"));
    i32 h = prospero_http_open(q.data, (i32)q.len, 0, 0);
    if (h == PROSPERO_EDENIED) {
        return reply(S("the request was refused: grant the server's host in hosts, in this "
                       "plugin's [plugin] section, unless the log gives another reason"), h);
    } else if (h < 0) {
        return h;  // the log says why
    }

    Str status = jsonraw(&scratch, httphead(&scratch, h), S("/status"));
    if (!equals(status, S("200"))) {
        Out o = newout(&scratch);
        print(&o, S("ntfy answered "));
        print(&o, status.len ? status : S("nothing"));
        Str body = status.len ? trim(httpread(&scratch, h)) : status;
        if (body.len) {
            print(&o, S(": "));
            print(&o, cututf8(body, ERROR_CUT));
        }
        return reply(outstr(&o), PROSPERO_EIO);
    }
    return h;
}

int prospero_service(int len)
{
    (void)len;  // nothing in it
    Arena scratch = perm;
    File  session = fsread(&scratch, S("session"));
    if (failed(session)) {
        return session.err;
    } else if (!session.text.len) {
        // A call of the tool ends the pause, but not in another Prospero
        return PAUSE_MS;
    }
    i32 h = subscribe(scratch);
    if (h < 0) {
        return h;
    }

    Str buf = {allocbytes(&scratch, LINE_LIMIT), 0};
    for (;;) {
        i32 n = prospero_http_read(h, buf.data+buf.len, (i32)(LINE_LIMIT-buf.len));
        if (n <= 0) {
            return n ? n : REOPEN_MS;  // as when the call's time is up
        }
        buf.len += n;
        Str rest = buf;
        for (Cut c = cut(rest, '\n'); c.ok; c = cut(rest, '\n')) {
            i32 r = online(scratch, c.head);
            if (r) {
                return r;
            }
            rest = c.tail;
        }
        if (rest.len == LINE_LIMIT) {
            logstr(PROSPERO_WARN, S("a message too long to tell was left out"));
            rest.len = 0;  // what's left of its line is no event
        }
        if (rest.len) __builtin_memmove(buf.data, rest.data, (uz)rest.len);
        buf.len = rest.len;
    }
}
