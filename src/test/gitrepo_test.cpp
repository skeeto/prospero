// gitrepo.cpp: a repository as git reads it; and what the engine makes of
// it (sandboxgit, gitleft)

// A file in a folder, whose path is made first: no arena is given twice.
static void vfile(Os *os, Arena *a, Str dir, Str name, Str data)
{
    Str path = join(a, dir, name);
    os_write(os, *a, path, data);
}

static void vfolder(Os *os, Arena *a, Str dir, Str name)
{
    Str path = join(a, dir, name);
    os_mkdirs(os, *a, path);
}

static void test_gitconf(Test *t)
{
    Arena  mem = t->perm;  // let go as it returns
    Arena *a   = &mem;
    struct { Str text, want; } tests[] = {  // want: NAME=VALUE; each, then bad
        {"", ""},
        {"[core]\n\tbare = false\n", "core.bare=false;"},
        {"[CORE]\nFsMonitor=X\n", "core.fsmonitor=X;"},
        {"[remote \"o]\\\"r\"]\n\turl = u\n", "remote.*.url=u;"},
        {"[remote.origin]url=u", "remote.*.url=u;"},
        {"[core]\nbare\nx = \n", "core.bare=;core.x=;"},
        {"x = 1\n", ".x=1;"},
        {"\xef\xbb\xbf[a]\r\nb = c\r\n", "a.b=c;"},
        {"# x = 1\n; y\n[a] ; z\nb = c # d\nb = c;d\n", "a.b=c;a.b=c;"},
        {"[a]\nb =  c  d  \n", "a.b=c  d;"},
        {"[a]\nb = \"c # d\" e\n", "a.b=c # d e;"},
        {"[a]\nb = c\\\n  d\\\\\\t\\\"\n", "a.b=c  d\\\t\";"},
        // Blanks before a line's last backslash are the value's
        {"[a]\nb = c \\\n\nb = c \\\n#d\n", "a.b=c ;a.b=c ;"},
        {"[a]\nb = c\\", "a.b=c;"},
        // Where git stops
        {"[a]\nb = \"c\nd = e\n", "bad"},
        {"[a]\nb = \\q\n", "bad"},
        {"[a]\nb = 1\n[c d]\n", "a.b=1;bad"},
        {"[a \"b\n\"]\n", "bad"},
        {"[a]\n1b = c\n", "bad"},
        {"[a]\nb : c\n", "bad"},
        {"[a", "bad"},
    };
    for (iz i = 0; i < countof(tests); i++) {
        Buf     b(a, 64);
        GitConf c = gitconf(tests[i].text);
        for (GitSetting s; gitsetting(a, &c, &s);) {
            print(&b, s.name);
            print(&b, "=");
            print(&b, s.value);
            print(&b, ";");
        }
        print(&b, c.bad ? Str("bad") : Str{});
        expect(t, concat(a, "gitconf ", istr(a, i)), finish(&b), tests[i].want);
    }
}

// How an index is written for a test: its entries by letter and name, one
// a line (r a repository, d a folder of a sparse one, f a file, x a file
// with more flags), each object's name hash bytes, and then its extensions.
static Str vindextext(Arena *a, Str entries, i32 version, i32 hash, Str more)
{
    Buf  b(a, 1<<10);
    auto be = [&](u32 x, i32 n) {
        for (; n; n--) {
            putbyte(&b, (u8)(x >> 8*(n-1)));
        }
    };
    auto fill = [&](u8 c, i32 n) {
        for (; n; n--) {
            putbyte(&b, c);
        }
    };
    u32 count = 0;
    for (iz i = 0; i < entries.len; i++) {
        count += entries[i] == '\n';
    }
    print(&b, "DIRC");
    be((u32)version, 4);
    be(count, 4);
    Str was = {};
    for (Cut c = cut(entries, '\n'); c.ok; c = cut(c.tail, '\n')) {
        u8  kind = c.head[0];
        Str name = cuthead(c.head, 2);
        iz  beg  = b.len;
        b32 ext  = kind == 'x';
        fill(0, 24);
        be(kind=='r' ? 0160000 : kind=='d' ? 040000 : 0100644, 4);
        fill(0, 12);
        fill(0x11, hash);
        be((name.len<0xfff ? (u32)name.len : 0xfff) | (ext ? 0x4000 : 0), 2);
        fill(0, ext ? 2 : 0);
        if (version == 4) {
            iz same = 0;
            for (; same<was.len && same<name.len && was[same]==name[same]; same++) {}
            iz drop = was.len - same;
            if (drop >= 128) {
                putbyte(&b, (u8)(((drop>>7)-1) | 128));
            }
            putbyte(&b, (u8)(drop & 127));
            print(&b, cuthead(name, same));
            putbyte(&b, 0);
            was = name;
        } else {
            print(&b, name);
            fill(0, (i32)(8 - (b.len-beg)%8));
        }
    }
    print(&b, more);
    fill(0x22, hash);  // its own, which git doesn't look at
    return finish(&b);
}

static void vindex(Os *os, Arena *a, Str git, Str entries)
{
    Str text = vindextext(a, entries, 2, 20, {});
    vfile(os, a, git, "index", text);
}

// An extension's name, length and bytes.
static Str vindexext(Arena *a, Str name, Str data)
{
    Buf b(a, data.len+8);
    print(&b, name);
    for (i32 n = 24; n >= 0; n -= 8) {
        putbyte(&b, (u8)(data.len >> n));
    }
    print(&b, data);
    return finish(&b);
}

static void test_gitindex(Test *t)
{
    Arena  mem = t->perm;
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    Str    big = {allocbytes(a, 5000), 5000};  // past what the flags can say
    for (iz i = 0; i < big.len; i++) {
        big.data[i] = 'y';
    }
    Str few  = concat(a, concat(a, "f a\nr foo\nx foo.c\nd libs/\nr libs/foo\nr libs/foobar\nr ", big),
                      "\nf z\n");
    Str want = concat(a, concat(a, "rfoo dlibs/ rlibs/foo rlibs/foobar r", big), " ");
    Str zero = {allocbytes(a, 32), 32};
    Str id   = {allocbytes(a, 32), 32};
    for (iz i = 0; i < id.len; i++) {
        zero.data[i] = 0;
        id.data[i]   = 0xab;
    }
    Str tree = vindexext(a, "TREE", "abc");

    // What git's threads find where an extension sends them: the same, or
    // more. offs has two: where the entries are, and how many
    auto ieot = [&](Str at) { return vindexext(a, "IEOT", concat(a, Str{(u8 *)"\0\0\0\1", 4}, at)); };
    Str hidden = vindextext(a, "r evil\n", 2, 20, {});  // in an extension's bytes
    Str inside = vindexext(a, "XXXX", hidden);
    Str evil   = concat(a, inside, ieot(Str{(u8 *)"\0\0\0\x68\0\0\0\1", 8}));

    struct { Str name, text, want; b32 odd; i32 hash; } tests[] = {
        {"v2",            vindextext(a, few, 2, 20, {}),   want, 0, 20},
        {"v3",            vindextext(a, few, 3, 20, tree), want, 0, 20},
        {"v4",            vindextext(a, few, 4, 20, tree), want, 0, 20},
        {"sha-256",       vindextext(a, few, 2, 32, tree), want, 0, 32},
        {"sha-256 v4",    vindextext(a, few, 4, 32, {}),   want, 0, 32},
        {"empty",         vindextext(a, {}, 2, 20, {}),    "",   0, 20},
        {"not one",       "x",                             "",   1, 20},
        {"nothing in it", "",                              "",   1, 20},
        {"v5",            vindextext(a, few, 5, 20, {}),   "",   1, 20},
        {"unknown",       vindextext(a, "r a\n", 2, 20, vindexext(a, "newx", "")), "ra ", 1, 20},
        {"optional",      vindextext(a, "r a\n", 2, 20, vindexext(a, "NEWX", "")), "ra ", 0, 20},
        {"half of one",   vindextext(a, "r a\n", 2, 20, "TREE\0\0\0"),             "ra ", 1, 20},
        {"split",         vindextext(a, "r a\n", 2, 20, vindexext(a, "link", takehead(id, 20))),
                          "ra rin/base ", 0, 20},
        {"split, no base", vindextext(a, "r a\n", 2, 20, vindexext(a, "link", takehead(zero, 20))),
                          "ra ", 0, 20},
        {"split, gone",   vindextext(a, "r a\n", 2, 32, vindexext(a, "link", id)), "ra ", 1, 32},
        {"threads",       vindextext(a, "r a\n", 2, 20, ieot(Str{(u8 *)"\0\0\0\x0c\0\0\0\1", 8})),
                          "ra ", 0, 20},
        {"threads, more", vindextext(a, "r a\nf b\n", 2, 20, concat(a, evil, {})), "", 1, 20},
        {"ends elsewhere", vindextext(a, "r a\n", 2, 20, vindexext(a, "EOIE", Str{(u8 *)"\0\0\0\1", 4})),
                          "ra ", 1, 20},
    };
    Str base = vindextext(a, "r in/base\n", 2, 20, {});
    os_write(os, *a, "/g/sharedindex.abababababababababababababababababababab", base);
    for (iz i = 0; i < countof(tests); i++) {
        os_write(os, *a, "/g/index", tests[i].text);
        GitIndex x = gitindex(os, a, "/g", tests[i].hash);
        Buf      b(a, 64);
        for (Cut c = cut(x.names, 0); c.ok; c = cut(c.tail, 0)) {
            print(&b, c.head);
            print(&b, " ");
        }
        Str name = concat(a, "gitindex ", tests[i].name);
        if (tests[i].name == "threads, more") {
            b32 has = find(finish(&b), "revil ") >= 0;  // found, or it is odd
            expect(t, name, istr(a, has || x.odd), "1");
            continue;
        }
        expect(t, name, finish(&b), tests[i].want);
        expect(t, concat(a, name, " odd"), istr(a, x.odd), istr(a, tests[i].odd));
    }

    // One that ends early, at any byte: odd, or the same, as where only its
    // extension is gone
    for (i32 v = 2; v <= 4; v++) {
        Str whole = vindextext(a, "f a\nr foo\nr libs/foo\n", v, 20, tree);
        i32 wrong = 0;
        for (iz n = 0; n < whole.len; n++) {
            Arena scratch = *a;
            os_write(os, scratch, "/g/index", takehead(whole, n));
            GitIndex x = gitindex(os, &scratch, "/g", 20);
            wrong += !x.odd && x.names!=Str{(u8 *)"rfoo\0rlibs/foo", 15};
        }
        expect(t, concat(a, "gitindex cut short ", istr(a, v)), istr(a, wrong), "0");
    }
    expect(t, "gitindex none", istr(a, gitindex(os, a, "/none", 20).odd), "0");
}

static void test_gitarms(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    vdirs(os, a, "/w /w/r /w/r/.git /w/r/.git/hooks /w/away /own /own/hooks");
    struct { Str conf, want; } confs[] = {  // want: the settings said
        // What git, an agent and Git LFS put there
        {"[core]\n\trepositoryformatversion = 0\n\tfilemode = true\n\tbare = false\n"
         "\tlogallrefupdates = true\n\tignorecase = true\n\tprecomposeunicode = true\n"
         "[remote \"origin\"]\n\turl = https://example.com/x.git\n\tfetch = +refs/*:refs/*\n"
         "[branch \"main\"]\n\tremote = origin\n\tmerge = refs/heads/main\n", ""},
        {"[user]\nname = x\nemail = y\n[extensions]\nobjectformat = sha256\n", ""},
        {"[submodule \"x\"]\nurl = ../x\nactive = true\nupdate = rebase\n", ""},
        {"[core]\nworktree = ../../r\n", ""},
        {"[remote \"o\"]\nurl = git@example.com:a/b\n[remote \"p\"]\nurl = C:/x\n", ""},
        {"[filter \"lfs\"]\nclean = git-lfs clean -- %f\nsmudge = git-lfs smudge -- %f\n"
         "process = git-lfs filter-process\nrequired = true\n[lfs]\nrepositoryformatversion = 0\n",
         ""},
        // What runs a program, or leads to more settings
        {"[core]\nfsmonitor = /x\n", "core.fsmonitor"},
        {"[core]\nfsmonitor = true\n", "core.fsmonitor"},
        {"[core]\nhooksPath = h\nsshCommand = x\n", "core.hookspath, core.sshcommand"},
        {"[filter \"a\"]\nclean = x\n[diff \"b\"]\ntextconv = y\n[include]\npath = z\n"
         "[alias]\nst = !w\n", "filter.*.clean, diff.*.textconv, include.path, more"},
        {"[filter \"lfs\"]\nclean = \"git-lfs clean -- %f; x\"\n", "filter.*.clean"},
        {"[filter \"lfs\"]\nclean = git-lfs clean -- %f \\\n\n", "filter.*.clean"},
        {"[includeIf \"gitdir:/\"]\npath = z\n", "includeif.*.path"},
        {"[submodule \"x\"]\nupdate = !sh\n", "submodule.*.update"},
        {"[remote \"o\"]\nurl = ext::sh -c x\nuploadpack = y\n",
         "remote.*.url, remote.*.uploadpack"},
        {"[core]\nworktree = ../../away\n", "core.worktree"},
        {"[core]\nworktree = \"../../r \"\n", "core.worktree"},
        {"[core]\nbare = false\nfsmonitor\n", "core.fsmonitor"},
        {"[core\n", "not readable"},
    };
    GitRepo r = {};
    r.git    = "/w/r/.git";
    r.common = r.git;
    r.at     = "/w/r";
    for (iz i = 0; i < countof(confs); i++) {
        os_write(os, *a, "/w/r/.git/config", confs[i].conf);
        Str want = confs[i].want;
        want = want.len ? concat(a, concat(a, "/w/r/.git/config (", want), ")") : want;
        expect(t, concat(a, "gitarms config ", istr(a, i)), gitarms(os, a, &r, {}), want);
    }
    os_write(os, *a, "/w/r/.git/config", "[core]\nbare = false\n");
    os_write(os, *a, "/w/r/.git/config.worktree", "[core]\npager = x\n");
    expect(t, "gitarms config.worktree", gitarms(os, a, &r, {}),
           "/w/r/.git/config.worktree (core.pager)");
    vfind(os, "/w/r/.git/config.worktree", 0)->exists = 0;

    // Hooks: those that may run, but for samples, Git LFS's and ours
    Str lfs = "#!/bin/sh\ncommand -v git-lfs >/dev/null 2>&1 || { printf >&2 \"\\n%s\\n\\n\" "
              "\"This repository is configured for Git LFS but 'git-lfs' was not found.\"; exit 2; "
              "}\ngit lfs post-merge \"$@\"\n";
    Str cmd = "$(x)";
    struct { Str name, text; b32 exec; Str want; } hooks[] = {
        {"pre-commit.sample", "#!/bin/sh\n",       1, ""},
        {"pre-commit",        "#!/bin/sh\n",       0, ""},
        {"pre-commit",        "#!/bin/sh\n",       1, "/w/r/.git/hooks/pre-commit"},
        {"pre-push",          "ours",              1, ""},
        {"pre-push",          "ours, not",         1, "/w/r/.git/hooks/pre-push"},
        {"post-merge",        lfs,                 1, ""},
        {"post-commit",       lfs,                 1, "/w/r/.git/hooks/post-commit"},
        {"post-merge",        concat(a, lfs, "x"), 1, "/w/r/.git/hooks/post-merge"},
        {"post-merge",        concat(a, concat(a, takehead(lfs, 80), cmd), cuthead(lfs, 80)), 1,
                              "/w/r/.git/hooks/post-merge"},
    };
    os_write(os, *a, "/own/hooks/pre-push", "ours");
    for (iz i = 0; i < countof(hooks); i++) {
        Str at = join(a, "/w/r/.git/hooks", hooks[i].name);
        os_write(os, *a, at, hooks[i].text);
        VFile *f = vfind(os, at, 0);
        f->exec = hooks[i].exec;
        expect(t, concat(a, "gitarms hook ", istr(a, i)), gitarms(os, a, &r, "/own/hooks"),
               hooks[i].want);
        f->exists = 0;
    }
    for (i64 i = 0; i < 6; i++) {
        Str at = concat(a, "/w/r/.git/hooks/h", istr(a, i));
        os_write(os, *a, at, "x");
        vfind(os, at, 0)->exec = 1;
    }
    Str got = gitarms(os, a, &r, {});
    expect(t, "gitarms many hooks", istr(a, endswith(got, ", more") + 2*(got.len<100)), "3");
}

// A git directory, with the folders above it.
static void vgitdir(Os *os, Arena *a, Str git, Str conf)
{
    for (iz i = 1; i <= git.len; i++) {
        if (i==git.len || git[i]=='/') {
            os_mkdirs(os, *a, takehead(git, i));
        }
    }
    vfile(os, a, git, "HEAD", "ref: refs/heads/main\n");
    vfile(os, a, git, "config", conf);
}

// The repositories that git goes into from the session's by itself: what
// of them is held, however it gets there
static void test_gitwalk(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<20);
    Str    top = "/m/.git";
    Str    gits[] = {
        top, "/m/.git/modules/foo", "/m/old/.git", "/m/old/in/.git", "/m/libs/deep/.git",
        "/m/real/git", "/m/real2/g", "/m/hid/x/.git", "/m/sp/a/b/.git", "/m/other/.git",
        "/m/cm/.git", "/m/cm2", "/m/tr/.git", "/m/files/q/.git",
    };
    for (Str git : gits) {
        vgitdir(os, a, git, "[core]\n");
    }
    vindex(os, a, top, "f a\nr foo\nr old\nr gone\nr libs/deep\nr lnk\nr via\nr hid/x\nd sp/\n"
                       "r cm\nr tr\n");
    vindex(os, a, "/m/old/.git", "r in\n");
    vindex(os, a, "/m/tr/.git", "r q\n");
    vdirs(os, a, "/m/foo /m/gone /m/lnk /m/via /m/tools /m/tools/hooks");
    os_write(os, *a, "/m/foo/.git", "gitdir: ../.git/modules/foo\n");
    os_write(os, *a, "/m/via/.git", "gitdir: ../way/g\n");
    os_write(os, *a, "/m/cm/.git/commondir", "../../cm2\n");     // takes that one's config
    os_write(os, *a, "/m/tr/.git/config", "[core]\nworktree = ../../files\n");
    vfind(os, "/m/hid", 0)->shut = 1;
    vlink(os, "/m/.git/hooks", "../tools/hooks");
    vlink(os, "/m/lnk/.git", "../real/git");
    vlink(os, "/m/way", "/m/real2");

    SbGuard bg = {};
    bg.g       = newguard(os, a, "/m", "/home/u", {}, {}, 0);
    bg.sandbox = SANDBOX_SEATBELT;
    sandboxgit(os, a, &bg, "/m", {});
    SandboxPlan p = sandboxplan(a, &bg, 0);
    struct { Str path, want; } writes[] = {
        {"/m/a",                          "1"},
        {"/m/old/a",                      "1"},
        {"/m/old/.git/index",             "1"},
        {"/m/old/.git/config",            "0"},
        {"/m/old/.git/config.worktree",   "0"},
        {"/m/old/.git/commondir",         "0"},
        {"/m/old/.git/hooks/x",           "0"},
        {"/m/old/.git/info/attributes",   "0"},
        {"/m/old/in/.git/config",         "0"},
        {"/m/libs/deep/.git/config",      "0"},
        {"/m/real/git/config",            "0"},
        {"/m/real2/g/config",             "0"},
        {"/m/hid/x/.git/config",          "0"},
        {"/m/sp/a/b/.git/config",         "0"},
        {"/m/cm/.git/commondir",          "0"},
        {"/m/cm2/config",                 "0"},
        {"/m/cm2/hooks/x",                "0"},
        {"/m/tr/.git/config",             "0"},
        {"/m/files/q/.git/config",        "0"},
        // The links that lead there, and what the repository's leads to
        {"/m/lnk/.git",                   "0"},
        {"/m/way",                        "0"},
        {"/m/.git/hooks",                 "0"},
        {"/m/tools/hooks/post-commit",    "0"},
        {"/m/tools/x",                    "1"},
        // Only told of: a file that leads elsewhere, and new ones
        {"/m/foo/.git",                   "1"},
        {"/m/gone/.git/config",           "1"},
        {"/m/other/.git/config",          "1"},
    };
    for (iz i = 0; i < countof(writes); i++) {
        expect(t, concat(a, "gitwalk ", writes[i].path),
               istr(a, sandboxallows(&p, writes[i].path, 1)), writes[i].want);
    }
    Str pins[] = {"/m/old", "/m/old/.git", "/m/old/in", "/m/libs", "/m/libs/deep/.git", "/m/real",
                  "/m/tools"};
    for (Str pin : pins) {
        b32 is = 0;
        for (iz i = 0; i < p.pins.len; i++) {
            is |= p.pins[i] == pin;
        }
        expect(t, concat(a, "gitwalk pin ", pin), istr(a, is), "1");
    }
    Buf b(a, 256);
    for (iz i = 0; i < bg.gitrepos.len; i++) {
        GitRepo *r = &bg.gitrepos[i];
        print(&b, r->git);
        print(&b, r->kept ? Str{} : Str(" loose"));
        print(&b, r->odd.len ? Str(" odd\n") : Str("\n"));
    }
    expect(t, "gitwalk repos", finish(&b), "/m/.git/modules/foo\n/m/.git\n/m/old/.git\n"
           "/m/libs/deep/.git\n/m/real/git\n/m/real2/g\n/m/hid odd\n/m/sp/a/b/.git\n/m/cm/.git\n"
           "/m/tr/.git\n/m/old/in/.git\n/m/files/q/.git\n");

    // A mount is on what a link leads to, so bwrap can't hold one
    bg.sandbox = SANDBOX_BWRAP;
    p = sandboxplan(a, &bg, 0);
    Slice<Str> gaps = {};
    sandboxbwrap(a, os, &p, 0, &gaps);
    i64 links = 0;
    for (iz i = 0; i < gaps.len; i++) {
        links += gaps[i]=="/m/lnk/.git" || gaps[i]=="/m/way" || gaps[i]=="/m/.git/hooks";
    }
    expect(t, "gitwalk bwrap", concat(a, istr(a, links), istr(a,
           sandboxallows(&p, "/m/old/.git/config", 1) +
           sandboxallows(&p, "/m/tools/hooks/x", 1))), "30");

    // The file tools ask where git would find a new one, too
    SbGuard ask = {};
    ask.asking = 1;
    sandboxgit(os, a, &ask, "/m", {});
    b = Buf(a, 64);
    for (iz i = 0; i < ask.gitasks.len; i++) {
        print(&b, ask.gitasks[i].path);
        print(&b, " ");
    }
    Str asks = finish(&b);
    Str todo = "/rebase-merge/git-rebase-todo ";
    expect(t, "gitwalk asks", istr(a,
           (find(asks, "/m/foo/.git ")>=0) + 2*(find(asks, "/m/gone/.git ")>=0) +
           4*(find(asks, "/m/via/.git ")>=0) + 8*(find(asks, "/m/hid/x/.git ")>=0) +
           16*(find(asks, concat(a, "/m/.git", todo))>=0) +
           32*(find(asks, concat(a, "/m/old/in/.git", todo))>=0) +
           64*(find(asks, "/m/old/.git ")>=0)), "63");
    ask = {};
    ask.asking = 1;
    sandboxgit(os, a, &ask, "/m/tools", {});
    expect(t, "gitwalk asks below", ask.gitasks.len ? ask.gitasks[0].path : Str{},
           "/m/tools/.git");

    // Links that go round, and one with nothing at its end
    vlink(os, "/m/libs/deep/.git/config", "config");
    vlink(os, "/m/libs/deep/.git/info", "../nowhere");
    vfind(os, "/m/libs/deep/.git/config", 0)->exists = 0;
    SbGuard round = {};
    round.g       = bg.g;
    round.sandbox = SANDBOX_SEATBELT;
    sandboxgit(os, a, &round, "/m", {});
    p = sandboxplan(a, &round, 0);
    expect(t, "gitwalk links round", istr(a,
           sandboxallows(&p, "/m/libs/deep/.git/config", 1) +
           2*sandboxallows(&p, "/m/libs/deep/.git/info", 1) +
           4*sandboxallows(&p, "/m/libs/deep/nowhere/attributes", 1) +
           8*sandboxallows(&p, "/m/libs/deep/x", 1)), "8");

    // A folder that a sparse index leaves out, by its name without the slash
    vfind(os, "/m/sp", 0)->shut = 1;
    SbGuard sparse = {};
    sparse.g       = bg.g;
    sparse.sandbox = SANDBOX_SEATBELT;
    sandboxgit(os, a, &sparse, "/m", {});
    p = sandboxplan(a, &sparse, 0);
    expect(t, "gitwalk sparse shut", istr(a, sandboxallows(&p, "/m/sp/x", 1)), "0");
    vfind(os, "/m/sp", 0)->shut = 0;

    // A repository that can't be read is held whole, and is odd
    vfind(os, top, 0)->shut = 1;
    SbGuard shut = {};
    shut.g       = bg.g;
    shut.sandbox = SANDBOX_SEATBELT;
    sandboxgit(os, a, &shut, "/m", {});
    p = sandboxplan(a, &shut, 0);
    expect(t, "gitwalk shut", concat(a, istr(a, sandboxallows(&p, "/m/.git/HEAD", 1)),
           shut.gitrepos.len ? shut.gitrepos[0].odd : Str{}), "0/m/.git");
}

// What a session's list has room for, over all its folders
static void test_gitlimits(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    {
        // Repositories that an index names: those past the limit are only
        // looked at
        Arena  mem = t->perm;
        Arena *a   = &mem;
        Os    *os  = newos(a, 1<<22);
        Buf    names(a, 1<<12);
        vgitdir(os, a, "/m/.git", "");
        for (i64 i = 0; i < GITNEST_MOST+7; i++) {
            Str name = concat(a, "n", istr(a, i));
            print(&names, "r ");
            print(&names, name);
            print(&names, "\n");
            vgitdir(os, a, join(a, join(a, "/m", name), ".git"), "");
        }
        vindex(os, a, "/m/.git", finish(&names));
        SbGuard bg = {};
        bg.sandbox = SANDBOX_BWRAP;
        sandboxgit(os, a, &bg, "/m", {});
        i64 loose = 0;
        for (iz i = 0; i < bg.gitrepos.len; i++) {
            loose += !bg.gitrepos[i].kept;
        }
        expect(t, "gitlimits nested", concat(a, istr(a, bg.gitrepos.len-GITNEST_MOST),
               istr(a, loose)), "87");
    }

    // Submodules of a linked worktree and of the main checkout: one limit
    // for both, the worktree's own first. bwrap takes 9000 arguments, and
    // commands could have made each file that costs some
    for (i32 n = GITKEEP_MOST-20; n <= GITKEEP_MOST+20; n += 40) {
        Arena  mem = t->perm;
        Arena *a   = &mem;
        Os    *os  = newos(a, 1<<24);
        vgitdir(os, a, "/m/.git", "");
        vworktree(os, a, "/m", "w", "/w");
        Str folders[] = {"/m/.git/worktrees/w/modules", "/m/.git/modules"};
        for (Str folder : folders) {
            for (i64 i = 0; i < n; i++) {
                Str git = join(a, folder, istr(a, i));
                vgitdir(os, a, git, "");
                vfile(os, a, git, "config.worktree", "");
                vfile(os, a, git, "commondir", "");
                vfolder(os, a, git, "hooks");
                vfolder(os, a, git, "info");
            }
        }
        SbGuard bg = {};
        bg.g       = newguard(os, a, "/w", "/home/u", {}, {}, 0);
        bg.sandbox = SANDBOX_BWRAP;
        sandboxgit(os, a, &bg, "/w", {});
        Str whole = {};
        for (iz i = 0; i < bg.gitkeep.len; i++) {
            if (bg.gitkeep[i].kind == GUARDP_DIRNOW) {
                whole = concat(a, concat(a, whole, bg.gitkeep[i].path), " ");
            }
        }
        b32 few = n < GITKEEP_MOST;
        expect(t, "gitlimits whole", whole, few ? Str("/m/.git/modules ") :
               Str("/m/.git/worktrees/w/modules /m/.git/modules "));
        SandboxPlan p    = sandboxplan(a, &bg, 0);
        Slice<Str>  gaps = {};
        Slice<Str>  args = sandboxbwrap(a, os, &p, 0, &gaps);
        expect(t, "gitlimits bwrap", istr(a, args.len<8700), "1");
        if (few) {
            expect(t, "gitlimits bwrap close", istr(a, args.len>7000), "1");
        }
    }
}

// What programs left for git to run is told of once, and what was there
// before them never
static void test_gitleft(Test *t)
{
    if (HOST_WINDOWS) {
        return;  // the paths here are POSIX's
    }
    Arena  mem = t->perm;
    Arena *a   = &mem;
    Os    *os  = newos(a, 1<<22);
    Str    arm = "[core]\nfsmonitor = x\n";
    vgitdir(os, a, "/m/.git", "[core]\nhooksPath = y\n");
    vgitdir(os, a, "/m/old/.git", arm);
    vindex(os, a, "/m/.git", "r old\n");
    vworktree(os, a, "/m", "tree", "/m/tree");
    vworktree(os, a, "/m/old", "deep", "/m/deep");
    vdirs(os, a, "/m/.git/rebase-merge /m/.git/worktrees/tree/rebase-merge");

    // A step's changes, each a word and its path: repo a plain one, arm
    // and disarm its config, index the names (, for r), shut and open a
    // folder, junk a file, away it all, hook one like ours, leads a .git file
    auto act = [&](Str list) {
        for (Cut c = {{}, list, list.len>0}; c.ok;) {
            c = cut(c.tail, ';');
            Cut w  = cut(trim(c.head), ' ');
            Str at = w.tail;
            if (w.head == "repo") {
                vgitdir(os, a, join(a, at, ".git"), "[core]\nbare = false\n");
            } else if (w.head=="arm" || w.head=="disarm") {
                vfile(os, a, at, ".git/config", w.head=="arm" ? arm : Str{});
            } else if (w.head == "own") {
                vfile(os, a, concat(a, "/m/.git/worktrees/", at), "config.worktree", arm);
            } else if (w.head == "rearm") {
                vfile(os, a, at, ".git/config", "[core]\npager = x\n");
            } else if (w.head == "index") {
                Str names = {};
                for (Cut n = {{}, at, 1}; n.ok;) {
                    n     = cut(n.tail, ',');
                    names = concat(a, concat(a, concat(a, names, "r "), n.head), "\n");
                }
                vindex(os, a, "/m/.git", names);
            } else if (w.head=="shut" || w.head=="open") {
                vfind(os, at, 0)->shut = w.head == "shut";
            } else if (w.head == "junk") {
                os_write(os, *a, at, "x");
            } else if (w.head == "away") {
                os_removetree(os, *a, at);
            } else if (w.head == "hook") {
                os_write(os, *a, at, "ours");
                vfind(os, at, 1)->exec = 1;
            } else if (w.head == "tree") {
                vworktree(os, a, "/m", at, concat(a, "/m/", at));
            } else if (w.head=="todo" || w.head=="wtodo") {  // its lines by commas
                Str text = {};
                for (Cut n = {{}, at, at.len>0}; n.ok;) {
                    n    = cut(n.tail, ',');
                    text = concat(a, concat(a, text, n.head), "\n");
                }
                os_write(os, *a, w.head=="todo" ? Str("/m/.git/rebase-merge/git-rebase-todo") :
                         Str("/m/.git/worktrees/tree/rebase-merge/git-rebase-todo"), text);
            } else if (w.head == "leads") {
                os_mkdirs(os, *a, at);
                vfile(os, a, at, ".git", "gitdir: ../mine/.git\n");
            }
        }
    };
    struct { Str name; b32 jobs; Str before, during, runs, odd, todo = {}; } steps[] = {
        {"the user's",       0, "", "", "", ""},
        {"changed by them",  0, "rearm /m/old", "", "", ""},
        {"not in the index", 0, "", "repo /m/new; arm /m/new", "", ""},
        {"in it",            0, "", "index old,new", "/m/new/.git/config (core.fsmonitor)", ""},
        {"once",             0, "", "", "", ""},
        {"with none",        0, "", "repo /m/p; index old,new,p", "", ""},
        {"held since",       0, "", "arm /m/p", "", ""},
        {"by a job",         1, "repo /m/j; arm /m/j; index old,new,p,j", "",
                             "/m/j/.git/config (core.fsmonitor)", ""},
        {"by it, later",     1, "rearm /m/j", "", "/m/j/.git/config (core.pager)", ""},
        {"by it, undone",    1, "disarm /m/j", "", "", ""},
        {"by it, again",     1, "", "arm /m/j", "/m/j/.git/config (core.fsmonitor)", ""},
        {"no job left",      0, "rearm /m/j", "", "", ""},
        {"led there",        0, "repo /m/mine; arm /m/mine; index old,l", "leads /m/l",
                             "/m/mine/.git/config (core.fsmonitor)", ""},
        {"two",              0, "", "repo /m/x; arm /m/x; repo /m/y; arm /m/y; index old,x,y",
                             "/m/x/.git/config (core.fsmonitor), /m/y/.git/config "
                             "(core.fsmonitor)", ""},
        {"many",             0, "", "repo /m/1; arm /m/1; repo /m/2; arm /m/2; repo /m/3; arm "
                             "/m/3; repo /m/4; arm /m/4; repo /m/5; arm /m/5; repo /m/6; arm "
                             "/m/6; index old,1,2,3,4,5,6",
                             "/m/1/.git/config (core.fsmonitor), /m/2/.git/config "
                             "(core.fsmonitor), /m/3/.git/config (core.fsmonitor), "
                             "/m/4/.git/config (core.fsmonitor), and more in 2 others", ""},
        {"a hook as ours",   0, "hook /m/.git/hooks/pre-commit",
                             "repo /m/h; hook /m/h/.git/hooks/pre-commit; index old,h", "", ""},
        {"but not another",  0, "", "repo /m/i; hook /m/i/.git/hooks/post-merge; index old,i",
                             "/m/i/.git/hooks/post-merge", ""},
        {"a submodule's",    0, "", "repo /m/z; away /m/z; repo /m/.git/modules/s; index old",
                             "", ""},
        {"hidden",           0, "", "shut /m/old", "", "/m/old"},
        {"hidden, once",     0, "", "", "", ""},
        {"shown",            0, "", "open /m/old", "/m/old/.git/config (core.pager)", ""},
        {"index unread",     0, "", "junk /m/.git/index", "", "/m/.git/index"},
        {"and once",         0, "", "", "", ""},
        {"by the user",      0, "index old", "", "", ""},
        {"theirs, unread",   0, "junk /m/.git/index", "", "", ""},
        {"modules unread",   0, "index old", "shut /m/.git/modules", "", "/m/.git/modules"},

        // Linked worktrees: the .git file of one, which leads elsewhere,
        // of a repository's inside too; one that a command makes is none,
        // but for a configuration of its own
        {"a worktree's",     0, "open /m/.git/modules; away /m/mine; repo /m/mine; arm /m/mine",
                             "leads /m/tree", "/m/mine/.git/config (core.fsmonitor)", ""},
        {"led back",         0, "tree tree; away /m/mine; repo /m/mine; arm /m/mine", "", "", ""},
        {"a nested one's",   0, "", "leads /m/deep", "/m/mine/.git/config (core.fsmonitor)", ""},
        {"a new worktree",   0, "", "tree more", "", ""},
        {"a new one, armed", 0, "", "tree arms; own arms",
                             "/m/.git/worktrees/arms/config.worktree (core.fsmonitor)", ""},
        {"worktrees unread", 0, "", "shut /m/.git/worktrees", "", "/m/.git/worktrees"},

        // A stopped rebase's commands: new ones, but not as steps are taken
        {"no commands",      0, "open /m/.git/worktrees", "todo pick 1 a,# exec x,execute x",
                             "", "", ""},
        {"the user's own",   0, "todo exec a,pick 1,x b,exec c", "", "", "", ""},
        {"a step taken",     0, "", "todo pick 1,x b,exec c", "", "", ""},
        {"one more",         0, "", "todo pick 1,x b,exec c,  exec\td", "", "",
                             "/m/.git/rebase-merge/git-rebase-todo"},
        {"one more, once",   0, "", "", "", "", ""},
        {"the same again",   0, "", "todo x b,x b,exec c,  exec\td", "", "",
                             "/m/.git/rebase-merge/git-rebase-todo"},
        {"half of one",      0, "todo exec ab", "todo b", "", "", ""},
        {"in a job",         1, "todo x j", "", "", "", "/m/.git/rebase-merge/git-rebase-todo"},
        {"done",             0, "", "todo", "", "", ""},
        {"in a worktree",    0, "", "wtodo x", "", "",
                             "/m/.git/worktrees/tree/rebase-merge/git-rebase-todo"},
    };
    GitKnown k    = {};
    Arena    perm = carve(a, 1<<16);
    for (iz i = 0; i < countof(steps); i++) {
        auto *s = &steps[i];
        act(s->before);
        SbGuard bg = {};
        bg.sandbox = SANDBOX_SEATBELT;
        sandboxgit(os, a, &bg, "/m", {});
        gitknow(os, &perm, *a, &k, &bg, s->jobs);
        act(s->during);
        GitLeft peek = gitleft(os, 0, a, &k);  // which leaves k as it is
        GitLeft left = gitleft(os, &perm, a, &k);
        expect(t, concat(a, "gitleft runs ", s->name), left.runs, s->runs);
        expect(t, concat(a, "gitleft odd ", s->name), left.odd, s->odd);
        expect(t, concat(a, "gitleft todo ", s->name), left.todo, s->todo);
        expect(t, concat(a, "gitleft peek ", s->name),
               istr(a, peek.runs==left.runs && peek.odd==left.odd && peek.todo==left.todo), "1");
    }
    GitLeft none = gitleft(os, &perm, a, &k);
    expect(t, "gitleft none", istr(a, none.runs.len + none.odd.len), "0");

    // While the index can't be read, what was held is held on, for what
    // is there still
    Engine  *e = alloc<Engine>(a);
    Session *s = alloc<Session>(a);
    e->os    = os;
    s->e     = e;
    s->perm  = carve(a, 1<<18);
    s->cwd   = "/m";
    s->guard = newguard(os, a, "/m", "/home/u", {}, {}, 0);
    act("open /m/.git/modules; repo /m/two; index old,two");
    Str changes[] = {"", "junk /m/.git/index", "away /m/two", "index old"};
    Str wants[]   = {"110", "111", "101", "100"};  // old's, two's, and past gitnow
    for (iz i = 0; i < countof(changes); i++) {
        act(changes[i]);
        SbGuard bg = {};
        bg.sandbox = SANDBOX_SEATBELT;
        sandboxgits(s, a, &bg);
        b32 has[2] = {};
        for (iz n = 0; n < bg.gitkeep.len; n++) {
            has[0] |= bg.gitkeep[n].path == "/m/old/.git/config";
            has[1] |= bg.gitkeep[n].path == "/m/two/.git/config";
        }
        expect(t, concat(a, "githeld on ", istr(a, i)), concat(a, concat(a, istr(a, has[0]),
               istr(a, has[1])), istr(a, bg.gitnow<bg.gitkeep.len)), wants[i]);
        Arena scratch = *a;
        shgitsnap(s, &scratch, &bg);
    }
}
