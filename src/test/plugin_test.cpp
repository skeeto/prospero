// Plugin tests: JSON Pointer, modules refused, verdicts, calls run in
// slices, failures and deadlines, the log, and the status (plugin.cpp).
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
static u8 pt_waits[] = {
    #embed "../../tests/plugins/refused-waits.wasm"
};
static u8 pt_wrongsig[] = {
    #embed "../../tests/plugins/refused-wrongsig.wasm"
};
static u8 pt_unknown[] = {
    #embed "../../tests/plugins/refused-unknown.wasm"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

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
};

static void ptdone(void *ctx, Plugin *, PlugJob *j, PlugResult *r)
{
    PtSeen *s = (PtSeen *)ctx;
    s->n++;
    s->verdict = r->verdict;
    s->reply   = clone(s->a, r->reply);
    s->why     = clone(s->a, r->why);
    s->serial  = j->serial;
}

static Plugin *ptload(Os *os, Arena scratch, Str wasm, Str config, i64 fuel = 10000000)
{
    os_write(os, scratch, "/p/x.wasm", wasm);
    Plugin  *p = plugnew(os, "x");
    PlugConf c = {};
    c.path    = "/p/x.wasm";
    c.config  = config;
    c.datadir = "/p/x";
    c.logpath = "/p/x.log";
    c.fuel    = fuel;
    c.timeout = 10*PLUG_TICKS;
    c.memory  = (i64)256 << 20;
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

static void test_plugin(Test *t)
{
    testplugunits(t);
    Arena *a = &t->perm;
    Arena  x = carve(a, 2<<20);  // scratch, apart from results in a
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

        p = ptload(os, x, Str{pt_waits, countof(pt_waits)}, "{}");
        expect(t, "load.waits", p->problem, "it imports prospero.sleep, which this "
               "version of Prospero doesn't provide yet");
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
        Str    wasm  = {pt_testplug, countof(pt_testplug)};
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
            expect(t, "verdict.ready", istr(a, p->ready), "1");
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
        Plugin *p    = ptload(os, x, {pt_testplug, countof(pt_testplug)},
                              "{\"mode\":\"initfail\"}");
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "initfail.state", istr(a, p->state), istr(a, PLUGIN_FAILED));
        expect(t, "initfail.problem", p->problem,
               "its prospero_init declined: testplug declines, as asked");
        expect(t, "initfail.job", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "initfail.inst", istr(a, p->inst!=0), "0");
        plugfree(p);
    }

    // Calls run in slices, within their budget; out of it, they fail
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, {pt_testplug, countof(pt_testplug)},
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

        p = ptload(os, x, {pt_testplug, countof(pt_testplug)}, "{\"mode\":\"spin\"}", 3000000);
        ptrun(p, x, &seen);
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 2);
        steps = ptrun(p, x, &seen);
        expect(t, "spin.steps", istr(a, steps), "3");
        expect(t, "spin.verdict", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "spin.why", seen.why, "it ran out of fuel (3 M, in 0.0 ms of computing)");
        expect(t, "spin.discarded", istr(a, p->inst!=0), "0");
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
        Plugin *p    = ptload(os, x, {pt_testplug, countof(pt_testplug)},
                              "{\"mode\":\"trap\"}");
        PtSeen  seen = {a};
        plugsubmit(p, PJ_JUDGE, ptjudge(a, "read", "{}", "/w"), 0, "s1", 1);
        ptrun(p, x, &seen);
        expect(t, "trap.verdict", istr(a, seen.verdict), istr(a, PLUG_ASK));
        expect(t, "trap.why", seen.why, "it trapped: unreachable");
        expect(t, "trap.trace", ptlogged(a, p, "  at prospero_on_tool_call"), "1");
        plugfree(p);
    }

    // Deadlines: a call stopped, and one that waited too long
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, {pt_testplug, countof(pt_testplug)},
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
        expect(t, "deadline.discarded", istr(a, p->inst!=0), "0");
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
        plugfree(p);
    }

    // A new module or settings load beside the plugin, which judges until
    // they are ready: then they take its place, with its log and counts;
    // failing, they are dropped, and it goes on, its problem saying so
    {
        Os     *os   = ptos;
        Plugin *p    = ptload(os, x, {pt_testplug, countof(pt_testplug)},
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
}
