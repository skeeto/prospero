// zeroed: a plugin for the tests of Prospero's debugger, which look at
// arrays and a struct that begin as zeros and are then filled in, in
// optimized code (src/test/dwarfvars_test.cpp). For these, clang's debug
// info has one constant, 0, for the whole of a variable and the whole of
// its life. That of a union or a struct without an array is its value.
// Each line that they stop at has a comment, //@NAME.
//
// tests/plugins/build.py builds it with its debug info:
//
//     zeroedo.wasm    -O2, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("zeroed.json");

#define APART  __attribute((noinline)) static

static volatile int seen;

typedef struct {
    short v[2];
} Two;

typedef union {
    int   i;
    float f;
} Word;

APART void use(int x)
{
    seen = x;                          //@use
}

APART int squares(int n)
{
    int all[8] = {0};
    int sum    = 0;
    for (int i = 0; i < n; i++) {
        all[i & 7] = i*i + 1;
        use(all[i & 7]);               //@squares
        sum += all[i & 7];
    }
    return sum;
}

APART int pair(int n)
{
    int both[2] = {0};
    both[n & 1] = n;
    use(both[n & 1]);                  //@pair
    return both[0] - both[1];
}

APART int two(int n)
{
    Two t = {0};
    t.v[n & 1] = (short)n;
    use(t.v[n & 1]);                   //@two
    return t.v[0] - t.v[1];
}

APART int word(int n)
{
    Word w = {.f = 1.5f};
    use(n);                            //@word
    return w.i ^ n;
}

typedef struct {
    int i;
} One;

APART int one(int n)
{
    One o = {0};
    use(n);                            //@one
    return o.i ^ n;
}

int prospero_tool(int len)
{
    (void)len;
    int r = squares(3 + seen) + pair(5) + two(7) + word(9) + one(11);
    return r<0 ? 1 : prospero_reply("ok", 2);
}
