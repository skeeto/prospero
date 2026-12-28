// Diagram checks shared by the unit tests and the fuzzer: writers of
// random diagrams of each kind, and what must hold of any diagram's scene,
// of a sequence's blocks' sides, of a Sankey diagram's nodes and ribbons, of a
// git graph's commits and lines, of an XY chart's marks, and of the layout of
// any other's boxes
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
        i32        few = it->kind==CI_PATH || it->kind==CI_BAND ? 2 : it->kind==CI_POLY ? 3 : 0;
        if (it->npts<few && e>0.005f) {  // else all of them may be in one place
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

// What is outlined in a git graph's scene: a commit, a branch's name or a tag
struct DgcMark {
    DgcBox b;     // all of it
    DgcBox in;    // without its round corners,
    f32    r;     //   which are so large
    i32    of;    // which commit, or after those which branch
};

static DgcMark dgcmark(ChartItem *it, i32 of)
{
    DgcMark r = {};
    b32     o = it->kind == CI_CIRCLE;
    r.of = of;
    r.r  = o ? it->r1 : dgmin(it->r1, dgmin(it->x1 - it->x0, it->y1 - it->y0)/2);
    r.in = {it->x0 + (o ? 0 : r.r), it->y0 + (o ? 0 : r.r),
            o ? it->x0 : it->x1 - r.r, o ? it->y0 : it->y1 - r.r};
    r.b  = {r.in.x0 - r.r, r.in.y0 - r.r, r.in.x1 + r.r, r.in.y1 + r.r};
    return r;
}

// How far a box is from one's outline, less than 0 for in it.
static f32 dgcapart(DgcMark *m, DgcBox b)
{
    f32 x = dgmax(dgmax(m->in.x0 - b.x1, b.x0 - m->in.x1), 0);
    f32 y = dgmax(dgmax(m->in.y0 - b.y1, b.y0 - m->in.y1), 0);
    return (f32)pdfsqrt((f64)x*x + (f64)y*y) - m->r;
}

static ChartPt dgcmiddle(DgcMark *m)
{
    return {(m->in.x0 + m->in.x1)/2, (m->in.y0 + m->in.y1)/2};
}

// Whether path q covers what is to be seen of p, drawn before it: both leave
// one place the same way, and p turns first.
static b32 dgchidden(ChartItem *p, ChartItem *q)
{
    f32 px = p->pts[1].x - p->pts[0].x;
    f32 py = p->pts[1].y - p->pts[0].y;
    f32 qx = q->pts[1].x - q->pts[0].x;
    f32 qy = q->pts[1].y - q->pts[0].y;
    return px*qx + py*qy>0 && px*px+py*py<qx*qx+qy*qy && p->paint.index!=q->paint.index;
}

struct DgcLink {
    ChartItem *it;
    ChartPt    from, to;  // to: the tip of its head, if it has one
    i32        a, b;      // the commits it is between, or -1
};

static b32 dgcat(ChartPt p, ChartPt q, f32 e)
{
    return p.x-q.x<e && q.x-p.x<e && p.y-q.y<e && q.y-p.y<e;
}

static DgcBox dgcpart(ChartItem *it, i32 i)  // from a point of a path to the next
{
    ChartPt p = it->pts[i];
    ChartPt q = it->pts[i+1];
    return {dgmin(p.x, q.x), dgmin(p.y, q.y), dgmax(p.x, q.x), dgmax(p.y, q.y)};
}

static DgcBox dgchead(ChartItem *it)  // all of one, which has three points
{
    ChartPt *p = it->pts;
    return {dgmin(p[0].x, dgmin(p[1].x, p[2].x)), dgmin(p[0].y, dgmin(p[1].y, p[2].y)),
            dgmax(p[0].x, dgmax(p[1].x, p[2].x)), dgmax(p[0].y, dgmax(p[1].y, p[2].y))};
}

// Whether two paths run on each other somewhere, but at their ends, at u
// pixels a unit. Two that only cross don't.
static b32 dgcshared(ChartItem *p, ChartItem *q, f32 u)
{
    for (i32 i = 0; i+1 < p->npts; i++) {
        DgcBox b    = dgcpart(p, i);
        b32    flat = b.y0 == b.y1;
        if (!flat && b.x0!=b.x1) {
            continue;
        }
        b.x0 += (flat ? 3 : -2.5f)*u;
        b.x1 -= (flat ? 3 : -2.5f)*u;
        b.y0 += (flat ? -2.5f : 3)*u;
        b.y1 -= (flat ? -2.5f : 3)*u;
        for (i32 k = 0; k+1<q->npts && b.x0<b.x1 && b.y0<b.y1; k++) {
            DgcBox c = dgcpart(q, k);
            if ((flat ? c.y0==c.y1 : c.x0==c.x1) && c.x0<b.x1 && c.x1>b.x0 && c.y0<b.y1 && c.y1>b.y0) {
                return 1;
            }
        }
    }
    return 0;
}

// Whether the texts among these items say just what s does, one after the
// other, but for spaces and line breaks.
static b32 dgcsays(ChartItem *it, ChartItem *end, Str *s, i32 n)
{
    i32 k  = 0;
    iz  at = 0;
    for (; it <= end; it++) {
        Str t = it<end && it->kind==CI_TEXT && it->font!=CHART_BOLD ? it->text : Str{};
        for (iz i = 0; i<t.len || (it==end && k<n);) {
            if (k<n && at==s[k].len) {
                k++;
                at = 0;
            } else if (k<n && (s[k][at]==' ' || s[k][at]=='\n')) {
                at++;
            } else if (it<end && t[i]==' ') {
                i++;
            } else if (it==end || k==n || s[k][at]!=t[i]) {
                return 0;
            } else {
                at++;
                i++;
            }
        }
    }
    return 1;
}

// A git graph's layout for a room so wide: whether it is a log, and how large
// all of it is.
static DgPlan dgclaid(Arena a, Diagram *d, ChartMeasure *m, f32 width, f32 unit)
{
    DgFont f = dgfont(&a, m, unit, 1);
    return ggplan(&a, &f, d, width);
}

// What is wrong with the lines of a git graph: one runs back, or through a
// mark, a name or a tag or close to one, or on another that comes from
// elsewhere, or across where a cherry-pick's goes into its mark or close to
// its head, or it hides one that turns sooner; or a commit isn't joined to
// just those that it comes from, in their colors. u: how large a unit is
// drawn.
static Str dgcjoined(Arena *a, GitGraph *g, ChartScene *s, DgcMark *o, i32 all, b32 log, f32 u)
{
    f32      way   = g->dir==GD_BT ? -1.0f : 1.0f;
    i32      n     = g->ncommits;
    i32      first = s->hits[0].item;
    i32      len   = 0;
    i32      ends  = 0;       // of lines that end at no commit
    f32      near  = 0.6f*u;  // where they begin and end is off by less
    DgcLink *links = alloc<DgcLink>(a, first);
    for (i32 i = 0; i < first; i++) {
        ChartItem *it   = s->items + i;
        b32        pick = it->dash > 0;
        DgcLink   *l    = links + len;
        if (it->kind != CI_PATH) {
            continue;
        } else if (pick != (i+1<first && it[1].kind==CI_POLY)) {
            return pick ? Str("a cherry-pick without a head") : "a head on another's line";
        }
        for (i32 k = 0, turn = 0; k+1 < it->npts; k++) {
            DgcBox b = dgcpart(it, k);
            if (log ? way*(it->pts[k+1].y - it->pts[k].y)<-0.01f*u : it->pts[k+1].x<it->pts[k].x-0.01f*u) {
                return "a line runs back";
            }
            turn += b.x0<b.x1 && b.y0<b.y1;
            if (turn == 5) {  // of these a corner has
                f32 dx = it->pts[k+1].x - it->pts[k-4].x;
                f32 dy = it->pts[k+1].y - it->pts[k-4].y;
                f32 r  = (pick ? 4.9f : GG_CURVE - 0.1f)*u;
                if (dx*dx<r*r || dy*dy<r*r) {
                    return "a corner without room";
                }
                turn = 0;
            }
        }
        l->it   = it;
        l->from = it->pts[0];
        l->to   = it->pts[it->npts-1];
        if (pick) {
            ChartPt *head = it[1].pts;
            if (!dgcat({(head[1].x + head[2].x)/2, (head[1].y + head[2].y)/2}, l->to, 1.5f*u)) {
                return "a head isn't at its line's end";
            }
            l->to = head[0];
        }
        l->a    = -1;
        l->b    = -1;
        for (i32 k = 0; k < n; k++) {
            f32 from = dgcapart(o + k, {l->from.x, l->from.y, l->from.x, l->from.y});
            f32 to   = dgcapart(o + k, {l->to.x, l->to.y, l->to.x, l->to.y});
            l->a = from<near && from>-near ? k : l->a;
            l->b = to<near+(pick ? u : 0) && to>-near ? k : l->b;
        }
        len++;
    }

    // One that goes on from another comes from where that does
    b32 *on = alloc<b32>(a, len);
    for (b32 more = 1; more;) {
        more = 0;
        for (i32 i = 0; i < len; i++) {
            for (i32 k = 0; k < len; k++) {
                b32 is = links[k].b<0 && dgcat(links[k].to, links[i].from, near);
                on[k] |= is;
                if (is && links[i].a<0 && links[k].a>=0) {
                    links[i].a = links[k].a;
                    more       = 1;
                }
            }
        }
    }

    for (i32 i = 0; i < len; i++) {
        DgcLink *l = links + i;
        for (i32 k = 0; k < all; k++) {
            f32 far = k==l->a || k==l->b ? -near : 2*u;
            for (i32 p = 0; p+1 < l->it->npts; p++) {
                if (dgcapart(o + k, dgcpart(l->it, p)) < far) {
                    return k<n ? Str("a line at a commit") : "a line at a name or a tag";
                }
            }
        }
        for (i32 k = 0; k < i; k++) {
            DgcLink *q    = links + k;
            b32      from = dgcat(l->from, q->from, near);
            b32      same = (l->it->dash>0)==(q->it->dash>0) && (from || (l->a>=0 && l->a==q->a));
            if (!same && (dgcshared(l->it, q->it, u) || dgcshared(q->it, l->it, u))) {
                return "a line on another";
            } else if (same && from && !log && dgchidden(q->it, l->it)) {
                return "a line hidden by another";
            }
            for (i32 turn = 0; turn < 2; turn++) {
                ChartItem *x = turn ? l->it : q->it;
                ChartItem *y = turn ? q->it : l->it;
                for (i32 p = 0; p+1<x->npts && y->dash>0; p++) {
                    DgcBox b = dgcpart(x, p);
                    if (x->dash>0 && dgcover(b, dgcpart(y, y->npts-2), -0.1f*u)) {
                        return "a line across a cherry-pick's end";
                    } else if (dgcover(b, dgchead(y + 1), -u - x->stroke/2)) {
                        return "a line at a cherry-pick's head";
                    }
                }
            }
        }
    }

    for (i32 i = 0; i < n; i++) {
        GgCommit *c     = g->commits + i;
        i32       other = c->kind==GGC_MERGE ? c->merged :
                          c->kind==GGC_PICK  ? g->commits[c->other].branch : -1;
        b32       one   = c->parent < 0;  // it is joined to
        b32       two   = c->other  < 0;
        for (i32 k = 0; k < len; k++) {
            DgcLink *l     = links + k;
            i32      color = l->it->paint.index;
            b32      dash  = l->it->dash > 0;
            b32      own   = l->a==c->parent && !dash && color==g->branches[c->branch].color;
            b32      its   = other>=0 && l->a==c->other && dash==(c->kind==GGC_PICK) &&
                             color==g->branches[other].color;
            if (l->b==i && !own && !its) {
                return dgcbad(a, "joined to another, or in another color", c->tip);
            }
            one |= l->b==i && own;
            two |= l->b==i && its;
        }
        if (!one || !two) {
            return dgcbad(a, "not joined to what it comes from", c->tip);
        }
    }

    // Branches without commits have lines that end so
    for (i32 i = 0; i < len; i++) {
        ends += links[i].b<0 && !on[i];
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        b32 bare = g->branches[i].first<0 && g->branches[i].merge<0;
        for (i32 k = 0; k<g->nbranches && log; k++) {  // a log has others go on from it
            bare &= g->branches[k].from != i;
        }
        ends -= bare;
    }
    return ends ? Str("not an end for each branch without commits") : Str{};
}

// What is wrong with how a git graph's branches share colors and lines: two
// that are there at once have one color, though there are no ten, or one isn't
// in the first line that is free for it.
static Str dgcshared(Arena *a, GitGraph *g, DgcMark *o, b32 log, f32 u)
{
    i32  n    = g->nbranches;
    i32 *beg  = alloc<i32>(a, n);  // when it needs its line, in half rows
    i32 *end  = alloc<i32>(a, n);
    i32 *last = alloc<i32>(a, n);  // the last row that has a use for it
    b32  bare = 0;                 // some have no commits: their lines aren't known
    for (i32 i = 0; i < n; i++) {
        last[i] = g->branches[i].row;
        bare   |= g->branches[i].first < 0;
    }
    for (i32 i = 0; i < n; i++) {
        i32 from = g->branches[i].from;
        if (from >= 0) {
            last[from] = grmax(last[from], g->branches[i].row);
        }
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c = g->commits + i;
        last[c->branch] = grmax(last[c->branch], c->row);
        if (c->merged >= 0) {
            last[c->merged] = grmax(last[c->merged], c->row);
        }
    }
    for (i32 i = 0; i < n; i++) {
        GgBranch *b     = g->branches + i;
        i32       on    = b->base<0 ? -1 : g->commits[b->base].branch;
        i32       there = 0;  // the colors of those that are there
        i32       kept  = 0;  //   or aren't merged
        for (i32 k = 0; k < i; k++) {
            b32 is = last[k]>=b->row || k==on;
            there |= is                         ? 1<<g->branches[k].color : 0;
            kept  |= is || !g->branches[k].over ? 1<<g->branches[k].color : 0;
        }
        if (there!=1023 && there>>b->color&1) {
            return "two branches of one color";
        } else if (kept!=1023 && kept>>b->color&1) {
            return "a color again though others are free";
        }
        i32 till = grmax(grmax(b->last, b->merge), grmax(b->base, 0));
        beg[i] = log ? 2*b->row    : b->base<0 ? -1 : 2*b->base;
        end[i] = log ? 2*last[i]+1 : 2*till + !b->over;
    }
    f32 *lines = alloc<f32>(a, n);
    i32 *line  = alloc<i32>(a, n);
    i32  all   = 0;
    for (i32 i = 0; i<n && !bare && !g->apart; i++) {
        ChartPt q  = dgcmiddle(o + g->branches[i].first);
        f32     at = log ? q.x : q.y;
        for (; line[i]<all && (at>lines[line[i]]+0.5f*u || at<lines[line[i]]-0.5f*u); line[i]++) {}
        lines[line[i]] = at;
        all            = grmax(all, line[i] + 1);
        b32 *busy = alloc<b32>(a, all);
        for (i32 k = 0; k < i; k++) {
            b32 gone = end[k]<=beg[i] && g->branches[k].over;
            b32 late = end[i]<=beg[k] && g->branches[i].over;
            busy[line[k]] |= !k || (!gone && !late);  // the first one's is all its own
        }
        for (i32 k = 0; k < all; k++) {
            if (!busy[k] && lines[k]<at-0.5f*u) {
                return "a branch past a line that is free";
            }
        }
    }
    return {};
}

// What is wrong with where a git graph's commits and names are, from left to
// right or in a log: they aren't in the order that they were made in, or not
// in their branches' lines, or a name isn't where its branch begins. A step
// is the least from a commit to one that comes from it, along the page.
static Str dgcplaced(Arena *a, GitGraph *g, DgcMark *o, b32 log, f32 step, f32 u)
{
    i32  n    = g->ncommits;
    i32  rows = n + g->nbranches;
    f32  up   = g->dir==GD_BT ? -1.0f : 1.0f;
    f32 *at   = alloc<f32>(a, rows);
    b32 *is   = alloc<b32>(a, rows);
    for (i32 i = 0; i < n; i++) {
        GgCommit *c   = g->commits + i;
        ChartPt   p   = dgcmiddle(o + i);
        ChartPt   own = dgcmiddle(o + g->branches[c->branch].first);
        f32       off = log ? p.x - own.x : p.y - own.y;
        at[c->row] = log ? up*p.y : p.x;
        is[c->row] = 1;
        if (off>0.5f*u || off<-0.5f*u) {
            return "a commit isn't in its branch's line";
        } else if ((c->parent>=0 && p.x<dgcmiddle(o + c->parent).x+step-u && !log) ||
                   (c->other>=0  && p.x<dgcmiddle(o + c->other).x+step-u  && !log)) {
            return "a commit isn't after what it comes from";
        }
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch *on = g->branches[i].base<0 ? 0 : g->branches + g->commits[g->branches[i].base].branch;
        if (on && on->color==g->branches[i].color) {
            return "a branch in the color of what it begins on";
        }
        for (i32 k = 0; k < g->nbranches; k++) {
            GgBranch *b = g->branches + i;
            GgBranch *c = g->branches + k;
            if (i==k || b->first<0 || c->first<0) {
                continue;
            }
            ChartPt p   = dgcmiddle(o + b->first);
            ChartPt q   = dgcmiddle(o + c->first);
            f32     off = log ? q.x - p.x : q.y - p.y;
            b32     one = off<0.5f*u && off>-0.5f*u;
            if (one && (g->apart || (!b->over && !c->over && g->nbranches<=GG_LANES))) {
                return "a branch in a line that isn't free";
            } else if (g->apart && b->order<c->order && off<0) {
                return "branches not in the order given";
            }
        }
    }
    for (i32 i = 0; i<g->nbranches && g->names; i++) {
        GgBranch *b = g->branches + i;
        ChartPt   p = dgcmiddle(o + n + i);
        if (log) {
            at[b->row] = up*p.y;
            is[b->row] = 1;
        } else if (b->base >= 0) {
            f32 x = o[n+i].b.x0 - dgcmiddle(o + b->base).x;
            if (x<2*u || x>16*u) {
                return "a name isn't where its branch begins";
            }
        } else if (b->first>=0 && !(o[n+i].b.x1<o[b->first].b.x0)) {
            return "a name isn't before its first commit";
        }
    }
    f32 last = -1e9f;
    for (i32 i = 0; i<rows && (log || !g->parallel); i++) {
        if (is[i] && at[i]<=last+u) {
            return "not in time's order";
        }
        last = is[i] ? at[i] : last;
    }
    return {};
}

// What is wrong with a git graph's scene for a room so wide: it hasn't a
// mark for each commit and then for each branch's name, or one isn't found
// where it is; marks, names or tags are over each other, or a text over one
// that isn't its own; something isn't said, or not beside its commit; or
// what its lines and its places have to be isn't so. Empty if nothing is.
static Str dgcgit(Arena *a, Diagram *d, ChartScene *s, ChartMeasure *m, f32 width, f32 unit)
{
    GitGraph *g     = d->git;
    DgPlan    plan  = dgclaid(*a, d, m, width, unit);
    b32       log   = plan.git.log;
    i32       n     = g->ncommits;
    i32       marks = n + (g->names ? g->nbranches : 0);
    i32       all   = marks;
    b32       small = 0;    // some text was too small to read, and left out
    f32       u     = s->w/(plan.x1 - plan.x0);  // how large a unit is drawn
    DgcMark  *o     = alloc<DgcMark>(a, (iz)marks + g->ntags);
    if (s->nhits != marks) {
        return "not a mark for each commit and branch";
    }
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        small |= it->kind==CI_TEXT && !it->text.len;
    }
    for (i32 i = 0; i < marks; i++) {
        ChartHit  *h   = s->hits + i;
        ChartItem *it  = s->items + h->item;
        i32        end = i+1<marks ? h[1].item : (i32)s->len;
        Str        t   = i<n ? g->commits[i].tip : g->branches[i-n].tip;
        i32        of  = g->branches[i<n ? g->commits[i].branch : i-n].color;
        if (h->tip.data!=t.data || h->kind!=CH_BOX || h->item<0 || h->item>=end ||
                (it->kind!=CI_RECT && it->kind!=CI_CIRCLE) || it->paint.kind!=CP_SERIES ||
                it->paint.index!=of) {
            return "a mark isn't what it stands for";
        } else if (chartpick(s, (h->x0 + h->x1)/2, (h->y0 + h->y1)/2, unit) != i) {
            return "a mark isn't found where it is";
        }
        o[i] = dgcmark(it, i);
        i32 tags = i<n ? g->commits[i].ntags : 0;
        i32 segs = 0;
        i32 path = 0;
        i32 in   = 0;  // marks in the mark
        b32 id   = 0;  //   or a text
        for (i32 q = h->item+1; q < end; q++) {
            ChartItem *part = s->items + q;
            segs += part->kind == CI_SEGMENT;
            path += part->kind == CI_PATH;
            in   += (part->kind==CI_RECT || part->kind==CI_CIRCLE) && part->paint.kind==CP_SERIES &&
                    part->paint.opacity>0.5f;  // others fill the next mark
            if (part->kind==CI_TEXT && part->text.len) {
                DgcBox b = dgctextbox(m, part);
                id |= b.x0>o[i].b.x0 && b.x1<o[i].b.x1 && b.y0>o[i].b.y0 && b.y1<o[i].b.y1;
            }
            if (part->kind==CI_RECT && part->paint.kind==CP_TEXT) {
                if (!tags--) {
                    return "a tag too many";
                }
                o[all++] = dgcmark(part, i);
            }
            for (i32 k = 0; k<part->npts || (part->kind==CI_SEGMENT && k<2); k++) {
                ChartPt p = part->npts ? part->pts[k] :
                            k          ? ChartPt{part->x1, part->y1} : ChartPt{part->x0, part->y0};
                if (dgcapart(o + i, {p.x, p.y, p.x, p.y}) > -u) {
                    return "a sign past its mark";
                }
            }
        }
        if (i<n && (segs!=(g->commits[i].type==GGL_REVERSE && g->commits[i].kind!=GGC_PICK ? 2 : 0) ||
                    path!=(g->commits[i].kind==GGC_PICK))) {
            return "a mark without its sign";
        }
        GgCommit *c     = i<n ? g->commits + i : 0;
        b32       merge = c && c->kind==GGC_MERGE;
        i32       want  = !c                 ? in                          :
                          merge              ? id || c->type!=GGL_REVERSE  :
                          c->kind==GGC_PICK  ? 2                           :  // the cherries
                                               c->type==GGL_HIGHLIGHT && !id;
        if (!small && in!=want) {
            return merge ? Str("not to be seen that it is a merge") : "a mark in a mark";
        } else if (c && id && it[-1].paint.opacity>0.5f) {
            return "an id on a dark mark";
        }
        if (tags > 0) {
            return "a tag is missing";
        }
    }

    if (u < 0.1f*unit) {
        return {};  // points this near to others are left out (dgpoint)
    }

    Str bad = dgcjoined(a, g, s, o, all, log, u);
    bad = bad.len ? bad : dgcplaced(a, g, o, log, (s->any ? 46 : 18)*u, u);
    bad = bad.len ? bad : dgcshared(a, g, o, log, u);
    if (bad.len) {
        return bad;
    }
    for (i32 i = 0; i < all; i++) {
        for (i32 j = 0; j < i; j++) {
            f32    e = i<n ? 4*u : 0;  // some of the line is seen between two commits
            DgcBox b = {o[j].b.x0 - e, o[j].b.y0 - e, o[j].b.x1 + e, o[j].b.y1 + e};
            if (dgcover(o[i].b, b, 0.1f*u)) {
                return i<n ? Str("two commits meet") : i<marks ? Str("a name on a mark") : "a tag on a mark";
            }
        }
    }

    for (i32 i = 0; i < marks; i++) {
        i32        end    = i+1<marks ? s->hits[i+1].item : (i32)s->len;
        ChartItem *it     = s->items + s->hits[i].item;
        b32        beside = 0;  // there is a text of its own
        for (ChartItem *q = it; q < s->items + end; q++) {
            if (q->kind!=CI_TEXT || q->font==CHART_BOLD || !q->text.len) {
                continue;
            }
            DgcBox b   = dgctextbox(m, q);
            DgcBox at  = b;  // it, or the tag that it is in
            b32    own = 1;
            for (i32 j = 0; j < all; j++) {
                b32 in = b.x0>=o[j].b.x0 && b.x1<=o[j].b.x1 &&
                         b.y0>=o[j].b.y0-0.5f*u && b.y1<=o[j].b.y1+0.5f*u;
                if (dgcover(b, o[j].b, 0.5f*u) && (o[j].of!=i || !in)) {
                    return dgcbad(a, o[j].of==i ? Str("past its mark") : Str("over a mark"), q->text);
                } else if (in) {
                    own = 0;
                    at  = o[j].b;
                }
            }
            DgcBox wide = {b.x0 - u, b.y0 - u, b.x1 + u, b.y1 + u};
            for (i32 j = 0; j < s->hits[0].item; j++) {
                if (s->items[j].npts && dgcthrough(s->items + j, wide, 0.1f*u)) {
                    return dgcbad(a, "a line close to", q->text);
                }
            }
            if (i<n && (log ? own && !beside && (at.y0>o[i].b.y1 || at.y1<o[i].b.y0) :
                              at.x0>o[i].b.x1+12*u || at.x1<o[i].b.x0-12*u)) {
                return dgcbad(a, "not beside its commit", q->text);
            }
            f32 off = (at.x0 + at.x1)/2 - dgcmiddle(o + i).x;
            for (i32 j = 0; j<n && i<n && !log && (off>u || off<-u); j++) {
                b32 by   = o[j].b.x1>at.x0+u && o[j].b.x0<at.x1-u;
                f32 down = dgcmiddle(o + i).y - dgcmiddle(o + j).y;
                if (j!=i && by && down<0.5f*u && down>-0.5f*u) {
                    return dgcbad(a, "by another commit", q->text);
                }
            }
            beside |= own;
        }

        GgCommit *c    = i<n ? g->commits + i : 0;
        Str      *says = alloc<Str>(a, c ? (iz)c->ntags + 2 : 1);
        i32       len  = 0;
        b32       ok   = small;
        for (i32 way = 0; way<2 && c && !ok; way++) {
            len = 0;
            if (g->labels) {
                says[len++] = way && log && c->says.len ? c->says : c->id;
                says[len++] = c->label;
            }
            for (i32 t = 0; t < c->ntags; t++) {
                says[len++] = g->tags[c->tag + t];
            }
            ok = dgcsays(it, s->items + end, says, len);
        }
        if (!c) {
            says[0] = g->branches[i-n].name;
            ok      = small || dgcsays(it, s->items + end, says, 1);
        } else if (log && g->labels && c->says.len && !small) {
            ok &= beside || o[i].b.x1-o[i].b.x0>21*u;  // a log says that it is a merge
        }
        if (!ok) {
            return dgcbad(a, "not all is said of", c ? c->tip : g->branches[i-n].tip);
        }
    }
    return {};
}


// Pies, Gantt and XY charts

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
// something is outside, or the letters of two texts overlap: the space above
// and below them may, as that of an axis's title and its highest label does.
// Empty if nothing is.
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
        f32 space = 0.15f*(b[i].y1 - b[i].y0);
        b[i].y0 += space;
        b[i].y1 -= space;
        for (i32 k = 0; k < i; k++) {
            b32 text = s->items[k].kind==CI_TEXT && s->items[k].text.len;
            if (text && dgcover(b[i], b[k], 0.5f)) {
                return dgcbad(a, dgcbad(a, "two texts overlap", s->items[k].text), it->text);
            }
        }
    }
    return {};
}

// A value of an XY chart, as its spec has it, and where its mark is
struct DgcValue {
    f64 v;        // the value
    f64 x;        // its category's number, or its own
    b32 bar;
    f64 end;      // where the mark ends along the values' axis
    f64 beg;      // a bar: and where it begins
    f64 x0, x1;   // a bar: its sides along the other axis, a dot: its middle
    b32 gap;      // one is missing before it
};

// Whether a line goes through n values, first to last or the other way, and
// no others; or if that is one, whether there is a point.
static b32 dgcline(ChartScene *s, DgcValue *d, i32 n, b32 turn, b32 lies)
{
    b32 r = 0;
    for (i32 i = 0; i<s->len && !r; i++) {
        ChartItem *it = s->items + i;
        r = n==1 ? it->kind==CI_CIRCLE : it->kind==CI_PATH && it->npts==n;
        for (i32 k = 0; k<n && r; k++) {
            DgcValue *v = d + (turn ? n-1-k : k);
            ChartPt   q = n==1 ? ChartPt{it->x0, it->y0} : it->pts[k];
            f64       x = q.x - (lies ? v->end : v->x0);
            f64       y = q.y - (lies ? v->x0 : v->end);
            r = __builtin_fabs(x)<0.51 && __builtin_fabs(y)<0.51;
        }
    }
    return r;
}

// Whether a text without what draws nothing is a name, or as much of that as
// there was room for: rest is it from there on, and then what follows.
static b32 dgcnamed(Str *rest, Str text)
{
    b32 cut = endswith(text, "\xe2\x80\xa6");
    Str t   = trim(cuttail(text, cut ? 3 : 0));
    iz  at  = find(*rest, t);
    b32 r   = at>=0 && !trim(takehead(*rest, at)).len;
    *rest = r ? cuthead(*rest, at + t.len) : *rest;
    for (iz i = 1; r && cut && i<rest->len; i++) {  // the next line has what is after a word
        if (whitespace((*rest)[i-1]) || breakplace(*rest, i)) {
            *rest = cuthead(*rest, i);
            break;
        }
    }
    return r;
}

// An axis of an XY chart as its marks have it: a value, or a category's
// number, is so far along the screen.
struct DgcAxis {
    b32   side;   // it is the one at the left
    Json *cats;   // or null for numbers
    f64   from;   // a value
    f64   at;     //   and where it is
    f64   step;   // from one to the next, or 0 if that isn't known
};

// What is wrong with an axis's labels: one isn't where the marks have its
// number, or its category, or isn't what that is called.
static Str dgclabels(Arena *a, ChartScene *s, DgcAxis *x)
{
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        f64        at = x->side ? it->y0 : it->x0;
        b32        is = it->kind==CI_TEXT && it->font==CHART_SMALL && it->text.len &&
                        (x->side ? it->align==CA_RIGHT && it->baseline==CB_MIDDLE :
                                   it->baseline==CB_TOP && it->y0<s->py1+8);
        if (!is || x->step==0) {
            continue;
        } else if (!x->cats) {
            DgValue v = dgvalue(it->text);
            f64     k = v.after=="k" ? 1e3 : v.after=="M" ? 1e6 : v.after=="G" ? 1e9 : v.after=="T" ? 1e12 : 1;
            if (!v.ok || (k==1 && v.after.len)) {
                return dgcbad(a, "a label that isn't a number", it->text);
            } else if (__builtin_fabs(x->at + (v.v*k - x->from)*x->step - at) > 1.51) {
                return dgcbad(a, "a label beside its number", it->text);
            }
            continue;
        }
        f64   n = chartfloor((at - x->at)/x->step + 0.5);
        Json *c = x->cats;
        for (f64 k = 0; c && k<n; k++) {
            c = c->next;
        }
        if (!c || n<0 || __builtin_fabs(x->at + n*x->step - at)>1.01) {
            return dgcbad(a, "a label beside its category", it->text);
        }
        Str rest = jsonstr(c);
        if (endswith(it->text, "\xe2\x80\xa6") && csfigures(rest)) {
            return dgcbad(a, "a number cut", it->text);
        }
        b32 ok   = dgcnamed(&rest, it->text);
        b32 cut  = endswith(it->text, "\xe2\x80\xa6");
        b32 some = it->text != "\xe2\x80\xa6";
        for (i32 k = i+1; k<s->len && ok && !x->side; k++) {  // its other lines
            ChartItem *q = s->items + k;
            if (q->kind==CI_TEXT && q->font==CHART_SMALL && q->baseline==CB_TOP && q->x0==it->x0 && q->y0>it->y0) {
                ok    = dgcnamed(&rest, q->text);
                cut  |= endswith(q->text, "\xe2\x80\xa6");
                some |= q->text != "\xe2\x80\xa6";
            }
        }
        if (!ok) {
            return dgcbad(a, "a label of another category", it->text);
        } else if (!some || (!cut && trim(rest).len)) {
            return dgcbad(a, "a label without all of its name", it->text);
        }
    }
    return {};
}

// What is wrong with an XY chart's scene, whose spec was parsed: it hasn't a
// mark for each value; one isn't as far along the axis as its value is, to
// scale, or not at its category or number; a line isn't through its values, or
// goes on over a missing one; a bar doesn't begin at zero, if that is in sight,
// or is over another; or a label isn't what is there. Empty if nothing is.
static Str dgcxy(Arena *a, ChartScene *s, Json *spec)
{
    Json *layer  = jsonget(spec, "layer")->child;
    b32   lies   = jsonstr(jsonget(jsonget(layer, "mark"), "orient")) == "horizontal";
    Json *enc    = jsonget(spec, "encoding");
    Json *x      = jsonget(enc, lies ? Str("y") : Str("x"));
    Json *xs     = jsonget(x, "scale");
    Json *ys     = jsonget(jsonget(enc, lies ? Str("x") : Str("y")), "scale");
    b32   down   = jsonbool(jsonget(ys, "reverse"), 0);  // the axis goes the other way
    b32   back   = jsonbool(jsonget(xs, "reverse"), 0);
    b32   band   = jsonstr(jsonget(x, "type")) == "ordinal";
    Json *cats   = band ? jsonget(xs, "domain")->child : 0;
    Json *domain = jsonget(ys, "domain") ? jsonget(ys, "domain")->child : 0;
    f64   from   = domain ? chartf64(domain, 0)       : 0;
    f64   to     = domain ? chartf64(domain->next, 0) : 0;
    b32   zero   = from<=0 && to>=0;
    f64   px0    = lies ? s->py0 : s->px0;
    f64   px1    = lies ? s->py1 : s->px1;
    f64   side   = lies != down ? 1 : -1;                // which way more is, on the screen
    i32   n      = 0;
    i32   places = 0;
    DgcValue *d = alloc<DgcValue>(a, s->nhits + 1);
    for (Json *c = cats; c; c = c->next) {
        places++;
    }
    i32 paths = 0;
    for (; layer; layer = layer->next) {
        b32   bar = jsonstr(jsonget(jsonget(layer, "mark"), "type")) == "bar";
        Json *row = jsonget(jsonget(layer, "data"), "values")->child;
        i32   beg = n;
        b32   gap = 0;
        for (; row; row = row->next) {
            Json *v = jsonget(row, "Value");
            if (v->type == JSON_NULL) {
                gap = 1;
                continue;
            } else if (n == s->nhits) {
                return "a value has no mark";
            }
            DgcValue *r    = d + n++;
            Str       name = jsonstr(jsonget(row, "Category"));
            r->v   = chartf64(v, 0);
            r->x   = chartf64(jsonget(row, "x"), 0);
            r->bar = bar;
            r->gap = gap;
            gap    = 0;
            for (Json *c = cats; c && jsonstr(c)!=name; c = c->next) {
                r->x++;
            }
        }
        b32 turn = !bar && n>beg && d[n-1].x<d[beg].x;  // a line's go by their places
        for (i32 i = beg; i < n; i++) {
            ChartHit *h = s->hits + (turn ? n-1 - (i-beg) : i);
            DgcValue *r = d + i;
            if (bar != (h->kind==CH_BOX)) {
                return "a mark of another kind";
            }
            f64 a0 = lies ? h->x0 : h->y0;
            f64 a1 = lies ? h->x1 : h->y1;
            f64 up = (zero ? r->v>=0 : from>0) ? side : -side;
            r->x0  = lies ? h->y0 : h->x0;
            r->x1  = !bar ? r->x0 : lies ? h->y1 : h->x1;
            r->end = !bar || (up>0)==(a1<a0) ? a0 : a1;
            r->beg = !bar ? 0 : r->end==a0 ? a1 : a0;
        }
        for (i32 i=beg, to=beg; i<n && !bar; i = to) {
            for (to = i+1; to<n && !d[to].gap; to++) {}
            paths += to-i > 1;
            if (!dgcline(s, d+i, to-i, turn, lies)) {
                return to-i>1 ? Str("a line isn't through its values") : "a value alone isn't seen";
            }
        }
    }
    for (i32 i = 0; i < s->len; i++) {
        paths -= s->items[i].kind == CI_PATH;
    }
    if (paths) {
        return "a line too many";
    }
    if (n != s->nhits) {
        return "a mark has no value";
    }

    DgcValue *lo = d;
    DgcValue *hi = d;
    DgcValue *l  = d;
    DgcValue *r  = d;
    for (i32 i = 0; i < n; i++) {
        lo = d[i].v<lo->v ? d+i : lo;
        hi = d[i].v>hi->v ? d+i : hi;
        l  = d[i].x<l->x  ? d+i : l;
        r  = d[i].x>r->x  ? d+i : r;
    }
    f64 scale = hi->v>lo->v ? (hi->end - lo->end)/(hi->v - lo->v) : 0;
    f64 xstep = band ? (px1 - px0)/places : r->x>l->x ? (r->x0 - l->x0)/(r->x - l->x) : 0;
    if (scale*side<0 || (!band && xstep*(back != lies ? -1 : 1)<0)) {
        return "an axis goes the other way";
    }
    for (i32 i = 0; i < n; i++) {
        u8  num[16];
        Buf t = chartstackbuf(num, countof(num));
        print(&t, (i64)i);
        Str what = finish(&t);
        f64 at   = lo->end + (d[i].v - lo->v)*scale;
        f64 mid  = band ? px0 + (d[i].x + 0.5)*xstep : l->x0 + (d[i].x - l->x)*xstep;
        if (__builtin_fabs(d[i].end - at) > 1.01) {
            return dgcbad(a, "not to scale", what);
        } else if (d[i].bar && zero && scale!=0 && __builtin_fabs(d[i].beg - (lo->end - lo->v*scale))>1.01) {
            return dgcbad(a, "a bar doesn't stand on zero", what);
        } else if (!d[i].bar && __builtin_fabs(d[i].x0 - mid)>1.01) {
            return dgcbad(a, "not where its category is", what);
        } else if (d[i].bar && (d[i].x0<mid-xstep/2-0.51 || d[i].x1>mid+xstep/2+0.51 || d[i].x1<=d[i].x0)) {
            return dgcbad(a, "not in its category's place", what);
        }
        for (i32 k = 0; k<i && d[i].bar; k++) {
            if (d[k].bar && d[k].x==d[i].x && d[k].x0<d[i].x1-0.51 && d[i].x0<d[k].x1-0.51) {
                return dgcbad(a, "a bar is over another", what);
            }
        }
    }
    DgcAxis across = {lies, cats, band ? 0 : l->x, band ? px0 + 0.5*xstep : l->x0, xstep};
    DgcAxis values = {!lies, 0, lo->v, lo->end, scale};
    Str     bad    = dgclabels(a, s, &across);
    return bad.len ? bad : dgclabels(a, s, &values);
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

static Str dgcid(DgcGen *g, Arena *a, i32 i, b32 bare)  // a commit's
{
    Buf keep = g->b;
    g->b = Buf(a, 64);
    putbyte(&g->b, 'c');
    print(&g->b, (i64)i);
    if (!bare && !dgcpick(g, 6)) {
        putbyte(&g->b, ' ');
        dgcwords(g, dgcpick(g, 5) ? 3 : 14);
    }
    Str r = finish(&g->b);
    g->b = keep;
    return r;
}

// A valid git graph: up to 50 steps with up to 14 branches or now and then
// 150 with 50, in any direction, with ids, messages, tags and types, merges,
// cherry-picks and settings; now and then nearly every step is a new branch,
// or on another one.
static Str dgcgraph(Arena *a, u64 seed)
{
    static Str const heads[] = {
        "gitGraph", "gitGraph:", "gitGraph", "gitGraph LR:", "gitGraph TB:", "gitGraph BT:", "gitGraph",
    };
    static Str const settings[] = {
        "'parallelCommits': true", "'showBranches': false", "'showCommitLabel': false",
        "'mainBranchOrder': 3", "'mainBranchName': 'trunk'",
    };
    static Str const types[] = {" type: REVERSE", " type: HIGHLIGHT", " type: NORMAL"};
    enum : i32 { STEPS = 150, BRANCHES = 50 };
    DgcGen gen = {};
    DgcGen *g  = &gen;
    Str    names[BRANCHES] = {"main"};
    i32    head[BRANCHES];  // each one's last commit, or -1
    Str    ids[STEPS];
    i32    nids = 0;
    g->rng = seed*0x9e3779b97f4a7c15u + 12;
    for (i32 i = 1; i < BRANCHES; i++) {
        g->b = Buf(a, 64);
        dgcname(g, i);
        if (!dgcpick(g, 3)) {
            putbyte(&g->b, dgcpick(g, 2) ? '/' : '-');
            dgcwords(g, 1);
        }
        names[i] = finish(&g->b);
    }
    g->b = Buf(a, 1<<12);
    if (!dgcpick(g, 6)) {
        print(&g->b, "---\ntitle: ");
        dgcwords(g, 12);
        print(&g->b, "\n---\n");
    }
    if (!dgcpick(g, 3)) {
        i32 k    = dgcpick(g, countof(settings));
        i32 also = dgcpick(g, countof(settings));
        names[0] = k==4 || also==4 ? Str("trunk") : names[0];
        print(&g->b, "%%{init: {'gitGraph': {");
        print(&g->b, settings[k]);
        print(&g->b, also!=k ? Str(", ") : Str(""));
        print(&g->b, also!=k ? settings[also] : Str(""));
        print(&g->b, "}}}%%\n");
    }
    print(&g->b, heads[dgcpick(g, countof(heads))]);
    putbyte(&g->b, '\n');
    i32 steps = 1 + dgcpick(g, dgcpick(g, 3) ? 16 : dgcpick(g, 16) ? 50 : STEPS);
    i32 most  = steps>50 ? (i32)BRANCHES : 14;
    i32 mood  = dgcpick(g, 6);  // 0: mostly branches, 1: mostly merges, 2: picks, 3: ids are short
    i32 text  = dgcpick(g, 3);  // of what ids and messages there are
    i32 n     = 1;
    i32 on    = 0;
    b32 some  = 0;              // there is a commit
    head[0] = -1;
    for (i32 i = 0; i < steps; i++) {
        i32 what = dgcpick(g, 12);  // 0: branch, 1: checkout, 2: merge, 3: pick, else commit
        what = mood<3 && dgcpick(g, 2) ? (mood ? mood + 1 : 0) : what;
        i32 other = dgcpick(g, n);
        Str pick  = nids ? ids[dgcpick(g, nids)] : Str{};
        if (what==0 && n<most) {
            print(&g->b, dgcpick(g, 5) ? Str("branch ") : Str("checkout -b "));
            print(&g->b, names[n]);
            if (!dgcpick(g, 12)) {
                print(&g->b, " order: ");
                print(&g->b, (i64)dgcpick(g, 6) - 1);
            }
            head[n] = head[on];
            on      = n++;
        } else if (what==1 || (what==2 && (other==on || head[other]<0))) {
            print(&g->b, dgcpick(g, 3) ? Str("checkout ") : Str("switch "));
            print(&g->b, names[other]);
            on = other;
        } else {
            b32 id = 0;
            if (what == 2) {
                print(&g->b, "merge ");
                print(&g->b, names[other]);
                id = !dgcpick(g, 3);
            } else if (what==3 && pick.len) {
                print(&g->b, "cherry-pick id: \"");
                print(&g->b, pick);
                print(&g->b, "\"");
            } else {
                print(&g->b, "commit");
                id   = text && dgcpick(g, 8);
                what = 4;
            }
            if (id) {
                ids[nids] = dgcid(g, a, i, mood==3);
                print(&g->b, " id: \"");
                print(&g->b, ids[nids++]);
                print(&g->b, "\"");
            }
            if (text!=1 && dgcpick(g, what==3 ? 2 : 4)) {
                print(&g->b, " msg: \"");
                print(&g->b, dgcpick(g, 12) ? Str("") : Str("3f9c2d1 "));
                dgcwords(g, dgcpick(g, 6) ? 5 : 20);
                for (i32 k = dgcpick(g, 20) ? 0 : 1 + dgcpick(g, 4); k > 0; k--) {
                    print(&g->b, "<br/>");
                    dgcwords(g, 6);
                }
                print(&g->b, "\"");
            }
            for (i32 t = dgcpick(g, 5) ? 0 : 1 + dgcpick(g, dgcpick(g, 5) ? 2 : 6); t > 0; t--) {
                print(&g->b, " tag: \"v");
                dgcwords(g, dgcpick(g, 5) ? 1 : 6);
                print(&g->b, "\"");
            }
            print(&g->b, what!=3 && !dgcpick(g, 6) ? types[dgcpick(g, countof(types))] : Str(""));
            head[on] = i;
            some     = 1;
        }
        putbyte(&g->b, '\n');
    }
    print(&g->b, some && dgcpick(g, 2) ? Str("") : Str("commit\n"));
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

// A number with the unit that all of one axis have, some of them before it.
static void dgcunit(DgcGen *g, i32 v, i32 unit)
{
    static Str const units[] = {"", "", "", "", "$", "%", " ms", "k", "e9", "e-7"};
    print(&g->b, v<0 ? Str("-") : Str(""));
    print(&g->b, unit==4 ? units[unit] : Str(""));
    print(&g->b, (i64)(v<0 ? -v : v));
    if (!dgcpick(g, 3)) {
        putbyte(&g->b, '.');
        print(&g->b, (i64)dgcpick(g, 100));
    }
    print(&g->b, unit==4 ? Str("") : units[unit]);
}

// A name in quotes, or one word without.
static void dgctitle(DgcGen *g, i32 max)
{
    b32 quoted = dgcpick(g, 3);
    print(&g->b, quoted ? Str(" \"") : Str(" "));
    dgcwords(g, quoted ? max : 1);
    print(&g->b, quoted ? Str("\"") : Str(""));
}

static void dgcfigures(DgcGen *g, i32 kind, i32 i)  // a year, a day, a time, a size, or a long number
{
    static Str const sizes[] = {"128", "1,024", "4k", "2.5M", "1e-7", "99.9%"};
    switch (kind) {
    case 1: print(&g->b, (i64)(1990 + i));                break;
    case 2: print(&g->b, "2026-");
            print(&g->b, (i64)(10 + i%3));
            putbyte(&g->b, '-');
            print(&g->b, (i64)(10 + i%19));               break;
    case 3: print(&g->b, (i64)(10 + i%14));
            print(&g->b, i&1 ? Str(":30") : Str(":00"));  break;
    case 4: print(&g->b, sizes[i%countof(sizes)]);        break;
    case 5: print(&g->b, 1234567890123 + 1111*(i64)i);    break;
    }
}

// An XY chart: up to 6 series or now and then 14, bars and lines, of up to 14
// values or now and then far more, very large or small ones and missing ones
// among them, over categories, fewer or more than there are values now and
// then, a range of numbers, or neither.
static Str dgcxychart(Arena *a, u64 seed)
{
    static Str const missing[] = {"null", "", "-", "n/a"};
    DgcGen gen = {};
    DgcGen *g  = &gen;
    g->b   = Buf(a, 1<<12);
    g->rng = seed*0x9e3779b97f4a7c15u + 11;
    if (!dgcpick(g, 6)) {
        print(&g->b, "%%{init: {'themeVariables': {'xyChart': {'plotColorPalette': '#a33, teal, #123456'}}}}%%\n");
    }
    print(&g->b, dgcpick(g, 2) ? Str("xychart-beta") : Str("xychart"));
    print(&g->b, dgcpick(g, 3) ? Str("\n") : Str(" horizontal\n"));
    if (dgcpick(g, 2)) {
        print(&g->b, "title");
        dgctitle(g, 8);
        putbyte(&g->b, '\n');
    }
    i32 n      = 1 + dgcpick(g, dgcpick(g, 10) ? 14 : 70);
    i32 series = 1 + dgcpick(g, dgcpick(g, 3) ? 2 : dgcpick(g, 6) ? 6 : 14);
    i32 bars   = dgcpick(g, 3);  // 0: lines alone, 1: bars alone, 2: both
    i32 kind   = dgcpick(g, 6);  // of the x axis, 0: none, 1: its title, 2: a range
    if (kind) {
        print(&g->b, "x-axis");
    }
    if (kind && (kind==1 || dgcpick(g, 2))) {
        dgctitle(g, 4);
    }
    if (kind == 2) {
        static i32 const froms[] = {0, 1, 2015, -20};
        i32 from = froms[dgcpick(g, countof(froms))];
        i32 to   = from + (n>1 ? n - 1 : 1)*(dgcpick(g, 3) ? 1 : 1 + dgcpick(g, 30));
        b32 back = !dgcpick(g, 5);
        putbyte(&g->b, ' ');
        print(&g->b, (i64)(back ? to : from));
        print(&g->b, " --> ");
        print(&g->b, (i64)(back ? from : to));
    } else if (kind > 2) {
        i32 names   = dgcpick(g, 8) ? n : 1 + dgcpick(g, n+3);
        i32 figures = dgcpick(g, 4) ? 0 : 1 + dgcpick(g, 5);
        print(&g->b, " [");
        for (i32 i = 0; i < names; i++) {
            b32 quoted = figures || dgcpick(g, 2);
            print(&g->b, i ? Str(", ") : Str(""));
            print(&g->b, quoted ? Str("\"") : Str(""));
            if (figures) {
                dgcfigures(g, figures, i);
            } else if (!quoted || dgcpick(g, 20)) {
                dgcwords(g, kind==3 ? 1 : dgcpick(g, 6) ? 3 : 9);
                print(&g->b, quoted && !dgcpick(g, 40) ? Str("<br/>abc abcd") : Str(""));
            }
            print(&g->b, quoted ? Str("\"") : Str(""));
        }
        print(&g->b, "]");
    }
    print(&g->b, kind ? Str("\n") : Str(""));
    i32 unit  = dgcpick(g, 10);
    i32 max   = dgcpick(g, 3) ? 100 : dgcpick(g, 2) ? 3 : 20000;
    b32 below = !dgcpick(g, 4);
    b32 under = !dgcpick(g, 3);  // and then all are
    i32 axis  = dgcpick(g, 4);  // 0: none, 1: its title, 2 and 3: a range
    if (axis) {
        print(&g->b, "y-axis");
    }
    if (axis && (axis==1 || dgcpick(g, 2))) {
        dgctitle(g, 4);
    }
    if (axis > 1) {
        i32 from = below ? -max : dgcpick(g, 3) ? 0 : max/2;
        i32 to   = below && !dgcpick(g, 3) ? -max/2 : from<max && dgcpick(g, 3) ? max : max + max/2 + 1;
        b32 back = !dgcpick(g, 5);
        i32 with = unit>=7 || dgcpick(g, 2) ? unit : 0;
        putbyte(&g->b, ' ');
        dgcunit(g, back ? to : from, with);
        print(&g->b, " --> ");
        dgcunit(g, back ? from : to, with);
    }
    print(&g->b, axis ? Str("\n") : Str(""));
    for (i32 k = 0; k < series; k++) {
        b32 bar = bars==2 ? !dgcpick(g, 2) : bars;
        i32 m   = kind==2 || dgcpick(g, 8) ? n : 1 + dgcpick(g, n);
        print(&g->b, bar ? Str("bar") : Str("line"));
        if (dgcpick(g, 2)) {
            dgctitle(g, 4);
        }
        print(&g->b, " [");
        for (i32 i = 0; i < m; i++) {
            print(&g->b, i ? Str(", ") : Str(""));
            if (i+k && !dgcpick(g, 20)) {
                i32 k = dgcpick(g, countof(missing));
                print(&g->b, missing[k==1 && i==m-1 ? 0 : k]);  // a comma at the end is none
            } else {
                i32 v = dgcpick(g, max+1);
                dgcunit(g, below && (under || !dgcpick(g, 4)) ? -v : v, unit);
            }
        }
        print(&g->b, "]\n");
    }
    return finish(&g->b);
}

enum : i32 {
    DGC_SEQUENCE, DGC_FLOW, DGC_STATE, DGC_CLASS, DGC_ER, DGC_MIND, DGC_SANKEY, DGC_GIT, DGC_PIE,
    DGC_GANTT, DGC_XY, DGC_KINDS,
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
    case DGC_GIT:    return dgcgraph(a, seed);
    case DGC_PIE:    return dgcpie(a, seed);
    case DGC_GANTT:  return dgcgantt(a, seed);
    case DGC_XY:     return dgcxychart(a, seed);
    }
    return dgcrandom(a, seed);
}
