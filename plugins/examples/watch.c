// watch: the agent watches a background job's output for lines it wants
//
// It offers the tool watch {job, patterns, ignore_case?, once?, stop?}.
// Once a call to it ends well, the plugin reads that job's output, its
// output so far included, in whole lines, and when lines contain any of
// the patterns it leaves the agent a notice listing them, which starts a
// turn if the session is idle (within [tools] auto_resume). While one of
// its notices waits unread in a session, lines that match are gathered
// for the next, so an agent hears of a chatty job once per request at
// most. A watch ends with its job, at its first match with once, or
// with stop.
//
// A tool call runs in a worker instance, and records in the plugin's
// main one, so the main instance learns of a watch from the records of
// the call (tool.start's arguments, then tool.end's status), and the
// worker only checks the call and answers it. The job's output comes
// from prospero_job_read, by offset; job.out records only say that more
// has come, and job.end that no more will. Its watches live in the main
// instance's memory: reloading the plugin, or a call of it that fails,
// forgets them.
//
// No settings: enable it with
//
//     [plugin watch]
//     path = /path/to/watch.wasm
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o watch.wasm watch.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef long long           i64;
typedef int                 b32;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define countof(a)      (iz)(sizeof(a) / sizeof(*(a)))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("watch.json");

enum {
    WATCHES_MAX  = 32,        // watches at once, in every session
    PATTERNS_MAX = 8,         // a watch's patterns
    PATTERN_MAX  = 200,       // a pattern's bytes
    SID_MAX      = 64,        // a session id's bytes
    CALL_MAX     = 128,       // a call id's bytes
    ARGS_MAX     = 1 << 13,   // a watch call's arguments, as JSON
    CALLS_MAX    = 16,        // watch calls started, not yet ended
    SESSIONS_MAX = 64,        // sessions whose notices are counted
    ENDED_MAX    = 64,        // jobs remembered as ended
    LINE_KEEP    = 4096,      // a line's bytes matched, the rest skipped
    SHOW_LINES   = 8,         // matching lines a notice shows, per job
    SHOW_MAX     = 300,       // and the bytes of each
    READ_CHUNK   = 1 << 16,   // bytes asked of prospero_job_read at once
    READ_BUDGET  = 1 << 20,   // read for a record, the rest at the next
    NOTICE_MAX   = 1 << 14,   // a notice's bytes, as Prospero takes them
};


// Strings and output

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

static u8 lower(u8 c)
{
    return c>='A' && c<='Z' ? c + ('a' - 'A') : c;
}

// Whether s contains pat, with ASCII letters in either case if icase.
static b32 contains(Str s, Str pat, b32 icase)
{
    for (iz i = 0; i+pat.len <= s.len; i++) {
        iz k = 0;
        for (; k < pat.len; k++) {
            u8 a = s.data[i+k];
            u8 b = pat.data[k];
            if (icase ? lower(a)!=lower(b) : a!=b) {
                break;
            }
        }
        if (k == pat.len) {
            return 1;
        }
    }
    return 0;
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

// A decimal integer from JSON text, or -1 if it is not one.
static i64 parseint(Str s)
{
    i64 r = 0;
    if (!s.len || s.len>18) {
        return -1;
    }
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]<'0' || s.data[i]>'9') {
            return -1;
        }
        r = r*10 + (s.data[i] - '0');
    }
    return r;
}

typedef struct {
    u8 *buf;
    iz  len;
    iz  cap;
    b32 err;  // ran out of room
} Out;

static void print(Out *o, Str s)
{
    if (o->err || s.len>o->cap-o->len) {
        o->err = 1;
        return;
    }
    if (s.len) __builtin_memcpy(o->buf+o->len, s.data, (uz)s.len);
    o->len += s.len;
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

static Str outstr(Out *o)
{
    Str r = {o->buf, o->len};
    return r;
}

static void logstr(i32 level, Str s)
{
    prospero_log(level, s.data, (i32)s.len);
}


// JSON, from the handler's input or a document of the plugin's

// prospero_json_text's result for ptr, in doc, or the input if doc is
// null: the string's length, though it is copied only if it fits.
static i32 jtext(Str doc, Str ptr, u8 *dst, i32 cap)
{
    return doc.data
        ? prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data, (i32)ptr.len, dst, cap)
        : prospero_json_text(PROSPERO_INPUT, (char *)ptr.data, (i32)ptr.len, dst, cap);
}

// The string at ptr, copied to dst (cap bytes): its length, or -1 if
// none fits there.
static i32 text(Str doc, Str ptr, u8 *dst, i32 cap)
{
    i32 n = jtext(doc, ptr, dst, cap);
    return n>=0 && n<=cap ? n : -1;
}

// The JSON text of the value at ptr, as text does it.
static i32 raw(Str doc, Str ptr, u8 *dst, i32 cap)
{
    i32 n = doc.data
        ? prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data, (i32)ptr.len, dst, cap)
        : prospero_json_raw(PROSPERO_INPUT, (char *)ptr.data, (i32)ptr.len, dst, cap);
    return n>=0 && n<=cap ? n : -1;
}

// The integer at ptr, or -1.
static i64 rawint(Str doc, Str ptr)
{
    u8  b[24];
    i32 n = raw(doc, ptr, b, (i32)sizeof(b));
    Str s = {b, n<0 ? 0 : n};
    return parseint(s);
}

static b32 rawtrue(Str doc, Str ptr)
{
    u8  b[8];
    i32 n = raw(doc, ptr, b, (i32)sizeof(b));
    Str s = {b, n<0 ? 0 : n};
    return equals(s, S("true"));
}

// "/patterns/I" in ptr's room.
static Str patternptr(u8 *room, Str prefix, i32 i)
{
    Out o = {room, 0, 64, 0};
    print(&o, prefix);
    printi64(&o, i);
    return outstr(&o);
}

// A call's patterns, from prefix ("/patterns/") on: their count, else
// a negative count to say why not (PAT_*).
enum {
    PAT_NONE  = -1,  // none given
    PAT_MANY  = -2,  // more than PATTERNS_MAX
    PAT_LONG  = -3,  // one past PATTERN_MAX bytes
    PAT_EMPTY = -4,  // an empty one
    PAT_TYPE  = -5,  // one not a string
};

typedef struct {
    u8  data[PATTERN_MAX];
    i32 len;
} Pattern;

static i32 patterns(Str doc, Str prefix, Pattern *pats)
{
    i32 n = 0;
    for (;; n++) {
        u8  room[64];
        Str ptr = patternptr(room, prefix, n);
        u8  tmp[PATTERN_MAX];
        i32 len = jtext(doc, ptr, tmp, PATTERN_MAX);
        if (len == PROSPERO_ENOTFOUND) {
            break;
        } else if (n == PATTERNS_MAX) {
            return PAT_MANY;
        } else if (len < 0) {
            return PAT_TYPE;
        } else if (len > PATTERN_MAX) {
            return PAT_LONG;
        } else if (!len) {
            return PAT_EMPTY;
        }
        __builtin_memcpy(pats[n].data, tmp, (uz)len);
        pats[n].len = len;
    }
    return n ? n : PAT_NONE;
}


// Watches, and what the main instance knows of sessions and jobs

typedef struct {
    b32     used;
    u8      sid[SID_MAX];
    i32     sidlen;
    i64     job;
    Pattern pats[PATTERNS_MAX];
    i32     npats;
    b32     icase;
    b32     once;
    i64     off;        // the job's output read so far
    u8      line[LINE_KEEP];
    i32     linelen;    // the line so far, past which its bytes are skipped
    i64     lineoff;    // where it began in the output
    u8      shown[SHOW_LINES][SHOW_MAX];  // the matches not yet told
    i32     shownlen[SHOW_LINES];
    i32     nshown;
    i64     more;       // past those
    i64     firstoff;   // where the first of them began
    b32     ended;      // the job ended: no more comes
    b32     hit;        // once, and it matched: no more is read
} Watch;

typedef struct {
    b32 used;
    u8  call[CALL_MAX];
    i32 calllen;
    u8  sid[SID_MAX];
    i32 sidlen;
    u8  args[ARGS_MAX];
    i32 argslen;
} Call;

typedef struct {
    u8  sid[SID_MAX];
    i32 sidlen;
    i32 waiting;    // its notices not yet read
    i64 used;       // when last needed, in records
} Session;

typedef struct {
    u8  sid[SID_MAX];
    i32 sidlen;
    i64 job;
} Ended;

static Watch   watches[WATCHES_MAX];
static Call    calls[CALLS_MAX];
static Session sessions[SESSIONS_MAX];
static Ended   ended[ENDED_MAX];
static i32     nended;
static i64     nrecords;
static u8      myname[64];  // as Prospero names it, in notices' records
static i32     mynamelen;
static u8      chunk[READ_CHUNK];

static Str sidof(u8 *sid, i32 len)
{
    Str s = {sid, len};
    return s;
}

static Watch *findwatch(Str sid, i64 job)
{
    for (i32 i = 0; i < WATCHES_MAX; i++) {
        Watch *w = watches + i;
        if (w->used && w->job==job && equals(sidof(w->sid, w->sidlen), sid)) {
            return w;
        }
    }
    return 0;
}

// The session sid's count of notices, made if new (forgetting the one
// least recently needed), or null if its id is too long.
static Session *session(Str sid)
{
    if (!sid.len || sid.len>SID_MAX) {
        return 0;
    }
    Session *s = sessions;
    for (i32 i = 0; i < SESSIONS_MAX; i++) {
        Session *c = sessions + i;
        if (c->sidlen && equals(sidof(c->sid, c->sidlen), sid)) {
            c->used = nrecords;
            return c;
        } else if (c->used < s->used) {
            s = c;
        }
    }
    __builtin_memset(s, 0, sizeof(*s));
    s->used = nrecords;
    __builtin_memcpy(s->sid, sid.data, (uz)sid.len);
    s->sidlen = (i32)sid.len;
    return s;
}

static b32 hasended(Str sid, i64 job)
{
    for (i32 i = 0; i < ENDED_MAX && i < nended; i++) {
        Ended *e = ended + i;
        if (e->job==job && equals(sidof(e->sid, e->sidlen), sid)) {
            return 1;
        }
    }
    return 0;
}

static void markended(Str sid, i64 job)
{
    if (sid.len > SID_MAX) {
        return;
    }
    Ended *e = ended + nended++%ENDED_MAX;
    __builtin_memcpy(e->sid, sid.data, (uz)sid.len);
    e->sidlen = (i32)sid.len;
    e->job    = job;
}


// Reading a job's output

// A line of w's output ended: matched, with escape sequences left out
// and a carriage return's line as a terminal shows it.
static void endline(Watch *w, i64 next)
{
    static u8 clean[LINE_KEEP];
    iz n = 0;
    for (i32 i = 0; i < w->linelen; i++) {
        u8 c = w->line[i];
        if (c == 0x1b) {
            if (i+1<w->linelen && w->line[i+1]=='[') {
                for (i += 2; i<w->linelen && (w->line[i]<0x40 || w->line[i]>0x7e); i++) {}
            } else {
                i++;
            }
        } else if (c == '\r') {
            n = i+1<w->linelen ? 0 : n;  // what follows writes over it
        } else {
            clean[n++] = c;
        }
    }
    Str line = {clean, n};
    w->linelen = 0;
    i64 at = w->lineoff;
    w->lineoff = next;

    b32 match = 0;
    for (i32 k = 0; k<w->npats && !match; k++) {
        Str pat = {w->pats[k].data, w->pats[k].len};
        match = contains(line, pat, w->icase);
    }
    if (!match) {
        return;
    }
    if (!w->nshown && !w->more) {
        w->firstoff = at;
    }
    if (w->nshown < SHOW_LINES) {
        Str shown = cututf8(line, SHOW_MAX);
        __builtin_memcpy(w->shown[w->nshown], shown.data, (uz)shown.len);
        w->shownlen[w->nshown++] = (i32)shown.len;
    } else {
        w->more++;
    }
    w->hit = w->once;
}

// Read what more of w's job's output there is, a READ_BUDGET of it at
// most; with final, it ended, so a last line without its newline is a
// line too.
static void scan(Watch *w, b32 final)
{
    i64 read = 0;
    while (!w->hit && read<READ_BUDGET) {
        i32 n = prospero_job_read((char *)w->sid, w->sidlen, w->job, w->off,
                                  chunk, (i32)sizeof(chunk));
        if (n == PROSPERO_ENOTFOUND) {
            w->ended = 1;  // its session is gone, or the job
            return;
        } else if (n <= 0) {
            if (n < 0) {
                logstr(PROSPERO_WARN, S("watch: prospero_job_read failed"));
            }
            break;
        }
        for (i32 i = 0; i<n && !w->hit; i++) {
            if (chunk[i] == '\n') {
                endline(w, w->off + i + 1);
            } else if (w->linelen < LINE_KEEP) {
                w->line[w->linelen++] = chunk[i];
            }
        }
        w->off += n;
        read   += n;
    }
    if (final && !w->hit && w->linelen) {
        endline(w, w->off);
    }
}

// What w has to tell, to o: its matches, and whether it is over.
static void tell(Out *o, Watch *w)
{
    i64 count = w->nshown + w->more;
    print(o, S("Job "));
    printi64(o, w->job);
    if (count) {
        print(o, S(": "));
        printi64(o, count);
        print(o, count==1 ? S(" new line matches, at byte ") :
                            S(" new lines match, from byte "));
        printi64(o, w->firstoff);
        print(o, S(" of its output:\n"));
        for (i32 i = 0; i < w->nshown; i++) {
            Str line = {w->shown[i], w->shownlen[i]};
            print(o, S("  "));
            print(o, line);
            print(o, S("\n"));
        }
        if (w->more) {
            print(o, S("(and "));
            printi64(o, w->more);
            print(o, S(" more after these: job_output reads them)\n"));
        }
    } else {
        print(o, S(":\n"));
    }
    if (w->hit) {
        print(o, S("That was the first match, so the watch is over.\n"));
    } else if (w->ended) {
        print(o, S("The job has ended, and the watch with it.\n"));
    }
}

// Tell session sid what its watches have found, in one notice, unless
// one waits unread: then it is gathered for the next. A watch that is
// over goes once told, or at once with nothing to tell.
static void flush(Str sid)
{
    Session *s = session(sid);
    if (!s || s->waiting) {
        return;
    }
    static u8 buf[NOTICE_MAX];
    static u8 part[NOTICE_MAX];
    Out o = {buf, 0, NOTICE_MAX, 0};
    b32 told[WATCHES_MAX] = {0};
    for (i32 i = 0; i < WATCHES_MAX; i++) {
        Watch *w = watches + i;
        if (!w->used || !equals(sidof(w->sid, w->sidlen), sid)) {
            continue;
        } else if (!w->nshown && !w->more) {
            w->used = !w->ended && !w->hit;  // over, with nothing to tell
            continue;
        }
        Out p = {part, 0, NOTICE_MAX, 0};
        print(&p, o.len ? S("\n") : S(""));
        tell(&p, w);
        print(&o, outstr(&p));
        if (o.err) {
            o.len -= p.len;  // no room: in the next notice
            o.err  = 0;
            break;
        }
        told[i] = 1;
    }
    if (!o.len) {
        return;
    }
    i32 r = prospero_notify((char *)sid.data, (i32)sid.len, o.buf, (i32)o.len,
                            PROSPERO_WAKE);
    if (r == PROSPERO_ENOTFOUND || r == PROSPERO_EDENIED) {
        // Nobody to tell: the session's watches go
        for (i32 i = 0; i < WATCHES_MAX; i++) {
            Watch *w = watches + i;
            w->used = w->used && !equals(sidof(w->sid, w->sidlen), sid);
        }
        return;
    } else if (r) {
        logstr(PROSPERO_WARN, S("watch: prospero_notify failed; told at the next record"));
        return;
    }
    s->waiting++;
    for (i32 i = 0; i < WATCHES_MAX; i++) {
        Watch *w = watches + i;
        if (told[i]) {
            w->nshown = 0;
            w->more   = 0;
            w->used   = !w->ended && !w->hit;
        }
    }
}


// The calls, as their records tell them

// A watch call ended well: its watch begun, or stopped.
static void apply(Call *c)
{
    Str sid  = sidof(c->sid, c->sidlen);
    Str args = {c->args, c->argslen};
    i64 job  = rawint(args, S("/job"));
    if (job <= 0) {
        return;
    }
    Watch *w = findwatch(sid, job);
    if (rawtrue(args, S("/stop"))) {
        if (w) {
            w->used = 0;
        }
        return;
    }
    if (!w) {
        for (i32 i = 0; !w && i<WATCHES_MAX; i++) {
            w = watches[i].used ? 0 : watches+i;
        }
    }
    if (!w) {
        logstr(PROSPERO_WARN, S("watch: too many watches; this one is left out"));
        return;
    }
    __builtin_memset(w, 0, sizeof(*w));
    w->npats = patterns(args, S("/patterns/"), w->pats);
    if (w->npats <= 0) {
        return;  // the worker refused it, so the call didn't end well
    }
    w->used = 1;
    __builtin_memcpy(w->sid, sid.data, (uz)sid.len);
    w->sidlen = (i32)sid.len;
    w->job    = job;
    w->icase  = rawtrue(args, S("/ignore_case"));
    w->once   = rawtrue(args, S("/once"));
    b32 over  = hasended(sid, job);
    scan(w, over);
    w->ended |= over;
    flush(sid);
}

static Call *findcall(Str sid, Str call)
{
    for (i32 i = 0; i < CALLS_MAX; i++) {
        Call *c = calls + i;
        if (c->used && equals(sidof(c->call, c->calllen), call) &&
                equals(sidof(c->sid, c->sidlen), sid)) {
            return c;
        }
    }
    return 0;
}

int prospero_init(int len)
{
    (void)len;
    i32 n = text((Str){0}, S("/plugin"), myname, (i32)sizeof(myname));
    mynamelen = n<0 ? 0 : n;
    return 0;
}

int prospero_on_record(int len)
{
    (void)len;
    Str none = {0};
    nrecords++;
    if (rawint(none, S("/dropped")) > 0) {
        // A notice's record may be among those dropped: none is taken
        // to wait, rather than one forever
        for (i32 i = 0; i < SESSIONS_MAX; i++) {
            sessions[i].waiting = 0;
        }
    }

    u8  evb[32], sidb[SID_MAX], callb[CALL_MAX];
    i32 evn  = text(none, S("/record/ev"), evb, (i32)sizeof(evb));
    i32 sidn = text(none, S("/record/sid"), sidb, (i32)sizeof(sidb));
    if (evn<0 || sidn<=0) {
        return 0;
    }
    Str ev  = {evb, evn};
    Str sid = {sidb, sidn};

    if (equals(ev, S("tool.start"))) {
        u8  name[16];
        i32 n = text(none, S("/record/name"), name, (i32)sizeof(name));
        Str nm = {name, n<0 ? 0 : n};
        if (!equals(nm, S("watch"))) {
            return 0;
        }
        Call *c = 0;
        for (i32 i = 0; !c && i<CALLS_MAX; i++) {
            c = calls[i].used ? 0 : calls+i;
        }
        c = c ? c : calls;  // all taken: one long gone, surely
        c->calllen = text(none, S("/record/call"), c->call, CALL_MAX);
        c->argslen = text(none, S("/record/args"), c->args, ARGS_MAX);
        c->used    = c->calllen>0 && c->argslen>0;
        __builtin_memcpy(c->sid, sid.data, (uz)sid.len);
        c->sidlen = (i32)sid.len;

    } else if (equals(ev, S("tool.end"))) {
        i32 n = text(none, S("/record/call"), callb, (i32)sizeof(callb));
        Str call = {callb, n<0 ? 0 : n};
        Call *c = n>0 ? findcall(sid, call) : 0;
        if (c) {
            u8  st[16];
            i32 k = text(none, S("/record/status"), st, (i32)sizeof(st));
            Str status = {st, k<0 ? 0 : k};
            c->used = 0;
            if (equals(status, S("ok"))) {
                apply(c);
            }
        }

    } else if (equals(ev, S("job.out")) || equals(ev, S("job.end"))) {
        b32 end = equals(ev, S("job.end"));
        i64 job = rawint(none, S("/record/job"));
        if (end) {
            markended(sid, job);
        }
        Watch *w = findwatch(sid, job);
        if (w) {
            scan(w, end);
            w->ended |= end;
            flush(sid);
        }

    } else if (equals(ev, S("notice"))) {
        u8  who[64];
        i32 n = text(none, S("/record/plugin"), who, (i32)sizeof(who));
        Str from = {who, n<0 ? 0 : n};
        Session *s = n>0 && equals(from, sidof(myname, mynamelen)) ? session(sid) : 0;
        if (s && s->waiting) {
            s->waiting--;
            flush(sid);
        }
    }
    return 0;
}


// The tool: the call checked and answered here, in a worker; the main
// instance does the watching

static int reply(Str s, int code)
{
    prospero_reply(s.data, (i32)s.len);
    return code;
}

int prospero_tool(int len)
{
    (void)len;
    static u8 buf[1 << 12];
    Out o    = {buf, 0, sizeof(buf), 0};
    Str none = {0};
    u8  sidb[SID_MAX];
    i32 sidn = text(none, S("/sid"), sidb, (i32)sizeof(sidb));
    i64 job  = rawint(none, S("/input/job"));
    if (sidn <= 0) {
        return reply(S("watch: no session to watch for"), 1);
    } else if (job <= 0) {
        return reply(S("Give job, the background job's number."), 1);
    }
    u8  probe[1];
    i32 r = prospero_job_read((char *)sidb, sidn, job, 0, probe, 0);
    if (r == PROSPERO_ENOTFOUND) {
        print(&o, S("There is no background job "));
        printi64(&o, job);
        print(&o, S(" in this session."));
        return reply(outstr(&o), 1);
    } else if (r < 0) {
        return reply(S("watch: couldn't read the job's output"), 1);
    }
    if (rawtrue(none, S("/input/stop"))) {
        print(&o, S("Job "));
        printi64(&o, job);
        print(&o, S(" is no longer watched."));
        return reply(outstr(&o), 0);
    }

    static Pattern pats[PATTERNS_MAX];
    i32 n = patterns(none, S("/input/patterns/"), pats);
    switch (n) {
    case PAT_NONE:
        return reply(S("Give patterns: the strings a line may contain."), 1);
    case PAT_MANY:
        return reply(S("Give at most 8 patterns."), 1);
    case PAT_LONG:
        return reply(S("A pattern may have at most 200 bytes."), 1);
    case PAT_EMPTY:
        return reply(S("A pattern may not be empty."), 1);
    case PAT_TYPE:
        return reply(S("Give patterns as an array of strings."), 1);
    }
    print(&o, S("Watching job "));
    printi64(&o, job);
    print(&o, S(" for lines containing "));
    for (i32 i = 0; i < n; i++) {
        Str pat = {pats[i].data, pats[i].len};
        print(&o, i==0 ? S("\"") : i+1==n ? S(" or \"") : S(", \""));
        print(&o, pat);
        print(&o, S("\""));
    }
    print(&o, rawtrue(none, S("/input/ignore_case")) ? S(", in either case") : S(""));
    print(&o, S(", its output so far included. "));
    print(&o, rawtrue(none, S("/input/once")) ? S("At the first match") : S("When lines match"));
    print(&o, S(", you get a notice listing them, which starts a new turn if yours "
                "has ended: if there is nothing else to do, end your turn now."));
    return reply(outstr(&o), 0);
}
