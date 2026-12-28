// Diagram tests: Mermaid read as text, each reason it isn't drawn for,
// scenes as printscene prints them, and what holds of every scene
// (diagramcheck.cpp) on random diagrams.

static void dgshowtint(Buf *b, DgTint t)
{
    if (t.ok) {
        putbyte(b, ' ');
        chartshowrgb(b, t.rgb);
    }
}

static void dgshowtext(Buf *b, Str s)
{
    print(b, " \"");
    for (iz i = 0; i < s.len; i++) {
        print(b, s[i]=='\n' ? Str("|") : span(s.data+i, s.data+i+1));
    }
    putbyte(b, '"');
}

static void dgshowlook(Buf *b, BoxLook l)
{
    dgshowtint(b, l.tint);
    print(b, l.heavy ? Str(" heavy") : Str(""));
    print(b, l.dashed ? Str(" dashed") : Str(""));
}

static void dgshowend(Buf *b, i32 end)  // of a link: a box, or ~ a group
{
    print(b, end<0 ? Str("~") : Str(""));
    print(b, (i64)(end<0 ? ~end : end));
}

// Boxes and links as text: the way they go; a line to a group (its title,
// the one it is in, its own way), a box (its label in the brackets of its
// shape, the group it is in) and a link, as "0 --> 1" with its heads < x o
// and > x o, and so on, a text at an end beside that. Then how each is to
// look. A table's rows follow it, with - for a line above one, / for a
// slanted one and _ for an underlined one; a note is what it is right of.
static void dgshowboxes(Buf *b, Diagram *d)
{
    static Str const dirs[]     = {"TB", "BT", "LR", "RL"};
    static Str const brackets[] = {
        "[", "]", "(", ")", "([", "])", "[[", "]]", "[(", ")]", "((", "))", "(((", ")))",
        "{", "}", "{{", "}}", "[/", "/]", "[\\", "\\]", "[/", "\\]", "[\\", "/]", ">", "]",
        "text ", "", "table ", "", "note ", "", "bar ", "", "dot ", "", "stop ", "",
    };
    static Str const lines[] = {"--", "==", "-.-", "~~~"};
    static Str const tails[] = {"", "<", "x", "o", "<<", "<|", "<>", "()", "*", "||", "|o", "}|", "}o", "}"};
    static Str const heads[] = {"", ">", "x", "o", ">>", "|>", "<>", "()", "*", "||", "o|", "|{", "o{", "{"};
    print(b, dirs[d->dir]);
    putbyte(b, '\n');
    for (i32 i = 0; i < d->ngroups; i++) {
        BoxGroup *g = d->groups + i;
        print(b, "group ");
        print(b, (i64)i);
        dgshowtext(b, g->label);
        if (g->parent >= 0) {
            print(b, " in ");
            print(b, (i64)g->parent);
        }
        if (g->dir != GD_SAME) {
            putbyte(b, ' ');
            print(b, dirs[g->dir]);
        }
        dgshowlook(b, g->look);
        putbyte(b, '\n');
    }
    for (i32 i = 0; i < d->nnodes; i++) {
        BoxNode *n = d->nodes + i;
        print(b, (i64)i);
        putbyte(b, ' ');
        print(b, brackets[2*n->shape]);
        for (iz k = 0; k < n->label.len; k++) {
            putbyte(b, n->label[k]=='\n' ? '|' : n->label[k]);
        }
        print(b, brackets[2*n->shape+1]);
        if (n->above.len) {
            print(b, " above");
            dgshowtext(b, n->above);
        }
        if (n->group >= 0) {
            print(b, " in ");
            print(b, (i64)n->group);
        }
        dgshowlook(b, n->look);
        putbyte(b, '\n');
        for (i32 j = 0; j < n->nrows; j++) {
            BoxRow *r    = n->rows + j;
            i32     last = 0;
            for (i32 k = 0; k < BX_CELLS; k++) {
                last = r->cell[k].len ? k : last;
            }
            print(b, r->rule ? Str("  -") : Str("   "));
            print(b, r->slant ? Str("/") : Str(""));
            print(b, r->under ? Str("_") : Str(""));
            for (i32 k = 0; k <= last; k++) {
                print(b, k ? Str(" | ") : Str(" "));
                print(b, r->cell[k]);
            }
            putbyte(b, '\n');
        }
    }
    for (i32 i = 0; i < d->nlinks; i++) {
        BoxLink *l = d->links + i;
        dgshowend(b, l->from);
        if (l->text0.len) {
            dgshowtext(b, l->text0);
        }
        putbyte(b, ' ');
        print(b, tails[l->head0]);
        print(b, lines[l->line]);
        print(b, heads[l->head1]);
        if (l->minlen > 1) {
            putbyte(b, '*');
            print(b, (i64)l->minlen);
        }
        if (l->text1.len) {
            dgshowtext(b, l->text1);
        }
        putbyte(b, ' ');
        dgshowend(b, l->to);
        if (l->label.len) {
            dgshowtext(b, l->label);
        }
        putbyte(b, '\n');
    }
    for (i32 i = 0; i < d->nnotes; i++) {
        print(b, d->notes[i].left ? Str("note left of ") : Str("note right of "));
        dgshowend(b, d->notes[i].on);
        dgshowtext(b, d->notes[i].label);
        putbyte(b, '\n');
    }
}

// A mindmap as text: a line to a topic, two blanks deeper than the one it
// is under, in the brackets of its shape.
static void dgshowmind(Buf *b, Diagram *d)
{
    static Str const brackets[] = {"[", "]", "(", ")", "([", "])", "((", "))", "{{", "}}", "", ""};
    for (i32 i = 0; i < d->nmind; i++) {
        MindNode *n = d->mind + i;
        i32       k = n->shape==BXS_RECT ? 0 : n->shape==BXS_ROUND ? 1 : n->shape==BXS_STADIUM ? 2 :
                      n->shape==BXS_CIRCLE ? 3 : n->shape==BXS_HEXAGON ? 4 : 5;
        for (i32 j = 0; j < n->depth; j++) {
            print(b, "  ");
        }
        print(b, brackets[2*k]);
        for (iz j = 0; j < n->label.len; j++) {
            print(b, n->label[j]=='\n' ? Str("|") : span(n->label.data+j, n->label.data+j+1));
        }
        print(b, brackets[2*k+1]);
        putbyte(b, '\n');
    }
}

// A Sankey diagram as text: how its ribbons are colored, if not from the one
// node's color to the other's, a line to a node (its name, its column, what
// is shown under it, its color), and one to a flow.
static void dgshowsankey(Buf *b, Sankey *s)
{
    if (s->color != SKC_BLEND) {
        print(b, s->color==SKC_FROM ? Str("color from") :
                 s->color==SKC_TO   ? Str("color to")   : Str("color"));
        dgshowtint(b, s->tint);
        putbyte(b, '\n');
    }
    for (i32 i = 0; i < s->nnodes; i++) {
        SankeyNode *n = s->nodes + i;
        print(b, "node");
        dgshowtext(b, n->label);
        putbyte(b, ' ');
        print(b, (i64)n->col);
        if (n->value.data) {
            dgshowtext(b, n->value);
        }
        dgshowtint(b, n->tint);
        print(b, n->gray ? Str(" gray") : Str(""));
        putbyte(b, '\n');
    }
    for (i32 i = 0; i < s->nflows; i++) {
        SankeyFlow *f = s->flows + i;
        print(b, "flow");
        dgshowtext(b, s->nodes[f->from].label);
        print(b, " >");
        dgshowtext(b, s->nodes[f->to].label);
        putbyte(b, ' ');
        printjsonnum(b, f->v);
        putbyte(b, '\n');
    }
}

// A git graph as text: the way it goes, and what else is said of it; then as
// they are made a line to a branch (the commit it begins at, its color, its
// order, and "over" if nothing follows its merge) and one to a commit (its
// number, its branch, the numbers of those before it, what it is, its id, its
// message, its tags, its type).
static void dgshowgit(Buf *b, GitGraph *g)
{
    static Str const kinds[] = {"", " merge", " pick"};         // GGC_*
    static Str const types[] = {"", " reverse", " highlight"};  // GGL_*
    print(b, g->dir==GD_LR ? Str("LR") : g->dir==GD_TB ? Str("TB") : Str("BT"));
    print(b, g->apart ? Str(" apart") : Str(""));
    print(b, g->parallel ? Str(" parallel") : Str(""));
    print(b, g->names ? Str("") : Str(" no names"));
    print(b, g->labels ? Str("\n") : Str(" no labels\n"));
    for (i32 n = 0, i = 0; n<g->nbranches || i<g->ncommits;) {
        GgBranch *a = g->branches + n;
        GgCommit *c = g->commits + i;
        if (n<g->nbranches && a->row==n+i) {
            print(b, "branch");
            dgshowtext(b, a->name);
            if (a->base >= 0) {
                print(b, " <");
                print(b, (i64)a->base);
            }
            print(b, " color ");
            print(b, (i64)a->color);
            if (a->order != 0) {
                print(b, " order ");
                printjsonnum(b, a->order);
            }
            print(b, a->over ? Str(" over") : Str(""));
            n++;
        } else if (i<g->ncommits && c->row==n+i) {
            print(b, (i64)i);
            dgshowtext(b, g->branches[c->branch].name);
            for (i32 k = 0; k < 2; k++) {
                i32 up = k ? c->other : c->parent;
                if (up >= 0) {
                    print(b, " <");
                    print(b, (i64)up);
                }
            }
            print(b, kinds[c->kind]);
            dgshowtext(b, c->id);
            if (c->label.len) {
                print(b, " -");
                dgshowtext(b, c->label);
            }
            for (i32 t = 0; t < c->ntags; t++) {
                print(b, " tag");
                dgshowtext(b, g->tags[c->tag + t]);
            }
            print(b, types[c->type]);
            i++;
        } else {
            print(b, "rows are wrong\n");
            return;
        }
        putbyte(b, '\n');
    }
}

static void dgshowtime(Buf *b, i64 ms)
{
    Str fmt = ms%GT_DAY==0 ? Str(" %Y-%m-%d") : ms%60000==0 ? Str(" %Y-%m-%dT%H:%M") :
              ms%1000==0 ? Str(" %Y-%m-%dT%H:%M:%S") : Str(" %Y-%m-%dT%H:%M:%S.%L");
    chartfmttime(b, fmt, (f64)ms);
}

// A name in a chart as text: its characters that draw nothing are each a ~
// and which they are.
static Str dgshowname(Arena *a, Str name)
{
    Buf t(a, 2*name.len + 1);
    for (iz i = 0; i < name.len;) {
        iz  at   = i;
        i32 cp   = utf8decode(name, &i);
        b32 none = cp>=0x2060 && cp<=0x2064;
        print(&t, none ? Str("~") : span(name.data+at, name.data+i));
        if (none) {
            print(&t, (i64)cp - 0x2060);
        }
    }
    return finish(&t);
}

// An XY chart as text, from its spec: "lying" if its bars do; a line to an
// axis, with its title, its categories or its range, and what else is said of
// that; and one to a series, with its name, if a legend has it, its color, if
// it has its own, and each value after where it is.
static void dgshowxy(Buf *b, Arena scratch, Json *j)
{
    Json *enc     = jsonget(j, "encoding");
    b32   lies    = jsonstr(jsonget(jsonget(enc, "x"), "field")) == "Value";
    Json *axes[2] = {jsonget(enc, lies ? Str("y") : Str("x")), jsonget(enc, lies ? Str("x") : Str("y"))};
    b32   bands   = jsonstr(jsonget(axes[0], "field")) == "Category";
    print(b, lies ? Str("lying\n") : Str(""));
    for (i32 k = 0; k < 2; k++) {
        Json *scale  = jsonget(axes[k], "scale");
        Json *domain = jsonget(scale, "domain");
        b32   down   = jsonbool(jsonget(scale, "reverse"), 0);
        print(b, k ? Str("y") : Str("x"));
        dgshowtext(b, jsonstr(jsonget(axes[k], "title")));
        for (Json *e = domain->child; e && !k && bands; e = e->next) {
            dgshowtext(b, dgshowname(&scratch, jsonstr(e)));
        }
        if (domain->len && (k || !bands)) {
            print(b, " ");
            printjsonnum(b, chartf64(jsonat(domain, down), 0));
            print(b, " to ");
            printjsonnum(b, chartf64(jsonat(domain, !down), 0));
        }
        print(b, domain->len && jsonbool(jsonget(scale, "nice"), 0) ? Str(" or so") : Str(""));
        print(b, jsonbool(jsonget(scale, "zero"), 1) ? Str("") : Str(" anywhere"));
        print(b, jsonget(jsonget(axes[k], "axis"), "tickMinStep")->type==JSON_MISSING ? Str("") : Str(" whole"));
        Str format = jsonstr(jsonget(axes[k], "format"));
        print(b, jsonstr(jsonget(jsonget(axes[k], "axis"), "format"))=="d" ? Str(" years") : Str(""));
        print(b, format.len && format!=".0~f" ? concat(&scratch, " as ", format) : Str(""));
        print(b, "\n");
    }
    Json *legend = jsonget(enc, "color");
    for (Json *l = jsonget(j, "layer")->child; l; l = l->next) {
        Json *mark  = jsonget(l, "mark");
        Json *own   = jsonget(l, "encoding");
        Json *color = legend->type==JSON_MISSING ? jsonget(own, "color") : legend;
        Json *rows  = jsonget(jsonget(l, "data"), "values")->child;
        Json *scale = jsonget(color, "scale");
        Str   name  = legend->type==JSON_MISSING ? jsonstr(jsonget(color, "datum")) : jsonstr(jsonget(rows, "Series"));
        i32   which = 0;
        for (Json *e = jsonget(scale, "domain")->child; e && !(jsonstr(e)==name); e = e->next, which++) {}
        print(b, jsonstr(jsonget(mark, "type")));
        print(b, jsonget(own, lies ? Str("yOffset") : Str("xOffset"))->type==JSON_MISSING ? Str("") : Str(" beside"));
        if (legend->type != JSON_MISSING) {
            dgshowtext(b, dgshowname(&scratch, name));
        }
        Str rgb = jsonstr(jsonat(jsonget(scale, "range"), which));
        rgb = rgb.len ? rgb : jsonstr(jsonget(mark, "color"));
        print(b, rgb.len ? Str(" ") : Str(""));
        print(b, rgb);
        for (Json *r = rows; r; r = r->next) {
            putbyte(b, ' ');
            if (bands) {
                print(b, dgshowname(&scratch, jsonstr(jsonget(r, "Category"))));
            } else {
                printjsonnum(b, chartf64(jsonget(r, "x"), -1));
            }
            putbyte(b, '=');
            if (jsonget(r, "Value")->type == JSON_NULL) {
                print(b, "none");
            } else {
                printjsonnum(b, chartf64(jsonget(r, "Value"), -1));
            }
        }
        putbyte(b, '\n');
    }
}

// A pie or a Gantt chart as text, from its spec: a line to a slice (its
// name, its value and its share), or to a task (its name, its section, when
// it begins and ends, its state, "stone" or "vert") and to days off; before
// those the formats of the axis and the readouts, if they have one. Or as
// dgshowxy has it.
static void dgshowplot(Buf *b, Arena scratch, Str spec)
{
    Json *j    = jsonparse(&scratch, spec).root;
    Json *xy   = jsonget(j, "encoding");
    if (jsonstr(jsonget(jsonget(xy, "x"), "field"))=="Value" || jsonstr(jsonget(jsonget(xy, "y"), "field"))=="Value") {
        dgshowxy(b, scratch, j);
        return;
    }
    Json *rows = jsonget(jsonget(j, "data"), "values");
    Json *layer = jsonget(j, "layer")->child;
    Json *x     = jsonget(jsonget(layer, "encoding"), "x");
    Str   fmts[2] = {jsonstr(jsonget(jsonget(x, "axis"), "format")), jsonstr(jsonget(x, "format"))};
    for (i32 i = 0; i < 2; i++) {
        if (fmts[i].len) {
            print(b, i ? Str("readout") : Str("axis"));
            dgshowtext(b, fmts[i]);
            putbyte(b, '\n');
        }
    }
    for (Json *r = rows->child; r; r = r->next) {
        b32 task = jsonget(r, "Task")->type != JSON_MISSING;
        Str name = jsonstr(jsonget(r, task ? Str("Task") : Str("Slice")));
        print(b, task ? Str("task") : Str("slice"));
        dgshowtext(b, dgshowname(&scratch, name));
        if (!task) {
            putbyte(b, ' ');
            printjsonnum(b, chartf64(jsonget(r, "Value"), -1));
            putbyte(b, ' ');
            print(b, jsonstr(jsonget(r, "Share")));
            putbyte(b, '\n');
            continue;
        }
        i64 how = jsonint(jsonget(r, "how"), 0);
        Str in  = jsonstr(jsonget(r, "Section"));
        if (in.data) {
            print(b, " in");
            dgshowtext(b, in);
        }
        dgshowtime(b, jsonint(jsonget(r, "Start"), 0));
        if (!(how & GTK_STONE)) {
            dgshowtime(b, jsonint(jsonget(r, "End"), 0));
        }
        print(b, jsonstr(jsonget(r, "State")).len ? Str(" ") : Str(""));
        print(b, jsonstr(jsonget(r, "State")));
        print(b, how&GTK_VERT ? Str(" vert\n") : how&GTK_STONE ? Str(" stone\n") : Str("\n"));
    }
    for (Json *r = jsonget(jsonget(layer, "data"), "values")->child; r; r = r->next) {
        print(b, "off");
        dgshowtime(b, jsonint(jsonget(r, "from"), 0));
        dgshowtime(b, jsonint(jsonget(r, "to"), 0));
        putbyte(b, '\n');
    }
}

// A diagram as text: its title, a line to a participant ("part" or
// "actor", its label), a box (its first and last participants, title,
// color) and an event; a message as "0 --> 1", its heads < > ( ) x, then
// + or -, its number, new, and x for each end destroyed. Lines of a
// label part at |. Or as dgshowboxes, dgshowmind, dgshowsankey, dgshowgit or
// dgshowplot has it.
static Str dgshow(Arena *a, Diagram *d)
{
    static Str const blocks[] = {"rect", "loop", "alt", "opt", "par", "critical", "break"};
    static Str const tails[]  = {"", "<", "(", "x"};
    static Str const heads[]  = {"", ">", ")", "x"};
    static Str const sides[]  = {"over", "left", "right"};
    Buf b(a, 256);
    if (d->title.len) {
        print(&b, "title");
        dgshowtext(&b, d->title);
        putbyte(&b, '\n');
    }
    if (d->nnodes) {
        dgshowboxes(&b, d);
    }
    dgshowmind(&b, d);
    if (d->sankey) {
        dgshowsankey(&b, d->sankey);
    }
    if (d->git) {
        dgshowgit(&b, d->git);
    }
    if (d->spec.len) {
        Arena s = carve(a, 1<<20);
        dgshowplot(&b, s, d->spec);
    }
    for (i32 i = 0; i < d->nparts; i++) {
        print(&b, d->parts[i].actor ? Str("actor") : Str("part"));
        dgshowtext(&b, d->parts[i].label);
        putbyte(&b, '\n');
    }
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox *x = d->boxes + i;
        print(&b, "box ");
        print(&b, (i64)x->first);
        putbyte(&b, '-');
        print(&b, (i64)x->last);
        dgshowtext(&b, x->title);
        dgshowtint(&b, x->tint);
        putbyte(&b, '\n');
    }
    for (i32 i = 0; i < d->nevents; i++) {
        SeqEvent *e = d->events + i;
        switch (e->kind) {
        case SQ_MSG:
            print(&b, (i64)e->a);
            putbyte(&b, ' ');
            print(&b, tails[e->head0]);
            print(&b, e->dotted ? Str("--") : Str("-"));
            print(&b, heads[e->head1]);
            putbyte(&b, ' ');
            print(&b, (i64)e->b);
            if (e->sign) {
                putbyte(&b, ' ');
                putbyte(&b, (u8)e->sign);
            }
            if (e->num >= 0) {
                u8 tmp[24];
                print(&b, " #");
                print(&b, seqnumtext(e->num, tmp));
            }
            print(&b, e->created ? Str(" new") : Str(""));
            print(&b, e->gone0 ? Str(" x0") : Str(""));
            print(&b, e->gone1 ? Str(" x1") : Str(""));
            dgshowtext(&b, e->text);
            break;
        case SQ_NOTE:
            print(&b, sides[e->side]);
            putbyte(&b, ' ');
            print(&b, (i64)e->a);
            if (e->a != e->b) {
                putbyte(&b, '-');
                print(&b, (i64)e->b);
            }
            dgshowtext(&b, e->text);
            break;
        case SQ_OPEN:
            print(&b, blocks[e->block]);
            if (e->block == SQB_RECT) {
                dgshowtint(&b, e->tint);
            }
            if (e->block!=SQB_RECT || e->text.len) {
                dgshowtext(&b, e->text);
            }
            break;
        case SQ_ELSE:
            print(&b, "else ");
            print(&b, blocks[d->events[e->open].block]);
            dgshowtext(&b, e->text);
            break;
        case SQ_END:
            print(&b, "end ");
            print(&b, blocks[d->events[e->open].block]);
            break;
        case SQ_ON:
        case SQ_OFF:
            print(&b, e->kind==SQ_ON ? Str("on ") : Str("off "));
            print(&b, (i64)e->a);
            break;
        }
        putbyte(&b, '\n');
    }
    return finish(&b);
}

// Source parsed and shown, or "why: " and the reason.
static Str dgparsed(Arena *a, Str src)
{
    Arena    s   = carve(a, 1<<20);
    Str      why = {};
    byte    *beg = a->beg;
    Diagram *d   = diagramparse(a, s, src, &why);
    if (!d) {
        b32 kept = a->beg-beg <= CHART_WHYMAX;
        return concat(a, kept ? Str("why: ") : Str("perm grew, why: "), why);
    }
    return dgshow(a, d);
}

static Str dgnamed(Arena *a, Str src)  // the accessible name
{
    Arena    s   = carve(a, 1<<20);
    Str      why = {};
    Diagram *d   = diagramparse(a, s, src, &why);
    return d ? d->name : why;
}

static Str dgscenestr(Arena *a, Arena s, Str src, f32 width, f32 unit = 1)
{
    Str          why = {};
    ChartMeasure m   = chartfixed();
    Diagram     *d   = diagramparse(a, s, src, &why);
    ChartScene   r   = {};
    r.why = why;
    r = !d ? r : d->spec.len ? dgplotscene(a, s, d, width, unit, &m) : diagramscene(a, s, d, width, unit, &m);
    Buf b(a, 1<<12);
    printscene(&b, &r);
    return finish(&b);
}

static Str dgscenestr(Arena *a, Str src, f32 width, f32 unit = 1)
{
    Arena s = carve(a, 1<<22);
    return dgscenestr(a, s, src, width, unit);
}

static void test_diagramparse(Test *t)
{
    #define SEQ "sequenceDiagram\n"
    static struct { Str name, src, want; } const cases[] = {
        {"messages", SEQ "Alice->>Bob: Hello\nBob-->>Alice: Hi",
         "part \"Alice\"\npart \"Bob\"\n0 -> 1 \"Hello\"\n1 --> 0 \"Hi\"\n"},
        {"arrows", SEQ "A->B:1\nA-->B:2\nA->>B:3\nA-->>B:4\nA<<->>B:5\nA<<-->>B:6\n"
                       "A-xB:7\nA--xB:8\nA-)B:9\nA--)B:10",
         "part \"A\"\npart \"B\"\n0 - 1 \"1\"\n0 -- 1 \"2\"\n0 -> 1 \"3\"\n0 --> 1 \"4\"\n"
         "0 <-> 1 \"5\"\n0 <--> 1 \"6\"\n0 -x 1 \"7\"\n0 --x 1 \"8\"\n0 -) 1 \"9\"\n0 --) 1 \"10\"\n"},
        {"half arrows", SEQ "A-|\\B:1\nA--|/B:2\nA/|-B:3\nA\\|--B:4\nA-\\\\B:5\nA--//B:6\n"
                            "A\\\\-B:7\nA//--B:8",
         "part \"A\"\npart \"B\"\n0 -> 1 \"1\"\n0 --> 1 \"2\"\n0 <- 1 \"3\"\n0 <-- 1 \"4\"\n"
         "0 -) 1 \"5\"\n0 --) 1 \"6\"\n0 (- 1 \"7\"\n0 (-- 1 \"8\"\n"},
        {"central", SEQ "A->>()B: x\nA()->>B: y\nA()->>()+B: z\nA->>+()B: w",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\n0 -> 1 \"y\"\n0 -> 1 + \"z\"\n0 -> 1 + \"w\"\n"},
        {"arrows nearly right", SEQ "A<->B:1\nA<-->B:2\nA<->>B:3\nA<-->>B:4\nA--->B:5\nA--->>B:6\nA-XB:7\nA--XB:8",
         "part \"A\"\npart \"B\"\n0 <-> 1 \"1\"\n0 <--> 1 \"2\"\n0 <-> 1 \"3\"\n0 <--> 1 \"4\"\n"
         "0 -- 1 \"5\"\n0 --> 1 \"6\"\n0 -x 1 \"7\"\n0 --x 1 \"8\"\n"},
        {"spacing", "\n\n  sequenceDiagram  \n\n\tA  ->>  B  :   a   b  \r\n B->>+ A:x\r\n",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a b\"\n1 -> 0 + \"x\"\n"},
        {"no text", SEQ "A->>B\nB-->>A:",
         "part \"A\"\npart \"B\"\n0 -> 1 \"\"\n1 --> 0 \"\"\n"},
        {"arrow in text", SEQ "A->>B: a -> b --> c: d",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a -> b --> c: d\"\n"},
        {"no text to one known", SEQ "participant Web App\nA->>Web App",
         "part \"Web App\"\npart \"A\"\n1 -> 0 \"\"\n"},
        {"full width after any arrow", SEQ "用户--)服务：状态 a->b\n用户-x服务：失败->重试",
         "part \"用户\"\npart \"服务\"\n0 --) 1 \"状态 a->b\"\n0 -x 1 \"失败->重试\"\n"},
        {"full width", SEQ "用户->>服务：a: \"b\"\n用户-x服务：c\nNote over 用户，服务：d\n名：字->>服务: e\n服务->>名：字: f",
         "part \"用户\"\npart \"服务\"\npart \"名：字\"\n0 -> 1 \"a: \"b\"\"\n0 -x 1 \"c\"\nover 0-1 \"d\"\n"
         "2 -> 1 \"e\"\n1 -> 2 \"f\"\n"},
        {"wide spaces", SEQ "\u00a0 A->>B: x\u00a0y\n\u3000A->>B: x\u3000 y",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x y\"\n0 -> 1 \"x y\"\n"},

        // Names
        {"participants", SEQ "participant B as Bob\nactor A as Alice<br/>Smith\nA->>B: x\nC->>A: y",
         "part \"Bob\"\nactor \"Alice|Smith\"\npart \"C\"\n1 -> 0 \"x\"\n2 -> 1 \"y\"\n"},
        {"declared late", SEQ "A->>B: x\nactor A as Ann\nparticipant B",
         "actor \"Ann\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"quoted names", SEQ "participant \"Web App\" as \"The web app\"\nWeb App->>API: x\n\"Web App\"->>API: y",
         "part \"The web app\"\npart \"API\"\n0 -> 1 \"x\"\n0 -> 1 \"y\"\n"},
        {"names of words", SEQ "Web App->>Auth Server: x\nweb-xfer->>my-api: y\nmy-api--xweb-xfer: z",
         "part \"Web App\"\npart \"Auth Server\"\npart \"web-xfer\"\npart \"my-api\"\n"
         "0 -> 1 \"x\"\n2 -> 3 \"y\"\n3 --x 2 \"z\"\n"},
        {"known names decide", SEQ "participant web-xfer\nparticipant B\nweb-xferxB: a\nweb-xfer-xB: b",
         "part \"web-xfer\"\npart \"B\"\npart \"web\"\npart \"ferxB\"\n2 -x 3 \"a\"\n0 -x 1 \"b\"\n"},
        {"no names known", SEQ "a-xb-xc: x", "part \"a\"\npart \"b-xc\"\n0 -x 1 \"x\"\n"},
        {"quoted labels", SEQ "participant A as 'one two'\nparticipant B as \"`three`\"\n"
                              "participant C as \"a\" and \"b\"",
         "part \"one two\"\npart \"three\"\npart \"\"a\" and \"b\"\"\n"},
        {"names like keywords", SEQ "Note->>Loop: a\nloop ->> end: b\nend->>Note: c\nend user->>Loop: d",
         "part \"Note\"\npart \"Loop\"\npart \"loop\"\npart \"end\"\npart \"end user\"\n"
         "0 -> 1 \"a\"\n2 -> 3 \"b\"\n3 -> 0 \"c\"\n4 -> 1 \"d\"\n"},
        {"names that begin with keywords", SEQ "Link Service->>DB: a\nCreate Handler->>DB: b\nParticipant A->>Actor B: c\n"
                                               "Note Taker->>DB: d\nAnd Gate->>DB: e\nActivate Key-->>DB: f",
         "part \"Link Service\"\npart \"DB\"\npart \"Create Handler\"\npart \"Participant A\"\npart \"Actor B\"\n"
         "part \"Note Taker\"\npart \"And Gate\"\npart \"Activate Key\"\n0 -> 1 \"a\"\n2 -> 1 \"b\"\n3 -> 4 \"c\"\n"
         "5 -> 1 \"d\"\n6 -> 1 \"e\"\n7 --> 1 \"f\"\n"},
        {"keywords before arrows", SEQ "participant A as X->>Y\nlink A: Docs @ https://x/a->b\nalt a->>b\nA->>A: x\n"
                                       "else c->>d\nend\nloop ->>\nend\nLoop Handler->>A: y",
         "part \"X->>Y\"\nalt \"a->>b\"\n0 -> 0 \"x\"\nelse alt \"c->>d\"\nend alt\nloop \"->>\"\nend loop\n"
         "loop \"Handler->>A: y\"\nend loop\n"},
        {"keywords before arrows, no text", SEQ "alt -> a\nA->>B: x\nelse -> b\nB->>A: y\nend\nloop -> c\nend\nNote->>A",
         "part \"A\"\npart \"B\"\npart \"Note\"\nalt \"-> a\"\n0 -> 1 \"x\"\nelse alt \"-> b\"\n1 -> 0 \"y\"\n"
         "end alt\nloop \"-> c\"\nend loop\n2 -> 0 \"\"\n"},
        {"known names of keywords", SEQ "participant Box Office\nparticipant L as Loop Handler\nparticipant Note Taker as \"N\"\n"
                                        "Box Office-->>Loop Handler: a\nLoop Handler->>Q: b\nNote Taker->>Q: c",
         "part \"Box Office\"\npart \"Loop Handler\"\npart \"N\"\npart \"Q\"\n0 --> 1 \"a\"\n1 -> 3 \"b\"\n2 -> 3 \"c\"\n"},
        {"new words in text", SEQ "A->>B: a; title of it; accTitle is set; autonumber the rows\n"
                                  "A->>B: b; else it fails; end\nA->>B: c; do C->B; B->C now",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a; title of it; accTitle is set; autonumber the rows\"\n"
         "0 -> 1 \"b; else it fails; end\"\n0 -> 1 \"c; do C->B; B->C now\"\n"},
        {"arrows in names and labels", SEQ "participant aws-xray as AWS: X-Ray\nparticipant project-x as Project X: a\n"
                                           "create participant pod-x as Pod: new\nparticipant A as -> In\nA->>pod-x: b",
         "part \"AWS: X-Ray\"\npart \"Project X: a\"\npart \"Pod: new\"\npart \"-> In\"\n3 -> 2 new \"b\"\n"},
        {"links of names with arrows", SEQ "participant A-xB\nlink A-xB: Docs @ https://x\nLink Service-)A: a\n"
                                           "Details Page-xA: b",
         "part \"A-xB\"\npart \"Link Service\"\npart \"A\"\npart \"Details Page\"\n1 -) 2 \"a\"\n3 -x 2 \"b\"\n"},
        {"listed again", SEQ "actor U as User\nparticipant A as Ann\nbox b\nparticipant U\nparticipant A\nend\nU->>A: x",
         "actor \"User\"\npart \"Ann\"\nbox 0-1 \"b\"\n0 -> 1 \"x\"\n"},
        {"listed again as another", SEQ "actor U\nparticipant U as User", "part \"User\"\n"},
        {"called by labels", SEQ "participant A as Ann\nparticipant B as \"Bob Lee\"\nAnn->>Bob Lee: x\nnote over Ann, B: y\n"
                                 "activate Bob Lee\nBob Lee-xAnn: z",
         "part \"Ann\"\npart \"Bob Lee\"\n0 -> 1 \"x\"\nover 0-1 \"y\"\non 1\n1 -x 0 \"z\"\n"},
        {"declared the other way", SEQ "participant \"Web Browser\" as WB\nactor Bob Lee as bob_lee\nparticipant Audit Log as AL\n"
                                       "box b\nparticipant WB\nend\nWB->>bob_lee: x\nactivate bob_lee\nbob_lee->>Web Browser: y",
         "part \"Web Browser\"\nactor \"Bob Lee\"\npart \"Audit Log\"\nbox 0-0 \"b\"\n0 -> 1 + \"x\"\n1 -> 0 \"y\"\n"},
        {"declared the other way, late", SEQ "create participant Job Queue as JQ\nA->>JQ: x\nJQ->>DB: y\nparticipant \"Main Database\" as DB",
         "part \"Job Queue\"\npart \"A\"\npart \"Main Database\"\n1 -> 0 new \"x\"\n0 -> 2 \"y\"\n"},
        {"one word, the other way", SEQ "participant Browser as B\nparticipant \"Server\" as S\nparticipant Client as client\n"
                                        "participant Unused as U\nB->>S: x\nS->>client: y",
         "part \"Browser\"\npart \"Server\"\npart \"client\"\npart \"U\"\n0 -> 1 \"x\"\n1 -> 2 \"y\"\n"},
        {"labels that stay", SEQ "participant Server as S\nparticipant api_v2 as API\nparticipant gateway_v2 as the GW\n"
                                 "participant My App as \"App\"\nparticipant b c as d:e\nparticipant f g as 'h'\n"
                                 "Server->>API: x\nS->>api_v2: y\nthe GW->>S: z",
         "part \"S\"\npart \"API\"\npart \"the GW\"\npart \"App\"\npart \"d:e\"\npart \"h\"\n0 -> 1 \"x\"\n0 -> 1 \"y\"\n"
         "2 -> 0 \"z\"\n"},
        {"labels of two words both ways", SEQ "participant Web Server as The server\nA->>The server: x",
         "part \"The server\"\npart \"A\"\n1 -> 0 \"x\"\n"},
        {"another script, the other way", SEQ "participant 浏览器 as B\nparticipant 前端 as Frontend\nB->>Frontend: x",
         "part \"浏览器\"\npart \"前端\"\n0 -> 1 \"x\"\n"},
        {"labels that aren't to type", SEQ "participant Frontend as 前端\nparticipant Database as БД\nparticipant LB as nginx\n"
                                           "participant Postgres as DB\n前端->>БД: x\nnginx->>前端: y\nDB->>nginx: z",
         "part \"前端\"\npart \"БД\"\npart \"nginx\"\npart \"Postgres\"\n0 -> 1 \"x\"\n2 -> 0 \"y\"\n3 -> 2 \"z\"\n"},
        {"not the other way", SEQ "participant User Service as 用户服务\nparticipant \"Main DB\" as PostgreSQL\nparticipant Cache Layer as Redis\n"
                                  "participant end user as EU\nparticipant 消息 队列 as MQ\nUser Service->>Main DB: x\nend user->>User Service: y",
         "part \"用户服务\"\npart \"PostgreSQL\"\npart \"Redis\"\npart \"end user\"\npart \"消息 队列\"\n0 -> 1 \"x\"\n3 -> 0 \"y\"\n"},
        {"unsaid which way", SEQ "participant Load Balancer as HAProxy\nparticipant Web App as Shop\nparticipant Postgres as DB\n"
                                 "Shop->>Web App: x\nWeb App->>DB: y",
         "part \"Load Balancer\"\npart \"Web App\"\npart \"Postgres\"\n1 -> 1 \"x\"\n1 -> 2 \"y\"\n"},
        {"nor when known", SEQ "Load Balancer->>App 1: x\nparticipant Load Balancer as HAProxy\nparticipant App 1 as App\nparticipant App 2 as App\n"
                               "Load Balancer->>App 2: y\nparticipant Orders DB@{type: database} as Postgres\nApp 2->>Orders DB: z",
         "part \"HAProxy\"\npart \"App 1\"\npart \"App 2\"\npart \"Postgres\"\n0 -> 1 \"x\"\n0 -> 2 \"y\"\n2 -> 3 \"z\"\n"},
        {"declared both ways", SEQ "participant WA as Web App\nbox a\nparticipant Web App as WA\nend\nWA->>Web App: x",
         "part \"Web App\"\nbox 0-0 \"a\"\n0 -> 0 \"x\"\n"},
        {"both names", SEQ "Web App->>B: x\nparticipant Web App as WA\nWA->>B: y\nparticipant Worker 1\nparticipant Worker 1 as W1\nW1->>WA: z",
         "part \"Web App\"\npart \"B\"\npart \"Worker 1\"\n0 -> 1 \"x\"\n0 -> 1 \"y\"\n2 -> 0 \"z\"\n"},
        {"nor as another is", SEQ "participant Server\nparticipant Backup Server as Server\nbox a\nparticipant DB East as DB\nend\n"
                                  "box b\nparticipant DB West as DB\nend\nServer->>Backup Server: x\nDB East->>DB West: y",
         "part \"Server\"\npart \"Backup Server\"\npart \"DB East\"\npart \"DB West\"\nbox 2-2 \"a\"\nbox 3-3 \"b\"\n0 -> 1 \"x\"\n2 -> 3 \"y\"\n"},
        {"declared twice the other way", SEQ "participant \"Web App\" as WA\nbox a\nparticipant \"Web App\" as WA\nend\n"
                                             "box b\nparticipant Web App\nparticipant WA\nend\nWA->>S: x",
         "part \"Web App\"\npart \"S\"\nbox 0-0 \"a\"\n0 -> 1 \"x\"\n"},
        {"labels of others declared", SEQ "actor U as User\nparticipant V as View\nparticipant User\nU->>V: x\nV->>User: y\nUser->>V: z\n"
                                          "create participant View\nUser->>View: w",
         "actor \"User\"\npart \"View\"\npart \"User\"\npart \"View\"\n0 -> 1 \"x\"\n1 -> 2 \"y\"\n2 -> 1 \"z\"\n2 -> 3 new \"w\"\n"},
        {"known from the text before", SEQ "A->>Opt Out: a; Opt Out->>B: b\nC->>D: c; E-xD: d\nF->>G: e; H-xF: f\nopt i->>j: k\nend",
         "part \"A\"\npart \"Opt Out\"\npart \"B\"\npart \"C\"\npart \"D\"\npart \"E\"\npart \"F\"\npart \"G\"\npart \"H\"\n"
         "0 -> 1 \"a\"\n1 -> 2 \"b\"\n3 -> 4 \"c\"\n5 -x 4 \"d\"\n6 -> 7 \"e\"\n8 -x 6 \"f\"\nopt \"i->>j: k\"\nend opt\n"},
        {"a function's label", SEQ "participant M as main()\nparticipant P as \"print()\"\nmain()->>print(): x",
         "part \"main()\"\npart \"print()\"\n0 -> 1 \"x\"\n"},
        {"labels of others", SEQ "participant A as B\nparticipant B as C\nparticipant C as D\nB->>C: x",
         "part \"B\"\npart \"C\"\npart \"D\"\n1 -> 2 \"x\"\n"},
        {"a label of two", SEQ "participant A as W\nparticipant B as W\nW->>A: x",
         "part \"W\"\npart \"W\"\npart \"W\"\n2 -> 0 \"x\"\n"},
        {"a label of nothing", SEQ "participant A as \"\"\nA->>B: x; ->>B: y",
         "part \"\"\npart \"B\"\n0 -> 1 \"x; ->>B: y\"\n"},
        {"known names of odd marks", SEQ "participant a--b\nparticipant c|d\na--b->>c|d\nparticipant e@{x: y} as f@{g}\n"
                                         "participant h as i@{j}\ne->>h",
         "part \"a--b\"\npart \"c|d\"\npart \"f@{g}\"\npart \"i@{j}\"\n0 -> 1 \"\"\n2 -> 3 \"\"\n"},
        {"many marks that may be arrows", SEQ "participant a-xb-xc-xd-xe\na-xb-xc-xd-xe-xf-xg: x",
         "part \"a-xb-xc-xd-xe\"\npart \"f-xg\"\n0 -x 1 \"x\"\n"},
        {"keywords in names of messages", SEQ "Participant One->>B: same as before\nEnd User-xB: a\nloop b\nEnd User-xB: c",
         "part \"Participant One\"\npart \"B\"\npart \"End User\"\n0 -> 1 \"same as before\"\n2 -x 1 \"a\"\n"
         "loop \"b\"\n2 -x 1 \"c\"\nend loop\n"},
        {"functions", SEQ "main()->>parse(): a\nparse()-->>main(): b\nparticipant \"lex()\"\nactivate lex()",
         "part \"main\"\npart \"parse\"\npart \"lex()\"\n0 -> 1 \"a\"\n1 --> 0 \"b\"\non 2\n"},
        {"configured", SEQ "participant D@{ \"type\": \"database\", \"alias\": \"Known as D\" }\n"
                           "participant U@{ \"type\": \"actor\" } as User\nparticipant Q@{type: queue}\nU->>D: x",
         "part \"Known as D\"\nactor \"User\"\npart \"Q\"\n1 -> 0 \"x\"\n"},
        {"configured on lines", SEQ "participant D@{\n  \"type\": \"database\",\n  \"alias\": \"Known as D\"\n}\n"
                                    "participant U@{\n  type: actor\n} as User\nU->>D: x\ny",
         "why: line 10: can't read y"},
        {"configured, then more", SEQ "participant A@{\n  \"type\": \"database\"\n}; A->>B: x\n"
                                      "participant C@{\n  type: queue\n} as R#amp;D; B->>C: y\nz->>",
         "why: line 8: no name after the arrow"},
        {"configured, and more", SEQ "participant A@{\n  \"type\": \"database\"\n}; A->>B: x\n"
                                     "participant C@{\n  type: queue\n} as R#amp;D; B->>C: y",
         "part \"A\"\npart \"B\"\npart \"R&D\"\n0 -> 1 \"x\"\n1 -> 2 \"y\"\n"},
        {"configured as", SEQ "participant D@{\n  \"type\": \"database\",\n  \"alias\": \"Known as D\"\n}\n"
                              "participant U@{\n  type: actor\n} as User\nU->>D: x",
         "part \"Known as D\"\nactor \"User\"\n1 -> 0 \"x\"\n"},
        {"unicode", SEQ "Ålice->>Боб: 你好 ✓",
         "part \"Ålice\"\npart \"Боб\"\n0 -> 1 \"你好 ✓\"\n"},

        // Text
        {"entities", SEQ "A->>B: #quot;a#quot; &lt;b&gt; #9829; &#955;#x3bb; #35;1 &amp;amp; #nope; #1; & #",
         "part \"A\"\npart \"B\"\n0 -> 1 \"\"a\" <b> ♥ λλ #1 &amp; #nope; #1; & #\"\n"},
        {"entities by name", SEQ "A->>B: &epsilon;&hellip; &Delta;&delta; &DELTA; a&nbsp;&nbsp;b &lt c &frac14;#frac12;&frac34;",
         "part \"A\"\npart \"B\"\n0 -> 1 \"ε… Δδ &DELTA; a b &lt c ¼½¾\"\n"},
        {"entities of no character", SEQ "A->>B: &#xd800; &#x110000; &#127; #10;.",
         "part \"A\"\npart \"B\"\n0 -> 1 \"&#xd800; &#x110000; &#127; #10;.\"\n"},
        {"controls", SEQ "A->>B: a\tb\t \tc\x01" "d\x7f" "e\xc2\x85" "f\xff",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a b cdef\uFFFD\"\n"},
        {"lines", SEQ "A->>B: a<br>b<BR/>c<br />d</br>e\\nf<br><br>g<br>",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a|b|c|d|e|f||g\"\n"},
        {"no lines", SEQ "A->>B: <br/> <br>a <br b", "part \"A\"\npart \"B\"\n0 -> 1 \"a <br b\"\n"},
        {"lines of \\n", SEQ "A->>B: a\\nb \\n c\\n\nA->>B: \"a\\nb\"\nA->>B: {\\n\"a\": 1\\n}\nA->>B: Plan A:\\nit's\\n'b'\n"
                            "A->>B: Response:\\nOK",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a|b|c\"\n0 -> 1 \"\"a|b\"\"\n0 -> 1 \"{|\"a\": 1|}\"\n"
         "0 -> 1 \"Plan A:|it's|'b'\"\n0 -> 1 \"Response:|OK\"\n"},
        {"\\n as text", SEQ "A->>B: C:\\new or d:\\nginx\\nginx.conf\nA->>B: src\\name\\x \\\\srv\\new\nA->>B: EHLO a\\r\\n\n"
                            "A->>B: at \"\\n\", '\\n', `\\n`, [^\\n], 'b\\n'\nA->>B: {\"a\": \"b\\nc\"}\n"
                            "A->>B: $$\\nabla x$$\\n$$\\nu$$\nA->>B: add \\n",
         "part \"A\"\npart \"B\"\n0 -> 1 \"C:\\new or d:\\nginx\\nginx.conf\"\n0 -> 1 \"src\\name\\x \\\\srv\\new\"\n"
         "0 -> 1 \"EHLO a\\r\\n\"\n0 -> 1 \"at \"\\n\", '\\n', `\\n`, [^\\n], 'b\\n'\"\n0 -> 1 \"{\"a\": \"b\\nc\"}\"\n"
         "0 -> 1 \"$$\\nabla x$$|$$\\nu$$\"\n0 -> 1 \"add \\n\"\n"},
        {"tags", SEQ "A->>B: <b>bold</b> <i>it</i> <span style='x'>s</span> List<T> <id> <b> a<b",
         "part \"A\"\npart \"B\"\n0 -> 1 \"bold it s List<T> <id> <b> a<b\"\n"},
        {"tags a message is about", SEQ "A->>B: GET <img src=\"logo.png\">\nA->>B: <a href=\"/x\">X</a> <li>1</li>\n"
                                        "B->>A: <h1>a</h1> <del>b</del>\nnote over A: an <hr> there",
         "part \"A\"\npart \"B\"\n0 -> 1 \"GET <img src=\"logo.png\">\"\n0 -> 1 \"<a href=\"/x\">X</a> <li>1</li>\"\n"
         "1 -> 0 \"<h1>a</h1> <del>b</del>\"\nover 0 \"an <hr> there\"\n"},
        {"tags alone", SEQ "A->>B: a</i> b<u>", "part \"A\"\npart \"B\"\n0 -> 1 \"a</i> b<u>\"\n"},
        {"quotes stay in text", SEQ "A->>B: \"quoted\"\nnote over A: \"q\"\nloop \"r\"\nend",
         "part \"A\"\npart \"B\"\n0 -> 1 \"\"quoted\"\"\nover 0 \"\"q\"\"\nloop \"\"r\"\"\nend loop\n"},
        {"wrap", SEQ "A->>B:wrap: long\nA->>B:nowrap:long\nA->>B: wrap it: up\nparticipant A as wrap: Ann\n"
                     "note over A: wrap: b\nloop wrap: c\nend",
         "part \"Ann\"\npart \"B\"\n0 -> 1 \"long\"\n0 -> 1 \"long\"\n0 -> 1 \"wrap it: up\"\nover 0 \"b\"\n"
         "loop \"c\"\nend loop\n"},

        // Statements
        {"semicolons", "sequenceDiagram; participant A as Ann; A->>B: x; B->>A: y;; note over A: z; end;",
         "part \"Ann\"\npart \"B\"\n0 -> 1 \"x\"\n1 -> 0 \"y\"\nover 0 \"z; end\"\n"},
        {"code in text", SEQ "loop for (;;)\nA->>B: BEGIN f(:a); COMMIT; END;\nB->>A: if a then b; else c; end\nend\n"
                             "A->>B: for (;;) poll(); a;; b\nA->>B: x; end",
         "part \"A\"\npart \"B\"\nloop \"for (;;)\"\n0 -> 1 \"BEGIN f(:a); COMMIT; END\"\n"
         "1 -> 0 \"if a then b; else c; end\"\nend loop\n0 -> 1 \"for (;;) poll(); a;; b\"\n0 -> 1 \"x; end\"\n"},
        {"arrows in code", SEQ "A->>B: export T=1; curl -X POST https://a/b\nA->>B: (session=1; X-XSRF-TOKEN: c)\n"
                               "A->>B: lock(); tail->next = std::move(n); p->n = c ? 1 : 2; A->b = c: d; q->a::b(); B->>A: y",
         "part \"A\"\npart \"B\"\n0 -> 1 \"export T=1; curl -X POST https://a/b\"\n"
         "0 -> 1 \"(session=1; X-XSRF-TOKEN: c)\"\n"
         "0 -> 1 \"lock(); tail->next = std::move(n); p->n = c ? 1 : 2; A->b = c: d; q->a::b()\"\n1 -> 0 \"y\"\n"},
        {"keywords in text", SEQ "A->>B: {items}; participant count: 5\nA->>B: a; activate B: true\n"
                                 "A->>B: a memo; note over budget\nA->>B: done; create participant\nA->>B: b; autonumber: 3\n"
                                 "A->>B: mail; link expires in 1h; title of it; accTitle is set; autonumber the rows",
         "part \"A\"\npart \"B\"\n0 -> 1 \"{items}; participant count: 5\"\n0 -> 1 \"a; activate B: true\"\n"
         "0 -> 1 \"a memo; note over budget\"\n0 -> 1 \"done; create participant\"\n0 -> 1 \"b; autonumber: 3\"\n"
         "0 -> 1 \"mail; link expires in 1h; title of it; accTitle is set; autonumber the rows\"\n"},
        {"participants after text", SEQ "A->>B: x; participant C@{type: queue}\nA->>B: y; create participant Web App; note over A: z\n"
                                        "participant D; create actor E; F-)G: v",
         "part \"A\"\npart \"B\"\npart \"C\"\npart \"Web App\"\npart \"D\"\nactor \"E\"\npart \"F\"\npart \"G\"\n"
         "0 -> 1 \"x\"\n0 -> 1 \"y\"\nover 0 \"z\"\n6 -) 7 \"v\"\n"},
        {"blocks in a line", SEQ "loop a\nA->>B: x; end\nend; loop b; A->>B: y; else it; end; A->>B: z; end",
         "part \"A\"\npart \"B\"\nloop \"a\"\n0 -> 1 \"x; end\"\nend loop\nloop \"b\"\n0 -> 1 \"y\"\nelse loop \"it\"\n"
         "end loop\n0 -> 1 \"z; end\"\n"},
        {"second in a line", SEQ "A->>A: x; accDescr { a; loop b }\nA->>B: a; note over C, D: b; activate D",
         "part \"A\"\npart \"B\"\npart \"C\"\npart \"D\"\n0 -> 0 \"x\"\n0 -> 1 \"a\"\nover 2-3 \"b\"\non 3\n"},
        {"semicolons in text", SEQ "A->>B: a; b; create c; end of d; A is out; note this\nA->>B: x&lt;y; z",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a; b; create c; end of d; A is out; note this\"\n0 -> 1 \"x<y; z\"\n"},
        {"semicolon then arrow", SEQ "A->>B: a; B-->>C: b; c-d->>e",
         "part \"A\"\npart \"B\"\npart \"C\"\n0 -> 1 \"a\"\n1 --> 2 \"b; c-d->>e\"\n"},
        {"words in text", SEQ "A->>B: a; activate it; participant in b; loop c; %% d\nA->>B: x#gt;end",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a; activate it; participant in b; loop c\"\n0 -> 1 \"x>end\"\n"},
        {"statements after text", SEQ "A->>B: a; b c; c->>d: e; B-->>A; activate B; participant E as f g; participant h",
         "part \"A\"\npart \"B\"\npart \"c\"\npart \"d\"\npart \"f g\"\npart \"h\"\n0 -> 1 \"a; b c\"\n"
         "2 -> 3 \"e\"\n1 --> 0 \"\"\non 1\n"},
        {"names after text", SEQ "A->>B: a; participant C as the C; participant A as x",
         "part \"x\"\npart \"B\"\npart \"the C\"\n0 -> 1 \"a\"\n"},
        {"words before text", SEQ "participant A; loop x; A->>B: y; end",
         "part \"A\"\npart \"B\"\nloop \"x\"\n0 -> 1 \"y\"\nend loop\n"},
        {"one line", "sequenceDiagram; A->>B: a; alt b; B->>B: c; else d; A->>B: e; end; autonumber 5; A->>B: f; and g",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\nalt \"b\"\n1 -> 1 \"c\"\nelse alt \"d\"\n0 -> 1 \"e\"\nend alt\n"
         "0 -> 1 #5 \"f; and g\"\n"},
        {"words in labels", SEQ "alt found\nA->>B: x\nelse not found; create user\nA->>B: y\nend\nloop each; link pages\nend\n"
                                "box Services; Create tools\nparticipant C as Auth; Create user\nend",
         "part \"A\"\npart \"B\"\npart \"Auth; Create user\"\nbox 2-2 \"Services; Create tools\"\nalt \"found\"\n"
         "0 -> 1 \"x\"\nelse alt \"not found; create user\"\n0 -> 1 \"y\"\nend alt\nloop \"each; link pages\"\nend loop\n"},
        {"statements after labels", SEQ "loop at 10:30; alt x\nA->>B: y; end; end\nend; end\nparticipant C as c; A->>C: z",
         "part \"A\"\npart \"B\"\npart \"c\"\nloop \"at 10:30\"\nalt \"x\"\n0 -> 1 \"y; end; end\"\nend alt\n"
         "end loop\n0 -> 2 \"z\"\n"},
        {"names of keywords after a ;", SEQ "participant End User; participant S; End User->>S: a; S-->>End User: b\n"
                                            "S->>Note Service: c; Note Service->>S: d\n"
                                            "alt e; S->>End User: f; else g; S->>End User: h; end; End User->>S: i",
         "part \"End User\"\npart \"S\"\npart \"Note Service\"\n0 -> 1 \"a\"\n1 --> 0 \"b\"\n1 -> 2 \"c\"\n2 -> 1 \"d\"\n"
         "alt \"e\"\n1 -> 0 \"f\"\nelse alt \"g\"\n1 -> 0 \"h\"\nend alt\n0 -> 1 \"i\"\n"},
        {"arrows of C, PHP and SQL", SEQ "A->>B: $s->bindParam(':id', $id); $s->execute()\nA->>B: f(); $s->bindParam(':id', $id)\n"
                                         "A->>B: log(); p->info(\"Order: made\")\nA->>B: lock(q); return p->ok ? p : 0\n"
                                         "A->>B: BEGIN; SELECT data->>'email' FROM u WHERE id IN (:ids); COMMIT\n"
                                         "A->>B: a; x = p->y: z",
         "part \"A\"\npart \"B\"\n0 -> 1 \"$s->bindParam(':id', $id); $s->execute()\"\n0 -> 1 \"f(); $s->bindParam(':id', $id)\"\n"
         "0 -> 1 \"log(); p->info(\"Order: made\")\"\n0 -> 1 \"lock(q); return p->ok ? p : 0\"\n"
         "0 -> 1 \"BEGIN; SELECT data->>'email' FROM u WHERE id IN (:ids); COMMIT\"\n0 -> 1 \"a; x = p->y: z\"\n"},
        {"quotes and conditions of code", SEQ "A->>B: say \"x; y\" b->>c: d\nA->>B: x = 1; ok? p->>q: y\nA->>B: x = 1; ok ?->>b: c\n"
                                              "A->>B: BEGIN; SELECT d->>'k' WHERE t > '10:30'\nA->>B: x; SELECT d->>'k' FROM t: y",
         "part \"A\"\npart \"B\"\n0 -> 1 \"say \"x; y\" b->>c: d\"\n0 -> 1 \"x = 1; ok? p->>q: y\"\n"
         "0 -> 1 \"x = 1; ok ?->>b: c\"\n0 -> 1 \"BEGIN; SELECT d->>'k' WHERE t > '10:30'\"\n"
         "0 -> 1 \"x; SELECT d->>'k' FROM t: y\"\n"},
        {"words that aren't statements", SEQ "A->>B: x; create note over A: y\nA->>B: see; link here: y\nA->>B: x; note: y\n"
                                             "accTitle: run; loop it\nA->>B: z",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x; create note over A: y\"\n0 -> 1 \"see; link here: y\"\n"
         "0 -> 1 \"x; note: y\"\n0 -> 1 \"z\"\n"},
        {"addresses", SEQ "participant C as curl\nA->>C: a=1; curl -X POST https://b/c\nA->>B: a; A->>B://c\n"
                          "B->>A: b; A-xB://d\ntitle e; curl -x f https://g",
         "title \"e; curl -x f https://g\"\npart \"curl\"\npart \"A\"\npart \"B\"\n"
         "1 -> 0 \"a=1; curl -X POST https://b/c\"\n1 -> 2 \"a\"\n1 -> 2 \"//c\"\n2 -> 1 \"b; A-xB://d\"\n"},
        {"names like code", SEQ "participant a?b\nA->>B: a; a?b->>A: b; f(x)->>g[1]: c; Bob's phone->>B: d; Who?->>B: e",
         "part \"a?b\"\npart \"A\"\npart \"B\"\npart \"f(x)\"\npart \"g[1]\"\npart \"Bob's phone\"\npart \"Who?\"\n"
         "1 -> 2 \"a\"\n0 -> 1 \"b\"\n3 -> 4 \"c\"\n5 -> 2 \"d\"\n6 -> 2 \"e\"\n"},
        {"loops of code", SEQ "A->>B: BEGIN; LOOP FETCH c INTO r; EXIT WHEN NOT FOUND; END LOOP; END\n"
                              "A->>B: x = 0; loop do; x += 1; break if x > 3; end\nB->>A: y",
         "part \"A\"\npart \"B\"\n0 -> 1 \"BEGIN; LOOP FETCH c INTO r; EXIT WHEN NOT FOUND; END LOOP; END\"\n"
         "0 -> 1 \"x = 0; loop do; x += 1; break if x > 3; end\"\n1 -> 0 \"y\"\n"},
        {"blocks after text", SEQ "A->>B: a; LOOP b; B->>A: c; END; A->>B: d; alt e; A->>A: f; else g; note over A: h; end; A->>B: i\n"
                                  "loop j; A->>B: k; end of it; end\nalt l; A->>B: m; else n\nend",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\nloop \"b\"\n1 -> 0 \"c\"\nend loop\n0 -> 1 \"d\"\nalt \"e\"\n0 -> 0 \"f\"\n"
         "else alt \"g\"\nover 0 \"h\"\nend alt\n0 -> 1 \"i\"\nloop \"j\"\n0 -> 1 \"k; end of it\"\nend loop\nalt \"l\"\n"
         "0 -> 1 \"m\"\nelse alt \"n\"\nend alt\n"},
        {"an else that begins its line", SEQ "alt a\nA->>B: b\nelse c; B-->>A: 500; end\nA->>B: d\npar e\nA->>B: f\n"
                                             "and g; A->>B: h; and i; A->>B: j; end\nloop k\nalt l\nelse m; A->>B: n; end; end\nend",
         "part \"A\"\npart \"B\"\nalt \"a\"\n0 -> 1 \"b\"\nelse alt \"c\"\n1 --> 0 \"500\"\nend alt\n0 -> 1 \"d\"\npar \"e\"\n"
         "0 -> 1 \"f\"\nelse par \"g\"\n0 -> 1 \"h\"\nelse par \"i\"\n0 -> 1 \"j\"\nend par\nloop \"k\"\nalt \"l\"\nelse alt \"m\"\n"
         "0 -> 1 \"n\"\nend alt\nend loop\n"},
        {"ends of a line's own blocks", SEQ "loop a\nalt b\nelse c; A->>B: d; end; A->>B: e; end\nend\nA->>B: f; opt g; C-xD: h; END",
         "part \"A\"\npart \"B\"\npart \"C\"\npart \"D\"\nloop \"a\"\nalt \"b\"\nelse alt \"c\"\n0 -> 1 \"d\"\nend alt\n"
         "0 -> 1 \"e; end\"\nend loop\n0 -> 1 \"f\"\nopt \"g\"\n2 -x 3 \"h\"\nend opt\n"},
        {"other statements after text", SEQ "C->>D: a\nA->>B: b; autonumber 7; C-xE: c; autonumber off; B--xF: d; link A: Docs @ https://x\n"
                                            "G->>A: e; H-)I: f; some words-)J: g; note over it; K: h",
         "part \"C\"\npart \"D\"\npart \"A\"\npart \"B\"\npart \"E\"\npart \"F\"\npart \"G\"\npart \"H\"\npart \"I\"\n"
         "0 -> 1 \"a\"\n2 -> 3 \"b\"\n0 -x 4 #7 \"c\"\n3 --x 5 \"d\"\n6 -> 2 \"e\"\n7 -) 8 \"f; some words-)J: g; note over it; K: h\"\n"},
        {"known to messages before", SEQ "C->>D: a\nA->>B: b; C-xE: c; F-xD: d; G-xH: e",
         "part \"C\"\npart \"D\"\npart \"A\"\npart \"B\"\npart \"E\"\npart \"F\"\n0 -> 1 \"a\"\n2 -> 3 \"b\"\n0 -x 4 \"c\"\n"
         "5 -x 1 \"d; G-xH: e\"\n"},
        {"new in its text's statement", SEQ "note over A: a; activate A\nB->>C: b; C-xD: c\nE->>F: d; F->>E: e; destroy F",
         "part \"A\"\npart \"B\"\npart \"C\"\npart \"D\"\npart \"E\"\npart \"F\"\nover 0 \"a\"\non 0\n1 -> 2 \"b\"\n"
         "2 -x 3 \"c\"\n4 -> 5 \"d\"\n5 -> 4 x0 \"e\"\n"},
        {"%% in braces", SEQ "participant A@{alias: \"a %% b\"}; A->>B: x\nB->>A: y",
         "part \"a %% b\"\npart \"B\"\n0 -> 1 \"x\"\n1 -> 0 \"y\"\n"},
        {"; in braces", SEQ "participant A@{alias: a; loop b}; A->>B: @{ x; B->>A: y }",
         "part \"a; loop b\"\npart \"B\"\n0 -> 1 \"@{ x\"\n1 -> 0 \"y }\"\n"},
        {"; and full width colons", SEQ "loop a\nA->>B：b; end\nparticipant 甲：1\n甲：1->>B; end",
         "part \"A\"\npart \"B\"\npart \"甲：1\"\nloop \"a\"\n0 -> 1 \"b; end\"\n2 -> 1 \"\"\nend loop\n"},
        {"titles of words", SEQ "title Checkout; option B\nA->>B: x", "title \"Checkout; option B\"\npart \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"titles, then more", SEQ "title: a; loop b; participant A; accTitle: c; end; A->>B: x",
         "title \"a\"\npart \"A\"\npart \"B\"\nloop \"b\"\nend loop\n0 -> 1 \"x\"\n"},
        {"titles, then people", SEQ "title Check; participant Web App; A-xB: x\ntitle: Out; actor Web User\ntitle Loss; C-xD: y",
         "title \"Loss\"\npart \"Web App\"\npart \"A\"\npart \"B\"\nactor \"Web User\"\npart \"C\"\npart \"D\"\n"
         "1 -x 2 \"x\"\n4 -x 5 \"y\"\n"},
        {"a description's ;", SEQ "accDescr: a; loop b\naccTitle: c; opt d\nA->>B: x",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"a title of a colon and words", SEQ "title a: b; option c\nA->>B: x", "title \"a: b; option c\"\npart \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"a title after a ;", SEQ "participant A; title T; A->>B: x", "title \"T\"\npart \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"comments after a ;", SEQ "participant A; # a\nparticipant B;#b\nA->>B: x\nactivate B; %c\nloop d; # e\nend\nA->>B: y; # z",
         "part \"A\"\npart \"B\"\n0 -> 1 + \"x\"\nloop \"d\"\nend loop\n0 -> 1 \"y; # z\"\n"},
        {"named before a ;", SEQ "A->>B: a; activate B; deactivate B\nnote over C, D: b; activate it; activate D",
         "part \"A\"\npart \"B\"\npart \"C\"\npart \"D\"\n0 -> 1 + \"a\"\noff 1\n"
         "over 2-3 \"b; activate it\"\non 3\n"},
        {"entities in names", SEQ "R#amp;D->>B: x\nparticipant Q&lt;T&gt;\nB->>Q&lt;T&gt;: y",
         "part \"R&D\"\npart \"B\"\npart \"Q<T>\"\n0 -> 1 \"x\"\n1 -> 2 \"y\"\n"},
        {"comments of # and %", SEQ "# a\n## b; A->>B: no\n#c\n#\n#; A->>B: no\n% d\n%A->>B: no\nA->>B: x; # A->>B: y\n#general->>Bot: z",
         "part \"A\"\npart \"B\"\npart \"#general\"\npart \"Bot\"\n0 -> 1 \"x\"\n2 -> 3 \"z\"\n"},
        {"a description's words", SEQ "accDescr { a; loop b }\naccDescr { A->>C; critical c\n d }; opt e\nA->>B: x; accTitle: f",
         "part \"A\"\npart \"B\"\nopt \"e\"\n0 -> 1 \"x\"\nend opt\n"},
        {"comments", "%% first\nsequenceDiagram %% kind\n%% A->>B: no\n  %%no\nA->>B: 100%% %% yes\n"
                     "participant A as Ann %% who\nloop a 50%%\nend %% loop",
         "part \"Ann\"\npart \"B\"\n0 -> 1 \"100%% %% yes\"\nloop \"a 50%%\"\nend loop\n"},
        {"directives", "%%{init: {'theme': 'dark'}}%%\n%%{\n  init: {\n    'x': 1 }\n}%%\nsequenceDiagram\n"
                       "%%{wrap}%%\nA->>B: x\n%%{ never closed",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"frontmatter", "---\nconfig:\n  theme: base\ntitle: \"The: title\"\n---\nsequenceDiagram\nA->>B: x",
         "title \"The: title\"\npart \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"frontmatter in quotes", "---\ntitle: \"The \\\"big\\\" C:\\\\ release\" # draft\n---\nsequenceDiagram\n"
                                  "A->>A: x",
         "title \"The \"big\" C:\\ release\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter in others", "---\ntitle: 'It''s \"it\"'\n---\nsequenceDiagram\nA->>A: x",
         "title \"It's \"it\"\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter in odd ones", "---\ntitle: \"One\" and \"two\"\n---\nsequenceDiagram\nA->>A: x",
         "title \"\"One\" and \"two\"\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter's title over lines", "---\n title: >-\n   One\n\n   \"two\"\n config:\n   theme: base\n---\n"
                                           "sequenceDiagram\nA->>A: x",
         "title \"One \"two\"\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter's title that goes on", "---\ntitle: One #1\n  two\n---\nsequenceDiagram\nA->>A: x",
         "title \"One #1 two\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter without a title", "---\ntitle:\nconfig:\n  title: |\n---\nsequenceDiagram\nA->>A: x",
         "part \"A\"\n0 -> 0 \"x\"\n"},
        {"frontmatter's first title", "\n\n---\ntitle: a\nconfig:\n  title: b\n---\nsequenceDiagram\nA->>A: x",
         "title \"a\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"byte order mark", "\xef\xbb\xbf" SEQ "A->>A: x", "part \"A\"\n0 -> 0 \"x\"\n"},
        {"a title", SEQ "title: One: two\nA->>A: x", "title \"One: two\"\npart \"A\"\n0 -> 0 \"x\"\n"},
        {"titles", SEQ "title: One\ntitle Two <br/> lines\nA->>B: x",
         "title \"Two|lines\"\npart \"A\"\npart \"B\"\n0 -> 1 \"x\"\n"},
        {"any case", "SequenceDiagram\nParticipant A AS Ann\nNOTE Left Of A: x\nLoop l\nEND\nActivate A",
         "part \"Ann\"\nleft 0 \"x\"\nloop \"l\"\nend loop\non 0\n"},
        {"links are ignored", SEQ "participant A\nlink A: Docs @ https://example.com/a;b\n"
                                  "links A: {\"Docs\": \"https://example.com\"}\nproperties A: {}\ndetails A: {}",
         "part \"A\"\n"},

        // Notes
        {"notes", SEQ "note left of A: l\nNote right of B: r\nnote over B: o\nnote over B, A: both<br>lines\n"
                      "note over A,C: new",
         "part \"A\"\npart \"B\"\npart \"C\"\nleft 0 \"l\"\nright 1 \"r\"\nover 1 \"o\"\n"
         "over 0-1 \"both|lines\"\nover 0-2 \"new\"\n"},

        {"notes beside two", SEQ "note right of A,B: r\nnote left of B,A: l",
         "part \"A\"\npart \"B\"\nright 1 \"r\"\nleft 0 \"l\"\n"},

        // Blocks
        {"blocks", SEQ "alt a\nA->>B: 1\nelse b\nloop c\nA->>B: 2\nend\nelse\nend\npar d\nand e\nend\n"
                       "critical f\noption g\nend\nopt h\nbreak i\nend\nend\npar_over j\nend",
         "part \"A\"\npart \"B\"\nalt \"a\"\n0 -> 1 \"1\"\nelse alt \"b\"\nloop \"c\"\n0 -> 1 \"2\"\nend loop\n"
         "else alt \"\"\nend alt\npar \"d\"\nelse par \"e\"\nend par\ncritical \"f\"\nelse critical \"g\"\n"
         "end critical\nopt \"h\"\nbreak \"i\"\nend break\nend opt\npar \"j\"\nend par\n"},
        {"blocks left open", SEQ "loop a\nalt b\nA->>B: x",
         "part \"A\"\npart \"B\"\nloop \"a\"\nalt \"b\"\n0 -> 1 \"x\"\nend alt\nend loop\n"},
        {"stray ends", SEQ "end\nA->>B: x\nrect red\nAnd Gate->>B: y\nend\nend",
         "part \"A\"\npart \"B\"\npart \"And Gate\"\n0 -> 1 \"x\"\nrect #c80000\n2 -> 1 \"y\"\nend rect\n"},
        {"else closes what is open", SEQ "alt a\nloop b\nrect blue\nA->>B: x\nelse c\nend",
         "part \"A\"\npart \"B\"\nalt \"a\"\nloop \"b\"\nrect #0000c8\n0 -> 1 \"x\"\nend rect\nend loop\n"
         "else alt \"c\"\nend alt\n"},
        {"else in another kind", SEQ "opt a\nA->>B: x\nelse b\nend",
         "part \"A\"\npart \"B\"\nopt \"a\"\n0 -> 1 \"x\"\nelse opt \"b\"\nend opt\n"},

        // Colors, as hues: a gray, a clear one and none are plain
        {"rects", SEQ "A->>B: x\nrect rgb(0, 255, 0)\nend\nrect rgba(0, 0, 255, .1)\nend\nrect rgb(200 220 255 / 50%)\n"
                      "end\nrect hsl(30, 100%, 90%)\nend\nrect hsla(210deg 60 50 / 0.2)\nend\nrect #fcc\nend\n"
                      "rect LightYellow\nend\nrect rgb(240,240,245)\nend\nrect transparent\nend\nrect rgba(9 99 0 / 0)\n"
                      "end\nrect\nend\nrect nonsense\nend\nrect rgb(1,2\nend",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\nrect #00c800\nend rect\nrect #0000c8\nend rect\nrect #0049c8\nend rect\n"
         "rect #c86600\nend rect\nrect #0065c8\nend rect\nrect #c80000\nend rect\nrect #c8c800\nend rect\n"
         "rect\nend rect\nrect\nend rect\nrect\nend rect\nrect\nend rect\nrect\nend rect\nrect\nend rect\n"},
        {"rects of odd colors", SEQ "A->>B: x\nrect hsl(-120, 100%, 50%)\nend\nrect #ff000000\nend\nrect rgb(255, 0, 0, 1, 1)\nend\n"
                                    "rect rgb(255, x, 0)\nend\nrect rgb(255, 0)\nend",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\nrect #0000c8\nend rect\nrect\nend rect\nrect\nend rect\n"
         "rect\nend rect\nrect\nend rect\n"},
        {"rects of titles", SEQ "rect rgb(225, 240, 255) Phase 1: a\nA->>B: x\nend\nrect Aqua b<br>c\nend\nrect d e\nend\n"
                                "rect blue # f\nend",
         "part \"A\"\npart \"B\"\nrect #0064c8 \"Phase 1: a\"\n0 -> 1 \"x\"\nend rect\nrect #00c8c8 \"b|c\"\nend rect\n"
         "rect\nend rect\nrect #0000c8\nend rect\n"},
        {"boxes in a box", SEQ "box a\nparticipant A\nbox b\nparticipant B\nend\nparticipant C\nend",
         "part \"A\"\npart \"B\"\npart \"C\"\nbox 0-0 \"a\"\nbox 1-1 \"b\"\nbox 2-2 \"a\"\n"},
        {"boxes around some known", SEQ "participant A\nparticipant B\nparticipant C\nbox a\nparticipant C\nparticipant B\nend\n"
                                       "box b\nparticipant A\nparticipant B\nend",
         "part \"A\"\npart \"B\"\npart \"C\"\nbox 0-0 \"b\"\nbox 1-2 \"a\"\n"},
        {"a box around some apart", SEQ "participant A\nparticipant B\nparticipant C\nbox red a\nparticipant A\nparticipant C\nend",
         "part \"A\"\npart \"B\"\npart \"C\"\nbox 0-0 \"a\" #c80000\nbox 2-2 \"a\" #c80000\n"},
        {"boxes", SEQ "box Aqua Group A\nparticipant A\nactor B\nend\nbox rgb(255, 200, 200)\nparticipant C\nend\n"
                      "box \"Just <b>a</b> title\"\nparticipant D\nend\nbox transparent Aqua\nparticipant E\nend\n"
                      "box Empty\nend\nparticipant F\nA->>F: x",
         "part \"A\"\nactor \"B\"\npart \"C\"\npart \"D\"\npart \"E\"\npart \"F\"\nbox 0-1 \"Group A\" #00c8c8\n"
         "box 2-2 \"\" #c80000\nbox 3-3 \"Just a title\"\nbox 4-4 \"Aqua\"\n0 -> 5 \"x\"\n"},

        // Numbers, which count every message
        {"numbers", SEQ "A->>B: a\nautonumber\nA->>B: b\nautonumber off\nA->>B: c\nautonumber\nA->>B: d\n"
                        "autonumber 10\nA->>B: e\nautonumber 1 .25\nA->>B: f\nA->>B: g",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\n0 -> 1 #2 \"b\"\n0 -> 1 \"c\"\n0 -> 1 #4 \"d\"\n"
         "0 -> 1 #10 \"e\"\n0 -> 1 #1 \"f\"\n0 -> 1 #1.25 \"g\"\n"},

        {"steps", SEQ "autonumber 10 10\nA->>B: a\nA->>B: b\nautonumber\nA->>B: c\nautonumber 100\nA->>B: d\nA->>B: e",
         "part \"A\"\npart \"B\"\n0 -> 1 #10 \"a\"\n0 -> 1 #20 \"b\"\n0 -> 1 #30 \"c\"\n0 -> 1 #100 \"d\"\n"
         "0 -> 1 #101 \"e\"\n"},
        {"odd numbers", SEQ "autonumber -5 -1\nA->>B: a\nautonumber 1e300\nA->>B: b\nautonumber x\nA->>B: c",
         "part \"A\"\npart \"B\"\n0 -> 1 #1 \"a\"\n0 -> 1 #2 \"b\"\n0 -> 1 #3 \"c\"\n"},

        // Activation, creation and destruction
        {"activation", SEQ "A->>+B: a\nB-->>-A: b\nactivate A\ndeactivate A",
         "part \"A\"\npart \"B\"\n0 -> 1 + \"a\"\n1 --> 0 - \"b\"\non 0\noff 0\n"},
        {"activation after a message", SEQ "activate B\nA->>B: a\nactivate B\nactivate B\nB->>A: b\nactivate B\nA->>A: c\nactivate A",
         "part \"B\"\npart \"A\"\non 0\n1 -> 0 + \"a\"\non 0\n0 -> 1 \"b\"\non 0\n1 -> 1 + \"c\"\n"},
        {"created", SEQ "participant A\ncreate participant B as Bob\nA->>B: a\ncreate actor C\nB->>C: b\n"
                        "create D\nC->>D: c",
         "part \"A\"\npart \"Bob\"\nactor \"C\"\npart \"D\"\n0 -> 1 new \"a\"\n1 -> 2 new \"b\"\n2 -> 3 new \"c\"\n"},
        {"created too late", SEQ "A->>B: a\ncreate participant B\nA->>B: b\ncreate participant C\nC->>A: c\nA->>C: d",
         "part \"A\"\npart \"B\"\npart \"C\"\n0 -> 1 \"a\"\n0 -> 1 \"b\"\n2 -> 0 \"c\"\n0 -> 2 \"d\"\n"},
        {"destroyed", SEQ "A->>B: a\ndestroy B\nA-xB: b\ndestroy A\nA->>C: c",
         "part \"A\"\npart \"B\"\npart \"C\"\n0 -> 1 \"a\"\n0 -x 1 x1 \"b\"\n0 -> 2 x0 \"c\"\n"},
        {"created by itself", SEQ "create participant A\nA->>A: a\nB->>A: b",
         "part \"A\"\npart \"B\"\n0 -> 0 \"a\"\n1 -> 0 \"b\"\n"},
        {"created and destroyed at once", SEQ "create participant B\ndestroy B\nA->>B: a",
         "part \"B\"\npart \"A\"\n1 -> 0 new \"a\"\n"},
        {"destroyed, then deactivated", SEQ "A->>+B: a\ndestroy B\nB->>A: b\ndeactivate B\nA->>A: c",
         "part \"A\"\npart \"B\"\n0 -> 1 + \"a\"\n1 -> 0 x0 \"b\"\noff 1\n0 -> 0 \"c\"\n"},
        {"destroyed too soon", SEQ "A->>B: a\ndestroy B\nA->>B: b\nB->>A: c",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\n0 -> 1 \"b\"\n1 -> 0 x0 \"c\"\n"},
        {"destroyed before a note", SEQ "A->>B: a\ndestroy B\nA-xB: b\nnote over B: c",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\n0 -x 1 \"b\"\nover 1 \"c\"\n"},
        {"destroyed after its last", SEQ "A->>B: a\nB->>A: b\ndestroy B",
         "part \"A\"\npart \"B\"\n0 -> 1 \"a\"\n1 -> 0 x0 \"b\"\n"},

        {"between two known", SEQ "A->>B: x; B->>A: y\nA-xB",
         "part \"A\"\npart \"B\"\n0 -> 1 \"x\"\n1 -> 0 \"y\"\n0 -x 1 \"\"\n"},

        // Reasons
        {"why empty", "", "why: nothing to draw"},
        {"why blank", "\n %% only a comment\n", "why: nothing to draw"},
        {"why no one", SEQ "title x\nloop y\nend", "why: nothing to draw"},
        {"why never", "timeline\n2026 : a", "why: timeline isn't drawn here"},
        {"why any case", "TIMELINE LR:", "why: timeline isn't drawn here"},
        {"why unknown", "sequence\nA->>B: x", "why: no kind of diagram is called sequence"},
        {"why no word", ": x", "why: no kind of diagram is called : x"},
        {"why unclosed", "---\ntitle: x\nsequenceDiagram", "why: no kind of diagram is called ---"},
        {"why after a directive", "%%{init: {}}%% sequenceDiagram\nA->>B: x\ny", "why: line 3: can't read y"},
        {"why a line", "%%{\ninit: {}\n}%%\n" SEQ "A->>B: x\n\nso it goes on, and on, and on, and on, and on",
         "why: line 7: can't read so it goes on, and on, and on, and on, a…"},
        {"why else", SEQ "alt a\nA->>B: x\nend\nelse b\nA->>B: y\nend", "why: line 5: no block is open for else"},
        {"why and", SEQ "rect red\nA->>B: x\nAnd y\nend", "why: line 4: no block is open for And"},
        {"why a link", SEQ "participant A\nlink A", "why: line 3: can't read link A"},
        {"why an edge", SEQ "A-- text -->B", "why: line 2: can't read A-- text -->B"},
        {"why an edge of pipes", SEQ "participant A\nparticipant B\nA-->|text|B", "why: line 4: can't read A-->|text|B"},
        {"why an edge of dots", SEQ "A-. text .->B", "why: line 2: can't read A-. text .->B"},
        {"why an edge without", SEQ "A-.->B", "why: line 2: can't read A-.->B"},
        {"why no arrow", SEQ "A-xB", "why: line 2: can't read A-xB"},
        {"why no from", SEQ "->>B: x", "why: line 2: no name before the arrow"},
        {"why no to", SEQ "A->>: x", "why: line 2: no name after the arrow"},
        {"why two signs", SEQ "A->>+-B: x", "why: line 2: can't read A->>+-B: x"},
        {"why three heads", SEQ "A->>>B: x", "why: line 2: can't read A->>>B: x"},
        {"why long", SEQ "A---->B: x", "why: line 2: can't read A---->B: x"},
        {"why a chain", SEQ "A->>B->>C: x", "why: line 2: can't read A->>B->>C: x"},
        {"why two names", SEQ "A->>B, C: x", "why: line 2: can't read A->>B, C: x"},
        {"why backward", SEQ "A<-xB: x", "why: line 2: can't read A<-xB: x"},
        {"why a colon", SEQ "participant C: Client", "why: line 2: can't read participant C: Client"},
        {"why no colon", SEQ "A->>B: x\nA->>B Hello", "why: line 3: no : in A->>B Hello"},
        {"why note over an arrow", SEQ "note over A->>B: x", "why: line 2: can't read note over A->>B: x"},
        {"why note", SEQ "note over A", "why: line 2: no : in the note"},
        {"why note of no one", SEQ "note over : x", "why: line 2: the note is by no one"},
        {"why note beside", SEQ "note left A: x", "why: line 2: a note is over, left of or right of someone"},
        {"why note where", SEQ "note by A: x", "why: line 2: a note is over, left of or right of someone"},
        {"why a ;", SEQ "participant A; the client\nA->>B: x", "why: line 2: can't read participant A; the client"},
        {"why a ; after a name", SEQ "A->>B; foo: x", "why: line 2: can't read A->>B; foo: x"},
        {"why participant", SEQ "participant", "why: line 2: a participant without a name"},
        {"why activate", SEQ "A->>B: x\nactivate", "why: line 3: activate names no one"},
        {"why description", SEQ "accDescr {\na\nb\n}\n%% c\nx", "why: line 7: can't read x"},
        {"why unended", SEQ "accDescr {\nA->>B: x", "why: line 2: no } for its {"},
        {"why unended too", SEQ "participant A@{ \"type\": \"actor\"\nA->>B: x", "why: line 2: no } for its {"},
        {"why fishbone", "ishikawa-beta\n  a", "why: ishikawa-beta isn't drawn here"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "diagram ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }

    static struct { Str name, src, want; } const names[] = {
        {"people", SEQ "participant A as Ann<br>Lee\nA->>B: x", "Sequence diagram, 2 participants: Ann Lee, B"},
        {"person", SEQ "A->>A: x", "Sequence diagram, 1 participant: A"},
        {"title", SEQ "title Été à la plage\nA->>B: x", "Été à la plage"},
        {"accessible", SEQ "title T\naccTitle: Log in\naccDescr: How one logs in\nA->>B: x", "Log in. How one logs in"},
        {"description on a line", SEQ "accDescr { a; loop b }\nA->>A: x; accTitle: c", "c. a; loop b"},
        {"description", SEQ "accDescr {\n  Over\n  lines; two }\nA->>B: x",
         "Sequence diagram, 2 participants: A, B. Over lines; two"},
        {"long", SEQ "accTitle: aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa "
                     "aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa "
                     "aaaaaaaaa aaaaaaaaa aaaaaaaa é z\nA->>B: x",
         "aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa "
         "aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa aaaaaaaaa "
         "aaaaaaaaa aaaaaaaaa aaaaaaaa …"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "diagram name ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
    #undef SEQ
}

// Source of n lines, each line with its number after it, then end.
static Str dgmany(Arena *a, Str line, i32 n, Str end = {})
{
    Buf b(a, 1<<12);
    print(&b, "sequenceDiagram\n");
    for (i32 i = 0; i < n; i++) {
        print(&b, line);
        print(&b, (i64)i);
        putbyte(&b, '\n');
    }
    print(&b, end);
    return finish(&b);
}

static f32 dgwide(void *, i32, f32 scale, Str s)  // an M is wider than any wrap
{
    f32 w = 0;
    for (iz i = 0; i < s.len; i++) {
        w += s[i]=='M' ? 600.0f : 6.0f;
    }
    return w*scale;
}

static void test_diagramlimits(Test *t)
{
    Str large = "why: too large to draw";
    struct { Str name, line; i32 n; Str end; b32 ok; } cases[] = {
        {"participants",      "participant p", 100, {},               1},
        {"too many",          "participant p", 101, {},               0},
        {"participants said", "a->>p",         100, {},               0},
        {"rows",              "a->>b:",        1000, {},              1},
        {"too many rows",     "a->>b:",        1001, {},              0},
        {"open blocks",       "loop ",         1000, "participant a", 1},
        {"too many blocks",   "loop ",         1001, "participant a", 0},
        {"boxes",             "box ",          100, "participant a",  1},
        {"too many boxes",    "box ",          101, "participant a",  0},
        {"stray ends",        "end\nend\nend\n%%", 2000, "participant a", 1},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a   = t->perm;
        Str   got = dgparsed(&a, dgmany(&a, cases[i].line, cases[i].n, cases[i].end));
        Str   n   = concat(&a, "diagram limit ", cases[i].name);
        expect(t, n, startswith(got, "why: ") ? got : Str("drawn"), cases[i].ok ? Str("drawn") : large);
    }

    Arena a   = t->perm;
    Str   src = {alloc<u8>(&a, DG_SRCMAX+1), DG_SRCMAX+1};
    for (iz i = 0; i < src.len; i++) {
        src.data[i] = ' ';
    }
    Str head = "sequenceDiagram\na->>b: x";
    copybytes(src.data, head.data, head.len);
    expect(t, "diagram limit bytes", dgparsed(&a, takehead(src, DG_SRCMAX)),
           "part \"a\"\npart \"b\"\n0 -> 1 \"x\"\n");
    expect(t, "diagram limit bytes over", dgparsed(&a, src), large);

    // Notes over all of 100, which cut every lifeline
    a = t->perm;
    Buf n(&a, 1<<12);
    print(&n, dgmany(&a, "participant p", 100));
    for (i32 i = 0; i < 300; i++) {
        print(&n, "note over p0,p99: x\n");
    }
    expect(t, "diagram limit items", dgscenestr(&a, finish(&n), 0), "not drawn: too large to draw\n");

    // Lines a label asks for: 32, the last with an ellipsis if there was more
    Buf b(&a, 1<<10);
    Buf w(&a, 1<<10);
    print(&b, "sequenceDiagram\nparticipant a as x");
    print(&w, "part \"x");
    for (i32 i = 1; i < 40; i++) {
        print(&b, "<br>y");
        print(&w, i<32 ? Str("|y") : i==32 ? Str("…\"\n") : Str(""));
    }
    expect(t, "diagram limit lines", dgparsed(&a, finish(&b)), finish(&w));
    a = t->perm;
    b = Buf(&a, 1<<10);
    print(&b, "sequenceDiagram\nparticipant a as x");
    for (i32 i = 1; i < 32; i++) {
        print(&b, "<br>y");
    }
    print(&b, " <br> ");
    Str all = dgparsed(&a, finish(&b));
    expect(t, "diagram limit lines all", cuthead(all, all.len-6), "|y|y\"\n");

    // In too little room, a reason, whichever allocation it is
    Str s = "sequenceDiagram\ntitle x\nbox a\nparticipant b\nend\nb->>c: d\naccDescr: e";
    i32 whys = 0;
    for (iz n = 0; n < 1<<11; n += 16) {
        Arena    p   = a;
        Arena    s1  = carve(&p, 1<<20);
        Arena    s2  = carve(&p, 1<<20);
        Arena    sm  = carve(&p, n);
        Str      why = {};
        Diagram *d   = diagramparse(&sm, s1, s, &why);
        whys += !d;
        if (!d && !(why=="too large to draw") && !(why=="too much data")) {
            expect(t, "diagram small perm", why, "too large to draw");
        }
        ChartMeasure m = chartfixed();
        ChartScene   r = {};
        r = d ? diagramscene(&sm, s2, d, 300, 1, &m) : r;
        if (d && !r.len && !(r.why=="too large to draw")) {
            expect(t, "diagram small perm scene", r.why, "too large to draw");
        }
    }
    expect(t, "diagram small perms", istr(&a, whys>8 && whys<100), "1");
    i32 drawn = 0;
    for (iz n = 1<<8; n < 1<<20; n *= 2) {
        Arena    p   = a;
        Arena    s1  = carve(&p, 1<<20);
        Arena    s2  = carve(&p, n);
        Str      why = {};
        Diagram *d   = diagramparse(&p, s2, s, &why);
        if (!d) {
            expect(t, "diagram small scratch", why, "too large to draw");
        }
        ChartMeasure m = chartfixed();
        ChartScene   r = diagramscene(&p, s2, diagramparse(&p, s1, s, &why), 300, 1, &m);
        if (!r.len) {
            expect(t, "diagram small scratch scene", r.why, "too large to draw");
        }
        drawn += r.len > 0;
    }
    expect(t, "diagram small scratches", istr(&a, drawn>4 && drawn<10), "1");

    // The title of a box in 50 pieces, as others are between them, with a
    // line for each of its bytes in each
    a = t->perm;
    b = Buf(&a, 1<<14);
    print(&b, "sequenceDiagram\n");
    for (i32 i = 0; i < 100; i++) {
        print(&b, "participant p");
        print(&b, (i64)i);
        print(&b, " as i\n");
    }
    print(&b, "box ");
    for (i32 i = 0; i < 360; i++) {
        putbyte(&b, 'M');
    }
    for (i32 i = 0; i < 100; i += 2) {
        print(&b, "\nparticipant p");
        print(&b, (i64)i);
    }
    Str      why  = {};
    Diagram *d    = diagramparse(&a, carve(&a, 1<<20), finish(&b), &why);
    i32      none = 0;
    drawn = 0;
    for (iz n = 1<<16; n < 1<<23; n += n/4) {
        Arena        p  = a;
        Arena        s1 = carve(&p, n);
        ChartMeasure m  = chartfixed();
        m.width = dgwide;
        ChartScene r = diagramscene(&p, s1, d, 0, 1, &m);
        drawn += r.len > 0;
        none  += !r.len;
    }
    expect(t, "diagram small scratches, a title in pieces", istr(&a, drawn>1 && none>4), "1");
}

static void test_diagramscene(Test *t)
{
    // A name is 5 or 3 glyphs, each 6 wide, its box 50 at least; the
    // message's text is 11 of them and asks 12 either side of it
    Arena a = t->perm;
    expect(t, "diagram scene", dgscenestr(&a, "sequenceDiagram\nAlice->>Bob: Hello there\nBob--)Alice: Hi", 400),
           "chart 142x124 plot 0,0 142,124 any\n"
           "name \"Sequence diagram, 2 participants: Alice, Bob\"\n"
           "seg 26,27 26,97 w1 dim@0.7\n"
           "seg 116,27 116,97 w1 dim@0.7\n"
           "rect 1,1 51,27 r2 dim@0.12\n"
           "rect 1,1 51,27 r2 w1 dim\n"
           "text 26,14 \"Alice\" text center middle text\n"
           "rect 1,97 51,123 r2 dim@0.12\n"
           "rect 1,97 51,123 r2 w1 dim\n"
           "text 26,110 \"Alice\" text center middle text\n"
           "rect 91,1 141,27 r2 dim@0.12\n"
           "rect 91,1 141,27 r2 w1 dim\n"
           "text 116,14 \"Bob\" text center middle text\n"
           "rect 91,97 141,123 r2 dim@0.12\n"
           "rect 91,97 141,123 r2 w1 dim\n"
           "text 116,110 \"Bob\" text center middle text\n"
           "poly 3 116,54 108,58 108,50 dim\n"
           "seg 26,54 110,54 w1.2 dim\n"
           "text 71,46 \"Hello there\" small center middle text\n"
           "path 3 33,77 26,81 33,85 w1.3 dim\n"
           "seg 116,81 26,81 w1.2 dash4 dim\n"
           "text 71,73 \"Hi\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene blocks", dgscenestr(&a,
           "sequenceDiagram\n" "alt is a\n" "rect rgb(200, 220, 255)\n" "A->>B: x\n"
           "end\n" "else is b\n" "B-->>A: y\n" "end\n", 400),
           "chart 116x200 plot 0,0 116,200 any\n"
           "name \"Sequence diagram, 2 participants: A, B\"\n"
           "rect 12,69 104,104 #0049c8@0.12\n"
           "rect 12,69 104,104 w1 hue#0049c8\n"
           "seg 26,27 26,45 w1 dim@0.7\n"
           "seg 26,58 26,115 w1 dim@0.7\n"
           "seg 26,126 26,173 w1 dim@0.7\n"
           "seg 90,27 90,173 w1 dim@0.7\n"
           "rect 1,1 51,27 r2 dim@0.12\n"
           "rect 1,1 51,27 r2 w1 dim\n"
           "text 26,14 \"A\" text center middle text\n"
           "rect 1,173 51,199 r2 dim@0.12\n"
           "rect 1,173 51,199 r2 w1 dim\n"
           "text 26,186 \"A\" text center middle text\n"
           "rect 65,1 115,27 r2 dim@0.12\n"
           "rect 65,1 115,27 r2 w1 dim\n"
           "text 90,14 \"B\" text center middle text\n"
           "rect 65,173 115,199 r2 dim@0.12\n"
           "rect 65,173 115,199 r2 w1 dim\n"
           "text 90,186 \"B\" text center middle text\n"
           "rect 4,45 32,58 dim@0.12\n"
           "rect 4,45 112,163 w1 dim@0.7\n"
           "seg 32,45 32,58 w1 dim@0.7\n"
           "seg 4,58 32,58 w1 dim@0.7\n"
           "text 9,51.5 \"alt\" small left middle text\n"
           "text 38,51.5 \"is a\" small left middle text\n"
           "poly 3 90,88 82,92 82,84 dim\n"
           "seg 26,88 84,88 w1.2 dim\n"
           "text 58,80 \"x\" small center middle text\n"
           "seg 4,114 112,114 w1 dash4 dim@0.7\n"
           "text 10,121 \"is b\" small left middle text\n"
           "poly 3 26,147 34,143 34,151 dim\n"
           "seg 90,147 32,147 w1.2 dash4 dim\n"
           "text 58,139 \"y\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene area's title", dgscenestr(&a,
           "sequenceDiagram\n" "rect red abc\n" "A->>B: x\n" "end\n", 400),
           "chart 116x131 plot 0,0 116,131 any\n"
           "name \"Sequence diagram, 2 participants: A, B\"\n"
           "rect 12,45 104,94 #c80000@0.12\n"
           "rect 12,45 104,94 w1 hue#c80000\n"
           "text 18,51.5 \"abc\" small left middle text\n"
           "seg 26,27 26,45 w1 dim@0.7\n"
           "seg 26,58 26,104 w1 dim@0.7\n"
           "seg 90,27 90,104 w1 dim@0.7\n"
           "rect 1,1 51,27 r2 dim@0.12\n"
           "rect 1,1 51,27 r2 w1 dim\n"
           "text 26,14 \"A\" text center middle text\n"
           "rect 1,104 51,130 r2 dim@0.12\n"
           "rect 1,104 51,130 r2 w1 dim\n"
           "text 26,117 \"A\" text center middle text\n"
           "rect 65,1 115,27 r2 dim@0.12\n"
           "rect 65,1 115,27 r2 w1 dim\n"
           "text 90,14 \"B\" text center middle text\n"
           "rect 65,104 115,130 r2 dim@0.12\n"
           "rect 65,104 115,130 r2 w1 dim\n"
           "text 90,117 \"B\" text center middle text\n"
           "poly 3 90,78 82,82 82,74 dim\n"
           "seg 26,78 84,78 w1.2 dim\n"
           "text 58,70 \"x\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene notes", dgscenestr(&a,
           "sequenceDiagram\n" "actor A\n" "A->>A: self\n" "note left of A: l\n"
           "note right of A: r\n" "note over A,B: both<br>lines\n", 400),
           "chart 121x200 plot 0,0 121,200 any\n"
           "name \"Sequence diagram, 2 participants: A, B\"\n"
           "seg 31,27 31,133 w1 dim@0.7\n"
           "seg 31,161 31,173 w1 dim@0.7\n"
           "seg 95,27 95,133 w1 dim@0.7\n"
           "seg 95,161 95,173 w1 dim@0.7\n"
           "rect 6,1 56,27 r12 dim@0.12\n"
           "rect 6,1 56,27 r12 w1 dim\n"
           "text 31,14 \"A\" text center middle text\n"
           "rect 6,173 56,199 r12 dim@0.12\n"
           "rect 6,173 56,199 r12 w1 dim\n"
           "text 31,186 \"A\" text center middle text\n"
           "rect 70,1 120,27 r2 dim@0.12\n"
           "rect 70,1 120,27 r2 w1 dim\n"
           "text 95,14 \"B\" text center middle text\n"
           "rect 70,173 120,199 r2 dim@0.12\n"
           "rect 70,173 120,199 r2 w1 dim\n"
           "text 95,186 \"B\" text center middle text\n"
           "poly 3 31,55 39,51 39,59 dim\n"
           "path 9 31,45 41,45 43.5,45.7 45.3,47.5 46,50 45.3,52.5 43.5,54.3 41,55 37,55 w1.2 dim\n"
           "text 51,47 \"self\" small left middle text\n"
           "rect 1,73 21,91 r2 #c8a000@0.18\n"
           "rect 1,73 21,91 r2 w1 hue#c8a000\n"
           "text 11,82 \"l\" small center middle text\n"
           "rect 41,103 61,121 r2 #c8a000@0.18\n"
           "rect 41,103 61,121 r2 w1 hue#c8a000\n"
           "text 51,112 \"r\" small center middle text\n"
           "rect 16,133 110,161 r2 #c8a000@0.18\n"
           "rect 16,133 110,161 r2 w1 hue#c8a000\n"
           "text 63,142 \"both\" small center middle text\n"
           "text 63,152 \"lines\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene numbers", dgscenestr(&a,
           "sequenceDiagram\n" "autonumber\n" "A->>+B: a\n" "B-xB: b\n" "B<<->>-A: c\n"
           "A-)B: d\n", 400),
           "chart 121x181 plot 0,0 121,181 any\n"
           "name \"Sequence diagram, 2 participants: A, B\"\n"
           "seg 26,27 26,154 w1 dim@0.7\n"
           "seg 90,27 90,54 w1 dim@0.7\n"
           "seg 90,111 90,154 w1 dim@0.7\n"
           "rect 86,54 94,111 bg\n"
           "rect 86,54 94,111 dim@0.25\n"
           "seg 86,54 86,111 w1 dim\n"
           "seg 94,54 94,111 w1 dim\n"
           "seg 86,54 94,54 w1 dim\n"
           "seg 86,111 94,111 w1 dim\n"
           "rect 1,1 51,27 r2 dim@0.12\n"
           "rect 1,1 51,27 r2 w1 dim\n"
           "text 26,14 \"A\" text center middle text\n"
           "rect 1,154 51,180 r2 dim@0.12\n"
           "rect 1,154 51,180 r2 w1 dim\n"
           "text 26,167 \"A\" text center middle text\n"
           "rect 65,1 115,27 r2 dim@0.12\n"
           "rect 65,1 115,27 r2 w1 dim\n"
           "text 90,14 \"B\" text center middle text\n"
           "rect 65,154 115,180 r2 dim@0.12\n"
           "rect 65,154 115,180 r2 w1 dim\n"
           "text 90,167 \"B\" text center middle text\n"
           "poly 3 86,54 78,58 78,50 dim\n"
           "seg 26,54 80,54 w1.2 dim\n"
           "text 56,46 \"a\" small center middle text\n"
           "rect 18,46 34,62 r8 dim\n"
           "text 26,54 \"1\" small x0.86 center middle bg\n"
           "seg 102,78 94,86 w1.5 dim\n"
           "seg 102,86 94,78 w1.5 dim\n"
           "path 9 94,72 104,72 106.5,72.7 108.3,74.5 109,77 108.3,79.5 106.5,81.3 104,82 94,82 w1.2 dim\n"
           "text 114,74 \"b\" small left middle text\n"
           "rect 86,64 102,80 r8 dim\n"
           "text 94,72 \"2\" small x0.86 center middle bg\n"
           "poly 3 78,111 70,115 70,107 dim\n"
           "poly 3 26,111 34,107 34,115 dim\n"
           "seg 72,111 32,111 w1.2 dim\n"
           "text 56,103 \"c\" small center middle text\n"
           "rect 78,103 94,119 r8 dim\n"
           "text 86,111 \"3\" small x0.86 center middle bg\n"
           "path 3 83,134 90,138 83,142 w1.3 dim\n"
           "seg 26,138 90,138 w1.2 dim\n"
           "text 58,130 \"d\" small center middle text\n"
           "rect 18,130 34,146 r8 dim\n"
           "text 26,138 \"4\" small x0.86 center middle bg\n");
    a = t->perm;
    expect(t, "diagram scene created", dgscenestr(&a,
           "sequenceDiagram\n" "title T\n" "box Aqua Group\n" "participant A\n" "end\n"
           "create actor B as Bob\n" "A->>B: hi\n" "destroy B\n" "B-xA: bye\n", 400),
           "chart 122x177 plot 0,0 122,177 any\n"
           "name \"T\"\n"
           "rect 1,21 63,176 #00c8c8@0.12\n"
           "seg 1,21 63,21 w1 hue#00c8c8\n"
           "seg 1,176 63,176 w1 hue#00c8c8\n"
           "seg 1,21 1,176 w1 hue#00c8c8\n"
           "seg 63,21 63,115 w1 hue#00c8c8\n"
           "seg 63,125 63,176 w1 hue#00c8c8\n"
           "text 32,28 \"Group\" small center middle text\n"
           "text 1,7 \"T\" bold left middle text\n"
           "seg 32,63 32,144 w1 dim@0.7\n"
           "seg 96,103 96,128 w1 dim@0.7\n"
           "rect 7,37 57,63 r2 dim@0.12\n"
           "rect 7,37 57,63 r2 w1 dim\n"
           "text 32,50 \"A\" text center middle text\n"
           "rect 7,144 57,170 r2 dim@0.12\n"
           "rect 7,144 57,170 r2 w1 dim\n"
           "text 32,157 \"A\" text center middle text\n"
           "rect 71,77 121,103 r12 dim@0.12\n"
           "rect 71,77 121,103 r12 w1 dim\n"
           "text 96,90 \"Bob\" text center middle text\n"
           "seg 90,122 102,134 w1.8 dim\n"
           "seg 90,134 102,122 w1.8 dim\n"
           "poly 3 71,90 63,94 63,86 dim\n"
           "seg 32,90 65,90 w1.2 dim\n"
           "text 51.5,82 \"hi\" small center middle text\n"
           "seg 40,124 32,132 w1.5 dim\n"
           "seg 40,132 32,124 w1.5 dim\n"
           "seg 96,128 32,128 w1.2 dim\n"
           "text 64,120 \"bye\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene shrunk", dgscenestr(&a,
           "sequenceDiagram\n" "Alice->>Bob: Hello there\n", 60),
           "chart 60x41 plot 0,0 60,41\n"
           "name \"Sequence diagram, 2 participants: Alice, Bob\"\n"
           "seg 11,11.4 11,29.6 w0.4 dim@0.7\n"
           "seg 49,11.4 49,29.6 w0.4 dim@0.7\n"
           "rect 0.4,0.4 21.5,11.4 r0.8 dim@0.12\n"
           "rect 0.4,0.4 21.5,11.4 r0.8 w0.4 dim\n"
           "text 11,5.9 \"Alice\" text x0.42 center middle text\n"
           "rect 0.4,29.6 21.5,40.6 r0.8 dim@0.12\n"
           "rect 0.4,29.6 21.5,40.6 r0.8 w0.4 dim\n"
           "text 11,35.1 \"Alice\" text x0.42 center middle text\n"
           "rect 38.5,0.4 59.6,11.4 r0.8 dim@0.12\n"
           "rect 38.5,0.4 59.6,11.4 r0.8 w0.4 dim\n"
           "text 49,5.9 \"Bob\" text x0.42 center middle text\n"
           "rect 38.5,29.6 59.6,40.6 r0.8 dim@0.12\n"
           "rect 38.5,29.6 59.6,40.6 r0.8 w0.4 dim\n"
           "text 49,35.1 \"Bob\" text x0.42 center middle text\n"
           "poly 3 49,22.8 45.6,24.5 45.6,21.1 dim\n"
           "seg 11,22.8 46.5,22.8 w0.5 dim\n"
           "text 30,19.4 \"Hello there\" small x0.42 center middle text\n");
    a = t->perm;
    expect(t, "diagram scene odd", dgscenestr(&a,
           "sequenceDiagram\n" "autonumber 1.5\n" "box One\n" "participant A\n" "end\n"
           "A->>+A: x\n" "A<<-->>+A: y\n" "destroy A\n" "B-xA: z\n", 400),
           "chart 122x179 plot 0,0 122,179 any\n"
           "name \"Sequence diagram, 2 participants: A, B\"\n"
           "rect 1,1 63,178 dim@0.05\n"
           "seg 1,1 63,1 w1 dim@0.7\n"
           "seg 1,178 63,178 w1 dim@0.7\n"
           "seg 1,1 1,178 w1 dim@0.7\n"
           "seg 63,1 63,88 w1 dim@0.7\n"
           "seg 63,98 63,117 w1 dim@0.7\n"
           "seg 63,127 63,178 w1 dim@0.7\n"
           "text 32,8 \"One\" small center middle dim\n"
           "seg 32,43 32,71 w1 dim@0.7\n"
           "seg 96,43 96,146 w1 dim@0.7\n"
           "rect 28,71 36,130 bg\n"
           "rect 28,71 36,130 dim@0.25\n"
           "seg 28,71 28,130 w1 dim\n"
           "seg 36,71 36,130 w1 dim\n"
           "seg 28,71 36,71 w1 dim\n"
           "seg 28,130 36,130 w1 dim\n"
           "rect 32,101 40,130 bg\n"
           "rect 32,101 40,130 dim@0.25\n"
           "seg 32,101 32,130 w1 dim\n"
           "seg 40,101 40,130 w1 dim\n"
           "seg 32,101 40,101 w1 dim\n"
           "seg 32,130 40,130 w1 dim\n"
           "rect 7,17 57,43 r2 dim@0.12\n"
           "rect 7,17 57,43 r2 w1 dim\n"
           "text 32,30 \"A\" text center middle text\n"
           "seg 26,124 38,136 w1.8 dim\n"
           "seg 26,136 38,124 w1.8 dim\n"
           "rect 71,17 121,43 r2 dim@0.12\n"
           "rect 71,17 121,43 r2 w1 dim\n"
           "text 96,30 \"B\" text center middle text\n"
           "rect 71,146 121,172 r2 dim@0.12\n"
           "rect 71,146 121,172 r2 w1 dim\n"
           "text 96,159 \"B\" text center middle text\n"
           "poly 3 36,71 44,67 44,75 dim\n"
           "path 8 32,61 42,61 44.5,61.7 46.3,63.5 47,66 46.3,68.5 44.5,70.3 42,71 w1.2 dim\n"
           "text 52,63 \"x\" small left middle text\n"
           "rect 21.3,53 42.7,69 r8 dim\n"
           "text 32,61 \"1.5\" small x0.86 center middle bg\n"
           "poly 3 40,101 48,97 48,105 dim\n"
           "poly 3 46.7,91 54.7,87 54.7,95 dim\n"
           "path 9 52.7,91 55.7,91 58.2,91.7 60,93.5 60.7,96 60,98.5 58.2,100.3 55.7,101 46,101 w1.2 dash4 dim\n"
           "text 65.7,93 \"y\" small left middle text\n"
           "rect 25.3,83 46.7,99 r8 dim\n"
           "text 36,91 \"2.5\" small x0.86 center middle bg\n"
           "seg 96,130 40,130 w1.2 dim\n"
           "text 68,122 \"z\" small center middle text\n"
           "rect 85.3,122 106.7,138 r8 dim\n"
           "text 96,130 \"3.5\" small x0.86 center middle bg\n");
    a = t->perm;
    // A row's boxes are as high as the highest name in it, at the foot too
    expect(t, "diagram scene names", dgscenestr(&a,
           "sequenceDiagram\nparticipant A as Some rather long name\nA->>B: x\n", 180),
           "chart 152x121 plot 0,0 152,121\n"
           "name \"Sequence diagram, 2 participants: Some rather long name, B\"\n"
           "seg 44,39 44,82 w1 dim@0.7\n"
           "seg 126,39 126,82 w1 dim@0.7\n"
           "rect 1,1 87,39 r2 dim@0.12\n"
           "rect 1,1 87,39 r2 w1 dim\n"
           "text 44,14 \"Some rather\" text center middle text\n"
           "text 44,26 \"long name\" text center middle text\n"
           "rect 1,82 87,120 r2 dim@0.12\n"
           "rect 1,82 87,120 r2 w1 dim\n"
           "text 44,95 \"Some rather\" text center middle text\n"
           "text 44,107 \"long name\" text center middle text\n"
           "rect 101,1 151,39 r2 dim@0.12\n"
           "rect 101,1 151,39 r2 w1 dim\n"
           "text 126,20 \"B\" text center middle text\n"
           "rect 101,82 151,120 r2 dim@0.12\n"
           "rect 101,82 151,120 r2 w1 dim\n"
           "text 126,101 \"B\" text center middle text\n"
           "poly 3 126,66 118,70 118,62 dim\n"
           "seg 44,66 120,66 w1.2 dim\n"
           "text 85,58 \"x\" small center middle text\n");
    a = t->perm;
    expect(t, "diagram scene kinds", dgscenestr(&a, "gantt\n", 400), "not drawn: nothing to draw\n");
}

// Where a sequence's lifelines and bars are, in units, and its size: "x 0
// 64, 116x154 | 1 53-80 | 1 ends 80", the bar of participant 1 and its
// end; then its blocks' sides, "| in -14 78". In a width, only its size
// and lines of text: "90x143.3, 16 lines".
static Str dglaid(Arena *a, Str src, f32 width)
{
    Arena        s   = carve(a, 1<<22);
    Str          why = {};
    ChartMeasure m   = chartfixed();
    Diagram     *d   = diagramparse(a, s, concat(a, "sequenceDiagram\n", src), &why);
    if (!d) {
        return why;
    }
    ChartScene r = diagramscene(a, s, d, width, 1, &m);
    DgFont     f = dgfont(&s, &m, 1, 1);
    SeqLayout  l = seqlayout(&s, &f, d, DG_WRAPMAX);
    Buf b(a, 256);
    for (i32 i = 0; i<d->nparts && !(width>0); i++) {
        print(&b, i ? Str(" ") : Str("x "));
        printscenef(&b, l.cols[i].x);
    }
    print(&b, width>0 ? Str("") : Str(", "));
    printscenef(&b, r.w);
    putbyte(&b, 'x');
    printscenef(&b, r.h);
    for (i32 i = 0; i<l.nacts && !(width>0); i++) {
        print(&b, " | ");
        print(&b, (i64)l.acts[i].part);
        putbyte(&b, ' ');
        printscenef(&b, l.acts[i].y0);
        putbyte(&b, '-');
        printscenef(&b, l.acts[i].y1);
    }
    for (i32 i = 0; i<d->nparts && !(width>0); i++) {
        if (l.cols[i].gone) {
            print(&b, " | ");
            print(&b, (i64)i);
            print(&b, " ends ");
            printscenef(&b, l.cols[i].foot);
        }
    }
    for (i32 i = 0; i<d->nevents && !(width>0); i++) {
        if (d->events[i].kind == SQ_OPEN) {
            print(&b, " | in ");
            printscenef(&b, l.at[i].x0);
            putbyte(&b, ' ');
            printscenef(&b, l.at[i].x1);
        }
    }
    if (width > 0) {
        i64 lines = 0;
        for (iz i = 0; i < r.len; i++) {
            lines += r.items[i].kind == CI_TEXT;
        }
        print(&b, ", ");
        print(&b, lines);
        print(&b, " lines");
    }
    return finish(&b);
}

// Worked out by hand: a glyph is 6 wide, a line of text 10 high and one
// of a name 12; a name's box is at least 50 wide, 14 higher than it, and
// 14 from the next one. All of it is in a margin of 1.
static void test_diagramlayout(Test *t)
{
    #define TEN "abcdefghij"
    #define TWELVE "abcdefghi abcdefghi abcdefghi abcdefghi abcdefghi abcdefghi " \
                   "abcdefghi abcdefghi abcdefghi abcdefghi abcdefghi abcdefghi"
    #define SEVEN(s) s s s s s s s
    static struct { Str name, src; f32 width; Str want; } const cases[] = {
        // Its box and the next: 25 + 14 + 25. 12 below the boxes and 15
        // to its line, 12 and 4 more to those at the foot
        {"message", "A->>B: x", 0, "x 0 64, 116x97"},
        {"message's text", "A->>B: " TEN, 0, "x 0 84, 136x97"},
        {"text between bars", "activate A\nactivate B\nA->>B: " TEN, 0,
         "x 0 92, 144x97 | 0 38-65 | 1 38-65"},
        {"text between numbers", "autonumber 1000\nA->>B: " TEN, 0, "x 0 114.6, 166.6x97"},
        {"text to a new box", "participant A\ncreate participant B as " TEN "\nA->>B: " TEN, 0,
         "x 0 124, 191x108"},
        {"new box is high", "participant A\ncreate participant B as b<br>b<br>b\nA->>B", 0,
         "x 0 64, 116x156"},
        {"bar below a new box", "participant A\ncreate participant B\nA->>B: x\nactivate B", 0,
         "x 0 64, 116x108 | 1 66-76"},
        {"self message", "A->>A: " TEN "\nA->>B", 0, "x 0 86, 138x120"},
        {"self message between bars", "activate A\nactivate B\nA->>A: " TEN, 0,
         "x 0 94, 146x100 | 0 38-68 | 1 38-68"},
        {"self message at the edge", "A->>A: " TEN TEN, 0, "x 0, 167x100"},
        {"self message past its number", "autonumber 1000000.5\nA->>A: " TEN "\nA->>B", 0,
         "x 0 101.2, 154.4x120"},
        {"nested bars", "A->>+B: x\nB->>+B: y\nB-->>-B: z\nB-->>-A: w", 0,
         "x 0 64, 125x184 | 1 53-140 | 1 81-111"},
        {"note", "participant A\nnote over B: " TEN TEN "\nparticipant C", 0,
         "x 0 75 150, 202x100"},
        {"note between bars", "activate A\nparticipant B\nactivate C\nnote over B: " TEN TEN, 0,
         "x 0 79 158, 210x100 | 0 38-68 | 2 38-68"},
        {"note on the left", "activate A\nactivate A\nnote left of B: " TEN, 0,
         "x 0 100, 152x100 | 0 38-68 | 0 38-68"},
        {"note on the right", "activate A\nactivate B\nnote right of A: " TEN, 0,
         "x 0 100, 152x100 | 0 38-68 | 1 38-68"},
        {"notes at the edges", "note left of A: " TEN "\nnote right of A: " TEN, 0, "x 0, 170x130"},
        {"note over two", "note over A,B: " TEN TEN TEN, 0, "x 0 164, 216x100"},
        {"box's title", "box " TEN TEN TEN "\nparticipant A\nparticipant B\nend", 0,
         "x 0 130, 194x92"},
        {"box's title over one", "box " TEN TEN "\nparticipant A\nend\nparticipant B", 0,
         "x 0 99, 192x92"},
        {"title", "title " TEN TEN TEN "\nparticipant A", 0, "x 0, 182x90"},
        {"block's label", "loop " TEN TEN "\nA->>A\nend", 0, "x 0, 179x134 | in -14 152"},
        {"else's label", "alt a\nA->>A\nelse " TEN TEN TEN "\nend", 0, "x 0, 205x156 | in -14 178"},
        // Its sides are 14 from its lifelines, or 8 past its text, where
        // the next lifeline is 6 more away, for each block around that
        {"block", "loop a\nA->>B: x\nend\nB->>C", 0, "x 0 64 128, 180x151 | in -14 78"},
        {"block of a self message", "A->>B\nloop a\nB->>B: " TEN "\nend\nB->>C", 0,
         "x 0 64 158, 210x174 | in 50 152"},
        {"block in one, of the same", "loop a\nopt b\nB->>B: " TEN "\nend\nend\nB->>C", 0,
         "x 0 102, 154x188 | in -22 96 | in -14 88"},
        {"block in one of more", "loop a\nopt b\nB->>B: " TEN "\nend\nB->>C\nend", 0,
         "x 0 94, 146x188 | in -22 108 | in -14 88"},
        {"block of a note on the right", "activate A\nopt a\nnote right of A: " TEN "\nend\nA->>B", 0,
         "x 0 104, 156x154 | 0 38-122 | in -14 96"},
        {"block of a note on the left", "A->>+B\nopt a\nnote left of B: " TEN "\nend", 0,
         "x 0 100, 152x154 | 1 46-122 | in 8 114"},
        {"block of two and a note on the left", "participant A\nloop a\nnote left of B: " TEN "\nB->>C\nend", 0,
         "x 0 100 164, 216x154 | in 8 178"},
        {"block of a note over one", "participant A\nopt a\nnote over B: " TEN TEN "\nend\nB->>C", 0,
         "x 0 83 166, 218x154 | in 8 158"},
        // Against a lifeline, or its bars then, they are 5 past it
        {"label that ends at a lifeline", "participant B\nparticipant C\nloop abcde\nB->>B\nend", 0,
         "x 0 64, 116x134 | in -14 69"},
        {"label that ends at a bar", "participant B\nactivate C\nloop abcdef\nB->>B\nend\ndeactivate C", 0,
         "x 0 64, 116x134 | 1 38-102 | in -14 73"},
        {"label past a bar that is over", "participant B\nactivate C\ndeactivate C\nloop abcdef\n"
         "B->>B\nend", 0, "x 0 64, 116x134 | 1 38-42 | in -14 69"},
        {"block of three bars", "participant A\nactivate B\nactivate B\nactivate B\nloop a\nA->>B\nend", 0,
         "x 0 64, 116x124 | 1 38-92 | 1 38-92 | 1 38-92 | in -14 81"},
        {"empty block", "participant A\nloop a\nend\nparticipant B", 0, "x 0 64, 116x104 | in -18 82"},
        {"bar ends with its lifeline", "A->>+B: x\ndestroy B\nB->>A: y\nA->>A\ndeactivate B", 0,
         "x 0 64, 116x154 | 1 53-80 | 1 ends 80"},
        {"no bar after it", "A->>B: x\ndestroy B\nB->>A: y\nactivate B", 0,
         "x 0 64, 116x124 | 1 ends 80"},
        {"no bar as it ends", "A->>B: x\ndestroy B\nA->>+B: y", 0, "x 0 64, 116x124 | 1 ends 80"},
        {"bar ends at a message", "activate A\nA->>B: x\ndeactivate A\nB->>A: y", 0,
         "x 0 64, 116x124 | 0 38-53"},
        {"bars after a message", "A->>B: x\nactivate A\nactivate B\nB->>A: y", 0,
         "x 0 64, 116x124 | 0 53-92 | 1 53-92"},
        {"no bar at another's message", "participant C\nA->>B: x\nactivate C\nB->>A: y", 0,
         "x 0 64 128, 180x124 | 0 65-92"},
        {"no bar once one is gone", "destroy A\nA->>B: " TEN "abcd\nactivate A", 0,
         "x 0 108, 160x97 | 0 ends 53"},
        {"nor by a second sign", "destroy B\nA->>+B: " TEN "abcd\nactivate B", 0,
         "x 0 108, 160x97 | 0 ends 53"},
        {"no room for a past bar", "activate A\ndeactivate A\nA->>B: " TEN, 0,
         "x 0 84, 136x97 | 0 38-42"},
        {"bars past the box", "activate A\nactivate A\nactivate A\nactivate A\nactivate A\n"
         "activate A\nactivate A\nactivate A", 400, "59x70, 2 lines"},
        {"note past a bar", "activate A\nnote right of A: " TEN TEN, 0, "x 0, 175x100 | 0 38-68"},
        {"both end at once", "A->>B: x\ndestroy A\ndestroy B\nA->>B: y", 0,
         "x 0 64, 116x98 | 0 ends 80 | 1 ends 80"},
        {"ends below its number", "autonumber\nA->>B: x\ndestroy A\nA->>B: y", 0,
         "x 0 64, 116x132 | 0 ends 94"},
        {"ends below its own", "autonumber\nA->>B: x\ndestroy B\nB->>B: y", 0,
         "x 0 64, 117x135 | 1 ends 95"},
        {"a block past a number", "autonumber 1000000.5\nloop x\nA->>B\nend", 0,
         "x 0 80.4, 137.7x124 | in -30.2 94.4"},
        {"a block past one on its right", "autonumber 1000000.5\nparticipant A\nloop x\n"
         "B->>A\nend", 0, "x 0 80.4, 137.7x124 | in -14 110.7"},
        {"blocks past a number to a lifeline", "autonumber 999999999.5\nparticipant A\nloop\nloop\nloop\nloop\nB->>C\n"
         "end\nend\nend\nend", 0,
         "x 0 64 154.8, 219.8x226 | in -5 192.8 | in 12.6 184.8 | in 20.6 176.8 | in 28.6 168.8"},
        {"and past the bars of one before", "autonumber 999999999.5\nparticipant A\nparticipant B\n"
         SEVEN("activate A\nactivate A\n") "loop\nloop\nloop\nloop\nC->>D\nend\nend\nend\nend", 0,
         "x 0 64 128 218.8, 283.8x226" SEVEN(" | 0 38-194 | 0 38-194")
         " | in -9 256.8 | in 76.6 248.8 | in 84.6 240.8 | in 92.6 232.8"},
        {"past bars, then a lifeline", "participant A\nparticipant B\nparticipant C\nparticipant D\n"
         SEVEN("activate C\nactivate C\n") "loop " TEN "abcdef\nA->>B\nend", 0,
         "x 0 64 128 192, 244x124" SEVEN(" | 2 38-92 | 2 38-92") " | in -14 197"},
        {"area without a title", "rect red\nA->>B\nend", 0, "x 0 64, 116x110 | in -14 78"},
        {"area's title", "rect red abc\nA->>B\nend", 0, "x 0 64, 116x124 | in -14 78"},
        {"area's long title", "rect red " TEN TEN TEN "\nA->>B\nend", 0, "x 0 64, 205x124 | in -14 178"},
        {"each gap its own", "A->>B\nB->>C: " TWELVE, 0, "x 0 64 382, 434x137"},
        // The widest lines that fit, else the narrowest and all of it smaller
        {"in room", "A->>B: " TWELVE, 400, "370x117, 7 lines"},
        {"with an empty line", "A->>B: x<br><br>y", 400, "116x117, 6 lines"},
        {"in less room", "A->>B: " TWELVE, 300, "250x127, 8 lines"},
        {"in too little room", "A->>B: " TWELVE, 90, "90x143.3, 16 lines"},
        // Words stay whole, all of it a little smaller for that, but not
        // if it would be by much
        {"words whole", "participant abcdefghijklmnop\nparticipant bbcdefghijklmnop", 248, "248x70, 4 lines"},
        {"words whole and smaller", "participant abcdefghijklmnop\nparticipant bbcdefghijklmnop", 200,
         "200x56.5, 4 lines"},
        {"longer words whole and smaller", "participant " TEN TEN "abcde\nparticipant b" TEN TEN "abcd", 340,
         "340x66.9, 4 lines"},
        {"long words broken", "participant " TEN TEN "abcde\nparticipant b" TEN TEN "abcd\nparticipant c" TEN "abcdef", 380,
         "372x94, 10 lines"},
        {"words broken", "participant " TEN TEN "abcde\nparticipant b" TEN TEN "abcd", 290,
         "272x94, 8 lines"},
        {"words broken and smaller", "participant " TEN TEN "abcde\nparticipant b" TEN TEN "abcd", 200,
         "200x79.7, 8 lines"},
        {"boxes' titles in room", "box " TWELVE "\nparticipant A\nend\nbox " TWELVE
         "\nparticipant B\nend", 400, "382x122, 12 lines"},
        {"a box's title over both", "box " TWELVE "\nparticipant A\nparticipant B\nend", 400,
         "368x102, 6 lines"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "diagram layout ", cases[i].name), dglaid(&a, cases[i].src, cases[i].width),
               cases[i].want);
    }
    #undef TEN
    #undef TWELVE
    #undef SEVEN

    // A message ends at the bars that begin on its line, whatever says so,
    // and the last lifeline is as far as its text needs, clear of them
    static struct { Str src, want; } const ends[] = {
        {"A->>B: x", "0 64 of 64"},
        {"A->>+B: x", "0 60 of 64"},
        {"A->>B: x\nactivate B", "0 60 of 64"},
        {"A->>B: x\nactivate A\nactivate B", "4 60 of 64"},
        {"A->>B: x\nactivate B\nactivate A", "4 60 of 64"},
        {"participant A\nB->>A: x\nactivate A\nactivate A", "64 8 of 64"},
        {"A->>A: x\nactivate A", "0 4 of 0"},
        {"activate A\nactivate A\nA-->>-A: x\ndeactivate A\nactivate A", "8 8 of 0"},  // to those that end
        {"A->>B: x\nnote over B: y\nactivate B", "0 64 of 64"},
        {"A->>B: x\ndestroy B\nA->>B: y\nactivate B", "0 64 of 64"},
        {"A->>B: abcdefghijkl", "0 96 of 96"},
        {"A->>B: abcdefghijkl\nactivate B\nactivate B\nactivate B", "0 96 of 100"},
        {"participant A\nB->>A: abcdefghijkl\nactivate A\nactivate A\nactivate A", "108 12 of 108"},
        {"A->>A: abcdefghijkl\nB->>B: x", "0 0 of 98"},
        {"A->>+A: abcdefghijkl\nB->>B: x", "0 4 of 98"},
        {"A->>A: abcdefghijkl\nactivate A\nactivate A\nactivate A\nB->>B: x", "0 12 of 106"},
    };
    for (iz i = 0; i < countof(ends); i++) {
        Arena a = t->perm;
        Arena s = carve(&a, 1<<20);
        Str   why = {};
        ChartMeasure m = chartfixed();
        Diagram     *d = diagramparse(&a, s, concat(&a, "sequenceDiagram\n", ends[i].src), &why);
        DgFont       f = dgfont(&a, &m, 1, 1);
        SeqLayout    l = seqlayout(&a, &f, d, DG_WRAPMAX);
        i32          k = 0;
        for (; d->events[k].kind != SQ_MSG; k++) {}
        Buf b(&a, 64);
        printscenef(&b, l.at[k].x0);
        putbyte(&b, ' ');
        printscenef(&b, l.at[k].x1);
        print(&b, " of ");
        printscenef(&b, l.cols[d->nparts-1].x);
        expect(t, concat(&a, "diagram message ends ", ends[i].src), finish(&b), ends[i].want);
    }
}

// Text wrapped to a width, 6 units a glyph, but words as wide as word
// kept whole, and its lines made even: they are parted at |, then how wide
// it is.
static Str dgwrapped(Arena *a, Str s, f32 width, f32 word, b32 even = 0)
{
    ChartMeasure m = chartfixed();
    Arena        t = carve(a, 1<<16);
    DgFont       f = dgfont(&t, &m, 1, 1);
    f.word = word;
    DgLines      l = dgwrap(&t, &f, s, CHART_SMALL, width, even);
    Buf b(a, 256);
    for (i32 i = 0; i < l.n; i++) {
        print(&b, i ? Str("|") : Str(""));
        print(&b, l.line[i]);
    }
    putbyte(&b, ' ');
    printscenef(&b, l.w);
    return finish(&b);
}

static void test_diagramwrap(Test *t)
{
    static struct { Str s; f32 width, word; Str want; } const cases[] = {
        {"", 30, 0, " 0"},
        {"one two three", 42, 0, "one two|three 42"},
        {"one two three", 41, 0, "one|two|three 30"},
        {"one\ntwo\n\nthree", 600, 0, "one|two||three 30"},
        {"été été", 18, 0, "été|été 18"},
        {"abcdefghijkl", 30, 0, "abcde|fghij|kl 30"},
        {"abcdefghijkl mn", 30, 0, "abcde|fghij|kl mn 30"},
        {"ab cdefghijkl", 30, 0, "ab|cdefg|hijkl 30"},
        {"ab", 3, 0, "a|b 6"},
        {"/api/v1/users", 36, 0, "/api/|v1/|users 30"},  // after a mark
        {"getUserName", 48, 0, "getUser|Name 42"},       // before a capital
        {"GETUSERNAME", 48, 0, "GETUSERN|AME 48"},
        {"a=1&b=2", 30, 0, "a=1|&b=2 24"},               // before a & or ?
        {"find?q=1", 36, 0, "find|?q=1 24"},
        {"a,b.c_d=e-f(g;h:ij", 24, 0, "a,b.|c_d=|e-f(|g;h:|ij 24"},
        {"myController", 60, 0, "my|Controller 60"},     // early, if the rest fits
        {"myController", 54, 0, "myControl|ler 54"},
        {"a/bcdefgh", 36, 0, "a/bcde|fgh 36"},
        // No mark is alone, nor begins a line that closes something
        {"registerAccount()", 96, 0, "register|Account() 54"},
        {"registerAccount(id)", 96, 0, "registerAccount(|id) 96"},
        {"getUserName().x", 72, 0, "getUser|Name().x 48"},
        {"fooBar::baz", 42, 0, "foo|Bar::|baz 30"},
        {"openHttps://a", 60, 0, "open|Https://a 54"},
        {"abcdeFgh/é", 54, 0, "abcdeFgh/|é 54"},
        {"abcdef/*\nx", 24, 60, "abcdef/*|x 48"},
        {"Synchronizing...", 90, 160, "Synchronizing... 96"},
        {"\"Synchronizing...\"", 102, 160, "\"Synchronizing...\" 108"},
        {"Login (Authentication)", 90, 160, "Login|(Authentication) 96"},
        {"GET /recommendations", 90, 160, "GET|/recommendations 96"},
        {"GET \"/recommendations\"", 90, 160, "GET|\"/recommendations\" 108"},
        {"code_challenge?", 84, 0, "code_|challenge? 60"},
        {"is it a=b, or?", 48, 0, "is it|a=b, or? 48"},
        {"https://example.com/.well-known/a", 84, 0, "https://|example.com/|.well-known/a 78"},
        {"/users/:id/orders", 48, 0, "/users/|:id/|orders 42"},
        {"std::vector", 36, 0, "std::|vector 36"},
        {"a.b?c", 18, 0, "a.b|?c 18"},
        {"f(a),(b)", 36, 0, "f(a),|(b) 30"},
        {"n=-1", 18, 0, "n=|-1 12"},
        {"ab->cd=>ef", 24, 0, "ab->|cd=>|ef 24"},
        {"connection->transaction->commit()", 90, 160, "connection->|transaction->|commit() 78"},
        {"count=>count+1", 48, 0, "count=>|count+1 42"},
        {"->abcdefghij", 48, 0, "->abcdef|ghij 48"},
        {"ab<cd>efgh", 48, 0, "ab<cd>ef|gh 48"},
        {"abcd/efghijklmnop", 36, 0, "abcd/|efghij|klmnop 36"},
        {"....abcdef", 24, 0, "....|abcd|ef 24"},
        // A word widens it, but one wider than that, and only as far as it
        // doesn't break well
        {"ab cdefgh ij", 24, 36, "ab|cdefgh|ij 36"},
        {"ab cdefgh ij", 24, 35, "ab|cdef|gh|ij 24"},
        {"abcdefghijkl cdefgh", 24, 36, "abcdef|ghijkl|cdefgh 36"},
        {"ab cdefgh", 60, 36, "ab cdefgh 54"},
        {"getUserName", 24, 60, "get|User|Name 24"},
        {"getUserNames", 24, 60, "get|User|Names 30"},
        {"/v1/accounts?id=1", 24, 60, "/v1/|accounts|?id=1 48"},
        // Nor does a number break
        {"since $1,234.5", 48, 60, "since|$1,234.5 48"},
        {"v1.2.3-rc.1", 42, 60, "v1.2.3-|rc.1 42"},
        {"12:30-13:45", 36, 60, "12:30-|13:45 36"},
        {"1.5e-7/2E+10", 24, 60, "1.5e-7/|2E+10 42"},
        {"2019–2023", 30, 60, "2019–|2023 30"},
        {"a–b (x–) –5", 12, 60, "a–b|(x–)|–5 24"},
        {"1,b.2:c", 12, 60, "1,|b.|2:|c 12"},
        {"192.168.1.10", 24, 60, "192.168.|1.10 48"},
        {"31.12.2024", 24, 60, "31.|12.|2024 24"},
        {"52.5,13.4", 24, 60, "52.5,|13.4 30"},
        {"1,2.5", 12, 60, "1,|2.5 18"},
        {"0.125,0.250", 12, 60, "0.125,|0.250 36"},
        {"9:30,10:45", 12, 60, "9:30,|10:45 30"},
        {"00:00:01,500", 12, 90, "00:00:01,500 72"},
        {"1.234,56 € 12,34,567", 12, 60, "1.234,56|€|12,34,567 54"},
        {"[8,3,5,1]", 12, 60, "[8,|3,|5,|1] 18"},
        // but one that is too wide by itself, after its marks
        {"1,234,567,890", 24, 60, "1,|234,|567,|890 24"},
        {"100,200,300,400,500", 48, 60, "100,200,|300,400,|500 48"},
        {"id=1,234,567.89", 30, 36, "id=|1,|234,|567.|89 24"},
        // As the chat has Chinese and Japanese: 、 ， 。 ） or a small kana
        // begin no line, and （ or “ end none, but any other may do both
        {"提交订单（商品、数量）。", 30, 0, "提交订单|（商品、数|量）。 30"},
        {"提交订单（商品、数量）。", 18, 0, "提交订|单（商|品、数|量）。 18"},
        {"状态为“待支付”，请等", 24, 0, "状态为|“待支|付”，请|等 24"},
        {"パスワードを送信", 18, 0, "パス|ワード|を送信 18"},
        {"データショ", 24, 0, "データ|ショ 18"},
        {"接口(参数)是否存在?", 18, 0, "接口|(参|数)是|否存|在? 18"},
        {"验证JWT令牌的签名", 30, 0, "验证JWT|令牌的签名 30"},
        {"验证JWT令牌的签名", 24, 0, "验证|JWT令|牌的签名 24"},
        {"用 JWT 令牌的签名和", 48, 0, "用 JWT 令牌|的签名和 48"},
        {"验证 Authentication）", 60, 102, "验证|Authentication） 90"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "diagram wrap ", cases[i].s),
               dgwrapped(&a, cases[i].s, cases[i].width, cases[i].word), cases[i].want);
    }

    // As even as may be, but in no more lines, and no other word broken
    static struct { Str s; f32 width; Str want; } const evens[] = {
        {"aa bb cc dd ee", 72, "aa bb cc|dd ee 48"},
        {"one\naa bb cc dd ee", 72, "one|aa bb cc|dd ee 48"},
        {"one two three four five six seven eight nine", 120,
         "one two three|four five six|seven eight nine 96"},
        {"aa bb", 72, "aa bb 30"},
        {"aaaa/bbbb cc", 60, "aaaa/bbbb|cc 54"},
        {"aaaaaaaaa cc", 60, "aaaaaaaaa|cc 54"},
        {"abcdefghijklmnop qr", 60, "abcdefghij|klmnop qr 60"},
        {"", 60, " 0"},
    };
    for (iz i = 0; i < countof(evens); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "diagram wrap, even ", evens[i].s),
               dgwrapped(&a, evens[i].s, evens[i].width, 0, 1), evens[i].want);
    }
}

static b32 dgtwiceof(f32 a, f32 b)  // b is
{
    f32 d = b - 2*a;
    return d>-0.1f && d<0.1f;
}

// Whether scene b is a at twice the size: everything placed and drawn
// so, but its text's scale, which is of its fonts'.
static b32 dgtwice(ChartScene *a, ChartScene *b)
{
    b32 ok = a->len==b->len && a->nhits==b->nhits && dgtwiceof(a->w, b->w) && dgtwiceof(a->h, b->h);
    for (i32 i = 0; ok && i<a->nhits; i++) {
        ChartHit *x = a->hits + i;
        ChartHit *y = b->hits + i;
        ok = x->kind==y->kind && x->item==y->item && x->tip==y->tip && dgtwiceof(x->x0, y->x0) &&
             dgtwiceof(x->y0, y->y0) && dgtwiceof(x->x1, y->x1) && dgtwiceof(x->y1, y->y1);
    }
    for (i32 i = 0; ok && i<a->len; i++) {
        ChartItem *x = a->items + i;
        ChartItem *y = b->items + i;
        ok = x->kind==y->kind && x->npts==y->npts && x->text==y->text && x->scale-y->scale<0.01f &&
             y->scale-x->scale<0.01f && dgtwiceof(x->x0, y->x0) && dgtwiceof(x->y0, y->y0) &&
             dgtwiceof(x->x1, y->x1) && dgtwiceof(x->y1, y->y1) && dgtwiceof(x->r1, y->r1) &&
             dgtwiceof(x->stroke, y->stroke) && dgtwiceof(x->dash, y->dash);
        for (i32 k = 0; ok && k<x->npts; k++) {
            ok = dgtwiceof(x->pts[k].x, y->pts[k].x) && dgtwiceof(x->pts[k].y, y->pts[k].y);
        }
    }
    return ok;
}

static f32 dgwidth2(void *, i32, f32 scale, Str s)
{
    return 12*scale * (f32)chartcount(s);
}

// Text as fonts are drawn: in whole pixels, one at least, each glyph too,
// some narrow and some wide, so at a scale it isn't as wide as the scale
// says.
static f32 dghinted(void *, i32 font, f32 scale, Str s)
{
    f32 size = (f32)(i32)((f32)(font==CHART_SMALL ? 15 : 17)*scale + 0.5f);
    f32 w    = 0;
    size = size>1 ? size : 1;
    for (iz i = 0; i < s.len;) {
        i32 c = utf8decode(s, &i);
        w += (f32)(i32)(size*(0.3f + 0.07f*(f32)(c%8)) + 0.5f);
    }
    return w;
}

static b32 dgsame(Arena a, ChartScene *x, ChartScene *y)
{
    Buf b(&a, 1<<12);
    Buf c(&a, 1<<12);
    printscene(&b, x);
    printscene(&c, y);
    return finish(&b) == finish(&c);
}

// What is wrong with a diagram's scenes for a width by a height: each
// must be full, the one for no width, as large as fits there.
static Str dgfitted(Arena a, Arena scratch, Diagram *d, ChartScene *full, ChartMeasure *m, b32 flow)
{
    static struct { f32 width, height; } const rooms[] = {{900, 600}, {250, 4000}, {4000, 130}};
    Str bad = {};
    for (i32 i = 0; i<countof(rooms) && !bad.len; i++) {
        Arena      p = a;
        f32        w = rooms[i].width;
        f32        h = rooms[i].height;
        f32        k = dgmin(1, dgmin(w/full->w, h/full->h));
        ChartScene r = diagramscene(&p, scratch, d, w, 1, m, h);
        f32        x = r.w - k*full->w;
        f32        y = r.h - k*full->h;
        bad = r.why.len ? r.why : dgcheck(&p, &r, m, flow);
        if (!bad.len && (x*x>0.01f || y*y>0.01f)) {
            bad = "not as large as fits";
        } else if (!bad.len && (r.any!=(k>=1 && full->any) || (k>=1 && !dgsame(p, &r, full)))) {
            bad = "not the same where it needn't be smaller";
        }
    }
    return bad;
}

// What is wrong with a Sankey diagram's scenes for a width by a height: each
// must fit, and not be smaller than one for that width alone, if that fits.
static Str dgfilled(Arena a, Arena scratch, Diagram *d, ChartMeasure *m)
{
    static struct { f32 width, height; } const rooms[] = {
        {900, 600}, {250, 4000}, {4000, 130}, {1600, 1200},
    };
    Str bad = {};
    for (i32 i = 0; i<countof(rooms) && !bad.len; i++) {
        Arena      p = a;
        f32        w = rooms[i].width;
        f32        h = rooms[i].height;
        ChartScene n = diagramscene(&p, scratch, d, w, 1, m);
        ChartScene r = diagramscene(&p, scratch, d, w, 1, m, h);
        bad = r.why.len ? r.why : dgcheck(&p, &r, m, 1);
        bad = bad.len ? bad : dgcsankey(&p, d, &r, m, 1);
        bad = bad.len ? bad : dgcflowing(p, d, m, w, h);
        if (!bad.len && (r.w>w+0.5f || r.h>h+0.5f)) {
            bad = "larger than its room";
        } else if (!bad.len && r.any) {
            bad = "said to be the same in more room";
        } else if (!bad.len && n.h<=h && (r.w<n.w-0.5f || r.h<n.h-0.5f)) {
            bad = "smaller than without a height";
        }
    }
    return bad;
}

// What must hold of a diagram's scenes (diagramcheck.cpp), of any kind but
// those that are charts, in little room, in some and in all it wants, with
// text as wide as its scale says and as fonts have it; that at twice the zoom
// each is the same but twice as large; that one said to be the same in more
// room is; and that one fits a height too.
static b32 dgheld(Test *t, Arena a, i32 kind, Str name, Str src)
{
    static f32 const widths[] = {140, 420, 700, 0};
    b32          flow = kind!=DGC_SEQUENCE && kind!=DGC_GIT;
    Arena        s    = t->room;
    ChartMeasure m    = chartfixed();
    Str          why  = {};
    Diagram     *d    = diagramparse(&a, s, src, &why);
    b32          ok   = expect(t, concat(&a, name, " parses"), why, "");
    for (i32 i = 0; ok && i<countof(widths); i++) {
        Arena      p   = a;
        ChartScene r   = diagramscene(&p, s, d, widths[i], 1, &m);
        Str        bad = r.why.len ? r.why : dgcheck(&p, &r, &m, flow);
        bad = !bad.len && d->sankey ? dgcsankey(&p, d, &r, &m, 1) : bad;
        bad = !bad.len && d->git ? dgcgit(&p, d, &r, &m, widths[i], 1) : bad;
        if (!bad.len && widths[i]>0 && r.w>widths[i]+0.5f) {
            bad = "wider than its room";
        } else if (!bad.len && i==3 && !r.any) {
            bad = "not all the room it wants";
        }
        bad = bad.len ? bad : d->nmind ? dgcmindmap(p, d, &m, widths[i]) :
              d->sankey ? dgcflowing(p, d, &m, widths[i], 0) :
              d->git ? bad : flow ? dgcboxes(p, d, &m, widths[i]) :
              dgcblocks(p, d, &m, i==3 ? (f32)DG_WRAPMAX : widths[i]/3);
        if (!bad.len && r.any && widths[i]>0) {
            ChartScene more = diagramscene(&p, s, d, widths[i] + 90, 1, &m);
            bad = dgsame(p, &r, &more) ? bad : Str("not the same in more room");
        }
        ChartMeasure m2 = m;
        m2.width = dgwidth2;
        for (i32 k = 0; k < countof(m2.lineh); k++) {
            m2.lineh[k] *= 2;
        }
        ChartScene r2 = diagramscene(&p, s, d, 2*widths[i], 2, &m2);
        bad = !bad.len && !dgtwice(&r, &r2) ? Str("not the same at twice the zoom") : bad;
        ChartMeasure m3 = m;
        m3.width = dghinted;
        for (i32 k = 0; k < countof(m3.lineh); k++) {
            m3.lineh[k] = m.lineh[k]>12 ? 22 : 20;
        }
        ChartScene r3 = diagramscene(&p, s, d, widths[i], 1, &m3);
        bad = bad.len ? bad : r3.why.len ? r3.why : dgcheck(&p, &r3, &m3, flow);
        bad = !bad.len && d->sankey ? dgcsankey(&p, d, &r3, &m3, 1) : bad;
        bad = !bad.len && d->git ? dgcgit(&p, d, &r3, &m3, widths[i], 1) : bad;
        if (!bad.len && widths[i]<=0) {
            bad = d->sankey ? dgfilled(p, s, d, &m) : dgfitted(p, s, d, &r, &m, flow);
            bad = bad.len   ? bad                    :
                  d->sankey ? dgfilled(p, s, d, &m3) : dgfitted(p, s, d, &r3, &m3, flow);
        }
        ok = expect(t, concat(&p, concat(&p, name, " at "), istr(&p, (i64)widths[i])), bad, "");
    }
    if (!ok) {
        printstr(stderr, src);
    }
    return ok;
}

static b32 dgrules(Test *t, i32 kind, u64 seed)  // of random diagram seed's
{
    static Str const names[] = {
        "diagram random ", "flowchart random ", "states random ", "classes random ",
        "entities random ", "mindmap random ", "sankey random ", "git graph random ",
    };
    Arena a    = t->perm;
    Str   name = concat(&a, names[kind], istr(&a, (i64)seed));
    Str   src  = dgcsource(&a, kind, seed);
    return dgheld(t, a, kind, name, src);
}

// What must hold of a pie's, Gantt chart's or XY chart's scenes, as wide as a
// column, narrow, and in a window: a mark for each slice that is anything, or
// for each task, every one of those by its name, or each value where the axes
// have it; and that all there is in it, no text over another. As dgheld.
static b32 dgplotheld(Test *t, Arena a, i32 kind, Str name, Str src)
{
    static struct { f32 width, height; } const rooms[] = {{700, 0}, {380, 0}, {240, 0}, {1300, 900}};
    Arena    s   = t->room;
    Str      why = {};
    Diagram *d   = diagramparse(&a, s, src, &why);
    b32      ok  = expect(t, concat(&a, name, " parses"), why, "");
    for (i32 i = 0; ok && i<2*countof(rooms); i++) {
        ChartMeasure m = chartfixed();
        for (i32 k = 0; k<countof(m.lineh) && i&1; k++) {
            m.lineh[k] = m.lineh[k]>12 ? 22 : 20;
        }
        m.width = i&1 ? dghinted : m.width;
        Arena      p   = a;
        ChartScene r   = dgplotscene(&p, s, d, rooms[i/2].width, 1, &m, rooms[i/2].height);
        Str        bad = r.why.len ? r.why : dgcplot(&p, &r, &m, rooms[i/2].width);
        i64        n   = 0;  // of slices, or tasks
        Json      *all = jsonparse(&p, d->spec).root;
        Json      *row = kind==DGC_XY ? 0 : jsonget(jsonget(all, "data"), "values")->child;
        for (; row; row = row->next) {
            i64 how = jsonint(jsonget(row, "how"), 0);
            n += kind==DGC_PIE ? chartf64(jsonget(row, "Value"), 0)>0 : 1 + (how&GTK_VERT ? 1 : 0);
        }
        bad = bad.len ? bad : kind==DGC_XY ? dgcxy(&p, &r, all) : n==r.nhits ? bad : Str("not a mark for each");
        ok = expect(t, concat(&p, concat(&p, name, " in room "), istr(&p, (i64)i)), bad, "");
    }
    if (!ok) {
        printstr(stderr, src);
    }
    return ok;
}

static b32 dgplotrules(Test *t, i32 kind, u64 seed)
{
    Arena a    = t->perm;
    Str   of   = kind==DGC_PIE ? Str("pie random ") : kind==DGC_XY ? Str("xy random ") : Str("gantt random ");
    Str   name = concat(&a, of, istr(&a, (i64)seed));
    Str   src  = dgcsource(&a, kind, seed);
    return dgplotheld(t, a, kind, name, src);
}

static void test_diagramrules(Test *t)
{
    // Fewer of those of boxes, whose layouts are slow in a Debug build
    static i32 const howmany[DGC_KINDS] = {1000, 150, 50, 50, 50, 300, 200, 300, 200, 200, 300};
    for (i32 kind = 0; kind < DGC_KINDS; kind++) {
        b32 plot = kind==DGC_PIE || kind==DGC_GANTT || kind==DGC_XY;
        for (u64 seed = 0; seed < (u64)howmany[kind]; seed++) {
            if (!(plot ? dgplotrules(t, kind, seed) : dgrules(t, kind, seed))) {
                break;
            }
        }
    }

    // Text that would be too small to read isn't drawn
    static struct { f32 width; Str want; } const cases[] = {
        {400, "7"}, {100, "8"}, {25, "8"}, {3, "0"}, {1, "0"},
    };
    Arena        a   = t->perm;
    Arena        s   = carve(&a, 1<<22);
    ChartMeasure m   = chartfixed();
    Str          why = {};
    Str          src = "sequenceDiagram\nautonumber 7\ntitle a title\ngo->>woo: some words";
    Diagram     *d   = diagramparse(&a, s, src, &why);
    m.width = dghinted;
    for (iz k = 0; k < countof(cases); k++) {
        ChartScene r = diagramscene(&a, s, d, cases[k].width, 1, &m);
        i32        n = 0;
        for (iz i = 0; i < r.len; i++) {
            n += r.items[i].text.len > 0;
        }
        expect(t, "diagram small text", istr(&a, n), cases[k].want);
        expect(t, "diagram small text's place", dgcheck(&a, &r, &m, 0), "");
    }
}
