// Layout tests with a fixed-advance font: every character is 10 units
// wide (headings 20), lines are 20 tall with the baseline at 16.

static f32 fixedadvance(void *, i32 style, i32)
{
    return style&STYLE_HMASK ? 20 : 10;
}

// Code wider than prose, 12 units a character: tab stops in code are
// its own spaces
static f32 wideadvance(void *, i32 style, i32)
{
    return style&STYLE_HMASK ? 20 : style&STYLE_CODE ? 12 : 10;
}

static FontMetrics fixedfont(void *, i32 style)
{
    FontMetrics f = {};
    f.lineh  = style&STYLE_HMASK ? 40 : 20;
    f.ascent = style&STYLE_HMASK ? 32 : 16;
    return f;
}

// A code font shorter than prose, 14 tall with the baseline at 11
static FontMetrics smallcodefont(void *ctx, i32 style)
{
    FontMetrics f = fixedfont(ctx, style);
    if (style & STYLE_CODE) {
        f.lineh  = 14;
        f.ascent = 11;
    }
    return f;
}

// A face whose glyphs have no width at all
static f32 zeroadvance(void *, i32, i32)
{
    return 0;
}

static Measure fixedmeasure()
{
    Measure m = {};
    m.advance = fixedadvance;
    m.font    = fixedfont;
    return m;
}

// Render a block layout as lines: "y:x[text]x[text]..." per line, with
// breaks shown as "/" and tabs as ">".
static Str layoutshow(Arena *a, Doc *d, Placed *p)
{
    Buf          b(a, 256);
    BlockLayout *bl     = p->bl;
    Piece       *pieces = d->pieces.data + d->blocks[p->block].piece0;
    for (iz i = 0; i < bl->lines.len; i++) {
        Line *l = &bl->lines[i];
        print(&b, (i64)(l->y + p->y));
        putbyte(&b, ':');
        for (i32 k = 0; k < l->nrun; k++) {
            Run *r = &bl->runs[l->run0+k];
            print(&b, (i64)r->x);
            putbyte(&b, '[');
            Str t = span(pieces[r->piece].text.data+r->b0,
                         pieces[r->piece].text.data+r->b1);
            if (r->flags & RUN_NODRAW) {
                putbyte(&b, t.len && t[0]=='\t' ? '>' : '/');
            } else {
                print(&b, t);
            }
            putbyte(&b, ']');
        }
        putbyte(&b, ' ');
    }
    return finish(&b);
}

static Str msgshow(Arena *a, Str src, f32 width)
{
    Measure      m     = fixedmeasure();
    LayoutCache *cache = 0;
    Doc         *d     = parsedoc(a, src, 0);
    MsgLayout    ml    = layoutmsg(&cache, a, &m, d, width, 1);
    Buf          b(a, 256);
    for (iz i = 0; i < ml.blocks.len; i++) {
        if (i) print(&b, "| ");
        print(&b, layoutshow(a, d, &ml.blocks[i]));
    }
    print(&b, "h=");
    print(&b, (i64)ml.h);
    return finish(&b);
}

// An image cache for tests: big.png is 300 by 200 units, fit to the
// width; load.png is not known yet; bad.png is not shown, with a note.
// The int at ctx, if any, doubles big.png's size, a change of state.
static ImgBox fakeimage(void *ctx, ImgWhere *, Str src, f32 width)
{
    ImgBox r    = {};
    i32    big  = ctx ? *(i32 *)ctx : 0;
    if (src == "big.png") {
        f32 w = big ? 600.0f : 300.0f;
        r.w   = w<width ? w : width;
        r.h   = r.w * 2 / 3;
        r.key = big ? 11 : 1;
    } else if (src == "bad.png") {
        r.note = 1;
        r.key  = 3;
    } else {
        r.key = 2;
    }
    return r;
}

static Str imgmsgshow(Arena *a, Str src, f32 width, b32 hook)
{
    Measure      m     = fixedmeasure();
    ImgWhere     where = {};
    LayoutCache *cache = 0;
    if (hook) {
        m.image = fakeimage;
        m.at    = &where;
    }
    Doc      *d  = parsedoc(a, src, 0);
    MsgLayout ml = layoutmsg(&cache, a, &m, d, width, 1);
    Buf       b(a, 256);
    for (iz i = 0; i < ml.blocks.len; i++) {
        if (i) print(&b, "| ");
        print(&b, layoutshow(a, d, &ml.blocks[i]));
    }
    print(&b, "h=");
    print(&b, (i64)ml.h);
    return finish(&b);
}

static void test_layoutimage(Test *t)
{
    Arena perm = t->perm;
    Arena *a   = &perm;

    // An image's box is one line of runs drawing nothing, its alt
    // text's; until known, its alt text; not shown, a note's line under
    expect(t, "layout.image", imgmsgshow(a, "![a b](big.png)", 400, 1), "0:0[/] h=200");
    expect(t, "layout.imagefit", imgmsgshow(a, "![a](big.png)", 150, 1), "0:0[/] h=100");
    expect(t, "layout.imageruns", imgmsgshow(a, "![a *b*](big.png)", 400, 1),
           "0:0[/]150[/] h=200");
    expect(t, "layout.imageload", imgmsgshow(a, "![alt](load.png)", 400, 1), "0:0[alt] h=20");
    expect(t, "layout.imagenote", imgmsgshow(a, "![alt](bad.png)", 400, 1), "0:0[alt] 20: h=40");
    expect(t, "layout.imagenohook", imgmsgshow(a, "![a](big.png)", 400, 0), "0:0[a] h=20");
    // The text it splits goes on past it with a small gap, 0.15 em
    expect(t, "layout.imagetext", imgmsgshow(a, "x ![a](big.png) y", 400, 1),
           "0:0[x ] | 23:0[/] | 226:0[ y] h=246");
    expect(t, "layout.imageitem", imgmsgshow(a, "- ![a](big.png)", 200, 1), "0:32[/] h=112");

    // The box's state is the layout's key: a change lays it out again
    {
        i32          big   = 0;
        Measure      m     = fixedmeasure();
        ImgWhere     where = {};
        LayoutCache *cache = 0;
        m.image  = fakeimage;
        m.imgctx = &big;
        m.at     = &where;
        Doc      *d  = parsedoc(a, "![a](big.png)", 0);
        MsgLayout l0 = layoutmsg(&cache, a, &m, d, 1000, 1);
        MsgLayout l1 = layoutmsg(&cache, a, &m, d, 1000, 1);
        big = 1;
        MsgLayout l2 = layoutmsg(&cache, a, &m, d, 1000, 1);
        expect(t, "layout.imagecached", istr(a, l0.blocks[0].bl==l1.blocks[0].bl), "1");
        expect(t, "layout.imagekey", istr(a, (i64)l2.h), "400");
    }
}

// A chart hook for tests, by its block's code: "bar" is 300 by 200
// units, fit to the width; "bad" is not drawn, a note above its code;
// anything else is its code. The int at imgctx, if any, makes "bar"
// twice the size, a change of state.
static ImgBox fakechart(void *ctx, Measure *, Doc *d, i32 bi, f32 width)
{
    ImgBox r    = {};
    Str    code = trim(d->blocks[bi].code);
    i32    big  = ctx ? *(i32 *)ctx : 0;
    if (code == "bar") {
        f32 w = big ? 600.0f : 300.0f;
        r.w   = w<width ? w : width;
        r.h   = r.w * 2 / 3;
        r.key = big ? 11 : 1;
    } else if (code == "bad") {
        r.note = 1;
        r.key  = 3;
    }
    return r;
}

// Its layout as layoutshow's, then its decorations: chart@x,y,w,h and
// bg@y,h for a code block's background.
static Str chartmsgshow(Arena *a, Str src, f32 width, b32 hook, b32 streaming)
{
    Measure      m     = fixedmeasure();
    LayoutCache *cache = 0;
    if (hook) {
        m.chart = fakechart;
    }
    m.streaming = streaming;
    Doc      *d  = parsedoc(a, src, 0);
    MsgLayout ml = layoutmsg(&cache, a, &m, d, width, 1);
    Buf       b(a, 256);
    for (iz i = 0; i < ml.blocks.len; i++) {
        if (i) print(&b, "| ");
        print(&b, layoutshow(a, d, &ml.blocks[i]));
        BlockLayout *bl = ml.blocks[i].bl;
        for (iz k = 0; k < bl->decos.len; k++) {
            Deco *dc = &bl->decos[k];
            if (dc->kind == DECO_CHART) {
                print(&b, "chart@");
                print(&b, (i64)dc->x);  putbyte(&b, ',');
                print(&b, (i64)dc->y);  putbyte(&b, ',');
                print(&b, (i64)dc->w);  putbyte(&b, ',');
                print(&b, (i64)dc->h);  putbyte(&b, ' ');
            } else if (dc->kind == DECO_CODEBG) {
                print(&b, "bg@");
                print(&b, (i64)dc->y);  putbyte(&b, ',');
                print(&b, (i64)dc->h);  putbyte(&b, ' ');
            }
        }
    }
    print(&b, "h=");
    print(&b, (i64)ml.h);
    return finish(&b);
}

static void test_layoutchart(Test *t)
{
    Arena perm = t->perm;
    Arena *a   = &perm;

    // Drawn: one line its height, the code's first and last pieces as
    // two runs drawing nothing, no code background
    expect(t, "layout.chart", chartmsgshow(a, "```vega-lite\nbar\n```", 400, 1, 0),
           "0:0[/]150[/] chart@0,0,300,200 h=200");
    expect(t, "layout.chartfit", chartmsgshow(a, "```vega-lite\nbar\n```", 150, 1, 0),
           "0:0[/]75[/] chart@0,0,150,100 h=100");
    // Not drawn: a note's line above the code, its background below it
    expect(t, "layout.chartnote", chartmsgshow(a, "```vega-lite\nbad\n```", 400, 1, 0),
           "0: 31:8[bad]38[/] bg@23,36 h=59");
    expect(t, "layout.chartcode", chartmsgshow(a, "```vega-lite\n{}\n```", 400, 1, 0),
           "8:8[{}]28[/] bg@0,36 h=36");
    expect(t, "layout.chartnohook", chartmsgshow(a, "```vega-lite\nbar\n```", 400, 0, 0),
           "8:8[bar]38[/] bg@0,36 h=36");
    expect(t, "layout.chartjson", chartmsgshow(a, "```json\nbar\n```", 400, 1, 0),
           "8:8[bar]38[/] bg@0,36 h=36");
    // An open fence: its code while it streams, else a note
    expect(t, "layout.chartstream", chartmsgshow(a, "```vega-lite\nbar", 400, 1, 1),
           "8:8[bar]38[/] bg@0,36 h=36");
    expect(t, "layout.chartopen", chartmsgshow(a, "```vega-lite\nbar", 400, 1, 0),
           "0: 31:8[bar]38[/] bg@23,36 h=59");
    // Indented in a list item, its marker beside it
    expect(t, "layout.chartitem", chartmsgshow(a, "- x\n\n  ```vega-lite\n  bar\n  ```", 400, 1, 0),
           "0:32[x] | 32:32[/]182[/] chart@32,0,300,200 h=232");

    // The box's state is the layout's key: a change lays it out again;
    // the fence closing too, its block's hash changing
    {
        i32          big   = 0;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        m.chart  = fakechart;
        m.imgctx = &big;
        Doc      *d  = parsedoc(a, "```vega-lite\nbar\n```", 0);
        MsgLayout l0 = layoutmsg(&cache, a, &m, d, 1000, 1);
        MsgLayout l1 = layoutmsg(&cache, a, &m, d, 1000, 1);
        big = 1;
        MsgLayout l2 = layoutmsg(&cache, a, &m, d, 1000, 1);
        expect(t, "layout.chartcached", istr(a, l0.blocks[0].bl==l1.blocks[0].bl), "1");
        expect(t, "layout.chartkey", istr(a, (i64)l2.h), "400");

        big = 0;
        m.streaming = 1;
        Doc      *o  = parsedoc(a, "```vega-lite\nbar", 0);
        MsgLayout l3 = layoutmsg(&cache, a, &m, o, 1000, 1);
        MsgLayout l4 = layoutmsg(&cache, a, &m, d, 1000, 1);
        expect(t, "layout.chartstreamcode", istr(a, (i64)l3.h), "36");
        expect(t, "layout.chartclosed", istr(a, (i64)l4.h), "200");
        expect(t, "layout.chartsame", istr(a, l4.blocks[0].bl==l0.blocks[0].bl), "1");
    }
}

static void test_layout(Test *t)
{
    Arena perm = t->perm;

    struct { Str name, src; f32 width; Str want; } cases[] = {
        {"layout.fits", "hello world", 200, "0:0[hello world] h=20"},
        {"layout.wrap", "aaa bbb ccc", 75,
         "0:0[aaa bbb ] 20:0[ccc] h=40"},
        {"layout.hang", "aaa  bbb", 40, "0:0[aaa  ] 20:0[bbb] h=40"},
        {"layout.long", "abcdefghij", 40,
         "0:0[abcd] 20:0[efgh] 40:0[ij] h=60"},
        {"layout.styles", "aa **bb** cc", 50,
         "0:0[aa ]30[bb]50[ ] 20:0[cc] h=40"},
        {"layout.wordstyles", "a **bc**d e", 40,
         "0:0[a ] 20:0[bc]20[d ] 40:0[e] h=60"},
        {"layout.hard", "ab\\\ncd", 200, "0:0[ab]20[/] 20:0[cd] h=40"},
        {"layout.soft", "ab\ncd", 200, "0:0[ab]20[/]30[cd] h=20"},
        {"layout.softwrap", "ab\ncd", 40, "0:0[ab]20[/] 20:0[cd] h=40"},
        {"layout.code", "```\na\tb\nlonger line\n```", 100,
         "8:8[a]18[>]48[b]58[/] 28:8[longer l] 48:8[ine]38[/] h=76"},
        {"layout.heading", "# Hi\n\nyo", 200,
         "0:0[Hi] | 52:0[yo] h=72"},
        {"layout.list", "- a\n- b", 200, "0:32[a] | 23:32[b] h=43"},
        {"layout.table", "| a | b |\n|---|---|\n| 1 | 2 |", 200,
         "8:8[a] 8:68[b] 44:8[1] 44:68[2] h=72"},
        {"layout.tableshrink", "| aaaa bbbb | c |\n|---|---|\n| 1 | 2 |", 100,
         "8:8[aaaa ] 28:8[bbbb] 8:74[c] 64:8[1] 64:74[2] h=92"},
        // A column of one short word keeps it whole beside a column of
        // prose, which wraps instead
        {"layout.tableword", "| abcdef | ab ab ab ab ab ab ab ab ab ab |\n|---|---|\n| x | y |", 200,
         "8:8[abcdef] 8:84[ab ab ab ] 28:84[ab ab ab ] 48:84[ab ab ab ] 68:84[ab] 104:8[x] 104:84[y] h=132"},
        // Words too wide for the table: the narrow column keeps its
        // word, the wide one takes what is left
        {"layout.tablewide", "| abcd | abcdefghijklmnop |\n|---|---|\n| x | y |", 120,
         "8:8[abcd] 8:64[abcd] 28:64[efgh] 48:64[ijkl] 68:64[mnop] 104:8[x] 104:64[y] h=132"},
        {"layout.empty", "", 200, "h=0"},
        // A key cap has room at each end, 0.45 em (9), and is not
        // broken at its spaces; with no break before it on the line,
        // its room goes to the next line with it
        {"layout.kbd", "a <kbd>bc</kbd> d", 200,
         "0:0[a ]20[/]29[bc]49[/]58[ d] h=20"},
        {"layout.kbdwhole", "a <kbd>b c</kbd>", 50,
         "0:0[a ] 20:0[/]9[b c]39[/] h=40"},
        {"layout.kbdroom", "ab<kbd>cd</kbd>", 35,
         "0:0[ab] 20:0[/]9[cd]29[/] h=40"},
        // CJK breaks between its characters, not only at spaces, but
        // never before a closing mark (kinsoku)
        {"layout.cjk", "aa 中文字句", 50, "0:0[aa 中文] 20:0[字句] h=40"},
        {"layout.cjkclose", "中文字。", 30, "0:0[中文] 20:0[字。] h=40"},
        {"layout.cjkopen", "中文「字", 30, "0:0[中文] 20:0[「字] h=40"},
        {"layout.cjklatin", "中文ab", 30, "0:0[中文] 20:0[ab] h=40"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = perm;
        expect(t, cases[i].name, msgshow(&a, cases[i].src, cases[i].width),
               cases[i].want);
    }

    // List markers sit left of the text, numbered from the list's start
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Doc         *d     = parsedoc(&a, "3. x\n4. y", 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 200, 1);
        Buf b(&a, 64);
        for (iz i = 0; i < ml.blocks.len; i++) {
            BlockLayout *bl = ml.blocks[i].bl;
            for (iz k = 0; k < bl->decos.len; k++) {
                Deco *dc = &bl->decos[k];
                if (dc->kind != DECO_MARKER) continue;
                print(&b, dc->text);
                putbyte(&b, '@');
                print(&b, (i64)dc->x);
                putbyte(&b, ' ');
            }
        }
        expect(t, "layout.markers", finish(&b), "3.@4 4.@4 ");
    }

    // A cache key collision (forged here) never hands a block a layout
    // whose runs reach past its pieces
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Doc         *d1    = parsedoc(&a, "a *longer* paragraph of text", 0);
        Doc         *d2    = parsedoc(&a, "x", 0);
        getlayout(&cache, &a, &m, d1, 0, 200, 1);
        d2->blocks[0].hash = d1->blocks[0].hash;
        BlockLayout *bl = getlayout(&cache, &a, &m, d2, 0, 200, 1);
        b32 fits = 1;
        for (iz i = 0; i < bl->runs.len; i++) {
            Run *r = &bl->runs[i];
            fits &= r->piece < d2->pieces.len &&
                    r->b1 <= d2->pieces[r->piece].text.len;
        }
        expect(t, "layout.collision", istr(&a, fits), "1");
    }

    // A face with no widths: a tab in code is laid out, not divided by
    // a zero advance
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        m.advance          = zeroadvance;
        LayoutCache *cache = 0;
        Doc         *d     = parsedoc(&a, "```\n\tx\ty\n```", 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 200, 1);
        expect(t, "layout.zerowidth", istr(&a, ml.blocks.len), "1");
    }

    // Hit testing maps every offset's x back to that offset
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Str          src   = "one two three four five six seven";
        Doc         *d     = parsedoc(&a, src, 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 100, 1);
        Placed      *p     = &ml.blocks[0];
        Piece       *pcs   = d->pieces.data;
        Str bad = {};
        for (iz li = 0; li < p->bl->lines.len; li++) {
            Line *l = &p->bl->lines[li];
            for (i32 k = 0; k < l->nrun; k++) {
                Run *r = &p->bl->runs[l->run0+k];
                for (i32 off = runbeg(pcs, r); off < runend(pcs, r); off++) {
                    f32 x   = runx(&m, pcs, r, off);
                    i32 got = msghit(&m, d, &ml, x+1, l->y+5);
                    if (got != off) {
                        bad = concat(&a, istr(&a, off), concat(&a, "->", istr(&a, got)));
                    }
                }
            }
        }
        expect(t, "layout.roundtrip", bad, "");

        // Left of a line is its start; right of it, its end
        expect(t, "layout.hitleft", istr(&a, msghit(&m, d, &ml, -50, 25)), "8");
        expect(t, "layout.hitright", istr(&a, msghit(&m, d, &ml, 900, 5)), "8");
        expect(t, "layout.hitabove", istr(&a, msghit(&m, d, &ml, 14, -30)), "1");
        expect(t, "layout.hitbelow", istr(&a, msghit(&m, d, &ml, 900, 500)),
               istr(&a, src.len));
        // Halfway into a character rounds to the nearer edge
        expect(t, "layout.hitmid", istr(&a, msghit(&m, d, &ml, 14, 5)), "1");
        expect(t, "layout.hitmid2", istr(&a, msghit(&m, d, &ml, 16, 5)), "2");
    }

    // Hits in code land on source offsets, tabs included
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Str          src   = "```\na\tb\n```";
        Doc         *d     = parsedoc(&a, src, 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 200, 1);
        expect(t, "layout.hittab", istr(&a, msghit(&m, d, &ml, 20, 10)), "5");
        expect(t, "layout.hitb", istr(&a, msghit(&m, d, &ml, 46, 10)), "6");
    }

    // Tab stops in code are 4 of the code font's spaces, not prose's
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        m.advance = wideadvance;
        Doc         *d     = parsedoc(&a, "```\na\tb\n```", 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 200, 1);
        expect(t, "layout.tabmono", layoutshow(&a, d, &ml.blocks[0]),
               "8:8[a]20[>]56[b]68[/] ");
    }

    // The cache: one layout per (content, width), surviving re-parses
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Doc         *d1    = parsedoc(&a, "stable\n\ntail", 0);
        Doc         *d2    = parsedoc(&a, "stable\n\ntail grows", 0);
        MsgLayout    l1    = layoutmsg(&cache, &a, &m, d1, 300, 1);
        MsgLayout    l2    = layoutmsg(&cache, &a, &m, d2, 300, 1);
        MsgLayout    l3    = layoutmsg(&cache, &a, &m, d2, 200, 1);
        MsgLayout    l4    = layoutmsg(&cache, &a, &m, d2, 300, 2);
        expect(t, "layout.reuse", istr(&a, l1.blocks[0].bl == l2.blocks[0].bl), "1");
        expect(t, "layout.tailnew", istr(&a, l1.blocks[1].bl != l2.blocks[1].bl), "1");
        expect(t, "layout.width", istr(&a, l2.blocks[0].bl != l3.blocks[0].bl), "1");
        expect(t, "layout.scale", istr(&a, l2.blocks[0].bl != l4.blocks[0].bl), "1");
    }

    // Two tables with the same first cell are not confused
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        LayoutCache *cache = 0;
        Doc *d1 = parsedoc(&a, "| a | b |\n|---|---|\n| 1 | 2 |", 0);
        Doc *d2 = parsedoc(&a, "| a | b |\n|---|---|\n| 1 | 222222 |", 0);
        MsgLayout l1 = layoutmsg(&cache, &a, &m, d1, 400, 1);
        MsgLayout l2 = layoutmsg(&cache, &a, &m, d2, 400, 1);
        expect(t, "layout.tablekey", istr(&a, l1.blocks[0].bl != l2.blocks[0].bl), "1");
    }

    // Pathological widths: nothing fits, yet every character is placed
    {
        Arena a = perm;
        Str   s = msgshow(&a, "ab cd", 1);
        expect(t, "layout.narrow", s, "0:0[a] 20:0[b ] 40:0[c] 60:0[d] h=80");
    }

    // A file's lines: every row the code font's height, empty lines
    // and wrapped rows too, and no gaps, so that line k is Placed k
    {
        Arena        a     = perm;
        Measure      m     = fixedmeasure();
        m.font = smallcodefont;
        LayoutCache *cache = 0;
        Doc         *d     = parsesource(&a, "abcdefg\n\n\txy\n", {}, 0);
        MsgLayout    ml    = layoutmsg(&cache, &a, &m, d, 50, 1);
        Buf          b(&a, 256);
        for (iz i = 0; i < ml.blocks.len; i++) {
            Placed *p = &ml.blocks[i];
            print(&b, (i64)p->block);
            putbyte(&b, '=');
            for (iz k = 0; k < p->bl->lines.len; k++) {
                Line *l = &p->bl->lines[k];
                print(&b, (i64)(p->y + l->y));
                putbyte(&b, '+');
                print(&b, (i64)l->h);
                putbyte(&b, '/');
                print(&b, (i64)l->base);
                putbyte(&b, ' ');
            }
        }
        print(&b, "h=");
        print(&b, (i64)ml.h);
        expect(t, "layout.lines", finish(&b),
               "0=0+14/11 14+14/11 1=28+14/11 2=42+14/11 56+14/11 h=70");
        expect(t, "layout.linetab", layoutshow(&a, d, &ml.blocks[2]), "42:0[>]40[x] 56:0[y] ");
        Doc       *e  = parsesource(&a, "ab\n\n\nc", {}, 0);
        MsgLayout  el = layoutmsg(&cache, &a, &m, e, 50, 1);
        expect(t, "layout.liney", istr(&a, (i64)msgy(e, &el, 4)), "28");
        expect(t, "layout.linehit", istr(&a, msghit(&m, e, &el, 30, 30)), "4");

        // The row of an offset, as "y+h@x": on a line wrapped to three
        // rows, the second row's, its x as runx has it; an empty line
        // its own, at x 0
        auto rowstr = [&](MsgRow r) {
            Buf b(&a, 32);
            print(&b, (i64)r.y);
            putbyte(&b, '+');
            print(&b, (i64)r.h);
            putbyte(&b, '@');
            print(&b, (i64)r.x);
            return finish(&b);
        };
        Doc       *w  = parsesource(&a, "abcdefghijklmn\nz\n", {}, 0);
        MsgLayout  wl = layoutmsg(&cache, &a, &m, w, 50, 1);
        BlockLayout *wb = wl.blocks[0].bl;
        expect(t, "layout.rowrows", istr(&a, wb->lines.len), "3");
        MsgRow r = msgrowat(&m, w, &wl, 7);
        Line  *l = &wb->lines[1];
        Piece *pw = w->pieces.data + w->blocks[0].piece0;
        f32    x = runx(&m, pw, &wb->runs[l->run0+l->nrun-1], 7);
        expect(t, "layout.rowat", rowstr(r), "14+14@20");
        expect(t, "layout.rowatx", istr(&a, r.x==x && l->nrun==1), "1");

        // A row of several runs: x in the last run that begins at or
        // before the offset, not the row's first or last run
        Doc       *v  = parsesource(&a, "ab\tcd\tef\n", {}, 0);
        MsgLayout  vl = layoutmsg(&cache, &a, &m, v, 500, 1);
        expect(t, "layout.rowruns", layoutshow(&a, v, &vl.blocks[0]),
               "0:0[ab]20[>]40[cd]60[>]80[ef] ");
        Line  *vline = &vl.blocks[0].bl->lines[0];
        Run   *vr    = &vl.blocks[0].bl->runs[vline->run0];
        Piece *pv    = v->pieces.data + v->blocks[0].piece0;
        f32    x4    = msgrowat(&m, v, &vl, 4).x;
        f32    x1    = msgrowat(&m, v, &vl, 1).x;
        expect(t, "layout.rowatrun", istr(&a, x4==runx(&m, pv, &vr[2], 4)), "1");
        expect(t, "layout.rowatrun", istr(&a, x4!=runx(&m, pv, &vr[0], 4)), "1");
        expect(t, "layout.rowatrun", istr(&a, x4!=runx(&m, pv, &vr[4], 4)), "1");
        expect(t, "layout.rowatrun", istr(&a, x1==runx(&m, pv, &vr[0], 1)), "1");
        expect(t, "layout.rowatrun", istr(&a, x1!=runx(&m, pv, &vr[4], 1)), "1");
        expect(t, "layout.rowaty", istr(&a, r.y==msgy(w, &wl, 7)), "1");
        expect(t, "layout.rowatnom", rowstr(msgrowat(0, w, &wl, 7)), "14+14@0");
        expect(t, "layout.rowatnext", rowstr(msgrowat(&m, w, &wl, 15)), "42+14@0");
        expect(t, "layout.rowatempty", rowstr(msgrowat(&m, e, &el, 4)), "28+14@0");
    }
}
