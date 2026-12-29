// Plugin tests: JSON Pointer, modules refused, verdicts, calls run in
// slices, failures and deadlines, the log, and the status; waiting,
// cancelling, files and their path rules, records, codecs, requests for
// the agent, its service, connections, and WASI (plugin.cpp).
// The modules are tests/plugins/*.wasm, built by tests/plugins/build.py.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 pt_testplug[] = {
    #embed "../../tests/plugins/testplug.wasm"
};
static u8 pt_nogrep[] = {
    #embed "../../tests/plugins/nogrep.wasm"
};
static u8 pt_unstable[] = {
    #embed "../../tests/plugins/refused-unstable.wasm"
};
static u8 pt_wasiname[] = {
    #embed "../../tests/plugins/refused-wasiname.wasm"
};
static u8 pt_env[] = {
    #embed "../../tests/plugins/refused-env.wasm"
};
static u8 pt_emscjs[] = {
    #embed "../../tests/plugins/refused-emscjs.wasm"
};
static u8 pt_emscjmp[] = {
    #embed "../../tests/plugins/refused-emscjmp.wasm"
};
static u8 pt_testemsc[] = {
    #embed "../../tests/plugins/testemsc.wasm"
};
static u8 pt_memory[] = {
    #embed "../../tests/plugins/refused-memory.wasm"
};
static u8 pt_testwasi[] = {
    #embed "../../tests/plugins/testwasi.wasm"
};
static u8 pt_libc[] = {
    #embed "../../tests/plugins/libc.wasm"
};
static u8 pt_rust[] = {
    #embed "../../tests/plugins/rust.wasm"
};
static u8 pt_testtool[] = {
    #embed "../../tests/plugins/testtool.wasm"
};
static u8 pt_wrongsig[] = {
    #embed "../../tests/plugins/refused-wrongsig.wasm"
};
static u8 pt_unknown[] = {
    #embed "../../tests/plugins/refused-unknown.wasm"
};
static u8 pt_brave[] = {
    #embed "../../tests/plugins/brave.wasm"
};
static u8 pt_testagent[] = {
    #embed "../../tests/plugins/testagent.wasm"
};
static u8 pt_testskill[] = {
    #embed "../../tests/plugins/testskill.wasm"
};
static u8 pt_testserve[] = {
    #embed "../../tests/plugins/testserve.wasm"
};
static u8 pt_testserve64[] = {
    #embed "../../tests/plugins/testserve64.wasm"
};
static u8 pt_testnet[] = {
    #embed "../../tests/plugins/testnet.wasm"
};
static u8 pt_testnet64[] = {
    #embed "../../tests/plugins/testnet64.wasm"
};
static u8 pt_testplug64[] = {
    #embed "../../tests/plugins/testplug64.wasm"
};
static u8 pt_testtool64[] = {
    #embed "../../tests/plugins/testtool64.wasm"
};
static u8 pt_testagent64[] = {
    #embed "../../tests/plugins/testagent64.wasm"
};
static u8 pt_imports[] = {
    #embed "../../tests/plugins/imports.wasm"
};
static u8 pt_imports64[] = {
    #embed "../../tests/plugins/imports64.wasm"
};
static u8 pt_wrongsig64[] = {
    #embed "../../tests/plugins/refused-wrongsig64.wasm"
};
static u8 pt_wasi64[] = {
    #embed "../../tests/plugins/refused-wasi64.wasm"
};
static u8 pt_emsc64[] = {
    #embed "../../tests/plugins/refused-emsc64.wasm"
};
static u8 pt_deep[] = {
    #embed "../../tests/plugins/deep.wasm"
};
static u8 pt_gcbytes[] = {
    #embed "../../tests/plugins/gcbytes.wasm"
};
static u8 pt_recimport[] = {
    #embed "../../tests/plugins/recimport.wasm"
};
static u8 pt_gcimm[] = {
    #embed "../../tests/plugins/refused-gcimm.wasm"
};
static u8 pt_gci16[] = {
    #embed "../../tests/plugins/refused-gci16.wasm"
};
static u8 pt_ptr64[] = {
    #embed "../../tests/plugins/refused-ptr64.wasm"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

// The test plugins of the pass under way: wasm32's, then wasm64's
static Str ptplug;
static Str pttoolmod;
static Str ptagentmod;
static Str ptservemod;
static Str ptnetmod;
static b32 ptdebug;  // and whether each is loaded for debugging, as none is debugged

static Str ptptr(Arena *a, Str doc, Str ptr)
{
    Arena   s = carve(a, 1<<16);
    JsonPtr r = jsonptr(s, doc, ptr);
    return r.err ? istr(a, r.err) : clone(a, r.val);
}

// The results of jobs, as plugstep gives them.
struct PtSeen {
    Arena *a       = {};
    i32    n       = {};
    i32    verdict = {};
    Str    reply   = {};
    Str    why     = {};
    i64    serial  = {};
    i32    code    = {};
    Str    body    = {};
    b32    late    = {};
    Str    display = {};
    i64    fuel    = {};
};

static void ptdone(void *ctx, Plugin *, PlugJob *j, PlugResult *r)
{
    PtSeen *s = (PtSeen *)ctx;
    s->n++;
    s->late    = r->late;
    s->verdict = r->verdict;
    s->reply   = clone(s->a, r->reply);
    s->why     = clone(s->a, r->why);
    s->serial  = j->serial;
    s->code    = r->code;
    s->body    = clone(s->a, r->body);
    s->display = clone(s->a, r->display);
    s->fuel    = r->fuel;
}

// An absolute path in tests: on Windows, with a drive.
static Str ptpath(Arena *a, Str path)
{
    return HOST_WINDOWS ? concat(a, "C:", path) : path;
}

static Plugin *ptload(Os *os, Arena scratch, Str wasm, Str config, i64 fuel = 10000000)
{
    os_write(os, scratch, "/p/x.wasm", wasm);
    Plugin  *p = plugnew(os, "x");
    PlugConf c = {};
    c.debug = ptdebug;
    c.path    = "/p/x.wasm";
    c.config  = config;
    c.datadir = ptpath(&scratch, "/p/x");
    c.logpath = "/p/x.log";
    c.fuel    = fuel;
    c.timeout = 10*PLUG_TICKS;
    c.memory  = PLUG_MEMORY;
    c.enabled = 1;
    plugconfigure(p, scratch, &c);
    plugload(p, scratch);
    return p;
}

// Steps until it needs none, at most max: how many it took.
static i32 ptrun(Plugin *p, Arena scratch, PtSeen *s, i32 max = 1000)
{
    i32 n = 0;
    for (; n<max && plugdue(p)>=0; n++) {
        plugstep(p, scratch, os_ticks(p->os), ptdone, s);
    }
    return n;
}

static Str ptjudge(Arena *a, Str name, Str input, Str cwd)
{
    Buf     b(a, 256);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "sid", "s1");
    putstrkey(&w, "call", "c1");
    putstrkey(&w, "name", name);
    putkey(&w, "input");
    putraw(&w, input);
    putstrkey(&w, "cwd", cwd);
    putkey(&w, "attended");
    putbool(&w, 1);
    putend(&w);
    return finish(&b);
}

// Whether the log in memory has a line containing text.
static Str ptlogged(Arena *a, Plugin *p, Str text)
{
    for (i64 s = p->seq; s>0 && s>p->seq-PLUG_LINES; s--) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        if (find(Str{l->text, l->len}, text) >= 0) {
            return "1";
        }
    }
    (void)a;
    return "0";
}

// How many lines in the log in memory are text.
static i64 ptcount(Plugin *p, Str text)
{
    i64 n = 0;
    for (i64 s = p->seq; s>0 && s>p->seq-PLUG_LINES; s--) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        n += Str{l->text, l->len} == text;
    }
    return n;
}

// A member of its status (putplugin), by JSON Pointer, as JSON.
static Str ptstatus(Arena *a, Plugin *p, Str ptr)
{
    Arena   s = *a;
    Buf     b(&s, 4096);
    JsonOut w = {&b};
    putplugin(&w, p, p->seq);
    Str doc = finish(&b);
    Str r   = ptptr(&s, doc, ptr);
    return clone(a, r);
}

// The reply of a judgment by testplug's fs mode: what the file
// operation cmd names did.
static Str ptfs(Plugin *p, Arena *a, Arena scratch, Str cmd)
{
    PtSeen  seen = {a};
    Buf     b(&scratch, 64 + 2*cmd.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "command", cmd);
    putend(&w);
    Str input = finish(&b);
    plugsubmit(p, PJ_JUDGE, ptjudge(&scratch, "shell", input, "/w"), 0, "s1", 1);
    ptrun(p, scratch, &seen);
    return seen.reply;
}

static void testplugunits(Test *t)
{
    Arena a = t->perm;
    static struct { i64 fuel; Str want; } fuels[] = {
        {10000000, "10 M"}, {0, "0 M"}, {200000, "0.2 M"}, {250000, "0.25 M"},
        {1234567, "1.234 M"}, {999, "0.001 M"}, {1000000000, "1000 M"},
    };
    for (iz i = 0; i < countof(fuels); i++) {
        Buf b(&a, 32);
        printmfuel(&b, fuels[i].fuel);
        expect(t, concat(&a, "mfuel ", istr(&a, fuels[i].fuel)), finish(&b), fuels[i].want);
    }
    static struct { i64 ticks; Str want; } times[] = {
        {0, "0.0 ms"}, {400, "0.4 ms"}, {25000, "25 ms"}, {9960, "10 ms"},
        {1301000, "1301 ms"},
    };
    for (iz i = 0; i < countof(times); i++) {
        Buf b(&a, 32);
        printms(&b, times[i].ticks);
        expect(t, concat(&a, "ms ", istr(&a, times[i].ticks)), finish(&b), times[i].want);
    }
}

// testtool loaded, or wasm, with the secret token, the hosts it
// declares, and a mailbox for its requests' records.
static Plugin *pttool(Os *os, Arena *a, Arena scratch, PlugNet *net, Str mode, Str token,
                      Str wasm = {})
{
    wasm = wasm.len ? wasm : pttoolmod;
    os_write(os, scratch, "/p/x.wasm", wasm);
    Plugin  *p = plugnew(os, "x");
    Str      names[]  = {"token"};
    Str      values[] = {token};
    Str      hosts[]  = {"api.example.com", "http://localhost:8080"};
    PlugConf c = {};
    c.debug = ptdebug;
    c.path         = "/p/x.wasm";
    c.config       = concat(&scratch, concat(&scratch, "{\"mode\":\"", mode), "\"}");
    c.datadir      = ptpath(&scratch, "/p/x");
    c.logpath      = "/p/x.log";
    c.fuel         = 10000000;
    c.timeout      = 10*PLUG_TICKS;
    c.tooltimeout  = 120*PLUG_TICKS;
    c.memory       = PLUG_MEMORY;
    c.enabled      = 1;
    c.hosts        = {hosts, 2, 2};
    c.secretnames  = {names, 1, 1};
    c.secretvalues = {values, 1, 1};
    plugconfigure(p, scratch, &c);
    plugload(p, scratch);
    net->mbox = newmailbox(a, 1<<20, 0, 0);
    p->net    = net;
    return p;
}

// A tool call's input, as the engine makes it (pluginput).
static Str pttoolin(Arena *a, Str name, Str args)
{
    Buf     b(a, 256 + 2*args.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "sid", "s1");
    putstrkey(&w, "call", "c1");
    putstrkey(&w, "name", name);
    putstrkey(&w, "args", args);
    putkey(&w, "input");
    putraw(&w, args);
    putstrkey(&w, "cwd", "/w");
    putkey(&w, "attended");
    putbool(&w, 1);
    putend(&w);
    return finish(&b);
}

// Steps while it has work now, or records come, the records of its
// requests delivered before each (those of a redirect followed come as
// the first's are delivered): how many it took.
static i32 ptrunnet(Plugin *p, Arena scratch, PtSeen *s, PlugNet *net, i32 max = 1000)
{
    i32 n = 0;
    for (; n < max; n++) {
        Mail m   = mailtake(net->mbox);
        b32  got = 0;
        for (Record r = mailnext(&m); r.ok; r = mailnext(&m)) {
            plughttprecord(p, scratch, r.type, r.id, r.data);
            got = 1;
        }
        i64 due = plugdue(p);
        if (due>=0 && due<=os_ticks(p->os)) {
            plugstep(p, scratch, os_ticks(p->os), ptdone, s);
        } else if (!got) {
            break;
        }
    }
    return n;
}

static Str ptfetch(Plugin *p, Arena *a, Arena scratch, PlugNet *net, Str args, i64 serial)
{
    PtSeen seen = {a};
    plugsubmit(p, PJ_TOOL, pttoolin(&scratch, "tt_fetch", args), 0, "s1", serial);
    ptrunnet(p, scratch, &seen, net);
    if (!seen.n) {
        return "(no result)";
    }
    return seen.body.len ? seen.body : seen.reply;  // as the engine takes it
}

// A plugin as a computer delivers it to a thin engine, of wasm, offered
// as judging (judge), its module still on its way (plugfetching).
static Plugin *ptgift(Os *os, Arena scratch, Str wasm, Str config, b32 judge)
{
    Plugin  *p = plugnew(os, "x");
    PlugConf c = {};
    c.debug = ptdebug;
    c.path        = "/p/d/x.wasm";
    c.config      = config;
    c.datadir     = ptpath(&scratch, "/p/x@box");
    c.logpath     = "/p/x@box.log";
    c.fuel        = 10000000;
    c.timeout     = 10*PLUG_TICKS;
    c.tooltimeout = 120*PLUG_TICKS;
    c.memory      = PLUG_MEMORY;
    c.enabled     = 1;
    c.sha         = cfgsha256(&scratch, wasm);
    c.from        = "box";
    c.judge       = judge;
    plugconfigure(p, scratch, &c);
    plugfetching(p, scratch);
    return p;
}

// A delivered plugin whose module is on its way: the judgments its offer
// says it makes wait for it, then are judged once it loads in place; one
// past its deadline first is asked about, saying why; those of a module
// that judges nothing pass; and a module other than the one offered
// doesn't load, its waiting judgments then asked about.
static void testplugfetching(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);
    Str    plug = ptplug;
    Str    tool = pttoolmod;
    Str    in   = ptjudge(a, "shell", "{\"command\":\"ls\"}", "/w");

    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptgift(os, x, plug, "{\"mode\":\"deny\"}", 1);
        PtSeen  seen = {a};
        expect(t, "fetching.state", ptstatus(a, p, "/state"), "\"fetching\"");
        expect(t, "fetching.from", ptstatus(a, p, "/from"), "\"box\"");
        expect(t, "fetching.wants", istr(a, plugwants(p, "shell")), "1");
        plugsubmit(p, PJ_JUDGE, in, os->now + 5*PLUG_TICKS, "s1", 1);
        expect(t, "fetching.due", istr(a, plugdue(p) - os->now), istr(a, 5*PLUG_TICKS));
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "fetching.waits", istr(a, seen.n), "0");
        os_write(os, x, "/p/d/x.wasm", plug);
        expect(t, "fetching.loads", istr(a, plugfetched(p, x, ptdone, &seen)), "1");
        ptrun(p, x, &seen);
        expect(t, "fetching.judged", istr(a, seen.n), "1");
        expect(t, "fetching.verdict", istr(a, seen.verdict), istr(a, PLUG_DENY));
        expect(t, "fetching.on", ptstatus(a, p, "/state"), "\"on\"");
        expect(t, "fetching.logkept", ptlogged(a, p, "fetching its module from box"), "1");
        plugfree(p);
    }

    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptgift(os, x, plug, "{\"mode\":\"deny\"}", 1);
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, in, os->now + PLUG_TICKS, "s1", 1);
        os->now += 2*PLUG_TICKS;
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "fetching.late", istr(a, seen.n), "1");
        expect(t, "fetching.ask", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "fetching.why", seen.why, "its module didn't come in time from box");
        expect(t, "fetching.still", ptstatus(a, p, "/state"), "\"fetching\"");
        expect(t, "fetching.idle", istr(a, plugdue(p)), "-1");
        plugfree(p);
    }

    {
        // Offered as judging, but its module exports no judge
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptgift(os, x, tool, "{}", 1);
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, in, os->now + 5*PLUG_TICKS, "s1", 1);
        os_write(os, x, "/p/d/x.wasm", tool);
        plugfetched(p, x, ptdone, &seen);
        expect(t, "fetching.pass", istr(a, seen.n), "1");
        expect(t, "fetching.passes", istr(a, seen.verdict), istr(a, PLUG_PASS));
        plugfree(p);
    }

    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptgift(os, x, plug, "{}", 1);
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, in, os->now + 5*PLUG_TICKS, "s1", 1);
        os_write(os, x, "/p/d/x.wasm", tool);  // not the one offered
        expect(t, "fetching.other", istr(a, plugfetched(p, x, ptdone, &seen)), "0");
        expect(t, "fetching.otherstate", ptstatus(a, p, "/state"), "\"failed\"");
        expect(t, "fetching.otherwhy", ptstatus(a, p, "/problem"),
               "\"its module isn't the one offered: /p/d/x.wasm\"");
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "fetching.otherask", istr(a, seen.n==1 && seen.verdict==PLUG_ASK), "1");
        plugfree(p);
    }
}

// The engine's relay hook, in tests: each request kept, then answered by
// the routes, as os_http would answer it.
struct PtRelay {
    Arena *a;
    Os    *os;
    i32    n;
    Str    url;
    Str    method;
    Str    body;
};

static void *ptrelayopen(void *ctx, HttpReq *r, Str, Arena scratch)
{
    PtRelay *x = (PtRelay *)ctx;
    x->n++;
    x->url    = clone(x->a, r->url);
    x->method = clone(x->a, r->method);
    x->body   = clone(x->a, r->body);
    return os_http(x->os, r, scratch);
}

static void ptrelaynone(void *, void *) {}

// A delivered plugin's request goes through the computer that delivered
// it (relay://plugin/NAME/http), its secret unfilled, as checked here
// with what the offer grants, and its response is the computer's; on a
// machine with no network, it is refused unsent.
static void testplugrelay(Test *t)
{
    Arena  perm = t->perm;
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);
    Str    tool = pttoolmod;
    Str    args = "{\"url\":\"https://api.example.com/v1\",\"method\":\"POST\","
                  "\"body\":\"hello\",\"header\":\"Bearer {{token}}\"}";
    for (i32 net = 1; net >= 0; net--) {
        Os     *os  = newos(a, 1<<20);
        PtRelay rl  = {};
        PlugNet pn  = {};
        Str     names[] = {"token"};
        Str     none[]  = {Str{}};
        Str     hosts[] = {"api.example.com"};
        Plugin *p   = plugnew(os, "x");
        PlugConf c  = {};
        c.debug = ptdebug;
        c.path         = "/p/d/x.wasm";
        c.config       = "{\"mode\":\"\"}";
        c.datadir      = ptpath(&x, "/p/x@box");
        c.logpath      = "/p/x@box.log";
        c.fuel         = 10000000;
        c.timeout      = 10*PLUG_TICKS;
        c.tooltimeout  = 120*PLUG_TICKS;
        c.memory       = PLUG_MEMORY;
        c.enabled      = 1;
        c.hosts        = {hosts, 1, 1};
        c.secretnames  = {names, 1, 1};
        c.secretvalues = {none, 1, 1};
        c.secretset    = 1;  // set there
        c.sha          = cfgsha256(&x, tool);
        c.from         = "box";
        c.net          = net;
        os_write(os, x, "/p/d/x.wasm", tool);
        plugconfigure(p, x, &c);
        plugload(p, x);
        rl.a     = a;
        rl.os    = os;
        pn.mbox  = newmailbox(a, 1<<20, 0, 0);
        pn.ctx   = &rl;
        pn.relay = ptrelayopen;
        pn.stop  = ptrelaynone;
        pn.free  = ptrelaynone;
        p->net   = &pn;
        vroute(os, "relay://plugin/x/http", 200, "X-Echo: Bearer [secret]\r\n", "done there");
        Str got = ptfetch(p, a, x, &pn, args, 1);
        Str pre = concat(a, "relay.", net ? Str("net.") : Str("nonet."));
        if (net) {
            expect(t, concat(a, pre, "sent"), istr(a, rl.n), "1");
            expect(t, concat(a, pre, "url"), rl.url, "relay://plugin/x/http");
            expect(t, concat(a, pre, "method"), rl.method, "POST");
            Cut     body = cut(rl.body, '\n');
            JsonDoc d    = jsonparse(a, body.head);
            Str     req  = jsonstr(jsonget(d.root, "request"));
            JsonDoc q    = jsonparse(a, req);
            expect(t, concat(a, pre, "requrl"), jsonstr(jsonget(q.root, "url")),
                   "https://api.example.com/v1");
            expect(t, concat(a, pre, "unfilled"),
                   jsonstr(jsonget(jsonget(q.root, "headers"), "x-token")), "Bearer {{token}}");
            expect(t, concat(a, pre, "body"), body.tail, "hello");
            expect(t, concat(a, pre, "result"), got,
                   "200\n{\"x-echo\":\"Bearer [secret]\"}\ndone there");
            // Another host than those it declares: refused here, unsent
            Str far[] = {"https://example.org/x?{{token}}", "http://api.example.com/v1",
                         "https://api.example.com:8443/v1"};
            for (i32 i = 0; i < countof(far); i++) {
                Str to = concat(a, concat(a, "{\"url\":\"", far[i]), "\"}");
                expect(t, concat(a, concat(a, pre, "denied."), istr(a, i)),
                       ptfetch(p, a, x, &pn, to, 2+i), "error -4");
            }
            expect(t, concat(a, pre, "unsent"), istr(a, rl.n), "1");
            expect(t, concat(a, pre, "deniedwhy"),
                   ptlogged(a, p, "http_open refused a request that goes to https://example.org, "
                                  "which neither its manifest's hosts nor a url setting names, "
                                  "as a delivered plugin's must"), "1");
            expect(t, concat(a, pre, "hosts"), ptstatus(a, p, "/hosts"), "[\"api.example.com\"]");
        } else {
            expect(t, concat(a, pre, "unsent"), istr(a, rl.n), "0");
            expect(t, concat(a, pre, "result"), got, "error -4");
            expect(t, concat(a, pre, "why"),
                   ptlogged(a, p, "this machine has no network, so its plugins reach none"),
                   "1");
        }
        plugfree(p);
    }
}

// Tool calls: each in a worker, as many at once as there are workers,
// and their requests, with the secret put in and taken out
static void testplugtools(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);  // scratch, apart from results in a
    Str    tok  = "s3cr3t-t0ken-value";

    // A call runs in a worker, initialized as one, kept for the next
    // call, and let go once idle for a minute
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", tok);
        PtSeen  seen = {a};
        ptrunnet(p, x, &seen, &net);
        expect(t, "tool.main", istr(a, p->slots[0].ready), "1");
        expect(t, "tool.noworker", istr(a, p->slots[1].inst!=0), "0");
        expect(t, "tool.has", istr(a, p->hastool), "1");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{\"text\":\"hi\"}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "tool.echo", seen.reply, "tt_echo worker: {\"text\":\"hi\"}");
        expect(t, "tool.code", istr(a, seen.code), "0");
        expect(t, "tool.why", seen.why, "");
        expect(t, "tool.serial", istr(a, seen.serial), "1");
        expect(t, "tool.worker", istr(a, p->slots[1].ready), "1");
        expect(t, "tool.roles", concat(a, ptlogged(a, p, "testtool: initialized as main"),
                                       ptlogged(a, p, "testtool: initialized as worker")), "11");
        expect(t, "tool.ready", ptlogged(a, p, "a worker is ready"), "1");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 2);
        ptrunnet(p, x, &seen, &net);
        expect(t, "tool.reused", istr(a, ptcount(p, "testtool: initialized as worker")), "1");
        i32 workers = 0;
        for (i32 i = 1; i < PLUG_SLOTS; i++) {
            workers += p->slots[i].inst != 0;
        }
        expect(t, "tool.one", istr(a, workers), "1");

        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_fail", "{}"), 0, "s1", 3);
        ptrunnet(p, x, &seen, &net);
        expect(t, "tool.fail", concat(a, concat(a, istr(a, seen.code), "|"), seen.reply),
               "1|tt_fail failed, as asked");

        expect(t, "tool.counts", concat(a, concat(a, istr(a, p->tooled), "|"),
                                        istr(a, p->toolfailed)), "3|1");

        // A trap fails the call and discards its worker alone
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_trap", "{}"), 0, "s1", 4);
        ptrunnet(p, x, &seen, &net);
        expect(t, "trap.why", istr(a, startswith(seen.why, "it trapped")), "1");
        expect(t, "trap.logged", ptlogged(a, p, "a tool call failed: it trapped"), "1");
        expect(t, "trap.on", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "trap.main", istr(a, p->slots[0].inst!=0), "1");
        expect(t, "trap.worker", istr(a, p->slots[1].inst!=0), "0");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 5);
        ptrunnet(p, x, &seen, &net);
        expect(t, "trap.after", seen.reply, "tt_echo worker: {}");

        os->now += PLUG_IDLE;
        ptrunnet(p, x, &seen, &net);
        expect(t, "idle.gone", istr(a, p->slots[1].inst!=0), "0");
        expect(t, "idle.logged", ptlogged(a, p, "a worker idle for a minute is let go"), "1");
        expect(t, "idle.main", istr(a, p->slots[0].inst!=0), "1");
        plugunload(p, x, ptdone, &seen);
        plugfree(p);
    }

    // Calls at once run at once, a worker each, and the rest wait for
    // one; a call forgotten is cancelled, one past its deadline fails
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", tok);
        PtSeen  seen = {a};
        for (i32 i = 1; i <= PLUG_WORKERS+1; i++) {
            plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_wait", "{\"ms\":1000}"), 0, "s1", i);
        }
        ptrunnet(p, x, &seen, &net);
        i32 asleep = 0;
        for (i32 i = 1; i < PLUG_SLOTS; i++) {
            asleep += p->slots[i].wait.kind == PW_SLEEP;
        }
        expect(t, "many.atonce", istr(a, asleep), istr(a, PLUG_WORKERS));
        expect(t, "many.queued", istr(a, p->ntjobs), "1");
        expect(t, "many.none", istr(a, seen.n), "0");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "many.first", istr(a, seen.n), istr(a, PLUG_WORKERS));
        expect(t, "many.reply", seen.reply, "waited: 0");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "many.all", istr(a, seen.n), istr(a, PLUG_WORKERS+1));

        i32 n = seen.n;
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_wait", "{\"ms\":60000}"), 0, "s1", 20);
        ptrunnet(p, x, &seen, &net);
        plugforget(p, "s1", 20);
        ptrunnet(p, x, &seen, &net);
        expect(t, "forget.logged",
               ptlogged(a, p, "a tool call is no longer wanted, so it is cancelled"), "1");
        expect(t, "forget.none", istr(a, seen.n - n), "0");
        expect(t, "forget.idle", istr(a, p->slots[1].phase), istr(a, PH_NONE));

        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_wait", "{\"ms\":60000}"),
                   os_ticks(os) + PLUG_TICKS, "s1", 21);
        ptrunnet(p, x, &seen, &net);
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "late.why", seen.why, "it didn't answer in time");
        expect(t, "late.late", istr(a, seen.late), "1");
        expect(t, "late.logged", ptlogged(a, p, "a tool call took too long, so it is cancelled"),
               "1");

        // Unloading fails the calls running and those waiting
        for (i32 i = 30; i <= 30+PLUG_WORKERS; i++) {
            plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_wait", "{\"ms\":60000}"), 0, "s1", i);
        }
        ptrunnet(p, x, &seen, &net);
        n = seen.n;
        plugunload(p, x, ptdone, &seen);
        expect(t, "unload.tools", istr(a, seen.n - n), istr(a, PLUG_WORKERS+1));
        expect(t, "unload.why", seen.why, "the plugin was unloaded");
        expect(t, "unload.workers", istr(a, p->slots[1].inst!=0), "0");
        plugfree(p);
    }

    // A worker that declines fails its call, and the plugin goes on
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "workerfail", tok);
        PtSeen  seen = {a};
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "decline.why", seen.why, "its prospero_init declined as a worker: "
               "testtool declines as a worker, as asked");
        expect(t, "decline.trace", ptlogged(a, p, "no source lines"), "0");  // nor any line
        expect(t, "decline.on", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "decline.main", istr(a, p->slots[0].ready), "1");
        expect(t, "decline.gone", istr(a, p->slots[1].inst!=0), "0");
        plugfree(p);
    }

    // HTTP: requests go anywhere, the hosts it declares or not, the
    // secret put in, and taken out of the response
    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        Plugin *p   = pttool(os, a, x, &net, "", tok);
        vroute(os, "https://api.example.com/v1/x?k=s3cr3t-t0ken-value", 200,
               "Content-Type: text/plain\r\nX-Echo: s3cr3t-t0ken-value\r\nX-Echo: two\r\n",
               "hello s3cr3t-t0ken-value world");
        vroute(os, "http://localhost:8080/ping", 204, "", "");
        expect(t, "http.get", ptfetch(p, a, x, &net,
               "{\"url\":\"https://api.example.com/v1/x?k={{token}}\","
               "\"header\":\"Bearer {{token}}\"}", 1),
               "200\n{\"content-type\":\"text/plain\",\"x-echo\":\"[secret], two\"}\n"
               "hello [secret] world");
        expect(t, "http.sent.token",
               istr(a, find(os->request, "x-token: Bearer s3cr3t-t0ken-value\r\n")>=0), "1");
        expect(t, "http.sent.identity",
               istr(a, find(os->request, "Accept-Encoding: identity\r\n")>=0), "1");
        expect(t, "http.sent.agent", istr(a, find(os->request, "User-Agent: prospero/")>=0), "1");
        expect(t, "http.closed", istr(a, p->slots[1].http[0].id), "0");
        expect(t, "http.plain", ptfetch(p, a, x, &net,
               "{\"url\":\"http://localhost:8080/ping\"}", 2), "204\n{}\n");
        vroute(os, "https://example.org/", 200, "", "elsewhere");
        vroute(os, "http://api.example.com/", 200, "", "plain");
        expect(t, "http.elsewhere", ptfetch(p, a, x, &net,
               "{\"url\":\"https://example.org/\"}", 3), "200\n{}\nelsewhere");
        expect(t, "http.nossl", ptfetch(p, a, x, &net,
               "{\"url\":\"http://api.example.com/\"}", 4), "200\n{}\nplain");
        expect(t, "http.unknown", ptfetch(p, a, x, &net,
               "{\"url\":\"https://api.example.com/\",\"header\":\"{{nope}}\"}", 5), "error -6");
        expect(t, "http.failed", ptfetch(p, a, x, &net,
               "{\"url\":\"https://api.example.com/none\"}", 6), "error -8");
        expect(t, "http.failed.logged", ptlogged(a, p, "http_open: GET "
               "https://api.example.com/none failed: not supported in tests"), "1");
        expect(t, "http.uses", ptstatus(a, p, "/uses"),
               "[\"files\",\"sleep\",\"http\",\"display\"]");
        expect(t, "http.hosts", ptstatus(a, p, "/hosts"), "[]");  // any
        expect(t, "http.secrets", ptstatus(a, p, "/secrets"), "[\"token\"]");
        expect(t, "http.tools", ptstatus(a, p, "/tools"),
               "{\"names\":[\"tt_echo\",\"tt_fetch\",\"tt_wait\",\"tt_fail\",\"tt_trap\",\"tt_display\"],"
               "\"calls\":6,\"failed\":0,\"running\":0,\"queued\":0,\"workers\":1}");
        expect(t, "http.leak", ptlogged(a, p, tok), "0");
        plugfree(p);

        // An unset secret is refused where a request names it
        p = pttool(os, a, x, &net, "", "");
        expect(t, "http.unset", ptfetch(p, a, x, &net,
               "{\"url\":\"https://api.example.com/\",\"header\":\"{{token}}\"}", 1), "error -4");
        expect(t, "http.unset.logged", ptlogged(a, p, "names {{token}}, a secret that isn't set"),
               "1");
        expect(t, "http.unset.status", ptstatus(a, p, "/secrets"), "[]");
        plugfree(p);
    }

    // A body's secret is found though split between its records, and a
    // body held past PLUG_HTTPBUF unread is stopped
    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        Plugin *p   = pttool(os, a, x, &net, "", tok);
        PlugHttp *h = &p->slots[1].http[0];
        h->id     = (u64)1<<62 | 99;
        h->region = os_reserve(os, PLUG_HTTPHEAD + PLUG_HTTPBUF + 4096);
        h->buf    = (u8 *)h->region->base + PLUG_HTTPHEAD;
        i32 ok    = 200;
        i32 done  = HTTP_OK;
        plughttprecord(p, x, HTTP_HEAD, h->id, {(u8 *)&ok, 4});
        plughttprecord(p, x, HTTP_BODY, h->id, "abc s3cr3t-t0");
        expect(t, "split.held", Str{h->buf + h->off, h->len - h->pend - h->off}, "abc ");
        plughttprecord(p, x, HTTP_BODY, h->id, "ken-value def");
        expect(t, "split.whole", istr(a, h->pend), "0");  // a stream's line comes at once
        plughttprecord(p, x, HTTP_DONE, h->id, {(u8 *)&done, 4});
        expect(t, "split.body", Str{h->buf + h->off, h->len - h->pend - h->off},
               "abc [secret] def");
        expect(t, "split.ended", concat(a, istr(a, h->ended), istr(a, h->err)), "10");
        plughttpclose(p, h);

        h->id     = (u64)1<<62 | 100;
        h->region = os_reserve(os, PLUG_HTTPHEAD + PLUG_HTTPBUF + 4096);
        h->buf    = (u8 *)h->region->base + PLUG_HTTPHEAD;
        plughttprecord(p, x, HTTP_HEAD, h->id, {(u8 *)&ok, 4});
        plughttprecord(p, x, HTTP_BODY, h->id, "kept s3cr");
        Str big = {h->buf, PLUG_HTTPBUF};  // its bytes aren't read
        plughttprecord(p, x, HTTP_BODY, h->id, big);
        expect(t, "over.ended", concat(a, istr(a, h->ended), istr(a, h->err)),
               concat(a, "1", istr(a, PLUG_ELIMIT)));
        expect(t, "over.kept", Str{h->buf + h->off, h->len - h->pend - h->off}, "kept ");
        expect(t, "over.logged", ptlogged(a, p, "held more than 16 MB unread"), "1");
        expect(t, "over.stray", istr(a, plughttprecord(p, x, HTTP_BODY, (u64)1<<62 | 7, "x")), "1");
        expect(t, "over.other", istr(a, plughttprecord(p, x, HTTP_BODY, 7, "x")), "0");
        plughttpclose(p, h);
        plugfree(p);
    }

    // A tool's display: the user's, beside the reply the agent reads; a
    // later call replaces it, len 0 clears it, past 64 KiB is too long,
    // and each call starts with none
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        PlugFs *fs   = alloc<PlugFs>(a);  // its folder, which dot.png goes in
        fs->os   = os;
        fs->perm = a;
        os_mkdirs(os, x, ptpath(a, "/p/x"));
        Plugin *p    = pttool(os, a, x, &net, "", tok);
        PtSeen  seen = {a};
        p->fs = fs;
        ptrunnet(p, x, &seen, &net);
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"text\":\"**hi**\"}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.text", seen.display, "**hi**");
        expect(t, "display.reply", seen.reply, "tt_display: 0");  // and dot.png written
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"mode\":\"twice\",\"text\":\"second\"}"),
                   0, "s1", 2);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.replaced", seen.display, "second");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"mode\":\"none\"}"), 0, "s1", 3);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.reset", seen.display, "");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"mode\":\"clear\",\"text\":\"gone\"}"),
                   0, "s1", 6);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.cleared", concat(a, seen.reply, concat(a, "|", seen.display)),
               "tt_display: 0|");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"mode\":\"big\"}"), 0, "s1", 4);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.limit", seen.reply,
               concat(a, "tt_display: ", istr(a, PLUG_ELIMIT)));
        expect(t, "display.limitnone", seen.display, "");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_display", "{\"text\":\"\"}"), 0, "s1", 5);
        ptrunnet(p, x, &seen, &net);
        expect(t, "display.default", cut(seen.display, '\n').head, "Displayed for you:");
        expect(t, "display.uses", ptstatus(a, p, "/uses"),
               "[\"files\",\"sleep\",\"http\",\"display\"]");
        plugfree(p);
    }
}

// Steps, its requests' records delivered, until a call makes a request
// for the agent: its slot, the request now taken, else null.
static PlugSlot *ptagent(Plugin *p, Arena scratch, PtSeen *s, PlugNet *net, i32 max = 100)
{
    for (i32 n = 0; n < max; n++) {
        PlugSlot *w = plugagentnext(p);
        if (w) {
            return w;
        }
        Mail m = mailtake(net->mbox);
        for (Record r = mailnext(&m); r.ok; r = mailnext(&m)) {
            plughttprecord(p, scratch, r.type, r.id, r.data);
        }
        i64 due = plugdue(p);
        if (due<0 || due>os_ticks(p->os)) {
            break;
        }
        plugstep(p, scratch, os_ticks(p->os), ptdone, s);
    }
    return 0;
}

// A request for the agent, briefly: its op, path or URL, and the rest.
static Str ptagentreq(Arena *a, PlugSlot *s)
{
    PlugAgent *q = plugagentreq(s);
    Buf        b(a, 64 + q->path.len + q->url.len + q->data.len);
    print(&b, (i64)q->op);
    print(&b, "|");
    print(&b, q->op==PA_FETCH ? q->url : q->path);
    print(&b, "|");
    print(&b, q->op==PA_FETCH ? q->timeout : q->op==PA_WRITE ? (i64)q->mode : q->off);
    print(&b, "|");
    print(&b, (i64)q->cap);
    print(&b, "|");
    print(&b, q->data);
    return finish(&b);
}

// Requests for the agent: a tool's call waits for the engine, which
// takes each once, and answers it, or lets the user allow it to serve
// it again; its time stops while the user is asked; its fetches, the
// redirects on their host followed; a judgment's reads, but no writes;
// and in init, nothing
static void testplugagent(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);  // scratch, apart from results in a
    Str    ta   = ptagentmod;
    Str    tp   = ptplug;

    // A tool's read waits for the engine, which takes it once; answered,
    // the call goes on with as much as its room holds. The status says
    // what it uses
    {
        Os      *os   = newos(a, 1<<20);
        PlugNet  net  = {};
        Plugin  *p    = pttool(os, a, x, &net, "", "", ta);
        PtSeen   seen = {a};
        ptrunnet(p, x, &seen, &net);
        expect(t, "agent.uses", ptstatus(a, p, "/uses"), "[\"agent_files\",\"agent_web\"]");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_read",
                   "{\"path\":\"x.txt\",\"offset\":3,\"cap\":4}"), 0, "s1", 1);
        PlugSlot *s = ptagent(p, x, &seen, &net);
        expect(t, "agent.waits", istr(a, s && s->role==PR_WORKER), "1");
        if (s) {
            i64 id = s->wait.job;
            expect(t, "agent.read", ptagentreq(a, s), "1|x.txt|3|4|");
            expect(t, "agent.once", istr(a, plugagentnext(p)!=0), "0");
            expect(t, "agent.find", istr(a, plugagentfind(p, id)==s), "1");
            expect(t, "agent.idle", istr(a, plugdue(p)>os_ticks(os)), "1");
            plugagentdone(s, 4, "abcdefgh");
            expect(t, "agent.found", istr(a, plugagentfind(p, id)!=0), "0");
            ptrunnet(p, x, &seen, &net);
            expect(t, "agent.reply", seen.reply, "read 4: abcd");
            expect(t, "agent.ended", istr(a, s->wait.kind), "0");
        }

        // A write, allowed by the user: the engine takes it again
        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_write",
                   "{\"path\":\"y.txt\",\"text\":\"hi\",\"mode\":\"append\"}"),
                   0, "s1", 2);
        s = ptagent(p, x, &seen, &net);
        expect(t, "allow.write", s ? ptagentreq(a, s) : Str("(none)"),
               concat(a, concat(a, "2|y.txt|", istr(a, PF_APPEND)), "|0|hi"));
        if (s) {
            GuardPath gp = {};
            gp.path = "/w/y.txt";
            plugagentallow(s, gp);
            expect(t, "allow.again", istr(a, plugagentnext(p)==s), "1");
            expect(t, "allow.path", plugagentreq(s)->gp.path, "/w/y.txt");
            expect(t, "allow.allowed", istr(a, plugagentreq(s)->allowed), "1");
            plugagentdone(s, 0, {});
            ptrunnet(p, x, &seen, &net);
            expect(t, "allow.reply", seen.reply, "wrote");
        }

        // Its time stops while the user is asked, however long, and goes
        // on from there once answered
        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_stat", "{\"path\":\"z\"}"), 0, "s1", 3);
        s = ptagent(p, x, &seen, &net);
        expect(t, "pause.waits", istr(a, s!=0), "1");
        if (s) {
            i64 deadline = s->deadline;
            plugpause(s, os_ticks(os));
            os->now += 200*PLUG_TICKS;
            expect(t, "pause.due", istr(a, plugdue(p)), "-1");
            plugstep(p, x, os_ticks(os), ptdone, &seen);
            expect(t, "pause.alive", istr(a, s->phase!=PH_NONE && !s->late), "1");
            plugunpause(s, os_ticks(os));
            expect(t, "pause.moved", istr(a, s->deadline - deadline), istr(a, 200*PLUG_TICKS));
            Stat st = {};
            st.type = STAT_FILE;
            st.size = 7;
            plugagentstat(s, st);
            ptrunnet(p, x, &seen, &net);
            expect(t, "pause.reply", seen.reply, "stat 1 7");
        }

        // A call forgotten as it waits ends at once, its request gone
        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_read", "{\"path\":\"x.txt\"}"), 0, "s1", 4);
        s = ptagent(p, x, &seen, &net);
        if (s) {
            i64 id = s->wait.job;
            plugforget(p, "s1", 4);
            expect(t, "forget.gone", istr(a, plugagentfind(p, id)!=0), "0");
            ptrunnet(p, x, &seen, &net);
            expect(t, "forget.ended", concat(a, istr(a, s->phase), istr(a, s->wait.kind)),
                   concat(a, istr(a, PH_NONE), "0"));
        }
        plugfree(p);
    }

    // Fetches: the engine opens its handle, redirects on the URL's host
    // followed, one to another host given to the plugin as it came
    {
        Os      *os   = newos(a, 1<<20);
        PlugNet  net  = {};
        Plugin  *p    = pttool(os, a, x, &net, "", "", ta);
        PtSeen   seen = {a};
        vroute(os, "https://agent.example/a", 302, "Location: /b\r\n", "moved");
        vroute(os, "https://agent.example/b", 200, "Content-Type: text/plain\r\n", "page b");
        vroute(os, "https://agent.example/c", 302, "Location: https://other.example/d\r\n",
               "away");
        ptrunnet(p, x, &seen, &net);

        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_get",
                   "{\"url\":\"https://agent.example/a\",\"timeout\":5000}"), 0, "s1", 1);
        PlugSlot *s = ptagent(p, x, &seen, &net);
        expect(t, "fetch.req", s ? ptagentreq(a, s) : Str("(none)"),
               "5|https://agent.example/a|5000|0|");
        if (s) {
            i32 r = plugagentfetch(s, x, plugagentreq(s)->url, "Accept: text/markdown\r\n");
            expect(t, "fetch.opened", istr(a, r), "0");
            ptrunnet(p, x, &seen, &net);
            expect(t, "fetch.same", seen.body.len ? seen.body : seen.reply,
                   "200\n{\"content-type\":\"text/plain\"}\npage b");
            expect(t, "fetch.headers",
                   istr(a, find(os->request, "Accept: text/markdown\r\n")>=0), "1");
        }

        plugsubmit(p, PJ_TOOL, pttoolin(a, "ag_get", "{\"url\":\"https://agent.example/c\"}"),
                   0, "s1", 2);
        s = ptagent(p, x, &seen, &net);
        if (s) {
            plugagentfetch(s, x, plugagentreq(s)->url, {});
            ptrunnet(p, x, &seen, &net);
            expect(t, "fetch.other", seen.body.len ? seen.body : seen.reply,
                   "302\n{\"location\":\"https://other.example/d\"}\naway");
        }
        plugfree(p);
    }

    // A judgment reads, the main instance waiting, but may not write;
    // init may do neither
    {
        Os      *os   = newos(a, 1<<20);
        PlugNet  net  = {};
        Plugin  *p    = ptload(os, x, tp, "{\"mode\":\"peek\"}");
        PtSeen   seen = {a};
        net.mbox = newmailbox(a, 1<<16, 0, 0);
        p->net   = &net;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "write", "{\"path\":\"a.txt\"}", "/w"), 0, "s1", 1);
        PlugSlot *s = ptagent(p, x, &seen, &net);
        expect(t, "judge.main", istr(a, s==&p->slots[0]), "1");
        if (s) {
            expect(t, "judge.read", ptagentreq(a, s), concat(a, "1|a.txt|0|",
                   concat(a, istr(a, plugagentreq(s)->cap), "|")));
            expect(t, "judge.status", ptstatus(a, p, "/waiting"), "\"agent\"");
            plugagentdone(s, 12, "DO NOT EDIT\n");
            ptrun(p, x, &seen);
            expect(t, "judge.verdict", istr(a, seen.verdict), istr(a, PLUG_DENY));
            expect(t, "judge.why", seen.reply, "testplug refuses write: the file says DO NOT EDIT");
        }
        plugfree(p);

        p = ptload(os, x, tp, "{\"mode\":\"peekwrite\"}");
        p->net = &net;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "write", "{\"path\":\"a.txt\"}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "judge.write", ptlogged(a, p, "testplug: agent_fs_write returned -11"), "1");
        expect(t, "judge.passed", istr(a, seen.verdict), istr(a, PLUG_PASS));
        plugfree(p);

        p = ptload(os, x, tp, "{\"mode\":\"agentinit\"}");
        p->net = &net;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{\"path\":\"a.txt\"}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "init.badcall", ptlogged(a, p, "testplug: agent_fs_stat in init returned -11"),
               "1");
        plugfree(p);

        // Only a tool's call may display: not init, nor a judgment
        p = ptload(os, x, tp, "{\"mode\":\"display\"}");
        p->net = &net;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{\"path\":\"a.txt\"}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "display.init", ptlogged(a, p, "testplug: display in init returned -11"), "1");
        expect(t, "display.judge",
               ptlogged(a, p, "testplug: display in a judgment returned -11"), "1");
        plugfree(p);
    }
}

// A skill's call, as the engine makes it: what it gave or why it
// failed, after its return value.
static Str ptskill(Plugin *p, Arena *a, Arena scratch, PtSeen *seen, PlugNet *net, Str args)
{
    Buf     b(&scratch, 256 + args.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "sid", "s1");
    putstrkey(&w, "name", "ts-guide");
    putstrkey(&w, "args", args);
    putstrkey(&w, "cwd", "/w");
    putend(&w);
    *seen = {a};
    Str why = plugsubmit(p, PJ_SKILL, finish(&b), 0, "s1", 1);
    if (why.len) {
        return why;
    }
    ptrunnet(p, scratch, seen, net);
    Str text = seen->why.len ? seen->why : seen->body.len ? istr(a, seen->body.len) : seen->reply;
    return concat(a, concat(a, istr(a, seen->code), "|"), text);
}

// Skills' texts: each a call of its own in a worker, as a tool's is,
// which may read for the agent but neither write nor ask for more.
static void testplugskills(Test *t)
{
    Arena   perm = t->perm;  // none of it kept past these tests
    Arena  *a    = &perm;
    Arena   x    = carve(a, 4<<20);  // scratch, apart from results in a
    Str     mod  = {pt_testskill, countof(pt_testskill)};
    Os     *os   = newos(a, 1<<20);
    PlugNet net  = {};
    Plugin *p    = pttool(os, a, x, &net, "", "", mod);
    PtSeen  seen = {a};
    ptrunnet(p, x, &seen, &net);
    expect(t, "skill.names", ptstatus(a, p, "/skills/names"),
           "[\"ts-guide\",\"ts-more\",\"ts-mine\",\"ts-plain\"]");

    expect(t, "skill.text", ptskill(p, a, x, &seen, &net, ""), "0|The text of ts-guide.");
    expect(t, "skill.worker", istr(a, p->slots[1].ready), "1");
    expect(t, "skill.logged", ptlogged(a, p, "testskill: gives ts-guide"), "1");
    expect(t, "skill.input", ptskill(p, a, x, &seen, &net, "input it"),
           "0|{\"sid\":\"s1\",\"name\":\"ts-guide\",\"args\":\"input it\",\"cwd\":\"/w\"}");
    expect(t, "skill.body", ptskill(p, a, x, &seen, &net, "big 300000"), "0|300000");
    expect(t, "skill.decline", ptskill(p, a, x, &seen, &net, "decline"), "1|not today");
    expect(t, "skill.counts", concat(a, concat(a, istr(a, p->skilled), "|"),
                                     concat(a, istr(a, p->skillfailed),
                                            concat(a, "|", istr(a, p->tooled)))), "4|1|0");
    expect(t, "skill.nowrite", ptskill(p, a, x, &seen, &net, "write x.txt"), "0|write -11");

    // A trap fails it, its worker discarded, the plugin going on
    ptskill(p, a, x, &seen, &net, "trap");
    expect(t, "skill.trap", istr(a, startswith(seen.why, "it trapped")), "1");
    expect(t, "skill.traplog", ptlogged(a, p, "a skill's call failed: it trapped"), "1");
    expect(t, "skill.trapped", concat(a, istr(a, p->state==PLUGIN_ON),
                                      istr(a, p->slots[1].inst!=0)), "10");
    expect(t, "skill.again", ptskill(p, a, x, &seen, &net, "x"), "0|The text of ts-guide.");
    expect(t, "skill.status", concat(a, concat(a, ptstatus(a, p, "/skills/calls"), "|"),
                                     ptstatus(a, p, "/skills/failed")), "7|2");

    // It reads for the agent, through the engine
    ptskill(p, a, x, &seen, &net, "read x.txt");
    PlugSlot *s = ptagent(p, x, &seen, &net);
    expect(t, "skill.reads", s ? ptagentreq(a, s) : Str("(none)"), "1|x.txt|0|256|");
    if (s) {
        plugagentdone(s, 4, "abcd");
        ptrunnet(p, x, &seen, &net);
        expect(t, "skill.read", seen.reply, "read 4: abcd");
    }

    // No longer wanted, or late, it is cancelled
    ptskill(p, a, x, &seen, &net, "wait 60000");
    expect(t, "skill.waits", istr(a, seen.n), "0");
    plugforget(p, "s1", 1);
    ptrunnet(p, x, &seen, &net);
    expect(t, "skill.forgot", istr(a, seen.n), "0");
    expect(t, "skill.forgotlog",
           ptlogged(a, p, "a skill is no longer wanted, so its call is cancelled"), "1");
    ptskill(p, a, x, &seen, &net, "wait 600000");
    os->now += 120*PLUG_TICKS;
    ptrunnet(p, x, &seen, &net);
    expect(t, "skill.late", concat(a, istr(a, seen.late), concat(a, "|", seen.why)),
           "1|it didn't answer in time");
    expect(t, "skill.latelog",
           ptlogged(a, p, "a skill's call took too long, so it is cancelled"), "1");
    plugfree(p);

    // One without the export says so
    net = {};
    p   = pttool(os, a, x, &net, "", "");
    ptrunnet(p, x, &seen, &net);
    expect(t, "skill.none", ptskill(p, a, x, &seen, &net, ""),
           "0|it exports no prospero_skill");
    expect(t, "skill.nostatus", ptstatus(a, p, "/skills"), "null");
    plugfree(p);
}

// The log in memory's lines since seq, not Prospero's own, a line each
// as "LEVEL: TEXT".
static Str ptlines(Arena *a, Plugin *p, i64 since)
{
    Buf b(a, 1024);
    for (i64 s = since+1 > p->seq-PLUG_LINES+1 ? since+1 : p->seq-PLUG_LINES+1;
         s <= p->seq; s++) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        if (l->level != PLOG_HOST) {
            print(&b, b.len ? Str("\n") : Str{});
            print(&b, ploglevels[l->level]);
            print(&b, ": ");
            print(&b, Str{l->text, l->len});
        }
    }
    return finish(&b);
}

// The seq of the log's latest line containing text: 0 for none.
static i64 ptlineseq(Plugin *p, Str text)
{
    for (i64 s = p->seq; s>0 && s>p->seq-PLUG_LINES; s--) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        if (find(Str{l->text, l->len}, text) >= 0) {
            return s;
        }
    }
    return 0;
}

// A tool call, run until it waits or ends: its reply, "failed: WHY", or
// "(waiting)".
static Str ptcall(Plugin *p, Arena *a, Arena scratch, PlugNet *net, Str tool, Str args)
{
    PtSeen seen = {a};
    plugsubmit(p, PJ_TOOL, pttoolin(&scratch, tool, args), 0, "s1", 1);
    ptrunnet(p, scratch, &seen, net);
    return !seen.n      ? Str("(waiting)")
         : seen.why.len ? concat(a, "failed: ", seen.why)
         :                seen.reply;
}

// A tool call waiting, run on once ms have passed: its reply.
static Str ptlater(Plugin *p, Arena *a, Arena scratch, PlugNet *net, i64 ms)
{
    PtSeen seen = {a};
    p->os->now += ms * (PLUG_TICKS/1000);
    ptrunnet(p, scratch, &seen, net);
    return !seen.n      ? Str("(waiting)")
         : seen.why.len ? concat(a, "failed: ", seen.why)
         :                seen.reply;
}

// testserve loaded, its service's lock lock, null for an engine that
// calls none, and its files served.
static Plugin *ptserve(Os *os, Arena *a, Arena scratch, PlugNet *net, Str mode,
                       Str lock = "/p/x.lock", i64 fuel = 10000000)
{
    Str dir = ptpath(&scratch, "/p/x");
    os_write(os, scratch, "/p/x.wasm", ptservemod);
    os_mkdirs(os, scratch, dir);
    Str      hosts[] = {"api.example.com"};
    Plugin  *p  = plugnew(os, "x");
    PlugFs  *fs = alloc<PlugFs>(a);
    PlugConf c  = {};
    c.debug       = ptdebug;
    c.path        = "/p/x.wasm";
    c.config      = concat(&scratch, concat(&scratch, "{\"mode\":\"", mode), "\"}");
    c.datadir     = dir;
    c.logpath     = "/p/x.log";
    c.lockpath    = lock;
    c.lockevery   = 30*PLUG_TICKS;
    c.fuel        = fuel;
    c.timeout     = 10*PLUG_TICKS;
    c.tooltimeout = 120*PLUG_TICKS;
    c.memory      = PLUG_MEMORY;
    c.enabled     = 1;
    c.hosts       = {hosts, 1, 1};
    plugconfigure(p, scratch, &c);
    plugload(p, scratch);
    fs->os    = os;
    fs->perm  = a;
    p->fs     = fs;
    net->mbox = newmailbox(a, 1<<20, 0, 0);
    p->net    = net;
    return p;
}

// What its service is to do from now on.
static void ptdo(Os *os, Arena scratch, Str what)
{
    Str path = ptpath(&scratch, "/p/x/do");
    os_write(os, scratch, path, what);
}

// How its service goes: "CALLS/FAILED +MS", MS until the next call, or
// "running", or "none" where none is called.
static Str ptserves(Arena *a, Plugin *p)
{
    i64 due = plugservedue(p);
    Buf b(a, 64);
    print(&b, p->svcalls);
    putbyte(&b, '/');
    print(&b, p->svfailed);
    putbyte(&b, ' ');
    if (p->slots[PLUG_SERVICE].phase == PH_SERVICE) {
        print(&b, "running");
    } else if (due < 0) {
        print(&b, "none");
    } else {
        putbyte(&b, '+');
        print(&b, (due - p->os->now)/1000);
    }
    return finish(&b);
}

// Its service, called by no one: when, how long it pauses, what ends a
// call, what a call may do and spend, and that the plugin's other calls
// go on meanwhile; and that one engine of those on a folder calls it.
static void testplugservice(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);  // scratch, apart from results in a

    // Called once the plugin is on, then after each pause, in an instance
    // kept for it, a second apart at the least
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "return 5000");
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.first", ptserves(a, p), "1/0 +5000");
        expect(t, "serve.roles", concat(a, istr(a, ptcount(p, "testserve: initialized as main")),
                                        istr(a, ptcount(p, "testserve: initialized as service"))),
               "11");
        expect(t, "serve.said", istr(a, ptcount(p, "its service is called from now on, again "
                                                   "and again")), "1");
        expect(t, "serve.lock", istr(a, os_lockheld(os, x, "/p/x.lock")), "1");
        expect(t, "serve.due", istr(a, plugdue(p) - os->now), istr(a, 5*PLUG_TICKS));
        expect(t, "serve.workers", ptstatus(a, p, "/work"),
               "{\"running\":0,\"queued\":0,\"workers\":0}");
        os->now += 5*PLUG_TICKS - 1;
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.pauses", istr(a, p->svcalls), "1");
        os->now += 1;
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.again", ptserves(a, p), "2/0 +5000");
        expect(t, "serve.kept", istr(a, ptcount(p, "service 2: return 5000")), "1");
        ptdo(os, x, "return 0");
        os->now += 5*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.apart", ptserves(a, p), "3/0 +1000");
        ptdo(os, x, "return 300");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.short", ptserves(a, p), "4/0 +1000");
        expect(t, "serve.quiet", istr(a, ptcount(p, "its service is called from now on, again "
                                                    "and again")), "1");

        // A tool call that ends well ends the pause, and one that fails
        // doesn't
        ptdo(os, x, "return 600000");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        os->now += 10*PLUG_TICKS;
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_fail", "{}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.toolfailed", ptserves(a, p), "5/0 +590000");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_do", "{\"text\":\"return 700000\"}"), 0, "s1", 2);
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.toolsays", seen.reply, "written");
        expect(t, "serve.tool", ptserves(a, p), "6/0 +700000");
        expect(t, "serve.tooldid", istr(a, ptcount(p, "service 6: return 700000")), "1");
        // Too soon after the last call began, it comes a second after it
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_do", "{\"text\":\"return 800000\"}"), 0, "s1", 3);
        ptrunnet(p, x, &seen, &net);
        expect(t, "serve.toolsoon", ptserves(a, p), "6/0 +1000");
        plugfree(p);
        expect(t, "serve.unlocked", istr(a, os_lockheld(os, x, "/p/x.lock")), "0");
    }

    // One that a tool call ends well during is followed by the next, no
    // pause between: it may have looked before the tool wrote
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "sleep 5000 90000");
        ptrunnet(p, x, &seen, &net);
        expect(t, "during.runs", ptserves(a, p), "0/0 running");
        expect(t, "during.status", ptstatus(a, p, "/service"),
               "{\"state\":\"running\",\"waiting\":\"sleep\",\"calls\":0,\"failed\":0,"
               "\"fails\":0,\"why\":\"\",\"notices\":0}");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_do", "{\"text\":\"return 60000\"}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "during.still", ptserves(a, p), "0/0 running");
        os->now += 5*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "during.next", ptserves(a, p), "2/0 +60000");

        // Its other calls go on while it waits: a judgment, a record, and
        // a tool call for each worker
        ptdo(os, x, "sleep 100000");
        os->now += 60*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        i32 n = seen.n;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{}", "/w"), 0, "s1", 2);
        plugrecord(p, EV_NOTE, "{\"ev\":\"note\"}");
        for (i32 i = 0; i < PLUG_WORKERS; i++) {
            plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_wait", "{\"ms\":1000}"), 0, "s1", 10+i);
        }
        ptrunnet(p, x, &seen, &net);
        expect(t, "during.judged", istr(a, seen.n - n), "1");
        expect(t, "during.record", istr(a, ptcount(p, "testserve: took a record")), "1");
        expect(t, "during.tools", ptstatus(a, p, "/work/running"), istr(a, PLUG_WORKERS));
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "during.toolsdone", istr(a, seen.n - n), istr(a, 1+PLUG_WORKERS));
        expect(t, "during.goes", ptserves(a, p), "2/0 running");
        expect(t, "during.calling", concat(a, istr(a, plugcalling(p)),
                                           istr(a, plugcalling(p, PLUG_SERVICE))), "10");
        plugfree(p);
    }

    // Failures: each pause twice the last, up to 5 minutes, a new instance
    // each time, one line in the log until it works again or fails
    // otherwise, and no tool call to end the pause
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        Buf     b(a, 128);
        ptdo(os, x, "fail no luck");
        for (i32 i = 0; i < 12; i++) {
            ptrunnet(p, x, &seen, &net);
            print(&b, i ? Str(" ") : Str{});
            print(&b, (p->svdue - os->now)/PLUG_TICKS);
            os->now = p->svdue;
        }
        expect(t, "fail.pauses", finish(&b), "1 2 4 8 16 32 64 128 256 300 300 300");
        expect(t, "fail.fresh", concat(a, concat(a, istr(a, ptcount(p, "service 1: fail no luck")),
                                                 "|"),
                                       istr(a, ptcount(p, "testserve: let go as service"))),
               "12|12");
        expect(t, "fail.said", concat(a, ptlogged(a, p, "its service failed: no luck; it is called "
                                                  "again in 1 s, then ever less often"),
                                      ptlogged(a, p, "called again in 2 s")), "10");
        expect(t, "fail.ready", istr(a, ptcount(p, "its service is called from now on, again and "
                                                   "again")), "1");
        expect(t, "fail.status", concat(a, concat(a, ptstatus(a, p, "/service/fails"), "|"),
                                        ptstatus(a, p, "/service/why")), "12|\"no luck\"");
        expect(t, "fail.on", ptstatus(a, p, "/state"), "\"on\"");
        ptdo(os, x, "return -8");
        ptrunnet(p, x, &seen, &net);
        expect(t, "fail.other", ptlogged(a, p, "its service failed: it returned PROSPERO_EIO; it is "
                                               "called again in 300 s"), "1");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_do", "{\"text\":\"return 60000\"}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "fail.tool", ptserves(a, p), "13/13 +300000");
        os->now += 300*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "fail.works", ptserves(a, p), "14/13 +60000");
        expect(t, "fail.worksaid", istr(a, ptcount(p, "its service works again, after 13 failed "
                                                      "calls")), "1");
        expect(t, "fail.nowhy", ptstatus(a, p, "/service/why"), "\"\"");
        ptdo(os, x, "return -100");
        os->now += 60*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "fail.anew", ptserves(a, p), "15/14 +1000");
        expect(t, "fail.unknown", ptstatus(a, p, "/service/why"), "\"it returned -100\"");
        plugfree(p);
    }

    // The computer that delivers it back, one that failed is called at
    // once, and the pauses start over; one that asked for its pause isn't
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "fail it is away");
        for (i32 i = 0; i < 6; i++) {
            ptrunnet(p, x, &seen, &net);
            os->now = p->svdue;
        }
        ptrunnet(p, x, &seen, &net);
        expect(t, "back.waits", ptserves(a, p), "7/7 +64000");
        os->now += 2*PLUG_TICKS;
        plugserveagain(p);
        ptrunnet(p, x, &seen, &net);
        expect(t, "back.again", ptserves(a, p), "8/8 +2000");
        ptdo(os, x, "return 60000");
        os->now += 2*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        plugserveagain(p);
        ptrunnet(p, x, &seen, &net);
        expect(t, "back.pauses", ptserves(a, p), "9/8 +60000");
        plugfree(p);
    }

    // At its time limit it is cancelled, which is no failure, and called
    // again, unless it doesn't return, which is one, but not one that
    // makes the pause longer, as it ran for more than a minute
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "sleep 600000");
        ptrunnet(p, x, &seen, &net);
        expect(t, "limit.due", istr(a, plugdue(p) - os->now), istr(a, 120*PLUG_TICKS));
        os->now += 120*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "limit.ended", istr(a, ptcount(p, "service 1: sleep -> -10")), "1");
        expect(t, "limit.next", ptserves(a, p), "1/0 running");
        expect(t, "limit.kept", istr(a, ptcount(p, "service 2: sleep 600000")), "1");
        expect(t, "limit.quiet", ptlogged(a, p, "too long"), "0");
        ptdo(os, x, "hang");
        os->now += 120*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "hang.runs", ptserves(a, p), "2/0 running");
        for (i32 i = 0; i < 2; i++) {
            os->now += 120*PLUG_TICKS;
            ptrunnet(p, x, &seen, &net);
            expect(t, "hang.failed", ptserves(a, p), i ? Str("4/2 +1000") : Str("3/1 +1000"));
            expect(t, "hang.gone", istr(a, p->slots[PLUG_SERVICE].inst!=0), "0");
            os->now += PLUG_TICKS;
            ptrunnet(p, x, &seen, &net);
        }
        expect(t, "hang.why", ptstatus(a, p, "/service/why"),
               "\"at its time limit, it didn't return once cancelled\"");
        plugfree(p);
    }

    // The time limit ends a request it waits on without a word too, and
    // the next call comes at once, though that one asked for a pause
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        vroute(os, "https://api.example.com/v1", 200, "", "a line\n")->open = 1;
        ptdo(os, x, "stream 3600000 https://api.example.com/v1");
        ptrunnet(p, x, &seen, &net);
        expect(t, "stream.waits", ptstatus(a, p, "/service/waiting"), "\"http\"");
        os->now += 120*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "stream.ended", istr(a, ptcount(p, "service 1: stream -> -10")), "1");
        expect(t, "stream.quiet", ptlogged(a, p, "too long"), "0");
        expect(t, "stream.next", ptserves(a, p), "1/0 running");
        plugfree(p);
    }

    // What a call may spend, renewed as it waits, but not for good; and a
    // trap, which leaves the main instance as it was
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "", "/p/x.lock", 2000000);
        PtSeen  seen = {a};
        ptdo(os, x, "burn");
        for (i32 i = 0; i<1000 && !p->svcalls; i++) {
            ptrunnet(p, x, &seen, &net);
            os->now += 1000;
        }
        expect(t, "burn.why", istr(a, startswith(ptstatus(a, p, "/service/why"),
               "\"it ran out of fuel (120 M in all, in ")), "1");
        ptdo(os, x, "trap");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "strap.why", istr(a, startswith(ptstatus(a, p, "/service/why"),
                                                  "\"it trapped")), "1");
        expect(t, "strap.state", concat(a, istr(a, p->state==PLUGIN_ON),
                                        istr(a, p->slots[0].ready)), "11");
        i64 lines = p->seq;
        os->now += 2*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        // Its init's line, and the call's own
        expect(t, "strap.quiet", istr(a, p->seq - lines), "2");
        plugfree(p);
    }

    // Requests: 100 a call at most, 8 open at once aside, and none goes on
    // after it
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        vroute(os, "https://api.example.com/v1", 200, "", "ok");
        ptdo(os, x, "fetch 100 https://api.example.com/v1");
        for (i32 i = 0; i < 2; i++) {
            ptrunnet(p, x, &seen, &net, 10000);
            os->now += PLUG_TICKS;
        }
        expect(t, "reqs.most", concat(a, istr(a, ptcount(p, "service 1: fetch -> 0")),
                                      istr(a, ptcount(p, "service 2: fetch -> 0"))), "11");
        ptdo(os, x, "fetch 101 https://api.example.com/v1");
        ptrunnet(p, x, &seen, &net, 10000);
        expect(t, "reqs.past", istr(a, ptcount(p, "service 3: fetch -> -7")), "1");
        expect(t, "reqs.said", istr(a, ptcount(p, "http_open refused a request: a call of its "
                                                  "service may send 100")), "1");
        expect(t, "reqs.failed", ptserves(a, p), "3/1 +1000");
        ptdo(os, x, "open 60000 https://api.example.com/v1");
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "reqs.left", concat(a, concat(a, istr(a, ptcount(p, "service 1: open -> 1")),
                                                istr(a, p->slots[PLUG_SERVICE].http[0].id!=0)),
                                      concat(a, " ", ptserves(a, p))), "10 4/1 +60000");

        // It may leave a notice, and do nothing else for the agent
        ptdo(os, x, "none");
        os->now += 60*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "may.not", concat(a, concat(a, istr(a, ptcount(p, "service 2: job_read -> -11")),
                                              istr(a, ptcount(p, "service 2: compact -> -11"))),
                                    istr(a, ptcount(p, "service 2: agent -> -11"))), "111");
        ptdo(os, x, "tell 1 s9 it came");
        os->now += 60*PLUG_TICKS;
        PlugSlot *s = ptagent(p, x, &seen, &net);
        expect(t, "tell.asked", istr(a, s==&p->slots[PLUG_SERVICE]), "1");
        if (s) {
            PlugAgent *q = plugagentreq(s);
            expect(t, "tell.what", concat(a, concat(a, q->sid, "|"), q->data), "s9|it came");
            expect(t, "tell.op", concat(a, istr(a, q->op==PA_NOTIFY), istr(a, q->mode)), "11");
            plugagentdone(s, 0, {});
        }
        ptrunnet(p, x, &seen, &net);
        expect(t, "tell.told", istr(a, ptcount(p, "service 3: tell -> 0")), "1");
        expect(t, "tell.count", ptstatus(a, p, "/service/notices"), "1");

        // From outside, as its flag says; a refusal isn't counted, and
        // another call's flag is none of its
        ptdo(os, x, "tell 5 s9 a letter");
        os->now += 3600*PLUG_TICKS;
        s = ptagent(p, x, &seen, &net);
        expect(t, "tell.outside", s ? istr(a, plugagentreq(s)->mode) : Str("none"), "5");
        if (s) {
            plugagentdone(s, PLUG_EDENIED, {});
        }
        ptrunnet(p, x, &seen, &net);
        ptdo(os, x, "tell 2 s9 a summary");
        os->now += 3600*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "tell.refused", concat(a, istr(a, ptcount(p, "service 4: tell -> -4")),
                                         istr(a, ptcount(p, "service 5: tell -> -6"))), "11");
        expect(t, "tell.count again", ptstatus(a, p, "/service/notices"), "1");
        plugfree(p);
    }

    // A reload waits for no call of it: the old one is stopped first, its
    // instance let go, then the new one is called, by the same engine,
    // which doesn't take itself for another; so is one of a module whose
    // last build had none
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "sleep 100000");
        ptrunnet(p, x, &seen, &net);
        os_write(os, x, "/p/y.wasm", pttoolmod);  // which has none
        for (i32 pass = 0; pass < 3; pass++) {
            b32      has = pass != 1;
            PlugConf c   = p->conf;
            Plugin  *q   = p;
            c.config = "{}";
            c.path   = has ? Str("/p/x.wasm") : Str("/p/y.wasm");
            plugtry(p, x, &c);
            for (i32 i = 0; i<1000 && q==p; i++) {
                if (plugsuccdue(p) >= 0) {
                    q = plugsucceed(p, x, os_ticks(os), ptdone, &seen);
                }
            }
            expect(t, "reload.taken", istr(a, q!=p), "1");
            p      = q;
            p->net = &net;
            expect(t, "reload.stopped", concat(a, istr(a, ptcount(p, "unloading: its service is "
                                                                     "stopped")),
                                               istr(a, ptcount(p, "testserve: let go as service"))),
                   pass ? Str("22") : Str("11"));
            expect(t, "reload.lock", istr(a, os_lockheld(os, x, "/p/x.lock")),
                   pass ? Str("0") : Str("1"));
            expect(t, "reload.none", ptserves(a, p), has ? Str("0/0 +0") : Str("0/0 none"));
            expect(t, "reload.by", plugservedby(p, x), has ? Str("here") : Str{});
            ptrunnet(p, x, &seen, &net);
            expect(t, "reload.runs", ptserves(a, p), has ? Str("0/0 running") : Str("0/0 none"));
            expect(t, "reload.anew", istr(a, ptcount(p, "service 1: sleep 100000")),
                   pass<2 ? Str("2") : Str("3"));
            expect(t, "reload.status", istr(a, ptstatus(a, p, "/service")=="null"),
                   has ? Str("0") : Str("1"));
            expect(t, "reload.another", ptlogged(a, p, "another Prospero"), "0");
        }
        plugfree(p);
    }

    // Unloading stops it at once
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        ptdo(os, x, "sleep 100000");
        ptrunnet(p, x, &seen, &net);
        plugunload(p, x, ptdone, &seen);
        expect(t, "off.ended", istr(a, ptcount(p, "service 1: sleep -> -10")), "1");
        expect(t, "off.fini", istr(a, ptcount(p, "testserve: let go as service")), "1");
        expect(t, "off.lock", istr(a, os_lockheld(os, x, "/p/x.lock")), "0");
        expect(t, "off.due", istr(a, plugdue(p)), "-1");
        expect(t, "off.status", ptstatus(a, p, "/service"), "null");
        plugfree(p);

        // As does its plugin's failing
        p = ptserve(os, a, x, &net, "");
        ptrunnet(p, x, &seen, &net);
        plugfail(p, "it broke");
        expect(t, "broke.due", istr(a, plugdue(p)), "0");
        ptrunnet(p, x, &seen, &net);
        expect(t, "broke.gone", concat(a, istr(a, p->slots[PLUG_SERVICE].inst!=0),
                                       istr(a, os_lockheld(os, x, "/p/x.lock"))), "00");
        expect(t, "broke.due.after", istr(a, plugdue(p)), "-1");
        expect(t, "broke.status", ptstatus(a, p, "/service/state"), "\"off\"");
        plugfree(p);
    }

    // One engine of those on its folder calls it, and another once that
    // one lets it go; an engine for one run never
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        iz      lock = os_lockfile(os, x, "/p/x.lock");
        Plugin *p    = ptserve(os, a, x, &net, "");
        PtSeen  seen = {a};
        for (i32 i = 0; i < 2; i++) {
            ptrunnet(p, x, &seen, &net);
            expect(t, "else.waits", ptserves(a, p), "0/0 +30000");
            expect(t, "else.due", istr(a, plugdue(p) - os->now), istr(a, 30*PLUG_TICKS));
            os->now += 30*PLUG_TICKS;
        }
        expect(t, "else.said", istr(a, ptcount(p, "another Prospero calls its service, so this "
                                                  "one doesn't, unless that one stops")), "1");
        expect(t, "else.status", ptstatus(a, p, "/service"),
               "{\"state\":\"elsewhere\",\"calls\":0,\"failed\":0,\"fails\":0,\"why\":\"\","
               "\"notices\":0}");
        expect(t, "else.by", plugservedby(p, x), "elsewhere");
        ptrunnet(p, x, &seen, &net);
        os_unlockfile(os, lock);
        ptrunnet(p, x, &seen, &net);
        expect(t, "else.later", ptserves(a, p), "0/0 +30000");
        expect(t, "else.soon", plugservedby(p, x), "here");
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tv_do", "{\"text\":\"return 60000\"}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "else.takes", ptserves(a, p), "1/0 +60000");
        expect(t, "else.here", plugservedby(p, x), "here");
        plugfree(p);

        p = ptserve(os, a, x, &net, "", {});
        ptrunnet(p, x, &seen, &net);
        expect(t, "never.none", ptserves(a, p), "0/0 none");
        expect(t, "never.due", istr(a, plugdue(p)), "-1");
        expect(t, "never.status", ptstatus(a, p, "/service/state"), "\"off\"");
        expect(t, "never.by", plugservedby(p, x), "off");
        expect(t, "never.main", istr(a, p->slots[0].ready), "1");
        plugfree(p);
    }

    // It waits for the plugin's main instance to be up
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "mainslow");
        PtSeen  seen = {a};
        ptrunnet(p, x, &seen, &net);
        expect(t, "early.none", concat(a, ptserves(a, p),
                                       istr(a, p->slots[PLUG_SERVICE].inst!=0)), "0/0 none0");
        os->now += 5*PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, "early.then", ptserves(a, p), "1/0 +3600000");
        plugfree(p);
    }

    // Its instance failing to start is a call that failed, and makes the
    // pause longer each time, however long it took
    static struct { Str mode, why; } starts[] = {
        {"servicefail", "its prospero_init declined as the service: testserve declines as "
                        "the service, as asked"},
        {"servicetrap", "its prospero_init failed: it trapped: "},
    };
    for (iz i = 0; i < countof(starts); i++) {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, starts[i].mode);
        PtSeen  seen = {a};
        ptrunnet(p, x, &seen, &net);
        expect(t, concat(a, starts[i].mode, ".first"), ptserves(a, p), "1/1 +1000");
        Str why = {p->svwhy, p->svwhylen};
        expect(t, concat(a, starts[i].mode, ".why"), takehead(why, starts[i].why.len),
               starts[i].why);
        i64 lines = p->seq;
        os->now += PLUG_TICKS;
        ptrunnet(p, x, &seen, &net);
        expect(t, concat(a, starts[i].mode, ".next"), ptserves(a, p), "2/2 +2000");
        expect(t, concat(a, starts[i].mode, ".quiet"), istr(a, p->seq - lines), "1");
        expect(t, concat(a, starts[i].mode, ".on"), concat(a, istr(a, p->state==PLUGIN_ON),
                                                           istr(a, p->slots[0].ready)), "11");
        plugfree(p);
    }
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = ptserve(os, a, x, &net, "servicehang");
        PtSeen  seen = {a};
        Buf     b(a, 64);
        for (i32 i = 0; i < 4; i++) {
            ptrunnet(p, x, &seen, &net);
            os->now += p->conf.timeout*PLUG_INITTIMES;
            ptrunnet(p, x, &seen, &net);
            print(&b, i ? Str(" ") : Str{});
            print(&b, (p->svdue - os->now)/PLUG_TICKS);
            os->now = p->svdue;
        }
        expect(t, "servicehang.pauses", finish(&b), "1 2 4 8");
        plugfree(p);
    }
}

// A plugin with connections (testnet), whose servers are the tests: they
// post the records of the latest connection opened.
struct PtNet {
    Arena  *a;
    Arena   x;  // scratch, apart from results in a
    Os     *os;
    Plugin *p;
    PlugNet net;
    PtSeen  seen;
    i64     serial;
};

#define PTSECRET "hunter2-hunter2"

// Loaded with setting key as text, if any; its service is called only
// where that is the setting.
static PtNet *ptnet(Arena *a, Str key = {}, Str text = {})
{
    PtNet *r = alloc<PtNet>(a);
    r->a    = a;
    r->x    = carve(a, 2<<20);
    r->os   = newos(a, 2<<20);
    r->seen = {a};
    os_write(r->os, r->x, "/p/x.wasm", ptnetmod);
    Arena    x        = r->x;
    Str      names[]  = {"password", "unset"};
    Str      values[] = {PTSECRET, ""};
    PlugConf c        = {};
    Buf      b(&x, 256);
    JsonOut  w = {&b};
    putobject(&w);
    if (key.len) {
        putstrkey(&w, key, text);
    }
    putend(&w);
    c.debug        = ptdebug;
    c.path         = "/p/x.wasm";
    c.config       = finish(&b);
    c.datadir      = ptpath(&x, "/p/x");
    c.logpath      = "/p/x.log";
    c.lockpath     = key=="service" ? Str("/p/x.lock") : Str{};
    c.lockevery    = 30*PLUG_TICKS;
    c.fuel         = 10000000;
    c.timeout      = 10*PLUG_TICKS;
    c.tooltimeout  = 120*PLUG_TICKS;
    c.memory       = PLUG_MEMORY;
    c.enabled      = 1;
    c.secretnames  = {names, 2, 2};
    c.secretvalues = {values, 2, 2};
    r->p = plugnew(r->os, "x");
    plugconfigure(r->p, x, &c);
    plugload(r->p, x);
    r->net.mbox = newmailbox(a, 1<<20, 0, 0);
    r->p->net   = &r->net;
    return r;
}

// Run until the plugin waits, as it says, "(waits for KIND)", or has a
// result: its reply.
static Str ptnetrun(PtNet *r)
{
    i32 n = r->seen.n;
    ptrunnet(r->p, r->x, &r->seen, &r->net);
    if (r->seen.n > n) {
        return r->seen.why.len ? concat(r->a, "failed: ", r->seen.why) : r->seen.reply;
    }
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        Str what = plugwaits(&r->p->slots[i]);
        if (what.len) {
            return concat(r->a, concat(r->a, "(waits for ", what), ")");
        }
    }
    return "(nothing)";
}

// A call of its tool, for text.
static Str ptnetdo(PtNet *r, Str text)
{
    Arena   x = r->x;
    Buf     b(&x, 256 + 2*text.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "text", text);
    putend(&w);
    Str args = finish(&b);
    plugsubmit(r->p, PJ_TOOL, pttoolin(&x, "tn_do", args), 0, "s1", ++r->serial);
    return ptnetrun(r);
}

// A record of the latest connection, and what the plugin then does.
static Str ptnetpost(PtNet *r, u32 type, Str data = {})
{
    plugnetrecord(r->p, r->x, type, r->os->net->id, data);
    return ptnetrun(r);
}

static Str ptnetend(PtNet *r, i32 err, Str why = {})
{
    return ptnetpost(r, NET_END, concat(r->a, Str{(u8 *)&err, 4}, why));
}

static Str ptnetlater(PtNet *r, i64 ms)
{
    r->os->now += ms*(PLUG_TICKS/1000);
    return ptnetrun(r);
}

// A tool's worker with connection 1 open, as flags say.
static PtNet *ptnetopen(Arena *a, i32 flags)
{
    PtNet *r = ptnet(a);
    ptnetdo(r, concat(a, "open mail.test.example 143 ", istr(a, flags)));
    ptnetpost(r, NET_UP);
    return r;
}

static Str ptnetlogged(PtNet *r, Str text)
{
    return ptlogged(r->a, r->p, text);
}

// How many of its connections are open.
static Str ptnetconns(PtNet *r)
{
    i32 n = 0;
    for (i32 i = 0; i<PLUG_SLOTS; i++) {
        for (i32 k = 0; k < PLUG_CONNS; k++) {
            n += r->p->slots[i].conns[k].id != 0;
        }
    }
    return istr(r->a, n);
}

// Its secrets and TLS: what goes out where, by the flags a connection was
// opened with, and what TLS begun later makes of it.
static void testplugnettls(Test *t)
{
    Arena perm = t->perm;

    // The table of the design: a secret, what is in base64, and
    // prospero_net_tls, on each of the ways to open one
    static struct { i32 flags; Str name; Str fill; Str b64; Str tls; } cases[] = {
        {PLUG_TLS,   "tls",   "write 0", "write 0", "tls -6"},
        {0,          "none",  "write -4", "write -4", "tls 0"},
        {PLUG_PLAIN, "plain", "write 0", "write 0", "tls -6"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, cases[i].flags);
        Net   *n = r->os->net;
        Str    d = cases[i].name;
        b32  out = cases[i].fill == "write 0";
        Str  got = ptnetdo(r, "write 1 1 PASS {{password}}\\r\\n");
        expect(t, concat(a, d, ".fill"), out ? ptnetpost(r, NET_SENT) : got, cases[i].fill);
        expect(t, concat(a, d, ".fill.sent"), n->sent,
               out ? Str("PASS " PTSECRET "\r\n") : Str{});
        got = ptnetdo(r, "write 1 2 token");
        expect(t, concat(a, d, ".b64"), out ? ptnetpost(r, NET_SENT) : got, cases[i].b64);
        expect(t, concat(a, d, ".b64.sent"), n->sent, out ? Str("dG9rZW4=") : Str{});
        got = ptnetdo(r, "write 1 3 \\0me\\0{{password}}");
        expect(t, concat(a, d, ".both"), out ? ptnetpost(r, NET_SENT) : got, cases[i].fill);
        expect(t, concat(a, d, ".both.sent"), n->sent,
               out ? base64(a, Str("\0me\0" PTSECRET)) : Str{});
        expect(t, concat(a, d, ".sends"), istr(a, n->sends), out ? Str("3") : Str("0"));
        expect(t, concat(a, d, ".said"), ptnetlogged(r, "net_write: mail.test.example:143 has "
               "no TLS, so a secret is held back from it"), out ? Str("0") : Str("1"));
        expect(t, concat(a, d, ".said64"), ptnetlogged(r, "net_write: mail.test.example:143 has "
               "no TLS, so what PROSPERO_BASE64 encodes is held back from it"),
               out ? Str("0") : Str("1"));
        // What names a secret, but not to have it put in, goes as it is
        ptnetdo(r, "write 1 0 {{password}}");
        expect(t, concat(a, d, ".asis"), ptnetpost(r, NET_SENT), "write 0");
        expect(t, concat(a, d, ".asis.sent"), n->sent, "{{password}}");

        got = ptnetdo(r, "tls 1");
        expect(t, concat(a, d, ".tls"), out ? got : ptnetpost(r, NET_UP), cases[i].tls);
        expect(t, concat(a, d, ".begun"), istr(a, n->begun), out ? Str("0") : Str("1"));
        expect(t, concat(a, d, ".closed"), concat(a, istr(a, n->closes), ptnetconns(r)),
               out ? Str("10") : Str("01"));
        if (!out) {
            ptnetdo(r, "write 1 3 \\0me\\0{{password}}");
            expect(t, "none.later", ptnetpost(r, NET_SENT), "write 0");
            expect(t, "none.later.sent", n->sent, base64(a, Str("\0me\0" PTSECRET)));
            expect(t, "none.twice", ptnetdo(r, "tls 1;read 1 9 0"), "tls -6\nread -2");
            expect(t, "none.twice.said", ptnetlogged(r, "has TLS already"), "1");
        }
        expect(t, concat(a, d, ".leak"), ptnetlogged(r, PTSECRET), "0");
        plugfree(r->p);
    }
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a);
        expect(t, "both.open", ptnetdo(r, "open mail.test.example 143 3"), "open -6");
        expect(t, "both.none", istr(a, r->os->nets), "0");
        plugfree(r->p);
    }

    // TLS begun late: refused with bytes unread, closing it, which are
    // one more than the go-ahead's line
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, 0);
        ptnetdo(r, "line 1 100 -1;tls 1;close 1");
        expect(t, "slip.with", ptnetpost(r, NET_DATA, "a1 OK\r\nx"),
               "line 7: a1 OK\\r\\n\ntls -8\nclose 0");
        expect(t, "slip.with.ends", concat(a, istr(a, r->os->net->begun),
                                           istr(a, r->os->net->closes)), "01");
        expect(t, "slip.with.said", ptnetlogged(r, "net_tls: mail.test.example:143 sent more "
               "before TLS than the plugin read, which could be anyone's, so it is closed"), "1");

        // Bytes that come between the call and its TLS
        ptnetdo(r, "open mail.test.example 143 0;line 1 100 -1;tls 1");
        ptnetpost(r, NET_UP);
        ptnetpost(r, NET_DATA, "a1 OK\r\n");
        expect(t, "slip.after.begun", istr(a, r->os->net->begun), "1");
        expect(t, "slip.after", ptnetpost(r, NET_DATA, "x"),
               "open 1\nline 7: a1 OK\\r\\n\ntls -8");
        expect(t, "slip.after.ends", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "10");
        expect(t, "slip.after.said", ptnetlogged(r, "net_tls: mail.test.example:143 sent more "
               "before its TLS began"), "1");
        ptnetpost(r, NET_UP);  // the thread's, posted meanwhile
        expect(t, "slip.after.gone", ptnetdo(r, "write 1 1 {{password}}"), "write -2");

        // The same where nobody waits for it any more, cut off: a login of
        // the next call must not go out
        ptnetdo(r, "open mail.test.example 143 0;tls 1");
        ptnetpost(r, NET_UP);
        plugforget(r->p, "s1", r->serial);
        ptnetpost(r, NET_UP);
        expect(t, "tls.cut", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "10");

        // It fails: closed, and the log says why, with no secret in it
        ptnetdo(r, "open mail.test.example 143 0;tls 1;read 1 1 0");
        ptnetpost(r, NET_UP);
        expect(t, "tls.fails", ptnetend(r, HTTP_ETRUST, "the certificate is for " PTSECRET),
               "open 1\ntls -8\nread -2");
        expect(t, "tls.fails.said", ptnetlogged(r, "net_tls: mail.test.example:143 failed: the "
               "certificate is for [secret]"), "1");
        expect(t, "tls.fails.ends", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "10");
        ptnetdo(r, "open mail.test.example 143 0;tls 1");
        ptnetpost(r, NET_UP);
        expect(t, "tls.ended", ptnetend(r, HTTP_OK), "open 1\ntls -8");
        expect(t, "tls.ended.said", ptnetlogged(r, "failed: the server ended it"), "1");

        // One whose write was cut off can't begin it, as that may go on
        ptnetdo(r, "open mail.test.example 143 0;write 1 0 STARTTLS");
        ptnetpost(r, NET_UP);
        plugforget(r->p, "s1", r->serial);
        ptnetrun(r);
        expect(t, "tls.cutoff", ptnetdo(r, "tls 1"), "tls -8");
        expect(t, "tls.cutoff.begun", istr(a, r->os->net->begun), "0");
        plugfree(r->p);
    }

    // What a write may name: only the plugin's secrets, and those set
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, PLUG_TLS);
        expect(t, "fill.unset", ptnetdo(r, "write 1 1 {{password}}{{unset}}"), "write -4");
        expect(t, "fill.unset.said", ptnetlogged(r, "isn't sent {{unset}}, a secret that isn't "
                                                    "set"), "1");
        expect(t, "fill.unknown", ptnetdo(r, "write 1 1 {{other}}"), "write -6");
        expect(t, "fill.unknown.said", ptnetlogged(r, "isn't sent {{other}}, which isn't one of "
                                                      "the plugin's secrets"), "1");
        expect(t, "fill.open", ptnetdo(r, "write 1 1 {{password"), "write -6");
        expect(t, "fill.flags", ptnetdo(r, "write 1 4 x"), "write -6");
        expect(t, "fill.none", istr(a, r->os->net->sends), "0");
        ptnetdo(r, "write 1 1 {{password}}, {{password}}");
        expect(t, "fill.twice", r->os->net->sent, PTSECRET ", " PTSECRET);
        ptnetpost(r, NET_SENT);
        // A large one, whose work is given back as it waits
        ptnetdo(r, "big 1 900001 3");
        expect(t, "fill.large", istr(a, r->os->net->sent.len), "1200004");
        ptnetpost(r, NET_SENT);
        // One that a server repeats comes to the plugin, but not to the log
        ptnetdo(r, "line 1 100 -1");
        expect(t, "fill.echo", ptnetpost(r, NET_DATA, PTSECRET " BAD\n"),
               "line 20: " PTSECRET " BAD\\n");
        ptnetend(r, HTTP_EIO, "broken by " PTSECRET);
        expect(t, "fill.redacted", ptnetlogged(r, "mail.test.example:143 broke: broken by "
                                                  "[secret]"), "1");
        expect(t, "fill.leak", ptnetlogged(r, PTSECRET), "0");
        plugfree(r->p);
    }
}

// Its connections: what is asked of the platform, their reads, lines and
// writes, what comes between calls and past what is held, calls cut off,
// how they end, and who has none.
static void testplugnet(Test *t)
{
    testplugnettls(t);
    Arena perm = t->perm;  // none of it kept past these tests

    // Opening: what the platform is asked, and its failures
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a);
        r->net.serial = 6;
        expect(t, "net.uses", ptstatus(a, r->p, "/uses"), "[\"sleep\",\"net\"]");
        expect(t, "net.waits", ptnetdo(r, "open mail.test.example 993 1"),
               "(waits for connection)");
        Net *n = r->os->net;
        Buf  s(a, 256);
        print(&s, n->host);
        i64 nums[] = {n->port, n->tls, n->connectms, n->room, (i64)(n->id>>62), (i64)(n->id<<2>>2),
                      n->mbox==r->net.mbox};
        for (iz i = 0; i < countof(nums); i++) {
            print(&s, " ");
            print(&s, nums[i]);
        }
        expect(t, "net.asked", finish(&s), "mail.test.example 993 1 15000 65536 1 7 1");
        expect(t, "net.said", ptnetlogged(r, "net_open: connecting to mail.test.example:993, "
                                             "with TLS"), "1");
        expect(t, "net.opened", ptnetpost(r, NET_UP), "open 1");
        expect(t, "net.stays", concat(a, istr(a, n->closes), ptnetconns(r)), "01");
        ptnetdo(r, "open ::1 143 2");
        expect(t, "net.second", ptnetpost(r, NET_UP), "open 2");
        expect(t, "net.v6", ptnetlogged(r, "net_open: connecting to [::1]:143, never with TLS: "
                                           "secrets go there in the clear"), "1");
        expect(t, "net.serial", istr(a, r->net.serial), "8");
        expect(t, "net.stray", istr(a, plugnetrecord(r->p, r->x, NET_DATA, (u64)1<<62 | 99, "x")),
               "1");
        expect(t, "net.other", istr(a, plugnetrecord(r->p, r->x, NET_DATA, 99, "x")), "0");

        // Its handles are free again once closed, by either side's doing
        expect(t, "net.close", ptnetdo(r, "close 1;close 1;close 0;close 9;close -1;read 1 9 0"),
               "close 0\nclose 0\nclose 0\nclose 0\nclose 0\nread -2");
        expect(t, "net.close.once", istr(a, n->closes), "1");
        ptnetdo(r, "open mail.test.example 143 0");
        expect(t, "net.fails", ptnetend(r, HTTP_ECONNECT, "connection refused\nby " PTSECRET),
               "open -8");
        expect(t, "net.fails.said", ptnetlogged(r, "net_open: mail.test.example:143 failed: "
                                                   "connection refused by [secret]"), "1");
        expect(t, "net.fails.none", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "11");
        r->os->failnet = 1;
        expect(t, "net.cannot", ptnetdo(r, "open mail.test.example 143 0"), "open -8");
        expect(t, "net.cannot.said", ptnetlogged(r, "net_open: mail.test.example:143 failed: not "
                                                    "supported in tests"), "1");
        expect(t, "net.cannot.none", ptnetconns(r), "1");
        plugfree(r->p);
    }

    // What isn't opened, and that nothing is
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a);
        Str    x255 = {};
        for (i32 i = 0; i < 255; i++) {
            x255 = concat(a, x255, "x");
        }
        struct { Str args; Str want; } bad[] = {
            {" 143 0", "open -6"},
            {"a/b 143 0", "open -6"},
            {"mail:143 143 0", "open -6"},
            {"[::1] 143 0", "open -6"},
            {"cafe:143 143 0", "open -6"},
            {"a@b 143 0", "open -6"},
            {"{{password}} 143 0", "open -6"},
            {"a..b 143 0", "open -6"},
            {concat(a, x255, "x 143 0"), "open -6"},
            {"m\xc3\xa4il.test 143 0", "open -6"},
            {"mail.test 0 0", "open -6"},
            {"mail.test 65536 0", "open -6"},
            {"mail.test -1 0", "open -6"},
            {"mail.test 143 4", "open -6"},
        };
        for (iz i = 0; i < countof(bad); i++) {
            Str cmd = concat(a, "open ", bad[i].args);
            expect(t, concat(a, "refuse: ", bad[i].args), ptnetdo(r, cmd), bad[i].want);
        }
        expect(t, "refuse.none", istr(a, r->os->nets), "0");
        Str good[] = {concat(a, x255, " 143 0"), "127.0.0.1 1 0", "fe80::1 65535 0",
                      "::ffff:127.0.0.1 143 0", "mail.test. 143 0"};
        for (iz i = 0; i < countof(good); i++) {
            ptnetdo(r, concat(a, "open ", good[i]));
            expect(t, concat(a, "takes: ", good[i]), ptnetpost(r, NET_UP),
                   concat(a, "open ", istr(a, i+1)));
        }

        // 8 at most
        for (i32 i = 5; i < PLUG_CONNS; i++) {
            ptnetdo(r, "open mail.test 143 0");
            ptnetpost(r, NET_UP);
        }
        expect(t, "refuse.eight", ptnetdo(r, "open mail.test 143 0"), "open -7");
        expect(t, "refuse.eight.said", ptnetlogged(r, "an instance may have 8 open"), "1");
        ptnetdo(r, "close 3;open mail.test 143 0");
        expect(t, "refuse.eight.free", ptnetpost(r, NET_UP), "close 0\nopen 3");

        // Without a network
        PlugNet none = {};
        ptnetdo(r, "close 1");
        r->p->net = &none;
        plugsubmit(r->p, PJ_TOOL, pttoolin(a, "tn_do", "{\"text\":\"open mail.test 143 0\"}"),
                   0, "s1", ++r->serial);
        expect(t, "refuse.nonet", ptnetrun(r), "open -8");
        plugfree(r->p);
    }

    // A delivered plugin has none
    {
        Arena   b    = perm;
        Arena  *a    = &b;
        PtNet  *r    = ptnet(a);
        plugfree(r->p);
        r->p = ptgift(r->os, r->x, ptnetmod, "{}", 0);
        r->p->net = &r->net;
        os_write(r->os, r->x, "/p/d/x.wasm", ptnetmod);
        plugfetched(r->p, r->x, ptdone, &r->seen);
        expect(t, "gift", ptnetdo(r, "open mail.test 143 0"), "open -4");
        expect(t, "gift.said", ptnetlogged(r, "net_open refused a connection: a delivered "
                                              "plugin has none"), "1");
        expect(t, "gift.none", istr(a, r->os->nets), "0");
        plugfree(r->p);
    }

    // Reads: what is there at once, a wait for some, and its own limit,
    // after which nothing is lost
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, 0);
        expect(t, "read.none", ptnetdo(r, "read 1 100 0;line 1 100 0"), "read -9\nline -9");
        ptnetdo(r, "read 1 100 -1");
        expect(t, "read.some", ptnetpost(r, NET_DATA, "hello"), "read 5: hello");
        ptnetdo(r, "read 1 100 500");
        expect(t, "read.due", istr(a, plugdue(r->p) - r->os->now), "500000");
        expect(t, "read.early", ptnetlater(r, 499), "(waits for connection)");
        expect(t, "read.late", ptnetlater(r, 1), "read -9");
        ptnetdo(r, "line 1 100 500");
        expect(t, "line.part", ptnetpost(r, NET_DATA, "a lin"), "(waits for connection)");
        expect(t, "line.late", ptnetlater(r, 500), "line -9");
        ptnetdo(r, "line 1 100 500");  // whose limit isn't moved by a part of one
        ptnetlater(r, 300);
        expect(t, "line.more", ptnetpost(r, NET_DATA, "e"), "(waits for connection)");
        expect(t, "line.more.late", ptnetlater(r, 200), "line -9");
        ptnetdo(r, "line 1 100 -1;line 1 100 0;read 1 3 0;read 1 100 0");
        expect(t, "line.whole", ptnetpost(r, NET_DATA, "\r\nand more"),
               "line 8: a line\\r\\n\nline -9\nread 3: and\nread 5:  more");
        expect(t, "line.none", ptnetdo(r, "line 1 100 0"), "line -9");
        // One longer than cap comes in pieces, also as it comes
        ptnetdo(r, "line 1 4 -1;line 1 4 -1;line 1 4 -1");
        ptnetpost(r, NET_DATA, "abc");
        ptnetpost(r, NET_DATA, "def");
        expect(t, "line.pieces", ptnetpost(r, NET_DATA, "\nx\ny"),
               "line 4: abcd\nline 3: ef\\n\nline 2: x\\n");
        expect(t, "line.exact", ptnetdo(r, "read 1 1 0;read 1 0 0;line 1 0 -1;read 2 1 0"),
               "read 1: y\nread -6\nline -6\nread -2");
        ptnetdo(r, "line 1 4 -1;read 1 1 0");
        expect(t, "line.fits", ptnetpost(r, NET_DATA, "abc\n"), "line 4: abc\\n\nread -9");

        // Its end: what is held first, a line's without its newline, then 0
        // each time, or the error if it broke
        ptnetpost(r, NET_DATA, "one\ntwo");
        ptnetend(r, HTTP_OK);
        expect(t, "end.closes", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "11");
        ptnetpost(r, NET_DATA, "late");  // what comes after the end is none of it
        expect(t, "end.read", ptnetdo(r, "line 1 100 -1;line 1 100 -1;line 1 100 -1;"
                                         "read 1 100 -1;write 1 0 x"),
               "line 4: one\\n\nline 3: two\nline 0\nread 0\nwrite -8");
        expect(t, "end.quiet", ptnetlogged(r, "broke"), "0");
        expect(t, "end.write.said", ptnetlogged(r, "net_write: mail.test.example:143 had ended"),
               "1");
        expect(t, "end.tls", ptnetdo(r, "tls 1"), "tls -8");
        expect(t, "end.tls.said", ptnetlogged(r, "net_tls: mail.test.example:143 had ended"),
               "1");
        ptnetdo(r, "close 1;open mail.test 143 1;read 1 100 -1;read 1 100 -1;read 1 9 0");
        ptnetpost(r, NET_UP);
        ptnetpost(r, NET_DATA, "cut sho");
        expect(t, "end.broke", ptnetend(r, HTTP_EIO, "reset"),
               "close 0\nopen 1\nread 7: cut sho\nread -8\nread -8");
        expect(t, "end.broke.said", ptnetlogged(r, "mail.test:143 broke: reset"), "1");
        // One that ends as a line waits gives what came of it
        ptnetdo(r, "close 1;open mail.test 143 1;line 1 100 -1;line 1 100 -1");
        ptnetpost(r, NET_UP);
        ptnetpost(r, NET_DATA, "half");
        expect(t, "end.line", ptnetend(r, HTTP_OK), "close 0\nopen 1\nline 4: half\nline 0");
        plugfree(r->p);
    }

    // Writes wait until they're out, whatever comes meanwhile
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, 0);
        ptnetdo(r, "write 1 0 a\\0b\\r\\n;read 1 100 0");
        expect(t, "write.sent", r->os->net->sent, Str("a\0b\r\n"));
        expect(t, "write.waits", ptnetpost(r, NET_DATA, "x"), "(waits for connection)");
        expect(t, "write.done", ptnetpost(r, NET_SENT), "write 0\nread 1: x");
        expect(t, "write.empty", ptnetdo(r, "big 1 0 0"), "big 0");
        expect(t, "write.empty.none", istr(a, r->os->net->sends), "1");
        expect(t, "write.toobig", ptnetdo(r, "big 1 16777217 0"), "big -7");
        expect(t, "write.nohandle", ptnetdo(r, "write 2 0 x;tls 2"), "write -2\ntls -2");
        ptnetdo(r, "write 1 0 x;write 1 0 y");
        expect(t, "write.broke", ptnetend(r, HTTP_OK), "write -8\nwrite -8");
        expect(t, "write.broke.said", ptnetlogged(r, "net_write: mail.test.example:143 ended it "
                                                     "before it was sent"), "1");
        plugfree(r->p);
    }

    // What comes between two calls is held for the next, up to 64 KiB, as
    // the platform is told of what was read; a longer line comes in
    // pieces; and one that gives more than that is closed
    {
        Arena  b   = perm;
        Arena *a   = &b;
        PtNet *r   = ptnetopen(a, 0);
        Net   *n   = r->os->net;
        Str    big = {allocbytes(a, PLUG_NETBUF), PLUG_NETBUF};
        for (iz i = 0; i < big.len; i++) {
            big[i] = 'x';
        }
        expect(t, "between", ptnetpost(r, NET_DATA, "one\n"), "(nothing)");
        ptnetpost(r, NET_DATA, "two\n");
        expect(t, "between.read", ptnetdo(r, "line 1 100 0;line 1 100 0"),
               "line 4: one\\n\nline 4: two\\n");
        expect(t, "room.later", istr(a, n->room), istr(a, PLUG_NETBUF));  // too little to tell
        ptnetdo(r, "line 1 100000 -1;line 1 100000 -1");
        expect(t, "room.waits", istr(a, n->room), istr(a, PLUG_NETBUF + 8));
        ptnetpost(r, NET_DATA, takehead(big, 40000));
        ptnetpost(r, NET_DATA, takehead(big, 25535));
        expect(t, "full.almost", istr(a, n->room), istr(a, PLUG_NETBUF + 8));
        expect(t, "full.piece", ptnetpost(r, NET_DATA, "a"), "(waits for connection)");
        expect(t, "full.room", istr(a, n->room), istr(a, 2*PLUG_NETBUF + 8));
        expect(t, "full.rest", ptnetpost(r, NET_DATA, "b\n"),
               "line 65536: ...a\nline 2: b\\n");
        // Full, and half of it read: the rest is where it was, and what
        // comes goes after it
        ptnetpost(r, NET_DATA, takehead(big, PLUG_NETBUF-1));
        ptnetpost(r, NET_DATA, "y");
        expect(t, "full.half", ptnetdo(r, "read 1 60000 0"), "read 60000: ...x");
        ptnetpost(r, NET_DATA, takehead(big, 59999));
        ptnetpost(r, NET_DATA, "z");
        expect(t, "full.moved", ptnetdo(r, "read 1 5536 0;read 1 100000 0;read 1 1 0"),
               "read 5536: ...y\nread 60000: ...z\nread -9");
        expect(t, "full.told", istr(a, n->room), istr(a, PLUG_NETBUF + 8 + 65538 + 125536));
        ptnetpost(r, NET_DATA, big);
        expect(t, "over", ptnetpost(r, NET_DATA, "x"), "(nothing)");
        expect(t, "over.closed", istr(a, n->closes), "1");
        expect(t, "over.kept", ptnetdo(r, "read 1 100000 0;read 1 1 0"),
               "read 65536: ...x\nread -8");
        ptnetdo(r, "close 1;open mail.test 143 0;write 1 0 x");
        ptnetpost(r, NET_UP);
        ptnetpost(r, NET_DATA, big);
        expect(t, "over.writes", ptnetpost(r, NET_DATA, "x"), "close 0\nopen 1\nwrite -8");
        plugfree(r->p);
    }

    // Its service's calls, each cut off at its limit, in no matter what:
    // a wait to read, after which the next call goes on, with what came in
    // between; an opening, which leaves nothing open, though it comes to be
    // there; and a write, after which the connection takes no more
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a, "service",
                         "open mail.test 143 0;write 1 0 a;line 1 100 -1|"
                         "line 1 100 -1;write 1 0 IDLE|"
                         "line 1 100 -1;write 1 0 x;tls 1|"
                         "open a.test 143 0;read 1 1 0|"
                         "open b.test 143 0;tls 1;read 1 1 0|");
        ptnetrun(r);
        Net *n = r->os->net;
        ptnetpost(r, NET_UP);
        ptnetpost(r, NET_SENT);
        expect(t, "serve.waits", ptstatus(a, r->p, "/service/waiting"), "\"connection\"");
        ptnetpost(r, NET_DATA, "ha");
        ptnetlater(r, 120000);
        expect(t, "serve.cut", ptnetlogged(r, "service 1: open 1 write 0 line -10"), "1");
        expect(t, "serve.goes", concat(a, istr(a, n->closes), ptserves(a, r->p)), "01/0 running");
        expect(t, "serve.quiet", ptnetlogged(r, "too long"), "0");
        ptnetpost(r, NET_DATA, "lf\nmore\n");
        ptnetlater(r, 120000);  // as it writes
        expect(t, "serve.write", ptnetlogged(r, "service 2: line 5: half\\n write -10"), "1");
        ptnetpost(r, NET_SENT);  // out after all, but it was told otherwise
        expect(t, "serve.spent", ptnetlogged(r, "service 3: line 5: more\\n write -8 tls -8"),
               "1");
        expect(t, "serve.spent.sends", istr(a, n->sends), "2");
        expect(t, "serve.spent.said", ptnetlogged(r, "net_write: mail.test:143 had a write cut "
                                                     "off, so it takes no more"), "1");
        expect(t, "serve.spent.closed", istr(a, n->closes), "1");
        ptnetlater(r, 1000);
        ptnetlater(r, 120000);  // as it opens
        expect(t, "serve.open", ptnetlogged(r, "service 4: open -10 read -10"), "1");
        expect(t, "serve.open.next", r->os->net->host, "b.test");
        expect(t, "serve.open.none", ptnetconns(r), "1");
        ptnetpost(r, NET_UP);
        ptnetlater(r, 120000);  // as TLS begins
        expect(t, "serve.tls", ptnetlogged(r, "service 5: open 1 tls -10 read -10"), "1");
        expect(t, "serve.tls.none", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "10");
        expect(t, "serve.fine", ptstatus(a, r->p, "/service/failed"), "0");
        plugfree(r->p);
    }

    // One that comes to be there just as its call is cut off is closed too
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a);
        ptnetdo(r, "open mail.test 143 0");
        plugforget(r->p, "s1", r->serial);
        plugnetrecord(r->p, r->x, NET_UP, r->os->net->id, {});
        ptnetrun(r);
        expect(t, "cut.up", concat(a, istr(a, r->os->net->closes), ptnetconns(r)), "10");
        // and what came as a read was cut off isn't lost
        ptnetdo(r, "open mail.test 143 0");
        ptnetpost(r, NET_UP);
        ptnetdo(r, "read 1 100 -1");
        plugforget(r->p, "s1", r->serial);
        plugnetrecord(r->p, r->x, NET_DATA, r->os->net->id, "kept");
        ptnetrun(r);
        ptnetdo(r, "read 1 100 -1");
        expect(t, "cut.kept", r->seen.reply, "read 4: kept");
        ptnetdo(r, "read 1 100 -1");
        plugnetrecord(r->p, r->x, NET_DATA, r->os->net->id, "too");
        plugforget(r->p, "s1", r->serial);  // after it came, before it ran
        ptnetrun(r);
        expect(t, "cut.too", ptnetdo(r, "read 1 100 0"), "read 3: too");
        plugfree(r->p);
    }

    // A call of its service has 100 to open, and each call anew
    {
        Arena  b    = perm;
        Arena *a    = &b;
        Str    text = {};
        for (i32 i = 0; i <= PLUG_SVREQS; i++) {
            text = concat(a, text, i ? Str(";close 1;open a.test 1 0") : Str("open a.test 1 0"));
        }
        PtNet *r = ptnet(a, "service", concat(a, text, "|open b.test 1 0"));
        ptnetrun(r);
        for (i32 i = 0; i < PLUG_SVREQS; i++) {
            ptnetpost(r, NET_UP);
        }
        expect(t, "hundred", istr(a, r->os->nets), "100");
        expect(t, "hundred.said", ptnetlogged(r, "a call of its service may open 100, its HTTP "
                                                 "requests among them"), "1");
        ptnetlater(r, 1000);
        expect(t, "hundred.anew", r->os->net->host, "b.test");
        plugfree(r->p);
    }

    // They end with their instance: at a trap, as its service returns an
    // error, once a worker was idle for a minute, and as it is unloaded
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnetopen(a, 0);
        Net   *n = r->os->net;
        expect(t, "ends.trap", ptnetdo(r, "trap"), "failed: it trapped: unreachable");
        expect(t, "ends.trap.closed", concat(a, istr(a, n->closes), ptnetconns(r)), "10");
        ptnetdo(r, "open mail.test 143 0");
        ptnetpost(r, NET_UP);
        n = r->os->net;
        ptnetlater(r, 59000);
        expect(t, "ends.idle.not", istr(a, n->closes), "0");
        ptnetlater(r, 1000);
        expect(t, "ends.idle", concat(a, istr(a, n->closes), ptnetconns(r)), "10");
        ptnetdo(r, "open mail.test 143 0");
        ptnetpost(r, NET_UP);
        n = r->os->net;
        plugunload(r->p, r->x, ptdone, &r->seen);
        expect(t, "ends.unload", concat(a, istr(a, n->closes), ptnetconns(r)), "10");
        plugfree(r->p);

        r = ptnet(a, "service", "open mail.test 143 0;return 5000|read 1 9 0;return -8|"
                                "read 1 9 0;return 60000");
        ptnetrun(r);
        ptnetpost(r, NET_UP);
        n = r->os->net;
        expect(t, "ends.pause", concat(a, istr(a, n->closes), ptnetconns(r)), "01");
        ptnetlater(r, 5000);
        expect(t, "ends.error", concat(a, istr(a, n->closes), ptnetconns(r)), "10");
        expect(t, "ends.error.had", ptnetlogged(r, "service 2: read -9"), "1");
        plugfree(r->p);
    }

    // A reload: the old one's end, and the new one's are its own, from its
    // initialization on, in which it may wait
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a, "init", "open mail.test 143 0");
        ptnetrun(r);
        ptnetpost(r, NET_UP);
        Net *n = r->os->net;
        expect(t, "reload.had", ptnetlogged(r, "main init: open 1"), "1");
        PlugConf c = r->p->conf;
        Plugin  *q = r->p;
        plugtry(r->p, r->x, &c);
        for (i32 i = 0; i<1000 && q==r->p; i++) {
            if (r->os->net != n) {
                expect(t, "reload.both", istr(a, n->closes), "0");
                plugnetrecord(r->p, r->x, NET_UP, r->os->net->id, {});
            }
            if (plugsuccdue(r->p) >= 0) {
                q = plugsucceed(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
            }
        }
        expect(t, "reload.taken", istr(a, q!=r->p), "1");
        r->p = q;
        expect(t, "reload.closed", concat(a, istr(a, n->closes), istr(a, r->os->net->closes)),
               "10");
        expect(t, "reload.new", ptnetconns(r), "1");
        plugfree(r->p);
    }

    // A judgment may use them, and finds init's: the codecs and fini, which
    // can't wait, may not
    {
        Arena  b = perm;
        Arena *a = &b;
        PtNet *r = ptnet(a, "fini", "open mail.test 143 0;read 1 1 0;write 1 0 x;tls 1;read 1 1 0");
        plugsubmit(r->p, PJ_JUDGE, ptjudge(a, "shell", "{\"command\":\"open mail.test 143 0\"}",
                                           "/w"), 0, "s1", 1);
        ptnetrun(r);
        expect(t, "judge.status", ptstatus(a, r->p, "/waiting"), "\"connection\"");
        ptnetpost(r, NET_UP);
        expect(t, "judge.open", ptnetlogged(r, "judged: open 1"), "1");
        ptnetpost(r, NET_DATA, "here");
        plugsubmit(r->p, PJ_SEARCHENC,
                   "{\"query\":\"open mail.test 143 0;read 1 1 0;write 1 0 x\"}", 0, "s1", 2);
        ptnetrun(r);
        expect(t, "codec", ptnetlogged(r, "encode: open -11 read -11 write -11"), "1");
        expect(t, "codec.open", istr(a, r->os->net->closes), "0");
        plugunload(r->p, r->x, ptdone, &r->seen);
        expect(t, "fini", ptnetlogged(r, "fini: open -11 read -11 write -11 tls -11 read -11"),
               "1");
        expect(t, "fini.closed", concat(a, istr(a, r->os->net->closes), istr(a, r->os->nets)),
               "11");
        plugfree(r->p);
    }
}
#undef PTSECRET

// WASI: every preview 1 function links, a terminal's descriptors, the
// lines written to 1 and 2 logged as they end, or as the call does,
// clocks, sleeping in poll_oneoff, and an exit; and wasi-libc's and
// Rust's std, as their plugins call them
static void testplugwasi(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 4<<20);  // scratch, apart from results in a
    i64    then = (i64)1765000000 * PLUG_TICKS;  // December 2025, as os_ticks
    Str    year = "1765000000";

    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        os->now = then;
        Plugin *p = pttool(os, a, x, &net, "", "", Str{pt_testwasi, countof(pt_testwasi)});
        expect(t, "wasi.on", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "wasi.imports", istr(a, p->nimports), "49");
        expect(t, "wasi.uses", ptstatus(a, p, "/uses"), "[\"wasi\"]");

        i64 since = p->seq;
        expect(t, "wasi.print", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"print\"}"),
               "printed 19");
        expect(t, "wasi.print.lines", ptlines(a, p, since),
               "info: out one\n"
               "warn: err two\n"
               "warn: err three\n"
               "warn: \n"
               "info: out last, without its newline");

        expect(t, "wasi.clocks", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"clocks\"}"),
               concat(a, "res 1000000 1000, cpu 28, monotonic ok, realtime ", year));
        expect(t, "wasi.random", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"random\"}"),
               "random 16 bytes, not all zero");
        expect(t, "wasi.args", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"args\"}"),
               "args 0 0, environ 0 0, get 0 0");
        expect(t, "wasi.fds", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"fds\"}"),
               "fdstat0=0/2/134217730 fdstat1=0/2/134217792 fdstat2=0/2/134217792 "
               "fdstat3=8 filestat2=0 filestat2type=2 filestat3=8 prestat3=8 "
               "prestat0=8 prestatname3=8 read0=0 read0got=0 read1=8 write0=8 "
               "write5=8 seek1=70 seek4=8 tell2=70 close1=0 close9=8 write1after=0 ");
        expect(t, "wasi.nosys", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"nosys\"}"),
               "advise=52 advise8=8 allocate=52 datasync=52 setflags=52 setrights=52 "
               "setsize=52 settimes=52 pread=52 pread7=8 pwrite=52 readdir=8 "
               "renumber=52 sync=52 mkdir=52 pathstat=52 pathtimes=52 link=52 "
               "open=52 readlink=52 rmdir=52 rename=52 symlink=52 unlink=52 "
               "raise=52 yield=0 accept=52 recv=52 send=52 shutdown=52 ");
        expect(t, "wasi.poll", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"poll\"}"),
               "3 events, result 0: 2 0 2 0, 3 0 1 1, 4 8 1 0; none: 28; a past "
               "clock: 0 1");

        // A sleep waits, as the sleep import does, and ends on time
        Str slept = ptcall(p, a, x, &net, "wasi", "{\"mode\":\"sleep\",\"ms\":50}");
        expect(t, "wasi.sleep.waits", slept, "(waiting)");
        expect(t, "wasi.sleep.kind", istr(a, p->slots[1].wait.kind), istr(a, PW_SLEEP));
        expect(t, "wasi.sleep.due", istr(a, plugdue(p) - os->now), istr(a, 50*PLUG_TICKS/1000));
        expect(t, "wasi.sleep.early", ptlater(p, a, x, &net, 49), "(waiting)");
        expect(t, "wasi.sleep.done", ptlater(p, a, x, &net, 1),
               "slept 50, result 0, 1 events, userdata 42, error 0");

        // An exit fails the call, its line logged first, with no trace
        since = p->seq;
        expect(t, "wasi.exit", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"exit\"}"),
               "failed: it exited, with code 3 (WASI proc_exit)");
        expect(t, "wasi.exit.line", ptlines(a, p, since), "info: exiting");
        i64 line = ptlineseq(p, "exiting");
        i64 why  = ptlineseq(p, "it exited, with code 3");
        expect(t, "wasi.exit.order", istr(a, line>0 && why>line), "1");
        expect(t, "wasi.exit.notrace", ptlogged(a, p, "  at "), "0");
        expect(t, "wasi.exit.worker", istr(a, p->slots[1].inst!=0), "0");
        expect(t, "wasi.after", ptcall(p, a, x, &net, "wasi", "{\"mode\":\"random\"}"),
               "random 16 bytes, not all zero");
        plugfree(p);
    }

    // Emscripten's syscalls, of the module's types, fail with ENOSYS,
    // and its notice of memory growth does nothing
    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        Plugin *p = pttool(os, a, x, &net, "", "", Str{pt_testemsc, countof(pt_testemsc)});
        expect(t, "emsc.on", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "emsc.uses", ptstatus(a, p, "/uses"), "[]");
        expect(t, "emsc.logged",
               ptlogged(a, p, "Emscripten's syscalls fail with ENOSYS here: "
                              "__syscall_unlinkat, __syscall_ftruncate64"), "1");
        expect(t, "emsc.call", ptcall(p, a, x, &net, "emsc", "{}"),
               "unlinkat -52, ftruncate64 -52, growth");
        plugfree(p);
    }

    // wasi-libc's printf, poll, clocks, malloc and exit
    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        os->now = then;
        Plugin *p = pttool(os, a, x, &net, "", "", Str{pt_libc, countof(pt_libc)});
        expect(t, "libc.on", concat(a, istr(a, p->state), p->problem), istr(a, PLUGIN_ON));
        i64 since = p->seq;
        expect(t, "libc.print", ptcall(p, a, x, &net, "libc", "{\"mode\":\"print\"}"),
               "printed 101");
        expect(t, "libc.print.lines", ptlines(a, p, since),
               "info: libc: printf 100\n"
               "info: libc: a line in two writes\n"
               "warn: libc: to stderr, unbuffered");
        expect(t, "libc.sleep", ptcall(p, a, x, &net, "libc", "{\"mode\":\"sleep\"}"),
               "(waiting)");
        expect(t, "libc.slept", ptlater(p, a, x, &net, 20), "slept 20 ms, 0");
        expect(t, "libc.time", ptcall(p, a, x, &net, "libc", "{\"mode\":\"time\"}"),
               concat(a, "time ", year));
        expect(t, "libc.malloc", ptcall(p, a, x, &net, "libc", "{\"mode\":\"malloc\"}"),
               "sum 3145728");
        since = p->seq;
        expect(t, "libc.exit", ptcall(p, a, x, &net, "libc", "{\"mode\":\"exit\"}"),
               "failed: it exited, with code 4 (WASI proc_exit)");
        expect(t, "libc.exit.flushed", ptlines(a, p, since),
               "info: libc: exiting, without a newline");
        plugfree(p);
    }

    // Rust's std: println! and eprintln!, sleep, the clocks, a HashMap's
    // random keys, a panic, and an exit
    {
        Os     *os  = newos(a, 1<<20);
        PlugNet net = {};
        os->now = then;
        Plugin *p = pttool(os, a, x, &net, "", "", Str{pt_rust, countof(pt_rust)});
        expect(t, "rust.on", concat(a, istr(a, p->state), p->problem), istr(a, PLUGIN_ON));
        i64 since = p->seq;
        expect(t, "rust.print", ptcall(p, a, x, &net, "rust", "{\"mode\":\"print\"}"),
               "printed");
        expect(t, "rust.print.lines", ptlines(a, p, since),
               "info: rust: println 1\n"
               "warn: rust: eprintln, in pieces");
        expect(t, "rust.sleep", ptcall(p, a, x, &net, "rust", "{\"mode\":\"sleep\"}"),
               "(waiting)");
        expect(t, "rust.slept", ptlater(p, a, x, &net, 20), "slept 20 ms");
        expect(t, "rust.time", ptcall(p, a, x, &net, "rust", "{\"mode\":\"time\"}"),
               concat(a, "time ", year));
        expect(t, "rust.map", ptcall(p, a, x, &net, "rust", "{\"mode\":\"map\"}"),
               "map 328350");
        since = p->seq;
        expect(t, "rust.panic", ptcall(p, a, x, &net, "rust", "{\"mode\":\"panic\"}"),
               "failed: it trapped: unreachable");
        expect(t, "rust.panic.said", ptlogged(a, p, "rust: panicking, as asked"), "1");
        i64 said = ptlineseq(p, "rust: panicking, as asked");
        i64 trap = ptlineseq(p, "it trapped: unreachable");
        expect(t, "rust.panic.order", istr(a, said>since && trap>said), "1");
        expect(t, "rust.panic.level",
               istr(a, said ? p->lines[said % PLUG_LINES].level : -1), istr(a, PLOG_WARN));
        expect(t, "rust.exit", ptcall(p, a, x, &net, "rust", "{\"mode\":\"exit\"}"),
               "failed: it exited, with code 2 (WASI proc_exit)");
        expect(t, "rust.exit.said", ptlogged(a, p, "rust: exiting"), "1");
        expect(t, "rust.after", ptcall(p, a, x, &net, "rust", "{\"mode\":\"map\"}"),
               "map 328350");
        plugfree(p);
    }
}

static void testplugpass(Test *t)
{
    testplugunits(t);
    testplugtools(t);
    testplugagent(t);
    testplugskills(t);
    testplugservice(t);
    testplugnet(t);
    testplugwasi(t);
    testplugfetching(t);
    testplugrelay(t);
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 2<<20);  // scratch, apart from results in a
    Os    *ptos = newos(a, 1<<20);

    // JSON Pointer
    {
        Str doc = "{\"a\":{\"x\":1},\"b/c\":[10,\"x\\u00e9\",{\"d\":true}],"
                  "\"m~n\":null,\"\":5,\"a\":{\"y\":[]}}";
        expect(t, "ptr.whole", ptptr(a, " [1, 2] ", ""), "[1, 2]");
        expect(t, "ptr.last", ptptr(a, doc, "/a/y"), "[]");
        expect(t, "ptr.lastonly", ptptr(a, doc, "/a/x"), "-2");
        expect(t, "ptr.slash", ptptr(a, doc, "/b~1c/1"), "\"x\\u00e9\"");
        expect(t, "ptr.deep", ptptr(a, doc, "/b~1c/2/d"), "true");
        expect(t, "ptr.tilde", ptptr(a, doc, "/m~0n"), "null");
        expect(t, "ptr.emptykey", ptptr(a, doc, "/"), "5");
        expect(t, "ptr.zero", ptptr(a, doc, "/b~1c/0"), "10");
        expect(t, "ptr.leadzero", ptptr(a, doc, "/b~1c/01"), "-2");
        expect(t, "ptr.past", ptptr(a, doc, "/b~1c/3"), "-2");
        expect(t, "ptr.dash", ptptr(a, doc, "/b~1c/-"), "-2");
        expect(t, "ptr.objindex", ptptr(a, "{\"k\":1}", "/0"), "-2");
        expect(t, "ptr.scalar", ptptr(a, doc, "/m~0n/x"), "-2");
        expect(t, "ptr.badescape", ptptr(a, doc, "/x~2"), "-6");
        expect(t, "ptr.noslash", ptptr(a, doc, "a"), "-6");
        expect(t, "ptr.notjson", ptptr(a, "{\"a\":", ""), "-6");
        expect(t, "ptr.trailing", ptptr(a, "[1,]", ""), "-6");
        expect(t, "ptr.leadingzero", ptptr(a, "01", ""), "-6");
        expect(t, "ptr.word", ptptr(a, "tru", ""), "-6");
        expect(t, "ptr.after", ptptr(a, "1 2", ""), "-6");
        expect(t, "ptr.control", ptptr(a, "\"a\nb\"", ""), "-6");
        expect(t, "ptr.empty", ptptr(a, "", ""), "-6");
        expect(t, "ptr.number", ptptr(a, "[-0.5e+3]", "/0"), "-0.5e+3");
        Str   v = jsonptr(x, doc, "/b~1c/1").val;
        expect(t, "ptr.decode", jpdecode(a, v.data, v.data+v.len), "x\xc3\xa9");
    }

    // Modules refused, each with its problem
    {
        Os *os = ptos;
        Plugin *p = ptload(os, x, "not wasm", "{}");
        expect(t, "load.bytes", istr(a, p->state), istr(a, PLUGIN_FAILED));
        expect(t, "load.bytes.problem",
               istr(a, startswith(p->problem, "its module isn't valid WebAssembly")), "1");
        plugfree(p);

        static struct { Str name; u8 *wasm; iz len; Str want; } refused[] = {
            {"load.unstable", pt_unstable, countof(pt_unstable),
             "it imports wasi_unstable.fd_write, an older WASI's: build for wasm32-wasip1"},
            {"load.wasiname", pt_wasiname, countof(pt_wasiname),
             "it imports wasi_snapshot_preview1.fd_nosuch, which isn't one of WASI "
             "preview 1's"},
            {"load.env", pt_env, countof(pt_env),
             "it imports env.compute, which its build left undefined: define it, or "
             "link what defines it"},
            {"load.emscjs", pt_emscjs, countof(pt_emscjs),
             "it imports env._emscripten_system, Emscripten's, for JavaScript to "
             "provide, which Prospero doesn't (but for its syscalls): define it in "
             "C, or build with clang and wasi-libc"},
            {"load.emscjmp", pt_emscjmp, countof(pt_emscjmp),
             "it imports env.invoke_ii, Emscripten's for setjmp or exceptions in "
             "JavaScript: build with -fwasm-exceptions -sSUPPORT_LONGJMP=wasm "
             "-sWASM_LEGACY_EXCEPTIONS=0"},
            {"load.memory", pt_memory, countof(pt_memory),
             "it imports env.memory, which isn't a function: a plugin defines its own "
             "memory, tables and globals"},
        };
        Os *own = newos(a, 1<<20);  // apart: its log handles are few
        for (iz i = 0; i < countof(refused); i++) {
            p = ptload(own, x, Str{refused[i].wasm, refused[i].len}, "{}");
            expect(t, refused[i].name, p->problem, refused[i].want);
            plugfree(p);
        }
        p = ptload(own, x, Str((u8 *)"\0asm\x0d\0\1\0\0\0\0\0", 12), "{}");
        expect(t, "load.component", p->problem, "its module is a WebAssembly component "
               "(WASI 0.2), which Prospero doesn't run: build a core module, for "
               "wasm32-wasip1");
        plugfree(p);

        // A WASI command, exporting _start: loaded, with a hint
        static u8 command[] = {
            0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
            0x01, 0x04, 0x01, 0x60, 0x00, 0x00,              // type () -> ()
            0x03, 0x02, 0x01, 0x00,                          // a function of it
            0x07, 0x0a, 0x01, 0x06, '_', 's', 't', 'a', 'r', 't', 0x00, 0x00,
            0x0a, 0x04, 0x01, 0x02, 0x00, 0x0b,              // its body
        };
        p = ptload(own, x, Str{command, countof(command)}, "{}");
        expect(t, "load.command", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "load.command.hint", ptlogged(a, p, "it exports _start and no "
               "_initialize: a WASI command, whose runtime and constructors don't start "
               "here; build a reactor (C: -mexec-model=reactor, Go: -buildmode=c-shared, "
               "Rust: --crate-type cdylib)"), "1");
        expect(t, "load.command.none", ptlogged(a, p, "it exports none of Prospero's "
               "handlers, such as prospero_init, so it does nothing"), "1");
        plugfree(p);
        p = ptload(os, x, Str{pt_wrongsig, countof(pt_wrongsig)}, "{}");
        expect(t, "load.wrongsig", p->problem, "it imports prospero.input with the wrong type");
        plugfree(p);
        p = ptload(os, x, Str{pt_unknown, countof(pt_unknown)}, "{}");
        expect(t, "load.unknown", p->problem,
               "it imports prospero.nosuch, which isn't one of Prospero's");
        expect(t, "load.logged", ptlogged(a, p, "isn't one of Prospero's"), "1");
        plugfree(p);

        p = plugnew(os, "y");
        PlugConf c = {};
        c.debug = ptdebug;
        c.path = "/p/none.wasm";
        c.fuel = 1;
        plugconfigure(p, x, &c);
        plugload(p, x);
        expect(t, "load.missing", p->problem, "its module is missing: /p/none.wasm");
        PtSeen seen = {a};
        plugsubmit(p, PJ_JUDGE, "{}", 0, "s1", 7);
        expect(t, "load.due", istr(a, plugdue(p)), "0");
        ptrun(p, x, &seen);
        expect(t, "load.flushed", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "load.flushed.why", seen.why, p->problem);
        plugfree(p);
    }

    // The verdicts
    {
        Os    *os    = ptos;
        Str    wasm  = ptplug;
        Str    modes[] = {"pass", "allow", "deny", "ask"};
        Str    want[]  = {"", "testplug allows shell", "testplug refuses shell",
                          "testplug asks about shell"};
        for (i32 i = 0; i < countof(modes); i++) {
            Arena   s = x;
            Str     config = concat(&s, concat(&s, "{\"mode\":\"", modes[i]), "\"}");
            Plugin *p = ptload(os, s, wasm, config);
            PtSeen  seen = {a};
            expect(t, "verdict.loaded", istr(a, p->state), istr(a, PLUGIN_ON));
            expect(t, "verdict.wants", istr(a, plugwants(p, "anything")), "1");
            ptrun(p, s, &seen);
            expect(t, "verdict.ready", istr(a, p->slots[0].ready), "1");
            expect(t, "verdict.init.logged", ptlogged(a, p, "testplug: initialized"), "1");
            plugsubmit(p, PJ_JUDGE, ptjudge(&s, "shell", "{\"command\":\"ls\"}", "/w"),
                       0, "s1", 3);
            ptrun(p, s, &seen);
            expect(t, concat(a, "verdict.", modes[i]), istr(a, seen.verdict), istr(a, i));
            expect(t, concat(a, "verdict.reply.", modes[i]), seen.reply, want[i]);
            expect(t, "verdict.serial", istr(a, seen.serial), "3");
            expect(t, "verdict.why", istr(a, seen.why.len!=0), "0");
            expect(t, "verdict.logged", ptlogged(a, p, "testplug: judging shell"), "1");
            plugunload(p, s, ptdone, &seen);
            expect(t, "verdict.fini", ptlogged(a, p, "testplug: fini"), "1");
            expect(t, "verdict.unloaded", istr(a, p->state), istr(a, PLUGIN_OFF));
            plugfree(p);
        }
    }

    // init declining fails the plugin, and its jobs ask
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"initfail\"}");
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "initfail.state", istr(a, p->state), istr(a, PLUGIN_FAILED));
        expect(t, "initfail.handlers", ptlogged(a, p, "none of Prospero's handlers"), "0");
        expect(t, "initfail.problem", p->problem,
               "its prospero_init declined: testplug declines, as asked");
        expect(t, "initfail.job", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "initfail.inst", istr(a, p->slots[0].inst!=0), "0");
        plugfree(p);
    }

    // Calls run in slices, within their budget; out of it, they fail
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"slow\",\"loops\":\"2000000\"}", 50000000);
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        i32 steps = ptrun(p, x, &seen);
        expect(t, "slow.steps", istr(a, steps>2), "1");
        expect(t, "slow.verdict", istr(a, seen.verdict), istr(a, PLUG_PASS));
        expect(t, "slow.why", istr(a, seen.why.len!=0), "0");
        expect(t, "slow.counted", istr(a, p->judged), "1");
        plugfree(p);

        p = ptload(os, x, ptplug, "{\"mode\":\"spin\"}", 3000000);
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 2);
        steps = ptrun(p, x, &seen);
        expect(t, "spin.steps", istr(a, steps), "3");
        expect(t, "spin.verdict", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "spin.why", seen.why, "it ran out of fuel (3 M, in 0.0 ms of computing)");
        expect(t, "spin.discarded", istr(a, p->slots[0].inst!=0), "0");
        expect(t, "spin.state", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "spin.failed", istr(a, p->failed), "1");

        // The next call gets a new instance, initialized again
        i64 inits = 0;
        for (i64 s = 1; s <= p->seq; s++) {
            PlugLine *l = &p->lines[s % PLUG_LINES];
            inits += Str{l->text, l->len} == "testplug: initialized";
        }
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 3);
        ptrun(p, x, &seen);
        i64 again = 0;
        for (i64 s = 1; s <= p->seq; s++) {
            PlugLine *l = &p->lines[s % PLUG_LINES];
            again += Str{l->text, l->len} == "testplug: initialized";
        }
        expect(t, "spin.reinit", istr(a, again - inits), "1");
        expect(t, "spin.again", istr(a, seen.serial), "3");
        plugfree(p);
    }

    // A trap fails the call, with a backtrace in the log
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"trap\"}");
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "trap.verdict", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "trap.why", seen.why, "it trapped: unreachable");
        expect(t, "trap.trace", ptlogged(a, p, "  at prospero_on_tool_call"), "1");
        plugfree(p);
    }

    // Deadlines: a call cancelled, which computes on past what it has
    // left, and one that waited too long
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"slow\",\"loops\":\"100000000000\"}",
                              (i64)1 << 40);
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        i64 now = os_ticks(os);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), now+PLUG_TICKS, "s1", 1);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), now+PLUG_TICKS/2, "s1", 2);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), now+PLUG_TICKS*9, "s1", 3);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), now+PLUG_TICKS*9, "s1", 4);
        plugforget(p, "s1", 4);
        expect(t, "forget", istr(a, p->njobs), "3");
        plugstep(p, x, now, ptdone, &seen);
        plugstep(p, x, now, ptdone, &seen);
        expect(t, "deadline.running", istr(a, seen.n), "0");
        os->now += PLUG_TICKS*3/4;
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "deadline.waited", istr(a, seen.serial), "2");
        expect(t, "deadline.waited.why", seen.why,
               "it didn't answer in time: calls before it held it");
        os->now += PLUG_TICKS/2;
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "deadline.stopped", istr(a, seen.serial), "1");
        expect(t, "deadline.stopped.why", seen.why, "it didn't answer in time");
        expect(t, "deadline.discarded", istr(a, p->slots[0].inst!=0), "0");
        expect(t, "deadline.computed",
               ptlogged(a, p, "a call failed: it didn't return once cancelled"), "1");
        expect(t, "deadline.left", istr(a, p->njobs), "1");
        plugfree(p);
    }

    // nogrep: the manifest's tools, its settings, a recursive grep refused
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, {pt_nogrep, countof(pt_nogrep)},
                              "{\"root\":\"/src/mono\",\"hint\":\"Use cs PATTERN\"}");
        PtSeen  seen = {a};
        expect(t, "nogrep.shell", istr(a, plugwants(p, "shell")), "1");
        expect(t, "nogrep.grep", istr(a, plugwants(p, "grep")), "1");
        expect(t, "nogrep.read", istr(a, plugwants(p, "read")), "0");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{\"command\":\"grep -rn foo .\"}",
                                        "/src/mono"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "nogrep.deny", istr(a, seen.verdict), istr(a, PLUG_DENY));
        expect(t, "nogrep.hint", seen.reply, "Use cs PATTERN");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{\"command\":\"grep -rn foo .\"}",
                                        "/src/mono/sub"), 0, "s1", 2);
        ptrun(p, x, &seen);
        expect(t, "nogrep.subtree", istr(a, seen.verdict), istr(a, PLUG_PASS));
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{\"command\":\"ls -R\"}",
                                        "/src/mono"), 0, "s1", 3);
        ptrun(p, x, &seen);
        expect(t, "nogrep.ls", istr(a, seen.verdict), istr(a, PLUG_PASS));

        // Its status, and its log in the file too
        Buf     b(a, 4096);
        JsonOut w = {&b};
        putplugin(&w, p, p->seq - 1);
        JsonDoc d = jsonparse(a, finish(&b));
        expect(t, "status.state", jsonstr(jsonget(d.root, "state")), "on");
        expect(t, "status.tools", jsonstr(jsonat(jsonget(d.root, "tool_calls"), 1)), "grep");
        expect(t, "status.judged", istr(a, jsonint(jsonget(d.root, "judged"), -1)), "3");
        expect(t, "status.since", istr(a, jsonlen(jsonget(d.root, "lines"))), "1");
        Read rd = os_read(os, a, "/p/x.log", 1<<20);
        expect(t, "status.file", istr(a, find(rd.data, "judging searches of /src/mono")>0), "1");

        // On Windows, the root in either separator and any case
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{\"command\":\"grep -rn foo .\"}",
                                        "\\SRC\\Mono\\"), 0, "s1", 4);
        ptrun(p, x, &seen);
        expect(t, "nogrep.windows", istr(a, seen.verdict),
               istr(a, HOST_WINDOWS ? PLUG_DENY : PLUG_PASS));
        plugfree(p);
    }

    // A new module or settings load beside the plugin, which judges until
    // they are ready: then they take its place, with its log and counts;
    // failing, they are dropped, and it goes on, its problem saying so
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"deny\"}");
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "succ.before", istr(a, seen.verdict), istr(a, PLUG_DENY));

        PlugConf c = p->conf;
        c.logpath = "/p/x.log";
        c.config  = "{\"mode\":\"initfail\"}";
        plugtry(p, x, &c);
        expect(t, "succ.pending", istr(a, p->succ!=0), "1");
        for (i32 i = 0; i<1000 && plugsuccdue(p)>=0 && p->succ; i++) {
            Plugin *q = plugsucceed(p, x, os_ticks(os), ptdone, &seen);
            expect(t, "succ.kept", istr(a, q==p), "1");
        }
        expect(t, "succ.dropped", istr(a, p->succ==0), "1");
        expect(t, "succ.state", istr(a, p->state), istr(a, PLUGIN_ON));
        expect(t, "succ.problem", p->problem,
               "the new module doesn't load: its prospero_init declined: testplug "
               "declines, as asked; still running the previous one");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 2);
        ptrun(p, x, &seen);
        expect(t, "succ.still", istr(a, seen.verdict), istr(a, PLUG_DENY));

        // A bad module, refused at once, the same
        os_write(os, x, "/p/y.wasm", "not wasm");
        c.path   = "/p/y.wasm";
        c.config = "{\"mode\":\"allow\"}";
        plugtry(p, x, &c);
        expect(t, "succ.baddue", istr(a, plugsuccdue(p)), "0");
        plugsucceed(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "succ.bad", istr(a, find(p->problem, "the new module doesn't load: its "
                                                      "module isn't valid") == 0), "1");

        // One that loads replaces it, once it is idle
        c.path = "/p/x.wasm";
        plugtry(p, x, &c);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 3);
        i64     judged = p->judged;
        Plugin *q      = p;
        for (i32 i = 0; i < 1000 && q==p; i++) {
            if (plugdue(p) >= 0) {
                plugstep(p, x, os_ticks(os), ptdone, &seen);
            }
            if (plugsuccdue(p) >= 0) {
                q = plugsucceed(p, x, os_ticks(os), ptdone, &seen);
            }
        }
        expect(t, "succ.held", istr(a, seen.verdict), istr(a, PLUG_DENY));
        expect(t, "succ.replaced", istr(a, q!=p), "1");
        expect(t, "succ.counts", istr(a, q->judged), istr(a, judged + 1));
        expect(t, "succ.clean", istr(a, q->problem.len), "0");
        expect(t, "succ.logged", ptlogged(a, q, "they replace the previous ones"), "1");
        expect(t, "succ.carried", ptlogged(a, q, "still running the previous one"), "1");
        plugsubmit(q, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 4);
        ptrun(q, x, &seen);
        expect(t, "succ.after", istr(a, seen.verdict), istr(a, PLUG_ALLOW));
        Read rd = os_read(os, a, "/p/x.log", 1<<20);
        expect(t, "succ.file", istr(a, find(rd.data, "still running the previous one")>0), "1");
        plugfree(q);
    }
    // Sleeping: a call waits, its plugin due when it wakes, and goes on
    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"sleep\"}");
        PtSeen  seen = {a};
        i64     now  = os_ticks(os);
        plugstep(p, x, now, ptdone, &seen);
        expect(t, "sleep.init", istr(a, p->slots[0].wait.kind), istr(a, PW_SLEEP));
        expect(t, "sleep.due", istr(a, plugdue(p) - now), istr(a, PLUG_TICKS/10));
        expect(t, "sleep.status", ptstatus(a, p, "/waiting"), "\"sleep\"");
        plugstep(p, x, now, ptdone, &seen);
        expect(t, "sleep.early", istr(a, p->slots[0].ready), "0");
        os->now += PLUG_TICKS/10;
        ptrun(p, x, &seen);
        expect(t, "sleep.ready", istr(a, p->slots[0].ready), "1");
        expect(t, "sleep.init.slept", ptlogged(a, p, "testplug: init slept, 0"), "1");
        expect(t, "sleep.uses", ptstatus(a, p, "/uses"),
               "[\"files\",\"sleep\",\"agent_files\",\"notify\",\"jobs\",\"compact\",\"display\"]");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "sleep.waits", istr(a, seen.n), "0");
        expect(t, "sleep.calldue", istr(a, plugdue(p) - os_ticks(os)), istr(a, PLUG_TICKS/5));
        os->now += PLUG_TICKS/5;
        ptrun(p, x, &seen);
        expect(t, "sleep.verdict", istr(a, seen.verdict), istr(a, PLUG_PASS));
        expect(t, "sleep.slept", ptlogged(a, p, "testplug: slept, 0"), "1");
        expect(t, "sleep.idle", ptstatus(a, p, "/waiting"), "null");
        plugfree(p);
    }

    // A call past its deadline as it waits: its judgment asks, the wait
    // ends with PROSPERO_ECANCELED, as do those after it, and returning,
    // its instance lives on. Unloading cancels a call that waits, which
    // asks about its call
    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"sleepy\"}");
        PtSeen  seen = {a};
        p->conf.timeout = PLUG_TICKS;
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        i64 now = os_ticks(os);
        plugstep(p, x, now, ptdone, &seen);
        expect(t, "cancel.waits", istr(a, p->slots[0].wait.kind), istr(a, PW_SLEEP));
        expect(t, "cancel.due", istr(a, plugdue(p) - now), istr(a, PLUG_TICKS));
        os->now += PLUG_TICKS;
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "cancel.asked", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "cancel.why", seen.why, "it didn't answer in time");
        expect(t, "cancel.logged", ptlogged(a, p, "a call took too long, so it is cancelled"), "1");
        expect(t, "cancel.result", ptlogged(a, p, "testplug: sleep returned -10"), "1");
        expect(t, "cancel.after", ptlogged(a, p, "testplug: then sleep returned -10"), "1");
        expect(t, "cancel.lives", istr(a, p->slots[0].inst!=0), "1");
        expect(t, "cancel.idle", istr(a, p->slots[0].phase), istr(a, PH_NONE));
        expect(t, "cancel.once", istr(a, seen.n), "1");

        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 2);
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "cancel.reused", istr(a, ptcount(p, "testplug: initialized")), "1");
        expect(t, "cancel.again", istr(a, p->slots[0].wait.kind), istr(a, PW_SLEEP));
        plugunload(p, x, ptdone, &seen);
        expect(t, "unload.cancelled",
               ptlogged(a, p, "unloading: the call running is cancelled"), "1");
        expect(t, "unload.judged", istr(a, seen.n), "2");
        expect(t, "unload.verdict", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "unload.why", seen.why, "the plugin was unloaded");
        expect(t, "unload.returned", istr(a, ptcount(p, "testplug: sleep returned -10")), "2");
        expect(t, "unload.fini", ptlogged(a, p, "testplug: fini"), "1");
        plugfree(p);
    }

    // fini can't wait: sleep there returns PROSPERO_EBADCALL at once
    {
        Os     *os   = newos(a, 1<<20);
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"finiwait\"}");
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        plugunload(p, x, ptdone, &seen);
        expect(t, "finiwait", ptlogged(a, p, "testplug: fini sleep returned -11"), "1");
        plugfree(p);
    }

    // The path rules: its own folder, else a grant's, a read grant's for
    // reading only; '\\' and ':' on Windows, and its device names
    {
        Os      *os  = newos(a, 1<<20);
        Plugin  *p   = plugnew(os, "x");
        PlugConf c   = {};
        c.debug = ptdebug;
        Str      rd[] = {ptpath(a, "/r/"), "rel"};
        Str      wr[] = {ptpath(a, "/w/sub/..")};
        c.datadir = ptpath(a, "/d/x/");
        c.read    = {rd, 2, 2};
        c.write   = {wr, 1, 1};
        c.fuel    = 1;
        plugconfigure(p, x, &c);
        expect(t, "path.datadir", p->conf.datadir, ptpath(a, "/d/x"));
        expect(t, "path.reads", istr(a, p->conf.read.len), "1");
        expect(t, "path.writes", istr(a, p->conf.write.len), "1");
        if (p->conf.read.len==1 && p->conf.write.len==1) {
            expect(t, "path.read", p->conf.read[0], ptpath(a, "/r"));
            expect(t, "path.write", p->conf.write[0], ptpath(a, "/w"));
        }

        // As POSIX has them, whichever this is
        Str prd[] = {"/r"};
        Str pwr[] = {"/w"};
        p->conf.datadir = "/d/x";
        p->conf.read    = {prd, 1, 1};
        p->conf.write   = {pwr, 1, 1};
        static struct { Str path; b32 write; Str want; } rules[] = {
            {"a.txt",          0, "/d/x/a.txt"},
            {"./sub/../b",     1, "/d/x/b"},
            {".",              1, "/d/x"},
            {"../y/a",         0, "-4"},
            {"../x/c",         1, "/d/x/c"},
            {"/r/f",           0, "/r/f"},
            {"/r/f",           1, "-4"},
            {"/w/f",           1, "/w/f"},
            {"/w/f",           0, "/w/f"},
            {"/rr/f",          0, "-4"},
            {"/etc/passwd",    0, "-4"},
            {"/",              0, "-4"},
            {"",               0, "-6"},
            {"a\0b",           0, "-6"},
            {"\xff",           0, "-6"},
            {"\xed\xa0\x80",   0, "-6"},
            {"a:b",            0, "/d/x/a:b"},
            {"a\\b",           0, "/d/x/a\\b"},
        };
        for (iz i = 0; i < countof(rules); i++) {
            Arena    s = x;
            PlugPath r = plugpath(p, &s, rules[i].path, rules[i].write, 0);
            expect(t, concat(a, "path.", istr(a, i)),
                   r.err ? istr(a, r.err) : clone(a, r.path), rules[i].want);
        }
        expect(t, "path.root", plugpath(p, a, "/r/f", 0, 0).root, "/r");
        expect(t, "path.isroot", istr(a, plugisroot(p, "/d/x", 0)), "1");
        expect(t, "path.notroot", istr(a, plugisroot(p, "/d/x/a", 0)), "0");

        Str wwr[] = {"D:/w"};
        p->conf.datadir = "C:/d/x";
        p->conf.read    = {};
        p->conf.write   = {wwr, 1, 1};
        static struct { Str path; Str want; } wrules[] = {
            {"sub\\f",          "C:/d/x/sub/f"},
            {"c:\\D\\X\\f",     "C:/D/X/f"},
            {"D:\\w\\f",        "D:/w/f"},
            {"a.txt:stream",    "-6"},
            {"f::$DATA",        "-6"},
            {"C:/d/x/NUL",      "-6"},
            {"\\\\.\\C:\\d\\x", "-6"},
            {"\\\\?\\C:\\d\\x\\f", "-6"},
            {"E:/f",            "-4"},
            {"\\\\host\\share\\f", "-4"},
        };
        for (iz i = 0; i < countof(wrules); i++) {
            Arena    s = x;
            PlugPath r = plugpath(p, &s, wrules[i].path, 1, 1);
            expect(t, concat(a, "path.win.", istr(a, i)),
                   r.err ? istr(a, r.err) : clone(a, r.path), wrules[i].want);
        }
        plugfree(p);
    }

    // Files, through a pool whose jobs run inline here: its own folder
    // read and written, nothing outside it reached, a link leading out
    // refused, and a read grant only read
    {
        Os     *os = newos(a, 4<<20);
        PlugFs *fs = alloc<PlugFs>(a);
        fs->os   = os;
        fs->perm = a;
        os_mkdirs(os, x, ptpath(a, "/p/x"));
        os_mkdirs(os, x, ptpath(a, "/r"));
        os_write(os, x, ptpath(a, "/r/f.txt"), "granted");
        os_mkdirs(os, x, ptpath(a, "/etc"));
        os_write(os, x, ptpath(a, "/etc/passwd"), "secret");
        vlink(os, ptpath(a, "/p/x/out"), ptpath(a, "/etc"));
        Plugin *p = ptload(os, x, ptplug, "{\"mode\":\"fs\"}");
        p->fs = fs;
        Str list = "[{\"name\":\"a.txt\",\"type\":\"file\",\"size\":11},"
                   "{\"name\":\"b.txt\",\"type\":\"file\",\"size\":3},"
                   "{\"name\":\"out\",\"type\":\"dir\",\"size\":0,\"link\":true}]";
        Str sub  = "[{\"name\":\"deeper\",\"type\":\"dir\",\"size\":0}]";
        static struct { Str cmd; Str want; } ops[] = {
            {"write a.txt hello",     "write -> 0"},
            {"read a.txt",            "read -> 5: hello"},
            {"append a.txt  world",   "append -> 0"},
            {"read a.txt",            "read -> 11: hello world"},
            {"create a.txt x",        "create -> -3"},
            {"create b.txt new",      "create -> 0"},
            {"stat a.txt",            "stat -> 0: size 11 type 1 mtime 0"},
            {"stat .",                "stat -> 0: size 0 type 2 mtime 0"},
            {"list .",                {}},
            {"mkdir sub",             "mkdir -> 0"},
            {"mkdir sub/deeper",      "mkdir -> 0"},
            {"mkdir sub/deeper",      "mkdir -> 0"},
            {"mkdir a.txt",           "mkdir -> -5"},
            {"list sub",              {}},
            {"remove b.txt",          "remove -> 0"},
            {"read b.txt",            "read -> -2: "},
            {"stat nothere",          "stat -> -2"},
            {"remove nothere",        "remove -> -2"},
            {"list a.txt",            "list -> -5: "},
            {"read sub",              "read -> -5: "},
            {"write sub text",        "write -> -5"},
            {"remove .",              "remove -> -4"},
            {"read ../x.log",         "read -> -4: "},
            {"read out/passwd",       "read -> -4: "},
            {"read /r/f.txt",         "read -> -4: "},
        };
        for (iz i = 0; i < countof(ops); i++) {
            Str want = ops[i].want;
            if (ops[i].cmd == "list .") {
                want = concat(a, concat(a, "list -> ", istr(a, list.len)), concat(a, ": ", list));
            } else if (ops[i].cmd == "list sub") {
                want = concat(a, concat(a, "list -> ", istr(a, sub.len)), concat(a, ": ", sub));
            }
            expect(t, concat(a, "fs.", ops[i].cmd), ptfs(p, a, x, ops[i].cmd), want);
        }
        expect(t, "fs.file", os_read(os, a, ptpath(a, "/p/x/a.txt"), 1<<20).data,
               "hello world");

        // Links: listed with what they lead to, wherever that is, and
        // removed themselves
        Str made[] = {"/p", "/p/x/tree", "/p/x/tree/deep", "/p/x/keep", "/p/x/keep/empty"};
        for (iz i = 0; i < countof(made); i++) {
            os_mkdirs(os, x, ptpath(a, made[i]));
        }
        os_write(os, x, ptpath(a, "/p/x/keep/f.txt"), "keep");
        static struct { Str from; Str to; } links[] = {
            {"/p/x/tree/deep/back", "/p/x"},  {"/p/x/tree/empty",   "/p/x/keep/empty"},
            {"/p/x/tree/file", "/p/x/keep/f.txt"}, {"/p/x/tree/keep", "/p/x/keep"},
            {"/p/x/tree/none", "/p/x/gone"},  {"/p/x/tree/out",     "/etc"},
            {"/p/x/tree/passwd", "/etc/passwd"}, {"/p/x/up",        "/p"},
        };
        for (iz i = 0; i < countof(links); i++) {
            vlink(os, ptpath(a, links[i].from), ptpath(a, links[i].to));
        }
        Str tree = "[{\"name\":\"deep\",\"type\":\"dir\",\"size\":0},"
                   "{\"name\":\"empty\",\"type\":\"dir\",\"size\":0,\"link\":true},"
                   "{\"name\":\"file\",\"type\":\"file\",\"size\":4,\"link\":true},"
                   "{\"name\":\"keep\",\"type\":\"dir\",\"size\":0,\"link\":true},"
                   "{\"name\":\"none\",\"type\":\"link\",\"size\":0,\"link\":true},"
                   "{\"name\":\"out\",\"type\":\"dir\",\"size\":0,\"link\":true},"
                   "{\"name\":\"passwd\",\"type\":\"file\",\"size\":6,\"link\":true}]";
        static struct { Str cmd; Str want; } linkops[] = {
            {"list tree",             {}},
            {"read tree/file",        "read -> 4: keep"},
            {"read tree/keep/f.txt",  "read -> 4: keep"},
            {"read tree/passwd",      "read -> -4: "},
            {"stat tree/none",        "stat -> -2"},
            {"remove tree",           "remove -> -1"},
            {"remove tree/deep/back", "remove -> 0"},
            {"remove tree/deep",      "remove -> 0"},
            {"remove tree/empty",     "remove -> 0"},
            {"remove tree/file",      "remove -> 0"},
            {"remove tree/keep",      "remove -> 0"},
            {"remove tree/none",      "remove -> 0"},
            {"remove tree/none",      "remove -> -2"},
            {"remove tree/out/passwd", "remove -> -4"},
            {"remove tree/out",       "remove -> 0"},
            {"remove tree/passwd",    "remove -> 0"},
            {"list tree",             "list -> 2: []"},
            {"remove tree",           "remove -> 0"},
            {"list keep",             "list -> 80: [{\"name\":\"empty\",\"type\":\"dir\","
                                      "\"size\":0},{\"name\":\"f.txt\",\"type\":\"file\","
                                      "\"size\":4}]"},
            {"remove up/x",           "remove -> -4"},  // its own folder, by a link
            {"remove up/x/keep/f.txt", "remove -> 0"},
            {"remove up",             "remove -> 0"},
        };
        for (iz i = 0; i < countof(linkops); i++) {
            Str want = linkops[i].want;
            if (!want.len) {
                Str len = istr(a, tree.len);
                want = concat(a, concat(a, "list -> ", len), concat(a, ": ", tree));
            }
            Str cmd = linkops[i].cmd;
            expect(t, concat(a, "fs.link.", cmd), ptfs(p, a, x, cmd), want);
        }
        expect(t, "fs.link.outside", os_read(os, a, ptpath(a, "/etc/passwd"), 1<<20).data,
               "secret");

        Str grant[] = {ptpath(a, "/r")};
        p->conf.read = {grant, 1, 1};
        expect(t, "fs.grant.read", ptfs(p, a, x, "read /r/f.txt"), "read -> 7: granted");
        expect(t, "fs.grant.write", ptfs(p, a, x, "write /r/f.txt x"), "write -> -4");
        expect(t, "fs.grant.remove", ptfs(p, a, x, "remove /r/f.txt"), "remove -> -4");
        expect(t, "fs.grant.root", ptfs(p, a, x, "remove /r"), "remove -> -4");
        expect(t, "fs.grant.kept", os_read(os, a, ptpath(a, "/r/f.txt"), 1<<20).data,
               "granted");
        expect(t, "fs.folder", ptstatus(a, p, "/folder"),
               concat(a, concat(a, "\"", ptpath(a, "/p/x")), "\""));
        expect(t, "fs.reads", ptstatus(a, p, "/read"),
               concat(a, concat(a, "[\"", ptpath(a, "/r")), "\"]"));
        plugfree(p);
    }

    // Records: the kinds it takes, queued, and delivered one a step after
    // the judgments waiting; past the limits, dropped, the count going
    // with the next one; and those waiting moved to a successor
    {
        Os     *os = newos(a, 4<<20);
        PlugFs *fs = alloc<PlugFs>(a);
        fs->os   = os;
        fs->perm = a;
        os_mkdirs(os, x, ptpath(a, "/p/x"));
        Plugin *p    = ptload(os, x, ptplug,
                              "{\"mode\":\"records\"}");
        PtSeen  seen = {a};
        p->fs = fs;
        expect(t, "rec.durable", istr(a, plugtakesrec(p, EV_TOOLSTART)), "1");
        expect(t, "rec.live", istr(a, plugtakesrec(p, EV_DELTA)), "0");
        plugrecord(p, EV_TOOLSTART, "{\"sid\":\"s1\",\"seq\":1,\"ev\":\"tool.start\"}\n");
        plugrecord(p, EV_DELTA, "{\"sid\":\"s1\",\"ev\":\"delta\"}\n");
        plugrecord(p, EV_TOOLEND, "{\"sid\":\"s1\",\"seq\":2,\"ev\":\"tool.end\"}");
        expect(t, "rec.queued", istr(a, p->rcount), "2");
        expect(t, "rec.due", istr(a, plugdue(p)), "0");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        plugstep(p, x, os_ticks(os), ptdone, &seen);
        expect(t, "rec.judgedfirst", istr(a, seen.n), "1");
        expect(t, "rec.waiting", istr(a, p->rcount), "2");
        i32 steps = ptrun(p, x, &seen);
        expect(t, "rec.steps", istr(a, steps), "4");  // a record, then its file
        expect(t, "rec.delivered", istr(a, p->recsgot), "2");
        expect(t, "rec.file", os_read(os, a, ptpath(a, "/p/x/records.jsonl"), 1<<20).data,
               "{\"sid\":\"s1\",\"seq\":1,\"ev\":\"tool.start\"}\n"
               "{\"sid\":\"s1\",\"seq\":2,\"ev\":\"tool.end\"}\n");
        expect(t, "rec.logged", ptlogged(a, p, "testplug: record tool.end dropped 0 appended 0"),
               "1");
        expect(t, "rec.status", ptstatus(a, p, "/records"),
               "{\"delivered\":2,\"failed\":0,\"dropped\":0,\"queued\":0}");
        plugfree(p);

        // Past PLUG_RECORDS waiting, dropped
        p = ptload(os, x, ptplug, "{\"mode\":\"pass\"}");
        p->fs = fs;
        ptrun(p, x, &seen);
        for (i32 i = 0; i < PLUG_RECORDS+5; i++) {
            plugrecord(p, EV_NOTE, "{\"ev\":\"note\"}");
        }
        expect(t, "rec.full", istr(a, p->rcount), istr(a, PLUG_RECORDS));
        expect(t, "rec.dropped", istr(a, p->recsdropped), "5");
        steps = ptrun(p, x, &seen, 2*PLUG_RECORDS);
        expect(t, "rec.drained", istr(a, steps), istr(a, PLUG_RECORDS));
        plugrecord(p, EV_NOTE, "{\"ev\":\"note\"}");
        plugrecinput(&p->slots[0]);
        expect(t, "rec.count", p->slots[0].input, "{\"record\":{\"ev\":\"note\"},\"dropped\":5}");

        // Past the ring's bytes, dropped; its end never splits a record
        Str big[3] = {};
        for (i32 i = 0; i < 3; i++) {
            big[i] = {alloc<u8>(a, 3<<20), 3<<20};
            for (iz k = 0; k < big[i].len; k++) {
                big[i][k] = (u8)('a' + i);
            }
        }
        plugrecord(p, EV_NOTE, big[0]);
        plugrecord(p, EV_NOTE, big[1]);
        plugrecord(p, EV_NOTE, big[2]);
        expect(t, "rec.bytes", istr(a, p->rcount), "2");
        expect(t, "rec.bytes.dropped", istr(a, p->recsdropped), "6");
        plugrecinput(&p->slots[0]);
        expect(t, "rec.first", p->slots[0].input, concat(a, concat(a, "{\"record\":", big[0]),
                                                 ",\"dropped\":0}"));
        plugrecord(p, EV_NOTE, big[2]);
        expect(t, "rec.wrapped", istr(a, p->rcount), "2");
        plugrecinput(&p->slots[0]);
        expect(t, "rec.second", p->slots[0].input, concat(a, concat(a, "{\"record\":", big[1]),
                                                  ",\"dropped\":0}"));
        plugrecinput(&p->slots[0]);
        expect(t, "rec.third", p->slots[0].input, concat(a, concat(a, "{\"record\":", big[2]),
                                                 ",\"dropped\":1}"));

        // A successor takes those waiting, with the counts
        plugrecord(p, EV_NOTE, "{\"ev\":\"note\",\"n\":1}");
        plugrecord(p, EV_DELTA, "{\"ev\":\"delta\"}");
        plugrecord(p, EV_NOTE, "{\"ev\":\"note\",\"n\":2}");
        i64      got  = p->recsgot;
        PlugConf c    = p->conf;
        Plugin  *q    = p;
        c.logpath = "/p/x.log";
        c.config  = "{\"mode\":\"allow\"}";
        plugtry(p, x, &c);
        for (i32 i = 0; i<1000 && q==p; i++) {
            if (plugsuccdue(p) >= 0) {
                q = plugsucceed(p, x, os_ticks(os), ptdone, &seen);
            }
        }
        expect(t, "rec.succ", istr(a, q!=p), "1");
        expect(t, "rec.succ.queued", istr(a, q->rcount), "2");
        expect(t, "rec.succ.got", istr(a, q->recsgot), istr(a, got));
        expect(t, "rec.succ.dropped", istr(a, q->recsdropped), "6");
        plugrecinput(&q->slots[0]);
        expect(t, "rec.succ.first", q->slots[0].input,
               "{\"record\":{\"ev\":\"note\",\"n\":1},\"dropped\":0}");
        plugfree(q);
    }

    // Codecs: encode's request and body, decode's reply, with no waiting,
    // counted apart from judgments; forgotten, a job ends unanswered
    {
        Os     *os   = ptos;
        Str     wasm = ptplug;
        Plugin *p    = ptload(os, x, wasm, "{\"mode\":\"searchsleep\"}");
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        expect(t, "codec.has", istr(a, p->hassearch), "1");
        expect(t, "codec.kinds", ptstatus(a, p, "/searches"), "[\"testsearch\"]");
        Str enc = "{\"kind\":\"testsearch\",\"url\":\"https://search.test.example/\","
                  "\"query\":\"a \\\"b\\\"\",\"max\":5}";
        plugsubmit(p, PJ_SEARCHENC, enc, 0, "web", 9);
        ptrun(p, x, &seen);
        expect(t, "codec.enc.code", istr(a, seen.code), "0");
        expect(t, "codec.enc.why", istr(a, seen.why.len), "0");
        expect(t, "codec.enc.reply", seen.reply,
               "{\"method\": \"POST\", \"url\": \"https://search.test.example/search?"
               "key={{key}}\", \"headers\": {\"content-type\": \"application/json\", "
               "\"x-test-key\": \"{{key}}\"}}");
        expect(t, "codec.enc.body", seen.body, "{\"query\": \"a \\\"b\\\"\", \"max\": 5}");
        expect(t, "codec.enc.serial", istr(a, seen.serial), "9");
        expect(t, "codec.nowait", ptlogged(a, p, "testplug: encode sleep returned -11"), "1");

        Str hits = "{\"hits\":[{\"url\":\"https://a.example/\"}]}";
        plugsubmit(p, PJ_SEARCHDEC, "{\"kind\":\"testsearch\",\"status\":200}", 0,
                   "web", 10, hits);
        ptrun(p, x, &seen);
        expect(t, "codec.dec.reply", seen.reply, hits);
        expect(t, "codec.dec.body", istr(a, seen.body.len), "0");
        expect(t, "codec.dec.logged", ptlogged(a, p, concat(a, "testplug: decoded bytes ",
                                                            istr(a, hits.len))), "1");
        expect(t, "codec.counts", ptstatus(a, p, "/codec"), "{\"calls\":2,\"failed\":0}");
        expect(t, "codec.judged", ptstatus(a, p, "/judged"), "0");
        expect(t, "codec.ran", ptstatus(a, p, "/ran"), "2");

        i32 n = seen.n;
        plugsubmit(p, PJ_SEARCHENC, enc, 0, "web", 11);
        plugforget(p, "web", 11);
        ptrun(p, x, &seen);
        expect(t, "codec.forgot", istr(a, seen.n - n), "0");
        plugfree(p);

        p = ptload(os, x, wasm, "{\"mode\":\"searchdecline\"}");
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_SEARCHENC, enc, 0, "web", 12);
        ptrun(p, x, &seen);
        expect(t, "codec.decline.code", istr(a, seen.code), "1");
        expect(t, "codec.decline.reply", seen.reply, "testplug declines the search");
        expect(t, "codec.decline.counts", ptstatus(a, p, "/codec"),
               "{\"calls\":1,\"failed\":1}");
        plugfree(p);

        p = ptload(os, x, wasm, "{\"mode\":\"searchtrap\"}");
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_SEARCHDEC, "{\"kind\":\"testsearch\",\"status\":200}", 0,
                   "web", 13, hits);
        ptrun(p, x, &seen);
        expect(t, "codec.trap.why", istr(a, startswith(seen.why, "it trapped")), "1");
        expect(t, "codec.trap.state", istr(a, p->state), istr(a, PLUGIN_ON));
        plugfree(p);

        // A plugin without codecs: its jobs fail at once, and no codec counts
        p = ptload(os, x, {pt_nogrep, countof(pt_nogrep)}, "{}");
        ptrun(p, x, &seen);
        expect(t, "codec.none.has", istr(a, p->hassearch), "0");
        expect(t, "codec.none.status", ptstatus(a, p, "/codec"), "null");
        plugsubmit(p, PJ_SEARCHENC, enc, 0, "web", 14);
        ptrun(p, x, &seen);
        expect(t, "codec.none.why", seen.why, "it exports no prospero_search_encode");
        plugfree(p);
    }

    // brave: its request checks out, and its decode reads a large
    // response's hits within the default fuel
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, {pt_brave, countof(pt_brave)}, "{}");
        PtSeen  seen = {a};
        ptrun(p, x, &seen);
        expect(t, "brave.kinds", ptstatus(a, p, "/searches"), "[\"brave\"]");
        plugsubmit(p, PJ_SEARCHENC,
                   "{\"kind\":\"brave\",\"url\":\"https://api.search.brave.com\","
                   "\"query\":\"zig arenas & more\",\"max\":50}", 0, "web", 1);
        ptrun(p, x, &seen);
        Str        key[] = {"key"};
        WebPlugReq q = webcodecreq(a, x, seen.reply, seen.body,
                                    "https://api.search.brave.com", {key, 1, 1});
        expect(t, "brave.req.err", webshow(q.err), "(null)");
        expect(t, "brave.req.url", q.url, "https://api.search.brave.com/res/v1/web/search"
               "?q=zig%20arenas%20%26%20more&count=20");
        expect(t, "brave.req.headers", q.headers,
               "accept: application/json\r\nx-subscription-token: {{key}}\r\n");
        expect(t, "brave.req.uses", istr(a, q.uses), "1");

        // Twenty results of 9 KB each, and 50 KB of other members
        Buf b(&x, 1<<18);
        print(&b, "{\"type\":\"search\",\"videos\":{\"pad\":\"");
        for (i32 i = 0; i < 50000; i++) {
            putbyte(&b, 'v');
        }
        print(&b, "\"},\"web\":{\"type\":\"search\",\"results\":[");
        for (i32 i = 0; i < 20; i++) {
            print(&b, i ? Str(",{\"title\":\"<strong>Hit</strong> ") : Str("{\"title\":\"<strong>Hit</strong> "));
            print(&b, (i64)i);
            print(&b, "\",\"url\":\"https://h");
            print(&b, (i64)i);
            print(&b, ".example/\",\"page_age\":\"2026-01-02T00:00:00\",\"description\":\"");
            for (i32 k = 0; k < 9000; k++) {
                putbyte(&b, (u8)"abc <b>x</b> "[k%13]);
            }
            print(&b, "\"}");
        }
        print(&b, ",{\"title\":\"no url\"}]}}");
        Str big = finish(&b);
        i64 fuel = p->ranfuel;
        plugsubmit(p, PJ_SEARCHDEC, "{\"kind\":\"brave\",\"status\":200}", 0, "web", 2, big);
        ptrun(p, x, &seen);
        fuel = p->ranfuel - fuel;
        expect(t, "brave.dec.why", seen.why, "");
        expect(t, "brave.dec.bytes", istr(a, big.len > 200000), "1");
        expect(t, "brave.dec.fuel", istr(a, fuel < 6000000), "1");  // 5.2 M, of 10 M by default
        WebHits h = webcodechits(a, seen.reply, 20);
        expect(t, "brave.dec.err", webshow(h.err), "(null)");
        expect(t, "brave.dec.hits", istr(a, h.hits.len), "20");
        expect(t, "brave.dec.first", concat(a, concat(a, h.hits[0].title, "|"), h.hits[0].url),
               "Hit 0|https://h0.example/");
        expect(t, "brave.dec.date", h.hits[19].date, "2026-01-02T00:00:00");
        expect(t, "brave.dec.excerpt", istr(a, startswith(h.hits[0].excerpt, "abc x abc x")), "1");

        // Given max, as Prospero gives [web] results, it stops there
        fuel = p->ranfuel;
        plugsubmit(p, PJ_SEARCHDEC, "{\"kind\":\"brave\",\"status\":200,\"max\":3}",
                   0, "web", 3, big);
        ptrun(p, x, &seen);
        fuel = p->ranfuel - fuel;
        h = webcodechits(a, seen.reply, 20);
        expect(t, "brave.max.hits", istr(a, h.hits.len), "3");
        expect(t, "brave.max.fuel", istr(a, fuel < 1500000), "1");
        plugfree(p);
    }
}

// Whether a region is still reserved.
static b32 ptreserved(Region *r)
{
    for (Region *e = regions.head; e; e = e->next) {
        if (e == r) {
            return 1;
        }
    }
    return 0;
}

// The address space reserved now, in MiB, rounded up.
static i64 ptspace()
{
    i64 n = 0;
    for (Region *e = regions.head; e; e = e->next) {
        n += e->cap;
    }
    return (n + (1<<20)-1) >> 20;
}

// The address space plugins take, which a 32-bit engine has 2 GiB of for
// everything, and what doesn't fit, which fails a call at most: none of
// it may end the engine.
static void testplugroom(Test *t)
{
    Arena  perm = t->perm;  // none of it kept past these tests
    Arena *a    = &perm;
    Arena  x    = carve(a, 8<<20);

    // One that's off takes its own arena, one loaded an instance as well,
    // and one more for a worker, each its memory and its work region
    {
        Os     *os   = newos(a, 1<<20);
        i64     was  = ptspace();
        i64     each = (PLUG_WORK + PLUG_MEMORY) >> 20;
        PlugNet net  = {};
        Plugin *p    = plugnew(os, "x");
        expect(t, "room.off", istr(a, ptspace() - was), istr(a, PLUG_PERM>>20));
        plugfree(p);
        expect(t, "room.freed", istr(a, ptspace() - was), "0");
        p = pttool(os, a, x, &net, "", "t");
        PtSeen seen = {a};
        ptrunnet(p, x, &seen, &net);
        i64 one = ptspace() - was;
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        i64 two = ptspace() - was;
        i64 min = (PLUG_PERM>>20) + each;
        expect(t, "room.one", istr(a, one>=min && one<min+8), "1");
        expect(t, "room.worker", istr(a, two>=one+each && two<one+each+4), "1");
        expect(t, "room.narrow", istr(a, sizeof(void *)==8 || two<=256), "1");
        plugunload(p, x, ptdone, &seen);
        expect(t, "room.unloaded", istr(a, ptspace() - was), istr(a, PLUG_PERM>>20));

        // Calls waiting or running as it goes, each in a region
        p->state = PLUGIN_ON;
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "shell", "{}", "/w"), 0, "s1", 2);
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 3);
        plugfree(p);
        expect(t, "room.waiting", istr(a, ptspace() - was), "0");
    }

    // Why a call isn't taken
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", "t");
        Str     huge = {(u8 *)a->beg, PLUG_WORK/2 + 1};  // never read
        i32     took = 0;
        expect(t, "refuse.input", plugsubmit(p, PJ_TOOL, huge, 0, "s1", 1),
               "can't take a call with this much input");
        os->failreserve = 1;
        expect(t, "refuse.memory", plugsubmit(p, PJ_JUDGE, "{}", 0, "s1", 1),
               "has no memory left for another call");
        os->failreserve = 0;
        for (; took<2*PLUG_JOBSMAX && !plugsubmit(p, PJ_JUDGE, "{}", 0, "s1", 1).len; took++) {}
        expect(t, "refuse.many", istr(a, took), istr(a, PLUG_JOBSMAX));
        expect(t, "refuse.many.why", plugsubmit(p, PJ_JUDGE, "{}", 0, "s1", 1),
               "has too many calls waiting");
        plugfree(p);
    }

    // No room for a worker, or for its memory: its call fails, saying so,
    // and the next, with room again, is answered
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", "t");
        PtSeen  seen = {a};
        ptrunnet(p, x, &seen, &net);
        Str echo   = pttoolin(a, "tt_echo", "{}");
        Str want[] = {
            "a worker failed to start: there isn't the memory for an instance",
            "a worker failed to start: there isn't the memory for an instance",
            concat(a, concat(a, "a worker's start function failed: Prospero has no room left "
                                "for a memory that may grow to ", istr(a, PLUG_MEMORY>>20)),
                   " MB ([plugin] memory)"),
        };
        for (i32 i = 0; i < countof(want); i++) {
            seen = {a};
            plugsubmit(p, PJ_TOOL, echo, 0, "s1", 1);
            os->failreserve = 1;
            os->reserves    = i;
            ptrunnet(p, x, &seen, &net);
            os->failreserve = 0;
            expect(t, "noroom.why", seen.why, want[i]);
            expect(t, "noroom.on", istr(a, p->state), istr(a, PLUGIN_ON));
        }
        seen = {a};
        plugsubmit(p, PJ_TOOL, echo, 0, "s1", 2);
        ptrunnet(p, x, &seen, &net);
        expect(t, "noroom.after", seen.reply, "tt_echo worker: {}");

        // Nor for a new module or settings: it goes on with those it has
        PlugConf c = p->conf;
        os->failreserve = 1;
        plugtry(p, x, &c);
        os->failreserve = 0;
        expect(t, "notry.problem", p->problem,
               "there isn't the memory to load its new module or settings; still running "
               "the previous ones");
        expect(t, "notry.succ", istr(a, plugsuccdue(p)), "-1");
        seen = {a};
        plugsubmit(p, PJ_TOOL, echo, 0, "s1", 3);
        ptrunnet(p, x, &seen, &net);
        expect(t, "notry.on", seen.reply, "tt_echo worker: {}");
        plugfree(p);
    }

    // A reply's body set again and again, each longer: one buffer, as
    // together they are more than a work region holds
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", "t");
        PtSeen  seen = {a};
        i64     n    = PLUG_WORK >> 23;
        Str     args = concat(a, concat(a, "{\"n\":", istr(a, n)),
                              concat(a, concat(a, ",\"step\":", istr(a, PLUG_BODYMAX/n)), "}"));
        p->conf.fuel = 1000000000;
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_body", args), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "body.reply", seen.reply, "tt_body: 0");
        expect(t, "body.len", istr(a, seen.body.len), istr(a, PLUG_BODYMAX/n*n));
        plugfree(p);
    }

    // What an import is asked for that the work region hasn't room for:
    // a body, a request, and a field of the input
    {
        Os     *os   = newos(a, 1<<20);
        PlugNet net  = {};
        Plugin *p    = pttool(os, a, x, &net, "", "t");
        PtSeen  seen = {a};
        p->slots[1].workregion = os_reserve(os, 2<<20);
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_body", "{\"n\":2,\"step\":1500000}"), 0, "s1", 1);
        ptrunnet(p, x, &seen, &net);
        expect(t, "small.body", concat(a, concat(a, seen.reply, "|"), istr(a, seen.body.len)),
               concat(a, concat(a, "tt_body: ", istr(a, PLUG_ELIMIT)), "|1500000"));
        seen = {a};
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_fetch", "{\"url\":\"https://api.example.com/\"}"),
                   0, "s1", 2);
        ptrunnet(p, x, &seen, &net);
        expect(t, "small.http", seen.reply, concat(a, "error ", istr(a, PLUG_ELIMIT)));
        expect(t, "small.http.logged", ptlogged(a, p, "http_open refused a request: this machine "
               "hasn't the memory for one so large"), "1");

        // Escaped, so decoded: 700 KB of it, given twice (args and input)
        Buf b(a, 1<<20);
        print(&b, "{\"text\":\"");
        for (i32 i = 0; i < 350000; i++) {
            print(&b, "\\n");
        }
        print(&b, "\"}");
        seen = {a};
        plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", finish(&b)), 0, "s1", 3);
        ptrunnet(p, x, &seen, &net);
        expect(t, "small.json", seen.reply, "tt_echo worker: ");
        expect(t, "small.on", istr(a, p->slots[1].inst!=0), "1");
        plugfree(p);

        // A request that has room until its secret is put in
        Str token = {alloc<u8>(a, 200000), 200000};
        for (iz i = 0; i < token.len; i++) {
            token[i] = 'k';
        }
        p = pttool(os, a, x, &net, "", token);
        p->slots[1].workregion = os_reserve(os, 4<<20);
        Str args = "{\"url\":\"https://api.example.com/\",\"header\":\"{{token}}\"}";
        expect(t, "small.secret", ptfetch(p, a, x, &net, args, 4),
               concat(a, "error ", istr(a, PLUG_ELIMIT)));
        expect(t, "small.secret.logged", ptlogged(a, p, "http_open refused a request that is "
               "too large with its secrets"), "1");
        plugfree(p);
    }
}

// A Wasm GC plugin (tests/plugins/gcbytes.wat), whose imports take its
// bytes as GC arrays of mutable i8, beside an i32 where it has one; its
// heap in a reservation of its own, committed as it grows, which a
// plugin without GC never makes.
static void testgcplug(Test *t)
{
    Arena    perm = t->perm;
    Arena   *a   = &perm;
    Arena    x   = carve(a, 4<<20);
    Os      *os  = newos(a, 1<<20);
    PlugNet  net = {};
    Plugin  *p   = pttool(os, a, x, &net, "", "t", {pt_gcbytes, countof(pt_gcbytes)});
    PtSeen   seen = {a};
    p->conf.memory = 256 << 20;  // gc.heap fills 64 MiB of it
    expect(t, "gc.loaded", p->problem, "");
    expect(t, "gc.typed", istr(a, p->typed), "1");
    expect(t, "gc.region", istr(a, p->storebytes < 4<<20), "1");  // no heap

    struct { Str name, args, reply, why; } cases[] = {
        {"gc.heap",  "{\"mode\":\"heap\"}",  "heap ok",  ""},
        {"gc.short", "{\"mode\":\"short\"}", "short ok", ""},
        {"gc.raw",   "{\"mode\":\"raw\",\"x\":[1, 2]}", "[1, 2]", ""},
        {"gc.null",  "{\"mode\":\"null\"}",  "", "it trapped: prospero: a null array"},
        {"gc.past",  "{\"mode\":\"past\"}",  "",
         "it trapped: prospero: a length past its array's end"},
    };
    i32     serial = 1;
    Region *worker = 0;
    Str     echo   = pttoolin(a, "gc", "{\"mode\":\"echo\"}");
    plugsubmit(p, PJ_TOOL, echo, 0, "s1", serial++);
    ptrunnet(p, x, &seen, &net);
    expect(t, "gc.echo", seen.reply, echo);
    PlugInst *in = p->slots[1].inst;
    expect(t, "gc.small", istr(a, in && in->cage && in->cage->committed<1<<20), "1");
    for (iz i = 0; i < countof(cases); i++) {
        seen = {a};
        plugsubmit(p, PJ_TOOL, pttoolin(a, "gc", cases[i].args), 0, "s1", serial++);
        ptrunnet(p, x, &seen, &net);
        expect(t, cases[i].name, concat(a, concat(a, seen.reply, "|"), seen.why),
               concat(a, concat(a, cases[i].reply, "|"), cases[i].why));
        if (i == 0) {
            in = p->slots[1].inst;
            expect(t, "gc.cage", istr(a, in && in->cage && in->cage->committed>=64<<20), "1");
        } else if (i == 2) {
            in     = p->slots[1].inst;
            worker = in ? in->cage : 0;  // the null case's trap discards it
        } else if (i == 3) {
            expect(t, "gc.trapfree", concat(a, istr(a, p->slots[1].inst!=0), istr(a,
                   worker && ptreserved(worker))), "00");
        }
    }
    Region *cages[PLUG_SLOTS] = {};
    i32     ncages = 0;
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        if (p->slots[i].inst && p->slots[i].inst->cage) {
            cages[ncages++] = p->slots[i].inst->cage;
        }
    }
    plugfree(p);
    i32 kept = 0;
    for (i32 i = 0; i < ncages; i++) {
        kept += ptreserved(cages[i]);
    }
    expect(t, "gc.released", concat(a, concat(a, istr(a, ncages), "|"), istr(a, kept)),
           "1|0");  // the main instance's

    // [plugin] memory caps the heap as it does each memory
    seen = {a};
    p = pttool(os, a, x, &net, "", "t", {pt_gcbytes, countof(pt_gcbytes)});
    p->conf.memory = 16 << 20;
    plugsubmit(p, PJ_TOOL, pttoolin(a, "gc", "{\"mode\":\"heap\"}"), 0, "s1", 1);
    ptrunnet(p, x, &seen, &net);
    expect(t, "gc.capped", seen.why, "it ran out of memory: out of memory");
    plugfree(p);

    // Only an array of mutable i8 passes bytes: Prospero writes them, and
    // a string of UTF-16 isn't bytes
    Str gcwhy = "it imports prospero.reply with the wrong type: its bytes may pass as "
                "GC arrays, but only of mutable i8, (array (mut i8)), and its sizes "
                "are still i32";
    Plugin *q = ptload(os, x, {pt_gcimm, countof(pt_gcimm)}, "{}");
    expect(t, "gc.immutable", q->problem, gcwhy);
    plugfree(q);
    q = ptload(os, x, {pt_gci16, countof(pt_gci16)}, "{}");
    expect(t, "gc.i16", q->problem, gcwhy);
    plugfree(q);

    // A plugin without GC types reserves no heap
    seen = {a};
    p = pttool(os, a, x, &net, "", "t");
    plugsubmit(p, PJ_TOOL, pttoolin(a, "tt_echo", "{}"), 0, "s1", 1);
    ptrunnet(p, x, &seen, &net);
    expect(t, "nogc.typed", istr(a, p->typed), "0");
    expect(t, "nogc.cage", istr(a, p->slots[1].inst && !p->slots[1].inst->cage), "1");
    plugfree(p);

    // Nor does one whose imports' types, in a rec group or not final,
    // only swashm_importtype makes, which then link
    seen = {a};
    p = pttool(os, a, x, &net, "", "t", {pt_recimport, countof(pt_recimport)});
    expect(t, "rec.loaded", p->problem, "");
    expect(t, "rec.typed", istr(a, p->typed), "1");
    plugsubmit(p, PJ_TOOL, pttoolin(a, "t", "{}"), 0, "s1", 1);
    ptrunnet(p, x, &seen, &net);
    expect(t, "rec.reply", seen.reply, "rec ok");
    expect(t, "rec.cage", istr(a, p->slots[1].inst && !p->slots[1].inst->cage), "1");
    plugfree(p);
}

// The frames in its log, as "NAME, FILE:LINE", less each one's function
// and place, innermost first.
static Str pttrace(Arena *a, Plugin *p)
{
    Buf b(a, 256);
    for (i64 s = 1; s <= p->seq; s++) {
        PlugLine *l    = &p->lines[s % PLUG_LINES];
        Str       line = {l->text, l->len};
        iz        end  = find(line, " (function ");
        if (startswith(line, "  at ") && end>=5) {
            print(&b, b.len ? Str(" < ") : Str(""));
            print(&b, takehead(cuthead(line, 5), end-5));
        }
    }
    return finish(&b);
}

static void ptleb(Buf *b, iz v)
{
    for (; v > 127; v >>= 7) {
        putbyte(b, (u8)(v | 128));
    }
    putbyte(b, (u8)v);
}

// A module with a name for one function in place of all its names.
static Str ptrename(Arena *a, Str wasm, iz func, Str name)
{
    Buf r(a, wasm.len + name.len + 64);
    print(&r, takehead(wasm, 8));
    for (DwCur c = {wasm, 8}; c.at < wasm.len;) {
        iz    beg  = c.at;
        u64   id   = dwint(&c, 1);
        DwCur sect = {dwbytes(&c, dwuleb(&c))};
        if (id || dwbytes(&sect, dwuleb(&sect))!="name") {
            print(&r, cuthead(takehead(wasm, c.at), beg));
        }
    }
    Buf one(a, name.len + 16);
    ptleb(&one, 1);
    ptleb(&one, func);
    ptleb(&one, name.len);
    print(&one, name);
    Str map = finish(&one);
    Buf sect(a, map.len + 16);
    print(&sect, "\4name\1");
    ptleb(&sect, map.len);
    print(&sect, map);
    putbyte(&r, 0);
    ptleb(&r, sect.len);
    print(&r, finish(&sect));
    return finish(&r);
}

static i64 ptregions()  // reserved now
{
    i64 n = 0;
    for (Region *e = regions.head; e; e = e->next) {
        n++;
    }
    return n;
}

// A judgment's failure in a module with line info, and what its trace
// says without any
static void testplugtraces(Test *t)
{
    Arena  perm = t->perm;
    Arena *a    = &perm;
    Arena  x    = carve(a, 2<<20);
    Os    *os   = newos(a, 1<<20);

    struct { Str name; Str wasm; b32 opt; } mods[] = {
        {"trace.lines",    {li_lines,    countof(li_lines)},    0},
        {"trace.lines64",  {li_lines64,  countof(li_lines64)},  0},
        {"trace.lineso",   {li_lineso,   countof(li_lineso)},   1},
        {"trace.lineso64", {li_lineso64, countof(li_lineso64)}, 1},
    };
    Buf b(a, 256);
    print(&b, "die, lines.h:");
    print(&b, liline(x, 1, "trap"));
    print(&b, " < down, lines.c:");
    print(&b, liline(x, 0, "die"));
    for (i32 i = 0; i < 2; i++) {
        print(&b, " < down, lines.c:");
        print(&b, liline(x, 0, "down"));
    }
    Str last = concat(a, " < prospero_on_tool_call, lines.c:", istr(a, liline(x, 0, "call")));
    print(&b, last);
    Str deep = finish(&b);
    Str opt  = concat(a, concat(a, "down, lines.h:", istr(a, liline(x, 1, "trap"))), last);
    Str far  = concat(a, "prospero_on_tool_call, lines.c:", istr(a, liline(x, 0, "long")));
    u8  pad[400];
    __builtin_memset(pad, 'x', sizeof(pad));
    Str big = concat(a, concat(a, "{\"a\":\"", Str{pad, sizeof(pad)}), "\"}");
    for (iz i = 0; i < countof(mods); i++) {
        for (i32 k = 0; k < 2; k++) {
            Plugin *p    = ptload(os, x, mods[i].wasm, "{}");
            PtSeen  seen = {a};
            plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", k ? big : Str("{}"), "/w"), 0, "s1", 1);
            ptrun(p, x, &seen);
            expect(t, concat(a, mods[i].name, k ? Str(".far") : Str("")), pttrace(a, p),
                   mods[i].opt ? (k ? Str("prospero_on_tool_call, no line") : opt)
                               : (k ? far : deep));
            expect(t, concat(a, mods[i].name, ".reason"), ptlogged(a, p, "no source lines"), "0");
            plugfree(p);
        }
    }

    // Loaded again, its lines are read again, and nothing is left behind
    i64 was = ptregions();
    {
        Plugin *p    = ptload(os, x, mods[0].wasm, "{}");
        PtSeen  seen = {a};
        for (i32 i = 0; i < 2; i++) {
            if (i) {
                plugload(p, x);
            }
            plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
            ptrun(p, x, &seen);
        }
        expect(t, "trace.again", pttrace(a, p), concat(a, concat(a, deep, " < "), deep));
        plugfree(p);
    }
    expect(t, "trace.regions", istr(a, ptregions()-was), "0");

    // Where a frame is: the byte named is the trap's, unreachable
    Str       wasm = mods[0].wasm;
    Plugin   *p    = ptload(os, x, wasm, "{}");
    PtSeen    seen = {a};
    plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
    ptrun(p, x, &seen);
    i64 off = 0;
    for (i64 s = 1; s<=p->seq && !off; s++) {
        PlugLine *l  = &p->lines[s % PLUG_LINES];
        iz        at = find(Str{l->text, l->len}, ", byte 0x");
        Str       h  = at<0 ? Str{} : Str{l->text+at+9, l->len-at-9};
        for (iz i = 0; i<h.len && h[i]!=')'; i++) {
            off = off*16 + (h[i]<='9' ? h[i]-'0' : h[i]-'a'+10);
        }
    }
    LineRow *row = linerowat(&p->src, (iz)off);
    expect(t, "trace.byte", istr(a, row && row->line==liline(x, 1, "trap") && !wasm[(iz)off]), "1");

    // A name too long for its line leaves room for where it is, and takes
    // no more of a step's memory than that
    u8 *n = allocbytes(a, 300<<10);
    __builtin_memset(n, 'n', 300<<10);
    iz func = 0;
    for (i64 s = 1; s<=p->seq && !func; s++) {
        PlugLine *l  = &p->lines[s % PLUG_LINES];
        iz        at = find(Str{l->text, l->len}, "(function ");
        for (iz i = at+10; at>=0 && i<l->len && digit(l->text[i]); i++) {
            func = func*10 + l->text[i]-'0';
        }
    }
    plugfree(p);
    p = ptload(os, x, ptrename(a, wasm, func, {n, 300<<10}), "{}");
    plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
    Arena small = carve(a, 128<<10);
    ptrun(p, small, &seen);
    Str first = pttrace(a, p);
    first = takehead(first, find(first, " < "));
    expect(t, "trace.longname", takehead(first, PLUG_LINEMAX/2)==Str{n, PLUG_LINEMAX/2} ?
           cuthead(first, PLUG_LINEMAX/2) : first,
           concat(a, "..., lines.h:", istr(a, liline(x, 1, "trap"))));
    plugfree(p);

    // Without line info: why, once a load, however many failures
    p = ptload(os, x, ptplug, "{\"mode\":\"trap\"}");
    for (i32 i = 0; i < 2; i++) {
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
    }
    Str plain = "prospero_on_tool_call < prospero_on_tool_call";
    Str none  = "  no source lines: it has no line info, as built without -g or stripped";
    expect(t, "trace.plain", pttrace(a, p), plain);
    expect(t, "trace.plain.why", istr(a, ptcount(p, none)), "1");
    plugfree(p);

    // prospero_fini has one as any call does
    p = ptload(os, x, ptplug, "{\"mode\":\"finitrap\"}");
    ptrun(p, x, &seen);
    plugunload(p, x, ptdone, &seen);
    expect(t, "trace.fini", pttrace(a, p), "prospero_fini");
    expect(t, "trace.fini.why",
           istr(a, ptcount(p, "its prospero_fini failed: it trapped: unreachable")), "1");
    plugfree(p);

    // By a source map beside it, by the name it gives, or by its own;
    // here one with a function's number for its line
    u8  sect[] = "\0\x1b\x10sourceMappingURL\x09" "m/one.map";
    Str named  = concat(a, ptplug, Str{sect, sizeof(sect)-1});
    struct { Str name; Str wasm; Str map; Str why; } maps[] = {
        {"trace.map.named", named,  "/p/one.map",    ""},
        {"trace.map.own",   ptplug, "/p/x.wasm.map", ""},
        {"trace.map.both",  named,  "/p/x.wasm.map", ""},
        {"trace.map.gone",  named,  "/q/one.map",    "its source map isn't beside it"},
        {"trace.map.bad",   named,  "/p/one.map",    "its source map is damaged"},
        {"trace.map.late",  named,  "/p/one.map",    ""},
        {"trace.map.other", named,  "/p/one.map",    "its module's file has changed since it was "
                                                     "loaded, and so may have its source map"},
        {"trace.map.empty", named,  "/p/one.map",    "its source map can't be read"},
        {"trace.map.big",   named,  "/p/one.map",    "its source map is too large"},
    };
    for (iz i = 0; i < countof(maps); i++) {
        os = newos(a, 1<<20);
        p  = ptload(os, x, maps[i].wasm, "{\"mode\":\"trap\"}");
        Buf m(a, 4096);
        for (iz k = 0; k < p->funcs.len; k++) {
            printhex(&m, p->funcs[k].beg + 2, 8);
            print(&m, ":0:");
            print(&m, (i64)(p->nimports + k - 1));
            print(&m, ":0 ");
        }
        Str map  = i==7 ? Str("") : i==4 ? Str("{}")
                   : limap(a, "\"sources\":[\"src/plug.ts\"]", finish(&m));
        Str skip = {};
        if (i == 5) {
            // Put there after a first failure, which said why it has none
            plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
            ptrun(p, x, &seen);
            skip = concat(a, pttrace(a, p), " < ");
            expect(t, "trace.map.late.first",
                   istr(a, ptcount(p, "  no source lines: its source map isn't beside it")), "1");
        } else if (i == 6) {
            os_write(os, x, "/p/x.wasm", ptplug);  // a new build, and its map
        }
        os_write(os, x, maps[i].map, map);
        if (i == 0) {
            os_write(os, x, "/p/x.wasm.map", "{}");  // the named one goes first
        } else if (i == 8) {
            vfind(os, maps[i].map, 0)->data.len = LINE_MAPMAX + 1;  // not read
        }
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        Str why   = maps[i].why;
        Str trace = pttrace(a, p);
        trace = startswith(trace, skip) ? cuthead(trace, skip.len) : trace;
        Cut c     = cut(trace, ':');
        Str n     = concat(a, concat(a, "(function ", c.tail), ",");
        expect(t, maps[i].name, c.head,
               why.len ? Str("prospero_on_tool_call") : Str("prospero_on_tool_call, plug.ts"));
        expect(t, concat(a, maps[i].name, ".line"), ptlogged(a, p, n), why.len ? Str("0") : Str("1"));
        expect(t, concat(a, maps[i].name, ".why"),
               istr(a, ptcount(p, concat(a, "  no source lines: ", why))), why.len ? Str("1") : Str("0"));
        expect(t, concat(a, maps[i].name, ".reason"), ptlogged(a, p, "no source lines"),
               why.len || i==5 ? Str("1") : Str("0"));
        plugfree(p);
    }

    // A map in a data: URL, and one there whose source is null: a line of
    // no file's
    Buf             at(a, 4096);
    Slice<LineFunc> fs = linefuncs(a, ptplug, linewalk(ptplug));
    for (iz k = 0; k < fs.len; k++) {
        printhex(&at, fs[k].beg + 2, 8);
        print(&at, ":0:6:0 ");
    }
    Str places = finish(&at);
    for (i32 i = 0; i < 2; i++) {
        Str map = limap(a, i ? Str("\"sources\":[null]") : Str("\"sources\":[\"plug.ts\"]"), places);
        Str url = concat(a, "data:application/json;base64,", base64(a, map));
        Buf w(a, ptplug.len + url.len + 64);
        print(&w, ptplug);
        putbyte(&w, 0);
        ptleb(&w, 17 + 2 + url.len);
        print(&w, "\x10sourceMappingURL");
        putbyte(&w, (u8)((url.len & 0x7f) | 0x80));
        putbyte(&w, (u8)(url.len >> 7));
        print(&w, url);
        p = ptload(os, x, finish(&w), "{\"mode\":\"trap\"}");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, i ? Str("trace.data.null") : Str("trace.data"), pttrace(a, p),
               i ? Str("prospero_on_tool_call, no line") : Str("prospero_on_tool_call, plug.ts:7"));
        plugfree(p);
    }

    // A host function's frame has no place nor line, and past 16 frames
    // the rest are counted
    Str             dm = {pt_deep, countof(pt_deep)};
    Slice<LineFunc> df = linefuncs(a, dm, linewalk(dm));
    Buf             ds(a, 256);
    for (iz k = 0; k < df.len; k++) {
        printhex(&ds, df[k].beg + 1, 8);
        print(&ds, ":0:6:0 ");
    }
    os_write(os, x, "/p/x.wasm.map", limap(a, "\"sources\":[\"deep.ts\"]", finish(&ds)));
    for (i32 k = 0; k < 2; k++) {
        p = ptload(os, x, dm, "{}");
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", k ? big : Str("{}"), "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "trace.host", istr(a, ptcount(p, "  at (a host function)")), "1");
        expect(t, "trace.more", concat(a, ptlogged(a, p, "  and "), istr(a, ptcount(p, "  and 1 more"))),
               k ? Str("11") : Str("00"));
        plugfree(p);
    }

    // The scratch to compile in is by the largest function, wherever it
    // is: one of blocks in blocks needs it all
    Buf f(a, 1<<19);
    putbyte(&f, 0);
    for (i32 i = 0; i < 1<<17; i++) {
        print(&f, "\x02\x40");
    }
    for (i32 i = 0; i <= 1<<17; i++) {
        putbyte(&f, 0x0b);
    }
    Str fn = finish(&f);
    Buf w(a, 1<<19);
    print(&w, "\0asm\1\0\0\0" "\1\4\1\x60\0\0" "\3\4\3\0\0\0" "\x0a");
    ptleb(&w, 1 + 3 + 3 + fn.len + 3);
    print(&w, "\3" "\2\0\x0b");
    ptleb(&w, fn.len);
    print(&w, fn);
    print(&w, "\2\0\x0b");
    p = ptload(os, x, finish(&w), "{}");
    expect(t, "load.largest", p->problem, "");
    plugfree(p);
}

// Its log's lines, of parts of any length: cut, where they once exited
static void testpluglog(Test *t)
{
    Arena   perm = t->perm;
    Arena  *a    = &perm;
    Arena   x    = carve(a, 2<<20);
    Os     *os   = newos(a, 1<<20);
    Plugin *p    = ptload(os, x, ptplug, "{}");
    Str     many = {allocbytes(a, 5000), 5000};
    for (iz i = 0; i < many.len; i++) {
        many[i] = 'n';
    }
    pluglogf(p, PLOG_HOST, "a ", many, "b", "c");
    PlugLine *l = &p->lines[p->seq % PLUG_LINES];
    expect(t, "log.long", istr(a, l->len), istr(a, PLUG_LINEMAX));
    pluglogf(p, PLOG_HOST, takehead(many, PLUG_LINEMAX-3), "b", "cde", "f");
    l = &p->lines[p->seq % PLUG_LINES];
    expect(t, "log.last", cuthead(Str{l->text, l->len}, PLUG_LINEMAX-4), "nbcd");
    plugfree(p);
}


// Every test twice: with the test plugins built for wasm32, then for
// wasm64, whose pointers are i64; and every import, of either width;
// and a Wasm GC plugin's
static void test_plugin(Test *t)
{
    ptplug     = {pt_testplug, countof(pt_testplug)};
    pttoolmod  = {pt_testtool, countof(pt_testtool)};
    ptagentmod = {pt_testagent, countof(pt_testagent)};
    ptservemod = {pt_testserve, countof(pt_testserve)};
    ptnetmod   = {pt_testnet, countof(pt_testnet)};
    testplugpass(t);
    testplugroom(t);
    i32 failed = t->failed;
    ptplug     = {pt_testplug64, countof(pt_testplug64)};
    pttoolmod  = {pt_testtool64, countof(pt_testtool64)};
    ptagentmod = {pt_testagent64, countof(pt_testagent64)};
    ptservemod = {pt_testserve64, countof(pt_testserve64)};
    ptnetmod   = {pt_testnet64, countof(pt_testnet64)};
    testplugpass(t);
    testplugroom(t);
    if (t->failed > failed) {
        fprintf(stderr, "(those plugin tests failed with wasm64's modules)\n");
    }
    failed  = t->failed;
    ptdebug = 1;
    testplugpass(t);
    ptplug     = {pt_testplug, countof(pt_testplug)};
    pttoolmod  = {pt_testtool, countof(pt_testtool)};
    ptagentmod = {pt_testagent, countof(pt_testagent)};
    ptservemod = {pt_testserve, countof(pt_testserve)};
    ptnetmod   = {pt_testnet, countof(pt_testnet)};
    testplugpass(t);
    testgcplug(t);
    testplugtraces(t);
    ptdebug = 0;
    if (t->failed > failed) {
        fprintf(stderr, "(those plugin tests failed with modules loaded for debugging)\n");
    }
    testgcplug(t);
    testpluglog(t);
    testplugtraces(t);

    Arena  perm = t->perm;
    Arena *a    = &perm;
    Arena  x    = carve(a, 2<<20);
    Os    *os   = newos(a, 1<<20);
    struct { Str name; u8 *wasm; iz len; Str want; } cases[] = {
        {"wasm64.imports32", pt_imports, countof(pt_imports), ""},
        {"wasm64.imports", pt_imports64, countof(pt_imports64), ""},
        {"wasm64.emsc", pt_emsc64, countof(pt_emsc64), ""},
        {"wasm64.wrongsig", pt_wrongsig64, countof(pt_wrongsig64),
         "it imports prospero.input with the wrong type: in wasm64 its pointers are "
         "i64, but its sizes are still i32 (int), as prospero.h declares them"},
        {"wasm64.wasi", pt_wasi64, countof(pt_wasi64),
         "it imports wasi_snapshot_preview1.fd_write with the wrong type: Prospero's "
         "WASI is wasm32's, with 32-bit pointers and sizes, so build for wasm32-wasip1"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Plugin *p = ptload(os, x, {cases[i].wasm, cases[i].len}, "{}");
        expect(t, cases[i].name, p->problem, cases[i].want);
        plugfree(p);
    }

    // A 64-bit pointer is checked whole: the memory's end with nothing
    // after it is fine, and past it, or 4 GiB past the start, traps
    // (where a 32-bit one would reach the start)
    Plugin *p    = ptload(os, x, {pt_ptr64, countof(pt_ptr64)}, "{}");
    PtSeen  seen = {a};
    Str     want[] = {"", "it trapped: prospero: a pointer and length outside memory",
                      "it trapped: prospero: a pointer and length outside memory"};
    Str     names[] = {"wasm64.ptrend", "wasm64.ptrpast", "wasm64.ptr4g"};
    for (i32 k = 0; k < 3; k++) {
        Str in = {};
        for (Str tool = "t"; in.len%3!=k || !in.len; tool = concat(a, tool, "t")) {
            in = ptjudge(a, tool, "{}", "/w");
        }
        seen = {a};
        plugsubmit(p, PJ_JUDGE, in, 0, "s1", k+1);
        ptrun(p, x, &seen);
        expect(t, names[k], seen.why, want[k]);
    }
    plugfree(p);
}
