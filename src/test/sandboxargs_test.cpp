// `prospero --sandbox`'s command line (sandboxargs.cpp), and the
// loader variables it takes.

static void test_sandboxargs(Test *t)
{
    Arena *a = &t->perm;

    // `prospero --sandbox`: a host shell's command, confined
    {
        Str full[] = {"prospero", "--sandbox", "--guard", "g", "--state", "s", "--",
                      "/bin/bash", "-c", "ls"};
        SandboxArgs r = sandboxargs(a, full, countof(full), 1);
        expect(t, "sandbox args", istr(a, r.ok && r.guard=="g" && r.state=="s" &&
               r.rest==7 && !r.confined && r.statefd<0), "1");
        Str nostate[] = {"prospero", "--sandbox", "--guard", "g", "--", "/bin/sh"};
        r = sandboxargs(a, nostate, countof(nostate), 1);
        expect(t, "sandbox args no state", istr(a, r.ok && !r.state.len && r.rest==5), "1");
        Str conf[] = {"prospero", "--sandbox", "--confined", "--state-fd", "7", "--guard",
                      "g", "--", "/bin/sh", "-c", "x"};
        r = sandboxargs(a, conf, countof(conf), 1);
        expect(t, "sandbox args confined", istr(a, r.ok && r.confined && r.statefd==7 &&
               r.rest==8), "1");
        Str conf2[] = {"prospero", "--sandbox", "--confined", "--guard", "g", "--", "sh"};
        expect(t, "sandbox args confined no fd",
               istr(a, sandboxargs(a, conf2, countof(conf2), 1).ok), "1");

        Str nonet[] = {"prospero", "--sandbox", "--guard", "g", "--network", "none", "--",
                       "sh"};
        r = sandboxargs(a, nonet, countof(nonet), 1);
        expect(t, "sandbox args no network", istr(a, r.ok && r.net==SBNET_NONE && r.rest==7), "1");
        nonet[5] = "full";
        r = sandboxargs(a, nonet, countof(nonet), 1);
        expect(t, "sandbox args network", istr(a, r.ok && r.net==SBNET_FULL), "1");
        nonet[5] = "localhost";
        r = sandboxargs(a, nonet, countof(nonet), 1);
        expect(t, "sandbox args localhost", istr(a, r.ok && r.net==SBNET_LOCALHOST), "1");
        nonet[5] = "lan";  // a later version's: refused, never full
        expect(t, "sandbox args odd network",
               istr(a, sandboxargs(a, nonet, countof(nonet), 1).ok), "0");

        Str noguard[] = {"prospero", "--sandbox", "--", "/bin/sh"};
        r = sandboxargs(a, noguard, countof(noguard), 1);
        expect(t, "sandbox args no guard", r.err, "--guard is required");
        Str noprog[] = {"prospero", "--sandbox", "--guard", "g", "--"};
        r = sandboxargs(a, noprog, countof(noprog), 1);
        expect(t, "sandbox args no program", r.err, "needs -- and a program");
        Str nodash[] = {"prospero", "--sandbox", "--guard", "g", "/bin/sh"};
        expect(t, "sandbox args no --", istr(a, sandboxargs(a, nodash, countof(nodash), 1).ok), "0");
        Str fdalone[] = {"prospero", "--sandbox", "--state-fd", "7", "--guard", "g", "--", "sh"};
        expect(t, "sandbox args state-fd alone",
               istr(a, sandboxargs(a, fdalone, countof(fdalone), 1).ok), "0");
        Str confstate[] = {"prospero", "--sandbox", "--confined", "--state", "s", "--guard",
                           "g", "--", "sh"};
        expect(t, "sandbox args confined state",
               istr(a, sandboxargs(a, confstate, countof(confstate), 1).ok), "0");
        Str nfalone[] = {"prospero", "--sandbox", "--net-fd", "8", "--guard", "g", "--", "sh"};
        expect(t, "sandbox args net-fd alone",
               sandboxargs(a, nfalone, countof(nfalone), 1).err, "--net-fd goes with --confined");
        Str nflow[] = {"prospero", "--sandbox", "--confined", "--net-fd", "2", "--guard",
                       "g", "--", "sh"};
        expect(t, "sandbox args net-fd stdio",
               sandboxargs(a, nflow, countof(nflow), 1).err,
               "--net-fd needs a descriptor past stdio");
        Str nfok[] = {"prospero", "--sandbox", "--confined", "--state-fd", "7", "--net-fd", "8",
                      "--network", "localhost", "--guard", "g", "--", "sh"};
        SandboxArgs nf = sandboxargs(a, nfok, countof(nfok), 1);
        expect(t, "sandbox args net-fd", istr(a, nf.ok && nf.netfd==8 && nf.statefd==7 &&
               nf.net==SBNET_LOCALHOST), "1");
        Str fdlow[] = {"prospero", "--sandbox", "--confined", "--state-fd", "1", "--guard",
                       "g", "--", "sh"};
        expect(t, "sandbox args state-fd stdio",
               istr(a, sandboxargs(a, fdlow, countof(fdlow), 1).ok), "0");
        Str unknown[] = {"prospero", "--sandbox", "--guard", "g", "-c", "--", "sh"};
        expect(t, "sandbox args unknown", istr(a, sandboxargs(a, unknown, countof(unknown), 1).ok),
               "0");
        Str ld[] = {"prospero", "--sandbox", "--guard", "g", "--loader", "LD_PRELOAD=/x.so",
                    "--loader", "DYLD_LIBRARY_PATH=", "--", "sh"};
        r = sandboxargs(a, ld, countof(ld), 1);
        expect(t, "sandbox args loader", istr(a, r.ok && r.loader.len==2 &&
               r.loader[0]=="LD_PRELOAD=/x.so" && r.loader[1]=="DYLD_LIBRARY_PATH=" &&
               r.rest==9), "1");
        Str ldpath[] = {"prospero", "--sandbox", "--guard", "g", "--loader", "PATH=/w", "--",
                        "sh"};
        expect(t, "sandbox args loader only",
               istr(a, sandboxargs(a, ldpath, countof(ldpath), 1).ok), "0");
        Str ldbare[] = {"prospero", "--sandbox", "--guard", "g", "--loader", "LD_PRELOAD", "--",
                        "sh"};
        expect(t, "sandbox args loader needs =",
               istr(a, sandboxargs(a, ldbare, countof(ldbare), 1).ok), "0");
        expect(t, "sandbox loader names", istr(a, sandboxloader("LD_PRELOAD") &&
               sandboxloader("DYLD_LIBRARY_PATH") && sandboxloader("GCONV_PATH") &&
               !sandboxloader("PATH") && !sandboxloader("XLD_X")), "1");
        Str empty[] = {"prospero", "--sandbox", "--guard", "", "--", "sh"};
        expect(t, "sandbox args empty guard",
               istr(a, sandboxargs(a, empty, countof(empty), 1).ok), "0");
    }

    // A record's bash (builtin), which is gone: no terminal runs it
    expect(t, "builtin no terminal",
           istr(a, termshell(a, "builtin", "/opt/prospero", 0).len), "0");

    // Windows: the command after "--", verbatim, as splitcmdline finds
    // the words before it
    {
        Str line = "\"C:\\Program Files\\p.exe\" --sandbox --guard \"C:\\a b\\g\" -- "
                   "C:\\Windows\\system32\\cmd.exe /d /s /c \"echo \"x y\" > z\"";
        Slice<Str> w = splitcmdline(a, clone(a, line));
        SandboxArgs r = sandboxargs(a, w.data, (i32)w.len, 1);
        expect(t, "sandbox args windows", istr(a, r.ok && r.guard=="C:\\a b\\g"), "1");
        expect(t, "sandboxtail", sandboxtail(line, r.rest - 1),
               "C:\\Windows\\system32\\cmd.exe /d /s /c \"echo \"x y\" > z\"");
        Str odd = "p.exe  --sandbox\t--guard \"a\\\"--\" \"--\"  x \"y z\"";
        w = splitcmdline(a, clone(a, odd));
        r = sandboxargs(a, w.data, (i32)w.len, 1);
        expect(t, "sandboxtail quotes", istr(a, r.ok && r.guard=="a\"--"), "1");
        expect(t, "sandboxtail quoted dashes", sandboxtail(odd, r.rest - 1), "x \"y z\"");
        Str inner[] = {"C:/bin/sh.exe", "-c", "echo \"a b\" \\\"c"};
        Str wrap[]  = {"C:/p.exe", "--sandbox", "--guard", "g", "--"};
        Str full    = concat(a, concat(a, quoteargv(a, {wrap, countof(wrap)}), " "),
                             quoteargv(a, {inner, countof(inner)}));
        w = splitcmdline(a, clone(a, full));
        r = sandboxargs(a, w.data, (i32)w.len, 1);
        Slice<Str> back = splitcmdline(a, clone(a, sandboxtail(full, r.rest - 1)));
        expect(t, "sandboxtail round trip", istr(a, r.ok && back.len==3 && back[0]==inner[0] &&
               back[1]==inner[1] && back[2]==inner[2]), "1");
        expect(t, "sandboxtail none", sandboxtail("p.exe --sandbox --", 3), "");
    }
}
