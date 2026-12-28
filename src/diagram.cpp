// Diagrams from Mermaid source
//
// Two stages, as chart.cpp's: parse a diagram's source into a Diagram,
// or a reason it isn't drawn here (diagramparse); and lay it out at a
// width, as a scene of chart.cpp's items (diagramscene). Flowcharts,
// sequence, state, class and entity relationship diagrams, mindmaps, Sankey
// diagrams, git graphs, pies, Gantt charts and XY charts are drawn. Every
// other kind says by name that it isn't.
//
// The parsers take what Mermaid's do, and more where the meaning is
// plain: the first keyword in any case, a label for a name with spaces
// (participant Web App as ...), PlantUML's order of the two ("Web App" as
// WA), a label where a name is meant, a missing last end or a stray one,
// a ; in a message's text, full-width colons, <-> and its like; in a
// flowchart brackets and quotes within a label, -> and its like, a link's
// text after a colon, comments after a statement, and a box called end;
// and in the others names of several words, Name<T> for a class, a type
// as decimal(10,2), a relation without its role, in a Sankey diagram any
// letters, a unit and a title, in an XY chart its statements in any order,
// values with a unit, and none where one is missing, and in a git graph git's
// own words (switch, checkout -b, commit -m) and a commit named by its
// message, its tag or how its hash begins. A statement they can't read is a
// reason, with its line's number, not a diagram that leaves something out
// unsaid.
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
// whole diagram is much larger for that.
//
// Flowcharts, states, classes and entities are boxes and links, maybe in
// groups: a state diagram's composites, a class diagram's namespaces. The
// boxes are as large as their text, their table's rows or their links'
// heads ask for, and graph.cpp places them, the groups around them and the
// links between them, with room for what stands beside a box or a link's end
// (boxlayout). One too wide for its room is laid out again (boxbest): with
// its ranks no wider than that, in more rows, with its text wrapped sooner,
// then turned, to run down the page for across it. The one that can be drawn
// the largest is taken, and drawn smaller if it must be.
//
// A mindmap runs from left to right, the topics under one in a column
// beside it (mindlayout). A Sankey diagram's nodes are bars in columns, each
// as high as what flows through it, and sankey.cpp has where they are; here
// are how far apart the columns stand, the labels between them, and what the
// mouse can point at (sankeylayout). A git graph has a row for each branch,
// and a column for each commit, as wide as its label asks for (ggplan). One
// that runs down or up the page, or is too wide for its room, is a log: a
// row for each commit, its text right of all branches. Pies, Gantt charts and
// XY charts are chart.cpp's to draw: what is parsed is written as the
// Vega-Lite spec of a chart.
//
// Lines are cut where text stands over them, not covered, as what a
// diagram is drawn on isn't of one color.
//
// Free of ImGui and os_*, without libm, and with nothing static that
// changes, as chart.cpp is, whose items, measure, reasons and checked
// allocations it shares: the unit tests and the fuzzer include it. What
// a source may ask for is bounded (DG_*, XY_*, GG_*), and room for it is
// checked first, so too much is a reason ("too large to draw"), never an
// exit.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    DG_SRCMAX  = 50000,  // bytes of source, Mermaid's own default
    DG_LINEMAX = 32,     // lines a label asks for, the rest dropped
    DG_PARTMAX = 100,    // a sequence's participants, and its boxes
    DG_ROWMAX  = 1000,   // its messages, notes, activations, blocks' edges
    DG_BOXMAX  = 500,    // the boxes of any other diagram, its notes, topics,
                         // slices, tasks and sections, or its nodes
    DG_LINKMAX = 1000,   // the links between them, or flows
    DG_GRPMAX  = 100,    // and the groups around them
    DG_ROWSMAX = 4000,   // the rows of all its tables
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

// Boxes and the links between them, which graph.cpp lays out

enum : i32 {      // a box's shape
    BXS_RECT,
    BXS_ROUND,    // its corners
    BXS_STADIUM,  // its ends
    BXS_FRAMED,   // a second line at each side
    BXS_CYLINDER,
    BXS_CIRCLE,
    BXS_RING,     // a circle in a circle
    BXS_DIAMOND,
    BXS_HEXAGON,
    BXS_RIGHT,    // a parallelogram, leaning right
    BXS_LEFT,
    BXS_WIDEFOOT, // a trapezoid, the longer side below
    BXS_WIDEHEAD, //   and above
    BXS_FLAG,     // its left side notched
    BXS_BARE,     // just its text
    BXS_TABLE,    // with rows of text under its own
    BXS_NOTE,     // a note by itself
    BXS_BAR,      // a fork's or join's bar, without text, as are
    BXS_DOT,      //   a disk
    BXS_STOP,     //   and one in a circle
};
enum : i32 { BXL_SOLID, BXL_THICK, BXL_DOTTED, BXL_HIDDEN };  // a link's line
enum : i32 {      // and its ends
    BXH_NONE,
    BXH_ARROW,
    BXH_CROSS,
    BXH_CIRCLE,
    BXH_OPEN,     // an arrow of two lines
    BXH_TRIANGLE, // hollow, as are
    BXH_DIAMOND,  //   a diamond
    BXH_BALL,     //   and a circle
    BXH_FULL,     // a diamond, filled
    BXH_ONE,      // how many of an entity: one,
    BXH_MAYBE,    //   one or none,
    BXH_SOME,     //   one or more,
    BXH_ANY,      //   any number,
    BXH_MANY,     //   or many, which may be either
    BXH_KINDS
};

struct BoxLook {     // what its author asked of how it looks
    DgTint tint;
    b32    heavy;    // its outline
    b32    dashed;
};

enum : i32 { BX_CELLS = 4 };

struct BoxRow {      // of a table
    Str cell[BX_CELLS];
    b32 rule;        // a line goes above it
    b32 slant;       // for what is abstract
    b32 under;       // underlined, for what is static
};

struct BoxNode {
    Str     label;   // lines, \n between them
    Str     above;   // in a table: smaller, over that
    i32     shape;   // BXS_*
    i32     group;   // what it is in, or -1
    BoxLook look;
    BoxRow *rows;    // a table's
    i32     nrows;
    b32     round;   // a table's corners, without a header: a state's
};

struct BoxNote {     // beside a box or a group
    Str label;
    i32 on;          // a box, or ~group
    b32 left;        // of it, or above where links run across
};

struct BoxGroup {
    Str     label;
    i32     parent;  // of a lower index, or -1
    i32     dir;     // GD_*
    BoxLook look;
};

struct BoxLink {
    i32 from, to;    // a box, or ~group
    i32 line;        // BXL_*
    i32 head0;       // BXH_*, at from and at to
    i32 head1;
    i32 minlen;      // how many ranks on it leads, at least
    Str label;
    Str text0;       // beside its ends
    Str text1;
};

// A topic of a mindmap, after the one that it is under.
struct MindNode {
    Str label;
    i32 parent;  // or -1
    i32 depth;
    i32 branch;  // which under its first one it is in, or -1 for that
    i32 shape;   // BXS_*, BXS_BARE if it has no brackets
    b32 inner;   // has others under it
};

// A node of a Sankey diagram.
struct SankeyNode {
    Str    label;
    Str    value;  // shown under it: the more of these two, or null data
    Str    tip;    // its readout
    i32    nin;    // flows to it, and from it
    i32    nout;
    f64    in;     // what they add up to
    f64    out;
    i32    col;
    DgTint tint;   // what color it was asked to have
    b32    gray;   //   and that is none
};

struct SankeyFlow {
    i32 from, to;
    f64 v;
    Str tip;
};

enum : i32 {   // what color a flow has
    SKC_BLEND,    // from its first node's to its other's
    SKC_FROM,     // the first one's
    SKC_TO,       // the other's
    SKC_ALL,      // the one asked for
};

struct Sankey {
    SankeyNode *nodes;
    i32         nnodes;
    SankeyFlow *flows;
    i32         nflows;
    i32         ncols;
    i32         color;  // SKC_*
    DgTint      tint;   // of SKC_ALL
};

enum : i32 { GGC_COMMIT, GGC_MERGE, GGC_PICK };         // what a commit is
enum : i32 { GGL_NORMAL, GGL_REVERSE, GGL_HIGHLIGHT };  // and its type

struct GgCommit {
    i32 kind;     // GGC_*
    i32 type;     // GGL_*
    i32 branch;
    i32 row;      // among all commits and branches, in the order they were made
    i32 parent;   // the commit before it, or -1
    i32 other;    // the last commit of what it merges, or what it was picked
                  // from, or -1
    i32 merged;   // the branch it merges, or -1
    Str id;       // short, as git has it; a cherry-pick's is its source's
    Str label;    // its message
    Str says;     // what a log has for it if that is none of its own: merge X
    i32 tag;      // the first of its tags
    i32 ntags;
    Str tip;      // its readout
};

struct GgBranch {
    Str name;
    i32 row;
    i32 end;      // the last row that has a use for its line
    i32 base;     // the commit it begins at, or -1
    i32 from;     // the branch it was made on, or -1
    i32 first;    // its own first and last commit, or -1
    i32 last;
    i32 merge;    // the last commit that merges it, or -1
    b32 over;     // that is the end of it
    i32 color;
    f64 order;
    Str tip;
};

struct GitGraph {
    GgCommit *commits;
    i32       ncommits;
    GgBranch *branches;
    i32       nbranches;
    Str      *tags;
    i32       ntags;
    i32       dir;       // GD_LR, GD_TB or GD_BT
    b32       apart;     // no two branches may share a row
    b32       parallel;  // a commit is next to its parents, whatever comes between
    b32       names;     // the branches' are shown
    b32       labels;    // and the commits' ids and messages
};

struct Diagram {
    Str       title;
    Str       name;     // accessible name
    i32       dir;      // of what is boxes and links: GD_*
    BoxNode  *nodes;
    i32       nnodes;
    BoxGroup *groups;
    i32       ngroups;
    BoxLink  *links;
    i32       nlinks;
    BoxNote  *notes;
    i32       nnotes;
    SeqPart  *parts;    // a sequence's
    i32       nparts;
    SeqBox   *boxes;
    i32       nboxes;
    SeqEvent *events;
    i32       nevents;
    MindNode *mind;     // a mindmap's
    i32       nmind;
    Sankey   *sankey;
    GitGraph *git;
    iz        textlen;  // bytes of all its text
    Str       spec;     // instead of all these: the Vega-Lite spec of a chart
};


// Text

struct DgEntity {
    Str name;
    i32 c;
};
static DgEntity const dgentities[] = {
    {"amp",     '&'},    {"lt",      '<'},    {"gt",      '>'},
    {"quot",    '"'},    {"apos",    '\''},   {"nbsp",    0xa0},
    {"lpar",    '('},    {"rpar",    ')'},    {"lbrack",  '['},
    {"rbrack",  ']'},    {"lsqb",    '['},    {"rsqb",    ']'},
    {"lbrace",  '{'},    {"rbrace",  '}'},    {"lcub",    '{'},
    {"rcub",    '}'},    {"vert",    '|'},    {"num",     '#'},
    {"semi",    ';'},    {"colon",   ':'},    {"comma",   ','},
    {"percnt",  '%'},    {"emsp",    ' '},    {"ensp",    ' '},
    {"cent",    0xa2},   {"pound",   0xa3},   {"yen",     0xa5},
    {"sect",    0xa7},   {"copy",    0xa9},   {"laquo",   0xab},
    {"reg",     0xae},   {"deg",     0xb0},   {"plusmn",  0xb1},
    {"micro",   0xb5},   {"para",    0xb6},   {"middot",  0xb7},
    {"raquo",   0xbb},   {"frac14",  0xbc},   {"frac12",  0xbd},
    {"frac34",  0xbe},   {"times",   0xd7},   {"divide",  0xf7},
    {"Delta",   0x394},  {"Pi",      0x3a0},  {"Sigma",   0x3a3},
    {"Phi",     0x3a6},  {"Omega",   0x3a9},  {"alpha",   0x3b1},
    {"beta",    0x3b2},  {"gamma",   0x3b3},  {"delta",   0x3b4},
    {"epsilon", 0x3b5},  {"eta",     0x3b7},  {"theta",   0x3b8},
    {"lambda",  0x3bb},  {"mu",      0x3bc},  {"pi",      0x3c0},
    {"rho",     0x3c1},  {"sigma",   0x3c3},  {"tau",     0x3c4},
    {"phi",     0x3c6},  {"psi",     0x3c8},  {"omega",   0x3c9},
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

// Whether s ends in an entity, so that the ; there is its.
static b32 dgentityends(Str s)
{
    iz i = s.len - 1;
    for (; i>0 && s.len-i<12 && s[i]!='&' && s[i]!='#'; i--) {}
    return i>=0 && (s[i]=='&' || s[i]=='#') && dgentity(cuthead(s, i)).len==s.len-i;
}

// Make no-break spaces and those of other widths ones as wide in bytes:
// Mermaid has them for blanks, and no function here does.
static void dgblanks(Str s)
{
    for (iz i = 0; i < s.len;) {
        iz  beg   = i;
        i32 c     = utf8decode(s, &i);
        b32 blank = c==0xa0 || (c>=0x2000 && c<=0x200a) || c==0x202f || c==0x205f || c==0x3000;
        for (; blank && beg<i; beg++) {
            s[beg] = ' ';
        }
    }
}

// The length of the line break s starts with, <br>, <br/> or </br>, or 0.
// In a box a rule, <hr>, is one too.
static iz dgbreak(Str s, b32 box)
{
    iz i = 1;
    i += i<s.len && s[i]=='/';
    Str name = takehead(cuthead(s, i), s.len-i<2 ? s.len-i : 2);
    if (!equalfold(name, "br") && !(box && equalfold(name, "hr"))) {
        return 0;
    }
    for (i += 2; i<s.len && (s[i]==' ' || s[i]=='/'); i++) {}
    return i<s.len && s[i]=='>' ? i+1 : 0;
}

enum : i32 {
    DGH_SUP   = 1,
    DGH_IMG   = 2,  // which has no other to close it
    DGH_LINES = 4,  // each is on lines of its own
    DGH_BOX   = 8,  // only in a box, whose label is HTML to Mermaid: a
                    //   message is as likely about them
};
static struct { Str name; i32 how; } const dgtags[] = {
    {"b",      0},                 {"i",      0},                 {"u",      0},
    {"s",      0},                 {"em",     0},                 {"kbd",    0},
    {"sub",    0},                 {"sup",    DGH_SUP},           {"code",   0},
    {"font",   0},                 {"mark",   0},                 {"span",   0},
    {"small",  0},                 {"strong", 0},                 {"p",      DGH_LINES},
    {"div",    DGH_LINES},         {"pre",    DGH_LINES},         {"center", DGH_LINES},
    {"a",      DGH_BOX},           {"tt",     DGH_BOX},           {"big",    DGH_BOX},
    {"del",    DGH_BOX},           {"ins",    DGH_BOX},           {"strike", DGH_BOX},
    {"img",    DGH_BOX|DGH_IMG},   {"ul",     DGH_BOX|DGH_LINES}, {"ol",     DGH_BOX|DGH_LINES},
    {"li",     DGH_BOX|DGH_LINES}, {"table",  DGH_BOX|DGH_LINES}, {"tr",     DGH_BOX|DGH_LINES},
    {"th",     DGH_BOX|DGH_LINES}, {"td",     DGH_BOX|DGH_LINES}, {"h1",     DGH_BOX|DGH_LINES},
    {"h2",     DGH_BOX|DGH_LINES}, {"h3",     DGH_BOX|DGH_LINES}, {"h4",     DGH_BOX|DGH_LINES},
    {"h5",     DGH_BOX|DGH_LINES}, {"h6",     DGH_BOX|DGH_LINES},
};

// An HTML tag at the start of some text, one that only styles it, or an
// image.
struct DgTag {
    i32 name;   // in dgtags
    i32 how;    // DGH_*
    b32 close;
    iz  len;    // 0: none
};

static DgTag dgtag(Str s, b32 box)
{
    DgTag r = {};
    r.close = s.len>1 && s[1]=='/';
    iz beg  = 1 + r.close;
    iz end  = beg;
    for (; end<s.len && end<beg+8 && alnum(s[end]); end++) {}
    b32 known = 0;
    for (i32 i = 0; !known && i<countof(dgtags); i++) {
        r.name = i;
        r.how  = dgtags[i].how;
        known  = end>beg && (box || !(r.how & DGH_BOX)) &&
                 equalfold(dgtags[i].name, span(s.data+beg, s.data+end));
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

// Whether what a <sup> before s raises is an exponent, not a 1st's st or a
// mark: a number, or one letter.
static b32 dgpower(Str s)
{
    u8  a    = s.len>0 ? s[0] : 0;
    u8  b    = s.len>1 ? s[1] : 0;
    b32 sign = a=='-' || a=='+' || startswith(s, "\xe2\x88\x92") || startswith(s, "&minus;");
    return digit(a) || sign || (letter(a) && !letter(b));
}

// A run of *s or _s, which may begin or end Markdown's emphasis.
struct DgStar {
    iz  run;    // how many there are
    iz  len;    // the same, or 0: it does neither, as in snake_case
    b32 opens;
    b32 closes;
};

static DgStar dgstar(Str s, iz i)
{
    DgStar r = {};
    u8     c = s[i];
    iz     n = 0;
    for (; i+n<s.len && s[i+n]==c; n++) {}
    b32 first = !i || (i>1 && s[i-2]=='\\' && s[i-1]=='n');  // on its line
    u8  a     = first ? ' ' : s[i-1];
    u8  b     = i+n<s.len ? s[i+n] : ' ';
    b32 worda = alnum(a) || (a>=0x80 && c=='_');  // not all scripts have blanks
    b32 wordb = alnum(b) || (b>=0x80 && c=='_');
    r.run = n;
    if ((c=='*' || c=='_') && n<4 && !(worda && wordb)) {
        r.opens  = !whitespace(b) && !worda;
        r.closes = !whitespace(a) && !wordb;
        r.len    = r.opens || r.closes ? n : 0;
    }
    return r;
}

// The end of the `code` or $$math$$ that begins at i, or i. Markdown leaves
// both as they are.
static iz dgraw(Str s, iz i)
{
    Str rest = cuthead(s, i);
    Str q    = s[i]=='`' ? Str("`") : startswith(rest, "$$") ? Str("$$") : Str();
    iz  n    = q.len ? find(cuthead(rest, q.len), q) : -1;
    return n<0 ? i : i + n + 2*q.len;
}

// The length of the Font Awesome icon s starts with, fa:fa-car, or 0.
static iz dgicon(Str s)
{
    iz i = 2;
    if (!startswith(s, "fa")) {
        return 0;
    }
    i += i<s.len && cpin("bklrs", s[i]);
    if (!startswith(cuthead(s, i<s.len ? i : s.len), ":fa-")) {
        return 0;
    }
    iz beg = i + 4;
    for (i = beg; i<s.len && (alnum(s[i]) || s[i]=='-' || s[i]=='_'); i++) {}
    return i>beg ? i : 0;
}

enum : i32 {          // how a label is written
    DGT_QUOTES = 1,   // in quotes, maybe, and backquotes in those
    DGT_BOX    = 2,   // as a flowchart's, which knows icons, and Markdown
                      //   in backquotes
    DGT_MARKED = 4,   // in Markdown without those, too
    DGT_FOLDED = 8,   // over several lines that are one
};

// A label as it is shown: entities resolved, <br> and \n made lines, tags
// in pairs that only style text dropped (so <id> stays), with a ^ for an
// exponent's, blanks run together, and lines trimmed; at most DG_LINEMAX of
// them, the last then ending in an ellipsis. A \n is text in a path, in
// code, by quotes or by another escape beside it, in $$math$$, and alone at
// the end. how is DGT_*: without the quotes around it, and backquotes in
// those (a Markdown string); with emphasis in that dropped, and icons but
// for one alone, which has its name (car). s is valid UTF-8. In perm, or
// null data when perm hasn't the room.
static Str dgtext(Arena *perm, Str s, i32 how)
{
    s = trim(s);
    b32 md  = how & DGT_MARKED;
    b32 box = how & DGT_BOX;
    if (how&DGT_QUOTES && (dgquoted(s, '"') || dgquoted(s, '\''))) {
        s = trim(cuttail(cuthead(s, 1), 1));
        if (dgquoted(s, '`')) {
            s  = trim(cuttail(cuthead(s, 1), 1));
            md = box;
        }
    }

    // Tags go in pairs: where each one first opens and last closes. So do
    // runs of a Markdown string's *s and _s, each length for itself.
    iz first[countof(dgtags)];
    iz last [countof(dgtags)];
    iz mfirst[8];
    iz mlast [8];
    for (i32 k = 0; k < countof(dgtags); k++) {
        first[k] = s.len;
        last[k]  = -1;
    }
    for (i32 k = 0; k < countof(mfirst); k++) {
        mfirst[k] = s.len;
        mlast[k]  = -1;
    }
    for (iz i = 0, raw = 0; i < s.len; i++) {
        DgTag t = s[i]=='<' ? dgtag(cuthead(s, i), box) : DgTag{};
        raw = md && i>=raw ? dgraw(s, i) : raw;
        if (t.len && t.close) {
            last[t.name] = i;
        } else if (t.len && first[t.name]==s.len) {
            first[t.name] = i;
        } else if (md && i>=raw && (s[i]=='*' || s[i]=='_')) {
            DgStar m = dgstar(s, i);
            iz     k = m.len + 4*(s[i]=='_');
            mfirst[k] = m.opens && i<mfirst[k] ? i : mfirst[k];
            mlast[k]  = m.closes ? i : mlast[k];
            i += m.run - 1;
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
    iz     raw   = 0;  // up to there *s and _s are text
    Str    icon  = {};
    for (iz i = 0; i < s.len;) {
        Str    rest = cuthead(s, i);
        DgChar e    = {};
        raw = md && i>=raw ? dgraw(s, i) : raw;
        if (md && i>=raw && (s[i]=='*' || s[i]=='_')) {
            DgStar t = dgstar(s, i);
            iz     k = t.len + 4*(s[i]=='_');
            raw = i + t.run;
            if (t.len && ((t.opens && mlast[k]>i) || (t.closes && mfirst[k]<i))) {
                i = raw;
                continue;
            }
        } else if (box && s[i]=='f' && (!i || !alnum(s[i-1]))) {
            iz k = dgicon(rest);
            if (k) {
                icon = icon.len ? icon : cuthead(takehead(rest, k), find(rest, "-")+1);
                i += k;
                continue;
            }
        }
        word  = i<word.end ? word : dgwordat(s, i);
        code ^= (s[i]=='"' && (i || !whole)) || s[i]=='`' || startswith(rest, "$$");
        if (s[i] == '<') {
            DgTag t     = dgtag(rest, box);
            b32   image = t.how&DGH_IMG && find(takehead(rest, t.len), "=")>=0;
            b32   drop  = t.len && (image || (t.close ? first[t.name]<i : last[t.name]>i));
            b32   line  = !drop || (t.how&DGH_LINES && n && p[n-1]!='\n');
            b32   power = drop && t.how&DGH_SUP && !t.close && !blank && dgpower(cuthead(rest, t.len));
            e.len = drop ? t.len : dgbreak(rest, box);
            e.c   = line ? '\n' : power ? '^' : 0;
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
            e.c   = e.c=='\n' && how&DGT_FOLDED ? ' ' : e.c;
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
    for (iz i = 0; !n && i<icon.len; i++) {
        p[i] = icon[i]=='-' ? ' ' : icon[i];
    }
    n += n ? 0 : icon.len;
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
// run from 0 to 200. None for a gray, whose channels are nearly equal, or a
// good deal nearer each other than those of a color as light can be: in the
// bluish grays of pages they are up to 45 apart, in others hardly any.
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
    i32 apart = hi - lo;
    i32 most  = hi+lo<255 ? hi+lo : 510-hi-lo;
    b32 cool  = v[0]<=v[1] && v[1]<=v[2];
    b32 gray  = apart<11 || (apart<(cool ? 45 : 15) && 3*apart<most);
    if (!c.ok || !(c.rgb >> 24) || gray) {
        return r;
    }
    r.ok  = 1;
    r.rgb = 0xff000000u;
    for (i32 i = 0; i < 3; i++) {
        r.rgb |= (u32)(((v[i]-lo)*400 + apart) / (2*apart)) << 8*i;
    }
    return r;
}

// How colorful a color is: how far apart its channels are, or -1 for none.
static i32 dgchroma(ChartRgb c)
{
    i32 lo = 255;
    i32 hi = 0;
    for (i32 i = 0; i < 3; i++) {
        i32 v = (i32)(c.rgb >> 8*i & 255);
        lo = v<lo ? v : lo;
        hi = v>hi ? v : hi;
    }
    return c.ok && c.rgb>>24 ? hi-lo : -1;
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
    iz  next;  // where the line after the last one read begins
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
        if (x->i >= x->next) {  // else this goes on in the line last read
            Cut c = cut(cuthead(x->s, x->i), '\n');
            x->next = x->i + c.head.len + c.ok;
        }
        r.s  = trim(span(x->s.data+x->i, x->s.data+x->next));
        r.ok = 1;
        x->i = x->next;
        x->line++;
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

// Whether s[i], in quotes as YAML has them, is only there for what is after it.
static b32 dgyamlpair(Str s, iz i)
{
    u8 c = i+1<s.len ? s[i+1] : ' ';
    return s[0]=='"' ? s[i]=='\\' && cpin("\"\\/", c) : s[i]==s[0] && c==s[0];
}

// A value in YAML, out of its quotes if it has them, in place: without the
// escapes in those, or a comment after them.
static Str dgyaml(Str s)
{
    if (!s.len || !cpin("\"'", s[0])) {
        return s;
    }
    iz end = 1;
    for (b32 pair; end < s.len; end += 1 + pair) {
        pair = dgyamlpair(s, end);
        if (!pair && s[end]==s[0]) {
            break;
        }
    }
    Str rest = trimleft(cuthead(s, end + (end<s.len)));
    if (end>=s.len || (rest.len && rest[0]!='#')) {
        return s;
    }
    Str r = {s.data+1, 0};
    for (iz i = 1; i < end; i++) {
        i += dgyamlpair(s, i);
        r.data[r.len++] = s[i];
    }
    return r;
}

// The title in the frontmatter, the lines between two of --- at the top, if
// there is one: x goes past it. Lines further in than the title go on with it,
// or have it if it is just a > or |. In b, which has room for all of x.
static Str dgfrontmatter(DgScan *x, Buf *b)
{
    DgScan y = *x;
    DgLine l = dgrawline(&y);
    for (; l.ok && !l.s.len; l = dgrawline(&y)) {}
    if (!(l.s == "---")) {
        return {};
    }
    iz goes = -1;  // how far in it is, if the last key was the title
    for (l = dgrawline(&y); l.ok && !(l.s=="---"); l = dgrawline(&y)) {
        iz in = 0;
        for (; l.s.len && l.s.data[-1-in]==' '; in++) {}
        if (goes>=0 && in>goes) {
            print(b, b->len ? Str(" ") : Str(""));
            print(b, l.s);
        } else if (l.s.len) {
            goes = !b->len && startswith(l.s, "title:") ? in : -1;
            Str  s     = goes<0 ? Str{} : trim(cuthead(l.s, 6));
            b32  block = s.len && s.len<4 && cpin("|>", s[0]);
            print(b, block ? Str("") : s);
        }
    }
    if (!l.ok) {
        return {};
    }
    *x = y;
    return dgyaml(finish(b));
}

// The text of the {block} that starts at rest, in the line last read, over
// as many lines as it takes: x goes past it, and what follows it there is the
// next line. Null data if it has no }.
static Str dgblock(DgScan *x, Str rest)
{
    iz  at = rest.data + 1 - x->s.data;
    Cut c  = cut(cuthead(x->s, at), '}');
    if (!c.ok) {
        return {};
    }
    dgseek(x, at + c.head.len + 1);
    return c.head;
}

// The reason: a line's number, a, a name from it, then b.
static void dgfail(ChartWhy *why, i64 line, Str a, Str name, Str b)
{
    u8  tmp[96];
    Buf t = chartstackbuf(tmp, countof(tmp));
    print(&t, "line ");
    print(&t, line);
    print(&t, ": ");
    print(&t, a);
    whyset(why, finish(&t), name, b);
}

static Str dgword(Str s)  // up to a blank or a mark after a keyword
{
    iz i = 0;
    for (; i<s.len && !whitespace(s[i]) && s[i]!=':' && s[i]!='{' && s[i]!=';'; i++) {}
    return takehead(s, i);
}

static b32 dgletter(Str s, iz i)  // at i, of any script, or a digit
{
    return i>=0 && i<s.len && (alnum(s[i]) || s[i]>=0x80);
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
    dgfail(p->why, p->line, a, name, b);
}

static void seqlarge(SeqParse *p)
{
    whyset(p->why, "too large to draw");
}

static Str seqtext(SeqParse *p, Str s, b32 unquote)
{
    s = trimleft(s);  // it wraps as it must, whatever is asked
    s = startswith(s, "wrap:") ? cuthead(s, 5) : startswith(s, "nowrap:") ? cuthead(s, 7) : s;
    Str r = dgtext(p->perm, s, unquote ? (i32)DGT_QUOTES : 0);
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
        if (startswith(rest, "{")) {
            rest = dgblock(p->x, rest);
            if (!rest.data) {
                seqfail(p, "no } for its {");
            }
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

static void namecount(DgName *r, Str kind, i32 n, Str one, Str many)
{
    u8  tmp[64];
    Buf b = chartstackbuf(tmp, countof(tmp));
    print(&b, kind);
    print(&b, (i64)n);
    print(&b, n==1 ? one : many);
    nameput(r, finish(&b));
}

// The kind, how many of its things there are, and the label of each: Pie
// chart, 2 slices: a, b. A label is so many bytes after the one before.
static void nameall(DgName *r, Str kind, Str one, Str many, Str *label, iz stride, i32 n)
{
    namecount(r, kind, n, one, many);
    for (i32 i = 0; i < n; i++) {
        nameput(r, i ? Str(", ") : Str(""));
        nameput(r, *(Str *)((byte *)label + i*stride));
    }
}

// The name in perm, with a description after it. Null data without room.
static Str namekeep(Arena *perm, DgName *r, Str descr)
{
    if (descr.len) {
        nameput(r, ". ");
        nameput(r, descr);
    }
    u8 *d = chartalloc<u8>(perm, r->len);
    copybytes(d, r->buf, d ? r->len : 0);
    return {d, d ? r->len : 0};
}

// The accessible name: the title, else the kind, a count and who is in
// it; then the description.
static Str seqaxname(SeqParse *p)
{
    DgName r = {};
    nameput(&r, p->acctitle.len ? p->acctitle : p->title);
    if (!r.len) {
        nameall(&r, "Sequence diagram, ", " participant: ", " participants: ", &p->parts->label,
                sizeof(*p->parts), p->nparts);
    }
    return namekeep(p->perm, &r, p->accdescr);
}

template<typename T>
static T *dgkeep(Arena *perm, T *v, i32 n)  // a copy in perm, or null
{
    T *r = chartalloc<T>(perm, n);
    for (i32 i = 0; i<n && r; i++) {
        r[i] = v[i];
    }
    return r;
}

static Str dgcopy(Arena *perm, Str s)  // likewise
{
    u8 *d = dgkeep(perm, s.data, (i32)s.len);
    return {d, d ? s.len : 0};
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
            SeqBox *b = boxes + nboxes++;
            *b         = p.boxes[k-1];
            b->first   = i;
            p.textlen += b->title.len;  // laid out for each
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
    d->parts   = dgkeep(perm, p.parts, p.nparts);
    d->nparts  = p.nparts;
    d->boxes   = dgkeep(perm, boxes, nboxes);
    d->nboxes  = nboxes;
    d->events  = dgkeep(perm, p.events, p.nevents);
    d->nevents = p.nevents;
    d->textlen = p.textlen;
    if (!d->name.data || !d->parts || !d->boxes || !d->events) {
        seqlarge(&p);
        return 0;
    }
    return d;
}


// Parsing boxes and links

// A flowchart's statements aren't lines: a chain of links may go on with
// the next, and so may a label in brackets. So a cursor goes through the
// source, in which comments on lines of their own were made blank. State,
// class and entity relationship diagrams have statements of their own, but
// are read alike, into the same boxes, groups and links.

enum : iz { FLOW_LOOK = 2000 };  // how far a label's end may be, if in doubt
enum : i32 {
    FLOW_USES = 20*DG_BOXMAX,  // times that names are given a class
    ER_MORE   = 16,            // parts of an attribute after its name
};

enum : i32 {          // the kinds of such diagrams, as bits
    BXK_FLOW  = 1,
    BXK_STATE = 2,
    BXK_CLASS = 4,
    BXK_ER    = 8,
};

enum : i32 { FLC_FILL = 1, FLC_STROKE = 2, FLC_WIDTH = 4, FLC_DASH = 8 };

struct FlowCss {         // what a style asks for, of what is drawn
    i32      said;       // FLC_*: which of these
    ChartRgb fill;
    ChartRgb stroke;
    b32      heavy;
    b32      dashed;
};

struct FlowUse;

struct FlowName {        // what an id names, maybe several things
    FlowName *child[4];
    Str       id;
    i32       node;      // a box: its index and 1, or 0
    i32       group;     // a group: likewise
    i32       listed;    //   and the group in which it stands by itself
    b32       own;       // the box is in the group of that name
    b32       link;      // a link; of a state: one has it for an end
    FlowCss   css;       // a class: what that asks for
    FlowCss   style;     // what is asked for the box or group alone
    FlowUse  *first;     //   and the classes it is of, in order
    FlowUse  *last;
};

struct FlowUse {
    FlowUse  *next;
    FlowName *name;
};

struct FlowRow {         // of a table: one of a list
    BoxRow   b;
    b32      last;       // it comes after all that aren't: a class's method
    FlowRow *next;
};

struct FlowNode {
    BoxNode   b;
    FlowName *name;
    b32       said;      // its label was given
    b32       placed;    // a class declared somewhere, not only named
    i32       nabove;    // lines over that
    FlowRow  *first;
    FlowRow  *last;
};

struct FlowGroup {
    BoxGroup  b;
    FlowName *name;
    b32       said;      // its title was given
    b32       closed;
    b32       part;      // of the one it is in, without a name
};

struct FlowParse {
    Arena     *perm;
    Arena     *scratch;
    ChartWhy  *why;
    Str        s;        // the source
    iz         i;        // the cursor
    FlowName  *names;
    FlowName   spare;    // when there is no memory for another
    FlowNode  *nodes;
    i32        nnodes;
    FlowGroup *groups;
    i32        ngroups;
    BoxLink   *links;    // from node to node: which are groups shows last
    iz        *linkat;   // where each is in the source
    i32        nlinks;
    i32       *stack;    // the groups that are open
    i32        depth;
    i32       *ends[2];  // the boxes on both sides of a link
    i32        nends[2];
    BoxNote   *notes;    // on nodes, too
    i32        nnotes;
    i32        nrows;    // of all the tables
    i32        nuses;    // of classes by names
    i32        kind;     // BXK_*
    i32        dir;      // GD_*, or GD_SAME until it is said
    Str        title;
    Str        acctitle;
    Str        accdescr;
    iz         textlen;
    FlowName  *known;    // of states: the names of the reading before this one
    iz         asked;    //   without those: the last State A : text, after its :
    iz         tail;     // for flowtail: the last in a line of what only a
    iz         tailend;  //   statement would have, and where that line ends
};

// The reason: the line of s[at], a, a name from it, then b.
static void flowfail(FlowParse *p, iz at, Str a, Str name = {}, Str b = {})
{
    i64 line = 1;
    for (iz i = 0; i<at && !p->why->set; i++) {
        line += p->s[i] == '\n';
    }
    dgfail(p->why, line, a, name, b);
}

static void flowlarge(FlowParse *p)
{
    whyset(p->why, "too large to draw");
}

static Str flowlabel(FlowParse *p, Str s, i32 how = 0)
{
    Str r = dgtext(p->perm, s, DGT_QUOTES | DGT_BOX | how);
    if (!r.data) {
        flowlarge(p);
    }
    p->textlen += r.len;
    return r;
}

// Makes what stands on lines of its own blank: comments (%%), and
// directives (%%{init: ...}%%), which may go over lines.
static void flowuncomment(Str s)
{
    b32 start = 1;  // of a line, but for blanks
    b32 open  = 0;  // no }%% is left
    for (iz i = 0; i < s.len;) {
        Str rest = cuthead(s, i);
        if (start && startswith(rest, "%%")) {
            b32 dir   = startswith(rest, "%%{");
            iz  close = dir && !open ? find(rest, "}%%") : -1;
            iz  line  = close<0 ? find(rest, "\n") : -1;
            iz  end   = close>=0 ? i+close+3 : line>=0 ? i+line : s.len;
            open |= dir && close<0;
            for (; i < end; i++) {
                s[i] = s[i]=='\n' ? '\n' : ' ';
            }
        } else {
            start = s[i]=='\n' || (start && whitespace(s[i]));
            i++;
        }
    }
}

// From i past blanks, and past the ends of lines too if lines. A %% there
// begins a comment, though not in Mermaid.
static iz flowskip(Str s, iz i, b32 lines)
{
    for (; i < s.len; i++) {
        if (startswith(cuthead(s, i), "%%")) {
            for (; i+1<s.len && s[i+1]!='\n'; i++) {}
        } else if (s[i]=='\n' ? !lines : !whitespace(s[i])) {
            break;
        }
    }
    return i;
}

// Whether a statement ends at i, where a comment may follow it.
static b32 flowover(Str s, iz i)
{
    b32 after = i>0 && i<s.len && (whitespace(s[i-1]) || s[i-1]==';');
    return i>=s.len || s[i]=='\n' || s[i]==';' || (after && startswith(cuthead(s, i), "%%"));
}

// How far after i the mark that shuts something is, on that line, or -1.
static iz flowshut(Str s, iz i, Str shut)
{
    for (iz k = i; k<s.len && s[k]!='\n'; k++) {
        if (startswith(cuthead(s, k), shut)) {
            return k - i;
        }
    }
    return -1;
}

static Str flowrest(Str s, iz i)  // of its line
{
    iz end = i;
    for (; end<s.len && s[end]!='\n'; end++) {}
    return trim(span(s.data+i, s.data+end));
}

static iz flowrun(Str s, iz i, u8 c)  // how many of c are there
{
    iz n = 0;
    for (; i+n<s.len && s[i+n]==c; n++) {}
    return n;
}

static FlowName *flowname(FlowParse *p, Str id)  // made if new
{
    FlowName **m = &p->names;
    for (u64 h = hash(id); *m; h <<= 2) {
        if ((*m)->id == id) {
            return *m;
        }
        m = &(*m)->child[h>>62];
    }
    FlowName *r = chartalloc<FlowName>(p->scratch, 1);
    if (!r) {
        flowlarge(p);
        p->spare = {};
        return &p->spare;
    }
    r->id = id;
    *m = r;
    return r;
}


// A flowchart's links

// A link's line and heads, all of it (-->) or the first of the two halves
// its text stands between (-- text -->).
struct FlowArrow {
    iz  end;     // 0: there is none
    i32 line;    // BXL_*
    i32 head0;   // BXH_*
    i32 head1;
    i32 minlen;
    b32 open;    // it may be a half: -- == -.
    iz  letter;  // or it is one, and its text begins here: --ok-->
    b32 odd;     // it isn't Mermaid's
};

struct FlowOdd {
    Str s;
    i32 line;
    i32 head0;
    i32 head1;
};
static FlowOdd const flowodds[] = {  // of two that begin alike, the longer first
    {"->",            BXL_SOLID, BXH_NONE,  BXH_ARROW},
    {"<->",           BXL_SOLID, BXH_ARROW, BXH_ARROW},
    {"<-",            BXL_SOLID, BXH_ARROW, BXH_NONE},
    {"=>",            BXL_THICK, BXH_NONE,  BXH_ARROW},
    {"<=>",           BXL_THICK, BXH_ARROW, BXH_ARROW},
    {"\xe2\x80\x93>", BXL_SOLID, BXH_NONE,  BXH_ARROW},  // with a dash for --
    {"\xe2\x80\x94>", BXL_SOLID, BXH_NONE,  BXH_ARROW},
    {"\xe2\x86\x92",  BXL_SOLID, BXH_NONE,  BXH_ARROW},  // a character
    {"\xe2\x86\x90",  BXL_SOLID, BXH_ARROW, BXH_NONE},
    {"\xe2\x86\x94",  BXL_SOLID, BXH_ARROW, BXH_ARROW},
    {"\xe2\x87\x92",  BXL_THICK, BXH_NONE,  BXH_ARROW},
};

static i32 flowhead(u8 c)
{
    return c=='>' || c=='<' ? BXH_ARROW : c=='x' ? BXH_CROSS : c=='o' ? BXH_CIRCLE : BXH_NONE;
}

// The link that begins at i. An x or o before a letter is its head only if
// it isn't a whole link without: in A--oB, but not in A---output.
static FlowArrow flowarrow(Str s, iz i)
{
    FlowArrow r = {};
    u8        c = i<s.len ? s[i] : 0;
    if (!c || (c<0x80 && !cpin("-=.~<xo", c))) {
        return r;
    }
    for (i32 k = 0; k < countof(flowodds); k++) {
        FlowOdd o = flowodds[k];
        if (!r.end && startswith(cuthead(s, i), o.s)) {
            r = {i + o.s.len, o.line, o.head0, o.head1, 1, 0, 0, 1};
        }
    }

    i32 head   = flowhead(c);
    iz  at     = i + !!head;
    iz  dashes = flowrun(s, at, '-');
    iz  thick  = flowrun(s, at, '=');
    iz  dots   = flowrun(s, at+dashes, '.');
    iz  tail   = dots ? flowrun(s, at+dashes+dots, '-') : 0;
    iz  n      = dashes + dots + tail;  // how long its line is
    iz  len    = dashes || tail ? dots : dots-1;  // and how long that asks it to be: ..> is -.->
    b32 whole  = tail > 0;              // without a head
    b32 half   = dashes && !tail;
    i32 line   = BXL_DOTTED;
    if (!dots || dashes>1) {
        line  = thick ? BXL_THICK : BXL_SOLID;
        n     = thick ? thick : dashes;
        len   = 0;
        whole = n > 2;
        half  = n == 2;
    }
    u8 next = at+n<s.len ? s[at+n] : 0;
    if (!head && flowrun(s, i, '~')>2) {
        r = {i + flowrun(s, i, '~'), BXL_HIDDEN, 0, 0, 1, 0, 0, 0};
    } else if (whole || half || (len>0 && next=='>')) {
        u8  after  = at+n+1<s.len ? s[at+n+1] : 0;
        b32 letter = (next=='x' || next=='o') && (alnum(after) || after>=0x80 || after=='_');
        b32 mark   = next=='>' || (flowhead(next) && next!='<' && !(letter && whole));
        r = {};
        r.line   = line;
        r.head0  = head;
        r.head1  = mark ? flowhead(next) : BXH_NONE;
        r.end    = at + n + mark;
        r.open   = half && !mark;
        r.letter = mark && letter ? at+n : 0;
        r.odd    = len && !whole && mark;    // -.> and ..>, or -.x
        len      = len ? len : n - (head || mark ? 1 : 2);
        r.minlen = (i32)(len>1 ? len : 1);
    }
    return r;
}

struct FlowText {  // a piece of the source, and the place after its end
    Str s;
    iz  end;       // 0: there is none
};

// A text in quotes at i, which may hold anything, with close after it: as
// it is written, and the place after that.
static FlowText flowquoted(Str s, iz i, Str close)
{
    FlowText r   = {};
    iz       beg = i;
    for (; beg<s.len && whitespace(s[beg]); beg++) {}
    if (beg==s.len || s[beg]!='"') {
        return r;
    }
    b32 inside = 0;  // there are quotes in it
    b32 below  = 0;  // on a later line, where only the first can end it
    for (iz k = beg+1; k<s.len && !r.end; k++) {
        below |= s[k] == '\n';
        if (s[k] == '"') {
            iz e = k + 1;
            for (; e<s.len && whitespace(s[e]); e++) {}
            if (startswith(cuthead(s, e), close)) {
                r.s   = inside ? span(s.data+beg+1, s.data+k) : span(s.data+beg, s.data+k+1);
                r.end = e + close.len;
            } else if (below || k-beg>FLOW_LOOK) {
                break;
            }
            inside = 1;
        }
    }
    return r;
}

// The text at i up to a |, in quotes or not, and the place after that.
static FlowText flowpiped(Str s, iz i)
{
    FlowText r     = flowquoted(s, i, "|");
    b32      below = 0;  // on a later line, where it is only plain text
    for (iz k = i; k<s.len && !r.end; k++) {
        below |= s[k] == '\n';
        if (s[k] == '|') {
            r = {span(s.data+i, s.data+k), k+1};
        } else if (below && (cpin("[](){}\"", s[k]) || flowrun(s, k, '-')>1)) {
            break;
        }
    }
    return r;
}

struct FlowMiddle {  // a link with its text in its middle
    FlowArrow a;     // both its halves
    Str       text;
};

// The link that begins with a, before i, where its text begins: up to the
// half of a link that ends it, in the same line; of those there are the
// first most like a. Only a, if there is none.
static FlowMiddle flowbetween(Str s, iz i, FlowArrow a)
{
    iz beg = i;
    for (; beg<s.len && s[beg]!='\n' && whitespace(s[beg]); beg++) {}
    iz end  = beg;
    iz from = beg;
    for (; end<s.len && s[end]!='\n' && end-beg<FLOW_LOOK; end++) {}
    if (beg<end && s[beg]=='"') {  // nothing in quotes ends it
        iz k = beg + 1;
        for (; k<s.len && s[k]!='"'; k++) {}
        k = flowskip(s, k<s.len ? k+1 : k, 0);
        if (flowarrow(s, k).end) {
            from = k;
            end  = k + 1;
        }
    }
    FlowMiddle r    = {a, {}};
    FlowArrow  b    = {};
    i32        good = 0;
    for (iz k = from; k<end && good<4; k++) {
        FlowArrow t    = alnum(s[k]) ? FlowArrow{} : flowarrow(s, k);  // no text loses an x
        b32       dots = s[k]=='.' && (!t.end || a.line!=BXL_DOTTED);
        i32       g    = t.line!=a.line ? 3 : 4;
        g = !t.end || t.line==BXL_HIDDEN ? 0 : t.open ? 1 : t.odd || dots ? 2 : g;
        if (g > good) {
            good   = g;
            b      = t;
            r.text = trim(span(s.data+beg, s.data+k));
        }
        // If the first dot of a run begins no link, none of them does. If
        // it does, they may still be the text's: A -- Loading...--> B
        k = dots ? k+flowrun(s, k, '.')-1 : t.end>k ? t.end-1 : k;
    }
    if (good) {
        b.line   = b.line==BXL_SOLID ? a.line : b.line;
        b.head0  = a.head0 ? a.head0 : b.head0;
        b.open   = 0;
        b.letter = 0;
        r.a      = b;
    }
    return r;
}

struct FlowLink {
    BoxLink b;    // its label as it is written
    b32     ok;
};

// The link at the cursor, or on a later line if lines. The cursor goes
// past it.
static FlowLink flowlink(FlowParse *p, b32 lines)
{
    FlowLink r  = {};
    Str      s  = p->s;
    iz       at = flowskip(s, p->i, lines);
    iz       id = at;
    b32      below = at > flowskip(s, p->i, 0);
    for (; id<s.len && id-at<FLOW_LOOK && !whitespace(s[id]) && !cpin("@\"[](){}|;", s[id]); id++) {}
    if (id>at && id<s.len && s[id]=='@' && flowarrow(s, id+1).end) {  // e1@-->
        flowname(p, span(s.data+at, s.data+id))->link = 1;
        at = id + 1;
    }
    FlowArrow a = flowarrow(s, at);
    if (!a.end || (below && alnum(s[at]))) {
        return r;  // a line that begins with x--> is about a box called x
    }

    iz k = flowskip(s, a.end, 1);
    if (k>=s.len || s[k]!='|') {
        if (a.open || a.letter) {
            FlowMiddle m = flowbetween(s, a.letter ? a.letter : a.end, a);
            r.b.label = m.text;
            a         = m.a;
        }
        k = flowskip(s, a.end, 1);
    }
    if (k<s.len && s[k]=='|') {
        FlowText t = flowpiped(s, k+1);
        if (!t.end) {
            flowfail(p, k, "no | after ", flowrest(s, k+1));
            return r;
        }
        FlowArrow b = a.open ? flowarrow(s, flowskip(s, t.end, 0)) : FlowArrow{};
        r.b.label = t.s;
        a.end     = t.end + (t.end<s.len && s[t.end]=='>');  // -->|text|>
        if (b.end) {                                         // --|text|-->
            b.head0 = a.head0 ? a.head0 : b.head0;
            b.line  = b.line==BXL_SOLID ? a.line : b.line;
            a = b;
        }
    }
    p->i       = a.end;
    r.b.line   = a.line;
    r.b.head0  = a.head0;
    r.b.head1  = a.head1;
    r.b.minlen = a.minlen;
    r.ok       = 1;
    return r;
}


// A flowchart's boxes

struct FlowShape {
    Str open;
    Str close;
    i32 shape;
};
static FlowShape const flowshapes[] = {
    {"(((", ")))", BXS_RING},
    {"((",  "))",  BXS_CIRCLE},
    {"([",  "])",  BXS_STADIUM},
    {"(-",  "-)",  BXS_STADIUM},
    {"[[",  "]]",  BXS_FRAMED},
    {"[(",  ")]",  BXS_CYLINDER},
    {"{{",  "}}",  BXS_HEXAGON},
    {"[/",  "/]",  BXS_RIGHT},
    {"[/",  "\\]", BXS_WIDEFOOT},
    {"[\\", "\\]", BXS_LEFT},
    {"[\\", "/]",  BXS_WIDEHEAD},
    {"[",   "]",   BXS_RECT},
    {"(",   ")",   BXS_ROUND},
    {"{",   "}",   BXS_DIAMOND},
    {">",   "]",   BXS_FLAG},
};

struct FlowNamed {
    Str name;
    i32 shape;
};
static FlowNamed const flownamed[] = {  // in @{shape: ...}: all others are boxes
    {"rounded",        BXS_ROUND},    {"event",            BXS_ROUND},
    {"stadium",        BXS_STADIUM},  {"terminal",         BXS_STADIUM},
    {"pill",           BXS_STADIUM},  {"fr-rect",          BXS_FRAMED},
    {"subprocess",     BXS_FRAMED},   {"subproc",          BXS_FRAMED},
    {"subroutine",     BXS_FRAMED},   {"framed-rectangle", BXS_FRAMED},
    {"cyl",            BXS_CYLINDER}, {"db",               BXS_CYLINDER},
    {"database",       BXS_CYLINDER}, {"cylinder",         BXS_CYLINDER},
    {"lin-cyl",        BXS_CYLINDER}, {"disk",             BXS_CYLINDER},
    {"lined-cylinder", BXS_CYLINDER}, {"circle",           BXS_CIRCLE},
    {"circ",           BXS_CIRCLE},   {"dbl-circ",         BXS_RING},
    {"double-circle",  BXS_RING},     {"diam",             BXS_DIAMOND},
    {"decision",       BXS_DIAMOND},  {"diamond",          BXS_DIAMOND},
    {"question",       BXS_DIAMOND},  {"hex",              BXS_HEXAGON},
    {"hexagon",        BXS_HEXAGON},  {"prepare",          BXS_HEXAGON},
    {"lean-r",         BXS_RIGHT},    {"lean-right",       BXS_RIGHT},
    {"in-out",         BXS_RIGHT},    {"lean-l",           BXS_LEFT},
    {"lean-left",      BXS_LEFT},     {"out-in",           BXS_LEFT},
    {"trap-b",         BXS_WIDEFOOT}, {"priority",         BXS_WIDEFOOT},
    {"trapezoid",      BXS_WIDEFOOT}, {"trapezoid-bottom", BXS_WIDEFOOT},
    {"trap-t",         BXS_WIDEHEAD}, {"manual",           BXS_WIDEHEAD},
    {"trapezoid-top",  BXS_WIDEHEAD}, {"inv-trapezoid",    BXS_WIDEHEAD},
    {"odd",            BXS_FLAG},     {"text",             BXS_BARE},
    {"fork",           BXS_BAR},      {"join",             BXS_BAR},
    {"sm-circ",        BXS_DOT},      {"start",            BXS_DOT},
    {"small-circle",   BXS_DOT},      {"f-circ",           BXS_DOT},
    {"junction",       BXS_DOT},      {"filled-circle",    BXS_DOT},
    {"fr-circ",        BXS_STOP},     {"stop",             BXS_STOP},
    {"framed-circle",  BXS_STOP},
};

struct FlowBracket {  // a label in brackets, and the shape those are for
    Str s;
    i32 shape;
    iz  end;          // 0: they don't close
};

static FlowBracket flowbracket(Str s, iz i)
{
    // Around quotes they are plain
    FlowBracket r = {};
    for (i32 k = 0; k < countof(flowshapes); k++) {
        FlowShape o = flowshapes[k];
        FlowText  t = {};
        if (startswith(cuthead(s, i), o.open)) {
            t = flowquoted(s, i+o.open.len, o.close);
        }
        if (t.end && (!r.end || t.end<r.end)) {
            r = {t.s, o.shape, t.end};
        }
    }
    if (r.end) {
        return r;
    }

    // Else it is up to where the first of them closes: past pairs like it,
    // or to the first such if those don't end in its line, not far on; or
    // in later lines before another opens
    u8  o     = s[i]=='>' ? '[' : s[i];
    u8  c     = o=='(' ? ')' : o=='{' ? '}' : ']';
    iz  last  = -1;
    iz  any   = -1;
    i32 depth = 0;
    iz  k     = i + 1;
    for (; k<s.len && s[k]!='\n' && last<0 && (any<0 || k-any<FLOW_LOOK); k++) {
        any    = s[k]==c && any<0 ? k : any;
        last   = s[k]==c && !depth ? k : -1;
        depth += (s[k]==o) - (s[k]==c);
    }
    last = last<0 ? any : last;
    for (; k<s.len && last<0 && s[k]!=o && s[k]!='"'; k++) {
        last = s[k]==c ? k : -1;
    }
    if (last < 0) {
        return r;
    }

    // More of them just inside are of its shape if they are a pair
    r.end = last + 1;
    for (i32 n = 0; n<countof(flowshapes) && !r.s.data; n++) {
        FlowShape q   = flowshapes[n];
        u8        in  = q.open[q.open.len-1];
        iz        beg = i + q.open.len;
        iz        end = r.end - q.close.len;
        b32       ok  = beg<=end && startswith(cuthead(s, i), q.open) &&
                        startswith(cuthead(s, end), q.close);
        i32       d   = 0;
        for (iz j = beg; j<end && ok && q.open.len>1 && cpin("([{", in); j++) {
            d += (s[j]==in) - (s[j]==q.close[0]);
            ok = d >= 0;
        }
        if (ok) {
            r.s     = span(s.data+beg, s.data+end);
            r.shape = q.shape;
        }
    }
    return r;
}

// The end of the word of a name at i, which may have any mark in it but
// where a link, a bracket or the like begins, or the statement ends.
static iz flowword(Str s, iz i)
{
    for (iz at = i; i<s.len && !whitespace(s[i]) && !cpin("[](){}|;<>\"", s[i]);) {
        u8  c     = s[i];
        u8  next  = i+1<s.len ? s[i+1] : ' ';
        iz  n     = c=='#' || c=='&' ? dgentity(cuthead(s, i)).len : 0;
        Str after = cuthead(s, i + flowrun(s, i, '.'));
        b32 dot   = c=='.' && !startswith(after, "--") && !startswith(after, "-.");  // as in Inc.-->B
        b32 last  = !n && whitespace(next) && cpin(",&:", c);
        b32 arrow = (c=='-' && cpin("->.", next)) || (c=='=' && cpin("=>", next)) ||
                    (c=='~' && next=='~') || ((dot || c>=0x80) && flowarrow(s, i).end);
        b32 at2   = c=='@' && (next=='{' || (i>at && flowarrow(s, i+1).end));
        if (last || arrow || at2 || startswith(cuthead(s, i), ":::")) {
            break;
        }
        n  = n ? n : c=='.' ? flowrun(s, i, '.') : 1;  // no later dot begins a link
        i += n;
        for (; i<s.len && (s[i] & 0xc0)==0x80; i++) {}
    }
    return i;
}

struct FlowId {
    Str s;
    iz  end;
    b32 several;  // words, which Mermaid doesn't take for one
};

// The name of a box at i. Empty if there is none.
static FlowId flowid(Str s, iz i)
{
    FlowId r = {};
    if (i<s.len && s[i]=='"') {
        iz n = find(cuthead(s, i+1), "\"");
        r.s   = n>0 ? span(s.data+i+1, s.data+i+1+n) : r.s;
        r.end = r.s.len && find(r.s, "\n")<0 ? i+n+2 : 0;
        r.s   = r.end ? trim(r.s) : Str{};
        return r;
    }
    r.end = flowword(s, i);
    for (iz end = r.end; end > i;) {
        iz at = flowskip(s, end, 0);
        if (at==end || flowover(s, at) || flowarrow(s, at).end) {
            break;
        }
        end = flowword(s, at);
        if (end==at || (end<s.len && s[end]=='@' && flowarrow(s, end+1).end)) {
            break;
        }
        r.end     = end;
        r.several = 1;
    }
    r.s = span(s.data+i, s.data+r.end);
    return r;
}

// The box of that name, made if new. It is in the group that closes first
// of those it is mentioned in; but a state is in the last of them, if that
// isn't around the one before.
static FlowNode *flownode(FlowParse *p, FlowName *n)
{
    if (!n->node) {
        if (p->nnodes == DG_BOXMAX+DG_GRPMAX) {  // some may be groups
            flowlarge(p);
            return p->nodes;
        }
        n->node = ++p->nnodes;
        p->nodes[n->node-1].name    = n;
        p->nodes[n->node-1].b.group = -1;
        p->nodes[n->node-1].b.shape = p->kind==BXK_FLOW  ? BXS_RECT :
                                      p->kind==BXK_STATE ? BXS_ROUND : BXS_TABLE;
    }
    FlowNode *r  = p->nodes + n->node - 1;
    i32       in = p->depth ? p->stack[p->depth-1] : -1;
    if (p->kind==BXK_STATE && in>=0) {
        i32 k = r->b.group;
        for (; k>=0 && k!=in; k = p->groups[k].b.parent) {}
        r->b.group = k<0 ? in : r->b.group;
    } else if (p->kind == BXK_CLASS) {  // where it is declared, else where it is first named
        r->b.group = r->b.group<0 && !r->placed ? in : r->b.group;
    } else if (in>=0 && (r->b.group<0 || !p->groups[r->b.group].closed)) {
        r->b.group = in;
    }
    for (i32 k = 0; k<p->depth && n->group; k++) {
        n->own |= p->stack[k] == n->group-1;
    }
    return r;
}

static void flowuse(FlowParse *p, FlowName *n, Str classes)  // it is of these
{
    for (Cut c = {{}, classes, 1}; c.ok && !p->why->set;) {
        c = cut(c.tail, ',');
        Str      name = trim(c.head);
        b32      room = name.len && p->nuses++<FLOW_USES;
        FlowUse *u    = room ? chartalloc<FlowUse>(p->scratch, 1) : 0;
        if (u) {
            u->name = flowname(p, name);
            (n->last ? n->last->next : n->first) = u;
            n->last = u;
        } else if (name.len) {
            flowlarge(p);
        }
    }
}

static Str flowunquote(Str s)  // without the quotes around it
{
    return dgquoted(s, '"') || dgquoted(s, '\'') ? cuttail(cuthead(s, 1), 1) : s;
}

// Whether the two bytes at i stand for the second in a text in quotes q,
// as YAML has it: \" and \\ in "...", '' in '...'.
static b32 flowescape(Str s, iz i, u8 q)
{
    u8 next = i+1<s.len ? s[i+1] : 0;
    return q=='"' ? s[i]=='\\' && (next==q || next=='\\') : s[i]==q && next==q;
}

struct FlowValue {
    Str s;     // as it is written, but if it has escapes: then without the
    iz  end;   //   quotes, and those resolved, in place
    b32 fold;  // its lines are one
};

// The lines below i, where YAML's | or > is a value's end, up to one no
// further in than its key, or to a }. They are one line after a >.
static FlowValue flowblock(Str s, iz i, iz key)
{
    FlowValue r  = {};
    iz        in = 0;
    for (iz k = i-1; k>=key; k--) { r.fold |= s[k] == '>'; }
    for (; key-in>0 && (s[key-in-1]==' ' || s[key-in-1]=='\t'); in++) {}
    for (r.end = i; r.end<s.len && s[r.end]=='\n';) {
        iz beg = r.end + 1;
        iz k   = beg;
        for (; k<s.len && (s[k]==' ' || s[k]=='\t'); k++) {}
        if (k==s.len || s[k]=='}' || (k-beg<=in && s[k]!='\n')) {
            break;
        }
        for (r.end = k; r.end<s.len && s[r.end]!='\n' && s[r.end]!='}'; r.end++) {}
    }
    r.s = trim(span(s.data+i, s.data+r.end));
    return r;
}

// Whether the comma at i ends a value that has no quotes: another key is
// next, or nothing on its line. Else it is text.
static b32 flowcomma(Str s, iz i)
{
    for (i++; i<s.len && (s[i]==' ' || s[i]=='\t'); i++) {}
    iz end = i;
    for (; end<s.len && (alnum(s[end]) || cpin("\"'_-", s[end])); end++) {}
    b32 key = end>i && end<s.len && s[end]==':' && !startswith(cuthead(s, end), "://");
    return i==s.len || cpin("}\n", s[i]) || key;
}

// The value at i in @{...} of what is at key: in quotes, or up to a comma
// before the next key, the } or the end of its line.
static FlowValue flowvalue(Str s, iz i, iz key)
{
    FlowValue r   = {};
    u8        q   = i<s.len && (s[i]=='"' || s[i]=='\'') ? s[i] : 0;
    iz        end = i + (q != 0);
    iz        to  = end;
    for (; end<s.len; end++) {
        b32 two  = q && flowescape(s, end, q);
        b32 past = q ? s[end]==q : cpin("}\n", s[end]) || (s[end]==',' && flowcomma(s, end));
        if (!two && past) {
            break;
        }
        end    += two;
        s[to++] = s[end];
    }
    r.end = end + (q && end<s.len);
    r.s   = to==end ? trim(span(s.data+i, s.data+r.end)) : span(s.data+i+1, s.data+to);
    for (; to < end; to++) {
        s[to] = ' ';
    }
    b32 block = r.s.len>0 && r.s.len<3 && cpin("|>", r.s[0]) && (r.s.len==1 || cpin("+-", r.s[1]));
    return block && end<s.len && s[end]=='\n' ? flowblock(s, end, key) : r;
}

// Reads what @{ asks for a box, or for a link if b is null, from i on.
// Returns the place after its }, or 0.
static iz flowdata(FlowParse *p, iz i, FlowNode *b)
{
    Str s = p->s;
    while (i<s.len && s[i]!='}') {
        for (; i<s.len && whitespace(s[i]); i++) {}
        iz beg = i;
        for (; i<s.len && !cpin(":,}\n", s[i]); i++) {}
        Str key = flowunquote(trim(span(s.data+beg, s.data+i)));
        if (i==s.len || s[i]!=':') {
            i += i<s.len && s[i]!='}';
            continue;
        }
        for (i++; i<s.len && (s[i]==' ' || s[i]=='\t'); i++) {}
        FlowValue val = flowvalue(s, i, beg);
        i = val.end;
        if (b && key=="label") {
            b->b.label = flowlabel(p, val.s, DGT_MARKED | (val.fold ? (i32)DGT_FOLDED : 0));
            b->said    = 1;
        } else if (b && key=="shape") {
            Str name = dgword(flowunquote(val.s));
            b->b.shape = BXS_RECT;
            for (i32 k = 0; k < countof(flownamed); k++) {
                b->b.shape = equalfold(flownamed[k].name, name) ? flownamed[k].shape : b->b.shape;
            }
        }
    }
    return i<s.len ? i+1 : 0;
}

struct FlowBox {
    FlowName *name;
    i32       node;     // -1: it is of a link, or why is set
    b32       bare;     // only its name is there
    b32       several;  // of several words
};

// Reads a box at the cursor with what follows its name: its label in
// brackets, @{...} and :::class. It is the first of its statement if first.
static FlowBox flowbox(FlowParse *p, b32 first)
{
    FlowBox r  = {};
    Str     s  = p->s;
    iz      at = p->i;
    FlowId  id = flowid(s, at);
    if (!id.s.len && at<s.len && cpin("[({", s[at])) {  // it goes by its label
        id.s   = trim(flowbracket(s, at).s);
        id.end = at;
    }
    r.node = -1;
    if (!id.s.len) {
        b32 none = flowover(s, at) || flowarrow(s, at).end;
        Str why  = first ? Str("no box before the link") : "no box after the link";
        Str name = none ? Str{} : flowrest(s, at);
        for (; none && !first && whitespace(s[at-1]); at--) {}  // the link's line
        flowfail(p, at, none ? why : "can't read ", name);
        return r;
    }
    r.name    = flowname(p, id.s);
    r.bare    = 1;
    r.several = id.several;
    b32       link = r.name->link && startswith(cuthead(s, id.end), "@{");
    FlowNode *b    = link ? 0 : flownode(p, r.name);
    for (p->i = id.end; !p->why->set; r.bare = 0) {
        iz  k    = flowskip(s, p->i, 0);
        Str rest = cuthead(s, k);
        if (startswith(rest, ":::")) {
            iz beg = k + 3;
            p->i = flowword(s, beg);
            flowuse(p, r.name, span(s.data+beg, s.data+p->i));
        } else if (startswith(rest, "@{")) {
            p->i = flowdata(p, k+2, b);
            if (!p->i) {
                flowfail(p, k, "no } for its {");
            }
        } else if (rest.len && (cpin("[({", rest[0]) || (rest[0]=='>' && k==p->i))) {
            FlowBracket t = flowbracket(s, k);
            if (!t.end) {
                Str c = rest[0]=='(' ? "no ) after " : rest[0]=='{' ? "no } after " : "no ] after ";
                flowfail(p, k, c, flowrest(s, k+1));
            } else if (b) {
                b->b.label = flowlabel(p, t.s);
                b->b.shape = t.shape;
                b->said    = 1;
            }
            p->i = t.end;
        } else {
            break;
        }
    }
    r.node = b && !p->why->set ? r.name->node-1 : -1;
    return r;
}


// A flowchart's statements

enum : i32 {
    FLW_NONE,
    FLW_GROUP,     // subgraph
    FLW_END,
    FLW_DIR,       // direction
    FLW_CLASSDEF,
    FLW_CLASS,     // what has a style
    FLW_STYLE,
    FLW_LINKSTYLE, // which changes nothing drawn here, as doesn't
    FLW_CLICK,
    FLW_TITLE,
    FLW_ACCTITLE,
    FLW_ACCDESCR,
    FLW_STATE,
    FLW_NOTE,
    FLW_NOTHING,   // what is to the end of the line isn't drawn
    FLW_BOX,       // a class
    FLW_SPACE,     // namespace
};

struct FlowWord {
    Str name;
    i32 word;
    i32 kinds;     // BXK_*: where it is one
};
static FlowWord const flowwords[] = {  // as they are written: End is a box
    {"subgraph",  FLW_GROUP,     BXK_FLOW},
    {"end",       FLW_END,       BXK_FLOW},
    {"direction", FLW_DIR,       BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"classDef",  FLW_CLASSDEF,  BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"class",     FLW_CLASS,     BXK_FLOW | BXK_STATE | BXK_ER},
    {"cssClass",  FLW_CLASS,     BXK_CLASS},
    {"style",     FLW_STYLE,     BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"linkStyle", FLW_LINKSTYLE, BXK_FLOW},
    {"click",     FLW_CLICK,     BXK_FLOW | BXK_STATE | BXK_CLASS},
    {"link",      FLW_CLICK,     BXK_CLASS},
    {"callback",  FLW_CLICK,     BXK_CLASS},
    {"title",     FLW_TITLE,     BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"accTitle",  FLW_ACCTITLE,  BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"accDescr",  FLW_ACCDESCR,  BXK_FLOW | BXK_STATE | BXK_CLASS | BXK_ER},
    {"state",     FLW_STATE,     BXK_STATE},
    {"note",      FLW_NOTE,      BXK_STATE | BXK_CLASS},
    {"scale",     FLW_NOTHING,   BXK_STATE},
    {"hide",      FLW_NOTHING,   BXK_STATE},
    {"class",     FLW_BOX,       BXK_CLASS},
    {"namespace", FLW_SPACE,     BXK_CLASS},
};

// The way a word says to go, or GD_SAME.
static i32 dgdirection(Str s)
{
    static struct { Str name; i32 dir; } const dirs[] = {
        {"TB", GD_TB}, {"TD", GD_TB}, {"BT", GD_BT}, {"LR", GD_LR}, {"RL", GD_RL},
        {"v",  GD_TB}, {"^",  GD_BT}, {">",  GD_LR}, {"<",  GD_RL},
    };
    for (i32 i = 0; i < countof(dirs); i++) {
        if (equalfold(dirs[i].name, s)) {
            return dirs[i].dir;
        }
    }
    return GD_SAME;
}

struct FlowKey {  // a statement that begins with a keyword
    i32 word;     // FLW_*, FLW_NONE if it is about boxes
    iz  rest;     // what follows it
};

static b32 flowlinked(FlowParse *p, i32 word, iz i, iz rest);

// What the statement at i is. A keyword is a box's name where a link or a
// label follows: class[Class], end --> A.
static FlowKey flowkey(FlowParse *p, iz i)
{
    Str     s   = p->s;
    FlowKey r   = {};
    iz      end = i;
    for (; end<s.len && letter(s[end]); end++) {}
    Str word = span(s.data+i, s.data+end);
    for (i32 k = 0; k<countof(flowwords) && !r.word; k++) {
        FlowWord w  = flowwords[k];
        b32      is = w.name==word || (p->kind==BXK_STATE && equalfold(w.name, word));
        r.word = is && w.kinds&p->kind ? w.word : FLW_NONE;
    }
    r.rest = flowskip(s, end, 0);
    b32 over = flowover(s, r.rest);
    u8  next = over ? 0 : s[r.rest];
    b32 near = r.rest==end && !over;  // it goes on: end1, class-a
    b32 box  = next && (flowarrow(s, r.rest).end || next=='&' || next==',');
    switch (r.word) {
    case FLW_NONE:
        break;
    case FLW_GROUP:
        box |= near && next!='[' && next!='"';
        break;
    case FLW_END:
        box |= near;
        break;
    case FLW_DIR: {
        iz e = r.rest;
        for (; e<s.len && letter(s[e]); e++) {}
        box |= near || dgdirection(span(s.data+r.rest, s.data+e))==GD_SAME;
    } break;
    case FLW_ACCTITLE:
    case FLW_ACCDESCR:
        break;
    case FLW_TITLE:
        box |= over || (near && next!=':') || cpin("[({", next) ||
               startswith(cuthead(s, r.rest), ":::");
        break;
    default:
        box |= over || near || cpin("[({:", next);
        break;
    }
    b32 says = p->kind==BXK_STATE && (word=="state" || word=="title");  // whatever follows
    box |= r.word && !box && !says && p->kind!=BXK_FLOW && flowlinked(p, r.word, i, r.rest);
    r.word = box ? FLW_NONE : r.word;
    return r;
}

// The end of a text at i that ends with its statement, though not with a ;
// in an entity, nor one with only more text after it (failed; again).
static iz flowtail(FlowParse *p, iz i)
{
    Str s = p->s;
    if (i >= p->tailend) {  // each line is looked through once
        p->tail = 0;
        for (p->tailend = i; p->tailend<s.len && s[p->tailend]!='\n'; p->tailend++) {
            iz  k    = p->tailend;
            b32 line = k && s[k]==s[k-1] && cpin("-=.", s[k]);
            p->tail = line || cpin(":{}", s[k]) ? k : p->tail;
        }
    }
    for (; i < s.len; i++) {
        iz n = s[i]=='#' || s[i]=='&' ? dgentity(cuthead(s, i)).len : 0;
        if (n) {
            i += n - 1;
        } else if (flowover(s, i)) {
            iz next = flowskip(s, i + (s[i]==';'), 0);
            if (s[i]!=';' || i<p->tail || flowover(s, next) || flowkey(p, next).word) {
                break;
            }
        }
    }
    return i;
}

// Where the style at i ends: with its statement, but for a ; between two of
// what it asks for (fill:#f9f;stroke:#333), though not in Mermaid.
static iz flowstyled(Str s, iz i)
{
    for (; i<s.len && s[i]!='\n'; i++) {
        if (flowover(s, i)) {
            iz k = flowskip(s, i+1, 0);
            iz e = k;
            for (; e<s.len && (letter(s[e]) || s[e]=='-'); e++) {}
            if (e==k || e+1>=s.len || s[e]!=':' || s[e+1]==':') {
                break;
            }
        }
    }
    return i;
}

static FlowCss flowcss(Str s)
{
    FlowCss r = {};
    while (s.len) {
        iz  n    = 0;
        b32 call = 0;  // in rgb(1, 2, 3)
        for (; n<s.len && (call || (s[n]!=',' && s[n]!=';')); n++) {
            call = s[n]=='(' || (call && s[n]!=')');
        }
        Cut c   = cut(takehead(s, n), ':');
        Str key = trim(c.head);
        Str val = trim(c.tail);
        iz  bang = find(val, "!");  // !important
        val = bang<0 ? val : trim(takehead(val, bang));
        iz  num = 0;
        for (; num<val.len && (digit(val[num]) || val[num]=='.'); num++) {}
        Float f = chartnum(takehead(val, num));
        if (equalfold(key, "fill") || equalfold(key, "background") ||
                equalfold(key, "background-color")) {
            r.fill  = dgcolor(val);
            r.said |= FLC_FILL;
        } else if (equalfold(key, "stroke")) {
            r.stroke = dgcolor(val);
            r.said  |= FLC_STROKE;
        } else if (equalfold(key, "stroke-width")) {
            r.heavy = f.ok && f.val>=3;
            r.said |= FLC_WIDTH;
        } else if (equalfold(key, "stroke-dasharray")) {
            r.dashed = f.ok && f.val>0;
            r.said  |= FLC_DASH;
        }
        s = cuthead(s, n + (n<s.len));
    }
    return r;
}

static FlowCss flowmerge(FlowCss a, FlowCss b)  // b over a
{
    a.fill   = b.said&FLC_FILL   ? b.fill   : a.fill;
    a.stroke = b.said&FLC_STROKE ? b.stroke : a.stroke;
    a.heavy  = b.said&FLC_WIDTH  ? b.heavy  : a.heavy;
    a.dashed = b.said&FLC_DASH   ? b.dashed : a.dashed;
    a.said  |= b.said;
    return a;
}

// classDef a,b fill:... and style a,b fill:...
static void flowstyle(FlowParse *p, Str s, b32 classes)
{
    iz css = find(s, ":");
    for (; css>0 && (letter(s[css-1]) || s[css-1]=='-'); css--) {}
    if (css > 0) {
        FlowCss t = flowcss(cuthead(s, css));
        for (Cut c = {{}, takehead(s, css), 1}; c.ok;) {
            c = cut(c.tail, ',');
            Str id = trim(c.head);
            if (id.len) {
                FlowName *n  = flowname(p, id);
                FlowCss  *to = classes ? &n->css : &n->style;
                *to = flowmerge(*to, t);
            }
        }
    }
}

// Whether a group's title without brackets or quotes ends at i.
static b32 flowtitled(Str s, iz i)
{
    return flowover(s, i) || startswith(cuthead(s, i), ":::");
}

// Opens a group in the open one: that of this name, if it was there before
// (or anywhere, if far), else a new one. Null when there are too many.
static FlowGroup *flowopen(FlowParse *p, FlowName *n, b32 far)
{
    i32 in   = p->depth ? p->stack[p->depth-1] : -1;
    i32 g    = n ? n->group-1 : -1;
    b32 open = 0;
    for (i32 k = 0; k < p->depth; k++) {
        open |= p->stack[k] == g;
    }
    if (g<0 || open || (!far && p->groups[g].b.parent!=in)) {
        if (p->ngroups == DG_GRPMAX) {
            flowlarge(p);
            return 0;
        }
        g = p->ngroups++;
        FlowGroup *r = p->groups + g;
        if (!n || n->group) {  // the name is another's
            Str id = n ? n->id : Str{};
            n     = chartalloc<FlowName>(p->scratch, 1);
            n     = n ? n : &p->spare;
            n->id = id;
        }
        n->group    = g + 1;
        r->name     = n;
        r->b.parent = in;
        r->b.dir    = GD_SAME;
    }
    p->groups[g].closed  = 0;
    p->stack[p->depth++] = g;
    return p->groups + g;
}

// Closes the open group, with the part of it that is open.
static void flowclose(FlowParse *p)
{
    for (b32 part = 1; part && p->depth;) {
        FlowGroup *g = p->groups + p->stack[--p->depth];
        g->closed = 1;
        part      = g->part;
    }
}

// The group that begins at the cursor: subgraph id [title], subgraph title.
static void flowgroup(FlowParse *p)
{
    Str  s     = p->s;
    iz   at    = p->i;
    Str  id    = {};
    Str  title = {};
    iz   open  = at;
    if (at<s.len && s[at]=='"') {
        FlowId q = flowid(s, at);
        Str    t = q.end ? Str{} : flowquoted(s, at, "").s;  // over lines
        iz     k = at + t.len;
        if (t.len && flowtitled(s, flowskip(s, k, 0))) {
            q = {flowunquote(t), k, 0};
        }
        open  = flowskip(s, q.end ? q.end : at+1, 0);
        id    = q.s;
        title = q.end ? span(s.data+at, s.data+q.end) : title;
    } else {
        for (; !flowtitled(s, open) && !cpin("[({", s[open]); open++) {}
    }
    FlowBracket t = {};
    if (!flowover(s, open) && cpin("[({", s[open])) {
        t = flowbracket(s, open);
        b32 quoted = t.s.len && t.s[0]=='"';
        iz  after  = flowskip(s, t.end, 0);
        b32 last   = flowover(s, after) || startswith(cuthead(s, after), ":::");
        t.end = last && (s[open]=='[' || quoted) ? t.end : 0;
    }
    if (t.end) {
        id    = id.len ? id : trim(span(s.data+at, s.data+open));
        title = t.s;
        p->i  = flowskip(s, t.end, 0);
    } else {  // all of it is the title
        iz end = open;
        for (; !flowtitled(s, end); end++) {}
        title = title.len && flowskip(s, open, 0)==end ? title : trim(span(s.data+at, s.data+end));
        id    = id.len ? id : trim(span(s.data+at, s.data+open));
        p->i  = end;
    }

    FlowGroup *g = flowopen(p, id.len ? flowname(p, id) : 0, 0);
    if (!g) {
        return;
    } else if (!g->said) {
        g->said    = 1;
        g->b.label = flowlabel(p, title);
    }
    if (startswith(cuthead(s, p->i), ":::")) {
        iz beg = p->i + 3;
        p->i = flowword(s, beg);
        flowuse(p, g->name, span(s.data+beg, s.data+p->i));
    }
}

static void flowaddlink(FlowParse *p, iz at, BoxLink b, i32 from, i32 to)
{
    if (p->nlinks == DG_LINKMAX) {
        flowlarge(p);
        return;
    }
    b.from = from;
    b.to   = to;
    p->linkat[p->nlinks]  = at;
    p->links[p->nlinks++] = b;
}

// Boxes and the links that join them: A, or A & B --> C --> D. Each on one
// side of a link is joined to each on the other.
static void flowchain(FlowParse *p)
{
    Str      s     = p->s;
    iz       at    = p->i;
    i32      nbox  = 0;
    i32      first = p->nlinks;  // of those of the last link
    FlowBox  b     = {};
    FlowLink l     = {};
    for (i32 side = 0;; side = !side) {
        p->nends[side] = 0;
        for (b32 more = 1; more;) {
            b = flowbox(p, !nbox);
            nbox++;
            if (b.node>=0 && p->nends[side]==DG_BOXMAX) {
                flowlarge(p);
            }
            if (p->why->set) {
                return;
            } else if (b.node >= 0) {
                p->ends[side][p->nends[side]++] = b.node;
            }
            iz k = flowskip(s, p->i, 0);
            more = k<s.len && (s[k]=='&' || s[k]==',');
            p->i = more ? flowskip(s, k+1, 1) : p->i;
        }
        l.b.label = l.b.label.len ? flowlabel(p, l.b.label) : Str{};
        for (i32 i = 0; i<p->nends[!side] && l.ok; i++) {
            for (i32 k = 0; k < p->nends[side]; k++) {
                flowaddlink(p, at, l.b, p->ends[!side][i], p->ends[side][k]);
            }
        }

        at = flowskip(s, p->i, 1);
        l  = flowlink(p, 1);
        if (!l.ok || p->why->set) {
            break;
        }
        first = p->nlinks;
        iz k = flowskip(s, p->i, 1);
        if (k>flowskip(s, p->i, 0) && flowkey(p, k).word) {  // another statement's
            flowfail(p, at, "no box after the link");
            return;
        }
        p->i = k;
    }

    iz k = flowskip(s, p->i, 0);
    if (nbox==1 && p->depth && !b.name->listed) {
        b.name->listed = p->stack[p->depth-1] + 1;
    }
    if (k<s.len && s[k]==':' && (nbox>1 || b.node>=0)) {
        // A --> B: text and A: text, as other diagrams have them
        iz  end  = flowtail(p, k+1);
        Str text = flowlabel(p, span(s.data+k+1, s.data+end));
        for (i32 i = first; i < p->nlinks; i++) {
            p->links[i].label = p->links[i].label.len ? p->links[i].label : text;
        }
        if (nbox == 1) {
            p->nodes[b.node].b.label = text;
            p->nodes[b.node].said    = 1;
        }
        p->i = end;
    } else if (nbox==1 && b.bare && b.several) {
        flowfail(p, k, "can't read ", b.name->id);
    } else if (!flowover(s, k)) {
        flowfail(p, k, "can't read ", flowrest(s, k));
    }
}

// What follows a name at the cursor, if it does: the classes it is of, as
// :::a or :::a,b.
static void flowclasses(FlowParse *p, FlowName *n)
{
    Str s = p->s;
    iz  k = flowskip(s, p->i, 0);
    if (startswith(cuthead(s, k), ":::")) {
        iz beg = k + 3;
        p->i = flowword(s, beg);
        flowuse(p, n, span(s.data+beg, s.data+p->i));
    }
}

// One more row for a table; one that is last comes after all that aren't.
static void flowrow(FlowParse *p, FlowNode *n, BoxRow b, b32 last)
{
    FlowRow *r = p->nrows<DG_ROWSMAX ? chartalloc<FlowRow>(p->scratch, 1) : 0;
    if (!r) {
        flowlarge(p);
        return;
    }
    p->nrows++;
    n->b.nrows++;
    r->b    = b;
    r->last = last;
    (n->last ? n->last->next : n->first) = r;
    n->last = r;
}

static Str flowletters(Str s, iz i)  // the word at i
{
    iz end = i;
    for (; end<s.len && letter(s[end]); end++) {}
    return span(s.data+i, s.data+end);
}

static Str flowkeep(FlowParse *p, Str s)  // in perm
{
    u8 *r = dgkeep(p->perm, s.data, (i32)s.len);
    if (!r) {
        flowlarge(p);
    }
    return {r, r ? s.len : 0};
}

// A text of a kind in which each is Markdown, unlike what are names or code.
static Str flowmarked(FlowParse *p, Str s)
{
    return flowlabel(p, s, DGT_MARKED);
}

// a and b in one, in scratch.
static Str flowjoin(FlowParse *p, Str a, Str b)
{
    u8 *r = chartalloc<u8>(p->scratch, a.len + b.len);
    if (!r) {
        flowlarge(p);
        return {};
    }
    copybytes(r, a.data, a.len);
    copybytes(r + a.len, b.data, b.len);
    return {r, a.len + b.len};
}


// The statements of a state diagram

// The end of the word of a state's name at i: anything but where a link,
// a text or a composite state begins.
static iz stateword(Str s, iz i)
{
    while (i<s.len && !whitespace(s[i]) && !cpin(":;{}\"", s[i])) {
        Str rest = cuthead(s, i);
        iz  dots = flowrun(s, i, '.');
        Str next = cuthead(rest, dots);
        b32 mark = dots ? !startswith(next, "--") && !startswith(next, "-.") :  // as in Inc.-->B
                          cpin("-=<~", s[i]) || s[i]>=0x80;
        if (startswith(rest, "<<") || startswith(rest, "%%") || (mark && flowarrow(s, i).end)) {
            break;
        }
        i += dots ? dots : 1;
    }
    return i;
}

// The name of a state at i, in quotes or not. Several words are one name,
// though not in Mermaid, but one that begins with a # begins a comment.
static FlowId stateid(Str s, iz i)
{
    if (i<s.len && s[i]=='"') {
        return flowid(s, i);
    }
    FlowId r = {};
    r.end = stateword(s, i);
    for (iz end = r.end; end > i;) {
        iz beg = flowskip(s, end, 0);
        end = beg>end && !flowover(s, beg) && !cpin("[#", s[beg]) ? stateword(s, beg) : beg;
        if (end==beg || equalfold(span(s.data+beg, s.data+end), "as")) {
            break;
        }
        r.end     = end;
        r.several = 1;
    }
    r.s = span(s.data+i, s.data+r.end);
    return r;
}

// The start or the end that [*] is in the composite state that is open. Its
// name is one that nothing else has: so many zeros.
static FlowName *statedot(FlowParse *p, b32 end)
{
    static u8 const zeros[2*(DG_GRPMAX + 1)] = {};
    i32       g = p->depth ? p->stack[p->depth-1]+1 : 0;
    FlowName *r = flowname(p, {(u8 *)zeros, 2*g + !!end + 1});
    if (!r->node) {
        FlowNode *b = flownode(p, r);
        b->said    = 1;
        b->b.shape = end ? BXS_STOP : BXS_DOT;
    }
    return r;
}

// A state's text: its label, or one more line under that.
static void statetext(FlowParse *p, FlowNode *b, Str s)
{
    BoxRow r = {};
    r.cell[0] = flowmarked(p, s);
    if (!r.cell[0].len) {
        return;
    } else if (b->said && b->b.label.len) {
        flowrow(p, b, r, 0);
    } else {
        b->b.label = r.cell[0];
        b->b.shape = b->b.shape==BXS_BAR ? BXS_ROUND : b->b.shape;  // no bar has text
        b->said    = 1;
    }
}

// What a state is for: <<fork>>, <<join>>, <<choice>>, or in [[ ]]. Returns
// the place after it, or 0.
static iz statemark(FlowParse *p, FlowNode *b, iz i)
{
    Str rest = cuthead(p->s, i);
    b32 old  = startswith(rest, "[[");
    Str shut = old ? Str("]]") : Str(">>");
    iz  end  = old || startswith(rest, "<<") ? flowshut(p->s, i, shut) : -1;
    if (end < 0) {
        return 0;
    }
    Str w     = trim(span(rest.data+2, rest.data+end));
    i32 shape = equalfold(w, "fork") || equalfold(w, "join") ? BXS_BAR     :
                equalfold(w, "choice")                       ? BXS_DIAMOND :
                equalfold(w, "start")                        ? BXS_DOT     :
                equalfold(w, "end")                          ? BXS_STOP    : BXS_ROUND;
    b->b.shape = shape==BXS_BAR && b->b.label.len ? (i32)BXS_ROUND : shape;
    if (shape!=BXS_ROUND && !b->said) {
        b->b.label = {};
        b->said    = 1;
    }
    return i + end + 2;
}

// X --> Y : text, X : text, or a state alone, which may have its label
// before its name (state "text" as X), what it is for, and what is in it.
static void statechain(FlowParse *p)
{
    Str       s     = p->s;
    iz        at    = p->i;
    i32       from  = -1;
    b32       bare  = 1;
    b32       own   = 0;
    i32       first = p->nlinks;
    FlowId    id    = {};
    FlowName *name  = 0;
    FlowNode *b     = 0;
    FlowLink  l     = {};
    for (i32 n = 0;; n++) {
        iz beg = p->i;
        iz no  = startswith(cuthead(s, beg), "\"\"") ? flowskip(s, beg+2, 0) : 0;
        iz one = n && flowletters(s, beg)=="state" ? flowskip(s, beg+5, 0) : beg;
        id = stateid(s, one);  // the X of --> state X, if that is one word
        id = one>beg && (one==beg+5 || !id.s.len || id.several) ? stateid(s, beg) : id;
        if (no && equalfold(flowletters(s, no), "as")) {  // "" as X
            id   = stateid(s, flowskip(s, no+2, 0));
            bare = 0;
        }
        if (!id.s.len) {
            b32 none = flowover(s, beg) || s[beg]=='}' || flowarrow(s, beg).end;
            Str  why  = n ? Str("no state after the link") : "no state before the link";
            flowfail(p, n ? at : beg, none ? why : "can't read ", none ? Str{} : flowrest(s, beg));
            return;
        }
        iz  as    = flowskip(s, id.end, 0);
        Str label = {};
        if (equalfold(flowletters(s, as), "as") && as>id.end) {
            FlowId b2    = stateid(s, flowskip(s, as+2, 0));
            b32    other = s[beg]!='"' && b2.s.len && s[flowskip(s, as+2, 0)]=='"';  // X as "text"
            if (b2.s.len) {
                label  = other ? b2.s : id.s;
                id.s   = other ? id.s : b2.s;
                id.end = b2.end;
                bare   = 0;
            }
        }
        name = id.s=="[*]" ? statedot(p, n>0) : flowname(p, id.s);
        own  = name->own;
        b    = flownode(p, name);
        p->i = id.end;
        if (label.len) {
            statetext(p, b, label);
        }
        for (iz k = p->i; k;) {
            flowclasses(p, name);
            k     = statemark(p, b, flowskip(s, p->i, 0));
            p->i  = k ? k : p->i;
            bare &= !k;
        }
        if (n) {
            flowaddlink(p, at, l.b, from, name->node-1);
            p->nodes[from].name->link = 1;
            name->link = 1;
        }
        from = name->node - 1;
        if (p->why->set) {
            return;
        }

        at = flowskip(s, p->i, 0);
        l  = flowlink(p, 0);
        if (!l.ok || p->why->set) {
            break;
        }
        first     = p->nlinks;
        l.b.label = l.b.label.len ? flowmarked(p, l.b.label) : Str{};
        p->i      = flowskip(s, p->i, 0);
    }

    iz k = flowskip(s, p->i, 0);
    if (k<s.len && s[k]==':') {
        iz  end  = flowtail(p, k+1);
        Str text = span(s.data+k+1, s.data+end);
        p->i = end;
        if (first < p->nlinks) {
            BoxLink *to = p->links + p->nlinks-1;
            to->label = to->label.len ? to->label : flowmarked(p, text);
        } else {
            statetext(p, b, text);
        }
    } else if (k<s.len && s[k]=='{' && first==p->nlinks) {
        name->own = own;  // this is no box in it
        flowopen(p, name, 1);
        p->i = k + 1;
    } else if (bare && id.several && first==p->nlinks) {
        flowfail(p, k, "can't read ", id.s);
    } else if (!flowover(s, k) && !cpin("}#", s[k])) {
        flowfail(p, k, "can't read ", flowrest(s, k));
    }
}

// -- in a composite state: what follows goes on beside what was before.
static void statepart(FlowParse *p)
{
    i32 g = p->stack[p->depth-1];
    if (p->groups[g].part) {
        p->groups[g].closed = 1;
        p->depth--;
    } else {
        i32        at = p->ngroups;
        FlowGroup *r  = flowopen(p, 0, 0);
        if (!r) {
            return;
        }
        r->part   = 1;
        r->closed = 1;
        p->depth--;
        for (i32 i = 0; i < p->nnodes; i++) {
            i32 *in = &p->nodes[i].b.group;
            *in = *in==g ? at : *in;
        }
        for (i32 i = 0; i < at; i++) {
            i32 *in = &p->groups[i].b.parent;
            *in = *in==g ? at : *in;
        }
    }
    FlowGroup *r = flowopen(p, 0, 0);
    if (r) {
        r->part = 1;
    }
}



// The statements of a class diagram

struct ClassId {
    Str s;      // what others call it by
    Str label;  // with its types: List~T~
    iz  end;    // 0: there is none
};

// The end of the types after a class's name at i, ~T~ or <T>, or i.
static iz classtyped(Str s, iz i)
{
    u8 open = i<s.len ? s[i] : 0;
    u8 next = i+1<s.len ? s[i+1] : 0;
    iz end  = i;
    for (iz k = i+1; k<s.len && (open=='~' || (open=='<' && alnum(next))); k++) {
        if (cpin("\n{[\":", s[k]) || startswith(cuthead(s, k), "--") ||
                startswith(cuthead(s, k), "..") || startswith(cuthead(s, k), "<|")) {
            break;
        }
        end = s[k]==(open=='~' ? '~' : '>') ? k+1 : end;
    }
    return end;
}

// The name of a class or a namespace at i, in quotes, in backquotes or
// neither, and its types.
static ClassId classid(Str s, iz i)
{
    ClassId r = {};
    u8      q = i<s.len && (s[i]=='`' || s[i]=='"') ? s[i] : 0;
    iz      k = i + (q != 0);
    for (; k < s.len; k++) {
        u8  c    = s[k];
        u8  next = k+1<s.len ? s[k+1] : ' ';
        b32 line = (c=='-' && cpin("->.|", next)) || (c=='.' && (next=='.' || next=='-'));
        b32 deep = c==':' && next==':' && k+2<s.len && s[k+2]!=':' && !line;  // std::vector
        if (q ? c==q || c=='\n' : whitespace(c) || line || (cpin("<>|*\"`{}[]():~,;", c) && !deep)) {
            break;
        }
        k += deep && !q;
    }
    r.s = span(s.data+i+(q != 0), s.data+k);
    if ((q && (k==s.len || s[k]!=q)) || !trim(r.s).len) {
        return {};
    }
    k      += q != 0;
    r.end   = classtyped(s, k);
    r.label = r.end>k ? span(s.data+i, s.data+r.end) : r.s;
    r.s     = trim(r.s);
    return r;
}

// Makes ~s <s and >s, in place: List~List~int~~. One opens where a name
// follows and enough of them are left.
static Str classtypes(Str s)
{
    i32 left = 0;
    i32 open = 0;
    for (iz i = 1; i < s.len; i++) {  // a first one says who may see it
        left += s[i] == '~';
    }
    for (iz i = 1; i < s.len; i++) {
        if (s[i] == '~') {
            u8  next = i+1<s.len ? s[i+1] : 0;
            b32 name = alnum(next) || next=='_' || next=='[' || next>=0x80;
            left--;
            if (left>open && (name || !open)) {
                s[i] = '<';
                open++;
            } else if (open) {
                s[i] = '>';
                open--;
            }
        }
    }
    return s;
}

// The class whose name is at the cursor, or null with why set.
static FlowNode *classnode(FlowParse *p)
{
    iz      at = p->i;
    ClassId id = classid(p->s, at);
    if (!id.end) {
        b32 none = flowover(p->s, at);
        flowfail(p, at, none ? Str("no class there") : "can't read ", none ? Str{} : flowrest(p->s, at));
        return 0;
    }
    FlowNode *r = flownode(p, flowname(p, id.s));
    if (!r->said && id.label.len>id.s.len) {
        r->b.label = classtypes(flowlabel(p, id.label));
        r->said    = 1;
    }
    p->i = id.end;
    flowclasses(p, r->name ? r->name : &p->spare);
    return p->why->set ? 0 : r;
}

// What a class is, <<interface>>, for the line above its name.
static void classabove(FlowParse *p, FlowNode *n, Str s)
{
    Str t = flowlabel(p, trim(s));
    if (t.len && n->nabove<DG_LINEMAX) {
        Str line = flowjoin(p, n->b.above, n->nabove ? Str("\n\xc2\xab") : "\xc2\xab");
        n->b.above = flowjoin(p, flowjoin(p, line, t), "\xc2\xbb");
        n->nabove++;
    }
}

// A line of a class: what it is, an attribute, or a method, with what that
// returns after a colon. A comment may follow it.
static void classmember(FlowParse *p, FlowNode *n, Str s)
{
    s = trim(s);
    iz note = find(s, "%%");
    s = !note || (note>0 && flowover(s, note)) ? trim(takehead(s, note)) : s;
    s = endswith(s, ";") && !dgentityends(s) ? trim(cuttail(s, 1)) : s;
    if (!s.len) {
        return;
    } else if (startswith(s, "<<") && endswith(s, ">>") && s.len>4) {
        classabove(p, n, cuttail(cuthead(s, 2), 2));
        return;
    }
    iz close = s.len;
    for (; close && s[close-1]!=')'; close--) {}
    b32 method = close > 1;
    Str type   = method ? cuthead(s, close) : Str{};
    u8  mark   = type.len ? type[0] : s[s.len-1];  // * or $, there or at the end
    if (type.len && mark!='*' && mark!='$') {
        mark = type[type.len-1];
        type = mark=='*' || mark=='$' ? cuttail(type, 1) : type;
    } else if (type.len) {
        type = cuthead(type, 1);
    }
    type = trim(type);
    type = trim(startswith(type, ":") ? cuthead(type, 1) : type);
    Str head = method ? takehead(s, close) : mark=='*' || mark=='$' ? cuttail(s, 1) : s;
    BoxRow r = {};
    r.slant   = mark == '*';
    r.under   = mark == '$';
    r.cell[0] = classtypes(flowlabel(p, type.len ? flowjoin(p, flowjoin(p, head, " : "), type) : head));
    flowrow(p, n, r, method);
}

// The lines in the { } of a class, from the cursor on. Those of it alone
// are parted by ;.
static void classbody(FlowParse *p, FlowNode *n)
{
    Str s     = p->s;
    iz  open  = p->i - 1;
    iz  beg   = p->i;
    i32 depth = 0;
    b32 text  = 0;  // in quotes, where a ; is none, nor is an entity's
    for (; p->i<s.len && !p->why->set; p->i++) {
        u8 c = s[p->i];
        iz e = c=='&' || c=='#' ? dgentity(cuthead(s, p->i)).len : 0;
        if (e) {
            p->i += e - 1;
            continue;
        }
        text = c=='"' ? !text : text && c!='\n';
        b32 one = c==';' && s[p->i-1]=='\'' && p->i+1<s.len && s[p->i+1]=='\'';
        b32 end = c=='}' && !depth;
        if (c=='\n' && depth>0) {  // the next class begins, so this has no end
            break;
        }
        if (end || c=='\n' || (c==';' && !depth && !text && !one)) {
            classmember(p, n, span(s.data+beg, s.data+p->i));
            beg   = p->i + 1;
            depth = 0;
        }
        depth += (c=='{') - (c=='}' && !end);
        if (end) {
            p->i++;
            return;
        }
    }
    flowfail(p, open, "no } for its {");
}

// class Name with ["a label"], :::a, <<what it is>> and { members }.
static void classbox(FlowParse *p)
{
    Str       s = p->s;
    FlowNode *n = classnode(p);
    if (n) {
        n->b.group = p->depth ? p->stack[p->depth-1] : n->placed ? n->b.group : -1;
        n->placed  = 1;
    }
    while (n && !p->why->set) {
        iz  k    = flowskip(s, p->i, 0);
        iz  next = flowskip(s, p->i, 1);
        Str rest = cuthead(s, k);
        iz  end  = startswith(rest, "<<") ? flowshut(s, k, ">>") : -1;
        if (startswith(rest, "[")) {
            FlowBracket t = flowbracket(s, k);
            if (!t.end) {
                flowfail(p, k, "no ] after ", flowrest(s, k+1));
                return;
            }
            n->b.label = flowmarked(p, t.s);
            n->said    = 1;
            p->i       = t.end;
            flowclasses(p, n->name);
        } else if (end >= 0) {
            classabove(p, n, span(rest.data+2, rest.data+end));
            p->i = k + end + 2;
        } else if (next<s.len && s[next]=='{') {
            p->i = next + 1;
            classbody(p, n);
            return;
        } else {
            if (!flowover(s, k) && s[k]!='}') {
                flowfail(p, k, "can't read ", flowrest(s, k));
            }
            return;
        }
    }
}

struct ClassMark { Str s; i32 head; };
static ClassMark const classmarks[] = {
    {"<|", BXH_TRIANGLE}, {"|>", BXH_TRIANGLE}, {"()", BXH_BALL}, {"<", BXH_OPEN},
    {">",  BXH_OPEN},     {"*",  BXH_FULL},     {"o",  BXH_DIAMOND},
};

// The mark that one end of a relation has at i.
static ClassMark classmark(Str s, iz i)
{
    for (i32 k = 0; k < countof(classmarks); k++) {
        ClassMark m    = classmarks[k];
        u8        next = i+m.s.len<s.len ? s[i+m.s.len] : 0;
        if (startswith(cuthead(s, i), m.s) && !(m.s=="o" && (alnum(next) || next=='_' || next>=0x80))) {
            return m;
        }
    }
    return {};
}

struct FlowRelation {
    BoxLink b;
    iz      end;  // 0: there is none
};

// The end of what says how many there are at an end of a relation, at i:
// "0..*", or without quotes a number, n, m, or a range of them, and a * too
// at its last end; or i.
static iz classmany(Str s, iz i, b32 last)
{
    if (i<s.len && s[i]=='"') {
        FlowId q = flowid(s, i);
        return q.end ? q.end : i+1<s.len && s[i+1]=='"' ? i+2 : i;
    }
    iz k = i;
    for (; k<s.len && (digit(s[k]) || cpin("nmN", s[k])); k++) {}
    if (k>i && startswith(cuthead(s, k), "..")) {
        iz e = k + 2;
        for (; e<s.len && (digit(s[e]) || cpin("*nmN", s[e])); e++) {}
        k = e>k+2 ? e : k;
    }
    k += k==i && last && k<s.len && s[k]=='*';
    return k<s.len && whitespace(s[k]) && (!last || classid(s, flowskip(s, k, 0)).end) ? k : i;
}

// Whether the marks and the line of a relation are at i, past how many.
static b32 classjoins(Str s, iz i)
{
    iz        k = flowskip(s, classmany(s, i, 0), 0);
    ClassMark a = classmark(s, k);
    iz        n = k + a.s.len;
    iz        e = n;
    for (; e<s.len && cpin("-.=", s[e]); e++) {}
    return e-n>=2 || (e>n && (a.head || classmark(s, e).head));
}

// The relation at i: <|--, ..>, "1" *-- "0..*".
static FlowRelation classrelation(FlowParse *p, iz i)
{
    FlowRelation r    = {};
    Str          s    = p->s;
    Str          t[2] = {};
    iz           k    = i;
    for (i32 side = 0; side < 2; side++) {
        iz end = classmany(s, k, side);
        t[side] = span(s.data+k, s.data+end);
        k       = side ? end : flowskip(s, end, 0);
        if (!side) {
            ClassMark a = classmark(s, k);
            iz        n = k + a.s.len;
            iz        e = n;
            for (; e<s.len && cpin("-.=", s[e]); e++) {
                r.b.line = s[e]=='.' ? BXL_DOTTED : r.b.line;
            }
            ClassMark b = classmark(s, e);
            if (e-n<2 && !(e>n && (a.head || b.head))) {
                return {};
            }
            r.b.head0  = a.head;
            r.b.head1  = b.head;
            r.b.minlen = 1;
            k = e + b.s.len;
            if (k<s.len && s[k]=='|') {  // -->|text|
                FlowText u = flowpiped(s, k+1);
                r.b.label  = u.s;
                k          = u.end ? u.end : k;
            }
            k = flowskip(s, k, 0);
        }
    }
    r.b.text0 = flowlabel(p, t[0]);
    r.b.text1 = flowlabel(p, t[1]);
    r.b.label = r.b.label.len ? flowmarked(p, r.b.label) : Str{};
    r.end     = k;
    return r;
}

// A relation, Name : member, <<what it is>> Name, or a class alone.
static void classline(FlowParse *p)
{
    Str s    = p->s;
    iz  at   = p->i;
    Str rest = cuthead(s, at);
    iz  end  = startswith(rest, "<<") ? flowshut(s, at, ">>") : -1;
    p->i = end<0 ? at : flowskip(s, at+end+2, 0);
    FlowNode *a = classnode(p);
    if (a && end>=0) {
        classabove(p, a, span(rest.data+2, rest.data+end));
    }
    b32 some = 0;
    while (a && !p->why->set) {
        iz           k = flowskip(s, p->i, 0);
        FlowRelation r = classrelation(p, k);
        if (r.end) {
            p->i = flowskip(s, r.end, 0);
            FlowNode *b = flowover(s, p->i) ? 0 : classnode(p);
            if (!b) {
                flowfail(p, k, "no class after the relation");
                return;
            }
            flowaddlink(p, at, r.b, (i32)(a - p->nodes), (i32)(b - p->nodes));
            some = 1;
            a    = b;
        } else if (k<s.len && s[k]==':') {
            iz stop = some ? flowtail(p, k+1) : k+1;
            for (; !some && stop<s.len && s[stop]!='\n'; stop++) {}
            Str text = span(s.data+k+1, s.data+stop);
            if (!some) {
                classmember(p, a, text);
            } else if (p->nlinks) {
                BoxLink *l = p->links + p->nlinks-1;
                l->label = l->label.len ? l->label : flowmarked(p, text);
            }
            p->i = stop;
            return;
        } else if (k<s.len && s[k]=='{' && !some) {
            p->i = k + 1;
            classbody(p, a);
            return;
        } else {
            if (!flowover(s, k) && s[k]!='}') {
                flowfail(p, k, "can't read ", flowrest(s, k));
            }
            return;
        }
    }
}

// namespace A.B { with ["a title"], maybe. It is in A if there is one, where
// B alone is the same.
static void classspace(FlowParse *p)
{
    Str     s  = p->s;
    iz      at = p->i;
    ClassId id = classid(s, at);
    iz      k  = flowskip(s, id.end, 0);
    FlowBracket t = id.end && k<s.len && s[k]=='[' ? flowbracket(s, k) : FlowBracket{};
    k = flowskip(s, t.end ? t.end : k, 1);
    if (!id.end || k>=s.len || s[k]!='{') {
        flowfail(p, at, "can't read namespace ", flowrest(s, at));
        return;
    }
    Str name = p->depth ? flowjoin(p, p->groups[p->stack[p->depth-1]].name->id, ".") : "\xff";
    i32 in   = -1;
    iz  most = 0;
    name = flowjoin(p, name, id.s);  // no class's name begins with \xff
    for (i32 i = 0; i < p->ngroups; i++) {
        Str of = p->groups[i].name->id;
        if (of.len>most && of.len<name.len && name[of.len]=='.' && startswith(name, of)) {
            in   = i;
            most = of.len;
        }
    }
    FlowGroup *g = flowopen(p, flowname(p, name), 1);
    if (g && !g->said) {
        g->b.parent = in;
        g->b.label  = t.end ? flowmarked(p, t.s) : flowlabel(p, cuthead(name, most+!!name.len));
        g->said     = 1;
    }
    p->i = k + 1;
}


// Notes, of states and of classes

// note right of X : text, or with the text on the lines up to end note;
// note for X "text"; and "text" alone, or with a name (as N1).
static void flownote(FlowParse *p)
{
    Str s    = p->s;
    iz  at   = p->i;
    Str w    = flowletters(s, at);
    iz  k    = flowskip(s, at+w.len, 0);
    Str of   = flowletters(s, k);
    b32 left = equalfold(w, "left") || equalfold(w, "top");
    b32 side = left || equalfold(w, "right") || equalfold(w, "bottom");
    b32 on   = side ? equalfold(of, "of") : equalfold(w, "for") || equalfold(w, "over");
    if (on) {
        p->i = side ? flowskip(s, k+of.len, 0) : k;
        i32 node = -1;
        if (p->kind == BXK_CLASS) {
            FlowNode *n = classnode(p);
            node = n ? (i32)(n - p->nodes) : -1;
        } else {
            FlowId    id = stateid(s, p->i);
            FlowName *n  = !id.s.len ? 0 : id.s=="[*]" ? statedot(p, 0) : flowname(p, id.s);
            if (n) {
                node = (i32)(flownode(p, n) - p->nodes);
                p->i = id.end;
            }
        }
        k = flowskip(s, p->i, 0);
        if (node < 0) {
            flowfail(p, at, "a note without what it is about");
            return;
        }
        Str text = {};
        if (k<s.len && s[k]=='"') {
            FlowText q = flowquoted(s, k, {});
            text = q.end ? q.s : flowrest(s, k);
            p->i = q.end ? q.end : k + text.len;
        } else if (k<s.len && s[k]==':') {
            p->i = flowtail(p, k+1);
            text = span(s.data+k+1, s.data+p->i);
        } else {
            iz end = k;
            for (; end < s.len; end++) {  // up to a line that is end note
                Str line = trim(flowrest(s, end));
                Str two  = flowletters(line, 0);
                Str end2 = cuthead(line, two.len);
                iz  note = find(end2, "%%");
                end2 = trim(note<0 ? end2 : takehead(end2, note));
                b32 last = equalfold(two, "end") && equalfold(end2, "note");
                if (last) {
                    text = span(s.data+k, s.data+end);
                    p->i = (iz)(line.data + line.len - s.data);
                    break;
                }
                for (; end<s.len && s[end]!='\n'; end++) {}
            }
            if (end >= s.len) {
                flowfail(p, at, "no end note for its note");
                return;
            }
        }
        if (p->nnotes == DG_BOXMAX) {
            flowlarge(p);
            return;
        }
        p->notes[p->nnotes++] = {flowmarked(p, text), node, left};
        return;
    }

    FlowText q = flowquoted(s, at, {});
    if (!q.end) {
        flowfail(p, at, "can't read note ", flowrest(s, at));
        return;
    }
    k = flowskip(s, q.end, 0);
    FlowId id = {};
    if (equalfold(flowletters(s, k), "as")) {
        id = stateid(s, flowskip(s, k+2, 0));
    }
    FlowName *n = id.s.len ? flowname(p, id.s) : chartalloc<FlowName>(p->scratch, 1);
    FlowNode *b = flownode(p, n ? n : &p->spare);
    b->b.shape = BXS_NOTE;
    b->b.label = flowmarked(p, q.s);
    b->said    = 1;
    p->i       = id.s.len ? id.end : q.end;
}


// The statements of an entity relationship diagram

// The name of an entity at i, in quotes or a word.
static FlowId erid(Str s, iz i)
{
    if (i<s.len && s[i]=='"') {
        return flowid(s, i);
    }
    iz k = i;
    for (; k<s.len && !whitespace(s[k]) && !cpin("{}[]|:\",;", s[k]); k++) {
        u8 next = k+1<s.len ? s[k+1] : ' ';
        if (cpin("-.", s[k]) && cpin("-.", next)) {
            break;
        }
    }
    return {span(s.data+i, s.data+k), k, 0};
}

// The entity whose name is at the cursor, with ["an alias"] and :::a; or
// null with why set.
static FlowNode *ernode(FlowParse *p)
{
    Str    s  = p->s;
    FlowId id = erid(s, p->i);
    if (!id.s.len) {
        flowfail(p, p->i, "can't read ", flowrest(s, p->i));
        return 0;
    }
    FlowNode *r = flownode(p, flowname(p, id.s));
    iz        k = flowskip(s, id.end, 0);
    if (!r->b.label.len && s[p->i]=='"') {
        r->b.label = flowmarked(p, id.s);
    }
    p->i = id.end;
    if (k<s.len && s[k]=='[') {
        FlowBracket t = flowbracket(s, k);
        if (!t.end) {
            flowfail(p, k, "no ] after ", flowrest(s, k+1));
            return 0;
        }
        r->b.label = r->said ? r->b.label : flowmarked(p, t.s);  // the first one counts
        r->said    = 1;
        p->i       = t.end;
    }
    flowclasses(p, r->name ? r->name : &p->spare);
    return p->why->set ? 0 : r;
}

struct ErMany {  // how many of an entity
    i32 head;    // BXH_*
    iz  end;     // 0: it isn't said
};

static ErMany ermany(Str s, iz i)
{
    static struct { Str s; i32 head; } const words[] = {  // of two that begin alike, the longer first
        {"one or zero",  BXH_MAYBE}, {"zero or one",  BXH_MAYBE},
        {"one or more",  BXH_SOME},  {"one or many",  BXH_SOME},  {"many(1)", BXH_SOME}, {"1+", BXH_SOME},
        {"zero or more", BXH_ANY},   {"zero or many", BXH_ANY},   {"many(0)", BXH_ANY},  {"0+", BXH_ANY},
        {"only one",     BXH_ONE},   {"one",          BXH_ONE},   {"1",       BXH_ONE},
        {"many",         BXH_ANY},
    };
    for (i32 k = 0; k < countof(words); k++) {
        Str w    = words[k].s;
        u8  next = i+w.len<s.len ? s[i+w.len] : ' ';
        if (i+w.len<=s.len && equalfold(span(s.data+i, s.data+i+w.len), w) && !alnum(next) && next!='_') {
            return {words[k].head, i+w.len};
        }
    }
    b32 many = 0;
    b32 none = 0;
    b32 one  = 0;
    iz  k    = i;
    for (; k<s.len && k<i+2 && cpin("|oO{}", s[k]); k++) {
        b32 zero = lowercase(s[k]) == 'o';
        u8  next = k+1<s.len ? s[k+1] : ' ';
        if (zero && (alnum(next) || next=='_' || next>=0x80)) {  // it is a name's
            break;
        }
        many |= s[k]=='{' || s[k]=='}';
        none |= zero;
        one  |= s[k] == '|';
    }
    ErMany r = {};
    r.end  = k>i ? k : 0;
    r.head = many ? (none ? BXH_ANY : one ? BXH_SOME : BXH_MANY) : none ? BXH_MAYBE : one ? BXH_ONE : BXH_NONE;
    return r;
}

// The relation at i: ||--o{, or in words, one to zero or more.
static FlowRelation errelation(FlowParse *p, iz i)
{
    FlowRelation r = {};
    Str          s = p->s;
    ErMany       a = ermany(s, i);
    iz           k = flowskip(s, a.end ? a.end : i, 0);
    Str          w = flowletters(s, k);
    b32          maybe = equalfold(w, "optionally");
    iz           e = maybe ? flowskip(s, k+w.len, 0) : k;
    if (equalfold(flowletters(s, e), "to")) {
        r.b.line = maybe ? BXL_DOTTED : BXL_SOLID;
        e       += 2;
    } else {
        for (e = k; e<s.len && cpin("-.", s[e]); e++) {
            r.b.line = s[e]=='.' ? BXL_DOTTED : r.b.line;
        }
        if (e-k < 2) {
            return {};
        }
    }
    k = flowskip(s, e, 0);
    ErMany b = ermany(s, k);
    r.b.head0  = a.head;
    r.b.head1  = b.head;
    r.b.minlen = 1;
    r.end      = b.end ? b.end : k;
    return r;
}

struct ErWord {
    Str s;
    iz  end;
    b32 key;  // PK, FK or UK
};

// A word of an attribute at i, with what is in its brackets: decimal(10, 2).
static ErWord erword(Str s, iz i)
{
    iz  k     = i;
    i32 depth = 0;
    for (; k<s.len && s[k]!='\n' && s[k]!='"'; k++) {
        b32 open  = cpin("([<", s[k]);
        b32 close = cpin(")]>", s[k]);
        if (!depth && (whitespace(s[k]) || s[k]=='}' || s[k]==',' || s[k]==';')) {
            break;
        }
        depth += open - (close && depth);
    }
    ErWord r = {span(s.data+i, s.data+k), k, 0};
    r.key = equalfold(r.s, "PK") || equalfold(r.s, "FK") || equalfold(r.s, "UK");
    return r;
}

// Whether a word begins what SQL says of a column after its name.
static b32 ersql(Str w)
{
    static Str const words[] = {
        "NOT", "NULL", "UNIQUE", "DEFAULT", "PRIMARY", "REFERENCES", "CHECK", "AUTO_INCREMENT",
        "AUTOINCREMENT", "FOREIGN", "NN",
    };
    i32 k = 0;
    for (; k<countof(words) && !equalfold(words[k], w); k++) {}
    return k < countof(words);
}

static b32 erkey(Str s, iz i)  // whether one is there: PK, FK or UK
{
    u8  c    = i+1<s.len ? lowercase(s[i]) : ' ';
    u8  next = i+2<s.len ? s[i+2] : ' ';
    return cpin("pfu", c) && lowercase(s[i+1])=='k' && !alnum(next) && next!='_';
}

// The attributes in an entity's { }, from the cursor on: type name, then
// maybe keys, a "comment", or NOT NULL and its like, which is one too. Two
// words are one, so four are two attributes, but a type may be of several:
// double precision x.
static void erbody(FlowParse *p, FlowNode *n)
{
    Str s    = p->s;
    iz  open = p->i - 1;
    Str rest = cuthead(s, p->i);
    iz  shut = find(rest, "}");
    b32 one  = shut>=0 && find(takehead(rest, shut), "\n")<0;  // all on this line
    while (!p->why->set) {
        p->i = flowskip(s, p->i, 1);
        if (p->i >= s.len) {
            flowfail(p, open, "no } for its {");
            return;
        } else if (s[p->i] == '}') {
            p->i++;
            return;
        } else if (s[p->i]==',' || s[p->i]==';') {
            p->i++;
            continue;
        }
        iz     beg    = p->i;
        i32    words  = 0;
        ErWord name   = {};
        ErWord second = {};
        iz     type   = beg;  // where that ends, before the name
        iz     first  = beg;  //   and before the second word
        for (iz k = beg; words < (one ? 2 : 8);) {  // as many as a type has, and an even number
            ErWord w = erword(s, k);
            if (w.end==k || (w.key && words) || (words>1 && ersql(w.s))) {
                break;
            }
            iz brace = find(w.s, "{");
            if (brace >= 0) {  // another entity begins, so this has no end, or it is no name
                b32 opens = words<2 && flowover(s, flowskip(s, k+brace+1, 0));
                flowfail(p, opens ? open : k, opens ? Str("no } for its {") : Str("can't read "),
                         opens ? Str{} : flowrest(s, k));
                return;
            }
            if (words && startswith(w.s, "(")) {  // of the word before: varying (255)
                name.s   = span(name.s.data, w.s.data+w.s.len);
                name.end = w.end;
                second   = words==2 ? name : second;
                k        = flowskip(s, w.end, 0);
                continue;
            }
            type   = words ? name.end : beg;
            name   = w;
            second = ++words==2 ? w : second;
            first  = words==2 ? type : first;
            k      = flowskip(s, w.end, 0);
        }
        if (!words) {
            flowfail(p, beg, "can't read ", flowrest(s, beg));
            return;
        } else if (words>2 && words%2==0) {
            name = second;
            type = first;
        }
        p->i = name.end;
        BoxRow r    = {};
        Str    keys = {};
        Str    said = {};
        for (i32 i = 0; i < ER_MORE; i++) {
            iz k = flowskip(s, p->i, 0);
            b32 comma = k<s.len && s[k]==',';
            iz  next  = comma ? flowskip(s, k+1, 0) : k;
            ErWord w  = erword(s, next);
            Str text  = {};
            if (w.key) {
                keys = keys.len ? flowjoin(p, flowjoin(p, keys, ", "), w.s) : w.s;
                p->i = w.end;
                continue;
            } else if (!comma && k<s.len && s[k]=='"') {
                iz end = k + 1;
                for (; end<s.len && s[end]!='"' && s[end]!='\n'; end++) {}
                text = span(s.data+k+1, s.data+end);
                p->i = end + (end<s.len && s[end]=='"');
            } else if (!comma && ersql(w.s)) {
                iz  end = k;
                b32 in  = 0;  // in single quotes: DEFAULT '{}'
                for (; end<s.len && s[end]!='\n' && s[end]!='"' && (in || s[end]!='}'); end++) {
                    in ^= s[end] == '\'';
                    if (!in && whitespace(s[end]) && erkey(s, end+1)) {
                        break;
                    }
                }
                text = trim(span(s.data+k, s.data+end));
                text = endswith(text, ",") || endswith(text, ";") ? cuttail(text, 1) : text;
                p->i = end;
            } else {
                break;
            }
            said = said.len && text.len ? flowjoin(p, flowjoin(p, said, ", "), text) : text.len ? text : said;
        }
        r.cell[0] = classtypes(flowlabel(p, name.s));
        r.cell[1] = classtypes(flowlabel(p, span(s.data+beg, s.data+type)));
        r.cell[2] = flowlabel(p, keys);
        r.cell[3] = said.len ? flowlabel(p, said) : Str{};
        flowrow(p, n, r, 0);
    }
}

// An entity, maybe with { attributes }, or a relation of two : its role.
static void erline(FlowParse *p)
{
    Str       s  = p->s;
    iz        at = p->i;
    FlowNode *a  = ernode(p);
    if (!a) {
        return;
    }
    iz           k = flowskip(s, p->i, 0);
    iz           e = flowskip(s, p->i, 1);
    FlowRelation r = errelation(p, k);
    if (r.end) {
        p->i = flowskip(s, r.end, 0);
        if (flowover(s, p->i)) {
            flowfail(p, k, "no entity after the relation");
            return;
        }
        FlowNode *b = ernode(p);
        if (!b) {
            return;
        }
        k = flowskip(s, p->i, 0);
        if (k<s.len && s[k]==':') {
            p->i      = flowtail(p, k+1);
            r.b.label = flowmarked(p, span(s.data+k+1, s.data+p->i));
            k         = p->i;
        }
        flowaddlink(p, at, r.b, (i32)(a - p->nodes), (i32)(b - p->nodes));
    } else if (e<s.len && s[e]=='{') {
        p->i = e + 1;
        erbody(p, a);
        return;
    }
    if (!flowover(s, k)) {
        flowfail(p, k, "can't read ", flowrest(s, k));
    }
}


// Any statement

// Whether a link has an end of that name, as far as is known.
static b32 stateknown(FlowParse *p, Str id)
{
    FlowName *n = p->known;
    for (u64 h = hash(id); n && !(n->id==id); h <<= 2) {
        n = n->child[h>>62];
    }
    return n && n->link;
}

// Whether the statement at i, that begins with a keyword up to rest, is
// about something of that name, as a link or a relation follows it. A
// state's name may have more words, and a text after it if nothing else has
// one there.
static b32 flowlinked(FlowParse *p, i32 word, iz i, iz rest)
{
    Str s = p->s;
    u8  c = rest<s.len ? lowercase(s[rest]) : ' ';
    if (word==FLW_ACCTITLE || word==FLW_ACCDESCR) {
        return 0;
    } else if (p->kind == BXK_STATE) {
        static Str const sides[] = {"left", "right", "over", "for", "top", "bottom"};
        FlowId id   = stateid(s, i);
        iz     k    = flowskip(s, id.end, 0);
        b32    text = id.several && k<s.len && s[k]==':' && !startswith(cuthead(s, k), ":::");
        b32    own  = word==FLW_CLASS || word==FLW_NOTHING || word==FLW_NOTE;
        for (i32 n = 0; n<countof(sides) && word==FLW_NOTE; n++) {
            own &= !equalfold(sides[n], flowletters(s, rest));
        }
        own      = word==FLW_STATE ? stateknown(p, id.s) : own;
        p->asked = word==FLW_STATE && text && !p->known ? k+1 : p->asked;
        return flowarrow(s, k).end || (text && own);
    } else if (p->kind == BXK_CLASS) {
        u8  next = rest+1<s.len ? s[rest+1] : ' ';
        b32 sign = cpin("|<>*\"-.", c) || (c=='o' && cpin("-.", next));
        return (sign || word!=FLW_TITLE) && classjoins(s, rest);
    }

    // One to Many is a title, and TO_DO an entity
    ErMany a    = ermany(s, rest);
    iz     k    = flowskip(s, a.end ? a.end : rest, 0);
    b32    line = k+1<s.len && cpin("-.", s[k]) && cpin("-.", s[k+1]);
    if (word == FLW_TITLE) {
        return line && a.end && a.end<=rest+2 && cpin("|o{}", c);
    }
    return line || (a.end && errelation(p, rest).end);
}

static void flowstatement(FlowParse *p)
{
    Str     s   = p->s;
    FlowKey key = flowkey(p, p->i);
    i32     w   = key.word;
    b32     all = w==FLW_END || w==FLW_DIR || w==FLW_CLASS || w==FLW_NOTHING;
    iz      end = key.rest;  // the statement's, but the others find their own
    for (; all && !flowover(s, end); end++) {}
    Str rest = trim(span(s.data+key.rest, s.data+end));
    p->i = key.word ? key.rest : p->i;
    switch (key.word) {
    case FLW_NONE:
        if (s[p->i]=='}' && p->kind!=BXK_FLOW) {
            flowclose(p);
            p->i++;
        } else if (p->kind == BXK_FLOW) {
            flowchain(p);
        } else if (p->kind == BXK_CLASS) {
            classline(p);
        } else if (p->kind == BXK_ER) {
            erline(p);
        } else if (s[p->i] == '#') {  // a comment
            for (; p->i<s.len && s[p->i]!='\n'; p->i++) {}
        } else if (startswith(cuthead(s, p->i), "--") && flowover(s, flowskip(s, p->i+2, 0))) {
            if (p->depth) {
                statepart(p);
            }
            p->i = flowskip(s, p->i+2, 0);
        } else {
            statechain(p);
        }
        break;
    case FLW_STATE:
        if (p->asked > p->i) {  // this one: it is for the next reading
            p->i = flowtail(p, p->asked);
        } else {
            statechain(p);
        }
        break;
    case FLW_NOTE:
        flownote(p);
        break;
    case FLW_NOTHING:
        p->i = end;
        break;
    case FLW_BOX:
        classbox(p);
        break;
    case FLW_SPACE:
        classspace(p);
        break;
    case FLW_GROUP:
        flowgroup(p);
        break;
    case FLW_END:
        flowclose(p);
        // Only words after it say nothing: a link is another statement's
        if (find(rest, "--")<0 && find(rest, "==")<0 && find(rest, "-.")<0) {
            p->i = end;
        }
        break;
    case FLW_DIR: {
        i32 *dir = p->depth ? &p->groups[p->stack[p->depth-1]].b.dir : &p->dir;
        *dir = p->depth || *dir==GD_SAME ? dgdirection(dgword(rest)) : *dir;
        p->i = end;
    } break;
    case FLW_CLASSDEF:
    case FLW_STYLE:
    case FLW_LINKSTYLE:
        end = flowstyled(s, key.rest);
        if (key.word != FLW_LINKSTYLE) {
            flowstyle(p, span(s.data+key.rest, s.data+end), key.word==FLW_CLASSDEF);
        }
        p->i = end;
        break;
    case FLW_CLASS: {
        iz k = rest.len;
        for (; k && !whitespace(rest[k-1]); k--) {}
        for (Cut c = {{}, flowunquote(trim(takehead(rest, k))), 1}; c.ok;) {
            c = cut(c.tail, ',');
            Str id = trim(c.head);
            if (id.len) {
                flowuse(p, flowname(p, id), cuthead(rest, k));
            }
        }
        if (!k) {
            flowfail(p, key.rest, "can't read class ", rest);
        }
        p->i = end;
    } break;
    case FLW_CLICK:
        for (b32 in = 0; p->i<s.len && s[p->i]!='\n' && (in || !flowover(s, p->i)); p->i++) {
            in ^= s[p->i] == '"';  // in quotes
        }
        break;
    case FLW_TITLE:
    case FLW_ACCTITLE:
    case FLW_ACCDESCR: {
        b32 block = startswith(cuthead(s, key.rest), "{");
        iz  close = block ? find(cuthead(s, key.rest), "}") : -1;
        Str text  = close<0 ? flowrest(s, key.rest) :
                              span(s.data+key.rest+1, s.data+key.rest+close);
        if (block && close<0) {
            flowfail(p, key.rest, "no } for its {");
            break;
        }
        p->i = close<0 ? key.rest+(text.data+text.len-(s.data+key.rest)) : key.rest+close+1;
        text = flowlabel(p, startswith(text, ":") ? cuthead(text, 1) : text);
        (key.word==FLW_TITLE ? p->title : key.word==FLW_ACCTITLE ? p->acctitle : p->accdescr) = text;
    } break;
    }
}

static BoxLook flowlook(FlowName *n, FlowCss css)  // css, and what n asks for
{
    for (FlowUse *u = n->first; u; u = u->next) {
        css = flowmerge(css, u->name->css);
    }
    css = flowmerge(css, n->style);
    BoxLook r    = {};
    DgTint  line = dgtint(css.stroke);
    r.tint   = dgtint(css.fill);
    r.tint   = !r.tint.ok || (line.ok && dgchroma(css.stroke)>dgchroma(css.fill)) ? line : r.tint;
    r.heavy  = css.heavy;
    r.dashed = css.dashed;
    return r;
}

static i32 boxaround(BoxNode *nodes, BoxGroup *groups, i32 t)  // the group box or ~group t is in, or -1
{
    return t<0 ? groups[~t].parent : nodes[t].group;
}

// Whether box or ~group t is in group g.
static b32 boxinside(BoxNode *nodes, BoxGroup *groups, i32 t, i32 g)
{
    i32 k = boxaround(nodes, groups, t);
    for (; k>=0 && k!=g; k = groups[k].parent) {}
    return k >= 0;
}

// A table's rows in their order, in perm, with a line over the first of
// its last ones. Null data without room.
static BoxRow *flowrows(FlowParse *p, FlowNode *n)
{
    BoxRow *r = chartalloc<BoxRow>(p->perm, n->b.nrows);
    i32     k = 0;
    for (i32 last = 0; last<2 && r; last++) {
        i32 beg = k;
        for (FlowRow *w = n->first; w; w = w->next) {
            if (!w->last == !last) {
                r[k]      = w->b;
                r[k].rule = last && k==beg;
                k++;
            }
        }
    }
    return r;
}

// The accessible name: the title, else the kind, a count and what they
// are called; then the description.
static Str flowaxname(FlowParse *p, BoxNode *nodes, i32 nnodes, BoxGroup *groups, i32 ngroups)
{
    static struct { i32 kind; Str name; Str one; Str many; } const kinds[] = {
        {BXK_FLOW,  "Flowchart, ",                   " box: ",    " boxes: "},
        {BXK_STATE, "State diagram, ",               " state: ",  " states: "},
        {BXK_CLASS, "Class diagram, ",               " class: ",  " classes: "},
        {BXK_ER,    "Entity relationship diagram, ", " entity: ", " entities: "},
    };
    DgName name = {};
    nameput(&name, p->acctitle.len ? p->acctitle : p->title);
    for (i32 k = 0; k<countof(kinds) && !name.len; k++) {
        if (kinds[k].kind == p->kind) {
            i32 n = 0;
            for (i32 count = 1; count >= 0; count--) {  // first how many, then which
                for (i32 i = 0; i < nnodes+ngroups; i++) {
                    Str label = i<nnodes ? nodes[i].label : groups[i-nnodes].label;
                    b32 other = p->kind==BXK_FLOW ? i>=nnodes :
                                !label.len || (i<nnodes ? nodes[i].shape==BXS_NOTE : p->kind!=BXK_STATE);
                    if (!other && !count) {
                        nameput(&name, n ? Str(", ") : Str(""));
                        nameput(&name, label);
                    }
                    n += !other;
                }
                if (count && n) {
                    namecount(&name, kinds[k].name, n, kinds[k].one, kinds[k].many);
                    n = 0;
                } else if (count) {  // only a start and an end
                    nameput(&name, cuttail(kinds[k].name, 2));
                }
            }
        }
    }
    return namekeep(p->perm, &name, p->accdescr);
}

// Settles the composite states: each is where the state of its name is, if
// not in itself, and has that one's text as its title. It runs down the
// page unless it says otherwise, a part as what it is of; and one with
// nothing in the others isn't one.
static void statefinish(FlowParse *p)
{
    FlowGroup *g    = p->groups;
    b32       *some = chartalloc<b32>(p->scratch, p->ngroups);  // is in each
    if (!some) {
        flowlarge(p);
        return;
    }
    for (i32 i = 0; i < p->ngroups; i++) {
        BoxGroup *b = &g[i].b;
        if (g[i].part) {
            b->dir = b->dir==GD_SAME ? g[b->parent].b.dir : b->dir;
            continue;
        }
        b->dir = b->dir==GD_SAME ? (i32)GD_TB : b->dir;
        if (!g[i].name->node) {  // it is in the one of its name
            b->label = flowlabel(p, g[i].name->id);
            continue;
        }
        FlowNode *n = p->nodes + g[i].name->node-1;
        i32       k = n->b.group;
        for (; k>=0 && k!=i; k = g[k].b.parent) {}
        b->parent = k<0 ? n->b.group : b->parent;
        b->label  = n->said && !n->name->own ? n->b.label : flowlabel(p, n->name->id);
        if (n->first && !n->name->own) {  // more lines, each of which takes room
            i32 lines = 1;
            for (FlowRow *w = n->first; w && lines<DG_LINEMAX; w = w->next, lines++) {
                b->label = flowjoin(p, flowjoin(p, b->label, "\n"), w->b.cell[0]);
            }
            b->label    = flowkeep(p, b->label);
            p->textlen += lines;
        }
    }

    for (i32 i = 0; i < p->nnodes; i++) {
        FlowNode *n = p->nodes + i;
        if (n->b.group>=0 && (!n->name->group || n->name->own)) {
            some[n->b.group] = 1;
        }
    }
    for (i32 i = 0; i < p->ngroups; i++) {
        if (g[i].b.parent>=0 && !g[i].part) {
            some[g[i].b.parent] = 1;
        }
    }
    for (i32 i = 0; i < p->ngroups; i++) {
        i32 in   = g[i].b.parent;
        b32 lone = g[i].part && some[i];
        for (i32 k = 0; k < p->ngroups; k++) {
            lone &= k==i || !g[k].part || g[k].b.parent!=in || !some[k];
        }
        for (i32 k = 0; k<p->nnodes && lone; k++) {
            i32 *at = &p->nodes[k].b.group;
            *at = *at==i ? in : *at;
        }
        for (i32 k = 0; k<p->ngroups && lone; k++) {
            i32 *at = &g[k].b.parent;
            *at = *at==i ? in : *at;
        }
    }
}

// The diagram of all that was read, null with why set if there is none.
static Diagram *flowfinish(FlowParse *p)
{
    i32        n     = p->nnodes;
    i32        m     = p->ngroups;
    FlowGroup *g     = p->groups;
    BoxNode   *nodes = chartalloc<BoxNode>(p->scratch, n+m);
    BoxGroup  *grps  = chartalloc<BoxGroup>(p->scratch, m);
    i32       *place = chartalloc<i32>(p->scratch, n);   // each box's in the end
    i32       *box   = chartalloc<i32>(p->scratch, m);   // an empty group's, 1 more
    i32       *group = chartalloc<i32>(p->scratch, m);   // another's: likewise
    b32       *full  = chartalloc<b32>(p->scratch, m);
    FlowCss    all   = flowname(p, "default")->css;
    if (!nodes || !grps || !place || !box || !group || !full) {
        flowlarge(p);
        return 0;
    }

    // An id that names both is the group, but for a box in that very group.
    // A group that stands by itself in another is in that.
    if (p->kind == BXK_STATE) {
        statefinish(p);
    }
    for (i32 i = 0; i<m && p->kind==BXK_FLOW; i++) {
        i32 in = g[i].name->own ? -1 : g[i].name->listed-1;
        i32 k  = in;
        for (; k>=0 && k!=i; k = g[k].b.parent) {}
        g[i].b.parent = g[i].b.parent<0 && k<0 ? in : g[i].b.parent;
    }
    for (i32 i = 0; i < n; i++) {
        FlowName *name = p->nodes[i].name;
        i32       in   = p->nodes[i].b.group;
        if (in>=0 && (!name->group || name->own)) {
            full[in] = 1;
        }
    }
    for (i32 part = 0; part < 2; part++) {  // a part only if it is
        for (i32 i = 0; i < m; i++) {
            if (g[i].b.parent>=0 && !g[i].part==!part && (!part || full[i])) {
                full[g[i].b.parent] = 1;
            }
        }
    }

    // So is one first named in a link there, if nothing else is in that
    for (i32 i = 0; i<m && p->kind==BXK_FLOW; i++) {
        i32 at = g[i].name->node;
        i32 in = at ? p->nodes[at-1].b.group : -1;
        i32 k  = in;
        for (; k>=0 && k!=i; k = g[k].b.parent) {}
        if (g[i].b.parent<0 && in>=0 && k<0 && full[in]!=1) {
            g[i].b.parent = in;
            full[in]      = 2;  // others named there still go in
        }
    }

    // The groups, each after the one around it, then the boxes, and as
    // boxes the groups with nothing in them
    i32 ngrps  = 0;
    i32 nnodes = 0;
    for (b32 more = 1; more;) {
        more = 0;
        for (i32 i = 0; i < m; i++) {
            i32 in = g[i].b.parent;
            if (full[i] && !group[i] && (in<0 || group[in])) {
                grps[ngrps]        = g[i].b;
                grps[ngrps].parent = in<0 ? -1 : group[in]-1;
                grps[ngrps].look   = flowlook(g[i].name, {});
                grps[ngrps].look.dashed |= g[i].part;
                group[i] = ++ngrps;
                more     = 1;
            }
        }
    }
    for (i32 i = 0; i < n; i++) {
        FlowNode *b = p->nodes + i;
        if (!b->name->group || b->name->own) {
            i32 in = b->b.group;
            nodes[nnodes]       = b->b;
            nodes[nnodes].label = b->said || b->b.label.len ? b->b.label : flowlabel(p, b->name->id);
            nodes[nnodes].group = in<0 ? -1 : group[in]-1;
            nodes[nnodes].look  = flowlook(b->name, all);
            nodes[nnodes].above = b->nabove ? flowkeep(p, b->b.above) : Str{};
            if (b->b.shape==BXS_ROUND && b->b.nrows) {  // a state's further lines
                nodes[nnodes].shape = BXS_TABLE;
                nodes[nnodes].round = 1;
            } else if (b->b.shape != BXS_TABLE) {
                nodes[nnodes].nrows = 0;
            }
            if (nodes[nnodes].nrows) {
                nodes[nnodes].rows = flowrows(p, b);
                if (!nodes[nnodes].rows) {
                    flowlarge(p);
                    return 0;
                }
            }
            place[i] = nnodes++;
        }
    }
    for (i32 i = 0; i < m; i++) {
        i32 in = g[i].b.parent;
        if (!full[i] && !g[i].part) {
            nodes[nnodes].shape = p->kind==BXK_STATE ? BXS_ROUND : BXS_RECT;
            nodes[nnodes].label = g[i].b.label;
            nodes[nnodes].group = in<0 ? -1 : group[in]-1;
            nodes[nnodes].look  = flowlook(g[i].name, all);
            box[i] = ++nnodes;
        }
    }
    for (i32 i = 0; i < n; i++) {
        FlowName *name = p->nodes[i].name;
        i32       k    = name->group - 1;
        place[i] = k<0 || name->own ? place[i] : full[k] ? ~(group[k]-1) : box[k]-1;
    }
    for (i32 i = 0; i < p->nlinks; i++) {
        BoxLink *l = p->links + i;
        p->textlen += l->label.len;  // laid out for each that shares it
        l->from = place[l->from];
        l->to   = place[l->to];
        if ((l->from<0 && boxinside(nodes, grps, l->to, ~l->from)) ||
                (l->to<0 && boxinside(nodes, grps, l->from, ~l->to))) {
            flowfail(p, p->linkat[i], "a link from a group to what is in it");
        }
    }
    for (i32 i = 0; i < p->nnotes; i++) {
        p->notes[i].on = place[p->notes[i].on];
    }
    // Text that many links share may be too much. Any other counts twice at
    // most, so never is.
    if (nnodes>DG_BOXMAX || p->textlen>2*DG_SRCMAX) {
        flowlarge(p);
    } else if (!nnodes) {
        whyset(p->why, "nothing to draw");
    }

    Diagram *d = p->why->set ? 0 : chartalloc<Diagram>(p->perm, 1);
    if (d) {
        d->title   = p->title;
        d->dir     = p->dir==GD_SAME ? (i32)GD_TB : p->dir;
        d->nodes   = dgkeep(p->perm, nodes, nnodes);
        d->nnodes  = nnodes;
        d->groups  = dgkeep(p->perm, grps, ngrps);
        d->ngroups = ngrps;
        d->links   = dgkeep(p->perm, p->links, p->nlinks);
        d->nlinks  = p->nlinks;
        d->notes   = dgkeep(p->perm, p->notes, p->nnotes);
        d->nnotes  = p->nnotes;
        d->textlen = p->textlen;
        d->name    = flowaxname(p, nodes, nnodes, grps, ngrps);
    }
    if (!d || !d->nodes || !d->groups || !d->links || !d->notes || !d->name.data) {
        flowlarge(p);
        return 0;
    }
    return d;
}

// The diagram of that kind (BXK_*) that follows in x after the first word
// of its first line, up to rest of it; null with why set. State A : text
// is about A, unless a link names State A. As that shows only at the end,
// such a source is read without those first, then once more with the names
// known by then.
static Diagram *flowparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, i32 kind,
                          FlowName *known, ChartWhy *why)
{
    Arena     start = *perm;
    FlowParse p     = {};
    p.known   = known;
    p.kind    = kind;
    p.perm    = perm;
    p.scratch = &scratch;
    p.why     = why;
    p.s       = x->s;
    p.i       = rest.data - x->s.data;
    p.dir     = GD_SAME;
    p.nodes   = chartalloc<FlowNode>(&scratch, DG_BOXMAX + DG_GRPMAX);
    p.groups  = chartalloc<FlowGroup>(&scratch, DG_GRPMAX);
    p.links   = chartalloc<BoxLink>(&scratch, DG_LINKMAX);
    p.linkat  = chartalloc<iz>(&scratch, DG_LINKMAX);
    p.stack   = chartalloc<i32>(&scratch, DG_GRPMAX);
    p.ends[0] = chartalloc<i32>(&scratch, DG_BOXMAX);
    p.ends[1] = chartalloc<i32>(&scratch, DG_BOXMAX);
    p.notes   = chartalloc<BoxNote>(&scratch, DG_BOXMAX);
    if (!p.nodes || !p.groups || !p.links || !p.linkat || !p.stack || !p.ends[0] || !p.ends[1] || !p.notes) {
        flowlarge(&p);
        return 0;
    }
    flowuncomment(cuthead(p.s, p.i));

    // The way it goes. Another word alone there would be one misspelled.
    iz end = p.i;
    for (; !flowover(p.s, end) && !whitespace(p.s[end]); end++) {}
    Str word = span(p.s.data+p.i, p.s.data+end);
    iz  abc  = 0;
    for (; abc<word.len && (letter(word[abc]) || word[abc]=='-'); abc++) {}
    p.dir = dgdirection(word);
    p.i   = p.dir!=GD_SAME || (abc==word.len && flowover(p.s, flowskip(p.s, end, 0))) ? end : p.i;

    p.title = title.len ? flowlabel(&p, title) : Str{};
    b32 titled = p.title.len > 0;
    while (!why->set) {
        p.i = flowskip(p.s, p.i, 1);
        if (p.i >= p.s.len) {
            break;
        } else if (p.s[p.i] == ';') {
            p.i++;
        } else {
            Str was = p.title;
            flowstatement(&p);
            p.title = titled ? was : p.title;
        }
    }
    if (p.asked && !why->set) {
        *perm = start;
        known = p.names ? p.names : &p.spare;
        return flowparse(perm, scratch, x, rest, title, kind, known, why);
    }
    return why->set ? 0 : flowfinish(&p);
}


// Parsing pie and Gantt charts
//
// They are chart.cpp's to draw: the parsers here write a Vega-Lite spec of
// what one says, so that it has the legend, the ticks and the readouts of
// any other chart.

enum : i32 { PLOT_MORE = 3 + 5*3 };  // after a name: an ellipsis, and what tells it from others

struct PlotParse {
    Arena    *perm;
    Arena    *scratch;
    DgScan   *x;
    ChartWhy *why;
    i32       line;      // the statement's
    Str       title;     // all text in scratch
    Str       acctitle;
    Str       accdescr;
    Str      *names;     // of its slices or tasks, some the same
    i32       nnames;
};

static void plotfail(PlotParse *p, Str a, Str name = {}, Str b = {})
{
    dgfail(p->why, p->line, a, name, b);
}

static void plotlarge(PlotParse *p)
{
    whyset(p->why, "too large to draw");
}

static Str plottext(PlotParse *p, Str s)
{
    Str r = dgtext(p->scratch, s, DGT_QUOTES | DGT_FOLDED);
    if (!r.data) {
        plotlarge(p);
    }
    return r;
}

static Str plotcopy(PlotParse *p, Arena *a, Str s)
{
    Str r = dgcopy(a, s);
    if (!r.data) {
        plotlarge(p);
    }
    return r;
}

// A line without the comment at its end.
static Str plotline(Str s)
{
    b32 quoted = startswith(s, "\"") || startswith(s, "'");
    iz  first  = quoted ? find(cuthead(s, 1), takehead(s, 1)) + 1 : 0;  // where that text ends
    for (iz i = first;; i += 2) {
        iz k = find(cuthead(s, i), "%%");
        i += k;
        if (k < 0) {
            return s;
        } else if (!i || whitespace(s[i-1])) {
            return trimright(takehead(s, i));
        }
    }
}

// A text without its quotes, or the backslashes before those in it.
static Str plotunquote(PlotParse *p, Str s)
{
    b32 quoted = s.len>1 && (s[0]=='"' || s[0]=='\'') && s[s.len-1]==s[0];
    if (!quoted || find(s, "\\")<0) {
        return s;  // plottext knows quotes
    }
    u8 *d = chartalloc<u8>(p->scratch, s.len);
    iz  n = 0;
    if (!d) {
        plotlarge(p);
    }
    for (iz i = 1; d && i<s.len-1; i++) {
        i += s[i]=='\\' && s[i+1]==s[0] && i+2<s.len;
        d[n++] = s[i];
    }
    return {d, n};
}

// Whether line s gives a title or a description, which is kept.
static b32 plotsaid(PlotParse *p, Str s)
{
    static Str const words[] = {"title", "accTitle", "accDescr", "accDescription"};
    Str *texts[] = {&p->title, &p->acctitle, &p->accdescr, &p->accdescr};
    Str  w = cut(dgword(s), '"').head;
    i32  k = 0;
    for (; k<countof(words) && !equalfold(words[k], w); k++) {}
    if (k == countof(words)) {
        return 0;
    }
    Str rest = trimleft(cuthead(s, w.len));
    if (k>1 && startswith(rest, "{")) {
        rest = dgblock(p->x, rest);
        if (!rest.data) {
            plotfail(p, "no } for its {");
        }
    }
    rest = plotline(rest);
    *texts[k] = plottext(p, plotunquote(p, trimleft(cuthead(rest, startswith(rest, ":")))));
    return 1;
}

// A name cut to DG_NAMEMAX bytes, with room after it for some more.
static Str plotcut(PlotParse *p, Str s)
{
    iz len = 0;
    for (iz i = 0; i < s.len; len = i<=DG_NAMEMAX ? i : len) {
        utf8decode(s, &i);
    }
    u8 *d = chartalloc<u8>(p->scratch, len + PLOT_MORE);
    if (!d) {
        plotlarge(p);
        return {};
    }
    copybytes(d, s.data, len);
    len += len<s.len ? utf8encode(d+len, 0x2026) : 0;
    return {d, len};
}

// What the next slice or task is called in the spec. As a chart takes marks
// of one name for one, a name that others had before it is followed by how
// many did, in characters that draw nothing.
static Str plotname(PlotParse *p, Str text)
{
    Str r    = plotcut(p, text);
    i32 same = 0;
    for (i32 i = 0; i<p->nnames && r.data; i++) {
        same += p->names[i] == r;
    }
    p->names[p->nnames++] = r;
    for (; same; same >>= 2) {
        r.len += utf8encode(r.data+r.len, 0x2060 + (same&3));  // a word joiner and the like
    }
    return r;
}

// The accessible name: the title, else the kind, a count and what is in
// it; then the description.
static DgName plotaxname(PlotParse *p, Str kind, Str one, Str many)
{
    DgName r = {};
    nameput(&r, p->acctitle.len ? p->acctitle : p->title);
    if (!r.len) {
        nameall(&r, kind, one, many, p->names, sizeof(*p->names), p->nnames);
    }
    nameput(&r, p->accdescr.len ? Str(". ") : Str(""));
    nameput(&r, p->accdescr);
    return r;
}

// A chart's title and accessible name, as the first members of its spec.
static void plothead(PlotParse *p, Buf *b, DgName *name)
{
    print(b, "{\"title\":");
    printjsonstr(b, p->title);
    print(b, ",\"description\":");
    printjsonstr(b, {name->buf, name->len});
}

// The spec that is in b, as a diagram in perm, or null with why set.
static Diagram *plotdone(PlotParse *p, Buf *b, DgName *name)
{
    Diagram *d = chartalloc<Diagram>(p->perm, 1);
    u8      *s = b->len>CHART_SPECMAX ? 0 : chartalloc<u8>(p->perm, b->len);
    if (!d || !s) {
        plotlarge(p);
        return 0;
    }
    copybytes(s, b->data, b->len);
    d->spec  = {s, b->len};
    d->title = dgcopy(p->perm, p->title);
    d->name  = namekeep(p->perm, name, {});
    if (!d->title.data || !d->name.data) {
        plotlarge(p);
        return 0;
    }
    return d;
}

struct PieSlice {
    Str name;
    f64 value;
};

// Writes a share of all: 45%, and near nothing or all of it 0.4%, 99.6%.
static void pieshare(Buf *b, f64 share)
{
    f64 v    = share*100;
    f64 near = v<50 || v>=100 ? v : 100-v;
    chartnumlabel(b, v, near>=0.95 || near<0.005 ? 1 : near>=0.095 ? 0.1 : 0.01, 0);
    print(b, "%");
}

// A pie chart, whose lines follow in x after its first, which ended in
// rest; null with why set.
static Diagram *pieparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, ChartWhy *why)
{
    PlotParse p = {};
    p.perm    = perm;
    p.scratch = &scratch;
    p.x       = x;
    p.why     = why;
    p.line    = x->line;
    p.title   = title.len ? plottext(&p, title) : Str{};
    p.names   = chartalloc<Str>(&scratch, DG_BOXMAX);
    PieSlice *v     = chartalloc<PieSlice>(&scratch, DG_BOXMAX);
    i32       n     = 0;
    f64       sum   = 0;
    iz        bytes = 0;     // of all names
    b32       data  = 0;     // its values are shown
    if (!v || !p.names) {
        plotlarge(&p);
    }
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        p.line = x->line;
        Str s = plotline(l.s);
        Str w = dgword(s);
        if (equalfold(w, "showData")) {
            data = 1;
            s    = trimleft(cuthead(s, w.len));
        }
        if (!s.len || plotsaid(&p, s)) {
            continue;
        }
        iz k = s.len - 1;  // a value has no colon, a name may
        for (; k>=0 && s[k]!=':'; k--) {}
        Str   value = trim(cuthead(s, k+1));
        Float f     = chartnum(endswith(value, "%") ? cuttail(value, 1) : value);
        if (k<=0 || !f.ok) {
            plotfail(&p, "can't read ", s);
        } else if (f.val < 0) {
            plotfail(&p, "can't draw a slice of ", value);
        } else if (n == DG_BOXMAX) {
            plotlarge(&p);
        } else {
            v[n].name  = plotname(&p, plottext(&p, plotunquote(&p, trim(takehead(s, k)))));
            v[n].value = f.val;
            sum   += f.val;
            bytes += v[n++].name.len;
        }
    }
    if (!why->set && !(sum > 0)) {
        whyset(why, "nothing to draw");
    } else if (!why->set && !chartfinite(sum)) {
        plotlarge(&p);
    }

    iz  need = 1000 + 6*(p.title.len + DG_NAMEMAX+4 + bytes) + n*(iz)160;
    u8 *room = why->set ? 0 : chartalloc<u8>(&scratch, need);
    if (!room) {
        plotlarge(&p);
        return 0;
    }
    Buf    b    = chartstackbuf(room, need);
    DgName name = plotaxname(&p, "Pie chart, ", " slice: ", " slices: ");
    plothead(&p, &b, &name);
    print(&b, ",\"data\":{\"values\":[");
    for (i32 i = 0; i < n; i++) {
        u8  tmp[(i32)DG_NAMEMAX + PLOT_MORE + 40];
        Buf t = chartstackbuf(tmp, countof(tmp));
        print(&t, v[i].name);
        if (data) {
            print(&t, " [");
            printjsonnum(&t, v[i].value);
            print(&t, "]");
        }
        print(&b, i ? Str(",{\"Slice\":") : Str("{\"Slice\":"));
        printjsonstr(&b, finish(&t));
        print(&b, ",\"Value\":");
        printjsonnum(&b, v[i].value);
        print(&b, ",\"Share\":\"");
        pieshare(&b, v[i].value/sum);
        print(&b, "\"}");
    }
    print(&b, "]},\"height\":280,\"encoding\":{\"theta\":{\"field\":\"Value\",\"type\":\"quantitative\","
              "\"stack\":true}},\"layer\":[{\"mark\":{\"type\":\"arc\",\"outerRadius\":110,\"stroke\":\"canvas\"},\"encoding\":"
              "{\"color\":{\"field\":\"Slice\",\"type\":\"nominal\",\"title\":null,\"sort\":null,"
              "\"legend\":{\"labelLimit\":300}},"
              "\"detail\":{\"field\":\"Share\",\"type\":\"nominal\"}}},"
              "{\"mark\":{\"type\":\"text\",\"radius\":130,\"tooltip\":null},\"encoding\":{\"text\":"
              "{\"field\":\"Share\",\"type\":\"nominal\"}}}]}");
    assert(b.len <= need);
    return plotdone(&p, &b, &name);
}

enum : i64 {
    GT_DAY   = 86400000,  // ms
    GT_STEPS = 4000000,   // days looked at, by the days off to compare with
    GT_NEVER = 10000,     // days off in a row, after which none isn't
};

enum : i32 {
    GT_REFMAX  = 4*DG_BOXMAX,  // names of tasks after after and until
    GT_DAYMAX  = 1000,         // dates off, or not
    GT_BANDMAX = 60,           // times off that are shown: of more each is too thin to see
    GT_FMTMAX  = 100,          // bytes of a format
};

enum : i32 {         // how a task is drawn
    GTK_DONE   = 1,  // paler
    GTK_CRIT   = 2,  // outlined
    GTK_ACTIVE = 4,  // as others, but the readout says so
    GTK_STONE  = 8,  // a milestone: a dot
    GTK_VERT   = 16, // a milestone with a line through all tasks
    GTK_LONE   = 32, // in no section, though others are: gray
    GTK_ALL    = 64,
};

struct GanttTime {   // a time, or how long
    i64 ms;
    i64 months;      // more, of a length of time
    b32 day;         // a time says what day it is on
    b32 ok;
};

struct GanttRefs {   // tasks that another waits for, in refs
    i32 first;
    i32 n;
};

struct GanttTask {
    Str       name;
    Str       id;
    i32       line;
    i32       how;       // GTK_*
    i32       section;   // or -1
    i32       known;     // 1: its beginning, 2: its end too
    b32       clock;     // it has a time that doesn't say what day it is
    i64       beg;
    i64       end;       // when those that wait for it may begin
    i64       shown;     // its bar's: before days off that follow it
    b32       next;      // begins where the one before it ends
    Str       after;     // the names of those it begins after
    Str       until;     //   and of those it ends before
    GanttRefs first;     // those tasks
    GanttRefs last;
    GanttTime lasts;     // if it has no end
};

struct GanttBand {   // days off in a row
    i64 beg, end;
};

struct GanttParse {
    PlotParse  p;
    Str        format;   // of its times, Day.js's
    Str        axis;     // of its axis, d3's
    Str        clock;    // and of all times, if none says what day it is
    b32        whole;    // a day an end names is part of the task
    GanttTask *tasks;
    i32        ntasks;
    Str       *sections; // each once
    i32        nsections;
    i32       *refs;     // those of all GanttRefs
    i32        nrefs;
    i32        week;     // the days of it that are off, Sunday 1, Monday 2, ...
    b32        weekends; // those too
    b32        friday;   //   which begin on Friday
    i64       *off;      // other days off, from 1970's first
    i32        noff;
    i64       *on;       // and those that aren't
    i32        non;
    b32        days;     // some time says what day it is
    i64        steps;    // left, to look at days
};

// A number of at most max digits at s[*i], which goes past it; or -1.
static i64 ganttdigits(Str s, iz *i, i32 max)
{
    i64 v   = 0;
    iz  beg = *i;
    for (; *i<s.len && *i<beg+max && digit(s[*i]); ++*i) {
        v = v*10 + s[*i] - '0';
    }
    return *i>beg ? v : -1;
}

// s as a time, by a format of Day.js's: YYYY-MM-DD HH:mm. A number may have
// fewer digits than it asks for. One without a day is on 1970's first.
static GanttTime gantttime(Str s, Str fmt)
{
    GanttTime r    = {};
    i64       y    = 1970, mo = 1, d = 1, h = 0, mi = 0, sec = 0, ms = 0;
    i64       off  = 0;  // minutes
    i64       unix = -1;
    i32       half = 0;  // 1: am, 2: pm
    iz        i    = 0;
    b32       ok   = fmt.len > 0;
    for (iz k = 0, n = 1; k<fmt.len && ok; k += n) {
        u8 c = fmt[k];
        for (n = 1; k+n<fmt.len && fmt[k+n]==c; n++) {}
        iz  beg  = i;
        iz  word = i;  // the end of the letters there
        i64 v    = 0;
        for (; word<s.len && letter(s[word]); word++) {}
        switch (c) {
        case 'Y':
            y = v = ganttdigits(s, &i, n==2 ? 2 : 4);
            y += n!=2 ? 0 : y>68 ? 1900 : 2000;
            v  = n==4 && i<beg+4 ? -1 : v;
            break;
        case 'M':
            v  = n>2 ? chartmonthname(span(s.data+i, s.data+word)) : ganttdigits(s, &i, 2);
            i  = n>2 ? word : i;
            mo = v;
            break;
        case 'D':
            d = v = ganttdigits(s, &i, 2);
            if (k+1<fmt.len && fmt[k+1]=='o') {  // 1st
                n = 2;
                for (; i<s.len && letter(s[i]); i++) {}
            }
            break;
        case 'H':
        case 'h': h   = v = ganttdigits(s, &i, 2); break;
        case 'm': mi  = v = ganttdigits(s, &i, 2); break;
        case 's': sec = v = ganttdigits(s, &i, 2); break;
        case 'S':
            ms = v = ganttdigits(s, &i, 3);
            for (iz got = i-beg; got < 3; got++) {
                ms *= 10;
            }
            break;
        case 'A':
        case 'a':
            half = word==i+2 && lowercase(s[i+1])=='m' ? 1 + (lowercase(s[i])=='p') : 0;
            v    = half ? 0 : -1;
            i    = word;
            break;
        case 'X':
        case 'x':
            unix = v = ganttdigits(s, &i, 15);
            unix = c=='X' && v<=(i64)1e12 ? v*1000 : v;
            break;
        case 'Z': {
            i64 sign = i<s.len && s[i]=='-' ? -1 : 1;
            if (i<s.len && lowercase(s[i])=='z') {
                i++;
                break;
            }
            i  += i<s.len && (s[i]=='-' || s[i]=='+');
            v   = i>beg ? ganttdigits(s, &i, 2) : -1;
            i  += i<s.len && s[i]==':';
            off = ganttdigits(s, &i, 2);
            off = sign * (v*60 + (off<0 ? 0 : off));
        } break;
        case 'd':  // a weekday's name says nothing new
            i = word;
            break;
        case ' ':
            for (; i<s.len && whitespace(s[i]); i++) {}
            break;
        case '[': {
            iz  close = find(cuthead(fmt, k), "]");
            Str text  = span(fmt.data+k+1, fmt.data+(close<0 ? fmt.len : k+close));
            n = close<0 ? fmt.len-k : close+1;
            v = startswith(cuthead(s, i), text) ? 0 : -1;
            i += v ? 0 : text.len;
        } break;
        default:
            n = 1;
            v = i<s.len && s[i]==c ? 0 : -1;
            i++;
        }
        ok = v >= 0;
        r.day |= cpin("YMDXx", c);
    }
    h = half ? h%12 + 12*(half==2) : h;
    ok = ok && i==s.len && mo>=1 && mo<=12 && d>=1 && d<=chartmonthdays(y, mo) &&
         mi<60 && sec<60 && (h<24 || (h==24 && !mi && !sec && !ms));
    r.ok  = ok;
    r.day = ok && r.day;
    r.ms  = !ok ? 0 : unix>=0 ? unix :
            epochdays(y, mo, d)*GT_DAY + ((h*60 + mi - off)*60 + sec)*1000 + ms;
    return r;
}

// s as a time: as the chart's dateFormat has it, else as one would read it.
static GanttTime ganttdate(GanttParse *g, Str s)
{
    static Str const others[] = {
        "HH:mm", "HH:mm:ss", "h:mm A", "YYYY-MM-DD HH:mm", "YYYY-MM-DD h:mm A", "YYYY/MM/DD",
        "YYYY/MM/DD HH:mm", "YYYY.MM.DD", "MM/DD/YYYY", "MM/DD/YYYY HH:mm", "MM/DD/YY",
        "D MMM YYYY", "D-MMM-YYYY", "D MMM YY", "D-MMM-YY", "MMM D YYYY", "MMM YYYY",
    };
    GanttTime r = gantttime(s, g->format);
    if (!r.ok) {
        ChartDate d = isodate(s);
        r.ok  = d.ok;
        r.ms  = d.ok ? d.ms : 0;
        r.day = d.ok;
    }
    for (i32 i = 0; i<countof(others) && !r.ok; i++) {
        r = gantttime(s, others[i]);
    }
    return r;
}

// s as a length of time: 3d, 1.5h, 2 weeks.
static GanttTime gantttook(Str s)
{
    static struct { Str name; f64 ms; } const units[] = {  // or months, below 0
        {"ms", 1},        {"s", 1e3},     {"sec", 1e3},    {"second", 1e3},
        {"m", 6e4},       {"min", 6e4},   {"minute", 6e4},
        {"h", 3.6e6},     {"hr", 3.6e6},  {"hour", 3.6e6}, {"d", 8.64e7}, {"day", 8.64e7},
        {"w", 6.048e8},   {"wk", 6.048e8}, {"week", 6.048e8},
        {"mo", -1},       {"month", -1},  {"y", -12},      {"yr", -12},   {"year", -12},
    };
    GanttTime r = {};
    iz i = 0;
    for (; i<s.len && (digit(s[i]) || s[i]=='.'); i++) {}
    Float f    = chartnum(takehead(s, i));
    Str   unit = trimleft(cuthead(s, i));
    f64   ms   = unit=="M" ? -1 : 0;
    for (i32 k = 0; k<countof(units) && ms==0; k++) {
        Str u = units[k].name;
        b32 s = u.len>1 && unit.len==u.len+1 && lowercase(unit[u.len])=='s';
        ms = equalfold(u, takehead(unit, unit.len-s)) ? units[k].ms : 0;
    }
    f64 months = ms<0 ? -ms*f.val : 0;
    f64 whole  = chartfloor(months);
    r.ok = f.ok && ms!=0 && f.val*(ms<0 ? -ms*2.6784e9 : ms)<1e14;  // some 3,000 years
    if (r.ok) {
        r.months = (i64)whole;
        r.ms     = (i64)((ms<0 ? (months - whole)*2.592e9 : f.val*ms) + 0.5);
    }
    return r;
}

// The time a length of time after ms: a month on from the 31st may be the
// 30th.
static i64 ganttafter(i64 ms, GanttTime t)
{
    if (t.months) {
        i64   day = chartfloordiv(ms, GT_DAY);
        Civil c   = civil(day*GT_DAY);
        i64   m   = c.month - 1 + t.months;
        i64   y   = c.year + m/12;
        i64   d   = chartmonthdays(y, m%12 + 1);
        ms += (epochdays(y, m%12 + 1, c.day<d ? c.day : d) - day)*GT_DAY;
    }
    return ms + t.ms;
}

// What is after a task's colon.
struct GanttData {
    b32       ok;
    i32       how;       // GTK_*
    Str       id;
    Str       after;     // the names of those it begins after
    Str       until;     // and of those it ends before
    GanttTime beg, end;
    GanttTime lasts;     // a length, if it has no end
};

// Whether s, where a time may be, is a task's own name: one word with a
// letter in it, or a short one, or nothing. 2024-02-30, Q1 2024 and 2024Q1
// are times that nobody can read.
static b32 ganttown(Str s)
{
    b32 abc = s.len <= 3;
    b32 one = 1;
    i32 row = 0;  // digits
    for (iz i = 0; i < s.len; i++) {
        row  = digit(s[i]) ? row + 1 : 0;
        abc |= letter(s[i]) || s[i]>=0x80;
        one &= !whitespace(s[i]) && s[i]!='/' && !(row==4 && digit(s[0]));
    }
    return abc && one;
}

// Whether the colon at i is one of a time of day, 9:30, and not before a
// length, 2:30m, or before a date, or a time as the chart has them if a
// word is before the number: Step 2:15/01/2026, Step 2:09:30. The first
// one ends the name, unless only with what is before it is there a time
// as the chart has them: Alert 09:05:30.
static b32 ganttclock(GanttParse *g, Str s, iz i, b32 first)
{
    b32 clock = i>0 && i+2<s.len && digit(s[i-1]) && digit(s[i+1]) && digit(s[i+2]);
    if (!clock || (i+3<s.len && digit(s[i+3]))) {
        return 0;
    }
    iz k = i;
    for (; k>0 && digit(s[k-1]); k--) {}
    Str whole = trim(cut(cuthead(s, k), ',').head);
    for (; k>0 && whitespace(s[k-1]); k--) {}
    Str       next = trim(cut(cuthead(s, i+1), ',').head);
    GanttTime t    = ganttdate(g, next);
    b32       own  = gantttime(next, g->format).ok;
    b32       word = k>0 && (letter(s[k-1]) || s[k-1]>=0x80);
    if (first) {
        return t.ok && !own && gantttime(whole, g->format).ok;
    }
    return !gantttook(next).ok && !(t.ok && (t.day || (word && own)));
}

// Reads tags, a task's own name, when it begins (else that is when the one
// before it ends), and when it ends or how long it takes: done, a1, after x
// y, 3d. A milestone may have one time alone.
static GanttData ganttdata(GanttParse *g, Str s)
{
    static struct { Str name; i32 how; } const tags[] = {
        {"active", GTK_ACTIVE}, {"done", GTK_DONE}, {"crit", GTK_CRIT},
        {"milestone", GTK_STONE}, {"vert", GTK_STONE | GTK_VERT},
    };
    GanttData r = {};
    Str part[3] = {};
    i32 n       = 0;
    for (Cut c = {{}, s, 1}; c.ok;) {
        c = cut(c.tail, ',');
        Str t    = trim(c.head);
        Str w    = dgword(t);
        Str rest = trimleft(cuthead(t, w.len));  // a comma may be missing: done 2026-01-05
        b32 id   = c.ok && cut(c.tail, ',').ok;  // two more follow, so this is a name
        i32 k    = 0;
        for (; k<countof(tags) && !equalfold(tags[k].name, w); k++) {}
        b32 tag = k<countof(tags) && (!rest.len || (!id && ganttdate(g, rest).ok));
        r.how |= tag ? tags[k].how : 0;
        t      = tag ? rest : t;
        if (!t.len && (tag || (!c.ok && n))) {
            // Only a tag, or a comma too many
        } else if (n == countof(part)) {
            return r;
        } else {
            part[n++] = t;
        }
    }
    b32 point = r.how & GTK_STONE;
    if (point && (!n || startswith(part[n-1], "after "))) {
        r.lasts.ok = 1;
    } else if (n) {
        Str last = part[--n];
        r.lasts  = gantttook(last);
        r.end    = r.lasts.ok ? GanttTime{} : ganttdate(g, last);
        r.until  = startswith(last, "until ") ? trim(cuthead(last, 6)) : Str{};
    }

    Str from = n ? part[n-1] : Str{};
    r.after = startswith(from, "after ") ? trim(cuthead(from, 6)) : Str{};
    r.beg   = r.after.len ? GanttTime{} : ganttdate(g, from);
    b32 begs = r.after.len || r.beg.ok;
    if (point && !begs && r.end.ok) {
        r.beg      = r.end;
        r.end      = {};
        r.lasts.ok = 1;
    }
    r.id = n==2 ? part[0] : begs ? Str{} : from;
    r.ok = (n==2 ? begs || !from.len : n<2 && ganttown(r.id)) && find(r.id, ":")<0 &&
           (r.lasts.ok || r.until.len || (r.end.ok && (begs || !from.len)));
    return r;
}

// The day a time is on, from 1970's first.
static i64 ganttday(i64 ms) { return chartfloordiv(ms, GT_DAY); }

static b32 ganttamong(i64 *v, i32 n, i64 x)
{
    i32 i = 0;
    for (; i<n && v[i]!=x; i++) {}
    return i < n;
}

// Whether nobody works on a day.
static b32 ganttoff(GanttParse *g, i64 day)
{
    i32 which = 1 << ((day%7 + 11) % 7);  // 1970's first was a Thursday
    i32 week  = g->week | (g->weekends ? (g->friday ? 32|64 : 64|1) : 0);
    g->steps -= 1 + g->noff + g->non;
    if (g->steps < 0) {
        plotlarge(&g->p);
        return 0;
    }
    return !ganttamong(g->on, g->non, day) && (week&which || ganttamong(g->off, g->noff, day));
}

// Adds a list's days to those off, or to those that aren't.
static void ganttdays(GanttParse *g, Str s, b32 on)
{
    for (iz i = 0; i < s.len;) {
        for (; i<s.len && (whitespace(s[i]) || s[i]==','); i++) {}
        iz beg = i;
        for (; i<s.len && !whitespace(s[i]) && s[i]!=','; i++) {}
        Str       word = span(s.data+beg, s.data+i);
        GanttTime t    = ganttdate(g, word);
        i32       k    = 0;
        for (; k<7 && !equalfold(chartdaynames[k], word); k++) {}
        if (t.ok && t.day && (on ? g->non : g->noff)==GT_DAYMAX) {
            plotlarge(&g->p);
            return;
        } else if (t.ok && t.day) {
            (on ? g->on : g->off)[on ? g->non++ : g->noff++] = ganttday(t.ms);
        } else if (k < 7) {
            g->week = on ? g->week & ~(1<<k) : g->week | 1<<k;
        } else if (equalfold(word, "weekends") || equalfold(word, "weekend")) {
            g->weekends = !on;
        }
    }
}

// The task a name is of, or -1: the last one's that has it for its own, else
// one that goes by it, or by the name Mermaid gives those without their own:
// task1, task2, ...
static i32 ganttfind(GanttParse *g, Str name)
{
    i32 r = -1;
    for (i32 i = 0; i<g->ntasks && name.len; i++) {
        r = g->tasks[i].id==name ? i : r;
    }
    for (i32 i = 0; i<g->ntasks && r<0; i++) {
        r = equalfold(g->tasks[i].name, name) ? i : r;
    }
    iz  at  = 4;
    i64 nth = startswith(name, "task") ? ganttdigits(name, &at, 4) : -1;  // of those without an id
    for (i32 i = 0; i<g->ntasks && r<0 && nth>0 && at==name.len; i++) {
        nth -= !g->tasks[i].id.len;
        r    = nth ? r : i;
    }
    return r;
}

// The tasks a list of names is of, once all are known: x y.
static GanttRefs ganttrefs(GanttParse *g, Str s)
{
    GanttRefs r     = {g->nrefs, 0};
    i32       whole = ganttfind(g, s);  // one name of several words
    for (iz i = 0; i<s.len && !g->p.why->set;) {
        iz beg = i;
        for (; i<s.len && (whole>=0 || !whitespace(s[i])); i++) {}
        Str word = span(s.data+beg, s.data+i);
        i32 k    = whole<0 ? ganttfind(g, word) : whole;
        for (; i<s.len && whitespace(s[i]); i++) {}
        if (k < 0) {
            plotfail(&g->p, "no task is called ", word);
        } else if (g->nrefs == GT_REFMAX) {
            plotlarge(&g->p);
        } else {
            g->refs[g->nrefs++] = k;
            r.n++;
        }
    }
    return r;
}

// Works out when a task begins and ends, as far as those it waits for are.
static void ganttwork(GanttParse *g, GanttTask *t)
{
    b32 ok = 1;
    if (!t->known && t->next) {
        ok     = t[-1].known == 2;
        t->beg = t[-1].end;
    } else if (!t->known) {  // after the last of them
        for (i32 k = 0; k<t->first.n && ok; k++) {
            GanttTask *o = g->tasks + g->refs[t->first.first+k];
            ok     = o->known == 2;
            t->beg = k && t->beg>o->end ? t->beg : o->end;
        }
    }
    t->known = t->known ? t->known : ok;
    if (t->known != 1) {
        return;
    }
    for (i32 k = 0; k<t->last.n && ok; k++) {  // until the first of them
        GanttTask *o = g->tasks + g->refs[t->last.first+k];
        ok     = o->known > 0;
        t->end = k && t->end<o->beg ? t->end : o->beg;
    }
    if (!ok) {
        return;
    }
    t->known = 2;
    if (t->lasts.ok) {  // a day off in it makes it a day longer
        t->end = ganttafter(t->beg, t->lasts);
    }
    t->shown = t->end;
    i32 row = 0;  // days off in a row
    b32 off = 0;
    b32 any = t->lasts.ok && (g->week || g->weekends || g->noff);
    for (i64 d = t->beg + GT_DAY; any && d<=t->end && !g->p.why->set; d += GT_DAY) {
        t->shown = off ? t->shown : t->end;
        off      = ganttoff(g, ganttday(d));
        t->end  += off ? (i64)GT_DAY : 0;
        row      = off ? row + 1 : 0;
        if (row > GT_NEVER) {
            g->p.line = t->line;
            plotfail(&g->p, "all days are off for ", t->name);
        }
    }
}

// Reads a task: its name, a colon, and what follows it. One in its name is
// of that if what follows it isn't read. If it isn't one, there is a reason
// only if it must be.
static void gantttask(GanttParse *g, Str s, i32 section, b32 must)
{
    enum : i32 { COLONS = 8 };  // that are tried
    PlotParse *p    = &g->p;
    GanttData  d    = {};
    Str        name = {};
    Str        when = {};  // after the first colon
    for (iz i = 0, k = 0; k<COLONS && !d.ok; k++) {
        Str rest = cuthead(s, i);
        iz  n    = find(rest, ":");
        iz  m    = find(rest, SEQ_COLON);
        b32 wide = m>=0 && (n<0 || m<n);
        if (n<0 && m<0) {
            break;
        }
        i   += wide ? m : n;
        if (!wide && ganttclock(g, s, i, !k)) {
            i++;
            continue;
        }
        name = trim(takehead(s, i));
        i   += wide ? SEQ_COLON.len : 1;
        when = k ? when : trim(cuthead(s, i));
        d    = ganttdata(g, cuthead(s, i));
    }
    if (!d.ok || !name.len) {
        b32 whole = d.ok || !when.len;  // no name, or nothing after a colon
        if (must) {
            plotfail(p, whole ? Str("can't read ") : Str("can't read when it is: "), whole ? s : when);
        }
        return;
    }
    b32 next = !d.beg.ok && !d.after.len;
    if (g->ntasks == DG_BOXMAX) {
        plotlarge(p);
    } else if (next && !g->ntasks) {
        plotfail(p, "the first task doesn't say when it begins");
    } else {
        GanttTask *t = g->tasks + g->ntasks;
        t->name    = plotname(p, plottext(p, name));
        t->id      = d.id;
        t->line    = p->line;
        t->how     = d.how;
        t->section = section;
        t->known   = d.beg.ok;
        t->beg     = d.beg.ms;
        t->end     = d.end.ms + (d.end.ok && d.end.day && g->whole ? (i64)GT_DAY : 0);
        t->clock   = (d.beg.ok && !d.beg.day) || (d.end.ok && !d.end.day);
        t->next    = next;
        t->after   = d.after;
        t->until   = d.until;
        t->lasts   = d.lasts;
        g->days   |= d.beg.day || d.end.day;
        g->ntasks++;
    }
}

// The section of that name, a new one if there is none yet.
static i32 ganttsection(GanttParse *g, Str name)
{
    i32 r = 0;
    for (; r<g->nsections && g->sections[r]!=name; r++) {}
    if (r == DG_BOXMAX) {
        plotlarge(&g->p);
    } else if (r == g->nsections) {
        g->sections[g->nsections++] = name;
    }
    return r;
}

// Reads all lines but those that say how times are written.
static void ganttlines(GanttParse *g, DgLine l)
{
    static Str const none[] = {  // nothing that is drawn here
        "dateFormat", "axisFormat", "tickInterval", "todayMarker", "topAxis",
        "inclusiveEndDates",
    };
    PlotParse *p       = &g->p;
    i32        section = -1;
    for (; l.ok && !p->why->set; l = dgline(p->x)) {
        p->line = p->x->line;
        Str s   = plotline(l.s);
        for (; endswith(s, ";") && !dgentityends(s); s = trimright(cuttail(s, 1))) {}
        Str w   = dgword(s);
        Str arg = trimleft(cuthead(s, w.len));
        i32 k   = 0;
        arg = trimleft(cuthead(arg, startswith(arg, ":")));
        for (; k<countof(none) && !equalfold(none[k], w); k++) {}
        if (!s.len || k<countof(none) || plotsaid(p, s)) {
            // Nothing more
        } else if (equalfold(w, "section")) {
            section = ganttsection(g, plotcut(p, plottext(p, arg)));
        } else if (equalfold(w, "excludes") || equalfold(w, "includes")) {
            ganttdays(g, arg, equalfold(w, "includes"));
        } else if (equalfold(w, "weekend") && (equalfold(arg, "friday") || equalfold(arg, "saturday"))) {
            g->friday = equalfold(arg, "friday");
        } else {  // a line of another kind may be a task's too: Call them :3d
            b32 other = equalfold(w, "click") || equalfold(w, "href") || equalfold(w, "call") ||
                        equalfold(w, "weekday");
            gantttask(g, s, section, !other);
        }
    }
}

// Finds how times are written, wherever that is said.
static void ganttformats(GanttParse *g, DgScan x, DgLine l)
{
    g->format = "YYYY-MM-DD";
    for (; l.ok; l = dgline(&x)) {
        Str s   = plotline(l.s);
        Str w   = dgword(s);
        Str arg = trimleft(cuthead(s, w.len));
        arg = trim(cut(cuthead(arg, startswith(arg, ":")), ';').head);
        b32 real = arg.len <= GT_FMTMAX;  // it is gone through for each time
        if (equalfold(w, "dateFormat") && arg.len && real) {
            g->format = arg;
        } else if (equalfold(w, "axisFormat") && real) {
            g->axis = arg;
        } else if (equalfold(w, "inclusiveEndDates")) {
            g->whole = 1;
        }
    }
    g->axis = charttimebad(g->axis)<0 ? g->axis : Str("");
}

// Whether a format tells apart all times that tasks begin and end at, from
// 1970 on up to end: it doesn't begin again before that, as %S does each
// minute, and is as fine as they are.
static b32 gantttells(GanttParse *g, Str fmt, i64 end)
{
    static struct { Str dirs; i64 ms; } const again[] = {  // after so long
        {"Lf", 1000}, {"S", 60000}, {"M", 3600000}, {"I", 12*3600000}, {"HpX", GT_DAY},
        {"aAuw", 7*(i64)GT_DAY}, {"de", 31*(i64)GT_DAY}, {"bBmjqUVW", 365*(i64)GT_DAY},
        {"yYcxsQ", (i64)1<<62},
    };
    i64 most = 0;
    for (iz i = 0; i+1 < fmt.len; i++) {
        if (fmt[i] == '%') {
            i++;
            i += i+1<fmt.len && chartin("-_0", fmt[i]);
            for (i32 k = 0; k < countof(again); k++) {
                most = chartin(again[k].dirs, fmt[i]) && again[k].ms>most ? again[k].ms : most;
            }
        }
    }
    i64 fine = (i64)chartfmtfloor(fmt);
    b32 r    = end < most;
    for (i32 i = 0; i<g->ntasks && r; i++) {
        r = g->tasks[i].beg%fine==0 && g->tasks[i].shown%fine==0;
    }
    return r;
}

// How a readout shows times, the last of them being end: by the clock if
// none says what day it is, and numbers from 0 on, which aren't dates, as
// the axis does if that can tell them. Empty for the day, and the time if
// it has one.
static Str ganttclocks(GanttParse *g, i64 end)
{
    b32 number = g->format=="X" || g->format=="x";
    b32 sec    = number;
    b32 ms     = g->format == "x";
    for (iz i = 0; i < g->format.len; i++) {
        sec |= g->format[i] == 's';
        ms  |= g->format[i] == 'S';
    }
    Str clock = ms ? Str("%H:%M:%S.%L") : sec ? Str("%H:%M:%S") : Str("%H:%M");
    if (number && end<=365*(i64)GT_DAY) {
        return gantttells(g, g->axis, end) ? g->axis : end<=GT_DAY ? clock : Str("");
    }
    return g->days ? Str("") : clock;
}

// Writes the x of a layer: the same for all, as they share the axis.
static void ganttx(Buf *b, GanttParse *g, Str field, GanttBand all)
{
    print(b, "\"x\":{\"field\":\"");
    print(b, field);
    print(b, "\",\"type\":\"temporal\",\"title\":null,\"format\":");
    printjsonstr(b, g->clock);
    print(b, ",\"axis\":{\"format\":");
    printjsonstr(b, g->axis);
    print(b, "},\"scale\":{\"domain\":[");
    print(b, all.beg);
    print(b, ",");
    print(b, all.end);
    print(b, "],\"padding\":8}}");  // for the dots at both ends
}

// Writes the color of a layer's tasks, after its x: their section's.
static void ganttcolor(Buf *b, GanttParse *g)
{
    if (!g->nsections) {
        return;
    }
    print(b, ",\"color\":{\"field\":\"Section\",\"type\":\"nominal\",\"title\":null,"
             "\"sort\":null,\"scale\":{\"domain\":[");
    for (i32 i = 0; i < g->nsections; i++) {
        print(b, i ? Str(",") : Str(""));
        printjsonstr(b, g->sections[i]);
    }
    print(b, "]}}");
}

// Writes the layer of all tasks drawn one way.
static void ganttlayer(Buf *b, GanttParse *g, i32 how)
{
    print(b, "{\"transform\":[{\"filter\":{\"field\":\"how\",\"equal\":");
    print(b, (i64)how);
    print(b, "}}],\"mark\":{");
    print(b, how&GTK_STONE ? Str("\"type\":\"point\",\"filled\":true,\"size\":90") :
                             Str("\"type\":\"bar\",\"size\":14"));
    print(b, how&GTK_DONE ? Str(",\"opacity\":0.45") : Str(",\"opacity\":1"));
    print(b, how&GTK_CRIT ? Str(",\"stroke\":\"canvastext\",\"strokeWidth\":2") : Str(""));
    print(b, "},\"encoding\":{");
    Str sep = "";
    if (how & (GTK_DONE | GTK_CRIT | GTK_ACTIVE)) {
        print(b, "\"detail\":{\"field\":\"State\",\"type\":\"nominal\"}");
        sep = ",";
    }
    if (how & GTK_LONE) {
        print(b, sep);
        print(b, "\"color\":{\"value\":\"gray\"}");
        sep = ",";
    }
    if (!(how & GTK_STONE)) {
        print(b, sep);
        print(b, "\"x2\":{\"field\":\"End\",\"format\":");
        printjsonstr(b, g->clock);
        print(b, "}");
    }
    print(b, "}}");
}

// What t waits for, when nothing more can be known and something of t isn't:
// a task of which something it needs isn't either.
static GanttTask *ganttwaits(GanttParse *g, GanttTask *t)
{
    GanttRefs  of   = t->known ? t->last : t->first;
    i32        need = t->known ? 1 : 2;
    GanttTask *r    = !t->known && t->next ? t - 1 : t;
    for (i32 k = 0; k<of.n && r==t; k++) {
        GanttTask *o = g->tasks + g->refs[of.first+k];
        r = o->known<need ? o : t;
    }
    return r;
}

// Of the tasks that wait for one another around a circle that t waits for,
// the first.
static GanttTask *ganttcircle(GanttParse *g, GanttTask *t)
{
    for (i32 i = 0; i < g->ntasks; i++) {  // after as many steps it goes around
        t = ganttwaits(g, t);
    }
    GanttTask *r = t;
    for (GanttTask *o = ganttwaits(g, t); o != t; o = ganttwaits(g, o)) {
        r = o<r ? o : r;
    }
    return r;
}

// A Gantt chart, whose lines follow in x after its first, which ended in
// rest; null with why set.
static Diagram *ganttparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, ChartWhy *why)
{
    GanttParse g = {};
    PlotParse *p = &g.p;
    p->perm    = perm;
    p->scratch = &scratch;
    p->x       = x;
    p->why     = why;
    p->line    = x->line;
    p->title   = title.len ? plottext(p, title) : Str{};
    p->names   = chartalloc<Str>(&scratch, DG_BOXMAX);
    g.tasks    = chartalloc<GanttTask>(&scratch, DG_BOXMAX);
    g.sections = chartalloc<Str>(&scratch, DG_BOXMAX);
    g.refs     = chartalloc<i32>(&scratch, GT_REFMAX);
    g.off      = chartalloc<i64>(&scratch, GT_DAYMAX);
    g.on       = chartalloc<i64>(&scratch, GT_DAYMAX);
    g.steps    = GT_STEPS;
    if (!p->names || !g.tasks || !g.sections || !g.refs || !g.off || !g.on) {
        plotlarge(p);
        return 0;
    }
    ganttformats(&g, *x, {rest, 1});
    ganttlines(&g, {rest, 1});
    if (!why->set && !g.ntasks) {
        whyset(why, "nothing to draw");
    }

    for (i32 i = 0; i<g.ntasks && !why->set; i++) {
        p->line          = g.tasks[i].line;
        if (g.days && g.tasks[i].clock) {
            plotfail(p, "can't tell what day ", g.tasks[i].name, " is on");
        }
        g.tasks[i].first = ganttrefs(&g, g.tasks[i].after);
        g.tasks[i].last  = ganttrefs(&g, g.tasks[i].until);
    }
    for (i32 was = -1, sum = 0; sum!=was && !why->set;) {  // until no more is known
        was = sum;
        sum = 0;
        for (i32 i = 0; i < g.ntasks; i++) {
            ganttwork(&g, g.tasks + i);
            sum += g.tasks[i].known;
        }
    }
    b32       kinds[GTK_ALL] = {};
    GanttBand all            = {};
    for (i32 i = 0; i<g.ntasks && !why->set; i++) {
        GanttTask *t = g.tasks + i;
        p->line = t->line;
        if (t->known < 2) {
            t       = ganttcircle(&g, t);
            p->line = t->line;
            plotfail(p, "can't tell when ", t->name, " is, as it waits for itself");
        }
        if (t->how & GTK_STONE) {  // in the middle of its time
            t->beg  += (t->end - t->beg)/2;
            t->shown = t->beg;
        }
        t->how |= t->section<0 && g.nsections ? (i32)GTK_LONE : 0;
        kinds[t->how] = 1;
        all.beg = i && all.beg<t->beg ? all.beg : t->beg;
        all.end = i && all.end>t->shown ? all.end : t->shown;
    }
    if (why->set) {
        return 0;
    }
    g.clock = ganttclocks(&g, all.end);
    g.axis  = g.axis.len || g.days ? g.axis : g.clock;

    // Days off, those in a row as one
    GanttBand *bands  = chartalloc<GanttBand>(&scratch, GT_BANDMAX);
    i32        nbands = 0;
    b32        some   = bands && (g.week || g.weekends || g.noff);
    for (i64 d = ganttday(all.beg); some && d*GT_DAY<all.end && !why->set; d++) {
        i64 beg = d*GT_DAY>all.beg ? d*GT_DAY : all.beg;
        i64 end = (d+1)*GT_DAY<all.end ? (d+1)*GT_DAY : all.end;
        if (!ganttoff(&g, d)) {
            // Work goes on
        } else if (nbands && bands[nbands-1].end==beg) {
            bands[nbands-1].end = end;
        } else if (nbands == GT_BANDMAX) {  // too many to see
            nbands = 0;
            break;
        } else {
            bands[nbands++] = {beg, end};
        }
    }

    DgName name = plotaxname(p, "Gantt chart, ", " task: ", " tasks: ");
    iz     need = 24000 + 6*(p->title.len + name.len) + 120*g.axis.len + nbands*(iz)80;
    for (i32 i = 0; i < g.nsections; i++) {
        need += 2*(6*g.sections[i].len + 3);  // for the tasks, and for the lines
    }
    for (i32 i = 0; i < g.ntasks; i++) {
        i32 at = g.tasks[i].section;
        need += 12*g.tasks[i].name.len + 6*(at<0 ? 0 : g.sections[at].len) + 200;
    }
    u8 *room = why->set ? 0 : chartalloc<u8>(&scratch, need);
    if (!room) {
        plotlarge(p);
        return 0;
    }

    static struct { Str name; i32 how; } const states[] = {
        {"done", GTK_DONE}, {"active", GTK_ACTIVE}, {"critical", GTK_CRIT},
    };
    Buf b = chartstackbuf(room, need);
    plothead(p, &b, &name);
    print(&b, ",\"width\":\"container\",\"height\":{\"step\":24},\"data\":{\"values\":[");
    for (i32 i = 0; i < g.ntasks; i++) {
        GanttTask *t = g.tasks + i;
        print(&b, i ? Str(",{\"Task\":") : Str("{\"Task\":"));
        printjsonstr(&b, t->name);
        if (t->section >= 0) {
            print(&b, ",\"Section\":");
            printjsonstr(&b, g.sections[t->section]);
        }
        print(&b, ",\"Start\":");
        print(&b, t->beg);
        print(&b, ",\"End\":");
        print(&b, t->shown);
        print(&b, ",\"how\":");
        print(&b, (i64)t->how);
        Str sep = ",\"State\":\"";
        for (i32 k = 0; k < countof(states); k++) {
            if (t->how & states[k].how) {
                print(&b, sep);
                print(&b, states[k].name);
                sep = ", ";
            }
        }
        print(&b, sep==", " ? Str("\"}") : Str("}"));
    }
    print(&b, "]},\"layer\":[");
    for (i32 i = 0; i < nbands; i++) {
        print(&b, i ? Str(",{\"from\":") : Str("{\"data\":{\"values\":[{\"from\":"));
        print(&b, bands[i].beg);
        print(&b, ",\"to\":");
        print(&b, bands[i].end);
        print(&b, "}");
    }
    if (nbands) {
        print(&b, "]},\"mark\":{\"type\":\"rect\",\"color\":\"gray\",\"opacity\":0.15,\"tooltip\":null},"
                  "\"encoding\":{");
        ganttx(&b, &g, "from", all);
        print(&b, ",\"x2\":{\"field\":\"to\"}}},");
    }
    print(&b, "{\"encoding\":{\"y\":{\"field\":\"Task\",\"type\":\"nominal\",\"title\":null,"
              "\"axis\":{\"labelLimit\":300},\"sort\":[");
    for (i32 i = 0; i < g.ntasks; i++) {
        print(&b, i ? Str(",") : Str(""));
        printjsonstr(&b, g.tasks[i].name);
    }
    print(&b, "]},");
    ganttx(&b, &g, "Start", all);
    ganttcolor(&b, &g);
    print(&b, "},\"layer\":[");
    b32 more = 0;
    for (i32 i = 0; i < GTK_ALL; i++) {
        if (kinds[i]) {
            print(&b, more ? Str(",") : Str(""));
            ganttlayer(&b, &g, i);
            more = 1;
        }
    }
    print(&b, "]}");
    for (i32 lone = 0; lone <= GTK_LONE; lone += GTK_LONE) {  // the lines through all
        Str sep = ",{\"transform\":[{\"filter\":{\"field\":\"how\",\"oneOf\":[";
        for (i32 i = 0; i < GTK_ALL; i++) {
            if (kinds[i] && i&GTK_VERT && (i&GTK_LONE)==lone) {
                print(&b, sep);
                print(&b, (i64)i);
                sep = ",";
            }
        }
        if (sep == ",") {
            print(&b, "]}}],\"mark\":\"rule\",\"encoding\":{");
            ganttx(&b, &g, "Start", all);
            if (lone) {
                print(&b, ",\"color\":{\"value\":\"gray\"}");
            } else {
                ganttcolor(&b, &g);
            }
            print(&b, ",\"detail\":{\"field\":\"Task\",\"type\":\"nominal\"}}}");
        }
    }
    print(&b, "]}");
    assert(b.len <= need);
    return plotdone(p, &b, &name);
}

// Whether what follows an O in brackets is how fast something grows, not a
// label: (n log n), but not (Opportunities). It has no word then but log.
static b32 mindgrows(Str s)
{
    static Str const known[] = {"log", "sqrt"};
    i32 row = 0;  // letters
    for (iz i = 0; i<s.len && s[0]=='(';) {
        iz past = 0;
        for (i32 k = 0; k < countof(known); k++) {
            past = startswith(cuthead(s, i), known[k]) ? known[k].len : past;
        }
        if (past) {
            i  += past;
            row = 0;
            continue;
        }
        iz  at  = i;
        i32 c   = utf8decode(s, &i);
        b32 abc = c<0x80 ? letter(s[at]) : c>=0xc0 && c<0x2000 && c!=0xd7;  // no sign for times
        b32 own = row==1 && letter(s[at]) && s[at]>='a' && s[at-1]<'a';     // as in Own
        row = abc ? row + 1 : 0;
        if (row>3 || c>=0x2e80 || (own && abc)) {
            return 0;
        }
    }
    return s.len && s[0]=='(';
}

// Whether a text's first bracket has its partner before the end, and the
// rest is a text with brackets of its own: () and exec(), [i][j]. Those in
// quotes that begin right after it don't count: ("a) b").
static b32 mindcalls(Str s)
{
    u8  open   = s.len ? s[0] : 0;
    u8  shut   = open=='(' ? ')' : open=='[' ? ']' : '}';
    b32 says   = s.len>1 && s[1]=='"';
    b32 quoted = 0;
    i32 depth  = 0;
    b32 before = 0;
    for (iz i = 0; i<s.len && open!=')'; i++) {
        quoted ^= says && s[i]=='"';
        depth  += quoted ? 0 : (s[i]==open) - (s[i]==shut);
        before |= !depth && i+1<s.len;
    }
    return before && !depth;
}


// Parsing mindmaps

struct MindParse {
    Arena    *perm;
    DgScan   *x;
    ChartWhy *why;
    MindNode *nodes;
    iz       *indent;  // of each: blanks before it
    i32       n;
    iz        textlen;
};

// How a topic is written: in brackets directly after its id or at its
// line's start, to the line's end, else as it is: Paging (virtual memory).
// In quotes it may go on over lines.
static MindNode mindnode(MindParse *p, Str s)
{
    static struct { Str open, close; i32 shape; } const kinds[] = {
        {"((", "))", BXS_CIRCLE},  {"(-", "-)", BXS_STADIUM}, {"(", ")", BXS_ROUND},
        {"))", "((", BXS_HEXAGON}, {")",  "(",  BXS_STADIUM},  // a bang, a cloud
        {"{{", "}}", BXS_HEXAGON}, {"[",  "]",  BXS_RECT},
    };
    MindNode r = {};
    r.shape = BXS_BARE;
    iz at = 0;
    for (; at<s.len && !cpin("([{)", s[at]); at++) {}
    Str rest = cuthead(s, at);
    b32 text = mindcalls(rest) || (takehead(s, at)=="O" && mindgrows(rest));
    for (i32 k = 0; k<countof(kinds) && r.shape==BXS_BARE; k++) {
        if (!startswith(rest, kinds[k].open) || (at && whitespace(s[at-1]))) {
            continue;
        } else if (kinds[k].open.len==2 && rest.len>2 &&
                   mindcalls(span(rest.data+1, rest.data+rest.len-1))) {
            continue;  // ((a) and (b)) has one around two
        }
        Str in = cuthead(rest, kinds[k].open.len);
        if (startswith(in, "\"") && find(cuthead(in, 1), "\"")<0) {
            iz  beg = in.data - p->x->s.data;
            Str all = cuthead(p->x->s, beg);
            iz  end = find(cuthead(all, 1), "\"") + 2;
            if (end>1 && startswith(trimleft(cuthead(all, end)), kinds[k].close)) {
                r.label = takehead(all, end);
                r.shape = kinds[k].shape;
                dgseek(p->x, beg + end + find(cuthead(all, end), kinds[k].close) + kinds[k].close.len);
            }
        } else if (endswith(in, kinds[k].close)) {
            Str label  = trim(cuttail(in, kinds[k].close.len));
            b32 quoted = label.len>2 && label[0]=='"' && find(cuthead(label, 1), "\"")==label.len-2;
            if (label.len && label!="\"\"" && (quoted || !text)) {  // fork() is a text too
                r.label = label;
                r.shape = kinds[k].shape;
            }
        }
    }
    r.label = r.shape==BXS_BARE ? s : r.label;
    r.label = dgtext(p->perm, r.label, DGT_QUOTES | DGT_BOX | DGT_MARKED);
    if (!r.label.data) {
        whyset(p->why, "too large to draw");
    }
    return r;
}

// Reads a line: a topic, under the last one before it that has fewer blanks
// before it. Icons and classes say nothing here.
static void mindline(MindParse *p, Str s)
{
    iz in = 0;
    for (iz i = s.data - p->x->s.data; i>0 && (p->x->s[i-1]==' ' || p->x->s[i-1]=='\t'); i--) {
        in++;
    }
    static Str const extras[] = {":::", "::icon("};
    for (i32 k = 0; k < countof(extras); k++) {
        iz i = find(s, extras[k]);
        s = i>=0 ? trimright(takehead(s, i)) : s;
    }
    if (!s.len) {
        return;
    } else if (p->n == DG_BOXMAX) {
        whyset(p->why, "too large to draw");
        return;
    }
    MindNode r = mindnode(p, s);
    i32      k = p->n - 1;
    for (; k>=0 && p->indent[k]>=in; k--) {}
    MindNode *up = k<0 ? 0 : p->nodes + k;
    r.parent = k;
    r.depth  = up ? up->depth + 1 : 0;
    r.branch = !up ? -1 : up->branch;
    if (up && !up->depth) {  // the next one of its
        r.branch = 0;
        for (i32 i = 0; i < p->n; i++) {
            r.branch += p->nodes[i].parent == k;
        }
    }
    if (up) {
        up->inner = 1;
    }
    p->textlen     += r.label.len;
    p->indent[p->n] = in;
    p->nodes[p->n++] = r;
}

// A mindmap, whose lines follow in x after its first, which ended in rest;
// null with why set.
static Diagram *mindparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, ChartWhy *why)
{
    MindParse p = {};
    p.perm   = perm;
    p.x      = x;
    p.why    = why;
    p.nodes  = chartalloc<MindNode>(&scratch, DG_BOXMAX);
    p.indent = chartalloc<iz>(&scratch, DG_BOXMAX);
    if (!p.nodes || !p.indent) {
        whyset(why, "too large to draw");
    }
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        mindline(&p, plotline(l.s));
    }
    if (!why->set && !p.n) {
        whyset(why, "nothing to draw");
    }
    if (why->set) {
        return 0;
    }

    DgName name = {};
    title = dgtext(perm, title, DGT_QUOTES);
    nameput(&name, title);
    if (!name.len) {
        nameall(&name, "Mindmap, ", " topic: ", " topics: ", &p.nodes->label, sizeof(*p.nodes), p.n);
    }
    Diagram *d = chartalloc<Diagram>(perm, 1);
    if (d) {
        d->title   = title;
        d->name    = namekeep(perm, &name, {});
        d->mind    = dgkeep(perm, p.nodes, p.n);
        d->nmind   = p.n;
        d->textlen = p.textlen + title.len;
    }
    if (!d || !title.data || !d->name.data || !d->mind) {
        whyset(why, "too large to draw");
        return 0;
    }
    return d;
}


// Settings
//
// How a diagram is to look, in its frontmatter as YAML (config: sankey:
// suffix: " TWh") or in a %%{init: ...}%% as JSON, or nearly.

// What a key is set to in s, without the quotes around it. If that is more
// keys, what it is ends early, but begins where they do. Null data if the
// key isn't there.
static Str dgsetting(Str s, Str key)
{
    Str r     = {};
    b32 start = 1;  // of a line, or of what is in braces
    i32 depth = 0;
    for (iz i = 0; i<s.len && !r.data;) {
        u8 c = s[i];
        if (whitespace(c) || cpin("{},:", c)) {
            depth += (c=='{') - (c=='}');
            start  = c=='\n' || c=='{' || (c==',' && depth>0) || (start && c!='}');
            i++;
            continue;
        }
        b32 quoted = c=='"' || c=='\'';
        iz  beg    = i + quoted;
        iz  end    = beg;
        for (; end<s.len && s[end]!='\n' && (quoted ? s[end]!=c : !cpin("{},:", s[end])); end++) {}
        b32 its = start && trim(span(s.data+beg, s.data+end))==key;
        i     = end + (quoted && end<s.len && s[end]==c);
        start = 0;
        if (!its) {
            continue;
        }
        for (; i<s.len && (s[i]==' ' || s[i]=='\t'); i++) {}
        if (i==s.len || s[i]!=':') {
            continue;
        }
        for (i++; i<s.len && (s[i]==' ' || s[i]=='\t'); i++) {}
        beg    = i;
        quoted = i<s.len && (s[i]=='"' || s[i]=='\'');
        for (i += quoted; i<s.len && s[i]!='\n'; i++) {
            b32 note = i>beg && s[i]=='#' && s[i-1]==' ';
            if (quoted ? s[i]==s[beg] : note || (depth>0 && cpin(",}", s[i]))) {
                break;
            }
        }
        r = span(s.data+beg+quoted, s.data+i);
        r = quoted ? r : trimright(r);
    }
    return r;
}

// What a key is set to in the source, whose frontmatter is front: as the
// last %%{...}%% has it that does, else as that. Null data if none do.
static Str dgconfig(DgScan *x, Str front, Str key)
{
    Str r = dgsetting(front, key);
    for (Str s = x->s;;) {
        iz beg = find(s, "%%{");
        iz end = beg<0 ? -1 : find(cuthead(s, beg), "}%%");
        if (end < 0) {
            return r;
        }
        Str its = dgsetting(takehead(cuthead(s, beg+2), end-1), key);
        r = its.data ? its : r;
        s = cuthead(s, beg + end + 3);
    }
}


// Values with a unit

struct DgValue {
    f64 v;
    Str before;    // a currency's sign, or empty
    Str after;     // its unit, with the blanks around that
    i32 decimals;
    b32 ok;
};

// Whether s begins with a sign of a currency, and how long that is.
static iz dgsign(Str s)
{
    iz  i = 0;
    i32 c = s.len ? utf8decode(s, &i) : 0;
    return c=='$' || (c>=0xa2 && c<=0xa5) || (c>=0x20a0 && c<=0x20cf) || c==0xffe5 ? i : 0;
}

// Whether what follows a number is a unit, not more of it, as in 1/2, 5-10,
// 6'500 or 5€50.
static b32 dgisunit(Str s)
{
    static i32 const more[][2] = {  // digits, fractions, dashes, dots, arrows, ...
        {0x80,   0xa1},   {0xa6,   0xaf},   {0xb1,   0xb4},   {0xb6,   0xb9},   {0xbb,   0xbf},
        {0xd7,   0xd7},   {0xf7,   0xf7},   {0x660,  0x669},  {0x66b,  0x66c},  {0x2000, 0x202f},
        {0x2034, 0x209f}, {0x2150, 0x22ff}, {0x3000, 0x303f}, {0xff01, 0xff03}, {0xff06, 0xff07},
        {0xff09, 0xff20}, {0xff5e, 0xff5e},
    };
    iz  i      = 0;
    i32 c      = s.len ? utf8decode(s, &i) : 'a';
    b32 letter = c<0x80 ? alnum((u8)c) && !digit((u8)c) :  // m3, but not Arabic's %
                          c>=0xc0 && c<0x2000 && c!=0x66a;
    b32 r      = c>=0x80 || letter || cpin("%$(", c);
    for (i32 k = 0; k < countof(more); k++) {
        r &= c<more[k][0] || c>more[k][1];
    }
    return r && (letter || c=='(' || i==s.len || !digit(s[i]));
}

// A value as written: 1200, 1,200.50, $5 or 12 TWh.
static DgValue dgvalue(Str s)
{
    DgValue r = {};
    u8      tmp[64];
    Buf     b = chartstackbuf(tmp, countof(tmp));
    s        = cuttail(s, endswith(s, ";") && !dgentityends(s));
    b32 less = startswith(s, "-") && dgsign(cuthead(s, 1));  // -$5
    s        = cuthead(s, less);
    r.before = takehead(s, dgsign(s));
    iz  i     = r.before.len;
    i32 group = 0;     // digits since the last comma, or before the first
    b32 comma = 0;
    b32 point = 0;
    b32 good  = 1;
    b32 any   = 0;
    for (; i<s.len && s[i]==' '; i++) {}
    if (i<s.len && cpin("+-", s[i])) {
        putbyte(&b, s[i++]);
        good = !less;
    }
    for (; i<s.len && b.len<countof(tmp)-8 && (digit(s[i]) || cpin(".,", s[i])); i++) {
        if (s[i]==',' || (s[i]=='.' && !point)) {
            b32 thousands = group && group<=3 && s[i-group]!='0';  // not 0,125
            good &= !point && (comma ? group==3 : s[i]=='.' || thousands);
            point = s[i]=='.';
            comma = !point;
            group = 0;
        } else {
            good &= s[i]!='.';
            any   = 1;
            group++;
            r.decimals += point;
        }
        if (s[i] != ',') {
            putbyte(&b, s[i]);
        }
    }
    good &= any && (!comma || group==3);
    if (i+1<s.len && (s[i]=='e' || s[i]=='E')) {
        iz k = i + 1 + cpin("+-", s[i+1]);
        i32 e = 0;
        if (k<s.len && digit(s[k])) {
            b32 down = s[i+1]=='-';
            putbyte(&b, 'e');
            putbyte(&b, down ? '-' : '+');
            for (; k<s.len && digit(s[k]); k++) {
                e = e<1000 ? e*10 + (s[k] - '0') : e;
            }
            print(&b, (i64)e);
            r.decimals = grmax(r.decimals + (down ? e : -e), 0);
            i = k;
        }
    }
    r.after = cuthead(s, i);
    if (good && dgisunit(trim(r.after))) {
        Float f = chartdecimal(finish(&b), 1);
        r.v  = less ? -f.val : f.val;
        r.ok = f.ok && chartfinite(f.val);
    }
    return r;
}


// Parsing Sankey diagrams
//
// A line is a record, as CSV has them: what a flow is from, what to, and
// how much. Values may have a unit or a currency's sign, but all the same, as
// 5 and 5k are not to be compared, and commas between thousands, in quotes or
// not; the names of what is in the columns may stand first. A flow of nothing
// is one too, and needs no unit.

struct SankeyParse {
    PlotParse   p;
    SankeyNode *nodes;
    i32         nnodes;
    SankeyFlow *flows;
    i32         nflows;
    i32        *lines;     // each flow's
    i32         decimals;  // of a value, at most
    b32         units;     // these are known:
    Str         before;    //   what every value has around it
    Str         after;
};

struct SankeyField {
    Str s;       // without the quotes around it
    b32 quoted;
    b32 more;    // a comma follows
    b32 ok;
    iz  end;     // where the next one begins, or its line ends
};

// The field that begins at i in a source: up to a comma, the end of the line
// or, unless it is a name, a comment there. In quotes it may have those in
// it, and "" for a quote.
static SankeyField sankeyfield(Arena *a, Str s, iz i, b32 name)
{
    SankeyField r = {};
    for (; i<s.len && (s[i]==' ' || s[i]=='\t'); i++) {}
    iz beg = i;
    r.quoted = i<s.len && s[i]=='"';
    if (r.quoted) {
        iz doubled = 0;
        for (i++; i<s.len; i++) {
            if (s[i] == '"') {
                if (i+1==s.len || s[i+1]!='"') {
                    break;
                }
                i++;
                doubled++;
            }
        }
        if (i == s.len) {
            return r;
        }
        r.s = span(s.data+beg+1, s.data+i);
        if (doubled) {
            u8 *d = chartalloc<u8>(a, r.s.len);
            iz  n = 0;
            for (iz k = 0; k<r.s.len && d; k++) {
                d[n++] = r.s[k];
                k += r.s[k] == '"';
            }
            r.s = {d, n};
        }
        for (i++; i<s.len && s[i]!='\n' && whitespace(s[i]); i++) {}
    } else {
        for (; i<s.len && s[i]!=',' && s[i]!='\n'; i++) {
            if (!name && startswith(cuthead(s, i), "%%")) {
                break;
            }
        }
        r.s = trim(span(s.data+beg, s.data+i));
    }
    r.more = i<s.len && s[i]==',';
    r.ok   = r.more || i==s.len || s[i]=='\n' || startswith(cuthead(s, i), "%%");
    for (; !r.more && i<s.len && s[i]!='\n'; i++) {}
    r.end  = i + r.more;
    return r;
}

// The node called what a field says, a new one if there is none yet, or -1.
static i32 sankeynode(SankeyParse *k, Arena tmp, Str s)
{
    Str label = dgtext(&tmp, s, DGT_FOLDED);
    i32 i     = 0;
    for (; i<k->nnodes && k->nodes[i].label!=label; i++) {}
    if (label.data && !label.len) {
        return -1;
    } else if (i < k->nnodes) {
        return i;
    }
    label = label.data && i<DG_BOXMAX ? plotcopy(&k->p, k->p.perm, label) : Str{};
    if (!label.data) {
        plotlarge(&k->p);
        return -1;
    }
    k->nodes[k->nnodes++].label = label;
    return i;
}

// Whether line s is a flow, or what the columns are called, and reads it.
static b32 sankeyrecord(SankeyParse *k, Str s)
{
    DgScan     *x    = k->p.x;
    Arena       tmp  = *k->p.scratch;
    SankeyField f[3] = {};
    Str         last = {};  // of those after the second, and not empty
    b32         bare = 1;   //   whether none has quotes
    i32         n    = 0;
    iz          at   = s.data - x->s.data;
    for (b32 more = 1; more; n++) {
        SankeyField t = sankeyfield(&tmp, x->s, at, n<2);
        if (!t.ok) {
            return 0;
        } else if (!t.s.data) {
            plotlarge(&k->p);
            return 1;
        }
        f[n<3 ? n : 2] = n<3 ? t : f[2];
        last = n>1 && t.s.len ? t.s : last;
        bare = n>1 ? bare && !t.quoted : 1;
        at   = t.end;
        more = t.more;
    }
    Str what = f[2].s;
    if (last.len && last.data!=what.data) {  // commas between thousands
        if (!bare || !what.len) {
            return 0;
        }
        what = span(what.data, last.data+last.len);
    }
    if (n<3 || !f[0].s.len || !f[1].s.len) {
        return 0;
    }
    DgValue v     = dgvalue(what);
    v.ok &= what.len==f[2].s.len || find(v.after, ",")<0;  // not only between those
    b32     names = (equalfold(f[0].s, "source") || equalfold(f[0].s, "from")) &&
                    (equalfold(f[1].s, "target") || equalfold(f[1].s, "to"));
    if (!v.ok) {
        return names && !k->nflows;
    }
    Str unit = trim(v.after);
    b32 says = v.v>0 || v.before.len || unit.len;
    if (v.v < 0) {
        plotfail(&k->p, "can't draw a flow of ", what);
        return 1;
    } else if (says && k->units && (v.before!=k->before || unit!=trim(k->after))) {
        plotfail(&k->p, "can't compare ", what, " with values in another unit");
        return 1;
    } else if (k->nflows == DG_LINKMAX) {
        plotlarge(&k->p);
        return 1;
    }
    i32 nnodes = k->nnodes;
    i32 from   = sankeynode(k, tmp, f[0].s);
    i32 to     = from<0 ? -1 : sankeynode(k, tmp, f[1].s);
    if (to < 0) {
        k->nnodes = nnodes;
        return k->p.why->set;
    } else if (from == to) {
        plotfail(&k->p, "can't draw a flow from ", f[0].s, " to itself");
        return 1;
    }
    if (says && !k->units) {
        k->units  = 1;
        k->before = plotcopy(&k->p, k->p.perm, v.before);
        k->after  = plotcopy(&k->p, k->p.perm, unit.len ? v.after : unit);
    }
    k->decimals = grmax(k->decimals, v.decimals);
    k->nodes[from].nout++;
    k->nodes[from].out += v.v;
    k->nodes[to].nin++;
    k->nodes[to].in    += v.v;
    k->lines[k->nflows]   = k->p.line;
    k->flows[k->nflows++] = {from, to, v.v, {}};
    if (at > x->i) {
        dgseek(x, at);
    }
    return 1;
}

// What stands before every value, or after it, on one line, with the blank
// that it may have on a side: what key is set to, or as the source has it.
static DgName sankeyunit(SankeyParse *k, Str front, Str key, Str has)
{
    DgName r     = {};
    Arena  tmp   = *k->p.scratch;
    Str    all   = k->p.x->s;
    Str    s     = dgconfig(k->p.x, front, key);
    u8     quote = s.data ? s.data[-1] : 0;
    if (quote=='"' && find(s, "\\")>=0) {  // JSON's escapes, and maybe ends early
        JsonParser p = {};
        p.src  = all;
        p.off  = s.data - all.data - 1;
        p.perm = &tmp;
        if (!fits(&tmp, all.len)) {
            plotlarge(&k->p);
            return r;
        }
        Str t = jsonstring(&p);
        dgblanks(t);
        s = t.data ? t : s;
    } else if (quote!='"' && quote!='\'' && (!s.len || s=="~" || equalfold(s, "null"))) {
        s = has;
    }
    Str t = dgtext(&tmp, s, DGT_FOLDED);
    if (!t.data) {
        plotlarge(&k->p);
    } else if (t.len) {
        nameput(&r, s[0]==' ' ? Str(" ") : Str(""));
        nameput(&r, t);
        nameput(&r, s[s.len-1]==' ' ? Str(" ") : Str(""));
    }
    return r;
}

// Texts that say what a diagram's values are, one after another.
struct SankeyText {
    SankeyParse *k;
    Buf          b;
    DgName       before, after;  // every value
};

// A name on one line, cut if it is long.
static void sankeyname(SankeyText *t, Str s)
{
    DgName r = {};
    nameput(&r, s);
    print(&t->b, {r.buf, r.len});
}

// A value: with the decimals that those it adds up have, or if brief to two of
// them, or to three digits where that is more. One that would be mostly zeros
// is as 1.74e+17.
static void sankeynum(SankeyText *t, f64 v, b32 brief)
{
    i32         e = v>0 ? chartexp10(v) : 0;
    ChartNumFmt f = {};
    f.sign  = '-';
    f.group = 1;
    f.type  = 'f';
    f.prec  = brief ? grmin(grmax(2, 2-e), t->k->decimals) : t->k->decimals;
    f.prec  = grmax(grmin(f.prec, 14-e), 0);  // what an f64 has
    f.trim  = 1;
    if (e>14 || e<-6) {
        f.type = 'e';
        f.prec = brief ? 2 : 14;
    }
    print(&t->b, {t->before.buf, t->before.len});
    chartfmtnum(&t->b, &f, v);
    print(&t->b, {t->after.buf, t->after.len});
}

// The text so far, kept, and none after that.
static Str sankeykeep(SankeyText *t)
{
    Str s = plotcopy(&t->k->p, t->k->p.perm, finish(&t->b));
    t->b.len = 0;
    return s;
}

// The texts of nodes and flows, and the accessible name.
static Str sankeytexts(SankeyParse *k, b32 values, DgName before, DgName after)
{
    enum : iz { ROOM = 4096 };  // any takes less: a few names and values
    SankeyText t = {};
    u8        *d = chartalloc<u8>(k->p.scratch, ROOM);
    if (!d) {
        plotlarge(&k->p);
        return {};
    }
    t.k      = k;
    t.b      = chartstackbuf(d, ROOM);
    t.before = before;
    t.after  = after;
    for (i32 i = 0; i < k->nnodes; i++) {
        SankeyNode *n = k->nodes + i;
        if (values) {
            sankeynum(&t, n->in>n->out ? n->in : n->out, 1);
            n->value = sankeykeep(&t);
        }
        sankeyname(&t, n->label);
        if (n->nin) {
            print(&t.b, "\nIn: ");
            sankeynum(&t, n->in, 0);
        }
        if (n->nout) {
            print(&t.b, "\nOut: ");
            sankeynum(&t, n->out, 0);
        }
        n->tip = sankeykeep(&t);
    }

    DgName name = {};
    nameput(&name, k->p.acctitle.len ? k->p.acctitle : k->p.title);
    b32 list = !name.len;
    if (list) {
        namecount(&name, "Sankey diagram, ", k->nflows, " flow: ", " flows: ");
    }
    for (i32 i = 0; i < k->nflows; i++) {
        SankeyFlow *f    = k->flows + i;
        SankeyNode *from = k->nodes + f->from;
        SankeyNode *to   = k->nodes + f->to;
        if (list) {
            nameput(&name, i ? Str(", ") : Str(""));
            nameput(&name, from->label);
            nameput(&name, " to ");
            nameput(&name, to->label);
            nameput(&name, " ");
            sankeynum(&t, f->v, 1);
            nameput(&name, finish(&t.b));
            t.b.len = 0;
        }
        print(&t.b, "From: ");
        sankeyname(&t, from->label);
        print(&t.b, "\nTo: ");
        sankeyname(&t, to->label);
        print(&t.b, "\nValue: ");
        sankeynum(&t, f->v, 0);
        if (f->v > 0) {
            print(&t.b, "\nShare: ");
            pieshare(&t.b, f->v/from->out);
            print(&t.b, " of ");
            sankeyname(&t, from->label);
            print(&t.b, ", ");
            pieshare(&t.b, f->v/to->in);
            print(&t.b, " of ");
            sankeyname(&t, to->label);
        }
        f->tip = sankeykeep(&t);
    }
    return namekeep(k->p.perm, &name, k->p.accdescr);
}

// Each node's column. Flows in a circle are a reason.
static void sankeycolumns(SankeyParse *k, Arena tmp, Sankey *s, i32 align)
{
    SkGraph g = {};
    g.nodes  = chartalloc<SkNode>(&tmp, k->nnodes);
    g.flows  = chartalloc<SkFlow>(&tmp, k->nflows);
    g.nnodes = k->nnodes;
    g.nflows = k->nflows;
    i32 *room = chartalloc<i32>(&tmp, 2*k->nnodes);
    if (!g.nodes || !g.flows || !room) {
        plotlarge(&k->p);
        return;
    }
    for (i32 i = 0; i < k->nflows; i++) {
        g.flows[i].from = k->flows[i].from;
        g.flows[i].to   = k->flows[i].to;
    }
    i32 back = skcolumns(&g, align, room);
    if (back >= 0) {
        k->p.line = k->lines[back];
        plotfail(&k->p, "can't draw a flow that leads back to ", k->nodes[k->flows[back].to].label);
    }
    for (i32 i = 0; i < k->nnodes; i++) {
        k->nodes[i].col = g.nodes[i].col;
    }
    s->ncols = g.ncols;
}

// How the source asks for it to look, in Mermaid's settings; what isn't
// known of them says nothing.
static void sankeylook(SankeyParse *k, Str front, Sankey *s)
{
    DgScan *x    = k->p.x;
    Str     link = dgconfig(x, front, "linkColor");
    s->color = !link.len || equalfold(link, "gradient") ? (i32)SKC_BLEND :
               equalfold(link, "source")                ? (i32)SKC_FROM  :
               equalfold(link, "target")                ? (i32)SKC_TO    :
               dgcolor(link).ok                         ? (i32)SKC_ALL   : (i32)SKC_BLEND;
    s->tint  = dgtint(dgcolor(link));
    Str colors = dgconfig(x, front, "nodeColors");
    if (colors.data) {
        colors = span(colors.data, x->s.data+x->s.len);
        iz front1 = find(colors, "\n---");
        iz init1  = find(colors, "}%%");
        colors = front1>=0 && (init1<0 || front1<init1) ? takehead(colors, front1) :
                 init1>=0                               ? takehead(colors, init1)  : colors;
    }
    for (i32 i = 0; i<k->nnodes && colors.data; i++) {
        ChartRgb c = dgcolor(dgsetting(colors, k->nodes[i].label));
        k->nodes[i].tint = dgtint(c);
        k->nodes[i].gray = c.ok && !k->nodes[i].tint.ok;
    }
}

// A Sankey diagram, whose lines follow in x after its first, which ended in
// rest, and whose frontmatter is front; null with why set.
static Diagram *sankeyparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, Str front,
                            ChartWhy *why)
{
    static Str const aligns[] = {"justify", "left", "right", "center"};  // SKA_*
    SankeyParse k = {};
    k.p.perm    = perm;
    k.p.scratch = &scratch;
    k.p.x       = x;
    k.p.why     = why;
    k.p.line    = x->line;
    k.p.title   = title.len ? plottext(&k.p, title) : Str{};
    k.nodes     = chartalloc<SankeyNode>(&scratch, DG_BOXMAX);
    k.flows     = chartalloc<SankeyFlow>(&scratch, DG_LINKMAX);
    k.lines     = chartalloc<i32>(&scratch, DG_LINKMAX);
    if (!k.nodes || !k.flows || !k.lines) {
        plotlarge(&k.p);
    }
    rest = takehead(rest, startswith(rest, "%%") ? 0 : rest.len);
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        k.p.line = x->line;
        Str w    = dgword(l.s);
        Str t    = trimleft(cuthead(l.s, w.len));
        b32 says = w=="title" ? !k.nflows && !startswith(t, ",") :  // if it can be either
                                startswith(w, "acc") && t.len && cpin(":{", t[0]);
        if (l.s.len && !(says && plotsaid(&k.p, l.s)) && !sankeyrecord(&k, l.s) &&
                !plotsaid(&k.p, l.s)) {
            plotfail(&k.p, "can't read ", l.s);
        }
    }
    f64 sum = 0;
    for (i32 i = 0; i < k.nflows; i++) {
        sum += k.flows[i].v;
    }
    if (!why->set && !(sum > 0)) {
        whyset(why, "nothing to draw");
    } else if (!why->set && !(sum < 1e300)) {
        plotlarge(&k.p);
    }
    if (why->set) {
        return 0;
    }

    Sankey s     = {};
    Str    order = dgconfig(x, front, "nodeAlignment");
    i32    align = 0;
    for (i32 i = 0; i < countof(aligns); i++) {
        align = equalfold(order, aligns[i]) ? i : align;
    }
    sankeycolumns(&k, scratch, &s, align);
    sankeylook(&k, front, &s);
    DgName before  = sankeyunit(&k, front, "prefix", k.before);
    DgName after   = sankeyunit(&k, front, "suffix", k.after);
    b32    values  = !equalfold(dgconfig(x, front, "showValues"), "false");
    Str    name    = sankeytexts(&k, values, before, after);
    Diagram *d = chartalloc<Diagram>(perm, 1);
    Sankey  *r = chartalloc<Sankey>(perm, 1);
    if (d && r) {
        s.nodes   = dgkeep(perm, k.nodes, k.nnodes);
        s.flows   = dgkeep(perm, k.flows, k.nflows);
        s.nnodes  = k.nnodes;
        s.nflows  = k.nflows;
        *r        = s;
        d->sankey = r;
        d->title  = dgcopy(perm, k.p.title);
        d->name   = name;
        d->textlen = d->title.len;
        for (i32 i = 0; i < k.nnodes; i++) {
            d->textlen += k.nodes[i].label.len + k.nodes[i].value.len;
        }
    }
    if (!d || !r || !s.nodes || !s.flows || !d->title.data || !name.data) {
        plotlarge(&k.p);
    }
    return why->set ? 0 : d;
}


// Parsing XY charts
//
// Bars and lines over an x axis of categories or of numbers, as a chart with
// a layer for each. What Mermaid leaves out is shown too: the names of bars
// and lines, in a legend; bars of several series, side by side; and every
// value, with the range that an axis was given widened to hold them.

enum : i32 {
    XY_SERMAX = 50,    // bars and lines
    XY_VALMAX = 4000,  // the values of them all
    XY_DOTMAX = 40,    // the values of a line that has a dot on each
};

struct XyUnit {
    b32 known;
    b32 loose;   // only a zero has said it
    Str before;  // what is around the numbers in it
    Str after;
};

struct XyAxis {
    Str    title;     // or empty
    b32    range;     // it goes from one number to another
    f64    from;
    f64    to;
    XyUnit units[2];  // of its values, and of its range
};

struct XySeries {
    Str name;    // or empty
    b32 bar;
    i32 beg;     // of its values in all of them
    i32 n;
    i32 line;    // where it is in the source
};

struct XyParse {
    PlotParse p;         // whose names are the categories,
    Str      *cats;      // and these what they are called in the spec (plotname)
    b32       lies;      // the x axis is at the side, and bars lie
    XyAxis    axes[2];   // x, y
    XySeries *series;
    i32       nseries;
    f64      *values;    // NaN where there is none
    i32       nvalues;
    u8       *text;      // a statement read (xystatement)
    Str      *items;     // of the list in it
    i32      *lines;     //   where each is in the source
    i32       nitems;
    iz        bare[2];   // up to there no text in ', or in ", begins
};

struct XyStmt {
    Str text;  // as it is written, but for more lines
    Str head;  // what is before its list, or all of it
    b32 list;  // it has one: XyParse's items
};

static Str xyword(Str s)  // the keyword that s may begin with
{
    iz i = 0;
    for (; i<s.len && (letter(s[i]) || s[i]=='-'); i++) {}
    return takehead(s, i);
}

enum : i32 { XYS_NONE, XYS_TITLE, XYS_ACC, XYS_X, XYS_Y, XYS_BAR, XYS_LINE };

static i32 xykind(Str w)  // which statement a word begins
{
    static struct { Str word; i32 kind; } const words[] = {
        {"title", XYS_TITLE},  {"accTitle", XYS_ACC}, {"accDescr", XYS_ACC}, {"accDescription", XYS_ACC},
        {"x-axis", XYS_X},     {"xAxis", XYS_X},      {"y-axis", XYS_Y},     {"yAxis", XYS_Y},
        {"bar", XYS_BAR},      {"line", XYS_LINE},
    };
    i32 i = 0;
    for (; i<countof(words) && !equalfold(w, words[i].word); i++) {}
    return i<countof(words) ? words[i].kind : XYS_NONE;
}

struct XyQuote {
    iz  end;  // where the text ends, or if it doesn't, its line
    b32 ok;
};

static b32 xyedge(Str s, iz i)  // no word is at i
{
    return i<0 || i>=s.len || whitespace(s[i]) || cpin("[],:;", s[i]);
}

// The text in quotes that begins at i. A ' ends it before a blank or a mark,
// as it may be an apostrophe. There a quote after a \ may be in it or end it,
// as in "C:\", which it doesn't if the next one without that does.
static XyQuote xyquote(Str s, iz i)
{
    XyQuote r    = {};
    iz      next = i;
    for (r.end = i+1; r.end<s.len && s[r.end]!='\n' && !r.ok; r.end++) {
        b32 mine = s[r.end] == s[i];
        b32 last = mine && xyedge(s, r.end+1);
        if (last && s[r.end-1]=='\\') {
            next = next>r.end ? next : r.end+1;
            for (; next<s.len && s[next]!='\n' && (s[next]!=s[i] || s[next-1]=='\\'); next++) {}
            r.ok = next==s.len || s[next]=='\n' || xyedge(s, next-1);
        } else {
            r.ok = last || (mine && s[i]=='"' && s[r.end-1]!='\\');
        }
    }
    return r;
}

static void xyitem(XyParse *k, Str s, i32 line)
{
    if (k->nitems == XY_VALMAX) {
        plotlarge(&k->p);
    } else {
        k->lines[k->nitems]   = line;
        k->items[k->nitems++] = trim(s);
    }
}

// Reads the statement of a kind (XYS_*) that begins at s, in the line last
// read, up to a ; or that line's end; but if it may have a list, in brackets,
// that may go on over more lines. After the list, the range or the title in
// quotes that ends it, the next one may begin, too. The source is then read
// on from there. Comments in it are left out. The last brackets are the list
// if nothing follows them, as in Time [s] [1, 2]. What is returned lasts until
// the next one is read.
static XyStmt xystatement(XyParse *k, Str s, i32 kind)
{
    PlotParse *p     = &k->p;
    Str        all   = p->x->s;
    b32        lists = kind!=XYS_TITLE && kind!=XYS_ACC;
    b32        axis  = kind==XYS_X || kind==XYS_Y;
    u8        *d     = k->text;
    iz         n     = 0;        // bytes in d
    iz         list  = -1;       // where the last brackets are in it
    iz         item  = 0;        // and the next item in those,
    i32        first = 0;        //   the line it begins in, or 0
    i32        line  = p->line;
    b32        in    = 0;        // they are still open
    iz         beg   = s.data - all.data;
    iz         head  = beg + xyword(s).len;
    iz         said  = -1;       // where its text on the first line ends
    b32        any   = 0;        // it has more than its keyword
    b32        range = 0;        // it has an arrow
    b32        whole = 0;        // it has all that it may have
    b32        next  = 0;        // and another follows it
    iz         i     = beg;
    k->nitems = 0;
    for (; i<all.len && !p->why->set; i++) {
        u8  c     = all[i];
        b32 blank = whitespace(c);
        b32 edge  = i==beg || i==head || xyedge(all, i-1);
        b32 after = edge || all[i-1]=='"' || all[i-1]=='\'';
        b32 fresh = in ? !first : !any;  // the first of an item, or of all but the keyword
        if ((after || (axis && range)) && startswith(cuthead(all, i), "%%")) {
            said = said<0 ? i : said;
            for (; i<all.len && all[i]!='\n'; i++) {}
            i--;
            continue;
        }
        d[n]  = c;
        first = in && !blank && !first ? line : first;
        line += c == '\n';
        b32 ends = c==';' && kind!=XYS_ACC && !dgentityends({d, n+1});
        if (!in && (c=='\n' || ends)) {
            break;
        } else if (whole && after && !in && !blank && xykind(xyword(cuthead(all, i)))) {
            next = 1;
            break;
        } else if (edge && (c=='"' || (c=='\'' && fresh)) && i>=k->bare[c=='"']) {
            XyQuote q = xyquote(all, i);
            if (q.ok) {
                copybytes(d+n, all.data+i, q.end-i);
                n    += q.end - i;
                i     = q.end - 1;
                list  = in ? list : -1;
                whole = in ? whole : !any && (axis || kind==XYS_TITLE);
                any   = 1;
                continue;
            }
            k->bare[c=='"'] = q.end;
        }
        if (lists && c=='[' && (in ? said<0 : k->nitems>1)) {  // a list in a list, or after one
            Cut line = cut(cuthead(all, beg), '\n');
            plotfail(p, "can't read ", trim(line.head));
        } else if (in && (c=='[' || ends)) {
            plotfail(p, "no ] for its [");
        } else if (in && c==',') {
            xyitem(k, span(d+item, d+n), first);
            item  = n + 1;
            first = 0;
        } else if (in && c==']') {
            in    = 0;
            whole = 1;
            if (trim(span(d+item, d+n)).len) {  // else a comma was the last
                xyitem(k, span(d+item, d+n), first);
            }
        } else if (lists && c=='[') {
            in   = 1;
            any  = 1;
            list = n;
            item = n + 1;
            first     = 0;
            k->nitems = 0;
        } else if (!in && !blank && c!=']' && c!=',') {
            whole = axis && range;
            range = range || (n>1 && c=='>' && d[n-1]=='-' && d[n-2]=='-');
            any   = any || (i>=head && c!=':');
            list  = -1;
        }
        said = said<0 && c=='\n' ? i : said;
        d[n++] = blank ? ' ' : c;
    }
    if (in) {
        plotfail(p, "no ] for its [");
    }
    iz to = i + (i<all.len && !next);
    if (to != p->x->i) {
        dgseek(p->x, to);
    }

    XyStmt r = {};
    r.text = trim(span(all.data+beg, all.data+(said<0 ? i : said)));
    r.list = list >= 0;
    r.head = trim({d, r.list ? list : n});
    return r;
}

// Whether s, for a value, says that there is none.
static b32 xynone(Str s)
{
    static Str const words[] = {
        "", "-", "\xe2\x80\x93", "\xe2\x80\x94", "null", "nil", "none", "nan", "na", "n/a",
    };
    b32 r = 0;
    for (i32 i = 0; i < countof(words); i++) {
        r |= equalfold(s, words[i]);
    }
    return r;
}

static b32 xybare(XyUnit *u)
{
    return !u->before.len && !u->after.len;
}

// Whether s is a number on an axis, a value or an end of its range, in *v.
// The values must all have one unit, but for nothing, which needs none, or
// may have another: $0 to $5M. The range is in that too if it has none or only
// it has one, unless the unit may just be a multiple: up to 9000 isn't up to
// 9000k.
static b32 xyvalue(XyParse *k, XyAxis *a, b32 range, Str s, f64 *v)
{
    DgValue t    = dgvalue(s);
    XyUnit  u    = {1, t.v==0, t.before, trim(t.after)};
    XyUnit *own  = a->units + range;
    b32     bare = xybare(&u);
    if (!t.ok) {
        return 0;
    } else if (!(t.v>-1e300 && t.v<1e300)) {  // no chart's scale goes there
        plotfail(&k->p, "", s, " is too large to draw");
    }
    for (i32 i = 0; i<2 && (t.v!=0 || !bare); i++) {
        XyUnit *o     = a->units + i;
        Str     after = u.after.len ? u.after : o->after;
        b32     whole = after.len!=1 || !cpin("kKmMgGtTbB", after[0]);
        b32     same  = u.before==o->before && u.after==o->after;
        b32     lacks = (range || i==1) && whole && (bare || xybare(o));
        b32     loose = (u.loose || o->loose) && !bare && !xybare(o);
        if (o->known && !same && !lacks && !loose) {
            plotfail(&k->p, "can't compare ", s, " with values in another unit");
        }
    }
    if (bare ? t.v!=0 && !own->known : !own->known || xybare(own) || (own->loose && !u.loose)) {
        own->known  = 1;
        own->loose  = u.loose;
        own->before = plotcopy(&k->p, k->p.scratch, u.before);
        own->after  = plotcopy(&k->p, k->p.scratch, u.after);
    }
    own->loose &= u.loose;
    *v = t.v;
    return 1;
}

// The next category. Its place is asked for only after the call that counts it:
// GCC (11 to 16 at least) reads it there even if it is asked for before, where
// a Str is returned in registers, and that would be one too far.
static void xycat(XyParse *k, Str text)
{
    Str name = plotname(&k->p, text);
    k->cats[k->p.nnames-1] = name;
}

// Reads the title of an axis, and its range after that, as in
// "Time (s)" 0 --> 60, if no list is. What s lacks of them stays as it was.
static b32 xyaxis(XyParse *k, XyAxis *a, Str s, b32 list)
{
    b32     marked = s.len && (s[0]=='"' || s[0]=='\'');
    XyQuote q      = marked ? xyquote(s, 0) : XyQuote{};
    Str     title  = takehead(s, q.ok ? q.end : 0);
    Str     rest   = trim(cuthead(s, title.len));
    rest = trimleft(cuthead(rest, title.len && startswith(rest, ":")));
    iz      i      = rest.len;
    for (; i>1 && !(rest[i-1]=='>' && rest[i-2]=='-'); i--) {}
    if (i > 1) {
        Str to = trim(cuthead(rest, i));
        for (i--; i && rest[i-1]=='-'; i--) {}
        Str from = trimright(takehead(rest, i));
        b32 ok   = 0;
        for (i32 words = 0; words<2 && !ok; words++) {  // the unit may be a word
            for (i = words ? trimright(takehead(from, i)).len : from.len; i && !whitespace(from[i-1]); i--) {}
            ok = dgvalue(cuthead(from, i)).ok;
        }
        rest = trimright(takehead(from, i));
        if (!ok || !xyvalue(k, a, 1, cuthead(from, i), &a->from) || !xyvalue(k, a, 1, to, &a->to)) {
            return 0;
        }
        a->range = list = 1;
    }
    if (rest.len && (title.len || (!list && (cut(rest, '"').ok || cut(rest, ',').ok)))) {
        return 0;  // Jan, Feb, Mar is no title
    }
    title = title.len ? title : trimright(cuttail(rest, endswith(rest, ":")));
    if (title.len) {
        a->title = plottext(&k->p, plotunquote(&k->p, title));
    }
    return 1;
}

// Reads what follows bar or line: its name, if it has one, and its values.
static b32 xyseries(XyParse *k, b32 bar, Str name)
{
    PlotParse *p = &k->p;
    if (k->nseries == XY_SERMAX) {
        plotlarge(p);
        return 1;
    }
    XySeries *r = k->series + k->nseries++;
    r->name = plottext(p, plotunquote(p, name));
    r->bar  = bar;
    r->beg  = k->nvalues;
    r->n    = k->nitems;
    r->line = p->line;
    for (i32 i = 0; i<r->n && !p->why->set; i++) {
        Str s = plotunquote(p, k->items[i]);
        s = dgquoted(s, '"') || dgquoted(s, '\'') ? trim(cuttail(cuthead(s, 1), 1)) : s;
        f64 v = chartnan();
        p->line = k->lines[i];
        if (k->nvalues == XY_VALMAX) {
            plotlarge(p);
        } else if (!xynone(s) && !xyvalue(k, k->axes+1, 0, s, &v)) {
            plotfail(p, "can't read ", s, " as a number");
        } else {
            k->values[k->nvalues++] = v;
        }
    }
    return 1;
}

// Whether what follows a statement's keyword, without quotes, goes on with
// another statement that has its range or its list: Sales bar [1, 2], but not
// Sales by line, or Cost per line [USD].
static b32 xymore(Str s)
{
    b32 r    = 0;
    b32 any  = 0;      // a list or a range is after here,
    b32 nums = 0;      //   and the next list begins with a number
    iz  end  = s.len;  // where the first of a list that begins here would end
    for (iz i = s.len-1; i>0 && !r; i--) {
        if (s[i]==']' || s[i]==',') {
            end = i;
        } else if (s[i] == '[') {
            any  = 1;
            nums = end-i<100 && dgvalue(trim(span(s.data+i+1, s.data+end))).ok;
        } else if (startswith(cuthead(s, i), "-->")) {
            any = 1;
        } else if (whitespace(s[i-1])) {
            i32 kind = xykind(xyword(cuthead(s, i)));
            r = kind==XYS_X   || kind==XYS_Y    ? any  :
                kind==XYS_BAR || kind==XYS_LINE ? nums : 0;
        }
    }
    return r;
}

// Reads the statement at s, which the source is then read on from.
static void xyline(XyParse *k, Str s)
{
    PlotParse *p = &k->p;
    Str        w = xyword(s);
    if (equalfold(w, "horizontal") || equalfold(w, "vertical")) {
        k->lies = w.len == 10;
        s = trimleft(cuthead(s, w.len));
        w = xyword(s);
    }
    i32 kind = xykind(w);
    b32 said = kind==XYS_TITLE || kind==XYS_ACC;
    if (said && startswith(trimleft(cuthead(s, w.len)), "{")) {
        plotsaid(p, s);
        return;
    }
    XyStmt t = xystatement(k, s, kind);
    if (p->why->set || !t.text.len) {
        return;
    }

    Str     rest = said ? Str{} : trimleft(cuthead(t.head, w.len));
    XyAxis *x    = k->axes + 0;
    XyAxis *y    = k->axes + 1;
    b32     ok   = 0;
    rest = trimleft(cuthead(rest, startswith(rest, ":")));
    rest = trimright(cuttail(rest, t.list && endswith(rest, ":")));
    Str text = kind==XYS_TITLE || kind==XYS_X || kind==XYS_Y ? trimleft(cuthead(t.text, w.len)) : Str{};
    text = trimleft(cuthead(text, startswith(text, ":")));
    if (text.len && !cpin("\"'", text[0]) && xymore(text)) {
        ok = 0;
    } else if (said) {
        ok = plotsaid(p, t.text);
    } else if (kind == XYS_X) {
        XyAxis a = {};
        a.title = x->title;
        ok = xyaxis(k, &a, rest, t.list) && !(a.range && (t.list || a.from==a.to));
        if (t.list || a.range) {  // the last ones count
            p->nnames = 0;
            *x = a;
        }
        x->title = a.title;
        for (i32 i = 0; t.list && ok && i<k->nitems && !p->why->set; i++) {
            Str     item = k->items[i];
            XyQuote q    = item.len && cpin("\"'", item[0]) ? xyquote(item, 0) : XyQuote{};
            ok = !q.ok || q.end==item.len;  // else a comma is missing
            if (p->nnames == DG_BOXMAX) {
                plotlarge(p);
            } else {
                xycat(k, plottext(p, plotunquote(p, item)));
            }
        }
    } else if (kind==XYS_Y && t.list && k->nitems==2) {  // from one to the other
        y->range = 0;
        ok = xyaxis(k, y, rest, t.list) && !y->range &&
             xyvalue(k, y, 1, k->items[0], &y->from) && xyvalue(k, y, 1, k->items[1], &y->to);
        y->range = 1;
    } else if (kind == XYS_Y) {
        b32 unit = k->nitems==1 && rest.len;  // Latency [ms]
        rest = t.list && unit ? text : rest;
        ok   = (!t.list || unit) && xyaxis(k, y, rest, t.list);
    } else if (kind) {
        ok = t.list && xyseries(k, kind==XYS_BAR, rest);
    }
    if (!ok) {
        plotfail(p, "can't read ", t.text);
    }
}

// How the numbers from one to another, in so many steps, are written: with
// all of their decimals, but no more than tell one from the next, and years
// without a comma.
static ChartNumFmt xynumfmt(f64 from, f64 to, i32 steps)
{
    ChartNumFmt r    = {};
    f64         step = steps>0 ? __builtin_fabs(to - from)/steps : 1;
    i32         most = step>0 ? grmax(0, grmin(14, 2 - chartexp10(step))) : 0;
    b32         ok   = 0;
    for (; r.prec<most && !ok; r.prec += !ok) {
        f64 a = jsonscale(from, r.prec);
        f64 b = jsonscale(step, r.prec);
        ok = b>0.5 && __builtin_fabs(a - chartfloor(a + 0.5))<1e-6 &&
             __builtin_fabs(b - chartfloor(b + 0.5))<1e-6;
    }
    b32 whole = chartfloor(from)==from && chartfloor(to)==to;
    b32 years = whole && from>=1000 && from<3000 && to>=1000 && to<3000;
    r.type  = 'f';
    r.sign  = '-';
    r.group = !years;
    r.ok    = 1;
    return r;
}

// Whether a title has a unit in it, not just as letters of a word: Tokens has
// no k.
static b32 xyhas(Str title, Str unit)
{
    b32 r = 0;
    for (iz i=0, end=unit.len; end<=title.len && !r; i++, end++) {
        b32 apart = !(dgletter(title, i-1) && dgletter(unit, 0)) &&
                    !(dgletter(title, end) && dgletter(unit, unit.len-1));
        r = apart && span(title.data+i, title.data+end)==unit;
    }
    return r;
}

// An axis's title, with the unit of its numbers unless it has that in it.
static Str xytitle(XyParse *k, XyAxis *a)
{
    XyUnit *u    = a->units + xybare(a->units);
    iz      need = a->title.len + u->before.len + u->after.len + 4;
    u8     *d    = chartalloc<u8>(k->p.scratch, need);
    if (!d) {
        plotlarge(&k->p);
        return {};
    }
    Buf b = chartstackbuf(d, need);
    print(&b, u->before);
    print(&b, u->after);
    Str unit = finish(&b);
    if (!unit.len || xyhas(a->title, unit)) {
        return a->title;
    } else if (a->title.len) {
        b.len = 0;
        print(&b, a->title);
        print(&b, " (");
        print(&b, u->before);
        print(&b, u->after);
        print(&b, ")");
    }
    return finish(&b);
}

// The colors that a setting lists, with commas between them, as they show on
// any background: how many, 0 if there is anything else in it.
static i32 xycolors(Str s, u32 *rgb)
{
    i32 n     = 0;
    i32 depth = 0;
    iz  beg   = 0;
    for (iz i = 0; i<=s.len && n<XY_SERMAX; i++) {
        u8 c = i<s.len ? s[i] : ',';
        depth += (c=='(') - (c==')');
        if (c==',' && (depth<=0 || i==s.len)) {
            Str one = trim(span(s.data+beg, s.data+i));
            beg = i + 1;
            if (one.len) {
                ChartRgb a = dgcolor(one);
                DgTint   t = dgtint(a);
                if (!a.ok) {
                    return 0;
                }
                rgb[n++] = t.ok ? t.rgb : 0xff888888u;
            }
        }
    }
    return n;
}

// Whether the colors of a palette tell so many series apart as well as the
// theme's do: as hues, shades of one color are the same.
static b32 xyapart(u32 *rgb, i32 n, i32 nseries)
{
    b32 r = 1;
    for (i32 i = 0; i<nseries && i<10; i++) {
        for (i32 k = 0; k < i; k++) {
            i32 most = 0;
            for (i32 at = 0; at < 24; at += 8) {
                i32 d = (i32)(rgb[i%n]>>at & 255) - (i32)(rgb[k%n]>>at & 255);
                most = grmax(most, d<0 ? -d : d);
            }
            r &= most >= 48;
        }
    }
    return r;
}

static void xyprintrgb(Buf *b, u32 rgb)
{
    static u8 const hex[] = "0123456789abcdef";
    print(b, "\"#");
    for (i32 i = 0; i < 24; i += 8) {
        putbyte(b, hex[rgb >> (i+4) & 15]);
        putbyte(b, hex[rgb >> i & 15]);
    }
    print(b, "\"");
}

// What is written of a chart
struct XyChart {
    XyParse *k;
    i32      nbars;    // of its series
    b32      band;     // each value of the x axis has a place of its own
    b32      rises;    //   that go up the side, as those of numbers do
    i32      places;   // how many
    b32      legend;   // the series have names to show
    u32     *rgb;      // their colors, over again past the last
    i32      nrgb;     // 0 for the theme's
    ChartNumFmt num;   // the numbers of the x axis
    i32      fine;     // the decimals that those of a series have at most
};

// The scale of the series' colors.
static void xycolorscale(Buf *b, XyChart *c)
{
    XyParse *k = c->k;
    print(b, "\"scale\":{\"domain\":[");
    for (i32 i = 0; i < k->nseries; i++) {
        print(b, i ? Str(",") : Str(""));
        printjsonstr(b, k->series[i].name);
    }
    for (i32 i = 0; i<k->nseries && c->nrgb; i++) {
        print(b, i ? Str(",") : Str("],\"range\":["));
        xyprintrgb(b, c->rgb[i%c->nrgb]);
    }
    print(b, "]}");
}

// The x axis: a place for each category or number, or a scale of numbers.
static void xyputx(Buf *b, XyChart *c, Str title)
{
    XyParse *k = c->k;
    XyAxis  *a = k->axes + 0;
    print(b, k->lies ? Str("\"y\":{") : Str("\"x\":{"));
    print(b, c->band ? Str("\"field\":\"Category\",\"type\":\"ordinal\",\"title\":") :
                       Str("\"field\":\"x\",\"type\":\"quantitative\",\"title\":"));
    printjsonstr(b, title);
    if (c->band) {
        print(b, ",\"axis\":{\"labelLimit\":300},\"scale\":{\"domain\":[");
        for (i32 i = 0; i < c->places; i++) {
            print(b, i ? Str(",") : Str(""));
            printjsonstr(b, k->cats[c->rises ? c->places-1 - i : i]);
        }
        print(b, "]}}");
        return;
    }
    f64 from = a->range ? a->from : 1;
    f64 to   = a->range ? a->to   : c->places;
    b32 years = !c->num.group;
    if (years || a->range) {
        print(b, years ? Str(",\"format\":\".") : Str(",\"format\":\",."));
        print(b, (i64)c->fine);
        print(b, "~f\"");
    }
    print(b, years        ? Str(",\"axis\":{\"tickMinStep\":1,\"format\":\"d\"}") :
             !c->num.prec ? Str(",\"axis\":{\"tickMinStep\":1}")                   : Str(""));
    print(b, ",\"scale\":{\"padding\":6,\"nice\":false,\"domain\":[");
    printjsonnum(b, from<to ? from : to);
    print(b, ",");
    printjsonnum(b, from<to ? to : from);
    print(b, from<to ? Str("]}}") : Str("],\"reverse\":true}}"));
}

// The y axis. Lines alone needn't have nothing in sight, but bars stand on
// it. A range that was given is made to hold every value.
static void xyputy(Buf *b, XyChart *c, Str title, f64 lo, f64 hi)
{
    XyParse *k    = c->k;
    XyAxis  *a    = k->axes + 1;
    b32      dots = k->lies && c->nbars<k->nseries;  // some may be at the chart's side
    b32      down = a->range && a->from>a->to;
    f64      from = down ? a->to : a->from;
    f64      to   = down ? a->from : a->to;
    b32      nice = !dots && (!a->range || lo<from || hi>to);
    print(b, k->lies ? Str("\"x\":{") : Str("\"y\":{"));
    print(b, "\"field\":\"Value\",\"type\":\"quantitative\",\"title\":");
    printjsonstr(b, title);
    print(b, ",\"scale\":{");
    if (a->range) {
        print(b, "\"domain\":[");
        printjsonnum(b, lo<from ? lo : from);
        print(b, ",");
        printjsonnum(b, hi>to ? hi : to);
        print(b, "]");
    } else {
        print(b, c->nbars ? Str("\"zero\":true") : Str("\"zero\":false"));
    }
    print(b, nice ? Str(",\"nice\":true") : Str(",\"nice\":false"));
    print(b, down ? Str(",\"reverse\":true") : Str(""));
    print(b, dots ? Str(",\"padding\":6}}") : Str("}}"));
}

// Where a series' value i is along the x axis: which place, or what number.
static f64 xyplace(XyChart *c, XySeries *r, i32 i)
{
    XyAxis *a = c->k->axes + 0;
    if (!a->range) {
        return c->band ? i : i+1;
    }
    f64 from = c->band ? 0 : a->from;
    f64 to   = c->band ? c->places-1 : a->to;
    return i && i==r->n-1 ? to : i ? from + (to - from)*i/(r->n - 1) : from;
}

static void xyputseries(Buf *b, XyChart *c, i32 at)
{
    XyParse  *k     = c->k;
    XySeries *r     = k->series + at;
    b32       color = k->nseries > 1;
    print(b, "{\"data\":{\"values\":[");
    b32 more = 0;
    for (i32 i = 0; i < r->n; i++) {
        f64 v = k->values[r->beg+i];
        f64 x = xyplace(c, r, i);
        if (chartisnan(v) && r->bar) {
            continue;
        }
        print(b, more ? Str(",{") : Str("{"));
        more = 1;
        if (c->band) {
            print(b, "\"Category\":");
            printjsonstr(b, k->cats[(i32)x]);
        } else {
            print(b, "\"x\":");
            printjsonnum(b, x);
        }
        print(b, ",\"Value\":");
        if (chartisnan(v)) {  // a line is broken there
            print(b, "null");
        } else {
            printjsonnum(b, v);
        }
        if (c->legend) {
            print(b, ",\"Series\":");
            printjsonstr(b, r->name);
        }
        print(b, "}");
    }
    print(b, "]},\"mark\":{\"type\":");
    print(b, r->bar ? Str("\"bar\"") : Str("\"line\""));
    print(b, !r->bar && r->n<=XY_DOTMAX ? Str(",\"point\":true") : Str(""));
    print(b, k->lies ? Str(",\"orient\":\"horizontal\"") : Str(""));
    if (!color && c->nrgb) {
        print(b, ",\"color\":");
        xyprintrgb(b, c->rgb[0]);
    }
    print(b, "},\"encoding\":{");
    if (color && !c->legend) {
        print(b, "\"color\":{\"legend\":null,\"type\":\"nominal\",\"datum\":");
        printjsonstr(b, r->name);
        print(b, ",");
        xycolorscale(b, c);
        print(b, "}");
    }
    if (r->bar && c->nbars>1) {
        print(b, color && !c->legend ? Str(",") : Str(""));
        print(b, k->lies ? Str("\"yOffset\":{") : Str("\"xOffset\":{"));
        print(b, "\"type\":\"nominal\",\"sort\":null,");
        if (c->legend) {
            print(b, "\"field\":\"Series\"");
        } else {
            print(b, "\"datum\":");
            printjsonstr(b, r->name);
        }
        print(b, "}");
    }
    print(b, "}}");
}

// Gives all series a name, as the chart's code has to tell them apart, if
// only by a number. Those that one of several lacks may be seen, in a legend.
static void xynames(XyParse *k, b32 legend, Str title)
{
    PlotParse q    = k->p;
    i32       none = 0;  // that have no name
    q.names  = chartalloc<Str>(k->p.scratch, XY_SERMAX);
    q.nnames = 0;
    for (i32 i = 0; i < k->nseries; i++) {
        none += !k->series[i].name.len;
    }
    for (i32 i = 0; q.names && i<k->nseries && !k->p.why->set; i++) {
        XySeries *r = k->series + i;
        u8        tmp[32];
        Buf       t = chartstackbuf(tmp, countof(tmp));
        if (!r->name.len && legend && none==1) {
            r->name = title.len ? title : r->bar ? Str("Bars") : Str("Line");
        } else if (!r->name.len) {
            print(&t, legend ? Str("Series ") : Str(""));
            print(&t, (i64)i + 1);
            r->name = finish(&t);
        }
        r->name = plotname(&q, r->name);
    }
    if (!q.names) {
        plotlarge(&k->p);
    }
}

// An XY chart, whose lines follow in x after its first, which ended in rest,
// and whose frontmatter is front; null with why set.
static Diagram *xyparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, Str front,
                        ChartWhy *why)
{
    XyParse    k = {};
    PlotParse *p = &k.p;
    p->perm    = perm;
    p->scratch = &scratch;
    p->x       = x;
    p->why     = why;
    p->line    = x->line;
    p->title   = title.len ? plottext(p, title) : Str{};
    p->names   = chartalloc<Str>(&scratch, DG_BOXMAX);
    k.cats     = chartalloc<Str>(&scratch, DG_BOXMAX);
    k.series   = chartalloc<XySeries>(&scratch, XY_SERMAX);
    k.values   = chartalloc<f64>(&scratch, XY_VALMAX);
    k.items    = chartalloc<Str>(&scratch, XY_VALMAX);
    k.lines    = chartalloc<i32>(&scratch, XY_VALMAX);
    k.text     = chartalloc<u8>(&scratch, x->s.len + 1);
    if (!p->names || !k.cats || !k.series || !k.values || !k.items || !k.lines || !k.text) {
        plotlarge(p);
        return 0;
    }
    k.lies = equalfold(dgconfig(x, front, "chartOrientation"), "horizontal");
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        p->line = x->line;
        if (l.s.len) {
            xyline(&k, l.s);
        }
    }

    u32     rgb[XY_SERMAX] = {};
    XyChart c  = {};
    f64     lo = chartnan();
    f64     hi = chartnan();
    c.k    = &k;
    c.rgb  = rgb;
    c.nrgb = xycolors(dgconfig(x, front, "plotColorPalette"), rgb);
    c.nrgb = c.nrgb && xyapart(rgb, c.nrgb, k.nseries) ? c.nrgb : 0;
    for (i32 i = 0; i < k.nvalues; i++) {
        f64 v = k.values[i];
        lo = chartisnan(lo) || v<lo ? v : lo;
        hi = chartisnan(hi) || v>hi ? v : hi;
    }
    if (chartisnan(lo)) {
        whyset(why, "nothing to draw");
    }
    for (i32 i = 0; i < k.nseries; i++) {
        c.nbars += k.series[i].bar;
        c.legend |= k.series[i].name.len > 0;
        c.places = grmax(c.places, k.series[i].n);
    }

    // A place for each category, those without a name last, or for each of
    // the numbers that bars stand at
    XyAxis *ax   = k.axes + 0;
    XyAxis *ay   = k.axes + 1;
    i32     cats = p->nnames;
    f64     from = ax->range ? ax->from : 1;
    f64     to   = ax->range ? ax->to   : c.places;
    c.band   = cats || c.nbars || (c.places<2 && !ax->range);
    c.rises  = c.band && k.lies && !cats;
    c.places = grmax(c.places, p->nnames);
    c.num    = xynumfmt(from, to, c.places-1);
    for (i32 i = 0; i<k.nseries && ax->range; i++) {
        c.fine = grmax(c.fine, xynumfmt(from, to, k.series[i].n-1).prec);
    }
    if (c.band && c.places>DG_BOXMAX) {
        plotlarge(p);
    }
    for (i32 i = p->nnames; c.band && i<c.places && !why->set; i++) {
        u8  tmp[64];
        Buf t = chartstackbuf(tmp, countof(tmp));
        if (!cats) {
            chartfmtnum(&t, &c.num, i ? from + (to - from)*i/(c.places - 1) : from);
        }
        xycat(&k, finish(&t));
    }
    for (i32 i = 0; c.band && ax->range && i<k.nseries && !why->set; i++) {
        XySeries *r = k.series + i;
        if (r->n>1 && (c.places-1)%(r->n-1)) {
            p->line = r->line;
            plotfail(p, "can't tell which numbers its values are for");
        }
    }

    // One name alone needs no legend if it can be the axis's title
    if (k.nseries==1 && c.legend && (!ay->title.len || equalfold(ay->title, k.series[0].name))) {
        ay->title = k.series[0].name;
        c.legend  = 0;
    }
    Str xtitle = xytitle(&k, ax);
    Str ytitle = xytitle(&k, ay);
    xynames(&k, c.legend, ay->title);
    DgName name = {};
    nameput(&name, p->acctitle.len ? p->acctitle : p->title);
    if (!name.len) {
        nameput(&name, !c.nbars ? Str("Line chart") : c.nbars<k.nseries ? Str("Bar and line chart") :
                       Str("Bar chart"));
        nameput(&name, ytitle.len ? Str(" of ") : Str(""));
        nameput(&name, ytitle);
        nameput(&name, xtitle.len ? Str(" by ") : Str(""));
        nameput(&name, xtitle);
        if (!xtitle.len && !ytitle.len && cats) {
            nameall(&name, ", ", " category: ", " categories: ", p->names, sizeof(*p->names), cats);
        }
    }
    nameput(&name, p->accdescr.len ? Str(". ") : Str(""));
    nameput(&name, p->accdescr);

    iz need = 4000 + 6*(p->title.len + name.len + 2*xtitle.len + 2*ytitle.len);
    iz most = 0;  // of a category's bytes
    iz all  = 0;  // of the bytes of the series' names
    for (i32 i = 0; i<p->nnames && c.band; i++) {
        most  = k.cats[i].len>most ? k.cats[i].len : most;
        need += 6*k.cats[i].len + 3;
    }
    for (i32 i = 0; i < k.nseries; i++) {
        all  += 6*k.series[i].name.len + 20;
        need += k.series[i].n*(6*(most + k.series[i].name.len) + 120);
    }
    need += all + k.nseries*(all + 400);
    u8 *room = why->set ? 0 : chartalloc<u8>(&scratch, need);
    if (!room) {
        plotlarge(p);
        return 0;
    }
    Buf b = chartstackbuf(room, need);
    plothead(p, &b, &name);
    print(&b, ",\"usermeta\":{\"hues\":true},\"width\":\"container\",\"height\":");
    if (k.lies && c.band) {
        print(&b, "{\"step\":");
        print(&b, (i64)(c.nbars>1 ? 12*c.nbars + 8 : 24));
        print(&b, "}");
    } else {
        print(&b, "280");
    }
    print(&b, ",\"encoding\":{");
    xyputx(&b, &c, xtitle);
    print(&b, ",");
    xyputy(&b, &c, ytitle, lo, hi);
    if (c.legend) {
        print(&b, ",\"color\":{\"field\":\"Series\",\"type\":\"nominal\",\"title\":null,"
                  "\"legend\":{\"labelLimit\":300},");
        xycolorscale(&b, &c);
        print(&b, "}");
    }
    print(&b, "},\"layer\":[");
    b32 more = 0;
    for (i32 bar = 1; bar >= 0; bar--) {  // lines are over bars
        for (i32 i = 0; i < k.nseries; i++) {
            if (k.series[i].bar == bar) {
                print(&b, more ? Str(",") : Str(""));
                xyputseries(&b, &c, i);
                more = 1;
            }
        }
    }
    print(&b, "]}");
    assert(b.len <= need);
    return plotdone(p, &b, &name);
}


// Parsing git graphs
//
// A statement does what git's command of that name does, with the branch that
// is the current one. What can mean one thing only is drawn, though Mermaid
// refuses it: a checkout of a branch that was never made, which begins there,
// or of master, when nothing has said yet what the first one is called; the
// name of a branch once more, when that is merged; a merge into a branch
// without commits, or of one that has none of its own; two commits of one id.

enum : i32 {
    GG_COMMITMAX = 1000,
    GG_BRANCHMAX = 200,
    GG_TAGMAX    = 2000,
};
enum : i32 {  // what a statement says of what it makes, as bits
    GGK_ID     = 1,
    GGK_MSG    = 2,
    GGK_TAG    = 4,
    GGK_TYPE   = 8,
    GGK_PARENT = 16,
    GGK_ORDER  = 32,
};

struct GgKey {
    i32 key;    // GGK_*, or 0 if it is none of those
    iz  len;    // with its colon, or 0
};

struct GgText {
    Str s;      // as it is shown, in scratch
    iz  end;
    b32 ok;
};

struct GgSaid {
    Str id;     // null data if it doesn't say
    Str msg;
    Str type;
    Str parent;
    Str order;
    i32 keys;   // GGK_*, those that it says
    i32 ntags;  // the last ones in the parser's
    iz  end;
};

struct GgParse {
    PlotParse p;
    GgCommit *commits;
    GgSaid   *said;       // of each
    i32       ncommits;
    GgBranch *branches;
    i32      *heads;      // each one's last commit, or where it begins, or -1
    i32       nbranches;
    Str      *tags;
    i32       ntags;
    i32       nrows;
    i32       cur;        // the current branch
    b32       called;     // a statement or a setting says what the first one is
    b32       used;       //   called, or a statement does
    b32       ordered;    // a branch has a place it was given
    i32       doubt;      // the line of a checkout that may be the first one's
    Str       what;       //   and the name in it
};

// The key that s begins with, a word and a colon. That may be missing before a
// quote, or be an equals sign.
static GgKey ggkey(Str s)
{
    static struct { Str name; i32 key; } const keys[] = {
        {"id",  GGK_ID},  {"msg",  GGK_MSG}, {"message", GGK_MSG},  {"-m",     GGK_MSG},
        {"tag", GGK_TAG}, {"tags", GGK_TAG}, {"type",    GGK_TYPE}, {"parent", GGK_PARENT},
        {"order", GGK_ORDER},
    };
    GgKey r = {};
    iz    n = 0;
    for (; n<s.len && (letter(s[n]) || s[n]=='-'); n++) {}
    if (!n || n>7) {
        return r;
    }
    Str t     = trimleft(cuthead(s, n));
    b32 colon = startswith(t, ":");
    Str next  = startswith(t, "=") ? trimleft(cuthead(t, 1)) : t;
    b32 quote = next.len && cpin("\"'", next[0]);
    for (i32 k = 0; k<countof(keys) && (colon || quote); k++) {
        r.key = equalfold(keys[k].name, takehead(s, n)) ? keys[k].key : r.key;
    }
    r.len = colon ? t.data+1 - s.data : r.key ? next.data - s.data : 0;
    return r;
}

// Whether a statement ends at i: with the line, a ; or a comment.
static b32 ggends(Str s, iz i)
{
    return i==s.len || s[i]==';' || startswith(cuthead(s, i), "%%");
}

// The text at i. In quotes a backslash may be before another; without, it goes
// on to the next key or text in quotes, or if word to a blank, but for a comma
// before that. Not ok if there is none, or a quote without another, but for
// one inside a word.
static GgText ggtext(GgParse *k, Str s, iz i, b32 word)
{
    GgText r = {};
    for (; i<s.len && whitespace(s[i]); i++) {}
    iz  beg    = i;
    b32 quoted = i<s.len && (s[i]=='"' || s[i]=='\'');
    Str text   = {};
    b32 odd    = 0;
    if (quoted) {
        for (i++; i<s.len && s[i]!=s[beg]; i++) {
            i += s[i]=='\\';
        }
        if (i >= s.len) {
            return r;
        }
        Str t = span(s.data+beg+1, s.data+i);
        u8 *d = chartalloc<u8>(k->p.scratch, t.len);
        iz  n = 0;
        if (!d) {
            plotlarge(&k->p);
            return r;
        }
        for (iz j = 0; j < t.len; j++) {
            j += t[j]=='\\' && j+1<t.len && cpin("\"'\\", t[j+1]);
            d[n++] = t[j];
        }
        text = {d, n};
        i++;
    } else {
        for (; i<s.len; i++) {
            b32 ends = ggends(s, i) && !(s[i]==';' && dgentityends(takehead(s, i+1)));
            b32 part = i>beg && s[i-1]==',';
            b32 next = (part || (!word && (i==beg || whitespace(s[i-1])))) &&
                       (cpin("\"'", s[i]) || ggkey(cuthead(s, i)).key);
            if (ends || next || (word && whitespace(s[i]))) {
                break;
            }
            odd |= s[i]=='"' || (s[i]=='\'' && !(dgletter(s, i-1) && dgletter(s, i+1)));
        }
        text = trimright(span(s.data+beg, s.data+i));
        text = cuttail(text, endswith(text, ","));
    }
    r.s   = dgtext(k->p.scratch, text, DGT_FOLDED);
    r.end = i;
    r.ok  = r.s.data && (quoted || r.s.len) && !odd;
    if (!r.s.data) {
        plotlarge(&k->p);
    }
    return r;
}

// All that a statement says from i on, of those in keys. A text without a key
// is what plain has. It is in quotes, but for the first if that is an id.
static GgSaid ggsaid(GgParse *k, Str s, iz i, i32 keys, i32 plain)
{
    GgSaid r = {};
    for (;;) {
        for (; i<s.len && (whitespace(s[i]) || s[i]==','); i++) {}
        r.end = i;
        if (ggends(s, i)) {
            return r;
        }
        Str    rest = cuthead(s, i);
        GgKey  f    = ggkey(rest);
        i32    key  = f.len ? f.key : plain;
        b32    bare = key==GGK_ID && !r.keys && s[i]!='-';
        b32    bad  = !(key&keys) || (key&r.keys && key!=GGK_TAG) ||
                      (!f.len && !cpin("\"'", s[i]) && !bare);
        GgText t    = bad ? GgText{} : ggtext(k, s, i + f.len, key&(GGK_TYPE | GGK_ORDER));
        if (!t.ok) {
            plotfail(&k->p, "can't read ", rest);
            return r;
        }
        r.keys |= key;
        i       = t.end;
        switch (key) {
        case GGK_ID:     r.id     = t.s; break;
        case GGK_MSG:    r.msg    = t.s; break;
        case GGK_TYPE:   r.type   = t.s; break;
        case GGK_PARENT: r.parent = t.s; break;
        case GGK_ORDER:  r.order  = t.s; break;
        case GGK_TAG:
            if (t.s.len && k->ntags==GG_TAGMAX) {
                plotlarge(&k->p);
                return r;
            } else if (t.s.len) {
                k->tags[k->ntags++] = t.s;
                r.ntags++;
            }
            break;
        }
    }
}

// The branch called that, the last one if there were more, or with case aside
// that of the only such name; else -1.
static i32 ggfind(GgParse *k, Str name, b32 fold)
{
    i32 r = -1;
    i32 n = 0;
    for (i32 i = k->nbranches-1; i >= 0; i--) {
        if (k->branches[i].name == name) {
            return i;
        } else if (fold && equalfold(k->branches[i].name, name)) {
            n += r<0 || k->branches[i].name!=k->branches[r].name;
            r  = r<0 ? i : r;
        }
    }
    return n==1 ? r : -1;
}

static b32 ggtrunk(Str name)  // what a first branch is called, mostly
{
    return name=="main" || name=="master" || name=="trunk";
}

// The branch that a statement means, which may say what the first one is
// called; or -1.
static i32 ggbranchof(GgParse *k, Str name)
{
    i32 r = ggfind(k, name, 1);
    if (r<0 && !k->called && ggtrunk(name)) {
        k->branches[0].name = name;
        r = 0;
    }
    k->called |= !r;
    k->used   |= !r;
    return r;
}

// Makes a branch the current one: a new one, unless there is one of that name
// that is no different, which may be given a place then.
static void ggbranch(GgParse *k, Str name, GgSaid *said)
{
    b32   place = said->order.len > 0;
    Float order = place ? chartdecimal(said->order, 1) : Float{0, 1};
    i32   old   = ggfind(k, name, 0);
    if (!old && !k->called && k->heads[0]<0 && k->cur) {
        old = -1;  // that was a guess
    }
    i32 merge = old<0 ? -1 : k->branches[old].merge;
    if (!order.ok || !chartfinite(order.val)) {
        plotfail(&k->p, "can't read order: ", said->order);
    } else if (old>=0 && k->heads[old]==k->heads[k->cur]) {
        GgBranch *b = k->branches + old;
        b->order    = place ? order.val : b->order;
        k->ordered |= place;
        k->called  |= !old;
        k->used    |= !old;
        k->cur      = old;
    } else if (old>=0 && (merge<0 || k->commits[merge].other!=k->heads[old])) {
        plotfail(&k->p, "there is a branch ", name, " already");
    } else if (k->nbranches == GG_BRANCHMAX) {
        plotlarge(&k->p);
    } else {
        i32       i = k->nbranches++;
        GgBranch *b = k->branches + i;
        b->name     = name;
        b->row      = k->nrows++;
        b->base     = k->heads[k->cur];
        b->from     = k->cur;
        b->first    = b->last = b->merge = -1;
        b->order    = order.val;
        k->heads[i] = b->base;
        k->ordered |= place;
        k->cur      = i;
    }
}

// How long the hash is that an id begins with or is, or 0. One that has no
// letter, or no digit, may be a number or a word: it counts only if any.
static iz gghash(Str s, b32 any = 0)
{
    iz  n      = 0;
    b32 alpha  = 0;
    b32 number = 0;
    for (; n<s.len && (digit(s[n]) || (s[n]>='a' && s[n]<='f')); n++) {
        alpha  |= !digit(s[n]);
        number |= digit(s[n]);
    }
    b32 ends = n==s.len || whitespace(s[n]) || s[n]==':';
    return ends && (any || (alpha && number)) ? n : 0;
}

// Whether a name is that of the hash which an id begins with or is, or how it
// begins.
static b32 gghashof(Str id, Str name)
{
    b32 is = startswith(id, name) && gghash(name, 1)==name.len;
    return is && ((name.len>3 && gghash(id)) || (name.len>6 && gghash(id, 1)==name.len));
}

// Makes a branch that is there the current one, or begins it if none was made.
static void ggcheckout(GgParse *k, Str name)
{
    i32 i = ggbranchof(k, name);
    if (i >= 0) {
        k->cur = i;
        return;
    }
    b32 commit = 0;
    for (i32 n = 0; n < k->ncommits; n++) {
        Str id = k->said[n].id;
        commit |= id==name || (k->commits[n].kind!=GGC_PICK && gghashof(id, name));
    }
    for (i32 n = 0; n < k->ntags; n++) {
        commit |= k->tags[n] == name;
    }
    b32 odd = ggtrunk(name) || name=="HEAD" || cut(name, '~').ok || cut(name, '^').ok;
    if (commit) {
        plotfail(&k->p, "", name, " is a commit, not a branch");
    } else if (odd) {
        plotfail(&k->p, "no branch is called ", name);
    } else {
        // It may be what the first one is called, if nothing says that
        if (k->cur && !k->doubt) {
            k->doubt = k->p.line;
            k->what  = name;
        }
        GgSaid none = {};
        ggbranch(k, name, &none);
    }
}

// Adds a commit to the current branch, which said tells of.
static void ggcommit(GgParse *k, GgCommit c, GgSaid *said)
{
    if (k->ncommits == GG_COMMITMAX) {
        plotlarge(&k->p);
        return;
    }
    i32       i = k->ncommits++;
    GgBranch *b = k->branches + k->cur;
    c.branch = k->cur;
    c.row    = k->nrows++;
    c.parent = k->heads[k->cur];
    c.tag    = k->ntags - said->ntags;
    c.ntags  = said->ntags;
    c.label  = said->msg;
    if (c.kind != GGC_PICK) {
        iz hash = gghash(said->id);
        c.id = said->id;
        if (hash>=7 && hash<=40 && hash<said->id.len && !said->msg.len) {
            Str text = cuthead(said->id, hash);  // as git log --oneline has it
            text    = trimleft(cuthead(text, startswith(text, ":")));
            text    = trimleft(cuthead(text, 2*(startswith(text, "- ") || startswith(text, ": "))));
            c.label = text;
            c.id    = takehead(said->id, hash);
        }
    }
    b->first         = b->first<0 ? i : b->first;
    b->last          = i;
    k->heads[k->cur] = i;
    k->commits[i]    = c;
    k->said[i]       = *said;
}

static void ggmerge(GgParse *k, Str name, GgCommit c, GgSaid *said)
{
    i32 i = ggbranchof(k, name);
    if (i < 0) {
        plotfail(&k->p, "no branch is called ", name);
    } else if (i == k->cur) {
        plotfail(&k->p, "can't merge ", name, " into itself");
    } else if (k->heads[i] < 0) {
        plotfail(&k->p, "", name, " has no commits yet");
    } else {
        c.kind   = GGC_MERGE;
        c.other  = k->heads[i];
        c.merged = i;
        k->branches[i].merge = k->ncommits;
        ggcommit(k, c, said);
    }
}

// Whether a name means a commit: it is its id (4), its message (3), a tag (2),
// or its hash or how that begins (1).
static i32 ggmeans(GgParse *k, i32 commit, Str name)
{
    GgCommit *c   = k->commits + commit;
    Str       id  = c->kind==GGC_PICK ? Str{} : k->said[commit].id;
    b32       tag = 0;
    for (i32 t = 0; t < c->ntags; t++) {
        tag |= k->tags[c->tag + t] == name;
    }
    return id==name ? 4 : c->label==name ? 3 : tag ? 2 : gghashof(id, name);
}

// The commit that a name means, by the best of these; the last one if there
// are more, but one of another branch than the current if there is that.
// Else -1.
static i32 ggsource(GgParse *k, Str name)
{
    i32 r    = -1;
    i32 best = 2;
    for (i32 i = 0; i < k->ncommits; i++) {
        i32 by = 2*ggmeans(k, i, name) + (k->commits[i].branch != k->cur);
        if (by >= best) {
            best = by;
            r    = i;
        }
    }
    return r;
}

static void ggpick(GgParse *k, GgCommit c, GgSaid *said)
{
    i32 i = ggsource(k, said->id);
    if (i < 0) {
        plotfail(&k->p, "no commit is called ", said->id);
        return;
    }
    GgCommit *from = k->commits + i;
    i32       up[] = {from->parent, from->other};
    b32       its  = !said->parent.len;
    for (i32 n = 0; n < 1+(from->kind==GGC_MERGE); n++) {
        its |= up[n]>=0 && (k->said[up[n]].id==said->parent || ggmeans(k, up[n], said->parent));
    }
    if (!its) {
        plotfail(&k->p, "", said->parent, " isn't a parent of what is picked");
        return;
    }
    c.kind  = GGC_PICK;
    c.other = i;
    ggcommit(k, c, said);
}

// Does what the statement says that line s begins with, and returns what
// follows it there.
static Str ggstatement(GgParse *k, Str s)
{
    enum : i32 { COMMIT = 1, BRANCH, CHECKOUT, MERGE, PICK };
    static struct { Str name; i32 kind; } const words[] = {
        {"commit", COMMIT},   {"branch", BRANCH}, {"checkout",    CHECKOUT},
        {"switch", CHECKOUT}, {"merge",  MERGE},  {"cherry-pick", PICK},
    };
    static Str const types[] = {"NORMAL", "REVERSE", "HIGHLIGHT"};  // GGL_*
    PlotParse *p    = &k->p;
    iz         i    = 0;
    i32        kind = 0;
    for (; i<s.len && (letter(s[i]) || s[i]=='-'); i++) {}
    for (i32 n = 0; n < countof(words); n++) {
        kind = equalfold(words[n].name, takehead(s, i)) ? words[n].kind : kind;
    }
    if (!kind && plotsaid(p, s)) {
        return {};
    }
    b32 ok = kind && (ggends(s, i) || whitespace(s[i]) || cpin("\"'", s[i]));

    // checkout -b makes a branch, and what is drawn is a merge without --no-ff
    Str rest = trimleft(cuthead(s, i));
    iz  dash = 0;
    for (; startswith(rest, "-") && dash<rest.len && !whitespace(rest[dash]); dash++) {}
    Str flag = takehead(rest, dash);
    if ((kind==CHECKOUT && (flag=="-b" || flag=="-c")) || (kind==MERGE && flag=="--no-ff")) {
        kind = kind==CHECKOUT ? (i32)BRANCH : kind;
        i    = flag.data + flag.len - s.data;
        rest = trimleft(cuthead(s, i));
    }
    GgText name = {};
    if (ok && (kind==BRANCH || kind==CHECKOUT || kind==MERGE)) {
        name = startswith(rest, "-") ? name : ggtext(k, s, i, 1);
        i    = name.end;
        ok   = name.s.len > 0;
    }
    if (!ok) {
        plotfail(p, "can't read ", s);
        return {};
    }

    // branch X from Y, or as git has it X Y, begins where that is
    rest = trimleft(cuthead(s, i));
    if (kind==BRANCH && !ggends(rest, 0) && rest[0]!=',' && !ggkey(rest).len) {
        b32    from = equalfold(dgword(rest), "from");
        GgText base = ggtext(k, s, rest.data-s.data + 4*from, 1);
        i32    cur  = base.s.len ? ggbranchof(k, base.s) : -1;
        if (cur < 0) {
            b32 none = from && base.s.len;
            plotfail(p, none ? Str("no branch is called ") : Str("can't read "), none ? base.s : s);
            return {};
        }
        k->cur = cur;
        i      = base.end;
    }

    i32       all  = GGK_ID | GGK_MSG | GGK_TAG | GGK_TYPE;
    i32       keys = kind==BRANCH   ? (i32)GGK_ORDER :
                     kind==CHECKOUT ? 0 :
                     kind==PICK     ? GGK_ID | GGK_MSG | GGK_TAG | GGK_PARENT : all;
    GgSaid   said = ggsaid(k, s, i, keys, kind==PICK ? GGK_ID : GGK_MSG);
    GgCommit c    = {};
    c.other  = -1;
    c.merged = -1;
    for (i32 n = 1; n < countof(types); n++) {
        c.type = equalfold(types[n], said.type) ? n : c.type;
    }
    if (said.type.len && !c.type && !equalfold(types[0], said.type)) {
        plotfail(p, "can't read type: ", said.type);
    } else if (kind==PICK && !said.id.len) {
        plotfail(p, "can't read ", s);
    }
    if (p->why->set) {
        return {};
    }
    switch (kind) {
    case COMMIT:   ggcommit(k, c, &said);        break;
    case BRANCH:   ggbranch(k, name.s, &said);   break;
    case CHECKOUT: ggcheckout(k, name.s);        break;
    case MERGE:    ggmerge(k, name.s, c, &said); break;
    case PICK:     ggpick(k, c, &said);          break;
    }
    return cuthead(s, said.end);
}

// When each branch is over, and its color, never that of what it begins on:
// the next one that none has that is still there, or if there is no such,
// none that has more commits to come.
static void gglives(GgParse *k)
{
    for (i32 i = 0; i < k->ncommits; i++) {
        GgCommit *c = k->commits + i;
        k->branches[c->branch].end = c->row;
        if (c->merged >= 0) {
            k->branches[c->merged].end = c->row;
        }
    }
    i32 next = 0;
    for (i32 i = 0; i < k->nbranches; i++) {
        GgBranch *b = k->branches + i;
        b->over = b->merge > b->last;
        b->end  = grmax(b->end, b->row);
        for (i32 n = i+1; n < k->nbranches; n++) {
            b->end = k->branches[n].from==i ? grmax(b->end, k->branches[n].row) : b->end;
        }
        i32 on   = b->base>=0 ? k->commits[b->base].branch : -1;
        b32 free = 0;
        for (i32 all = 0; !free; all++) {
            for (i32 n = 0; n<10 && !free; n++) {
                b->color = (next + n)%10;
                free     = 1;
                for (i32 o = 0; o < i; o++) {
                    GgBranch *a    = k->branches + o;
                    b32       gone = all==2 || (a->end<b->row && (a->over || all));
                    free &= a->color!=b->color || (o!=on && gone);
                }
            }
        }
        next = (b->color + 1)%10;
    }
}

// The text so far, kept, and none after that.
static Str ggkeep(GgParse *k, Buf *b)
{
    Str s = plotcopy(&k->p, k->p.perm, finish(b));
    b->len = 0;
    return s;
}

static void ggname(Buf *b, Str s)  // on one line, cut if it is long
{
    DgName r = {};
    nameput(&r, s);
    print(b, {r.buf, r.len});
}

static void ggsay(Buf *b, Str key, Str s)  // a line of a readout
{
    print(b, b->len ? Str("\n") : Str(""));
    print(b, key);
    print(b, ": ");
    ggname(b, s);
}

static Str ggcalled(GgParse *k, i32 i)  // what a commit is, or empty
{
    GgCommit *c = k->commits + i;
    GgSaid   *s = k->said + i;
    return s->id.len ? s->id : s->msg.len ? s->msg : c->ntags ? k->tags[c->tag] : Str{};
}

static i32 ggowns(GgParse *k, i32 branch)  // how many commits it has
{
    i32 r = 0;
    for (i32 i = 0; i < k->ncommits; i++) {
        r += k->commits[i].branch == branch;
    }
    return r;
}

static void gglist(DgName *r, Str s)  // one more of some names
{
    nameput(r, r->len ? Str(", ") : Str(""));
    nameput(r, s);
}

// The branches that one was merged into, each once.
static DgName gginto(GgParse *k, i32 branch)
{
    DgName r = {};
    for (i32 i = 0; i < k->ncommits; i++) {
        GgCommit *c     = k->commits + i;
        b32       fresh = c->merged == branch;
        for (i32 o = 0; o<i && fresh; o++) {
            fresh = k->commits[o].merged!=branch || k->commits[o].branch!=c->branch;
        }
        if (fresh) {
            gglist(&r, k->branches[c->branch].name);
        }
    }
    return r;
}

// The readout of a commit, and what stands for it: a pick's id, and what a log
// has for a pick and for a merge that says nothing itself.
static void ggcommittexts(GgParse *k, Buf *b, i32 i)
{
    static Str const types[] = {"normal", "reverse", "highlight"};  // GGL_*
    GgCommit *c   = k->commits + i;
    GgSaid   *s   = k->said + i;
    GgBranch *on  = k->branches + c->branch;
    Str       msg = s->msg;
    if (c->kind == GGC_MERGE) {
        ggsay(b, "Merge", k->branches[c->merged].name);
        print(b, " into ");
        ggname(b, on->name);
    } else if (c->kind == GGC_PICK) {
        GgCommit *o = k->commits + c->other;
        msg   = msg.len ? msg : k->said[c->other].msg;
        c->id = o->id.len ? o->id : ggcalled(k, c->other);
        ggsay(b, "Cherry-pick", ggcalled(k, c->other));
        ggsay(b, "From", k->branches[o->branch].name);
    }
    if (c->kind!=GGC_PICK && (s->id.len || (c->kind!=GGC_MERGE && !msg.len))) {
        ggsay(b, "Commit", s->id.len ? s->id : Str("no id"));
    }
    if (msg.len && !(c->kind==GGC_PICK && c->id==msg)) {
        ggsay(b, "Message", msg);
    }
    if (c->kind != GGC_MERGE) {
        ggsay(b, "Branch", on->name);
    }
    if (c->ntags) {
        DgName tags = {};
        for (i32 t = 0; t < c->ntags; t++) {
            gglist(&tags, k->tags[c->tag + t]);
        }
        ggsay(b, c->ntags>1 ? Str("Tags") : Str("Tag"), {tags.buf, tags.len});
    }
    if (c->type) {
        ggsay(b, "Type", types[c->type]);
    }
    if (s->parent.len) {
        ggsay(b, "Parent", s->parent);
    }
    c->tip = ggkeep(k, b);

    iz hash = gghash(c->id);
    if (hash>=12 && hash==c->id.len) {
        print(b, takehead(c->id, 7));
        print(b, "\xe2\x80\xa6");
        c->id = ggkeep(k, b);
    } else if (c->kind==GGC_PICK && c->id.len>DG_NAMEMAX) {
        ggname(b, c->id);  // it is its source's, that has all of it
        c->id = ggkeep(k, b);
    }
    if (c->kind==GGC_PICK || (c->kind==GGC_MERGE && !c->id.len && !c->label.len)) {
        print(b, c->kind==GGC_PICK ? Str("cherry-pick ") : Str("merge "));
        ggname(b, c->kind==GGC_PICK ? c->id : k->branches[c->merged].name);
        c->says = ggkeep(k, b);
    }
}

static void ggbranchtexts(GgParse *k, Buf *b, i32 i)
{
    GgBranch *a    = k->branches + i;
    DgName    into = gginto(k, i);
    ggsay(b, "Branch", a->name);
    if (a->base >= 0) {
        Str at = ggcalled(k, a->base);
        Str on = k->branches[k->commits[a->base].branch].name;
        ggsay(b, "From", at.len ? at : on);
        if (at.len) {
            print(b, " on ");
            ggname(b, on);
        }
    }
    print(b, "\nCommits: ");
    print(b, (i64)ggowns(k, i));
    if (into.len) {
        ggsay(b, "Merged into", {into.buf, into.len});
    }
    a->tip = ggkeep(k, b);
}

// The accessible name: the title, else each branch, where it comes from, how
// many commits it has and what it was merged into, as many as there is room
// for.
static Str ggaxname(GgParse *k)
{
    enum : iz { MORE = 16 };  // for: and 199 more
    PlotParse *p = &k->p;
    DgName     r = {};
    nameput(&r, p->acctitle.len ? p->acctitle : p->title);
    b32 list = !r.len;
    if (list) {
        namecount(&r, "Git graph, ", k->nbranches, " branch: ", " branches: ");
    }
    for (i32 i = 0; i<k->nbranches && list; i++) {
        GgBranch *b    = k->branches + i;
        DgName    into = gginto(k, i);
        DgName    t    = {};
        nameput(&t, b->name);
        if (b->base >= 0) {
            nameput(&t, " from ");
            nameput(&t, k->branches[k->commits[b->base].branch].name);
        }
        namecount(&t, ", ", ggowns(k, i), " commit", " commits");
        nameput(&t, into.len ? Str(", merged into ") : Str(""));
        nameput(&t, {into.buf, into.len});
        nameput(&r, i ? Str("; ") : Str(""));
        if (i && r.len+t.len+(i+1<k->nbranches ? (iz)MORE : 0)>DG_NAMEMAX) {
            namecount(&r, "and ", k->nbranches - i, " more", " more");
            break;
        }
        nameput(&r, {t.buf, t.len});
    }
    return namekeep(p->perm, &r, p->accdescr);
}

// Takes the first branch out if it has no commits and nothing speaks of it.
static void ggunused(GgParse *k)
{
    if (k->used || k->branches[0].last>=0) {
        return;
    }
    k->branches++;
    k->nbranches--;
    for (i32 i = 0; i < k->nbranches; i++) {
        k->branches[i].from--;
        k->branches[i].row--;
    }
    for (i32 i = 0; i < k->ncommits; i++) {
        GgCommit *c = k->commits + i;
        c->branch--;
        c->row--;
        c->merged -= c->merged >= 0;
    }
}

// All that was read, in perm, or null with why set.
static Diagram *ggresult(GgParse *k)
{
    PlotParse *p = &k->p;
    Diagram   *d = chartalloc<Diagram>(p->perm, 1);
    GitGraph  *r = chartalloc<GitGraph>(p->perm, 1);
    if (!d || !r) {
        plotlarge(p);
        return 0;
    }
    for (i32 i = 0; i < k->nbranches; i++) {
        GgBranch *b = k->branches + i;
        b->name     = plotcopy(p, p->perm, b->name);
        d->textlen += b->name.len;
    }
    for (i32 i = 0; i < k->ncommits; i++) {
        GgCommit *c = k->commits + i;
        c->id       = plotcopy(p, p->perm, c->id);
        c->label    = plotcopy(p, p->perm, c->label);
        d->textlen += c->id.len + c->label.len + c->says.len;
    }
    for (i32 i = 0; i < k->ntags; i++) {
        k->tags[i]  = plotcopy(p, p->perm, k->tags[i]);
        d->textlen += k->tags[i].len;
    }
    r->commits   = dgkeep(p->perm, k->commits, k->ncommits);
    r->ncommits  = k->ncommits;
    r->branches  = dgkeep(p->perm, k->branches, k->nbranches);
    r->nbranches = k->nbranches;
    r->tags      = dgkeep(p->perm, k->tags, k->ntags);
    r->ntags     = k->ntags;
    d->git       = r;
    d->title     = dgcopy(p->perm, p->title);
    d->name      = ggaxname(k);
    d->textlen  += d->title.len;
    if (!r->commits || !r->branches || !r->tags || !d->title.data || !d->name.data) {
        plotlarge(p);
    }
    return p->why->set ? 0 : d;
}

// A git graph, whose lines follow in x after its first, which ended in rest,
// and whose frontmatter is front; null with why set.
static Diagram *ggparse(Arena *perm, Arena scratch, DgScan *x, Str rest, Str title, Str front,
                        ChartWhy *why)
{
    enum : iz { ROOM = 4096 };  // any text here takes less
    GgParse    k = {};
    PlotParse *p = &k.p;
    p->perm    = perm;
    p->scratch = &scratch;
    p->x       = x;
    p->why     = why;
    p->line    = x->line;
    p->title   = title.len ? plottext(p, title) : Str{};
    k.commits  = chartalloc<GgCommit>(&scratch, GG_COMMITMAX);
    k.said     = chartalloc<GgSaid>(&scratch, GG_COMMITMAX);
    k.branches = chartalloc<GgBranch>(&scratch, GG_BRANCHMAX);
    k.heads    = chartalloc<i32>(&scratch, GG_BRANCHMAX);
    k.tags     = chartalloc<Str>(&scratch, GG_TAGMAX);
    u8 *room   = chartalloc<u8>(&scratch, ROOM);
    if (!k.commits || !k.said || !k.branches || !k.heads || !k.tags || !room) {
        plotlarge(p);
        return 0;
    }

    // The first branch is there from the start
    Str       called = dgconfig(x, front, "mainBranchName");
    Float     order  = chartdecimal(dgconfig(x, front, "mainBranchOrder"), 1);
    GgBranch *main   = k.branches;
    called       = called.len ? plottext(p, called) : Str{};
    main->name   = called.len ? called : Str("main");
    main->base   = main->from = main->first = main->last = main->merge = -1;
    main->order  = order.ok && chartfinite(order.val) ? order.val : 0;
    k.heads[0]   = -1;
    k.nbranches  = 1;
    k.nrows      = 1;
    k.called     = called.len > 0;
    k.ordered    = main->order != 0;

    rest = trimleft(cuthead(rest, startswith(rest, ":")));
    i32 dir = dgdirection(dgword(rest));
    if (dir != GD_SAME) {
        rest = trimleft(cuthead(rest, dgword(rest).len));
        rest = trimleft(cuthead(rest, startswith(rest, ":")));
    }
    if (dir == GD_RL) {
        plotfail(p, "can't draw a git graph from right to left");
    }
    for (DgLine l = {rest, 1}; l.ok && !why->set; l = dgline(x)) {
        p->line = x->line;
        if (equalfold(l.s, "options") && k.nrows==1) {  // Mermaid 8's settings, up to an end
            for (; l.ok && !equalfold(l.s, "end"); l = dgline(x)) {}
            if (!l.ok) {
                plotfail(p, "no end for its options");
            }
            continue;
        }
        for (Str s = l.s; s.len && !why->set && !startswith(s, "%%");) {
            s = startswith(s, ";") ? trimleft(cuthead(s, 1)) : ggstatement(&k, s);
        }
    }
    if (k.doubt && !k.called) {
        p->line = k.doubt;
        plotfail(p, "no branch is called ", k.what);
    } else if (!k.ncommits) {
        whyset(why, "nothing to draw");
    }
    if (why->set) {
        return 0;
    }

    ggunused(&k);
    gglives(&k);
    Buf b = chartstackbuf(room, ROOM);
    for (i32 i = 0; i < k.ncommits; i++) {
        ggcommittexts(&k, &b, i);
    }
    for (i32 i = 0; i < k.nbranches; i++) {
        ggbranchtexts(&k, &b, i);
    }
    Diagram *d = ggresult(&k);
    if (d) {
        GitGraph *g = d->git;
        g->dir      = dir==GD_SAME ? (i32)GD_LR : dir;
        g->parallel = equalfold(dgconfig(x, front, "parallelCommits"), "true");
        g->apart    = k.ordered || g->parallel;
        g->names    = !equalfold(dgconfig(x, front, "showBranches"), "false");
        g->labels   = !equalfold(dgconfig(x, front, "showCommitLabel"), "false");
    }
    return d;
}


// Parsing any diagram

// Why a diagram isn't drawn, by its first word, which names its kind.
static void dgotherkind(ChartWhy *why, Str word)
{
    static Str const kinds[] = {
        "journey", "timeline", "quadrantChart", "requirementDiagram", "requirement", "C4Context",
        "C4Container", "C4Component", "C4Dynamic", "C4Deployment",
        "block", "block-beta", "packet", "packet-beta", "architecture",
        "architecture-beta", "kanban", "radar", "radar-beta", "treemap",
        "treemap-beta", "treeView-beta", "venn-beta", "ishikawa",
        "ishikawa-beta", "wardley-beta", "eventmodeling", "zenuml", "info",
    };
    for (i32 i = 0; i < countof(kinds); i++) {
        if (equalfold(kinds[i], word)) {
            whyset(why, kinds[i], " isn't drawn here");
            return;
        }
    }
    whyset(why, "no kind of diagram is called ", word);
}

// Mermaid source as a diagram, with all it refers to in perm; else null,
// with why it isn't drawn here in *why, perm then as it was but for that.
static Diagram *diagramparse(Arena *perm, Arena scratch, Str src, Str *why)
{
    static struct { Str name; i32 kind; } const boxes[] = {
        {"graph",        BXK_FLOW},  {"flowchart",       BXK_FLOW}, {"flowchart-elk",   BXK_FLOW},
        {"stateDiagram", BXK_STATE}, {"stateDiagram-v2", BXK_STATE},
        {"classDiagram", BXK_CLASS}, {"classDiagram-v2", BXK_CLASS}, {"erDiagram",       BXK_ER},
    };
    byte    *save = perm->beg;
    ChartWhy w    = {};
    Diagram *r    = 0;
    DgScan   x    = {};
    u8      *p    = 0;
    if (src.len <= DG_SRCMAX) {
        x.s.len = chartfixutf8(0, src);
        p       = chartalloc<u8>(&scratch, 2*x.s.len);
    }
    if (!p) {
        whyset(&w, "too large to draw");
    } else {
        x.s.data = p;
        chartfixutf8(p, src);
        dgblanks(x.s);
        x.i = 3*startswith(x.s, "\xef\xbb\xbf");
        Buf    room  = chartstackbuf(p+x.s.len, x.s.len);
        Str    title = dgfrontmatter(&x, &room);
        Str    front = takehead(x.s, x.i);
        DgLine l     = dgline(&x);
        Str    word  = dgword(l.s);
        Str    rest  = trimleft(cuthead(l.s, word.len));
        i32    kind  = 0;
        for (i32 k = 0; k < countof(boxes); k++) {
            kind = equalfold(word, boxes[k].name) ? boxes[k].kind : kind;
        }
        if (!l.ok) {
            whyset(&w, "nothing to draw");
        } else if (equalfold(word, "sequenceDiagram")) {
            r = seqparse(perm, scratch, &x, rest, title, &w);
        } else if (equalfold(word, "pie")) {
            r = pieparse(perm, scratch, &x, rest, title, &w);
        } else if (equalfold(word, "gantt")) {
            r = ganttparse(perm, scratch, &x, rest, title, &w);
        } else if (equalfold(word, "mindmap")) {
            r = mindparse(perm, scratch, &x, rest, title, &w);
        } else if (equalfold(word, "sankey") || equalfold(word, "sankey-beta")) {
            r = sankeyparse(perm, scratch, &x, rest, title, front, &w);
        } else if (equalfold(word, "xychart") || equalfold(word, "xychart-beta")) {
            r = xyparse(perm, scratch, &x, rest, title, front, &w);
        } else if (equalfold(word, "gitGraph")) {
            r = ggparse(perm, scratch, &x, rest, title, front, &w);
        } else if (kind) {
            r = flowparse(perm, scratch, &x, rest, title, kind, 0, &w);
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

enum : iz { DGF_ROOM = DGF_N*(128*sizeof(f32) + alignof(f32)) };  // that dgfont takes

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

// The widest piece of s between places so good or better, of those no
// wider than most.
static f32 dgwidest(DgFont *f, i32 font, Str s, f32 most, i32 good)
{
    f32 r = 0;
    f32 w = 0;
    for (iz i = 0; i < s.len;) {
        if (s[i]==' ' || s[i]=='\n') {
            i++;
            continue;
        }
        w += dgadvance(f, font, s, &i);
        if (i==s.len || s[i]=='\n' || breakplace(s, i)>=good) {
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
    i32   good = 0;
    for (iz i = r.end; i>0 && r.end<s.len && good<3; utf8prev(s, i, &i)) {
        i32 place = breakplace(s, i);
        if (place > good) {
            good     = place;
            well.end = i;
            well.w   = dgwidth(f, font, takehead(s, i));
        }
    }
    f32 rest = 0;
    for (iz i = well.end; i<s.len && rest<=max && (i==well.end || breakplace(s, i)<good);) {
        rest += dgadvance(f, font, s, &i);
    }
    return good==3 || (good && (well.w>=r.w/2 || rest<=max)) ? well : r;
}

static Str dgnextline(Str s, DgCut k)  // what follows its first line
{
    return cuthead(s, k.end + (k.end<s.len && s[k.end]==' '));
}

static i32 dgcount(DgFont *f, i32 font, Str s, f32 width)  // lines it takes
{
    i32 n = 0;
    do {
        s = dgnextline(s, dgcutline(f, font, s, width));
        n++;
    } while (s.len);
    return n;
}

// About the least width at which s takes no more lines than at width, nor
// has another word broken, or one elsewhere: so its lines are more nearly
// of a length.
static f32 dgeven(DgFont *f, i32 font, Str s, f32 width)
{
    i32 n  = dgcount(f, font, s, width);
    f32 lo = n>1 ? 0 : width;
    for (i32 good = 1; good<=3 && n>1; good++) {
        lo = dgmax(lo, dgwidest(f, font, s, width, good));
    }
    while (width-lo > 2*f->u) {
        f32 mid = (lo + width)/2;
        if (dgcount(f, font, s, mid) > n) {
            lo = mid;
        } else {
            width = mid;
        }
    }
    return width;
}

// Text wrapped to width, or to its widest word where that is wider (but
// for one wider than f->word), and what it then measures.
static DgLines dgwrap(Arena *a, DgFont *f, Str s, i32 font, f32 width, b32 even = 0)
{
    DgLines    r = {};
    Slice<Str> v = {};
    width = width<f->word ? dgmax(width, dgwidest(f, font, s, f->word, 2)) : width;
    for (Cut c = cut(s, '\n'); s.len; c = cut(c.tail, '\n')) {
        Str t = c.head;
        f32 w = even ? dgeven(f, font, t, width) : width;
        do {
            DgCut k = dgcutline(f, font, t, w);
            v   = push(a, v, takehead(t, k.end));
            r.w = dgmax(r.w, k.w);
            t   = dgnextline(t, k);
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


struct DgBox {
    f32 x0, y0, x1, y1;
    b32 bar;             // an activation's
};


// Laying out boxes and links

static f32 const BX_PADX  = 24;   // around a box's text, both sides together
static f32 const BX_PADY  = 14;
static f32 const BX_MINW  = 34;
static f32 const BX_MINH  = 30;
static f32 const BX_SIDE  = 7;    // a framed box's second lines, a flag's notch
static f32 const BX_LID   = 6;    // half as high as a cylinder's end is
static f32 const BX_HEAD  = 8;    // an arrowhead, as long as it is wide
static f32 const BX_LABEL = 160;  // the widest a link's label may be
static f32 const BX_TAIL  = 90;   // and a text at its end
static f32 const BX_CELLX = 10;   // from a table's side to its text
static f32 const BX_CELLY = 4;    // above and below a table's sections
static f32 const BX_CELLGAP = 12; // between its columns
static f32 const BX_HANG  = 10;   // how far in a row's later lines are
static f32 const BX_NOTEX = 8;    // from a note's side to its text
static f32 const BX_NOTEY = 5;
static f32 const BX_NOTES = 8;    // between those beside the same box
enum : i32 {          // units, too
    BX_DOT   = 16,
    BX_BARW  = 60,
    BX_BARH  = 8,
    BX_ROOM  = 12,    // the straight end of a link that an arrowhead asks for
    BX_WIDE  = 10,    //   and how wide it is there
    BX_ROUND = 32,    // a circle's corners, as links see it
};

enum : i64 {             // the work of graphlayout
    BX_STEPS  = 12000000,  // one layout may take: enough for 500 boxes
    BX_ENOUGH = 3000000,   // once so many are taken, no other is tried
};

struct BoxFit {       // how to lay a diagram out
    i32 wrap;         // where text wraps, units
    b32 turned;       // down the page for across it, and so on
    i32 maxw;         // Graph's
};

struct BoxTable {     // where a table's text is, in units from its corner
    DgLines *cells;   // BX_CELLS a row, in pixels
    f32     *y;       // each row's top
    f32      x[BX_CELLS];
    f32      head;    // how high what is above the rows is
    f32      w, h;
};

struct BoxLayout {
    Graph    g;       // in units
    DgLines *nodes;   // each one's text, in pixels
    DgLines *above;
    BoxTable *tables;
    DgLines *links;
    DgLines *tails;   // the texts at their ends, two of each
    ChartPt *tailat;  // their middles, in units
    DgLines *groups;
    DgLines *notes;
    DgBox   *noteat;  // in units
    b32     *flows;   // links run across the page: in all, then in each group
    DgBox   *covers;  // groups' titles, that links stop at, in units
    i32      ncovers;
    DgBox   *near;    // for those of one link, and its label
    BoxFit   fit;
    f32      x0, y0, x1, y1;  // all of it, with links' heads
    b32      any;     // it is as it is with room to spare
    b32      ok;
};

// Room enough for a layout, but for what graphlayout takes: text has a
// line for each byte at worst, in an array that doubles, eight at least a
// text.
static iz boxlayoutroom(Diagram *d)
{
    iz rows = 0;
    for (i32 i = 0; i < d->nnodes; i++) {
        rows += d->nodes[i].nrows + 1;
    }
    iz texts = 2*(iz)d->nnodes + 3*(iz)d->nlinks + d->ngroups + d->nnotes + BX_CELLS*rows + 1;
    return (2*d->textlen + 16*texts)*(iz)sizeof(Str) + texts*(iz)sizeof(DgLines) + rows*(iz)sizeof(f32) +
           d->nnodes*(iz)(sizeof(GraphNode) + sizeof(BoxTable) + (BX_ROUND + 4)*sizeof(ChartPt) + sizeof(i32)) +
           d->nlinks*(iz)(sizeof(GraphLink) + 2*sizeof(ChartPt) + 5*sizeof(DgBox) + sizeof(b32)) +
           d->ngroups*(iz)(sizeof(GraphGroup) + 2*sizeof(DgBox) + 2*sizeof(b32)) +
           d->nnotes*(iz)sizeof(DgBox) + 2048;
}

static i32 boxunits(f32 px, f32 u)  // rounded up, to an even number
{
    f32 v = dgmin(px/u, GR_SIZEMAX);
    i32 r = (i32)v;
    r += (f32)r < v;
    return r + (r & 1);
}

struct BoxSize { i32 w, h; };

// How large a box is, in units, for all of its text to be inside.
static BoxSize boxsize(DgFont *f, i32 shape, DgLines *t)
{
    f32 u = f->u;
    f32 w = t->w + BX_PADX*u;
    f32 h = t->h + BX_PADY*u;
    f32 k = (f32)t->n;
    switch (shape) {
    case BXS_DOT:
    case BXS_STOP:
        return {BX_DOT, BX_DOT};
    case BXS_BAR:
        return {BX_BARW, BX_BARH};
    case BXS_CIRCLE:
    case BXS_RING:
        w = dgmax(w, (f32)pdflen(t->w, t->h) + (shape==BXS_RING ? 24 : 16)*u);
        w = dgmax(w, BX_MINW*u);
        h = w;
        break;
    case BXS_DIAMOND:  // wide and low, yet each line's ends are inside
        h = 1.5f*t->h + 30*u;
        w = 0;
        for (i32 i = 0; i < t->n; i++) {
            f32 line = t->h/k;
            f32 off  = (f32)i - (k - 1)/2;
            f32 far  = (off<0 ? -off : off)*line + 0.29f*line;  // from the middle, at its ink
            w = dgmax(w, dgwidth(f, CHART_TEXT, t->line[i])/(1 - 2*far/h));
        }
        w += 14*u;
        break;
    case BXS_HEXAGON:
        w += h/2;
        break;
    case BXS_STADIUM:  // its ends are round: by what they take where the text's corners are
        w += dgmax(0.3f*h, h - (f32)pdfsqrt(h*h - t->h*t->h));
        break;
    case BXS_CYLINDER:
        h += 2*BX_LID*u;
        break;
    case BXS_FRAMED:
    case BXS_RIGHT:
    case BXS_LEFT:
    case BXS_WIDEFOOT:
    case BXS_WIDEHEAD:
    case BXS_FLAG:
        w += 2*BX_SIDE*u;
        break;
    case BXS_NOTE:
        return {boxunits(t->w + 2*BX_NOTEX*u, u), boxunits(t->h + 2*BX_NOTEY*u, u)};
    }
    return {boxunits(dgmax(w, BX_MINW*u), u), boxunits(dgmax(h, BX_MINH*u), u)};
}

// Where the text of a table's rows goes: as wide as its columns ask for,
// but for the first where it is the only one, and the last, which wrap.
static BoxTable boxrows(Arena *a, DgFont *f, BoxNode *b, f32 wrap)
{
    BoxTable r    = {};
    f32      u    = f->u;
    f32      line = dglineh(f->m, CHART_SMALL)/u;
    f32      w[BX_CELLS] = {};
    b32      one  = 1;
    r.cells = alloc<DgLines>(a, BX_CELLS*(iz)b->nrows);
    r.y     = alloc<f32>(a, b->nrows);
    for (i32 i = 0; i < b->nrows; i++) {
        for (i32 k = 1; k < BX_CELLS; k++) {
            one &= !b->rows[i].cell[k].len;
        }
    }
    for (i32 i = 0; i < b->nrows; i++) {
        BoxRow *row = b->rows + i;
        i32     n   = 1;
        for (i32 k = 0; k < BX_CELLS; k++) {
            f32      max = one ? wrap - BX_HANG*u : k==BX_CELLS-1 ? wrap/2 - BX_HANG*u : f->word;
            DgLines *t   = r.cells + BX_CELLS*i + k;
            *t   = dgwrap(a, f, row->cell[k], row->slant ? CHART_SLANT : CHART_SMALL, max);
            n    = grmax(n, t->n);
            w[k] = dgmax(w[k], t->w/u + (t->n>1 ? BX_HANG : 0));
        }
        b32 rule = !i || row->rule;
        r.h   += rule ? (i ? 2*BX_CELLY : BX_CELLY) : 0;
        r.y[i] = r.h;
        r.h   += (f32)n*line;
    }
    r.h += b->nrows ? BX_CELLY : 0;
    r.w  = BX_CELLX;
    for (i32 k = 0; k < BX_CELLS; k++) {
        r.x[k] = r.w;
        r.w   += w[k]>0 ? w[k] + BX_CELLGAP : 0;
    }
    r.w += b->nrows ? BX_CELLX - BX_CELLGAP : 0;
    return r;
}

// Those rows under a name, with above over that.
static BoxTable boxhead(BoxTable r, i32 nrows, DgLines *name, DgLines *above, f32 u)
{
    r.head = (name->h + above->h)/u + 2*BX_CELLY;
    r.h   += r.head;
    r.w    = dgmax(r.w, dgmax(name->w, above->w)/u + BX_PADX);
    for (i32 i = 0; i < nrows; i++) {
        r.y[i] += r.head;
    }
    return r;
}

struct BoxMark {  // what is drawn at a link's end
    f32 len;      // how far along it
    f32 half;     // and to each side
};
static BoxMark const boxmarks[BXH_KINDS] = {
    {0, 0},    // BXH_NONE
    {8, 4},    // BXH_ARROW
    {8, 4},    // BXH_CROSS
    {8, 4},    // BXH_CIRCLE
    {9, 5},    // BXH_OPEN
    {12, 7},   // BXH_TRIANGLE
    {16, 5},   // BXH_DIAMOND
    {9, 4.5f}, // BXH_BALL
    {16, 5},   // BXH_FULL
    {9, 6},    // BXH_ONE
    {17, 6},   // BXH_MAYBE
    {14, 6},   // BXH_SOME
    {19, 6},   // BXH_ANY
    {11, 6},   // BXH_MANY
};

struct BoxEnd {  // the room that a link's end asks for, as graph.cpp has it
    i32 room;
    i32 wide;
    i32 more;
    b32 lead;
};

// That of a mark and a text beside it, where the link runs across the page
// or down it.
static BoxEnd boxend(i32 head, DgLines *t, b32 across, f32 u)
{
    BoxEnd r = {};
    r.lead = head>BXH_CIRCLE || t->n;  // what isn't plain stands upright
    r.room = !head ? 0 : (i32)boxmarks[head].len + (r.lead ? 0 : BX_ROOM - (i32)BX_HEAD);
    r.wide = !head ? 0 : (i32)(2*boxmarks[head].half) + BX_WIDE - (i32)BX_HEAD;
    if (t->n) {
        i32 w = boxunits(t->w, u);
        i32 h = boxunits(t->h, u);
        r.room = grmax(r.room, (across ? w : h) + 6);
        r.wide = grmax(r.wide, 6);
        r.more = (across ? h : w) + 4;
    }
    return r;
}

struct BoxPts {
    ChartPt *p;
    i32      n;
};

// Adds n+1 points of an ellipse around x,y, a quarter of it from corner q
// on (0: its top), or as many quarters as asked.
static void boxarc(BoxPts *r, f32 x, f32 y, f32 rx, f32 ry, i32 q, i32 quarters, i32 n)
{
    for (i32 i = 0; i <= n; i++) {
        f64         t = 1.5707963267948966 * ((f64)q + (f64)quarters*(f64)i/(f64)n);
        ChartSinCos s = chartsincos(t);
        r->p[r->n++] = {x + rx*(f32)s.sin, y - ry*(f32)s.cos};
    }
}

// The corners of a shape as wide as w and as high as h, about its middle,
// clockwise, a flag's from its notch on, from which all of it is seen. None
// for one that is its box, or nearly.
static BoxPts boxoutline(Arena *a, i32 shape, f32 w, f32 h)
{
    BoxPts r = {};
    f32    x = w/2;
    f32    y = h/2;
    f32    s = dgmin(2*BX_SIDE, x);
    if (shape==BXS_RECT || shape==BXS_ROUND || shape==BXS_FRAMED || shape==BXS_BARE ||
            shape==BXS_BAR || shape==BXS_TABLE || shape==BXS_NOTE) {
        return r;
    }
    r.p = alloc<ChartPt>(a, BX_ROUND + 4);
    switch (shape) {
    case BXS_STADIUM: {  // round at its ends, or on top if it is higher
        f32 c = dgmin(x, y);
        i32 q = x < y;
        boxarc(&r, x - c, c - y, c, c, 0 - q, 2, 12);
        boxarc(&r, c - x, y - c, c, c, 2 - q, 2, 12);
    } break;
    case BXS_CYLINDER: {
        f32 c = dgmin(BX_LID, y);
        boxarc(&r, 0, c - y, x, c, 3, 2, 12);
        boxarc(&r, 0, y - c, x, c, 1, 2, 12);
    } break;
    case BXS_CIRCLE:
    case BXS_RING:
    case BXS_DOT:
    case BXS_STOP:
        boxarc(&r, 0, 0, x, y, 0, 4, BX_ROUND);
        r.n--;  // its first again
        break;
    case BXS_DIAMOND: {
        ChartPt p[] = {{0, -y}, {x, 0}, {0, y}, {-x, 0}};
        for (; r.n < countof(p); r.n++) { r.p[r.n] = p[r.n]; }
    } break;
    case BXS_FLAG: {
        ChartPt p[] = {{BX_SIDE - x, 0}, {-x, -y}, {x, -y}, {x, y}, {-x, y}};
        for (; r.n < countof(p); r.n++) { r.p[r.n] = p[r.n]; }
    } break;
    case BXS_HEXAGON: {
        f32     c   = dgmin(y, x)/2;
        ChartPt p[] = {{c-x, -y}, {x-c, -y}, {x, 0}, {x-c, y}, {c-x, y}, {-x, 0}};
        for (; r.n < countof(p); r.n++) { r.p[r.n] = p[r.n]; }
    } break;
    default: {  // how far in its corners are
        b32     top = shape==BXS_WIDEFOOT;
        b32     low = shape==BXS_WIDEHEAD;
        f32     tl  = shape==BXS_RIGHT || top ? s : 0;
        f32     tr  = shape==BXS_LEFT  || top ? s : 0;
        f32     br  = shape==BXS_RIGHT || low ? s : 0;
        f32     bl  = shape==BXS_LEFT  || low ? s : 0;
        ChartPt p[] = {{tl-x, -y}, {x-tr, -y}, {x-br, y}, {bl-x, y}};
        for (; r.n < countof(p); r.n++) { r.p[r.n] = p[r.n]; }
    } break;
    }
    return r;
}

static i32 boxturned(i32 dir) { return dir==GD_SAME ? dir : dir^2; }  // GD_TB as GD_LR, and so on

// Whether links run across the page: first outside of all groups, then in
// each. As graph.cpp has it, a group has its own direction, if it has one,
// only when no link leaves it.
static b32 *boxflows(Arena *a, Diagram *d, b32 turned)
{
    b32 *r = alloc<b32>(a, d->ngroups+1);
    for (i32 i = 0; i < d->nlinks; i++) {  // those that one leaves
        BoxLink *l     = d->links + i;
        i32      in[2] = {boxaround(d->nodes, d->groups, l->from), boxaround(d->nodes, d->groups, l->to)};
        while (in[0] != in[1]) {  // up from the later one, which isn't around the other
            i32 *k = in + (in[1]>in[0]);
            r[1 + *k] = 1;
            *k        = d->groups[*k].parent;
        }
    }
    r[0] = grflat(d->dir) != turned;
    for (i32 i = 0; i < d->ngroups; i++) {
        BoxGroup *b = d->groups + i;
        r[1+i] = b->dir!=GD_SAME && !r[1+i] ? grflat(b->dir)!=turned : r[1 + b->parent];
    }
    return r;
}

// Makes a box longer where links come to it, so that what is at their ends
// is apart, room wide in all: on its left or right if flat, or else on top
// or below. A bar lies across them anyway, and a dot stays one.
static BoxSize boxgrow(i32 shape, i32 room, b32 flat, BoxSize s)
{
    enum : i32 { FEW = 3*BX_WIDE };  // any box has as much
    b32 bar   = shape == BXS_BAR;
    b32 round = shape==BXS_CIRCLE || shape==BXS_RING;
    i32 side  = grmin(room - BX_WIDE + 2*GR_CORNER, GR_SIZEMAX);
    if (room>FEW && shape!=BXS_DOT && shape!=BXS_STOP) {
        s.w = bar || round || !flat ? grmax(s.w, side) : s.w;
        s.h = !bar && (round || flat) ? grmax(s.h, side) : s.h;
    }
    return s;
}

static f32 boxapart(ChartPt a, ChartPt b)  // how far
{
    return (f32)pdflen(b.x - a.x, b.y - a.y);
}

struct BoxSpot {  // a place on a link's way
    ChartPt p;
    i32     k;    // on the line from its point k
};

static BoxSpot boxspot(GraphLink *l, f32 at)  // that far from its start
{
    BoxSpot r = {};
    for (;; r.k++) {
        ChartPt a   = l->pts[r.k];
        ChartPt b   = l->pts[r.k+1];
        f32     len = boxapart(a, b);
        if (at<=len || r.k+2>=l->npts) {
            f32 t = len>0 ? dgmin(dgmax(at/len, 0), 1) : 0;
            r.p = {a.x + (b.x - a.x)*t, a.y + (b.y - a.y)*t};
            return r;
        }
        at -= len;
    }
}

static f32 boxlength(GraphLink *l)
{
    f32 r = 0;
    for (i32 k = 1; k < l->npts; k++) {
        r += boxapart(l->pts[k-1], l->pts[k]);
    }
    return r;
}

struct BoxTip {   // where a link's head is
    ChartPt p;    // what it touches
    ChartPt v;    // the way it points, one long
};

// At a link's start or its end, its head size long.
static BoxTip boxtip(GraphLink *l, b32 start, f32 size)
{
    f32     len = boxlength(l);
    f32     far = dgmin(size, len);
    ChartPt p   = start ? l->pts[0] : l->pts[l->npts-1];
    ChartPt b   = boxspot(l, start ? far : len - far).p;
    f32     d   = dgmax(boxapart(b, p), 1e-3f);
    return {p, {(p.x - b.x)/d, (p.y - b.y)/d}};
}

static f32 boxtitlewidth(BoxLayout *l, i32 group)  // that it has room for
{
    GraphGroup *g = l->g.groups + group;
    return (f32)(g->x1 - g->x0 - 2*(GR_PAD + GR_TITLEPAD));
}

struct BoxGap { f32 t0, t1; };  // of a line, from 0 to 1

// The next part after t of the line from p to q that one of n boxes
// covers. From 1 on if none does.
static BoxGap boxgap(DgBox *b, i32 n, ChartPt p, ChartPt q, f32 t)
{
    BoxGap r = {1, 1};
    for (i32 i = 0; i < n; i++) {
        f32 at[]  = {p.x, p.y};
        f32 way[] = {q.x - p.x, q.y - p.y};
        f32 lo[]  = {b[i].x0, b[i].y0};
        f32 hi[]  = {b[i].x1, b[i].y1};
        f32 t0    = t;
        f32 t1    = 1;
        for (i32 k = 0; k < 2; k++) {
            b32 along = way[k]>-1e-6f && way[k]<1e-6f;
            f32 in    = along ? (at[k]>lo[k] && at[k]<hi[k] ? 0.f : 2.f) : (lo[k] - at[k])/way[k];
            f32 out   = along ? 2.f : (hi[k] - at[k])/way[k];
            t0 = dgmax(t0, dgmin(in, out));
            t1 = dgmin(t1, dgmax(in, out));
        }
        if (t0<t1 && t0<r.t0) {
            r = {t0, t1};
        }
    }
    return r;
}

static b32 boxmeet(DgBox a, DgBox b)
{
    return a.x0<b.x1 && b.x0<a.x1 && a.y0<b.y1 && b.y0<a.y1;
}

// All that a link goes over.
static DgBox boxreach(GraphLink *l)
{
    DgBox r = {1e9f, 1e9f, -1e9f, -1e9f, 0};
    for (i32 i = 0; i < l->npts; i++) {
        r.x0 = dgmin(r.x0, l->pts[i].x);
        r.y0 = dgmin(r.y0, l->pts[i].y);
        r.x1 = dgmax(r.x1, l->pts[i].x);
        r.y1 = dgmax(r.y1, l->pts[i].y);
    }
    return {r.x0 - 1, r.y0 - 1, r.x1 + 1, r.y1 + 1, 0};
}

static DgBox boxplace(Graph *g, i32 thing)  // of a box, or of a ~group
{
    if (thing < 0) {
        GraphGroup *p = g->groups + ~thing;
        return {(f32)p->x0, (f32)p->y0, (f32)p->x1, (f32)p->y1, 0};
    }
    GraphNode *n = g->nodes + thing;
    f32        w = (f32)n->w/2;
    f32        h = (f32)n->h/2;
    return {(f32)n->x - w, (f32)n->y - h, (f32)n->x + w, (f32)n->y + h, 0};
}

struct BoxAside {     // where a note goes
    GraphSide *side;
    b32        after;   // what it is about, across the flow
    b32        across;  // links run across the page there, notes in a row too
};

// The side of what a note is about that it is on: the one it is to be on,
// but not where loops are.
static BoxAside boxaside(Graph *g, BoxNote *n, b32 *looped, b32 *flows)
{
    BoxAside r     = {};
    i32      thing = n->on<0 ? g->nnodes + ~n->on : n->on;
    i32      group = n->on<0 ? g->groups[~n->on].parent : g->nodes[n->on].group;
    r.after  = !n->left && !looped[thing];
    r.side   = grsides(g, thing) + r.after;
    r.across = flows[1 + group];
    return r;
}

// Everything placed. a has the room (boxlayoutroom) and is where it goes;
// not ok when it takes too many steps, a text is too large, or scratch is
// too small.
// Groups' titles are as wide as they were let be in the one before, if any.
static BoxLayout boxlayout(Arena *a, Arena scratch, DgFont *f, Diagram *d, BoxFit fit,
                           BoxLayout *before)
{
    BoxLayout r    = {};
    Graph    *g    = &r.g;
    i32       most = 0;      // the size of a text's place, any of them
    f32       u    = f->u;
    DgFont    t    = *f;
    f32       wrap = (f32)fit.wrap*u;
    t.word    = dgmin(f->word, wrap);
    r.fit     = fit;
    r.nodes   = alloc<DgLines>(a, d->nnodes);
    r.above   = alloc<DgLines>(a, d->nnodes);
    r.tables  = alloc<BoxTable>(a, d->nnodes);
    r.links   = alloc<DgLines>(a, d->nlinks);
    r.tails   = alloc<DgLines>(a, 2*(iz)d->nlinks);
    r.tailat  = alloc<ChartPt>(a, 2*(iz)d->nlinks);
    r.groups  = alloc<DgLines>(a, d->ngroups);
    r.notes   = alloc<DgLines>(a, d->nnotes);
    r.noteat  = alloc<DgBox>(a, d->nnotes);
    r.covers  = alloc<DgBox>(a, d->ngroups);
    r.near    = alloc<DgBox>(a, d->ngroups + 1);
    r.flows   = boxflows(a, d, fit.turned);
    g->dir    = fit.turned ? boxturned(d->dir) : d->dir;
    g->maxw   = fit.maxw;
    g->steps  = BX_STEPS;
    g->nnodes = d->nnodes;
    g->nlinks = d->nlinks;
    g->ngroups = d->ngroups;
    g->nodes  = alloc<GraphNode>(a, d->nnodes);
    g->links  = alloc<GraphLink>(a, d->nlinks);
    g->groups = alloc<GraphGroup>(a, d->ngroups);

    b32 *flat   = alloc<b32>(a, d->nlinks);
    b32 *looped = alloc<b32>(a, d->nnodes + d->ngroups);
    for (i32 i = 0; i < d->ngroups; i++) {
        BoxGroup   *b = d->groups + i;
        GraphGroup *n = g->groups + i;
        f32         w = before ? boxtitlewidth(before, i)*u : 1.5f*wrap;
        r.groups[i] = dgwrap(a, &t, b->label, CHART_SMALL, w, 1);
        n->parent = b->parent;
        n->dir    = fit.turned ? boxturned(b->dir) : b->dir;
        n->titlew = boxunits(r.groups[i].w, u);
        n->titleh = boxunits(r.groups[i].h, u);
        most      = grmax(most, grmax(n->titlew, n->titleh));
    }
    for (i32 i = 0; i < d->nlinks; i++) {
        BoxLink   *b    = d->links + i;
        GraphLink *n    = g->links + i;
        b32        show = b->line != BXL_HIDDEN;
        b32        loop = b->from == b->to;
        flat[i] = r.flows[1 + (b->from<0 ? d->groups[~b->from].parent : d->nodes[b->from].group)];
        r.links[i] = dgwrap(a, &t, show ? b->label : Str{}, CHART_SMALL, dgmin(BX_LABEL*u, wrap), 1);
        n->from   = b->from;
        n->to     = b->to;
        n->minlen = b->minlen;
        n->hidden = !show;
        n->labelw = r.links[i].n ? boxunits(r.links[i].w + 8*u, u) : 0;
        n->labelh = r.links[i].n ? boxunits(r.links[i].h + 2*u, u) : 0;
        most      = grmax(most, grmax(n->labelw, n->labelh));
        looped[b->from<0 ? d->nnodes + ~b->from : b->from] |= loop && show;
        for (i32 k = 0; k<2 && show; k++) {
            DgLines *tail = r.tails + 2*i + k;
            *tail = dgwrap(a, &t, k ? b->text1 : b->text0, CHART_SMALL, BX_TAIL*u, 1);
            BoxEnd e   = boxend(k ? b->head1 : b->head0, tail, flat[i]!=loop, u);
            (k ? n->room1 : n->room0) = e.room;
            (k ? n->wide1 : n->wide0) = e.wide;
            (k ? n->more1 : n->more0) = e.more;
            (k ? n->lead1 : n->lead0) = e.lead;
            most = grmax(most, grmax(e.room, e.wide + e.more));
        }
    }
    for (i32 i = 0; i < d->nnodes; i++) {
        g->nodes[i].group = d->nodes[i].group;
    }
    graphends(scratch, g);
    for (i32 i = 0; i < d->nnodes; i++) {
        BoxNode   *b = d->nodes + i;
        GraphNode *n = g->nodes + i;
        b32     mute = b->shape==BXS_DOT || b->shape==BXS_STOP || b->shape==BXS_BAR;
        i32     font = b->shape==BXS_NOTE ? CHART_SMALL : CHART_TEXT;
        b32     down = !r.flows[1 + b->group];
        r.nodes[i] = dgwrap(a, &t, mute ? Str{} : b->label, font, wrap, 1);
        BoxSize s  = boxsize(f, b->shape, r.nodes + i);
        if (b->shape == BXS_TABLE) {
            BoxTable *q = r.tables + i;
            *q = boxrows(a, &t, b, wrap*1.8f);
            BoxSize ends = boxgrow(b->shape, grmax(n->ends[0], n->ends[1]), !down, {});
            i32     side = grmax(ends.w, down ? 0 : n->loops);
            f32     room = dgmax(q->w, (f32)side) - BX_PADX;  // what its rows and links take anyway
            room = dgmax(wrap, room*u);
            r.nodes[i] = dgwrap(a, &t, b->label, font, room, 1);
            r.above[i] = dgwrap(a, &t, b->above, CHART_SMALL, room, 1);
            *q = boxhead(*q, b->nrows, r.nodes + i, r.above + i, u);
            s  = {boxunits(q->w*u, u), boxunits(q->h*u, u)};
        }
        most = grmax(most, grmax(s.w, s.h));
        s = boxgrow(b->shape, grmax(n->ends[0], n->ends[1]), !down, s);
        (down ? s.h : s.w) = grmax(down ? s.h : s.w, n->loops);
        BoxPts o = boxoutline(a, b->shape, (f32)s.w, (f32)s.h);
        n->w        = s.w;
        n->h        = s.h;
        n->bar      = b->shape == BXS_BAR;
        n->outline  = o.p;
        n->noutline = o.n;
    }

    // Notes that share a side stand in a row along the links' way, all as
    // near to what they are about
    for (i32 i = 0; i < d->nnotes; i++) {
        BoxNote *b  = d->notes + i;
        BoxAside in = boxaside(g, b, looped, r.flows);
        i32      n  = in.across ? in.side->w : in.side->h;  // the row so far
        r.notes[i] = dgwrap(a, &t, b->label, CHART_SMALL, dgmin(BX_LABEL*u, wrap), 1);
        BoxSize s = boxsize(f, BXS_NOTE, r.notes + i);
        n += (n ? (i32)BX_NOTES : 0) + (in.across ? s.w : s.h);
        in.side->w = in.across ? n : grmax(in.side->w, s.w);
        in.side->h = in.across ? grmax(in.side->h, s.h) : n;
        most       = grmax(most, grmax(in.side->w, in.side->h));
    }
    r.ok = most<GR_SIZEMAX && graphlayout(a, scratch, g);
    if (!r.ok) {
        return r;
    }

    for (i32 i = 0; i < d->nnotes; i++) {
        BoxAside in = boxaside(g, d->notes + i, looped, r.flows);
        BoxSize  s  = boxsize(f, BXS_NOTE, r.notes + i);
        f32      w  = (f32)s.w;
        f32      h  = (f32)s.h;
        f32      x  = (f32)in.side->x - (f32)in.side->w/2;
        f32      y  = (f32)in.side->y - (f32)in.side->h/2;
        x += in.across || in.after ? 0 : (f32)in.side->w - w;
        y += in.across && !in.after ? (f32)in.side->h - h : 0;
        for (i32 k = 0; k < i; k++) {  // past those before it there
            if (boxaside(g, d->notes + k, looped, r.flows).side == in.side) {
                x = in.across ? r.noteat[k].x1 + BX_NOTES : x;
                y = in.across ? y : r.noteat[k].y1 + BX_NOTES;
            }
        }
        r.noteat[i] = {x, y, x + w, y + h, 0};
    }
    for (i32 i = 0; i < d->ngroups; i++) {
        GraphGroup *n = g->groups + i;
        f32         x = (f32)n->titlex - 2;
        f32         y = (f32)n->titley - 2;
        if (n->titlew) {
            r.covers[r.ncovers++] = {x, y, x + (f32)n->titlew + 4, y + (f32)n->titleh + 4, 0};
        }
    }
    for (i32 i = 0; i < 2*d->nlinks; i++) {
        if (r.tails[i].n && g->links[i/2].npts) {
            GrRect at = grbeside(g->links + i/2, i&1);
            r.tailat[i] = {(f32)(at.x0 + at.x1)/2, (f32)(at.y0 + at.y1)/2};
        }
    }
    r.x1 = (f32)g->w;
    r.y1 = (f32)g->h;
    for (i32 i = 0; i < 2*d->nlinks; i++) {
        GraphLink *l = g->links + i/2;
        i32        h = i&1 ? d->links[i/2].head1 : d->links[i/2].head0;
        if (h && l->npts>1) {
            BoxMark m = boxmarks[h];
            BoxTip  p = boxtip(l, !(i&1), m.len);
            for (i32 k = 0; k < 4; k++) {  // the corners of what it is in
                f32 back = k&1 ? m.len + 2 : 0;
                f32 side = k&2 ? m.half : -m.half;
                f32 x    = p.p.x - back*p.v.x - side*p.v.y;
                f32 y    = p.p.y - back*p.v.y + side*p.v.x;
                r.x0 = dgmin(r.x0, x);
                r.y0 = dgmin(r.y0, y);
                r.x1 = dgmax(r.x1, x);
                r.y1 = dgmax(r.y1, y);
            }
        }
    }
    return r;
}

// Whether something in it runs down the page, so that its ranks have a
// width to keep.
static b32 boxdown(Diagram *d, b32 turned)
{
    b32 r = grflat(d->dir) == turned;
    for (i32 i = 0; i < d->ngroups; i++) {
        i32 dir = d->groups[i].dir;
        r |= dir!=GD_SAME && grflat(dir)==turned;
    }
    return r;
}

// The layout for a column width units wide, or for one as wide as it likes
// if that is 0: as it is written if that fits. Else the one that can be
// drawn the largest of those with no rank wider than the column, if it can
// be helped, and with text wrapped less or more. If it would still have to
// be a good deal smaller, also of those with narrower ranks, then turned.
// A diagram that takes long to lay out has fewer to choose from, but one
// that is turned; and so has one for which a, where they go, has less room
// than is usual.
static BoxLayout boxbest(Arena *a, Arena scratch, DgFont *f, Diagram *d, f32 width)
{
    enum : i32 { WRAP = 200, TIGHT = 130, FIRST = 3 };
    static i32 const limits[] = {800, 640, 500, 360, 280};  // few, so that few widths change it
    i32 at = 0;
    for (; at<countof(limits)-2 && (f32)limits[at]>width; at++) {}
    i32 m = limits[at];
    i32 n = limits[at+1];
    BoxFit const tries[] = {
        {WRAP, 0, 0}, {WRAP, 0, m}, {TIGHT, 0, m},
        {WRAP, 0, n}, {TIGHT, 0, n}, {WRAP, 1, m}, {TIGHT, 1, m}, {WRAP, 1, n}, {TIGHT, 1, n},
    };
    b32 const down[] = {boxdown(d, 0), boxdown(d, 1)};
    b32       turned = 0;  // one of those has been tried
    BoxLayout best   = {};
    f32       size   = 0;
    i64       work   = 0;
    for (i32 i = 0; i<countof(tries) && size<(i<FIRST ? 1 : 0.8f); i++) {
        BoxFit fit  = tries[i];
        b32    same = 0;  // as an earlier one: no rank has a width to keep
        for (i32 k = 0; k<i && !down[fit.turned]; k++) {
            same |= tries[k].turned==fit.turned && tries[k].wrap==fit.wrap;
        }
        if (same || (work>=BX_ENOUGH && best.ok && !fit.turned)) {
            continue;
        } else if ((work>=BX_ENOUGH && (turned || !best.ok)) || !fits(a, boxlayoutroom(d))) {
            break;
        }
        turned |= fit.turned;
        byte     *beg = a->beg;
        BoxLayout l   = boxlayout(a, scratch, f, d, fit, 0);
        f32       w   = l.x1 - l.x0;
        f32       k   = !l.ok ? 0 : width<=0 || w<=width ? 1 : width/w;
        work += BX_STEPS - (l.ok ? l.g.steps : 0);
        l.any = !i && k>=1;
        if (k > size) {
            size = k;
            best = l;
        } else {
            a->beg = beg;
        }
    }

    // Once more if a title has lines that its group needn't have
    b32 again = 0;
    for (i32 i = 0; i<d->ngroups && best.ok && work<BX_ENOUGH; i++) {
        Arena   t = scratch;
        DgLines l = dgwrap(&t, f, d->groups[i].label, CHART_SMALL, boxtitlewidth(&best, i)*f->u, 1);
        again |= l.n < best.groups[i].n;
    }
    if (again && fits(a, boxlayoutroom(d))) {
        BoxLayout l = boxlayout(a, scratch, f, d, best.fit, &best);
        l.any = best.any;
        best  = l.ok ? l : best;
    }
    return best;
}


// Drawing one

static u32 const DG_YELLOW = chartcol32(200, 160, 0, 255);  // of notes

// Items made: once only counted, then kept. A sequence is laid out in
// pixels, boxes in units.
struct DgDraw {
    ChartBuild  b;
    DgFont     *f;
    f32         k;         // the size it is drawn at, of its own
    f32         s;         // pixels a unit then
    f32         at;        //   and one of what it is laid out in
    f32         x0, y0;    // the drawing's left and top, laid out
    iz          n;         // items made
    b32         keep;      // the second time
    ChartPt     shape[24]; // for boxshape
};

static f32 dgx(DgDraw *d, f32 x) { return chartf32((x - d->x0)*d->at); }
static f32 dgy(DgDraw *d, f32 y) { return chartf32((y - d->y0)*d->at); }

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
    it->r1     = round*d->s;
    it->stroke = stroke*d->s;
    return it;
}

static ChartItem *dgcircle(DgDraw *d, ChartPaint p, f32 x, f32 y, f32 r, f32 stroke)
{
    ChartItem *it = dgitem(d, CI_CIRCLE, p);
    it->x0     = dgx(d, x);
    it->y0     = dgy(d, y);
    it->r1     = r*d->s;
    it->stroke = stroke*d->s;
    return it;
}

static ChartItem *dgseg(DgDraw *d, ChartPaint p, f32 x0, f32 y0, f32 x1, f32 y1, f32 stroke, b32 dash)
{
    ChartItem *it = dgitem(d, CI_SEGMENT, p);
    it->x0     = dgx(d, x0);
    it->y0     = dgy(d, y0);
    it->x1     = dgx(d, x1);
    it->y1     = dgy(d, y1);
    it->stroke = stroke*d->s;
    it->dash   = dash ? 4*d->s : 0;
    return it;
}

// Room for n points in it, if they are kept.
static void dgpoints(DgDraw *d, ChartItem *it, i32 n)
{
    it->pts = d->keep ? chartalloc<ChartPt>(d->b.perm, n) : 0;
    d->b.full |= d->keep && !it->pts;
}

// One more of them, laid out at p, but not where the last is.
static void dgpoint(DgDraw *d, ChartItem *it, ChartPt p)
{
    ChartPt q = {dgx(d, p.x), dgy(d, p.y)};
    ChartPt l = it->pts && it->npts ? it->pts[it->npts-1] : ChartPt{-1e9f, 0};
    if (it->pts && pdflen(q.x - l.x, q.y - l.y)>0.02f*d->b.u) {
        it->pts[it->npts++] = q;
    }
}

// A path or a polygon through n points.
static ChartItem *dgpath(DgDraw *d, i32 kind, ChartPaint p, ChartPt *pts, i32 n, f32 stroke)
{
    ChartItem *it = dgitem(d, kind, p);
    it->stroke = stroke*d->s;
    dgpoints(d, it, n);
    for (i32 i = 0; i < n; i++) {
        dgpoint(d, it, pts[i]);
    }
    return it;
}

// Lines of text down from y, at x as aligned.
static void dglines(DgDraw *d, ChartPaint p, DgLines *t, f32 x, f32 y, i32 align, i32 font, b32 under = 0)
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
            it->stroke   = under ? d->s : 0;
            it->x0       = dgx(d, x);
            it->y0       = chartf32(dgy(d, y) + ((f32)i + 0.5f)*h*d->k);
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
            dgrect(w, dgpaint(CP_RGB, 0.18f, DG_YELLOW), t->x0, t->y, t->x1, t->y1, 2, 0);
            dgrect(w, dgpaint(CP_HUE, 1, DG_YELLOW), t->x0, t->y, t->x1, t->y1, 2, 1);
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


// Drawing boxes and links

// So far back along a link from its end, and to its side.
static ChartPt boxback(BoxTip t, f32 back, f32 side)
{
    return {t.p.x - back*t.v.x - side*t.v.y, t.p.y - back*t.v.y + side*t.v.x};
}

// A line between two such places.
static void boxstroke(DgDraw *w, ChartPt a, ChartPt b, f32 stroke = 1.2f)
{
    dgseg(w, dgpaint(CP_DIM), a.x, a.y, b.x, b.y, stroke, 0);
}

// The head at a link's start or its end. Returns how much of the line it
// takes the place of.
static f32 boxdrawtip(DgDraw *w, i32 head, GraphLink *l, b32 start)
{
    ChartPaint dim = dgpaint(CP_DIM);
    f32        h   = boxmarks[head].len;
    f32        s   = boxmarks[head].half;
    BoxTip     t   = head ? boxtip(l, start, h) : BoxTip{};
    switch (head) {
    case BXH_ARROW:
    case BXH_TRIANGLE: {
        ChartPt o[] = {t.p, boxback(t, h, s), boxback(t, h, -s)};
        dgpath(w, CI_POLY, dim, o, countof(o), head==BXH_ARROW ? 0 : 1.2f);
    } return head==BXH_ARROW ? h - 2 : h;
    case BXH_OPEN: {
        ChartPt o[] = {boxback(t, h, s), t.p, boxback(t, h, -s)};
        dgpath(w, CI_PATH, dim, o, countof(o), 1.2f);
    } break;
    case BXH_FULL:
    case BXH_DIAMOND: {
        ChartPt o[] = {t.p, boxback(t, h/2, s), boxback(t, h, 0), boxback(t, h/2, -s)};
        dgpath(w, CI_POLY, dim, o, countof(o), head==BXH_FULL ? 0 : 1.2f);
    } return head==BXH_FULL ? h - 2 : h;
    case BXH_CROSS:  // a little before the box, the line going on to it
        boxstroke(w, boxback(t, h + 2, s), boxback(t, 2, -s), 1.5f);
        boxstroke(w, boxback(t, h + 2, -s), boxback(t, 2, s), 1.5f);
        break;
    case BXH_CIRCLE:
    case BXH_BALL: {
        ChartPt o = boxback(t, h/2, 0);
        dgcircle(w, dim, o.x, o.y, s, head==BXH_CIRCLE ? 0 : 1.2f);
    } return head==BXH_CIRCLE ? h - 1 : h;
    case BXH_ONE:
    case BXH_MAYBE:
    case BXH_SOME:
    case BXH_ANY:
    case BXH_MANY: {
        f32 bar = head==BXH_SOME ? 14 : 5;
        if (head >= BXH_SOME) {  // a crow's foot
            boxstroke(w, boxback(t, 0, s), boxback(t, 11, 0));
            boxstroke(w, boxback(t, 0, -s), boxback(t, 11, 0));
        }
        if (head <= BXH_SOME) {
            boxstroke(w, boxback(t, bar, s), boxback(t, bar, -s));
        }
        if (head == BXH_ONE) {
            boxstroke(w, boxback(t, 9, s), boxback(t, 9, -s));
        } else if (head==BXH_MAYBE || head==BXH_ANY) {  // the line goes on after it
            ChartPt o = boxback(t, h - 4, 0);
            dgcircle(w, dim, o.x, o.y, 4, 1.2f);
            boxstroke(w, boxback(t, h - 8, 0), t.p);
            return h;
        }
    } break;
    }
    return 0;
}

// A link's line and heads. The line is cut where one of n boxes is, and
// what is left of it is drawn where that can be seen.
static void boxdrawlink(DgDraw *w, BoxLink *b, GraphLink *l, DgBox *covers, i32 n)
{
    if (l->npts<2 || b->line==BXL_HIDDEN) {
        return;
    }
    ChartPaint dim  = dgpaint(CP_DIM);
    f32        from = boxdrawtip(w, b->head0, l, 1);
    f32        to   = boxlength(l) - boxdrawtip(w, b->head1, l, 0);
    BoxSpot    s    = boxspot(l, from);
    BoxSpot    e    = boxspot(l, to);
    ChartPt    beg  = {};      // of a part
    i32        at   = 0;       // the point after that
    f32        len  = 0;       // how long it is so far
    b32        open = 0;
    for (i32 k = s.k; k<=e.k && from<to; k++) {
        ChartPt p = k==s.k ? s.p : l->pts[k];
        ChartPt q = k==e.k ? e.p : l->pts[k+1];
        for (BoxGap c = {}; c.t1 < 1;) {
            f32 t = c.t1;
            c = boxgap(covers, n, p, q, t);
            if (!open && c.t0>t) {
                open = 1;
                at   = k + 1;
                len  = 0;
                beg  = {p.x + (q.x - p.x)*t, p.y + (q.y - p.y)*t};
            }
            len += (c.t0 - t)*boxapart(p, q);
            if (open && (c.t0<1 || k==e.k)) {
                open = 0;
                if (len*w->at < 0.1f*w->b.u) {
                    continue;
                }
                ChartPt    end = {p.x + (q.x - p.x)*c.t0, p.y + (q.y - p.y)*c.t0};
                ChartItem *it  = dgitem(w, CI_PATH, dim);
                dgpoints(w, it, k+1-at + 2);
                dgpoint(w, it, beg);
                for (i32 i = at; i <= k; i++) {
                    dgpoint(w, it, l->pts[i]);
                }
                dgpoint(w, it, end);
                it->stroke = (b->line==BXL_THICK ? 2.6f : 1.2f)*w->s;
                it->dash   = b->line==BXL_DOTTED ? 4*w->s : 0;
            }
        }
    }
}

// An outline around x,y: filled, or its line, with dashes that long.
static void boxdrawpts(DgDraw *w, i32 kind, ChartPaint p, BoxPts o, f32 x, f32 y, f32 stroke, f32 dash)
{
    ChartItem *it = dgitem(w, kind, p);
    it->stroke = stroke*w->s;
    it->dash   = dash*w->s;
    dgpoints(w, it, o.n + 1);
    for (i32 i = 0; i < o.n + (dash>0); i++) {  // dashes are along an open path
        ChartPt t = o.p[i%o.n];
        dgpoint(w, it, {x + t.x, y + t.y});
    }
}

// The outline of a box as it is drawn, clockwise around its middle.
static BoxPts boxshape(DgDraw *w, i32 shape, GraphNode *n)
{
    BoxPts r = {};
    f32    x = (f32)n->w/2;
    f32    y = (f32)n->h/2;
    r.p = w->shape;
    if (n->noutline) {
        r.p = n->outline;
        r.n = n->noutline;
    } else if (shape == BXS_ROUND) {
        f32 c = 7;
        boxarc(&r, x - c, c - y, c, c, 0, 1, 4);
        boxarc(&r, x - c, y - c, c, c, 1, 1, 4);
        boxarc(&r, c - x, y - c, c, c, 2, 1, 4);
        boxarc(&r, c - x, c - y, c, c, 3, 1, 4);
    } else {
        ChartPt p[] = {{-x, -y}, {x, -y}, {x, y}, {-x, y}};
        for (; r.n < countof(p); r.n++) { r.p[r.n] = p[r.n]; }
    }
    return r;
}

// A table in x0..x1: a header, then its rows.
static void boxdrawtable(DgDraw *w, BoxNode *b, GraphNode *n, BoxTable *t, DgLines *name, DgLines *above)
{
    f32        u     = w->f->u;
    f32        x0    = (f32)n->x - (f32)n->w/2;
    f32        y0    = (f32)n->y - (f32)n->h/2;
    f32        x1    = x0 + (f32)n->w;
    f32        y1    = y0 + (f32)n->h;
    f32        foot  = b->nrows ? y0 + t->head : y1;  // of the header
    f32        high  = (name->h + above->h)/u;
    f32        text  = (y0 + foot - high)/2;
    f32        lineh = dglineh(w->f->m, CHART_SMALL)/u;
    DgTint     tint  = b->look.tint;
    ChartPaint head  = tint.ok ? dgpaint(CP_RGB, 0.18f, tint.rgb) : dgpaint(CP_DIM, 0.12f);
    ChartPaint edge  = tint.ok ? dgpaint(CP_HUE, 1, tint.rgb) : dgpaint(CP_DIM);
    f32        line  = b->look.heavy ? 2.4f : 1;
    f32        round = b->round ? 7 : 2;
    if (b->nrows && !b->round) {
        dgrect(w, tint.ok ? dgpaint(CP_RGB, 0.05f, tint.rgb) : dgpaint(CP_DIM, 0.04f), x0, y0, x1, y1, 2, 0);
    }
    dgrect(w, head, x0, y0, x1, b->round ? y1 : foot, round, 0);
    if (b->look.dashed) {
        ChartPt p[] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        boxdrawpts(w, CI_PATH, edge, {p, countof(p)}, 0, 0, line, 4);
    } else {
        dgrect(w, edge, x0, y0, x1, y1, round, line);
    }
    dglines(w, dgpaint(CP_DIM), above, (x0 + x1)/2, text, CA_CENTER, CHART_SMALL);
    dglines(w, dgpaint(CP_TEXT), name, (x0 + x1)/2, text + above->h/u, CA_CENTER, CHART_TEXT);
    for (i32 i = 0; i < b->nrows; i++) {
        BoxRow *row = b->rows + i;
        f32     y   = y0 + t->y[i];
        if (!i || row->rule) {
            dgseg(w, edge, x0, y - BX_CELLY, x1, y - BX_CELLY, 1, 0);
        }
        for (i32 k = 0; k < BX_CELLS; k++) {
            DgLines *c     = t->cells + BX_CELLS*i + k;
            DgLines  first = {c->line, grmin(c->n, 1), 0, 0};
            DgLines  rest  = {c->line + first.n, c->n - first.n, 0, 0};
            f32      x     = x0 + t->x[k];
            i32      font  = row->slant ? CHART_SLANT : CHART_SMALL;
            ChartPaint ink = dgpaint(k ? CP_DIM : CP_TEXT);
            dglines(w, ink, &first, x, y, CA_LEFT, font, row->under);
            dglines(w, ink, &rest, x + BX_HANG, y + lineh, CA_LEFT, font, row->under);
        }
    }
}

// A note's area and its text.
static void boxdrawnote(DgDraw *w, DgBox b, DgTint t, DgLines *text)
{
    u32 rgb = t.ok ? t.rgb : DG_YELLOW;
    dgrect(w, dgpaint(CP_RGB, 0.18f, rgb), b.x0, b.y0, b.x1, b.y1, 2, 0);
    dgrect(w, dgpaint(CP_HUE, 1, rgb), b.x0, b.y0, b.x1, b.y1, 2, 1);
    dglines(w, dgpaint(CP_TEXT), text, (b.x0 + b.x1)/2, (b.y0 + b.y1)/2 - text->h/w->f->u/2, CA_CENTER,
            CHART_SMALL);
}

// The next of the texts at links' ends beside box on that p to q goes
// through past t.
static BoxGap boxtailgap(Diagram *d, BoxLayout *l, i32 on, ChartPt p, ChartPt q, f32 t, f32 u)
{
    BoxGap r = {1, 1};
    for (i32 i = 0; i < 2*d->nlinks; i++) {
        DgLines *text = l->tails + i;
        BoxLink *b    = d->links + i/2;
        if (text->n && l->g.links[i/2].npts && (i&1 ? b->to : b->from)==on) {
            ChartPt m = l->tailat[i];
            f32     x = text->w/u/2 + 2;
            f32     y = text->h/u/2;
            DgBox   c = {m.x - x, m.y - y, m.x + x, m.y + y, 0};
            BoxGap  g = boxgap(&c, 1, p, q, t);
            r = g.t0<r.t0 ? g : r;
        }
    }
    return r;
}

// A dotted line from a note to what it is beside, across the page or not:
// from where the note is nearest to the middle of that, so mostly straight,
// to its outline, or to the middle of a side that slants. It isn't drawn
// through the texts there.
static void boxdrawstring(DgDraw *w, Diagram *d, BoxLayout *l, i32 note, b32 by)
{
    i32     on    = d->notes[note].on;
    b32     slant = on>=0 && l->g.nodes[on].noutline;
    DgBox   b     = l->noteat[note];
    DgBox   to    = boxplace(&l->g, on);
    f32     lo    = by ? to.y0 : to.x0;
    f32     hi    = by ? to.y1 : to.x1;
    f32     mid   = (lo + hi)/2;
    f32     beg   = dgmax(dgmin(mid, (by ? b.y1 : b.x1) - 5), (by ? b.y0 : b.x0) + 5);
    f32     end   = slant ? mid : dgmax(dgmin(beg, hi - 4), dgmin(lo + 4, mid));
    ChartPt p     = by ? ChartPt{b.x0>=to.x1 ? b.x0 : b.x1, beg} : ChartPt{beg, b.y0>=to.y1 ? b.y0 : b.y1};
    ChartPt q     = by ? ChartPt{b.x0>=to.x1 ? to.x1 : to.x0, end} : ChartPt{end, b.y0>=to.y1 ? to.y1 : to.y0};
    f32     dx    = q.x - p.x;
    f32     dy    = q.y - p.y;
    for (BoxGap c = {}; c.t1 < 1;) {
        f32 t = c.t1;
        c = boxtailgap(d, l, on, p, q, t, w->f->u);
        if (c.t0 > t) {
            dgseg(w, dgpaint(CP_DIM), p.x + dx*t, p.y + dy*t, p.x + dx*c.t0, p.y + dy*c.t0, 1.2f, 1);
        }
    }
}

static void boxdrawbox(DgDraw *w, BoxNode *b, GraphNode *n, DgLines *text)
{
    f32        u    = w->f->u;
    f32        x    = (f32)n->x;
    f32        y    = (f32)n->y;
    f32        rx   = (f32)n->w/2;
    f32        ry   = (f32)n->h/2;
    DgTint     t    = b->look.tint;
    ChartPaint fill = t.ok ? dgpaint(CP_RGB, 0.18f, t.rgb) : dgpaint(CP_DIM, 0.12f);
    ChartPaint edge = t.ok ? dgpaint(CP_HUE, 1, t.rgb) : dgpaint(CP_DIM);
    f32        line = b->look.heavy ? 2.4f : 1;
    b32        dash = b->look.dashed;
    b32        rect = b->shape==BXS_RECT || b->shape==BXS_ROUND || b->shape==BXS_STADIUM ||
                      b->shape==BXS_FRAMED;
    f32        dy   = 0;  // how far its text is off its middle
    f32        dx   = 0;
    if (b->shape==BXS_DOT || b->shape==BXS_STOP) {
        dgcircle(w, edge, x, y, b->shape==BXS_DOT ? rx : rx - 4, 0);
        if (b->shape == BXS_STOP) {
            dgcircle(w, edge, x, y, rx, line);
        }
        return;
    } else if (b->shape == BXS_BAR) {
        dgrect(w, edge, x - rx, y - ry, x + rx, y + ry, 2, 0);
        return;
    } else if (b->shape==BXS_CIRCLE || b->shape==BXS_RING) {
        dgcircle(w, fill, x, y, rx, 0);
    } else if (rect) {
        f32 round = b->shape==BXS_ROUND ? 7 : b->shape==BXS_STADIUM ? dgmin(rx, ry) : 2;
        dgrect(w, fill, x - rx, y - ry, x + rx, y + ry, round, 0);
        if (!dash) {
            dgrect(w, edge, x - rx, y - ry, x + rx, y + ry, round, line);
        }
    }
    if (b->shape!=BXS_BARE && (dash || !rect)) {
        BoxPts o = boxshape(w, b->shape, n);
        if (!rect && b->shape!=BXS_CIRCLE && b->shape!=BXS_RING) {
            boxdrawpts(w, CI_POLY, fill, o, x, y, 0, 0);
        }
        if (dash) {
            boxdrawpts(w, CI_PATH, edge, o, x, y, line, 4);
        } else if (b->shape==BXS_CIRCLE || b->shape==BXS_RING) {
            dgcircle(w, edge, x, y, rx, line);
        } else {
            boxdrawpts(w, CI_POLY, edge, o, x, y, line, 0);
        }
    }
    switch (b->shape) {
    case BXS_RING:
        dgcircle(w, edge, x, y, rx - 4, line);
        break;
    case BXS_FRAMED:
        dgseg(w, edge, x - rx + BX_SIDE, y - ry, x - rx + BX_SIDE, y + ry, line, 0);
        dgseg(w, edge, x + rx - BX_SIDE, y - ry, x + rx - BX_SIDE, y + ry, line, 0);
        break;
    case BXS_CYLINDER: {  // the front of its lid
        BoxPts o = {};
        o.p = w->shape;
        boxarc(&o, 0, BX_LID - ry, rx, BX_LID, 1, 2, 12);
        boxdrawpts(w, CI_PATH, edge, o, x, y, line, 0);
        dy = BX_LID;
    } break;
    case BXS_FLAG:
        dx = BX_SIDE/2;
        break;
    }
    dglines(w, dgpaint(CP_TEXT), text, x + dx, y + dy - text->h/u/2, CA_CENTER, CHART_TEXT);
}

// The whole, from what is behind to what is in front. As in a sequence,
// titles are dim but in a diagram with colored areas.
static void boxdraw(DgDraw *w, Diagram *d, BoxLayout *l)
{
    f32 u     = w->f->u;
    b32 color = 0;
    for (i32 i = 0; i < d->ngroups; i++) {
        color |= d->groups[i].look.tint.ok;
    }
    for (i32 i = 0; i < d->ngroups; i++) {
        BoxLook     k = d->groups[i].look;
        GraphGroup *g = l->g.groups + i;
        f32         h = k.heavy ? 2.4f : 1;
        dgrect(w, dgfill(k.tint), (f32)g->x0, (f32)g->y0, (f32)g->x1, (f32)g->y1, 4, 0);
        if (k.dashed) {
            ChartPt p[] = {{(f32)g->x0, (f32)g->y0}, {(f32)g->x1, (f32)g->y0},
                           {(f32)g->x1, (f32)g->y1}, {(f32)g->x0, (f32)g->y1}};
            boxdrawpts(w, CI_PATH, dgedge(k.tint), {p, countof(p)}, 0, 0, h, 4);
        } else {
            dgrect(w, dgedge(k.tint), (f32)g->x0, (f32)g->y0, (f32)g->x1, (f32)g->y1, 4, h);
        }
    }
    for (i32 i = 0; i < d->nlinks; i++) {
        GraphLink *g = l->g.links + i;
        DgLines   *t = l->links + i;
        f32        x = (f32)g->labelx;
        f32        y = (f32)g->labely;
        DgBox      b = {x - t->w/u/2 - 3, y - t->h/u/2 - 1, x + t->w/u/2 + 3, y + t->h/u/2 + 1, 0};
        i32        n = 0;
        DgBox      all = boxreach(g);
        for (i32 k = -1; k < l->ncovers; k++) {  // those it can meet
            DgBox c = k<0 ? b : l->covers[k];
            l->near[n] = c;
            n += k<0 ? t->n>0 : boxmeet(c, all);
        }
        boxdrawlink(w, d->links + i, g, l->near, n);
    }
    for (i32 i = 0; i < d->nnotes; i++) {
        i32 on = d->notes[i].on;
        b32 by = !l->flows[1 + (on<0 ? d->groups[~on].parent : d->nodes[on].group)];
        boxdrawstring(w, d, l, i, by);
    }
    for (i32 i = 0; i < d->nnodes; i++) {
        BoxNode *b = d->nodes + i;
        if (b->shape == BXS_TABLE) {
            boxdrawtable(w, b, l->g.nodes + i, l->tables + i, l->nodes + i, l->above + i);
        } else if (b->shape == BXS_NOTE) {
            boxdrawnote(w, boxplace(&l->g, i), b->look.tint, l->nodes + i);
        } else {
            boxdrawbox(w, b, l->g.nodes + i, l->nodes + i);
        }
    }
    for (i32 i = 0; i < d->nnotes; i++) {
        boxdrawnote(w, l->noteat[i], {}, l->notes + i);
    }
    for (i32 i = 0; i < d->ngroups; i++) {
        GraphGroup *g = l->g.groups + i;
        dglines(w, dgpaint(color ? CP_TEXT : CP_DIM), l->groups + i,
                (f32)g->titlex + (f32)g->titlew/2, (f32)g->titley, CA_CENTER, CHART_SMALL);
    }
    for (i32 i = 0; i < d->nlinks; i++) {
        GraphLink *g = l->g.links + i;
        dglines(w, dgpaint(CP_TEXT), l->links + i, (f32)g->labelx,
                (f32)g->labely - l->links[i].h/u/2, CA_CENTER, CHART_SMALL);
        for (i32 k = 2*i; k < 2*i+2; k++) {
            ChartPt at = l->tailat[k];
            dglines(w, dgpaint(CP_TEXT), l->tails + k, at.x, at.y - l->tails[k].h/u/2, CA_CENTER, CHART_SMALL);
        }
    }
}


// Mindmaps
//
// The topics under another stand in a column at its right, around its
// middle. Each has a part of the height for itself and all that are under
// it, and the links to those leave it as one.

enum : i32 {
    MD_ALONG  = 28,   // from a topic to those under it
    MD_TURN   = 12,   //   and to where its links turn
    MD_CORNER = 6,
    MD_LINES  = 4,    // between topics that are just their text
    MD_NEXT   = 8,    //   others with none under them
    MD_APART  = 12,   //   and all others
    MD_WRAP   = 220,  // how wide its text may be
    MD_ROUND  = 120,  //   and that in a circle
};

struct MindBox {
    DgLines text;
    i32     x, y;   // its left, and its middle
    i32     w, h;
    i32     gap;    // over it, if it isn't the first in its column
    i32     top;    // of its part of the height
    i32     high;   //   and how much that is
    i32     kids;   // what those under it take of that
    i32     at;     //   where the next of them begins
    i32     first;  //   and which are the first and the last, or -1
    i32     last;
};

struct MindLayout {
    MindBox *boxes;
    i32      w, h;
    b32      any;  // the same for any greater width
    b32      ok;   // no topic is too large
};

static iz mindroom(Diagram *d)  // that mindlayout takes at most
{
    iz each = sizeof(MindBox) + sizeof(DgLines);
    return d->nmind*each + (2*d->textlen + 16*((iz)d->nmind + 1))*(iz)sizeof(Str) + 256;
}

static i32 mindfont(MindNode *n)
{
    return !n->depth ? CHART_BOLD : n->depth==1 ? CHART_TEXT : CHART_SMALL;
}

static b32 mindbare(MindNode *n)  // just its text
{
    return n->shape==BXS_BARE && !n->inner && n->depth;
}

// Text in the smallest circle it fits, unless it is too long to look for that.
static DgLines mindround(Arena *a, DgFont *f, Str s, i32 font)
{
    i32 best = MD_ROUND;
    f32 size = 1e9f;
    for (i32 wrap = MD_ROUND; wrap>=MD_ROUND/3 && s.len<1000; wrap -= MD_ROUND/6) {
        Arena   t = *a;
        DgLines l = dgwrap(&t, f, s, font, (f32)wrap*f->u, 1);
        f32     r = (f32)pdflen(l.w, l.h);
        best = r < size ? wrap : best;
        size = dgmin(r, size);
    }
    return dgwrap(a, f, s, font, (f32)best*f->u, 1);
}

// With text as wide as wrap, or where no others are under a topic as wide
// as what is left of width there, if that is more. The circles' is as it is.
static MindLayout mindlayout(Arena *a, DgFont *f, Diagram *d, DgLines *round, i32 wrap, f32 width)
{
    MindLayout r = {};
    f32        u = f->u;
    MindBox   *b = r.boxes = alloc<MindBox>(a, d->nmind);
    i32        root = -1;  // the last one
    r.ok = 1;
    for (i32 i = 0; i < d->nmind; i++) {
        MindNode *n     = d->mind + i;
        b32       bare  = mindbare(n);
        b32       ring  = n->shape == BXS_CIRCLE;
        b32       last  = !n->inner && (bare || n->shape==BXS_RECT || n->shape==BXS_ROUND);
        f32       sides = bare ? 8 : 18;
        i32       up    = n->parent;
        b[i].x = up<0 ? 0 : b[up].x + b[up].w + MD_ALONG;
        f32 left = last ? dgmin(width - (f32)b[i].x - sides - 2, (f32)MD_WRAP) : 0;
        b[i].text  = ring ? round[i] :
                            dgwrap(a, f, n->label, mindfont(n), dgmax((f32)wrap, left)*u, 1);
        b[i].w     = boxunits(b[i].text.w + sides*u, u);
        b[i].h     = boxunits(b[i].text.h + (bare ? 2 : 8)*u, u);
        if (ring) {
            b[i].w = b[i].h = boxunits((f32)pdflen(b[i].text.w, b[i].text.h) + 14*u, u);
        } else if (n->shape == BXS_HEXAGON) {
            b[i].w += b[i].h/2;
        } else if (n->shape == BXS_STADIUM) {  // as boxsize has it
            f64 h = b[i].h;
            f64 t = b[i].text.h/u;
            b[i].w = boxunits(b[i].text.w + (18 + (f32)(h - pdfsqrt(h*h - t*t)))*u, u);
        }
        b[i].first = -1;
        b[i].last  = -1;
        r.ok      &= b[i].w<GR_SIZEMAX && b[i].h<GR_SIZEMAX;
        r.w        = grmax(r.w, b[i].x + b[i].w);
        i32 before = up<0 ? root : b[up].last;
        if (before >= 0) {
            MindNode *o = d->mind + before;
            b[i].gap = up<0 || n->inner || o->inner ? (i32)MD_APART :
                       bare && mindbare(o)          ? (i32)MD_LINES : (i32)MD_NEXT;
        }
        root = up<0 ? i : root;
        if (up >= 0) {
            b[up].first = b[up].first<0 ? i : b[up].first;
            b[up].last  = i;
        }
    }

    // Those under one come after it: from the last one back all that they
    // take is known, then from the first one on where they begin
    for (i32 i = d->nmind-1; i >= 0; i--) {
        i32 up = d->mind[i].parent;
        b[i].high = grmax(b[i].h, b[i].kids);
        if (up >= 0) {
            b[up].kids += b[i].gap + b[i].high;
        }
    }
    for (i32 i = 0; i < d->nmind; i++) {
        i32  up = d->mind[i].parent;
        i32 *at = up<0 ? &r.h : &b[up].at;
        b[i].top = *at + b[i].gap;
        b[i].at  = b[i].top + (b[i].high - b[i].kids)/2;
        *at      = b[i].top + b[i].high;
    }
    for (i32 i = d->nmind-1; i >= 0; i--) {
        i32 half = b[i].h/2;
        i32 mid  = b[i].first<0 ? b[i].top + b[i].high/2 : (b[b[i].first].y + b[b[i].last].y)/2;
        b[i].y = grmin(grmax(mid, b[i].top + half), b[i].top + b[i].high - half);
    }
    return r;
}

// With text as wide as lets it fit in width; any width if that is 0. If it
// is wider even with the narrowest it is drawn smaller, and the topics with
// none under them are as wide as it leaves them room.
static MindLayout mindbest(Arena *a, DgFont *f, Diagram *d, f32 width)
{
    static i32 const wraps[] = {MD_WRAP, 170, 135, 110, 90, 70};
    MindLayout r     = {};
    DgLines   *round = alloc<DgLines>(a, d->nmind);
    for (i32 i = 0; i < d->nmind; i++) {
        MindNode *n = d->mind + i;
        round[i] = n->shape==BXS_CIRCLE ? mindround(a, f, n->label, mindfont(n)) : DgLines{};
    }
    byte *save = a->beg;
    for (i32 i = 0; i<countof(wraps) && (!i || (r.ok && width>0 && (f32)r.w>width)); i++) {
        a->beg = save;
        r      = mindlayout(a, f, d, round, wraps[i], width);
        r.any  = !i;
    }
    if (r.ok && width>0 && (f32)r.w>width) {  // drawn smaller, it is as wide as that
        a->beg = save;
        r      = mindlayout(a, f, d, round, wraps[countof(wraps)-1], (f32)r.w);
    }
    return r;
}

// The link from a topic, whose right end's middle is x, y, to one under it.
static void minddrawlink(DgDraw *w, ChartPaint p, f32 x, f32 y, f32 x1, f32 y1)
{
    BoxPts r    = {};
    f32    turn = x + (f32)MD_TURN;
    f32    c    = dgmin((f32)MD_CORNER, (y1<y ? y - y1 : y1 - y)/2);
    i32    up   = y1 < y;
    r.p = w->shape;
    r.p[r.n++] = {x, y};
    if (c > 0) {
        boxarc(&r, turn - c, up ? y - c : y + c, c, c, up ? 2 : 0, up ? -1 : 1, 4);
        boxarc(&r, turn + c, up ? y1 + c : y1 - c, c, c, 3, up ? 1 : -1, 4);
    }
    r.p[r.n++] = {x1, y1};
    dgpath(w, CI_PATH, p, r.p, r.n, 1.2f);
}

static ChartPaint mindpaint(MindNode *n, f32 opacity)  // its branch's color
{
    ChartPaint r = dgpaint(n->branch<0 ? CP_DIM : CP_SERIES, opacity);
    r.index = n->branch<0 ? 0 : n->branch;
    return r;
}

static void minddrawbox(DgDraw *w, MindNode *n, MindBox *b)
{
    f32        x    = (f32)b->x;
    f32        y    = (f32)b->y;
    f32        r    = (f32)b->h/2;
    f32        x1   = x + (f32)b->w;
    ChartPaint fill = mindpaint(n, n->branch<0 ? 0.12f : 0.18f);
    ChartPaint edge = mindpaint(n, 1);
    b32        line = n->shape!=BXS_BARE || !n->depth;
    b32        bare = mindbare(n);
    if (n->shape == BXS_CIRCLE) {
        dgcircle(w, fill, x + r, y, r, 0);
        dgcircle(w, edge, x + r, y, r, 1);
    } else if (n->shape == BXS_HEXAGON) {
        ChartPt p[] = {{x + r/2, y - r}, {x1 - r/2, y - r}, {x1, y}, {x1 - r/2, y + r}, {x + r/2, y + r}, {x, y}};
        boxdrawpts(w, CI_POLY, fill, {p, countof(p)}, 0, 0, 0, 0);
        boxdrawpts(w, CI_POLY, edge, {p, countof(p)}, 0, 0, 1, 0);
    } else if (!bare) {
        f32 round = n->shape==BXS_STADIUM ? r : n->shape==BXS_RECT ? 2 : 7;
        dgrect(w, fill, x, y - r, x1, y + r, round, 0);
        if (line) {
            dgrect(w, edge, x, y - r, x1, y + r, round, 1);
        }
    }
    dglines(w, dgpaint(CP_TEXT), &b->text, bare ? x + 5 : (x + x1)/2, y - b->text.h/w->f->u/2,
            bare ? CA_LEFT : CA_CENTER, mindfont(n));
}

static void minddraw(DgDraw *w, Diagram *d, MindLayout *l)
{
    for (i32 i = 0; i < d->nmind; i++) {
        MindNode *n = d->mind + i;
        MindBox  *b = l->boxes + i;
        if (n->parent >= 0) {
            MindBox *up = l->boxes + n->parent;
            ChartPaint p = n->depth==1 ? dgpaint(CP_DIM) : mindpaint(n, 1);
            minddrawlink(w, p, (f32)(up->x + up->w), (f32)up->y, (f32)b->x, (f32)b->y);
        }
    }
    for (i32 i = 0; i < d->nmind; i++) {
        minddrawbox(w, d->mind + i, l->boxes + i);
    }
}


// Sankey diagrams
//
// sankey.cpp has how high everything is and where, from the top down. The
// columns are as far apart as the labels between them ask for: those of the
// first one are at its left, and all others at the right of their nodes, on
// the ribbons that leave there. Where there is more room to fill, they are
// farther apart, and all is higher.

enum : i32 {
    SY_BAR    = 10,   // a node's width
    SY_TEXT   = 6,    // from there to its label
    SY_FAR    = 130,  // from a column to the next, or more if they are few
    SY_FARALL = 520,  //   so that they are about so far in all
    SY_FARMAX = 240,  //   each at most, and as much more where there is room
    SY_CLEAR  = 50,   //   and what of that is past a label
    SY_NEAR   = 64,   // both where room is short, at least
    SY_CUT    = 26,
    SY_HIGH   = 240,  // what the nodes of the fullest column add up to
    SY_EACH   = 10,   //   or more if they are many, so much each,
    SY_HIGHER = 960,  //   or to fill what room there is, at most
    SY_MANY   = 16,   // nodes a column, or values are beside names, not below
    SY_STEPS  = 24000000,  // one layout may take
};

struct SankeyLabel {
    DgLines name;
    DgLines value;
    i32     gap;   // between them side by side
    i32     w, h;
};

struct SankeyLayout {
    SkGraph      g;
    SankeyLabel *labels;  // a node's
    i32         *x;       // a column's left
    i32         *order;   // of flows, the highest first
    i32          most;    // nodes a column has
    i32          w, h;
    i32          least;   // as high as it would be with no height to fill
    b32          any;     // the same for any greater width
    b32          ok;
};

static iz sankeyroom(Diagram *d)  // that sankeyplan keeps at most
{
    Sankey *s = d->sankey;
    return s->nnodes*(iz)(sizeof(SankeyLabel) + sizeof(SkNode) + 6*sizeof(i32)) +
           s->nflows*(iz)(sizeof(SkFlow) + 2*sizeof(i32)) +
           (2*d->textlen + 32*((iz)s->nnodes + 1))*(iz)sizeof(Str) + 256;
}

static f32 sankeyy(i32 y) { return (f32)y/(f32)SK_ONE; }

// From a column whose labels are wide to the next, with room to spare or at
// least.
static i32 sankeygap(Sankey *s, i32 col, i32 wide, b32 spare)
{
    i32 far  = grmin(grmax(SY_FARALL/(s->ncols-1), SY_FAR), SY_FARMAX);
    i32 text = col ? SY_TEXT + wide : 0;
    return spare ? grmax(far, text + SY_CLEAR) : grmax(SY_NEAR, text + SY_CUT);
}

// The labels, and where the columns are: as with room to spare, or if that is
// more than width, if there is one, nearer each other, with labels wrapped
// sooner, as far as it takes. Even so it may be wider. To fill a width, they
// are farther apart where that leaves room.
static void sankeyacross(Arena *a, DgFont *f, Sankey *s, SankeyLayout *r, i32 width, b32 fill)
{
    static i32 const wraps[] = {150, 120, 96, 80, 64};
    f32   u    = f->u;
    i32   n    = s->ncols - 1;  // from one to the next
    i32  *wide = alloc<i32>(a, s->ncols);
    byte *save = a->beg;
    i32   most = 0;
    i32   rest = 0;   // what is left to share
    i32   ask  = 0;   //   by those that ask for so much
    for (i32 k = 0; k < s->nnodes; k++) {
        r->most = grmax(r->most, ++wide[s->nodes[k].col]);
    }
    for (i32 i = 0; i < countof(wraps); i++) {
        a->beg = save;
        for (i32 c = 0; c <= n; c++) {
            wide[c] = 0;
        }
        for (i32 k = 0; k < s->nnodes; k++) {
            SankeyNode  *o = s->nodes + k;
            SankeyLabel *l = r->labels + k;
            l->name  = dgwrap(a, f, o->label, CHART_SMALLBOLD, (f32)wraps[i]*u, 1);
            l->value = dgwrap(a, f, o->value, CHART_SMALL, (f32)wraps[i]*u);
            l->gap   = r->most>SY_MANY && l->value.n ? SY_TEXT : 0;
            l->w     = l->gap ? boxunits(l->name.w + l->value.w, u) + l->gap :
                                boxunits(dgmax(l->name.w, l->value.w), u);
            l->h     = boxunits(l->gap ? dgmax(l->name.h, l->value.h) : l->name.h + l->value.h, u);
            wide[o->col] = grmax(wide[o->col], l->w);
        }
        i32 least = wide[0] + wide[n] + 2*SY_TEXT + (n + 1)*SY_BAR;
        most = least;
        for (i32 c = 0; c < n; c++) {
            most  += sankeygap(s, c, wide[c], 1);
            least += sankeygap(s, c, wide[c], 0);
        }
        r->any = !i && (width<=0 || most<=width);
        ask    = most - least;
        rest   = r->any ? ask : grmin(grmax(width - least, 0), ask);
        if (r->any || least<=width) {
            break;
        }
    }
    i32 more = fill && width>most ? grmin((width - most)/n, SY_FARMAX) : 0;
    i32 x    = wide[0] + SY_TEXT;
    for (i32 c = 0; c <= n; c++) {
        r->x[c] = x;
        x += SY_BAR;
        if (c < n) {
            i32 lo  = sankeygap(s, c, wide[c], 0);
            i32 its = sankeygap(s, c, wide[c], 1) - lo;
            i32 get = ask>0 ? (i32)((i64)its*rest/ask) : 0;
            x    += lo + get + more;
            ask  -= its;
            rest -= get;
        }
    }
    r->w = x + SY_TEXT + wide[n];
}

// At most as wide as width if that can be, any if it is 0. With a height, it
// is made to fill both, as far as it may grow. order: SkGraph.order.
static SankeyLayout sankeylayout(Arena *a, DgFont *f, Diagram *d, i32 width, i32 height, i32 *order)
{
    SankeyLayout r = {};
    Sankey      *s = d->sankey;
    r.labels = alloc<SankeyLabel>(a, s->nnodes);
    r.x      = alloc<i32>(a, s->ncols);
    r.order  = alloc<i32>(a, s->nflows);
    sankeyacross(a, f, s, &r, width, height>0);
    r.g.nodes  = alloc<SkNode>(a, s->nnodes);
    r.g.flows  = alloc<SkFlow>(a, s->nflows);
    r.g.nnodes = s->nnodes;
    r.g.nflows = s->nflows;
    r.g.ncols  = s->ncols;
    r.g.bars   = grmin(grmax(SY_HIGH, SY_EACH*r.most), SY_HIGHER)*SK_ONE;
    r.g.most   = (i32)SY_HIGHER*SK_ONE;
    r.g.fill   = height*SK_ONE;
    r.g.bend   = (r.x[s->ncols-1] - r.x[0])/(s->ncols - 1)*3/4 * SK_ONE;
    r.g.steps  = SY_STEPS;
    r.g.order  = order;
    for (i32 i = 0; i < s->nnodes; i++) {
        r.g.nodes[i].label = r.labels[i].h*SK_ONE;
        r.g.nodes[i].col   = s->nodes[i].col;
    }
    for (i32 i = 0; i < s->nflows; i++) {
        r.g.flows[i].from = s->flows[i].from;
        r.g.flows[i].to   = s->flows[i].to;
        r.g.flows[i].v    = s->flows[i].v;
    }
    r.ok    = sklayout(*a, &r.g);
    r.h     = (r.g.h + SK_ONE-1)/SK_ONE;
    r.least = (r.g.least + SK_ONE-1)/SK_ONE;
    for (i32 i = 0; i < s->nflows; i++) {
        i32 k = i;
        for (; k && r.g.flows[r.order[k-1]].h<r.g.flows[i].h; k--) {
            r.order[k] = r.order[k-1];
        }
        r.order[k] = i;
    }
    return r;
}

static ChartPaint sankeypaint(Sankey *s, i32 node, f32 opacity)
{
    SankeyNode *n = s->nodes + node;
    if (n->tint.ok || n->gray) {
        return dgpaint(n->gray ? (i32)CP_DIM : (i32)CP_HUE, opacity, n->tint.rgb);
    }
    ChartPaint r = dgpaint(CP_SERIES, opacity);
    r.index = node;
    return r;
}

// A flow's ribbon, its ends under its nodes.
static ChartItem *sankeyband(DgDraw *w, Sankey *s, SankeyLayout *l, i32 flow)
{
    SkFlow    *f       = l->g.flows + flow;
    f32        thin    = dgmax(1 - sankeyy(f->h)/3, 0);
    f32        opacity = 0.45f + 0.35f*thin;
    i32        c0      = l->g.nodes[f->from].col;
    i32        c1      = l->g.nodes[f->to].col;
    ChartPaint from    = sankeypaint(s, s->color==SKC_TO ? f->to : f->from, opacity);
    ChartPaint to      = sankeypaint(s, s->color==SKC_FROM ? f->from : f->to, opacity);
    ChartPaint all     = dgpaint(s->tint.ok ? (i32)CP_HUE : (i32)CP_DIM, opacity, s->tint.rgb);
    ChartItem *it      = dgitem(w, CI_BAND, s->color==SKC_ALL ? all : from);
    ChartPt    p[]     = {
        {(f32)(l->x[c0] + SY_BAR - 1), sankeyy(f->y0)},
        {(f32)l->x[c0+1],              sankeyy(f->pass)},
        {(f32)(l->x[c1-1] + SY_BAR),   sankeyy(f->pass)},
        {(f32)(l->x[c1] + 1),          sankeyy(f->y1)},
    };
    it->last = s->color==SKC_ALL ? all : to;
    it->r1   = sankeyy(f->h)*w->at;
    dgpoints(w, it, countof(p));
    for (i32 i = 0; i<countof(p) && it->pts; i++) {
        if (c1-c0>1 || !(i%3)) {
            it->pts[it->npts++] = {dgx(w, p[i].x), dgy(w, p[i].y)};
        }
    }
    return it;
}

// If there may be a ribbon, as the first hits are, in a box between two
// columns.
static b32 sankeyunder(DgDraw *w, i32 nbands, f32 x0, f32 y0, f32 x1, f32 y1)
{
    b32 r = !w->keep;
    for (i32 i = 0; i<nbands && !r; i++) {
        ChartItem *it = w->b.items + w->b.hits[i].item;
        if (it->npts && it->pts[0].x<=dgx(w, x0) && it->pts[it->npts-1].x>=dgx(w, x1)) {
            f32 a = (f32)chartbandy(it, dgx(w, x0));  // up or down all the way
            f32 b = (f32)chartbandy(it, dgx(w, x1));
            r = dgmin(a, b)<dgy(w, y1) && dgmax(a, b)+it->r1>dgy(w, y0);
        }
    }
    return r;
}

static void sankeydraw(DgDraw *w, Diagram *d, SankeyLayout *l)
{
    Sankey *s    = d->sankey;
    i32     last = s->ncols - 1;
    for (i32 i = 0; i < s->nflows; i++) {
        i32        flow = l->order[i];
        ChartItem *it   = sankeyband(w, s, l, flow);
        ChartHit  *hit  = cshit(&w->b, CH_BAND, csindex(&w->b, it));
        hit->tip = s->flows[flow].tip;
        if (it->pts) {
            f64 x = ((f64)it->pts[0].x + it->pts[it->npts-1].x)/2;
            hit->x0 = chartf32(x);
            hit->y0 = chartf32(chartbandy(it, x) + it->r1/2);
        }
    }
    for (i32 i = 0; i < s->nnodes; i++) {
        SkNode    *n   = l->g.nodes + i;
        ChartPaint p   = sankeypaint(s, i, 1);
        f32        x   = (f32)l->x[n->col];
        f32        y   = sankeyy(n->y);
        ChartItem *it  = dgrect(w, p, x, y, x + (f32)SY_BAR, y + sankeyy(n->h), 0, 0);
        ChartHit  *hit = cshit(&w->b, CH_BOX, csindex(&w->b, it));
        hit->x0  = it->x0;
        hit->y0  = it->y0;
        hit->x1  = it->x1;
        hit->y1  = it->y1;
        hit->tip = s->nodes[i].tip;
    }
    for (i32 i = 0; i < s->nnodes; i++) {
        SkNode      *n     = l->g.nodes + i;
        SankeyLabel *t     = l->labels + i;
        b32          first = !n->col;
        i32          align = first ? CA_RIGHT : CA_LEFT;
        f32          u     = w->f->u;
        f32          x     = (f32)(first ? l->x[0] - SY_TEXT : l->x[n->col] + SY_BAR + SY_TEXT);
        f32          mid   = sankeyy(n->y) + sankeyy(n->h)/2;
        f32          y     = mid - (t->name.h + (t->gap ? 0 : t->value.h))/u/2;
        f32          vx    = x;
        f32          vy    = y + t->name.h/u;
        f32          x1    = x + (f32)t->w;
        f32          half  = (f32)t->h/2;
        if (!first && n->col<last && sankeyunder(w, s->nflows, x, mid - half, x1, mid + half)) {
            dgrect(w, dgpaint(CP_BG, 0.75f), x - 3, mid - half - 1, x1 + 3, mid + half + 1, 3, 0);
        }
        if (t->gap) {
            vy  = mid - t->value.h/u/2;
            vx += first ? 0 : t->name.w/u + (f32)t->gap;
            x  -= first ? t->value.w/u + (f32)t->gap : 0;
        }
        dglines(w, dgpaint(CP_TEXT), &t->name,  x,  y,  align, CHART_SMALLBOLD);
        dglines(w, dgpaint(CP_TEXT), &t->value, vx, vy, align, CHART_SMALL);
    }
}


// Git graphs drawn
//
// From left to right a branch is a row, the first one on top. Its commits'
// texts are over them and all others' under theirs, so between two rows are
// the texts of the upper one, unless that is the first, and under those the
// names of branches, each right of where its line turns into its row. One
// walk along the commits places all of it: each is as far left as what was
// before it lets it be, in the bands that its mark, its texts and its lines
// go through: over a row's line, on it, under it, and from there to the next
// row. So nothing can meet anything else. How loose it is is a number, the
// largest that lets it fit.
//
// What takes more room than there is becomes a log, as are those that go up
// or down the page: a lane for each branch at the left, a row for each
// commit and for where each branch begins, and all text right of the lanes.

static f32 const GG_CURVE   = 9;    // a corner's radius
static f32 const GG_INTO    = 10;   // from where a merge's other line turns to it to its mark
static f32 const GG_HEAD    = 13;   //   and one with a head,
static f32 const GG_WIDE    = 3.6f; //   half as wide as that is
static f32 const GG_CLEAR   = 4;    // from a line to a text
static f32 const GG_APART   = 8;    // between texts
static f32 const GG_PAST    = 6;    // between lines up or down
static f32 const GG_BESIDE  = 5;    //   that are the same commit's
static f32 const GG_TRACK   = 7;    // between cherry-picks' lines
static f32 const GG_ROW     = 46;   // between rows, at least
static f32 const GG_NEAR    = 16;   // texts of two rows less apart are one over the other
static f32 const GG_WORD    = 110;  // a word that wide is kept whole
static f32 const GG_TIGHT   = 58;   // the widest a label may be if all is tight,
static f32 const GG_LOOSE   = 124;  //   or if there is room
static f32 const GG_SPREAD  = 248;  //   or if there is much beside it and it is long
static f32 const GG_SPLIT   = 110;  // and a branch's name
static f32 const GG_NAME    = 190;
static f32 const GG_SHORT   = 60;   // an id is in its mark if it is so short,
static f32 const GG_INSIDE  = 80;   //   or this, where most are shorter
static f32 const GG_NARROW  = 30;   //   and in a log if all are so
static f32 const GG_ICON    = 13;   // what a cross or cherries take before it
static f32 const GG_EVENT   = 22;   // a log's row, at least
static f32 const GG_LANE    = 20;   //   from a lane to the next,
static f32 const GG_STUB    = 15.4f; //  how far a branch without commits goes on,
static f32 const GG_COLUMN  = 480;  //   and how wide its text may be
static f32 const GG_LEAST   = 0.9f; // drawn smaller, it is a log

enum : i32 {
    GG_LINES = 3,  // a label has more: it takes what room is beside it
    GG_LANES = 8,  // with more, any branch gives its lane up at its end
};

enum : i32 { GGB_OVER, GGB_ON, GGB_UNDER, GGB_N };  // a row's bands

struct GgBand {    // as far as the walk is
    f32 text;      // where the last text in it ends
    f32 line;      // where the last line through it is
    f32 aside;     // that text's end if it isn't centered on its commit: no
                   //   other commit is over it, whose text it would seem to be
    i32 open;      // the side of a mark that has the last label or tags, or -1
};

struct GgLine {    // a line of a commit's up or down
    i32 from, to;  // the bands it goes through
    f32 dx;        // from the commit's middle
    f32 wide;      // half as wide as its head, if it has one
    i32 next;      // another one of it, or -1
    b32 down;
    i32 gap;       // it ends in the tracks after that row, or -1
    f32 x;         // where it is, once it is placed,
    i32 last;      //   and the last one before it that ends there so, or -1
};

struct GgSide {    // over a commit, or under it
    b32 tags;      // its tags are there
    b32 label;     // and its id and message
    b32 start;     // a branch's line begins there
    f32 past;      // its own last line there, or far left
    f32 x0, x1;    // the texts, from the commit's middle
    f32 h;
    b32 mid;       // they are centered on it
    f32 lo, hi;    // as far as they could go, on the page
};

struct GgMark {    // a commit, placed
    f32     x, y;
    f32     w, h;     // half its mark's width and height
    DgLines id;       // in that
    Str     said[2];  // its id or what a log has for it, if beside it, and its message
    DgLines text[2];  //   wrapped
    b32     dim;      // that is no message, but the id of what it was picked from
    GgSide  side[2];
    i32     lines;    // the first of them, or -1
    i32     starts;   // the first branch that begins here, or -1
    b32     down;     // a cherry-pick's line comes from over it
    i32     gap;      //   out of the tracks after that lane
    i32     track;    //   from the nearest to its own lane
    f32     out, in;  //   beside its two commits' middles
    f32     tx, ty;   // where its texts are: their left or middle, and top
    f32     hang;     //   its message beside what is before it, not under it
    b32     mid;
};

struct GgLane {    // a branch, placed
    i32     lane;     // its row, or in a log its lane
    i32     from;     // when it needs that, in half steps
    i32     till;
    i32     next;     // another one that begins at the same commit, or -1
    b32     bare;     // all it has is a name
    DgLines name;
    f32     x, y;     // the name's left and middle
    f32     w, h;
    f32     end;      // of the line of one without commits
    f32     at;       // as far as its line is drawn
};

struct GgTag {
    DgLines t;
    f32     x, y, w, h;
};

struct GgGap {     // after a row or a lane, where cherry-picks' lines are
    f32 at;        // the first one
    i32 n[2];      // how many are next to it, and next to the one after it
    i32 ends[2];   // the last line that ends there from under it, and from over it, or -1
};

struct GgLayout {
    GgMark *marks;
    GgLane *lanes;
    GgTag  *tags;
    GgLine *lines;
    i32     nlines;
    GgBand *bands;     // a row's one after the other
    i32     n;         // rows, or lanes
    f32    *mid;       // where each one's line is
    f32    *half;      // how much of what is beside that is marks
    GgGap  *gaps;
    f32     w, h;
    i32     most;      // the lines a label has
    b32     edge;      // one could be wider if there were more room
    b32     log;
    b32     up;        // from the bottom up
    b32     any;       // the same for any greater width
};

static iz ggroom(Diagram *d)  // that a layout takes at most
{
    GitGraph *g     = d->git;
    iz        texts = 3*(iz)g->ncommits + g->nbranches + g->ntags + 1;
    return g->ncommits*(iz)(sizeof(GgMark) + 2*sizeof(GgLine) + sizeof(i32)) +
           g->nbranches*(iz)(sizeof(GgLane) + sizeof(GgLine) + GGB_N*sizeof(GgBand) + sizeof(GgGap) +
                             3*sizeof(f32)) +
           g->ntags*(iz)sizeof(GgTag) + 3*(2*d->textlen + 16*texts)*(iz)sizeof(Str) + 1024;
}

static f32 ggwhole(f32 v) { return (f32)chartceil((f64)v - 1e-3); }

static f32 ggmix(f32 tight, f32 loose, f32 t) { return tight + (loose - tight)*t; }

// Whether ids are in their marks, if they are short: most ordinary commits'
// are, or in a log all.
static b32 ggshort(DgFont *f, GitGraph *g, b32 log)
{
    i32 n[2]   = {};  // of ordinary commits, and of all
    i32 fit[2] = {};
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c = g->commits + i;
        if (c->id.len) {
            b32 s = dgwidth(f, CHART_SMALL, c->id) <= (log ? GG_NARROW : GG_SHORT)*f->u;
            n[1]   += 1;
            fit[1] += s;
            n[0]   += c->kind == GGC_COMMIT;
            fit[0] += c->kind==GGC_COMMIT && s;
        }
    }
    i32 k = !n[0];
    return g->labels && n[k] && (log ? fit[k]==n[k] : 4*(i64)fit[k]>=3*(i64)n[k]);
}

// What is in each commit's mark and what beside it, and how large the marks
// are.
static void ggmarks(Arena *a, DgFont *f, GitGraph *g, GgLayout *l)
{
    f32 u    = f->u;
    b32 in   = ggshort(f, g, l->log);
    f32 most = (l->log ? GG_NARROW : GG_INSIDE)*u;
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c    = g->commits + i;
        GgMark   *m    = l->marks + i;
        b32       icon = c->kind==GGC_PICK || c->type==GGL_REVERSE;
        b32       big  = c->kind==GGC_PICK || c->type==GGL_HIGHLIGHT;
        b32       two  = c->kind==GGC_MERGE;
        m->w      = m->h = big ? 9 : icon || two ? 8 : 6.5f;
        m->lines  = -1;
        m->starts = -1;
        m->side[0].past = m->side[1].past = -1e9f;
        if (in && c->id.len && !cut(c->id, '\n').ok && dgwidth(f, CHART_SMALL, c->id)<=most) {
            m->id = dgwrap(a, f, c->id, CHART_SMALL, 2*most);
            f32 half = m->id.h/u/2;
            f32 rim  = two ? 3 : 0;  // to a merge's inner outline
            m->h = dgmax(11, ggwhole(half + 3 + rim/6));
            f32 r   = m->h - rim;    // round ends that don't cut its corners
            f32 pad = rim + r - (f32)pdfsqrt((f64)r*r - (f64)half*half) + 0.5f;
            pad  = dgmax(pad, two ? 8.5f : 6);
            m->w = dgmax((f32)boxunits(m->id.w + (2*pad + (icon ? GG_ICON : 0))*u, u)/2, m->h);
        }
        if (g->labels) {
            b32 says   = l->log && c->says.len && !m->id.n;
            m->said[0] = says ? c->says : m->id.n || !c->label.len ? Str{} : c->id;
            m->said[1] = c->label.len ? c->label : m->id.n || says ? Str{} : c->id;
            m->dim     = c->kind==GGC_PICK && !c->label.len;
        }
    }
}

// The tags, none wider than wrap.
static void ggtags(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, f32 wrap)
{
    for (i32 i = 0; i < g->ntags; i++) {
        GgTag *t = l->tags + i;
        t->t = dgwrap(a, f, g->tags[i], CHART_SMALL, wrap*f->u, 1);
        t->w = (f32)boxunits(t->t.w + 12*f->u, f->u);
        t->h = ggwhole(t->t.h/f->u + 2);
    }
}

// The branches' names, likewise.
static void ggnames(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, f32 wrap)
{
    for (i32 i = 0; i < g->nbranches; i++) {
        GgLane *v = l->lanes + i;
        v->name = g->names ? dgwrap(a, f, g->branches[i].name, CHART_SMALLBOLD, wrap*f->u, 1) : DgLines{};
        v->w    = v->name.n ? (f32)boxunits(v->name.w + 12*f->u, f->u) : 20;
        v->h    = v->name.n ? ggwhole(v->name.h/f->u + 2) : 0;
    }
}

// A lane for each branch, the first that is free when it needs one. The
// first branch's is all its own, and one merged for good needs none. All
// others keep theirs, or with many lanes give them up at their ends too.
static void gglanes(Arena scratch, GitGraph *g, GgLayout *l)
{
    GgLane *v = l->lanes;
    if (g->apart) {  // in the order given, or that they were made in
        l->n = g->nbranches;
        for (i32 i = 0; i < l->n; i++) {
            f64 order = g->branches[i].order;
            for (i32 k = 0; k < l->n; k++) {
                f64 o = g->branches[k].order;
                v[i].lane += o<order || (o==order && k<i);
            }
        }
        return;
    }
    b32 *busy = alloc<b32>(&scratch, (iz)g->nbranches + 1);
    for (i32 i = 0; i < g->nbranches; i++) {
        for (i32 all = 0; all<2 && (!all || v[i].lane>=GG_LANES); all++) {
            for (i32 k = 0; k <= l->n; k++) {
                busy[k] = !k && i;
            }
            for (i32 k = 0; k < i; k++) {
                b32 gone = v[k].till<=v[i].from && (all || g->branches[k].over);
                b32 late = v[i].till<=v[k].from && (all || g->branches[i].over);
                busy[v[k].lane] |= !gone && !late;
            }
            for (v[i].lane = 0; busy[v[i].lane]; v[i].lane++) {}
        }
        l->n = grmax(l->n, v[i].lane + 1);
    }
}

// Cherry-picks' lines run between lanes, next to the one that they go to,
// each in a track of its own: farther from that than those it runs beside,
// so that they don't cross.
static void ggtracks(GitGraph *g, GgLayout *l)
{
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c = g->commits + i;
        GgMark   *m = l->marks + i;
        if (c->kind == GGC_PICK) {
            i32 from = l->lanes[g->commits[c->other].branch].lane;
            i32 to   = l->lanes[c->branch].lane;
            m->down = from<to || (from==to && to);
            m->gap  = to - m->down;
            for (i32 k = 0; k < i; k++) {
                GgMark *o = l->marks + k;
                if (g->commits[k].kind==GGC_PICK && o->gap==m->gap && o->down==m->down &&
                        (g->parallel || c->other<k)) {
                    m->track = grmax(m->track, o->track + 1);
                }
            }
            i32 *n = l->gaps[m->gap].n + m->down;
            *n = grmax(*n, m->track + 1);
        }
    }
}

// Where a cherry-pick's track is.
static f32 ggtrack(GgLayout *l, GgMark *m)
{
    GgGap *p = l->gaps + m->gap;
    i32    k = m->down ? p->n[0] + p->n[1] - 1 - m->track : m->track;
    return p->at + (f32)k*(l->log ? GG_PAST : GG_TRACK);
}

// One more line of a commit's, dx beside its middle: from its row to
// another one, as far as before that, to its line or on to it (0 to 2).
static void ggline(GitGraph *g, GgLayout *l, i32 commit, i32 to, i32 far, f32 dx, f32 wide = 0)
{
    GgMark *m    = l->marks + commit;
    i32     row  = l->lanes[g->commits[commit].branch].lane;
    b32     down = to > row;
    GgLine *r    = l->lines + l->nlines;
    r->from  = down ? GGB_N*row + GGB_UNDER : GGB_N*to + GGB_N - far;
    r->to    = down ? GGB_N*to - 1 + far    : GGB_N*row + GGB_OVER;
    r->dx    = dx;
    r->wide  = wide;
    r->next  = m->lines;
    r->down  = down;
    r->gap   = far ? -1 : to - down;
    m->lines = l->nlines++;
    m->side[down].past = dgmax(m->side[down].past, dx + wide);
}

// What is the same however loose it is: which row each branch has, which
// side its commits' texts are on, and the lines up and down.
static GgLayout ggacross(Arena *a, DgFont *f, GitGraph *g)
{
    GgLayout r = {};
    r.marks = alloc<GgMark>(a, g->ncommits);
    r.lanes = alloc<GgLane>(a, g->nbranches);
    r.tags  = alloc<GgTag>(a, g->ntags);
    r.lines = alloc<GgLine>(a, 2*(iz)g->ncommits + g->nbranches);
    r.bands = alloc<GgBand>(a, GGB_N*(iz)g->nbranches);
    r.mid   = alloc<f32>(a, g->nbranches);
    r.half  = alloc<f32>(a, g->nbranches);
    r.gaps  = alloc<GgGap>(a, g->nbranches);
    ggmarks(a, f, g, &r);
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch *b = g->branches + i;
        GgLane   *v = r.lanes + i;
        v->from = b->base>=0 ? 2*b->base : 2*grmax(b->first, 0) - 1;
        v->till = 2*grmax(grmax(b->last, b->merge), grmax(b->base, 0)) + !b->over;
        v->bare = b->first<0 && b->merge<0;
    }
    gglanes(*a, g, &r);
    ggtracks(g, &r);

    // Branches' lines are first, so that others can be beside them
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch *b = g->branches + i;
        GgLane   *v = r.lanes + i;
        if (b->base >= 0) {
            GgMark *m = r.marks + b->base;
            ggline(g, &r, b->base, v->lane, 1, 0);
            m->side[v->lane > r.lanes[g->commits[b->base].branch].lane].start = 1;
            v->next   = m->starts;
            m->starts = i;
        }
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c = g->commits + i;
        GgMark   *m = r.marks + i;
        if (c->kind == GGC_PICK) {  // as far as the tracks
            i32 from = r.lanes[g->commits[c->other].branch].lane;
            i32 to   = r.lanes[c->branch].lane;
            to       = to!=from ? to : m->down ? from - 1 : from + 1;
            m->out   = r.marks[c->other].side[to > from].start ? GG_BESIDE : 0;
            ggline(g, &r, c->other, to, 0, m->out);
        }
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c   = g->commits + i;
        GgMark   *m   = r.marks + i;
        i32       row = r.lanes[c->branch].lane;
        if (c->kind == GGC_PICK) {  // and out of them
            m->in = m->side[!m->down].past>=0 ? -GG_BESIDE - 1 : 0;
            ggline(g, &r, i, m->down ? row - 1 : row + 1, 0, m->in, GG_WIDE);
        } else if (c->kind == GGC_MERGE) {
            ggline(g, &r, i, r.lanes[c->merged].lane, 2, -m->w - GG_INTO);
        }
        m->side[row > 0].tags           = c->ntags > 0;
        m->side[row>0 || r.n==1].label = m->said[0].len || m->said[1].len;
    }
    return r;
}

// A commit's texts on one side of it, its label no wider than wrap.
static void ggstack(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, i32 commit, i32 side, f32 wrap)
{
    GgCommit *c = g->commits + commit;
    GgMark   *m = l->marks + commit;
    GgSide   *s = m->side + side;
    f32       u = f->u;
    f32       w = 0;
    s->h = s->label ? 0 : -3;
    for (i32 i = 0; i<c->ntags && s->tags; i++) {
        w     = dgmax(w, l->tags[c->tag + i].w);
        s->h += l->tags[c->tag + i].h + 3;
    }
    for (i32 i = 0; i<2 && s->label; i++) {
        m->text[i] = m->said[i].len ? dgwrap(a, f, m->said[i], CHART_SMALL, wrap*u, 1) : DgLines{};
        w     = dgmax(w, (f32)boxunits(m->text[i].w, u));
        s->h += m->text[i].h/u;
    }
    s->x0  = dgmax(-w/2, s->past + GG_CLEAR + 1);
    s->x1  = s->x0 + w;
    s->mid = s->x0 == -w/2;
}

// Something is after the last label in a band, which may go on to x.
static void ggafter(GgLayout *l, GgBand *b, f32 x)
{
    if (b->open >= 0) {
        GgSide *s = l->marks[b->open/2].side + b->open%2;
        s->hi = dgmin(s->hi, x);
    }
}

// The band a branch's name is in, if its line comes from another row.
static GgBand *ggnameband(GgLayout *l, GgLane *v)
{
    return l->bands + GGB_N*v->lane + (v->lane ? GGB_OVER : GGB_UNDER);
}

// How far right a commit is, at least, for all that is before it and for
// the lines and names that begin there. before: what is between its mark
// and the last thing on its line.
static f32 ggleast(GitGraph *g, GgLayout *l, i32 commit, f32 before, f32 seen)
{
    GgCommit *c   = g->commits + commit;
    GgMark   *m   = l->marks + commit;
    GgBranch *b   = g->branches + c->branch;
    i32       row = l->lanes[c->branch].lane;
    GgBand   *on  = l->bands + GGB_N*row + GGB_ON;
    f32       r   = dgmax(on->text + seen, on->line + GG_CLEAR) + before + m->w;
    if (b->first==commit && b->base>=0) {
        r = dgmax(r, l->marks[b->base].x + GG_CURVE + 3 + m->w);
    }
    if (c->kind == GGC_MERGE) {  // its other line has two corners
        GgMark *o  = l->marks + c->other;
        b32     to = g->commits[c->other].branch == c->merged;
        r = dgmax(r, o->x + (to ? o->w + 2 : GG_CURVE + 1) + GG_CURVE + GG_INTO + m->w);
        r = dgmax(r, on->text + GG_CLEAR + GG_INTO + m->w);
    } else if (c->kind == GGC_PICK) {
        r = dgmax(r, l->marks[c->other].x + m->out - m->in + 2*GG_CURVE);
    }
    for (i32 i = m->lines; i >= 0; i = l->lines[i].next) {
        GgLine *s = l->lines + i;
        for (i32 k = s->from; k <= s->to; k++) {
            GgBand *o = l->bands + k;
            r = dgmax(r, dgmax(o->text + GG_CLEAR, o->line + GG_PAST) + s->wide - s->dx);
        }
    }
    for (i32 i = m->starts; i >= 0; i = l->lanes[i].next) {
        GgLane *v = l->lanes + i;
        GgBand *o = l->bands + GGB_N*v->lane + GGB_ON;
        r = dgmax(r, dgmax(o->text, o->line) + GG_CLEAR);
        r = dgmax(r, ggnameband(l, v)->text + GG_APART - m->side[v->lane>row].past - GG_CLEAR - 1);
    }
    return r;
}

// The same, but from x on, for its lines that end between two rows: not over
// or under one that ends there from the other row. Those from one row are
// always one after the other.
static f32 ggpast(GgLayout *l, GgMark *m, f32 x)
{
    for (i32 i = m->lines; i >= 0;) {
        GgLine *s    = l->lines + i;
        f32     at   = x + s->dx;
        f32     to   = at;    // the first place for it so far, from the right,
        f32     most = 1e9f;  //   and the last before the ones that were seen
        b32     more = s->gap >= 0;
        for (i32 k = more ? l->gaps[s->gap].ends[!s->down] : -1; more;) {
            GgLine *o     = l->lines + k;
            f32     apart = k<0 ? 0 : GG_PAST + s->wide + o->wide;
            f32     least = k<0 ? at : dgmax(at, o->x + apart);
            to   = least<=most ? least : to;
            more = least > at;
            most = more ? o->x - apart : most;
            k    = more ? o->last : -1;
        }
        b32 moves = to > at + 0.01f;
        x = moves ? ggwhole(to - s->dx) : x;
        i = moves ? m->lines : s->next;
    }
    return x;
}

// All of it placed along the page, from tight (0) to loose (1): how wide it
// is.
static f32 ggwalk(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, f32 loose)
{
    f32 wrap = ggmix(GG_TIGHT, GG_LOOSE, loose);
    f32 step = ggmix(18, 46, loose);  // from a commit to the next, at least
    f32 seen = ggmix(10, 22, loose);  // and of the line between two marks
    f32 x    = -step;
    f32 w    = 0;
    ggtags(a, f, g, l, dgmax(wrap, 60));
    ggnames(a, f, g, l, ggmix(GG_SPLIT, GG_NAME, loose));
    for (i32 i = 0; i < GGB_N*l->n; i++) {
        l->bands[i] = {i%GGB_N==GGB_ON ? -seen : -GG_APART, -1e9f, -1e9f, -1};
    }
    for (i32 i = 0; i < l->n; i++) {
        l->gaps[i].ends[0] = l->gaps[i].ends[1] = -1;
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgLane *v = l->lanes + i;
        if (g->branches[i].base<0 && g->branches[i].first<0) {  // a name, and a little of a line
            v->x   = 0;
            v->end = v->w + 24;
            w      = dgmax(w, v->end);
            l->bands[GGB_N*v->lane + GGB_ON].text = v->end;
        }
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c      = g->commits + i;
        GgMark   *m      = l->marks + i;
        GgBranch *b      = g->branches + c->branch;
        GgLane   *v      = l->lanes + c->branch;
        GgBand   *row    = l->bands + GGB_N*v->lane;
        b32       named  = b->first==i && b->base<0;  // its branch's name is before it
        f32       before = !named || !g->names ? 0 :
                           v->w + (c->kind==GGC_MERGE ? GG_INTO + GG_CLEAR + 2 : 8);
        x += step;
        if (g->parallel) {  // after what it comes from, not after all else
            f32 p = c->parent<0 ? 0 : l->marks[c->parent].x + step;
            f32 o = c->other<0  ? 0 : l->marks[c->other].x + step;
            x = dgmax(p, o);
        }
        x = dgmax(x, ggleast(g, l, i, before, seen));
        for (i32 k = 0; k < 2; k++) {
            GgSide *s = m->side + k;
            GgBand *o = row + (k ? GGB_UNDER : GGB_OVER);
            x = dgmax(x, o->aside + m->w);
            if (s->tags || s->label) {
                ggstack(a, f, g, l, i, k, wrap);
                x = dgmax(x, dgmax(o->text + GG_APART, o->line + GG_CLEAR) - s->x0);
            }
        }
        x = ggpast(l, m, ggwhole(x));
        m->x             = x;
        row[GGB_ON].text = x + m->w;
        w                = dgmax(w, x + m->w);
        if (named) {
            v->x = x - m->w - before;
        }
        for (i32 n = m->lines; n >= 0; n = l->lines[n].next) {
            GgLine *s = l->lines + n;
            for (i32 k = s->from; k <= s->to; k++) {
                ggafter(l, l->bands + k, x + s->dx - s->wide - GG_CLEAR);
                l->bands[k].line = dgmax(l->bands[k].line, x + s->dx + s->wide);
            }
            if (s->gap >= 0) {
                i32 *end = l->gaps[s->gap].ends + s->down;
                s->x    = x + s->dx;
                s->last = *end;
                *end    = n;
            }
        }
        for (i32 k = 0; k < 2; k++) {
            GgSide *s = m->side + k;
            GgBand *o = row + (k ? GGB_UNDER : GGB_OVER);
            if (o->aside > -1e9f) {
                ggafter(l, o, x - m->w);
            }
            if (s->tags || s->label) {
                ggafter(l, o, x + s->x0 - GG_APART);
                s->lo    = dgmax(o->text + GG_APART, o->line + GG_CLEAR);
                s->hi    = 1e9f;
                o->text  = x + s->x1;
                o->aside = s->mid ? -1e9f : o->text;
                o->open  = 2*i + k;
                w        = dgmax(w, o->text);
            }
        }
        for (i32 n = m->starts; n >= 0; n = l->lanes[n].next) {
            GgLane *o = l->lanes + n;
            o->x   = x + m->side[o->lane > v->lane].past + GG_CLEAR + 1;
            o->end = o->x + o->w;
            if (g->names) {
                GgBand *s = ggnameband(l, o);
                ggafter(l, s, o->x - GG_APART);
                s->text = dgmax(s->text, o->end);
                w       = dgmax(w, o->end);
            }
            if (o->bare) {
                GgBand *s = l->bands + GGB_N*o->lane + GGB_ON;
                s->text = dgmax(s->text, o->end);
                w       = dgmax(w, o->end);
            }
        }
    }
    return w;
}

// Labels in several lines spread into what is free beside them, up to where
// all ends, or up to width.
static void ggspread(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, f32 loose, f32 width)
{
    f32 wrap = ggmix(GG_TIGHT, GG_LOOSE, loose);
    f32 most = width>0 ? dgmax(width, l->w) : 1e9f;
    for (i32 i = 0; i < GGB_N*l->n; i++) {
        l->bands[i].text = -1e9f;
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgMark *m = l->marks + i;
        for (i32 k = 0; k < 2; k++) {
            GgSide *s   = m->side + k;
            GgBand *b   = l->bands + GGB_N*l->lanes[g->commits[i].branch].lane + (k ? GGB_UNDER : GGB_OVER);
            f32     lo  = dgmax(dgmax(s->lo, b->text + GG_APART), 0);
            f32     hi  = dgmin(s->hi, most);
            f32     w   = s->mid ? 2*dgmin(m->x - lo, hi - m->x) : hi - m->x - s->x0;
            f32     any = s->mid ? 2*dgmin(m->x - lo, s->hi - m->x) : s->hi - m->x - s->x0;
            if (!s->tags && !s->label) {
                continue;
            }
            for (i32 n = 0; n<2 && s->label; n++) {
                i32 was  = m->text[0].n + m->text[1].n;
                f32 full = n ? GG_SPREAD : GG_LOOSE;
                f32 to   = dgmin(w, full);
                if (was<=(n ? (i32)GG_LINES : 1)) {
                    continue;
                }
                l->edge |= to < dgmin(any, full);
                if (to > wrap) {
                    GgMark old = *m;
                    ggstack(a, f, g, l, i, k, to);
                    if (m->text[0].n + m->text[1].n>=was || s->x1 - s->x0>w) {
                        *m = old;
                    }
                }
            }
            b->text = m->x + s->x1;
            l->w    = dgmax(l->w, b->text);
            l->most = grmax(l->most, s->label ? m->text[0].n + m->text[1].n : 0);
        }
    }
}

// The rows down the page, as close as what is under one and what is over
// the next let them be, and where everything is then.
static void ggrows(Arena scratch, DgFont *f, GitGraph *g, GgLayout *l)
{
    i32  n     = l->n;
    f32 *over  = alloc<f32>(&scratch, n);  // how high what is there is, past the marks
    f32 *under = alloc<f32>(&scratch, n);
    f32 *both  = alloc<f32>(&scratch, n);  // and under the row before it, where they are near
    f32  top   = 0;                        // how high names on the first line are, from that,
    f32  foot  = 0;                        //   and on the last one
    for (i32 i = 0; i < n; i++) {
        l->half[i] = 6.5f;
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgMark *m   = l->marks + i;
        i32     row = l->lanes[g->commits[i].branch].lane;
        l->half[row] = dgmax(l->half[row], m->h);
        for (i32 k = 0; k < 2; k++) {
            f32 *h = (k ? under : over) + row;
            *h = m->side[k].tags || m->side[k].label ? dgmax(*h, m->side[k].h + GG_CLEAR) : *h;
        }
    }
    for (i32 i = 0; i<g->nbranches && g->names; i++) {
        GgLane *v   = l->lanes + i;
        i32     row = v->lane;
        if (g->branches[i].base < 0) {  // on the line
            l->half[row] = dgmax(l->half[row], v->h/2 - 2);
            top          = row ? top : dgmax(top, v->h/2);
            foot         = row<n-1 ? foot : dgmax(foot, v->h/2);
            continue;
        }
        f32 *h = (row ? over : under) + row;
        *h = dgmax(*h, v->h + 3);
        for (i32 k = 0; k<g->ncommits && row; k++) {
            GgMark *m = l->marks + k;
            GgSide *s = m->side + 1;
            if (l->lanes[g->commits[k].branch].lane==row-1 && (s->tags || s->label) &&
                    m->x + s->x0<v->end + GG_NEAR && v->x<m->x + s->x1 + GG_NEAR) {
                both[row] = dgmax(both[row], v->h + 3 + s->h + GG_CLEAR);
            }
        }
        for (i32 k = 0; k<g->nbranches && row==1; k++) {
            GgLane *o = l->lanes + k;
            if (!o->lane && g->branches[k].base>=0 && o->x<v->end + GG_NEAR && v->x<o->end + GG_NEAR) {
                both[row] = dgmax(both[row], v->h + o->h + 6);
            }
        }
    }
    f32 y = 0;
    for (i32 i = 0; i < n; i++) {
        f32 need = over[i];
        if (i) {
            i32 tracks = l->gaps[i-1].n[0] + l->gaps[i-1].n[1];
            f32 up     = over[i];
            f32 down   = under[i-1];
            need = dgmax(dgmax(down, up), both[i]);
            if (tracks) {  // between them
                up  += (f32)(tracks - 1)*GG_TRACK + (up>0 ? GG_TRACK : GG_HEAD);
                need = up + (down>0 ? down : GG_HEAD - GG_CURVE);
            }
            f32 least = y + GG_ROW;
            y = dgmax(least, y + l->half[i-1] + need + GG_CURVE + l->half[i]);
            y = ggwhole(y);
            l->gaps[i-1].at = y - l->half[i] - up;
        } else {
            y = ggwhole(dgmax(need + l->half[i], top));
        }
        l->mid[i] = y;
    }
    GgGap *last = l->gaps + n-1;
    f32    down = l->half[n-1] + under[n-1];
    last->at = y + down + (under[n-1]>0 ? GG_CURVE : GG_HEAD);
    l->h     = last->n[0] ? last->at + (f32)(last->n[0] - 1)*GG_TRACK + 1 : y + dgmax(down, foot);

    f32 u = f->u;
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c   = g->commits + i;
        GgMark   *m   = l->marks + i;
        i32       row = l->lanes[c->branch].lane;
        m->y = l->mid[row];
        for (i32 k = 0; k < 2; k++) {
            GgSide *s    = m->side + k;
            f32     half = l->half[row] + GG_CLEAR;
            f32     at   = k ? m->y + half : m->y - half - s->h;
            f32     text = (m->text[0].h + m->text[1].h)/u;
            f32     left = m->x + s->x0;
            if (s->label) {
                m->mid = s->mid;
                m->tx  = s->mid ? m->x : left;
                m->ty  = k ? at + s->h - text : at;
                at    += k ? 0 : text + 3;
            }
            for (i32 t = 0; t<c->ntags && s->tags; t++) {  // the first is next to the mark
                GgTag *o = l->tags + c->tag + (k ? t : c->ntags-1 - t);
                o->x = s->mid ? m->x - o->w/2 : left;
                o->y = at;
                at  += o->h + 3;
            }
        }
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgLane *v   = l->lanes + i;
        f32     off = l->half[v->lane] + 3 + v->h/2;
        v->y = l->mid[v->lane] + (g->branches[i].base<0 ? 0 : v->lane ? -off : off);
    }
}

// A commit's texts in a log, in a column that starts at x and is so wide:
// how far they go up from its first line's middle, down from it, and right.
struct GgBlock { f32 over, under, right; };
static GgBlock ggblock(Arena *a, DgFont *f, GitGraph *g, GgLayout *l, i32 commit, f32 x, f32 wide)
{
    GgBlock   r = {};
    GgCommit *c = g->commits + commit;
    GgMark   *m = l->marks + commit;
    f32       u = f->u;
    f32       h = dglineh(f->m, CHART_SMALL)/u;
    m->tx = x;
    for (i32 i = 0; i < 2; i++) {
        m->text[i] = !m->said[i].len ? DgLines{} :
                     dgwrap(a, f, m->said[i], CHART_SMALL, (wide - m->hang)*u, 1);
        if (!i && m->text[0].n==1 && m->said[1].len) {  // side by side if it is short
            f32 hang = ggwhole(m->text[0].w/u) + 7;
            m->hang  = hang<=wide/2 ? hang : 0;
        }
    }

    // Its tags are after its last line, and those with no room there below
    DgLines *last  = m->text + (m->text[1].n>0);
    i32      lines = m->text[1].n + (m->hang>0 ? 0 : m->text[0].n);
    f32      left  = m->text[1].n ? m->hang : 0;
    f32      at    = lines ? left + dgwidth(f, CHART_SMALL, last->line[last->n-1])/u + 8 : 0;
    f32      y     = lines>1 ? (f32)(lines - 1)*h + 0.5f : -1;
    f32      high  = 0;
    r.over  = h/2 + (c->ntags && lines<2 ? 3.0f : 1);
    r.under = (f32)lines*h - h/2 + 3.5f;
    r.right = lines ? x + dgmax(m->hang + m->text[1].w/u, m->text[0].w/u) : 0;
    for (i32 i = 0; i < c->ntags; i++) {
        GgTag *t = l->tags + c->tag + i;
        if (at>0 && at + t->w>wide) {
            y    = dgmax(y + high + 2, (f32)lines*h + 1);
            at   = 0;
            high = 0;
        }
        t->x    = x + at;
        t->y    = y;
        at     += t->w + 5;
        high    = dgmax(high, t->h);
        r.under = dgmax(r.under, y + high - h/2 + 2.5f);
        r.right = dgmax(r.right, t->x + t->w);
    }
    return r;
}

// Down the page, or up, in room if it isn't 0.
static GgLayout gglog(Arena *a, DgFont *f, GitGraph *g, f32 room, b32 up)
{
    GgLayout r = {};
    i32      n = g->ncommits + g->nbranches;
    f32      u = f->u;
    r.log     = 1;
    r.up      = up;
    r.marks   = alloc<GgMark>(a, g->ncommits);
    r.lanes   = alloc<GgLane>(a, g->nbranches);
    r.tags    = alloc<GgTag>(a, g->ntags);
    r.mid     = alloc<f32>(a, g->nbranches);
    r.half    = alloc<f32>(a, g->nbranches);
    r.gaps    = alloc<GgGap>(a, g->nbranches);
    i32 *rows = alloc<i32>(a, n);  // a commit, or a branch from -1 down
    ggmarks(a, f, g, &r);
    for (i32 i = 0; i < g->ncommits; i++) {
        rows[g->commits[i].row] = i;
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch *b = g->branches + i;
        rows[b->row]    = -1 - i;
        r.lanes[i].from = 2*b->row;
        r.lanes[i].till = 2*b->end + 1;
        r.lanes[i].bare = b->first<0 && b->merge<0;
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        if (g->branches[i].from >= 0) {
            r.lanes[g->branches[i].from].bare = 0;
        }
    }
    gglanes(*a, g, &r);
    ggtracks(g, &r);

    // The lanes, with room for the tracks between them
    for (i32 i = 0; i < r.n; i++) {
        r.half[i] = 6.5f;
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        f32 *half = r.half + r.lanes[g->commits[i].branch].lane;
        *half = dgmax(*half, r.marks[i].w);
    }
    f32 x = ggwhole(r.half[0]);
    for (i32 i = 0; i < r.n; i++) {
        i32 *k      = r.gaps[i].n;
        f32  after  = x + r.half[i] + (k[0] ? GG_HEAD : 5);
        f32  tracks = k[0]+k[1] ? (f32)(k[0] + k[1] - 1)*GG_PAST : 0;
        r.mid[i]     = x;
        r.gaps[i].at = after;
        if (i < r.n-1) {
            f32 next = k[0]+k[1] ? after + tracks + (k[1] ? GG_HEAD : 5) : x + r.half[i] + GG_CURVE;
            x = ggwhole(dgmax(next + r.half[i+1], x + GG_LANE));
        } else {
            x = k[0] ? after + tracks : x + r.half[i];
        }
    }
    r.w = x;
    x   = ggwhole(x + 14);

    f32 wide = room>0 ? dgmin(dgmax(room - x, 90), GG_COLUMN) : GG_COLUMN;
    f32 half = dglineh(f->m, CHART_SMALL)/u/2;
    f32 y    = 0;
    ggtags(a, f, g, &r, wide - 12);
    ggnames(a, f, g, &r, wide - 12);
    for (i32 i = 0; i < n; i++) {
        i32 at = rows[up ? n-1 - i : i];
        if (at < 0) {
            GgLane *v    = r.lanes + (-1 - at);
            f32     h    = v->name.n ? ggwhole(dgmax(GG_EVENT, v->h + 5)) : 18;
            b32     last = v->bare && i==(up ? 0 : n-1);  // nothing is where its line goes
            f32     more = last ? ggwhole(dgmax(GG_STUB + 1 - h/2, 0)) : 0;
            v->x = x - 2;
            v->y = ggwhole(y + h/2 + (up ? more : 0));
            y   += h + more;
            r.w  = v->name.n ? dgmax(r.w, v->x + v->w) : r.w;
        } else {
            GgMark *m = r.marks + at;
            GgBlock b = ggblock(a, f, g, &r, at, x, wide);
            f32     h = dgmax(m->h + 3, GG_EVENT/2);
            m->x  = r.mid[r.lanes[g->commits[at].branch].lane];
            m->y  = ggwhole(y + dgmax(h, b.over));
            m->ty = m->y - half;
            y     = ggwhole(m->y + dgmax(h, b.under));
            r.w   = dgmax(r.w, b.right);
            for (i32 t = 0; t < g->commits[at].ntags; t++) {
                r.tags[g->commits[at].tag + t].y += m->ty;
            }
        }
    }
    r.h = y;
    return r;
}

// A log as wide as it would be if there were more room, or if there isn't so
// much with all of its text in less.
static GgLayout gglogin(Arena *a, DgFont *f, GitGraph *g, f32 room)
{
    b32      up = g->dir == GD_BT;
    Arena    k  = *a;
    GgLayout r  = gglog(&k, f, g, 0, up);
    r.any = room<=0 || r.w<=room;
    if (!r.any) {
        return gglog(a, f, g, room, up);
    }
    *a = k;
    return r;
}

// From left to right if there is room for it. Otherwise it is made tighter,
// then smaller, or a log if it would be much smaller, or have labels of many
// short lines, and that isn't smaller yet.
static GgLayout ggbest(Arena *a, DgFont *f, GitGraph *g, f32 room)
{
    if (g->dir != GD_LR) {
        return gglogin(a, f, g, room);
    }
    GgLayout r   = {};
    f32      k   = 0;
    b32      all = 0;  // more room would change nothing
    if (room<=0 || g->parallel || (f32)g->ncommits*18<=room/GG_LEAST) {
        f32 loose = 1;
        r = ggacross(a, f, g);
        Arena t = *a;
        if (room>0 && ggwalk(&t, f, g, &r, 1)>room) {
            loose = 0;
            t     = *a;
            f32 hi = ggwalk(&t, f, g, &r, 0)<=room ? 1 : 0;
            for (i32 i = 0; i<7 && hi>0; i++) {
                f32 mid = (loose + hi)/2;
                t = *a;
                if (ggwalk(&t, f, g, &r, mid) <= room) {
                    loose = mid;
                } else {
                    hi = mid;
                }
            }
        }
        r.w = ggwalk(a, f, g, &r, loose);
        ggspread(a, f, g, &r, loose, room);
        ggrows(*a, f, g, &r);
        all   = loose>=1 && !r.edge;
        r.any = all && r.most<=GG_LINES;
        k     = room>0 ? dgmin(room/r.w, 1) : 1;
        if (k>=GG_LEAST && r.most<=GG_LINES) {
            return r;
        }
    }
    GgLayout log = gglogin(a, f, g, room);
    log.any = log.any && all;
    return room<=0 || dgmin(room/log.w, 1)>=k ? log : r;
}

static ChartPaint ggpaint(GitGraph *g, i32 branch, f32 opacity)
{
    ChartPaint r = dgpaint(CP_SERIES, opacity);
    r.index = g->branches[branch].color;
    return r;
}

// A line through up to five points, its corners round. A cherry-pick's is
// dashed.
static void ggpath(DgDraw *w, ChartPaint p, ChartPt *at, i32 n, b32 pick = 0)
{
    enum : i32 { STEPS = 5 };
    ChartPt *o = w->shape;
    i32      m = 0;
    o[m++] = at[0];
    for (i32 i = 1; i < n-1; i++) {
        ChartPt b  = at[i];
        ChartPt u  = {at[i-1].x - b.x, at[i-1].y - b.y};
        ChartPt v  = {at[i+1].x - b.x, at[i+1].y - b.y};
        f32     lu = (f32)pdflen(u.x, u.y);
        f32     lv = (f32)pdflen(v.x, v.y);
        f32     r  = dgmin(GG_CURVE, dgmin(i==1 ? lu : lu/2, i==n-2 ? lv : lv/2));
        if (lu<0.01f || lv<0.01f) {
            continue;
        }
        for (i32 k = 0; k <= STEPS; k++) {
            ChartSinCos s = chartsincos(1.5707963267948966*k/(i32)STEPS);
            f32         a = r*(1 - (f32)s.sin)/lu;
            f32         c = r*(1 - (f32)s.cos)/lv;
            o[m++] = {b.x + a*u.x + c*v.x, b.y + a*u.y + c*v.y};
        }
    }
    o[m++] = at[n-1];
    ChartItem *it = dgpath(w, CI_PATH, p, o, m, pick ? 1.6f : 2);
    it->dash = pick ? 4*w->s : 0;
}

// A cherry-pick's line's head, its tip at p, pointing along v.
static void gghead(DgDraw *w, ChartPaint c, ChartPt p, ChartPt v)
{
    ChartPt b   = {p.x - 7*v.x, p.y - 7*v.y};
    f32     h   = GG_WIDE;
    ChartPt o[] = {p, {b.x - h*v.y, b.y + h*v.x}, {b.x + h*v.y, b.y - h*v.x}};
    dgpath(w, CI_POLY, c, o, countof(o), 0);
}

// Whether a mark's corners are nearly square.
static b32 ggsquare(GgCommit *c, GgMark *m)
{
    return c->type==GGL_HIGHLIGHT && (m->id.n || c->kind!=GGC_PICK);
}

// How far over its middle a mark's outline is, d beside that, or how far
// beside it, d over that.
static f32 ggedge(GgCommit *c, GgMark *m, f32 d, b32 beside)
{
    f64 flat = (f64)m->w - m->h;
    f64 off  = beside ? d : dgmax(d - (f32)flat, 0);
    f64 r    = ggsquare(c, m) ? m->h : pdfsqrt((f64)m->h*m->h - off*off);
    return (f32)(r + (beside ? flat : 0));
}

// The lines between commits whose rows are so far apart. The nearer ones are
// drawn over the others, so that of several which leave a commit each one
// shows its color from where it does.
static void ggalong(DgDraw *w, GitGraph *g, GgLayout *l, i32 far)
{
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c    = g->commits + i;
        GgMark   *m    = l->marks + i;
        i32       row  = l->lanes[c->branch].lane;
        i32       from = c->parent<0 ? 0 : l->lanes[g->commits[c->parent].branch].lane;
        i32       to   = c->other<0  ? 0 : l->lanes[g->commits[c->other].branch].lane;
        if (c->parent>=0 && (from<row ? row-from : from-row)==far) {
            GgMark *p   = l->marks + c->parent;
            f32     y   = p->y + (from<row ? p->h : -p->h);
            ChartPt o[] = {{p->x, y}, {p->x, m->y}, {m->x - m->w, m->y}};
            if (!far) {
                o[1] = {p->x + p->w, m->y};
            }
            ggpath(w, ggpaint(g, c->branch, 1), far ? o : o + 1, far ? 3 : 2);
        }
        if (c->kind == GGC_MERGE) {
            GgMark *p   = l->marks + c->other;
            i32     via = l->lanes[c->merged].lane;
            f32     y   = l->mid[via];
            f32     x   = m->x - m->w - GG_INTO;
            b32     own = g->commits[c->other].branch == c->merged;  // or it has no commits yet
            ChartPt o[] = {{own ? p->x + p->w : p->x + GG_CURVE, y}, {x, y}, {x, m->y}, {m->x - m->w, m->y}};
            ChartPt q[] = {{p->x, p->y + (to<via ? p->h : -p->h)}, {p->x, y}, o[0]};
            if (!own && (to<via ? via-to : to-via)==far) {
                ggpath(w, ggpaint(g, c->merged, 1), q, countof(q));
            }
            if ((via<row ? row-via : via-row) == far) {
                ggpath(w, ggpaint(g, c->merged, 1), o, countof(o));
            }
        } else if (c->kind==GGC_PICK && (to<row ? row-to : to-row)==far) {
            GgCommit  *s     = g->commits + c->other;
            GgMark    *p     = l->marks + c->other;
            f32        y     = ggtrack(l, m);
            f32        e     = y>m->y ? 1.0f : -1.0f;
            f32        x0    = p->x + m->out;
            f32        x1    = m->x + m->in;
            f32        y0    = p->y + (y>p->y ? 1.0f : -1.0f)*ggedge(s, p, m->out, 0);
            f32        y1    = m->y + e*(ggedge(c, m, -m->in, 0) + 1);
            ChartPt    o[]   = {{x0, y0}, {x0, y}, {x1, y}, {x1, y1 + 6*e}};
            ChartPaint color = ggpaint(g, s->branch, 1);
            ggpath(w, color, o, countof(o), 1);
            gghead(w, color, {x1, y1}, {0, -e});
        }
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch  *b     = g->branches + i;
        GgLane    *v     = l->lanes + i;
        f32        y     = l->mid[v->lane];
        ChartPaint color = ggpaint(g, i, 1);
        if (b->base>=0 && v->bare) {
            GgMark *p    = l->marks + b->base;
            i32     from = l->lanes[g->commits[b->base].branch].lane;
            ChartPt o[]  = {{p->x, p->y + (from<v->lane ? p->h : -p->h)}, {p->x, y}, {v->end, y}};
            if ((from<v->lane ? v->lane-from : from-v->lane) == far) {
                ggpath(w, color, o, countof(o));
            }
        } else if (b->base<0 && b->first<0 && !far) {
            ChartPt o[] = {{v->name.n ? v->w + 4 : 0, y}, {v->end, y}};
            ggpath(w, color, o, countof(o));
        }
    }
}

// Likewise in a log, whose rows are in rows' order down the page or up.
static void ggdown(DgDraw *w, GitGraph *g, GgLayout *l, i32 far)
{
    f32 e    = l->up ? -1.0f : 1.0f;  // which way time goes
    i32 made = 0;                     // of the branches
    for (i32 i = 0; i <= g->ncommits; i++) {
        i32 row = i<g->ncommits ? g->commits[i].row : g->ncommits + g->nbranches;
        for (; made<g->nbranches && g->branches[made].row<row; made++) {
            GgBranch  *b     = g->branches + made;
            GgLane    *v     = l->lanes + made;
            f32        x     = l->mid[v->lane];
            ChartPaint color = ggpaint(g, made, 1);
            v->at = v->y - 4*e;
            if (b->base >= 0) {  // from the branch that it was made on
                GgLane *o    = l->lanes + b->from;
                f32     from = l->mid[o->lane];
                v->at = v->y + GG_CURVE*e;
                if ((o->lane<v->lane ? v->lane-o->lane : o->lane-v->lane) == far) {
                    ChartPt p[] = {{from, o->at}, {from, v->y}, {x, v->y}, {x, v->at}};
                    ggpath(w, color, p, countof(p));
                }
            }
            if (v->bare && !far) {
                ChartPt p[] = {{x, v->at}, {x, v->y + GG_STUB*e}};
                ggpath(w, color, p, countof(p));
            }
        }
        if (i == g->ncommits) {
            break;
        }
        GgCommit *c = g->commits + i;
        GgMark   *m = l->marks + i;
        GgLane   *v = l->lanes + c->branch;
        if (!far) {
            ChartPt p[] = {{m->x, v->at}, {m->x, m->y - e*m->h}};
            ggpath(w, ggpaint(g, c->branch, 1), p, countof(p));
        }
        v->at = m->y + e*m->h;
        i32 by = c->kind==GGC_MERGE ? c->merged : c->kind==GGC_PICK ? g->commits[c->other].branch : 0;
        i32 to = l->lanes[by].lane;
        if (c->kind==GGC_COMMIT || (to<v->lane ? v->lane-to : to-v->lane)!=far) {
            continue;
        }
        f32 x = l->mid[to];
        if (c->kind == GGC_MERGE) {
            ChartPt p[] = {{x, l->lanes[c->merged].at}, {x, m->y},
                           {x>m->x ? m->x + m->w : m->x - m->w, m->y}};
            ggpath(w, ggpaint(g, c->merged, 1), p, countof(p));
            continue;
        }

        // A commit it was picked from may have a line on that side already
        GgCommit *s     = g->commits + c->other;
        GgMark   *o     = l->marks + c->other;
        f32       tx    = ggtrack(l, m);
        b32       right = tx > x;
        b32       side  = tx > m->x;
        b32       busy  = (s->kind==GGC_MERGE && (l->mid[l->lanes[s->merged].lane]>x)==right) ||
                          (s->kind==GGC_PICK && o->down!=right);
        f32        dy    = busy ? 5.5f*e : 0;
        f32        q     = side ? 1.0f : -1.0f;
        f32        z     = m->x + q*(m->w + 1);
        f32        z0    = x + (right ? 1.0f : -1.0f)*ggedge(s, o, dy, 1);
        ChartPt    p[]   = {{z0, o->y + dy}, {tx, o->y + dy}, {tx, m->y}, {z + 6*q, m->y}};
        ChartPaint color = ggpaint(g, s->branch, 1);
        ggpath(w, color, p, countof(p), 1);
        gghead(w, color, {z, m->y}, {-q, 0});
    }
}

static void ggcherries(DgDraw *w, ChartPaint p, f32 x, f32 y)
{
    f32     k   = 0.85f;
    ChartPt o[] = {{x - 3*k, y + k}, {x + 1.5f*k, y - 5.5f*k}, {x + 3*k, y + k}};
    dgpath(w, CI_PATH, p, o, countof(o), 1.4f*k);
    dgcircle(w, p, x - 3*k, y + 3*k, 2.7f*k, 0);
    dgcircle(w, p, x + 3*k, y + 3*k, 2.7f*k, 0);
}

static void ggcross(DgDraw *w, ChartPaint p, f32 x, f32 y)
{
    f32 r = 3.6f;
    dgseg(w, p, x - r, y - r, x + r, y + r, 2, 0);
    dgseg(w, p, x - r, y + r, x + r, y - r, 2, 0);
}

// A commit's mark, and which of its items is to be outlined.
static i32 ggdrawmark(DgDraw *w, GitGraph *g, GgCommit *c, GgMark *m)
{
    b32        in    = m->id.n > 0;
    b32        high  = c->type == GGL_HIGHLIGHT;
    b32        pick  = c->kind == GGC_PICK;
    b32        cross = c->type==GGL_REVERSE && !pick;
    ChartPaint line  = ggpaint(g, c->branch, 1);
    ChartPaint fill  = ggpaint(g, c->branch, high && in ? 0.42f : 0.18f);
    f32        x     = m->x;
    f32        y     = m->y;
    ChartItem *it    = 0;
    if (in || ggsquare(c, m)) {
        f32 round = high ? 3 : m->h;
        dgrect(w, fill, x - m->w, y - m->h, x + m->w, y + m->h, round, 0);
        it = dgrect(w, line, x - m->w, y - m->h, x + m->w, y + m->h, round, !in ? 2 : high ? 2.6f : 1.6f);
    } else if (pick || cross || c->kind==GGC_MERGE) {
        dgcircle(w, fill, x, y, m->w, 0);
        it = dgcircle(w, line, x, y, m->w, pick ? 1.6f : 2);
    } else {
        it = dgcircle(w, line, x, y, m->w, 0);
    }
    i32 r = csindex(&w->b, it);
    if (in) {
        f32 tx = pick || cross ? x + GG_ICON/2 - 0.5f : x;
        f32 at = x - m->id.w/w->f->u/2 - 1;
        if (c->kind == GGC_MERGE) {
            dgrect(w, line, x - m->w + 3, y - m->h + 3, x + m->w - 3, y + m->h - 3,
                   high ? 1 : m->h - 3, 1.2f);
        }
        if (pick) {
            ggcherries(w, line, at, y);
        } else if (cross) {
            ggcross(w, line, at, y);
        }
        dglines(w, dgpaint(pick ? CP_DIM : CP_TEXT), &m->id, tx, y - m->id.h/w->f->u/2, CA_CENTER,
                CHART_SMALL);
    } else if (pick) {
        ggcherries(w, line, x, y);
    } else if (cross) {
        ggcross(w, line, x, y);
    } else if (high) {
        dgrect(w, line, x - m->w + 4, y - m->h + 4, x + m->w - 4, y + m->h - 4, 1, 0);
    } else if (c->kind == GGC_MERGE) {
        dgcircle(w, line, x, y, 3.4f, 0);
    }
    return r;
}

static void gghit(DgDraw *w, i32 item, Str tip, f32 x0, f32 y0, f32 x1, f32 y1)
{
    ChartHit *h = cshit(&w->b, CH_BOX, item);
    h->x0  = dgx(w, x0);
    h->y0  = dgy(w, y0);
    h->x1  = dgx(w, x1);
    h->y1  = dgy(w, y1);
    h->tip = tip;
}

static void ggdraw(DgDraw *w, GitGraph *g, GgLayout *l)
{
    f32 u = w->f->u;
    for (i32 far = l->n-1; far >= 0; far--) {
        if (l->log) {
            ggdown(w, g, l, far);
        } else {
            ggalong(w, g, l, far);
        }
    }
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c     = g->commits + i;
        GgMark   *m     = l->marks + i;
        i32       align = m->mid ? CA_CENTER : CA_LEFT;
        gghit(w, ggdrawmark(w, g, c, m), c->tip, m->x - m->w, m->y - m->h, m->x + m->w, m->y + m->h);
        dglines(w, dgpaint(CP_DIM), &m->text[0], m->tx, m->ty, align, CHART_SMALL);
        dglines(w, dgpaint(m->dim ? CP_DIM : CP_TEXT), &m->text[1], m->tx + m->hang,
                m->ty + (m->hang>0 ? 0 : m->text[0].h/u), align, CHART_SMALL);
        for (i32 k = 0; k < c->ntags; k++) {
            GgTag *t = l->tags + c->tag + k;
            dgrect(w, dgpaint(CP_TEXT, 0.09f), t->x, t->y, t->x + t->w, t->y + t->h, 2, 0);
            dgrect(w, dgpaint(CP_DIM, 0.8f), t->x, t->y, t->x + t->w, t->y + t->h, 2, 1);
            dglines(w, dgpaint(CP_TEXT), &t->t, t->x + t->w/2, t->y + 1, CA_CENTER, CHART_SMALL);
        }
    }
    for (i32 i = 0; i<g->nbranches && g->names; i++) {
        GgLane    *v  = l->lanes + i;
        ChartItem *it = dgrect(w, ggpaint(g, i, 0.28f), v->x, v->y - v->h/2, v->x + v->w,
                               v->y + v->h/2, 4, 0);
        gghit(w, csindex(&w->b, it), g->branches[i].tip, v->x, v->y - v->h/2, v->x + v->w, v->y + v->h/2);
        dglines(w, dgpaint(CP_TEXT), &v->name, v->x + 6, v->y - v->h/2 + 1, CA_LEFT, CHART_SMALLBOLD);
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

// A diagram laid out, and how it is to be drawn.
struct DgPlan {
    SeqLayout    seq;
    Slice<DgBox> covers;
    BoxLayout    box;
    MindLayout   mind;
    SankeyLayout sankey;
    GgLayout     git;
    DgLines      title;           // of any but a sequence
    f32          x0, y0, x1, y1;  // all of it
    f32          px;              // pixels one of those is, at its own size
    f32          k;               // the size it is drawn at, of that
    b32          any;             // the same with more room than it takes
    b32          ok;              // 0: it takes more than it may
};

// A sequence, for text as wide as lets it fit, by halves; the narrowest,
// then smaller, if none does.
static DgPlan seqplan(Arena *a, DgFont *f, Diagram *d, f32 width)
{
    DgPlan r = {};
    if (!fits(a, 2*seqlayoutroom(d) + (2*(iz)d->nevents + 1)*(iz)sizeof(DgBox) + DGF_ROOM)) {
        return r;
    }
    f32 u    = f->u;
    i32 wrap = DG_WRAPMAX;
    f32 room = width - 2*u;  // half an outline around it all
    r.k   = 1;
    r.px  = 1;
    r.any = width<=0 || seqwidth(*a, f, d, wrap)<=room;
    if (!r.any) {
        f32 w    = seqwidth(*a, f, d, DG_WRAPMIN);
        f32 word = f->word;
        if (w > room) {  // long words broken, if that makes much of it larger
            f->word = (f32)DG_WORDMIN*u;
            f32 broken = seqwidth(*a, f, d, DG_WRAPMIN);
            b32 much   = dgmax(broken, room) < 0.85f*w;
            f->word = much ? f->word : word;
            w       = much ? broken : w;
        }
        wrap = DG_WRAPMIN;
        r.k  = w>room ? dgmax(width, 1)/(w + 2*u) : 1;
        for (i32 hi = DG_WRAPMAX; w<=room && hi-wrap>8;) {
            i32 mid = (wrap + hi)/2;
            if (seqwidth(*a, f, d, mid) <= room) {
                wrap = mid;
            } else {
                hi = mid;
            }
        }
    }
    r.seq    = seqlayout(a, f, d, (f32)wrap);
    r.covers = seqcovers(a, f, d, &r.seq);
    r.x0     = r.seq.x0 - u;
    r.y0     = r.seq.y0 - u;
    r.x1     = r.seq.x1 + u;
    r.y1     = r.seq.y1 + u;
    r.ok     = 1;
    return r;
}

enum : i32 { DG_TITLEWIDE = 200 };  // a title may be, over a narrow diagram

// What is in x0..x1 and y0..y1 of a plan, with a title above, which may be
// wide even if that isn't. any: it is the same for any greater width.
static void dgtitled(DgPlan *r, Arena *a, DgFont *f, Str title, f32 wide, f32 width, b32 any)
{
    f32 u    = f->u;
    f32 full = dgmax(r->x1, wide);
    f32 wrap = width>0 ? dgmax(r->x1, dgmin(width/u - 2, wide)) : full;
    r->title = dgwrap(a, f, title, CHART_BOLD, wrap*u);
    r->x0   -= 1;
    r->y0   -= 1 + (r->title.n ? r->title.h/u + 8 : 0);
    r->x1    = dgmax(r->x1, r->title.w/u) + 1;
    r->y1   += 1;
    r->px    = u;
    r->k     = width>0 ? dgmin(width/((r->x1 - r->x0)*u), 1) : 1;
    r->any   = any && r->k>=1 && (wrap>=full || r->title.n<=1);
    r->ok    = 1;
}

// Boxes and links.
static DgPlan boxplan(Arena *a, DgFont *f, Diagram *d, f32 width)
{
    enum : i32 {
        LAYOUTS = 7,    // more than boxbest keeps, but rarely, and the title
        POINTS  = 256,  // of a link's way, on average: far more than is usual
    };
    DgPlan r    = {};
    iz     room = LAYOUTS*(boxlayoutroom(d) + d->nlinks*POINTS*(iz)sizeof(ChartPt));
    if (!fits(a, 2*room + DGF_ROOM)) {
        return r;
    }
    Arena k = carve(a, room);
    r.box = boxbest(&k, *a, f, d, width>0 ? dgmax(width/f->u - 2, 1) : 0);
    if (r.box.ok && fits(&k, boxlayoutroom(d))) {
        r.x0 = r.box.x0;
        r.y0 = r.box.y0;
        r.x1 = r.box.x1;
        r.y1 = r.box.y1;
        dgtitled(&r, &k, f, d->title, DG_TITLEWIDE, width, r.box.any);
    }
    return r;
}

static DgPlan mindplan(Arena *a, DgFont *f, Diagram *d, f32 width)
{
    DgPlan r = {};
    if (!fits(a, 2*mindroom(d) + DGF_ROOM)) {
        return r;
    }
    f32 room = width>0 ? dgmax(width/f->u - 2, 1) : 0;
    r.mind = mindbest(a, f, d, room);
    r.x1   = (f32)r.mind.w;
    r.y1   = (f32)r.mind.h;
    if (r.mind.ok) {
        dgtitled(&r, a, f, d->title, DG_TITLEWIDE, width, r.mind.any);
    }
    return r;
}

// n*a/b, but no more than is of use for a layout.
static i32 sankeyscaled(i32 n, i32 a, i32 b)
{
    i64 r = (i64)n*a/b;
    return (i32)(r<1000000 ? r : 1000000);
}

static DgPlan sankeyplan(Arena *a, DgFont *f, Diagram *d, f32 width, f32 height)
{
    DgPlan r = {};
    if (!fits(a, 2*sankeyroom(d) + DGF_ROOM)) {
        return r;
    }
    i32 w = width>0       ? grmax((i32)(width/f->u) - 2, 1) : 0;
    i32 h = w && height>0 ? grmax((i32)dgmin(height/f->u, 1e6f) - 2, 1) : 0;
    if (h && d->title.len) {
        Arena   k     = *a;
        DgLines title = dgwrap(&k, f, d->title, CHART_BOLD, (f32)w*f->u);
        h = grmax(h - (i32)(title.h/f->u) - 9, 1);
    }

    // One too large for its room is made smaller, as if that were larger:
    // high enough, and as much wider. There its names may take fewer lines,
    // so that a less high one may do, unless they take more again in that.
    i32  *order = alloc<i32>(a, (iz)d->sankey->nnodes + d->sankey->nflows);
    Arena t     = *a;
    i32   high  = h;
    i32   low   = h;  // for its width
    for (i32 i = 0; i < 4; i++) {
        i32 wide = h ? sankeyscaled(w, high, h) : w;
        t        = *a;
        r.sankey = sankeylayout(&t, f, d, wide, high, order);
        low      = h && r.sankey.w>wide ? grmax(low, sankeyscaled(h, r.sankey.w, w)) : low;
        i32 need = grmax(low, r.sankey.least);
        if (!h || !r.sankey.ok || need==high || (need<high && !(i&1))) {
            break;
        }
        high = need==low && need<high ? (low + high)/2 : need;
    }
    *a   = t;
    r.x1 = (f32)r.sankey.w;
    r.y1 = (f32)r.sankey.h;
    if (r.sankey.ok) {
        f32 wide = h ? (f32)w : (f32)DG_TITLEWIDE;  // as it was measured
        dgtitled(&r, a, f, d->title, wide, width, r.sankey.any && !h);
    }
    return r;
}

static DgPlan ggplan(Arena *a, DgFont *f, Diagram *d, f32 width)
{
    DgPlan r = {};
    if (!fits(a, 2*ggroom(d) + DGF_ROOM)) {  // one across, then a log
        return r;
    }
    f32 word = f->word;
    f->word = GG_WORD*f->u;
    r.git   = ggbest(a, f, d->git, width>0 ? dgmax(width/f->u - 2, 1) : 0);
    f->word = word;
    r.x1    = r.git.w;
    r.y1    = r.git.h;
    dgtitled(&r, a, f, d->title, DG_TITLEWIDE, width, r.git.any);
    return r;
}

static void dgdraw(DgDraw *w, Diagram *d, DgPlan *p)
{
    if (d->nnodes) {
        boxdraw(w, d, &p->box);
    } else if (d->nmind) {
        minddraw(w, d, &p->mind);
    } else if (d->sankey) {
        sankeydraw(w, d, &p->sankey);
    } else if (d->git) {
        ggdraw(w, d->git, &p->git);
    } else {
        seqdraw(w, d, &p->seq, p->covers);
    }
    dglines(w, dgpaint(CP_TEXT), &p->title, 0, p->y0 + 1, CA_LEFT, CHART_BOLD);
}

// A diagram laid out to be at most width wide, or as wide as it would be
// with room to spare if width is 0, at unit pixels a unit. With a height,
// it is laid out for room to spare, or a Sankey diagram to fill what there
// is, then made smaller to fit in width by height. When it takes more time,
// memory or items than it may, why is set and len is 0.
static ChartScene diagramscene(Arena *perm, Arena scratch, Diagram *d, f32 width, f32 unit,
                               ChartMeasure *m, f32 height = 0)
{
    ChartScene r    = {};
    byte      *save = perm->beg;
    f32        u    = unit>0 && unit<1000 ? unit : 1;
    DgPlan     p    = {};
    DgFont     f    = {};
    if (fits(&scratch, DGF_ROOM)) {
        width = width>0 && width<1e6f ? width : 0;
        f32 room = height>0 ? 0 : width;
        f = dgfont(&scratch, m, u, 1);
        p = d->nnodes ? boxplan(&scratch, &f, d, room) :
            d->nmind  ? mindplan(&scratch, &f, d, room) :
            d->sankey ? sankeyplan(&scratch, &f, d, width, height) :
            d->git    ? ggplan(&scratch, &f, d, room) : seqplan(&scratch, &f, d, room);
    }
    if (p.ok && height>0) {
        p.k = dgmin(p.k, dgmin(dgmax(width, 1)/((p.x1 - p.x0)*p.px), height/((p.y1 - p.y0)*p.px)));
    }
    f32    k = p.k;
    DgDraw w = {};
    w.b.perm = perm;
    w.b.m    = m;
    w.b.u    = u;
    w.f      = &f;
    w.k      = k;
    w.s      = u*k;
    w.at     = p.px*k;
    w.x0     = p.x0;
    w.y0     = p.y0;
    if (p.ok) {
        dgdraw(&w, d, &p);
    }
    if (p.ok && w.n<=DG_ITEMMAX) {
        w.b.hcap  = d->sankey ? d->sankey->nnodes + d->sankey->nflows :
                    d->git    ? d->git->ncommits + (d->git->names ? d->git->nbranches : 0) : 0;
        w.b.items = chartalloc<ChartItem>(perm, w.n);
        w.b.hits  = chartalloc<ChartHit>(perm, w.b.hcap);
    }
    w.b.full = !w.b.items || !w.b.hits;
    if (!w.b.full) {
        w.b.cap = w.n;
        w.n     = 0;
        w.keep  = 1;
        dgdraw(&w, d, &p);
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
        fit[CHART_SLANT] = dgmin(fit[CHART_SLANT], fit[CHART_SMALL]);  // side by side in a table
        fit[CHART_SMALL] = fit[CHART_SLANT];
        if (d->sankey) {  // and a name and its value one over the other
            fit[CHART_SMALL]     = dgmin(fit[CHART_SMALL], fit[CHART_SMALLBOLD]);
            fit[CHART_SMALLBOLD] = fit[CHART_SMALL];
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
    r.hits  = w.b.hits;
    r.nhits = w.b.nhits;
    r.name  = d->name;
    r.w     = chartf32((p.x1 - p.x0)*w.at);
    r.h     = chartf32((p.y1 - p.y0)*w.at);
    r.px1   = r.w;
    r.py1   = r.h;
    r.any   = p.any && k>=1;
    return r;
}
