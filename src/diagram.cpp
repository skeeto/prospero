// Diagrams from Mermaid source
//
// Two stages, as chart.cpp's: parse a diagram's source into a Diagram,
// or a reason it isn't drawn here (diagramparse); and lay it out at a
// width, as a scene of chart.cpp's items (diagramscene). Sequence
// diagrams are drawn. Every other kind says by name that it isn't.
//
// The parser takes what Mermaid's does, and more where the meaning is
// plain: the first keyword in any case, a label for a name with spaces
// (participant Web App as ...), PlantUML's order of the two ("Web App" as
// WA), a label where a name is meant, a missing last end or a stray one,
// a ; in a message's text, full-width colons, <-> and its like. A
// statement it can't read is a reason, with its line's number, not a
// diagram that leaves something out unsaid.
//
// A sequence is laid out in two passes. Each participant's box, message,
// note and self message asks for a least distance between two
// lifelines, and one walk from left to right gives every lifeline the
// least x that satisfies them all. Then the rows stack downward, each as
// tall as its text, an open block (loop, alt) waiting on a stack and
// growing to hold each row inside it. Names, messages and notes wrap at
// one width a column, the widest at which the diagram fits its room, from
// DG_WRAPMAX down to DG_WRAPMIN (conditions always at 260 units, and the
// title at the diagram's width), and what still doesn't fit is drawn
// smaller. A wider word widens its column, but a long one breaks if the
// whole diagram is much larger for that. Lines are cut where text stands over
// them, not covered, as what a diagram is drawn on isn't of one color.
//
// Free of ImGui and os_*, without libm, and with nothing static that
// changes, as chart.cpp is, whose items, measure, reasons and checked
// allocations it shares: the unit tests and the fuzzer include it. What
// a source may ask for is bounded (DG_*), and room for it is checked
// first, so too much is a reason ("too large to draw"), never an exit.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    DG_SRCMAX  = 50000,  // bytes of source, Mermaid's own default
    DG_LINEMAX = 32,     // lines a label asks for, the rest dropped
    DG_PARTMAX = 100,    // a sequence's participants, and its boxes
    DG_ROWMAX  = 1000,   // its messages, notes, activations, blocks' edges
    DG_ITEMMAX = 20000,  // a scene's items
    DG_NAMEMAX = 200,    // bytes of an accessible name
};

enum : i32 {  // the text's width in a column of a sequence, units
    DG_WRAPMAX = 340,
    DG_WRAPMIN = 90,
    DG_WORDMAX = 160,  // a word this wide is still kept whole
    DG_WORDMIN = 110,  // or, where that makes much of it larger, this wide
};

// Text: names and the title are in the chat's size and the rest in its
// small text's, a message's number smaller. Lines are closer than the
// chat's, which are 1.3 times ImGui's size: about 1.3 ems.
static f32 const DG_LINE = 0.85f;  // of the chat's
static f32 const DG_NUM  = 0.86f;  // of CHART_SMALL
enum : i32 { DGF_NUM = CHART_FONTS, DGF_N };  // numbers' font, after a chart's


// The parsed diagram

// A color the author asked for, as dgtint has it: its hue at one
// strength. ok 0 for none, or for a gray.
struct DgTint {
    u32 rgb;
    b32 ok;
};

enum : i32 {   // a sequence's events, in order
    SQ_MSG,    // a message
    SQ_NOTE,
    SQ_OPEN,   // a block's start: loop, alt, rect
    SQ_ELSE,   // its else, and or option
    SQ_END,    // its end
    SQ_ON,     // activate
    SQ_OFF,    // deactivate
};

enum : i32 { SQB_RECT, SQB_LOOP, SQB_ALT, SQB_OPT, SQB_PAR, SQB_CRITICAL, SQB_BREAK };
enum : i32 { SQH_NONE, SQH_FILLED, SQH_OPEN, SQH_CROSS };  // arrowheads
enum : i32 { SQN_OVER, SQN_LEFT, SQN_RIGHT };              // where a note is

struct SeqPart {  // a participant
    Str label;
    b32 actor;
};

struct SeqBox {   // a box around participants
    i32    first;
    i32    last;
    Str    title;
    DgTint tint;
};

struct SeqEvent {
    i32    kind;     // SQ_*
    i32    a, b;     // participants: a message's from and to, a note's
                     // first and last; else a alone
    i32    head0;    // SQH_*, at from and at to
    i32    head1;
    b32    dotted;
    i32    sign;     // '+' to activate to, '-' to deactivate from
    i64    num;      // a message's number, in hundredths, or -1
    b32    created;  // a message creates to
    b32    gone0;    // it ends from, to
    b32    gone1;
    i32    side;     // SQN_*
    i32    block;    // SQB_*, of an SQ_OPEN
    i32    open;     // SQ_ELSE, SQ_END: their block's SQ_OPEN
    DgTint tint;     // a rect's
    Str    text;     // lines, \n between them
};

struct Diagram {
    Str       title;
    Str       name;     // accessible name
    SeqPart  *parts;
    i32       nparts;
    SeqBox   *boxes;
    i32       nboxes;
    SeqEvent *events;
    i32       nevents;
    iz        textlen;  // bytes of all its text
};


// Text

struct DgEntity {
    Str name;
    i32 c;
};
static DgEntity const dgentities[] = {
    {"amp",     '&'},    {"lt",      '<'},    {"gt",      '>'},
    {"quot",    '"'},    {"apos",    '\''},   {"nbsp",    0xa0},
    {"cent",    0xa2},   {"pound",   0xa3},   {"yen",     0xa5},
    {"sect",    0xa7},   {"copy",    0xa9},   {"laquo",   0xab},
    {"reg",     0xae},   {"deg",     0xb0},   {"plusmn",  0xb1},
    {"micro",   0xb5},   {"para",    0xb6},   {"middot",  0xb7},
    {"raquo",   0xbb},   {"frac14",  0xbc},   {"frac12",  0xbd},
    {"frac34",  0xbe},   {"times",   0xd7},   {"divide",  0xf7},
    {"Delta",   0x394},  {"Sigma",   0x3a3},  {"Omega",   0x3a9},
    {"alpha",   0x3b1},  {"beta",    0x3b2},  {"gamma",   0x3b3},
    {"delta",   0x3b4},  {"epsilon", 0x3b5},  {"theta",   0x3b8},
    {"lambda",  0x3bb},  {"mu",      0x3bc},  {"pi",      0x3c0},
    {"sigma",   0x3c3},  {"tau",     0x3c4},  {"omega",   0x3c9},
    {"ndash",   0x2013}, {"mdash",   0x2014}, {"lsquo",   0x2018},
    {"rsquo",   0x2019}, {"ldquo",   0x201c}, {"rdquo",   0x201d},
    {"bull",    0x2022}, {"hellip",  0x2026}, {"euro",    0x20ac},
    {"trade",   0x2122}, {"larr",    0x2190}, {"uarr",    0x2191},
    {"rarr",    0x2192}, {"darr",    0x2193}, {"harr",    0x2194},
    {"lArr",    0x21d0}, {"rArr",    0x21d2}, {"hArr",    0x21d4},
    {"minus",   0x2212}, {"infin",   0x221e}, {"asymp",   0x2248},
    {"ne",      0x2260}, {"le",      0x2264}, {"ge",      0x2265},
    {"star",    0x2606}, {"hearts",  0x2665}, {"check",   0x2713},
    {"cross",   0x2717},
};

// A code point at the start of some text, and the bytes that wrote it.
struct DgChar {
    i32 c;
    iz  len;  // 0: none
};

// The entity s starts with: a name or a number, as HTML writes them
// (&lt; &#955; &#x3bb;) or with Mermaid's # for the & (#lt; #955;).
static DgChar dgentity(Str s)
{
    DgChar r    = {};
    iz     beg  = 1 + (s.len>1 && s[0]=='&' && s[1]=='#');
    b32    hash = s.len && s[beg-1]=='#';
    iz     end  = beg;
    for (; end<s.len && end<beg+10 && alnum(s[end]); end++) {}
    if (!s.len || (s[0]!='&' && s[0]!='#') || end==beg || end>=s.len || s[end]!=';') {
        return r;
    }
    Str name = span(s.data+beg, s.data+end);
    b32 hex  = hash && name.len>1 && lowercase(name[0])=='x';
    b32 num  = hash;
    i64 v    = 0;
    for (iz i = hex; i<name.len && num; i++) {
        i32 d = charthex(name[i]);
        num = d>=0 && (hex || d<10);
        v   = v*(hex ? 16 : 10) + d;
    }
    if (num) {
        num = v>=0x20 && v!=0x7f && v<=0x10ffff && !(v>=0xd800 && v<=0xdfff);
        r.c = num ? (i32)v : 0;
    }
    for (iz i = 0; !r.c && i<countof(dgentities); i++) {
        r.c = dgentities[i].name==name ? dgentities[i].c : 0;
    }
    r.len = r.c ? end+1 : 0;
    return r;
}

// The length of the line break s starts with, <br>, <br/> or </br>, or 0.
static iz dgbreak(Str s)
{
    iz i = 1;
    i += i<s.len && s[i]=='/';
    if (i+2>s.len || !equalfold(span(s.data+i, s.data+i+2), "br")) {
        return 0;
    }
    for (i += 2; i<s.len && (s[i]==' ' || s[i]=='/'); i++) {}
    return i<s.len && s[i]=='>' ? i+1 : 0;
}

static Str const dgtags[] = {
    "b", "i", "u", "s", "em", "strong", "small", "code", "kbd", "sub",
    "sup", "span", "div", "p", "center", "font", "mark", "pre",
};

// An HTML tag at the start of some text, one that only styles it.
struct DgTag {
    i32 name;   // in dgtags
    b32 close;
    iz  len;    // 0: none
};

static DgTag dgtag(Str s)
{
    DgTag r = {};
    r.close = s.len>1 && s[1]=='/';
    iz beg  = 1 + r.close;
    iz end  = beg;
    for (; end<s.len && end<beg+8 && letter(s[end]); end++) {}
    b32 known = 0;
    for (i32 i = 0; !known && i<countof(dgtags); i++) {
        known  = end>beg && equalfold(dgtags[i], span(s.data+beg, s.data+end));
        r.name = i;
    }
    if (!known || (end<s.len && s[end]!='>' && s[end]!=' ' && s[end]!='/')) {
        return r;
    }
    for (; end<s.len && s[end]!='>' && s[end]!='<' && s[end]!='\n'; end++) {}
    r.len = end<s.len && s[end]=='>' ? end+1 : 0;
    return r;
}

// Whether s is in a pair of q's, which hold no other.
static b32 dgquoted(Str s, u8 q)
{
    return s.len>=2 && s[0]==q && s[s.len-1]==q && find(span(s.data+1, s.data+s.len-1), {&q, 1})<0;
}

// A run of text without blanks, from i on.
struct DgWord {
    iz  end;
    b32 code;  // there is an escape other than \n in it, or a drive's letter
};

static DgWord dgwordat(Str s, iz i)
{
    DgWord r = {};
    for (r.end = i; r.end<s.len && !whitespace(s[r.end]); r.end++) {
        iz k = r.end;
        if (s[k] == '\\') {
            // A: and B: name options more often than disks
            b32 drive = k>i+1 && s[k-1]==':' && lowercase(s[k-2])>'b' && letter(s[k-2]) &&
                        (k==i+2 || !alnum(s[k-3]));
            r.code |= drive || k+1==s.len || s[k+1]!='n';
        }
    }
    r.end += r.end == i;  // past a blank
    return r;
}

// Whether the \n at i is the character by what is around it: 'hi\n', [^\n].
static b32 dgpaired(Str s, iz i)
{
    u8  a    = i>0 ? s[i-1] : 0;
    u8  b    = i+2<s.len ? s[i+2] : 0;
    b32 word = i+3<s.len && alnum(s[i+3]);  // so a ' before it opens
    return (b=='\'' && !word) || ((a=='(' || a=='[' || a=='^') && (b==')' || b==']'));
}

// A label as it is shown: entities resolved, <br> and \n made lines, tags
// in pairs that only style text dropped (so <id> stays), blanks run
// together, and lines trimmed; at most DG_LINEMAX of them, the last then
// ending in an ellipsis. A \n is text in a path, in code, by quotes or by
// another escape beside it, in $$math$$, and alone at the end. With
// unquote, without the quotes around it, and backquotes in those (a
// Markdown string). s is valid UTF-8. In perm, or null data when perm
// hasn't the room.
static Str dgtext(Arena *perm, Str s, b32 unquote)
{
    s = trim(s);
    if (unquote && (dgquoted(s, '"') || dgquoted(s, '\''))) {
        s = trim(cuttail(cuthead(s, 1), 1));
        s = dgquoted(s, '`') ? trim(cuttail(cuthead(s, 1), 1)) : s;
    }

    // Tags go in pairs: where each one first opens and last closes
    iz first[countof(dgtags)];
    iz last [countof(dgtags)];
    for (i32 k = 0; k < countof(dgtags); k++) {
        first[k] = s.len;
        last[k]  = -1;
    }
    for (iz i = 0; i < s.len; i++) {
        DgTag t = s[i]=='<' ? dgtag(cuthead(s, i)) : DgTag{};
        if (t.len && t.close) {
            last[t.name] = i;
        } else if (t.len && first[t.name]==s.len) {
            first[t.name] = i;
        }
    }

    // Nothing here is longer than what wrote it but the ellipsis
    iz  cap = s.len + 4;
    u8 *p   = chartalloc<u8>(perm, cap);
    if (!p) {
        return {};
    }
    iz     n     = 0;
    iz     lines = 1;
    b32    blank = 1;  // nothing on this line yet, or a space last
    DgWord word  = {};
    b32    code  = 0;  // in quotes, but for some around it all, or in math
    b32    whole = dgquoted(s, '"');
    for (iz i = 0; i < s.len;) {
        Str    rest = cuthead(s, i);
        DgChar e    = {};
        word  = i<word.end ? word : dgwordat(s, i);
        code ^= (s[i]=='"' && (i || !whole)) || s[i]=='`' || startswith(rest, "$$");
        if (s[i] == '<') {
            DgTag t = dgtag(rest);
            if (t.len && (t.close ? first[t.name]<i : last[t.name]>i)) {
                i += t.len;
                continue;
            }
            e.len = dgbreak(rest);
            e.c   = '\n';
        } else if (startswith(rest, "\\n") && !word.code && !code && !dgpaired(s, i) &&
                   (lines>1 || rest.len>2)) {
            e.len = 2;
            e.c   = '\n';
        } else if (s[i]=='&' || s[i]=='#') {
            e = dgentity(rest);
        }
        if (!e.len) {
            iz end = i;
            e.c   = utf8decode(s, &end);
            e.len = end - i;
        }
        i += e.len;

        if (e.c == '\n') {
            for (; n && p[n-1]==' '; n--) {}
            if (n && lines==DG_LINEMAX) {
                if (trim(cuthead(s, i)).len) {
                    n += utf8encode(p+n, 0x2026);
                }
                break;
            } else if (n) {
                p[n++] = '\n';
                lines++;
            }
            blank = 1;
        } else if (e.c==' ' || e.c=='\t' || e.c==0xa0) {
            if (!blank) {
                p[n++] = ' ';
            }
            blank = 1;
        } else if (e.c>=0x20 && (e.c<0x7f || e.c>0x9f)) {
            n    += utf8encode(p+n, e.c);
            blank = 0;
        }
    }
    for (; n && (p[n-1]==' ' || p[n-1]=='\n'); n--) {}
    assert(n <= cap);
    if ((byte *)(p + cap) == perm->beg) {
        perm->beg = (byte *)(p + n);
    }
    return {p, n};
}


// Color

// An h, s, l color (degrees, and the others 0 to 1) as chartrgb packs it.
static u32 dghsl(f64 h, f64 s, f64 l)
{
    f64 a   = s * (l<0.5 ? l : 1-l);
    i64 v[3] = {};
    i32 at[3] = {0, 8, 4};
    for (i32 i = 0; i < 3; i++) {
        f64 k = at[i] + h/30;
        k -= 12*chartfloor(k/12);
        f64 t = k-3<9-k ? k-3 : 9-k;
        t = t>1 ? 1 : t<-1 ? -1 : t;
        v[i] = (i64)((l - a*t)*255 + 0.5);
    }
    return chartcol32(v[0], v[1], v[2], 255);
}

// A CSS color: chartrgb's, or rgb(), rgba(), hsl() or hsla() as CSS now
// writes them, with commas, spaces or a slash between, and percents.
static ChartRgb dgcolor(Str s)
{
    s = trim(s);
    ChartRgb r = chartrgb(s);
    Cut      c = cut(s, '(');
    if (r.ok || !c.ok || !endswith(c.tail, ")")) {
        return r;
    }
    Str name = trim(c.head);
    b32 hsl  = equalfold(name, "hsl") || equalfold(name, "hsla");
    if (!hsl && !equalfold(name, "rgb") && !equalfold(name, "rgba")) {
        return r;
    }

    Str rest = cuttail(c.tail, 1);
    f64 v[4] = {0, 0, 0, 1};
    i32 n    = 0;
    for (;;) {
        iz i = 0;
        for (; i<rest.len && (whitespace(rest[i]) || rest[i]==',' || rest[i]=='/'); i++) {}
        rest = cuthead(rest, i);
        if (!rest.len) {
            break;
        }
        for (i = 0; i<rest.len && !whitespace(rest[i]) && rest[i]!=',' && rest[i]!='/'; i++) {}
        Str  word = takehead(rest, i);
        b32  pct  = endswith(word, "%");
        word = pct ? cuttail(word, 1) : endswith(word, "deg") ? cuttail(word, 3) : word;
        Float f = chartnum(word);
        if (!f.ok || n==4) {
            return r;
        }
        f64 max = n==3 ? 1 : !hsl ? 255 : n ? 1 : 360;
        pct |= hsl && (n==1 || n==2);  // which CSS lets one leave out
        f64 x   = pct ? f.val/100*max : f.val;
        v[n]    = hsl && !n ? chartclampf(x, -3600, 3600) : chartclampf(x, 0, max);
        n++;
        rest = cuthead(rest, i);
    }
    if (n < 3) {
        return r;
    }
    r.ok  = 1;
    r.rgb = hsl ? dghsl(v[0], v[1], v[2]) :
                  chartcol32((i64)(v[0] + 0.5), (i64)(v[1] + 0.5), (i64)(v[2] + 0.5), 255);
    r.rgb = v[3]>0 ? r.rgb : 0;
    return r;
}

// A color's hue at one strength, whatever its shade, so that a pastel
// meant for a white page shows on a dark one: its channels stretched to
// run from 0 to 200. None for a gray, whose channels are nearly equal.
static DgTint dgtint(ChartRgb c)
{
    DgTint r  = {};
    i32    v[3];
    i32    lo = 255;
    i32    hi = 0;
    for (i32 i = 0; i < 3; i++) {
        v[i] = (i32)(c.rgb >> 8*i & 255);
        lo = v[i]<lo ? v[i] : lo;
        hi = v[i]>hi ? v[i] : hi;
    }
    if (!c.ok || !(c.rgb >> 24) || hi-lo < 15) {
        return r;
    }
    r.ok  = 1;
    r.rgb = 0xff000000u;
    for (i32 i = 0; i < 3; i++) {
        r.rgb |= (u32)(((v[i]-lo)*400 + hi-lo) / (2*(hi-lo))) << 8*i;
    }
    return r;
}

// The color s starts with, a word or a function's call, and its length:
// 0 for none.
struct DgColor {
    ChartRgb c;
    iz       len;
};

static DgColor dgcolorhead(Str s)
{
    DgColor r = {};
    iz      i = 0;
    for (; i<s.len && !whitespace(s[i]) && s[i]!='('; i++) {}
    if (i<s.len && s[i]=='(') {
        iz n = find(cuthead(s, i), ")");
        i = n<0 ? i : i+n+1;
    }
    r.c   = dgcolor(takehead(s, i));
    r.len = r.c.ok ? i : 0;
    return r;
}


// Source, a line at a time

struct DgScan {
    Str s;
    iz  i;
    i32 line;  // the number of the line last read
    b32 open;  // no }%% is left
};

struct DgLine {
    Str s;
    b32 ok;
};

// The next line, trimmed.
static DgLine dgrawline(DgScan *x)
{
    DgLine r = {};
    if (x->i < x->s.len) {
        Cut c = cut(cuthead(x->s, x->i), '\n');
        x->i += c.head.len + c.ok;
        x->line++;
        r.s  = trim(c.head);
        r.ok = 1;
    }
    return r;
}

// Go on from to, inside the line last read or after it.
static void dgseek(DgScan *x, iz to)
{
    x->line -= to < x->i;
    for (iz i = x->i; i < to; i++) {
        x->line += x->s[i] == '\n';
    }
    x->i = to;
}

// The next line that says something, past blank ones, comments (%% at
// the start) and directives (%%{init: ...}%%, on one line or several).
static DgLine dgline(DgScan *x)
{
    for (;;) {
        DgLine r = dgrawline(x);
        if (startswith(r.s, "%%{")) {
            iz at  = r.s.data - x->s.data;
            iz len = x->open ? -1 : find(cuthead(x->s, at), "}%%");
            x->open = len < 0;
            if (len >= 0) {
                dgseek(x, at + len + 3);
            }
        } else if (!r.ok || (r.s.len && !startswith(r.s, "%%"))) {
            return r;
        }
    }
}

// The title in the frontmatter, the lines between two of --- at the top,
// if there is one: x goes past it.
static Str dgfrontmatter(DgScan *x)
{
    DgScan y = *x;
    DgLine l = dgrawline(&y);
    for (; l.ok && !l.s.len; l = dgrawline(&y)) {}
    Str title = {};
    if (l.s == "---") {
        for (l = dgrawline(&y); l.ok && !(l.s=="---"); l = dgrawline(&y)) {
            if (!title.len && startswith(l.s, "title:")) {
                title = cuthead(l.s, 6);
            }
        }
        if (l.ok) {
            *x = y;
            return title;
        }
    }
    return {};
}

static Str dgword(Str s)  // up to a blank or a mark after a keyword
{
    iz i = 0;
    for (; i<s.len && !whitespace(s[i]) && s[i]!=':' && s[i]!='{' && s[i]!=';'; i++) {}
    return takehead(s, i);
}


// Parsing a sequence diagram

struct SeqArrow {
    Str s;
    b32 sure;    // no name holds it, as one may -x and -)
    b32 dotted;
    i32 head0;
    i32 head1;
};
static SeqArrow const seqarrows[] = {
    {"->",     1, 0, SQH_NONE,   SQH_NONE},
    {"-->",    1, 1, SQH_NONE,   SQH_NONE},
    {"->>",    1, 0, SQH_NONE,   SQH_FILLED},
    {"-->>",   1, 1, SQH_NONE,   SQH_FILLED},
    {"<<->>",  1, 0, SQH_FILLED, SQH_FILLED},
    {"<<-->>", 1, 1, SQH_FILLED, SQH_FILLED},
    {"-x",     0, 0, SQH_NONE,   SQH_CROSS},
    {"--x",    0, 1, SQH_NONE,   SQH_CROSS},
    {"-)",     0, 0, SQH_NONE,   SQH_OPEN},
    {"--)",    0, 1, SQH_NONE,   SQH_OPEN},
    {"-X",     0, 0, SQH_NONE,   SQH_CROSS},
    {"--X",    0, 1, SQH_NONE,   SQH_CROSS},
    // Not Mermaid's, but written for those above, and as clear
    {"<->",    1, 0, SQH_FILLED, SQH_FILLED},
    {"<-->",   1, 1, SQH_FILLED, SQH_FILLED},
    {"<->>",   1, 0, SQH_FILLED, SQH_FILLED},
    {"<-->>",  1, 1, SQH_FILLED, SQH_FILLED},
    {"--->",   1, 1, SQH_NONE,   SQH_NONE},
    {"--->>",  1, 1, SQH_NONE,   SQH_FILLED},
    // Half heads, new in Mermaid 11.12: drawn whole
    {"-|\\",   1, 0, SQH_NONE,   SQH_FILLED},
    {"--|\\",  1, 1, SQH_NONE,   SQH_FILLED},
    {"-|/",    1, 0, SQH_NONE,   SQH_FILLED},
    {"--|/",   1, 1, SQH_NONE,   SQH_FILLED},
    {"/|-",    1, 0, SQH_FILLED, SQH_NONE},
    {"/|--",   1, 1, SQH_FILLED, SQH_NONE},
    {"\\|-",   1, 0, SQH_FILLED, SQH_NONE},
    {"\\|--",  1, 1, SQH_FILLED, SQH_NONE},
    {"-\\\\",  1, 0, SQH_NONE,   SQH_OPEN},
    {"--\\\\", 1, 1, SQH_NONE,   SQH_OPEN},
    {"-//",    1, 0, SQH_NONE,   SQH_OPEN},
    {"--//",   1, 1, SQH_NONE,   SQH_OPEN},
    {"\\\\-",  1, 0, SQH_OPEN,   SQH_NONE},
    {"\\\\--", 1, 1, SQH_OPEN,   SQH_NONE},
    {"//-",    1, 0, SQH_OPEN,   SQH_NONE},
    {"//--",   1, 1, SQH_OPEN,   SQH_NONE},
};

static Str const SEQ_COLON = "\xef\xbc\x9a";  // the full-width ones
static Str const SEQ_COMMA = "\xef\xbc\x8c";

enum : i32 {
    SQW_NONE,
    SQW_PART,      // participant, actor
    SQW_CREATE,
    SQW_DESTROY,
    SQW_ON,        // activate
    SQW_OFF,       // deactivate
    SQW_NOTE,
    SQW_OPEN,      // loop, alt...
    SQW_ELSE,      // else, and, option
    SQW_END,
    SQW_BOX,
    SQW_NUMBER,    // autonumber
    SQW_TITLE,
    SQW_ACCTITLE,
    SQW_ACCDESCR,
    SQW_IGNORED,   // links, and what else changes nothing drawn here
};

struct SeqWord {
    Str name;
    i32 word;   // SQW_*
    i32 what;   // SQB_*, a block's or the one an SQW_ELSE is of; an actor
};
static SeqWord const seqwords[] = {
    {"participant", SQW_PART,     0},
    {"actor",       SQW_PART,     1},
    {"create",      SQW_CREATE,   0},
    {"destroy",     SQW_DESTROY,  0},
    {"activate",    SQW_ON,       0},
    {"deactivate",  SQW_OFF,      0},
    {"note",        SQW_NOTE,     0},
    {"rect",        SQW_OPEN,     SQB_RECT},
    {"loop",        SQW_OPEN,     SQB_LOOP},
    {"alt",         SQW_OPEN,     SQB_ALT},
    {"opt",         SQW_OPEN,     SQB_OPT},
    {"par",         SQW_OPEN,     SQB_PAR},
    {"par_over",    SQW_OPEN,     SQB_PAR},
    {"critical",    SQW_OPEN,     SQB_CRITICAL},
    {"break",       SQW_OPEN,     SQB_BREAK},
    {"else",        SQW_ELSE,     SQB_ALT},
    {"and",         SQW_ELSE,     SQB_PAR},
    {"option",      SQW_ELSE,     SQB_CRITICAL},
    {"end",         SQW_END,      0},
    {"box",         SQW_BOX,      0},
    {"autonumber",  SQW_NUMBER,   0},
    {"title",       SQW_TITLE,    0},
    {"accTitle",    SQW_ACCTITLE, 0},
    {"accDescr",    SQW_ACCDESCR, 0},
    {"link",        SQW_IGNORED,  0},
    {"links",       SQW_IGNORED,  0},
    {"properties",  SQW_IGNORED,  0},
    {"details",     SQW_IGNORED,  0},
};

static SeqWord seqword(Str w)  // zero if w isn't one
{
    for (i32 i = 0; i < countof(seqwords); i++) {
        if (equalfold(seqwords[i].name, w)) {
            return seqwords[i];
        }
    }
    return {};
}

enum : i32 {  // how a participant is called, and was declared
    SQC_ID       = 1,
    SQC_LABEL    = 2,
    SQC_DECLARED = 4,
    SQC_TURNED   = 8,   // label first
    SQC_SHORT    = 16,  // with a label that is short for its id
};

enum : i32 {  // what a ; is in, if not just a statement
    SQT_TEXT  = 1,
    SQT_TITLE = 2,
};

struct SeqParse {
    Arena    *perm;
    DgScan   *x;
    ChartWhy *why;
    i32       line;      // the statement's
    u8       *end;       // the last end with a ; before it in that, or null
    Str       stmt;
    Str      *ids;       // participants, as messages name them
    SeqPart  *parts;
    b32      *born;      // create was seen: the first message to it does
    b32      *dying;     // destroy was: its last message does
    i32      *inbox;     // the box each is in, from 1
    i32      *called;    // SQC_*, of all that name it
    i32       nparts;
    b32       wide;      // a full-width colon is in one's name
    SeqBox   *boxes;     // their titles and colors
    i32       nboxes;
    SeqEvent *events;
    i32       nevents;
    SeqEvent  spare;     // one too many
    i32      *stack;     // what end closes: an SQ_OPEN's event, or ~a box
    i32       depth;
    i32       base;      // of it, those open since before this line
    i64       num;       // the next message's number, in hundredths
    i64       step;
    b32       numbered;
    Str       title;
    Str       acctitle;
    Str       accdescr;
    iz        textlen;
};

// The reason: the statement's line, a, a name from it, then b.
static void seqfail(SeqParse *p, Str a, Str name = {}, Str b = {})
{
    u8  tmp[96];
    Buf t = chartstackbuf(tmp, countof(tmp));
    print(&t, "line ");
    print(&t, (i64)p->line);
    print(&t, ": ");
    print(&t, a);
    whyset(p->why, finish(&t), name, b);
}

static void seqlarge(SeqParse *p)
{
    whyset(p->why, "too large to draw");
}

static Str seqtext(SeqParse *p, Str s, b32 unquote)
{
    s = trimleft(s);  // it wraps as it must, whatever is asked
    s = startswith(s, "wrap:") ? cuthead(s, 5) : startswith(s, "nowrap:") ? cuthead(s, 7) : s;
    Str r = dgtext(p->perm, s, unquote);
    if (!r.data) {
        seqlarge(p);
    }
    p->textlen += r.len;
    return r;
}

static SeqEvent *seqpush(SeqParse *p, i32 kind)
{
    SeqEvent *e = &p->spare;
    if (p->nevents < DG_ROWMAX) {
        e = p->events + p->nevents++;
    } else {
        seqlarge(p);
    }
    *e = {};
    e->kind = kind;
    e->num  = -1;
    return e;
}

// A participant's name as written, but for quotes around it and a () at
// the end: a function's, or what Mermaid 11.12 has beside an arrow, from
// or to the lifeline itself.
static Str seqname(Str s)
{
    s = trim(s);
    s = dgquoted(s, '"') ? trim(cuttail(cuthead(s, 1), 1)) : s;
    return endswith(s, "()") ? trimright(cuttail(s, 2)) : s;
}

// Whether a statement is a comment. Mermaid takes any after a # for one,
// but #general->>Bot: Hi isn't meant so.
static b32 seqcomment(Str s)
{
    b32 hash = startswith(s, "#") && (s.len==1 || s[1]=='#' || whitespace(s[1]));
    return hash || (startswith(s, "%") && !startswith(s, "%{"));
}

// The participant of a name, or -1: the one with that id, else the only
// one with that label (A as Ann, then Ann->>B). For one that is declared
// (own) only the label of one declared label first counts: it has two ids.
static i32 seqfind(SeqParse *p, Str name, b32 own = 0)
{
    i32 r = -1;
    i32 n = 0;
    for (i32 i = 0; i < p->nparts; i++) {
        if (p->ids[i] == name) {
            return i;
        } else if (name.len && (!own || p->called[i]&SQC_TURNED) &&
                   seqname(p->parts[i].label)==name) {
            r = i;
            n++;
        }
    }
    return n==1 ? r : -1;
}

static i32 seqarrowat(Str s, iz i)  // the longest arrow there, or -1
{
    i32 r   = -1;
    Str at  = cuthead(s, i);
    b32 may = at.len>1 && (at[0]=='-' || at[0]=='<' || at[0]=='/' || at[0]=='\\');
    for (i32 k = 0; may && k<countof(seqarrows); k++) {
        if (startswith(at, seqarrows[k].s) && (r<0 || seqarrows[k].s.len>seqarrows[r].s.len)) {
            r = k;
        }
    }
    return r;
}

// Whether a participant can have a name. With an arrow, a colon, a comma
// or a ; in it, but an entity's, it comes of a line that isn't what it was
// read as.
static b32 seqisname(Str s)
{
    b32 r = s.len && s[0]!='>' && s[0]!='-' && s[s.len-1]!='<' && s[s.len-1]!='-' &&
            find(s, ":")<0 && find(s, ",")<0;
    for (iz i = 0; i<s.len && r;) {
        i32 k = seqarrowat(s, i);
        iz  n = dgentity(cuthead(s, i)).len;
        r  = s[i]!=';' && (k<0 || !seqarrows[k].sure);
        i += n ? n : 1;
    }
    return r;
}

// The participant of a name, as seqfind has it, made if new, and now in
// the box being written, if in none before. 0 with a reason when it can't
// be one, or there are too many. All but a declaration (own) call it so.
static i32 seqwho(SeqParse *p, Str name, b32 own = 0)
{
    i32 i = seqfind(p, name, own);
    if (i<0 && !seqisname(name)) {
        seqfail(p, "can't read ", p->stmt);
        return 0;
    } else if (i<0 && p->nparts==DG_PARTMAX) {
        seqlarge(p);
        return 0;
    } else if (i < 0) {
        i = p->nparts++;
        p->ids[i]         = name;
        p->parts[i].label = seqtext(p, name, 0);
        p->wide          |= find(name, SEQ_COLON) >= 0;
    }
    p->called[i] |= own ? 0 : p->ids[i]==name ? SQC_ID : SQC_LABEL;
    if (p->depth && p->stack[p->depth-1]<0 && !p->inbox[i]) {
        p->inbox[i] = ~p->stack[p->depth-1] + 1;
    }
    return i;
}

// Names and the text after them, cut at the colon: at a full-width one if
// that is first, as text in Chinese has it, unless a participant's name
// has one too.
static Cut seqcolon(SeqParse *p, Str s)
{
    Cut c = cut(s, ':');
    iz  i = p->wide ? -1 : find(c.head, SEQ_COLON);
    if (i >= 0) {
        c.head = takehead(s, i);
        c.tail = cuthead(s, i+SEQ_COLON.len);
        c.ok   = 1;
    }
    return c;
}

static Cut seqcomma(Str s)  // cut at a comma, of either width
{
    iz i = 0;
    for (; i<s.len && s[i]!=',' && !startswith(cuthead(s, i), SEQ_COMMA); i++) {}
    Cut r = {};
    r.ok   = i < s.len;
    r.head = takehead(s, i);
    r.tail = cuthead(s, i + (!r.ok ? 0 : s[i]==',' ? 1 : SEQ_COMMA.len));
    return r;
}

// A message's parts, or what is one but for a name. arrow is -1 when a
// statement isn't one at all.
struct SeqSplit {
    Str from;
    Str to;
    Str text;   // null data without a colon
    i32 arrow;  // in seqarrows
    i32 sign;   // '+', '-' or 0
};

static SeqSplit seqsplitat(SeqParse *p, Str s, iz at, i32 arrow)
{
    SeqSplit r = {};
    Cut      c = seqcolon(p, cuthead(s, at + seqarrows[arrow].s.len));
    r.arrow = arrow;
    r.from  = trim(takehead(s, at));
    r.to    = trim(c.head);
    r.text  = c.ok ? c.tail : Str{};
    for (i32 i = 0; i < 2; i++) {  // a () and a sign, in any order
        if (startswith(r.to, "()")) {
            r.to = trimleft(cuthead(r.to, 2));
        } else if (!r.sign && r.to.len && (r.to[0]=='+' || r.to[0]=='-')) {
            r.sign = r.to[0];
            r.to   = trimleft(cuthead(r.to, 1));
        }
    }
    r.from = seqname(r.from);
    r.to   = seqname(r.to);
    return r;
}

// A statement as a message: FROM ARROW TO: TEXT. The arrow is the first
// no name can hold. Failing that, it is the one with the most of its two
// names known (web-xfer-xB), the first of those (of 64, enough of them):
// before a colon even if neither is. With strict, s only follows a ; in a
// line, so that it is a message only if it has a colon before the next ;,
// or two names known.
static SeqSplit seqsplit(SeqParse *p, Str s, b32 strict)
{
    SeqSplit r = {};
    r.arrow = -1;
    s = strict ? cut(s, ';').head : s;
    Str head = cut(s, ':').head;
    iz  wide = p->wide ? -1 : find(head, SEQ_COLON);
    b32 some = 0;  // an arrow is before that: it is no name's
    for (iz i = 0; i<wide && !some; i++) {
        some = seqarrowat(head, i) >= 0;
    }
    head = some ? takehead(head, wide) : head;
    for (iz i = 0; i<head.len && r.arrow<0; i++) {
        i32 k = seqarrowat(head, i);
        if (k>=0 && seqarrows[k].sure) {
            r = seqsplitat(p, s, i, k);
        }
    }
    SeqSplit maybe = {};
    i32      most  = -1;
    i32      tries = 0;
    for (iz i = 1; i<head.len && r.arrow<0 && tries<64; i++) {
        i32 k = seqarrowat(head, i);
        if (k >= 0) {
            SeqSplit t     = seqsplitat(p, s, i, k);
            i32      known = (seqfind(p, t.from)>=0) + (seqfind(p, t.to)>=0);
            tries++;
            if (t.from.len && t.to.len && known>most) {
                maybe = t;
                most  = known;
            }
        }
    }
    r = most>=(maybe.text.data ? 0 : 2) ? maybe : r;
    if (strict && r.arrow>=0) {
        b32 colon = r.text.data != 0;
        b32 from  = seqfind(p, r.from)>=0 || (colon && seqisname(r.from));
        b32 to    = seqfind(p, r.to)>=0   || (colon && seqisname(r.to));
        r.arrow = from && to ? r.arrow : -1;
    }
    return r;
}

// A note's place: the words before its names. len 0 if s isn't a note's.
struct SeqSide {
    i32 side;  // SQN_*
    iz  len;
};

static SeqSide seqside(Str s)
{
    SeqSide r = {};
    Str     w = dgword(s);
    if (equalfold(w, "over")) {
        r.side = SQN_OVER;
        r.len  = w.len;
        return r;
    }
    r.side = equalfold(w, "left") ? SQN_LEFT : SQN_RIGHT;
    if (r.side==SQN_LEFT || equalfold(w, "right")) {
        Str rest = trimleft(cuthead(s, w.len));
        Str of   = dgword(rest);
        r.len = equalfold(of, "of") ? of.data + of.len - s.data : 0;
    }
    return r;
}

// The names a note has, the first two, where a message has its.
static SeqSplit seqnoted(SeqParse *p, Str s)
{
    SeqSplit r    = {};
    Str      rest = trimleft(cuthead(s, dgword(s).len));
    Cut      c    = seqcomma(seqcolon(p, cuthead(rest, seqside(rest).len)).head);
    r.from = seqname(c.head);
    r.to   = seqname(cut(c.tail, ',').head);
    return r;
}

// The number a word writes, in hundredths, or -1.
static i64 seqnumber(Str s)
{
    Float f = chartnum(s);
    return f.ok && f.val>=0 && f.val<=1e9 ? (i64)(f.val*100 + 0.5) : -1;
}

// Where in s the as before a participant's label is, or -1.
static iz seqas(Str s)
{
    for (iz i = 0; i+3 < s.len; i++) {
        if (whitespace(s[i]) && whitespace(s[i+3]) &&
            equalfold(span(s.data+i+1, s.data+i+3), "as")) {
            return i;
        }
    }
    return -1;
}

// Where in the stack the block of an else, and or option is: the
// innermost of its kind, failing that the innermost at all. -1 if there
// is none: a rect and a box have no parts.
static i32 seqelseof(SeqParse *p, i32 block)
{
    for (i32 pass = 0; pass < 2; pass++) {
        for (i32 i = p->depth-1; i >= 0; i--) {
            i32 k = p->stack[i];
            i32 b = k<0 ? (i32)SQB_RECT : p->events[k].block;
            if (b!=SQB_RECT && (pass || b==block)) {
                return i;
            }
        }
    }
    return -1;
}

// Whether a keyword's statement may have m's arrow in it: in a condition
// or a title, in a participant's label, or in its name (aws-xray).
static b32 seqarrowed(SeqParse *p, SeqWord k, Str s, SeqSplit *m)
{
    b32 sure = seqarrows[m->arrow].sure;
    Str rest = trimleft(cuthead(s, k.name.len));
    switch (k.word) {
    case SQW_ELSE:
        return seqelseof(p, k.what) >= 0;
    case SQW_OPEN:
    case SQW_BOX:
    case SQW_TITLE:
    case SQW_ACCTITLE:
    case SQW_ACCDESCR:
        return 1;
    case SQW_PART:
    case SQW_CREATE:
        return seqas(cut(rest, ':').head) >= 0;
    case SQW_NOTE:
        return seqside(rest).len > 0;
    case SQW_IGNORED:  // or what it says would be lost
        return seqfind(p, seqname(cut(rest, ':').head)) >= 0;
    case SQW_END:
        return 0;
    }
    return !sure;
}

// The keyword that statement s is of, zero if it is none's: a message, if
// m, its split, has an arrow. A keyword before an arrow is a name
// (Note->>A: x), as is one that begins a longer name, if that is known
// (Loop Handler->>A) or the keyword's own statement has no arrow (Link
// Service->>A).
static SeqWord seqkeyword(SeqParse *p, Str s, SeqSplit *m)
{
    Str     w    = dgword(s);
    Str     rest = trimleft(cuthead(s, w.len));
    SeqWord k    = seqword(w);
    if (m->arrow>=0 && ((seqarrowat(rest, 0)>=0 && m->text.data) || seqfind(p, m->from)>=0 ||
                        !seqarrowed(p, k, s, m))) {
        k = {};
    }
    return k;
}

// Whether a name new to the diagram is a piece of code: a bracket or a
// quote in it isn't closed (bindParam('), it goes on after a ? (ok ? p),
// a ' opens in it ('email' FROM), or something is set in it (n = std).
static b32 seqcode(SeqParse *p, Str name)
{
    i32 open  = 0;
    b32 quote = 0;
    b32 r     = 0;
    for (iz i = 0; i < name.len; i++) {
        u8  c   = name[i];
        b32 gap = !i || name[i-1]==' ';
        open  += cpin("([{", c) - cpin(")]}", c);
        quote ^= c == '"';
        r     |= c=='=' || (c=='?' && i+1<name.len) || (gap && cpin("?'", c));
    }
    return (r || open || quote) && seqfind(p, name)<0;
}

static Str seqpast(Str s)  // what follows its first ;s and blanks
{
    for (; s.len && (s[0]==';' || whitespace(s[0])); s = cuthead(s, 1)) {}
    return s;
}

// Whether what follows a ; in a line (s, past blanks) is a statement of
// its own, so that the ; ended the one before, whose names m has. In the
// text of one (SQT_*) it is just more of that unless all of it fits a
// statement: code has a ; and an end, or an arrow, too.
static b32 seqstarts(SeqParse *p, SeqSplit *m, Str s, i32 text)
{
    if (!s.len || startswith(s, "%%") || (!text && (s[0]=='#' || s[0]=='%'))) {
        return 1;
    }
    SeqSplit t      = seqsplit(p, s, 1);
    b32      again  = t.arrow>=0 && (t.from==m->from || t.from==m->to);  // Opt Out->>A
    SeqWord  k      = again ? SeqWord{} : seqkeyword(p, cut(s, ';').head, &t);
    Str      more   = trimleft(cuthead(s, dgword(s).len));
    b32      create = k.word == SQW_CREATE;
    if (create) {
        k    = seqword(dgword(more));
        more = trimleft(cuthead(more, k.name.len));
        if (k.word != SQW_PART) {
            return 0;  // "create user" is words
        }
    }
    iz n = 0;
    for (; n<more.len && more[n]!=';' && more[n]!=':'; n++) {}
    b32 colon = n<more.len && more[n]==':';
    Str name  = seqname(takehead(more, n));
    switch (k.word) {
    case SQW_OPEN:
    case SQW_BOX: {  // a diagram in one line, but not loop do; i++; end
        Str next = seqpast(cut(more, ';').tail);
        return !text || (s.data<p->end && !equalfold(dgword(next), "end") && seqstarts(p, m, next, 0));
    }
    case SQW_ELSE:
        return !text || seqelseof(p, k.what)>=p->base;
    case SQW_END:
        return !name.len && (!text || p->depth>p->base);
    case SQW_NUMBER:
        return !text || (!colon && (!name.len || equalfold(name, "off") || seqnumber(dgword(name))>=0));
    case SQW_ACCTITLE:
    case SQW_ACCDESCR:
        return !text || (colon && !name.len) || startswith(more, "{");
    case SQW_IGNORED:
        return colon && (!text || seqfind(p, name)>=0);
    case SQW_NOTE:
        return seqside(more).len>0 && seqcolon(p, cut(more, ';').head).ok;
    case SQW_ON:
    case SQW_OFF:
    case SQW_DESTROY:
        return !text || (!colon && name.len && (seqfind(p, name)>=0 || name==m->from || name==m->to));
    case SQW_PART:  // not participant count: 5
        return !text || (name.len && (seqas(name)>=0 || find(name, "@{")>0 ||
                                      (!colon && (create || text==SQT_TITLE || find(name, " ")<0))));
    }
    if (!text) {
        return k.word || t.arrow>=0;
    } else if (t.arrow<0 || startswith(t.text, ":") || seqcode(p, t.from) || seqcode(p, t.to)) {
        return 0;  // q->n = std::move(n)
    }
    Str arrow = seqarrows[t.arrow].s;
    if (seqarrows[t.arrow].sure || (arrow[arrow.len-1]==')' && find(t.from, " ")<0)) {
        return 1;
    }
    // Between strangers it may be none, as in x-xsrf-token: a, and it is
    // none to an address: curl -X GET https://a
    return !startswith(t.text, "//") &&
           (again || text==SQT_TITLE || seqfind(p, t.from)>=0 || seqfind(p, t.to)>=0 ||
            t.to==m->from || t.to==m->to);
}

// The length of the first statement of a line: up to a ; that ends one,
// by what is after it and those that follow it. Only what a message, a
// note or a title says is text: a ; in a block's label is Mermaid's.
static iz seqstatementlen(SeqParse *p, Str s)
{
    Str      w     = dgword(s);
    Str      rest  = trimleft(cuthead(s, w.len));
    i32      word  = seqword(w).word;
    b32      part  = word==SQW_PART || word==SQW_CREATE;
    iz       brace = word==SQW_ACCDESCR && startswith(rest, "{") ? rest.data - s.data : -1;
    SeqSplit m     = {};
    i32      text  = word==SQW_TITLE ? SQT_TITLE : 0;
    b32      colon = 0;
    for (iz i = 0; i < s.len; i++) {
        if (i==brace || (part && startswith(cuthead(s, i), "@{"))) {
            iz end = find(cuthead(s, i), "}");
            if (end < 0) {
                return s.len;  // it is closed below, if at all
            }
            i += end;
        } else if (s[i]=='&' || s[i]=='#') {
            iz len = dgentity(cuthead(s, i)).len;
            i += len ? len-1 : 0;
        } else if (s[i] == ';') {
            Str next = seqpast(cuthead(s, i));
            if (seqstarts(p, &m, next, text)) {
                return i;
            }
            i = next.data - s.data - 1;
        } else if (!colon && (s[i]==':' || (!p->wide && startswith(cuthead(s, i), SEQ_COLON)))) {
            Str head = takehead(s, i + (s[i]==':'));
            m = seqsplit(p, head, 0);
            i32 of = seqkeyword(p, head, &m).word;
            m     = of==SQW_NOTE ? seqnoted(p, head) : m;
            text  = of==SQW_TITLE ? SQT_TITLE :
                    !of || of==SQW_NOTE || of==SQW_ACCTITLE || of==SQW_ACCDESCR ? SQT_TEXT : 0;
            colon = 1;
        }
    }
    return s.len;
}

// The last end in a line that a ; is before, or null.
static u8 *seqlastend(Str s)
{
    u8 *r = 0;
    for (Cut c = cut(s, ';'); c.ok;) {
        c = cut(c.tail, ';');
        r = equalfold(trim(c.head), "end") ? c.head.data : r;
    }
    return r;
}

// Whether a name new to the diagram is a piece of a flowchart's edge:
// A-- text -->B, A-->|text|B, A-. text .->B.
static b32 seqedge(SeqParse *p, Str name)
{
    return seqfind(p, name)<0 && (find(name, "--")>=0 || find(name, "|")>=0 || find(name, "-.")>=0);
}

static void seqmessage(SeqParse *p, SeqSplit *m)
{
    if (!m->from.len || !m->to.len) {
        seqfail(p, m->from.len ? Str("no name after the arrow") : Str("no name before the arrow"));
        return;
    } else if (!m->text.data && dgword(m->to).len<m->to.len && seqfind(p, m->to)<0) {
        seqfail(p, "no : in ", p->stmt);  // A->>B Hello: is it all a name?
        return;
    } else if (!m->text.data && (seqedge(p, m->from) || seqedge(p, m->to))) {
        seqfail(p, "can't read ", p->stmt);
        return;
    }
    i32       a = seqwho(p, m->from);
    i32       b = seqwho(p, m->to);
    SeqEvent *e = seqpush(p, SQ_MSG);
    SeqArrow  k = seqarrows[m->arrow];
    e->a       = a;
    e->b       = b;
    e->dotted  = k.dotted;
    e->head0   = k.head0;
    e->head1   = k.head1;
    e->sign    = m->sign;
    e->num     = p->numbered ? p->num : -1;
    e->text    = seqtext(p, m->text, 0);
    p->num    += p->step;
}

static void seqnote(SeqParse *p, Str s, SeqSide side)
{
    Cut c = seqcolon(p, cuthead(s, side.len));
    if (!c.ok) {
        seqfail(p, "no : in the note");
        return;
    }
    i32 first = -1;
    i32 last  = -1;
    for (Cut n = seqcomma(c.head);; n = seqcomma(n.tail)) {
        Str name = seqname(n.head);
        if (name.len) {
            i32 i = seqwho(p, name);
            first = first<0 || i<first ? i : first;
            last  = i>last ? i : last;
        }
        if (!n.ok) {
            break;
        }
    }
    if (first < 0) {
        seqfail(p, "the note is by no one");
        return;
    }
    SeqEvent *e = seqpush(p, SQ_NOTE);
    e->side = side.side;
    e->a    = side.side==SQN_RIGHT ? last : first;
    e->b    = side.side==SQN_LEFT ? first : last;
    e->text = seqtext(p, c.tail, 0);
}

// A key's value in a participant's configuration, {"type": "actor"},
// without its quotes.
static Str seqconfig(Str cfg, Str key)
{
    iz  i = find(cfg, key);
    Str v = i<0 ? Str{} : trim(cut(cuthead(cfg, i), ':').tail);
    b32 q = v.len && (v[0]=='"' || v[0]=='\'');
    return q ? cut(cuthead(v, 1), v[0]).head : trim(cut(cut(v, ',').head, '\n').head);
}

// What was opened at s, if its } is past what was taken for its end (a
// line below, or a %% before it): s to its end, going on after that. A
// reason when there is no }.
static Str seqclosed(SeqParse *p, Str s)
{
    iz  at  = s.data - p->x->s.data;
    Str all = cuthead(p->x->s, at);
    iz  end = find(all, "}");
    if (end < 0) {
        seqfail(p, "no } for its {");
    } else if (end >= s.len) {
        b32 below = find(takehead(all, end), "\n") >= 0;
        end += seqstatementlen(p, cut(cuthead(all, end), '\n').head);
        if (below) {
            dgseek(p->x, at + end);
        }
        s = trim(takehead(all, end));
    }
    return s;
}

static b32 seqascii(Str s)
{
    iz i = 0;
    for (; i<s.len && s[i]<0x80; i++) {}
    return i == s.len;
}

// Whether s is short for name: that has its letters, in their order (WB,
// Web Browser), or is of another script (B, 浏览器).
static b32 seqshort(Str s, Str name)
{
    iz n = 0;
    for (iz i = 0; i < name.len; i++) {
        n += n<s.len && lowercase(name[i])==lowercase(s[n]);
    }
    return n==s.len || (seqascii(s) && !seqascii(name));
}

// Declare a participant by what follows its keyword: ID, or ID@{...}, its
// configuration, over lines if need be, and either as LABEL.
static void seqdeclare(SeqParse *p, Str s, b32 actor, b32 create)
{
    Str id   = s;
    Str cfg  = {};
    iz  open = find(s, "@{");
    iz  as   = seqas(s);
    if (open>=0 && (as<0 || open<as)) {
        Cut c = cut(seqclosed(p, cuthead(s, open)), '}');
        id  = takehead(s, open);
        cfg = c.head;
        s   = c.tail;
        as  = seqas(s);
    } else if (as >= 0) {
        id = takehead(s, as);
    }
    Str label = as<0 ? Str{} : trim(cuthead(s, as+4));
    Str name  = seqname(id);
    i32 how   = SQC_DECLARED;
    b32 words = find(name, " ")>=0 && find(label, " ")<0 && seqisname(label) &&
                !cpin("\"'", label[0]);
    if (words) {
        i32 a = seqfind(p, name, 1);
        i32 b = seqfind(p, seqname(label), 1);
        if ((a<0 || p->called[a]&SQC_TURNED) &&
            (b<0 || !(p->called[b] & SQC_DECLARED) || seqname(p->parts[b].label)==name)) {
            name  = seqname(label);  // "Web Browser" as WB, as PlantUML has it
            label = id;
            how  |= SQC_TURNED;
        } else if (seqshort(label, name)) {
            how |= SQC_SHORT;  // Worker 2 as Worker, after Worker 1 as Worker
        }
    }
    label  = label.len ? label : seqconfig(cfg, "alias");
    actor |= equalfold(seqconfig(cfg, "type"), "actor");
    if (!name.len) {
        seqfail(p, "a participant without a name");
        return;
    }
    i32 had   = p->nparts;
    i32 i     = seqwho(p, name, 1);
    b32 known = p->nparts == had;
    p->called[i]     |= how;
    p->parts[i].actor = actor || (!label.len && p->parts[i].actor);  // listed again
    p->born[i]        = create && !known;
    if (label.len || !known) {
        p->parts[i].label = seqtext(p, label.len ? label : id, 1);
    }
}

static void seqautonumber(SeqParse *p, Str s)
{
    Str w = dgword(s);
    p->numbered = !equalfold(w, "off");
    i64 num  = seqnumber(w);
    i64 step = seqnumber(dgword(trimleft(cuthead(s, w.len))));
    p->num  = num>=0 ? num : p->num;
    p->step = step>0 ? step : num>=0 ? 100 : p->step;
}

static void seqopen(SeqParse *p, Str s, i32 block)
{
    i32       at = p->nevents;
    SeqEvent *e  = seqpush(p, SQ_OPEN);
    e->block = block;
    if (block == SQB_RECT) {  // what else it says is after a color
        DgColor c = dgcolorhead(s);
        e->tint = dgtint(c.c);
        s       = c.len ? trimleft(cuthead(s, c.len)) : Str{};
        s       = seqcomment(s) ? Str{} : s;
    }
    e->text = seqtext(p, s, 0);
    if (e != &p->spare) {
        p->stack[p->depth++] = at;
    }
}

static void seqend(SeqParse *p)
{
    if (p->depth) {  // a stray one closes nothing
        i32 open = p->stack[--p->depth];
        p->base  = p->base<p->depth ? p->base : p->depth;
        if (open >= 0) {
            seqpush(p, SQ_END)->open = open;
        }
    }
}

// An else, and or option, what is still open inside its block closed.
// Outside any, what follows it would read as if it always happened.
static void seqelse(SeqParse *p, Str s, i32 block)
{
    i32 at = seqelseof(p, block);
    if (at < 0) {
        seqfail(p, "no block is open for ", dgword(p->stmt));
        return;
    }
    while (p->depth > at+1) {
        seqend(p);
    }
    p->base = p->base<at ? p->base : at;  // an end in its line is its block's
    SeqEvent *e = seqpush(p, SQ_ELSE);
    e->open = p->stack[at];
    e->text = seqtext(p, s, 0);
}

static void seqbox(SeqParse *p, Str s)
{
    if (p->nboxes == DG_PARTMAX) {
        seqlarge(p);
        return;
    }
    DgColor c = dgcolorhead(s);
    SeqBox *b = p->boxes + p->nboxes;
    b->tint  = dgtint(c.c);
    b->title = seqtext(p, cuthead(s, c.len), 1);
    p->stack[p->depth++] = ~p->nboxes++;
}

// Read a statement: a keyword's, or a message.
static void seqstatement(SeqParse *p, Str s)
{
    p->stmt = s;
    Str      w     = dgword(s);
    Str      rest  = trimleft(cuthead(s, w.len));
    SeqSplit m     = seqsplit(p, s, 0);
    SeqWord  k     = seqkeyword(p, s, &m);
    SeqSide  side  = k.word==SQW_NOTE ? seqside(rest) : SeqSide{};
    b32      colon = rest.len && rest[0]==':';
    switch (k.word) {
    case SQW_NOTE:
        if (side.len) {
            seqnote(p, rest, side);
        } else {
            seqfail(p, "a note is over, left of or right of someone");
        }
        return;
    case SQW_TITLE:
        p->title = seqtext(p, cuthead(rest, colon), 1);
        return;
    case SQW_ACCTITLE:
        p->acctitle = seqtext(p, cuthead(rest, colon), 1);
        return;
    case SQW_ACCDESCR:
        if (startswith(rest, "{")) {  // to a }, over lines if need be
            iz  at  = rest.data + 1 - p->x->s.data;
            Cut c   = cut(cuthead(p->x->s, at), '}');
            iz  end = at + c.head.len + 1;
            if (!c.ok) {
                seqfail(p, "no } for its {");
            } else if (end > p->x->i) {
                dgseek(p->x, end);
            }
            rest = c.head;
        }
        p->accdescr = seqtext(p, cuthead(rest, colon), 1);
        return;
    }

    // What follows any other may end in a comment
    iz comment = find(rest, "%%");
    if (comment==0 || (comment>0 && whitespace(rest[comment-1]))) {
        rest = trimright(takehead(rest, comment));
    }
    switch (k.word) {
    case SQW_PART:
        seqdeclare(p, rest, k.what, 0);
        return;
    case SQW_CREATE: {
        SeqWord t = seqword(dgword(rest));
        rest = t.word==SQW_PART ? trimleft(cuthead(rest, t.name.len)) : rest;
        seqdeclare(p, rest, t.word==SQW_PART && t.what, 1);
    } return;
    case SQW_DESTROY:
    case SQW_ON:
    case SQW_OFF: {
        Str name = seqname(rest);
        if (!name.len) {
            seqfail(p, w, " names no one");
        } else if (k.word == SQW_DESTROY) {
            p->dying[seqwho(p, name)] = 1;
        } else {
            i32       i = seqwho(p, name);
            SeqEvent *e = p->nevents ? p->events + p->nevents-1 : &p->spare;
            if (k.word==SQW_ON && p->nevents && e->kind==SQ_MSG && e->b==i && !e->sign) {
                e->sign = '+';  // as if it had it
            } else {
                seqpush(p, k.word==SQW_ON ? SQ_ON : SQ_OFF)->a = i;
            }
        }
    } return;
    case SQW_OPEN:
        seqopen(p, rest, k.what);
        return;
    case SQW_ELSE:
        seqelse(p, rest, k.what);
        return;
    case SQW_END:
        seqend(p);
        return;
    case SQW_BOX:
        seqbox(p, rest);
        return;
    case SQW_NUMBER:
        seqautonumber(p, rest);
        return;
    case SQW_IGNORED:
        if (!seqcolon(p, rest).ok) {
            seqfail(p, "can't read ", s);
        }
        return;
    }
    if (m.arrow >= 0) {
        seqmessage(p, &m);
    } else if (s[0] != '#') {  // that is a comment of Mermaid's too
        seqfail(p, "can't read ", s);
    }
}

// Which messages create a participant, the first to it if that is the
// first of it anywhere, and which destroy one, its last. A note later
// than that needs the lifeline, so then nothing does.
static void seqlives(SeqParse *p, Arena scratch)
{
    i32 *first = alloc<i32>(&scratch, p->nparts);
    i32 *last  = alloc<i32>(&scratch, p->nparts);
    for (i32 pass = 0; pass < 2; pass++) {
        for (i32 i = 0; i < p->nevents; i++) {
            SeqEvent *e = p->events + i;
            if (e->kind==SQ_OPEN || e->kind==SQ_ELSE || e->kind==SQ_END) {
                continue;
            }
            b32 act = e->kind==SQ_ON || e->kind==SQ_OFF;  // may follow its last
            i32 b   = act ? e->a : e->b;
            if (!pass) {
                first[e->a] = first[e->a] ? first[e->a] : i+1;
                first[b]    = first[b] ? first[b] : i+1;
                last[e->a]  = act ? last[e->a] : i+1;
                last[b]     = act ? last[b] : i+1;
            } else {
                b32 msg = e->kind == SQ_MSG;
                e->created = msg && p->born[b] && first[b]==i+1 && e->a!=b;
                e->gone0   = msg && p->dying[e->a] && last[e->a]==i+1;
                e->gone1   = msg && p->dying[b] && last[b]==i+1 && !e->created;
            }
        }
    }
}

// An accessible name being built: DG_NAMEMAX bytes at most, an ellipsis
// last if there was more.
struct DgName {
    u8  buf[DG_NAMEMAX + 4];
    iz  len;
    b32 full;
};

static void nameput(DgName *r, Str s)
{
    for (iz i = 0; i<s.len && !r->full;) {
        iz at = i;
        utf8decode(s, &i);
        if (r->len+i-at > DG_NAMEMAX) {
            r->len += utf8encode(r->buf + r->len, 0x2026);
            r->full = 1;
        } else {
            copybytes(r->buf + r->len, s.data + at, i - at);
            r->buf[r->len] = s[at]=='\n' ? ' ' : s[at];
            r->len += i - at;
        }
    }
}

// The accessible name: the title, else the kind, a count and who is in
// it; then the description.
static Str seqaxname(SeqParse *p)
{
    DgName r = {};
    Str    t = p->acctitle.len ? p->acctitle : p->title;
    if (t.len) {
        nameput(&r, t);
    } else {
        u8  tmp[64];
        Buf b = chartstackbuf(tmp, countof(tmp));
        print(&b, "Sequence diagram, ");
        print(&b, (i64)p->nparts);
        print(&b, p->nparts==1 ? Str(" participant: ") : Str(" participants: "));
        nameput(&r, finish(&b));
        for (i32 i = 0; i < p->nparts; i++) {
            nameput(&r, i ? Str(", ") : Str(""));
            nameput(&r, p->parts[i].label);
        }
    }
    if (p->accdescr.len) {
        nameput(&r, ". ");
        nameput(&r, p->accdescr);
    }
    u8 *d = chartalloc<u8>(p->perm, r.len);
    if (!d) {
        seqlarge(p);
        return {};
    }
    copybytes(d, r.buf, r.len);
    return {d, r.len};
}

template<typename T>
static T *seqkeep(SeqParse *p, T *v, i32 n)  // a copy in perm
{
    T *r = chartalloc<T>(p->perm, n);
    if (!r) {
        seqlarge(p);
        return 0;
    }
    for (i32 i = 0; i < n; i++) {
        r[i] = v[i];
    }
    return r;
}

// The sequence whose lines follow in x, after its first, which ended in
// rest; null with why set.
static Diagram *seqparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, ChartWhy *why)
{
    iz nstack  = DG_ROWMAX + DG_PARTMAX + 1;
    iz nevents = 2*DG_ROWMAX;  // each of the first may be a block to end
    iz need    = nevents*(iz)sizeof(SeqEvent) + nstack*(iz)sizeof(i32) +
                 DG_PARTMAX*(iz)(sizeof(Str) + sizeof(SeqPart) + 2*sizeof(SeqBox) + 6*sizeof(i32)) + 256;
    if (!fits(&scratch, need)) {
        whyset(why, "too large to draw");
        return 0;
    }
    SeqParse p = {};
    p.perm   = perm;
    p.x      = x;
    p.why    = why;
    p.line   = x->line;
    p.ids    = alloc<Str>(&scratch, DG_PARTMAX);
    p.parts  = alloc<SeqPart>(&scratch, DG_PARTMAX);
    p.born   = alloc<b32>(&scratch, DG_PARTMAX);
    p.dying  = alloc<b32>(&scratch, DG_PARTMAX);
    p.inbox  = alloc<i32>(&scratch, DG_PARTMAX);
    p.called = alloc<i32>(&scratch, DG_PARTMAX);
    p.boxes  = alloc<SeqBox>(&scratch, DG_PARTMAX);
    p.stack  = alloc<i32>(&scratch, nstack);
    p.events = alloc<SeqEvent>(&scratch, nevents);
    p.num    = 100;
    p.step   = 100;
    p.title  = title.len ? seqtext(&p, title, 1) : Str{};
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        p.line = x->line;
        p.end  = seqlastend(l.s);
        p.base = p.depth;
        for (Str s = l.s; s.len && !why->set;) {
            s = seqpast(s);
            iz  n    = seqstatementlen(&p, s);
            Str stmt = trimright(takehead(s, n));
            if (seqcomment(stmt)) {
                break;  // and so is the rest of the line
            } else if (stmt.len) {
                seqstatement(&p, stmt);
            }
            s = cuthead(s, n);
        }
    }
    if (!why->set && !p.nparts) {
        whyset(why, "nothing to draw");
    }
    // Which of its two names messages say tells whose order one was declared
    // in. Mermaid's, if it was turned but goes by the first (User Service as
    // 用户服务), and so were those nobody says. PlantUML's, if it wasn't but
    // goes by the second, and that is a word to type (Postgres as DB).
    b32 back = 0;
    for (i32 i = 0; i < p.nparts; i++) {
        i32 c = p.called[i];
        back |= c&SQC_TURNED && c&SQC_LABEL && !(c & SQC_ID);
    }
    for (i32 i = 0; i < p.nparts; i++) {
        i32 c     = p.called[i];
        Str id    = p.ids[i];
        Str label = p.parts[i].label;
        b32 typed = seqascii(label) && find(label, " ")<0 && (label.len<id.len || !seqascii(id));
        b32 other = c&SQC_TURNED ? back && !seqshort(id, label) : c&SQC_LABEL && typed;
        if (c&SQC_SHORT || (other && !(c & SQC_ID))) {
            p.parts[i].label = seqtext(&p, id, 1);
        }
    }
    if (why->set) {
        return 0;
    }

    while (p.depth) {  // ends left out
        i32 open = p.stack[--p.depth];
        if (open >= 0) {
            SeqEvent *e = p.events + p.nevents++;
            *e = {};
            e->kind = SQ_END;
            e->open = open;
        }
    }
    // A box is around neighbors: twice, if others are between those in it
    SeqBox *boxes  = alloc<SeqBox>(&scratch, DG_PARTMAX);
    i32     nboxes = 0;
    for (i32 i = 0; i < p.nparts; i++) {
        i32 k = p.inbox[i];
        if (k && (!i || p.inbox[i-1]!=k)) {
            boxes[nboxes]         = p.boxes[k-1];
            boxes[nboxes++].first = i;
        }
        if (k) {
            boxes[nboxes-1].last = i;
        }
    }
    seqlives(&p, scratch);

    Diagram *d = chartalloc<Diagram>(perm, 1);
    if (!d) {
        seqlarge(&p);
        return 0;
    }
    d->title   = p.title;
    d->name    = seqaxname(&p);
    d->parts   = seqkeep(&p, p.parts, p.nparts);
    d->nparts  = p.nparts;
    d->boxes   = seqkeep(&p, boxes, nboxes);
    d->nboxes  = nboxes;
    d->events  = seqkeep(&p, p.events, p.nevents);
    d->nevents = p.nevents;
    d->textlen = p.textlen;
    return why->set ? 0 : d;
}


// Parsing any diagram

// Why a diagram isn't drawn, by its first word, which names its kind. Of
// Mermaid's kinds the first ones here are planned.
static void dgotherkind(ChartWhy *why, Str word)
{
    enum : i32 { PLANNED = 11 };
    static Str const kinds[] = {
        "graph", "flowchart", "flowchart-elk", "stateDiagram",
        "stateDiagram-v2", "classDiagram", "classDiagram-v2", "erDiagram",
        "pie", "gantt", "mindmap",
        "gitGraph", "journey", "timeline",
        "quadrantChart", "requirementDiagram", "requirement", "C4Context",
        "C4Container", "C4Component", "C4Dynamic", "C4Deployment",
        "sankey", "sankey-beta", "xychart", "xychart-beta", "block",
        "block-beta", "packet", "packet-beta", "architecture",
        "architecture-beta", "kanban", "radar", "radar-beta", "treemap",
        "treemap-beta", "treeView-beta", "venn-beta", "ishikawa",
        "ishikawa-beta", "wardley-beta", "eventmodeling", "zenuml", "info",
    };
    for (i32 i = 0; i < countof(kinds); i++) {
        if (equalfold(kinds[i], word)) {
            whyset(why, kinds[i], i<PLANNED ? Str(" isn't drawn here yet") : Str(" isn't drawn here"));
            return;
        }
    }
    whyset(why, "no kind of diagram is called ", word);
}

// Make no-break and full-width spaces ones as wide in bytes: Mermaid has
// them for blanks, and no function here does.
static void dgblanks(Str s)
{
    Str wide[] = {"\xc2\xa0", "\xe3\x80\x80"};
    for (iz i = 0; i < s.len; i++) {
        for (i32 k = 0; s[i]>=0x80 && k<countof(wide); k++) {
            for (iz n = startswith(cuthead(s, i), wide[k]) ? wide[k].len : 0; n;) {
                s[i + --n] = ' ';
            }
        }
    }
}

// Mermaid source as a diagram, with all it refers to in perm; else null,
// with why it isn't drawn here in *why, perm then as it was but for that.
static Diagram *diagramparse(Arena *perm, Arena scratch, Str src, Str *why)
{
    byte    *save = perm->beg;
    ChartWhy w    = {};
    Diagram *r    = 0;
    DgScan   x    = {};
    u8      *p    = 0;
    if (src.len <= DG_SRCMAX) {
        x.s.len = chartfixutf8(0, src);
        p       = chartalloc<u8>(&scratch, x.s.len);
    }
    if (!p) {
        whyset(&w, "too large to draw");
    } else {
        x.s.data = p;
        chartfixutf8(p, src);
        dgblanks(x.s);
        x.i = 3*startswith(x.s, "\xef\xbb\xbf");
        Str    title = dgfrontmatter(&x);
        DgLine l     = dgline(&x);
        Str    word  = dgword(l.s);
        Str    rest  = trimleft(cuthead(l.s, word.len));
        if (!l.ok) {
            whyset(&w, "nothing to draw");
        } else if (equalfold(word, "sequenceDiagram")) {
            r = seqparse(perm, scratch, &x, rest, title, &w);
        } else {
            dgotherkind(&w, word.len ? word : l.s);
        }
    }
    if (!r) {
        perm->beg = save;
        *why = whystr(perm, &w);
    }
    return r;
}


// Text laid out

static f32 dgmax(f32 a, f32 b) { return a>b ? a : b; }
static f32 dgmin(f32 a, f32 b) { return a<b ? a : b; }

// Text's widths at a scale, measured a code point at a time, which add
// up, as no font here is kerned.
struct DgFont {
    ChartMeasure *m;
    f32           u;             // pixels a unit
    f32           k;             // the scale
    f32           word;          // the widest word kept whole, in pixels
    f32          *ascii[DGF_N];  // each of the first 128's, once asked for
};

static f32 dgmeasure(DgFont *f, i32 font, Str s)
{
    b32 num = font == DGF_NUM;
    f32 w   = f->m->width(f->m->ctx, num ? (i32)CHART_SMALL : font, num ? f->k*DG_NUM : f->k, s);
    return w>0 && w<1e5f ? w : 0;
}

static DgFont dgfont(Arena *a, ChartMeasure *m, f32 u, f32 k)
{
    DgFont r = {};
    r.m    = m;
    r.u    = u;
    r.k    = k;
    r.word = (f32)DG_WORDMAX*u;
    for (i32 font = 0; font < DGF_N; font++) {
        r.ascii[font] = alloc<f32>(a, 128);
    }
    return r;
}

// A line of a label, in whole pixels, as each is drawn at one: so they
// are evenly apart.
static f32 dglineh(ChartMeasure *m, i32 font)
{
    f32 h = m->lineh[font];
    return h>0 && h<1e4f ? (f32)(i32)(h*DG_LINE + 0.5f) : 0;
}

// The code point at s[*i], *i then past it: its width in font.
static f32 dgadvance(DgFont *f, i32 font, Str s, iz *i)
{
    iz at = *i;
    if (s[at] < 0x80) {
        f32 *w = f->ascii[font] + s[at];
        ++*i;
        *w = *w>0 ? *w : dgmeasure(f, font, span(s.data+at, s.data+*i));
        return *w;
    }
    utf8decode(s, i);
    return dgmeasure(f, font, span(s.data+at, s.data+*i));
}

static f32 dgwidth(DgFont *f, i32 font, Str s)
{
    f32 w = 0;
    for (iz i = 0; i < s.len;) {
        w += dgadvance(f, font, s, &i);
    }
    return w;
}

struct DgLines {
    Str *line;   // of the text wrapped, which they are spans of
    i32  n;      // 0 for no text
    f32  w, h;
};

// Whether only marks, few of them, are from s[i] to that end of its word.
static b32 dgmarks(Str s, iz i, iz step)
{
    i32 n = 0;
    for (; n<4 && i>=0 && i<s.len && s[i]>' ' && s[i]<0x80 && !alnum(s[i]); n++) {
        i += step;
    }
    return n<4 && (i<0 || i>=s.len || s[i]==' ' || s[i]=='\n');
}

// How good a place s[at] is for the next line to begin: at a space, or by
// a Chinese or Japanese character, where its punctuation lets it (2); in a
// word, after a mark, a -> or a =>, before a & or ?, or before a capital in
// a name such as sessionId (1); or no place for it (0), as between two of a
// mark, before one that closes, after one that is of what follows (/:id),
// or where marks would be on a line of their own.
static i32 dgplace(Str s, iz at)
{
    u8 a = at>1 ? s[at-2] : ' ';
    u8 b = s[at-1];
    u8 c = s[at];
    if (c == ' ') {
        return 2;
    } else if ((b | c) & 0x80) {
        iz  i      = at;
        i32 before = utf8prev(s, at, &i);
        i = at;
        i32 after  = utf8decode(s, &i);
        if (cjkchar(before) || cjkchar(after)) {
            return 2*cjkbreak(before, after);
        }
    }
    b32 good = c=='&' || c=='?' || (c>='A' && c<='Z' && b>='a' && b<='z') || cpin("/,._=-(;:", b) ||
               (b=='>' && cpin("-=", a));
    return good && c!=b && !(b==':' && c=='/') && !cpin(")]}>,;!", c) &&
           !(a!=b && cpin("/._=-(:", b) && cpin("/,._=-(;:", a)) &&
           !dgmarks(s, at-1, -1) && !dgmarks(s, at, 1);
}

// The widest piece of s between such places, of those no wider than most.
static f32 dgwidest(DgFont *f, i32 font, Str s, f32 most)
{
    f32 r = 0;
    f32 w = 0;
    for (iz i = 0; i < s.len;) {
        if (s[i]==' ' || s[i]=='\n') {
            i++;
            continue;
        }
        w += dgadvance(f, font, s, &i);
        if (i==s.len || s[i]=='\n' || dgplace(s, i)) {
            r = w<=most && w>r ? w : r;
            w = 0;
        }
    }
    return r;
}

struct DgCut {  // where a line ends, and its width
    iz  end;
    f32 w;
};

// The first line of s, no wider than max, but a code point at least: up
// to a space or the like. Without one, it breaks its word: well, if that
// fills half the line, or if what then follows fits one; else anywhere.
static DgCut dgcutline(DgFont *f, i32 font, Str s, f32 max)
{
    DgCut r = {};
    while (r.end < s.len) {
        iz  i = r.end;
        f32 w = r.w + dgadvance(f, font, s, &i);
        if (r.end && w>max) {
            break;
        }
        r.end = i;
        r.w   = w;
    }
    DgCut well = {};
    for (iz i = r.end; i>0 && r.end<s.len; utf8prev(s, i, &i)) {
        i32 place = dgplace(s, i);
        if (place==2 || (place && !well.end)) {
            well.end = i;
            well.w   = dgwidth(f, font, takehead(s, i));
        }
        if (place == 2) {
            return well;
        }
    }
    f32 rest = 0;
    for (iz i = well.end; i<s.len && rest<=max && (i==well.end || !dgplace(s, i));) {
        rest += dgadvance(f, font, s, &i);
    }
    return well.end && (well.w>=r.w/2 || rest<=max) ? well : r;
}

// Text wrapped to width, or to its widest word where that is wider (but
// for one wider than f->word), and what it then measures.
static DgLines dgwrap(Arena *a, DgFont *f, Str s, i32 font, f32 width)
{
    DgLines    r = {};
    Slice<Str> v = {};
    width = width<f->word ? dgmax(width, dgwidest(f, font, s, f->word)) : width;
    for (Cut c = cut(s, '\n'); s.len; c = cut(c.tail, '\n')) {
        Str t = c.head;
        do {
            DgCut k = dgcutline(f, font, t, width);
            v   = push(a, v, takehead(t, k.end));
            r.w = dgmax(r.w, k.w);
            t   = cuthead(t, k.end + (k.end<t.len && t[k.end]==' '));
        } while (t.len);
        if (!c.ok) {
            break;
        }
    }
    r.line = v.data;
    r.n    = (i32)v.len;
    r.h    = (f32)r.n * dglineh(f->m, font);
    return r;
}


// Laying out a sequence

struct SeqCol {    // a participant, placed
    DgLines name;
    f32     x;       // its lifeline
    f32     half;    // half its box's width
    f32     top;     // its lifeline's ends
    f32     foot;
    b32     gone;    // destroyed by now: a cross there
    b32     dies;    // destroyed at all: no box at the foot
    i32     box;     // the box around it, from 1
    b32     created; // its box at heady, in a message's row
    f32     heady;
    f32     headh;
    i32     act;     // its last activation open, in acts, from 1
    i32     level;   // how many are
    i32     beside;  // the most there are beside a block
};

struct SeqAct {    // an activation: a bar on a lifeline
    i32 part;
    i32 level;     // bars under it
    i32 below;     // the one open before it, from 1
    f32 y0, y1;
};

struct SeqPlace {  // an event, placed
    DgLines text;
    f32     x0, x1;  // a message's ends; a note's or block's sides
    f32     y;       // a message's line, or a note's, block's or else's top
    f32     y1;      // a note's or block's foot
    f32     tab;     // a block: its keyword's tab's width
    f32     least;   //   the least it may be wide
    i32     lo, hi;  //   and its first and last participants
    i32     lev0;    // the bars on a message's ends' lifelines, or a note's
    i32     lev1;
};

struct SeqLayout {
    SeqCol   *cols;
    i32       ncols;
    SeqPlace *at;
    i32      *open;            // the blocks that are, while it is made
    i32       depth;
    SeqAct   *acts;
    i32       nacts;
    DgLines  *boxes;           // their titles
    DgLines   title;
    f32       headh;           // participants' boxes' height, in a row
    f32       boxy;            // boxes' top
    f32       footy;           // the boxes' at the foot
    f32       footh;           //   and their height
    f32       x0, y0, x1, y1;  // the drawing
};

// Room enough for a layout, whatever it is of: text has a line for each
// byte at worst, in an array that doubles, eight at least a text.
static iz seqlayoutroom(Diagram *d)
{
    iz texts = d->nevents + d->nparts + d->nboxes + 1;
    return (2*d->textlen + 16*texts)*(iz)sizeof(Str) +
           d->nevents*(iz)(sizeof(SeqPlace) + sizeof(SeqAct) + 2*sizeof(i32)) +
           d->nparts*(iz)(sizeof(SeqCol) + sizeof(f32)*(uz)d->nparts) +
           d->nboxes*(iz)sizeof(DgLines) + 1024;
}

static Str seqblockname(i32 block)
{
    static Str const names[] = {"", "loop", "alt", "opt", "par", "critical", "break"};
    return names[block];
}

// A number as it is shown, from hundredths, in buf (24 bytes at least).
static Str seqnumtext(i64 v, u8 *buf)
{
    Buf b = chartstackbuf(buf, 24);
    printfloat(&b, (f64)v/100, 2);
    return finish(&b);
}

static f32 seqnumwidth(DgFont *f, i64 v)  // its pill's: a circle, if it fits
{
    u8 tmp[24];
    return dgmax(16*f->u, dgwidth(f, DGF_NUM, seqnumtext(v, tmp)) + 6*f->u);
}

// Where a message to oneself, its ends at x0 and x1, turns back: past its
// number and the arrowheads.
static f32 seqloop(DgFont *f, SeqEvent *e, f32 x0, f32 x1)
{
    f32 num = e->num>=0 ? seqnumwidth(f, e->num)/2 + (f32)(e->head0 ? 14 : 4)*f->u : 0;
    return dgmax(x0 + dgmax(15*f->u, num), x1 + 11*f->u);
}

// Distances asked for between lifelines, the least that satisfy all.
struct SeqGaps {
    f32 *v;  // [i*n + j], i < j
    i32  n;
};

static void seqwant(SeqGaps *g, i32 i, i32 j, f32 w)
{
    if (i>=0 && j<g->n) {  // else there is nothing beside it
        f32 *v = g->v + i*g->n + j;
        *v = dgmax(*v, w);
    }
}

// How far bars reach from a lifeline, level of them on it, to its right
// (side 1) or left (-1): each is 8 wide, the first in the middle of the
// line and the next ones each 4 further right.
static f32 seqreach(i32 side, i32 level, f32 u)
{
    return (side>0 ? 4*(f32)level : level ? 4 : 0)*u;
}

// What is taken now of the room right of participant i (side 1), or left
// of it (-1): by the bars of the one there, and by the sides of the
// blocks open that i is the last in on that side.
static f32 seqbeside(SeqLayout *l, i32 i, i32 side, f32 u)
{
    i32 k = i + side;
    f32 r = k<0 || k>=l->ncols ? 0 : seqreach(-side, l->cols[k].level, u);
    for (i32 d = l->depth-1; d >= 0; d--) {
        SeqPlace *o = l->at + l->open[d];
        if (i != (side>0 ? o->hi : o->lo)) {
            break;
        }
        r += 8*u;
    }
    return r;
}

// The distance a message asks for between its lifelines, or one to
// oneself to the next: its text, clear of the bars at its ends, and pad
// on each side for its numbers.
static void seqwantmessage(SeqGaps *g, SeqLayout *l, DgFont *f, SeqEvent *e, SeqPlace *t, f32 pad)
{
    f32 u  = f->u;
    b32 lr = e->a < e->b;
    i32 lo = lr ? e->a : e->b;
    i32 hi = lr ? e->b : e->a;
    if (lo == hi) {
        f32 x = seqloop(f, e, seqreach(1, t->lev0, u), seqreach(1, t->lev1, u));
        seqwant(g, lo, lo+1, x + t->text.w + 11*u + seqbeside(l, lo, 1, u));
    } else {
        seqwant(g, lo, hi, t->text.w + 2*pad + (e->created ? l->cols[e->b].half : 0) +
                           seqreach(1, lr ? t->lev0 : t->lev1, u) +
                           seqreach(-1, lr ? t->lev1 : t->lev0, u));
    }
}

// Block o's right side (side 1), or left one (-1), that would be at x:
// there, but further out where that is against a lifeline, or the bars it
// has beside the block.
static f32 seqclear(SeqLayout *l, SeqPlace *o, f32 x, i32 side, f32 u)
{
    for (i32 i = 0; i < l->ncols; i++) {
        l->cols[i].beside = l->cols[i].level;
    }
    for (i32 i = 0; i < l->nacts; i++) {
        SeqAct *b = l->acts + i;
        SeqCol *c = l->cols + b->part;
        c->beside = b->y1>o->y && b->level>=c->beside ? b->level+1 : c->beside;
    }
    for (i32 i = 0; i < l->ncols; i++) {
        SeqCol *c  = l->cols + (side>0 ? i : l->ncols-1-i);
        f32     x0 = c->x - seqreach(-1, c->beside, u) - 5*u;
        f32     x1 = c->x + seqreach(1, c->beside, u) + 5*u;
        x = x<=x0 || x>=x1 ? x : side>0 ? x1 : x0;
    }
    return x;
}

// Everything placed, for text wrapped at wrap units a column. a has the
// room (seqlayoutroom).
static SeqLayout seqlayout(Arena *a, DgFont *f, Diagram *d, f32 wrap)
{
    SeqLayout r = {};
    f32       u = f->u;
    i32       n = d->nparts;
    wrap *= u;
    r.ncols = n;
    r.cols  = alloc<SeqCol>(a, n);
    r.at    = alloc<SeqPlace>(a, d->nevents);
    r.open  = alloc<i32>(a, d->nevents);
    r.acts  = alloc<SeqAct>(a, d->nevents);
    r.boxes = alloc<DgLines>(a, d->nboxes);
    SeqGaps g = {};
    g.v = alloc<f32>(a, (iz)n*n);
    g.n = n;

    // Participants, whom each block is around, and the boxes around them
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e  = d->events + k;
        SeqPlace *o  = r.at + (e->kind==SQ_END ? e->open : k);
        i32       lo = e->kind==SQ_END ? o->lo : e->a<e->b ? e->a : e->b;
        i32       hi = e->kind==SQ_END ? o->hi : e->a<e->b ? e->b : e->a;
        r.cols[e->b].created |= e->created;
        r.cols[e->a].dies    |= e->gone0;
        r.cols[e->b].dies    |= e->gone1;
        r.depth -= e->kind == SQ_END;
        if (r.depth && (e->kind==SQ_MSG || e->kind==SQ_NOTE || e->kind==SQ_END)) {
            o = r.at + r.open[r.depth-1];
            o->lo = lo<o->lo ? lo : o->lo;
            o->hi = hi>o->hi ? hi : o->hi;
        } else if (e->kind == SQ_OPEN) {
            o->lo = n;
            o->hi = -1;
            r.open[r.depth++] = k;
        }
    }
    for (i32 i = 0; i < n; i++) {
        SeqCol *c = r.cols + i;
        c->name  = dgwrap(a, f, d->parts[i].label, CHART_TEXT, wrap);
        c->half  = dgmax(c->name.w + 20*u, 50*u)/2;
        c->headh = c->name.h + 14*u;
        r.headh  = dgmax(r.headh, c->created ? 0 : c->headh);
        r.footh  = dgmax(r.footh, c->dies ? 0 : c->headh);
    }
    f32 titleh = 0;
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox *b = d->boxes + i;
        DgLines t = dgwrap(a, f, b->title, CHART_SMALL, wrap*(f32)(b->last - b->first + 1));
        r.boxes[i] = t;
        titleh     = dgmax(titleh, t.h);
        for (i32 k = b->first; k <= b->last; k++) {
            r.cols[k].box = i + 1;
        }
        if (b->first == b->last) {
            r.cols[b->first].half = dgmax(r.cols[b->first].half, t.w/2);
        }
    }
    r.boxy = d->nboxes ? -titleh - 6*u : 0;
    for (i32 i = 0; i+1 < n; i++) {
        SeqCol *c   = r.cols + i;
        f32     gap = c[0].box==c[1].box ? 14 : (f32)(8 + 6*(c[0].box>0) + 6*(c[1].box>0));
        seqwant(&g, i, i+1, c[0].half + c[1].half + gap*u);
    }
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox *b = d->boxes + i;
        if (b->first < b->last) {
            seqwant(&g, b->first, b->last,
                    r.boxes[i].w - r.cols[b->first].half - r.cols[b->last].half);
        }
    }

    // What each event asks for: a message's text clear of its numbers
    f32 pad = 12*u;
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e = d->events + k;
        if (e->kind==SQ_MSG && e->num>=0) {
            pad = dgmax(pad, seqnumwidth(f, e->num)/2 + 14*u);
        }
    }
    i32 last = -1;  // the message just before, activations aside
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e = d->events + k;
        SeqPlace *t = r.at + k;
        SeqCol   *c = r.cols + e->a;
        i32       lo = e->a<e->b ? e->a : e->b;
        i32       hi = e->a<e->b ? e->b : e->a;
        f32       across = (f32)(hi - lo);
        switch (e->kind) {
        case SQ_MSG:
            t->lev0 = c->level;
            r.cols[e->b].level += e->sign=='+' && !e->gone1;
            t->lev1 = r.cols[e->b].level;
            c->level -= e->sign=='-' && c->level;
            t->text   = dgwrap(a, f, e->text, CHART_SMALL, lo<hi ? wrap*across + pad*(across-1) : wrap);
            seqwantmessage(&g, &r, f, e, t, pad);
            break;
        case SQ_NOTE: {
            f32 room = lo<hi ? wrap*across + 30*u : wrap;
            t->text  = dgwrap(a, f, e->text, CHART_SMALL, room);
            f32 w    = t->text.w + 14*u;
            f32 out0 = seqbeside(&r, lo, -1, u);
            f32 out1 = seqbeside(&r, hi, 1, u);
            t->lev0  = c->level;
            if (lo < hi) {
                seqwant(&g, lo, hi, w - 30*u);
            } else if (e->side == SQN_OVER) {
                seqwant(&g, lo-1, lo, w/2 + 8*u + out0);
                seqwant(&g, lo, lo+1, w/2 + 8*u + out1);
            } else if (e->side == SQN_LEFT) {
                seqwant(&g, lo-1, lo, w + 18*u + out0);
            } else {
                seqwant(&g, lo, lo+1, w + 18*u + out1 + seqreach(1, t->lev0, u));
            }
        } break;
        case SQ_OPEN:
            t->x0    = 1e7f;
            t->x1    = -1e7f;
            t->text  = dgwrap(a, f, e->text, CHART_SMALL, 260*u);
            t->tab   = e->block==SQB_RECT ? 0 :
                       dgwidth(f, CHART_SMALL, seqblockname(e->block)) + 10*u;
            t->least = t->tab + t->text.w + 12*u;
            r.open[r.depth++] = k;
            break;
        case SQ_ELSE: {
            SeqPlace *o = r.at + e->open;
            t->text  = dgwrap(a, f, e->text, CHART_SMALL, 260*u);
            o->least = dgmax(o->least, t->text.w + 12*u);
        } break;
        case SQ_END:
            r.depth--;
            break;
        case SQ_ON:
            c->level++;
            if (last >= 0) {  // the bar begins on that one's line, which ends at it
                SeqEvent *m = d->events + last;
                SeqPlace *o = r.at + last;
                if (m->b==e->a && !m->gone1) {
                    o->lev1 = o->lev1>c->level ? o->lev1 : c->level;
                } else if (m->a==e->a && !m->gone0) {
                    o->lev0 = o->lev0>c->level ? o->lev0 : c->level;
                }
                seqwantmessage(&g, &r, f, m, o, pad);
            }
            break;
        case SQ_OFF:
            c->level -= c->level > 0;
            break;
        }
        last = e->kind==SQ_MSG ? k : e->kind==SQ_ON || e->kind==SQ_OFF ? last : -1;
    }
    for (i32 j = 1; j < n; j++) {
        for (i32 i = 0; i < j; i++) {
            if (g.v[i*n + j] > 0) {
                r.cols[j].x = dgmax(r.cols[j].x, r.cols[i].x + g.v[i*n + j]);
            }
        }
    }

    // Rows, from the top
    for (i32 i = 0; i < n; i++) {
        r.cols[i].top   = r.headh;
        r.cols[i].level = 0;
        r.x0 = i ? dgmin(r.x0, r.cols[i].x - r.cols[i].half) : -r.cols[i].half;
        r.x1 = dgmax(r.x1, r.cols[i].x + r.cols[i].half);
    }
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox *b = d->boxes + i;
        r.x0 = dgmin(r.x0, r.cols[b->first].x - r.cols[b->first].half - 6*u);
        r.x1 = dgmax(r.x1, r.cols[b->last].x + r.cols[b->last].half + 6*u);
    }
    f32 y     = r.headh + 12*u;
    f32 lasty = 0;  // where an activation starts, after that message
    last = -1;
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e  = d->events + k;
        SeqPlace *t  = r.at + k;
        SeqCol   *ca = r.cols + e->a;
        SeqCol   *cb = r.cols + e->b;
        f32       x0 = 1e7f;   // what this row spans, for the blocks
        f32       x1 = -1e7f;  // around it
        SeqCol   *on  = 0;     // whom it activates, or deactivates
        SeqCol   *off = 0;
        f32       acty = y;
        switch (e->kind) {
        case SQ_MSG:
            on  = e->sign=='+' && !e->gone1 ? cb : 0;
            off = e->sign=='-' ? ca : 0;
            if (e->a == e->b) {
                y += 4*u;
                t->y  = y;
                t->x0 = ca->x + seqreach(1, t->lev0, u);
                t->x1 = ca->x + seqreach(1, t->lev1, u);
                lasty = y + 12*u;
                x0    = ca->x - 6*u;
                x1    = seqloop(f, e, t->x0, t->x1) + 5*u + t->text.w;
                r.x1  = dgmax(r.x1, x1);
                y    += dgmax(t->text.h, 16*u) + 10*u;
            } else {
                i32 s  = e->a<e->b ? 1 : -1;
                f32 up = t->text.h + (t->text.n ? 5 : 8)*u;
                y += e->created ? dgmax(up, cb->headh/2 + 2*u) : up;
                t->y  = y;
                t->x0 = ca->x + (f32)s*seqreach(s, t->lev0, u);
                t->x1 = cb->x - (f32)s*(e->created ? cb->half : seqreach(-s, t->lev1, u));
                lasty = y;
                x0    = dgmin(ca->x, cb->x) - 6*u;
                x1    = dgmax(ca->x, cb->x) + 6*u;
                if (e->created) {
                    cb->heady = y - cb->headh/2;
                    cb->top   = y + cb->headh/2;
                    x0 = dgmin(x0, cb->x - cb->half);
                    x1 = dgmax(x1, cb->x + cb->half);
                    y += cb->headh/2 - 2*u;
                }
                y += 12*u;
            }
            if (e->num >= 0) {
                f32 half = seqnumwidth(f, e->num)/2;
                x0   = dgmin(x0, t->x0 - half + 4*u);
                x1   = dgmax(x1, t->x0 + half - 4*u);
                r.x0 = dgmin(r.x0, t->x0 - half);
                r.x1 = dgmax(r.x1, t->x0 + half);
            }
            if (e->gone1) {
                cb->gone = 1;
                cb->foot = lasty;
            }
            if (e->gone0) {  // its cross below its number
                ca->gone = 1;
                ca->foot = lasty + (e->num>=0 ? 14*u : 0);
                y       += e->num>=0 ? 8*u : 0;
            }
            acty = lasty;
            last = k;
            break;
        case SQ_NOTE: {
            f32 w = t->text.w + 14*u;
            y += 4*u;
            if (e->side == SQN_OVER) {
                w     = e->a<e->b ? dgmax(w, cb->x - ca->x + 30*u) : w;
                t->x0 = (ca->x + cb->x)/2 - w/2;
            } else if (e->side == SQN_LEFT) {
                t->x0 = ca->x - 10*u - w;
            } else {
                t->x0 = ca->x + 10*u + seqreach(1, t->lev0, u);
            }
            t->x1 = t->x0 + w;
            t->y  = y;
            t->y1 = y + t->text.h + 8*u;
            x0    = dgmin(t->x0, ca->x - 6*u);
            x1    = dgmax(t->x1, cb->x + 6*u);
            r.x0  = dgmin(r.x0, t->x0);
            r.x1  = dgmax(r.x1, t->x1);
            y     = t->y1 + 8*u;
            last  = -1;
        } break;
        case SQ_OPEN:
            y += 6*u;
            t->y = y;
            y += e->block==SQB_RECT && !t->text.n ? 4*u : dgmax(t->text.h, dglineh(f->m, CHART_SMALL)) + 8*u;
            r.open[r.depth++] = k;
            last = -1;
            break;
        case SQ_ELSE:
            y += 4*u;
            t->y = y;
            y += t->text.h + 8*u;
            last = -1;
            break;
        case SQ_END: {
            SeqPlace *o = r.at + e->open;
            assert(r.depth && r.open[r.depth-1]==e->open);
            r.depth--;
            if (o->x1 < o->x0) {  // nothing inside
                o->x0 = r.cols[0].x - 10*u;
                o->x1 = r.cols[n-1].x + 10*u;
            }
            o->x0 = seqclear(&r, o, o->x0 - 8*u, -1, u);
            o->x1 = seqclear(&r, o, dgmax(o->x1 + 8*u, o->x0 + o->least), 1, u);
            y += 4*u;
            o->y1 = y;
            x0    = o->x0;
            x1    = o->x1;
            r.x0  = dgmin(r.x0, x0);
            r.x1  = dgmax(r.x1, x1);
            y    += 6*u;
            last  = -1;
        } break;
        case SQ_ON:
        case SQ_OFF:
            on   = e->kind==SQ_ON && !ca->gone ? ca : 0;
            off  = e->kind==SQ_OFF ? ca : 0;
            acty = last>=0 && (d->events[last].a==e->a || d->events[last].b==e->a) ? lasty : y;
            acty = ca->gone ? ca->foot : acty;
            break;
        }
        for (i32 i = 0; x0<=x1 && i<r.depth; i++) {
            SeqPlace *o = r.at + r.open[i];
            o->x0 = dgmin(o->x0, x0);
            o->x1 = dgmax(o->x1, x1);
        }
        if (on) {
            SeqAct *b = r.acts + r.nacts++;
            b->part   = (i32)(on - r.cols);
            b->level  = on->level++;
            b->below  = on->act;
            b->y0     = dgmax(acty, on->top);  // not on a head just made
            on->act   = r.nacts;
            r.x1      = dgmax(r.x1, on->x + seqreach(1, on->level, u));
        } else if (off && off->act) {
            SeqAct *b = r.acts + off->act - 1;
            b->y1     = dgmax(acty, b->y0 + 4*u);
            off->act  = b->below;
            off->level--;
        }
    }
    r.footy = y + 4*u;
    for (i32 i = 0; i < n; i++) {  // what is still active ends there
        SeqCol *c = r.cols + i;
        c->foot = c->gone ? c->foot : r.footy;
        for (i32 k = c->act; k; k = r.acts[k-1].below) {
            r.acts[k-1].y1 = dgmax(c->gone ? c->foot : y, r.acts[k-1].y0 + 4*u);
        }
    }

    r.y1    = r.footy + r.footh + (d->nboxes ? 6*u : 0);
    r.title = dgwrap(a, f, d->title, CHART_BOLD, dgmax(r.x1 - r.x0, 200*u));
    r.x1    = dgmax(r.x1, r.x0 + r.title.w);
    r.y0    = r.boxy - (r.title.n ? r.title.h + 8*u : 0);
    return r;
}


// How wide it is then, in pixels.
static f32 seqwidth(Arena scratch, DgFont *f, Diagram *d, i32 wrap)
{
    SeqLayout l = seqlayout(&scratch, f, d, (f32)wrap);
    return l.x1 - l.x0;
}


// Drawing one

// Items made: once only counted, then kept.
struct DgDraw {
    ChartBuild  b;
    DgFont     *f;
    f32         k;        // the size it is drawn at, of its own
    f32         x0, y0;   // the drawing's left and top, laid out
    iz          n;        // items made
    b32         keep;     // the second time
    ChartPt     pts[16];  // a path's, the first
};

static f32 dgx(DgDraw *d, f32 x) { return chartf32((x - d->x0)*d->k); }
static f32 dgy(DgDraw *d, f32 y) { return chartf32((y - d->y0)*d->k); }

static ChartPaint dgpaint(i32 kind, f32 opacity = 1, u32 rgb = 0)
{
    ChartPaint r = {};
    r.kind    = kind;
    r.rgb     = rgb;
    r.opacity = opacity;
    return r;
}

static ChartItem *dgitem(DgDraw *d, i32 kind, ChartPaint p)
{
    d->n++;
    return csitem(&d->b, kind, p);
}

// A rectangle, filled, or with a stroke, in units.
static ChartItem *dgrect(DgDraw *d, ChartPaint p, f32 x0, f32 y0, f32 x1, f32 y1, f32 round, f32 stroke)
{
    ChartItem *it = dgitem(d, CI_RECT, p);
    it->x0     = dgx(d, x0);
    it->y0     = dgy(d, y0);
    it->x1     = dgx(d, x1);
    it->y1     = dgy(d, y1);
    it->r1     = round*d->f->u*d->k;
    it->stroke = stroke*d->f->u*d->k;
    return it;
}

static ChartItem *dgseg(DgDraw *d, ChartPaint p, f32 x0, f32 y0, f32 x1, f32 y1, f32 stroke, b32 dash)
{
    ChartItem *it = dgitem(d, CI_SEGMENT, p);
    it->x0     = dgx(d, x0);
    it->y0     = dgy(d, y0);
    it->x1     = dgx(d, x1);
    it->y1     = dgy(d, y1);
    it->stroke = stroke*d->f->u*d->k;
    it->dash   = dash ? 4*d->f->u*d->k : 0;
    return it;
}

// A path or a polygon through n points (16 at most), as laid out.
static ChartItem *dgpath(DgDraw *d, i32 kind, ChartPaint p, ChartPt *pts, i32 n, f32 stroke)
{
    ChartItem *it = dgitem(d, kind, p);
    it->pts    = d->pts;
    it->npts   = n;
    it->stroke = stroke*d->f->u*d->k;
    if (d->keep) {
        it->pts = chartalloc<ChartPt>(d->b.perm, n);
        if (!it->pts) {
            d->b.full = 1;
            it->pts   = d->pts;
        }
    }
    for (i32 i = 0; i < n; i++) {
        it->pts[i] = {dgx(d, pts[i].x), dgy(d, pts[i].y)};
    }
    return it;
}

// Lines of text down from y, at x as aligned.
static void dglines(DgDraw *d, ChartPaint p, DgLines *t, f32 x, f32 y, i32 align, i32 font)
{
    f32 h = dglineh(d->f->m, font);
    for (i32 i = 0; i < t->n; i++) {
        if (t->line[i].len) {
            ChartItem *it = dgitem(d, CI_TEXT, p);
            it->text     = t->line[i];
            it->font     = font;
            it->scale    = d->k;
            it->align    = align;
            it->baseline = CB_MIDDLE;
            it->x0       = dgx(d, x);
            it->y0       = dgy(d, y + ((f32)i + 0.5f)*h);
        }
    }
}

// An area behind others, and its outline: in the author's color, or as a
// group's are.
static ChartPaint dgfill(DgTint t)
{
    return t.ok ? dgpaint(CP_RGB, 0.12f, t.rgb) : dgpaint(CP_DIM, 0.05f);
}

static ChartPaint dgedge(DgTint t)
{
    return t.ok ? dgpaint(CP_HUE, 1, t.rgb) : dgpaint(CP_DIM, 0.7f);
}

struct DgBox {
    f32 x0, y0, x1, y1;
    b32 bar;             // an activation's
};

// What stands over lifelines and the sides of boxes, which are cut there,
// as are bars but by bars, from the top down: at most two to an event, one
// of them its bar.
static Slice<DgBox> seqcovers(Arena *a, DgFont *f, Diagram *d, SeqLayout *l)
{
    Slice<DgBox> r = {};
    f32          u = f->u;
    r.cap  = 2*(iz)d->nevents;
    r.data = alloc<DgBox>(a, r.cap);
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e = d->events + k;
        SeqPlace *t = l->at + k;
        f32       w = t->text.w;
        f32       h = t->text.h;
        DgBox     b = {};
        if (e->kind==SQ_MSG && t->text.n && e->a!=e->b) {
            f32 c = (t->x0 + t->x1)/2;
            b = {c - w/2 - 3*u, t->y - h - 3*u, c + w/2 + 3*u, t->y - 3*u, 0};
        } else if (e->kind==SQ_MSG && t->text.n) {
            f32 x = seqloop(f, e, t->x0, t->x1) + 5*u;
            b = {x - 3*u, t->y - u, x + w + 3*u, t->y - u + h, 0};
        } else if (e->kind == SQ_NOTE) {
            b = {t->x0, t->y, t->x1, t->y1, 0};
        } else if (e->kind==SQ_OPEN && (e->block!=SQB_RECT || t->text.n)) {
            f32 th = dgmax(h, dglineh(f->m, CHART_SMALL));
            b = {t->x0, t->y, t->x0 + t->tab + (t->text.n ? w + 10*u : 0), t->y + th + 3*u, 0};
        } else if (e->kind==SQ_ELSE && t->text.n) {
            f32 x = l->at[e->open].x0;
            b = {x, t->y + u, x + w + 10*u, t->y + h + 2*u, 0};
        }
        if (b.x1 > b.x0) {
            r.data[r.len++] = b;
        }
    }
    for (i32 i = 0; i < l->nacts; i++) {
        SeqAct *b = l->acts + i;
        if (!b->level) {
            f32 x = l->cols[b->part].x;
            r.data[r.len++] = {x - 5*u, b->y0, x + 5*u, b->y1, 1};
        }
    }
    for (iz i = 1; i < r.len; i++) {  // nearly in order as it is
        DgBox b = r.data[i];
        iz    k = i;
        for (; k && r.data[k-1].y0>b.y0; k--) {
            r.data[k] = r.data[k-1];
        }
        r.data[k] = b;
    }
    return r;
}

// A stretch of a line downward that nothing covers.
struct DgStretch {
    f32 y0, y1;  // the same when there is none
    iz  k;       // the first cover that may be past it
};

// The stretch after s of a line x0 to x1 wide, down to end. With bars,
// bars cover it too.
static DgStretch dgstretch(DgStretch s, Slice<DgBox> covers, f32 x0, f32 x1, f32 end, b32 bars)
{
    DgStretch r = {s.y1, end, s.k};
    for (; r.k<covers.len && covers[r.k].y0<end; r.k++) {
        DgBox b = covers[r.k];
        if (b.x0<x1 && x0<b.x1 && b.y1>r.y0 && (bars || !b.bar)) {
            if (b.y0 > r.y0) {
                r.y1 = b.y0;
                return r;
            }
            r.y0 = b.y1;
        }
    }
    r.y0 = dgmin(r.y0, end);
    return r;
}

// A line down at x, but where something stands over it.
static void seqdrawdown(DgDraw *d, ChartPaint p, f32 x, f32 y0, f32 y1, Slice<DgBox> covers)
{
    for (DgStretch s = {y0, y0, 0};;) {
        s = dgstretch(s, covers, x, x, y1, 1);
        if (s.y1 <= s.y0) {
            break;
        }
        dgseg(d, p, x, s.y0, x, s.y1, 1, 0);
    }
}

// An activation's bar, open at an end where it goes under something.
static void seqdrawbar(DgDraw *d, SeqAct *b, f32 x, Slice<DgBox> covers)
{
    f32        z   = x + 8*d->f->u;
    ChartPaint dim = dgpaint(CP_DIM);
    for (DgStretch s = {b->y0, b->y0, 0};;) {
        s = dgstretch(s, covers, x, z, b->y1, 0);
        if (s.y1 <= s.y0) {
            break;
        }
        dgrect(d, dgpaint(CP_BG), x, s.y0, z, s.y1, 0, 0);
        dgrect(d, dgpaint(CP_DIM, 0.25f), x, s.y0, z, s.y1, 0, 0);
        dgseg(d, dim, x, s.y0, x, s.y1, 1, 0);
        dgseg(d, dim, z, s.y0, z, s.y1, 1, 0);
        if (s.y0 == b->y0) {
            dgseg(d, dim, x, s.y0, z, s.y0, 1, 0);
        }
        if (s.y1 == b->y1) {
            dgseg(d, dim, x, s.y1, z, s.y1, 1, 0);
        }
    }
}

static void seqdrawhead(DgDraw *d, SeqCol *c, b32 actor, f32 y, f32 h)
{
    f32 round = actor ? 12 : 2;
    dgrect(d, dgpaint(CP_DIM, 0.12f), c->x - c->half, y, c->x + c->half, y + h, round, 0);
    dgrect(d, dgpaint(CP_DIM), c->x - c->half, y, c->x + c->half, y + h, round, 1);
    dglines(d, dgpaint(CP_TEXT), &c->name, c->x, y + (h - c->name.h)/2, CA_CENTER, CHART_TEXT);
}

// An arrowhead at x,y, pointing right (side 1) or left (-1). Returns how
// far short of its point its line stops, so as not to blunt it.
static f32 seqdrawtip(DgDraw *d, i32 head, f32 x, f32 y, f32 side)
{
    f32 u = d->f->u;
    f32 s = side*u;
    ChartPaint dim = dgpaint(CP_DIM);
    switch (head) {
    case SQH_FILLED: {
        ChartPt p[] = {{x, y}, {x - 8*s, y + 4*s}, {x - 8*s, y - 4*s}};
        dgpath(d, CI_POLY, dim, p, 3, 0);
    } return 6*u;
    case SQH_OPEN: {
        ChartPt p[] = {{x - 7*s, y - 4*u}, {x, y}, {x - 7*s, y + 4*u}};
        dgpath(d, CI_PATH, dim, p, 3, 1.3f);
    } break;
    case SQH_CROSS:
        dgseg(d, dim, x - 8*s, y - 4*u, x, y + 4*u, 1.5f, 0);
        dgseg(d, dim, x - 8*s, y + 4*u, x, y - 4*u, 1.5f, 0);
        break;
    }
    return 0;
}

static void seqdrawnumber(DgDraw *d, i64 num, f32 x, f32 y)
{
    if (num < 0) {
        return;
    }
    u8  tmp[24];
    f32 u = d->f->u;
    Str s = seqnumtext(num, tmp);
    f32 w = seqnumwidth(d->f, num);
    dgrect(d, dgpaint(CP_DIM), x - w/2, y - 8*u, x + w/2, y + 8*u, 8, 0);
    if (d->keep) {
        u8 *p = chartalloc<u8>(d->b.perm, s.len);
        d->b.full |= !p;
        copybytes(p, s.data, p ? s.len : 0);
        s = {p, p ? s.len : 0};
    }
    ChartItem *it = dgitem(d, CI_TEXT, dgpaint(CP_BG));
    it->text     = s;
    it->scale    = d->k*DG_NUM;
    it->align    = CA_CENTER;
    it->baseline = CB_MIDDLE;
    it->x0       = dgx(d, x);
    it->y0       = dgy(d, y);
}

static void seqdrawmessage(DgDraw *d, SeqEvent *e, SeqPlace *t)
{
    f32        u   = d->f->u;
    ChartPaint dim = dgpaint(CP_DIM);
    if (e->a == e->b) {  // a loop out and back, its corners round
        f32     x = t->x0;
        f32     y = t->y + 2*u;
        f32     z = t->x1 + seqdrawtip(d, e->head1, t->x1, y + 10*u, -1);
        f32     r = seqloop(d->f, e, x, t->x1);
        ChartPt p[] = {
            {x, y}, {r - 5*u, y}, {r - 2.5f*u, y + 0.7f*u}, {r - 0.7f*u, y + 2.5f*u},
            {r, y + 5*u}, {r - 0.7f*u, y + 7.5f*u}, {r - 2.5f*u, y + 9.3f*u},
            {r - 5*u, y + 10*u}, {z, y + 10*u},
        };
        if (e->head0) {  // beside the number
            p[0].x += e->num>=0 ? seqnumwidth(d->f, e->num)/2 : 0;
            p[0].x += seqdrawtip(d, e->head0, p[0].x, y, -1);
        }
        i32 n = countof(p) - (z > r - 5.5f*u);  // back to a new bar, it ends at its corner
        dgpath(d, CI_PATH, dim, p, n, 1.2f)->dash = e->dotted ? 4*u*d->k : 0;
        dglines(d, dgpaint(CP_TEXT), &t->text, r + 5*u, t->y - u, CA_LEFT, CHART_SMALL);
        seqdrawnumber(d, e->num, x, y);
        return;
    }
    f32 s     = t->x0<t->x1 ? 1 : -1;
    f32 z0    = t->x0 + (e->head0 && e->num>=0 ? s*seqnumwidth(d->f, e->num)/2 : 0);
    f32 z1    = t->x1;
    i32 head1 = e->gone1 && e->head1==SQH_CROSS ? (i32)SQH_NONE : e->head1;  // it ends in one
    z0 += s*seqdrawtip(d, e->head0, z0, t->y, -s);
    z1 -= s*seqdrawtip(d, head1, z1, t->y, s);
    dgseg(d, dim, z0, t->y, z1, t->y, 1.2f, e->dotted);
    dglines(d, dgpaint(CP_TEXT), &t->text, (t->x0 + t->x1)/2, t->y - t->text.h - 3*u, CA_CENTER,
            CHART_SMALL);
    seqdrawnumber(d, e->num, t->x0, t->y);
}

// A block's outline, its keyword in a tab, and its condition.
static void seqdrawblock(DgDraw *d, SeqEvent *e, SeqPlace *t, ChartPaint label)
{
    f32        u    = d->f->u;
    f32        h    = dglineh(d->f->m, CHART_SMALL);
    ChartPaint line = dgpaint(CP_DIM, 0.7f);
    Str        name = seqblockname(e->block);
    DgLines    tab  = {};
    tab.line = &name;
    tab.n    = 1;
    dgrect(d, dgpaint(CP_DIM, 0.12f), t->x0, t->y, t->x0 + t->tab, t->y + h + 3*u, 0, 0);
    dgrect(d, line, t->x0, t->y, t->x1, t->y1, 0, 1);
    dgseg(d, line, t->x0 + t->tab, t->y, t->x0 + t->tab, t->y + h + 3*u, 1, 0);
    dgseg(d, line, t->x0, t->y + h + 3*u, t->x0 + t->tab, t->y + h + 3*u, 1, 0);
    dglines(d, dgpaint(CP_TEXT), &tab, t->x0 + 5*u, t->y + 1.5f*u, CA_LEFT, CHART_SMALL);
    dglines(d, label, &t->text, t->x0 + t->tab + 6*u, t->y + 1.5f*u, CA_LEFT, CHART_SMALL);
}

// The whole, from what is behind to what is in front. Labels are dim but
// in a diagram with colored areas, on which dim text is hard to read.
static void seqdraw(DgDraw *w, Diagram *d, SeqLayout *l, Slice<DgBox> covers)
{
    f32        u     = w->f->u;
    ChartPaint dim   = dgpaint(CP_DIM);
    ChartPaint line  = dgpaint(CP_DIM, 0.7f);
    b32        color = 0;
    for (i32 i = 0; i < d->nboxes; i++) {
        color |= d->boxes[i].tint.ok;
    }
    for (i32 k = 0; k < d->nevents; k++) {
        color |= d->events[k].tint.ok;
    }
    ChartPaint label = dgpaint(color ? CP_TEXT : CP_DIM);
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox    *b    = d->boxes + i;
        SeqCol    *c0   = l->cols + b->first;
        SeqCol    *c1   = l->cols + b->last;
        ChartPaint edge = dgedge(b->tint);
        f32        x0   = c0->x - c0->half - 6*u;
        f32        x1   = c1->x + c1->half + 6*u;
        dgrect(w, dgfill(b->tint), x0, l->boxy, x1, l->y1, 0, 0);
        dgseg(w, edge, x0, l->boxy, x1, l->boxy, 1, 0);
        dgseg(w, edge, x0, l->y1, x1, l->y1, 1, 0);
        seqdrawdown(w, edge, x0, l->boxy, l->y1, covers);  // messages cross these
        seqdrawdown(w, edge, x1, l->boxy, l->y1, covers);
        dglines(w, label, l->boxes + i, (x0 + x1)/2, l->boxy + 2*u, CA_CENTER, CHART_SMALL);
    }
    dglines(w, dgpaint(CP_TEXT), &l->title, l->x0, l->y0, CA_LEFT, CHART_BOLD);
    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e = d->events + k;
        SeqPlace *t = l->at + k;
        if (e->kind==SQ_OPEN && e->block==SQB_RECT) {
            dgrect(w, dgfill(e->tint), t->x0, t->y, t->x1, t->y1, 0, 0);
            dgrect(w, dgedge(e->tint), t->x0, t->y, t->x1, t->y1, 0, 1);
            dglines(w, label, &t->text, t->x0 + 6*u, t->y + 1.5f*u, CA_LEFT, CHART_SMALL);
        }
    }

    for (i32 i = 0; i < d->nparts; i++) {
        SeqCol *c = l->cols + i;
        seqdrawdown(w, line, c->x, c->top, c->foot, covers);
    }
    for (i32 i = 0; i < l->nacts; i++) {  // the ones below first
        SeqAct *b = l->acts + i;
        seqdrawbar(w, b, l->cols[b->part].x + (4*(f32)b->level - 4)*u, covers);
    }
    for (i32 i = 0; i < d->nparts; i++) {
        SeqCol *c     = l->cols + i;
        b32     actor = d->parts[i].actor;
        seqdrawhead(w, c, actor, c->created ? c->heady : 0, c->created ? c->headh : l->headh);
        if (!c->gone) {
            seqdrawhead(w, c, actor, l->footy, l->footh);
        } else {
            dgseg(w, dim, c->x - 6*u, c->foot - 6*u, c->x + 6*u, c->foot + 6*u, 1.8f, 0);
            dgseg(w, dim, c->x - 6*u, c->foot + 6*u, c->x + 6*u, c->foot - 6*u, 1.8f, 0);
        }
    }

    for (i32 k = 0; k < d->nevents; k++) {
        SeqEvent *e = d->events + k;
        SeqPlace *t = l->at + k;
        switch (e->kind) {
        case SQ_MSG:
            seqdrawmessage(w, e, t);
            break;
        case SQ_NOTE: {
            u32 yellow = chartcol32(200, 160, 0, 255);
            dgrect(w, dgpaint(CP_RGB, 0.18f, yellow), t->x0, t->y, t->x1, t->y1, 2, 0);
            dgrect(w, dgpaint(CP_HUE, 1, yellow), t->x0, t->y, t->x1, t->y1, 2, 1);
            dglines(w, dgpaint(CP_TEXT), &t->text, (t->x0 + t->x1)/2, t->y + 4*u, CA_CENTER,
                    CHART_SMALL);
        } break;
        case SQ_OPEN:
            if (e->block != SQB_RECT) {
                seqdrawblock(w, e, t, label);
            }
            break;
        case SQ_ELSE: {
            SeqPlace *o = l->at + e->open;
            dgseg(w, line, o->x0, t->y, o->x1, t->y, 1, 1);
            dglines(w, label, &t->text, o->x0 + 6*u, t->y + 2*u, CA_LEFT, CHART_SMALL);
        } break;
        }
    }
}


// The scene

// The font an item's text is in, drawn at scale k. -1 for no text.
static i32 dgfontof(ChartItem *it, f32 k)
{
    b32 num = it->scale < 0.95f*k;  // DG_NUM of it
    return it->kind!=CI_TEXT ? -1 : num ? (i32)DGF_NUM : it->font;
}

// The scale at which a font's texts in a scene drawn at scale k are each
// as wide as its place, or not a unit wider: text is drawn at a size in
// whole pixels, its glyphs as wide as whole pixels too, so it can take
// more than k of its width and must then be smaller yet. 0 when only half
// of k would do, too small to read.
static f32 dgfit(Arena scratch, DgFont *f, i32 font, f32 k, ChartItem *items, iz len)
{
    for (f32 t = k; t > k/2; t *= 0.97f) {
        Arena  a   = scratch;
        DgFont g   = dgfont(&a, f->m, f->u, t);
        b32    fit = 1;
        for (iz i = 0; i<len && fit; i++) {
            Str s = items[i].text;
            fit = dgfontof(items + i, k)!=font ||
                  dgwidth(&g, font, s)<=(dgwidth(f, font, s) + f->u)*k;
        }
        if (fit) {
            return t;
        }
    }
    return 0;
}

// A diagram laid out to be at most width wide, or as wide as it would be
// with room to spare if width is 0, at unit pixels a unit. When it takes
// more memory or more items than it may, why is set and len is 0.
static ChartScene diagramscene(Arena *perm, Arena scratch, Diagram *d, f32 width, f32 unit,
                               ChartMeasure *m)
{
    ChartScene r    = {};
    byte      *save = perm->beg;
    f32        u    = unit>0 && unit<1000 ? unit : 1;
    f32        edge = u;  // room for half an outline around it all
    b32        any  = !(width>0 && width<1e6f);
    if (!fits(&scratch, 2*seqlayoutroom(d) + (2*(iz)d->nevents + 1)*(iz)sizeof(DgBox) +
                        2*DGF_N*128*(iz)sizeof(f32))) {
        r.why = "too large to draw";
        return r;
    }

    // The widest text that lets it fit, by halves; the narrowest, then
    // smaller, if none does
    DgFont f    = dgfont(&scratch, m, u, 1);
    i32    wrap = DG_WRAPMAX;
    f32    k    = 1;
    f32    room = width - 2*edge;
    any = any || seqwidth(scratch, &f, d, wrap)<=room;
    if (!any) {
        f32 w    = seqwidth(scratch, &f, d, DG_WRAPMIN);
        f32 word = f.word;
        if (w > room) {  // long words broken, if that makes much of it larger
            f.word = (f32)DG_WORDMIN*u;
            f32 broken = seqwidth(scratch, &f, d, DG_WRAPMIN);
            b32 much   = dgmax(broken, room) < 0.85f*w;
            f.word = much ? f.word : word;
            w      = much ? broken : w;
        }
        wrap = DG_WRAPMIN;
        k    = w>room ? dgmax(width, 1)/(w + 2*edge) : 1;
        for (i32 hi = DG_WRAPMAX; w<=room && hi-wrap>8;) {
            i32 mid = (wrap + hi)/2;
            if (seqwidth(scratch, &f, d, mid) <= room) {
                wrap = mid;
            } else {
                hi = mid;
            }
        }
    }

    SeqLayout    l      = seqlayout(&scratch, &f, d, (f32)wrap);
    Slice<DgBox> covers = seqcovers(&scratch, &f, d, &l);
    DgDraw       w      = {};
    w.b.perm = perm;
    w.b.m    = m;
    w.b.u    = u;
    w.f      = &f;
    w.k      = k;
    w.x0     = l.x0 - edge;
    w.y0     = l.y0 - edge;
    seqdraw(&w, d, &l, covers);
    if (w.n <= DG_ITEMMAX) {
        w.b.items = chartalloc<ChartItem>(perm, w.n);
    }
    w.b.full = !w.b.items;
    if (w.b.items) {
        w.b.cap = w.n;
        w.n     = 0;
        w.keep  = 1;
        seqdraw(&w, d, &l, covers);
    }
    if (w.b.full) {
        perm->beg = save;
        r.why = "too large to draw";
        return r;
    }
    if (k < 1) {
        f32 fit[DGF_N];
        for (i32 font = 0; font < DGF_N; font++) {
            fit[font] = dgfit(scratch, &f, font, k, w.b.items, w.b.len);
        }
        for (iz i = 0; i < w.b.len; i++) {
            ChartItem *it   = w.b.items + i;
            i32        font = dgfontof(it, k);
            f32        t    = font<0 ? k : fit[font];
            it->scale *= t>0 ? t/k : 1;
            it->text   = t>0 ? it->text : takehead(it->text, 0);
        }
    }
    r.items = w.b.items;
    r.len   = w.b.len;
    r.name  = d->name;
    r.w     = chartf32((l.x1 - l.x0 + 2*edge)*k);
    r.h     = chartf32((l.y1 - l.y0 + 2*edge)*k);
    r.px1   = r.w;
    r.py1   = r.h;
    r.any   = any;
    return r;
}
