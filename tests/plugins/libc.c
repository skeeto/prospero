// libc: a plugin for Prospero's tests built with wasi-libc, as a WASI
// reactor, which offers one tool:
//
//     libc {mode}
//       print    printf's lines, one in two writes, and fprintf's to
//                stderr: replies "printed N", N its constructor's count
//       sleep    poll 20 ms, timed by clock_gettime: "slept MS ms, R"
//                (nanosleep needs compiler-rt's __muloti4, which LLVM's
//                wasm32 builtins have, but Homebrew's LLVM lacks)
//       time     "time T", time(0)
//       malloc   a megabyte malloc'd, filled and summed: "sum S"
//       exit     printf's a line without its newline, then exit(4)
//
// Build with tests/plugins/build.py, which needs wasi-libc.
//
// This is free and unencumbered software released into the public domain.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <poll.h>
#include "../../plugins/prospero.h"

prospero_manifest("libc.json");

static int count;  // a constructor's: _initialize ran it

__attribute((constructor))
static void init(void)
{
    count = 100;
}

PROSPERO_EXPORT_(prospero_tool)
int prospero_tool(int len)
{
    static char out[256];
    char        mode[16] = {0};
    int         n = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/mode"),
                                       mode, (int)sizeof(mode) - 1);
    (void)len;
    if (n<=0 || n>=(int)sizeof(mode)) {
        mode[0] = 0;
    }

    if (!strcmp(mode, "print")) {
        printf("libc: printf %d\n", count++);
        printf("libc: a line ");
        fflush(stdout);
        printf("in two writes\n");
        fprintf(stderr, "libc: to stderr, %s\n", "unbuffered");
        n = snprintf(out, sizeof(out), "printed %d", count);
    } else if (!strcmp(mode, "sleep")) {
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        int r = poll(0, 0, 20);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        long long ms = (t1.tv_sec - t0.tv_sec)*1000LL + (t1.tv_nsec - t0.tv_nsec)/1000000;
        n = snprintf(out, sizeof(out), "slept %lld ms, %d", ms, r);
    } else if (!strcmp(mode, "time")) {
        n = snprintf(out, sizeof(out), "time %lld", (long long)time(0));
    } else if (!strcmp(mode, "malloc")) {
        int            size = 1 << 20;
        unsigned char *p    = malloc((size_t)size);
        long long      sum  = 0;
        memset(p, 3, (size_t)size);
        for (int i = 0; i < size; i++) {
            sum += p[i];
        }
        free(p);
        n = snprintf(out, sizeof(out), "sum %lld", sum);
    } else if (!strcmp(mode, "exit")) {
        printf("libc: exiting, without a newline");
        exit(4);
    } else {
        n = snprintf(out, sizeof(out), "libc has no such mode");
        prospero_reply(out, n);
        return 1;
    }
    prospero_reply(out, n);
    return 0;
}
