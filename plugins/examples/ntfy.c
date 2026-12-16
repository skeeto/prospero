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
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef long long           i64;
typedef int                 b32;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define countof(a)      (iz)(sizeof(a) / sizeof(*(a)))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("ntfy.json");

enum {
    SESSIONS_MAX = 256,       // sessions remembered, the least recent forgotten
    SID_MAX      = 64,        // a session id's bytes
    NAME_MAX     = 120,       // a session's name's bytes, as shown
    DETAIL_MAX   = 400,       // an ask's detail's bytes, as shown
    HEAD_MAX     = 1 << 14,   // a response head's JSON
    ERROR_MAX    = 1 << 10,   // an error response's bytes logged
    TIMEOUT_MS   = 10000,     // a notification's request
};


// Memory and strings

typedef struct {
    byte *beg;
    byte *end;
} Arena;

// Room for count bytes, not zeroed: each use fills its own.
static u8 *allocbytes(Arena *a, iz count)
{
    if (count > a->end - a->beg) {
        __builtin_trap();  // out of memory: the call fails
    }
    u8 *r = (u8 *)a->beg;
    a->beg += count;
    return r;
}

typedef struct {
    u8 *data;
    iz  len;
} Str;

static b32 equals(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {
        if (a.data[i] != b.data[i]) {
            return 0;
        }
    }
    return 1;
}

static b32 startswith(Str s, Str prefix)
{
    return s.len>=prefix.len && equals((Str){s.data, prefix.len}, prefix);
}

static Str clone(Arena *a, Str s)
{
    Str r = s;
    r.data = allocbytes(a, s.len);
    if (r.len) __builtin_memcpy(r.data, s.data, (uz)r.len);
    return r;
}

// s cut to at most max bytes, at a UTF-8 boundary.
static Str cututf8(Str s, iz max)
{
    if (s.len > max) {
        s.len = max;
        for (; s.len && (s.data[s.len]&0xc0)==0x80; s.len--) {}
    }
    return s;
}

// The last part of a path, either separator.
static Str basename(Str s)
{
    for (; s.len && (s.data[s.len-1]=='/' || s.data[s.len-1]=='\\'); s.len--) {}
    iz i = s.len;
    for (; i && s.data[i-1]!='/' && s.data[i-1]!='\\'; i--) {}
    Str r = {s.data+i, s.len-i};
    return r;
}

// A setting's bool, as Prospero's own are written, else dflt.
static b32 parsebool(Str s, b32 dflt)
{
    static Str yes[] = {S("true"), S("yes"), S("on"), S("1")};
    static Str no[]  = {S("false"), S("no"), S("off"), S("0")};
    for (iz i = 0; i < countof(yes); i++) {
        if (equals(s, yes[i])) return 1;
        if (equals(s, no[i]))  return 0;
    }
    return dflt;
}

// A decimal integer, or 0 if s is not one.
static i64 parseint(Str s)
{
    i64 r = 0;
    if (!s.len || s.len>18) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]<'0' || s.data[i]>'9') {
            return 0;
        }
        r = r*10 + (s.data[i] - '0');
    }
    return r;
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


// Output

typedef struct {
    u8 *buf;
    iz  len;
    iz  cap;
    b32 err;  // ran out of room
} Out;

static Out newout(Arena *a, iz cap)
{
    Out o = {};
    o.buf = allocbytes(a, cap);
    o.cap = cap;
    return o;
}

static Str outstr(Out *o)
{
    Str r = {o->buf, o->len};
    return r;
}

static void print(Out *o, Str s)
{
    if (o->err || s.len>o->cap-o->len) {
        o->err = 1;
        return;
    }
    if (s.len) __builtin_memcpy(o->buf+o->len, s.data, (uz)s.len);
    o->len += s.len;
}

static void printbyte(Out *o, u8 c)
{
    Str s = {&c, 1};
    print(o, s);
}

static void printi64(Out *o, i64 x)
{
    u8  tmp[24];
    u8 *end = tmp + sizeof(tmp);
    u8 *beg = end;
    i64 t   = x<0 ? x : -x;  // negative, to reach the minimum
    do {
        *--beg = (u8)('0' - t%10);
    } while (t /= 10);
    if (x < 0) {
        *--beg = '-';
    }
    Str s = {beg, end-beg};
    print(o, s);
}

// s as a JSON string, quoted and escaped.
static void printjson(Out *o, Str s)
{
    static u8 hex[] = "0123456789abcdef";
    printbyte(o, '"');
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (c=='"' || c=='\\') {
            printbyte(o, '\\');
            printbyte(o, c);
        } else if (c < 0x20) {
            print(o, S("\\u00"));
            printbyte(o, hex[c>>4]);
            printbyte(o, hex[c&15]);
        } else {
            printbyte(o, c);
        }
    }
    printbyte(o, '"');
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


// Prospero

static Str input(Arena *a, i32 len)
{
    Str r = {};
    r.data = allocbytes(a, len);
    r.len  = prospero_input(r.data, len);
    return r;
}

// The string at JSON Pointer ptr in doc, null if there is none.
static Str jsontext(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                 (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, r.data, len);
    return r;
}

// The JSON text of the value at JSON Pointer ptr in doc, null if none.
static Str jsonraw(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                               (i32)ptr.len, r.data, len);
    return r;
}

static void logstr(i32 level, Str s)
{
    prospero_log(level, s.data, (i32)s.len);
}


// Settings

static struct {
    Str server;     // without a trailing /
    Str topic;
    b32 hastoken;
    b32 turns;
    b32 subagents;
} conf;

int prospero_init(int len)
{
    static byte heap[1<<16];
    static byte keep[1<<10];  // conf's strings, for the instance's life
    Arena a    = {heap, heap+sizeof(heap)};
    Arena perm = {keep, keep+sizeof(keep)};
    Str   in   = input(&a, len);

    Str server = jsontext(&a, in, S("/config/server"));
    for (; server.len && server.data[server.len-1]=='/'; server.len--) {}
    server = server.len ? server : S("https://ntfy.sh");
    if (server.len>200 ||
            (!startswith(server, S("https://")) && !startswith(server, S("http://")))) {
        static byte why[] = "setting.server must be an ntfy server's address, "
                            "as https://ntfy.sh";
        prospero_reply(why, sizeof(why)-1);
        return 1;
    }
    Str topic = jsontext(&a, in, S("/config/topic"));
    if (!topicword(topic)) {
        static byte why[] = "setting.topic must be an ntfy topic: 1 to 64 letters, "
                            "digits, - and _";
        prospero_reply(why, sizeof(why)-1);
        return 1;
    }
    conf.server    = clone(&perm, server);
    conf.topic     = clone(&perm, topic);
    conf.turns     = parsebool(jsontext(&a, in, S("/config/turns")), 1);
    conf.subagents = parsebool(jsontext(&a, in, S("/config/subagents")), 0);

    Str secrets = jsonraw(&a, in, S("/secrets"));
    for (i32 i = 0;; i++) {
        Arena t   = a;
        Out   ptr = newout(&t, 16);
        printbyte(&ptr, '/');
        printi64(&ptr, i);
        Str   name = jsontext(&t, secrets, outstr(&ptr));
        if (!name.data) {
            break;
        }
        conf.hastoken |= equals(name, S("token"));
    }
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
    printbyte(&u, '/');

    Out q = newout(&scratch, 512 + 6*u.len);
    print(&q, S("{\"method\": \"POST\", \"url\": "));
    printjson(&q, outstr(&u));
    print(&q, S(", \"headers\": {\"content-type\": \"application/json\""));
    if (conf.hastoken) {
        print(&q, S(", \"authorization\": \"Bearer {{token}}\""));
    }
    print(&q, S("}, \"timeout\": "));
    printi64(&q, TIMEOUT_MS);
    printbyte(&q, '}');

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

    i32 h = prospero_http_open(q.buf, (i32)q.len, b.buf, (i32)b.len);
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

    u8 *hbuf   = allocbytes(&scratch, HEAD_MAX);
    i32 hlen   = prospero_http_head(h, hbuf, HEAD_MAX);
    Str head   = {hbuf, hlen>0 && hlen<=HEAD_MAX ? hlen : 0};
    Str status = jsonraw(&scratch, head, S("/status"));
    if (!equals(status, S("200"))) {
        Out o = newout(&scratch, 64 + ERROR_MAX);
        print(&o, S("ntfy answered "));
        print(&o, status.len ? status : S("nothing"));
        u8 *body = allocbytes(&scratch, ERROR_MAX);
        i32 n    = status.len ? prospero_http_read(h, body, ERROR_MAX) : 0;
        if (n > 0) {
            print(&o, S(": "));
            print(&o, cututf8((Str){body, n}, ERROR_MAX/2));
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
    i64 ts       = parseint(jsonraw(&scratch, rec, S("/ts")));
    i64 deadline = parseint(jsonraw(&scratch, rec, S("/deadline")));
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

static byte heap[1<<20];  // each call's scratch, from empty

int prospero_on_record(int len)
{
    Arena scratch = {heap, heap+sizeof(heap)};
    Str   in      = input(&scratch, len);

    Str dropped = jsonraw(&scratch, in, S("/dropped"));
    if (dropped.len && !equals(dropped, S("0"))) {
        Out o = newout(&scratch, 64);
        print(&o, S("records dropped, their notifications with them: "));
        print(&o, dropped);
        logstr(PROSPERO_WARN, outstr(&o));
    }

    Str      rec = jsonraw(&scratch, in, S("/record"));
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
