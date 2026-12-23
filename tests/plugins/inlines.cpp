// inlines: a plugin for the tests of Prospero's debugger, which step
// through its calls that are put inline (src/test/dwarfvars_test.cpp),
// those where a line has little code or none of its own: a call that
// begins with a loop, or comes first in one, calls of calls on one line,
// one whose code is in several parts, and those of a library that call
// back. Each line that they stop at has a comment, //@NAME.
//
// It judges every tool too, passing each. Of its own, inlines has a display
// and a reply of 100,000 bytes, get opens args.request as the agent would,
// replying "y" or "n", and sleep takes a minute (tests/scenarios.py).
//
// tests/plugins/build.py builds it with its debug info:
//
//     inlines.wasm    -O0, DWARF 4      inlineso.wasm    -O2, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"
#include "include/c++/library.h"

prospero_manifest("inlines.json");

#define APART    __attribute((noinline)) static
#define INLINE   static inline __attribute((always_inline))

static volatile int cells[8];
static char         text[] = "12345";
static char         big[100000];

INLINE void put(int x)
{
    cells[2] = x;                      //@put
}

APART void turns(void)
{
    for (;;) {                         //@for
        cells[0] += 1;                //@turn
        put(7);                        //@puts
        if (cells[0] > 2) break;       //@last
    }
}

INLINE int length(char *s)
{
    int n = 0;                         //@zero
    while (s[n]) {                     //@while
        cells[3] = n++;                //@counting
    }
    return n;                          //@counted
}

APART int count(char *s)
{
    cells[1] = 1;                      //@count
    int n = length(s);                 //@length
    cells[1] = n;                      //@after
    return n;                          //@done
}

INLINE int more(int x)
{
    return x + cells[1];               //@more
}

APART int twice(int x)
{
    int r = more(more(x));             //@twice
    return r + cells[4];               //@twiced
}

INLINE void swap(int i)
{
    int t = cells[i];                  //@swap
    cells[i]   = cells[i+1];
    cells[i+1] = t;
}

APART void parts(int x)
{
    if (x > 3) {                       //@parts
        swap(1);                       //@one
        cells[5] = x;
    } else {
        cells[6] = x;
        swap(1);                       //@two
    }
    swap(1);                           //@three
    cells[7] += 1;                    //@parted
}

APART int own(int x)
{
    cells[0] = x;                      //@own
    return x + 1;                      //@owned
}

APART int calls(int x)
{
    int r = mixed([](int v) {          //@mixed
        return v + cells[1];           //@lambda
    }, own, x);
    r += applied(own, r) + more(r);    //@applied
    return r;                          //@called
}

extern "C" int prospero_on_tool_call(int)
{
    return PROSPERO_PASS;
}

extern "C" int prospero_tool(int)
{
    char name[16] = {};
    prospero_json_text(PROSPERO_INPUT, (char *)"/name", 5, name, sizeof(name));
    if (name[0] == 's') {
        return prospero_sleep(60000);
    } else if (name[0] == 'g') {
        int n = prospero_json_raw(PROSPERO_INPUT, (char *)"/input/request", 14,
                                  big, sizeof(big));
        int h = prospero_agent_http_open(big, n, 0, 0);
        prospero_reply((void *)(h==PROSPERO_EDENIED ? "n" : "y"), 1);
        return 0;
    }
    __builtin_memset(big, 'x', sizeof(big));
    turns();
    int r = count(text);
    r += twice(r);
    parts(2);
    parts(5);
    r += calls(r);
    cells[0] = r;
    prospero_display((void *)"**shown**", 9);
    prospero_reply_body(big, sizeof(big));  //@reply
    return 0;
}
