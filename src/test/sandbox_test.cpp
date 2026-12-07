// The OS sandbox's plan (sandbox.cpp): the guard file's sandbox fields,
// what the plan lets programs write and read in each mode, that the hook
// agrees with it about writes, and the Seatbelt profile.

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
                  "/tmp/p/other", "/cache", "/gd", "/cfg", "/out"};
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

    BashGuard bg = {};
    bg.g           = g;
    bg.config      = push(a, bg.config, Str("/cfg/prospero.ini"));
    bg.statelex    = "/state";
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchlex  = "/tmp/p/me";
    bg.scratchreal = "/tmp/p/me";
    bg.keys        = push(a, bg.keys, Str("/cfg/api.key"));
    bg.sandbox     = SANDBOX_SEATBELT;
    bg.temps       = push(a, bg.temps, Str("/tmp"));
    bg.caches      = push(a, bg.caches, BashGuardPath{"/cache", GUARDP_CACHE});
    bg.gitdirs     = push(a, bg.gitdirs, Str("/gd"));
    bg.gitkeep     = push(a, bg.gitkeep, BashGuardPath{"/w/.git/config", GUARDP_FILE});
    bg.gitkeep     = push(a, bg.gitkeep, BashGuardPath{"/w/.git/hooks", GUARDP_DIR});
    bg.sockets     = push(a, bg.sockets, BashGuardPath{"/state/run", GUARDP_DIR});
    bg.sockets     = push(a, bg.sockets, BashGuardPath{"22", GUARDP_TCP});
    bg.sockets     = push(a, bg.sockets, BashGuardPath{"/tmp/prospero-501-", GUARDP_PREFIX});
    bg.peers       = "/tmp/p";

    // The guard file carries the sandbox's fields
    {
        Str       data = bashguardencode(a, &bg);
        BashGuard back = bashguarddecode(a, data);
        expect(t, "sandbox guard round trip", istr(a, back.ok), "1");
        expect(t, "sandbox guard round trip again", bashguardencode(a, &back), data);
        expect(t, "sandbox guard backend", istr(a, back.sandbox), istr(a, SANDBOX_SEATBELT));
        expect(t, "sandbox guard socket kind", istr(a, back.sockets[2].kind),
               istr(a, GUARDP_PREFIX));
        BashGuard odd = bg;
        odd.sbdetail = "/usr/bin/bwrap 0.11.0";
        odd.sandbox  = SANDBOX_BWRAP;
        odd.sbfail   = 1;
        BashGuard oback = bashguarddecode(a, bashguardencode(a, &odd));
        expect(t, "sandbox guard bwrap", istr(a, oback.ok && oback.sandbox==SANDBOX_BWRAP &&
               oback.sbfail && oback.sbdetail=="/usr/bin/bwrap 0.11.0"), "1");

        // An engine older than its binary writes version 2: no sandbox
        Buf v2(a, 256);
        Str f[] = {"prospero-bash-guard 2", "mode", "build", "cwd", "/w", "home", "/h",
                   "win", "0", "roots", "0", "holes", "0", "config", "0", "state",
                   "/s", "/s", "plan", "", "scratch", "", "", "keys", "0", "end"};
        for (iz i = 0; i < countof(f); i++) {
            bashfield(&v2, f[i]);
        }
        BashGuard old = bashguarddecode(a, finish(&v2));
        expect(t, "sandbox guard v2", istr(a, old.ok && old.sandbox==SANDBOX_OFF), "1");
    }

    // What programs may write, and read, in each mode; and the hook's
    // own verdict on a script's write agrees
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
        {"/gd/x",                    "1", "0", "1"},
        {"/cfg/prospero.ini",        "0", "0", "1"},
        {"/cfg/api.key",             "0", "0", "0"},
        {"/out/x",                   "0", "0", "1"},
    };
    i32 modes[] = {BASHG_BUILD, BASHG_PLAN, BASHG_BYPASS};
    Str mnames[] = {"build", "plan", "bypass"};
    for (iz m = 0; m < countof(modes); m++) {
        BashGuard mg = bg;
        mg.mode = modes[m];
        SandboxPlan p = sandboxplan(a, &mg, 0);
        for (iz i = 0; i < countof(writes); i++) {
            Str want = m==0 ? writes[i].build : m==1 ? writes[i].plan : writes[i].bypass;
            Str name = concat(a, concat(a, concat(a, "sandbox write ", mnames[m]), " "),
                              writes[i].path);
            expect(t, name, istr(a, sandboxallows(&p, writes[i].path, 1)), want);
            Str hook = bashguardcheck(os, *a, &mg, BASHG_WRITE, writes[i].path)==BASHG_ALLOW
                       ? Str("1") : Str("0");
            expect(t, concat(a, name, " (hook)"), hook, want);
        }

        // Reads: anywhere but the denies, the state and secrets
        struct { Str path, want; } reads[] = {
            {"/out/x", "1"}, {"/w/sec/x", "0"}, {"/w/sec/open/x", "1"},
            {"/state/other", "0"}, {"/state/sess/events.jsonl", "1"},
            {"/state/sess/plan.md", "1"}, {"/cfg/api.key", "0"},
            {"/cfg/prospero.ini", "1"}, {"/w/wt/x", "1"},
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
        expect(t, concat(a, "sandbox profile forms ", mnames[m]), sbforms(prof), "ok");
        expect(t, concat(a, "sandbox profile prefs ", mnames[m]),
               istr(a, sbhas(prof, "(deny user-preference-write)")), m==2 ? "0" : "1");
    }

    // Build's profile in detail
    {
        BashGuard   mg = bg;
        SandboxPlan p  = sandboxplan(a, &mg, 0);
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl base", istr(a, sbhas(prof,
               "(deny file-write* file-link (subpath \"/\"))\n")), "1");
        expect(t, "sbpl workspace", istr(a, sbhas(prof,
               "(allow file-write* file-link (subpath \"/w\"))\n")), "1");
        expect(t, "sbpl git fold", istr(a, sbhas(prof,
               "(deny file-write* file-link (subpath \"/w/.git/hooks\") (require-all "
               "(subpath \"/w/.git\") (regex #\"^......./[Hh][Oo][Oo][Kk][Ss](/|$)\")))\n")),
               "1");
        expect(t, "sbpl state read", istr(a, sbhas(prof,
               "(deny file-read-data file-clone (subpath \"/state\"))\n")), "1");
        expect(t, "sbpl session read", istr(a, sbhas(prof,
               "(allow file-read-data file-clone (subpath \"/state/sess\"))\n")), "1");
        expect(t, "sbpl socket dir", istr(a, sbhas(prof,
               "(remote unix-socket (subpath \"/state/run\"))")), "1");
        expect(t, "sbpl socket prefix", istr(a, sbhas(prof,
               "(remote unix-socket (require-all (subpath \"/tmp\") "
               "(regex #\"^..../prospero-501-\")))")), "1");
        expect(t, "sbpl pin workspace", istr(a, sbhas(prof,
               "(deny file-write-unlink (literal \"/w\"))\n")), "1");
        expect(t, "sbpl pin git", istr(a, sbhas(prof,
               "(deny file-write-unlink (literal \"/w/.git\"))\n")), "1");
        expect(t, "sbpl ps", istr(a, sbhas(prof, "(with no-sandbox)")), "1");

        // The order: the hard denies come after every allow
        iz allow = 0, deny = 0;
        for (iz i = 0; i+30 < prof.len; i++) {
            Str at = cuthead(prof, i);
            if (startswith(at, "(allow file-write* file-link (subpath \"/w\")")) allow = i;
            if (startswith(at, "(deny file-write* file-link (literal \"/w/.git/config\")")) deny = i;
        }
        expect(t, "sbpl git after workspace", istr(a, allow && deny>allow), "1");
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

        BashGuard mg = bg;
        GuardRoot r = {"/w\nx", "/w\nx", 0, 0, 0};
        mg.g.roots = push(a, mg.g.roots, r);
        SandboxPlan p = sandboxplan(a, &mg, 0);
        Str err  = {};
        Str prof = sandboxsbpl(a, &p, {}, &err);
        expect(t, "sbpl control char", istr(a, prof.len), "0");
        expect(t, "sbpl control char err", err, "a path holds a control character");

        BashGuard qg = bg;
        GuardRoot q = {"/q/a\"b\\c", "/q/a\"b\\c", 0, 0, 0};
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
            SandboxBuild b       = {&scratch, {}};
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
        BashGuard mg = bg;
        for (i32 i = 0; i < 300; i++) {
            Str path = concat(a, "/w/g", istr(a, i));
            GuardRoot r = {path, path, 0, 0, 0};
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
    for (i32 m = 0; m < 3; m++) {
        BashGuard mg = bg;
        mg.mode     = modes[m];
        mg.sandbox  = SANDBOX_BWRAP;
        mg.sbdetail = "/usr/bin/bwrap 0.11.1 fence=scope landlock=8";
        mg.runtime  = push(a, mg.runtime, BashGuardPath{"/run/user/501", GUARDP_RUNDIR});
        mg.runtime  = push(a, mg.runtime, BashGuardPath{"/run/user/501/gnupg", GUARDP_KEEP});
        // A service's socket folder that isn't there: no mount point,
        // which bwrap could not make under a read-only mount, and would
        // leave behind under a writable one
        mg.sockets  = push(a, mg.sockets, BashGuardPath{"/home/.colima", GUARDP_DIR});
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
                startswith(q, "/tmp/prospero-")) {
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
                within("/proc", q, 0)) {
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
            b32 gap = 0;  // the hook's (weak denies where programs write)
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
            // What the hook alone holds under Landlock: git's, the hole,
            // the user's deny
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
}
