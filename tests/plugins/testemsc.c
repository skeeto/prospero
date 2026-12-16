// testemsc: a plugin for Prospero's tests that imports from env what
// Emscripten's libc leaves for JavaScript, and offers one tool:
//
//     emsc   calls each, replying with what they gave: "unlinkat R,
//            ftruncate64 R, growth"
//
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("testemsc.json");

#define ENV(name) __attribute((import_module("env"), import_name(#name)))

ENV(__syscall_unlinkat)               int  sys_unlinkat(int, char *, int);
ENV(__syscall_ftruncate64)            int  sys_ftruncate64(int, long long);
ENV(emscripten_notify_memory_growth)  void growth(int);

static int printint(char *p, int v)
{
    char tmp[16];
    int  n = 0, len = 0;
    unsigned u = v<0 ? -(unsigned)v : (unsigned)v;
    do tmp[n++] = (char)('0' + u%10); while (u /= 10);
    if (v < 0) p[len++] = '-';
    while (n) p[len++] = tmp[--n];
    return len;
}

static int append(char *p, char *s)
{
    int n = 0;
    for (; s[n]; n++) p[n] = s[n];
    return n;
}

int prospero_tool(int len)
{
    (void)len;
    char out[64];
    int  n = 0;
    n += append(out+n, "unlinkat ");
    n += printint(out+n, sys_unlinkat(-100, "x", 0));
    n += append(out+n, ", ftruncate64 ");
    n += printint(out+n, sys_ftruncate64(3, 1LL<<40));
    growth(0);
    n += append(out+n, ", growth");
    prospero_reply(out, n);
    return 0;
}
