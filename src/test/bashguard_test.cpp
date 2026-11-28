// bash (builtin)'s guard (bashguard.cpp): the file the engine hands a
// run, and what the access hook decides, on the virtual file system.

static Str bgcheck(Test *t, Os *os, BashGuard *bg, i32 op, Str path)
{
    Arena *a = &t->perm;
    return istr(a, bashguardcheck(os, *a, bg, op, path));
}

static void test_bashguard(Test *t)
{
    Arena *a = &t->perm;

    // --guard on the command line, never with --term
    {
        Str args[] = {"prospero", "--bash", "--guard", "s.guard", "-c", "ls"};
        BashArgs r = bashargs(args, countof(args), 1);
        expect(t, "guard arg", istr(a, r.ok && r.guard=="s.guard" && r.rest==4), "1");
        Str term[] = {"prospero", "--bash", "--term", "--guard", "s.guard"};
        r = bashargs(term, countof(term), 1);
        expect(t, "guard arg with term", istr(a, r.ok), "0");
        expect(t, "guard arg with term err", r.err,
               "--term takes no --root, --carry, --state or --guard");
    }

    Os *os = newos(a, 1<<20);
    Str dirs[] = {"/w", "/w/sec", "/w/sec/open", "/w/src", "/out", "/grant",
                  "/rgrant", "/state", "/state/sess", "/scr", "/cfg"};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    os_write(os, *a, "/w/sec/key", "k");
    os_write(os, *a, "/cfg/prospero.ini", "x");
    vlink(os, "/w/away", "/out");      // leads out of the workspace
    vlink(os, "/w/ini", "/cfg/prospero.ini");

    Guard g = newguard(os, a, "/w", "/home/u", {}, "/state/sess", 0);
    guardadd(os, a, &g, "/grant", ROOT_HIDDEN);
    guardadd(os, a, &g, "/rgrant", ROOT_HIDDEN|ROOT_READ);
    guarddeny(os, a, &g, "/w/sec");
    guardadd(os, a, &g, "/w/sec/open", ROOT_HIDDEN);  // a grant reopens it

    BashGuard bg = {};
    bg.g           = g;
    bg.config      = push(a, bg.config, Str("/cfg/prospero.ini"));
    bg.statelex    = "/state";
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchlex  = "/scr";
    bg.scratchreal = "/scr";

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

    // Build mode
    Str allow = istr(a, BASHG_ALLOW);
    expect(t, "write inside", bgcheck(t, os, &bg, BASHG_WRITE, "/w/src/new.c"), allow);
    expect(t, "write outside", bgcheck(t, os, &bg, BASHG_WRITE, "/out/f"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "write through a link out", bgcheck(t, os, &bg, BASHG_WRITE, "/w/away/f"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "write in a write grant", bgcheck(t, os, &bg, BASHG_WRITE, "/grant/f"), allow);
    expect(t, "write in a read grant", bgcheck(t, os, &bg, BASHG_WRITE, "/rgrant/f"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "write in a deny", bgcheck(t, os, &bg, BASHG_WRITE, "/w/sec/key"),
           istr(a, BASHG_DENIED));
    expect(t, "write in a grant in a deny",
           bgcheck(t, os, &bg, BASHG_WRITE, "/w/sec/open/f"), allow);
    expect(t, "write the config", bgcheck(t, os, &bg, BASHG_WRITE, "/w/ini"),
           istr(a, BASHG_CONFIG));
    expect(t, "write relative is the cwd's", bgcheck(t, os, &bg, BASHG_WRITE, "/w/./src/../x"),
           allow);
    expect(t, "read in a deny", bgcheck(t, os, &bg, BASHG_READ, "/w/sec/key"),
           istr(a, BASHG_DENIED));
    expect(t, "read the deny itself", bgcheck(t, os, &bg, BASHG_READ, "/w/sec"),
           istr(a, BASHG_DENIED));
    expect(t, "read outside", bgcheck(t, os, &bg, BASHG_READ, "/out/f"), allow);
    expect(t, "read in a grant in a deny", bgcheck(t, os, &bg, BASHG_READ, "/w/sec/open"),
           allow);
    expect(t, "temp file outside", bgcheck(t, os, &bg, BASHG_TEMP, "/out"), allow);
    expect(t, "temp file in a deny", bgcheck(t, os, &bg, BASHG_TEMP, "/w/sec"),
           istr(a, BASHG_DENIED));
    expect(t, "write a NUL", bgcheck(t, os, &bg, BASHG_WRITE, Str{(u8 *)"/w/a\0b", 6}),
           istr(a, BASHG_OUTSIDE));

    // A device is no file: written anywhere but in a deny
    expect(t, "write a device",
           istr(a, bashguarddecide(&bg, BASHG_WRITE, "/dev/null", "/dev/null", 0, {}, 1)),
           allow);
    expect(t, "write a device in a deny",
           istr(a, bashguarddecide(&bg, BASHG_WRITE, "/w/sec/d", "/w/sec/d", 0, "/w/sec", 1)),
           istr(a, BASHG_DENIED));

    // Without denies, nothing but a write is looked at
    {
        BashGuard open = bg;
        open.g.holes = {};
        i64 before = os->realpaths;
        bgcheck(t, os, &open, BASHG_READ, "/usr/bin/ls");
        bgcheck(t, os, &open, BASHG_TEMP, "/tmp");
        expect(t, "no denies, no lookups", istr(a, os->realpaths - before), "0");
    }

    // Plan mode: the plan file and scratch, nothing else
    {
        BashGuard p = bg;
        p.mode = BASHG_PLAN;
        expect(t, "plan writes the plan file",
               bgcheck(t, os, &p, BASHG_WRITE, "/state/sess/plan.md"), allow);
        expect(t, "plan writes scratch", bgcheck(t, os, &p, BASHG_WRITE, "/scr/notes"), allow);
        expect(t, "plan not scratch itself", bgcheck(t, os, &p, BASHG_WRITE, "/scr"),
               istr(a, BASHG_PLANNED));
        expect(t, "plan writes the workspace", bgcheck(t, os, &p, BASHG_WRITE, "/w/src/x"),
               istr(a, BASHG_PLANNED));
        expect(t, "plan reads the workspace", bgcheck(t, os, &p, BASHG_READ, "/w/src"), allow);
        expect(t, "plan still denies", bgcheck(t, os, &p, BASHG_READ, "/w/sec/key"),
               istr(a, BASHG_DENIED));
    }

    // Bypass: anywhere but the state directory and the denies
    {
        BashGuard b = bg;
        b.mode = BASHG_BYPASS;
        expect(t, "bypass writes outside", bgcheck(t, os, &b, BASHG_WRITE, "/out/f"), allow);
        expect(t, "bypass writes the config", bgcheck(t, os, &b, BASHG_WRITE, "/w/ini"), allow);
        expect(t, "bypass keeps out of the state dir",
               bgcheck(t, os, &b, BASHG_WRITE, "/state/sess/x"), istr(a, BASHG_STATE));
        expect(t, "bypass writes the plan file",
               bgcheck(t, os, &b, BASHG_WRITE, "/state/sess/plan.md"), allow);
        expect(t, "bypass keeps out of a deny", bgcheck(t, os, &b, BASHG_WRITE, "/w/sec/key"),
               istr(a, BASHG_DENIED));
    }

    // Every reason is one line, and short enough for the library's 255
    for (i32 r = BASHG_DENIED; r <= BASHG_STATE; r++) {
        Str why = bashguardwhy(r);
        expect(t, concat(a, "reason ", istr(a, r)),
               istr(a, why.len>0 && why.len<200 && find(why, "\n")<0), "1");
    }
}
