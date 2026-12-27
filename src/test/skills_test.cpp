// Skills: the frontmatter parser, discovery and precedence, and the
// prompt that invokes one

static Str skillnames(Arena *a, Slice<Skill> list)
{
    Buf b(a, 256);
    for (iz i = 0; i < list.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, list[i].name);
        if (list[i].hidden) {
            putbyte(&b, '*');
        }
    }
    return finish(&b);
}

static void test_skills(Test *t)
{
    Arena *a = &t->perm;

    // Frontmatter
    {
        SkillMeta m = skillparse(a,
            "---\r\nname: pdf-tools\r\ndescription: Fill PDF forms # a comment\r\n"
            "license: MIT\r\n---\r\n# PDF\r\nBody.\r\n");
        expect(t, "crlf", concat(a, concat(a, m.name, "|"), m.desc), "pdf-tools|Fill PDF forms");
        expect(t, "crlf body", m.body, "# PDF\r\nBody.\r\n");
        expect(t, "crlf ok", istr(a, !m.err.data), "1");

        m = skillparse(a, "\xef\xbb\xbf---\ndescription: \"Say \\\"hi\\\" # not a comment\"\n"
                          "disable-model-invocation: true\n---\nx\n");
        expect(t, "double quoted", m.desc, "Say \"hi\" # not a comment");
        expect(t, "hidden", istr(a, m.hidden), "1");
        expect(t, "no name", istr(a, !m.name.data), "1");

        m = skillparse(a, "---\nname: 'it''s'\n---\n");
        expect(t, "single quoted, bad name", istr(a, !!m.err.data), "1");

        m = skillparse(a, "---\ndescription: >-\n  Folded over\n  two lines.\n\n"
                          "  Second.\nallowed-tools:\n- Read\n- Grep\nmetadata:\n"
                          "  version: 1\nname: fold\n---\n");
        expect(t, "folded", m.desc, "Folded over two lines.\nSecond.");
        expect(t, "folded name", m.name, "fold");
        expect(t, "folded ok", istr(a, !m.err.data), "1");

        m = skillparse(a, "---\ndescription: |\n  line one\n  line two\n---\n");
        expect(t, "literal", trim(m.desc), "line one\nline two");

        m = skillparse(a, "---\ndescription: plain that\n  goes on\n---\n");
        expect(t, "plain continued", m.desc, "plain that goes on");

        m = skillparse(a, "# Just markdown\n\nNo frontmatter.\n");
        expect(t, "no frontmatter", concat(a, istr(a, !m.err.data && !m.desc.data), m.body),
               "1# Just markdown\n\nNo frontmatter.\n");

        static Str const bad[] = {
            "---\nname: x\n",                   // never closed
            "---\nname x\n---\n",               // no colon
            "---\n  indented: x\n---\n",        // belongs to no key
            "---\ndescription: \"open\n---\n",  // a quote that does not close
            "---\nname: has space\n---\n",      // not a name
            "---\nname:x\n---\n",               // no space after the colon
        };
        for (iz i = 0; i < countof(bad); i++) {
            m = skillparse(a, bad[i]);
            expect(t, concat(a, "malformed ", istr(a, i)), istr(a, !!m.err.data), "1");
        }
        expect(t, "para", skillpara(a, "\n\n## Title\nmore\n\nlater"), "Title more");
    }

    // Discovery: precedence, hidden, malformed, and the caps
    Os *os = newos(a, 4<<20);
    static Str const made[] = {  // the test platform makes no parents
        "/r", "/r/.git", "/r/sub", "/r/sub/.claude", "/r/sub/.claude/skills",
        "/r/.claude", "/r/.claude/skills", "/r/.agents", "/r/.agents/skills",
        "/u", "/u/skills",
    };
    for (iz i = 0; i < countof(made); i++) {
        os_mkdirs(os, *a, made[i]);
    }
    os_mkdirs(os, *a, "/r/sub/.claude/skills/near");
    os_mkdirs(os, *a, "/r/.claude/skills/near");
    os_mkdirs(os, *a, "/r/.claude/skills/far");
    os_mkdirs(os, *a, "/r/.agents/skills/bad");
    os_mkdirs(os, *a, "/r/.agents/skills/notaskill");
    os_mkdirs(os, *a, "/u/skills/far");
    os_mkdirs(os, *a, "/u/skills/mine");
    os_mkdirs(os, *a, "/u/skills/big");
    os_write(os, *a, "/r/sub/.claude/skills/near/SKILL.md",
             "---\ndescription: the nearer one\n---\nNear body.\n");
    os_write(os, *a, "/r/.claude/skills/near/SKILL.md",
             "---\ndescription: the root's\n---\n");
    os_write(os, *a, "/r/.claude/skills/far/SKILL.md",
             "---\nname: far\ndescription: project far\n---\n");
    os_write(os, *a, "/r/.agents/skills/bad/SKILL.md", "---\nname: x\n");
    os_write(os, *a, "/r/.agents/skills/notaskill/README.md", "nothing\n");
    os_write(os, *a, "/u/skills/far/SKILL.md", "---\ndescription: user far\n---\n");
    os_write(os, *a, "/u/skills/mine/SKILL.md",
             "---\ndisable-model-invocation: yes\n---\nFirst paragraph\nof mine.\n\nMore.\n");
    {
        Buf big(a, SKILL_BYTES+64);
        print(&big, "---\ndescription: big\n---\n");
        for (; big.len <= SKILL_BYTES; putbyte(&big, 'x')) {}
        os_write(os, *a, "/u/skills/big/SKILL.md", finish(&big));
    }

    Slice<SkillDir> dirs = {};
    static Str const paths[] = {
        "/r/sub/.claude/skills", "/r/sub/.agents/skills",
        "/r/.claude/skills", "/r/.agents/skills",
    };
    for (iz i = 0; i < countof(paths); i++) {
        dirs = push(a, dirs, SkillDir{paths[i], "/r"});
    }
    dirs = push(a, dirs, SkillDir{"/u/skills", {}});
    Skills sk = skillfind(os, a, dirs, 0);
    expect(t, "found", skillnames(a, sk.list), "far mine* near");
    Skill *near = skillbyname(sk.list, "near");
    Skill *far  = skillbyname(sk.list, "far");
    Skill *mine = skillbyname(sk.list, "mine");
    expect(t, "nearer wins", near->desc, "the nearer one");
    expect(t, "nearer dir", near->dir, "/r/sub/.claude/skills/near");
    expect(t, "project over user", far->desc, "project far");
    expect(t, "first paragraph", mine->desc, "First paragraph of mine.");
    expect(t, "skipped", concat(a, istr(a, sk.skipped.len), concat(a, " ",
           concat(a, sk.skipped[0], concat(a, " ", sk.skipped[1])))),
           "2 /r/.agents/skills/bad/SKILL.md: its frontmatter has no closing --- "
           "/u/skills/big/SKILL.md: it is larger than 256 KiB");

    // One a plugin offers: the user's own takes its place, not a project's
    {
        Skill offered[2] = {};
        offered[0].name   = "far";
        offered[0].plugin = "plug";
        offered[1].name   = "else";
        offered[1].plugin = "plug";
        Skills ps  = skillfind(os, a, dirs, 0, {offered, 2, 2});
        Skill *own = skillbyname(ps.list, "far");
        expect(t, "plugin found", skillnames(a, ps.list), "far mine* near");
        expect(t, "plugin over project", own ? own->desc : Str("(none)"), "user far");
        Str why = "/r/.claude/skills/far/SKILL.md: far is a skill of your plugin plug, which "
                  "only your own skills may replace, not a project's";
        b32 told = 0;
        for (iz i = 0; i < ps.skipped.len; i++) {
            told |= ps.skipped[i] == why;
        }
        expect(t, "plugin skipped", concat(a, istr(a, ps.skipped.len), istr(a, told)), "31");
    }

    // One that is a link into the state directory is none, in a project
    // that holds that directory or in the user's own folder
    {
        os_mkdirs(os, *a, "/r/st");
        os_write(os, *a, "/r/st/key", "secret\n");
        vlink(os, "/r/.claude/skills/far/SKILL.md", "/r/st/key");
        vlink(os, "/u/skills/mine/SKILL.md", "/r/st/key");
        Skills ls = skillfind(os, a, dirs, 0, {}, "/r/st");
        expect(t, "state found", skillnames(a, ls.list), "far near");
        b32 told = 0;
        for (iz i = 0; i < ls.skipped.len; i++) {
            told |= ls.skipped[i] == "/r/.claude/skills/far/SKILL.md: it leads into Prospero's "
                                     "state directory";
        }
        expect(t, "state skipped", concat(a, istr(a, ls.skipped.len), istr(a, told)), "41");
        os->links = os->links->next->next;
    }

    // A text a plugin gives: its frontmatter left out, if it has any
    {
        static struct { Str text; Str want; } bodies[] = {
            {"---\nname: x\ndescription: y\n---\n\n# X\nBody.\n", "# X\nBody."},
            {"---\nname: two words\n---\nBody.\n", "Body."},
            {"---\nname: x\nBody.\n", "---\nname: x\nBody."},
            {"\n# X\n\n---\nBody.\n", "# X\n\n---\nBody."},
            {"---\nname: x\n---\n", ""},
            {"", ""},
        };
        for (iz i = 0; i < countof(bodies); i++) {
            expect(t, concat(a, "plugin body ", istr(a, i)), skillbody(a, bodies[i].text),
                   bodies[i].want);
        }
    }

    SkillMeta m = skillload(os, a, near);
    Str text = skilltext(a, near, m.body, " now ");
    expect(t, "tool text", text, "Base directory for this skill: "
           "/r/sub/.claude/skills/near\n\nNear body.\n\nARGUMENTS: now");

    // Below folders that group skills, as Cursor allows: a skill's own
    // directory is not searched further, nor past SKILL_DEPTH levels, and
    // the first by path wins
    {
        static Str const nest[] = {
            "/n", "/n/a", "/n/a/lint", "/n/a/lint/inner", "/n/b", "/n/b/lint",
            "/n/top", "/n/d1", "/n/d1/d2", "/n/d1/d2/d3", "/n/d1/d2/d3/ok",
            "/n/d1/d2/d3/d4", "/n/d1/d2/d3/d4/deep",
        };
        for (iz i = 0; i < countof(nest); i++) {
            os_mkdirs(os, *a, nest[i]);
        }
        os_write(os, *a, "/n/a/lint/SKILL.md", "---\ndescription: a's\n---\n");
        os_write(os, *a, "/n/a/lint/inner/SKILL.md", "x\n");
        os_write(os, *a, "/n/b/lint/SKILL.md", "---\ndescription: b's\n---\n");
        os_write(os, *a, "/n/top/SKILL.md", "x\n");
        os_write(os, *a, "/n/d1/d2/d3/ok/SKILL.md", "x\n");
        os_write(os, *a, "/n/d1/d2/d3/d4/deep/SKILL.md", "x\n");
        Slice<SkillDir> nd = {};
        nd = push(a, nd, SkillDir{"/n", {}});
        Skills ns = skillfind(os, a, nd, 0);
        expect(t, "nested", skillnames(a, ns.list), "lint ok top");
        expect(t, "nested first", skillbyname(ns.list, "lint")->dir, "/n/a/lint");
        expect(t, "nested skipped", istr(a, ns.skipped.len), "0");
    }

    // A long description is cut, and too many skills are left out
    {
        os_mkdirs(os, *a, "/many");
        for (i32 i = 0; i < SKILL_MAX+3; i++) {
            Buf n(a, 64);
            print(&n, "/many/s");
            print(&n, (i64)(1000+i));
            os_mkdirs(os, *a, finish(&n));
            print(&n, "/SKILL.md");
            Buf d(a, 2*SKILL_DESC);
            print(&d, "---\ndescription: ");
            for (i32 k = 0; k < SKILL_DESC+50; k++) {
                print(&d, "a");
            }
            print(&d, "\n---\n");
            os_write(os, *a, finish(&n), i ? Str("x\n") : finish(&d));
        }
        Slice<SkillDir> md = {};
        md = push(a, md, SkillDir{"/many", {}});
        Skills many = skillfind(os, a, md, 0);
        expect(t, "capped", istr(a, many.list.len), istr(a, SKILL_MAX));
        expect(t, "capped note", istr(a, many.skipped.len), "1");
        Str cut = many.list[0].desc;
        expect(t, "description cut", istr(a, cut.len), istr(a, SKILL_DESC));
        expect(t, "description ellipsis", istr(a, endswith(cut, "\xe2\x80\xa6")), "1");
    }

    // The prompt's list cuts descriptions evenly past its budget, the
    // longest first, but not below SKILL_DESCMIN
    {
        Buf l(a, SKILL_DESC);
        for (i32 k = 0; k < SKILL_DESC; k++) {
            print(&l, "b");
        }
        Str          full  = finish(&l);
        Slice<Skill> list  = {};
        Skill        k     = {};
        k.desc = takehead(full, 100);
        list = push(a, list, k);
        k.desc = full;
        list = push(a, list, k);
        expect(t, "cap fits", istr(a, skilldesccap(list)), istr(a, SKILL_DESC));
        for (i32 i = 0; i < 20; i++) {
            list = push(a, list, k);
        }
        // 100 + 21*cap <= SKILL_LISTDESC
        iz want = (SKILL_LISTDESC - 100)/21;
        expect(t, "cap even", istr(a, skilldesccap(list)), istr(a, want));
        expect(t, "cap total", istr(a, skilldesctotal(list, want) <= SKILL_LISTDESC), "1");
        expect(t, "cap tight", istr(a, skilldesctotal(list, want+1) > SKILL_LISTDESC), "1");
        Str c = skillcut(a, full, want);
        expect(t, "cut len", istr(a, c.len <= want), "1");
        expect(t, "cut mark", istr(a, endswith(c, "\xe2\x80\xa6")), "1");
        expect(t, "cut short", skillcut(a, "short", want), "short");
        for (i32 i = 0; i < 200; i++) {
            list = push(a, list, k);
        }
        expect(t, "cap floor", istr(a, skilldesccap(list)), istr(a, SKILL_DESCMIN));
    }

    // A prompt invoking a skill, and back
    {
        Skill k = {};
        k.name = "pdf";
        k.dir  = "/s/\"q\"/pdf";
        Str p = skillprompt(a, &k, "\nDo it.\n", "  file.pdf ");
        expect(t, "prompt", p, "<skill name=\"pdf\" dir=\"/s/&quot;q&quot;/pdf\">\n"
               "Do it.\n</skill>\n\nfile.pdf");
        SkillCall c = skillcalled(p);
        expect(t, "called", concat(a, concat(a, istr(a, c.ok), c.name), c.args), "1pdffile.pdf");
        c = skillcalled(skillprompt(a, &k, "", ""));
        expect(t, "called bare", concat(a, istr(a, c.ok), c.name), "1pdf");
        expect(t, "not called", istr(a, skillcalled("<skill name=\"x\">no end").ok), "0");
        expect(t, "typed", skilltyped(a, p), "/pdf file.pdf");
        expect(t, "typed bare", skilltyped(a, skillprompt(a, &k, "Do it.", "")), "/pdf");
        expect(t, "typed plain", skilltyped(a, "just a prompt"), "just a prompt");

        Skill b = helpskill(a);
        p = skillprompt(a, &b, "Body.", "how?");
        expect(t, "prompt builtin", p, "<skill name=\"prospero\">\nBody.\n</skill>\n\nhow?");
        c = skillcalled(p);
        expect(t, "called builtin", concat(a, concat(a, istr(a, c.ok), c.name), c.args), "1prosperohow?");
    }

    // A project's skill may not take the built-in one's name, by its
    // directory or its frontmatter, but the user's may
    {
        static Str const own[] = {
            "/o", "/o/.git", "/o/.claude", "/o/.claude/skills",
            "/o/.claude/skills/prospero", "/o/.claude/skills/other",
            "/ou", "/ou/prospero",
        };
        for (iz i = 0; i < countof(own); i++) {
            os_mkdirs(os, *a, own[i]);
        }
        os_write(os, *a, "/o/.claude/skills/prospero/SKILL.md", "x\n");
        os_write(os, *a, "/o/.claude/skills/other/SKILL.md", "---\nname: prospero\n---\n");
        os_write(os, *a, "/ou/prospero/SKILL.md", "---\ndescription: mine\n---\n");
        Slice<SkillDir> od = {};
        od = push(a, od, SkillDir{"/o/.claude/skills", "/o"});
        Skills os1 = skillfind(os, a, od, 0);
        expect(t, "project builtin", skillnames(a, os1.list), "");
        expect(t, "project builtin skipped", istr(a, os1.skipped.len), "2");
        od = push(a, od, SkillDir{"/ou", {}});
        Skills os2 = skillfind(os, a, od, 0);
        expect(t, "user builtin", skillbyname(os2.list, "prospero")->desc, "mine");
    }
}

// The built-in skill: its description, its body filled, and the topics
// its tool's args name
static void test_helpskill(Test *t)
{
    Arena *a = &t->perm;

    Skill k = helpskill(a);
    expect(t, "name", k.name, skillbuiltin);
    expect(t, "builtin", istr(a, k.builtin), "1");
    expect(t, "desc", k.desc, "Prospero, the coding harness this session runs "
           "in: its help pages, every setting in prospero.ini, its panes and "
           "keys, and how to change them. Use when the user asks about "
           "Prospero, how to do something in it, or to change its settings.");

    HelpSelf self = {"9.9", "/c/prospero.ini", "/s", "/c/AGENTS.md", "/c/skills"};
    Str body = helpskillbody(a, &self);
    expect(t, "filled", istr(a, find(body, "{{") < 0 && find(body, "(unknown)") < 0), "1");
    expect(t, "no end tag", istr(a, find(body, "\n</skill>")), "-1");
    expect(t, "version", istr(a, find(body, "Prospero 9.9,") > 0), "1");
    expect(t, "topics", istr(a, find(body, "`config`") > 0), "1");
    HelpSelf none = {};
    expect(t, "unknown", istr(a, find(helpskillbody(a, &none), "from (unknown)") > 0), "1");

    HelpPick p = helpargs(a, 0, "config");
    expect(t, "page", istr(a, startswith(p.text, "Help topic `config` (help:config):\n\n# ")), "1");
    expect(t, "page missed", p.missed, "");
    p = helpargs(a, 0, "\"Configuration\", help:config#includes");
    expect(t, "page once", istr(a, find(p.text, "---")), "-1");
    p = helpargs(a, 0, "settings ui");
    expect(t, "kind", istr(a, find(p.text, "(settings:ui#editor)") > 0), "1");
    expect(t, "kind only", istr(a, find(p.text, "settings:model")), "-1");
    p = helpargs(a, 0, "settings Interface");
    expect(t, "kind label", istr(a, find(p.text, "(settings:ui#editor)") > 0), "1");
    p = helpargs(a, 0, "settings");
    expect(t, "index", istr(a, find(p.text, "settings:diagnostics") > 0), "1");
    p = helpargs(a, 0, "settings config");
    expect(t, "index, page", istr(a, find(p.text, "help:config") > 0 &&
                                     find(p.text, "settings:diagnostics") > 0), "1");
    p = helpargs(a, 0, "nope, config");
    expect(t, "missed", p.missed, "nope");
    p = helpargs(a, 0, "nope");
    expect(t, "none", istr(a, !p.text.data), "1");

    // Where links go
    Dest d = helpdest(a, "help:config#Settings-worth-knowing");
    expect(t, "help", istr(a, d.kind==DEST_HELP && d.page==helpnamed("config")), "1");
    expect(t, "help section", d.section, "Settings-worth-knowing");
    expect(t, "help none", istr(a, helpdest(a, "help:nope").page), "-1");
    d = helpdest(a, "settings:ui#editor");
    expect(t, "settings", concat(a, concat(a, d.cfgkind, "|"), d.cfgkey), "ui|editor");
    expect(t, "settings known", istr(a, d.known && !d.cfgname.data), "1");
    d = helpdest(a, "settings:model/a%2Fb.c#effort");
    expect(t, "settings named", concat(a, concat(a, d.cfgkind, "|"), d.cfgname), "model|a/b.c");
    d = helpdest(a, "settings:Interface");
    expect(t, "settings label", d.cfgkind, "ui");
    d = helpdest(a, "settings:defaults#theme");
    expect(t, "settings top", istr(a, d.known && !d.cfgkind.len), "1");
    expect(t, "settings diag", istr(a, helpdest(a, "settings:diagnostics").diag), "1");
    expect(t, "settings whole", istr(a, helpdest(a, "settings:").whole), "1");
    d = helpdest(a, "settings:nope/x#y");
    expect(t, "settings unknown", concat(a, istr(a, d.known), d.find), "0y");
    d = helpdest(a, "view:Hosts");
    expect(t, "view", istr(a, d.kind==DEST_VIEW && d.pane==10), "1");  // PANE_HOSTS
    d = helpdest(a, "view:files");
    expect(t, "view files", istr(a, d.kind==DEST_VIEW && d.pane==9), "1");  // PANE_FILES
    expect(t, "view none", istr(a, helpdest(a, "view:nope").pane), "-1");
    expect(t, "web", istr(a, helpdest(a, "HTTPS://example.com/").kind), istr(a, DEST_WEB));
    // A file: URL is a file's link, as Claude Desktop takes them (C5);
    // another scheme is still nothing Prospero opens
    d = helpdest(a, "file:///etc/passwd");
    expect(t, "file url", concat(a, istr(a, d.kind==DEST_FILE), d.file.path), "1/etc/passwd");
    expect(t, "other", istr(a, helpdest(a, "mailto:x@example.com").kind), istr(a, DEST_NONE));
}

static Str packpaths(Arena *a, Json *pkg)
{
    Buf b(a, 256);
    for (Json *x = jsonget(pkg, "files")->child; x; x = x->next) {
        print(&b, x==jsonget(pkg, "files")->child ? Str("") : Str(" "));
        print(&b, jsonstr(jsonget(x, "path")));
        if (jsonget(x, "data")->type == JSON_STRING) {
            putbyte(&b, '*');
        }
    }
    return finish(&b);
}

// Packages: what a computer sends of a skill, and what a thin engine
// takes of one to copy
static void test_skillpack(Test *t)
{
    Arena  perm = t->perm;  // packages carve megabytes: all given back after
    Arena *a    = &perm;

    // The path rule
    {
        static Str const good[] = {
            "SKILL.md", "bin/run.sh", "a/b/c/d/e/f/g/h", "caf\xc3\xa9.txt", "a b", "x.y",
        };
        for (iz i = 0; i < countof(good); i++) {
            expect(t, concat(a, "good path ", good[i]), istr(a, skillpackpath(good[i], 1)), "1");
        }
        static Str const bad[] = {
            "", "/abs", "a//b", "a/", "../x", "a/../b", "./x", ".hidden", "a/.git/x",
            "a\\b", "c:x", "a/b\x01", "a/b/c/d/e/f/g/h/i", "a\x7f", "a\xff", "a\xed\xa0\x80",
        };
        for (iz i = 0; i < countof(bad); i++) {
            expect(t, concat(a, "bad path ", istr(a, i)), istr(a, skillpackpath(bad[i], 0)), "0");
        }
        Buf  b(a, 256);
        for (i32 i = 0; i < 201; i++) putbyte(&b, 'x');
        Str  longp = finish(&b);
        expect(t, "path 200", istr(a, skillpackpath(takehead(longp, 200), 0)), "1");
        expect(t, "path 201", istr(a, skillpackpath(longp, 0)), "0");
        expect(t, "win dot",    istr(a, skillpackpath("a./b", 1)*2 + skillpackpath("a./b", 0)), "1");
        expect(t, "win space",  istr(a, skillpackpath("a /b", 1)*2 + skillpackpath("a /b", 0)), "1");
        expect(t, "win device", istr(a, skillpackpath("x/con.txt", 1)*2 + skillpackpath("x/con.txt", 0)), "1");
    }

    // Packing: SKILL.md first, sorted, dot-names and paths a copy may not
    // have left out, binary files as base64
    Os *os = newos(a, 8<<20);
    static Str const dirs[] = {
        "/s", "/s/notes", "/s/notes/bin", "/s/notes/.git", "/s/notes/deep",
        "/s/notes/deep/1", "/s/notes/deep/1/2", "/s/notes/deep/1/2/3", "/s/notes/deep/1/2/3/4",
        "/s/notes/deep/1/2/3/4/5", "/s/notes/deep/1/2/3/4/5/6", "/s/notes/deep/1/2/3/4/5/6/7",
    };
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, *a, dirs[i]);
    }
    os_write(os, *a, "/s/notes/SKILL.md", "---\nname: notes\ndescription: Take notes\n---\nUse ref.txt.\n");
    os_write(os, *a, "/s/notes/ref.txt", "reference\n");
    os_write(os, *a, "/s/notes/bin/run.sh", "#!/bin/sh\necho hi\n");
    os_write(os, *a, "/s/notes/img.bin", Str{(u8 *)"PK\0\x01\xff", 5});
    os_write(os, *a, "/s/notes/.env", "SECRET=1\n");
    os_write(os, *a, "/s/notes/.git/config", "x\n");
    os_write(os, *a, "/s/notes/a:b", "x\n");
    os_write(os, *a, "/s/notes/deep/1/2/3/4/5/6/7/far.txt", "far\n");  // 9 levels
    os_write(os, *a, "/s/notes/deep/1/2/3/4/5/6/near.txt", "near\n");  // 8 levels

    Skill k = {};
    k.name = "notes";
    k.dir  = "/s/notes";
    k.path = "/s/notes/SKILL.md";
    Str     pkg = skillpack(os, a, &k, SKILL_PACK);
    JsonDoc d   = jsonparse(a, pkg);
    expect(t, "pack name", jsonstr(jsonget(d.root, "name")), "notes");
    expect(t, "pack paths", packpaths(a, d.root),
           "SKILL.md bin/run.sh deep/1/2/3/4/5/6/near.txt img.bin* ref.txt");
    expect(t, "pack whole", istr(a, jsonflag(jsonget(d.root, "cut"), 0)), "0");

    SkillPack p = skillunpack(a, d.root, 1);
    expect(t, "unpack ok", istr(a, !p.err.data), "1");
    expect(t, "unpack files", istr(a, p.files.len), "5");
    expect(t, "unpack binary", p.files[3].data, Str{(u8 *)"PK\0\x01\xff", 5});
    expect(t, "unpack text", p.files[1].data, "#!/bin/sh\necho hi\n");

    Str h1 = skillhash(a, p.files);
    expect(t, "hash len", istr(a, h1.len), "16");
    expect(t, "hash again", skillhash(a, skillunpack(a, jsonparse(a, pkg).root, 0).files), h1);
    os_write(os, *a, "/s/notes/ref.txt", "reference!\n");
    Str h2 = skillhash(a, skillunpack(a, jsonparse(a, skillpack(os, a, &k, SKILL_PACK)).root, 0).files);
    expect(t, "hash changes", istr(a, h1 == h2), "0");

    // A binary file under the size, but not once in base64: SKILL.md
    // alone, with cut, its encoding made in room enough
    {
        Arena  tmp  = *a;  // megabytes, given back
        Arena *a    = &tmp;
        Skill  bk   = {};
        bk.name = "big";
        bk.dir  = "/s/big";
        bk.path = "/s/big/SKILL.md";
        os_mkdirs(os, *a, "/s/big");
        os_write(os, *a, "/s/big/SKILL.md", "---\nname: big\ndescription: Big\n---\n");
        u8 *bin = alloc<u8>(a, 3<<19);
        for (iz i = 0; i < 3<<19; i++) {
            bin[i] = (u8)(i*2654435761u >> 24);
        }
        os_write(os, *a, "/s/big/blob.bin", Str{bin, 3<<19});
        JsonDoc c = jsonparse(a, skillpack(os, a, &bk, SKILL_PACK));
        expect(t, "pack binary cut", packpaths(a, c.root), "SKILL.md");
        expect(t, "pack binary cut flag", istr(a, jsonflag(jsonget(c.root, "cut"), 0)), "1");
    }

    // Past the size, as encoded: SKILL.md alone, with cut
    {
        JsonDoc c = jsonparse(a, skillpack(os, a, &k, 100));
        expect(t, "cut paths", packpaths(a, c.root), "SKILL.md");
        expect(t, "cut flag", istr(a, jsonflag(jsonget(c.root, "cut"), 0)), "1");
        SkillPack q = skillunpack(a, c.root, 0);
        expect(t, "cut unpack", istr(a, !q.err.data && q.cut), "1");
    }

    // A folder of more entries than a package looks through, here names
    // it skips, listed apart from the package's carve: SKILL.md alone,
    // with cut, not out of memory
    {
        Arena  tmp = *a;
        Arena *a   = &tmp;
        Os    *os  = newos(a, 8<<20);  // its own, as the files above fill that one
        Skill  wk  = {};
        wk.name = "wide";
        wk.dir  = "/s/wide";
        wk.path = "/s/wide/SKILL.md";
        os_mkdirs(os, *a, "/s/wide");  // as newos's Os has no /s
        os_write(os, *a, "/s/wide/SKILL.md", "---\nname: wide\ndescription: Wide\n---\n");
        for (i32 i = 0; i < 6000; i++) {  // three times SKILL_LISTED
            Buf b(a, 96);
            print(&b, "/s/wide/.cached-entry-with-a-long-enough-name-");
            print(&b, (i64)i);
            os_write(os, *a, finish(&b), "");
        }
        JsonDoc c = jsonparse(a, skillpack(os, a, &wk, 100));
        expect(t, "wide paths", packpaths(a, c.root), "SKILL.md");
        expect(t, "wide cut", istr(a, jsonflag(jsonget(c.root, "cut"), 0)), "1");
    }

    // Unpacking refuses what a copy may not have
    {
        static Str const bad[] = {
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"../x\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"/etc/x\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"skill.MD\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"a\",\"text\":\"x\"},"
                "{\"path\":\"A/b\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"a/b\",\"text\":\"x\"},{\"path\":\"a\",\"text\":\"x\"},"
                "{\"path\":\"SKILL.md\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"ref.txt\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"data\":\"*x*\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"aux.txt\",\"text\":\"x\"}]}",
            "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"},{\"path\":\"x \",\"text\":\"x\"}]}",
        };
        for (iz i = 0; i < countof(bad); i++) {
            SkillPack q = skillunpack(a, jsonparse(a, bad[i]).root, 1);
            expect(t, concat(a, "refused ", istr(a, i)), istr(a, !!q.err.data), "1");
        }
        SkillPack q = skillunpack(a, jsonparse(a, bad[7]).root, 0);
        expect(t, "device elsewhere", istr(a, !q.err.data), "1");

        Buf b(a, 1<<16);
        print(&b, "{\"files\":[{\"path\":\"SKILL.md\",\"text\":\"x\"}");
        for (i32 i = 0; i < SKILL_FILES; i++) {
            print(&b, ",{\"path\":\"f");
            print(&b, (i64)i);
            print(&b, "\",\"text\":\"\"}");
        }
        print(&b, "]}");
        q = skillunpack(a, jsonparse(a, finish(&b)).root, 0);
        expect(t, "too many", istr(a, !!q.err.data), "1");
    }
}
