// Command tools (command.cpp): names, roles, usage lines and their
// errors, every limit, a call's words, the matcher's table of fixtures
// (U1-U11), path words, and the texts the model sees.

// A command of up to three forms, each of which must parse.
static Command ctmake(Test *t, Arena *a, Str name, Str base, Str f1, Str f2 = {},
                      Str f3 = {})
{
    Slice<Str> forms = {};
    Str const  all[] = {f1, f2, f3};
    for (iz i = 0; i < countof(all); i++) {
        if (all[i].len) {
            forms = push(a, forms, all[i]);
        }
    }
    Command c = cmdcompile(a, name, base, forms, 0);
    expect(t, concat(a, "compiles: ", f1), c.err, "");
    return c;
}

// A call as the program would get it: its argv's words joined by
// spaces, a word holding a blank or none quoted, each path rewritten in
// /w with home /h as the engine does once the guard allows it. A call
// refused is "!" and the issue.
static Str ctcall(Arena *a, Command *c, Str raw, b32 win = 0, CmdMatch *out = 0)
{
    CmdArgs  ca = cmdargs(a, raw, c, win);
    CmdMatch m  = cmdmatch(a, c, &ca, win);
    if (out) {
        *out = m;
    }
    if (!m.ok) {
        return concat(a, "!", m.issue);
    }
    Str cwd  = win ? Str("C:/w") : Str("/w");
    Str home = win ? Str("C:/h") : Str("/h");
    for (iz i = 0; i < m.paths.len; i++) {
        CmdPath *p = &m.paths[i];
        Str      v = expandhome(a, p->value, home, win);
        m.argv[p->word] = concat(a, p->glue, cmdpathword(a, cwd, v, p->write, win));
    }
    Buf b(a, 256);
    for (iz i = 0; i < m.argv.len; i++) {
        Str w = m.argv[i];
        b32 q = !w.len;
        for (iz k = 0; k < w.len; k++) {
            q |= w[k] == ' ';
        }
        print(&b, i ? Str(" ") : Str(""));
        print(&b, q ? Str("'") : Str(""));
        print(&b, w);
        print(&b, q ? Str("'") : Str(""));
    }
    return finish(&b);
}

// An array of words as a call's arguments.
static Str ctjson(Arena *a, Slice<Str> words)
{
    Buf     b(a, 256);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "args");
    putarray(&w);
    for (iz i = 0; i < words.len; i++) {
        putstr(&w, words[i]);
    }
    putend(&w);
    putend(&w);
    return finish(&b);
}

// Words split at spaces, as an args array.
static Str ctwords(Arena *a, Str s)
{
    Slice<Str> w = {};
    for (Str rest = s; rest.len;) {
        Cut c = cut(rest, ' ');
        w    = push(a, w, c.head);
        rest = c.tail;
    }
    return ctjson(a, w);
}

// A usage line's error as "COL: why", or "ok".
static Str ctlint(Arena *a, Str usage, Str name = "rg", Str base = "rg")
{
    i32 col = 0;
    Str err = cmdlint(*a, usage, name, base, 0, &col);
    if (!err.data) {
        return "ok";
    }
    Buf b(a, 128);
    print(&b, (i64)col);
    print(&b, ": ");
    print(&b, err);
    return finish(&b);
}

static Str ctrepeat(Arena *a, Str head, Str unit, iz n, Str tail = {})
{
    Buf b(a, 1024);
    print(&b, head);
    for (iz i = 0; i < n; i++) {
        print(&b, unit);
    }
    print(&b, tail);
    return finish(&b);
}

struct CtRow {
    Str args;  // words split at spaces, an args array; or raw JSON, { or [
    Str want;
};

static void ctrows(Test *t, Arena *a, Str label, Command *c, CtRow const *rows,
                   iz n, b32 win = 0)
{
    for (iz i = 0; i < n; i++) {
        Str args = rows[i].args;
        Str raw  = args.len && (args[0]=='{' || args[0]=='[') ? args : ctwords(a, args);
        Str name = concat(a, concat(a, label, " "), args);
        expect(t, name, ctcall(a, c, raw, win), rows[i].want);
    }
}

static void test_command(Test *t)
{
    Arena a = t->perm;

    // Names
    {
        expect(t, "name.rg", cmdnamebad("rg"), "");
        expect(t, "name.alias", cmdnamebad("ripgrep_2-x"), "");
        expect(t, "name.64", cmdnamebad(ctrepeat(&a, "", "a", 64)), "");
        static Str const bad[] = {"read", "READ", "Job_Output", "mcp__x", "MCP__x",
                                  "default", "-x", "a b", "", "r/g", "\xc3\xa9"};
        for (iz i = 0; i < countof(bad); i++) {
            expect(t, concat(&a, "name.bad ", bad[i]), istr(&a, !!cmdnamebad(bad[i]).len), "1");
        }
        expect(t, "name.65", istr(&a, !!cmdnamebad(ctrepeat(&a, "", "a", 65)).len), "1");
        expect(t, "name.builtin", cmdnamebad("Grep"), "a built-in tool has this name");
    }

    // Roles, by mcpallowed's rules
    {
        struct { Str list; b32 null; i32 want; } rows[] = {
            {{}, 1, 1}, {"", 0, 0}, {"*", 0, 1}, {"rg", 0, 1}, {"grep", 0, 0},
            {"* -rg", 0, 0}, {"default", 0, 0}, {"rg -rg", 0, 0}, {"-rg *", 0, 1},
            {"read, rg", 0, 1}, {"read grep glob skill rg", 0, 1}, {"mcp__rg", 0, 0},
            {"-*", 0, 0},
        };
        for (iz i = 0; i < countof(rows); i++) {
            Str list = rows[i].null ? Str{} : rows[i].list;
            expect(t, concat(&a, "allowed ", rows[i].list), istr(&a, cmdallowed(list, "rg")),
                   istr(&a, rows[i].want));
        }

        // One offered only by name
        struct { Str list; b32 null; i32 want; } named[] = {
            {{}, 1, 0}, {"", 0, 0}, {"*", 0, 0}, {"rg", 0, 1}, {"* rg", 0, 1},
            {"rg *", 0, 1}, {"* -desktop  rg", 0, 1}, {"rg -rg", 0, 0},
            {"rg -*", 0, 0}, {"-rg rg", 0, 1},
        };
        for (iz i = 0; i < countof(named); i++) {
            Str list = named[i].null ? Str{} : named[i].list;
            expect(t, concat(&a, "named ", named[i].list), istr(&a, cmdallowed(list, "rg", 1)),
                   istr(&a, named[i].want));
        }
    }

    // What the model is shown
    {
        Str u11 = "git {-c core.fsmonitor=false} log {--no-textconv --no-ext-diff} "
                  "[-n <n:int>] [--] [<path:read>...]";
        expect(t, "shown.u11", cmdshown(&a, u11), "git log [-n <n:int>] [--] [<path:read>...]");
        expect(t, "shown.glued", cmdshown(&a, "rg{--no-config} [-n] <p>"), "rg [-n] <p>");
        expect(t, "shown.end", cmdshown(&a, " rg [-n] <p> {--x} "), "rg [-n] <p>");
        expect(t, "shown.plain", cmdshown(&a, "rg  [-n]  <p>"), "rg  [-n]  <p>");

        Slice<Str> u = {};
        u = push(&a, u, Str("rg {--no-config} [-n] <pattern> [<path:read>...]"));
        u = push(&a, u, Str("rg --files [<path:read>...]"));
        expect(t, "tooljson", cmdtooljson(&a, "rg", "Search file contents.", u),
            "{\"type\":\"function\",\"function\":{\"name\":\"rg\",\"description\":"
            "\"Search file contents.\\nrg [-n] <pattern> [<path:read>...]\\n"
            "rg --files [<path:read>...]\",\"parameters\":{\"type\":\"object\","
            "\"properties\":{\"args\":{\"type\":\"array\",\"items\":{\"type\":"
            "\"string\"},\"description\":\"The words after the name, one per item, "
            "as a usage line shows them. No shell: nothing is expanded or "
            "quoted.\"}},\"required\":[\"args\"],\"additionalProperties\":false}}}");
        expect(t, "tooljson.nodesc", cmdtooljson(&a, "t", {}, Slice<Str>{u.data+1, 1, 1}),
            "{\"type\":\"function\",\"function\":{\"name\":\"t\",\"description\":"
            "\"rg --files [<path:read>...]\",\"parameters\":{\"type\":\"object\","
            "\"properties\":{\"args\":{\"type\":\"array\",\"items\":{\"type\":"
            "\"string\"},\"description\":\"The words after the name, one per item, "
            "as a usage line shows them. No shell: nothing is expanded or "
            "quoted.\"}},\"required\":[\"args\"],\"additionalProperties\":false}}}");

        Slice<Str> u1 = {};
        u1 = push(&a, u1, Str("rg [-inw] [-m <n:int>] [-g <glob>]... [--color=<when>] "
                              "[--] <pattern> [<path:read>...]"));
        Slice<Str> issues = {};
        issues = push(&a, issues, Str("args[0] \"-x\": unknown option -x (a word that "
                                      "begins with - goes after --)"));
        expect(t, "error", cmderror(&a, "rg", "{\"args\":[\"-x\",\"foo\"]}", u1, issues),
            "Invalid arguments for tool \"rg\", so it was not run:\n"
            "- args[0] \"-x\": unknown option -x (a word that begins with - goes after --)\n"
            "Usage:\n"
            "rg [-inw] [-m <n:int>] [-g <glob>]... [--color=<when>] [--] <pattern> [<path:read>...]\n"
            "Arguments received: {\"args\":[\"-x\",\"foo\"]}\n"
            "Update the arguments and call the tool again.");
        for (i32 i = 0; i < 6; i++) {
            issues = push(&a, issues, concat(&a, "more ", istr(&a, i)));
        }
        Str long_ = ctrepeat(&a, "{\"args\":\"", "x", 500, "\"}");
        Str e = cmderror(&a, "rg", long_, u1, issues);
        expect(t, "error.five", istr(&a, find(e, "more 4")<0 && find(e, "more 3")>0), "1");
        expect(t, "error.cut", istr(&a, find(e, ctrepeat(&a, "", "x", 391, "...\nUpdate"))>0), "1");
    }

    // cmdsplit: quotes, and what a shell would act on
    {
        Str err = {};
        Slice<Str> w = cmdsplit(&a, "a 'b c' \"d\\\"e\\\\\" f\\g x'y'\"z\" ''", &err);
        Slice<Str> want = {};
        want = push(&a, want, Str("a"));
        want = push(&a, want, Str("b c"));
        want = push(&a, want, Str("d\"e\\"));
        want = push(&a, want, Str("f\\g"));
        want = push(&a, want, Str("xyz"));
        want = push(&a, want, Str(""));
        expect(t, "split", ctjson(&a, w), ctjson(&a, want));
        expect(t, "split.ok", istr(&a, !err.data), "1");
        cmdsplit(&a, "x '$a|b;c&d<e>f`g\nh' \"(x) * ~\"", &err);
        expect(t, "split.single", istr(&a, !err.data), "1");
        static Str const bad[] = {"a;b", "a | b", "a&", "<x", "a>b", "$x", "`x`",
                                  "a\nb", "a\rb", "\"$x\"", "\"`x`\""};
        for (iz i = 0; i < countof(bad); i++) {
            w = cmdsplit(&a, bad[i], &err);
            expect(t, concat(&a, "split.bad ", bad[i]), istr(&a, !!err.data && !w.len), "1");
        }
        cmdsplit(&a, "a 'b", &err);
        expect(t, "split.open", err, "a quote is not closed");
        cmdsplit(&a, "a \"b", &err);
        expect(t, "split.open2", err, "a quote is not closed");
    }

    // Path words
    {
        expect(t, "pw.in", cmdpathword(&a, "/w", "/w/src", 0, 0), "src");
        expect(t, "pw.cwd", cmdpathword(&a, "/w", "/w", 0, 0), ".");
        expect(t, "pw.slash", cmdpathword(&a, "/w/", "/w/src/", 0, 0), "src");
        expect(t, "pw.dash", cmdpathword(&a, "/w", "/w/-x", 0, 0), "./-x");
        expect(t, "pw.at", cmdpathword(&a, "/w", "/w/@f", 0, 0), "./@f");
        expect(t, "pw.dot", cmdpathword(&a, "/w", "/w/.git", 0, 0), ".git");
        expect(t, "pw.under", cmdpathword(&a, "/w", "/w/_x", 0, 0), "_x");
        expect(t, "pw.utf8", cmdpathword(&a, "/w", "/w/\xc3\xa9", 0, 0), "./\xc3\xa9");
        expect(t, "pw.write", cmdpathword(&a, "/w", "/w/src", 1, 0), "/w/src");
        expect(t, "pw.out", cmdpathword(&a, "/w", "/x", 0, 0), "/x");
        expect(t, "pw.sibling", cmdpathword(&a, "/w", "/wx/y", 0, 0), "/wx/y");
        expect(t, "pw.root", cmdpathword(&a, "/", "/x", 0, 0), "x");
        expect(t, "pw.rel", cmdpathword(&a, "/w", "a/../b//c/.", 0, 0), "b/c");
        expect(t, "pw.win", cmdpathword(&a, "C:/w", "C:/w/a/b", 0, 1), "a\\b");
        expect(t, "pw.winout", cmdpathword(&a, "C:/w", "c:\\x", 0, 1), "C:\\x");
        expect(t, "pw.winat", cmdpathword(&a, "C:/w", "C:/W/@f", 0, 1), ".\\@f");
    }

    // Usage lines refused, with their columns
    {
        struct { Str usage; Str want; } rows[] = {
            {"rg [options] <p>", "5: list the options: [options] would allow any"},
            {"rg [-m <n>] [-m <x>] <p>", "14: an option may appear only once in a usage"},
            {"rg [-n] -in [<p>]", "9: an option may appear only once in a usage"},
            {"rg [-o <out> <in>]", "4: options and operands may not share a group"},
            {"rg (-n | <p>)", "4: options and operands may not share a group"},
            {"rg -- [-n] <p>", "7: options must come before --"},
            {"rg [--] <p> [--]", "13: -- goes at the top level, once, as -- or [--]"},
            {"rg [<a> [--] <b>]", "4: -- goes at the top level, once, as -- or [--]"},
            {"rg [--]... <p>", "4: -- goes at the top level, once, as -- or [--]"},
            {"rg <p:regex>", "4: a placeholder's type is read, write, int or any"},
            {"rg [-n] [<a:any>...]", "4: a usage with an any placeholder lists no "
                                     "options and no --: the words go as given"},
            {"rg <a:any>... [-n]", "15: a usage with an any placeholder lists no "
                                   "options and no --: the words go as given"},
            {"rg [--] <a:any>...", "4: a usage with an any placeholder lists no "
                                   "options and no --: the words go as given"},
            {"rg -x<v:any>", "4: an any placeholder is an operand, not an option's value"},
            {"rg --x=<v:any> <p>", "4: an any placeholder is an operand, not an option's value"},
            {"rg -x <v:any>", "4: an any placeholder is an operand, not an option's value"},
            {"rg <> x", "4: a placeholder needs a name"},
            {"rg <a b>", "4: a < is not closed"},
            {"rg <a!> x", "4: a placeholder's name is letters, digits, _, . and -, at most 32"},
            {"rg <p>x", "7: a placeholder is a word of its own, or glued to an option as -x<v> or --name=<v>"},
            {"rg x<p>", "5: a placeholder is a word of its own, or glued to an option as -x<v> or --name=<v>"},
            {"rg -ab <p>", "4: a cluster takes no value: write (-ab) <x> or -a -b <x>; "
                           "single-dash long options, as find's -name, are not supported"},
            {"rg -ab<p>", "4: a cluster takes no value: write (-ab) <x> or -a -b <x>; "
                          "single-dash long options, as find's -name, are not supported"},
            {"grep <p>", "1: the usage must begin with the command's name or its program's"},
            {"", "1: the usage must begin with the command's name or its program's"},
            {"[-n] <p>", "1: the usage must begin with the command's name or its program's"},
            {"rg [-n] <p", "9: a < is not closed"},
            {"rg [-a | -b]... <p>", "4: repeat each option on its own"},
            {"rg -ab... <p>", "7: repeat each option on its own"},
            {"rg - <p>", "4: - names standard input, which is closed: leave it out"},
            {"rg --max= <p>", "4: --name= takes a placeholder, as --name=<value>"},
            {"rg --max=x <p>", "4: --name= takes a placeholder, as --name=<value>"},
            {"rg --_x <p>", "4: an option's name is letters, digits, _, . and -"},
            {"rg -? <p>", "4: an option's letter is a letter or a digit"},
            {"rg [{x}] <p>", "5: hidden words go at the top level, not in [ ] or ( )"},
            {"rg {<p>}", "5: hidden words are plain words, with no placeholder, bracket or |"},
            {"rg {x <p>", "7: hidden words are plain words, with no placeholder, bracket or |"},
            {"rg {x [y]}", "7: hidden words are plain words, with no placeholder, bracket or |"},
            {"rg {x y", "4: a { is not closed"},
            {"rg {} <p>", "4: a { } holds no words"},
            {"rg {x}... <p>", "7: ... must follow what it repeats"},
            {"rg x} <p>", "5: a } closes nothing"},
            {"rg [x <p>", "4: a [ is not closed"},
            {"rg (x] <p>", "4: a ( is not closed"},
            {"rg x] <p>", "5: a ] closes nothing"},
            {"rg x) <p>", "5: a ) closes nothing"},
            {"rg a | b", "6: a | goes inside [ ] or ( )"},
            {"rg ... <p>", "4: ... must follow what it repeats"},
            {"rg <p>...... ", "10: ... must follow what it repeats"},
        };
        for (iz i = 0; i < countof(rows); i++) {
            expect(t, concat(&a, "lint ", rows[i].usage), ctlint(&a, rows[i].usage), rows[i].want);
        }

        static Str const good[] = {
            "rg [-inw] [-m <n:int>] [-g <glob>]... [--color=<when>] [--] <pattern> [<path:read>...]",
            "rg {--no-config} [-n] <p>",
            "rg {--no-config} [-inwFUvlco] [-A <n:int>] [-B <n:int>] [-C <n:int>] "
                "[-m <n:int>] [-g <glob>]... [-t <type>]... [--hidden] [--no-ignore] "
                "[--] <pattern> [<path:read>...]",
            "rg {--no-config} --files [-g <glob>]... [-t <type>]... [--hidden] "
                "[--no-ignore] [<path:read>...]",
            "rg {--color=never -c core.x=y} x",
            "rg",
            "rg (-s) <rev>",
            "rg [-v]... <x>",
            "rg -- <x>",
        };
        for (iz i = 0; i < countof(good); i++) {
            expect(t, concat(&a, "lint.ok ", good[i]), ctlint(&a, good[i]), "ok");
        }
        expect(t, "lint.ctags", ctlint(&a, "ctags -x <src:read>...", "ctags", "ctags"), "ok");
        expect(t, "lint.git", ctlint(&a, "git show (-s) <rev>", "git", "git"), "ok");
        expect(t, "lint.base", ctlint(&a, "rg <p>", "search", "rg"), "ok");
        expect(t, "lint.name", ctlint(&a, "search <p>", "search", "rg"), "ok");
        expect(t, "lint.nobase", ctlint(&a, "rg <p>", "search", "/usr/bin/rg"),
               "1: the usage must begin with the command's name or its program's");
        i32 col = 0;
        expect(t, "lint.winexe", cmdlint(a, "RG.exe <p>", "x", "rg.exe", 1, &col), "");
        expect(t, "lint.winbare", cmdlint(a, "rg <p>", "x", "rg.EXE", 1, &col), "");
        expect(t, "lint.posixexe", istr(&a, !!cmdlint(a, "rg.exe <p>", "x", "rg", 0, &col).len), "1");
    }

    // Every limit, each refused before it is allocated
    {
        expect(t, "limit.formlen", ctlint(&a, ctrepeat(&a, "rg ", "a", CMD_FORMLEN-3)), "ok");
        expect(t, "limit.formlen+", ctlint(&a, ctrepeat(&a, "rg ", "a", CMD_FORMLEN-2)),
               "1: the usage is too long: at most 2048 bytes");
        expect(t, "limit.tokens", ctlint(&a, ctrepeat(&a, "rg", "[", CMD_TOKENS)),
               "514: too many words and brackets: at most 512");
        expect(t, "limit.nodes", ctlint(&a, ctrepeat(&a, "rg", " a", CMD_NODES-1)), "ok");
        expect(t, "limit.nodes+", ctlint(&a, ctrepeat(&a, "rg", " a", CMD_NODES)),
               "514: too many parts: at most 256");
        Str deep = ctrepeat(&a, ctrepeat(&a, "rg ", "[", CMD_DEPTH), "", 0, "a");
        expect(t, "limit.depth", ctlint(&a, ctrepeat(&a, deep, "]", CMD_DEPTH)), "ok");
        Str deeper = ctrepeat(&a, ctrepeat(&a, "rg ", "[", CMD_DEPTH+1), "", 0, "a");
        expect(t, "limit.depth+", ctlint(&a, ctrepeat(&a, deeper, "]", CMD_DEPTH+1)),
               "20: brackets nest too deep: at most 16");
        Buf o(&a, 1024);
        print(&o, "rg");
        for (i32 i = 0; i <= CMD_OPTIONS; i++) {
            print(&o, " --o");
            print(&o, (i64)i);
        }
        Str opts = finish(&o);
        expect(t, "limit.options", ctlint(&a, takehead(opts, find(opts, " --o64"))), "ok");
        expect(t, "limit.options+", ctlint(&a, opts),
               concat(&a, istr(&a, find(opts, " --o64")+2), ": too many options: at most 64"));
        expect(t, "limit.hidden", ctlint(&a, ctrepeat(&a, "rg {", " w", CMD_HIDDEN, "}")), "ok");
        expect(t, "limit.hidden+", ctlint(&a, ctrepeat(&a, "rg {", " w", CMD_HIDDEN+1, "}")),
               "70: too many hidden words: at most 32");
        expect(t, "limit.insts", ctlint(&a, ctrepeat(&a, "rg", " <a>...", CMD_INSTS/2-1)), "ok");
        expect(t, "limit.insts+", ctlint(&a, ctrepeat(&a, "rg", " <a>...", CMD_INSTS/2)),
               "4: too complex to match: at most 256 steps");

        Slice<Str> forms = {};
        for (i32 i = 0; i <= CMD_FORMS; i++) {
            forms = push(&a, forms, Str("rg <p>"));
        }
        Command c = cmdcompile(&a, "rg", "rg", forms, 0);
        expect(t, "limit.forms", concat(&a, c.err, istr(&a, c.forms.len)),
               "too many forms: at most 1616");
        forms.len = CMD_FORMS;
        c = cmdcompile(&a, "rg", "rg", forms, 0);
        expect(t, "limit.forms16", concat(&a, c.err, istr(&a, c.forms.len)), "16");

        // One bad form among good ones: the others are kept
        forms = {};
        forms = push(&a, forms, Str("rg <p>"));
        forms = push(&a, forms, Str("rg [x"));
        forms = push(&a, forms, Str("rg -x <p>"));
        c = cmdcompile(&a, "rg", "rg", forms, 0);
        expect(t, "compile.bad", concat(&a, c.err, istr(&a, c.errform*100 + c.col*10 + (i32)c.forms.len)),
               "a [ is not closed142");

        Command u = ctmake(t, &a, "x", "x", "x [<w>...]");
        Slice<Str> w = {};
        for (i32 i = 0; i < CMD_ARGS; i++) {
            w = push(&a, w, Str("w"));
        }
        expect(t, "limit.args", istr(&a, ctcall(&a, &u, ctjson(&a, w)).len), "511");
        w = push(&a, w, Str("w"));
        expect(t, "limit.args+", ctcall(&a, &u, ctjson(&a, w)), "!args: too many words: at most 256");
        Str line = ctrepeat(&a, "{\"args\":\"", " w", CMD_ARGS+1, "\"}");
        expect(t, "limit.argsline", ctcall(&a, &u, line), "!args: too many words: at most 256");
        Slice<Str> big = {};
        big = push(&a, big, ctrepeat(&a, "", "b", CMD_ARGBYTES/2));
        big = push(&a, big, ctrepeat(&a, "", "b", CMD_ARGBYTES/2));
        expect(t, "limit.bytes", istr(&a, ctcall(&a, &u, ctjson(&a, big)).len), "32769");
        big = push(&a, big, Str("c"));
        expect(t, "limit.bytes+", ctcall(&a, &u, ctjson(&a, big)),
               "!args: too long: at most 32768 bytes in all");
    }

    // U1, ripgrep
    Command u1 = ctmake(t, &a, "rg", "rg",
        "rg [-inw] [-m <n:int>] [-g <glob>]... [--color=<when>] [--] <pattern> [<path:read>...]");
    {
        static CtRow const rows[] = {
            {"foo", "-- foo"},
            {"-in foo", "-i -n -- foo"},
            {"foo -n", "-n -- foo"},
            {"-nm5 foo", "-n -m 5 -- foo"},
            {"-m 007 foo", "-m 7 -- foo"},
            {"-m ten foo", "!args[1] \"ten\": not a whole number, for <n:int>"},
            {"-m", "!args[0] \"-m\": -m needs a value, <n:int>"},
            {"-x foo", "!args[0] \"-x\": unknown option -x (a word that begins with - goes after --)"},
            {"--pre foo", "!args[0] \"--pre\": unknown option --pre (a word that begins with - goes after --)"},
            {"--col=always foo", "!args[0] \"--col=always\": unknown option --col (a word that begins with - goes after --)"},
            {"-g -x foo", "!args[1] \"-x\": the value of -g may not begin with -"},
            {"-g-x foo", "!args[0] \"-g-x\": the value of -g may not begin with -"},
            {"--color always foo", "--color=always -- foo"},
            {"--color=-x foo", "--color=-x -- foo"},
            {"-g *.c -g *.h foo", "-g *.c -g *.h -- foo"},
            {"-- -foo src", "-- -foo src"},
            {"-foo", "!args[0] \"-foo\": unknown option -f (a word that begins with - goes after --)"},
            {"foo -- -src", "-- foo ./-src"},
            {"foo @args +5 (x", "-- foo ./@args ./+5 ./(x"},
            {"rg -n foo", "-n -- rg foo"},
            {"rg", "-- rg"},
            {"{\"args\":\"rg -n foo\"}", "-n -- foo"},
            {"{\"args\":\"-n foo 'src dir'\"}", "-n -- foo 'src dir'"},
            {"{\"args\":\"rg foo src | head\"}", "!args: no shell here, one command: |, ;, &, <, "
                                                ">, $, a backquote and a line break are only "
                                                "words inside single quotes"},
            {"{\"args\":\"foo '$HOME'\"}", "-- foo ./$HOME"},
            {"{\"args\":\"foo \\\"$HOME\\\"\"}", "!args: no shell here, one command: |, ;, &, "
                                                 "<, >, $, a backquote and a line break are "
                                                 "only words inside single quotes"},
            {"{\"args\":\"rg -x foo\"}", "!word 2 \"-x\": unknown option -x (a word that begins with - goes after --)"},
            {"{\"args\":\"[\\\"-n\\\",\\\"foo\\\"]\"}", "-n -- foo"},
            {"-ii foo", "-i -- foo"},
            {"-m 1 -m 2 foo", "!args[2] \"-m\": -m is given twice; give it once"},
            {"{\"args\":[\"-m\",5,\"foo\",true]}", "-m 5 -- foo true"},
            {"{\"args\":[\"foo\",null]}", "!args[1]: must be a string"},
            {"{\"args\":[\"foo\",\"\"]}", "!args[1] \"\": a path must not be empty"},
            {"-", "-- -"},
            {"foo ../x", "-- foo /x"},
            {"foo /w/src/", "-- foo src"},
            {"foo /w", "-- foo ."},
            {"foo src/../lib", "-- foo lib"},
            {"foo ~/notes", "-- foo /h/notes"},
            {"{\"pattern\":\"x\"}", "!pattern: not a parameter; the words go in args"},
            {"{\"args\":5}", "!args: must be an array of strings"},
            {"{}", "!args: missing <pattern>"},
            {"", "!args: missing <pattern>"},
            {"{\"args\":null}", "!args: missing <pattern>"},
            {"{\"args\":[\"a\\u0000b\"]}", "!args[0]: holds a NUL character"},
            {"{\"args\":[\"ok\",\"\xff\"]}", "!args[1]: is not valid UTF-8"},
            {"{\"args\":[\"\xed\xa0\x80\"]}", "!args[0]: is not valid UTF-8"},
            {"{\"args\":[\"x\"]", "-- x"},  // repaired
            {"[1]", "!the arguments are not a valid JSON object"},
        };
        ctrows(t, &a, "u1", &u1, rows, countof(rows));

        Slice<Str> w = {};
        for (i32 i = 0; i <= CMD_ARGS; i++) {
            w = push(&a, w, Str("w"));
        }
        expect(t, "u1 257", ctcall(&a, &u1, ctjson(&a, w)), "!args: too many words: at most 256");

        // What the engine gets besides the argv
        CmdMatch m = {};
        ctcall(&a, &u1, ctwords(&a, "foo ../x src"), 0, &m);
        expect(t, "u1.paths", istr(&a, m.paths.len*1000 + m.paths[0].word*100 +
                                       m.paths[0].arg*10 + m.paths[1].word), "2213");
        expect(t, "u1.pathval", concat(&a, m.paths[0].value, istr(&a, m.paths[0].write)), "../x0");
        expect(t, "u1.fix", m.fix, "");
        ctcall(&a, &u1, ctwords(&a, "rg -n"), 0, &m);
        expect(t, "u1.asgiven", istr(&a, m.ok && !m.fix.len), "1");
        ctcall(&a, &u1, "{\"args\":\"rg -n foo\"}", 0, &m);
        expect(t, "u1.linefix", m.fix, "args was a string, taken as a command line, and its "
                                       "first word, rg, names the program, which args leaves "
                                       "out: it was dropped");
        ctcall(&a, &u1, "{\"args\":[\"-x\"]}", 0, &m);
        expect(t, "u1.blame", istr(&a, m.blame), "0");
        ctcall(&a, &u1, "{}", 0, &m);
        expect(t, "u1.blameend", istr(&a, m.blame), "0");

        // On Windows: / leads an option, dash look-alikes are dashes,
        // path words take backslashes, and a path naming a device, a
        // stream, a network share or holding a look-alike is refused
        static CtRow const win[] = {
            {"foo", "-- foo"},
            {"/n foo", "!args[0] \"/n\": may not begin with / before --"},
            {"-g /x foo", "!args[1] \"/x\": the value of -g may not begin with /"},
            {"-g/x foo", "!args[0] \"-g/x\": the value of -g may not begin with /"},
            {"\xe2\x88\x92n foo", "!args[0] \"\xe2\x88\x92n\": may not begin with - before --"},
            {"-- /n", "-- /n"},
            {"foo /x", "-- foo C:\\x"},
            {"foo src/lib", "-- foo src\\lib"},
            {"foo src\\lib", "-- foo src\\lib"},
            {"foo -- -src", "-- foo .\\-src"},
            {"foo @args", "-- foo .\\@args"},
            {"foo C:/w", "-- foo ."},
            {"foo c:\\W\\src", "-- foo src"},
            {"foo NUL", "!args[1] \"NUL\": names a device or a stream, which commands are not given"},
            {"foo src/con.txt", "!args[1] \"src/con.txt\": names a device or a stream, which "
                                "commands are not given"},
            {"foo a.txt:x", "!args[1] \"a.txt:x\": names a device or a stream, which commands "
                            "are not given"},
            {"foo //host/share", "!args[1] \"//host/share\": a network path, which commands "
                                 "are not given"},
            {"foo \\\\?\\UNC\\h\\s", "!args[1] \"\\\\?\\UNC\\h\\s\": a network path, "
                                     "which commands are not given"},
            {"foo a\xef\xbc\x8f..", "!args[1] \"a\xef\xbc\x8f..\": holds a look-alike of /, "
                                 ". or :, which a Windows program may read as one"},
            {"foo \xef\xbc\x8e\xef\xbc\x8e", "!args[1] \"\xef\xbc\x8e\xef\xbc\x8e\": holds a "
                                     "look-alike of /, . or :, which a Windows program "
                                     "may read as one"},
            {"foo C\xef\xbc\x9a", "!args[1] \"C\xef\xbc\x9a\": holds a look-alike of /, . "
                               "or :, which a Windows program may read as one"},
            {"foo ~/notes", "-- foo C:\\h\\notes"},
            {"foo *.c", "!args[1] \"*.c\": a * or ? names no file on Windows"},
            {"foo src/a?.c", "!args[1] \"src/a?.c\": a * or ? names no file on Windows"},
            {"-g *.c foo", "-g *.c -- foo"},
        };
        ctrows(t, &a, "u1.win", &u1, win, countof(win), 1);
    }

    // winline: the command line CommandLineToArgvW reads back as the
    // argv, and what it refuses
    {
        struct { Str words; Str want; } const rows[] = {
            // words joined by \x01
            {"-n\x01" "a b\x01\x01x\"y\x01*.c\x01" "a\\\x01~x\x01@f\x01\xc3\xa9",
             "\"C:\\bin\\rg.exe\" -n \"a b\" \"\" \"x\\\"y\" \"*.c\" a\\ \"~x\" \"@f\" \"\xc3\xa9\""},
            {"", "\"C:\\bin\\rg.exe\""},
            {"a\\b\\", "\"C:\\bin\\rg.exe\" a\\b\\"},
            {"a b\\", "\"C:\\bin\\rg.exe\" \"a b\\\\\""},
            {"a b\\\\", "\"C:\\bin\\rg.exe\" \"a b\\\\\\\\\""},
            {"\\\"", "\"C:\\bin\\rg.exe\" \"\\\\\\\"\""},
            {"\\\\\"x", "\"C:\\bin\\rg.exe\" \"\\\\\\\\\\\"x\""},
            {"a\\\\b", "\"C:\\bin\\rg.exe\" a\\\\b"},
            {"x?\x01[a]\x01{b}\x01(c)\x01it's\x01q\x7f\x01t\tu\x01~\x01@\x01-~\x01x@",
             "\"C:\\bin\\rg.exe\" \"x?\" \"[a]\" \"{b}\" \"(c)\" \"it's\" \"q\x7f\" \"t\tu\" "
             "\"~\" \"@\" -~ x@"},
            {"x\xef\xbc\x82y", "!\"x\xef\xbc\x82y\": holds a character that a Windows program "
                            "may read as \", so it cannot be passed on"},
            {"\xc2\xa5", "!\"\xc2\xa5\": holds a character that a Windows program may read "
                       "as \\, so it cannot be passed on"},
            {"\xe2\x80\xb3\x01\xef\xb9\xa8", "!\"\xe2\x80\xb3\": holds a character that a "
                                       "Windows program may read as \", so it cannot be "
                                       "passed on"},
            {"a\xef\xbc\x8f" "b", "\"C:\\bin\\rg.exe\" \"a\xef\xbc\x8f" "b\""},
        };
        for (iz i = 0; i < countof(rows); i++) {
            Str        ws    = rows[i].words;
            Slice<Str> words = {};
            for (Str rest = ws; rest.len;) {
                Cut c = cut(rest, '\x01');
                words = push(&a, words, c.head);
                rest  = c.tail;
            }
            if (ws.len && ws[ws.len-1]=='\x01') {
                words = push(&a, words, Str(""));
            }
            Str why  = {};
            Str line = winline(&a, "C:/bin/rg.exe", words, &why);
            Str name = concat(&a, "winline ", istr(&a, i));
            expect(t, name, line.len ? line : concat(&a, "!", why), rows[i].want);
            if (!line.len) {
                continue;
            }
            // Read back as CreateProcessW's child would
            Slice<Str> back = splitcmdline(&a, clone(&a, line));
            b32        same = back.len==words.len+1 && back[0]=="C:\\bin\\rg.exe";
            for (iz k = 0; same && k < words.len; k++) {
                same = back[k+1] == words[k];
            }
            expect(t, concat(&a, name, " back"), istr(&a, same), "1");
        }

        // A round trip of every byte that matters, in every position
        Str     alpha = " \t\"\\a*@~";
        u64     rng   = 1;
        i32     bad   = 0;
        for (i32 n = 0; n < 2000; n++) {
            Slice<Str> words = {};
            i32        nw    = (i32)(rng % 4);
            for (i32 k = 0; k < nw; k++) {
                rng = rng*0x9e3779b97f4a7c15u + 1;
                i32 len = (i32)(rng>>60) % 6;
                Buf w(&a, 8);
                for (i32 j = 0; j < len; j++) {
                    rng = rng*0x9e3779b97f4a7c15u + 1;
                    putbyte(&w, alpha[(iz)((rng>>40) % (u64)alpha.len)]);
                }
                words = push(&a, words, finish(&w));
            }
            rng = rng*0x9e3779b97f4a7c15u + 1;
            Str        why  = {};
            Str        line = winline(&a, "C:/p.exe", words, &why);
            Slice<Str> back = splitcmdline(&a, clone(&a, line));
            b32        same = back.len==words.len+1;
            for (iz k = 0; same && k < words.len; k++) {
                same = back[k+1] == words[k];
            }
            bad += !same;
        }
        expect(t, "winline.roundtrip", istr(&a, bad), "0");

        // The program: backslashed, and never one with a "
        Str why = {};
        expect(t, "winline.progquote", winline(&a, "C:/a\"b.exe", {}, &why), "");
        expect(t, "winline.progwhy", why, "C:/a\"b.exe: a program's path with this "
                                          "character cannot be passed on Windows");

        // The longest line CreateProcessW takes: 32766 UTF-16 units, an
        // é one unit of two bytes, a U+1F600 two units of four
        Str prog = "C:/p.exe";  // 10 units, quoted, then a blank
        Slice<Str> words = push(&a, Slice<Str>{}, ctrepeat(&a, "", "x", 32766 - 11));
        expect(t, "winline.max", istr(&a, winline(&a, prog, words, &why).len), "32766");
        words[0] = ctrepeat(&a, "", "x", 32766 - 10);
        expect(t, "winline.max+", winline(&a, prog, words, &why), "");
        expect(t, "winline.maxwhy", why, "args: too long for a Windows command line: at "
                                         "most 32766 UTF-16 units");
        words[0] = concat(&a, ctrepeat(&a, "", "x", 32766 - 15), "\xf0\x9f\x98\x80");  // quoted
        expect(t, "winline.wide", istr(&a, winline(&a, prog, words, &why).len), "32768");
        words[0] = concat(&a, ctrepeat(&a, "", "x", 32766 - 14), "\xf0\x9f\x98\x80");
        expect(t, "winline.wide+", winline(&a, prog, words, &why), "");

        // Which program names may run on Windows
        expect(t, "exe.exe", istr(&a, cmdexe("rg.exe")), istr(&a, CMDEXE_OK));
        expect(t, "exe.COM", istr(&a, cmdexe("C:/x/RG.COM")), istr(&a, CMDEXE_OK));
        expect(t, "exe.none", istr(&a, cmdexe("rg")), istr(&a, CMDEXE_NONE));
        expect(t, "exe.dir", istr(&a, cmdexe("C:\\a.b\\rg")), istr(&a, CMDEXE_NONE));
        expect(t, "exe.bat", istr(&a, cmdexe("rg.bat")), istr(&a, CMDEXE_BAD));
        expect(t, "exe.cmd", istr(&a, cmdexe("C:/x/rg.CMD")), istr(&a, CMDEXE_BAD));
        expect(t, "exe.ps1", istr(&a, cmdexe("rg.ps1")), istr(&a, CMDEXE_BAD));
        expect(t, "exe.exe.bat", istr(&a, cmdexe("rg.exe.bat")), istr(&a, CMDEXE_BAD));
        expect(t, "exe.trail", istr(&a, cmdexe("rg.")), istr(&a, CMDEXE_BAD));

        // Which names in a working directory are DLLs that refuse a call
        static Str const dlls[] = {"x.dll", "x.DLL", "zlib1.Dll", "a.b.dll", ".dll"};
        for (iz i = 0; i < countof(dlls); i++) {
            expect(t, concat(&a, "dll ", dlls[i]), istr(&a, cmddllname(dlls[i])), "1");
        }
        static Str const notdlls[] = {"x.dl", "dll", "x.dll.txt", "x.dllx", "xdll", ""};
        for (iz i = 0; i < countof(notdlls); i++) {
            expect(t, concat(&a, "dll ", notdlls[i]), istr(&a, cmddllname(notdlls[i])), "0");
        }
    }

    // U2, ctags: a write value, a second form
    Command u2 = ctmake(t, &a, "ctags", "ctags",
        "ctags [-a] -R -f <out:write> <src:read>...", "ctags -x <src:read>...");
    {
        static CtRow const rows[] = {
            {"-R -f tags src", "-R -f /w/tags src"},
            {"-x a.c", "-x a.c"},
            {"-f tags a.c", "!args: missing -R"},
            {"-R -f -tags src", "-R -f /w/-tags src"},
            {"-aR -f tags a b", "-a -R -f /w/tags a b"},
        };
        ctrows(t, &a, "u2", &u2, rows, countof(rows));
        static CtRow const win[] = {
            {"-R -f tags src", "-R -f C:\\w\\tags src"},
            {"-R -f t*gs src", "!args[2] \"t*gs\": a * or ? names no file on Windows"},
            {"-x a?.c", "!args[1] \"a?.c\": a * or ? names no file on Windows"},
        };
        ctrows(t, &a, "u2.win", &u2, win, countof(win), 1);
        CmdMatch m = {};
        ctcall(&a, &u2, ctwords(&a, "-x a.c"), 0, &m);
        expect(t, "u2.form", istr(&a, m.form), "1");
        ctcall(&a, &u2, ctwords(&a, "-R -f tags src"), 0, &m);
        expect(t, "u2.paths", istr(&a, m.paths[0].word*1000 + m.paths[0].arg*100 +
                                       m.paths[0].write*10 + m.paths[1].write), "2210");
        expect(t, "u2.writes", istr(&a, u2.writes*10 + u2.forms[1].writes), "10");
    }

    // U3, git: a literal subcommand, a second form, --
    Command u3 = ctmake(t, &a, "git", "git",
        "git log [-n <n:int>] [--oneline] [--] [<path:read>...]", "git show <rev>");
    {
        static CtRow const rows[] = {
            {"log -n 3 src", "log -n 3 -- src"},
            {"-n 3 log", "log -n 3 --"},
            {"git log", "log --"},
            {"show --stat HEAD", "!args[1] \"--stat\": unknown option --stat (a word that begins with - goes after --)"},
            {"show -", "!args[1] \"-\": may not begin with - (this usage has no --)"},
            {"log -- -weird", "log -- ./-weird"},
            {"log --oneline=yes", "!args[1] \"--oneline=yes\": --oneline takes no value"},
            {"-- log", "!args[1] \"log\": given after --, but the usage puts it before --"},
            {"show HEAD~2", "show HEAD~2"},
            {"show -- HEAD", "show HEAD"},
            {"", "!args: missing log"},
            {"diff", "!args[0] \"diff\": expected log"},
        };
        ctrows(t, &a, "u3", &u3, rows, countof(rows));
        CmdMatch m = {};
        ctcall(&a, &u3, ctwords(&a, "git log"), 0, &m);
        expect(t, "u3.fix", m.fix, "the first word, git, is the command's own name, which "
                                   "args leaves out: it was dropped");
    }

    // U4, cut: a choice of options
    Command u4 = ctmake(t, &a, "cut", "cut",
        "cut (-c <list> | -f <list> [-d <delim>]) [--] [<file:read>...]");
    {
        static CtRow const rows[] = {
            {"-d , f.txt", "!args: missing -f <list>"},
            {"-c 1 -f 2", "!args[2] \"-f\": -c and -f are alternatives; give one"},
            {"f.txt", "!args: missing one of -c, -f"},
            {"-f 2 -d , f.txt", "-f 2 -d , -- f.txt"},
            {"-c1-3", "-c 1-3 --"},
        };
        ctrows(t, &a, "u4", &u4, rows, countof(rows));
    }

    // U5, cp: greedy sources, then the destination
    Command u5 = ctmake(t, &a, "cp", "cp", "cp [-r] <src:read>... <dst:write>");
    {
        static CtRow const rows[] = {
            {"a b dst", "a b /w/dst"},
            {"-- -a b", "./-a /w/b"},
            {"cp a b", "cp a /w/b"},
            {"-r a", "!args: missing <dst:write>"},
        };
        ctrows(t, &a, "u5", &u5, rows, countof(rows));
    }

    // U6, nested optional operands
    Command u6 = ctmake(t, &a, "conv", "conv", "conv <in:read> [<out:write> [<log:write>]]");
    {
        static CtRow const rows[] = {
            {"in out log extra", "!args[3] \"extra\": unexpected"},
            {"in", "in"},
            {"in out", "in /w/out"},
            {"in out log", "in /w/out /w/log"},
        };
        ctrows(t, &a, "u6", &u6, rows, countof(rows));
    }

    // U7, alternatives of literals
    Command u7 = ctmake(t, &a, "tool", "tool", "tool (add <name> | rm <name> | list)");
    {
        static CtRow const rows[] = {
            {"delete x", "!args[0] \"delete\": expected add, rm or list"},
            {"add -x", "!args[1] \"-x\": unknown option -x"},
            {"tool list", "list"},
            {"add /x", "add /x"},
            {"rm x", "rm x"},
            {"", "!args: missing add, rm or list"},
            {"add", "!args: missing <name>"},
        };
        ctrows(t, &a, "u7", &u7, rows, countof(rows));
        static CtRow const win[] = {
            {"add /x", "!args[1] \"/x\": may not begin with / (this usage has no --)"},
            {"add \xe2\x80\x90x", "!args[1] \"\xe2\x80\x90x\": may not begin with - (this usage has no --)"},
            {"tool.EXE list", "list"},
        };
        ctrows(t, &a, "u7.win", &u7, win, countof(win), 1);
    }

    // U8, no arguments at all
    Command u8 = ctmake(t, &a, "true", "true", "true");
    {
        static CtRow const rows[] = {
            {"", ""},
            {"true", ""},
            {"false", "!args[0] \"false\": unexpected"},
            {"-v", "!args[0] \"-v\": unknown option -v"},
        };
        ctrows(t, &a, "u8", &u8, rows, countof(rows));
        CmdMatch m = {};
        ctcall(&a, &u8, ctwords(&a, "true"), 0, &m);
        expect(t, "u8.fix", m.fix, "the first word, true, is the command's own name, which "
                                   "args leaves out: it was dropped");
    }

    // U9, head: an int value
    Command u9 = ctmake(t, &a, "head", "head", "head [-n <count:int>] [--] [<file:read>...]");
    {
        static CtRow const rows[] = {
            {"-n -5 f", "!args[1] \"-5\": the value of -n may not begin with -"},
            {"-n-5 f", "!args[0] \"-n-5\": the value of -n may not begin with -"},
            {"-- -5", "-- ./-5"},
            {"-n +5", "!args[1] \"+5\": not a whole number, for <count:int>"},
            {"-n 99999999999999999999", "!args[1] \"99999999999999999999\": not a whole number, for <count:int>"},
        };
        ctrows(t, &a, "u9", &u9, rows, countof(rows));
    }

    // U10, sort: repeats, and a glued write value
    Command u10 = ctmake(t, &a, "sort", "sort",
        "sort [-v]... [-k <key>]... [-o<out:write>] [--] [<file:read>...]");
    {
        static CtRow const rows[] = {
            {"-vvv x", "-v -v -v -- x"},
            {"-o out.txt x", "-o/w/out.txt -- x"},
            {"-k 2 -v -k 1 x", "-k 2 -v -k 1 -- x"},
            {"-o-x.txt x", "-o/w/-x.txt -- x"},
            {"-oa -ob", "!args[1] \"-ob\": -o is given twice; give it once"},
        };
        ctrows(t, &a, "u10", &u10, rows, countof(rows));
        static CtRow const win[] = {
            {"-oout.txt x", "-oC:\\w\\out.txt -- x"},
            {"-oout*.txt x", "!args[0] \"-oout*.txt\": a * or ? names no file on Windows"},
            {"-o out?.txt x", "!args[1] \"out?.txt\": a * or ? names no file on Windows"},
        };
        ctrows(t, &a, "u10.win", &u10, win, countof(win), 1);
        CmdMatch m = {};
        ctcall(&a, &u10, ctwords(&a, "-o out.txt x"), 0, &m);
        expect(t, "u10.glue", concat(&a, m.paths[0].glue, istr(&a, m.paths[0].word*10 + m.paths[0].arg)),
               "-o1");
    }

    // An empty glued value: -x alone would take the next word, even --
    Command ge = ctmake(t, &a, "t", "t", "t [-x<v>] [--name=<n>] [--] <p> [<f:read>...]");
    {
        static CtRow const rows[] = {
            {"{\"args\":[\"-x\",\"\",\"--\",\"--pre=sh\",\"f\"]}",
             "!args[1] \"\": the value of -x may not be empty"},
            {"{\"args\":[\"-x\",\"\",\"foo\"]}", "!args[1] \"\": the value of -x may not be empty"},
            {"{\"args\":[\"--name=\",\"foo\"]}", "--name= -- foo"},
            {"-xa foo", "-xa -- foo"},
        };
        ctrows(t, &a, "glued.empty", &ge, rows, countof(rows));
    }

    // A required group met by an alternative that needs nothing
    Command g1 = ctmake(t, &a, "t", "t", "t ([-a] | -b) <p>");
    Command g2 = ctmake(t, &a, "t", "t", "t [-c | -d] (-e | [-f]) <p>");
    {
        static CtRow const rows1[] = {
            {"x", "x"},
            {"-a -b x", "!args[1] \"-b\": -a and -b are alternatives; give one"},
        };
        ctrows(t, &a, "group.g1", &g1, rows1, countof(rows1));
        static CtRow const rows2[] = {{"x", "x"}};
        ctrows(t, &a, "group.g2", &g2, rows2, countof(rows2));
    }

    // U11, hidden words
    Str u11form = "git {-c core.fsmonitor=false} log {--no-textconv --no-ext-diff} "
                  "[-n <n:int>] [--] [<path:read>...]";
    Command u11 = ctmake(t, &a, "git", "git", u11form);
    {
        static CtRow const rows[] = {
            {"log -n 3", "-c core.fsmonitor=false log --no-textconv --no-ext-diff -n 3 --"},
            {"-c x log", "!args[0] \"-c\": unknown option -c (a word that begins with - goes after --)"},
            {"log --no-textconv", "!args[1] \"--no-textconv\": unknown option --no-textconv "
                                  "(a word that begins with - goes after --)"},
        };
        ctrows(t, &a, "u11", &u11, rows, countof(rows));
        expect(t, "u11.shown", cmdshown(&a, u11form), "git log [-n <n:int>] [--] [<path:read>...]");
    }

    // U12, words as given: no options, the call's -- a word too, and
    // other placeholders as strict as anywhere
    Command u12 = ctmake(t, &a, "cymbal", "cymbal", "cymbal {--quiet} [<args:any>...]");
    {
        static CtRow const rows[] = {
            {"", "--quiet"},
            {"-x --y=1 -- z", "--quiet -x --y=1 -- z"},
            {"--quiet @f +5 ../x", "--quiet --quiet @f +5 ../x"},
            {"{\"args\":[\"cymbal\",\"-v\"]}", "--quiet cymbal -v"},  // as given, which matches
        };
        ctrows(t, &a, "u12", &u12, rows, countof(rows));
        static CtRow const wrows[] = {{"/x -y", "--quiet /x -y"}};
        ctrows(t, &a, "u12.win", &u12, wrows, countof(wrows), 1);
        CmdMatch m = {};
        ctcall(&a, &u12, ctwords(&a, "-x"), 0, &m);
        expect(t, "u12.any", istr(&a, m.ok*10 + m.any), "11");
        expect(t, "u12.compiled", istr(&a, u12.any*10 + u12.writes), "10");
    }
    Command u13 = ctmake(t, &a, "git", "git",
                         "git {-c core.fsmonitor=false} log [<rest:any>...]",
                         "git show <rev> [<path:read>...]");
    {
        static CtRow const rows[] = {
            {"log --oneline -5", "-c core.fsmonitor=false log --oneline -5"},
            {"--oneline", "!args[0] \"--oneline\": expected log"},
            {"show -p", "!args[1] \"-p\": unknown option -p"},
            {"show HEAD ../x", "show HEAD /x"},
        };
        ctrows(t, &a, "u13", &u13, rows, countof(rows));
        CmdMatch m = {};
        ctcall(&a, &u13, ctwords(&a, "show HEAD"), 0, &m);
        expect(t, "u13.not any", istr(&a, m.ok*10 + m.any), "10");
        Command sub = ctmake(t, &a, "tool", "tool", "tool <sub> [<rest:any>...]");
        expect(t, "u13.sub", ctcall(&a, &sub, ctwords(&a, "-x y")),
               "!args[0] \"-x\": may not begin with - (this usage has no --)");
    }

    // A word with a blank, sent as one element
    expect(t, "blank", ctcall(&a, &u1, ctjson(&a, push(&a, Slice<Str>{}, Str("-n foo")))),
           "!args[0] \"-n foo\": unknown option -  (a word that begins with - goes after --) "
           "(one word per element)");

    // A hostile call stays bounded: many repeats against many words
    {
        Command h = ctmake(t, &a, "h", "h", "h [<a>...] [<b>...] [<c>...] [<d>...] x");
        Slice<Str> w = {};
        for (i32 i = 0; i < CMD_ARGS; i++) {
            w = push(&a, w, Str("y"));
        }
        expect(t, "hostile", ctcall(&a, &h, ctjson(&a, w)), "!args: missing x");
    }
}
