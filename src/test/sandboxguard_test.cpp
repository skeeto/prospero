// The guard file (sandboxguard.cpp) the engine hands `prospero --sandbox`,
// on the virtual file system, and the check of git's control files.

static void test_sandboxguard(Test *t)
{
    Arena *a = &t->perm;

    Os *os = newos(a, 1<<20);
    Str dirs[] = {"/w", "/w/sec", "/w/sec/open", "/w/src", "/w/wt", "/out", "/grant",
                  "/rgrant", "/state", "/state/sess", "/scr", "/cfg"};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    os_write(os, *a, "/w/sec/key", "k");
    os_write(os, *a, "/cfg/prospero.ini", "x");
    os_write(os, *a, "/out/file", "o");
    os_write(os, *a, "/w/src/a.c", "c");
    os_write(os, *a, "/state/sess/plan.md", "p");
    os_write(os, *a, "/state/other", "s");
    os_write(os, *a, "/cfg/api.key", "k");
    vlink(os, "/w/st", "/state");      // into Prospero's state
    vlink(os, "/w/away", "/out");      // leads out of the workspace
    vlink(os, "/w/ini", "/cfg/prospero.ini");
    vlink(os, "/w/dang", "/out/new");  // to something missing
    vlink(os, "/w/hop", "/w/dang");    // to a link to something missing
    vlink(os, "/w/rel", "src/a.c");    // relative, inside

    Guard g = newguard(os, a, "/w", "/home/u", {}, "/state/sess", 0);
    guardadd(os, a, &g, "/grant", ROOT_HIDDEN);
    guardadd(os, a, &g, "/rgrant", ROOT_HIDDEN|ROOT_READ);
    guarddeny(os, a, &g, "/w/sec");
    guardadd(os, a, &g, "/w/sec/open", ROOT_HIDDEN);  // a grant reopens it
    guardhole(os, a, &g, "/w/wt");  // another session's worktree

    SbGuard bg = {};
    bg.g           = g;
    bg.config      = push(a, bg.config, Str("/cfg/prospero.ini"));
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchreal = "/scr";
    bg.keys        = push(a, bg.keys, Str("/cfg/api.key"));
    bg.configdirs  = push(a, bg.configdirs, Str("/cfg/plugins"));

    // The file round trips, and a damaged one is refused
    {
        Str       data = sbguardencode(a, &bg);
        SbGuard back = sbguarddecode(a, data);
        expect(t, "guard round trip", istr(a, back.ok), "1");
        expect(t, "guard round trip again", sbguardencode(a, &back), data);
        expect(t, "guard configdirs", back.configdirs.len==1 ? back.configdirs[0] : Str{},
               "/cfg/plugins");
        expect(t, "guard cut short", istr(a, sbguarddecode(a, cuttail(data, 4)).ok), "0");
        expect(t, "guard empty", istr(a, sbguarddecode(a, {}).ok), "0");

        // Why the host refuses one: missing, another version, or bad,
        // which a rebuild that kept the version also looks like
        expect(t, "guard why missing", sbguardwhy({}), "its guard file is missing");
        Str next = concat(a, "prospero-guard 999", cuthead(data, cut(data, 0).head.len));
        expect(t, "guard why version",
               istr(a, startswith(sbguardwhy(next), "its guard file is from another version")),
               "1");
        expect(t, "guard why bad",
               istr(a, startswith(sbguardwhy(cuttail(data, 4)), "its guard file is bad")), "1");
        SbGuard bad = bg;
        bad.mode = GUARD_BYPASS;
        Str other = sbguardencode(a, &bad);
        expect(t, "guard bypass round trip",
               istr(a, sbguarddecode(a, other).mode == GUARD_BYPASS), "1");
        SbGuard gone = bg;
        gone.g.roots = {};
        for (iz i = 0; i < 3; i++) {
            GuardRoot r = {};
            r.lex  = "/w";
            r.real = "/w";
            r.read = i == 1;
            r.goes = i == 2;
            gone.g.roots = push(a, gone.g.roots, r);
        }
        Slice<GuardRoot> roots = sbguarddecode(a, sbguardencode(a, &gone)).g.roots;
        expect(t, "guard root kinds", istr(a, roots.len==3 && !roots[0].read && !roots[0].goes &&
               roots[1].read && !roots[1].goes && !roots[2].read && roots[2].goes), "1");
    }

    // git's control files, by either path, a folder's all inside it
    {
        SbGuard gk = bg;
        gk.gitkeep = push(a, gk.gitkeep, SbGuardPath{"/w/.git/config", GUARDP_FILE});
        gk.gitkeep = push(a, gk.gitkeep, SbGuardPath{"/w/.git/hooks", GUARDP_DIR});
        expect(t, "guard git config", istr(a, sbguardgit(&gk, "/w/.git/config", {})), "1");
        expect(t, "guard git hook", istr(a, sbguardgit(&gk, "/x", "/w/.git/hooks/pre-commit")),
               "1");
        expect(t, "guard git other", istr(a, sbguardgit(&gk, "/w/.git/HEAD", "/w/.git/HEAD")),
               "0");
        expect(t, "guard git none", istr(a, sbguardgit(&bg, "/w/.git/config", {})), "0");

        // Another worktree's record, there now, and the run's own (gitown)
        gk.gitkeep = push(a, gk.gitkeep, SbGuardPath{"/w/.git/worktrees/x", GUARDP_DIRNOW});
        gk.gitown  = push(a, gk.gitown, Str("/w/.git/worktrees/y"));
        gk.gitown  = push(a, gk.gitown, Str("/w/.git/worktrees/y1"));
        expect(t, "guard git record", istr(a, sbguardgit(&gk, "/w/.git/worktrees/x/HEAD", {})),
               "1");
        Str     data = sbguardencode(a, &gk);
        SbGuard back = sbguarddecode(a, data);
        expect(t, "guard git round trip", istr(a, back.ok), "1");
        expect(t, "guard git round trip again", sbguardencode(a, &back), data);
        expect(t, "guard git kinds", istr(a, back.gitkeep.len==3 &&
               back.gitkeep[0].kind==GUARDP_FILE && back.gitkeep[1].kind==GUARDP_DIR &&
               back.gitkeep[2].kind==GUARDP_DIRNOW), "1");
        expect(t, "guard git own", back.gitown.len==2 ? back.gitown[1] : Str{},
               "/w/.git/worktrees/y1");
    }
}
