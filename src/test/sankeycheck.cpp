// Sankey layout checks shared by the unit tests and the fuzzer: random
// graphs, and what must hold of where sankey.cpp puts things
//
// Every flow leads to a later column. Of the nodes in a column and the
// ribbons that pass there, one is over the other, with the room between them
// that they are to have, and no label touches another. A ribbon leaves and
// arrives within its nodes, beside the others there, and no two cross on
// their way from one node, or to one. Each is as high as its amount asks for
// at one scale, and a node as all those at the side where that is more. All
// of it is from 0 to the graph's height.
//
// This is free and unencumbered software released into the public domain.

struct SkcItem {  // a node, or a ribbon in the columns it passes
    i32 c0, c1;   // none if c0 > c1
    i32 y0, y1;
    i32 more;     // how far its label stands out
    b32 pass;
};

static SkcItem skcitem(SkGraph *g, i32 i)  // the nodes, then the flows
{
    if (i < g->nnodes) {
        SkNode *n = g->nodes + i;
        return {n->col, n->col, n->y, n->y + n->h, grmax((n->label - n->h + 1)/2, 0), 0};
    }
    SkFlow *f = g->flows + i - g->nnodes;
    return {g->nodes[f->from].col + 1, g->nodes[f->to].col - 1, f->pass, f->pass + f->h, 0, 1};
}

// Where a flow's ribbon is when it gets to the next column, or for its other
// end when it comes from the one before.
static i32 skcnext(SkGraph *g, SkFlow *f, i32 end)
{
    b32 passes = g->nodes[f->to].col - g->nodes[f->from].col > 1;
    return passes ? f->pass : end ? f->y0 : f->y1;
}

static Str skcends(SkGraph *g, i32 i)  // of flow i, and of those before it
{
    SkFlow *f = g->flows + i;
    for (i32 end = 0; end < 2; end++) {
        SkNode *n = g->nodes + (end ? f->to : f->from);
        i32     y = end ? f->y1 : f->y0;
        i32     z = skcnext(g, f, end);
        if (y<n->y || y+f->h>n->y+n->h) {
            return "a ribbon isn't within its node";
        }
        for (i32 k = 0; k < i; k++) {
            SkFlow *o  = g->flows + k;
            i32     oy = end ? o->y1 : o->y0;
            i32     oz = skcnext(g, o, end);
            if (end ? o->to!=f->to : o->from!=f->from) {
                continue;
            } else if (y<oy+o->h && oy<y+f->h) {
                return "two ribbons overlap at a node";
            } else if ((y<oy && z>oz) || (y>oy && z<oz)) {
                return "two ribbons of a node cross";
            }
        }
    }
    return {};
}

static Str skcheights(SkGraph *g)
{
    SkFlow *top = g->flows;
    for (i32 i = 0; i < g->nflows; i++) {
        top = g->flows[i].v>top->v ? g->flows+i : top;
    }
    for (i32 i = 0; i<g->nflows && top->v>0; i++) {
        f64 d = g->flows[i].h - g->flows[i].v/top->v*top->h;
        if (d*d > 1.01) {
            return "a ribbon isn't to scale";
        }
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        i32 sum[2] = {};
        for (i32 k = 0; k < g->nflows; k++) {
            SkFlow *f = g->flows + k;
            sum[0] += f->from==i ? f->h : 0;
            sum[1] += f->to==i   ? f->h : 0;
        }
        if (g->nodes[i].h != grmax(grmax(sum[0], sum[1]), SK_THIN)) {
            return "a node isn't as high as its ribbons";
        }
    }
    return {};
}

// What is wrong with a layout, in a few words, else empty.
static Str skcheck(SkGraph *g)
{
    i32 lo = 1<<30;
    i32 hi = 0;
    for (i32 i = 0; i < g->nflows; i++) {
        SkFlow *f = g->flows + i;
        if (g->nodes[f->from].col >= g->nodes[f->to].col) {
            return "a flow leads back";
        }
        Str bad = skcends(g, i);
        if (bad.len) {
            return bad;
        }
    }
    for (i32 i = 0; i < g->nnodes+g->nflows; i++) {
        SkcItem a = skcitem(g, i);
        if (a.c0<0 || a.c1>=g->ncols) {
            return "no such column";
        } else if (a.c0 > a.c1) {
            continue;
        }
        lo = grmin(lo, a.y0 - a.more);
        hi = grmax(hi, a.y1 + a.more);
        for (i32 k = 0; k < i; k++) {
            SkcItem b    = skcitem(g, k);
            i32     room = a.pass || b.pass ? SK_PASS : SK_APART;
            i32     text = a.more || b.more ? a.more + b.more + SK_TEXT : 0;
            i32     gap  = a.y0<b.y0 ? b.y0 - a.y1 : a.y0 - b.y1;
            if (b.c0<=b.c1 && a.c0<=b.c1 && b.c0<=a.c1 && gap<grmax(room, text)) {
                return gap<0 ? Str("two overlap in a column") : "two are too near in a column";
            }
        }
    }
    return lo || hi!=g->h ? Str("not from 0 to its height") : skcheights(g);
}

// A graph of 2 to most nodes and up to twice as many flows, each to one of
// the next few nodes, so that none go in a circle, its columns as one of the
// alignments has them. The nodes are in the order of the flows.
static SkGraph skcrandom(Arena *a, u64 seed, i32 most)
{
    GrcGen  gen = {seed};
    SkGraph g   = {};
    i32     n   = 2 + grcpick(&gen, most-1);
    i32    *its = alloc<i32>(a, n);  // which each is, from 1, once a flow has it
    g.nodes  = alloc<SkNode>(a, n);
    g.nflows = 1 + grcpick(&gen, 2*n);
    g.flows  = alloc<SkFlow>(a, g.nflows);
    for (i32 i = 0; i < g.nflows; i++) {
        i32 from = grcpick(&gen, n-1);
        i32 to   = from + 1 + grcpick(&gen, grmin(n-1-from, 5));
        its[from] = its[from] ? its[from] : ++g.nnodes;
        its[to]   = its[to]   ? its[to]   : ++g.nnodes;
        g.flows[i].from = its[from] - 1;
        g.flows[i].to   = its[to] - 1;
        g.flows[i].v    = grcpick(&gen, 20) ? 1 + grcpick(&gen, 100) : 0;
    }
    i32 line = grcpick(&gen, 3) ? 30 : 15;  // a label's lines, and one more now and then
    for (i32 i = 0; i < g.nnodes; i++) {
        g.nodes[i].label = (grcpick(&gen, 4) ? line : line+15)*SK_ONE;
    }
    skcolumns(&g, grcpick(&gen, SKA_CENTER+1), alloc<i32>(a, 2*g.nnodes));
    g.bars  = SK_FULL;
    g.bend  = 100*SK_ONE;
    g.steps = 24000000;
    return g;
}
