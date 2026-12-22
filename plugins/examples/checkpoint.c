// checkpoint: the agent compacts its own context at a task boundary
//
// It offers the tool checkpoint {summary?, focus?}, which compacts the
// calling session (prospero_compact) once the step's calls end, and the
// agent carries on from the summary. A compaction Prospero makes by
// itself comes when the context is nearly full, often in the middle of
// a task; one the agent asks for comes where the work has a natural
// break, with what the next part needs written down.
//
// With summary, the agent writes that itself (PROSPERO_SUMMARY), as the
// one who knows what comes next, and it takes the place of all before
// the step. No other request is made for it, where a summarizer's would
// read the conversation anew, without the prompt cache. With no summary,
// Prospero's own summarizer writes one, which keeps more detail of
// focus, and the newest messages stay as they are.
//
// It also reminds the agent: when a request's prompt reaches percent
// of the size at which Prospero would compact it (the attempt record's
// tokens and compact_at), it leaves the session's agent a notice, once,
// to checkpoint at its next task boundary. Once a request's prompt is
// below that again, as after a compaction or a rewind, it may remind it
// again. A session whose model's window isn't known yet has no
// compact_at, and isn't reminded.
//
// A tool call runs in a worker instance, and records in the plugin's
// main one, which alone keeps the reminders' state, in memory.
//
//     [plugin checkpoint]
//     setting.percent = 60
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o checkpoint.wasm checkpoint.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero_util.h"

prospero_manifest("checkpoint.json");

enum {
    FOCUS_LIMIT   = 4 << 10,   // a focus's bytes, as Prospero takes them
    SUMMARY_LIMIT = 64 << 10,  // and a summary's
};

static Arena perm;  // for the life of the instance


// The reminders, in the main instance, kept in perm for its life

typedef struct Session Session;
struct Session {
    Session *child[4];
    Str      sid;
    i64      at;        // compact_at, from its latest attempt
    b32      reminded;  // since its prompt was last below percent
};

static Session *sessions;
static i64      percent = 60;

// The session sid's reminder, made in a if new and a isn't null.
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

// Whether tokens are past percent of at.
static b32 full(i64 tokens, i64 at)
{
    return percent>0 && at>0 && tokens>=0 && tokens*100 >= at*percent;
}

static void remind(Arena scratch, Session *s, i64 tokens)
{
    Out o = newout(&scratch);
    print(&o, S("Your context is "));
    printi64(&o, tokens*100/s->at);
    print(&o, S("% of the way to where Prospero compacts it by itself, which "
                "may come in the middle of a task. If you have the checkpoint "
                "tool: at your next task boundary, call checkpoint with a "
                "summary of all that the work ahead needs, then carry on "
                "from it."));
    Str t = outstr(&o);
    i32 r = prospero_notify((char *)s->sid.data, (i32)s->sid.len, t.data, (i32)t.len, 0);
    if (r==0 || r==PROSPERO_ENOTFOUND || r==PROSPERO_EDENIED) {
        s->reminded = 1;  // told, or nobody to tell
    } else if (r != PROSPERO_ELIMIT) {
        o.len = 0;
        print(&o, S("checkpoint: notify returned "));
        printi64(&o, r);
        logstr(PROSPERO_WARN, outstr(&o));
    }  // else too many notices wait: tried again at the next request
}

int prospero_init(int len)
{
    (void)len;  // read in place (INPUT)
    perm    = newarena();
    percent = parseint(jsontext(&perm, INPUT, S("/config/percent")), 60);
    percent = percent>100 ? 100 : percent;  // past it, Prospero compacts first
    return 0;
}

int prospero_on_record(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    Str   ev      = jsontext(&scratch, INPUT, S("/record/ev"));
    Str   sid     = jsontext(&scratch, INPUT, S("/record/sid"));
    if (!sid.len || !equals(ev, S("attempt"))) {
        return 0;
    }
    Session *s = session(sid, 0);
    if (!s) {
        s = session(sid, &scratch);
        perm.beg = scratch.beg;  // kept, with sid and ev
    }
    i64 tokens = jsonint(scratch, INPUT, S("/record/tokens"), -1);
    s->at = jsonint(scratch, INPUT, S("/record/compact_at"), -1);
    if (!full(tokens, s->at)) {
        s->reminded = 0;
    } else if (!s->reminded) {
        remind(scratch, s, tokens);
    }
    return 0;
}


// The tool, in a worker

// An argument, a string: empty if absent, null or blank, and null data
// with *bad set if it is something else.
static Str argument(Arena *a, Str ptr, b32 *bad)
{
    Str s   = jsontext(a, INPUT, ptr);
    Str raw = jsonraw(a, INPUT, ptr);
    *bad = *bad || (!s.data && raw.data && !equals(raw, S("null")));
    return trim(s);
}

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    b32   bad     = 0;
    Str   sid     = jsontext(&scratch, INPUT, S("/sid"));
    Str   summary = argument(&scratch, S("/input/summary"), &bad);
    Str   focus   = argument(&scratch, S("/input/focus"), &bad);
    b32   own     = summary.len > 0;  // then focus has nothing to do
    if (!sid.len) {
        return reply(S("checkpoint: no session to compact"), 1);
    } else if (bad) {
        return reply(S("Give summary and focus as strings."), 1);
    } else if (summary.len > SUMMARY_LIMIT) {
        return reply(S("The summary may have at most 64 KiB: say it more briefly."), 1);
    } else if (!own && focus.len>FOCUS_LIMIT) {
        return reply(S("The focus may have at most 4 KiB: say it more briefly."), 1);
    }

    Str text = own ? summary : focus;
    i32 r    = prospero_compact((char *)sid.data, (i32)sid.len, text.data,
                                (i32)text.len, own ? PROSPERO_SUMMARY : 0);
    switch (r) {
    case 0:
        return reply(own ? S("Your summary takes the place of the conversation "
                             "before this step once its tool calls end: carry "
                             "on from it.")
                         : S("Your context is compacted once this step's tool "
                             "calls end: the conversation so far gives way to a "
                             "summary, and you carry on from it."), 0);
    case PROSPERO_EEXIST:
        return reply(S("A compaction is already on its way: carry on."), 0);
    case PROSPERO_ELIMIT:
        return reply(own ? S("The summary would save too little yet to be worth "
                             "it: carry on without it.")
                         : S("The conversation is still too short to be worth "
                             "summarizing: carry on without it."), 0);
    }
    Out o = newout(&scratch);
    print(&o, S("checkpoint: Prospero refused the compaction ("));
    printi64(&o, r);
    print(&o, S(")"));
    return reply(outstr(&o), 1);
}
