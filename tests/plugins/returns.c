// returns: a plugin for the tests of Prospero's debugger, which step out
// of a call that a loop follows at once, one that begins a function put
// inline (src/test/dwarfvars_test.cpp). Each line that they stop at has a
// comment, //@NAME.
//
// tests/plugins/build.py builds it with its debug info:
//
//     returnso.wasm    -O2, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("returns.json");

#define APART  __attribute((noinline)) static

static volatile int turns, pings;

APART int poll(void)
{
    return ++turns % 3 == 0;           //@poll
}

static inline void waitfor(void)
{
    while (!poll()) {                  //@while
    }
}

APART void ping(void)
{
    pings++;                           //@ping
}                                      //@pingend

APART void pong(void)
{
    pings--;                           //@pong
}

APART void calls(void)
{
    ping();                            //@pinged
    waitfor();                         //@waited
    pong();                            //@ponged
}                                      //@called

int prospero_tool(int len)
{
    (void)len;
    calls();
    return prospero_reply("ok", 2);
}
