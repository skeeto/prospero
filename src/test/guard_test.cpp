// Guard tests: normalization (POSIX and Windows forms), containment,
// real paths through symlinks, hints, and denials

static void test_guard(Test *t)
{
    Arena *a = &t->perm;

    struct { Str cwd; Str path; Str want; } posix[] = {
        {"/a/b", "c", "/a/b/c"},
        {"/a/b", "../x", "/a/x"},
        {"/a/b", "/etc/passwd", "/etc/passwd"},
        {"/a", "../../..", "/"},
        {"/a/b", "./c/./d/../e", "/a/b/c/e"},
        {"/a/b", "c//d/", "/a/b/c/d"},
        {"/a/b", ".", "/a/b"},
        {"/", "x", "/x"},
        {"/a/b", "c\\d", "/a/b/c\\d"},
        {"/a/b", "x.", "/a/b/x."},          // Win32 rules do not apply
        {"/a/b", ".. /x", "/a/b/.. /x"},
        {"/a/b", "C:x", "/a/b/C:x"},
        {"/a/b", "\\\\?\\C:\\x", "/a/b/\\\\?\\C:\\x"},
    };
    for (iz i = 0; i < countof(posix); i++) {
        Str got = normpath(a, posix[i].cwd, posix[i].path, 0);
        expect(t, concat(a, "posix ", posix[i].path), got, posix[i].want);
    }

    struct { Str cwd; Str path; Str want; } win[] = {
        {"C:\\Users\\me", "x\\y", "C:/Users/me/x/y"},
        {"c:/w", "..\\..\\z", "C:/z"},
        {"C:/w", "D:/q", "D:/q"},
        {"C:/w", "d:\\Q", "D:/Q"},
        {"C:/w/v", "\\x", "C:/x"},
        {"//srv/share/dir", "../x", "//srv/share/x"},
        {"//srv/share/dir", "../../..", "//srv/share/"},
        {"//srv/share/dir", "\\x", "//srv/share/x"},
        {"C:\\w", ".", "C:/w"},
        {"C:/w", "//x", "//x/"},
        {"C:/w", "/\\a\\b", "//a/b/"},
        // Extended-length forms
        {"C:/w", "\\\\?\\C:\\x\\y", "C:/x/y"},
        {"C:/w", "//?/c:/a/../b", "C:/b"},
        {"C:/w", "\\\\?\\UNC\\srv\\share\\d", "//srv/share/d"},
        {"C:/w", "\\\\?\\unc\\srv\\share", "//srv/share/"},
        {"C:/w", "\\\\?\\UNC\\?\\C:\\x", "C:/x"},
        {"C:/w", "\\\\?\\GLOBALROOT\\Device\\x", "//?/GLOBALROOT/Device/x"},
        {"\\\\?\\C:\\w", "x", "C:/w/x"},
        // Devices keep a root of their own
        {"C:/w", "\\\\.\\pipe\\p", "//./pipe/p"},
        // Drive-relative
        {"C:/w", "C:x\\y", "C:/w/x/y"},
        {"C:/w", "c:", "C:/w"},
        {"C:/w", "D:x", "D:/x"},
        {"//srv/share/d", "C:x", "C:/x"},
        // Trailing dots and spaces, as Win32 drops them
        {"C:/w", "a./b ", "C:/w/a/b"},
        {"C:/w", ".. \\x", "C:/w/x"},  // a name, not the parent
        {"C:/w", "x\\...\\y", "C:/w/x/y"},
        {"C:/w", "x\\. .\\y", "C:/w/x/y"},
        {"C:/w", "..\\..\\..", "C:/"},
    };
    for (iz i = 0; i < countof(win); i++) {
        Str got = normpath(a, win[i].cwd, win[i].path, 1);
        expect(t, concat(a, "windows ", win[i].path), got, win[i].want);
        Str again = normpath(a, win[i].cwd, got, 1);
        expect(t, concat(a, "windows idempotent ", win[i].path), again, got);
    }

    // Extended-length prefixes in one another: copied once, not once each
    {
        Arena tmp = *a;
        Buf   b(&tmp, 1<<12);
        print(&b, "\\\\");
        for (i32 i = 0; i < 600; i++) {
            print(&b, "?\\UNC\\");
        }
        print(&b, "srv\\share\\d");
        Str   path = finish(&b);
        Arena few  = carve(&tmp, 1<<16);
        expect(t, "windows prefixes", normpath(&few, "C:/w", path, 1), "//srv/share/d");
    }

    // A working directory that is no Windows path, as a Linux
    // container's session's is, and a rooted path: no drive to borrow,
    // and no crash (a session on biron, 2026-11-20)
    expect(t, "windows rooted, posix cwd", istr(a, normpath(a, "/work", "/tmp/x", 1).len >= 0), "1");
    expect(t, "windows relative, posix cwd", istr(a, normpath(a, "/work", "src/a.c", 1).len >= 0), "1");

    // Random paths from the characters that matter: always rooted, no
    // empty, "." or ".." names, and normalized already once normalized
    {
        Str alpha = "/\\.. ?:CcUuNnx~";
        u64 rng   = 1;
        i32 bad   = 0;
        for (i32 n = 0; n < 20000; n++) {
            Arena tmp = *a;
            u8    buf[16];
            rng = rng*0x9e3779b97f4a7c15u + 1;
            iz len = (iz)(rng>>60);
            for (iz i = 0; i < len; i++) {
                rng = rng*0x9e3779b97f4a7c15u + 1;
                buf[i] = alpha[(iz)((rng>>33) % (u64)alpha.len)];
            }
            for (b32 w = 0; w < 2; w++) {
                Str cwd  = w ? Str("C:/w") : Str("/w");
                Str p    = normpath(&tmp, cwd, {buf, len}, w);
                iz  root = pathroot(p, w);
                b32 ok   = root > 0 && normpath(&tmp, cwd, p, w) == p;
                for (Str rest = cuthead(p, root); ok && rest.len;) {
                    Cut c = cut(rest, '/');
                    ok   = c.head.len && c.head!="." && c.head!="..";
                    rest = c.tail;
                }
                if (!ok && bad++ < 3) {
                    expect(t, concat(&tmp, "random path ", {buf, len}), p, "(normalized)");
                }
            }
        }
        expect(t, "random paths normalize", istr(a, bad), "0");
    }

    expect(t, "within itself", istr(a, within("/a/b", "/a/b", 0)), "1");
    expect(t, "within below", istr(a, within("/a/b", "/a/b/c", 0)), "1");
    expect(t, "within sibling", istr(a, within("/a/b", "/a/bc", 0)), "0");
    expect(t, "within case posix", istr(a, within("/a/B", "/a/b/c", 0)), "0");
    expect(t, "within case windows", istr(a, within("C:/Users/Me", "C:/users/me/x", 1)), "1");
    expect(t, "within root", istr(a, within("/", "/anything", 0)), "1");
    expect(t, "within drive root", istr(a, within("C:/", "c:/x", 1)), "1");
    expect(t, "within other drive", istr(a, within("C:/", "D:/x", 1)), "0");
    expect(t, "within unc", istr(a, within("//srv/share/", "//SRV/Share/x", 1)), "1");

    struct { Str dir; Str sysroot; b32 win; Str want; } launch[] = {
        {"/",                     {},             0, "1"},
        {"/Users/me",             {},             0, "0"},
        {"/usr/..",               {},             0, "1"},
        {"rel",                   {},             0, "0"},
        {"C:/Windows/System32",   "C:\\WINDOWS",  1, "1"},
        {"c:\\windows\\SysWOW64", "C:\\Windows",  1, "1"},
        {"C:/Windows",            "C:\\Windows",  1, "1"},
        {"C:/WindowsApps",        "C:\\Windows",  1, "0"},
        {"C:/Users/me",           "C:\\Windows",  1, "0"},
        {"D:/Windows/System32",   "C:\\Windows",  1, "0"},
        {"C:/Windows/System32",   {},             1, "0"},
        {"C:/x",                  "C:\\",         1, "0"},
        {"C:/",                   "C:\\Windows",  1, "0"},
    };
    for (iz i = 0; i < countof(launch); i++) {
        b32 got = launcherdir(t->perm, launch[i].dir, launch[i].sysroot, launch[i].win);
        expect(t, concat(a, "launcherdir ", launch[i].dir), istr(a, got), launch[i].want);
    }

    struct { Str path; Str home; Str want; } homes[] = {
        {"~", "/home/u", "/home/u"},
        {"~/x", "/home/u", "/home/u/x"},
        {"~user/x", "/home/u", "~user/x"},
        {"~/x", "", "~/x"},
        {"a/~", "/home/u", "a/~"},
    };
    for (iz i = 0; i < countof(homes); i++) {
        Str got = expandhome(a, homes[i].path, homes[i].home, 0);
        expect(t, concat(a, "home ", homes[i].path), got, homes[i].want);
    }
    struct { Str path; Str home; Str want; } tildes[] = {
        {"/home/u", "/home/u", "~"},
        {"/home/u/x/y", "/home/u", "~/x/y"},
        {"/home/u/x", "/home/u/", "~/x"},
        {"/home/user/x", "/home/u", "/home/user/x"},
        {"/home/U/x", "/home/u", "/home/U/x"},
        {"/home", "/home/u", "/home"},
        {"/x", "/", "/x"},
        {"/x", "", "/x"},
        {"C:/Users/Me/src", "C:\\Users\\me", "~/src"},
        {"C:\\Users\\Me\\src", "C:\\Users\\Me", "~\\src"},
        {"C:\\Users\\Mel", "C:\\Users\\Me", "C:\\Users\\Mel"},
        {"D:/x", "D:\\", "D:/x"},
    };
    for (iz i = 0; i < countof(tildes); i++) {
        Str got = tildeform(a, tildes[i].path, tildes[i].home);
        expect(t, concat(a, "tilde form ", tildes[i].path), got, tildes[i].want);
    }
    struct { Str path; Str dir; Str want; } belows[] = {
        {"/w/a/b.c", "/w/a", "b.c"},
        {"/w/ab/c", "/w/a", "/w/ab/c"},
        {"/w/A/b.c", "/w/a", "/w/A/b.c"},
        {"/w/a", "/w/a", "/w/a"},
        {"/w/a/", "/w/a", "/w/a/"},
        {"/w/a/b.c", "", "/w/a/b.c"},
        {"C:/Users/me/w/AGENTS.md", "C:\\Users\\me\\w", "AGENTS.md"},
        {"c:/users/Me/w/x/y.c", "C:\\Users\\me\\w", "x/y.c"},
        {"C:\\Users\\me\\w\\x\\y.c", "C:\\Users\\me\\w", "x\\y.c"},
        {"C:/Users/me/work/y.c", "C:\\Users\\me\\w", "C:/Users/me/work/y.c"},
        {"//srv/share/w/y.c", "\\\\srv\\share\\w", "y.c"},
    };
    for (iz i = 0; i < countof(belows); i++) {
        Str got = belowdir(belows[i].dir, belows[i].path);
        expect(t, concat(a, "below ", belows[i].path), got, belows[i].want);
    }

    // A workspace on a virtual file system with symlinks
    Os *os = newos(a, 1<<20);
    Str dirs[] = {
        "/w", "/w/src", "/w/foo", "/x/extra", "/s/sess", "/s/sess/out",
        "/etc", "/home/u", "/private/tmp/w2",
    };
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    Str files[] = {"/w/src/x.c", "/w/foo/bar", "/etc/passwd", "/s/sess/out/c1.log"};
    for (iz i = 0; i < countof(files); i++) {
        os_write(os, *a, files[i], "data");
    }
    vlink(os, "/w/out", "/etc");          // leads out
    vlink(os, "/w/inner", "/w/src");      // stays in
    vlink(os, "/w/loop", "/w/loop");      // never resolves
    vlink(os, "/tmp", "/private/tmp");    // a root reached through a link

    expect(t, "realpath through a link",
           realpathof(os, a, "/w/out/passwd", 0), "/etc/passwd");
    expect(t, "realpath of a missing name through a link",
           realpathof(os, a, "/w/out/new/x.txt", 0), "/etc/new/x.txt");
    expect(t, "realpath of a missing name",
           realpathof(os, a, "/w/new.txt", 0), "/w/new.txt");
    expect(t, "realpath of nothing", realpathof(os, a, "/nope/x", 0), Str{});
    {
        // A made-up path hundreds of names deep costs few lookups
        Buf deep(a, 1024);
        print(&deep, "/w");
        for (i32 i = 0; i < 300; i++) {
            print(&deep, "/d");
        }
        Str path = finish(&deep);
        os->realpaths = 0;
        expect(t, "realpath of a deep missing path",
               realpathof(os, a, path, 0), path);
        expect(t, "realpath of a deep missing path (lookups)",
               istr(a, os->realpaths <= 20), "1");
    }

    Str   extra[] = {"/x/extra", "/tmp/w2", "/missing/root"};
    Guard g = newguard(os, a, "/w", "/home/u", {extra, countof(extra), countof(extra)},
                       "/s/sess", 0);
    expect(t, "guard roots", istr(a, g.roots.len), "4");

    struct { Str path; b32 read; Str want; } cases[] = {
        // want: normalized path, then I(nside), D(iverged), or O(utside)
        {"src/x.c",                 1, "/w/src/x.c I"},
        {"new.txt",                 0, "/w/new.txt I"},
        {"deep/new/dir/f",          0, "/w/deep/new/dir/f I"},
        {"../x",                    0, "/x O"},
        {"/etc/passwd",             1, "/etc/passwd O"},
        {"~/notes",                 1, "/home/u/notes O"},
        {"~",                       1, "/home/u O"},
        {"~user/x",                 0, "/w/~user/x I"},
        {"out/passwd",              1, "/w/out/passwd D"},
        {"out/new.txt",             0, "/w/out/new.txt D"},
        {"out",                     0, "/w/out D"},
        {"inner/x.c",               1, "/w/inner/x.c I"},
        {"loop/x",                  0, "/w/loop/x I"},  // as a missing name
        {"/x/extra/f",              0, "/x/extra/f I"},
        {"/x/extrafile",            0, "/x/extrafile O"},
        {"/tmp/w2/f",               0, "/tmp/w2/f I"},
        {"/private/tmp/w2/f",       0, "/private/tmp/w2/f I"},
        {"/missing/root/f",         0, "/missing/root/f O"},
        {"/s/sess/out/c1.log",      1, "/s/sess/out/c1.log I"},
        {"/s/sess/out/c1.log",      0, "/s/sess/out/c1.log O"},
        {"/s/sess/events.jsonl",    0, "/s/sess/events.jsonl O"},
        {"src/../../w/src/x.c",     1, "/w/src/x.c I"},
        {"/c/x",                    1, "/c/x O"},  // no drives off Windows
        {"/cygdrive/c/x",           1, "/cygdrive/c/x O"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        GuardPath gp = guardpath(os, a, &g, cases[i].path, cases[i].read);
        Str got = concat(a, gp.path, gp.inside ? Str(" I") : gp.diverged ? Str(" D") : Str(" O"));
        Str name = concat(a, cases[i].read ? Str("guard read ") : Str("guard write "),
                          cases[i].path);
        expect(t, name, got, cases[i].want);
    }
    GuardPath nul = guardpath(os, a, &g, Str{(u8 *)"x\0/../../etc", 12}, 1);
    expect(t, "guard null byte", istr(a, nul.inside), "0");
    GuardPath dv = guardpath(os, a, &g, "out/passwd", 1);
    expect(t, "guard diverged real", dv.real, "/etc/passwd");

    // Where a path leads is looked up once: with a link there since, it
    // is still what is opened, so nothing, and is judged again as it is
    VLink *links = os->links;
    {
        GuardPath gp = guardpath(os, a, &g, "inner/x.c", 0);
        expect(t, "guard real", guardreal(&gp).path, "/w/src/x.c");
        vlink(os, "/w/src", "/etc");
        os->realpaths = 0;
        guardjudge(&g, &gp, 0);
        expect(t, "guard judged again", concat(a, guardreal(&gp).path,
               istr(a, gp.inside*10 + os->realpaths)), "/w/src/x.c10");
        expect(t, "guard opens no new link", istr(a, os_read(os, a, guardreal(&gp), 99).err),
               istr(a, READ_NOTFOUND));
        os->links = links;
    }

    // A root may keep the real path that it had when the user opened it
    {
        Guard k = newguard(os, a, "/w", "/home/u", {}, "", 0);
        guardadd(os, a, &k, "/tmp/w2", ROOT_HIDDEN|ROOT_MISSING, "/x/extra");
        GuardPath now = guardpath(os, a, &k, "/tmp/w2/f", 0);
        GuardPath was = guardpath(os, a, &k, "/x/extra/f", 0);
        expect(t, "guard root as opened", istr(a, now.inside*100 + now.diverged*10 + was.inside), "11");
    }

    // A session's own folder, two names down from one shared: null once
    // a link is in the place of either
    {
        os_mkdirs(os, *a, "/private/tmp");
        os_mkdirs(os, *a, "/private/tmp/p-1/s1");
        struct { Str link, want; } own[] = {
            {{},                     "/private/tmp/p-1/s1"},
            {"/private/tmp/p-1/s1",  "-"},
            {"/private/tmp/p-1",     "-"},
        };
        for (iz i = 0; i < countof(own); i++) {
            if (own[i].link.len) {
                vlink(os, own[i].link, "/etc");
            }
            Str real = ownreal(os, a, "/tmp/p-1/s1", 0);
            expect(t, concat(a, "ownreal ", own[i].link), real.data ? real : Str("-"), own[i].want);
            Guard o = newguard(os, a, "/w", "/home/u", {}, "", 0);
            guardadd(os, a, &o, "/tmp/p-1/s1", ROOT_HIDDEN|ROOT_OWN);
            expect(t, concat(a, "own root ", own[i].link),
                   istr(a, guardpath(os, a, &o, "/tmp/p-1/s1/x", 0).inside), istr(a, !own[i].link.len));
            os->links = links;
        }
    }

    // What a patch removes: a link goes itself, judged by where it is
    // and by where it leads
    vlink(os, "/w/l1", "/w/src/x.c");
    vlink(os, "/w/l2", "/etc/passwd");
    vlink(os, "/etc/l3", "/w/src/x.c");
    struct { Str path, link, want; } gone[] = {
        {"src/x.c",   {},        "I"},
        {"inner/x.c", {},        "I"},   // the file, in a folder that is a link
        {"none.c",    {},        "I"},
        {"l1",        "/w/l1",   "I"},
        {"l2",        "/w/l2",   "D"},
        {"out/l3",    "/etc/l3", "DL"},  // in the project only by where it leads
        {"/etc/l3",   "/etc/l3", "O"},
    };
    for (iz i = 0; i < countof(gone); i++) {
        GuardPath gp = guardpath(os, a, &g, gone[i].path, 0);
        guardlink(os, a, &g, &gp);
        Str got = concat(a, gp.inside ? Str("I") : gp.diverged ? Str("D") : Str("O"),
                         gp.linkout ? Str("L") : Str(""));
        expect(t, concat(a, "guard link ", gone[i].path), gp.link, gone[i].link);
        expect(t, concat(a, "guard link judged ", gone[i].path), got, gone[i].want);
    }
    {
        GuardPath gp = guardpath(os, a, &g, "out/l3", 0);
        expect(t, "guard link leads in", istr(a, gp.inside), "1");
        guardlink(os, a, &g, &gp);
        expect(t, "guard link why", guardwhy(a, "edit", &gp, "/w"), "edit of /w/out/l3 leads "
               "through a symbolic link to /etc/l3, which is outside the working directory /w");
        expect(t, "guard link never always", guardgrant(a, &g, &gp, 0), Str{});
        Guard k = newguard(os, a, "/w", "/home/u", {}, "", 0);
        guarddeny(os, a, &k, "/w/foo");
        vlink(os, "/w/foo/l4", "/w/src/x.c");
        gp = guardpath(os, a, &k, "/w/foo/l4", 0);
        guardlink(os, a, &k, &gp);
        expect(t, "guard link in a deny", concat(a, gp.deny, istr(a, gp.inside)), "/w/foo0");
    }
    os->links = links;

    // Hints: the same trailing names inside the workspace
    struct { Str path; b32 read; b32 create; Str want; } hints[] = {
        {"/q/foo/bar",   1, 0, "/w/foo/bar +"},
        {"/a/b/src/x.c", 1, 0, "/w/src/x.c +"},
        {"/new/x.txt",   0, 1, "/w/x.txt -"},
        {"/q/foo/n.txt", 0, 1, "/w/foo/n.txt -"},
        {"/q/zzz",       1, 0, " "},
        {"/",            1, 0, " "},
        {"/q/c1.log",    1, 0, " "},
        {"/q/out/c1.log", 1, 0, "/s/sess/out/c1.log +"},
    };
    for (iz i = 0; i < countof(hints); i++) {
        GuardHint h = guardhint(os, a, &g, hints[i].path, hints[i].read, hints[i].create);
        Str got = concat(a, h.path, h.path.data ? (h.exists ? Str(" +") : Str(" -")) : Str(" "));
        expect(t, concat(a, "hint ", hints[i].path), got, hints[i].want);
    }

    // Hints keep at most HINT_PARTS trailing names, so a long path costs
    // a bounded number of lookups
    os_write(os, *a, "/w/2/3/4/5/6/7/8/f", "data");
    os_write(os, *a, "/w/1/2/3/4/5/6/7/8/g", "data");
    {
        GuardHint h = guardhint(os, a, &g, "/q/2/3/4/5/6/7/8/f", 1, 0);
        expect(t, "hint of eight names", h.path, "/w/2/3/4/5/6/7/8/f");
        h = guardhint(os, a, &g, "/q/1/2/3/4/5/6/7/8/g", 1, 0);
        expect(t, "hint of nine names", h.path, Str{});

        Buf deep(a, 1024);
        print(&deep, "/q");
        for (i32 i = 0; i < 300; i++) {
            print(&deep, "/a");
        }
        print(&deep, "/src/x.c");
        os->realpaths = 0;
        h = guardhint(os, a, &g, finish(&deep), 1, 1);
        expect(t, "hint of a deep path", h.path, "/w/src/x.c");
        expect(t, "hint of a deep path (lookups)", istr(a, os->realpaths <= 20), "1");
        Buf miss(a, 1024);
        print(&miss, "/q");
        for (i32 i = 0; i < 300; i++) {
            print(&miss, "/a");
        }
        print(&miss, "/none.txt");
        os->realpaths = 0;
        h = guardhint(os, a, &g, finish(&miss), 0, 1);
        expect(t, "hint of a deep new file", h.path, "/w/none.txt");
        expect(t, "hint of a deep new file (lookups)", istr(a, os->realpaths <= 20), "1");
    }

    // Windows: drives, case, prefixes, and the trailing dots
    Os *wos = newos(a, 1<<20);
    os_mkdirs(wos, *a, "C:/W");
    os_mkdirs(wos, *a, "C:/W/Sub");
    os_write(wos, *a, "C:/W/Sub/f.txt", "data");
    Guard wg = newguard(wos, a, "C:\\W", "C:\\Users\\me", {}, "", 1);
    struct { Str path; Str want; } wcases[] = {
        {"Sub\\f.txt",                  "C:/W/Sub/f.txt I"},
        {"c:\\W\\Sub\\f.txt",           "C:/W/Sub/f.txt I"},
        {"\\\\?\\C:\\W\\Sub\\f.txt",    "C:/W/Sub/f.txt I"},
        {"C:Sub\\f.txt",                "C:/W/Sub/f.txt I"},
        {"Sub. \\f.txt",                "C:/W/Sub/f.txt I"},
        {"Sub\\..\\..\\x",              "C:/x O"},
        {".. \\x",                      "C:/W/x I"},
        {"D:\\x",                       "D:/x O"},
        {"D:x",                         "D:/x O"},
        {"\\x",                         "C:/x O"},
        {"\\\\srv\\share\\x",           "//srv/share/x O"},
        {"\\\\?\\UNC\\srv\\share\\x",   "//srv/share/x O"},
        {"\\\\.\\pipe\\x",              "//./pipe/x O"},
        {"~\\x",                        "C:/Users/me/x O"},
        {"C:/W2/x",                     "C:/W2/x O"},
        // Drives as MSYS2, Git Bash and Cygwin print them
        {"/c/W/Sub/f.txt",              "C:/W/Sub/f.txt I"},
        {"/C/W/Sub",                    "C:/W/Sub I"},
        {"/cygdrive/c/W/Sub/f.txt",     "C:/W/Sub/f.txt I"},
        {"/d/x",                        "D:/x O"},
        {"/c",                          "C:/ O"},
        {"/cygdrive/d",                 "D:/ O"},
        {"/cygdrive/",                  "C:/cygdrive O"},
        {"/mnt/c/x",                    "C:/mnt/c/x O"},
        {"/cx/y",                       "C:/cx/y O"},
        {"/tmp/x",                      "C:/tmp/x O"},
        {"\\c\\x",                      "C:/c/x O"},
        {"//c/x",                       "//c/x/ O"},
    };
    for (iz i = 0; i < countof(wcases); i++) {
        GuardPath gp = guardpath(wos, a, &wg, wcases[i].path, 0);
        Str got = concat(a, gp.path, gp.inside ? Str(" I") : gp.diverged ? Str(" D") : Str(" O"));
        expect(t, concat(a, "guard windows ", wcases[i].path), got, wcases[i].want);
    }
    GuardPath wl = guardpath(wos, a, &wg, "c:/w/sub/x", 0);
    expect(t, "guard windows case, lexically", istr(a, within(wg.roots[0].lex, wl.path, 1)), "1");

    // Denials
    GuardDenial d = {};
    d.tool = "write";
    d.gp   = guardpath(os, a, &g, "/q/foo/bar", 0);
    d.cwd  = g.cwd;
    d.hint = guardhint(os, a, &g, d.gp.path, 0, 1);
    Str deny = guarddenial(a, &d);
    expect(t, "denial policy", istr(a, find(deny, "outside the working directory /w")>0 &&
                                      find(deny, "cannot ask the user")>0 &&
                                      find(deny, "Did you mean /w/foo/bar?")>0), "1");
    d.by   = DENY_USER;
    d.note = "use the copy inside";
    deny   = guarddenial(a, &d);
    expect(t, "denial user", istr(a, find(deny, "denied by the user")>=0 &&
                                    find(deny, "unless the user asks you to")>0), "1");
    expect(t, "denial user note last", istr(a, endswith(deny,
           "final response.\n\nThe user's note: use the copy inside")), "1");
    d.by   = DENY_TIMEOUT;
    d.wait = 30;
    deny   = guarddenial(a, &d);
    expect(t, "denial timeout", istr(a, find(deny, "nobody answered within 30 seconds")>0 &&
                                       find(deny, "as with the shell")>0 &&
                                       find(deny, "in your final response.")>0), "1");
    d.by   = DENY_STEER;
    deny   = guarddenial(a, &d);
    expect(t, "denial steer", istr(a, find(deny, "sent a new message")>0), "1");
    d.by   = DENY_CANCEL;
    expect(t, "denial cancel", guarddenial(a, &d), "Not run: the user cancelled the turn.");

    d.by   = DENY_POLICY;
    d.gp   = guardpath(os, a, &g, "out/passwd", 0);
    d.hint = {};
    deny   = guarddenial(a, &d);
    expect(t, "denial symlink", istr(a, find(deny, "symbolic link to /etc/passwd")>0), "1");

    // Prospero's configuration is asked about wherever it is, and inside
    // the working directory is not called outside it
    GuardPath cg = {};
    cg.path   = "/w/themes.ini";
    cg.inside = 1;
    cg.config = 1;
    expect(t, "why config inside", guardwhy(a, "edit", &cg, "/w"),
           "edit of /w/themes.ini changes Prospero's own configuration, which "
           "chooses what runs and where the agent may go, so each change to it "
           "is asked about");
    cg.path   = "/q/prospero.ini";
    cg.inside = 0;
    expect(t, "why config outside", guardwhy(a, "edit", &cg, "/w"),
           "edit of /q/prospero.ini is outside the working directory /w, and "
           "changes Prospero's own configuration, which chooses what runs and "
           "where the agent may go, so each change to it is asked about");
    d.gp   = guardpath(os, a, &g, "/new.txt", 0);
    d.hint = guardhint(os, a, &g, d.gp.path, 0, 1);
    deny   = guarddenial(a, &d);
    expect(t, "denial example", istr(a, find(deny, "(for example /w/new.txt)")>0), "1");
    deny   = guardstatedenial(a, "write", "/s/sessions/x/events.jsonl", "/s", "/w");
    Str denr = guardstatedenial(a, "read", "/s/sessions/x/events.jsonl", "/s", "/w", 0, 1);
    expect(t, "denial state read", istr(a, startswith(denr, "Permission denied: read of "
           "/s/sessions/x/events.jsonl would read the harness's state directory /s, where")),
           "1");
    denr = guardstatedenial(a, "rg's read", "/", "/s", "/w", 1, 1);
    expect(t, "denial state held", denr,
           "Permission denied: rg's read of / would read all that is in it, and it holds the "
           "harness's state directory /s, where it keeps its sessions' logs, approvals and "
           "credentials. Bypass mode lets you go anywhere else, but never there, so nothing "
           "was done. Give paths that leave that directory out.");
    expect(t, "denial state", deny,
           "Permission denied: write of /s/sessions/x/events.jsonl would write "
           "under the harness's state directory /s, where it keeps its "
           "sessions' logs, locks and caches. Bypass mode allows writes "
           "outside the working directory, but never there, so nothing was "
           "done. Do not retry this path. Write somewhere else instead, for "
           "example inside /w.");

    // What "always" grants: the directory, a search's directory itself,
    // the file alone in a root or the home directory, never those whole,
    // and where a link leads out, the real directory
    struct { Str path; b32 isdir; Str want; } grants[] = {
        {"/x/y/f.txt",   0, "/x/y"},
        {"/x/y",         1, "/x/y"},
        {"/f.txt",       0, "/f.txt"},
        {"/home/u/f",    0, "/home/u/f"},
        {"~/sub/f",      0, "/home/u/sub"},
        {"/",            1, "(none)"},
        {"/home/u",      1, "(none)"},
        {"/home/u/",     1, "(none)"},
        {"out/passwd",   0, "/etc"},
        {"out",          1, "/etc"},
    };
    for (iz i = 0; i < countof(grants); i++) {
        GuardPath gp = guardpath(os, a, &g, grants[i].path, 1);
        Str       gr = guardgrant(a, &g, &gp, grants[i].isdir);
        expect(t, concat(a, "grant ", grants[i].path), gr.data ? gr : Str("(none)"),
               grants[i].want);
    }

    // Grants and temporary directories as hidden roots: a directory not
    // made yet, a file, one for reads alone, and /tmp, which is a link
    // here as on macOS, where a link planted inside leads out still
    os_mkdirs(os, *a, "/private/tmp");
    os_mkdirs(os, *a, "/g");
    os_write(os, *a, "/g/file.txt", "data");
    os_write(os, *a, "/private/tmp/near/x.c", "data");
    vlink(os, "/private/tmp/evil", "/etc");
    Guard h = newguard(os, a, "/w", "/home/u", {}, "/s/sess", 0);
    guardadd(os, a, &h, "/g/later", ROOT_HIDDEN|ROOT_MISSING);
    guardadd(os, a, &h, "/g/file.txt", ROOT_HIDDEN|ROOT_MISSING);
    guardadd(os, a, &h, "/x/extra", ROOT_HIDDEN|ROOT_MISSING|ROOT_READ);
    guardadd(os, a, &h, "/tmp", ROOT_HIDDEN);
    guardadd(os, a, &h, "/nowhere", ROOT_HIDDEN);
    expect(t, "hidden roots", istr(a, h.roots.len), "6");
    expect(t, "hidden root real", h.roots[5].real, "/private/tmp");
    struct { Str path; b32 read; Str want; } hidden[] = {
        {"/g/later/new.txt",    0, "/g/later/new.txt I"},
        {"/g/later",            0, "/g/later I"},
        {"/g/other.txt",        0, "/g/other.txt O"},
        {"/g/file.txt",         0, "/g/file.txt I"},
        {"/x/extra/f",          1, "/x/extra/f I"},
        {"/x/extra/f",          0, "/x/extra/f O"},
        {"/tmp/t.txt",          0, "/tmp/t.txt I"},
        {"/private/tmp/t.txt",  0, "/private/tmp/t.txt I"},
        {"/tmp/evil/passwd",    1, "/tmp/evil/passwd D"},
        {"/nowhere/f",          0, "/nowhere/f O"},
    };
    for (iz i = 0; i < countof(hidden); i++) {
        GuardPath gp = guardpath(os, a, &h, hidden[i].path, hidden[i].read);
        Str got = concat(a, gp.path, gp.inside ? Str(" I") : gp.diverged ? Str(" D") : Str(" O"));
        expect(t, concat(a, "hidden root ", hidden[i].path), got, hidden[i].want);
    }
    // A hint is never in a hidden root
    GuardHint nh = guardhint(os, a, &h, "/q/near/x.c", 1, 0);
    expect(t, "no hint in a hidden root", nh.path.data ? nh.path : Str("(none)"), "(none)");

    // The user's denies (the Permissions pane): a hole in the working
    // directory and in a grant, a grant inside a deny opening it again,
    // and the deny holding each path that is not inside, through a link
    // too; searches leave out what a deny holds, lexically
    os_mkdirs(os, *a, "/w/sec");
    os_mkdirs(os, *a, "/w/sec/open");
    os_mkdirs(os, *a, "/g/hid");
    vlink(os, "/w/tosec", "/w/sec");
    Guard dg = newguard(os, a, "/w", "/home/u", {}, "", 0);
    guardadd(os, a, &dg, "/g", ROOT_HIDDEN|ROOT_MISSING);
    guardadd(os, a, &dg, "/w/sec/open", ROOT_HIDDEN|ROOT_MISSING|ROOT_READ);
    expect(t, "no denies", istr(a, guardhasdeny(&dg)), "0");
    guarddeny(os, a, &dg, "/w/sec");
    guarddeny(os, a, &dg, "/g/hid");
    guarddeny(os, a, &dg, "/elsewhere");
    expect(t, "denies", istr(a, guardhasdeny(&dg)), "1");
    struct { Str path; b32 read; Str want; } denies[] = {
        {"/w/x.c",            0, "/w/x.c I"},
        {"/w/sec/s.txt",      1, "/w/sec/s.txt O /w/sec"},
        {"/w/sec",            1, "/w/sec O /w/sec"},
        {"/w/secret.txt",     0, "/w/secret.txt I"},
        {"/w/sec/open/o.txt", 1, "/w/sec/open/o.txt I"},
        {"/w/sec/open/o.txt", 0, "/w/sec/open/o.txt O /w/sec"},
        {"/w/tosec/s.txt",    1, "/w/tosec/s.txt O /w/sec"},
        {"/g/f.txt",          0, "/g/f.txt I"},
        {"/g/hid/f.txt",      0, "/g/hid/f.txt O /g/hid"},
        {"/elsewhere/f",      0, "/elsewhere/f O /elsewhere"},
        {"/other/f",          0, "/other/f O"},
    };
    for (iz i = 0; i < countof(denies); i++) {
        GuardPath gp = guardpath(os, a, &dg, denies[i].path, denies[i].read);
        Str got = concat(a, gp.path, gp.inside ? Str(" I") : gp.diverged ? Str(" D") : Str(" O"));
        got = gp.deny.data ? concat(a, concat(a, got, " "), gp.deny) : got;
        expect(t, concat(a, "deny ", denies[i].path), got, denies[i].want);
    }
    struct { Str path; Str want; } lex[] = {
        {"/w/sec/s.txt",      "/w/sec"},
        {"/w/sec/open/o.txt", "-"},
        {"/w/tosec/s.txt",    "-"},  // searches follow no links
        {"/w/x.c",            "-"},
        {"/g/hid",            "/g/hid"},
    };
    for (iz i = 0; i < countof(lex); i++) {
        Str got = guarddenylex(&dg, lex[i].path);
        expect(t, concat(a, "denylex ", lex[i].path), got.data ? got : Str("-"), lex[i].want);
    }

    // Prospero's state directory in the workspace: a hole as a deny is, one
    // that nobody made, but for the roots in it: the session's own folder,
    // to read, and its work folder. So where the workspace is that very
    // folder, and through a link into it, or by its name out of it.
    {
        Str dirs[] = {"/u", "/u/st", "/u/st/me", "/u/st/me/work", "/u/st/you", "/u/src"};
        for (iz i = 0; i < countof(dirs); i++) {
            os_mkdirs(os, *a, dirs[i]);
        }
        vlink(os, "/u/in", "/u/st");
        vlink(os, "/u/st/out", "/u/src");
        vlink(os, "/w/st", "/u/st");
        Guard sg = newguard(os, a, "/u", "/home/u", {}, "/u/st/me", 0);
        guardadd(os, a, &sg, "/u/st/me/work", ROOT_HIDDEN|ROOT_MISSING);
        Guard at = newguard(os, a, "/u/st", "/home/u", {}, "/u/st/me", 0);
        Guard to = newguard(os, a, "/w", "/home/u", {}, "/u/st/me", 0);
        guardstate(os, a, &sg, "/u/st");
        guardstate(os, a, &at, "/u/st");
        guardstate(os, a, &to, "/u/st");
        expect(t, "state no deny", istr(a, guardhasdeny(&sg)), "0");
        struct { Guard *g; Str path; b32 read; Str want; } states[] = {
            {&sg, "/u/x",              0, "I"},
            {&sg, "/u/stx",            0, "I"},
            {&sg, "/u/st",             1, "O /u/st"},
            {&sg, "/u/st/x",           1, "O /u/st"},
            {&sg, "/u/st/x",           0, "O /u/st"},
            {&sg, "/u/st/you/x",       1, "O /u/st"},
            {&sg, "/u/st/me/x",        1, "I"},
            {&sg, "/u/st/me/x",        0, "O /u/st"},
            {&sg, "/u/st/me/work/x",   0, "I"},
            {&sg, "/u/in/x",           1, "O /u/st"},
            {&sg, "/u/st/out/x",       1, "I"},   // it leads back out
            {&sg, "/elsewhere/x",      1, "O"},
            {&at, "/u/st/x",           1, "O /u/st"},
            {&at, "/u/st/me/x",        1, "I"},
            {&to, "/u/st/x",           1, "O /u/st"},
            {&to, "/w/st/x",           1, "D /u/st"},
            {&to, "/u/x",              1, "O"},
        };
        for (iz i = 0; i < countof(states); i++) {
            GuardPath gp = guardpath(os, a, states[i].g, states[i].path, states[i].read);
            Str got = gp.inside ? Str("I") : gp.diverged ? Str("D") : Str("O");
            got = gp.state.data ? concat(a, concat(a, got, " "), gp.state) : got;
            got = gp.deny.data ? concat(a, got, " denied") : got;
            expect(t, concat(a, concat(a, "state ", istr(a, i)), states[i].path), got,
                   states[i].want);
        }

        // Of a search's results, and of a folder that holds it
        Str lex = guarddenylex(&sg, "/u/st/you/x", 1);
        expect(t, "state lex", lex.data ? lex : Str("-"), "/u/st");
        lex = guarddenylex(&sg, "/u/st/you/x");
        expect(t, "state lex no deny", lex.data ? lex : Str("-"), "-");
        lex = guarddenylex(&sg, "/u/st/me/x", 1);
        expect(t, "state lex own", lex.data ? lex : Str("-"), "-");
        struct { Str path, real, want; } held[] = {
            {"/u",       "/u",    "/u/st"},
            {"/",        "/",     "/u/st"},
            {"/u/st",    "/u/st", "-"},
            {"/u/st/me", {},      "-"},
            {"/u/src",   {},      "-"},
            {"/w/tou",   "/u",    "/u/st"},  // through a link
        };
        for (iz i = 0; i < countof(held); i++) {
            Str got = guardstateunder(&sg, held[i].path, held[i].real);
            expect(t, concat(a, "state under ", held[i].path), got.data ? got : Str("-"),
                   held[i].want);
        }
        expect(t, "state no denyunder", istr(a, guarddenyunder(&sg, "/u", "/u", 1).data != 0),
               "0");

        // What an ask says, and a denial after one
        GuardPath gp = guardpath(os, a, &sg, "/u/st/x", 1);
        expect(t, "state why", guardwhy(a, "read", &gp, "/u"),
               "read of /u/st/x is in Prospero's own state directory (/u/st), which holds its "
               "sessions, approvals and credentials, so each use of it is asked about");
        gp = guardpath(os, a, &sg, "/u/st", 1);
        expect(t, "state why itself", guardwhy(a, "glob", &gp, "/u"),
               "glob of /u/st is Prospero's own state directory, which holds its sessions, "
               "approvals and credentials, so each use of it is asked about");
        gp = guardpath(os, a, &to, "/w/st/x", 0);
        gp.config = 1;
        expect(t, "state why by a link", guardwhy(a, "write", &gp, "/w"),
               "write of /w/st/x leads through a symbolic link to /u/st/x, which is in "
               "Prospero's own state directory (/u/st), which holds its sessions, approvals "
               "and credentials, and changes its configuration, so each use of it is asked "
               "about");
        GuardDenial sd = {};
        sd.tool     = "rg's read";
        sd.gp       = guardpath(os, a, &sg, "/u", 1);
        sd.gp.state = "/u/st";
        sd.gp.holds = 1;
        sd.cwd      = "/u";
        sd.by       = DENY_USER;
        expect(t, "state held denied", guarddenial(a, &sd),
               "Permission denied by the user: rg's read of /u covers Prospero's own state "
               "directory (/u/st), which holds its sessions, approvals and credentials, so "
               "each use of it is asked about. Nothing was done. Give paths that leave /u/st "
               "out.");
        sd.gp.config = 1;
        expect(t, "state held config", istr(a, find(guardwhy(a, "x's write", &sd.gp, "/u"),
               " covers Prospero's own configuration and state directory (/u/st), which ")>0),
               "1");
    }

    // A deny under a directory handed to a program whole: lexically, for
    // real through a link, never the directory itself, nor one inside the
    // deny, and a grant inside it opens nothing (each real path given as
    // realpathof would, were /w/tog a link to /g)
    struct { Str path, real, want; } under[] = {
        {"/w",          "/w",          "/w/sec"},
        {"/",           "/",           "/w/sec"},
        {"/w/sec",      "/w/sec",      "-"},       // the deny itself
        {"/w/tosec",    "/w/sec",      "-"},       // the same, by a link
        {"/w/sec/open", "/w/sec/open", "-"},       // inside it
        {"/w/sub",      "/w/sub",      "-"},
        {"/w/tog",      "/g",          "/g/hid"},  // through a link
        {"/w/tog",      {},            "-"},       // with no real path
        {"/g",          {},            "/g/hid"},
        {"/w/secret",   "/w/secret",   "-"},       // a prefix, not a parent
    };
    for (iz i = 0; i < countof(under); i++) {
        Str got = guarddenyunder(&dg, under[i].path, under[i].real);
        expect(t, concat(a, "denyunder ", under[i].path), got.data ? got : Str("-"),
               under[i].want);
    }
    Guard nd = newguard(os, a, "/w", "/home/u", {}, "", 0);
    expect(t, "denyunder none", istr(a, guarddenyunder(&nd, "/", "/").data != 0), "0");

    // Other sessions' worktrees, a hole not the user's: only with any
    {
        Guard wg = newguard(os, a, "/w", "/home/u", {}, "", 0);
        guardhole(os, a, &wg, "/w/.prospero/worktrees");
        Str d = guarddenyunder(&wg, "/w", "/w");
        expect(t, "holeunder deny only", d.data ? d : Str("-"), "-");
        Str h = guarddenyunder(&wg, "/w", "/w", 1);
        expect(t, "holeunder any", h.data ? h : Str("-"), "/w/.prospero/worktrees");
        Str in = guarddenyunder(&wg, "/w/.prospero/worktrees/x", "/w/.prospero/worktrees/x", 1);
        expect(t, "holeunder inside", in.data ? in : Str("-"), "-");
        Str sib = guarddenyunder(&wg, "/w/src", "/w/src", 1);
        expect(t, "holeunder beside", sib.data ? sib : Str("-"), "-");
    }

    // Where a write could land: the working directory, a grant for
    // writes, scratch and temp (hidden roots), but not the session's own
    // directory, a grant for reads, or memory (read-only roots), and
    // holes do not count
    os_mkdirs(os, *a, "/s/scratch");
    os_mkdirs(os, *a, "/s/mem");
    guardadd(os, a, &h, "/s/scratch", ROOT_HIDDEN|ROOT_MISSING);
    guardadd(os, a, &h, "/s/mem", ROOT_HIDDEN|ROOT_MISSING|ROOT_READ);
    struct { Guard *g; Str path, real; b32 want; } writable[] = {
        {&h,  "/w/bin/rg",          "/w/bin/rg",          1},  // cwd
        {&h,  "/g/later/rg",        {},                   1},  // write grant
        {&h,  "/x/extra/rg",        "/x/extra/rg",        0},  // read grant
        {&h,  "/s/sess/rg",         "/s/sess/rg",         0},  // session's
        {&h,  "/s/mem/rg",          "/s/mem/rg",          0},  // memory
        {&h,  "/s/scratch/rg",      {},                   1},  // scratch
        {&h,  "/tmp/rg",            "/private/tmp/rg",    1},  // temp
        {&h,  "/private/tmp/rg",    {},                   1},
        {&h,  "/usr/bin/rg",        "/usr/bin/rg",        0},
        {&h,  "/usr/local/bin/rg",  "/w/rg",              1},  // a link in
        {&dg, "/w/sec/rg",          "/w/sec/rg",          1},  // in a hole
    };
    for (iz i = 0; i < countof(writable); i++) {
        b32 got = guardwritable(writable[i].g, writable[i].path, writable[i].real);
        expect(t, concat(a, "writable ", writable[i].path), istr(a, got),
               istr(a, writable[i].want));
    }

    GuardPath dp = guardpath(os, a, &dg, "/w/sec/s.txt", 1);
    Str why = guardwhy(a, "read", &dp, "/w");
    expect(t, "deny why", istr(a, find(why, "denied in the Permissions pane") >= 0), "1");

    // Devices: what opening a path on a Windows host could reach instead
    // of a file. On POSIX only the stat can tell.
    struct { Str path; b32 win; b32 want; } devices[] = {
        {"C:\\w\\x.c",            1, 0},
        {"C:/w/x.c",              1, 0},
        {"w/x.c",                 1, 0},
        {"C:x.c",                 1, 0},
        {"\\x",                   1, 0},
        {"//srv/share/x",         1, 0},  // a network path, not a device
        {"\\\\?\\C:\\x",          1, 0},
        {"\\\\?\\UNC\\h\\s\\x",   1, 0},
        {"C:/w/console.c",        1, 0},
        {"C:/w/com10",            1, 0},
        {"C:/w/lpt",              1, 0},
        {"C:/w/nul.d/x",          1, 1},
        {"CON",                   1, 1},
        {"con",                   1, 1},
        {"C:/w/Con.txt",          1, 1},
        {"C:/w/aux.tar.gz",       1, 1},
        {"C:/w/NUL ",             1, 1},
        {"C:/w/nul .txt",         1, 1},
        {"C:/w/prn.",             1, 1},
        {"C:/w/COM1",             1, 1},
        {"C:/w/com9.log",         1, 1},
        {"C:/w/LPT1",             1, 1},
        {"C:/w/lpt9",             1, 1},
        {"C:/w/COM\xc2\xb9",      1, 1},
        {"C:/w/conin$",           1, 1},
        {"C:/w/CONOUT$.x",        1, 1},
        {"\\\\.\\pipe\\p",        1, 1},
        {"//./C:/x",              1, 1},
        {"\\\\.\\PhysicalDrive0", 1, 1},
        {"\\\\?\\GLOBALROOT\\Device\\x", 1, 1},
        {"\\\\?\\pipe\\p",        1, 1},
        {"\\??\\C:\\x",           1, 1},
        {"\\\\?\\C:\\w\\con",     1, 1},
        {"\\\\?\\UNC\\h\\s\\x:y", 1, 1},
        {"C:/w/x.c:stream",       1, 1},
        {"C:x.c:stream",          1, 1},
        {"//srv/share/x:y",       1, 1},
        {"w/a:b",                 1, 1},
        {"/w/CON",                0, 0},
        {"/w/x:y",                0, 0},
        {"\\\\.\\pipe\\p",        0, 0},
        {"/dev/tty",              0, 0},
    };
    for (iz i = 0; i < countof(devices); i++) {
        Str got  = devicepath(devices[i].path, devices[i].win) ? Str("device") : Str("file");
        Str want = devices[i].want ? Str("device") : Str("file");
        expect(t, concat(a, devices[i].win ? Str("devicepath win ") : Str("devicepath posix "),
                         devices[i].path), got, want);
    }

    // Network paths: UNC, but for WSL's own, and the device namespace
    // but for a drive
    struct { Str path; b32 win; b32 want; } nets[] = {
        {"\\\\srv\\share\\x",              1, 1},
        {"//srv/share/x",                  1, 1},
        {"/\\srv\\share",                  1, 1},
        {"\\\\srv",                        1, 1},
        {"\\\\",                           1, 1},
        {"\\\\?\\UNC\\srv\\share\\x",      1, 1},
        {"//?/unc/srv/share",              1, 1},
        {"\\\\.\\UNC\\srv\\share",         1, 1},
        {"\\\\wsl.localhost\\Ubuntu\\x",   1, 0},
        {"//WSL.LOCALHOST/Ubuntu/x",       1, 0},
        {"\\\\wsl$\\Ubuntu\\home",         1, 0},
        {"\\\\?\\UNC\\wsl$\\Ubuntu",       1, 0},
        {"\\\\wsl.localhost.evil\\x",      1, 1},
        {"C:\\x",                          1, 0},
        {"\\x",                            1, 0},
        {"x\\\\y",                         1, 0},
        {"\\\\?\\C:\\x",                   1, 0},
        {"\\\\.\\pipe\\p",                 1, 1},  // the device namespace reaches it
        {"\\\\?\\GLOBALROOT\\Device\\Mup\\h\\s", 1, 1},
        {"\\\\.\\Mup\\h\\s\\x",            1, 1},
        {"\\\\.\\\\UNC\\h\\s",             1, 1},
        {"\\??\\UNC\\h\\s",                1, 1},
        {"\\??\\C:\\x",                    1, 0},
        {"\\\\?\\C:",                      1, 0},
        {"\\\\.\\C:\\x",                   1, 0},
        {"\\\\?\\Volume{x}\\a",            1, 1},
        {"//srv/share/x",                  0, 0},
        {"\\\\srv\\share",                 0, 0},
        {"/net/srv/x",                     0, 0},
    };
    for (iz i = 0; i < countof(nets); i++) {
        Str got  = netpath(nets[i].path, nets[i].win) ? Str("net") : Str("local");
        Str want = nets[i].want ? Str("net") : Str("local");
        expect(t, concat(a, nets[i].win ? Str("netpath win ") : Str("netpath posix "),
                         nets[i].path), got, want);
    }

    // The drive a Windows path is on, by its letter alone
    struct { Str path; Str want; } drives[] = {
        {"C:\\x",             "C"},
        {"c:/x",              "C"},
        {"z:",                "Z"},
        {"\\\\?\\d:\\x",      "D"},
        {"//./E:/x",          "E"},
        {"\\??\\F:\\x",       "F"},
        {"C:x",               ""},  // drive-relative: not a root to ask of
        {"\\\\srv\\share\\x", ""},
        {"\\\\?\\UNC\\h\\s",  ""},
        {"\\\\?\\Volume{x}\\", ""},
        {"\\x",               ""},
        {"x\\y",              ""},
        {"1:\\x",             ""},
        {"",                  ""},
    };
    for (iz i = 0; i < countof(drives); i++) {
        u8  d   = windriveof(drives[i].path);
        Str got = d ? Str{&d, 1} : Str{};
        expect(t, concat(a, "windriveof ", drives[i].path), clone(a, got), drives[i].want);
    }

    // What a drive's DOS device target says: network redirectors' far,
    // a subst onto another drive that drive's letter, the rest local
    struct { Str target; Str want; } targets[] = {
        {"\\Device\\HarddiskVolume3",                              "local"},
        {"\\Device\\CdRom0",                                       "local"},
        {"\\Device\\Floppy0",                                      "local"},
        {"\\Device\\Mup\\;LanmanRedirector\\;Z:0000000000012345\\h\\s", "far"},
        {"\\Device\\Mup\\h\\s",                                    "far"},
        {"\\device\\mup\\h",                                       "far"},
        {"\\Device\\Mup",                                          "far"},
        {"\\Device\\Mupx\\h",                                      "local"},
        {"\\Device\\LanmanRedirector\\;Z:0000000000012345\\h\\s",  "far"},
        {"\\Device\\WebDavRedirector\\;Y:0000000000034567\\h\\s",  "far"},
        {"\\Device\\VBoxMiniRdr\\;E:\\vboxsvr\\share",             "far"},
        {"\\Device\\RdpDr\\;:1\\tsclient\\C",                      "far"},
        {"\\Device\\Harddisk;Volume3",                             "local"},
        {"\\??\\C:\\work",                                         "subst C"},
        {"\\??\\d:\\",                                             "subst D"},
        {"\\??\\E:",                                               "subst E"},
        {"\\??\\UNC\\h\\s",                                        "far"},
        {"\\??\\unc\\h\\s",                                        "far"},
        {"\\??\\GLOBALROOT\\Device\\Mup\\h\\s",                    "far"},
        {"\\??\\GLOBALROOT\\Device\\HarddiskVolume2",              "local"},
        {"\\??\\Volume{1234}\\",                                   "local"},
        {"\\??\\C:x",                                              "local"},
        {"",                                                       "local"},
    };
    for (iz i = 0; i < countof(targets); i++) {
        DosDrive d   = dosdrive(targets[i].target);
        Str      got = d.kind==DOSDRIVE_FAR   ? Str("far")
                     : d.kind==DOSDRIVE_LOCAL ? Str("local")
                     : concat(a, "subst ", Str{&d.onto, 1});
        expect(t, concat(a, "dosdrive ", targets[i].target), got, targets[i].want);
    }

    // A path over the network, before the user let anyone go there: looked
    // up for neither a read nor a write, but for a deny
    {
        Arena tmp = *a;
        Os   *os  = newos(&tmp, 1<<18);
        os_mkdirs(os, tmp, "C:/w");
        os_mkdirs(os, tmp, "//h/s/d");
        Guard g = newguard(os, &tmp, "C:/w", "C:/u", {}, {}, 1);
        for (i32 i = 0; i < 4; i++) {
            if (i == 2) {
                guarddeny(os, &tmp, &g, "C:/w/no");
            }
            GuardPath gp = guardpath(os, &tmp, &g, "//h/s/d/f.txt", i&1);
            expect(t, concat(&tmp, "guard far looked up ", istr(&tmp, i)),
                   istr(&tmp, !!gp.real.data), istr(&tmp, i>=2));
        }
    }
}
