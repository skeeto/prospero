// classes: a plugin for the tests of Prospero's debugger, which look at the
// variables of its calls (src/test/dwarfvars_test.cpp): what C++ has that C
// (vars.c) doesn't. Names within namespaces and classes, a member hidden by
// a derived class's, virtual bases, classes described elsewhere, pointers
// to member functions, and integers too wide for 128 bits. Each line that
// they stop at has a comment, //@NAME.
//
// tests/plugins/build.py builds it at -O0 with its debug info:
//
//     classes.wasm    wasm32, DWARF 4      classes64.wasm    wasm64, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("classes.json");

#define KEEP(p)  __asm volatile ("" : : "r"(p) : "memory")
#define APART    __attribute((noinline))

static volatile int state = 1;

namespace one {
    static volatile int state = 111;
    namespace deep { static volatile int level = 5; }
    struct Limits { static int most; int own; };
    int Limits::most = 333;
    APART static int look(int x)
    {
        KEEP(&x);
        return x + state + deep::level + Limits::most;  //@one
    }
}

namespace two {
    static volatile int state = 222;
    struct Limits { static int most; int own; int look(int x); };
    int Limits::most = 444;
    APART int Limits::look(int x)
    {
        KEEP(&x);
        return x + own + state + most;                  //@two
    }
}

struct Animal {
    char const *name;
    int         legs;
};

struct Dog : Animal {
    char const *name;  // hides its base's
    APART int bark(int loud)
    {
        KEEP(&loud);
        return loud + legs + name[0] + Animal::name[0];  //@hidden
    }
};

struct Top                 { int top; };
struct Left  : virtual Top { int left; };
struct Right : virtual Top { int right; };
struct Whole : Left, Right { int whole; };

APART static int diamond(Left *half)
{
    Whole w;
    w.top   = 21;
    w.left  = 22;
    w.right = 23;
    w.whole = 24;
    Right *other = &w;
    KEEP(&w);
    return half->top + other->top;                       //@diamond
}

struct Shape {
    int sides;
    virtual int area(int x);  // with its key function, in no unit of this
    int plain(int x) { return x + sides; }
    int twice(int x) { return 2*x + sides; }
};
int Shape::area(int x) { return x * sides; }

typedef int (Shape::*Method)(int);
typedef int Shape::*Member;

struct Table {
    Method method;
    int    after;
};

typedef enum : unsigned char { NIL, ONE, MANY } Amount;

APART static int members(Shape *s, int pick)
{
    Table  table[3] = {{&Shape::plain, 1}, {&Shape::twice, 2}, {&Shape::area, 3}};
    Member sides    = &Shape::sides;
    Amount list[4]  = {MANY, ONE, NIL, (Amount)9};
    int    grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
    KEEP(table); KEEP(list); KEEP(grid); KEEP(&sides);
    return (s->*table[pick].method)(4) + s->*sides;       //@members
}

APART static int wide(int n)
{
    __extension__ typedef unsigned _BitInt(100) u100;
    __extension__ typedef _BitInt(128)          i128;
    u100          big   = ((u100)5 << 90) + 7;
    i128          minus = -9;
    _Complex int  pair  = {3, 4};
    KEEP(&big); KEEP(&minus); KEEP(&pair);
    return n;                                            //@wide
}

extern "C" int prospero_tool(int)
{
    Dog d;
    d.Animal::name = "base";
    d.name         = "rex";
    d.legs         = 4;
    Whole w;
    w.top = 7;
    Shape s;
    s.sides = 3;
    two::Limits limits;
    limits.own = 6;
    int total = one::look(1) + limits.look(2) + d.bark(3) + diamond(&w);
    total += members(&s, 1) + wide(8) + state;
    KEEP(total);
    prospero_reply((void *)"done", 4);
    return 0;
}
