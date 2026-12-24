// Places boxes, the groups around them and the links between them
//
// A Graph comes with the sizes of its boxes, of its groups' titles and of
// its links' labels. graphlayout gives each box and group its place, and
// each link its way from box to box, its corners rounded. What they stand
// for, their text and their colors are the caller's (diagram.cpp).
//
// Boxes go in boxes: each group is laid out by itself, and is then one box
// of the group around it. A link that crosses a group's border is split
// there, at a port, so that each group is a flat graph, laid out in ranks
// along its flow, which is the way its links run:
//
//   1. The links that close a cycle are turned around (grturn).
//   2. Each box gets a rank, the links as short as can be in all (grrank).
//      A label takes a rank of its own, so with any the ranks double. A
//      link that passes ranks is a lane through them: one tall item, so
//      that it runs straight.
//   3. The items of each rank get an order in which few links cross, first
//      each group's by itself, from the innermost out (grorder), then all
//      groups' together (grsettle). Where links leave the choice, what a
//      box leads to is in the order of its links, and the rest in the
//      order given.
//   4. They get places across the flow, links as straight as can be
//      (gracross), and the ranks along it (gralong).
//
// Steps 2 and 4 are one problem, a network simplex (grsolve). Boxes that
// no link joins to the rest are set apart first, as if in groups without a
// border. Links are routed last: the gaps between boxes that a link's
// lanes leave in each group it passes make a corridor, and the shortest
// way through that is the link (grstring).
//
// So groups can't overlap, and no link runs over a box, another link's
// label or a group it has no end in. It may run over the title of one it
// enters: a title goes left, center or right, where fewest do, and the
// caller cuts what still does.
//
// Everything but the routes is in whole numbers, so it comes out the same
// everywhere. The work is counted in turns of the inner loops. The search
// for orders ends early when it gets long, and a graph that takes too many
// turns even so, or too much memory, has no layout: never an exit.
// Like chart.cpp, whose points and checked allocations it uses, this has no
// ImGui, no os_*, no libm, and nothing static that changes.
//
// After Gansner, Koutsofios, North and Vo, "A Technique for Drawing
// Directed Graphs" (1993), and Lee and Preparata's shortest paths (1984).
//
// This is free and unencumbered software released into the public domain.

enum : i32 {       // the way links run
    GD_SAME = -1,  // as in the group around it
    GD_TB, GD_BT, GD_LR, GD_RL,
};

struct GraphSide {      // room to keep beside a box or a group, or none
    i32 w, h;
    i32 x, y;           // out: its middle
};

// All sizes are from 0 to GR_SIZEMAX, and a box's at least 8.
struct GraphNode {
    i32       w, h;
    i32       group;     // what it is in, or -1
    b32       bar;       // to lie across the flow: w and h trade if they must
    ChartPt  *outline;   // where links end: a polygon around its middle,
    i32       noutline;  //   clockwise. None: its box
    i32       x, y;      // out: its middle
    GraphSide side[2];   // before and after it across the flow
    i32       ends[2];   // out: graphends' room
    i32       loops;
};

struct GraphGroup {     // with something in it
    i32 parent;         // of a lower index, or -1
    i32 dir;            // GD_*, its own only if no link crosses its border
    i32 titlew, titleh;
    i32 x0, y0, x1, y1; // out
    i32 titlex, titley; // out: its title's left and top
    GraphSide side[2];  // as a box's
};

struct GraphLink {
    i32      from, to;        // a node, or ~group, not one in the other
    i32      minlen;          // how many ranks on it leads, at least
    b32      hidden;          // it only holds its ends in place
    i32      labelw, labelh;  // both 0 for none
    i32      room0, room1;    // what is drawn at its ends: how far along it,
    i32      wide0, wide1;    //   how wide,
    i32      more0, more1;    //   and what is beside that, on one side
    b32      lead0, lead1;    // it runs straight on for all of that, as it
                              //   must beside more. Only at a node's box
    b32      after0, after1;  // out: that is right of it or below, but
                              //   beside a loop's end it is in the loop
    ChartPt *pts;             // out: from start to end, or none
    i32      npts;
    i32      labelx, labely;  // out: its label's middle
};

struct Graph {
    i32         dir;
    i32         maxw;     // no rank wider than this if it can be helped; 0: any
    i64         steps;    // the work it may take; out: what is left of that
    GraphNode  *nodes;
    i32         nnodes;
    GraphGroup *groups;
    i32         ngroups;
    GraphLink  *links;
    i32         nlinks;
    i32         w, h;     // out: everything is within 0,0 and this
};

enum : i32 {            // units
    GR_NODEGAP  = 25,   // between boxes of a rank
    GR_LANEGAP  = 12,   // beside a lane
    GR_PORTGAP  = 5,    // between links over a border
    GR_RANKGAP  = 32,   // between ranks
    GR_RANKFAR  = 40,   //   and where links between them would run flat
    GR_PAD      = 10,   // inside a border
    GR_TITLEPAD = 8,    // beside a title
    GR_TITLETOP = 4,    // above it
    GR_LANE     = 2,    // a lane's width
    GR_ENDGAP   = 10,   // between links' ends on a side of a box
    GR_PAST     = 8,    // from what is beside one to the next, whose it isn't
    GR_CORNER   = 6,    // from there to the box's corner
    GR_CLEAR    = 7,    // from a link to a box it passes, but where it turns
    GR_SIDEGAP  = 20,   // between a box and what is beside it
    GR_BEFORE   = 4,    // from a rank to where links may turn, at least
    GR_TURN     = 4,    // of a straight end for the curve after it
    GR_ASIDE    = 8,    // between two ranks' of those, at least
    GR_LOOPGAP  = 14,   // from a loop to where the next one may turn, at most
};

enum : i32 {
    GR_SIZEMAX = 1<<14,  // of a box, a label or anything else that is given
    GR_LENMAX  = 10,     // what a link's minlen is taken as at most
    GR_ONE     = 1<<16,  // a place in a rank is in parts of one
};


// The solver

struct GrArc {   // head is at least d past tail, and costs w a unit past it
    i32 tail, head;
    i32 d, w;
};

// A solution on its way: each node hangs from another by an arc that has no
// slack, all from one. An arc whose branch (all that hangs by it) would
// rather move away is let go.
struct GrSolve {
    GrArc *arcs;
    i32   *inat, *in;     // node v's arcs in: in[inat[v]] to in[inat[v+1]]
    i32   *outat, *out;
    i32   *y;
    i32   *pull;          // of a branch: the weight of its arcs out less in
    i32   *hold;          // the arc a node hangs by
    i32   *first, *last;  // what hangs from it, in order
    i32   *next, *prev;
    i32   *seen;          // the last search that found it
    i32   *branch;        // what the search found
    i32    nbranch;
    i32    nseen;         // searches
    b32    up;            // the branch moves up, away from what holds it
    i32    slack;         // how far
    i32    stop;          // and the arc that stops it there, or -1
};

static i32 grother(GrArc *a, i32 v)
{
    return a->tail + a->head - v;
}

static void grhang(GrSolve *s, i32 from, i32 v)
{
    i32 last = s->last[from];
    s->prev[v] = last;
    s->next[v] = -1;
    (last<0 ? s->first[from] : s->next[last]) = v;
    s->last[from] = v;
}

static void grdrop(GrSolve *s, i32 from, i32 v)
{
    i32 prev = s->prev[v];
    i32 next = s->next[v];
    (prev<0 ? s->first[from] : s->next[prev]) = next;
    (next<0 ? s->last[from]  : s->prev[next]) = prev;
}

// Finds v's branch and how far it can move. Returns the work done.
static i64 grbranch(GrSolve *s, i32 v)
{
    i64 work = 0;
    s->nseen++;
    s->nbranch = 0;
    s->branch[s->nbranch++] = v;
    s->seen[v] = s->nseen;
    for (i32 i = 0; i < s->nbranch; i++) {
        for (i32 k = s->first[s->branch[i]]; k >= 0; k = s->next[k]) {
            s->branch[s->nbranch++] = k;
            s->seen[k] = s->nseen;
        }
    }
    s->up    = s->arcs[s->hold[v]].tail == v;
    s->slack = 1<<30;
    s->stop  = -1;
    i32 *at   = s->up ? s->inat : s->outat;
    i32 *arcs = s->up ? s->in   : s->out;
    for (i32 i = 0; i < s->nbranch; i++) {
        i32 u = s->branch[i];
        work += 1 + at[u+1] - at[u];
        for (i32 k = at[u]; k < at[u+1]; k++) {
            GrArc *a     = s->arcs + arcs[k];
            i32    slack = s->y[a->head] - s->y[a->tail] - a->d;
            if (slack<s->slack && s->seen[grother(a, u)]!=s->nseen) {
                s->slack = slack;
                s->stop  = arcs[k];
            }
        }
    }
    return work;
}

// The places y of n nodes, from 0 on, with each of m arcs, which form no
// cycle, at least as long as it asks and the total cost the least there is.
// centered: what can move at no cost is in the middle of its way. There
// must be room for n more arcs. The work done is taken from steps. Returns
// 0 when that or the memory ran out.
static b32 grsolve(Arena tmp, i64 *steps, i32 n, GrArc *arcs, i32 m, b32 centered, i32 *y)
{
    i32 top  = n;  // one more node, before all others
    i32 all  = n + 1;
    iz  most = (iz)m + n;
    if (!fits(&tmp, (13*(iz)(all + 2) + 2*most)*(iz)sizeof(i32) + 64)) {
        return 0;
    }
    GrSolve s = {};
    s.arcs   = arcs;
    s.inat   = alloc<i32>(&tmp, all+2);
    s.outat  = alloc<i32>(&tmp, all+2);
    s.in     = alloc<i32>(&tmp, most);
    s.out    = alloc<i32>(&tmp, most);
    s.y      = alloc<i32>(&tmp, all);
    s.pull   = alloc<i32>(&tmp, all);
    s.hold   = alloc<i32>(&tmp, all);
    s.first  = alloc<i32>(&tmp, all);
    s.last   = alloc<i32>(&tmp, all);
    s.next   = alloc<i32>(&tmp, all);
    s.prev   = alloc<i32>(&tmp, all);
    s.seen   = alloc<i32>(&tmp, all);
    s.branch = alloc<i32>(&tmp, all);
    i32 *wait  = alloc<i32>(&tmp, all);  // arcs in that aren't accounted for
    i32 *queue = alloc<i32>(&tmp, all);

    for (i32 i = 0; i < m; i++) {
        wait[arcs[i].head]++;
    }
    for (i32 v = 0; v < n; v++) {
        if (!wait[v]) {
            arcs[m++] = {top, v, 0, 0};
            wait[v]++;
        }
    }
    for (i32 i = 0; i < m; i++) {
        s.outat[arcs[i].tail+2]++;
        s.inat[arcs[i].head+2]++;
        s.pull[arcs[i].tail] += arcs[i].w;
        s.pull[arcs[i].head] -= arcs[i].w;
    }
    for (i32 v = 1; v < all+2; v++) {
        s.outat[v] += s.outat[v-1];
        s.inat[v]  += s.inat[v-1];
    }
    for (i32 i = 0; i < m; i++) {
        s.out[s.outat[arcs[i].tail+1]++] = i;
        s.in[s.inat[arcs[i].head+1]++]   = i;
    }

    // To begin with, each as near the top as it can be, and hung from what
    // holds it there
    for (i32 v = 0; v < all; v++) {
        s.first[v] = s.last[v] = s.hold[v] = -1;
    }
    i32 nqueue = 0;
    queue[nqueue++] = top;
    for (i32 i = 0; i < nqueue; i++) {
        i32 v = queue[i];
        for (i32 k = s.outat[v]; k < s.outat[v+1]; k++) {
            i32 arc = s.out[k];
            i32 u   = arcs[arc].head;
            i32 at  = s.y[v] + arcs[arc].d;
            if (s.hold[u]<0 || at>s.y[u]) {
                s.y[u]    = at;
                s.hold[u] = arc;
            }
            if (!--wait[u]) {
                grhang(&s, grother(arcs+s.hold[u], u), u);
                queue[nqueue++] = u;
            }
        }
    }
    if (nqueue < all) {
        return 0;  // a cycle after all
    }
    for (i32 i = nqueue-1; i > 0; i--) {
        i32 v = queue[i];
        s.pull[grother(arcs+s.hold[v], v)] += s.pull[v];
    }
    *steps -= 4*(iz)all + 2*most;

    // Let go of arcs that cost anything, in turn
    for (i32 at = 0;;) {
        i32 v = -1;
        i32 k = 0;
        for (; k<n && v<0; k++) {
            i32 u = at+k<n ? at+k : at+k-n;
            v = arcs[s.hold[u]].tail==u ? (s.pull[u]<0 ? u : v) : (s.pull[u]>0 ? u : v);
        }
        *steps -= k;
        if (v < 0) {
            break;
        }
        at = v;
        *steps -= grbranch(&s, v);
        if (*steps<0 || s.stop<0) {
            return 0;
        }
        for (i32 i = 0; i < s.nbranch; i++) {
            s.y[s.branch[i]] += s.up ? -s.slack : s.slack;
        }
        i32 pull = s.pull[v];
        i32 from = grother(arcs+s.hold[v], v);
        i32 in   = s.up ? arcs[s.stop].head : arcs[s.stop].tail;  // its ends, in the
        i32 to   = grother(arcs+s.stop, in);                      // branch and not
        for (i32 x = from; x != top; x = grother(arcs+s.hold[x], x)) {
            s.pull[x] -= pull;
        }
        for (i32 x = to; x != top; x = grother(arcs+s.hold[x], x)) {
            s.pull[x] += pull;
        }

        // The branch hangs by that arc now, so what led from there to v
        // is the other way around
        i32 arc = s.stop;
        i32 was = 0;
        for (i32 x = in;;) {
            i32 hold = s.hold[x];
            i32 up   = grother(arcs+hold, x);
            i32 its  = s.pull[x];
            s.hold[x] = arc;
            s.pull[x] = pull - was;
            grdrop(&s, up, x);
            grhang(&s, to, x);
            if (x == v) {
                break;
            }
            arc = hold;
            was = its;
            to  = x;
            x   = up;
        }
    }

    if (centered) {
        for (i32 i = 1; i < nqueue; i++) {
            i32 v = queue[i];
            if (!s.pull[v]) {
                *steps -= grbranch(&s, v);
                i32 half = s.stop<0 ? 0 : s.slack/2;
                for (i32 k = 0; half && k<s.nbranch; k++) {
                    s.y[s.branch[k]] += s.up ? -half : half;
                }
            }
        }
    }
    for (i32 v = 0; v < n; v++) {
        y[v] = s.y[v];
    }
    return *steps >= 0;
}


// A layout under way

// What is in a rank of a box: a node or a box, a lane or a port. x is
// across the flow and y along it, whatever the flow's direction.
struct GrItem {
    i32 node;     // which it is, or -1
    i32 box;
    i32 w, h;     // even, so that its middle is whole
    i32 r0, r1;   // its ranks, one but for a lane
    i32 base;     // it is the pos[base + r - r0]th of rank r
    i32 x;        // its middle
    i32 shift;    // from there to its node's or box's: loops are beside it
    i32 over[2];  //   and how wide what is there is, left and right, if
                  //   links could run into it
    i32 label;    // a lane's rank that has its label, or -1
    i32 labelw;   //   and how wide it is there
};

struct GrStrand {  // a link in a box, between two items
    i32 link;
    i32 u, v;      // the upper and the lower
    i32 pu, pv;    // the ports it goes on from in them, or -1: it ends there
    i32 lane;      // or -1
    i32 minlen;
    i32 labelw;    // even
    i32 labelh;
    b32 weak;      // turned around, or to a port: it may as well bend
};

struct GrSeg {     // a strand from a rank to the next
    i32 u, v;
    i32 strand;
    i32 w;         // what it costs to bend it
    i32 rank;      // v's
    i32 fu, fv;    // where on them it ends, in parts of their place
    i32 ou, ov;    //   and from their middles
};

struct GrGap {     // what a link must pass: at y, from lo to hi
    f64 y, lo, hi;
};

struct GrPt { f64 x, y; };

struct GrHead {    // what a link goes to:
    i32 x;         // its middle, across the link
    i32 off;       // and how far from the middles of both things it runs
};

// The room that what is beside a link's end asks for if there is another.
static i32 grpast(i32 more)
{
    return more ? more + GR_PAST : 0;
}

struct GrEnd {     // where a link meets a node or a group, or its border
    i32    thing;
    b32    upper;  // the link leaves it, by its lower side
    i32    link;
    f64    x, y;   // its middle, as the flow has it
    f64    w, h;   // half its size
    GrHead turn;   // where the link is headed, for the ends' order
    f64    tip;    // where on the side it is, from the middle
    i32    wide;   // what is drawn there
    i32    more;   //   and what is beside it, on one side:
    b32    after;  //   after it, as the flow has them
    i32    lead;   // how far the link runs straight on there
    i32    nth;    // of so many on that side
    i32    of;
    GrGap *gap;    // where it goes on over a border, or 0: it ends
};

struct GrPort {    // where a link crosses a box's border
    i32 link;
    i32 box;
    i32 strand;    // the box's, from the port to
    i32 inner;     // the port it goes on from there, or -1
    i32 outer;     // and from here, or -1: the link runs in the box around
    b32 top;       // the link comes in, rather than goes out
    i32 place;     // where in the box it is by order, GR_ONE all across
    i32 off;       // where on the border, from the middle
    i64 key;       // the order wanted by the box around
    GrEnd end;     // where it is routed
};

struct GrBox {     // a group, a part no link joins to the others, or it all
    i32       parent;   // the box around it, or -1
    i32       item;     // which of its items it is
    i32       group;    // or -1: without a border
    i32       level;    // boxes around it
    i32       inset;    // and the borders' room on their sides
    b32       joined;   // to the box around it or to one in it, by links
    i32       dir;
    i32       n;        // nodes and boxes, the first of its items
    i32       nports;   //   then these
    i32       nitems;   //   then lanes
    GrItem   *items;
    GrStrand *strands;  // of the links that run in it, then of its ports
    i32       nlinks;
    i32       port0;    // its first port
    i32       last;     // the last rank. Ports are in it and in rank 0
    b32       labels;   // so even ranks are theirs
    GrSeg    *segs;     // by rank: segat[r] to segat[r+1]
    i32      *segat;
    i64       took;     // the steps to put them in an order
    i32      *order;    // items by rank: rankat[r] to rankat[r+1]
    i32      *rankat;
    i32      *labelh;   // the highest label of each rank
    i32      *bandy;    // each rank's top and height
    i32      *bandh;
    i32      *before;   // how far from it links may turn, above and below
    i32      *after;
    i32       x0, x1;   // its sides
    i32       w, h;     // its size, across and along
    f64       cx, cy;   // its middle on the page
};

struct GrWay {     // a link's
    i32    box;     // what it runs in, or -1: a loop, or not laid out
    i32    strand;
    i32    port[2]; // the first port past its upper and its lower end, or -1
    b32    back;    // its upper end is its last
    i32    next;    // the next loop beside the same thing, or -1
    i32    out;     // a loop: how far it keeps to its thing's side
    i32    lead;    //   its ends' length, from there on
    i32    reach;   //   how far out it goes
    i32    half;    //   and half its height
    GrGap *gaps;
    i32    ngaps;
    GrEnd  end[2];  // the upper and the lower
};

// Nodes and groups are things: node i is thing i, group i thing nnodes+i.
struct GrLay {
    Graph  *g;
    Arena  *a;       // for what lasts as long as the layout
    i64     steps;
    i64     spare;   // of those, what may go to look for better orders
    b32     failed;  // for want of room or of steps
    i32    *in;      // the box a thing is in
    i32    *item;    // which of its items it is
    i32    *loop;    // its first loop, or -1
    i32    *least;   // how wide it is with what is beside links' ends
    i32     nparts;  // boxes: all, the parts if there are several, groups
    GrBox  *boxes;
    i32     nboxes;
    GrPort *ports;
    i32     nports;
    GrWay  *ways;    // of each link
};

template<typename T>
static T *gralloc(GrLay *L, Arena *a, iz n)
{
    T *r = chartalloc<T>(a, n);
    L->failed |= !r;
    return r;
}

static i32 grmax(i32 a, i32 b) { return a>b ? a : b; }
static i32 grmin(i32 a, i32 b) { return a<b ? a : b; }

static i32 greven(i32 v)  // a size, rounded up
{
    return (v + 1) & ~1;
}

static b32 grflat(i32 dir)
{
    return dir==GD_LR || dir==GD_RL;
}

// A place as a flow has it, on the page.
static GrPt grpage(i32 dir, f64 x, f64 y)
{
    switch (dir) {
    case GD_BT: return {x, -y};
    case GD_LR: return {y, x};
    case GD_RL: return {-y, x};
    }
    return {x, y};
}

static GrPt grflow(i32 dir, f64 x, f64 y)  // and back
{
    switch (dir) {
    case GD_BT: return {x, -y};
    case GD_LR: return {y, x};
    case GD_RL: return {y, -x};
    }
    return {x, y};
}

static i32 grthing(Graph *g, i32 end)
{
    return end<0 ? g->nnodes + ~end : end;
}

static i32 graround(Graph *g, i32 thing)  // the group around a thing, or -1
{
    i32 k = thing - g->nnodes;
    return k<0 ? g->nodes[thing].group : g->groups[k].parent;
}

static i32 grfind(i32 *part, i32 i)
{
    for (; part[i] != i; i = part[i]) {
        part[i] = part[part[i]];
    }
    return i;
}

// The boxes, what is in each, and the ports links make in them.
static void grboxes(GrLay *L)
{
    Graph *g      = L->g;
    i32    things = g->nnodes + g->ngroups;
    i32   *part   = gralloc<i32>(L, L->a, things);
    i32   *nth    = gralloc<i32>(L, L->a, things);  // a part's number, plus one
    L->in   = gralloc<i32>(L, L->a, things);
    L->item = gralloc<i32>(L, L->a, things);
    L->loop = gralloc<i32>(L, L->a, things);
    L->ways = gralloc<GrWay>(L, L->a, g->nlinks);
    if (L->failed) {
        return;
    }

    for (i32 i = 0; i < things; i++) {
        part[i]    = i;
        L->loop[i] = -1;
        L->item[i] = -1;
    }
    for (i32 i = 0; i < g->nlinks; i++) {
        i32 ends[2] = {grthing(g, g->links[i].from), grthing(g, g->links[i].to)};
        for (i32 k = 0; k < 2; k++) {
            for (i32 up; (up = graround(g, ends[k])) >= 0; ends[k] = g->nnodes+up) {
                L->steps--;
            }
        }
        part[grfind(part, ends[0])] = grfind(part, ends[1]);
    }
    for (i32 i = 0; i < things; i++) {
        i32 at = i;
        for (i32 up; (up = graround(g, at)) >= 0; at = g->nnodes+up) {
            L->steps--;
        }
        i32 root = grfind(part, at);
        if (!nth[root]) {
            nth[root] = ++L->nparts;
        }
    }
    L->nparts = L->nparts>1 ? L->nparts : 0;

    L->nboxes = 1 + L->nparts + g->ngroups;
    L->boxes  = gralloc<GrBox>(L, L->a, L->nboxes);
    if (L->failed) {
        return;
    }
    L->boxes[0].parent = -1;
    L->boxes[0].group  = -1;
    L->boxes[0].dir    = g->dir;
    for (i32 i = 0; i < L->nparts; i++) {
        GrBox *b = L->boxes + 1 + i;
        b->group = -1;
        b->item  = L->boxes[0].n++;
        b->level = 1;
        b->dir   = g->dir;
    }
    for (i32 i = 0; i < things; i++) {  // a group is where the first thing in it is
        for (i32 at = i; at>=0 && L->item[at]<0;) {
            i32 around = graround(g, at);
            i32 in     = around>=0 ? 1+L->nparts+around : L->nparts ? nth[grfind(part, at)] : 0;
            L->in[at]   = in;
            L->item[at] = L->boxes[in].n++;
            at = around<0 ? -1 : g->nnodes+around;
        }
    }
    for (i32 i = 0; i < g->ngroups; i++) {
        GrBox *b = L->boxes + 1 + L->nparts + i;
        b->parent = L->in[g->nnodes+i];
        b->item   = L->item[g->nnodes+i];
        b->group  = i;
        b->level  = L->boxes[b->parent].level + 1;
        b->inset  = L->boxes[b->parent].inset + 2*GR_PAD;
    }

    for (i32 i = g->nlinks-1; i >= 0; i--) {
        i32    from = grthing(g, g->links[i].from);
        i32    to   = grthing(g, g->links[i].to);
        GrWay *w    = L->ways + i;
        w->box  = -1;
        w->next = -1;
        if (from == to) {
            w->next = g->links[i].hidden ? -1 : L->loop[from];
            L->loop[from] = g->links[i].hidden ? L->loop[from] : i;
            continue;
        }
        i32 at[2]    = {L->in[from], L->in[to]};
        i32 child[2] = {-1, -1};  // the boxes last left
        while (at[0] != at[1]) {
            i32 k = L->boxes[at[0]].level < L->boxes[at[1]].level;
            L->steps--;
            child[k] = at[k];
            at[k]    = L->boxes[at[k]].parent;
        }
        i32 item[2] = {child[0]<0 ? L->item[from] : L->boxes[child[0]].item,
                       child[1]<0 ? L->item[to]   : L->boxes[child[1]].item};
        if (item[0] == item[1]) {
            continue;  // one end is in the other: it has no way
        }
        w->box = at[0];
        L->boxes[w->box].nlinks++;
        for (i32 k = 0; k < 2; k++) {
            for (i32 b = L->in[k ? to : from]; b != w->box; b = L->boxes[b].parent) {
                L->boxes[b].nports++;
                L->boxes[b].joined = L->boxes[L->boxes[b].parent].joined = 1;
                L->nports++;
            }
        }
    }

    L->ports = gralloc<GrPort>(L, L->a, L->nports);
    i32 port = 0;
    for (i32 i = 0; i<L->nboxes && !L->failed; i++) {
        GrBox *b   = L->boxes + i;
        i32    own = b->group<0 ? (i32)GD_SAME : g->groups[b->group].dir;
        b->dir     = own!=GD_SAME && !b->nports ? own : i ? L->boxes[b->parent].dir : b->dir;
        b->port0   = port;
        port      += b->nports;
        b->nitems  = b->n + b->nports;
        b->items   = gralloc<GrItem>(L, L->a, (iz)b->n + b->nlinks + 2*(iz)b->nports);
        b->strands = gralloc<GrStrand>(L, L->a, (iz)b->nlinks + b->nports);
    }
    if (L->failed) {
        return;
    }
    for (i32 i = 0; i < things+L->nparts; i++) {
        b32     is = i < things;
        i32     b  = is ? 1+L->nparts+i-g->nnodes : 1+i-things;  // its own, if any
        GrItem *it = L->boxes[is ? L->in[i] : 0].items + (is ? L->item[i] : L->boxes[b].item);
        it->node = i<g->nnodes ? i : -1;
        it->box  = i<g->nnodes ? -1 : b;
    }
}

// Turns around the strands of a box's links that close a cycle, in a
// depth-first walk of its items in the order given, so that a loop starts
// with the one given first.
static void grturn(GrLay *L, GrBox *b)
{
    Arena tmp   = *L->a;
    i32   m     = b->nlinks;
    i32  *at    = gralloc<i32>(L, &tmp, b->n+2);  // the strands from each
    i32  *out   = gralloc<i32>(L, &tmp, m);
    i32  *state = gralloc<i32>(L, &tmp, b->n);    // 1 on the walk's way, 2 done
    i32  *stack = gralloc<i32>(L, &tmp, b->n);
    if (L->failed) {
        return;
    }
    for (i32 i = 0; i < m; i++) {
        at[b->strands[i].u+2]++;
    }
    for (i32 i = 2; i < b->n+2; i++) {
        at[i] += at[i-1];
    }
    for (i32 i = 0; i < m; i++) {
        out[at[b->strands[i].u+1]++] = i;
    }
    i32 *next = gralloc<i32>(L, &tmp, b->n);
    for (i32 i = 0; i<b->n && !L->failed; i++) {
        next[i] = at[i];
    }
    for (i32 root = 0; root<b->n && !L->failed; root++) {
        if (state[root]) {
            continue;
        }
        i32 n = 0;
        stack[n++]  = root;
        state[root] = 1;
        while (n) {
            i32 v = stack[n-1];
            if (next[v] == at[v+1]) {
                state[v] = 2;
                n--;
                continue;
            }
            GrStrand *s = b->strands + out[next[v]++];
            if (state[s->v] == 1) {
                s->weak = 1;
            } else if (!state[s->v]) {
                state[s->v] = 1;
                stack[n++]  = s->v;
            }
        }
    }
    for (i32 i = 0; i < m; i++) {
        GrStrand *s = b->strands + i;
        if (s->weak) {
            i32 u = s->u;
            s->u = s->v;
            s->v = u;
        }
    }
}

// Each link's strands, in the box it runs in and from each port on.
static void grstrands(GrLay *L)
{
    Graph *g    = L->g;
    i32   *nth  = gralloc<i32>(L, L->a, L->nboxes);
    for (i32 i = 0; i<g->nlinks && !L->failed; i++) {
        GraphLink *link = g->links + i;
        GrWay     *w    = L->ways + i;
        if (w->box < 0) {
            continue;
        }
        GrBox    *b = L->boxes + w->box;
        i32       ends[2];
        for (i32 k = 0; k < 2; k++) {
            i32 thing = grthing(g, k ? link->to : link->from);
            i32 in    = L->in[thing];
            ends[k] = L->item[thing];
            for (; in != w->box; in = L->boxes[in].parent) {
                ends[k] = L->boxes[in].item;
            }
        }
        w->strand = nth[w->box]++;
        GrStrand *s = b->strands + w->strand;
        s->link   = i;
        s->u      = ends[0];
        s->v      = ends[1];
        s->pu     = s->pv = s->lane = -1;
        s->minlen = grmin(grmax(link->minlen, 1), GR_LENMAX);
        s->labelw = greven(grflat(b->dir) ? link->labelh : link->labelw);
        s->labelh = greven(grflat(b->dir) ? link->labelw : link->labelh);
    }
    for (i32 i = 0; i<L->nboxes && !L->failed; i++) {
        grturn(L, L->boxes+i);
        nth[i] = 0;
    }
    for (i32 i = 0; i<g->nlinks && !L->failed; i++) {
        GrWay *w = L->ways + i;
        w->port[0] = w->port[1] = -1;
        if (w->box < 0) {
            continue;
        }
        GrStrand *run = L->boxes[w->box].strands + w->strand;
        w->back = run->weak;
        for (i32 k = 0; k < 2; k++) {   // its first end, then its last
            b32 lower = k != w->back;
            i32 thing = grthing(g, k ? g->links[i].to : g->links[i].from);
            i32 item  = L->item[thing];
            i32 prev  = -1;
            for (i32 in = L->in[thing]; in != w->box; in = L->boxes[in].parent) {
                GrBox    *b   = L->boxes + in;
                i32       j   = nth[in]++;
                i32       own = b->n + j;  // the port's item
                GrPort   *p   = L->ports + b->port0 + j;
                GrStrand *s   = b->strands + b->nlinks + j;
                p->link   = i;
                p->box    = in;
                p->strand = b->nlinks + j;
                p->inner  = prev;
                p->outer  = -1;
                p->top    = lower;
                s->link   = i;
                s->u      = lower ? own : item;
                s->v      = lower ? item : own;
                s->pu     = lower ? -1 : prev;
                s->pv     = lower ? prev : -1;
                s->lane   = -1;
                s->weak   = 1;
                if (prev < 0) {
                    w->port[lower] = b->port0 + j;
                } else {
                    L->ports[prev].outer = b->port0 + j;
                }
                prev = b->port0 + j;
                item = b->item;
            }
            (lower ? run->pv : run->pu) = prev;
        }
    }
}

struct GrSize { i32 w, h; };

// The room that a box's title takes, none if it has none.
static GrSize grtitle(GrLay *L, GrBox *b)
{
    GraphGroup *g = b->group<0 ? 0 : L->g->groups+b->group;
    GrSize      r = {};
    if (g && g->titlew>0 && g->titleh>0) {
        r.w = greven(g->titlew) + 2*GR_TITLEPAD + 2*GR_PAD;
        r.h = greven(g->titleh) + 6;
    }
    return r;
}

static GraphSide *grsides(Graph *g, i32 thing)  // a node, or a group after those
{
    return thing<g->nnodes ? g->nodes[thing].side : g->groups[thing-g->nnodes].side;
}

struct GrLoops {
    i32 w, h;
    b32 label;  // one has one
};

// The room that the loops of a thing w across the flow and h along it take
// beside it. They go around one another, and stay within its height unless
// a label inside one needs more. Each has its size kept in its way.
static GrLoops grloops(GrLay *L, i32 thing, b32 flat, i32 w, i32 h)
{
    GrLoops r    = {};
    i32     n    = 0;
    i32     out  = L->least[thing]>w ? (L->least[thing] - w)/2 + GR_TURN : 0;  // past what is
                                                                               // beside others' ends
    i32     lead = 8 + out;  // one for all, or an outer one would cross a label
    for (i32 i = L->loop[thing]; i >= 0; i = L->ways[i].next) {
        lead = grmax(lead, L->g->links[i].room0 + 2);
        lead = grmax(lead, L->g->links[i].room1 + 2);
        n++;
    }
    i32 step = grmin(grmax((h/2 - 2 - GR_CORNER)/grmax(1, n-1), 0), 6);
    i32 half = 0;
    i32 past = 0;  // that, with half of what is drawn at the ends of the last
    i32 k    = 0;
    for (i32 i = L->loop[thing]; i >= 0; i = L->ways[i].next) {
        GraphLink *g = L->g->links + i;
        GrWay     *y = L->ways + i;
        i32 wide   = grmax(g->wide0, g->wide1);
        i32 more   = grmax(g->more0, g->more1);
        b32 large  = wide>GR_ENDGAP || more;
        b32 label  = g->labelw>0 && g->labelh>0;
        i32 labelw = label ? greven(flat ? g->labelh : g->labelw) : 0;
        i32 labelh = label ? greven(flat ? g->labelw : g->labelh) : 0;
        half = grmax(half, 6 + k++*step);
        half = large ? grmax(half, past + wide/2 + more + (past && more ? GR_PAST/2 : 1)) : half;
        past = half + (wide + 1)/2;
        y->out   = out;
        y->lead  = lead;
        y->reach = grmax(r.w + grmin(lead, GR_LOOPGAP), lead) + 6;
        y->half  = half;
        r.w   = y->reach + 2 + labelw;
        r.h   = grmax(r.h, grmax(2*half, labelh));
        half  = grmax(half+2, label ? labelh/2+4 : 0);
        r.label |= label;
    }
    r.w += r.w & 1;
    return r;
}

// The sizes of what is in a box, as its flow has them.
static void grsizes(GrLay *L, GrBox *b)
{
    b32 flat = grflat(b->dir);
    for (i32 i = 0; i < b->n; i++) {
        GrItem *it    = b->items + i;
        i32     thing = -1;
        i32     w     = 0;
        i32     h     = 0;
        if (it->node >= 0) {
            GraphNode *node = L->g->nodes + it->node;
            thing = it->node;
            w     = greven(flat ? node->h : node->w);
            h     = greven(flat ? node->w : node->h);
            if (node->bar && w<h) {
                i32 swap = w;
                w = h;
                h = swap;
            }
        } else {
            GrBox *in = L->boxes + it->box;
            b32    as = grflat(in->dir) == flat;
            thing = in->group<0 ? -1 : L->g->nnodes+in->group;
            w     = as ? in->w : in->h;
            h     = as ? in->h : in->w;
        }
        b32 slant = it->node>=0 && L->g->nodes[it->node].noutline;
        i32 high  = h;
        i32 own   = w;
        w = grmax(w, thing<0 ? 0 : L->least[thing]);
        it->shift   = 0;
        it->over[0] = 0;
        it->over[1] = 0;
        if (thing>=0 && L->loop[thing]>=0) {
            GrLoops room = grloops(L, thing, flat, own, h);
            it->shift   = -room.w/2;
            it->over[1] = room.h>h || (slant && room.label) ? room.w : 0;
            w   += room.w;
            high = grmax(high, room.h);
        }
        for (i32 k = 0; k<2 && thing>=0; k++) {
            GraphSide *s  = grsides(L->g, thing) + k;
            i32        sw = s->w>0 && s->h>0 ? greven(flat ? s->h : s->w) + GR_SIDEGAP : 0;
            i32        sh = greven(flat ? s->w : s->h);
            if (sw) {
                it->over[k] += it->over[k] || sh>h || slant ? sw : 0;
                it->shift  += k ? -sw/2 : sw/2;
                w   += sw;
                high = grmax(high, sh);
            }
        }
        it->w = w;
        it->h = high;
    }
}

static i32 grwidth(GrItem *it, i32 rank)
{
    return rank==it->label ? it->labelw : it->w;
}

static i32 grlimit(GrLay *L, GrBox *b)  // how wide its ranks are to be at most; 0: any
{
    return grflat(b->dir) || !L->g->maxw ? 0 : grmax(L->g->maxw - b->inset, 1);
}

// Ranks for the nodes and boxes of a box, r of each, the ports before the
// first and after the last of them. If a rank is wider than limit (0: none
// is), those in it that no link joins fill rows, in the order given. If
// they are no more than a row, every second item goes to the next rank, and
// so on: of the ranks tried, those of which the widest is the narrowest.
static void grranks(GrLay *L, GrBox *b, i32 limit, i32 *r)
{
    enum : i32 { ROUNDS = 16 };
    Arena  tmp   = *L->a;
    i32    n     = b->n;
    i32    first = n;
    i32    last  = n + 1;
    i32    unit  = 1 + b->labels;
    i32    extra = limit>0 ? ROUNDS*n : 0;  // arcs that make a rank narrower
    i32    m     = 0;
    GrArc *arcs  = gralloc<GrArc>(L, &tmp, 3*(iz)n + 3 + b->nlinks + b->nports + extra);
    i32   *y     = gralloc<i32>(L, &tmp, n+2);
    i32   *tied  = gralloc<i32>(L, &tmp, n);
    if (L->failed) {
        return;
    }
    for (i32 i = 0; i < n; i++) {
        arcs[m++] = {first, i, 0, 0};
    }
    for (i32 i = 0; i < n; i++) {
        arcs[m++] = {i, last, 0, 0};
    }
    for (i32 i = 0; i < b->nlinks+b->nports; i++) {
        GrStrand *s = b->strands + i;
        tied[s->u<n ? s->u : s->v] = 1;
        tied[s->v<n ? s->v : s->u] = 1;
        if (i < b->nlinks) {
            arcs[m++] = {s->u, s->v, s->minlen*unit, 4};
        } else if (s->u >= n) {
            arcs[m++] = {first, s->v, 0, 1};
        } else {
            arcs[m++] = {s->u, last, 0, 1};
        }
    }

    i32 best = -1;  // the widest rank's width
    for (i32 round = 0;; round++) {
        L->failed |= !grsolve(tmp, &L->steps, n+2, arcs, m, 0, y);
        i32   ranks = L->failed ? 0 : y[last]+1;
        Arena t     = tmp;
        i32  *count = gralloc<i32>(L, &t, ranks);
        i32  *width = gralloc<i32>(L, &t, ranks);
        i32  *lanes = gralloc<i32>(L, &t, ranks+1);  // how many more than before
        L->steps -= ranks + 2*(i64)n + b->nlinks;
        if (L->failed || L->steps<0) {
            L->failed = 1;
            return;
        }
        for (i32 i = 0; i < n; i++) {
            count[y[i]]++;
            width[y[i]] += b->items[i].w + GR_NODEGAP;
        }
        for (i32 i = 0; i < b->nlinks; i++) {
            GrStrand *s = b->strands + i;
            if (y[s->u]+1 < y[s->v]) {
                lanes[y[s->u]+1]++;
                lanes[y[s->v]]--;
            }
        }
        i32 widest = 0;
        i32 over   = -1;  // the first rank that is
        i32 pass   = 0;
        for (i32 i = 0; i < ranks; i++) {
            pass += lanes[i];
            if (count[i]) {
                width[i] += pass*(GR_LANEGAP + GR_LANE) - GR_NODEGAP;
                widest = grmax(widest, width[i]);
                over   = over<0 && width[i]>limit && count[i]>1 ? i : over;
            }
        }
        if (best<0 || widest<best) {
            best = widest;
            for (i32 i = 0; i < n+2; i++) {
                r[i] = y[i];
            }
        }
        if (limit<=0 || over<0 || round==ROUNDS) {
            return;
        }

        i32 left = limit;  // of the row, in which links' ends go first
        for (i32 i = 0; i < n; i++) {
            left -= y[i]==over && tied[i] ? b->items[i].w + GR_NODEGAP : 0;
        }
        i32 upper = -1;  // the first in the row before
        i32 head  = -1;  //   and in this one
        for (i32 i = 0; i < n; i++) {
            if (y[i]==over && !tied[i]) {
                if (head>=0 && left<b->items[i].w) {
                    upper = head;
                    head  = -1;
                    left  = limit;
                }
                if (upper >= 0) {
                    arcs[m++] = {upper, i, unit, 0};
                }
                head  = head<0 ? i : head;
                left -= b->items[i].w + GR_NODEGAP;
            }
        }
        if (upper >= 0) {
            continue;
        }

        i32 more = width[over] - limit;
        i32 prev = -1;
        for (i32 i = 0; i<n && more>0; i++) {
            if (y[i] != over) {
                continue;
            } else if (prev < 0) {
                prev = i;
                continue;
            }
            arcs[m++] = {prev, i, unit, 0};
            more -= b->items[i].w + GR_NODEGAP;
            prev  = -1;
        }
    }
}

// Ranks for all of a box's items, with a lane for each strand that passes
// any, the strands from rank to rank, and an order to start from.
static void grrank(GrLay *L, GrBox *b, i32 limit)
{
    i32 n  = b->n;
    i32 ns = b->nlinks + b->nports;
    for (i32 i = 0; i < b->nlinks; i++) {
        b->labels |= b->strands[i].labelw > 0;
    }
    i32 *r = gralloc<i32>(L, L->a, n+2);
    if (!L->failed) {
        grranks(L, b, limit, r);
    }
    if (L->failed) {
        return;
    }
    b->last = r[n+1] + 2;
    for (i32 i = 0; i < n+b->nports; i++) {
        GrItem *it = b->items + i;
        it->r0    = i<n ? r[i]+1 : L->ports[b->port0+i-n].top ? 0 : b->last;
        it->r1    = it->r0;
        it->label = -1;
        if (i >= n) {
            it->node = it->box = -1;
        }
    }
    b->labelh = gralloc<i32>(L, L->a, b->last+1);
    b->bandy  = gralloc<i32>(L, L->a, b->last+1);
    b->bandh  = gralloc<i32>(L, L->a, b->last+1);
    b->before = gralloc<i32>(L, L->a, b->last+1);
    b->after  = gralloc<i32>(L, L->a, b->last+1);
    b->rankat = gralloc<i32>(L, L->a, b->last+3);
    b->segat  = gralloc<i32>(L, L->a, b->last+3);
    b->segs   = gralloc<GrSeg>(L, L->a, 2*(iz)ns);
    if (L->failed) {
        return;
    }

    for (i32 i = 0; i < ns; i++) {
        GrStrand *s = b->strands + i;
        i32       a = b->items[s->u].r1 + 1;
        i32       z = b->items[s->v].r0 - 1;
        assert(a <= z+1);
        b->segat[z+1+2]++;
        if (a > z) {
            continue;
        }
        s->lane = b->nitems++;
        GrItem *lane = b->items + s->lane;
        lane->node  = lane->box = lane->label = -1;
        lane->w     = GR_LANE;
        lane->r0    = a;
        lane->r1    = z;
        b->segat[a+2]++;
        if (s->labelw) {
            i32 mid = (a + z)/2;
            mid += mid & 1;  // odd ranks are the items'
            lane->label    = mid;
            lane->labelw   = s->labelw;
            b->labelh[mid] = grmax(b->labelh[mid], s->labelh);
        }
    }
    for (i32 i = 2; i < b->last+3; i++) {
        b->segat[i] += b->segat[i-1];
    }
    for (i32 i = 0; i < ns; i++) {
        GrStrand *s    = b->strands + i;
        GrItem   *lane = s->lane<0 ? 0 : b->items+s->lane;
        i32       pass = lane ? lane->r1-lane->r0+1 : 0;
        for (i32 k = 0; k < (lane ? 2 : 1); k++) {
            i32    rank = lane && !k ? lane->r0 : b->items[s->v].r0;
            GrSeg *seg  = b->segs + b->segat[rank+1]++;
            seg->u      = lane && k ? s->lane : s->u;
            seg->v      = lane && !k ? s->lane : s->v;
            seg->strand = i;
            seg->rank   = rank;
            seg->w      = s->weak ? 1 : pass<=b->labels ? 4 : 2;
        }
    }

    i64 total = 0;
    for (i32 i = 0; i < b->nitems; i++) {
        GrItem *it = b->items + i;
        it->base = (i32)total;
        total   += it->r1 - it->r0 + 1;
        L->steps -= it->r1 - it->r0 + 1;
        if (L->steps < 0) {
            L->failed = 1;
            return;
        }
        for (i32 k = it->r0; k <= it->r1; k++) {
            b->rankat[k+1]++;
        }
    }
    for (i32 i = 1; i < b->last+2; i++) {
        b->rankat[i] += b->rankat[i-1];
    }
    b->order = gralloc<i32>(L, L->a, (iz)total);
}


// The order of a rank's items

struct GrKey {  // a mean
    i64 sum;
    i32 n;
    i32 item;
};

static b32 grbefore(GrKey *a, GrKey *b)
{
    return a->sum*b->n < b->sum*a->n;
}

struct GrSpan { i32 lo, hi; };  // places in a rank, hi with them

struct GrOrder {        // a box's order while it is looked for
    GrLay  *L;
    GrBox  *b;
    i32    *at;         // the items by rank, as b->order
    i32    *pos;        // an item's place in each of its ranks
    i32    *upat, *up;  // its segments from the rank before
    i32    *dnat, *dn;  //   and to the next
    i32     lo;         // the first rank to have something before it that counts
    GrKey  *keys;
    i64    *pairs;
    i64    *merge;
    GrSpan *spans;      // of two branches, in each rank from their first on
};

static i32 grpos(GrOrder *o, i32 item, i32 rank)
{
    GrItem *it = o->b->items + item;
    return o->pos[it->base + rank - it->r0];
}

static void grnumber(GrOrder *o, i32 rank)  // its items' places anew
{
    i32 *at = o->b->rankat;
    for (i32 i = at[rank]; i < at[rank+1]; i++) {
        GrItem *it = o->b->items + o->at[i];
        o->pos[it->base + rank - it->r0] = i - at[rank];
    }
}

// Sorts n keys by the bits in mask, and returns how many pairs of them
// weren't in order.
static i64 grsort(GrOrder *o, i64 *keys, i32 n, i64 mask)
{
    i64  r = 0;
    i64 *a = keys;
    i64 *b = o->merge;
    for (i32 width = 1; width < n; width *= 2) {
        o->L->steps -= n;
        for (i32 lo = 0; lo < n; lo += 2*width) {
            i32 mid = grmin(lo+width, n);
            i32 hi  = grmin(lo+2*width, n);
            for (i32 i = lo, j = mid, k = lo; k < hi; k++) {
                if (i<mid && (j==hi || (a[i] & mask)<=(a[j] & mask))) {
                    b[k] = a[i++];
                } else {
                    r += mid - i;
                    b[k] = a[j++];
                }
            }
        }
        i64 *swap = a;
        a = b;
        b = swap;
    }
    for (i32 i = 0; a!=keys && i<n; i++) {
        keys[i] = a[i];
    }
    return r;
}

// Where a segment ends in the rank before or in its own, if lower: beyond
// a port that is where the port's link goes on.
static i64 grseg(GrOrder *o, GrSeg *s, b32 lower)
{
    i32 item = lower ? s->v : s->u;
    i32 port = item - o->b->n;
    if (port>=0 && port<o->b->nports) {
        return o->L->ports[o->b->port0+port].key;
    }
    return (i64)grpos(o, item, s->rank - !lower)*GR_ONE + (lower ? s->fv : s->fu);
}

// How many pairs of links cross between a rank and the one before it.
static i64 grcross(GrOrder *o, i32 rank)
{
    GrBox *b = o->b;
    i32    n = 0;
    for (i32 i = b->segat[rank]; i < b->segat[rank+1]; i++) {
        i64 u = grseg(o, b->segs+i, 0) + GR_ONE/2;
        i64 v = grseg(o, b->segs+i, 1) + GR_ONE/2;
        o->pairs[n++] = u<<32 | v;
    }
    for (i32 i = b->rankat[rank]; i < b->rankat[rank+1]; i++) {
        i32 item = o->at[i];
        if (b->items[item].r0 < rank) {
            i64 u = (i64)grpos(o, item, rank-1)*GR_ONE + GR_ONE/2;
            i64 v = (i64)(i - b->rankat[rank])*GR_ONE + GR_ONE/2;
            o->pairs[n++] = u<<32 | v;
        }
    }
    o->L->steps -= n;
    grsort(o, o->pairs, n, -1);
    return grsort(o, o->pairs, n, ((i64)1<<32) - 1);
}

static i64 grcrossings(GrOrder *o, i32 lo)  // in all, from the rank before lo on
{
    i64 r = 0;
    for (i32 k = lo; k <= o->b->last+1-lo; k++) {
        r += grcross(o, k);
    }
    return r;
}

// Where item's ith segment to the rank before (or after, if down) ends.
static i64 grneighbor(GrOrder *o, b32 down, i32 i)
{
    return grseg(o, o->b->segs + (down ? o->dn : o->up)[i], down);
}

// Puts a rank's items in the order of the mean places of what they have in
// the rank before it, if down, or else after it. Those with nothing there
// stay. late: of equals the last goes first.
static void grsweep(GrOrder *o, Arena tmp, i32 rank, b32 down, b32 late)
{
    GrBox *b     = o->b;
    i32   *at    = down ? o->upat : o->dnat;
    i32   *items = o->at + b->rankat[rank];
    i32    count = b->rankat[rank+1] - b->rankat[rank];
    i32    n     = 0;
    for (i32 i = 0; i < count; i++) {
        i32     v   = items[late ? count-1-i : i];
        GrItem *it  = b->items + v;
        GrKey   key = {0, 0, v};
        if (down ? it->r0<rank : it->r1>rank) {
            key.sum = (i64)grpos(o, v, down ? rank-1 : rank+1)*GR_ONE;
            key.n   = 1;
        } else {
            for (i32 q = at[v]; q < at[v+1]; q++) {
                key.sum += grneighbor(o, !down, q);
                key.n++;
            }
        }
        o->L->steps -= 1 + key.n;
        if (key.n) {
            o->keys[n++] = key;
        }
    }
    sort(o->keys, n, grbefore, tmp);
    o->L->steps -= n;
    n = 0;
    for (i32 i = 0; i < count; i++) {
        GrItem *it   = b->items + items[i];
        b32     some = (down ? it->r0<rank : it->r1>rank) || at[items[i]]<at[items[i]+1];
        if (some) {
            items[i] = o->keys[n++].item;
        }
    }
    grnumber(o, rank);
}

// How many more links would cross if item v before w were after it, less
// those that wouldn't anymore, in the rank before theirs or after it. A lane
// that passes has one there, itself.
static i64 grswap(GrOrder *o, i32 v, i32 w, i32 rank, b32 down)
{
    GrBox  *b  = o->b;
    GrItem *iv = b->items + v;
    GrItem *iw = b->items + w;
    i32    *at = down ? o->dnat : o->upat;
    b32     pv = down ? iv->r1>rank : iv->r0<rank;
    b32     pw = down ? iw->r1>rank : iw->r0<rank;
    i32     to = down ? rank+1 : rank-1;
    i64     r  = 0;
    for (i32 i = pv ? 0 : at[v]; i < (pv ? 1 : at[v+1]); i++) {
        i64 x = pv ? (i64)grpos(o, v, to)*GR_ONE : grneighbor(o, down, i);
        for (i32 k = pw ? 0 : at[w]; k < (pw ? 1 : at[w+1]); k++) {
            i64 y = pw ? (i64)grpos(o, w, to)*GR_ONE : grneighbor(o, down, k);
            r += (x < y) - (x > y);
            o->L->steps--;
        }
    }
    return r;
}

// Swaps neighbors for as long as that leaves fewer crossings. Of those that
// cross as often either way also, if loose, any, every other round, as
// another swap may only be of use after one of those, or if tidy, boxes that
// aren't in the order given.
static void grswaps(GrOrder *o, b32 loose, b32 tidy)
{
    GrBox *b = o->b;
    b32    better = 1;
    for (i32 round = 0; (better || round<2*loose) && round<8; round++) {
        better = 0;
        for (i32 r = 1; r < b->last; r++) {
            i32 *items = o->at + b->rankat[r];
            i32  count = b->rankat[r+1] - b->rankat[r];
            for (i32 i = 0; i+1<count && o->L->steps>=0; i++) {
                GrItem *v = b->items + items[i];
                GrItem *w = b->items + items[i+1];
                o->L->steps--;
                if ((v->r0<r && w->r0<r) || (v->r1>r && w->r1>r)) {
                    continue;
                }
                i64 more = 0;
                if (r >= o->lo) {
                    more += grswap(o, items[i], items[i+1], r, 0);
                }
                if (r <= b->last-o->lo) {
                    more += grswap(o, items[i], items[i+1], r, 1);
                }
                b32 equal = tidy ? items[i]<b->n && items[i]>items[i+1] : loose && round&1;
                if (more<0 || (!more && equal)) {
                    i32 swap = items[i];
                    items[i]   = items[i+1];
                    items[i+1] = swap;
                    o->pos[w->base + r - w->r0] = i;
                    o->pos[v->base + r - v->r0] = i + 1;
                    better |= more<0 || tidy;
                }
            }
        }
    }
}

// An order from a depth-first walk, down the links from what has none
// before it, or up them. Of those that nearest to rank near goes first,
// if that isn't 0. An item's links are taken as given, or the last first.
static void grwalk(GrOrder *o, Arena tmp, b32 down, i32 near, b32 last)
{
    GrBox *b     = o->b;
    i32   *on    = down ? o->dnat : o->upat;
    i32   *back  = down ? o->upat : o->dnat;
    i32   *fill  = alloc<i32>(&tmp, b->last+1);
    i32   *seen  = alloc<i32>(&tmp, b->nitems);
    i32   *stack = alloc<i32>(&tmp, b->segat[b->last+1] + 1);
    i32    n     = 0;
    for (i32 i = 0; i < b->nitems; i++) {
        i32 d = near - b->items[i].r0;
        if (back[i] == back[i+1]) {
            o->keys[n++] = {near ? (d<0 ? -d : d) : 0, 1, i};
        }
    }
    sort(o->keys, n, grbefore, tmp);
    for (i32 i = 0; i < n; i++) {
        i32 depth = 0;
        stack[depth++] = o->keys[i].item;
        while (depth) {
            i32 v = stack[--depth];
            if (seen[v]) {
                continue;
            }
            seen[v] = 1;
            i32 some = on[v+1] - on[v];
            for (i32 k = 0; k < some; k++) {
                GrSeg *s = b->segs + (down ? o->dn : o->up)[last ? on[v]+k : on[v+1]-1-k];
                stack[depth++] = down ? s->v : s->u;
            }
            for (i32 r = b->items[v].r0; r <= b->items[v].r1; r++) {
                o->at[b->rankat[r] + fill[r]++] = v;
                o->L->steps--;
            }
        }
    }
}

static void gracross(GrLay *L, GrBox *b, i32 *order, Arena tmp);

static void grsegends(GrOrder *o, GrSeg *s)  // where on its items it ends, by the ports there
{
    GrStrand *t = o->b->strands + s->strand;
    s->fu = s->u==t->u && t->pu>=0 ? o->L->ports[t->pu].place : 0;
    s->fv = s->v==t->v && t->pv>=0 ? o->L->ports[t->pv].place : 0;
    o->L->steps--;
}

static void grends(GrOrder *o)  // where all of a box's do
{
    i32 n = o->b->segat[o->b->last+1];
    for (i32 i = 0; i < n; i++) {
        grsegends(o, o->b->segs+i);
    }
}

static void gritemends(GrOrder *o, i32 item)  // where those of an item do
{
    for (i32 i = o->upat[item]; i < o->upat[item+1]; i++) {
        grsegends(o, o->b->segs+o->up[i]);
    }
    for (i32 i = o->dnat[item]; i < o->dnat[item+1]; i++) {
        grsegends(o, o->b->segs+o->dn[i]);
    }
}

static iz grorderkeys(GrBox *b)
{
    i32 ns = b->segat[b->last+1];
    return (iz)grmax(b->nitems, ns) + b->nitems + 2;
}

// The room that a box's order takes while it is looked for, with that for
// more copies of it.
static iz grorderroom(GrBox *b, i32 copies)
{
    iz total = b->rankat[b->last+1];
    iz ns    = b->segat[b->last+1];
    iz most  = grorderkeys(b);
    return ((2 + copies)*total + 6*(iz)b->nitems + 3*ns + 5*(iz)b->last + 40)*(iz)sizeof(i32) +
           2*most*(iz)(sizeof(GrKey) + sizeof(i64)) + 256;
}

// An order to look for. What is before its rank lo counts from there on.
static GrOrder grorderof(GrLay *L, GrBox *b, i32 lo, Arena *a)
{
    i32     total = b->rankat[b->last+1];
    i32     ns    = b->segat[b->last+1];
    GrOrder o     = {};
    o.L     = L;
    o.b     = b;
    o.lo    = lo;
    o.at    = alloc<i32>(a, total);
    o.pos   = alloc<i32>(a, total);
    o.upat  = alloc<i32>(a, b->nitems+2);
    o.dnat  = alloc<i32>(a, b->nitems+2);
    o.up    = alloc<i32>(a, ns);
    o.dn    = alloc<i32>(a, ns);
    o.keys  = alloc<GrKey>(a, grmax(b->nitems, ns));
    o.pairs = alloc<i64>(a, grorderkeys(b));
    o.merge = alloc<i64>(a, grorderkeys(b));
    o.spans = alloc<GrSpan>(a, 2*b->last+2);
    for (i32 i = 0; i < ns; i++) {
        o.dnat[b->segs[i].u+2]++;
        o.upat[b->segs[i].v+2]++;
    }
    for (i32 i = 2; i < b->nitems+2; i++) {
        o.dnat[i] += o.dnat[i-1];
        o.upat[i] += o.upat[i-1];
    }
    for (i32 i = 0; i < ns; i++) {
        o.dn[o.dnat[b->segs[i].u+1]++] = i;
        o.up[o.upat[b->segs[i].v+1]++] = i;
    }
    for (i32 v = 0; v < b->n; v++) {  // those of a group by what in it they come
        i32 *dn = o.dn + o.dnat[v];   // from, then as the links, turned ones last
        i32  n  = o.dnat[v+1] - o.dnat[v];
        for (i32 i = 0; i < n; i++) {
            i32        link = b->strands[b->segs[dn[i]].strand].link;
            i64        back = L->ways[link].back;
            GraphLink *l    = L->g->links + link;
            i64        from = grthing(L->g, back ? l->to : l->from);
            o.keys[i] = {from<<32 | back<<31 | link, 1, dn[i]};
        }
        L->steps -= n;
        sort(o.keys, n, grbefore, *a);
        for (i32 i = 0; i < n; i++) {
            dn[i] = o.keys[i].item;
        }
    }
    return o;
}

static void grcopy(GrBox *b, i32 *to, i32 *from)  // an order
{
    copybytes((u8 *)to, (u8 *)from, b->rankat[b->last+1]*(iz)sizeof(i32));
}

static void grresume(GrOrder *o, i32 *from)  // goes on from that order
{
    grcopy(o->b, o->at, from);
    for (i32 r = 0; r <= o->b->last; r++) {
        grnumber(o, r);
    }
}

// Puts a box's ports in the order of what is next to them inside, those of
// one item in that of their keys, and says for the box around where on
// this one that is.
static void grborder(GrOrder *o, Arena tmp)
{
    GrBox  *b     = o->b;
    GrPort *ports = o->L->ports + b->port0 - b->n;  // by item
    for (i32 k = 0; k < 2; k++) {
        i32  r     = k ? b->last : 0;
        i32  in    = k ? r-1 : r+1;
        i32 *items = o->at + b->rankat[r];
        i32  n     = b->rankat[r+1] - b->rankat[r];
        i32  wide  = b->rankat[in+1] - b->rankat[in];
        for (i32 i = 0; i < n; i++) {
            o->keys[i] = {ports[items[i]].key, 1, items[i]};
        }
        sort(o->keys, n, grbefore, tmp);
        for (i32 i = 0; i < n; i++) {
            GrKey *key = o->keys + i;
            key->sum = grneighbor(o, !k, (k ? o->upat : o->dnat)[key->item]);
            ports[key->item].place = (i32)((key->sum + GR_ONE/2)/wide - GR_ONE/2);
        }
        sort(o->keys, n, grbefore, tmp);
        for (i32 i = 0; i < n; i++) {
            items[i] = o->keys[i].item;
        }
        grnumber(o, r);
        o->L->steps -= 4*n;
    }
}

// Each port's key: where its link goes on in the box around, or comes from
// there, in the rank next to the port's own box.
static void grwants(GrOrder *around, GrBox *in)
{
    GrLay *L = around->L;
    GrBox *b = around->b;
    for (i32 i = in->port0; i < in->port0+in->nports; i++) {
        GrPort   *p    = L->ports + i;
        i32       at   = p->outer<0 ? L->ways[p->link].strand : L->ports[p->outer].strand;
        GrStrand *s    = b->strands + at;
        i32       to   = s->lane>=0 ? s->lane : p->top ? s->u : s->v;
        i32       on   = s->lane>=0 ? -1 : p->top ? s->pu : s->pv;  // a port of that
        i32       rank = p->top ? b->items[to].r1 : b->items[to].r0;
        if (to>=b->n && to<b->n+b->nports) {  // it leaves that box, too
            p->key = L->ports[b->port0+to-b->n].key;
        } else {
            p->key = (i64)grpos(around, to, rank)*GR_ONE + (on<0 ? 0 : L->ports[on].place);
        }
    }
    L->steps -= in->nports;
}

// Looks for an order with few crossings, from a few to start from, and
// from more while there are steps to spare. If settled, b->order has one to
// start from as well, and what crosses beyond its ports counts, by their
// keys. Of equals the narrowest is taken. It stops with what it has rather
// than take more than half of the steps there are.
static void grorder(GrLay *L, GrBox *b, b32 settled, Arena tmp)
{
    if (!fits(&tmp, grorderroom(b, 7))) {
        L->failed = 1;
        return;
    }
    i32     total = b->rankat[b->last+1];
    i32     lo    = settled ? 1 : 2;
    GrOrder o     = grorderof(L, b, lo, &tmp);
    grends(&o);

    struct { i32 *at; i64 cross; } found[7];
    i32 nfound = 0;
    i64 least  = -1;
    i64 steps  = L->steps;
    for (i32 k = settled ? 0 : 1; k<7 && (!nfound || L->steps>steps/2); k++) {
        b32 more = k > 4;
        i64 took = steps - L->steps;
        if (more && (!least || took>L->spare)) {
            break;
        }
        switch (k) {
        case 0: grcopy(b, o.at, b->order);        break;
        case 1: grwalk(&o, tmp, 1, 0, 0);         break;
        case 2: grwalk(&o, tmp, 0, 0, 0);         break;
        case 3: grwalk(&o, tmp, 1, -1, 0);        break;
        case 4: grwalk(&o, tmp, 0, b->last+1, 0); break;
        case 5: grwalk(&o, tmp, 1, 0, 1);         break;
        case 6: grwalk(&o, tmp, 0, 0, 1);         break;
        }
        i32 *best = alloc<i32>(&tmp, total);
        grcopy(b, best, o.at);
        grresume(&o, best);
        b32 up    = nfound & 1;  // first
        i64 cross = grcrossings(&o, lo);
        for (i32 i = 0, idle = 0; i<24 && idle<6 && cross && L->steps>steps/2; i++) {
            b32 down = (i & 1) == up;
            for (i32 r = lo; r < b->last; r++) {
                grsweep(&o, tmp, down ? r : b->last-r, down, i & 2);
            }
            grswaps(&o, more, 0);
            i64 now = grcrossings(&o, lo);
            idle++;
            if (now < cross) {
                cross = now;
                idle  = 0;
                grcopy(b, best, o.at);
            }
        }
        L->spare -= more ? steps - L->steps - took : 0;
        found[nfound].at      = best;
        found[nfound++].cross = cross;
        least = least<0 || cross<least ? cross : least;
    }

    b32 some = 0;
    i32 wide = 0;
    for (i32 i = 0; i<nfound && L->steps>=0; i++) {
        b32 fresh = found[i].cross == least;
        for (i32 k = 0; k<i && fresh; k++) {
            fresh = found[k].cross!=least ||
                    __builtin_memcmp(found[k].at, found[i].at, (uz)total*sizeof(i32));
        }
        if (fresh) {
            grresume(&o, found[i].at);
            grborder(&o, tmp);
            gracross(L, b, o.at, tmp);
            if (!some || b->x1-b->x0<wide) {
                some = 1;
                wide = b->x1 - b->x0;
                grcopy(b, b->order, o.at);
            }
        }
    }
    if (!some || L->steps<0) {
        L->failed = 1;
        return;
    }
    grresume(&o, b->order);
    grborder(&o, tmp);
    b->took = steps - L->steps;

    // A guess of its size, for the box around
    b32    flat  = grflat(b->dir);
    i32    pad   = b->group<0 ? 0 : 2*GR_PAD;
    GrSize title = grtitle(L, b);
    b->w = wide + pad + (flat ? title.h : 0);
    b->h = pad + (flat ? 0 : title.h);
    for (i32 r = 0; r <= b->last; r++) {
        i32 h = b->labelh[r];
        for (i32 i = b->rankat[r]; i < b->rankat[r+1]; i++) {
            h = grmax(h, b->items[b->order[i]].h);
        }
        b->h += h + (r>1 && r<b->last ? GR_RANKGAP/(1 + b->labels) : 0);
    }
    (flat ? b->h : b->w) = grmax(flat ? b->h : b->w, title.w);
}

// Puts the ports of all boxes in order: by what they lead to in their own,
// from the innermost out, then by where their links go on beyond, from the
// outermost in.
static void grborders(GrLay *L, GrOrder *all, Arena tmp)
{
    for (i32 i = L->nboxes-1; i >= 0; i--) {
        grends(all+i);
        grborder(all+i, tmp);
    }
    for (i32 i = 0; i < L->nboxes; i++) {
        if (all[i].b->nports) {
            grwants(all+all[i].b->parent, all[i].b);
        }
        grends(all+i);
        grborder(all+i, tmp);
    }
}

// Sweeps all boxes down or up, each in the turn of the rank that it is in:
// so it suits the ranks swept before, and those that come after suit it.
// One that no link joins to another box stays as it is.
static void grsweeps(GrLay *L, GrOrder *all, Arena tmp, b32 down, b32 late, b32 loose)
{
    i32 *ranks = alloc<i32>(&tmp, L->nboxes);  // how many of each box are swept
    i32 *next  = alloc<i32>(&tmp, L->nboxes);  //   and the next item of the last
    for (i32 k = 0; k >= 0;) {
        GrOrder *o  = all + k;
        GrBox   *b  = o->b;
        i32      r  = down ? ranks[k] : b->last-ranks[k];
        i32      in = -1;
        if (!ranks[k] && b->nports) {
            grwants(all+b->parent, b);
        }
        for (; ranks[k] && next[k]<b->rankat[r+1] && in<0; next[k]++) {
            in = b->items[o->at[next[k]]].box;
        }
        if (in >= 0) {
            k = in;
        } else if (++ranks[k] < b->last) {
            r = down ? ranks[k] : b->last-ranks[k];
            next[k] = b->rankat[r];
            if (b->joined) {
                grsweep(o, tmp, r, down, late);
            }
        } else {
            if (b->joined) {
                grswaps(o, loose, 0);
            }
            grborder(o, tmp);
            k = b->parent;
            if (k >= 0) {
                gritemends(all+k, b->item);
            }
        }
    }
}

// Looks for the orders of all boxes together, as links go on from one to
// another, down and up in turn. They start from those they have, and stop
// with the best so far as grorder does. Then each is looked for by itself
// once more, in its place among the others.
static void grtogether(GrLay *L, GrOrder *all, Arena tmp)
{
    i32 **from = alloc<i32 *>(&tmp, L->nboxes);
    for (i32 i = 0; i < L->nboxes; i++) {
        GrBox *b = L->boxes + i;
        from[i] = alloc<i32>(&tmp, b->rankat[b->last+1]);
        grcopy(b, from[i], b->order);
    }
    i64 least = -1;
    i64 steps = L->steps;
    for (i32 run = 0; run<2 && least; run++) {
        i64 took = steps - L->steps;
        if (run && took>L->spare) {
            break;
        }
        for (i32 i = L->nboxes-1; i >= 0; i--) {
            grresume(all+i, from[i]);
            grends(all+i);
            grborder(all+i, tmp);
        }
        for (i32 i = 0, idle = 0; i<24 && idle<8 && L->steps>steps/2; i++) {
            i64 cross = 0;
            for (i32 k = 0; k < L->nboxes; k++) {
                grends(all+k);
                cross += L->boxes[k].joined ? grcrossings(all+k, 2) : 0;
            }
            idle++;
            if (least<0 || cross<least) {
                least = cross;
                idle  = 0;
                for (i32 k = 0; k < L->nboxes; k++) {
                    grcopy(L->boxes+k, L->boxes[k].order, all[k].at);
                }
            }
            if (least) {
                grsweeps(L, all, tmp, (i & 1)==run, i & 2, run || i & 4);
            }
        }
        L->spare -= run ? steps - L->steps - took : 0;
    }

    for (i32 i = 0; i < L->nboxes; i++) {
        grresume(all+i, L->boxes[i].order);
    }
    grborders(L, all, tmp);
    for (i32 i = 0; i<L->nboxes && !L->failed; i++) {
        GrBox *b = L->boxes + i;
        if (b->joined && b->took<=L->spare) {
            if (b->nports) {
                grwants(all+b->parent, b);
            }
            grorder(L, b, 1, tmp);
            grresume(all+i, b->order);
            L->spare -= b->took;
            grends(all+i);
            grborder(all+i, tmp);
        }
    }
}

// How many pairs of a rank's boxes are not in the order given.
static i64 grinverted(GrOrder *o)
{
    GrBox *b = o->b;
    i64    r = 0;
    for (i32 k = 1; k < b->last; k++) {
        i32 n = 0;
        for (i32 i = b->rankat[k]; i < b->rankat[k+1]; i++) {
            if (o->at[i] < b->n) {
                o->pairs[n++] = o->at[i];
            }
        }
        r += grsort(o, o->pairs, n, -1);
    }
    return r;
}

// How many pairs of what a node or group leads to are not in the order of
// its own links, not of those of what is in it. Two that are side by side
// in a rank, as a Yes and a No, count twice: that weighs more than two
// boxes out of order. Links turned around don't count. One to a rank before
// that of a link given earlier does, but that is so in any order.
static i64 grtwisted(GrOrder *o)
{
    i64    ranks = (i64)-1 << 32;  // a key: the rank that a link leads to, then
    GrBox *b     = o->b;           // its place in the next one
    i64    r     = 0;
    for (i32 i = 0; i < 2*b->n; i++) {
        i32 v = i / 2;
        i32 n = 0;
        for (i32 k = o->dnat[v]; k < o->dnat[v+1]; k++) {
            GrSeg    *s = b->segs + o->dn[k];
            GrStrand *l = b->strands + s->strand;
            if (!o->L->ways[l->link].back && l->pu<0) {
                o->pairs[n++] = ((i64)b->items[l->v].r0<<32) + grpos(o, s->v, s->rank);
            }
        }
        r += grsort(o, o->pairs, n, i&1 ? -1 : ~ranks);
    }
    return r;
}

static void grreverse(i32 *at, i32 lo, i32 hi)  // from lo to hi
{
    for (; lo < hi; lo++, hi--) {
        i32 swap = at[lo];
        at[lo] = at[hi];
        at[hi] = swap;
    }
}

static void grmirror(GrOrder *o)
{
    i32 *at = o->b->rankat;
    for (i32 r = 0; r <= o->b->last; r++) {
        grreverse(o->at, at[r], at[r+1]-1);
        grnumber(o, r);
    }
}

// What the items at some places of a rank lead to in the next: the places
// there from the first of it to the last. None: hi is less than lo.
static GrSpan grunder(GrOrder *o, i32 rank, GrSpan s)
{
    GrBox *b = o->b;
    GrSpan r = {b->rankat[rank+2] - b->rankat[rank+1], -1};
    for (i32 i = s.lo; i <= s.hi; i++) {
        i32 v    = o->at[b->rankat[rank] + i];
        b32 pass = b->items[v].r1 > rank;
        i32 beg  = pass ? 0 : o->dnat[v];
        i32 end  = pass ? 1 : o->dnat[v+1];
        for (i32 k = beg; k < end; k++) {
            i32 at = grpos(o, pass ? v : b->segs[o->dn[k]].v, rank+1);
            r.lo = grmin(r.lo, at);
            r.hi = grmax(r.hi, at);
        }
        o->L->steps -= 1 + end - beg;
    }
    return r;
}

// Whether the lanes that pass from the rank before to this one are in the
// same order in both, as they must be: each is one item.
static b32 grlanes(GrOrder *o, i32 rank)
{
    GrBox *b    = o->b;
    i32    last = -1;
    b32    r    = 1;
    for (i32 i = b->rankat[rank]; i < b->rankat[rank+1]; i++) {
        i32 v = o->at[i];
        if (b->items[v].r0 < rank) {
            i32 at = grpos(o, v, rank-1);
            r   &= at > last;
            last = at;
        }
    }
    return r;
}

// Exchanges what is in the two spans of each rank from first to last. What
// is between them stays there.
static void grexchange(GrOrder *o, i32 first, i32 last)
{
    for (i32 r = first; r <= last; r++) {
        i32    *at = o->at + o->b->rankat[r];
        GrSpan *s  = o->spans + 2*(r-first);
        i32     a  = s[0].lo + s[1].hi - s[1].lo;  // where the left one ends then
        i32     b  = s[1].hi - s[0].hi + s[0].lo;  //   and the right one begins
        grreverse(at, s[0].lo, s[1].hi);
        grreverse(at, s[0].lo, a);
        grreverse(at, a+1, b-1);
        grreverse(at, b, s[1].hi);
        s[0].hi = a;
        s[1].lo = b;
        grnumber(o, r);
    }
}

// Exchanges the items at places x<y of a rank, each with all that hangs
// from it down to where the two meet, unless more links cross for it, or
// two lanes. Returns whether it did.
static b32 grflip(GrOrder *o, i32 rank, i32 x, i32 y)
{
    GrSpan *s    = o->spans;
    i32     last = rank;
    s[0] = {x, x};
    s[1] = {y, y};
    for (; last+1 < o->b->last; last++, s += 2) {
        s[2] = grunder(o, last, s[0]);
        s[3] = grunder(o, last, s[1]);
        if (s[2].lo>s[2].hi || s[3].lo>s[3].hi || s[2].hi>=s[3].lo) {
            break;
        }
    }

    i64 more = 0;
    for (i32 r = rank; r <= last+1; r++) {
        more -= grcross(o, r);
    }
    grexchange(o, rank, last);
    b32 good = 1;
    for (i32 r = rank; r <= last+1; r++) {
        more += grcross(o, r);
        good &= grlanes(o, r);
    }
    good &= more <= 0;
    if (!good) {
        grexchange(o, rank, last);
    }
    return good;
}

// Puts what each item leads to in the order of its links, with all that
// hangs from it, where no more links cross for it. Those of a group go by
// what is in it. It ends when no more than least steps are left. Returns
// whether that changed anything.
static b32 grbranches(GrOrder *o, i64 least, Arena tmp)
{
    GrBox *b = o->b;
    b32    r = 0;
    for (i32 k = 0; k+1 < b->last; k++) {
        for (i32 i = b->rankat[k]; i < b->rankat[k+1]; i++) {
            i32 *dn = o->dn + o->dnat[o->at[i]];
            i32  n  = o->dnat[o->at[i]+1] - o->dnat[o->at[i]];
            if (n < 2) {  // so it is no lane
                continue;
            }
            for (i32 j = 0; j < n; j++) {
                o->keys[j] = {grpos(o, b->segs[dn[j]].v, k+1), 1, j};
            }
            sort(o->keys, n, grbefore, tmp);
            i32 m = 0;
            for (i32 j = 0; j < n; j++) {  // of links to one thing the first
                if (!m || o->keys[m-1].sum!=o->keys[j].sum) {
                    o->keys[m++] = o->keys[j];
                }
            }
            for (i32 j = 1; j < m; j++) {
                for (GrKey *key = o->keys+j; key>o->keys && key[-1].item>key->item; key--) {
                    i32 x = (i32)key[-1].sum;
                    i32 y = (i32)key->sum;
                    if (o->L->steps<=least || !grflip(o, k+1, x, y)) {
                        break;
                    }
                    r = 1;
                    i32 swap = key->item;
                    key->item    = key[-1].item;
                    key[-1].item = swap;
                }
            }
        }
    }
    return r;
}

// Puts a box's branches in order, but if it is to be narrow, only when it
// gets no wider for it.
static void grtidy(GrOrder *o, i64 least, Arena tmp)
{
    GrLay *L   = o->L;
    GrBox *b   = o->b;
    i32   *was = alloc<i32>(&tmp, b->rankat[b->last+1]);
    grcopy(b, was, o->at);
    if (grbranches(o, least, tmp) && grlimit(L, b)) {
        gracross(L, b, was, tmp);
        i32 wide = b->x1 - b->x0;
        gracross(L, b, o->at, tmp);
        if (b->x1-b->x0 > wide) {
            grresume(o, was);
        }
    }
}

struct GrFault {  // of an order, the worse first
    i64 cross;    // how many links do
    i64 order;    // how many boxes and branches are out of theirs
};

// The orders of all boxes, once each has one by itself: with few crossings,
// and of those as near to the order given, and to that of each box's links,
// as swaps that cost nothing get it, or its mirror image if that is nearer.
// A box is mirrored with all that links join to it.
static void grsettle(GrLay *L, Arena tmp)
{
    iz room = L->nboxes*(iz)(sizeof(GrOrder) + sizeof(i32 *) + 2*sizeof(GrFault)) + 1024;
    for (i32 i = 0; i < L->nboxes; i++) {
        room += grorderroom(L->boxes+i, 1);
    }
    if (!fits(&tmp, room)) {
        L->failed = 1;
        return;
    }
    GrOrder *all = alloc<GrOrder>(&tmp, L->nboxes);
    for (i32 i = 0; i < L->nboxes; i++) {
        all[i] = grorderof(L, L->boxes+i, 1, &tmp);
        grresume(all+i, L->boxes[i].order);
    }
    if (L->nports) {
        grtogether(L, all, tmp);
    }

    i64      keep     = L->g->steps/4;  // for the places and the second pass
    i64      least    = L->steps-1000000>keep ? L->steps-1000000 : keep;
    GrFault *fault[2] = {alloc<GrFault>(&tmp, L->nboxes), alloc<GrFault>(&tmp, L->nboxes)};
    for (i32 k = 0; k < 2; k++) {
        grborders(L, all, tmp);
        for (i32 i = 0; i < L->nboxes; i++) {
            if (all[i].b->nports) {
                grwants(all+all[i].b->parent, all[i].b);
            }
            grswaps(all+i, 0, 1);
            grtidy(all+i, least, tmp);
            grborder(all+i, tmp);
        }
        grborders(L, all, tmp);
        for (i32 i = L->nboxes-1; i >= 0; i--) {
            GrFault *f = fault[k] + i;
            f->cross += grcrossings(all+i, 2);
            f->order += grinverted(all+i) + grtwisted(all+i);
            if (L->boxes[i].nports) {
                GrFault *up = fault[k] + L->boxes[i].parent;
                up->cross += f->cross;
                up->order += f->order;
            }
        }
        for (i32 i = 0; i < L->nboxes; i++) {
            GrBox *b = L->boxes + i;
            fault[k][i] = fault[k][b->nports ? b->parent : i];
            GrFault is  = fault[k][i];
            GrFault was = fault[0][i];
            if (!k || is.cross<was.cross || (is.cross==was.cross && is.order<was.order)) {
                grcopy(b, b->order, all[i].at);
            }
            grmirror(all+i);
        }
    }
    L->failed |= L->steps < 0;
}


// Places

// The x of each of b's items in that order: the links' parts from rank to
// rank bend least in all, and a rank's items stand apart. x0 and x1 are
// then their sides.
static void gracross(GrLay *L, GrBox *b, i32 *order, Arena tmp)
{
    i32    ns    = b->segat[b->last+1];
    i32    total = b->rankat[b->last+1];
    i32    n     = b->nitems + ns;
    i32    m     = 0;
    GrArc *arcs  = gralloc<GrArc>(L, &tmp, (iz)total + 2*(iz)ns + n);
    i32   *y     = gralloc<i32>(L, &tmp, n);
    i32   *right = gralloc<i32>(L, &tmp, b->nitems);  // what was last right of
    i32   *arc   = gralloc<i32>(L, &tmp, b->nitems);  //   an item, plus one
    if (L->failed) {
        return;
    }
    for (i32 r = 0; r <= b->last; r++) {
        b32 ports = r==0 || r==b->last;
        for (i32 i = b->rankat[r]; i+1 < b->rankat[r+1]; i++) {
            i32 u   = order[i];
            i32 v   = order[i+1];
            i32 gap = ports ? (i32)GR_PORTGAP : u<b->n && v<b->n ? (i32)GR_NODEGAP : (i32)GR_LANEGAP;
            i32 d   = (grwidth(b->items+u, r) + grwidth(b->items+v, r))/2 + gap;
            if (right[u] == v+1) {
                arcs[arc[u]].d = grmax(arcs[arc[u]].d, d);
            } else {
                right[u]  = v + 1;
                arc[u]    = m;
                arcs[m++] = {u, v, d, 0};
            }
        }
    }
    for (i32 i = 0; i < ns; i++) {  // |xu - xv|: from the lesser to both
        GrSeg *s = b->segs + i;
        i32    k = b->nitems + i;
        arcs[m++] = {k, s->u, grmax(0, s->ov - s->ou), s->w};
        arcs[m++] = {k, s->v, grmax(0, s->ou - s->ov), s->w};
    }
    if (!grsolve(tmp, &L->steps, n, arcs, m, 1, y)) {
        L->failed = 1;
        return;
    }
    for (i32 i = 0; i < b->nitems; i++) {
        b->items[i].x = y[i];
    }
    for (i32 r = 0, some = 0; r <= b->last; r++) {
        for (i32 i = b->rankat[r]; i < b->rankat[r+1]; i++) {
            GrItem *it = b->items + order[i];
            i32     w  = grwidth(it, r)/2;
            b->x0 = some ? grmin(b->x0, it->x-w) : it->x-w;
            b->x1 = some ? grmax(b->x1, it->x+w) : it->x+w;
            some  = 1;
        }
    }
}

// Where on its items each of a box's segments ends, from their middles.
static void groffsets(GrLay *L, GrBox *b)
{
    for (i32 i = 0; i < b->segat[b->last+1]; i++) {
        GrSeg    *s = b->segs + i;
        GrStrand *t = b->strands + s->strand;
        s->ou = b->items[s->u].shift + (s->u==t->u && t->pu>=0 ? L->ports[t->pu].off : 0);
        s->ov = b->items[s->v].shift + (s->v==t->v && t->pv>=0 ? L->ports[t->pv].off : 0);
    }
}

// How much room a segment's lower or upper end needs beside the rank it is
// in: that of what is drawn there, less what its item leaves in the rank.
static i32 grneed(GrLay *L, GrBox *b, GrSeg *s, b32 lower)
{
    GrStrand  *t    = b->strands + s->strand;
    GraphLink *g    = L->g->links + t->link;
    i32        item = lower ? s->v : s->u;
    if (item!=(lower ? t->v : t->u) || item>=b->n || (lower ? t->pv : t->pu)>=0) {
        return 0;  // the link goes on from there
    }
    b32 last = lower != L->ways[t->link].back;
    i32 room = (last ? g->room1 : g->room0) + ((last ? g->lead1 : g->lead0) ? (i32)GR_TURN : 0);
    i32 left = (b->bandh[b->items[item].r0] - b->items[item].h)/2;
    return grmax(room - left, 0);
}

// The ranks' places along a box's flow, and its size, title and borders
// included. Ranks stand further apart where a link between them would run
// flat, or has much drawn at its ends.
// Where one leads straight into its box, all that leave the rank there or
// come to it run on as far, or they could cross what is drawn at it.
static void gralong(GrLay *L, GrBox *b)
{
    i32    pad   = b->group<0 ? 0 : (i32)GR_PAD;
    GrSize title = grtitle(L, b);
    i32    first = pad + (b->dir==GD_TB ? title.h : 0);
    i32    last  = pad + (b->dir==GD_BT ? title.h : 0);
    i32    gap   = (i32)GR_RANKGAP / (1 + b->labels);
    i32    y     = 0;
    for (i32 r = 0; r <= b->last; r++) {
        b->bandh[r] = b->labelh[r];
        for (i32 i = b->rankat[r]; i < b->rankat[r+1]; i++) {
            b->bandh[r] = grmax(b->bandh[r], b->items[b->order[i]].h);
        }
        i32 far    = 0;
        i32 need   = 0;
        i32 above  = GR_BEFORE;  // from the rank before to where they turn
        i32 below  = GR_BEFORE;  // and from there to this one
        for (i32 i = b->segat[r]; i < b->segat[r+1]; i++) {
            GrSeg     *s    = b->segs + i;
            i32        link = b->strands[s->strand].link;
            GraphLink *g    = L->g->links + link;
            b32        back = L->ways[link].back;
            i32        d    = b->items[s->u].x+s->ou - b->items[s->v].x-s->ov;
            i32        u    = grneed(L, b, s, 0);
            i32        v    = grneed(L, b, s, 1);
            far   = grmax(far, d<0 ? -d : d);
            need  = grmax(need, u + v);
            above = grmax(above, (back ? g->lead1 : g->lead0) ? u : 0);
            below = grmax(below, (back ? g->lead0 : g->lead1) ? v : 0);
        }
        if (above>GR_BEFORE || below>GR_BEFORE) {  // beside the title, not over it
            i32 turn = grmin(far/6, GR_RANKFAR) - 2*GR_BEFORE;  // as much as others have there
            need  = grmax(need, above + below + grmax(turn, GR_ASIDE));
            need += r==1 ? first-pad : r==b->last ? last-pad : 0;
        }
        if (r) {
            b->after[r-1] = above;
        }
        b->before[r] = below;
        i32 d = !r ? 0 : r==1 ? first : r==b->last ? last : grmin(grmax(far/6, gap), GR_RANKFAR);
        y += grmax(d, need);
        b->bandy[r] = y;
        y += b->bandh[r];
    }
    b->h   = y + (y & 1);
    b->x0 -= pad + (grflat(b->dir) ? title.h : 0);
    b->x1 += pad;
    b->x1 += (b->x1 - b->x0) & 1;
    b->w   = b->x1 - b->x0;
    if (grflat(b->dir)) {
        i32 more = grmax(title.w - b->h, 0);
        b->h += more;
        for (i32 r = 1; r <= b->last; r++) {  // the ports stay on the borders
            b->bandy[r] += r<b->last ? more/2 : more;
        }
    } else {
        i32 more = grmax(title.w - b->w, 0);
        b->w  += more;
        b->x0 -= more/2;
        b->x1 += more/2;
    }
    i32 mid = (b->x0 + b->x1)/2;
    for (i32 i = 0; i < b->nports; i++) {
        L->ports[b->port0+i].off = b->items[b->n+i].x - mid;
    }
}

// Everything's middle on the page, from the outermost box in.
static void grplaces(GrLay *L)
{
    for (i32 i = 0; i < L->nboxes; i++) {
        GrBox *b    = L->boxes + i;
        b32    flat = grflat(b->dir);
        f64    mid  = (b->x0 + b->x1)/2;
        if (b->group >= 0) {
            GraphGroup *g = L->g->groups + b->group;
            i32 w = (flat ? b->h : b->w)/2;
            i32 h = (flat ? b->w : b->h)/2;
            g->x0 = (i32)b->cx - w;
            g->y0 = (i32)b->cy - h;
            g->x1 = (i32)b->cx + w;
            g->y1 = (i32)b->cy + h;
        }
        for (i32 k = 0; k < b->n; k++) {
            GrItem *it   = b->items + k;
            GrBox  *in   = it->box<0 ? 0 : L->boxes+it->box;
            b32     part = in && in->group<0;  // these line up at the top
            i32     h    = part ? it->h : b->bandh[it->r0];
            GrPt    at   = grpage(b->dir, it->x + it->shift - mid,
                                  b->bandy[it->r0] + h/2 - b->h/2);
            at.x += b->cx;
            at.y += b->cy;
            if (in) {
                in->cx = at.x;
                in->cy = at.y;
            } else {
                GraphNode *node = L->g->nodes + it->node;
                node->x = (i32)at.x;
                node->y = (i32)at.y;
                if (node->bar && (node->w<node->h)!=flat) {
                    i32 w = node->w;
                    node->w = node->h;
                    node->h = w;
                }
            }
            i32 thing = !in ? it->node : in->group<0 ? -1 : L->g->nnodes+in->group;
            for (i32 j = 0; j<2 && thing>=0; j++) {
                GraphSide *s   = grsides(L->g, thing) + j;
                i32        far = it->w/2 - greven(flat ? s->h : s->w)/2;
                GrPt       off = grpage(b->dir, (j ? far : -far) - it->shift, 0);
                s->x = (i32)(at.x + off.x);
                s->y = (i32)(at.y + off.y);
            }
        }
    }
}


// Routes

// What the ith of n links that pass a gap in that order may take of it, so
// that those that turn at its side are apart there.
static GrGap grnarrow(GrGap g, i32 i, i32 n)
{
    f64 most = GR_PORTGAP;
    f64 step = (g.hi - g.lo)/(n + 1);
    step = step<most ? step : most;
    return {g.y, g.lo + step*i, g.hi - step*(n - 1 - i)};
}

// The way past item v's neighbors, or along a lane: the gaps it leaves, at
// most three, on the page as b's flow has it.
static i32 grgaps(GrBox *b, i32 v, i32 *pos, GrGap *gaps)
{
    GrPt    at = grflow(b->dir, b->cx, b->cy);
    f64     dx = at.x - (b->x0 + b->x1)/2;
    f64     dy = at.y - b->h/2;
    GrItem *it = b->items + v;
    i32     r  = it->r0;
    f64     x  = it->x + dx;
    f64     y0 = b->bandy[r] + dy;
    f64     y1 = b->bandy[it->r1] + b->bandh[it->r1] + dy;
    if (r < it->r1) {
        gaps[0] = {y0-b->before[r], x, x};
        gaps[1] = {y1+b->after[it->r1], x, x};
        return 2;
    } else if (r==0 || r==b->last) {
        gaps[0] = grnarrow({y0, b->x0+4+dx, b->x1-4+dx}, pos[it->base], b->rankat[r+1]-b->rankat[r]);
        return 1;
    } else if (r == it->label) {  // at the levels where all others turn: so
        f64 w = it->labelw/2;     // that two don't cross, and cross back
        gaps[0] = {y0-b->before[r], x-w, x+w};
        gaps[1] = {(y0 + y1)/2, x, x};
        gaps[2] = {y1+b->after[r], x-w, x+w};
        return 3;
    }
    f64  lo  = b->x0 + 4;
    f64  hi  = b->x1 - 4;
    i32 *row = b->order + b->rankat[r];
    i32  n   = b->rankat[r+1] - b->rankat[r];
    i32  i   = pos[it->base];
    for (i32 k = -1; k <= 1; k += 2) {
        if (i+k<0 || i+k>=n) {
            continue;
        }
        GrItem *by   = b->items + row[i+k];
        i32     w    = grwidth(by, r);
        f64     side = by->x - k*w/2;               // the neighbor's
        f64     own  = it->x + k*it->w/2;
        f64     edge = w>GR_LANE ? side - k*GR_CLEAR : (side + own)/2 - k*2;
        (k<0 ? lo : hi) = edge;                     // halfway to another lane
    }
    if (it->over[0]) {                              // not over what is beside it
        f64 own = it->x - it->w/2 + it->over[0];
        lo = own>lo ? own : lo;
    }
    if (it->over[1]) {
        f64 own = it->x + it->w/2 - it->over[1];
        hi = own<hi ? own : hi;
    }
    gaps[0] = {y0-b->before[r], lo+dx, hi+dx};
    gaps[1] = {y1+b->after[r], lo+dx, hi+dx};
    return 2;
}

struct GrRect { f64 x0, y0, x1, y1; };

static GrRect grrect(GrLay *L, i32 thing)  // a thing's on the page
{
    if (thing < L->g->nnodes) {
        GraphNode *n = L->g->nodes + thing;
        i32 w = (n->w + 1)/2;
        i32 h = (n->h + 1)/2;
        return {(f64)n->x-w, (f64)n->y-h, (f64)n->x+w, (f64)n->y+h};
    }
    GraphGroup *g = L->g->groups + thing - L->g->nnodes;
    return {(f64)g->x0, (f64)g->y0, (f64)g->x1, (f64)g->y1};
}

// The shortest way from p to q through n gaps, in order of y, into pts,
// with room for n+2. Returns how many.
static i32 grstring(GrLay *L, GrPt p, GrGap *gaps, i32 n, GrPt q, GrPt *pts)
{
    i32 r = 0;
    pts[r++]  = p;
    L->steps -= n + 1;
    for (i32 from = 0; from <= n;) {
        GrPt at    = pts[r-1];
        f64  least = -1e18;  // the slopes that pass all gaps so far
        f64  most  = 1e18;
        i32  left  = from;   // the gaps that say so
        i32  right = from;
        i32  turn  = -1;     // the gap at whose side it must turn
        f64  slope = 0;
        i32  i     = from;
        for (; i<=n && turn<0; i++) {
            GrGap g = i<n ? gaps[i] : GrGap{q.y, q.x, q.x};
            f64   d = g.y - at.y;
            assert(g.lo <= g.hi+1e-6);
            if (d <= 1e-6) {
                continue;
            }
            f64 lo = (g.lo - at.x)/d;
            f64 hi = (g.hi - at.x)/d;
            if (lo > most) {
                turn  = right;
                slope = most;
            } else if (hi < least) {
                turn  = left;
                slope = least;
            } else {
                left  = lo>=least ? i : left;
                least = lo>=least ? lo : least;
                right = hi<=most ? i : right;
                most  = hi<=most ? hi : most;
            }
        }
        if (turn < 0) {
            break;
        }
        f64 y = gaps[turn].y;
        pts[r++] = {at.x + slope*(y - at.y), y};
        from = turn + 1;
    }
    if (r==1 || pts[r-1].x!=q.x || pts[r-1].y!=q.y) {
        pts[r++] = q;
    }
    return r;
}

static f64 grleast(f64 a, f64 b) { return b<a ? b : a; }
static f64 grmost(f64 a, f64 b)  { return b>a ? b : a; }

static f64 grclamp(f64 v, f64 lo, f64 hi)
{
    return v>hi ? hi : v<lo ? lo : v;
}

static f64 grabs(f64 v)
{
    return v<0 ? -v : v;
}

// How far from the middle of a side, w to its ends, a link may meet it.
static f64 grmargin(f64 w)
{
    f64 r = w - (f64)GR_CORNER;
    return r>0 ? r : 0;
}

// Where a link meets a thing, as the box it runs in has it.
static GrEnd grend(GrLay *L, i32 link, i32 thing, b32 upper)
{
    i32    dir  = L->boxes[L->ways[link].box].dir;
    b32    flat = grflat(dir);
    GrRect r    = grrect(L, thing);
    GrPt   at   = grflow(dir, (r.x0 + r.x1)/2, (r.y0 + r.y1)/2);
    GrEnd  e    = {};
    e.thing = thing;
    e.upper = upper;
    e.link  = link;
    e.x     = at.x;
    e.y     = at.y;
    e.w     = (flat ? r.y1-r.y0 : r.x1-r.x0)/2;
    e.h     = (flat ? r.x1-r.x0 : r.y1-r.y0)/2;
    return e;
}

// Where a link goes from its upper or lower end in a box: that which port p
// is in, or for none that which it runs in.
static GrHead grahead(GrLay *L, i32 link, i32 p, b32 upper)
{
    GrWay    *w    = L->ways + link;
    GrBox    *b    = L->boxes + (p<0 ? w->box : L->ports[p].box);
    GrStrand *s    = b->strands + (p<0 ? w->strand : L->ports[p].strand);
    i32       to   = s->lane>=0 ? s->lane : upper ? s->v : s->u;
    i32       port = s->lane>=0 ? -1 : upper ? s->pv : s->pu;
    return {b->items[to].x, port<0 ? 0 : L->ports[port].off};
}

// The link's gaps from its upper end to its lower, where its label is, and
// where it would best meet its ends and the borders it crosses.
static void grway(GrLay *L, i32 link, i32 **pos)
{
    GrWay     *w    = L->ways + link;
    GraphLink *g    = L->g->links + link;
    GrBox     *run  = L->boxes + w->box;
    i32        most = 5;
    for (i32 k = 0; k < 2; k++) {
        for (i32 p = w->port[k]; p >= 0; p = L->ports[p].outer) {
            most += 5;
        }
    }
    GrGap *gaps = gralloc<GrGap>(L, L->a, most);
    if (L->failed) {
        return;
    }

    // From both ends out to where they meet, along the link's own lane:
    // those of the upper from the first, those of the lower from the last
    i32       n   = 0;
    i32       end = most;
    GrGap     three[3];
    GrStrand *s   = run->strands + w->strand;
    for (i32 k = 0; k < 2; k++) {
        for (i32 p = w->port[k];; p = L->ports[p].outer) {
            i32       i = p<0 ? w->box : L->ports[p].box;
            GrBox    *b = L->boxes + i;
            GrStrand *t = p<0 ? s : b->strands+L->ports[p].strand;
            i32       m = grgaps(b, k ? t->v : t->u, pos[i], three);
            gaps[k ? --end : n++] = three[k ? 0 : m-1];
            if (t->lane>=0 && (!k || p>=0)) {
                m = grgaps(b, t->lane, pos[i], three);
                for (i32 j = 0; j < m; j++) {
                    gaps[k ? --end : n++] = three[k ? m-1-j : j];
                }
            }
            if (p < 0) {
                break;
            }
            grgaps(b, k ? t->u : t->v, pos[i], three);
            L->ports[p].end     = grend(L, link, L->g->nnodes+b->group, !k);
            L->ports[p].end.gap = gaps + (k ? --end : n++);
            *L->ports[p].end.gap = three[0];
        }
    }
    assert(end >= n);
    for (i32 i = 0; end+i < most; i++) {
        gaps[n+i] = gaps[end+i];
    }
    w->gaps  = gaps;
    w->ngaps = n + most - end;
    for (i32 p = w->port[1]; p >= 0; p = L->ports[p].outer) {
        L->ports[p].end.gap -= end - n;
    }

    if (s->lane>=0 && run->items[s->lane].label>=0) {
        GrItem *lane = run->items + s->lane;
        i32     r    = lane->label;
        GrPt    at   = grpage(run->dir, lane->x - (run->x0 + run->x1)/2,
                              run->bandy[r] + run->bandh[r]/2 - run->h/2);
        g->labelx = (i32)(at.x + run->cx);
        g->labely = (i32)(at.y + run->cy);
    }

    GrPt  tips[2];
    Arena tmp = *L->a;
    GrPt *pts = gralloc<GrPt>(L, &tmp, w->ngaps+2);
    if (L->failed) {
        return;
    }
    for (i32 k = 0; k < 2; k++) {
        b32    last = k != w->back;
        GrEnd *e    = w->end + k;
        *e = grend(L, link, grthing(L->g, last ? g->to : g->from), !k);
        e->turn = grahead(L, link, w->port[k], !k);
        e->wide = last ? g->wide1 : g->wide0;
        e->more = last ? g->more1 : g->more0;
        e->lead = !(last ? g->lead1 : g->lead0) ? 0 : (last ? g->room1 : g->room0) + GR_TURN;
        tips[k] = {e->x, e->y + (k ? -e->h : e->h)};
    }
    n = grstring(L, tips[0], w->gaps, w->ngaps, tips[1], pts);
    for (i32 k = 0; k < 2; k++) {
        // From a node's middle, by the side it must
        GrEnd *e     = w->end + k;
        GrPt   to    = pts[k ? n-2 : 1];
        f64    room  = grmargin(e->w);
        f64    ahead = k ? e->y-to.y : to.y-e->y;
        f64    d     = to.x - e->x;
        d = e->thing<L->g->nnodes ? d*e->h/(ahead>1e-6 ? ahead : 1e-6) : d;
        e->tip = grclamp(d, -room, room);
        for (i32 p = w->port[k]; p >= 0; p = L->ports[p].outer) {
            GrEnd *o = &L->ports[p].end;
            f64    y = o->gap->y;
            i32    i = 1;
            for (; i<n-1 && pts[i].y<y; i++) {}
            f64 h = pts[i].y - pts[i-1].y;
            f64 x = pts[i].x - (h>1e-6 ? (pts[i].y - y)/h*(pts[i].x - pts[i-1].x) : 0);
            o->turn = grahead(L, link, L->ports[p].outer, !k);
            o->turn.off += L->ports[p].off;
            o->tip  = grclamp(x - o->x, -grmargin(o->w), grmargin(o->w));
        }
    }
}

static b32 grendless(GrEnd **a, GrEnd **b)
{
    GrEnd *x = *a;
    GrEnd *y = *b;
    if (x->thing != y->thing) {
        return x->thing < y->thing;
    } else if (x->upper != y->upper) {
        return x->upper < y->upper;
    } else if (x->turn.x != y->turn.x) {
        return x->turn.x < y->turn.x;
    } else if (x->turn.off != y->turn.off) {
        return x->turn.off < y->turn.off;
    } else if (x->tip != y->tip) {
        return x->tip < y->tip;
    }
    return x->link < y->link;
}

struct GrMeet {
    GrPt p;
    b32  ok;
};

// Where a line from p on through t first meets the outline of a node or a
// group that has t on its box's side. Not ok: it passes a corner.
static GrMeet grmeet(GrLay *L, i32 thing, GrPt p, GrPt t)
{
    GraphNode *n = thing<L->g->nnodes ? L->g->nodes+thing : 0;
    GrMeet     r = {t, !n || !n->noutline};
    f64        dx    = t.x - p.x;
    f64        dy    = t.y - p.y;
    f64        least = 1e18;
    for (i32 i = 0; !r.ok && i<n->noutline; i++) {
        ChartPt a  = n->outline[i];
        ChartPt b  = n->outline[i+1<n->noutline ? i+1 : 0];
        f64     ex = b.x - a.x;
        f64     ey = b.y - a.y;
        f64     ax = (f64)n->x + a.x - p.x;
        f64     ay = (f64)n->y + a.y - p.y;
        f64     k  = dx*ey - dy*ex;
        if (grabs(k) < 1e-9) {
            continue;
        }
        f64 u = (ax*ey - ay*ex)/k;
        f64 v = (ax*dy - ay*dx)/k;
        if (u>0 && v>=-1e-6 && v<=1+1e-6 && u<least) {
            least = u;
        }
    }
    if (!r.ok && least<1e18) {
        r.p  = {p.x + dx*least, p.y + dy*least};
        r.ok = 1;
    }
    return r;
}

// How far right of its middle links may end on that side of a thing: up to
// its corner, but on a slanted outline only up to its loops.
static f64 grright(GrLay *L, GrEnd *e)
{
    f64 r    = grmargin(e->w);
    i32 last = L->loop[e->thing];
    if (last < 0) {
        return r;
    }
    for (; L->ways[last].next >= 0; last = L->ways[last].next) {}
    i32    dir  = L->boxes[L->in[e->thing]].dir;
    f64    half = L->ways[last].half + GR_ENDGAP/2;
    f64    y    = e->y + (e->upper ? half : -half);
    GrPt   side = grpage(dir, e->x + e->w, y);
    GrMeet on   = grmeet(L, e->thing, grpage(dir, e->x + e->w + 1, y), side);
    f64    most = on.ok ? grflow(dir, on.p.x, on.p.y).x - e->x : 0;
    return grclamp(most, 0, r);
}

// Puts the ends on one side of a box in the order their links come from,
// and far enough apart where there is room, each moved as little as can be.
// If one runs straight on from there, all do for as far, or one that leans
// could cross it.
// What is beside one is on the side of the middle, so between two that have
// such, and beside the only one of a box within the box's least width.
// Where links end at a group, those that go on into it keep apart from them
// too.
static void grapart(GrLay *L)
{
    Arena   tmp  = *L->a;
    iz      most = 2*(iz)L->g->nlinks + L->nports;
    GrEnd **ends = gralloc<GrEnd *>(L, &tmp, most);
    f64    *past = gralloc<f64>(L, &tmp, most);  // from the first, at least
    f64    *pool = gralloc<f64>(L, &tmp, most);  // ends that move as one:
    i32    *size = gralloc<i32>(L, &tmp, most);  //   their mean, how many
    if (L->failed || !fits(&tmp, (most + 2)*(iz)sizeof(GrEnd *))) {
        L->failed = 1;
        return;
    }
    i32 n = 0;
    for (i32 i = 0; i < 2*L->g->nlinks; i++) {
        if (L->ways[i/2].box>=0 && !L->g->links[i/2].hidden) {
            ends[n++] = L->ways[i/2].end + i%2;
        }
    }
    for (i32 i = 0; i < L->nports; i++) {
        if (!L->g->links[L->ports[i].link].hidden) {
            ends[n++] = &L->ports[i].end;
        }
    }
    sort(ends, n, grendless, tmp);
    for (i32 i = 0, next; i < n; i = next) {
        GrEnd *e    = ends[i];
        i32    lead = 0;
        for (next = i; next<n && ends[next]->thing==e->thing && ends[next]->upper==e->upper; next++) {
            lead = grmax(lead, ends[next]->lead);
        }
        past[i] = 0;
        for (i32 k = i; k < next; k++) {
            GrEnd *a = ends[k];
            a->nth   = k - i;
            a->of    = next - i;
            a->lead  = lead;
            a->after = 2*a->nth+1<a->of || (2*a->nth+1==a->of && a->tip<=0);
            if (k > i) {
                GrEnd *b   = ends[k-1];
                i32    own = a->after ? 0 : grpast(a->more);
                f64    gap = (a->wide + b->wide)/2.0 + own + (b->after ? grpast(b->more) : 0);
                past[k] = past[k-1] + grmost(gap, GR_ENDGAP);
            }
        }
        f64 left  = grmargin(e->w);
        f64 right = grright(L, e);
        f64 all   = past[next-1];
        f64 scale = all>left+right ? (left + right)/all : 1;
        i32 np    = 0;
        for (i32 k = i; k < next; k++) {
            past[k] *= scale;
            pool[np]   = ends[k]->tip - past[k];
            size[np++] = 1;
            for (; np>1 && pool[np-2]>=pool[np-1]; np--) {
                i32 both = size[np-2] + size[np-1];
                pool[np-2] = (pool[np-2]*size[np-2] + pool[np-1]*size[np-1])/both;
                size[np-2] = both;
            }
        }
        all *= scale;
        for (i32 k = i, p = 0; k < next; k++) {
            ends[k]->tip = grclamp(pool[p] + past[k], -left + past[k], right - (all - past[k]));
            p += !--size[p];
        }

        // One that goes on may pass anywhere between the ends beside it
        f64 lo = -1e18;
        f64 hi = 1e18;
        for (i32 k = i, j = next-1; k < next; k++, j--) {
            GrEnd *a = ends[k];
            GrEnd *b = ends[j];
            f64    x = a->x + a->tip;
            f64    y = b->x + b->tip;
            if (a->gap) {
                a->gap->lo = grclamp(a->gap->lo, lo, x);
            } else {
                lo = x + (f64)GR_ENDGAP*scale;
            }
            if (b->gap) {
                b->gap->hi = grclamp(b->gap->hi, y, hi);
            } else {
                hi = y - (f64)GR_ENDGAP*scale;
            }
        }
    }
}

// How much of a line of length l a curve at one of its ends may take: half,
// and where something is drawn at the other end, not that but for a little.
static f64 grshare(f64 l, i32 room)
{
    f64 r     = l - room;
    f64 least = grleast(l/5, GR_TURN);
    r = r<least ? least : r;
    return r<l/2 ? r : l/2;
}

// How far from straight a way through a, b and c is: 0 for not at all, up
// to 2.
static f64 grbend(GrPt a, GrPt b, GrPt c)
{
    f64 lu = pdflen(a.x-b.x, a.y-b.y);
    f64 lv = pdflen(c.x-b.x, c.y-b.y);
    return lu<1e-6 || lv<1e-6 ? 0 : pdflen((a.x-b.x)/lu + (c.x-b.x)/lv,
                                           (a.y-b.y)/lu + (c.y-b.y)/lv);
}

// Whether a way from a on through b to c is as good as straight there.
static b32 grstraight(GrPt a, GrPt b, GrPt c)
{
    f64 x   = c.x - a.x;
    f64 y   = c.y - a.y;
    f64 off = (b.x-a.x)*y - (b.y-a.y)*x;  // from the line, times its length
    return off*off <= 0.01*(x*x + y*y);
}

// The way through n points, which it changes, with its corners rounded,
// straying at most 3 from them, into pts, with room for 7 a corner and 2
// more. Returns how many.
static i32 grsmooth(GrPt *p, i32 n, i32 room0, i32 room1, GrPt *pts)
{
    i32 m = 1;
    for (i32 i = 1; i < n; i++) {  // without those it goes straight through
        if (i==n-1 || !grstraight(p[m-1], p[i], p[i+1])) {
            p[m++] = p[i];
        }
    }
    n = m;
    i32 r = 0;
    pts[r++] = p[0];
    for (i32 i = 1; i+1 < n; i++) {
        GrPt b  = p[i];
        f64  lu = pdflen(p[i-1].x-b.x, p[i-1].y-b.y);
        f64  lv = pdflen(p[i+1].x-b.x, p[i+1].y-b.y);
        f64  k  = 12/grbend(p[i-1], b, p[i+1]);
        f64  ku = i==1   ? grshare(lu, room0) : lu/2;
        f64  kv = i==n-2 ? grshare(lv, room1) : lv/2;
        k = k<ku ? k : ku;
        k = k<kv ? k : kv;
        for (i32 j = 0; j < 7; j++) {
            f64 t = j/6.0;
            f64 u = (1-t)*(1-t)*k/lu;
            f64 v = t*t*k/lv;
            pts[r++] = {b.x + (p[i-1].x-b.x)*u + (p[i+1].x-b.x)*v,
                        b.y + (p[i-1].y-b.y)*u + (p[i+1].y-b.y)*v};
        }
    }
    pts[r++] = p[n-1];
    return r;
}

// Keeps a link's points, from its start to its end.
static void grkeep(GrLay *L, Arena *perm, i32 link, GrPt *pts, i32 n, b32 back)
{
    GraphLink *g = L->g->links + link;
    g->pts = gralloc<ChartPt>(L, perm, n);
    if (g->pts) {
        g->npts = n;
        for (i32 i = 0; i < n; i++) {
            GrPt p = pts[back ? n-1-i : i];
            g->pts[i] = {(f32)p.x, (f32)p.y};
        }
    }
}

static void grroute(GrLay *L, Arena *perm, i32 link)
{
    GrWay     *w     = L->ways + link;
    GraphLink *g     = L->g->links + link;
    i32        dir   = L->boxes[w->box].dir;
    i32        room0 = grmax(w->back ? g->room1 : g->room0, w->end[0].lead - GR_TURN);
    i32        room1 = grmax(w->back ? g->room0 : g->room1, w->end[1].lead - GR_TURN);
    Arena      tmp   = *L->a;
    GrPt      *way   = gralloc<GrPt>(L, &tmp, w->ngaps+4);
    GrPt      *pts   = gralloc<GrPt>(L, &tmp, 7*(iz)w->ngaps + 30);
    if (L->failed) {
        return;
    }
    GrPt tips[2];
    for (i32 k = 0; k < 2; k++) {  // on the outlines, straight in
        GrEnd *e   = w->end + k;
        f64    y   = e->y + (k ? -e->h : e->h);
        GrPt   out = grpage(dir, e->x + e->tip, y + (k ? -1 : 1));
        GrPt   in  = grmeet(L, e->thing, out, grpage(dir, e->x + e->tip, y)).p;
        tips[k] = grflow(dir, in.x, in.y);
    }
    for (i32 k = 0; k < 2; k++) {
        GrGap *p = w->gaps + (k ? w->ngaps-1 : 0);
        *p = grnarrow(*p, w->end[k].nth, w->end[k].of);
        if (w->end[k].lead) {  // it comes to it straight
            p->lo = grleast(p->lo, tips[k].x);
            p->hi = grmost(p->hi, tips[k].x);
        }
        (k!=w->back ? g->after1 : g->after0) = w->end[k].after;
    }
    GrPt a = {tips[0].x, tips[0].y + w->end[0].lead};
    GrPt b = {tips[1].x, tips[1].y - w->end[1].lead};
    i32  n = 0;
    way[n]  = tips[0];
    n      += w->end[0].lead > 0;
    n      += grstring(L, a, w->gaps, w->ngaps, b, way+n);
    way[n]  = tips[1];
    n      += w->end[1].lead > 0;
    for (i32 i = 0; i < n; i++) {
        way[i] = grpage(dir, way[i].x, way[i].y);
    }
    for (i32 k = 0; k < 2; k++) {  // or what comes before that
        GrPt  *end = way + (k ? n-1 : 0);
        GrMeet on  = grmeet(L, w->end[k].thing, way[k ? n-2 : 1], *end);
        *end = on.ok ? on.p : *end;
    }
    n = grsmooth(way, n, room0, room1, pts);
    grkeep(L, perm, link, pts, n, w->back);
}

// A link from a thing to itself: a loop beside it, further along the text.
static void grloop(GrLay *L, Arena *perm, i32 thing, i32 link)
{
    GrWay     *w    = L->ways + link;
    GraphLink *g    = L->g->links + link;
    i32        dir  = L->boxes[L->in[thing]].dir;
    b32        flat = grflat(dir);
    GrRect     r    = grrect(L, thing);
    GrPt       at   = grflow(dir, (r.x0 + r.x1)/2, (r.y0 + r.y1)/2);
    f64        side = at.x + (flat ? r.y1-r.y0 : r.x1-r.x0)/2;
    f64        h    = (flat ? r.x1-r.x0 : r.y1-r.y0)/2 - 2;
    i32        n    = 0;
    i32        past = 0;  // how many go around this one
    f64        most = 0;  // the last one's half
    for (i32 i = L->loop[thing]; i >= 0; i = L->ways[i].next) {
        n++;
        past = i==link ? 0 : past + 1;
        most = L->ways[i].half;
    }
    f64        gap  = grleast(h/n, GR_ENDGAP);  // between ends, where not all fit beside it
    f64        half = most>h ? grleast(w->half, h - gap*past) : w->half;
    GrPt       way[8];
    GrPt       pts[2 + 7*6];
    i32        nway = w->out ? 8 : 6;
    for (i32 k = 0; k < 2; k++) {  // its first half, and that again on the other side
        i32 i = k ? nway-1 : 0;
        i32 d = k ? -1 : 1;
        f64 y = at.y - d*w->half;
        way[i] = {side, at.y - d*half};
        if (w->out) {
            way[i+d] = {side+w->out, at.y - d*half};
        }
        way[k ? nway/2+1 : nway/2-2] = {side+w->lead,  y};
        way[k ? nway/2   : nway/2-1] = {side+w->reach, y};
        GrPt out = grpage(dir, side+9, way[i].y);
        GrPt on  = grmeet(L, thing, out, grpage(dir, way[i].x, way[i].y)).p;
        way[i] = grflow(dir, on.x, on.y);
    }
    i32 npts = grsmooth(way, nway, g->room0, g->room1, pts);
    for (i32 i = 0; i < npts; i++) {
        pts[i] = grpage(dir, pts[i].x, pts[i].y);
    }
    grkeep(L, perm, link, pts, npts, 0);
    g->after0 = dir!=GD_BT && dir!=GD_RL;
    g->after1 = !g->after0;
    i32  labelw = greven(flat ? g->labelh : g->labelw);
    GrPt label  = grpage(dir, side + w->reach + 1 + labelw/2, at.y);
    g->labelx = (i32)label.x;
    g->labely = (i32)label.y;
}


// The last of it

// How many links run through a title at x: only one that crosses the
// group's border can.
static i32 grthrough(GrLay *L, GrBox *b, i32 x)
{
    GraphGroup *g  = L->g->groups + b->group;
    f32         x0 = (f32)x - 1.7f;  // never right at a straight link
    f32         x1 = (f32)(x + g->titlew) + 1.7f;
    f32         y0 = (f32)g->titley;
    f32         y1 = (f32)(g->titley + g->titleh);
    i32         r  = 0;
    for (i32 i = 0; i < b->nports; i++) {
        i32        at   = L->ports[b->port0+i].link;
        GraphLink *link = L->g->links + at;
        b32        hit  = 0;
        L->steps -= L->ways[at].ngaps + 1;
        for (i32 k = 1; k<link->npts && !hit; k++) {
            ChartPt p = link->pts[k-1];
            ChartPt q = link->pts[k];
            if (p.y > q.y) {
                ChartPt swap = p;
                p = q;
                q = swap;
            }
            if (q.y<=y0 || p.y>=y1) {
                continue;
            }
            f32 slope = q.y>p.y ? (q.x - p.x)/(q.y - p.y) : 0;  // the part beside it
            f32 a     = p.y<y0 ? p.x + (y0 - p.y)*slope : p.x;
            f32 z     = q.y>y1 ? p.x + (y1 - p.y)*slope : q.x;
            hit = (a<z ? a : z)<x1 && (a<z ? z : a)>x0;
        }
        r += hit;
    }
    return r;
}

// Titles go where fewest links do: in the middle, or else left or right.
static void grtitles(GrLay *L)
{
    for (i32 i = 0; i < L->nboxes; i++) {
        GrBox *b = L->boxes + i;
        if (b->group < 0) {
            continue;
        }
        GraphGroup *g = L->g->groups + b->group;
        i32 at[3] = {(g->x0 + g->x1 - g->titlew)/2, g->x0 + GR_TITLEPAD,
                     g->x1 - GR_TITLEPAD - g->titlew};
        i32 least = -1;
        g->titley = g->y0 + GR_TITLETOP;
        for (i32 k = 0; k<3 && least; k++) {
            i32 n = grthrough(L, b, at[k]);
            if (least<0 || n<least) {
                least     = n;
                g->titlex = at[k];
            }
        }
    }
}

// Where on the page what is beside a link's start or its end goes: as far
// along the link as the room there.
static GrRect grbeside(GraphLink *l, b32 last)
{
    ChartPt p     = l->pts[last ? l->npts-1 : 0];
    ChartPt q     = l->pts[last ? l->npts-2 : 1];
    f64     dx    = q.x - p.x;
    f64     dy    = q.y - p.y;
    b32     flat  = grabs(dx) > grabs(dy);
    b32     after = last ? l->after1 : l->after0;
    f64     room  = last ? l->room1 : l->room0;
    f64     more  = last ? l->more1 : l->more0;
    f64     half  = (last ? l->wide1 : l->wide0)/2.0;
    f64     along = flat ? p.x : p.y;
    f64     far   = along + ((flat ? dx : dy)<0 ? -room : room);
    f64     lo    = (flat ? p.y : p.x) + (after ? half : -half - more);
    GrRect  r     = {grleast(along, far), lo, grmost(along, far), lo + more};
    return flat ? r : GrRect{r.y0, r.x0, r.y1, r.x1};
}

static GrRect graround(GrRect a, GrRect b)  // both
{
    return {grleast(a.x0, b.x0), grleast(a.y0, b.y0), grmost(a.x1, b.x1), grmost(a.y1, b.y1)};
}

// Moves everything so that it begins at 0,0.
static void grmove(GrLay *L)
{
    Graph *g  = L->g;
    f64    x0 = 1e9;
    f64    y0 = 1e9;
    f64    x1 = -1e9;
    f64    y1 = -1e9;
    for (i32 i = 0; i < g->nnodes+g->ngroups+g->nlinks; i++) {
        i32    k = i - g->nnodes - g->ngroups;
        GrRect r = {1e9, 1e9, -1e9, -1e9};
        if (k < 0) {
            r = grrect(L, i);
            for (i32 j = 0; j < 2; j++) {
                GraphSide *s = grsides(g, i) + j;
                if (s->w>0 && s->h>0) {
                    r = graround(r, {s->x - s->w/2.0, s->y - s->h/2.0, s->x + s->w/2.0, s->y + s->h/2.0});
                }
            }
        } else {
            GraphLink *l = g->links + k;
            if (l->npts && l->labelw>0 && l->labelh>0) {
                f64 w = l->labelw/2.0;
                f64 h = l->labelh/2.0;
                r = {l->labelx-w, l->labely-h, l->labelx+w, l->labely+h};
            }
            for (i32 j = 0; j < l->npts; j++) {
                r = graround(r, {l->pts[j].x, l->pts[j].y, l->pts[j].x, l->pts[j].y});
            }
            for (i32 j = 0; j < 2; j++) {
                r = l->npts && (j ? l->more1 : l->more0) ? graround(r, grbeside(l, j)) : r;
            }
        }
        x0 = grleast(x0, r.x0);
        y0 = grleast(y0, r.y0);
        x1 = grmost(x1, r.x1);
        y1 = grmost(y1, r.y1);
    }
    if (x1 < x0) {
        return;
    }
    i32 dx = -(i32)chartfloor(x0);
    i32 dy = -(i32)chartfloor(y0);
    for (i32 i = 0; i < g->nnodes; i++) {
        g->nodes[i].x += dx;
        g->nodes[i].y += dy;
    }
    for (i32 i = 0; i < 2*(g->nnodes + g->ngroups); i++) {
        GraphSide *s = grsides(g, i/2) + i%2;
        s->x += dx;
        s->y += dy;
    }
    for (i32 i = 0; i < g->ngroups; i++) {
        GraphGroup *p = g->groups + i;
        p->x0     += dx;
        p->y0     += dy;
        p->x1     += dx;
        p->y1     += dy;
        p->titlex += dx;
        p->titley += dy;
    }
    for (i32 i = 0; i < g->nlinks; i++) {
        GraphLink *l = g->links + i;
        l->labelx += dx;
        l->labely += dy;
        for (i32 k = 0; k < l->npts; k++) {
            l->pts[k].x += (f32)dx;
            l->pts[k].y += (f32)dy;
        }
    }
    g->w = (i32)chartceil(x1) + dx;
    g->h = (i32)chartceil(y1) + dy;
}

// How wide each thing is at least with what is beside the only link that
// ends on a side of it, on either side of that.
static void grwide(GrLay *L)
{
    i32 things = L->g->nnodes + L->g->ngroups;
    L->least = gralloc<i32>(L, L->a, things);
    Arena tmp   = *L->a;
    i32  *count = gralloc<i32>(L, &tmp, 2*(iz)things);
    for (i32 i = 0; i<4*L->g->nlinks && !L->failed; i++) {  // counted, then again
        i32        at   = i/2 % L->g->nlinks;
        GraphLink *g    = L->g->links + at;
        b32        last = i & 1;
        i32        k    = 2*grthing(L->g, last ? g->to : g->from) + (last != L->ways[at].back);
        if (L->ways[at].box<0 || g->hidden) {
            continue;
        } else if (i < 2*L->g->nlinks) {
            count[k]++;
        } else if (count[k] == 1) {
            i32 wide = last ? g->wide1 + 2*g->more1 : g->wide0 + 2*g->more0;
            L->least[k/2] = grmax(L->least[k/2], greven(wide));
        }
    }
}

// The room that what is at links' ends will take on each node's upper and on
// its lower side, as the flow has them (ends), so that the caller can make
// one with more than it has longer. Loops and hidden links don't count: how
// long the side with the loops must be is in loops, 0 if all are plain, as
// those share what there is. It doesn't look at the sizes of nodes.
static void graphends(Arena scratch, Graph *g)
{
    GrLay lay = {};
    lay.g = g;
    lay.a = &scratch;
    grboxes(&lay);
    if (!lay.failed) {
        grstrands(&lay);
        grwide(&lay);
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        GraphNode *n    = g->nodes + i;
        b32        wide = 0;
        n->ends[0] = n->ends[1] = n->loops = 0;
        if (!lay.failed && lay.loop[i]>=0) {
            grloops(&lay, i, grflat(lay.boxes[lay.in[i]].dir), GR_SIZEMAX, GR_SIZEMAX);
            for (i32 k = lay.loop[i]; k >= 0; k = lay.ways[k].next) {
                GraphLink *link = g->links + k;
                wide    |= link->lead0 || link->lead1 || link->wide0>GR_ENDGAP || link->wide1>GR_ENDGAP;
                n->loops = wide ? 2*lay.ways[k].half + 4 : 0;
            }
        }
    }
    i32 *n = gralloc<i32>(&lay, &scratch, 2*(iz)g->nnodes);  // ends on each side
    for (i32 i = 0; i<4*g->nlinks && !lay.failed; i++) {     // counted, then again
        b32        again = i >= 2*g->nlinks;
        i32        k     = i - (again ? 2*g->nlinks : 0);
        GraphLink *link  = g->links + k/2;
        GrWay     *w     = lay.ways + k/2;
        i32        node  = k&1 ? link->to : link->from;
        i32        side  = k&1 ? !!w->back : !w->back;
        if (w->box>=0 && !link->hidden && node>=0) {
            i32 wide = k&1 ? link->wide1 : link->wide0;
            i32 more = k&1 ? link->more1 : link->more0;
            more = n[2*node+side]>1 ? grpast(more) : more;
            g->nodes[node].ends[side] += again ? grmax(wide, GR_ENDGAP) + more : 0;
            n[2*node+side]            += !again;
        }
    }
}

// Places all of a graph, its links' points in perm. Returns 0 when that
// takes more steps than it has, or more memory than there is.
static b32 graphlayout(Arena *perm, Arena scratch, Graph *g)
{
    GrLay lay = {};
    GrLay *L  = &lay;
    L->g     = g;
    L->a     = &scratch;
    L->steps = g->steps;
    L->spare = 1000000;
    g->w     = 0;
    g->h     = 0;
    for (i32 i = 0; i < g->nlinks; i++) {
        g->links[i].pts    = 0;
        g->links[i].npts   = 0;
        g->links[i].labelx = 0;
        g->links[i].labely = 0;
    }
    grboxes(L);
    if (!L->failed) {
        grstrands(L);
        grwide(L);
    }

    // Ranks and an order for each box, from the innermost out, then orders
    // for all together
    for (i32 i = L->nboxes-1; i>=0 && !L->failed; i--) {
        GrBox *b = L->boxes + i;
        grsizes(L, b);
        grrank(L, b, grlimit(L, b));
        if (!L->failed) {
            groffsets(L, b);
            grorder(L, b, 0, *L->a);
        }
    }
    if (!L->failed) {
        grsettle(L, *L->a);
    }
    for (i32 i = L->nboxes-1; i>=0 && !L->failed; i--) {
        GrBox *b = L->boxes + i;
        grsizes(L, b);
        groffsets(L, b);
        gracross(L, b, b->order, *L->a);
        if (!L->failed) {
            gralong(L, b);
        }
    }
    if (L->failed) {
        g->steps = L->steps;
        return 0;
    }
    grplaces(L);

    i32 **pos = gralloc<i32 *>(L, L->a, L->nboxes);
    for (i32 i = 0; i<L->nboxes && !L->failed; i++) {
        GrOrder o = {};
        o.b   = L->boxes + i;
        o.at  = o.b->order;
        o.pos = pos[i] = gralloc<i32>(L, L->a, o.b->rankat[o.b->last+1]);
        for (i32 r = 0; r<=o.b->last && !L->failed; r++) {
            grnumber(&o, r);
        }
    }
    for (i32 i = 0; i<g->nlinks && !L->failed; i++) {
        if (L->ways[i].box >= 0) {
            grway(L, i, pos);
            L->failed |= L->steps < 0;
        }
    }
    if (!L->failed) {
        grapart(L);
    }
    for (i32 i = 0; i<g->nlinks && !L->failed; i++) {
        if (L->ways[i].box>=0 && !g->links[i].hidden) {
            grroute(L, perm, i);
            L->failed |= L->steps < 0;
        }
    }
    for (i32 i = 0; i<g->nnodes+g->ngroups && !L->failed; i++) {
        for (i32 k = L->loop[i]; k>=0 && !L->failed; k = L->ways[k].next) {
            grloop(L, perm, i, k);
        }
    }
    if (!L->failed) {
        grtitles(L);
        grmove(L);
    }
    g->steps = L->steps;
    return !L->failed && L->steps>=0;
}
