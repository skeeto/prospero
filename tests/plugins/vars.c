// vars: a plugin for the tests of Prospero's debugger, which look at the
// variables of its calls (src/test/dwarfvars_test.cpp): of every type that
// C has, in blocks within one another, in calls put inline, and as
// optimized code has them. Each line that they stop at has a comment,
// //@NAME. Its tools are vars, which calls each function in turn, and
// crash, which traps three calls down.
//
// tests/plugins/build.py builds it with its debug info:
//
//     vars.wasm    -O0, wasm32, DWARF 4      vars64.wasm    -O0, wasm64, DWARF 5
//     varso.wasm   -O2, wasm32, DWARF 5      varso64.wasm   -O2, wasm64, DWARF 4
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("vars.json");

typedef __INT8_TYPE__    i8;
typedef __UINT8_TYPE__   u8;
typedef __INT16_TYPE__   i16;
typedef __UINT16_TYPE__  u16;
typedef __INT32_TYPE__   i32;
typedef __UINT32_TYPE__  u32;
typedef __INT64_TYPE__   i64;
typedef __UINT64_TYPE__  u64;
typedef __PTRDIFF_TYPE__ iz;

typedef struct {
    u8 *data;
    iz  len;
} Str;

#define S(s)     (Str){(u8 *)s, sizeof(s)-1}
#define KEEP(p)  __asm volatile ("" : : "r"(p) : "memory")
#define APART    __attribute((noinline))
#define INLINE   static inline __attribute((always_inline))

typedef enum { RED, GREEN = 5, BLUE = -3 }         Color;
typedef enum { LOUD = 1, FAST = 2, BRIGHT = 1<<4 } Flags;

typedef struct Node Node;
struct Node {
    Node *next;
    i32   value;
    Str   name;
};

typedef struct {
    u32   kind  : 3;
    i32   delta : 5;
    u64   wide  : 40;
    u32         : 4;
    _Bool last  : 1;
} Bits;

typedef struct {
    i32 kind;
    union {
        double real;
        struct { i16 x, y; };
    };
    union {
        u32 word;
        u8  bytes[4];
    } raw;
} Mixed;

static volatile int total;
static Node         nodes[2] = {{&nodes[1], 10, {(u8 *)"ten", 3}}, {0, 20, {(u8 *)"twenty", 6}}};
static int          hidden   = 42;
static Node *volatile astray = (Node *)0x7fffff00;

INLINE int twice(int n)
{
    int r = n * 2;             //@twice
    KEEP(r);                   //@doubled
    return r;
}

INLINE int fourfold(int n)
{
    int half = twice(n);       //@half
    return twice(half);        //@fourfold
}

static int triple(int n)
{
    return 3 * n;
}

APART static i64 scalars(int count, char letter)
{
    i8              tiny  = -5;
    u8              octet = 200;
    i16             small = -3000;
    u16             port  = 65535;
    u32             mask  = 0xfffffff0;
    i64             far   = -((i64)1 << 40);
    u64             most  = (u64)-1;
    _Bool           yes   = 1;
    float           third = 0.1f;
    double          pi    = 3.141592653589793;
    double          none  = __builtin_nan("");
    float           least = -__builtin_inff();
    long double     quad  = 1.5L;
    __int128        huge  = (__int128)1 << 100;
    __int128        minus = -7;
    unsigned char   ascii = 'z';
    Color           color = BLUE;
    Color           other = (Color)9;
    Flags           flags = (Flags)(LOUD | BRIGHT);
    double _Complex both  = __builtin_complex(1.0, -2.5);
    int const       fixed = 11;
    KEEP(&tiny);  KEEP(&octet); KEEP(&small); KEEP(&port);  KEEP(&mask);  KEEP(&far);
    KEEP(&most);  KEEP(&yes);   KEEP(&third); KEEP(&pi);    KEEP(&none);  KEEP(&least);
    KEEP(&quad);  KEEP(&huge);  KEEP(&minus); KEEP(&ascii); KEEP(&color); KEEP(&other);
    KEEP(&flags); KEEP(&both);  KEEP(&fixed);
    return count + letter;     //@scalars
}

APART static int structs(Node given)
{
    Node    last       = {0, 3, S("last")};
    Node    first      = {&last, 1, S("first")};
    Node   *list       = &first;
    Node  **where      = &list;
    Bits    bits       = {5, -9, 0xabcdef0123, 1};
    Mixed   mixed      = {.kind=2, .x=-1, .y=7, .raw.word=0x64636261};
    Str     text       = S("a \"quote\"\n\x01\xff \xcf\x80");
    Str     empty      = {0};
    char    word[8]    = "hello";
    i32     grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
    Str     words[2]   = {S("one"), S("two")};
    i32   (*row)[3]    = &grid[1];
    int   (*call)(int) = triple;
    void   *any        = &first;
    char   *message    = "a message";
    char   *wild       = (char *)0x7fffff00;
    double  steps[3]   = {0.5, 1, 1e100};
    Color   colors[2]  = {RED, GREEN};
    struct { int a, b; } pair = {1, 2};
    KEEP(&given); KEEP(&last);  KEEP(&first); KEEP(&list);  KEEP(&where);   KEEP(&bits);
    KEEP(&mixed); KEEP(&text);  KEEP(&empty); KEEP(word);   KEEP(grid);     KEEP(words);
    KEEP(&row);   KEEP(&call);  KEEP(&any);   KEEP(&message); KEEP(&wild);  KEEP(steps);
    KEEP(colors); KEEP(&pair);
    return call(given.value);  //@structs
}

APART static int lengths(int n)
{
    i32 squares[n];
    for (int i = 0; i < n; i++) {
        squares[i] = i * i;
    }
    KEEP(squares);
    return squares[n-1];       //@lengths
}

APART static int scopes(int x)
{
    static int calls = 6;
    int        y     = x + 1;
    calls++;
    {
        int x = y * 10;
        {
            char *x = "inner";
            KEEP(x);
            total += x[0];     //@inner
        }
        KEEP(x);
        total += x;            //@middle
    }
    for (int i = 0; i < 2; i++) {
        int y = i + 100;
        KEEP(y);
        total += y;            //@turn
    }
    KEEP(y);
    return x + y + calls;      //@outer
}

APART static int inlines(int n)
{
    int a = fourfold(n);       //@inlines
    int b = twice(a + 1);      //@again
    return a + b;              //@inlined
}

APART static iz spaces(Str s)
{
    iz n = 0;
    for (; s.len && *s.data==' '; n++) {
        s.data++;              //@space
        s.len--;
    }
    KEEP(n);
    return n + s.len;          //@spaces
}

// Fails three calls down, by a pointer that is only an operand of Wasm's
// at -O2.
APART static int crash(Node *at, int depth)
{
    int here = depth * 10;
    KEEP(here);
    if (!depth) {
        Node *lost = astray;
        return lost->value;    //@crash
    }
    return crash(at->next ? at->next : at, depth - 1) + here;  //@crashing
}

int prospero_tool(int len)
{
    (void)len;
    char name[16] = {0};
    prospero_json_text(PROSPERO_INPUT, "/name", 5, name, sizeof(name));
    if (name[0] == 'c') {
        return crash(nodes, 2);
    }
    total += (int)scalars(3, 'q');
    total += structs(nodes[1]);
    total += lengths(4);
    total += scopes(1);
    total += inlines(5);
    total += (int)spaces(S("  two"));
    total += hidden;
    prospero_reply("done", 4);
    return 0;
}
