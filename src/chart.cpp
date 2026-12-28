// Charts from Vega-Lite specs (issue #28, part 4)
//
// Four stages: parse a spec into a ChartSpec, or a reason it isn't drawn
// here; load its data (inline at parse, or a file's bytes, chartload);
// prepare it (transforms, aggregation, stacks, scales); and lay it out as
// a scene of simple items at a width. Free of ImGui, md4c and os_*, so
// the unit tests and the fuzzer include it, and with nothing static that
// changes, since data and preparing run on pool threads.
//
// No libm: floor, powers of ten and decimal exponents are written here,
// which also keeps every result, golden scenes included, the same on
// every platform. Every allocation that grows with the input is checked
// first (chartalloc), so too much data, or too small an arena, is a
// reason ("too much data"), never an exit.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    CHART_SPECMAX  = (iz)2 << 20,  // bytes of spec
    CHART_JSONMAX  = (iz)2 << 20,  // bytes of a JSON data file
    CHART_CSVMAX   = (iz)8 << 20,  // bytes of a CSV or TSV data file
    CHART_ROWMAX   = 100000,
    CHART_MARKMAX  = 10000,
    CHART_LAYERMAX = 64,           // layers, nested ones flattened
    CHART_FIELDMAX = 256,          // distinct fields a spec reads
    CHART_WHYMAX   = 160,          // bytes of a reason
    CHART_EXPRMAX  = 4096,         // bytes of an expression
    CHART_NESTMAX  = 64,           // an expression's nesting
    CHART_LINEMAX  = 16,           // a text mark's lines, the rest dropped
};


// The contract with ui.cpp, chart_test.cpp and main_fuzz.cpp

enum : i32 {
    CHART_SMALL,      // axis labels, legend labels, tick text, text marks
    CHART_TEXT,       // axis and legend titles, subtitle
    CHART_BOLD,       // the chart's title
    CHART_SMALLBOLD,  // bold text marks
    CHART_SLANT,      // small, italic, for a diagram
    CHART_FONTS
};

// Text measured by the caller: ImGui's fonts in ui.cpp, fixed in tests
// (6 units a code point, line heights 12, 14, 14, 12 at unit 1). A text
// item's scale multiplies both, a width only nearly: it is as drawn, at a
// size in whole pixels.
struct ChartMeasure {
    f32  (*width)(void *ctx, i32 font, f32 scale, Str s);
    f32  lineh[CHART_FONTS];
    void *ctx;
};

// What paints an item: a theme role, a series color, a point on the
// quantitative ramp, or a color the spec wrote (#rgb, #rrggbb, or one of
// CSS's named colors: chartrgb), as it is or made to read on the theme.
enum : i32 {
    CP_TEXT,      // text, the title
    CP_DIM,       // axis lines, ticks, labels' second tone
    CP_RULE,      // grid lines
    CP_BG,        // the panel behind (a donut's hole, text on bars)
    CP_SERIES,    // series[index % 10]
    CP_RAMP,      // ramp[0] to ramp[1] at t in [0, 1]
    CP_RGB,       // rgb, as IM_COL32 packs it (red in the low byte)
    CP_HUE,       // rgb as a line on the theme's backgrounds, its hue
                  // kept (theme.cpp's themehue)
};
struct ChartPaint {
    i32 kind;
    i32 index;
    f32 t;
    u32 rgb;
    f32 opacity;  // 0 to 1
};

struct ChartPt { f32 x, y; };

enum : i32 {
    CI_RECT,      // x0,y0 to x1,y1, filled, or stroked when stroke > 0,
                  // its corners rounded by r1
    CI_SEGMENT,   // x0,y0 to x1,y1, width stroke, dashed by dash
    CI_PATH,      // pts, a polyline of width stroke, closed if closed,
                  // dashed by dash
    CI_FILL,      // pts, a polygon filled: the top edge left to right, then
                  // the bottom edge right to left (2n points), drawn as
                  // the quads between consecutive top and bottom points
    CI_ARC,       // center x0,y0, radii r0 (inner) to r1, angles a0 to a1
                  // in radians, 0 up (12 o'clock), clockwise, filled, or
                  // its outline stroked when stroke > 0
    CI_CIRCLE,    // center x0,y0, radius r1, filled or stroked
    CI_SQUARE,    // center x0,y0, half side r1, filled or stroked
    CI_TEXT,      // a line of text at x0,y0 (see align, baseline), in
                  // font at scale times its size
    CI_POLY,      // pts, a convex polygon, clockwise on the screen,
                  // filled, or stroked when stroke > 0
    CI_BAND,      // a ribbon r1 high all along, its top through pts from
                  // left to right, level or in an S from one to the next
                  // (chartbandy), filled from paint to last
};
enum : i32 { CA_LEFT, CA_CENTER, CA_RIGHT };
enum : i32 { CB_TOP, CB_MIDDLE, CB_BOTTOM };

struct ChartItem {
    i32        kind;
    ChartPaint paint;
    ChartPaint last;      // a band's at its right end
    f32        x0, y0, x1, y1;
    f32        r0, r1, a0, a1;
    f32        stroke;    // 0 for filled; under a text, 0 for none
    f32        dash;      // a dash's length, each with a gap of 3/4 of it
                          // after; 0 for a solid line
    ChartPt   *pts;
    i32        npts;
    b32        closed;
    Str        text;
    i32        font;
    f32        scale;     // text's size, of its font's: 0 for 1
    i32        align;
    i32        baseline;
    i32        clip;      // 1: clip to the plot rectangle
};

// A mark the mouse can point at, and what its tooltip says
enum : i32 { CH_BOX, CH_POINT, CH_ARC, CH_LINE, CH_BAND };
struct ChartHit {
    i32  kind;
    f32  x0, y0, x1, y1;  // CH_BOX; CH_LINE: its ends; CH_POINT: x0,y0 the point;
                          // CH_BAND: x0,y0 a place in the item, which it is
    f32  r0, r1, a0, a1;  // CH_ARC, center x0,y0
    i32  item;            // the item to outline, or -1
    Str  tip;             // "field: value" lines, \n between, formatted
};

struct ChartScene {
    ChartItem *items;
    iz         len;
    ChartHit  *hits;
    iz         nhits;
    f32        w, h;      // the whole chart, units
    f32        px0, py0, px1, py1;  // the plot rectangle
    b32        any;       // the same at any greater width (diagram.cpp)
    Str        name;      // accessible name: description, title, or made
    Str        why;       // set (and len 0) when it can't be drawn
};

enum : i32 { CF_CSV, CF_TSV, CF_JSON };
struct ChartUrl { Str url; i32 format; Str property; };


// The parsed spec
//
// Vega-Lite's names, cut to the subset drawn here. A spec is flattened to
// its unit layers (ChartLayer), each with its mark, its encodings with
// what it inherited folded in, its transforms (its parents' first), and
// its data: an inline table, or null for the one data file (ChartSpec's
// url) that chartload reads.

// Measurement types. CT_NONE: not stated, which prepare settles from the
// column's inferred type (ChartCol).
enum : i32 { CT_NONE, CT_QUANT, CT_TEMPORAL, CT_ORDINAL, CT_NOMINAL };

enum : i32 {
    CM_BAR, CM_LINE, CM_AREA, CM_POINT, CM_CIRCLE, CM_SQUARE, CM_RULE,
    CM_TEXT, CM_TICK, CM_RECT, CM_ARC, CM_N
};
static Str const chartmarks[] = {
    "bar", "line", "area", "point", "circle", "square", "rule", "text",
    "tick", "rect", "arc",
};

enum : i32 {
    CC_X, CC_Y, CC_X2, CC_Y2, CC_COLOR, CC_XOFFSET, CC_YOFFSET, CC_THETA,
    CC_TEXT, CC_DETAIL, CC_OPACITY, CC_SIZE, CC_N
};
static Str const chartchans[] = {
    "x", "y", "x2", "y2", "color", "xOffset", "yOffset", "theta", "text",
    "detail", "opacity", "size",
};

enum : i32 { CD_NONE, CD_FIELD, CD_DATUM, CD_VALUE };

enum : i32 {
    CG_NONE, CG_COUNT, CG_SUM, CG_MEAN, CG_MEDIAN, CG_MIN, CG_MAX,
    CG_DISTINCT
};

// Time units: dates truncated (chartunit). Those without a year land in
// 2012, as Vega-Lite's do, and day is a weekday: 2012-01-01 (a Sunday)
// to 2012-01-07.
enum : i32 {
    CU_NONE, CU_YEAR, CU_YEARMONTH, CU_YEARMONTHDATE, CU_YEARMONTHDATEHOURS,
    CU_MONTH, CU_DATE, CU_DAY, CU_HOURS
};
static Str const chartunits[] = {
    "", "year", "yearmonth", "yearmonthdate", "yearmonthdatehours", "month",
    "date", "day", "hours",
};

enum : i32 {
    CS_DEFAULT,     // ascending for discrete fields, input order else
    CS_ASCENDING,
    CS_DESCENDING,
    CS_NONE,        // null: input order
    CS_CHANNEL,     // by another channel's values ("-y": descending)
    CS_LIST,        // values first in the listed order
    CS_FIELD,       // by an aggregate (sortop) of another field
};
enum : i32 { CK_DEFAULT, CK_ZERO, CK_NORMALIZE, CK_NONE };
enum : i32 { CL_DEFAULT, CL_LINEAR, CL_LOG };
enum : i32 { CN_LINEAR, CN_STEP, CN_STEPBEFORE, CN_STEPAFTER, CN_MONOTONE };
enum : i32 { CO_DEFAULT, CO_RIGHT, CO_BOTTOM };
enum : i32 { CX_FILTER, CX_FOLD, CX_CALC };
enum : i32 {
    CQ_TRUE,    // a selection's filter, ignored: every row
    CQ_EQUAL, CQ_ONEOF, CQ_RANGE, CQ_LT, CQ_LTE, CQ_GT, CQ_GTE, CQ_VALID,
    CQ_AND, CQ_OR, CQ_NOT,
    CQ_EXPR,    // an expression, true as JavaScript takes it
};

// A value the spec writes (a datum, a filter's operand, a domain or sort
// value), read every way prepare may need it: as text, as a number, and
// as a time. Null is all three missing.
struct ChartLit {
    Str str;   // null data when null; numbers as JavaScript prints them
    f64 num;   // NaN unless a number, or a string of one
    f64 time;  // epoch ms: a number, an ISO date string, a DateTime
};

// An axis or a legend
struct ChartGuide {
    Str title;        // null data: the field's title
    b32 notitle;      // title null or ""
    b32 hide;         // axis or legend null
    i32 grid;         // -1 default, 0, 1
    Str format;       // d3's number or time format, checked; empty: default
    i32 formattype;   // CT_NONE, CT_QUANT (number) or CT_TEMPORAL (time)
    i32 orient;       // a legend's: CO_*
    f64 tickminstep;  // 0 for none
    f64 labellimit;   // the widest label, 0 default, -1 any
};

struct ChartScale {
    i32       type;      // CL_*
    b32       identity;  // scale null: values are colors (or positions)
    i32       zero;      // -1 default, 0, 1
    i32       nice;      // -1 default, 0, 1
    b32       reverse;
    f64       padding;   // units left at both ends of a linear one or a time's
    ChartLit *domain;    // explicit, in order: a pair or a list
    i32       ndomain;
    ChartLit  dmin;      // domainMin, domainMax: null when not given
    ChartLit  dmax;
    u32      *range;     // a color channel's colors (IM_COL32)
    i32       nrange;
};

// One channel's definition
struct ChartDef {
    i32        kind;       // CD_*
    i32        field;      // index into ChartSpec's fields, -1 none
    Str        name;       // the field without escapes, for tips
    i32        type;       // CT_*, defaults applied (bin, aggregate, ...)
    i32        aggregate;  // CG_*
    i32        bin;        // maxbins, 0 when not binned
    i32        timeunit;   // CU_*
    i32        sort;       // CS_*
    i32        sortchan;   // CS_CHANNEL: CC_*
    b32        sortdesc;   // CS_CHANNEL, CS_FIELD: descending
    i32        sortfield;  // CS_FIELD: a field index, -1 for count
    i32        sortop;     // CS_FIELD: CG_*, CG_NONE when not given
    ChartLit  *sortlist;   // CS_LIST
    i32        nsort;
    i32        stack;      // CK_*
    ChartScale scale;
    ChartGuide guide;      // the axis (x, y, x2, y2, offsets, theta) or
                           // legend (color, opacity, size)
    Str        title;      // given, or Vega-Lite's ("Sum of sales");
                           // empty when hidden (null)
    Str        format;     // the definition's own (text, tips), checked
    i32        formattype; // CT_NONE, CT_QUANT or CT_TEMPORAL
    ChartLit   lit;        // CD_DATUM, CD_VALUE
    u32        rgb;        // a color value, IM_COL32
    b32        hasrgb;
};

struct ChartMark {
    i32 type;         // CM_*
    b32 fills;        // painted by its fill (rgb), else by its stroke
    u32 rgb;          // color, overridden by fill (fills) or stroke
    b32 hasrgb;
    u32 stroke;       // the outline of a mark that fills, IM_COL32
    b32 hasstroke;
    i32 strokekind;   //   in that color, CP_RGB, else the theme's: CP_TEXT, CP_BG
    u32 fill;         // a hollow point's inside, IM_COL32
    b32 hasfill;
    f64 opacity;      // -1 default, else 0 to 1
    f64 fillopacity;  // -1 default, else 0 to 1
    f64 strokeopacity;
    i32 filled;       // -1 default, 0, 1
    f64 size;         // -1 default: points' area, bars' width, text's px
    f64 strokewidth;  // -1 default
    f64 fontsize;     // -1 default, text's px
    b32 bold;
    f64 limit;        // text's width, px, 0 for none
    Str linebreak;    // splits text into lines, empty for none
    i32 point;        // lines' points: 0 none, 1 filled, 2 hollow
    i32 interp;       // CN_*
    b32 lies;         // orient is horizontal: it extends along x, if y could be too
    b32 joins;        // a line goes on over missing values
    f64 inner;        // arcs' radii, -1 default
    f64 outer;
    i32 align;        // -1 default, CA_*
    i32 baseline;     // -1 default, CB_*
    f64 dx, dy;
    b32 square;       // point's shape
    b32 notip;        // its tooltip is null
    Str text;         // a text mark's constant text
};

// An expression: a subset of Vega's (filter and calculate), as a tree.
// Operands and arguments are kid, kid->next, and so on. Binary operators
// of one precedence, left to right, are one chain: its first operand,
// then each joined to the value so far by its join (a CE_ binary
// operator), so a long a + b - c + ... nests no deeper than its parts.
enum : i32 {
    CE_LIT, CE_FIELD, CE_CALL,
    CE_NOT, CE_NEG, CE_POS,
    CE_MUL, CE_DIV, CE_MOD, CE_ADD, CE_SUB,
    CE_LT, CE_LTE, CE_GT, CE_GTE, CE_EQ, CE_NE, CE_SEQ, CE_SNE,
    CE_AND, CE_OR, CE_COND, CE_CHAIN,
};
enum : i32 {
    CEF_ISVALID, CEF_ISNUMBER, CEF_ISSTRING, CEF_ISBOOLEAN, CEF_TONUMBER,
    CEF_TOSTRING, CEF_TOBOOLEAN, CEF_ABS, CEF_ROUND, CEF_FLOOR, CEF_CEIL,
    CEF_SQRT, CEF_MIN, CEF_MAX,
    CEF_YEAR, CEF_MONTH, CEF_DATE, CEF_DAY, CEF_HOURS, CEF_MINUTES,
    CEF_SECONDS,  // the time parts, last
};

// A value as JavaScript has it. Zero is undefined.
enum : i32 { CV_UNDEF, CV_NULL, CV_NUM, CV_STR, CV_BOOL };
struct ChartVal {
    i32 type;  // CV_*
    f64 num;   // CV_NUM; CV_BOOL: 0 or 1
    Str str;   // CV_STR
    b32 time;  // CV_NUM: a Date's (or a temporal column's), epoch ms
};

struct ChartExpr {
    i32        op;      // CE_*
    i32        join;    // a chain's operand after the first: its operator
    i32        fn;      // CE_CALL: CEF_*
    i32        field;   // CE_FIELD: index into ChartSpec's fields
    ChartVal   lit;     // CE_LIT
    i32        height;  // 1 for a leaf
    ChartExpr *kid;
    ChartExpr *next;
};

// A filter's predicate, a tree
struct ChartPred {
    i32        op;        // CQ_*
    i32        field;     // index into ChartSpec's fields
    i32        timeunit;  // CU_*, applied to the field first
    ChartLit  *lits;      // equal 1, oneOf n, range 2 (null: open), lt.. 1
    i32        nlits;
    b32        valid;     // CQ_VALID: wanted validity
    ChartPred *kids;      // and, or: n; not: 1
    i32        nkids;
    ChartExpr *expr;      // CQ_EXPR
};

struct ChartXform {
    i32        kind;    // CX_*
    ChartPred *pred;    // CX_FILTER
    i32       *fold;    // CX_FOLD: field indices
    i32        nfold;
    i32        askey;   // CX_FOLD: the output fields, derived
    i32        asval;
    ChartExpr *expr;    // CX_CALC: its value, into the field as
    i32        as;
};

// A field the spec reads, and how: from the first use on, a field's
// column in every table is the field's index here.
struct ChartField {
    Str name;     // as the spec writes it
    Str shown;    // as text shows it: valid UTF-8
    i32 want;     // CT_TEMPORAL over CT_QUANT over the rest, as read
    b32 needstr;  // read as text: nominal, ordinal, text, detail, distinct
    b32 derived;  // a fold's output, not the data's
    b32 exprs;    // read by an expression: its JavaScript values kept
};


// The data
//
// A ChartTable holds rows by columns, one column per field the spec
// reads (ChartSpec's fields, in that order: a ChartDef's field indexes
// both). Per row a column holds:
// - num: the value as a number, NaN for null or not a number. A
//   temporal column holds epoch milliseconds, wall clock taken as UTC.
// - str: the text, null data for null; JSON numbers as JavaScript
//   prints them. Kept for nominal columns and fields read as text
//   (ChartField's needstr), and else null, when labels format num.
//   Equal strings in a column share their bytes (interned), so grouping
//   may compare pointers before bytes.
// A field the data lacks has found 0 and null arrays: every row null
// (chartcellnum, chartcellstr). Stage 2's tables (folds, aggregates) take
// the same shape, so aggregation is a pass over arrays, and scales read
// num directly.
//
// Expressions see values as Vega's datum holds them, not as the column
// was typed, so a field an expression reads (ChartField's exprs) also
// keeps, per row, its kind (js: CV_*, or CJ_TIME for a Date), its number
// (jsnum: CV_NUM's, CV_BOOL's 0 or 1, CJ_TIME's epoch ms) and its text
// (jsstr: CV_STR's, null data for empty, maybe str itself). Inline JSON
// gives each value's JSON type. CSV and TSV give each column's values
// one type, as vega-loader's auto parse that Vega-Lite asks for url data
// does, from the loader's own inference: numbers, else Dates, else
// booleans (true and false), else text; an empty cell is "" in a text
// column, else null.

enum : u8 { CJ_TIME = CV_BOOL + 1 };

struct ChartCol {
    f64 *num;
    Str *str;
    i32  type;   // CT_QUANT, CT_TEMPORAL, CT_NOMINAL; CT_NONE: no values
    b32  found;
    u8  *js;
    f64 *jsnum;
    Str *jsstr;
};

struct ChartTable {
    ChartCol *cols;   // ChartSpec's nfields of them
    i32       ncols;
    iz        nrows;
};

struct ChartLayer {
    ChartMark   mark;
    ChartDef    enc[CC_N];
    ChartXform *xforms;
    i32         nxforms;
    ChartTable *values;   // inline data, or null: the data file's
};

struct ChartSpec {
    Str         title;        // lines joined with \n
    Str         subtitle;
    Str         description;
    f64         width;        // spec px, 0 when not given
    f64         height;
    b32         wcontainer;   // "container"
    b32         hcontainer;
    f64         wstep;        // {"step": n}: px per discrete value
    f64         hstep;
    ChartLayer *layers;
    i32         nlayers;
    ChartField *fields;
    i32         nfields;
    ChartUrl    url;          // null url: all data inline
    b32         hues;         // its colors are hues, which each theme adapts
};

static f64 chartnan()
{
    return __builtin_nan("");
}

static f64 chartcellnum(ChartCol *c, iz row)
{
    return c->num ? c->num[row] : chartnan();
}

static Str chartcellstr(ChartCol *c, iz row)
{
    return c->str ? c->str[row] : Str{};
}

// A row's value as JavaScript has it, from js when kept. Else as the
// column holds it: text in a text column (true and false as booleans),
// else its number, a time as epoch ms, null when missing.
static ChartVal chartjsval(ChartCol *c, iz row)
{
    ChartVal r = {};
    if (!c->found) {
        return r;
    } else if (c->js) {
        r.type = c->js[row]==CJ_TIME ? (i32)CV_NUM : c->js[row];
        r.num  = c->jsnum[row];
        r.time = c->js[row] == CJ_TIME;
        r.str  = r.type!=CV_STR ? Str{} : c->jsstr[row].data ? c->jsstr[row] : Str("");
        return r;
    }
    f64 num = chartcellnum(c, row);
    Str str = chartcellstr(c, row);
    if (str.data && (c->type==CT_NOMINAL || num!=num)) {
        b32 t = str == "true";
        r.type = t || str=="false" ? CV_BOOL : CV_STR;
        r.num  = t;
        r.str  = r.type==CV_STR ? str : Str{};
    } else if (num == num) {
        r.type = CV_NUM;
        r.num  = num;
        r.time = c->type == CT_TEMPORAL;
    } else {
        r.type = CV_NULL;
    }
    return r;
}

static void chartjsput(ChartCol *c, iz row, ChartVal v)
{
    c->js[row]    = (u8)(v.type==CV_NUM && v.time ? CJ_TIME : v.type);
    c->jsnum[row] = v.num;
    c->jsstr[row] = v.type==CV_STR ? v.str : Str{};
}


// Math without libm

static b32 chartfinite(f64 v)
{
    return v-v == 0;  // false for NaN and the infinities
}

// The integer at or below v. Magnitudes past 2^52, already integers, and
// NaN come back as they are.
static f64 chartfloor(f64 v)
{
    if (!(v>-4e15 && v<4e15)) {
        return v;
    }
    f64 i = (f64)(i64)v;
    return i - (f64)(v < i);
}

static f64 chartceil(f64 v)
{
    return -chartfloor(-v);
}

// v within lo and hi, and NaN as lo, so that what's clamped may be cast.
static f64 chartclampf(f64 v, f64 lo, f64 hi)
{
    return !(v>=lo) ? lo : v>hi ? hi : v;
}

// The sine and cosine of a finite angle in radians: reduced to a quarter
// turn about 0, then Taylor series (error below 1e-12). Labels of arcs
// alone need them.
struct ChartSinCos { f64 sin, cos; };

static ChartSinCos chartsincos(f64 a)
{
    f64 const halfpi = 1.5707963267948966;
    ChartSinCos r = {0, 1};
    if (!(a>-1e9 && a<1e9)) {
        return r;
    }
    f64 k  = chartfloor(a/halfpi + 0.5);
    f64 x  = a - k*halfpi;
    f64 x2 = x*x;
    f64 s  = x*(1 - x2/6*(1 - x2/20*(1 - x2/42*(1 - x2/72*(1 - x2/110*(1 - x2/156))))));
    f64 c  = 1 - x2/2*(1 - x2/12*(1 - x2/30*(1 - x2/56*(1 - x2/90*(1 - x2/132)))));
    switch ((i64)k & 3) {
    case 0: r.sin =  s; r.cos =  c; break;
    case 1: r.sin =  c; r.cos = -s; break;
    case 2: r.sin = -s; r.cos = -c; break;
    case 3: r.sin = -c; r.cos =  s; break;
    }
    return r;
}

static i64 chartfloordiv(i64 a, i64 b)
{
    return (a>=0 ? a : a-(b-1)) / b;
}

// floor(log10(v)) of a positive finite v: an estimate from the binary
// exponent, as printjsonnum makes it, corrected by a step.
static i32 chartexp10(f64 v)
{
    u64 bits;
    __builtin_memcpy(&bits, &v, 8);
    i32 e2 = (i32)(bits>>52 & 0x7ff) - 1023;
    if (e2 == -1023) {
        u64 m = bits & (((u64)1<<52) - 1);
        e2 = -1074 + 63 - __builtin_clzll(m|1);  // subnormal
    }
    i32 e10 = (e2 * 78913) >> 18;
    f64 x   = jsonscale(v, -e10);
    if (x >= 10) {
        e10++;
    } else if (x < 1) {
        e10--;
    }
    return e10;
}

static f64 chartpow10(i32 e)
{
    return jsonscale(1, e);
}

// A Buf over a stack array, for short text known to fit: with no arena,
// it can't grow.
static Buf chartstackbuf(u8 *data, iz cap)
{
    Buf b = {};
    b.data = data;
    b.cap  = cap;
    return b;
}


// Memory: every allocation the input sizes is checked, as json.cpp does

// alloc<T> of n (at least one), or null when the arena hasn't the room.
template<typename T>
static T *chartalloc(Arena *a, iz n)
{
    iz size = (iz)sizeof(T);
    n = n<1 ? 1 : n;
    iz most = (iz)1 << (sizeof(iz)==8 ? 40 : 30);  // its product fits too
    if (n>most/size || !fits(a, (n+1)*size + (iz)alignof(T))) {
        return 0;
    }
    return alloc<T>(a, n);
}

// Text shown is valid UTF-8: specs and data may hold anything, so where
// their strings are kept, each invalid sequence and each surrogate (a
// JSON escape's lone half) becomes U+FFFD. Into d (null: just count) the
// fixed text, at most 3*s.len bytes; its length.
static iz chartfixutf8(u8 *d, Str s)
{
    iz n = 0;
    for (iz i = 0; i < s.len;) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        b32 ok = c>=0 && !(c>=0xd800 && c<=0xdfff);
        Str t  = ok ? span(s.data+at, s.data+i) : Str("\xef\xbf\xbd");
        if (d) copybytes(d+n, t.data, t.len);
        n += t.len;
    }
    return n;
}

static b32 chartvalid(Str s)
{
    for (iz i = 0; i < s.len;) {
        i32 c = utf8strict(s, &i);
        if (c<0 || (c>=0xd800 && c<=0xdfff)) {
            return 0;
        }
    }
    return 1;
}

// A reason a chart isn't drawn, built without allocating. The first one
// set stays.
struct ChartWhy {
    u8  buf[CHART_WHYMAX];
    i32 len;
    b32 set;
};

static void whyput(ChartWhy *w, Str s)
{
    for (iz i = 0; i<s.len && w->len<CHART_WHYMAX; i++) {
        w->buf[w->len++] = s[i];
    }
}

// The reason: a, then a name from the spec cut to 40 bytes (controls and
// invalid UTF-8 shown as ?), then b.
static void whyset(ChartWhy *w, Str a, Str name = {}, Str b = {})
{
    if (w->set) {
        return;
    }
    w->set = 1;
    whyput(w, a);
    for (iz i = 0; i < name.len;) {
        iz  at = i;
        i32 c  = utf8strict(name, &i);
        if (at >= 40) {
            whyput(w, "…");
            break;
        }
        b32 bad = c<0x20 || c==0x7f || (c>=0xd800 && c<=0xdfff);
        whyput(w, bad ? Str("?") : span(name.data+at, name.data+i));
    }
    whyput(w, b);
}

// The reason in perm, or a literal when even that doesn't fit.
static Str whystr(Arena *perm, ChartWhy *w)
{
    u8 *p = chartalloc<u8>(perm, w->len);
    if (!p) {
        return "too much data";
    }
    copybytes(p, w->buf, w->len);
    return {p, w->len};
}


// Values

// Exact arithmetic for reading and printing numbers (chartnearest,
// printjsnum): a natural number in 32-bit limbs, least significant
// first, room for any f64's scaled bounds (at most about 1200 bits).
struct ChartBig {
    u32 w[48];
    i32 n;
};

static ChartBig cbnum(u64 v)
{
    ChartBig r = {};
    for (; v; v >>= 32) {
        r.w[r.n++] = (u32)v;
    }
    return r;
}

static void cbmul(ChartBig *a, u32 m)
{
    u64 c = 0;
    for (i32 i = 0; i < a->n; i++) {
        u64 t = (u64)a->w[i]*m + c;
        a->w[i] = (u32)t;
        c = t >> 32;
    }
    if (c) {
        assert(a->n < countof(a->w));
        a->w[a->n++] = (u32)c;
    }
}

static void cbshl(ChartBig *a, i32 bits)
{
    for (; bits >= 31; bits -= 31) {
        cbmul(a, 1u<<31);
    }
    cbmul(a, 1u<<bits);
}

static void cbpow10(ChartBig *a, i32 e)
{
    for (; e >= 9; e -= 9) {
        cbmul(a, 1000000000);
    }
    for (; e > 0; e--) {
        cbmul(a, 10);
    }
}

static ChartBig cbadd(ChartBig *a, ChartBig *b)
{
    ChartBig r = {};
    u64      c = 0;
    r.n = a->n>b->n ? a->n : b->n;
    for (i32 i = 0; i < r.n; i++) {
        u64 t = c + (i<a->n ? a->w[i] : 0) + (i<b->n ? b->w[i] : 0);
        r.w[i] = (u32)t;
        c = t >> 32;
    }
    if (c) {
        assert(r.n < countof(r.w));
        r.w[r.n++] = (u32)c;
    }
    return r;
}

static void cbsub(ChartBig *a, ChartBig *b)  // a >= b
{
    i64 c = 0;
    for (i32 i = 0; i < a->n; i++) {
        i64 t = (i64)a->w[i] - (i<b->n ? b->w[i] : 0) - c;
        c = t < 0;
        a->w[i] = (u32)(t + (c ? (i64)1<<32 : 0));
    }
    for (; a->n && !a->w[a->n-1]; a->n--) {}
}

static i32 cbcmp(ChartBig *a, ChartBig *b)
{
    if (a->n != b->n) {
        return a->n<b->n ? -1 : 1;
    }
    for (i32 i = a->n-1; i >= 0; i--) {
        if (a->w[i] != b->w[i]) return a->w[i]<b->w[i] ? -1 : 1;
    }
    return 0;
}

// The f64 nearest m*10^e (ties to even), from z, an estimate within a
// few ulps. Sticky: digits dropped past m were not all zero, so the
// value is a little more than m*10^e. Exact for m of up to 19 digits.
static f64 chartnearest(u64 m, i32 e, b32 sticky, f64 z)
{
    i32 nd = 0;
    for (u64 t = m; t; t /= 10) {
        nd++;
    }
    if (!m || nd+e<=-324) {
        return 0;  // under half the least subnormal
    } else if (nd-1+e >= 309) {
        return __builtin_inf();
    }
    z = chartfinite(z) ? z : 1.7976931348623157e308;
    z = z>=0 ? z : 0;
    for (i32 i = 0; i < 64; i++) {
        u64 bits;
        __builtin_memcpy(&bits, &z, 8);
        i32 be = (i32)(bits>>52 & 0x7ff);
        u64 f  = (bits & (((u64)1<<52) - 1)) | (be ? (u64)1<<52 : 0);
        i32 k  = be ? be-1075 : -1074;  // z = f*2^k

        // x = m*10^e against z's midpoints, (2f+1)*2^(k-1) above, all
        // scaled by 10^-e and 2^(1-k) (or 2^(2-k)) to be whole
        b32      half = be>1 && f==(u64)1<<52;  // the gap below is half
        i32      sh   = 2 - k;  // x's power of two, k-2 the midpoints'
        ChartBig x    = cbnum(m);
        ChartBig up   = cbnum(4*f + 2);
        ChartBig lo   = cbnum(half ? 4*f-1 : 4*f-2);
        if (e > 0) {
            cbpow10(&x, e);
        } else {
            cbpow10(&up, -e);
            cbpow10(&lo, -e);
        }
        if (sh > 0) {
            cbshl(&x, sh);
        } else {
            cbshl(&up, -sh);
            cbshl(&lo, -sh);
        }
        i32 c = cbcmp(&x, &up);
        c = c ? c : sticky;
        if (c>0 || (c==0 && (f&1))) {
            bits++;  // up a step, to infinity at most
        } else if (!f) {
            return z;  // zero, below its first midpoint
        } else {
            c = cbcmp(&x, &lo);
            c = c ? c : sticky;
            if (c>0 || (c==0 && !(f&1))) {
                return z;
            }
            bits--;
        }
        __builtin_memcpy(&z, &bits, 8);
        if (!chartfinite(z)) {
            return z;
        }
    }
    return z;
}

// A decimal number's text: an optional sign, digits with an optional
// point (digits on at least one side), an optional exponent. Leading
// zeros only when zeros is set ("007"), as JavaScript's Number takes
// them; else as JSON, one zero before the point. The nearest f64 to the
// value of its first 19 significant digits, infinite past f64's range.
static Float chartdecimal(Str s, b32 zeros)
{
    static f64 const pow10[] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
    };

    Float r      = {};
    b32   neg    = s.len && s[0]=='-';
    iz    i      = s.len && (s[0]=='-' || s[0]=='+');
    u64   m      = 0;  // significant digits
    i32   n      = 0;  // number of significant digits kept, at most 19
    i32   e      = 0;  // decimal exponent of m
    b32   sticky = 0;  // a nonzero digit past them
    iz    beg    = i;
    for (; i<s.len && digit(s[i]); i++) {
        if (n < 19) {
            m = m*10 + (u64)(s[i] - '0');
            n += m != 0;  // leading zeros are not significant
        } else {
            e++;
            sticky |= s[i] != '0';
        }
    }
    b32 whole = i > beg;
    if (whole && !zeros && s[beg]=='0' && i-beg>1) {
        return r;
    }
    b32 frac = 0;
    if (i<s.len && s[i]=='.') {
        for (i++; i<s.len && digit(s[i]); i++) {
            frac = 1;
            if (n < 19) {
                m = m*10 + (u64)(s[i] - '0');
                n += m != 0;
                e--;
            } else {
                sticky |= s[i] != '0';
            }
        }
    }
    if (!whole && !frac) {
        return r;
    }

    if (i<s.len && (s[i]=='e' || s[i]=='E')) {
        i++;
        b32 eneg = i<s.len && s[i]=='-';
        i += i<s.len && (s[i]=='-' || s[i]=='+');
        if (i==s.len || !digit(s[i])) {
            return r;
        }
        i32 x = 0;
        for (; i<s.len && digit(s[i]); i++) {
            x = x<100000 ? x*10 + (s[i] - '0') : x;  // saturate
        }
        e += eneg ? -x : x;
    }
    if (i != s.len) {
        return r;
    }

    f64 v = (f64)m;
    if (m) {
        i32 x = e;
        for (; x >  22; x -= 22) v *= 1e22;
        for (; x < -22; x += 22) v /= 1e22;
        v = x<0 ? v/pow10[-x] : v*pow10[x];
        v = chartnearest(m, e, sticky, v);
    }
    r.val = neg ? -v : v;
    r.ok  = 1;
    return r;
}

// A number as a CSV cell or a JSON string writes it: JSON's syntax, with
// blanks around it, a leading +, and a point lacking digits on one side
// ("+1", ".5", "-.5", "5.") taken as JavaScript's Number takes them.
// Infinite and NaN results fail, so they never reach a scale.
static Float chartnum(Str s)
{
    Float r = chartdecimal(trim(s), 0);
    r.ok = r.ok && chartfinite(r.val);
    return r;
}

enum : i32 { CHART_YEAR = 1, CHART_MONTH, CHART_DAY, CHART_TIME };

struct ChartDate {
    i64 ms;
    i32 prec;  // CHART_YEAR to CHART_TIME: how much it wrote
    b32 ok;
};

// n digits at s[*i] as a number, advancing, or -1.
static i64 isodigits(Str s, iz *i, i32 n)
{
    if (*i+n > s.len) {
        return -1;
    }
    i64 v = 0;
    for (i32 k = 0; k < n; k++) {
        u8 c = s[*i+k];
        if (!digit(c)) {
            return -1;
        }
        v = v*10 + (c - '0');
    }
    *i += n;
    return v;
}

static i64 chartmonthdays(i64 y, i64 m)
{
    static u8 const days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    b32 leap = (y%4==0 && y%100!=0) || y%400==0;
    return days[m-1] + (m==2 && leap);
}

// An ISO 8601 date, or date and time, in the forms JavaScript's Date
// takes: YYYY, YYYY-MM, YYYY-MM-DD, then T (or a space), HH:MM, :SS, a
// fraction, and Z or an offset (+HH:MM, +HHMM, +HH). Wall clock, taken as
// UTC, with an offset converted to UTC, so nothing depends on where the
// chart is drawn.
static ChartDate isodate(Str s)
{
    ChartDate r  = {};
    s = trim(s);
    iz  i   = 0;
    i64 y   = isodigits(s, &i, 4);
    i64 mo  = 1;
    i64 d   = 1;
    i64 h   = 0;
    i64 mi  = 0;
    i64 sec = 0;
    i64 ms  = 0;
    i64 off = 0;  // minutes east of UTC
    if (y < 0) {
        return r;
    }
    r.prec = CHART_YEAR;
    if (i<s.len && s[i]=='-') {
        i++;
        mo = isodigits(s, &i, 2);
        if (mo<1 || mo>12) {
            return r;
        }
        r.prec = CHART_MONTH;
        if (i<s.len && s[i]=='-') {
            i++;
            d = isodigits(s, &i, 2);
            if (d<1 || d>chartmonthdays(y, mo)) {
                return r;
            }
            r.prec = CHART_DAY;
        }
    }
    if (r.prec==CHART_DAY && i<s.len && (s[i]=='T' || s[i]=='t' || s[i]==' ')) {
        i++;
        h = isodigits(s, &i, 2);
        if (h<0 || h>24 || i==s.len || s[i]!=':') {
            return r;
        }
        i++;
        mi = isodigits(s, &i, 2);
        if (mi<0 || mi>59) {
            return r;
        }
        if (i<s.len && s[i]==':') {
            i++;
            sec = isodigits(s, &i, 2);
            if (sec<0 || sec>59) {
                return r;
            }
            if (i<s.len && (s[i]=='.' || s[i]==',')) {
                i++;
                if (i==s.len || !digit(s[i])) {
                    return r;
                }
                for (i64 scale = 100; i<s.len && digit(s[i]); i++) {
                    ms += (s[i] - '0')*scale;
                    scale /= 10;
                }
            }
        }
        if (h==24 && (mi || sec || ms)) {
            return r;
        }
        if (i<s.len && (s[i]=='Z' || s[i]=='z')) {
            i++;
        } else if (i<s.len && (s[i]=='+' || s[i]=='-')) {
            i64 sign = s[i]=='-' ? -1 : 1;
            i++;
            i64 oh = isodigits(s, &i, 2);
            i64 om = 0;
            if (oh<0 || oh>23) {
                return r;
            }
            if (i<s.len && s[i]==':') {
                i++;
                om = isodigits(s, &i, 2);
            } else if (i < s.len) {
                om = isodigits(s, &i, 2);
            }
            if (om<0 || om>59) {
                return r;
            }
            off = sign*(oh*60 + om);
        }
        r.prec = CHART_TIME;
    }
    if (i != s.len) {
        return r;
    }
    i64 days = epochdays(y, mo, d);
    r.ms = (((days*24 + h)*60 + mi)*60 + sec)*1000 + ms - off*60000;
    r.ok = 1;
    return r;
}

static Str const chartmonthnames[] = {
    "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December",
};
static Str const chartdaynames[] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
    "Saturday",
};

// A month's name, whole or its first three letters, any case: 1 to 12,
// or 0.
static i32 chartmonthname(Str s)
{
    for (i32 m = 0; m < 12; m++) {
        Str name = chartmonthnames[m];
        if (equalfold(s, name) || equalfold(s, takehead(name, 3))) {
            return m + 1;
        }
    }
    return 0;
}

// A Vega-Lite DateTime object ({"year": 2020, "month": "Mar", ...}) as
// epoch ms, wall clock as UTC. Without a year, 2012, as Vega-Lite does;
// a quarter stands for its first month; day (a weekday) is ignored.
static ChartDate chartdatetime(Json *o)
{
    static Str const keys[] = {
        "year", "month", "date", "hours", "minutes", "seconds",
        "milliseconds",
    };
    static i64 const lo[] = {0,    1,  1,  0,  0,  0,   0};
    static i64 const hi[] = {9999, 12, 31, 23, 59, 59, 999};
    ChartDate r = {};
    i64 f[]     = {2012, 0, 1, 0, 0, 0, 0};
    i64 quarter = 0;
    if (o->type != JSON_OBJECT) {
        return r;
    }
    for (Json *m = o->child; m; m = m->next) {
        if (m->key=="utc" || m->key=="day") {
            continue;
        }
        if (m->key == "quarter") {
            quarter = jsonint(m, 0);
            if (quarter<1 || quarter>4) {
                return r;
            }
            continue;
        }
        if (m->key=="month" && m->type==JSON_STRING) {
            f[1] = chartmonthname(m->str);
            if (!f[1]) {
                return r;
            }
            continue;
        }
        i32 k = 0;
        for (; k<countof(keys) && !(m->key == keys[k]); k++) {}
        if (k == countof(keys)) {
            return r;
        }
        i64 v = jsonint(m, I64MIN);
        if (v<lo[k] || v>hi[k]) {
            return r;
        }
        f[k] = v;
    }
    if (!f[1]) {
        f[1] = quarter ? (quarter-1)*3 + 1 : 1;
    }
    if (f[2] > chartmonthdays(f[0], f[1])) {
        return r;
    }
    i64 days = epochdays(f[0], f[1], f[2]);
    r.ms   = (((days*24 + f[3])*60 + f[4])*60 + f[5])*1000 + f[6];
    r.prec = CHART_TIME;
    r.ok   = 1;
    return r;
}

struct ChartRgb {
    u32 rgb;  // IM_COL32: red in the low byte, alpha in the high
    b32 ok;
};

struct ChartNamed {
    Str name;
    u32 rgb;  // 0xRRGGBB
};

// CSS's named colors
static ChartNamed const chartnamed[] = {
    {"aliceblue", 0xf0f8ff}, {"antiquewhite", 0xfaebd7},
    {"aqua", 0x00ffff}, {"aquamarine", 0x7fffd4}, {"azure", 0xf0ffff},
    {"beige", 0xf5f5dc}, {"bisque", 0xffe4c4}, {"black", 0x000000},
    {"blanchedalmond", 0xffebcd}, {"blue", 0x0000ff},
    {"blueviolet", 0x8a2be2}, {"brown", 0xa52a2a}, {"burlywood", 0xdeb887},
    {"cadetblue", 0x5f9ea0}, {"chartreuse", 0x7fff00},
    {"chocolate", 0xd2691e}, {"coral", 0xff7f50},
    {"cornflowerblue", 0x6495ed}, {"cornsilk", 0xfff8dc},
    {"crimson", 0xdc143c}, {"cyan", 0x00ffff}, {"darkblue", 0x00008b},
    {"darkcyan", 0x008b8b}, {"darkgoldenrod", 0xb8860b},
    {"darkgray", 0xa9a9a9}, {"darkgreen", 0x006400},
    {"darkgrey", 0xa9a9a9}, {"darkkhaki", 0xbdb76b},
    {"darkmagenta", 0x8b008b}, {"darkolivegreen", 0x556b2f},
    {"darkorange", 0xff8c00}, {"darkorchid", 0x9932cc},
    {"darkred", 0x8b0000}, {"darksalmon", 0xe9967a},
    {"darkseagreen", 0x8fbc8f}, {"darkslateblue", 0x483d8b},
    {"darkslategray", 0x2f4f4f}, {"darkslategrey", 0x2f4f4f},
    {"darkturquoise", 0x00ced1}, {"darkviolet", 0x9400d3},
    {"deeppink", 0xff1493}, {"deepskyblue", 0x00bfff},
    {"dimgray", 0x696969}, {"dimgrey", 0x696969},
    {"dodgerblue", 0x1e90ff}, {"firebrick", 0xb22222},
    {"floralwhite", 0xfffaf0}, {"forestgreen", 0x228b22},
    {"fuchsia", 0xff00ff}, {"gainsboro", 0xdcdcdc},
    {"ghostwhite", 0xf8f8ff}, {"gold", 0xffd700},
    {"goldenrod", 0xdaa520}, {"gray", 0x808080}, {"green", 0x008000},
    {"greenyellow", 0xadff2f}, {"grey", 0x808080},
    {"honeydew", 0xf0fff0}, {"hotpink", 0xff69b4},
    {"indianred", 0xcd5c5c}, {"indigo", 0x4b0082}, {"ivory", 0xfffff0},
    {"khaki", 0xf0e68c}, {"lavender", 0xe6e6fa},
    {"lavenderblush", 0xfff0f5}, {"lawngreen", 0x7cfc00},
    {"lemonchiffon", 0xfffacd}, {"lightblue", 0xadd8e6},
    {"lightcoral", 0xf08080}, {"lightcyan", 0xe0ffff},
    {"lightgoldenrodyellow", 0xfafad2}, {"lightgray", 0xd3d3d3},
    {"lightgreen", 0x90ee90}, {"lightgrey", 0xd3d3d3},
    {"lightpink", 0xffb6c1}, {"lightsalmon", 0xffa07a},
    {"lightseagreen", 0x20b2aa}, {"lightskyblue", 0x87cefa},
    {"lightslategray", 0x778899}, {"lightslategrey", 0x778899},
    {"lightsteelblue", 0xb0c4de}, {"lightyellow", 0xffffe0},
    {"lime", 0x00ff00}, {"limegreen", 0x32cd32}, {"linen", 0xfaf0e6},
    {"magenta", 0xff00ff}, {"maroon", 0x800000},
    {"mediumaquamarine", 0x66cdaa}, {"mediumblue", 0x0000cd},
    {"mediumorchid", 0xba55d3}, {"mediumpurple", 0x9370db},
    {"mediumseagreen", 0x3cb371}, {"mediumslateblue", 0x7b68ee},
    {"mediumspringgreen", 0x00fa9a}, {"mediumturquoise", 0x48d1cc},
    {"mediumvioletred", 0xc71585}, {"midnightblue", 0x191970},
    {"mintcream", 0xf5fffa}, {"mistyrose", 0xffe4e1},
    {"moccasin", 0xffe4b5}, {"navajowhite", 0xffdead},
    {"navy", 0x000080}, {"oldlace", 0xfdf5e6}, {"olive", 0x808000},
    {"olivedrab", 0x6b8e23}, {"orange", 0xffa500},
    {"orangered", 0xff4500}, {"orchid", 0xda70d6},
    {"palegoldenrod", 0xeee8aa}, {"palegreen", 0x98fb98},
    {"paleturquoise", 0xafeeee}, {"palevioletred", 0xdb7093},
    {"papayawhip", 0xffefd5}, {"peachpuff", 0xffdab9},
    {"peru", 0xcd853f}, {"pink", 0xffc0cb}, {"plum", 0xdda0dd},
    {"powderblue", 0xb0e0e6}, {"purple", 0x800080},
    {"rebeccapurple", 0x663399}, {"red", 0xff0000},
    {"rosybrown", 0xbc8f8f}, {"royalblue", 0x4169e1},
    {"saddlebrown", 0x8b4513}, {"salmon", 0xfa8072},
    {"sandybrown", 0xf4a460}, {"seagreen", 0x2e8b57},
    {"seashell", 0xfff5ee}, {"sienna", 0xa0522d}, {"silver", 0xc0c0c0},
    {"skyblue", 0x87ceeb}, {"slateblue", 0x6a5acd},
    {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xfffafa},
    {"springgreen", 0x00ff7f}, {"steelblue", 0x4682b4},
    {"tan", 0xd2b48c}, {"teal", 0x008080}, {"thistle", 0xd8bfd8},
    {"tomato", 0xff6347}, {"turquoise", 0x40e0d0}, {"violet", 0xee82ee},
    {"wheat", 0xf5deb3}, {"white", 0xffffff}, {"whitesmoke", 0xf5f5f5},
    {"yellow", 0xffff00}, {"yellowgreen", 0x9acd32},
};

static i32 charthex(u8 c)
{
    return digit(c) ? c-'0' : c>='a' && c<='f' ? c-'a'+10 :
           c>='A' && c<='F' ? c-'A'+10 : -1;
}

static u32 chartcol32(i64 r, i64 g, i64 b, i64 a)
{
    return (u32)r | (u32)g<<8 | (u32)b<<16 | (u32)a<<24;
}

// A CSS color: #rgb, #rgba, #rrggbb, #rrggbbaa, rgb() and rgba() with
// numbers, transparent, or one of the named colors, any case.
static ChartRgb chartrgb(Str s)
{
    ChartRgb r = {};
    s = trim(s);
    if (s.len && s[0]=='#') {
        i32 n = (i32)s.len - 1;
        if (n!=3 && n!=4 && n!=6 && n!=8) {
            return r;
        }
        i64 v[4] = {0, 0, 0, 255};
        i32 per  = n<=4 ? 1 : 2;
        for (i32 k = 0; k < n/per; k++) {
            i64 x = 0;
            for (i32 j = 0; j < per; j++) {
                i32 h = charthex(s[1 + k*per + j]);
                if (h < 0) {
                    return r;
                }
                x = x*16 + h;
            }
            v[k] = per==1 ? x*17 : x;
        }
        r.rgb = chartcol32(v[0], v[1], v[2], v[3]);
        r.ok  = 1;
        return r;
    }

    Cut c = cut(s, '(');
    if (c.ok && (equalfold(trim(c.head), "rgb") || equalfold(trim(c.head), "rgba"))) {
        if (!c.tail.len || c.tail[c.tail.len-1]!=')') {
            return r;
        }
        Str rest = cuttail(c.tail, 1);
        i64 v[4] = {0, 0, 0, 255};
        i32 n    = 0;
        for (; rest.len && n<4; n++) {
            Cut   part = cut(rest, ',');
            Float f    = chartnum(part.head);
            f64   max  = n==3 ? 1 : 255;
            if (!f.ok || f.val<0 || f.val>max) {
                return r;
            }
            v[n] = (i64)(f.val*(n==3 ? 255 : 1) + 0.5);
            rest = part.tail;
            if (!part.ok) {
                n++;
                break;
            }
        }
        if (n<3 || rest.len) {
            return r;
        }
        r.rgb = chartcol32(v[0], v[1], v[2], v[3]);
        r.ok  = 1;
        return r;
    }

    if (equalfold(s, "transparent")) {
        r.ok = 1;
        return r;
    }
    for (iz i = 0; i < countof(chartnamed); i++) {
        if (equalfold(s, chartnamed[i].name)) {
            u32 x = chartnamed[i].rgb;
            r.rgb = chartcol32(x>>16, x>>8 & 255, x & 255, 255);
            r.ok  = 1;
            return r;
        }
    }
    return r;
}


// Number formats: d3-format's subset

// [sign][$][0][width][,][.precision][~][type], the types d e f g r s %
// or none (".12~g", as d3 takes it). Signs are '-' (only negatives),
// '+', ' ' and '(' (negatives in parentheses).
struct ChartNumFmt {
    u8  sign;
    b32 currency;  // $ after the sign
    b32 zero;      // pad to width with zeros after the sign
    i32 width;     // 0: no padding
    b32 group;     // thousands with commas
    i32 prec;      // -1 when not given
    b32 trim;      // ~: no insignificant trailing zeros
    u8  type;      // 0 for none
    b32 ok;
};

static ChartNumFmt chartnumfmt(Str s)
{
    ChartNumFmt r = {};
    r.sign = '-';
    r.prec = -1;
    iz i = 0;
    if (i<s.len && (s[i]=='-' || s[i]=='+' || s[i]==' ' || s[i]=='(')) {
        r.sign = s[i++];
    }
    if (i<s.len && s[i]=='$') {
        r.currency = 1;
        i++;
    }
    if (i<s.len && s[i]=='0') {
        r.zero = 1;
        i++;
    }
    for (; i<s.len && digit(s[i]); i++) {
        r.width = r.width<1000 ? r.width*10 + (s[i] - '0') : r.width;
    }
    if (i<s.len && s[i]==',') {
        r.group = 1;
        i++;
    }
    if (i<s.len && s[i]=='.') {
        i++;
        if (i==s.len || !digit(s[i])) {
            return r;
        }
        r.prec = 0;
        for (; i<s.len && digit(s[i]); i++) {
            r.prec = r.prec<1000 ? r.prec*10 + (s[i] - '0') : r.prec;
        }
    }
    if (i<s.len && s[i]=='~') {
        r.trim = 1;
        i++;
    }
    if (i < s.len) {
        u8 t = s[i++];
        if (t!='d' && t!='e' && t!='f' && t!='g' && t!='r' && t!='s' && t!='%') {
            return r;
        }
        r.type = t;
    }
    r.width = r.width<64 ? r.width : 64;
    r.ok = i == s.len;
    return r;
}

// Decimal digits: the value is close to d[0].d[1]d[2]... x 10^e, and no
// digits (n 0) is zero.
struct ChartDigits {
    u8  d[20];
    i32 n;
    i32 e;
};

// v rounded to p significant digits (1 to 17). Zero, negative and NaN
// give no digits.
static ChartDigits chartsig(f64 v, i32 p)
{
    static u64 const pow10[] = {
        1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000,
        1000000000, 10000000000, 100000000000, 1000000000000,
        10000000000000, 100000000000000, 1000000000000000,
        10000000000000000, 100000000000000000,
    };
    ChartDigits r = {};
    if (!(v>0 && chartfinite(v))) {
        return r;
    }
    i32 e = chartexp10(v);
    u64 m = (u64)(jsonscale(v, p-1-e) + 0.5);  // below 10^17 + 1
    if (m < pow10[p-1]) {
        m = (u64)(jsonscale(v, p - 1 - --e) + 0.5);  // estimate off by one
    }
    if (m >= pow10[p]) {
        m /= 10;  // rounded up to the next power of ten
        e++;
    }
    r.n = p;
    r.e = e;
    for (i32 k = p-1; k >= 0; k--) {
        r.d[k] = (u8)('0' + m%10);
        m /= 10;
    }
    return r;
}

// v rounded to q decimals (0 to 20), with at most 17 significant digits:
// the rest print as zeros.
static ChartDigits chartfix(f64 v, i32 q)
{
    ChartDigits r = {};
    if (!(v>0 && chartfinite(v))) {
        return r;
    }
    i32 p = chartexp10(v) + 1 + q;
    if (p <= 0) {
        if (p==0 && jsonscale(v, q)>=0.5) {
            r.d[0] = '1';  // rounds up to the last decimal
            r.n    = 1;
            r.e    = -q;
        }
        return r;
    }
    return chartsig(v, p<17 ? p : 17);
}

// Text built in a fixed buffer: what doesn't fit is dropped, and the
// formats here never come near it.
struct ChartOut {
    u8  buf[192];
    i32 len;
};

static void outbyte(ChartOut *o, u8 c)
{
    if (o->len < countof(o->buf)) {
        o->buf[o->len++] = c;
    }
}

static void outstr(ChartOut *o, Str s)
{
    for (iz i = 0; i < s.len; i++) {
        outbyte(o, s[i]);
    }
}

// The digit at 10^k
static u8 chartdigit(ChartDigits *g, i32 k)
{
    i32 i = g->e - k;
    return i>=0 && i<g->n ? g->d[i] : '0';
}

// Fixed notation with q decimals, the whole part grouped when group.
static void outfixed(ChartOut *o, ChartDigits *g, i32 q, b32 group)
{
    i32 top = g->n && g->e>0 ? g->e : 0;
    for (i32 k = top; k >= 0; k--) {
        outbyte(o, chartdigit(g, k));
        if (group && k && k%3==0) {
            outbyte(o, ',');
        }
    }
    if (q > 0) {
        outbyte(o, '.');
        for (i32 k = -1; k >= -q; k--) {
            outbyte(o, chartdigit(g, k));
        }
    }
}

// Exponential notation with q decimals, as JavaScript writes it: 1.5e+3.
static void outexp(ChartOut *o, ChartDigits *g, i32 q)
{
    outbyte(o, g->n ? g->d[0] : '0');
    if (q > 0) {
        outbyte(o, '.');
        for (i32 i = 1; i <= q; i++) {
            outbyte(o, i<g->n ? g->d[i] : '0');
        }
    }
    i32 e = g->n ? g->e : 0;
    outbyte(o, 'e');
    outbyte(o, e<0 ? '-' : '+');
    u8  tmp[8];
    i32 n = 0;
    e = e<0 ? -e : e;
    do {
        tmp[n++] = (u8)('0' + e%10);
    } while (e /= 10);
    while (n) {
        outbyte(o, tmp[--n]);
    }
}

// Drop trailing zeros after a point, and the point if nothing is left.
static void outtrim(ChartOut *o)
{
    i32 point = -1;
    i32 end   = o->len;
    for (i32 i = 0; i < o->len; i++) {
        if (o->buf[i] == '.') {
            point = i;
        } else if (o->buf[i] == 'e') {
            end = i;
            break;
        }
    }
    if (point < 0) {
        return;
    }
    i32 cut = end;
    for (; cut>point+1 && o->buf[cut-1]=='0'; cut--) {}
    if (cut == point+1) {
        cut = point;
    }
    for (i32 i = end; i < o->len; i++) {
        o->buf[cut + i - end] = o->buf[i];
    }
    o->len -= end - cut;
}

static Str const chartsi[] = {
    "y", "z", "a", "f", "p", "n", "µ", "m", "",
    "k", "M", "G", "T", "P", "E", "Z", "Y",
};

static i32 chartclamp(i32 v, i32 lo, i32 hi)
{
    return v<lo ? lo : v>hi ? hi : v;
}

// Code points in s, for widths
static i32 chartcount(Str s)
{
    i32 n = 0;
    for (iz i = 0; i < s.len; i++) {
        n += (s[i]&0xc0) != 0x80;
    }
    return n;
}

// v as d3-format formats it, but with an ASCII hyphen for minus, which
// every font has. Precision as d3 clamps it, then to 17 significant
// digits; NaN and the infinities print as JavaScript's.
static void chartfmtnum(Buf *b, ChartNumFmt *f, f64 v)
{
    if (v != v) {
        print(b, "NaN");
        return;
    } else if (!chartfinite(v)) {
        print(b, v<0 ? Str("-Infinity") : Str("Infinity"));
        return;
    }

    u8  type = f->type;
    i32 p    = f->prec;
    b32 trim = f->trim;
    if (!type) {
        type = 'g';
        p    = p<0 ? 12 : p;
        trim = 1;
    } else if (p < 0) {
        p = 6;
    }
    b32 neg  = __builtin_signbit(v) != 0;
    f64 a    = neg ? -v : v;
    Str unit = {};
    if (type == '%') {
        a   *= 100;
        unit = "%";
    }

    ChartOut body = {};
    switch (type) {
    case 'd':
    case 'f':
    case '%':
    case 'r':
        if (a >= 1e21) {
            ChartDigits g = chartsig(a, 17);  // as JavaScript prints them
            outexp(&body, &g, 16);
            outtrim(&body);
        } else if (type == 'r') {
            p = chartclamp(p, 1, 17);
            ChartDigits g = chartsig(a, p);
            i32 q = p - 1 - (g.n ? g.e : 0);
            outfixed(&body, &g, q<0 ? 0 : q, f->group);
        } else {
            p = type=='d' ? 0 : chartclamp(p, 0, 20);
            ChartDigits g = chartfix(a, p);
            outfixed(&body, &g, p, f->group);
        }
        break;
    case 'e': {
        p = chartclamp(p, 0, 16);
        ChartDigits g = chartsig(a, p+1);
        outexp(&body, &g, p);
    } break;
    case 'g': {
        p = chartclamp(p, 1, 17);
        ChartDigits g = chartsig(a, p);
        if (g.n && (g.e<-6 || g.e>=p)) {
            outexp(&body, &g, p-1);
        } else {
            outfixed(&body, &g, p - 1 - (g.n ? g.e : 0), f->group);
        }
    } break;
    case 's': {
        p = chartclamp(p, 1, 17);
        ChartDigits g = chartsig(a, p);
        i32 k = g.n ? chartclamp((i32)chartfloordiv(g.e, 3), -8, 8) : 0;
        g.e  -= 3*k;
        i32 q = g.n ? p-1-g.e : p-1;
        outfixed(&body, &g, q<0 ? 0 : q, f->group);
        unit = chartsi[8+k];
    } break;
    }
    if (trim) {
        outtrim(&body);
    }

    b32 zero = 1;  // negative zero after rounding loses its sign, as d3's
    for (i32 i = 0; i<body.len && body.buf[i]!='e'; i++) {
        zero &= !digit(body.buf[i]) || body.buf[i]=='0';
    }
    neg &= !zero;

    ChartOut out = {};
    if (neg) {
        outbyte(&out, f->sign=='(' ? '(' : '-');
    } else if (f->sign=='+' || f->sign==' ') {
        outbyte(&out, f->sign);
    }
    if (f->currency) {
        outbyte(&out, '$');
    }
    i32 len = out.len + body.len + chartcount(unit) + (neg && f->sign=='(');
    i32 pad = f->width>len ? f->width-len : 0;
    if (!f->zero) {
        for (i32 i = 0; i < pad; i++) {
            putbyte(b, ' ');
        }
        pad = 0;
    }
    print(b, {out.buf, out.len});
    for (i32 i = 0; i < pad; i++) {
        putbyte(b, '0');
    }
    print(b, {body.buf, body.len});
    print(b, unit);
    if (neg && f->sign=='(') {
        putbyte(b, ')');
    }
}

// A default label for an axis tick or a legend: the decimals step needs,
// thousands grouped, and from a million an SI suffix (2.5M, 3G), chosen by
// mag, the axis's largest magnitude, so that a whole axis shares it. Where all
// are tiny, or there is no suffix for them, an exponent (5e-7). With step 0,
// the value's own digits (at most 15), as tips show it.
static void chartnumlabel(Buf *b, f64 v, f64 step, f64 mag)
{
    ChartNumFmt f = {};
    f.sign  = '-';
    f.group = 1;
    f.ok    = 1;
    step = __builtin_fabs(step);
    mag  = __builtin_fabs(mag);
    if (!chartfinite(step)) {
        step = 0;
    }
    if (step>0 && __builtin_fabs(v)<step*1e-9) {
        v = 0;  // a sum of steps that missed zero
    }
    Str suffix = {};
    b32 huge   = mag >= 1e27;
    if (mag>=1e6 && !huge) {
        i32 k = chartclamp(chartexp10(mag)/3, 2, 8);
        f64 d = chartpow10(3*k);
        v     /= d;
        step  /= d;
        suffix = chartsi[8+k];
    }
    if (step > 0) {
        i32 e = chartexp10(step);
        i32 q = e<0 || huge ? -e : 0;
        for (; q<20 || q<2-e; q++) {
            f64 x = jsonscale(step, q);
            f64 r = chartfloor(x + 0.5);
            if (__builtin_fabs(x - r) <= 1e-6*x) {
                break;
            }
        }
        b32 tiny = q>6 && mag<1e-3;
        b32 exp  = (tiny || huge) && v!=0;
        f.type = exp ? 'e' : 'f';
        f.prec = exp ? chartclamp(q + chartexp10(__builtin_fabs(v)), 0, 15) : tiny || huge ? 0 : q;
        f.trim = exp;
    } else {
        b32 exp = huge && __builtin_fabs(v)>=1e6;
        f.type = exp ? 'e' : 'g';
        f.prec = exp ? 14 : 15;
        f.trim = 1;
    }
    chartfmtnum(b, &f, v);
    print(b, suffix);
}


// Time formats: d3 time-format's directives, in UTC

static b32 chartin(Str set, u8 c)
{
    for (iz i = 0; i < set.len; i++) {
        if (set[i] == c) return 1;
    }
    return 0;
}

static Str const charttimedirs = "aAbBcdefHIjLmMpqQsSuUVwWxXyYZ%";

// The offset of the first directive in fmt that chartfmttime doesn't
// know, or -1.
static iz charttimebad(Str fmt)
{
    for (iz i = 0; i < fmt.len; i++) {
        if (fmt[i] != '%') {
            continue;
        }
        iz at = i++;
        if (i<fmt.len && (fmt[i]=='-' || fmt[i]=='_' || fmt[i]=='0')) {
            i++;
        }
        if (i==fmt.len || !chartin(charttimedirs, fmt[i])) {
            return at;
        }
    }
    return -1;
}

// v in at least width digits, padded with pad ('0', ' '), or none for '-'.
static void chartpad(Buf *b, i64 v, i32 width, u8 pad)
{
    if (pad == '0') {
        printpad(b, v, width);
        return;
    }
    i64 limit = 1;
    for (i32 i = 1; i<width && pad==' '; i++) {
        limit *= 10;
        if (v>=0 && v<limit) putbyte(b, ' ');
    }
    print(b, v);
}

static i64 chartweekday(i64 days)  // 0 for Sunday
{
    return ((days%7) + 11) % 7;
}

static void chartfmttime(Buf *b, Str fmt, f64 ms);

static void chartfmtdir(Buf *b, u8 c, u8 pad, i64 t)
{
    Civil civ  = civil(t);
    i64   days = chartfloordiv(t, 86400000);
    i64   msec = t - chartfloordiv(t, 1000)*1000;
    i64   wd   = chartweekday(days);
    i64   mon  = (wd + 6)%7;                         // 0 for Monday
    i64   year = days - epochdays(civ.year, 1, 1);   // since its first day
    i64   thu  = days + 3 - mon;                     // whose year an ISO week is of
    switch (c) {
    case 'a': print(b, takehead(chartdaynames[wd], 3));             break;
    case 'A': print(b, chartdaynames[wd]);                           break;
    case 'b': print(b, takehead(chartmonthnames[civ.month-1], 3));  break;
    case 'B': print(b, chartmonthnames[civ.month-1]);                break;
    case 'c': chartfmttime(b, "%x, %X", (f64)t);                     break;
    case 'd': chartpad(b, civ.day, 2, pad?pad:'0');                  break;
    case 'e': chartpad(b, civ.day, 2, pad?pad:' ');                  break;
    case 'f': chartpad(b, msec*1000, 6, pad?pad:'0');                break;
    case 'H': chartpad(b, civ.hour, 2, pad?pad:'0');                 break;
    case 'I': chartpad(b, (civ.hour+11)%12 + 1, 2, pad?pad:'0');     break;
    case 'j': chartpad(b, year + 1, 3, pad?pad:'0');                 break;
    case 'L': chartpad(b, msec, 3, pad?pad:'0');                     break;
    case 'm': chartpad(b, civ.month, 2, pad?pad:'0');                break;
    case 'M': chartpad(b, civ.min, 2, pad?pad:'0');                  break;
    case 'p': print(b, civ.hour<12 ? Str("AM") : Str("PM"));         break;
    case 'q': print(b, (civ.month-1)/3 + 1);                         break;
    case 'Q': print(b, t);                                           break;
    case 's': print(b, chartfloordiv(t, 1000));                      break;
    case 'S': chartpad(b, civ.sec, 2, pad?pad:'0');                  break;
    case 'u': print(b, wd ? wd : 7);                                 break;
    case 'U': chartpad(b, (year + 7 - wd)/7, 2, pad?pad:'0');        break;
    case 'V': {
        i64 first = epochdays(civil(thu*86400000).year, 1, 1);
        chartpad(b, (thu - first)/7 + 1, 2, pad?pad:'0');
    } break;
    case 'w': print(b, wd);                                          break;
    case 'W': chartpad(b, (year + 7 - mon)/7, 2, pad?pad:'0');       break;
    case 'x': chartfmttime(b, "%-m/%-d/%Y", (f64)t);                 break;
    case 'X': chartfmttime(b, "%-I:%M:%S %p", (f64)t);               break;
    case 'y': chartpad(b, (civ.year%100 + 100)%100, 2, pad?pad:'0'); break;
    case 'Y': chartpad(b, civ.year%10000, 4, pad?pad:'0');           break;
    case 'Z': print(b, "+0000");                                     break;
    case '%': putbyte(b, '%');                                       break;
    }
}

// Epoch ms as d3's utcFormat formats it: %Y %y %m %d %e %H %I %M %S %L
// %f %p %b %B %a %A %j %q %u %U %V %w %W %Q %s %Z %c %x %X %%, with the
// padding modifiers - _ 0. Unknown directives print as written; times past
// JavaScript's range as its Invalid Date.
static void chartfmttime(Buf *b, Str fmt, f64 ms)
{
    if (!(ms>-8.64e15 && ms<8.64e15)) {
        print(b, "Invalid Date");
        return;
    }
    i64 t = (i64)chartfloor(ms);
    for (iz i = 0; i < fmt.len; i++) {
        if (fmt[i]!='%' || i+1==fmt.len) {
            putbyte(b, fmt[i]);
            continue;
        }
        iz at  = i++;
        u8 pad = 0;
        if (fmt[i]=='-' || fmt[i]=='_' || fmt[i]=='0') {
            pad = fmt[i]=='-' ? '-' : fmt[i]=='_' ? ' ' : '0';
            i++;
        }
        if (i==fmt.len || !chartin(charttimedirs, fmt[i])) {
            print(b, span(fmt.data+at, fmt.data+(i<fmt.len ? i+1 : i)));
            continue;
        }
        chartfmtdir(b, fmt[i], pad, t);
    }
}

// Epoch ms truncated to a time unit. Units without a year land in 2012,
// and day in 2012-01-01 (a Sunday) to 2012-01-07. NaN stays NaN.
static f64 chartunit(f64 ms, i32 unit)
{
    if (!unit || ms!=ms) {
        return ms;
    }
    if (!(ms>-8.64e15 && ms<8.64e15)) {
        return chartnan();
    }
    i64   t    = (i64)chartfloor(ms);
    Civil c    = civil(t);
    i64   days = chartfloordiv(t, 86400000);
    i64   d    = 0;
    i64   h    = 0;
    switch (unit) {
    case CU_YEAR:               d = epochdays(c.year, 1, 1);           break;
    case CU_YEARMONTH:          d = epochdays(c.year, c.month, 1);     break;
    case CU_YEARMONTHDATE:      d = epochdays(c.year, c.month, c.day); break;
    case CU_YEARMONTHDATEHOURS: d = days; h = c.hour;                  break;
    case CU_MONTH:              d = epochdays(2012, c.month, 1);       break;
    case CU_DATE:               d = epochdays(2012, 1, c.day);         break;
    case CU_DAY: d = epochdays(2012, 1, 1) + chartweekday(days);       break;
    case CU_HOURS:              d = epochdays(2012, 1, 1); h = c.hour; break;
    }
    return (f64)((d*24 + h) * 3600000);
}

// The default format of a time unit's values, as Vega-Lite's
static Str charttuformat(i32 unit)
{
    switch (unit) {
    case CU_YEAR:               return "%Y";
    case CU_YEARMONTH:          return "%b %Y";
    case CU_YEARMONTHDATE:      return "%b %d, %Y";
    case CU_YEARMONTHDATEHOURS: return "%b %d, %Y %H:00";
    case CU_MONTH:              return "%b";
    case CU_DATE:               return "%d";
    case CU_DAY:                return "%a";
    case CU_HOURS:              return "%H:00";
    }
    return "%b %d, %Y";
}


// Parsing

struct ChartParser {
    Arena      *perm;
    Arena      *scratch;    // the JSON tree's, and temporaries
    ChartField *fields;     // CHART_FIELDMAX, in scratch
    i32         nfields;
    b32         usesfield;  // the layer being parsed reads a field
    ChartWhy    why;
};

static b32 cpok(ChartParser *p)
{
    return !p->why.set;
}

static void cpfail(ChartParser *p, Str a, Str name = {}, Str b = {})
{
    whyset(&p->why, a, name, b);
}

template<typename T>
static T *cpalloc(ChartParser *p, iz n)
{
    T *r = chartalloc<T>(p->perm, n);
    if (!r) {
        cpfail(p, "too much data");
    }
    return r;
}

// s in perm as it is (a field's name, to find it in the data), or a null
// string (and the reason) when it doesn't fit.
static Str cpcopy(ChartParser *p, Str s)
{
    if (!s.data) {
        return s;
    }
    u8 *d = cpalloc<u8>(p, s.len);
    if (!d) {
        return {};
    }
    copybytes(d, s.data, s.len);
    return {d, s.len};
}

// s in perm as text to show: valid UTF-8 (chartfixutf8).
static Str cpclone(ChartParser *p, Str s)
{
    if (!s.data || chartvalid(s)) {
        return cpcopy(p, s);
    }
    iz  n = chartfixutf8(0, s);
    u8 *d = cpalloc<u8>(p, n);
    if (!d) {
        return {};
    }
    return {d, chartfixutf8(d, s)};
}

static Str cpcat(ChartParser *p, Str a, Str b, Str c = {})
{
    u8 *d = cpalloc<u8>(p, a.len + b.len + c.len);
    if (!d) {
        return {};
    }
    copybytes(d, a.data, a.len);
    copybytes(d+a.len, b.data, b.len);
    copybytes(d+a.len+b.len, c.data, c.len);
    return {d, a.len + b.len + c.len};
}

// A string, or an array of strings joined by newlines (titles' lines).
// Null data for anything else. When flat, as text marks' lines, a
// string's own newlines are spaces, as a canvas draws them, so that only
// an array makes lines.
static Str cpflat(Str s, b32 flat)
{
    for (iz i = 0; flat && i<s.len; i++) {
        s.data[i] = s[i]=='\n' ? ' ' : s[i];
    }
    return s;
}

static Str cplines(ChartParser *p, Json *j, b32 flat = 0)
{
    if (j->type == JSON_STRING) {
        return cpflat(cpclone(p, j->str), flat);
    } else if (j->type != JSON_ARRAY) {
        return {};
    }
    iz len = 0;
    for (Json *e = j->child; e; e = e->next) {
        len += chartfixutf8(0, jsonstr(e)) + 1;
    }
    u8 *d = cpalloc<u8>(p, len);
    if (!d) {
        return {};
    }
    iz n = 0;
    for (Json *e = j->child; e; e = e->next) {
        if (n) d[n++] = '\n';
        iz len = chartfixutf8(d+n, jsonstr(e));
        cpflat({d+n, len}, flat);
        n += len;
    }
    return {d, n};
}

static b32 chartamong(Str s, Str const *set, iz n)
{
    for (iz i = 0; i < n; i++) {
        if (s == set[i]) return 1;
    }
    return 0;
}

static i32 chartwantrank(i32 t)
{
    static i32 const rank[] = {0, 3, 4, 2, 1};  // by CT_*
    return rank[t];
}

// The field's index, with this use merged into how the spec reads it, or
// -1 (and the reason) past CHART_FIELDMAX.
static i32 cpfield(ChartParser *p, Str name, i32 want, b32 needstr)
{
    i32 i = 0;
    for (; i<p->nfields && !(p->fields[i].name == name); i++) {}
    if (i == p->nfields) {
        if (i == CHART_FIELDMAX) {
            cpfail(p, "too many fields");
            return -1;
        }
        p->fields[i].name  = cpcopy(p, name);
        p->fields[i].shown = cpclone(p, name);
        p->nfields++;
    }
    ChartField *f = p->fields + i;
    if (chartwantrank(want) > chartwantrank(f->want)) {
        f->want = want;
    }
    f->needstr |= needstr;
    p->usesfield = 1;
    return i;
}

// A field name without its escapes, as titles and tips show it.
static Str cpunescape(ChartParser *p, Str name)
{
    if (find(name, "\\") < 0) {
        return cpclone(p, name);
    }
    u8 *d = cpalloc<u8>(p, name.len);
    if (!d) {
        return {};
    }
    iz n = 0;
    for (iz i = 0; i < name.len; i++) {
        i += name[i]=='\\' && i+1<name.len;
        d[n++] = name[i];
    }
    Str r = {d, n};
    return chartvalid(r) ? r : cpclone(p, r);
}

// A number, or dflt when not one, or not finite.
static f64 chartf64(Json *j, f64 dflt)
{
    f64 v = jsonfloat(j, dflt);
    return chartfinite(v) ? v : dflt;
}

static ChartLit chartnull()
{
    ChartLit r = {};
    r.num  = chartnan();
    r.time = chartnan();
    return r;
}

// A JSON number as JavaScript prints it, in a stack buffer's worth.
static Str cpnumtext(ChartParser *p, f64 v)
{
    u8  tmp[40];
    Buf b = chartstackbuf(tmp, countof(tmp));  // printjsonnum: <= 22 bytes
    printjsonnum(&b, v);
    return cpclone(p, finish(&b));
}

// A value the spec writes: a number, a string, a boolean, null, or a
// DateTime object. Expressions and other objects fail.
static ChartLit chartlit(ChartParser *p, Json *j)
{
    ChartLit r = chartnull();
    switch (j->type) {
    case JSON_MISSING:
    case JSON_NULL:
        break;
    case JSON_NUMBER:
        r.num = chartf64(j, chartnan());
        if (r.num == r.num) {
            r.time = r.num;
            r.str  = cpnumtext(p, r.num);
        }
        break;
    case JSON_STRING: {
        r.str = cpclone(p, j->str);
        Float f = chartnum(j->str);
        r.num = f.ok ? f.val : r.num;
        ChartDate d = isodate(j->str);
        r.time = d.ok ? (f64)d.ms : r.time;
    } break;
    case JSON_BOOL:
        r.str = j->boolean ? Str("true") : Str("false");
        break;
    case JSON_ARRAY:
        cpfail(p, "a list isn't supported as a value");
        break;
    case JSON_OBJECT: {
        if (jsonget(j, "expr")->type != JSON_MISSING) {
            cpfail(p, "an expression isn't supported");
            break;
        }
        ChartDate d = chartdatetime(j);
        if (!d.ok) {
            cpfail(p, "the date object isn't supported");
            break;
        }
        r.time = (f64)d.ms;
    } break;
    }
    return r;
}

// A list of values, or null (and n 0) for an empty list.
static ChartLit *chartlits(ChartParser *p, Json *arr, i32 *n)
{
    *n = 0;
    if (!arr->len) {
        return 0;
    }
    ChartLit *r = cpalloc<ChartLit>(p, arr->len);
    if (!r) {
        return 0;
    }
    for (Json *e = arr->child; e && cpok(p); e = e->next) {
        r[(*n)++] = chartlit(p, e);
    }
    return r;
}

static i32 chartaggregate(Str s)
{
    static Str const names[] = {
        "", "count", "sum", "mean", "median", "min", "max", "distinct",
    };
    if (s == "average") {
        return CG_MEAN;
    }
    for (i32 i = 1; i < countof(names); i++) {
        if (s == names[i]) return i;
    }
    return -1;
}

static i32 charttimeunit(Str s)
{
    if (startswith(s, "utc")) {
        s = cuthead(s, 3);
    }
    for (i32 i = 1; i < countof(chartunits); i++) {
        if (s == chartunits[i]) return i;
    }
    return -1;
}

// Check a format string for the type it will format: a time format for
// temporal fields (or formatType time), else a number format, or a time
// format when the type is yet to be inferred.
static void cpformat(ChartParser *p, Str fmt, i32 ftype, i32 type)
{
    if (!fmt.len) {
        return;
    }
    b32 time = charttimebad(fmt) < 0;
    b32 num  = chartnumfmt(fmt).ok;
    b32 ok   = ftype==CT_TEMPORAL || type==CT_TEMPORAL ? time :
               ftype==CT_QUANT || type==CT_QUANT ? num :
               num || (time && find(fmt, "%")>=0);  // either, by its type
    if (!ok) {
        cpfail(p, "the format ", fmt, " isn't supported");
    }
}

// formatType: CT_QUANT for number, CT_TEMPORAL for time and utc.
static i32 cpformattype(ChartParser *p, Json *j)
{
    if (j->type == JSON_MISSING) {
        return CT_NONE;
    }
    Str s = jsonstr(j);
    if (s == "number") {
        return CT_QUANT;
    } else if (s=="time" || s=="utc") {
        return CT_TEMPORAL;
    }
    cpfail(p, "the formatType ", s, " isn't supported");
    return CT_NONE;
}

static b32 chartposition(i32 chan)
{
    return chan==CC_X || chan==CC_Y || chan==CC_X2 || chan==CC_Y2 ||
           chan==CC_XOFFSET || chan==CC_YOFFSET || chan==CC_THETA;
}

// An axis or legend: its title, grid, format and orient. Its other keys
// are presentation, ignored.
static void chartguide(ChartParser *p, Json *g, i32 type, ChartGuide *r)
{
    r->grid = -1;
    if (g->type == JSON_NULL) {
        r->hide = 1;
        return;
    } else if (g->type != JSON_OBJECT) {
        return;
    }
    Json *title = jsonget(g, "title");
    if (title->type==JSON_NULL || (title->type==JSON_STRING && !title->str.len)) {
        r->notitle = 1;
    } else {
        r->title = cplines(p, title);
    }
    Json *grid = jsonget(g, "grid");
    if (grid->type == JSON_BOOL) {
        r->grid = grid->boolean;
    }
    r->formattype = cpformattype(p, jsonget(g, "formatType"));
    r->format     = cpclone(p, jsonstr(jsonget(g, "format")));
    cpformat(p, r->format, r->formattype, type);
    Str orient = jsonstr(jsonget(g, "orient"));
    if (orient.len) {
        b32 below = orient=="bottom" || orient=="top" ||
                    orient=="bottom-left" || orient=="bottom-right";
        r->orient = below ? CO_BOTTOM : CO_RIGHT;
    }
    f64 step = chartf64(jsonget(g, "tickMinStep"), 0);
    r->tickminstep = step>0 ? step : 0;
    f64 limit = chartf64(jsonget(g, "labelLimit"), -1);
    r->labellimit = limit>0 ? chartclampf(limit, 0, 1e6) : limit==0 ? -1 : 0;
}

static void chartscale(ChartParser *p, Json *s, i32 chan, ChartScale *r)
{
    r->zero = -1;
    r->nice = -1;
    r->dmin = chartnull();
    r->dmax = chartnull();
    if (s->type == JSON_NULL) {
        r->identity = 1;
        return;
    } else if (s->type != JSON_OBJECT) {
        return;
    }

    Str type = jsonstr(jsonget(s, "type"));
    if (type == "linear") {
        r->type = CL_LINEAR;
    } else if (type == "log") {
        r->type = CL_LOG;
    } else if (type.data && !(type=="time" || type=="utc" || type=="band" ||
                              type=="point" || type=="ordinal")) {
        cpfail(p, "the scale type ", type, " isn't supported");
        return;
    }

    Json *domain = jsonget(s, "domain");
    if (domain->type == JSON_ARRAY) {
        r->domain = chartlits(p, domain, &r->ndomain);
    }  // "unaggregated" and a selection's domain are ignored
    r->dmin = chartlit(p, jsonget(s, "domainMin"));
    r->dmax = chartlit(p, jsonget(s, "domainMax"));

    Json *zero = jsonget(s, "zero");
    if (zero->type == JSON_BOOL) {
        r->zero = zero->boolean;
    }
    Json *nice = jsonget(s, "nice");
    if (nice->type == JSON_BOOL) {
        r->nice = nice->boolean;
    } else if (nice->type==JSON_NUMBER || nice->type==JSON_STRING) {
        r->nice = 1;
    }
    r->reverse = jsonbool(jsonget(s, "reverse"), 0);
    r->padding = chartclampf(chartf64(jsonget(s, "padding"), 0), 0, 1e6);

    Json *range = jsonget(s, "range");
    if (range->type==JSON_MISSING || range->type==JSON_STRING) {
        return;  // a named range: the theme's
    } else if (chan!=CC_COLOR || range->type!=JSON_ARRAY) {
        cpfail(p, "the scale range for ", chartchans[chan], " isn't supported");
        return;
    }
    r->range = cpalloc<u32>(p, range->len);
    for (Json *e = range->child; e && r->range; e = e->next) {
        ChartRgb c = chartrgb(jsonstr(e));
        if (!c.ok) {
            cpfail(p, "the color ", jsonstr(e), " isn't supported");
            return;
        }
        r->range[r->nrange++] = c.rgb;
    }
}

static void chartsort(ChartParser *p, Json *s, ChartDef *d)
{
    switch (s->type) {
    case JSON_MISSING:
        return;
    case JSON_NULL:
        d->sort = CS_NONE;
        return;
    case JSON_STRING: {
        Str name = s->str;
        if (name == "ascending") {
            d->sort = CS_ASCENDING;
            return;
        } else if (name == "descending") {
            d->sort = CS_DESCENDING;
            return;
        }
        b32 desc = startswith(name, "-");
        Str chan = cuthead(name, desc);
        for (i32 c = 0; c < CC_N; c++) {
            if (chan == chartchans[c]) {
                d->sort     = CS_CHANNEL;
                d->sortchan = c;
                d->sortdesc = desc;
                return;
            }
        }
        cpfail(p, "the sort ", name, " isn't supported");
    } return;
    case JSON_ARRAY:
        d->sort     = CS_LIST;
        d->sortlist = chartlits(p, s, &d->nsort);
        return;
    case JSON_OBJECT: {
        for (Json *m = s->child; m; m = m->next) {
            if (!(m->key=="field" || m->key=="op" || m->key=="order" ||
                  m->key=="encoding")) {
                cpfail(p, "the sort's ", m->key, " isn't supported");
                return;
            }
        }
        Json *order = jsonget(s, "order");
        Str   ord   = jsonstr(order);
        if (ord.data && !(ord=="ascending" || ord=="descending")) {
            cpfail(p, "the sort order ", ord, " isn't supported");
            return;
        }
        b32 desc = ord == "descending";
        Str enc  = jsonstr(jsonget(s, "encoding"));
        if (enc.data) {
            for (i32 c = 0; c < CC_N; c++) {
                if (enc == chartchans[c]) {
                    d->sort     = CS_CHANNEL;
                    d->sortchan = c;
                    d->sortdesc = desc;
                    return;
                }
            }
            cpfail(p, "the sort encoding ", enc, " isn't supported");
            return;
        }
        Json *field = jsonget(s, "field");
        Json *op    = jsonget(s, "op");
        if (field->type==JSON_MISSING && op->type==JSON_MISSING) {
            d->sort = order->type==JSON_NULL ? CS_NONE :
                      desc ? CS_DESCENDING : CS_ASCENDING;
            return;
        }
        // Without an op, prepare picks one (chartsortop)
        i32 agg = op->type==JSON_MISSING ? CG_NONE : chartaggregate(jsonstr(op));
        if (agg < 0) {
            cpfail(p, "the aggregate ", jsonstr(op), " isn't supported");
            return;
        }
        d->sort      = CS_FIELD;
        d->sortdesc  = desc;
        d->sortop    = agg;
        d->sortfield = -1;
        Str name = jsonstr(field);
        if (name.data) {
            b32 num = agg!=CG_COUNT && agg!=CG_DISTINCT;
            d->sortfield = cpfield(p, name, num ? CT_QUANT : CT_NONE, agg==CG_DISTINCT);
        } else if (agg != CG_COUNT) {
            cpfail(p, "the sort has no field");
        }
    } return;
    }
    cpfail(p, "the sort isn't supported");
}

static i32 chartbin(ChartParser *p, Json *b)
{
    switch (b->type) {
    case JSON_MISSING:
    case JSON_NULL:
        return 0;
    case JSON_BOOL:
        return b->boolean ? 10 : 0;
    case JSON_OBJECT: {
        i64 max = 10;
        for (Json *m = b->child; m; m = m->next) {
            if (m->key != "maxbins") {
                cpfail(p, "the bin's ", m->key, " isn't supported");
                return 0;
            }
            max = jsonint(m, 0);
            if (max<2 || max>1000) {
                cpfail(p, "the maxbins isn't 2 to 1,000");
                return 0;
            }
        }
        return (i32)max;
    }
    case JSON_STRING:
        cpfail(p, "the bin ", b->str, " isn't supported");
        return 0;
    }
    cpfail(p, "the bin isn't supported");
    return 0;
}

static i32 chartunitof(ChartParser *p, Json *u)
{
    Str name = jsonstr(u);
    if (u->type == JSON_MISSING) {
        return CU_NONE;
    } else if (u->type == JSON_OBJECT) {
        for (Json *m = u->child; m; m = m->next) {
            if (!(m->key=="unit" || m->key=="utc")) {
                cpfail(p, "the timeUnit's ", m->key, " isn't supported");
                return CU_NONE;
            }
        }
        name = jsonstr(jsonget(u, "unit"));
    }
    i32 unit = charttimeunit(name);
    if (unit < 0) {
        cpfail(p, "the timeUnit ", name, " isn't supported");
        return CU_NONE;
    }
    return unit;
}

static i32 charttypeof(ChartParser *p, Json *t)
{
    static Str const names[] = {
        "", "quantitative", "temporal", "ordinal", "nominal",
    };
    if (t->type == JSON_MISSING) {
        return CT_NONE;
    }
    Str s = jsonstr(t);
    for (i32 i = 1; i < countof(names); i++) {
        if (s == names[i]) return i;
    }
    cpfail(p, "the type ", s, " isn't supported");
    return CT_NONE;
}

// Vega-Lite's title for a field definition: "Count of Records", "x
// (binned)", "date (year-month)", "Sum of sales", or the field.
static Str charttitle(ChartParser *p, ChartDef *d, Str agg)
{
    static Str const units[] = {
        "", "year", "year-month", "year-month-date", "year-month-date-hours",
        "month", "date", "day", "hours",
    };
    if (d->aggregate == CG_COUNT) {
        return "Count of Records";
    } else if (d->bin) {
        return cpcat(p, d->name, " (binned)");
    } else if (d->timeunit) {
        Str parts = cpcat(p, " (", units[d->timeunit], ")");
        return cpcat(p, d->name, parts);
    } else if (d->aggregate) {
        u8  word[16] = {};
        iz  n        = agg.len<16 ? agg.len : 16;
        copybytes(word, agg.data, n);
        word[0] = n ? (u8)(word[0] - 32*(word[0]>='a' && word[0]<='z')) : 0;
        return cpcat(p, {word, n}, " of ", d->name);
    }
    return d->name;
}

static Str const chartdefkeys[] = {
    "field", "type", "aggregate", "bin", "timeUnit", "sort", "stack",
    "scale", "axis", "legend", "title", "format", "formatType", "datum",
    "value", "condition", "param", "selection", "empty", "bandPosition",
};

// One channel's definition. A condition on a selection stands in for
// the whole definition, since with no interaction the selection is empty,
// and empty selects everything (unless empty is false: the definition
// without it then).
// like is the type of one that doesn't say its own: an end's is its
// beginning's.
static void chartdef(ChartParser *p, Json *j, i32 chan, i32 like, ChartDef *d)
{
    Str cname = chartchans[chan];
    d->field      = -1;
    d->sortchan   = -1;
    d->sortfield  = -1;
    d->lit        = chartnull();
    d->scale.zero = -1;
    d->scale.nice = -1;
    d->scale.dmin = chartnull();
    d->scale.dmax = chartnull();
    d->guide.grid = -1;

    if (j->type==JSON_ARRAY && chan==CC_DETAIL) {
        if (j->len != 1) {
            cpfail(p, "several detail fields aren't supported");
            return;
        }
        j = j->child;
    }
    if (j->type != JSON_OBJECT) {
        cpfail(p, "the channel ", cname, " isn't an object");
        return;
    }
    Json *cond = jsonget(j, "condition");
    if (cond->type == JSON_ARRAY) {
        cond = cond->len==1 ? cond->child : cond;
    }
    if (cond->type != JSON_MISSING) {
        if (cond->type != JSON_OBJECT) {
            cpfail(p, "several conditions aren't supported");
            return;
        } else if (jsonget(cond, "test")->type != JSON_MISSING) {
            cpfail(p, "a conditional encoding isn't supported");
            return;
        } else if (jsonbool(jsonget(cond, "empty"), 1)) {
            j = cond;
        }
    }
    for (Json *m = j->child; m; m = m->next) {
        if (!chartamong(m->key, chartdefkeys, countof(chartdefkeys))) {
            cpfail(p, "the encoding's ", m->key, " isn't supported");
            return;
        }
    }

    Json *field = jsonget(j, "field");
    Str   agg   = jsonstr(jsonget(j, "aggregate"));
    if (field->type == JSON_STRING) {
        d->kind = CD_FIELD;
    } else if (field->type != JSON_MISSING) {
        cpfail(p, "the field of ", cname, " isn't a string");
        return;
    } else if (agg == "count") {
        d->kind = CD_FIELD;
    } else if (jsonget(j, "datum")->type != JSON_MISSING) {
        d->kind = CD_DATUM;
    } else if (jsonget(j, "value")->type != JSON_MISSING) {
        d->kind = CD_VALUE;
    } else {
        cpfail(p, "the channel ", cname, " has no field, datum or value");
        return;
    }
    if ((chan==CC_SIZE || chan==CC_OPACITY) && d->kind!=CD_VALUE) {
        cpfail(p, "the channel ", cname, " takes only a value here");
        return;
    }

    d->type = charttypeof(p, jsonget(j, "type"));
    d->type = !d->type && d->kind==CD_FIELD ? like : d->type;
    if (agg.data) {
        d->aggregate = chartaggregate(agg);
        if (d->aggregate < 0) {
            cpfail(p, "the aggregate ", agg, " isn't supported");
            return;
        }
    } else if (jsonget(j, "aggregate")->type != JSON_MISSING) {
        Json *a = jsonget(j, "aggregate");
        Str   k = a->type==JSON_OBJECT && a->child ? a->child->key : Str("");
        cpfail(p, "the aggregate ", k, " isn't supported");
        return;
    }
    d->bin      = chartbin(p, jsonget(j, "bin"));
    d->timeunit = chartunitof(p, jsonget(j, "timeUnit"));
    chartsort(p, jsonget(j, "sort"), d);

    Json *stack = jsonget(j, "stack");
    Str   sname = jsonstr(stack);
    if (stack->type==JSON_NULL || (stack->type==JSON_BOOL && !stack->boolean)) {
        d->stack = CK_NONE;
    } else if (stack->type==JSON_BOOL || sname=="zero") {
        d->stack = CK_ZERO;
    } else if (sname == "normalize") {
        d->stack = CK_NORMALIZE;
    } else if (stack->type != JSON_MISSING) {
        cpfail(p, "the stack ", sname, " isn't supported");
        return;
    }
    if (!cpok(p)) {
        return;
    }

    // Vega-Lite's default types, where they don't wait for the data
    if (!d->type) {
        if (d->timeunit) {
            d->type = CT_TEMPORAL;
        } else if (d->bin || d->aggregate || chan==CC_THETA) {
            d->type = CT_QUANT;
        } else if (chan==CC_COLOR || chan==CC_DETAIL || chan==CC_XOFFSET || chan==CC_YOFFSET) {
            d->type = d->kind==CD_FIELD ? CT_NOMINAL : CT_NONE;
        }
    }

    chartscale(p, jsonget(j, "scale"), chan, &d->scale);
    Json *guide = jsonget(j, chartposition(chan) ? Str("axis") : Str("legend"));
    chartguide(p, guide, d->type, &d->guide);
    d->formattype = cpformattype(p, jsonget(j, "formatType"));
    d->format     = cpclone(p, jsonstr(jsonget(j, "format")));
    cpformat(p, d->format, d->formattype, d->type);

    if (d->kind == CD_FIELD) {
        Str name = jsonstr(field);
        if (name.data) {
            i32  want = d->type;
            b32  text = chan==CC_TEXT || chan==CC_DETAIL;
            b32  str  = want==CT_ORDINAL || want==CT_NOMINAL ||
                        (text && !want) || d->aggregate==CG_DISTINCT;
            if (d->aggregate==CG_COUNT || d->aggregate==CG_DISTINCT) {
                want = CT_NONE;  // counted, whatever they hold
            }
            d->field = cpfield(p, name, want, str);
            d->name  = cpunescape(p, name);
        }
        Json *title = jsonget(j, "title");
        if (title->type == JSON_NULL) {
            d->title = "";
        } else if (title->type != JSON_MISSING) {
            d->title = cplines(p, title);
        } else {
            d->title = charttitle(p, d, agg);
        }
    } else {
        Json *v = jsonget(j, d->kind==CD_DATUM ? Str("datum") : Str("value"));
        if (d->kind==CD_VALUE && chan==CC_COLOR && v->type==JSON_STRING) {
            ChartRgb c = chartrgb(v->str);
            if (!c.ok) {
                cpfail(p, "the color ", v->str, " isn't supported");
                return;
            }
            d->rgb    = c.rgb;
            d->hasrgb = 1;
        }
        b32 text = v->type==JSON_ARRAY || v->type==JSON_STRING;
        if (d->kind==CD_VALUE && text && chan==CC_TEXT) {
            d->lit     = chartnull();
            d->lit.str = cplines(p, v, 1);
        } else {
            d->lit = chartlit(p, v);
            if (chan==CC_TEXT && v->type==JSON_STRING) {
                d->lit.str = cplines(p, v, 1);  // one line, as a canvas draws it
            }
        }
        d->title = cplines(p, jsonget(j, "title"));
    }
}

static void chartmark(ChartParser *p, Json *j, ChartMark *m)
{
    m->opacity       = -1;
    m->fillopacity   = -1;
    m->strokeopacity = -1;
    m->size          = -1;
    m->strokewidth   = -1;
    m->fontsize      = -1;
    m->inner         = -1;
    m->outer         = -1;
    m->align         = -1;
    m->baseline      = -1;

    Json *type = j->type==JSON_OBJECT ? jsonget(j, "type") : j;
    Str   name = jsonstr(type);
    if (!name.data) {
        cpfail(p, "the mark has no type");
        return;
    }
    m->type = 0;
    for (; m->type<CM_N && !(name == chartmarks[m->type]); m->type++) {}
    if (m->type == CM_N) {
        cpfail(p, "the mark ", name, " isn't drawn here");
        return;
    }
    m->filled = jsonbool(jsonget(j, "filled"), -1);
    i32 t = m->type;
    if (t==CM_POINT || t==CM_CIRCLE || t==CM_SQUARE) {
        m->fills = m->filled>=0 ? m->filled : t!=CM_POINT;
    } else {
        m->fills = t!=CM_LINE && t!=CM_RULE;
    }
    if (j->type != JSON_OBJECT) {
        return;
    }

    // As Vega-Lite's: color paints a filled mark's fill, else its stroke,
    // and fill and stroke override it. A filled mark's stroke outlines it,
    // but a tick's, drawn as a segment. A hollow point stays hollow, its
    // ring the color's, and a fill paints its inside.
    b32 hollow = t==CM_POINT && m->filled<0;
    Str colors[] = {
        "color", m->fills ? Str("fill") : Str("stroke"), m->fills ? Str("stroke") : Str("fill"),
    };
    for (i32 i = 0; i < countof(colors); i++) {
        Json *c = jsonget(j, colors[i]);
        if (c->type != JSON_STRING) {
            continue;
        }
        ChartRgb rgb = chartrgb(c->str);
        b32      out = i==2 && m->fills;  // an outline may be in the theme's colors, by CSS's names
        i32      ink = out && equalfold(c->str, "canvastext") ? (i32)CP_TEXT :
                       out && equalfold(c->str, "canvas")     ? (i32)CP_BG   : (i32)CP_RGB;
        if (!rgb.ok && ink==CP_RGB) {
            cpfail(p, "the color ", c->str, " isn't supported");
            return;
        } else if (i < 2) {
            m->rgb    = rgb.rgb;
            m->hasrgb = 1;
        } else if (m->fills && t!=CM_TEXT && t!=CM_TICK) {
            m->stroke     = rgb.rgb;
            m->hasstroke  = 1;
            m->strokekind = ink;
        } else if (hollow) {
            m->fill    = rgb.rgb;
            m->hasfill = 1;
        }
    }
    f64 opacity = chartf64(jsonget(j, "opacity"), -1);
    m->opacity       = opacity<0 ? -1 : opacity>1 ? 1 : opacity;
    opacity = chartf64(jsonget(j, "fillOpacity"), -1);
    m->fillopacity   = opacity<0 ? -1 : opacity>1 ? 1 : opacity;
    opacity = chartf64(jsonget(j, "strokeOpacity"), -1);
    m->strokeopacity = opacity<0 ? -1 : opacity>1 ? 1 : opacity;
    m->size          = chartf64(jsonget(j, "size"), -1);
    m->strokewidth   = chartf64(jsonget(j, "strokeWidth"), -1);
    m->inner         = chartf64(jsonget(j, "innerRadius"), -1);
    m->outer         = chartf64(jsonget(j, "outerRadius"), -1);
    m->outer         = chartf64(jsonget(j, "radius"), m->outer);
    m->dx            = chartf64(jsonget(j, "dx"), 0);
    m->dy            = chartf64(jsonget(j, "dy"), 0);
    m->square        = jsonstr(jsonget(j, "shape")) == "square";
    m->notip         = jsonget(j, "tooltip")->type==JSON_NULL;
    m->lies          = jsonstr(jsonget(j, "orient")) == "horizontal";
    m->joins         = jsonstr(jsonget(j, "invalid")) == "filter";
    m->text          = cplines(p, jsonget(j, "text"), 1);
    m->size          = m->size<0 ? -1 : m->size;
    m->strokewidth   = m->strokewidth<0 ? -1 : m->strokewidth;

    // Text's font, its width, and its lines
    f64 limit = chartf64(jsonget(j, "limit"), 0);
    m->fontsize  = chartf64(jsonget(j, "fontSize"), -1);
    m->fontsize  = m->fontsize<0 ? -1 : m->fontsize;
    m->limit     = limit>0 ? limit : 0;
    m->linebreak = cpclone(p, jsonstr(jsonget(j, "lineBreak")));
    Json *weight = jsonget(j, "fontWeight");
    Str   wname  = jsonstr(weight);
    Float wnum   = chartnum(wname);
    m->bold = wname=="bold" || wname=="bolder" || chartf64(weight, 0)>=600 ||
              (wnum.ok && wnum.val>=600);

    Json *point = jsonget(j, "point");
    if (point->type == JSON_BOOL) {
        m->point = point->boolean;
    } else if (point->type == JSON_OBJECT) {
        m->point = 1;
    } else if (jsonstr(point) == "transparent") {
        m->point = 2;
    }

    static Str const interps[] = {
        "linear", "step", "step-before", "step-after", "monotone",
    };
    Json *interp = jsonget(j, "interpolate");
    if (interp->type != JSON_MISSING) {
        Str s = jsonstr(interp);
        m->interp = 0;
        for (; m->interp<countof(interps) && !(s == interps[m->interp]); m->interp++) {}
        if (m->interp == countof(interps)) {
            cpfail(p, "the interpolate ", s, " isn't supported");
            return;
        }
    }

    Str align = jsonstr(jsonget(j, "align"));
    m->align = align=="left" ? CA_LEFT : align=="center" ? CA_CENTER :
               align=="right" ? CA_RIGHT : -1;
    Str base = jsonstr(jsonget(j, "baseline"));
    m->baseline = base=="top" || base=="line-top" ? CB_TOP :
                  base=="middle" ? CB_MIDDLE :
                  base=="bottom" || base=="alphabetic" || base=="line-bottom" ?
                  CB_BOTTOM : -1;
}

// A filter's value under a single time unit, as Vega-Lite's valueExpr
// reads it: a number below 10,000, or text that isn't a date, is the
// unit's own value (year 2005, month 3 or "Mar", date 15, day 0 or "Sun",
// hours 13), its time as chartunit puts that value: in 2012 but for year.
// Other values keep the time chartlit read.
static void chartunitlit(ChartLit *l, Json *j, i32 unit)
{
    if (!(unit==CU_YEAR || unit==CU_MONTH || unit==CU_DATE ||
          unit==CU_DAY  || unit==CU_HOURS)) {
        return;
    }
    i64 name = 0;  // a month or day by name, 1-based
    f64 v    = chartnan();
    if (j->type == JSON_NUMBER) {
        if (!(l->num < 10000)) {
            return;
        }
        v = l->num;
    } else if (j->type == JSON_STRING) {
        if (isodate(j->str).ok) {
            return;
        }
        if (unit == CU_MONTH) {
            name = chartmonthname(j->str);
        } else if (unit == CU_DAY) {
            for (i32 d = 0; d<7 && !name; d++) {
                Str n = chartdaynames[d];
                name  = equalfold(j->str, n) || equalfold(j->str, takehead(n, 3)) ? d+1 : 0;
            }
        } else {
            v = l->num;  // a number in text
        }
        v = name ? (f64)(unit==CU_MONTH ? name : name-1) : v;
    } else {
        return;
    }

    // As JavaScript's Date: each part truncated, past its range carrying
    l->time = chartnan();
    if (!(v>-1e6 && v<1e6)) {
        return;
    }
    i64 n    = (i64)v;  // toward zero
    i64 base = epochdays(2012, 1, 1);
    i64 days = base;
    i64 h    = 0;
    switch (unit) {
    case CU_YEAR:
        days = epochdays(n, 1, 1);
        break;
    case CU_MONTH: {
        i64 y = chartfloordiv(n-1, 12);
        days  = epochdays(2012+y, n - 12*y, 1);
    } break;
    case CU_DATE:
        days = base + n - 1;
        break;
    case CU_DAY:  // the date v % 7 + 1, remainder as JavaScript's
        days = base + (i64)(v - 7*(f64)(i64)(v/7) + 1) - 1;
        break;
    case CU_HOURS:
        h = n;
        break;
    }
    l->time = (f64)((days*24 + h) * 3600000);
}

// Expressions: a subset of Vega's, for filter and calculate. Literals,
// datum.field and datum["field"], the operators ! - + * / % + - < <= >
// >= == != === !== && || ?: with JavaScript's precedence, and the
// functions in chartexprfns. Parsed once, into perm, and evaluated per
// row when prepared (chartevalx).

static Str const chartexprfns[] = {  // by CEF_*
    "isValid", "isNumber", "isString", "isBoolean", "toNumber",
    "toString", "toBoolean", "abs", "round", "floor", "ceil", "sqrt",
    "min", "max", "year", "month", "date", "day", "hours", "minutes",
    "seconds",
};

static Str const cebinops[] = {
    "===", "!==", "==", "!=", "<=", ">=", "&&", "||", "<", ">", "+", "-",
    "*", "/", "%",
};
static i32 const cebinop[] = {
    CE_SEQ, CE_SNE, CE_EQ, CE_NE, CE_LTE, CE_GTE, CE_AND, CE_OR, CE_LT,
    CE_GT, CE_ADD, CE_SUB, CE_MUL, CE_DIV, CE_MOD,
};

struct ChartExprParser {
    ChartParser *p;
    Str          s;
    iz           i;
    i32          depth;
    u8          *name;  // room for a field's name: 3*s.len
};

static b32 chartidstart(u8 c)
{
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_' || c=='$';
}

static b32 chartidchar(u8 c)
{
    return chartidstart(c) || digit(c);
}

// The reason, with where: "the expression isn't supported (a member at 7)".
static void cefail(ChartExprParser *e, Str what)
{
    u8  tmp[64];
    Buf b = chartstackbuf(tmp, countof(tmp));
    print(&b, " (");
    print(&b, what);
    print(&b, " at ");
    print(&b, (i64)e->i);
    putbyte(&b, ')');
    cpfail(e->p, "the expression isn't supported", {}, finish(&b));
}

static void ceunexpected(ChartExprParser *e)
{
    b32 end = e->i == e->s.len;
    cefail(e, end ? Str("unexpected end of input") : Str("unexpected character"));
}

static void ceskip(ChartExprParser *e)
{
    for (; e->i<e->s.len && chartin(" \t\n\r\v\f", e->s[e->i]); e->i++) {}
}

static u8 cepeek(ChartExprParser *e)  // after blanks; 0 at the end
{
    ceskip(e);
    return e->i<e->s.len ? e->s[e->i] : 0;
}

static b32 ceeat(ChartExprParser *e, Str tok)
{
    ceskip(e);
    if (!startswith(cuthead(e->s, e->i), tok)) {
        return 0;
    }
    e->i += tok.len;
    return 1;
}

// A node over operands a, b, c (or a's list), no higher than CHART_NESTMAX.
static ChartExpr *cenode(ChartExprParser *e, i32 op, ChartExpr *a = 0, ChartExpr *b = 0, ChartExpr *c = 0)
{
    ChartExpr *r = cpalloc<ChartExpr>(e->p, 1);
    if (!r) {
        return 0;
    }
    if (b) a->next = b;
    if (c) b->next = c;
    r->op  = op;
    r->kid = a;
    i32 h  = 0;
    for (ChartExpr *k = a; k; k = k->next) {
        h = k->height>h ? k->height : h;
    }
    r->height = h + 1;
    if (r->height > CHART_NESTMAX) {
        cpfail(e->p, "the expression nests too deeply");
        return 0;
    }
    return r;
}

static i32 cehex(ChartExprParser *e, i32 n)  // n hex digits, or -1
{
    i32 v = 0;
    for (i32 k = 0; k < n; k++) {
        i32 d = e->i<e->s.len ? charthex(e->s[e->i]) : -1;
        if (d < 0) {
            return -1;
        }
        v = v<<4 | d;
        e->i++;
    }
    return v;
}

// The quoted string at i, its escapes as JavaScript's, in perm as valid
// UTF-8 (lone surrogates as U+FFFD).
static Str cestring(ChartExprParser *e)
{
    Str s   = e->s;
    u8  q   = s[e->i++];
    iz  end = e->i;  // the closing quote, or the end
    for (; end<s.len && s[end]!=q; end++) {
        end += s[end]=='\\';
    }
    end = end<s.len ? end : s.len;
    u8 *d = cpalloc<u8>(e->p, end - e->i);  // never longer than written
    if (!d) {
        return {};
    }
    iz n = 0;
    for (;;) {
        if (e->i == s.len) {
            ceunexpected(e);
            return {};
        }
        u8 c = s[e->i++];
        if (c == q) {
            break;
        } else if (c!='\\' || e->i==s.len) {
            d[n++] = c;  // a backslash at the end: unexpected next time
            continue;
        }
        iz  at = e->i - 1;
        i32 cp = -1;
        switch (c = s[e->i++]) {
        case 'n': cp = '\n'; break;
        case 't': cp = '\t'; break;
        case 'r': cp = '\r'; break;
        case 'b': cp = '\b'; break;
        case 'f': cp = '\f'; break;
        case 'v': cp = '\v'; break;
        case '0': cp = 0;    break;
        case 'x': cp = cehex(e, 2); break;
        case 'u':
            if (e->i<s.len && s[e->i]=='{') {
                cp = 0;
                for (e->i++; e->i<s.len && charthex(s[e->i])>=0 && cp<=0x10ffff; e->i++) {
                    cp = cp<<4 | charthex(s[e->i]);
                }
                b32 ok = e->i<s.len && s[e->i]=='}' && cp<=0x10ffff &&
                         charthex(s[e->i-1])>=0;
                cp = ok ? cp : -1;
                e->i += ok;
            } else {
                cp = cehex(e, 4);
                iz save = e->i;
                if (cp>=0xd800 && cp<=0xdbff && startswith(cuthead(s, e->i), "\\u")) {
                    e->i += 2;
                    i32 lo = cehex(e, 4);
                    if (lo>=0xdc00 && lo<=0xdfff) {
                        cp = 0x10000 + ((cp - 0xd800)<<10) + (lo - 0xdc00);
                    } else {
                        e->i = save;
                    }
                }
            }
            break;
        case '\r':
            e->i += e->i<s.len && s[e->i]=='\n';
            continue;  // a line continued
        case '\n':
            continue;
        default:
            d[n++] = c;
            continue;
        }
        if (cp < 0) {
            e->i = at;
            cefail(e, "a bad escape");
            return {};
        }
        n += utf8encode(d+n, cp);
    }
    Str r = {d, n};
    return chartvalid(r) ? r : cpclone(e->p, r);
}

static ChartExpr *cenumber(ChartExprParser *e)
{
    Str s  = e->s;
    iz  at = e->i;
    for (; e->i<s.len && digit(s[e->i]); e->i++) {}
    if (e->i<s.len && s[e->i]=='.') {
        for (e->i++; e->i<s.len && digit(s[e->i]); e->i++) {}
    }
    if (e->i<s.len && (s[e->i]=='e' || s[e->i]=='E')) {
        iz exp = ++e->i;
        e->i += exp<s.len && (s[exp]=='+' || s[exp]=='-');
        for (; e->i<s.len && digit(s[e->i]); e->i++) {}
        e->i = digit(s[e->i-1]) ? e->i : exp-1;
    }
    if (e->i<s.len && chartidchar(s[e->i])) {
        ceunexpected(e);  // 0x1f, 1e, 3px
        return 0;
    } else if (s[at]=='0' && at+1<e->i && digit(s[at+1])) {
        e->i = at;
        cefail(e, "a leading zero");  // octal, as 007, in Vega
        return 0;
    }
    Float f = chartdecimal(span(s.data+at, s.data+e->i), 0);
    if (!f.ok) {
        e->i = at;
        ceunexpected(e);  // never, as scanned
        return 0;
    }
    ChartExpr *r = cenode(e, CE_LIT);
    if (r) {
        r->lit.type = CV_NUM;
        r->lit.num  = f.val;  // infinite past f64's range
    }
    return r;
}

// datum.a, datum["a"], datum.a.b: a field, nested names as a path (a.b),
// dots and backslashes in a bracket's name escaped.
static ChartExpr *cedatum(ChartExprParser *e)
{
    iz n = 0;
    for (;;) {
        u8 c = cepeek(e);
        if (c == '.') {
            e->i++;
            ceskip(e);
            iz at = e->i;
            for (; e->i<e->s.len && chartidchar(e->s[e->i]); e->i++) {}
            if (e->i==at || digit(e->s[at])) {
                ceunexpected(e);
                return 0;
            }
            if (n) e->name[n++] = '.';
            copybytes(e->name+n, e->s.data+at, e->i-at);
            n += e->i - at;
        } else if (c == '[') {
            e->i++;
            u8 q = cepeek(e);
            if (q!='"' && q!='\'') {
                ceunexpected(e);
                return 0;
            }
            Str key = cestring(e);
            if (!cpok(e->p)) {
                return 0;
            } else if (!ceeat(e, "]")) {
                ceunexpected(e);
                return 0;
            }
            if (n) e->name[n++] = '.';
            for (iz k = 0; k < key.len; k++) {
                if (key[k]=='.' || key[k]=='\\') e->name[n++] = '\\';
                e->name[n++] = key[k];
            }
        } else {
            break;
        }
    }
    if (!n) {
        cefail(e, "datum without a field");
        return 0;
    }
    i32        f = cpfield(e->p, {e->name, n}, CT_NONE, 0);
    ChartExpr *r = f<0 ? 0 : cenode(e, CE_FIELD);
    if (r) {
        r->field = f;
        e->p->fields[f].exprs = 1;
    }
    return r;
}

static ChartExpr *cecond(ChartExprParser *e);

static ChartExpr *cecall(ChartExprParser *e, i32 fn)
{
    e->i++;  // (
    ChartExpr *first = 0;
    ChartExpr *last  = 0;
    if (!ceeat(e, ")")) {
        for (;;) {
            ChartExpr *a = cecond(e);
            if (!a) {
                return 0;
            }
            if (last) last->next = a;
            first = first ? first : a;
            last  = a;
            if (ceeat(e, ")")) {
                break;
            } else if (!ceeat(e, ",")) {
                ceunexpected(e);
                return 0;
            }
        }
    }
    if (fn>=CEF_YEAR && first && first->op==CE_FIELD) {
        cpfield(e->p, e->p->fields[first->field].name, CT_TEMPORAL, 0);
    }
    ChartExpr *r = cenode(e, CE_CALL, first);
    if (r) {
        r->fn = fn;
    }
    return r;
}

// A name: datum, a function (or its utc twin), or a constant.
static ChartExpr *ceident(ChartExprParser *e)
{
    iz at = e->i;
    for (; e->i<e->s.len && chartidchar(e->s[e->i]); e->i++) {}
    Str id = span(e->s.data+at, e->s.data+e->i);
    if (id == "datum") {
        return cedatum(e);
    } else if (cepeek(e) == '(') {
        Str base = startswith(id, "utc") ? cuthead(id, 3) : id;
        i32 fn   = -1;
        for (i32 k = 0; k < countof(chartexprfns); k++) {
            fn = id==chartexprfns[k] || (k>=CEF_YEAR && base==chartexprfns[k]) ? k : fn;
        }
        if (fn < 0) {
            cpfail(e->p, "the expression function ", id, " isn't supported");
            return 0;
        }
        return cecall(e, fn);
    }

    ChartExpr *r = cenode(e, CE_LIT);
    if (!r) {
        return 0;
    }
    ChartVal *v = &r->lit;
    v->type = CV_NUM;
    if (id=="true" || id=="false") {
        v->type = CV_BOOL;
        v->num  = id == "true";
    } else if (id == "null") {
        v->type = CV_NULL;
    } else if (id == "NaN") {
        v->num = chartnan();
    } else if (id == "Infinity") {
        v->num = __builtin_inf();
    } else if (id == "PI") {
        v->num = 3.141592653589793;
    } else if (id == "E") {
        v->num = 2.718281828459045;
    } else {
        cpfail(e->p, "the expression name ", id, " isn't supported");
        return 0;
    }
    return r;
}

static ChartExpr *ceprimary(ChartExprParser *e)
{
    u8         c = cepeek(e);
    ChartExpr *r = 0;
    if (c == '(') {
        e->i++;
        r = cecond(e);
        if (r && !ceeat(e, ")")) {
            ceunexpected(e);
            return 0;
        }
    } else if (digit(c) || (c=='.' && e->i+1<e->s.len && digit(e->s[e->i+1]))) {
        r = cenumber(e);
    } else if (c=='"' || c=='\'') {
        Str s = cestring(e);
        r = cpok(e->p) ? cenode(e, CE_LIT) : 0;
        if (r) {
            r->lit.type = CV_STR;
            r->lit.str  = s;
        }
    } else if (chartidstart(c)) {
        r = ceident(e);
    } else {
        ceunexpected(e);  // regular expressions, lists, objects, ...
        return 0;
    }
    c = r ? cepeek(e) : 0;
    if (c=='.' || c=='[') {
        cefail(e, "a member");  // "abc".length
        return 0;
    } else if (c == '(') {
        cefail(e, "a call");
        return 0;
    }
    return r;
}

static ChartExpr *ceunary(ChartExprParser *e)
{
    u8  c  = cepeek(e);
    i32 op = c=='!' ? CE_NOT : c=='-' ? CE_NEG : c=='+' ? CE_POS : -1;
    if (op < 0) {
        return ceprimary(e);
    } else if (++e->depth > CHART_NESTMAX) {
        cpfail(e->p, "the expression nests too deeply");
        return 0;
    }
    e->i++;
    ChartExpr *a = ceunary(e);
    e->depth--;
    return a ? cenode(e, op, a) : 0;
}

static i32 ceprec(i32 op)
{
    switch (op) {
    case CE_OR:  return 1;
    case CE_AND: return 2;
    case CE_EQ: case CE_NE: case CE_SEQ: case CE_SNE: return 3;
    case CE_LT: case CE_LTE: case CE_GT: case CE_GTE: return 4;
    case CE_ADD: case CE_SUB: return 5;
    }
    return 6;  // * / %
}

// Operators of at least min's precedence, left to right, those of one
// precedence in a row as one chain. Each operator after the first binds
// no tighter than the one before, else its operand would have taken it.
static ChartExpr *cebinary(ChartExprParser *e, i32 min)
{
    ChartExpr *a     = ceunary(e);
    ChartExpr *last  = 0;  // a's last operand, when a is the chain here
    i32        prec  = 0;
    while (a) {
        ceskip(e);
        Str rest = cuthead(e->s, e->i);
        i32 k    = 0;
        for (; k<countof(cebinops) && !startswith(rest, cebinops[k]); k++) {}
        if (k==countof(cebinops) || ceprec(cebinop[k])<min) {
            break;
        }
        e->i += cebinops[k].len;
        i32        p = ceprec(cebinop[k]);
        ChartExpr *b = cebinary(e, p+1);
        if (!b) {
            return 0;
        }
        b->join = cebinop[k];
        if (last && p==prec) {
            last->next = b;
            last       = b;
            a->height  = b->height+1>a->height ? b->height+1 : a->height;
            if (a->height > CHART_NESTMAX) {
                cpfail(e->p, "the expression nests too deeply");
                return 0;
            }
        } else {
            a    = cenode(e, CE_CHAIN, a, b);
            last = b;
            prec = p;
        }
    }
    return a;
}

static ChartExpr *cecond(ChartExprParser *e)
{
    if (++e->depth > CHART_NESTMAX) {
        cpfail(e->p, "the expression nests too deeply");
        return 0;
    }
    ChartExpr *r = cebinary(e, 1);
    if (r && ceeat(e, "?")) {
        ChartExpr *a = cecond(e);
        ChartExpr *b = a && ceeat(e, ":") ? cecond(e) : 0;
        if (a && !b) {
            ceunexpected(e);  // kept only when the first reason
        }
        r = b ? cenode(e, CE_COND, r, a, b) : 0;
    }
    e->depth--;
    return r;
}

// An expression, in perm, or null and the reason.
static ChartExpr *chartexpr(ChartParser *p, Str s)
{
    if (s.len > CHART_EXPRMAX) {
        cpfail(p, "the expression is too long");
        return 0;
    }
    ChartExprParser e = {};
    e.p    = p;
    e.s    = s;
    e.name = chartalloc<u8>(p->scratch, 3*s.len);
    if (!e.name) {
        cpfail(p, "too much data");
        return 0;
    }
    ChartExpr *r = cecond(&e);
    ceskip(&e);
    if (r && e.i<s.len) {
        ceunexpected(&e);
    }
    return cpok(p) ? r : 0;
}

// A filter's predicate. Several comparisons on one field are all
// required; a selection's filter keeps every row. An expression is a
// string, or (leniently) {"expr": "..."}.
static ChartPred *chartpred(ChartParser *p, Json *j, i32 depth)
{
    static Str const ops[] = {
        "", "equal", "oneOf", "range", "lt", "lte", "gt", "gte", "valid",
    };
    ChartPred *q    = cpalloc<ChartPred>(p, 1);
    Json      *expr = j->type==JSON_STRING ? j : jsonget(j, "expr");
    if (!q) {
        return 0;
    } else if (depth == 16) {
        cpfail(p, "the filter nests too deeply");
        return 0;
    } else if (expr->type != JSON_MISSING) {
        if (expr->type != JSON_STRING) {
            cpfail(p, "the filter's expr isn't a string");
            return 0;
        }
        q->op   = CQ_EXPR;
        q->expr = chartexpr(p, expr->str);
        return q->expr ? q : 0;
    } else if (j->type != JSON_OBJECT) {
        cpfail(p, "the filter isn't an object");
        return 0;
    }

    Json *and_ = jsonget(j, "and");
    Json *or_  = jsonget(j, "or");
    Json *not_ = jsonget(j, "not");
    if (and_->type==JSON_ARRAY || or_->type==JSON_ARRAY) {
        Json *list = and_->type==JSON_ARRAY ? and_ : or_;
        q->op   = and_->type==JSON_ARRAY ? CQ_AND : CQ_OR;
        q->kids = cpalloc<ChartPred>(p, list->len);
        for (Json *e = list->child; e && q->kids && cpok(p); e = e->next) {
            ChartPred *k = chartpred(p, e, depth+1);
            if (k) q->kids[q->nkids++] = *k;
        }
        return cpok(p) ? q : 0;
    } else if (not_->type != JSON_MISSING) {
        ChartPred *k = chartpred(p, not_, depth+1);
        q->op    = CQ_NOT;
        q->kids  = k;
        q->nkids = 1;
        return k ? q : 0;
    } else if (jsonget(j, "param")->type!=JSON_MISSING ||
               jsonget(j, "selection")->type!=JSON_MISSING) {
        q->op = CQ_TRUE;
        return q;
    }

    Str field = jsonstr(jsonget(j, "field"));
    if (!field.data) {
        cpfail(p, "the filter has no field");
        return 0;
    }
    i32 unit = chartunitof(p, jsonget(j, "timeUnit"));
    i32 n    = 0;
    for (Json *m = j->child; m; m = m->next) {
        if (m->key=="in") {
            n++;
        } else if (chartamong(m->key, ops+1, countof(ops)-1)) {
            n++;
        } else if (!(m->key=="field" || m->key=="timeUnit")) {
            cpfail(p, "the filter's ", m->key, " isn't supported");
            return 0;
        }
    }
    if (!n) {
        cpfail(p, "the filter has no comparison");
        return 0;
    }
    ChartPred *list = cpalloc<ChartPred>(p, n);
    i32        k    = 0;
    b32        time = unit != CU_NONE;
    for (Json *m = j->child; m && list && cpok(p); m = m->next) {
        i32 op = 0;
        for (i32 i = 1; i < countof(ops); i++) {
            op = m->key==ops[i] ? i : op;
        }
        op = m->key=="in" ? CQ_ONEOF : op;
        if (!op) {
            continue;
        }
        ChartPred *c = list + k++;
        c->op       = op;
        c->timeunit = unit;
        if (op == CQ_VALID) {
            c->valid = jsonbool(m, 1);
        } else if (op==CQ_ONEOF || op==CQ_RANGE) {
            if (m->type != JSON_ARRAY || (op==CQ_RANGE && m->len!=2)) {
                cpfail(p, "the filter's ", m->key, " isn't a list");
                return 0;
            }
            c->lits = chartlits(p, m, &c->nlits);
            Json *e = m->child;
            for (i32 i = 0; i<c->nlits && e; i++, e = e->next) {
                chartunitlit(c->lits+i, e, unit);
            }
        } else {
            c->lits  = cpalloc<ChartLit>(p, 1);
            c->nlits = c->lits ? 1 : 0;
            if (c->lits) {
                c->lits[0] = chartlit(p, m);
                chartunitlit(c->lits, m, unit);
            }
        }
        for (i32 i = 0; i < c->nlits; i++) {
            time |= c->lits[i].time==c->lits[i].time && !c->lits[i].str.data;
        }
    }
    i32 f = cpfield(p, field, time ? CT_TEMPORAL : CT_NONE, 0);
    for (i32 i = 0; i < k; i++) {
        list[i].field = f;
    }
    if (!cpok(p)) {
        return 0;
    } else if (k == 1) {
        return list;
    }
    q->op    = CQ_AND;
    q->kids  = list;
    q->nkids = k;
    return q;
}

static Str const chartxforms[] = {
    "aggregate", "bin", "timeUnit", "window", "joinaggregate", "lookup",
    "density", "regression", "loess", "pivot", "flatten", "sample", "stack",
    "impute", "quantile", "extent",
};

static void chartxform(ChartParser *p, Json *t, ChartXform *x)
{
    if (t->type != JSON_OBJECT) {
        cpfail(p, "a transform isn't an object");
        return;
    }
    Json *filter = jsonget(t, "filter");
    if (filter->type != JSON_MISSING) {
        x->kind = CX_FILTER;
        x->pred = chartpred(p, filter, 0);
        return;
    }

    Json *calc = jsonget(t, "calculate");
    if (calc->type != JSON_MISSING) {
        Str as = jsonstr(jsonget(t, "as"));
        if (calc->type != JSON_STRING) {
            cpfail(p, "the calculate isn't an expression");
            return;
        } else if (!as.data || !as.len) {
            cpfail(p, "the calculate has no as");
            return;
        }
        x->kind = CX_CALC;
        x->expr = chartexpr(p, calc->str);
        // Not derived, unlike a fold's outputs: the data may hold the
        // field too, for rows and transforms before this one, and other
        // layers. Rows after it see the calculated column (cqcalc).
        x->as   = x->expr ? cpfield(p, as, CT_NONE, 0) : -1;
        return;
    }

    Json *fold = jsonget(t, "fold");
    if (fold->type == JSON_MISSING) {
        Str name = t->child ? t->child->key : Str("");
        for (Json *m = t->child; m; m = m->next) {
            if (chartamong(m->key, chartxforms, countof(chartxforms))) {
                name = m->key;
                break;
            }
        }
        cpfail(p, "the transform ", name, " isn't supported");
        return;
    }
    if (fold->type!=JSON_ARRAY || !fold->len) {
        cpfail(p, "the fold isn't a list of fields");
        return;
    }
    x->kind = CX_FOLD;
    x->fold = cpalloc<i32>(p, fold->len);
    for (Json *e = fold->child; e && x->fold && cpok(p); e = e->next) {
        Str name = jsonstr(e);
        if (!name.data) {
            cpfail(p, "the fold isn't a list of fields");
            return;
        }
        x->fold[x->nfold++] = cpfield(p, name, CT_NONE, 0);
    }
    Json *as  = jsonget(t, "as");
    Str   key = jsonstr(jsonat(as, 0));
    Str   val = jsonstr(jsonat(as, 1));
    x->askey = cpfield(p, key.data ? key : Str("key"), CT_NOMINAL, 1);
    x->asval = cpfield(p, val.data ? val : Str("value"), CT_NONE, 0);
    // Outputs aren't in the data, but for an output that names a field
    // folded, read before the fold replaces it
    for (i32 i = 0; i<2 && cpok(p); i++) {
        i32 f = i ? x->asval : x->askey;
        b32 read = 0;
        for (i32 k = 0; k < x->nfold; k++) {
            read |= x->fold[k] == f;
        }
        p->fields[f].derived |= !read;
    }
}

// Keys of unit and layer specs, those ignored (interaction, and the
// view's presentation), and those of views drawn elsewhere
static Str const chartkeys[] = {
    "$schema", "title", "description", "width", "height", "data",
    "datasets", "mark", "encoding", "layer", "transform", "name",
};
static Str const chartignored[] = {
    "params", "selection", "config", "autosize", "padding", "background",
    "usermeta", "resolve", "view", "align", "bounds", "center", "spacing",
};
static Str const chartcomposed[] = {
    "hconcat", "vconcat", "concat", "facet", "repeat", "spec", "columns",
};
static Str const chartvega[] = {
    "marks", "signals", "scales", "axes", "legends", "projections",
};

// What a layer passes to the layers inside it
struct ChartScope {
    Json *enc[CC_N];
    Json *data;        // the data in effect
    Json *xforms[8];   // transform lists, outermost first
    i32   nxforms;
};

// A unit layer, before its data is resolved
struct ChartLeaf {
    ChartLayer layer;
    Json      *data;
    b32        usesfield;
};

struct ChartLeaves {
    ChartLeaf *leaf;  // CHART_LAYERMAX, in scratch
    i32        len;
};

static void chartencoding(ChartParser *p, Json *enc, ChartScope *s)
{
    if (enc->type == JSON_MISSING) {
        return;
    } else if (enc->type != JSON_OBJECT) {
        cpfail(p, "the encoding isn't an object");
        return;
    }
    for (Json *m = enc->child; m; m = m->next) {
        i32 c = 0;
        for (; c<CC_N && !(m->key == chartchans[c]); c++) {}
        if (c < CC_N) {
            s->enc[c] = m->type==JSON_NULL ? 0 : m;  // null: not inherited
        } else if (m->key=="fill" || m->key=="stroke") {
            if (jsonget(enc, "color")->type == JSON_MISSING) {
                s->enc[CC_COLOR] = m;
            }
        } else if (m->key=="row" || m->key=="column" || m->key=="facet") {
            cpfail(p, "facets and concatenated views aren't drawn here");
            return;
        } else if (m->key != "tooltip") {
            cpfail(p, "the channel ", m->key, " isn't supported");
            return;
        }
    }
}

static void chartunit(ChartParser *p, Json *node, ChartScope *up, ChartLeaves *out, i32 depth)
{
    for (Json *m = node->child; m; m = m->next) {
        if (chartamong(m->key, chartcomposed, countof(chartcomposed))) {
            cpfail(p, "facets and concatenated views aren't drawn here");
            return;
        } else if (!depth && chartamong(m->key, chartvega, countof(chartvega))) {
            cpfail(p, "a Vega spec, not Vega-Lite");
            return;
        } else if (!chartamong(m->key, chartkeys, countof(chartkeys)) &&
                   !chartamong(m->key, chartignored, countof(chartignored))) {
            cpfail(p, "the key ", m->key, " isn't supported");
            return;
        }
    }

    ChartScope s = *up;
    chartencoding(p, jsonget(node, "encoding"), &s);
    Json *data = jsonget(node, "data");
    if (data->type!=JSON_MISSING && data->type!=JSON_NULL) {
        s.data    = data;
        s.nxforms = 0;  // its own data: a new pipeline
    }
    Json *xf = jsonget(node, "transform");
    if (xf->type != JSON_MISSING) {
        if (xf->type != JSON_ARRAY) {
            cpfail(p, "the transform isn't a list");
            return;
        } else if (s.nxforms == countof(s.xforms)) {
            cpfail(p, "too many layers");
            return;
        }
        s.xforms[s.nxforms++] = xf;
    }
    if (!cpok(p)) {
        return;
    }

    Json *layer = jsonget(node, "layer");
    if (layer->type != JSON_MISSING) {
        if (layer->type!=JSON_ARRAY || !layer->len) {
            cpfail(p, "no mark");
            return;
        }
        for (Json *e = layer->child; e && cpok(p); e = e->next) {
            if (e->type != JSON_OBJECT) {
                cpfail(p, "a layer isn't an object");
                return;
            }
            chartunit(p, e, &s, out, depth+1);
        }
        return;
    }

    Json *mark = jsonget(node, "mark");
    if (mark->type == JSON_MISSING) {
        cpfail(p, "no mark");
        return;
    } else if (out->len == CHART_LAYERMAX) {
        cpfail(p, "too many layers");
        return;
    }
    ChartLeaf  *leaf = out->leaf + out->len++;
    ChartLayer *l    = &leaf->layer;
    leaf->data   = s.data;
    p->usesfield = 0;
    chartmark(p, mark, &l->mark);
    for (i32 c = 0; c<CC_N && cpok(p); c++) {
        if (s.enc[c]) {
            i32 like = c==CC_X2 ? l->enc[CC_X].type : c==CC_Y2 ? l->enc[CC_Y].type : (i32)CT_NONE;
            chartdef(p, s.enc[c], c, like, l->enc + c);
        } else {
            l->enc[c].field     = -1;
            l->enc[c].sortchan  = -1;
            l->enc[c].sortfield = -1;
            l->enc[c].lit       = chartnull();
            l->enc[c].guide.grid = -1;
            l->enc[c].scale.zero = -1;
            l->enc[c].scale.nice = -1;
            l->enc[c].scale.dmin = chartnull();
            l->enc[c].scale.dmax = chartnull();
        }
    }

    iz n = 0;
    for (i32 i = 0; i < s.nxforms; i++) {
        n += s.xforms[i]->len;
    }
    if (n && cpok(p)) {
        l->xforms = cpalloc<ChartXform>(p, n);
        for (i32 i = 0; i<s.nxforms && l->xforms; i++) {
            for (Json *t = s.xforms[i]->child; t && cpok(p); t = t->next) {
                chartxform(p, t, l->xforms + l->nxforms++);
            }
        }
    }
    leaf->usesfield = p->usesfield;
}


// Loading data into tables

struct ChartLoader {
    Arena      *perm;
    Arena      *scratch;
    ChartField *fields;
    i32         nfields;
    ChartWhy   *why;
};

template<typename T>
static T *clalloc(ChartLoader *l, Arena *a, iz n)
{
    T *r = chartalloc<T>(a, n);
    if (!r) {
        whyset(l->why, "too much data");
    }
    return r;
}

// Counts of a column's cells, to infer its type as Vega's loader does:
// numbers, else dates (with a day at least, so years stay numbers), else
// text. Booleans and anything else are text.
struct ChartInfer {
    iz nonnull;
    iz nums;
    iz dates;
    iz bools;  // true and false, for expressions (chartcsvkind)
};

static void chartclassify(ChartInfer *n, Str text)
{
    n->nonnull++;
    if (chartnum(text).ok) {
        n->nums++;
    } else if (text=="true" || text=="false") {
        n->bools++;
    } else {
        ChartDate d = isodate(text);
        n->dates += d.ok && d.prec>=CHART_DAY;
    }
}

// The kind of a CSV column's values for expressions: CV_NUM, CJ_TIME,
// CV_BOOL or CV_STR, as the loader's inference finds its cells (an empty
// column numbers, all null).
static u8 chartcsvkind(ChartInfer *n)
{
    if (n->nums == n->nonnull) {
        return CV_NUM;
    } else if (n->dates == n->nonnull) {
        return CJ_TIME;
    } else if (n->bools == n->nonnull) {
        return CV_BOOL;
    }
    return CV_STR;
}

// The column's type: as the spec reads it when temporal or
// quantitative, else as its cells look. CT_NONE when all are null.
static i32 charttypeby(ChartField *f, ChartInfer *n)
{
    if (f->want==CT_TEMPORAL || f->want==CT_QUANT) {
        return f->want;
    } else if (!n->nonnull) {
        return CT_NONE;
    } else if (n->nums == n->nonnull) {
        return CT_QUANT;
    } else if (n->dates == n->nonnull) {
        return CT_TEMPORAL;
    }
    return CT_NOMINAL;
}

// A text cell's number: for temporal columns an ISO date, else a number
// (as epoch ms); for others the number written; else NaN.
static f64 chartcellval(Str text, i32 type)
{
    if (type == CT_TEMPORAL) {
        ChartDate d = isodate(text);
        if (d.ok) {
            return (f64)d.ms;
        }
    }
    Float f = chartnum(text);
    return f.ok ? f.val : chartnan();
}

// The text in perm, shared with an equal one before it in the column.
// The trie, in tmp, is keyed by the copies, since s may be transient.
static Str chartintern(ChartLoader *l, Arena *tmp, Map<Str> **seen, Str s)
{
    Str *slot = upsert(seen, s, 0);
    if (slot) {
        return *slot;
    }
    b32 ok = chartvalid(s);  // else fixed, and not found again: rare
    iz  n  = ok ? s.len : chartfixutf8(0, s);
    u8 *d  = clalloc<u8>(l, l->perm, n);
    if (!d) {
        return {};
    } else if (!fits(tmp, (iz)(2*sizeof(Map<Str>)))) {
        whyset(l->why, "too much data");
        return {};
    }
    if (ok) {
        copybytes(d, s.data, s.len);
    } else {
        chartfixutf8(d, s);
    }
    Str copy = {d, n};
    *upsert(seen, copy, tmp) = copy;
    return copy;
}

// A column's arrays of JavaScript values, every row undefined, the text
// shared with str when share is set.
static b32 chartjscol(Arena *a, ChartCol *c, iz nrows, b32 share)
{
    c->js    = chartalloc<u8>(a, nrows);
    c->jsnum = chartalloc<f64>(a, nrows);
    c->jsstr = share && c->str ? c->str : chartalloc<Str>(a, nrows);
    return c->js && c->jsnum && c->jsstr;
}

// Allocate a column's arrays: str only when needed.
static b32 chartcolumn(ChartLoader *l, ChartCol *c, ChartField *f, iz nrows)
{
    c->num = clalloc<f64>(l, l->perm, nrows);
    if (c->num && (f->needstr || c->type==CT_NOMINAL)) {
        c->str = clalloc<Str>(l, l->perm, nrows);
    }
    if (!l->why->set && f->exprs && !chartjscol(l->perm, c, nrows, 1)) {
        whyset(l->why, "too much data");
    }
    return !l->why->set;
}

// A row's value of a field: a member, or a path through nested objects
// (a.b, with \. for a dot in a name). A row that isn't an object is its
// own field "data", as Vega-Lite takes a list of numbers.
static Json *chartpath(Json *row, Str name)
{
    Json *missing = (Json *)&jsonmissing;
    if (row->type != JSON_OBJECT) {
        return name=="data" ? row : missing;
    }
    Json *r = jsonget(row, name);
    if (r->type!=JSON_MISSING || (find(name, ".")<0 && find(name, "\\")<0)) {
        return r;
    }
    u8 key[256];
    r = row;
    for (iz i = 0; i <= name.len;) {
        iz n = 0;
        for (; i<name.len && name[i]!='.'; i++) {
            i += name[i]=='\\' && i+1<name.len;
            if (n == countof(key)) {
                return missing;
            }
            key[n++] = name[i];
        }
        r = jsonget(r, {key, n});
        if (r->type == JSON_MISSING) {
            return r;
        }
        i++;
    }
    return r;
}

static ChartTable *chartnewtable(ChartLoader *l, iz nrows)
{
    ChartTable *t = clalloc<ChartTable>(l, l->perm, 1);
    if (t) {
        t->cols  = clalloc<ChartCol>(l, l->perm, l->nfields);
        t->ncols = l->nfields;
        t->nrows = nrows;
    }
    return l->why->set ? 0 : t;
}

// Rows from a JSON array (or one object), for the spec's fields.
static ChartTable *chartjsonrows(ChartLoader *l, Json *data)
{
    iz n = data->type==JSON_ARRAY ? data->len : 1;
    if (n > CHART_ROWMAX) {
        whyset(l->why, "too much data");
        return 0;
    }
    Json **rows  = clalloc<Json *>(l, l->scratch, n);
    Json **cells = clalloc<Json *>(l, l->scratch, n);
    ChartTable *t = chartnewtable(l, n);
    if (!t || !rows || !cells) {
        return 0;
    }
    if (data->type == JSON_ARRAY) {
        iz i = 0;
        for (Json *e = data->child; e; e = e->next) {
            rows[i++] = e;
        }
    } else {
        rows[0] = data;
    }

    for (i32 k = 0; k < l->nfields; k++) {
        ChartField *f = l->fields + k;
        ChartCol   *c = t->cols + k;
        if (f->derived) {
            continue;
        }
        ChartInfer inf = {};
        for (iz r = 0; r < n; r++) {
            Json *v = cells[r] = chartpath(rows[r], f->name);
            c->found |= v->type != JSON_MISSING;
            switch (v->type) {
            case JSON_NUMBER: inf.nonnull++; inf.nums++;    break;
            case JSON_STRING: chartclassify(&inf, v->str); break;
            case JSON_BOOL:   inf.nonnull++;                break;
            }
        }
        if (!c->found) {
            continue;
        }
        c->type = charttypeby(f, &inf);
        if (!chartcolumn(l, c, f, n)) {
            return 0;
        }
        Arena     tmp  = *l->scratch;
        Map<Str> *seen = 0;
        for (iz r = 0; r < n; r++) {
            Json *v   = cells[r];
            f64   num = chartnan();
            Str   str = {};
            u8    buf[40];  // a number's text, at most 22 bytes
            switch (v->type) {
            case JSON_NUMBER:
                num = chartf64(v, chartnan());
                if (c->str && num==num) {
                    Buf b = chartstackbuf(buf, countof(buf));
                    printjsonnum(&b, num);
                    str = finish(&b);
                }
                break;
            case JSON_STRING:
                num = chartcellval(v->str, c->type);
                str = v->str;
                break;
            case JSON_BOOL:
                str = v->boolean ? Str("true") : Str("false");
                break;
            }
            c->num[r] = num;
            if (c->str && str.data) {
                c->str[r] = chartintern(l, &tmp, &seen, str);
                if (l->why->set) {
                    return 0;
                }
            }
            if (c->js) {
                // Objects and arrays, which expressions here can't
                // use, are null
                u8  kind = CV_NULL;
                f64 jn   = 0;
                switch (v->type) {
                case JSON_MISSING: kind = CV_UNDEF; break;
                case JSON_NUMBER:  kind = CV_NUM; jn = chartf64(v, chartnan()); break;
                case JSON_BOOL:    kind = CV_BOOL; jn = v->boolean ? 1 : 0; break;
                case JSON_STRING:
                    kind = CV_STR;
                    if (c->jsstr != c->str) {
                        c->jsstr[r] = chartintern(l, &tmp, &seen, v->str);
                    }
                    break;
                }
                c->js[r]    = kind;
                c->jsnum[r] = jn;
                if (l->why->set) {
                    return 0;
                }
            }
        }
    }
    return t;
}

// A CSV (or TSV) reader: RFC 4180, as d3-dsv reads it, quotes in either
// delimiter. Cells are spans of the source, quotes stripped, with ""
// still doubled (escaped).
struct ChartCsv {
    Str src;
    iz  off;
    u8  delim;
};

struct ChartCell {
    Str text;
    b32 escaped;  // holds "" to undo
    b32 eol;      // ends its record
};

static ChartCell csvnext(ChartCsv *c)
{
    ChartCell r = {};
    Str s = c->src;
    iz  i = c->off;
    if (i<s.len && s[i]=='"') {
        iz beg = ++i;
        for (;;) {
            if (i == s.len) {
                r.text = span(s.data+beg, s.data+i);  // unterminated: the rest
                break;
            } else if (s[i]=='"' && i+1<s.len && s[i+1]=='"') {
                r.escaped = 1;
                i += 2;
            } else if (s[i] == '"') {
                r.text = span(s.data+beg, s.data+i);
                i++;
                break;
            } else {
                i++;
            }
        }
        for (; i<s.len && s[i]!=c->delim && s[i]!='\n' && s[i]!='\r'; i++) {}
    } else {
        iz beg = i;
        for (; i<s.len && s[i]!=c->delim && s[i]!='\n' && s[i]!='\r'; i++) {}
        r.text = span(s.data+beg, s.data+i);
    }
    if (i == s.len) {
        r.eol = 1;
    } else if (s[i] == c->delim) {
        i++;
    } else {
        r.eol = 1;
        i += s[i] == '\r';
        i += i<s.len && s[i]=='\n';
    }
    c->off = i;
    return r;
}

// Past blank lines to the next record. 0 at the end.
static b32 csvrecord(ChartCsv *c)
{
    for (; c->off<c->src.len && (c->src[c->off]=='\n' || c->src[c->off]=='\r'); c->off++) {}
    return c->off < c->src.len;
}

// A cell's text with "" undone, in a.
static Str csvtext(ChartLoader *l, Arena *a, ChartCell cell)
{
    if (!cell.escaped) {
        return cell.text;
    }
    u8 *d = clalloc<u8>(l, a, cell.text.len);
    if (!d) {
        return {};
    }
    iz n = 0;
    for (iz i = 0; i < cell.text.len; i++) {
        d[n++] = cell.text[i];
        i += cell.text[i] == '"';
    }
    return {d, n};
}

// Rows from CSV or TSV, for the spec's fields: a header, then records.
// Blank lines are skipped; short records' missing cells are null and
// long ones' extras dropped; an empty cell is null.
static ChartTable *chartcsv(ChartLoader *l, Str src, u8 delim)
{
    if (src.len>=3 && src[0]==0xef && src[1]==0xbb && src[2]==0xbf) {
        src = cuthead(src, 3);
    }
    for (iz i = 0; i < src.len; i++) {
        if (!src[i]) {
            u8  tmp[32];
            Buf b = chartstackbuf(tmp, countof(tmp));
            print(&b, (i64)i);
            putbyte(&b, ')');
            whyset(l->why, delim=='\t' ? Str("not TSV (a NUL byte at ") :
                   Str("not CSV (a NUL byte at "), {}, finish(&b));
            return 0;
        }
    }

    // The header: each field's column, the last of its name, by a chain
    // of the fields that read each column
    ChartCsv csv   = {src, 0, delim};
    iz       ncols = 0;
    if (csvrecord(&csv)) {
        for (ChartCell c = {}; !c.eol; ncols++) {
            c = csvnext(&csv);
        }
    }
    i32 *head  = clalloc<i32>(l, l->scratch, ncols);  // first field, +1
    i32 *chain = clalloc<i32>(l, l->scratch, l->nfields);
    if (!head || !chain) {
        return 0;
    }
    csv.off = 0;
    if (csvrecord(&csv)) {
        for (iz col = 0; col < ncols; col++) {
            Arena tmp  = *l->scratch;
            Str   name = csvtext(l, &tmp, csvnext(&csv));
            for (i32 k = 0; k < l->nfields; k++) {
                Str want = l->fields[k].name;
                b32 eq   = name == want;
                if (!eq && find(want, "\\")>=0) {
                    iz i = 0, j = 0;
                    for (; i<want.len && j<name.len; i++, j++) {
                        i += want[i]=='\\' && i+1<want.len;
                        if (want[i] != name[j]) break;
                    }
                    eq = i==want.len && j==name.len;
                }
                if (eq && !l->fields[k].derived) {
                    chain[k] = -(i32)col - 1;  // its column, for now
                }
            }
        }
    }
    if (l->why->set) {
        return 0;
    }
    for (i32 k = l->nfields-1; k >= 0; k--) {
        if (chain[k] < 0) {
            iz col = -(iz)chain[k] - 1;
            chain[k]  = head[col];
            head[col] = k + 1;
        }
    }

    // First pass: count the records and infer the columns' types
    ChartInfer *inf  = clalloc<ChartInfer>(l, l->scratch, l->nfields);
    iz          rows = 0;
    iz          body = csv.off;
    if (!inf) {
        return 0;
    }
    while (csvrecord(&csv)) {
        if (++rows > CHART_ROWMAX) {
            whyset(l->why, "too much data");
            return 0;
        }
        iz col = 0;
        for (ChartCell c = {}; !c.eol; col++) {
            c = csvnext(&csv);
            for (i32 k = col<ncols ? head[col] : 0; k; k = chain[k-1]) {
                if (!c.text.len) {
                    continue;
                } else if (c.escaped) {
                    inf[k-1].nonnull++;  // a quote: text
                } else {
                    chartclassify(inf + k - 1, c.text);
                }
            }
        }
    }
    if (!rows) {
        whyset(l->why, "no rows");
        return 0;
    }

    ChartTable *t = chartnewtable(l, rows);
    if (!t) {
        return 0;
    }
    for (iz col = 0; col < ncols; col++) {
        for (i32 k = head[col]; k; k = chain[k-1]) {
            ChartCol *c = t->cols + k - 1;
            c->found = 1;
            c->type  = charttypeby(l->fields + k - 1, inf + k - 1);
            if (!chartcolumn(l, c, l->fields + k - 1, rows)) {
                return 0;
            }
            u8 kind = chartcsvkind(inf + k - 1);
            for (iz r = 0; r < rows; r++) {
                c->num[r] = chartnan();
                if (c->js) c->js[r] = kind==CV_STR ? CV_STR : CV_NULL;
            }
        }
    }

    // Second pass: the cells
    Map<Str> **seen = clalloc<Map<Str> *>(l, l->scratch, l->nfields);
    if (!seen) {
        return 0;
    }
    Arena tmp = *l->scratch;
    csv.off = body;
    for (iz r = 0; csvrecord(&csv); r++) {
        iz col = 0;
        for (ChartCell cell = {}; !cell.eol; col++) {
            cell = csvnext(&csv);
            if (col>=ncols || !head[col] || !cell.text.len) {
                continue;
            }
            Str text = csvtext(l, &tmp, cell);
            for (i32 k = head[col]; k && text.data; k = chain[k-1]) {
                ChartCol *c = t->cols + k - 1;
                c->num[r] = chartcellval(text, c->type);
                if (c->str) {
                    c->str[r] = chartintern(l, &tmp, seen + k - 1, text);
                }
                if (c->js) {
                    u8 kind = chartcsvkind(inf + k - 1);
                    c->js[r] = kind;
                    switch (kind) {
                    case CV_NUM:  c->jsnum[r] = chartnum(text).val;     break;
                    case CJ_TIME: c->jsnum[r] = (f64)isodate(text).ms;  break;
                    case CV_BOOL: c->jsnum[r] = text == "true";         break;
                    case CV_STR:
                        if (c->jsstr != c->str) {
                            c->jsstr[r] = chartintern(l, &tmp, seen + k - 1, text);
                        }
                    }
                }
            }
            if (l->why->set) {
                return 0;
            }
        }
    }
    return t;
}

// Parse JSON data in scratch, with its reason on failure.
static Json *chartjsondoc(ChartLoader *l, Str bytes)
{
    if (bytes.len > CHART_JSONMAX) {
        whyset(l->why, "too much data");
        return 0;
    }
    JsonDoc d = jsonparse(l->scratch, bytes);
    if (!d.ok) {
        if (d.err == "out of memory") {
            whyset(l->why, "too much data");
            return 0;
        }
        u8  tmp[32];
        Buf b = chartstackbuf(tmp, countof(tmp));
        print(&b, " at ");
        print(&b, (i64)d.off);
        putbyte(&b, ')');
        whyset(l->why, "not JSON (", d.err, finish(&b));
        return 0;
    }
    return d.root;
}

// Within JSON data, the list format.property names (a.b for nested).
static ChartTable *chartjsondata(ChartLoader *l, Json *root, Str property)
{
    Json *data = property.len ? chartpath(root, property) : root;
    if (data->type!=JSON_ARRAY && data->type!=JSON_OBJECT) {
        whyset(l->why, "no rows");
        return 0;
    }
    return chartjsonrows(l, data);
}

static ChartTable *chartbytes(ChartLoader *l, Str bytes, i32 format, Str property)
{
    if (format==CF_CSV || format==CF_TSV) {
        if (bytes.len > CHART_CSVMAX) {
            whyset(l->why, "too much data");
            return 0;
        }
        return chartcsv(l, bytes, format==CF_TSV ? '\t' : ',');
    }
    Json *root = chartjsondoc(l, bytes);
    return root ? chartjsondata(l, root, property) : 0;
}


// The spec's data

static b32 chartweb(Str url)
{
    if (startswith(url, "//")) {
        return 1;
    }
    iz i = 0;
    for (; i<url.len && (alnum(url[i]) || url[i]=='+' || url[i]=='-' || url[i]=='.'); i++) {}
    if (i<2 || i==url.len || url[i]!=':' || !letter(url[0])) {
        return 0;  // no scheme, or a drive letter
    }
    return !equalfold(takehead(url, i), "file");
}

// A data object's format: its type (CF_*, or -1 when not given) and
// property; parse marks the fields it names.
static i32 chartformat(ChartParser *p, Json *fmt, Str *property)
{
    if (fmt->type == JSON_MISSING) {
        return -1;
    } else if (fmt->type != JSON_OBJECT) {
        cpfail(p, "the data format isn't an object");
        return -1;
    }
    for (Json *m = fmt->child; m; m = m->next) {
        if (!(m->key=="type" || m->key=="property" || m->key=="parse")) {
            cpfail(p, "the data format's ", m->key, " isn't supported");
            return -1;
        }
    }
    *property = jsonstr(jsonget(fmt, "property"));
    for (Json *m = jsonget(fmt, "parse")->child; m; m = m->next) {
        Str how = jsonstr(m);
        i32 k   = 0;
        for (; k<p->nfields && !(p->fields[k].name == m->key); k++) {}
        if (k == p->nfields) {
            continue;  // a field no channel reads
        } else if (how == "number") {
            p->fields[k].want = p->fields[k].want==CT_TEMPORAL ? CT_TEMPORAL : CT_QUANT;
        } else if (startswith(how, "date") || startswith(how, "utc")) {
            p->fields[k].want = CT_TEMPORAL;
        }
    }
    Json *type = jsonget(fmt, "type");
    Str   name = jsonstr(type);
    if (type->type == JSON_MISSING) {
        return -1;
    } else if (name == "csv") {
        return CF_CSV;
    } else if (name == "tsv") {
        return CF_TSV;
    } else if (name == "json") {
        return CF_JSON;
    }
    cpfail(p, "the data format ", name, " isn't supported");
    return -1;
}

// The values a data object holds: its own, or the dataset it names.
static Json *chartvalues(ChartParser *p, Json *data, Json *datasets)
{
    static Str const keys[] = {"values", "url", "name", "format"};
    static Str const gens[] = {"sequence", "graticule", "sphere"};
    if (data->type != JSON_OBJECT) {
        cpfail(p, "the data isn't an object");
        return 0;
    }
    for (Json *m = data->child; m; m = m->next) {
        if (chartamong(m->key, gens, countof(gens))) {
            cpfail(p, "the data generator ", m->key, " isn't supported");
            return 0;
        } else if (!chartamong(m->key, keys, countof(keys))) {
            cpfail(p, "the data's ", m->key, " isn't supported");
            return 0;
        }
    }
    Json *values = jsonget(data, "values");
    if (values->type != JSON_MISSING) {
        return values;
    }
    Str name = jsonstr(jsonget(data, "name"));
    if (name.data) {
        Json *set = jsonget(datasets, name);
        if (set->type == JSON_MISSING) {
            cpfail(p, "the dataset ", name, " isn't defined");
            return 0;
        }
        return set;
    }
    return 0;
}

// An inline table from a data object's values: a list, a string of CSV,
// TSV or JSON (by format, else by its first character), or an object.
static ChartTable *cpvalues(ChartParser *p, Json *values, i32 format, Str property)
{
    ChartLoader l = {p->perm, p->scratch, p->fields, p->nfields, &p->why};
    if (values->type == JSON_STRING) {
        Str s = values->str;
        if (format < 0) {
            Str t = trimleft(s);
            format = t.len && (t[0]=='[' || t[0]=='{') ? CF_JSON : CF_CSV;
        }
        return chartbytes(&l, s, format, property);
    } else if (values->type!=JSON_ARRAY && values->type!=JSON_OBJECT) {
        cpfail(p, "the data values aren't a list");
        return 0;
    }
    return chartjsondata(&l, values, property);
}

static b32 cpsameurl(ChartUrl *a, ChartUrl *b)
{
    return a->url==b->url && a->format==b->format && a->property==b->property;
}

// Each layer's data: its inline table, shared by layers reading the
// same values, or the data file's (one for the whole spec).
static void chartdata(ChartParser *p, Json *root, ChartLeaves *leaves, ChartSpec *spec)
{
    Json *datasets = jsonget(root, "datasets");
    i32   format[CHART_LAYERMAX];
    Str   property[CHART_LAYERMAX];
    Json *values[CHART_LAYERMAX];
    for (i32 i = 0; i<leaves->len && cpok(p); i++) {
        ChartLeaf *leaf = leaves->leaf + i;
        Json      *data = leaf->data;
        property[i] = {};
        values[i]   = 0;
        format[i]   = -1;
        if (!data || data->type==JSON_MISSING || data->type==JSON_NULL) {
            continue;
        }
        values[i] = chartvalues(p, data, datasets);
        format[i] = chartformat(p, jsonget(data, "format"), property+i);
    }

    ChartTable *none = 0;  // a row for layers of data's constants alone
    for (i32 i = 0; i<leaves->len && cpok(p); i++) {
        ChartLeaf  *leaf = leaves->leaf + i;
        ChartLayer *l    = &leaf->layer;
        Json       *data = leaf->data;
        if (values[i]) {
            for (i32 j = 0; j<i && !l->values; j++) {
                b32 same = values[j]==values[i] && format[j]==format[i] &&
                           property[j]==property[i];
                l->values = same ? leaves->leaf[j].layer.values : 0;
            }
            if (!l->values) {
                l->values = cpvalues(p, values[i], format[i], property[i]);
            }
            continue;
        }

        Str url = data ? jsonstr(jsonget(data, "url")) : Str{};
        if (!url.data) {
            if (leaf->usesfield) {
                cpfail(p, "no data");
                return;
            }
            if (!none) {
                ChartLoader ld = {p->perm, p->scratch, p->fields, p->nfields, &p->why};
                none = chartnewtable(&ld, 1);
            }
            l->values = none;
            continue;
        } else if (chartweb(url)) {
            cpfail(p, "data from the web isn't loaded");
            return;
        }
        ChartUrl u = {};
        u.url      = url;
        u.property = property[i];
        u.format   = format[i];
        if (u.format < 0) {
            Str path = cut(cut(url, '?').head, '#').head;
            u.format = endswith(path, ".tsv") || endswith(path, ".TSV") ? CF_TSV :
                       endswith(path, ".json") || endswith(path, ".JSON") ? CF_JSON :
                       CF_CSV;
        }
        if (!spec->url.url.data) {
            spec->url = u;
        } else if (!cpsameurl(&spec->url, &u)) {
            cpfail(p, "layers with different data files aren't drawn here");
            return;
        }
    }
    spec->url.url      = cpclone(p, spec->url.url);
    spec->url.property = cpclone(p, spec->url.property);
}

// The fields a fold reads are read as its value field is.
static void chartfolds(ChartParser *p, ChartLeaves *leaves)
{
    for (i32 i = 0; i < leaves->len; i++) {
        ChartLayer *l = &leaves->leaf[i].layer;
        for (i32 x = 0; x < l->nxforms; x++) {
            ChartXform *t = l->xforms + x;
            if (t->kind != CX_FOLD) {
                continue;
            }
            ChartField *v = p->fields + t->asval;
            for (i32 k = 0; k < t->nfold; k++) {
                ChartField *f = p->fields + t->fold[k];
                if (chartwantrank(v->want) > chartwantrank(f->want)) {
                    f->want = v->want;
                }
                f->needstr |= v->needstr;
                f->exprs   |= v->exprs;
            }
        }
    }
}

// width or height: a number, "container", or {"step": n}.
static void chartsize(ChartParser *p, Json *j, Str name, f64 *px, b32 *container, f64 *step)
{
    if (j->type == JSON_MISSING) {
        return;
    } else if (jsonstr(j) == "container") {
        *container = 1;
        return;
    } else if (j->type == JSON_OBJECT) {
        *step = chartf64(jsonget(j, "step"), 0);
        if (*step>0 && *step<=1000) {
            return;
        }
    } else {
        *px = chartf64(j, 0);
        if (*px>0 && *px<=10000) {
            return;
        }
    }
    *px   = 0;
    *step = 0;
    cpfail(p, "the ", name, " isn't a size");
}

static void charttop(ChartParser *p, Json *root, ChartSpec *s)
{
    Json *title = jsonget(root, "title");
    if (title->type == JSON_OBJECT) {
        s->title    = cplines(p, jsonget(title, "text"));
        s->subtitle = cplines(p, jsonget(title, "subtitle"));
    } else {
        s->title = cplines(p, title);
    }
    s->description = cpclone(p, jsonstr(jsonget(root, "description")));
    s->hues = jsonbool(jsonget(jsonget(root, "usermeta"), "hues"), 0);
    chartsize(p, jsonget(root, "width"), "width", &s->width, &s->wcontainer, &s->wstep);
    chartsize(p, jsonget(root, "height"), "height", &s->height, &s->hcontainer, &s->hstep);
}

// What a fenced block's info string names, if it is drawn here
enum : i32 {
    CHL_NONE,
    CHL_VEGALITE,  // vega-lite, vegalite
    CHL_VEGA,      // vega: a chart only if its $schema names Vega-Lite
    CHL_MERMAID,   // mermaid: a diagram (diagram.cpp)
};

// The CHL_* of a fenced block's info string, by its first word, in any
// case.
static i32 chartlang(Str lang)
{
    lang = trimleft(lang);
    iz i = 0;
    for (; i<lang.len && !whitespace(lang[i]); i++) {}
    Str word = takehead(lang, i);
    if (equalfold(word, "vega-lite") || equalfold(word, "vegalite")) {
        return CHL_VEGALITE;
    } else if (equalfold(word, "vega")) {
        return CHL_VEGA;
    } else if (equalfold(word, "mermaid")) {
        return CHL_MERMAID;
    }
    return CHL_NONE;
}

static b32 chartfold(Str s, Str needle)  // a case-insensitive find
{
    for (iz i = 0; i+needle.len <= s.len; i++) {
        if (equalfold(span(s.data+i, s.data+i+needle.len), needle)) {
            return 1;
        }
    }
    return 0;
}

// The spec, parsed, its strings cloned into perm, its inline data
// (values, or datasets with name) loaded. Null with *why (in perm) when
// it is not drawn here, perm then as it was but for the reason. lang is
// chartlang's answer. At most CHART_SPECMAX of src; scratch holds the
// JSON tree.
static ChartSpec *chartparse(Arena *perm, Arena scratch, Str src, i32 lang, Str *why)
{
    ChartParser p    = {};
    byte       *save = perm->beg;
    p.perm    = perm;
    p.scratch = &scratch;

    ChartSpec *spec = 0;
    if (src.len > CHART_SPECMAX) {
        cpfail(&p, "too much data");
    }
    JsonDoc doc = {};
    if (cpok(&p)) {
        doc = jsonparse(&scratch, src);
        if (doc.ok) {
            // ok
        } else if (doc.err == "out of memory") {
            cpfail(&p, "too much data");
        } else {
            u8  tmp[32];
            Buf b = chartstackbuf(tmp, countof(tmp));
            print(&b, " at ");
            print(&b, (i64)doc.off);
            putbyte(&b, ')');
            cpfail(&p, "not JSON (", doc.err, finish(&b));
        }
    }

    Json *root = doc.root;
    if (cpok(&p) && root->type!=JSON_OBJECT) {
        cpfail(&p, "not a Vega-Lite spec");
    }
    if (cpok(&p)) {
        Str  schema = jsonstr(jsonget(root, "$schema"));
        b32  lite   = chartfold(schema, "vega-lite");
        b32  vega   = !lite && chartfold(schema, "vega");
        if ((lang==CHL_VEGA && !lite) || vega || jsonget(root, "data")->type==JSON_ARRAY) {
            cpfail(&p, "a Vega spec, not Vega-Lite");
        }
    }

    ChartLeaves leaves = {};
    if (cpok(&p)) {
        p.fields   = chartalloc<ChartField>(&scratch, CHART_FIELDMAX);
        leaves.leaf = chartalloc<ChartLeaf>(&scratch, CHART_LAYERMAX);
        if (!p.fields || !leaves.leaf) {
            cpfail(&p, "too much data");
        }
    }
    if (cpok(&p)) {
        ChartScope top = {};
        top.data = (Json *)&jsonmissing;
        chartunit(&p, root, &top, &leaves, 0);
    }
    if (cpok(&p)) {
        chartfolds(&p, &leaves);
        spec = cpalloc<ChartSpec>(&p, 1);
    }
    if (spec) {
        charttop(&p, root, spec);
        chartdata(&p, root, &leaves, spec);
    }
    if (cpok(&p)) {
        spec->layers  = cpalloc<ChartLayer>(&p, leaves.len);
        spec->fields  = cpalloc<ChartField>(&p, p.nfields);
        spec->nfields = p.nfields;
    }
    if (cpok(&p)) {
        for (i32 i = 0; i < leaves.len; i++) {
            spec->layers[spec->nlayers++] = leaves.leaf[i].layer;
        }
        for (i32 i = 0; i < p.nfields; i++) {
            spec->fields[i] = p.fields[i];
        }
        return spec;
    }

    perm->beg = save;
    *why = whystr(perm, &p.why);
    return 0;
}

// The file the spec's data comes from, or a null url when inline. url as
// written (a relative or absolute path, or file: URL; the caller applies
// the path rules). format: format.type, else the extension, else CSV.
static ChartUrl charturl(ChartSpec *s)
{
    return s->url;
}

// A data file's bytes into rows, for the fields the spec uses, into perm.
// Pure: runs on a pool thread. Null with *why, perm then as it was but
// for the reason: "too much data" (past CHART_CSVMAX of CSV or TSV,
// CHART_JSONMAX of JSON, or CHART_ROWMAX rows, or past what the arenas
// hold), "not CSV (a NUL byte at 12)", "not JSON (...)", "no rows".
static ChartTable *chartload(Arena *perm, Arena scratch, ChartSpec *s, Str bytes, Str *why)
{
    ChartWhy    w    = {};
    byte       *save = perm->beg;
    ChartLoader l    = {perm, &scratch, s->fields, s->nfields, &w};
    ChartTable *t    = chartbytes(&l, bytes, s->url.format, s->url.property);
    if (t && !t->nrows) {
        whyset(&w, "no rows");
    }
    if (w.set) {
        perm->beg = save;
        *why = whystr(perm, &w);
        return 0;
    }
    return t;
}


// Preparing: transforms, aggregation, scales' domains, stacks
//
// Each layer's rows (its table, filtered and folded) become its marks
// (ChartMk): a row each, or a group each when a channel aggregates. The
// shared scales (x, y, color, offsets) take their domains from every
// layer's marks: discrete ones a list of labels in their sort order, and
// continuous ones an extent, made nice at the scene, when the size is
// known. A prepared chart refers to its spec and its tables, which must
// outlive it.

enum : i32 { CSC_X, CSC_Y, CSC_COLOR, CSC_XOFF, CSC_YOFF, CSC_N };  // shared scales
enum : i32 {
    CSK_NONE,
    CSK_LINEAR,
    CSK_LOG,
    CSK_TIME,
    CSK_BAND,     // discrete x or y with bars: a band per value
    CSK_POINT,    // discrete x or y: a point per value
    CSK_CATS,     // discrete color: series colors
    CSK_RAMP,     // continuous color
};

// One mark's values. Discrete channels also have their value's index in
// the scale's domain (cat), and a mark whose value the domain lacks isn't
// drawn.
struct ChartMk {
    f64 v[CC_N];    // numbers: quantities, times (ms), bins' starts, aggregates; NaN null
    Str s[CC_N];    // the data's text, or null data
    i32 cat[CC_N];  // index into the channel's discrete domain, else -1
    f64 lo, hi;     // stacked: the extent along the measure
    i32 series;     // lines and areas: which one
};

struct ChartPL {
    ChartLayer *layer;
    i32         type[CC_N];  // settled: CT_*
    ChartMk    *mk;
    iz          n;
    i32         measure;     // CC_X or CC_Y: the axis bars and areas extend along
    i32         stack;       // CK_ZERO, CK_NORMALIZE, or CK_NONE
    i32         nseries;
    b32         span[2];     // x, y: v[CC_X2], v[CC_Y2] end a bin or a time unit
    b32         polar;       // arcs, and text placed by theta: lo and hi
                             // are the mark's share of the circle, 0 to 1
};

enum : i32 {  // intervals of time
    CTI_MS, CTI_SECOND, CTI_MINUTE, CTI_HOUR, CTI_DAY, CTI_MONTH, CTI_YEAR,
};

struct ChartSc {
    i32       kind;    // CSK_*
    i32       type;    // CT_*
    f64       lo, hi;  // continuous: the domain, before nice
    b32       kept[2]; // its ends that padding leaves where they are
    b32       nice;
    Str      *cats;    // discrete: the domain, in order
    f64      *catnum;  // its values as numbers, NaN for text
    i32       ncats;
    ChartDef *def;     // whose title, axis or legend, and format it shows
    i32       unit;    // the time unit, CU_*
    i32      *marks;   // discrete colors: the mark that each is of, for a legend
    b32       percent; // normalized: shares, labeled as percentages
    b32       tight;   // a band for rects alone: bands that touch
    f64       binstep; // binned: the bins' step, where ticks go
    i32       whole;   // CTI_YEAR if all of a time scale's values are the
                       //   first of one, or CTI_MONTH, CTI_DAY, else CTI_MS
};

struct ChartPrep {
    ChartSpec *spec;
    ChartPL   *layers;
    i32        nlayers;
    ChartSc    sc[CSC_N];
    iz         nmarks;
};

static i32 chartscof(i32 chan)
{
    switch (chan) {
    case CC_X: case CC_X2: return CSC_X;
    case CC_Y: case CC_Y2: return CSC_Y;
    case CC_COLOR:         return CSC_COLOR;
    case CC_XOFFSET:       return CSC_XOFF;
    case CC_YOFFSET:       return CSC_YOFF;
    }
    return -1;
}

static b32 chartdiscrete(i32 type)
{
    return type==CT_NOMINAL || type==CT_ORDINAL;
}

static b32 chartisnan(f64 v)
{
    return v != v;
}

// The rows a layer reads: its table's, or those of idx
struct ChartRows {
    ChartTable *t;
    iz         *idx;  // null: 0 to n-1
    iz          n;
};

static iz chartrowat(ChartRows *r, iz i)
{
    return r->idx ? r->idx[i] : i;
}

struct ChartBin {
    f64 start;
    f64 step;
    i64 n;
};

struct ChartPrepper {
    Arena     *perm;
    Arena     *scratch;
    ChartSpec *spec;
    ChartWhy  *why;
};

template<typename T>
static T *cqalloc(ChartPrepper *q, Arena *a, iz n)
{
    T *r = chartalloc<T>(a, n);
    if (!r) {
        whyset(q->why, "too much data");
    }
    return r;
}

static b32 cqok(ChartPrepper *q)
{
    return !q->why->set;
}


// Filters, folds and calculations

// Expressions evaluated as JavaScript would, a field's value as Vega's
// datum holds it (chartjsval): undefined when missing from its row or
// the data. Total: no input traps.

struct ChartEval {
    ChartTable *t;
    iz          row;
    Arena      *a;    // text made
    ChartWhy   *why;
};

static ChartVal chartvnum(f64 v)
{
    ChartVal r = {};
    r.type = CV_NUM;
    r.num  = v;
    return r;
}

static ChartVal chartvbool(b32 v)
{
    ChartVal r = {};
    r.type = CV_BOOL;
    r.num  = v ? 1 : 0;
    return r;
}

static ChartVal chartvstr(Str s)
{
    ChartVal r = {};
    r.type = CV_STR;
    r.str  = s;
    return r;
}

static ChartVal chartvnull()
{
    ChartVal r = {};
    r.type = CV_NULL;
    return r;
}

// The length of JavaScript's white space or line terminator at s[i]:
// ASCII's, then U+00A0, U+1680, U+2000 to U+200A, U+2028, U+2029,
// U+202F, U+205F, U+3000 and U+FEFF. 0 for none.
static iz chartjsspace(Str s, iz i)
{
    iz n = s.len - i;
    u8 a = n>0 ? s[i]   : 0;
    u8 b = n>1 ? s[i+1] : 0;
    u8 c = n>2 ? s[i+2] : 0;
    if (chartin(" \t\n\r\v\f", a)) {
        return 1;
    } else if (a==0xc2 && b==0xa0) {
        return 2;
    } else if ((a==0xe1 && b==0x9a && c==0x80) ||
               (a==0xe2 && b==0x80 && (c<=0x8a || c==0xa8 || c==0xa9 || c==0xaf) && c>=0x80) ||
               (a==0xe2 && b==0x81 && c==0x9f) ||
               (a==0xe3 && b==0x80 && c==0x80) ||
               (a==0xef && b==0xbb && c==0xbf)) {
        return 3;
    }
    return 0;
}

static Str chartjstrim(Str s)
{
    for (iz n; (n = chartjsspace(s, 0));) {
        s = cuthead(s, n);
    }
    for (b32 more = 1; more;) {
        more = 0;
        for (iz n = 1; n<=3 && n<=s.len && !more; n++) {
            if (chartjsspace(s, s.len-n) == n) {
                s    = takehead(s, s.len-n);
                more = 1;
            }
        }
    }
    return s;
}

// Text as JavaScript's Number reads it: blanks around it, blank is 0,
// leading zeros decimal, 0x, 0o and 0b integers without a sign, an
// overflow infinite, junk NaN. Past 2^53 a prefixed integer's last
// digits may round differently than JavaScript's.
static f64 chartjsnum(Str s)
{
    s = chartjstrim(s);
    if (!s.len) {
        return 0;
    }
    u8  p    = s.len>2 && s[0]=='0' ? s[1] | 0x20 : 0;
    i32 base = p=='x' ? 16 : p=='o' ? 8 : p=='b' ? 2 : 0;
    if (base) {
        f64 v = 0;
        for (iz i = 2; i < s.len; i++) {
            i32 d = charthex(s[i]);
            if (d<0 || d>=base) {
                return chartnan();
            }
            v = v*base + d;
        }
        return v;
    }
    b32 neg = s[0] == '-';
    Str t   = s[0]=='-' || s[0]=='+' ? cuthead(s, 1) : s;
    if (t == "Infinity") {
        return neg ? -__builtin_inf() : __builtin_inf();
    }
    Float f = chartdecimal(s, 1);
    return f.ok ? f.val : chartnan();
}

static f64 charttonum(ChartVal v)
{
    switch (v.type) {
    case CV_NULL: return 0;
    case CV_NUM:
    case CV_BOOL: return v.num;
    case CV_STR:  return chartjsnum(v.str);
    }
    return chartnan();
}

static b32 charttruthy(ChartVal v)
{
    switch (v.type) {
    case CV_NUM:
    case CV_BOOL: return v.num==v.num && v.num!=0;
    case CV_STR:  return v.str.len > 0;
    }
    return 0;
}

static Str chartjoin(ChartEval *ev, Str a, Str b)
{
    u8 *d = chartalloc<u8>(ev->a, a.len + b.len);
    if (!d) {
        whyset(ev->why, "too much data");
        return "";
    }
    copybytes(d, a.data, a.len);
    copybytes(d+a.len, b.data, b.len);
    return {d, a.len + b.len};
}

// A finite number as JavaScript's Number::toString writes it: the
// fewest digits that read back as v (the nearest, then the even one, on
// a tie), plain from 1e-6 up to 1e21, else with an exponent (1e+21).
// Burger and Dybvig's free-format algorithm, in exact arithmetic.
static void printjsnum(Buf *b, f64 v)
{
    if (v == 0) {
        putbyte(b, '0');  // including negative zero
        return;
    } else if (v < 0) {
        putbyte(b, '-');
        v = -v;
    }
    if (v<9007199254740992.0 && (f64)(u64)v==v) {
        print(b, (i64)v);  // an integer, all its digits needed
        return;
    }

    // v = f*2^e; r/s is v, mp/s and mm/s the half gaps to its neighbors
    u64 bits;
    __builtin_memcpy(&bits, &v, 8);
    i32 be    = (i32)(bits>>52 & 0x7ff);
    u64 f     = bits & (((u64)1<<52) - 1);
    i32 e     = be ? be-1075 : -1074;
    f        |= be ? (u64)1<<52 : 0;
    b32 even  = !(f & 1);  // a tie reads back as v: the bounds count
    b32 lower = be>1 && f==(u64)1<<52;  // the gap below is half as wide
    ChartBig r  = cbnum(f);
    ChartBig s  = cbnum(1);
    ChartBig mp = cbnum(1);
    ChartBig mm = cbnum(1);
    if (e >= 0) {
        cbshl(&r, e + 1 + lower);
        cbshl(&s, 1 + lower);
        cbshl(&mp, e + lower);
        cbshl(&mm, e);
    } else {
        cbshl(&r, 1 + lower);
        cbshl(&s, 1 + lower - e);
        cbshl(&mp, lower);
    }

    // k: the decimal point's place, v < 10^k, estimated then corrected
    i32 e2 = be ? be-1023 : -1074+63-__builtin_clzll(bits);
    i32 k  = ((e2*78913) >> 18) + 1;
    if (k >= 0) {
        cbpow10(&s, k);
    } else {
        cbpow10(&r, -k);
        cbpow10(&mp, -k);
        cbpow10(&mm, -k);
    }
    for (;;) {
        ChartBig hi = cbadd(&r, &mp);
        i32      c  = cbcmp(&hi, &s);
        if (c>0 || (c==0 && even)) {
            cbmul(&s, 10);
            k++;
            continue;
        }
        cbmul(&hi, 10);
        c = cbcmp(&hi, &s);
        if (c<0 || (c==0 && !even)) {
            cbmul(&r, 10);
            cbmul(&mp, 10);
            cbmul(&mm, 10);
            k--;
            continue;
        }
        break;
    }

    u8  digits[17];
    i32 n = 0;
    for (;;) {
        cbmul(&r, 10);
        cbmul(&mp, 10);
        cbmul(&mm, 10);
        i32 d = 0;
        for (; cbcmp(&r, &s) >= 0; d++) {
            cbsub(&r, &s);
        }
        ChartBig hi  = cbadd(&r, &mp);
        i32      clo = cbcmp(&r, &mm);
        i32      chi = cbcmp(&hi, &s);
        b32      low = clo<0 || (clo==0 && even);
        b32      up  = chi>0 || (chi==0 && even);
        if (low && up) {
            ChartBig r2 = cbadd(&r, &r);
            i32      c  = cbcmp(&r2, &s);
            d += c>0 || (c==0 && (d&1));
        } else if (up) {
            d++;
        }
        assert(d<10 && n<countof(digits));
        digits[n++] = (u8)('0' + d);
        if (low || up) {
            break;
        }
    }

    Str ds = {digits, n};
    if (n<=k && k<=21) {
        print(b, ds);
        for (i32 i = n; i < k; i++) {
            putbyte(b, '0');
        }
    } else if (k>0 && k<=21) {
        print(b, takehead(ds, k));
        putbyte(b, '.');
        print(b, cuthead(ds, k));
    } else if (k>-6 && k<=0) {
        print(b, "0.");
        for (i32 i = k; i < 0; i++) {
            putbyte(b, '0');
        }
        print(b, ds);
    } else {
        putbyte(b, digits[0]);
        if (n > 1) {
            putbyte(b, '.');
            print(b, cuthead(ds, 1));
        }
        print(b, k-1<0 ? Str("e-") : Str("e+"));
        print(b, (i64)(k-1<0 ? 1-k : k-1));
    }
}

// v as JavaScript's String makes it.
static Str charttostr(ChartEval *ev, ChartVal v)
{
    switch (v.type) {
    case CV_UNDEF: return "undefined";
    case CV_NULL:  return "null";
    case CV_BOOL:  return v.num!=0 ? Str("true") : Str("false");
    case CV_STR:   return v.str;
    }
    if (v.num != v.num) {
        return "NaN";
    } else if (!chartfinite(v.num)) {
        return v.num>0 ? Str("Infinity") : Str("-Infinity");
    }
    u8  tmp[32];
    Buf b = chartstackbuf(tmp, countof(tmp));  // printjsnum: <= 25 bytes
    printjsnum(&b, v.num);
    Str s = finish(&b);
    u8 *d = chartalloc<u8>(ev->a, s.len);
    if (!d) {
        whyset(ev->why, "too much data");
        return "";
    }
    copybytes(d, s.data, s.len);
    return {d, s.len};
}

static ChartVal chartfieldval(ChartEval *ev, i32 f)
{
    if (f<0 || f>=ev->t->ncols) {
        return {};
    }
    return chartjsval(ev->t->cols + f, ev->row);
}

static b32 charteqstrict(ChartVal a, ChartVal b)
{
    if (a.type != b.type) {
        return 0;
    }
    switch (a.type) {
    case CV_NUM:
    case CV_BOOL: return a.num == b.num;
    case CV_STR:  return a.str == b.str;
    }
    return 1;  // undefined, null
}

// ==: null and undefined equal each other alone, else numbers compare
static b32 charteqloose(ChartVal a, ChartVal b)
{
    if (a.type == b.type) {
        return charteqstrict(a, b);
    }
    b32 an = a.type <= CV_NULL;
    b32 bn = b.type <= CV_NULL;
    if (an || bn) {
        return an && bn;
    }
    return charttonum(a) == charttonum(b);
}

static i32 chartstrcmp(Str a, Str b)  // by bytes, so by code points
{
    iz n = a.len<b.len ? a.len : b.len;
    for (iz i = 0; i < n; i++) {
        if (a[i] != b[i]) return a[i]<b[i] ? -1 : 1;
    }
    return a.len<b.len ? -1 : a.len>b.len;
}

// a % b as JavaScript's: exact, with a's sign. Long division by b
// doubled, each subtraction exact.
static f64 chartfmod(f64 a, f64 b)
{
    if (!chartfinite(a) || b!=b || b==0) {
        return chartnan();
    } else if (!chartfinite(b) || a==0) {
        return a;
    }
    f64 x = a<0 ? -a : a;
    f64 y = b<0 ? -b : b;
    if (x < y) {
        return a;
    }
    f64 t = y;
    for (; t*2 <= x; t *= 2) {}
    for (;;) {
        if (x >= t) x -= t;
        if (t == y) break;
        t /= 2;
    }
    return a<0 ? -x : x;
}

static f64 chartround(f64 v)  // Math.round: halves up
{
    f64 f = chartfloor(v);
    return v-f >= 0.5 ? f+1 : f;
}

// A part of v's time, as new Date(v) takes it (epoch ms, ISO text), on
// the wall clock as UTC. NaN for an invalid date.
static f64 charttimepart(i32 fn, ChartVal v)
{
    f64 t = chartnan();
    switch (v.type) {
    case CV_NULL: t = 0;     break;
    case CV_NUM:
    case CV_BOOL: t = v.num; break;
    case CV_STR: {
        ChartDate d = isodate(v.str);
        t = d.ok ? (f64)d.ms : t;
    } break;
    }
    if (!(t>-8.64e15 && t<8.64e15)) {
        return chartnan();
    }
    i64   ms = (i64)t;  // toward zero
    Civil c  = civil(ms);
    switch (fn) {
    case CEF_YEAR:    return (f64)c.year;
    case CEF_MONTH:   return (f64)(c.month - 1);
    case CEF_DATE:    return (f64)c.day;
    case CEF_DAY:     return (f64)chartweekday(chartfloordiv(ms, 86400000));
    case CEF_HOURS:   return (f64)c.hour;
    case CEF_MINUTES: return (f64)c.min;
    }
    return (f64)c.sec;
}

static ChartVal chartevalx(ChartEval *ev, ChartExpr *e);

// A function, as Vega's: missing arguments are undefined, extra ones
// ignored.
static ChartVal chartcall(ChartEval *ev, ChartExpr *e)
{
    ChartVal a     = e->kid ? chartevalx(ev, e->kid) : ChartVal{};
    f64      x     = charttonum(a);
    b32      blank = a.type<=CV_NULL || (a.type==CV_STR && !a.str.len);
    switch (e->fn) {
    case CEF_ISVALID:   return chartvbool(a.type>CV_NULL && !(a.type==CV_NUM && x!=x));
    case CEF_ISNUMBER:  return chartvbool(a.type == CV_NUM);
    case CEF_ISSTRING:  return chartvbool(a.type == CV_STR);
    case CEF_ISBOOLEAN: return chartvbool(a.type == CV_BOOL);
    case CEF_TONUMBER:  return blank ? chartvnull() : chartvnum(x);
    case CEF_TOSTRING:  return blank ? chartvnull() : chartvstr(charttostr(ev, a));
    case CEF_TOBOOLEAN:
        if (blank) {
            return chartvnull();
        } else if (a.type==CV_STR && (a.str=="false" || a.str=="0")) {
            return chartvbool(0);
        }
        return chartvbool(charttruthy(a));
    case CEF_ABS:   return chartvnum(x<0 ? -x : x);
    case CEF_ROUND: return chartvnum(chartround(x));
    case CEF_FLOOR: return chartvnum(chartfloor(x));
    case CEF_CEIL:  return chartvnum(chartceil(x));
    case CEF_SQRT:  return chartvnum(x>=0 ? __builtin_sqrt(x) : chartnan());
    case CEF_MIN:
    case CEF_MAX: {
        b32 min = e->fn == CEF_MIN;
        f64 r   = min ? __builtin_inf() : -__builtin_inf();
        for (ChartExpr *k = e->kid; k; k = k->next) {
            f64 v = k==e->kid ? x : charttonum(chartevalx(ev, k));
            if (v != v) {
                r = v;
            } else if (r==r && (min ? v<r : v>r)) {
                r = v;
            }
        }
        return chartvnum(r);
    }
    }
    return chartvnum(charttimepart(e->fn, a));
}

// a op b, for a binary operator but && and ||
static ChartVal chartbinop(ChartEval *ev, i32 op, ChartVal a, ChartVal b)
{
    f64 x = 0;
    f64 y = 0;
    switch (op) {
    case CE_ADD:
        if (a.type==CV_STR || b.type==CV_STR) {
            return chartvstr(chartjoin(ev, charttostr(ev, a), charttostr(ev, b)));
        }
        return chartvnum(charttonum(a) + charttonum(b));
    case CE_SUB: return chartvnum(charttonum(a) - charttonum(b));
    case CE_MUL: return chartvnum(charttonum(a) * charttonum(b));
    case CE_DIV: return chartvnum(charttonum(a) / charttonum(b));
    case CE_MOD: return chartvnum(chartfmod(charttonum(a), charttonum(b)));
    case CE_EQ:  return chartvbool( charteqloose(a, b));
    case CE_NE:  return chartvbool(!charteqloose(a, b));
    case CE_SEQ: return chartvbool( charteqstrict(a, b));
    case CE_SNE: return chartvbool(!charteqstrict(a, b));
    }

    // Relations: two strings by their text, else as numbers (NaN false)
    if (a.type==CV_STR && b.type==CV_STR) {
        x = chartstrcmp(a.str, b.str);
    } else {
        x = charttonum(a);
        y = charttonum(b);
    }
    switch (op) {
    case CE_LT:  return chartvbool(x <  y);
    case CE_LTE: return chartvbool(x <= y);
    case CE_GT:  return chartvbool(x >  y);
    }
    return chartvbool(x >= y);
}

static ChartVal chartevalx(ChartEval *ev, ChartExpr *e)
{
    switch (e->op) {
    case CE_LIT:   return e->lit;
    case CE_FIELD: return chartfieldval(ev, e->field);
    case CE_CALL:  return chartcall(ev, e);
    case CE_COND: {
        ChartExpr *k = e->kid->next;
        return chartevalx(ev, charttruthy(chartevalx(ev, e->kid)) ? k : k->next);
    }
    case CE_CHAIN: {
        // && and || give an operand, not a boolean, and skip the rest
        ChartVal v = chartevalx(ev, e->kid);
        for (ChartExpr *k = e->kid->next; k; k = k->next) {
            if (k->join==CE_AND || k->join==CE_OR) {
                if (charttruthy(v) == (k->join==CE_AND)) {
                    v = chartevalx(ev, k);
                }
            } else {
                v = chartbinop(ev, k->join, v, chartevalx(ev, k));
            }
        }
        return v;
    }
    }

    ChartVal a = chartevalx(ev, e->kid);
    switch (e->op) {
    case CE_NOT: return chartvbool(!charttruthy(a));
    case CE_NEG: return chartvnum(-charttonum(a));
    }
    return chartvnum(charttonum(a));  // CE_POS
}

// A literal as a predicate compares it: a time for a temporal field or
// one under a time unit (whose values are times), else a number.
static f64 chartlitval(ChartLit *l, ChartCol *c, i32 timeunit)
{
    return c->type==CT_TEMPORAL || timeunit ? l->time : l->num;
}

static b32 chartlitnull(ChartLit *l)
{
    return !l->str.data && chartisnan(l->num) && chartisnan(l->time);
}

static b32 charteqlit(ChartPred *q, ChartCol *c, f64 num, Str str, ChartLit *l)
{
    f64 x = chartlitval(l, c, q->timeunit);
    if (!chartisnan(x) && !chartisnan(num)) {
        return num == x;
    } else if (l->str.data && str.data && !q->timeunit) {
        return str == l->str;
    }
    return chartlitnull(l) && chartisnan(num) && !str.data;
}

// Whether a row passes, with scratch for an expression's text.
static b32 chartmatch(ChartTable *t, ChartPred *q, iz row, Arena scratch, ChartWhy *why)
{
    switch (q->op) {
    case CQ_TRUE:
        return 1;
    case CQ_AND:
        for (i32 i = 0; i < q->nkids; i++) {
            if (!chartmatch(t, q->kids+i, row, scratch, why)) return 0;
        }
        return 1;
    case CQ_OR:
        for (i32 i = 0; i < q->nkids; i++) {
            if (chartmatch(t, q->kids+i, row, scratch, why)) return 1;
        }
        return 0;
    case CQ_NOT:
        return !chartmatch(t, q->kids, row, scratch, why);
    case CQ_EXPR: {
        ChartEval ev = {t, row, &scratch, why};
        return charttruthy(chartevalx(&ev, q->expr));
    }
    }

    if (q->field<0 || q->field>=t->ncols) {
        return 0;
    }
    ChartCol *c   = t->cols + q->field;
    f64       num = chartunit(chartcellnum(c, row), q->timeunit);
    Str       str = chartcellstr(c, row);
    switch (q->op) {
    case CQ_VALID: {
        b32 valid = !chartisnan(num) || (str.data && c->type==CT_NOMINAL);
        return valid == q->valid;
    }
    case CQ_EQUAL:
        return q->nlits && charteqlit(q, c, num, str, q->lits);
    case CQ_ONEOF:
        for (i32 i = 0; i < q->nlits; i++) {
            if (charteqlit(q, c, num, str, q->lits+i)) return 1;
        }
        return 0;
    case CQ_RANGE: {
        if (chartisnan(num) || q->nlits!=2) {
            return 0;
        }
        f64 lo = chartlitval(q->lits+0, c, q->timeunit);
        f64 hi = chartlitval(q->lits+1, c, q->timeunit);
        return (chartisnan(lo) || num>=lo) && (chartisnan(hi) || num<=hi);
    }
    }
    f64 x = q->nlits ? chartlitval(q->lits, c, q->timeunit) : chartnan();
    if (chartisnan(x) || chartisnan(num)) {
        return 0;
    }
    switch (q->op) {
    case CQ_LT:  return num <  x;
    case CQ_LTE: return num <= x;
    case CQ_GT:  return num >  x;
    case CQ_GTE: return num >= x;
    }
    return 0;
}

static ChartRows cqfilter(ChartPrepper *q, ChartRows in, ChartPred *pred)
{
    ChartRows r = in;
    if (!pred) {
        return r;
    }
    r.idx = cqalloc<iz>(q, q->scratch, in.n);
    r.n   = 0;
    for (iz i = 0; r.idx && i<in.n; i++) {
        iz row = chartrowat(&in, i);
        if (chartmatch(in.t, pred, row, *q->scratch, q->why)) {
            r.idx[r.n++] = row;
        }
    }
    return r;
}

// The rows times the fields folded: each row once per field, with the
// field's name as the key and its value as the value.
static ChartRows cqfold(ChartPrepper *q, ChartRows in, ChartXform *x)
{
    ChartRows r = {};
    if (x->nfold && in.n>(iz)CHART_ROWMAX*10/x->nfold) {
        whyset(q->why, "too much data");
        return r;
    }
    iz          n  = in.n * x->nfold;
    i32         nc = in.t->ncols;
    ChartTable *t  = cqalloc<ChartTable>(q, q->scratch, 1);
    if (!t) {
        return r;
    }
    t->cols  = cqalloc<ChartCol>(q, q->scratch, nc);
    t->ncols = nc;
    t->nrows = n;
    if (!t->cols) {
        return r;
    }

    for (i32 k = 0; k < nc; k++) {
        ChartCol *src = in.t->cols + k;
        ChartCol *dst = t->cols + k;
        if (k==x->askey || k==x->asval || !src->found) {
            continue;
        }
        *dst = *src;
        dst->num = cqalloc<f64>(q, q->scratch, n);
        dst->str = src->str ? cqalloc<Str>(q, q->scratch, n) : 0;
        if (src->js && cqok(q) && !chartjscol(q->scratch, dst, n, 0)) {
            whyset(q->why, "too much data");
        }
        if (!cqok(q)) {
            return r;
        }
        for (iz i = 0; i < n; i++) {
            iz row = chartrowat(&in, i/x->nfold);
            dst->num[i] = src->num[row];
            if (dst->str) dst->str[i] = src->str[row];
            if (dst->js)  chartjsput(dst, i, chartjsval(src, row));
        }
    }

    // The key: the field's name; the value: the field's, typed as the
    // folded columns agree, else text. Read from in, so "as" may name a
    // folded field. When it names one field twice, the value wins.
    ChartCol *key = t->cols + x->askey;
    ChartCol *val = t->cols + x->asval;
    if (x->askey != x->asval) {
        key->found = 1;
        key->type  = CT_NOMINAL;
        key->num   = cqalloc<f64>(q, q->scratch, n);
        key->str   = cqalloc<Str>(q, q->scratch, n);
        if (!cqok(q)) {
            return r;
        }
        for (iz i = 0; i < n; i++) {
            key->num[i] = chartnan();
            key->str[i] = q->spec->fields[x->fold[i%x->nfold]].shown;
        }
    }

    b32 found = 0;
    b32 str   = 0;
    i32 typ   = CT_NONE;
    for (i32 j = 0; j < x->nfold; j++) {
        ChartCol *c = in.t->cols + x->fold[j];
        str |= c->str != 0;
        if (c->found && c->type!=CT_NONE) {
            typ = typ==CT_NONE || typ==c->type ? c->type : CT_NOMINAL;
        }
        found |= c->found;
    }
    *val = {};
    val->found = found;
    val->type  = typ;
    val->num   = cqalloc<f64>(q, q->scratch, n);
    val->str   = str ? cqalloc<Str>(q, q->scratch, n) : 0;
    if (q->spec->fields[x->asval].exprs && cqok(q) && !chartjscol(q->scratch, val, n, 0)) {
        whyset(q->why, "too much data");
    }
    if (!cqok(q)) {
        return r;
    }
    for (iz i = 0; i < n; i++) {
        iz        row = chartrowat(&in, i/x->nfold);
        ChartCol *c   = in.t->cols + x->fold[i%x->nfold];
        val->num[i] = chartcellnum(c, row);
        if (val->str) val->str[i] = chartcellstr(c, row);
        if (val->js)  chartjsput(val, i, chartjsval(c, row));
    }
    r.t = t;
    r.n = n;
    return r;
}


// A calculate's field: the expression's value in each row, typed as
// the loader types a column (charttypeby): numbers, else dates (text,
// or a temporal field's values as they are), else text, with booleans
// as the text true and false. Text is kept in perm,
// since marks show it; the other columns are shared.
static ChartRows cqcalc(ChartPrepper *q, ChartRows in, ChartXform *x)
{
    ChartRows   r   = in;
    iz          nr  = in.t->nrows;
    i32         nc  = in.t->ncols;
    ChartTable *t   = cqalloc<ChartTable>(q, q->scratch, 1);
    ChartCol   *cs  = cqalloc<ChartCol>(q, q->scratch, nc);
    ChartVal   *vs  = cqalloc<ChartVal>(q, q->scratch, in.n);
    f64        *num = cqalloc<f64>(q, q->scratch, nr);
    Str        *str = cqalloc<Str>(q, q->scratch, nr);
    if (!cqok(q) || x->as<0 || x->as>=nc) {
        return r;
    }

    // The text's trie lives in scratch itself, past every column made
    // here, so later allocations can't overwrite it.
    ChartLoader l    = {q->perm, q->scratch, 0, 0, q->why};
    Arena      *tmp  = q->scratch;
    Map<Str>   *seen = 0;
    ChartInfer  inf  = {};
    for (iz i = 0; i<in.n && cqok(q); i++) {
        Arena     a  = *tmp;  // the row's temporaries
        ChartEval ev = {in.t, chartrowat(&in, i), &a, q->why};
        ChartVal  v  = chartevalx(&ev, x->expr);
        switch (v.type) {
        case CV_NUM:
            if (chartfinite(v.num)) {
                inf.nonnull++;
                inf.nums  += !v.time;
                inf.dates += v.time;  // a time kept: temporal still
            }
            break;
        case CV_STR:
            chartclassify(&inf, v.str);
            v.str = chartintern(&l, tmp, &seen, v.str);
            break;
        case CV_BOOL:
            inf.nonnull++;
            v.str = chartintern(&l, tmp, &seen, v.num!=0 ? Str("true") : Str("false"));
            break;
        }
        vs[i] = v;
    }
    if (!cqok(q)) {
        return r;
    }

    for (i32 k = 0; k < nc; k++) {
        cs[k] = in.t->cols[k];
    }
    ChartField *f = q->spec->fields + x->as;
    ChartCol   *c = cs + x->as;
    *c = {};
    c->found = 1;
    c->type  = charttypeby(f, &inf);
    c->num   = num;
    c->str   = f->needstr || c->type==CT_NOMINAL ? str : 0;
    if (f->exprs && !chartjscol(q->scratch, c, nr, 0)) {
        whyset(q->why, "too much data");
        return r;
    }
    for (iz i = 0; i < nr; i++) {
        num[i] = chartnan();
    }
    for (iz i = 0; i<in.n && cqok(q); i++) {
        iz       row = chartrowat(&in, i);
        ChartVal v   = vs[i];
        Str      s   = {};
        u8       buf[32];  // a number's text, at most 25 bytes
        if (c->js) {
            chartjsput(c, row, v);
        }
        switch (v.type) {
        case CV_NUM:
            if (!chartfinite(v.num)) {
                break;  // null
            }
            num[row] = v.num;
            if (c->str) {
                Buf b = chartstackbuf(buf, countof(buf));
                printjsnum(&b, v.num);
                s = chartintern(&l, tmp, &seen, finish(&b));
            }
            break;
        case CV_STR:
            num[row] = chartcellval(v.str, c->type);
            s = v.str;
            break;
        case CV_BOOL:
            s = v.str;
            break;
        }
        if (c->str) c->str[row] = s;
    }
    *t = *in.t;
    t->cols = cs;
    r.t = t;
    return cqok(q) ? r : ChartRows{};
}


// Grouping and aggregates

// Groups of n items by a key: h holds their hashes, eq compares two
// items' keys. ids[i] is the item's group, numbered in order of first
// appearance. The number of groups, or -1 when scratch is short.
static iz chartgroupby(Arena scratch, u64 *h, iz n, b32 (*eq)(void *, iz, iz), void *ctx, i32 *ids)
{
    i32 exp = 4;
    for (; ((iz)1<<exp) < 2*n; exp++) {}
    iz   cap   = (iz)1 << exp;
    iz  *slot  = chartalloc<iz>(&scratch, cap);
    iz  *first = chartalloc<iz>(&scratch, n);
    if (!slot || !first) {
        return -1;
    }
    for (iz i = 0; i < cap; i++) {
        slot[i] = -1;
    }
    iz ng = 0;
    for (iz i = 0; i < n; i++) {
        iz at = (iz)(h[i] & (u64)(cap-1));
        for (;; at = (at+1) & (cap-1)) {
            iz g = slot[at];
            if (g < 0) {
                first[ng] = i;
                slot[at]  = ng;
                ids[i]    = (i32)ng++;
                break;
            } else if (eq(ctx, first[g], i)) {
                ids[i] = (i32)g;
                break;
            }
        }
    }
    return ng;
}

static u64 chartmixf(u64 h, f64 v)
{
    if (v == 0) {
        v = 0;  // -0 as 0
    } else if (chartisnan(v)) {
        v = chartnan();
    }
    u64 bits;
    __builtin_memcpy(&bits, &v, 8);
    return (h ^ bits) * 1111111111111111111u;
}

static u64 chartmixs(u64 h, Str s)
{
    return (h ^ (s.data ? hash(s) : 0x5a5a)) * 1111111111111111111u;
}

static b32 chartsamef(f64 a, f64 b)
{
    return a==b || (chartisnan(a) && chartisnan(b));
}

static b32 chartsames(Str a, Str b)
{
    return !a.data==!b.data && a==b;
}

struct ChartPair {
    i32 g;
    f64 v;
    Str s;
};

static b32 chartpairless(ChartPair *a, ChartPair *b)
{
    if (a->g != b->g) {
        return a->g < b->g;
    } else if (!a->s.data != !b->s.data) {
        return !a->s.data;
    } else if (a->s.data) {
        i32 c = compare(a->s, b->s);
        if (c) return c < 0;
    }
    if (chartisnan(a->v) || chartisnan(b->v)) {
        return !chartisnan(a->v) && chartisnan(b->v);
    }
    return a->v < b->v;
}

// The aggregate op of each group's values into out[ng]: nulls (NaN)
// skipped but by count and distinct, which counts text (strs, may be
// null) or else numbers. 0 when scratch is short.
static b32 chartaggby(Arena scratch, i32 op, i32 *ids, f64 *vals, Str *strs, iz n, f64 *out, iz ng)
{
    iz *cnt = chartalloc<iz>(&scratch, ng);
    if (!cnt) {
        return 0;
    }
    for (iz g = 0; g < ng; g++) {
        out[g] = op==CG_SUM || op==CG_COUNT || op==CG_MEAN ? 0 : chartnan();
    }

    if (op==CG_MEDIAN || op==CG_DISTINCT) {
        if (!fits(&scratch, (2*n+2)*(iz)sizeof(ChartPair) + 64)) {
            return 0;
        }
        ChartPair *p = alloc<ChartPair>(&scratch, n);
        iz         k = 0;
        for (iz i = 0; i < n; i++) {
            if (ids[i] < 0) {
                continue;
            }
            ChartPair x = {ids[i], vals ? vals[i] : chartnan(), strs ? strs[i] : Str{}};
            if (op==CG_MEDIAN && chartisnan(x.v)) {
                continue;
            }
            if (op == CG_MEDIAN) x.s = {};
            p[k++] = x;
        }
        sort(p, k, chartpairless, scratch);
        for (iz i = 0; i < k;) {
            iz j = i;
            for (; j<k && p[j].g==p[i].g; j++) {}
            if (op == CG_MEDIAN) {
                iz m = (j - i)/2 + i;
                out[p[i].g] = (j-i)%2 ? p[m].v : (p[m-1].v + p[m].v)/2;
            } else {
                f64 d = 1;
                for (iz t = i+1; t < j; t++) {
                    d += chartpairless(p+t-1, p+t);
                }
                out[p[i].g] = d;
            }
            i = j;
        }
        if (op == CG_DISTINCT) {
            for (iz g = 0; g < ng; g++) {
                out[g] = chartisnan(out[g]) ? 0 : out[g];
            }
        }
        return 1;
    }

    for (iz i = 0; i < n; i++) {
        i32 g = ids[i];
        f64 v = vals ? vals[i] : chartnan();
        if (g < 0) {
            continue;
        } else if (op == CG_COUNT) {
            out[g]++;
            continue;
        } else if (chartisnan(v)) {
            continue;
        }
        switch (op) {
        case CG_SUM:
        case CG_MEAN: out[g] += v;                                  break;
        case CG_MIN:  out[g] = chartisnan(out[g]) || v<out[g] ? v : out[g]; break;
        case CG_MAX:  out[g] = chartisnan(out[g]) || v>out[g] ? v : out[g]; break;
        }
        cnt[g]++;
    }
    if (op == CG_MEAN) {
        for (iz g = 0; g < ng; g++) {
            out[g] = cnt[g] ? out[g]/(f64)cnt[g] : chartnan();
        }
    }
    return 1;
}


// A layer's values

// A channel's value in a row: the number (a time unit or bin applied),
// or the datum's.
static f64 chartrowv(ChartPL *pl, ChartTable *t, ChartBin *bins, i32 c, iz row)
{
    ChartDef *d = pl->layer->enc + c;
    if (d->kind == CD_DATUM) {
        return pl->type[c]==CT_TEMPORAL ? d->lit.time : d->lit.num;
    } else if (d->kind!=CD_FIELD || d->field<0 || d->field>=t->ncols) {
        return chartnan();
    }
    f64 v = chartunit(chartcellnum(t->cols + d->field, row), d->timeunit);
    if (d->bin && !chartisnan(v) && bins[c].step>0) {
        f64 k = chartfloor((v - bins[c].start)/bins[c].step);
        k = k<0 ? 0 : k>(f64)(bins[c].n-1) ? (f64)(bins[c].n-1) : k;
        v = bins[c].start + k*bins[c].step;
    }
    return v;
}

// A channel's text in a row, or the datum's. Null when a time unit or
// bin applies: the value is then its number alone, so rows of one month
// or one bin group, sort and label as one.
static Str chartrows(ChartPL *pl, ChartTable *t, i32 c, iz row)
{
    ChartDef *d = pl->layer->enc + c;
    if (d->kind == CD_DATUM) {
        return d->lit.str;
    } else if (d->kind!=CD_FIELD || d->field<0 || d->field>=t->ncols ||
               d->timeunit || d->bin) {
        return {};
    }
    return chartcellstr(t->cols + d->field, row);
}

// The step of a nice bin: 1, 2 or 5 x 10^k, at most maxbins over span,
// as Vega's bin takes it.
static f64 chartbinstep(f64 span, i32 maxbins)
{
    if (!(span>1e-290 && chartfinite(span))) {
        return 1;  // nothing, or too little for a power of ten
    }
    f64 step = chartpow10(chartexp10(span));
    for (; span/step > maxbins; step *= 10) {}
    for (; span/(step/10) <= maxbins; step /= 10) {}
    static f64 const divs[] = {5, 2};
    for (i32 i = 0; i < countof(divs); i++) {
        if (span/(step/divs[i]) <= maxbins) {
            step /= divs[i];
            break;
        }
    }
    return step;
}

static ChartBin chartbinof(ChartPL *pl, ChartRows *rows, i32 c)
{
    ChartBin  b = {};
    ChartDef *d = pl->layer->enc + c;
    f64       lo = chartnan();
    f64       hi = chartnan();
    if (d->kind!=CD_FIELD || d->field<0 || d->field>=rows->t->ncols) {
        return b;
    }
    ChartCol *col = rows->t->cols + d->field;
    for (iz i = 0; i < rows->n; i++) {
        f64 v = chartunit(chartcellnum(col, chartrowat(rows, i)), d->timeunit);
        if (chartfinite(v) && v>-1e300 && v<1e300) {
            lo = chartisnan(lo) || v<lo ? v : lo;
            hi = chartisnan(hi) || v>hi ? v : hi;
        }
    }
    if (chartisnan(lo)) {
        return b;
    }
    // As Vega's bin: the start below lo (allowing for rounding), the stop
    // at or above hi, and hi itself in the last bin, never one of its own
    b.step   = chartbinstep(hi - lo, d->bin);
    f64 k0   = chartfloor(lo/b.step + 1e-9);
    k0      -= k0*b.step > lo;
    f64 k1   = chartceil(hi/b.step);
    f64 n    = k1 - k0;
    b.start  = k0 * b.step;
    b.n      = !(n>=1) ? 1 : n>100000 ? 100000 : (i64)n;
    return b;
}

static i32 chartsettle(ChartDef *d, ChartTable *t)
{
    if (d->type) {
        return d->type;
    }
    switch (d->kind) {
    case CD_FIELD:
        if (d->field<0) {
            return CT_QUANT;
        } else if (d->field>=t->ncols || !t->cols[d->field].found) {
            return CT_NOMINAL;
        }
        return t->cols[d->field].type ? t->cols[d->field].type : CT_NOMINAL;
    case CD_DATUM:
        return !chartisnan(d->lit.num) ? CT_QUANT :
               !chartisnan(d->lit.time) ? CT_TEMPORAL : CT_NOMINAL;
    }
    return CT_NONE;
}

static b32 chartgroupchan(i32 c)
{
    return c!=CC_OPACITY && c!=CC_SIZE;
}

struct ChartKeyCtx {
    ChartPL    *pl;
    ChartTable *t;
    ChartRows  *rows;
    ChartBin   *bins;
    i32         chans[CC_N];
    i32         n;
};

static b32 chartrowkeyeq(void *ctx, iz a, iz b)
{
    ChartKeyCtx *k  = (ChartKeyCtx *)ctx;
    iz           ra = chartrowat(k->rows, a);
    iz           rb = chartrowat(k->rows, b);
    for (i32 i = 0; i < k->n; i++) {
        i32 c = k->chans[i];
        if (!chartsamef(chartrowv(k->pl, k->t, k->bins, c, ra),
                        chartrowv(k->pl, k->t, k->bins, c, rb)) ||
            !chartsames(chartrows(k->pl, k->t, c, ra), chartrows(k->pl, k->t, c, rb))) {
            return 0;
        }
    }
    return 1;
}

// Where a time unit's period starting at t ends.
static f64 chartunitend(f64 t, i32 unit)
{
    if (!(t>-8.64e15 && t<8.64e15)) {
        return chartnan();
    }
    Civil c = civil((i64)t);
    switch (unit) {
    case CU_YEAR:
        return (f64)(epochdays(c.year+1, 1, 1) * 86400000);
    case CU_YEARMONTH:
    case CU_MONTH:
        return (f64)(epochdays(c.year + (c.month==12), c.month%12 + 1, 1) * 86400000);
    case CU_YEARMONTHDATE:
    case CU_DATE:
    case CU_DAY:
        return t + 86400000;
    case CU_YEARMONTHDATEHOURS:
    case CU_HOURS:
        return t + 3600000;
    }
    return chartnan();
}

// The layer's marks: a row each, or a group each when a channel
// aggregates, grouped by the other channels' fields.
static void cqmarks(ChartPrepper *q, ChartPL *pl, ChartRows *rows, ChartBin *bins, iz *total)
{
    ChartLayer *l    = pl->layer;
    ChartTable *t    = rows->t;
    b32         agg  = 0;
    ChartKeyCtx key  = {};
    key.pl   = pl;
    key.t    = t;
    key.rows = rows;
    key.bins = bins;
    for (i32 c = 0; c < CC_N; c++) {
        ChartDef *d = l->enc + c;
        if (d->kind==CD_FIELD && d->bin) {
            bins[c] = chartbinof(pl, rows, c);
        }
        if (d->kind==CD_FIELD && d->aggregate) {
            agg = 1;
        } else if (d->kind==CD_FIELD && chartgroupchan(c)) {
            key.chans[key.n++] = c;
        }
    }

    iz     n   = rows->n;
    i32   *ids = 0;
    iz     ng  = n;
    iz    *rep = 0;  // a group's first row
    if (agg) {
        // What outlives the grouping first, then the hashes past it
        ids       = cqalloc<i32>(q, q->scratch, n);
        rep       = cqalloc<iz>(q, q->scratch, n ? n : 1);
        Arena tmp = *q->scratch;
        u64  *h   = chartalloc<u64>(&tmp, n);
        if (!ids || !rep || !h) {
            whyset(q->why, "too much data");
            return;
        }
        for (iz i = 0; i < n; i++) {
            iz  row = chartrowat(rows, i);
            u64 x   = 0;
            for (i32 k = 0; k < key.n; k++) {
                x = chartmixf(x, chartrowv(pl, t, bins, key.chans[k], row));
                x = chartmixs(x, chartrows(pl, t, key.chans[k], row));
            }
            h[i] = x;
        }
        ng = chartgroupby(tmp, h, n, chartrowkeyeq, &key, ids);
        if (ng < 0) {
            whyset(q->why, "too much data");
            return;
        }
        ng = n ? ng : 1;  // aggregates of no rows: one mark, as Vega's
        for (iz g = 0; g < ng; g++) {
            rep[g] = -1;
        }
        for (iz i = n-1; i >= 0; i--) {
            rep[ids[i]] = chartrowat(rows, i);
        }
    }

    *total += ng;
    if (*total > CHART_MARKMAX) {
        return;  // the caller counts them all, for the reason
    }
    pl->mk = cqalloc<ChartMk>(q, q->perm, ng);
    pl->n  = ng;
    if (!pl->mk) {
        return;
    }
    for (iz i = 0; i < ng; i++) {
        ChartMk *m   = pl->mk + i;
        iz       row = agg ? rep[i] : chartrowat(rows, i);
        for (i32 c = 0; c < CC_N; c++) {
            ChartDef *d = l->enc + c;
            m->cat[c] = -1;
            m->v[c]   = chartnan();
            if (d->kind==CD_DATUM || (row>=0 && d->kind==CD_FIELD && !d->aggregate)) {
                m->v[c] = chartrowv(pl, t, bins, c, row);
                m->s[c] = chartrows(pl, t, c, row);
            }
        }
    }

    // Aggregates over each group's rows
    for (i32 c = 0; agg && c<CC_N; c++) {
        ChartDef *d = l->enc + c;
        if (d->kind!=CD_FIELD || !d->aggregate) {
            continue;
        }
        Arena tmp  = *q->scratch;
        f64  *vals = chartalloc<f64>(&tmp, n);
        Str  *strs = d->aggregate==CG_DISTINCT ? chartalloc<Str>(&tmp, n) : 0;
        f64  *out  = chartalloc<f64>(&tmp, ng);
        if (!vals || !out || (d->aggregate==CG_DISTINCT && !strs)) {
            whyset(q->why, "too much data");
            return;
        }
        for (iz i = 0; i < n; i++) {
            iz  row = chartrowat(rows, i);
            vals[i] = chartrowv(pl, t, bins, c, row);
            if (strs) strs[i] = chartrows(pl, t, c, row);
        }
        if (!chartaggby(tmp, d->aggregate, ids, vals, strs, n, out, ng)) {
            whyset(q->why, "too much data");
            return;
        }
        for (iz g = 0; g < ng; g++) {
            pl->mk[g].v[c] = out[g];
        }
    }

    // Spans: a bin's end, or for bars a time unit's
    static i32 const pos[2][2] = {{CC_X, CC_X2}, {CC_Y, CC_Y2}};
    for (i32 a = 0; a < 2; a++) {
        i32       c  = pos[a][0];
        i32       c2 = pos[a][1];
        ChartDef *d  = l->enc + c;
        b32 bin  = d->kind==CD_FIELD && d->bin && !d->aggregate && bins[c].step>0;
        b32 unit = d->kind==CD_FIELD && d->timeunit && !d->aggregate &&
                   (l->mark.type==CM_BAR || l->mark.type==CM_RECT) &&
                   pl->type[c]==CT_TEMPORAL;
        if (l->enc[c2].kind || !(bin || unit)) {
            continue;
        }
        pl->span[a] = 1;
        for (iz i = 0; i < pl->n; i++) {
            f64 v = pl->mk[i].v[c];
            pl->mk[i].v[c2] = bin ? v + bins[c].step : chartunitend(v, d->timeunit);
        }
    }
}


// Scales' domains

// The channels a shared scale takes values from, its main one first
static i32 chartscchans(i32 s, i32 *out)
{
    switch (s) {
    case CSC_X:     out[0] = CC_X;       out[1] = CC_X2; return 2;
    case CSC_Y:     out[0] = CC_Y;       out[1] = CC_Y2; return 2;
    case CSC_COLOR: out[0] = CC_COLOR;                   return 1;
    case CSC_XOFF:  out[0] = CC_XOFFSET;                 return 1;
    case CSC_YOFF:  out[0] = CC_YOFFSET;                 return 1;
    }
    return 0;
}

static b32 chartbandmark(i32 mark)
{
    return mark==CM_BAR || mark==CM_RECT;
}

// The definition a shared scale shows (its axis or legend): that of the
// first layer encoding its main channel with a field or datum, else its
// other channel. Null when none does.
static ChartDef *chartmaindef(ChartSpec *s, i32 sc, i32 *layer, i32 *chan)
{
    i32 chans[2];
    i32 nc = chartscchans(sc, chans);
    for (i32 k = 0; k < nc; k++) {
        for (i32 i = 0; i < s->nlayers; i++) {
            ChartDef *d = s->layers[i].enc + chans[k];
            if (d->kind==CD_FIELD || d->kind==CD_DATUM) {
                if (layer) *layer = i;
                if (chan)  *chan  = chans[k];
                return d;
            }
        }
    }
    return 0;
}

// Each scale's kind, type and definition, from chartmaindef's layer.
static void cqkinds(ChartPrep *p)
{
    for (i32 s = 0; s < CSC_N; s++) {
        ChartSc *sc = p->sc + s;
        i32      chans[2];
        i32      nc = chartscchans(s, chans);
        i32      li = 0;
        i32      ch = 0;
        sc->def = chartmaindef(p->spec, s, &li, &ch);
        if (!sc->def) {
            continue;
        }
        sc->type = p->layers[li].type[ch];
        sc->unit = sc->def->timeunit;
        b32 band = 0;
        b32 bars = 0;
        for (i32 i = 0; i < p->nlayers; i++) {
            ChartPL *pl = p->layers + i;
            for (i32 k = 0; k < nc; k++) {
                b32 enc = pl->layer->enc[chans[k]].kind != CD_NONE;
                band |= enc && chartbandmark(pl->layer->mark.type);
                bars |= enc && pl->layer->mark.type==CM_BAR;
            }
        }
        b32 disc = chartdiscrete(sc->type);
        switch (s) {
        case CSC_X:
        case CSC_Y:
            sc->kind = disc ? (band ? CSK_BAND : CSK_POINT) :
                       sc->type==CT_TEMPORAL ? CSK_TIME :
                       sc->def->scale.type==CL_LOG ? CSK_LOG : CSK_LINEAR;
            sc->tight = sc->kind==CSK_BAND && !bars;  // heatmaps' cells
            break;
        case CSC_COLOR:
            sc->kind = disc ? CSK_CATS : CSK_RAMP;
            break;
        case CSC_XOFF:
        case CSC_YOFF:
            sc->kind = disc && p->sc[s==CSC_XOFF ? CSC_X : CSC_Y].kind==CSK_BAND ? CSK_BAND : CSK_NONE;
            break;
        }
    }
}

// A discrete value's label: its text, else its number formatted, in buf
// (64 bytes: the formats here stay within it).
static Str chartcatlabel(ChartPL *pl, i32 c, f64 v, Str s, u8 *buf)
{
    ChartDef *d = pl->layer->enc + c;
    if (s.data) {
        return s;  // chartrows has none for a time unit or bin
    } else if (chartisnan(v)) {
        return "null";
    } else if (!chartfinite(v)) {  // a sum of what is too much
        return v<0 ? Str("-Infinity") : Str("Infinity");
    }
    Buf b = chartstackbuf(buf, 64);
    if (d->timeunit) {
        chartfmttime(&b, charttuformat(d->timeunit), v);
    } else if (pl->type[c] == CT_TEMPORAL) {
        chartfmttime(&b, "%b %d, %Y", v);
    } else {
        printjsonnum(&b, v);
    }
    return finish(&b);
}

static Str chartlitlabel(ChartLit *l, u8 *buf)
{
    if (l->str.data) {
        return l->str;
    }
    Buf b = chartstackbuf(buf, 64);
    if (!chartisnan(l->num)) {
        printjsonnum(&b, l->num);
    } else if (!chartisnan(l->time)) {
        chartfmttime(&b, "%b %d, %Y", l->time);
    } else {
        return "null";
    }
    return finish(&b);
}

struct ChartCatOrd {
    i32 at;     // order of appearance
    i32 mode;   // 0: by key, a number; 1: by s
    b32 desc;
    f64 key;
    Str s;
};

static b32 chartcatless(ChartCatOrd *a, ChartCatOrd *b)
{
    if (a->mode == 1) {
        i32 c = compare(a->s, b->s);
        return a->desc ? c>0 : c<0;
    }
    if (chartisnan(a->key) || chartisnan(b->key)) {
        return !chartisnan(a->key) && chartisnan(b->key);
    }
    return a->desc ? a->key>b->key : a->key<b->key;
}

struct ChartCats {
    Map<i32> *map;   // label to index, in appearance order
    Str      *lab;
    f64      *num;
    i32       n;
    i32       cap;
};

// The label's index, added when new (and add), or -1.
static i32 cqcat(ChartPrepper *q, Arena *tmp, ChartCats *cs, Str label, f64 num, u8 *buf, b32 add)
{
    i32 *at = upsert(&cs->map, label, 0);
    if (at) {
        return *at;
    } else if (!add) {
        return -1;
    } else if (cs->n==cs->cap || !fits(tmp, 2*(iz)sizeof(Map<i32>))) {
        whyset(q->why, "too much data");
        return -1;
    }
    if (label.data == buf) {
        label = {cqalloc<u8>(q, q->perm, label.len), label.len};
        if (!label.data) {
            return -1;
        }
        copybytes(label.data, buf, label.len);
    }
    *upsert(&cs->map, label, tmp) = cs->n;
    cs->lab[cs->n] = label;
    cs->num[cs->n] = num;
    return cs->n++;
}

// Whether a layer has series to stack: a discrete color, or a detail.
static b32 chartstackby(ChartPL *pl)
{
    ChartLayer *l = pl->layer;
    return (l->enc[CC_COLOR].kind==CD_FIELD && chartdiscrete(pl->type[CC_COLOR])) ||
           l->enc[CC_DETAIL].kind==CD_FIELD;
}

// The op of d's sort by a field (CS_FIELD), as Vega-Lite's: the one given,
// else sum for a stacked measure and min otherwise. A sort field is a
// stacked measure when the layer stacks (cqorient, or arcs' theta by
// series) and it isn't one of the stack's dimensions, the fields that
// place or split the stack.
static i32 chartsortop(ChartPL *pl, ChartDef *d)
{
    if (d->sortop != CG_NONE) {
        return d->sortop;
    }
    ChartLayer *l       = pl->layer;
    b32         stacked = pl->stack != CK_NONE;
    i32         measure = pl->measure;
    if (pl->polar) {
        measure = CC_THETA;
        stacked = l->enc[CC_THETA].kind==CD_FIELD && chartstackby(pl);
    }
    static i32 const dims[] = {CC_X, CC_Y, CC_XOFFSET, CC_YOFFSET, CC_COLOR, CC_DETAIL};
    for (i32 i = 0; stacked && i<countof(dims); i++) {
        ChartDef *e = l->enc + dims[i];
        stacked &= dims[i]==measure || e->kind!=CD_FIELD || e->field!=d->sortfield;
    }
    return stacked ? CG_SUM : CG_MIN;
}

// A discrete scale's domain: the spec's, else its values in their sort
// order, and each mark's index into it.
static void cqcats(ChartPrepper *q, ChartPrep *p, i32 s, ChartRows *rows, ChartBin *bins)
{
    ChartSc  *sc = p->sc + s;
    ChartDef *d  = sc->def;
    Arena     tmp = *q->scratch;
    i32       chans[2];
    i32       nc = chartscchans(s, chans);
    u8        buf[64];
    ChartCats cs = {};
    cs.cap = (i32)(p->nmarks*2 + d->scale.ndomain + 1);
    cs.lab = chartalloc<Str>(&tmp, cs.cap);
    cs.num = chartalloc<f64>(&tmp, cs.cap);
    if (!cs.lab || !cs.num) {
        whyset(q->why, "too much data");
        return;
    }

    b32 fixed = d->scale.ndomain > 0;
    for (i32 i = 0; fixed && i<d->scale.ndomain && cqok(q); i++) {
        ChartLit *l = d->scale.domain + i;
        cqcat(q, &tmp, &cs, chartlitlabel(l, buf), l->num, buf, 1);
    }
    i32 owner = 0;  // the layer whose definition it is
    for (i32 i = 0; i<p->nlayers && cqok(q); i++) {
        ChartPL *pl = p->layers + i;
        for (i32 k = 0; k < nc; k++) {
            i32 c = chans[k];
            owner = pl->layer->enc+c==d ? i : owner;
            if (!pl->layer->enc[c].kind || pl->layer->enc[c].kind==CD_VALUE) {
                continue;
            }
            for (iz j = 0; j<pl->n && cqok(q); j++) {
                ChartMk *m = pl->mk + j;
                Str      l = chartcatlabel(pl, c, m->v[c], m->s[c], buf);
                m->cat[c] = cqcat(q, &tmp, &cs, l, m->v[c], buf, !fixed);
            }
        }
    }
    if (!cqok(q)) {
        return;
    }

    // The order: as listed, or sorted, ties as they appeared
    ChartCatOrd *ord = chartalloc<ChartCatOrd>(&tmp, cs.n);
    if (!ord || !fits(&tmp, (cs.n+1)*(iz)sizeof(ChartCatOrd) + 64)) {
        whyset(q->why, "too much data");
        return;
    }
    b32 nums = 1;
    for (i32 i = 0; i < cs.n; i++) {
        nums &= !chartisnan(cs.num[i]);
    }
    i32 how = fixed ? CS_NONE : d->sort;
    for (i32 i = 0; i < cs.n; i++) {
        ord[i].at   = i;
        ord[i].mode = nums ? 0 : 1;
        ord[i].key  = cs.num[i];
        ord[i].s    = cs.lab[i];
        ord[i].desc = how == CS_DESCENDING;
    }
    if (how==CS_DEFAULT || how==CS_ASCENDING || how==CS_DESCENDING) {
        sort(ord, cs.n, chartcatless, tmp);
    } else if (how == CS_LIST) {
        for (i32 i = 0; i < cs.n; i++) {
            ord[i].mode = 0;
            ord[i].key  = d->nsort + i;
            for (i32 k = 0; k < d->nsort; k++) {
                if (chartlitlabel(d->sortlist+k, buf) == cs.lab[i]) {
                    ord[i].key = k;
                    break;
                }
            }
        }
        sort(ord, cs.n, chartcatless, tmp);
    } else if (how==CS_CHANNEL || how==CS_FIELD) {
        ChartPL *pl = p->layers + owner;
        f64     *key = chartalloc<f64>(&tmp, cs.n);
        if (!key) {
            whyset(q->why, "too much data");
            return;
        }
        for (i32 i = 0; i < cs.n; i++) {
            key[i] = chartnan();
            ord[i].mode = 0;
            ord[i].desc = d->sortdesc;
        }
        i32 c = chans[0];
        if (how == CS_CHANNEL) {
            i32 o = d->sortchan;
            for (iz j = 0; j<pl->n && o>=0 && o<CC_N; j++) {
                ChartMk *m = pl->mk + j;
                f64      v = m->v[o];
                if (m->cat[c]<0 || chartisnan(v)) {
                    continue;
                }
                f64 *k = key + m->cat[c];
                *k = chartisnan(*k) ? v : *k + v;
            }
        } else {
            ChartRows *r    = rows + owner;
            Arena      t2   = tmp;
            i32       *ids  = chartalloc<i32>(&t2, r->n);
            f64       *vals = chartalloc<f64>(&t2, r->n);
            Str       *strs = chartalloc<Str>(&t2, r->n);
            if (!ids || !vals || !strs) {
                whyset(q->why, "too much data");
                return;
            }
            for (iz j = 0; j < r->n; j++) {
                iz  row = chartrowat(r, j);
                f64 v   = chartrowv(pl, r->t, bins + owner*CC_N, c, row);
                Str l   = chartcatlabel(pl, c, v, chartrows(pl, r->t, c, row), buf);
                ids[j]  = cqcat(q, &t2, &cs, l, v, buf, 0);
                vals[j] = chartnan();
                strs[j] = {};
                i32 f = d->sortfield;
                if (f>=0 && f<r->t->ncols) {
                    vals[j] = chartcellnum(r->t->cols + f, row);
                    strs[j] = chartcellstr(r->t->cols + f, row);
                }
            }
            if (!chartaggby(t2, chartsortop(pl, d), ids, vals, strs, r->n, key, cs.n)) {
                whyset(q->why, "too much data");
                return;
            }
        }
        for (i32 i = 0; i < cs.n; i++) {
            ord[i].key = key[i];
        }
        sort(ord, cs.n, chartcatless, tmp);
    }

    // The domain in perm, and the marks' indices into it
    i32 *rank = chartalloc<i32>(&tmp, cs.n);
    sc->cats   = cqalloc<Str>(q, q->perm, cs.n);
    sc->catnum = cqalloc<f64>(q, q->perm, cs.n);
    if (!rank || !sc->cats || !sc->catnum) {
        whyset(q->why, "too much data");
        return;
    }
    for (i32 i = 0; i < cs.n; i++) {
        rank[ord[i].at] = i;
        sc->cats[i]     = cs.lab[ord[i].at];
        sc->catnum[i]   = cs.num[ord[i].at];
    }
    sc->ncats = cs.n;
    for (i32 i = 0; i < p->nlayers; i++) {
        ChartPL *pl = p->layers + i;
        for (i32 k = 0; k < nc; k++) {
            for (iz j = 0; j < pl->n; j++) {
                i32 *at = pl->mk[j].cat + chans[k];
                *at = *at<0 ? -1 : rank[*at];
            }
        }
    }
    if (s == CSC_COLOR) {  // the first layer's that has it, or the owner's
        sc->marks = cqalloc<i32>(q, q->perm, cs.n);
        for (i32 i = 0; sc->marks && i<cs.n; i++) {
            sc->marks[i] = p->layers[owner].layer->mark.type;
        }
        for (i32 i = p->nlayers-1; sc->marks && i>=0; i--) {
            ChartPL *pl = p->layers + i;
            for (iz j = 0; j < pl->n; j++) {
                i32 at = pl->mk[j].cat[CC_COLOR];
                if (at >= 0) {
                    sc->marks[at] = pl->layer->mark.type;
                }
            }
        }
    }
}

// Whether a layer's marks each have an end of their own on X2 or Y2. One
// that is a constant is no range's end.
static b32 chartends(ChartLayer *l, i32 c2)
{
    return l->enc[c2].kind==CD_FIELD || l->enc[c2].kind==CD_DATUM;
}

// Whether both of a layer's ends on an axis (0 x, 1 y) are constants, and
// it has one place at most on the other.
static b32 chartbetween(ChartLayer *l, i32 axis)
{
    return l->enc[axis ? CC_Y : CC_X].kind==CD_VALUE && l->enc[axis ? CC_Y2 : CC_X2].kind==CD_VALUE &&
           !l->enc[axis ? CC_X2 : CC_Y2].kind;
}

// A layer's measure: the continuous axis bars and areas extend along,
// and whether, and how, it stacks.
static void cqorient(ChartPrep *p, ChartPL *pl)
{
    ChartLayer *l  = pl->layer;
    b32 cx = l->enc[CC_X].kind && pl->type[CC_X]==CT_QUANT && !l->enc[CC_X].bin;
    b32 cy = l->enc[CC_Y].kind && pl->type[CC_Y]==CT_QUANT && !l->enc[CC_Y].bin;
    if (chartbetween(l, 0) || chartbetween(l, 1)) {
        pl->measure = chartbetween(l, 0) ? CC_X : CC_Y;  // whatever is on the other axis
    } else if (cy && !cx) {
        pl->measure = CC_Y;
    } else if (cx && !cy) {
        pl->measure = CC_X;
    } else if (cx && cy) {
        b32 xagg = l->enc[CC_X].aggregate && !l->enc[CC_Y].aggregate;
        pl->measure = xagg || l->mark.lies ? CC_X : CC_Y;
    } else if (chartends(l, CC_X2) && !chartends(l, CC_Y2)) {
        pl->measure = CC_X;  // from a time to another: bars lie
    } else {
        pl->measure = CC_Y;  // nothing to measure: bars fill the height
    }

    i32       m  = pl->measure;
    i32       m2 = m==CC_X ? CC_X2 : CC_Y2;
    ChartDef *d  = l->enc + m;
    i32       sk = p->sc[m==CC_X ? CSC_X : CSC_Y].kind;
    b32       by = chartstackby(pl);
    b32       ok = d->kind && pl->type[m]==CT_QUANT && sk==CSK_LINEAR &&
                   !l->enc[m2].kind && !pl->span[m==CC_X ? 0 : 1];
    pl->stack = CK_NONE;
    if (ok && d->stack==CK_DEFAULT) {
        b32 mark = l->mark.type==CM_BAR || l->mark.type==CM_AREA;
        pl->stack = mark && by ? CK_ZERO : CK_NONE;
    } else if (ok && (d->stack==CK_ZERO || d->stack==CK_NORMALIZE)) {
        pl->stack = d->stack;
    }
}

static b32 chartmkkeyeq(void *ctx, iz a, iz b)
{
    ChartMk *mk = (ChartMk *)ctx;
    for (i32 c = 0; c < CC_N; c++) {
        if (mk[a].cat[c] != mk[b].cat[c]) return 0;
    }
    return chartsamef(mk[a].v[CC_COLOR], mk[b].v[CC_COLOR]) &&
           chartsamef(mk[a].v[CC_DETAIL], mk[b].v[CC_DETAIL]) &&
           chartsames(mk[a].s[CC_DETAIL], mk[b].s[CC_DETAIL]) &&
           chartsamef(mk[a].lo, mk[b].lo);
}

struct ChartSer {
    i32 series;
    f64 key;
    iz  at;
};

static b32 chartserless(ChartSer *a, ChartSer *b)
{
    if (a->series != b->series) {
        return a->series < b->series;
    } else if (chartisnan(a->key) || chartisnan(b->key)) {
        return !chartisnan(a->key) && chartisnan(b->key);
    }
    return a->key < b->key;
}

// A mark's position along a layer's other axis (not its measure), for
// lines' order and stacks' groups: its category, else its value.
static f64 chartdimkey(ChartPL *pl, ChartMk *m)
{
    i32 d = pl->measure==CC_X ? CC_Y : CC_X;
    return m->cat[d]>=0 ? (f64)m->cat[d] : m->v[d];
}

// Lines' and areas' series, by color and detail, each in order along
// the dimension.
static void cqseries(ChartPrepper *q, ChartPL *pl)
{
    i32 mark = pl->layer->mark.type;
    if (mark!=CM_LINE && mark!=CM_AREA) {
        return;
    }
    Arena    tmp = *q->scratch;
    u64     *h   = chartalloc<u64>(&tmp, pl->n);
    i32     *ids = chartalloc<i32>(&tmp, pl->n);
    ChartMk *key = chartalloc<ChartMk>(&tmp, pl->n);  // the series' keys
    if (!h || !ids || !key) {
        whyset(q->why, "too much data");
        return;
    }
    for (iz i = 0; i < pl->n; i++) {
        ChartMk *m = pl->mk + i;
        ChartMk *k = key + i;
        for (i32 c = 0; c < CC_N; c++) {
            k->cat[c] = -1;
            k->v[c]   = chartnan();
        }
        k->cat[CC_COLOR]  = m->cat[CC_COLOR];
        k->v[CC_COLOR]    = m->cat[CC_COLOR]<0 ? m->v[CC_COLOR] : chartnan();
        k->v[CC_DETAIL]   = m->v[CC_DETAIL];
        k->s[CC_DETAIL]   = m->s[CC_DETAIL];
        h[i] = chartmixs(chartmixf(chartmixf(chartmixf(0, k->cat[CC_COLOR]),
                         k->v[CC_COLOR]), k->v[CC_DETAIL]), k->s[CC_DETAIL]);
    }
    iz ng = chartgroupby(tmp, h, pl->n, chartmkkeyeq, key, ids);
    if (ng < 0) {
        whyset(q->why, "too much data");
        return;
    }
    pl->nseries = (i32)ng;

    ChartSer *ord  = chartalloc<ChartSer>(&tmp, pl->n);
    ChartMk  *copy = chartalloc<ChartMk>(&tmp, pl->n);
    if (!ord || !copy || !fits(&tmp, (pl->n+1)*(iz)sizeof(ChartSer) + 64)) {
        whyset(q->why, "too much data");
        return;
    }
    for (iz i = 0; i < pl->n; i++) {
        ord[i].series = ids[i];
        ord[i].key    = chartdimkey(pl, pl->mk + i);
        ord[i].at     = i;
        copy[i]       = pl->mk[i];
        copy[i].series = ids[i];
    }
    sort(ord, pl->n, chartserless, tmp);
    for (iz i = 0; i < pl->n; i++) {
        pl->mk[i] = copy[ord[i].at];
    }
}

struct ChartStackCtx {
    ChartPL *pl;
};

static b32 chartstackeq(void *ctx, iz a, iz b)
{
    ChartPL *pl = ((ChartStackCtx *)ctx)->pl;
    ChartMk *x  = pl->mk + a;
    ChartMk *y  = pl->mk + b;
    return chartsamef(chartdimkey(pl, x), chartdimkey(pl, y)) &&
           x->cat[CC_XOFFSET]==y->cat[CC_XOFFSET] &&
           x->cat[CC_YOFFSET]==y->cat[CC_YOFFSET];
}

// Stacks: each mark's extent (lo, hi) along the measure, positives up
// from zero and negatives down, in the color's order within each place
// along the dimension; normalized, as shares of the place's total.
static void cqstack(ChartPrepper *q, ChartPL *pl)
{
    if (pl->stack == CK_NONE) {
        return;
    }
    i32    m   = pl->measure;
    Arena  tmp = *q->scratch;
    u64   *h   = chartalloc<u64>(&tmp, pl->n);
    i32   *ids = chartalloc<i32>(&tmp, pl->n);
    if (!h || !ids) {
        whyset(q->why, "too much data");
        return;
    }
    for (iz i = 0; i < pl->n; i++) {
        h[i] = chartmixf(chartmixf(chartmixf(0, chartdimkey(pl, pl->mk+i)),
                         pl->mk[i].cat[CC_XOFFSET]), pl->mk[i].cat[CC_YOFFSET]);
    }
    ChartStackCtx ctx = {pl};
    iz ng = chartgroupby(tmp, h, pl->n, chartstackeq, &ctx, ids);
    ChartSer *ord = chartalloc<ChartSer>(&tmp, pl->n);
    f64      *pos = chartalloc<f64>(&tmp, ng);
    f64      *neg = chartalloc<f64>(&tmp, ng);
    f64      *tot = chartalloc<f64>(&tmp, ng);
    if (ng<0 || !ord || !pos || !neg || !tot ||
        !fits(&tmp, (pl->n+1)*(iz)sizeof(ChartSer) + 64)) {
        whyset(q->why, "too much data");
        return;
    }
    for (iz i = 0; i < pl->n; i++) {
        ChartMk *k = pl->mk + i;
        f64      v = k->v[m];
        ord[i].series = 0;
        ord[i].key    = k->cat[CC_COLOR]<0 ? chartnan() : (f64)k->cat[CC_COLOR];
        ord[i].at     = i;
        if (chartfinite(v)) {
            tot[ids[i]] += v<0 ? -v : v;
        }
    }
    sort(ord, pl->n, chartserless, tmp);
    for (iz i = 0; i < pl->n; i++) {
        ChartMk *k = pl->mk + ord[i].at;
        i32      g = ids[ord[i].at];
        f64      v = k->v[m];
        f64      t = pl->stack==CK_NORMALIZE && tot[g]>0 ? tot[g] : 1;
        if (!chartfinite(v)) {
            k->lo = k->hi = chartnan();
            continue;
        }
        f64 *acc = v<0 ? neg+g : pos+g;
        k->lo = *acc / t;
        *acc += v;
        k->hi = *acc / t;
    }
}

// Arcs' angles, and those of text placed by theta: each mark's share of
// the layer's total theta, stacked in the color's order (ties in the
// data's), as fractions of the circle in lo and hi. Nulls, negatives and
// a mark without theta take no share; a layer without theta, the whole
// circle for each mark, as Vega-Lite draws it.
static void cqtheta(ChartPrepper *q, ChartPL *pl)
{
    ChartDef *d = pl->layer->enc + CC_THETA;
    if (d->kind!=CD_FIELD && d->kind!=CD_DATUM) {
        for (iz i = 0; i < pl->n; i++) {
            pl->mk[i].lo = 0;
            pl->mk[i].hi = 1;
        }
        return;
    }
    Arena     tmp = *q->scratch;
    ChartSer *ord = chartalloc<ChartSer>(&tmp, pl->n);
    if (!ord || !fits(&tmp, (pl->n+1)*(iz)sizeof(ChartSer) + 64)) {
        whyset(q->why, "too much data");
        return;
    }
    f64 total = 0;  // at most CHART_MARKMAX of 1e300: finite
    for (iz i = 0; i < pl->n; i++) {
        ChartMk *m = pl->mk + i;
        f64      v = m->v[CC_THETA];
        m->lo = m->hi = v>0 && v<=1e300 ? v : 0;
        total += m->lo;
        ord[i].series = 0;
        ord[i].key    = m->cat[CC_COLOR]<0 ? chartnan() : (f64)m->cat[CC_COLOR];
        ord[i].at     = i;
    }
    sort(ord, pl->n, chartserless, tmp);
    f64 acc = 0;
    for (iz i = 0; i < pl->n; i++) {
        ChartMk *m = pl->mk + ord[i].at;
        f64      v = m->lo;
        m->lo = total>0 ? chartclampf(acc/total, 0, 1) : 0;
        acc  += v;
        m->hi = total>0 ? chartclampf(acc/total, 0, 1) : 0;
    }
}

// The longest interval that a time is the first of: a year, a month, a day,
// else none.
static i32 charttimewhole(f64 ms)
{
    if (ms != chartfloor(ms/86400000)*86400000) {
        return CTI_MS;
    }
    Civil c = civil((i64)ms);
    return c.day!=1 ? CTI_DAY : c.month!=1 ? CTI_MONTH : CTI_YEAR;
}

// A continuous scale's extent over its layers' marks, the spec's domain
// over it, and zero in it, as Vega-Lite includes it. Padding is for marks at
// the ends: it leaves those where none are, and the zero that bars stand on.
static void cqextent(ChartPrep *p, i32 s)
{
    ChartSc  *sc = p->sc + s;
    ChartDef *d  = sc->def;
    i32       chans[2];
    i32       nc = chartscchans(s, chans);
    f64       lo = chartnan();
    f64       hi = chartnan();
    f64       lim = sc->kind==CSK_TIME ? 8.64e15 : 1e300;
    i32       whole = CTI_YEAR;
    b32       base  = 0;  // bars or areas stand on zero
    for (i32 i = 0; i < p->nlayers; i++) {
        ChartPL *pl   = p->layers + i;
        i32      type = pl->layer->mark.type;
        for (i32 k = 0; k < nc; k++) {
            i32 c    = chans[k];
            b32 span = k==1 && pl->span[s==CSC_Y];
            if (!span && (!pl->layer->enc[c].kind || pl->layer->enc[c].kind==CD_VALUE)) {
                continue;
            }
            b32 stacked = pl->stack!=CK_NONE && c==pl->measure;
            base |= sc->kind==CSK_LINEAR && c==pl->measure && (type==CM_BAR || type==CM_AREA);
            for (iz j = 0; j < pl->n; j++) {
                ChartMk *m    = pl->mk + j;
                f64      v[2] = {m->v[c], m->v[c]};
                if (stacked) {
                    v[0] = m->lo;
                    v[1] = m->hi;
                }
                for (i32 e = 0; e < 2; e++) {
                    f64 x = v[e];
                    if (!(x>-lim && x<lim) || (sc->kind==CSK_LOG && !(x>1e-300))) {
                        continue;
                    }
                    if (sc->kind == CSK_TIME) {
                        i32 w = charttimewhole(x);
                        whole = w<whole ? w : whole;
                    }
                    lo = chartisnan(lo) || x<lo ? x : lo;
                    hi = chartisnan(hi) || x>hi ? x : hi;
                }
            }
        }
    }
    sc->whole = sc->kind==CSK_TIME && !chartisnan(lo) ? whole : (i32)CTI_MS;

    b32 fixed = 0;
    if (d->scale.ndomain >= 2) {
        ChartLit *a = d->scale.domain;
        ChartLit *b = d->scale.domain + d->scale.ndomain - 1;
        f64 x = sc->type==CT_TEMPORAL ? a->time : a->num;
        f64 y = sc->type==CT_TEMPORAL ? b->time : b->num;
        if (x>-lim && x<lim && y>-lim && y<lim) {
            lo    = x<y ? x : y;
            hi    = x<y ? y : x;
            fixed = 1;
        }
    }
    f64 dmin = sc->type==CT_TEMPORAL ? d->scale.dmin.time : d->scale.dmin.num;
    f64 dmax = sc->type==CT_TEMPORAL ? d->scale.dmax.time : d->scale.dmax.num;
    if (dmin>-lim && dmin<lim) {
        lo    = dmin;
        hi    = chartisnan(hi) || hi<lo ? lo : hi;
        fixed = 1;
        sc->kept[0] = 1;
    }
    if (dmax>-lim && dmax<lim) {
        hi    = dmax;
        lo    = chartisnan(lo) || lo>hi ? hi : lo;
        fixed = 1;
        sc->kept[1] = 1;
    }

    b32 pos  = s==CSC_X || s==CSC_Y;
    b32 zero = sc->kind==CSK_LINEAR && sc->type==CT_QUANT && d->scale.zero!=0 &&
               (d->scale.zero==1 || (pos && !fixed && !d->bin));
    if (zero && !chartisnan(lo)) {
        sc->kept[0] |= lo > 0;
        sc->kept[1] |= hi < 0;
        lo = lo<0 ? lo : 0;
        hi = hi>0 ? hi : 0;
    }
    sc->kept[0] |= base && lo==0;
    sc->kept[1] |= base && hi==0;
    if (chartisnan(lo)) {
        lo = sc->kind==CSK_LOG ? 1 : 0;
        hi = sc->kind==CSK_LOG ? 10 : sc->kind==CSK_TIME ? 86400000 : 1;
    }
    if (sc->kind==CSK_LOG && !(lo>1e-300)) {
        lo = hi>1 ? 1 : hi/10;
        lo = lo>1e-300 ? lo : 1;
        hi = hi>lo ? hi : lo*10;
    }
    if (lo==hi && sc->kind==CSK_RAMP) {
        hi = lo + 1;
    } else if (lo == hi) {
        f64 w = sc->kind==CSK_TIME ? 86400000 : lo<0 ? -lo/10 : lo>0 ? lo/10 : 1;
        if (sc->kind == CSK_LOG) {
            lo /= 10;
            hi *= 10;
        } else {
            lo -= w;
            hi += w;
        }
    }
    sc->lo   = lo;
    sc->hi   = hi;
    sc->nice = sc->kind!=CSK_RAMP && !d->bin && d->scale.nice!=0 &&
               (d->scale.nice==1 || (!fixed && sc->kind!=CSK_TIME));
}

// Transforms, aggregation, stacks, scales' domains: everything but
// sizes. table is the data file's, null when the data is inline. Pure:
// runs on a pool thread. Null with *why, perm then as it was but for the
// reason: "12,345 marks, past 10,000", "no data", "too much data".
static ChartPrep *chartprepare(Arena *perm, Arena scratch, ChartSpec *s, ChartTable *table, Str *why)
{
    ChartWhy     w    = {};
    byte        *save = perm->beg;
    ChartPrepper q    = {perm, &scratch, s, &w};
    ChartPrep   *p    = cqalloc<ChartPrep>(&q, perm, 1);
    ChartRows   *rows = cqalloc<ChartRows>(&q, &scratch, s->nlayers);
    ChartBin    *bins = cqalloc<ChartBin>(&q, &scratch, (iz)s->nlayers*CC_N);
    if (p) {
        p->spec   = s;
        p->layers = cqalloc<ChartPL>(&q, perm, s->nlayers);
    }

    iz total = 0;
    for (i32 i = 0; cqok(&q) && i<s->nlayers; i++) {
        ChartLayer *l  = s->layers + i;
        ChartPL    *pl = p->layers + p->nlayers++;
        ChartTable *t  = l->values ? l->values : table;
        pl->layer   = l;
        pl->measure = -1;
        pl->stack   = CK_NONE;
        if (!t) {
            whyset(&w, "no data");
            break;
        }
        ChartRows r = {t, 0, t->nrows};
        for (i32 x = 0; x<l->nxforms && cqok(&q); x++) {
            ChartXform *f = l->xforms + x;
            r = f->kind==CX_FILTER ? cqfilter(&q, r, f->pred) :
                f->kind==CX_FOLD   ? cqfold(&q, r, f) : cqcalc(&q, r, f);
        }
        if (!cqok(&q)) {
            break;
        }
        rows[i] = r;
        for (i32 c = 0; c < CC_N; c++) {
            pl->type[c] = chartsettle(l->enc + c, r.t);
        }
        static i32 const ends[2][2] = {{CC_X, CC_X2}, {CC_Y, CC_Y2}};
        for (i32 k = 0; k < 2; k++) {  // a time's end in numbers is a time too
            i32 *end = pl->type + ends[k][1];
            b32  num = l->enc[ends[k][1]].kind && *end==CT_QUANT;
            *end = num && pl->type[ends[k][0]]==CT_TEMPORAL ? (i32)CT_TEMPORAL : *end;
        }
        cqmarks(&q, pl, rows+i, bins + i*CC_N, &total);
    }

    if (cqok(&q) && total>CHART_MARKMAX) {
        u8  tmp[64];
        Buf b = chartstackbuf(tmp, countof(tmp));
        chartnumlabel(&b, (f64)total, 1, 0);
        whyset(&w, finish(&b), {}, " marks, past 10,000");
    } else if (cqok(&q) && !total) {
        whyset(&w, "no data");
    }

    if (cqok(&q)) {
        p->nmarks = total;
        cqkinds(p);
        for (i32 k = CSC_X; k <= CSC_Y; k++) {
            i32       li = 0;
            i32       ch = 0;
            ChartDef *d  = chartmaindef(s, k, &li, &ch);
            if (d && d->bin && (ch==CC_X || ch==CC_Y)) {
                p->sc[k].binstep = bins[li*CC_N + ch].step;
            }
        }
        for (i32 i = 0; i < p->nlayers; i++) {
            ChartPL    *pl = p->layers + i;
            ChartLayer *l  = pl->layer;
            pl->polar = l->mark.type==CM_ARC ||
                        (l->mark.type==CM_TEXT && l->enc[CC_THETA].kind);
            cqorient(p, pl);  // before cqcats: a sort's op may follow it
        }
        for (i32 k = 0; k<CSC_N && cqok(&q); k++) {
            i32 kind = p->sc[k].kind;
            if (kind==CSK_BAND || kind==CSK_POINT || kind==CSK_CATS) {
                cqcats(&q, p, k, rows, bins);
            }
        }
        for (i32 i = 0; i<p->nlayers && cqok(&q); i++) {
            ChartPL *pl = p->layers + i;
            cqseries(&q, pl);
            if (pl->polar) {
                pl->stack = CK_NONE;  // lo and hi are angles
                cqtheta(&q, pl);
            } else {
                cqstack(&q, pl);
            }
            if (pl->stack == CK_NORMALIZE) {
                p->sc[pl->measure==CC_X ? CSC_X : CSC_Y].percent = 1;
            }
        }
        for (i32 k = 0; k<CSC_N && cqok(&q); k++) {
            i32 kind = p->sc[k].kind;
            if (kind==CSK_LINEAR || kind==CSK_LOG || kind==CSK_TIME || kind==CSK_RAMP) {
                cqextent(p, k);
            }
        }
    }
    if (cqok(&q)) {
        return p;
    }
    perm->beg = save;
    *why = whystr(perm, &w);
    return 0;
}


// Laying out a scene
//
// Top to bottom: the title and subtitle, a row for the y axis's title,
// the plot with the y axis at its left, the x axis below it, and the
// legend at the right of the plot when the plot keeps 60% of the width,
// else below. Text is never rotated: long labels are cut with an
// ellipsis, those of categories below the plot when they don't fit in a
// few lines, and crowded ones thinned.

// The natural logarithm of a positive finite v: the binary exponent,
// and the series of atanh((m-1)/(m+1)) for the mantissa near 1.
static f64 chartln(f64 v)
{
    if (!(v>0 && chartfinite(v))) {
        return chartnan();
    }
    i32 e = 0;
    if (v < 2.2250738585072014e-308) {
        v *= 18014398509481984.0;  // 2^54: subnormals made normal
        e  = -54;
    }
    u64 bits;
    __builtin_memcpy(&bits, &v, 8);
    e += (i32)(bits>>52 & 0x7ff) - 1023;
    bits = (bits & (((u64)1<<52) - 1)) | (u64)1023<<52;
    f64 m;
    __builtin_memcpy(&m, &bits, 8);
    if (m > 1.4142135623730951) {
        m /= 2;
        e++;
    }
    f64 z   = (m - 1)/(m + 1);
    f64 z2  = z*z;
    f64 t   = z;
    f64 sum = z;
    for (i32 k = 3; k <= 27; k += 2) {
        t   *= z2;
        sum += t/k;
    }
    return 2*sum + e*0.6931471805599453;
}

static f64 chartlog10(f64 v)
{
    return chartln(v) * 0.4342944819032518;
}

static f32 chartf32(f64 v)  // finite, within a range f32 holds
{
    return !(v>-1e7) ? -1e7f : v>1e7 ? 1e7f : (f32)v;
}

// The chrome a spec implies before its data: what's above, below and
// left of the plot, but for the y axis's labels and the legend.
struct ChartChrome {
    f32       head;     // title and subtitle, and the gap below them
    f32       yrow;     // the row above the plot for the y axis's title
    f32       top;      // room for the top y label's upper half
    f32       xaxis;    // below the plot: ticks, labels, title
    f32       bottom;   // room for the lowest y label's lower half
    f32       plot;     // the plot's height: the spec's, else 280
    ChartDef *def[CSC_N];
    Str       xtitle;
    Str       ytitle;
    b32       xaxisshown;
    b32       yaxisshown;
};

static i32 chartlines(Str s)
{
    i32 n = s.len ? 1 : 0;
    for (iz i = 0; i < s.len; i++) {
        n += s[i] == '\n';
    }
    return n;
}

// An axis's or legend's title: its own, else its definition's.
static Str chartguidetitle(ChartDef *d)
{
    if (!d || d->guide.notitle) {
        return {};
    }
    return d->guide.title.data ? d->guide.title : d->title;
}

static ChartChrome chartchrome(ChartSpec *s, f32 u, ChartMeasure *m)
{
    ChartChrome r = {};
    for (i32 k = 0; k < CSC_N; k++) {
        r.def[k] = chartmaindef(s, k, 0, 0);
    }
    r.head  = (f32)chartlines(s->title)*m->lineh[CHART_BOLD];
    r.head += (f32)chartlines(s->subtitle)*m->lineh[CHART_TEXT];
    r.head += r.head>0 ? 8*u : 0;

    ChartDef *dx = r.def[CSC_X];
    ChartDef *dy = r.def[CSC_Y];
    r.xaxisshown = dx && !dx->guide.hide;
    r.yaxisshown = dy && !dy->guide.hide;
    r.xtitle = r.xaxisshown ? chartguidetitle(dx) : Str{};
    r.ytitle = r.yaxisshown ? chartguidetitle(dy) : Str{};
    if (r.ytitle.len) {
        r.yrow = m->lineh[CHART_TEXT] + 4*u;
    } else if (r.yaxisshown) {
        r.top = m->lineh[CHART_SMALL]/2;
    }
    if (r.xaxisshown) {
        r.xaxis = 7*u + m->lineh[CHART_SMALL];
        r.xaxis += r.xtitle.len ? 4*u + m->lineh[CHART_TEXT] : 0;
    } else if (r.yaxisshown) {
        r.bottom = m->lineh[CHART_SMALL]/2;
    }
    f64 h = s->height>0 ? s->height : 280;
    r.plot = chartf32(h*u);
    return r;
}

static f32 chartlegendrow(ChartMeasure *m, f32 u)
{
    f32 h = m->lineh[CHART_SMALL];
    return (h>10*u ? h : 10*u) + 4*u;
}

// The height a chart takes at this width, from the spec alone: its
// height (or 280 units), plus title, axes, and a legend placed below.
// The scene's height differs only by the legend's rows, labels of more
// than a line, or a height by steps.
static f32 chartheight(ChartSpec *s, f32 width, f32 unit, ChartMeasure *m)
{
    (void)width;
    f32         u = unit>0 && unit<1000 ? unit : 1;
    ChartChrome c = chartchrome(s, u, m);
    f32         h = c.head + c.yrow + c.top + c.plot + c.xaxis + c.bottom;
    ChartDef   *d = c.def[CSC_COLOR];
    if (d && d->kind==CD_FIELD && !d->guide.hide && d->guide.orient==CO_BOTTOM) {
        h += 8*u + chartlegendrow(m, u);
        h += chartguidetitle(d).len ? m->lineh[CHART_TEXT] + 4*u : 0;
    }
    return h;
}


// Positions: a scale fitted to a range, with its ticks

enum : i32 { CHART_LABLINES = 3 };  // that a label may have

struct ChartAx {
    ChartSc *sc;
    i32      kind;
    f64      lo, hi;    // after nice
    f64      llo, lhi;  // log10 of lo and hi
    f64      r0, r1;    // the range: lo at r0 (discrete: the first category)
    f64      step;      // discrete: between categories
    f64      band;      // a band's width
    f64      start;     // the first band's start, or the first point
    f64     *ticks;
    Str     *labels;
    Str     *under;     // x: CHART_LABLINES for each, its label's next lines
    i32      rows;      // x: the lines that the longest label has
    b32     *shown;     // labels shown, after thinning
    i32      nticks;
    f64      tstep;     // linear: the tick step; time: the interval's ms
    i32      tunit;     // time: CTI_* of the interval
    b32      grid;
    f64      lim0;      // x: where labels may go, from lim0 to lim1
    f64      lim1;
};

static void chartrange(ChartAx *a, f64 r0, f64 r1, f64 inner, f64 outer)
{
    if (a->sc && a->sc->tight) {
        inner = outer = 0;
    }
    a->r0 = r0;
    a->r1 = r1;
    i32 n = a->sc ? a->sc->ncats : 0;
    f64 len = r1 - r0;
    if (a->kind == CSK_BAND) {
        n = n>0 ? n : 1;
        a->step  = len / (n - inner + 2*outer);
        a->band  = a->step * (1 - inner);
        a->start = r0 + a->step*outer;
    } else if (a->kind == CSK_POINT) {
        a->step  = n>1 ? len/(n - 1 + 2*0.5) : 0;
        a->band  = 0;
        a->start = n>1 ? r0 + a->step*0.5 : r0 + len/2;
    }
}

// A continuous value's coordinate, NaN outside a log scale's domain
static f64 chartmap(ChartAx *a, f64 v)
{
    f64 t = 0;
    if (a->kind == CSK_LOG) {
        t = v>0 ? (chartlog10(v) - a->llo)/(a->lhi - a->llo) : chartnan();
    } else {
        t = (v - a->lo)/(a->hi - a->lo);
    }
    return a->r0 + t*(a->r1 - a->r0);
}

// A category's band start (or point)
static f64 chartcatpos(ChartAx *a, i32 cat)
{
    return a->start + cat*a->step;
}

// Nice ticks: steps of 1, 2 or 5 x 10^k, about count over the span.
static f64 charttickstep(f64 lo, f64 hi, i32 count)
{
    f64 raw = (hi - lo)/count;
    if (!(raw>1e-290 && chartfinite(raw))) {
        return 1;  // nothing, or too little for a power of ten
    }
    f64 base = chartpow10(chartexp10(raw));
    f64 err  = raw / base;
    f64 mul  = err>=7.0710678118654755 ? 10 : err>=3.1622776601683795 ? 5 :
               err>=1.4142135623730951 ? 2 : 1;
    return mul * base;
}

struct ChartInterval {
    i32 unit;
    i64 n;
    f64 ms;  // about
};

static ChartInterval const chartintervals[] = {
    {CTI_SECOND, 1,  1e3},    {CTI_SECOND, 5,  5e3},
    {CTI_SECOND, 15, 15e3},   {CTI_SECOND, 30, 30e3},
    {CTI_MINUTE, 1,  6e4},    {CTI_MINUTE, 5,  3e5},
    {CTI_MINUTE, 15, 9e5},    {CTI_MINUTE, 30, 1.8e6},
    {CTI_HOUR,   1,  3.6e6},  {CTI_HOUR,   3,  1.08e7},
    {CTI_HOUR,   6,  2.16e7}, {CTI_HOUR,   12, 4.32e7},
    {CTI_DAY,    1,  8.64e7}, {CTI_DAY,    2,  1.728e8},
    {CTI_DAY,    7,  6.048e8}, {CTI_DAY,   14, 1.2096e9},
    {CTI_MONTH,  1,  2.592e9}, {CTI_MONTH, 3,  7.776e9},
    {CTI_MONTH,  6,  1.5552e10},
    {CTI_YEAR,   1,  3.1536e10},
};

// The finest interval whose ticks a time format tells apart, in ms: a
// month's for %b %Y.
static f64 chartfmtfloor(Str fmt)
{
    static struct { Str dirs; f64 ms; } const units[] = {
        {"yYZ%", 3.1536e10}, {"q", 7.776e9}, {"bBm", 2.592e9}, {"UVW", 6.048e8}, {"aAdejuwx", 8.64e7},
        {"p", 4.32e7}, {"HI", 3.6e6}, {"M", 6e4}, {"csSX", 1e3}, {"fLQ", 1},
    };
    f64 r = fmt.len ? units[0].ms : 1;
    for (iz i = 0; i+1 < fmt.len; i++) {
        if (fmt[i] == '%') {
            i++;
            i += i+1<fmt.len && chartin("-_0", fmt[i]);
            for (i32 k = 0; k < countof(units); k++) {
                r = chartin(units[k].dirs, fmt[i]) && units[k].ms<r ? units[k].ms : r;
            }
        }
    }
    return r;
}

// The least of a time unit's intervals: a time axis never ticks finer
// than its values.
static i32 chartunitfloor(i32 unit)
{
    switch (unit) {
    case CU_YEAR:                return CTI_YEAR;
    case CU_YEARMONTH:
    case CU_MONTH:               return CTI_MONTH;
    case CU_YEARMONTHDATE:
    case CU_DATE:
    case CU_DAY:                 return CTI_DAY;
    case CU_YEARMONTHDATEHOURS:
    case CU_HOURS:               return CTI_HOUR;
    }
    return CTI_MS;
}

// Ticks along a time axis by the kth of those intervals, or before the
// first by milliseconds, and past the last by a nice number of years: about
// count of them. Into ticks, at most max.
static i32 charttimestep(ChartAx *a, i32 k, i32 count, f64 *ticks, i32 max)
{
    f64 lo   = a->lo;
    f64 hi   = a->hi;
    b32 past = k == countof(chartintervals);
    i32 n    = 0;
    if (k < 0) {
        a->tunit = CTI_MS;
        a->tstep = charttickstep(lo, hi, count);
        a->tstep = a->tstep>1 ? a->tstep : 1;
        f64 k0 = chartceil(lo/a->tstep);
        for (i32 i = 0; n<max && (k0+i)*a->tstep<=hi; i++) {
            ticks[n++] = (k0 + i) * a->tstep;
        }
        return n;
    } else if (past) {
        f64 years = charttickstep(0, (hi - lo)/3.15576e10, count);
        i64 by    = years<1 ? 1 : years>1e6 ? 1000000 : (i64)years;
        a->tunit = CTI_YEAR;
        a->tstep = (f64)by * 3.15576e10;
        i64 y = civil((i64)lo).year;
        y = (i64)chartceil((f64)y/(f64)by) * by;
        for (; n < max; y += by) {
            f64 t = (f64)(epochdays(y, 1, 1) * 86400000);
            if (t > hi) break;
            if (t >= lo) ticks[n++] = t;
        }
        return n;
    }

    ChartInterval iv = chartintervals[k];
    a->tunit = iv.unit;
    a->tstep = iv.ms;
    if (iv.unit < CTI_MONTH) {
        f64 step = iv.ms;
        f64 off  = iv.unit==CTI_DAY && iv.n%7==0 ? 3*8.64e7 : 0;  // 1970's first Sunday
        f64 k0   = chartceil((lo - off)/step);
        for (i32 i = 0; n<max && (k0+i)*step+off<=hi; i++) {
            ticks[n++] = (k0 + i)*step + off;
        }
        return n;
    }
    Civil c = civil((i64)lo);
    i64   y = c.year;
    i64   m = iv.unit==CTI_YEAR ? 1 : c.month - (c.month-1)%iv.n;
    for (; n < max;) {
        f64 t = (f64)(epochdays(y, m, 1) * 86400000);
        if (t > hi) break;
        if (t >= lo) ticks[n++] = t;
        if (iv.unit == CTI_YEAR) {
            y++;
        } else {
            m += iv.n;
            y += (m - 1)/12;
            m  = (m - 1)%12 + 1;
        }
    }
    return n;
}

// Ticks along a time axis, about count of them, but two at least if there
// can be. None are finer than the axis's format shows, or than all of its
// values are: months' firsts have a tick each, not every two weeks. One is
// where the format can't tell any two apart.
static i32 charttimeticks(ChartAx *a, i32 count, f64 *ticks, i32 max)
{
    ChartInterval const *iv = chartintervals;
    i32 end   = countof(chartintervals);
    f64 want  = (a->hi - a->lo)/count;
    f64 shown = a->sc->def ? chartfmtfloor(a->sc->def->guide.format) : 1;
    i32 unit  = chartunitfloor(a->sc->unit);
    unit = a->sc->whole>unit ? a->sc->whole : unit;
    i32 least = unit==CTI_MS && shown<iv[0].ms ? -1 : 0;
    for (; least>=0 && (iv[least].unit<unit || iv[least].ms<shown); least++) {}

    // Of the intervals around the one wanted the nearer by its ratio to
    // it, as d3 has it, so that a few ticks more than count are possible
    i32 k = 0;
    for (; k<end && iv[k].ms<=want; k++) {}
    k -= !k || (k<end && want*want<iv[k-1].ms*iv[k].ms);
    k  = k<least ? least : k;
    i32 n = charttimestep(a, k, count, ticks, max);
    for (i32 i = 2; n<2 && k==end && i<=8; i *= 2) {  // many years, but a rounder number of them
        n = charttimestep(a, k, count*i, ticks, max);
    }
    for (; n<2 && k>least;) {
        n = charttimestep(a, --k, count, ticks, max);
    }
    for (; !n && k>=0;) {
        n = charttimestep(a, --k, count, ticks, max) > 0;
    }
    return n;
}

// A time tick's label: by its interval, with the larger unit at its
// boundaries, as d3's multi-scale format does.
static Str charttickfmt(ChartAx *a, f64 t)
{
    switch (a->sc->unit) {
    case CU_MONTH:
    case CU_DATE:
    case CU_DAY:
    case CU_HOURS:
        return charttuformat(a->sc->unit);  // their year is no one's
    }
    i64   ms = (i64)t;
    Civil c  = civil(ms);
    switch (a->tunit) {
    case CTI_MS:     return c.sec || ms%1000 ? Str(":%S.%L") : Str("%H:%M");
    case CTI_SECOND: return c.sec ? Str(":%S") : Str("%H:%M");
    case CTI_MINUTE: return "%H:%M";
    case CTI_HOUR:   return c.hour || c.min ? Str("%H:%M") : Str("%b %d");
    case CTI_DAY:    return "%b %d";
    case CTI_MONTH:  return c.month==1 ? Str("%Y") : Str("%b");
    }
    return "%Y";
}


// The scene builder

struct ChartBuild {
    Arena        *perm;
    ChartMeasure *m;
    f32           u;
    ChartItem    *items;
    iz            len;
    iz            cap;
    ChartHit     *hits;
    iz            nhits;
    iz            hcap;
    ChartItem     spare;  // what an item past cap goes to
    ChartHit      sparehit;
    b32           full;
    f64           px0, py0, px1, py1;
    f64           w;      // the chart's width, before a legend widens it
};

static ChartPaint chartpaint(i32 kind, i32 index = 0)
{
    ChartPaint r = {};
    r.kind    = kind;
    r.index   = index;
    r.opacity = 1;
    return r;
}

static ChartItem *csitem(ChartBuild *b, i32 kind, ChartPaint paint)
{
    ChartItem *r = &b->spare;
    if (b->len < b->cap) {
        r = b->items + b->len++;
    } else {
        b->full = 1;
    }
    *r = {};
    r->kind  = kind;
    r->paint = paint;
    return r;
}

static i32 csindex(ChartBuild *b, ChartItem *it)
{
    return it==&b->spare ? -1 : (i32)(it - b->items);
}

static ChartHit *cshit(ChartBuild *b, i32 kind, i32 item)
{
    ChartHit *r = &b->sparehit;
    if (b->nhits < b->hcap) {
        r = b->hits + b->nhits++;
    } else {
        b->full = 1;
    }
    *r = {};
    r->kind = kind;
    r->item = item;
    return r;
}

static ChartItem *cssegment(ChartBuild *b, ChartPaint p, f64 x0, f64 y0, f64 x1, f64 y1, f32 w)
{
    ChartItem *it = csitem(b, CI_SEGMENT, p);
    it->x0     = chartf32(x0);
    it->y0     = chartf32(y0);
    it->x1     = chartf32(x1);
    it->y1     = chartf32(y1);
    it->stroke = w;
    return it;
}

static f32 cswidth(ChartBuild *b, i32 font, Str s, f32 scale = 1)
{
    f32 w = s.len ? b->m->width(b->m->ctx, font, scale, s) : 0;
    return w>0 && w<1e7f ? w : 0;
}

static ChartItem *cstext(ChartBuild *b, ChartPaint p, Str s, i32 font, f64 x, f64 y, i32 align, i32 base)
{
    ChartItem *it = csitem(b, CI_TEXT, p);
    it->text     = s;
    it->font     = font;
    it->x0       = chartf32(x);
    it->y0       = chartf32(y);
    it->align    = align;
    it->baseline = base;
    return it;
}

// A Buf of n bytes at the end of perm, which the formats meant for it
// never outgrow; ok 0 (and full) when perm hasn't the room.
struct ChartTextBuf {
    Buf b;
    b32 ok;
};

static ChartTextBuf csbuf(ChartBuild *b, iz n)
{
    ChartTextBuf r = {};
    u8 *p = chartalloc<u8>(b->perm, n);
    if (!p) {
        b->full = 1;
        return r;
    }
    r.b.data = p;
    r.b.cap  = n;
    r.b.a    = b->perm;
    r.ok     = 1;
    return r;
}

// The text made, its unused room given back.
static Str csdone(ChartBuild *b, ChartTextBuf *t)
{
    if ((byte *)(t->b.data + t->b.cap) == b->perm->beg) {
        b->perm->beg = (byte *)(t->b.data + t->b.len);
    }
    return finish(&t->b);
}

// The most a value's text takes in a format
static iz chartvalbound(Str fmt)
{
    return fmt.len*32 + 320;
}

static Str chartdayfmt(f64 v)
{
    f64 ms = v - chartfloor(v/86400000)*86400000;
    return ms == 0                          ? Str("%b %d, %Y")          :
           ms - chartfloor(ms/60000)*60000 == 0 ? Str("%b %d, %Y %H:%M")    :
           ms - chartfloor(ms/1000)*1000 == 0   ? Str("%b %d, %Y %H:%M:%S") : Str("%b %d, %Y %H:%M:%S.%L");
}

// v in a format the spec gave (fmt, as a time or a number by ftype, else
// by type), else as tips show it: times by their unit, else a day, and
// numbers in full.
static void chartfmtval(Buf *b, Str fmt, i32 ftype, i32 type, i32 unit, f64 v)
{
    if (chartisnan(v)) {
        print(b, "null");
        return;
    }
    b32 time = ftype==CT_TEMPORAL || (ftype!=CT_QUANT && type==CT_TEMPORAL);
    if (fmt.len) {
        ChartNumFmt f = chartnumfmt(fmt);
        if (time) {
            chartfmttime(b, fmt, v);
        } else if (f.ok) {
            chartfmtnum(b, &f, v);
        } else {
            chartnumlabel(b, v, 0, 0);
        }
    } else if (time) {
        chartfmttime(b, unit ? charttuformat(unit) : chartdayfmt(v), v);
    } else {
        chartnumlabel(b, v, 0, 0);
    }
}

// s cut to fit limit in font, with an ellipsis: a prefix of whole code
// points and numbers (part of one would be another), in perm, or "…" alone.
static Str cscut(ChartBuild *b, i32 font, Str s, f32 limit)
{
    if (cswidth(b, font, s) <= limit) {
        return s;
    }
    Str dots = "…";
    f32 room = limit - cswidth(b, font, dots);
    iz  lo   = 0;  // a code point boundary that fits
    iz  hi   = s.len;
    while (lo < hi) {
        iz mid = lo + (hi - lo + 1)/2;
        for (; mid<s.len && (s[mid]&0xc0)==0x80; mid++) {}
        if (mid>hi || mid==lo) {
            break;
        }
        if (cswidth(b, font, takehead(s, mid)) <= room) {
            lo = mid;
        } else {
            hi = mid - 1;
            for (; hi>lo && hi<s.len && (s[hi]&0xc0)==0x80; hi--) {}
        }
    }
    for (; lo>0 && lo<s.len && (s[lo]&0xc0)==0x80; lo--) {}
    b32 unit = lo>0 && lo<s.len && digit(s[lo-1]) && (letter(s[lo]) || s[lo]=='%');
    for (lo -= unit; lo>0 && innumber(s, lo); lo--) {}
    for (; lo>0 && (s[lo-1]==' ' || s[lo-1]=='\n'); lo--) {}
    u8 *p = chartalloc<u8>(b->perm, lo + dots.len);
    if (!p) {
        b->full = 1;
        return dots;
    }
    copybytes(p, s.data, lo);
    copybytes(p+lo, dots.data, dots.len);
    return {p, lo + dots.len};
}

// A tick's label in perm
static Str cslabel(ChartBuild *b, ChartAx *a, f64 v)
{
    ChartDef    *d   = a->sc->def;
    Str          fmt = d->guide.format;
    ChartTextBuf t   = csbuf(b, chartvalbound(fmt));
    if (!t.ok) {
        return {};
    }
    b32 time = a->kind==CSK_TIME;
    if (fmt.len) {
        i32 ft = d->guide.formattype ? d->guide.formattype : time ? CT_TEMPORAL : CT_QUANT;
        chartfmtval(&t.b, fmt, ft, a->sc->type, 0, v);
    } else if (time) {
        chartfmttime(&t.b, charttickfmt(a, v), v);
    } else {
        f64 mag = __builtin_fabs(a->lo)>__builtin_fabs(a->hi) ? a->lo : a->hi;
        if (a->sc->percent) {
            chartnumlabel(&t.b, v*100, a->tstep*100, 0);
            putbyte(&t.b, '%');
        } else if (a->kind == CSK_LOG) {
            chartnumlabel(&t.b, v, 0, mag<1e27 ? v : mag);  // not 100 as 0.0001M
        } else {
            chartnumlabel(&t.b, v, a->tstep, mag);
        }
    }
    return csdone(b, &t);
}

// The step between a linear axis's ticks: a nice one for about count of them,
// but no less than the axis says.
static f64 csstep(ChartAx *a, i32 count)
{
    f64 step  = charttickstep(a->lo, a->hi, count);
    f64 least = a->sc->def ? a->sc->def->guide.tickminstep : 0;
    return step<least ? least : step;
}

// A continuous scale's ticks for a range of len units, about one per
// per units: its domain made longer for its padding, and nice, the ticks,
// and their labels.
static void csfit(ChartBuild *b, ChartAx *a, ChartSc *sc, f64 len, f64 per)
{
    i32 const MAXTICKS = 200;
    a->sc   = sc;
    a->kind = sc->kind;
    a->lo   = sc->lo;
    a->hi   = sc->hi;
    // The grid is the axis's: none when it is hidden (axis null)
    b32 shown = sc->def && !sc->def->guide.hide;
    a->grid = shown && sc->def->guide.grid!=0;
    i32 count = (i32)chartclampf(len/per, 2, 50);

    if (a->kind==CSK_BAND || a->kind==CSK_POINT) {
        a->grid   = shown && sc->def->guide.grid==1;
        a->nticks = sc->ncats;
        a->labels = sc->cats;
        a->ticks  = chartalloc<f64>(b->perm, sc->ncats);
        a->shown  = chartalloc<b32>(b->perm, sc->ncats);
        if (!a->ticks || !a->shown) {
            b->full   = 1;
            a->nticks = 0;
            return;
        }
        for (i32 i = 0; i < sc->ncats; i++) {
            a->ticks[i] = i;
            a->shown[i] = 1;
        }
        return;
    }

    b32 pads = sc->def && a->kind!=CSK_LOG;
    f64 pad  = pads ? chartclampf(sc->def->scale.padding*b->u, 0, len/4) : 0;
    f64 more = (a->hi - a->lo)*pad/(len - pad*(!sc->kept[0] + !sc->kept[1]));
    a->lo -= sc->kept[0] ? 0 : more;
    a->hi += sc->kept[1] ? 0 : more;

    a->ticks  = chartalloc<f64>(b->perm, MAXTICKS);
    a->labels = chartalloc<Str>(b->perm, MAXTICKS);
    a->shown  = chartalloc<b32>(b->perm, MAXTICKS);
    if (!a->ticks || !a->labels || !a->shown) {
        b->full = 1;
        return;
    }
    i32 n = 0;
    if (a->kind == CSK_LOG) {
        if (sc->nice) {
            a->lo = chartpow10(chartexp10(a->lo));
            i32 e = chartexp10(a->hi);
            a->hi = chartpow10(e) < a->hi ? chartpow10(e+1) : chartpow10(e);
        }
        a->llo = chartlog10(a->lo);
        a->lhi = chartlog10(a->hi);
        i32 e0 = chartexp10(a->lo);
        i32 e1 = chartexp10(a->hi);
        b32 few = e1 - e0 < 3;
        i32 k   = few ? 1 : (e1 - e0 + 1 + count - 1)/count;
        for (i32 e = e0; e<=e1 && n<MAXTICKS; e += k) {
            static f64 const muls[] = {1, 2, 5};
            for (i32 j = 0; j<(few ? 3 : 1) && n<MAXTICKS; j++) {
                f64 v = muls[j] * chartpow10(e);
                if (v>=a->lo*(1-1e-12) && v<=a->hi*(1+1e-12)) {
                    a->ticks[n++] = v;
                }
            }
        }
    } else if (a->kind == CSK_TIME) {
        if (sc->nice) {
            f64 day = 86400000;
            a->lo = chartfloor(a->lo/day) * day;
            a->hi = chartceil(a->hi/day) * day;
            a->hi = a->hi>a->lo ? a->hi : a->lo + day;
        }
        n = charttimeticks(a, count, a->ticks, MAXTICKS);
    } else {
        for (i32 i = 0; i<2 && sc->nice; i++) {
            f64 step = csstep(a, count);
            f64 lo   = chartfloor(a->lo/step) * step;
            f64 hi   = chartceil(a->hi/step) * step;
            if (chartfinite(lo) && chartfinite(hi) && lo<hi) {
                a->lo = lo;
                a->hi = hi;
            }
        }
        a->tstep = csstep(a, count);
        f64 bin  = sc->binstep;
        if (bin>0 && chartfinite(bin)) {
            // On bins' boundaries: steps of 1, 2, 5, 10, 20, ... bins
            for (i32 i = 0; (a->hi - a->lo)/bin>count && i<64; i++) {
                bin *= i%3==1 ? 2.5 : 2;
            }
            a->tstep = chartfinite(bin) ? bin : a->tstep;
        }
        f64 all  = (a->hi - a->lo)/a->tstep;  // in steps, of which one may be far longer
        f64 off  = 1e-9*(all<1 ? all : 1);     // how far past an end a tick may be
        f64 k0   = chartceil(a->lo/a->tstep - off);
        f64 k1   = chartfloor(a->hi/a->tstep + off);
        if (!(k1-k0 < MAXTICKS && k1-k0 >= -1)) {
            a->ticks[n++] = a->lo;
            a->ticks[n++] = a->hi;
        } else {
            // Counted, since past 2^53 a float k++ may not move
            for (i32 i = 0; i<=(i32)(k1-k0) && n<MAXTICKS; i++) {
                f64 v = (k0 + i) * a->tstep;
                a->ticks[n++] = __builtin_fabs(v)<a->tstep*1e-9 ? 0 : v;
            }
        }
    }
    a->nticks = n;
    for (i32 i = 0; i < n; i++) {
        a->labels[i] = cslabel(b, a, a->ticks[i]);
        a->shown[i]  = 1;
    }
}

// A tick's coordinate: a category's center, or a value's place.
static f64 chartickpos(ChartAx *a, i32 i)
{
    if (a->kind==CSK_BAND || a->kind==CSK_POINT) {
        return chartcatpos(a, i) + a->band/2;
    }
    return chartmap(a, a->ticks[i]);
}

// A label's alignment on the x axis: centered on its tick, but flush
// with the chart's side it would cross.
static i32 chartxalign(ChartAx *a, f64 x, f32 w)
{
    if (a->kind==CSK_BAND || a->kind==CSK_POINT) {
        return CA_CENTER;
    }
    return x-w/2<a->lim0 ? CA_LEFT : x+w/2>a->lim1 ? CA_RIGHT : CA_CENTER;
}

// How wide a label at x can be, placed so: 2/3 of the room at least, but for
// one that is centered anyway.
static f64 chartxroom(ChartAx *a, f64 x)
{
    f64 lo   = x - a->lim0;
    f64 hi   = a->lim1 - x;
    f64 mid  = 2*(lo<hi ? lo : hi);
    f64 side = lo>hi ? lo : hi;
    return mid>side || a->kind==CSK_BAND || a->kind==CSK_POINT ? mid : side;
}

// Thin labels so that none overlap: every kth shown, k doubling.
static void csthin(ChartBuild *b, ChartAx *a, b32 horiz, f32 *w)
{
    f32 gap  = horiz ? 6*b->u : 2*b->u;
    f32 tall = b->m->lineh[CHART_SMALL];
    for (i32 k = 1;; k *= 2) {  // to the first one alone
        b32 ok   = 1;
        f64 prev = 0;   // where the last one is,
        f64 end  = 0;   // or from there to here
        i32 last = -1;
        for (i32 i = 0; i < a->nticks; i += k) {
            f64 x  = chartickpos(a, i);
            i32 al = horiz ? chartxalign(a, x, w[i]) : CA_CENTER;
            f64 lo = al==CA_LEFT ? x : al==CA_RIGHT ? x - w[i] : x - w[i]/2;
            f64 far = __builtin_fabs(x - prev) + 0.01*b->u;  // rows as high as that may be a bit less
            b32 near = horiz ? lo<end+gap && prev<lo+w[i]+gap : far<tall+gap;  // on either side
            if (last>=0 && near) {
                ok = 0;
                break;
            }
            prev = horiz ? lo : x;
            end  = lo + w[i];
            last = i;
        }
        for (i32 i = 0; i < a->nticks; i++) {
            a->shown[i] = i%k == 0;
        }
        if (ok) {
            return;
        }
    }
}

// A layer's opacity, times part's (fill or stroke opacity, -1 for none).
static f32 chartopacity(ChartPL *pl, f64 part)
{
    ChartLayer *l = pl->layer;
    f64         o = l->mark.opacity;
    if (l->enc[CC_OPACITY].kind == CD_VALUE) {
        o = l->enc[CC_OPACITY].lit.num;
    }
    if (!(o >= 0)) {
        i32 t = l->mark.type;
        o = t==CM_POINT || t==CM_CIRCLE || t==CM_SQUARE ? 0.7 : 1;
    }
    o *= part>=0 ? part : 1;
    return (f32)chartclampf(o, 0, 1);
}

// A mark's paint: its color channel's, else the mark's color, else the
// first series' (text: the text's).
static ChartPaint chartmarkpaint(ChartPrep *p, ChartPL *pl, ChartMk *m)
{
    ChartLayer *l  = pl->layer;
    ChartDef   *d  = l->enc + CC_COLOR;
    ChartSc    *sc = p->sc + CSC_COLOR;
    ChartPaint  r  = chartpaint(l->mark.type==CM_TEXT ? CP_TEXT : CP_SERIES);
    if (d->kind==CD_VALUE && d->hasrgb) {
        r = chartpaint(CP_RGB);
        r.rgb = d->rgb;
    } else if (d->kind && sc->kind==CSK_CATS && m->cat[CC_COLOR]>=0) {
        i32 c = m->cat[CC_COLOR];
        r = chartpaint(CP_SERIES, c);
        if (sc->def->scale.nrange) {
            r = chartpaint(CP_RGB);
            r.rgb = sc->def->scale.range[c % sc->def->scale.nrange];
        }
    } else if (d->kind && sc->kind==CSK_RAMP && !chartisnan(m->v[CC_COLOR])) {
        r   = chartpaint(CP_RAMP);
        r.t = (f32)chartclampf((m->v[CC_COLOR] - sc->lo)/(sc->hi - sc->lo), 0, 1);
    } else if (l->mark.hasrgb) {
        r = chartpaint(CP_RGB);
        r.rgb = l->mark.rgb;
    }
    r.opacity = chartopacity(pl, l->mark.fills ? l->mark.fillopacity : l->mark.strokeopacity);
    return r;
}

// The paint of a filled mark's outline: its stroke
static ChartPaint chartstrokepaint(ChartPL *pl)
{
    ChartPaint r = chartpaint(pl->layer->mark.strokekind);
    r.rgb     = pl->layer->mark.stroke;
    r.opacity = chartopacity(pl, pl->layer->mark.strokeopacity);
    return r;
}


// Marks

struct ChartScn {
    ChartBuild *b;
    ChartPrep  *p;
    ChartAx     ax[2];    // x, y
    ChartAx     off[2];   // xOffset within an x band, yOffset within a y band
    f32         u;
    f64         cx, cy;   // arcs' center: the plot's
    f64         rad;      // the most an arc's radius may be
    f64         ring;     // where text by theta goes by default
    f64         outer;    // the arcs' largest radius, as the spec has it
    f64         scale;    // what radii are scaled by, to fit the plot or fill it
};

// Where a mark lies along an axis (0 x, 1 y): from a to b (equal for a
// point), whole for a mark without that channel. ok 0 when it can't be
// placed.
struct ChartPlace {
    f64 a, b;
    b32 band;   // a discrete band, or a span
    b32 whole;
    b32 ok;
};

// The place of a constant: units from the plot's left or top, or else its
// other side, "width" or "height".
static f64 csconstant(ChartScn *s, ChartLit l, i32 axis)
{
    f64 beg = axis ? s->b->py0 : s->b->px0;
    f64 end = axis ? s->b->py1 : s->b->px1;
    return l.str==(axis ? Str("height") : Str("width")) ? end : beg + l.num*s->u;
}

static ChartPlace csplace(ChartScn *s, ChartPL *pl, ChartMk *m, i32 axis)
{
    ChartPlace r    = {};
    ChartAx   *a    = s->ax + axis;
    i32        c    = axis ? CC_Y : CC_X;
    i32        c2   = axis ? CC_Y2 : CC_X2;
    ChartDef  *d    = pl->layer->enc + c;
    ChartDef  *e    = pl->layer->enc + c2;
    i32        type = pl->layer->mark.type;
    if (!d->kind) {
        r.a     = a->r0;
        r.b     = a->r1;
        r.whole = 1;
        r.ok    = 1;
        return r;
    } else if (d->kind == CD_VALUE) {
        b32 ends = type==CM_BAR || type==CM_RECT || type==CM_RULE || type==CM_AREA;
        b32 cont = a->kind==CSK_LINEAR || a->kind==CSK_LOG || a->kind==CSK_TIME;
        b32 to   = type==CM_RECT && cont && chartfinite(m->v[c2]);  // a value
        r.band = to || (ends && e->kind==CD_VALUE);  // or a constant
        r.a    = csconstant(s, d->lit, axis);
        r.b    = to ? chartmap(a, m->v[c2]) : r.band ? csconstant(s, e->lit, axis) : r.a;
        r.ok   = chartfinite(r.a) && chartfinite(r.b);
        return r;
    }

    if (a->kind==CSK_BAND || a->kind==CSK_POINT) {
        i32 cat = m->cat[c];
        if (cat < 0) {
            return r;
        }
        r.a = chartcatpos(a, cat);
        r.b = r.a + a->band;
        ChartAx *off = s->off + axis;
        i32      co  = axis ? CC_YOFFSET : CC_XOFFSET;
        if (off->kind==CSK_BAND && pl->layer->enc[co].kind) {
            i32 k = m->cat[co];
            if (k < 0) {
                return r;
            }
            chartrange(off, r.a, r.b, 0, 0);
            r.a = chartcatpos(off, k);
            r.b = r.a + off->band;
        }
        r.band = a->kind == CSK_BAND;
        r.ok   = 1;
        return r;
    }

    f64 v = m->v[c];
    if (!chartfinite(v)) {
        return r;
    }
    r.a = chartmap(a, v);
    r.b = r.a;
    f64 v2 = m->v[c2];
    if (type==CM_RECT && e->kind==CD_VALUE) {  // bars have a base for that
        r.b    = csconstant(s, e->lit, axis);
        r.band = 1;
    } else if (chartfinite(v2) && type!=CM_RULE) {
        r.b    = chartmap(a, v2);
        r.band = 1;
    }
    r.ok = chartfinite(r.a) && chartfinite(r.b);
    return r;
}

// The baseline bars and areas grow from: zero, or the domain's end
// nearest it.
static f64 csbase(ChartAx *a)
{
    if (a->kind == CSK_LOG) {
        return a->r0;
    }
    f64 lo = a->lo<a->hi ? a->lo : a->hi;
    f64 hi = a->lo<a->hi ? a->hi : a->lo;
    return chartmap(a, chartclampf(0, lo, hi));
}

static f64 csmeasure(ChartScn *s, ChartPL *pl, f64 v)
{
    return chartmap(s->ax + (pl->measure==CC_Y), v);
}

// The thickness of bars on a continuous axis: most of the least gap
// between their places, within 1 and 20 units.
static b32 chartf64less(f64 *a, f64 *b)
{
    return *a < *b;
}

static f64 csthick(ChartScn *s, ChartPL *pl, Arena scratch, i32 axis)
{
    f64 *x = chartalloc<f64>(&scratch, pl->n);
    if (!x || !fits(&scratch, (pl->n+1)*8 + 64)) {
        return 5*s->u;
    }
    iz n = 0;
    for (iz i = 0; i < pl->n; i++) {
        ChartPlace pc = csplace(s, pl, pl->mk+i, axis);
        if (pc.ok && !pc.whole) x[n++] = pc.a;
    }
    sort(x, n, chartf64less, scratch);
    f64 gap = 0;
    for (iz i = 1; i < n; i++) {
        f64 d = x[i] - x[i-1];
        gap = d>0.5*s->u && (gap==0 || d<gap) ? d : gap;
    }
    f64 w = gap!=0 ? gap*0.8 : 20*s->u;
    return chartclampf(w, s->u, 20*s->u);
}

static f64 csmin(f64 a, f64 b) { return a<b ? a : b; }
static f64 csmax(f64 a, f64 b) { return a>b ? a : b; }

static f64 chartsizeof(ChartPL *pl, f64 dflt)
{
    ChartLayer *l = pl->layer;
    f64 v = l->enc[CC_SIZE].kind==CD_VALUE ? l->enc[CC_SIZE].lit.num : l->mark.size;
    return v>=0 && v<1e6 ? v : dflt;
}

static f32 chartstrokeof(ChartPL *pl, f64 dflt, f32 u)
{
    f64 w = pl->layer->mark.strokewidth;
    w = w>=0 && w<100 ? w : dflt;
    return chartf32(w*u);
}

// The width of a filled mark's outline, 0 for none
static f32 csoutline(ChartScn *s, ChartPL *pl)
{
    return pl->layer->mark.hasstroke ? chartstrokeof(pl, 1, s->u) : 0;
}

// A rect clipped to the plot, with its outline and hit. 0 when nothing
// is left.
static b32 csrect(ChartScn *s, ChartPL *pl, ChartMk *m, f64 x0, f64 y0, f64 x1, f64 y1, Str tip)
{
    ChartBuild *b = s->b;
    f64 l = chartclampf(csmin(x0, x1), b->px0, b->px1);
    f64 r = chartclampf(csmax(x0, x1), b->px0, b->px1);
    f64 t = chartclampf(csmin(y0, y1), b->py0, b->py1);
    f64 d = chartclampf(csmax(y0, y1), b->py0, b->py1);
    if (!(r > l || d > t)) {
        return 0;
    }
    ChartItem *it = csitem(b, CI_RECT, chartmarkpaint(s->p, pl, m));
    it->x0   = chartf32(l);
    it->y0   = chartf32(t);
    it->x1   = chartf32(r);
    it->y1   = chartf32(d);
    it->clip = 1;
    i32 index = csindex(b, it);
    f32 w     = csoutline(s, pl);
    if (w > 0) {
        // The bar's own edges, which the plot clips: a side past the
        // plot is far enough out that its stroke is all clipped
        f64 pad = 2*w + 2*s->u;
        ChartItem *o = csitem(b, CI_RECT, chartstrokepaint(pl));
        o->x0     = chartf32(chartclampf(csmin(x0, x1), b->px0-pad, b->px1+pad));
        o->y0     = chartf32(chartclampf(csmin(y0, y1), b->py0-pad, b->py1+pad));
        o->x1     = chartf32(chartclampf(csmax(x0, x1), b->px0-pad, b->px1+pad));
        o->y1     = chartf32(chartclampf(csmax(y0, y1), b->py0-pad, b->py1+pad));
        o->stroke = w;
        o->clip   = 1;
    }
    if (tip.len) {
        ChartHit *h = cshit(b, CH_BOX, index);
        h->x0  = it->x0;
        h->y0  = it->y0;
        h->x1  = it->x1;
        h->y1  = it->y1;
        h->tip = tip;
    }
    return 1;
}

enum : i32 { CHART_TIPS = 10 };

// The channels a tip lists, in order: a category before what it has, so
// either from left to right or from the top down
static i32 const charttipchans[2][CHART_TIPS] = {
    {CC_X, CC_Y, CC_X2, CC_Y2, CC_XOFFSET, CC_YOFFSET, CC_COLOR, CC_THETA, CC_TEXT, CC_DETAIL},
    {CC_Y, CC_X, CC_Y2, CC_X2, CC_XOFFSET, CC_YOFFSET, CC_COLOR, CC_THETA, CC_TEXT, CC_DETAIL},
};

static b32 chartsamedef(ChartDef *a, ChartDef *b)
{
    return a->field==b->field && a->aggregate==b->aggregate &&
           a->timeunit==b->timeunit && a->bin==b->bin;
}

static b32 csblank(Str s)  // nothing of it is seen
{
    b32 r = 1;
    for (iz i = 0; i<s.len && r;) {
        i32 c = utf8decode(s, &i);
        r = c<=' ' || (c>=0x2060 && c<=0x2063);  // diagram.cpp tells names apart by those
    }
    return r;
}

// A mark's tip: "title: value" for each field it encodes, but for a category
// without a name.
static Str cstip(ChartScn *s, ChartPL *pl, ChartMk *m)
{
    ChartBuild *b = s->b;
    ChartLayer *l = pl->layer;
    b32 down = chartdiscrete(pl->type[CC_Y]) && !chartdiscrete(pl->type[CC_X]);
    i32 const *chans = charttipchans[down];
    iz need = 0;
    for (i32 i = 0; i < CHART_TIPS; i++) {
        ChartDef *d = l->enc + chans[i];
        if (d->kind == CD_FIELD) {
            i32 sc = chartscof(chans[i]);
            i32 cat = m->cat[chans[i]];
            iz  lab = sc>=0 && cat>=0 && cat<s->p->sc[sc].ncats ? s->p->sc[sc].cats[cat].len : 0;
            need += d->title.len + d->name.len + m->s[chans[i]].len + lab +
                    2*chartvalbound(d->format) + 16;
        }
    }
    if (!need || l->mark.notip) {
        return {};
    }
    ChartTextBuf t = csbuf(b, need);
    if (!t.ok) {
        return {};
    }
    i32 shown = 0;
    for (i32 i = 0; i < CHART_TIPS; i++) {
        i32       c = chans[i];
        ChartDef *d = l->enc + c;
        if (d->kind != CD_FIELD) {
            continue;
        }
        b32 dup = 0;
        for (i32 j = 0; j < i; j++) {
            ChartDef *e = l->enc + chans[j];
            dup |= e->kind==CD_FIELD && chartsamedef(d, e);
        }
        i32      sc  = chartscof(c);
        i32      cat = m->cat[c];
        ChartSc *x   = sc>=0 ? s->p->sc + sc : 0;
        b32      bin = d->bin && (c==CC_X || c==CC_Y) && pl->span[c==CC_Y];
        x = x && cat>=0 && cat<x->ncats && !d->format.len ? x : 0;
        if (dup || (x && csblank(x->cats[cat]))) {
            continue;
        }
        if (shown++) putbyte(&t.b, '\n');
        print(&t.b, d->title.len ? d->title : d->name);
        print(&t.b, ": ");
        if (x) {
            print(&t.b, x->cats[cat]);
        } else if (chartdiscrete(pl->type[c]) && m->s[c].data && !d->format.len) {
            print(&t.b, m->s[c]);
        } else {
            chartfmtval(&t.b, d->format, d->formattype, pl->type[c], d->timeunit, m->v[c]);
            if (bin) {
                print(&t.b, " – ");
                chartfmtval(&t.b, d->format, d->formattype, pl->type[c], 0, m->v[c==CC_X ? CC_X2 : CC_Y2]);
            }
        }
    }
    return csdone(b, &t);
}

// Whether a place is in the plot, its sides included. What is there is drawn
// whole, though a part of it may be past them.
static b32 csinplot(ChartBuild *b, f64 x, f64 y)
{
    f64 e = b->u/100;
    return x>=b->px0-e && x<=b->px1+e && y>=b->py0-e && y<=b->py1+e;
}

// Points, circles and squares, and the points on lines.
static i32 cspoint(ChartScn *s, ChartPL *pl, ChartMk *m, f64 x, f64 y, i32 type, b32 filled, Str tip)
{
    ChartBuild *b    = s->b;
    f64         size = chartsizeof(pl, 30);
    i32         kind = type==CM_SQUARE ? CI_SQUARE : CI_CIRCLE;
    ChartPaint  p    = chartmarkpaint(s->p, pl, m);
    ChartMark  *k    = &pl->layer->mark;
    b32         clip = !csinplot(b, x, y);
    f64 r = kind==CI_SQUARE ? pdfsqrt(size)/2 : pdfsqrt(size/3.141592653589793);
    if (!filled && k->hasfill && k->fill>>24) {  // transparent: none
        ChartPaint f = chartpaint(CP_RGB);
        f.rgb     = k->fill;
        f.opacity = chartopacity(pl, k->fillopacity);
        ChartItem *in = csitem(b, kind, f);  // its inside, under its ring
        in->x0   = chartf32(x);
        in->y0   = chartf32(y);
        in->r1   = chartf32(r*s->u);
        in->clip = clip;
    }
    ChartItem *it = csitem(b, kind, p);
    it->x0     = chartf32(x);
    it->y0     = chartf32(y);
    it->r1     = chartf32(r*s->u);
    it->stroke = filled ? 0 : chartstrokeof(pl, 2, s->u);
    it->clip   = clip;
    i32 index = csindex(b, it);
    f32 w     = filled ? csoutline(s, pl) : 0;
    if (w > 0) {
        ChartItem *o = csitem(b, kind, chartstrokepaint(pl));
        o->x0     = it->x0;
        o->y0     = it->y0;
        o->r1     = it->r1;
        o->stroke = w;
        o->clip   = clip;
    }
    if (tip.len) {
        ChartHit *h = cshit(b, CH_POINT, index);
        h->x0  = it->x0;
        h->y0  = it->y0;
        h->tip = tip;
    }
    return index;
}

// Whether a coordinate is near enough the plot to draw
static b32 csnear(ChartBuild *b, f64 x, f64 y)
{
    f64 w = b->px1 - b->px0 + 100;
    f64 h = b->py1 - b->py0 + 100;
    return x>b->px0-w && x<b->px1+w && y>b->py0-h && y<b->py1+h;
}

// Interpolated vertices of a line through (x[i], y[i]), x increasing:
// straight, in steps, or a monotone cubic (as d3's monotoneX) sampled.
// Into out (room for 8n), the count.
static iz chartinterp(f64 *x, f64 *y, iz n, i32 mode, ChartPt *out, b32 swap)
{
    i32 const SUB = 8;
    iz k = 0;
    ChartPt pt = {};
    #define CHARTPUT(px, py) \
        pt.x = chartf32(swap ? (py) : (px)); \
        pt.y = chartf32(swap ? (px) : (py)); \
        out[k++] = pt
    if (n < 2 || mode == CN_LINEAR) {
        for (iz i = 0; i < n; i++) {
            CHARTPUT(x[i], y[i]);
        }
        return k;
    }
    switch (mode) {
    case CN_STEP:
        CHARTPUT(x[0], y[0]);
        for (iz i = 1; i < n; i++) {
            f64 mid = (x[i-1] + x[i])/2;
            CHARTPUT(mid, y[i-1]);
            CHARTPUT(mid, y[i]);
        }
        CHARTPUT(x[n-1], y[n-1]);
        return k;
    case CN_STEPAFTER:
        CHARTPUT(x[0], y[0]);
        for (iz i = 1; i < n; i++) {
            CHARTPUT(x[i], y[i-1]);
            CHARTPUT(x[i], y[i]);
        }
        return k;
    case CN_STEPBEFORE:
        CHARTPUT(x[0], y[0]);
        for (iz i = 1; i < n; i++) {
            CHARTPUT(x[i-1], y[i]);
            CHARTPUT(x[i], y[i]);
        }
        return k;
    }

    // Monotone: Fritsch-Carlson tangents as d3 computes them
    CHARTPUT(x[0], y[0]);
    f64 t0 = 0;
    for (iz i = 0; i+1 < n; i++) {
        f64 h  = x[i+1] - x[i];
        f64 s0 = h!=0 ? (y[i+1] - y[i])/h : 0;
        f64 t1 = 0;
        if (i+2 < n) {
            f64 h1 = x[i+2] - x[i+1];
            f64 s1 = h1!=0 ? (y[i+2] - y[i+1])/h1 : 0;
            f64 p  = h+h1!=0 ? (s0*h1 + s1*h)/(h + h1) : 0;
            f64 a0 = s0<0 ? -s0 : s0;
            f64 a1 = s1<0 ? -s1 : s1;
            f64 ap = p<0 ? -p/2 : p/2;
            f64 mn = a0<a1 ? a0 : a1;
            mn = mn<ap ? mn : ap;
            t1 = (s0<0) + (s1<0) == 1 || s0==0 || s1==0 ? 0 : (s0<0 ? -2 : 2)*mn;
        } else {
            t1 = s0;  // the end: d3's one-sided slope
            if (i) {
                t1 = h!=0 ? (3*(y[i+1] - y[i])/h - t0)/2 : t0;
            }
        }
        if (!i) {
            t0 = n>2 ? (h!=0 ? (3*s0 - t1)/2 : t1) : s0;
        }
        for (i32 j = 1; j <= SUB; j++) {
            f64 u  = (f64)j/SUB;
            f64 u2 = u*u;
            f64 u3 = u2*u;
            f64 h00 = 2*u3 - 3*u2 + 1;
            f64 h10 = u3 - 2*u2 + u;
            f64 h01 = -2*u3 + 3*u2;
            f64 h11 = u3 - u2;
            f64 yy  = h00*y[i] + h10*h*t0 + h01*y[i+1] + h11*h*t1;
            CHARTPUT(x[i] + u*h, yy);
        }
        t0 = t1;
    }
    return k;
    #undef CHARTPUT
}

// A line or an area per series, with its points' hits. It is broken where a
// value is missing, as Vega-Lite's are, and one that is alone is a point.
static void csseries(ChartScn *s, ChartPL *pl, Arena scratch)
{
    ChartBuild *b    = s->b;
    ChartLayer *l    = pl->layer;
    b32         area = l->mark.type == CM_AREA;
    b32         vert = pl->measure == CC_X;  // runs down the y axis
    f64        *dx   = chartalloc<f64>(&scratch, pl->n);
    f64        *top  = chartalloc<f64>(&scratch, pl->n);
    f64        *bot  = chartalloc<f64>(&scratch, pl->n);
    ChartMk   **mks  = chartalloc<ChartMk *>(&scratch, pl->n);
    b32        *part = chartalloc<b32>(&scratch, pl->n);  // one begins there
    if (!dx || !top || !bot || !mks || !part) {
        b->full = 1;
        return;
    }
    i32 mode = l->mark.interp;
    for (iz i = 0; i < pl->n;) {
        iz j = i;
        for (; j<pl->n && pl->mk[j].series==pl->mk[i].series; j++) {}
        iz  n   = 0;
        b32 gap = 0;
        for (iz k = i; k < j; k++) {
            ChartMk   *m  = pl->mk + k;
            ChartPlace px = csplace(s, pl, m, 0);
            ChartPlace py = csplace(s, pl, m, 1);
            if (!px.ok || !py.ok) {
                gap = 1;
                continue;
            }
            f64 x = (px.a + px.b)/2;
            f64 y = (py.a + py.b)/2;
            f64 base = csbase(s->ax + !vert);
            ChartPlace *q = vert ? &px : &py;
            i32 c2 = vert ? CC_X2 : CC_Y2;
            if (pl->stack != CK_NONE) {
                if (!chartfinite(m->lo)) {
                    gap = 1;
                    continue;
                }
                f64 lo = csmeasure(s, pl, m->lo);
                f64 hi = csmeasure(s, pl, m->hi);
                if (vert) { x = hi; base = lo; } else { y = hi; base = lo; }
            } else if (area && (chartends(l, c2) || (q->band && l->enc[c2].kind))) {
                if (!q->band) {  // from the one to the other
                    gap = 1;
                    continue;
                }
                if (vert) { x = q->a; } else { y = q->a; }
                base = q->b;
            }
            if (!csnear(b, x, y) || (area && !chartfinite(base))) {
                gap = 1;
                continue;
            }
            dx[n]   = vert ? y : x;
            top[n]  = vert ? x : y;
            bot[n]  = base;
            mks[n]  = m;
            part[n] = gap && !l->mark.joins;
            gap     = 0;
            n++;
        }
        i = j;
        if (!n) {
            continue;
        }

        ChartPaint p = chartmarkpaint(s->p, pl, mks[0]);
        for (iz beg=0, end=0; beg < n; beg = end) {
            for (end = beg+1; end<n && !part[end]; end++) {}
            iz    len  = end - beg;
            iz    room = 8*len + 8;
            Arena t    = scratch;
            if (area && len>=2) {
                ChartPt *pts = chartalloc<ChartPt>(b->perm, 2*room);
                ChartPt *tmp = chartalloc<ChartPt>(&t, room);
                if (!pts || !tmp) {
                    b->full = 1;
                    return;
                }
                iz nt = chartinterp(dx+beg, top+beg, len, mode, pts, vert);
                iz nb = chartinterp(dx+beg, bot+beg, len, mode, tmp, vert);
                for (iz k = 0; k < nb; k++) {
                    pts[nt + k] = tmp[nb - 1 - k];
                }
                ChartItem *it = csitem(b, CI_FILL, p);
                it->pts  = pts;
                it->npts = (i32)(nt + nb);
                it->clip = 1;
                f32 w = csoutline(s, pl);
                if (w > 0) {
                    ChartItem *o = csitem(b, CI_PATH, chartstrokepaint(pl));
                    o->pts    = pts;
                    o->npts   = (i32)(nt + nb);
                    o->closed = 1;
                    o->stroke = w;
                    o->clip   = 1;
                }
            } else if (!area && len>=2) {
                ChartPt *pts = chartalloc<ChartPt>(b->perm, room);
                if (!pts) {
                    b->full = 1;
                    return;
                }
                ChartItem *it = csitem(b, CI_PATH, p);
                it->pts    = pts;
                it->npts   = (i32)chartinterp(dx+beg, top+beg, len, mode, pts, vert);
                it->stroke = chartstrokeof(pl, 2, s->u);
                for (i32 k = 0; k < it->npts; k++) {
                    it->clip |= !csinplot(b, pts[k].x, pts[k].y);
                }
            }
        }
        for (iz k = 0; k < n; k++) {
            f64 x     = vert ? top[k] : dx[k];
            f64 y     = vert ? dx[k] : top[k];
            Str tip   = cstip(s, pl, mks[k]);
            b32 alone = (!k || part[k]) && (k==n-1 || part[k+1]);
            if (l->mark.point || alone) {
                cspoint(s, pl, mks[k], x, y, CM_CIRCLE, l->mark.point!=2, tip);
            } else if (tip.len) {
                ChartHit *h = cshit(b, CH_POINT, -1);
                h->x0  = chartf32(x);
                h->y0  = chartf32(y);
                h->tip = tip;
            }
        }
    }
}

// The text a text mark shows
static Str csmarktext(ChartScn *s, ChartPL *pl, ChartMk *m)
{
    ChartLayer *l = pl->layer;
    ChartDef   *d = l->enc + CC_TEXT;
    if (d->kind == CD_FIELD) {
        if (m->s[CC_TEXT].data && !d->format.len && !d->timeunit && !d->aggregate) {
            return m->s[CC_TEXT];
        }
        ChartTextBuf t = csbuf(s->b, chartvalbound(d->format));
        if (!t.ok) {
            return {};
        }
        if (chartisnan(m->v[CC_TEXT]) && m->s[CC_TEXT].data) {
            print(&t.b, m->s[CC_TEXT]);
        } else {
            chartfmtval(&t.b, d->format, d->formattype, pl->type[CC_TEXT], d->timeunit, m->v[CC_TEXT]);
        }
        return csdone(s->b, &t);
    } else if (d->kind) {
        if (d->lit.str.data) {
            return d->lit.str;
        }
        ChartTextBuf t = csbuf(s->b, chartvalbound(d->format));
        if (!t.ok) {
            return {};
        }
        chartfmtval(&t.b, d->format, d->formattype, CT_QUANT, 0, d->lit.num);
        return csdone(s->b, &t);
    }
    return l->mark.text.data ? l->mark.text : Str("");
}

// A mark's radius on the screen. What is past all arcs keeps its distance
// from them, however they are scaled.
static f64 csradius(ChartScn *s, f64 r)
{
    r = chartclampf(r, 0, 1e6);
    f64 in = csmin(r, s->outer);
    return (in*s->scale + r - in)*s->u;
}

// An arc layer's radii: its mark's, else the plot's and no hole. A hole as
// big as the arc is half.
static void csradii(ChartScn *s, ChartPL *pl, f64 *r0, f64 *r1)
{
    ChartMark *k     = &pl->layer->mark;
    f64        inner = k->inner>=0 ? csradius(s, k->inner) : 0;
    *r1 = csmin(csradius(s, k->outer>=0 ? k->outer : s->outer), s->rad);
    *r0 = inner<*r1 ? inner : *r1/2;
}

// Arcs about the plot's center, from 12 o'clock clockwise, by their
// share of the circle.
static void csarcs(ChartScn *s, ChartPL *pl)
{
    ChartBuild *b   = s->b;
    f64 const   tau = 6.283185307179586;
    f64         r0  = 0;
    f64         r1  = 0;
    csradii(s, pl, &r0, &r1);
    f32 w = csoutline(s, pl);
    for (iz i = 0; i<2*pl->n && r1>0; i++) {  // those that an outline would hide after the others
        ChartMk *m    = pl->mk + i%pl->n;
        f64      far  = m->hi - m->lo;
        b32      thin = w>0 && far*tau*r1<=3*w;
        if (!(far>0) || thin!=(i>=pl->n)) {
            continue;
        }
        ChartItem *it = csitem(b, CI_ARC, chartmarkpaint(s->p, pl, m));
        it->x0   = chartf32(s->cx);
        it->y0   = chartf32(s->cy);
        it->r0   = chartf32(r0);
        it->r1   = chartf32(r1);
        it->a0   = chartf32(m->lo*tau);
        it->a1   = chartf32(m->hi*tau);
        it->clip = 1;
        i32 index = csindex(b, it);
        if (w>0 && !thin && far<1) {
            ChartItem *o = csitem(b, CI_ARC, it->paint);
            *o = *it;
            o->paint  = chartstrokepaint(pl);
            o->stroke = w;
        }
        Str tip = cstip(s, pl, m);
        if (tip.len) {
            ChartHit *h = cshit(b, CH_ARC, index);
            h->x0  = it->x0;
            h->y0  = it->y0;
            h->r0  = it->r0;
            h->r1  = it->r1;
            h->a0  = it->a0;
            h->a1  = it->a1;
            h->tip = tip;
        }
    }
}

// A text mark's next line: to its lineBreak, or a newline when the text
// is literal (lines), an array's lines (cplines). A field's newlines are
// spaces, as a canvas draws them (csoneline).
static Cut chartcutline(Str s, Str brk, b32 lines)
{
    Cut r = {};
    r.head = s;
    for (iz i = 0; i < s.len; i++) {
        iz n = lines && s[i]=='\n' ? 1 : 0;
        if (!n && brk.len && brk.len<=s.len-i && takehead(cuthead(s, i), brk.len)==brk) {
            n = brk.len;
        }
        if (n) {
            r.head = takehead(s, i);
            r.tail = cuthead(s, i + n);
            r.ok   = 1;
            break;
        }
    }
    return r;
}

// A text's count of lines, at most CHART_LINEMAX.
static i32 chartcountlines(Str s, Str brk, b32 lines)
{
    i32 n = 1;
    for (Cut c = chartcutline(s, brk, lines); c.ok && n<CHART_LINEMAX; n++) {
        c = chartcutline(c.tail, brk, lines);
    }
    return n;
}

// Whether a text mark's text is literal, its newlines lines
static b32 chartliteral(ChartPL *pl)
{
    return pl->layer->enc[CC_TEXT].kind != CD_FIELD;
}

// At least the lines of a text mark's text, before csmarktext makes it,
// for the scene's room.
static i32 cstextlines(ChartPL *pl, ChartMk *m)
{
    ChartLayer *l   = pl->layer;
    ChartDef   *d   = l->enc + CC_TEXT;
    Str         brk = l->mark.linebreak;
    i32         any = brk.len ? (i32)CHART_LINEMAX : 1;  // formatted text
    if (d->kind == CD_FIELD) {
        b32 plain = !d->format.len && !d->timeunit && !d->aggregate;
        return plain && m->s[CC_TEXT].data ? chartcountlines(m->s[CC_TEXT], brk, 0) : any;
    } else if (d->kind) {
        return d->lit.str.data ? chartcountlines(d->lit.str, brk, 1) : any;
    }
    return chartcountlines(l->mark.text, brk, 1);
}

// s on one line: its newlines spaces, in perm when it has any.
static Str csoneline(ChartBuild *b, Str s)
{
    if (find(s, "\n") < 0) {
        return s;
    }
    u8 *d = chartalloc<u8>(b->perm, s.len);
    if (!d) {
        b->full = 1;
        return "";
    }
    for (iz i = 0; i < s.len; i++) {
        d[i] = s[i]=='\n' ? ' ' : s[i];
    }
    return {d, s.len};
}

// A text mark's font size in px: fontSize, else its size, else 11, as
// Vega-Lite's.
static f64 chartfontsize(ChartPL *pl)
{
    ChartLayer *l  = pl->layer;
    f64         px = l->mark.fontsize>=0 ? l->mark.fontsize : chartsizeof(pl, 11);
    if (l->enc[CC_SIZE].kind == CD_VALUE) {
        px = chartsizeof(pl, px);
    }
    return chartclampf(px, 4, 200);
}

// A text mark's lines, at most CHART_LINEMAX (the rest dropped), each
// cut to its limit, stacked as one block that the baseline places, with
// one hit for the block.
static void cstextmark(ChartScn *s, ChartPL *pl, ChartMk *m, f64 x, f64 y)
{
    ChartBuild *b     = s->b;
    ChartMark  *k     = &pl->layer->mark;
    Str         text  = csmarktext(s, pl, m);
    i32         al    = k->align>=0 ? k->align : CA_CENTER;
    i32         bl    = k->baseline>=0 ? k->baseline : CB_MIDDLE;
    i32         font  = k->bold ? CHART_SMALLBOLD : CHART_SMALL;
    f32         scale = chartf32(chartfontsize(pl)/11);
    f64         lh    = b->m->lineh[font]*scale;
    f64         limit = k->limit>0 ? csmin(k->limit, 1e6)*s->u/scale : 0;
    ChartPaint  p     = chartmarkpaint(s->p, pl, m);

    b32 lines = chartliteral(pl);
    i32 n     = chartcountlines(text, k->linebreak, lines);
    y -= bl==CB_MIDDLE ? (n - 1)*lh/2 : bl==CB_BOTTOM ? (n - 1)*lh : 0;

    i32 first = -1;
    f64 maxw  = 0;
    Cut c     = {};
    c.tail = text;
    for (i32 i = 0; i < n; i++) {
        c = chartcutline(c.tail, k->linebreak, lines);
        Str line = csoneline(b, c.head);
        line = limit>0 ? cscut(b, font, line, chartf32(limit)) : line;
        ChartItem *it = cstext(b, p, line, font, x, y + i*lh, al, bl);
        it->scale = scale==1 ? 0 : scale;
        it->clip  = 1;
        first = i ? first : csindex(b, it);
        maxw  = csmax(maxw, cswidth(b, font, line, scale));
    }

    Str tip = cstip(s, pl, m);
    if (tip.len) {
        f64 x0 = x - (al==CA_CENTER ? maxw/2 : al==CA_RIGHT ? maxw : 0);
        f64 y0 = y - (bl==CB_MIDDLE ? lh/2 : bl==CB_BOTTOM ? lh : 0);
        ChartHit *hit = cshit(b, CH_BOX, first);
        hit->x0  = chartf32(x0);
        hit->y0  = chartf32(y0);
        hit->x1  = chartf32(x0 + maxw);
        hit->y1  = chartf32(y0 + n*lh);
        hit->tip = tip;
    }
}

struct ChartSize {
    f64 w, h;
};

// How large a text mark's text is.
static ChartSize cstextsize(ChartScn *s, ChartPL *pl, ChartMk *m)
{
    ChartMark *k     = &pl->layer->mark;
    i32        font  = k->bold ? CHART_SMALLBOLD : CHART_SMALL;
    f32        scale = chartf32(chartfontsize(pl)/11);
    b32        lines = chartliteral(pl);
    ChartSize  r     = {};
    Cut        c     = {};
    c.tail = csmarktext(s, pl, m);
    for (i32 n = c.tail.len ? chartcountlines(c.tail, k->linebreak, lines) : 0; n > 0; n--) {
        c    = chartcutline(c.tail, k->linebreak, lines);
        r.w  = csmax(r.w, cswidth(s->b, font, c.head, scale));
        r.h += s->b->m->lineh[font]*scale;
    }
    r.w = k->limit>0 ? csmin(r.w, k->limit*s->u) : r.w;
    return r;
}

// Where text about a pie's slice goes, along the middle of its arc.
struct ChartAround {
    ChartSinCos at;    // which way that is
    f64         gap;   // how far past all arcs its middle is: at least so far
                       //   that it doesn't touch them. 0 if it is among them
    f64         most;  // how far from the center it may be, to be in the plot
};

static ChartAround csaround(ChartScn *s, ChartPL *pl, ChartMk *m, ChartSize z)
{
    ChartBuild *b = s->b;
    ChartAround r = {};
    r.at = chartsincos((m->lo + m->hi)*3.141592653589793);
    f64 x    = __builtin_fabs(r.at.sin);
    f64 y    = __builtin_fabs(r.at.cos);
    f64 past = (chartclampf(pl->layer->mark.outer, 0, 1e6) - s->outer)*s->u;
    r.gap  = past>0 ? csmax(past, (x*z.w + y*z.h)/2 + 3*s->u) : 0;
    r.most = csmin((b->px1 - b->px0 - z.w)/2/csmax(x, 1e-3), (b->py1 - b->py0 - z.h)/2/csmax(y, 1e-3));
    return r;
}

// The middle of that text.
static ChartPt csaroundat(ChartScn *s, ChartPL *pl, ChartAround a)
{
    f64 r = pl->layer->mark.outer;
    r = r<0 ? s->ring : a.gap>0 ? s->outer*s->scale*s->u + a.gap : csradius(s, r);
    r = csmin(r, csmax(a.most, 0));
    return {chartf32(s->cx + r*a.at.sin), chartf32(s->cy - r*a.at.cos)};
}

// Finds what radii are scaled by: grow, or less if the plot can't hold the
// arcs then with the text around them, but not to less than half of it.
static void csscale(ChartScn *s, f64 grow)
{
    s->outer = 0;
    s->scale = grow;
    for (i32 i = 0; i < s->p->nlayers; i++) {
        ChartMark *k = &s->p->layers[i].layer->mark;
        if (k->type == CM_ARC) {
            f64 r = k->outer>=0 ? chartclampf(k->outer, 0, 1e6) : s->rad/(grow*s->u);
            s->outer = csmax(s->outer, r);
        }
    }
    f64 room = s->rad;
    for (i32 i = 0; i < s->p->nlayers; i++) {
        ChartPL *pl = s->p->layers + i;
        b32      by = pl->polar && pl->layer->mark.type==CM_TEXT && pl->layer->mark.outer>s->outer;
        for (iz j = 0; j<pl->n && by; j++) {
            ChartMk *m = pl->mk + j;
            if (m->hi > m->lo) {
                ChartAround a = csaround(s, pl, m, cstextsize(s, pl, m));
                room = csmin(room, a.most - a.gap);
            }
        }
    }
    room = csmax(room, s->rad/2);
    if (s->outer*s->scale*s->u > room) {
        s->scale = room/(s->outer*s->u);
    }
}

static b32 chartsliceless(ChartMk **a, ChartMk **b)  // the larger first
{
    return (*a)->hi - (*a)->lo > (*b)->hi - (*b)->lo;
}

// Which of a layer's texts around a pie would be over a larger slice's, or
// right beside it, so that they aren't drawn, by mark. Null without room to
// tell.
static b32 *cscrowded(ChartScn *s, ChartPL *pl, Arena *a)
{
    struct Box { f64 x0, y0, x1, y1; };
    b32      *r     = chartalloc<b32>(a, pl->n);
    ChartMk **order = chartalloc<ChartMk *>(a, pl->n);
    Box      *kept  = chartalloc<Box>(a, pl->n);
    if (!r || !order || !kept || !fits(a, pl->n*(iz)sizeof(*order) + 64)) {
        return 0;
    }
    for (iz i = 0; i < pl->n; i++) {
        order[i] = pl->mk + i;
    }
    sort(order, pl->n, chartsliceless, *a);
    i32 al = pl->layer->mark.align;
    iz  n  = 0;
    for (iz i = 0; i<pl->n && order[i]->hi>order[i]->lo; i++) {
        ChartSize z    = cstextsize(s, pl, order[i]);
        ChartPt   p    = csaroundat(s, pl, csaround(s, pl, order[i], z));
        f64       x    = p.x - (al==CA_LEFT ? 0 : al==CA_RIGHT ? z.w : z.w/2);
        Box       b    = {x - 3*s->u, p.y - z.h/2, x + z.w + 3*s->u, p.y + z.h/2};
        b32       over = 0;
        for (iz k = 0; k<n && !over; k++) {
            over = b.x0<kept[k].x1 && kept[k].x0<b.x1 && b.y0<kept[k].y1 && kept[k].y0<b.y1;
        }
        r[order[i] - pl->mk] = over;
        if (!over && z.w>0) {
            kept[n++] = b;
        }
    }
    return r;
}

static void csmarks(ChartScn *s, ChartPL *pl, Arena scratch)
{
    ChartBuild *b    = s->b;
    ChartLayer *l    = pl->layer;
    i32         type = l->mark.type;
    f32         u    = s->u;
    if (type==CM_LINE || type==CM_AREA) {
        csseries(s, pl, scratch);
        return;
    } else if (type == CM_ARC) {
        csarcs(s, pl);
        return;
    }

    b32 *crowded = pl->polar && type==CM_TEXT ? cscrowded(s, pl, &scratch) : 0;
    b32 vert = pl->measure == CC_Y;  // bars stand up
    i32 dim  = vert ? 0 : 1;
    f64 thick[2] = {
        csthick(s, pl, scratch, 0),
        csthick(s, pl, scratch, 1),
    };
    for (iz i = 0; i < pl->n; i++) {
        ChartMk   *m  = pl->mk + i;
        ChartPlace pc[2] = {csplace(s, pl, m, 0), csplace(s, pl, m, 1)};
        if (!pc[0].ok || !pc[1].ok) {
            continue;
        }

        switch (type) {
        case CM_BAR:
        case CM_RECT: {
            f64 lo[2], hi[2];
            for (i32 a = 0; a < 2; a++) {
                ChartPlace *q = pc + a;
                if (q->band || q->whole) {
                    lo[a] = q->a;
                    hi[a] = q->b;
                    if (q->whole && type==CM_BAR) {
                        f64 pad = (q->b - q->a)*0.05;
                        lo[a] += pad;
                        hi[a] -= pad;
                    }
                    // Nothing follows one up to a value, or between constants
                    b32 alone = (a && vert && !pl->span[a] && s->ax[a].kind!=CSK_TIME) ||
                                l->enc[a ? CC_Y : CC_X].kind==CD_VALUE;
                    if (type==CM_BAR && q->band && !q->whole && s->ax[a].kind!=CSK_BAND && !alone) {
                        f64 gap = csmin(u, __builtin_fabs(hi[a] - lo[a])/2);
                        hi[a] -= hi[a]>lo[a] ? gap : -gap;  // to the next bin or range
                    }
                } else {
                    lo[a] = q->a - thick[a]/2;
                    hi[a] = q->a + thick[a]/2;
                }
                f64 size = l->mark.size;
                if (type==CM_BAR && a==dim && size>=0 && size<1e4 && (q->band || q->whole)) {
                    f64 mid = (lo[a] + hi[a])/2;
                    lo[a] = mid - size*u/2;
                    hi[a] = mid + size*u/2;
                }
            }
            if (type == CM_BAR) {
                i32         a = 1 - dim;
                ChartPlace *q = pc + a;
                if (pl->stack != CK_NONE) {
                    lo[a] = csmeasure(s, pl, m->lo);
                    hi[a] = csmeasure(s, pl, m->hi);
                } else if (!q->band && !q->whole && !chartends(l, a ? CC_Y2 : CC_X2)) {
                    lo[a] = csbase(s->ax + a);  // but one of a range has no end
                    hi[a] = q->a;
                }
                if (!chartfinite(lo[a]) || !chartfinite(hi[a])) {
                    continue;
                }
            }
            csrect(s, pl, m, lo[0], lo[1], hi[0], hi[1], cstip(s, pl, m));
        } break;

        case CM_POINT:
        case CM_CIRCLE:
        case CM_SQUARE:
        case CM_TEXT: {
            f64 x = (pc[0].a + pc[0].b)/2;
            f64 y = (pc[1].a + pc[1].b)/2;
            if (pl->polar) {
                if (!(m->hi > m->lo) || (crowded && crowded[i])) {
                    continue;
                }
                ChartPt p = csaroundat(s, pl, csaround(s, pl, m, cstextsize(s, pl, m)));
                x = p.x;
                y = p.y;
            }
            if (!csnear(b, x, y)) {
                continue;
            }
            if (type != CM_TEXT) {
                i32 shape = type==CM_POINT && l->mark.square ? CM_SQUARE : type;
                cspoint(s, pl, m, x, y, shape, l->mark.fills, cstip(s, pl, m));
                continue;
            }
            x += chartclampf(l->mark.dx, -1e4, 1e4)*u;
            y += chartclampf(l->mark.dy, -1e4, 1e4)*u;
            cstextmark(s, pl, m, x, y);
        } break;

        case CM_RULE:
        case CM_TICK: {
            f64 x0 = (pc[0].a + pc[0].b)/2, x1 = x0;
            f64 y0 = (pc[1].a + pc[1].b)/2, y1 = y0;
            f32 w  = chartstrokeof(pl, 1, u);
            b32 set[2] = {  // from a constant to another
                pc[0].band && l->enc[CC_X].kind==CD_VALUE,
                pc[1].band && l->enc[CC_Y].kind==CD_VALUE,
            };
            if (type == CM_TICK) {
                b32 across = s->ax[0].kind==CSK_LINEAR || s->ax[0].kind==CSK_LOG ||
                             s->ax[0].kind==CSK_TIME;  // a vertical tick
                i32 a      = across ? 1 : 0;
                f64 len    = pc[a].band ? (pc[a].b - pc[a].a)*0.75 : 18*u;
                len = pc[a].whole ? 18*u : len;
                f64 mid = (pc[a].a + pc[a].b)/2;
                if (across) { y0 = mid - len/2; y1 = mid + len/2; }
                else        { x0 = mid - len/2; x1 = mid + len/2; }
            } else if (pc[0].whole || pc[1].whole) {
                if (pc[0].whole) { x0 = pc[0].a; x1 = pc[0].b; }
                if (pc[1].whole) { y0 = pc[1].a; y1 = pc[1].b; }
            } else if (chartfinite(m->v[CC_X2]) || chartfinite(m->v[CC_Y2]) || set[0] || set[1]) {
                if (chartfinite(m->v[CC_X2])) x1 = chartmap(s->ax+0, m->v[CC_X2]);
                if (chartfinite(m->v[CC_Y2])) y1 = chartmap(s->ax+1, m->v[CC_Y2]);
                if (set[0]) { x0 = chartclampf(pc[0].a, b->px0, b->px1); x1 = chartclampf(pc[0].b, b->px0, b->px1); }
                if (set[1]) { y0 = chartclampf(pc[1].a, b->py0, b->py1); y1 = chartclampf(pc[1].b, b->py0, b->py1); }
            } else if (pc[0].band || pc[1].band) {
                i32 a = pc[0].band ? 0 : 1;  // across a band
                if (a) { y0 = pc[1].a; y1 = pc[1].b; }
                else   { x0 = pc[0].a; x1 = pc[0].b; }
            } else if (chartends(l, CC_X2) || chartends(l, CC_Y2)) {
                continue;  // a range without an end
            } else if (vert) {
                y0 = csbase(s->ax+1);
            } else {
                x0 = csbase(s->ax+0);
            }
            b32 aslant = x0!=x1 && y0!=y1;
            if (aslant) {  // cut where it leaves the plot, which keeps its slope
                f64 dx  = x1 - x0;
                f64 dy  = y1 - y0;
                f64 tx0 = (b->px0 - x0)/dx, tx1 = (b->px1 - x0)/dx;
                f64 ty0 = (b->py0 - y0)/dy, ty1 = (b->py1 - y0)/dy;
                f64 beg = csmax(0, csmax(csmin(tx0, tx1), csmin(ty0, ty1)));
                f64 end = csmin(1, csmin(csmax(tx0, tx1), csmax(ty0, ty1)));
                if (!(beg < end)) {
                    continue;
                }
                x1  = x0 + end*dx;
                y1  = y0 + end*dy;
                x0 += beg*dx;
                y0 += beg*dy;
            }
            if (!chartfinite(x0+x1+y0+y1)) {
                continue;
            }
            x0 = chartclampf(x0, b->px0, b->px1);
            x1 = chartclampf(x1, b->px0, b->px1);
            y0 = chartclampf(y0, b->py0, b->py1);
            y1 = chartclampf(y1, b->py0, b->py1);
            ChartItem *it = cssegment(b, chartmarkpaint(s->p, pl, m), x0, y0, x1, y1, w);
            it->clip = 1;
            f64 pad = 3*u;
            Str tip = cstip(s, pl, m);
            if (tip.len && aslant) {  // a box would hold all beside it
                ChartHit *hit = cshit(b, CH_LINE, csindex(b, it));
                hit->x0  = it->x0;
                hit->y0  = it->y0;
                hit->x1  = it->x1;
                hit->y1  = it->y1;
                hit->tip = tip;
            } else if (tip.len) {
                ChartHit *hit = cshit(b, CH_BOX, csindex(b, it));
                hit->x0  = chartf32(csmin(x0, x1) - pad);
                hit->y0  = chartf32(csmin(y0, y1) - pad);
                hit->x1  = chartf32(csmax(x0, x1) + pad);
                hit->y1  = chartf32(csmax(y0, y1) + pad);
                hit->tip = tip;
            }
        } break;
        }
    }
}


// Axes and legend

// Breaks a label into lines that are at most so wide: how many. They end at
// blanks and the like, or in a word that is wider, at places of least or better
// (breakplace). The last one is cut if there is more, and so is a piece that is
// wider by itself.
static i32 cswrap(ChartBuild *b, Str s, f32 width, i32 least, Str *lines)
{
    i32 n = 0;
    for (s = trim(s); s.len && n<CHART_LABLINES; n++) {
        iz word = 0;  // up to the first place
        iz fits = 0;  // and to the last one that it has room for
        for (i32 good = 3; good>=least && !fits && n<CHART_LABLINES-1; good--) {
            word = 0;
            for (iz i = 1; i <= s.len; i++) {
                if (i==s.len || whitespace(s[i]) || breakplace(s, i)>=good) {
                    word = word ? word : i;
                    if (cswidth(b, CHART_SMALL, takehead(s, i)) > width) {
                        break;
                    }
                    fits = i;
                }
            }
        }
        fits     = fits ? fits : word ? word : s.len;
        lines[n] = cscut(b, CHART_SMALL, takehead(s, fits), width);
        s        = trimleft(cuthead(s, fits));
    }
    return n;
}

// Whether a label is a number, a date or a time, or a range of them: figures
// and marks, and up to three letters after those (2.5M, 20 ms, 5e-7, 1 to 2).
static b32 csfigures(Str s)
{
    b32 any  = 0;
    b32 only = 1;
    i32 unit = 3;  // its letters, up to here
    for (iz i = 0; i<s.len && only;) {
        i32 c    = utf8decode(s, &i);
        b32 mark = c<0x80 ? !letter((u8)c) : (c<=0xbf && c!=0xb5) || c==0xd7 || (c>=0x2000 && c<=0x2bff);
        b32 one  = c>='0' && c<='9';
        any |= one;
        unit = one ? 0 : c==' ' ? unit : mark ? 3 : unit + 1;
        only = mark || unit<=3;
    }
    return any && only;
}

// Labels' widths, cut to limit, and thinned. Discrete x's are to fit its
// steps, if need be in more lines. Figures may take up to most, and aren't cut:
// instead more labels are left out.
static f32 cslabels(ChartBuild *b, ChartAx *a, b32 horiz, f32 limit, f32 most, Arena scratch)
{
    f32 *w       = chartalloc<f32>(&scratch, a->nticks);
    b32 *figures = chartalloc<b32>(&scratch, a->nticks);
    Str *labels  = chartalloc<Str>(b->perm, a->nticks);
    if (!w || !figures || !labels) {
        b->full = 1;
        return 0;
    }
    b32 disc = a->kind==CSK_BAND || a->kind==CSK_POINT;
    f32 max  = 0;
    for (i32 i = 0; i < a->nticks; i++) {
        figures[i] = csfigures(a->labels[i]);
        f64 room   = figures[i] ? most : limit;
        room       = horiz && !disc ? csmin(room, chartxroom(a, chartickpos(a, i))) : room;
        labels[i]  = cscut(b, CHART_SMALL, a->labels[i], chartf32(room));
        w[i]       = cswidth(b, CHART_SMALL, labels[i]);
        max        = w[i]>max ? w[i] : max;
    }
    Str *whole = a->labels;
    a->labels  = labels;
    a->rows    = 1;

    if (!disc || !horiz) {
        csthin(b, a, horiz, w);
        for (i32 i = 0; i < a->nticks; i++) {
            a->shown[i] &= !figures[i] || labels[i].data==whole[i].data;
        }
    } else {
        f64 step = a->step<0 ? -a->step : a->step;
        f32 gap  = 6*b->u;
        i32 k    = 1;
        if (a->nticks > 1) {
            b32 full = max + gap > step;  // not all fit side by side
            b32 thin = full && step - gap < 30*b->u;
            f64 want = 0;
            for (i32 i = 0; i<a->nticks && full; i++) {
                Str lines[CHART_LABLINES];
                i32 n = figures[i] && !thin ? cswrap(b, labels[i], chartf32(step - gap), 2, lines) : 0;
                for (i32 j = 0; j < n; j++) {
                    thin |= endswith(lines[j], "\xe2\x80\xa6");
                }
                want = csmax(want, figures[i] ? w[i] : csmin(w[i], 60*b->u));
            }
            for (; thin && k<a->nticks && k*step - gap < want; k++) {}
            limit = chartf32(csmin(limit, k*step - gap));
            most  = chartf32(csmin(most, k*step - gap));
        }
        a->under = chartalloc<Str>(b->perm, (iz)a->nticks*CHART_LABLINES);
        if (!a->under) {
            b->full = 1;
            return 0;
        }
        for (i32 i = 0; i < a->nticks; i++) {
            f32  room  = chartf32(csmin(figures[i] ? most : limit, chartxroom(a, chartickpos(a, i))));
            b32  cut   = w[i]>room || labels[i].data!=whole[i].data;
            Str *lines = a->under + i*CHART_LABLINES;
            a->shown[i] = i%k == 0;
            if (cut && a->shown[i] && (k==1 || (!figures[i] && room>=30*b->u))) {
                i32 n    = cswrap(b, whole[i], room, 1, lines);
                b32 some = 0;
                labels[i] = lines[0];
                w[i]      = 0;
                for (i32 j = 0; j < n; j++) {
                    f32 one = cswidth(b, CHART_SMALL, lines[j]);
                    w[i]  = one>w[i] ? one : w[i];
                    some |= lines[j] != "\xe2\x80\xa6";
                    a->shown[i] &= !figures[i] || !endswith(lines[j], "\xe2\x80\xa6");
                }
                a->shown[i] &= some;
                a->rows      = a->shown[i] && n>a->rows ? n : a->rows;
            } else if (cut) {
                labels[i]   = cscut(b, CHART_SMALL, labels[i], room);
                w[i]        = cswidth(b, CHART_SMALL, labels[i]);
                a->shown[i] = a->shown[i] && !figures[i] && labels[i]!="\xe2\x80\xa6";  // no room at the end
            }
        }
    }
    max = 0;
    for (i32 i = 0; i < a->nticks; i++) {
        max = a->shown[i] && w[i]>max ? w[i] : max;
    }
    return max;
}

static void csgrid(ChartScn *s)
{
    ChartBuild *b = s->b;
    ChartPaint  p = chartpaint(CP_RULE);
    for (i32 k = 0; k < 2; k++) {
        ChartAx *a = s->ax + k;
        if (!a->sc || !a->grid) {
            continue;
        }
        for (i32 i = 0; i < a->nticks; i++) {
            f64 v = chartickpos(a, i);
            if (!chartfinite(v)) {
                continue;
            }
            if (k) cssegment(b, p, b->px0, v, b->px1, v, s->u);
            else   cssegment(b, p, v, b->py0, v, b->py1, s->u);
        }
    }
}

static void csaxes(ChartScn *s, ChartChrome *ch)
{
    ChartBuild *b    = s->b;
    f32         u    = s->u;
    ChartPaint  dim  = chartpaint(CP_DIM);
    ChartPaint  text = chartpaint(CP_TEXT);
    if (ch->xaxisshown && s->ax[0].sc) {
        ChartAx *a = s->ax + 0;
        cssegment(b, dim, b->px0, b->py1, b->px1, b->py1, u);
        for (i32 i = 0; i < a->nticks; i++) {
            f64 x = chartickpos(a, i);
            if (!chartfinite(x)) {
                continue;
            }
            cssegment(b, dim, x, b->py1, x, b->py1 + 5*u, u);
            if (!a->shown[i]) {
                continue;
            }
            i32 al = chartxalign(a, x, cswidth(b, CHART_SMALL, a->labels[i]));
            cstext(b, dim, a->labels[i], CHART_SMALL, x, b->py1 + 7*u, al, CB_TOP);
            for (i32 k = 1; k<a->rows && a->under[i*CHART_LABLINES + k].len; k++) {
                f64 y = b->py1 + 7*u + (f32)k*b->m->lineh[CHART_SMALL];
                cstext(b, dim, a->under[i*CHART_LABLINES + k], CHART_SMALL, x, y, al, CB_TOP);
            }
        }
        if (ch->xtitle.len) {
            f64 mid = (b->px0 + b->px1)/2;
            Str t   = cscut(b, CHART_TEXT, ch->xtitle, chartf32(2*csmin(mid, a->lim1 - mid)));
            f64 y = b->py1 + 7*u + (f32)a->rows*b->m->lineh[CHART_SMALL] + 4*u;
            cstext(b, text, t, CHART_TEXT, (b->px0 + b->px1)/2, y, CA_CENTER, CB_TOP);
        }
    }
    if (ch->yaxisshown && s->ax[1].sc) {
        ChartAx *a = s->ax + 1;
        cssegment(b, dim, b->px0, b->py0, b->px0, b->py1, u);
        for (i32 i = 0; i < a->nticks; i++) {
            f64 y = chartickpos(a, i);
            if (!chartfinite(y)) {
                continue;
            }
            cssegment(b, dim, b->px0 - 5*u, y, b->px0, y, u);
            if (a->shown[i]) {
                cstext(b, dim, a->labels[i], CHART_SMALL, b->px0 - 8*u, y, CA_RIGHT, CB_MIDDLE);
            }
        }
    }
}

// A legend's symbol for a series, centered at x, y
static void cssymbol(ChartBuild *b, i32 mark, ChartPaint p, f64 x, f64 y)
{
    f32 u = b->u;
    switch (mark) {
    case CM_LINE:
    case CM_RULE:
    case CM_TICK:
        cssegment(b, p, x - 5*u, y, x + 5*u, y, 2*u);
        return;
    case CM_POINT:
    case CM_CIRCLE:
    case CM_SQUARE: {
        ChartItem *it = csitem(b, mark==CM_SQUARE ? CI_SQUARE : CI_CIRCLE, p);
        it->x0     = chartf32(x);
        it->y0     = chartf32(y);
        it->r1     = 4*u;
        it->stroke = mark==CM_POINT ? 2*u : 0;
    } return;
    }
    ChartItem *it = csitem(b, CI_RECT, p);
    it->x0 = chartf32(x - 5*u);
    it->y0 = chartf32(y - 5*u);
    it->x1 = chartf32(x + 5*u);
    it->y1 = chartf32(y + 5*u);
}

struct ChartLegend {
    b32  shown;
    b32  ramp;
    Str  title;
    Str *labels;   // cut to fit
    f32 *widths;
    i32  n;
    f32  w;        // at the right: its width, with the gap before it
};

// A chart's legend, if it has one, its labels at most as wide as the guide
// says (else 160 units), and as the chart may be.
static ChartLegend cslegendof(ChartScn *s, Arena *scratch, f64 width)
{
    ChartLegend r  = {};
    ChartBuild *b  = s->b;
    ChartSc    *sc = s->p->sc + CSC_COLOR;
    ChartDef   *d  = sc->def;
    f32         u  = s->u;
    if (!d || d->kind!=CD_FIELD || d->guide.hide || sc->kind==CSK_NONE) {
        return r;
    }
    r.shown = 1;
    r.ramp  = sc->kind == CSK_RAMP;
    r.title = cscut(b, CHART_TEXT, chartguidetitle(d), 200*u);
    f32 tw  = cswidth(b, CHART_TEXT, r.title);
    r.n      = r.ramp ? 2 : sc->ncats;
    r.labels = chartalloc<Str>(b->perm, r.n);
    r.widths = chartalloc<f32>(scratch, r.n);
    if (!r.labels || !r.widths) {
        b->full = 1;
        r.n = 0;
        return r;
    }
    f64 most  = d->guide.labellimit;
    f64 limit = most==0 ? 160*u : most<0 ? 1e9 : most*u;
    f32 max   = 0;
    for (i32 i = 0; i < r.n; i++) {
        Str l = {};
        if (r.ramp) {
            ChartTextBuf t = csbuf(b, chartvalbound(d->guide.format));
            if (t.ok) {
                f64 v = i ? sc->hi : sc->lo;
                chartfmtval(&t.b, d->guide.format, d->guide.formattype, sc->type, sc->unit, v);
                l = csdone(b, &t);
            }
        } else {
            l = sc->cats[i];
        }
        r.labels[i] = cscut(b, CHART_SMALL, l, chartf32(csmax(24*u, csmin(limit, width - 14*u))));
        r.widths[i] = cswidth(b, CHART_SMALL, r.labels[i]);
        max = r.widths[i]>max ? r.widths[i] : max;
    }
    f32 body = 14*u + max;
    r.w = 16*u + (tw>body ? tw : body);
    return r;
}

static ChartPaint chartcatpaint(ChartSc *sc, i32 i)
{
    ChartPaint r = chartpaint(CP_SERIES, i);
    if (sc->def && sc->def->scale.nrange) {
        r = chartpaint(CP_RGB);
        r.rgb = sc->def->scale.range[i % sc->def->scale.nrange];
    }
    return r;
}

// The legend at x, y: in a column (right), or in rows to width w. Its
// bottom, and in *maxx its right edge.
static f64 cslegend(ChartScn *s, ChartLegend *lg, f64 x, f64 y, b32 right, f64 w, f64 *maxx)
{
    ChartBuild *b    = s->b;
    ChartSc    *sc   = s->p->sc + CSC_COLOR;
    f32         u    = s->u;
    f32         row  = chartlegendrow(b->m, u);
    ChartPaint  dim  = chartpaint(CP_DIM);
    *maxx = x + cswidth(b, CHART_TEXT, lg->title);
    if (lg->title.len) {
        cstext(b, chartpaint(CP_TEXT), lg->title, CHART_TEXT, x, y, CA_LEFT, CB_TOP);
        y += b->m->lineh[CHART_TEXT] + 4*u;
    }
    if (lg->ramp) {
        i32 const STEPS = 16;
        f64 len = right ? 100*u : csmin(150*u, w - x);
        len = len>STEPS ? len : STEPS;
        f64 lw  = lg->n==2 ? csmax(lg->widths[0], lg->widths[1]) : 0;
        *maxx   = csmax(*maxx, right ? x + 14*u + lw : x + len);
        for (i32 i = 0; i < STEPS; i++) {
            ChartPaint p = chartpaint(CP_RAMP);
            ChartItem *it = csitem(b, CI_RECT, p);
            f64 a = len*i/STEPS;
            f64 e = len*(i+1)/STEPS;
            if (right) {
                p.t = (f32)(1 - (i + 0.5)/STEPS);  // the top is the most
                it->paint = p;
                it->x0 = chartf32(x);
                it->x1 = chartf32(x + 10*u);
                it->y0 = chartf32(y + a);
                it->y1 = chartf32(y + e);
            } else {
                p.t = (f32)((i + 0.5)/STEPS);
                it->paint = p;
                it->x0 = chartf32(x + a);
                it->x1 = chartf32(x + e);
                it->y0 = chartf32(y);
                it->y1 = chartf32(y + 10*u);
            }
        }
        if (lg->n == 2) {
            if (right) {
                cstext(b, dim, lg->labels[1], CHART_SMALL, x + 14*u, y, CA_LEFT, CB_TOP);
                cstext(b, dim, lg->labels[0], CHART_SMALL, x + 14*u, y + len, CA_LEFT, CB_BOTTOM);
                return y + len;
            }
            f64 ly = y + 12*u;
            f64 hx = csmax(x + len, x + lg->widths[0] + 8*u + lg->widths[1]);
            *maxx  = csmax(*maxx, hx);
            cstext(b, dim, lg->labels[0], CHART_SMALL, x, ly, CA_LEFT, CB_TOP);
            cstext(b, dim, lg->labels[1], CHART_SMALL, hx, ly, CA_RIGHT, CB_TOP);
            return ly + b->m->lineh[CHART_SMALL];
        }
        return y + len;
    }

    f64 cx = x;
    for (i32 i = 0; i < lg->n; i++) {
        f64 ew = 14*u + lg->widths[i] + 12*u;
        if (!right && i && cx + ew - 12*u > w) {
            cx = x;
            y += row;
        }
        f64 mid = y + row/2 - 2*u;
        cssymbol(b, sc->marks[i], chartcatpaint(sc, i), cx + 5*u, mid);
        cstext(b, dim, lg->labels[i], CHART_SMALL, cx + 14*u, mid, CA_LEFT, CB_MIDDLE);
        *maxx = csmax(*maxx, cx + 14*u + lg->widths[i]);
        if (right) {
            y += row;
        } else {
            cx += ew;
        }
    }
    return right ? y : y + (lg->n ? row : 0);
}

// The accessible name: the description, else the title, else made from
// the first layer: "Bar chart of Sum of sales by region".
static Str csname(ChartScn *s, ChartChrome *ch)
{
    ChartSpec *sp = s->p->spec;
    if (sp->description.len) {
        return sp->description;
    } else if (sp->title.len) {
        return sp->title;
    }
    static Str const kinds[] = {
        "Bar chart", "Line chart", "Area chart", "Scatter plot",
        "Scatter plot", "Scatter plot", "Rule chart", "Text chart",
        "Strip plot", "Heatmap", "Pie chart",
    };
    ChartPL *pl = s->p->layers;
    Str      kind = s->p->nlayers ? kinds[pl->layer->mark.type] : Str("Chart");
    b32      flip = s->p->nlayers && pl->measure==CC_X;
    Str      of   = flip ? ch->xtitle : ch->ytitle;
    Str      by   = flip ? ch->ytitle : ch->xtitle;
    Str      col  = chartguidetitle(s->p->sc[CSC_COLOR].def);
    if (s->p->sc[CSC_COLOR].def && s->p->sc[CSC_COLOR].def->kind!=CD_FIELD) {
        col = {};
    }
    if (s->p->nlayers && pl->layer->mark.type==CM_ARC) {
        ChartDef *th = pl->layer->enc + CC_THETA;
        kind = pl->layer->mark.inner>0 ? Str("Donut chart") : Str("Pie chart");
        of   = th->kind==CD_FIELD ? th->title : Str{};
        by   = {};
    }
    if (!of.len) {
        of = by;
        by = {};
    }
    ChartTextBuf t = csbuf(s->b, kind.len + of.len + by.len + col.len + 32);
    if (!t.ok) {
        return kind;
    }
    print(&t.b, kind);
    if (of.len) {
        print(&t.b, " of ");
        print(&t.b, of);
    }
    if (by.len) {
        print(&t.b, " by ");
        print(&t.b, by);
    }
    if (col.len && !(col == by) && !(col == of)) {
        print(&t.b, by.len ? Str(" and ") : Str(" by "));
        print(&t.b, col);
    }
    return csdone(s->b, &t);
}


// The scene

// How wide a chart's title and subtitle are.
static f64 cstitlewidth(ChartBuild *b, ChartSpec *sp)
{
    f64 r = 0;
    for (i32 k = 0; k < 2; k++) {
        for (Str t = k ? sp->subtitle : sp->title; t.len;) {
            Cut c = cut(t, '\n');
            r = csmax(r, cswidth(b, k ? CHART_TEXT : CHART_BOLD, c.head));
            t = c.tail;
        }
    }
    return r;
}

// The scene at a width (the column's): the chart takes min(width, its
// own width plus axes and legend), or min(width, 800 units) when its
// width is "container" or not given. With a height too, it is for a
// window of its own: then as wide as that, and a pie fills it. Measures
// text, so the main thread only. Ticks and labels thinned to fit; the
// legend at the right when the plot keeps 60% of the width, else below.
// When perm hasn't the room, why is set and len is 0.
static ChartScene chartscene(Arena *perm, Arena scratch, ChartPrep *p, f32 width, f32 unit,
                             ChartMeasure *m, f32 height = 0)
{
    ChartScene r    = {};
    byte      *save = perm->beg;
    ChartSpec *sp   = p->spec;
    f32        u    = unit>0 && unit<1000 ? unit : 1;
    width = width>0 && width<1e6f ? width : 0;

    ChartBuild b = {};
    b.perm = perm;
    b.m    = m;
    b.u    = u;
    iz cats = 0;
    for (i32 k = 0; k < CSC_N; k++) {
        cats += p->sc[k].ncats;
    }
    iz lines = 0;  // text marks' lines past their first
    for (i32 i = 0; i < p->nlayers; i++) {
        ChartPL *pl = p->layers + i;
        for (iz k = 0; pl->layer->mark.type==CM_TEXT && k<pl->n; k++) {
            lines += cstextlines(pl, pl->mk + k) - 1;
        }
    }
    b.cap   = 4*p->nmarks + 6*cats + lines + 4096;
    b.hcap  = p->nmarks + 1;
    b.items = chartalloc<ChartItem>(perm, b.cap);
    b.hits  = chartalloc<ChartHit>(perm, b.hcap);
    if (!b.items || !b.hits) {
        perm->beg = save;
        r.why = "too much data";
        return r;
    }

    ChartScn s = {};
    s.b = &b;
    s.p = p;
    s.u = u;
    ChartChrome ch = chartchrome(sp, u, m);
    ChartSc    *sx = p->sc + CSC_X;
    ChartSc    *sy = p->sc + CSC_Y;

    // The plot's height, and the y axis's ticks and labels
    f64 ph = ch.plot;
    if (!(sp->height>0) && sp->hstep>0 && chartdiscrete(sy->type) && sy->ncats) {
        f64 grow = (m->lineh[CHART_SMALL]/u + 2)/20;  // rows grow with a larger text
        ph = chartclampf(sp->hstep*u*(ch.yaxisshown ? csmax(grow, 1) : 1)*sy->ncats, u, 1e5*u);
    }
    f64 avail = width;
    f64 own   = 0;
    if (sp->width > 0) {
        own = sp->width*u;
    } else if (sp->wstep>0 && chartdiscrete(sx->type) && sx->ncats) {
        own = chartclampf(sp->wstep*sx->ncats*u, u, 1e5*u);
    }
    b32 polar = 0;  // arcs alone: a square plot, as tall as it is wide
    for (i32 i = 0; i < p->nlayers; i++) {
        polar |= p->layers[i].polar;
    }
    polar &= !sx->kind && !sy->kind;
    if (own==0 && polar && !sp->wcontainer) {
        own = ph;
    }
    if (own == 0) {
        avail = height>0 ? width : csmin(width, 800*u);
    }

    f32 yaxw = 0;
    if (sy->kind) {
        csfit(&b, s.ax+1, sy, ph, 40*u);
        chartrange(s.ax+1, sy->kind==CSK_BAND || sy->kind==CSK_POINT ? 0 : ph,
                   sy->kind==CSK_BAND || sy->kind==CSK_POINT ? ph : 0, 0.1, 0.05);
        if (sy->def->scale.reverse) {
            chartrange(s.ax+1, s.ax[1].r1, s.ax[1].r0, 0.1, 0.05);
        }
        // Labels may take more of the width if the axis says so
        f64 most  = sy->def->guide.labellimit;
        f64 limit = most==0 ? csmin(180*u, avail*0.3) : csmin((most<0 ? 1e6 : most)*u, avail*0.45);
        f64 whole = csmin((most<=0 ? 1e6 : most)*u, avail*0.6);
        f32 lw    = cslabels(&b, s.ax+1, 0, chartf32(csmax(24*u, limit)), chartf32(csmax(24*u, whole)), scratch);
        yaxw = ch.yaxisshown ? lw + 8*u : 0;
    }

    // The width: the plot's, and the legend's place
    ChartLegend lg   = cslegendof(&s, &scratch, width);
    f64         grow = 1;
    if (polar && height>0) {  // a pie as large as there is room for
        f64 side = csmin(height - ch.head - ch.yrow - ch.top - ch.bottom, width - (lg.shown ? lg.w : 0));
        grow = chartclampf(side/ph, 1, 4);
        ph  *= grow;
        own *= grow;
    }
    b32         right = lg.shown;
    f64         legw  = lg.shown ? lg.w : 0;
    f64         total = 0;
    f64         pw    = 0;
    if (lg.shown && p->sc[CSC_COLOR].def->guide.orient==CO_BOTTOM) {
        right = 0;
        legw  = 0;
    }
    if (own>0 && own + yaxw + legw <= width) {
        pw    = own;
        total = own + yaxw + legw;
    } else {
        total = own>0 ? width : avail;
        pw    = total - yaxw - legw;
        if (right && pw < 0.6*total) {
            right = 0;
            pw    = total - yaxw;
        }
    }
    pw = pw>u ? pw : u;
    ph = polar ? csmin(ph, pw) : ph;
    total = csmax(total, yaxw + pw + (right ? legw : 0));

    b.px0 = yaxw;
    b.py0 = ch.head + ch.yrow + ch.top;
    b.px1 = b.px0 + pw;
    b.py1 = b.py0 + ph;
    b.w   = total;
    ChartAx *ay = s.ax + 1;
    if (sy->kind) {
        f64 r0 = ay->r0 + b.py0;
        f64 r1 = ay->r1 + b.py0;
        chartrange(ay, r0, r1, 0.1, 0.05);
    }
    if (sx->kind) {
        csfit(&b, s.ax+0, sx, pw, 80*u);
        b32 rev = sx->def->scale.reverse;
        chartrange(s.ax+0, rev ? b.px1 : b.px0, rev ? b.px0 : b.px1, 0.1, 0.05);
        f64 low = lg.title.len ? m->lineh[CHART_TEXT] + 4*u : 0;  // the legend's last row
        low += lg.ramp ? 100*u : (f32)lg.n*chartlegendrow(m, u) - 4*u;
        s.ax[0].lim0 = 0;
        s.ax[0].lim1 = right && low>ph ? b.px1 + 8*u : total;
        cslabels(&b, s.ax+0, 1, chartf32(csmin(180*u, total*2/3)), chartf32(total), scratch);
        ch.xaxis += ch.xaxisshown ? (f32)(s.ax[0].rows - 1)*m->lineh[CHART_SMALL] : 0;
    }
    if (!sx->kind) {
        s.ax[0].r0 = b.px0;  // a mark without x spans the plot
        s.ax[0].r1 = b.px1;
    }
    if (!sy->kind) {
        s.ax[1].r0 = b.py0;
        s.ax[1].r1 = b.py1;
    }
    for (i32 k = 0; k < 2; k++) {
        ChartSc *off = p->sc + (k ? CSC_YOFF : CSC_XOFF);
        s.off[k].sc   = off->kind ? off : 0;
        s.off[k].kind = off->kind;
    }
    s.cx   = (b.px0 + b.px1)/2;
    s.cy   = (b.py0 + b.py1)/2;
    s.rad  = csmin(b.px1 - b.px0, b.py1 - b.py0)/2;
    s.ring = 0.7*s.rad;
    csscale(&s, grow);
    for (i32 i = 0; i < p->nlayers; i++) {
        ChartMark *k = &p->layers[i].layer->mark;
        if (k->type == CM_ARC) {
            f64 r0 = 0;
            f64 r1 = 0;
            csradii(&s, p->layers + i, &r0, &r1);
            s.ring = r0>0 ? (r0 + r1)/2 : 0.7*r1;  // inside the ring
            break;
        }
    }

    // Items: grid, marks, axes, legend, titles
    csgrid(&s);
    for (i32 i = 0; i < p->nlayers; i++) {
        csmarks(&s, p->layers + i, scratch);
    }
    csaxes(&s, &ch);
    f64 bottom = b.py1 + ch.xaxis + ch.bottom;
    f64 w      = total;
    if (lg.shown) {
        f64 maxx = 0;
        if (right) {
            f64 ly = cslegend(&s, &lg, b.px1 + 16*u, b.py0, 1, w, &maxx);
            bottom = csmax(bottom, ly);
        } else {
            // At the plot's left, or less if its widest entry needs that
            f64 x = csmax(csmin(b.px0, w - (lg.w - 16*u)), 0);
            bottom = cslegend(&s, &lg, x, bottom + 8*u, 0, w, &maxx);
        }
        w = csmax(w, maxx);
    }
    w = csmax(w, csmin(cstitlewidth(&b, sp), width));  // a pie, say, may be narrower
    f64 y = 0;
    ChartPaint text = chartpaint(CP_TEXT);
    for (Str t = sp->title; t.len;) {
        Cut c = cut(t, '\n');
        cstext(&b, text, cscut(&b, CHART_BOLD, c.head, chartf32(w)), CHART_BOLD, 0, y, CA_LEFT, CB_TOP);
        y += m->lineh[CHART_BOLD];
        t  = c.tail;
    }
    for (Str t = sp->subtitle; t.len;) {
        Cut c = cut(t, '\n');
        cstext(&b, chartpaint(CP_DIM), cscut(&b, CHART_TEXT, c.head, chartf32(w)), CHART_TEXT, 0, y, CA_LEFT, CB_TOP);
        y += m->lineh[CHART_TEXT];
        t  = c.tail;
    }
    if (ch.ytitle.len && sy->kind) {
        Str t = cscut(&b, CHART_TEXT, ch.ytitle, chartf32(w));
        cstext(&b, text, t, CHART_TEXT, 0, ch.head, CA_LEFT, CB_TOP);
    }
    r.name = csname(&s, &ch);
    for (iz i = 0; i<b.len && sp->hues; i++) {
        ChartPaint *c = &b.items[i].paint;
        c->kind = c->kind==CP_RGB ? (i32)CP_HUE : c->kind;
    }

    if (b.full) {
        perm->beg = save;
        r = {};
        r.why = "too much data";
        return r;
    }
    r.items = b.items;
    r.len   = b.len;
    r.hits  = b.hits;
    r.nhits = b.nhits;
    r.w     = chartf32(w);
    r.h     = chartf32(bottom);
    r.px0   = chartf32(b.px0);
    r.py0   = chartf32(b.py0);
    r.px1   = chartf32(b.px1);
    r.py1   = chartf32(b.py1);
    return r;
}

// atan2 without libm: an odd polynomial on [0, 1] (error about 1e-5)
// and the octants' symmetries.
static f64 chartatan2(f64 y, f64 x)
{
    f64 ax = x<0 ? -x : x;
    f64 ay = y<0 ? -y : y;
    if (ax==0 && ay==0) {
        return 0;
    }
    f64 a  = ax<ay ? ax/ay : ay/ax;
    f64 s  = a*a;
    f64 r  = ((-0.0464964749*s + 0.15931422)*s - 0.327622764)*s*a + a;
    f64 pi = 3.141592653589793;
    r = ay>ax ? pi/2 - r : r;
    r = x<0 ? pi - r : r;
    return y<0 ? -r : r;
}

// Where a band's top is at x, or at its nearer end.
static f64 chartbandy(ChartItem *it, f64 x)
{
    i32 k = 1;
    for (; k<it->npts-1 && x>it->pts[k].x; k++) {}
    ChartPt a = it->pts[k-1];
    ChartPt b = it->pts[k];
    f64     t = b.x>a.x ? chartclampf((x - a.x)/((f64)b.x - a.x), 0, 1) : 1;
    return a.y + ((f64)b.y - a.y)*t*t*(3 - 2*t);
}

// The square of the distance from (x, y) to a hit: 0 in a box or a band. To
// a band from over or under it that is straight down or up; to an arc, it is
// to the center.
static f64 charthitfar(ChartScene *s, ChartHit *h, f64 x, f64 y)
{
    f64 px = h->x0;  // the nearest place of it
    f64 py = h->y0;
    if (h->kind == CH_BOX) {
        px = chartclampf(x, h->x0, h->x1);
        py = chartclampf(y, h->y0, h->y1);
    } else if (h->kind == CH_LINE) {
        f64 dx  = (f64)h->x1 - h->x0;
        f64 dy  = (f64)h->y1 - h->y0;
        f64 len = dx*dx + dy*dy;
        f64 t   = len>0 ? chartclampf(((x - px)*dx + (y - py)*dy)/len, 0, 1) : 0;
        px += t*dx;
        py += t*dy;
    } else if (h->kind == CH_BAND) {
        ChartItem *it = s->items + h->item;
        px = chartclampf(x, it->pts[0].x, it->pts[it->npts-1].x);
        py = chartbandy(it, px);
        py = chartclampf(y, py, py + it->r1);
    }
    return (x - px)*(x - px) + (y - py)*(y - py);
}

// The hit under (x, y): the last box, arc or band holding it, or line within
// 3, else the nearest box or band within 3, as one may be too thin to hold
// any, line within 6 or point within 12. A band that is less than 3 units high
// holds what it would if it were, but for what is nearer to another such.
// Points that near go before a box they are drawn over if it is a span that
// goes across the plot, and no rule's. -1 for none.
static iz chartpick(ChartScene *s, f32 x, f32 y, f32 unit)
{
    f64 u    = unit>0 ? unit : 1;
    iz  span = -1;
    iz  thin = -1;  // the nearest thin band so far
    f64 near = 9*u*u;
    for (iz i = s->nhits-1; i>=0 && span<0; i--) {
        ChartHit *h   = s->hits + i;
        f64       far = charthitfar(s, h, x, y);
        if (h->kind == CH_BAND) {
            f64 by = (3*u - s->items[h->item].r1)/2;
            if (by>0 && far<=by*by && far<near-1e-6*u*u) {  // not just by rounding
                near = far;
                thin = i;
            }
            if (far == 0) {
                return thin<0 ? i : thin;
            }
        } else if (h->kind==CH_LINE && far<=9*u*u) {
            return i;
        } else if (h->kind==CH_BOX && far==0) {
            f64 e      = u/2;  // a zoomed plot's sides are rounded
            b32 rule   = h->item>=0 && s->items[h->item].kind==CI_SEGMENT;
            b32 across = (h->x0<=s->px0+e && h->x1>=s->px1-e) || (h->y0<=s->py0+e && h->y1>=s->py1-e);
            if (rule || !across) {
                return i;
            }
            span = i;
        } else if (h->kind == CH_ARC) {
            if (far<(f64)h->r0*h->r0 || far>(f64)h->r1*h->r1) {
                continue;
            }
            f64 tau = 2*3.141592653589793;
            f64 a   = chartatan2(x - h->x0, h->y0 - y);  // from 12 o'clock, clockwise
            a = a<0 ? a+tau : a;
            f64 a0 = h->a0 - chartfloor(h->a0/tau)*tau;
            f64 a1 = a0 + (h->a1 - h->a0);
            if ((a>=a0 && a<=a1) || (a+tau>=a0 && a+tau<=a1)) {
                return i;
            }
        }
    }
    if (thin >= 0) {
        return thin;
    }
    f64 best = 144*u*u;
    iz  r    = span;
    for (iz i = span+1; i < s->nhits; i++) {
        ChartHit *h    = s->hits + i;
        f64       far  = charthitfar(s, h, x, y);
        f64       most = h->kind==CH_POINT          ? 144 :
                         h->kind==CH_ARC || span>=0 ? -1  :
                         h->kind==CH_LINE           ? 36  : 9;
        if (far<=best && far<=most*u*u) {
            best = far;
            r    = i;
        }
    }
    return r;
}

// A stroked rect's outline as drawn at fb device pixels a unit: each
// side a filled strip of whole device pixels centered on its edge, as
// hairlines are drawn, so that it meets bars' snapped edges. When the
// sides would overlap (a rect no wider or taller than the stroke), one
// rect over the outline's extent, so that no part is blended twice.
struct ChartFrame {
    f32 x0[4], y0[4], x1[4], y1[4];
    i32 n;
};

static f32 chartpx(f32 v, f32 fb)  // to a device pixel, as chartui snaps
{
    return (f32)(i32)(v*fb + (v>=0 ? 0.5f : -0.5f)) / fb;
}

static ChartFrame chartframe(f32 x0, f32 y0, f32 x1, f32 y1, f32 w, f32 fb)
{
    ChartFrame r = {};
    f32 t = (f32)(i32)(w*fb + 0.5f);
    t = (t<1 ? 1 : t) / fb;
    f32 l = chartpx((x0<x1 ? x0 : x1) - t/2, fb), g = chartpx((x0<x1 ? x1 : x0) - t/2, fb);
    f32 u = chartpx((y0<y1 ? y0 : y1) - t/2, fb), d = chartpx((y0<y1 ? y1 : y0) - t/2, fb);
    f32 sides[4][4] = {
        {l, u,   g+t, u+t},  // top
        {l, d,   g+t, d+t},  // bottom
        {l, u+t, l+t, d},    // left
        {g, u+t, g+t, d},    // right
    };
    if (g<=l+t || d<=u+t) {
        sides[0][3] = d + t;
        r.n = 1;
    } else {
        r.n = 4;
    }
    for (i32 i = 0; i < r.n; i++) {
        r.x0[i] = sides[i][0];
        r.y0[i] = sides[i][1];
        r.x1[i] = sides[i][2];
        r.y1[i] = sides[i][3];
    }
    return r;
}


// The scene as text

// v to one decimal, without a sign on zero
static void printscenef(Buf *b, f32 v)
{
    if (v != v) {
        print(b, "nan");
        return;
    }
    f64 x = v;
    if (!(x>-1e15 && x<1e15)) {
        print(b, x<0 ? Str("-inf") : Str("inf"));
        return;
    }
    i64 t = (i64)(x<0 ? x*10 - 0.5 : x*10 + 0.5);
    if (t < 0) {
        putbyte(b, '-');
        t = -t;
    }
    print(b, t/10);
    if (t%10) {
        putbyte(b, '.');
        putbyte(b, (u8)('0' + t%10));
    }
}

static void printscenept(Buf *b, f32 x, f32 y)
{
    printscenef(b, x);
    putbyte(b, ',');
    printscenef(b, y);
}

static void printscenetext(Buf *b, Str s)
{
    putbyte(b, '"');
    for (iz i = 0; i < s.len; i++) {
        if (s[i] == '\n') {
            print(b, " | ");
        } else {
            putbyte(b, s[i]);
        }
    }
    putbyte(b, '"');
}

static void printpaint(Buf *b, ChartPaint p)
{
    switch (p.kind) {
    case CP_TEXT:   print(b, "text"); break;
    case CP_DIM:    print(b, "dim");  break;
    case CP_RULE:   print(b, "rule"); break;
    case CP_BG:     print(b, "bg");   break;
    case CP_SERIES: putbyte(b, 's'); print(b, (i64)p.index); break;
    case CP_RAMP:   print(b, "ramp"); printscenef(b, p.t); break;
    case CP_RGB:
    case CP_HUE:
        print(b, p.kind==CP_HUE ? Str("hue#") : Str("#"));
        printhex(b, p.rgb & 255, 2);
        printhex(b, p.rgb>>8 & 255, 2);
        printhex(b, p.rgb>>16 & 255, 2);
        break;
    }
    if (p.opacity < 1) {
        putbyte(b, '@');
        printfloat(b, p.opacity, 2);
    }
}

// The scene as text, one item a line, numbers to one decimal, opacity
// and scale to two, for golden tests and the fuzzer's determinism check.
static void printscene(Buf *b, ChartScene *s)
{
    if (s->why.data) {
        print(b, "not drawn: ");
        print(b, s->why);
        putbyte(b, '\n');
        return;
    }
    static Str const kinds[] = {
        "rect", "seg", "path", "fill", "arc", "circle", "square", "text",
        "poly", "band",
    };
    static Str const fonts[]  = {"small", "text", "bold", "smallbold", "slant"};
    static Str const aligns[] = {"left", "center", "right"};
    static Str const bases[]  = {"top", "middle", "bottom"};
    print(b, "chart ");
    printscenef(b, s->w);
    putbyte(b, 'x');
    printscenef(b, s->h);
    print(b, " plot ");
    printscenept(b, s->px0, s->py0);
    putbyte(b, ' ');
    printscenept(b, s->px1, s->py1);
    print(b, s->any ? Str(" any") : Str(""));
    print(b, "\nname ");
    printscenetext(b, s->name);
    putbyte(b, '\n');
    for (iz i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        print(b, kinds[it->kind]);
        putbyte(b, ' ');
        switch (it->kind) {
        case CI_RECT:
        case CI_SEGMENT:
            printscenept(b, it->x0, it->y0);
            putbyte(b, ' ');
            printscenept(b, it->x1, it->y1);
            if (it->r1 > 0) {
                print(b, " r");
                printscenef(b, it->r1);
            }
            break;
        case CI_PATH:
        case CI_FILL:
        case CI_POLY:
        case CI_BAND:
            print(b, (i64)it->npts);
            for (i32 k = 0; k < it->npts; k++) {
                putbyte(b, ' ');
                printscenept(b, it->pts[k].x, it->pts[k].y);
            }
            if (it->kind == CI_BAND) {
                print(b, " h");
                printscenef(b, it->r1);
            }
            break;
        case CI_ARC:
            printscenept(b, it->x0, it->y0);
            print(b, " r");
            printscenef(b, it->r0);
            putbyte(b, '-');
            printscenef(b, it->r1);
            print(b, " a");
            printscenef(b, it->a0);
            putbyte(b, '-');
            printscenef(b, it->a1);
            break;
        case CI_CIRCLE:
        case CI_SQUARE:
            printscenept(b, it->x0, it->y0);
            print(b, " r");
            printscenef(b, it->r1);
            break;
        case CI_TEXT:
            printscenept(b, it->x0, it->y0);
            putbyte(b, ' ');
            printscenetext(b, it->text);
            putbyte(b, ' ');
            print(b, fonts[it->font]);
            if (it->scale>0 && it->scale!=1) {
                print(b, " x");
                printfloat(b, it->scale, 2);
            }
            putbyte(b, ' ');
            print(b, aligns[it->align]);
            putbyte(b, ' ');
            print(b, bases[it->baseline]);
            break;
        }
        if (it->stroke > 0) {
            print(b, " w");
            printscenef(b, it->stroke);
        }
        if (it->dash > 0) {
            print(b, " dash");
            printscenef(b, it->dash);
        }
        putbyte(b, ' ');
        printpaint(b, it->paint);
        if (it->kind == CI_BAND) {
            print(b, " to ");
            printpaint(b, it->last);
        }
        if (it->clip) {
            print(b, " clip");
        }
        putbyte(b, '\n');
    }
    for (iz i = 0; i < s->nhits; i++) {
        ChartHit *h = s->hits + i;
        print(b, "hit ");
        switch (h->kind) {
        case CH_BOX:
        case CH_LINE:
            print(b, h->kind==CH_BOX ? Str("box ") : Str("line "));
            printscenept(b, h->x0, h->y0);
            putbyte(b, ' ');
            printscenept(b, h->x1, h->y1);
            break;
        case CH_POINT:
        case CH_BAND:
            print(b, h->kind==CH_POINT ? Str("point ") : Str("band "));
            printscenept(b, h->x0, h->y0);
            break;
        case CH_ARC:
            print(b, "arc ");
            printscenept(b, h->x0, h->y0);
            print(b, " r");
            printscenef(b, h->r0);
            putbyte(b, '-');
            printscenef(b, h->r1);
            print(b, " a");
            printscenef(b, h->a0);
            putbyte(b, '-');
            printscenef(b, h->a1);
            break;
        }
        print(b, " item ");
        print(b, (i64)h->item);
        putbyte(b, ' ');
        printscenetext(b, h->tip);
        putbyte(b, '\n');
    }
}
