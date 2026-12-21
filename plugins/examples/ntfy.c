// ntfy: notifications through ntfy when a session needs you
//
// An observer: when a session asks you something (a permission, its
// plan, a question) or ends its turn, it publishes a notification to an
// ntfy topic (https://ntfy.sh, or a server of your own), which ntfy's
// phone and desktop apps show. An ask that nobody can answer, as in a
// session nobody attends, is refused at once and notifies nothing.
//
// It learns sessions' names, and which are subagents, from their
// records as they come: a session's first record, when it's made, names
// its folder, and a title record its title. So a session made before
// the plugin loaded goes as "Prospero" until it's titled again, and is
// taken for one of yours even if it's a subagent's. Settings:
//
//     [plugin ntfy]
//     hosts         = ntfy.sh
//     setting.topic = prospero-SOMETHING-HARD-TO-GUESS
//
// or, for a server of your own that needs an access token:
//
//     [plugin ntfy]
//     hosts          = ntfy.example.com
//     setting.server = https://ntfy.example.com
//     setting.topic  = prospero
//     setting.token  = env:NTFY_TOKEN
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o ntfy.wasm ntfy.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero_util.h"

prospero_manifest("ntfy.json");

enum {
    SESSIONS_MAX = 256,       // sessions remembered, the least recent forgotten
    SID_MAX      = 64,        // a session id's bytes
    NAME_MAX     = 120,       // a session's name's bytes, as shown
    DETAIL_MAX   = 400,       // an ask's detail's bytes, as shown
    ERROR_MAX    = 1 << 10,   // an error response's bytes logged
    TIMEOUT_MS   = 10000,     // a notification's request
};


// Strings

// The last part of a path, either separator.
static Str basename(Str s)
{
    for (; s.len && (s.data[s.len-1]=='/' || s.data[s.len-1]=='\\'); s.len--) {}
    iz i = s.len;
    for (; i && s.data[i-1]!='/' && s.data[i-1]!='\\'; i--) {}
    return cuthead(s, i);
}

// A setting's bool, as Prospero's own are written, else dflt.
static b32 parsebool(Str s, b32 dflt)
{
    static Str yes[] = {STR("true"), STR("yes"), STR("on"), STR("1")};
    static Str no[]  = {STR("false"), STR("no"), STR("off"), STR("0")};
    for (iz i = 0; i < countof(yes); i++) {
        if (equals(s, yes[i])) return 1;
        if (equals(s, no[i]))  return 0;
    }
    return dflt;
}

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

// s, at most max bytes of it, with an ellipsis if cut.
static void printcut(Out *o, Str s, iz max)
{
    Str head = cututf8(s, max);
    print(o, head);
    if (head.len < s.len) {
        print(o, S("\xe2\x80\xa6"));
    }
}


// Settings

static Arena perm;  // conf's strings, for the life of the instance
static struct {
    Str server;     // without a trailing /
    Str topic;
    b32 hastoken;
    b32 turns;
    b32 subagents;
} conf;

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
    conf.server    = server;
    conf.topic     = topic;
    conf.turns     = parsebool(jsontext(&perm, INPUT, S("/config/turns")), 1);
    conf.subagents = parsebool(jsontext(&perm, INPUT, S("/config/subagents")), 0);
    conf.hastoken  = hassecret(perm, S("token"));
    return 0;
}


// Sessions, as their records describe them

typedef struct {
    u8  sid[SID_MAX];
    i32 sidlen;
    u8  name[NAME_MAX];
    i32 namelen;
    b32 sub;    // a subagent's
    i64 used;   // when its last record came, in records
} Session;

static Session sessions[SESSIONS_MAX];
static i64     nrecords;

// The session sid, made if new (forgetting the one whose last record is
// the oldest), or null if its id is too long to keep.
static Session *session(Str sid)
{
    if (!sid.len || sid.len>SID_MAX) {
        return 0;
    }
    Session *s = sessions;
    for (i32 i = 0; i < SESSIONS_MAX; i++) {
        Session *c = sessions + i;
        if (c->sidlen && equals((Str){c->sid, c->sidlen}, sid)) {
            c->used = ++nrecords;
            return c;
        } else if (c->used < s->used) {
            s = c;  // free, or the least recent so far
        }
    }
    __builtin_memset(s, 0, sizeof(*s));
    s->used = ++nrecords;
    __builtin_memcpy(s->sid, sid.data, (uz)sid.len);
    s->sidlen = (i32)sid.len;
    return s;
}

static void setname(Session *s, Str name)
{
    name = cututf8(name, NAME_MAX);
    if (name.len) __builtin_memcpy(s->name, name.data, (uz)name.len);
    s->namelen = (i32)name.len;
}


// Publishing

// Publish one notification, through ntfy's JSON API. Failures go to
// the log: a record reports what has happened, so there's no one else
// to tell.
static void publish(Arena scratch, Str title, Str message, i32 priority, Str tag)
{
    Out u = newout(&scratch, conf.server.len + 2);
    print(&u, conf.server);
    printu8(&u, '/');

    Out q = newout(&scratch, 512 + 6*u.len);
    print(&q, S("{\"method\": \"POST\", \"url\": "));
    printjson(&q, outstr(&u));
    print(&q, S(", \"headers\": {\"content-type\": \"application/json\""));
    if (conf.hastoken) {
        print(&q, S(", \"authorization\": \"Bearer {{token}}\""));
    }
    print(&q, S("}, \"timeout\": "));
    printi64(&q, TIMEOUT_MS);
    printu8(&q, '}');

    Out b = newout(&scratch, 256 + 6*(title.len + message.len + conf.topic.len));
    print(&b, S("{\"topic\": "));
    printjson(&b, conf.topic);
    print(&b, S(", \"title\": "));
    printjson(&b, title);
    print(&b, S(", \"message\": "));
    printjson(&b, message);
    print(&b, S(", \"priority\": "));
    printi64(&b, priority);
    print(&b, S(", \"tags\": ["));
    printjson(&b, tag);
    print(&b, S("]}"));

    i32 h = prospero_http_open(q.data, (i32)q.len, b.data, (i32)b.len);
    if (h == PROSPERO_EDENIED) {
        Out o = newout(&scratch, 256 + conf.server.len);
        print(&o, S("the request to "));
        print(&o, conf.server);
        print(&o, S(" was refused: grant its host in hosts, in this plugin's "
                    "[plugin] section, unless the line above gives another reason"));
        logstr(PROSPERO_ERROR, outstr(&o));
        return;
    } else if (h < 0) {
        logstr(PROSPERO_WARN, S("the notification wasn't sent (the line above says why)"));
        return;
    }

    Str status = jsonraw(&scratch, httphead(&scratch, h), S("/status"));
    if (!equals(status, S("200"))) {
        Out o = newout(&scratch, 64 + ERROR_MAX);
        print(&o, S("ntfy answered "));
        print(&o, status.len ? status : S("nothing"));
        Str body = status.len ? httpread(&scratch, h, ERROR_MAX) : status;
        if (body.len) {
            print(&o, S(": "));
            print(&o, cututf8(body, ERROR_MAX/2));
        }
        logstr(PROSPERO_WARN, outstr(&o));
    }
    prospero_http_close(h);
}

// The notification for an ask, which waits for you, unless it doesn't:
// one that nobody can answer, as in a session nobody attends, is due as
// it's made, and refused.
static void onask(Arena scratch, Str rec, Str name)
{
    i64 ts       = jsonint(scratch, rec, S("/ts"), 0);
    i64 deadline = jsonint(scratch, rec, S("/deadline"), 0);
    if (deadline && deadline<=ts) {
        return;
    }
    Str kind   = jsontext(&scratch, rec, S("/kind"));
    Str detail = jsontext(&scratch, rec, S("/detail"));
    Str tool   = jsontext(&scratch, rec, S("/tool"));
    Str what   = S("Needs your OK");
    Str tag    = S("raising_hand");
    if (equals(kind, S("plan"))) {
        what = S("Has a plan for you to review");
        tag  = S("memo");
    } else if (equals(kind, S("plan.enter"))) {
        what = S("Asks to plan before it changes anything");
        tag  = S("memo");
    } else if (equals(kind, S("question"))) {
        what = S("Has a question for you");
        tag  = S("question");
    }
    Out m = newout(&scratch, 256 + DETAIL_MAX);
    print(&m, what);
    if (detail.len || tool.len) {
        print(&m, S(": "));
        printcut(&m, detail.len ? detail : tool, DETAIL_MAX);
    }
    publish(scratch, name, outstr(&m), 4, tag);
}

// The notification for a turn's end, unless it isn't one you'd wait
// for: one you stopped (paused, too, when Prospero quits), an aside, or
// one the engine goes on from by itself (resume). A turn that a message
// you queued follows still notifies: its record doesn't say so.
static void onturnend(Arena scratch, Str rec, Str name)
{
    Str why    = jsontext(&scratch, rec, S("/why"));
    Str err    = jsontext(&scratch, rec, S("/err"));
    Str resume = jsonraw(&scratch, rec, S("/resume"));
    if (!conf.turns || equals(why, S("cancel")) || equals(why, S("paused")) ||
            equals(why, S("side")) || equals(resume, S("1"))) {
        return;
    }
    if (equals(why, S("done"))) {
        publish(scratch, name, S("Finished its turn"), 3, S("white_check_mark"));
        return;
    }
    Out m = newout(&scratch, 256 + DETAIL_MAX);
    print(&m, S("Its turn ended: "));
    printcut(&m, err.len ? err : why, DETAIL_MAX);
    publish(scratch, name, outstr(&m), 4, S("warning"));
}

int prospero_on_record(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;

    Str dropped = jsonraw(&scratch, INPUT, S("/dropped"));
    if (dropped.len && !equals(dropped, S("0"))) {
        Out o = newout(&scratch, 64);
        print(&o, S("records dropped, their notifications with them: "));
        print(&o, dropped);
        logstr(PROSPERO_WARN, outstr(&o));
    }

    Str      rec = jsonraw(&scratch, INPUT, S("/record"));
    Str      ev  = jsontext(&scratch, rec, S("/ev"));
    Session *s   = session(jsontext(&scratch, rec, S("/sid")));
    if (!s) {
        return 0;
    }
    if (equals(ev, S("session"))) {
        Str parent = jsontext(&scratch, rec, S("/parent"));
        Str depth  = jsonraw(&scratch, rec, S("/depth"));
        s->sub = parent.len || (depth.len && !equals(depth, S("0")));
        if (!s->namelen) {
            setname(s, basename(jsontext(&scratch, rec, S("/cwd"))));
        }
        return 0;
    } else if (equals(ev, S("title"))) {
        Str title = jsontext(&scratch, rec, S("/text"));
        if (title.len) {
            setname(s, title);
        }
        return 0;
    } else if (s->sub && !conf.subagents) {
        return 0;
    }

    Str name = s->namelen ? (Str){s->name, s->namelen} : S("Prospero");
    if (equals(ev, S("ask"))) {
        onask(scratch, rec, name);
    } else if (equals(ev, S("turn.end"))) {
        onturnend(scratch, rec, name);
    }
    return 0;
}
