// View model tests: events to messages, virtualization, selection, copy.

static View *testview(Arena *a)
{
    Os        *os = newos(a, 1<<12);
    iz         mb = (iz)1<<20;
    ViewCache *c  = newviewcache(a, os_reserve(os, 64*mb), 32*mb);
    return newview(a, c, os_reserve(os, 16*mb), os_reserve(os, 16*mb),
                   os_reserve(os, 16*mb));
}

static Str msgsshow(Arena *a, View *v)
{
    Buf b(a, 256);
    static char const roles[] = "UATXNKCRM";
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        putbyte(&b, (u8)roles[m->role]);
        if (!m->seq) putbyte(&b, '~');
        if (m->role == VIEW_TOOL) {
            putbyte(&b, '[');
            print(&b, m->tool->name);
            putbyte(&b, ' ');
            print(&b, m->tool->summary);
            putbyte(&b, ' ');
            print(&b, vtoolnames[m->tool->status]);
            putbyte(&b, ']');
        }
        putbyte(&b, ':');
        print(&b, m->text);
        putbyte(&b, ';');
    }
    return finish(&b);
}

static b32 apply(View *v, Arena scratch, Str line)
{
    return viewapply(v, scratch, line);
}

// Select [s, e) of one message, or across messages.
static void selset(View *v, i32 m0, i32 s, i32 m1, i32 e)
{
    v->sel = {};
    v->sel.active = 1;
    v->sel.anchor = {m0, s};
    v->sel.focus  = {m1, e};
}

// gitnext's decision: "head", "status" or "none", and "@" its wake.
static Str gitnextstr(Arena *a, GitWatch w, b32 status, b32 have, i64 busy, i64 now)
{
    GitNext n = gitnext(&w, status, have, busy, now);
    Buf     b(a, 32);
    print(&b, n.ask==GITASK_HEAD ? Str("head") : n.ask==GITASK_STATUS ? Str("status") : Str("none"));
    if (n.wake) {
        putbyte(&b, '@');
        print(&b, n.wake);
    }
    return finish(&b);
}

// layout_test's fakechart, as the GUI's hook: its code where its view
// shows it as source.
static ImgBox fakechartview(void *ctx, Measure *m, Doc *d, i32 bi, f32 width)
{
    View *v = (View *)m->chartctx;
    if (v && chartsrcon(v, m->chartmsg, &d->blocks[bi])) {
        return {};
    }
    return fakechart(ctx, m, d, bi, width);
}

static void test_view(Test *t)
{
    Arena perm = t->perm;

    // Times in hours, minutes and seconds, a zero unit left out
    {
        struct { i64 secs; Str want; } cases[] = {
            {0, "0 s"}, {45, "45 s"}, {60, "1 min"}, {567, "9 min 27 s"},
            {3600, "1 h"}, {3605, "1 h 5 s"}, {3661, "1 h 1 min 1 s"},
            {7320, "2 h 2 min"}, {90000, "25 h"},
        };
        for (auto &c : cases) {
            Arena a = perm;
            Buf   b(&a, 32);
            printsecs(&b, c.secs);
            expect(t, "printsecs", finish(&b), c.want);
        }
    }

    // A message's time: its clock today, its date otherwise, its year
    // if another; local by each time's own offset
    {
        i64 now = 1793546320000;  // 2026-11-01 15:18:40 UTC
        struct { i64 ms, off; Str want; } cases[] = {
            {now, 0, "15:18:40"},
            {now - 3600000, -5*3600, "09:18:40"},          // offsets at each
            {now - 16*3600000, 0, "Oct 31 23:18:40"},
            {1767225599000, 0, "Dec 31 2025 23:59:59"},
            {1767225600000, 0, "Jan 1 00:00:00"},
            {-1000, 0, "Dec 31 1969 23:59:59"},
        };
        for (auto &c : cases) {
            Arena a = perm;
            Buf   b(&a, 32);
            printclock(&b, c.ms, c.off, now, c.off);
            expect(t, "printclock", finish(&b), c.want);
        }
    }

    // Newlines counted eight bytes at a time agree with a byte at a time,
    // whatever bytes surround them
    {
        Arena a      = perm;
        u64   rng    = 1;
        i32   wrong  = 0;
        u8    pick[] = {'\n', 0x0b, 0x09, 0x8a, 0x00, 0xff, 'a', 0x7f};
        for (i32 n = 0; n < 4000; n++) {
            u8  buf[40];
            iz  len  = n % 41;
            i64 want = 0;
            for (iz i = 0; i < len; i++) {
                rng    = rng*0x3243f6a8885a308du + 1;
                buf[i] = pick[rng>>61];
                want  += buf[i] == '\n';
            }
            wrong += countnl({buf, len}) != want;
        }
        expect(t, "view.countnl", istr(&a, wrong), "0");
    }

    // Edits in the patch and hashline formats: summaries and diffs
    {
        Arena a     = perm;
        Str   patch = "{\"patch\":\"*** Begin Patch\\n*** Update File: a.c\\n@@ f\\n-x\\n+y\\n"
                      "*** Delete File: b.c\\n*** End Patch\"}";
        Arena tmp   = carve(&a, 1<<16);
        expect(t, "view.patch summary", toolsummary(&a, tmp, "edit", patch, "/w"), "a.c, b.c");
        expect(t, "view.windows summary", toolsummary(&a, tmp, "read",
               "{\"path\":\"C:/Users/me/w/src/a.c\"}", "C:\\Users\\me\\w"), "src/a.c");
        expect(t, "view.web_search summary", toolsummary(&a, tmp, "web_search",
               "{\"query\":\"zlib 1.3 release\"}", "/w"), "\"zlib 1.3 release\"");
        expect(t, "view.web_fetch summary", toolsummary(&a, tmp, "web_fetch",
               "{\"url\":\"https://zlib.net/\",\"offset\":10}", "/w"), "https://zlib.net/");
        expect(t, "view.todo changes summary", toolsummary(&a, tmp, "todo_write",
               "{\"done\":[\"Read it\",\"Fix it\"],\"start\":\"Test it\",\"add\":\"Ship\","
               "\"remove\":\"[\\\"Old\\\"]\"}", "/w"),
               "done 2 items; start Test it; add Ship; remove Old");
        expect(t, "view.patch diff", tooldiff(&a, "edit", patch, "ok"),
               "```diff\n--- a.c\n+++ a.c\n@@ f\n-x\n+y\n--- b.c\n+++ /dev/null\n```\n");
        Str lines = "{\"path\":\"a.c\",\"tag\":\"AB12\",\"edits\":[{\"op\":\"replace\",\"line\":2,"
                    "\"end\":3,\"text\":\"z\\n\"},{\"op\":\"insert\",\"line\":0,\"text\":\"t\"},"
                    "{\"op\":\"delete\",\"line\":9}]}";
        expect(t, "view.hashline diff", tooldiff(&a, "edit", lines, "ok"),
               "```diff\n--- a.c\n+++ a.c\n@@ replace lines 2-3 @@\n+z\n@@ insert after line 0 @@\n"
               "+t\n@@ delete lines 9 @@\n```\n");

        // replace_all: the first place, then how many more there were
        Str all = "{\"path\":\"f.lua\",\"old_string\":\"\\n\",\"new_string\":\"\\nT = {}\\n\","
                  "\"replace_all\":true}";
        expect(t, "view.replace_all diff", tooldiff(&a, "edit", all,
               "Edited f.lua: replaced 600 matches, the first at line 1."),
               "```diff\n--- f.lua\n+++ f.lua\n@@ -1,1 +1,2 @@\n-\n+\n+T = {}\n"
               "\\ the same change in 599 more places\n```\n");
        expect(t, "view.replace_all two", tooldiff(&a, "edit", all,
               "Edited f.lua: replaced 2 matches, the first at line 7."),
               "```diff\n--- f.lua\n+++ f.lua\n@@ -7,1 +7,2 @@\n-\n+\n+T = {}\n"
               "\\ the same change in 1 more place\n```\n");
        expect(t, "view.replace one", tooldiff(&a, "edit", all,
               "Edited f.lua: replaced 1 match at line 3 (matched ignoring indentation)."),
               "```diff\n--- f.lua\n+++ f.lua\n@@ -3,1 +3,2 @@\n-\n+\n+T = {}\n```\n");
    }

    // The file a tool row is about, which its path links to (toolfileref),
    // from the arguments and results the tools take and give
    {
        Arena a = perm;
        struct {
            Str name;
            Str args;
            Str result;
            Str want;  // "path:line0-line1", or "-" for no file
        } cases[] = {
            {"read", R"({"path":"src/a.c"})", "", "src/a.c:0-0"},
            {"read", R"({"path":"src/a.c","offset":20,"limit":5})", "", "src/a.c:20-24"},
            {"read", R"({"path":"src/a.c","offset":20})", "", "src/a.c:20-20"},
            {"read", R"({"path":"src/a.c","limit":5})", "", "src/a.c:0-0"},
            {"read", R"({"path":"/abs/a.c","offset":"7","limit":"2"})", "", "/abs/a.c:7-8"},
            {"read", R"({"path":"a.c","offset":0,"limit":3})", "", "a.c:0-0"},
            {"read", R"({"path":"a.c","offset":99999999})", "", "a.c:0-0"},
            {"read", R"({"path":"a.c","offset":5,"limit":99999999})", "", "a.c:5-2004"},
            {"read", R"({"path":"a.c","offset":5,"limit":5000})", "", "a.c:5-2004"},
            {"read", R"({"path":"a.c","offset":9999999,"limit":5})", "", "a.c:9999999-10000000"},
            {"read", R"({"path":"a.c","offset":9223372036854775807,"limit":2})", "", "a.c:0-0"},
            {"read", R"({"path":"a.c","offset":"9223372036854775807","limit":2})", "", "a.c:0-0"},
            {"read", R"({"path":"src"})", "Directory src (2 entries):\na.c\nb.c\n", "-"},
            {"read", R"({"path":"src"})", "     1\tDirectory ", "src:0-0"},
            {"write", R"({"path":"n.txt","content":"a\nb\n"})", "Created n.txt", "n.txt:0-0"},
            {"edit", R"({"path":"f.lua","old_string":"x\ny","new_string":"a\nb\nc"})",
             "Edited f.lua: replaced 1 match at line 12.", "f.lua:12-14"},
            {"edit", R"({"path":"f.lua","old_string":"x","new_string":"a\nb\n"})",
             "Edited f.lua: replaced 3 matches, the first at line 7.", "f.lua:7-8"},
            {"edit", R"({"path":"f.lua","old_string":"x","new_string":""})",
             "Edited f.lua: replaced 1 match at line 4 (matched ignoring indentation).",
             "f.lua:4-4"},
            {"edit", R"({"path":"line 9.lua","old_string":"x","new_string":"y"})",
             "Edited line 9.lua: replaced 1 match at line 2, approximately.", "line 9.lua:2-2"},
            {"edit", R"({"path":"f.lua","old_string":"x","new_string":"y"})", "", "f.lua:0-0"},
            {"edit", R"({"path":"a.c","tag":"AB12","edits":[{"op":"replace","line":9,"end":9,)"
                     R"("text":"q\n"},{"op":"replace","line":2,"end":3,"text":"z\nw\nv\n"}]})",
             "", "a.c:2-4"},
            {"edit", R"({"path":"a.c","tag":"AB12","edits":[{"op":"insert","line":0,"text":"t\nu"}]})",
             "", "a.c:1-2"},
            {"edit", R"({"path":"a.c","tag":"AB12","edits":[{"op":"delete","line":5,"end":8}]})",
             "", "a.c:5-5"},
            {"edit", R"({"path":"a.c","tag":"AB12","edits":"[{\"op\":\"replace\",\"line\":\"6\",)"
                     R"(\"text\":\"k\"}]"})", "", "a.c:6-6"},
            {"edit", R"({"path":"a.c","tag":"AB12","edits":{"op":"replace","line":3,"text":"k"}})",
             "", "a.c:3-3"},
            {"edit", R"({"patch":"*** Begin Patch\n*** Update File: a.c\n@@ f\n-x\n+y\n)"
                     R"(*** End Patch"})", "", "a.c:0-0"},
            {"edit", R"({"patch":"*** Begin Patch\n*** Update File: a.c\n*** Move to: b.c\n)"
                     R"(@@ f\n-x\n+y\n*** End Patch"})", "", "b.c:0-0"},
            {"edit", R"({"patch":"*** Begin Patch\n*** Update File: a.c\n@@ f\n-x\n+y\n)"
                     R"(*** Delete File: b.c\n*** End Patch"})", "", "-"},
            {"edit", R"({"patch":"not a patch"})", "", "-"},
            {"edit", R"({"path":"a.c","patch":"*** Begin Patch\n*** Update File: b.c\n@@ f\n)"
                     R"(-x\n+y\n*** End Patch"})", "", "b.c:0-0"},
            {"edit", R"({"path":"a.c","patch":"*** Begin Patch\n*** Delete File: old.c\n)"
                     R"(*** End Patch"})", "", "-"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"insert","line":9223372036854775807,)"
                     R"("text":"x"},{"op":"replace","line":9223372036854775806,"text":"y\nz"}]})",
             "", "a.c:0-0"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"insert_after","line":4,"text":"x\n"}]})",
             "", "a.c:5-5"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":" Append","line":0,"text":"x"}]})",
             "", "a.c:1-1"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"Remove","line":6,"end":9}]})",
             "", "a.c:6-6"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"insert","line":3,"text":"x"},)"
                     R"({"op":"replace","line":3,"end":3,"text":"y"}]})", "", "a.c:3-3"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"replace","line":3,"text":"y"},)"
                     R"({"op":"insert","line":2,"text":"x"}]})", "", "a.c:3-3"},
            {"edit", R"({"path":"a.c","tag":"T","edits":[{"op":"bogus","line":1,"text":"y"},)"
                     R"({"op":"delete","line":7}]})", "", "a.c:7-7"},
            {"write", "{\"path\":\"n.txt\",\"content\":\"a\nb\"}", "", "n.txt:0-0"},
            {"write", R"("{\"path\":\"n.txt\",\"content\":\"a\"}")", "", "n.txt:0-0"},
            {"shell", R"({"command":"cat a.c"})", "", "-"},
            {"grep", R"({"pattern":"x","path":"src"})", "", "-"},
            {"read", R"({"offset":3})", "", "-"},
            {"read", "not json", "", "-"},
        };
        for (i32 i = 0; i < countof(cases); i++) {
            Arena   s = a;
            FileRef r = toolfileref(&s, cases[i].name, cases[i].args, cases[i].result);
            Buf     b(&s, 128);
            if (r.kind != FREF_PATH) {
                print(&b, "-");
            } else {
                print(&b, r.path);
                putbyte(&b, ':');
                print(&b, (i64)r.line0);
                putbyte(&b, '-');
                print(&b, (i64)r.line1);
            }
            Buf n(&s, 32);
            print(&n, "view.toolfileref ");
            print(&n, (i64)i);
            expect(t, finish(&n), finish(&b), cases[i].want);
        }
    }

    // A turn: deltas grow provisional messages, which the committed
    // record replaces, reclaiming their text
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        expect(t, "view.busy", istr(&a, v->busy), "1");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"think","text":"hm"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"Hel"})");
        byte *grow = v->text.beg;
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"lo"})");
        expect(t, "view.inplace", istr(&a, v->text.beg - grow), "2");
        expect(t, "view.streaming", msgsshow(&a, v), "U:hi;T~:hm;A~:Hello;");
        byte *prov = v->provtext;
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"think","text":"hm"},{"t":"text","text":"Hello"},)"
                    R"({"t":"call","id":"c1","name":"read","args":"{\"path\":\"x\"}"}]})");
        expect(t, "view.committed", msgsshow(&a, v),
               "U:hi;T:hm;A:Hello;X[read x called]:;");
        // The committed texts take the provisional ones' place
        expect(t, "view.reclaimed", istr(&a, v->text.beg - prov), "7");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "view.idle", istr(&a, v->busy), "0");
        b32 changed = apply(v, a, R"({"ts":0,"ev":"hello","proto":0})");
        expect(t, "view.unchanged", istr(&a, changed), "0");
        changed = apply(v, a, "not json");
        expect(t, "view.garbage", istr(&a, changed), "0");
    }

    // A note arriving mid-stream goes ahead of it, where it stays once
    // the commit replaces the provisional messages, so the stream goes
    // on in one message
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"ab"})");
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"note","level":"info","text":"retrying"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"cd"})");
        expect(t, "view.midnote", msgsshow(&a, v), "N:retrying;A~:abcd;");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"assistant","turn":1,)"
                    R"("blocks":[{"t":"text","text":"abcd"}]})");
        expect(t, "view.midnotekept", msgsshow(&a, v), "N:retrying;A:abcd;");
    }

    // Likewise a mode change in the middle of reasoning, a selection in
    // the stream moving with it
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"q"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"think","text":"hm, "})");
        selset(v, 1, 0, 1, 2);
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"mode","mode":"plan","by":"user"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"think","text":"so"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"ok"})");
        expect(t, "view.midmode", msgsshow(&a, v), "U:q;M:the agent changes nothing but its plan;T~:hm, so;A~:ok;");
        Range r = selrange(&v->sel);
        expect(t, "view.midmodesel", istr(&a, r.beg.msg*100 + r.end.msg), "202");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,)"
                    R"("blocks":[{"t":"think","text":"hm, so"},{"t":"text","text":"ok"}]})");
        expect(t, "view.midmodekept", msgsshow(&a, v), "U:q;M:the agent changes nothing but its plan;T:hm, so;A:ok;");
    }

    // An interrupted turn drops its provisional text, and a selection
    // in it is clamped to what remains
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"q"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"partial"})");
        selset(v, 0, 0, 1, 7);
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn.end","turn":1,"why":"cancel"})");
        expect(t, "view.dropped", msgsshow(&a, v), "U:q;N:Cancelled.;");
        // The cancel's note took the dropped message's place
        Range r = selrange(&v->sel);
        expect(t, "view.clamped", istr(&a, r.end.msg*100 + r.end.off), "107");
    }

    // Tops: prefix sums of heights (estimated until measured) plus the
    // per-message extra and gap, searched by binary search
    {
        Arena a = perm;
        View *v = testview(&a);
        v->extra = 10;
        v->gap   = 5;
        addmsg(v, VIEW_USER, "short");                 // 1 line
        addmsg(v, VIEW_ASSISTANT, "x\ny\nz");          // 3 lines
        addmsg(v, VIEW_ASSISTANT, "0123456789abcde");  // 2 lines at 10/line
        f64 total = viewtops(v, 100, 10, 20);
        Buf b(&a, 64);
        for (iz i = 0; i < v->msgs.len; i++) {
            print(&b, (i64)v->msgs[i].top);
            putbyte(&b, ' ');
        }
        print(&b, (i64)total);
        expect(t, "view.tops", finish(&b), "0 35 110 160");
        expect(t, "view.find0", istr(&a, viewfind(v, 0)), "0");
        expect(t, "view.find34", istr(&a, viewfind(v, 34)), "0");
        expect(t, "view.find35", istr(&a, viewfind(v, 35)), "1");
        expect(t, "view.findend", istr(&a, viewfind(v, 1e9)), "2");
        expect(t, "view.findneg", istr(&a, viewfind(v, -5)), "0");
    }

    // Measured heights replace estimates once laid out
    {
        Arena   a = perm;
        View   *v = testview(&a);
        Measure m = fixedmeasure();
        addmsg(v, VIEW_ASSISTANT, "# Big\n\ntext");
        viewtops(v, 200, 10, 20);
        f32 est = v->msgs[0].h;
        msglayout(v, 0, &m, 200, 1);
        f64 total = viewtops(v, 200, 10, 20);
        expect(t, "view.estimate", istr(&a, (i64)est), "60");
        expect(t, "view.measured", istr(&a, (i64)total), "72");
    }

    // Words, blocks, and extending by units
    {
        Arena a = perm;
        View *v = testview(&a);
        addmsg(v, VIEW_ASSISTANT, "alpha beta_2 γδ.\n\nsecond para");
        Range w = wordat(v, {0, 8});
        expect(t, "view.word", istr(&a, w.beg.off*100 + w.end.off), "612");
        w = wordat(v, {0, 13});  // inside "γδ"
        expect(t, "view.wordutf8", istr(&a, w.beg.off*100 + w.end.off), "1317");
        w = wordat(v, {0, 5});   // the space
        expect(t, "view.wordspace", istr(&a, w.beg.off*100 + w.end.off), "506");
        selbegin(v, {0, 8}, SEL_WORD);
        selextend(v, {0, 1});
        Range r = selrange(&v->sel);
        expect(t, "view.wordback", istr(&a, r.beg.off*100 + r.end.off), "12");
        selextend(v, {0, 20});
        r = selrange(&v->sel);
        expect(t, "view.wordfwd", istr(&a, r.beg.off*100 + r.end.off), "626");
        selbegin(v, {0, 22}, SEL_BLOCK);
        r = selrange(&v->sel);
        expect(t, "view.block", istr(&a, r.beg.off*100 + r.end.off), "2031");
        selall(v);
        r = selrange(&v->sel);
        expect(t, "view.all", istr(&a, r.end.msg*100 + r.end.off), "31");
    }

    // Math: a formula is one word, and copies as its TeX, delimiters
    // and all; a display one as its own paragraph
    {
        Arena a = perm;
        View *v = testview(&a);
        Str   md = "Let $x^2$ be.\n\n$$\\frac ab$$\n";
        addmsg(v, VIEW_ASSISTANT, md);
        Range w = wordat(v, {0, 6});
        expect(t, "view.mathword", istr(&a, w.beg.off*100 + w.end.off), "409");
        w = wordat(v, {0, 9});  // its right half's hit
        expect(t, "view.mathwordend", istr(&a, w.beg.off*100 + w.end.off), "409");
        w = wordat(v, {0, 1});
        expect(t, "view.mathnotword", istr(&a, w.beg.off*100 + w.end.off), "3");
        selset(v, 0, 0, 0, (i32)md.len);
        expect(t, "view.mathcopy", copysel(v, &a, COPY_TEXT), "Let $x^2$ be.\n\n$$\\frac ab$$");
        selset(v, 0, 5, 0, 7);
        expect(t, "view.mathcopypart", copysel(v, &a, COPY_TEXT), "$x^2$");
        Piece *pc = mathat(msgdoc(v, 0), 16);
        expect(t, "view.mathat", pc ? pc->text : Str("none"), "$$\\frac ab$$");
        expect(t, "view.mathatnone", istr(&a, !mathat(msgdoc(v, 0), 1)), "1");
        pc = mathat(msgdoc(v, 0), 9);
        expect(t, "view.mathatend", pc ? pc->text : Str("none"), "$x^2$");
    }

    // Copy as text: piece texts, code byte-exact, list markers, table
    // cells by tabs, and messages and blocks by blank lines
    {
        Arena a = perm;
        View *v = testview(&a);
        Str   md =
            "Some **bold** &amp; text\nwrapped.\n\n"
            "- one\n- two\n\n"
            "```c\nint\tx;  \n```\n\n"
            "| a | b |\n|---|---|\n| 1 | 2 |\n";
        addmsg(v, VIEW_ASSISTANT, md);
        addmsg(v, VIEW_USER, "user line 1\nline 2");
        selset(v, 0, 0, 1, 6);
        expect(t, "view.copytext", copysel(v, &a, COPY_TEXT),
               "Some bold & text\nwrapped.\n\n- one\n- two\n\nint\tx;  \n\n"
               "a\tb\n1\t2\n\nuser l");

        // Partial: from inside "bold" to inside "wrapped"
        selset(v, 0, 8, 0, 29);
        expect(t, "view.copypart", copysel(v, &a, COPY_TEXT), "old & text\nwrap");

        // Only the code: byte-exact, tab and trailing spaces
        i32 c0 = (i32)find(md, "int");
        selset(v, 0, c0, 0, c0+10);
        expect(t, "view.copycode", copysel(v, &a, COPY_TEXT), "int\tx;  \n");

        // Reversed selections copy the same
        selset(v, 0, c0+10, 0, c0);
        expect(t, "view.copyrev", copysel(v, &a, COPY_TEXT), "int\tx;  \n");

        // Empty
        selset(v, 0, 3, 0, 3);
        expect(t, "view.copyempty", copysel(v, &a, COPY_TEXT), "");

        // A selection to the end of a message whose text then gets shorter,
        // as a running command's output tail can, copies what is there
        selset(v, 1, 5, 1, 18);
        settext(v, &v->msgs[1], "short", 0);
        expect(t, "view.copyshrunk", copysel(v, &a, COPY_MARKDOWN), "");
        selset(v, 0, 0, 1, 18);
        expect(t, "view.copyshrunk2", istr(&a, endswith(copysel(v, &a, COPY_MARKDOWN),
                                                        "\n\nshort")), "1");
    }

    // A list item's marker, never drawn selected, is copied only with
    // more than the item: a double click on its first word, or the item
    // whole, copies the text alone
    {
        Arena a  = perm;
        View *v  = testview(&a);
        Str   md = "1. `3cd8ebe` \xe2\x80\x94 **out-of-bounds write**\n2. `392cd0c` next\n";
        addmsg(v, VIEW_ASSISTANT, md);
        addmsg(v, VIEW_USER, "after");
        i32 w = (i32)find(md, "3cd8ebe");
        selset(v, 0, w, 0, w+7);
        expect(t, "view.copyitemword", copysel(v, &a, COPY_TEXT), "3cd8ebe");
        i32 n = (i32)find(md, "write")+5;
        selset(v, 0, w, 0, n);
        expect(t, "view.copyitemwhole", copysel(v, &a, COPY_TEXT),
               "3cd8ebe \xe2\x80\x94 out-of-bounds write");
        selset(v, 0, w, 0, (i32)find(md, "next"));
        expect(t, "view.copyitems", copysel(v, &a, COPY_TEXT),
               "1. 3cd8ebe \xe2\x80\x94 out-of-bounds write\n2. 392cd0c ");
        i32 x = (i32)find(md, "392cd0c");
        selset(v, 0, x, 1, 3);
        expect(t, "view.copyitemmsgs", copysel(v, &a, COPY_TEXT), "2. 392cd0c next\n\naft");
    }

    // Copy as markdown: the source within a block, whole blocks' lines
    // (fences included) across blocks
    {
        Arena a  = perm;
        View *v  = testview(&a);
        Str   md = "# Head\n\nSome **bold** text.\n\n```sh\necho hi\n```\n\n> quoted\n";
        addmsg(v, VIEW_ASSISTANT, md);
        i32 b0 = (i32)find(md, "**bold");
        selset(v, 0, b0, 0, b0+8);
        expect(t, "view.mdinner", copysel(v, &a, COPY_MARKDOWN), "**bold**");
        i32 s = (i32)find(md, "bold");
        i32 e = (i32)find(md, "hi");
        selset(v, 0, s, 0, e);
        expect(t, "view.mdspan", copysel(v, &a, COPY_MARKDOWN),
               "Some **bold** text.\n\n```sh\necho hi\n```");
        selset(v, 0, 3, 0, (i32)find(md, "quoted")+3);
        expect(t, "view.mdall", copysel(v, &a, COPY_MARKDOWN),
               "# Head\n\nSome **bold** text.\n\n```sh\necho hi\n```\n\n> quoted");
    }

    // Tool rows: arguments streaming, the committed calls, a running
    // command's output, its end with the output file, and an edit's diff
    {
        Arena a = perm;
        View *v = testview(&a);
        v->dir  = "/st/sessions/s";
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m","endpoint":"e"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":1000,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":1000,"ev":"attempt","turn":1,"n":1})");
        apply(v, a, R"({"sid":"s","ts":1100,"ev":"delta","turn":1,"attempt":1,"block":0,"kind":"args","id":"c1","name":"shell","text":"{\"com"})");
        expect(t, "view.argsprov", msgsshow(&a, v), "U:go;X~[shell  streaming]:;");
        expect(t, "view.lastdata", istr(&a, v->lastdata), "1100");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c1","name":"shell","args":"{\"command\":\"make test\\nmore\"}"},)"
                    R"({"t":"call","id":"c2","name":"edit","args":"{\"path\":\"a.c\",\"old_string\":\"x\\ny\",\"new_string\":\"z\"}"}]})");
        expect(t, "view.calls", msgsshow(&a, v),
               "U:go;X[shell make test\xe2\x80\xa6 called]:make test\nmore\n;X[edit a.c called]:;");
        b32 stale = apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":0,"kind":"text","text":"late"})");
        expect(t, "view.staledelta", istr(&a, stale), "0");
        apply(v, a, R"({"sid":"s","seq":6,"ts":2000,"ev":"tool.start","call":"c1","name":"shell","args":"{}","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","ts":2500,"ev":"tool.out","call":"c1","tail":"line 1\n","bytes":7})");
        expect(t, "view.running", msgsshow(&a, v),
               "U:go;X[shell make test\xe2\x80\xa6 running]:make test\nmore\nline 1\n;X[edit a.c called]:;");
        apply(v, a, R"({"sid":"s","seq":7,"ts":3200,"ev":"tool.end","call":"c1","status":"ok","exit":0,"text":"ok\n","spill":"out/c1.log","bytes":3,"ms":1200})");
        ViewTool *sh = v->msgs[1].tool;
        expect(t, "view.shellend", v->msgs[1].text, "make test\nmore\nok\n");  // the Output action has the file
        expect(t, "view.spill", sh->spill, "out/c1.log");
        // The command shows as a code block, its copy button's text the
        // command whole, over the output's lines
        Doc *sd = msgdoc(v, 1);
        Buf  sb(&a, 64);
        for (iz i = 0; i < sd->blocks.len; i++) {
            print(&sb, sd->blocks[i].type==DOC_CODE ? Str("code;") : Str("plain;"));
        }
        expect(t, "view.shelldoc", finish(&sb), "code;plain;plain;");
        expect(t, "view.shellcopy", copyblock(v, &a, 1, 0), "make test\nmore");
        selset(v, 1, 0, 1, (i32)v->msgs[1].text.len);
        expect(t, "view.shellsel", copysel(v, &a, COPY_TEXT), "make test\nmore\nok");
        v->sel.active = 0;
        expect(t, "view.shellexit", istr(&a, sh->hasexit*10000 + sh->exit*1000 + sh->ms), "11200");
        b32 late = apply(v, a, R"({"sid":"s","ts":0,"ev":"tool.out","call":"c1","tail":"late","bytes":9})");
        expect(t, "view.lateout", istr(&a, late), "0");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"tool.start","call":"c2","name":"edit","args":"{}","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":9,"ts":0,"ev":"tool.end","call":"c2","status":"ok","text":"Edited a.c: replaced 1 match at line 12.","ms":5})");
        expect(t, "view.diff", v->msgs[2].text,
               "```diff\n--- a.c\n+++ a.c\n@@ -12,2 +12,1 @@\n-x\n-y\n+z\n```\n");
        expect(t, "view.diffmd", istr(&a, v->msgs[2].md*10 + v->msgs[2].collapsed), "10");
        FileRef *ef = &v->msgs[2].tool->file;
        expect(t, "view.editfile", concat(&a, ef->path, concat(&a, ":", istr(&a, ef->line0*100 +
               ef->line1))), "a.c:1212");
        expect(t, "view.shellfile", istr(&a, v->msgs[1].tool->file.kind), istr(&a, FREF_BAD));
        apply(v, a, R"({"sid":"s","seq":10,"ts":0,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "view.done", istr(&a, v->busy*10 + v->state), "0");
    }

    // Asks: a card while pending, with room for its buttons, resolved
    // by the answer; the call's row waits meanwhile
    {
        Arena a = perm;
        View *v = testview(&a);
        v->foot = 30;
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c3","name":"write","args":"{\"path\":\"../y\",\"content\":\"a\\nb\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"ask","req":"c3/ask","call":"c3","kind":"path",)"
                    R"("tool":"write","path":"/x/y","detail":"outside","hint":"/w/y","deadline":30000,"dflt":"deny"})");
        expect(t, "view.ask", msgsshow(&a, v),
               "X[write ../y asking]:;K:outside\nNearest path inside the workspace: /w/y;");
        expect(t, "view.asks", istr(&a, v->asks), "1");
        expect(t, "view.askfoot", istr(&a, (i64)msgfoot(v, &v->msgs[1])), "30");
        v->readonly = 1;
        expect(t, "view.askro", istr(&a, (i64)msgfoot(v, &v->msgs[1])), "0");
        v->readonly = 0;
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"answer","req":"c3/ask","decision":"deny","by":"timeout","note":"n"})");
        ViewTool *k = v->msgs[1].tool;
        expect(t, "view.answer", istr(&a, v->asks*100 + k->answer*10 + (k->by=="timeout")), "21");
        expect(t, "view.answered", istr(&a, (i64)msgfoot(v, &v->msgs[1])), "0");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.start","call":"c3","name":"write","args":"{}","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"c3","status":"denied","text":"Denied.","ms":30001})");
        expect(t, "view.denied", msgsshow(&a, v),
               "X[write ../y denied]:Denied.;K:outside\nNearest path inside the workspace: /w/y;");
        expect(t, "view.deniedopen", istr(&a, v->msgs[0].collapsed), "0");
    }

    // Deny with note: the user's note stays in the ask's text, once
    // however often the answer comes, and in the export (#121)
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c3","name":"write","args":"{\"path\":\"../y\",\"content\":\"a\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"ask","req":"c3/ask","call":"c3","kind":"path",)"
                    R"("tool":"write","path":"/x/y","detail":"outside","deadline":30000,"dflt":"deny"})");
        Str ans = R"({"sid":"s","seq":3,"ts":0,"ev":"answer","req":"c3/ask","decision":"deny",)"
                  R"("by":"user","note":"write it in /w instead"})";
        apply(v, a, ans);
        apply(v, a, ans);
        expect(t, "view.denynote", v->msgs[1].text, "outside\n\nInstead: write it in /w instead");
        Buf ex(&a, 4096);
        viewexport(&ex, v, "s", 0, 1, 0);
        expect(t, "view.denynote export",
               istr(&a, find(finish(&ex), "(denied), instead: write it in /w instead\n")>=0), "1");
    }

    // A plugin tool's request for the agent, asked about after its call
    // started: the row asks, then runs on once answered, either way
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"p1","name":"ag_write","args":"{}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.start","call":"p1","name":"ag_write",)"
                    R"("args":"{}"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"ask","req":"p1/agent.1","call":"p1",)"
                    R"("kind":"path","tool":"ag_write","use":"write","plugin":"ag","path":"/o/a",)"
                    R"("detail":"the plugin ag's write of /o/a is outside","deadline":30000,)"
                    R"("dflt":"deny"})");
        ViewTool *p = v->msgs[0].tool;
        expect(t, "view.agentasks", Str(vtoolnames[p->status]), vtoolnames[VTOOL_ASKING]);
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"answer","req":"p1/agent.1",)"
                    R"("decision":"deny","by":"user"})");
        expect(t, "view.agentruns", Str(vtoolnames[p->status]), vtoolnames[VTOOL_RUNNING]);
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"p1","status":"ok",)"
                    R"("text":"error -4","ms":3})");
        expect(t, "view.agentends", Str(vtoolnames[p->status]), vtoolnames[VTOOL_OK]);
    }

    // A command tool's call ([command]): its ask says what it would do
    // with the path; its tool.start's argv makes the row a shell row,
    // its command the program's base name and the words, and a link to
    // the first path it writes, else one it reads other than the cwd
    {
        Arena a = perm;
        View *v = testview(&a);
        v->foldshell = 1;
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"d1","name":"rg","args":"{\"args\":[\"-n\",\"x y\",\"../o\"]}"}]})");
        expect(t, "view.cmdcall", istr(&a, v->msgs[0].tool->direct), "0");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"ask","req":"d1/ask","call":"d1","kind":"path",)"
                    R"("tool":"rg","use":"read","path":"/o","detail":"outside\nIt would run: rg -n 'x y' /o",)"
                    R"("deadline":30000,"dflt":"deny"})");
        ViewTool *k = v->msgs[1].tool;
        expect(t, "view.cmdask", concat(&a, k->tool, concat(&a, " ", k->use)), "rg read");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"answer","req":"d1/ask","decision":"allow","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.start","call":"d1","name":"rg",)"
                    R"("args":"{\"args\":[\"-n\",\"x y\",\"../o\"]}","cwd":"/w",)"
                    R"("argv":["/usr/bin/rg","--no-config","-n","--","x y","/o","."],)"
                    R"("paths":[{"path":"/w","use":"read"},{"path":"/o","use":"read"}]})");
        ViewTool *d = v->msgs[0].tool;
        expect(t, "view.cmddirect", istr(&a, d->direct*10 + v->msgs[0].collapsed), "11");
        expect(t, "view.cmdline", d->cmd, "rg --no-config -n -- 'x y' /o .");
        expect(t, "view.cmdsummary", d->summary, d->cmd);
        expect(t, "view.cmdfile", d->file.path, "/o");
        expect(t, "view.cmdrunning", v->msgs[0].text, "rg --no-config -n -- 'x y' /o .\n");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"d1","status":"error","exit":1,"text":"","ms":3})");
        // Shell output folded, as a shell row's is, failed or not
        expect(t, "view.cmdend", istr(&a, v->msgs[0].collapsed), "1");
        Doc *dd = msgdoc(v, 0);
        expect(t, "view.cmddoc", istr(&a, dd->blocks.len && dd->blocks[0].type==DOC_CODE), "1");

        // A write path wins over the reads before it
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"d2","name":"ctags","args":"{}"}]})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"tool.start","call":"d2","name":"ctags","args":"{}",)"
                    R"("cwd":"/w","argv":["/bin/ctags","-R","-f","/w/tags","src"],)"
                    R"("paths":[{"path":"/w/src","use":"read"},{"path":"/w/tags","use":"write"}]})");
        ViewTool *w = v->msgs[2].tool;
        expect(t, "view.cmdwrite", w->file.path, "/w/tags");
        expect(t, "view.cmdshellish", istr(&a, toolshellish(w)), "1");
    }

    // The agent's questions: no text while they wait, the form's height
    // below, read-only too; answered, the questions with the answers
    {
        Arena a = perm;
        View *v = testview(&a);
        v->foot = 30;
        apply(v, a, R"j({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)j"
                    R"j({"t":"call","id":"c4","name":"ask_user","args":"{\"questions\":[{\"header\":\"DB\"},{\"header\":\"Feat\"}]}"}]})j");
        apply(v, a, R"j({"sid":"s","seq":2,"ts":0,"ev":"ask","req":"c4/ask","call":"c4","kind":"question",)j"
                    R"j("tool":"ask_user","detail":"d","deadline":0,"dflt":"deny","questions":[)j"
                    R"j({"question":"Which?","header":"DB","options":[{"label":"Pg","description":"",)j"
                    R"j("recommended":true},{"label":"Lite","description":"A file"}]},)j"
                    R"j({"question":"And?","header":"Feat","multi_select":true,"options":[)j"
                    R"j({"label":"A","description":""},{"label":"B","description":""}]}]})j");
        ViewMsg  *m = &v->msgs[1];
        ViewTool *k = m->tool;
        expect(t, "view.question", msgsshow(&a, v), "X[ask_user 2 questions: DB, Feat asking]:;K:;");
        expect(t, "view.qparsed", istr(&a, k->qs.len*100 + k->qs[0].opts[0].rec*10 +
                                           k->qs[1].multi), "211");
        expect(t, "view.qguess", istr(&a, (i64)msgfoot(v, m)), "300");
        k->formh = 123;
        expect(t, "view.qfoot", istr(&a, (i64)msgfoot(v, m)), "123");
        v->readonly = 1;
        expect(t, "view.qfootro", istr(&a, (i64)msgfoot(v, m)), "123");
        v->readonly = 0;
        expect(t, "view.qheadline", askheadline(&a, k), "Questions for you: DB, Feat");
        apply(v, a, R"j({"sid":"s","seq":3,"ts":0,"ev":"ask.deadline","req":"c4/ask","deadline":90000})j");
        expect(t, "view.qdeadline", istr(&a, k->deadline), "90000");
        expect(t, "view.qtoast", toastaskbody(&a, k, {}, 1, 30000),
               "Questions for you: DB, Feat\nSkipped in 60 s unless answered");
        apply(v, a, R"j({"sid":"s","seq":4,"ts":0,"ev":"answer","req":"c4/ask","decision":"allow",)j"
                    R"j("by":"user","note":"n","answers":[{"pick":[1]},{"pick":[0],"text":"C"}]})j");
        apply(v, a, R"j({"sid":"s","seq":5,"ts":0,"ev":"ask.deadline","req":"c4/ask","deadline":0})j");
        expect(t, "view.qdeadline answered", istr(&a, k->deadline), "90000");
        expect(t, "view.qanswered", m->text,
               "DB: Which?\n  \xe2\x86\x92 Lite\nFeat: And?\n  \xe2\x86\x92 A, \xe2\x80\x9c"
               "C\xe2\x80\x9d\n\nNote: n");
        expect(t, "view.qnofoot", istr(&a, (i64)msgfoot(v, m)), "0");
    }

    // Toasts: what asks and turn ends mark, and what they say
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":5,"ev":"session","cwd":"/w/proj/"})");
        expect(t, "toast.folder", toasttitle(&a, v, {}), "proj");
        expect(t, "toast.listed", toasttitle(&a, v, "Listed"), "Listed");
        v->nofolder = 1;
        expect(t, "toast.app", toasttitle(&a, v, {}), "Prospero");
        apply(v, a, R"({"sid":"s","seq":2,"ts":6,"ev":"user","text":"go","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":7,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":8,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c1","name":"write","args":"{\"path\":\"/x/y\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":1000,"ev":"ask","req":"c1/ask","call":"c1","kind":"path",)"
                    R"("tool":"write","path":"/x/y","detail":"outside","deadline":31000,"dflt":"deny"})");
        expect(t, "toast.askmark", istr(&a, v->askseq*10000 + v->askts), "51000");
        ViewTool *k = v->msgs[v->askmsg].tool;
        expect(t, "toast.askbody", toastaskbody(&a, k, {}, 1, 1500),
               "Allow write /x/y?\nDenied in 30 s unless allowed");
        expect(t, "toast.askwho", toastaskbody(&a, k, "helper", 1, 40000),
               "helper: Allow write /x/y?\nDenied in 0 s unless allowed");
        expect(t, "toast.asks", toastaskbody(&a, k, {}, 3, 0),
               "3 requests wait for your answer");
        apply(v, a, R"({"sid":"s","seq":6,"ts":1100,"ev":"answer","req":"c1/ask","decision":"allow","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":1200,"ev":"assistant","turn":1,"attempt":2,"blocks":[)"
                    R"({"t":"text","text":"\n  All written.\nMore here."}]})");
        apply(v, a, R"({"sid":"s","seq":8,"ts":1300,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "toast.endmark", istr(&a, v->endseq*10 + v->endwhy), "8" "1");
        expect(t, "toast.done", toastdonebody(&a, v), "All written.\xe2\x80\xa6");

        apply(v, a, R"({"sid":"s","seq":9,"ts":1400,"ev":"user","text":"again","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":10,"ts":1500,"ev":"turn","n":2})");
        apply(v, a, R"({"sid":"s","seq":11,"ts":1600,"ev":"turn.end","turn":2,"why":"done","tasks":2})");
        expect(t, "toast.silent", toastdonebody(&a, v), "Finished");
        expect(t, "toast.owed", istr(&a, v->endtasks), "2");
        apply(v, a, R"({"sid":"s","seq":12,"ts":1700,"ev":"turn","n":3})");
        apply(v, a, R"({"sid":"s","seq":13,"ts":1800,"ev":"turn.end","turn":3,"why":"error","err":"HTTP 500\nbody"})");
        expect(t, "toast.error", toastdonebody(&a, v), "Stopped: HTTP 500\xe2\x80\xa6");
        expect(t, "toast.unowed", istr(&a, v->endtasks), "0");
        apply(v, a, R"({"sid":"s","seq":14,"ts":1900,"ev":"turn","n":4})");
        apply(v, a, R"({"sid":"s","seq":15,"ts":2000,"ev":"turn.end","turn":4,"why":"budget"})");
        expect(t, "toast.budget", toastdonebody(&a, v), "Stopped at the step budget");
        apply(v, a, R"({"sid":"s","seq":16,"ts":2100,"ev":"turn","n":5})");
        apply(v, a, R"({"sid":"s","seq":17,"ts":2200,"ev":"turn.end","turn":5,"why":"cancel"})");
        expect(t, "toast.cancel", istr(&a, v->endwhy), "0");
        apply(v, a, R"({"sid":"s","seq":18,"ts":2300,"ev":"turn","n":6,"via":"compact"})");
        apply(v, a, R"({"sid":"s","seq":19,"ts":2400,"ev":"turn.end","turn":6,"why":"done"})");
        expect(t, "toast.compact", istr(&a, v->endcompact*10 + v->endresume), "10");
        apply(v, a, R"({"sid":"s","seq":20,"ts":2500,"ev":"turn","n":7})");
        apply(v, a, R"({"sid":"s","seq":21,"ts":2600,"ev":"turn.end","turn":7,"why":"done","resume":true})");
        expect(t, "toast.resume", istr(&a, v->endcompact*10 + v->endresume), "1");

        // What a Stop left in the queue waits for the user's next
        // message, or Continue, not for a turn that begins by itself
        apply(v, a, R"({"sid":"s","seq":22,"ts":2700,"ev":"turn","n":8})");
        apply(v, a, R"({"sid":"s","seq":23,"ts":2800,"ev":"turn.end","turn":8,"why":"cancel"})");
        i64 stopped = v->stopped;
        apply(v, a, R"({"sid":"s","seq":24,"ts":2900,"ev":"turn","n":9,"via":"message"})");
        apply(v, a, R"({"sid":"s","seq":25,"ts":3000,"ev":"turn.end","turn":9,"why":"done"})");
        stopped = stopped*10 + v->stopped;
        apply(v, a, R"({"sid":"s","seq":26,"ts":3100,"ev":"user","text":"more","via":"prompt"})");
        stopped = stopped*10 + v->stopped;
        apply(v, a, R"({"sid":"s","seq":27,"ts":3200,"ev":"turn","n":10})");
        apply(v, a, R"({"sid":"s","seq":28,"ts":3300,"ev":"turn.end","turn":10,"why":"cancel"})");
        stopped = stopped*10 + v->stopped;
        apply(v, a, R"({"sid":"s","seq":29,"ts":3400,"ev":"turn","n":11,"via":"continue"})");
        stopped = stopped*10 + v->stopped;
        expect(t, "view.stopped", istr(&a, stopped), "11010");

        // Nor longer than a pause in one that begins by itself
        apply(v, a, R"({"sid":"s","seq":30,"ts":3500,"ev":"turn.end","turn":11,"why":"cancel"})");
        apply(v, a, R"({"sid":"s","seq":31,"ts":3600,"ev":"turn","n":12,"via":"job"})");
        apply(v, a, R"({"sid":"s","seq":32,"ts":3700,"ev":"pause","on":1})");
        stopped = v->stopped;
        apply(v, a, R"({"sid":"s","seq":33,"ts":3800,"ev":"pause","on":0})");
        stopped = stopped*10 + v->stopped;
        apply(v, a, R"({"sid":"s","seq":34,"ts":3900,"ev":"turn.end","turn":12,"why":"done"})");
        expect(t, "view.stopped, paused", istr(&a, stopped*10 + v->stopped), "100");

        ViewTool plan = {};
        plan.kind = "plan";
        expect(t, "toast.plan", toastaskbody(&a, &plan, {}, 1, 0),
               "Approve the plan?\nWaiting for you");
        ViewTool mcp = {};
        mcp.kind     = "mcp.project";
        mcp.path     = "/w";
        mcp.deadline = 2000;
        expect(t, "toast.mcp", toastaskbody(&a, &mcp, {}, 1, 1001),
               "Start the MCP servers of /w?\nDenied in 1 s unless allowed");

        expect(t, "notify.empty", istr(&a, notifyparse("")), "0");
        expect(t, "notify.both", istr(&a, notifyparse("allow, done")), "3");
        expect(t, "notify.none", istr(&a, notifyparse("none")), "0");
        expect(t, "notify.odd", istr(&a, notifyparse("done bell")), "2");
        expect(t, "notify.less", istr(&a, notifyparse("allow done -done")), "1");

        Str d = "Seconds without a byte before giving up";
        expect(t, "find.exact", istr(&a, cfgfindrank("timeout", d, "endpoint x", "Timeout")), "1");
        expect(t, "find.prefix", istr(&a, cfgfindrank("timeout_idle", d, "", "time")), "2");
        expect(t, "find.part", istr(&a, cfgfindrank("idle_timeout", d, "", "time")), "3");
        expect(t, "find.inside", istr(&a, cfgfindrank("idletimeout", d, "", "time")), "4");
        expect(t, "find.page", istr(&a, cfgfindrank("url", d, "endpoint falstaff", "falst")), "5");
        expect(t, "find.desc", istr(&a, cfgfindrank("url", d, "endpoint x", "byte")), "6");
        expect(t, "find.none", istr(&a, cfgfindrank("url", d, "endpoint x", "nope")), "0");
        expect(t, "find.empty", istr(&a, cfgfindrank("url", d, "endpoint x", "  ")), "0");
        expect(t, "find.words", istr(&a, cfgfindrank("url", d, "endpoint falstaff", "url falstaff")), "5");
        expect(t, "find.allwords", istr(&a, cfgfindrank("url", d, "endpoint falstaff", "url nope")), "0");

        // A branch or a path cut in its middle, every character 10 wide
        Measure m = fixedmeasure();
        expect(t, "midcut.fits", midcut(&a, "main", 40, &m, 0), "main");
        expect(t, "midcut.empty", midcut(&a, "", 0, &m, 0), "");
        expect(t, "midcut.cut", midcut(&a, "main", 39, &m, 0), "m\xe2\x80\xa6n");
        expect(t, "midcut.exact", midcut(&a, "abcd", 30, &m, 0), "a\xe2\x80\xa6" "d");
        expect(t, "midcut.long", midcut(&a, "feature/long-branch-name", 100, &m, 0),
               "feat\xe2\x80\xa6-name");
        expect(t, "midcut.narrow", midcut(&a, "feature", 25, &m, 0), "");
        expect(t, "midcut.utf8", midcut(&a, "\xc3\xbcn\xc3\xaf" "c\xc3\xb8" "d\xc3\xa9", 50, &m, 0),
               "\xc3\xbcn\xe2\x80\xa6" "d\xc3\xa9");
        expect(t, "midcut.wide", midcut(&a, "# heading", 60, &m, STYLE_HMASK), "#\xe2\x80\xa6g");

        // When to ask for a session's branch and changes
        GitWatch w = {};
        w.sent = 1000;
        expect(t, "gitnext.fresh", gitnextstr(&a, w, 1, 0, 0, 5000), "none");
        w.stale = 1;
        expect(t, "gitnext.head", gitnextstr(&a, w, 0, 0, 0, 5000), "head");
        expect(t, "gitnext.status", gitnextstr(&a, w, 1, 0, 0, 5000), "status");
        expect(t, "gitnext.second", gitnextstr(&a, w, 0, 0, 0, 1999), "none@2000");
        w.statusat = 9000;
        expect(t, "gitnext.gap", gitnextstr(&a, w, 1, 1, 0, 5000), "none@9000");
        expect(t, "gitnext.gapdone", gitnextstr(&a, w, 1, 1, 0, 9000), "status");
        expect(t, "gitnext.nothing", gitnextstr(&a, w, 1, 0, 0, 5000), "status");
        expect(t, "gitnext.headgap", gitnextstr(&a, w, 0, 1, 0, 5000), "head");
        w.statusat = 0;
        w.id = 7;
        expect(t, "gitnext.flight", gitnextstr(&a, w, 1, 0, 0, 5000), "none@31000");
        expect(t, "gitnext.lost", gitnextstr(&a, w, 1, 0, 0, 31000), "status");
        w.id = 0;
        expect(t, "gitnext.busy", gitnextstr(&a, w, 1, 0, 2000, 5000), "none@32000");
        expect(t, "gitnext.busyhead", gitnextstr(&a, w, 0, 0, 2000, 5000), "head");
        expect(t, "gitnext.busylost", gitnextstr(&a, w, 1, 0, 2000, 32000), "status");

        expect(t, "gitnext.quick", istr(&a, gitstatusat(1000, 24, 1)), "2000");
        expect(t, "gitnext.slow", istr(&a, gitstatusat(1000, 3000, 1)), "16000");
        expect(t, "gitnext.slowest", istr(&a, gitstatusat(1000, 50000, 1)), "61000");
        expect(t, "gitnext.failed", istr(&a, gitstatusat(1000, 5, 0)), "61000");
    }

    // Always: the ask offers a grant, the answer allows it for good, and
    // the grant record that follows changes nothing shown; a fork's
    // session record names its original
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"o","fork_turn":2,)"
                    R"("cwd":"/w","scratch":"/t/prospero-1/s"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c5","name":"read","args":"{\"path\":\"/x/y\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"ask","req":"c5/ask","call":"c5","kind":"path",)"
                    R"("tool":"read","path":"/x/y","detail":"outside","always":"/x","access":"read",)"
                    R"("deadline":30000,"dflt":"deny"})");
        ViewTool *k = v->msgs[1].tool;
        expect(t, "view.always", concat(&a, k->grant, concat(&a, " ", k->access)), "/x read");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"answer","req":"c5/ask","decision":"allow",)"
                    R"("by":"user","note":"","always":1})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"grant","path":"/x","access":"read",)"
                    R"("by":"user","req":"c5/ask"})");
        expect(t, "view.alwaysanswer", istr(&a, v->asks*100 + k->answer*10 + k->always),
               concat(&a, istr(&a, VASK_ALLOWED), "1"));
        expect(t, "view.grantseq", istr(&a, v->lastseq), "5");
        expect(t, "view.fork", concat(&a, v->forkedfrom, concat(&a, " ", istr(&a, v->forkturn))),
               "o 2");
        expect(t, "view.scratch", v->scratch, "/t/prospero-1/s");
        expect(t, "view.notmoved", concat(&a, msgcwd(v, 0), concat(&a, "|", v->movedfrom)), "/w|");
    }

    // A fork into another folder: its session record names the folder
    // it moved from, where the messages before its "moved" notice were
    // written, and so their links' paths are from (msgcwd)
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"o","fork_turn":1,)"
                    R"("cwd":"/new","moved_from":"/old"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"q","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"See [a](a.c:3)."}]})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "view.moved.before", concat(&a, msgcwd(v, 1), concat(&a, "|", v->movedfrom)),
               "/old|/old");  // by fork_turn, with no notice yet
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"notice","kind":"moved","text":"Moved."})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"user","text":"r","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"turn","n":2})");
        apply(v, a, R"({"sid":"s","seq":9,"ts":0,"ev":"assistant","turn":2,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"See [b](b.c:4)."}]})");
        Buf b(&a, 64);
        for (i32 i = 0; i < v->msgs.len; i++) {
            print(&b, i ? Str(" ") : Str(""));
            print(&b, msgcwd(v, i));
        }
        expect(t, "view.moved.msgcwd", finish(&b), "/old /old /new /new /new");
        expect(t, "view.moved.range", concat(&a, msgcwd(v, -1), msgcwd(v, 99)), "/new/new");

        // A compaction tells it again, the same notice: still the same
        // move, the messages since it in the new folder
        apply(v, a, R"({"sid":"s","seq":10,"ts":0,"ev":"notice","kind":"moved","text":"Moved."})");
        Buf c(&a, 64);
        for (i32 i = 0; i < v->msgs.len; i++) {
            print(&c, i ? Str(" ") : Str(""));
            print(&c, msgcwd(v, i));
        }
        expect(t, "view.moved.again", finish(&c), "/old /old /new /new /new /new");

        // Another move (a moved fork of it) is a notice of its own: what
        // came before it was written in the folder it moved from now
        apply(v, a, R"({"sid":"s","seq":11,"ts":0,"ev":"notice","kind":"moved","text":"Moved on."})");
        expect(t, "view.moved.anew",
               concat(&a, msgcwd(v, 4), concat(&a, " ", msgcwd(v, 6))), "/old /new");
    }

    // A notice that comes while a reply streams goes before the
    // provisional text, and keeps its place once the reply commits and
    // the provisional messages go (dropprov moves movedat with them)
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"o","fork_turn":0,)"
                    R"("cwd":"/new","moved_from":"/old"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"q","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"kind":"text","text":"Hal"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"notice","kind":"moved","text":"Moved."})");
        i32 at = v->movedat;
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"Hello"}]})");
        Buf b(&a, 64);
        for (i32 i = 0; i < v->msgs.len; i++) {
            print(&b, i ? Str(" ") : Str(""));
            print(&b, v->msgs[i].role==VIEW_NOTE ? Str("N") : Str("-"));
            print(&b, i+1==v->movedat ? Str("*") : Str(""));
        }
        expect(t, "view.moved.prov", concat(&a, istr(&a, at), concat(&a, " ", finish(&b))),
               "2 - N* -");
    }

    // A plain fork of that fork keeps moved_from, and its own fork_turn,
    // later than the move: the notice it copied still marks the move
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"m","fork_turn":2,)"
                    R"("cwd":"/new","moved_from":"/old"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"q","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"notice","kind":"moved","text":"Moved."})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"user","text":"r","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"turn","n":2})");
        expect(t, "view.moved.refork",
               concat(&a, msgcwd(v, 0), concat(&a, " ", msgcwd(v, 2))), "/old /new");
    }

    // Plan mode: the mode record sets it, the plan's ask holds the plan
    // in Markdown, and the plan file's changes bump planver
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"mode","mode":"plan","by":"new",)"
                    R"("path":"/s/plan.md"})");
        expect(t, "view.mode", concat(&a, istr(&a, v->plan), concat(&a, " ", v->planpath)),
               "1 /s/plan.md");
        i32 ver = v->planver;
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"p1","name":"write","args":"{\"path\":\"/s/plan.md\"}"},)"
                    R"({"t":"call","id":"p2","name":"exit_plan_mode","args":"{}"}]})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.start","call":"p1","name":"write",)"
                    R"("args":"{\"path\":\"/s/plan.md\"}","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"p1","status":"ok","text":"Created."})");
        expect(t, "view.planwrite", istr(&a, v->planver - ver), "1");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"ask","req":"p2/ask","call":"p2","kind":"plan",)"
                    R"("tool":"exit_plan_mode","path":"/s/plan.md","detail":"# Plan\n\n- One","deadline":0})");
        ViewMsg *m = &v->msgs[v->msgs.len-1];
        expect(t, "view.planask", concat(&a, m->tool->kind, istr(&a, m->md)), "plan1");
        expect(t, "view.planver", istr(&a, v->planver - ver), "2");
        expect(t, "view.plandeadline", istr(&a, m->tool->deadline), "0");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"answer","req":"p2/ask","decision":"allow","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"mode","mode":"default","by":"approved",)"
                    R"("path":"/s/plan.md"})");
        expect(t, "view.modeoff", concat(&a, istr(&a, v->plan), concat(&a, " ", v->planpath)),
               "0 /s/plan.md");
        // Bypass mode, then Build again
        apply(v, a, R"({"sid":"s","seq":9,"ts":0,"ev":"mode","mode":"bypass","by":"user",)"
                    R"("path":"/s/plan.md"})");
        expect(t, "view.bypass", concat(&a, istr(&a, v->plan), istr(&a, v->bypass)), "01");
        apply(v, a, R"({"sid":"s","seq":10,"ts":0,"ev":"mode","mode":"default","by":"user",)"
                    R"("path":"/s/plan.md"})");
        expect(t, "view.bypassoff", concat(&a, istr(&a, v->plan), istr(&a, v->bypass)), "00");
    }

    // A desktop ask offers its class for good, and one for run offers
    // nothing; a desktop grant record changes nothing shown
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"d1","name":"desktop","args":"{\"action\":\"type\"}"},)"
                    R"({"t":"call","id":"d2","name":"desktop","args":"{\"action\":\"run\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"ask","req":"d1/ask","call":"d1",)"
                    R"("kind":"desktop","tool":"desktop","detail":"desktop: type \"hi\"",)"
                    R"("always":"input","scope":"desktop","deadline":30000,"dflt":"deny"})");
        ViewTool *k = v->msgs[2].tool;
        expect(t, "view.deskalways", concat(&a, k->grant, concat(&a, " ", k->scope)),
               "input desktop");
        expect(t, "view.deskaccess", istr(&a, k->access.len + k->path.len), "0");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"answer","req":"d1/ask","decision":"allow",)"
                    R"("by":"user","note":"","always":1})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"grant","desktop":"input","by":"user",)"
                    R"("req":"d1/ask"})");
        expect(t, "view.deskanswer", istr(&a, v->asks*100 + k->answer*10 + k->always),
               concat(&a, istr(&a, VASK_ALLOWED), "1"));
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"ask","req":"d2/ask","call":"d2",)"
                    R"("kind":"desktop","tool":"desktop","detail":"desktop: run x",)"
                    R"("deadline":30000,"dflt":"deny"})");
        ViewTool *r = v->msgs[3].tool;
        expect(t, "view.deskrun", istr(&a, r->grant.len + r->scope.len + v->asks*100), "100");
        expect(t, "view.deskseq", istr(&a, v->lastseq), "6");
    }

    // A crash while asking leaves no answer, and recovery ends the call:
    // its end closes the card too
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c4","name":"write","args":"{\"path\":\"../z\",\"content\":\"z\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"ask","req":"c4/ask","call":"c4","kind":"path",)"
                    R"("tool":"write","path":"/x/z","detail":"outside","deadline":30000,"dflt":"deny"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"tool.end","call":"c4","status":"cancelled",)"
                    R"("text":"Not run: the harness stopped before this call started."})");
        ViewTool *k = v->msgs[1].tool;
        expect(t, "view.askcrash", istr(&a, v->asks*100 + k->answer*10 + (k->by=="interrupted")), "21");
    }

    // The engine stops mid-turn, with no records to end it: a command
    // running, an ask open, text streaming. Nothing counts as running
    // or waiting any more.
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c1","name":"shell","args":"{\"command\":\"sleep 60\"}"},)"
                    R"({"t":"call","id":"c2","name":"write","args":"{\"path\":\"../y\",\"content\":\"y\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.start","call":"c1","name":"shell","args":"{}","cwd":"/w"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"ask","req":"c2/ask","call":"c2","kind":"path",)"
                    R"("tool":"write","path":"/x/y","detail":"outside","deadline":30000,"dflt":"deny"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"tool"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":2,"kind":"text","text":"so"})");
        expect(t, "view.running2", istr(&a, v->busy*10 + v->asks), "11");
        viewstopped(v);
        expect(t, "view.stopped", msgsshow(&a, v),
               "U:go;X[shell sleep 60 unknown]:sleep 60\n;X[write ../y unknown]:;K:outside;A~:so;");
        ViewTool *k = v->msgs[3].tool;
        expect(t, "view.stoppedask", istr(&a, k->answer*10 + (k->by=="stopped")), "21");
        expect(t, "view.stoppedidle", istr(&a, v->busy*100 + v->asks*10 + (v->state==LIVE_CLOSED)), "1");
        expect(t, "view.stoppedfade", istr(&a, v->msgs[4].faded*10 + (v->stream<0)), "11");
    }

    // A successful write shows its content as added lines
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"w","name":"write","args":"{\"path\":\"n.txt\",\"content\":\"a ```` b\\nc\\n\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.end","call":"w","status":"ok","text":"Created n.txt.","ms":1})");
        expect(t, "view.writediff", v->msgs[0].text,
               "`````diff\n--- /dev/null\n+++ n.txt\n@@ -0,0 +1,2 @@\n+a ```` b\n+c\n`````\n");
    }

    // Order: a record applied once, a gap marks the view lost and is not
    // applied, and a replay may skip numbers
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"note","text":"two"})");
        expect(t, "view.gap", istr(&a, v->lost*100 + v->lastseq*10 + v->msgs.len), "100");
        v->lost = 0;
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"note","text":"one"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"note","text":"two"})");
        b32 dup = apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"note","text":"two"})");
        expect(t, "view.dup", istr(&a, dup*100 + v->lastseq*10 + v->msgs.len), "22");
        v->loose = 1;
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"note","text":"five"})");
        expect(t, "view.loose", istr(&a, v->lost*100 + v->lastseq*10 + v->msgs.len), "53");
    }

    // A failed attempt's text fades, then the next attempt drops it;
    // liveness comes from live and progress records
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":5000,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"attempt","turn":1,"n":1})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":0,"kind":"think","text":"hm"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"retry","turn":1,"attempt":1,"class":"transient","status":503,"delay_ms":1500,"msg":"busy"})");
        expect(t, "view.faded", istr(&a, v->msgs[0].faded*10 + v->msgs[0].prov), "11");
        expect(t, "view.retrynote", v->msgs[1].text,
               "Attempt 1 failed (transient, HTTP 503): busy. Retrying in 1.5 s.");
        apply(v, a, R"({"sid":"s","ts":9000,"ev":"live","state":"backoff","retry_at":10500})");
        expect(t, "view.backoff", istr(&a, v->state*100000 + v->retryat), "510500");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"attempt","turn":1,"n":2})");
        expect(t, "view.dropfaded", msgsshow(&a, v),
               "N:Attempt 1 failed (transient, HTTP 503): busy. Retrying in 1.5 s.;");
        apply(v, a, R"({"sid":"s","ts":12000,"ev":"live","state":"waiting","idle_ms":700,"tps":0,"watchdog_ms":29300,"watchdog_of":30000})");
        expect(t, "view.live", istr(&a, v->lastdata*1000000 + v->watchat), "11300041300");
        apply(v, a, R"({"sid":"s","ts":12500,"ev":"progress","turn":1,"done":40,"total":100,"cached":0})");
        expect(t, "view.progress", istr(&a, v->pdone*1000 + v->ptotal), "40100");
        expect(t, "view.turnts", istr(&a, v->turnts), "5000");
    }

    // A selection survives the next attempt dropping a failed one's text:
    // positions in the messages after it move with them, and one in the
    // dropped text goes, so copying never reaches past the messages
    for (i32 where = 0; where < 2; where++) {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":0,"kind":"text","text":"partial answer"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"retry","turn":1,"attempt":1,"class":"transient","status":503,"delay_ms":1500,"msg":"busy"})");
        expect(t, "view.retrysel.before", msgsshow(&a, v),
               "U:hi;A~:partial answer;N:Attempt 1 failed (transient, HTTP 503): busy. Retrying in 1.5 s.;");
        if (where) {
            selset(v, 1, 0, 1, 7);  // in the failed text
        } else {
            selset(v, 2, 0, 2, 9);  // in the retry note
        }
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"attempt","turn":1,"n":2})");
        expect(t, "view.retrysel.after", istr(&a, v->msgs.len), "2");
        Str got = copysel(v, &a, COPY_TEXT);
        expect(t, where ? Str("view.retrysel.dropped") : Str("view.retrysel.moved"),
               got.data ? got : Str("(none)"), where ? Str("(none)") : Str("Attempt 1"));
    }

    // Opening mid-stream: a snapshot replaces what was provisional, the
    // deltas after it extend it, and the commit replaces it all
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":1,"kind":"text","text":"Hel"})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"snapshot","turn":1,"attempt":1,"blocks":[)"
                    R"({"block":0,"kind":"think","text":"hmm"},{"block":1,"kind":"text","text":"Hello"},)"
                    R"({"block":2,"kind":"args","id":"c1","name":"read","text":"{\"pa"}]})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":2,"kind":"args","text":"th\":\"x\"}"})");
        expect(t, "view.snapshot", msgsshow(&a, v), "U:hi;T~:hmm;A~:Hello;X~[read  streaming]:;");
        i32 last = (i32)v->msgs.len - 1;
        expect(t, "view.snapshot.args", v->msgs[last].tool->args, "{\"path\":\"x\"}");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"snapshot","turn":1,"attempt":1,"blocks":[)"
                    R"({"block":1,"kind":"text","text":"llo, world","cut":3}]})");
        expect(t, "view.snapshot.cut", msgsshow(&a, v), "U:hi;A~:\xe2\x80\xa6llo, world;");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"Hello, world"}]})");
        b32 stale = apply(v, a, R"({"sid":"s","ts":0,"ev":"snapshot","turn":1,"attempt":1,"blocks":[]})");
        expect(t, "view.snapshot.stale", istr(&a, stale), "0");
        expect(t, "view.snapshot.done", msgsshow(&a, v), "U:hi;A:Hello, world;");
    }

    // Records lost to a full mailbox come back from the log: a view fed
    // through a tiny mailbox, resynced from the durable records written
    // so far whenever it overflowed, ends as one fed everything.
    {
        Arena a = perm;
        Buf   lb(&a, 1<<14);
        print(&lb, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m","endpoint":"e"})" "\n");
        print(&lb, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go","via":"prompt"})" "\n");
        print(&lb, R"({"sid":"s","seq":3,"ts":0,"ev":"title","text":"go"})" "\n");
        print(&lb, R"({"sid":"s","seq":4,"ts":0,"ev":"turn","n":1})" "\n");
        print(&lb, R"({"sid":"s","seq":5,"ts":0,"ev":"attempt","turn":1,"n":1})" "\n");
        for (i32 i = 0; i < 12; i++) {
            print(&lb, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"block":0,"kind":"text","text":"word "})" "\n");
        }
        print(&lb, R"({"sid":"s","seq":6,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                   R"({"t":"text","text":"word word"},{"t":"call","id":"c","name":"shell","args":"{\"command\":\"ls\"}"}]})" "\n");
        print(&lb, R"({"sid":"s","seq":7,"ts":0,"ev":"tool.start","call":"c","name":"shell","args":"{}","cwd":"/w"})" "\n");
        for (i32 i = 0; i < 6; i++) {
            print(&lb, R"({"sid":"s","ts":0,"ev":"tool.out","call":"c","tail":"a\nb\n","bytes":4})" "\n");
        }
        print(&lb, R"({"sid":"s","seq":8,"ts":0,"ev":"tool.end","call":"c","status":"ok","exit":0,"text":"a\nb\n","spill":"out/c.log","bytes":4,"ms":3})" "\n");
        print(&lb, R"({"sid":"s","seq":9,"ts":0,"ev":"attempt","turn":1,"n":2})" "\n");
        print(&lb, R"({"sid":"s","seq":10,"ts":0,"ev":"assistant","turn":1,"attempt":2,"blocks":[{"t":"text","text":"done"}]})" "\n");
        print(&lb, R"({"sid":"s","seq":11,"ts":0,"ev":"turn.end","turn":1,"why":"done"})" "\n");
        Slice<Str> lines = {};
        for (Str rest = finish(&lb); rest.len;) {
            Cut c = cut(rest, '\n');
            lines = push(&a, lines, c.head);
            rest  = c.tail;
        }

        View *want = testview(&a);
        for (iz i = 0; i < lines.len; i++) {
            apply(want, a, lines[i]);
        }

        View    *got  = testview(&a);
        Mailbox *mb   = newmailbox(&a, 400, 0, 0);
        i32      lost = 0;
        for (iz i = 0; i < lines.len; i++) {
            mailpost(mb, MAIL_OUT, 0, lines[i], 0);
            if (i%5!=4 && i!=lines.len-1) {
                continue;
            }
            Mail m = mailtake(mb);
            for (Record r = mailnext(&m); r.ok; r = mailnext(&m)) {
                apply(got, a, r.data);
            }
            if (m.overflow || got->lost) {
                // The log: the durable records written by now
                lost++;
                got->loose = 1;
                for (iz k = 0; k <= i; k++) {
                    Arena tmp = a;
                    EvRec rec = evparse(&tmp, lines[k]);
                    if (rec.seq > got->lastseq) {
                        viewrecord(got, tmp, &rec);
                    }
                }
                got->loose = 0;
                got->lost  = 0;
            }
        }
        Buf x(&a, 1<<12);
        Buf y(&a, 1<<12);
        viewdump(&x, got);
        viewdump(&y, want);
        expect(t, "view.resync", finish(&x), finish(&y));
        expect(t, "view.overflowed", istr(&a, lost>0), "1");
    }
}

// Phones: which one a message or an answer came from, and how the session
// is shared with them.
static void test_viewphones(Test *t)
{
    Arena a = t->perm;
    View *v = testview(&a);
    static struct { Str ev; Str label; } users[] = {
        {R"("text":"a")", ""},
        {R"("text":"b","phone":"Galaxy S22")", "You (from Galaxy S22)"},
        {R"("text":"c","via":"queue","phone":"Galaxy S22")", "You (queued, from Galaxy S22)"},
        {R"-("text":"d","via":"steer","phone":"A (B)")-", "You (steering, from A (B))"},
        {R"("text":"e","via":"steer")", "You (steering)"},
    };
    for (iz i = 0; i < countof(users); i++) {
        Buf b(&a, 256);
        print(&b, R"({"sid":"s","seq":)");
        print(&b, (i64)i + 1);
        print(&b, R"(,"ts":0,"ev":"user",)");
        print(&b, users[i].ev);
        print(&b, "}");
        apply(v, a, finish(&b));
        expect(t, "viewphone.user", v->msgs[v->msgs.len-1].label, users[i].label);
        expect(t, "viewphone.steers", istr(&a, v->msgs[v->msgs.len-1].steers), istr(&a, i>=3 ? 1 : 0));
    }
    apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"ask","req":"r1","call":"c1","kind":"path",)"
                R"("tool":"read","path":"/x"})");
    apply(v, a, R"({"sid":"s","ts":0,"ev":"share","on":1,"until":86400000,"steer":1,)"
                R"("ask":{"req":"r1","allow":0,"why":"no reading there"}})");
    expect(t, "viewshare.on", istr(&a, v->share.on), istr(&a, 1));
    expect(t, "viewshare.until", istr(&a, v->share.until), istr(&a, 86400000));
    expect(t, "viewshare.steer", istr(&a, v->share.steer), istr(&a, 1));
    expect(t, "viewshare.req", v->share.req, "r1");
    expect(t, "viewshare.allow", istr(&a, v->share.allow), istr(&a, 0));
    expect(t, "viewshare.no", v->share.no, "no reading there");
    apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"answer","req":"r1","decision":"deny",)"
                R"("by":"user","note":"","phone":"Galaxy S22"})");
    expect(t, "viewphone.answer", v->msgs[v->msgs.len-1].tool->phone, "Galaxy S22");
    apply(v, a, R"({"sid":"s","ts":0,"ev":"share","on":1,"until":86400000,"steer":0,)"
                R"("why":"Bypass mode is on"})");
    expect(t, "viewshare.bypass", v->share.why, "Bypass mode is on");
    expect(t, "viewshare.bypass.steer", istr(&a, v->share.steer), istr(&a, 0));
    expect(t, "viewshare.bypass.req", v->share.req, "");
    expect(t, "viewshare.any.not", istr(&a, v->share.any), istr(&a, 0));
    apply(v, a, R"({"sid":"s","ts":0,"ev":"share","on":1,"until":86400000,"steer":1,"any":1})");
    expect(t, "viewshare.any", istr(&a, v->share.any), istr(&a, 1));
    apply(v, a, R"({"sid":"s","ts":0,"ev":"share","on":0})");
    expect(t, "viewshare.off", istr(&a, v->share.on), istr(&a, 0));
    expect(t, "viewshare.off.why", v->share.why, "");
}

// The M4 records: the panels' todo list, jobs, snapshots and rewinds,
// instruction files; cards for compactions and rewinds; notices; turns
// a session began by itself; the liveness of queues, subagents and
// fallbacks.
static void test_viewpanels(Test *t)
{
    Arena perm = t->perm;

    // Plugins' tools that a skill brings join the prefix's, unless a cut
    // hides that, until the prefix is anew
    {
        Arena a = perm;
        View *v = testview(&a);
        static struct { Str ev; Str want; } steps[] = {
            {R"("ev":"session","cwd":"/w","model":"m","endpoint":"u")", ""},
            {R"("ev":"prefix","system":"","tools":"[]","plugin_tools":[)"
             R"({"name":"look","plugin":"x","ro":1}])", "look (x)"},
            {R"("ev":"tools","tools":"[]","plugin_tools":[{"name":"mend","plugin":"y"},)"
             R"({"name":"sew","plugin":"y"}])", "look (x), mend sew (y)"},
            {R"("ev":"tools","tools":"[]","mcp":[])", "look (x), mend sew (y)"},
            {R"("ev":"tools","tools":"[]","plugin_tools":[{"name":"dye","plugin":"y"}])",
             "look (x), mend sew (y), dye (y)"},
            {R"("ev":"cut","turn":1,"last":1,"from":5)", "look (x), mend sew (y)"},
            {R"("ev":"uncut","cut":6)", "look (x), mend sew (y), dye (y)"},
            {R"("ev":"cut","turn":1,"last":1,"from":3)", "look (x)"},
            {R"("ev":"prefix","system":"","tools":"[]")", ""},
            {R"("ev":"tools","tools":"[]","plugin_tools":[{"name":"mend","plugin":"y","ro":1}])",
             "mend (y)"},
        };
        for (iz i = 0; i < countof(steps); i++) {
            Buf b(&a, 1024);
            print(&b, R"({"sid":"k","ts":0,"seq":)");
            print(&b, (i64)(i + 1));
            print(&b, ",");
            print(&b, steps[i].ev);
            print(&b, "}");
            apply(v, a, finish(&b));
            expect(t, concat(&a, "panels.late ", istr(&a, i)), viewplugtools(&a, v),
                   steps[i].want);
        }
    }

    // A subagent's session record, and its todo list replaced whole,
    // its row folded with counts, the list as a string of JSON too
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"k","seq":1,"ts":0,"ev":"session","cwd":"/w","role":"explore",)"
                    R"("model":"m","endpoint":"u","parent":"p","call":"c7","depth":1,)"
                    R"("tools":["read","grep"],"prompt":"Look."})");
        expect(t, "panels.parent", concat(&a, concat(&a, v->parent, " "), v->pcall), "p c7");
        expect(t, "panels.tools", v->tools, "read grep");
        apply(v, a, R"({"sid":"k","seq":2,"ts":0,"ev":"prefix","system":"","tools":"[]",)"
                    R"("commands":[{"name":"ripwire","program":"/bin/rw","forms":["ripwire"]},)"
                    R"({"name":"rg","program":"/bin/rg","forms":["rg <p>"]}],)"
                    R"("plugin_tools":[{"name":"look","plugin":"x","ro":1},)"
                    R"({"name":"make","plugin":"x"},{"name":"find","plugin":"y"}]})");
        expect(t, "panels.cmds", v->cmds, "ripwire rg");
        expect(t, "panels.plugtools", viewplugtools(&a, v), "look make (x), find (y)");
        apply(v, a, R"({"sid":"k","seq":3,"ts":0,"ev":"prefix","system":"","tools":"[]"})");
        expect(t, "panels.cmdsgone", v->cmds, "");
        expect(t, "panels.plugtoolsgone", viewplugtools(&a, v), "");
        expect(t, "panels.depth", istr(&a, v->depth), "1");
        apply(v, a, R"({"sid":"k","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"call","id":"c1","name":"todo_write","args":)"
                    R"("{\"todos\":\"[{\\\"content\\\":\\\"a\\\",\\\"status\\\":\\\"done\\\"},)"
                    R"({\\\"content\\\":\\\"b\\\",\\\"status\\\":\\\"in_progress\\\"}]\"}"}]})");
        expect(t, "panels.todorow", msgsshow(&a, v),
               "X[todo_write 2 items, 1 done, 1 in progress called]:;");
        expect(t, "panels.todofolded", istr(&a, v->msgs[0].collapsed), "1");
        apply(v, a, R"({"sid":"k","seq":5,"ts":0,"ev":"todo","call":"c1","items":[)"
                    R"({"content":"a","status":"done"},{"content":"b","status":"in_progress"},)"
                    R"({"content":"c","status":"pending"}]})");
        Buf b(&a, 64);
        for (iz i = 0; i < v->todos.len; i++) {
            print(&b, v->todos[i].content);
            print(&b, (i64)v->todos[i].status);
        }
        expect(t, "panels.todo", finish(&b), "a2b1c0");
        apply(v, a, R"({"sid":"k","seq":6,"ts":0,"ev":"todo","call":"c2","items":[]})");
        expect(t, "panels.todoempty", istr(&a, v->todos.len), "0");
    }

    // Jobs: started, their output, ended; the row names its job, and
    // a stopped engine leaves none running
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"call","id":"c1","name":"shell","args":"{\"command\":\"x\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.start","call":"c1","name":"shell","args":"{}"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":1000,"ev":"job.start","job":1,"call":"c1",)"
                    R"("command":"make\nmore","spill":"out/c1.log","deadline":9000})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.end","call":"c1","status":"ok",)"
                    R"("text":"Started background job 1.","job":1,"ms":3})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"job.start","job":2,"call":"c2",)"
                    R"("command":"b","description":" Build it\n","spill":"out/c1b.log","deadline":9000})");
        b32 out = apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"one\ntwo\n","bytes":8})");
        ViewJob *j = findjob(v, 1);
        expect(t, "panels.jobout", concat(&a, istr(&a, out), Str{j->tail, j->taillen}), "1one\ntwo\n");
        expect(t, "panels.jobsummary", j->summary, "make\xe2\x80\xa6");
        expect(t, "panels.jobnodesc", istr(&a, j->desc.data != 0), "0");
        expect(t, "panels.jobdesc", findjob(v, 2)->desc, "Build it");
        expect(t, "panels.jobrun", istr(&a, v->jobsrun), "2");
        expect(t, "panels.jobrow", istr(&a, v->msgs[0].tool->job*10 + v->msgs[0].collapsed), "11");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"job.end","job":1,"call":"c1","status":"exited",)"
                    R"("exit":0,"bytes":8,"spill":"out/c1.log","ms":500,"notice":1,"resume":0})");
        out = apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"late","bytes":9})");
        expect(t, "panels.jobended", concat(&a, istr(&a, out), vjobnames[j->status]), "0exited");
        expect(t, "panels.jobexit", istr(&a, j->hasexit*10 + j->exit + j->ms), "510");
        expect(t, "panels.jobkept", Str{j->tail, j->taillen}, "one\ntwo\n");
        // A reloaded log has no job.out, but its end has the output's end
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"job.end","job":3,"call":"c3","status":"exited",)"
                    R"("exit":0,"bytes":4,"spill":"out/c3.log","ms":5,"tail":"x\ny\n"})");
        ViewJob *j3 = findjob(v, 3);
        expect(t, "panels.jobtail", Str{j3->tail, j3->taillen}, "x\ny\n");
        viewstopped(v);
        expect(t, "panels.jobstopped", vjobnames[findjob(v, 2)->status], "unknown");
        expect(t, "panels.jobnone", istr(&a, v->jobsrun), "0");
    }

    // A GUI's jobs: output held until shown, the latest of it, then
    // all of it at the job's end
    {
        Arena a = perm;
        View *v = testview(&a);
        v->holdjobs = 1;
        apply(v, a, R"({"sid":"s","seq":1,"ts":1000,"ev":"job.start","job":1,"call":"c1",)"
                    R"("command":"loop","spill":"out/c1.log","deadline":9000})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"a\n","bytes":2})");
        viewjobsshow(v);
        b32 out = apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"a\nb\n","bytes":4})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"a\nb\nc\n","bytes":6})");
        ViewJob *j = findjob(v, 1);
        expect(t, "panels.jobheld", concat(&a, concat(&a, istr(&a, out), Str{j->tail, j->taillen}),
                                           concat(&a, istr(&a, j->bytes), jobnewest(j))),
               "1a\n2a\nb\nc\n");
        viewjobsshow(v);
        expect(t, "panels.jobshow", concat(&a, Str{j->tail, j->taillen}, istr(&a, j->bytes)), "a\nb\nc\n6");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"job.out","job":1,"call":"c1","tail":"a\nb\nc\nd\n","bytes":8})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"job.end","job":1,"call":"c1","status":"exited",)"
                    R"("exit":0,"spill":"out/c1.log","ms":50})");
        expect(t, "panels.jobheldend", concat(&a, Str{j->tail, j->taillen}, istr(&a, j->bytes + j->hasheld)),
               "a\nb\nc\nd\n8");
    }

    // Snapshots and rewinds: the files a rewind would put back, by call
    // and by turn, then a rewind's card, its conflicts, and the undone
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go","via":"prompt"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        expect(t, "panels.startsturn", istr(&a, v->msgs[0].startsturn), "1");
        char const *calls[] = {
            R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
            R"({"t":"call","id":"w1","name":"write","args":"{\"path\":\"/w/a\"}"},)"
            R"({"t":"call","id":"e1","name":"edit","args":"{\"path\":\"/w/a\"}"},)"
            R"({"t":"call","id":"w2","name":"write","args":"{\"path\":\"/w/b\"}"}]})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"tool.start","call":"w1","name":"write","args":"{}"})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"snap","call":"w1","path":"/w/a","snap":"snap/1","existed":0})",
            R"({"sid":"s","seq":7,"ts":0,"ev":"tool.end","call":"w1","status":"ok","text":"Created."})",
            R"({"sid":"s","seq":8,"ts":0,"ev":"tool.start","call":"e1","name":"edit","args":"{}"})",
            R"({"sid":"s","seq":9,"ts":0,"ev":"snap","call":"e1","path":"/w/a","snap":"snap/2","existed":1})",
            R"({"sid":"s","seq":10,"ts":0,"ev":"tool.end","call":"e1","status":"error","text":"x"})",
            R"({"sid":"s","seq":11,"ts":0,"ev":"tool.start","call":"w2","name":"write","args":"{}"})",
            R"({"sid":"s","seq":12,"ts":0,"ev":"snap","call":"w2","path":"/w/b","snap":"snap/3","existed":1})",
            R"({"sid":"s","seq":13,"ts":0,"ev":"tool.end","call":"w2","status":"ok","text":"Replaced."})",
            R"({"sid":"s","seq":14,"ts":0,"ev":"turn.end","turn":1,"why":"done"})",
        };
        for (iz i = 0; i < countof(calls); i++) {
            Str line = {(u8 *)calls[i], (iz)__builtin_strlen(calls[i])};
            apply(v, a, line);
        }
        Slice<ViewSnap> s = rewindset(v, &a, "e1", 0);
        Buf b(&a, 64);
        for (iz i = 0; i < s.len; i++) {
            print(&b, s[i].path);
            print(&b, (i64)s[i].existed);
        }
        expect(t, "panels.rewindcall", finish(&b), "/w/b1/w/a1");
        s = rewindset(v, &a, {}, 1);
        b.len = 0;
        for (iz i = 0; i < s.len; i++) {
            print(&b, s[i].path);
            print(&b, (i64)s[i].existed);
        }
        expect(t, "panels.rewindturn", finish(&b), "/w/b1/w/a0");
        expect(t, "panels.turnrewinds", istr(&a, turnrewinds(v, 1)*10 + turnrewinds(v, 2)), "10");
        apply(v, a, R"({"sid":"s","seq":15,"ts":0,"ev":"rewind","to":"w2","force":0,)"
                    R"("files":[{"path":"/w/b","result":"conflict"}],"undone":[],"note":"n"})");
        ViewMsg *c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.rewindcard", concat(&a, c->card->to, istr(&a, c->card->conflicts)), "w21");
        expect(t, "panels.rewindtext", c->text,
               "- `b`: **conflict**, left as it is: something else changed it after "
               "the harness did\n\n*n*\n");
        v->foot = 10;
        expect(t, "panels.rewindfoot", istr(&a, (i64)msgfoot(v, c)), "10");
        apply(v, a, R"({"sid":"s","seq":16,"ts":0,"ev":"rewind","to":1,"force":1,)"
                    R"("files":[{"path":"/w/b","result":"restored"},{"path":"/w/a","result":"removed"}],)"
                    R"("undone":["snap/3","snap/2","snap/1"],"note":""})");
        c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.forced", istr(&a, c->card->turn*100 + c->card->count*10 + c->card->force), "121");
        expect(t, "panels.oldcard", istr(&a, (i64)msgfoot(v, &v->msgs[v->msgs.len-2])), "0");
        expect(t, "panels.undone", istr(&a, rowsnap(v, v->msgs[1].tool)->undone), "1");
        expect(t, "panels.nothing", istr(&a, rewindset(v, &a, {}, 1).len + turnrewinds(v, 1)), "0");
        // Put back in part: a later change undone, an earlier one kept
        // for a change made in between, which forcing would undo
        apply(v, a, R"({"sid":"s","seq":17,"ts":0,"ev":"rewind","to":1,"force":0,)"
                    R"("files":[{"path":"/w/b","result":"partial"}],"undone":[],"note":""})");
        c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.partial", c->text, "- `b`: put back **in part**, to before the "
               "later changes: something else changed it in between, so the earlier "
               "ones stay\n");
        expect(t, "panels.partialforce", istr(&a, c->card->conflicts), "1");
    }

    // Compactions as cards: a pruning that marks the rows it elided, and
    // a summary of the messages before its cut
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"call","id":"r1","name":"read","args":"{\"path\":\"f\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"tool.start","call":"r1","name":"read","args":"{}"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.end","call":"r1","status":"ok","text":"x"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"compact","turn":1,"kind":"prune","why":"threshold",)"
                    R"("before":900,"after":400,"elided":[{"seq":4,"text":"[output elided: 9 tokens]"}]})");
        ViewMsg *c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.prune", c->text, "- **read** `f`: `[output elided: 9 tokens]`\n");
        expect(t, "panels.elided", istr(&a, v->msgs[1].tool->elided + c->collapsed*10 + c->fold*100), "111");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"compact","turn":1,"kind":"summary","why":"overflow",)"
                    R"("before":500,"after":100,"cutseq":5,"summary":"## Goal\nGo.","model":"m","ms":7})");
        c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.summary", concat(&a, c->text, istr(&a, c->card->count)), "## Goal\nGo.2");
        expect(t, "panels.cut", concat(&a, c->card->why, istr(&a, v->cutseq)), "overflow5");
    }

    // A compaction a plugin asked for: its card names the plugin, with
    // the focus, mid-turn
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"compact","turn":1,"kind":"summary","why":"plugin",)"
                    R"("before":400,"after":90,"cutseq":3,"summary":"T","model":"m","ms":3,)"
                    R"("focus":"g","plugin":"checkpoint"})");
        ViewMsg *c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.plugin", concat(&a, concat(&a, c->card->why, c->card->plugin),
               c->card->focus), "plugincheckpointg");
    }

    // One whose summary the plugin gave: no model, and the user's message
    // that stays isn't counted until a later summary stands for it too
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"done before"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"On it."}]})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"compact","turn":1,"kind":"summary","why":"plugin",)"
                    R"("before":400,"after":90,"cutseq":5,"kept":[2],"summary":"T","plugin":"p"})");
        ViewCard *c = v->msgs[v->msgs.len-1].card;
        expect(t, "panels.given", concat(&a, concat(&a, c->plugin, istr(&a, c->given)),
               istr(&a, c->count)), "p12");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"assistant","turn":1,"attempt":2,)"
                    R"("blocks":[{"t":"text","text":"More."}]})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"compact","turn":1,"kind":"summary","why":"plugin",)"
                    R"("before":300,"after":90,"cutseq":7,"kept":[2],"summary":"T","plugin":"p"})");
        c = v->msgs[v->msgs.len-1].card;
        expect(t, "panels.given again", istr(&a, c->count), "1");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"compact","turn":1,"kind":"summary","why":"threshold",)"
                    R"("before":300,"after":90,"cutseq":8,"summary":"T","model":"m"})");
        c = v->msgs[v->msgs.len-1].card;
        expect(t, "panels.given at last", istr(&a, c->count + 10*c->given), "1");
    }

    // A model's title: no mark, and its tokens count with the session's
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m","endpoint":"http://a/"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"title","text":"Fix it","by":"model",)"
                    R"("usage":{"in":900,"out":5,"cached":880}})");
        expect(t, "title.model", concat(&a, v->title, istr(&a, v->msgs.len)), "Fix it0");
        expect(t, "title.usage", concat(&a, istr(&a, v->work.in), istr(&a, v->work.cached)),
               "900880");
    }

    // A compaction the user asked for: its turn starts at no message,
    // the prompt before keeps its own turn, and the card says manual; a
    // model switch, and titles by whoever set them
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m","endpoint":"http://a/"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"title","text":"go","by":"auto"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"turn.end","turn":1,"why":"done",)"
                    R"("ctx":1000,"compact_at":850,"tokens":12})");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"user","text":"queued, then cancelled"})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"turn","n":2,"via":"compact"})");
        expect(t, "panels.compactturn", concat(&a, istr(&a, v->msgs[0].startsturn),
               istr(&a, v->msgs[1].startsturn)), "10");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"compact","turn":2,"kind":"summary","why":"manual",)"
                    R"("before":500,"after":100,"cutseq":6,"summary":"S","model":"m","ms":7,"focus":"f"})");
        apply(v, a, R"({"sid":"s","seq":9,"ts":0,"ev":"turn.end","turn":2,"why":"done"})");
        ViewMsg *c = &v->msgs[v->msgs.len-1];
        expect(t, "panels.manual", concat(&a, c->card->why, istr(&a, v->busy)), "manual0");
        apply(v, a, R"({"sid":"s","seq":10,"ts":0,"ev":"model","endpoint":"http://b/","model":"n","ctx":9})");
        apply(v, a, R"({"sid":"s","seq":11,"ts":0,"ev":"title","text":"Mine","by":"user"})");
        expect(t, "panels.switched", concat(&a, concat(&a, v->model, v->endpoint), v->title),
               "nhttp://b/Mine");

        // Each change a mark: a mode only as it changes, a title only
        // the user's
        apply(v, a, R"({"sid":"s","seq":12,"ts":0,"ev":"mode","mode":"plan","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":13,"ts":0,"ev":"mode","mode":"plan","by":"agent"})");
        apply(v, a, R"({"sid":"s","seq":14,"ts":0,"ev":"title","text":"Auto","by":"auto"})");
        apply(v, a, R"({"sid":"s","seq":15,"ts":0,"ev":"user","text":"plan it"})");
        apply(v, a, R"({"sid":"s","seq":16,"ts":0,"ev":"mode","mode":"none","by":"approved"})");
        // A run of switches with nothing between, of which the agent
        // hears only the last: one mark each, the last
        apply(v, a, R"({"sid":"s","seq":17,"ts":0,"ev":"user","text":"next"})");
        apply(v, a, R"({"sid":"s","seq":18,"ts":0,"ev":"shell","name":"a","path":"/a","kind":"sh"})");
        apply(v, a, R"({"sid":"s","seq":19,"ts":0,"ev":"shell","name":"b","path":"/b","kind":"sh"})");
        apply(v, a, R"({"sid":"s","seq":20,"ts":0,"ev":"model","endpoint":"http://c/","model":"o"})");
        apply(v, a, R"({"sid":"s","seq":21,"ts":0,"ev":"model","endpoint":"http://d/","model":"p"})");
        apply(v, a, R"({"sid":"s","seq":22,"ts":0,"ev":"mode","mode":"plan","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":23,"ts":0,"ev":"mode","mode":"bypass","by":"user"})");
        apply(v, a, R"({"sid":"s","seq":24,"ts":0,"ev":"nudges","on":1})");
        expect(t, "panels.nudges", istr(&a, v->nudges), "1");
        apply(v, a, R"({"sid":"s","seq":25,"ts":0,"ev":"nudges","on":0})");
        expect(t, "panels.nudgesoff", istr(&a, v->nudges), "-1");
        expect(t, "panels.lastseq", istr(&a, v->msgs[v->msgs.len-1].seq), "25");
        Buf marks(&a, 256);
        for (iz i = 0; i < v->msgs.len; i++) {
            ViewMsg *m = &v->msgs[i];
            if (m->role == VIEW_MARK) {
                print(&marks, m->label);
                putbyte(&marks, '=');
                print(&marks, m->text);
                print(&marks, m->from.len ? concat(&a, "@", m->from) : Str{});
                print(&marks, istr(&a, m->collapsed));
                putbyte(&marks, '|');
            }
        }
        expect(t, "panels.marks", finish(&marks),
               "Model=n@http://b/1|Renamed=Mine1|"
               "Plan mode=the agent changes nothing but its plan1|"
               "Build mode=plan mode and Bypass are off1|"
               "Shell=b@/b1|Model=p@http://d/1|"
               "Bypass mode=the agent asks nothing, inside or outside its directory1|"
               "Nudges=off, the agent may stop with work left1|");
    }

    // A steer too late for its turn stays queued through the turn's end,
    // as the engine's next record says it is a prompt now, and leaves as
    // that prompt is taken in; a stop empties the queue
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"queue","items":[{"id":1,"kind":"steer","text":"late"}]})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "panels.queuekept", istr(&a, v->queue.len*10 + v->queue[0].steer), "11");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"user","text":"late","via":"queue"})");
        expect(t, "panels.queuetaking", istr(&a, v->queue.len), "1");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"queue","items":[]})");
        expect(t, "panels.queuetaken", istr(&a, v->queue.len), "0");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"queue","items":[{"id":2,"kind":"prompt","text":"x"}]})");
        viewstopped(v);
        expect(t, "panels.queuestopped", istr(&a, v->queue.len), "0");
    }

    // Where a fork at each message cuts (viewforkat), by the engine's turn
    // numbers: turns begun by a job's end and by a manual compaction count,
    // a steer is no prompt of its own, and a queued prompt is one; the
    // records as the engine logs them, a title between a prompt and its turn
    {
        Arena a = perm;
        View *v = testview(&a);
        Str log[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"one","via":"prompt"})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"title","text":"one","by":"auto"})",
            R"({"sid":"s","seq":4,"ts":0,"ev":"turn","n":1})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"user","text":"wait","via":"steer"})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"A1"}]})",
            R"({"sid":"s","seq":7,"ts":0,"ev":"turn.end","turn":1,"why":"done"})",
            R"({"sid":"s","seq":8,"ts":0,"ev":"turn","n":2,"via":"job"})",
            R"({"sid":"s","seq":9,"ts":0,"ev":"assistant","turn":2,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"A2"}]})",
            R"({"sid":"s","seq":10,"ts":0,"ev":"turn.end","turn":2,"why":"done"})",
            R"({"sid":"s","seq":11,"ts":0,"ev":"turn","n":3,"via":"compact"})",
            R"({"sid":"s","seq":12,"ts":0,"ev":"compact","turn":3,"kind":"summary","why":"manual",)"
                R"("before":500,"after":100,"cutseq":6,"summary":"S","model":"m","ms":7})",
            R"({"sid":"s","seq":13,"ts":0,"ev":"turn.end","turn":3,"why":"done"})",
            R"({"sid":"s","seq":14,"ts":0,"ev":"user","text":"two","via":"prompt"})",
            R"({"sid":"s","seq":15,"ts":0,"ev":"turn","n":4})",
            R"({"sid":"s","seq":16,"ts":0,"ev":"assistant","turn":4,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"A4"}]})",
            R"({"sid":"s","seq":17,"ts":0,"ev":"turn.end","turn":4,"why":"done"})",
            R"({"sid":"s","seq":18,"ts":0,"ev":"user","text":"three","via":"queue"})",
            R"({"sid":"s","seq":19,"ts":0,"ev":"turn","n":5})",
            R"({"sid":"s","seq":20,"ts":0,"ev":"assistant","turn":5,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"A5"}]})",
            R"({"sid":"s","seq":21,"ts":0,"ev":"turn.end","turn":5,"why":"done"})",
        };
        for (iz i = 0; i < countof(log); i++) {
            apply(v, a, log[i]);
        }
        Buf b(&a, 256);
        for (iz i = 0; i < v->msgs.len; i++) {
            ViewMsg *m      = &v->msgs[i];
            b32      before = 0;
            i64      at     = viewforkat(v, m, &before);
            if (m->role==VIEW_USER || m->role==VIEW_ASSISTANT || m->role==VIEW_NOTE) {
                print(&b, m->role==VIEW_NOTE ? Str("note") : m->text);
                putbyte(&b, before ? '<' : '>');
                print(&b, at);
                putbyte(&b, ' ');
            }
        }
        expect(t, "panels.forkat", finish(&b),
               "one<0 wait>1 A1>1 note>2 A2>2 two<3 A4>4 three<4 A5>5 ");
    }

    // A nudge folds like a notice, named by its kind (#118)
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"nudge","kind":"todo_reminder","n":1,"cap":2,"text":"Update."})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"nudge","kind":"novel","text":"Go."})");
        expect(t, "panels.nudge",
               concat(&a, v->msgs[0].label, istr(&a, v->msgs[0].fold*10 + v->msgs[0].collapsed)),
               "To the agent: todo reminder11");
        expect(t, "panels.nudgeother", v->msgs[1].label, "To the agent: a reminder");
    }

    // A turn the session began by itself, its notice folded; liveness
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1,"via":"job"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"notice","kind":"job","job":3,"text":"Job 3 ended."})");
        expect(t, "panels.resumed", msgsshow(&a, v),
               "N:A background job ended, so the agent went on without a prompt.;N:Job 3 ended.;");
        expect(t, "panels.resumeturn", istr(&a, v->msgs[0].startsturn), "1");
        expect(t, "panels.notice", concat(&a, v->msgs[1].label, istr(&a, v->msgs[1].collapsed)),
               "To the agent: job 3 ended1");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"user","text":"wait","via":"steer"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"turn","n":2})");
        expect(t, "panels.steerturn", istr(&a, v->msgs[2].startsturn), "0");
        b32 ch = apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"queued","queue_pos":2,"queue_len":3})");
        expect(t, "panels.queued", istr(&a, ch*1000 + v->state*100 + v->queuepos*10 + v->queuelen),
               istr(&a, 1000 + LIVE_QUEUED*100 + 23));
        ch = apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"queued","queue_pos":1,"queue_len":3})");
        expect(t, "panels.queuemoved", istr(&a, ch), "1");
        apply(v, a, R"({"sid":"s","ts":0,"ev":"queue","items":[)"
                    R"({"id":4,"kind":"steer","text":"look","cut":9,"images":2},)"
                    R"({"id":5,"kind":"prompt","text":"then this"}]})");
        {
            Buf b(&a, 128);
            for (iz i = 0; i < v->queue.len; i++) {
                ViewQueued *q = &v->queue[i];
                print(&b, (i64)q->id);
                print(&b, q->steer ? Str("s") : Str("p"));
                print(&b, (i64)q->cut);
                print(&b, (i64)q->images);
                print(&b, q->text);
                print(&b, Str(";"));
            }
            expect(t, "panels.queue", finish(&b), "4s12look;5p00then this;");
        }
        ch = apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"task","tasks":2})");
        expect(t, "panels.tasks", istr(&a, ch*100 + v->state*10 + v->tasks), istr(&a, 100 + LIVE_TASK*10 + 2));
        expect(t, "panels.compacting", istr(&a, livestate("compacting")), istr(&a, LIVE_COMPACTING));
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"retry","turn":2,"attempt":1,"class":"limit",)"
                    R"("status":429,"delay_ms":0,"msg":"quota","endpoint":"u","model":"fb","fallback":1})");
        expect(t, "panels.fallback", concat(&a, v->retrymodel, istr(&a, v->fallback)), "fb1");
        expect(t, "panels.fallbacknote", v->msgs[v->msgs.len-1].text,
               "Attempt 1 failed (limit, HTTP 429): quota. Switching to fallback 1, fb.");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"retry","turn":2,"attempt":2,"class":"transient",)"
                    R"("status":503,"delay_ms":90000,"msg":"busy","endpoint":"u","model":"fb","slow":1})");
        expect(t, "panels.slow", v->msgs[v->msgs.len-1].text,
               "Attempt 2 failed (transient, HTTP 503): busy. Waiting 1 min 30 s before "
               "trying again (a slow retry), with fb.");
        expect(t, "panels.stillfb", istr(&a, v->fallback*10 + v->retryslow), "11");
        apply(v, a, R"({"sid":"s","seq":8,"ts":0,"ev":"retry","turn":2,"attempt":3,"class":"transient",)"
                    R"("status":503,"delay_ms":500,"msg":"busy","endpoint":"u","model":"m"})");
        expect(t, "panels.primary", istr(&a, v->fallback), "0");
    }

    // A skill the user invoked: /name and its args, the body folded
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","via":"prompt","skill":"pdf",)"
                    R"("args":"x.pdf","text":"<skill name=\"pdf\" dir=\"/s/pdf\">\nRead it.\n</skill>\n\nx.pdf"})");
        expect(t, "panels.skill", msgsshow(&a, v),
               "U:/pdf x.pdf;N:<skill name=\"pdf\" dir=\"/s/pdf\">\nRead it.\n</skill>;");
        expect(t, "panels.skillnote", concat(&a, v->msgs[1].label, istr(&a, v->msgs[1].collapsed)),
               "To the agent: skill pdf1");
    }

    // Text files attached: a folded note of them after the message
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","via":"prompt","text":"look",)"
                    R"("files":[{"name":"files/1-a.txt","bytes":12,"lines":2},)"
                    R"({"name":"files/2-b_c.md","bytes":5,"lines":1}]})");
        expect(t, "panels.files", msgsshow(&a, v),
               "U:look;N:- `files/1-a.txt`: 2 lines, 12 bytes\n- `files/2-b_c.md`: 1 line, "
               "5 bytes\n\nThe agent has each as its read tool shows it, before the message, "
               "and reads on from the session's folder.;");
        expect(t, "panels.filesnote", concat(&a, v->msgs[1].label, istr(&a, v->msgs[1].collapsed)),
               "Attached: a.txt, b_c.md1");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"user","via":"prompt","text":"none"})");
        expect(t, "panels.nofiles", istr(&a, v->msgs.len), "3");
        // A PDF's text is named as the PDF; a name too short is no crash
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"user","via":"prompt","text":"pdf",)"
                    R"("files":[{"name":"files/3-r.pdf.txt","bytes":9,"lines":2},)"
                    R"({"name":"f","bytes":1,"lines":1}]})");
        expect(t, "panels.pdfnote", v->msgs[v->msgs.len-1].label, "Attached: r.pdf, ");
    }

    // A prompt's folded notes (files, sessions, a skill) come after it,
    // and it still begins its turn, so it can be rewound to (#98)
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","via":"prompt","skill":"pdf",)"
                    R"("args":"x","text":"<skill name=\"pdf\">\nRead it.\n</skill>\n\nx",)"
                    R"("files":[{"name":"files/1-a.txt","bytes":1,"lines":1}],)"
                    R"("sessions":[{"sid":"t","title":"T"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        expect(t, "panels.notesturn", concat(&a, istr(&a, v->msgs.len),
                                             istr(&a, v->msgs[0].startsturn)), "41");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"turn.end","turn":1,"why":"done"})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"user","via":"prompt","skill":"pdf","text":"y"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"turn","n":2})");
        expect(t, "panels.skillturn", istr(&a, v->msgs[v->msgs.len-2].startsturn), "2");
    }

    // Instruction files, each once as last told; a task's report as
    // markdown, its subagent named; a command moved to the background
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"instructions","why":"start","files":[)"
                    R"({"path":"/w/AGENTS.md","bytes":10,"mtime":1},)"
                    R"({"path":"/w/x.md","bytes":5,"mtime":1,"importer":"/w/AGENTS.md"}],"text":"T"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"instructions","why":"changed","files":[)"
                    R"({"path":"/w/AGENTS.md","bytes":12,"mtime":2}],"skipped":["/w/y.md"]})");
        Buf b(&a, 128);
        for (iz i = 0; i < v->instr.len; i++) {
            print(&b, v->instr[i].path);
            putbyte(&b, ' ');
            print(&b, v->instr[i].why);
            putbyte(&b, ' ');
            print(&b, v->instr[i].bytes);
            putbyte(&b, ';');
        }
        expect(t, "panels.instr", finish(&b), "/w/AGENTS.md changed 12;/w/x.md start 5;");
        expect(t, "panels.instrtext", concat(&a, v->instrtext, v->skipped[0]), "T/w/y.md");

        // Memory: the index's memories as last told, hand-written lines not
        View *mv = testview(&a);
        apply(mv, a, R"({"sid":"s","seq":1,"ts":0,"ev":"memory","why":"start","dir":"/m/-w",)"
                     R"("text":"# Mine\n- [hosts](hosts.md) — Test hosts\n"})");
        apply(mv, a, R"({"sid":"s","seq":2,"ts":0,"ev":"memory","why":"saved","dir":"/m/-w",)"
                     R"("text":"# Mine\n- [hosts](hosts.md) — Test hosts\n- [b](b.md): B\n"})");
        apply(mv, a, R"({"sid":"s","seq":3,"ts":0,"ev":"notice","kind":"memory","text":"Changed"})");
        b.len = 0;
        for (iz i = 0; i < mv->mems.len; i++) {
            print(&b, mv->mems[i].name);
            putbyte(&b, '=');
            print(&b, mv->mems[i].desc);
            putbyte(&b, ';');
        }
        expect(t, "panels.mems", concat(&a, mv->memdir, finish(&b)), "/m/-whosts=Test hosts;b=B;");
        expect(t, "panels.memnotice", mv->msgs.len ? mv->msgs[mv->msgs.len-1].label : Str{},
               "To the agent: memory");

        // Every notice's header says what it is about (#134)
        apply(mv, a, R"({"sid":"s","seq":4,"ts":0,"ev":"notice","kind":"mode","mode":"plan","text":"P"})");
        apply(mv, a, R"({"sid":"s","seq":5,"ts":0,"ev":"notice","kind":"mode","mode":"bypass","text":"B"})");
        apply(mv, a, R"({"sid":"s","seq":6,"ts":0,"ev":"notice","kind":"mode","mode":"default","text":"D"})");
        apply(mv, a, R"({"sid":"s","seq":7,"ts":0,"ev":"notice","kind":"mode","text":"M"})");
        apply(mv, a, R"({"sid":"s","seq":8,"ts":0,"ev":"notice","kind":"shell","text":"S"})");
        apply(mv, a, R"({"sid":"s","seq":9,"ts":0,"ev":"notice","kind":"shell_cwd","text":"C"})");
        b.len = 0;
        for (iz i = mv->msgs.len-6; i < mv->msgs.len; i++) {
            print(&b, mv->msgs[i].label);
            putbyte(&b, ';');
        }
        expect(t, "panels.noticelabels", finish(&b),
               "To the agent: plan mode;To the agent: Bypass mode;"
               "To the agent: Build mode;To the agent: the mode;"
               "To the agent: the shell;To the agent: the shell's folder;");
        Arena tmp = carve(&a, 1<<16);
        expect(t, "panels.memsave", toolsummary(&a, tmp, "memory",
               "{\"action\":\"save\",\"name\":\"hosts\"}", "/w"), "Save hosts");
        expect(t, "panels.memforget", toolsummary(&a, tmp, "memory",
               "{\"action\":\"forget\",\"name\":\"hosts\"}", "/w"), "Forget hosts");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"t1","name":"task","args":"{\"description\":\"Look\"}"},)"
                    R"({"t":"call","id":"s1","name":"shell","args":"{\"command\":\"sleep 9\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"tool.end","call":"t1","status":"ok",)"
                    R"("text":"**Found** it.","child":"kid","ms":5})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"s1","status":"background",)"
                    R"("text":"so far","job":4,"ms":5})");
        expect(t, "panels.task", msgsshow(&a, v),
               "X[task Look ok]:**Found** it.;X[shell sleep 9 background]:sleep 9\nso far;");
        expect(t, "panels.taskmd", concat(&a, v->msgs[0].tool->child, istr(&a, v->msgs[0].md)), "kid1");
        expect(t, "panels.background", istr(&a, v->msgs[1].tool->job*10 + v->msgs[1].collapsed), "40");
    }

    // A subagent on another host: its host from the call's arguments,
    // its sid from task.host, kept by a tool.end that names none; and a
    // report from the background names its host
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"t1","name":"task","args":"{\"description\":\"Build\",\"host\":\"wsl\"}"},)"
                    R"({"t":"call","id":"t2","name":"task","args":"{\"description\":\"Here\"}"}]})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.start","call":"t1","name":"task",)"
                    R"("args":"{\"description\":\"Build\",\"host\":\"wsl\"}"})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"tool.start","call":"t2","name":"task",)"
                    R"("args":"{\"description\":\"Here\"}"})");
        ViewTool *t1 = v->msgs[0].tool;
        expect(t, "panels.farhost", concat(&a, t1->host, istr(&a, v->hostcalls)), "wsl1");
        expect(t, "panels.farunnamed", concat(&a, t1->child, "|"), "|");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"task.host","call":"t1","host":"wsl","child":"far1"})");
        expect(t, "panels.farnamed", concat(&a, t1->child, istr(&a, v->hostcalls)), "far11");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"tool.end","call":"t1","status":"error",)"
                    R"("text":"Lost.","host":"wsl","ms":5})");
        expect(t, "panels.farend", concat(&a, t1->child, t1->host), "far1wsl");
        expect(t, "panels.nothost", concat(&a, v->msgs[1].tool->host, "|"), "|");
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"notice","kind":"task","child":"far2",)"
                    R"("host":"pi","text":"The subagent finished."})");
        ViewMsg *m = &v->msgs[v->msgs.len-1];
        expect(t, "panels.farreport", concat(&a, m->from, m->fromhost), "far2pi");

        // The child's own view: its parent on another host
        View *k = testview(&a);
        apply(k, a, R"({"sid":"far1","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m",)"
                    R"("parent":"s","call":"t1","depth":1,"remote":1,"via":"wsl","distro":"Ubuntu"})");
        expect(t, "panels.farchild", concat(&a, k->parent, istr(&a, k->remote)), "s1");
    }

    // Messages between sessions: the sender's row names the target as
    // given, then by its title; a message read shows open, its sender
    // named, and linked by sid
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"m1","name":"send_message","args":"{\"to\":\"k1\",\"text\":\"hi\"}"},)"
                    R"({"t":"call","id":"m2","name":"send_message","args":"{\"to\":\"nobody\"}"}]})");
        expect(t, "panels.msgcall", msgsshow(&a, v),
               "X[send_message Message \xe2\x86\x92 k1 called]:;"
               "X[send_message Message \xe2\x86\x92 nobody called]:;");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.end","call":"m1","status":"ok",)"
                    R"("text":"Sent.","to":"k1","to_title":"Fix the build","delivery":"woke",)"
                    R"("hop":1,"ms":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"tool.end","call":"m2","status":"error",)"
                    R"("text":"Not sent.","fail":"message","ms":1})");
        expect(t, "panels.msgsent", msgsshow(&a, v),
               "X[send_message Message \xe2\x86\x92 Fix the build ok]:Sent.;"
               "X[send_message Message \xe2\x86\x92 nobody error]:Not sent.;");
        expect(t, "panels.msgtarget", concat(&a, v->msgs[0].tool->child, "|"), "k1|");
        expect(t, "panels.msgnotarget", concat(&a, v->msgs[1].tool->child, "|"), "|");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"notice","kind":"message","from":"k1",)"
                    R"("from_title":"Fix the build","hop":2,"text":"Message from another session"})");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"notice","kind":"message",)"
                    R"("from_title":"","hop":1,"text":"Imported"})");
        ViewMsg *m = &v->msgs[2];
        expect(t, "panels.msgnote", concat(&a, concat(&a, m->label, "|"),
               concat(&a, m->from, istr(&a, m->fold*10 + m->collapsed))),
               "Message from Fix the build|k110");
        m = &v->msgs[3];
        expect(t, "panels.msgnofrom", concat(&a, concat(&a, m->label, "|"), m->from),
               "Message from another session|");
        // A subagent's report from the background, and the turn it began
        apply(v, a, R"({"sid":"s","seq":6,"ts":0,"ev":"turn","n":2,"via":"task"})");
        apply(v, a, R"({"sid":"s","seq":7,"ts":0,"ev":"notice","kind":"task","child":"k2",)"
                    R"("child_title":"Slow child","text":"The subagent finished."})");
        m = &v->msgs[4];
        expect(t, "panels.bgturn", concat(&a, m->label, istr(&a, m->startsturn)),
               "Resumed by itself2");
        m = &v->msgs[5];
        expect(t, "panels.bgreport", concat(&a, concat(&a, m->label, "|"),
               concat(&a, m->from, istr(&a, m->fromkid*10 + m->collapsed))),
               "To the agent: the report of Slow child|k211");
    }
}

// Reasoning as each message has it: f folded, o open or h hidden, then
// * if the user chose, ~ if provisional, its characters/words and its
// seconds.
static Str thinkshow(Arena *a, View *v)
{
    Buf b(a, 128);
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->role != VIEW_THINK) {
            continue;
        }
        print(&b, msghidden(v, m) ? Str("h") : m->collapsed && m->peek ? Str("t") :
                  m->collapsed ? Str("f") : Str("o"));
        if (m->chosen) putbyte(&b, '*');
        if (m->prov)   putbyte(&b, '~');
        putbyte(&b, ' ');
        print(&b, m->chars);
        putbyte(&b, '/');
        print(&b, m->words);
        putbyte(&b, ' ');
        print(&b, (m->ts1 - m->ts0)/1000);
        putbyte(&b, ';');
    }
    return finish(&b);
}

// Words counted delta by delta, as reasoning streams, against the count
// of the whole text at once, as a loaded session has it.
// A rewind of the conversation (cut) hides what it took out behind a
// card with an Undo, the todo list back as it was; an undo (uncut)
// shows it all again; the Undo goes as a turn begins; a fork before a
// prompt after a cut passes over the turns cut; and the export leaves
// them out.
static void test_viewcuts(Test *t)
{
    Arena a = t->perm;
    View *v = testview(&a);
    Str log[] = {
        R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","model":"m"})",
        R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"one","via":"prompt"})",
        R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})",
        R"({"sid":"s","seq":4,"ts":0,"ev":"todo","items":[{"content":"x","status":"pending"}]})",
        R"({"sid":"s","seq":5,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
            R"("blocks":[{"t":"text","text":"A1"}]})",
        R"({"sid":"s","seq":6,"ts":0,"ev":"turn.end","turn":1,"why":"done"})",
        R"({"sid":"s","seq":7,"ts":0,"ev":"user","text":"two\nmore","via":"prompt"})",
        R"({"sid":"s","seq":8,"ts":0,"ev":"turn","n":2})",
        R"({"sid":"s","seq":9,"ts":0,"ev":"todo","items":[{"content":"y","status":"done"}]})",
        R"({"sid":"s","seq":10,"ts":0,"ev":"snap","call":"c","path":"/w/f","snap":"snap/1",)"
            R"("existed":0})",
        R"({"sid":"s","seq":11,"ts":0,"ev":"assistant","turn":2,"attempt":1,)"
            R"("blocks":[{"t":"text","text":"A2"}]})",
        R"({"sid":"s","seq":12,"ts":0,"ev":"turn.end","turn":2,"why":"done"})",
        R"({"sid":"s","seq":13,"ts":0,"ev":"cut","turn":2,"last":2,"from":7,"files":1})",
        R"({"sid":"s","seq":14,"ts":0,"ev":"snap","call":"","path":"/w/f","snap":"snap/2",)"
            R"("existed":1,"cut":13})",
        R"({"sid":"s","seq":15,"ts":0,"ev":"rewind","to":2,"cut":13,"undone":["snap/1"],)"
            R"("files":[{"path":"/w/f","result":"removed"}]})",
    };
    for (iz i = 0; i < countof(log); i++) {
        apply(v, a, log[i]);
    }
    auto shown = [&]() {
        Buf b(&a, 256);
        for (iz i = 0; i < v->msgs.len; i++) {
            ViewMsg *m = &v->msgs[i];
            if (msghidden(v, m)) continue;
            print(&b, b.len ? Str(" ") : Str(""));
            print(&b, m->role==VIEW_REWIND ? concat(&a, "[", m->card->kind) : cut(m->text, '\n').head);
            print(&b, m->role==VIEW_REWIND ? Str("]") : Str(""));
        }
        print(&b, " todo=");
        print(&b, v->todos.len ? v->todos[0].content : Str("-"));
        print(&b, " snaps=");
        print(&b, (i64)v->snaps.len);
        print(&b, v->snaps.len && v->snaps[0].undone ? Str("u") : Str(""));
        return finish(&b);
    };
    ViewMsg *card = &v->msgs[v->msgs.len-1];
    expect(t, "cut shown", shown(), "one A1 [cut] todo=x snaps=1u");
    expect(t, "cut card", concat(&a, istr(&a, card->card->count),
           concat(&a, istr(&a, card->card->conflicts), istr(&a, cutundoable(v, card->card)))),
           "101");
    expect(t, "cut text", istr(&a, find(card->text, "`two`")>=0 && find(card->text, "removed")>=0), "1");
    Buf ex(&a, 4096);
    viewexport(&ex, v, "s", 0, 0, 0);
    expect(t, "cut export", istr(&a, find(finish(&ex), "A2")<0 && find(finish(&ex), "A1")>=0), "1");

    // Undone: all of it back, the card gone, the snapshot counted again
    apply(v, a, R"({"sid":"s","seq":16,"ts":0,"ev":"uncut","cut":13,"files":[{"path":"/w/f",)"
                R"("result":"restored"}],"undone":["snap/2"],"redone":["snap/1"]})");
    expect(t, "uncut shown", shown(), "one A1 two A2 todo=y snaps=1");

    // Cut again, then a turn: the Undo goes, and a fork before the new
    // prompt cuts after turn 1
    apply(v, a, R"({"sid":"s","seq":17,"ts":0,"ev":"cut","turn":2,"last":2,"from":7})");
    card = &v->msgs[v->msgs.len-1];
    expect(t, "recut undoable", istr(&a, cutundoable(v, card->card)), "1");
    apply(v, a, R"({"sid":"s","seq":18,"ts":0,"ev":"user","text":"three","via":"prompt"})");
    apply(v, a, R"({"sid":"s","seq":19,"ts":0,"ev":"turn","n":3})");
    expect(t, "recut after a turn", istr(&a, cutundoable(v, card->card)), "0");
    expect(t, "recut shown", shown(), "one A1 [cut] three todo=x snaps=1");
    b32 before = 0;
    i64 at     = viewforkat(v, &v->msgs[v->msgs.len-1], &before);
    expect(t, "recut fork", istr(&a, at), "1");
}

static void test_viewwords(Test *t)
{
    Arena perm = t->perm;
    struct {
        Str  name;
        Str  parts[4];
        i64  want;
    } tests[] = {
        {"empty",    {""}, 0},
        {"one",      {"word"}, 1},
        {"split",    {"wo", "rd"}, 1},
        {"splits",   {"a", "b", "c", "d"}, 1},
        {"between",  {"one", " ", "two"}, 2},
        {"spaceend", {"one ", "two"}, 2},
        {"spacebeg", {"one", " two"}, 2},
        {"leading",  {"  \n one"}, 1},
        {"trailing", {"one two  ", " \n"}, 2},
        {"blank",    {" ", "\t", "\n"}, 0},
        {"lines",    {"one\ntwo\r\nthree"}, 3},
        {"tabs",     {"one\ttwo\t", "\tthree"}, 3},
        {"utf8",     {"caf\xc3\xa9 na\xc3\xafve"}, 2},
        {"utf8split",{"caf\xc3", "\xa9 \xe6\x97", "\xa5\xe6\x9c\xac"}, 2},
        {"cjk",      {"\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e"}, 1},
    };
    for (iz i = 0; i < countof(tests); i++) {
        Arena a      = perm;
        Str   whole  = {};
        b32   inword = 0;
        i64   n      = 0;
        for (iz j = 0; j < countof(tests[i].parts); j++) {
            n    += countwords(tests[i].parts[j], &inword);
            whole = concat(&a, whole, tests[i].parts[j]);
        }
        b32 inall = 0;
        Str name  = concat(&a, "words.", tests[i].name);
        expect(t, name, istr(&a, n), istr(&a, tests[i].want));
        expect(t, concat(&a, name, ".whole"), istr(&a, countwords(whole, &inall)),
               istr(&a, tests[i].want));
    }

    // Through the view: a word split across deltas counts once, and the
    // commit, counted from its whole text, agrees
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})");
        apply(v, a, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":" Weig"})");
        apply(v, a, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"hing it"})");
        apply(v, a, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"\n\tup. "})");
        expect(t, "words.streamed", thinkshow(&a, v), "f~ 18/3 0;");
        apply(v, a, R"({"sid":"s","seq":4,"ts":2000,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"think","text":" Weighing it\n\tup. "},{"t":"text","text":"Hi"}]})");
        expect(t, "words.committed", thinkshow(&a, v), "f 18/3 0;");
    }
}

// The work's numbers, and each agent message's turn work
static Str workshow(Arena *a, View *v)
{
    ViewWork *w = &v->work;
    i64 n[] = {w->model, w->first, w->genms, w->genout, w->tools, w->tasks,
               w->compact, w->in, w->out, w->cached, w->requests};
    Buf b(a, 256);
    for (iz i = 0; i < countof(n); i++) {
        print(&b, i ? Str("/") : Str(""));
        print(&b, n[i]);
    }
    for (iz i = 0; i < v->msgs.len; i++) {
        if (v->msgs[i].role == VIEW_ASSISTANT) {
            print(&b, " A");
            print(&b, v->msgs[i].worked);
        }
    }
    return finish(&b);
}

static void test_viewwork(Test *t)
{
    Arena perm = t->perm;
    // Two subagents at once, then a read after a 100 s ask: the calls
    // that overlap count once, the ask not at all; the requests by their
    // ms, before and after the first token
    Str recs[] = {
        R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})",
        R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
        R"({"sid":"s","seq":3,"ts":3000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"On it."},)"
        R"({"t":"call","id":"c1","name":"task","args":"{}"},)"
        R"({"t":"call","id":"c2","name":"task","args":"{}"},)"
        R"({"t":"call","id":"c3","name":"read","args":"{}"}],)"
        R"("usage":{"in":1000,"out":100,"cached":800},"ms":3000,"first_ms":1000})",
        R"({"sid":"s","seq":4,"ts":13000,"ev":"tool.end","call":"c2","status":"ok","text":"b","ms":10000})",
        R"({"sid":"s","seq":5,"ts":23000,"ev":"tool.end","call":"c1","status":"ok","text":"a","ms":20000})",
        R"({"sid":"s","seq":6,"ts":125000,"ev":"tool.end","call":"c3","status":"ok","text":"r","ms":2000})",
        R"({"sid":"s","seq":7,"ts":130000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"Done."}],)"
        R"("usage":{"in":2000,"out":300,"cached":1500},"ms":5000,"first_ms":2000})",
        R"({"sid":"s","seq":8,"ts":130000,"ev":"turn.end","turn":1,"why":"done"})",
        // A second turn, logged before first_ms: no split, no rate
        R"({"sid":"s","seq":9,"ts":200000,"ev":"user","text":"again"})",
        R"({"sid":"s","seq":10,"ts":200000,"ev":"turn","n":2})",
        R"({"sid":"s","seq":11,"ts":204000,"ev":"assistant","turn":2,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"Again."}],"usage":{"in":10,"out":5,"cached":0},"ms":4000})",
        R"({"sid":"s","seq":12,"ts":204000,"ev":"turn.end","turn":2,"why":"done"})",
    };
    Arena a = perm;
    View *v = testview(&a);
    for (Str r : recs) {
        apply(v, a, r);
    }
    expect(t, "work", workshow(&a, v),
           "12000/3000/5000/400/22000/20000/0/3010/405/2300/3 A0 A30000 A4000");
}

// Messages only (#142): each row's letter, ^ where a run begins, h hidden.
static Str briefshow(Arena *a, View *v)
{
    viewtops(v, 400, 8, 16);
    Buf b(a, 64);
    static char const roles[] = "UATXNKCRM";
    for (iz i = 0; i < v->msgs.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        putbyte(&b, (u8)roles[v->msgs[i].role]);
        print(&b, runhead(v, i) ? Str("^") : Str(""));
        print(&b, msghidden(v, &v->msgs[i]) ? Str("h") : Str(""));
    }
    return finish(&b);
}

static void test_viewbrief(Test *t)
{
    Arena perm = t->perm;
    Str recs[] = {
        R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})",
        R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
        R"({"sid":"s","seq":3,"ts":3000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"think","text":"hmm"},{"t":"text","text":"Looking."},)"
        R"({"t":"call","id":"c1","name":"write","args":"{\"path\":\"src/a.c\",\"content\":\"x\"}"}]})",
        R"({"sid":"s","seq":4,"ts":4000,"ev":"tool.end","call":"c1","status":"ok","text":"ok"})",
        R"({"sid":"s","seq":5,"ts":5000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"Done."}]})",
        R"({"sid":"s","seq":6,"ts":5000,"ev":"turn.end","turn":1,"why":"done"})",
        R"({"sid":"s","seq":7,"ts":6000,"ev":"user","text":"again"})",
        R"({"sid":"s","seq":8,"ts":6000,"ev":"turn","n":2})",
        R"({"sid":"s","seq":9,"ts":7000,"ev":"assistant","turn":2,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"Again."}]})",
        R"({"sid":"s","seq":10,"ts":7000,"ev":"turn.end","turn":2,"why":"done"})",
    };
    Arena a = perm;
    View *v = testview(&a);
    for (Str r : recs) {
        apply(v, a, r);
    }
    expect(t, "brief.off", briefshow(&a, v), "U T A X A U A");

    // The first turn's work, reasoning, a message along the way and a
    // call, is one run; the second turn has none
    viewbrief(v, 1);
    expect(t, "brief.on", briefshow(&a, v), "U T^h Ah Xh A U A");
    expect(t, "brief.summary", runsummary(&a, v, 1), "1 tool call, 1 message \xc2\xb7 edited a.c");

    // Copy takes what shows
    selall(v);
    expect(t, "brief.copy", copysel(v, &a, COPY_TEXT), "go\n\nDone.\n\nagain\n\nAgain.");

    // Opened in place, then closed, its rows laid out while hidden
    Measure ms = fixedmeasure();
    msglayout(v, 2, &ms, 400, 1);
    togglerun(v, 1);
    expect(t, "brief.open", briefshow(&a, v), "U T^ A X A U A");
    msglayout(v, 2, &ms, 400, 1);
    expect(t, "brief.laidout", istr(&a, v->msgs[2].h > 0), "1");
    togglerun(v, 1);
    expect(t, "brief.closed", briefshow(&a, v), "U T^h Ah Xh A U A");

    // A third turn at work: its reasoning is the run, the line says so
    apply(v, a, R"({"sid":"s","seq":11,"ts":8000,"ev":"user","text":"more"})");
    apply(v, a, R"({"sid":"s","seq":12,"ts":8000,"ev":"turn","n":3})");
    apply(v, a, R"({"sid":"s","ts":9000,"ev":"delta","turn":3,"attempt":1,"kind":"think","text":"so"})");
    expect(t, "brief.live", briefshow(&a, v), "U T^h Ah Xh A U A U T^h");
    expect(t, "brief.livesum", runsummary(&a, v, 8), "Reasoning \xc2\xb7 now thinking\xe2\x80\xa6");

    // Its answer streams: held back a moment, lest a call follow, then
    // shown, the reasoning before it a run
    apply(v, a, R"({"sid":"s","ts":9500,"ev":"delta","turn":3,"attempt":1,"kind":"text","text":"Here"})");
    expect(t, "brief.held", briefshow(&a, v), "U T^h Ah Xh A U A U T^h Ah");
    expect(t, "brief.heldnext", istr(&a, viewsettle(v, 9999)), "10000");
    expect(t, "brief.stillheld", briefshow(&a, v), "U T^h Ah Xh A U A U T^h Ah");
    viewsettle(v, 10000);
    expect(t, "brief.answer", briefshow(&a, v), "U T^h Ah Xh A U A U T^h A");

    viewbrief(v, 0);
    expect(t, "brief.back", briefshow(&a, v), "U T A X A U A U T A");

    // A message that a call follows within the moment is a step along
    // the way, never shown as an answer; shown at once without messages
    // only, and one from a replay, long past, shows at once
    {
        Arena a2 = a;
        View *w  = testview(&a2);
        viewbrief(w, 1);
        apply(w, a2, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})");
        apply(w, a2, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        apply(w, a2, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"Let me look."})");
        expect(t, "brief.step.held", briefshow(&a2, w), "U Ah");
        viewbrief(w, 0);
        expect(t, "brief.step.all", briefshow(&a2, w), "U A");
        viewbrief(w, 1);
        apply(w, a2, R"({"sid":"s","ts":1200,"ev":"delta","turn":1,"attempt":1,"kind":"args",)"
                     R"("block":1,"id":"c1","name":"read","text":""})");
        expect(t, "brief.step.run", briefshow(&a2, w), "U A^h Xh");
        viewsettle(w, 1500);
        expect(t, "brief.step.after", briefshow(&a2, w), "U A^h Xh");
        viewsettle(w, 99999);
        apply(w, a2, R"({"sid":"s","ts":2000,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"Old."})");
        viewsettle(w, 99999);
        expect(t, "brief.step.past", briefshow(&a2, w), "U A^h Xh A");
    }

    // A chat ([role] kind): messages only from the start, no lines for
    // the work, each message once whole, with dots while one is written
    // for longer than a moment
    {
        Arena a2 = perm;
        View *w  = testview(&a2);
        Str   sess = R"({"sid":"s","seq":1,"ts":0,"ev":"session","cwd":"/w","role":"miranda",)"
                     R"("name":"Miranda Vale","kind":"chat"})";
        apply(w, a2, sess);
        expect(t, "chat.brief", istr(&a2, w->chat*10 + w->brief), "11");
        expect(t, "chat.name", agentname(w), "Miranda Vale");
        View *old = testview(&a2);  // as recorded at first
        apply(old, a2, R"({"sid":"s","seq":1,"ts":0,"ev":"session","chat":1})");
        expect(t, "chat.old", istr(&a2, old->chat*10 + old->brief), "11");
        w->busy = 1;
        apply(w, a2, R"({"sid":"s","seq":2,"ts":0,"ev":"user","text":"hi"})");
        apply(w, a2, R"({"sid":"s","seq":3,"ts":0,"ev":"turn","n":1})");
        apply(w, a2, R"({"sid":"s","ts":900,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"hm"})");
        expect(t, "chat.think", briefshow(&a2, w), "U Th");
        apply(w, a2, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"\n"})");
        viewsettle(w, 1500);
        expect(t, "chat.blank", istr(&a2, viewtyping(w)), "0");
        apply(w, a2, R"({"sid":"s","ts":1600,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"hang on"})");
        expect(t, "chat.typing", istr(&a2, viewtyping(w)), "1");
        expect(t, "chat.unseen", briefshow(&a2, w), "U Th Ah");
        viewbrief(w, 0);
        expect(t, "chat.all", briefshow(&a2, w), "U T A");
        expect(t, "chat.all.typing", istr(&a2, viewtyping(w)), "0");
        viewbrief(w, 1);

        // A call begins: the message before it is whole, so it is sent
        apply(w, a2, R"({"sid":"s","ts":1700,"ev":"delta","turn":1,"attempt":1,"kind":"args",)"
                     R"("block":2,"id":"c1","name":"read","text":""})");
        expect(t, "chat.whole", briefshow(&a2, w), "U Th A Xh");
        expect(t, "chat.whole.typing", istr(&a2, viewtyping(w)), "0");
        apply(w, a2, R"({"sid":"s","seq":4,"ts":1800,"ev":"assistant","turn":1,"attempt":1,)"
                     R"("blocks":[{"t":"think","text":"hm"},{"t":"text","text":"\nhang on"},)"
                     R"({"t":"call","id":"c1","name":"read","args":"{\"path\":\"a\"}"}]})");
        apply(w, a2, R"({"sid":"s","seq":5,"ts":1900,"ev":"tool.end","call":"c1","status":"ok","text":"ok"})");
        expect(t, "chat.kept", briefshow(&a2, w), "U Th A Xh");

        // Laid out while hidden, the call's row has its output once shown
        Measure ms = fixedmeasure();
        w->msgs[3].collapsed = 0;
        msglayout(w, 3, &ms, 400, 1);
        viewbrief(w, 0);
        viewtops(w, 400, 8, 16);
        msglayout(w, 3, &ms, 400, 1);
        expect(t, "chat.laidout", istr(&a2, w->msgs[3].h > 0), "1");
        viewbrief(w, 1);

        // Within the moment no dots, as a call may follow
        apply(w, a2, R"({"sid":"s","ts":2000,"ev":"delta","turn":1,"attempt":2,"kind":"text","text":"Here"})");
        expect(t, "chat.moment", istr(&a2, viewtyping(w)), "0");
        expect(t, "chat.moment.next", istr(&a2, viewsettle(w, 2499)), "2500");
        viewsettle(w, 2500);
        expect(t, "chat.after", istr(&a2, viewtyping(w)), "1");

        // A failed attempt's message goes, its dots too, and an empty
        // response shows nothing
        fadeprov(w);
        expect(t, "chat.failed", istr(&a2, viewtyping(w)), "0");
        expect(t, "chat.failed.rows", briefshow(&a2, w), "U Th A Xh Ah");
        apply(w, a2, R"({"sid":"s","seq":6,"ts":3000,"ev":"assistant","turn":1,"attempt":3,)"
                     R"("blocks":[{"t":"text","text":"\n"}]})");
        apply(w, a2, R"({"sid":"s","seq":7,"ts":3000,"ev":"turn.end","turn":1,"why":"done"})");
        expect(t, "chat.empty", briefshow(&a2, w), "U Th A Xh Ah");

        // The user's choice outlasts the record's coming again (a resync)
        viewbrief(w, 0);
        w->lastseq = 0;
        apply(w, a2, sess);
        expect(t, "chat.again", istr(&a2, w->chat*10 + w->brief), "10");
        Buf ex(&a2, 4096);
        viewexport(&ex, w, "s", 1, 0, 0);
        Str md = finish(&ex);
        expect(t, "chat.export", istr(&a2, (find(md, "\n## Miranda Vale\n")>=0)*10 +
                                           (find(md, "Agent")>=0)), "10");
    }

    // Plans turned down are work, but for one answered in the user's own
    // words; an accepted plan shows. A compaction is work too, between
    // turns a run of its own, and its line tells of it.
    a = perm;
    v = testview(&a);
    Str plans[] = {
        R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"plan it"})",
        R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
        R"({"sid":"s","seq":3,"ts":1000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"call","id":"p1","name":"exit_plan_mode","args":"{}"}]})",
        R"({"sid":"s","seq":4,"ts":1000,"ev":"ask","req":"p1/ask","call":"p1","kind":"plan",)"
        R"("tool":"exit_plan_mode","detail":"# One","deadline":0})",
        R"({"sid":"s","seq":5,"ts":2000,"ev":"answer","req":"p1/ask","decision":"deny","by":"user"})",
        R"({"sid":"s","seq":6,"ts":2000,"ev":"tool.end","call":"p1","status":"error","text":"no"})",
        R"({"sid":"s","seq":7,"ts":3000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"call","id":"p2","name":"exit_plan_mode","args":"{}"}]})",
        R"({"sid":"s","seq":8,"ts":3000,"ev":"ask","req":"p2/ask","call":"p2","kind":"plan",)"
        R"("tool":"exit_plan_mode","detail":"# Two","deadline":0})",
        R"({"sid":"s","seq":9,"ts":4000,"ev":"answer","req":"p2/ask","decision":"deny","by":"user",)"
        R"("note":"smaller"})",
        R"({"sid":"s","seq":10,"ts":4000,"ev":"tool.end","call":"p2","status":"error","text":"no"})",
        R"({"sid":"s","seq":11,"ts":5000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"call","id":"p3","name":"exit_plan_mode","args":"{}"}]})",
        R"({"sid":"s","seq":12,"ts":5000,"ev":"ask","req":"p3/ask","call":"p3","kind":"plan",)"
        R"("tool":"exit_plan_mode","detail":"# Three","deadline":0})",
        R"({"sid":"s","seq":13,"ts":6000,"ev":"answer","req":"p3/ask","decision":"allow","by":"user"})",
        R"({"sid":"s","seq":14,"ts":6000,"ev":"tool.end","call":"p3","status":"ok","text":"go"})",
        R"({"sid":"s","seq":15,"ts":7000,"ev":"assistant","turn":1,"attempt":1,)"
        R"("blocks":[{"t":"text","text":"Planned."}]})",
        R"({"sid":"s","seq":16,"ts":7000,"ev":"turn.end","turn":1,"why":"done"})",
        R"({"sid":"s","seq":17,"ts":8000,"ev":"turn","n":2,"via":"compact"})",
        R"({"sid":"s","seq":18,"ts":8000,"ev":"compact","turn":2,"kind":"summary","why":"manual",)"
        R"("before":500,"after":100,"summary":"S","model":"m","ms":7})",
        R"({"sid":"s","seq":19,"ts":9000,"ev":"turn.end","turn":2,"why":"done"})",
    };
    for (Str r : plans) {
        apply(v, a, r);
    }
    viewbrief(v, 1);
    expect(t, "brief.plans", briefshow(&a, v), "U X^h Kh Xh K X^h K A C^h");
    expect(t, "brief.planwork", runsummary(&a, v, 1), "2 tool calls, 2 failed");
    expect(t, "brief.compacted", runsummary(&a, v, (i32)v->msgs.len-1), "Compacted");

    // A turn in letters: a call to write (w), read (r), todo_write (t) or
    // job_kill (k), an agent's last message (A), or one with a todo_write
    // (a), and nudges about the todo list (!), jobs (?) or work announced
    // (>). A report stays an answer when a nudge about the list, or about
    // jobs, brings no more work than tidying up, whatever else the agent
    // says then; with more work it is one along the way
    struct {
        Str name;
        Str turn;
        Str want;
    } nudged[] = {
        {"ticked", "wA!t",     "U X^h A N^h Xh"},
        {"read",   "wA!rt",    "U X^h A N^h Xh Xh"},
        {"aside",  "wA!a",     "U X^h A N^h Ah Xh"},
        {"said",   "wA!tA",    "U X^h A N^h Xh A"},
        {"twice",  "wA!tA!t",  "U X^h A N^h Xh A N^h Xh"},
        {"worked", "wA!wtA",   "U X^h Ah Nh Xh Xh A"},
        {"later",  "wA!wA!t",  "U X^h Ah Nh Xh A N^h Xh"},
        {"jobs",   "wA?k",     "U X^h A N^h Xh"},
        {"other",  "wA>A",     "U X^h Ah Nh A"},
        {"before", "A!wAUA!t", "U A^h Nh Xh A U A N^h Xh"},
    };
    for (iz i = 0; i < countof(nudged); i++) {
        a = perm;
        v = testview(&a);
        apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})");
        apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
        for (iz k = 0; k < nudged[i].turn.len; k++) {
            u8    c = nudged[i].turn[k];
            Arena b = a;
            Buf   r(&b, 512);
            print(&r, R"({"sid":"s","ts":1000,"seq":)");
            print(&r, (i64)k + 3);
            if (c=='!' || c=='?' || c=='>') {
                print(&r, R"(,"ev":"nudge","n":1,"cap":3,"text":"Well?","kind":")");
                print(&r, c=='!' ? Str("todo") : c=='?' ? Str("held") : Str("stop"));
                print(&r, R"("})");
            } else if (c == 'U') {
                print(&r, R"(,"ev":"user","text":"more"})");
            } else {
                print(&r, R"(,"ev":"assistant","turn":1,"attempt":1,"blocks":[)");
                if (c=='A' || c=='a') {
                    print(&r, R"({"t":"text","text":"Done."})");
                    print(&r, c=='a' ? Str(",") : Str(""));
                }
                if (c != 'A') {
                    print(&r, R"({"t":"call","args":"{}","id":"c)");
                    print(&r, (i64)k);
                    print(&r, R"(","name":")");
                    print(&r, c=='w' ? Str("write") : c=='r' ? Str("read") :
                              c=='k' ? Str("job_kill") : Str("todo_write"));
                    print(&r, R"("})");
                }
                print(&r, "]}");
            }
            apply(v, b, finish(&r));
        }
        viewbrief(v, 1);
        expect(t, concat(&a, "brief.nudged.", nudged[i].name), briefshow(&a, v), nudged[i].want);
    }

    // And it shows all along, while the agent thinks over the nudge
    a = perm;
    v = testview(&a);
    apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})");
    apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
    apply(v, a, R"({"sid":"s","seq":3,"ts":1000,"ev":"assistant","turn":1,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"Done."}]})");
    viewbrief(v, 1);
    apply(v, a, R"({"sid":"s","seq":4,"ts":1000,"ev":"nudge","kind":"todo","n":1,"cap":3,"text":"?"})");
    expect(t, "brief.nudged.now", briefshow(&a, v), "U A N^h");
    apply(v, a, R"({"sid":"s","ts":2000,"ev":"delta","turn":1,"attempt":2,"kind":"think","text":"so"})");
    expect(t, "brief.nudged.live", briefshow(&a, v), "U A N^h Th");
}

// An agent message's time: its last delta while it streams, through a
// call's arguments streaming after it, then its record's on commit.
static void test_viewmsgtime(Test *t)
{
    Arena a = t->perm;
    View *v = testview(&a);
    apply(v, a, R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi"})");
    apply(v, a, R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})");
    apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})");
    apply(v, a, R"({"sid":"s","ts":5000,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"Let me"})");
    apply(v, a, R"({"sid":"s","ts":5200,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":" look."})");
    apply(v, a, R"({"sid":"s","ts":5300,"ev":"delta","turn":1,"attempt":1,"kind":"args",)"
                R"("block":1,"id":"c1","name":"read","text":"{"})");
    apply(v, a, R"({"sid":"s","ts":8000,"ev":"delta","turn":1,"attempt":1,"kind":"args",)"
                R"("block":1,"text":"}"})");
    auto when = [&](Str name, i64 want) {
        i64 got = -1;
        for (iz i = 0; i < v->msgs.len; i++) {
            got = v->msgs[i].role==VIEW_ASSISTANT ? v->msgs[i].ts : got;
        }
        Buf gb(&a, 32);
        Buf wb(&a, 32);
        print(&gb, got);
        print(&wb, want);
        expect(t, name, finish(&gb), finish(&wb));
    };
    when("msgtime.streamed", 5200);
    apply(v, a, R"({"sid":"s","seq":4,"ts":9000,"ev":"assistant","turn":1,"attempt":1,)"
                R"("blocks":[{"t":"text","text":"Let me look."},{"t":"call","id":"c1","name":"read","args":"{}"}]})");
    when("msgtime.committed", 9000);
}

static void test_viewthinking(Test *t)
{
    Arena perm = t->perm;
    Str   user = R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"hi"})";
    Str   turn = R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})";
    Str   att  = R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})";
    Str   d1   = R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"Hm, café"})";
    Str   d2   = R"({"sid":"s","ts":4500,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":" ok"})";
    Str   d3   = R"({"sid":"s","ts":5000,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"Hi"})";
    Str   done = R"({"sid":"s","seq":4,"ts":6000,"ev":"assistant","turn":1,"attempt":1,)"
                 R"("blocks":[{"t":"think","text":"Hm, café ok"},{"t":"text","text":"Hi"}]})";

    // Each setting, streamed then committed: folded from the first delta
    // (fold), open throughout (open), hidden (hide), or folded once the
    // answer began (tail); counted in code points, and timed from the
    // first delta to the last
    Str want[][2] = {
        {"f~ 11/3 3;", "f 11/3 3;"},
        {"o~ 11/3 3;", "o 11/3 3;"},
        {"h~ 11/3 3;", "h 11/3 3;"},
        {"f~ 11/3 3;", "f 11/3 3;"},
    };
    static_assert(countof(want) == THINK_COUNT);
    for (i32 mode = 0; mode < THINK_COUNT; mode++) {
        Arena a = perm;
        View *v = testview(&a);
        viewthink(v, mode);
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, d1);
        apply(v, a, d2);
        apply(v, a, d3);
        Str name = concat(&a, "thinking.", thinknames[mode]);
        expect(t, concat(&a, name, ".streamed"), thinkshow(&a, v), want[mode][0]);
        apply(v, a, done);
        expect(t, concat(&a, name, ".committed"), thinkshow(&a, v), want[mode][1]);
        expect(t, concat(&a, name, ".msgs"), msgsshow(&a, v), "U:hi;T:Hm, caf\xc3\xa9 ok;A:Hi;");
    }

    // Opened by the user while it streams, it stays open through more
    // deltas, its commit, and settings that fold everything else
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, d1);
        togglemsg(v, 1);
        apply(v, a, d2);
        expect(t, "thinking.opened", thinkshow(&a, v), "o*~ 11/3 3;");
        apply(v, a, d3);
        apply(v, a, done);
        expect(t, "thinking.keptopen", thinkshow(&a, v), "o* 11/3 3;");
        viewthink(v, THINK_HIDE);
        expect(t, "thinking.hidden", thinkshow(&a, v), "h* 11/3 3;");
        viewthink(v, THINK_FOLD);
        expect(t, "thinking.backopen", thinkshow(&a, v), "o* 11/3 3;");
        // Closed by the user under open, it stays closed
        viewthink(v, THINK_OPEN);
        togglemsg(v, 1);
        viewthink(v, THINK_FOLD);
        viewthink(v, THINK_OPEN);
        expect(t, "thinking.keptclosed", thinkshow(&a, v), "f* 11/3 3;");
    }

    // A response's reasoning in two parts, the second opened: the commit
    // gives each its own by their order, and a snapshot does too
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, R"({"sid":"s","ts":1000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"one"})");
        apply(v, a, R"({"sid":"s","ts":2000,"ev":"delta","turn":1,"attempt":1,"kind":"args","block":1,"id":"c1","name":"read","text":"{}"})");
        apply(v, a, R"({"sid":"s","ts":3000,"ev":"delta","turn":1,"attempt":1,"kind":"think","text":"two"})");
        togglemsg(v, 3);
        expect(t, "thinking.two", thinkshow(&a, v), "f~ 3/1 0;o*~ 3/1 0;");
        apply(v, a, R"({"sid":"s","ts":5000,"ev":"snapshot","turn":1,"attempt":1,"blocks":[)"
                    R"({"block":0,"kind":"think","text":"one"},{"block":1,"kind":"args","id":"c1","name":"read","text":"{}"},)"
                    R"({"block":2,"kind":"think","text":"two!"}]})");
        expect(t, "thinking.snapshot", thinkshow(&a, v), "f~ 3/1 0;o*~ 4/1 0;");
        apply(v, a, R"({"sid":"s","seq":4,"ts":6000,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"think","text":"one"},{"t":"call","id":"c1","name":"read","args":"{}"},)"
                    R"({"t":"think","text":"two!"}]})");
        expect(t, "thinking.twocommitted", thinkshow(&a, v), "f 3/1 0;o* 4/1 0;");
    }

    // Tail: reasoning shows its tail while it is the stream, as tall as
    // its text up to the window, and folds a moment after the answer
    // begins, as tall as it was meanwhile, through its commit. The
    // session's toggle opens it and gives it back. Ctrl+click (viewpeek)
    // tails one that streams, or folds its tail, under any setting, and
    // leaves one that doesn't alone.
    {
        Arena   a  = perm;
        View   *v  = testview(&a);
        Measure ms = fixedmeasure();
        viewthink(v, THINK_TAIL);
        viewpeekh(v, 30);
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, d1);
        expect(t, "tail.streaming", thinkshow(&a, v), "t~ 8/2 0;");
        msglayout(v, 1, &ms, 400, 1);
        f32 one = v->msgs[1].h;
        expect(t, "tail.short", istr(&a, one>0 && one<30), "1");
        apply(v, a, R"({"sid":"s","ts":2000,"ev":"delta","turn":1,"attempt":1,"kind":"think",)"
                    R"("text":"\n1\n2\n3\n4\n5\n6\n7\n8"})");
        msglayout(v, 1, &ms, 400, 1);
        expect(t, "tail.window", istr(&a, (i64)v->msgs[1].h), "30");
        expect(t, "tail.whole", istr(&a, v->msgs[1].layout.h > 30), "1");
        viewshowthink(v, 1);
        expect(t, "tail.toggle", thinkshow(&a, v), "o~ 24/10 1;");
        viewshowthink(v, 0);
        expect(t, "tail.back", thinkshow(&a, v), "t~ 24/10 1;");
        apply(v, a, d3);
        expect(t, "tail.answer", thinkshow(&a, v), "t~ 24/10 1;");
        msglayout(v, 1, &ms, 400, 1);
        expect(t, "tail.waits", istr(&a, (i64)v->msgs[1].h), "30");
        expect(t, "tail.notlive", istr(&a, viewpeek(v, 1)), "0");
        expect(t, "tail.next", istr(&a, viewsettle(v, 5999)), "6000");
        expect(t, "tail.waiting", thinkshow(&a, v), "t~ 24/10 1;");
        apply(v, a, done);
        expect(t, "tail.committed", thinkshow(&a, v), "t 11/3 1;");
        expect(t, "tail.settled", istr(&a, viewsettle(v, 6000)), "0");
        expect(t, "tail.folded", thinkshow(&a, v), "f 11/3 1;");
        msglayout(v, 1, &ms, 400, 1);
        expect(t, "tail.gone", istr(&a, (i64)v->msgs[1].h), "0");
    }

    // A tail's waiting fold: a setting folds it at once, as does a record
    // with no time, and a click opens it
    {
        Arena a = perm;
        View *v = testview(&a);
        viewthink(v, THINK_TAIL);
        viewpeekh(v, 30);
        Str rs[] = {user, turn, att, d1, d2};
        for (iz i = 0; i < countof(rs); i++) apply(v, a, rs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, d3);
        expect(t, "tailhold.waits", thinkshow(&a, v), "t~ 11/3 3;");
        viewthink(v, THINK_FOLD);
        expect(t, "tailhold.setting", thinkshow(&a, v), "f~ 11/3 3;");
        viewsettle(v, 6000);
        expect(t, "tailhold.none", thinkshow(&a, v), "f~ 11/3 3;");

        a = perm;
        v = testview(&a);
        viewthink(v, THINK_TAIL);
        viewpeekh(v, 30);
        for (iz i = 0; i < countof(rs); i++) apply(v, a, rs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, R"({"sid":"s","ts":0,"ev":"delta","turn":1,"attempt":1,"kind":"text","text":"Hi"})");
        expect(t, "tailhold.notime", thinkshow(&a, v), "f~ 11/3 3;");

        a = perm;
        v = testview(&a);
        viewthink(v, THINK_TAIL);
        viewpeekh(v, 30);
        for (iz i = 0; i < countof(rs); i++) apply(v, a, rs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, d3);
        togglemsg(v, 1);
        expect(t, "tailhold.click", thinkshow(&a, v), "o*~ 11/3 3;");
        viewsettle(v, 6000);
        expect(t, "tailhold.clicked", thinkshow(&a, v), "o*~ 11/3 3;");
    }
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, d1);
        expect(t, "peek.fold", thinkshow(&a, v), "f~ 8/2 0;");
        viewpeek(v, 1);
        expect(t, "peek.on", thinkshow(&a, v), "t*~ 8/2 0;");
        viewpeek(v, 1);
        expect(t, "peek.off", thinkshow(&a, v), "f*~ 8/2 0;");
        togglemsg(v, 1);
        viewpeek(v, 1);
        expect(t, "peek.fromopen", thinkshow(&a, v), "t*~ 8/2 0;");
        togglemsg(v, 1);
        expect(t, "peek.opened", thinkshow(&a, v), "o*~ 8/2 0;");
        viewpeek(v, 1);
        viewthink(v, THINK_OPEN);
        expect(t, "peek.kept", thinkshow(&a, v), "t*~ 8/2 0;");
        apply(v, a, d2);
        apply(v, a, d3);
        expect(t, "peek.ended", thinkshow(&a, v), "f*~ 11/3 3;");
        apply(v, a, done);
        expect(t, "peek.committed", thinkshow(&a, v), "f* 11/3 3;");
    }

    // Hidden, reasoning takes no space and is never the message at a
    // height, even last; folded, it takes its header's. Copying across
    // it still takes its text.
    {
        Arena a = perm;
        View *v = testview(&a);
        v->extra = 10;
        v->gap   = 2;
        apply(v, a, user);
        apply(v, a, turn);
        apply(v, a, att);
        apply(v, a, d1);
        apply(v, a, d2);
        f64 folded = viewtops(v, 100, 10, 10);
        expect(t, "thinking.foldedh", istr(&a, (i64)folded), "32");
        viewthink(v, THINK_HIDE);
        f64 hidden = viewtops(v, 100, 10, 10);
        expect(t, "thinking.hiddenh", istr(&a, (i64)hidden), "20");
        expect(t, "thinking.findlast", istr(&a, viewfind(v, 25)), "0");
        apply(v, a, d3);
        viewtops(v, 100, 10, 10);
        expect(t, "thinking.findnext", istr(&a, viewfind(v, 22)), "2");
        expect(t, "thinking.findprev", istr(&a, viewfind(v, 5)), "0");
        selset(v, 0, 0, 2, 2);
        // Copy takes what shows: no hidden reasoning (#142)
        expect(t, "thinking.copy", copysel(v, &a, COPY_TEXT), "hi\n\nHi");
    }
}

// Tool rows and reasoning as each message has it: f folded, t folded
// with its tail showing, or o open, h hidden, then * if the user chose.
static Str foldshow(Arena *a, View *v)
{
    Buf b(a, 128);
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->role!=VIEW_TOOL && m->role!=VIEW_THINK) {
            continue;
        }
        print(&b, msghidden(v, m) ? Str("h") : m->collapsed && m->peek ? Str("t") :
                  m->collapsed ? Str("f") : Str("o"));
        if (m->chosen) putbyte(&b, '*');
        putbyte(&b, ';');
    }
    return finish(&b);
}

// Hits as "msg:off" each.
static Str hitshow(Arena *a, ViewSearch *s)
{
    Buf b(a, 128);
    for (iz i = 0; i < s->hits.len; i++) {
        print(&b, (i64)s->hits[i].msg);
        putbyte(&b, ':');
        print(&b, (i64)s->hits[i].off);
        putbyte(&b, ';');
    }
    return finish(&b);
}

static ViewSearch *testsearch(Arena *a)
{
    Os *os = newos(a, 1<<12);
    iz  mb = (iz)1<<20;
    return newsearch(a, os_reserve(os, 16*mb), os_reserve(os, 16*mb), 256);
}

static void test_viewtranscript(Test *t)
{
    Arena perm = t->perm;
    Str   recs[] = {
        R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})",
        R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
        R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})",
        R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
        R"({"t":"think","text":"Needle in the reasoning"},)"
        R"({"t":"call","id":"c1","name":"read","args":"{\"path\":\"a\"}"},)"
        R"({"t":"call","id":"c2","name":"shell","args":"{\"command\":\"ls\"}"},)"
        R"({"t":"call","id":"c3","name":"shell","args":"{\"command\":\"bad\"}"}]})",
        R"({"sid":"s","seq":5,"ts":0,"ev":"tool.start","call":"c1","name":"read","args":"{}"})",
        R"({"sid":"s","seq":6,"ts":0,"ev":"tool.end","call":"c1","status":"ok","text":"a NEEDLE read"})",
        R"({"sid":"s","seq":7,"ts":0,"ev":"tool.start","call":"c2","name":"shell","args":"{}"})",
    };
    Str end2 = R"({"sid":"s","seq":8,"ts":0,"ev":"tool.end","call":"c2","status":"ok","text":)"
               R"("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n21\n22\n23\n24\n25\n26\n"})";
    Str end3 = R"({"sid":"s","seq":9,"ts":0,"ev":"tool.end","call":"c3","status":"error","text":"needle, failed"})";

    // Each mode: auto folds the read and the long shell output and opens
    // the failure; fold and open apply to every row; a row the user
    // opened or closed keeps it through its end and every mode
    {
        Str want[] = {"f;f;f;o;", "f;f;f;f;", "f;o;o;o;", "f;f;f;o;"};
        static_assert(countof(want) == TOOLS_COUNT);
        for (i32 mode = 0; mode < TOOLS_COUNT; mode++) {
            Arena a = perm;
            View *v = testview(&a);
            viewtools(v, mode);
            for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
            apply(v, a, end2);
            apply(v, a, end3);
            expect(t, concat(&a, "tools.", toolsnames[mode]), foldshow(&a, v), want[mode]);
        }

        Arena a = perm;
        View *v = testview(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        expect(t, "tools.running", foldshow(&a, v), "f;f;o;o;");
        togglemsg(v, 3);  // folded by the user while it runs: tool.end leaves it
        apply(v, a, end2);
        togglemsg(v, 4);  // and the failure, before its end
        apply(v, a, end3);
        expect(t, "tools.chosen", foldshow(&a, v), "f;f;f*;f*;");
        viewtools(v, TOOLS_OPEN);
        expect(t, "tools.chosenopen", foldshow(&a, v), "f;o;f*;f*;");
        viewtools(v, TOOLS_AUTO);
        expect(t, "tools.back", foldshow(&a, v), "f;f;f*;f*;");

        // The session's toggles open everything of their kind, hidden
        // reasoning too, but for what the user chose, and off again fold
        // as before
        viewthink(v, THINK_HIDE);
        expect(t, "toggle.hidden", foldshow(&a, v), "h;f;f*;f*;");
        viewshowtools(v, 1);
        viewshowthink(v, 1);
        expect(t, "toggle.on", foldshow(&a, v), "o;o;f*;f*;");
        togglemsg(v, 2);  // closed by the user while all are open
        viewshowtools(v, 0);
        viewshowthink(v, 0);
        expect(t, "toggle.off", foldshow(&a, v), "h;f*;f*;f*;");
    }

    // tools = tail: a command's row shows its tail while it runs, called
    // or started, then folds as auto would (long output) or opens (a
    // failure). The session's toggles take it over while on. Under auto,
    // Ctrl+click tails a running one, which folds once it ends.
    {
        Arena a = perm;
        View *v = testview(&a);
        viewtools(v, TOOLS_TAIL);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        expect(t, "tail.running", foldshow(&a, v), "f;f;t;t;");
        viewshowtools(v, 1);
        expect(t, "tail.showtools", foldshow(&a, v), "f;o;o;o;");
        viewshowtools(v, 0);
        viewfoldshell(v, 1);
        expect(t, "tail.foldshell", foldshow(&a, v), "f;f;f;f;");
        viewfoldshell(v, 0);
        expect(t, "tail.back", foldshow(&a, v), "f;f;t;t;");
        apply(v, a, end2);
        apply(v, a, end3);
        expect(t, "tail.ended", foldshow(&a, v), "f;f;f;o;");

        a = perm;
        v = testview(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        expect(t, "peek.notcmd", istr(&a, viewpeek(v, 2)), "0");
        viewpeek(v, 3);
        expect(t, "peek.running", foldshow(&a, v), "f;f;t*;o;");
        apply(v, a, end2);
        expect(t, "peek.endedtool", foldshow(&a, v), "f;f;f*;o;");
    }

    // A fold the view makes by itself as a call ends waits a moment, the
    // row as tall as it was drawn: a long output under auto, a job's
    // start, a tail's end. A click opens one at once and a toggle folds
    // one at once. A moment further off than a whole wait, another
    // computer's clock, is cut to a wait from now.
    {
        Str end2t = R"({"sid":"s","seq":8,"ts":2000,"ev":"tool.end","call":"c2","status":"ok","text":)"
                    R"("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n21\n22\n23\n24\n25\n26\n"})";
        Str job3  = R"({"sid":"s","seq":9,"ts":2500,"ev":"tool.end","call":"c3","status":"ok",)"
                    R"("job":1,"text":"Moved to the background as job 1."})";
        Str ahead = R"({"sid":"s","seq":8,"ts":100000,"ev":"tool.end","call":"c2","status":"ok","text":)"
                    R"("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n21\n22\n23\n24\n25\n26\n"})";
        Arena a = perm;
        View *v = testview(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        viewtops(v, 400, 10, 10);  // as drawn, each as tall as it is
        f32 h0 = v->msgs[3].h;
        apply(v, a, end2t);
        expect(t, "hold.long", foldshow(&a, v), "f;f;t;o;");
        viewtops(v, 400, 10, 10);
        expect(t, "hold.height", istr(&a, v->msgs[3].h==h0 && h0>0), "1");
        apply(v, a, job3);
        expect(t, "hold.job", foldshow(&a, v), "f;f;t;t;");
        expect(t, "hold.next", istr(&a, viewsettle(v, 2999)), "3000");
        expect(t, "hold.waiting", foldshow(&a, v), "f;f;t;t;");
        expect(t, "hold.then", istr(&a, viewsettle(v, 3000)), "3500");
        expect(t, "hold.first", foldshow(&a, v), "f;f;f;t;");
        expect(t, "hold.last", istr(&a, viewsettle(v, 3500)), "0");
        expect(t, "hold.done", foldshow(&a, v), "f;f;f;f;");
        viewtops(v, 400, 10, 10);
        expect(t, "hold.gone", istr(&a, (i64)v->msgs[3].h), "0");

        a = perm;
        v = testview(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, end2t);
        apply(v, a, job3);
        togglemsg(v, 3);
        expect(t, "hold.click", foldshow(&a, v), "f;f;o*;t;");
        viewfoldshell(v, 1);
        expect(t, "hold.toggle", foldshow(&a, v), "f;f;o*;f;");
        viewsettle(v, 4000);
        expect(t, "hold.cancelled", foldshow(&a, v), "f;f;o*;f;");
        viewfoldshell(v, 0);
        expect(t, "hold.toggleoff", foldshow(&a, v), "f;f;o*;f;");

        a = perm;
        v = testview(&a);
        viewtools(v, TOOLS_TAIL);
        viewpeekh(v, 30);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, end2t);
        expect(t, "hold.tail", istr(&a, v->msgs[3].holdto), "3000");
        viewsettle(v, 3000);
        expect(t, "hold.tailended", foldshow(&a, v), "f;f;f;t;");

        a = perm;
        v = testview(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        viewtops(v, 400, 10, 10);
        apply(v, a, ahead);
        expect(t, "hold.ahead", istr(&a, viewsettle(v, 2000)), "3000");
    }

    // Searches fold under tools = auto; the Shell output toggle folds
    // grep's and glob's rows too, short ones as well, under tools = open,
    // and leaves other tools' rows as they were
    {
        Str rs[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"tool.start","call":"g","name":"grep","args":"{}"})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"tool.end","call":"g","status":"ok","text":"a.c:1:x"})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"tool.start","call":"h","name":"shell","args":"{}"})",
            R"({"sid":"s","seq":4,"ts":0,"ev":"tool.end","call":"h","status":"ok","text":"ok"})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"tool.start","call":"l","name":"glob","args":"{}"})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"tool.end","call":"l","status":"ok","text":"a.c"})",
            R"({"sid":"s","seq":7,"ts":0,"ev":"tool.start","call":"w","name":"web_fetch","args":"{}"})",
            R"({"sid":"s","seq":8,"ts":0,"ev":"tool.end","call":"w","status":"ok","text":"page"})",
            R"({"sid":"s","seq":9,"ts":0,"ev":"tool.start","call":"e","name":"glob","args":"{}"})",
            R"({"sid":"s","seq":10,"ts":0,"ev":"tool.end","call":"e","status":"error","text":"bad"})",
        };
        Arena a = perm;
        View *v = testview(&a);
        for (iz i = 0; i < countof(rs); i++) apply(v, a, rs[i]);
        expect(t, "foldsearch.auto", foldshow(&a, v), "f;o;f;f;o;");
        viewfoldshell(v, 1);
        expect(t, "foldshell.auto", foldshow(&a, v), "f;f;f;f;f;");

        a = perm;
        v = testview(&a);
        viewtools(v, TOOLS_OPEN);
        for (iz i = 0; i < countof(rs); i++) apply(v, a, rs[i]);
        expect(t, "foldshell.off", foldshow(&a, v), "o;o;o;o;o;");
        viewfoldshell(v, 1);
        expect(t, "foldshell.on", foldshow(&a, v), "f;f;f;o;f;");
        viewfoldshell(v, 0);
        expect(t, "foldshell.back", foldshow(&a, v), "o;o;o;o;o;");
    }

    // A search's row counts what it found from its result's text: its
    // lines before the tags, not its notes, more when a note says so
    {
        struct {
            Str name;
            Str status;
            Str text;
            Str want;
        } cases[] = {
            {"grep", "ok", "a.c:1: x\\nb.c:2: y\\n", "2"},
            {"grep", "ok", "a.c:1: x\\nTags for edit: [a.c#abcd]\\n", "1"},
            {"grep", "ok", "a.c:1: x\\n[the first 100 matching lines; there are more: "
                           "narrow the pattern or the path]\\nTags for edit: [a.c#abcd]\\n", "1+"},
            {"grep", "ok", "No lines match x in src.", "0"},
            {"glob", "ok", "a.c\\nb.c\\nc.c\\n[results under paths the user denied "
                           "in the Permissions pane were left out]", "3"},
            {"glob", "ok", "a.c\\n[the newest 100 files; there are more: narrow "
                           "the pattern or the path]\\n", "1+"},
            {"glob", "ok", "No files match *.z in src. A pattern ...", "0"},
            {"glob", "ok", "No files matching *.z were found among the newest", "0"},
            {"glob", "ok", "[so many files that the list was cut at 8 MiB, and "
                           "older files were not checked: narrow the path]", "0+"},
            {"glob", "ok", "", "-1"},
            {"glob", "error", "a.c\\n", "-1"},
            {"glob", "ok", "[x].c\\n", "1"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Arena a = perm;
            View *v = testview(&a);
            Buf   b(&a, 512);
            print(&b, R"({"sid":"s","seq":1,"ts":0,"ev":"tool.start","call":"c","name":")");
            print(&b, cases[i].name);
            print(&b, R"(","args":"{}"})");
            apply(v, a, finish(&b));
            Buf e(&a, 512);
            print(&e, R"({"sid":"s","seq":2,"ts":0,"ev":"tool.end","call":"c","status":")");
            print(&e, cases[i].status);
            print(&e, R"(","text":")");
            print(&e, cases[i].text);
            print(&e, R"("})");
            apply(v, a, finish(&e));
            ViewTool *tl = v->msgs[0].tool;
            Str got = concat(&a, istr(&a, tl->found), tl->foundmore ? Str("+") : Str{});
            expect(t, concat(&a, "searchcount.", istr(&a, i)), got, cases[i].want);
        }
    }

    // A skill's instructions fold in every mode and with the toggle on,
    // but a failure to load one shows, and the user may open it
    {
        Str recs[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"user","text":"go"})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1})",
            R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
            R"({"t":"call","id":"c1","name":"skill","args":"{\"name\":\"a\"}"},)"
            R"({"t":"call","id":"c2","name":"skill","args":"{\"name\":\"b\"}"}]})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"tool.start","call":"c1","name":"skill","args":"{}"})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"tool.end","call":"c1","status":"ok","text":"<skill>a</skill>"})",
            R"({"sid":"s","seq":7,"ts":0,"ev":"tool.start","call":"c2","name":"skill","args":"{}"})",
            R"({"sid":"s","seq":8,"ts":0,"ev":"tool.end","call":"c2","status":"error","text":"no skill b"})",
        };
        Str want[] = {"f;o;", "f;f;", "f;o;", "f;o;"};
        static_assert(countof(want) == TOOLS_COUNT);
        for (i32 mode = 0; mode < TOOLS_COUNT; mode++) {
            Arena a = perm;
            View *v = testview(&a);
            viewtools(v, mode);
            for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
            expect(t, concat(&a, "skill.", toolsnames[mode]), foldshow(&a, v), want[mode]);
            if (mode == TOOLS_AUTO) {
                viewshowtools(v, 1);
                expect(t, "skill.toggle", foldshow(&a, v), "f;o;");
                togglemsg(v, 1);
                expect(t, "skill.opened", foldshow(&a, v), "o*;o;");
            }
        }
    }

    // A provisional call the user opened stays open once committed
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, recs[0]);
        apply(v, a, recs[1]);
        apply(v, a, recs[2]);
        apply(v, a, R"({"sid":"s","ts":1,"ev":"delta","turn":1,"attempt":1,"kind":"args",)"
                    R"("block":0,"id":"c1","name":"read","text":"{}"})");
        togglemsg(v, 1);
        apply(v, a, R"({"sid":"s","seq":4,"ts":2,"ev":"assistant","turn":1,"attempt":1,"blocks":[)"
                    R"({"t":"call","id":"c1","name":"read","args":"{}"}]})");
        expect(t, "tools.provchosen", foldshow(&a, v), "o*;");
    }

    // Finding: ASCII case ignored, only what shows searched (not folded
    // rows, nor hidden reasoning), searched again as rows open and fold;
    // the search keeps up with new text from where it changed, a budget
    // at a time
    {
        Arena       a = perm;
        View       *v = testview(&a);
        ViewSearch *s = testsearch(&a);
        for (iz i = 0; i < countof(recs); i++) apply(v, a, recs[i]);
        searchreset(s, v, "needle");
        expect(t, "find.done", istr(&a, searchstep(s, a, 1<<20)), "1");
        expect(t, "find.folded", hitshow(&a, s), "");
        apply(v, a, end2);
        apply(v, a, end3);
        searchstep(s, a, 1<<20);
        expect(t, "find.more", hitshow(&a, s), "4:4;");
        togglemsg(v, 2);
        searchstep(s, a, 1<<20);
        expect(t, "find.opened", hitshow(&a, s), "2:2;4:4;");
        viewshowthink(v, 1);
        searchstep(s, a, 1<<20);
        expect(t, "find.toggled", hitshow(&a, s), "1:0;2:2;4:4;");
        viewthink(v, THINK_HIDE);
        viewshowthink(v, 0);
        searchstep(s, a, 1<<20);
        expect(t, "find.hidden", hitshow(&a, s), "2:2;4:4;");
        viewthink(v, THINK_FOLD);
        viewshowthink(v, 1);
        searchreset(s, v, "NEEDLE");
        expect(t, "find.budget", istr(&a, searchstep(s, a, 10)), "0");
        expect(t, "find.partial", hitshow(&a, s), "1:0;");
        while (!searchstep(s, a, 10)) {}
        expect(t, "find.rest", hitshow(&a, s), "1:0;2:2;4:4;");
        expect(t, "find.from", istr(&a, searchfrom(s, 3, 0)), "2");
        togglemsg(v, 2);
        searchstep(s, a, 1<<20);
        expect(t, "find.refolded", hitshow(&a, s), "1:0;4:4;");
        searchreset(s, v, "");
        searchstep(s, a, 1<<20);
        expect(t, "find.empty", istr(&a, s->hits.len), "0");
    }

    // Hits by message and offset: the first at or after an offset, or
    // holding it, else the next message's; a message's hits as marked,
    // and which is current, if one of them
    {
        Arena   a      = perm;
        FindHit mem[]  = {{0, 2, 3}, {0, 10, 1}, {2, 0, 4}, {2, 8, 2}, {5, 1, 1}};
        Slice<FindHit> hits = {mem, countof(mem), countof(mem)};
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 0, 0)), "0");
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 0, 4)), "0");  // inside
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 0, 5)), "1");
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 0, 11)), "2");
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 1, 0)), "2");
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 2, 9)), "3");
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 5, 2)), "5");  // past
        expect(t, "find.hitfrom", istr(&a, hitfrom(hits, 9, 0)), "5");
        expect(t, "find.hitfrom", istr(&a, hitfrom({}, 0, 0)), "0");

        auto marks = [&](iz cur, i32 msg) {
            Marks mk = hitmarks(hits, cur, msg);
            Buf   b(&a, 64);
            print(&b, (i64)(mk.h - hits.data));
            putbyte(&b, '+');
            print(&b, (i64)mk.n);
            putbyte(&b, '@');
            print(&b, (i64)mk.cur);
            return finish(&b);
        };
        expect(t, "find.hitmarks", marks(3, 2), "2+2@1");
        expect(t, "find.hitmarks", marks(0, 2), "2+2@-1");
        expect(t, "find.hitmarks", marks(1, 0), "0+2@1");
        expect(t, "find.hitmarks", marks(-1, 5), "4+1@-1");
        expect(t, "find.hitmarks", marks(4, 1), "2+0@-1");  // none
        expect(t, "find.hitmarks", marks(4, 7), "5+0@-1");
    }

    // Find: in what messages show, as copied text has it, whatever the
    // markdown, case and spacing; hits are the source they cover
    {
        Arena a = perm;
        View *v = testview(&a);
        addmsg(v, VIEW_ASSISTANT,
               "Use **`foo`** and [the docs](http://x) &amp; more.\n\n- one\n- two\n");
        addmsg(v, VIEW_USER, "Line A\nline  B");
        ViewSearch *s = testsearch(&a);
        auto hits = [&](Str q) {
            searchreset(s, v, q);
            searchstep(s, a, 1<<20);
            Buf b(&a, 256);
            for (iz i = 0; i < s->hits.len; i++) {
                FindHit *h = &s->hits[i];
                Str      t = v->msgs[h->msg].text;
                print(&b, (i64)h->msg);
                putbyte(&b, ':');
                print(&b, span(t.data+h->off, t.data+h->off+h->len));
                putbyte(&b, ';');
            }
            return finish(&b);
        };
        expect(t, "view.findmd", hits("foo and the DOCS & more"),
               "0:foo`** and [the docs](http://x) &amp; more;");
        expect(t, "view.findlist", hits("more. - one - two"), "0:more.\n\n- one\n- two;");
        expect(t, "view.findspace", hits("line a line b"), "1:Line A\nline  B;");
        expect(t, "view.findmarkup", hits("**"), "");
        expect(t, "view.findmany", hits("O"), "0:o;0:o;0:o;0:o;0:o;0:o;");
        expect(t, "find.unfull", istr(&a, s->full), "0");

        // Capped: hitmax kept, then full, done; searched again, it is
        // not, nor once a message it searched changes
        s->hitmax = 4;
        expect(t, "find.capped", hits("o"), "0:o;0:o;0:o;0:o;");
        expect(t, "find.full", istr(&a, s->full), "1");
        expect(t, "find.fulldone", istr(&a, searchstep(s, a, 1)), "1");
        expect(t, "find.capfew", hits("line"), "1:Line;1:line;");
        expect(t, "find.capfewfull", istr(&a, s->full), "0");
        hits("o");
        v->msgs[0].ver++;
        searchstep(s, a, 0);
        expect(t, "find.cutunfull", istr(&a, s->full), "0");
        expect(t, "find.cutkept", istr(&a, s->hits.len), "0");
        searchstep(s, a, 1<<20);
        expect(t, "find.refull", istr(&a, s->full), "1");
        s->hitmax = 0;
    }

    // The context gauge: usage, then the engine's own numbers
    {
        Arena a = perm;
        View *v = testview(&a);
        apply(v, a, recs[0]);
        apply(v, a, recs[1]);
        apply(v, a, R"({"sid":"s","seq":3,"ts":0,"ev":"attempt","turn":1,"n":1,)"
                    R"("ctx":131072,"compact_at":104857,"tokens":9000})");
        apply(v, a, R"({"sid":"s","seq":4,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
                    R"("blocks":[{"t":"text","text":"hi"}],"usage":{"in":12000,"out":345,"cached":11000}})");
        Buf b(&a, 64);
        print(&b, v->ctx);
        putbyte(&b, ' ');
        print(&b, v->compactat);
        putbyte(&b, ' ');
        print(&b, v->tokens);
        putbyte(&b, ' ');
        print(&b, v->cached);
        expect(t, "gauge.usage", finish(&b), "131072 104857 12345 11000");
        b32 changed = apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"idle","tokens":20000})");
        expect(t, "gauge.live", istr(&a, changed*100000 + v->tokens), "120000");
        changed = apply(v, a, R"({"sid":"s","ts":0,"ev":"live","state":"idle"})");
        expect(t, "gauge.kept", istr(&a, changed*1000000 + v->ctx), "131072");
        apply(v, a, R"({"sid":"s","seq":5,"ts":0,"ev":"turn.end","turn":1,"why":"done",)"
                    R"("ctx":200000,"compact_at":160000,"tokens":21000})");
        expect(t, "gauge.turnend", istr(&a, v->ctx + v->compactat + v->tokens), "381000");
    }

    // A code block's Copy: its code byte for byte, as selecting the
    // block whole (a triple click) copies it, without its last newline
    {
        Arena a  = perm;
        View *v  = testview(&a);
        Str   md = "Text.\n\n```c\nint\tx;  \n\ty;\n```\n\nAfter.\n";
        addmsg(v, VIEW_ASSISTANT, md);
        Doc *d  = msgdoc(v, 0);
        i32  cb = -1;
        for (i32 k = 0; k < d->blocks.len; k++) {
            cb = d->blocks[k].type==DOC_CODE ? k : cb;
        }
        expect(t, "copyblock", copyblock(v, &a, 0, cb), "int\tx;  \n\ty;");
        i32 c0 = (i32)find(md, "int");
        selbegin(v, {0, c0+2}, SEL_BLOCK);
        expect(t, "copyblock.triple", copysel(v, &a, COPY_TEXT), "int\tx;  \n\ty;");
    }

    // A chart block: drawn as its hook says, unless its view shows it
    // as source (chartsrcset), by message and code; its Copy and Copy
    // as Markdown its spec, the latter with its fences
    {
        Arena   a  = perm;
        View   *v  = testview(&a);
        Measure m  = fixedmeasure();
        Str     md = "Look.\n\n```vega-lite\nbar\n```\n";
        m.chart = fakechartview;
        addmsg(v, VIEW_ASSISTANT, md);
        addmsg(v, VIEW_ASSISTANT, md);
        Doc *d  = msgdoc(v, 0);
        i32  cb = (i32)d->blocks.len - 1;
        DocBlock *kb = &d->blocks[cb];
        expect(t, "chart.drawn", istr(&a, (i64)msglayout(v, 0, &m, 400, 1)->h), "232");
        chartsrcset(v, 0, kb, 1);
        expect(t, "chart.srcon", istr(&a, chartsrcon(v, 0, kb)*10 + chartsrcon(v, 1, kb)), "10");
        expect(t, "chart.source", istr(&a, (i64)msglayout(v, 0, &m, 400, 1)->h), "68");
        expect(t, "chart.other", istr(&a, (i64)msglayout(v, 1, &m, 400, 1)->h), "232");
        chartsrcset(v, 0, kb, 0);
        expect(t, "chart.srcoff", istr(&a, (i64)msglayout(v, 0, &m, 400, 1)->h), "232");
        expect(t, "chart.copy", copyblock(v, &a, 0, cb), "bar");
        selset(v, 0, 0, 0, (i32)md.len);
        expect(t, "chart.markdown", copysel(v, &a, COPY_MARKDOWN), "Look.\n\n```vega-lite\nbar\n```\n");
        v->sel.active = 0;

        // Its ring keeps VIEW_CHARTSRC: a slot let go is taken before
        // the oldest's, and when full the oldest goes, its message laid
        // out again, the chart drawn
        for (i32 i = 0; i < VIEW_CHARTSRC; i++) {
            chartsrcset(v, i, kb, 1);
        }
        chartsrcset(v, 5, kb, 0);
        chartsrcset(v, 100, kb, 1);
        expect(t, "chart.srcfree", istr(&a, chartsrcon(v, 0, kb)*100 + chartsrcon(v, 5, kb)*10 + chartsrcon(v, 100, kb)), "101");
        expect(t, "chart.srcheld", istr(&a, (i64)msglayout(v, 0, &m, 400, 1)->h), "68");
        chartsrcset(v, 101, kb, 1);
        expect(t, "chart.srcring", istr(&a, chartsrcon(v, 0, kb)*100 + chartsrcon(v, 1, kb)*10 + chartsrcon(v, 101, kb)), "11");
        expect(t, "chart.srcevict", istr(&a, (i64)msglayout(v, 0, &m, 400, 1)->h), "232");
        for (i32 i = 0; i < VIEW_CHARTSRC; i++) {
            v->chartsrc[i] = {};
        }

        // Two blocks of the same spec in one message, each its own
        {
            Str two = "```vega-lite\nbar\n```\n\n```vega-lite\nbar\n```\n";
            i32 q   = addmsg(v, VIEW_ASSISTANT, two);
            Doc *dq = msgdoc(v, q);
            DocBlock *b0 = &dq->blocks[0];
            DocBlock *b1 = &dq->blocks[dq->blocks.len-1];
            chartsrcset(v, q, b1, 1);
            expect(t, "chart.srctwice", istr(&a, b1->codekey==b0->codekey && b0!=b1), "1");
            expect(t, "chart.srcnth", istr(&a, chartsrcon(v, q, b0)*10 + chartsrcon(v, q, b1)), "1");
            chartsrcset(v, q, b1, 0);
        }

        // A message that streams: its open fence's code, no note; once
        // finished, the note
        i32 p = addmsg(v, VIEW_ASSISTANT, "```vega-lite\nbar");
        v->msgs[p].prov = 1;
        expect(t, "chart.streams", istr(&a, (i64)msglayout(v, p, &m, 400, 1)->h), "36");
        ImgWhere at = {};
        Measure  mm = msgmeasure(v, p, &m, &at);
        v->msgs[p].prov = 0;
        v->msgs[p].ver++;
        expect(t, "chart.unclosed", istr(&a, (i64)msglayout(v, p, &m, 400, 1)->h), "59");
        expect(t, "chart.measure", istr(&a, mm.streaming*100 + (mm.chartctx==v)*10 + (mm.chartmsg==p)), "111");
    }

    // A new width keeps the top edge's line: the anchor found at one
    // width, put back at another, finds the same message, the line
    // holding the same offset, and the same distance into it
    {
        Arena   a = perm;
        View   *v = testview(&a);
        Measure m = fixedmeasure();
        v->extra = 30;
        v->gap   = 4;
        Buf para(&a, 4096);
        for (i32 i = 0; i < 60; i++) {
            print(&para, "word");
            print(&para, (i64)i);
            putbyte(&para, ' ');
        }
        Str p = finish(&para);
        for (i32 i = 0; i < 6; i++) {
            addmsg(v, VIEW_ASSISTANT, p);
        }
        f32 head = 20;
        for (i32 i = 0; i < 6; i++) msglayout(v, i, &m, 400, 1);
        viewtops(v, 400, 10, 20);
        f64    y  = v->msgs[3].top + head + 3*20 + 7;
        Anchor an = viewanchor(v, &m, 400, 1, head, y);
        Doc   *d  = msgdoc(v, 3);
        expect(t, "anchor.msg", istr(&a, an.msg*1000 + (i32)an.dy), "3007");
        expect(t, "anchor.line", istr(&a, an.off>0 && msgy(d, &v->msgs[3].layout, an.off)==60), "1");

        v->topsdirty = 1;
        viewtops(v, 250, 10, 20);  // above it, estimates at the new width
        msglayout(v, 3, &m, 250, 1);
        viewtops(v, 250, 10, 20);
        f64        y2 = anchory(v, an, &m, 250, 1, head);
        Anchor     b  = viewanchor(v, &m, 250, 1, head, y2);
        MsgLayout *ml = &v->msgs[3].layout;
        expect(t, "anchor.again", istr(&a, b.msg*1000 + (i32)b.dy), "3007");
        expect(t, "anchor.same", istr(&a, msgy(d, ml, b.off)==msgy(d, ml, an.off) && b.off<=an.off), "1");

        // In a header: the distance from the message's top
        Anchor h = viewanchor(v, &m, 250, 1, head, v->msgs[2].top + 5);
        expect(t, "anchor.header", istr(&a, h.msg*1000 + h.off*100 + (i32)h.dy), "1905");
        expect(t, "anchor.headery", istr(&a, (i64)(anchory(v, h, &m, 250, 1, head) - v->msgs[2].top)), "5");
    }
}

// A lines view, a file's: chunks sliced from one text, sharing its tokens
static void test_viewlines(Test *t)
{
    Arena perm = t->perm;

    // Copy is the selection's source bytes: blank lines kept, chunks
    // joined with nothing between
    {
        Arena a = perm;
        View *v = testview(&a);
        v->body = "a\n\n\nb\n\n\nc\nd";
        i32 m0 = addlines(v, takehead(v->body, 6), 1);
        i32 m1 = addlines(v, cuthead(v->body, 6), 5);
        expect(t, "view.lines.add", istr(&a, m0*10 + m1), "1");
        expect(t, "view.lines.shared",
               istr(&a, v->msgs[1].text.data == v->body.data+6), "1");
        expect(t, "view.lines.line0", istr(&a, v->msgs[1].line0), "5");
        selset(v, 0, 0, 0, 5);
        expect(t, "view.copylines.blanks", copysel(v, &a, COPY_TEXT), "a\n\n\nb");
        selset(v, 0, 2, 0, 5);
        expect(t, "view.copylines.fromblank", copysel(v, &a, COPY_TEXT), "\n\nb");
        selset(v, 0, 4, 1, 3);
        expect(t, "view.copylines.chunks", copysel(v, &a, COPY_TEXT), "b\n\n\nc");
        selset(v, 1, 3, 0, 1);
        expect(t, "view.copylines.rev", copysel(v, &a, COPY_MARKDOWN), "\n\n\nb\n\n\nc");
        selset(v, 0, 0, 1, 5);
        expect(t, "view.copylines.all", copysel(v, &a, COPY_TEXT), v->body);

        Doc *d = msgdoc(v, m1);
        expect(t, "view.lines.doc", docshow(&a, d), "S:\nS:\nS: c:c\nS: c:d\n");
    }

    // A chunk's Doc takes its slice of the view's tokens
    {
        Arena a = perm;
        View *v = testview(&a);
        v->body = "/* a\nb */ x\n";
        v->toks = hlsource(&a, "c", v->body);
        addlines(v, takehead(v->body, 5), 1);
        addlines(v, cuthead(v->body, 5), 2);
        expect(t, "view.lines.toks", docshow(&a, msgdoc(v, 1)), "S: c/c:b */|c: x\n");
    }

    // Heights: a row a line, a final '\n' ending the last line, more for
    // lines longer than a row; exact when nothing wraps
    {
        Arena a = perm;
        View *v = testview(&a);
        v->body = "a\n\n\nb\n" "0123456789abcdefghijklmnopqrstu\n\n" "";
        addlines(v, takehead(v->body, 6), 1);
        addlines(v, cuthead(v->body, 6), 5);
        addlines(v, cuthead(v->body, v->body.len), 7);
        Buf b(&a, 64);
        for (i32 i = 0; i < 3; i++) {
            print(&b, (i64)estimate(&v->msgs[i], 100, 10, 14, 0));
            putbyte(&b, ' ');
            print(&b, (i64)estimate(&v->msgs[i], 10000, 10, 14, 0));
            putbyte(&b, ' ');
        }
        expect(t, "view.estimate.lines", finish(&b), "56 56 70 28 14 14 ");
    }

    // Columns as layout counts them: tabs to stops of 4, a code point
    // each, trailing spaces never wrapping
    {
        Arena a = perm;
        View *v = testview(&a);
        v->body = "\t\t\tabc\n"
                  "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\n"
                  "x                         \n";
        addlines(v, v->body, 1);
        Buf b(&a, 64);
        print(&b, (i64)estimate(&v->msgs[0], 100, 10, 14, 0));
        putbyte(&b, ' ');
        print(&b, (i64)estimate(&v->msgs[0], 10000, 10, 14, 0));
        expect(t, "view.estimate.columns", finish(&b), "56 42");
    }
}
// The view's spend, as "usd/unpriced/priced copyusd/copyunpriced in/out"
// then each subagent's "sid:usd:unpriced", with "r" if reported and "c"
// if copied.
static Str costshow(Arena *a, View *v)
{
    ViewWork *w = &v->work;
    Buf b(a, 256);
    print(&b, w->usd);  putbyte(&b, '/');
    print(&b, w->unpriced);  putbyte(&b, '/');
    print(&b, w->priced);  putbyte(&b, ' ');
    print(&b, w->copyusd);  putbyte(&b, '/');
    print(&b, w->copyunpriced);  putbyte(&b, ' ');
    print(&b, w->in);  putbyte(&b, '/');
    print(&b, w->out);
    for (iz i = 0; i < v->kids.len; i++) {
        ViewKid *k = &v->kids[i];
        putbyte(&b, ' ');
        print(&b, k->sid);  putbyte(&b, ':');
        print(&b, k->usd);  putbyte(&b, ':');
        print(&b, k->unpriced);
        print(&b, k->reported ? Str("r") : Str{});
        print(&b, k->copied ? Str("c") : Str{});
    }
    return finish(&b);
}

static void test_viewcost(Test *t)
{
    Arena perm = t->perm;

    // A fork of a fork: the copy runs to the title marking its own
    // original, past the earlier copy's marker. Then every record with
    // usage counts, and each subagent's last report.
    {
        Str recs[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"A","fork_turn":1})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,)"
            R"("blocks":[{"t":"call","id":"c0","name":"task","args":"{}"}],)"
            R"("usage":{"in":10,"out":1,"cached":0,"microusd":100}})",
            R"({"sid":"s","seq":4,"ts":0,"ev":"tool.end","call":"c0","status":"ok","text":"x",)"
            R"("child":"k0","child_microusd":50,"child_unpriced":0})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"title","text":"T","by":"auto","copy_of":"Z"})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"usage","purpose":"title",)"
            R"("usage":{"in":1,"out":1,"cached":0,"microusd":7}})",
            R"({"sid":"s","seq":7,"ts":0,"ev":"title","text":"T fork","by":"auto","copy_of":"A"})",
            R"({"sid":"s","seq":8,"ts":0,"ev":"turn","n":2})",
            R"({"sid":"s","seq":9,"ts":0,"ev":"retry","turn":2,"attempt":1,)"
            R"("usage":{"in":100,"out":0,"cached":0,"microusd":30}})",
            R"({"sid":"s","seq":10,"ts":0,"ev":"assistant","turn":2,"attempt":2,)"
            R"("blocks":[{"t":"call","id":"c1","name":"task","args":"{}"}],"finish":"interrupted",)"
            R"("usage":{"in":1000,"out":50,"cached":0,"microusd":1000},"ms":10,"first_ms":5})",
            R"({"sid":"s","seq":11,"ts":0,"ev":"usage","purpose":"compact",)"
            R"("usage":{"in":200,"out":20,"cached":0,"microusd":20}})",
            R"({"sid":"s","seq":12,"ts":0,"ev":"usage","purpose":"chat",)"
            R"("usage":{"in":5,"out":0,"cached":0}})",
            R"({"sid":"s","seq":13,"ts":0,"ev":"tool.end","call":"c1","status":"ok","text":"x",)"
            R"("child":"k1","child_microusd":400,"child_unpriced":1})",
            R"({"sid":"s","seq":14,"ts":0,"ev":"notice","kind":"task","text":"n","child":"k2",)"
            R"("child_microusd":200,"child_unpriced":0})",
            R"({"sid":"s","seq":15,"ts":0,"ev":"notice","kind":"task","text":"n","child":"k2",)"
            R"("child_microusd":250,"child_unpriced":0})",
            R"({"sid":"s","seq":16,"ts":0,"ev":"title","text":"Named","by":"model",)"
            R"("usage":{"in":3,"out":2,"cached":0,"microusd":5}})",
            R"({"sid":"s","seq":17,"ts":0,"ev":"tool.end","call":"c9","status":"ok","text":"x",)"
            R"("usage":{"in":4000,"out":30,"cached":0,"microusd":10050}})",
            // A report from before costs: its subagent, but no spend
            R"({"sid":"s","seq":18,"ts":0,"ev":"notice","kind":"task","text":"n","child":"k3"})",
            // A subagent's report to its parent elsewhere is not a request
            R"({"sid":"s","seq":19,"ts":0,"ev":"task.report","status":"ok","text":"r",)"
            R"("usage":{"in":9,"out":9,"cached":0,"microusd":9}})",
        };
        Arena a = perm;
        View *v = testview(&a);
        for (Str r : recs) {
            apply(v, a, r);
        }
        expect(t, "cost fork", costshow(&a, v),
               "11105/1/5 107/0 5319/104 k0:50:0rc k1:400:1r k2:250:0r k3:0:0");
        // An interrupted response's output is a guess: no rate from it
        expect(t, "cost rate", istr(&a, v->work.genout), "0");
    }

    // A copy from before copy_of: its turns, to fork_turn, are the copy's
    {
        Str recs[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"A","fork_turn":1})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"turn","n":1})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[],)"
            R"("usage":{"in":1,"out":1,"cached":0,"microusd":5}})",
            R"({"sid":"s","seq":4,"ts":0,"ev":"title","text":"T fork","by":"auto"})",
            R"({"sid":"s","seq":5,"ts":0,"ev":"turn","n":2})",
            R"({"sid":"s","seq":6,"ts":0,"ev":"assistant","turn":2,"attempt":1,"blocks":[],)"
            R"("usage":{"in":1,"out":1,"cached":0,"microusd":9}})",
        };
        Arena a = perm;
        View *v = testview(&a);
        for (Str r : recs) {
            apply(v, a, r);
        }
        expect(t, "cost old fork", costshow(&a, v), "9/0/1 5/0 2/2");
    }

    // A fork into another folder is all its own; so is a session that
    // was never copied, whose records before costs are unpriced
    {
        Str recs[] = {
            R"({"sid":"s","seq":1,"ts":0,"ev":"session","forked_from":"A","fork_turn":1,"moved_from":"/w"})",
            R"({"sid":"s","seq":2,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[],)"
            R"("usage":{"in":1,"out":1,"cached":0,"microusd":5}})",
            R"({"sid":"s","seq":3,"ts":0,"ev":"assistant","turn":1,"attempt":1,"blocks":[],)"
            R"("usage":{"in":1,"out":1,"cached":0}})",
        };
        Arena a = perm;
        View *v = testview(&a);
        for (Str r : recs) {
            apply(v, a, r);
        }
        expect(t, "cost moved", costshow(&a, v), "5/1/1 0/0 2/2");
    }
}
