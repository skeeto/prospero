// Block layout: wrapping a document's pieces into lines of runs
//
// Layout never calls ImGui. It measures text through a Measure, which
// the GUI backs with its fonts and tests back with fixed advances, and
// produces positions only: lines of runs, each run a byte range of one
// piece, plus decorations (list markers, quote bars, code backgrounds,
// rules, table grids) for the renderer to draw underneath.
//
// Each block is laid out on its own, keyed by (block hash, width,
// scale), so a re-parse that leaves a block unchanged leaves its layout
// cached. A table is laid out as a whole, under its first cell. Runs
// refer to pieces relative to the first block's piece0, so a layout
// stays valid wherever its block lands in a later parse.
//
// An image block (DOC_IMAGE) is one line as tall as the box the GUI's
// image cache gives it at the width (Measure.image), its alt text runs
// that draw nothing across the box, for selecting, copying and finding.
// With no box (no hook, an image still unknown, or one not shown) its
// alt text is laid out as text, maybe with a line under it for a note.
// The box is part of the block's key, so a box that changes lays the
// block out again.
//
// Wrapping is greedy at spaces, breaking within a word only when the
// word alone overflows a line. Code wraps at any character. Tabs in
// code advance to the next multiple of four spaces. A key cap (a <kbd>
// span) is not broken at its spaces, and has room at each end, empty
// runs the renderer draws its cap around.
//
// This is free and unencumbered software released into the public domain.

struct FontMetrics {
    f32 lineh;   // line height
    f32 ascent;  // baseline below the line's top
};

// An image's box at a width, from the GUI's image cache: units, 0 by 0
// for none, when its alt text shows instead.
struct ImgBox {
    f32 w, h;
    b32 note;  // a line under the alt text: why the image is not shown
    u64 key;   // its state and size, not the width: its layout's key
};

// Where a document's images are: the host they are on (a uid, 0 for
// this computer), the folder relative paths are from, inside which
// they load unasked, and whether its paths are Windows'.
struct ImgWhere {
    u64 host;
    Str base;
    b32 win;
};

struct Measure {
    f32         (*advance)(void *ctx, i32 style, i32 cp);
    FontMetrics (*font)(void *ctx, i32 style);
    void         *ctx;
    // Images: an image's box, null for none, where the document's are,
    // set per message, and a count the boxes moving changes
    ImgBox      (*image)(void *imgctx, ImgWhere *at, Str src, f32 width);
    void         *imgctx;
    ImgWhere     *at;
    u32           imggen;
    // Charts: a closed chart block's box (chartbox), null for none; 0 by
    // 0 for its code, with note a line above it saying why it is not
    // drawn. Set per message: its view and index, and whether it streams,
    // when a fence not closed yet says nothing
    ImgBox      (*chart)(void *imgctx, Measure *m, Doc *d, i32 bi, f32 width);
    void         *chartctx;
    i32           chartmsg;
    b32           streaming;
};

enum : u32 {
    RUN_NODRAW = 1u<<0,  // a tab or break: occupies space, draws nothing
    RUN_KBD0   = 1u<<1,  // the room before a key cap (also RUN_NODRAW)
    RUN_KBD1   = 1u<<2,  // and after it
};

// A key cap's room at each end, in ems of the base font: its margin
// outside the cap, then its padding inside
static f32 const KBD_MARGIN = 0.15f;
static f32 const KBD_PAD    = 0.3f;

struct Run {
    f32 x, w;
    i32 piece;   // relative to the block layout's first piece
    i32 b0, b1;  // byte range within the piece's text
    u32 flags;
};

struct Line {
    f32 y, h, base;  // top, height, baseline below top
    i32 run0, nrun;
};

enum : i32 {
    DECO_MARKER,    // list bullet or number: text drawn at x, baseline y
    DECO_QUOTE,     // quote bar
    DECO_CODEBG,    // code block background
    DECO_RULE,      // horizontal rule
    DECO_HEADERBG,  // table header row background
    DECO_GRID,      // table cell border line
    DECO_CHART,     // a chart drawn in place of its code (ui's drawchart)
};

struct Deco {
    i32 kind;
    f32 x, y, w, h;
    Str text;   // DECO_MARKER
};

struct BlockLayout {
    u64          hash;
    f32          width;
    f32          scale;
    f32          h;
    i32          nblocks;  // blocks covered: more than one for a table
    b32          grid;     // a table: lines are not in y order
    Slice<Line>  lines;
    Slice<Run>   runs;
    Slice<Deco>  decos;
};

// Spacing in em of the base font, so it scales with it.
struct Spacing {
    f32 em;
    f32 indent;   // per list level
    f32 quote;    // per quote level
    f32 pad;      // inside code blocks and cells
    f32 gap;      // between blocks
    f32 tight;    // between items of a tight list
};

static Spacing spacing(Measure *m)
{
    FontMetrics f = m->font(m->ctx, 0);
    f32 em = f.lineh;
    Spacing s = {};
    s.em     = em;
    s.indent = 1.6f * em;
    s.quote  = 1.0f * em;
    s.pad    = 0.4f * em;
    s.gap    = 0.6f * em;
    s.tight  = 0.15f * em;
    return s;
}

static b32 piecespace(i32 c)
{
    return c==' ' || c=='\t';
}

static b32 cpin(Str set, i32 cp)
{
    for (iz i = 0; i < set.len;) {
        if (utf8decode(set, &i) == cp) {
            return 1;
        }
    }
    return 0;
}

// Chinese, Japanese and Korean, written without spaces between words: a
// line may break before or after any of these characters (roughly UAX
// #14's ideographic class), unless the punctuation on either side
// forbids it (kinsoku): a closing mark, small kana or a prolonged sound
// mark never starts a line, and an opening mark never ends one.
static b32 cjkchar(i32 cp)
{
    return (cp>=0x2e80 && cp<=0x9fff) || (cp>=0xac00 && cp<=0xd7af) ||
           (cp>=0xf900 && cp<=0xfaff) || (cp>=0xff00 && cp<=0xffef) ||
           (cp>=0x20000 && cp<=0x3ffff);
}

static b32 cjkbreak(i32 before, i32 after)
{
    static Str const nostart =
        "、。，．：；？！）」』】〕〉》〗〙〟’”ー々〻ぁぃぅぇぉっゃゅょゎゕゖ"
        "ァィゥェォッャュョヮヵヶ・…‥゛゜ヽヾゝゞ〜～％］｝｡｣､･ｰ,.;:!?)]}%";
    static Str const noend = "（「『【〔〈《〖〘〝‘“［｛｢([{";
    return (cjkchar(before) || cjkchar(after)) && !piecespace(before) &&
           !piecespace(after) && !cpin(nostart, after) && !cpin(noend, before);
}

// Measure a byte range of text in one style.
static f32 measure(Measure *m, i32 style, Str s)
{
    f32 w = 0;
    for (iz i = 0; i < s.len;) {
        w += m->advance(m->ctx, style, utf8decode(s, &i));
    }
    return w;
}


// Wrapping

struct Wrap {
    Arena       *perm;
    Measure     *m;
    BlockLayout *bl;
    Piece       *pieces;  // the first piece of the layout
    f32          x0;      // line start
    f32          width;   // available width from x0
    f32          y;       // top of the current line
    f32          x;       // pen position
    f32          lineh;   // tallest font on the current line
    f32          ascent;
    i32          run0;    // first run of the current line
    b32          code;    // wrap anywhere, tabs to stops
    i32          basestyle;  // the font a line starts in: prose, or a file's code
    i32          prev;    // the code point before, for cjkbreak
    // Last break opportunity on this line: just after a space, or
    // between CJK characters
    b32          canbreak;
    i32          bpiece;
    iz           bbyte;
    i32          bruns;   // run count up to and including the break
};

static void wrapfont(Wrap *w, i32 style)
{
    FontMetrics f = w->m->font(w->m->ctx, style);
    if (f.lineh > w->lineh) w->lineh = f.lineh;
    if (f.ascent > w->ascent) w->ascent = f.ascent;
}

static void endline(Wrap *w)
{
    BlockLayout *bl = w->bl;
    Line l = {};
    l.y    = w->y;
    l.h    = w->lineh;
    l.base = w->ascent;
    l.run0 = w->run0;
    l.nrun = (i32)bl->runs.len - w->run0;
    bl->lines = push(w->perm, bl->lines, l);
    w->y       += w->lineh;
    w->x        = w->x0;
    w->run0     = (i32)bl->runs.len;
    w->canbreak = 0;
    FontMetrics f = w->m->font(w->m->ctx, w->basestyle);
    w->lineh  = f.lineh;
    w->ascent = f.ascent;
}

// Append to the current run if it continues the same piece, else start
// a new one.
static void addrun(Wrap *w, i32 piece, iz b0, iz b1, f32 adv, u32 flags)
{
    BlockLayout *bl = w->bl;
    if (bl->runs.len > w->run0 && !flags) {
        Run *r = &bl->runs[bl->runs.len-1];
        if (r->piece==piece && r->b1==b0 && !r->flags) {
            r->b1  = (i32)b1;
            r->w  += adv;
            w->x  += adv;
            return;
        }
    }
    Run r = {};
    r.x     = w->x;
    r.w     = adv;
    r.piece = piece;
    r.b0    = (i32)b0;
    r.b1    = (i32)b1;
    r.flags = flags;
    bl->runs = push(w->perm, bl->runs, r);
    w->x += adv;
}

// Lay out pieces [p0, p1) of the layout's pieces from the current pen.
static void wrappieces(Wrap *w, i32 p0, i32 p1)
{
    Measure *m = w->m;
    for (i32 p = p0; p < p1; p++) {
        Piece *pc = &w->pieces[p];
        wrapfont(w, pc->style);

        if (pc->flags & PIECE_HARD) {
            addrun(w, p, 0, pc->text.len, 0, RUN_NODRAW);
            endline(w);
            continue;
        }
        f32 kbdroom = (KBD_MARGIN + KBD_PAD) * m->font(m->ctx, 0).lineh;
        b32 kbd     = pc->style & STYLE_KBD;
        if (pc->flags & PIECE_KBD0) {
            addrun(w, p, 0, 0, kbdroom, RUN_NODRAW|RUN_KBD0);
        }
        if (pc->flags & PIECE_SOFT) {
            f32 adv = m->advance(m->ctx, pc->style, ' ');
            addrun(w, p, 0, pc->text.len, adv, RUN_NODRAW);
            w->prev     = ' ';
            w->canbreak = 1;
            w->bpiece   = p;
            w->bbyte    = pc->text.len;
            w->bruns    = (i32)w->bl->runs.len;
            continue;
        }

        Str s = pc->text;
        for (iz i = 0; i < s.len;) {
            iz  start = i;
            i32 cp    = utf8decode(s, &i);
            if (cp == '\n') {  // a code line ends
                addrun(w, p, start, i, 0, RUN_NODRAW);
                endline(w);
                continue;
            }

            f32 adv   = 0;
            u32 flags = 0;
            if (cp=='\t' && w->code) {
                // Stops every 4 of its own font's spaces: code's, not
                // the prose font's
                f32 tab = 4*m->advance(m->ctx, pc->style, ' ');
                tab = tab>=1 ? tab : 1;  // a face with no space's width
                f32 col = w->x - w->x0;
                adv   = tab*(f32)((i32)(col/tab) + 1) - col;
                flags = RUN_NODRAW;
            } else {
                adv = m->advance(m->ctx, pc->style, cp);
            }

            b32 empty = (i32)w->bl->runs.len == w->run0;
            if (!empty && !w->code && !kbd && cjkbreak(w->prev, cp)) {
                w->canbreak = 1;  // before this one
                w->bpiece   = p;
                w->bbyte    = start;
                w->bruns    = (i32)w->bl->runs.len;
            }
            if (!empty && w->x+adv > w->x0+w->width && !piecespace(cp)) {
                if (w->canbreak && !w->code) {
                    // Move everything after the break to a new line.
                    w->bl->runs.len = w->bruns;
                    Run *r = &w->bl->runs[w->bruns-1];
                    if (r->piece==w->bpiece && r->b1>w->bbyte) {
                        r->b1 = (i32)w->bbyte;  // cut within the run
                        r->w  = measure(m, w->pieces[r->piece].style,
                                        {w->pieces[r->piece].text.data+r->b0,
                                         r->b1-r->b0});
                    }
                    i32 bp = w->bpiece;
                    iz  bb = w->bbyte;
                    endline(w);
                    // Resume from the break.
                    if (bb == w->pieces[bp].text.len) {
                        p = bp;  // the loop increments past it
                        goto nextpiece;
                    }
                    p  = bp;
                    pc = &w->pieces[p];
                    s  = pc->text;
                    i  = bb;
                    wrapfont(w, pc->style);
                    continue;
                }
                // No break on the line: the cap's room before it goes
                // with it to the next
                Run pad = w->bl->runs[w->bl->runs.len-1];
                b32 kbd0 = pad.flags & RUN_KBD0;
                if (kbd0) {
                    w->bl->runs.len--;
                    w->x -= pad.w;
                }
                endline(w);
                if (kbd0) {
                    addrun(w, pad.piece, pad.b0, pad.b1, pad.w, pad.flags);
                }
            }

            addrun(w, p, start, i, adv, flags);
            w->prev = cp;
            if (piecespace(cp) && !w->code && !kbd) {
                w->canbreak = 1;
                w->bpiece   = p;
                w->bbyte    = i;
                w->bruns    = (i32)w->bl->runs.len;
            }
        }
        if (pc->flags & PIECE_KBD1) {
            addrun(w, p, pc->text.len, pc->text.len, kbdroom, RUN_NODRAW|RUN_KBD1);
        }
        nextpiece:;
    }
}

static void adddeco(Wrap *w, i32 kind, f32 x, f32 y, f32 dw, f32 dh, Str text)
{
    Deco d = {};
    d.kind = kind;
    d.x    = x;
    d.y    = y;
    d.w    = dw;
    d.h    = dh;
    d.text = text;
    w->bl->decos = push(w->perm, w->bl->decos, d);
}

static Str markertext(Arena *perm, DocBlock *b)
{
    if (b->task) {
        return b->task==2 ? Str("\xe2\x98\x91") : Str("\xe2\x98\x90");  // ☑ ☐
    } else if (b->number < 0) {
        static Str bullets[] = {"\xe2\x80\xa2", "\xe2\x97\xa6", "\xe2\x96\xaa"};
        return bullets[(b->depth-1) % countof(bullets)];
    }
    Buf buf(perm, 16);
    print(&buf, (i64)b->number);
    putbyte(&buf, '.');
    return finish(&buf);
}

// Left edge of a block's text: list and quote indentation.
static f32 blockindent(Spacing *sp, DocBlock *b)
{
    return (f32)b->depth*sp->indent + (f32)b->quote*sp->quote;
}

// The width a block's text has in a layout's width: past its indent,
// but 4 em at least, so that deep nesting overflows rather than
// vanishes.
static f32 blockroom(Spacing *sp, DocBlock *b, f32 width)
{
    f32 w0 = width - blockindent(sp, b);
    f32 mn = width<4*sp->em ? width : 4*sp->em;
    return w0<mn ? mn : w0;
}

// Block bi's image box at a width, from the hook, else none.
static ImgBox imagebox(Measure *m, Doc *d, i32 bi, f32 width)
{
    DocBlock *b = &d->blocks[bi];
    if (b->type!=DOC_IMAGE || !m->image || !m->at) {
        return {};
    }
    return m->image(m->imgctx, m->at, d->links[b->img], width);
}

// A chart block's box at a width (DOC_CODE with chart set): the hook's,
// once its fence is closed; before, none while it streams, else a note
// that it isn't closed. None without the hook.
static ImgBox chartbox(Measure *m, Doc *d, i32 bi, f32 width)
{
    DocBlock *b = &d->blocks[bi];
    ImgBox    r = {};
    if (b->type!=DOC_CODE || !b->chart || !m->chart) {
        return r;
    } else if (!b->closed) {
        r.note = !m->streaming;
        r.key  = r.note ? 0x9c0a5e11e0f0c105u : 0;
        return r;
    }
    return m->chart(m->imgctx, m, d, bi, width);
}

static Wrap newwrap(Arena *perm, Measure *m, BlockLayout *bl, Piece *pieces)
{
    Wrap w = {};
    w.perm   = perm;
    w.m      = m;
    w.bl     = bl;
    w.pieces = pieces;
    FontMetrics f = m->font(m->ctx, 0);
    w.lineh  = f.lineh;
    w.ascent = f.ascent;
    return w;
}

// Lay out one block (not a table cell) at the given width.
static BlockLayout *layoutblock(Arena *perm, Measure *m, Doc *d, i32 bi,
                                f32 width, f32 scale)
{
    DocBlock       *b  = &d->blocks[bi];
    BlockLayout *bl = alloc<BlockLayout>(perm);
    bl->hash    = b->hash;
    bl->width   = width;
    bl->scale   = scale;
    bl->nblocks = 1;

    Spacing sp = spacing(m);
    f32     x0 = blockindent(&sp, b);
    f32     w0 = blockroom(&sp, b, width);

    Wrap w = newwrap(perm, m, bl, d->pieces.data+b->piece0);
    w.x0    = x0;
    w.x     = x0;
    w.width = w0;

    // A chart: drawn in place of its code, else maybe a note above it
    ImgBox cb    = chartbox(m, d, bi, w0);
    b32    drawn = cb.w>0 && cb.h>0;
    f32    noteh = 0;  // the note's line, and the gap under it
    if (!drawn && cb.note) {
        FontMetrics f = m->font(m->ctx, STYLE_DIM);
        Line l = {};
        l.h    = f.lineh;
        l.base = f.ascent;
        bl->lines = push(perm, bl->lines, l);
        noteh = f.lineh + sp.tight;
    }

    if (b->type==DOC_CODE && !drawn) {
        w.code   = 1;
        w.x0    += sp.pad;
        w.x      = w.x0;
        w.width -= 2*sp.pad;
        w.y      = noteh + sp.pad;
        FontMetrics f = m->font(m->ctx, STYLE_CODE);
        w.lineh  = f.lineh;
        w.ascent = f.ascent;
    }
    if (b->type == DOC_LINE) {
        // A file's line: code, but with no box around it, every row
        // in the code font's height
        w.code      = 1;
        w.basestyle = STYLE_CODE;
        FontMetrics f = m->font(m->ctx, STYLE_CODE);
        w.lineh  = f.lineh;
        w.ascent = f.ascent;
    }

    if (b->type == DOC_HR) {
        f32 h = sp.em;
        adddeco(&w, DECO_RULE, x0, h/2 - 1, w0, 2, "");
        bl->h = h;
        return bl;
    }

    ImgBox box = imagebox(m, d, bi, w0);
    if (drawn) {
        // The chart: its code's first and last pieces, runs drawing
        // nothing across its box, so that a spec of thousands of pieces
        // has two runs, on one line its height
        i32 n = b->npiece<2 ? b->npiece : 2;
        for (i32 i = 0; i < n; i++) {
            Run r = {};
            r.piece = i ? b->npiece-1 : 0;
            r.x     = x0 + cb.w*(f32)i/(f32)n;
            r.w     = cb.w / (f32)n;
            r.b1    = (i32)w.pieces[r.piece].text.len;
            r.flags = RUN_NODRAW;
            bl->runs = push(perm, bl->runs, r);
        }
        Line l = {};
        l.h    = cb.h;
        l.base = w.ascent;  // a list marker beside its top
        l.nrun = (i32)bl->runs.len;
        bl->lines = push(perm, bl->lines, l);
        w.y = cb.h;
        adddeco(&w, DECO_CHART, x0, 0, cb.w, cb.h, "");
    } else if (box.w>0 && box.h>0) {
        // The image: its alt text's pieces, runs drawing nothing side by
        // side across its box, on one line its height
        f32 pw = box.w / (f32)(b->npiece>0 ? b->npiece : 1);
        for (i32 i = 0; i < b->npiece; i++) {
            Run r = {};
            r.x     = x0 + pw*(f32)i;
            r.w     = pw;
            r.piece = i;
            r.b1    = (i32)w.pieces[i].text.len;
            r.flags = RUN_NODRAW;
            bl->runs = push(perm, bl->runs, r);
        }
        Line l = {};
        l.h    = box.h;
        l.base = w.ascent;  // a list marker beside its top
        l.nrun = (i32)bl->runs.len;
        bl->lines = push(perm, bl->lines, l);
        w.y = box.h;
    } else {
        wrappieces(&w, 0, b->npiece);
        if ((i32)bl->runs.len>w.run0 || bl->lines.len==(noteh>0 ? 1 : 0)) {
            endline(&w);  // the last line, or an empty block's one line
        }
        if (box.note) {
            endline(&w);  // the note's, drawn by the image's code
        }
    }

    f32 h = w.y;
    if (b->type==DOC_CODE && !drawn) {
        h += sp.pad;
        adddeco(&w, DECO_CODEBG, x0, noteh, w0, h-noteh, "");
    }
    if (b->item && bl->lines.len) {
        Line *l      = &bl->lines[0];
        Str   marker = markertext(perm, b);
        f32   mw     = measure(m, 0, marker);
        f32   mx     = x0 - mw - 0.4f*sp.em;
        adddeco(&w, DECO_MARKER, mx, l->y + l->base, mw, 0, marker);
    }
    for (i32 q = 0; q < b->quote; q++) {
        f32 qx = (f32)b->depth*sp.indent + (f32)q*sp.quote + 0.2f*sp.em;
        adddeco(&w, DECO_QUOTE, qx, 0, 0.18f*sp.em, h, "");
    }
    bl->h = h;
    return bl;
}

struct TableShape {
    u64 hash;   // of every cell
    i32 n;      // cells
    i32 nrows;
    i32 ncols;
};

static TableShape tableshape(Doc *d, i32 bi)
{
    TableShape r     = {};
    DocBlock     *first = &d->blocks[bi];
    Hash64     h     = {};
    for (; bi+r.n < d->blocks.len; r.n++) {
        DocBlock *c = &d->blocks[bi+r.n];
        if (c->type!=DOC_CELL || c->table!=first->table) break;
        r.ncols = c->col+1>r.ncols ? c->col+1 : r.ncols;
        r.nrows = c->row+1>r.nrows ? c->row+1 : r.nrows;
        hashword(&h, c->hash);
    }
    r.hash = hashfinal(&h);
    return r;
}

// The widest word of a cell's pieces, as wrappieces breaks them: at
// spaces and line breaks, and between CJK characters.
static f32 cellword(Measure *m, Piece *pieces, i32 npiece)
{
    f32 best = 0;
    f32 word = 0;
    i32 prev = ' ';
    for (i32 k = 0; k < npiece; k++) {
        Piece *pc = &pieces[k];
        if (pc->flags & (PIECE_HARD|PIECE_SOFT)) {
            word = 0;
            prev = ' ';
            continue;
        }
        for (iz i = 0; i < pc->text.len;) {
            i32 cp = utf8decode(pc->text, &i);
            if (cp=='\n' || piecespace(cp)) {
                word = 0;
            } else {
                word = cjkbreak(prev, cp) ? 0 : word;
                word += m->advance(m->ctx, pc->style, cp);
                best = word>best ? word : best;
            }
            prev = cp;
        }
    }
    return best;
}

// Column widths in avail, from each column's natural and least widths,
// much as a browser sizes a table: natural widths if they fit; else
// each column its least, and the room left shared by how much more each
// would take, so a column of short words is never wrapped to make room
// for a column of prose. Least widths that don't fit go to the narrow
// columns whole, the rest sharing what is left evenly.
static f32 *columnwidths(Arena *perm, f32 *natural, f32 *least, i32 ncols, f32 avail)
{
    f32 *w     = alloc<f32>(perm, ncols);
    f32  total = 0;
    f32  lsum  = 0;
    for (i32 c = 0; c < ncols; c++) {
        total += natural[c];
        lsum  += least[c];
    }
    if (total <= avail) {
        for (i32 c = 0; c < ncols; c++) {
            w[c] = natural[c];
        }
    } else if (lsum <= avail) {
        f32 room = avail - lsum;
        f32 more = total - lsum;
        for (i32 c = 0; c < ncols; c++) {
            w[c] = least[c] + (more>0 ? room*(natural[c]-least[c])/more : 0);
        }
    } else {
        b32 *fixed = alloc<b32>(perm, ncols);
        f32  left  = avail;
        i32  open  = ncols;
        for (b32 again = 1; again && open;) {
            again = 0;
            f32 share = left / (f32)open;
            for (i32 c = 0; c < ncols; c++) {
                if (!fixed[c] && least[c]<=share) {
                    fixed[c] = 1;
                    w[c]     = least[c];
                    left    -= least[c];
                    open--;
                    again    = 1;
                }
            }
        }
        for (i32 c = 0; c < ncols; c++) {
            w[c] = fixed[c] ? w[c] : left/(f32)open;
        }
    }
    return w;
}

// Lay out the table whose first cell is block bi.
static BlockLayout *layouttable(Arena *perm, Measure *m, Doc *d, i32 bi,
                                f32 width, f32 scale)
{
    DocBlock     *first = &d->blocks[bi];
    TableShape ts    = tableshape(d, bi);
    i32        n     = ts.n;
    i32        ncols = ts.ncols;
    i32        nrows = ts.nrows;

    BlockLayout *bl = alloc<BlockLayout>(perm);
    bl->hash    = ts.hash;
    bl->width   = width;
    bl->scale   = scale;
    bl->nblocks = n;
    bl->grid    = 1;

    Spacing sp    = spacing(m);
    f32     x0    = blockindent(&sp, first);
    f32     avail = width - x0;
    Piece  *base  = d->pieces.data + first->piece0;

    // Natural column widths, each cell on one line, and least widths,
    // each cell's widest word on a line of its own
    f32 *natural = alloc<f32>(perm, ncols);
    f32 *least   = alloc<f32>(perm, ncols);
    for (i32 i = 0; i < n; i++) {
        DocBlock *c  = &d->blocks[bi+i];
        f32    cw = 2*sp.pad;
        for (i32 k = 0; k < c->npiece; k++) {
            Piece *pc = &d->pieces[c->piece0+k];
            cw += pc->flags&(PIECE_HARD|PIECE_SOFT)
                ? m->advance(m->ctx, pc->style, ' ')
                : measure(m, pc->style, pc->text);
        }
        natural[c->col] = cw>natural[c->col] ? cw : natural[c->col];
        f32 lw = 2*sp.pad + cellword(m, d->pieces.data+c->piece0, c->npiece);
        least[c->col] = lw>least[c->col] ? lw : least[c->col];
    }
    for (i32 c = 0; c < ncols; c++) {
        natural[c] = natural[c]<3*sp.em ? 3*sp.em : natural[c];
        least[c]   = least[c]>natural[c] ? natural[c] : least[c];
    }
    f32 *colw = columnwidths(perm, natural, least, ncols, avail);
    f32 *colx = alloc<f32>(perm, ncols+1);
    colx[0] = x0;
    for (i32 c = 0; c < ncols; c++) {
        colx[c+1] = colx[c] + colw[c];
    }

    // Rows: lay out each cell in its column, then size the row.
    Wrap w = newwrap(perm, m, bl, base);
    f32  y = 0;
    i32  i = 0;
    for (i32 r = 0; r < nrows; r++) {
        f32 rowh = 0;
        for (; i<n && d->blocks[bi+i].row==r; i++) {
            DocBlock *c = &d->blocks[bi+i];
            w.x0    = colx[c->col] + sp.pad;
            w.x     = w.x0;
            w.width = colx[c->col+1] - colx[c->col] - 2*sp.pad;
            w.y     = y + sp.pad;
            w.run0  = (i32)bl->runs.len;
            iz  l0  = bl->lines.len;
            i32 rel = c->piece0 - first->piece0;
            wrappieces(&w, rel, rel+c->npiece);
            if ((i32)bl->runs.len > w.run0) {
                endline(&w);
            }
            // Alignment: shift the cell's lines within the column.
            for (iz l = l0; c->align && l < bl->lines.len; l++) {
                Line *ln = &bl->lines[l];
                if (!ln->nrun) continue;
                Run *last  = &bl->runs[ln->run0+ln->nrun-1];
                f32  slack = w.x0 + w.width - (last->x + last->w);
                f32  dx    = c->align==1 ? slack/2 : slack;
                for (i32 k = 0; dx>0 && k < ln->nrun; k++) {
                    bl->runs[ln->run0+k].x += dx;
                }
            }
            f32 ch = w.y + sp.pad - y;
            rowh = ch>rowh ? ch : rowh;
        }
        if (first->keyed) {
            adddeco(&w, DECO_HEADERBG, x0, y, colx[1]-x0, rowh, "");  // its keys
        } else if (r == 0) {
            adddeco(&w, DECO_HEADERBG, x0, y, colx[ncols]-x0, rowh, "");
        }
        adddeco(&w, DECO_GRID, x0, y, colx[ncols]-x0, 1, "");
        y += rowh;
    }
    adddeco(&w, DECO_GRID, x0, y, colx[ncols]-x0, 1, "");
    for (i32 c = 0; c <= ncols; c++) {
        adddeco(&w, DECO_GRID, colx[c], 0, 1, y, "");
    }
    bl->h = y;
    return bl;
}


// The layout cache: block layouts by (hash, width, scale), in a 4-ary
// hash trie in the cache arena.

struct LayoutCache {
    LayoutCache *child[4];
    u64          key;
    BlockLayout *bl;
};

static u64 layoutkey(u64 hash, f32 width, f32 scale)
{
    Hash64 h = {hash};
    hashword(&h, (u64)(i64)(width + 0.5f));
    hashword(&h, (u64)(i64)(scale*1000 + 0.5f));
    return hashfinal(&h);
}

// Whether a cached layout's runs all fall within the document's pieces
// from block bi's first. The key is a hash and nothing else, so a
// collision (a made one: the hash is not cryptographic) could hand over
// another block's layout. With this, it shows the wrong text at worst,
// and never reads past a piece.
static b32 layoutfits(BlockLayout *bl, Doc *d, i32 bi)
{
    iz     piece0 = d->blocks[bi].piece0;
    iz     npiece = d->pieces.len - piece0;
    Piece *pieces = d->pieces.data + piece0;
    for (iz i = 0; i < bl->runs.len; i++) {
        Run *r = &bl->runs[i];
        if (r->piece<0 || r->piece>=npiece || r->b0<0 || r->b0>r->b1 ||
            r->b1>pieces[r->piece].text.len) {
            return 0;
        }
    }
    return 1;
}

// The layout of block bi, from the cache or made and cached. Tables come
// whole from their first cell.
static BlockLayout *getlayout(LayoutCache **cache, Arena *perm, Measure *m,
                              Doc *d, i32 bi, f32 width, f32 scale)
{
    DocBlock *b    = &d->blocks[bi];
    u64    hash = b->type==DOC_CELL ? tableshape(d, bi).hash : b->hash;
    if (b->type == DOC_IMAGE) {
        Spacing sp = spacing(m);  // its box as layoutblock asks for it
        hash ^= imagebox(m, d, bi, blockroom(&sp, b, width)).key * 1111111111111111111u;
    } else if (b->type==DOC_CODE && b->chart) {
        Spacing sp = spacing(m);  // likewise a chart's
        hash ^= chartbox(m, d, bi, blockroom(&sp, b, width)).key * 1111111111111111111u;
    }
    u64    key  = layoutkey(hash, width, scale);
    LayoutCache **slot = cache;
    for (u64 h = key; *slot; h <<= 2) {
        if ((*slot)->key == key) {
            if (layoutfits((*slot)->bl, d, bi)) {
                return (*slot)->bl;
            }
            break;  // a collision: laid out afresh, and that one kept
        }
        slot = &(*slot)->child[h>>62];
    }
    BlockLayout *bl = b->type==DOC_CELL
        ? layouttable(perm, m, d, bi, width, scale)
        : layoutblock(perm, m, d, bi, width, scale);
    if (!*slot) {
        *slot = alloc<LayoutCache>(perm);
        (*slot)->key = key;
    }
    (*slot)->bl = bl;
    return bl;
}


// Messages: block layouts stacked with gaps

struct Placed {
    i32          block;  // first block covered
    f32          y;
    BlockLayout *bl;
};

struct MsgLayout {
    Slice<Placed> blocks;
    f32           width;
    f32           h;
};

static f32 blockgap(Spacing *sp, DocBlock *prev, DocBlock *b)
{
    if (b->cont) {
        return sp->tight;  // past an image, in the text it split
    } else if (prev->type==DOC_PLAIN && b->type==DOC_PLAIN) {
        return 0;
    } else if (prev->type==DOC_LINE && b->type==DOC_LINE) {
        return 0;  // so that a chunk's line k is its Placed k
    } else if (b->type==DOC_ITEM && (prev->type==DOC_ITEM || prev->depth<b->depth)) {
        return sp->tight;
    } else if (b->type == DOC_HEADING) {
        return 1.2f * sp->gap;
    }
    return sp->gap;
}

static MsgLayout layoutmsg(LayoutCache **cache, Arena *perm, Measure *m,
                           Doc *d, f32 width, f32 scale)
{
    MsgLayout r = {};
    r.width = width;
    Spacing sp = spacing(m);
    f32     y  = 0;
    for (i32 bi = 0; bi < d->blocks.len;) {
        BlockLayout *bl = getlayout(cache, perm, m, d, bi, width, scale);
        if (bi) {
            y += blockgap(&sp, &d->blocks[bi-1], &d->blocks[bi]);
        }
        Placed p = {bi, y, bl};
        r.blocks = push(perm, r.blocks, p);
        y  += bl->h;
        bi += bl->nblocks;
    }
    r.h = y;
    return r;
}


// Positions: between source offsets and points

// Source offset of byte i of a piece's display text.
static i32 pieceoff(Piece *p, iz i)
{
    if (p->flags & PIECE_SYNTH) {
        return p->off;
    } else if (p->len == p->text.len) {
        return p->off + (i32)i;
    }
    return i ? p->off+p->len : p->off;  // an entity is indivisible
}

// Source range of a run.
static i32 runbeg(Piece *pieces, Run *r)
{
    return pieceoff(&pieces[r->piece], r->b0);
}

static i32 runend(Piece *pieces, Run *r)
{
    return pieceoff(&pieces[r->piece], r->b1);
}

// The source offset at x within a run: the nearer edge of the character
// under it.
static i32 runhit(Measure *m, Piece *pieces, Run *r, f32 x)
{
    Piece *p = &pieces[r->piece];
    if (r->flags & RUN_NODRAW) {
        return x < r->x+r->w/2 ? runbeg(pieces, r) : runend(pieces, r);
    }
    f32 pen = r->x;
    Str s   = p->text;
    for (iz i = r->b0; i < r->b1;) {
        iz  start = i;
        f32 adv   = m->advance(m->ctx, p->style, utf8decode(s, &i));
        if (x < pen + adv/2) {
            return pieceoff(p, start);
        }
        pen += adv;
    }
    return runend(pieces, r);
}

// The x of a source offset within a run, clamped to its ends.
static f32 runx(Measure *m, Piece *pieces, Run *r, i32 off)
{
    Piece *p = &pieces[r->piece];
    if (off <= runbeg(pieces, r)) {
        return r->x;
    } else if (off >= runend(pieces, r)) {
        return r->x + r->w;
    } else if (p->flags&PIECE_SYNTH || p->len!=p->text.len || r->flags) {
        return r->x + r->w;
    }
    f32 pen = r->x;
    Str s   = p->text;
    iz  end = off - p->off;
    for (iz i = r->b0; i < end;) {
        pen += m->advance(m->ctx, p->style, utf8decode(s, &i));
    }
    return pen;
}

// The line of a block layout at y, or nearest to it; -1 if none.
static i32 linehit(BlockLayout *bl, f32 x, f32 y)
{
    if (!bl->lines.len) {
        return -1;
    }
    if (bl->grid) {
        // Table cells: the line whose box holds the point, else the
        // nearest by vertical then horizontal distance.
        i32 best  = 0;
        f32 bestd = 1e30f;
        for (iz i = 0; i < bl->lines.len; i++) {
            Line *l = &bl->lines[i];
            f32 dy = y<l->y ? l->y-y : y>l->y+l->h ? y-l->y-l->h : 0;
            f32 lx0 = l->nrun ? bl->runs[l->run0].x : 0;
            Run *last = l->nrun ? &bl->runs[l->run0+l->nrun-1] : 0;
            f32 lx1 = last ? last->x+last->w : lx0;
            f32 dx = x<lx0 ? lx0-x : x>lx1 ? x-lx1 : 0;
            f32 d  = dy*1000 + dx;
            if (d < bestd) {
                bestd = d;
                best  = (i32)i;
            }
        }
        return best;
    }
    iz lo = 0, hi = bl->lines.len;
    while (hi-lo > 1) {
        iz mid = lo + (hi - lo)/2;
        if (bl->lines[mid].y <= y) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (i32)lo;
}

// The source offset nearest to (x, y) in a placed block. Points left of
// a line select its start, right of it its end.
static i32 blockhit(Measure *m, Doc *d, Placed *p, f32 x, f32 y)
{
    BlockLayout *bl     = p->bl;
    DocBlock       *b      = &d->blocks[p->block];
    Piece       *pieces = d->pieces.data + b->piece0;
    i32          li     = linehit(bl, x, y - p->y);
    if (li < 0) {
        return b->off0;
    }
    Line *l = &bl->lines[li];
    if (!l->nrun) {
        // An empty line: the end of the previous line's text, if any.
        for (i32 k = li-1; k >= 0; k--) {
            Line *pl = &bl->lines[k];
            if (pl->nrun) return runend(pieces, &bl->runs[pl->run0+pl->nrun-1]);
        }
        return b->off0;
    }
    Run *first = &bl->runs[l->run0];
    if (x < first->x) {
        return runbeg(pieces, first);
    }
    for (i32 k = 0; k < l->nrun; k++) {
        Run *r = &bl->runs[l->run0+k];
        if (x < r->x+r->w) {
            return runhit(m, pieces, r, x);
        }
    }
    Run *last = &bl->runs[l->run0+l->nrun-1];
    if (last->flags & RUN_NODRAW) {
        return runbeg(pieces, last);  // before the break, not after it
    }
    return runend(pieces, last);
}

// A row of a message laid out by layoutmsg: its top, relative to the
// message's top, its height, and an x on it.
struct MsgRow {
    f32 y;
    f32 h;
    f32 x;
};

// The row holding a source offset in a message laid out by layoutmsg:
// the first of the rows that begin last at or before it, an empty line
// of a file at its own offset, else all zero. With m, x is the offset's
// place on the row, in the last of its runs that begins at or before
// it, or 0 on an empty row.
static MsgRow msgrowat(Measure *m, Doc *d, MsgLayout *ml, i32 off)
{
    MsgRow  r      = {};
    i32     best   = -1;
    Line   *row    = 0;
    Placed *rowp   = 0;
    Piece  *rowpcs = 0;
    for (iz k = 0; k < ml->blocks.len; k++) {
        Placed      *p      = &ml->blocks[k];
        BlockLayout *bl     = p->bl;
        DocBlock    *blk    = &d->blocks[p->block];
        Piece       *pieces = d->pieces.data + blk->piece0;
        for (iz i = 0; i < bl->lines.len; i++) {
            Line *l = &bl->lines[i];
            i32   b = 0;
            if (l->nrun) {
                b = runbeg(pieces, &bl->runs[l->run0]);
            } else if (blk->type == DOC_LINE) {
                b = blk->off0;  // an empty line of a file, at its own offset
            } else {
                continue;
            }
            if (b<=off && b>best) {
                best   = b;
                row    = l;
                rowp   = p;
                rowpcs = pieces;
            }
        }
    }
    if (!row) {
        return r;
    }
    r.y = rowp->y + row->y;
    r.h = row->h;
    if (m && row->nrun) {
        Run *runs = rowp->bl->runs.data + row->run0;
        i32  k    = 0;
        for (i32 j = 1; j < row->nrun; j++) {
            k = runbeg(rowpcs, &runs[j])<=off ? j : k;
        }
        r.x = runx(m, rowpcs, &runs[k], off);
    }
    return r;
}

// The top of the line holding a source offset in a message laid out by
// layoutmsg, relative to the message's top: the first of the lines that
// begin last at or before it, or 0 if none does.
static f32 msgy(Doc *d, MsgLayout *ml, i32 off)
{
    return msgrowat(0, d, ml, off).y;
}

// The first offset in [off, end) that a row of a message laid out by
// layoutmsg begins at, else off: a source line's first character shown,
// past markup that is not (a heading's "## "), which msgrowat would put
// on the row before.
static i32 msgrowfrom(Doc *d, MsgLayout *ml, i32 off, i32 end)
{
    i32 best = end;
    for (iz k = 0; k < ml->blocks.len; k++) {
        Placed      *p      = &ml->blocks[k];
        BlockLayout *bl     = p->bl;
        DocBlock    *blk    = &d->blocks[p->block];
        Piece       *pieces = d->pieces.data + blk->piece0;
        for (iz i = 0; i < bl->lines.len; i++) {
            Line *l = &bl->lines[i];
            i32   b = l->nrun ? runbeg(pieces, &bl->runs[l->run0]) : -1;
            best = b>=off && b<best ? b : best;
        }
    }
    return best<end ? best : off;
}

// The source offset nearest to (x, y) in a message laid out by
// layoutmsg, at y relative to the message's top.
static i32 msghit(Measure *m, Doc *d, MsgLayout *ml, f32 x, f32 y)
{
    if (!ml->blocks.len) {
        return 0;
    }
    iz lo = 0, hi = ml->blocks.len;
    while (hi-lo > 1) {
        iz mid = lo + (hi - lo)/2;
        if (ml->blocks[mid].y <= y) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    Placed *p = &ml->blocks[lo];
    if (y > p->y+p->bl->h && lo+1<ml->blocks.len) {
        // In the gap below: whichever block is nearer.
        Placed *n = &ml->blocks[lo+1];
        if (n->y-y < y-(p->y+p->bl->h)) p = n;
    }
    return blockhit(m, d, p, x, y);
}
