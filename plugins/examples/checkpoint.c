// checkpoint: the agent compacts its own context at a task boundary
//
// It offers the tool checkpoint {focus?}, which asks Prospero to compact
// the calling session (prospero_compact): once the step's calls end, the
// older messages give way to a summary that keeps more detail of focus,
// and the agent carries on from it. A compaction Prospero makes by
// itself comes when the context is nearly full, often in the middle of
// a task; one the agent asks for comes where the work has a natural
// break, with what the next part needs named.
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
    SID_MAX      = 64,        // a session id's bytes
    SESSIONS_MAX = 64,        // sessions whose reminders are kept
    FOCUS_MAX    = 4 << 10,   // a focus's bytes, as Prospero takes them
};

static Arena perm;  // for the life of the instance


// The reminders, in the main instance

typedef struct {
    u8  sid[SID_MAX];
    i32 sidlen;
    i64 at;        // compact_at, from its latest attempt
    b32 reminded;  // since its prompt was last below percent
    i64 used;      // when last seen, to let the oldest go
} Session;

static Session sessions[SESSIONS_MAX];
static i64     clock;
static i64     percent = 60;

// The session sid's reminder, made if new (forgetting the one least
// recently seen); sid has 1 to SID_MAX bytes.
static Session *session(Str sid)
{
    Session *oldest = sessions;
    for (i32 i = 0; i < SESSIONS_MAX; i++) {
        Session *s = sessions + i;
        Str      x = {s->sid, s->sidlen};
        if (s->sidlen && equals(x, sid)) {
            s->used = ++clock;
            return s;
        }
        oldest = s->used<oldest->used ? s : oldest;
    }
    __builtin_memset(oldest, 0, sizeof(*oldest));
    __builtin_memcpy(oldest->sid, sid.data, (uz)sid.len);
    oldest->sidlen = (i32)sid.len;
    oldest->used   = ++clock;
    return oldest;
}

// Whether tokens are past percent of at.
static b32 full(i64 tokens, i64 at)
{
    return percent>0 && at>0 && tokens>=0 && tokens*100 >= at*percent;
}

static void remind(Arena scratch, Session *s, i64 tokens)
{
    Out o = newout(&scratch, 1<<10);
    print(&o, S("Your context is "));
    printi64(&o, tokens*100/s->at);
    print(&o, S("% of the way to where Prospero compacts it by itself, which "
                "may come in the middle of a task. If you have the checkpoint "
                "tool: at your next task boundary, once what you have learned "
                "is written down, call checkpoint "
                "with a focus that says what the work ahead needs, then carry "
                "on from its summary."));
    Str t = outstr(&o);
    i32 r = prospero_notify((char *)s->sid, s->sidlen, t.data, (i32)t.len, 0);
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
    if (!sid.len || sid.len>SID_MAX || !equals(ev, S("attempt"))) {
        return 0;
    }
    Session *s      = session(sid);
    i64      tokens = jsonint(scratch, INPUT, S("/record/tokens"), -1);
    s->at = jsonint(scratch, INPUT, S("/record/compact_at"), -1);
    if (!full(tokens, s->at)) {
        s->reminded = 0;
    } else if (!s->reminded) {
        remind(scratch, s, tokens);
    }
    return 0;
}


// The tool, in a worker

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    Str   sid     = jsontext(&scratch, INPUT, S("/sid"));
    Str   focus   = jsontext(&scratch, INPUT, S("/input/focus"));
    if (!sid.len) {
        return reply(S("checkpoint: no session to compact"), 1);
    } else if (focus.len > FOCUS_MAX) {
        return reply(S("The focus may have at most 4 KiB: say it more briefly."), 1);
    }
    Str raw = jsonraw(&scratch, INPUT, S("/input/focus"));
    if (!focus.data && raw.data && !equals(raw, S("null"))) {
        return reply(S("Give focus as a string."), 1);  // null is none
    }

    i32 r = prospero_compact((char *)sid.data, (i32)sid.len, focus.data,
                             (i32)focus.len, 0);
    switch (r) {
    case 0:
        return reply(S("Your context is compacted once this step's tool calls "
                       "end: the conversation so far gives way to a summary, "
                       "and you carry on from it."), 0);
    case PROSPERO_EEXIST:
        return reply(S("A compaction is already on its way: carry on."), 0);
    case PROSPERO_ELIMIT:
        return reply(S("The conversation is still too short to be worth "
                       "summarizing: carry on without it."), 0);
    }
    Out o = newout(&scratch, 128);
    print(&o, S("checkpoint: Prospero refused the compaction ("));
    printi64(&o, r);
    print(&o, S(")"));
    return reply(outstr(&o), 1);
}
