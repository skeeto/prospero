// Edge tests: http_httplib.cpp driven through its C interface, as
// main_posix.cpp drives it, with test-only calls for whom it trusts,
// which the harness itself never has (EDGE_TEST)
//
//   prospero_edgetest get URL [ANCHORS]          one GET: "status N", or
//                                                "error: WHY" (exit 1)
//   prospero_edgetest head URL [ANCHORS]         the same for a HEAD
//   prospero_edgetest post SIZE URL [ANCHORS]    the same for a POST of so
//                                                many bytes
//   prospero_edgetest wait MS URL [ANCHORS]      a GET that waits so long
//                                                for data at most, with 0
//                                                for as long as it takes:
//                                                "status N, M bytes", or
//                                                "error: WHY" (exit 1)
//   prospero_edgetest cancel MS URL [ANCHORS]    a GET cancelled so long
//                                                after it began: "error:
//                                                cancelled at status N, M
//                                                bytes" (exit 1), of what
//                                                had come by then
//   prospero_edgetest many T N URL [ANCHORS]     N GETs, one after another,
//                                                on each of T threads:
//                                                "status N, M times", or
//                                                "error: WHY" (exit 1)
//   prospero_edgetest trust HOST CHAIN [ANCHORS] "trusted", or
//                                                "untrusted: WHY" (exit 1),
//                                                by macOS, and only there
//   prospero_edgetest mute URL [ANCHORS]         a GET without macOS having
//                                                been asked whom it trusts,
//                                                which must fail
//
// CHAIN and ANCHORS are PEM files, the leaf first. With ANCHORS, they
// are trusted in place of the system's anchors; without, whom to trust is
// decided as it would be for the harness. tests/sectrust.py runs these.
//
// Built with EDGE_NET, this is no program of its own, but takes the place
// of http_httplib.cpp in the harness (prospero_nettest), whose connections
// "--selftest net|..." then tests (selftest_io.cpp). There ANCHORS come
// from the environment, as EDGE_ANCHORS, and EDGE_MUTE is as mute.
//
// This is free and unencumbered software released into the public domain.
#define EDGE_TEST 1
#define CPPHTTPLIB_CONNECTION_ATTEMPT_DELAY_MSECOND 0  // race every address
#include "http_httplib.cpp"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <condition_variable>
#include <thread>
#include <vector>

#if EDGE_NET
// Before the harness's main
static int edgeset = [] {
    char *anchors = getenv("EDGE_ANCHORS");
    if (anchors && !httpedge_testanchors(anchors)) {
        fprintf(stderr, "prospero_nettest: no anchors in %s\n", anchors);
        _exit(2);
    }
    #ifdef __APPLE__
    edgemute = !!getenv("EDGE_MUTE");
    #endif
    return 1;
}();
#else

// How a request went, or how far it came
struct Got {
    int         err;      // EDGE_*
    std::string why;      // for an error
    int         status;   // 0 before the head
    int         heads;    // times the head was reported
    ptrdiff_t   headers;  // bytes, of its header lines
    ptrdiff_t   bytes;    // of the body
};

static int gothead(void *ctx, int status, char const *, ptrdiff_t len)
{
    Got *g = (Got *)ctx;
    g->status = status;
    g->heads++;
    g->headers += len;
    return 1;
}

static int gotdata(void *ctx, char const *, ptrdiff_t len)
{
    ((Got *)ctx)->bytes += len;
    return 1;
}

// One request of "scheme://host:port/path", as the harness makes it: on
// the thread that calls, with a connection of its own. A POST has a body.
// It waits for data for readms at most (0: no limit). A response's head
// is reported once, with its headers, or this is an error.
static Got ask(void *edge, char const *method, std::string url,
               std::string body, int readms)
{
    size_t      slash  = url.find('/', url.find("://")+3);
    std::string origin = url.substr(0, slash);
    std::string path   = slash==std::string::npos ? "/" : url.substr(slash);
    char        why[512] = {};
    Got         g = {};
    HttpEdgeReq r = {};
    r.origin    = origin.c_str();
    r.path      = path.c_str();
    r.method    = method;
    r.headers   = "";
    r.body      = body.data();
    r.bodylen   = (ptrdiff_t)body.size();
    r.connectms = 10000;
    r.readms    = readms;
    r.ctx       = &g;
    r.head      = gothead;
    r.data      = gotdata;
    r.err       = why;
    r.errcap    = sizeof(why);
    g.err = httpedge_run(edge, &r);
    g.why = why;
    if (!g.err && (g.heads!=1 || !g.headers)) {
        g.err = EDGE_IO;
        g.why = "its head came " + std::to_string(g.heads) + " times, with " +
                std::to_string(g.headers) + " bytes of headers";
    }
    return g;
}

static Got once(char const *method, std::string url, std::string body, int readms)
{
    void *edge = httpedge_new();
    Got   g    = ask(edge, method, url, body, readms);
    httpedge_free(edge);
    return g;
}

// A GET that waits without a limit, cancelled ms after it began. A cancel
// returns at once, and ends the request soon. One that does neither may
// be stuck for days, so this waits a few seconds for it, then exits.
static Got cancelled(std::string url, int ms)
{
    void                   *edge = httpedge_new();
    std::mutex              mu;
    std::condition_variable cv;
    bool                    called = false;
    bool                    over   = false;
    Got                     g      = {};
    std::thread request([&] {
        Got r = ask(edge, "GET", url, "", 0);
        std::lock_guard<std::mutex> l(mu);
        g    = r;
        over = true;
        cv.notify_all();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    std::thread cancel([&] {
        httpedge_cancel(edge);
        std::lock_guard<std::mutex> l(mu);
        called = true;
        cv.notify_all();
    });

    std::unique_lock<std::mutex> l(mu);
    auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    if (!cv.wait_until(l, until, [&] { return called && over; })) {
        printf("error: %s 5 s after its cancel\n",
               called ? "still running" : "the cancel has not returned");
        fflush(stdout);
        _exit(1);
    }
    l.unlock();
    cancel.join();
    request.join();
    httpedge_free(edge);
    if (g.err == EDGE_CANCEL) {
        g.why += " at status " + std::to_string(g.status) + ", " +
                 std::to_string(g.bytes) + " bytes";
    }
    return g;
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
                Got g = once("GET", url, "", 30000);
                std::lock_guard<std::mutex> l(mu);
                r  = ok ? g : r;
                ok = ok && !g.err;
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
          "       prospero_edgetest head URL [ANCHORS]\n"
          "       prospero_edgetest post SIZE URL [ANCHORS]\n"
          "       prospero_edgetest wait MS URL [ANCHORS]\n"
          "       prospero_edgetest cancel MS URL [ANCHORS]\n"
          "       prospero_edgetest many THREADS N URL [ANCHORS]\n"
          #ifdef __APPLE__
          "       prospero_edgetest trust HOST CHAIN [ANCHORS]\n"
          "       prospero_edgetest mute URL [ANCHORS]\n"
          #endif
          , stderr);
    return 2;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);  // as the harness does
    std::string cmd   = argc>1 ? argv[1] : "";
    int         nargs = cmd=="get"  || cmd=="head"                   ? 3 :
                        cmd=="post" || cmd=="wait" || cmd=="cancel" ? 4 :
                        cmd=="many"                                 ? 5 : 0;
    #ifdef __APPLE__
    nargs    = cmd=="trust" ? 4 : cmd=="mute" ? 3 : nargs;
    edgemute = cmd=="mute";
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

    std::string url = argv[nargs-1];
    int         arg = nargs>3 ? atoi(argv[2]) : 0;
    int         n   = nargs>4 ? atoi(argv[3]) : 0;
    Got         g   = cmd=="post"   ? once("POST", url, std::string((size_t)arg, 'x'), 30000) :
                      cmd=="head"   ? once("HEAD", url, "", 30000) :
                      cmd=="wait"   ? once("GET", url, "", arg) :
                      cmd=="cancel" ? cancelled(url, arg) :
                      cmd=="many"   ? many(arg, n, url)
                                    : once("GET", url, "", 30000);
    if (g.err) {
        printf("error: %s\n", g.why.c_str());
        return 1;
    }
    printf("status %d", g.status);
    if (cmd == "many") {
        printf(", %d times", arg*n);
    } else if (cmd == "wait") {
        printf(", %td bytes", g.bytes);
    }
    printf("\n");
    return 0;
}
#endif
