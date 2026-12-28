// Tests of Sankey diagrams. Of their layout (sankey.cpp): the columns and
// places of small graphs, what must hold of random ones (sankeycheck.cpp),
// how often the least that can cross does, against trying every order, how
// they fill a height, and that too little room or time ends in no layout. Of
// their source (diagram.cpp): each form of it read as text (dgshow), each
// reason one isn't drawn for, their accessible names, and scenes as printscene
// prints them. What holds of every scene is diagram_test.cpp's, on random
// ones.
//
// This is free and unencumbered software released into the public domain.

// A graph from text: how it is aligned (J, L, R or C), then flows as "ab5",
// and "a=60" for a label that high. Columns are 100 apart.
static SkGraph sktgraph(Arena *a, Str s, i32 *back)
{
    SkGraph g   = {};
    i32     its[26] = {};
    g.nodes = alloc<SkNode>(a, 26);
    g.flows = alloc<SkFlow>(a, 26);
    for (iz i = 1; i < s.len; i++) {
        if (s[i]<'a' || s[i]>'z') {
            continue;
        }
        i32 c = s[i] - 'a';
        i32 d = i+1<s.len && s[i+1]>='a' ? s[i+1] - 'a' : -1;
        i32 v = 0;
        for (i += 2; i<s.len && digit(s[i]); i++) {
            v = v*10 + s[i] - '0';
        }
        its[c] = its[c] ? its[c] : ++g.nnodes;
        if (d < 0) {
            g.nodes[its[c]-1].label = v*SK_ONE;
            continue;
        }
        its[d] = its[d] ? its[d] : ++g.nnodes;
        g.flows[g.nflows++] = {its[c]-1, its[d]-1, (f64)v, 0, 0, 0, 0};
    }
    i32 align = s[0]=='J' ? SKA_JUSTIFY : s[0]=='L' ? SKA_LEFT : s[0]=='R' ? SKA_RIGHT : SKA_CENTER;
    *back   = skcolumns(&g, align, alloc<i32>(a, 2*g.nnodes));
    g.bars  = 240*SK_ONE;
    g.bend  = 75*SK_ONE;
    g.steps = 1000000;
    return g;
}

static void sktunits(Buf *b, i32 y)  // to the nearest
{
    print(b, (i64)(y + SK_ONE/2)/SK_ONE);
}

// Each node's top and height in its column, then each flow's height and tops.
static Str sktshow(Arena *a, SkGraph *g)
{
    Buf b(a, 256);
    for (i32 c = 0; c < g->ncols; c++) {
        print(&b, c ? Str(" | ") : Str(""));
        b32 first = 1;
        for (i32 i = 0; i < g->nnodes; i++) {
            SkNode *n = g->nodes + i;
            if (n->col == c) {
                print(&b, first ? Str("") : Str(" "));
                sktunits(&b, n->y);
                putbyte(&b, '+');
                sktunits(&b, n->h);
                first = 0;
            }
        }
    }
    for (i32 i = 0; i < g->nflows; i++) {
        SkFlow *f = g->flows + i;
        print(&b, i ? Str(" ") : Str("; "));
        sktunits(&b, f->h);
        putbyte(&b, ':');
        sktunits(&b, f->y0);
        if (g->nodes[f->to].col-g->nodes[f->from].col > 1) {
            putbyte(&b, '>');
            sktunits(&b, f->pass);
        }
        putbyte(&b, '>');
        sktunits(&b, f->y1);
    }
    print(&b, " in ");
    sktunits(&b, g->h);
    return finish(&b);
}

static void test_sankeyplaces(Test *t)
{
    static struct { Str name, graph, want; } const cases[] = {
        {"one flow", "J ab5",
         "0+240 | 0+240; 240:0>0 in 240"},
        {"in a row", "J ab6 bc6",
         "0+240 | 0+240 | 0+240; 240:0>0 240:0>0 in 240"},
        {"out and in", "J ab1 ac2 bd1 cd2",
         "12+240 | 0+80 92+160 | 12+240; 80:12>0 160:92>92 80:0>12 160:92>92 in 252"},
        {"what passes goes around", "J ab6 bc6 ac6",
         "0+240 | 0+120 | 4+240; 120:0>0 120:0>4 120:120>127>124 in 247"},
        {"in the order given", "J ab1 ac1 ad1",
         "12+240 | 0+80 92+80 184+80; 80:12>0 80:92>92 80:172>184 in 264"},
        {"but not where that crosses", "J ax5 by5 cx2",
         "0+100 164+100 112+40 | 0+140 164+100; 100:0>0 100:164>164 40:112>100 in 264"},
        {"only what must cross", "J ax1 by2 bx1 ay1",
         "0+96 108+144 | 0+96 108+144; 48:0>0 96:156>156 48:108>48 48:48>108 in 252"},
        {"the high ones are level", "J ab10 ac2 dc4",
         "0+180 192+60 | 0+150 162+90; 150:0>0 30:150>162 60:192>192 in 252"},
        {"parts one above the other", "J ab6 cd6 be6",
         "0+120 132+120 | 0+120 | 132+120 0+120; 120:0>0 120:132>132>132 120:0>0 in 252"},
        {"labels higher than nodes", "J ab1 ac1 ad22 a=30 b=30 c=60 d=30",
         "74+240 | 10+10 57+10 94+220; 10:74>10 10:84>57 220:94>94 in 314"},
        {"more out than in", "J ab6 bc2 bd8",
         "12+144 | 12+240 | 0+48 60+192; 144:12>12 48:12>0 192:60>60 in 252"},
        {"nothing crosses that need not", "J ab10 cd10 ef10 bg10 hi10 hf20 jf80 jk10",
         "0+16 28+16 116+16 56+48 144+144 | 0+16 | 28+16 96+176 0+16 56+16 284+16; "
         "16:0>0 16:28>28>28 16:116>121>128 16:0>0 16:56>56>56 32:72>82>96 "
         "128:144>144>144 16:272>284>284 in 300"},
        {"nothing", "J ab0 ac24",
         "14+240 | 0+2 14+240; 0:14>0 240:14>14 in 254"},
        {"all nothing", "J ab0 bc0",
         "0+2 | 0+2 | 0+2; 0:0>0 0:0>0 in 2"},
        {"twice", "J ab6 ab2",
         "0+240 | 0+240; 180:0>0 60:180>180 in 240"},
        {"steep ones share it", "J ab21 ac1 cd1 be7 bf7 bg7 e=140 f=140 g=140",
         "99+240 | 110+229 50+11 | 0+11 45+76 187+76 329+76; 229:110>110 11:99>50 11:50>0 "
         "76:110>45 76:187>187 76:263>329 in 437"},
    };
    for (i32 i = 0; i < countof(cases); i++) {
        Arena   a    = t->perm;
        i32     back = 0;
        SkGraph g    = sktgraph(&a, cases[i].graph, &back);
        Str     bad  = back<0 && sklayout(a, &g) ? skcheck(&g) : Str("no layout");
        Str     name = concat(&a, "sankey places: ", cases[i].name);
        expect(t, name, bad.len ? bad : sktshow(&a, &g), cases[i].want);
    }
}

// Which column each node is in, in the order they are given in, or which flow
// leads back.
static void test_sankeycolumns(Test *t)
{
    static struct { Str graph, want; } const cases[] = {
        {"J ab bc ad eb", "01220"},
        {"L ab bc ad eb", "01210"},
        {"R ab bc ad eb", "01220"},
        {"C ab bc ad eb", "01210"},
        {"J ab bc cd ed", "01230"},
        {"L ab bc cd ed", "01230"},
        {"R ab bc cd ed", "01232"},
        {"C ab bc cd ed", "01232"},
        {"J ab bc ac cd ad", "0123"},
        {"C ab cd", "0101"},
        {"J ab ba", "back 1"},
        {"J ab bc cd db ce", "back 3"},
        {"J cd ab bc da ae", "back 3"},
        {"J aa", "back 0"},
        {"J ab bc bb", "back 2"},
    };
    for (i32 i = 0; i < countof(cases); i++) {
        Arena   a    = t->perm;
        i32     back = 0;
        SkGraph g    = sktgraph(&a, cases[i].graph, &back);
        Buf     b(&a, 64);
        if (back >= 0) {
            print(&b, "back ");
            print(&b, (i64)back);
        }
        for (i32 k = 0; k<g.nnodes && back<0; k++) {
            print(&b, (i64)g.nodes[k].col);
        }
        expect(t, concat(&a, "sankey columns: ", cases[i].graph), finish(&b), cases[i].want);
    }
}

enum : i32 { SKT_ITEMS = 5, SKT_ORDERS = 120, SKT_FLOWS = 24 };

struct SktGap {  // the ribbons between two columns: the items they join there
    i32 from[SKT_FLOWS];
    i32 to[SKT_FLOWS];
    i64 w[SKT_FLOWS];
    i32 n;
};

// How much of a gap crosses, with the items of its columns at some places.
static i64 sktcross(SktGap *gap, i32 *from, i32 *to)
{
    i64 r = 0;
    for (i32 i = 0; i < gap->n; i++) {
        for (i32 k = 0; k < i; k++) {
            i32 d = from[gap->from[i]] - from[gap->from[k]];
            i32 e = to[gap->to[i]] - to[gap->to[k]];
            r += (d<0 && e>0) || (d>0 && e<0) ? gap->w[i]*gap->w[k] : 0;
        }
    }
    return r;
}

// The items in column c: how many, or -1 if too many to try all orders, each
// one's number among them, and where that is.
static i32 sktcolumn(SkGraph *g, i32 c, i32 *at, i32 *y)
{
    i32 n = 0;
    for (i32 i = 0; i < g->nnodes+g->nflows; i++) {
        SkcItem it = skcitem(g, i);
        if (it.c0<=c && c<=it.c1) {
            if (n == SKT_ITEMS) {
                return -1;
            }
            y[n]  = it.y0;
            at[i] = n++;
        }
    }
    return n;
}

// The next order of n places after p, first 0 to n-1. 0 after the last.
static b32 sktnext(i32 *p, i32 n)
{
    i32 i = n - 2;
    for (; i>=0 && p[i]>p[i+1]; i--) {}
    if (i < 0) {
        return 0;
    }
    i32 k = n - 1;
    for (; p[k]<p[i]; k--) {}
    i32 v = p[i];
    p[i] = p[k];
    p[k] = v;
    for (i32 lo = i+1, hi = n-1; lo < hi; lo++, hi--) {
        v     = p[lo];
        p[lo] = p[hi];
        p[hi] = v;
    }
    return 1;
}

// How much crosses as it is laid out, and the least of all orders of all
// columns, or -1 if there are too many.
static i64 sktleast(Arena a, SkGraph *g, i64 *now)
{
    i32  items = g->nnodes + g->nflows;
    i32 *at[2] = {alloc<i32>(&a, items), alloc<i32>(&a, items)};
    i64 *cost  = alloc<i64>(&a, SKT_ORDERS);  // up to a column, by its order
    i64 *next  = alloc<i64>(&a, SKT_ORDERS);
    i64  least = 0;
    *now = 0;
    for (i32 c = 0; c+1 < g->ncols; c++) {
        SktGap gap             = {};
        i32    y[2][SKT_ITEMS] = {};
        i32    n[2]            = {};
        for (i32 side = 0; side < 2; side++) {
            n[side] = sktcolumn(g, c+side, at[side], y[side]);
            if (n[side] < 0) {
                return -1;
            }
        }
        for (i32 i = 0; i < g->nflows; i++) {
            SkFlow *f  = g->flows + i;
            i32     c0 = g->nodes[f->from].col;
            i32     c1 = g->nodes[f->to].col;
            if (c0<=c && c<c1) {
                if (gap.n == SKT_FLOWS) {
                    return -1;
                }
                gap.from[gap.n] = at[0][c0==c ? f->from : g->nnodes+i];
                gap.to[gap.n]   = at[1][c1==c+1 ? f->to : g->nnodes+i];
                gap.w[gap.n++]  = f->h + 2*SK_ONE;
            }
        }
        *now += sktcross(&gap, y[0], y[1]);

        i32 to[SKT_ITEMS] = {0, 1, 2, 3, 4};
        i32 k             = 0;
        least = (i64)1<<60;
        do {
            i32 from[SKT_ITEMS] = {0, 1, 2, 3, 4};
            i32 j               = 0;
            next[k] = (i64)1<<60;
            do {
                i64 v = cost[j++];
                v += v<next[k] ? sktcross(&gap, from, to) : 0;
                next[k] = v<next[k] ? v : next[k];
            } while (sktnext(from, n[0]));
            least = next[k]<least ? next[k] : least;
            k++;
        } while (sktnext(to, n[1]));
        i64 *swap = cost;
        cost = next;
        next = swap;
    }
    return least;
}

static void test_sankeyrules(Test *t)
{
    i32 tried = 0;
    i32 best  = 0;  // of those, where no less can cross
    i64 worst = 0;  // percent more
    for (u64 seed = 1; seed <= 600; seed++) {
        Arena   a   = t->perm;
        SkGraph g   = skcrandom(&a, seed, seed%20 ? 10 : 60);
        Str     bad = sklayout(a, &g) ? skcheck(&g) : Str("no layout");
        i64     now = 0;
        i64     min = bad.len ? -1 : sktleast(a, &g, &now);
        if (!expect(t, "sankey random", bad, "") ||
                (min>=0 && !expect(t, "sankey least", istr(&a, now<min), "0"))) {
            fprintf(stderr, "  seed %d\n", (i32)seed);
            break;
        }
        tried += min >= 0;
        best  += min>=0 && now==min;
        worst  = min>0 && (now-min)*100/min>worst ? (now-min)*100/min : worst;
    }
    Arena a = t->perm;
    Buf   b(&a, 64);
    print(&b, (i64)best);
    print(&b, " of ");
    print(&b, (i64)tried);
    print(&b, ", ");
    print(&b, worst);
    print(&b, "% more");
    expect(t, "sankey crossings", finish(&b), "531 of 531, 0% more");
}

// A small part after a large one has its share of the steps: none of it
// crosses, as when it is alone.
static void test_sankeyparts(Test *t)
{
    static i32 const tree[][2] = {{0, 1}, {0, 2}, {2, 3}, {1, 4}, {2, 5}, {1, 6}};
    Arena   a    = t->perm;
    SkGraph g    = {};
    i32     each = 15;  // nodes in four columns, each to two in the next
    i32     many = 4*each;
    g.nnodes = many + 7;
    g.nflows = 6*each + countof(tree);
    g.nodes  = alloc<SkNode>(&a, g.nnodes);
    g.flows  = alloc<SkFlow>(&a, g.nflows);
    g.bars   = 700*SK_ONE;
    g.bend   = 75*SK_ONE;
    g.steps  = 2000000;
    for (i32 i = 0; i < g.nflows; i++) {
        i32 k    = i - 6*each;
        i32 from = i/2;
        i32 to   = i%2 ? (from/each + 1)*each + (i*i*7 + i)%each : from + each;
        g.flows[i].from = k<0 ? from : many + tree[k][0];
        g.flows[i].to   = k<0 ? to   : many + tree[k][1];
        g.flows[i].v    = k<0 ? i%7 + 1 : 40;
    }
    i32     back = skcolumns(&g, SKA_JUSTIFY, alloc<i32>(&a, 2*g.nnodes));
    Str     bad  = back<0 && sklayout(a, &g) ? skcheck(&g) : Str("no layout");
    SkNode *n    = g.nodes + many;
    b32     over = n[1].y < n[2].y;
    for (i32 i = 0; i<4 && !bad.len; i++) {  // the leaves of the one and the other
        bad = (n[4 + i/2*2].y<n[3 + i%2*2].y)==over ? bad : Str("it crosses");
    }
    expect(t, "sankey parts", bad, "");

    // The search for an order, which is what a layout that is given it takes
    // less, goes past its quarter of the steps by one item's move at most
    g.nflows = 6*each;  // the large part alone
    g.nnodes = many;
    g.order  = alloc<i32>(&a, g.nnodes + g.nflows);
    for (i64 steps = 200000; steps <= 1200000; steps += 10000) {
        i64 left[2];
        b32 ok = 1;
        g.order[0] = g.order[1] = 0;
        for (i32 i = 0; i < 2; i++) {
            g.steps = steps;
            ok      = ok && sklayout(a, &g);
            left[i] = g.steps;
        }
        i64 past = left[1] - left[0] - steps/4;
        if (!expect(t, "sankey search's share", ok && past<300 ? Str("kept") : Str("not"), "kept")) {
            break;
        }
    }
}

// To fill a height it is made higher, all to one scale and in the same order,
// but not past it.
static void test_sankeyfill(Test *t)
{
    i32 near = 0;
    i32 n    = 0;
    for (u64 seed = 1; seed <= 100; seed++) {
        Arena   a = t->perm;
        SkGraph g = skcrandom(&a, seed, 12);
        SkGraph h = skcrandom(&a, seed, 12);
        h.most = 4*h.bars;
        b32 ok = sklayout(a, &g);
        h.fill = g.h*2;
        ok = ok && sklayout(a, &h);
        Str bad = ok ? skcheck(&h) : Str("no layout");
        for (i32 i = 0; i<g.nnodes && !bad.len; i++) {
            for (i32 k = 0; k < i; k++) {
                b32 over = g.nodes[i].y < g.nodes[k].y;
                b32 same = g.nodes[i].col==g.nodes[k].col;
                bad = same && over!=(h.nodes[i].y<h.nodes[k].y) ? Str("another order") : bad;
            }
        }
        bad = bad.len || h.h<=h.fill ? bad : Str("too high");
        bad = bad.len || h.bars>=g.bars ? bad : Str("smaller");
        bad = bad.len || h.bars<=h.most ? bad : Str("larger than it may be");
        if (!expect(t, "sankey fill", bad, "")) {
            fprintf(stderr, "  seed %d\n", (i32)seed);
            break;
        }
        n++;
        near += h.fill-h.h<8*SK_ONE || h.bars==h.most;
    }
    expect(t, "sankey fills", near>n*9/10 ? Str("") : istr(&t->perm, near), "");
    for (i32 height = 500; height <= 900; height += 20) {  // one that grows by steps
        Arena   a    = t->perm;
        i32     back = 0;
        SkGraph g    = sktgraph(&a, "J ab100 bc1 cd1 ef1 fg1 gh100", &back);
        g.most = 960*SK_ONE;
        g.fill = height*SK_ONE;
        sklayout(a, &g);
        expect(t, concat(&a, "sankey fills ", istr(&a, height)),
               g.h<=g.fill && g.h>g.fill-8*SK_ONE ? Str("") : sktshow(&a, &g), "");
    }
    Arena   a    = t->perm;
    i32     back = 0;
    SkGraph g    = sktgraph(&a, "J ab1 ac2 bd1 cd2", &back);
    g.most = 960*SK_ONE;
    g.fill = 100*SK_ONE;  // too low for it: as high as it is
    sklayout(a, &g);
    expect(t, "sankey fill too low", sktshow(&a, &g),
           "12+240 | 0+80 92+160 | 12+240; 80:12>0 160:92>92 80:0>12 160:92>92 in 252");
}

static void test_sankeylimits(Test *t)
{
    // Few steps are enough for a layout that isn't as good, and none for none
    Arena   a    = t->perm;
    SkGraph g    = skcrandom(&a, 3, 60);
    i64     all  = g.steps;
    b32     ok   = sklayout(a, &g);
    i64     took = all - g.steps;
    i32 worked = 0;
    i32 fails  = 0;
    expect(t, "sankey limits", istr(&a, ok), "1");
    for (i32 i = 0; i < 100; i++) {
        g.steps = took*i/50;
        b32 r = sklayout(a, &g);
        expect(t, "sankey few steps", r ? skcheck(&g) : Str{}, "");
        fails  += !r;
        worked += r;
        expect(t, "sankey stops in time", -g.steps<took/20 ? Str("") : istr(&a, g.steps), "");
    }
    expect(t, "sankey out of steps", istr(&a, fails>0 && worked>0), "1");
    worked = 0;
    fails  = 0;
    for (iz room = 0; room < 1<<21; room += room/8 + 8) {
        Arena p = a;
        g.steps = all;
        b32 r = sklayout(carve(&p, room), &g);
        fails  += !r;
        worked += r;
    }
    expect(t, "sankey out of memory", istr(&a, fails>40 && worked>0), "1");
}

#define SANKEY "sankey-beta\n"

static void test_sankeyparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        {"flows", SANKEY "Coal,Electricity,127.93\nGas,Electricity,83.27\n"
         "Electricity,Homes,110\nElectricity,Losses,101.2",
         "node \"Coal\" 0 \"127.93\"\nnode \"Electricity\" 1 \"211.2\"\nnode \"Gas\" 0 \"83.27\"\n"
         "node \"Homes\" 2 \"110\"\nnode \"Losses\" 2 \"101.2\"\n"
         "flow \"Coal\" > \"Electricity\" 127.93\nflow \"Gas\" > \"Electricity\" 83.27\n"
         "flow \"Electricity\" > \"Homes\" 110\nflow \"Electricity\" > \"Losses\" 101.2\n"},
        {"another keyword, in any case", "Sankey\na,b,1",
         "node \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"names in quotes", SANKEY "\"Heating, hot water\",\"the \"\"last\"\" one\",10\n"
         "\" blanks \" , b ,2\n\"one\ntwo\",b,3",
         "node \"Heating, hot water\" 0 \"10\"\nnode \"the \"last\" one\" 1 \"10\"\n"
         "node \"blanks\" 0 \"2\"\nnode \"b\" 1 \"5\"\nnode \"one two\" 0 \"3\"\n"
         "flow \"Heating, hot water\" > \"the \"last\" one\" 10\nflow \"blanks\" > \"b\" 2\n"
         "flow \"one two\" > \"b\" 3\n"},
        {"names that are no words", SANKEY "a/b: (c) [d] {e},--> f,1\n1,2,3\na;b,f(x) = y;z,4",
         "node \"a/b: (c) [d] {e}\" 0 \"1\"\nnode \"--> f\" 1 \"1\"\nnode \"1\" 0 \"3\"\n"
         "node \"2\" 1 \"3\"\nnode \"a;b\" 0 \"4\"\nnode \"f(x) = y;z\" 1 \"4\"\n"
         "flow \"a/b: (c) [d] {e}\" > \"--> f\" 1\nflow \"1\" > \"2\" 3\n"
         "flow \"a;b\" > \"f(x) = y;z\" 4\n"},
        {"names with percent signs", SANKEY "50% off,a %% b,1\n%%c,d,2\na %% b,%%d,3 %%e",
         "node \"50% off\" 0 \"1\"\nnode \"a %% b\" 1 \"3\"\nnode \"%%d\" 2 \"3\"\n"
         "flow \"50% off\" > \"a %% b\" 1\nflow \"a %% b\" > \"%%d\" 3\n"},
        {"any letters, entities and markup", SANKEY "石炭,Élec­tricité,5\nR&amp;D #35;1,<b>x</b>,1\n"
         "over<br/>two,`**bold** one`,2",
         "node \"石炭\" 0 \"5\"\nnode \"Élec­tricité\" 1 \"5\"\nnode \"R&D #1\" 0 \"1\"\n"
         "node \"x\" 1 \"1\"\nnode \"over|two\" 0 \"2\"\nnode \"`**bold** one`\" 1 \"2\"\n"
         "flow \"石炭\" > \"Élec­tricité\" 5\nflow \"R&D #1\" > \"x\" 1\n"
         "flow \"over|two\" > \"`**bold** one`\" 2\n"},
        {"names that differ in blanks", SANKEY "a  b,c,1\na b,c,1",
         "node \"a b\" 0 \"2\"\nnode \"c\" 1 \"2\"\nflow \"a b\" > \"c\" 1\n"
         "flow \"a b\" > \"c\" 1\n"},
        {"values", SANKEY "a,b,1200\na,c,\"1,200.50\"\na,d,1,200\na,e,1.2e3\na,f,.5\na,g,+7.\na,h,\"3\"",
         "node \"a\" 0 \"4,811\"\nnode \"b\" 1 \"1,200\"\nnode \"c\" 1 \"1,200.5\"\n"
         "node \"d\" 1 \"1,200\"\nnode \"e\" 1 \"1,200\"\nnode \"f\" 1 \"0.5\"\n"
         "node \"g\" 1 \"7\"\nnode \"h\" 1 \"3\"\nflow \"a\" > \"b\" 1200\n"
         "flow \"a\" > \"c\" 1200.5\nflow \"a\" > \"d\" 1200\nflow \"a\" > \"e\" 1200\n"
         "flow \"a\" > \"f\" 0.5\nflow \"a\" > \"g\" 7\nflow \"a\" > \"h\" 3\n"},
        {"values with a unit", SANKEY "a,b,12 TWh\nb,c,7.5 TWh\nb,d,0",
         "node \"a\" 0 \"12 TWh\"\nnode \"b\" 1 \"12 TWh\"\nnode \"c\" 2 \"7.5 TWh\"\n"
         "node \"d\" 2 \"0 TWh\"\nflow \"a\" > \"b\" 12\nflow \"b\" > \"c\" 7.5\n"
         "flow \"b\" > \"d\" 0\n"},
        {"a currency's", SANKEY "a,b,$1,200\nb,c,$ 500\nb,d,$700;",
         "node \"a\" 0 \"$1,200\"\nnode \"b\" 1 \"$1,200\"\nnode \"c\" 2 \"$500\"\n"
         "node \"d\" 2 \"$700\"\nflow \"a\" > \"b\" 1200\nflow \"b\" > \"c\" 500\n"
         "flow \"b\" > \"d\" 700\n"},
        {"the wide sign of one", SANKEY "a,b,￥5",
         "node \"a\" 0 \"￥5\"\nnode \"b\" 1 \"￥5\"\nflow \"a\" > \"b\" 5\n"},
        {"and after the number", SANKEY "a,b,5€\nb,c,2€",
         "node \"a\" 0 \"5€\"\nnode \"b\" 1 \"5€\"\nnode \"c\" 2 \"2€\"\nflow \"a\" > \"b\" 5\n"
         "flow \"b\" > \"c\" 2\n"},
        {"signs that begin a unit", SANKEY "a,b,5 °C\na,c,2°C",
         "node \"a\" 0 \"7 °C\"\nnode \"b\" 1 \"5 °C\"\nnode \"c\" 1 \"2 °C\"\nflow "
         "\"a\" > \"b\" 5\nflow \"a\" > \"c\" 2\n"},
        {"scripts without blanks", SANKEY "a,b,5万元\na,c,120 万元",
         "node \"a\" 0 \"125万元\"\nnode \"b\" 1 \"5万元\"\nnode \"c\" 1 \"120万元\"\nflow "
         "\"a\" > \"b\" 5\nflow \"a\" > \"c\" 120\n"},
        {"letters and digits", SANKEY "a,b,120м3\na,c,5 м3",
         "node \"a\" 0 \"125м3\"\nnode \"b\" 1 \"120м3\"\nnode \"c\" 1 \"5м3\"\nflow "
         "\"a\" > \"b\" 120\nflow \"a\" > \"c\" 5\n"},
        {"entities", SANKEY "a,b,5 m#178;\na,c,3 m#178;",
         "node \"a\" 0 \"8 m²\"\nnode \"b\" 1 \"5 m²\"\nnode \"c\" 1 \"3 m²\"\nflow \"a\" > \"b\" 5\n"
         "flow \"a\" > \"c\" 3\n"},
        {"quotes", SANKEY "a,b,\"5 kg \"\"net\"\"\"\nb,c,\"1,200 kg \"\"net\"\"\"",
         "node \"a\" 0 \"5 kg \"net\"\"\nnode \"b\" 1 \"1,200 kg \"net\"\"\nnode \"c\" "
         "2 \"1,200 kg \"net\"\"\nflow \"a\" > \"b\" 5\nflow \"b\" > \"c\" 1200\n"},
        {"the percent sign of Arabic", SANKEY "a,b,30٪\na,c,70 ٪",
         "node \"a\" 0 \"100٪\"\nnode \"b\" 1 \"30٪\"\nnode \"c\" 1 \"70٪\"\n"
         "flow \"a\" > \"b\" 30\nflow \"a\" > \"c\" 70\n"},
        {"a comma in quotes", SANKEY "a,b,\"1,200 kg, net\"",
         "node \"a\" 0 \"1,200 kg, net\"\nnode \"b\" 1 \"1,200 kg, net\"\nflow \"a\" > \"b\" 1200\n"},
        {"any blank before it", SANKEY "a,b,5\u202f€\na,c,3\u00a0€\na,d,\u20092\u3000€",
         "node \"a\" 0 \"10 €\"\nnode \"b\" 1 \"5 €\"\nnode \"c\" 1 \"3 €\"\nnode "
         "\"d\" 1 \"2 €\"\nflow \"a\" > \"b\" 5\nflow \"a\" > \"c\" 3\nflow \"a\" > "
         "\"d\" 2\n"},
        {"commas between thousands before it", SANKEY "a,b,1,200 €\na,c,1,200,300 €,",
         "node \"a\" 0 \"1,201,500 €\"\nnode \"b\" 1 \"1,200 €\"\nnode \"c\" 1 "
         "\"1,200,300 €\"\nflow \"a\" > \"b\" 1200\nflow \"a\" > \"c\" 1200300\n"},
        {"percent", SANKEY "a,b,40%\na,c,60 %",
         "node \"a\" 0 \"100%\"\nnode \"b\" 1 \"40%\"\nnode \"c\" 1 \"60%\"\n"
         "flow \"a\" > \"b\" 40\nflow \"a\" > \"c\" 60\n"},
        {"names of the columns", SANKEY "source,target,value\na,b,1",
         "node \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"names of the columns, in quotes", SANKEY "\"From\",\"To\",\"Amount (kg)\"\na,b,1",
         "node \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"comments, blank lines and more columns", "%% one\nsankey-beta %% two\n\n  %% a,b,3\n"
         "a,b,1 %% three\n\n\"c\",b,2,,\r\n  c , d , 3 \r\nd,e,4, %% five\nd,100%%,5",
         "node \"a\" 0 \"1\"\nnode \"b\" 2 \"3\"\nnode \"c\" 0 \"5\"\nnode \"d\" 1 \"9\"\n"
         "node \"e\" 2 \"4\"\nnode \"100%%\" 2 \"5\"\nflow \"a\" > \"b\" 1\nflow \"c\" > \"b\" 2\n"
         "flow \"c\" > \"d\" 3\nflow \"d\" > \"e\" 4\nflow \"d\" > \"100%%\" 5\n"},
        {"a flow twice", SANKEY "a,b,1\na,b,2",
         "node \"a\" 0 \"3\"\nnode \"b\" 1 \"3\"\nflow \"a\" > \"b\" 1\nflow \"a\" > \"b\" 2\n"},
        {"a flow of nothing", SANKEY "a,b,1\nb,c,0",
         "node \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nnode \"c\" 2 \"0\"\nflow \"a\" > \"b\" 1\n"
         "flow \"b\" > \"c\" 0\n"},
        {"comments right after a value", SANKEY "a,b,5%% kg\nb,c,4 % %% of all\nb,d,1%",
         "why: line 3: can't compare 4 % with values in another unit"},
        {"titles", "---\ntitle: Front\n---\nsankey-beta\naccTitle: Heard\na,b,1",
         "title \"Front\"\nnode \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"a title, marks and all", "---\ntitle: a &amp;lt; b\n---\n" SANKEY "a,b,1", "title \"a &lt; b\"\n"
                                                                                     "node \"a\" 0 \"1\"\n"
                                                                                     "node \"b\" 1 \"1\"\n"
                                                                                     "flow \"a\" > \"b\" 1\n"},
        {"a title of its own, and what is only called so", SANKEY "title Energy, 2026\n"
         "title , b , 1\ntitle,b,1\naccDescr one,b,2",
         "title \"Energy, 2026\"\nnode \"title\" 0 \"2\"\nnode \"b\" 1 \"4\"\n"
         "node \"accDescr one\" 0 \"2\"\nflow \"title\" > \"b\" 1\nflow \"title\" > \"b\" 1\n"
         "flow \"accDescr one\" > \"b\" 2\n"},
        {"a title too late, and one with commas", SANKEY "title a,b,5\nb,c,1\ntitle d,b,2",
         "title \"a,b,5\"\nnode \"b\" 1 \"2\"\nnode \"c\" 2 \"1\"\nnode \"title d\" 0 \"2\"\n"
         "flow \"b\" > \"c\" 1\nflow \"title d\" > \"b\" 2\n"},
        {"a title that began as a flow", SANKEY "a,b,5\ntitle x,&nbsp;,5",
         "title \"x, ,5\"\nnode \"a\" 0 \"5\"\nnode \"b\" 1 \"5\"\nflow \"a\" > \"b\" "
         "5\n"},
        {"small values", SANKEY "a,b,1.5e-3\na,c,1.25e1\nb,d,0.001",
         "node \"a\" 0 \"12.5\"\nnode \"b\" 1 \"0.0015\"\nnode \"c\" 2 \"12.5\"\n"
         "node \"d\" 2 \"0.001\"\nflow \"a\" > \"b\" 0.0015\nflow \"a\" > \"c\" 12.5\n"
         "flow \"b\" > \"d\" 0.001\n"},
        {"sums", SANKEY "a,b,0.1\na,c,0.2\nd,a,0.05\ne,f,1234.5678",
         "node \"a\" 1 \"0.3\"\nnode \"b\" 2 \"0.1\"\nnode \"c\" 2 \"0.2\"\nnode \"d\" 0 \"0.05\"\n"
         "node \"e\" 0 \"1,234.57\"\nnode \"f\" 2 \"1,234.57\"\nflow \"a\" > \"b\" 0.1\n"
         "flow \"a\" > \"c\" 0.2\nflow \"d\" > \"a\" 0.05\nflow \"e\" > \"f\" 1234.5678\n"},
        {"sums of small values", SANKEY "a,b,0.00012\na,c,0.0000345",
         "node \"a\" 0 \"0.000155\"\nnode \"b\" 1 \"0.00012\"\nnode \"c\" 1 \"0.0000345\"\n"
         "flow \"a\" > \"b\" 0.00012\nflow \"a\" > \"c\" 0.0000345\n"},
        {"sums of great ones", SANKEY "a,b,123456789012\na,c,1.5e21\nc,d,1e15\nc,e,999999999999999",
         "node \"a\" 0 \"1.5e+21\"\nnode \"b\" 2 \"123,456,789,012\"\nnode \"c\" 1 \"1.5e+21\"\n"
         "node \"d\" 2 \"1e+15\"\nnode \"e\" 2 \"999,999,999,999,999\"\n"
         "flow \"a\" > \"b\" 123456789012\nflow \"a\" > \"c\" 1.5e21\n"
         "flow \"c\" > \"d\" 1000000000000000\nflow \"c\" > \"e\" 999999999999999\n"},
        {"of ones that are smaller yet", SANKEY "a,b,1.602e-19\na,c,2e-20",
         "node \"a\" 0 \"1.8e-19\"\nnode \"b\" 1 \"1.6e-19\"\nnode \"c\" 1 \"2e-20\"\n"
         "flow \"a\" > \"b\" 1.602e-19\nflow \"a\" > \"c\" 2e-20\n"},
        {"columns", SANKEY "a,b,1\nb,c,1\na,d,1\ne,b,1",
         "node \"a\" 0 \"2\"\nnode \"b\" 1 \"2\"\nnode \"c\" 2 \"1\"\nnode \"d\" 2 \"1\"\n"
         "node \"e\" 0 \"1\"\nflow \"a\" > \"b\" 1\nflow \"b\" > \"c\" 1\nflow \"a\" > \"d\" 1\n"
         "flow \"e\" > \"b\" 1\n"},
        {"columns from the left", "---\nconfig:\n  sankey:\n    nodeAlignment: left\n---\n" SANKEY
         "a,b,1\nb,c,1\na,d,1\ne,c,1",
         "node \"a\" 0 \"2\"\nnode \"b\" 1 \"1\"\nnode \"c\" 2 \"2\"\nnode \"d\" 1 \"1\"\n"
         "node \"e\" 0 \"1\"\nflow \"a\" > \"b\" 1\nflow \"b\" > \"c\" 1\nflow \"a\" > \"d\" 1\n"
         "flow \"e\" > \"c\" 1\n"},
        {"from the right", "%%{init: {'sankey': {'nodeAlignment': 'right'}}}%%\n" SANKEY
         "a,b,1\nb,c,1\na,d,1\ne,c,1",
         "node \"a\" 0 \"2\"\nnode \"b\" 1 \"1\"\nnode \"c\" 2 \"2\"\nnode \"d\" 2 \"1\"\n"
         "node \"e\" 1 \"1\"\nflow \"a\" > \"b\" 1\nflow \"b\" > \"c\" 1\nflow \"a\" > \"d\" 1\n"
         "flow \"e\" > \"c\" 1\n"},
        {"and near what they lead to", "%%{init: {\"sankey\": {\"nodeAlignment\": \"center\"}} }%%\n" SANKEY
         "a,b,1\nb,c,1\na,d,1\ne,c,1",
         "node \"a\" 0 \"2\"\nnode \"b\" 1 \"1\"\nnode \"c\" 2 \"2\"\nnode \"d\" 1 \"1\"\n"
         "node \"e\" 1 \"1\"\nflow \"a\" > \"b\" 1\nflow \"b\" > \"c\" 1\nflow \"a\" > \"d\" 1\n"
         "flow \"e\" > \"c\" 1\n"},
        {"no values", "---\nconfig:\n  sankey:\n    showValues: false\n---\n" SANKEY "a,b,1",
         "node \"a\" 0\nnode \"b\" 1\nflow \"a\" > \"b\" 1\n"},
        {"what is around values", "---\nconfig:\n  sankey:\n    prefix: \"$\"\n    suffix: ' M'\n---\n" SANKEY
         "a,b,1.5",
         "node \"a\" 0 \"$1.5 M\"\nnode \"b\" 1 \"$1.5 M\"\nflow \"a\" > \"b\" 1.5\n"},
        {"as JSON writes it", "%%{init: {\"sankey\": {\"prefix\": \"\\u20ac\", "
         "\"suffix\": \"\\u00a0Mio. \\\"net\\\"\"}}}%%\n" SANKEY "a,b,5",
         "node \"a\" 0 \"€5 Mio. \"net\"\"\nnode \"b\" 1 \"€5 Mio. \"net\"\"\nflow "
         "\"a\" > \"b\" 5\n"},
        {"and wrongly", "---\nconfig:\n  sankey:\n    suffix: \" l\\q\"\n---\n" SANKEY "a,b,5",
         "node \"a\" 0 \"5 l\\q\"\nnode \"b\" 1 \"5 l\\q\"\nflow \"a\" > \"b\" 5\n"},
        {"none", "%%{init: {'sankey': {'prefix': null, 'suffix': ~}}}%%\n" SANKEY "a,b,$5 k",
         "node \"a\" 0 \"$5 k\"\nnode \"b\" 1 \"$5 k\"\nflow \"a\" > \"b\" 5\n"},
        {"none, in quotes", "---\nconfig:\n  sankey:\n    prefix:\n    suffix: 'null'\n---\n" SANKEY "a,b,$5",
         "node \"a\" 0 \"$5null\"\nnode \"b\" 1 \"$5null\"\nflow \"a\" > \"b\" 5\n"},
        {"set twice, of which the later goes", "---\nconfig:\n  sankey:\n    suffix: ' kg'\n---\n"
         "%%{init: {'sankey': {'suffix': ' t'}}}%%\n" SANKEY "a,b,1",
         "node \"a\" 0 \"1 t\"\nnode \"b\" 1 \"1 t\"\nflow \"a\" > \"b\" 1\n"},
        {"a comment after it", "---\nconfig:\n  sankey:\n    suffix: kg # weight\n---\n" SANKEY "a,b,1",
         "node \"a\" 0 \"1kg\"\nnode \"b\" 1 \"1kg\"\nflow \"a\" > \"b\" 1\n"},
        {"that instead of a unit", "---\nconfig: {sankey: {suffix: \" GWh\", prefix: \"\"}}\n---\n" SANKEY
         "a,b,$5k",
         "node \"a\" 0 \"5 GWh\"\nnode \"b\" 1 \"5 GWh\"\nflow \"a\" > \"b\" 5\n"},
        {"the first node's color", "---\nconfig:\n  sankey:\n    linkColor: source\n---\n" SANKEY "a,b,1",
         "color from\nnode \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"the other's", "%%{init: {'sankey': {'linkColor': 'target'}}}%%\n" SANKEY "a,b,1",
         "color to\nnode \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"one for all", "%%{init: {'sankey': {'linkColor': '#1f77b4'}}}%%\n" SANKEY "a,b,1",
         "color #0076c8\nnode \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"colors of nodes", "---\nconfig:\n  sankey:\n    nodeColors:\n      Solid fuel: '#8b4513'\n"
         "      \"b, c\": \"#0a0\"\n      nobody: red\n---\n" SANKEY "Solid fuel,\"b, c\",1\na,\"b, c\",1",
         "node \"Solid fuel\" 0 \"1\" #c85300\nnode \"b, c\" 1 \"2\" #00c800\nnode \"a\" 0 \"1\"\n"
         "flow \"Solid fuel\" > \"b, c\" 1\nflow \"a\" > \"b, c\" 1\n"},
        {"a gray one", "---\nconfig:\n  sankey:\n    nodeColors:\n      a: '#999'\n      b: no color\n---\n"
         SANKEY "a,b,1",
         "node \"a\" 0 \"1\" gray\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"but not of what else is set later", "---\nconfig:\n  sankey:\n    nodeColors:\n      a: '#c00'\n"
         "---\n%%{init: {'themeVariables': {'b': 'red'}}}%%\n" SANKEY "a,b,1",
         "node \"a\" 0 \"1\" #c80000\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"nor after an init", "%%{init: {'sankey': {'nodeColors': {'a': '#c00'}}}}%%\n"
         "%%{init: {'themeVariables': {'b': 'red'}}}%%\n" SANKEY "a,b,1",
         "node \"a\" 0 \"1\" #c80000\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"and as JSON", "%%{init: {\"sankey\": {\"nodeColors\": {\"a\": \"#ff0000\", \"b\": \"blue\"}, "
         "\"showValues\": false}}}%%\n" SANKEY "a,b,1\nb,c,1",
         "node \"a\" 0 #c80000\nnode \"b\" 1 #0000c8\nnode \"c\" 2\nflow \"a\" > \"b\" 1\n"
         "flow \"b\" > \"c\" 1\n"},
        {"settings nobody knows", "---\nconfig:\n  sankey:\n    width: 900\n    linkColor: rainbow\n"
         "    nodeAlignment: middle\n    useMaxWidth: false\n---\n" SANKEY "a,b,1",
         "node \"a\" 0 \"1\"\nnode \"b\" 1 \"1\"\nflow \"a\" > \"b\" 1\n"},
        {"why no value", SANKEY "a,b,1\nb,c",
         "why: line 3: can't read b,c"},
        {"why no number", SANKEY "a,b,1\nb,c,many",
         "why: line 3: can't read b,c,many"},
        {"why the columns' names come too late", SANKEY "a,b,1\nsource,target,value",
         "why: line 3: can't read source,target,value"},
        {"why no name", SANKEY ",b,1",
         "why: line 2: can't read ,b,1"},
        {"why a name of blanks", SANKEY "a,\" \",1",
         "why: line 2: can't read a,\" \",1"},
        {"why too much", SANKEY "a,b,c,1",
         "why: line 2: can't read a,b,c,1"},
        {"why commas elsewhere", SANKEY "a,b,12,00",
         "why: line 2: can't read a,b,12,00"},
        {"why commas after two digits", SANKEY "a,b,1,20,300",
         "why: line 2: can't read a,b,1,20,300"},
        {"why a comma between quotes", SANKEY "a,b,\"1\",200",
         "why: line 2: can't read a,b,\"1\",200"},
        {"why quotes in quotes there", SANKEY "a,b,\"1\"\"\",200",
         "why: line 2: can't read a,b,\"1\"\"\",200"},
        {"why a number after the percent sign of Arabic", SANKEY "a,b,5٪50",
         "why: line 2: can't read a,b,5٪50"},
        {"why two numbers", SANKEY "a,b,5 10",
         "why: line 2: can't read a,b,5 10"},
        {"why a comma for a point", SANKEY "a,b,\"1.200,50\"",
         "why: line 2: can't read a,b,\"1.200,50\""},
        {"why a comma for a point, with three digits after it", SANKEY "a,b,2\na,c,0,125 kg",
         "why: line 3: can't read a,c,0,125 kg"},
        {"why a name with a comma", SANKEY "Waste,Glass,25\nWaste,Paper, 100% recycled,40",
         "why: line 3: can't read Waste,Paper, 100% recycled,40"},
        {"why two flows", SANKEY "a,b,5k,c,d,7k",
         "why: line 2: can't read a,b,5k,c,d,7k"},
        {"why another number", SANKEY "a,b,45 TWh,2023",
         "why: line 2: can't read a,b,45 TWh,2023"},
        {"why blanks between thousands", SANKEY "a,b,1\u202f500",
         "why: line 2: can't read a,b,1   500"},
        {"why quotes between them", SANKEY "a,b,6’500",
         "why: line 2: can't read a,b,6’500"},
        {"why an arrow between numbers", SANKEY "a,b,5 → 10",
         "why: line 2: can't read a,b,5 → 10"},
        {"why wide digits", SANKEY "a,b,5００",
         "why: line 2: can't read a,b,5００"},
        {"why a fraction", SANKEY "a,b,1½",
         "why: line 2: can't read a,b,1½"},
        {"why a sign for a point", SANKEY "a,b,5€50",
         "why: line 2: can't read a,b,5€50"},
        {"why ten thousands and more", SANKEY "a,b,1億2000万円",
         "why: line 2: can't read a,b,1億2000万円"},
        {"why more after a quote", SANKEY "\"a\" b,c,1",
         "why: line 2: can't read \"a\" b,c,1"},
        {"why a quote has no end", SANKEY "a,b,1\n\"b,c,1\nd,e,1",
         "why: line 3: can't read \"b,c,1"},
        {"why an arrow", SANKEY "a --> b: 5",
         "why: line 2: can't read a --> b: 5"},
        {"why a range", SANKEY "a,b,5-10",
         "why: line 2: can't read a,b,5-10"},
        {"why a range with blanks", SANKEY "a,b,5 – 10",
         "why: line 2: can't read a,b,5 – 10"},
        {"why a range with a dash", SANKEY "a,b,5–10",
         "why: line 2: can't read a,b,5–10"},
        {"why a part", SANKEY "a,b,1/2",
         "why: line 2: can't read a,b,1/2"},
        {"why times", SANKEY "a,b,5×10³",
         "why: line 2: can't read a,b,5×10³"},
        {"why negative", SANKEY "a,b,1\nb,c,-5 kg",
         "why: line 3: can't draw a flow of -5 kg"},
        {"why negative with a sign of its own", SANKEY "a,b,−5",
         "why: line 2: can't read a,b,−5"},
        {"why another unit", SANKEY "a,b,12 TWh\nb,c,800 GWh",
         "why: line 3: can't compare 800 GWh with values in another unit"},
        {"why a unit once", SANKEY "a,b,500\nb,c,1.5k",
         "why: line 3: can't compare 1.5k with values in another unit"},
        {"why none once", SANKEY "a,b,1.5k\nb,c,500",
         "why: line 3: can't compare 500 with values in another unit"},
        {"why another unit in quotes", SANKEY "a,b,\"5 MWh \"\"net\"\"\"\nb,c,\"4 GWh \"\"net\"\"\"",
         "why: line 3: can't compare 4 GWh \"net\" with values in another unit"},
        {"why another currency", SANKEY "a,b,$5\nb,c,€5",
         "why: line 3: can't compare €5 with values in another unit"},
        {"why to itself", SANKEY "a,b,1\nb,b,1",
         "why: line 3: can't draw a flow from b to itself"},
        {"why back", SANKEY "a,b,1\nb,c,1\nc,a,1\nc,d,1",
         "why: line 4: can't draw a flow that leads back to a"},
        {"why back, by a flow that comes earlier", SANKEY "c,a,1\na,b,1\nc,d,1\nb,c,1",
         "why: line 5: can't draw a flow that leads back to c"},
        {"why nothing", SANKEY "source,target,value",
         "why: nothing to draw"},
        {"why nothing but zeros", SANKEY "a,b,0\nb,c,0.0",
         "why: nothing to draw"},
        {"why too great", SANKEY "a,b,1e300",
         "why: too large to draw"},
        {"why past all numbers", SANKEY "a,b,1e309",
         "why: line 2: can't read a,b,1e309"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey: ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }
}

static void test_sankeynames(Test *t)
{
    static struct { Str name, src, want; } const names[] = {
        {"flows", SANKEY "a,b,1.5 kg\nb,c<br>d,1.25 kg",
         "Sankey diagram, 2 flows: a to b 1.5 kg, b to c d 1.25 kg"},
        {"one flow, described", SANKEY "accDescr: what goes where\na,b,1",
         "Sankey diagram, 1 flow: a to b 1. what goes where"},
        {"a title", "---\ntitle: Front\n---\n" SANKEY "a,b,1",
         "Front"},
        {"one that is heard, and a text with commas", "---\ntitle: Front\n---\n" SANKEY
         "accTitle: Heard\naccDescr: from a, to b, 5\na,b,1",
         "Heard. from a, to b, 5"},
        {"more than there is room for", SANKEY "a rather long name of a thing,another rather long name,1\n"
         "another rather long name,one more of these rather long names,1\n"
         "another rather long name,the last of these rather long names,1",
         "Sankey diagram, 3 flows: a rather long name of a thing to another rather "
         "long name 1, another rather long name to one more of these rather long names "
         "1, another rather long name to the last of these r…"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey's name: ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

// A source of n lines, in which each % is the line's number.
static Str sankeylines(Arena *a, Str line, i32 n)
{
    Buf b(a, 1<<12);
    print(&b, SANKEY);
    for (i32 i = 0; i < n; i++) {
        for (Cut c = {{}, line, 1}; c.tail.len;) {
            c = cut(c.tail, '%');
            print(&b, c.head);
            if (c.ok) {
                print(&b, (i64)i);
            }
        }
    }
    return finish(&b);
}

// How large a scene is, in a room if it has a height, and its text if that
// was made smaller.
static Str sankeysize(Arena *a, Str src, f32 width, f32 height)
{
    Arena        s   = carve(a, 1<<22);
    Str          why = {};
    ChartMeasure m   = chartfixed();
    Diagram     *d   = diagramparse(a, s, src, &why);
    ChartScene   r   = diagramscene(a, s, d, width, 1, &m, height);
    Buf          b(a, 64);
    printfloat(&b, r.w, 1);
    putbyte(&b, 'x');
    printfloat(&b, r.h, 1);
    f32 scale = 0;
    for (iz i = 0; i < r.len; i++) {
        scale = r.items[i].scale>0 ? r.items[i].scale : scale;
    }
    if (scale>0 && scale<1) {
        print(&b, " x");
        printfloat(&b, scale, 2);
    }
    return finish(&b);
}

static void test_sankeyscene(Test *t)
{
    static struct { Str name; f32 width; Str src, want; } const cases[] = {
        {"flows", 0, SANKEY "a,b,3\na,c,1\nd,c,2\nb,e,3",
         "chart 536x256 plot 0,0 536,256 any\nname \"Sankey diagram, 4 flows: a to b "
         "3, a to c 1, d to c 2, b to e 3\"\nband 2 22,1 264,1 h120 s0@0.45 to "
         "s1@0.45\nband 2 272,1 514,1 h120 s1@0.45 to s4@0.45\nband 4 22,175 263,175 "
         "273,175 514,175 h80 s3@0.45 to s2@0.45\nband 4 22,121 263,128 273,128 "
         "514,135 h40 s0@0.45 to s2@0.45\nrect 13,1 23,161 s0\nrect 263,1 273,121 s1\n"
         "rect 513,135 523,255 s2\nrect 13,175 23,255 s3\nrect 513,1 523,121 s4\ntext "
         "7,76 \"a\" smallbold right middle text\ntext 7,86 \"4\" small right middle "
         "text\nrect 276,50 288,72 r3 bg@0.75\ntext 279,56 \"b\" smallbold left middle "
         "text\ntext 279,66 \"3\" small left middle text\ntext 529,190 \"c\" smallbold "
         "left middle text\ntext 529,200 \"3\" small left middle text\ntext 7,210 "
         "\"d\" smallbold right middle text\ntext 7,220 \"2\" small right middle text\n"
         "text 529,56 \"e\" smallbold left middle text\ntext 529,66 \"3\" small left "
         "middle text\nhit band 143,61 item 0 \"From: a | To: b | Value: 3 | Share: "
         "75% of a, 100% of b\"\nhit band 393,61 item 1 \"From: b | To: e | Value: 3 | "
         "Share: 100% of b, 100% of e\"\nhit band 268,215 item 2 \"From: d | To: c | "
         "Value: 2 | Share: 100% of d, 67% of c\"\nhit band 268,148 item 3 \"From: a | "
         "To: c | Value: 1 | Share: 25% of a, 33% of c\"\nhit box 13,1 23,161 item 4 "
         "\"a | Out: 4\"\nhit box 263,1 273,121 item 5 \"b | In: 3 | Out: 3\"\nhit box "
         "513,135 523,255 item 6 \"c | In: 3\"\nhit box 13,175 23,255 item 7 \"d | "
         "Out: 2\"\nhit box 513,1 523,121 item 8 \"e | In: 3\"\n"},
        {"colors of nodes, one of them gray", 0, "---\nconfig:\n  sankey:\n    nodeColors:\n      a: '#c00'\n"
         "      b: '#999'\n---\n" SANKEY "a,b,1\na,c,1",
         "chart 286x254 plot 0,0 286,254 any\nname \"Sankey diagram, 2 flows: a to b "
         "1, a to c 1\"\nband 2 22,7 264,1 h120 hue#c80000@0.45 to dim@0.45\nband 2 "
         "22,127 264,133 h120 hue#c80000@0.45 to s2@0.45\nrect 13,7 23,247 hue#c80000\n"
         "rect 263,1 273,121 dim\nrect 263,133 273,253 s2\ntext 7,122 \"a\" smallbold "
         "right middle text\ntext 7,132 \"2\" small right middle text\ntext 279,56 "
         "\"b\" smallbold left middle text\ntext 279,66 \"1\" small left middle text\n"
         "text 279,188 \"c\" smallbold left middle text\ntext 279,198 \"1\" small left "
         "middle text\nhit band 143,64 item 0 \"From: a | To: b | Value: 1 | Share: "
         "50% of a, 100% of b\"\nhit band 143,190 item 1 \"From: a | To: c | Value: 1 "
         "| Share: 50% of a, 100% of c\"\nhit box 13,7 23,247 item 2 \"a | Out: 2\"\n"
         "hit box 263,1 273,121 item 3 \"b | In: 1\"\nhit box 263,133 273,253 item 4 "
         "\"c | In: 1\"\n"},
        {"gray flows", 0, "---\nconfig:\n  sankey:\n    linkColor: '#888'\n---\n" SANKEY "a,b,1",
         "chart 286x242 plot 0,0 286,242 any\nname \"Sankey diagram, 1 flow: a to b "
         "1\"\nband 2 22,1 264,1 h240 dim@0.45 to dim@0.45\nrect 13,1 23,241 s0\nrect "
         "263,1 273,241 s1\ntext 7,116 \"a\" smallbold right middle text\ntext 7,126 "
         "\"1\" small right middle text\ntext 279,116 \"b\" smallbold left middle "
         "text\ntext 279,126 \"1\" small left middle text\nhit band 143,121 item 0 "
         "\"From: a | To: b | Value: 1 | Share: 100% of a, 100% of b\"\nhit box 13,1 "
         "23,241 item 1 \"a | Out: 1\"\nhit box 263,1 273,241 item 2 \"b | In: 1\"\n"},
        {"in little room", 200, "%%{init: {'sankey': {'linkColor': 'target'}}}%%\n" SANKEY
         "Some fuel,Electricity,3\nElectricity,All the homes,2\nElectricity,Losses,1",
         "chart 200x168.2 plot 0,0 200,168.2\nname \"Sankey diagram, 3 flows: Some "
         "fuel to Electricity 3, Electricity to All the homes 2, Electricity to Losses "
         "1\"\nband 2 46.4,0.7 90.1,0.7 h158.9 s1@0.45 to s1@0.45\nband 2 95.4,0.7 "
         "161.6,0.7 h106 s2@0.45 to s2@0.45\nband 2 95.4,106.6 161.6,114.6 h53 s3@0.45 "
         "to s3@0.45\nrect 40.4,0.7 47,159.6 s0\nrect 89.4,0.7 96,159.6 s1\nrect "
         "160.9,0.7 167.5,106.6 s2\nrect 160.9,114.6 167.5,167.5 s3\ntext 36.4,76.8 "
         "\"Some fuel\" smallbold x0.66 right middle text\ntext 36.4,83.4 \"3\" small "
         "x0.66 right middle text\nrect 98,72.8 145.7,87.4 r2 bg@0.75\ntext 100,76.8 "
         "\"Electricity\" smallbold x0.66 left middle text\ntext 100,83.4 \"3\" small "
         "x0.66 left middle text\ntext 171.5,47 \"All the\" smallbold x0.66 left "
         "middle text\ntext 171.5,53.6 \"homes\" smallbold x0.66 left middle text\n"
         "text 171.5,60.3 \"2\" small x0.66 left middle text\ntext 171.5,137.7 "
         "\"Losses\" smallbold x0.66 left middle text\ntext 171.5,144.4 \"1\" small "
         "x0.66 left middle text\nhit band 68.2,80.1 item 0 \"From: Some fuel | To: "
         "Electricity | Value: 3 | Share: 100% of Some fuel, 100% of Electricity\"\n"
         "hit band 128.5,53.6 item 1 \"From: Electricity | To: All the homes | Value: "
         "2 | Share: 67% of Electricity, 100% of All the homes\"\nhit band 128.5,137.1 "
         "item 2 \"From: Electricity | To: Losses | Value: 1 | Share: 33% of "
         "Electricity, 100% of Losses\"\nhit box 40.4,0.7 47,159.6 item 3 \"Some fuel "
         "| Out: 3\"\nhit box 89.4,0.7 96,159.6 item 4 \"Electricity | In: 3 | Out: "
         "3\"\nhit box 160.9,0.7 167.5,106.6 item 5 \"All the homes | In: 2\"\nhit box "
         "160.9,114.6 167.5,167.5 item 6 \"Losses | In: 1\"\n"},
        {"a title, and no values", 300, "---\ntitle: Energy\nconfig:\n  sankey:\n    showValues: false\n"
         "    linkColor: '#1f77b4'\n---\n" SANKEY "a,b,1",
         "chart 286x262 plot 0,0 286,262 any\nname \"Energy\"\nband 2 22,21 264,21 "
         "h240 hue#0076c8@0.45 to hue#0076c8@0.45\nrect 13,21 23,261 s0\nrect 263,21 "
         "273,261 s1\ntext 7,141 \"a\" smallbold right middle text\ntext 279,141 \"b\" "
         "smallbold left middle text\ntext 1,7 \"Energy\" bold left middle text\nhit "
         "band 143,141 item 0 \"From: a | To: b | Value: 1 | Share: 100% of a, 100% of "
         "b\"\nhit box 13,21 23,261 item 1 \"a | Out: 1\"\nhit box 263,21 273,261 item "
         "2 \"b | In: 1\"\n"},
        {"a label with nothing below it", 0, "---\nconfig:\n  sankey:\n    nodeAlignment: left\n---\n" SANKEY
         "a,b,2\nb,c,2\na,d,1",
         "chart 536x254 plot 0,0 536,254 any\nname \"Sankey diagram, 3 flows: a to b "
         "2, b to c 2, a to d 1\"\nband 2 22,1 264,1 h160 s0@0.45 to s1@0.45\nband 2 "
         "272,1 514,1 h160 s1@0.45 to s2@0.45\nband 2 22,161 264,173 h80 s0@0.45 to "
         "s3@0.45\nrect 13,1 23,241 s0\nrect 263,1 273,161 s1\nrect 513,1 523,161 s2\n"
         "rect 263,173 273,253 s3\ntext 7,116 \"a\" smallbold right middle text\ntext "
         "7,126 \"3\" small right middle text\nrect 276,70 288,92 r3 bg@0.75\ntext "
         "279,76 \"b\" smallbold left middle text\ntext 279,86 \"2\" small left middle "
         "text\ntext 529,76 \"c\" smallbold left middle text\ntext 529,86 \"2\" small "
         "left middle text\ntext 279,208 \"d\" smallbold left middle text\ntext "
         "279,218 \"1\" small left middle text\nhit band 143,81 item 0 \"From: a | To: "
         "b | Value: 2 | Share: 67% of a, 100% of b\"\nhit band 393,81 item 1 \"From: "
         "b | To: c | Value: 2 | Share: 100% of b, 100% of c\"\nhit band 143,207 item "
         "2 \"From: a | To: d | Value: 1 | Share: 33% of a, 100% of d\"\nhit box 13,1 "
         "23,241 item 3 \"a | Out: 3\"\nhit box 263,1 273,161 item 4 \"b | In: 2 | "
         "Out: 2\"\nhit box 513,1 523,161 item 5 \"c | In: 2\"\nhit box 263,173 "
         "273,253 item 6 \"d | In: 1\"\n"},
        {"the first node's color, thin flows and none", 0,
         "---\nconfig:\n  sankey:\n    linkColor: source\n---\n" SANKEY "a,b,238\na,c,2\nd,c,0",
         "chart 310x265 plot 0,0 310,265 any\nname \"Sankey diagram, 3 flows: a to b "
         "238, a to c 2, d to c 0\"\nband 2 34,1 276,1 h238 s0@0.45 to s0@0.45\nband 2 "
         "34,239 276,251 h2 s0@0.57 to s0@0.57\nband 2 34,253 276,253 h0 s3@0.8 to "
         "s3@0.8\nrect 25,1 35,241 s0\nrect 275,1 285,239 s1\nrect 275,251 285,253 s2\n"
         "rect 25,253 35,255 s3\ntext 19,116 \"a\" smallbold right middle text\ntext "
         "19,126 \"240\" small right middle text\ntext 291,115 \"b\" smallbold left "
         "middle text\ntext 291,125 \"238\" small left middle text\ntext 291,247 \"c\" "
         "smallbold left middle text\ntext 291,257 \"2\" small left middle text\ntext "
         "19,249 \"d\" smallbold right middle text\ntext 19,259 \"0\" small right "
         "middle text\nhit band 155,120 item 0 \"From: a | To: b | Value: 238 | Share: "
         "99.2% of a, 100% of b\"\nhit band 155,246 item 1 \"From: a | To: c | Value: "
         "2 | Share: 0.8% of a, 100% of c\"\nhit band 155,253 item 2 \"From: d | To: c "
         "| Value: 0\"\nhit box 25,1 35,241 item 3 \"a | Out: 240\"\nhit box 275,1 "
         "285,239 item 4 \"b | In: 238\"\nhit box 275,251 285,253 item 5 \"c | In: "
         "2\"\nhit box 25,253 35,255 item 6 \"d | Out: 0\"\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey drawn: ", cases[i].name), dgscenestr(&a, cases[i].src, cases[i].width),
               cases[i].want);
    }

    // A room is filled as far as the columns' distance and the heights may
    // grow. What is too large is made smaller, with room for its names in
    // fewer lines then, and fills both sides too.
    static struct { Str line; i32 n; f32 width, height; Str want; } const rooms[] = {
        {"a,b,3\nb,c,2\n", 1, 0, 0, "536x242"},
        {"a,b,3\nb,c,2\n", 1, 4000, 0, "536x242"},
        {"a,b,3\nb,c,2\n", 1, 4000, 4000, "1016x962"},
        {"a,b,3\nb,c,2\n", 1, 4000, 300, "1016x300"},
        {"a,b,3\nb,c,2\n", 1, 600, 4000, "600x962"},
        {"a,b,3\nb,c,2\n", 1, 300, 600, "300x600"},
        {"a,b,3\nb,c,2\n", 1, 536, 242, "536x242"},
        {"a,b,3\nb,c,2\n", 1, 200, 100, "200x99.6 x0.41"},
        {"all of it,one of the places it goes to %,1\n", 16, 0, 0, "430x512"},
        {"all of it,one of the places it goes to %,1\n", 16, 200, 0, "200x634 x0.94"},
        {"all of it,one of the places it goes to %,1\n", 16, 200, 4000, "200x1077.4 x0.94"},
        {"all of it,one of the places it goes to %,1\n", 16, 300, 600, "300x596"},
        {"all of it,one of the places it goes to %,1\n", 16, 300, 200, "261.7x200 x0.39"},
        {"all of it,one of the places it goes to %,1\n", 16, 100, 400, "99.5x400 x0.47"},
        {"all of it,one of the places it goes to %,1\n", 16, 100, 200, "99.2x200 x0.39"},
        {"all of it,one of the places it goes to %,1\n", 16, 120, 250, "119.9x250 x0.37"},
        {"all of it,one of the places it goes to %,1\n", 16, 240, 550, "240x546.8 x0.9"},
        {"all of it,one of the places it goes to %,1\n", 16, 100, 250, "99.7x250 x0.37"},
        {"all of it,one of the places it goes to %,1\n", 16, 1, 1000000, "1x5.4 x0"},
        {"all of it,one of the places it goes to %,1\n", 16, 1000000, 1, "0.8x1 x0"},
    };
    for (iz i = 0; i < countof(rooms); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey in a room, ", istr(&a, i)),
               sankeysize(&a, sankeylines(&a, rooms[i].line, rooms[i].n), rooms[i].width, rooms[i].height),
               rooms[i].want);
    }

    // A long title may be as wide as the room, so that it takes no more of the
    // height than was left for it
    static struct { f32 width, height; Str want; } const titled[] = {
        {0, 0, "340x298"}, {700, 300, "686x299"}, {1600, 300, "746x299"}, {1600, 900, "746x899"},
        {150, 300, "150x279.2 x0.87"},
    };
    for (iz i = 0; i < countof(titled); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey with a long title, ", istr(&a, i)),
               sankeysize(&a, "---\ntitle: Where the money went in the year that ended in June, by department "
                              "and by what it was spent on, before the changes of autumn\n---\n" SANKEY
                              "Sales,Costs,70\nSales,Profit,30", titled[i].width, titled[i].height),
               titled[i].want);
    }

    // With more than 16 in a column a value is beside its name, not below
    static struct { Str line; i32 n; Str want; } const many[] = {
        {"a,b%,2\n", 16, "304x427"}, {"a,b%,2\n", 17, "328x435"},
        {"b%,a,2\n", 16, "304x427"}, {"b%,a,2\n", 17, "328x435"},
    };
    for (iz i = 0; i < countof(many); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey of many, ", istr(&a, i)),
               sankeysize(&a, sankeylines(&a, many[i].line, many[i].n), 0, 0), many[i].want);
    }
}

// n nodes in a row that each lead to the next few: the reason, or nothing if
// its scene is drawn.
static Str sankeyrow(Arena *a, i32 n, i32 each)
{
    Buf b(a, 1<<12);
    print(&b, SANKEY);
    for (i32 i = 0; i < n; i++) {
        for (i32 k = 1; k<=each && i+k<n; k++) {
            putbyte(&b, 'a');
            print(&b, (i64)i);
            print(&b, ",a");
            print(&b, (i64)i + k);
            print(&b, ",");
            print(&b, (i64)k);
            putbyte(&b, '\n');
        }
    }
    Str r = dgscenestr(a, finish(&b), 700);
    return startswith(r, "not drawn: ") ? r : Str("");
}

static void test_sankeylarge(Test *t)
{
    Str large = "not drawn: too large to draw\n";
    static struct { Str name, head, line; i32 n; Str end; b32 large; } const cases[] = {
        {"nodes",             SANKEY, "a%,b%,1\n", 250, "", 0},
        {"nodes, one more",   SANKEY, "a%,b%,1\n", 250, "c,a0,1\n", 1},
        {"flows",             SANKEY, "a,b,1\n", 1000, "", 0},
        {"flows, one more",   SANKEY, "a,b,1\n", 1001, "", 1},
        {"from one",          SANKEY, "a,b%,1\n", 499, "", 0},
        {"to one",            SANKEY, "b%,a,1\n", 499, "", 0},
        {"through one",       SANKEY, "a%,b,1\nb,c%,1\n", 249, "", 0},
        {"flows of nothing",  SANKEY "a,b,1\n", "a%,b%,0\n", 249, "", 0},
        {"words in a name",   SANKEY "a,", "word ", 5000, ",1", 0},
        {"letters in a name", SANKEY "a,", "word", 5000, ",1", 0},
        {"quotes in a name",  SANKEY "a,\"", "\"\"", 5000, "\",1", 0},
        {"digits",            SANKEY "a,b,0.", "0", 40, "1", 0},
        {"settings",          "%%{init: {'sankey': {", "'suffix': '%', ", 2500, "}}}%%\n" SANKEY "a,b,1", 0},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   r = plotmany(&a, t->room, cases[i].head, cases[i].line, cases[i].n, cases[i].end, 700);
        expect(t, concat(&a, "sankey's limit: ", cases[i].name), r, cases[i].large ? large : Str(""));
    }
    static struct { i32 n, each; } const rows[] = {{20, 1}, {500, 1}, {60, 17}, {335, 3}};
    for (iz i = 0; i < countof(rows); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "sankey's limit: in a row, ", istr(&a, rows[i].n)),
               sankeyrow(&a, rows[i].n, rows[i].each), "");
    }
    plotsmall(t, "sankey", "---\ntitle: x y z\nconfig:\n  sankey:\n    suffix: ' kg'\n---\n" SANKEY
                           "Some fuel,Electricity,3\nElectricity,\"Homes, \"\"all\"\"\",2\n"
                           "Electricity,Losses,1\nSun,Losses,0.5\nSun,\"Homes, \"\"all\"\"\",0\n");
    plotlong(t, "sankey, a long name", SANKEY "a,\"", "\",3\na,b,1\n");
}
