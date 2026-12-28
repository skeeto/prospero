// The sandbox around the engine's own git (gitbox.cpp): where it may
// work, what its guard lets it write, and what is looked at after

static void vdirs(Os *os, Arena *a, Str list)
{
    for (Cut c = {{}, list, 1}; c.ok;) {
        c = cut(c.tail, ' ');
        os_mkdirs(os, *a, c.head);
    }
}

// A linked worktree at path of the repository main, recorded as name.
static void vworktree(Os *os, Arena *a, Str main, Str name, Str path)
{
    Str all    = concat(a, main, "/.git/worktrees");
    Str rec    = concat(a, concat(a, all, "/"), name);
    Str dirs[] = {path, all, rec};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    struct { Str path, data; } files[] = {
        {concat(a, path, "/.git"),     concat(a, concat(a, "gitdir: ", rec), "\n")},
        {concat(a, rec, "/commondir"), "../..\n"},
        {concat(a, rec, "/gitdir"),    concat(a, path, "/.git\n")},
        {concat(a, rec, "/HEAD"),      "ref: refs/heads/x\n"},
    };
    for (iz i = 0; i < countof(files); i++) {
        os_write(os, *a, files[i].path, files[i].data);
    }
}

// The plan of the guard file that a job wrote.
static SandboxPlan boxplan(Os *os, Arena *a, GitBox *b)
{
    Read     rd = os_read(os, a, b->guard, 1<<20);
    SbGuard *bg = alloc<SbGuard>(a);
    *bg = sbguarddecode(a, rd.data);
    return bg->ok ? sandboxplan(a, bg, 0) : SandboxPlan{};
}

static void test_gitbox(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;  // let go as it returns
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    Arena  scr = carve(a, 1<<20);
    vdirs(os, a, "/r /r/src /r/.git /r/.git/hooks /r/.git/objects /r/.git/objects/pack /r/.prospero "
                 "/r/.prospero/worktrees /out /out/wt /open /s /s/cache /s/tmp /s/me /tmp");
    os_write(os, *a, "/r/.git/HEAD", "ref: refs/heads/main\n");
    os_write(os, *a, "/r/.git/config", "[core]\n");
    vworktree(os, a, "/r", "one", "/r/.prospero/worktrees/one");
    vworktree(os, a, "/r", "two", "/r/.prospero/worktrees/two");
    Slice<Str> open = push(a, Slice<Str>{}, Str("/open"));

    // Where worktrees go: the checkout's own folder for them, or one that
    // commands may write anyway, never where else a link leads
    {
        struct { Str main, link, to, want, why; } trees[] = {
            {"/r",  {},              {},         "/r/.prospero/worktrees", {}},
            {"/r1", "/r1/.prospero", "/out",     {}, "/r1/.prospero/worktrees leads through a "
             "link to /out/worktrees, where commands may not write: to allow it, add that "
             "folder to [guard] roots or [sandbox] writable"},
            {"/r2", "/r2/.prospero", "/open/p",  "/open/p/worktrees",      {}},
            {"/r3", "/r3/.prospero", "/r3/sub",  "/r3/sub/worktrees",      {}},
            {"/r4", "/r4/.prospero", "/r4/.git", {}, "/r4/.prospero/worktrees leads through a "
             "link to /r4/.git/worktrees, where commands may not write: to allow it, add that "
             "folder to [guard] roots or [sandbox] writable"},
        };
        vdirs(os, a, "/r1 /r1/.git /r2 /r2/.git /r3 /r3/.git /r3/sub /r4 /r4/.git /open/p");
        for (iz i = 0; i < countof(trees); i++) {
            if (trees[i].link.len) {
                vlink(os, trees[i].link, trees[i].to);
            }
            Str why = {};
            Str got = gittrees(os, a, trees[i].main, open, &why);
            expect(t, concat(a, "gittrees ", trees[i].main), got, trees[i].want);
            expect(t, concat(a, "gittrees why ", trees[i].main), why, trees[i].why);
        }
    }

    // The repository: a .git folder in its own place, and for a checkout
    // that names another's, that one's record of it
    {
        // The links as folders too, as the fake's stat follows none
        vdirs(os, a, "/l1 /l1/.git /l2 /l2/.git /open/g /f1 /f1/a /f1/a/b /moved /none");
        vlink(os, "/l1/.git", "/r/.git");
        vlink(os, "/l2/.git", "/open/g");
        os_write(os, *a, "/f1/.git", "gitdir: /f1/a/b\n");  // as a command may write it
        os_write(os, *a, "/f1/a/b/commondir", "/r/.git\n");
        os_write(os, *a, "/f1/a/b/gitdir", "/f1/.git\n");
        os_write(os, *a, "/moved/.git", "gitdir: /r/.git/worktrees/one\n");
        struct { Str root, main, want; } places[] = {
            {"/r",                         "/r",    {}},
            {"/r/.prospero/worktrees/one", "/r",    {}},
            {"/l1",                        "/l1",   "/l1/.git leads through a link to /r/.git, "
             "where commands may not write: to allow it, add that folder to [guard] roots or "
             "[sandbox] writable"},
            {"/l2",                        "/l2",   {}},
            {"/f1",                        "/r",    "the .git file in /f1 names the repository "
             "in /r, which has no such worktree on record: if you moved the folder, run git "
             "worktree repair in it"},
            {"/moved",                     "/r",    "the .git file in /moved names the "
             "repository in /r, which has no such worktree on record: if you moved the folder, "
             "run git worktree repair in it"},
            {"/none",                      "/none", "/none has no git directory of its own"},
            {"/r1",                        "/r1",   "/r1/.prospero/worktrees leads through a "
             "link to /out/worktrees, where commands may not write: to allow it, add that "
             "folder to [guard] roots or [sandbox] writable"},
        };
        for (iz i = 0; i < countof(places); i++) {
            Str got = gitplace(os, a, scr, places[i].root, places[i].main, open);
            expect(t, concat(a, "gitplace ", places[i].root), got, places[i].want);
        }
    }

    // A session's part of the guard, as the engine makes it (gitguard)
    SbGuard bg = {};
    bg.g         = newguard(os, a, "/r", "/home/u", {}, "/s/me", 0);
    bg.statereal = "/s";
    bg.temps     = push(a, bg.temps, Str("/tmp"));
    bg.sandbox   = SANDBOX_SEATBELT;
    for (iz i = 0; i < bg.g.roots.len; i++) {
        bg.g.roots[i].read = 1;
    }
    guardadd(os, a, &bg.g, "/tmp", ROOT_HIDDEN);
    Str data = base64(a, sbguardencode(a, &bg));
    Str ask  = concat(a, concat(a, "{\"self\":\"/prospero\",\"net\":2,\"allow\":[\"/open\"],"
                                   "\"guard\":\"", data), "\"}");

    // The request's part, and one that a worker cannot use
    {
        GitBox none = gitboxparse(a, jsonparse(a, Str("null")).root, "/s/tmp/git-1.err");
        expect(t, "gitbox off", istr(a, none.on + none.why.len), "0");
        GitBox no = gitboxparse(a, jsonparse(a, Str("{\"why\":\"not here\"}")).root, {});
        expect(t, "gitbox why", concat(a, istr(a, no.on), no.why), "0not here");
        GitBox b = gitboxparse(a, jsonparse(a, ask).root, "/s/tmp/git-1.err");
        expect(t, "gitbox on", istr(a, b.on && b.net==2 && b.bg.ok && b.allow.len==1), "1");
        expect(t, "gitbox guard", b.guard, "/s/tmp/git-1.guard");
        GitBox bad = gitboxparse(a, jsonparse(a, Str("{\"guard\":\"eA==\"}")).root, "/x.err");
        expect(t, "gitbox bad guard", concat(a, istr(a, bad.on), gitboxwrite(os, *a, &bad, &bad.bg)),
               "1cannot write the guard that git runs under");
    }

    // git that only reads: nothing in the checkout or its .git but the
    // stores that filters write, a partial clone's objects, and those of
    // its submodules, each in its own place
    {
        vdirs(os, a, "/r/.git/lfs /r/.git/modules /r/.git/modules/libs /r/.git/modules/libs/a "
                     "/r/.git/modules/libs/a/annex /r/.git/modules/libs/a/objects "
                     "/r/.git/modules/libs/a/objects/pack /r/.git/modules/b "
                     "/r/.git/modules/b/objects /r/sec /r/sec/in");
        os_write(os, *a, "/r/.git/modules/libs/a/HEAD", "x");
        os_write(os, *a, "/r/.git/modules/libs/a/objects/pack/p.promisor", "");
        os_write(os, *a, "/r/.git/modules/b/HEAD", "x");
        vlink(os, "/r/.git/modules/b/lfs", "/out");
        GitBox     b    = gitboxparse(a, jsonparse(a, ask).root, "/s/tmp/git-1.err");
        Slice<Str> skip = {};
        expect(t, "gitboxread", gitboxread(os, a, scr, &b, "/r", &skip), "");
        expect(t, "gitboxread skip none", istr(a, skip.len), "0");
        SandboxPlan p = boxplan(os, a, &b);
        struct { Str path, want; } writes[] = {
            {"/r/a.c",                                    "0"},
            {"/r/.git/index",                             "0"},
            {"/r/.git/config",                            "0"},
            {"/r/.git/objects/x",                         "0"},  // no partial clone
            {"/r/.git/lfs/tmp/x",                         "1"},
            {"/r/.git/modules/libs/a/annex/x",            "1"},
            {"/r/.git/modules/libs/a/objects/pack/new",   "1"},
            {"/r/.git/modules/libs/a/config",             "0"},
            {"/r/.git/modules/b/objects/x",               "0"},
            {"/out/x",                                    "0"},
            {"/s/other",                                  "0"},
            {"/tmp/x",                                    "1"},
        };
        for (iz i = 0; i < countof(writes); i++) {
            expect(t, concat(a, "gitboxread write ", writes[i].path),
                   istr(a, sandboxallows(&p, writes[i].path, 1)), writes[i].want);
        }

        // What the user denied, left out by name; the repository itself
        SbGuard db = bg;
        guarddeny(os, a, &db.g, "/r/sec");
        guarddeny(os, a, &db.g, "/elsewhere");
        b.bg = db;
        b.bg.ok = 1;
        expect(t, "gitboxread deny", gitboxread(os, a, scr, &b, "/r", &skip), "");
        expect(t, "gitboxread skip", concat(a, istr(a, skip.len), skip[0]),
               "1:(top,exclude,literal)sec");
        p = boxplan(os, a, &b);
        expect(t, "gitboxread unread", istr(a, sandboxallows(&p, "/r/sec/x", 0)), "0");
        vdirs(os, a, "/r/sec/in/.git");
        expect(t, "gitboxread denied", gitboxread(os, a, scr, &b, "/r/sec/in", &skip),
               "/r/sec, which holds the repository, is denied to this session in the "
               "Permissions pane");
    }

    // LFS's store, made before the first use, where there is none
    {
        vdirs(os, a, "/n /n/.git");
        expect(t, "gitstoremake", istr(a, gitstoremake(os, *a, "/n") +
               2*(os_stat(os, *a, "/n/.git/lfs").type==STAT_DIR) + 4*gitstoremake(os, *a, "/n") +
               8*gitstoremake(os, *a, "/f1")), "3");
    }

    // git that makes a worktree: that one, its record, and .git but for
    // its config and hooks. On macOS by their names, else as others' are
    // now, which is all that those backends can hold
    i32 backends[] = {SANDBOX_SEATBELT, SANDBOX_BWRAP};
    for (iz k = 0; k < countof(backends); k++) {
        GitBox b = gitboxparse(a, jsonparse(a, ask).root, "/s/tmp/git-1.err");
        b.bg.sandbox = backends[k];
        b32 mac = backends[k] == SANDBOX_SEATBELT;
        expect(t, "gitboxwork", gitboxwork(os, a, scr, &b, "/r", "/r/.prospero/worktrees/new"), "");
        SandboxPlan p = boxplan(os, a, &b);
        struct { Str path, mac, other; } writes[] = {
            {"/r/.prospero/worktrees/new/a.c", "1", "1"},
            {"/r/.prospero/worktrees/one/a.c", "0", "0"},
            {"/r/.prospero/worktrees/x",       "0", "1"},
            {"/r/a.c",                         "0", "0"},
            {"/r/.git/refs/heads/x",           "1", "1"},
            {"/r/.git/objects/x",              "1", "1"},
            {"/r/.git/config",                 "0", "0"},
            {"/r/.git/hooks/post-checkout",    "0", "0"},
            {"/r/.git/worktrees/new/HEAD",     "1", "1"},
            {"/r/.git/worktrees/one/HEAD",     "0", "0"},
            {"/r/.git/worktrees/x/HEAD",       "0", "1"},
            {"/out/x",                         "0", "0"},
        };
        for (iz i = 0; i < countof(writes); i++) {
            expect(t, concat(a, concat(a, "gitboxwork write ", mac ? Str("mac ") : Str("bwrap ")),
                             writes[i].path),
                   istr(a, sandboxallows(&p, writes[i].path, 1)),
                   mac ? writes[i].mac : writes[i].other);
        }
        b32 kept = 0;  // git may take the worktree away again
        for (iz i = 0; i < p.pins.len; i++) {
            kept |= p.pins[i] == "/r/.prospero/worktrees/new";
        }
        expect(t, "gitboxwork goes", istr(a, kept), "0");

        // What changed of git's control files, where they may not be held
        expect(t, "gitboxloose none", gitboxloose(os, a, scr, &b), "");
        os_write(os, *a, "/r/.git/config", "[core]\nfsmonitor = x\n");
        expect(t, "gitboxloose", gitboxloose(os, a, scr, &b),
               mac ? Str("") : Str("A hook or filter of the repository's changed "
                                   "/r/.git/config, which git runs outside any sandbox and "
                                   "this system's cannot hold: look at it before running git."));
        os_write(os, *a, "/r/.git/config", "[core]\n");

        // The worktree again, whose record is there: its own, and two's not
        gitboxwork(os, a, scr, &b, "/r", "/r/.prospero/worktrees/one");
        p = boxplan(os, a, &b);
        expect(t, "gitboxwork again", istr(a,
               sandboxallows(&p, "/r/.git/worktrees/one/HEAD", 1) +
               2*sandboxallows(&p, "/r/.prospero/worktrees/one/a.c", 1) +
               4*sandboxallows(&p, "/r/.git/worktrees/two/HEAD", 1)), "3");
        expect(t, "gitboxwork link", istr(a, startswith(
               gitboxwork(os, a, scr, &b, "/r1", "/r1/.prospero/worktrees/new"),
               "/r1/.prospero/worktrees leads through a link to /out/worktrees")), "1");
    }
    expect(t, "gitrecordname", concat(a,
           gitrecordname(os, a, "/r/.git/worktrees", "one", {}),
           gitrecordname(os, a, "/r/.git/worktrees", "one", "/r/.git/worktrees/one")),
           "/r/.git/worktrees/one1/r/.git/worktrees/one");

    // The record that git made: it leads to its repository, and has no
    // configuration that the main one's lacks
    {
        GitBox b    = gitboxparse(a, jsonparse(a, ask).root, "/s/tmp/git-1.err");
        Str    wt   = "/r/.prospero/worktrees/one";
        Str    mine = "/r/.git/worktrees/one/config.worktree";
        Str    ours = "/r/.git/config.worktree";
        Str    note = {};
        expect(t, "gitrecord", concat(a, gitrecord(os, a, scr, &b, "/r", wt, &note), note), "");
        os_write(os, *a, mine, "[core]\n\tfsmonitor = x\n");
        expect(t, "gitrecord config", gitrecord(os, a, scr, &b, "/r", wt, &note), "");
        expect(t, "gitrecord config note", note,
               "A hook or filter of the repository's gave the new worktree git configuration of "
               "its own, /r/.git/worktrees/one/config.worktree, which was taken back: git runs "
               "programs by it, outside any sandbox.");
        expect(t, "gitrecord config gone", istr(a, os_stat(os, *a, mine).type==STAT_MISSING), "1");

        // git's own copy of main's is as it should be, and is put back; but
        // of one that tells of main's place, git's copy leaves that out
        os_write(os, *a, ours, "[core]\n\tsparseCheckout = true\n");
        os_write(os, *a, mine, "[core]\n\tsparseCheckout = true\n");
        note = {};
        gitrecord(os, a, scr, &b, "/r", wt, &note);
        expect(t, "gitrecord copy", note, "");
        os_write(os, *a, mine, "[core]\n\tfsmonitor = x\n");
        gitrecord(os, a, scr, &b, "/r", wt, &note);
        expect(t, "gitrecord copy back", concat(a, istr(a, note.len>0),
               os_read(os, a, mine, 1<<10).data), "1[core]\n\tsparseCheckout = true\n");
        os_write(os, *a, ours, "[core]\n\tworktree = /r\n");
        note = {};
        gitrecord(os, a, scr, &b, "/r", wt, &note);
        expect(t, "gitrecord main's own", concat(a, istr(a, startswith(note, "The new worktree "
               "has git configuration of its own, ")), os_read(os, a, mine, 1<<10).data),
               "1[core]\n\tsparseCheckout = true\n");

        os_write(os, *a, "/r/.git/worktrees/one/commondir", "/open/g\n");
        expect(t, "gitrecord away", gitrecord(os, a, scr, &b, "/r", wt, &note),
               "what git keeps of the worktree /r/.prospero/worktrees/one does not lead back to "
               "its repository, as if a hook or filter had changed it: remove the worktree, and "
               "look at what git ran");
    }

    // A sandbox that did not start, by the exit code and what it said, or
    // on Linux by the mark that bwrap's host leaves
    {
        GitBox b = gitboxparse(a, jsonparse(a, ask).root, "/s/tmp/git-1.err");
        Str said = "prospero: the sandbox did not start: no room; [sandbox] mode = off turns "
                   "it off\n";
        Str why  = gitboxended(os, a, scr, &b, 126, "fatal: x\n");
        expect(t, "gitboxended git's", concat(a, why, istr(a, b.broke)), "0");
        why = gitboxended(os, a, scr, &b, 126, said);
        expect(t, "gitboxended", concat(a, why, istr(a, b.broke)),
               "git was not run, as its sandbox did not start: no room1");
        b.bg.sandbox = SANDBOX_BWRAP;
        os_write(os, *a, b.state, "sandbox-pending");
        expect(t, "gitboxended bwrap", gitboxended(os, a, scr, &b, 1, "bwrap: no userns\nx\n"),
               "git was not run, as its sandbox did not start: bubblewrap ended first: bwrap: no "
               "userns");
        expect(t, "gitboxended mark gone", istr(a, os_stat(os, *a, b.state).type==STAT_MISSING),
               "1");
    }

    // A failed hook: its last lines, without git's own, and the note
    {
        Buf e(a, 1<<10);
        print(&e, "Preparing worktree (new branch 'x')\n");
        for (i64 i = 1; i <= 20; i++) {
            print(&e, "line ");
            print(&e, i);
            print(&e, "\n");
        }
        print(&e, "HEAD is now at 0123456 x\n\n");
        os_write(os, *a, "/s/tmp/hook.err", finish(&e));
        Str said = wthooksaid(os, a, "/s/tmp/hook.err");
        expect(t, "wthooksaid", said, "line 9\nline 10\nline 11\nline 12\nline 13\nline 14\n"
               "line 15\nline 16\nline 17\nline 18\nline 19\nline 20");
        WtAsk q = {};
        expect(t, "wthooknote", wthooknote(a, &q, 3, "oops"),
               "The repository's post-checkout hook failed (exit code 3) as the worktree was "
               "made, which is used anyway, without what the hook would have done.\nThe hook "
               "said:\noops");
        q.box.on = 1;
        expect(t, "wthooknote sandboxed", wthooknote(a, &q, 1, {}),
               "The repository's post-checkout hook failed (exit code 1) as the worktree was "
               "made, which is used anyway, without what the hook would have done: hooks run in "
               "the sandbox, as commands do.\nThe hook said nothing.");
    }
}

// A folder in modules, with those above it, and what marks it as a git
// directory: c its config, h its HEAD.
static void vsubmodule(Os *os, Arena *a, Str dir, Str marks)
{
    for (iz i = 1; i <= dir.len; i++) {
        if (i==dir.len || dir[i]=='/') {
            os_mkdirs(os, *a, takehead(dir, i));
        }
    }
    for (iz i = 0; i < marks.len; i++) {
        Str mark = concat(a, dir, marks[i]=='c' ? Str("/config") : Str("/HEAD"));
        os_write(os, *a, mark, "x");
    }
}

// Submodules' git directories (gitsubs), and what of them is held from
// sandboxed programs (sandboxgit)
static void test_gitsubs(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;  // let go as it returns
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    vdirs(os, a, "/m /m/.git /m/.git/hooks");
    os_write(os, *a, "/m/.git/HEAD", "x");
    os_write(os, *a, "/m/.git/config", "x");

    struct { Str dir, marks, want; } dirs[] = {
        // By a name, one that is a path, and by either mark
        {"foo",                          "ch", "repo"},
        {"libs/a",                       "ch", "repo"},
        {"x/y/z/b",                      "c",  "repo"},
        {"h",                            "h",  "repo"},
        {"tools/config",                 "ch", "repo"},
        // In a submodule: its own, and one of an old name, foo/bar
        {"foo/modules/in",               "ch", "repo"},
        {"foo/modules/p/in",             "ch", "repo"},
        {"foo/bar",                      "ch", "repo"},
        // A linked worktree of a submodule, and that one's own
        {"foo/worktrees/w",              "h",  "tree"},
        {"foo/worktrees/w/modules/q/s",  "ch", "repo"},
        // git's own folders in a repository, but not by name alone
        {"foo/objects/ab",               "ch", ""},
        {"foo/logs/refs/heads",          "ch", ""},
        {"objects/c",                    "ch", "repo"},
        {"libs/logs/d",                  "ch", "repo"},
        {"foo/modules/refs/e",           "ch", "repo"},
        // Only parts of names, but where there is no submodule
        {"libs",                         "",   "part"},
        {"libs/logs",                    "",   "part"},
        {"x",                            "",   "part"},
        {"x/y",                          "",   "part"},
        {"x/y/z",                        "",   "part"},
        {"tools",                        "",   "part"},
        {"objects",                      "",   "part"},
        {"foo/modules/p",                "",   "part"},
        {"foo/modules/refs",             "",   "part"},
        {"foo/worktrees/w/modules/q",    "",   "part"},
        {"empty/none",                   "",   ""},
        {"empty",                        "",   ""},
        // What can't be listed, as a command may have left it
        {"far/off",                      "",   "shut"},
        {"far",                          "",   "part"},
        {"foo/modules/off",              "",   "shut"},
        {"foo/worktrees/off",            "",   "shut"},
    };
    Str root = "/m/.git/modules";
    iz  all  = 0;  // what is held of them
    for (iz i = 0; i < countof(dirs); i++) {
        dirs[i].dir = join(a, root, dirs[i].dir);
        vsubmodule(os, a, dirs[i].dir, dirs[i].marks);
        vfind(os, dirs[i].dir, 0)->shut = dirs[i].want == "shut";
        all += dirs[i].want=="repo" ? 5 : dirs[i].want=="tree" ? 3 : dirs[i].want.len>0;
    }
    {
        GitSubs s    = gitsubs(os, a, root, GITKEEP_MOST, 1);
        auto    held = [&](Str dir, Str name, i32 kind) {
            Str at = name.len ? join(a, dir, name) : dir;
            i64 n  = 0;
            for (iz i = 0; i < s.keep.len; i++) {
                n += s.keep[i].path==at && s.keep[i].kind==kind;
            }
            return n;
        };
        for (iz i = 0; i < countof(dirs); i++) {
            Str dir  = dirs[i].dir;
            i64 repo = 0;
            for (iz k = 0; k < s.repos.len; k++) {
                repo += s.repos[k].git==dir && s.repos[k].common==dir;
            }
            i64 runs = held(dir, "config.worktree", GUARDP_FILE) &
                       held(dir, "commondir", GUARDP_FILE);
            i64 git  = held(dir, "config", GUARDP_FILE) & runs &
                       held(dir, "hooks", GUARDP_DIR) & held(dir, "info", GUARDP_DIR);
            Str got  = repo==1 && git==1                       ? Str("repo") :
                       repo || held(dir, "hooks", GUARDP_DIR)  ? Str("half") :
                       runs==1 && held(dir, "gitdir", GUARDP_FILE)==1 ? Str("tree") :
                       held(dir, {}, GUARDP_DIRNOW)==1         ? Str("shut") :
                       held(dir, "config", GUARDP_FILE)==1     ? Str("part") : Str{};
            expect(t, concat(a, "gitsubs ", dir), got, dirs[i].want);
        }
        expect(t, "gitsubs no more", istr(a, s.keep.len), istr(a, all));
        GitSubs none = gitsubs(os, a, "/m/.git/hooks/modules", GITKEEP_MOST, 1);
        expect(t, "gitsubs none", istr(a, none.repos.len + none.keep.len), "0");
    }

    // What sandboxed programs may write of it all: from the main checkout,
    // where another worktree's record is held whole, and in that one
    vworktree(os, a, "/m", "mw", "/mw");
    vdirs(os, a, "/m/libs /m/libs/a");
    os_write(os, *a, "/m/libs/a/.git", "gitdir: ../../.git/modules/libs/a\n");
    vsubmodule(os, a, "/m/.git/worktrees/mw/modules/libs/a", "ch");
    struct { Str path, main, tree; } writes[] = {
        {"/m/.git/modules/foo/config",                        "0", "0"},
        {"/m/.git/modules/foo/config.worktree",               "0", "0"},
        {"/m/.git/modules/libs/a/config",                     "0", "0"},
        {"/m/.git/modules/libs/a/config.worktree",            "0", "0"},
        {"/m/.git/modules/libs/a/commondir",                  "0", "0"},
        {"/m/.git/modules/libs/a/hooks/post-checkout",        "0", "0"},
        {"/m/.git/modules/libs/a/info/attributes",            "0", "0"},
        {"/m/.git/modules/libs/a/HEAD",                       "1", "1"},
        {"/m/.git/modules/libs/a/index.lock",                 "1", "1"},
        {"/m/.git/modules/libs/a/refs/heads/config",          "1", "1"},
        {"/m/.git/modules/libs/a/objects/x",                  "1", "1"},
        {"/m/.git/modules/libs/config",                       "0", "0"},
        {"/m/.git/modules/libs/new/config",                   "1", "1"},  // a command's own
        {"/m/.git/modules/foo/modules/p/in/config",           "0", "0"},
        {"/m/.git/modules/foo/modules/p/in/index",            "1", "1"},
        {"/m/.git/modules/foo/worktrees/w/commondir",         "0", "0"},
        {"/m/.git/modules/foo/worktrees/w/config.worktree",   "0", "0"},
        {"/m/.git/modules/foo/worktrees/w/index",             "1", "1"},
        {"/m/.git/modules/far/off/x",                         "0", "0"},
        {"/m/.git/worktrees/mw/modules/libs/a/config",        "0", "0"},
        {"/m/.git/worktrees/mw/modules/libs/a/hooks/x",       "0", "0"},
        {"/m/.git/worktrees/mw/modules/libs/a/index",         "0", "1"},
        {"/m/.git/worktrees/mw/index",                        "0", "1"},
    };
    for (i32 tree = 0; tree < 2; tree++) {
        Str     cwd = tree ? Str("/mw") : Str("/m");
        SbGuard bg  = {};
        bg.g       = newguard(os, a, cwd, "/home/u", {}, {}, 0);
        bg.sandbox = SANDBOX_SEATBELT;
        sandboxgit(os, a, &bg, cwd, {});
        iz n = bg.gitkeep.len;
        SandboxPlan p = sandboxplan(a, &bg, 0);
        for (iz i = 0; i < countof(writes); i++) {
            expect(t, concat(a, concat(a, "sandboxgit ", cwd), writes[i].path),
                   istr(a, sandboxallows(&p, writes[i].path, 1)),
                   tree ? writes[i].tree : writes[i].main);
        }
        // Each folder that a rename would take one away by is pinned
        Str pins[] = {root, "/m/.git/modules/libs", "/m/.git/modules/libs/a",
                      "/m/.git/modules/foo/modules", "/m/.git/modules/foo/worktrees/w"};
        for (Str pin : pins) {
            b32 is = 0;
            for (iz i = 0; i < p.pins.len; i++) {
                is |= p.pins[i] == pin;
            }
            expect(t, concat(a, concat(a, "sandboxgit pin ", cwd), pin), istr(a, is), "1");
        }
        // Once, though another of the session's folders is in it too, or
        // in a submodule of it, and that one first
        sandboxgit(os, a, &bg, cwd, {});
        expect(t, concat(a, "sandboxgit again ", cwd), istr(a, bg.gitkeep.len), istr(a, n));
        SbGuard sub = {};
        sub.sandbox = SANDBOX_SEATBELT;
        sandboxgit(os, a, &sub, "/m/libs/a", {});
        expect(t, concat(a, "sandboxgit submodule ", cwd), istr(a, sub.gitkeep.len), "6");
        sandboxgit(os, a, &sub, cwd, {});
        expect(t, concat(a, "sandboxgit submodule first ", cwd), istr(a, sub.gitkeep.len),
               istr(a, n+1));  // its .git file is that one's alone
        // Worktrees that can't be listed
        VFile *all = vfind(os, "/m/.git/worktrees", 0);
        all->shut = 1;
        bg = {};
        bg.g       = newguard(os, a, cwd, "/home/u", {}, {}, 0);
        bg.sandbox = SANDBOX_SEATBELT;
        sandboxgit(os, a, &bg, cwd, {});
        p = sandboxplan(a, &bg, 0);
        expect(t, concat(a, "sandboxgit shut worktrees ", cwd),
               istr(a, sandboxallows(&p, "/m/.git/worktrees/mw/commondir", 1) +
                       sandboxallows(&p, "/m/.git/worktrees/new/x", 1)), "0");
        all->shut = 0;
        // Landlock holds none of it, so another worktree's submodules are
        // summed too
        i32 backends[] = {SANDBOX_LANDLOCK, SANDBOX_BWRAP};
        for (i32 sb : backends) {
            SbGuard ll = {};
            ll.sandbox = sb;
            sandboxgit(os, a, &ll, cwd, {});
            b32 is = 0;
            for (iz i = 0; i < ll.gitkeep.len; i++) {
                is |= ll.gitkeep[i].path == "/m/.git/worktrees/mw/modules/libs/a/config";
            }
            expect(t, concat(a, "sandboxgit another's submodules ", cwd), istr(a, is),
                   istr(a, tree || sb==SANDBOX_LANDLOCK));
        }
    }

    // Past the limits all of modules is held, since what is left out
    // would not be: too many of them, or of folders to look at
    struct { Str root, marks; i32 n; b32 all; } many[] = {
        {"/a1/.git/modules", "c", GITKEEP_MOST,   0},
        {"/a2/.git/modules", "c", GITKEEP_MOST+1, 1},
        {"/a3/.git/modules", "",  GITSUBS_DIRS-1, 0},
        {"/a4/.git/modules", "",  GITSUBS_DIRS,   1},
    };
    for (iz i = 0; i < countof(many); i++) {
        Arena scratch = *a;
        Os   *big     = newos(&scratch, 1<<22);
        for (i32 k = 0; k < many[i].n; k++) {
            vsubmodule(big, &scratch, join(&scratch, many[i].root, istr(&scratch, k)),
                       many[i].marks);
        }
        GitSubs s = gitsubs(big, &scratch, many[i].root, GITKEEP_MOST, 1);
        b32 all   = s.keep.len==1 && s.keep[0].path==many[i].root && !s.repos.len;
        iz  want  = many[i].all ? 0 : many[i].marks.len*many[i].n;
        expect(t, concat(&scratch, "gitsubs limit ", many[i].root), istr(&scratch, all),
               istr(&scratch, many[i].all));
        expect(t, concat(&scratch, "gitsubs limit repos ", many[i].root),
               istr(&scratch, s.repos.len), istr(&scratch, want));
    }
}

// What is said of git's control files that commands changed, where they
// aren't held (shgitsnap, shgitchanged)
static void test_gitsums(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;  // let go as it returns
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    os_mkdirs(os, *a, "/m/.git/modules/x");
    os_mkdirs(os, *a, "/m/.git/worktrees/w");
    os_write(os, *a, "/a", "1");
    os_write(os, *a, "/b", "1");
    Engine  *e = alloc<Engine>(a);
    Session *s = alloc<Session>(a);
    Job     *j = alloc<Job>(a);
    e->os   = os;
    s->e    = e;
    s->perm = carve(a, 1<<16);
    s->jobs = j;
    j->state = JOB_DONE;

    // Each step: the list, and what a program changes before the run it is
    // for, between runs, or in it; then what is said after the run
    SbGuardPath const fa = {"/a", GUARDP_FILE}, fb = {"/b", GUARDP_FILE},
                      fc = {"/c", GUARDP_FILE}, wt = {"/m/.git/worktrees/w", GUARDP_DIRNOW},
                      in = {"/m/.git/modules", GUARDP_DIRNOW};
    struct {
        Str name; i32 sandbox; b32 job; SbGuardPath list[3]; i32 n; Str before, during, want;
    } steps[] = {
        {"none",            SANDBOX_BWRAP,    0, {fa, fb},     2, "",   "",   ""},
        {"in a run",        SANDBOX_BWRAP,    0, {fa, fb},     2, "",   "/b", "/b"},
        {"the user's",      SANDBOX_BWRAP,    0, {fa, fb},     2, "/a", "",   ""},
        {"made",            SANDBOX_BWRAP,    0, {fa, fb, fc}, 3, "",   "/c", "/c"},
        {"a job's",         SANDBOX_BWRAP,    1, {fa, fb, fc}, 3, "/a", "",   "/a"},
        {"a job's, moved",  SANDBOX_BWRAP,    1, {fb, fa},     2, "/a", "",   "/a"},
        {"a job's, two",    SANDBOX_BWRAP,    1, {fc, fb, fa}, 3, "/b", "/a", "/a, /b"},
        {"gone from it",    SANDBOX_BWRAP,    1, {fc, fa},     2, "/b", "",   ""},
        {"back in it",      SANDBOX_BWRAP,    1, {fa, fb, fc}, 3, "",   "",   ""},
        {"held whole",      SANDBOX_BWRAP,    0, {fa, in},     2, "",   "",   ""},
        {"another's",       SANDBOX_LANDLOCK, 0, {fa, wt},     2, "",   "",   ""},
        {"unseen",          SANDBOX_LANDLOCK, 0, {fa, in},     2, "",   "",   "/m/.git/modules"},
        {"unseen, again",   SANDBOX_LANDLOCK, 0, {fa, in},     2, "",   "",   ""},
        {"off",             SANDBOX_OFF,      0, {},           0, "",   "",   ""},
        {"on again",        SANDBOX_BWRAP,    0, {fb, fa},     2, "",   "/a", "/a"},
    };
    for (iz i = 0; i < countof(steps); i++) {
        auto   *k  = &steps[i];
        SbGuard bg = {};
        bg.sandbox = k->sandbox;
        for (i32 n = 0; n < k->n; n++) {
            bg.gitkeep = push(a, bg.gitkeep, k->list[n]);
        }
        bg.gitnow = bg.gitkeep.len;
        j->state = k->job ? JOB_RUN : JOB_DONE;
        Str text = istr(a, i+2);
        if (k->before.len) {
            os_write(os, *a, k->before, text);
        }
        if (k->sandbox == SANDBOX_OFF) {
            s->shgitkeep.len = 0;  // as shellguardfile does
        } else {
            Arena scratch = *a;
            shgitsnap(s, &scratch, &bg);
        }
        if (k->during.len) {
            os_write(os, *a, k->during, text);
        }
        Arena scratch = *a;
        Str   got     = shgitchanged(s, &scratch);
        Str   want    = k->want;
        if (want.len) {
            want = concat(&scratch, concat(&scratch, "[a program changed ", want),
                          ", which git runs outside any sandbox and this system's cannot hold: "
                          "tell the user, and look at it before running git]");
        }
        expect(t, concat(&scratch, "gitsums ", k->name), got, want);
    }
}
