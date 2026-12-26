// Places the nodes of a Sankey diagram and the ribbons of its flows
//
// An SkGraph comes with its flows, each an amount from one node to
// another, and with how high each node's label is. skcolumns gives every
// node its column, and sklayout its height and place, and each flow's
// ribbon its height, the same all along, and where it leaves, passes and
// arrives. What they stand for, their text and their colors are the
// caller's (diagram.cpp), and so is how far apart the columns are.
//
//   1. A node's column is how many flows lead there one after another, at
//      most, or as another alignment has it.
//   2. A flow that passes columns is an item in each of them, as a node is
//      in its own, so that no ribbon runs over a node. All items get one
//      order, from the top down, and each column has them in that: so what
//      passes a column together never crosses there. From the order the
//      flows are given in, and then from some at random, one item after
//      another goes where the least crosses, until none has a better place,
//      and the best that comes of these is it (skorder). What crosses counts
//      by its area, about.
//   3. All heights are to one scale: that at which the fullest column, its
//      nodes and what passes them, adds up to what is asked for (skheights).
//   4. The items get places at which the ribbons run as level as can be, the
//      highest first of all, but none too steeply (skplace): a problem for
//      graph.cpp's solver. To fill a height, 3 and 4 are done again to
//      greater scales, but the order stays, as it does from one layout of
//      the same flows to another (SkGraph.order).
//
// Parts that no flow joins are one above the other. Everything is in
// whole numbers, parts of a unit, so it comes out the same everywhere. The
// work is counted: the search for an order ends early when it gets long,
// and a graph that takes too many turns even so, or too much memory, has no
// layout. As graph.cpp, this has no ImGui, no os_*, no libm, and nothing
// static that changes.
//
// After Bachmaier, Brandenburg, Brunner and Huebner, "Global k-Level
// Crossing Reduction" (2011), and what graph.cpp's solver is after.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {   // which column a node is in
    SKA_JUSTIFY,  // after all that lead to it, the last if it leads nowhere
    SKA_LEFT,     // after all that lead to it
    SKA_RIGHT,    // before all that it leads to
    SKA_CENTER,   // as left, but one that nothing leads to is right before
};                //   the first that it leads to

enum : i32 {
    SK_ONE   = 16,         // parts of a unit, which all below are in
    SK_APART = 12*SK_ONE,  // between the nodes of a column
    SK_PASS  = 7*SK_ONE,   // beside a ribbon that passes
    SK_TEXT  = 2*SK_ONE,   // beside a label
    SK_THIN  = 2*SK_ONE,   // a node's height at least
    SK_FULL  = 240*SK_ONE, // the fullest column, where what crosses is weighed
};

struct SkNode {
    i32 label;     // how high its label is, its middle at the node's
    i32 col;       // out: skcolumns
    i32 y, h;      // out: its top and its height
};

struct SkFlow {
    i32 from, to;
    f64 v;         // not negative
    i32 h;         // out: its ribbon's height,
    i32 y0, y1;    //   its top where it leaves and arrives,
    i32 pass;      //   and in the columns between, if there are any
};

struct SkGraph {
    SkNode *nodes;
    i32     nnodes;
    SkFlow *flows;
    i32     nflows;
    i32     ncols;  // out: skcolumns
    i32     bars;   // what the heights in the fullest column add up to
    i32     most;   //   and at most, where that makes it all as high as fill,
    i32     fill;   //   about, but not higher; or 0
    i32     bend;   // how far up or down a ribbon may go to the next column
                    //   before it is steep
    i64     steps;  // the work it may take; out: what is left of that
    i32    *order;  // null, or as many as nodes and flows: the order found, for
                    //   another layout of the same flows; zeros before the first
    i32     h;      // out: everything is from 0 to this
    i32     least;  //   and would be to this with no height to fill
};


// Columns

// How many of the first n flows lead to each node one after another, at
// most, or from it if back. 0 if they go in a circle.
static b32 skdepths(SkGraph *g, i32 n, b32 back, i32 *depth)
{
    for (i32 i = 0; i < g->nnodes; i++) {
        depth[i] = 0;
    }
    for (b32 more = 1; more;) {
        more = 0;
        for (i32 i = 0; i < n; i++) {
            i32 a = back ? g->flows[i].to   : g->flows[i].from;
            i32 b = back ? g->flows[i].from : g->flows[i].to;
            if (depth[b] <= depth[a]) {
                depth[b] = depth[a] + 1;
                more = 1;
                if (depth[b] == g->nnodes) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

// Each node's column, and how many there are. If flows go in a circle, the
// first that leads back to where it is from, by some before it, else -1.
// room is for two of each node.
static i32 skcolumns(SkGraph *g, i32 align, i32 *room)
{
    i32 *depth = room;
    i32 *high  = room + g->nnodes;
    if (!skdepths(g, g->nflows, 0, depth)) {
        i32 lo = 0;  // so many don't
        i32 hi = g->nflows;
        while (hi-lo > 1) {
            i32 mid = (lo + hi)/2;
            if (skdepths(g, mid, 0, depth)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        return hi - 1;
    }
    skdepths(g, g->nflows, 1, high);
    g->ncols = 0;
    for (i32 i = 0; i < g->nnodes; i++) {
        g->ncols = grmax(g->ncols, depth[i] + 1);
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        i32 col = depth[i];
        col = align==SKA_RIGHT ? g->ncols-1 - high[i] : col;
        col = align==SKA_JUSTIFY && !high[i] ? g->ncols-1 : col;
        col = align==SKA_CENTER && !col ? g->ncols : col;
        g->nodes[i].col = col;
    }
    for (i32 i = 0; i<g->nflows && align==SKA_CENTER; i++) {
        SkFlow *f = g->flows + i;
        if (!depth[f->from]) {
            i32 *col = &g->nodes[f->from].col;
            *col = grmin(*col, depth[f->to] - 1);
        }
    }
    return -1;
}


// A layout under way

struct SkItem {  // what has a place in columns: a node, or a flow in all it passes
    i32 c0, c1;  // those it is in
    i32 h;
    i32 more;    // how far its label stands out above it, and below
    i32 rank;    // where it was in the first order
    i32 y;
    b32 pass;    // a flow's
};

struct SkRun {   // of a ribbon, from one column to the next
    i32 end[2];  // the items there
    i32 off[2];  // its top below theirs
    i32 flow;
};

struct SkLay {
    SkGraph *g;
    f64      full;     // what the flows and nodes of the fullest column are
    SkItem  *items;    // the nodes, then the flows that pass columns
    i32      nitems;
    SkRun   *runs;
    i32      nruns;
    i32     *lane;     // a flow's item in the columns it passes, or -1
    i32     *weight;   //   its part in what crosses
    i32     *high;     //   and its ribbon's height
    i32     *at[2];    // an item's runs from the left (0) and to the right:
    i32     *list[2];  //   list[side][at[side][item]] to at[side][item+1]
    i32     *order;    // items, from the top down
    i32     *place;    // where in that each is
    i64     *sum[2];   // skmove's: how much of an item's runs end before a place
    Arena    a;
};

static i64 skweight(SkLay *L, i32 flow) { return L->weight[flow]; }

static b32 skmeet(SkItem *a, SkItem *b)  // whether they are in one column
{
    return a->c0<=b->c1 && b->c0<=a->c1;
}

// How much more crosses with item a right above b than right below it. They
// meet, and what a's runs weigh is in L->sum, up to place hi.
static i64 skover(SkLay *L, i32 a, i32 b, i32 hi)
{
    SkItem *x = L->items + a;
    SkItem *y = L->items + b;
    i32     p = L->place[b];
    i64     r = 0;
    for (i32 side = 0; side < 2; side++) {
        i64 *sum  = L->sum[side];
        i32  goes = side ? x->c1 - y->c1 : y->c0 - x->c0;  // a farther than b
        i32  beg  = L->at[side][b];
        i32  end  = L->at[side][b+1];
        L->g->steps -= end - beg + 1;
        if (goes < 0) {  // b runs through between a and where a's go
            r += skweight(L, L->runs[L->list[side][beg]].flow) * (sum[hi] - sum[p+1] - sum[p]);
            continue;
        }
        for (i32 k = beg; k < end; k++) {
            SkRun *run = L->runs + L->list[side][k];
            i64    w   = skweight(L, run->flow);
            i32    q   = L->place[run->end[side]];
            if (goes) {
                i64 own = skweight(L, L->runs[L->list[side][L->at[side][a]]].flow);
                r += q<p ? own*w : -own*w;
            } else {
                r += w * (sum[hi] - sum[q+1] - sum[q]);
            }
        }
    }
    return r;
}

// Moves an item to a place from lo to hi, which are those of all that flows
// join it to: to the given one, or if that is -1 to where the least crosses;
// of several such, to where the fewest are out of the order they are given
// in. Returns how much more there is of that.
static i64 skmove(SkLay *L, i32 a, i32 lo, i32 hi, i32 to)
{
    i64 const cross = 1<<20;  // more than there are items
    for (i32 side = 0; side < 2; side++) {
        i64 *sum = L->sum[side];
        for (i32 i = lo; i <= hi; i++) {
            sum[i] = 0;
        }
        for (i32 k = L->at[side][a]; k < L->at[side][a+1]; k++) {
            SkRun *run = L->runs + L->list[side][k];
            sum[L->place[run->end[side]] + 1] += skweight(L, run->flow);
        }
        for (i32 i = lo; i < hi; i++) {
            sum[i+1] += sum[i];
        }
    }
    SkItem *x    = L->items + a;
    i32     from = L->place[a];
    i32     best = lo;
    i64     cost = 0;  // all three less what it is with a above them all
    i64     now  = 0;
    i64     then = 0;
    for (i32 i = lo; i < hi; i++) {
        i32 b = L->order[i];
        if (b == a) {
            now = cost;
            continue;
        } else if (skmeet(x, L->items + b)) {
            cost -= cross*skover(L, a, b, hi) + (x->rank>L->items[b].rank ? 1 : -1);
        }
        i32 at = i + (i<from);
        if (to<0 ? cost<then : at==to) {
            then = cost;
            best = at;
        }
    }
    L->g->steps -= 3*(hi - lo);
    if (then==now && to<0) {
        return 0;
    }
    for (i32 i = from; i != best; i += i<best ? 1 : -1) {
        L->order[i] = L->order[i<best ? i+1 : i-1];
        L->place[L->order[i]] = i;
    }
    L->order[best] = a;
    L->place[a]    = best;
    return then - now;
}

// An order of all items, those of a part together: the best of what comes of
// the one they are given in and of some at random. A part may take its share
// of the steps, by how many items it has.
static void skorder(SkLay *L)
{
    enum : i32 { STARTS = 100 };
    SkGraph *g    = L->g;
    i32     *part = alloc<i32>(&L->a, g->nnodes);  // as grfind has them
    i32     *best = alloc<i32>(&L->a, L->nitems);
    i64      last = g->steps - g->steps/4;  // the rest is for the places
    u64      rng  = 1;
    i32      n    = 0;
    for (i32 i = 0; i < g->nnodes; i++) {
        part[i] = i;
    }
    for (i32 i = 0; i < g->nflows; i++) {
        part[grfind(part, g->flows[i].to)] = grfind(part, g->flows[i].from);
    }
    for (i32 i = 0; i < g->nflows; i++) {
        i32 lo   = n;
        i32 root = grfind(part, g->flows[i].from);
        for (i32 k = i; k<g->nflows && (n>lo || L->items[g->flows[i].from].rank<0); k++) {
            SkFlow *f     = g->flows + k;
            i32     its[] = {f->from, f->to, L->lane[k]};
            for (i32 j = 0; j<countof(its) && grfind(part, f->from)==root; j++) {
                if (its[j]>=0 && L->items[its[j]].rank<0) {
                    L->items[its[j]].rank = n;
                    L->place[its[j]]      = n;
                    L->order[n]           = its[j];
                    best[n++]             = its[j];
                }
            }
        }

        i64 sum   = 0;  // what crosses, more than in the order given
        i64 least = 0;
        i64 stop  = g->steps - (g->steps - last)*(n - lo)/grmax(L->nitems - lo, 1);
        for (i32 start = 0; start<STARTS && n>lo && (!start || g->steps>stop); start++) {
            for (i32 k = lo; k<n && start && g->steps>stop; k++) {
                rng  = rng*0x3243f6a8885a308d + 1;
                sum += skmove(L, best[k], lo, n, lo + (i32)((rng>>32)*(u64)(n-lo) >> 32));
            }
            for (i64 more = -1; more<0 && g->steps>stop;) {
                more = 0;
                for (i32 k = lo; k<n && g->steps>stop; k++) {
                    more += skmove(L, best[k], lo, n, -1);
                }
                sum += more;
            }
            if (sum < least) {
                least = sum;
                copybytes(best + lo, L->order + lo, (n-lo)*(iz)sizeof(*best));
            }
        }
        for (i32 k = lo; k < n; k++) {
            L->order[k]       = best[k];
            L->place[best[k]] = k;
        }
    }
}

// The ribbons at an item's side, in the order of where they go or come
// from, so that none cross there.
static void skends(SkLay *L)
{
    for (i32 side = 0; side < 2; side++) {
        for (i32 i = 0; i < L->nitems; i++) {
            i32 *list = L->list[side] + L->at[side][i];
            i32  n    = L->at[side][i+1] - L->at[side][i];
            i32  sum  = 0;
            for (i32 k = 1; k < n; k++) {
                i32 run = list[k];
                i32 j   = k;
                for (; j; j--) {
                    i32 p = L->place[L->runs[list[j-1]].end[side]];
                    i32 q = L->place[L->runs[run].end[side]];
                    if (p<q || (p==q && list[j-1]<run)) {
                        break;
                    }
                    list[j] = list[j-1];
                }
                list[j] = run;
                L->g->steps -= k - j + 1;
            }
            for (i32 k = 0; k < n; k++) {
                L->runs[list[k]].off[!side] = sum;
                sum += L->high[L->runs[list[k]].flow];
            }
        }
    }
}

static i32 skapart(SkItem *a, SkItem *b)  // from one's top to the next one's
{
    i32 gap  = a->pass || b->pass ? SK_PASS : SK_APART;
    i32 text = a->more || b->more ? a->more + SK_TEXT + b->more : 0;
    return a->h + grmax(gap, text);
}

// Items one right above the other in a column, each two once: how many, and
// if there are arcs for them, how far they must be apart.
static i32 skpairs(SkLay *L, i32 *below, GrArc *arcs)
{
    SkGraph *g = L->g;
    i32      n = 0;
    for (i32 i = 0; i < L->nitems; i++) {
        below[i] = -1;
    }
    for (i32 col = 0; col < g->ncols; col++) {
        i32 last = -1;
        for (i32 i = 0; i < L->nitems; i++) {
            i32 it = L->order[i];
            if (L->items[it].c0>col || L->items[it].c1<col) {
                continue;
            } else if (last>=0 && below[last]!=it) {
                below[last] = it;
                if (arcs) {
                    arcs[n] = {last, it, skapart(L->items + last, L->items + it), 0};
                }
                n++;
            }
            last = it;
        }
        g->steps -= L->nitems;
    }
    return n;
}

// A place for each item, where all ribbons together go the least up and down,
// each by its height, and thrice as much what is past the bend. One that
// passes columns rather is at the height where it arrives than where it is
// from. high is how high it all is then. 0 if that takes too long or too much
// memory.
static b32 skplace(SkLay *L, Arena tmp, i32 *high)
{
    enum : i32 { EACH = 3 };  // more places a ribbon: one that hangs from its
    SkGraph *g     = L->g;    //   higher end, and one a bend above each
    i32     *below = alloc<i32>(&tmp, L->nitems);
    i32      n     = L->nitems + EACH*L->nruns;
    i32      m     = skpairs(L, below, 0);
    GrArc   *arcs  = chartalloc<GrArc>(&tmp, (iz)m + 2*EACH*L->nruns + n);
    i32     *y     = chartalloc<i32>(&tmp, n);
    if (!arcs || !y || g->steps<0) {
        return 0;
    }
    m = skpairs(L, below, arcs);
    i32 far = 0;
    for (i32 i = 0; i < L->nruns; i++) {
        far = grmax(far, grmax(L->runs[i].off[0], L->runs[i].off[1]));
    }
    far += g->bend;
    for (i32 i = 0; i < L->nruns; i++) {
        SkRun *run  = L->runs + i;
        i32    at   = L->nitems + EACH*i;
        i32    w    = grmax(L->high[run->flow], 1);
        i32    each = run->end[1]<g->nnodes ? 4 : 3;
        for (i32 k = 0; k < 2; k++) {
            i32 a = run->end[k];
            i32 b = run->end[!k];
            i32 d = far - run->off[k];
            arcs[m++] = {at,         a, d,                                 each*w};
            arcs[m++] = {at + 1 + k, a, d,                                 2*each*w};
            arcs[m++] = {at + 1 + k, b, far - run->off[!k] - g->bend, 0};
        }
    }
    if (!grsolve(tmp, &g->steps, n, arcs, m, 1, y)) {
        return 0;
    }
    i32 lo = 1<<30;
    i32 hi = 0;
    for (i32 i = 0; i < L->nitems; i++) {
        lo = grmin(lo, y[i] - L->items[i].more);
    }
    for (i32 i = 0; i < L->nitems; i++) {
        SkItem *it = L->items + i;
        it->y = y[i] - lo;
        hi    = grmax(hi, it->y + it->h + it->more);
    }
    *high = hi;
    return 1;
}

// A flow's height where the fullest column is as high as bars. There is no
// product to add to, as that rounds once on some machines, twice on others.
static i32 skscaled(SkLay *L, i32 flow, i32 bars)
{
    return L->full>0 ? (i32)(L->g->flows[flow].v*bars/L->full + 0.5) : 0;
}

// The heights and places are the graph's.
static void skkeep(SkLay *L)
{
    SkGraph *g = L->g;
    for (i32 i = 0; i < g->nnodes; i++) {
        g->nodes[i].y = L->items[i].y;
        g->nodes[i].h = L->items[i].h;
    }
    for (i32 i = 0; i < L->nruns; i++) {
        SkRun  *run  = L->runs + i;
        SkFlow *f    = g->flows + run->flow;
        i32     lane = L->lane[run->flow];
        if (run->end[0] == f->from) {
            f->y0 = L->items[f->from].y + run->off[0];
        }
        if (run->end[1] == f->to) {
            f->y1 = L->items[f->to].y + run->off[1];
        }
        f->h    = L->high[run->flow];
        f->pass = lane<0 ? 0 : L->items[lane].y;
    }
}

static iz skroom(SkGraph *g)  // that sklayout takes, but for its solver's
{
    iz items = (iz)g->nnodes + g->nflows + 1;
    iz flows = g->nflows;
    return items*(iz)(sizeof(SkItem) + 9*sizeof(i32) + 2*sizeof(i64) + 2*sizeof(f64)) +
           flows*(iz)(2*sizeof(SkRun) + 7*sizeof(i32)) +
           (g->ncols + 1)*(iz)sizeof(f64) + 512;
}

// The items and the ribbons between them, and what these weigh.
static void skitems(SkLay *L)
{
    SkGraph *g    = L->g;
    f64     *in   = alloc<f64>(&L->a, g->nnodes);
    f64     *out  = alloc<f64>(&L->a, g->nnodes);
    f64     *more = alloc<f64>(&L->a, g->ncols + 1);  // in a column than in the one before
    for (i32 i = 0; i < g->nflows; i++) {
        SkFlow *f = g->flows + i;
        out[f->from] += f->v;
        in [f->to]   += f->v;
        more[g->nodes[f->from].col + 1] += f->v;
        more[g->nodes[f->to].col]       -= f->v;
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        f64 v = in[i]>out[i] ? in[i] : out[i];
        more[g->nodes[i].col]     += v;
        more[g->nodes[i].col + 1] -= v;
    }
    f64 now = 0;
    for (i32 col = 0; col < g->ncols; col++) {
        now += more[col];
        L->full = now>L->full ? now : L->full;
    }

    L->nitems = g->nnodes;
    for (i32 i = 0; i < g->nnodes; i++) {
        L->items[i].c0 = L->items[i].c1 = g->nodes[i].col;
    }
    for (i32 i = 0; i < g->nflows; i++) {
        SkFlow *f    = g->flows + i;
        i32     c0   = g->nodes[f->from].col + 1;
        i32     c1   = g->nodes[f->to].col - 1;
        i32     from = f->from;
        L->lane[i] = -1;
        if (c0 <= c1) {
            SkItem *it = L->items + L->nitems;
            it->c0   = c0;
            it->c1   = c1;
            it->pass = 1;
            L->lane[i] = L->nitems++;
            L->runs[L->nruns++] = {{from, L->lane[i]}, {}, i};
            from = L->lane[i];
        }
        L->runs[L->nruns++] = {{from, f->to}, {}, i};
        L->weight[i] = skscaled(L, i, SK_FULL) + 2*SK_ONE;  // even one of nothing is seen
    }
    for (i32 i = 0; i < L->nitems; i++) {
        L->items[i].rank = -1;
    }

    for (i32 side = 0; side < 2; side++) {
        i32 *at = L->at[side];
        for (i32 i = 0; i < L->nruns; i++) {
            at[L->runs[i].end[!side] + 2]++;
        }
        for (i32 i = 2; i < L->nitems+2; i++) {
            at[i] += at[i-1];
        }
        for (i32 i = 0; i < L->nruns; i++) {
            L->list[side][at[L->runs[i].end[!side] + 1]++] = i;
        }
    }
}

// All heights, for a fullest column of so much: a node's is all that its
// ribbons' are, at the side where that is more.
static void skheights(SkLay *L, i32 bars)
{
    SkGraph *g = L->g;
    for (i32 i = 0; i < g->nflows; i++) {
        L->high[i] = skscaled(L, i, bars);
        if (L->lane[i] >= 0) {
            L->items[L->lane[i]].h = L->high[i];
        }
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        SkItem *it = L->items + i;
        it->h = SK_THIN;
        for (i32 side = 0; side < 2; side++) {
            i32 h = 0;
            for (i32 k = L->at[side][i]; k < L->at[side][i+1]; k++) {
                h += L->high[L->runs[L->list[side][k]].flow];
            }
            it->h = grmax(it->h, h);
        }
        it->more = grmax((g->nodes[i].label - it->h + 1)/2, 0);
    }
}

// Heights and places for the nodes of a graph, each in its column, and its
// flows. 0 if that takes too much work or memory.
static b32 sklayout(Arena tmp, SkGraph *g)
{
    enum : i32 { TRIES = 6, NEAR = 6*SK_ONE };
    SkLay lay = {};
    if (!fits(&tmp, skroom(g))) {
        return 0;
    }
    iz items = (iz)g->nnodes + g->nflows;
    lay.g      = g;
    lay.items  = alloc<SkItem>(&tmp, items);
    lay.runs   = alloc<SkRun>(&tmp, 2*(iz)g->nflows);
    lay.lane   = alloc<i32>(&tmp, g->nflows);
    lay.weight = alloc<i32>(&tmp, g->nflows);
    lay.high   = alloc<i32>(&tmp, g->nflows);
    lay.order  = alloc<i32>(&tmp, items);
    lay.place  = alloc<i32>(&tmp, items);
    for (i32 side = 0; side < 2; side++) {
        lay.at[side]   = alloc<i32>(&tmp, items + 2);
        lay.list[side] = alloc<i32>(&tmp, 2*(iz)g->nflows);
        lay.sum[side]  = alloc<i64>(&tmp, items + 1);
    }
    lay.a = tmp;
    skitems(&lay);
    b32 known = g->order && g->order[0]!=g->order[1];  // there are two nodes at least
    if (!known) {
        skorder(&lay);
    }
    for (i32 i = 0; i<lay.nitems && known; i++) {
        lay.order[i]           = g->order[i];
        lay.place[g->order[i]] = i;
    }
    for (i32 i = 0; i<lay.nitems && g->order; i++) {
        g->order[i] = lay.order[i];
    }

    b32 ok   = 0;
    i32 bars = g->bars;
    i32 over = 0;  // the last that was too high, and by how much
    i32 past = 0;
    for (i32 i = 0; i < TRIES; i++) {  // what doesn't fit, only if nothing does
        i32 high = 0;
        skheights(&lay, bars);
        skends(&lay);
        if (!skplace(&lay, lay.a, &high)) {
            break;
        } else if (!ok || (high<=g->fill && bars>g->bars)) {
            g->least = ok ? g->least : high;
            ok      = 1;
            g->h    = high;
            g->bars = bars;
            skkeep(&lay);
        }
        i32 left = g->fill - g->h;         // what is kept leaves that
        i32 next = bars + g->fill - high;  // as if one more were one higher
        if (left < 0) {
            break;
        } else if (high > g->fill) {
            over = bars;
            past = high - g->fill;
        }
        if (over) {  // no farther than a line between the two, and a bit less, to fit
            i32 line = g->bars + (i32)((i64)(over - g->bars)*left/(left + past));
            next = (next<g->bars+NEAR ? line : grmin(next, line)) - SK_ONE;
        }
        next = grmin(next, g->most);
        if (next<=g->bars || (high<=g->fill && next<bars+NEAR)) {
            break;
        }
        bars = next;
    }
    return ok;
}
