// Layout checks shared by the unit tests and the fuzzer: random graphs, and
// what must hold of where graph.cpp puts things
//
// No two boxes overlap. A group is around all that is in it, its title
// included, and nothing else. A link starts and ends on the outlines of
// what it joins, and stays outside them. It runs over no other box, no
// group it has no end in and no other link's label, nor along the whole of
// another link. Its own label is on it, or for a loop beside it. What is
// beside a box is level with it, in the same group, and nothing runs over
// that either. A link that is to lead straight into a box does, for all of
// what is drawn there, and what is drawn at two ends doesn't overlap where
// the side has the room. All of it is within the graph's size. Links' ends
// take the room on each side of a box that graphends says.
//
// This is free and unencumbered software released into the public domain.

struct GrcBox {
    f32 x0, y0, x1, y1;
};

static GrcBox grcbox(Graph *g, i32 end)  // a node's, or a ~group's
{
    if (end < 0) {
        GraphGroup *p = g->groups + ~end;
        return {(f32)p->x0, (f32)p->y0, (f32)p->x1, (f32)p->y1};
    }
    GraphNode *n = g->nodes + end;
    f32 w = (f32)n->w/2;
    f32 h = (f32)n->h/2;
    return {(f32)n->x-w, (f32)n->y-h, (f32)n->x+w, (f32)n->y+h};
}

static GrcBox grcaround(i32 x, i32 y, i32 w, i32 h)  // its middle and size
{
    f32 dx = (f32)w/2;
    f32 dy = (f32)h/2;
    return {(f32)x-dx, (f32)y-dy, (f32)x+dx, (f32)y+dy};
}

static GrcBox grclabel(GraphLink *l)
{
    return grcaround(l->labelx, l->labely, l->labelw, l->labelh);
}

// What is beside a node, or a group after those: ok if there is any.
struct GrcSide {
    GrcBox b;
    b32    ok;
};

static GrcSide grcbeside(Graph *g, i32 thing, i32 after)
{
    GraphSide *s = grsides(g, thing) + after;
    GrcSide    r = {};
    r.b  = grcaround(s->x, s->y, s->w, s->h);
    r.ok = s->w>0 && s->h>0;
    return r;
}

static b32 grcover(GrcBox a, GrcBox b)  // by more than half a unit
{
    return a.x0+0.5f<b.x1 && b.x0+0.5f<a.x1 && a.y0+0.5f<b.y1 && b.y0+0.5f<a.y1;
}

static b32 grcwithin(GrcBox a, GrcBox b)  // a in b
{
    return a.x0>=b.x0-0.5f && a.y0>=b.y0-0.5f && a.x1<=b.x1+0.5f && a.y1<=b.y1+0.5f;
}

static b32 grcin(Graph *g, i32 end, i32 group)  // at any depth
{
    i32 at = end<0 ? g->groups[~end].parent : g->nodes[end].group;
    for (; at>=0 && at!=group; at = g->groups[at].parent) {}
    return at == group;
}

// Whether a link runs through box b, less a border of e.
static b32 grcthrough(GraphLink *l, GrcBox b, f32 e)
{
    b.x0 += e;
    b.y0 += e;
    b.x1 -= e;
    b.y1 -= e;
    for (i32 i = 1; i < l->npts; i++) {
        ChartPt p  = l->pts[i-1];
        ChartPt q  = l->pts[i];
        f32     t0 = 0;  // the part of it that is inside
        f32     t1 = 1;
        for (i32 k = 0; k < 2; k++) {
            f32 at = k ? p.y : p.x;
            f32 d  = k ? q.y-p.y : q.x-p.x;
            f32 lo = k ? b.y0 : b.x0;
            f32 hi = k ? b.y1 : b.x1;
            if (d == 0) {
                t1 = at<=lo || at>=hi ? -1 : t1;
            } else {
                f32 u = (lo - at)/d;
                f32 v = (hi - at)/d;
                t0 = dgmax(t0, dgmin(u, v));
                t1 = dgmin(t1, dgmax(u, v));
            }
        }
        if (t1-t0 > 1e-5f) {
            return 1;
        }
    }
    return 0;
}

static f32 grcaway(ChartPt p, ChartPt a, ChartPt b)  // p from the line a to b
{
    f32 dx = b.x - a.x;
    f32 dy = b.y - a.y;
    f32 l  = dx*dx + dy*dy;
    f32 t  = l>0 ? ((p.x-a.x)*dx + (p.y-a.y)*dy)/l : 0;
    t = dgmin(dgmax(t, 0), 1);
    return (f32)pdflen(p.x-a.x-t*dx, p.y-a.y-t*dy);
}

static f32 grcfar(ChartPt p, GraphLink *l)  // from a link
{
    f32 r = 1e9f;
    for (i32 i = 1; i < l->npts; i++) {
        r = dgmin(r, grcaway(p, l->pts[i-1], l->pts[i]));
    }
    return r;
}

// How far a point is from the outline of one of a link's ends: less than 0
// inside it.
static f32 grcoff(Graph *g, i32 end, ChartPt p)
{
    GrcBox  b      = grcbox(g, end);
    ChartPt box[4] = {{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}};
    i32     n      = end<0 ? 0 : g->nodes[end].noutline;
    f32     r      = 1e9f;
    b32     in     = 0;
    for (i32 i = 0; i < (n ? n : 4); i++) {
        ChartPt u = n ? g->nodes[end].outline[i]         : box[i];
        ChartPt v = n ? g->nodes[end].outline[(i + 1)%n] : box[(i + 1)%4];
        if (n) {
            u.x += (f32)g->nodes[end].x;
            u.y += (f32)g->nodes[end].y;
            v.x += (f32)g->nodes[end].x;
            v.y += (f32)g->nodes[end].y;
        }
        r   = dgmin(r, grcaway(p, u, v));
        in ^= (u.y>p.y)!=(v.y>p.y) && p.x<u.x + (p.y - u.y)*(v.x - u.x)/(v.y - u.y);
    }
    return in ? -r : r;
}

// Whether a link goes in there, by more than its curve may take of a corner.
static b32 grcinto(Graph *g, GraphLink *l, i32 end)
{
    for (i32 i = 1; i < l->npts; i++) {
        ChartPt p = l->pts[i-1];
        ChartPt q = l->pts[i];
        for (i32 k = 0; k <= 8; k++) {
            f32 t = (f32)k/8;
            if (grcoff(g, end, {p.x + (q.x - p.x)*t, p.y + (q.y - p.y)*t}) < -3) {
                return 1;
            }
        }
    }
    return 0;
}

// Whether the whole of link a runs along b.
static b32 grcalong(GraphLink *a, GraphLink *b)
{
    for (i32 i = 1; i < a->npts; i++) {
        ChartPt p = a->pts[i-1];
        ChartPt q = a->pts[i];
        for (i32 k = 0; k <= 8; k++) {
            f32 t = (f32)k/8;
            if (grcfar({p.x + (q.x - p.x)*t, p.y + (q.y - p.y)*t}, b) > 0.5f) {
                return 0;
            }
        }
    }
    return a->npts>0 && b->npts>0;
}

static b32 grcnone(Graph *g, GraphLink *l)  // one end is in the other: it has no way
{
    return (l->from<0 && grcin(g, l->to, ~l->from)) || (l->to<0 && grcin(g, l->from, ~l->to));
}

// The way the links run in each group, after that outside of all.
static i32 *grcflows(Arena *a, Graph *g)
{
    i32 *dirs = alloc<i32>(a, g->ngroups+1);
    dirs[0] = g->dir;
    for (i32 i = 0; i < g->ngroups; i++) {
        b32 own = g->groups[i].dir != GD_SAME;
        for (i32 k = 0; k<g->nlinks && own; k++) {
            GraphLink *l = g->links + k;
            own = grcnone(g, l) || grcin(g, l->from, i)==grcin(g, l->to, i);
        }
        dirs[i+1] = own ? g->groups[i].dir : dirs[g->groups[i].parent+1];
    }
    return dirs;
}

// Where a link's end is on its box, and how that is headed.
struct GrcEnd {
    GrPt at;    // as the flow has it
    i32  end;
    b32  low;   // on the box's lower side
    i32  room, wide;
    b32  lead;
};

static GrcEnd grcend(Graph *g, i32 *dirs, GraphLink *l, b32 last)
{
    GrcEnd  r   = {};
    ChartPt p   = l->pts[last ? l->npts-1 : 0];
    ChartPt q   = l->pts[last ? l->npts-2 : 1];
    r.end  = last ? l->to : l->from;
    r.room = last ? l->room1 : l->room0;
    r.wide = last ? l->wide1 : l->wide0;
    r.lead = last ? l->lead1 : l->lead0;
    i32 in  = r.end<0 ? g->groups[~r.end].parent : g->nodes[r.end].group;
    i32 dir = dirs[in+1];
    r.at  = grflow(dir, p.x, p.y);
    r.low = grflow(dir, q.x-p.x, q.y-p.y).y > 0;
    return r;
}

// Whether a link runs straight on from an end, for the length of what is
// drawn there. A loop's ends are at the side of its box, and need do so only
// if that is as long as graphends says.
static b32 grcstraight(Graph *g, i32 *dirs, GraphLink *l, b32 last)
{
    GrcEnd e   = grcend(g, dirs, l, last);
    i32    in  = e.end<0 ? g->groups[~e.end].parent : g->nodes[e.end].group;
    if (l->from == l->to) {
        GraphNode *n = e.end<0 ? 0 : g->nodes + e.end;
        if (!n || n->loops>(dirs[in+1]>=GD_LR ? n->w : n->h)) {
            return 1;
        }
    }
    for (i32 i = 1; i < l->npts; i++) {
        ChartPt p   = l->pts[last ? l->npts-1-i : i];
        GrPt    q   = grflow(dirs[in+1], p.x, p.y);
        f64     off = l->from==l->to ? q.y - e.at.y : q.x - e.at.x;
        f64     far = l->from==l->to ? q.x - e.at.x : q.y - e.at.y;
        far = far<0 ? -far : far;
        off = off<0 ? -off : off;
        if (far > e.room-0.5) {
            return off*e.room < 0.5*far;  // where that ends
        } else if (off > 0.5) {
            break;
        }
    }
    return 0;
}

// The first link that has an end where another's is too near for what is
// drawn at both, though the side of the box has the room, or -1.
static i32 grcnear(Arena a, Graph *g, i32 *dirs)
{
    GrcEnd *ends = alloc<GrcEnd>(&a, 2*(iz)g->nlinks);
    for (i32 i = 0; i < 2*g->nlinks; i++) {
        GraphLink *l = g->links + i/2;
        ends[i].end = g->nnodes;  // none
        if (l->npts && l->from!=l->to) {
            ends[i] = grcend(g, dirs, l, i&1);
        }
    }
    for (i32 i = 0; i < 2*g->nlinks; i++) {
        GrcEnd    *e = ends + i;
        GraphNode *n = e->end>=0 && e->end<g->nnodes ? g->nodes + e->end : 0;
        if (!n || n->noutline) {
            continue;
        }
        i32 w = dirs[n->group+1]>=GD_LR ? n->h : n->w;
        for (i32 k = 0; k<i && n->ends[e->low]-GR_ENDGAP+2*GR_CORNER<=w; k++) {
            GrcEnd *o = ends + k;
            f64     d = o->at.x<e->at.x ? e->at.x-o->at.x : o->at.x-e->at.x;
            if (o->end==e->end && !o->low==!e->low && d<(e->wide + o->wide)/2.0-1.5) {
                return i/2;
            }
        }
    }
    return -1;
}

// The first node that has more or less at links' ends on a side than
// graphends says, or -1.
static i32 grcside(Arena a, Graph *g, i32 *dirs)
{
    i32 *ends = alloc<i32>(&a, 2*(iz)g->nnodes);
    i32 *n    = alloc<i32>(&a, 2*(iz)g->nnodes);  // on each side
    i32 *mark = alloc<i32>(&a, 2*(iz)g->nnodes);  // that have something beside them
    i32  r    = -1;
    for (i32 i = 0; i < 2*g->nlinks; i++) {
        GraphLink *l    = g->links + i/2;
        i32        end  = i&1 ? l->to : l->from;
        i32        more = i&1 ? l->more1 : l->more0;
        if (l->npts && l->from!=l->to && end>=0) {
            GrcEnd e    = grcend(g, dirs, l, i&1);
            i32    side = 2*end + !!e.low;
            ends[side] += grmax(e.wide, GR_ENDGAP) + more;
            mark[side] += more > 0;
            n[side]++;
        }
    }
    for (i32 i = 0; i<2*g->nnodes && r<0; i++) {
        i32 want = ends[i] + (n[i]>1 ? mark[i]*GR_PAST : 0);
        r = want!=g->nodes[i/2].ends[i%2] ? i/2 : r;
    }
    return r;
}

// What is wrong with where what is beside a link's end goes, else empty. A
// side that has less room than is asked for there, which is graphends' for
// a node, doesn't count.
static Str grcends(Arena a, Graph *g, i32 *dirs, i32 link, b32 last)
{
    GraphLink *l      = g->links + link;
    i32        end    = last ? l->to : l->from;
    i32        thing  = grthing(g, end);
    i32        things = g->nnodes + g->ngroups;
    GrRect     r      = grbeside(l, last);
    GrcBox     b      = {(f32)r.x0, (f32)r.y0, (f32)r.x1, (f32)r.y1};
    GrcBox     own    = grcbox(g, end);
    b32        flat   = dirs[1 + (end<0 ? g->groups[~end].parent : g->nodes[end].group)] >= GD_LR;
    f32        side   = flat ? own.y1-own.y0 : own.x1-own.x0;
    i32        ends   = 0;
    GrcEnd     e      = grcend(g, dirs, l, last);
    i32        its    = grmax(e.wide, GR_ENDGAP) + grpast(last ? l->more1 : l->more0);
    b32        after  = last ? l->after1 : l->after0;
    f32        room   = after ? (f32)GR_PAST - 1 : 1 - (f32)GR_PAST;  // up to the next
    GrcBox     past   = b;
    (flat ? after ? past.y1 : past.y0 : after ? past.x1 : past.x0) += room;
    if (l->from == l->to) {
        if (end<0 || (f32)g->nodes[end].loops>(flat ? own.x1-own.x0 : own.y1-own.y0)) {
            return {};
        }
    }
    for (i32 i = 0; i < 2*g->nlinks; i++) {
        GraphLink *o = g->links + i/2;
        if (o->npts && o->from!=o->to && end==(i&1 ? o->to : o->from)) {
            GrcEnd f = grcend(g, dirs, o, i&1);
            ends += !f.low==!e.low ? grmax(f.wide, GR_ENDGAP) + grpast(i&1 ? o->more1 : o->more0) : 0;
        }
    }
    if (l->from!=l->to && (f32)(ends - GR_ENDGAP + 2*GR_CORNER)>side && ends>its) {
        return {};
    }
    if (!grcwithin(b, {0, 0, (f32)g->w, (f32)g->h})) {
        return "what is beside a link's end is outside";
    }
    for (i32 k = 0; k < things; k++) {
        i32         v = k<g->nnodes ? k : ~(k - g->nnodes);
        GraphGroup *p = v<0 && k!=thing && grcin(g, end, ~v) ? g->groups + ~v : 0;
        if (!p && grcover(b, grcbox(g, v))) {
            return "what is beside a link's end is over a box";
        } else if (p && !grcwithin(b, grcbox(g, v))) {
            return "what is beside a link's end leaves its group";
        } else if (p && p->titlew>0 && p->titleh>0 &&
                   grcover(b, {(f32)p->titlex, (f32)p->titley, (f32)(p->titlex + p->titlew),
                               (f32)(p->titley + p->titleh)})) {
            return "what is beside a link's end is over a title";
        }
        for (i32 j = 0; j < 2; j++) {
            GrcSide s = grcbeside(g, k, j);
            if (s.ok && grcover(b, s.b)) {
                return "what is beside a link's end is over what is beside a box";
            }
        }
    }
    for (i32 k = 0; k < g->nlinks; k++) {
        GraphLink *o = g->links + k;
        if (!o->npts) {
            continue;
        } else if (grcthrough(o, b, 1)) {
            return "a link runs over what is beside another's end";
        } else if (o->labelw>0 && o->labelh>0 && grcover(b, grclabel(o))) {
            return "a label is over what is beside a link's end";
        }
        for (i32 j = 0; j<2 && k!=link && l->from!=l->to && o->from!=o->to; j++) {
            GrcEnd f = grcend(g, dirs, o, j);
            if (f.end==end && !f.low==!e.low && grcthrough(o, past, 1)) {
                return "what is beside a link's end is as near to another's";
            }
        }
        for (i32 j = 0; j < 2; j++) {
            if ((k!=link || j!=last) && (j ? o->more1 : o->more0)) {
                GrRect s = grbeside(o, j);
                if (grcover(b, {(f32)s.x0, (f32)s.y0, (f32)s.x1, (f32)s.y1})) {
                    return "what is beside two links' ends overlaps";
                }
            }
        }
    }
    return {};
}

// What is wrong with a graph that has been laid out, and where, else empty.
static Str grcheck(Arena *a, Graph *g)
{
    Arena  tmp  = *a;
    i32   *dirs = grcflows(&tmp, g);
    Str    bad  = {};
    i32    at   = 0;  // what is wrong
    i32    by   = 0;  // and with what
    GrcBox all  = {0, 0, (f32)g->w, (f32)g->h};
    graphends(tmp, g);
    for (i32 i = 0; i<g->nnodes+g->ngroups && !bad.len; i++) {
        i32    u = i<g->nnodes ? i : ~(i - g->nnodes);
        GrcBox b = grcbox(g, u);
        at  = u;
        bad = grcwithin(b, all) ? Str("") : Str("a box is outside");
        for (i32 k = 0; k<i && !bad.len; k++) {
            i32 v  = k<g->nnodes ? k : ~(k - g->nnodes);
            b32 in = u<0 && grcin(g, v, ~u);
            by = v;
            if (in || (v<0 && grcin(g, u, ~v))) {
                bad = grcwithin(grcbox(g, in ? v : u), grcbox(g, in ? u : v)) ? bad : Str("a box leaves its group");
            } else if (grcover(b, grcbox(g, v))) {
                bad = "two boxes overlap";
            }
        }
        if (u<0 && !bad.len) {
            GraphGroup *p     = g->groups + ~u;
            GrcBox      title = {(f32)p->titlex, (f32)p->titley, (f32)(p->titlex + p->titlew),
                                 (f32)(p->titley + p->titleh)};
            b32         some  = p->titlew>0 && p->titleh>0;
            bad = !some || grcwithin(title, b) ? bad : Str("a title leaves its group");
            for (i32 k = 0; some && k<g->nnodes+g->ngroups && !bad.len; k++) {
                i32 v = k<g->nnodes ? k : ~(k - g->nnodes);
                bad = grcin(g, v, ~u) && grcover(title, grcbox(g, v)) ? Str("a title is over a box") : bad;
            }
        }
    }
    for (i32 i = 0; i<2*(g->nnodes+g->ngroups) && !bad.len; i++) {
        GrcSide s = grcbeside(g, i/2, i%2);
        if (!s.ok) {
            continue;
        }
        i32    u    = i/2<g->nnodes ? i/2 : ~(i/2 - g->nnodes);
        b32    flat = dirs[1 + (u<0 ? g->groups[~u].parent : g->nodes[u].group)] >= GD_LR;
        GrcBox b    = grcbox(g, u);
        f32    gap  = flat ? (i%2 ? s.b.y0-b.y1 : b.y0-s.b.y1) : i%2 ? s.b.x0-b.x1 : b.x0-s.b.x1;
        f32    off  = flat ? s.b.x0+s.b.x1-b.x0-b.x1 : s.b.y0+s.b.y1-b.y0-b.y1;
        at  = u;
        bad = !grcwithin(s.b, all)      ? Str("what is beside a box is outside")   :
              gap < GR_SIDEGAP-1        ? Str("what is beside a box is too near")  :
              off<-2 || off>2           ? Str("what is beside a box isn't level")  : bad;
        for (i32 k = 0; k<g->nnodes+g->ngroups && !bad.len; k++) {
            i32         v = k<g->nnodes ? k : ~(k - g->nnodes);
            GraphGroup *p = v<0 && grcin(g, u, ~v) ? g->groups + ~v : 0;
            by = v;
            if (!p) {
                bad = grcover(s.b, grcbox(g, v)) ? Str("what is beside a box is over another") : bad;
            } else if (!grcwithin(s.b, grcbox(g, v))) {
                bad = "what is beside a box leaves its group";
            } else if (p->titlew>0 && p->titleh>0) {
                GrcBox title = {(f32)p->titlex, (f32)p->titley, (f32)(p->titlex + p->titlew),
                                (f32)(p->titley + p->titleh)};
                bad = grcover(s.b, title) ? Str("what is beside a box is over a title") : bad;
            }
            for (i32 j = 0; j<2 && 2*k+j<i; j++) {
                GrcSide o = grcbeside(g, k, j);
                bad = o.ok && grcover(s.b, o.b) ? Str("what is beside two boxes overlaps") : bad;
            }
        }
    }
    for (i32 i = 0; i<g->nlinks && !bad.len; i++) {
        GraphLink *l     = g->links + i;
        b32        label = l->labelw>0 && l->labelh>0;
        b32        loop  = l->from == l->to;
        b32        none  = !loop && grcnone(g, l);
        GrcBox     lb    = grclabel(l);
        at = i;
        if (none || l->hidden) {
            bad = l->npts ? Str("a link is drawn that isn't to be") : bad;
            continue;
        } else if (l->npts < 2) {
            bad = "a link has no way";
            break;
        } else if (label && !grcwithin(lb, all)) {
            bad = "a label is outside";
            break;
        }
        for (i32 k = 0; k < l->npts; k++) {
            GrcBox p = {l->pts[k].x, l->pts[k].y, l->pts[k].x, l->pts[k].y};
            bad = grcwithin(p, all) ? bad : Str("a link is outside");
        }
        if (grcoff(g, l->from, l->pts[0])>1 || grcoff(g, l->to, l->pts[l->npts-1])>1) {
            bad = "a link's end is off its box";
        } else if (grcinto(g, l, l->from) || grcinto(g, l, l->to)) {
            bad = "a link runs into its box";
        } else if ((l->lead0 && !grcstraight(g, dirs, l, 0)) || (l->lead1 && !grcstraight(g, dirs, l, 1))) {
            bad = "a link doesn't lead straight into its box";
        }
        for (i32 k = 0; k<2*(g->nnodes+g->ngroups) && !bad.len; k++) {
            GrcSide s = grcbeside(g, k/2, k%2);
            by  = k/2;
            bad = s.ok && grcthrough(l, s.b, 1) ? Str("a link runs over what is beside a box") : bad;
            bad = s.ok && label && grcover(lb, s.b) ? Str("a label is over what is beside a box") : bad;
        }
        for (i32 k = 0; k<g->nnodes+g->ngroups && !bad.len; k++) {
            i32    v    = k<g->nnodes ? k : ~(k - g->nnodes);
            b32    ends = v==l->from || v==l->to;
            b32    from = v<0 && grcin(g, l->from, ~v);
            b32    to   = v<0 && grcin(g, l->to, ~v);
            GrcBox b    = grcbox(g, v);
            by = v;
            if (from && to) {
                GrcBox p = {l->pts[0].x, l->pts[0].y, l->pts[0].x, l->pts[0].y};
                for (i32 j = 0; j < l->npts; j++) {
                    p.x0 = dgmin(p.x0, l->pts[j].x);
                    p.y0 = dgmin(p.y0, l->pts[j].y);
                    p.x1 = dgmax(p.x1, l->pts[j].x);
                    p.y1 = dgmax(p.y1, l->pts[j].y);
                }
                bad = !grcwithin(p, b) || (label && !grcwithin(lb, b)) ? Str("a link leaves its group") : bad;
            } else if (!from && !to) {
                bad = !ends && grcthrough(l, b, 1) ? Str("a link runs over a box") : bad;
                bad = label && grcover(lb, b) ? Str("a label is over a box") : bad;
            } else if (label && grcover(lb, b) && !grcwithin(lb, b)) {
                bad = "a label is on a border";
            }
        }
        f32 away = label ? grcfar({(f32)l->labelx, (f32)l->labely}, l) : 0;
        bad = bad.len || away<=(loop ? dgmax(lb.x1-lb.x0, lb.y1-lb.y0)/2+8 : 6.0f) ? bad : Str("a label is off its link");
        for (i32 k = 0; k<g->nlinks && !bad.len; k++) {
            GraphLink *o     = g->links + k;
            b32        other = o->labelw>0 && o->labelh>0 && o->npts;
            by = k;
            if (k == i) {
                continue;
            } else if (other && grcthrough(l, grclabel(o), 2)) {
                bad = "a link runs over another's label";
            } else if (other && label && grcover(lb, grclabel(o))) {
                bad = "two labels overlap";
            } else if (grcalong(l, o)) {
                bad = "a link runs along another";
            }
        }
    }
    if (!bad.len) {
        at  = grcside(tmp, g, dirs);
        bad = at<0 ? bad : Str("links end on another side than was said");
    }
    if (!bad.len) {
        at  = grcnear(tmp, g, dirs);
        bad = at<0 ? bad : Str("a link's end is too near another's");
    }
    for (i32 i = 0; i<2*g->nlinks && !bad.len; i++) {
        GraphLink *l = g->links + i/2;
        at  = i/2;
        by  = i%2;
        bad = l->npts && (by ? l->more1 : l->more0) ? grcends(tmp, g, dirs, at, by) : bad;
    }
    if (bad.len) {
        Buf b(a, 64);
        print(&b, bad);
        print(&b, ", ");
        print(&b, (i64)at);
        print(&b, " by ");
        print(&b, (i64)by);
        bad = finish(&b);
    }
    return bad;
}

struct GrcGen {
    u64 rng;
};

static i32 grcpick(GrcGen *g, i32 n)  // 0 to n-1
{
    g->rng = g->rng*0x3243f6a8885a308du + 1;
    return (i32)((g->rng >> 33) % (u64)n);
}

// Outlines that aren't boxes: a diamond, and an octagon for a circle.
static ChartPt *grcoutline(Arena *a, i32 w, i32 h, b32 round)
{
    static struct { i32 x, y; } const pts[] = {
        {-100, -41}, {-41, -100}, {41, -100}, {100, -41}, {100, 41}, {41, 100}, {-41, 100}, {-100, 41},
        {0, -100}, {100, 0}, {0, 100}, {-100, 0},
    };
    i32      n = round ? 8 : 4;
    ChartPt *r = alloc<ChartPt>(a, n);
    for (i32 i = 0; i < n; i++) {
        r[i].x = (f32)(w*pts[i+(round ? 0 : 8)].x)/200;
        r[i].y = (f32)(h*pts[i+(round ? 0 : 8)].y)/200;
    }
    return r;
}

// A random graph: cycles, loops, links side by side, labels, parts that
// nothing joins, groups in groups with links to and from them, some of
// which run from a group to what is in it and have no way. In some, links
// lead straight into boxes, which have the room for that, and things stand
// beside those.
static Graph grcrandom(Arena *a, u64 seed)
{
    GrcGen  gen = {seed*0x9e3779b97f4a7c15u + 1};
    GrcGen *r   = &gen;
    Graph   g   = {};
    i32     big  = grcpick(r, 8) ? 12 : 40;
    b32     slim = !grcpick(r, 4);
    g.dir     = grcpick(r, 4);
    g.maxw    = grcpick(r, 3) ? 0 : 300 + 100*grcpick(r, 6);
    g.steps   = 4000000;
    g.nnodes  = 1 + grcpick(r, big);
    g.ngroups = grcpick(r, 3) ? grcpick(r, 7) : 0;
    g.nlinks  = grcpick(r, 2*big);
    g.nodes   = alloc<GraphNode>(a, g.nnodes+g.ngroups);  // a group may need one
    g.groups  = alloc<GraphGroup>(a, g.ngroups);
    g.links   = alloc<GraphLink>(a, g.nlinks);
    for (i32 i = 0; i < g.ngroups; i++) {
        GraphGroup *p = g.groups + i;
        p->parent = grcpick(r, 2) ? grcpick(r, i+1)-1 : -1;
        p->dir    = grcpick(r, 3) ? (i32)GD_SAME : grcpick(r, 4);
        p->titlew = !grcpick(r, 5) ? 0 : 10 + grcpick(r, grcpick(r, 4) ? 150 : 500);
        p->titleh = p->titlew ? 16*(1 + !grcpick(r, 6)) : 0;
    }
    for (i32 i = 0; i < g.nnodes; i++) {
        GraphNode *n     = g.nodes + i;
        i32        shape = grcpick(r, 8);
        n->group = g.ngroups && grcpick(r, 10)<7 ? grcpick(r, g.ngroups) : -1;
        n->w     = 16 + grcpick(r, slim ? 40 : 180);
        n->h     = 16 + grcpick(r, 50);
        if (shape == 0) {
            n->bar = 1;
            n->w   = 60;
            n->h   = 8;
        } else if (shape < 3) {
            n->noutline = shape==1 ? 8 : 4;
            n->h       *= 2;
            n->outline  = grcoutline(a, (n->w + 1) & ~1, (n->h + 1) & ~1, shape==1);
        }
    }
    for (i32 i = 0; i < g.ngroups; i++) {  // none is empty
        b32 some = 0;
        for (i32 k = 0; k < g.nnodes; k++) {
            some |= g.nodes[k].group == i;
        }
        for (i32 k = i+1; k < g.ngroups; k++) {
            some |= g.groups[k].parent == i;
        }
        if (!some) {
            GraphNode *n = g.nodes + g.nnodes++;
            n->w     = 40;
            n->h     = 30;
            n->group = i;
        }
    }
    for (i32 i = 0; i < g.nlinks; i++) {
        GraphLink *l = g.links + i;
        l->from   = grcpick(r, g.nnodes);
        l->to     = grcpick(r, 3) ? grmin(l->from + grcpick(r, 6), g.nnodes-1) : grcpick(r, g.nnodes);
        l->from   = g.ngroups && !grcpick(r, 12) ? ~grcpick(r, g.ngroups) : l->from;
        l->to     = g.ngroups && !grcpick(r, 12) ? ~grcpick(r, g.ngroups) : l->to;
        l->to     = grcpick(r, l->from<0 ? 3 : 15) ? l->to : l->from;
        l->minlen = grcpick(r, 5) ? 1 : grcpick(r, 4);
        l->hidden = !grcpick(r, 15);
        l->labelw = grcpick(r, 3) ? 0 : 8 + grcpick(r, 120);
        l->labelh = l->labelw ? 14*(1 + !grcpick(r, 5)) : 0;
        l->room0  = grcpick(r, 4) ? 0 : 12 + grcpick(r, 20);
        l->room1  = 12;
        l->wide0  = l->room0 ? 10 + grcpick(r, 20) : 0;
        l->wide1  = 10;
    }

    GrcGen gen2 = {seed*0x9e3779b97f4a7c15u + 2};
    r = &gen2;
    b32 marks = !grcpick(r, 4);
    b32 sides = !grcpick(r, 4);
    for (i32 i = 0; i<g.nlinks && marks; i++) {
        GraphLink *l = g.links + i;
        GraphNode *n0   = l->from<0 ? 0 : g.nodes + l->from;
        GraphNode *n1   = l->to<0 ? 0 : g.nodes + l->to;
        b32        box0 = n0 && !n0->noutline && !n0->bar;
        b32        box1 = n1 && !n1->noutline && !n1->bar;
        l->more0 = grcpick(r, 2) || !box0 ? 0 : 5 + grcpick(r, 60);
        l->more1 = grcpick(r, 2) || !box1 ? 0 : 5 + grcpick(r, 60);
        l->lead0 = l->more0 || (!grcpick(r, 3) && box0);
        l->lead1 = l->more1 || (!grcpick(r, 3) && box1);
        l->room0 = l->lead0 ? 14 + grcpick(r, 10) : l->room0;
        l->room1 = l->lead1 ? 14 + grcpick(r, 10) : l->room1;
        l->wide0 = l->lead0 ? 8 + grcpick(r, 12) : l->wide0;
        l->wide1 = l->lead1 ? 8 + grcpick(r, 12) : l->wide1;
    }
    if (marks) {
        Arena tmp  = *a;
        i32  *dirs = grcflows(&tmp, &g);
        graphends(tmp, &g);
        for (i32 i = 0; i < g.nnodes; i++) {
            GraphNode *n    = g.nodes + i;
            b32        flat = dirs[n->group+1] >= GD_LR;
            i32        side = grmax(n->ends[0], n->ends[1]) - GR_ENDGAP + 2*GR_CORNER;
            if (!n->noutline && !n->bar) {
                (flat ? n->h : n->w) = grmax(flat ? n->h : n->w, side);
                (flat ? n->w : n->h) = grmax(flat ? n->w : n->h, n->loops);
            }
        }
    }
    for (i32 i = 0; i<2*(g.nnodes+g.ngroups) && sides; i++) {
        GraphSide *s = grsides(&g, i/2) + i%2;
        b32        is = !grcpick(r, 6);
        s->w = is ? 10 + grcpick(r, 100) : 0;
        s->h = is ? 10 + grcpick(r, 100) : 0;
    }
    return g;
}
