// Tests of the layout of boxes and links (graph.cpp): the solver against
// trying everything, small graphs' places, what must hold of random ones
// (graphcheck.cpp) and how good those are all together, and that too little
// room or time ends in no layout.
//
// This is free and unencumbered software released into the public domain.

// What y costs, or -1 if an arc is too short.
static i64 grtcost(GrArc *arcs, i32 m, i32 *y)
{
    i64 r = 0;
    for (i32 i = 0; i < m; i++) {
        i32 d = y[arcs[i].head] - y[arcs[i].tail];
        if (d < arcs[i].d) {
            return -1;
        }
        r += (i64)d * arcs[i].w;
    }
    return r;
}

static void test_graphsolve(Test *t)
{
    for (u64 seed = 1; seed <= 3000; seed++) {
        Arena  a       = t->perm;
        GrcGen gen     = {seed};
        GrArc  arcs[16] = {};
        i32    n       = 1 + grcpick(&gen, 5);
        i32    m       = n>1 ? grcpick(&gen, 9) : 0;
        i32    most    = n>4 ? 1 : 2;     // units an arc
        i32    span    = most*(n-1) + 1;  // so this many places are enough
        for (i32 i = 0; i < m; i++) {
            i32 u = grcpick(&gen, n-1);
            arcs[i] = {u, u + 1 + grcpick(&gen, n-1-u), grcpick(&gen, most+1), grcpick(&gen, 4)};
        }
        i32 y[5]    = {};
        i64 least   = -1;
        i32 choices = 1;
        for (i32 i = 0; i < n; i++) {
            choices *= span;
        }
        for (i32 c = 0; c < choices; c++) {
            for (i32 i = 0, rest = c; i < n; i++, rest /= span) {
                y[i] = rest % span;
            }
            i64 cost = grtcost(arcs, m, y);
            least = cost>=0 && (least<0 || cost<least) ? cost : least;
        }
        i64 steps = 100000;
        b32 ok    = grsolve(a, &steps, n, arcs, m, seed&1, y);
        i64 cost  = ok ? grtcost(arcs, m, y) : -2;
        i32 first = y[0];
        for (i32 i = 0; i < n; i++) {
            first = grmin(first, y[i]);
        }
        if (!expect(t, "graph solver", istr(&a, cost), istr(&a, least)) ||
                !expect(t, "graph solver from 0", istr(&a, seed&1 ? first>=0 : first==0), "1")) {
            break;
        }
    }

    // A cycle has no solution, and no time or room is no answer
    Arena a        = t->perm;
    GrArc cycle[4] = {{0, 1, 1, 1}, {1, 0, 1, 1}};
    GrArc chain[4] = {{0, 1, 1, 1}};
    i32   y[2]     = {};
    i64   steps    = 1000;
    i64   none     = 1;
    expect(t, "graph solver cycle",    istr(&a, grsolve(a, &steps, 2, cycle, 2, 0, y)), "0");
    expect(t, "graph solver no steps", istr(&a, grsolve(a, &none, 2, chain, 1, 0, y)), "0");
    expect(t, "graph solver no room",  istr(&a, grsolve(carve(&a, 64), &steps, 2, chain, 1, 0, y)), "0");

    // When its time is up, it stops soon
    enum : i32 { N = 200, M = 600 };
    GrcGen gen  = {1};
    GrArc *arcs = alloc<GrArc>(&a, M+N);
    i32   *at   = alloc<i32>(&a, N);
    for (i32 i = 0; i < M; i++) {
        i32 u = grcpick(&gen, N-1);
        arcs[i] = {u, u + 1 + grcpick(&gen, grmin(N-1-u, 20)), 1, 1 + grcpick(&gen, 4)};
    }
    i64 all  = 10000000;
    i64 left = all;
    b32 ok   = grsolve(a, &left, N, arcs, M, 0, at);
    i64 half = (all - left)/2;
    i64 over = half;
    b32 no   = grsolve(a, &over, N, arcs, M, 0, at);
    expect(t, "graph solver half the steps", istr(&a, ok && !no && over<0 && -over<half/20), "1");
}

// Places as text: each node's middle, each group's corners, and each link's
// ends and its label's middle.
static Str grtshow(Arena *a, Graph *g)
{
    Buf b(a, 256);
    for (i32 i = 0; i < g->nnodes; i++) {
        GraphNode *n = g->nodes + i;
        print(&b, i ? Str(" ") : Str(""));
        print(&b, (i64)n->x);
        putbyte(&b, ',');
        print(&b, (i64)n->y);
        if (n->bar) {
            print(&b, n->w>n->h ? Str("-") : Str("|"));
        }
    }
    for (i32 i = 0; i < g->ngroups; i++) {
        GraphGroup *p = g->groups + i;
        i32 v[4] = {p->x0, p->y0, p->x1, p->y1};
        for (i32 k = 0; k < 4; k++) {
            print(&b, k ? Str(",") : Str(" ["));
            print(&b, (i64)v[k]);
        }
        putbyte(&b, ']');
    }
    for (i32 i = 0; i < g->nlinks; i++) {
        GraphLink *l = g->links + i;
        print(&b, l->npts ? Str(" ") : Str(" none"));
        for (i32 k = 0; k<l->npts; k += l->npts-1) {
            print(&b, k ? Str(">") : Str(""));
            print(&b, (i64)l->pts[k].x);
            putbyte(&b, ',');
            print(&b, (i64)l->pts[k].y);
        }
        if (l->labelw) {
            putbyte(&b, '@');
            print(&b, (i64)l->labelx);
            putbyte(&b, ',');
            print(&b, (i64)l->labely);
        }
    }
    print(&b, " in ");
    print(&b, (i64)g->w);
    putbyte(&b, ',');
    print(&b, (i64)g->h);
    return finish(&b);
}

// A graph from text: "TB", then nodes as "a", links as "ab", in groups by
// "(" and ")"; after either, "=" and a label's width, "*" for a bar, "<"
// for a diamond, "!" for a hidden link, "2" to "9" for its length. A box is
// 60 by 30.
static Graph grtgraph(Arena *a, Str s)
{
    Graph g = {};
    g.dir    = s[0]=='T' ? GD_TB : s[0]=='B' ? GD_BT : s[0]=='L' ? GD_LR : GD_RL;
    g.steps  = 1000000;
    g.nodes  = alloc<GraphNode>(a, 26);
    g.groups = alloc<GraphGroup>(a, 26);
    g.links  = alloc<GraphLink>(a, 26);
    i32 in = -1;
    for (iz i = 3; i < s.len; i++) {
        u8 c = s[i];
        u8 d = i+1<s.len ? s[i+1] : (u8)' ';
        if (c == '(') {
            g.groups[g.ngroups] = {in, GD_SAME, 40, 16, 0, 0, 0, 0, 0, 0, {}};
            in = g.ngroups++;
            if (d>='A' && d<='Z') {  // its own direction
                g.groups[in].dir = d=='T' ? GD_TB : d=='B' ? GD_BT : d=='L' ? GD_LR : GD_RL;
                i++;
            }
        } else if (c == ')') {
            in = g.groups[in].parent;
        } else if (c>='a' && c<='z' && ((d>='a' && d<='z') || (d>='0' && d<='1'))) {
            GraphLink *l = g.links + g.nlinks++;
            l->from   = c - 'a';
            l->to     = d>='a' ? d-'a' : ~(d-'0');
            l->minlen = 1;
            i++;
            for (; i+1<s.len && s[i+1]!=' ' && s[i+1]!=')'; i++) {
                switch (s[i+1]) {
                case '=': l->labelw = 40; l->labelh = 16; break;
                case '!': l->hidden = 1; break;
                default:  l->minlen = s[i+1] - '0'; break;
                }
            }
        } else if (c>='a' && c<='z') {
            GraphNode *n = g.nodes + g.nnodes++;
            n->w     = d=='*' ? 50 : 60;
            n->h     = d=='*' ? 8 : 30;
            n->bar   = d == '*';
            n->group = in;
            if (d == '<') {
                n->outline    = alloc<ChartPt>(a, 4);
                n->noutline   = 4;
                n->outline[0] = {0, -15};
                n->outline[1] = {30, 0};
                n->outline[2] = {0, 15};
                n->outline[3] = {-30, 0};
            }
        }
    }
    return g;
}

// What is given first goes first where that is as good: a loop starts with
// it, ranks, groups and parts have it on the left, and what a box leads to
// is in the order of its links.
static void test_graphplaces(Test *t)
{
    static struct { Str graph, want; } const cases[] = {
        {"TB a", "30,15 in 60,30"},
        {"TB a b ab", "30,15 30,77 30,30>30,62 in 60,92"},
        {"BT a b ab", "30,77 30,15 30,62>30,30 in 60,92"},
        {"LR a b ab", "30,15 122,15 60,15>92,15 in 152,30"},
        {"RL a b ab", "122,15 30,15 92,15>60,15 in 152,30"},
        {"TB a b ab=", "30,15 30,93 30,30>30,78@30,54 in 60,108"},
        {"TB a b c ab ac", "72,15 30,77 115,77 58,30>43,62 85,30>101,62 in 145,92"},
        {"TB a b ab ba", "30,15 30,77 25,30>25,62 35,62>35,30 in 60,92"},
        {"TB a b c ab bc ca",
         "30,15 30,77 30,139 30,30>30,62 30,92>30,124 42,124>42,30 in 67,154"},
        {"TB a b c ab bc ac",
         "30,15 30,77 30,139 30,30>30,62 30,92>30,124 42,30>42,124 in 67,154"},
        {"TB a b c ab bc ac=",
         "30,15 30,77 30,155 30,30>30,62 30,92>30,140 53,30>53,140@73,116 in 93,170"},
        {"TB a b c ab ba cb",
         "30,15 30,77 115,15 25,30>25,62 35,62>35,30 91,30>54,62 in 145,92"},
        {"TB a b ba ab", "30,15 30,77 25,62>25,30 35,30>35,62 in 60,92"},
        {"TB a b c d ac bd", "30,15 115,15 30,77 115,77 30,30>30,62 115,30>115,62 in 145,92"},
        {"TB (a) (b) c", "40,47 145,47 240,15 [0,0,80,72] [105,0,185,72] in 270,72"},
        {"TB a (b c) d bd", "30,15 125,47 210,47 125,119 [85,0,251,72] 125,62>125,104 in 251,134"},
        {"TB a b c d e ae be ce de",
         "30,15 115,15 200,15 285,15 157,77 54,30>133,62 128,30>143,62 186,30>170,62 "
         "261,30>181,62 in 315,92"},
        {"TB a b c d e f g ag bg cg dg eg fg",
         "30,15 115,15 200,15 285,15 370,15 455,15 242,80 54,30>218,65 139,30>227,65 "
         "212,30>237,65 272,30>246,65 346,30>256,65 431,30>266,65 in 485,95"},
        {"TB a b c d ab ac ad",
         "115,15 30,77 115,77 200,77 91,30>54,62 115,30>115,62 139,30>176,62 in 230,92"},
        {"TB a b< c d< e f ab bc= bd= de= df=",
         "56,15 56,77 30,155 115,155 38,233 123,233 56,30>56,62 49,88>36,140@43,116 "
         "72,83>111,141@105,116 91,158>41,218@46,194 116,169>121,218@119,194 in 153,248"},
        {"TB a b< c d< e f ab bd= bc= df= de=",
         "55,15 55,77 120,155 35,155 115,233 30,233 55,30>55,62 50,89>37,141@42,116 "
         "72,83>115,140@107,116 33,169>30,218@32,194 59,158>108,218@99,194 in 150,248"},
        {"TB a b c d ab ac= ad3 bd",
         "115,15 30,93 115,93 94,187 100,30>47,78 115,30>115,78@115,54 138,30>118,172 "
         "47,108>76,172 in 158,202"},
        {"TB a b c ab ac ab",
         "30,15 30,77 115,77 25,30>25,62 54,30>91,62 35,30>35,62 in 145,92"},
        {"TB (a b c) (d e f) ad= ae= bf= ce=",
         "45,47 215,47 130,47 40,167 125,167 210,167 [5,0,255,72] [0,120,250,192] "
         "41,62>38,152@35,96 57,62>116,152@87,96 214,62>210,152@212,96 132,62>127,152@139,96 "
         "in 255,192"},
        {"TB a b c d e ce de ab ad bd3 be bc=",  // no lane over another
         "57,15 57,77 57,155 57,249 57,311 81,170>81,296 57,264>57,296 57,30>57,62 80,30>80,234 "
         "43,92>33,234 33,92>33,296 57,92>57,140@57,116 in 114,326"},
        {"TB (a) b c d b0 ba ca da",
         "75,109 30,15 115,15 200,15 [35,62,115,134] 46,30>51,62 36,30>66,94 107,30>79,94 "
         "176,30>89,94 in 230,134"},
        {"LR (a) b c d b0 ba ca da",
         "132,48 30,15 30,70 30,125 [92,1,172,73] 60,14>92,15 60,24>102,39 60,61>102,48 "
         "60,116>102,57 in 172,140"},
        {"TB a b ab3", "30,15 30,141 30,30>30,126 in 60,156"},
        {"TB a b ab!", "30,15 30,77 none in 60,92"},
        {"TB a aa", "30,15 60,9>60,21 in 74,30"},
        {"TB a aa= aa", "30,15 60,9>60,21@95,15 60,3>60,27 in 130,30"},
        {"TB a aa aa aa aa", "30,15 60,9>60,21 60,7>60,23 60,5>60,25 60,3>60,27 in 122,30"},
        {"TB a b", "30,15 115,15 in 145,30"},
        {"LR a b ab=", "30,15 162,15 60,15>132,15@96,15 in 192,30"},
        {"LR a b c ab= ac=",
         "30,36 162,15 162,70 60,31>132,18@96,22 60,45>132,65@96,60 in 192,85"},
        {"TB (a) b ab", "40,47 40,119 [0,0,80,72] 40,62>40,104 in 80,134"},
        {"TB (a b ab) c c0",
         "40,109 40,171 40,15 [0,62,80,196] 40,124>40,156 40,30>40,62 in 80,196"},
        {"TB (LRa b ab) c c0",
         "40,109 132,109 86,15 [0,62,172,134] 70,109>102,109 86,30>86,62 in 172,134"},
        {"TB (LRa b ab) c ca",
         "40,109 40,171 40,15 [0,62,80,196] 40,124>40,156 40,30>40,94 in 80,196"},
        {"TB (a (b)) ab", "50,47 50,141 [0,0,100,176] [10,94,90,166] 50,62>50,126 in 100,176"},
        {"TB (LRa (b)) ab", "40,79 142,79 [0,0,192,114] [102,32,182,104] 70,79>112,79 in 192,114"},
        {"BT a (b) a0 ba ba", "40,119 40,47 [0,0,80,72] 40,104>40,72 35,62>30,104 45,62>50,104 in 80,134"},
        {"TB (a) a0", "40,47 [0,0,80,72] none in 80,72"},
        {"TB a b* c d ab bc bd",
         "51,15 51,66- 30,117 115,117 51,30>51,62 48,70>36,102 58,70>94,102 in 145,132"},
        {"LR a b* c d ab bc bd",
         "30,29 96,29| 162,15 162,70 60,29>92,29 100,25>132,21 100,35>132,61 in 192,85"},
        {"LR a< b aa= aa= ab= ba= ba= ba", "30,15 162,15 24,27>36,27@30,53 6,18>54,18@30,85 42,6>132,6@96,15 132,12>58,15@96,43 "
         "132,18>57,16@96,71 132,24>59,15 in 192,93"},
        {"TB (a b c) d e bd cd ae be",  // a first, though d is then after e
         "40,47 125,47 210,47 168,119 41,119 [0,0,250,72] 136,62>156,104 198,62>179,104 "
         "40,62>40,104 102,62>63,104 in 250,134"},
        {"LR a b c d e ab bc cd ec eb",  // a first, though e's links cross over so
         "30,15 122,42 214,42 306,42 30,70 60,24>92,33 152,42>184,41 244,42>276,42 60,71>184,51 "
         "60,61>92,51 in 336,85"},
        {"TB a b c d ad bd2 ac",  // a's links in order rather than c before d
         "94,77 30,15 115,139 30,139 73,92>50,124 30,30>30,124 100,92>108,124 in 145,154"},
        {"TB (a b< c) (d e) ab bc= be= cd de",  // b's links in order in a group as well
         "40,47 40,109 40,187 40,307 40,369 [0,0,94,212] [0,260,94,394] 40,62>40,94 "
         "40,124>40,172@40,148 63,112>52,354@83,236 40,202>40,292 40,322>40,354 in 103,394"},
        {"TB (a b< c) d ab bd= bc=",  //   and when one leaves it
         "73,47 73,109 73,187 30,275 [19,0,113,212] 73,62>73,94 49,112>30,260@30,236 "
         "73,124>73,172@73,148 in 113,290"},
        {"TB (a< b<) (c d e) ab= ac= bd= be= ec cd",
         "67,47 67,125 72,307 72,369 72,245 [27,0,121,150] [18,198,126,394] 67,62>67,110@67,86 "
         "90,50>84,292@124,174 52,132>57,354@20,174 68,139>72,230@72,174 72,260>72,292 "
         "72,322>72,354 in 144,394"},
        {"TB a b< c d< e ab ac bc= bd= de= dc= ce",  // c's links don't cross
         "54,15 54,77 75,233 85,155 75,311 54,30>54,62 30,30>51,218 42,86>61,218@33,194 "
         "62,87>81,141@75,116 103,160>98,296@118,272 85,170>78,218@85,194 75,248>75,296 in 138,326"},
        {"TB a b< c d e (f g h) i j k l ab ac bc bd de= ij if kg= jh jg lh lf",  // nor in a's part
         "73,15 73,77 30,139 115,139 115,217 381,192 211,192 296,192 293,15 293,82 208,82 378,82 "
         "[171,145,421,217] 73,30>73,62 49,30>30,124 62,86>40,124 86,85>101,124 "
         "115,154>115,202@115,178 293,30>293,67 317,30>391,177 208,97>210,177@208,121 "
         "293,97>295,177 282,97>222,177 364,97>306,177 378,97>380,177 in 421,232"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a   = t->perm;
        Arena s   = carve(&a, 1<<20);
        Graph g   = grtgraph(&a, cases[i].graph);
        b32   ok  = graphlayout(&a, s, &g);
        Str   got = ok ? grtshow(&a, &g) : Str("no layout");
        expect(t, concat(&a, "graph places: ", cases[i].graph), got, cases[i].want);
        expect(t, concat(&a, "graph rules: ", cases[i].graph), ok ? grcheck(&a, &g) : Str(""), "");
    }
}

// A group that its title makes longer than what is in it, with a loop
// that has a label below: a link out of it goes on to its border before it
// turns, as else it would run over that label.
static void test_graphborder(Test *t)
{
    static struct { i32 from, to, labelw; } const links[] = {
        {2, 5, 0}, {0, 2, 0}, {2, 4, 0},    {0, 1, 0}, {4, 0, 0}, {1, 0, 0},  {2, 3, 0},   {2, 3, 0},
        {4, 5, 0}, {5, 4, 0}, {-1, -1, 150}, {5, 1, 0}, {3, 5, 0}, {-1, 3, 0}, {1, 4, 134},
    };
    Arena      a        = t->perm;
    Arena      s        = carve(&a, 1<<20);
    GraphNode  nodes[6] = {};
    GraphGroup group    = {-1, GD_SAME, 130, 10, 0, 0, 0, 0, 0, 0, {}};
    Graph      g        = {};
    g.dir     = GD_LR;
    g.steps   = 1000000;
    g.nodes   = nodes;
    g.nnodes  = countof(nodes);
    g.groups  = &group;
    g.ngroups = 1;
    g.links   = alloc<GraphLink>(&a, countof(links));
    g.nlinks  = countof(links);
    for (i32 i = 0; i < g.nnodes; i++) {
        nodes[i].w     = 30;
        nodes[i].h     = 30;
        nodes[i].group = i==5 ? 0 : -1;
    }
    for (i32 i = 0; i < g.nlinks; i++) {
        g.links[i].from   = links[i].from;
        g.links[i].to     = links[i].to;
        g.links[i].minlen = 1;
        g.links[i].labelw = links[i].labelw;
        g.links[i].labelh = links[i].labelw ? 32 : 0;
    }
    b32 ok = graphlayout(&a, s, &g);
    expect(t, "graph border", ok ? grcheck(&a, &g) : Str("no layout"), "");
}

// How good layouts are, all together: the less of each the better.
struct GrtSums {
    f64 cross;   // links over one another
    f64 twice;   // pairs of them that cross, and cross back
    f64 back;    // that end no further along the flow than they start
    f64 order;   // pairs of boxes of a rank that aren't in the order given
    f64 twist;   // and of links on from a box that don't leave in theirs
    f64 length;  // of them
    f64 turns;   // of their ways, 1 for a right angle
    f64 bent;    // how much is missing for their ends to be straight
    f64 heads;   //   and not to be over one another
    f64 titles;  // links that run through a group's title
    f64 area;
    f64 over;    // how much wider than they were to be
    f64 steps;
};

static f64 grtside(ChartPt a, ChartPt b, ChartPt p)  // of the line a to b
{
    return (f64)(b.x - a.x)*(p.y - a.y) - (f64)(b.y - a.y)*(p.x - a.x);
}

static f64 grtalong(Graph *g, i32 end)  // how far along the flow it is
{
    GrcBox b = grcbox(g, end);
    return grflow(g->dir, (b.x0 + b.x1)/2, (b.y0 + b.y1)/2).y;
}

static b32 grtonward(Graph *g, GraphLink *l)  // it leads further along it
{
    return l->npts && grtalong(g, l->to)>grtalong(g, l->from);
}

static i32 grtmeet(GraphLink *l, GraphLink *o)  // how often they cross
{
    i32 r = 0;
    for (i32 k = 1; k < l->npts; k++) {
        ChartPt a = l->pts[k-1];
        ChartPt b = l->pts[k];
        for (i32 n = 1; n < o->npts; n++) {
            ChartPt p = o->pts[n-1];
            ChartPt q = o->pts[n];
            r += grtside(a, b, p)*grtside(a, b, q)<0 && grtside(p, q, a)*grtside(p, q, b)<0;
        }
    }
    return r;
}

static void grtsum(GrtSums *r, Graph *g)
{
    b32 flat = g->dir==GD_LR || g->dir==GD_RL;
    b32 own  = 0;  // a group runs another way
    for (i32 i = 0; i < g->ngroups; i++) {
        own |= g->groups[i].dir != GD_SAME;
    }
    for (i32 i = 0; i<g->nlinks && !own; i++) {
        GraphLink *l = g->links + i;
        r->back += l->npts && l->from!=l->to && !grtonward(g, l);
        for (i32 k = 0; k<i && grtonward(g, l); k++) {
            GraphLink *o = g->links + k;
            if (o->from==l->from && grtonward(g, o)) {
                f64 x = grflow(g->dir, l->pts[0].x, l->pts[0].y).x;
                r->twist += x < grflow(g->dir, o->pts[0].x, o->pts[0].y).x;
            }
        }
    }
    for (i32 i = 0; i < g->nnodes; i++) {
        for (i32 k = 0; k < i; k++) {
            GraphNode *a = g->nodes + k;
            GraphNode *b = g->nodes + i;
            b32 off = flat ? a->x==b->x && a->y>b->y : a->y==b->y && a->x>b->x;
            r->order += a->group==b->group && off;
        }
    }
    r->area += (f64)g->w * g->h;
    r->over += g->maxw ? grmax((flat ? g->h : g->w) - g->maxw, 0) : 0;
    for (i32 i = 0; i < g->ngroups; i++) {
        GraphGroup *p = g->groups + i;
        GrcBox      b = {(f32)p->titlex, (f32)p->titley, (f32)(p->titlex + p->titlew), (f32)(p->titley + p->titleh)};
        for (i32 k = 0; k<g->nlinks && p->titlew; k++) {
            r->titles += g->links[k].npts && grcthrough(g->links + k, b, 0);
        }
    }
    for (i32 i = 0; i < g->nlinks; i++) {
        GraphLink *l      = g->links + i;
        f64        far[2] = {};  // how long its first line is, and its last
        for (i32 k = 1; k < l->npts; k++) {
            ChartPt a = l->pts[k-1];
            ChartPt b = l->pts[k];
            ChartPt c = l->pts[k+1<l->npts ? k+1 : k];
            f64     d = pdflen(b.x - a.x, b.y - a.y);
            f64     e = pdflen(c.x - b.x, c.y - b.y);
            r->length += d;
            r->turns  += d*e>0 ? 1 - ((b.x - a.x)*(c.x - b.x) + (b.y - a.y)*(c.y - b.y))/(d*e) : 0;
            far[0] = k==1 ? d : far[0];
            far[1] = d;
        }
        for (i32 k = 0; k < i; k++) {
            i32 n = grtmeet(l, g->links + k);
            r->cross += n;
            r->twice += n > 1;
        }
        for (i32 k = 0; k<2 && l->npts; k++) {
            ChartPt p    = l->pts[k ? l->npts-1 : 0];
            i32     end  = k ? l->to : l->from;
            i32     room = k ? l->room1 : l->room0;
            i32     wide = k ? l->wide1 : l->wide0;
            r->bent += far[k]<room ? room - far[k] : 0;
            for (i32 j = 0; j < 2*i+k; j++) {
                GraphLink *o    = g->links + j/2;
                i32        w    = j&1 ? o->wide1 : o->wide0;
                ChartPt    q    = o->npts ? o->pts[j&1 ? o->npts-1 : 0] : ChartPt{};
                f64        miss = (wide + w)/2 - pdflen(p.x - q.x, p.y - q.y);
                b32        both = o->npts && wide && w && (j&1 ? o->to : o->from)==end;
                r->heads += both && miss>0 ? miss : 0;
            }
        }
    }
}

static void test_graphrules(Test *t)
{
    GrtSums r = {};
    for (u64 seed = 0; seed < 600; seed++) {
        Arena a   = t->perm;
        Arena s   = carve(&a, 1<<23);
        Graph g   = grcrandom(&a, seed);
        Graph h   = grcrandom(&a, seed);
        b32   ok  = graphlayout(&a, s, &g) && graphlayout(&a, s, &h);
        Str   bad = ok ? grcheck(&a, &g) : Str("no layout");
        bad = bad.len || grtshow(&a, &g)==grtshow(&a, &h) ? bad : Str("not the same twice");
        for (i32 i = 0; i<g.nlinks && !bad.len; i++) {
            iz n = g.links[i].npts*(iz)sizeof(ChartPt);
            bad = n && __builtin_memcmp(g.links[i].pts, h.links[i].pts, (uz)n) ? Str("links differ") : bad;
        }
        if (!expect(t, concat(&a, "graph random ", istr(&a, (i64)seed)), bad, "")) {
            return;
        }
        grtsum(&r, &g);
        r.steps += (f64)(4000000 - g.steps);
    }

    // No worse than it was, but for a little: less where it is better
    struct { Str name; f64 is, was; } const sums[] = {
        {"crossings",         r.cross,        973},
        {"crossed twice",     r.twice,        14},
        {"links back",        r.back,         445},
        {"out of order",      r.order,        443},
        {"links twisted",     r.twist,        477},
        {"links' length",     r.length/1000,  2680},
        {"links' turns",      r.turns,        1763},
        {"links' ends bent",  r.bent,         1297},
        {"links' heads",      r.heads/10,     3238},
        {"titles crossed",    r.titles,       294},
        {"area",              r.area/100000,  2888},
        {"width over",        r.over/10,      1981},
        {"steps",             r.steps/10000,  4351},
    };
    for (iz i = 0; i < countof(sums); i++) {
        Arena a  = t->perm;
        b32   ok = sums[i].is < sums[i].was*1.01;
        expect(t, concat(&a, "graph sum of ", sums[i].name), ok ? Str("") : istr(&a, (i64)sums[i].is), "");
    }
}

// Two groups of a few boxes, with links from those of one to those of the
// other, with labels or without, or the same boxes without the groups.
static Graph grttwo(Arena *a, u64 seed, b32 plain, b32 labels)
{
    GrcGen gen = {seed*0x9e3779b97f4a7c15u + 7};
    i32    n   = 2 + grcpick(&gen, 4);
    i32    m   = 2 + grcpick(&gen, 4);
    Graph  g   = {};
    g.dir     = GD_TB;
    g.steps   = 4000000;
    g.nnodes  = n + m;
    g.ngroups = plain ? 0 : 2;
    g.nodes   = alloc<GraphNode>(a, g.nnodes);
    g.groups  = alloc<GraphGroup>(a, 2);
    g.links   = alloc<GraphLink>(a, 2*n);
    g.groups[0].parent = g.groups[0].dir = -1;
    g.groups[1].parent = g.groups[1].dir = -1;
    for (i32 i = 0; i < g.nnodes; i++) {
        g.nodes[i].w     = 60;
        g.nodes[i].h     = 30;
        g.nodes[i].group = plain ? -1 : i>=n;
    }
    for (i32 i = 0; i < n; i++) {
        i32 first = -1;
        for (i32 k = 1 + grcpick(&gen, 2); k > 0; k--) {
            i32 to = n + grcpick(&gen, m);
            if (to != first) {
                GraphLink *l = g.links + g.nlinks++;
                l->from   = i;
                l->to     = to;
                l->minlen = 1;
                l->labelw = labels ? 40 : 0;
                l->labelh = labels ? 16 : 0;
                l->room1  = 12;
                l->wide1  = 10;
            }
            first = to;
        }
    }
    return g;
}

// Borders between boxes are no reason for their links to cross: there are
// few more crossings than without.
static void test_graphgroups(Test *t)
{
    for (i32 labels = 0; labels < 2; labels++) {
        GrtSums r[2] = {};
        for (i32 i = 0; i < 2*400; i++) {
            Arena a = t->perm;
            Arena s = carve(&a, 1<<23);
            Graph g = grttwo(&a, (u64)i/2, i&1, labels);
            if (graphlayout(&a, s, &g)) {
                grtsum(r+(i&1), &g);
            }
        }
        Arena a   = t->perm;
        b32   ok  = r[1].cross>40 && r[0].cross<=1.1*r[1].cross;
        Str   got = concat(&a, istr(&a, (i64)r[0].cross), concat(&a, " for ", istr(&a, (i64)r[1].cross)));
        expect(t, labels ? Str("graph groups' crossings, labels") : "graph groups' crossings",
               ok ? Str("") : got, "");
    }
}

// Boxes with links from any to any after it, in groups one in the other.
static Graph grttangle(Arena *a, i32 nodes, i32 links, i32 groups)
{
    GrcGen gen = {1};
    Graph  g   = {};
    g.dir     = GD_TB;
    g.nnodes  = nodes;
    g.ngroups = groups;
    g.nlinks  = links;
    g.nodes   = alloc<GraphNode>(a, nodes);
    g.groups  = alloc<GraphGroup>(a, groups);
    g.links   = alloc<GraphLink>(a, links);
    for (i32 i = 0; i < groups; i++) {
        g.groups[i].parent = i - 1;
        g.groups[i].dir    = GD_SAME;
    }
    for (i32 i = 0; i < nodes; i++) {
        g.nodes[i].w     = 60;
        g.nodes[i].h     = 30;
        g.nodes[i].group = groups ? i*groups/nodes : -1;
    }
    for (i32 i = 0; i < links; i++) {
        GraphLink *l = g.links + i;
        l->from   = grcpick(&gen, nodes-1);
        l->to     = l->from + 1 + grcpick(&gen, nodes-1-l->from);
        l->minlen = 1;
        l->room1  = 12;
        l->wide1  = 10;
    }
    return g;
}

// Looking for a better order leaves enough steps for the rest: what would
// take several times as many as there are is drawn as well as it can be.
static void test_graphtangles(Test *t)
{
    static struct { i32 nodes, links, groups; i64 few, most; } const cases[] = {
        {60, 400, 0,  500000, 6000000},
        {70, 300, 7, 3900000, 5500000},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a    = t->perm;
        Arena s    = carve(&a, 1<<25);
        Graph g    = grttangle(&a, cases[i].nodes, cases[i].links, cases[i].groups);
        i64   all  = 12000000;
        g.steps = all;
        b32 ok   = graphlayout(&a, s, &g);
        i64 took = all - g.steps;
        expect(t, "graph tangle's steps", ok && took<cases[i].most ? Str("") : istr(&a, took), "");
        g.steps = cases[i].few;
        b32 few = graphlayout(&a, s, &g);
        expect(t, "graph tangle, few steps", few ? grcheck(&a, &g) : Str("no layout"), "");
    }
}

// No layout, rather than an exit or a crash, however much is missing.
static void test_graphlimits(Test *t)
{
    Arena a    = t->perm;
    Graph g    = grcrandom(&a, 25);  // a large one
    Arena s    = carve(&a, 1<<22);
    i64   all  = g.steps;
    b32   ok   = graphlayout(&a, s, &g);
    i64   took = all - g.steps;
    expect(t, "graph limits", istr(&a, ok), "1");
    i32 fails  = 0;  // each with no steps left
    i32 worked = 0;
    i64 over   = 0;
    for (i32 i = 0; i < 100; i++) {  // few are enough, for one that isn't as good
        Arena p = a;
        g.steps = took*i/100;
        b32 r = graphlayout(&p, s, &g);
        expect(t, "graph few steps", r ? grcheck(&p, &g) : Str{}, "");
        over    = g.steps<over ? g.steps : over;
        fails  += !r && g.steps<0;
        worked += r;
    }
    expect(t, "graph out of steps", istr(&a, fails>5 && worked>5 && fails+worked==100), "1");
    expect(t, "graph stops in time", -over<took/50 ? Str("") : istr(&a, -over), "");
    worked = 0;
    fails  = 0;
    for (iz room = 0; room < 1<<21; room += room/8 + 8) {
        Arena p   = a;
        Arena few = carve(&p, room);
        g.steps = all;
        b32 r = graphlayout(&p, few, &g);
        fails  += !r;
        worked += r;
        p = a;
        g.steps = all;
        Arena points = carve(&p, room/64);
        graphlayout(&points, s, &g);
    }
    expect(t, "graph out of memory", istr(&a, fails>40 && worked>0), "1");

    // The largest and smallest of all sizes, and links longer than any is
    for (i32 v = 0; v <= GR_SIZEMAX; v += GR_SIZEMAX) {
        Arena p = a;
        Graph h = grtgraph(&p, "LR a (b (c d*) bc=) ab aa= a0 b1");
        for (i32 i = 0; i < h.nnodes; i++) {
            h.nodes[i].w = h.nodes[i].h = v ? v : 8;
        }
        for (i32 i = 0; i < h.ngroups; i++) {
            h.groups[i].titlew = h.groups[i].titleh = v;
        }
        for (i32 i = 0; i < h.nlinks; i++) {
            GraphLink *l = h.links + i;
            l->minlen = l->labelw = l->labelh = l->room0 = l->room1 = l->wide0 = l->wide1 = v;
        }
        b32 r = graphlayout(&p, s, &h);
        expect(t, "graph sizes", r ? grcheck(&p, &h) : Str("no layout"), "");
    }
    Graph near = grtgraph(&a, "TB a b ab");
    Graph far  = grtgraph(&a, "TB a b ab");
    near.links[0].minlen = GR_LENMAX;
    far.links[0].minlen  = 1000000;
    b32 both = graphlayout(&a, s, &near) && graphlayout(&a, s, &far);
    expect(t, "graph longest link", both ? grtshow(&a, &far) : Str("no layout"), grtshow(&a, &near));
}
