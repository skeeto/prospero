// Diagram checks shared by the unit tests and the fuzzer: writers of
// random diagrams of each kind, and what must hold of any diagram's scene,
// of a sequence's blocks' sides, of a Sankey diagram's nodes and ribbons, and
// of the layout of any other's boxes
//
// The scene is checked as drawn (diagram.cpp's items), not as laid out:
// all of it is inside the scene; no two texts overlap, nor a text and
// another's number, which is inside its pill; a message's text is no
// wider than its line; and no line runs through a text, neither a
// lifeline, a bar, a box's side or a link, which are cut there, nor an
// arrow, a block's outline, the lines between its parts or the outline of
// the shape a text is in: but where there are boxes one may above and
// below its letters, as a diamond's sides do. Nor does a path stay where it
// is, which would blot it, and a polygon that is filled goes clockwise
// around its first point, from which ImGui fills it.
// What touches by less than half a pixel, or half a unit of a diagram
// drawn smaller, doesn't.
//
// This is free and unencumbered software released into the public domain.

struct DgcBox {
    f32 x0, y0, x1, y1;
};

static b32 dgcover(DgcBox a, DgcBox b, f32 e)  // whether they overlap by more than e
{
    return a.x0+e<b.x1 && b.x0+e<a.x1 && a.y0+e<b.y1 && b.y0+e<a.y1;
}

static DgcBox dgctextbox(ChartMeasure *m, ChartItem *it)
{
    f32    k = it->scale>0 ? it->scale : 1;
    f32    w = it->text.len ? m->width(m->ctx, it->font, k, it->text) : 0;
    f32    h = dglineh(m, it->font) * k;
    DgcBox r = {};
    r.x0 = it->x0 - (it->align==CA_CENTER ? w/2 : it->align==CA_RIGHT ? w : 0);
    r.y0 = it->y0 - (it->baseline==CB_MIDDLE ? h/2 : it->baseline==CB_BOTTOM ? h : 0);
    r.x1 = r.x0 + w;
    r.y1 = r.y0 + h;
    return r;
}

// Whether a slanted line runs through box t, less e of it all around.
static b32 dgcslant(f32 x0, f32 y0, f32 x1, f32 y1, DgcBox t, f32 e)
{
    f32 a = dgmin((t.x0+e - x0)/(x1 - x0), (t.x1-e - x0)/(x1 - x0));
    f32 b = dgmax((t.x0+e - x0)/(x1 - x0), (t.x1-e - x0)/(x1 - x0));
    f32 c = dgmin((t.y0+e - y0)/(y1 - y0), (t.y1-e - y0)/(y1 - y0));
    f32 d = dgmax((t.y0+e - y0)/(y1 - y0), (t.y1-e - y0)/(y1 - y0));
    return t.x1-t.x0>2*e && t.y1-t.y0>2*e && dgmax(dgmax(a, c), 0)<dgmin(dgmin(b, d), 1);
}

// Whether a line runs through box t. Only widened across itself, one that
// ends at the box doesn't.
static b32 dgcline(f32 x0, f32 y0, f32 x1, f32 y1, DgcBox t, f32 e)
{
    if (x0!=x1 && y0!=y1) {
        return dgcslant(x0, y0, x1, y1, t, e);
    }
    f32    w = 1.2f*e;
    DgcBox b = {dgmin(x0, x1), dgmin(y0, y1), dgmax(x0, x1), dgmax(y0, y1)};
    b.x0 -= x0==x1 ? w : 0;
    b.x1 += x0==x1 ? w : 0;
    b.y0 -= y0==y1 && x0!=x1 ? w : 0;
    b.y1 += y0==y1 && x0!=x1 ? w : 0;
    return dgcover(b, t, e);
}

// Whether an item's lines run through box t: a segment, a rectangle's
// outline with its round corners, a circle's, a path, or around a polygon.
static b32 dgcthrough(ChartItem *it, DgcBox t, f32 e)
{
    b32 r = 0;
    if (it->kind == CI_SEGMENT) {
        r = dgcline(it->x0, it->y0, it->x1, it->y1, t, e);
    } else if (it->kind == CI_RECT) {
        ChartPt p[4*17];
        BoxPts  o = {p, 0};
        f32     c = dgmin(it->r1, dgmin(it->x1 - it->x0, it->y1 - it->y0)/2);
        f32     w = 1.3f*e;  // a bit more than dgcline has them wide
        DgcBox  b = {it->x0 - w, it->y0 - w, it->x1 + w, it->y1 + w};
        b32     in = t.x0>=it->x0+c+w && t.x1<=it->x1-c-w &&
                     t.y0>=it->y0+c+w && t.y1<=it->y1-c-w;
        if (it->x0<=it->x1 && it->y0<=it->y1 && (in || !dgcover(b, t, e))) {
            return 0;  // well within it, or beside it: most are
        }
        for (i32 i = 0; i < 4; i++) {  // its corners, from the upper right on
            f32 x = i<2 ? it->x1 - c : it->x0 + c;
            f32 y = i==1 || i==2 ? it->y1 - c : it->y0 + c;
            boxarc(&o, x, y, c, c, i, 1, 16);
        }
        for (i32 i = 0; i < o.n; i++) {
            ChartPt q = p[(i + 1)%o.n];
            r |= dgcline(p[i].x, p[i].y, q.x, q.y, t, e);
        }
    } else if (it->kind == CI_CIRCLE) {  // some of the box is inside, some isn't
        f32 dx  = dgmax(dgmax(t.x0+e - it->x0, it->x0 - t.x1+e), 0);
        f32 dy  = dgmax(dgmax(t.y0+e - it->y0, it->y0 - t.y1+e), 0);
        f32 fx  = dgmax(it->x0 - t.x0-e, t.x1-e - it->x0);
        f32 fy  = dgmax(it->y0 - t.y0-e, t.y1-e - it->y0);
        f32 far = fx*fx + fy*fy;
        r = dx*dx + dy*dy<it->r1*it->r1 && (far>it->r1*it->r1 || it->stroke<=0);
    }
    for (i32 k = 0; k+1 < it->npts + (it->kind==CI_POLY); k++) {
        ChartPt p = it->pts[k];
        ChartPt q = it->pts[(k + 1)%it->npts];
        r |= dgcline(p.x, p.y, q.x, q.y, t, e);
    }
    return r;
}

static Str dgcbad(Arena *a, Str what, Str text)
{
    return concat(a, concat(a, what, ": "), text);
}

// What is wrong with a sequence's scene, or a flowchart's, in a few words
// and the text it is about, else empty.
static Str dgcheck(Arena *a, ChartScene *s, ChartMeasure *m, b32 flow)
{
    Slice<DgcBox> texts = {};
    Slice<Str>    says  = {};
    texts.data = alloc<DgcBox>(a, s->len);
    says.data  = alloc<Str>(a, s->len);
    f32 e = 0.5f;  // may touch
    for (i32 i = 0; i < s->len; i++) {
        if (s->items[i].kind == CI_TEXT) {
            e = dgmin(e, 0.5f*s->items[i].scale);
        }
    }
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        DgcBox     b  = {it->x0, it->y0, it->x1, it->y1};
        if (it->npts < (it->kind==CI_PATH || it->kind==CI_BAND ? 2 : it->kind==CI_POLY ? 3 : 0)) {
            return "a path has too few points";
        } else if (it->kind == CI_TEXT) {
            b = dgctextbox(m, it);
            if (it->paint.kind != CP_BG) {
                texts.data[texts.len++] = b;
                says.data[says.len++]   = it->text;
            }
        } else if (it->npts) {
            b32 band = it->kind == CI_BAND;
            b = {it->pts[0].x, it->pts[0].y, it->pts[0].x, it->pts[0].y};
            for (i32 k = 1; k < it->npts; k++) {
                f32 dx = it->pts[k].x - it->pts[k-1].x;
                f32 dy = it->pts[k].y - it->pts[k-1].y;
                if (dx*dx + dy*dy < 1e-4f) {
                    return "a path stands still";
                } else if (band && !(dx > 0)) {
                    return "a ribbon runs back";
                }
                b.x0 = dgmin(b.x0, it->pts[k].x);
                b.y0 = dgmin(b.y0, it->pts[k].y);
                b.x1 = dgmax(b.x1, it->pts[k].x);
                b.y1 = dgmax(b.y1, it->pts[k].y);
            }
            b.y1 += band ? it->r1 : 0;
            for (i32 k = 2; it->kind==CI_POLY && it->stroke<=0 && k<it->npts; k++) {
                ChartPt p = it->pts[0];
                ChartPt q = it->pts[k-1];
                ChartPt r = it->pts[k];
                if ((q.x-p.x)*(r.y-q.y) - (q.y-p.y)*(r.x-q.x) < -1e-3f) {
                    return "a polygon turns left";
                }
            }
        } else if (it->kind == CI_CIRCLE) {
            b = {it->x0 - it->r1, it->y0 - it->r1, it->x0 + it->r1, it->y0 + it->r1};
        }
        if (!(b.x0>=-e && b.x1>=-e && b.y0>=-e && b.y1>=-e && b.x0<=s->w+e && b.x1<=s->w+e &&
              b.y0<=s->h+e && b.y1<=s->h+e)) {
            return dgcbad(a, "outside", it->kind==CI_TEXT ? it->text : Str("an item"));
        }
    }
    iz n = 0;  // texts before item i
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        b32 msg = !flow && it->kind==CI_SEGMENT && it->y0==it->y1 && it->paint.kind==CP_DIM &&
                  it->paint.opacity>=1 && i+1<s->len && it[1].kind==CI_TEXT && it[1].align==CA_CENTER &&
                  it[1].paint.kind==CP_TEXT;
        for (iz k = n; msg && k<texts.len && i+1+k-n<s->len && it[1+k-n].kind==CI_TEXT &&
                       it[1+k-n].paint.kind==CP_TEXT; k++) {
            if (texts[k].x0<dgmin(it->x0, it->x1) || texts[k].x1>dgmax(it->x0, it->x1)) {
                return dgcbad(a, "wider than its message", says[k]);
            }
        }
        n += it->kind==CI_TEXT && it->paint.kind!=CP_BG;
    }
    for (iz i = 0; i < texts.len; i++) {
        for (iz k = 0; k < i; k++) {
            if (dgcover(texts[i], texts[k], e)) {
                return dgcbad(a, dgcbad(a, "two texts overlap", says[k]), says[i]);
            }
        }
    }
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it   = s->items + i;
        b32        rect = it->kind == CI_RECT;
        b32        pill = rect && i+1<s->len && it[1].kind==CI_TEXT && it[1].paint.kind==CP_BG;
        b32        line = it->kind==CI_SEGMENT || (it->npts && it->kind!=CI_BAND) ||
                          ((rect || it->kind==CI_CIRCLE) && it->stroke>0);
        if (pill) {
            DgcBox n = dgctextbox(m, it + 1);
            if (n.x0<it->x0 || n.x1>it->x1 || n.y0<it->y0-e || n.y1>it->y1+e) {
                return dgcbad(a, "past its pill", it[1].text);
            }
        }
        for (iz k = 0; k<texts.len && (pill || line); k++) {
            DgcBox b    = {it->x0, it->y0, it->x1, it->y1};
            DgcBox t    = texts[k];
            b32    head = flow && (it->npts==3 || (it->kind==CI_SEGMENT && it->x0!=it->x1 &&
                                                   it->y0!=it->y1));
            f32    h    = flow && (it->npts || head) ? 0.21f*(t.y1 - t.y0) : 0;
            t.y0 += h;                // where its letters are
            t.y1 -= h;
            f32 over = head ? 8*e + 0.05f*(t.x1 - t.x0) : 0;
            t.x0 += over;             // one may be over the edge it is at,
            t.x1 -= over;             //   by more along a flat diamond's
            if (pill && dgcover(b, t, e)) {
                return dgcbad(a, "a number over", says[k]);
            } else if (!pill && dgcthrough(it, t, e)) {
                return dgcbad(a, rect ? Str("an outline through") : Str("a line through"), says[k]);
            }
        }
    }
    return {};
}

// What is wrong with the blocks of a sequence laid out at wrap: one's
// side is against a lifeline, or against a bar beside the block. Empty if
// none is, or if there is no room to tell.
static Str dgcblocks(Arena a, Diagram *d, ChartMeasure *m, f32 wrap)
{
    if (!fits(&a, seqlayoutroom(d) + DGF_N*128*(iz)sizeof(f32) + 1024)) {
        return {};
    }
    DgFont    f = dgfont(&a, m, 1, 1);
    SeqLayout l = seqlayout(&a, &f, d, wrap);
    for (i32 k = 0; k < d->nevents; k++) {
        SeqPlace *o = l.at + k;
        for (i32 i = 0; d->events[k].kind==SQ_OPEN && i<d->nparts+l.nacts; i++) {
            SeqAct *b  = i<d->nparts ? 0 : l.acts + (i - d->nparts);
            f32     x  = l.cols[b ? b->part : i].x;
            f32     x0 = x - (b ? 8.9f : 4.9f);
            f32     x1 = x + (b ? 4*(f32)b->level + 8.9f : 4.9f);
            b32     at = (o->x0>x0 && o->x0<x1) || (o->x1>x0 && o->x1<x1);
            if (at && (!b || (b->y0<o->y1 && b->y1>o->y))) {
                return b ? Str("a block's side at a bar") : "a block's side at a lifeline";
            }
        }
    }
    return {};
}

// What is wrong with a flowchart laid out for a room so wide, by the rules
// of its boxes and links (graphcheck.cpp), or else with its links as they
// are drawn: nothing is left of one's line. Empty if nothing is, or if
// there is no room to tell.
static Str dgcboxes(Arena a, Diagram *d, ChartMeasure *m, f32 width)
{
    if (!fits(&a, DGF_N*128*(iz)sizeof(f32) + 1024)) {
        return {};
    }
    DgFont f = dgfont(&a, m, 1, 1);
    DgPlan p = boxplan(&a, &f, d, width);
    Str    r = p.ok ? grcheck(&a, &p.box.g) : Str{};
    DgDraw w = {};
    w.f  = &f;
    w.k  = 1;
    w.s  = 1;
    w.at = 1;
    for (i32 i = 0; i<d->nlinks && p.ok && !r.len; i++) {
        BoxLink b = d->links[i];
        w.n = 0;
        b.head0 = BXH_NONE;
        b.head1 = BXH_NONE;
        boxdrawlink(&w, &b, p.box.g.links + i, p.box.covers, d->ngroups);
        r = w.n || b.line==BXL_HIDDEN ? r : Str("a link isn't drawn");
    }
    return r;
}

// What is wrong with a mindmap laid out for a room so wide: two topics
// overlap, one isn't after the one it is under, or a link runs through one.
static Str dgcmindmap(Arena a, Diagram *d, ChartMeasure *m, f32 width)
{
    if (!fits(&a, DGF_N*128*(iz)sizeof(f32) + 1024)) {
        return {};
    }
    DgFont   f = dgfont(&a, m, 1, 1);
    DgPlan   p = mindplan(&a, &f, d, width);
    MindBox *b = p.mind.boxes;
    for (i32 i = 0; i<d->nmind && p.ok; i++) {
        i32 up = d->mind[i].parent;
        if (up>=0 && b[i].x<b[up].x+b[up].w+MD_ALONG) {
            return "a topic isn't after its own";
        }
        i32 turn = up<0 ? 0 : b[up].x + b[up].w + MD_TURN;
        i32 lo   = up<0 ? 0 : grmin(b[up].y, b[i].y);
        i32 hi   = up<0 ? 0 : grmax(b[up].y, b[i].y);
        for (i32 k = 0; k < d->nmind; k++) {
            i32 y0 = b[k].y - b[k].h/2;
            i32 y1 = b[k].y + b[k].h/2;
            if (k<i && b[k].x<b[i].x+b[i].w && b[i].x<b[k].x+b[k].w &&
                    y0-MD_LINES<b[i].y+b[i].h/2 && b[i].y-b[i].h/2<y1+MD_LINES) {
                return "two topics overlap";
            } else if (up>=0 && b[k].x<=turn && turn<=b[k].x+b[k].w && y0<=hi && y1>=lo) {
                return "a link through a topic";
            }
        }
    }
    return {};
}

// Where a ribbon is in x0..x1, from its top to its bottom, if it doesn't go
// up and down there; if it isn't there at all, y0 > y1.
static DgcBox dgcribbon(ChartItem *it, f32 x0, f32 x1)
{
    f32 a = dgmax(x0, it->pts[0].x);
    f32 b = dgmin(x1, it->pts[it->npts-1].x);
    if (a >= b) {
        return {x0, 1, x1, 0};
    }
    f32 ya = (f32)chartbandy(it, a);
    f32 yb = (f32)chartbandy(it, b);
    return {a, dgmin(ya, yb), b, dgmax(ya, yb) + it->r1};
}

// What is wrong with a Sankey diagram's scene at unit pixels a unit, a mark
// for each flow and then for each node: a ribbon begins or ends beside its
// node, over another there, or runs over one that isn't its own; its height
// isn't to scale; a text is over a node, or over a ribbon and not on a plate
// between, or in another size than the rest; a plate covers a node, or a text
// before it; or a mark isn't found where it is, or another is that isn't
// there. Empty if nothing is.
static Str dgcsankey(Arena *a, Diagram *d, ChartScene *s, ChartMeasure *m, f32 unit)
{
    Sankey     *k     = d->sankey;
    f32         e     = 0.1f*unit;
    ChartItem **bands = alloc<ChartItem *>(a, k->nflows);  // each flow's
    ChartHit   *bars  = s->hits + k->nflows;
    if (s->nhits != k->nflows + k->nnodes) {
        return "not a mark for each flow and node";
    }
    for (i32 i = 0; i < s->nhits; i++) {
        ChartHit *h    = s->hits + i;
        b32       band = i < k->nflows;
        i32       flow = 0;
        for (; band && flow<k->nflows && k->flows[flow].tip.data!=h->tip.data; flow++) {}
        if (h->item<0 || h->item>=s->len || h->kind!=(band ? CH_BAND : CH_BOX) || !h->tip.len ||
                s->items[h->item].kind!=(band ? CI_BAND : CI_RECT) || flow==k->nflows) {
            return "a mark isn't what it stands for";
        } else if (band) {
            bands[flow] = s->items + h->item;
        } else if (h->tip.data != k->nodes[i - k->nflows].tip.data) {
            return "a node's mark is another's";
        }
        f32 x  = band ? h->x0 : (h->x0 + h->x1)/2;
        f32 y  = band ? h->y0 : (h->y0 + h->y1)/2;
        iz  at = chartpick(s, x, y, unit);
        if (band ? at<i || charthitfar(s, h, x, y)>1e-6f : at!=i) {
            return "a mark isn't found where it is";
        } else if (band && at<k->nflows && s->items[h->item].r1<3*unit &&
                   charthitfar(s, s->hits+at, x, y)>1e-5f*unit*unit) {
            return "a thin ribbon is found where another is";
        }
    }

    i32 most = 0;
    for (i32 i = 0; i < k->nflows; i++) {
        most = k->flows[i].v>k->flows[most].v ? i : most;
    }
    for (i32 i = 0; i < k->nflows; i++) {
        SankeyFlow *f    = k->flows + i;
        ChartItem  *it   = bands[i];
        ChartHit   *from = bars + f->from;
        ChartHit   *to   = bars + f->to;
        ChartPt     p    = it ? it->pts[0] : ChartPt{};
        ChartPt     q    = it ? it->pts[it->npts-1] : ChartPt{};
        f64         h    = it ? f->v/k->flows[most].v*bands[most]->r1 - it->r1 : 1e9;
        if (!it) {
            return "a flow has no ribbon";
        } else if (h>0.08f*unit || h<-0.08f*unit) {
            return "a ribbon isn't to scale";
        } else if (p.x<from->x0 || p.x>from->x1+e || q.x<to->x0-e || q.x>to->x1 || p.y<from->y0-e ||
                   p.y+it->r1>from->y1+e || q.y<to->y0-e || q.y+it->r1>to->y1+e) {
            return "a ribbon isn't at its nodes";
        }
        for (i32 j = 0; j < k->nnodes; j++) {
            DgcBox b = {bars[j].x0, bars[j].y0, bars[j].x1, bars[j].y1};
            DgcBox r = dgcribbon(it, b.x0, b.x1);
            if (j!=f->from && j!=f->to && r.y0<=r.y1 && dgcover(b, r, e)) {
                return "a ribbon runs over a node";
            }
        }
        for (i32 j = 0; j < i; j++) {
            ChartPt p1 = bands[j]->pts[0];
            ChartPt q1 = bands[j]->pts[bands[j]->npts-1];
            b32     a0 = k->flows[j].from==f->from && p.y+e<p1.y+bands[j]->r1 && p1.y+e<p.y+it->r1;
            b32     a1 = k->flows[j].to==f->to     && q.y+e<q1.y+bands[j]->r1 && q1.y+e<q.y+it->r1;
            if (a0 || a1) {
                return "two ribbons overlap at a node";
            }
        }
    }

    f32 scale = 0;
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it    = s->items + i;
        b32        text  = it->kind==CI_TEXT && it->text.len;
        b32        plate = it->kind==CI_RECT && it->paint.kind==CP_BG;
        if (text && it->font!=CHART_BOLD) {  // but the title
            if (scale>0 && (it->scale<scale || it->scale>scale)) {
                return dgcbad(a, "a text in another size", it->text);
            }
            scale = it->scale;
        }
        DgcBox     t     = text ? dgctextbox(m, it) : DgcBox{it->x0, it->y0, it->x1, it->y1};
        for (i32 j = 0; j<k->nnodes && (text || plate); j++) {
            if (dgcover(t, {bars[j].x0, bars[j].y0, bars[j].x1, bars[j].y1}, e)) {
                return text ? dgcbad(a, "a text over a node", it->text) : Str("a plate over a node");
            }
        }
        for (i32 j = 0; j<i && plate; j++) {
            if (s->items[j].kind==CI_TEXT && dgcover(t, dgctextbox(m, s->items + j), e)) {
                return dgcbad(a, "a plate over a text", s->items[j].text);
            }
        }
        for (i32 j = 0; j<k->nflows && text; j++) {
            DgcBox r  = dgcribbon(bands[j], t.x0, t.x1);
            b32    on = !(r.y0<=r.y1 && dgcover(t, r, 5*e));
            for (iz n = bands[j]-s->items; n<i && !on; n++) {
                ChartItem *o = s->items + n;
                on = o->kind==CI_RECT && o->paint.kind==CP_BG && o->x0<=t.x0+e && o->x1>=t.x1-e &&
                     o->y0<=t.y0+e && o->y1>=t.y1-e;
            }
            if (!on) {
                return dgcbad(a, "a text on a ribbon", it->text);
            }
        }
    }
    return {};
}

// What is wrong with its layout for a room (sankeycheck.cpp), or empty.
static Str dgcflowing(Arena a, Diagram *d, ChartMeasure *m, f32 width, f32 height)
{
    if (!fits(&a, DGF_N*128*(iz)sizeof(f32) + 1024)) {
        return {};
    }
    DgFont f = dgfont(&a, m, 1, 1);
    DgPlan p = sankeyplan(&a, &f, d, width, height);
    return p.ok ? skcheck(&p.sankey.g) : Str{};
}


// Pies and Gantt charts

// The scene of one, as the app makes it from its spec.
static ChartScene dgplotscene(Arena *perm, Arena scratch, Diagram *d, f32 width, f32 unit,
                              ChartMeasure *m, f32 height = 0)
{
    ChartScene r = {};
    ChartSpec *s = chartparse(perm, scratch, d->spec, CHL_VEGALITE, &r.why);
    ChartPrep *p = s ? chartprepare(perm, scratch, s, 0, &r.why) : 0;
    return p ? chartscene(perm, scratch, p, width, unit, m, height) : r;
}

// What is wrong with its scene, in a few words and the text it is about:
// something is outside, or two texts overlap. Empty if nothing is.
static Str dgcplot(Arena *a, ChartScene *s, ChartMeasure *m, f32 width)
{
    DgcBox *b = alloc<DgcBox>(a, s->len);
    if (s->w > width+0.5f) {
        return "wider than its room";
    }
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        if (it->kind!=CI_TEXT || !it->text.len) {
            continue;
        }
        b[i] = dgctextbox(m, it);
        if (b[i].x0<-0.5f || b[i].y0<-0.5f || b[i].x1>s->w+0.5f || b[i].y1>s->h+0.5f) {
            return dgcbad(a, "outside", it->text);
        }
        for (i32 k = 0; k < i; k++) {
            b32 text = s->items[k].kind==CI_TEXT && s->items[k].text.len;
            if (text && dgcover(b[i], b[k], 0.5f)) {
                return dgcbad(a, dgcbad(a, "two texts overlap", s->items[k].text), it->text);
            }
        }
    }
    return {};
}


// Random diagrams

struct DgcGen {
    Buf b;
    u64 rng;
};

static i32 dgcpick(DgcGen *g, i32 n)  // 0 to n-1
{
    g->rng = g->rng*0x3243f6a8885a308du + 1;
    return (i32)((g->rng >> 33) % (u64)n);
}

static void dgcwords(DgcGen *g, i32 max)  // one word to max, few of them long
{
    i32 n = 1 + dgcpick(g, max);
    for (i32 i = 0; i < n; i++) {
        i32 len = dgcpick(g, 50) ? 1 + dgcpick(g, 10) : 11 + dgcpick(g, 40);
        print(&g->b, i ? Str(" ") : Str(""));
        for (; len > 0; len -= 10) {
            print(&g->b, takehead(Str("abcdefghij"), len<10 ? len : 10));
        }
    }
}

static void dgcname(DgcGen *g, i32 i)
{
    putbyte(&g->b, 'p');
    print(&g->b, (i64)i);
}

// A valid sequence diagram, but for an end too many now and then or its
// last ones left out: up to 8 participants, some in boxes, some created
// later or destroyed, and up to 40 messages, notes, blocks and
// activations between them.
static Str dgcrandom(Arena *a, u64 seed)
{
    static Str const arrows[] = {
        "->", "-->", "->>", "-->>", "<<->>", "<<-->>", "-x", "--x", "-)", "--)",
    };
    enum : i32 { ALT, RECT = 6 };  // in blocks: a rect has no else
    static Str const blocks[] = {
        "alt", "loop", "opt", "par", "critical", "break", "rect rgb(200, 220, 255)", "rect",
    };
    static Str const colors[] = {"", "rgb(200, 220, 255) ", "Aqua ", "transparent "};
    DgcGen  gen = {};
    DgcGen *g   = &gen;
    Buf    *b   = &g->b;
    *b     = Buf(a, 1<<12);
    g->rng = hash({(u8 *)&seed, sizeof(seed)});
    i32 n  = 1 + dgcpick(g, 8);
    i32 state[8] = {};  // 0 here, 1 to be created, 2 destroyed
    print(b, "sequenceDiagram\n");
    if (dgcpick(g, 2)) {
        static Str const numbers[] = {"", " 98 1.25", " 999990.5 7"};
        print(b, "autonumber");
        print(b, numbers[dgcpick(g, countof(numbers))]);
        putbyte(b, '\n');
    }
    if (!dgcpick(g, 3)) {
        print(b, "title ");
        dgcwords(g, 12);
        putbyte(b, '\n');
    }
    for (i32 i = 0; i < n;) {
        i32 k   = 1 + dgcpick(g, 3);
        b32 box = !dgcpick(g, 3);
        if (box) {
            print(b, "box ");
            print(b, colors[dgcpick(g, countof(colors))]);
            if (dgcpick(g, 3)) {
                dgcwords(g, 10);
            }
            putbyte(b, '\n');
        }
        for (; k && i<n; k--, i++) {
            state[i] = !box && i && !dgcpick(g, 7);
            if (!state[i]) {
                print(b, dgcpick(g, 4) ? Str("participant ") : Str("actor "));
                dgcname(g, i);
                print(b, " as ");
                dgcwords(g, 4);
                putbyte(b, '\n');
            }
        }
        print(b, box ? Str("end\n") : Str(""));
    }

    i32 open[40];  // the blocks that are
    i32 depth = 0;
    i32 rows  = 1 + dgcpick(g, countof(open));
    for (i32 r = 0; r < rows; r++) {
        i32 x = dgcpick(g, n);
        i32 y = dgcpick(g, n);
        i32 k = dgcpick(g, 100);
        for (i32 i = 0; i<n && state[x]; i++) { x = (x + 1)%n; }
        if (state[x]) {
            break;  // no one is left
        }
        if (state[y] == 1) {
            print(b, "create participant ");
            dgcname(g, y);
            print(b, " as ");
            dgcwords(g, 4);
            putbyte(b, '\n');
            state[y] = 0;
            k = 0;
        } else if (state[y] == 2) {
            y = x;
        } else if (x!=y && k<6) {  // either, or both
            for (i32 i = 0; i < 2; i++) {
                i32 who = i ? x : y;
                if (k==i || k>3) {
                    print(b, "destroy ");
                    dgcname(g, who);
                    putbyte(b, '\n');
                    state[who] = 2;
                }
            }
        }
        if (k < 60) {
            dgcname(g, x);
            print(b, arrows[dgcpick(g, countof(arrows))]);
            print(b, takehead(cuthead(Str("+-  "), dgcpick(g, 4)), 1));
            dgcname(g, y);
            if (k%8) {
                print(b, ": ");
                dgcwords(g, 9);
            }
            for (i32 i = dgcpick(g, 16) ? 0 : 1 + dgcpick(g, 6); i; i--) {
                print(b, "\nactivate ");
                dgcname(g, dgcpick(g, 2) ? x : y);
            }
        } else if (k < 72) {
            static Str const sides[] = {"note left of ", "note right of ", "note over "};
            print(b, sides[dgcpick(g, 3)]);
            dgcname(g, x);
            print(b, ": ");
            dgcwords(g, 9);
        } else if (k < 77) {
            print(b, "note over ");
            dgcname(g, x);
            putbyte(b, ',');
            dgcname(g, y);
            print(b, ": ");
            dgcwords(g, 9);
        } else if (k < 81) {
            print(b, dgcpick(g, 2) ? Str("activate ") : Str("deactivate "));
            dgcname(g, x);
        } else if (k < 89) {
            open[depth] = dgcpick(g, countof(blocks));
            print(b, blocks[open[depth++]]);
            putbyte(b, ' ');
            dgcwords(g, 6);
        } else if (k < 93) {
            // In the innermost alt, failing that the innermost with parts:
            // what is open inside it ends
            i32 at = -1;
            for (i32 i = 0; i < depth; i++) {
                at = open[i]<RECT && (at<0 || open[i]==ALT || open[at]!=ALT) ? i : at;
            }
            if (at < 0) {
                continue;
            }
            depth = at + 1;
            print(b, "else ");
            dgcwords(g, 6);
        } else {
            print(b, "end");
            depth -= depth > 0;
        }
        putbyte(b, '\n');
    }
    for (i32 i = 0; i<depth && seed%5; i++) {
        print(b, "end\n");
    }
    return finish(b);
}

// A valid flowchart: up to 16 boxes of every shape, some in groups, which
// may be in others, and up to 24 links between boxes and groups, of every
// kind.
static Str dgcflow(Arena *a, u64 seed)
{
    static Str const heads[]    = {"flowchart TD\n", "flowchart LR\n", "graph BT\n", "graph RL\n"};
    static Str const dirs[]     = {"TB", "BT", "LR", "RL"};
    static Str const brackets[] = {
        "[\"", "\"]", "[\"", "\"]", "[\"", "\"]", "(\"", "\")", "([\"", "\"])", "[[\"", "\"]]",
        "[(\"", "\")]", "((\"", "\"))", "(((\"", "\")))", "{\"", "\"}", "{\"", "\"}", "{{\"", "\"}}",
        "[/\"", "\"/]", "[\\\"", "\"\\]", "[/\"", "\"\\]", "[\\\"", "\"/]", ">\"", "\"]",
        "@{ shape: text, label: \"", "\" }", "@{ shape: fork, label: \"", "\" }",
        "@{ shape: start, label: \"", "\" }", "@{ shape: stop, label: \"", "\" }",
    };
    static Str const arrows[] = {
        "-->", "-->", "-->", "---", "-.->", "==>", "--->", "---->", "--o", "--x", "<-->", "o--o",
        "~~~", "-..-", "x==x", "<-.->",
    };
    static Str const styles[] = {
        "fill:#f99", "fill:#dfd,stroke:#090,stroke-width:4px", "stroke-dasharray: 5 5",
        "fill:#eee,stroke-width:3px,stroke-dasharray: 2",
    };
    enum : i32 { BOXES = 16, GROUPS = 6 };
    DgcGen  gen = {};
    DgcGen *g   = &gen;
    Buf    *b   = &g->b;
    *b     = Buf(a, 1<<12);
    g->rng = hash({(u8 *)&seed, sizeof(seed)});
    if (!dgcpick(g, 4)) {
        print(b, "---\ntitle: ");
        dgcwords(g, 12);
        print(b, "\n---\n");
    }
    print(b, heads[dgcpick(g, countof(heads))]);

    i32 in[BOXES + GROUPS];  // the group each is in: boxes, then groups
    i32 n      = 1 + dgcpick(g, BOXES);
    i32 ngroup = 0;
    i32 at     = -1;
    for (i32 i = 0; i < n;) {
        i32 k = dgcpick(g, 10);
        if (k==0 && ngroup<GROUPS) {
            in[BOXES + ngroup] = at;
            at = ngroup++;
            print(b, "subgraph g");
            print(b, (i64)at);
            print(b, " [\"");
            dgcwords(g, 1 + dgcpick(g, 9));
            print(b, "\"]\n");
            if (!dgcpick(g, 3)) {
                print(b, "direction ");
                print(b, dirs[dgcpick(g, 4)]);
                putbyte(b, '\n');
            }
        } else if (k==1 && at>=0) {
            print(b, "end\n");
            at = in[BOXES + at];
        } else if (k > 1) {
            i32 shape = dgcpick(g, countof(brackets)/2);
            in[i] = at;
            dgcname(g, i++);
            print(b, brackets[2*shape]);
            dgcwords(g, dgcpick(g, 6) ? 3 : 12);
            for (i32 line = dgcpick(g, 12) ? 0 : dgcpick(g, 12); line; line--) {
                print(b, "<br>");
                dgcwords(g, 2);
            }
            print(b, brackets[2*shape+1]);
            putbyte(b, '\n');
        }
    }
    for (; at >= 0; at = in[BOXES + at]) {
        print(b, "end\n");
    }

    i32 links = dgcpick(g, 25);
    for (i32 i = 0; i < links; i++) {
        i32 ends[2];
        for (i32 k = 0; k < 2; k++) {
            b32 near = k && dgcpick(g, 3);
            i32 to   = ends[0] + 1 + dgcpick(g, 3);  // mostly forward, not far
            ends[k] = near && to<n ? to : dgcpick(g, n);
            ends[k] = ngroup && !dgcpick(g, 6) ? BOXES + dgcpick(g, ngroup) : ends[k];
        }
        b32 inside = 0;  // one is in the other
        for (i32 k = 0; k < 2; k++) {
            for (i32 up = in[ends[k]]; up >= 0; up = in[BOXES + up]) {
                inside |= BOXES+up == ends[!k];
            }
        }
        for (i32 k = 0; k<2 && !inside; k++) {
            putbyte(b, ends[k]<BOXES ? 'p' : 'g');
            print(b, (i64)(ends[k]%BOXES));
            if (!k) {
                putbyte(b, ' ');
                print(b, arrows[dgcpick(g, countof(arrows))]);
                if (!dgcpick(g, 3)) {
                    print(b, "|\"");
                    dgcwords(g, 6);
                    print(b, "\"|");
                }
            }
        }
        putbyte(b, '\n');
    }
    for (i32 i = dgcpick(g, 4); i; i--) {
        b32 group = ngroup && dgcpick(g, 2);
        print(b, group ? Str("style g") : Str("style p"));
        print(b, (i64)dgcpick(g, group ? ngroup : n));
        putbyte(b, ' ');
        print(b, styles[dgcpick(g, countof(styles))]);
        putbyte(b, '\n');
    }
    return finish(b);
}

static void dgcstring(DgcGen *g, i32 max)  // words in quotes
{
    putbyte(&g->b, '"');
    dgcwords(g, max);
    putbyte(&g->b, '"');
}

static void dgcputs(DgcGen *g, Str before, i32 i, Str after)
{
    print(&g->b, before);
    print(&g->b, (i64)i);
    print(&g->b, after);
}

static void dgcdirection(DgcGen *g)
{
    static Str const dirs[] = {"TB", "BT", "LR", "RL"};
    print(&g->b, "direction ");
    print(&g->b, dirs[dgcpick(g, 4)]);
    putbyte(&g->b, '\n');
}

// A valid state diagram: up to 14 states, forks, joins and choices, some
// in composites, which may be in others and have regions, with up to 20
// transitions between them, each composite's start and end, and notes on
// both sides.
static Str dgcstate(Arena *a, u64 seed)
{
    static Str const kinds[] = {"fork", "join", "choice"};
    enum : i32 { STATES = 14, GROUPS = 5 };
    DgcGen  gen = {};
    DgcGen *g   = &gen;
    Buf    *b   = &g->b;
    *b     = Buf(a, 1<<12);
    g->rng = hash({(u8 *)&seed, sizeof(seed)});
    print(b, "stateDiagram-v2\n");
    if (dgcpick(g, 2)) {
        dgcdirection(g);
    }

    i32 in[STATES + GROUPS];  // the composite each is in: states, then those
    i32 n      = 1 + dgcpick(g, STATES);
    i32 ngroup = 0;
    i32 at     = -1;
    for (i32 i = 0; i < n;) {
        i32 k = dgcpick(g, 12);
        if (k==0 && ngroup<GROUPS) {
            in[STATES + ngroup] = at;
            at = ngroup++;
            print(b, "state ");
            dgcstring(g, 1 + dgcpick(g, 9));
            dgcputs(g, " as g", at, " {\n");
            if (!dgcpick(g, 3)) {
                dgcdirection(g);
            }
        } else if (k==1 && at>=0) {
            print(b, "}\n");
            at = in[STATES + at];
        } else if (k==2 && at>=0) {
            print(b, "--\n");
        } else if (k > 2) {
            i32 kind = dgcpick(g, 14);
            in[i] = at;
            if (kind < 3) {
                dgcputs(g, "state p", i, " <<");
                print(b, kinds[kind]);
                print(b, ">>\n");
            } else {
                for (i32 line = 1 + (kind>10)*dgcpick(g, 5); line; line--) {
                    dgcputs(g, "p", i, " : ");
                    dgcwords(g, dgcpick(g, 6) ? 3 : 12);
                    putbyte(b, '\n');
                }
            }
            if (!dgcpick(g, 6)) {
                dgcputs(g, "[*] --> p", i, dgcpick(g, 3) ? Str("\n") : Str(" : first\n"));
            }
            if (!dgcpick(g, 8)) {
                dgcputs(g, "p", i, dgcpick(g, 3) ? Str(" --> [*]\n") : Str(" --> [*] : last\n"));
            }
            i++;
        }
    }
    for (; at >= 0; at = in[STATES + at]) {
        print(b, "}\n");
    }

    i32 links = dgcpick(g, 21);
    for (i32 i = 0; i < links; i++) {
        i32 ends[2];
        for (i32 k = 0; k < 2; k++) {
            b32 near = k && dgcpick(g, 3);
            i32 to   = ends[0] + 1 + dgcpick(g, 3);  // mostly forward, not far
            ends[k] = near && to<n ? to : dgcpick(g, n);
            ends[k] = ngroup && !dgcpick(g, 6) ? STATES + dgcpick(g, ngroup) : ends[k];
        }
        b32 inside = 0;  // one is in the other
        for (i32 k = 0; k < 2; k++) {
            for (i32 up = in[ends[k]]; up >= 0; up = in[STATES + up]) {
                inside |= STATES+up == ends[!k];
            }
        }
        if (!inside) {
            dgcputs(g, ends[0]<STATES ? Str("p") : Str("g"), ends[0]%STATES, " --> ");
            dgcputs(g, ends[1]<STATES ? Str("p") : Str("g"), ends[1]%STATES, "");
            if (dgcpick(g, 2)) {
                print(b, " : ");
                dgcwords(g, 6);
            }
            putbyte(b, '\n');
        }
    }
    for (i32 i = dgcpick(g, 2) ? 0 : dgcpick(g, 5); i; i--) {
        b32 group = ngroup && !dgcpick(g, 3);
        print(b, dgcpick(g, 2) ? Str("note right of ") : Str("note left of "));
        dgcputs(g, group ? Str("g") : Str("p"), dgcpick(g, group ? ngroup : n), "\n");
        for (i32 line = 1 + dgcpick(g, 3); line; line--) {
            dgcwords(g, 9);
            putbyte(b, '\n');
        }
        print(b, "end note\n");
    }
    return finish(b);
}

// A valid class diagram: up to 12 classes with members and annotations,
// some in namespaces, which may be in others, with up to 16 relations of
// every kind, their cardinalities, and notes.
static Str dgcclass(Arena *a, u64 seed)
{
    static Str const tails[] = {"", "", "<|", "*", "o", "<", "()"};
    static Str const heads[] = {"", "", "|>", "*", "o", ">", "()"};
    static Str const cards[] = {"1", "0..1", "1..*", "*", "0..n", "many of them"};
    static Str const marks[] = {"+", "-", "#", "~", ""};
    static Str const last[]  = {"", "", "", "$", "*"};
    static Str const above[] = {"<<interface>>\n", "<<abstract>>\n", "<<a b>>\n<<c>>\n"};
    enum : i32 { CLASSES = 12, GROUPS = 4 };
    DgcGen  gen = {};
    DgcGen *g   = &gen;
    Buf    *b   = &g->b;
    *b     = Buf(a, 1<<12);
    g->rng = hash({(u8 *)&seed, sizeof(seed)});
    print(b, "classDiagram\n");
    if (dgcpick(g, 2)) {
        dgcdirection(g);
    }

    i32 in[GROUPS];
    i32 n      = 1 + dgcpick(g, CLASSES);
    i32 ngroup = 0;
    i32 at     = -1;
    for (i32 i = 0; i < n;) {
        i32 k = dgcpick(g, 10);
        if (k==0 && ngroup<GROUPS) {
            in[ngroup] = at;
            at = ngroup++;
            dgcputs(g, "namespace g", at, " {\n");
        } else if (k==1 && at>=0) {
            print(b, "}\n");
            at = in[at];
        } else if (k > 1) {
            dgcputs(g, "class p", i++, "");
            if (!dgcpick(g, 3)) {
                putbyte(b, '[');
                dgcstring(g, dgcpick(g, 6) ? 3 : 12);
                putbyte(b, ']');
            }
            print(b, " {\n");
            print(b, dgcpick(g, 4) ? Str("") : above[dgcpick(g, 3)]);
            for (i32 rows = dgcpick(g, 4)*dgcpick(g, 4); rows; rows--) {
                b32 method = dgcpick(g, 2);
                print(b, marks[dgcpick(g, countof(marks))]);
                dgcwords(g, 1);
                if (method) {
                    putbyte(b, '(');
                    dgcwords(g, 1 + dgcpick(g, 4));
                    print(b, ") ");
                } else {
                    print(b, dgcpick(g, 2) ? Str(" : ") : Str(" "));
                }
                dgcwords(g, 1);
                print(b, last[dgcpick(g, countof(last))]);
                putbyte(b, '\n');
            }
            print(b, "}\n");
        }
    }
    for (; at >= 0; at = in[at]) {
        print(b, "}\n");
    }

    i32 links = dgcpick(g, 17);
    for (i32 i = 0; i < links; i++) {
        i32 from = dgcpick(g, n);
        i32 to   = from + 1 + dgcpick(g, 3);
        dgcputs(g, "p", from, " ");
        if (!dgcpick(g, 4)) {
            putbyte(b, '"');
            print(b, cards[dgcpick(g, countof(cards))]);
            print(b, "\" ");
        }
        print(b, tails[dgcpick(g, countof(tails))]);
        print(b, dgcpick(g, 3) ? Str("--") : Str(".."));
        print(b, heads[dgcpick(g, countof(heads))]);
        if (!dgcpick(g, 4)) {
            print(b, " \"");
            print(b, cards[dgcpick(g, countof(cards))]);
            putbyte(b, '"');
        }
        dgcputs(g, " p", to<n ? to : dgcpick(g, n), "");
        if (dgcpick(g, 2)) {
            print(b, " : ");
            dgcwords(g, 5);
        }
        putbyte(b, '\n');
    }
    for (i32 i = dgcpick(g, 2) ? 0 : dgcpick(g, 4); i; i--) {
        if (dgcpick(g, 4)) {
            dgcputs(g, "note for p", dgcpick(g, n), " ");
        } else {
            print(b, "note ");
        }
        dgcstring(g, 14);
        putbyte(b, '\n');
    }
    return finish(b);
}

// A valid entity relationship diagram: up to 12 entities with attributes,
// their keys and comments, and up to 16 relations of every kind.
static Str dgcer(Arena *a, u64 seed)
{
    static Str const tails[] = {"||", "|o", "}|", "}o"};
    static Str const heads[] = {"||", "o|", "|{", "o{"};
    static Str const keys[]  = {"", "", " PK", " FK", " UK", " PK, FK"};
    enum : i32 { ENTITIES = 12 };
    DgcGen  gen = {};
    DgcGen *g   = &gen;
    Buf    *b   = &g->b;
    *b     = Buf(a, 1<<12);
    g->rng = hash({(u8 *)&seed, sizeof(seed)});
    print(b, "erDiagram\n");
    if (dgcpick(g, 2)) {
        dgcdirection(g);
    }
    i32 n = 1 + dgcpick(g, ENTITIES);
    for (i32 i = 0; i < n; i++) {
        dgcputs(g, "p", i, "");
        if (!dgcpick(g, 3)) {
            putbyte(b, '[');
            dgcstring(g, dgcpick(g, 6) ? 3 : 12);
            putbyte(b, ']');
        }
        i32 rows = dgcpick(g, 4)*dgcpick(g, 4);
        i32 has  = dgcpick(g, 4);  // keys, comments
        print(b, rows ? Str(" {\n") : Str(""));
        for (i32 k = 0; k < rows; k++) {
            dgcwords(g, 1);
            putbyte(b, ' ');
            dgcwords(g, 1);
            print(b, has&1 ? keys[dgcpick(g, countof(keys))] : Str(""));
            if (has&2 && dgcpick(g, 2)) {
                putbyte(b, ' ');
                dgcstring(g, 8);
            }
            putbyte(b, '\n');
        }
        print(b, rows ? Str("}\n") : Str("\n"));
    }
    i32 links = dgcpick(g, 17);
    for (i32 i = 0; i < links; i++) {
        i32 from = dgcpick(g, n);
        i32 to   = from + 1 + dgcpick(g, 3);
        dgcputs(g, "p", from, " ");
        print(b, tails[dgcpick(g, 4)]);
        print(b, dgcpick(g, 3) ? Str("--") : Str(".."));
        print(b, heads[dgcpick(g, 4)]);
        dgcputs(g, " p", to<n ? to : dgcpick(g, n), "");
        if (dgcpick(g, 3)) {
            print(b, " : ");
            dgcstring(g, 5);
        }
        putbyte(b, '\n');
    }
    return finish(b);
}

// A mindmap: up to 40 topics of every shape, up to 7 deep.
static Str dgcmind(Arena *a, u64 seed)
{
    static Str const brackets[] = {
        "", "", "", "", "", "", "[", "]", "(", ")", "((", "))", "{{", "}}", ")", "(", "))", "((",
        "[\"", "\"]",
    };
    DgcGen g = {};
    g.b   = Buf(a, 1<<12);
    g.rng = seed*0x9e3779b97f4a7c15u + 7;
    print(&g.b, "mindmap\n");
    i32 n    = 1 + dgcpick(&g, dgcpick(&g, 4) ? 14 : 40);
    i32 deep = 0;
    for (i32 i = 0; i < n; i++) {
        deep = !i ? 0 : 1 + dgcpick(&g, deep<6 ? deep+1 : 6);
        i32 k = 2*dgcpick(&g, countof(brackets)/2);
        for (i32 j = 0; j < 2+2*deep; j++) {
            putbyte(&g.b, ' ');
        }
        if (k>4 && dgcpick(&g, 2)) {
            dgcname(&g, i);
        }
        print(&g.b, brackets[k]);
        dgcwords(&g, dgcpick(&g, 6) ? 3 : 14);
        print(&g.b, brackets[k+1]);
        print(&g.b, dgcpick(&g, 12) ? Str("\n") : dgcpick(&g, 2) ? Str("\n  ::icon(fa fa-x)\n") : Str("\n  :::one\n"));
    }
    return finish(&g.b);
}

// A value of a flow, with the unit that all of one diagram have.
static void dgcvalue(DgcGen *g, i32 unit, b32 zero)
{
    static Str const units[] = {"", "", "", "", " TWh", "%", " kg/day", "$", "\u20ac"};
    b32  before = unit >= 7;
    i32  v      = zero ? 0 : 1 + dgcpick(g, dgcpick(g, 3) ? 100 : 5000);
    b32  quoted = !dgcpick(g, 6);
    print(&g->b, quoted ? Str("\"") : Str(""));
    print(&g->b, before ? units[unit] : Str(""));
    if (v>=1000 && dgcpick(g, 2)) {
        print(&g->b, (i64)v/1000);
        putbyte(&g->b, ',');
        for (i32 d = 100; d; d /= 10) {
            putbyte(&g->b, (u8)('0' + v/d%10));
        }
    } else {
        print(&g->b, (i64)v);
    }
    if (!dgcpick(g, 3)) {
        putbyte(&g->b, '.');
        print(&g->b, (i64)dgcpick(g, 1000));
    }
    print(&g->b, before ? Str("") : units[unit]);
    print(&g->b, quoted ? Str("\"") : Str(""));
}

// A Sankey diagram's settings, in its frontmatter or as JSON.
static void dgclook(DgcGen *g, b32 json)
{
    static Str const looks[] = {
        "nodeAlignment: left",  "'nodeAlignment': 'left'",  "nodeAlignment: right", "'nodeAlignment': 'right'",
        "nodeAlignment: center", "'nodeAlignment': 'center'", "linkColor: source",  "'linkColor': 'source'",
        "linkColor: target",    "'linkColor': 'target'",    "linkColor: \"#789\"", "'linkColor': '#789'",
        "showValues: false",    "'showValues': false",      "prefix: \"$\"",       "'prefix': '$'",
        "suffix: ' MW'",        "'suffix': ' MW'",          "width: 900",           "'width': 900",
    };
    b32 any = 0;
    for (i32 i = 0; i < countof(looks)/2; i++) {
        if (!dgcpick(g, 5)) {
            print(&g->b, json ? (any ? Str(", ") : Str("")) : Str("    "));
            print(&g->b, looks[2*i + json]);
            print(&g->b, json ? Str("") : Str("\n"));
            any = 1;
        }
    }
    if (!dgcpick(g, 4)) {
        print(&g->b, json ? (any ? Str(", 'nodeColors': {'p0': '#a33'}") : Str("'nodeColors': {'p0': '#a33'}")) :
                            Str("    nodeColors:\n      p0: '#a33'\n      p2: teal\n"));
    }
}

// A valid Sankey diagram: up to 24 nodes, each with a name in quotes or
// without, now and then nearly all in one column, and flows from earlier ones
// to later ones, some more than once and some of nothing.
static Str dgcflows(Arena *a, u64 seed)
{
    static Str const quotes[] = {"", "", "", "", " ", " ", "\"", "\"", "\"", ", or not\"", "\"the \"\"", "\"\"\""};
    enum : i32 { NODES = 24 };
    DgcGen gen = {};
    DgcGen *g  = &gen;
    Str    names[NODES] = {};
    g->rng = seed*0x9e3779b97f4a7c15u + 10;
    i32 star = dgcpick(g, 12);  // 0: from two to all others, 1: to two
    i32 n    = star<2 ? (i32)NODES : 2 + dgcpick(g, dgcpick(g, 4) ? 9 : NODES-1);
    for (i32 i = 0; i < n; i++) {
        i32 k = 2*dgcpick(g, countof(quotes)/2);
        g->b = Buf(a, 64);
        print(&g->b, quotes[k]);
        dgcname(g, i);
        if (dgcpick(g, 3)) {
            putbyte(&g->b, ' ');
            dgcwords(g, dgcpick(g, 6) ? 3 : 12);
        }
        print(&g->b, quotes[k+1]);
        names[i] = finish(&g->b);
    }
    g->b = Buf(a, 1<<12);
    i32 look = dgcpick(g, 4);
    if (look < 2) {
        print(&g->b, "---\n");
        if (dgcpick(g, 2)) {
            print(&g->b, "title: ");
            dgcwords(g, 12);
            putbyte(&g->b, '\n');
        }
        print(&g->b, "config:\n  sankey:\n");
        dgclook(g, 0);
        print(&g->b, "---\n");
    } else if (look == 2) {
        print(&g->b, "%%{init: {'sankey': {");
        dgclook(g, 1);
        print(&g->b, "}}}%%\n");
    }
    print(&g->b, dgcpick(g, 3) ? Str("sankey-beta\n") : Str("sankey\n"));
    print(&g->b, dgcpick(g, 4) ? Str("") : Str("source,target,value\n"));
    i32 unit  = dgcpick(g, 9);
    i32 flows = star<2 ? 2*n : 1 + dgcpick(g, 2*n);
    for (i32 i = 0; i < flows; i++) {
        i32 from = dgcpick(g, star ? n - 1 - (star==1) : 2);
        i32 to   = star==0 ? 2 + dgcpick(g, n-2) :
                   star==1 ? n - 2 + dgcpick(g, 2) : from + 1 + dgcpick(g, grmin(n-1-from, 6));
        print(&g->b, dgcpick(g, 16) ? Str("") : Str("%% of note\n\n"));
        print(&g->b, names[from]);
        putbyte(&g->b, ',');
        print(&g->b, names[to]);
        print(&g->b, dgcpick(g, 4) ? Str(",") : Str(", "));
        dgcvalue(g, unit, i && !dgcpick(g, 12));
        putbyte(&g->b, '\n');
    }
    return finish(&g->b);
}

// A pie: up to 14 slices, some of nothing or nearly, some of one name.
static Str dgcpie(Arena *a, u64 seed)
{
    DgcGen g = {};
    g.b   = Buf(a, 1<<12);
    g.rng = seed*0x9e3779b97f4a7c15u + 8;
    print(&g.b, dgcpick(&g, 2) ? Str("pie showData\n") : Str("pie\n"));
    if (dgcpick(&g, 2)) {
        print(&g.b, "title ");
        dgcwords(&g, 6);
        putbyte(&g.b, '\n');
    }
    i32 n = 1 + dgcpick(&g, 14);
    for (i32 i = 0; i < n; i++) {
        putbyte(&g.b, '"');
        dgcwords(&g, 3);
        print(&g.b, "\" : ");
        i32 max = dgcpick(&g, 4) ? 100 : 3;
        print(&g.b, (i64)(!i + dgcpick(&g, max)));
        if (!dgcpick(&g, 3)) {
            putbyte(&g.b, '.');
            print(&g.b, (i64)dgcpick(&g, 100));
        }
        putbyte(&g.b, '\n');
    }
    return finish(&g.b);
}

// A Gantt chart: up to 20 tasks in sections, after others or at a date,
// for a time or until a date, with days off now and then.
static Str dgcgantt(Arena *a, u64 seed)
{
    static Str const tags[]  = {"done, ", "active, ", "crit, ", "milestone, ", "vert, "};
    static Str const units[] = {"d", "h", "w", "d", "m"};
    DgcGen g = {};
    g.b   = Buf(a, 1<<12);
    g.rng = seed*0x9e3779b97f4a7c15u + 9;
    print(&g.b, "gantt\ndateFormat YYYY-MM-DD\n");
    print(&g.b, dgcpick(&g, 3) ? Str("") : Str("excludes weekends\n"));
    print(&g.b, dgcpick(&g, 3) ? Str("") : Str("axisFormat %m/%d\n"));
    if (dgcpick(&g, 2)) {
        print(&g.b, "title ");
        dgcwords(&g, 6);
        putbyte(&g.b, '\n');
    }
    i32 n = 1 + dgcpick(&g, 20);
    for (i32 i = 0; i < n; i++) {
        if (!dgcpick(&g, 4)) {
            print(&g.b, "section ");
            dgcwords(&g, 3);
            putbyte(&g.b, '\n');
        }
        dgcwords(&g, 4);
        print(&g.b, " :");
        for (i32 k = 0; k < countof(tags); k++) {
            print(&g.b, dgcpick(&g, 6) ? Str("") : tags[k]);
        }
        dgcname(&g, i);
        i32 from = i ? dgcpick(&g, 3) : 1;
        if (from == 2) {
            print(&g.b, ", after ");
            dgcname(&g, dgcpick(&g, i));
        } else if (from == 1) {
            print(&g.b, ", 2026-0");
            print(&g.b, (i64)(1 + dgcpick(&g, 3)));
            print(&g.b, "-1");
            print(&g.b, (i64)dgcpick(&g, 10));
        }
        print(&g.b, ", ");
        print(&g.b, (i64)dgcpick(&g, 20));
        print(&g.b, units[dgcpick(&g, countof(units))]);
        putbyte(&g.b, '\n');
    }
    return finish(&g.b);
}

enum : i32 {
    DGC_SEQUENCE, DGC_FLOW, DGC_STATE, DGC_CLASS, DGC_ER, DGC_MIND, DGC_SANKEY, DGC_PIE, DGC_GANTT,
    DGC_KINDS,
};

// A random diagram of a kind.
static Str dgcsource(Arena *a, i32 kind, u64 seed)
{
    switch (kind) {
    case DGC_FLOW:   return dgcflow(a, seed);
    case DGC_STATE:  return dgcstate(a, seed);
    case DGC_CLASS:  return dgcclass(a, seed);
    case DGC_ER:     return dgcer(a, seed);
    case DGC_MIND:   return dgcmind(a, seed);
    case DGC_SANKEY: return dgcflows(a, seed);
    case DGC_PIE:    return dgcpie(a, seed);
    case DGC_GANTT:  return dgcgantt(a, seed);
    }
    return dgcrandom(a, seed);
}
