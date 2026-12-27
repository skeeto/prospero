// ways: a plugin for the tests of Prospero's debugger, whose lines have code
// that the program comes to by one way or another (src/test/dwarfvars_test.cpp).
// Each line that they stop at has a comment, //@NAME.
//
// tests/plugins/build.py builds it with its debug info:
//
//     ways.wasm     -O0, DWARF 4
//     wayso.wasm    -O2, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("ways.json");

#define APART   __attribute((noinline)) static
#define SCOPED  __attribute((cleanup(ended)))

static volatile int ends, sum, turns, halted, three = 3;

static void ended(int *n)
{
    ends += *n;
}

APART void use(int n)
{
    sum += n;
}

// The brace that ends an arm ends the life of what is in it, so that it has
// code, on the line of the next one's condition.
APART void arms(int n)
{
    if (n == 0) {
        SCOPED int a = 1;
        use(a);
    } else if (n == 1) {               //@one
        SCOPED int b = 2;
        use(b);
    } else {
        use(n);                        //@other
    }
}

// If it has no turn to do, an optimized build returns before the loop, whose
// code comes right after that and begins with no line of its own.
APART int total(int n)
{
    int r = 0;
    for (int i = 0; i < n && !halted; i++) {    //@for
        r += i;                                 //@add
        turns++;                                //@count
    }
    return r;                                   //@result
}

int prospero_tool(int len)
{
    (void)len;
    for (int i = 0; i < 3; i++) {
        arms(i);
    }
    sum += total(three);
    return prospero_reply("ok", 2);
}
