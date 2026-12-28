// Charts and diagrams in text: a fenced ```vega-lite block of JSON
// (doc.cpp's DocBlock.chart) drawn as the chart its spec describes
// (chart.cpp), or a ```mermaid block as its diagram (diagram.cpp), in
// place of its code, once its fence is closed
//
// Here a diagram is a chart without data: its node in the memo holds it
// parsed in place of a spec, or the spec that its parser wrote where it is
// a chart (a pie), and its scene, menu, buttons and note are a chart's, in
// words of its own.
//
// Layout asks for a chart block's box through Measure.chart
// (chartboxhook) as it lays a text out: the chart's size at the
// column's width, its scene's, or, while its data file is read, the
// size it had (or the spec's height); for one not drawn, its code under
// a dim line, "Chart not drawn: why". While a message streams, an open
// fence shows its code alone, and a finished message's says it is not
// closed.
//
// Each view's cache (ViewCache.charts, a ChartMemo trie) keeps a spec
// parsed, by its block's code (chartkey), and the chart prepared from
// it, and from a data file's version, with its scene at the widths last
// drawn: a failure too, so that nothing is tried again each frame. They
// go with the cache's documents (cachereset). Parsing and preparing
// take scratch of their own (Charts.r): a spec's JSON tree is up to 40
// times its 2 MiB.
//
// A spec's data file (data.url) is an entry of the image cache's
// (inline.cpp), by its path and the spec's code: it loads by itself
// inside the folder the text is from, outside it after a click on Show,
// never from the web; it is read on the window's pool, there parsed by
// chartload, and checked as images are, so a rewritten CSV draws anew.
// A prepared chart refers to its entry's rows, so it is keyed by their
// version (InlineImg.ver), new with each read, and never used past it.
//
// Drawing (drawchart) resolves the scene's paints through the theme's
// palette at draw time, so a theme change needs nothing made again. The
// mark under the mouse is outlined and its readout shown; a right click
// opens the chart's menu; Copy and Source (drawcodecopy) show while the
// mouse is over it. A block shown as its source (View.chartsrc) is code
// again, with a Chart button beside its Copy and Show chart in the
// transcript's menu when right-clicked (ui.cpp).
//
// A click on a diagram shows it whole in the Diagram window
// (drawdiagram), as its source has it: a narrow column may have turned
// it, or made it small.
//
// This is free and unencumbered software released into the public domain.

enum : i32 { CHART_FITS = 2 };  // scenes kept per chart, by width

// A chart's scene at a width, unit, font size and display density.
struct ChartFit {
    ChartScene scene;
    b32        made;
    f32        width, height, unit, font, fb;
};

// A block parsed (key: chartkey's), or a chart prepared from a data file
// (key: that with the data's version): a 4-ary hash trie, as HlMemo is.
// A spec with its data inline is prepared in its own node.
struct ChartMemo {
    ChartMemo *child[4];
    u64        key;
    ChartSpec *spec;     // a spec's node: parsed, else why
    Diagram   *diagram;  // a diagram's: likewise
    ChartPrep *prep;     // prepared, else why
    Str        why;
    b32        tried;    // prepared or failed: prep or why
    f32        lastw;    // a spec's node: its box as last shown, kept
    f32        lasth;    //   while its data is read again
    ChartFit   fits[CHART_FITS];
    i32        nextfit;
};

// A block's key: its code's, and what it is drawn as, since an empty
// block's code has the same key in any language.
static u64 chartkey(DocBlock *b)
{
    return b->codekey ^ (u64)b->chart*0x9e3779b97f4a7c15u;
}

// The node of key, null if none.
static ChartMemo *chartmemofind(ViewCache *c, u64 key)
{
    ChartMemo *m = c ? c->charts : 0;
    for (u64 h = key; m && m->key!=key; h <<= 2) {
        m = m->child[h>>62];
    }
    return m;
}

// The node of key, made if new.
static ChartMemo *chartmemo(ViewCache *c, u64 key)
{
    ChartMemo **m = &c->charts;
    for (u64 h = key; *m; h <<= 2) {
        if ((*m)->key == key) {
            return *m;
        }
        m = &(*m)->child[h>>62];
    }
    *m = alloc<ChartMemo>(&c->arena);
    (*m)->key = key;
    return *m;
}

// The scratch for parsing and preparing, its own: layout may run in the
// frame's. Its commit past a few MiB is given back after each use
// (chartscratchdone), as a big spec's tree is rare.
static Arena chartscratch(Gui *g)
{
    if (!g->chart.r) {
        g->chart.r = os_reserve(g->os, CHART_MEM);
    }
    return g->chart.r ? newarena(g->chart.r) : Arena{};
}

static void chartscratchdone(Gui *g)
{
    if (g->chart.r) {
        regiondecommit(g->chart.r, (iz)4<<20);
    }
}

// Text measured as drawn: the small text of headers and rows for axis
// labels and text marks (and its bold), the base font for titles, its
// bold for the chart's.
static ImFont *chartfont(Gui *g, i32 font, f32 *size)
{
    Fonts *f     = &g->fonts;
    b32    small = font==CHART_SMALL || font==CHART_SMALLBOLD || font==CHART_SLANT;
    b32    bold  = font==CHART_BOLD || font==CHART_SMALLBOLD;
    *size = small ? smallsize(f) : stylesize(f, 0);
    return stylefont(f, bold ? STYLE_BOLD : font==CHART_SLANT ? STYLE_ITALIC : 0);
}

static f32 chartfb()
{
    f32 fb = ImGui::GetIO().DisplayFramebufferScale.x;
    return fb>0 ? fb : 1;
}

// A font's size at a scale: to whole pixels on the display, as smallsize's.
static f32 chartscaled(f32 size, f32 scale)
{
    if (scale>0 && scale!=1) {
        f32 fb = chartfb();
        size = roundf(size*scale*fb) / fb;
        size = size>1 ? size : 1;
    }
    return size;
}

// Text on one line, a newline drawn as a space, as a canvas does: its
// width line by line, each newline a space, at the size it is drawn at.
static f32 chartwidth(void *ctx, i32 font, f32 scale, Str s)
{
    f32     size = 0;
    ImFont *f    = chartfont((Gui *)ctx, font, &size);
    f32     w    = 0;
    size = chartscaled(size, scale);
    for (Cut c = cut(s, '\n');; c = cut(c.tail, '\n')) {
        w += f->CalcTextSizeA(size, 1e9f, 0, c.head.cdata, c.head.cdata+c.head.len).x;
        if (!c.ok) {
            break;
        }
        w += f->CalcTextSizeA(size, 1e9f, 0, " ", 0).x;
    }
    return w;
}

static ChartMeasure chartmeasure(Gui *g)
{
    ChartMeasure m = {};
    m.width = chartwidth;
    m.ctx   = g;
    for (i32 k = 0; k < CHART_FONTS; k++) {
        f32 size = 0;
        chartfont(g, k, &size);
        m.lineh[k] = (f32)(i32)(size*1.3f + 0.5f);  // as fontmetrics
    }
    return m;
}

static f32 chartzoom(Gui *g)
{
    return g->scale * g->zoom;
}

// A block's node parsed, and a chart prepared if its data is inline. A
// diagram may be a chart: a pie, say, whose parser writes its spec.
static void chartparsed(Gui *g, ViewCache *c, ChartMemo *n, DocBlock *b)
{
    Arena s    = chartscratch(g);
    if (!s.region) {
        n->why = "there is too little memory";
        return;
    }
    Str   spec = b->code;
    i32   lang = b->chart;
    if (lang == CHL_MERMAID) {
        n->diagram = diagramparse(&c->arena, s, b->code, &n->why);
        if (n->diagram && n->diagram->spec.len) {
            spec       = n->diagram->spec;
            lang       = CHL_VEGALITE;
            n->diagram = 0;
        }
    }
    if (lang != CHL_MERMAID) {
        n->spec = chartparse(&c->arena, s, spec, lang, &n->why);
        if (n->spec && !charturl(n->spec).url.len) {
            n->prep  = chartprepare(&c->arena, s, n->spec, 0, &n->why);
            n->tried = 1;
        }
    }
    if (!n->spec && !n->diagram && !n->why.len) {
        n->why = b->chart==CHL_MERMAID ? Str("too large to draw") : "too much data";
    }
    chartscratchdone(g);
}

// A node's scene at a width, made if not kept. One that is the same at
// any greater width is made once for them all. It may be for a height too
// (as chartscene and diagramscene have it), and a diagram's for no width in
// particular.
static ChartScene *chartfit(Gui *g, ViewCache *c, ChartMemo *n, f32 width, f32 height)
{
    f32 unit = chartzoom(g);
    f32 font = g->fonts.size;
    f32 fb   = chartfb();
    for (i32 k = 0; k < CHART_FITS; k++) {
        ChartFit *f    = &n->fits[k];
        b32       same = f->width==width && f->height==height;
        b32       any  = f->scene.any && (f->height>0)==(height>0) &&
                         (width<=0 || f->scene.w<=width) && (height<=0 || f->scene.h<=height);
        if (f->made && f->unit==unit && f->font==font && f->fb==fb && (same || any)) {
            return &f->scene;
        }
    }
    ChartFit *f = &n->fits[n->nextfit];
    n->nextfit = (n->nextfit + 1) % CHART_FITS;
    ChartMeasure m = chartmeasure(g);
    f->scene = n->diagram ? diagramscene(&c->arena, chartscratch(g), n->diagram, width, unit, &m, height)
                          : chartscene(&c->arena, chartscratch(g), n->prep, width, unit, &m, height);
    f->made   = 1;
    f->width  = width;
    f->height = height;
    f->unit   = unit;
    f->font   = font;
    f->fb     = fb;
    chartscratchdone(g);
    return &f->scene;
}

// A data file's entry's key: its path's, with its spec's code, as its
// rows are those its spec reads.
static u64 chartdatakey(u64 pathkey, u64 codekey)
{
    return pathkey ^ (codekey*0x9e3779b97f4a7c15u | 1);
}

// A new entry's spec, kept to be parsed again by each read.
static b32 chartentry(Gui *g, InlineImg *e, DocBlock *b)
{
    Region *r = os_reserve(g->os, b->code.len + 4096);
    if (!r) {
        return 0;
    }
    Arena k = newarena(r);
    e->chart = 1;
    e->lang  = b->chart;
    e->spec  = r;
    e->code  = clone(&k, b->code);
    return 1;
}

// What a chart block shows (ChartSeen's kinds): its chart, its box
// while its data is read, or a note (why) above its code.
struct ChartShow {
    i32         kind;     // CHS_*
    ChartMemo  *spec;     // its block's node
    ChartMemo  *node;     // its prepared chart's
    ChartScene *scene;    // CHS_CHART's
    InlineImg  *e;        // its data file's entry, if any
    InlineAt    at;       // and where it is
    b32         outside;  // CHS_NOTE: its data outside the folder: Show
    Str         why;
    f32         w, h;
    u64         data;     // its data's version, 0 for inline
};

// Why a data file's entry failed, for "Chart not drawn: ...": its
// reason as a clause.
static Str chartwhyof(Arena *a, Str why)
{
    if (!why.len || why[0]<'A' || why[0]>'Z') {
        return why;
    }
    Str r = clone(a, why);
    r.data[0] += 0x20;
    return r;
}

// What closed chart block b shows, in a room width wide, from where its
// text is (at, null for nowhere), as c keeps it; its data file's entry
// wanted, made if new and it may be read by itself. a holds paths.
static ChartShow chartshow(Gui *g, ViewCache *c, Arena *a, ImgWhere *at, DocBlock *b, f32 width)
{
    ChartShow  r  = {};
    ChartMemo *sn = chartmemo(c, chartkey(b));
    r.spec = sn;
    r.kind = CHS_NOTE;
    if (!sn->spec && !sn->diagram && !sn->why.len) {
        chartparsed(g, c, sn, b);
    }
    if (!sn->spec && !sn->diagram) {
        r.why = sn->why;
        return r;
    }

    ChartMemo *pn = sn;
    ChartUrl   u  = sn->spec ? charturl(sn->spec) : ChartUrl{};
    if (u.url.len) {
        if (PHONEPAGE) {
            r.why = "its data is in a file on the computer";
            return r;
        }
        if (!at) {
            r.why = "its data file is in no folder here";
            return r;
        }
        r.at = inlineat(g, a, at, u.url);
        if (r.at.kind == INLAT_NONE) {
            r.why = r.at.toolong ? Str("its data file's path is too long")
                                 : Str("its data isn't a file here");
            return r;
        }
        u64        key = chartdatakey(r.at.key, b->codekey);
        b32        ok  = r.at.rootlen>=0 || inlineallowed(g, r.at.key);
        InlineImg *e   = inlinefind(g, key, at->host, r.at.path);
        if (!e && !ok) {
            r.outside = 1;
            r.why     = "its data is outside the working folder";
            return r;
        } else if (!e) {
            iz rootlen = inlineallowed(g, r.at.key) ? -1 : r.at.rootlen;
            e = inlinemake(g, key, at->host, r.at.path, rootlen);
            if (e && !chartentry(g, e, b)) {
                e->state = INL_FAILED;
                inlinewhy(e, "There is no memory to show it");
            }
            if (!e) {
                g->inl.missed = 1;  // laid out again once one is made
            }
        }
        r.e = e;
        if (e) {
            e->used = g->total.frames;
            if (e->room.unit <= 0) {
                e->room = inlineroom(g, width);  // wanted
            }
        }
        if (e && e->state==INL_ASK) {
            r.outside = 1;
            r.why     = "its data is outside the working folder";
            return r;
        } else if (e && e->state==INL_FAILED) {
            r.why = chartwhyof(a, inlineerr(e));
            return r;
        } else if (!e || e->state!=INL_READY || !e->table) {
            ChartMeasure m = chartmeasure(g);
            r.kind = CHS_LOADING;
            r.w    = sn->lastw>0 && sn->lastw<=width ? sn->lastw : width;
            r.h    = sn->lasth>0 ? sn->lasth : chartheight(sn->spec, width, chartzoom(g), &m);
            return r;
        }
        r.data = chartdatakey(e->key, e->ver);
        pn     = chartmemo(c, chartkey(b) ^ (r.data*0xd6e8feb86659fd93u | 2));
        if (!pn->tried) {
            pn->prep  = chartprepare(&c->arena, chartscratch(g), sn->spec, e->table, &pn->why);
            pn->tried = 1;
            chartscratchdone(g);
        }
    }

    r.node = pn;
    if (!pn->prep && !pn->diagram) {
        r.why = pn->why.len ? pn->why : Str("no data");
        return r;
    }
    ChartScene *s = chartfit(g, c, pn, width, 0);
    if (!s->len || s->why.len) {
        r.why = s->why.len ? s->why : Str("nothing to draw");
        return r;
    }
    r.kind   = CHS_CHART;
    r.scene  = s;
    r.w      = s->w;
    r.h      = s->h;
    sn->lastw = s->w;
    sn->lasth = s->h;
    return r;
}

// Measure.chart: a closed chart block's box in a text laid out from
// where the text is (at), width wide; 0 by 0 for its code, as its
// view shows it as source, with note when it is not drawn.
static ImgBox chartboxhook(void *ctx, Measure *m, Doc *d, i32 bi, f32 width)
{
    Gui      *g = (Gui *)ctx;
    View     *v = (View *)m->chartctx;
    DocBlock *b = &d->blocks[bi];
    ImgBox    r = {};
    if (!v || chartsrcon(v, m->chartmsg, b)) {
        return r;  // its code
    }
    Arena a = inlinescratch(g);
    if (!a.beg) {
        return r;
    }
    ChartShow sh = chartshow(g, v->c, &a, m->at, b, width);
    Hash64    h  = {(u64)sh.kind + 1};
    if (sh.kind==CHS_CHART || sh.kind==CHS_LOADING) {
        u32 w = 0, hh = 0;
        __builtin_memcpy(&w, &sh.w, 4);
        __builtin_memcpy(&hh, &sh.h, 4);
        r.w = sh.w;
        r.h = sh.h;
        hashword(&h, w);
        hashword(&h, hh);
        hashword(&h, (u64)(chartfb()*100 + 0.5f));
    } else {
        r.note = 1;
    }
    r.key = hashfinal(&h);
    return r;
}


// Drawing

// An author's color as a line on this theme (themehue), which takes some
// thousands of divisions: kept by color until the theme changes
// (applytheme).
static u32 charthue(Gui *g, u32 rgb)
{
    ChartHue *h = &g->chart.hues[(rgb*0x9e3779b1u) >> 26];
    static_assert(countof(g->chart.hues) == 64);
    if (h->rgb != rgb) {
        h->rgb  = rgb;
        h->seen = themehue(g->pal, rgb);
    }
    return h->seen;
}

// The color that is t of the way from a to b.
static u32 chartmix(u32 a, u32 b, f32 t)
{
    u32 r = 0;
    for (i32 s = 0; s < 32; s += 8) {
        f32 x = (f32)(a>>s & 0xff);
        f32 y = (f32)(b>>s & 0xff);
        r |= (u32)(x + (y - x)*t + 0.5f) << s;
    }
    return r;
}

// A paint's color now, in the theme's palette, at alpha.
static u32 chartcolor(Gui *g, ChartPaint p, f32 alpha)
{
    Palette *pal = g->pal;
    u32      c   = pal->text;
    switch (p.kind) {
    case CP_TEXT:   c = pal->text;  break;
    case CP_DIM:    c = pal->dim;   break;
    case CP_RULE:   c = pal->rule;  break;
    case CP_BG:     c = pal->panel; break;
    case CP_SERIES: c = pal->series[(p.index%10 + 10) % 10]; break;
    case CP_RGB:    c = p.rgb;      break;
    case CP_HUE:    c = charthue(g, p.rgb); break;
    case CP_RAMP:   c = chartmix(pal->ramp[0], pal->ramp[1], p.t<0 ? 0 : p.t>1 ? 1 : p.t); break;
    }
    f32 o = p.opacity<0 ? 0 : p.opacity>1 ? 1 : p.opacity;
    return fade(c, alpha*o);
}

static f32 chartsnap(f32 v, f32 fb)
{
    return inlinesnap(v, fb);
}

// The far corner of a clip rectangle, up to a whole device pixel: the
// OpenGL renderer rounds a clip rectangle's size down, off its top.
static ImVec2 chartclip(ImVec2 z, f32 fb)
{
    ImVec2 r = v2(chartsnap(z.x, fb), chartsnap(z.y, fb));
    return v2(r.x<z.x ? r.x + 1/fb : r.x, r.y<z.y ? r.y + 1/fb : r.y);
}

// Clips to the box of a scene, and what reaches past its sides: the points
// that are at them.
static void chartpushclip(Gui *g, ImDrawList *dl, ImVec2 p0, ImVec2 p1)
{
    f32 o = 12*chartzoom(g);
    dl->PushClipRect(v2(p0.x-o, p0.y-o), chartclip(v2(p1.x+o, p1.y+o), chartfb()), true);
}

// A filled rectangle snapped to device pixels, a pixel at least where
// it has any size, its corners rounded by round.
static void chartrect(ImDrawList *dl, f32 x0, f32 y0, f32 x1, f32 y1, f32 fb, u32 col, f32 round = 0)
{
    f32 a = chartsnap(x0<x1 ? x0 : x1, fb), z = chartsnap(x0<x1 ? x1 : x0, fb);
    f32 b = chartsnap(y0<y1 ? y0 : y1, fb), w = chartsnap(y0<y1 ? y1 : y0, fb);
    z = z>a ? z : a + 1/fb;
    w = w>b ? w : b + 1/fb;
    dl->AddRectFilled(v2(a, b), v2(z, w), col, round);
}

// A rectangle's outline: its strips (chart.cpp's chartframe), or with
// its corners rounded, one stroke on the same pixels.
static void chartoutline(ImDrawList *dl, f32 x0, f32 y0, f32 x1, f32 y1, f32 w, f32 fb, u32 col,
                         f32 round)
{
    ChartFrame f = chartframe(x0, y0, x1, y1, w, fb);
    if (round>0 && f.n==4) {
        f32 t = f.y1[0] - f.y0[0];
        dl->AddRect(v2(f.x0[0], f.y0[0]), v2(f.x1[1], f.y1[1]), col, round + t/2, t);
        return;
    }
    for (i32 i = 0; i < f.n; i++) {
        chartrect(dl, f.x0[i], f.y0[i], f.x1[i], f.y1[i], fb, col);
    }
}

// Whether any of a box w wider and taller each way is in sight.
static b32 chartinsight(ImDrawList *dl, ImVec2 a, ImVec2 z, f32 w)
{
    ImVec2 c0 = dl->GetClipRectMin();
    ImVec2 c1 = dl->GetClipRectMax();
    return a.x-w<c1.x && z.x+w>c0.x && a.y-w<c1.y && z.y+w>c0.y;
}

// A line across or down in whole device pixels, crisp. Dashed, the
// dashes in sight.
static void charthair(ImDrawList *dl, ImVec2 a, ImVec2 z, f32 w, f32 dash, f32 fb, u32 col)
{
    b32 across = a.y == z.y;
    f32 t      = (f32)(i32)(w*fb + 0.5f);
    t = (t<1 ? 1 : t) / fb;
    f32 side = chartsnap((across ? a.y : a.x) - t/2, fb);
    f32 beg  = across ? a.x : a.y;
    f32 end  = across ? z.x : z.y;
    if (dash <= 0) {
        if (across) {
            chartrect(dl, beg, side, end, side+t, fb, col);
        } else {
            chartrect(dl, side, beg, side+t, end, fb, col);
        }
        return;
    }
    ImVec2 lo = v2(a.x<z.x ? a.x : z.x, a.y<z.y ? a.y : z.y);
    ImVec2 hi = v2(a.x<z.x ? z.x : a.x, a.y<z.y ? z.y : a.y);
    if (!chartinsight(dl, lo, hi, t)) {
        return;
    }
    f32 step = dash * 1.75f;
    f32 from = across ? lo.x : lo.y;
    f32 to   = across ? hi.x : hi.y;
    f32 c0   = across ? dl->GetClipRectMin().x : dl->GetClipRectMin().y;
    f32 c1   = across ? dl->GetClipRectMax().x : dl->GetClipRectMax().y;
    i32 k    = c0>from ? (i32)((c0 - from)/step) : 0;
    for (f32 v; (v = from + (f32)k*step)<to && v<c1; k++) {
        f32 e = v+dash<to ? v+dash : to;
        if (across) {
            chartrect(dl, v, side, e, side+t, fb, col);
        } else {
            chartrect(dl, side, v, side+t, e, fb, col);
        }
    }
}

// A dashed line through n points, its dashes bent around its corners.
static void chartdashes(Arena scratch, ImDrawList *dl, ImVec2 *pts, i32 n, f32 w, f32 dash, u32 col)
{
    ImVec2 lo = pts[0];
    ImVec2 hi = pts[0];
    for (i32 i = 1; i < n; i++) {
        lo = v2(pts[i].x<lo.x ? pts[i].x : lo.x, pts[i].y<lo.y ? pts[i].y : lo.y);
        hi = v2(pts[i].x>hi.x ? pts[i].x : hi.x, pts[i].y>hi.y ? pts[i].y : hi.y);
    }
    if (!chartinsight(dl, lo, hi, w)) {
        return;
    }
    ImVec2 *run  = alloc<ImVec2>(&scratch, n + 1);  // the dash so far
    i32     len  = 0;
    b32     on   = 1;     // in a dash, not a gap
    f32     left = dash;  // of it
    run[len++] = pts[0];
    for (i32 i = 1; i < n; i++) {
        ImVec2 a = pts[i-1];
        f32    x = pts[i].x - a.x;
        f32    y = pts[i].y - a.y;
        f32    d = (f32)pdfsqrt(x*x + y*y);
        f32    s = 0;  // how far along
        for (; d-s > left; left = on ? dash : dash*0.75f) {
            s += left;
            ImVec2 p = v2(a.x + x*s/d, a.y + y*s/d);
            if (on) {
                run[len++] = p;
                dl->AddPolyline(run, len, col, w);
                len = 0;
            } else {
                run[len++] = p;
            }
            on = !on;
        }
        left -= d - s;
        if (on) {
            run[len++] = pts[i];
        }
    }
    if (on && len>1) {
        dl->AddPolyline(run, len, col, w);
    }
}

// An arc's path, its angles from 12 o'clock clockwise as chart.cpp's. In
// a number of segments of its own, a tenth of a pixel off the circle: with
// ImGui's, a short arc that ends at 12 o'clock has no end, and isn't drawn.
static void chartarcpath(ImDrawList *dl, ImVec2 c, f32 r0, f32 r1, f32 a0, f32 a1)
{
    f32 q = 1.5707963267948966f;  // ImGui's 0 is 3 o'clock
    i32 n = 1 + (i32)((a1 - a0)*ImSqrt(r1/0.8f));
    dl->PathArcTo(c, r1, a0-q, a1-q, n);
    if (r0 > 0) {
        dl->PathArcTo(c, r0, a1-q, a0-q, n);
    } else {
        dl->PathLineTo(c);
    }
}

// An arc filled: a whole ring in two halves, as one path would meet
// itself.
static void chartarc(ImDrawList *dl, ImVec2 c, ChartItem *it, u32 col)
{
    f32 a0 = it->a0, a1 = it->a1;
    if (a1-a0 > 6.28f) {
        f32 m = (a0 + a1)/2;
        chartarcpath(dl, c, it->r0, it->r1, a0, m);
        dl->PathFillConcave(col);
        a0 = m;
    }
    if (a1 > a0) {
        chartarcpath(dl, c, it->r0, it->r1, a0, a1);
        dl->PathFillConcave(col);
    }
}

// How many straight pieces a band's k-th is drawn in: so many that an S is
// within a tenth of a device pixel.
static i32 chartbandcuts(ChartItem *it, i32 k, f32 fb)
{
    f32 y = it->pts[k].y - it->pts[k-1].y;
    i32 n = 1 + (i32)ImSqrt(7.5f*fb*(y<0 ? -y : y));
    return n<100 ? n : 100;
}

// A place on a band's top, j of n pieces into its k-th.
static ImVec2 chartbandat(ChartItem *it, ImVec2 p0, i32 k, i32 j, i32 n)
{
    f32 a = it->pts[k-1].x;
    f32 x = a + (it->pts[k].x - a)*(f32)j/(f32)n;
    return v2(p0.x + x, p0.y + (f32)chartbandy(it, x));
}

// A band filled from color c0 to c1, a device pixel thick at least: a strip
// of quads that share their corners, so that no seams show, its edges faded
// out over a device pixel.
static void chartband(ImDrawList *dl, ImVec2 p0, ChartItem *it, f32 fb, u32 c0, u32 c1)
{
    i32    n  = 1;
    ImVec2 lo = v2(p0.x + it->pts[0].x, p0.y + it->pts[0].y);
    ImVec2 hi = lo;
    for (i32 k = 1; k < it->npts; k++) {
        n   += chartbandcuts(it, k, fb);
        hi.x = p0.x + it->pts[k].x;
        lo.y = ImMin(lo.y, p0.y + it->pts[k].y);
        hi.y = ImMax(hi.y, p0.y + it->pts[k].y);
    }
    if (!chartinsight(dl, lo, v2(hi.x, hi.y + it->r1), 1)) {
        return;
    }
    dl->PrimReserve(18*(n - 1), 4*n);
    ImVec2 uv   = dl->_Data->TexUvWhitePixel;
    f32    wide = hi.x>lo.x ? hi.x - lo.x : 1;
    for (i32 k = 1, i = 0; k < it->npts; k++) {
        i32 cuts = chartbandcuts(it, k, fb);
        f32 dx   = it->pts[k].x - it->pts[k-1].x;
        f32 dy   = it->pts[k].y - it->pts[k-1].y;
        for (i32 j = k>1; j <= cuts; j++, i++) {
            f32    t     = (f32)j/(f32)cuts;
            f32    slope = dx>0 ? 6*t*(1 - t)*dy/dx : 0;
            f32    px    = ImSqrt(1 + slope*slope)/fb;  // one across it, straight down
            ImVec2 p     = chartbandat(it, p0, k, j, cuts);
            f32    mid   = p.y + it->r1/2;
            f32    half  = ImMax(it->r1, px)/2;
            u32    col   = chartmix(c0, c1, (p.x - lo.x)/wide);
            u32    none  = col & ~IM_COL32_A_MASK;
            f32    at[]  = {-half - px/2, -half + px/2, half - px/2, half + px/2};
            for (i32 e = 0; e < 4; e++) {
                dl->PrimWriteVtx(v2(p.x, mid + at[e]), uv, e==1 || e==2 ? col : none);
            }
            for (i32 e = 0; i && e<3; e++) {
                u32 v = dl->_VtxCurrentIdx - 8 + (u32)e;
                u32 q[] = {v, v+4, v+5, v, v+5, v+1};
                for (i32 c = 0; c < countof(q); c++) {
                    dl->PrimWriteIdx((ImDrawIdx)q[c]);
                }
            }
        }
    }
}

// A band's outline.
static void chartbandline(ImDrawList *dl, ImVec2 p0, ChartItem *it, f32 fb, u32 col, f32 w)
{
    for (i32 k = 1; k < it->npts; k++) {
        i32 cuts = chartbandcuts(it, k, fb);
        for (i32 j = k>1; j <= cuts; j++) {
            dl->PathLineTo(chartbandat(it, p0, k, j, cuts));
        }
    }
    for (i32 k = it->npts-1; k > 0; k--) {
        i32 cuts = chartbandcuts(it, k, fb);
        for (i32 j = cuts - (k<it->npts-1); j >= 0; j--) {
            ImVec2 p = chartbandat(it, p0, k, j, cuts);
            dl->PathLineTo(v2(p.x, p.y + it->r1));
        }
    }
    dl->PathStroke(col, w, ImDrawFlags_Closed);
}

// A text item's top left: its box of a line's height (as chart.cpp
// measures it), the glyphs centered in it, on one line (chartwidth).
static void charttext(Gui *g, Arena scratch, ImDrawList *dl, ImVec2 p0, ChartItem *it, u32 col, f32 lineh)
{
    f32     size = 0;
    ImFont *f    = chartfont(g, it->font, &size);
    Str     s    = it->text;
    if (!s.len) {
        return;
    }
    if (find(s, "\n") >= 0) {
        Str flat = {allocbytes(&scratch, s.len), s.len};
        for (iz i = 0; i < s.len; i++) {
            flat.data[i] = s[i]=='\n' ? ' ' : s[i];
        }
        s = flat;
    }
    size   = chartscaled(size, it->scale);
    lineh *= it->scale>0 ? it->scale : 1;
    f32     w    = f->CalcTextSizeA(size, 1e9f, 0, s.cdata, s.cdata+s.len).x;
    f32     x    = p0.x + it->x0 - (it->align==CA_CENTER ? w/2 : it->align==CA_RIGHT ? w : 0);
    f32     y    = p0.y + it->y0 - (it->baseline==CB_MIDDLE ? lineh/2 :
                                    it->baseline==CB_BOTTOM ? lineh : 0);
    y += (lineh - size)/2;
    dl->AddText(f, size, v2(x, y), col, s.cdata, s.cdata+s.len);
    if (it->stroke > 0) {
        dl->AddLine(v2(x, y + 0.94f*size), v2(x + w, y + 0.94f*size), col, it->stroke);
    }
}

// An arc's outline: a whole ring as its circles, since one path would
// meet itself.
static void chartarcline(ImDrawList *dl, ImVec2 c, ChartItem *it, u32 col)
{
    if (it->a1-it->a0 > 6.28f) {
        dl->AddCircle(c, it->r1, col, 0, it->stroke);
        if (it->r0 > 0) {
            dl->AddCircle(c, it->r0, col, 0, it->stroke);
        }
    } else if (it->a1 > it->a0) {
        chartarcpath(dl, c, it->r0, it->r1, it->a0, it->a1);
        dl->PathStroke(col, it->stroke, ImDrawFlags_Closed);
    }
}

// A scene drawn from p0, snapped to device pixels (fb a unit).
static void drawscene(Gui *g, Arena scratch, ImDrawList *dl, ChartScene *s, ImVec2 p0,
                      f32 fb, f32 alpha)
{
    ChartMeasure m    = chartmeasure(g);
    f32          unit = chartzoom(g);
    ImVec2       pa   = v2(p0.x + s->px0, p0.y + s->py0);
    ImVec2       pz   = v2(p0.x + s->px1, p0.y + s->py1);
    b32          clip = 0;
    for (iz i = 0; i < s->len; i++) {
        ChartItem *it  = s->items + i;
        u32        col = chartcolor(g, it->paint, alpha);
        if (it->clip != clip) {
            if (it->clip) {
                dl->PushClipRect(pa, pz, true);
            } else {
                dl->PopClipRect();
            }
            clip = it->clip;
        }
        ImVec2 a    = v2(p0.x + it->x0, p0.y + it->y0);
        ImVec2 z    = v2(p0.x + it->x1, p0.y + it->y1);
        f32    dash = it->dash*fb<2 ? 0 : it->dash;  // solid if too fine to see
        switch (it->kind) {
        case CI_RECT:
            if (it->stroke > 0) {
                chartoutline(dl, a.x, a.y, z.x, z.y, it->stroke, fb, col, it->r1);
            } else {
                chartrect(dl, a.x, a.y, z.x, z.y, fb, col, it->r1);
            }
            break;
        case CI_SEGMENT:
            if ((a.x==z.x || a.y==z.y) && it->stroke<=1.5f*unit) {
                charthair(dl, a, z, it->stroke, dash, fb, col);
            } else if (dash > 0) {
                ImVec2 ends[] = {a, z};
                chartdashes(scratch, dl, ends, 2, it->stroke, dash, col);
            } else {
                dl->AddLine(a, z, col, it->stroke);
            }
            break;
        case CI_POLY:
        case CI_PATH: {
            if (it->npts < 2) {
                break;
            }
            Arena   t   = scratch;
            ImVec2 *pts = alloc<ImVec2>(&t, it->npts);
            for (i32 k = 0; k < it->npts; k++) {
                pts[k] = v2(p0.x + it->pts[k].x, p0.y + it->pts[k].y);
            }
            f32 w      = it->stroke>0 ? it->stroke : unit;
            b32 closed = it->closed || it->kind==CI_POLY;
            if (it->kind==CI_POLY && it->stroke<=0) {
                dl->AddConvexPolyFilled(pts, it->npts, col);
            } else if (dash>0 && !closed) {
                chartdashes(t, dl, pts, it->npts, w, dash, col);
            } else {
                dl->AddPolyline(pts, it->npts, col, w, closed ? ImDrawFlags_Closed : 0);
            }
        } break;
        case CI_FILL: {
            // Quads between the top edge and the bottom, unblended at
            // their shared edges, which would show as seams
            i32 n = it->npts / 2;
            dl->PushDrawFlag(ImDrawFlags_AAFill, false);
            for (i32 k = 0; k+1 < n; k++) {
                ChartPt t0 = it->pts[k], t1 = it->pts[k+1];
                ChartPt b0 = it->pts[it->npts-1-k], b1 = it->pts[it->npts-2-k];
                dl->AddQuadFilled(v2(p0.x+t0.x, p0.y+t0.y), v2(p0.x+t1.x, p0.y+t1.y),
                                  v2(p0.x+b1.x, p0.y+b1.y), v2(p0.x+b0.x, p0.y+b0.y), col);
            }
            dl->PopDrawFlag();
        } break;
        case CI_ARC:
            if (it->stroke > 0) {
                chartarcline(dl, a, it, col);
            } else {
                chartarc(dl, a, it, col);
            }
            break;
        case CI_CIRCLE:
            if (it->stroke > 0) {
                dl->AddCircle(a, it->r1, col, 0, it->stroke);
            } else {
                dl->AddCircleFilled(a, it->r1, col);
            }
            break;
        case CI_SQUARE: {
            f32 r = it->r1;
            if (it->stroke > 0) {
                dl->AddRect(v2(a.x-r, a.y-r), v2(a.x+r, a.y+r), col, 0, it->stroke);
            } else {
                chartrect(dl, a.x-r, a.y-r, a.x+r, a.y+r, fb, col);
            }
        } break;
        case CI_TEXT: {
            i32 font = it->font>=0 && it->font<CHART_FONTS ? it->font : CHART_SMALL;
            charttext(g, scratch, dl, p0, it, col, m.lineh[font]);
        } break;
        case CI_BAND:
            chartband(dl, p0, it, fb, col, chartcolor(g, it->last, alpha));
            break;
        }
    }
    if (clip) {
        dl->PopClipRect();
    }
}

// The mark hit h points at, outlined.
static void chartoutline(Gui *g, ImDrawList *dl, ChartScene *s, ChartHit *h, ImVec2 p0, f32 alpha)
{
    f32        sc  = g->scale;
    u32        col = fade(g->pal->text, alpha);
    ChartItem *it  = h->item>=0 && h->item<s->len ? s->items+h->item : 0;
    ImVec2     a   = v2(p0.x + h->x0, p0.y + h->y0);
    if (it && (it->kind==CI_RECT || it->kind==CI_SQUARE)) {
        f32    r  = it->kind==CI_SQUARE ? it->r1 : 0;
        ImVec2 i0 = it->kind==CI_SQUARE ? v2(p0.x+it->x0-r, p0.y+it->y0-r) : v2(p0.x+it->x0, p0.y+it->y0);
        ImVec2 i1 = it->kind==CI_SQUARE ? v2(p0.x+it->x0+r, p0.y+it->y0+r) : v2(p0.x+it->x1, p0.y+it->y1);
        dl->AddRect(v2(i0.x<i1.x ? i0.x : i1.x, i0.y<i1.y ? i0.y : i1.y),
                    v2(i0.x<i1.x ? i1.x : i0.x, i0.y<i1.y ? i1.y : i0.y), col,
                    it->kind==CI_RECT ? it->r1 : 0, 1.5f*sc);
    } else if (it && it->kind==CI_CIRCLE) {
        dl->AddCircle(v2(p0.x+it->x0, p0.y+it->y0), it->r1 + 1*sc, col, 0, 1.5f*sc);
    } else if (it && it->kind==CI_ARC) {
        chartarcpath(dl, v2(p0.x+it->x0, p0.y+it->y0), it->r0, it->r1, it->a0, it->a1);
        dl->PathStroke(col, 1.5f*sc, ImDrawFlags_Closed);
    } else if (h->kind == CH_BAND) {
        chartbandline(dl, p0, it, chartfb(), col, 1.5f*sc);
    } else if (h->kind == CH_POINT) {
        dl->AddCircle(a, 4*chartzoom(g), col, 0, 1.5f*sc);
    } else if (h->kind == CH_LINE) {
        dl->AddLine(a, v2(p0.x + h->x1, p0.y + h->y1), col, (it ? it->stroke : 0) + 1.5f*sc);
    } else if (h->kind == CH_BOX) {
        dl->AddRect(a, v2(p0.x + h->x1, p0.y + h->y1), col, 0, 1.5f*sc);
    }
}

// The readout shown now, and kept for the checklist (CHK_CHARTTIP).
static void charttipnow(Gui *g, Arena *a, Str tip)
{
    tipnow("%s", cstr0(a, tip));
    if (g->drive) {
        iz n = tip.len<CHART_TIPMAX ? tip.len : (iz)CHART_TIPMAX;
        copybytes(g->chart.tip, tip.data, n);
        g->chart.tiplen = (i32)n;
    }
}

// The mark of a scene drawn from p0, the last item, that the mouse is over:
// outlined, with its readout. Whether there is one.
static b32 charthover(Gui *g, Arena *a, ImDrawList *dl, ChartScene *s, ImVec2 p0, f32 alpha)
{
    if (!ImGui::IsItemHovered() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        return 0;
    }
    ImVec2 mp  = ImGui::GetIO().MousePos;
    iz     hit = chartpick(s, mp.x-p0.x, mp.y-p0.y, chartzoom(g));
    if (hit < 0) {
        return 0;
    }
    ChartHit *h = s->hits + hit;
    chartpushclip(g, dl, p0, v2(p0.x + s->w, p0.y + s->h));
    chartoutline(g, dl, s, h, p0, alpha);
    dl->PopClipRect();
    if (h->tip.len) {
        charttipnow(g, a, h->tip);
    }
    return 1;
}

// A chart's title, for the checklist's names: its spec's first line,
// else its accessible name. Likewise a diagram's.
static Str chartname(ChartMemo *sn, ChartScene *s)
{
    Str t = !sn ? Str{} : sn->spec ? sn->spec->title : sn->diagram ? sn->diagram->title : Str{};
    iz  i = 0;
    for (; i<t.len && t[i]!='\n'; i++) {}
    t = takehead(t, i);
    return t.len ? t : s ? s->name : Str{};
}

// A name for a chart block's control, for the checklist: prefix, then
// its title, as its spec was last parsed.
static Str chartitemname(Arena *a, View *v, i32 msg, i32 block, Str prefix)
{
    Doc       *d  = msgdoc(v, msg);
    DocBlock  *b  = block>=0 && block<d->blocks.len ? &d->blocks[block] : 0;
    ChartMemo *sn = b ? chartmemofind(v->c, chartkey(b)) : 0;
    return concat(a, prefix, chartname(sn, 0));
}

// A chart block drawn, recorded for the checklist (ChartSeen), by title
// and block: blocks of one title (or none) each their own.
static void chartseen(Gui *g, Str title, i32 kind, ChartShow *sh, View *v, i32 msg,
                      i32 block, f32 w, f32 h, i32 found = 0)
{
    if (!g->drive) {
        return;
    }
    Charts    *k   = &g->chart;
    u64        key = inlinekey(0, title);
    ChartSeen *s   = 0;
    for (i32 i = 0; !s && i < CHART_SEEN; i++) {
        ChartSeen *c = &k->seen[i];
        s = c->name==key && c->frame && c->v==v && c->msg==msg && c->block==block ? c : 0;
    }
    if (!s) {
        s = &k->seen[k->nseen];
        k->nseen = (k->nseen + 1) % CHART_SEEN;
    }
    Str why = sh ? sh->why : Str{};
    iz  n   = why.len<countof(s->why) ? why.len : countof(s->why);
    s->name   = key;
    s->frame  = g->total.frames;
    s->kind   = kind;
    s->marks  = sh && sh->scene ? (i32)sh->scene->nhits : 0;
    s->data   = sh ? sh->data : 0;
    s->w      = w;
    s->h      = h;
    s->found  = found;
    s->v      = v;
    s->msg    = msg;
    s->block  = block;
    s->whylen = (i32)n;
    copybytes(s->why, why.data, n);
}

// Where a hit is, for the checklist to point at: a box's or a line's
// middle, a point, a place in a band, an arc's middle.
static ImVec2 charthitat(ChartHit *h)
{
    switch (h->kind) {
    case CH_BOX:
    case CH_LINE:
        return v2((h->x0 + h->x1)/2, (h->y0 + h->y1)/2);
    case CH_ARC: {
        f64         a  = (h->a0 + h->a1)/2;
        ChartSinCos sc = chartsincos(a);
        f32         r  = (h->r0 + h->r1)/2;
        return v2(h->x0 + r*(f32)sc.sin, h->y0 - r*(f32)sc.cos);
    }
    }
    return v2(h->x0, h->y0);
}

// Where the first marks of a scene drawn from p0 are, for the checklist:
// by prefix and a number.
static void chartmarksat(Gui *g, Arena *a, Str prefix, ChartScene *s, ImVec2 p0)
{
    for (iz i = 0; i<s->nhits && i<8; i++) {
        Buf n(a, prefix.len + 24);
        print(&n, prefix);
        putbyte(&n, ' ');
        print(&n, (i64)i);
        ImVec2 c = charthitat(s->hits + i);
        c = v2(p0.x + c.x, p0.y + c.y);
        namedrect(g, finish(&n), v2(c.x-1, c.y-1), v2(c.x+1, c.y+1));
    }
}

// A diagram's accessible name, or that of one that is a chart. Empty if it
// isn't drawn.
static void pagediagram(Gui *, Arena, DocBlock *);  // phonepage.cpp
static Str diagramname(ChartMemo *n)
{
    return n->diagram ? n->diagram->name : n->prep ? n->spec->description : Str{};
}

static void diagramclose(Gui *g)
{
    ChartView *v   = &g->chart.view;
    b32        fit = v->fit;
    if (v->r) {
        os_release(g->os, v->r);
    }
    *v     = {};
    v->fit = fit;
}

// Show a block's diagram in the Diagram window.
static void diagramopen(Gui *g, DocBlock *b)
{
    ChartView *v = &g->chart.view;
    scheddirty(&g->sched);
    if (!v->r || chartkey(&v->b)!=chartkey(b)) {
        diagramclose(g);
        v->r = os_reserve(g->os, DIAGRAM_REGION);
        if (!v->r) {
            guilog(g, "cannot show the diagram: out of memory");
            return;
        }
        Arena a = newarena(v->r);
        v->b.type    = DOC_CODE;
        v->b.chart   = b->chart;
        v->b.codekey = b->codekey;
        v->b.code    = clone(&a, b->code);
        v->c         = alloc<ViewCache>(&a);
        v->c->arena  = a;
        v->c->base   = a.beg;
        v->c->max    = DIAGRAM_CACHE;
    }
    v->focus = 1;
}

// The Diagram window: a diagram laid out as its source has it, for no
// width in particular, at its own size or made smaller to fit, or, if it is
// a Sankey diagram, to fill the window, or one that is a chart as wide as
// that. The window's own X closes it, as Esc does.
static void drawdiagram(Gui *g)
{
    Arena     *a = &g->frame;
    ChartView *v = &g->chart.view;
    b32 focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    b32 close   = focused && ImGui::Shortcut(ImGuiKey_Escape);  // the menu's first, over it
    b32 copy    = focused && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C);
    g->rects[RECT_DIAGRAMCLOSE] = titleclose();

    ChartMemo *n = chartmemo(v->c, chartkey(&v->b));
    if (!n->diagram && !n->prep && !n->why.len) {
        chartparsed(g, v->c, n, &v->b);
    }
    Str name = clone(a, diagramname(n));
    name = name.len ? name : Str("No diagram");
    if (!n->prep) {
        checkbox("Fit", &v->fit);
        itemnamed(g, "diagram fit");
        itemtip(n->diagram && n->diagram->sankey ?
                "Make it as large as the window has room for" :
                "Make it smaller, if it is larger, to fit the window");
        ImGui::SameLine();
    }
    textfit(*a, name, ImGui::GetContentRegionAvail().x, ImGui::GetColorU32(ImGuiCol_TextDisabled));

    if (!v->frame) {  // from its start, wherever the last one was
        ImGui::SetNextWindowScroll(v2(0, 0));
    }
    ImGui::BeginChild("##diagram", v2(0, 0), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImVec2      room = ImGui::GetContentRegionAvail();
    ChartScene *s    = 0;
    if (n->diagram || n->prep) {
        b32 fit = v->fit || n->prep;
        s = chartfit(g, v->c, n, fit ? room.x : 0, fit ? dgmax(room.y, 1) : 0);
    }
    if (g->drive) {  // where a click scrolls to its right end
        ImRect bar = ImGui::GetWindowScrollbarRect(ImGui::GetCurrentWindow(), ImGuiAxis_X);
        namedrect(g, "diagram scrollbar", v2(bar.Max.x-16*g->scale, bar.Min.y), bar.Max);
    }
    if (s && s->len) {
        f32    fb = chartfb();
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##image", v2(s->w, s->h));
        p0 = v2(chartsnap(p0.x, fb), chartsnap(p0.y, fb));
        drawscene(g, *a, ImGui::GetWindowDrawList(), s, p0, fb, 1);
        axrole(g, AX_IMAGE);
        axname(g, name);
        itemnamed(g, "diagram");
        if (g->drive) {
            chartmarksat(g, a, "diagrammark", s, p0);
        }
        charthover(g, a, ImGui::GetWindowDrawList(), s, p0, 1);
        if (uirclicked(g)) {
            ImGui::OpenPopup("##diagrammenu");
        }
        if (ImGui::BeginPopup("##diagrammenu", ImGuiWindowFlags_AlwaysAutoResize|
                              ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoSavedSettings)) {
            copy |= menutip(g, a, "Copy source", {}, "Put the diagram's source on the clipboard",
                            g->mac ? "Cmd+C" : "Ctrl+C");
            ImGui::EndPopup();
        }
        v->frame = g->total.frames;
        v->w     = s->w;
        v->h     = s->h;
        v->roomw = room.x;
        v->roomh = room.y;
        v->moved = ImGui::GetScrollX()>0 || ImGui::GetScrollY()>0;
    } else {
        Str why = s ? s->why : n->why;
        ImGui::TextWrapped("%s", cstr0(a, concat(a, "Diagram not drawn: ", why)));
    }
    ImGui::EndChild();
    if (copy) {  // what is between its fence's lines, as elsewhere
        Str code = v->b.code;
        ImGui::SetClipboardText(cstr0(a, cuttail(code, endswith(code, "\n"))));
    }
    if (close) {
        diagramclose(g);
    }
}

// The note line above chart block b's code (its layout's first line):
// "Chart not drawn: why", and Show for data outside its folder.
static void drawchartnote(Gui *g, Arena a, ImDrawList *dl, ImDrawListSplitter *sp, BlockLayout *bl,
                          ImVec2 at0, ChartShow *sh, DocBlock *b, i32 msg, i32 block, f32 alpha,
                          b32 still, Str title)
{
    Line        *ln   = &bl->lines[0];
    ImFontBaked *bk   = stylebaked(&g->fonts, STYLE_DIM);
    ImFont      *font = stylefont(&g->fonts, STYLE_DIM);
    f32          size = stylesize(&g->fonts, STYLE_DIM);
    Str          what = b->chart==CHL_MERMAID ? Str("Diagram") : Str("Chart");
    Str          note = concat(&a, concat(&a, what, " not drawn: "), sh->why);
    ImVec2       p    = v2(at0.x, at0.y + ln->y + ln->base - bk->Ascent);
    sp->SetCurrentChannel(dl, CH_TEXT);
    dl->AddText(font, size, p, fade(g->pal->dim, alpha), note.cdata, note.cdata+note.len);
    if (!sh->outside || still) {
        return;
    }
    Spacing spc = spacing(&g->measure);
    f32     w   = measure(&g->measure, STYLE_DIM, note) + 0.4f*spc.em;
    ImGui::PushID(msg);
    ImGui::PushID(block);
    ImGui::SetCursorScreenPos(v2(at0.x + w, at0.y + ln->y));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(4*g->scale, 0));
    b32 show = ImGui::SmallButton("Show");
    itemnamed(g, concat(&a, "chart data show ", title));
    itemtip("%s", cstr0(&a, concat(&a, "Load and show ", sh->at.path)));
    if (show) {
        inlineallow(g, sh->at.key);
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    ImGui::PopID();
}

// Chart block pl of message msg of view v (DocBlock.chart), placed in a
// text from origin, as chartshow says now: its chart, or a placeholder
// while its data is read, tinted if selected, outlined if one of mk's
// hits is in its code; or above its code, why it isn't drawn. Unless
// still (a tail's), the mark under the mouse is outlined with its
// readout, a click on a diagram opens it larger, a right click opens its
// menu (Open larger, Show source, Copy source, a chart's Open data in
// Files), and it is an image named by its source.
// Drawn only as laid out: a box laid out at another size is left for the
// frame its change asked for. Session s is the root its data opens in
// Files of (null for the window's).
static void drawchart(Gui *g, Arena scratch, ImDrawList *dl, ImDrawListSplitter *sp,
                      GuiSession *s, ImgWhere *at, View *v, Doc *d, i32 msg, Placed *pl,
                      ImVec2 origin, Range sel, Marks *mk, f32 alpha, b32 still)
{
    DocBlock    *b  = &d->blocks[pl->block];
    BlockLayout *bl = pl->bl;
    if (b->type!=DOC_CODE || !b->chart || !bl->lines.len) {
        return;
    }
    Arena    a   = scratch;
    Spacing  spc = spacing(&g->measure);
    f32      x0  = blockindent(&spc, b);
    f32      rm  = blockroom(&spc, b, bl->width);
    f32      fb  = chartfb();
    ImVec2   p0  = v2(inlinesnap(origin.x + x0, fb), inlinesnap(origin.y + pl->y, fb));
    Deco    *box = 0, *bg = 0;
    for (iz i = 0; i < bl->decos.len; i++) {
        Deco *k = &bl->decos[i];
        box = k->kind==DECO_CHART ? k : box;
        bg  = k->kind==DECO_CODEBG ? k : bg;
    }
    b32 noteline = bg && bg->y>0;
    if (!b->closed) {
        if (noteline) {
            ChartShow sh = {};
            sh.kind = CHS_NOTE;
            sh.why  = "its fence isn't closed";
            drawchartnote(g, a, dl, sp, bl, v2(origin.x + x0, origin.y + pl->y), &sh, b, msg,
                          pl->block, alpha, still, {});
            chartseen(g, {}, CHS_NOTE, &sh, v, msg, pl->block, 0, 0);
        }
        return;
    } else if (chartsrcon(v, msg, b)) {
        ChartMemo *sn = chartmemofind(v->c, chartkey(b));
        chartseen(g, chartname(sn, 0), CHS_SOURCE, 0, v, msg, pl->block, 0, 0);
        return;
    }
    ChartShow sh    = chartshow(g, v->c, &a, at, b, rm);
    Str       title = chartname(sh.spec, sh.scene);
    if (sh.kind == CHS_NOTE) {
        if (noteline) {
            drawchartnote(g, a, dl, sp, bl, v2(origin.x + x0, origin.y + pl->y), &sh, b, msg,
                          pl->block, alpha, still, title);
            chartseen(g, title, CHS_NOTE, &sh, v, msg, pl->block, 0, 0);
        }
        return;
    } else if (!box || box->w!=sh.w || box->h!=sh.h) {
        return;  // laid out otherwise, as its next frame will not be
    }

    ImVec2   p1  = v2(p0.x + sh.w, p0.y + sh.h);
    Palette *pal = g->pal;
    sp->SetCurrentChannel(dl, CH_TEXT);
    chartpushclip(g, dl, p0, p1);
    if (sh.kind == CHS_CHART) {
        drawscene(g, a, dl, sh.scene, p0, fb, alpha);
    } else {
        dl->AddRectFilled(p0, p1, fade(pal->codebg, alpha));
        Str msgtext = "Loading the data...";
        f32 sc      = g->scale;
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), v2(p0.x+6*sc, p0.y+4*sc),
                    fade(pal->dim, alpha), msgtext.cdata, msgtext.cdata+msgtext.len);
    }
    b32 selected = !poseq(sel.beg, sel.end) && sel.beg.msg<=msg && msg<=sel.end.msg;
    i32 s0 = sel.beg.msg<msg ? 0 : sel.beg.off;
    i32 s1 = sel.end.msg>msg ? 0x7fffffff : sel.end.off;
    if (selected && b->off0<s1 && b->off1>s0) {
        dl->AddRectFilled(p0, p1, fade(pal->sel, 0.45f*alpha));
    }
    dl->PopClipRect();
    i32 found = 0;
    for (iz i = markfrom(mk, b->off0); i<mk->n && mk->h[i].off<b->off1; i++) {
        found = i==mk->cur ? 2 : found ? found : 1;
    }
    if (found) {
        f32 o = 5*g->scale;
        dl->AddRect(v2(p0.x-o, p0.y-o), v2(p1.x+o, p1.y+o),
                    fade(pal->amber, (found==2 ? 0.9f : 0.45f)*alpha), o, 2*g->scale);
    }
    chartseen(g, title, sh.kind, &sh, v, msg, pl->block, sh.w, sh.h, found);
    if (g->drive && sh.scene) {
        namedrect(g, concat(&a, "chart ", title), p0, p1);
        chartmarksat(g, &a, concat(&a, "chartmark ", title), sh.scene, p0);
    }
    if (still) {
        return;
    }

    ImGui::PushID(msg);
    ImGui::PushID(pl->block);
    ImGui::SetCursorScreenPos(p0);
    ImGui::SetNextItemAllowOverlap();  // Copy and Source over it take the mouse
    b32 click   = ImGui::InvisibleButton("##chart", v2(sh.w, sh.h));
    b32 diagram = b->chart == CHL_MERMAID;
    axrole(g, AX_IMAGE);
    axname(g, sh.scene ? sh.scene->name : Str("A chart, its data loading"));
    if (diagram && click) {
        if (PHONEPAGE) {
            pagediagram(g, a, b);
        } else {
            diagramopen(g, b);
        }
    }
    if (diagram && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    if (!(sh.scene && charthover(g, &a, dl, sh.scene, p0, alpha)) && diagram) {
        itemtip("Open it larger");
    }
    if (!PHONEPAGE && uirclicked(g)) {
        ImGui::OpenPopup("##chartmenu");
    }
    if (!PHONEPAGE &&
            ImGui::BeginPopup("##chartmenu", ImGuiWindowFlags_AlwaysAutoResize|
                          ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoSavedSettings)) {
        if (diagram && menutip(g, &a, "Open larger", {},
                               "Show the diagram whole in a window, as its source has it")) {
            diagramopen(g, b);
        }
        if (menutip(g, &a, "Show source", {}, diagram ? Str("Show the diagram's source as code")
                                                      : Str("Show the chart's spec as code"))) {
            chartsrcset(v, msg, b, 1);
            scheddirty(&g->sched);
        }
        if (menutip(g, &a, "Copy source", {}, diagram ? Str("Put the diagram's source on the clipboard")
                                                      : Str("Put the chart's spec on the clipboard"))) {
            ImGui::SetClipboardText(cstr0(&a, copyblock(v, &a, msg, pl->block)));
        }
        Str why = sh.at.path.len ? Str{} : Str("Its data is in its spec");
        if (!diagram && menutip(g, &a, "Open data in Files", why,
                                "Show the chart's data file in the Files pane")) {
            navjump(g);
            filelinkgo(g, s, at ? at->host : 0, sh.at.path, at && at->win, 0, 0, {});
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::PopID();
}

// A chart block's buttons while the mouse is over it (drawcodecopy's):
// drawn, Source beside its Copy; shown as source, Chart or Diagram. x is
// the slot's right edge, at y. Returns whether it drew one.
static b32 drawchartbuttons(Gui *g, Arena scratch, View *v, i32 msg, i32 block, f32 x, f32 y,
                            b32 drawn)
{
    Doc      *d = msgdoc(v, msg);
    DocBlock *b = block>=0 && block<d->blocks.len ? &d->blocks[block] : 0;
    if (!b || b->type!=DOC_CODE || !b->chart || !b->closed) {
        return 0;
    }
    b32 src = chartsrcon(v, msg, b);
    if (!drawn && !src) {
        return 0;  // its code under a note: nothing to switch to
    }
    Arena       a       = scratch;
    b32         diagram = b->chart == CHL_MERMAID;
    char const *label   = drawn ? "Source###chartsrc" : diagram ? "Diagram###chartsrc" : "Chart###chartsrc";
    ImGuiStyle &st      = ImGui::GetStyle();
    f32         bw      = ImGui::CalcTextSize(label, 0, true).x + 2*st.FramePadding.x;
    ImGui::SetCursorScreenPos(v2(x - bw, y));
    ImGui::PushID(block);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(st.FramePadding.x, 0));
    b32 go = ImGui::Button(label);
    ImGui::PopStyleVar();
    ImGui::PopID();
    itemtip(drawn ? diagram ? "Show the diagram's source as code" : "Show the chart's spec as code"
                  : diagram ? "Show the diagram its source describes" : "Show the chart its spec describes");
    itemnamed(g, chartitemname(&a, v, msg, block, drawn ? Str("chart source ") : Str("chart show ")));
    if (go) {
        chartsrcset(v, msg, b, drawn);
        scheddirty(&g->sched);
    }
    return 1;
}
