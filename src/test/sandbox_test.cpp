// The OS sandbox's plan (sandbox.cpp): the guard file's sandbox fields,
// what the plan lets programs write and read in each mode, and the
// Seatbelt profile.

static b32 sbhas(Str hay, Str needle)
{
    for (iz i = 0; i+needle.len <= hay.len; i++) {
        if (takehead(cuthead(hay, i), needle.len) == needle) {
            return 1;
        }
    }
    return 0;
}

// The profile's shape: balanced, and every rule at the top level, never
// one opened inside another (Seatbelt rejects that only at apply time).
static Str sbforms(Str prof)
{
    iz  depth = 0;
    b32 quote = 0;
    for (iz i = 0; i < prof.len; i++) {
        u8 c = prof[i];
        if (quote) {
            if (c == '\\') {
                i++;
            } else if (c == '"') {
                quote = 0;
            }
        } else if (c == '"') {
            quote = 1;
        } else if (c == '(') {
            Str rest = cuthead(prof, i+1);
            b32 rule = startswith(rest, "deny ") || startswith(rest, "allow ") ||
                       startswith(rest, "deny\n") || startswith(rest, "allow\n");
            if (rule && depth) {
                return "a rule inside a rule";
            }
            depth++;
        } else if (c == ')') {
            if (!depth--) {
                return "unbalanced";
            }
        }
    }
    return depth||quote ? Str("unbalanced") : Str("ok");
}

static void test_sandbox(Test *t)
{
    Arena *a = &t->perm;

    Os *os = newos(a, 1<<20);
    Str dirs[] = {"/w", "/w/.git", "/w/.git/hooks", "/w/.git/objects", "/w/sec",
                  "/w/sec/open", "/w/wt", "/w/src", "/grant", "/rgrant", "/state",
                  "/state/sess", "/state/run", "/tmp", "/tmp/p", "/tmp/p/me",
                  "/tmp/p/other", "/cache", "/gd", "/cfg", "/out", "/state/cache/k1",
                  "/state/cache/k2"};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    os_write(os, *a, "/w/.git/config", "[core]");
    os_write(os, *a, "/w/src/a.c", "c");
    os_write(os, *a, "/cfg/prospero.ini", "x");
    os_write(os, *a, "/cfg/api.key", "k");
    os_write(os, *a, "/state/sess/plan.md", "p");
    os_write(os, *a, "/state/sess/events.jsonl", "e");
    os_write(os, *a, "/state/other", "s");

    Guard g = newguard(os, a, "/w", "/home/u", {}, "/state/sess", 0);
    guardadd(os, a, &g, "/grant", ROOT_HIDDEN);
    guardadd(os, a, &g, "/rgrant", ROOT_HIDDEN|ROOT_READ);
    guardadd(os, a, &g, "/tmp", ROOT_HIDDEN);
    guardadd(os, a, &g, "/tmp/p/me", ROOT_HIDDEN|ROOT_MISSING);
    guarddeny(os, a, &g, "/w/sec");
    guardadd(os, a, &g, "/w/sec/open", ROOT_HIDDEN);  // a grant reopens it
    guardhole(os, a, &g, "/w/wt");  // another session's worktree

    SbGuard bg = {};
    bg.g           = g;
    bg.config      = push(a, bg.config, Str("/cfg/prospero.ini"));
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchreal = "/tmp/p/me";
    bg.keys        = push(a, bg.keys, Str("/cfg/api.key"));
    bg.configdirs  = push(a, bg.configdirs, Str("/w/plugins"));  // a file in the workspace's
    bg.sandbox     = SANDBOX_SEATBELT;
    bg.temps       = push(a, bg.temps, Str("/tmp"));
    bg.caches      = push(a, bg.caches, SbGuardPath{"/cache", GUARDP_WRITABLE});
    bg.cachedir    = "/state/cache/k1";
    bg.gitdirs     = push(a, bg.gitdirs, Str("/gd"));
    bg.gitkeep     = push(a, bg.gitkeep, SbGuardPath{"/w/.git/config", GUARDP_FILE});
    bg.gitkeep     = push(a, bg.gitkeep, SbGuardPath{"/w/.git/hooks", GUARDP_DIR});
    bg.sockets     = push(a, bg.sockets, SbGuardPath{"/state/run", GUARDP_DIR});
    bg.sockets     = push(a, bg.sockets, SbGuardPath{"22", GUARDP_TCP});
    bg.sockets     = push(a, bg.sockets, SbGuardPath{"/tmp/prospero-501-", GUARDP_PREFIX});
    bg.netsockets  = push(a, bg.netsockets, SbGuardPath{"/run/resolve", GUARDP_FILE});
    bg.namesockets = push(a, bg.namesockets, SbGuardPath{"/run/names", GUARDP_FILE});
    bg.peers       = "/tmp/p";

    // The guard file carries the sandbox's fields
    {
        Str       data = sbguardencode(a, &bg);
        SbGuard back = sbguarddecode(a, data);
        expect(t, "sandbox guard round trip", istr(a, back.ok), "1");
        expect(t, "sandbox guard round trip again", sbguardencode(a, &back), data);
        expect(t, "sandbox guard cachedir", back.cachedir, "/state/cache/k1");
        expect(t, "sandbox guard backend", istr(a, back.sandbox), istr(a, SANDBOX_SEATBELT));
        expect(t, "sandbox guard socket kind", istr(a, back.sockets[2].kind),
               istr(a, GUARDP_PREFIX));
        SbGuard odd = bg;
        odd.sbdetail = "/usr/bin/bwrap 0.11.0";
        odd.sandbox  = SANDBOX_BWRAP;
        odd.sbfail   = 1;
        SbGuard oback = sbguarddecode(a, sbguardencode(a, &odd));
        expect(t, "sandbox guard bwrap", istr(a, oback.ok && oback.sandbox==SANDBOX_BWRAP &&
               oback.sbfail && oback.sbdetail=="/usr/bin/bwrap 0.11.0"), "1");

        // Another version, as an engine older than its binary writes,
        // is refused: never run unconfined
        Str old = concat(a, "prospero-bash-guard 3", cuthead(data, cut(data, 0).head.len));
        expect(t, "sandbox guard old", istr(a, sbguarddecode(a, old).ok), "0");
    }

    // What programs may write, and read, in each mode
    struct {
        Str path;
        Str build, plan, bypass;  // write: 1 allowed
    } writes[] = {
        {"/w/src/a.c",               "1", "0", "1"},
        {"/w/new",                   "1", "0", "1"},
        {"/w/.git/config",           "0", "0", "1"},
        {"/w/.git/hooks/pre-commit", "0", "0", "1"},
        {"/w/.git/objects/x",        "1", "0", "1"},
        {"/w/sec/x",                 "0", "0", "0"},
        {"/w/sec/open/x",            "1", "0", "1"},
        {"/w/wt/x",                  "0", "0", "1"},
        {"/grant/x",                 "1", "0", "1"},
        {"/rgrant/x",                "0", "0", "1"},
        {"/state/other",             "0", "0", "0"},
        {"/state/sess/events.jsonl", "0", "0", "0"},
        {"/state/sess/plan.md",      "0", "1", "1"},
        {"/tmp/x",                   "1", "1", "1"},
        {"/tmp/p/me/x",              "1", "1", "1"},
        {"/tmp/p/other/x",           "0", "0", "1"},
        {"/cache/x",                 "1", "1", "1"},
        {"/state/cache/k1/uv/x",     "1", "1", "1"},  // the repository's caches
        {"/state/cache/k2/uv/x",     "0", "0", "0"},  // another's
        {"/state/cache/k1.used",     "0", "0", "0"},
        {"/gd/x",                    "1", "0", "1"},
        {"/cfg/prospero.ini",        "0", "0", "1"},
        {"/w/plugins/x.wasm",        "0", "0", "1"},
        {"/w/plugins/new/y",         "0", "0", "1"},
        {"/w/pluginsx",              "1", "0", "1"},
        {"/cfg/api.key",             "0", "0", "0"},
        {"/out/x",                   "0", "0", "1"},
    };
    i32 modes[] = {GUARD_BUILD, GUARD_PLAN, GUARD_BYPASS};
    Str mnames[] = {"build", "plan", "bypass"};
    for (iz m = 0; m < countof(modes); m++) {
        SbGuard mg = bg;
        mg.mode = modes[m];
        SandboxPlan p = sandboxplan(a, &mg, 0);
        for (iz i = 0; i < countof(writes); i++) {
            Str want = m==0 ? writes[i].build : m==1 ? writes[i].plan : writes[i].bypass;
            Str name = concat(a, concat(a, concat(a, "sandbox write ", mnames[m]), " "),
                              writes[i].path);
            expect(t, name, istr(a, sandboxallows(&p, writes[i].path, 1)), want);
        }

        // Reads: anywhere but the denies, the state and secrets
        struct { Str path, want; } reads[] = {
            {"/out/x", "1"}, {"/w/sec/x", "0"}, {"/w/sec/open/x", "1"},
            {"/state/other", "0"}, {"/state/sess/events.jsonl", "1"},
            {"/state/sess/plan.md", "1"}, {"/cfg/api.key", "0"},
            {"/cfg/prospero.ini", "1"}, {"/w/wt/x", "1"},
            {"/state/cache/k1/uv/x", "1"}, {"/state/cache/k2/uv/x", "0"},
        };
        for (iz i = 0; i < countof(reads); i++) {
            Str name = concat(a, concat(a, concat(a, "sandbox read ", mnames[m]), " "),
                              reads[i].path);
            expect(t, name, istr(a, sandboxallows(&p, reads[i].path, 0)), reads[i].want);
        }

        // Whatever programs may not read, they may not write either, so
        // no link can carry it out
        for (iz i = 0; i < p.reads.len; i++) {
            Str at = p.reads[i].path;
            if (!sandboxallows(&p, at, 0)) {
                expect(t, concat(a, "sandbox unread unwritten ", at),
                       istr(a, sandboxallows(&p, at, 1)), "0");
            }
        }

        // The profile compiles from every mode's plan
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, concat(a, "sandbox profile ", mnames[m]), istr(a, prof.len>0), "1");
        expect(t, concat(a, "sandbox profile tcp ", mnames[m]),
               istr(a, sbhas(prof, "(remote tcp \"localhost:22\")")), "1");
        expect(t, concat(a, "sandbox profile bind ", mnames[m]),
               istr(a, sbhas(prof, "\n(deny network-bind (local ip \"*:22\"))\n")), "1");
        expect(t, concat(a, "sandbox profile forms ", mnames[m]), sbforms(prof), "ok");
        expect(t, concat(a, "sandbox profile prefs ", mnames[m]),
               istr(a, sbhas(prof, "(deny user-preference-write)")), m==2 ? "0" : "1");
    }

    // Build's profile in detail
    {
        SbGuard   mg = bg;
        SandboxPlan p  = sandboxplan(a, &mg, 0);
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl base", istr(a, sbhas(prof,
               "(deny file-write* file-link (subpath \"/\"))\n")), "1");
        // The phones' port, but for sshd's in no form that leads to it
        SandboxPlan ports = p;
        ports.sockets = push(a, ports.sockets, SbGuardPath{"8731", GUARDP_TCP});
        prof = sandboxsbpl(a, &ports, {}, &err);
        expect(t, "sbpl port", istr(a, sbhas(prof,
               " (remote tcp4 \"localhost:8731\") (remote tcp6 \"*:8731\")")), "1");
        expect(t, "sbpl port bind", istr(a, sbhas(prof,
               "\n(deny network-bind (local ip \"*:8731\"))\n")), "1");
        expect(t, "sbpl port sshd", istr(a, sbhas(prof, "(remote tcp6 \"*:22")), "0");
        prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl workspace", istr(a, sbhas(prof,
               "(allow file-write* file-link (subpath \"/w\"))\n")), "1");
        Str git = "(deny file-write* file-link (require-all (regex #\"^/[^/]+/[^/]+/("
                  "[Cc][Oo][Nn][Ff][Ii][Gg]$|[Hh][Oo][Oo][Kk][Ss](/|$))\") (require-any "
                  "(subpath \"/w/.git\"))))\n";
        expect(t, "sbpl git fold", istr(a, sbhas(prof, git)), "1");
        expect(t, "sbpl state read", istr(a, sbhas(prof,
               "(deny file-read-data file-clone (subpath \"/state\"))\n")), "1");
        expect(t, "sbpl session read", istr(a, sbhas(prof,
               "(allow file-read-data file-clone (subpath \"/state/sess\"))\n")), "1");
        expect(t, "sbpl socket dir", istr(a, sbhas(prof,
               "(remote unix-socket (subpath \"/state/run\"))")), "1");
        expect(t, "sbpl socket prefix", istr(a, sbhas(prof,
               "(remote unix-socket (require-all (subpath \"/tmp\") "
               "(regex #\"^..../prospero-501-\")))")), "1");
        // Folders that stay where they are: those that hold a protected
        // path, and those opened for writes, which a link could replace
        struct { Str path, pin; } pins[] = {
            {"/w",        "1"},
            {"/w/.git",   "1"},
            {"/tmp/p/me", "1"},
            {"/cache",    "1"},
            {"/grant",    "1"},
            {"/rgrant",   "0"},
            {"/w/src",    "0"},
            {"/tmp/p",    "0"},  // not theirs to move
        };
        for (iz i = 0; i < countof(pins); i++) {
            Str rule = concat(a, "(deny file-write-unlink (require-all (vnode-type "
                                 "DIRECTORY) (literal \"", pins[i].path);
            expect(t, concat(a, "sbpl pin ", pins[i].path),
                   istr(a, sbhas(prof, concat(a, rule, "\")))\n"))), pins[i].pin);
        }
        expect(t, "sbpl ps", istr(a, sbhas(prof, "(with no-sandbox)")), "1");

        // The order: the hard denies come after every allow
        iz allow = 0, deny = 0;
        for (iz i = 0; i+30 < prof.len; i++) {
            Str at = cuthead(prof, i);
            if (startswith(at, "(allow file-write* file-link (subpath \"/w\")")) allow = i;
            if (startswith(at, git)) deny = i;
        }
        expect(t, "sbpl git after workspace", istr(a, allow && deny>allow), "1");
    }

    // Denies that fold, as text: names in one folder are one regex, and
    // folders with one regex one statement. Neither for a name that a
    // regex would not take as it is, nor across a rule of another kind
    {
        struct { Str rules, want; } cases[] = {
            {"f/a/b/config", "D(require-all (regex #\"^/[^/]+/[^/]+/([Cc][Oo][Nn][Ff][Ii][Gg]$)\")"
                             " (require-any (subpath \"/a/b\"))))\n"},
            {"f/a/x.y d/a/z f/b/x.y d/b/z",
             "D(require-all (regex #\"^/[^/]+/([Xx]\\.[Yy]$|[Zz](/|$))\") (require-any"
             " (subpath \"/a\") (subpath \"/b\"))))\n"},
            {"f/a/x f/a/b/x f/c/x f/c/y",
             "D(require-all (regex #\"^/[^/]+/([Xx]$)\") (require-any (subpath \"/a\"))))\n"
             "D(require-all (regex #\"^/[^/]+/[^/]+/([Xx]$)\") (require-any (subpath \"/a/b\"))))\n"
             "D(require-all (regex #\"^/[^/]+/([Xx]$|[Yy]$)\") (require-any (subpath \"/c\"))))\n"},
            {"f/a/x -/a/z f/b/x",
             "D(require-all (regex #\"^/[^/]+/([Xx]$)\") (require-any (subpath \"/a\"))))\n"
             "D(literal \"/a/z\"))\n"
             "D(require-all (regex #\"^/[^/]+/([Xx]$)\") (require-any (subpath \"/b\"))))\n"},
            {"f/a/x+ d/x f/q\"/x", "D(literal \"/a/x+\"))\nD(subpath \"/x\"))\n"
             "D(require-all (regex #\"^/[^/]+/([Xx]$)\") (require-any (subpath \"/q\\\"\"))))\n"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Slice<SandboxRule> rs = {};
            for (Cut c = {{}, cases[i].rules, 1}; c.ok;) {
                c = cut(c.tail, ' ');  // f folds, d a folder too, - does not
                SandboxRule r = {cuthead(c.head, 1), c.head[0]=='d', SBR_DENY, 3,
                                 c.head[0]!='-', 0};
                rs = push(a, rs, r);
            }
            Buf b(a, 16);  // which grows as the rules are written
            iz  n   = 0;
            b32 ok  = sbrules(&b, rs, "D", 0, {}, &n);
            Str got = finish(&b);
            Buf want(a);
            for (Cut c = {{}, cases[i].want, 1}; c.ok && c.tail.len;) {
                c = cut(c.tail, '\n');
                print(&want, "(deny D ");
                print(&want, cuthead(c.head, 1));
                putbyte(&want, '\n');
            }
            expect(t, concat(a, "sbpl folds ", cases[i].rules), ok ? got : Str{}, finish(&want));
        }
    }

    // A repository with many submodules: a statement for all at one
    // depth, and too many of them are still too many
    {
        i32 counts[] = {1, 400, 1600};
        for (i32 n : counts) {
            SbGuard mg = bg;
            for (i32 i = 0; i < n; i++) {
                Str m = concat(a, "/w/.git/modules/libs/m", istr(a, i));
                mg.gitkeep = push(a, mg.gitkeep, SbGuardPath{concat(a, m, "/config"), GUARDP_FILE});
                mg.gitkeep = push(a, mg.gitkeep, SbGuardPath{concat(a, m, "/hooks"), GUARDP_DIR});
            }
            SandboxPlan p    = sandboxplan(a, &mg, 0);
            Str         err  = {};
            Str         prof = sandboxsbpl(a, &p, {}, &err);
            Str         rule = "([Cc][Oo][Nn][Ff][Ii][Gg]$|";
            i32         got  = 0;
            Str         rest = prof;
            for (iz i = 0; (i = find(rest, rule)) >= 0; rest = cuthead(rest, i+1)) {
                got++;
            }
            Str name = istr(a, n);
            expect(t, concat(a, "sbpl submodules ", name), istr(a, got), n>1500 ? "0" : "2");
            expect(t, concat(a, "sbpl submodules why ", name), err,
                   n>1500 ? Str("too many paths for the sandbox's profile") : Str{});
            expect(t, concat(a, "sandbox submodule ", name),
                   istr(a, sandboxallows(&p, "/w/.git/modules/libs/m0/config", 1) +
                           2*sandboxallows(&p, "/w/.git/modules/libs/m0/hooks/x", 1) +
                           4*sandboxallows(&p, "/w/.git/modules/libs/m0/index", 1)), "4");
            expect(t, concat(a, "sandbox submodule pins ", name), istr(a, p.pins.len),
                   istr(a, n + sandboxplan(a, &bg, 0).pins.len + 2));
        }
    }

    // Other worktrees' records, there now: held by their own names, with no
    // pattern for another case, which costs a profile dear. With a run's
    // own (gitown), those and nothing else beside them, made yet or not
    {
        SbGuard mg = bg;
        mg.gitkeep = push(a, mg.gitkeep, SbGuardPath{"/w/.git/worktrees/x", GUARDP_DIRNOW});
        SandboxPlan p = sandboxplan(a, &mg, 0);
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl record", istr(a, sbhas(prof,
               "(deny file-write* file-link (subpath \"/w/.git/worktrees/x\"))\n")), "1");
        mg.gitown = push(a, mg.gitown, Str("/w/.git/worktrees/y"));
        SandboxPlan own = sandboxplan(a, &mg, 0);
        struct { Str path, any, own; } records[] = {
            {"/w/.git/worktrees/x/HEAD",  "0", "0"},
            {"/w/.git/worktrees/y",       "1", "1"},
            {"/w/.git/worktrees/y/HEAD",  "1", "1"},
            {"/w/.git/worktrees/y1/HEAD", "1", "0"},
            {"/w/.git/worktrees/z/HEAD",  "1", "0"},
            {"/w/.git/objects/x",         "1", "1"},
            {"/w/.git/config",            "0", "0"},
        };
        for (iz i = 0; i < countof(records); i++) {
            expect(t, concat(a, "sandbox record ", records[i].path),
                   istr(a, sandboxallows(&p, records[i].path, 1)), records[i].any);
            expect(t, concat(a, "sandbox own record ", records[i].path),
                   istr(a, sandboxallows(&own, records[i].path, 1)), records[i].own);
        }
    }

    // A limited network: the run's, never from the file its session shares
    {
        SbGuard mg   = bg;
        mg.net       = SBNET_NONE;
        SbGuard back = sbguarddecode(a, sbguardencode(a, &mg));
        expect(t, "sandbox guard network", istr(a, back.ok && back.net==SBNET_FULL &&
               back.netsockets.len==1 && back.namesockets.len==1 &&
               back.namesockets[0].path=="/run/names"), "1");
        expect(t, "sbnetof", istr(a, sbnetof("")==SBNET_FULL && sbnetof(" full ")==SBNET_FULL &&
               sbnetof("none")==SBNET_NONE && sbnetof("localhost")==SBNET_LOCALHOST &&
               sbnetof("external")==SBNET_EXTERNAL && sbnetof("local")==SBNET_NONE), "1");

        // The profile's rules for each, in their order, "" for none: IP,
        // then what localhost opens again, and what stays shut of that,
        // sshd's port last, which the guard hides on its own
        struct {
            i32 net;
            Str ip, open, shut, ssh;
            Str fetch, names;  // the services' own rules, and sockets; what
                               // starts programs outside is shut in each
        } cases[] = {
            {SBNET_FULL,      "", "", "", "1", "0", "0"},
            {SBNET_EXTERNAL,  "(deny network* (remote ip4 \"localhost:*\") "
                              "(remote ip6 \"*:*\"))\n", "", "", "0", "1", "0"},
            {SBNET_LOCALHOST, "(deny network* (local ip) (remote ip))\n",
                              "(allow network-outbound (remote ip \"localhost:*\"))\n"
                              "(allow network-bind (local ip \"localhost:*\"))\n"
                              "(allow network-inbound (local ip \"localhost:*\"))\n",
                              "(deny network-outbound (remote ip \"localhost:22\") "
                              "(remote ip \"localhost:25\") (remote ip \"localhost:53\") "
                              "(remote ip \"localhost:631\"))\n", "1", "1", "1"},
            {SBNET_NONE,      "(deny network* (local ip) (remote ip))\n", "", "",
                              "0", "1", "1"},
        };
        for (iz c = 0; c < countof(cases); c++) {
            Str what = concat(a, " ", sbnetnames[cases[c].net]);
            mg.net = cases[c].net;
            SandboxPlan p = sandboxplan(a, &mg, 0);
            Str err  = {};
            Str prof = sandboxsbpl(a, &p, {}, &err);
            Str nets[] = {cases[c].ip, cases[c].open, cases[c].shut};
            iz  at     = 0;
            b32 order  = 1;
            for (iz i = 0; i < countof(nets); i++) {
                iz k   = nets[i].len ? find(cuthead(prof, at), nets[i]) : 0;
                order &= k >= 0;
                at    += k<0 ? 0 : k + nets[i].len;
            }
            expect(t, concat(a, "sbpl network", what), istr(a, order), "1");
            // Nothing after those opens any of it again, and no other
            // rule names an address: "ip" beside "ip4" lets localhost
            // through (sboutip)
            Str rest = cuthead(prof, at);
            expect(t, concat(a, "sbpl network last", what),
                   istr(a, find(rest, "(allow network")<0), "1");
            iz ips = 0, want = 0;
            for (iz i = 0; i < prof.len; i++) {
                ips += startswith(cuthead(prof, i), "(remote ip");
            }
            for (iz k = 0; k < countof(nets); k++) {
                for (iz i = 0; i < nets[k].len; i++) {
                    want += startswith(cuthead(nets[k], i), "(remote ip");
                }
            }
            expect(t, concat(a, "sbpl addresses", what), istr(a, ips), istr(a, want));
            expect(t, concat(a, "sbpl sshd", what),
                   istr(a, sbhas(rest, "(remote tcp \"localhost:22\")")), cases[c].ssh);
            expect(t, concat(a, "sbpl services", what),
                   istr(a, sbhas(prof, "(global-name \"com.apple.nsurlsessiond\")")),
                   cases[c].fetch);
            expect(t, concat(a, "sbpl directories", what),
                   istr(a, sbhas(prof, "(global-name \"com.apple.system.opendirectoryd.api\")")),
                   cases[c].fetch);
            expect(t, concat(a, "sbpl simulators", what),
                   istr(a, sbhas(prof, "(global-name-regex #\"^com\\.apple\\.CoreSimulator\\.\")")),
                   "1");
            // Under any name: a bundle may give its service one of Apple's
            expect(t, concat(a, "sbpl XPC services", what),
                   istr(a, sbhas(prof, "(xpc-service-name-regex #\".\")")), "1");
            // But by services = xpc, with the whole network
            mg.xpc = 1;
            SbGuard  let   = sbguarddecode(a, sbguardencode(a, &mg));
            let.net        = mg.net;
            SandboxPlan lp = sandboxplan(a, &let, 0);
            Str         lx = sandboxsbpl(a, &lp, {}, &err);
            expect(t, concat(a, "sbpl services = xpc", what),
                   istr(a, sbhas(lx, "xpc-service-name-regex") || sbhas(lx, "CoreSimulator")),
                   istr(a, cases[c].net!=SBNET_FULL));
            mg.xpc = 0;
            expect(t, concat(a, "sbpl XPC services, none let through", what),
                   istr(a, sbhas(prof, "(allow mach-lookup")), "0");
            expect(t, concat(a, "sbpl SMB", what),
                   istr(a, sbhas(rest, "(deny file-read-data file-write-data file-ioctl "
                                       "(regex #\"^/dev/nsmb\"))")), cases[c].fetch);
            expect(t, concat(a, "sbpl service", what),
                   istr(a, sbhas(prof, "(path-literal \"/run/resolve\")")), cases[c].fetch);
            expect(t, concat(a, "sbpl resolver", what),
                   istr(a, sbhas(prof, "(path-literal \"/private/var/run/mDNSResponder\")")),
                   cases[c].names);
            expect(t, concat(a, "sbpl certificates", what),
                   istr(a, sbhas(prof, "(global-name \"com.apple.trustd.agent\")")),
                   cases[c].names);
            expect(t, concat(a, "sbpl names", what),
                   istr(a, sbhas(prof, "(path-literal \"/run/names\")")), cases[c].names);

            Slice<Str> gaps = {};
            Slice<Str> args = sandboxbwrap(a, os, &p, 0, &gaps);
            b32 unshare = 0;
            for (iz i = 0; i < args.len; i++) {
                unshare |= args[i] == "--unshare-net";
            }
            expect(t, concat(a, "bwrap network", what), istr(a, unshare),
                   istr(a, cases[c].net!=SBNET_FULL));
            expect(t, concat(a, "landlock network", what),
                   sandboxlandlock(a, os, &p, 8).err,
                   cases[c].net ? Str("Landlock cannot limit a command's network") : Str{});
        }

        // A guard that hides no service of its own keeps its list as it was
        expect(t, "sandbox plan sockets", istr(a, bg.sockets.len), "3");

        // The networks each sandbox cannot hold, a bit each
        SandboxProbe pr = {};
        auto unheld = [&](i32 backend, b32 root, Str pasta) {
            pr.backend = backend;
            pr.root    = root;
            pr.pasta   = pasta;
            Buf b(a, 64);
            for (i32 i = 1; i < 4; i++) {
                if (sandboxunheld(&pr)>>i & 1) {
                    print(&b, sbnetnames[i]);
                    putbyte(&b, ' ');
                }
            }
            return finish(&b);
        };
        Str all = "external localhost none ";
        expect(t, "sandboxunheld off",       unheld(SANDBOX_OFF, 0, {}), all);
        expect(t, "sandboxunheld seatbelt",  unheld(SANDBOX_SEATBELT, 0, {}), "");
        expect(t, "sandboxunheld windows",   unheld(SANDBOX_BASECONTAINER, 0, {}), "");
        expect(t, "sandboxunheld landlock",  unheld(SANDBOX_LANDLOCK, 0, "/usr/bin/pasta"), all);
        expect(t, "sandboxunheld bwrap",     unheld(SANDBOX_BWRAP, 0, "/usr/bin/pasta"), "");
        expect(t, "sandboxunheld no pasta",  unheld(SANDBOX_BWRAP, 0, {}), "external ");
        expect(t, "sandboxunheld root",      unheld(SANDBOX_BWRAP, 1, "/usr/bin/pasta"), all);
    }

    // Paths as Seatbelt matches them, and those it cannot take
    {
        Str fl[] = {"/Users", "/Applications"};
        Slice<Str> firm = {fl, countof(fl)};
        expect(t, "sbcanon firmlink", sbcanon(a, "/System/Volumes/Data/Users/u", firm),
               "/Users/u");
        expect(t, "sbcanon other", sbcanon(a, "/System/Volumes/Data/sw", firm),
               "/System/Volumes/Data/sw");
        expect(t, "sbcanon plain", sbcanon(a, "/Users/u", firm), "/Users/u");
        expect(t, "sbchars", istr(a, sbchars("/w\xc3\xa9")), "3");

        SbGuard mg = bg;
        GuardRoot r = {"/w\nx", "/w\nx", 0, 0, 0, 0, 0};
        mg.g.roots = push(a, mg.g.roots, r);
        SandboxPlan p = sandboxplan(a, &mg, 0);
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl control char", istr(a, prof.len), "0");
        expect(t, "sbpl control char err", err, "a path holds a control character");

        SbGuard qg = bg;
        GuardRoot q = {"/q/a\"b\\c", "/q/a\"b\\c", 0, 0, 0, 0, 0};
        qg.g.roots = push(a, qg.g.roots, q);
        p    = sandboxplan(a, &qg, 0);
        prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl quotes", istr(a, sbhas(prof, "(subpath \"/q/a\\\"b\\\\c\")")), "1");
    }

    // Pruning never changes a verdict: random rule lists, sorted as the
    // plan sorts them, judged on every path before and after, a folding
    // rule matching in any case, as Seatbelt renders it
    {
        Str  names[] = {"/", "/a", "/a/b", "/a/b/c", "/a/B", "/a/c", "/b", "/b/a", "/A"};
        u64  rng     = 1;
        auto next    = [&](i32 n) {
            rng = rng*0x3243f6a8885a308d + 1;
            return (i32)((rng >> 33) % (u64)n);
        };
        auto verdict = [&](Slice<SandboxRule> rs, Str path) {
            for (iz i = rs.len-1; i >= 0; i--) {
                SandboxRule *r = &rs[i];
                b32 m = r->fold ? (r->tree ? within(r->path, path, 1) : equalfold(r->path, path))
                                : sandboxmatch(r, path, 0);
                if (m) {
                    return r->act;
                }
            }
            return (i32)-1;
        };
        iz  before = 0, after = 0;
        b32 same   = 1;
        for (i32 trial = 0; trial < 3000 && same; trial++) {
            Arena        scratch = *a;
            SandboxBuild b       = {&scratch, {}, 0};
            sbrule(&b, "/", 1, next(2) ? SBR_ALLOW : SBR_DENY, 0);
            for (i32 n = next(10); n > 0; n--) {
                Str path = names[1 + next(countof(names)-1)];
                sbrule(&b, path, next(3)!=0, next(2) ? SBR_ALLOW : SBR_DENY, 1+next(3),
                       next(5)==0);
            }
            Slice<SandboxRule> rs = sbsorted(&b, scratch);
            Slice<SandboxRule> ps = sbprune(rs, 0, &scratch);
            before += rs.len;
            after  += ps.len;
            for (iz k = 0; k<countof(names) && same; k++) {
                Str subs[] = {"", "/x"};
                for (Str sub : subs) {
                    Str path = names[k]==Str("/") ? concat(&scratch, "", sub.len ? sub : Str("/"))
                                                  : concat(&scratch, names[k], sub);
                    same = same && verdict(rs, path)==verdict(ps, path);
                }
            }
        }
        expect(t, "sandbox prune keeps verdicts", istr(a, same), "1");
        expect(t, "sandbox prune drops some", istr(a, after < before), "1");
    }

    // Grants inside the workspace leave no rules of their own
    {
        SbGuard mg = bg;
        for (i32 i = 0; i < 300; i++) {
            Str path = concat(a, "/w/g", istr(a, i));
            GuardRoot r = {path, path, 0, 0, 0, 0, 0};
            mg.g.roots = push(a, mg.g.roots, r);
        }
        SandboxPlan big   = sandboxplan(a, &mg, 0);
        SandboxPlan small = sandboxplan(a, &bg, 0);
        expect(t, "sandbox prune grants", istr(a, big.writes.len==small.writes.len), "1");
    }

    // Linux: what bwrap's mounts and Landlock's rules let programs do,
    // emulated, agrees with the plan on every path there is
    os_mkdirs(os, *a, "/tmp/prospero-501-x");
    os_write(os, *a, "/w/sec/x", "s");
    os_write(os, *a, "/w/sec/open/x", "o");
    os_write(os, *a, "/w/wt/x", "w");
    os_write(os, *a, "/tmp/p/other/x", "o");
    os_write(os, *a, "/cache/x", "c");
    os_write(os, *a, "/grant/x", "g");
    os_write(os, *a, "/rgrant/x", "r");
    os_write(os, *a, "/out/x", "o");
    os_write(os, *a, "/w/.git/hooks/pre-commit", "h");
    os_mkdirs(os, *a, "/run/user/501");
    os_mkdirs(os, *a, "/run/user/501/gnupg");
    os_write(os, *a, "/run/user/501/bus", "b");
    os_write(os, *a, "/dev/host", "d");
    os_mkdirs(os, *a, "/dev/shm/run");
    os_mkdirs(os, *a, "/dev/shm/run/agent");
    for (i32 m = 0; m < 3; m++) {
        SbGuard mg = bg;
        mg.mode     = modes[m];
        mg.sandbox  = SANDBOX_BWRAP;
        mg.sbdetail = "/usr/bin/bwrap 0.11.1 fence=scope landlock=8";
        mg.runtime  = push(a, mg.runtime, SbGuardPath{"/run/user/501", GUARDP_RUNDIR});
        mg.runtime  = push(a, mg.runtime, SbGuardPath{"/run/user/501/gnupg", GUARDP_KEEP});
        // A service's socket folder that isn't there: no mount point,
        // which bwrap could not make under a read-only mount, and would
        // leave behind under a writable one
        mg.sockets  = push(a, mg.sockets, SbGuardPath{"/home/.colima", GUARDP_DIR});
        // In /dev, which is the system's: a device, one that is not
        // there, and a runtime folder
        mg.sockets  = push(a, mg.sockets, SbGuardPath{"/dev/host", GUARDP_FILE});
        mg.sockets  = push(a, mg.sockets, SbGuardPath{"/dev/not-there", GUARDP_FILE});
        mg.runtime  = push(a, mg.runtime, SbGuardPath{"/dev/shm/run", GUARDP_RUNDIR});
        mg.runtime  = push(a, mg.runtime, SbGuardPath{"/dev/shm/run/agent", GUARDP_KEEP});
        // A config include not there yet, in the workspace: held, as an
        // empty file, so no program makes it
        mg.config   = push(a, mg.config, Str("/w/inc.ini"));
        SandboxPlan p = sandboxplan(a, &mg, 0);
        Slice<Str> gaps = {};
        Slice<Str> args = sandboxbwrap(a, os, &p, 0, &gaps);

        // The mounts, as bwrap makes them: a later one at a path covers
        // all at or below it, which then would be lost (buried)
        struct EmMount { Str path; i32 state; };
        Slice<EmMount> ms = {};
        i32 buried = 0;
        auto mount = [&](Str at, i32 st) {
            iz k = 0;
            for (iz i = 0; i < ms.len; i++) {
                if (within(at, ms[i].path, 0)) {
                    buried += ms[i].path != at && at != "/";
                } else {
                    ms[k++] = ms[i];
                }
            }
            ms.len = k;
            ms = push(a, ms, EmMount{at, st});
        };
        Str chdir = {};
        for (iz i = 0; i < args.len; i++) {
            Str op = args[i];
            if (op=="--bind" || op=="--dev-bind") {
                mount(args[i+2], SBM_RW);
                i += 2;
            } else if (op == "--ro-bind") {
                mount(args[i+2], args[i+1]=="/dev/null" ? SBM_HIDE : SBM_RO);
                i += 2;
            } else if (op == "--tmpfs") {
                mount(args[++i], SBM_HIDE);
            } else if (op == "--proc") {
                mount(args[++i], SBM_RW);
            } else if (op=="--remount-ro" || op=="--perms" || op=="--dir") {
                i++;
            } else if (op == "--chdir") {
                chdir = args[++i];
            }
        }
        auto em = [&](Str q) {
            iz best = -1;
            for (iz i = 0; i < ms.len; i++) {
                if (within(ms[i].path, q, 0) &&
                    (best<0 || ms[i].path.len>ms[best].path.len)) {
                    best = i;
                }
            }
            return best<0 ? -1 : ms[best].state;
        };
        Str name = concat(a, "sandbox bwrap ", mnames[m]);
        b32 absent = 1;
        for (iz i = 0; i < args.len; i++) {
            absent = absent && args[i]!="/home/.colima";
        }
        expect(t, concat(a, name, " missing socket"), istr(a, absent), "1");
        b32 made = 0;
        for (iz i = 0; i < args.len; i++) {
            made |= args[i] == "/dev/not-there";
        }
        expect(t, concat(a, name, " missing device"), istr(a, made), "0");
        expect(t, concat(a, name, " device"), istr(a, em("/dev/host")), istr(a, SBM_HIDE));
        expect(t, concat(a, name, " other devices"), istr(a, em("/dev/null")), istr(a, SBM_RW));
        expect(t, concat(a, name, " rundir in /dev"), istr(a, em("/dev/shm/run/bus")),
               istr(a, SBM_HIDE));
        expect(t, concat(a, name, " rundir in /dev keeps"), istr(a, em("/dev/shm/run/agent/s")),
               istr(a, SBM_RW));
        b32 held = 0;
        for (iz i = 2; i < args.len; i++) {
            held |= args[i]=="/w/inc.ini" && args[i-1]=="/dev/null" && args[i-2]=="--ro-bind";
        }
        expect(t, concat(a, name, " missing config held"), istr(a, held || m!=0), "1");  // Build: /w writable
        expect(t, concat(a, name, " buried"), istr(a, buried), "0");
        expect(t, concat(a, name, " chdir"), chdir, "/w");
        expect(t, concat(a, name, " socket hidden"), istr(a, em("/state/run/x")), istr(a, SBM_HIDE));
        expect(t, concat(a, name, " prefix hidden"),
               istr(a, em("/tmp/prospero-501-x/s")), istr(a, SBM_HIDE));
        expect(t, concat(a, name, " rundir hidden"),
               istr(a, em("/run/user/501/bus")), istr(a, SBM_HIDE));
        expect(t, concat(a, name, " rundir keeps"),
               istr(a, em("/run/user/501/gnupg/S.gpg-agent")), istr(a, m==2 ? SBM_RW : SBM_RO));
        Str bad = {};
        for (VFile *f = os->files; f && !bad.len; f = f->next) {
            Str q = f->path;
            if (!f->exists || within("/run/user/501", q, 0) || within("/state/run", q, 0) ||
                within("/dev", q, 0) || startswith(q, "/tmp/prospero-")) {
                continue;
            }
            i32 want = sbmstate(&p, *a, q, f->isdir);
            i32 got  = em(f->isdir ? join(a, q, "\x01") : q);
            if (want != got) {
                bad = concat(a, concat(a, q, " "), concat(a, istr(a, got), concat(a, " want ", istr(a, want))));
            }
        }
        expect(t, concat(a, name, " agrees"), bad, "");

        // Landlock, its rights passing down from where they are given
        SandboxLandlock ll = sandboxlandlock(a, os, &p, 8);
        Str lname = concat(a, "sandbox landlock ", mnames[m]);
        expect(t, concat(a, lname, " err"), ll.err, "");
        // The workspace, which programs write, is not taken apart for
        // the user's deny inside it (its new files would read denied)
        b32 split = 0;
        for (iz i = 0; i < ll.rules.len; i++) {
            split |= ll.rules[i].path=="/w" && ll.rules[i].access==LL_READ_DIR;
        }
        expect(t, concat(a, lname, " workspace whole"), istr(a, split && m==0), "0");
        auto rights = [&](Str q, b32 file) {
            u64 r = 0;
            for (iz i = 0; i < ll.rules.len; i++) {
                if (within(ll.rules[i].path, q, 0)) {
                    u64 acc = ll.rules[i].access;
                    if (ll.rules[i].path == q && file) {
                        acc &= LL_FILE;
                    }
                    r |= acc;
                }
            }
            return r | ~ll.handled;  // what it handles not, it allows
        };
        Str lbad = {};
        for (VFile *f = os->files; f && !lbad.len; f = f->next) {
            Str q = f->path;
            if (!f->exists || within("/run/user/501", q, 0) || startswith(q, "/tmp/prospero-") ||
                within("/dev", q, 0) || within("/proc", q, 0)) {
                continue;
            }
            u64 r = rights(q, !f->isdir);
            if (f->isdir) {
                // Never more than the plan: making a file where it has
                // programs write not (the walk gives less, around denies)
                if (m!=2 && (r & LL_MAKE_REG) && sbmstate(&p, *a, q, 1, 0)!=SBM_RW) {
                    lbad = concat(a, "makes in ", q);
                }
                continue;
            }
            b32 gap = 0;  // not held (weak denies where programs write)
            for (iz i = 0; i < ll.gaps.len; i++) {
                gap |= within(ll.gaps[i], q, 0);
            }
            if (gap) {
                continue;
            }
            b32 wantr = sbmstate(&p, *a, q, 0) != SBM_HIDE;
            b32 wantw = sbmstate(&p, *a, q, 0, 0) == SBM_RW;
            if (!!(r & LL_READ_FILE) != wantr) {
                lbad = concat(a, "reads ", q);
            } else if (m!=2 && !!(r & LL_WRITE_FILE) != wantw) {  // Bypass: reads alone
                lbad = concat(a, "writes ", q);
            }
        }
        expect(t, concat(a, lname, " agrees"), lbad, "");
        if (m == 0) {
            // What Landlock leaves unheld: git's, the hole, the user's deny
            b32 git = 0, hole = 0, deny = 0;
            for (iz i = 0; i < ll.gaps.len; i++) {
                git  |= ll.gaps[i] == "/w/.git/config";
                hole |= ll.gaps[i] == "/w/wt";
                deny |= ll.gaps[i] == "/w/sec";
            }
            expect(t, "sandbox landlock gaps", istr(a, git && hole && deny), "1");
            // ... but never the state, nor the configuration
            b32 strong = 0;
            for (iz i = 0; i < ll.rules.len; i++) {
                u64 w = ll.rules[i].access & (LL_WRITE_FILE|LL_MAKE_REG);
                strong |= w && (within(ll.rules[i].path, "/state/other", 0) ||
                                within(ll.rules[i].path, "/cfg/prospero.ini", 0));
            }
            expect(t, "sandbox landlock holds the state", istr(a, strong), "0");
            expect(t, "sandbox landlock scope", istr(a, ll.scoped), istr(a, LL_SCOPE_ABSTRACT));
            SandboxLandlock old = sandboxlandlock(a, os, &p, 2);
            expect(t, "sandbox landlock abi 2", istr(a, !old.scoped && !(old.handled & LL_TRUNCATE)), "1");
            expect(t, "sandbox landlock abi 1", sandboxlandlock(a, os, &p, 1).err,
                   "Landlock is older than ABI 2");
        }
    }

    // BaseContainer (Windows): the plan on drive paths, "/" every drive,
    // and the environment PSEC is given for it
    {
        Str wdirs[] = {"C:/w", "C:/w/.git", "C:/w/.git/hooks", "C:/w/src", "C:/state",
                       "C:/state/sess", "C:/Users", "C:/Users/u", "C:/Users/u/AppData",
                       "C:/Users/u/AppData/Local", "C:/Users/u/AppData/Local/uv",
                       "C:/Users/u/AppData/Local/uv/cache", "C:/Windows"};
        for (iz i = 0; i < countof(wdirs); i++) {
            os_mkdirs(os, *a, wdirs[i]);
        }
        os_write(os, *a, "C:/w/.git/config", "[core]");
        os_write(os, *a, "C:/state/sess/plan.md", "p");
        os_write(os, *a, "C:/top.txt", "t");
        Guard wg = newguard(os, a, "C:/w", "C:/Users/u", {}, "C:/state/sess", 1);
        guarddeny(os, a, &wg, "C:/w/sec");  // missing, in a writable folder
        os_mkdirs(os, *a, "C:/Users/u/secret");
        guarddeny(os, a, &wg, "C:/Users/u/secret");  // holds nothing reachable: denied
        SbGuard wb = {};
        wb.g           = wg;
        wb.statereal   = "C:/state";
        wb.planfile    = "C:/state/sess/plan.md";
        wb.scratchreal = "C:/state/scratch/s1";
        wb.sandbox     = SANDBOX_BASECONTAINER;
        wb.caches      = push(a, wb.caches,
                              SbGuardPath{"C:/Users/u/AppData/Local/uv/cache", GUARDP_WRITABLE});
        wb.gitkeep     = push(a, wb.gitkeep, SbGuardPath{"C:/w/.git/config", GUARDP_FILE});
        wb.gitkeep     = push(a, wb.gitkeep, SbGuardPath{"C:/w/.git/hooks", GUARDP_DIR});
        wb.gitkeep     = push(a, wb.gitkeep, SbGuardPath{"C:/w/.git/commondir", GUARDP_FILE});

        SbGuard wback = sbguarddecode(a, sbguardencode(a, &wb));
        expect(t, "sandbox guard basecontainer", istr(a, wback.ok &&
               wback.sandbox==SANDBOX_BASECONTAINER), "1");

        Str drives[] = {"C:/"};
        Str want[] = {
            "rw C:\\w\n"
            "rw C:\\Users\\u\\AppData\\Local\\uv\\cache\n"
            "ro C:\\\n"
            "ro C:\\state\\sess\n"
            "ro C:\\w\\.git\\config\n"
            "ro C:\\w\\.git\\hooks\n"
            "deny C:\\w\\sec\n"
            "deny C:\\Users\\u\\secret\n"
            "deny C:\\w\\.git\\commondir\n"
            "list C:\\state\n"  // holds the session's records: git stats it
            "pin C:\\state\\scratch\\s1\n"
            "pin C:\\Users\\u\\AppData\\Local\\uv\\cache\n"
            "pin C:\\w\n"
            "pin C:\\w\\.git\n"
            "caps internetClient,privateNetworkClientServer,networkLoopback\n"
            "egress allow\n",
            "rw C:\\state\\sess\\plan.md\n"
            "rw C:\\Users\\u\\AppData\\Local\\uv\\cache\n"
            "ro C:\\\n"
            "ro C:\\state\\sess\n"
            "deny C:\\Users\\u\\secret\n"
            "list C:\\state\n"
            "pin C:\\state\\scratch\\s1\n"
            "pin C:\\Users\\u\\AppData\\Local\\uv\\cache\n"
            "caps internetClient,privateNetworkClientServer,networkLoopback\n"
            "egress allow\n",
            // Writable: each folder of the drive, but the state's
            "rw C:\\state\\sess\\plan.md\n"
            "rw C:\\w\n"
            "rw C:\\Users\n"
            "rw C:\\Windows\n"
            "ro C:\\\n"
            "ro C:\\state\\sess\n"
            "deny C:\\w\\sec\n"
            "deny C:\\Users\\u\\secret\n"
            "list C:\\state\n"
            "pin C:\\w\n"
            "pin C:\\Users\\u\n"   // above the denied folder, in a writable one
            "pin C:\\Users\n"
            "caps internetClient,privateNetworkClientServer,networkLoopback\n"
            "egress allow\n",
        };
        Str mnames2[] = {"build", "plan", "bypass"};
        for (iz m = 0; m < 3; m++) {
            SbGuard mg = wb;
            mg.mode = modes[m];
            SandboxPlan p = sandboxplan(a, &mg, 0);
            if (m == 0) {
                expect(t, "sandbox win plan", istr(a, sandboxallows(&p, "C:/w/src/a.c", 1) &&
                       !sandboxallows(&p, "C:/Windows/x", 1) &&
                       sandboxallows(&p, "D:/x", 0) && sandboxallows(&p, "c:/W/x", 1) &&
                       !sandboxallows(&p, "C:/w/.git/config", 1)), "1");
                b32 root = 0, git = 0;
                for (iz i = 0; i < p.pins.len; i++) {
                    root |= p.pins[i]=="C:/" || p.pins[i]=="C:" || p.pins[i]=="/";
                    git  |= p.pins[i]=="C:/w/.git";
                }
                expect(t, "sandbox win pins", istr(a, git && !root), "1");
            }
            PsecPolicy pol = sandboxpsec(a, os, &p, {drives, countof(drives)});
            expect(t, concat(a, "sandbox psec ", mnames2[m]), psecprofile(a, &pol), want[m]);
        }

        Str const nets[] = {
            "caps internetClient,privateNetworkClientServer,networkLoopback\negress allow\n",
            "caps internetClient,privateNetworkClientServer\negress allow\n",
            "caps networkLoopback\negress deny\n",
            "caps \negress deny\n",
        };
        for (i32 n = 0; n < countof(nets); n++) {
            SbGuard mg = wb;
            mg.net = n;
            SandboxPlan p   = sandboxplan(a, &mg, 0);
            PsecPolicy  pol = sandboxpsec(a, os, &p, {drives, countof(drives)});
            expect(t, concat(a, "sandbox psec network ", sbnetnames[n]),
                   istr(a, endswith(psecprofile(a, &pol), nets[n])), "1");
        }

        // Paths as PSEC takes them: past 247 characters, the extended form
        Str seg = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";  // 64
        Str lng = concat(a, concat(a, concat(a, concat(a, "C:/", seg), "/"), seg), "/");
        lng = concat(a, concat(a, concat(a, lng, seg), "/"), seg);
        Str lw  = psecpath(a, lng);
        expect(t, "psecpath", psecpath(a, "C:/a/b"), "C:\\a\\b");
        expect(t, "psecpath unc", psecpath(a, "//h/s/x"), "\\\\h\\s\\x");
        expect(t, "psecpath long", istr(a, startswith(lw, "\\\\?\\C:\\aaa") &&
               lw.len==lng.len+4 && find(lw, "/")<0), "1");
        Str ul = psecpath(a, concat(a, "//h/s/", cuthead(lng, 3)));
        expect(t, "psecpath long unc", istr(a, startswith(ul, "\\\\?\\UNC\\h\\s\\aaa")), "1");

        // The encoding, byte for byte the spike's (notes/basecontainer-spike)
        PsecPolicy gp = {};
        Str grw[]  = {"C:\\w", "C:\\t"};
        Str gro[]  = {"C:\\", "C:\\w\\.git\\config"};
        Str gdeny[] = {"C:\\w\\.git\\commondir"};
        gp.rw     = {grw, countof(grw)};
        gp.ro     = {gro, countof(gro)};
        gp.deny   = {gdeny, countof(gdeny)};
        gp.caps   = psecnetcaps[SBNET_FULL];
        gp.egress = 1;
        static u8 const gold[] =
            "\x20\x00\x00\x00\x50\x53\x45\x43\x16\x00\x2c\x00\x04\x00\x10\x00"
            "\x00\x00\x00\x00\x14\x00\x18\x00\x1c\x00\x20\x00\x00\x00\x00\x00"
            "\x18\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
            "\x1c\x00\x00\x00\x58\x00\x00\x00\x78\x00\x00\x00\xa0\x00\x00\x00"
            "\xc8\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x39\x00\x00\x00"
            "internetClient,privateNetworkClientServer,networkLoopback"
            "\x00\x00\x00\x02\x00\x00\x00"
            "\x08\x00\x00\x00\x10\x00\x00\x00\x04\x00\x00\x00" "C:\\w"
            "\x00\x00\x00\x00\x04\x00\x00\x00" "C:\\t\x00\x00\x00\x00"
            "\x02\x00\x00\x00\x08\x00\x00\x00\x0c\x00\x00\x00\x03\x00\x00\x00"
            "C:\\\x00\x10\x00\x00\x00" "C:\\w\\.git\\config\x00\x00\x00\x00\x01\x00\x00\x00"
            "\x04\x00\x00\x00\x13\x00\x00\x00" "C:\\w\\.git\\commondir\x00\x0c\x00\x10\x00"
            "\x00\x00\x08\x00\x00\x00\x00\x00\x0c\x00\x00\x00\x00\x00\x00\x00"
            "\x18\x00\x00\x00\x00\x00\x00\x00\x0a\x00\x08\x00\x04\x00\x00\x00"
            "\x00\x00\x00\x00\x00\x00\x00\x00\x10\x00\x00\x00\x01\x00\x00\x00";
        Str enc = psecencode(a, &gp);
        expect(t, "psecencode", istr(a, enc==Str{(u8 *)gold, countof(gold)-1}), "1");

        // With a listed folder, policy 1.1 and its fs_enumerate
        PsecPolicy lp = {};
        Str lrw[] = {"C:\\s\\w"};
        Str lro[] = {"C:\\"};
        Str lls[] = {"C:\\s"};
        lp.rw     = {lrw, countof(lrw)};
        lp.ro     = {lro, countof(lro)};
        lp.listed = {lls, countof(lls)};
        lp.caps   = "internetClient";
        lp.egress = 1;
        static u8 const gold2[] =
            "\x20\x00\x00\x00\x50\x53\x45\x43\x16\x00\x2c\x00\x04\x00\x10\x00"
            "\x00\x00\x00\x00\x14\x00\x18\x00\x00\x00\x20\x00\x24\x00\x00\x00"
            "\x18\x00\x00\x00\x01\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00"
            "\x1c\x00\x00\x00\x2c\x00\x00\x00\x3c\x00\x00\x00\x00\x00\x00\x00"
            "\x68\x00\x00\x00\x40\x00\x00\x00\x00\x00\x00\x00\x0e\x00\x00\x00"
            "internetClient\x00\x00"
            "\x01\x00\x00\x00\x04\x00\x00\x00\x06\x00\x00\x00" "C:\\s"
            "\\w\x00\x00\x01\x00\x00\x00\x04\x00\x00\x00\x03\x00\x00\x00"
            "C:\\\x00\x01\x00\x00\x00\x04\x00\x00\x00\x04\x00\x00\x00"
            "C:\\s\x00\x00\x0c\x00\x10\x00\x00\x00\x08\x00\x00\x00"
            "\x00\x00\x00\x00\x00\x00\x00\x00\x12\x00\x00\x00\x00\x00\x00\x00"
            "\x18\x00\x00\x00\x00\x00\x00\x00\x0a\x00\x08\x00\x04\x00\x00\x00"
            "\x00\x00\x00\x00\x00\x00\x00\x00\x10\x00\x00\x00\x01\x00\x00\x00";
        Str lenc = psecencode(a, &lp);
        expect(t, "psecencode listed", istr(a, lenc==Str{(u8 *)gold2, countof(gold2)-1}), "1");
    }
}

// Tools' caches (sandboxcacheenv): each variable leads into the
// repository's own folder, unless the run's value or the tool's default
// is writable; Hugging Face's home and installed browsers pinned; NuGet
// and Maven read the user's own as a fallback.
static void test_sandboxcache(Test *t)
{
    Arena *a  = &t->perm;
    Os    *os = newos(a, 1<<20);
    Str dirs[] = {"/w", "/home/u", "/home/u/.cache", "/home/u/.cache/ms-playwright",
                  "/home/u/.cache/uvshared", "/home/u/.m2/repository",
                  "/home/u/.nuget/packages", "/home/u/.ccache", "/state/sess",
                  "/state/cache/k1", "/xdgconf/ccache"};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    os_write(os, *a, "/home/u/.ccache/ccache.conf", "max_size = 1G\n");
    os_write(os, *a, "/xdgconf/ccache/ccache.conf", "max_size = 2G\n");

    SbGuard bg = {};
    bg.g         = newguard(os, a, "/w", "/home/u", {}, "/state/sess", 0);
    bg.statereal = "/state";
    bg.sandbox   = SANDBOX_SEATBELT;
    bg.caches    = push(a, bg.caches, SbGuardPath{"/home/u/.cache/uvshared", GUARDP_WRITABLE});
    bg.cachedir  = "/state/cache/k1";
    SandboxPlan p = sandboxplan(a, &bg, 0);

    auto envof = [&](Slice<Str> vars) { return vars; };
    Slice<Str> base = {};
    base = push(a, base, Str("HOME=/home/u"));
    base = push(a, base, Str("PATH=/usr/bin"));
    auto run = [&](Slice<Str> env, i32 on, SandboxPlan *pp) {
        return sbcachesfor(os, a, pp, env, on, on==SBC_MAC ? Str("/var/folders/x/C") : Str{},
                           "/Users/u");
    };
    auto get = [&](Slice<Str> env, Str name) { return envget(env, name, 0); };

    // Linux, nothing set: every cache moves, but what is read in place
    {
        Slice<Str> got = run(envof(base), SBC_LINUX, &p);
        expect(t, "sbcache xdg", get(got, "XDG_CACHE_HOME"), "/state/cache/k1/xdg");
        expect(t, "sbcache uv", get(got, "UV_CACHE_DIR"), "/state/cache/k1/uv");
        expect(t, "sbcache pip", get(got, "PIP_CACHE_DIR"), "/state/cache/k1/pip");
        expect(t, "sbcache go build", get(got, "GOCACHE"), "/state/cache/k1/go/build");
        expect(t, "sbcache go mod", get(got, "GOMODCACHE"), "/state/cache/k1/go/mod");
        expect(t, "sbcache cargo", get(got, "CARGO_HOME"), "/state/cache/k1/cargo");
        expect(t, "sbcache gradle", get(got, "GRADLE_USER_HOME"), "/state/cache/k1/gradle");
        expect(t, "sbcache clang", get(got, "CLANG_MODULE_CACHE_PATH"),
               "/state/cache/k1/clang/ModuleCache");
        expect(t, "sbcache hf home pinned", get(got, "HF_HOME"), "/home/u/.cache/huggingface");
        expect(t, "sbcache hf hub", get(got, "HF_HUB_CACHE"), "/state/cache/k1/huggingface/hub");
        expect(t, "sbcache playwright pinned", get(got, "PLAYWRIGHT_BROWSERS_PATH"),
               "/home/u/.cache/ms-playwright");
        expect(t, "sbcache cypress moved", get(got, "CYPRESS_CACHE_FOLDER"),
               "/state/cache/k1/cypress");
        // ccache: the legacy ~/.ccache, with its configuration kept
        expect(t, "sbcache ccache", get(got, "CCACHE_DIR"), "/state/cache/k1/ccache");
        expect(t, "sbcache ccache conf", get(got, "CCACHE_CONFIGPATH"),
               "/home/u/.ccache/ccache.conf");
        expect(t, "sbcache ccache tmp", get(got, "CCACHE_TEMPDIR"),
               "/state/cache/k1/ccache/tmp");
        expect(t, "sbcache nuget fallback", get(got, "NUGET_FALLBACK_PACKAGES"),
               "/home/u/.nuget/packages");
        expect(t, "sbcache nuget scratch", get(got, "NUGET_SCRATCH"),
               "/state/cache/k1/nuget/scratch");
        expect(t, "sbcache hf modules", get(got, "HF_MODULES_CACHE"),
               "/state/cache/k1/huggingface/modules");
        expect(t, "sbcache yarn", get(got, "YARN_CACHE_FOLDER"), "");
        expect(t, "sbcache maven", get(got, "MAVEN_OPTS"),
               "-Dmaven.repo.local=/state/cache/k1/maven "
               "-Dmaven.repo.local.tail=/home/u/.m2/repository");
        expect(t, "sbcache path kept", get(got, "PATH"), "/usr/bin");
    }

    // What the run names: kept if writable (the workspace, a writable
    // folder), else moved; a value that is no path left alone
    {
        Slice<Str> env = envof(base);
        env = push(a, env, Str("UV_CACHE_DIR=/w/.uvc"));
        env = push(a, env, Str("GOCACHE=/home/u/gob"));
        env = push(a, env, Str("PIP_CACHE_DIR=/home/u/.cache/uvshared/pip"));
        env = push(a, env, Str("PLAYWRIGHT_BROWSERS_PATH=0"));
        env = push(a, env, Str("MAVEN_ARGS=-B -Dmaven.repo.local=/m2"));
        env = push(a, env, Str("XDG_CONFIG_HOME=/xdgconf"));
        env = push(a, env, Str("CCACHE_DIR=/home/u/cc"));
        Slice<Str> got = run(env, SBC_LINUX, &p);
        expect(t, "sbcache kept workspace", get(got, "UV_CACHE_DIR"), "/w/.uvc");
        expect(t, "sbcache kept writable", get(got, "PIP_CACHE_DIR"),
               "/home/u/.cache/uvshared/pip");
        expect(t, "sbcache moved", get(got, "GOCACHE"), "/state/cache/k1/go/build");
        expect(t, "sbcache not a path", get(got, "PLAYWRIGHT_BROWSERS_PATH"), "0");
        expect(t, "sbcache maven named", get(got, "MAVEN_OPTS"), "");
        // A CCACHE_DIR set names its configuration, missing: none
        expect(t, "sbcache ccache named", get(got, "CCACHE_DIR"), "/state/cache/k1/ccache");
        expect(t, "sbcache ccache named conf", get(got, "CCACHE_CONFIGPATH"), "");
    }

    // A writable XDG_CACHE_HOME stays, and so then does all that follows
    // it, with nothing set; a writable default pinned as XDG moves
    {
        SbGuard wg = bg;
        wg.caches = push(a, wg.caches, SbGuardPath{"/home/u/.cache", GUARDP_WRITABLE});
        SandboxPlan wp = sandboxplan(a, &wg, 0);
        Slice<Str> got = run(envof(base), SBC_LINUX, &wp);
        expect(t, "sbcache xdg writable", get(got, "XDG_CACHE_HOME"), "");
        expect(t, "sbcache uv follows", get(got, "UV_CACHE_DIR"), "");
        expect(t, "sbcache hf follows", get(got, "HF_HOME"), "");
        expect(t, "sbcache gomod still", get(got, "GOMODCACHE"), "/state/cache/k1/go/mod");

        Slice<Str> env = envof(base);
        env = push(a, env, Str("UV_CACHE_DIR=/home/u/.cache/uvshared"));
        got = run(env, SBC_LINUX, &p);
        expect(t, "sbcache writable default", get(got, "UV_CACHE_DIR"),
               "/home/u/.cache/uvshared");
    }

    // ccache's configuration in XDG's, as it reads it with no ~/.ccache
    {
        Os *o2 = newos(a, 1<<16);
        os_mkdirs(o2, *a, "/home/v/.config/ccache");
        os_mkdirs(o2, *a, "/state/cache/k1");
        os_mkdirs(o2, *a, "/w");
        os_write(o2, *a, "/home/v/.config/ccache/ccache.conf", "x");
        SbGuard vg = bg;
        vg.g = newguard(o2, a, "/w", "/home/v", {}, "/state/sess", 0);
        SandboxPlan vp = sandboxplan(a, &vg, 0);
        Slice<Str> env = {};
        env = push(a, env, Str("HOME=/home/v"));
        Slice<Str> got = sbcachesfor(o2, a, &vp, env, SBC_LINUX, {}, {});
        expect(t, "sbcache ccache xdg conf", get(got, "CCACHE_CONFIGPATH"),
               "/home/v/.config/ccache/ccache.conf");
        expect(t, "sbcache no m2 tail", get(got, "MAVEN_OPTS"),
               "-Dmaven.repo.local=/state/cache/k1/maven");
        expect(t, "sbcache no nuget fallback", get(got, "NUGET_FALLBACK_PACKAGES"), "");
    }

    // MAVEN_OPTS added to
    {
        Slice<Str> env = envof(base);
        env = push(a, env, Str("MAVEN_OPTS=-Xmx1g"));
        Slice<Str> got = run(env, SBC_LINUX, &p);
        expect(t, "sbcache maven opts", get(got, "MAVEN_OPTS"),
               "-Xmx1g -Dmaven.repo.local=/state/cache/k1/maven "
               "-Dmaven.repo.local.tail=/home/u/.m2/repository");
    }

    // A user's deny over the state directory leaves the repository's
    // caches open, as the session's own folders there
    {
        SbGuard dg = bg;
        guarddeny(os, a, &dg.g, "/state");
        SandboxPlan dp = sandboxplan(a, &dg, 0);
        expect(t, "sbcache denied state", istr(a, sandboxallows(&dp, "/state/cache/k1/uv/x", 1) &&
               sandboxallows(&dp, "/state/cache/k1/uv/x", 0) &&
               !sandboxallows(&dp, "/state/cache/k2/x", 1)), "1");
    }

    // macOS: the system's caches, and clang's in DARWIN_USER_CACHE_DIR
    {
        Slice<Str> got = run(envof(base), SBC_MAC, &p);
        expect(t, "sbcache mac clang", get(got, "CLANG_MODULE_CACHE_PATH"),
               "/state/cache/k1/clang/ModuleCache");
        expect(t, "sbcache mac go", get(got, "GOCACHE"), "/state/cache/k1/go/build");
        expect(t, "sbcache mac brew", get(got, "HOMEBREW_CACHE"), "/state/cache/k1/homebrew");
        expect(t, "sbcache mac swiftpm", get(got, "SWIFTPM_MODULECACHE_OVERRIDE"),
               "/state/cache/k1/clang/ModuleCache");
        expect(t, "sbcache linux no swiftpm",
               get(run(envof(base), SBC_LINUX, &p), "SWIFTPM_MODULECACHE_OVERRIDE"), "");
    }

    // Xcode's two files (sbxcode), by the account's home, not HOME
    {
        SandboxPlan xp  = sandboxplan(a, &bg, 0);
        Slice<Str>  got = run(envof(base), SBC_MAC, &xp);
        expect(t, "sbxcode files", istr(a, xp.files.len), "2");
        Str plist = xp.files[0].data, conf = xp.files[1].data;
        expect(t, "sbxcode names", istr(a, xp.files[0].path==get(got, "XCODE_USER_DEFAULTS_FILE") &&
               xp.files[1].path==get(got, "XCODE_XCCONFIG_FILE") &&
               within("/state/cache/k1/xcode", xp.files[0].path, 0)), "1");
        expect(t, "sbxcode defaults", istr(a, find(plist, "<key>IDECustomDerivedDataLocation</key>"
               "<string>/state/cache/k1/xcode/DerivedData</string>")>0 &&
               find(plist, "<string>/state/cache/k1/xcode/swiftpm</string>")>0 &&
               find(plist, "<key>IDEPackageSupportDisableManifestSandbox</key><true/>")>0), "1");
        expect(t, "sbxcode settings", conf,
               "SDK_STAT_CACHE_DIR = /state/cache/k1/xcode\n"
               "COMPILATION_CACHE_CAS_PATH = /state/cache/k1/xcode/CompilationCache.noindex\n"
               "ENABLE_USER_SCRIPT_SANDBOXING = NO\n"
               "SWIFTC_DISABLE_SANDBOX = YES\n");

        // Linux has none
        SandboxPlan lp = sandboxplan(a, &bg, 0);
        got = run(envof(base), SBC_LINUX, &lp);
        expect(t, "sbxcode linux", istr(a, lp.files.len + get(got, "XCODE_XCCONFIG_FILE").len), "0");

        // The user's own: settings inside ours, defaults theirs
        Slice<Str> env = envof(base);
        env = push(a, env, Str("XCODE_XCCONFIG_FILE=/home/u/my.xcconfig"));
        env = push(a, env, Str("XCODE_USER_DEFAULTS_FILE=/home/u/d.plist"));
        SandboxPlan op = sandboxplan(a, &bg, 0);
        got = run(env, SBC_MAC, &op);
        expect(t, "sbxcode the user's", istr(a, op.files.len==1 &&
               startswith(op.files[0].data, "#include \"/home/u/my.xcconfig\"\nSDK_STAT") &&
               get(got, "XCODE_XCCONFIG_FILE")==op.files[0].path &&
               get(got, "XCODE_USER_DEFAULTS_FILE")=="/home/u/d.plist"), "1");
        env = envof(base);
        env = push(a, env, Str("XCODE_XCCONFIG_FILE=/home/u/$(A).xcconfig"));
        SandboxPlan qp = sandboxplan(a, &bg, 0);
        got = run(env, SBC_MAC, &qp);
        expect(t, "sbxcode odd path", get(got, "XCODE_XCCONFIG_FILE"), "/home/u/$(A).xcconfig");

        // Where the user lets programs write DerivedData, and in Bypass,
        // it stays; no sandbox starts in this one either way
        SbGuard dg = bg;
        os_mkdirs(os, *a, "/Users/u/Library/Developer/Xcode/DerivedData");
        dg.caches = push(a, dg.caches, SbGuardPath{"/Users/u/Library/Developer/Xcode/DerivedData",
                                                   GUARDP_WRITABLE});
        SandboxPlan dp = sandboxplan(a, &dg, 0);
        run(envof(base), SBC_MAC, &dp);
        expect(t, "sbxcode writable", istr(a, find(dp.files[0].data, "DerivedData")<0 &&
               find(dp.files[0].data, "swiftpm<")>0 && find(dp.files[1].data, "CompilationC")<0 &&
               find(dp.files[1].data, "SDK_STAT")>=0), "1");
        SbGuard yg = bg;
        yg.mode = GUARD_BYPASS;
        os_mkdirs(os, *a, "/var/folders/x/C");
        SandboxPlan yp = sandboxplan(a, &yg, 0);
        run(envof(base), SBC_MAC, &yp);
        expect(t, "sbxcode bypass", yp.files[1].data,
               "ENABLE_USER_SCRIPT_SANDBOXING = NO\nSWIFTC_DISABLE_SANDBOX = YES\n");

        // The two places among the user's caches
        Str err = {};
        xp.xcdia   = "/Users/\xc3\xbc/C/m/L";
        xp.xcstamp = "/var/M/S";
        Str prof = sandboxsbpl(a, &xp, {}, &err);
        expect(t, "sbxcwrites", istr(a, sbhas(prof,
               "(allow file-write-create file-write-data file-write-times\n"
               "  (require-all (vnode-type REGULAR-FILE) (subpath \"/Users/\xc3\xbc/C/m/L\") "
               "(regex #\"^............../[^/]+\\.dia$\")))") &&
               sbhas(prof, "(require-all (vnode-type REGULAR-FILE) (literal \"/var/M/S\"))") &&
               sbhas(prof, "(require-all (vnode-type DIRECTORY) (literal \"/Users/\xc3\xbc/C\"))")), "1");
        SandboxPlan zp = sandboxplan(a, &bg, 0);
        expect(t, "sbxcwrites none", istr(a, sbhas(sandboxsbpl(a, &zp, {}, &err),
                                                   "vnode-type REGULAR-FILE")), "0");
        zp.xcstamp = "/var/M\n/S";
        expect(t, "sbxcwrites control", istr(a, sandboxsbpl(a, &zp, {}, &err).len), "0");
    }

    // Bypass: everything writable, nothing changed; no folder, likewise
    {
        SbGuard yg = bg;
        yg.mode = GUARD_BYPASS;
        SandboxPlan yp = sandboxplan(a, &yg, 0);
        Slice<Str> got = run(envof(base), SBC_LINUX, &yp);
        expect(t, "sbcache bypass", istr(a, got.len), istr(a, base.len));
        SbGuard ng = bg;
        ng.cachedir = {};
        SandboxPlan np = sandboxplan(a, &ng, 0);
        got = run(envof(base), SBC_LINUX, &np);
        expect(t, "sbcache none", istr(a, got.len), istr(a, base.len));
        expect(t, "sbcache mkdirs", istr(a, p.mkdirs.len && p.mkdirs[p.mkdirs.len-1]=="/state/cache/k1"), "1");
    }

    // Windows: backslashes, LOCALAPPDATA's defaults, names in any case
    {
        Str wdirs[] = {"C:/w", "C:/Users/u/AppData/Local", "C:/state/sess",
                       "C:/state/cache/k1", "C:/Users/u/.nuget/packages"};
        for (iz i = 0; i < countof(wdirs); i++) {
            os_mkdirs(os, *a, wdirs[i]);
        }
        SbGuard wb = {};
        wb.g         = newguard(os, a, "C:/w", "C:/Users/u", {}, "C:/state/sess", 1);
        wb.statereal = "C:/state";
        wb.sandbox   = SANDBOX_BASECONTAINER;
        wb.cachedir  = "C:/state/cache/k1";
        SandboxPlan wp = sandboxplan(a, &wb, 0);
        Slice<Str> env = {};
        env = push(a, env, Str("USERPROFILE=C:\\Users\\u"));
        env = push(a, env, Str("LOCALAPPDATA=C:\\Users\\u\\AppData\\Local"));
        env = push(a, env, Str("uv_cache_dir=C:\\w\\uvc"));
        Slice<Str> got = sbcachesfor(os, a, &wp, env, SBC_WIN, {}, {});
        auto wget = [&](Str name) { return envget(got, name, 1); };
        expect(t, "sbcache win xdg", wget("XDG_CACHE_HOME"), "C:\\state\\cache\\k1\\xdg");
        expect(t, "sbcache win uv kept", wget("UV_CACHE_DIR"), "C:\\w\\uvc");
        expect(t, "sbcache win pip", wget("PIP_CACHE_DIR"), "C:\\state\\cache\\k1\\pip");
        expect(t, "sbcache win nuget", wget("NUGET_PACKAGES"),
               "C:\\state\\cache\\k1\\nuget\\packages");
        expect(t, "sbcache win nuget fallback", wget("NUGET_FALLBACK_PACKAGES"),
               "C:\\Users\\u\\.nuget\\packages");
        expect(t, "sbcache win brew", wget("HOMEBREW_CACHE"), "");
        expect(t, "sbcache win maven", wget("MAVEN_OPTS"),
               "\"-Dmaven.repo.local=C:\\state\\cache\\k1\\maven\"");

        // sbresolve: Windows' realpath spelling made the plan's, a missing
        // path under a drive's root or a share's never resolved above it
        os->winreal = 1;
        os_mkdirs(os, *a, "C:/");
        expect(t, "sbresolve win drive", sbresolve(os, a, "C:\\missing\\x", 1),
               "C:/missing/x");
        expect(t, "sbresolve win real", sbresolve(os, a, "C:\\w\\uvc\\y", 1),
               "C:/w/uvc/y");
        expect(t, "sbresolve win share", sbresolve(os, a, "\\\\h\\s\\x", 1), "");
        got = sbcachesfor(os, a, &wp, env, SBC_WIN, {}, {});
        expect(t, "sbcache win real uv kept", wget("UV_CACHE_DIR"), "C:\\w\\uvc");
        os->winreal = 0;

        // Maven, its folder's path with a space: quoted, as mvn.cmd
        // passes it whole
        os_mkdirs(os, *a, "C:/st ate/cache/k1");
        SbGuard sb = wb;
        sb.statereal = "C:/st ate";
        sb.cachedir  = "C:/st ate/cache/k1";
        SandboxPlan sp = sandboxplan(a, &sb, 0);
        got = sbcachesfor(os, a, &sp, env, SBC_WIN, {}, {});
        expect(t, "sbcache win maven space", wget("MAVEN_OPTS"),
               "\"-Dmaven.repo.local=C:\\st ate\\cache\\k1\\maven\"");
        // ... and elsewhere none, which mvn would split
        SbGuard pb = bg;
        os_mkdirs(os, *a, "/st ate/cache/k1");
        pb.statereal = "/st ate";
        pb.cachedir  = "/st ate/cache/k1";
        SandboxPlan pp = sandboxplan(a, &pb, 0);
        expect(t, "sbcache posix maven space",
               get(run(envof(base), SBC_LINUX, &pp), "MAVEN_OPTS"), "");
    }
}
