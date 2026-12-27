// The background host: which turns' ends a desktop notification tells of
// (the host runs end to end in tests/gui.py, --mode background)

static void test_host(Test *t)
{
    static struct {
        Str name;
        Str parent;
        Str line;
        Str news;
    } const cases[] = {
        {"hostnoted done", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done"})", "done"},
        {"hostnoted budget", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"budget","err":"x"})",
         "budget"},
        {"hostnoted cancel", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"cancel"})", ""},
        {"hostnoted before it hosted", {},
         R"({"sid":"a","seq":5,"ts":7,"ev":"turn.end","turn":1,"why":"done"})", ""},
        {"hostnoted a subagent's", "b",
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done"})", ""},
        {"hostnoted another follows", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done","resume":1})", ""},
        {"hostnoted a subagent reports yet", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done","tasks":2})", ""},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena    a  = t->perm;
        Host    *h  = alloc<Host>(&a);
        HostSess ss = {};
        EvRec    r  = evparse(&a, cases[i].line);
        h->toastsince = 8;
        ss.parent     = cases[i].parent;
        hostnoted(h, &ss, &r);
        expect(t, cases[i].name, ss.end.why, cases[i].news);
        expect(t, cases[i].name, istr(&a, h->done!=0), istr(&a, cases[i].news.len>0));
    }
}
