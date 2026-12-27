// Edge tests: http_httplib.cpp driven through its C interface, as
// main_posix.cpp drives it, with test-only calls for whom it trusts,
// which the harness itself never has (EDGE_TEST)
//
//   prospero_edgetest get URL [ANCHORS]          one GET: "status N", or
//                                                "error: WHY" (exit 1)
//   prospero_edgetest post SIZE URL [ANCHORS]    the same for a POST of so
//                                                many bytes
//   prospero_edgetest many T N URL [ANCHORS]     N GETs, one after another,
//                                                on each of T threads:
//                                                "status N, M times", or
//                                                "error: WHY" (exit 1)
//   prospero_edgetest trust HOST CHAIN [ANCHORS] "trusted", or
//                                                "untrusted: WHY" (exit 1),
//                                                by macOS, and only there
//
// CHAIN and ANCHORS are PEM files, the leaf first. With ANCHORS, they
// are trusted in place of the system's anchors; without, whom to trust is
// decided as it would be for the harness. tests/sectrust.py runs these.
//
// This is free and unencumbered software released into the public domain.
#define EDGE_TEST 1
#include "http_httplib.cpp"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <thread>
#include <vector>

static int gothead(void *ctx, int s, char const *, ptrdiff_t) { *(int *)ctx = s; return 1; }
static int gotdata(void *, char const *, ptrdiff_t)           { return 1; }

struct Got {
    int         status;  // 0 for an error
    std::string why;
};

// One request of "scheme://host:port/path", as the harness makes it: on
// the thread that calls, with a connection of its own. A POST has a body.
static Got ask(char const *method, std::string url, std::string body)
{
    size_t      slash  = url.find('/', url.find("://")+3);
    std::string origin = url.substr(0, slash);
    std::string path   = slash==std::string::npos ? "/" : url.substr(slash);
    char        why[512] = {};
    int         status   = 0;
    HttpEdgeReq r = {};
    r.origin    = origin.c_str();
    r.path      = path.c_str();
    r.method    = method;
    r.headers   = "";
    r.body      = body.data();
    r.bodylen   = (ptrdiff_t)body.size();
    r.connectms = 10000;
    r.readms    = 30000;
    r.ctx       = &status;
    r.head      = gothead;
    r.data      = gotdata;
    r.err       = why;
    r.errcap    = sizeof(why);
    void *edge = httpedge_new();
    int   err  = httpedge_run(edge, &r);
    httpedge_free(edge);
    return {err==EDGE_OK ? status : 0, why};
}

// n GETs, one after another, on each of so many threads at once: the last
// one's outcome, or the first error.
static Got many(int threads, int n, std::string url)
{
    std::mutex               mu;
    Got                      r  = {};
    bool                     ok = true;
    std::vector<std::thread> ts;
    for (int i = 0; i < threads; i++) {
        ts.emplace_back([&] {
            for (int j = 0; j < n; j++) {
                Got g = ask("GET", url, "");
                std::lock_guard<std::mutex> l(mu);
                r  = ok ? g : r;
                ok = ok && g.status;
            }
        });
    }
    for (std::thread &t : ts) {
        t.join();
    }
    return r;
}

static int usage()
{
    fputs("usage: prospero_edgetest get URL [ANCHORS]\n"
          "       prospero_edgetest post SIZE URL [ANCHORS]\n"
          "       prospero_edgetest many THREADS N URL [ANCHORS]\n"
          #ifdef __APPLE__
          "       prospero_edgetest trust HOST CHAIN [ANCHORS]\n"
          #endif
          , stderr);
    return 2;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);  // as the harness does
    std::string cmd   = argc>1 ? argv[1] : "";
    int         nargs = cmd=="get" ? 3 : cmd=="post" ? 4 : cmd=="many" ? 5 : 0;
    #ifdef __APPLE__
    nargs = cmd=="trust" ? 4 : nargs;
    #endif
    if (!nargs || argc<nargs || argc>nargs+1) {
        return usage();
    }

    if (argc>nargs && !httpedge_testanchors(argv[nargs])) {
        fprintf(stderr, "prospero_edgetest: no anchors in %s\n", argv[nargs]);
        return 2;
    }

    #ifdef __APPLE__
    if (cmd == "trust") {
        char why[512] = {};
        int  r = httpedge_testtrust(argv[3], argv[2], why, sizeof(why));
        if (r < 0) {
            fprintf(stderr, "prospero_edgetest: no certificates in %s\n", argv[3]);
            return 2;
        }
        if (!r) {
            printf("untrusted: %s\n", why);
            return 1;
        }
        printf("trusted\n");
        return 0;
    }
    #endif

    std::string url     = argv[nargs-1];
    int         threads = cmd=="many" ? atoi(argv[2]) : 1;
    int         n       = cmd=="many" ? atoi(argv[3]) : 1;
    Got         g       = cmd=="post" ? ask("POST", url, std::string((size_t)atoi(argv[2]), 'x'))
                                      : many(threads, n, url);
    if (!g.status) {
        printf("error: %s\n", g.why.c_str());
        return 1;
    }
    printf("status %d", g.status);
    if (cmd == "many") {
        printf(", %d times", threads*n);
    }
    printf("\n");
    return 0;
}
