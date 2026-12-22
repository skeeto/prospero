// Markdown documents: md4c's events flattened into blocks of pieces
//
// A message's markdown becomes a list of leaf blocks (paragraphs,
// headings, code, list item text, rules, table cells), each a run of
// styled pieces. Containers (lists and quotes) do not become blocks of
// their own, but annotate the leaves inside them with their depth.
//
// Every piece remembers where it came from: off and len give its range
// in the source, so a selection can be kept as source offsets, survive
// a re-parse, and be copied as text or as markdown. Text md4c makes up
// (break newlines, indentation, U+FFFD) is synthetic: len 0, at the
// nearest source offset. md4c's dialect is GitHub's, with raw HTML off
// so that text like Vec<T> or <thinking> stays visible. The one tag
// read is <kbd>, a key or a shortcut, as <kbd>Ctrl+,</kbd>: its text
// is drawn as a key cap (STYLE_KBD), the tags themselves hidden. Not in
// what the user typed, which is shown as written.
//
// An image of a file, ![alt](path), is a block of its own (DOC_IMAGE):
// the paragraph or list item text it is in ends before it, and what
// follows continues that text (DocBlock.cont), as a browser puts a
// large image on a line of its own. Its pieces are its alt text, shown
// when the image is not, else its file's name. Images elsewhere (in a
// heading, a table cell or a link) and images from URLs stay alt text.
//
// Math is TeX between $ or $$ (md4c's spans, and Pandoc's rule that
// keeps prices text: no blank just inside a $, no digit after it), or
// between \( and \) or \[ and \] (escaped brackets to md4c, paired here,
// in one block). A formula is one piece, PIECE_MATH, its text the TeX
// with its delimiters as written, joined on one line, and its source
// range all of it: indivisible, as an entity is. $$ and \[ are display
// math (PIECE_DISPLAY), which in a paragraph's or list item's text is a
// block of its own (DOC_MATH), as an image is. math.cpp checks each
// formula here: one that fails is inline code (STYLE_CODE), and a
// DOC_MATH block keeps why (DocBlock.why). Until its closing delimiter
// arrives, a formula is text.
//
// Code blocks go through the highlighter, which splits their pieces at
// token boundaries. Concatenated, a code block's piece texts are its
// code exactly, tabs and trailing spaces included, which is what makes
// copied code byte-exact.
//
// A source file's text is no markdown: parsesource makes a DOC_LINE
// block of each line, highlighted from tokens over the whole file.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    DOC_PARA,
    DOC_HEADING,
    DOC_CODE,
    DOC_ITEM,   // text of a tight list item, outside any paragraph
    DOC_HR,
    DOC_CELL,   // a table cell
    DOC_PLAIN,  // a line of plain text, not markdown
    DOC_LINE,   // a line of a source file, highlighted (parsesource)
    DOC_IMAGE,  // an image of a file, its alt text the pieces
    DOC_MATH,   // display math, its one piece the formula (PIECE_MATH)
};

enum : i32 {
    STYLE_BOLD   = 1<<0,
    STYLE_ITALIC = 1<<1,
    STYLE_CODE   = 1<<2,   // monospace: code spans and blocks
    STYLE_STRIKE = 1<<3,
    STYLE_LINK   = 1<<4,
    STYLE_HEADER = 1<<5,   // table header cell
    STYLE_DIM    = 1<<6,   // de-emphasized: reasoning, notes
    STYLE_KBD    = 1<<7,   // a key or shortcut, drawn as a key cap
    STYLE_HSHIFT = 8,      // heading level 1-6 in bits 8-10
    STYLE_HMASK  = 7<<STYLE_HSHIFT,
};

enum : u8 {
    PIECE_SYNTH = 1<<0,  // display text with no source bytes
    PIECE_HARD  = 1<<1,  // a hard line break
    PIECE_SOFT  = 1<<2,  // a soft line break: a space when wrapped
    PIECE_CAND  = 1<<3,  // an inline-code span that may name a file
    PIECE_KBD0  = 1<<4,  // the first piece of a <kbd> span
    PIECE_KBD1  = 1<<5,  // and its last
    PIECE_MATH  = 1<<6,  // a formula, its text its TeX with delimiters
    PIECE_DISPLAY = 1<<7,  // a formula in display style ($$, \[)
};

// What a parse may allocate, past which it stops, gives it all back,
// and the message is shown as plain text (#162). Per byte of source,
// measured: plain prose about 6 bytes, prose with a span or a link a
// line 20 to 30, nested lists and tables of short cells 90 to 180, and
// wide tables of empty cells over 1000. Plain text, the fallback, costs
// 90 to 180 a byte for short lines. This is enough for every message up
// to the old 1 MiB cap but the last kind, which no cache could hold.
// Layout is mostly small beside the parse, but for a formula: about 1.5
// KiB laid out whatever the width (MathRun's glyphs), and up to about
// 220 bytes a byte of its TeX (relations), three times over in a table
// cell, whose widths lay it out and keep it (layout.cpp's piecewidth,
// cellword). The budget counts that (Doc.mathcost), so that formulas,
// cheap to parse, are never laid out past it.
enum : iz {
    DOC_MAXCOST  = (iz)256 << 20,
    DOC_MATHCOST = (iz)2 << 10,  // a formula's layout, counted as parsed
    DOC_MATHBYTE = 256,          // and a byte of its TeX's
};

enum : i32 {
    DOC_MAXDEPTH = 32,        // list and quote nesting tracked
    DOC_DIAGRAMS = 50,        // a message's diagrams that are drawn
    DOC_MAXSIZE  = 2 << 20,   // larger messages are shown as plain text
    DOC_HLMAX    = 2 << 20,   // source text past this is not highlighted
};

struct Piece {
    i32 off;    // source offset; synthetic text: the nearest one
    i32 len;    // source bytes covered: 0 if synthetic, 5 for "&amp;"
    Str text;   // display text, usually a slice of the source
    i32 style;  // STYLE_*
    u8  hl;     // HL_* class in code blocks
    u8  flags;  // PIECE_*
    i32 link;   // index into Doc.links, -1 if none
};

// Whether a piece is one unit, its text not a slice of its source range
// byte for byte: an entity ("&amp;"), or a formula.
static b32 pieceatomic(Piece *p)
{
    // A formula refused is code, as written: it wraps as text
    b32 math = p->flags&PIECE_MATH && !(p->style&STYLE_CODE);
    return math || p->len!=p->text.len;
}

struct DocBlock {
    i32 off0, off1;   // source range covered by its pieces
    i32 piece0;
    i32 npiece;
    i32 type;         // BLOCK_*
    i32 level;        // heading level
    i32 depth;        // list nesting
    i32 quote;        // blockquote nesting
    i32 number;       // ordered item number, or -1 for a bullet
    u8  item;         // first block of a list item: draw its marker
    u8  task;         // 0 none, 1 open, 2 done
    u8  align;        // cells: 0 left, 1 center, 2 right
    u8  fence;        // code: fenced (vs indented)
    u8  fencech;      // code: its fence's character, '`' or '~'
    u8  closed;       // code: fenced, and its closing fence came
    u8  chart;        // code: fenced, its lang a chart's or a diagram's
                      // (chartlang's CHL_*), drawn as one
    i32 fence1;       // code: closed, the end of its closing fence's line
    Str lang;         // code: the fence's info word
    Str code;         // code: its text, as highlighted
    u64 codekey;      // code: its text's and lang's hash (HlMemo's key)
    i32 codenth;      // code: a chart's, the earlier charts with its codekey
    i32 table;        // cells: table index in the document
    i32 row, col;     // cells: position, header row 0
    u8  keyed;        // cells: a frontmatter's, keys in column 0, no header row
    u8  cont;         // continues the text an image split: no gap before
    i32 img;          // image: its source, an index into Doc.links
    Str why;          // math: why it isn't drawn (math.cpp), else empty
    u64 hash;         // everything layout depends on: the cache key
};

// An inline-code span outside any link that may name a file (codepath):
// not a link, and kept out of Doc.links, until its file is found
// (ui.cpp's codelinks). Its one piece is flagged PIECE_CAND.
struct DocCand {
    i32 off;   // its text's source range
    i32 len;
    Str text;  // the span's text, a reference as fileref takes it
};

struct Doc {
    Str          src;
    Slice<DocBlock> blocks;
    Slice<Piece> pieces;
    Slice<Str>   links;
    Slice<i32>   images;  // the links that are images' sources
    Slice<DocCand> cands; // in source order
    i32          ntables;
    i32          charts; // code blocks drawn as charts or diagrams (DocBlock.chart)
    i32          diagrams; // diagrams seen, those past DOC_DIAGRAMS left as code
    i32          maths;  // formulas (PIECE_MATH)
    iz           mathcost;  // their layout, as the budget counts it (DOC_MATHCOST)
    b32          plain;  // parsed as plain text
};

// Highlighted code blocks, memoized by content (a 4-ary hash trie).
struct HlMemo {
    HlMemo      *child[4];
    u64          key;
    Slice<HlTok> toks;
};

struct DocParse {
    Arena   *perm;
    Doc     *doc;
    HlMemo **memo;
    u8      *base;     // source bounds, for telling synthetic text apart
    iz       size;
    i32      lastoff;  // end of the last source text seen
    i32      cur;      // open leaf block, -1 if none
    i32      indent0;  // first piece of a code line's indentation, or -1
    i32      indentcols;
    i32      ordered[DOC_MAXDEPTH];  // per list level: next number, -1 bullet
    i32      depth;    // list nesting, uncapped
    i32      quote;    // quote nesting, uncapped
    i32      items;    // open list items, uncapped
    b32      pending;  // an item began and its marker is not yet shown
    u8       task;     // the pending item's task state
    i32      bold, italic, code, strike;  // span nesting counts
    i32      link;     // innermost open link, -1 if none
    i32      cand;     // an open code span's first piece, -1 if in a link
    i32      imgs;     // open image spans, an image's alt text holding more
    i32      outer;    // the link the open image is in, -1 if none
    i32      resume;   // after an image block: 1 + the type of the text it
                       // split, which what follows continues, else 0
    i32      table, row, col;
    u8       align;
    b32      header;
    b32      hardbreaks;  // a soft line break is a hard one, as typed
    b32      kbdtags;  // <kbd> spans are read (not in what was typed)
    b32      kbd;      // in a <kbd> span
    b32      kbd0;     // its first piece is still to come
    i32      math;     // in md4c's $ span: its delimiter's length, else 0
    i32      math0;    // the $ span's first piece, its opener
    i32      mathopen; // and its opener's source offset, -1 till placed
    u8       tex;      // a pending \( or \[: '(' or '[', else 0
    i32      tex0;     // its first piece, its opener's
    i32      texblock; // the block it is in
    byte    *start;    // perm's frontier when the parse began
    iz       budget;   // bytes it may allocate past start
    b32      over;     // stopped past its budget
    Slice<HlMemo **> memoset;  // memo slots filled, emptied if it stops
};

static i32 clampdepth(i32 d)
{
    return (i32)(d<DOC_MAXDEPTH ? d : DOC_MAXDEPTH);
}

static i32 curstyle(DocParse *p)
{
    i32 s = 0;
    s |= p->bold   ? STYLE_BOLD   : 0;
    s |= p->italic ? STYLE_ITALIC : 0;
    s |= p->code   ? STYLE_CODE   : 0;
    s |= p->strike ? STYLE_STRIKE : 0;
    s |= p->link>=0 ? STYLE_LINK  : 0;
    s |= p->header ? STYLE_HEADER : 0;
    s |= p->kbd    ? STYLE_KBD    : 0;
    return s;
}

// The first non-blank line from off, which ends a block's text, on:
// where a block with no text of its own (a rule, an empty code block)
// must be.
static i32 nextline(Str src, i32 off)
{
    iz i = off;
    if (i>0 && src[i-1]!='\n') {
        for (; i<src.len && src[i]!='\n'; i++) {}
        if (i < src.len) i++;
    }
    for (;;) {
        iz j = i;
        for (; j<src.len && (src[j]==' ' || src[j]=='\t' || src[j]=='\r'); j++) {}
        if (j<src.len && src[j]=='\n') {
            i = j + 1;
            continue;
        }
        return (i32)(i<src.len ? i : src.len);
    }
}

static i32 lineend(Str src, i32 off)
{
    iz i = off;
    for (; i<src.len && src[i]!='\n'; i++) {}
    return (i32)i;
}

// Where a fenced code block's closing fence ends, or -1 while it's
// open: the first line from off on that isn't blank (past a container's
// spaces, tabs and '>'), which md4c keeps as the code's, closes it if it
// is three or more of the fence's character and nothing else.
static i32 fenceclose(Str src, i32 off, u8 ch)
{
    for (iz i = off; i < src.len;) {
        iz e = lineend(src, (i32)i);
        iz j = i;
        for (; j<e && (src[j]==' ' || src[j]=='>' || src[j]=='\t' || src[j]=='\r'); j++) {}
        if (j == e) {
            i = e + 1;  // blank: the code's
            continue;
        }
        iz n = 0;
        for (; j<e && src[j]==ch; j++, n++) {}
        for (; j<e && (src[j]==' ' || src[j]=='\t' || src[j]=='\r'); j++) {}
        return n>=3 && j==e ? (i32)e : -1;
    }
    return -1;
}

static i32 openblock(DocParse *p, i32 type)
{
    Doc  *d = p->doc;
    DocBlock b = {};
    b.type   = type;
    b.piece0 = (i32)d->pieces.len;
    b.off0   = b.off1 = p->lastoff;
    b.depth  = clampdepth(p->depth);
    b.quote  = clampdepth(p->quote);
    b.number = -1;
    b.table  = -1;
    b.img    = -1;
    if (p->pending && p->depth>0) {
        // The first leaf of an item shows the item's marker.
        i32 lvl = p->depth<=DOC_MAXDEPTH ? p->depth-1 : DOC_MAXDEPTH-1;
        b.item   = 1;
        b.task   = p->task;
        b.number = p->ordered[lvl];
        if (p->ordered[lvl] >= 0) {
            p->ordered[lvl]++;
        }
        p->pending = 0;
    }
    d->blocks = push(p->perm, d->blocks, b);
    p->cur = (i32)d->blocks.len - 1;
    return p->cur;
}

// A line break, or blanks only.
static b32 blankpiece(Piece *pc)
{
    if (pc->flags & (PIECE_SOFT|PIECE_HARD)) {
        return 1;
    }
    for (iz i = 0; i < pc->text.len; i++) {
        if (pc->text[i]!=' ' && pc->text[i]!='\t') {
            return 0;
        }
    }
    return 1;
}

static void addpiece(DocParse *p, Piece pc)
{
    Doc *d = p->doc;
    if (p->cur>=0 || !p->resume) {
        // In the open block, else text outside any leaf: a tight list
        // item's, or stray.
        if (p->cur < 0) {
            openblock(p, p->items ? DOC_ITEM : DOC_PARA);
        }
    } else if (blankpiece(&pc)) {
        return;  // a break or blanks after an image, before what follows
    } else {
        // The rest of the text an image split
        i32 i = openblock(p, p->resume-1);
        d->blocks[i].cont = 1;
    }
    DocBlock *b = &d->blocks[p->cur];
    if (!b->npiece) {
        b->off0 = pc.off;
    }
    b->off1 = pc.off + pc.len;
    b->npiece++;
    d->pieces = push(p->perm, d->pieces, pc);
}

static b32 insource(DocParse *p, u8 *s)
{
    return s>=p->base && s<p->base+p->size;
}

// Decode the entities the transcript understands: numeric ones and the
// five named in XML. Others stay as written.
static Str decodeentity(Arena *perm, Str e)
{
    static struct { Str name; Str text; } named[] = {
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
        {"&quot;", "\""}, {"&apos;", "'"},
    };
    for (iz i = 0; i < countof(named); i++) {
        if (named[i].name == e) {
            return named[i].text;
        }
    }
    if (e.len>3 && e[1]=='#' && e[e.len-1]==';') {
        b32 hex = e[2]=='x' || e[2]=='X';
        i64 v   = 0;
        iz  i   = 2 + hex;
        if (i == e.len-1) {
            return e;
        }
        for (; i < e.len-1; i++) {
            u8  c = lowercase(e[i]);
            i32 n = digit(c) ? c-'0' : hex && c>='a' && c<='f' ? c-'a'+10 : -1;
            if (n<0 || n>=(hex?16:10)) {
                return e;
            }
            v = v*(hex?16:10) + n;
            if (v > 0x10ffff) {
                v = 0x110000;  // saturate: invalid
            }
        }
        if (!v || v>0x10ffff || (v>=0xd800 && v<=0xdfff)) {
            v = 0xfffd;
        }
        Str r = {allocbytes(perm, 4), 0};
        r.len = utf8encode(r.data, (i32)v);
        return r;
    }
    return e;
}

static i32 nextcol(i32 col, u8 c)
{
    return c=='\t' ? (col+4) & ~3 : col+1;
}

// md4c makes up its own spaces for a code line's indentation. Recover
// the source's bytes when they span exactly those columns, so that tabs
// come through, given where the line's text begins.
static b32 rawindent(DocParse *p, i32 off, i32 cols, Piece *pc)
{
    Str src = {p->base, p->size};
    i32 ls  = off;
    for (; ls>0 && src[ls-1]!='\n'; ls--) {}
    i32 bs = off;
    for (; bs>ls && (src[bs-1]==' ' || src[bs-1]=='\t'); bs--) {}

    i32 col = 0;
    for (i32 i = ls; i < bs; i++) {
        col = nextcol(col, src[i]);
    }
    i32 end = col;
    for (i32 i = bs; i < off; i++) {
        end = nextcol(end, src[i]);
    }
    i32 target = end - cols;
    for (i32 i = bs; i < off; i++) {
        if (col == target) {
            pc->off   = i;
            pc->len   = off - i;
            pc->text  = {p->base+i, (iz)(off-i)};
            pc->flags = 0;
            return 1;
        }
        col = nextcol(col, src[i]);
    }
    return 0;
}

// The length of the tag, <kbd> (open) or </kbd>, that s starts with, in
// any case, or 0 if none.
static i32 kbdtag(Str s, b32 open)
{
    Str tag = open ? Str("<kbd>") : Str("</kbd>");
    return s.len>=tag.len && equalfold(takehead(s, tag.len), tag) ? (i32)tag.len : 0;
}

static void closeblock(DocParse *p);
static void trimbreaks(DocParse *p);

// The TeX between a formula's delimiters, [beg, end) of the source, on
// one line: a line break (LF, CRLF or a lone CR, as md4c takes them) is
// a space, and each line after the first drops its blanks and the
// quote's '>' marks before its text.
static Str mathsource(DocParse *p, i32 beg, i32 end)
{
    Str src = {p->base, p->size};
    Str r   = {src.data+beg, (iz)(end-beg)};
    if (find(r, "\n")<0 && find(r, "\r")<0) {
        return r;
    }
    Buf b(p->perm, end-beg);
    for (i32 i = beg; i < end;) {
        u8 c = src[i++];
        if (c == '\r' && i<end && src[i]=='\n') {
            continue;
        } else if (c!='\n' && c!='\r') {
            putbyte(&b, c);
            continue;
        }
        putbyte(&b, ' ');
        i32 marks = clampdepth(p->quote);
        for (; i < end; i++) {
            if (src[i]=='>' && marks) {
                marks--;
            } else if (src[i]!=' ' && src[i]!='\t') {
                break;
            }
        }
    }
    return {b.data, b.len};
}

// Display math in a paragraph's or list item's text, the open block's
// last piece, goes to a block of its own (DOC_MATH), as an image does
// (splitimage): what follows continues the text.
static void splitmath(DocParse *p, Str why)
{
    Doc      *d = p->doc;
    DocBlock *b = &d->blocks[p->cur];
    Piece     m = d->pieces[d->pieces.len-1];
    d->pieces.len--;
    b->npiece--;
    i32 type = b->type;
    b32 cont = b->cont;
    if (b->npiece) {
        trimbreaks(p);
    }
    if (b->npiece) {
        closeblock(p);
        cont = 1;
        openblock(p, DOC_MATH);
    }
    b = &d->blocks[p->cur];
    b->type = DOC_MATH;
    b->cont = (u8)cont;
    b->why  = why;
    addpiece(p, m);
    closeblock(p);
    p->resume = type + 1;
}

// The pieces from first on, the open block's last, are a formula from
// its opener at open to its closer's end at close, each delimiter dl
// bytes: made one piece if it holds math. Dollar: its delimiters are $s.
static void addmath(DocParse *p, i32 first, i32 open, i32 close, i32 dl,
                    b32 display, b32 dollar)
{
    Doc *d = p->doc;
    if (p->cur<0 || first<d->blocks[p->cur].piece0) {
        return;  // not all in one block
    }
    for (iz i = first; i < d->pieces.len; i++) {
        Piece *pc = &d->pieces[i];
        if (pc->flags&(PIECE_CAND|PIECE_KBD0|PIECE_KBD1) || pc->style&(STYLE_CODE|STYLE_KBD)) {
            return;
        } else if (pc->link != d->pieces[first].link) {
            return;  // a link begins or ends inside: "[\(a](u) b\)"
        }
    }
    Str src   = {p->base, p->size};
    Str inner = mathsource(p, open+dl, close-dl);
    Str t     = trim(inner);
    if (!t.len) {
        return;
    }
    if (dollar && !display && (whitespace(inner[0]) || whitespace(inner[inner.len-1]))) {
        return;  // "costs $5 and earns $": no blank just inside a $
    }
    if (!dollar && display) {
        // "\[1\]" and "\[sic\]" are text that was escaped
        b32 words = 1;
        for (iz i = 0; i<t.len && words; i++) {
            u8 c = t[i];
            words = c==' ' || digit(c) || (lowercase(c)>='a' && lowercase(c)<='z');
        }
        if (words) return;
    }

    Piece pc = d->pieces[first];
    pc.off   = open;
    pc.len   = close - open;
    pc.hl    = 0;
    pc.flags = (u8)(PIECE_MATH | (display ? PIECE_DISPLAY : 0));
    if (inner.data == src.data+open+dl) {
        pc.text = {src.data+open, (iz)(close-open)};
    } else {
        Str o   = {src.data+open, dl};
        Str c   = {src.data+close-dl, dl};
        pc.text = concat(p->perm, concat(p->perm, o, inner), c);
    }

    // Checked here: a formula that fails is code, a block keeps why
    u8  whybuf[MATH_WHYMAX];
    Str why = {};
    {
        Arena    scratch = *p->perm;
        MathTree tree    = mathparse(&scratch, inner, display);
        why.len  = tree.why.len<MATH_WHYMAX ? tree.why.len : MATH_WHYMAX;
        why.data = whybuf;
        if (why.len) __builtin_memcpy(whybuf, tree.why.data, (uz)why.len);
    }
    if (why.len) {
        pc.style |= STYLE_CODE;
        why = clone(p->perm, why);
    }

    DocBlock *b = &d->blocks[p->cur];
    b->npiece    -= (i32)(d->pieces.len - first);
    d->pieces.len = first;
    d->maths++;
    d->mathcost += (DOC_MATHCOST + inner.len*DOC_MATHBYTE) * (b->type==DOC_CELL ? 3 : 1);
    addpiece(p, pc);
    p->lastoff = close;
    b = &d->blocks[p->cur];
    if (display && pc.link<0 && (b->type==DOC_PARA || b->type==DOC_ITEM)) {
        splitmath(p, why);
    }
}

// Whether the one byte at s was escaped: an odd run of backslashes
// before it in the source
static b32 escaped(DocParse *p, u8 *s)
{
    i32 n = 0;
    for (u8 *c = s; c>p->base && c[-1]=='\\'; c--) {
        n++;
    }
    return n & 1;
}

// A $ span's opener, before its first text at off: the $s back from it,
// past only line breaks, blanks and quote marks; as text until its
// closer comes and holds math
static void mathopener(DocParse *p, i32 off)
{
    Str src = {p->base, p->size};
    i32 at  = off;
    for (; at>0 && src[at-1]!='$'; at--) {}
    at -= p->math;
    if (at < p->lastoff) {
        return;  // not found: no math
    }
    p->mathopen = at;
    Piece pc = {};
    pc.off   = at;
    pc.len   = p->math;
    pc.text  = {src.data+at, (iz)pc.len};
    pc.style = curstyle(p);
    pc.link  = p->link;
    addpiece(p, pc);
    p->lastoff = at + pc.len;
}

static int mdtext(MD_TEXTTYPE type, MD_CHAR const *text, MD_SIZE size, void *ud)
{
    DocParse *p = (DocParse *)ud;
    u8       *s = (u8 *)text;
    if (p->math && p->mathopen<0 && insource(p, s)) {
        mathopener(p, (i32)(s - p->base));
    }

    // A <kbd> tag in plain text (with raw HTML off, md4c passes it on as
    // text): the text around it goes on as before, and the tag only
    // switches the style. A </kbd> with none open is text.
    // A loop over the tags, not a call per tag: md4c passes a whole line
    // at once, and a line of many tags would recurse as deep. The text
    // before a tag holds none, so its call goes one level only.
    for (b32 again = type==MD_TEXT_NORMAL && p->kbdtags && insource(p, s); again;) {
        again = 0;
        for (iz i = 0; i < (iz)size; i++) {
            if (s[i] != '<') {
                continue;
            }
            Str rest  = {s+i, (iz)size-i};
            i32 open  = kbdtag(rest, 1);
            i32 close = p->kbd ? kbdtag(rest, 0) : 0;
            if (!open && !close) {
                continue;
            }
            if (i) {
                mdtext(type, text, (MD_SIZE)i, ud);
            }
            Doc *d = p->doc;
            if (close && !p->kbd0 && d->pieces.len) {
                d->pieces[d->pieces.len-1].flags |= PIECE_KBD1;
            }
            p->kbd     = open>0;
            p->kbd0    = open>0;
            iz n       = open ? open : close;
            p->lastoff = (i32)(s + i + n - p->base);
            if (i+n >= (iz)size) {
                return 0;
            }
            text  += i + n;
            size  -= (MD_SIZE)(i + n);
            s      = (u8 *)text;
            again  = 1;
            break;
        }
    }

    Piece    pc = {};
    pc.style = curstyle(p);
    if (p->cur>=0 && p->doc->blocks[p->cur].type==DOC_HEADING) {
        pc.style |= p->doc->blocks[p->cur].level << STYLE_HSHIFT;
    } else if (p->cur>=0 && p->doc->blocks[p->cur].type==DOC_IMAGE) {
        pc.style |= STYLE_DIM;  // alt text, shown when its image is not
    }
    pc.link  = p->link;
    pc.text  = {s, (iz)size};
    if (p->kbd && p->kbd0) {
        pc.flags |= PIECE_KBD0;
        p->kbd0   = 0;
    }
    if (insource(p, s)) {
        pc.off = (i32)(s - p->base);
        pc.len = (i32)size;
    } else {
        pc.off    = p->lastoff;
        pc.flags |= PIECE_SYNTH;
    }

    switch (type) {
    case MD_TEXT_NULLCHAR:
        pc.text = "\xef\xbf\xbd";
        pc.len  = pc.flags&PIECE_SYNTH ? 0 : 1;
        break;
    case MD_TEXT_BR:
        pc.text   = "\n";
        pc.flags |= PIECE_HARD;
        break;
    case MD_TEXT_SOFTBR:
        pc.text   = "\n";
        pc.flags |= p->hardbreaks ? PIECE_HARD : PIECE_SOFT;
        break;
    case MD_TEXT_ENTITY:
        pc.text = decodeentity(p->perm, pc.text);
        break;
    case MD_TEXT_CODE:
        if (p->cur<0 || p->doc->blocks[p->cur].type!=DOC_CODE) {
            break;
        }
        if (pc.flags&PIECE_SYNTH && size && text[0]==' ') {
            // A code line's indentation, in chunks: kept as spaces unless
            // the source's own bytes are found when the text arrives.
            if (p->indent0 < 0) {
                p->indent0    = (i32)p->doc->pieces.len;
                p->indentcols = 0;
            }
            p->indentcols += (i32)size;
        } else if (!(pc.flags&PIECE_SYNTH) && p->indent0>=0) {
            Piece raw = pc;
            if (rawindent(p, pc.off, p->indentcols, &raw)) {
                Doc   *d = p->doc;
                DocBlock *b = &d->blocks[p->cur];
                b->npiece    -= (i32)(d->pieces.len - p->indent0);
                d->pieces.len = p->indent0;
                addpiece(p, raw);
            }
            p->indent0 = -1;
        } else {
            p->indent0 = -1;
        }
        break;
    default:
        break;
    }

    if (!(pc.flags & PIECE_SYNTH)) {
        p->lastoff = pc.off + pc.len;
    }

    // \( and \[ open a formula, \) and \] close it (in one block)
    u8 br = 0;
    if (type==MD_TEXT_NORMAL && size==1 && !p->code && !p->math && !p->kbd &&
            !(pc.flags&PIECE_SYNTH) && escaped(p, s)) {
        br = s[0];
    }
    if (br=='(' || br=='[') {
        p->tex  = br;
        p->tex0 = (i32)p->doc->pieces.len;
        addpiece(p, pc);
        p->texblock = p->cur;
        return 0;
    }
    addpiece(p, pc);
    if (p->tex && p->cur==p->texblock && br==(p->tex=='(' ? ')' : ']')) {
        Piece *o = &p->doc->pieces[p->tex0];
        b32    d = p->tex == '[';
        p->tex = 0;
        addmath(p, p->tex0, o->off-1, pc.off+1, 2, d, 0);
    }
    return 0;
}

// Split the code block's pieces at the highlighter's token boundaries.
static void highlightblock(DocParse *p, DocBlock *b)
{
    Doc *d     = p->doc;
    iz   total = 0;
    for (i32 i = 0; i < b->npiece; i++) {
        total += d->pieces[b->piece0+i].text.len;
    }
    if (!total) {
        return;
    }

    Str code = {allocbytes(p->perm, total), 0};
    for (i32 i = 0; i < b->npiece; i++) {
        Str t = d->pieces[b->piece0+i].text;
        copybytes(code.data+code.len, t.data, t.len);
        code.len += t.len;
    }

    u64 key = hash(code) ^ hash(b->lang)*0x9e3779b97f4a7c15u;
    b->code    = code;
    b->codekey = key;
    Slice<HlTok> toks = {};
    HlMemo **m = p->memo;
    if (m) {
        for (u64 h = key; *m; h <<= 2) {
            if ((*m)->key == key) break;
            m = &(*m)->child[h>>62];
        }
    }
    if (m && *m) {
        toks = (*m)->toks;
    } else {
        toks = highlight(p->perm, b->lang, code).toks;
        if (m) {
            *m = alloc<HlMemo>(p->perm);
            (*m)->key  = key;
            (*m)->toks = toks;
            p->memoset = push(p->perm, p->memoset, m);
        }
    }

    // The block's pieces are the last ones: copy them out, then rebuild.
    i32    n   = b->npiece;
    Piece *old = alloc<Piece>(p->perm, n);
    for (i32 i = 0; i < n; i++) {
        old[i] = d->pieces[b->piece0+i];
    }
    d->pieces.len = b->piece0;
    b->npiece     = 0;

    iz t   = 0;  // token index
    iz pos = 0;  // code offset of old[i]
    for (i32 i = 0; i < n; i++) {
        Piece o  = old[i];
        iz    pb = pos;
        iz    pe = pos + o.text.len;
        for (iz at = pb; at < pe;) {
            for (; t<toks.len && toks[t].end<=at; t++) {}
            iz    end = t<toks.len && toks[t].end<pe ? toks[t].end : pe;
            Piece q   = o;
            q.text = takehead(cuthead(o.text, at-pb), end-at);
            q.hl   = t<toks.len ? (u8)toks[t].cls : (u8)HL_PLAIN;
            if (!(o.flags & PIECE_SYNTH) && o.len==o.text.len) {
                q.off = o.off + (i32)(at - pb);
                q.len = (i32)(end - at);
            } else if (at > pb) {
                q.len = 0;  // the rest of a synthetic or entity piece
                q.off = o.off + o.len;
            }
            d->pieces = push(p->perm, d->pieces, q);
            b->npiece++;
            at = end;
        }
        pos = pe;
    }
}

// Whether the piece opens with "**": bold text right after its delimiter.
static b32 boldopen(DocParse *p, Piece *pc)
{
    return !(pc->flags&PIECE_SYNTH) && pc->style&STYLE_BOLD && pc->off>=2 &&
           p->base[pc->off-2]=='*' && p->base[pc->off-1]=='*';
}

// A paragraph whose every line opens with bold text, such as
// "**7. Title** — detail" lines one after another, is a list of lines
// as GitHub comments show it: its soft breaks become hard. A wrapped
// paragraph almost never has every line start that way.
static void boldlines(DocParse *p, DocBlock *b)
{
    Doc *d = p->doc;
    if (p->hardbreaks || (b->type!=DOC_PARA && b->type!=DOC_ITEM)) {
        return;
    }
    i32 nsoft  = 0;
    b32 atline = 1;
    for (i32 i = 0; i < b->npiece; i++) {
        Piece *pc = &d->pieces[b->piece0+i];
        if (pc->flags & (PIECE_SOFT|PIECE_HARD)) {
            nsoft += !!(pc->flags & PIECE_SOFT);
            atline = 1;
        } else if (atline) {
            if (!boldopen(p, pc)) {
                return;
            }
            atline = 0;
        }
    }
    for (i32 i = 0; nsoft && i<b->npiece; i++) {
        Piece *pc = &d->pieces[b->piece0+i];
        if (pc->flags & PIECE_SOFT) {
            pc->flags = (u8)((pc->flags & ~PIECE_SOFT) | PIECE_HARD);
        }
    }
}

// The layout cache key: what block b shows and how.
static u64 blockhash(Doc *d, DocBlock *b)
{
    Hash64 h = {};
    i64 attrs[] = {
        b->type, b->level, b->depth, b->quote, b->number, b->item, b->task,
        b->align, b->row, b->col, b->fence, b->keyed, b->cont, b->closed,
    };
    hashbytes(&h, attrs, sizeof(attrs));
    hashbytes(&h, b->lang.data, b->lang.len);
    if (b->type == DOC_IMAGE) {
        Str src = d->links[b->img];
        hashbytes(&h, src.data, src.len);
    }
    for (i32 i = 0; i < b->npiece; i++) {
        Piece *pc = &d->pieces[b->piece0+i];
        u8  fl = (u8)(pc->flags & ~PIECE_CAND);  // drawn, not laid out
        u64 w  = (u64)pc->style | (u64)pc->hl<<16 | (u64)fl<<24;
        hashword(&h, w);
        hashbytes(&h, pc->text.data, pc->text.len);
    }
    return hashfinal(&h);
}

// Whether line [s, e) holds only blanks and a container's '>' marks.
static b32 blankline(Str src, iz s, iz e)
{
    for (iz i = s; i < e; i++) {
        u8 c = src[i];
        if (c!=' ' && c!='\t' && c!='\r' && c!='>') {
            return 0;
        }
    }
    return 1;
}

// The '>' marks opening the line at off, past its blanks.
static i32 quotemarks(Str src, i32 off)
{
    i32 n = 0;
    for (iz i = off; i<src.len && src[i]!='\n'; i++) {
        if (src[i] == '>') {
            n++;
        } else if (src[i]!=' ' && src[i]!='\t') {
            break;
        }
    }
    return n;
}

// md4c, not fenceclose, decides where a fenced block ends. It takes a
// line of fence only after a quote's or list item's code as its close,
// even unquoted or outdented, but not once the container has ended, as
// a blank line without '>' ends a quote: there the line opens a block
// of its own. So fenced block n right after a fenced block fenceclose
// took as closed, opened on that closing line, means it wasn't one:
// the block before is open, its code all it shows. Block n's opener is
// the line before its text, past blank lines; an empty one's, with no
// text, is that line too unless it can't be: another follows, the line
// is in the block before's quote, and n is in no shallower a list.
static void fencereopen(DocParse *p, i32 n)
{
    Doc      *d = p->doc;
    DocBlock *b = &d->blocks[n];
    if (n<1 || b->type!=DOC_CODE || !b->fence) {
        return;
    }
    DocBlock *prev = &d->blocks[n-1];
    if (prev->type!=DOC_CODE || !prev->closed) {
        return;
    }

    Str src  = {p->base, p->size};
    i32 line = prev->fence1;  // the line taken as closing
    for (; line>0 && src[line-1]!='\n'; line--) {}
    i32 at   = prev->fence1<src.len ? prev->fence1+1 : (i32)src.len;
    i32 text = -1;
    for (i32 i = 0; i < b->npiece; i++) {
        Piece *pc = &d->pieces[b->piece0+i];
        if (!(pc->flags & PIECE_SYNTH)) {
            text = pc->off;
            break;
        }
    }

    b32 opener = 1;
    if (text >= 0) {
        i32 end = text;  // the start of its text's line
        for (; end>0 && src[end-1]!='\n'; end--) {}
        for (i32 i = at; i < end;) {
            i32 e = lineend(src, i);
            if (!blankline(src, i, e)) {
                opener = 0;
                break;
            }
            i = e + 1;
        }
    } else {
        i32 next  = nextline(src, at);
        i32 marks = quotemarks(src, line);
        opener = next>=src.len ||
                 clampdepth(marks)!=prev->quote ||
                 b->depth<prev->depth;
        if (!opener) {
            b->off0    = next;  // not the line before's, as closeblock took
            b->off1    = lineend(src, next);
            p->lastoff = b->off1;
        }
    }
    if (opener) {
        prev->closed = 0;
        prev->fence1 = -1;
        prev->hash   = blockhash(d, prev);
        if (!b->npiece) {
            b->off0    = line;
            b->off1    = lineend(src, line);
            p->lastoff = b->off1;
        }
    }
}

static void closeblock(DocParse *p)
{
    if (p->cur < 0) {
        return;
    }
    Doc   *d = p->doc;
    DocBlock *b = &d->blocks[p->cur];
    if (b->type==DOC_CODE && b->npiece) {
        highlightblock(p, b);
    }
    for (i32 i = 0; b->chart && i<p->cur; i++) {
        DocBlock *k = &d->blocks[i];
        b->codenth += k->chart && k->codekey==b->codekey;
    }
    boldlines(p, b);
    p->indent0 = -1;
    p->kbd     = 0;  // a <kbd> left open ends with its block
    p->kbd0    = 0;
    p->tex     = 0;  // a \( or \[ left open is text
    if (!b->npiece && (b->type==DOC_HR || b->type==DOC_CODE)) {
        b->off0    = nextline({p->base, p->size}, b->off0);
        b->off1    = lineend({p->base, p->size}, b->off0);
        p->lastoff = b->off1;
    }
    fencereopen(p, p->cur);
    if (b->type==DOC_CODE && b->fence) {
        Str src = {p->base, p->size};
        i32 at  = lineend(src, b->off1) + 1;  // an empty one's off1: its opener's
        b->fence1 = fenceclose(src, at, b->fencech);
        b->closed = b->fence1 >= 0;
    }
    b->hash = blockhash(d, b);
    p->cur  = -1;
}

static int mdenter(MD_BLOCKTYPE type, void *detail, void *ud)
{
    DocParse *p = (DocParse *)ud;
    if (type != MD_BLOCK_DOC) {
        closeblock(p);  // an item's text ends where a nested block begins
    }
    p->resume = 0;
    switch (type) {
    case MD_BLOCK_DOC:
        break;
    case MD_BLOCK_QUOTE:
    case MD_BLOCK_ADMONITION:
        p->quote++;
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        if (p->depth < DOC_MAXDEPTH) {
            p->ordered[p->depth] = -1;
            if (type == MD_BLOCK_OL) {
                MD_BLOCK_OL_DETAIL *ol = (MD_BLOCK_OL_DETAIL *)detail;
                p->ordered[p->depth] = (i32)(ol->start<1000000000 ? ol->start : 0);
            }
        }
        p->depth++;
        break;
    case MD_BLOCK_LI: {
        MD_BLOCK_LI_DETAIL *li = (MD_BLOCK_LI_DETAIL *)detail;
        p->items++;
        p->pending = 1;
        p->task    = 0;
        if (li->is_task) {
            p->task = li->task_mark==' ' ? 1 : 2;
        }
    } break;
    case MD_BLOCK_HR:
        openblock(p, DOC_HR);
        break;
    case MD_BLOCK_H: {
        MD_BLOCK_H_DETAIL *h = (MD_BLOCK_H_DETAIL *)detail;
        i32 b = openblock(p, DOC_HEADING);
        p->doc->blocks[b].level = (i32)h->level;
    } break;
    case MD_BLOCK_CODE: {
        MD_BLOCK_CODE_DETAIL *c = (MD_BLOCK_CODE_DETAIL *)detail;
        i32    i = openblock(p, DOC_CODE);
        DocBlock *b = &p->doc->blocks[i];
        b->fence   = c->fence_char != 0;
        b->fencech = (u8)c->fence_char;
        b->lang  = clone(p->perm, {(u8 *)c->lang.text, (iz)c->lang.size});
        b->chart = b->fence ? (u8)chartlang(b->lang) : 0;
        if (b->chart==CHL_MERMAID && ++p->doc->diagrams>DOC_DIAGRAMS) {
            b->chart = 0;
        }
        p->doc->charts += b->chart != 0;
        p->code++;
    } break;
    case MD_BLOCK_P:
        openblock(p, DOC_PARA);
        break;
    case MD_BLOCK_TABLE:
        p->table = p->doc->ntables++;
        p->row   = -1;
        break;
    case MD_BLOCK_TR:
        p->row++;
        p->col = -1;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD: {
        MD_BLOCK_TD_DETAIL *td = (MD_BLOCK_TD_DETAIL *)detail;
        p->col++;
        p->header = type == MD_BLOCK_TH;
        p->align  = td->align==MD_ALIGN_CENTER ? 1 : td->align==MD_ALIGN_RIGHT ? 2 : 0;
        i32    i = openblock(p, DOC_CELL);
        DocBlock *b = &p->doc->blocks[i];
        b->table = p->table;
        b->row   = p->row;
        b->col   = p->col;
        b->align = p->align;
    } break;
    default:
        break;
    }
    return 0;
}

static int mdleave(MD_BLOCKTYPE type, void *, void *ud)
{
    DocParse *p = (DocParse *)ud;
    p->resume = 0;
    switch (type) {
    case MD_BLOCK_QUOTE:
    case MD_BLOCK_ADMONITION:
        closeblock(p);
        p->quote--;
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        closeblock(p);
        p->depth--;
        break;
    case MD_BLOCK_LI:
        if (p->pending) {
            // An empty item still shows its marker.
            openblock(p, DOC_ITEM);
        }
        closeblock(p);
        p->items--;
        break;
    case MD_BLOCK_CODE:
        closeblock(p);
        p->code--;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        closeblock(p);
        p->header = 0;
        break;
    default:
        closeblock(p);
        break;
    }
    return 0;
}

// Whether an image becomes a block of its own: a file's (not a URL's),
// in a paragraph's or a list item's text, and not in a link.
static b32 imageblock(DocParse *p, Str src)
{
    i32 type = p->cur>=0 ? p->doc->blocks[p->cur].type : DOC_PARA;
    if (p->link>=0 || (type!=DOC_PARA && type!=DOC_ITEM)) {
        return 0;
    }
    Arena scratch = *p->perm;
    return fileref(&scratch, src).kind == FREF_PATH;
}

// Breaks and blanks that end the open block go: an image after them
// starts a line of its own.
static void trimbreaks(DocParse *p)
{
    Doc      *d = p->doc;
    DocBlock *b = &d->blocks[p->cur];
    for (; b->npiece && blankpiece(&d->pieces[d->pieces.len-1]); b->npiece--) {
        d->pieces.len--;
    }
    if (b->npiece) {
        Piece *last = &d->pieces[d->pieces.len-1];
        b->off1 = last->off + last->len;
    }
}

// The text an image is in, a paragraph's or an item's, ends before it,
// and the image is a block of its own, the source link. What follows
// the image continues that text (resume).
static void splitimage(DocParse *p, i32 link)
{
    Doc *d    = p->doc;
    i32  type = p->items ? DOC_ITEM : DOC_PARA;  // what text here opens
    b32  cont = 0;
    if (p->cur >= 0) {
        DocBlock *b = &d->blocks[p->cur];
        type = b->type;
        cont = b->cont;
        trimbreaks(p);
        if (b->npiece) {
            closeblock(p);
            cont = 1;
        }
    } else if (p->resume) {
        type = p->resume - 1;
        cont = 1;
    }
    i32 i = p->cur>=0 ? p->cur : openblock(p, DOC_IMAGE);
    DocBlock *b = &d->blocks[i];
    b->type   = DOC_IMAGE;
    b->img    = link;
    b->cont   = (u8)cont;
    p->resume = type + 1;
}

// An image block with no alt text shows its file's name in its place.
static void imagename(DocParse *p)
{
    Doc      *d = p->doc;
    DocBlock *b = &d->blocks[p->cur];
    if (b->npiece) {
        return;
    }
    Piece pc = {};
    pc.off   = p->lastoff;
    pc.flags = PIECE_SYNTH;
    pc.style = STYLE_ITALIC | STYLE_DIM;
    pc.link  = -1;
    pc.text  = basename(fileref(p->perm, d->links[b->img]).path);
    addpiece(p, pc);
}

static int mdenterspan(MD_SPANTYPE type, void *detail, void *ud)
{
    DocParse *p = (DocParse *)ud;
    switch (type) {
    case MD_SPAN_EM:     p->italic++; break;
    case MD_SPAN_STRONG: p->bold++;   break;
    case MD_SPAN_CODE:
        p->code++;
        p->cand = p->link<0 && !p->imgs ? (i32)p->doc->pieces.len : -1;
        break;
    case MD_SPAN_DEL:    p->strike++; break;
    case MD_SPAN_A: {
        MD_SPAN_A_DETAIL *a = (MD_SPAN_A_DETAIL *)detail;
        Str href = clone(p->perm, {(u8 *)a->href.text, (iz)a->href.size});
        p->doc->links = push(p->perm, p->doc->links, href);
        p->link = (i32)p->doc->links.len - 1;
    } break;
    case MD_SPAN_IMG: {
        MD_SPAN_IMG_DETAIL *img = (MD_SPAN_IMG_DETAIL *)detail;
        Doc *d   = p->doc;
        Str  src = clone(p->perm, {(u8 *)img->src.text, (iz)img->src.size});
        d->links  = push(p->perm, d->links, src);
        i32  link = (i32)d->links.len - 1;
        d->images = push(p->perm, d->images, link);
        p->italic++;
        if (p->imgs++) {
            break;  // an image in alt text: alt text
        }
        p->outer = p->link;
        if (imageblock(p, src)) {
            splitimage(p, link);
            p->link = -1;
        } else if (p->link < 0) {
            p->link = link;  // alt text, linked to nothing to follow
        }
    } break;
    case MD_SPAN_LATEXMATH:
    case MD_SPAN_LATEXMATH_DISPLAY:
        // Its opener is placed by its first text (mathopener): a $ in
        // a link's destination before it was never text
        p->math     = type==MD_SPAN_LATEXMATH ? 1 : 2;
        p->math0    = (i32)p->doc->pieces.len;
        p->mathopen = -1;
        break;
    case MD_SPAN_FOOTNOTE_REF: {
        MD_SPAN_FOOTNOTE_REF_DETAIL *f = (MD_SPAN_FOOTNOTE_REF_DETAIL *)detail;
        Str label = {(u8 *)f->label.text, (iz)f->label.size};
        Piece pc = {};
        pc.off   = p->lastoff;
        pc.flags = PIECE_SYNTH;
        pc.style = curstyle(p) | STYLE_LINK;
        pc.link  = -1;
        pc.text  = concat(p->perm, concat(p->perm, "[", label), "]");
        addpiece(p, pc);
    } break;
    default:
        break;
    }
    return 0;
}

// A code span just closed: a candidate if it is one piece of source
// text, outside any link, that codepath says may name a file. Lines
// listed after commas ("a.c:10-12,20") are each a candidate of their
// own, a piece naming the same file at those lines ("a.c:20"), and the
// commas between are not.
static void codecand(DocParse *p)
{
    Doc *d = p->doc;
    i32  i = p->cand;
    p->cand = -1;
    if (i<0 || i!=d->pieces.len-1) {
        return;
    }
    Piece *pc = &d->pieces[i];
    if (pc->flags&PIECE_SYNTH || pc->len!=pc->text.len || !codepath(pc->text)) {
        return;
    }

    Str       text = pc->text;
    FrefLines l    = {};
    iz        more = frefmore(text);
    iz        suf  = more ? frefsuffix(text, &l) : 0;
    if (!l.ok || suf<=more) {
        more = 0;
    }
    Str path = cuttail(text, suf);  // its ':' and lines dropped
    Str rest = cuthead(text, text.len-more);

    Piece last = *pc;
    pc->flags |= PIECE_CAND;
    if (more) {
        pc->flags &= (u8)~PIECE_KBD1;  // the last piece's
    }
    pc->len    = (i32)(text.len - more);
    pc->text   = takehead(text, pc->len);
    d->cands   = push(p->perm, d->cands, DocCand{pc->off, pc->len, pc->text});

    while (rest.len) {
        Cut c   = cut(cuthead(rest, 1), ',');  // past its comma
        i32 off = last.off + (i32)(rest.data - text.data);

        Piece comma = last;
        comma.flags = 0;
        comma.off   = off;
        comma.len   = 1;
        comma.text  = takehead(rest, 1);
        addpiece(p, comma);

        Piece lines = last;
        lines.flags = PIECE_CAND | (c.ok ? 0 : last.flags&PIECE_KBD1);
        lines.off   = off + 1;
        lines.len   = (i32)c.head.len;
        lines.text  = c.head;
        addpiece(p, lines);

        Str ref  = concat(p->perm, concat(p->perm, path, ":"), c.head);
        d->cands = push(p->perm, d->cands, DocCand{lines.off, lines.len, ref});
        rest     = c.ok ? cuthead(rest, 1+c.head.len) : Str{};
    }
}

// The candidate a PIECE_CAND piece is, else null.
static DocCand *doccand(Doc *d, Piece *pc)
{
    if (!(pc->flags & PIECE_CAND)) {
        return 0;
    }
    iz lo = 0, hi = d->cands.len;
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        if (d->cands[mid].off+d->cands[mid].len <= pc->off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo<d->cands.len && d->cands[lo].off<=pc->off ? &d->cands[lo] : 0;
}

static int mdleavespan(MD_SPANTYPE type, void *, void *ud)
{
    DocParse *p = (DocParse *)ud;
    switch (type) {
    case MD_SPAN_EM:     p->italic--; break;
    case MD_SPAN_STRONG: p->bold--;   break;
    case MD_SPAN_CODE:
        p->code--;
        codecand(p);
        break;
    case MD_SPAN_DEL:    p->strike--; break;
    case MD_SPAN_A:      p->link = -1; break;
    case MD_SPAN_LATEXMATH:
    case MD_SPAN_LATEXMATH_DISPLAY: {
        Str src = {p->base, p->size};
        i32 dl  = p->math;
        i32 at  = p->lastoff;
        for (; at<src.len && src[at]!='$'; at++) {}
        p->math = 0;
        if (p->mathopen<0 || at+dl>src.len) {
            break;  // no text in it, or no closer
        }
        Piece pc = {};
        pc.off   = at;
        pc.len   = dl;
        pc.text  = {src.data+at, (iz)dl};
        pc.style = curstyle(p);
        pc.link  = p->link;
        addpiece(p, pc);
        p->lastoff = at + dl;
        addmath(p, p->math0, p->mathopen, at+dl, dl, dl==2, 1);
    } break;
    case MD_SPAN_IMG:
        p->italic--;
        if (--p->imgs) {
            break;
        }
        if (p->cur>=0 && p->doc->blocks[p->cur].type==DOC_IMAGE) {
            imagename(p);
            closeblock(p);
        }
        p->link = p->outer;  // a link the image is in goes on after it
        break;
    default: break;
    }
    return 0;
}

// Plain text: one block per line, nothing interpreted.
// A block per line of src from offset from on.
static void plainlines(DocParse *p, Str src, iz from, i32 style)
{
    for (Str rest = cuthead(src, from);;) {
        Cut c = cut(rest, '\n');
        i32 off = (i32)(rest.data - src.data);
        p->lastoff = off;
        openblock(p, DOC_PLAIN);
        if (c.head.len) {
            Piece pc = {};
            pc.off   = off;
            pc.len   = (i32)c.head.len;
            pc.text  = c.head;
            pc.style = style;
            pc.link  = -1;
            addpiece(p, pc);
        }
        closeblock(p);
        if (!c.ok) {
            break;
        }
        rest = c.tail;
    }
}

static Doc *parseplain(Arena *perm, Str src, i32 style)
{
    Doc     *d = alloc<Doc>(perm);
    DocParse p = {};
    p.perm  = perm;
    p.doc   = d;
    p.cur   = -1;
    p.base  = src.data;
    p.size  = src.len;
    d->src   = src;
    d->plain = 1;
    plainlines(&p, src, 0, style);
    return d;
}

// A shell call's row: its command, the first cmdlen bytes of src, as a
// highlighted code block, then a line break, then the output's lines.
static Doc *parseshell(Arena *perm, Str src, iz cmdlen, HlMemo **memo)
{
    Doc     *d = alloc<Doc>(perm);
    DocParse p = {};
    p.perm  = perm;
    p.doc   = d;
    p.memo  = memo;
    p.cur   = -1;
    p.base  = src.data;
    p.size  = src.len;
    d->src   = src;
    d->plain = 1;
    i32 b = openblock(&p, DOC_CODE);
    d->blocks[b].lang = "sh";
    Piece pc = {};
    pc.len   = (i32)cmdlen;
    pc.text  = takehead(src, cmdlen);
    pc.style = STYLE_CODE;
    pc.link  = -1;
    addpiece(&p, pc);
    closeblock(&p);
    if (src.len > cmdlen+1) {
        plainlines(&p, src, cmdlen+1, STYLE_CODE);
    }
    return d;
}

// A source file's tokens, for parsesource: the whole text highlighted at
// once, so that comments and strings spanning lines come out right, but
// only its lines within the first DOC_HLMAX bytes. The rest is plain.
static Slice<HlTok> hlsource(Arena *perm, Str lang, Str text)
{
    if (text.len > DOC_HLMAX) {
        iz n = DOC_HLMAX;
        for (; n>0 && text[n-1]!='\n'; n--) {}
        text = takehead(text, n);
    }
    return highlight(perm, lang, text).toks;
}

// Source text as a file shows it: a DOC_LINE block per line, which '\n'
// ends (a final '\n' starts no line of its own; "" is one empty line),
// its pieces split at the tokens' boundaries. The tokens cover the text
// src lies within, at offset tokoff, so that the chunks of one file
// share them; text they don't cover is plain. A piece never holds the
// '\n', and an empty line's block, with no pieces, is at its own offset.
static Doc *parsesource(Arena *perm, Str src, Slice<HlTok> toks, i32 tokoff)
{
    Doc     *d = alloc<Doc>(perm);
    DocParse p = {};
    p.perm  = perm;
    p.doc   = d;
    p.cur   = -1;
    p.base  = src.data;
    p.size  = src.len;
    d->src   = src;
    d->plain = 1;

    // The first token that ends past src's start
    iz t = 0;
    for (iz hi = toks.len; t < hi;) {
        iz mid = t + (hi - t)/2;
        if (toks[mid].end <= tokoff) {
            t = mid + 1;
        } else {
            hi = mid;
        }
    }

    for (i32 ls = 0;;) {
        i32 le = lineend(src, ls);
        p.lastoff = ls;
        openblock(&p, DOC_LINE);
        for (i32 at = ls; at < le;) {
            i32 pos = tokoff + at;
            for (; t<toks.len && toks[t].end<=pos; t++) {}
            i32 cls = HL_PLAIN;
            i32 end = le;
            if (t < toks.len) {
                if (toks[t].beg > pos) {
                    i32 gap = toks[t].beg - tokoff;  // uncovered: plain
                    end = gap<le ? gap : le;
                } else {
                    i32 te = toks[t].end - tokoff;
                    cls = toks[t].cls;
                    end = te<le ? te : le;
                }
            }
            Piece pc = {};
            pc.off   = at;
            pc.len   = end - at;
            pc.text  = {src.data+at, (iz)(end-at)};
            pc.style = STYLE_CODE;
            pc.hl    = (u8)cls;
            pc.link  = -1;
            addpiece(&p, pc);
            at = end;
        }
        closeblock(&p);
        if (le+1 >= src.len) {
            break;  // the last line, or no line follows its '\n'
        }
        ls = le + 1;
    }
    return d;
}

// Frontmatter: a Markdown file that opens with a "---" line, through
// the next "---" or "..." line, is YAML, as a skill's SKILL.md and a
// memory's file have. A file's Markdown (parsedoc's front) shows it as
// a table, a row for each key: its key in a shaded column (keyed), its
// value as the YAML says it, without quotes or a block scalar's | or >,
// a plain value's lines joined, other lines (a list's items, a nested
// mapping's keys) each on its own. YAML that is no key: value lines at
// the top is no frontmatter, which a document that opens and goes on
// with rules may be: then it is all Markdown, as before.

struct DocFront {
    i32 beg;   // its first line, after the opening ---
    i32 end;   // the closing line's start
    i32 past;  // past the closing line: where the Markdown begins
};

// The line at offset at, without its line break, and in *next where the
// line after it begins.
static Str frontline(Str src, i32 at, i32 *next)
{
    i32 e = lineend(src, at);
    *next = e<src.len ? e+1 : e;
    Str l = {src.data+at, (iz)(e-at)};
    return l.len && l[l.len-1]=='\r' ? takehead(l, l.len-1) : l;
}

// src's frontmatter, else all zero.
static DocFront docfront(Str src)
{
    DocFront r  = {};
    i32      at = startswith(src, "\xef\xbb\xbf") ? 3 : 0;
    i32      beg;
    if (trimright(frontline(src, at, &beg)) != "---") {
        return r;
    }
    for (i32 ln = beg, nx; ln < src.len; ln = nx) {
        Str t = trimright(frontline(src, ln, &nx));
        if (t=="---" || t=="...") {
            r.beg  = beg;
            r.end  = ln;
            r.past = nx;
            return r;
        }
    }
    return r;
}

struct FrontKey {
    Str key;
    Str val;    // the value on its key's line, trimmed
    i32 more0;  // its other lines: indented, blank, items, comments
    i32 more1;
};

static b32 mdover(DocParse *);

// Frontmatter's keys, in order, else none: a line at the top that is no
// key: value, or no key at all. Those so far, past the parse's budget.
static Slice<FrontKey> frontkeys(DocParse *p, Str src, DocFront f)
{
    Slice<FrontKey> r = {};
    for (i32 at = f.beg, nx; at<f.end && !mdover(p);) {
        Str line = frontline(src, at, &nx);
        Str t    = trim(line);
        if (!t.len || t[0]=='#') {
            at = nx;
            continue;
        } else if (whitespace(line[0]) || t[0]=='-') {
            return {};
        }
        Cut kv  = cut(line, ':');
        Str key = trim(kv.head);
        if (!kv.ok || !key.len || (kv.tail.len && !whitespace(kv.tail[0]))) {
            return {};
        }
        FrontKey k = {};
        k.key   = key;
        k.val   = trim(kv.tail);
        k.more0 = at = nx;
        for (; at < f.end; at = nx) {
            Str l = frontline(src, at, &nx);
            if (trim(l).len && !whitespace(l[0]) && l[0]!='-' && l[0]!='#') {
                break;
            }
        }
        k.more1 = at;
        r = push(p->perm, r, k);
    }
    return r;
}

// A piece of s, a slice of the source.
static void addslice(DocParse *p, Str s, i32 style)
{
    Piece pc = {};
    pc.off   = (i32)(s.data - p->base);
    pc.len   = (i32)s.len;
    pc.text  = s;
    pc.style = style;
    pc.link  = -1;
    addpiece(p, pc);
    p->lastoff = pc.off + pc.len;
}

// A line break of no source, at offset off.
static void addbreak(DocParse *p, i32 off, u8 flag)
{
    Piece pc = {};
    pc.off   = off;
    pc.text  = "\n";
    pc.flags = (u8)(PIECE_SYNTH | flag);
    pc.link  = -1;
    addpiece(p, pc);
}

static void opencell(DocParse *p, i32 table, i32 row, i32 col)
{
    DocBlock *b = &p->doc->blocks[openblock(p, DOC_CELL)];
    b->table = table;
    b->row   = row;
    b->col   = col;
    b->keyed = 1;
}

// The frontmatter's table, for its keys.
static void addfront(DocParse *p, Str src, Slice<FrontKey> keys)
{
    i32 table = p->doc->ntables++;
    for (i32 r = 0; r<(i32)keys.len && !mdover(p); r++) {
        FrontKey *k = &keys[r];
        opencell(p, table, r, 0);
        addslice(p, k->key, STYLE_BOLD);
        closeblock(p);

        opencell(p, table, r, 1);
        Str v     = k->val;
        b32 block = v.len && (v[0]=='|' || v[0]=='>');
        b32 lines = !v.len || (block && v[0]=='|');  // a line break each
        if (!block && v.len) {
            b32 quoted = v.len>=2 && (v[0]=='"' || v[0]=='\'') && v[v.len-1]==v[0];
            addslice(p, quoted ? Str{v.data+1, v.len-2} : v, 0);
        }
        i32 blanks = 0;
        for (i32 at = k->more0, nx; at<k->more1 && !mdover(p); at = nx) {
            Str l = frontline(src, at, &nx);
            Str t = trim(l);
            if (!t.len) {
                blanks++;
                continue;
            } else if (t[0]=='#' && (!block || !whitespace(l[0]))) {
                continue;  // a comment: in a block scalar, only unindented
            }
            if (p->doc->blocks[p->cur].npiece) {
                b32 hard = lines || blanks;
                addbreak(p, at, hard ? PIECE_HARD : PIECE_SOFT);
                for (i32 b = 1; lines && b <= blanks; b++) {
                    addbreak(p, at, PIECE_HARD);
                }
            }
            blanks = 0;
            addslice(p, t, 0);
        }
        closeblock(p);
    }
}

// md4c's callbacks that allocate, each first checking the budget: one
// past it stops the parse (a nonzero return), as the frontmatter's
// loops stop. Each step allocates little but for a slice's doubling or
// a code block's highlighting, so a parse overshoots its budget by at
// most about twice its largest slice, or its largest code block's
// highlighting.
static b32 mdover(DocParse *p)
{
    iz cost = (byte *)p->perm->beg - p->start + p->doc->mathcost;
    p->over = p->over || cost>p->budget;
    return p->over;
}

// What a parse in perm since start costs: its bytes, its formulas' layout.
static iz doccost(Doc *d, Arena *perm, byte *start)
{
    return (byte *)perm->beg - start + d->mathcost;
}

static int mdenterbudget(MD_BLOCKTYPE type, void *detail, void *ud)
{
    return mdover((DocParse *)ud) ? 1 : mdenter(type, detail, ud);
}

static int mdenterspanbudget(MD_SPANTYPE type, void *detail, void *ud)
{
    return mdover((DocParse *)ud) ? 1 : mdenterspan(type, detail, ud);
}

static int mdtextbudget(MD_TEXTTYPE type, MD_CHAR const *text, MD_SIZE size, void *ud)
{
    return mdover((DocParse *)ud) ? 1 : mdtext(type, text, size, ud);
}

// Parse markdown into a document in perm, referring into src, else
// null: past DOC_MAXSIZE, or when the parse would allocate more than
// budget bytes, all of which it then gives back, memo slots it filled
// emptied. The memo, if given, keeps highlighted code across parses of
// a growing message. With hardbreaks, every line break stays one, as
// in what a person typed, where markdown would join a paragraph's
// lines. With front, a file's Markdown, its frontmatter is a table
// (addfront).
static Doc *parsemd(Arena *perm, Str src, HlMemo **memo, b32 hardbreaks, b32 front,
                    iz budget)
{
    if (src.len > DOC_MAXSIZE) {
        return 0;
    }

    DocParse p = {};
    p.start   = (byte *)perm->beg;
    p.budget  = budget;
    Doc     *d = alloc<Doc>(perm);
    p.perm = perm;
    p.doc  = d;
    p.memo = memo;
    p.base    = src.data;
    p.size    = src.len;
    p.cur     = -1;
    p.link    = -1;
    p.outer   = -1;
    p.cand    = -1;
    p.indent0 = -1;
    p.hardbreaks = hardbreaks;
    p.kbdtags    = !hardbreaks;
    d->src    = src;

    MD_PARSER parser = {};
    parser.flags       = MD_DIALECT_GITHUB | MD_FLAG_NOHTML | MD_FLAG_LATEXMATHSPANS;
    parser.enter_block = mdenterbudget;
    parser.leave_block = mdleave;
    parser.enter_span  = mdenterspanbudget;
    parser.leave_span  = mdleavespan;
    parser.text        = mdtextbudget;
    i32 at = 0;
    if (front) {
        DocFront        f    = docfront(src);
        Slice<FrontKey> keys = f.past ? frontkeys(&p, src, f) : Slice<FrontKey>{};
        if (keys.len && !mdover(&p)) {
            addfront(&p, src, keys);
            at        = f.past;
            p.lastoff = at;
        }
    }
    if (src.len>at && !mdover(&p)) {
        md_parse((MD_CHAR *)src.data+at, (MD_SIZE)(src.len-at), &parser, &p);
    }
    if (mdover(&p)) {
        // Newest first, so that a slot in a node made here, emptied, is
        // only ever written before the memory goes
        for (iz i = p.memoset.len-1; i >= 0; i--) {
            *p.memoset[i] = 0;
        }
        perm->beg = p.start;
        return 0;
    }
    closeblock(&p);
    return d;
}

// Markdown into a document in perm, referring into src, as parsemd
// makes it, else, too big or too costly, plain text.
static Doc *parsedoc(Arena *perm, Str src, HlMemo **memo, b32 hardbreaks = 0,
                     b32 front = 0, iz budget = DOC_MAXCOST)
{
    Doc *d = parsemd(perm, src, memo, hardbreaks, front, budget);
    return d ? d : parseplain(perm, src, 0);
}

// The destination of the link at source offset off, empty if none. An
// image's source is no link to follow.
static Str doclinkat(Doc *d, i32 off)
{
    if (!d->links.len) {
        return {};  // a file's lines: nothing to look through
    }
    for (iz i = 0; i < d->pieces.len; i++) {
        Piece *pc = &d->pieces[i];
        if (pc->link>=0 && off>=pc->off && off<pc->off+pc->len) {
            for (iz k = 0; k < d->images.len; k++) {
                if (d->images[k] == pc->link) {
                    return {};
                }
            }
            return d->links[pc->link];
        }
    }
    return {};
}
