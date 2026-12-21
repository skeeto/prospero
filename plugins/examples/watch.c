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
#include "../prospero_util.h"

prospero_manifest("watch.json");

enum {
    PATTERNS_LIMIT = 8,         // a watch's patterns, as the tool says
    PATTERN_LIMIT  = 200,       // a pattern's bytes, as it says too
    SHOW_LINES     = 8,         // matching lines a notice shows, per job
    SHOW_CUT       = 300,       // and the bytes shown of each
    READ_CHUNK     = 1 << 16,   // bytes asked of prospero_job_read at once
    READ_BUDGET    = 1 << 20,   // read for a record, the rest at the next
    NOTICE_LIMIT   = 1 << 14,   // Prospero's limit on a notice's bytes
};


// Strings

// Whether s contains pat, with ASCII letters in either case if icase.
static b32 matches(Str s, Str pat, b32 icase)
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

// A call's patterns: their count in len, else a negative len to say why
// not (PAT_*).
enum {
    PAT_NONE  = -1,  // none given
    PAT_MANY  = -2,  // more than PATTERNS_LIMIT
    PAT_LONG  = -3,  // one past PATTERN_LIMIT bytes
    PAT_EMPTY = -4,  // an empty one
    PAT_TYPE  = -5,  // one not a string
};

typedef struct {
    Str *data;
    i32  len;
} Patterns;

// The patterns of the array at ptr in doc, made in a.
static Patterns patterns(Arena *a, Str doc, Str ptr)
{
    Patterns r = {};
    r.data = new(a, PATTERNS_LIMIT, Str);
    for (;; r.len++) {
        Str at  = jsonelem(a, ptr, r.len);
        Str pat = jsontext(a, doc, at);
        if (!pat.data && !jsonraw(a, doc, at).data) {
            break;
        } else if (r.len == PATTERNS_LIMIT) {
            r.len = PAT_MANY;
            return r;
        } else if (!pat.data) {
            r.len = PAT_TYPE;
            return r;
        } else if (pat.len > PATTERN_LIMIT) {
            r.len = PAT_LONG;
            return r;
        } else if (!pat.len) {
            r.len = PAT_EMPTY;
            return r;
        }
        r.data[r.len] = pat;
    }
    r.len = r.len ? r.len : PAT_NONE;
    return r;
}


// What the main instance knows of watches, calls, sessions and jobs,
// for its life: what a call keeps goes in perm, by keep. Nothing kept
// is freed: a watch or a call that's over is unlinked from its list,
// and its memory stays used.

typedef struct Watch Watch;
struct Watch {
    Watch   *next;
    Str      sid;
    i64      job;
    Patterns pats;
    b32      icase;
    b32      once;
    i64      off;       // the job's output read so far
    u8      *line;      // the line so far, then room to read into
    iz       linelen;
    iz       linecap;
    i64      lineoff;   // where it began in the output
    Str      shown[SHOW_LINES];  // the matches not yet told, each with room
    i32      nshown;    //  for SHOW_CUT bytes
    i64      more;      // past those
    i64      firstoff;  // where the first of them began
    b32      ended;     // the job ended: no more comes
    b32      hit;       // once, and it matched: no more is read
    b32      told;      // in the notice being sent
};

typedef struct Call Call;
struct Call {
    Call *next;
    Str   sid;
    Str   call;
    Str   args;     // as JSON
};

typedef struct Session Session;
struct Session {
    Session *child[4];
    Str      sid;
    i32      waiting;   // its notices not yet read
};

typedef struct Ended Ended;
struct Ended {
    Ended *next;
    Str    sid;
    i64    job;
};

static Arena    perm;
static Str      myname;     // as Prospero names it, in notices' records
static Watch   *watches;
static Call    *calls;      // watch calls started, not yet ended
static Session *sessions;   // those notified
static Ended   *ended;      // jobs that have ended

// Keep what's allocated in scratch so far, a copy of perm taken when
// the call began, for the life of the instance.
static void keep(Arena *scratch)
{
    perm.beg = scratch->beg;
}

static Watch *findwatch(Str sid, i64 job)
{
    for (Watch *w = watches; w; w = w->next) {
        if (w->job==job && equals(w->sid, sid)) {
            return w;
        }
    }
    return 0;
}

static void unwatch(Watch *w)
{
    for (Watch **p = &watches; *p; p = &(*p)->next) {
        if (*p == w) {
            *p = w->next;
            return;
        }
    }
}

// The session sid, made in a if new and a isn't null.
static Session *session(Str sid, Arena *a)
{
    Session **m = &sessions;
    for (u64 h = hash64(sid); *m; h <<= 2) {
        if (equals(sid, (*m)->sid)) {
            return *m;
        }
        m = &(*m)->child[h>>62];
    }
    if (a) {
        *m = new(a, 1, Session);
        (*m)->sid = sid;
    }
    return *m;
}

// No notice is taken to wait, in any session.
static void unwait(Session *s)
{
    if (s) {
        s->waiting = 0;
        for (i32 i = 0; i < 4; i++) {
            unwait(s->child[i]);
        }
    }
}

static b32 hasended(Str sid, i64 job)
{
    for (Ended *e = ended; e; e = e->next) {
        if (e->job==job && equals(e->sid, sid)) {
            return 1;
        }
    }
    return 0;
}

// Note that session sid's job ended, sid allocated in scratch.
static void markended(Arena *scratch, Str sid, i64 job)
{
    Ended *e = new(scratch, 1, Ended);
    e->sid  = sid;
    e->job  = job;
    e->next = ended;
    ended   = e;
    keep(scratch);
}


// Reading a job's output

// A line of w's output ended, next its end's offset: matched, with
// escape sequences left out and a carriage return's line as a terminal
// shows it.
static void endline(Arena scratch, Watch *w, Str raw, i64 next)
{
    Str line = {};
    line.data = allocbytes(&scratch, raw.len);
    for (iz i = 0; i < raw.len; i++) {
        u8 c = raw.data[i];
        if (c == 0x1b) {
            if (i+1<raw.len && raw.data[i+1]=='[') {
                for (i += 2; i<raw.len && (raw.data[i]<0x40 || raw.data[i]>0x7e); i++) {}
            } else {
                i++;
            }
        } else if (c == '\r') {
            line.len = i+1<raw.len ? 0 : line.len;  // what follows writes over it
        } else {
            line.data[line.len++] = c;
        }
    }
    i64 at = w->lineoff;
    w->lineoff = next;

    b32 match = 0;
    for (i32 k = 0; k<w->pats.len && !match; k++) {
        match = matches(line, w->pats.data[k], w->icase);
    }
    if (!match) {
        return;
    }
    if (!w->nshown && !w->more) {
        w->firstoff = at;
    }
    if (w->nshown < SHOW_LINES) {
        Str  shown = cututf8(line, SHOW_CUT);
        Str *dst   = w->shown + w->nshown++;
        if (shown.len) __builtin_memcpy(dst->data, shown.data, (uz)shown.len);
        dst->len = shown.len;
    } else {
        w->more++;
    }
    w->hit = w->once;
}

// Read what more of w's job's output there is, a READ_BUDGET of it at
// most, into the line so far, whose room grows, kept, as it needs; with
// final, it ended, so a last line without its newline is a line too.
// What a carriage return writes over is let go of as it comes, so that
// a progress line that never ends doesn't pile up.
static void scan(Arena *scratch, Watch *w, b32 final)
{
    i64 read = 0;
    while (!w->hit && read<READ_BUDGET) {
        if (w->linecap-w->linelen < READ_CHUNK) {
            iz  cap  = w->linecap + (w->linecap>READ_CHUNK ? w->linecap : READ_CHUNK);
            u8 *line = allocbytes(scratch, cap);
            if (w->linelen) __builtin_memcpy(line, w->line, (uz)w->linelen);
            w->line    = line;
            w->linecap = cap;
            keep(scratch);
        }
        i32 n = prospero_job_read((char *)w->sid.data, (i32)w->sid.len, w->job,
                                  w->off, w->line+w->linelen, READ_CHUNK);
        if (n == PROSPERO_ENOTFOUND) {
            w->ended = 1;  // its session is gone, or the job
            return;
        } else if (n <= 0) {
            if (n < 0) {
                logstr(PROSPERO_WARN, S("watch: prospero_job_read failed"));
            }
            break;
        }

        i64 base = w->off - w->linelen;  // line[0]'s offset in the output
        iz  beg  = 0;
        iz  end  = w->linelen + n;
        for (iz i = w->linelen; i<end && !w->hit; i++) {
            if (w->line[i] == '\n') {
                Str line = {w->line+beg, i-beg};
                endline(*scratch, w, line, base+i+1);
                beg = i + 1;
            }
        }
        for (iz i = end-2; i >= beg; i--) {
            if (w->line[i] == '\r') {
                beg = i + 1;  // written over
                break;
            }
        }
        w->linelen = end - beg;
        if (beg && w->linelen) {
            __builtin_memmove(w->line, w->line+beg, (uz)w->linelen);
        }
        w->off += n;
        read   += n;
    }
    if (final && !w->hit && w->linelen) {
        Str line = {w->line, w->linelen};
        endline(*scratch, w, line, w->off);
        w->linelen = 0;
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
            print(o, S("  "));
            print(o, w->shown[i]);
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
static void flush(Arena *scratch, Str sid)
{
    Session *s = session(sid, 0);
    if (!s) {
        s = session(sid, scratch);
        keep(scratch);
    }
    if (s->waiting) {
        return;
    }

    Out o = newout(scratch);
    for (Watch **p = &watches; *p;) {
        Watch *w = *p;
        if (!equals(w->sid, sid)) {
            p = &w->next;
            continue;
        } else if (!w->nshown && !w->more) {
            if (w->ended || w->hit) {
                *p = w->next;  // over, with nothing to tell
            } else {
                p = &w->next;
            }
            continue;
        }
        iz mark = o.len;
        print(&o, o.len ? S("\n") : S(""));
        tell(&o, w);
        if (o.len > NOTICE_LIMIT) {
            o.len = mark;  // no room: in the next notice
            break;
        }
        w->told = 1;
        p = &w->next;
    }
    if (!o.len) {
        return;
    }

    i32 r = prospero_notify((char *)sid.data, (i32)sid.len, o.data, (i32)o.len,
                            PROSPERO_WAKE);
    b32 gone = r==PROSPERO_ENOTFOUND || r==PROSPERO_EDENIED;  // nobody to tell
    if (!r) {
        s->waiting++;
    } else if (!gone) {
        logstr(PROSPERO_WARN, S("watch: prospero_notify failed; told at the next record"));
    }
    for (Watch **p = &watches; *p;) {
        Watch *w    = *p;
        b32    told = w->told && !r;
        w->told = 0;
        if (!equals(w->sid, sid)) {
            p = &w->next;
        } else if (gone || (told && (w->ended || w->hit))) {
            *p = w->next;  // the session's watches go, or this one is over
        } else {
            if (told) {
                w->nshown = 0;
                w->more   = 0;
            }
            p = &w->next;
        }
    }
}


// The calls, as their records tell them

// A watch call ended well: its watch begun, or stopped.
static void apply(Arena *scratch, Call *c)
{
    i64 job = jsonint(*scratch, c->args, S("/job"), -1);
    if (job <= 0) {
        return;
    }
    Watch *old = findwatch(c->sid, job);
    if (old) {
        unwatch(old);  // stopped, or begun again
    }
    if (jsonbool(*scratch, c->args, S("/stop"), 0)) {
        return;
    }
    Patterns pats = patterns(scratch, c->args, S("/patterns"));
    if (pats.len <= 0) {
        return;  // the worker refused it, so the call didn't end well
    }

    Watch *w = new(scratch, 1, Watch);
    w->sid   = c->sid;
    w->job   = job;
    w->pats  = pats;
    w->icase = jsonbool(*scratch, c->args, S("/ignore_case"), 0);
    w->once  = jsonbool(*scratch, c->args, S("/once"), 0);
    for (i32 i = 0; i < SHOW_LINES; i++) {
        w->shown[i].data = allocbytes(scratch, SHOW_CUT);
    }
    Watch **tail = &watches;
    for (; *tail; tail = &(*tail)->next) {}
    *tail = w;
    keep(scratch);

    b32 over = hasended(c->sid, job);
    scan(scratch, w, over);
    w->ended |= over;
    flush(scratch, c->sid);
}

int prospero_init(int len)
{
    (void)len;  // read in place (INPUT)
    perm   = newarena();
    myname = jsontext(&perm, INPUT, S("/plugin"));
    return 0;
}

// Each record's call keeps, in perm, what it learns for later ones, and
// the little allocated before that, as ev and sid, along with it.
int prospero_on_record(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    if (jsonint(scratch, INPUT, S("/dropped"), 0) > 0) {
        // A notice's record may be among those dropped: none is taken
        // to wait, rather than one forever
        unwait(sessions);
    }

    Str ev  = jsontext(&scratch, INPUT, S("/record/ev"));
    Str sid = jsontext(&scratch, INPUT, S("/record/sid"));
    if (!sid.len) {
        return 0;
    }

    if (equals(ev, S("tool.start"))) {
        if (!equals(jsontext(&scratch, INPUT, S("/record/name")), S("watch"))) {
            return 0;
        }
        Call *c = new(&scratch, 1, Call);
        c->sid  = sid;
        c->call = jsontext(&scratch, INPUT, S("/record/call"));
        c->args = jsontext(&scratch, INPUT, S("/record/args"));
        if (c->call.len && c->args.len) {
            c->next = calls;
            calls   = c;
            keep(&scratch);
        }

    } else if (equals(ev, S("tool.end"))) {
        Str call = jsontext(&scratch, INPUT, S("/record/call"));
        for (Call **p = &calls; *p; p = &(*p)->next) {
            Call *c = *p;
            if (equals(c->call, call) && equals(c->sid, sid)) {
                *p = c->next;
                if (equals(jsontext(&scratch, INPUT, S("/record/status")), S("ok"))) {
                    apply(&scratch, c);
                }
                break;
            }
        }

    } else if (equals(ev, S("job.out")) || equals(ev, S("job.end"))) {
        b32 end = equals(ev, S("job.end"));
        i64 job = jsonint(scratch, INPUT, S("/record/job"), -1);
        if (end) {
            markended(&scratch, sid, job);
        }
        Watch *w = findwatch(sid, job);
        if (w) {
            scan(&scratch, w, end);
            w->ended |= end;
            flush(&scratch, sid);
        }

    } else if (equals(ev, S("notice"))) {
        Str      from = jsontext(&scratch, INPUT, S("/record/plugin"));
        Session *s    = from.len && equals(from, myname) ? session(sid, 0) : 0;
        if (s && s->waiting) {
            s->waiting--;
            flush(&scratch, sid);
        }
    }
    return 0;
}


// The tool: the call checked and answered here, in a worker; the main
// instance does the watching

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    Out   o       = newout(&scratch);
    Str   sid     = jsontext(&scratch, INPUT, S("/sid"));
    i64   job     = jsonint(scratch, INPUT, S("/input/job"), -1);
    if (!sid.len) {
        return reply(S("watch: no session to watch for"), 1);
    } else if (job <= 0) {
        return reply(S("Give job, the background job's number."), 1);
    }
    u8  probe[1];
    i32 r = prospero_job_read((char *)sid.data, (i32)sid.len, job, 0, probe, 0);
    if (r == PROSPERO_ENOTFOUND) {
        print(&o, S("There is no background job "));
        printi64(&o, job);
        print(&o, S(" in this session."));
        return reply(outstr(&o), 1);
    } else if (r < 0) {
        return reply(S("watch: couldn't read the job's output"), 1);
    }
    if (jsonbool(scratch, INPUT, S("/input/stop"), 0)) {
        print(&o, S("Job "));
        printi64(&o, job);
        print(&o, S(" is no longer watched."));
        return reply(outstr(&o), 0);
    }

    Patterns pats = patterns(&scratch, INPUT, S("/input/patterns"));
    switch (pats.len) {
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
    for (i32 i = 0; i < pats.len; i++) {
        print(&o, i==0 ? S("\"") : i+1==pats.len ? S(" or \"") : S(", \""));
        print(&o, pats.data[i]);
        print(&o, S("\""));
    }
    print(&o, jsonbool(scratch, INPUT, S("/input/ignore_case"), 0) ? S(", in either case") : S(""));
    print(&o, S(", its output so far included. "));
    print(&o, jsonbool(scratch, INPUT, S("/input/once"), 0) ? S("At the first match") : S("When lines match"));
    print(&o, S(", you get a notice listing them, which starts a new turn if yours "
                "has ended: if there is nothing else to do, end your turn now."));
    return reply(outstr(&o), 0);
}
