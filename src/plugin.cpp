// Plugins: WebAssembly modules that Swashm runs, as plugins/prospero.h
// describes them to their authors
//
// This file is the host, apart from the engine: loading a module and
// checking it against the ABI, an instance of it in a store of its own,
// the imports it calls, the calls made to it, and its log. The engine
// (engine.cpp, "Plugins") configures plugins, hands them jobs, and runs
// them a slice at a time on its own thread (plugstep), so that a plugin
// computing for long never stops it: a call goes on at the engine's next
// pass until its fuel or its deadline runs out.
//
// Memory. A plugin's own arena holds its settings, its log and its
// module. An instance is a store, in a region sized by Swashm's bounds
// (plugsize), plus its linear memories, each a reservation of its own
// committed as it grows (plugalloc), so that calls never take region:
// a store's region use stays fixed once its instance exists. A failed
// call discards its instance, region and memories with it, and the next
// call gets a new one, initialized again.
//
// This milestone runs prospero_init, prospero_fini and
// prospero_on_tool_call, with the imports that don't wait. A module
// importing one that waits (sleep, files, HTTP, the agent's) is refused,
// its problem naming the import.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    PLUG_PASS,      // the verdicts of prospero_on_tool_call
    PLUG_ALLOW,
    PLUG_DENY,
    PLUG_ASK,
};


// Errors the imports return, as prospero.h numbers them.
enum : i32 {
    PLUG_EFAIL     =  -1,
    PLUG_ENOTFOUND =  -2,
    PLUG_ETYPE     =  -5,
    PLUG_EINVAL    =  -6,
    PLUG_ELIMIT    =  -7,
};

enum : i32 {
    PLUGIN_OFF,     // enabled = no
    PLUGIN_ON,      // loaded, or loading: its calls are made
    PLUGIN_FAILED,  // not loaded, or its init failed or declined: problem
};

static Str plugstates[] = {"off", "on", "failed"};

// Log levels, prospero.h's, and Prospero's own lines.
enum : i32 {
    PLOG_DEBUG,
    PLOG_INFO,
    PLOG_WARN,
    PLOG_ERROR,
    PLOG_HOST,
};

static Str ploglevels[] = {"debug", "info", "warn", "error", "prospero"};

enum : i64 {
    PLUG_WASMMAX   = 16 << 20,  // a module's bytes
    PLUG_SLICE     = 1 << 20,   // fuel a call runs on between engine passes
    PLUG_FINIFUEL  = 1 << 20,   // prospero_fini's budget
    PLUG_INITTIMES = 10,        // init's budget, in calls' budgets
    PLUG_STACK     = 256 << 10, // an exec's value stack, in bytes
    PLUG_FRAMES    = 4096,      // and its call frames
    PLUG_HEADROOM  = 256 << 10, // a store's region past Swashm's bound
    PLUG_REPLYMAX  = 64 << 10,  // a reply's bytes
    PLUG_LINEMAX   = 1024,      // a log line's bytes, past which it's cut
    PLUG_LINES     = 256,       // log lines kept in memory
    PLUG_LINESPER  = 50,        // lines a plugin may log in a second
    PLUG_LOGMAX    = 8 << 20,   // its log file's bytes
    PLUG_JOBSMAX   = 64,        // calls waiting for a plugin
    PLUG_MEMS      = 8,         // an instance's linear memories
    PLUG_TICKS     = 1000000,   // os_ticks in a second
};

// Configuration, as the engine reads it from [plugin NAME].
struct PlugConf {
    Str path;       // the module, absolute
    Str config;     // init's config, a JSON object of strings
    Str datadir;    // its own directory
    Str logpath;    // its log file, null for none
    i64 fuel;       // a call's budget
    i64 timeout;    // a judgment's, in microseconds (os_ticks)
    i64 memory;     // bytes of linear memory, at most
    b32 enabled;
};

struct PlugLine {
    i64 seq;
    i64 ms;         // os_time
    i32 level;
    i32 len;
    u8  text[PLUG_LINEMAX];
};

// A call waiting for the plugin, made by the engine for someone: who
// and serial say whom its result is for (the engine's session and call).
enum : i32 {
    PJ_JUDGE = 1,   // prospero_on_tool_call
};

struct PlugJob {
    PlugJob *next;
    i32      kind;
    i64      deadline;  // os_ticks, 0 for none
    Str      input;
    Str      who;
    i64      serial;
};

struct PlugResult {
    i32 verdict;    // PJ_JUDGE: PLUG_*, PLUG_ASK when failed
    Str reply;
    Str why;        // failed: why, else null
};

// An instance, in a store of its own.
struct PlugInst {
    Os              *os;
    Region          *region;  // the store's
    swashm_Store    *store;
    swashm_Exec     *exec;
    swashm_Instance *inst;
    Region          *mems[PLUG_MEMS];
    i32              nmems;
};

// What runs in the instance, one at a time.
enum : i32 {
    PH_NONE,
    PH_START,       // the start function, under swashm_instantiate
    PH_INITIALIZE,  // _initialize
    PH_INIT,        // prospero_init
    PH_JOB,         // the head job's handler
};

struct Plugin {
    Plugin        *next;
    Plugin        *succ;        // a new module or settings loading to replace it
    Plugin        *logto;       // a successor's: the plugin it logs to
    Os            *os;
    Region        *region;      // its own arena's
    Arena          perm;
    Str            name;
    PlugConf       conf;
    u64            sum;         // of what it was loaded from (plugsum)
    i32            state;
    Str            problem;     // PLUGIN_FAILED: why, in perm
    i64            loads;       // times loaded, for problems' arenas

    // The module, in its own region
    Region        *modregion;
    swashm_Module *module;
    i32           *abi;         // each import's index in plugabi
    iz             nimports;
    iz             storebytes;  // an instance's region
    Slice<Str>     tools;       // the manifest's tool_calls, in modperm
    b32            alltools;    // it had none: every tool
    Arena          modperm;     // the rest of its region, for the manifest
    b32            hasjudge;

    // The instance, and the call running in it
    PlugInst      *inst;
    b32            ready;       // initialized
    i32            phase;
    i64            budget;
    i64            spent;
    i64            busy;        // os_ticks it computed, the waits between slices left out
    i64            need;        // fuel the stopped step needs
    b32            eager;       // make an instance now, not at a job
    swashm_Val     result;
    Region        *workregion;  // a call's input and its imports' work
    Arena          work;
    Str            input;
    Str            body;
    u8            *reply;       // PLUG_REPLYMAX bytes
    iz             replylen;

    // The calls waiting, in their own region, emptied as they drain
    Region        *jobregion;
    Arena          jobs;
    PlugJob       *head;
    PlugJob       *tail;
    i32            njobs;

    // The log: its latest lines, and its file
    PlugLine      *lines;       // a ring of PLUG_LINES
    i64            seq;         // of the latest line
    iz             logfd;       // -1 if none
    i64            logbytes;
    i64            second;      // os_ticks / PLUG_TICKS of the latest
    i32            persecond;   // lines logged in it
    i64            dropped;     // lines dropped since the last kept

    i64            judged;      // judgments answered, and failed
    i64            failed;
    i64            ran;         // judgments it computed, and their sums
    i64            ranfuel;
    i64            ranbusy;
    i64            initfuel;    // the latest initialization's, all its steps
    i64            initbusy;
};


// JSON Pointer (RFC 6901) on raw JSON text, without parsing it into a
// tree: a plugin may point into a document of megabytes for one string.

static u8 *jpws(u8 *p, u8 *e)
{
    for (; p<e && (*p==' ' || *p=='\t' || *p=='\n' || *p=='\r'); p++) {}
    return p;
}

static b32 jphex(u8 c)
{
    return digit(c) || (c>='a' && c<='f') || (c>='A' && c<='F');
}

// Past a string, p at its opening quote; 0 if malformed. Escapes and
// control characters are checked, and UTF-8 left to the decoder.
static u8 *jpstring(u8 *p, u8 *e)
{
    for (p++; p < e; p++) {
        if (*p == '"') {
            return p + 1;
        } else if (*p < 0x20) {
            return 0;
        } else if (*p == '\\') {
            if (++p == e) {
                return 0;
            } else if (*p == 'u') {
                if (e-p<5 || !jphex(p[1]) || !jphex(p[2]) || !jphex(p[3]) || !jphex(p[4])) {
                    return 0;
                }
                p += 4;
            } else if (!find("\"\\/bfnrt", Str{p, 1}) && *p!='"') {
                return 0;
            }
        }
    }
    return 0;
}

static u8 *jpdigits(u8 *p, u8 *e)
{
    u8 *beg = p;
    for (; p<e && digit(*p); p++) {}
    return p>beg ? p : 0;
}

static u8 *jpnumber(u8 *p, u8 *e)
{
    p += p<e && *p=='-';
    if (p<e && *p=='0') {
        p++;
    } else if (!(p = jpdigits(p, e))) {
        return 0;
    }
    if (p<e && *p=='.' && !(p = jpdigits(p+1, e))) {
        return 0;
    }
    if (p<e && (*p=='e' || *p=='E')) {
        p++;
        p += p<e && (*p=='+' || *p=='-');
        p = jpdigits(p, e);
    }
    return p;
}

static u8 *jpword(u8 *p, u8 *e, Str w)
{
    return e-p>=w.len && Str{p, w.len}==w ? p+w.len : 0;
}

// Past a value, whitespace before it skipped; 0 if malformed.
static u8 *jpvalue(u8 *p, u8 *e, i32 depth)
{
    p = jpws(p, e);
    if (p == e) {
        return 0;
    }
    switch (*p) {
    case '"': return jpstring(p, e);
    case 't': return jpword(p, e, "true");
    case 'f': return jpword(p, e, "false");
    case 'n': return jpword(p, e, "null");
    case '{':
    case '[':
        break;
    default:  return jpnumber(p, e);
    }
    if (depth == JSON_MAXDEPTH) {
        return 0;
    }
    b32 obj   = *p == '{';
    u8  close = obj ? '}' : ']';
    p = jpws(p+1, e);
    if (p<e && *p==close) {
        return p + 1;
    }
    for (;;) {
        if (obj) {
            p = jpws(p, e);
            if (p==e || *p!='"' || !(p = jpstring(p, e))) {
                return 0;
            }
            p = jpws(p, e);
            if (p==e || *p!=':') {
                return 0;
            }
            p++;
        }
        if (!(p = jpvalue(p, e, depth+1))) {
            return 0;
        }
        p = jpws(p, e);
        if (p == e) {
            return 0;
        } else if (*p == close) {
            return p + 1;
        } else if (*p != ',') {
            return 0;
        }
        p++;
    }
}

// A string token decoded, in the arena; null if it isn't valid.
static Str jpdecode(Arena *a, u8 *beg, u8 *end)
{
    Str s = span(beg, end);
    if (find(s, "\\") < 0) {
        return cut(cuthead(s, 1), '"').head;  // as it is
    }
    JsonDoc d = jsonparse(a, s);
    return d.ok ? d.root->str : Str{};
}

struct JsonPtr {
    Str val;  // the value's text, raw
    i32 err;  // 0, PLUG_ENOTFOUND, or PLUG_EINVAL
};

// Resolve a JSON Pointer in a document, which must be JSON as a whole.
// Members are found by name, the last of a repeated one, as jsonget
// finds them; elements only of arrays, by a decimal index.
static JsonPtr jsonptr(Arena scratch, Str doc, Str ptr)
{
    JsonPtr r = {};
    u8     *e = doc.data + doc.len;
    u8     *v = doc.len ? jpvalue(doc.data, e, 0) : 0;
    if (!v || jpws(v, e)!=e) {
        r.err = PLUG_EINVAL;
        return r;
    }
    u8 *p = jpws(doc.data, e);
    for (Str rest = ptr; rest.len;) {
        if (rest[0] != '/') {
            r.err = PLUG_EINVAL;
            return r;
        }
        Cut c = cut(cuthead(rest, 1), '/');
        rest  = c.ok ? cuthead(rest, 1 + c.head.len) : Str{};
        Arena t = scratch;
        Buf   tok(&t, c.head.len);
        for (iz i = 0; i < c.head.len; i++) {
            u8 ch = c.head[i];
            if (ch == '~') {
                u8 n = i+1<c.head.len ? c.head[++i] : 0;
                if (n!='0' && n!='1') {
                    r.err = PLUG_EINVAL;
                    return r;
                }
                ch = n=='1' ? '/' : '~';
            }
            putbyte(&tok, ch);
        }
        Str key   = finish(&tok);
        u8 *found = 0;
        if (*p == '{') {
            u8 *q = jpws(p+1, e);
            while (*q == '"') {
                u8   *kend = jpstring(q, e);
                Arena kt   = t;
                b32   same = jpdecode(&kt, q, kend) == key;
                q = jpws(jpws(kend, e) + 1, e);  // past the colon
                if (same) {
                    found = q;  // the last one wins
                }
                q = jpws(jpvalue(q, e, 0), e);
                q = *q==',' ? jpws(q+1, e) : q;
            }
        } else if (*p == '[') {
            i64 index = key.len ? 0 : -1;
            for (iz i = 0; i < key.len; i++) {
                b32 ok = digit(key[i]) && index<(1ll<<40) && !(i==1 && key[0]=='0');
                index  = ok && index>=0 ? index*10 + (key[i] - '0') : -1;
            }
            u8 *q = jpws(p+1, e);
            for (i64 n = 0; index>=0 && *q!=']'; n++) {
                if (n == index) {
                    found = q;
                    break;
                }
                q = jpws(jpvalue(q, e, 0), e);
                q = *q==',' ? jpws(q+1, e) : q;
            }
        }
        if (!found) {
            r.err = PLUG_ENOTFOUND;
            return r;
        }
        p = found;
    }
    r.val = span(p, jpvalue(p, e, 0));
    return r;
}


// The log

// A line for the plugin's log, in memory and in its file. Lines past
// PLUG_LINESPER in a second are dropped, counted in the next one kept.
static void pluglog(Plugin *p, i32 level, Str text)
{
    p = p->logto ? p->logto : p;
    i64 sec = os_ticks(p->os) / PLUG_TICKS;
    if (sec != p->second) {
        p->second    = sec;
        p->persecond = 0;
    }
    if (level!=PLOG_HOST && p->persecond>=PLUG_LINESPER) {
        p->dropped++;
        return;
    }
    p->persecond += level != PLOG_HOST;
    if (p->dropped) {
        i64 n = p->dropped;
        p->dropped = 0;
        u8  buf[64];
        Arena a = {(byte *)buf, (byte *)buf + sizeof(buf)};
        Buf   b(&a, 64);
        print(&b, "(");
        print(&b, n);
        print(&b, n==1 ? Str(" line") : Str(" lines"));
        print(&b, " dropped: it logged too much)");
        pluglog(p, PLOG_HOST, finish(&b));
    }

    PlugLine *l = &p->lines[++p->seq % PLUG_LINES];
    l->seq   = p->seq;
    l->ms    = os_time(p->os);
    l->level = level;
    l->len   = (i32)(text.len<(iz)PLUG_LINEMAX ? text.len : (iz)PLUG_LINEMAX);
    copybytes(l->text, text.data, l->len);
    for (i32 i = 0; i < l->len; i++) {
        l->text[i] = l->text[i]=='\n' || l->text[i]=='\r' ? ' ' : l->text[i];
    }

    if (p->logfd<0 || p->logbytes>=PLUG_LOGMAX) {
        return;
    }
    u8    buf[PLUG_LINEMAX + 128];
    Arena a = {(byte *)buf, (byte *)buf + sizeof(buf)};
    Buf   b(&a, sizeof(buf));
    printiso(&b, l->ms);
    putbyte(&b, ' ');
    print(&b, ploglevels[level]);
    print(&b, ": ");
    print(&b, Str{l->text, l->len});
    putbyte(&b, '\n');
    Str line = finish(&b);
    p->logbytes += line.len;
    if (p->logbytes >= PLUG_LOGMAX) {
        line = "(the log file is full: the Plugins pane has the latest lines)\n";
    }
    os_logwrite(p->os, p->logfd, line);
}

static void pluglogf(Plugin *p, i32 level, Str a, Str b = {}, Str c = {}, Str d = {})
{
    u8    buf[PLUG_LINEMAX];
    Arena m = {(byte *)buf, (byte *)buf + sizeof(buf)};
    Str   s = concat(&m, a, b);
    if (s.len+c.len+d.len < PLUG_LINEMAX-1) {
        s = concat(&m, concat(&m, s, c), d);
    }
    pluglog(p, level, s);
}


// Imports

static u8 *plugguest(swashm_Call *c, u64 ptr, u64 len, i32 *trap)
{
    swashm_Memory *m   = c->caller ? swashm_memoryof(c->caller, 0) : 0;
    swashm_Str     mem = m ? swashm_membytes(m) : swashm_Str{};
    u32 at = (u32)ptr;
    i32 n  = (i32)(u32)len;
    if (n<0 || (iz)at>mem.len || n>mem.len-(iz)at) {
        *trap = swashm_trap(c, swashm_str("prospero: a pointer and length outside memory"));
        return 0;
    }
    return mem.data + at;  // a null memory only with n and at 0
}

// Copy a result out whole or not at all: its full length.
static i32 plugcopyout(swashm_Call *c, u64 dst, u64 cap, Str s, i32 *trap)
{
    u8 *d = plugguest(c, dst, cap, trap);
    if (!d) {
        return 0;
    }
    if (s.len <= (iz)(u32)cap) {
        copybytes(d, s.data, s.len);
    }
    return (i32)s.len;
}

#define PLUGARG(c, i)  ((i32)(u32)(c)->slots[i])

static int plug_input(swashm_Call *c)
{
    Plugin *p = (Plugin *)c->user;
    i32     t = 0;
    if (swashm_charge(c, 16 + p->input.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 n = plugcopyout(c, c->slots[0], c->slots[1], p->input, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_body(swashm_Call *c)
{
    Plugin *p = (Plugin *)c->user;
    i32     t = 0;
    if (swashm_charge(c, 16 + p->body.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 n = plugcopyout(c, c->slots[0], c->slots[1], p->body, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_reply(swashm_Call *c)
{
    Plugin *p   = (Plugin *)c->user;
    i32     t   = 0;
    u8     *src = plugguest(c, c->slots[0], c->slots[1], &t);
    if (!src) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len > PLUG_REPLYMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    }
    copybytes(p->reply, src, len);
    p->replylen = len;
    c->slots[0] = 0;
    return SWASHM_OK;
}

// A reply body is for codecs, none of which this version calls: taken
// and dropped, so that a module may import it.
static int plug_replybody(swashm_Call *c)
{
    i32 t = 0;
    if (!plugguest(c, c->slots[0], c->slots[1], &t)) {
        return t;
    }
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int plug_log(swashm_Call *c)
{
    Plugin *p   = (Plugin *)c->user;
    i32     t   = 0;
    u8     *msg = plugguest(c, c->slots[1], c->slots[2], &t);
    if (!msg) {
        return t;
    }
    i32 len = PLUGARG(c, 2);
    if (swashm_charge(c, 16 + len)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 level = PLUGARG(c, 0);
    level = level<PLOG_DEBUG ? PLOG_DEBUG : level>PLOG_ERROR ? PLOG_ERROR : level;
    pluglog(p, level, Str{msg, len});
    return SWASHM_OK;
}

// The document is in the guest's memory, or is the call's input where
// Prospero holds it, given as doc 0 and len -1 (PROSPERO_INPUT), so that
// a plugin needn't copy out a large input to look at a field of it.
static int plugjson(swashm_Call *c, b32 text)
{
    Plugin *p     = (Plugin *)c->user;
    i32     t     = 0;
    b32     input = c->slots[0]==0 && PLUGARG(c, 1)==-1;
    u8     *doc   = input ? (u8 *)"" : plugguest(c, c->slots[0], c->slots[1], &t);
    u8     *ptr   = doc ? plugguest(c, c->slots[2], c->slots[3], &t) : 0;
    if (!ptr || !plugguest(c, c->slots[4], c->slots[5], &t)) {
        return t;
    }
    Str d = input ? p->input : Str{doc, PLUGARG(c, 1)};
    if (swashm_charge(c, 16 + d.len/4 + PLUGARG(c, 3))) {
        return SWASHM_OUTOFFUEL;
    }
    Arena   a = p->work;
    JsonPtr v = jsonptr(a, d, {ptr, PLUGARG(c, 3)});
    Str     out = v.val;
    if (v.err) {
        c->slots[0] = (u32)v.err;
        return SWASHM_OK;
    } else if (text && out[0]!='"') {
        c->slots[0] = (u32)PLUG_ETYPE;
        return SWASHM_OK;
    } else if (text) {
        out = jpdecode(&a, out.data, out.data+out.len);
        if (!out.data) {
            c->slots[0] = (u32)PLUG_EINVAL;  // UTF-8 the parser refuses
            return SWASHM_OK;
        }
    }
    i32 n = plugcopyout(c, c->slots[4], c->slots[5], out, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_jsontext(swashm_Call *c) { return plugjson(c, 1); }
static int plug_jsonraw(swashm_Call *c)  { return plugjson(c, 0); }

static int plug_time(swashm_Call *c)
{
    Plugin *p = (Plugin *)c->user;
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    c->slots[0] = (u64)os_time(p->os) * 1000000;
    return SWASHM_OK;
}

static int plug_random(swashm_Call *c)
{
    Plugin *p   = (Plugin *)c->user;
    i32     t   = 0;
    u8     *dst = plugguest(c, c->slots[0], c->slots[1], &t);
    if (!dst) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len)) {
        return SWASHM_OUTOFFUEL;
    }
    for (i32 i = 0; i < len; i += 8) {
        u64 r = os_random(p->os);
        for (i32 k = 0; k<8 && i+k<len; k++) {
            dst[i+k] = (u8)(r >> (8*k));
        }
    }
    return SWASHM_OK;
}

// The ABI's imports, with their types. Those without a function are
// the ones that wait, which this version doesn't provide.
struct PlugAbi {
    Str             name;
    swashm_Type     params[6];
    i32             nparams;
    swashm_Type     result;  // 0 for none
    swashm_HostFunc fn;
};

enum : swashm_Type {
    PI = SWASHM_I32,
    PL = SWASHM_I64,
};

static PlugAbi plugabi[] = {
    {"input",           {PI,PI},          2, PI, plug_input},
    {"body",            {PI,PI},          2, PI, plug_body},
    {"reply",           {PI,PI},          2, PI, plug_reply},
    {"reply_body",      {PI,PI},          2, PI, plug_replybody},
    {"log",             {PI,PI,PI},       3, 0,  plug_log},
    {"json_text",       {PI,PI,PI,PI,PI,PI}, 6, PI, plug_jsontext},
    {"json_raw",        {PI,PI,PI,PI,PI,PI}, 6, PI, plug_jsonraw},
    {"time",            {},               0, PL, plug_time},
    {"random",          {PI,PI},          2, 0,  plug_random},
    {"sleep",           {PI},             1, PI, 0},
    {"fs_read",         {PI,PI,PL,PI,PI}, 5, PI, 0},
    {"fs_write",        {PI,PI,PI,PI,PI}, 5, PI, 0},
    {"fs_stat",         {PI,PI,PI},       3, PI, 0},
    {"fs_list",         {PI,PI,PI,PI},    4, PI, 0},
    {"fs_mkdir",        {PI,PI},          2, PI, 0},
    {"fs_remove",       {PI,PI},          2, PI, 0},
    {"http_open",       {PI,PI,PI,PI},    4, PI, 0},
    {"http_head",       {PI,PI,PI},       3, PI, 0},
    {"http_read",       {PI,PI,PI},       3, PI, 0},
    {"http_close",      {PI},             1, 0,  0},
    {"agent_fs_read",   {PI,PI,PL,PI,PI}, 5, PI, 0},
    {"agent_fs_write",  {PI,PI,PI,PI,PI}, 5, PI, 0},
    {"agent_fs_stat",   {PI,PI,PI},       3, PI, 0},
    {"agent_fs_list",   {PI,PI,PI,PI},    4, PI, 0},
    {"agent_http_open", {PI,PI,PI,PI},    4, PI, 0},
};

static Str plugstr(swashm_Str s)
{
    return {s.data, s.len};
}

// Whether a signature is (params) -> (result), 0 for none.
static b32 plugsig(swashm_Signature s, swashm_Type *params, i32 n, swashm_Type result)
{
    if (s.nparams!=n || s.nresults!=(result ? 1 : 0) || (result && s.results[0]!=result)) {
        return 0;
    }
    for (i32 i = 0; i < n; i++) {
        if (s.params[i] != params[i]) {
            return 0;
        }
    }
    return 1;
}


// Loading

// The handlers this version calls, with their types, and those it
// knows but doesn't call yet.
static swashm_Type plugi32[] = {SWASHM_I32};

struct PlugExport {
    Str          name;
    swashm_Type *params;
    i32          nparams;
    swashm_Type  result;
    b32          called;
};

static PlugExport plugexports[] = {
    {"_initialize",           0,       0, 0,          1},
    {"prospero_init",         plugi32, 1, SWASHM_I32, 1},
    {"prospero_fini",         0,       0, 0,          1},
    {"prospero_on_tool_call", plugi32, 1, SWASHM_I32, 1},
    {"prospero_on_record",    plugi32, 1, SWASHM_I32, 0},
    {"prospero_tool",         plugi32, 1, SWASHM_I32, 0},
    {"prospero_endpoint_encode", plugi32, 1, SWASHM_I32, 0},
    {"prospero_endpoint_decode", plugi32, 1, SWASHM_I32, 0},
    {"prospero_search_encode",   plugi32, 1, SWASHM_I32, 0},
    {"prospero_search_decode",   plugi32, 1, SWASHM_I32, 0},
};

static swashm_Config plugconfig(Plugin *p);

// The store region an instance takes (Swashm's bound with headroom),
// or -1 if the module asks more than its limits allow.
static iz plugsize(Plugin *p)
{
    swashm_Config     sc = plugconfig(p);
    swashm_ExecConfig xc = {PLUG_STACK, PLUG_FRAMES, 0};
    iz n = swashm_storebytes() + swashm_execbytes(&xc, &sc);
    iz in = swashm_instancebytes(p->module, &sc);
    if (in < 0) {
        return -1;
    }
    n += in + (iz)PLUG_HEADROOM;
    for (iz i = 0; i < p->nimports; i++) {
        swashm_Port port = swashm_importinfo(p->module, i);
        n += swashm_externbytes(&port.type, &sc);
    }
    return n;
}

static void plugfail(Plugin *p, Str problem)
{
    p->state   = PLUGIN_FAILED;
    p->problem = clone(&p->perm, problem);
    pluglog(p, PLOG_HOST, problem);
}

// Release the module, and its instance with it.
static void plugdrop(Plugin *p);

// The manifest's tool_calls: the tools judged, or every one without.
static void plugmanifest(Plugin *p, Arena scratch)
{
    p->alltools = 1;
    p->tools    = {};
    iz n = swashm_customcount(p->module);
    for (iz i = 0; i < n; i++) {
        swashm_Custom c = swashm_customat(p->module, i);
        if (plugstr(c.name) != "prospero") {
            continue;
        }
        Arena   a = scratch;
        JsonDoc d = jsonparse(&a, plugstr(c.data));
        if (!d.ok) {
            pluglogf(p, PLOG_HOST, "its manifest isn't JSON, so it's ignored: ", d.err);
            continue;
        }
        Json *tc = jsonget(d.root, "tool_calls");
        if (tc->type == JSON_ARRAY) {
            p->alltools = 0;
            p->tools    = {};
            for (Json *t = tc->child; t; t = t->next) {
                if (jsonstr(t).len) {
                    p->tools = push(&p->modperm, p->tools, clone(&p->modperm, jsonstr(t)));
                }
            }
        }
    }
}

// Load the configured module, and check it. Returns 0, with the
// plugin failed and its problem said, if it can't be used. Its instance
// is made at its first step.
static b32 plugload(Plugin *p, Arena scratch)
{
    plugdrop(p);
    p->problem = {};
    p->loads++;
    pluglogf(p, PLOG_HOST, "loading ", p->conf.path);

    Read rd = os_read(p->os, &scratch, p->conf.path, PLUG_WASMMAX);
    if (rd.err) {
        Str why = rd.err==READ_NOTFOUND ? Str("its module is missing: ")
                : rd.err==READ_TOOBIG   ? Str("its module is too big (16 MB at most): ")
                : Str("its module can't be read: ");
        plugfail(p, concat(&scratch, why, p->conf.path));
        return 0;
    }

    // Loading takes at most PERM_PER_BYTE a byte, and its scratch at
    // most SCRATCH_PER_BYTE, both committed: the scratch goes after
    iz len  = rd.data.len;
    iz perm = len*SWASHM_LOAD_PERM_PER_BYTE + SWASHM_LOAD_PERM_FIXED + (64<<10);
    iz work = len*SWASHM_LOAD_SCRATCH_PER_BYTE + SWASHM_LOAD_SCRATCH_FIXED;
    Region *r = os_reserve(p->os, perm + 4096);
    Region *w = os_reserve(p->os, work + 4096);
    if (!r || !w || !os_commit(r, perm) || !os_commit(w, work)) {
        if (r) os_release(p->os, r);
        if (w) os_release(p->os, w);
        plugfail(p, "there isn't the memory to load its module");
        return 0;
    }
    swashm_Arena      pa = {r->base, r->base + perm};
    swashm_Arena      wa = {w->base, w->base + work};
    swashm_LoadConfig lc = {0, SWASHM_LOAD_NAMES | SWASHM_LOAD_CUSTOM};
    swashm_Load       ld = swashm_load(&pa, wa, {rd.data.data, rd.data.len}, &lc);
    os_release(p->os, w);
    if (!ld.module) {
        os_release(p->os, r);
        Buf b(&scratch, 256);
        print(&b, "its module isn't valid WebAssembly: ");
        print(&b, plugstr(ld.message));
        print(&b, ", at byte ");
        print(&b, (i64)ld.offset);
        plugfail(p, finish(&b));
        return 0;
    }
    p->modregion = r;
    p->module    = ld.module;
    p->modperm   = {(byte *)pa.beg, (byte *)pa.end};

    // Each import one of the ABI's, provided and of its type
    p->nimports = swashm_importcount(p->module);
    p->abi      = alloc<i32>(&p->modperm, p->nimports + 1);
    for (iz i = 0; i < p->nimports; i++) {
        swashm_Port port = swashm_importinfo(p->module, i);
        Str mod  = plugstr(port.module);
        Str name = plugstr(port.name);
        Str what = concat(&scratch, concat(&scratch, mod, "."), name);
        i32 k    = -1;
        for (i32 j = 0; mod=="prospero" && j<countof(plugabi); j++) {
            k = plugabi[j].name==name ? j : k;
        }
        if (k < 0) {
            Str why = mod=="wasi_snapshot_preview1"
                    ? Str(" (WASI), which this version of Prospero doesn't provide yet")
                    : Str(", which isn't one of Prospero's");
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what), why));
            plugdrop(p);
            return 0;
        }
        PlugAbi *a = &plugabi[k];
        if (port.type.kind!=SWASHM_EXTERN_FUNC ||
                !plugsig(port.type.sig, a->params, a->nparams, a->result)) {
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what),
                               " with the wrong type"));
            plugdrop(p);
            return 0;
        } else if (!a->fn) {
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what),
                               ", which this version of Prospero doesn't provide yet"));
            plugdrop(p);
            return 0;
        }
        p->abi[i] = k;
    }

    // Its handlers of the right types
    for (i32 j = 0; j < countof(plugexports); j++) {
        PlugExport *x  = &plugexports[j];
        iz          at = swashm_exportindex(p->module, {x->name.data, x->name.len});
        if (at < 0) {
            continue;
        }
        swashm_Port port = swashm_exportinfo(p->module, at);
        if (port.type.kind!=SWASHM_EXTERN_FUNC ||
                !plugsig(port.type.sig, x->params, x->nparams, x->result)) {
            plugfail(p, concat(&scratch, concat(&scratch, "it exports ", x->name),
                               " with the wrong type"));
            plugdrop(p);
            return 0;
        } else if (!x->called) {
            pluglogf(p, PLOG_HOST, "it exports ", x->name,
                     ", which this version of Prospero doesn't call yet");
        }
        p->hasjudge |= x->name == "prospero_on_tool_call";
    }

    plugmanifest(p, scratch);
    p->storebytes = plugsize(p);
    if (p->storebytes < 0) {
        plugfail(p, "its memory or tables start larger than its limits allow "
                    "([plugin] memory)");
        plugdrop(p);
        return 0;
    }
    if (!p->hasjudge) {
        pluglog(p, PLOG_HOST, "it exports no prospero_on_tool_call, so it judges no calls");
    }
    p->state = PLUGIN_ON;
    p->eager = 1;
    return 1;
}

// Whether it judges calls of this tool.
// Whether its manifest and exports take a tool's calls.
static b32 plugtakes(Plugin *p, Str tool)
{
    if (!p->hasjudge) {
        return 0;
    } else if (p->alltools) {
        return 1;
    }
    for (iz i = 0; i < p->tools.len; i++) {
        if (p->tools[i] == tool) {
            return 1;
        }
    }
    return 0;
}

// Whether it judges a tool's calls now: loaded, as it takes them.
static b32 plugwants(Plugin *p, Str tool)
{
    return p->state==PLUGIN_ON && plugtakes(p, tool);
}

// Whether a tool's calls are its to judge, working or not: one that
// failed judges those it would (ASK), and every call if its module never
// loaded, as nobody knows which it would. One turned off judges none.
static b32 plugjudges(Plugin *p, Str tool)
{
    switch (p->state) {
    case PLUGIN_ON:     return plugtakes(p, tool);
    case PLUGIN_FAILED: return p->module ? plugtakes(p, tool) : 1;
    }
    return 0;
}


// Instances

// Linear memory for Swashm (swashm_Alloc): each memory a reservation of
// its own, committed as it grows, never moved.
static void *plugalloc(void *ctx, void *ptr, swashm_Size old, swashm_Size size,
                       swashm_Size max)
{
    PlugInst *in = (PlugInst *)ctx;
    if (!ptr) {
        if (in->nmems == PLUG_MEMS) {
            return 0;
        }
        Region *r = os_reserve(in->os, max + 4096);
        if (!r || !os_commit(r, size)) {
            if (r) os_release(in->os, r);
            return 0;
        }
        in->mems[in->nmems++] = r;
        return r->base;
    }
    i32 i = 0;
    for (; i<in->nmems && in->mems[i]->base!=ptr; i++) {}
    if (i == in->nmems) {
        return 0;
    } else if (!size) {
        os_release(in->os, in->mems[i]);
        in->mems[i] = in->mems[--in->nmems];
        return 0;
    }
    (void)old;
    return os_commit(in->mems[i], size) ? ptr : 0;
}

static swashm_Config plugconfig(Plugin *p)
{
    swashm_Config c = {};
    i64 pages = p->conf.memory >> 16;
    c.mempages = (unsigned long long)(pages>0 ? pages : 1);
    c.alloc    = plugalloc;
    c.allocctx = p->inst;  // set again when an instance is made
    return c;
}

static void plugdiscard(Plugin *p)
{
    PlugInst *in = p->inst;
    if (!in) {
        return;
    }
    if (in->store) {
        swashm_release(in->store);  // its memories, through plugalloc
    }
    for (i32 i = 0; i < in->nmems; i++) {
        os_release(in->os, in->mems[i]);  // should it not have
    }
    Region *r = in->region;
    os_release(p->os, r);  // the PlugInst with it
    p->inst  = 0;
    p->ready = 0;
    p->phase = PH_NONE;
}

static void plugdrop(Plugin *p)
{
    plugdiscard(p);
    if (p->modregion) {
        os_release(p->os, p->modregion);
    }
    p->modregion  = 0;
    p->module     = 0;
    p->abi        = 0;
    p->nimports   = 0;
    p->tools      = {};
    p->alltools   = 0;
    p->hasjudge   = 0;
    p->storebytes = 0;
}

// A new instance's store, exec and imports. Returns 0, with why, if
// the memory can't be had.
static Str plugnewinst(Plugin *p)
{
    iz      size = (iz)sizeof(PlugInst) + 64 + p->storebytes;
    Region *r    = os_reserve(p->os, size + 4096);
    if (!r || !os_commit(r, size)) {
        if (r) os_release(p->os, r);
        return "there isn't the memory for an instance";
    }
    PlugInst *in = (PlugInst *)r->base;
    *in = {};
    in->os     = p->os;
    in->region = r;
    p->inst    = in;

    byte         *beg = r->base + ((sizeof(PlugInst) + 63) & ~(uz)63);
    swashm_Arena  sa  = {beg, r->base + size};
    swashm_Config sc  = plugconfig(p);
    swashm_ExecConfig xc = {PLUG_STACK, PLUG_FRAMES, 0};
    in->store = swashm_newstore(&sa, &sc);
    in->exec  = in->store ? swashm_newexec(in->store, &xc) : 0;
    if (!in->exec) {
        plugdiscard(p);
        return "its instance's region is too small (a bug)";
    }
    return {};
}

// Fuel in millions ("10 M", "0.25 M"), as [plugin] fuel is set.
static void printmfuel(Buf *b, i64 fuel)
{
    i64 frac = fuel%1000000 / 1000;  // thousandths of a million
    print(b, fuel/1000000);
    if (frac) {
        putbyte(b, '.');
        for (i64 d = 100; frac; d /= 10) {
            putbyte(b, (u8)('0' + frac/d));
            frac %= d;
        }
    } else if (fuel && fuel<1000) {
        print(b, ".001");  // less, but not nothing
    }
    print(b, " M");
}

// A time in os_ticks as milliseconds: "25 ms", "0.4 ms", "1234 ms".
static void printms(Buf *b, i64 ticks)
{
    i64 tenths = (ticks + 50) / 100;
    print(b, tenths/10);
    if (tenths < 100) {
        putbyte(b, '.');
        putbyte(b, (u8)('0' + tenths%10));
    }
    print(b, " ms");
}

// Begin or go on with a call in the instance, on fuel of a slice at a
// time. Returns 1 if it finished (p->result set), 0 if it stopped to go
// on at the next step, and -1 if it failed, with why.
struct PlugRun {
    i32 status;
    Str why;
};

static void plugtrace(Plugin *p, Arena scratch)
{
    swashm_Frame f[16];
    iz           n = swashm_backtrace(p->inst->exec, f, countof(f));
    for (iz i = 0; i<n && i<countof(f); i++) {
        Buf b(&scratch, 256);
        print(&b, "  at ");
        print(&b, f[i].name.len ? plugstr(f[i].name)
                  : f[i].funcidx<0 ? Str("(a host function)") : Str("(unnamed)"));
        if (f[i].funcidx >= 0) {
            print(&b, ", function ");
            print(&b, (i64)f[i].funcidx);
        }
        if (f[i].offset >= 0) {
            print(&b, ", byte 0x");
            printhex(&b, (u64)f[i].offset, 0);
        }
        pluglog(p, PLOG_HOST, finish(&b));
    }
    if (n > countof(f)) {
        Buf b(&scratch, 64);
        print(&b, "  and ");
        print(&b, (i64)(n - countof(f)));
        print(&b, " more");
        pluglog(p, PLOG_HOST, finish(&b));
    }
}

static PlugRun plugafter(Plugin *p, Arena *a, swashm_Result r, i64 given)
{
    PlugRun out = {};
    p->spent += given - swashm_fuel(p->inst->exec);
    p->need   = r.need;
    if (r.status == SWASHM_OK) {
        out.status = 1;
        return out;
    } else if (r.status==SWASHM_OUTOFFUEL && r.resumable) {
        i64 left = p->budget - p->spent;
        if (left>0 && left>=r.need) {
            return out;  // more at the next step
        }
        Buf b(a, 96);
        print(&b, "it ran out of fuel (");
        printmfuel(&b, p->budget);
        print(&b, ", in ");
        printms(&b, p->busy);
        print(&b, " of computing)");
        out.status = -1;
        out.why    = finish(&b);
        return out;
    }
    out.status = -1;
    Buf b(a, 128 + r.message.len);
    print(&b, r.status==SWASHM_TRAP ? Str("it trapped: ")
              : r.status==SWASHM_OOM ? Str("it ran out of memory: ")
              : Str("it failed: "));
    print(&b, r.message.len ? plugstr(r.message) : plugstr(swashm_statusname(r.status)));
    out.why = finish(&b);
    return out;
}

static i64 plugfuel(Plugin *p, i64 need)
{
    i64 left = p->budget - p->spent;
    i64 give = need>PLUG_SLICE ? need : PLUG_SLICE;
    give = give<left ? give : left;
    swashm_setfuel(p->inst->exec, give);
    return give;
}

// Whether its instance exports a function by this name.
static b32 plughas(Plugin *p, Str name)
{
    return swashm_export(p->inst->inst, {name.data, name.len}).kind == SWASHM_EXTERN_FUNC;
}

static PlugRun plugcall(Plugin *p, Arena *a, Str name, b32 arg, i64 budget)
{
    swashm_Extern f = swashm_export(p->inst->inst, {name.data, name.len});
    p->budget = budget;
    p->spent  = 0;
    p->result = {};
    p->busy   = 0;
    swashm_Val v = {SWASHM_I32, {}};
    v.as.i32 = (i32)p->input.len;
    i64 given = plugfuel(p, 0);
    i64 began = os_ticks(p->os);
    swashm_Result r = swashm_call(p->inst->exec, f.as.func, &v, arg, &p->result,
                                  name=="prospero_fini" || name=="_initialize" ? 0 : 1);
    p->busy += os_ticks(p->os) - began;
    return plugafter(p, a, r, given);
}

static PlugRun plugresume(Plugin *p, Arena *a, i64 need)
{
    i64 given = plugfuel(p, need);
    i64 began = os_ticks(p->os);
    swashm_Result r = swashm_resume(p->inst->exec);
    p->busy += os_ticks(p->os) - began;
    return plugafter(p, a, r, given);
}


// Calls

// A call's input, a copy in the work arena, and an empty reply.
static void plugsetinput(Plugin *p, Str input)
{
    p->work     = newarena(p->workregion);
    p->input    = clone(&p->work, input);
    p->body     = {};
    p->replylen = 0;
}

static Str plugreply(Plugin *p)
{
    return {p->reply, p->replylen};
}

// init's input, as prospero.h has it.
static Str pluginitinput(Plugin *p, Arena *a)
{
    Buf     b(a, 512 + p->conf.config.len);
    JsonOut w = {&b};
    putobject(&w);
    putintkey(&w, "abi", 1);
    putstrkey(&w, "prospero", PROSPERO_VERSION);
    putstrkey(&w, "plugin", p->name);
    putstrkey(&w, "role", "main");
#if _WIN32
    putstrkey(&w, "os", "windows");
#elif __APPLE__
    putstrkey(&w, "os", "macos");
#else
    putstrkey(&w, "os", "linux");
#endif
    putstrkey(&w, "data", p->conf.datadir);
    putkey(&w, "config");
    putraw(&w, p->conf.config.len ? p->conf.config : Str("{}"));
    putend(&w);
    return finish(&b);
}

typedef void PlugDone(void *ctx, Plugin *, PlugJob *, PlugResult *);

// A job ends: its result to the engine, and the job gone.
static void plugfinish(Plugin *p, PlugJob *j, PlugResult *r, PlugDone *done, void *ctx)
{
    if (j->kind == PJ_JUDGE) {
        p->judged++;
        p->failed += r->why.data != 0;
    }
    done(ctx, p, j, r);
}

static PlugJob *plugpop(Plugin *p)
{
    PlugJob *j = p->head;
    p->head = j->next;
    p->tail = p->head ? p->tail : 0;
    p->njobs--;
    return j;
}

// Fail every waiting job, as when the plugin fails or is unloaded.
static void plugflush(Plugin *p, Str why, PlugDone *done, void *ctx)
{
    while (p->head) {
        PlugJob   *j = plugpop(p);
        PlugResult r = {PLUG_ASK, {}, why};
        plugfinish(p, j, &r, done, ctx);
    }
    p->jobs = newarena(p->jobregion);
}

// The instance failed: discarded, with why logged, and its trace.
static void plugcrash(Plugin *p, Arena scratch, Str why)
{
    pluglog(p, PLOG_HOST, why);
    if (p->inst) {
        plugtrace(p, scratch);
    }
    plugdiscard(p);
}

// Ask a judgment. Returns 0 if too many wait already.
static b32 plugsubmit(Plugin *p, i32 kind, Str input, i64 deadline, Str who, i64 serial)
{
    if (p->njobs >= PLUG_JOBSMAX) {
        return 0;
    }
    if (!p->head) {
        p->jobs = newarena(p->jobregion);  // all drained: begin again
    }
    PlugJob *j = alloc<PlugJob>(&p->jobs);
    j->kind     = kind;
    j->deadline = deadline;
    j->input    = clone(&p->jobs, input);
    j->who      = clone(&p->jobs, who);
    j->serial   = serial;
    if (p->tail) {
        p->tail->next = j;
    } else {
        p->head = j;
    }
    p->tail = j;
    p->njobs++;
    return 1;
}

// Drop the waiting jobs for who's serial, as for a cancelled call. One
// running goes on, its result for no one.
static void plugforget(Plugin *p, Str who, i64 serial)
{
    PlugJob **pp = &p->head;
    PlugJob  *last = 0;
    while (*pp) {
        PlugJob *j = *pp;
        b32 run = j==p->head && p->phase==PH_JOB;
        if (!run && j->who==who && j->serial==serial) {
            *pp = j->next;
            p->njobs--;
            continue;
        }
        last = j;
        pp   = &j->next;
    }
    p->tail = last;
}

// When it next needs a step, in os_ticks: 0 while it has work it can do
// (so due at any now, however late a caller read its clock), else -1.
static i64 plugdue(Plugin *p)
{
    if (p->state != PLUGIN_ON) {
        return p->head ? 0 : -1;
    } else if (p->phase != PH_NONE) {
        return 0;
    } else if (!p->inst) {
        return p->eager || p->head ? 0 : -1;
    }
    return p->ready && p->head ? 0 : -1;
}

// A call failed before the plugin was ready: it fails, until reloaded.
static void plugbroke(Plugin *p, Arena scratch, Str what, Str why)
{
    plugcrash(p, scratch, why);
    plugfail(p, concat(&scratch, concat(&scratch, what, " failed: "), why));
}

// One step: a slice of the call running, or the next call begun, and
// those after it while each finishes at once. Jobs that end go to done.
static void plugstep(Plugin *p, Arena scratch, i64 now, PlugDone *done, void *ctx)
{
    if (p->state != PLUGIN_ON) {
        plugflush(p, p->problem.len ? p->problem : Str("the plugin is off"), done, ctx);
        return;
    }

    // Jobs whose time passed while they waited end at once
    for (PlugJob **pp = &p->head; *pp;) {
        PlugJob *j   = *pp;
        b32      run = j==p->head && p->phase==PH_JOB;
        if (run || !j->deadline || now<j->deadline) {
            pp = &j->next;
            continue;
        }
        *pp = j->next;
        p->njobs--;
        p->tail = 0;
        for (PlugJob *t = p->head; t; t = t->next) {
            p->tail = t;
        }
        PlugResult r = {PLUG_ASK, {}, "it didn't answer in time: calls before it held it"};
        plugfinish(p, j, &r, done, ctx);
    }

    // The running job's own deadline
    if (p->phase==PH_JOB && p->head->deadline && now>=p->head->deadline) {
        PlugJob   *j = plugpop(p);
        PlugResult r = {PLUG_ASK, {}, "it didn't answer in time"};
        plugcrash(p, scratch, "a call took too long, so it was stopped");
        plugfinish(p, j, &r, done, ctx);
        return;
    }

    PlugRun run = {};
    if (!p->inst) {
        if (!p->eager && !p->head) {
            return;  // made when a job comes
        }
        p->eager = 0;
        Str why = plugnewinst(p);
        if (why.len) {
            plugfail(p, why);
            return;
        }
        Slice<swashm_Extern> imps = {};
        for (iz i = 0; i < p->nimports; i++) {
            PlugAbi         *a  = &plugabi[p->abi[i]];
            swashm_Type      rt = a->result;
            swashm_FuncType *ft = swashm_newfunctype(p->inst->store, a->params,
                                                     a->nparams, &rt, rt ? 1 : 0);
            swashm_Extern    x  = {};
            x.kind    = SWASHM_EXTERN_FUNC;
            x.as.func = ft ? swashm_newfunc(p->inst->store, ft, a->fn, p) : 0;
            if (!x.as.func) {
                plugdiscard(p);
                plugfail(p, "its instance's region is too small (a bug)");
                return;
            }
            imps = push(&scratch, imps, x);
        }
        p->phase  = PH_START;
        p->budget = p->conf.fuel * PLUG_INITTIMES;
        p->spent  = 0;
        p->busy   = 0;
        p->initfuel = p->initbusy = 0;
        p->result = {};
        i64 given = plugfuel(p, 0);
        i64 began = os_ticks(p->os);
        swashm_Result r = swashm_instantiate(p->inst->exec, p->module, imps.data, imps.len);
        p->busy += os_ticks(p->os) - began;
        p->inst->inst = r.instance;
        run = plugafter(p, &scratch, r, given);
    } else if (p->phase != PH_NONE) {
        run = plugresume(p, &scratch, p->need);
    } else {
        run.status = 1;  // idle: the next job, if any
    }

    for (;;) {
        if (!run.status) {
            return;  // goes on at the next step
        }
        switch (p->phase) {
        case PH_START:
            p->initfuel += p->spent;
            p->initbusy += p->busy;
            p->spent = p->busy = 0;  // as a step without a call spends
            if (run.status < 0) {
                plugbroke(p, scratch, "its start function", run.why);
                return;
            }
            p->phase = PH_INITIALIZE;
            run = plughas(p, "_initialize")
                ? plugcall(p, &scratch, "_initialize", 0, p->conf.fuel*PLUG_INITTIMES)
                : PlugRun{1, {}};
            continue;
        case PH_INITIALIZE:
            p->initfuel += p->spent;
            p->initbusy += p->busy;
            p->spent = p->busy = 0;  // as a step without a call spends
            if (run.status < 0) {
                plugbroke(p, scratch, "its _initialize", run.why);
                return;
            }
            p->phase  = PH_INIT;
            p->result = {};
            if (plughas(p, "prospero_init")) {
                Arena a = scratch;
                plugsetinput(p, pluginitinput(p, &a));
                run = plugcall(p, &scratch, "prospero_init", 1, p->conf.fuel*PLUG_INITTIMES);
            } else {
                run = {1, {}};
            }
            continue;
        case PH_INIT:
            p->initfuel += p->spent;
            p->initbusy += p->busy;
            p->spent = p->busy = 0;  // as a step without a call spends
            if (run.status < 0) {
                plugbroke(p, scratch, "its prospero_init", run.why);
                return;
            } else if (p->result.as.i32) {
                Str why = plugreply(p).len ? plugreply(p) : Str("it gave no reason");
                plugdiscard(p);
                plugfail(p, concat(&scratch, "its prospero_init declined: ", why));
                return;
            }
            p->phase = PH_NONE;
            if (!p->ready) {
                p->ready = 1;
                Buf b(&scratch, 96);
                print(&b, "ready: initializing spent ");
                printmfuel(&b, p->initfuel);
                print(&b, " of fuel in ");
                printms(&b, p->initbusy);
                pluglog(p, PLOG_HOST, finish(&b));
            }
            continue;
        case PH_NONE:
            if (!p->ready || !p->head) {
                return;
            }
            plugsetinput(p, p->head->input);
            p->phase = PH_JOB;
            run = plugcall(p, &scratch, "prospero_on_tool_call", 1, p->conf.fuel);
            continue;
        case PH_JOB: {
            PlugJob   *j = plugpop(p);
            PlugResult r = {};
            p->phase    = PH_NONE;
            p->ran     += 1;
            p->ranfuel += p->spent;
            p->ranbusy += p->busy;
            if (run.status < 0) {
                r.verdict = PLUG_ASK;
                r.why     = run.why;
                Str why = concat(&scratch, "a call failed: ", run.why);
                plugcrash(p, scratch, why);
            } else {
                i32 v = p->result.as.i32;
                r.reply = clone(&scratch, plugreply(p));
                if (v<PLUG_PASS || v>PLUG_ASK) {
                    Buf b(&scratch, 64);
                    print(&b, "it gave no verdict, but ");
                    print(&b, (i64)v);
                    r.verdict = PLUG_ASK;
                    r.why     = finish(&b);
                    pluglog(p, PLOG_HOST, r.why);
                } else {
                    r.verdict = v;
                }
            }
            plugfinish(p, j, &r, done, ctx);
            return;  // one job a step
        }
        }
    }
}


// Life

// A plugin by name, with nothing loaded. Its regions are reservations,
// committed as they're used, smaller in a 32-bit address space.
static Plugin *plugnew(Os *os, Str name)
{
    b32     wide = sizeof(void *) == 8;
    Region *r = os_reserve(os, (iz)64 << 20);
    Region *w = os_reserve(os, (iz)(wide ? 1024 : 128) << 20);
    Region *j = os_reserve(os, (iz)(wide ? 256 : 32) << 20);
    if (!r || !w || !j) {
        os_oom();
    }
    Arena   a = newarena(r);
    Plugin *p = alloc<Plugin>(&a);
    p->os         = os;
    p->region     = r;
    p->workregion = w;
    p->jobregion  = j;
    p->work       = newarena(w);
    p->jobs       = newarena(j);
    p->name       = clone(&a, name);
    p->reply      = allocbytes(&a, PLUG_REPLYMAX);
    p->lines      = alloc<PlugLine>(&a, PLUG_LINES);
    p->logfd      = -1;
    p->perm       = a;
    return p;
}

// Its settings, copied, and its log file started over.
static void plugconfigure(Plugin *p, Arena scratch, PlugConf *c)
{
    p->conf = {};
    p->conf.path    = clone(&p->perm, c->path);
    p->conf.config  = clone(&p->perm, c->config);
    p->conf.datadir = clone(&p->perm, c->datadir);
    p->conf.logpath = clone(&p->perm, c->logpath);
    p->conf.fuel    = c->fuel>0 ? c->fuel : 1;
    p->conf.timeout = c->timeout>0 ? c->timeout : 1;
    p->conf.memory  = c->memory;
    p->conf.enabled = c->enabled;
    if (p->logfd >= 0) {
        os_logclose(p->os, p->logfd);
        p->logfd = -1;
    }
    p->logbytes = 0;
    if (c->logpath.len) {
        p->logfd = os_logopen(p->os, scratch, c->logpath);
        if (p->logfd >= 0) {
            os_logtrunc(p->os, p->logfd, 0);
        }
    }
}

// prospero_fini, if the instance is ready and idle, on a small budget
// at once; then the instance goes. A call running is abandoned.
static void plugfini(Plugin *p, Arena scratch)
{
    if (p->inst && p->ready && p->phase==PH_NONE &&
            plughas(p, "prospero_fini")) {
        plugsetinput(p, {});
        PlugRun run = plugcall(p, &scratch, "prospero_fini", 0, PLUG_FINIFUEL);
        while (!run.status) {
            run = plugresume(p, &scratch, p->need);
        }
        if (run.status < 0) {
            pluglogf(p, PLOG_HOST, "its prospero_fini failed: ", run.why);
        }
    }
    plugdiscard(p);
}

// Unload: fini, every job failed, the module let go.
static void plugunload(Plugin *p, Arena scratch, PlugDone *done, void *ctx)
{
    if (p->module) {
        plugfini(p, scratch);
        pluglog(p, PLOG_HOST, "unloaded");
    }
    plugflush(p, "the plugin was unloaded", done, ctx);
    plugdrop(p);
    p->state = PLUGIN_OFF;
    p->ready = 0;
}

// Release everything: unload it first.
static void plugfree(Plugin *p)
{
    if (p->succ) {
        plugdrop(p->succ);
        plugfree(p->succ);
        p->succ = 0;
    }
    plugdrop(p);
    if (p->logfd >= 0) {
        os_logclose(p->os, p->logfd);
    }
    Os *os = p->os;
    os_release(os, p->workregion);
    os_release(os, p->jobregion);
    os_release(os, p->region);  // p with it
}

// Load a new module or settings beside the loaded plugin p, which goes
// on judging until the successor is ready (plugsucceed), so that a
// replaced module that doesn't load leaves the last good one working.
// Its lines go to p's log.
static void plugtry(Plugin *p, Arena scratch, PlugConf *c)
{
    if (p->succ) {
        pluglog(p, PLOG_HOST, "the new module loading before is let go");
        plugdrop(p->succ);
        plugfree(p->succ);
    }
    Plugin  *s  = plugnew(p->os, p->name);
    PlugConf sc = *c;
    sc.logpath = {};  // p's
    s->logto   = p;
    p->succ    = s;
    plugconfigure(s, scratch, &sc);
    pluglog(p, PLOG_HOST, "a new module or settings: loading them, while "
                          "the previous ones go on judging");
    plugload(s, scratch);
}

// When p's successor next needs a step: as plugdue, and once it is
// ready, at once when p is idle, to take p's place.
static i64 plugsuccdue(Plugin *p)
{
    Plugin *s = p->succ;
    if (!s) {
        return -1;
    } else if (s->state != PLUGIN_ON) {
        return 0;  // failed: dropped at once
    } else if (!s->ready || s->phase!=PH_NONE) {
        return plugdue(s);
    }
    return !p->head && p->phase==PH_NONE ? 0 : -1;
}

// A step of p's successor, and its end. Failed, it is dropped, p going
// on with its problem saying so; ready, once p is idle, it takes p's
// place, with p's log and counts, and p is unloaded and released.
// Returns the plugin now in p's place, in p's place in the list.
static Plugin *plugsucceed(Plugin *p, Arena scratch, i64 now, PlugDone *done, void *ctx)
{
    Plugin *s = p->succ;
    if (s->state==PLUGIN_ON && (!s->ready || s->phase!=PH_NONE) && plugdue(s)>=0) {
        plugstep(s, scratch, now, done, ctx);  // no jobs: none come to it
    }
    if (s->state != PLUGIN_ON) {
        Str why = concat(&scratch, "the new module doesn't load: ", s->problem);
        if (p->state == PLUGIN_ON) {
            p->problem = clone(&p->perm, concat(&scratch, why, "; still running the previous one"));
            pluglog(p, PLOG_HOST, p->problem);
        } else {
            pluglog(p, PLOG_HOST, why);  // p's own problem stays, as true
        }
        p->succ = 0;
        plugdrop(s);
        plugfree(s);
        return p;
    } else if (!s->ready || s->phase!=PH_NONE || p->head || p->phase!=PH_NONE) {
        return p;
    }

    copybytes(s->lines, p->lines, (iz)sizeof(PlugLine)*PLUG_LINES);
    s->seq       = p->seq;
    s->second    = p->second;
    s->persecond = p->persecond;
    s->dropped   = p->dropped;
    s->logfd     = p->logfd;
    s->logbytes  = p->logbytes;
    s->judged    = p->judged;
    s->failed    = p->failed;
    s->ran       = p->ran;
    s->ranfuel   = p->ranfuel;
    s->ranbusy   = p->ranbusy;
    s->sum       = p->sum;
    s->conf.logpath = clone(&s->perm, p->conf.logpath);
    s->next  = p->next;
    s->logto = 0;
    p->succ  = 0;
    p->logfd = -1;
    p->logto = s;  // its fini's lines
    pluglog(s, PLOG_HOST, "the new module or settings are ready: they "
                          "replace the previous ones");
    plugunload(p, scratch, done, ctx);
    p->logto = 0;
    plugfree(p);
    return s;
}

// Its status, as the plugins command replies: name, path, state,
// problem, the tools it judges (every one: null), counts, its log's
// path, and its lines after since.
static void putplugin(JsonOut *w, Plugin *p, i64 since)
{
    putobject(w);
    putstrkey(w, "name", p->name);
    putstrkey(w, "path", p->conf.path);
    putstrkey(w, "state", plugstates[p->state]);
    putstrkey(w, "problem", p->problem);
    putintkey(w, "ready", p->ready);
    putkey(w, "tool_calls");
    if (p->state==PLUGIN_ON && !p->alltools) {
        putarray(w);
        for (iz i = 0; i < p->tools.len; i++) {
            putstr(w, p->tools[i]);
        }
        putend(w);
    } else {
        putnull(w);
    }
    putintkey(w, "judged", p->judged);
    putintkey(w, "failed", p->failed);
    putintkey(w, "ran", p->ran);          // computed, of judged
    putintkey(w, "fuel", p->ranfuel);     // their fuel, summed
    putintkey(w, "busy", p->ranbusy);     // and os_ticks (us) computing
    putstrkey(w, "log", p->conf.logpath);
    putintkey(w, "seq", p->seq);
    putkey(w, "lines");
    putarray(w);
    i64 first = p->seq - PLUG_LINES + 1;
    first = first>since+1 ? first : since+1;
    first = first>1 ? first : 1;
    for (i64 s = first; s <= p->seq; s++) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        putobject(w);
        putintkey(w, "seq", l->seq);
        putintkey(w, "ts", l->ms);
        putstrkey(w, "level", ploglevels[l->level]);
        putstrkey(w, "text", Str{l->text, l->len});
        putend(w);
    }
    putend(w);
    putend(w);
}
