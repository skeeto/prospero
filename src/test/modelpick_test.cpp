// Model picker tests: the rows the pickers draw (pickrowsof), the models
// used last (recentput) as the layout file keeps them (recentsection,
// recentline), and the label a model used goes by (pickedlabel).

static ModelPick mppick(Str endpoint, Str model, Str label)
{
    ModelPick p = {};
    p.endpoint = endpoint;
    p.model    = model;
    p.label    = label;
    return p;
}

// Picks as modelpicks makes them: the defaults, each endpoint's in
// order (one failed), a pinned variant none lists, a section none lists.
static Slice<ModelPick> mppicks(Arena *a)
{
    Slice<ModelPick> r = {};
    ModelPick        d = mppick("fake", "gui", "fake/gui");
    d.dflt = 1;
    r = push(a, r, d);                                         // 0
    r = push(a, r, mppick("fake", "gui_b", "fake/gui_b"));     // 1
    r = push(a, r, mppick("fake", "gui_small", "fake/gui_small"));
    r = push(a, r, mppick("q", "gui", "q/gui"));               // 3
    r = push(a, r, mppick("q", "gui_b", "q/gui_b"));           // 4
    ModelPick e = mppick("broken", "", "broken: connection refused");
    e.err = "connection refused";
    r = push(a, r, e);                                         // 5
    r = push(a, r, mppick("q", "pinned", "q/pinned"));         // 6
    r = push(a, r, mppick("", "mine", "mine"));                // 7
    return r;
}

// The rows, one a line: a heading in brackets, a row as shown with its
// pick's index.
static Str mprows(Arena *a, Slice<ModelPick> picks, RecentModels *r, Str host, Str filter)
{
    Slice<PickRow> rows = pickrowsof(a, picks, r, host, filter);
    Buf            b(a, 512);
    for (iz i = 0; i < rows.len; i++) {
        if (rows[i].pick < 0) {
            print(&b, "[");
            print(&b, rows[i].text);
            print(&b, "]");
        } else {
            print(&b, rows[i].text);
            print(&b, " #");
            print(&b, (i64)rows[i].pick);
        }
        putbyte(&b, '\n');
    }
    return finish(&b);
}

// The list, newest first, a line each: HOST:LABEL.
static Str mprecent(Arena *a, RecentModels *r)
{
    Buf b(a, 512);
    for (i32 i = 0; i < r->n; i++) {
        print(&b, r->at[i].host);
        putbyte(&b, ':');
        print(&b, r->at[i].label);
        putbyte(&b, '\n');
    }
    return finish(&b);
}

// The section's text read back as the ini handler hands it, a line at a
// time cut at its first '=', into a list of its own.
static Str mpreadback(Arena *a, Str text)
{
    RecentModels *r = alloc<RecentModels>(a);
    for (Str rest = text; rest.len;) {
        Cut line = cut(rest, '\n');
        rest     = line.tail;
        Cut kv   = cut(line.head, '=');
        if (kv.ok) {
            recentline(r, a, kv.head, kv.tail);
        }
    }
    return recentsection(a, r);
}

static void test_modelpick(Test *t)
{
    Arena            a     = t->perm;
    Slice<ModelPick> picks = mppicks(&a);

    // The defaults first, then each endpoint's under its name in the
    // order of its first row: the pinned variant with its endpoint, the
    // failed one's reason, and the section none lists last
    expect(t, "modelpick.rows", mprows(&a, picks, 0, "", ""),
           "fake/gui  (default) #0\n"
           "[fake]\ngui_b #1\ngui_small #2\n"
           "[q]\ngui #3\ngui_b #4\npinned #6\n"
           "[broken]\nconnection refused #5\n"
           "[Not listed]\nmine #7\n");

    // No defaults (none configured): the first endpoint's rows are its own
    Slice<ModelPick> nodflt = {picks.data+1, picks.len-1};
    expect(t, "modelpick.nodefault", mprows(&a, nodflt, 0, "", "q/"),
           "[q]\ngui #2\ngui_b #3\npinned #5\n");

    // A filter matches the whole label, ignoring case, headings only
    // over rows that match
    expect(t, "modelpick.filter", mprows(&a, picks, 0, "", "GUI_B"),
           "[fake]\ngui_b #1\n[q]\ngui_b #4\n");
    expect(t, "modelpick.byendpoint", mprows(&a, picks, 0, "", "q/"),
           "[q]\ngui #3\ngui_b #4\npinned #6\n");
    expect(t, "modelpick.byerror", mprows(&a, picks, 0, "", "refused"),
           "[broken]\nconnection refused #5\n");
    expect(t, "modelpick.default", mprows(&a, picks, 0, "", "fake/gui"),
           "fake/gui  (default) #0\n[fake]\ngui_b #1\ngui_small #2\n");
    expect(t, "modelpick.none", mprows(&a, picks, 0, "", "zzz"), "");

    // Recent: the host's models that a row to pick has, newest first,
    // under their whole labels; not another host's, the defaults', a
    // failed endpoint's or one no longer listed
    RecentModels *r = alloc<RecentModels>(&a);
    recentput(r, &a, "box", "fake/gui_small");
    recentput(r, &a, "", "nothere/x");
    recentput(r, &a, "", "fake/gui");
    recentput(r, &a, "", "broken: connection refused");
    recentput(r, &a, "", "mine");
    recentput(r, &a, "", "q/gui_b");
    expect(t, "modelpick.recent", mprows(&a, picks, r, "", ""),
           "fake/gui  (default) #0\n"
           "[Recent]\nq/gui_b #4\nmine #7\n"
           "[fake]\ngui_b #1\ngui_small #2\n"
           "[q]\ngui #3\ngui_b #4\npinned #6\n"
           "[broken]\nconnection refused #5\n"
           "[Not listed]\nmine #7\n");
    expect(t, "modelpick.recenthost", mprows(&a, picks, r, "box", "small"),
           "[fake]\ngui_small #2\n");  // filtered: no Recent
    {
        Slice<PickRow> rows = pickrowsof(&a, picks, r, "box", "");
        expect(t, "modelpick.recentflag",
               istr(&a, rows.len>2 && rows[1].pick<0 && rows[2].recent && !rows[0].recent), "1");
    }

    // Put: first, once, at most RECENT_SHOWN a host and RECENT_HOSTS
    // hosts, the least lately used dropped
    {
        RecentModels *p = alloc<RecentModels>(&a);
        expect(t, "recent.put", istr(&a, recentput(p, &a, "", "a/1")), "1");
        expect(t, "recent.putagain", istr(&a, recentput(p, &a, "", "a/1")), "0");
        recentput(p, &a, "", "a/2");
        byte *before = a.beg;
        b32   moved  = recentput(p, &a, "", "a/1");
        b32   nocopy = a.beg == before;
        expect(t, "recent.move", istr(&a, moved), "1");
        expect(t, "recent.nocopy", istr(&a, nocopy), "1");
        expect(t, "recent.order", mprecent(&a, p), ":a/1\n:a/2\n");
        expect(t, "recent.empty", istr(&a, recentput(p, &a, "", "")), "0");
        expect(t, "recent.newline", istr(&a, recentput(p, &a, "", "a\nb")), "0");

        for (i32 i = 0; i < RECENT_SHOWN+1; i++) {
            Buf b(&a, 16);
            print(&b, "m/");
            print(&b, (i64)i);
            recentput(p, &a, "", finish(&b));
        }
        expect(t, "recent.perhost", mprecent(&a, p),
               ":m/6\n:m/5\n:m/4\n:m/3\n:m/2\n:m/1\n");

        for (i32 i = 1; i <= RECENT_HOSTS; i++) {
            Buf b(&a, 16);
            print(&b, "h");
            print(&b, (i64)i);
            recentput(p, &a, finish(&b), "x/y");
        }
        // Eight remotes since: this computer's, used least lately, gone
        expect(t, "recent.hosts", mprecent(&a, p),
               "h8:x/y\nh7:x/y\nh6:x/y\nh5:x/y\nh4:x/y\nh3:x/y\nh2:x/y\nh1:x/y\n");
    }

    // The section: hosts in the order last used, each one's newest
    // first, this computer's after Host= when not first; read back as is
    {
        RecentModels *p = alloc<RecentModels>(&a);
        expect(t, "recent.nosection", recentsection(&a, p), "");
        recentput(p, &a, "", "x/2");
        recentput(p, &a, "box", "y,z=1");
        recentput(p, &a, "", "x/1");
        Str s = recentsection(&a, p);
        expect(t, "recent.section", s,
               "[Prospero][Models]\nRecent=x/1\nRecent=x/2\nHost=box\nRecent=y,z=1\n\n");
        expect(t, "recent.readback", mpreadback(&a, s), s);

        recentput(p, &a, "box", "y/0");
        s = recentsection(&a, p);
        expect(t, "recent.hostfirst", s,
               "[Prospero][Models]\nHost=box\nRecent=y/0\nRecent=y,z=1\n"
               "Host=\nRecent=x/1\nRecent=x/2\n\n");
        expect(t, "recent.readhost", mpreadback(&a, s), s);

        // Lines not its own, empty or repeated, are passed over
        Str odd = "[Prospero][Models]\nOther=1\nRecent=\nRecent=x/1\nRecent=x/1\n"
                  "Host=box\nRecent=y/0\n\n";
        expect(t, "recent.odd", mpreadback(&a, odd),
               "[Prospero][Models]\nRecent=x/1\nHost=box\nRecent=y/0\n\n");
    }

    // The label a model used goes by: as its endpoint names it, else at
    // near, else a row of its own; never the defaults' or one unlisted
    expect(t, "picked.named", pickedlabel(&a, picks, "fake", "gui_b", ""), "fake/gui_b");
    expect(t, "picked.near", pickedlabel(&a, picks, "", "gui_b", "q"), "q/gui_b");
    expect(t, "picked.bare", pickedlabel(&a, picks, "", "gui_b", ""), "");
    expect(t, "picked.own", pickedlabel(&a, picks, "", "mine", "q"), "mine");
    expect(t, "picked.default", pickedlabel(&a, picks, "fake", "gui", ""), "");
    expect(t, "picked.unlisted", pickedlabel(&a, picks, "", "nothere", "fake"), "");
    expect(t, "picked.nomodel", pickedlabel(&a, picks, "fake", "", ""), "");
}
