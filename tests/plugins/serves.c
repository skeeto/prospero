// serves: a plugin for the tests of Prospero's debugger, which stop its
// service, and its tool while that waits too: each sleeps for 100 ms. A
// line that they stop at has a comment, //@NAME. (stops.c has none: in an
// engine it would run at any time.)
//
// tests/plugins/build.py builds it with its debug info:
//
//     serves.wasm     -O0, DWARF 4
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("serves.json");

int prospero_service(int len)
{
    int r = len;                       //@service
    r = prospero_sleep(100);           //@rest
    return r;                          //@served
}

int prospero_tool(int len)
{
    int r = len;                       //@tool
    r = prospero_sleep(100);           //@wait
    prospero_reply("0", 1);            //@reply
    return r;                          //@done
}
