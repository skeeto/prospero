// TeX math: parse a formula, lay it out as KaTeX does, in KaTeX's fonts
//
// Three stages: mathparse turns TeX into a tree of nodes, or a short
// reason it isn't drawn; mathlayout sets the tree in boxes by TeX's
// Appendix G, with KaTeX's metrics and choices (src/mathdata.cpp, made by
// tools/katex.py); and the result is a scene of simple items (glyphs,
// rules, stretched glyphs) in ems, cut into segments where an inline
// formula may break. Free of ImGui, md4c, os_* and libm, so the unit
// tests and the fuzzer include it, and nothing static changes.
//
// Every length is in the formula's own em, its "base" em: a style's or a
// size's metrics are scaled into it (KaTeX instead nests font sizes, so
// its scripts mix units; in D and T the two agree).
//
// Each input is bounded before it is used: MATH_TEXMAX bytes of TeX,
// MATH_TOKMAX tokens read (macros expanded), MATH_NODEMAX nodes, and an
// item count estimated at parse (MATH_ITEMMAX), so neither stage runs out
// of its arena after mathparse checks for room up front.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    MATH_TEXMAX    = 8 << 10,  // bytes of TeX
    MATH_TOKMAX    = 40000,    // tokens read, macro expansions included
    MATH_EXPANDMAX = 4000,     // macro expansions
    MATH_NODEMAX   = 20000,
    MATH_NESTMAX   = 64,       // groups, arguments and environments
    MATH_CELLMAX   = 1024,     // an array's cells, rows by its widest row
    MATH_ITEMMAX   = 20000,    // scene items
    MATH_WHYMAX    = 160,      // bytes of a reason
};


// The contract with layout.cpp, mathui.cpp, math_test.cpp, main_fuzz.cpp

// An atom's class, for spacing (TeX's Ord, Op, Bin, ...)
enum : i32 {
    MC_ORD, MC_OP, MC_BIN, MC_REL, MC_OPEN, MC_CLOSE, MC_PUNCT, MC_INNER,
    MC_NONE,  // no class: an explicit space, a group's edges
};

enum : i32 {
    MI_GLYPH,    // cp of font at (x, y), its pen on the baseline, at size
    MI_RULE,     // a filled rectangle: top left (x, y), w by h
    MI_STRETCH,  // a glyph stretched into a rectangle, by mode (MZ_*)
    MI_TEXT,     // cp in the prose font (variant: MT_*), as MI_GLYPH
    MI_LINE,     // a line from (x, y) to (x+w, y+h), thickness size
};

enum : i32 {
    MZ_FULL,  // the glyph's ink scaled to the rectangle
    MZ_VMID,  // drawn at size with its pen at x, its middle row stretched
              // over the rectangle's height (a tall delimiter's extension)
    MZ_HCOL,  // its column at fraction f of its ink, at size, stretched
              // over the rectangle's width (an arrow's shaft); y baseline
};

enum : i32 { MT_REGULAR, MT_BOLD, MT_ITALIC };  // MI_TEXT variants

// Characters no KaTeX font has are measured by the caller (in ems at
// size 1), and drawn in its prose font.
struct MathMeasure {
    f32  (*advance)(void *ctx, i32 cp, i32 variant);
    void *ctx;
};

struct MathItem {
    i32 kind;
    i32 font;     // MF_*, or MT_* for MI_TEXT
    i32 cp;
    i32 mode;     // MZ_*
    f32 x, y;     // y grows down, the formula's baseline at 0
    f32 w, h;
    f32 size;     // a glyph's em, in the formula's ems
    f32 f;        // MZ_HCOL's column
    u32 rgb;      // \color's, as chartrgb gives it, when colored
    b32 colored;
};

// A piece of an inline formula between places it may break: its items,
// where it starts in the scene, its box, and the glue after it, which
// goes away when the line breaks there (brk: it must).
struct MathSeg {
    iz  beg, end;
    f32 x, w, h, d;
    f32 gap;
    b32 brk;
};

struct MathScene {
    MathItem *items;
    iz        len;
    f32       w, h, d;     // the whole box
    MathSeg  *segs;        // one for display math
    iz        nsegs;
    iz        tagbeg;      // \tag's items, at their own origin
    iz        tagend;
    f32       tagw, tagh, tagd;
    Str       why;         // a reason it has no items
};


// Data

#include "mathdata.cpp"

// TeX's font parameters (KaTeX's fontMetrics.ts, from cmsy10 and cmex10
// at text, script and scriptscript sizes), in each size's ems
enum : i32 {
    MP_SLANT, MP_XHEIGHT, MP_QUAD, MP_NUM1, MP_NUM2, MP_NUM3, MP_DENOM1,
    MP_DENOM2, MP_SUP1, MP_SUP2, MP_SUP3, MP_SUB1, MP_SUB2, MP_SUPDROP,
    MP_SUBDROP, MP_DELIM1, MP_DELIM2, MP_AXIS, MP_RULE, MP_BOS1, MP_BOS2,
    MP_BOS3, MP_BOS4, MP_BOS5, MP_N
};

static f32 const mathparams[MP_N][3] = {
    {0.250f, 0.250f, 0.250f},  // slant
    {0.431f, 0.431f, 0.431f},  // xHeight
    {1.000f, 1.171f, 1.472f},  // quad
    {0.677f, 0.732f, 0.925f},  // num1
    {0.394f, 0.384f, 0.387f},  // num2
    {0.444f, 0.471f, 0.504f},  // num3
    {0.686f, 0.752f, 1.025f},  // denom1
    {0.345f, 0.344f, 0.532f},  // denom2
    {0.413f, 0.503f, 0.504f},  // sup1
    {0.363f, 0.431f, 0.404f},  // sup2
    {0.289f, 0.286f, 0.294f},  // sup3
    {0.150f, 0.143f, 0.200f},  // sub1
    {0.247f, 0.286f, 0.400f},  // sub2
    {0.386f, 0.353f, 0.494f},  // supDrop
    {0.050f, 0.071f, 0.100f},  // subDrop
    {2.390f, 1.700f, 1.980f},  // delim1
    {1.010f, 1.157f, 1.420f},  // delim2
    {0.250f, 0.250f, 0.250f},  // axisHeight
    {0.040f, 0.049f, 0.049f},  // defaultRuleThickness
    {0.111f, 0.111f, 0.111f},  // bigOpSpacing1
    {0.166f, 0.166f, 0.166f},  // bigOpSpacing2
    {0.200f, 0.200f, 0.200f},  // bigOpSpacing3
    {0.600f, 0.611f, 0.611f},  // bigOpSpacing4
    {0.100f, 0.143f, 0.143f},  // bigOpSpacing5
};

// Styles: display, text, script, scriptscript, each with a cramped form
enum : i32 { MS_D, MS_DC, MS_T, MS_TC, MS_S, MS_SC, MS_SS, MS_SSC };

static f32 const mathstylemult[]  = {1, 1, 1, 1, .7f, .7f, .5f, .5f};
static i32 const mathstylesup[]   = {4, 5, 4, 5, 6, 7, 6, 7};
static i32 const mathstylesub[]   = {5, 5, 5, 5, 7, 7, 7, 7};
static i32 const mathstylenum[]   = {2, 3, 4, 5, 6, 7, 6, 7};
static i32 const mathstyleden[]   = {3, 3, 5, 5, 7, 7, 7, 7};
static i32 const mathstylecramp[] = {1, 1, 3, 3, 5, 5, 7, 7};

static b32 mathtight(i32 style) { return style >= MS_S; }
static b32 mathcramped(i32 style) { return style & 1; }
static i32 mathsizeidx(i32 style) { return style<MS_S ? 0 : style<MS_SS ? 1 : 2; }

static MathMetric const *mathmetric(i32 font, i32 cp)
{
    iz lo = mathmetricfont[font];
    iz hi = mathmetricfont[font+1];
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        i32 c = mathmetrics[mid].cp;
        if (c == cp) {
            return mathmetrics + mid;
        } else if (c < cp) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

static MathSym const *mathsym(b32 text, Str name)
{
    MathSym const *t = text ? mathsymstext : mathsymsmath;
    iz lo = 0;
    iz hi = text ? countof(mathsymstext) : countof(mathsymsmath);
    while (lo < hi) {
        iz  mid = lo + (hi - lo)/2;
        i32 c   = compare(t[mid].name, name);
        if (!c) {
            return t + mid;
        } else if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

static MathMacro const *mathmacro(Str name)
{
    iz lo = 0;
    iz hi = countof(mathmacros);
    while (lo < hi) {
        iz  mid = lo + (hi - lo)/2;
        i32 c   = compare(mathmacros[mid].name, name);
        if (!c) {
            return mathmacros + mid;
        } else if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

static MathScript const *mathscript(i32 cp)
{
    iz lo = 0;
    iz hi = countof(mathscripts);
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        if (mathscripts[mid].cp == cp) {
            return mathscripts + mid;
        } else if (mathscripts[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}


// The tree

enum : i32 {
    MN_SYM,        // a symbol: cp in a font chosen at layout
    MN_GROUP,      // a list in braces (body)
    MN_SUPSUB,     // body with sup and/or sub
    MN_FRAC,       // body over body2, with delimiters text and text2
    MN_SQRT,       // body, with sub as its index
    MN_OP,         // a big operator: a symbol (cp), or a name (body)
    MN_LEFTRIGHT,  // body between delimiters text and text2
    MN_MIDDLE,     // \middle's delimiter text, in a MN_LEFTRIGHT's body
    MN_DELIM,      // \big and its kin: delimiter text at size num
    MN_ACCENT,     // accent cp over body (cls: MAK_*)
    MN_LINE,       // \overline (flags 0) or \underline (flags 1) body
    MN_BRACE,      // \overbrace (flags 0) or \underbrace (1) of body
    MN_XARROW,     // an extensible arrow (cp) with body above, body2 below
    MN_ARRAY,      // cells
    MN_STYLE,      // body in style
    MN_FONT,       // body in font command font (MFC_*)
    MN_TEXT,       // body in text mode, font MFC_* family, flags MTF_*
    MN_COLOR,      // body in rgb
    MN_SPACE,      // num em (or mu, with flags 1) of space, or a nobreak
    MN_PHANTOM,    // body, its box only: flags 1 \hphantom, 2 \vphantom
    MN_SMASH,      // body without height (flags 1), depth (2), or both (3)
    MN_LAP,        // body of no width, its ink left (num -1), center, right
    MN_MCLASS,     // body as an atom of class cls
    MN_ENCLOSE,    // body in a box, or struck through (flags MEN_*)
    MN_RULE,       // \rule: num wide, num2 high, raised num3
    MN_RAISE,      // body raised num
    MN_CHOICE,     // \mathchoice: body, body2, sup, sub for D, T, S, SS
    MN_CR,         // \\ or \newline
    MN_BREAK,      // \nobreak (flags 0) or \allowbreak (flags 1)
    MN_SIZING,     // body at size num (\tiny to \Huge)
    MN_OVERUNDER,  // \overset/\underset/\stackrel: body over/under body2
};

enum : i32 { MAK_PLAIN, MAK_WIDE, MAK_ARROW, MAK_UNDER };  // accents
enum : i32 { MEN_BOX = 1, MEN_CANCEL = 2, MEN_BCANCEL = 4, MEN_XCANCEL = 6 };
enum : i32 { MTF_BOLD = 1, MTF_ITALIC = 2 };

// Font commands
enum : i32 {
    MFC_NONE, MFC_RM, MFC_IT, MFC_BF, MFC_NORMAL, MFC_BB, MFC_CAL, MFC_FRAK,
    MFC_SCR, MFC_SF, MFC_TT, MFC_BOLDSYM,
};

struct MathNode {
    MathNode  *next;
    MathNode  *body;
    MathNode  *body2;
    MathNode  *sup;
    MathNode  *sub;
    MathNode **cells;   // MN_ARRAY: rows by cols, null for an empty cell
    u8        *align;   // a column's 'l', 'c' or 'r'
    u8        *seps;    // '|' before each column, and after the last
    u8        *hlines;  // \hline before each row, and after the last
    f32       *gaps;    // space after each row, from \\[dimen]
    Str        text;    // the source of a symbol, or a delimiter
    Str        text2;
    f32        num, num2, num3;
    i32        kind;
    i32        cls;
    i32        cp;
    i32        cp2;     // a right delimiter
    i32        group;   // MG_*
    i32        font;    // MFC_*
    i32        style;
    i32        flags;
    i32        rows, cols;
    i32        env;     // MN_ARRAY: MENV_*
    u32        rgb;
    b32        textmode;
    b32        ams;
    b32        limits;  // MN_OP: limits, alwayshandle and opname,
    b32        always;  //   as KaTeX's op and operatorname nodes
    b32        opname;
    b32        noshift; // MN_OP: suppressBaseShift
};

struct MathTree {
    MathNode *root;   // a list
    MathNode *tag;    // \tag's text, or null
    b32       display;
    iz        cost;   // the most items its layout makes
    Str       why;
};

struct MathIn {
    Str s;
    iz  pos;
};

struct MathParser {
    Arena    *perm;
    MathIn    in[MATH_NESTMAX];
    i32       nin;
    iz        ntok;
    iz        nexpand;
    iz        expanded;      // bytes of macro expansions
    iz        nnodes;
    i32       depth;
    i32       leftdepth;     // \left groups open, for \middle
    Str       stop;          // what ends the list being parsed
    b32       textmode;
    b32       display;
    MathNode *tag;
    MathNode  spare;         // handed out once out of room
    Buf       why;
    b32       err;
};

static Str mathclip(Str s, iz n)  // at most n bytes of s
{
    return takehead(s, n<s.len ? n : s.len);
}

// Input quoted in a reason, clean: a character that isn't valid UTF-8,
// or is a control, as U+FFFD; no more than fits within MATH_WHYMAX.
static void mathquote(Buf *b, Str s)
{
    for (iz i = 0; i < s.len;) {
        i32 c = utf8strict(s, &i);
        b32 ok = c>=0x20 && c!=0x7f && !(c>=0x80 && c<0xa0) && !(c>=0xd800 && c<0xe000);
        if (!ok) {
            c = 0xfffd;
        }
        u8  enc[4];
        Str e = {enc, utf8encode(enc, c)};
        if (b->len+e.len > MATH_WHYMAX) {
            return;
        }
        print(b, e);
    }
}

static void matherr(MathParser *p, Str a, Str b = {}, Str c = {})
{
    if (p->err) return;
    p->err = 1;
    print(&p->why, a);
    mathquote(&p->why, b);
    mathquote(&p->why, c);
}

static MathNode *mathnode(MathParser *p, i32 kind)
{
    if (p->nnodes >= MATH_NODEMAX || !fits(p->perm, (iz)sizeof(MathNode)*2)) {
        matherr(p, "too long");
        p->spare = {};
        p->spare.kind = MN_GROUP;
        return &p->spare;
    }
    p->nnodes++;
    MathNode *n = alloc<MathNode>(p->perm);
    n->kind     = kind;
    n->textmode = p->textmode;
    return n;
}


// Tokens and macros

static b32 mathletter(u8 c) { return letter(c) || c=='@'; }

static b32 mathword(Str t)  // a control word, as opposed to a symbol
{
    return t.len>1 && t[0]=='\\' && mathletter(t[1]);
}

// The next token of the input on top, not expanded: a control sequence,
// a run of blanks as " ", or a character. Empty at the end of input.
static Str mathraw(MathParser *p)
{
    for (; p->nin; p->nin--) {
        MathIn *in = p->in + p->nin - 1;
        Str     s  = in->s;
        while (in->pos<s.len && s[in->pos]=='%') {  // a comment
            for (; in->pos<s.len && s[in->pos]!='\n'; in->pos++) {}
            in->pos += in->pos < s.len;
        }
        if (in->pos == s.len) {
            continue;
        }
        if (++p->ntok > MATH_TOKMAX) {
            matherr(p, "too long");
            p->nin = 0;
            return {};
        }
        iz beg = in->pos;
        u8 c   = s[beg];
        if (whitespace(c)) {
            for (; in->pos<s.len && whitespace(s[in->pos]); in->pos++) {}
            return " ";
        } else if (c == '\\') {
            iz i = beg + 1;
            if (i == s.len) {
                in->pos = i;
                return "\\";
            } else if (whitespace(s[i])) {
                // A control space, the whitespace after it skipped,
                // as KaTeX's lexer: "\" before a newline or a tab too
                for (in->pos = i; in->pos<s.len && whitespace(s[in->pos]); in->pos++) {}
                return "\\ ";
            } else if (mathletter(s[i])) {
                for (; i<s.len && mathletter(s[i]); i++) {}
                in->pos = i;
                for (; in->pos<s.len && whitespace(s[in->pos]); in->pos++) {}
                return span(s.data+beg, s.data+i);
            }
            utf8decode(s, &i);
            in->pos = i;
            return span(s.data+beg, s.data+i);
        }
        iz i = beg;
        utf8decode(s, &i);
        in->pos = i;
        return span(s.data+beg, s.data+i);
    }
    return {};
}

// Put text in front of the input: a token put back, or an expansion
static void mathpush(MathParser *p, Str s)
{
    // A finished input underneath can go first
    while (p->nin && p->in[p->nin-1].pos==p->in[p->nin-1].s.len) {
        p->nin--;
    }
    if (p->nin == countof(p->in)) {
        matherr(p, "too deeply nested");
        return;
    }
    p->in[p->nin++] = {s, 0};
}

static void mathunget(MathParser *p, Str t)
{
    if (t.len) mathpush(p, t);
}

// A macro's argument, unexpanded, as TeX text: a group's inside, or one
// token. Control words get a space after, which the lexer drops again.
static Str mathrawarg(MathParser *p, Buf *b)
{
    Str t = mathraw(p);
    for (; t == " "; t = mathraw(p)) {}
    if (!t.len) {
        matherr(p, "missing argument");
        return {};
    }
    iz beg = b->len;
    if (t == "{") {
        i32 level = 1;
        for (;;) {
            t = mathraw(p);
            if (!t.len) {
                matherr(p, "missing }");
                return {};
            }
            level += t == "{";
            level -= t == "}";
            if (!level) break;
            print(b, t);
            if (mathword(t)) putbyte(b, ' ');
        }
    } else if (t == "}") {
        matherr(p, "unexpected }");
        return {};
    } else {
        print(b, t);
        if (mathword(t)) putbyte(b, ' ');
    }
    return {b->data+beg, b->len-beg};
}

// Whether text so far ends in a control word, a backslash and letters
static b32 mathendsword(Buf b)
{
    iz i = b.len;
    for (; i>0 && mathletter(b.data[i-1]); i--) {}
    if (i==b.len || i==0 || b.data[i-1]!='\\') {
        return 0;
    }
    iz k = i - 1;  // the backslash isn't itself escaped
    for (; k>0 && b.data[k-1]=='\\'; k--) {}
    return (i-1-k)%2 == 0;
}

// Put text in front of the input as a macro's expansion
static void mathexpand(MathParser *p, Str body, Str *args, i32 nargs)
{
    if (++p->nexpand > MATH_EXPANDMAX) {
        matherr(p, "too long");
        return;
    }
    iz need = body.len;
    for (iz i = 0; i+1 < body.len; i++) {
        i32 n = body[i]=='#' ? body[i+1]-'1' : -1;
        if (n>=0 && n<nargs) need += args[n].len + 1;  // and a space
    }
    p->expanded += need;
    if (p->expanded>MATH_TEXMAX*32 || !fits(p->perm, need+1)) {
        matherr(p, "too long");
        return;
    }
    Buf b = Buf(p->perm, need+1);
    for (iz i = 0; i < body.len; i++) {
        u8 c = body[i];
        if (c=='#' && i+1<body.len && body[i+1]=='#') {
            putbyte(&b, '#');
            i++;
        } else if (c=='#' && i+1<body.len && body[i+1]>='1' && body[i+1]<='9') {
            i32 n = body[++i] - '1';
            if (n<nargs && args[n].len && mathletter(args[n][0]) && mathendsword(b)) {
                // TeX tokenized the body when it was defined: a control
                // word before #1 ends there (\langle#1 with x)
                putbyte(&b, ' ');
            }
            if (n < nargs) print(&b, args[n]);
        } else {
            putbyte(&b, c);
        }
    }
    mathpush(p, {b.data, b.len});
}

static i32 mathnargs(Str body)
{
    i32 n = 0;
    for (iz i = 0; i+1 < body.len; i++) {
        if (body[i] == '#') {
            u8 c = body[++i];
            if (c>='1' && c<='9' && c-'0'>n) n = c - '0';
        }
    }
    return n;
}

static b32 mathspaceafterdots(Str t)
{
    static Str const after[] = {
        ")", "]", "\\rbrack", "\\}", "\\rbrace", "\\rangle", "\\rceil",
        "\\rfloor", "\\rgroup", "\\rmoustache", "\\right", "\\bigr",
        "\\biggr", "\\Bigr", "\\Biggr", "$", ";", ".", ",",
    };
    for (iz i = 0; i < countof(after); i++) {
        if (after[i] == t) return 1;
    }
    return 0;
}

static Str mathnextraw(MathParser *p)  // the next raw token, put back
{
    Str t = mathraw(p);
    for (; t == " "; t = mathraw(p)) {}
    if (t.len) mathunget(p, t);
    return t;
}

static Str mathnext(MathParser *p);

// The next token, expanded, put back (KaTeX's expandAfterFuture)
static Str mathpeekexpanded(MathParser *p)
{
    Str t = mathnext(p);
    for (; t == " "; t = mathnext(p)) {}
    if (t.len) mathunget(p, t);
    return t;
}

// \dots looks ahead, as amsmath's does (KaTeX's dotsByToken)
static Str mathdots(MathParser *p)
{
    static Str const b[] = {
        "+", "=", "<", ">", "-", "*", ":", "\\DOTSB", "\\coprod", "\\bigvee",
        "\\bigwedge", "\\biguplus", "\\bigcap", "\\bigcup", "\\prod",
        "\\sum", "\\bigotimes", "\\bigoplus", "\\bigodot", "\\bigsqcup",
        "\\And", "\\longrightarrow", "\\Longrightarrow", "\\longleftarrow",
        "\\Longleftarrow", "\\longleftrightarrow", "\\Longleftrightarrow",
        "\\mapsto", "\\longmapsto", "\\hookrightarrow", "\\doteq",
        "\\mathbin", "\\mathrel", "\\relbar", "\\Relbar", "\\xrightarrow",
        "\\xleftarrow",
    };
    static Str const i[] = {
        "\\DOTSI", "\\int", "\\oint", "\\iint", "\\iiint", "\\iiiint",
        "\\idotsint",
    };
    Str t = mathpeekexpanded(p);
    if (t == ",") return "\\dotsc";
    if (t == "\\DOTSX") return "\\dotsx";
    for (iz k = 0; k < countof(b); k++) {
        if (b[k] == t) return "\\dotsb";
    }
    for (iz k = 0; k < countof(i); k++) {
        if (i[k] == t) return "\\dotsi";
    }
    if (startswith(t, "\\not")) return "\\dotsb";
    MathSym const *s = mathsym(0, t);
    if (s && (s->group==MG_BIN || s->group==MG_REL)) return "\\dotsb";
    return "\\dotso";
}

// The next token with macros expanded
static Str mathnext(MathParser *p)
{
    for (;;) {
        if (p->err) return {};
        Str t = mathraw(p);
        if (!t.len || t==" " || (t.len==1 && t!="~")) {
            return t;
        }
        if (t == "\\relax") {
            continue;
        } else if (t == "\\@ifstar") {
            Buf b    = Buf(p->perm, 64);
            Str yes  = mathrawarg(p, &b);
            Str no   = mathrawarg(p, &b);
            Str star = mathnextraw(p);
            if (star == "*") {
                mathraw(p);
                mathexpand(p, yes, 0, 0);
            } else {
                mathexpand(p, no, 0, 0);
            }
            continue;
        } else if (t=="\\html@mathml" || t=="\\TextOrMath") {
            Buf b = Buf(p->perm, 64);
            Str x = mathrawarg(p, &b);
            Str y = mathrawarg(p, &b);
            b32 first = t=="\\html@mathml" || p->textmode;
            mathexpand(p, first ? x : y, 0, 0);
            continue;
        } else if (t == "\\dots") {
            mathexpand(p, mathdots(p), 0, 0);
            continue;
        } else if (t=="\\dotso" || t=="\\dotsc" || t=="\\cdots") {
            Str n = mathnextraw(p);
            b32 sp = mathspaceafterdots(n) && (t!="\\dotsc" || n!=",");
            Str e = t=="\\cdots" ? (sp ? Str("\\@cdots\\,") : "\\@cdots")
                                 : (sp ? Str("\\ldots\\,") : "\\ldots");
            mathexpand(p, e, 0, 0);
            continue;
        } else if (t == "\\operatorname") {
            mathexpand(p, "\\@ifstar\\operatornamewithlimits\\operatorname@", 0, 0);
            continue;
        }
        MathMacro const *m = mathmacro(t);
        if (m) {
            i32 n = mathnargs(m->body);
            Str args[9];
            Buf b = Buf(p->perm, 64);
            for (i32 i = 0; i < n; i++) {
                args[i] = mathrawarg(p, &b);
            }
            mathexpand(p, m->body, args, n);
            continue;
        }
        return t;
    }
}


// Commands

enum : i32 {
    MFN_FRAC, MFN_INFIX, MFN_SQRT, MFN_SYMOP, MFN_TEXTOP, MFN_MATHOP,
    MFN_OPNAME, MFN_LEFT, MFN_RIGHT, MFN_MIDDLE, MFN_BIG, MFN_ACCENT,
    MFN_TEXTACCENT, MFN_LINE, MFN_BRACE, MFN_OVERSET, MFN_XARROW, MFN_FONT,
    MFN_OLDFONT, MFN_TEXT, MFN_COLOR, MFN_TEXTCOLOR, MFN_STYLE, MFN_SIZING,
    MFN_KERN, MFN_BREAK, MFN_PHANTOM, MFN_SMASH, MFN_LAP, MFN_MCLASS,
    MFN_ENCLOSE, MFN_FBOX, MFN_RULE, MFN_RAISEBOX, MFN_CHOICE, MFN_TAG,
    MFN_IGNORE, MFN_IGNOREARG, MFN_CR, MFN_BEGIN, MFN_END, MFN_CHAR,
    MFN_HLINE, MFN_UNSUPPORTED, MFN_LIMITS,
};

struct MathFunc {
    Str name;
    i32 id;
    i32 arg;
};

// Accent kinds for MFN_ACCENT's arg, past the symbol table's own
enum : i32 { MA_SYM, MA_WIDEHAT, MA_WIDETILDE, MA_OVERARROW };

// genfrac's choices for MFN_FRAC: style, bar, delimiters
enum : i32 {
    MFR_FRAC, MFR_DFRAC, MFR_TFRAC, MFR_CFRAC, MFR_BINOM, MFR_DBINOM,
    MFR_TBINOM, MFR_OVER, MFR_CHOOSE, MFR_ATOP, MFR_BRACE, MFR_BRACK,
};

static MathFunc const mathfuncs[] = {
    {"\\frac",    MFN_FRAC, MFR_FRAC},  {"\\dfrac",  MFN_FRAC, MFR_DFRAC},
    {"\\tfrac",   MFN_FRAC, MFR_TFRAC}, {"\\cfrac",  MFN_FRAC, MFR_CFRAC},
    {"\\binom",   MFN_FRAC, MFR_BINOM}, {"\\dbinom", MFN_FRAC, MFR_DBINOM},
    {"\\tbinom",  MFN_FRAC, MFR_TBINOM},
    {"\\over",    MFN_INFIX, MFR_OVER}, {"\\choose", MFN_INFIX, MFR_CHOOSE},
    {"\\atop",    MFN_INFIX, MFR_ATOP}, {"\\brace",  MFN_INFIX, MFR_BRACE},
    {"\\brack",   MFN_INFIX, MFR_BRACK},
    {"\\sqrt",    MFN_SQRT, 0},

    // Big operators: with limits in display style (arg 1), or not
    {"\\coprod", MFN_SYMOP, 1}, {"\\bigvee", MFN_SYMOP, 1},
    {"\\bigwedge", MFN_SYMOP, 1}, {"\\biguplus", MFN_SYMOP, 1},
    {"\\bigcap", MFN_SYMOP, 1}, {"\\bigcup", MFN_SYMOP, 1},
    {"\\intop", MFN_SYMOP, 1}, {"\\prod", MFN_SYMOP, 1},
    {"\\sum", MFN_SYMOP, 1}, {"\\bigotimes", MFN_SYMOP, 1},
    {"\\bigoplus", MFN_SYMOP, 1}, {"\\bigodot", MFN_SYMOP, 1},
    {"\\bigsqcup", MFN_SYMOP, 1}, {"\\smallint", MFN_SYMOP, 1},
    {"\u220f", MFN_SYMOP, 1}, {"\u2210", MFN_SYMOP, 1},
    {"\u2211", MFN_SYMOP, 1}, {"\u22c0", MFN_SYMOP, 1},
    {"\u22c1", MFN_SYMOP, 1}, {"\u22c2", MFN_SYMOP, 1},
    {"\u22c3", MFN_SYMOP, 1}, {"\u2a00", MFN_SYMOP, 1},
    {"\u2a01", MFN_SYMOP, 1}, {"\u2a02", MFN_SYMOP, 1},
    {"\u2a04", MFN_SYMOP, 1}, {"\u2a06", MFN_SYMOP, 1},
    {"\\int", MFN_SYMOP, 0}, {"\\iint", MFN_SYMOP, 0},
    {"\\iiint", MFN_SYMOP, 0}, {"\\oint", MFN_SYMOP, 0},
    {"\u222b", MFN_SYMOP, 0}, {"\u222c", MFN_SYMOP, 0},
    {"\u222d", MFN_SYMOP, 0}, {"\u222e", MFN_SYMOP, 0},
    {"\\arcsin", MFN_TEXTOP, 0}, {"\\arccos", MFN_TEXTOP, 0},
    {"\\arctan", MFN_TEXTOP, 0}, {"\\arctg", MFN_TEXTOP, 0},
    {"\\arcctg", MFN_TEXTOP, 0}, {"\\arg", MFN_TEXTOP, 0},
    {"\\ch", MFN_TEXTOP, 0}, {"\\cos", MFN_TEXTOP, 0},
    {"\\cosec", MFN_TEXTOP, 0}, {"\\cosh", MFN_TEXTOP, 0},
    {"\\cot", MFN_TEXTOP, 0}, {"\\cotg", MFN_TEXTOP, 0},
    {"\\coth", MFN_TEXTOP, 0}, {"\\csc", MFN_TEXTOP, 0},
    {"\\ctg", MFN_TEXTOP, 0}, {"\\cth", MFN_TEXTOP, 0},
    {"\\deg", MFN_TEXTOP, 0}, {"\\dim", MFN_TEXTOP, 0},
    {"\\exp", MFN_TEXTOP, 0}, {"\\hom", MFN_TEXTOP, 0},
    {"\\ker", MFN_TEXTOP, 0}, {"\\lg", MFN_TEXTOP, 0},
    {"\\ln", MFN_TEXTOP, 0}, {"\\log", MFN_TEXTOP, 0},
    {"\\sec", MFN_TEXTOP, 0}, {"\\sin", MFN_TEXTOP, 0},
    {"\\sinh", MFN_TEXTOP, 0}, {"\\sh", MFN_TEXTOP, 0},
    {"\\tan", MFN_TEXTOP, 0}, {"\\tanh", MFN_TEXTOP, 0},
    {"\\tg", MFN_TEXTOP, 0}, {"\\th", MFN_TEXTOP, 0},
    {"\\det", MFN_TEXTOP, 1}, {"\\gcd", MFN_TEXTOP, 1},
    {"\\inf", MFN_TEXTOP, 1}, {"\\lim", MFN_TEXTOP, 1},
    {"\\max", MFN_TEXTOP, 1}, {"\\min", MFN_TEXTOP, 1},
    {"\\Pr", MFN_TEXTOP, 1}, {"\\sup", MFN_TEXTOP, 1},
    {"\\mathop", MFN_MATHOP, 0},
    {"\\operatorname@", MFN_OPNAME, 0},
    {"\\operatornamewithlimits", MFN_OPNAME, 1},
    {"\\limits", MFN_LIMITS, 1}, {"\\nolimits", MFN_LIMITS, 0},

    {"\\left", MFN_LEFT, 0}, {"\\right", MFN_RIGHT, 0},
    {"\\middle", MFN_MIDDLE, 0},
    // \big and its kin: the size (1 to 4) and the class, times 8
    {"\\bigl",  MFN_BIG, 1+8*MC_OPEN},  {"\\Bigl",  MFN_BIG, 2+8*MC_OPEN},
    {"\\biggl", MFN_BIG, 3+8*MC_OPEN},  {"\\Biggl", MFN_BIG, 4+8*MC_OPEN},
    {"\\bigr",  MFN_BIG, 1+8*MC_CLOSE}, {"\\Bigr",  MFN_BIG, 2+8*MC_CLOSE},
    {"\\biggr", MFN_BIG, 3+8*MC_CLOSE}, {"\\Biggr", MFN_BIG, 4+8*MC_CLOSE},
    {"\\bigm",  MFN_BIG, 1+8*MC_REL},   {"\\Bigm",  MFN_BIG, 2+8*MC_REL},
    {"\\biggm", MFN_BIG, 3+8*MC_REL},   {"\\Biggm", MFN_BIG, 4+8*MC_REL},
    {"\\big",   MFN_BIG, 1+8*MC_ORD},   {"\\Big",   MFN_BIG, 2+8*MC_ORD},
    {"\\bigg",  MFN_BIG, 3+8*MC_ORD},   {"\\Bigg",  MFN_BIG, 4+8*MC_ORD},

    {"\\widehat",   MFN_ACCENT, MA_WIDEHAT},
    {"\\widetilde", MFN_ACCENT, MA_WIDETILDE},
    {"\\widecheck", MFN_ACCENT, MA_WIDEHAT},
    {"\\overrightarrow",      MFN_ACCENT, MA_OVERARROW + 4*0x2192},
    {"\\overleftarrow",       MFN_ACCENT, MA_OVERARROW + 4*0x2190},
    {"\\overleftrightarrow",  MFN_ACCENT, MA_OVERARROW + 4*0x2194},
    {"\\Overrightarrow",      MFN_ACCENT, MA_OVERARROW + 4*0x21d2},
    {"\\underrightarrow",     MFN_LINE, 2 + 4*0x2192},
    {"\\underleftarrow",      MFN_LINE, 2 + 4*0x2190},
    {"\\underleftrightarrow", MFN_LINE, 2 + 4*0x2194},
    {"\\'", MFN_TEXTACCENT, 0x2ca}, {"\\`", MFN_TEXTACCENT, 0x2cb},
    {"\\^", MFN_TEXTACCENT, 0x2c6}, {"\\~", MFN_TEXTACCENT, 0x2dc},
    {"\\=", MFN_TEXTACCENT, 0x2c9}, {"\\u", MFN_TEXTACCENT, 0x2d8},
    {"\\.", MFN_TEXTACCENT, 0x2d9}, {"\\\"", MFN_TEXTACCENT, 0xa8},
    {"\\r", MFN_TEXTACCENT, 0x2da}, {"\\H", MFN_TEXTACCENT, 0x2dd},
    {"\\v", MFN_TEXTACCENT, 0x2c7},
    {"\\overline", MFN_LINE, 0}, {"\\underline", MFN_LINE, 1},
    {"\\overbrace", MFN_BRACE, 0}, {"\\underbrace", MFN_BRACE, 1},
    {"\\overset", MFN_OVERSET, 0}, {"\\underset", MFN_OVERSET, 1},
    {"\\stackrel", MFN_OVERSET, 2},
    {"\\xrightarrow", MFN_XARROW, 0x2192},
    {"\\xleftarrow", MFN_XARROW, 0x2190},
    {"\\xRightarrow", MFN_XARROW, 0x21d2},
    {"\\xLeftarrow", MFN_XARROW, 0x21d0},
    {"\\xleftrightarrow", MFN_XARROW, 0x2194},
    {"\\xLeftrightarrow", MFN_XARROW, 0x21d4},
    {"\\xlongequal", MFN_XARROW, '='},
    {"\\xmapsto", MFN_XARROW, 0x21a6},

    {"\\mathrm", MFN_FONT, MFC_RM}, {"\\mathit", MFN_FONT, MFC_IT},
    {"\\mathbf", MFN_FONT, MFC_BF}, {"\\mathnormal", MFN_FONT, MFC_NORMAL},
    {"\\mathbb", MFN_FONT, MFC_BB}, {"\\mathcal", MFN_FONT, MFC_CAL},
    {"\\mathfrak", MFN_FONT, MFC_FRAK}, {"\\mathscr", MFN_FONT, MFC_SCR},
    {"\\mathsf", MFN_FONT, MFC_SF}, {"\\mathtt", MFN_FONT, MFC_TT},
    {"\\boldsymbol", MFN_FONT, MFC_BOLDSYM}, {"\\bm", MFN_FONT, MFC_BOLDSYM},
    {"\\pmb", MFN_FONT, MFC_BOLDSYM}, {"\\Bbb", MFN_FONT, MFC_BB},
    {"\\bold", MFN_FONT, MFC_BF}, {"\\frak", MFN_FONT, MFC_FRAK},
    {"\\rm", MFN_OLDFONT, MFC_RM}, {"\\sf", MFN_OLDFONT, MFC_SF},
    {"\\tt", MFN_OLDFONT, MFC_TT}, {"\\bf", MFN_OLDFONT, MFC_BF},
    {"\\it", MFN_OLDFONT, MFC_IT}, {"\\cal", MFN_OLDFONT, MFC_CAL},
    // Text: the family (a font command) and MTF_* flags, times 16
    {"\\text", MFN_TEXT, MFC_RM}, {"\\textrm", MFN_TEXT, MFC_RM},
    {"\\textnormal", MFN_TEXT, MFC_RM}, {"\\textup", MFN_TEXT, MFC_RM},
    {"\\textmd", MFN_TEXT, MFC_RM}, {"\\mbox", MFN_TEXT, MFC_RM},
    {"\\hbox", MFN_TEXT, MFC_RM}, {"\\textsf", MFN_TEXT, MFC_SF},
    {"\\texttt", MFN_TEXT, MFC_TT},
    {"\\textbf", MFN_TEXT, MFC_RM + 16*MTF_BOLD},
    {"\\textit", MFN_TEXT, MFC_RM + 16*MTF_ITALIC},
    {"\\emph", MFN_TEXT, MFC_RM + 16*MTF_ITALIC},
    {"\\color", MFN_COLOR, 0}, {"\\textcolor", MFN_TEXTCOLOR, 0},
    {"\\displaystyle", MFN_STYLE, MS_D}, {"\\textstyle", MFN_STYLE, MS_T},
    {"\\scriptstyle", MFN_STYLE, MS_S},
    {"\\scriptscriptstyle", MFN_STYLE, MS_SS},
    {"\\tiny", MFN_SIZING, 0}, {"\\sixptsize", MFN_SIZING, 1},
    {"\\scriptsize", MFN_SIZING, 2}, {"\\footnotesize", MFN_SIZING, 3},
    {"\\small", MFN_SIZING, 4}, {"\\normalsize", MFN_SIZING, 5},
    {"\\large", MFN_SIZING, 6}, {"\\Large", MFN_SIZING, 7},
    {"\\LARGE", MFN_SIZING, 8}, {"\\huge", MFN_SIZING, 9},
    {"\\Huge", MFN_SIZING, 10},

    // Spaces: mu (1) or not, and whether glue (2) may stretch
    {"\\kern", MFN_KERN, 0}, {"\\hskip", MFN_KERN, 0},
    {"\\mkern", MFN_KERN, 1}, {"\\mskip", MFN_KERN, 1},
    {"\\nobreak", MFN_BREAK, 0}, {"\\allowbreak", MFN_BREAK, 1},
    {"\\phantom", MFN_PHANTOM, 0}, {"\\hphantom", MFN_PHANTOM, 1},
    {"\\vphantom", MFN_PHANTOM, 2},
    {"\\smash", MFN_SMASH, 0},
    {"\\mathllap", MFN_LAP, -1}, {"\\mathclap", MFN_LAP, 0},
    {"\\mathrlap", MFN_LAP, 1},
    {"\\mathord", MFN_MCLASS, MC_ORD}, {"\\mathbin", MFN_MCLASS, MC_BIN},
    {"\\mathrel", MFN_MCLASS, MC_REL}, {"\\mathopen", MFN_MCLASS, MC_OPEN},
    {"\\mathclose", MFN_MCLASS, MC_CLOSE},
    {"\\mathpunct", MFN_MCLASS, MC_PUNCT},
    {"\\mathinner", MFN_MCLASS, MC_INNER},
    {"\\cancel", MFN_ENCLOSE, MEN_CANCEL},
    {"\\bcancel", MFN_ENCLOSE, MEN_BCANCEL},
    {"\\xcancel", MFN_ENCLOSE, MEN_XCANCEL},
    {"\\fbox", MFN_FBOX, 0},
    {"\\rule", MFN_RULE, 0}, {"\\raisebox", MFN_RAISEBOX, 0},
    {"\\mathchoice", MFN_CHOICE, 0},
    {"\\tag@literal", MFN_TAG, 0},
    {"\\nonumber", MFN_IGNORE, 0}, {"\\notag", MFN_IGNORE, 0},
    {"\\displaylimits", MFN_IGNORE, 0}, {"\\label", MFN_IGNOREARG, 0},
    {"\\\\", MFN_CR, 0}, {"\\cr", MFN_CR, 0},
    {"\\begin", MFN_BEGIN, 0}, {"\\end", MFN_END, 0},
    {"\\char", MFN_CHAR, 0},
    {"\\hline", MFN_HLINE, 0}, {"\\hdashline", MFN_HLINE, 0},

    {"\\newcommand", MFN_UNSUPPORTED, 0},
    {"\\renewcommand", MFN_UNSUPPORTED, 0},
    {"\\providecommand", MFN_UNSUPPORTED, 0},
    {"\\def", MFN_UNSUPPORTED, 0}, {"\\gdef", MFN_UNSUPPORTED, 0},
    {"\\edef", MFN_UNSUPPORTED, 0}, {"\\let", MFN_UNSUPPORTED, 0},
    {"\\href", MFN_UNSUPPORTED, 0}, {"\\url", MFN_UNSUPPORTED, 0},
    {"\\includegraphics", MFN_UNSUPPORTED, 0},
    {"\\ce", MFN_UNSUPPORTED, 0}, {"\\pu", MFN_UNSUPPORTED, 0},
    {"\\verb", MFN_UNSUPPORTED, 0},
};

static MathFunc const *mathfunc(Str name)
{
    for (iz i = 0; i < countof(mathfuncs); i++) {
        if (mathfuncs[i].name == name) {
            return mathfuncs + i;
        }
    }
    return 0;
}

// A delimiter's code point, 0 for ".", or -1 if it isn't one
static i32 mathdelimcp(Str t)
{
    static Str const ok[] = {
        "(", ")", "[", "]", "\\{", "\\}", "\\lparen", "\\rparen",
        "\\lbrack", "\\rbrack", "\\lbrace", "\\rbrace", "\\lfloor",
        "\\rfloor", "\u230a", "\u230b", "\\lceil", "\\rceil", "\u2308",
        "\u2309", "\\langle", "\u27e8", "\\rangle", "\u27e9", "\\lvert",
        "\\rvert", "\\lVert", "\\rVert", "\\lgroup", "\\rgroup", "\u27ee",
        "\u27ef", "\\lmoustache", "\\rmoustache", "\u23b0", "\u23b1", "/",
        "\\backslash", "\\vert", "\\Vert", "\\uparrow", "\\Uparrow",
        "\\downarrow", "\\Downarrow", "\\updownarrow", "\\Updownarrow",
        "\u2191", "\u2193", "\u2195", "\u21d1", "\u21d3", "\u21d5",
        "\u2223", "\u2225", "\\lt", "\\gt",
    };
    if (t == ".") return 0;
    if (t=="<" || t=="\\lt") return 0x27e8;
    if (t==">" || t=="\\gt") return 0x27e9;
    if (t == "|") return 0x2223;
    if (t == "\\|") return 0x2225;
    for (iz i = 0; i < countof(ok); i++) {
        if (ok[i] == t) {
            MathSym const *s = mathsym(0, t);
            return s ? s->cp : -1;
        }
    }
    return -1;
}


// The parser, after KaTeX's Parser.ts

enum : i32 { MU_EM, MU_EX, MU_MU, MU_PT };  // a length's unit

static MathNode *mathexpr(MathParser *p, Str stop);
static MathNode *mathbase(MathParser *p);
static MathNode *mathenv(MathParser *p);

// The next token, spaces skipped in math mode, consumed or put back
static Str mathtake(MathParser *p)
{
    Str t = mathnext(p);
    if (!p->textmode) {
        for (; t == " "; t = mathnext(p)) {}
    }
    return t;
}

static Str mathpeek(MathParser *p)
{
    Str t = mathtake(p);
    mathunget(p, t);
    return t;
}

static MathNode *mathwrap(MathParser *p, MathNode *body)
{
    MathNode *g = mathnode(p, MN_GROUP);
    g->body = body;
    return g;
}

// A mandatory argument: a group in braces, or one symbol or command
static MathNode *mathgroup(MathParser *p)
{
    Str t = mathpeek(p);
    if (!t.len || t=="}" || t=="&" || t=="\\\\" || t=="\\end" || t=="\\right") {
        matherr(p, "missing argument");
        return 0;
    }
    if (t == "{") {
        mathtake(p);
        if (++p->depth > MATH_NESTMAX) {
            matherr(p, "too deeply nested");
            return 0;
        }
        MathNode *body = mathexpr(p, {});
        if (!p->err && mathtake(p) != "}") {
            matherr(p, "missing }");
        }
        p->depth--;
        return mathwrap(p, body);
    }
    return mathbase(p);
}

static MathNode *mathtextgroup(MathParser *p)
{
    b32 saved   = p->textmode;
    p->textmode = 1;
    MathNode *n = mathgroup(p);
    p->textmode = saved;
    return n;
}

// An optional argument in brackets, or null
static MathNode *mathopt(MathParser *p)
{
    if (mathpeek(p) != "[") {
        return 0;
    }
    mathtake(p);
    if (++p->depth > MATH_NESTMAX) {
        matherr(p, "too deeply nested");
        return 0;
    }
    MathNode *body = mathexpr(p, "]");
    if (!p->err && mathtake(p) != "]") {
        matherr(p, "missing ]");
    }
    p->depth--;
    return mathwrap(p, body);
}

// An argument as raw text: a color, a length, an environment's name
static Str mathstrarg(MathParser *p)
{
    Str t = mathpeek(p);
    if (t != "{") {
        // One token, as TeX takes it
        mathtake(p);
        return t;
    }
    Buf b = Buf(p->perm, 32);
    // The brace was put back as an input of its own: read through it
    return trim(mathrawarg(p, &b));
}

static Str mathoptstr(MathParser *p)  // [text], or null
{
    if (mathpeek(p) != "[") {
        return {};
    }
    mathtake(p);
    Buf b = Buf(p->perm, 32);
    for (Str t = mathraw(p); t != "]"; t = mathraw(p)) {
        if (!t.len) {
            matherr(p, "missing ]");
            return {};
        }
        print(&b, t);
    }
    return trim(Str{b.data, b.len});
}

struct MathLen {
    f32 val;
    i32 unit;
    b32 ok;
};

// A length such as "-.5em", "3 mu" or "2pt", as KaTeX's sizes allow
static MathLen mathparselen(Str s)
{
    MathLen r = {};
    s = trim(s);
    f32 sign = 1;
    for (; s.len && (s[0]=='-' || s[0]=='+' || s[0]==' '); s = cuthead(s, 1)) {
        sign *= s[0]=='-' ? -1.f : 1.f;
    }
    iz i = 0;
    f64 v = 0, scale = 1;
    b32 any = 0, frac = 0;
    for (; i < s.len; i++) {
        u8 c = s[i];
        if (digit(c)) {
            any = 1;
            if (frac) {
                v += (c - '0')*scale;
                scale /= 10;
            } else {
                v = v*10 + (c - '0');
            }
            if (v > 1e6) return r;
        } else if ((c=='.' || c==',') && !frac) {
            frac  = 1;
            scale = .1;
        } else {
            break;
        }
    }
    Str unit = trim(cuthead(s, i));
    if (!any) return r;
    static struct { Str name; f32 pt; } const units[] = {
        {"pt", 1}, {"mm", 7227/2540.f}, {"cm", 7227/254.f}, {"in", 72.27f},
        {"bp", 803/800.f}, {"pc", 12}, {"dd", 1238/1157.f},
        {"cc", 14856/1157.f}, {"nd", 685/642.f}, {"nc", 1370/107.f},
        {"sp", 1/65536.f}, {"px", 803/800.f},
    };
    r.val = sign * (f32)v;
    if (unit == "em") {
        r.unit = MU_EM;
    } else if (unit == "ex") {
        r.unit = MU_EX;
    } else if (unit == "mu") {
        r.unit = MU_MU;
    } else {
        r.unit = MU_PT;
        b32 found = 0;
        for (iz k = 0; k < countof(units); k++) {
            if (units[k].name == unit) {
                r.val *= units[k].pt;
                found = 1;
            }
        }
        if (!found) return r;
    }
    r.ok = 1;
    return r;
}

// A length after \kern and its kin: braced, or read up to its unit
static MathLen mathlen(MathParser *p)
{
    Str t = mathpeek(p);
    Str s = {};
    if (t == "{") {
        s = mathstrarg(p);
    } else {
        Buf b = Buf(p->perm, 32);
        i32 letters = 0;
        for (;;) {
            t = mathnext(p);
            if (t.len!=1 || (letter(t[0]) ? ++letters>2
                             : letters || !(digit(t[0]) || t=="." || t==","
                                            || t=="-" || t=="+" || t==" "))) {
                mathunget(p, t);
                break;
            }
            print(&b, t);
            if (letters == 2) break;
        }
        s = {b.data, b.len};
    }
    MathLen r = mathparselen(s);
    if (!r.ok) {
        matherr(p, "bad length: ", mathclip(s, 40));
    }
    return r;
}

static MathNode *mathsymnode(MathParser *p, Str t)
{
    MathSym const *s = mathsym(p->textmode, t);
    if (!s && p->textmode) {
        s = mathsym(0, t);  // a math symbol in text: as math
    }
    if (!s && t.len && t[0]>=0x80) {
        iz i = 0;
        MathNode *n = mathnode(p, MN_SYM);
        n->text     = t;
        n->group    = MG_TEXTORD;
        n->cp       = utf8decode(t, &i);
        n->textmode = 1;
        return n;
    }
    if (!s) {
        if (!t.len) {
            matherr(p, "missing argument");  // the input ended
        } else if (t[0] == '\\') {
            matherr(p, "unknown command ", mathclip(t, 40));
        } else {
            matherr(p, "unexpected ", t);
        }
        return 0;
    }
    MathNode *n = mathnode(p, MN_SYM);
    n->text  = t;
    n->group = s->group;
    n->ams   = s->ams;
    n->cp    = s->cp;
    if (s->group==MG_ACCENT) {
        // An accent alone, as a character
        n->group = MG_TEXTORD;
    }
    if (!mathsym(p->textmode, t)) {
        n->textmode = 0;
    }
    return n;
}

static MathNode *mathfuncnode(MathParser *p, MathFunc const *f, Str t);

// A symbol, a group in braces, or a command with its arguments
static MathNode *mathbase(MathParser *p)
{
    if (++p->depth > MATH_NESTMAX) {
        matherr(p, "too deeply nested");
        return 0;
    }
    MathNode *r = 0;
    Str t = mathpeek(p);
    if (t == "{") {
        r = mathgroup(p);
    } else if (t=="^" || t=="_" || (t=="'" && !p->textmode)) {
        r = 0;  // a script with no base
    } else if (t == "$") {
        if (!p->textmode) {
            matherr(p, "unexpected $");
        } else {
            // Math inside text
            mathtake(p);
            p->textmode = 0;
            MathNode *body = mathexpr(p, "$");
            if (!p->err && mathtake(p) != "$") {
                matherr(p, "missing $");
            }
            p->textmode = 1;
            r = mathnode(p, MN_STYLE);
            r->style    = MS_T;
            r->body     = body;
            r->textmode = 0;
        }
    } else {
        mathtake(p);
        MathFunc const *f = mathfunc(t);
        MathSym  const *s = mathsym(0, t);
        if (f) {
            r = mathfuncnode(p, f, t);
        } else if (s && s->group==MG_ACCENT && t[0]=='\\' && !p->textmode) {
            r = mathnode(p, MN_ACCENT);
            r->cls  = MAK_PLAIN;
            r->cp   = s->cp;
            r->text = t;
            r->body = mathgroup(p);
        } else {
            r = mathsymnode(p, t);
        }
    }
    p->depth--;
    return r;
}

static MathNode *mathscriptarg(MathParser *p)
{
    Str t = mathpeek(p);
    if (!t.len || t=="}" || t=="&" || t=="^" || t=="_") {
        matherr(p, "missing script after ^ or _");
        return 0;
    }
    return mathgroup(p);
}

// A base with its scripts
static MathNode *mathatom(MathParser *p)
{
    MathNode *base = mathbase(p);
    if (p->textmode || p->err) {
        return base;
    }
    MathNode *sup = 0;
    MathNode *sub = 0;
    for (;;) {
        Str t = mathpeek(p);
        if (p->err) return 0;
        MathScript const *u = 0;
        if (t.len > 1) {
            iz i = 0;
            u = mathscript(utf8decode(t, &i));
        }
        if (t=="\\limits" || t=="\\nolimits") {
            mathtake(p);
            if (!base || base->kind!=MN_OP) {
                matherr(p, t, " must follow an operator");
                return 0;
            }
            base->limits = t == "\\limits";
            base->always = 1;
        } else if (t == "^") {
            mathtake(p);
            if (sup) {
                matherr(p, "double superscript");
                return 0;
            }
            sup = mathscriptarg(p);
        } else if (t == "_") {
            mathtake(p);
            if (sub) {
                matherr(p, "double subscript");
                return 0;
            }
            sub = mathscriptarg(p);
        } else if (t == "'") {
            if (sup) {
                matherr(p, "double superscript");
                return 0;
            }
            MathNode  *head = 0;
            MathNode **tail = &head;
            for (; mathpeek(p) == "'"; mathtake(p)) {
                *tail = mathsymnode(p, "\\prime");
                if (p->err) return 0;
                tail = &(*tail)->next;
            }
            if (mathpeek(p) == "^") {
                mathtake(p);
                *tail = mathscriptarg(p);
            }
            sup = mathwrap(p, head);
        } else if (u) {
            // A run of Unicode scripts of one kind, as one group
            b32 issub = u->sub;
            Buf b = Buf(p->perm, 64);
            putbyte(&b, '{');
            for (;;) {
                Str n = mathpeek(p);
                iz i = 0;
                MathScript const *v = n.len>1 ? mathscript(utf8decode(n, &i)) : 0;
                if (!v || v->sub!=issub) break;
                mathtake(p);
                u8 tmp[4];
                print(&b, {tmp, utf8encode(tmp, v->base)});
            }
            putbyte(&b, '}');
            if (issub ? !!sub : !!sup) {
                matherr(p, issub ? Str("double subscript") : "double superscript");
                return 0;
            }
            mathpush(p, {b.data, b.len});
            MathNode *g = mathgroup(p);
            if (issub) {
                sub = g;
            } else {
                sup = g;
            }
        } else {
            break;
        }
        if (p->err) return 0;
    }
    if (!sup && !sub) {
        return base;
    }
    MathNode *n = mathnode(p, MN_SUPSUB);
    n->body = base;
    n->sup  = sup;
    n->sub  = sub;
    return n;
}

static b32 mathend(Str t, Str stop)
{
    return !t.len || t=="}" || t=="\\end" || t=="\\right" || t=="&"
        || (stop.len && t==stop) || (stop=="\\\\" && t=="\\cr");
}

// A list of atoms, up to a closing token (left in the input)
static MathNode *mathexpr(MathParser *p, Str stop)
{
    MathNode  *head  = 0;
    MathNode **tail  = &head;
    MathNode  *numer = 0;
    i32        infix = -1;
    Str        saved = p->stop;
    p->stop = stop;
    for (;;) {
        Str t = mathpeek(p);
        if (p->err || mathend(t, stop)) {
            break;
        }
        MathFunc const *f = mathfunc(t);
        if (f && f->id==MFN_INFIX) {
            mathtake(p);
            if (infix >= 0) {
                matherr(p, "only one ", t, " in a group");
                break;
            }
            infix = f->arg;
            numer = head;
            head  = 0;
            tail  = &head;
            continue;
        }
        MathNode *n = mathatom(p);
        if (p->err) break;
        if (!n) continue;
        *tail = n;
        while (*tail) {
            tail = &(*tail)->next;  // a command may give a list
        }
    }
    p->stop = saved;
    if (infix >= 0) {
        MathNode *n = mathnode(p, MN_FRAC);
        n->body  = mathwrap(p, numer);
        n->body2 = mathwrap(p, head);
        n->flags = infix;
        return n;
    }
    return head;
}

static i32 mathdelim(MathParser *p)
{
    Str t = mathtake(p);
    i32 cp = mathdelimcp(t);
    if (cp < 0) {
        matherr(p, t.len ? Str("bad delimiter ") : "missing delimiter",
                mathclip(t, 40));
    }
    return cp;
}

static MathNode *mathrest(MathParser *p, i32 kind)  // the rest of a group
{
    MathNode *n = mathnode(p, kind);
    n->body = mathexpr(p, p->stop);
    return n;
}

static MathNode *mathtextnode(MathParser *p, i32 font, i32 flags)
{
    MathNode *n = mathnode(p, MN_TEXT);
    n->font  = font;
    n->flags = flags;
    n->body  = mathtextgroup(p);
    return n;
}

static MathNode *mathfuncnode(MathParser *p, MathFunc const *f, Str t)
{
    static f32 const sizes[] = {
        .5f, .6f, .7f, .8f, .9f, 1, 1.2f, 1.44f, 1.728f, 2.074f, 2.488f,
    };
    MathNode *n = 0;
    switch (f->id) {
    case MFN_FRAC:
        n = mathnode(p, MN_FRAC);
        n->flags = f->arg;
        n->body  = mathgroup(p);
        n->body2 = mathgroup(p);
        return n;
    case MFN_INFIX:
        matherr(p, "unexpected ", t);
        return 0;
    case MFN_SQRT:
        n = mathnode(p, MN_SQRT);
        n->sub  = mathopt(p);
        n->body = mathgroup(p);
        return n;
    case MFN_SYMOP: {
        MathSym const *s = mathsym(0, t);
        iz i = 0;
        n = mathnode(p, MN_OP);
        n->text   = t;
        n->cp     = s ? s->cp : utf8decode(t, &i);
        n->limits = f->arg;
        return n;
    }
    case MFN_TEXTOP:
        n = mathnode(p, MN_OP);
        n->text   = cuthead(t, 1);
        n->limits = f->arg;
        return n;
    case MFN_MATHOP:
        n = mathnode(p, MN_OP);
        n->body = mathgroup(p);
        return n;
    case MFN_OPNAME:
        n = mathnode(p, MN_OP);
        n->opname = 1;
        n->always = f->arg;
        n->body   = mathgroup(p);
        return n;
    case MFN_LIMITS:
        matherr(p, t, " must follow an operator");
        return 0;
    case MFN_LEFT: {
        n = mathnode(p, MN_LEFTRIGHT);
        n->cp = mathdelim(p);
        p->leftdepth++;
        n->body = mathexpr(p, {});
        p->leftdepth--;
        if (p->err) return 0;
        if (mathtake(p) != "\\right") {
            matherr(p, "missing \\right");
            return 0;
        }
        n->cp2 = mathdelim(p);
        return n;
    }
    case MFN_RIGHT:
        matherr(p, "\\right without \\left");
        return 0;
    case MFN_MIDDLE:
        if (!p->leftdepth) {
            matherr(p, "\\middle without \\left");
            return 0;
        }
        n = mathnode(p, MN_MIDDLE);
        n->cp = mathdelim(p);
        return n;
    case MFN_BIG:
        n = mathnode(p, MN_DELIM);
        n->num = (f32)(f->arg % 8);
        n->cls = f->arg / 8;
        n->cp  = mathdelim(p);
        return n;
    case MFN_ACCENT:
        n = mathnode(p, MN_ACCENT);
        n->text = t;
        switch (f->arg % 4) {
        case MA_WIDEHAT:   n->cls = MAK_WIDE;  n->cp = 0x2c6; break;
        case MA_WIDETILDE: n->cls = MAK_WIDE;  n->cp = 0x2dc; break;
        default:           n->cls = MAK_ARROW; n->cp = f->arg/4;
        }
        n->body = mathgroup(p);
        return n;
    case MFN_TEXTACCENT:
        n = mathnode(p, MN_ACCENT);
        n->text = t;
        n->cls  = MAK_PLAIN;
        n->cp   = f->arg;
        n->body = mathgroup(p);
        return n;
    case MFN_LINE:
        if (f->arg%4 == 2) {
            n = mathnode(p, MN_ACCENT);
            n->text = t;
            n->cls  = MAK_UNDER;
            n->cp   = f->arg/4;
        } else {
            n = mathnode(p, MN_LINE);
            n->flags = f->arg;
        }
        n->body = mathgroup(p);
        return n;
    case MFN_BRACE:
        n = mathnode(p, MN_BRACE);
        n->flags = f->arg;
        n->body  = mathgroup(p);
        return n;
    case MFN_OVERSET:
        n = mathnode(p, MN_OVERUNDER);
        n->flags = f->arg;
        n->body2 = mathgroup(p);
        n->body  = mathgroup(p);
        return n;
    case MFN_XARROW:
        n = mathnode(p, MN_XARROW);
        n->cp    = f->arg;
        n->body2 = mathopt(p);
        n->body  = mathgroup(p);
        return n;
    case MFN_FONT:
        n = mathnode(p, MN_FONT);
        n->font = f->arg;
        n->body = mathgroup(p);
        return n;
    case MFN_OLDFONT:
        n = mathrest(p, MN_FONT);
        n->font  = f->arg;
        n->flags = 1;  // a list, set as one Ord
        return n;
    case MFN_TEXT:
        return mathtextnode(p, f->arg%16, f->arg/16);
    case MFN_COLOR:
    case MFN_TEXTCOLOR: {
        Str      c   = mathstrarg(p);
        ChartRgb rgb = chartrgb(c);
        if (!rgb.ok && c.len==6) {
            Buf b = Buf(p->perm, 8);
            putbyte(&b, '#');
            print(&b, c);
            rgb = chartrgb({b.data, b.len});
        }
        if (!rgb.ok) {
            matherr(p, "unknown color ", mathclip(c, 40));
            return 0;
        }
        if (f->id == MFN_COLOR) {
            n = mathrest(p, MN_COLOR);
        } else {
            n = mathnode(p, MN_COLOR);
            n->body = mathgroup(p);
        }
        n->rgb = rgb.rgb;
        return n;
    }
    case MFN_STYLE:
        n = mathrest(p, MN_STYLE);
        n->style = f->arg;
        return n;
    case MFN_SIZING:
        n = mathrest(p, MN_SIZING);
        n->num = sizes[f->arg];
        return n;
    case MFN_KERN: {
        MathLen len = mathlen(p);
        n = mathnode(p, MN_SPACE);
        n->num   = len.val;
        n->flags = len.unit;
        return n;
    }
    case MFN_BREAK:
        n = mathnode(p, MN_BREAK);
        n->flags = f->arg;
        return n;
    case MFN_PHANTOM:
        n = mathnode(p, MN_PHANTOM);
        n->flags = f->arg;
        n->body  = mathgroup(p);
        return n;
    case MFN_SMASH: {
        Str o = mathoptstr(p);
        n = mathnode(p, MN_SMASH);
        n->flags = 3;
        if (o.len) {
            n->flags = (find(o, "t")>=0 ? 1 : 0) | (find(o, "b")>=0 ? 2 : 0);
        }
        n->body = mathgroup(p);
        return n;
    }
    case MFN_LAP:
        n = mathnode(p, MN_LAP);
        n->num  = (f32)f->arg;
        n->body = mathgroup(p);
        return n;
    case MFN_MCLASS:
        n = mathnode(p, MN_MCLASS);
        n->cls  = f->arg;
        n->body = mathgroup(p);
        return n;
    case MFN_ENCLOSE:
        n = mathnode(p, MN_ENCLOSE);
        n->flags = f->arg;
        n->body  = mathgroup(p);
        return n;
    case MFN_FBOX:
        n = mathnode(p, MN_ENCLOSE);
        n->flags = MEN_BOX;
        n->body  = mathtextnode(p, MFC_RM, 0);
        return n;
    case MFN_RULE: {
        Str     o = mathoptstr(p);
        MathLen r = {};
        if (o.len) {
            r = mathparselen(o);
            if (!r.ok) matherr(p, "bad length: ", mathclip(o, 40));
        }
        Str     ws = mathstrarg(p);
        MathLen w  = mathparselen(ws);
        Str     hs = mathstrarg(p);
        MathLen h  = mathparselen(hs);
        if (!w.ok || !h.ok) {
            matherr(p, "bad length: ", mathclip(w.ok ? hs : ws, 40));
        }
        n = mathnode(p, MN_RULE);
        n->num   = w.val;
        n->num2  = h.val;
        n->num3  = r.val;
        n->flags = w.unit | h.unit<<2 | r.unit<<4;
        return n;
    }
    case MFN_RAISEBOX: {
        Str     s   = mathstrarg(p);
        MathLen len = mathparselen(s);
        if (!len.ok) matherr(p, "bad length: ", mathclip(s, 40));
        n = mathnode(p, MN_RAISE);
        n->num   = len.val;
        n->flags = len.unit;
        n->body  = mathtextnode(p, MFC_RM, 0);
        return n;
    }
    case MFN_CHOICE:
        n = mathnode(p, MN_CHOICE);
        n->body  = mathgroup(p);
        n->body2 = mathgroup(p);
        n->sup   = mathgroup(p);
        n->sub   = mathgroup(p);
        return n;
    case MFN_TAG: {
        MathNode *tag = mathtextnode(p, MFC_RM, 0);
        if (!p->display) {
            matherr(p, "\\tag works only in display math");
        } else if (p->tag) {
            matherr(p, "more than one \\tag");
        }
        p->tag = tag;
        return 0;
    }
    case MFN_IGNORE:
        return 0;
    case MFN_IGNOREARG:
        mathstrarg(p);
        return 0;
    case MFN_CR:
        mathoptstr(p);
        return mathnode(p, MN_CR);
    case MFN_BEGIN:
        return mathenv(p);
    case MFN_END:
        matherr(p, "\\end without \\begin");
        return 0;
    case MFN_CHAR: {
        Str q  = mathraw(p);
        i32 cp = 0;
        if (q == "`") {
            Str c = mathraw(p);
            iz  i = c.len>1 && c[0]=='\\';
            cp = c.len ? utf8decode(c, &i) : 0;
        } else {
            i32 base = q=="\"" ? 16 : q=="'" ? 8 : 10;
            if (base == 10) mathunget(p, q);
            for (b32 any = 0;; any = 1) {
                Str d = mathraw(p);
                i32 v = d.len!=1 ? -1
                      : digit(d[0]) ? d[0]-'0'
                      : letter(d[0]) ? (d[0]|0x20)-'a'+10 : -1;
                if (v<0 || v>=base || cp>0x10ffff) {
                    mathunget(p, d);
                    if (!any) cp = -1;
                    break;
                }
                cp = cp*base + v;
            }
        }
        if (cp<=0 || cp>0x10ffff) {
            matherr(p, "bad \\char");
            return 0;
        }
        n = mathnode(p, MN_SYM);
        n->group = MG_TEXTORD;
        n->cp    = cp;
        n->text  = "\\char";
        return n;
    }
    case MFN_HLINE:
        matherr(p, t, " outside an array");
        return 0;
    case MFN_UNSUPPORTED:
        matherr(p, t, " isn't supported");
        return 0;
    }
    return 0;
}


// Environments, after KaTeX's environments/array.ts

enum : i32 {
    MENV_ARRAY, MENV_MATRIX, MENV_SMALL, MENV_SUB, MENV_CASES, MENV_ALIGNED,
    MENV_GATHERED,
};

enum : i32 {
    MAF_DISPLAY = 1,  // cells in display style
    MAF_HSKIP   = 2,  // space before the first column and after the last
    MAF_JOT     = 4,  // 3pt more between rows
    MAF_SCRIPT  = 8,  // cells in script style
};

struct MathEnvDef {
    Str name;
    i32 env;
    i32 flags;
    u8  align;    // every column's, or 0 for a spec argument
    u8  display;  // display math only
    i32 left;     // delimiters, as \left and \right take them
    i32 right;
};

static MathEnvDef const mathenvs[] = {
    {"array",    MENV_ARRAY,  MAF_HSKIP, 0, 0, -1, -1},
    {"darray",   MENV_ARRAY,  MAF_HSKIP|MAF_DISPLAY, 0, 0, -1, -1},
    {"subarray", MENV_SUB,    MAF_SCRIPT, 0, 0, -1, -1},
    {"matrix",   MENV_MATRIX, 0, 'c', 0, -1, -1},
    {"pmatrix",  MENV_MATRIX, 0, 'c', 0, '(', ')'},
    {"bmatrix",  MENV_MATRIX, 0, 'c', 0, '[', ']'},
    {"Bmatrix",  MENV_MATRIX, 0, 'c', 0, '{', '}'},
    {"vmatrix",  MENV_MATRIX, 0, 'c', 0, 0x2223, 0x2223},
    {"Vmatrix",  MENV_MATRIX, 0, 'c', 0, 0x2225, 0x2225},
    {"matrix*",  MENV_MATRIX, 0, 'c', 0, -1, -1},
    {"pmatrix*", MENV_MATRIX, 0, 'c', 0, '(', ')'},
    {"bmatrix*", MENV_MATRIX, 0, 'c', 0, '[', ']'},
    {"Bmatrix*", MENV_MATRIX, 0, 'c', 0, '{', '}'},
    {"vmatrix*", MENV_MATRIX, 0, 'c', 0, 0x2223, 0x2223},
    {"Vmatrix*", MENV_MATRIX, 0, 'c', 0, 0x2225, 0x2225},
    {"smallmatrix", MENV_SMALL, MAF_SCRIPT, 'c', 0, -1, -1},
    {"cases",    MENV_CASES,  0, 'l', 0, '{', 0},
    {"dcases",   MENV_CASES,  MAF_DISPLAY, 'l', 0, '{', 0},
    {"rcases",   MENV_CASES,  0, 'l', 0, 0, '}'},
    {"drcases",  MENV_CASES,  MAF_DISPLAY, 'l', 0, 0, '}'},
    {"aligned",  MENV_ALIGNED, MAF_DISPLAY|MAF_JOT, 'a', 0, -1, -1},
    {"align",    MENV_ALIGNED, MAF_DISPLAY|MAF_JOT, 'a', 1, -1, -1},
    {"align*",   MENV_ALIGNED, MAF_DISPLAY|MAF_JOT, 'a', 1, -1, -1},
    {"split",    MENV_ALIGNED, MAF_DISPLAY|MAF_JOT, 'a', 1, -1, -1},
    {"gathered", MENV_GATHERED, MAF_DISPLAY|MAF_JOT, 'c', 0, -1, -1},
    {"gather",   MENV_GATHERED, MAF_DISPLAY|MAF_JOT, 'c', 1, -1, -1},
    {"gather*",  MENV_GATHERED, MAF_DISPLAY|MAF_JOT, 'c', 1, -1, -1},
    {"equation", MENV_GATHERED, MAF_DISPLAY, 'c', 1, -1, -1},
    {"equation*", MENV_GATHERED, MAF_DISPLAY, 'c', 1, -1, -1},
};

static MathNode *mathenv(MathParser *p)
{
    Str name = mathstrarg(p);
    MathEnvDef const *e = 0;
    for (iz i = 0; i < countof(mathenvs); i++) {
        if (mathenvs[i].name == name) {
            e = mathenvs + i;
        }
    }
    if (!e) {
        matherr(p, "\\begin{", mathclip(name, 40), "} isn't supported");
        return 0;
    }
    if (e->display && !p->display) {
        matherr(p, "\\begin{", name, "} works only in display math");
        return 0;
    }
    if (++p->depth > MATH_NESTMAX) {
        matherr(p, "too deeply nested");
        return 0;
    }

    // The columns: a spec, a starred matrix's alignment, or the default
    Slice<u8> align = {};
    Slice<u8> seps  = {};
    u8        all   = e->align;
    if (!all) {
        Str spec = mathstrarg(p);
        u8  bars = 0;
        for (iz i = 0; i < spec.len; i++) {
            u8 c = spec[i];
            if (c=='l' || c=='c' || c=='r') {
                align = push(p->perm, align, c);
                seps  = push(p->perm, seps, bars);
                bars  = 0;
            } else if (c=='|' || c==':') {
                bars = (u8)(bars + (bars < 2));
            } else if (!whitespace(c)) {
                matherr(p, "unknown column type ", mathclip(cuthead(spec, i), 1));
                return 0;
            }
            if (align.len > MATH_CELLMAX) {
                matherr(p, "too many columns");
                return 0;
            }
        }
        seps = push(p->perm, seps, bars);
    } else if (e->env==MENV_MATRIX && endswith(name, "*")) {
        Str o = mathoptstr(p);
        all = o=="l" || o=="r" ? o[0] : 'c';
    }

    // The cells, row by row
    b32 savedtext = p->textmode;
    p->textmode   = 0;
    Slice<MathNode *> cells  = {};
    Slice<i32>        lens   = {};
    Slice<u8>         hlines = {};
    Slice<f32>        gaps   = {};
    for (b32 done = 0; !done && !p->err;) {
        u8 hl = 0;
        for (Str t = mathpeek(p); t=="\\hline" || t=="\\hdashline"; t = mathpeek(p)) {
            mathtake(p);
            hl = (u8)(hl + (hl < 2));
        }
        hlines = push(p->perm, hlines, hl);
        i32 n   = 0;
        f32 gap = 0;
        for (;;) {
            MathNode *body = mathexpr(p, "\\\\");
            if (p->err) break;
            if (e->env==MENV_ALIGNED && n%2==1) {
                // "&=" spaces "=" as a relation: {} before it
                MathNode *empty = mathwrap(p, 0);
                empty->next = body;
                body = empty;
            }
            if (cells.len >= MATH_CELLMAX) {
                matherr(p, "too many cells");
                break;
            }
            cells = push(p->perm, cells, mathwrap(p, body));
            n++;
            Str t = mathtake(p);
            if (t == "&") {
                continue;
            } else if (t == "\\end") {
                done = 1;
            } else if (t=="\\\\" || t=="\\cr") {
                Str o = mathoptstr(p);
                if (o.len) {
                    MathLen len = mathparselen(o);
                    gap = len.ok && len.unit!=MU_MU ? len.val : 0;
                    gap *= len.unit==MU_PT ? .1f : len.unit==MU_EX ? .431f : 1;
                }
            } else {
                matherr(p, "missing \\end{", name, "}");
            }
            break;
        }
        lens = push(p->perm, lens, n);
        gaps = push(p->perm, gaps, gap);
    }
    p->textmode = savedtext;
    if (p->err) return 0;
    Str end = mathstrarg(p);
    if (end != name) {
        matherr(p, "missing \\end{", name, "}");
        return 0;
    }
    p->depth--;

    // A last row of one empty cell is dropped, its \hline kept
    iz nrows = lens.len;
    if (nrows>1 && lens[nrows-1]==1 && !cells[cells.len-1]->body) {
        nrows--;
        cells.len--;
    } else {
        hlines = push(p->perm, hlines, (u8)0);
    }
    u8 last = hlines[hlines.len-1];
    hlines.len = nrows + 1;
    hlines[nrows] = last;

    i32 ncols = (i32)align.len;
    for (iz r = 0; r < nrows; r++) {
        ncols = lens[r]>ncols ? lens[r] : ncols;
    }
    if ((iz)nrows*ncols > MATH_CELLMAX) {
        // Laid out as a grid, rows by the widest: a ragged one too
        matherr(p, "too many cells");
        return 0;
    }
    MathNode *n = mathnode(p, MN_ARRAY);
    if (p->err) return 0;
    n->env    = e->env;
    n->flags  = e->flags;
    n->rows   = (i32)nrows;
    n->cols   = ncols;
    n->text   = name;
    n->cells  = alloc<MathNode *>(p->perm, nrows*ncols + 1);
    n->align  = alloc<u8>(p->perm, ncols + 1);
    n->seps   = alloc<u8>(p->perm, ncols + 1);
    n->hlines = hlines.data;
    n->gaps   = gaps.data;
    n->num    = e->env==MENV_CASES ? 1.2f : e->env==MENV_SMALL ? .5f
              : e->env==MENV_SUB ? .5f : 1;
    iz k = 0;
    for (iz r = 0; r < nrows; r++) {
        for (i32 c = 0; c < lens[r]; c++) {
            n->cells[r*ncols + c] = cells[k++];
        }
    }
    for (i32 c = 0; c < ncols; c++) {
        u8 a = all;
        if (all == 'a') {
            a = c%2 ? 'l' : 'r';
        } else if (!all) {
            a = c<align.len ? align[c] : 'c';
        }
        n->align[c] = a;
        n->seps[c]  = c<seps.len ? seps[c] : 0;
    }
    n->seps[ncols] = ncols<seps.len ? seps[ncols] : 0;

    if (e->left < 0) {
        return n;
    }
    MathNode *lr = mathnode(p, MN_LEFTRIGHT);
    lr->cp   = e->left;
    lr->cp2  = e->right;
    lr->body = n;
    return lr;
}


// Parsing a formula

static void mathprintcount(Buf *b, iz n)  // 12,345
{
    if (n >= 1000) {
        mathprintcount(b, n/1000);
        putbyte(b, ',');
        printpad(b, n%1000, 3);
    } else {
        print(b, (i64)n);
    }
}

// The most items a node's layout makes, its children not counted
static iz mathcost1(MathNode *n)
{
    switch (n->kind) {
    case MN_SYM:       return 1;
    case MN_FRAC:      return 11;
    case MN_SQRT:      return 4;
    case MN_OP:        return n->body ? 0 : n->cp ? 1 : n->text.len;
    case MN_LEFTRIGHT: return 10;
    case MN_MIDDLE:    return 5;
    case MN_DELIM:     return 5;
    case MN_ACCENT:    return 3;
    case MN_LINE:      return 1;
    case MN_BRACE:     return 8;
    case MN_XARROW:    return 4;
    case MN_ENCLOSE:   return 4;
    case MN_RULE:      return 1;
    case MN_ARRAY: {
        iz c = 0;
        for (i32 i = 0; i <= n->cols; i++) c += n->seps[i];
        for (i32 i = 0; i <= n->rows; i++) c += n->hlines[i];
        return c;
    }
    }
    return 0;
}

static iz mathcost(MathNode *n)
{
    iz c = 0;
    for (; n; n = n->next) {
        c += mathcost1(n);
        c += mathcost(n->body) + mathcost(n->body2);
        c += mathcost(n->sup) + mathcost(n->sub);
        if (n->kind == MN_ARRAY) {
            for (iz i = 0; i < (iz)n->rows*n->cols; i++) {
                c += mathcost(n->cells[i]);
            }
        }
        if (c > MATH_ITEMMAX) break;
    }
    return c;
}

enum : iz {
    MATH_PARSEROOM  = (iz)16 << 20,  // perm mathparse needs, at most
    MATH_LAYOUTROOM = (iz)8 << 20,   // scratch mathlayout needs, at most
};

// Parse a formula's TeX, without its delimiters, for display or inline
static MathTree mathparse(Arena *perm, Str tex, b32 display)
{
    MathTree r = {};
    r.display = display;
    if (tex.len > MATH_TEXMAX) {
        Buf b = Buf(perm, 64);
        print(&b, "too long (");
        mathprintcount(&b, tex.len);
        print(&b, " bytes, past 8 KiB)");
        r.why = {b.data, b.len};
        return r;
    }
    if (!fits(perm, MATH_PARSEROOM)) {
        r.why = "too long";
        return r;
    }
    MathParser p = {};
    p.perm    = perm;
    p.display = display;
    p.why     = Buf(perm, MATH_WHYMAX);
    mathpush(&p, tex);
    MathNode *root = mathexpr(&p, {});
    if (!p.err) {
        Str t = mathtake(&p);
        if (t == "}") {
            matherr(&p, "unexpected }");
        } else if (t == "\\end") {
            matherr(&p, "\\end without \\begin");
        } else if (t == "\\right") {
            matherr(&p, "\\right without \\left");
        } else if (t == "&") {
            matherr(&p, "& outside an array");
        } else if (t.len) {
            matherr(&p, "unexpected ", t);
        }
    }
    if (p.err) {
        r.why = mathclip({p.why.data, p.why.len}, MATH_WHYMAX);
        return r;
    }
    r.root = root;
    r.tag  = p.tag;
    r.cost = mathcost(root) + mathcost(p.tag);
    if (r.cost > MATH_ITEMMAX) {
        r.root = r.tag = 0;
        r.why  = "too long (past 20,000 items)";
    }
    return r;
}


// Layout, after KaTeX's buildHTML.ts and functions/*.ts

// TeX's spacing between atoms, in mu: thin 3, medium 4, thick 5
static u8 const mathspacing[8][8] = {
    //  ord op bin rel open close punct inner
    {0, 3, 4, 5, 0, 0, 0, 3},  // ord
    {3, 3, 0, 5, 0, 0, 0, 3},  // op
    {4, 4, 0, 0, 4, 0, 0, 4},  // bin
    {5, 5, 0, 0, 5, 0, 0, 5},  // rel
    {0, 0, 0, 0, 0, 0, 0, 0},  // open
    {0, 3, 4, 5, 0, 0, 0, 3},  // close
    {3, 3, 0, 5, 3, 3, 3, 3},  // punct
    {3, 3, 4, 5, 3, 0, 3, 3},  // inner
};
static u8 const mathtightspacing[8][8] = {
    {0, 3, 0, 0, 0, 0, 0, 0},
    {3, 3, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0},
    {0, 3, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0},
    {0, 3, 0, 0, 0, 0, 0, 0},
};

struct MathOpt {
    i32 style;
    f32 size;     // \tiny to \Huge, 1 at \normalsize
    i32 font;     // a math font command, MFC_*
    i32 tfam;     // text's family: MFC_RM, MFC_SF or MFC_TT
    i32 tflags;   // text's MTF_*
    u32 rgb;
    b32 colored;
};

static f32 mathmult(MathOpt o) { return mathstylemult[o.style] * o.size; }

static f32 mathp(MathOpt o, i32 param)  // a font parameter, in base ems
{
    return mathparams[param][mathsizeidx(o.style)] * mathmult(o);
}

static MathOpt mathwithstyle(MathOpt o, i32 style)
{
    o.style = style;
    return o;
}

// A box: its items are beg to end, at its origin on its baseline
struct MathBox {
    f32 w, h, d;
    f32 italic;    // a lone symbol's italic correction, in its width
    f32 skew;
    iz  beg, end;
    i32 lcls;      // its classes at its left and right edges, MC_*
    i32 rcls;
    b32 tight;     // laid out in script style or smaller
    b32 sym;       // one symbol: its italic and skew apply
    b32 space;     // an explicit space: no class, no glue
    b32 nobreak;   // \nobreak or a ~, which glue to its left keeps
    b32 allowbreak;
    b32 newline;   // \\ outside an array
    b32 middle;    // a \middle, sized by its \left and \right
    b32 hidden;    // a \middle in a \phantom: its room, not drawn
    MathNode *node;  // a \middle's
};

struct MathLay {
    MathItem    *items;
    iz           len;
    iz           cap;
    MathMeasure *measure;
    Arena       *scratch;  // atoms of lists, during layout
    b32          full;     // more items than the parse counted: a bug
    MathItem     spare;
};

static MathItem *mathitem(MathLay *L, MathOpt o, i32 kind)
{
    if (L->len == L->cap) {
        L->full  = 1;
        L->spare = {};
        return &L->spare;
    }
    MathItem *it = L->items + L->len++;
    *it = {};
    it->kind    = kind;
    it->size    = mathmult(o);
    it->rgb     = o.rgb;
    it->colored = o.colored;
    return it;
}

static void mathmove(MathLay *L, iz beg, iz end, f32 dx, f32 dy)
{
    for (iz i = beg; i < end; i++) {
        L->items[i].x += dx;
        L->items[i].y += dy;
    }
}

static MathBox mathempty(MathLay *L)
{
    MathBox b = {};
    b.beg  = b.end = L->len;
    b.lcls = b.rcls = MC_NONE;
    return b;
}

static void mathrule(MathLay *L, MathOpt o, f32 x, f32 top, f32 w, f32 h)
{
    MathItem *it = mathitem(L, o, MI_RULE);
    it->x = x;
    it->y = top;
    it->w = w;
    it->h = h;
}

// A glyph at the origin, its box from the metrics at the style's size
static MathBox mathglyph(MathLay *L, MathOpt o, i32 font, i32 cp, b32 noitalic)
{
    MathBox b = mathempty(L);
    MathMetric const *m = mathmetric(font, cp);
    f32 k = mathmult(o);
    MathItem *it = mathitem(L, o, MI_GLYPH);
    it->font = font;
    it->cp   = cp;
    b.end    = L->len;
    b.sym    = 1;
    if (m) {
        b.w      = m->width * k;
        b.h      = m->height * k;
        b.d      = m->depth * k;
        b.italic = noitalic ? 0 : m->italic*k;
        b.skew   = m->skew * k;
        b.w     += b.italic>0 ? b.italic : 0;
    }
    return b;
}

// A character no KaTeX font has: in the prose font, measured
static MathBox mathtextchar(MathLay *L, MathOpt o, i32 cp, i32 variant)
{
    MathBox b = mathempty(L);
    f32 k = mathmult(o);
    MathItem *it = mathitem(L, o, MI_TEXT);
    it->font = variant;
    it->cp   = cp;
    b.end    = L->len;
    b.sym    = 1;
    f32 adv  = L->measure ? L->measure->advance(L->measure->ctx, cp, variant) : .5f;
    b.w      = (adv>0 && adv<100 ? adv : .5f) * k;
    b.h      = .75f * k;
    b.d      = .25f * k;
    return b;
}

static i32 mathclass(i32 group)
{
    switch (group) {
    case MG_BIN:   return MC_BIN;
    case MG_REL:   return MC_REL;
    case MG_OPEN:  return MC_OPEN;
    case MG_CLOSE: return MC_CLOSE;
    case MG_PUNCT: return MC_PUNCT;
    case MG_INNER: return MC_INNER;
    case MG_OP:    return MC_OP;
    }
    return MC_ORD;
}

static i32 mathfontof(i32 cmd)  // a font command's font, or -1
{
    switch (cmd) {
    case MFC_RM:     return MF_MAIN;
    case MFC_IT:     return MF_MAINI;
    case MFC_BF:     return MF_MAINB;
    case MFC_NORMAL: return MF_MATHI;
    case MFC_BB:     return MF_AMS;
    case MFC_CAL:    return MF_CAL;
    case MFC_FRAK:   return MF_FRAK;
    case MFC_SCR:    return MF_SCRIPT;
    case MFC_SF:     return MF_SANS;
    case MFC_TT:     return MF_TT;
    }
    return -1;
}

static MathBox mathsymnodebox(MathLay *L, MathNode *n, MathOpt o)
{
    i32 cp   = n->cp;
    i32 font = MF_MAIN;
    b32 noit = 0;
    i32 cls  = mathclass(n->group);
    if (n->textmode) {
        // KaTeX's retrieveTextFontName: a family, bold and italic
        noit = 1;
        if (o.tfam == MFC_SF) {
            font = MF_SANS;
        } else if (o.tfam == MFC_TT) {
            font = MF_TT;
        } else if (o.tflags & MTF_BOLD) {
            font = MF_MAINB;
        } else if (o.tflags & MTF_ITALIC) {
            font = MF_MAINI;
        }
        if (o.font==MFC_BF || o.font==MFC_BOLDSYM) font = MF_MAINB;
        cls = MC_ORD;
    } else if (n->group==MG_MATHORD || n->group==MG_TEXTORD) {
        // KaTeX's makeOrd
        b32 ord = n->group == MG_MATHORD;
        font = ord ? MF_MATHI : n->ams ? MF_AMS : MF_MAIN;
        if (o.font == MFC_BOLDSYM) {
            font = !ord || !mathmetric(MF_MATHBI, cp) ? MF_MAINB : MF_MATHBI;
        } else if (o.font != MFC_NONE) {
            i32 f = mathfontof(o.font);
            if (f>=0 && mathmetric(f, cp)) {
                font = f;
            }
            noit = o.font == MFC_IT;
        }
    } else {
        // KaTeX's mathsym: bins, rels and the other atoms
        font = n->ams ? MF_AMS : MF_MAIN;
        if (o.font==MFC_BOLDSYM && mathmetric(MF_MAINB, cp)) {
            font = MF_MAINB;
        }
    }
    if (!mathmetric(font, cp)) {
        font = mathmetric(MF_MAIN, cp) ? MF_MAIN
             : mathmetric(MF_AMS, cp)  ? MF_AMS : -1;
    }
    MathBox b = {};
    if (font < 0) {
        i32 v = font==MF_MAINB || (o.tflags&MTF_BOLD) ? MT_BOLD
              : n->group==MG_MATHORD || (o.tflags&MTF_ITALIC) ? MT_ITALIC
              : MT_REGULAR;
        b = mathtextchar(L, o, cp, v);
    } else {
        b = mathglyph(L, o, font, cp, noit);
    }
    b.lcls = b.rcls = cls;
    return b;
}

// A length in base ems (KaTeX's calculateSize): em and ex at the style's
// size, mu its quad/18, the rest absolute at the text's size (KaTeX's
// ptPerEm is 10)
static f32 mathunits(MathOpt o, f32 v, i32 unit)
{
    switch (unit) {
    case MU_EM: return v * mathmult(o);
    case MU_EX: return v * mathp(o, MP_XHEIGHT);
    case MU_MU: return v * mathp(o, MP_QUAD) / 18;
    }
    return v * .1f * o.size;
}

static MathBox mathspace(MathLay *L, f32 w)
{
    MathBox b = mathempty(L);
    b.w     = w;
    b.space = 1;
    return b;
}

static MathBox mathnode2box(MathLay *L, MathNode *n, MathOpt o);
static MathBox mathhlist(MathLay *L, MathNode *list, MathOpt o, b32 root);

// The single node a group stands for, as KaTeX's getBaseElem
static MathNode *mathbaseelem(MathNode *n)
{
    for (;;) {
        if (!n) return 0;
        if ((n->kind==MN_GROUP || n->kind==MN_COLOR) && n->body && !n->body->next) {
            n = n->body;
        } else if (n->kind==MN_FONT && !(n->body && n->body->next)) {
            n = n->body;  // not old-style \rm's list, as KaTeX's ordgroup
        } else {
            return n;
        }
    }
}

static b32 mathischar(MathNode *n)  // KaTeX's isCharacterBox
{
    n = mathbaseelem(n);
    return n && n->kind==MN_SYM && n->group!=MG_SPACING;
}

enum : i32 { MC_EDGE = MC_NONE + 1 };  // a list's edge: leftmost, rightmost

static b32 mathleftcancels(i32 c)
{
    return c==MC_EDGE || c==MC_BIN || c==MC_OPEN || c==MC_REL || c==MC_OP
        || c==MC_PUNCT;
}

static b32 mathrightcancels(i32 c)
{
    return c==MC_EDGE || c==MC_REL || c==MC_CLOSE || c==MC_PUNCT;
}

// Lay out a list's nodes as atoms at the origin, the transparent ones
// (\color, \displaystyle and their kin, \phantom, \mathchoice) flattened
static void mathatoms(MathLay *L, MathNode *n, MathOpt o, Slice<MathBox> *atoms)
{
    for (; n && !L->full; n = n->next) {
        MathBox b = {};
        switch (n->kind) {
        case MN_COLOR: {
            MathOpt c = o;
            c.rgb     = n->rgb;
            c.colored = 1;
            mathatoms(L, n->body, c, atoms);
            continue;
        }
        case MN_STYLE:
            mathatoms(L, n->body, mathwithstyle(o, n->style), atoms);
            continue;
        case MN_SIZING: {
            MathOpt c = o;
            c.size = n->num;
            mathatoms(L, n->body, c, atoms);
            continue;
        }
        case MN_CHOICE: {
            i32 s = o.style;
            MathNode *g = s<MS_T ? n->body : s<MS_S ? n->body2 : s<MS_SS ? n->sup : n->sub;
            mathatoms(L, g && g->kind==MN_GROUP ? g->body : g, o, atoms);
            continue;
        }
        case MN_PHANTOM:
            if (!n->flags) {
                iz mark  = L->len;
                iz first = atoms->len;
                mathatoms(L, n->body && n->body->kind==MN_GROUP ? n->body->body : n->body, o, atoms);
                L->len = mark;
                for (iz i = first; i < atoms->len; i++) {
                    (*atoms)[i].beg = (*atoms)[i].end = mark;
                    (*atoms)[i].hidden = (*atoms)[i].middle;
                }
                continue;
            }
            b = mathnode2box(L, n, o);
            break;
        case MN_SPACE:
            b = mathspace(L, mathunits(o, n->num, n->flags));
            break;
        case MN_BREAK:
            b = mathspace(L, 0);
            b.nobreak    = !n->flags;
            b.allowbreak = n->flags;
            break;
        case MN_CR:
            b = mathspace(L, 0);
            b.newline = 1;
            break;
        case MN_MIDDLE:
            b = mathempty(L);
            b.middle = 1;
            b.node   = n;
            break;
        case MN_SYM:
            if (n->group == MG_SPACING) {
                i32 f = n->textmode && o.tfam==MFC_TT ? MF_TT : MF_MAIN;
                MathMetric const *m = mathmetric(f, 0xa0);
                b = mathspace(L, (m ? m->width : .25f) * mathmult(o));
                b.nobreak = n->text=="\\nobreakspace" || n->text=="~";
                break;
            }
            b = mathnode2box(L, n, o);
            break;
        default:
            b = mathnode2box(L, n, o);
        }
        *atoms = push(L->scratch, *atoms, b);
    }
}

// Where an inline formula may break, for the root list
struct MathBreaks {
    MathSeg *segs;
    iz       len;
    iz       cap;
};

// Space atoms by TeX's rules and place them in a row: the glue for
// spacing (glue's style), the classes around (lsur and rsur: MC_EDGE,
// or MC_OPEN and MC_CLOSE inside \left and \right). The root (with
// breaks) also notes where a line may break.
static MathBox mathrow(MathLay *L, Slice<MathBox> atoms, MathOpt glue,
                       i32 lsur, i32 rsur, MathBreaks *breaks)
{
    // Bin becomes Ord by its neighbors
    iz  prev = -1;
    i32 pcls = lsur;
    for (iz i = 0; i < atoms.len; i++) {
        MathBox *a = &atoms[i];
        if (a->space || a->newline) {
            if (a->newline && breaks) {
                prev = -1;
                pcls = MC_EDGE;
            }
            continue;
        }
        if (pcls==MC_BIN && mathrightcancels(a->lcls)) {
            atoms[prev].lcls = atoms[prev].rcls = MC_ORD;
        } else if (a->lcls==MC_BIN && mathleftcancels(pcls)) {
            a->lcls = a->rcls = MC_ORD;
        }
        prev = i;
        pcls = a->rcls;
    }
    if (prev>=0 && pcls==MC_BIN && mathrightcancels(rsur)) {
        atoms[prev].lcls = atoms[prev].rcls = MC_ORD;
    }

    // Glue after an atom, before any explicit space after it
    f32 mu = mathp(glue, MP_QUAD) / 18;
    f32 *gl = alloc<f32>(L->scratch, atoms.len + 1);
    prev = -1;
    for (iz i = 0; i < atoms.len; i++) {
        MathBox *a = &atoms[i];
        if (a->space || a->newline) {
            if (a->newline && breaks) prev = -1;
            continue;
        }
        if (prev >= 0) {
            i32 l = atoms[prev].rcls;
            i32 r = a->lcls;
            if (l<MC_NONE && r<MC_NONE) {
                u8 const (*t)[8] = a->tight ? mathtightspacing : mathspacing;
                gl[prev] += t[l][r] * mu;
            }
        }
        prev = i;
    }
    if (prev>=0 && rsur==MC_CLOSE && atoms[prev].rcls<MC_NONE) {
        gl[prev] += mathspacing[atoms[prev].rcls][MC_CLOSE] * mu;
    }

    // Place them
    MathBox r = mathempty(L);
    r.lcls = r.rcls = MC_ORD;
    if (atoms.len) {
        r.beg = atoms[0].beg;
    }
    f32 x = 0;
    for (iz i = 0; i < atoms.len; i++) {
        MathBox *a = &atoms[i];
        mathmove(L, a->beg, a->end, x, 0);
        r.beg = a->beg<r.beg ? a->beg : r.beg;
        r.h   = a->h>r.h ? a->h : r.h;
        r.d   = a->d>r.d ? a->d : r.d;
        a->skew = x;  // its place, for breaks
        x += a->w + gl[i];
    }
    r.w   = x;
    r.end = L->len;

    if (!breaks) {
        return r;
    }

    // An inline formula may break after a Bin, a Rel or \allowbreak,
    // with the space after it, unless a \nobreak is among that space; a
    // \\ always breaks (KaTeX's buildHTML)
    MathSeg seg = {};
    b32     open = 0;
    for (iz i = 0; i < atoms.len; i++) {
        MathBox *a = &atoms[i];
        if (a->newline) {
            if (open) {
                seg.brk = 1;
                if (breaks->len < breaks->cap) breaks->segs[breaks->len++] = seg;
            } else if (breaks->len) {
                breaks->segs[breaks->len-1].brk = 1;
            }
            open = 0;
            continue;
        }
        if (!open) {
            seg     = {};
            seg.beg = a->beg;
            seg.end = a->end;
            seg.x   = a->skew;
            open    = 1;
        }
        seg.beg = a->beg<seg.beg ? a->beg : seg.beg;
        seg.end = a->end>seg.end ? a->end : seg.end;
        seg.h   = a->h>seg.h ? a->h : seg.h;
        seg.d   = a->d>seg.d ? a->d : seg.d;
        seg.w   = a->skew + a->w - seg.x;
        b32 op = !a->space && (a->rcls==MC_BIN || a->rcls==MC_REL);
        if (!op && !a->allowbreak) {
            continue;
        }
        f32 gap     = gl[i];
        b32 nobreak = 0;
        for (; i+1<atoms.len && atoms[i+1].space && !atoms[i+1].newline; i++) {
            gap     += atoms[i+1].w + gl[i+1];
            nobreak |= atoms[i+1].nobreak;
            seg.end  = atoms[i+1].end>seg.end ? atoms[i+1].end : seg.end;
        }
        if (nobreak || i+1==atoms.len) {
            seg.w += gap;
            continue;
        }
        seg.gap = gap;
        if (breaks->len < breaks->cap) breaks->segs[breaks->len++] = seg;
        open = 0;
    }
    if (open && breaks->len<breaks->cap) {
        seg.w = r.w - seg.x;
        breaks->segs[breaks->len++] = seg;
    }
    return r;
}

static MathBox mathhlist(MathLay *L, MathNode *list, MathOpt o)
{
    Arena save = *L->scratch;
    Slice<MathBox> atoms = {};
    mathatoms(L, list, o, &atoms);
    MathOpt glue = o;
    if (list && !list->next && list->kind==MN_STYLE) {
        glue = mathwithstyle(o, list->style);
    } else if (list && !list->next && list->kind==MN_SIZING) {
        glue.size = list->num;
    }
    MathBox r = mathrow(L, atoms, glue, MC_EDGE, MC_EDGE, 0);
    *L->scratch = save;
    return r;
}

// A node's list: a group's inside, or the node alone
static MathNode *mathinner(MathNode *n)
{
    return n && n->kind==MN_GROUP ? n->body : n;
}

static MathBox mathord(MathBox b)  // a box as one Ord atom
{
    b.lcls   = b.rcls = MC_ORD;
    b.sym    = 0;
    b.italic = 0;
    b.skew   = 0;
    return b;
}


// Delimiters, after KaTeX's delimiter.ts

static b32 mathstacknever(i32 cp)
{
    return cp==0x27e8 || cp==0x27e9 || cp=='/' || cp=='\\';
}

static b32 mathstacklarge(i32 cp)
{
    switch (cp) {
    case '(': case ')': case '[': case ']': case '{': case '}':
    case 0x230a: case 0x230b: case 0x2308: case 0x2309: case 0x221a:
        return 1;
    }
    return 0;
}

// A stacked delimiter's pieces (0: none) and their font
struct MathStack {
    i32 top, mid, rep, bot;
    i32 font;
};

static MathStack mathstackof(i32 cp)
{
    MathStack s = {cp, 0, cp, cp, MF_SIZE1};
    switch (cp) {
    case 0x2191: s.rep = s.bot = 0x23d0; break;
    case 0x21d1: s.rep = s.bot = 0x2016; break;
    case 0x2193: s.top = s.rep = 0x23d0; break;
    case 0x21d3: s.top = s.rep = 0x2016; break;
    case 0x2195: s = {0x2191, 0, 0x23d0, 0x2193, MF_SIZE1}; break;
    case 0x21d5: s = {0x21d1, 0, 0x2016, 0x21d3, MF_SIZE1}; break;
    case 0x2223: s.rep = 0x2223; break;
    case 0x2225: s.rep = 0x2225; break;
    case '[':    s = {0x23a1, 0, 0x23a2, 0x23a3, MF_SIZE4}; break;
    case ']':    s = {0x23a4, 0, 0x23a5, 0x23a6, MF_SIZE4}; break;
    case 0x230a: s = {0x23a2, 0, 0x23a2, 0x23a3, MF_SIZE4}; break;
    case 0x2308: s = {0x23a1, 0, 0x23a2, 0x23a2, MF_SIZE4}; break;
    case 0x230b: s = {0x23a5, 0, 0x23a5, 0x23a6, MF_SIZE4}; break;
    case 0x2309: s = {0x23a4, 0, 0x23a5, 0x23a5, MF_SIZE4}; break;
    case '(':    s = {0x239b, 0, 0x239c, 0x239d, MF_SIZE4}; break;
    case ')':    s = {0x239e, 0, 0x239f, 0x23a0, MF_SIZE4}; break;
    case '{':    s = {0x23a7, 0x23a8, 0x23aa, 0x23a9, MF_SIZE4}; break;
    case '}':    s = {0x23ab, 0x23ac, 0x23aa, 0x23ad, MF_SIZE4}; break;
    case 0x27ee: s = {0x23a7, 0, 0x23aa, 0x23a9, MF_SIZE4}; break;
    case 0x27ef: s = {0x23ab, 0, 0x23aa, 0x23ad, MF_SIZE4}; break;
    case 0x23b0: s = {0x23a7, 0, 0x23aa, 0x23ad, MF_SIZE4}; break;
    case 0x23b1: s = {0x23ab, 0, 0x23aa, 0x23a9, MF_SIZE4}; break;
    }
    return s;
}

static f32 mathtotal(i32 font, i32 cp)  // a glyph's height plus depth
{
    MathMetric const *m = mathmetric(font, cp);
    return m ? m->height + m->depth : 0;
}

static MathBox mathcls(MathBox b, i32 cls)
{
    b.lcls = b.rcls = cls;
    b.sym  = 0;
    return b;
}

// A glyph of the Main font at a small style, or of Size1 to Size4 at
// text size, raised to center it on the axis if center
static MathBox mathdelimglyph(MathLay *L, MathOpt o, i32 font, i32 cp,
                              f32 k, b32 center)
{
    MathOpt g = o;
    g.style = MS_T;
    g.size  = k;
    MathBox b = mathglyph(L, g, font, cp, 1);
    if (center) {
        f32 shift = (k - mathmult(o)) * mathparams[MP_AXIS][0];
        mathmove(L, b.beg, b.end, 0, shift);
        b.h -= shift;
        b.d += shift;
    }
    b.italic = 0;
    return b;
}

// A delimiter built of pieces to at least total, centered on the axis
static MathBox mathstacked(MathLay *L, MathOpt o, i32 cp, f32 total, b32 center)
{
    MathStack s = mathstackof(cp);
    f32 k = o.size;
    MathOpt g = o;
    g.style = MS_T;
    f32 top = mathtotal(s.font, s.top) * k;
    f32 rep = mathtotal(s.font, s.rep) * k;
    f32 bot = mathtotal(s.font, s.bot) * k;
    f32 mid = s.mid ? mathtotal(s.font, s.mid)*k : 0;
    f32 min = top + bot + mid;
    f32 factor = s.mid ? 2.f : 1.f;
    f32 count = 0;
    if (total>min && rep>0) {
        count = (total - min) / (factor*rep);
        f32 c = (f32)(i64)count;
        count = c<count ? c+1 : c;
    }
    f32 real  = min + count*factor*rep;
    f32 axis  = center ? mathp(o, MP_AXIS) : mathparams[MP_AXIS][0]*k;
    f32 depth = real/2 - axis;
    f32 lap   = .008f * k;

    MathBox b = mathempty(L);
    MathMetric const *mt = mathmetric(s.font, s.top);
    MathMetric const *mb = mathmetric(s.font, s.bot);
    MathMetric const *mm = s.mid ? mathmetric(s.font, s.mid) : 0;
    MathMetric const *mr = mathmetric(s.font, s.rep);
    f32 bottom = depth;          // the stack's bottom edge, y down
    f32 ceil   = depth - real;   // its top edge
    MathItem *it = mathitem(L, g, MI_GLYPH);
    it->font = s.font;
    it->cp   = s.bot;
    it->y    = bottom - (mb ? mb->depth*k : 0);
    it = mathitem(L, g, MI_GLYPH);
    it->font = s.font;
    it->cp   = s.top;
    it->y    = ceil + (mt ? mt->height*k : 0);
    f32 y0 = ceil + top;     // the gap(s) to fill: y0 to y1
    f32 y1 = bottom - bot;
    if (mm) {
        f32 c = (y0 + y1) / 2;
        it = mathitem(L, g, MI_GLYPH);
        it->font = s.font;
        it->cp   = s.mid;
        it->y    = c - mid/2 + mm->height*k;
        if (c-mid/2 > y0) {
            it = mathitem(L, g, MI_STRETCH);
            it->mode = MZ_VMID;
            it->font = s.font;
            it->cp   = s.rep;
            it->y    = y0 - lap;
            it->h    = c - mid/2 - y0 + 2*lap;
        }
        y0 = c + mid/2;
    }
    if (y1>y0 && mr) {
        it = mathitem(L, g, MI_STRETCH);
        it->mode = MZ_VMID;
        it->font = s.font;
        it->cp   = s.rep;
        it->y    = y0 - lap;
        it->h    = y1 - y0 + 2*lap;
    }
    b.end = L->len;
    b.w   = (mt ? mt->width : mr ? mr->width : 0) * k;
    b.h   = real - depth;
    b.d   = depth;
    return b;
}

// A delimiter of at least total height, centered on the axis if center
// (KaTeX's makeCustomSizedDelim); cp 0 is a null delimiter
static MathBox mathdelimsized(MathLay *L, MathOpt o, i32 cp, f32 total, b32 center)
{
    if (!cp) {
        MathBox b = mathempty(L);
        b.w = .12f * o.size;
        return b;
    }
    b32 never = mathstacknever(cp);
    b32 large = never || mathstacklarge(cp);
    // Main's glyph at scriptscript, script and text size, from the
    // style's own (KaTeX's traverseSequence)
    static f32 const small[] = {.5f, .7f, 1};
    i32 start = 2 - mathsizeidx(o.style);
    for (i32 i = start; i < 3; i++) {
        f32 k = small[i] * o.size;
        if (mathtotal(MF_MAIN, cp)*k > total) {
            return mathdelimglyph(L, o, MF_MAIN, cp, k, center);
        }
    }
    if (large) {
        for (i32 n = 0; n < 4; n++) {
            if (mathtotal(MF_SIZE1+n, cp)*o.size>total || (never && n==3)) {
                return mathdelimglyph(L, o, MF_SIZE1+n, cp, o.size, center);
            }
        }
    }
    return mathstacked(L, o, cp, total, center);
}

// \left or \right around content of height h and depth d
static MathBox mathdelimaround(MathLay *L, MathOpt o, i32 cp, f32 h, f32 d)
{
    f32 axis = mathp(o, MP_AXIS);
    f32 dist = h-axis>d+axis ? h-axis : d+axis;
    f32 a    = dist / 500 * 901;
    f32 b    = 2*dist - .5f*o.size;
    return mathdelimsized(L, o, cp, a>b ? a : b, 1);
}

// \big and its kin: size 1 to 4, not centered (KaTeX's makeSizedDelim)
static MathBox mathdelimbig(MathLay *L, MathOpt o, i32 cp, i32 size)
{
    static f32 const heights[] = {0, 1.2f, 1.8f, 2.4f, 3.0f};
    if (!cp) {
        MathBox b = mathempty(L);
        b.w = .12f * o.size;
        return b;
    }
    if (mathstacknever(cp) || mathstacklarge(cp)) {
        return mathdelimglyph(L, o, MF_SIZE1+size-1, cp, o.size, 0);
    }
    return mathstacked(L, o, cp, heights[size]*o.size, 0);
}


// Scripts, fractions, radicals and operators

static MathBox mathbox(MathLay *L, MathNode *n, MathOpt o)  // null: empty
{
    if (!n) {
        MathBox b = mathempty(L);
        b.lcls = b.rcls = MC_ORD;
        return b;
    }
    return mathnode2box(L, n, o);
}

// Join boxes laid out one after another into one, each placed already
static MathBox mathjoin(MathLay *L, iz beg, f32 w, f32 h, f32 d, i32 cls)
{
    MathBox b = {};
    b.beg  = beg;
    b.end  = L->len;
    b.w    = w;
    b.h    = h;
    b.d    = d;
    b.lcls = b.rcls = cls;
    return b;
}

static f32 mathmax(f32 a, f32 b) { return a>b ? a : b; }
static f32 mathmin(f32 a, f32 b) { return a<b ? a : b; }

// Limits above and below an operator (KaTeX's assembleSupSub)
static MathBox mathlimits(MathLay *L, MathBox base, MathNode *supn, MathNode *subn,
                          MathOpt o, f32 slant, f32 shift)
{
    iz  beg = base.beg;
    f32 b5  = mathp(o, MP_BOS5);
    MathBox sup = {}, sub = {};
    f32 supkern = 0, subkern = 0;
    if (supn) {
        sup = mathbox(L, supn, mathwithstyle(o, mathstylesup[o.style]));
        supkern = mathmax(mathp(o, MP_BOS1), mathp(o, MP_BOS3) - sup.d);
    }
    if (subn) {
        sub = mathbox(L, subn, mathwithstyle(o, mathstylesub[o.style]));
        subkern = mathmax(mathp(o, MP_BOS2), mathp(o, MP_BOS4) - sub.h);
    }
    // Centered, the margins (±slant) counted in the widths
    f32 wb = base.w;
    f32 wp = supn ? sup.w + slant : 0;
    f32 ws = subn ? sub.w - slant : 0;
    f32 W  = mathmax(wb, mathmax(wp, ws));
    f32 spacer = subn && slant!=0 && !mathischar(subn) ? slant : 0;
    mathmove(L, base.beg, base.end, spacer + (W - wb)/2, shift);
    f32 h = base.h - shift;
    f32 d = base.d + shift;
    if (supn) {
        f32 y = -(base.h - shift) - supkern - sup.d;
        mathmove(L, sup.beg, sup.end, spacer + (W - wp)/2 + slant, y);
        h = -y + sup.h + b5;
    }
    if (subn) {
        f32 y = base.d + shift + subkern + sub.h;
        mathmove(L, sub.beg, sub.end, spacer + (W - ws)/2 - slant, y);
        d = y + sub.d + b5;
    }
    return mathjoin(L, beg, spacer + W, h, d, MC_OP);
}

// A big operator, its limits if any (KaTeX's op.ts)
static MathBox mathop(MathLay *L, MathNode *n, MathNode *supn, MathNode *subn,
                      MathOpt o, b32 limits)
{
    iz      beg   = L->len;
    f32     shift = 0;
    f32     slant = 0;
    MathBox base  = {};
    if (n->cp) {
        b32 large = o.style<MS_T && n->text!="\\smallint";
        base = mathglyph(L, o, large ? MF_SIZE2 : MF_SIZE1, n->cp, 0);
        base.sym = 1;
    } else if (n->body) {
        MathOpt b = o;
        if (n->opname) b.font = MFC_RM;
        base = mathhlist(L, mathinner(n->body), b);
        // One symbol alone is set as one (\mathop{:} centers a colon)
        MathNode *e = mathbaseelem(n->body);
        if (base.end-base.beg==1 && e && e->kind==MN_SYM) {
            MathItem *it = L->items + base.beg;
            MathMetric const *m = it->kind==MI_GLYPH ? mathmetric(it->font, it->cp) : 0;
            if (m) {
                f32 k = mathmult(o);
                base.h      = m->height * k;
                base.d      = m->depth * k;
                base.italic = m->italic * k;
                base.sym    = 1;
            }
        }
    } else {
        // A text operator's letters, upright
        f32 x = 0, h = 0, d = 0;
        Str s = n->text;
        for (iz i = 0; i < s.len;) {
            i32 cp   = utf8decode(s, &i);
            i32 font = o.font==MFC_BOLDSYM ? MF_MAINB : MF_MAIN;
            MathBox c = mathglyph(L, o, font, cp, 0);
            mathmove(L, c.beg, c.end, x, 0);
            x += c.w;
            h  = mathmax(h, c.h);
            d  = mathmax(d, c.d);
        }
        base = mathjoin(L, beg, x, h, d, MC_OP);
    }
    if (base.sym && !n->noshift) {
        shift = (base.h - base.d)/2 - mathp(o, MP_AXIS);
        slant = base.italic;
    }
    base.beg  = beg;
    base.end  = L->len;
    base.lcls = base.rcls = MC_OP;
    if (limits) {
        return mathlimits(L, base, supn, subn, o, slant, shift);
    }
    mathmove(L, base.beg, base.end, 0, shift);
    return base;
}

// Whether an operator takes its scripts as limits here (KaTeX's
// supsub delegate)
static b32 mathoplimits(MathNode *op, MathOpt o)
{
    b32 d = o.style < MS_T;
    if (op->opname) {
        return op->always && (d || op->limits);
    }
    return op->limits && (d || op->always);
}

static MathBox mathaccent(MathLay *L, MathNode *n, MathOpt o, MathNode *supsub);
static MathBox mathbrace(MathLay *L, MathNode *n, MathOpt o, MathNode *supsub);

// TeX's rule 18 (KaTeX's supsub.ts)
static MathBox mathsupsub(MathLay *L, MathNode *n, MathOpt o)
{
    MathNode *bn = n->body;
    if (bn && bn->kind==MN_OP && mathoplimits(bn, o)) {
        return mathop(L, bn, n->sup, n->sub, o, 1);
    }
    if (bn && bn->kind==MN_ACCENT && bn->cls!=MAK_UNDER && mathischar(bn->body)) {
        return mathaccent(L, bn, o, n);
    }
    if (bn && bn->kind==MN_BRACE && !n->sub==!bn->flags) {
        return mathbrace(L, bn, o, n);
    }

    iz      beg  = L->len;
    MathBox base = mathbox(L, bn, o);
    b32     isch = bn && mathischar(bn);
    MathOpt so   = mathwithstyle(o, mathstylesup[o.style]);
    MathOpt bo   = mathwithstyle(o, mathstylesub[o.style]);
    MathBox sup = {}, sub = {};
    f32 supshift = 0, subshift = 0;
    if (n->sup) {
        sup = mathbox(L, n->sup, so);
        if (!isch) supshift = base.h - mathp(so, MP_SUPDROP);
    }
    if (n->sub) {
        sub = mathbox(L, n->sub, bo);
        if (!isch) subshift = base.d + mathp(bo, MP_SUBDROP);
    }
    f32 minsup = o.style==MS_D ? mathp(o, MP_SUP1)
               : mathcramped(o.style) ? mathp(o, MP_SUP3) : mathp(o, MP_SUP2);
    f32 xh = mathp(o, MP_XHEIGHT);
    if (n->sup && n->sub) {
        supshift = mathmax(supshift, mathmax(minsup, sup.d + .25f*xh));
        subshift = mathmax(subshift, mathp(o, MP_SUB2));
        f32 gap = 4 * mathp(o, MP_RULE);
        if ((supshift - sup.d) - (sub.h - subshift) < gap) {
            subshift = gap - (supshift - sup.d) + sub.h;
            f32 psi = .8f*xh - (supshift - sup.d);
            if (psi > 0) {
                supshift += psi;
                subshift -= psi;
            }
        }
    } else if (n->sub) {
        subshift = mathmax(subshift, mathmax(mathp(o, MP_SUB1), sub.h - .8f*xh));
    } else {
        supshift = mathmax(supshift, mathmax(minsup, sup.d + .25f*xh));
    }
    f32 space = .05f * o.size;  // \scriptspace
    f32 left  = base.sym ? -base.italic : 0;
    f32 w     = 0;
    f32 h     = base.h;
    f32 d     = base.d;
    if (n->sup) {
        mathmove(L, sup.beg, sup.end, base.w, -supshift);
        w = sup.w + space;
        h = mathmax(h, supshift + sup.h);
        d = mathmax(d, sup.d - supshift);
    }
    if (n->sub) {
        mathmove(L, sub.beg, sub.end, base.w + left, subshift);
        w = mathmax(w, sub.w + left + space);
        h = mathmax(h, sub.h - subshift);
        d = mathmax(d, subshift + sub.d);
    }
    i32 cls = base.rcls<MC_NONE ? base.rcls : MC_ORD;
    return mathjoin(L, beg, base.w + w, h, d, cls);
}

// A fraction's style: \dfrac's display and \tfrac's text whatever
// is around them, as TeX's \displaystyle and \textstyle (KaTeX's
// genfrac.ts wrapWithStyle)
static i32 mathfracstyle(i32 kind, i32 style)
{
    switch (kind) {
    case MFR_DFRAC: case MFR_DBINOM: case MFR_CFRAC: return MS_D;
    case MFR_TFRAC: case MFR_TBINOM:                 return MS_T;
    }
    return style;
}

// TeX's rule 15 (KaTeX's genfrac.ts)
static MathBox mathfrac(MathLay *L, MathNode *n, MathOpt outer)
{
    i32 kind  = n->flags;
    b32 bar   = kind!=MFR_BINOM && kind!=MFR_DBINOM && kind!=MFR_TBINOM
             && kind!=MFR_CHOOSE && kind!=MFR_ATOP && kind!=MFR_BRACE
             && kind!=MFR_BRACK;
    i32 left  = 0, right = 0;
    switch (kind) {
    case MFR_BINOM: case MFR_DBINOM: case MFR_TBINOM: case MFR_CHOOSE:
        left = '(';  right = ')'; break;
    case MFR_BRACE: left = '{';  right = '}'; break;
    case MFR_BRACK: left = '[';  right = ']'; break;
    }
    MathOpt o = mathwithstyle(outer, mathfracstyle(kind, outer.style));
    iz beg = L->len;

    // The delimiters' sizes
    f32 dsize = o.style<MS_T ? mathp(o, MP_DELIM1)
              : o.style>=MS_SS ? mathp(mathwithstyle(o, MS_S), MP_DELIM2)
              : mathp(o, MP_DELIM2);
    MathBox ld = mathdelimsized(L, o, left, dsize, 1);
    if (!left) ld.w = .12f * o.size;

    MathBox num = mathbox(L, n->body, mathwithstyle(o, mathstylenum[o.style]));
    if (kind == MFR_CFRAC) {
        num.h = mathmax(num.h, .85f*mathmult(o));
        num.d = mathmax(num.d, .35f*mathmult(o));
    }
    MathBox den = mathbox(L, n->body2, mathwithstyle(o, mathstyleden[o.style]));

    f32 rule  = bar ? mathp(o, MP_RULE) : 0;
    f32 space = bar ? rule : mathp(o, MP_RULE);
    f32 numshift, denshift, clear;
    if (o.style < MS_T) {
        numshift = mathp(o, MP_NUM1);
        clear    = bar ? 3*space : 7*space;
        denshift = mathp(o, MP_DENOM1);
    } else {
        numshift = bar ? mathp(o, MP_NUM2) : mathp(o, MP_NUM3);
        clear    = bar ? space : 3*space;
        denshift = mathp(o, MP_DENOM2);
    }
    f32 axis = mathp(o, MP_AXIS);
    if (!bar) {
        f32 c = (numshift - num.d) - (den.h - denshift);
        if (c < clear) {
            numshift += (clear - c)/2;
            denshift += (clear - c)/2;
        }
    } else {
        f32 c = (numshift - num.d) - (axis + rule/2);
        if (c < clear) numshift += clear - c;
        c = (axis - rule/2) - (den.h - denshift);
        if (c < clear) denshift += clear - c;
    }
    f32 W = mathmax(num.w, den.w);
    f32 x = ld.w;
    mathmove(L, num.beg, num.end, x + (W - num.w)/2, -numshift);
    mathmove(L, den.beg, den.end, x + (W - den.w)/2, denshift);
    if (bar) {
        mathrule(L, o, x, -(axis + rule/2), W, rule);
    }
    f32 h = mathmax(numshift + num.h, ld.h);
    f32 d = mathmax(denshift + den.d, ld.d);
    if (bar) h = mathmax(h, axis + rule/2);
    x += W;
    if (kind != MFR_CFRAC) {
        MathBox rd = mathdelimsized(L, o, right, dsize, 1);
        mathmove(L, rd.beg, rd.end, x, 0);
        x += right ? rd.w : .12f*o.size;
        h  = mathmax(h, rd.h);
        d  = mathmax(d, rd.d);
    }
    return mathjoin(L, beg, x, h, d, MC_ORD);
}

// A radical (KaTeX's sqrt.ts and its sqrtImage)
static MathBox mathsqrt(MathLay *L, MathNode *n, MathOpt o)
{
    iz  beg = L->len;
    f32 k   = mathmult(o);

    // The index first, so its items come first; placed at the end
    MathBox idx = {};
    if (n->sub) {
        MathOpt io = mathwithstyle(o, MS_SS);
        idx = mathbox(L, n->sub, io);
    }
    MathBox in = mathbox(L, n->body, mathwithstyle(o, mathstylecramp[o.style]));
    if (in.h == 0) in.h = mathp(o, MP_XHEIGHT);
    f32 theta = mathp(o, MP_RULE);
    f32 phi   = o.style<MS_T ? mathp(o, MP_XHEIGHT) : theta;
    f32 clear = theta + phi/4;
    f32 need  = (in.h + in.d + clear + theta) / k;  // in the style's ems

    // The surd: Main's, Size1 to Size4's, or a tall one built
    static f32 const sizes[] = {1.2f, 1.8f, 2.4f, 3.0f};
    i32 size = 0;  // 0 small, 1 to 4 large, 5 tall
    f32 tex  = 1;  // its height, from the bottom of the surd to the rule's top
    if (need >= 1) {
        size = 5;
        tex  = need;
        for (i32 i = 0; i < 4; i++) {
            if (sizes[i] > need) {
                size = i + 1;
                tex  = sizes[i];
                break;
            }
        }
    }
    f32 adv   = (size==0 ? .833f : size<5 ? 1.f : 1.056f) * k;
    f32 rw    = .04f * k;
    f32 img   = tex * k;
    f32 delim = img - rw;
    if (delim > in.h + in.d + clear) {
        clear = (clear + delim - in.h - in.d) / 2;
    }
    f32 shift = img - in.h - clear - rw;  // the surd's bottom below the baseline
    f32 top   = -(in.h + clear + rw);     // the rule's top, y down
    MathOpt g = o;
    if (size == 0) {
        MathItem *it = mathitem(L, g, MI_GLYPH);
        it->font = MF_MAIN;
        it->cp   = 0x221a;
        it->y    = top + .8f*k;
    } else if (size < 5) {
        i32 f = MF_SIZE1 + size - 1;
        MathMetric const *m = mathmetric(f, 0x221a);
        MathItem *it = mathitem(L, g, MI_GLYPH);
        it->font = f;
        it->cp   = 0x221a;
        it->y    = top + (m ? m->height : .85f)*k;
    } else {
        // ⎷ at the bottom, the corner at the top, a stem between
        MathMetric const *mb = mathmetric(MF_SIZE4, 0x23b7);
        MathMetric const *mc = mathmetric(MF_SIZE4, 0xe001);
        f32 bd = (mb ? mb->depth : .885f) * k;
        f32 bh = (mb ? mb->height : .915f) * k;
        f32 ch = (mc ? mc->height : .605f) * k;
        MathItem *it = mathitem(L, g, MI_GLYPH);
        it->font = MF_SIZE4;
        it->cp   = 0x23b7;
        it->y    = shift - bd;
        it = mathitem(L, g, MI_GLYPH);
        it->font = MF_SIZE4;
        it->cp   = 0xe001;
        it->y    = top + ch;
        f32 y0 = top + ch - .02f*k;
        f32 y1 = shift - bd - bh + .02f*k;
        if (y1 > y0) {
            mathrule(L, g, .702f*k, y0, .04f*k, y1 - y0);
        }
    }
    // The rule over the radicand, from the surd's top
    f32 rx = adv - .02f*k;
    mathrule(L, g, rx, top, in.w + adv - rx, rw);
    mathmove(L, in.beg, in.end, adv, 0);
    f32 w = adv + in.w;
    f32 h = -top + rw;
    f32 d = mathmax(in.d, shift);

    if (n->sub) {
        // Raised 60% of the radical's height less depth, with TeX's
        // \leftroot margins of 5mu and -10mu
        f32 lm = 5.f/18*k;
        f32 rm = -10.f/18*k;
        f32 up = .6f * (h - d);
        f32 iw = mathmax(0, lm + idx.w + rm);
        mathmove(L, idx.beg, idx.end, lm, -up);
        mathmove(L, idx.end, L->len, iw, 0);
        w += iw;
        h  = mathmax(h, up + idx.h);
    }
    return mathjoin(L, beg, w, h, d, MC_ORD);
}


// Accents, lines, braces and arrows

// An arrow cp from x0 to x1, its glyph's baseline at y: heads as glyphs,
// the shaft a column of one stretched between them
static void matharrow(MathLay *L, MathOpt o, i32 cp, f32 x0, f32 x1, f32 y)
{
    f32 k   = mathmult(o);
    MathMetric const *m = mathmetric(MF_MAIN, cp);
    f32 adv = (m ? m->width : 1) * k;
    f32 w   = x1 - x0;
    if (w <= adv*(cp==0x2194 || cp==0x21d4 ? 2 : 1) || cp=='=') {
        MathItem *it = mathitem(L, o, MI_STRETCH);
        it->mode = MZ_HCOL;
        it->font = MF_MAIN;
        it->cp   = cp;
        it->f    = .5f;
        it->x    = x0;
        it->y    = y;
        it->w    = w;
        if (w > adv) return;
        it->mode = MZ_FULL;
        f32 h = (m ? m->height : .5f) * k;
        f32 d = (m ? m->depth : 0) * k;
        it->y = y - h;
        it->h = h + d;
        if (cp != '=') {
            // A short arrow: its ink, from KaTeX's arrows' .522 em
            it->y = y - .511f*k;
            it->h = .522f * k;
        }
        return;
    }
    i32 left  = cp==0x2194 ? 0x2190 : cp==0x21d4 ? 0x21d0 : cp;
    i32 right = cp==0x2194 ? 0x2192 : cp==0x21d4 ? 0x21d2 : cp;
    b32 lhead = cp==0x2190 || cp==0x21d0 || cp==0x2194 || cp==0x21d4;
    b32 rhead = !lhead || cp==0x2194 || cp==0x21d4;
    f32 sx0 = x0, sx1 = x1;
    if (lhead) {
        MathItem *it = mathitem(L, o, MI_GLYPH);
        it->font = MF_MAIN;
        it->cp   = left;
        it->x    = x0;
        it->y    = y;
        sx0 = x0 + adv/2;
    }
    if (rhead) {
        MathItem *it = mathitem(L, o, MI_GLYPH);
        it->font = MF_MAIN;
        it->cp   = right;
        it->x    = x1 - adv;
        it->y    = y;
        sx1 = x1 - adv/2;
    }
    if (cp == 0x21a6) {
        // ↦'s bar at its tail, from Main's own
        MathItem *it = mathitem(L, o, MI_STRETCH);
        it->mode = MZ_HCOL;
        it->font = MF_MAIN;
        it->cp   = 0x21a6;
        it->f    = .02f;
        it->x    = x0;
        it->y    = y;
        it->w    = .04f * k;
        sx0 = x0 + .02f*k;
    }
    MathItem *it = mathitem(L, o, MI_STRETCH);
    it->mode = MZ_HCOL;
    it->font = MF_MAIN;
    it->cp   = lhead && !rhead ? left : right;
    it->f    = lhead && !rhead ? .75f : .25f;
    if (cp==0x2194 || cp==0x21d4) {
        it->cp = cp;
        it->f  = .5f;
    }
    it->x = sx0;
    it->y = y;
    it->w = sx1 - sx0;
}

static b32 mathshifty(MathNode *n)  // KaTeX's isShifty
{
    return n->cls==MAK_PLAIN || n->cls==MAK_WIDE;
}

// An accent over a base, or under it; with a supsub, its scripts set on
// the base's character as KaTeX does
static MathBox mathaccent(MathLay *L, MathNode *n, MathOpt o, MathNode *supsub)
{
    iz      beg = L->len;
    MathOpt c   = mathwithstyle(o, mathstylecramp[o.style]);
    f32     k   = mathmult(o);

    // The base: its box (the character, for a supsub)
    MathBox body = mathbox(L, n->body, c);
    f32 skew = 0;
    if (mathshifty(n) && mathischar(n->body)) {
        MathNode *e = mathbaseelem(n->body);
        iz mark = L->len;
        skew = mathsymnodebox(L, e, c).skew;
        L->len = mark;
    }
    f32 bw = body.w, bh = body.h;
    MathBox whole = body;
    if (supsub) {
        L->len = beg;
        MathNode t = *supsub;
        t.body = n->body;
        t.next = 0;
        whole  = mathsupsub(L, &t, o);
    }

    f32 h = whole.h;
    f32 d = whole.d;
    if (n->cls == MAK_UNDER) {
        f32 y = whole.d + .511f*k;
        matharrow(L, o, n->cp, 0, mathmax(bw, .888f*k), y);
        d = whole.d + .522f*k;
        bw = mathmax(bw, .888f*k);
    } else if (n->cls == MAK_ARROW) {
        f32 w = mathmax(bw, .888f*k);
        f32 y = -(bh + .011f*k);
        matharrow(L, o, n->cp, (bw - w)/2, (bw + w)/2, y);
        h = mathmax(h, bh + .522f*k);
    } else if (n->cls == MAK_WIDE) {
        // The largest of Main's and Size1 to Size4's that fits, past
        // which Size4's is stretched
        static i32 const fonts[] = {MF_MAIN, MF_SIZE1, MF_SIZE2, MF_SIZE3, MF_SIZE4};
        i32 f = MF_MAIN;
        for (i32 i = 0; i < 5; i++) {
            MathMetric const *m = mathmetric(fonts[i], n->cp);
            if (m && m->width*k <= bw*1.05f) f = fonts[i];
        }
        MathMetric const *m = mathmetric(f, n->cp);
        f32 aw = (m ? m->width : .5f) * k;
        // The glyph's ink sits in its top half: rest it on the base
        f32 ah = (m ? m->height : .7f) * k;
        f32 lo = ah * (f==MF_MAIN ? .765f : f==MF_SIZE4 ? .68f : .74f);
        f32 cx = bw/2 + skew;
        f32 y  = -(bh + .06f*k) + lo;   // the glyph's baseline
        MathItem *it = 0;
        if (bw > aw*1.05f && f==MF_SIZE4) {
            it = mathitem(L, o, MI_STRETCH);
            it->mode = MZ_FULL;
            it->x    = cx - bw/2;
            it->w    = bw;
            it->y    = y - ah;
            it->h    = ah - lo;
        } else {
            it = mathitem(L, o, MI_GLYPH);
            it->x = cx - aw/2;
            it->y = y;
        }
        it->font = f;
        it->cp   = n->cp;
        h = mathmax(h, -y + ah);
    } else {
        // A character accent, its clearance at most the x-height
        f32 clear = mathmin(bh, mathp(o, MP_XHEIGHT));
        f32 aw, ah, ad;
        f32 cx = bw/2 + skew;
        if (n->cp == 0x20d7) {
            // \vec: Main's has no width, its ink left of its pen
            aw = .471f*k;
            ah = .714f*k;
            ad = 0;
            MathItem *it = mathitem(L, o, MI_GLYPH);
            it->font = MF_MAIN;
            it->cp   = n->cp;
            it->x    = cx - aw/2 + aw;
            it->y    = -(bh - clear);
        } else {
            // Typewriter has KaTeX's metrics for combining accents
            // but not their glyphs, so a browser draws them from Main
            b32 comb = n->cp>=0x300 && n->cp<0x370;
            i32 font = n->textmode && o.tfam==MFC_TT && !comb ? MF_TT : MF_MAIN;
            MathBox a = mathglyph(L, o, font, n->cp, 1);
            aw = a.w;
            ah = a.h;
            ad = a.d;
            mathmove(L, a.beg, a.end, cx - aw/2, -(bh - clear + ad));
        }
        h = mathmax(h, bh - clear + ad + ah);
    }
    MathBox r = mathjoin(L, beg, mathmax(whole.w, bw), h, d, MC_ORD);
    return r;
}

// \overline and \underline (KaTeX's overline.ts and underline.ts)
static MathBox mathline(MathLay *L, MathNode *n, MathOpt o)
{
    iz  beg = L->len;
    f32 t   = mathp(o, MP_RULE);
    if (n->flags == 0) {
        MathBox in = mathbox(L, n->body, mathwithstyle(o, mathstylecramp[o.style]));
        mathrule(L, o, 0, -(in.h + 4*t), in.w, t);
        return mathjoin(L, beg, in.w, in.h + 5*t, in.d, MC_ORD);
    }
    MathBox in = mathbox(L, n->body, o);
    mathrule(L, o, 0, in.d + 3*t, in.w, t);
    return mathjoin(L, beg, in.w, in.h, in.d + 5*t, MC_ORD);
}

// \overbrace and \underbrace, with a label as a supsub gives it
static MathBox mathbrace(MathLay *L, MathNode *n, MathOpt o, MathNode *supsub)
{
    iz  beg  = L->len;
    b32 over = !n->flags;
    f32 k    = mathmult(o);
    MathOpt bo = mathwithstyle(o, MS_D);
    MathBox body = mathbox(L, n->body, bo);
    f32 W  = mathmax(body.w, 1.8f*k);
    f32 bx = (W - body.w) / 2;
    mathmove(L, body.beg, body.end, bx, 0);

    // Size4's brace pieces: ends, the middle's halves, bars between
    f32 pw  = .45f * k;
    f32 y   = over ? -(body.h + .1f*k + .213f*k) : body.d + .1f*k + .333f*k;
    i32 p0  = over ? 0xe150 : 0xe152;
    i32 p1  = over ? 0xe153 : 0xe151;
    i32 p2  = over ? 0xe152 : 0xe150;
    i32 p3  = over ? 0xe151 : 0xe153;
    f32 xs[] = {0, W/2 - pw, W/2, W - pw};
    i32 cps[] = {p0, p1, p2, p3};
    for (i32 i = 0; i < 4; i++) {
        MathItem *it = mathitem(L, o, MI_GLYPH);
        it->font = MF_SIZE4;
        it->cp   = cps[i];
        it->x    = xs[i];
        it->y    = y;
    }
    f32 bar = y - .12f*k;  // the pieces' bar: 0 to .12 over their baseline
    f32 lap = .01f * k;
    if (W/2 - 2*pw > 0) {
        mathrule(L, o, pw - lap, bar, W/2 - 2*pw + 2*lap, .12f*k);
        mathrule(L, o, W/2 + pw - lap, bar, W/2 - 2*pw + 2*lap, .12f*k);
    }
    f32 h = over ? -y + .333f*k : body.h;
    f32 d = over ? body.d : y + .213f*k;
    if (supsub) {
        MathNode *ln = over ? supsub->sup : supsub->sub;
        i32 st = over ? mathstylesup[o.style] : mathstylesub[o.style];
        MathBox lab = mathbox(L, ln, mathwithstyle(o, st));
        f32 W2 = mathmax(W, lab.w);
        f32 ly = over ? -(h + .2f*k + lab.d) : d + .2f*k + lab.h;
        mathmove(L, lab.beg, lab.end, (W2 - lab.w)/2, ly);
        mathmove(L, beg, lab.beg, (W2 - W)/2, 0);
        W = W2;
        if (over) {
            h = -ly + lab.h;
        } else {
            d = ly + lab.d;
        }
    }
    return mathjoin(L, beg, W, h, d, MC_ORD);
}

// An extensible arrow with labels (KaTeX's xArrow.ts)
static MathBox mathxarrow(MathLay *L, MathNode *n, MathOpt o)
{
    iz  beg  = L->len;
    f32 k    = mathmult(o);
    f32 axis = mathp(o, MP_AXIS);
    MathOpt so = mathwithstyle(o, mathstylesup[o.style]);
    MathOpt bo = mathwithstyle(o, mathstylesub[o.style]);
    MathBox up = mathbox(L, n->body, so);
    MathBox lo = {};
    if (n->body2) lo = mathbox(L, n->body2, bo);
    f32 upw = up.w + mathmult(so);
    f32 low = n->body2 ? lo.w + mathmult(bo) : 0;
    f32 minw = n->cp==0x21d2 || n->cp==0x21d0 ? 1.526f
             : n->cp==0x2194 || n->cp==0x21d4 ? 1.75f
             : n->cp=='=' ? .888f : n->cp==0x21a6 ? 1.5f : 1.469f;
    f32 W  = mathmax(minw*k, mathmax(upw, low));
    f32 ah = (n->cp=='=' ? .334f : n->cp==0x21d2 || n->cp==0x21d0 || n->cp==0x21d4 ? .56f : .522f) * k;
    f32 uy = -axis - ah/2 - .111f*k;
    if (up.d > .25f*k) uy -= up.d;
    mathmove(L, up.beg, up.end, (W - up.w)/2, uy);
    f32 h = -uy + up.h;
    f32 d = mathmax(0, -axis + ah/2);
    if (n->body2) {
        f32 ly = -axis + lo.h + ah/2 + .111f*k;
        mathmove(L, lo.beg, lo.end, (W - lo.w)/2, ly);
        d = mathmax(d, ly + lo.d);
    }
    matharrow(L, o, n->cp, 0, W, 0);
    return mathjoin(L, beg, W, h, d, MC_REL);
}


// Delimited groups, arrays and the rest

// \left ... \right, with any \middle between (KaTeX's leftright)
static MathBox mathleftright(MathLay *L, MathNode *n, MathOpt o)
{
    iz    beg  = L->len;
    Arena save = *L->scratch;
    Slice<MathBox> atoms = {};
    mathatoms(L, n->body, o, &atoms);
    f32 ih = 0, id = 0;
    for (iz i = 0; i < atoms.len; i++) {
        if (!atoms[i].middle) {
            ih = mathmax(ih, atoms[i].h);
            id = mathmax(id, atoms[i].d);
        }
    }
    for (iz i = 0; i < atoms.len; i++) {
        if (atoms[i].middle) {
            MathBox m = mathdelimaround(L, o, atoms[i].node->cp, ih, id);
            if (!atoms[i].node->cp) m.w = .12f * o.size;
            if (atoms[i].hidden) {
                L->len = m.beg;  // its items were the last laid out
                m.end  = m.beg;
            }
            m.lcls = m.rcls = MC_NONE;
            atoms[i] = m;
        }
    }
    MathBox row = mathrow(L, atoms, o, MC_OPEN, MC_CLOSE, 0);
    *L->scratch = save;

    MathBox l = mathdelimaround(L, o, n->cp, ih, id);
    if (!n->cp) l.w = .12f * o.size;
    mathmove(L, row.beg, l.beg, l.w, 0);
    MathBox r = mathdelimaround(L, o, n->cp2, ih, id);
    if (!n->cp2) r.w = .12f * o.size;
    mathmove(L, r.beg, r.end, l.w + row.w, 0);
    f32 h = mathmax(row.h, mathmax(l.h, r.h));
    f32 d = mathmax(row.d, mathmax(l.d, r.d));
    return mathjoin(L, beg, l.w + row.w + r.w, h, d, MC_INNER);
}

// An environment's table (KaTeX's environments/array.ts)
static MathBox matharray(MathLay *L, MathNode *n, MathOpt o)
{
    iz  beg  = L->len;
    f32 k    = mathmult(o);
    i32 nr   = n->rows, nc = n->cols;
    i32 cell = n->flags&MAF_DISPLAY ? MS_D : n->flags&MAF_SCRIPT ? MS_S : MS_T;
    MathOpt co = mathwithstyle(o, cell);
    f32 colsep = n->env==MENV_SMALL ? .2778f*.7f*o.size : .5f*k;
    f32 skip   = 1.2f * n->num * k;
    f32 strh   = .7f * skip;
    f32 strd   = .3f * skip;
    f32 jot    = .3f * k;
    f32 rw     = .04f * k;

    Arena    save  = *L->scratch;
    MathBox *boxes = alloc<MathBox>(L->scratch, (iz)nr*nc + 1);
    f32     *pos   = alloc<f32>(L->scratch, nr + 1);
    f32     *colw  = alloc<f32>(L->scratch, nc + 1);
    f32     *lines = alloc<f32>(L->scratch, 2*(nr + 1) + 1);  // \hline tops
    i32      nl    = 0;
    f32      total = 0;
    for (i32 r = 0; r <= nr; r++) {
        for (i32 i = 0; i < n->hlines[r]; i++) {
            total += i ? .25f*k : 0;
            lines[nl++] = total;
        }
        if (r == nr) break;
        f32 h = strh, d = strd;
        for (i32 c = 0; c < nc; c++) {
            MathNode *cn = n->cells[(iz)r*nc + c];
            MathBox   b  = cn ? mathhlist(L, mathinner(cn), co) : mathempty(L);
            boxes[(iz)r*nc + c] = b;
            h = mathmax(h, b.h);
            d = mathmax(d, b.d);
            colw[c] = mathmax(colw[c], b.w);
        }
        f32 gap = n->gaps ? n->gaps[r]*k : 0;
        if (gap > 0) {
            gap += strd;
            d    = mathmax(d, gap);
            gap  = 0;
        }
        if (n->flags&MAF_JOT && r<nr-1) d += jot;
        total += h;
        pos[r] = total;
        total += d + gap;
    }
    f32 offset = total/2 + mathp(o, MP_AXIS);

    // Columns, their gaps and the separators between them
    f32 x     = 0;
    b32 hskip = n->flags & MAF_HSKIP;
    for (i32 c = 0; c <= nc; c++) {
        for (i32 i = 0; i < n->seps[c]; i++) {
            if (i) x += .2f*k;
            mathrule(L, o, x - rw/2, -offset, rw, total);
        }
        if (c == nc) break;
        f32 pre = colsep, post = colsep;
        if (n->env == MENV_CASES) {
            pre  = 0;
            post = c==0 ? 1.f*k : 0;
        } else if (n->env == MENV_ALIGNED) {
            pre  = c%2==0 && c>0 ? 1.f*k : 0;
            post = 0;
        }
        if (c>0 || hskip) x += pre;
        for (i32 r = 0; r < nr; r++) {
            MathBox *b = boxes + (iz)r*nc + c;
            u8  a  = n->align[c];
            f32 dx = a=='l' ? 0 : a=='r' ? colw[c]-b->w : (colw[c]-b->w)/2;
            mathmove(L, b->beg, b->end, x + dx, pos[r] - offset);
        }
        x += colw[c];
        if (c<nc-1 || hskip) x += post;
    }
    for (i32 i = 0; i < nl; i++) {
        mathrule(L, o, 0, lines[i] - offset - rw, x, rw);
    }
    *L->scratch = save;
    return mathjoin(L, beg, x, offset, total - offset, MC_ORD);
}

// \fbox and \boxed, or a body struck through (KaTeX's enclose.ts)
static MathBox mathenclose(MathLay *L, MathNode *n, MathOpt o)
{
    iz  beg = L->len;
    f32 k   = mathmult(o);
    MathBox in = mathbox(L, n->body, o);
    if (n->flags == MEN_BOX) {
        f32 sep = .3f*k, rule = .04f*k;
        f32 w = in.w + 2*sep;
        f32 h = in.h + sep + rule;
        f32 d = in.d + sep + rule;
        mathmove(L, in.beg, in.end, sep, 0);
        mathrule(L, o, 0, -h, w, rule);
        mathrule(L, o, 0, d - rule, w, rule);
        mathrule(L, o, 0, -h, rule, h + d);
        mathrule(L, o, w - rule, -h, rule, h + d);
        return mathjoin(L, beg, w, h, d, MC_ORD);
    }
    b32 one = mathischar(n->body);
    f32 vpad = one ? .2f*k : 0;
    f32 hpad = .2f * k;
    f32 x0   = 0;
    f32 w    = one ? in.w : in.w + 2*hpad;
    if (!one) mathmove(L, in.beg, in.end, hpad, 0);
    f32 lw = w;
    f32 top = -(in.h + vpad), bot = in.d + vpad;
    for (i32 i = 0; i < 2; i++) {
        i32 bit = i ? MEN_BCANCEL : MEN_CANCEL;
        if (!(n->flags & bit)) continue;
        MathItem *it = mathitem(L, o, MI_LINE);
        it->size = .046f * k;
        it->x    = x0;
        it->w    = lw;
        it->y    = i ? top : bot;
        it->h    = i ? bot - top : top - bot;
    }
    return mathjoin(L, beg, w, mathmax(in.h, -top), mathmax(in.d, bot), MC_ORD);
}

// \overset, \underset and \stackrel: an operator with limits (KaTeX's
// mclass.ts), its class the base's if a Bin or Rel
static MathBox mathoverunder(MathLay *L, MathNode *n, MathOpt o)
{
    MathNode op = {};
    op.kind    = MN_OP;
    op.body    = n->body;
    op.limits  = 1;
    op.always  = 1;
    op.noshift = n->flags != 2;
    MathNode *sup = n->flags==1 ? 0 : n->body2;
    MathNode *sub = n->flags==1 ? n->body2 : 0;
    MathBox b = mathop(L, &op, sup, sub, o, 1);
    i32 cls = MC_ORD;
    if (n->flags == 2) {
        cls = MC_REL;
    } else {
        MathNode *a = n->body && n->body->kind==MN_GROUP ? n->body->body : n->body;
        if (a && a->kind==MN_SYM && (a->group==MG_BIN || a->group==MG_REL)) {
            cls = mathclass(a->group);
        }
    }
    return mathcls(b, cls);
}

static MathOpt mathtextopt(MathNode *n, MathOpt o)
{
    o.tfam    = n->font;
    o.tflags |= n->flags;
    return o;
}

static MathBox mathnode2box(MathLay *L, MathNode *n, MathOpt o)
{
    iz      beg = L->len;
    MathBox b   = {};
    if (L->full) {
        return mathempty(L);
    }
    switch (n->kind) {
    case MN_SYM:
        if (n->group == MG_SPACING) {
            b = mathspace(L, .25f * mathmult(o));
            break;
        }
        b = mathsymnodebox(L, n, o);
        break;
    case MN_GROUP:
        b = mathord(mathhlist(L, n->body, o));
        break;
    case MN_SUPSUB:
        b = mathsupsub(L, n, o);
        break;
    case MN_FRAC:
        b = mathfrac(L, n, o);
        break;
    case MN_SQRT:
        b = mathsqrt(L, n, o);
        break;
    case MN_OP:
        b = mathop(L, n, 0, 0, o, 0);
        break;
    case MN_LEFTRIGHT:
        b = mathleftright(L, n, o);
        break;
    case MN_MIDDLE:
        b = mathcls(mathdelimbig(L, o, n->cp, 1), MC_NONE);
        break;
    case MN_DELIM:
        b = mathcls(mathdelimbig(L, o, n->cp, (i32)n->num), n->cls);
        break;
    case MN_ACCENT:
        b = mathaccent(L, n, o, 0);
        break;
    case MN_LINE:
        b = mathline(L, n, o);
        break;
    case MN_BRACE:
        b = mathbrace(L, n, o, 0);
        break;
    case MN_XARROW:
        b = mathxarrow(L, n, o);
        break;
    case MN_ARRAY:
        b = matharray(L, n, o);
        break;
    case MN_FONT: {
        MathOpt f = o;
        f.font = n->font;
        if (n->flags || !n->body || n->body->next) {
            b = mathord(mathhlist(L, n->body, f));
        } else {
            b = mathnode2box(L, n->body, f);
        }
        break;
    }
    case MN_TEXT:
        b = mathord(mathhlist(L, mathinner(n->body), mathtextopt(n, o)));
        break;
    case MN_STYLE:
    case MN_COLOR:
    case MN_SIZING:
    case MN_CHOICE: {
        MathNode t = *n;
        t.next = 0;
        b = mathhlist(L, &t, o);
        break;
    }
    case MN_SPACE:
        b = mathspace(L, mathunits(o, n->num, n->flags));
        break;
    case MN_BREAK:
    case MN_CR:
        b = mathspace(L, 0);
        break;
    case MN_PHANTOM: {
        MathBox in = mathbox(L, n->body, o);
        L->len = beg;
        b = mathempty(L);
        b.w = n->flags==2 ? 0 : in.w;
        b.h = n->flags==1 ? 0 : in.h;
        b.d = n->flags==1 ? 0 : in.d;
        b.lcls = b.rcls = MC_ORD;
        break;
    }
    case MN_SMASH:
        b = mathord(mathbox(L, n->body, o));
        if (n->flags & 1) b.h = 0;
        if (n->flags & 2) b.d = 0;
        break;
    case MN_LAP: {
        b = mathord(mathbox(L, n->body, o));
        f32 dx = n->num<0 ? -b.w : n->num==0 ? -b.w/2 : 0;
        mathmove(L, b.beg, b.end, dx, 0);
        b.w = 0;
        break;
    }
    case MN_MCLASS: {
        b = mathhlist(L, mathinner(n->body), o);
        b = mathcls(b, n->cls);
        break;
    }
    case MN_ENCLOSE:
        b = mathenclose(L, n, o);
        break;
    case MN_RULE: {
        f32 w = mathunits(o, n->num,  n->flags & 3);
        f32 h = mathunits(o, n->num2, n->flags>>2 & 3);
        f32 r = mathunits(o, n->num3, n->flags>>4 & 3);
        if (w>0 && h>0) mathrule(L, o, 0, -(r + h), w, h);
        b = mathjoin(L, beg, mathmax(w, 0), h + r, -r, MC_ORD);
        break;
    }
    case MN_RAISE: {
        b = mathbox(L, n->body, o);
        f32 up = mathunits(o, n->num, n->flags);
        mathmove(L, b.beg, b.end, 0, -up);
        b = mathjoin(L, beg, b.w, b.h + up, b.d - up, MC_NONE);
        break;
    }
    case MN_OVERUNDER:
        b = mathoverunder(L, n, o);
        break;
    default:
        b = mathempty(L);
    }
    b.beg   = beg;
    b.end   = L->len;
    b.tight = mathtight(o.style);
    return b;
}


// The scene

// Atoms in a list, as mathatoms flattens it (each choice counted): at
// most one segment each
static iz mathcount(MathNode *n)
{
    iz c = 0;
    for (; n; n = n->next) {
        switch (n->kind) {
        case MN_COLOR:
        case MN_STYLE:
        case MN_SIZING:
            c += mathcount(n->body);
            break;
        case MN_CHOICE: {
            MathNode *g[] = {n->body, n->body2, n->sup, n->sub};
            for (i32 i = 0; i < countof(g); i++) {
                c += mathcount(g[i] && g[i]->kind==MN_GROUP ? g[i]->body : g[i]);
            }
        } break;
        case MN_PHANTOM:
            if (!n->flags) {
                MathNode *b = n->body;
                c += mathcount(b && b->kind==MN_GROUP ? b->body : b);
                break;
            }
            c++;
            break;
        default:
            c++;
        }
    }
    return c;
}

// The bytes of perm mathlayout takes for tree's scene, at most
static iz mathroom(MathTree t)
{
    iz cap   = t.cost + 16;
    iz nsegs = mathcount(t.root) + 2;
    return cap*(iz)sizeof(MathItem) + nsegs*(iz)sizeof(MathSeg) + 256;
}

// Lay out a parsed formula. Measure gives the advance of characters no
// KaTeX font has, in ems at size 1; scratch, MATH_LAYOUTROOM of it, holds
// the lists' atoms.
static MathScene mathlayout(Arena *perm, MathTree t, MathMeasure *measure, Arena scratch)
{
    MathScene s = {};
    if (t.why.len) {
        s.why = t.why;
        return s;
    }
    iz cap   = t.cost + 16;
    iz nsegs = mathcount(t.root) + 2;
    if (!fits(perm, mathroom(t)-1) || !fits(&scratch, MATH_LAYOUTROOM-1)) {
        s.why = "too long";
        return s;
    }
    MathLay L = {};
    L.items   = alloc<MathItem>(perm, cap);
    L.cap     = cap;
    L.measure = measure;
    L.scratch = &scratch;

    MathOpt o = {};
    o.style = t.display ? MS_D : MS_T;
    o.size  = 1;
    o.tfam  = MFC_RM;

    MathBreaks br = {};
    br.segs = alloc<MathSeg>(perm, nsegs);
    br.cap  = nsegs;
    Slice<MathBox> atoms = {};
    mathatoms(&L, t.root, o, &atoms);
    MathOpt glue = o;
    if (t.root && !t.root->next && t.root->kind==MN_STYLE) {
        glue = mathwithstyle(o, t.root->style);
    }
    MathBox box = mathrow(&L, atoms, glue, MC_EDGE, MC_EDGE, &br);

    s.items = L.items;
    s.w     = box.w;
    s.h     = box.h;
    s.d     = box.d;
    s.segs  = br.segs;
    s.nsegs = br.len;
    if (!t.display) {
        if (!s.nsegs) {
            s.segs[0] = {};
            s.nsegs   = 1;
        }
    } else {
        // Lines from each \\, centered and stacked, as one segment
        f32 W = 0, y = 0, h = 0, d = 0;
        iz  first = 0;
        b32 any   = 0;
        for (iz i = 0; i < br.len; i++) {
            if (!br.segs[i].brk && i+1<br.len) continue;
            MathSeg a = br.segs[first], z = br.segs[i];
            f32 lw = z.x + z.w - a.x;
            W = mathmax(W, lw);
            first = i + 1;
        }
        first = 0;
        for (iz i = 0; i < br.len; i++) {
            if (!br.segs[i].brk && i+1<br.len) continue;
            MathSeg a = br.segs[first], z = br.segs[i];
            f32 lh = 0, ld = 0;
            for (iz j = first; j <= i; j++) {
                lh = mathmax(lh, br.segs[j].h);
                ld = mathmax(ld, br.segs[j].d);
            }
            f32 lw = z.x + z.w - a.x;
            if (any) {
                y += mathmax(1.2f, d + lh + .1f);
            } else {
                h = lh;
            }
            mathmove(&L, a.beg, z.end, (W - lw)/2 - a.x, y);
            d = ld;
            any = 1;
            first = i + 1;
        }
        s.w = any ? W : box.w;
        s.h = any ? h : box.h;
        s.d = any ? y + d : box.d;
        s.segs[0] = {0, L.len, 0, s.w, s.h, s.d, 0, 0};
        s.nsegs   = 1;
    }

    if (t.tag) {
        MathBox tb = mathnode2box(&L, t.tag, mathwithstyle(o, MS_T));
        s.tagbeg = tb.beg;
        s.tagend = tb.end;
        s.tagw   = tb.w;
        s.tagh   = tb.h;
        s.tagd   = tb.d;
    }
    if (L.full) {
        s = {};
        s.why = "too long";
        return s;
    }
    s.len = L.len;
    if (!t.tag) s.tagbeg = s.tagend = s.len;
    // The main items end where the tag's begin
    if (t.tag) {
        for (iz i = 0; i < s.nsegs; i++) {
            if (s.segs[i].end > s.tagbeg) s.segs[i].end = s.tagbeg;
        }
    }
    // Negative space (\!) can make a box narrower than nothing: it takes
    // no room then, its ink where it falls, so a run is never negative
    s.w    = mathmax(s.w, 0);
    s.tagw = mathmax(s.tagw, 0);
    for (iz i = 0; i < s.nsegs; i++) {
        s.segs[i].w = mathmax(s.segs[i].w, 0);
    }
    return s;
}

// A scene as text, for tests: its box, segments and items, to 3 places
static void mathprintnum(Buf *b, f32 v)
{
    i64 n = (i64)(v*1000 + (v<0 ? -.5f : .5f));
    if (n < 0) {
        putbyte(b, '-');
        n = -n;
    }
    print(b, n/1000);
    if (n % 1000) {
        putbyte(b, '.');
        i64 f = n % 1000;
        u8 dg[3] = {(u8)('0'+f/100), (u8)('0'+f/10%10), (u8)('0'+f%10)};
        iz len = dg[2]!='0' ? 3 : dg[1]!='0' ? 2 : 1;
        print(b, {dg, len});
    }
}

static Str mathscenestr(Arena *a, MathScene s)
{
    Buf b = Buf(a);
    if (s.why.len) {
        print(&b, "why ");
        print(&b, s.why);
        return {b.data, b.len};
    }
    print(&b, "box ");
    mathprintnum(&b, s.w);  putbyte(&b, ' ');
    mathprintnum(&b, s.h);  putbyte(&b, ' ');
    mathprintnum(&b, s.d);
    for (iz i = 0; i < s.nsegs; i++) {
        MathSeg *g = s.segs + i;
        print(&b, "\nseg ");
        print(&b, (i64)g->beg); putbyte(&b, '-'); print(&b, (i64)g->end);
        putbyte(&b, ' '); mathprintnum(&b, g->x);
        putbyte(&b, ' '); mathprintnum(&b, g->w);
        if (g->gap != 0) { print(&b, " gap "); mathprintnum(&b, g->gap); }
        if (g->brk) print(&b, " brk");
    }
    static char const kinds[] = "GRSTL";
    for (iz i = 0; i < s.len; i++) {
        MathItem *it = s.items + i;
        if (i == s.tagbeg) print(&b, "\ntag");
        putbyte(&b, '\n');
        putbyte(&b, (u8)kinds[it->kind]);
        if (it->kind==MI_GLYPH || it->kind==MI_STRETCH || it->kind==MI_TEXT) {
            putbyte(&b, ' ');
            print(&b, it->kind==MI_TEXT ? Str("text") : mathfontnames[it->font]);
            print(&b, " U+");
            printhex(&b, (u64)it->cp, 4);
        }
        putbyte(&b, ' '); mathprintnum(&b, it->x);
        putbyte(&b, ' '); mathprintnum(&b, it->y);
        if (it->kind != MI_GLYPH && it->kind != MI_TEXT) {
            putbyte(&b, ' '); mathprintnum(&b, it->w);
            putbyte(&b, ' '); mathprintnum(&b, it->h);
        }
        if (it->size != 1) {
            print(&b, " @");
            mathprintnum(&b, it->size);
        }
        if (it->kind == MI_STRETCH) {
            static char const *const modes[] = {"full", "vmid", "hcol"};
            putbyte(&b, ' ');
            print(&b, Str{(u8 *)modes[it->mode], it->mode==0 ? 4 : 4});
        }
    }
    return {b.data, b.len};
}
