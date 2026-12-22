// lines: a plugin whose judgments fail where Prospero's tests know, for
// the source lines that its debug info gives a trace. The tests find a
// line by its comment, //@NAME. Judging a call with little input goes
// down three calls and traps in lines.h. One with more than 300 bytes
// traps in one of two places here, which optimizing makes one place, of
// neither's line.
//
// tests/plugins/build.py builds it four ways, with its debug info:
//
//     lines.wasm     wasm32, -O0, DWARF 4     lines64.wasm   wasm64, -O0, DWARF 5
//     lineso.wasm    wasm32, -O2, DWARF 5     lineso64.wasm  wasm64, -O2, DWARF 4
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"
#include "lines.h"

static __attribute((noinline)) int down(int n)
{
    if (n > 0) {
        return down(n-1) + 1;  //@down
    }
    return die(n);  //@die
}

int prospero_on_tool_call(int len)
{
    if (len > 100000) {
        __builtin_trap();
    } else if (len > 300) {
        __builtin_trap();  //@long
    }
    return down(2);  //@call
}
