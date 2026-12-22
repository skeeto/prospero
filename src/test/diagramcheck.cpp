// Diagram checks shared by the unit tests and the fuzzer: a writer of
// random sequence diagrams, and what must hold of any sequence's scene
// and of its blocks' sides
//
// The scene is checked as drawn (diagram.cpp's items), not as laid out:
// all of it is inside the scene; no two texts overlap, nor a text and
// another's number, which is inside its pill; a message's text is no
// wider than its line; and no line runs through a text, neither a
// lifeline, a bar or a box's side, which are cut there, nor an arrow, a
// block's outline or the lines between its parts. Nor does a path stay
// where it is, which would blot it, and a polygon goes clockwise around,
// turning only right, as ImGui fills one.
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

// Whether a line runs through box t. Only widened across itself, one that
// ends at the box doesn't.
static b32 dgcline(f32 x0, f32 y0, f32 x1, f32 y1, DgcBox t, f32 e)
{
    f32    w = 1.2f*e;
    DgcBox b = {dgmin(x0, x1), dgmin(y0, y1), dgmax(x0, x1), dgmax(y0, y1)};
    b.x0 -= x0==x1 ? w : 0;
    b.x1 += x0==x1 ? w : 0;
    b.y0 -= y0==y1 && x0!=x1 ? w : 0;
    b.y1 += y0==y1 && x0!=x1 ? w : 0;
    return dgcover(b, t, e);
}

// Whether an item's lines run through box t: a segment, a rectangle's
// outline, a path, or a filled shape's bounds.
static b32 dgcthrough(ChartItem *it, DgcBox t, f32 e)
{
    b32 r = 0;
    if (it->kind == CI_SEGMENT) {
        r = dgcline(it->x0, it->y0, it->x1, it->y1, t, e);
    } else if (it->kind == CI_RECT) {
        r = dgcline(it->x0, it->y0, it->x0, it->y1, t, e) ||
            dgcline(it->x1, it->y0, it->x1, it->y1, t, e) ||
            dgcline(it->x0, it->y0, it->x1, it->y0, t, e) ||
            dgcline(it->x0, it->y1, it->x1, it->y1, t, e);
    }
    for (i32 k = 1; k < it->npts; k++) {
        r |= dgcline(it->pts[k-1].x, it->pts[k-1].y, it->pts[k].x, it->pts[k].y, t, e);
    }
    return r;
}

static Str dgcbad(Arena *a, Str what, Str text)
{
    return concat(a, concat(a, what, ": "), text);
}

// What is wrong with a sequence's scene, in a few words and the text it
// is about, else empty.
static Str dgcheck(Arena *a, ChartScene *s, ChartMeasure *m)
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
        if (it->kind == CI_TEXT) {
            b = dgctextbox(m, it);
            if (it->paint.kind != CP_BG) {
                texts.data[texts.len++] = b;
                says.data[says.len++]   = it->text;
            }
        } else if (it->npts) {
            b = {it->pts[0].x, it->pts[0].y, it->pts[0].x, it->pts[0].y};
            for (i32 k = 1; k < it->npts; k++) {
                f32 dx = it->pts[k].x - it->pts[k-1].x;
                f32 dy = it->pts[k].y - it->pts[k-1].y;
                if (dx*dx + dy*dy < 1e-4f) {
                    return "a path stands still";
                }
                b.x0 = dgmin(b.x0, it->pts[k].x);
                b.y0 = dgmin(b.y0, it->pts[k].y);
                b.x1 = dgmax(b.x1, it->pts[k].x);
                b.y1 = dgmax(b.y1, it->pts[k].y);
            }
            for (i32 k = 0; it->kind==CI_POLY && k<it->npts; k++) {
                ChartPt p = it->pts[k];
                ChartPt q = it->pts[(k + 1)%it->npts];
                ChartPt r = it->pts[(k + 2)%it->npts];
                if ((q.x-p.x)*(r.y-q.y) - (q.y-p.y)*(r.x-q.x) < -1e-3f) {
                    return "a polygon turns left";
                }
            }
        }
        if (!(b.x0>=-e && b.x1>=-e && b.y0>=-e && b.y1>=-e && b.x0<=s->w+e && b.x1<=s->w+e &&
              b.y0<=s->h+e && b.y1<=s->h+e)) {
            return dgcbad(a, "outside", it->kind==CI_TEXT ? it->text : Str("an item"));
        }
    }
    iz n = 0;  // texts before item i
    for (i32 i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        b32 msg = it->kind==CI_SEGMENT && it->y0==it->y1 && it->paint.kind==CP_DIM && it->paint.opacity>=1 &&
                  i+1<s->len && it[1].kind==CI_TEXT && it[1].align==CA_CENTER && it[1].paint.kind==CP_TEXT;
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
        b32        line = it->kind==CI_SEGMENT || it->npts || (rect && it->stroke>0);
        if (pill) {
            DgcBox n = dgctextbox(m, it + 1);
            if (n.x0<it->x0 || n.x1>it->x1 || n.y0<it->y0-e || n.y1>it->y1+e) {
                return dgcbad(a, "past its pill", it[1].text);
            }
        }
        for (iz k = 0; k<texts.len && (pill || line); k++) {
            DgcBox b = {it->x0, it->y0, it->x1, it->y1};
            if (pill && dgcover(b, texts[k], e)) {
                return dgcbad(a, "a number over", says[k]);
            } else if (!pill && dgcthrough(it, texts[k], e)) {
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
