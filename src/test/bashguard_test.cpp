// The guard file (bashguard.cpp) the engine hands `prospero --sandbox`,
// on the virtual file system, and the check of git's control files.

static void test_bashguard(Test *t)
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

    BashGuard bg = {};
    bg.g           = g;
    bg.config      = push(a, bg.config, Str("/cfg/prospero.ini"));
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchreal = "/scr";
    bg.keys        = push(a, bg.keys, Str("/cfg/api.key"));

    // The file round trips, and a damaged one is refused
    {
        Str       data = bashguardencode(a, &bg);
        BashGuard back = bashguarddecode(a, data);
        expect(t, "guard round trip", istr(a, back.ok), "1");
        expect(t, "guard round trip again", bashguardencode(a, &back), data);
        expect(t, "guard cut short", istr(a, bashguarddecode(a, cuttail(data, 4)).ok), "0");
        expect(t, "guard empty", istr(a, bashguarddecode(a, {}).ok), "0");
        BashGuard bad = bg;
        bad.mode = BASHG_BYPASS;
        Str other = bashguardencode(a, &bad);
        expect(t, "guard bypass round trip",
               istr(a, bashguarddecode(a, other).mode == BASHG_BYPASS), "1");
    }

    // git's control files, by either path, a folder's all inside it
    {
        BashGuard gk = bg;
        gk.gitkeep = push(a, gk.gitkeep, BashGuardPath{"/w/.git/config", GUARDP_FILE});
        gk.gitkeep = push(a, gk.gitkeep, BashGuardPath{"/w/.git/hooks", GUARDP_DIR});
        expect(t, "guard git config", istr(a, bashguardgit(&gk, "/w/.git/config", {})), "1");
        expect(t, "guard git hook", istr(a, bashguardgit(&gk, "/x", "/w/.git/hooks/pre-commit")),
               "1");
        expect(t, "guard git other", istr(a, bashguardgit(&gk, "/w/.git/HEAD", "/w/.git/HEAD")),
               "0");
        expect(t, "guard git none", istr(a, bashguardgit(&bg, "/w/.git/config", {})), "0");
    }
}
