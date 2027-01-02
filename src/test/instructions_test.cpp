// Instruction files: discovery, imports, the cap, and nested loading

static Str instrfiles(Arena *a, Slice<InstrFile> files)
{
    Buf b(a, 256);
    for (iz i = 0; i < files.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, files[i].path);
        if (files[i].importer.data) {
            print(&b, "<");
            print(&b, files[i].importer);
        }
    }
    return finish(&b);
}

static Str strlist(Arena *a, Slice<Str> list)
{
    Buf b(a, 256);
    for (iz i = 0; i < list.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, list[i]);
    }
    return finish(&b);
}

static void test_instructions(Test *t)
{
    Arena *a = &t->perm;

    {
        Slice<Str> imports = instrimports(a,
            "See @a.md, then `@b.md` and @c/d.txt) or foo@bar.com @mention\n"
            "```\n@fenced.md\n```\n"
            "~~~~\n@tilde.md\n```\nstill @in.md\n~~~~\n"
            "(@paren/e.md) @~/home.md @x@y.md ``code @f.md`` @g.md.\n");
        expect(t, "imports", strlist(a, imports), "a.md c/d.txt paren/e.md ~/home.md g.md");
        expect(t, "names", strlist(a, instrnames(a, " AGENTS.md, CLAUDE.md ../x a/b .")),
               "AGENTS.md CLAUDE.md");
    }

    Os *os = newos(a, 1<<20);
    os_mkdirs(os, *a, "/r");
    os_mkdirs(os, *a, "/r/.git");
    os_mkdirs(os, *a, "/r/docs");
    os_mkdirs(os, *a, "/r/sub");
    os_mkdirs(os, *a, "/r/sub/deeper");
    os_mkdirs(os, *a, "/g");
    os_write(os, *a, "/g/AGENTS.md", "global rules @/r/docs/no.md\n");
    os_write(os, *a, "/r/AGENTS.md",
             "root rules @docs/a.md `@docs/no.md` @../out.md @missing.md\n"
             "```\n@docs/fence.md\n```\n");
    os_write(os, *a, "/r/CLAUDE.md", "not loaded\n");
    os_write(os, *a, "/r/docs/a.md", "doc A @b.md @a.md\n");
    os_write(os, *a, "/r/docs/b.md", "doc B\n");
    os_write(os, *a, "/r/docs/no.md", "no\n");
    os_write(os, *a, "/r/docs/fence.md", "fence\n");
    os_write(os, *a, "/out.md", "outside\n");
    os_write(os, *a, "/r/sub/CLAUDE.md", "sub rules\n");
    os_write(os, *a, "/r/sub/deeper/AGENTS.md", "deeper rules\n");
    Slice<Str> names = instrnames(a, "AGENTS.md CLAUDE.md");

    {
        Instructions in = instructions(os, a, "/r/sub", "/g/AGENTS.md", names, "", 0);
        expect(t, "instr files", instrfiles(a, in.files),
               "/g/AGENTS.md /r/docs/no.md</g/AGENTS.md /r/AGENTS.md "
               "/r/docs/a.md</r/AGENTS.md /r/docs/b.md</r/docs/a.md /r/sub/CLAUDE.md");
        expect(t, "instr skipped", strlist(a, in.skipped), "/out.md");
        b32 ok = find(in.text, "global rules")>=0 && find(in.text, "root rules")>=0 &&
                 find(in.text, "doc A")>=0 && find(in.text, "doc B")>=0 &&
                 find(in.text, "sub rules")>=0 && find(in.text, "fence\n")<0 &&
                 find(in.text, "not loaded")<0 && find(in.text, "outside")<0 &&
                 find(in.text, "deeper")<0;
        expect(t, "instr text", istr(a, ok), "1");
        expect(t, "instr heading", istr(a, find(in.text,
               "## /g/AGENTS.md (the user's own instructions)\n\nglobal rules")>=0), "1");
        expect(t, "instr imported heading", istr(a, find(in.text,
               "## /r/docs/b.md (imported by /r/docs/a.md)\n\ndoc B")>=0), "1");

        // Without a repository, only the working directory itself
        Instructions bare = instructions(os, a, "/g", {}, names, "", 0);
        expect(t, "instr no repository", instrfiles(a, bare.files), "/g/AGENTS.md");
        Instructions none = instructions(os, a, "/r/docs", {}, instrnames(a, "README"), "", 0);
        expect(t, "instr none", istr(a, none.files.len + none.text.len), "0");
    }

    {
        Slice<Str> loaded = {};
        loaded = push(a, loaded, Str("/r/AGENTS.md"));
        loaded = push(a, loaded, Str("/r/sub/CLAUDE.md"));
        Instructions n = instrnested(os, a, "/r", "/r/sub/deeper/x.c", names, loaded, "", 0);
        expect(t, "nested", instrfiles(a, n.files), "/r/sub/deeper/AGENTS.md");
        expect(t, "nested text", istr(a, find(n.text, "deeper rules")>=0), "1");
        n = instrnested(os, a, "/r", "/r/docs/a.md", names, loaded, "", 0);
        expect(t, "nested none", istr(a, n.files.len), "0");

        // A file the agent saw whole loads, but its text is left out,
        // not its imports' (issue 119)
        n = instrnested(os, a, "/r", "/r/sub/deeper/AGENTS.md", names, loaded, "", 0, 1);
        expect(t, "nested seen", instrfiles(a, n.files), "/r/sub/deeper/AGENTS.md");
        expect(t, "nested seen text", istr(a, n.text.len), "0");
        n = instrnested(os, a, "/r", "/r/sub/deeper/AGENTS.md", names, loaded, "", 0);
        expect(t, "nested unseen text", istr(a, find(n.text, "deeper rules")>=0), "1");
        os_mkdirs(os, *a, "/r/sub/deeper/more");
        os_write(os, *a, "/r/sub/deeper/more/AGENTS.md", "more rules @m.md\n");
        os_write(os, *a, "/r/sub/deeper/more/m.md", "imported rules\n");
        n = instrnested(os, a, "/r", "/r/sub/deeper/more/AGENTS.md", names, loaded, "", 0, 1);
        expect(t, "nested seen files", instrfiles(a, n.files),
               "/r/sub/deeper/AGENTS.md /r/sub/deeper/more/AGENTS.md "
               "/r/sub/deeper/more/m.md</r/sub/deeper/more/AGENTS.md");
        expect(t, "nested seen others",
               istr(a, (find(n.text, "deeper rules")>=0) + 2*(find(n.text, "imported rules")>=0) +
                       4*(find(n.text, "more rules")>=0)),
               "3");
        n = instrnested(os, a, "/r/sub", "/r/x.c", names, loaded, "", 0);
        expect(t, "nested outside", istr(a, n.files.len), "0");

        // Not from another session's worktree, but in its own
        os_mkdirs(os, *a, "/r/.prospero");
        os_mkdirs(os, *a, "/r/.prospero/worktrees");
        os_mkdirs(os, *a, "/r/.prospero/worktrees/x");
        os_write(os, *a, "/r/.prospero/worktrees/x/AGENTS.md", "tree rules\n");
        os_write(os, *a, "/r/.prospero/worktrees/x/.git", "gitdir: /r/.git/worktrees/x\n");
        n = instrnested(os, a, "/r", "/r/.prospero/worktrees/x/sub/f.c", names, loaded, "", 0);
        expect(t, "nested not in a worktree", istr(a, n.files.len), "0");
        os_mkdirs(os, *a, "/r/.prospero/worktrees/x/sub");
        os_write(os, *a, "/r/.prospero/worktrees/x/sub/AGENTS.md", "sub tree rules\n");
        n = instrnested(os, a, "/r/.prospero/worktrees/x", "/r/.prospero/worktrees/x/sub/f.c",
                        names, {}, "", 0);
        expect(t, "nested in its own worktree", instrfiles(a, n.files),
               "/r/.prospero/worktrees/x/sub/AGENTS.md");
    }

    // Nothing from the state directory, in a project that holds it or by
    // the user's own file: imported, or by a link. But a session whose
    // folder is in it has its own, as has a user who keeps theirs there
    {
        Str dirs[] = {"/h", "/h/.git", "/h/st", "/h/st/auth", "/h/sub", "/h/cfg", "/h/lnk",
                      "/st", "/st/work", "/st/work/sub"};
        for (iz i = 0; i < countof(dirs); i++) {
            os_mkdirs(os, *a, dirs[i]);
        }
        os_write(os, *a, "/h/st/auth/key", "secret\n");
        os_write(os, *a, "/h/ok.md", "fine\n");
        os_write(os, *a, "/h/AGENTS.md", "home @st/auth/key @ok.md @byname.md\n");
        os_write(os, *a, "/h/cfg/AGENTS.md", "mine @../st/auth/key @../ok.md\n");
        os_write(os, *a, "/st/k.md", "secret\n");
        os_write(os, *a, "/st/AGENTS.md", "own @k.md\n");
        os_write(os, *a, "/st/work/AGENTS.md", "work @../k.md\n");
        os_write(os, *a, "/st/work/sub/AGENTS.md", "work sub\n");
        Str links[] = {"/h/byname.md", "/h/sub/AGENTS.md", "/h/lnk/AGENTS.md"};
        for (iz i = 0; i < countof(links); i++) {
            os_write(os, *a, links[i], "secret\n");  // the fake's stat follows none
            vlink(os, links[i], "/h/st/auth/key");
        }
        Instructions in = instructions(os, a, "/h/sub", "/h/cfg/AGENTS.md", names, "", 0, "/h/st");
        expect(t, "instr state files", instrfiles(a, in.files),
               "/h/cfg/AGENTS.md /h/ok.md</h/cfg/AGENTS.md /h/AGENTS.md");
        expect(t, "instr state skipped", strlist(a, in.skipped),
               "/h/st/auth/key /h/st/auth/key /h/byname.md /h/sub/AGENTS.md");
        expect(t, "instr state text", istr(a, find(in.text, "secret")), "-1");
        in = instructions(os, a, "/h/sub", {}, names, "", 0);
        expect(t, "instr no state", istr(a, find(in.text, "secret")>0), "1");
        in = instructions(os, a, "/st/work", {}, names, "", 0, "/st");
        expect(t, "instr in the state", concat(a, concat(a, instrfiles(a, in.files), "|"),
               strlist(a, in.skipped)), "/st/work/AGENTS.md|/st/k.md");
        in = instructions(os, a, "/g/none", "/st/AGENTS.md", names, "", 0, "/st");
        expect(t, "instr user's in the state", instrfiles(a, in.files),
               "/st/AGENTS.md /st/k.md</st/AGENTS.md");
        in = instructions(os, a, "/g/none", "/h/lnk/AGENTS.md", names, "", 0, "/h/st");
        expect(t, "instr user's by a link", istr(a, in.files.len + in.text.len), "0");
        Instructions n = instrnested(os, a, "/h", "/h/sub/x.c", names, {}, "", 0, 0, "/h/st");
        expect(t, "nested state", concat(a, istr(a, n.files.len), strlist(a, n.skipped)),
               "0/h/sub/AGENTS.md");
        n = instrnested(os, a, "/st/work", "/st/work/sub/x.c", names, {}, "", 0, 0, "/st");
        expect(t, "nested in the state", instrfiles(a, n.files), "/st/work/sub/AGENTS.md");
    }

    // A session's own folder is its root, though the state directory is in
    // a repository, and its file loads later too, once (issue 179)
    {
        Str dirs[] = {"/d", "/d/.git", "/d/st", "/d/st/work", "/d/st/work/sub"};
        for (iz i = 0; i < countof(dirs); i++) {
            os_mkdirs(os, *a, dirs[i]);
        }
        Str cwd = "/d/st/work";
        os_write(os, *a, "/d/AGENTS.md", "home rules\n");
        os_write(os, *a, "/d/st/key", "secret\n");
        Instructions in = instructions(os, a, cwd, {}, names, "", 0, "/d/st", 1);
        expect(t, "lone empty", instrfiles(a, in.files), "");
        Instructions n = instrnested(os, a, cwd, "/d/st/work/.", names, {}, "", 0, 0, "/d/st", 1);
        expect(t, "lone none yet", instrfiles(a, n.files), "");

        os_write(os, *a, "/d/st/work/CLAUDE.md", "own rules @../key\n");
        os_write(os, *a, "/d/st/work/sub/AGENTS.md", "sub rules\n");
        in = instructions(os, a, cwd, {}, names, "", 0, "/d/st", 1);
        expect(t, "lone start", concat(a, concat(a, instrfiles(a, in.files), "|"),
               strlist(a, in.skipped)), "/d/st/work/CLAUDE.md|/d/st/key");
        n = instrnested(os, a, cwd, "/d/st/work/.", names, {}, "", 0, 0, "/d/st", 1);
        expect(t, "lone late", instrfiles(a, n.files), "/d/st/work/CLAUDE.md");
        n = instrnested(os, a, cwd, "/d/st/work/CLAUDE.md", names, {}, "", 0, 1, "/d/st", 1);
        expect(t, "lone seen", concat(a, instrfiles(a, n.files), n.text), "/d/st/work/CLAUDE.md");
        n = instrnested(os, a, cwd, "/d/st/work/sub/x.c", names, {}, "", 0, 0, "/d/st", 1);
        expect(t, "lone both", instrfiles(a, n.files),
               "/d/st/work/CLAUDE.md /d/st/work/sub/AGENTS.md");

        // Another name's beside the one loaded doesn't count, unless that is gone
        Slice<Str> loaded = {};
        loaded = push(a, loaded, Str("/d/st/work/CLAUDE.md"));
        os_write(os, *a, "/d/st/work/AGENTS.md", "more rules\n");
        n = instrnested(os, a, cwd, "/d/st/work/.", names, loaded, "", 0, 0, "/d/st", 1);
        expect(t, "lone once", instrfiles(a, n.files), "");
        os_remove(os, *a, "/d/st/work/CLAUDE.md");
        n = instrnested(os, a, cwd, "/d/st/work/.", names, loaded, "", 0, 0, "/d/st", 1);
        expect(t, "lone after one gone", instrfiles(a, n.files), "/d/st/work/AGENTS.md");
    }

    // Five hops of imports at most
    {
        os_mkdirs(os, *a, "/c");
        os_mkdirs(os, *a, "/c/.git");
        for (i32 i = 0; i < 8; i++) {
            Buf p(a, 32), d(a, 32);
            print(&p, "/c/");
            print(&p, (i64)i);
            print(&p, ".md");
            print(&d, "file ");
            print(&d, (i64)i);
            print(&d, " @");
            print(&d, (i64)(i+1));
            print(&d, ".md\n");
            os_write(os, *a, finish(&p), finish(&d));
        }
        os_write(os, *a, "/c/AGENTS.md", "@0.md\n");
        Instructions in = instructions(os, a, "/c", {}, names, "", 0);
        expect(t, "hops", istr(a, in.files.len), "6");
    }

    // The cap, cut at a line
    {
        os_mkdirs(os, *a, "/big");
        Buf b(a, 80<<10);
        for (i32 i = 0; i < 2000; i++) {
            print(&b, "a line of instructions that goes on for a while\n");
        }
        os_write(os, *a, "/big/AGENTS.md", finish(&b));
        Instructions in = instructions(os, a, "/big", {}, names, "", 0);
        expect(t, "cap", istr(a, in.cut && in.text.len<INSTR_MAX+200 &&
               endswith(in.text, " more bytes were not loaded.]")), "1");
    }
}
