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
               "--term takes no --root, --carry, --state, --guard, --confined or --state-fd");
    }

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
    bg.statelex    = "/state";
    bg.statereal   = "/state";
    bg.planfile    = "/state/sess/plan.md";
    bg.scratchlex  = "/scr";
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
    Str unread = istr(a, BASHG_UNREAD);
    expect(t, "read outside", bgcheck(t, os, &bg, BASHG_READ, "/out/file"), unread);
    expect(t, "read outside, missing", bgcheck(t, os, &bg, BASHG_READ, "/out/f"), unread);
    expect(t, "read inside", bgcheck(t, os, &bg, BASHG_READ, "/w/src/a.c"), allow);
    expect(t, "read inside, missing", bgcheck(t, os, &bg, BASHG_READ, "/w/src/new"), allow);
    expect(t, "read a read grant", bgcheck(t, os, &bg, BASHG_READ, "/rgrant/f"), allow);
    expect(t, "read a write grant", bgcheck(t, os, &bg, BASHG_READ, "/grant/f"), allow);
    expect(t, "read through a link out", bgcheck(t, os, &bg, BASHG_READ, "/w/away/file"),
           istr(a, BASHG_LINKOUT));
    expect(t, "read a relative link", bgcheck(t, os, &bg, BASHG_READ, "/w/rel"), allow);
    expect(t, "read the config elsewhere",
           bgcheck(t, os, &bg, BASHG_READ, "/cfg/prospero.ini"), unread);
    expect(t, "read the session's records",
           bgcheck(t, os, &bg, BASHG_READ, "/state/sess/plan.md"), allow);
    Str hidden = istr(a, BASHG_HIDDEN);
    expect(t, "read the state dir", bgcheck(t, os, &bg, BASHG_READ, "/state/other"), hidden);
    expect(t, "read the state dir through a link",
           bgcheck(t, os, &bg, BASHG_READ, "/w/st/other"), hidden);
    expect(t, "write the state dir through a link",
           bgcheck(t, os, &bg, BASHG_WRITE, "/w/st/other"), hidden);
    expect(t, "read a secret's file", bgcheck(t, os, &bg, BASHG_READ, "/cfg/api.key"), hidden);
    expect(t, "write a secret's file", bgcheck(t, os, &bg, BASHG_WRITE, "/cfg/api.key"),
           hidden);
    expect(t, "look in the state dir", bgcheck(t, os, &bg, BASHG_LOOK, "/state/other"), allow);
    expect(t, "glob the state dir, quietly", bgcheck(t, os, &bg, BASHG_LIST, "/w/st"),
           istr(a, BASHG_QUIET));
    expect(t, "read a NUL", bgcheck(t, os, &bg, BASHG_READ, Str{(u8 *)"/w/a\0b", 6}), unread);
    expect(t, "look outside", bgcheck(t, os, &bg, BASHG_LOOK, "/out"), allow);
    expect(t, "look in a deny, quietly", bgcheck(t, os, &bg, BASHG_LOOK, "/w/sec/key"),
           istr(a, BASHG_QUIET));
    Str unenter = istr(a, BASHG_UNENTER);
    expect(t, "cd inside", bgcheck(t, os, &bg, BASHG_ENTER, "/w/src"), allow);
    expect(t, "cd outside", bgcheck(t, os, &bg, BASHG_ENTER, "/out"), unenter);
    expect(t, "cd up out", bgcheck(t, os, &bg, BASHG_ENTER, "/w/.."), unenter);
    expect(t, "cd through a link out", bgcheck(t, os, &bg, BASHG_ENTER, "/w/away"), unenter);
    expect(t, "cd a read grant", bgcheck(t, os, &bg, BASHG_ENTER, "/rgrant"), allow);
    expect(t, "cd a deny", bgcheck(t, os, &bg, BASHG_ENTER, "/w/sec"), istr(a, BASHG_DENIED));
    expect(t, "cd the state dir", bgcheck(t, os, &bg, BASHG_ENTER, "/state"), hidden);
    expect(t, "cd the session's records", bgcheck(t, os, &bg, BASHG_ENTER, "/state/sess"),
           allow);
    expect(t, "cd a NUL", bgcheck(t, os, &bg, BASHG_ENTER, Str{(u8 *)"/w/a\0b", 6}), unenter);
    expect(t, "glob inside", bgcheck(t, os, &bg, BASHG_LIST, "/w/src"), allow);
    expect(t, "glob outside", bgcheck(t, os, &bg, BASHG_LIST, "/out"),
           istr(a, BASHG_UNLIST));
    expect(t, "glob root", bgcheck(t, os, &bg, BASHG_LIST, "/"), istr(a, BASHG_UNLIST));
    expect(t, "glob a grant", bgcheck(t, os, &bg, BASHG_LIST, "/grant"), allow);
    expect(t, "glob a deny, quietly", bgcheck(t, os, &bg, BASHG_LIST, "/w/sec"),
           istr(a, BASHG_QUIET));
    expect(t, "glob a link out, quietly", bgcheck(t, os, &bg, BASHG_LIST, "/w/away"),
           istr(a, BASHG_QUIET));
    expect(t, "glob through a link out, quietly",
           bgcheck(t, os, &bg, BASHG_LIST, "/w/away/file"), istr(a, BASHG_QUIET));
    expect(t, "glob up out", bgcheck(t, os, &bg, BASHG_LIST, "/w/.."), istr(a, BASHG_UNLIST));
    expect(t, "glob a hole, quietly", bgcheck(t, os, &bg, BASHG_LIST, "/w/wt"),
           istr(a, BASHG_QUIET));
    expect(t, "cd a hole", bgcheck(t, os, &bg, BASHG_ENTER, "/w/wt"), unenter);

    // What the library asks, by its op, flags and purpose
    {
        i32 S = BASHG_WHY_STARTUP;
        struct { i32 op, flags, why; b32 own; i32 want; } c[] = {
            {BASHG_UB_OPEN, 1, BASHG_WHY_REDIRECT, 1, BASHG_READ},
            {BASHG_UB_OPEN, 2|4|8, BASHG_WHY_REDIRECT, 1, BASHG_WRITE},
            {BASHG_UB_OPEN, 1|16, BASHG_WHY_REDIRECT, 1, BASHG_WRITE},
            {BASHG_UB_OPEN, 1, BASHG_WHY_SOURCE, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, BASHG_WHY_SOURCE|S, 1, BASHG_LOOK},
            {BASHG_UB_OPEN, 1, BASHG_WHY_SOURCE|S, 0, BASHG_READ},     // steered
            {BASHG_UB_STAT, 0, BASHG_WHY_CHDIR|S, 1, BASHG_LOOK},
            {BASHG_UB_STAT, 0, BASHG_WHY_CHDIR|S, 0, BASHG_ENTER},
            {BASHG_UB_LIST, 1, BASHG_WHY_GLOB|S, 0, BASHG_LIST},
            {BASHG_UB_OPEN, 2|4, BASHG_WHY_REDIRECT|S, 1, BASHG_WRITE},
            {BASHG_UB_OPEN, 1, BASHG_WHY_CONFIG|S, 1, BASHG_READ},
            {BASHG_UB_STAT, 0, BASHG_WHY_CONFIG|S, 1, BASHG_LOOK},
            {BASHG_UB_OPEN, 1, BASHG_WHY_CONFIG, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, BASHG_WHY_SCRIPT, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, BASHG_WHY_COMMAND, 1, BASHG_LOOK},
            {BASHG_UB_OPEN, 1, BASHG_WHY_COMPLETE, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, BASHG_WHY_BUILTIN, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, BASHG_WHY_OTHER, 1, BASHG_READ},
            {BASHG_UB_OPEN, 1, 77, 1, BASHG_READ},                // a purpose unknown
            {99, 1, BASHG_WHY_REDIRECT, 1, BASHG_READ},           // an op unknown
            {BASHG_UB_STAT, 0, BASHG_WHY_CHDIR, 1, BASHG_ENTER},
            {BASHG_UB_STAT, 0, BASHG_WHY_CDPATH, 1, BASHG_LOOK},
            {BASHG_UB_STAT, 0, BASHG_WHY_COMMAND, 1, BASHG_LOOK},
            {BASHG_UB_STAT, 1, BASHG_WHY_TEST, 1, BASHG_LOOK},
            {BASHG_UB_LIST, 1, BASHG_WHY_GLOB, 1, BASHG_LIST},
            {BASHG_UB_STAT, 0, BASHG_WHY_GLOB, 1, BASHG_LIST},
            {BASHG_UB_READLINK, 0, BASHG_WHY_GLOB, 1, BASHG_LOOK},
            {BASHG_UB_LIST, 1, BASHG_WHY_COMPLETE, 1, BASHG_LIST},
            {BASHG_UB_STAT, 0, BASHG_WHY_COMPLETE, 1, BASHG_LIST},
            {BASHG_UB_READLINK, 0, BASHG_WHY_OTHER, 1, BASHG_LOOK},
            {BASHG_UB_STAT, 0, BASHG_WHY_OTHER, 1, BASHG_LOOK},
            {BASHG_UB_TEMPFILE, 1|2|4|32, BASHG_WHY_HEREDOC, 1, BASHG_TEMP},
        };
        for (iz i = 0; i < countof(c); i++) {
            expect(t, concat(a, "class ", istr(a, i)),
                   istr(a, bashguardclass(c[i].op, c[i].flags, c[i].why, c[i].own)),
                   istr(a, c[i].want));
        }
    }

    // Startup is the user's own only when nothing the script set steers it
    {
        BashGuard h = bg;
        h.g.home = "/home/u";
        struct { Str env[3]; b32 win; b32 want; } c[] = {
            {{"HOME=/home/u", "PATH=/bin"}, 0, 1},
            {{"HOME=/home/u/"}, 0, 1},
            {{"PATH=/bin"}, 0, 1},
            {{"HOME=/w"}, 0, 0},
            {{"HOME=/home/u", "BASH_ENV=/w/e.sh"}, 0, 0},
            {{"HOME=/home/u", "ENV=$(x)"}, 0, 0},
            {{"HOME=/home/u", "BASH_ENV="}, 0, 1},
            {{"HOME=C:\\Users\\U", "USERPROFILE=c:/users/u/"}, 1, 1},
            {{"USERPROFILE=C:/w"}, 1, 0},
            {{"HOME=/home/U"}, 0, 0},
        };
        for (iz i = 0; i < countof(c); i++) {
            Slice<Str> env = {};
            for (iz j = 0; j<3 && c[i].env[j].len; j++) {
                env = push(a, env, c[i].env[j]);
            }
            BashGuard g = h;
            g.g.win  = c[i].win;
            g.g.home = c[i].win ? Str("C:/Users/U") : Str("/home/u");
            expect(t, concat(a, "own ", istr(a, i)), istr(a, bashguardown(&g, env)),
                   istr(a, c[i].want));
        }
    }

    // A .. after a link is where the kernel takes it: the parent of
    // where the link leads
    expect(t, "read .. after a link", bgcheck(t, os, &bg, BASHG_READ, "/w/away/../file"),
           unread);
    expect(t, "write .. after a link", bgcheck(t, os, &bg, BASHG_WRITE, "/w/away/../f"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "a deny reached by ..",
           bgcheck(t, os, &bg, BASHG_READ, "/w/away/../w/sec/key"), istr(a, BASHG_DENIED));
    expect(t, ".. without links", bgcheck(t, os, &bg, BASHG_READ, "/w/src/../src/a.c"), allow);
    expect(t, "bashguardphys", bashguardphys(os, a, "/w", "/w/away/../x"), "/x");
    expect(t, "bashguardphys root", bashguardphys(os, a, "/w", "/../../w/src"), "/w/src");
    expect(t, "bashguardphys relative", bashguardphys(os, a, "/w", "src/../a"), "/w/a");

    // A write through a link to something missing creates its target
    expect(t, "write a dangling link", bgcheck(t, os, &bg, BASHG_WRITE, "/w/dang"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "write a link to a dangling link", bgcheck(t, os, &bg, BASHG_WRITE, "/w/hop"),
           istr(a, BASHG_OUTSIDE));
    expect(t, "write a relative link", bgcheck(t, os, &bg, BASHG_WRITE, "/w/rel"), allow);
    expect(t, "read in a grant in a deny", bgcheck(t, os, &bg, BASHG_READ, "/w/sec/open"),
           allow);
    expect(t, "temp file outside", bgcheck(t, os, &bg, BASHG_TEMP, "/out"), allow);
    expect(t, "temp file in a deny", bgcheck(t, os, &bg, BASHG_TEMP, "/w/sec"),
           istr(a, BASHG_DENIED));
    expect(t, "write a NUL", bgcheck(t, os, &bg, BASHG_WRITE, Str{(u8 *)"/w/a\0b", 6}),
           istr(a, BASHG_OUTSIDE));

    // A device is no file: written anywhere but in a deny
    expect(t, "write a device",
           istr(a, bashguarddecide(&bg, BASHG_WRITE, "/dev/null", "/dev/null", 0, 0, {}, 1)),
           allow);
    expect(t, "write a device in a deny",
           istr(a, bashguarddecide(&bg, BASHG_WRITE, "/w/sec/d", "/w/sec/d", 0, 0, "/w/sec", 1)),
           istr(a, BASHG_DENIED));
    expect(t, "read a device",
           istr(a, bashguarddecide(&bg, BASHG_READ, "/dev/tty", "/dev/tty", 0, 0, {}, 1)),
           allow);

    // Without denies, a stat, a listing or a here-document is not looked
    // at, so a PATH search costs nothing, nor in Bypass a read
    {
        BashGuard open = bg;
        open.g.holes = {};
        i64 before = os->realpaths;
        bgcheck(t, os, &open, BASHG_LOOK, "/usr/bin/ls");

        bgcheck(t, os, &open, BASHG_TEMP, "/tmp");
        for (i32 i = 0; i < 200; i++) {
            Arena s = t->perm;
            Str   p = concat(&s, concat(&s, "/p", istr(&s, i)), "/ls");
            bashguardcheck(os, s, &open, BASHG_LOOK, p);
        }
        open.mode = BASHG_BYPASS;
        bgcheck(t, os, &open, BASHG_READ, "/out/file");
        bgcheck(t, os, &open, BASHG_ENTER, "/out");
        bgcheck(t, os, &open, BASHG_LIST, "/");
        expect(t, "no denies, no lookups", istr(a, os->realpaths - before), "0");
    }

    // A subagent's ancestor's plan file travels as a root for reads only
    {
        BashGuard sub = bg;
        GuardRoot r   = {};
        r.lex = r.real = "/state/par/plan.md";
        r.read = r.hidden = 1;
        sub.g.roots = {};
        for (iz i = 0; i < bg.g.roots.len; i++) {
            sub.g.roots = push(a, sub.g.roots, bg.g.roots[i]);
        }
        sub.g.roots = push(a, sub.g.roots, r);
        expect(t, "read an ancestor's plan",
               bgcheck(t, os, &sub, BASHG_READ, "/state/par/plan.md"), allow);
        expect(t, "write an ancestor's plan",
               bgcheck(t, os, &sub, BASHG_WRITE, "/state/par/plan.md"), hidden);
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
        expect(t, "plan reads only the workspace",
               bgcheck(t, os, &p, BASHG_READ, "/out/file"), unread);
        expect(t, "plan still denies", bgcheck(t, os, &p, BASHG_READ, "/w/sec/key"),
               istr(a, BASHG_DENIED));
        expect(t, "plan cds in the workspace", bgcheck(t, os, &p, BASHG_ENTER, "/w/src"), allow);
        expect(t, "plan cds only there", bgcheck(t, os, &p, BASHG_ENTER, "/out"), unenter);
    }

    // Bypass: anywhere but the state directory and the denies
    {
        BashGuard b = bg;
        b.mode = BASHG_BYPASS;
        expect(t, "bypass writes outside", bgcheck(t, os, &b, BASHG_WRITE, "/out/f"), allow);
        expect(t, "bypass writes the config", bgcheck(t, os, &b, BASHG_WRITE, "/w/ini"), allow);
        expect(t, "bypass keeps out of the state dir",
               bgcheck(t, os, &b, BASHG_WRITE, "/state/sess/x"), hidden);
        expect(t, "bypass writes the plan file",
               bgcheck(t, os, &b, BASHG_WRITE, "/state/sess/plan.md"), allow);
        expect(t, "bypass keeps out of a deny", bgcheck(t, os, &b, BASHG_WRITE, "/w/sec/key"),
               istr(a, BASHG_DENIED));
        expect(t, "bypass reads outside", bgcheck(t, os, &b, BASHG_READ, "/out/file"), allow);
        expect(t, "bypass reads no state",
               bgcheck(t, os, &b, BASHG_READ, "/state/other"), hidden);
        expect(t, "bypass reads the session's records",
               bgcheck(t, os, &b, BASHG_READ, "/state/sess/plan.md"), allow);
        expect(t, "bypass reads no secret", bgcheck(t, os, &b, BASHG_READ, "/cfg/api.key"),
               hidden);
        expect(t, "bypass cds no state", bgcheck(t, os, &b, BASHG_ENTER, "/state"), hidden);
        expect(t, "bypass reads no deny", bgcheck(t, os, &b, BASHG_READ, "/w/sec/key"),
               istr(a, BASHG_DENIED));
        expect(t, "bypass cds anywhere", bgcheck(t, os, &b, BASHG_ENTER, "/"), allow);
        expect(t, "bypass globs anywhere", bgcheck(t, os, &b, BASHG_LIST, "/out"), allow);
        expect(t, "bypass cds no deny", bgcheck(t, os, &b, BASHG_ENTER, "/w/sec"),
               istr(a, BASHG_DENIED));
    }

    // A No folder session works in the state directory: its own folder
    // there is the workspace, and the rest stays closed
    {
        os_mkdirs(os, *a, "/state/sess/work");
        Guard     nf = newguard(os, a, "/state/sess/work", "/home/u", {}, "/state/sess", 0);
        BashGuard n  = bg;
        n.g = nf;
        expect(t, "no folder writes its folder",
               bgcheck(t, os, &n, BASHG_WRITE, "/state/sess/work/f"), allow);
        expect(t, "no folder cds its folder",
               bgcheck(t, os, &n, BASHG_ENTER, "/state/sess/work"), allow);
        expect(t, "no folder writes no records",
               bgcheck(t, os, &n, BASHG_WRITE, "/state/sess/x"), hidden);
        expect(t, "no folder reads its records",
               bgcheck(t, os, &n, BASHG_READ, "/state/sess/plan.md"), allow);
        expect(t, "no folder reads no other state",
               bgcheck(t, os, &n, BASHG_READ, "/state/other"), hidden);
        expect(t, "no folder globs no state", bgcheck(t, os, &n, BASHG_LIST, "/state"),
               istr(a, BASHG_QUIET));
    }

    // Every reason is one line, and short enough for the library's 255
    for (i32 r = BASHG_DENIED; r <= BASHG_UNLIST; r++) {
        Str why = bashguardwhy(r);
        expect(t, concat(a, "reason ", istr(a, r)),
               istr(a, why.len>0 && why.len<200 && find(why, "\n")<0), "1");
    }

    // Windows: a device's own name, but no other device, stream or
    // network path
    expect(t, "windev NUL", istr(a, bashguardwindev("//./NUL")), "1");
    expect(t, "windev CONIN$", istr(a, bashguardwindev("//./CONIN$")), "1");
    expect(t, "windev a drive", istr(a, bashguardwindev("//./C:/out/f")), "0");
    expect(t, "far a drive by //./", istr(a, bashguardfar("//./C:/out/f")), "1");
    expect(t, "far a share", istr(a, bashguardfar("//host/share/x")), "1");
    expect(t, "far globalroot", istr(a, bashguardfar("//?/GLOBALROOT/x")), "1");
    expect(t, "far a stream", istr(a, bashguardfar("C:/w/f:s")), "1");
    expect(t, "far NUL", istr(a, bashguardfar("//./NUL")), "0");
    expect(t, "far a drive", istr(a, bashguardfar("C:/w/f")), "0");
    expect(t, "far a long drive path", istr(a, bashguardfar("//?/C:/w/f")), "0");
    {
        BashGuard w = bg;
        w.g.win = 1;
        w.g.cwd = "C:/w";
        expect(t, "win far refused in Bypass too",
               istr(a, (w.mode = BASHG_BYPASS, bashguardcheck(os, *a, &w, BASHG_READ,
                                                               "//host/s/x"))),
               istr(a, BASHG_FAR));
        expect(t, "win device allowed",
               istr(a, bashguardcheck(os, *a, &w, BASHG_WRITE, "//./NUL")), allow);
    }
}
