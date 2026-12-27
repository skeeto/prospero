// visits: a plugin for the tests of Prospero's debugger, whose lines say how
// often a call comes to them (src/test/dwarfvars_test.cpp): //@N, where a
// breakpoint is to stop as often, however the compiler turned the code about.
// With a dash before it that isn't for optimized code, which may have none for
// the line, and with a plus after it that is for -O2 as well.
//
// tests/plugins/build.py builds it with its debug info:
//
//     visits.wasm      -O0, DWARF 4
//     visitsog.wasm    -Og, DWARF 5
//     visitso.wasm     -O2, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("visits.json");

#define APART  __attribute((noinline)) static

static volatile int zero, sum;

APART int put(int n)
{
    sum += n;
    return sum;
}

// A loop after something else, whose turn is no line's in optimized code
APART void hex(unsigned n, char *text)
{
    n += (unsigned)zero;                        //@1
    for (int i = 0; i < 8; i++) {
        text[i] = "0123456789abcdef"[n >> (28 - i*4) & 15];  //@8
    }
    put(text[0]);                               //@1
}

// One that is all of a call put inline
static void greet(char const *s)
{
    while (*s) {
        put(*s);                                //@6
        s++;                                    //@-6
    }
}

APART void greeting(void)
{
    greet("hello\n");                           //@1+
    put(1);                                     //@1
}

// One that a branch leaves, whose place in the source LLVM gives its end
APART int count(int k)
{
    int r = 1;
    while (k > 0) {
        k--;                                    //@-3
        if (k == 5) {                           //@3+
            break;
        }
        r ^= k;                                 //@3
    }
    do {
        r += 3;                                 //@4
        put(r);                                 //@4+
    } while (r < 12);
    return r;                                   //@1
}

// Those that call a function inline, some before they first turn
static int next(int x)
{
    return x*7 % 11;                            //@7+
}

static void show(int n)
{
    if (n) {
        put(n);                                 //@-5
    } else {
        put(-1);                                //@-2
    }
}

APART void calls(int n)
{
    int x = 2 + zero;
    for (;;) {
        x = next(x);                            //@7+
        if (x == 1) {
            break;
        }
        put(x);                                 //@6
    }
    for (int i = n; i < 4; i++) {
        show(i);                                //@3
    }
    for (int i = n; i < 5; i++) {
        show(i & 2);                            //@4
        put(100);                               //@4
    }
}

// One that is unrolled
APART void turning(void)
{
    for (int i = 0; i < 4; i++) {
        put(i);                                 //@4+
    }
}

// Statements over several lines, whose first has more code after the others'
static int is(int n)
{
    return n == zero;                           //@-3
}

APART int lines(int n)
{
    int r = is(n+1) ||                          //@-1
            is(n+2) ||                          //@-1
            is(n+3);                            //@-1
    put(r);                                     //@1
    return n > 4                                //@-1
         ? n                                    //@-0
         : -n;                                  //@-1
}

int prospero_tool(int len)
{
    static char text[8];
    (void)len;
    hex(0xdeadbeef, text);                      //@1
    greeting();                                 //@1
    put(count(3 + zero));                       //@1
    calls(1);                                   //@1
    turning();                                  //@1
    put(lines(1));                              //@1
    return prospero_reply("ok", 2);
}
