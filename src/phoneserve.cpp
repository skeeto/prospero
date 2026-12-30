// The phones' server: pairing, and the sessions shared with phones
//
// A browser on the phone reaches it by https through something of the
// user's own in front ([mobile] url): tailscale serve, a proxy, or ssh's
// forward, which passes requests on to a port of 127.0.0.1 or ::1. Or by
// http, over a network that the user trusts, at an address of this
// computer's there ([mobile] listen). Who comes to that needs no key if
// the user says so (pairing), unless from this computer itself.
//
// Whatever listens there gets the phones' keys, and may leave a page of
// its own in their browsers. So Prospero has the port for as long as it
// runs while there is a url, or a phone is paired, whether anything is
// shared or not. Else any program here could take it meanwhile. If one
// has it already, no phone can be paired, since the code would go there,
// and the user is told, unless it is another Prospero of theirs, which
// then serves the phones (phoneport). The agent's commands are kept off
// it, as far as the sandbox can keep them off a port (phonesport).
//
// It has the port for itself alone, or not at all: a connection that
// another program made there while it was free, and keeps, would get what
// a phone sends as well as a listener. To tell such a thing from what a
// Prospero before this one left, none leaves anything (os_connclose), so
// it is never the first to end a connection. Each reply says where it
// ends instead, and whoever asked closes the connection.
//
// The server has a thread of its own in the engine's process, made at the
// first need. Requests are read by httpreq.cpp, each on a connection of
// its own, and give the phone's key (phones.cpp), but for the one that
// pairs it, which gives the code that the user's screen shows. What they
// ask is JSON:
//
//   POST /pair    {"name"}          the phone's own key, for that code
//   POST /stream  {"sid","seq"}     a session's records, as they come,
//                                   or without sid only what is shared
//   POST /do      {"do","sid",...}  what a phone may do (phonedo), and
//                                   the engine's reply: {"ok","err"?}
//   POST /file    {"sid","name"}    an image of the session's, or
//                 {"sid","seq",     one of its folder root that message
//                  "src","root"}    seq links, by src (srvlinked)
//
// A GET gets a file of the page that asks all this (phoneweb.cpp).
//
// What fails has a status that says how, and {"err"}: 401 for a phone
// that isn't paired, 403 for what isn't shared, or a code that is used
// up, 503 for now, 504 if the engine doesn't answer. A message may then
// have come through, so a phone sends the same one again: by the name it
// has (once) the session takes it once, and its records have that name.
// Any other command may have a name too: sent again, as browsers do by
// themselves where a connection breaks, it has the same reply again.
// A phone gets SRV_STREAMS streams at once, and SRV_EACH requests beside
// them: one more ends its oldest.
//
// A stream's reply goes on until its phone closes it, or it ends. Each
// line is JSON:
//
//   {"hello":{"version","phone","now",  page: which one a browser gets
//             "page"?}}                 now (pageversion)
//   {"sessions":[...]}                 what is shared, as it changes
//   {"open":{"sid","lastseq","from",   its log goes to lastseq, and what
//            "bytes"}}                 follows are its records from
//                                      from+1 on: from is what the phone
//                                      said it has, or 0 to start over.
//                                      The log has so many bytes in all
//   {"sid","seq"?,"ts","ev",...}       records, as a frontend gets them
//   {"now":{"seq"}}                    those were all there are so far
//   (an empty line)                    all is well, with nothing to say
//   {"end":WHY,"text"}                 unshared, unpaired, replaced (by
//                                      a later stream of that phone), off
//                                      (no phone is served any more, as
//                                      there is no url) or closing
//                                      (Prospero is)
//
// The engine never waits for a phone. For a durable record it only says
// that the log is whole up to there, and the server reads it from the
// log, so a phone that comes back, or falls behind, gets what it lacks
// from there by seq, and then asks the engine for the rest of the state
// (share {state}): what streams now, what is queued, and how it is
// shared. What the server wants done goes to the engine as commands it
// makes itself, naming the phone, and the engine judges each (phonegate).
//
// This is free and unencumbered software released into the public domain.

enum : u32 {
    // In the server's mailbox, beside its connections' records
    PHONES_REPLY = 200,  // the engine's reply to the server's command, by id
    PHONES_STATE,        // a record for the stream of that command alone, and
                         // nothing after the last of them
    PHONES_LIVE,         // a watched session's record: id is its sid's hash
    PHONES_LOGGED,       // i64: likewise, its log is whole up to that seq
    PHONES_ENDED,        // the top of a tree no longer shared, by its sid
    PHONES_LIST,         // the sessions shared: a line for every stream
};

enum : i32 {
    SRV_CONNS   = 40,   // connections at once
    SRV_CLOSING = 8,    // and others about to be closed
    SRV_NEW     = 16,   // of those, without a key so far
    SRV_STREAMS = 4,    // a phone's
    SRV_EACH    = 8,    // and its other requests
    SRV_ANSWERS = 32,   // to an ask's questions, and picks for each
};

enum : iz {
    SRV_INBOX  = (iz)4<<20,
    SRV_DONE   = 8,          // the commands whose replies are kept,
    SRV_REPLY  = (iz)1<<20,  // unless one is longer
    SRV_BODY   = (iz)256<<10,  // a request's
    SRV_PAIR   = (iz)1<<10,
    SRV_MEM    = (iz)384<<10,  // a connection's: its request
    SRV_PIECE  = (iz)32<<10,   // the most written at once
    SRV_FULL   = (iz)512<<10,  // unread by its phone, a stream is behind
    SRV_CHUNK  = (iz)256<<10,  // of a log
    SRV_IMAGE  = (iz)64<<20,
    SRV_PICTURE = (iz)32<<20,  // one that a message links
    SRV_SRC    = (iz)1<<10,    // its link, as long as the window takes one
};

enum : i32 {
    PHONE_PORT    = 8731,
    PHONE_URLMAX  = 256,
    PHONE_PAIRSEC = 120,  // a code's life
};

enum : i32 {
    PHSRV_OFF,     // nothing to listen for, or not tried yet
    PHSRV_ON,
    PHSRV_FAILED,  // as why has it, and tried again
    PHSRV_OURS,    // another Prospero with this state directory listens
    PHSRV_TAKEN,   // another program has the port
};

// What the engine wants of the server, as a whole each time.
struct PhoneWant {
    u32 serial;
    b32 listen;    // and else end what streams there are
    b32 closing;   // the engine stops, and refuses what is new,
    b32 quit;      // and has stopped
    i32 port;
    u32 addr;      // where it listens for other computers too, or 0,
    u32 lan;       // that address of this computer now, or 0 without it,
    b32 open;      // and those that come there needn't be paired,
    b32 lanurl;    // and url is made of it
    u32 look;      // the phones' files were changed here
    u32 pair;      // which pairing it is, so that a code works once
    i64 pairby;    // ticks, or 0: no phone is being paired
    u8  code[64];  // the code's SHA-256, in hex
    u8  url[PHONE_URLMAX];
    iz  urllen;
};

// What the server has to say to the engine.
struct PhoneNews {
    u32 serial;
    u32 heard;      // the PhoneWant that all this follows
    i32 state;
    i32 port;       // where it listens, or tried to
    u8  why[160];
    iz  whylen;
    u32 pair;       // the pairing whose code was used,
    u8  paired[PHONE_NAMEMAX];  // by the phone of this name
    iz  pairedlen;
    i32 streams;
    i32 non;        // the phones that have them, by id
    u8  on[SRV_CONNS][PHONE_IDLEN];
    u32 list;       // the sessions shared are wanted anew
};

// A sid kept in place.
struct SidBuf {
    u8 data[64];
    iz len;
};

static Str sidstr(SidBuf *s)
{
    return {s->data, s->len};
}

static void sidset(SidBuf *s, Str sid)
{
    s->len = sid.len<countof(s->data) ? sid.len : countof(s->data);
    copybytes(s->data, sid.data, s->len);
}

// Copy what fits, whole characters, into a buffer in place.
static iz keepstr(u8 *dst, iz cap, Str s)
{
    s = utf8head(s, cap);
    copybytes(dst, s.data, s.len);
    return s.len;
}


// What a phone asks to be done

struct PhoneDo {
    Str line;  // the command, or null with err
    Str err;
};

struct PhoneVerb {
    Str name;
    i32 cmd;
};

static PhoneVerb const phoneverbs[] = {
    // text, and once: the message's name, by which it is taken once,
    // though sent again (phonesends), and known as its records come
    {"prompt",     CMD_PROMPT},
    {"steer",      CMD_STEER},
    {"unqueue",    CMD_UNQUEUE},     // item
    {"cancel",     CMD_CANCEL},
    {"call.stop",  CMD_CALLSTOP},    // call?
    {"job.kill",   CMD_JOBKILL},     // job
    {"answer",     CMD_ANSWER},      // req, decision, note?, answers?
    {"ask.touch",  CMD_ASKTOUCH},    // req: its answer is being written
    {"pause",      CMD_PAUSE},
    {"continue",   CMD_CONTINUE},
    {"background", CMD_BACKGROUND},  // call?
    {"unshare",    CMD_SHARE},
};

// What a request's body says. One that isn't UTF-8 says nothing: its
// strings, printed anew, would be others than those looked at here.
static Json *phonebody(Arena *a, Str body)
{
    b32 ok = 1;
    for (iz i = 0; ok && i < body.len;) {
        i32 c = utf8strict(body, &i);
        ok = c>=0 && (c<0xd800 || c>0xdfff);
    }
    return jsonparse(a, ok ? body : Str{}).root;
}

// The answers to an ask's questions, with nothing else in them. Returns
// 0 if they are none.
static b32 phoneanswers(JsonOut *w, Json *answers)
{
    b32 ok = answers->type==JSON_ARRAY && answers->len<=SRV_ANSWERS;
    putkey(w, "answers");
    putarray(w);
    for (Json *q = ok ? answers->child : 0; ok && q; q = q->next) {
        Json *pick = jsonget(q, "pick");
        Json *text = jsonget(q, "text");
        ok = q->type==JSON_OBJECT && pick->len<=SRV_ANSWERS &&
             (pick->type==JSON_ARRAY || pick->type==JSON_MISSING) &&
             (text->type==JSON_STRING || text->type==JSON_MISSING);
        putobject(w);
        if (ok && pick->type==JSON_ARRAY) {
            putkey(w, "pick");
            putarray(w);
            for (Json *i = pick->child; i; i = i->next) {
                putint(w, jsonint(i, -1));
            }
            putend(w);
        }
        if (ok && text->type==JSON_STRING) {
            putstrkey(w, "text", text->str);
        }
        putend(w);
    }
    putend(w);
    return ok;
}

// The command that a phone's request comes to, made anew from the fields
// that count, so that nothing else in it reaches the engine.
static PhoneDo phonedo(Arena *a, Str body, Str phone, i64 id)
{
    PhoneDo r    = {};
    Json   *j    = phonebody(a, body);
    Str     verb = jsonstr(jsonget(j, "do"));
    Str     sid  = jsonstr(jsonget(j, "sid"));
    i32     cmd  = CMD_NONE;
    for (iz i = 0; i < countof(phoneverbs); i++) {
        cmd = phoneverbs[i].name==verb ? phoneverbs[i].cmd : cmd;
    }
    if (!cmd) {
        r.err = "a mobile device can't do this";
        return r;
    } else if (!validsid(sid)) {
        r.err = "sid must name the session";
        return r;
    }
    Buf   b(a, 512 + body.len + body.len/8);
    EvOut w = cmdbegin(&b, cmd, id);
    putstrkey(&w.json, "sid", sid);
    putstrkey(&w.json, "phone", phone);
    Str once = jsonstr(jsonget(j, "once"));
    switch (cmd) {
    case CMD_PROMPT:
    case CMD_STEER: {
        Str text = jsonstr(jsonget(j, "text"));
        if (!trim(text).len) {
            r.err = "text is required";
        } else if (!once.len) {
            r.err = "once must name what is sent, in at most 64 bytes";
        }
        putstrkey(&w.json, "text", text);
    } break;
    case CMD_UNQUEUE:
        putintkey(&w.json, "item", jsonint(jsonget(j, "item"), 0));
        break;
    case CMD_JOBKILL:
        putintkey(&w.json, "job", jsonint(jsonget(j, "job"), 0));
        break;
    case CMD_CALLSTOP:
    case CMD_BACKGROUND: {
        Str call = jsonstr(jsonget(j, "call"));
        if (call.len) {
            putstrkey(&w.json, "call", call);
        }
    } break;
    case CMD_ANSWER: {
        Str   how     = jsonstr(jsonget(j, "decision"));
        Str   note    = jsonstr(jsonget(j, "note"));
        Json *answers = jsonget(j, "answers");
        if (how!="allow" && how!="deny") {
            r.err = "decision must be \"allow\" or \"deny\"";
        }
        putstrkey(&w.json, "req", jsonstr(jsonget(j, "req")));
        putstrkey(&w.json, "decision", how);
        if (note.len) {
            putstrkey(&w.json, "note", note);
        }
        if (answers->type!=JSON_MISSING && !phoneanswers(&w.json, answers)) {
            r.err = "answers must be a list of {pick, text}, one for each question";
        }
    } break;
    case CMD_ASKTOUCH:
        putstrkey(&w.json, "req", jsonstr(jsonget(j, "req")));
        break;
    case CMD_SHARE:
        putintkey(&w.json, "on", 0);
        break;
    }
    if (once.len > PHONE_NAMEMAX) {
        r.err = "once must name what is sent, in at most 64 bytes";
    } else if (once.len) {
        putstrkey(&w.json, "once", once);
    }
    r.line = r.err.len ? Str{} : evend(&w);
    return r;
}

// The seq of a line of a session's log, by its head alone, as evbegin
// writes it, or -1 if it isn't so: to pass over what a phone has.
static i64 lineseq(Str line, Str sid)
{
    Str rest = line;
    Str head[] = {"{\"sid\":\"", sid, "\",\"seq\":"};
    for (iz i = 0; i < countof(head); i++) {
        if (!startswith(rest, head[i])) {
            return -1;
        }
        rest = cuthead(rest, head[i].len);
    }
    i64 seq = 0;
    iz  n   = 0;
    for (; n<rest.len && n<18 && digit(rest[n]); n++) {
        seq = seq*10 + (rest[n] - '0');
    }
    return n && n<rest.len && rest[n]==',' ? seq : -1;
}


// The server's thread
//
// Scratch goes by value from the loop down, as in the engine, so what a
// function leaves there is gone once it returns.

enum : i32 {
    SRV_FREE,
    SRV_HEADS,   // its request's head is to come,
    SRV_BODIES,  // or its body
    SRV_WAITS,   // the engine is asked
    SRV_STREAM,
    SRV_FILE,    // an image goes out
    SRV_ENDS,    // all is written, for its peer to read and close
};

enum : i32 {
    REQ_NONE,
    REQ_PAIR,
    REQ_STREAM,
    REQ_DO,
    REQ_FILE,
};

enum : i32 {
    ST_LIST,  // only what is shared
    ST_ASKS,  // the engine is asked for the state, and where the log ends
    ST_FEED,  // the log is read up to there, as fast as the phone takes it
    ST_LIVE,
};

struct PhoneConn {
    i32     step;
    i32     what;      // REQ_*
    u64     id;
    Conn   *c;
    i32     port;      // where it came to
    u32     far;       // the other computer it came from, or 0
    Region *region;
    Arena   perm;
    Buf     in;        // its request, as far as it came
    HttpAsk ask;       // once the head is whole
    i64     since;     // ticks
    i64     by;        // ticks: given up then, or 0
    b32     eof;       // its peer sends no more
    b32     dead;      // to be closed now
    b32     chunks;    // what follows is written in chunks
    i64     put;       // bytes written to it,
    i64     took;      // of which the system had taken these
    i64     tookat;    // ticks: when that grew last
    Phone   phone;     // whose key it gave
    i64     cmd;       // the engine's reply it waits for
    SidBuf  sid;

    // A stream
    i32     state;     // ST_*
    u64     key;       // the sid's hash
    SidBuf  top;       // by whom it is shared
    i64     sent;      // the last seq written,
    i64     last;      // and the last valid one read in the log,
    i64     off;       // whose line ends here
    i64     upto;      // the last seq there is to write now
    i64     statecmd;  // records of its state come with this id
    i64     seencmd;   // and the reply to its latest "seen"
    i64     seenat;    // ticks: the next is due
    i64     beat;      // ticks: an empty line is
    u64     listed;    // the list it has, by hash

    // An image, of which off bytes were read, or the page's file, whose
    // data is there
    Str     path;
    i64     size;
    PageFile file;

    // A picture that a message links (srvpicture): src, in record seq, a
    // path from the folder root. The engine reads it, part by part
    Str     src;
    Str     root;
    i64     seq;
    i64     mtime;
};

struct PhoneServer {
    // Of both threads
    Os       *os;
    Mailbox  *in;
    Mailbox  *engine;
    Event     done;     // it ended
    i64       sec;      // ticks of a second (PROSPERO_TEST_PHONE_SEC_MS)
    i64       keep;     // ticks between a stream's "seen"s
    Lock      lock;     // for these
    PhoneWant want;
    PhoneNews news;
    SidBuf    watch[SRV_CONNS];  // the sessions whose records it takes
    i32       nwatch;   // atomic too: whether there are any

    // The server's alone
    Region    *scratch;
    Region    *listmem;
    Str        list;      // as the engine last had it,
    u64        listhash;
    b32        listok;    // and it holds: the engine keeps it so
    PhoneFiles files;
    Str        page;      // the zip with its files, or null
    Str        sessions;  // the folder
    PhoneWant  now;
    PhoneNews  say;       // the news to be
    b32        said;      // no, it differs from what was said last
    Url        url;       // of now
    Listener  *listener;
    i32        port;      // where it listens, or tried to,
    u32        addr;      // and for whom (PhoneWant)
    i64        listenat;  // ticks: tried again then
    i32        saw;       // PHSRV_*: how that failed last,
    b32        unsure;    // which isn't told of before it did so twice
    u64        listens;
    u32        usedpair;
    i64        filesat;   // ticks: the phones' files are looked at
    i64        nextcmd;
    b32        slow;      // someone is behind: look again soon
    PhoneConn  conns[SRV_CONNS];
};

// Tell the engine whose records to pass on.
static void srvwatch(PhoneServer *sv)
{
    os_lock(&sv->lock);
    i32 n = 0;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (p->step && p->what==REQ_STREAM && p->sid.len) {
            sv->watch[n++] = p->sid;
        }
    }
    __atomic_store_n(&sv->nwatch, n, __ATOMIC_RELAXED);
    os_unlock(&sv->lock);
}

static void srvclose(PhoneServer *sv, PhoneConn *p)
{
    b32 watched = p->what==REQ_STREAM && p->sid.len;
    os_connclose(sv->os, p->c);
    os_release(sv->os, p->region);
    *p = {};
    if (watched) {
        srvwatch(sv);
    }
}

// In pieces, so that a connection that is slow shows as moving still.
static void srvwrite(PhoneServer *sv, PhoneConn *p, Str data)
{
    while (data.len && !p->dead) {
        Str piece = takehead(data, data.len<SRV_PIECE ? data.len : (iz)SRV_PIECE);
        data = cuthead(data, piece.len);
        u8  mem[SRV_PIECE + 16];
        Buf b;
        b.data = mem;
        b.cap  = sizeof(mem);
        if (p->chunks) {
            printhex(&b, (u64)piece.len, hexdigits((u64)piece.len));
            print(&b, "\r\n");
            print(&b, piece);
            print(&b, "\r\n");
            piece = {b.data, b.len};
        }
        p->dead = !os_connwrite(sv->os, p->c, piece);
        p->put += piece.len;
    }
}

// All is written: its peer closes the connection once it has read that.
static void srvfinish(PhoneServer *sv, PhoneConn *p)
{
    if (p->chunks) {
        p->chunks = 0;
        srvwrite(sv, p, "0\r\n\r\n");  // the last one
    }
    p->dead |= !os_connwrite(sv->os, p->c, {});
    p->step  = SRV_ENDS;
    p->by    = 0;  // as long as it goes on reading
}

static void srvanswer(PhoneServer *sv, PhoneConn *p, Arena scratch, i32 status,
                      Str type, Str body)
{
    Buf b(&scratch, 512 + body.len);
    httpreplyhead(&b, status, type, body.len);
    print(&b, body);
    srvwrite(sv, p, finish(&b));
    srvfinish(sv, p);
}

static void srverror(PhoneServer *sv, PhoneConn *p, Arena scratch, i32 status, Str err)
{
    Buf     b(&scratch, 64 + err.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "err", err);
    putend(&w);
    Str body = finish(&b);
    srvanswer(sv, p, scratch, status, "application/json", body);
}

// What the engine said to a command, as far as it is the phone's to know.
static void srvresult(PhoneServer *sv, PhoneConn *p, Arena scratch, b32 ok, Str err,
                      Json *text = 0)
{
    Buf     b(&scratch, 256);
    JsonOut w = {&b};
    putobject(&w);
    putintkey(&w, "ok", ok);
    if (!ok) {
        putstrkey(&w, "err", err);
    } else if (text && text->type==JSON_STRING) {
        putstrkey(&w, "text", text->str);
    }
    putend(&w);
    Str body = finish(&b);
    srvanswer(sv, p, scratch, 200, "application/json", body);
}

// Send the engine a command, unless it is too busy to take one.
static b32 srvcommand(PhoneServer *sv, i64 id, Str line)
{
    return mailroom(sv->engine, line.len) &&
           mailpost(sv->engine, MAIL_PHONE, (u64)id, line, 1);
}

// Say that a phone has a session open. The engine says whether it is
// shared, and with state also what of its state isn't in the log.
// Returns the command's id, or 0.
static i64 srvseen(PhoneServer *sv, PhoneConn *p, Arena scratch, b32 state)
{
    i64   id = ++sv->nextcmd;
    Buf   b(&scratch, 512);
    EvOut w = cmdbegin(&b, CMD_SHARE, id);
    putstrkey(&w.json, "sid", sidstr(&p->sid));
    putstrkey(&w.json, "phone", p->phone.name);
    putintkey(&w.json, "seen", 1);
    if (state) {
        putintkey(&w.json, "state", 1);
    }
    return srvcommand(sv, id, evend(&w)) ? id : 0;
}

// End a stream, saying why.
static void srvend(PhoneServer *sv, PhoneConn *p, Arena scratch, Str why, Str text)
{
    Buf     b(&scratch, 64 + why.len + text.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "end", why);
    putstrkey(&w, "text", text);
    putend(&w);
    putbyte(&b, '\n');
    srvwrite(sv, p, finish(&b));
    srvfinish(sv, p);
    p->sid = {};
    srvwatch(sv);
}

// Whether more than limit waits for a phone to read it.
static b32 srvfull(PhoneServer *sv, PhoneConn *p, iz limit)
{
    return os_connqueued(sv->os, p->c) > limit;
}

static Str srvlogpath(PhoneServer *sv, PhoneConn *p, Arena *a)
{
    return join(a, join(a, sv->sessions, sidstr(&p->sid)), "events.jsonl");
}

// Write what a stream lacks of its session's log, up to upto, while its
// phone keeps up. Returns 1 once it has all of it.
static b32 srvfeed(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    Str sid  = sidstr(&p->sid);
    Str path = srvlogpath(sv, p, &scratch);
    while (p->sent<p->upto && !p->dead) {
        if (srvfull(sv, p, SRV_FULL/2)) {
            sv->slow = 1;
            return 0;
        }
        Arena a    = scratch;
        Read  rd   = {};
        b32   part = 0;  // of a line longer than all that was read
        for (iz max = SRV_CHUNK;; max *= 4) {
            a    = scratch;
            rd   = os_readat(sv->os, &a, path, p->off, max);
            part = rd.err==READ_OK && rd.data.len==max && !cut(rd.data, '\n').ok;
            Arena t = scratch;
            if (!part || !fits(&t, 5*max)) {
                break;
            }
        }
        if (rd.err != READ_OK) {
            p->dead = 1;  // its phone comes again, and hears how it is
            break;
        }

        // The lines it lacks follow one another, and go out as one
        Str run  = {};
        iz  used = 0;
        for (Str rest = rd.data; p->sent < p->upto;) {
            Cut c = cut(rest, '\n');
            if (!c.ok) {
                break;
            }
            Str line = {c.head.data, c.head.len+1};
            i64 seq  = lineseq(c.head, sid);
            if (seq<0 || seq>p->sent) {
                // As a replay takes them (logreplayat), but for a line too
                // long to look into, whose head has to do
                Arena t = a;
                if (fits(&t, 40*line.len)) {
                    EvRec rec = evparse(&t, c.head);
                    seq = evvalid(&rec, sid, p->last) ? rec.seq : -1;
                }
                if (seq > p->upto) {
                    break;  // in its turn: the engine says more before it
                }
            }
            rest    = c.tail;
            used   += line.len;
            p->last = seq>p->last ? seq : p->last;
            if (seq > p->sent) {
                run     = run.len ? Str{run.data, run.len+line.len} : line;
                p->sent = seq;
            } else {
                srvwrite(sv, p, run);
                run = {};
            }
        }
        srvwrite(sv, p, run);
        p->off += used;
        if (part) {
            p->off += rd.data.len;  // what is left of that line isn't one
        } else if (!used) {
            p->sent = p->upto;  // the log lacks it (a full disk): let it go
        }
    }
    return 1;
}

// Ask the engine for a stream's state, as it falls behind or catches up.
static void srvask(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    p->state    = ST_ASKS;
    p->statecmd = 0;
    p->cmd      = srvseen(sv, p, scratch, 1);
    sv->slow   |= !p->cmd;  // the engine is busy: again in a moment
}

// Give a stream the list of what is shared, if it lacks this one.
static void srvlist(PhoneServer *sv, PhoneConn *p)
{
    if (sv->listok && p->listed!=sv->listhash && !srvfull(sv, p, SRV_FULL)) {
        srvwrite(sv, p, sv->list);
        p->listed = sv->listhash;
    }
}

// The stream's reply begins.
static void srvhello(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    i64 now = os_ticks(sv->os);
    Buf h(&scratch, 1024);
    httpreplyhead(&h, 200, "application/x-ndjson",
                  p->ask.chunks ? HTTPREPLY_CHUNKS : HTTPREPLY_OPEN);
    srvwrite(sv, p, finish(&h));
    p->chunks = p->ask.chunks;
    Buf     b(&scratch, 256);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "hello");
    putobject(&w);
    putstrkey(&w, "version", PROSPERO_VERSION);
    putstrkey(&w, "phone", p->phone.name);
    putintkey(&w, "now", os_time(sv->os));
    Str page = pageversion(sv->page);
    if (page.len) {
        putstrkey(&w, "page", page);
    }
    putend(&w);
    putend(&w);
    putbyte(&b, '\n');
    srvwrite(sv, p, finish(&b));
    p->step   = SRV_STREAM;
    p->by     = 0;
    p->beat   = now + 20*sv->sec;
    p->tookat = now;
    srvlist(sv, p);
    if (!sv->listok) {
        sv->say.list++;  // srvtick brings it, once the engine has
        sv->said = 0;
    }
}

// The engine has a stream's session, which is shared: j is what it said.
static void srvopened(PhoneServer *sv, PhoneConn *p, Arena scratch, Json *j, i64 id)
{
    i64 lastseq = jsonint(jsonget(j, "lastseq"), 0);
    sidset(&p->top, jsonstr(jsonget(j, "top")));
    if (p->step == SRV_WAITS) {
        srvhello(sv, p, scratch);
        p->sent = p->sent<=lastseq ? p->sent : 0;
        Str     log   = srvlogpath(sv, p, &scratch);
        i64     bytes = os_stat(sv->os, scratch, log).size;
        Arena   a = scratch;
        Buf     b(&a, 256);
        JsonOut w = {&b};
        putobject(&w);
        putkey(&w, "open");
        putobject(&w);
        putstrkey(&w, "sid", sidstr(&p->sid));
        putintkey(&w, "lastseq", lastseq);
        putintkey(&w, "from", p->sent);
        putintkey(&w, "bytes", bytes);
        putend(&w);
        putend(&w);
        putbyte(&b, '\n');
        srvwrite(sv, p, finish(&b));
    }
    p->upto     = lastseq;
    p->seenat   = os_ticks(sv->os) + sv->keep;
    b32 all     = srvfeed(sv, p, scratch);
    p->state    = all ? ST_LIVE : ST_FEED;
    p->statecmd = all ? id : 0;  // its state follows, unless it's behind
}

// A stream has its session's log, and its state, as they are now.
static void srvnow(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    Buf     b(&scratch, 64);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "now");
    putobject(&w);
    putintkey(&w, "seq", p->sent);
    putend(&w);
    putend(&w);
    putbyte(&b, '\n');
    srvwrite(sv, p, finish(&b));
}

// More of an image or a file of the page, while its phone keeps up.
static void srvimage(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    while (p->off<p->size && !p->dead) {
        if (srvfull(sv, p, SRV_FULL/2)) {
            sv->slow = 1;
            return;
        }
        Arena a    = scratch;
        i64   left = p->size - p->off;
        iz    want = left<SRV_CHUNK ? (iz)left : (iz)SRV_CHUNK;
        Str   data = {};
        if (p->file.type.len) {
            data = takehead(cuthead(p->file.data, (iz)p->off), want);
        } else {
            Read rd = os_readat(sv->os, &a, p->path, p->off, want);
            data    = rd.err==READ_OK ? rd.data : Str{};
            p->dead = !data.len;  // short, as its phone sees
        }
        srvwrite(sv, p, data);
        p->off += data.len;
    }
    if (p->file.type.len) {
        u8 tail[GZIP_TAIL];
        srvwrite(sv, p, pagetail(&p->file, tail));
    }
    srvfinish(sv, p);
}

// A file of the page goes out, unless the browser has it.
static void srvpage(PhoneServer *sv, PhoneConn *p, Arena scratch, HttpAsk *r)
{
    if (r->worker) {
        srvanswer(sv, p, scratch, 200, "text/javascript; charset=utf-8", pageworker);
        return;
    }
    PageFile f = pagefile(sv->page, r->target);
    if (!f.type.len) {
        srvanswer(sv, p, scratch, 404, "text/plain; charset=utf-8",
                  sv->page.len ? Str("There is no such page.\n") :
                  Str("Prospero is here, but this build has no page for mobile devices.\n"));
        return;
    }
    Buf b(&scratch, 2048);
    b32 more = pagehead(&b, scratch, &f, r->match);
    srvwrite(sv, p, finish(&b));
    if (!more) {
        srvfinish(sv, p);
        return;
    }
    p->file   = f;
    p->size   = f.data.len;
    p->step   = SRV_FILE;
    p->by     = 0;
    p->tookat = os_ticks(sv->os);
    srvimage(sv, p, scratch);
}

// An image's type, by how it begins, if it's one that browsers show.
static Str imagetype(Str head)
{
    // Text may begin with BM too: two fields that are 0, and its header's
    // size, one of a few
    b32 bmp = startswith(head, "BM") && head.len>=26 && !(head[6] | head[7] | head[8] | head[9]) &&
              !(head[15] | head[16] | head[17]) &&
              (head[14]==12 || head[14]==40 || head[14]==52 || head[14]==56 || head[14]==64 ||
               head[14]==108 || head[14]==124);
    return startswith(head, "\x89PNG\r\n\x1a\n") ? Str("image/png") :
           startswith(head, "\xff\xd8\xff")      ? Str("image/jpeg") :
           startswith(head, "GIF8")              ? Str("image/gif") :
           startswith(head, "RIFF") && startswith(cuthead(head, head.len<8 ? head.len : 8), "WEBP")
                                                 ? Str("image/webp") :
           bmp                                   ? Str("image/bmp") : Str{};
}

// Whether a message's Markdown has src as a link's destination, or an
// image's: whole, after what comes before one, [a](src, [a]: src or
// src=src, maybe with blanks, < or a quote between, and before what ends it,
// backslashes before punctuation aside. A mere mention isn't one.
static b32 linksto(Str text, Str src)
{
    b32 opens = 0;
    for (iz i = 0; src.len && i < text.len; i++) {
        u8 c = text[i];
        if (c>' ' && c!='<' && c!='"' && c!='\'') {
            opens = c=='(' || c==':' ? i>0 && text[i-1]==']' :
                    c=='=' && i>=3 && equalfold(takehead(cuthead(text, i-3), 3), "src");
        }
        if (!opens) {
            continue;
        }
        iz k = i + 1;
        iz n = 0;
        for (; n<src.len && k<text.len; n++, k++) {
            b32 esc = text[k]=='\\' && k+1<text.len && text[k+1]>' ' && text[k+1]<0x7f &&
                      !alnum(text[k+1]);
            k += esc && text[k+1]==src[n];
            if (text[k] != src[n]) {
                break;
            }
        }
        u8 e = k<text.len ? text[k] : ' ';
        if (n==src.len && (e==')' || e=='>' || e=='"' || e=='\'' || e<=' ')) {
            return 1;
        }
    }
    return 0;
}

// Whether record rec is a message that links src.
static b32 reclinks(EvRec *rec, Str src)
{
    if (rec->ev==EV_USER || rec->ev==EV_NOTICE) {
        return linksto(jsonstr(jsonget(rec->root, "text")), src);
    } else if (rec->ev == EV_ASK) {
        return jsonstr(jsonget(rec->root, "kind"))=="plan" &&
               linksto(jsonstr(jsonget(rec->root, "detail")), src);
    } else if (rec->ev == EV_COMPACT) {
        return linksto(jsonstr(jsonget(rec->root, "summary")), src);
    } else if (rec->ev != EV_ASSISTANT) {
        return 0;
    }
    for (Json *b = jsonget(rec->root, "blocks")->child; b; b = b->next) {
        if (jsonstr(jsonget(b, "t"))=="text" && linksto(jsonstr(jsonget(b, "text")), src)) {
            return 1;
        }
    }
    return 0;
}

// Whether the session's log has what a picture's request says: that the
// session works in root, or did before it moved, and that message seq
// links src. A phone gets no other file, whoever it is.
static b32 srvlinked(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    Str sid  = sidstr(&p->sid);
    Str path = srvlogpath(sv, p, &scratch);
    b32 root = 0;
    i64 off  = 0;
    for (iz max = SRV_CHUNK;;) {
        Arena a = scratch;
        if (!fits(&a, max+4096)) {
            return 0;
        }
        Read rd   = os_readat(sv->os, &a, path, off, max);
        iz   used = 0;
        if (rd.err != READ_OK) {
            return 0;
        }
        for (Str rest = rd.data;;) {
            Cut c = cut(rest, '\n');
            if (!c.ok) {
                break;
            }
            i64 seq = lineseq(c.head, sid);
            if (!root || seq==p->seq) {
                Arena t = a;
                if (!fits(&t, 40*c.head.len)) {
                    return 0;
                }
                EvRec rec = evparse(&t, c.head);
                if (rec.ev == EV_SESSION) {
                    root = jsonstr(jsonget(rec.root, "cwd"))==p->root ||
                           jsonstr(jsonget(rec.root, "moved_from"))==p->root;
                }
                if (seq == p->seq) {
                    return root && reclinks(&rec, p->src);
                } else if (!root) {
                    return 0;  // the first is the session's own
                }
            }
            used += c.head.len + 1;
            rest  = c.tail;
        }
        off += used;
        if (!used && rd.data.len<max) {
            return 0;  // its end
        }
        max = used ? (iz)SRV_CHUNK : 4*max;  // a line longer than that
    }
}

// Ask the engine for the next part of a picture: its workers read it, as
// a folder's disk may not answer. It follows no link below root.
static void srvread(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    i64   id = ++sv->nextcmd;
    Buf   b(&scratch, 1024 + 6*(p->path.len + p->root.len));
    EvOut w = cmdbegin(&b, CMD_FSREAD, id);
    putstrkey(&w.json, "path", p->path);
    putstrkey(&w.json, "root", p->root);
    putintkey(&w.json, "off", p->off);
    putintkey(&w.json, "max", FILES_PART);
    p->cmd    = srvcommand(sv, id, evend(&w)) ? id : 0;
    p->by     = p->by ? p->by : os_ticks(sv->os) + 30*sv->sec;  // for this part
    sv->slow |= !p->cmd;  // the engine is busy: again in a moment (srvtick)
}

static Str const srvcloses = "Prospero is closing";
static Str const srvnopic = "no message of the session shows such a picture";

static void srvpicture(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    if (!srvlinked(sv, p, scratch)) {
        srverror(sv, p, scratch, 404, srvnopic);
        return;
    }
    FilePath to = filepath(&scratch, fileref(&scratch, p->src), p->root, {}, HOST_WINDOWS, 1);
    if (!to.path.len) {
        srverror(sv, p, scratch, 404, to.err);
        return;
    }
    p->path = clone(&p->perm, to.path);
    srvread(sv, p, scratch);
}

// A part of a picture came, or why it didn't. One that changes on the
// way ends too soon, as its phone sees.
static void srvpart(PhoneServer *sv, PhoneConn *p, Arena scratch, b32 ok, Str err, Json *j)
{
    b32      first = p->step == SRV_WAITS;
    p->by = 0;
    Unbase64 u     = unbase64(&scratch, jsonstr(jsonget(j, "data")));
    i64      size  = jsonint(jsonget(j, "size"), -1);
    i64      mtime = jsonint(jsonget(j, "mtime"), 0);
    if (first) {
        Str type = ok && u.ok ? imagetype(u.data) : Str{};
        if (!ok || !type.len || size>SRV_PICTURE) {
            b32 now = err==srvcloses || err==fsstuck || err==fsbusy;  // but not later
            srverror(sv, p, scratch, ok ? 415 : now ? 503 : 404,
                     !ok ? err : type.len ? Str("over 32 MiB, it is too big to show")
                                          : Str("not an image that browsers show"));
            return;
        }
        p->size   = size;
        p->mtime  = mtime;
        p->step   = SRV_FILE;
        p->tookat = os_ticks(sv->os);
        Buf b(&scratch, 512);
        httpreplyhead(&b, 200, type, size);
        srvwrite(sv, p, finish(&b));
    }
    if (!ok || !u.ok || !u.data.len || size!=p->size || mtime!=p->mtime ||
            u.data.len>p->size-p->off) {
        p->dead = 1;
        return;
    }
    srvwrite(sv, p, u.data);
    p->off += u.data.len;
    if (p->off == p->size) {
        srvfinish(sv, p);
    } else {
        sv->slow = 1;  // the next once its phone keeps up (srvtick)
    }
}

static void srvfile(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    Str  dir  = join(&scratch, sv->sessions, sidstr(&p->sid));
    Str  real = pathinside(sv->os, &scratch, dir, p->path);
    Read rd   = {};
    rd.err = READ_NOTFOUND;
    if (real.len) {
        rd = os_readat(sv->os, &scratch, real, 0, 16);
    }
    Str type = {};
    if (rd.err==READ_OK && rd.size<=SRV_IMAGE) {
        type = startswith(rd.data, "\x89PNG\r\n\x1a\n") ? Str("image/png") :
               startswith(rd.data, "\xff\xd8\xff")      ? Str("image/jpeg") : Str{};
    }
    if (!type.len) {
        srverror(sv, p, scratch, 404, "no such image in the session");
        return;
    }
    p->path   = clone(&p->perm, real);
    p->size   = rd.size;
    p->step   = SRV_FILE;
    p->by     = 0;
    p->tookat = os_ticks(sv->os);
    Buf b(&scratch, 512);
    httpreplyhead(&b, 200, type, rd.size);
    srvwrite(sv, p, finish(&b));
    srvimage(sv, p, scratch);
}

static Str const srvoff    = "mobile access is switched off at the computer";

// The engine's reply to one of the server's commands. As it stops it
// refuses whatever comes, which is why it says beforehand that it does.
static void srvreplied(PhoneServer *sv, Arena scratch, i64 id, Str line)
{
    os_lock(&sv->lock);
    b32 closing = sv->want.closing;
    os_unlock(&sv->lock);
    Json *j   = jsonparse(&scratch, line).root;
    b32   ok  = jsonint(jsonget(j, "ok"), 0) != 0;
    Str   err = closing ? srvcloses : jsonstr(jsonget(j, "err"));
    Str   why = closing ? Str("closing") : Str("unshared");
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (p->step==SRV_STREAM && p->seencmd==id) {
            p->seencmd = 0;
            if (!ok) {
                srvend(sv, p, scratch, why, err);
            }
        } else if ((p->step==SRV_WAITS || p->step==SRV_STREAM || p->step==SRV_FILE) &&
                   p->cmd==id) {
            p->cmd = 0;
            if (p->what==REQ_FILE && p->path.len && p->src.len) {
                srvpart(sv, p, scratch, ok && !closing, err, j);
            } else if (p->what==REQ_DO && (ok || !closing)) {
                srvresult(sv, p, scratch, ok, err, jsonget(j, "text"));
            } else if (p->what==REQ_STREAM && ok && !closing) {
                srvopened(sv, p, scratch, j, id);
            } else if (p->what==REQ_FILE && ok && p->src.len) {
                srvpicture(sv, p, scratch);
            } else if (p->what==REQ_FILE && ok) {
                srvfile(sv, p, scratch);
            } else if (p->step == SRV_STREAM) {
                srvend(sv, p, scratch, why, err);
            } else {
                p->sid = {};
                srverror(sv, p, scratch, closing ? 503 : 403, err);
                srvwatch(sv);
            }
        }
    }
}

// The phones' code was used: a phone of this name is paired.
static void srvpaired(PhoneServer *sv, Str name)
{
    sv->usedpair      = sv->now.pair;
    sv->say.pair      = sv->now.pair;
    sv->say.pairedlen = keepstr(sv->say.paired, countof(sv->say.paired), name);
    sv->said          = 0;
}

static b32 srvpairing(PhoneServer *sv, Arena scratch, Str code)
{
    return sv->now.pairby && os_ticks(sv->os)<sv->now.pairby &&
           sv->now.pair!=sv->usedpair && code.len &&
           cfgsha256(&scratch, code)==Str{sv->now.code, countof(sv->now.code)};
}

static Str const srvnocode = "this code is no longer valid: show a new one at the computer";
static Str const srvnokey  = "this device isn't paired with this computer";

// Whether a connection's phone is paired still, its file being there, or
// needn't be.
static b32 srvpairs(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    if (guestname(p->phone.id).len) {
        return sv->now.open;
    }
    Str file = phonepath(&sv->files, &scratch, p->phone.id, ".json");
    return os_stat(sv->os, scratch, file).type == STAT_FILE;
}

// A request has come whole.
static void srvrequest(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    i64   now  = os_ticks(sv->os);
    Str   body = finish(&p->in);
    Json *j    = phonebody(&scratch, body);
    if (j->type != JSON_OBJECT) {
        srverror(sv, p, scratch, 400, "the body must be a JSON object");
        return;
    } else if (p->what!=REQ_PAIR && !srvpairs(sv, p, scratch)) {
        srverror(sv, p, scratch, 401, srvnokey);  // unpaired since the head came
        return;
    }
    p->step = SRV_WAITS;
    p->by   = now + 30*sv->sec;
    Str sid = jsonstr(jsonget(j, "sid"));
    if (p->what == REQ_PAIR) {
        if (!srvpairing(sv, scratch, p->ask.key)) {
            srverror(sv, p, scratch, 403, srvnocode);  // another came first
            return;
        }
        PhoneNew got = phoneadd(&sv->files, &p->perm, scratch, jsonstr(jsonget(j, "name")));
        if (got.err.len) {
            srverror(sv, p, scratch, 500, got.err);
            return;
        }
        srvpaired(sv, got.phone.name);
        Buf     b(&scratch, 256);
        JsonOut w = {&b};
        putobject(&w);
        putstrkey(&w, "key", got.key);
        putstrkey(&w, "name", got.phone.name);
        putend(&w);
        Str reply = finish(&b);
        srvanswer(sv, p, scratch, 200, "application/json", reply);
        return;
    } else if (p->what == REQ_DO) {
        i64     id = ++sv->nextcmd;
        PhoneDo d  = phonedo(&scratch, body, p->phone.name, id);
        if (d.err.len) {
            srverror(sv, p, scratch, 400, d.err);
        } else if (!srvcommand(sv, id, d.line)) {
            srverror(sv, p, scratch, 503, "Prospero is too busy: try again");
        } else {
            p->cmd = id;
        }
        return;
    }

    b32 listonly = p->what==REQ_STREAM && jsonget(j, "sid")->type==JSON_MISSING;
    if (!listonly && !validsid(sid)) {
        srverror(sv, p, scratch, 400, "sid must name the session");
        return;
    } else if (p->what == REQ_FILE) {
        Str name = jsonstr(jsonget(j, "name"));
        Str src  = jsonstr(jsonget(j, "src"));
        Str root = jsonstr(jsonget(j, "root"));
        if (src.len) {
            if (src.len>SRV_SRC || !root.len || root.len>4*SRV_SRC) {
                srverror(sv, p, scratch, 404, srvnopic);
                return;
            }
            p->src  = clone(&p->perm, src);
            p->root = clone(&p->perm, root);
            p->seq  = jsonint(jsonget(j, "seq"), 0);
        } else if (!validout(name) && !validimage(name)) {
            srverror(sv, p, scratch, 404, "no such image in the session");
            return;
        } else {
            p->path = clone(&p->perm, name);
        }
    } else {
        // A phone's oldest makes room: its page may have left it behind
        PhoneConn *old = 0;
        i32        n   = 0;
        for (i32 i = 0; i < SRV_CONNS; i++) {
            PhoneConn *q = &sv->conns[i];
            if (q!=p && q->step==SRV_STREAM && q->phone.id==p->phone.id) {
                n++;
                old = !old || q->since<old->since ? q : old;
            }
        }
        if (n >= SRV_STREAMS) {
            srvend(sv, old, scratch, "replaced", "this device has opened others since");
        }
        i64 seq  = jsonint(jsonget(j, "seq"), 0);
        p->sent  = seq>0 ? seq : 0;
        p->state = ST_LIST;
    }
    if (listonly) {
        srvhello(sv, p, scratch);
        return;
    }
    sidset(&p->sid, sid);
    p->key = hash(sid);
    if (p->what == REQ_STREAM) {
        p->state = ST_ASKS;
        srvwatch(sv);  // before it asks, to miss nothing after the reply
    }
    p->cmd = srvseen(sv, p, scratch, p->what==REQ_STREAM);
    if (!p->cmd) {
        p->sid = {};
        srverror(sv, p, scratch, 503, "Prospero is too busy: try again");
        srvwatch(sv);
    }
}

// A phone's requests get few places too, its streams aside, and its
// oldest makes room: it may have left that behind with a network.
static void srvroom(PhoneServer *sv, PhoneConn *p)
{
    PhoneConn *old = 0;
    i32        n   = 0;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *q = &sv->conns[i];
        if (q!=p && q->step!=SRV_STREAM && q->phone.id==p->phone.id) {
            n++;
            old = !old || q->since<old->since ? q : old;
        }
    }
    if (n >= SRV_EACH) {
        srvclose(sv, old);
    }
}

// The head of a request is whole, or can't be read: refuse it, or go on
// to its body.
static void srvhead(PhoneServer *sv, PhoneConn *p, Arena scratch)
{
    HttpAsk r = p->ask;
    if (r.state == HTTPREQ_BAD) {
        srverror(sv, p, scratch, r.status, httpreason(r.status));
        return;
    }
    i32 no = sv->url.ok ? httpnotours(&r, &sv->url, sv->now.addr!=0) : 0;
    if (!sv->url.ok) {
        srverror(sv, p, scratch, 503, srvoff);
        return;
    } else if (no) {
        srverror(sv, p, scratch, no, no==421 && sv->now.lanurl
                                   ? Str("open this by the computer's address, as Settings shows "
                                         "it under Mobile, not by a name") :
                                   no==421 ? Str("this isn't the address in [mobile] url") :
                                   sv->url.scheme=="https"
                                   ? Str("only Prospero's own page may ask this, over https")
                                   : Str("only Prospero's own page may ask this"));
        return;
    } else if (sv->now.closing) {
        srverror(sv, p, scratch, 503, srvcloses);
        return;
    } else if (r.method == "GET") {
        srvpage(sv, p, scratch, &r);
        return;
    } else if (r.method != "POST") {
        srverror(sv, p, scratch, 405, "only GET and POST");
        return;
    }
    p->what = r.target=="/pair"   ? REQ_PAIR :
              r.target=="/stream" ? REQ_STREAM :
              r.target=="/do"     ? REQ_DO :
              r.target=="/file"   ? REQ_FILE : REQ_NONE;
    if (!p->what) {
        srverror(sv, p, scratch, 404, "no such request");
        return;
    } else if (p->what == REQ_PAIR) {
        if (!srvpairing(sv, scratch, r.key)) {
            srverror(sv, p, scratch, 403, srvnocode);
            return;
        }
    } else {
        // Without pairing, whoever comes from elsewhere is let in. What
        // runs on this computer isn't: it may be the agent's, which would
        // then answer its own asks.
        p->phone = phonebykey(&sv->files, &p->perm, r.key);
        p->phone = sv->now.open && p->far && !p->phone.id.len && !p->phone.fault
                 ? phoneguest(&p->perm, p->far) : p->phone;
        if (p->phone.fault) {
            srverror(sv, p, scratch, 503, "this computer can't read its mobile devices now: try "
                                          "again");
            return;
        } else if (!p->phone.id.len) {
            srverror(sv, p, scratch, 401, srvnokey);
            return;
        }
        srvroom(sv, p);
        if (!guestname(p->phone.id).len) {
            phoneseen(&sv->files, scratch, &p->phone);
        }
        p->by = os_ticks(sv->os) + 30*sv->sec;
    }
    if (r.length < 0) {
        srverror(sv, p, scratch, 411, "the body needs its Content-Length");
        return;
    } else if (r.length > (p->what==REQ_PAIR ? SRV_PAIR : SRV_BODY)) {
        srverror(sv, p, scratch, 413, "the request is too long");
        return;
    }
    Str rest = cuthead(finish(&p->in), r.head);
    if (r.expect && rest.len<r.length) {
        srvwrite(sv, p, "HTTP/1.1 100 Continue\r\n\r\n");
    }
    p->step = SRV_BODIES;
    p->in   = Buf(&p->perm, (iz)r.length);
    print(&p->in, takehead(rest, rest.len<r.length ? rest.len : (iz)r.length));
}

static void srvinput(PhoneServer *sv, PhoneConn *p, Arena scratch, Str data)
{
    if (p->step == SRV_HEADS) {
        print(&p->in, data);
        p->ask = httpreq(finish(&p->in));
        data   = {};
        if (p->ask.state != HTTPREQ_MORE) {
            srvhead(sv, p, scratch);
        }
    }
    if (p->step == SRV_BODIES) {
        iz want = (iz)p->ask.length - p->in.len;
        print(&p->in, takehead(data, data.len<want ? data.len : want));
        if (p->in.len == p->ask.length) {
            srvrequest(sv, p, scratch);
        }
    }
}

// A connection comes. Those that give no key get few places, and the
// oldest of them makes room.
static void srvnew(PhoneServer *sv, u64 id, Conn *c)
{
    PhoneConn *p   = 0;
    PhoneConn *old = 0;
    i32        n   = 0;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *q = &sv->conns[i];
        if (!q->step) {
            p = p ? p : q;
        } else if (!q->phone.id.len) {
            n++;
            old = !old || q->since<old->since ? q : old;
        }
    }
    if (old && (!p || n>=SRV_NEW)) {
        srvclose(sv, old);
        p = p ? p : old;
    }
    Region *r = p ? os_reserve(sv->os, SRV_MEM) : 0;
    if (!r) {
        os_connclose(sv->os, c);
        return;
    }
    i64 now   = os_ticks(sv->os);
    p->step   = SRV_HEADS;
    p->id     = id;
    p->c      = c;
    p->port   = sv->port;
    p->far    = sv->addr ? os_connfar(sv->os, c) : 0;
    p->region = r;
    p->perm   = newarena(r);
    p->in     = Buf(&p->perm, (iz)HTTPREQ_HEAD + ((iz)64<<10));  // and what comes with it
    p->since  = now;
    p->tookat = now;
    p->by     = now + 10*sv->sec;
}

// What the engine or a connection has to say.
static void srvrecord(PhoneServer *sv, Arena scratch, Record r)
{
    switch (r.type) {
    case CONN_NEW: {
        Conn *c = 0;
        copybytes(&c, r.data.data, sizeof(c));
        srvnew(sv, r.id, c);
    } return;
    case CONN_DATA:
    case CONN_EOF:
        for (i32 i = 0; i < SRV_CONNS; i++) {
            PhoneConn *p = &sv->conns[i];
            if (p->step && p->id==r.id) {
                p->eof |= r.type == CONN_EOF;
                srvinput(sv, p, scratch, r.data);
                return;
            }
        }
        return;
    case PHONES_REPLY:
        srvreplied(sv, scratch, (i64)r.id, r.data);
        return;
    case PHONES_LIST: {
        Arena a      = newarena(sv->listmem);
        sv->list     = clone(&a, r.data);
        sv->listhash = hash(r.data);
        sv->listok   = 1;
    } return;
    }
    i64 seq = 0;
    if (r.type == PHONES_LOGGED) {
        copybytes(&seq, r.data.data, sizeof(seq));
    }
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (p->step != SRV_STREAM) {
            continue;
        }
        b32 mine = r.type==PHONES_STATE ? p->statecmd && (u64)p->statecmd==r.id
                                        : p->sid.len && p->key==r.id;
        if (r.type == PHONES_ENDED) {
            if (p->sid.len && p->top.len && sidstr(&p->top)==r.data) {
                srvend(sv, p, scratch, "unshared", "this session is no longer shared with mobile "
                                                   "devices");
            }
        } else if (!mine) {
            continue;
        } else if (r.type == PHONES_LOGGED) {
            p->upto = seq>p->upto ? seq : p->upto;
            if (p->state==ST_LIVE && !srvfeed(sv, p, scratch)) {
                p->state = ST_FEED;
            }
        } else if (p->state==ST_LIVE && srvfull(sv, p, SRV_FULL)) {
            p->state = ST_FEED;  // what it misses comes with its state anew
            sv->slow = 1;
        } else if (p->state==ST_LIVE && r.type==PHONES_STATE && !r.data.len) {
            srvnow(sv, p, scratch);
        } else if (p->state == ST_LIVE) {
            srvwrite(sv, p, r.data);
        }
    }
}

// Records were lost, the mailbox being full, and nobody knows which.
static void srvlost(PhoneServer *sv, Arena scratch)
{
    sv->listok = 0;
    sv->say.list++;
    sv->said = 0;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        b32 asks = p->step==SRV_WAITS || (p->step==SRV_STREAM && p->state!=ST_FEED);
        if (asks && p->what==REQ_STREAM && p->sid.len) {
            srvask(sv, p, scratch);
        } else if (p->src.len && p->path.len && (p->step==SRV_WAITS || p->step==SRV_FILE)) {
            p->cmd = 0;  // the part again (srvtick)
        }
    }
}

static void srvunlisten(PhoneServer *sv)
{
    if (sv->listener) {
        os_unlisten(sv->os, sv->listener);
        sv->listener = 0;
    }
}

// Follow what the engine wants. Returns 1 if that is to end. As it stops,
// the port stays taken to the last: commands may run still.
static b32 srvheed(PhoneServer *sv, Arena scratch)
{
    os_lock(&sv->lock);
    PhoneWant w = sv->want;
    os_unlock(&sv->lock);
    if (w.serial == sv->now.serial) {
        return 0;
    }
    sv->filesat = w.look!=sv->now.look ? 0 : sv->filesat;
    sv->now     = w;
    sv->url     = phoneurl({sv->now.url, sv->now.urllen});
    if (!w.listen || w.port!=sv->port || w.addr!=sv->addr) {
        srvunlisten(sv);
        sv->saw        = PHSRV_OFF;
        sv->unsure     = 0;
        sv->say.state  = PHSRV_OFF;
        sv->say.whylen = 0;
    }
    sv->listenat = sv->unsure ? sv->listenat : 0;  // at once, unless one that
                                                   // may be ending has it
    sv->said     = 0;
    for (i32 i = 0; (w.closing || w.quit) && i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (p->step == SRV_STREAM) {
            srvend(sv, p, scratch, "closing", srvcloses);
        }
    }
    return w.quit;
}

// A Prospero takes the port's lock before the port, and has it for as long
// as anything of it is there (os_listenport). So one that has the port,
// while nobody has the lock, is another program.
static void srvlisten(PhoneServer *sv, Arena scratch, i64 now)
{
    Os        *os   = sv->os;
    PhoneNews *n    = &sv->say;
    Str        path = phoneport(&sv->files, &scratch, sv->now.port);
    b32        dir  = phonesdir(&sv->files, scratch);
    iz         lock = -1;
    b32        ours = 0;
    b32        used = 0;
    for (i32 i = 0; dir && lock<0 && !ours && i<3; i++) {  // again if it was just let go of
        lock = os_lockfile(os, scratch, path);
        ours = lock<0 && os_lockheld(os, scratch, path);
    }
    sv->port     = sv->now.port;
    sv->addr     = sv->now.addr;
    sv->listener = ours ? 0 : os_listenport(os, sv->port, lock, sv->in, sv->listens++<<32,
                                            SRV_CONNS + SRV_CLOSING, &used, sv->addr);
    i32 state = sv->listener ? PHSRV_ON : ours ? PHSRV_OURS : used ? PHSRV_TAKEN : PHSRV_FAILED;
    Str err   = state==PHSRV_FAILED ? os_lasterr(os, &scratch) : Str{};
    if (sv->listener) {
        sv->unsure = 0;
    } else {
        if (lock >= 0) {
            os_unlockfile(os, lock);
        }

        // Its own connections may be in the way, if it was there before
        b32 own = 0;
        for (i32 i = 0; state!=PHSRV_FAILED && i < SRV_CONNS; i++) {
            PhoneConn *p = &sv->conns[i];
            if (p->step && p->port==sv->port) {
                srvclose(sv, p);
                own = 1;
            }
        }

        // Nor is it told of at once: another may just try for the port, for
        // which it takes the lock, and of one that was killed the system
        // frees the lock and the port one after the other
        sv->unsure   = own || state!=sv->saw;
        sv->saw      = state;
        sv->listenat = now + (sv->unsure        ? SEC/5   :
                              state==PHSRV_OURS ? sv->sec : 5*sv->sec);
        if (sv->unsure) {
            return;
        }
    }
    if (state==PHSRV_TAKEN && n->state!=state && phonesany(&sv->files, scratch)) {
        Str mark = phonepath(&sv->files, &scratch, "taken", {});
        os_write(os, scratch, mark, "");
    }
    err = utf8head(err, countof(n->why));
    if (n->state!=state || n->port!=sv->port || Str{n->why, n->whylen}!=err) {
        n->state  = state;
        n->port   = sv->port;
        n->whylen = keepstr(n->why, countof(n->why), err);
        sv->said  = 0;
    }
}

// Everything that time, or a phone's reading, brings about.
static void srvtick(PhoneServer *sv, Region *mem)
{
    Os *os   = sv->os;
    i64 now  = os_ticks(os);
    b32 look = now >= sv->filesat;
    b32 off  = !(sv->now.listen && sv->url.ok) && !sv->now.closing;
    if (sv->listener && os_listenused(os, sv->listener)) {
        srvunlisten(sv);  // as if it had been so from the start
        sv->listenat = 0;
    }
    if (sv->now.listen && !sv->now.closing && !sv->listener && now>=sv->listenat) {
        srvlisten(sv, newarena(mem), now);
    }
    sv->slow    = 0;
    sv->filesat = look ? now+sv->sec : sv->filesat;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (!p->step) {
            continue;
        }
        Arena scratch = newarena(mem);
        b32   ends    = off && p->step==SRV_STREAM;
        if ((look || ends) && p->phone.id.len && !srvpairs(sv, p, scratch)) {
            if (p->step == SRV_STREAM) {
                srvend(sv, p, scratch, "unpaired", "this device is no longer paired");
            } else if (p->step != SRV_ENDS) {
                p->dead = 1;
            }
        } else if (ends) {
            srvend(sv, p, scratch, "off", srvoff);
        }
        if (p->step==SRV_WAITS && p->what==REQ_STREAM && !p->cmd) {
            srvask(sv, p, scratch);  // as the engine was too busy (srvlost)
        } else if (p->step == SRV_STREAM) {
            b32 behind = p->state==ST_FEED && srvfull(sv, p, SRV_FULL/2);
            sv->slow |= behind;
            if ((p->state==ST_FEED && !behind && srvfeed(sv, p, scratch)) ||
                    (p->state==ST_ASKS && !p->cmd)) {
                srvask(sv, p, scratch);
            }
            srvlist(sv, p);
            if (now >= p->beat) {
                if (!srvfull(sv, p, 0)) {
                    srvwrite(sv, p, "\n");
                }
                p->beat = now + 20*sv->sec;
            }
            if (p->sid.len && now>=p->seenat) {
                p->seencmd = srvseen(sv, p, scratch, 0);
                p->seenat  = now + sv->keep;
            }
        } else if (p->src.len && p->path.len && (p->step==SRV_WAITS || p->step==SRV_FILE)) {
            b32 behind = srvfull(sv, p, SRV_FULL/2);
            sv->slow |= behind;
            if (!p->cmd && !behind) {
                srvread(sv, p, scratch);
            }
        } else if (p->step == SRV_FILE) {
            srvimage(sv, p, scratch);
        }

        // One that reads nothing for a minute is gone, and so is one
        // whose peer closed it, unless it only said that it sends no more
        iz left = os_connqueued(os, p->c);
        if (p->put-left>p->took || !left) {
            p->took   = p->put - left;
            p->tookat = now;
        }
        if (p->step==SRV_ENDS && !left && !p->by) {
            p->by = now + 5*sv->sec;
        }
        b32 asks = p->step==SRV_HEADS || p->step==SRV_BODIES;
        b32 over = p->eof && (asks || p->step==SRV_STREAM || (p->step==SRV_ENDS && !left));
        if (p->by && now>=p->by && p->step==SRV_BODIES) {
            srverror(sv, p, scratch, 408, "the request took too long");
        } else if (p->by && now>=p->by && p->step==SRV_WAITS) {
            p->sid = {};
            srverror(sv, p, scratch, 504, "Prospero doesn't answer: see whether it came through");
            srvwatch(sv);
        } else if (p->by && now>=p->by) {
            over = 1;
        }
        if (p->dead || over || now-p->tookat>=60*sv->sec) {
            srvclose(sv, p);
        }
    }
}

// When to look again, in ticks.
static i64 srvnext(PhoneServer *sv, i64 now)
{
    i64 r = sv->slow ? now+25*MS : I64MAX;
    if (sv->now.listen && !sv->now.closing && !sv->listener) {
        r = sv->listenat<r ? sv->listenat : r;
    }
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (!p->step) {
            continue;
        }
        r = p->by && p->by<r ? p->by : r;
        r = p->phone.id.len && sv->filesat<r ? sv->filesat : r;
        if (p->step == SRV_STREAM) {
            r = p->beat<r ? p->beat : r;
            r = p->sid.len && p->seenat<r ? p->seenat : r;
        } else if (p->step==SRV_ENDS && !p->by) {
            r = now+25*MS<r ? now+25*MS : r;  // until its peer has read it all
        }
    }
    return r;
}

// Tell the engine the news, if there are any.
static void srvtell(PhoneServer *sv)
{
    PhoneNews *n       = &sv->say;
    i32        streams = 0;
    i32        non     = 0;
    if (!sv->unsure && n->heard!=sv->now.serial) {
        n->heard = sv->now.serial;
        sv->said = 0;
    }
    for (i32 i = 0; i < SRV_CONNS; i++) {
        PhoneConn *p = &sv->conns[i];
        if (p->step != SRV_STREAM) {
            continue;
        }
        b32 has = 0;
        for (i32 k = 0; k < non; k++) {
            has |= Str{n->on[k], PHONE_IDLEN} == p->phone.id;
        }
        if (!has) {
            sv->said &= non<n->non && Str{n->on[non], PHONE_IDLEN}==p->phone.id;
            copybytes(n->on[non++], p->phone.id.data, PHONE_IDLEN);
        }
        streams++;
    }
    sv->said  &= n->streams==streams && n->non==non;
    sv->listok = sv->listok && streams;  // without one, the engine makes none
    n->streams = streams;
    n->non     = non;
    if (!sv->said) {
        sv->said = 1;
        os_lock(&sv->lock);
        n->serial++;
        sv->news = *n;
        os_unlock(&sv->lock);
        mailpoke(sv->engine);
    }
}

// What came as the server ends: the engine's last replies, and
// connections, which are too late.
static void srvlast(PhoneServer *sv)
{
    Mail m = mailtake(sv->in);
    for (Record r; (r = mailnext(&m)).ok;) {
        for (i32 i = 0; r.type==CONN_EOF && i<SRV_CONNS; i++) {
            sv->conns[i].eof |= sv->conns[i].id == r.id;
        }
        if (r.type == CONN_NEW) {
            Conn *c = 0;
            copybytes(&c, r.data.data, sizeof(c));
            os_connclose(sv->os, c);
        } else if (r.type == PHONES_REPLY) {
            srvreplied(sv, newarena(sv->scratch), (i64)r.id, r.data);
        }
    }
}

// The engine stopped: its last replies, and what was written, may still
// go out, for a moment. Then the port goes free.
static void srvquit(PhoneServer *sv)
{
    Os *os = sv->os;
    i64 by = os_ticks(os) + SEC/2;
    for (b32 left = 1; left;) {
        srvlast(sv);
        left = 0;
        for (i32 i = 0; os_ticks(os)<by && i<SRV_CONNS; i++) {
            PhoneConn *p = &sv->conns[i];
            left |= p->step==SRV_ENDS && !p->dead && (!p->eof || os_connqueued(os, p->c));
        }
        if (left) {
            mailwait(sv->in, 5);
        }
    }
    for (i32 i = 0; i < SRV_CONNS; i++) {
        if (sv->conns[i].step) {
            srvclose(sv, &sv->conns[i]);
        }
    }
    srvunlisten(sv);
    srvlast(sv);
    os_signal(&sv->done);
}

// One round: what came, then what time brings, then the news. What the
// engine wants comes first, since a phone may know of that already, as
// it comes with the code it was just given. Returns 1 if it is to end.
static b32 srvround(PhoneServer *sv)
{
    Mail m    = mailtake(sv->in);
    b32  over = srvheed(sv, newarena(sv->scratch));
    for (Record r; (r = mailnext(&m)).ok;) {
        srvrecord(sv, newarena(sv->scratch), r);
    }
    if (m.overflow) {
        srvlost(sv, newarena(sv->scratch));
    }
    if (!over) {
        srvtick(sv, sv->scratch);
        srvtell(sv);
    }
    return over;
}

static void srvthread(void *arg)
{
    PhoneServer *sv = (PhoneServer *)arg;
    while (!srvround(sv)) {
        i64 now  = os_ticks(sv->os);
        i64 next = srvnext(sv, now);
        i64 wait = next==I64MAX ? -1 : next<=now ? 0 : (next-now+MS-1)/MS;
        if (wait) {
            regiondecommit(sv->scratch, 0);
            mailwait(sv->in, wait<3600000 ? (i32)wait : 3600000);
        }
    }
    srvquit(sv);
}


// The engine's side

// A command that its phone named (once), and the reply it had
struct PhoneDone {
    u64     name;
    Str     reply;
    Region *mem;  // for the reply, made at the first need
};

struct Phones {
    PhoneServer *sv;         // made at the first need,
    b32          broken;     // or there was no memory for it: not again
    PhoneFiles   files;      // the engine's thread's
    Str          page;       // the zip with the page's files, or null
    i64          sec;        // ticks of the server's second
    PhoneWant    want;       // as last given,
    b32          given;      // unless it changed since
    PhoneNews    news;       // as last taken
    b32          paired;     // some phone is, as last looked,
    i64          netat;      // ticks: which address it has, as networks change
    i64          lookat;     // ticks: again, as other processes may pair
                             // and unpair them
    i64          asked;      // phone.pair, which waits for the server to
    i64          askedby;    // listen, until then in ticks, or 0
    i64          pairby;     // ticks: the pairing under way ends, or 0
    i64          pairuntil;  // likewise in epoch ms
    b32          cfgread;
    i64          cfgrev;     // of the settings in want
    u64          phones;     // which phones are paired (phonesany),
    u64          seen;       // and with the settings (phoneslook)
    i64          stayto;     // ticks: how long the port is kept as the
                             // engine stops (phonesstay)
    u32          rev;        // counts what changes in the shares,
    u32          countrev;   // as looked at (sharecount),
    i64          countat;    // ticks: again, as other processes share too,
    i64          scanat;     // and for those that they shared since

    // A command of the server's while it is handled, and a session whose
    // records go to that command's stream alone meanwhile
    i64          cmd;
    Session     *only;

    // The commands done last that had names, and that one's
    PhoneDone    done[SRV_DONE];
    u32          ndone;
    u64          cmdname;

    // The list of what is shared, as last sent
    u64          listsig;
    u64          listhash;
    u32          listn;
    i64          listat;     // ticks: looked at again
};

static Phones *newphones(Engine *e)
{
    Phones *ph = alloc<Phones>(&e->perm);
    Int     ms = parseint(os_getenv(e->os, &e->perm, "PROSPERO_TEST_PHONE_SEC_MS"));
    ph->sec    = ms.ok && ms.val>0 && ms.val<=10000 ? ms.val*MS : (i64)SEC;
    ph->scanat = os_ticks(e->os) + 60*ph->sec;
    ph->files  = phonefiles(e->os, &e->perm, e->statedir);
    ph->page   = phonezip();
    Str file   = os_getenv(e->os, &e->perm, "PROSPERO_TEST_PHONE_PAGE");
    if (file.len) {
        Arena a  = newarena(os_reserve(e->os, (iz)16<<20));  // for good
        ph->page = os_read(e->os, &a, file, (iz)8<<20).data;
    }
    return ph;
}

// The server, its thread started, or null.
static PhoneServer *newphoneserver(Engine *e)
{
    Os          *os  = e->os;
    b32          big = sizeof(void *) == 8;
    PhoneServer *sv  = alloc<PhoneServer>(&e->perm);
    sv->os       = os;
    sv->engine   = e->in;
    sv->in       = newmailbox(&e->perm, SRV_INBOX, 0, 0);
    sv->scratch  = os_reserve(os, (iz)1<<(big ? 32 : 26));
    sv->listmem  = os_reserve(os, SRV_INBOX);
    sv->sec      = e->phones->sec;
    sv->keep     = scaled(e, SHARE_KEEP);
    sv->files    = phonefiles(os, &e->perm, e->statedir);
    sv->page     = e->phones->page;
    sv->sessions = join(&e->perm, e->statedir, "sessions");
    sv->nextcmd  = (i64)1 << 52;  // far from any frontend's
    os_lockinit(&sv->lock);
    b32 ok = sv->in && sv->scratch && sv->listmem && os_eventinit(&sv->done) &&
             os_thread(os, srvthread, sv);
    return ok ? sv : 0;
}

// The largest record there is room for, at a frontend or the phones.
static iz emitmax(Engine *e)
{
    iz           max = mailmax(e->out);
    PhoneServer *sv  = e->phones ? e->phones->sv : 0;
    return sv && mailmax(sv->in)<max ? mailmax(sv->in) : max;
}

// Whether the command being handled is the server's own.
static b32 phonescmd(Engine *e, i64 id)
{
    return e->phones && e->phones->cmd && e->phones->cmd==id;
}

// Take the reply to it, and keep it if the command has a name. Returns 0
// if it's a frontend's.
static b32 phonesreply(Engine *e, i64 id, Str line)
{
    Phones *ph = e->phones;
    if (!phonescmd(e, id)) {
        return 0;
    }
    mailpost(ph->sv->in, PHONES_REPLY, (u64)id, line, 0);
    PhoneDone *d = &ph->done[ph->ndone%SRV_DONE];
    if (ph->cmdname && line.len<=SRV_REPLY/2) {
        d->mem = d->mem ? d->mem : os_reserve(e->os, SRV_REPLY);
        if (d->mem) {
            Arena a  = newarena(d->mem);
            d->reply = clone(&a, line);
            d->name  = ph->cmdname;
            ph->ndone++;
        }
    }
    return 1;
}

// Take a record that isn't in the log if it is for one stream alone, as
// it opens: no news to anyone else.
static b32 phonesonly(Session *s, Str line)
{
    Phones *ph = s->e->phones;
    if (!ph || !ph->only || ph->only!=s) {
        return 0;
    }
    mailpost(ph->sv->in, PHONES_STATE, (u64)ph->cmd, line, 0);
    return 1;
}

// Hand on a session's record if a phone has it open: whole, or if the
// log has it, only up to where it goes now (seq).
static void phonesrecord(Session *s, Str line, i64 seq)
{
    PhoneServer *sv = s->e->phones ? s->e->phones->sv : 0;
    if (!sv || !__atomic_load_n(&sv->nwatch, __ATOMIC_RELAXED) || !shared(s)) {
        return;
    }
    b32 has = 0;
    os_lock(&sv->lock);
    for (i32 i = 0; i < sv->nwatch; i++) {
        has |= sidstr(&sv->watch[i]) == s->sid;
    }
    os_unlock(&sv->lock);
    if (has && seq) {
        mailpost(sv->in, PHONES_LOGGED, hash(s->sid), {(u8 *)&seq, sizeof(seq)}, 0);
    } else if (has) {
        mailpost(sv->in, PHONES_LIVE, hash(s->sid), line, 0);
    }
}

// The shares changed: with sid, that session is no longer shared.
static void phonesshares(Engine *e, Str sid)
{
    Phones *ph = e->phones;
    if (ph) {
        ph->rev++;
        if (ph->sv && sid.len) {
            mailpost(ph->sv->in, PHONES_ENDED, 0, sid, 0);
        }
    }
}

// share {seen, state}: how a session stands that a phone opens, as open
// has it for a frontend, but for its log, which the server reads.
static void phonesopen(Session *s, Arena scratch, i64 id)
{
    Engine *e   = s->e;
    Phones *ph  = e->phones;
    Str     top = sharetop(s);
    Buf     b(&scratch, 512);
    EvOut   w = evbegin(&b, s->sid, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putstrkey(&w.json, "top", top);
    putintkey(&w.json, "lastseq", s->log.seq);
    emitreply(e, id, evend(&w));

    ph->only = s;
    sendsnapshot(s, scratch);
    live(s);
    sendqueue(s, scratch);  // empty too: it may show an older one
    u64 sig = s->sharesig;
    s->sharesig = 0;
    sharetell(s, scratch);
    s->sharesig = sig;  // the frontends hear of a change still
    ph->only = 0;
    mailpost(ph->sv->in, PHONES_STATE, (u64)id, {}, 0);
}

// What came of a read for the server.
static void phonesfiled(Engine *e, Arena scratch, i64 id, Str line, Str err)
{
    PhoneServer *sv = e->phones ? e->phones->sv : 0;
    if (err.len || !line.len) {
        line = replyline(&scratch, {}, os_time(e->os), id, 0,
                         err.len ? err : Str("cannot read the file"));
    }
    if (sv) {  // or it is lost, and asked for again (srvlost)
        mailpost(sv->in, PHONES_REPLY, (u64)id, line, 0);
    }
}

// The server's fs.read, which a worker does as any other (fscmd), but the
// reply is the server's.
static void phonesfile(Engine *e, Arena scratch, i64 id, Json *j, Str line)
{
    Str   mark = fsmarkpath(e, &scratch, jsonstr(jsonget(j, "path")));
    FsPut put  = {};
    put.id    = id;
    put.kind  = FSK_PHONE;
    put.run   = fsengine;
    put.arg   = line;
    put.paths = {&mark, 1, 1};
    Str why = srvcloses;
    if (!e->quitting) {
        FsPool *fs = enginefs(e);
        put.ctx = &e->fsenv;
        why     = {};
        if (fsput(fs, &put, &why, scratch)) {
            return;
        }
    }
    phonesfiled(e, scratch, id, {}, why);
}

// A command of the server's. One by the name of another that was done is
// that one, sent again as its reply was lost, and gets that. Not so a
// message, whose name the session knows for good (phonesends).
static void phonescommand(Engine *e, Arena scratch, i64 id, Str line)
{
    Phones *ph = e->phones;
    {
        Arena a     = scratch;
        Json *j     = jsonparse(&a, line).root;
        if (jsonstr(jsonget(j, "cmd")) == "fs.read") {
            phonesfile(e, a, id, j, line);  // srvread's: a phone's own isn't one (phonedo)
            return;
        }
        Str   once  = jsonstr(jsonget(j, "once"));
        b32   says  = jsonget(j, "text")->type != JSON_MISSING;
        ph->cmdname = once.len && !says ? phonesentname(phoneof(j), once) : 0;
    }
    for (i32 i = 0; ph->cmdname && i < SRV_DONE; i++) {
        if (ph->done[i].name == ph->cmdname) {
            mailpost(ph->sv->in, PHONES_REPLY, (u64)id, ph->done[i].reply, 0);
            return;
        }
    }
    ph->cmd = id;
    command(e, scratch, line);
    ph->cmd = 0;
}

// Tell the frontends that there is news of the phones (cmdphones), and
// who was just paired.
static void phonesnews(Engine *e, Arena scratch, Str paired)
{
    Buf   b(&scratch, 256);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_PHONES);
    if (paired.len) {
        putstrkey(&w.json, "paired", paired);
    }
    emit(e, evend(&w));
}

// The address that phones on this network open (listen).
static Str phonelanurl(Arena *a, PhoneWant *w)
{
    Buf b(a, 64);
    i32 port = w->port;
    print(&b, "http://");
    printipv4(&b, w->lan                ? w->lan :
                  w->addr!=LISTEN_ANY   ? w->addr : 0x7f000001);  // until there is a network
    putbyte(&b, ':');
    print(&b, (i64)port);
    return finish(&b);
}

// Take the settings, saying whether they differ from what is there.
static b32 phonescfg(Engine *e, Arena scratch, PhoneWant *w)
{
    u32 addr = listenaddr(trim(cfgget(e->cfg, "mobile", {}, "listen", 0)));
    b32 open = addr && cfgbool(trim(cfgget(e->cfg, "mobile", {}, "pairing", 0)))==0;
    Str url  = trim(cfgget(e->cfg, "mobile", {}, "url", 0));
    Int port = parseint(trim(cfgget(e->cfg, "mobile", {}, "port", 0)));
    i32 at   = port.ok && port.val>0 && port.val<=65535 ? (i32)port.val : (i32)PHONE_PORT;
    url = phoneurl(url).ok && url.len<=PHONE_URLMAX ? url : Str{};
    u32 lan = addr==LISTEN_ANY                 ? os_lanaddr(e->os) :
              addr && os_addrours(e->os, addr) ? addr : 0;
    b32 r = at!=w->port || addr!=w->addr || lan!=w->lan || open!=w->open;
    w->port = at;
    w->addr = addr;
    w->lan  = lan;
    w->open = open;
    w->lanurl = !url.len && addr;
    url = w->lanurl ? phonelanurl(&scratch, w) : url;
    r   = r || url!=Str{w->url, w->urllen};
    w->urllen = keepstr(w->url, countof(w->url), url);
    return r;
}

// Take up the settings, if they changed, or may come to another address
// now, as this computer changes networks.
static void phonesread(Engine *e, Arena scratch)
{
    Phones *ph  = e->phones;
    i64     now = os_ticks(e->os);
    b32     due = ph->want.addr && now>=ph->netat;
    ph->netat = due ? now+30*ph->sec : ph->netat;
    if (ph->cfgread && ph->cfgrev==e->cfg->rev && !due) {
        return;
    }
    ph->cfgread = 1;
    ph->cfgrev  = e->cfg->rev;
    if (phonescfg(e, scratch, &ph->want)) {
        ph->given  = 0;
        ph->lookat = 0;
    }
}

// Tell the server what is wanted of it now.
static void phonesgive(Phones *ph)
{
    ph->given = 1;
    ph->want.serial++;
    os_lock(&ph->sv->lock);
    ph->sv->want = ph->want;
    os_unlock(&ph->sv->lock);
    mailpoke(ph->sv->in);
}

static void phonespairoff(Phones *ph)
{
    ph->pairby      = 0;
    ph->pairuntil   = 0;
    ph->want.pairby = 0;
    ph->given       = 0;
}

// Why the server doesn't listen, once it failed to, or serves no phone,
// or else what to do about phones whose key another program may know, if
// there are any (known). Or null.
static Str phoneswhy(Phones *ph, Arena *a, b32 known)
{
    PhoneNews *n = &ph->news;
    Buf        b(a, 512);
    if (ph->broken) {
        return "out of memory for the mobile server";
    } else if (n->state == PHSRV_TAKEN) {
        print(&b, "another program has port ");
        print(&b, (i64)n->port);
        print(&b, " of this computer: one that the agent started, perhaps, or a Prospero with "
              "another state directory");
        print(&b, !ph->paired ? Str{} :
              ". It gets what a mobile device sends, its key too, and may leave a page of its "
              "own in the device's browser. Unpair each device that was used meanwhile, now. "
              "Once the program is gone, clear what that device's browser stored for the "
              "address, and pair it again");
    } else if (ph->paired && !ph->want.urllen) {
        print(&b, "[mobile] url gives no address for mobile devices, so none is served");
        if (n->state == PHSRV_ON) {
            print(&b, ", but Prospero has port ");
            print(&b, (i64)ph->want.port);
            print(&b, " for as long as one is paired");
        }
    } else if (n->state == PHSRV_OURS) {
        print(&b, "another Prospero has port ");
        print(&b, (i64)n->port);
        print(&b, " of this computer: mobile devices are paired there, if it has a [mobile] url");
    } else if (n->state == PHSRV_FAILED) {
        print(&b, "can't listen on port ");
        print(&b, (i64)n->port);
        print(&b, " of this computer: ");
        print(&b, Str{n->why, n->whylen});
    } else if (known && n->state==PHSRV_ON) {  // or it may be there still, which is news to come
        print(&b, "another program had the mobile port of this computer for a while. It got "
              "what a mobile device sent, its key too, and may have left a page of its own in "
              "the device's browser. Unpair each device that was used meanwhile, clear what "
              "its browser stored for the address, and pair it again");
    }
    return finish(&b);
}

// Why no phone comes to the address in listen now, or null.
static Str phonesnolan(Phones *ph, Arena *a)
{
    PhoneWant *w = &ph->want;
    if (!w->addr || w->lan) {
        return {};
    } else if (w->addr == LISTEN_ANY) {
        return "this computer is on no network now, for mobile devices to reach it there";
    }
    Buf b(a, 128);
    print(&b, "this computer doesn't have the address ");
    printipv4(&b, w->addr);
    print(&b, " ([mobile] listen) now, so no mobile device reaches it there");
    return finish(&b);
}

// Refuse the phone.pair that waits, if one does.
static void phonesunask(Engine *e, Arena scratch, Str err)
{
    Phones *ph = e->phones;
    if (ph->askedby) {
        ph->askedby = 0;
        reply(e, scratch, ph->asked, 0, err, {});
    }
}

static Str const phonesnourl =
    "set [mobile] url or listen first, the address at which mobile devices reach this computer";

// Answer the phone.pair that waits, once the server listens, or can't.
// There is no code before that: whoever else has the port would get it
// from the phone, and could then let go of the port and be paired by it.
static void phonesasked(Engine *e, Arena scratch, i64 now)
{
    Phones    *ph    = e->phones;
    PhoneWant *w     = &ph->want;
    b32        heard = ph->sv && ph->given && ph->news.heard==w->serial;
    u8         raw[16];
    if (!ph->askedby) {
        return;
    } else if (!w->urllen) {
        phonesunask(e, scratch, phonesnourl);
        return;
    } else if (ph->broken || (heard && ph->news.state>PHSRV_ON)) {
        Str why = phoneswhy(ph, &scratch, 0);
        phonesunask(e, scratch, why);
        return;
    } else if (!heard || ph->news.state!=PHSRV_ON) {
        if (now >= ph->askedby) {
            phonesunask(e, scratch, "the mobile server doesn't answer: try again");
        }
        return;
    } else if (Str none = phonesnolan(ph, &scratch); none.len && w->lanurl) {
        phonesunask(e, scratch, none);
        return;
    } else if (!os_randbytes(e->os, raw, sizeof(raw))) {
        phonesunask(e, scratch, "this computer gives no random numbers to make a code of");
        return;
    }
    Str code = base64url(&scratch, {raw, (iz)sizeof(raw)});
    Str sum  = cfgsha256(&scratch, code);
    copybytes(w->code, sum.data, countof(w->code));
    ph->askedby   = 0;
    ph->pairby    = now + PHONE_PAIRSEC*ph->sec;
    ph->pairuntil = os_time(e->os) + PHONE_PAIRSEC*ph->sec/MS;
    w->pairby     = ph->pairby;
    w->pair++;
    phonesgive(ph);  // before the phone may come with it
    phonesnews(e, scratch, {});

    Str url = {w->url, w->urllen};
    Str at  = concat(&scratch, endswith(url, "/") ? cuttail(url, 1) : url, "/#");
    Buf   b(&scratch, 1024);
    EvOut o = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&o.json, "id", ph->asked);
    putintkey(&o.json, "ok", 1);
    putstrkey(&o.json, "code", code);
    putstrkey(&o.json, "url", concat(&scratch, at, code));
    putintkey(&o.json, "until", ph->pairuntil);
    emitreply(e, ph->asked, evend(&o));
}

// A session as the list of what is shared shows it.
struct PhonesRow {
    Str      sid;
    Session *s;      // null if it isn't in memory
    i64      until;  // when sharing ends, or 0: a subagent, shared with
                     // the session above it
    Str      title;
    Str      cwd;
    Str      model;
    i64      at;     // when its log was last written
};

// Whether a session wants the user, works, or neither.
static Str phonesstate(Session *s)
{
    return !s || s->aside    ? Str("idle") :
           s->state==S_ASK    ? Str("ask") :
           s->state==S_PAUSED ? Str("paused") :
           busy(s)            ? Str("working") : Str("idle");
}

static PhonesRow phonesrow(Engine *e, Arena *a, Str sid, Session *s, i64 until)
{
    PhonesRow r   = {};
    Str       log = sidecarpath(a, e, sid, "events.jsonl");
    r.sid   = sid;
    r.s     = s;
    r.until = until;
    r.at    = os_stat(e->os, *a, log).mtime;
    if (s) {
        r.title = s->title;
        r.cwd   = s->cwd;
        r.model = s->model;
    } else {
        EvRec rec = evparse(a, loghead(e->os, a, log).head);
        r.title = sidecarget(e, a, sid, "title", 4096);
        r.cwd   = jsonstr(jsonget(rec.root, "cwd"));
        r.model = jsonstr(jsonget(rec.root, "model"));
    }
    return r;
}

static void putrow(JsonOut *w, PhonesRow r)
{
    Str state = phonesstate(r.s);
    putobject(w);
    putstrkey(w, "sid", r.sid);
    putstrkey(w, "title", r.title);
    putstrkey(w, "cwd", r.cwd);
    putstrkey(w, "model", r.model);
    putstrkey(w, "state", state);
    if (r.s && jobsrunning(r.s)) {
        putintkey(w, "jobs", jobsrunning(r.s));
    }
    if (state != "working") {
        putintkey(w, "at", r.at);  // while it works, this would never rest
    }
    if (r.until) {
        putintkey(w, "until", r.until);
    } else if (r.s) {
        putstrkey(w, "parent", r.s->psid);
        putintkey(w, "depth", r.s->depth);
    }
    Str why = phonesteer(r.s);
    if (r.s) {
        putintkey(w, "steer", !why.len);
    }
    if (why.len) {
        putstrkey(w, "why", why);
    }
    putend(w);
}

// The sessions shared, each followed by the subagents in memory that
// work for it, or did. One that another process has open is that one's
// to show.
static Str phoneslist(Engine *e, Arena *a)
{
    Slice<PhonesRow> rows = {};
    for (iz i = 0; i < e->shares.len; i++) {
        Share   *h = &e->shares[i];
        Session *s = findsession(e, h->sid);
        s = s && s->readonly ? 0 : s;  // to be opened for real (phonerefuse)
        if (!shareours(e, *a, h->sid)) {
            continue;
        }
        rows = push(a, rows, phonesrow(e, a, h->sid, s, h->used+sharelasts(e)));
        for (Session *k = e->sessions; k; k = k->next) {
            if (k->psid.len && !k->readonly && sharetop(k)==h->sid) {
                rows = push(a, rows, phonesrow(e, a, k->sid, k, 0));
            }
        }
    }
    Buf     b(a, 4096);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "sessions");
    putarray(&w);
    for (iz i = 0; i < rows.len; i++) {
        putrow(&w, rows[i]);
    }
    putend(&w);
    putend(&w);
    putbyte(&b, '\n');
    return finish(&b);
}

// What tells cheaply that the list may have changed.
static u64 phonessig(Engine *e)
{
    u64 r = e->phones->rev;
    for (Session *s = e->sessions; s; s = s->next) {
        if (shared(s)) {
            u64 v[] = {
                r, (u64)(uz)s, (u64)(uz)s->title.data, (u64)s->title.len,
                hash(phonesstate(s)), (u64)jobsrunning(s), s->sharesig,
            };
            r = hash({(u8 *)v, (iz)sizeof(v)});
        }
    }
    return r;
}

// Whether the server is to listen: always, while there is a url, or a
// phone is paired, or some other program could have the port in between.
// Nor does it stop before it knows that a pairing is over, as the url
// goes: it may be pairing a phone right now.
static b32 phoneson(Phones *ph)
{
    PhoneWant *w     = &ph->want;
    b32        knows = ph->given && ph->news.heard==w->serial;
    return w->urllen || ph->paired || (w->listen && !knows);
}

// The port that the agent's commands are to keep off, as another process
// may listen there for the phones, or 0 while there is nothing to it.
static i32 phonesport(Engine *e, Arena scratch)
{
    PhoneWant w = {};
    phonescfg(e, scratch, &w);
    PhoneFiles f = phonefiles(e->os, &scratch, e->statedir);
    return w.urllen || phonesany(&f, scratch) ? w.port : 0;
}

// Look which phones are paired, once it is time, as other processes pair
// and unpair some too. Whether that, or the settings, differ from the last
// time.
static b32 phoneslook(Engine *e, Arena scratch, i64 now)
{
    Phones    *ph = e->phones;
    PhoneWant *w  = &ph->want;
    if (now >= ph->lookat) {
        ph->paired = phonesany(&ph->files, scratch, &ph->phones);
        ph->lookat = ph->paired || w->urllen ? now+60*ph->sec : I64MAX;
    }
    u64 v[]  = {
        hash({w->url, w->urllen}), (u64)w->port, ph->phones, (u64)ph->paired,
        (u64)w->addr, (u64)w->lan, (u64)w->open,
    };
    u64 last = ph->seen;
    ph->seen = hash({(u8 *)v, (iz)sizeof(v)}) | 1;
    return last && ph->seen!=last;
}

// Give the server what it needs, make it at first need, and take what it
// has to say.
static void phonestick(Engine *e, Arena scratch)
{
    Phones *ph   = e->phones;
    i64     now  = os_ticks(e->os);
    b32     tell = 0;
    Str     who  = {};
    if (!e->stays || e->quitting) {
        return;
    }
    if (ph->sv) {
        os_lock(&ph->sv->lock);
        b32       fresh = ph->sv->news.serial != ph->news.serial;
        PhoneNews n     = fresh ? ph->sv->news : ph->news;
        os_unlock(&ph->sv->lock);
        if (fresh) {
            b32 pairs = n.pair != ph->news.pair;
            tell = pairs || n.state!=ph->news.state || n.non!=ph->news.non ||
                   n.port!=ph->news.port ||
                   Str{n.why, n.whylen}!=Str{ph->news.why, ph->news.whylen};
            for (i32 i = 0; !tell && i < n.non; i++) {
                tell = Str{n.on[i], PHONE_IDLEN} != Str{ph->news.on[i], PHONE_IDLEN};
            }
            ph->news   = n;
            ph->lookat = pairs ? 0 : ph->lookat;
            if (pairs && n.pair==ph->want.pair) {
                phonespairoff(ph);  // its code is used up
            }
            who = pairs ? Str{ph->news.paired, ph->news.pairedlen} : Str{};
        }
    }
    if (ph->pairby && now>=ph->pairby) {
        phonespairoff(ph);
        tell = 1;
    }
    phonesread(e, scratch);
    tell |= phoneslook(e, scratch, now);
    if (tell) {
        phonesnews(e, scratch, who);
    }
    PhoneWant *w = &ph->want;
    if (w->urllen && (ph->rev!=ph->countrev || now>=ph->countat)) {
        if (now >= ph->scanat) {
            ph->scanat = now + 60*ph->sec;
            sharescan(e, scratch);
        }
        i64 ours = sharecount(e, scratch);
        ph->countrev = ph->rev;
        ph->countat  = now + (ours<e->shares.len ? 5 : 60)*ph->sec;
    }
    if (phoneson(ph) && !ph->sv && !ph->broken) {
        ph->sv     = newphoneserver(e);
        ph->broken = !ph->sv;
    }
    phonesasked(e, scratch, now);
    if (phoneson(ph) != w->listen) {
        w->listen = !w->listen;
        ph->given = 0;
    }
    if (ph->sv && !ph->given) {
        phonesgive(ph);
    }

    if (ph->sv && ph->news.streams) {
        b32 anew = ph->news.list != ph->listn;
        u64 sig  = phonessig(e);
        if (anew || sig!=ph->listsig || now>=ph->listat) {
            Str line = phoneslist(e, &scratch);
            u64 h    = hash(line);
            if (anew || h!=ph->listhash) {
                mailpost(ph->sv->in, PHONES_LIST, 0, line, 0);
            }
            ph->listsig  = sig;
            ph->listhash = h;
            ph->listn    = ph->news.list;
            ph->listat   = now + 5*ph->sec;
        }
    }
}

// When phonestick has something to do by itself, in ticks.
static i64 phonesnext(Engine *e)
{
    Phones *ph = e->phones;
    i64     r  = I64MAX;
    if (e->quitting) {
        return ph->stayto>os_ticks(e->os) ? ph->stayto : r;
    } else if (!e->stays) {
        return r;
    } else if (!ph->cfgread) {
        return 0;  // as the engine starts
    }
    r = ph->pairby ? ph->pairby : r;
    r = ph->askedby && ph->askedby<r ? ph->askedby : r;
    r = ph->lookat<r ? ph->lookat : r;
    r = ph->want.addr && ph->netat<r ? ph->netat : r;
    r = ph->want.urllen && ph->countat<r ? ph->countat : r;
    r = ph->sv && ph->news.streams && ph->listat<r ? ph->listat : r;
    return r;
}

// The engine begins to stop, and refuses what is new from here on: the
// phones hear why first.
static void phonesclosing(Engine *e, Arena scratch)
{
    Phones *ph = e->phones;
    phonesunask(e, scratch, "the engine is stopping");
    ph->want.closing = 1;
    if (ph->sv) {
        phonesgive(ph);
    }
}

// Whether the engine, which has nothing else to do before it stops, waits
// a little yet with the port in hand. Commands were just killed, which
// takes them a moment (a few ms), and one that tried for the port all the
// while would have it for the rest of that.
static b32 phonesstay(Engine *e)
{
    Phones *ph  = e->phones;
    i64     now = os_ticks(e->os);
    if (!ph->stayto && ph->sv && ph->news.state==PHSRV_ON) {
        ph->stayto = now + 100*MS;
    }
    return now < ph->stayto;
}

// The engine stops, and the server first, which lets the port go.
static void phonesquit(Engine *e)
{
    Phones *ph = e->phones;
    ph->want.quit = 1;
    if (ph->sv) {
        phonesgive(ph);
        os_wait(&ph->sv->done, 1000);
    }
}

// phones: whether any needs to be paired (open), and else which are
// connected (guests), those paired, whether each is connected, when another program
// was found at the port that may know its key (taken), and how the server
// is. phone.pair {on}: a code for one more, for two minutes, and with it
// the address that the phone opens, once the server listens (phonesasked).
// phone.rename {which, name} and phone.revoke {which}, by a phone's id or
// name.
static void cmdphones(Engine *e, Arena scratch, i64 id, i32 cmd, Json *j)
{
    e->phones->netat = 0;
    phonesread(e, scratch);
    Phones *ph    = e->phones;
    Str     which = jsonstr(jsonget(j, "which"));
    Str     err   = {};
    if (cmd==CMD_PHONERENAME || cmd==CMD_PHONEREVOKE) {
        Str   name = jsonstr(jsonget(j, "name"));
        Str   pid  = {};
        Arena a    = carve(&scratch, 1<<16);
        err = phonechange(&ph->files, &a, scratch, which,
                          cmd==CMD_PHONERENAME ? &name : 0, &pid);
        ph->want.look++;  // the server's phones may be fewer
        ph->given  = 0;
        ph->lookat = 0;
        if (!err.len) {
            phoneslook(e, scratch, os_ticks(e->os));  // told of below
        }
    } else if (cmd == CMD_PHONEPAIR) {
        b32 on = jsonflag(jsonget(j, "on"), 1);
        phonesunask(e, scratch, on ? Str("another code was asked for since")
                                   : Str("the pairing was called off"));
        phonespairoff(ph);
        if (on && !e->stays) {
            err = "this Prospero doesn't serve mobile devices";
        } else if (on && !ph->want.urllen) {
            err = phonesnourl;
        } else if (on) {
            ph->asked   = id;
            ph->askedby = os_ticks(e->os) + 5*(i64)SEC;
            return;  // answered once the server listens (phonestick)
        }
    }
    if (err.len) {
        reply(e, scratch, id, 0, err, {});
        return;
    } else if (cmd != CMD_PHONES) {
        phonesnews(e, scratch, {});
    }
    Buf   b(&scratch, 1024);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    if (cmd == CMD_PHONES) {
        Phone *list  = phonelist(&ph->files, &scratch);
        i64    taken = phonestaken(&ph->files, scratch);
        b32    known = 0;
        for (Phone *p = list; p; p = p->next) {
            known |= phoneknown(p, taken);
        }
        Str url = {ph->want.url, ph->want.urllen};
        Str why = phoneswhy(ph, &scratch, known);
        why = why.len ? why : phonesnolan(ph, &scratch);
        putstrkey(&w.json, "url", endswith(url, "/") ? cuttail(url, 1) : url);
        putintkey(&w.json, "port", ph->want.port);
        putintkey(&w.json, "listens", ph->news.state==PHSRV_ON && ph->news.port==ph->want.port);
        putintkey(&w.json, "page", ph->page.len>0);
        if (why.len) {
            putstrkey(&w.json, "why", why);
        }
        if (ph->pairby) {
            putintkey(&w.json, "pairing", ph->pairuntil);
        }
        if (ph->want.open) {
            putintkey(&w.json, "open", 1);
            putstrkey(&w.json, "lan", phonelanurl(&scratch, &ph->want));
            putkey(&w.json, "guests");
            putarray(&w.json);
            for (i32 i = 0; i < ph->news.non; i++) {
                Str name = guestname({ph->news.on[i], PHONE_IDLEN});
                if (name.len) {
                    putstr(&w.json, name);
                }
            }
            putend(&w.json);
        }
        putkey(&w.json, "phones");
        putarray(&w.json);
        for (Phone *p = list; p; p = p->next) {
            b32 on = 0;
            for (i32 i = 0; i < ph->news.non; i++) {
                on |= Str{ph->news.on[i], PHONE_IDLEN} == p->id;
            }
            putobject(&w.json);
            putphone(&w.json, p, taken);
            putintkey(&w.json, "on", on);
            putend(&w.json);
        }
        putend(&w.json);
    }
    emitreply(e, id, evend(&w));
}
