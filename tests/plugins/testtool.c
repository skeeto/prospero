// testtool: a plugin for Prospero's tests, which offers tools:
//
//     tt_echo   replies "tt_echo ROLE: ARGS", ARGS as the model wrote them
//     tt_fetch  opens args.url (with args.method, args.body, and
//               args.header as x-token, where {{token}} names the
//               secret), replying with a body "STATUS\nHEAD\nBODY", the
//               body read to its end in reads of 1000 bytes, args.keep
//               bytes of it at most (64 KiB); or "error N" for an
//               import's error N
//     tt_wait   waits args.ms, replying "waited: N", what sleep returned
//     tt_fail   returns 1, replying "tt_fail failed, as asked"
//     tt_trap   traps
//
// With setting.mode workerfail, its workers decline in prospero_init,
// and with initfail, every instance does.
// It logs each call. Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("testtool.json");

static char role[16];
static int  rolelen;
static char out[1<<17];

static int equal(char *a, int alen, char *b)
{
    int i = 0;
    for (; b[i]; i++) {
        if (i>=alen || a[i]!=b[i]) return 0;
    }
    return i == alen;
}

static int put(char *dst, int at, char *s, int len)
{
    for (int i = 0; i < len; i++) {
        dst[at+i] = s[i];
    }
    return at + len;
}

static int putint(char *dst, int at, long long v)
{
    char tmp[24];
    int  n   = 0;
    int  neg = v < 0;
    unsigned long long u = neg ? -(unsigned long long)v : (unsigned long long)v;
    do {
        tmp[n++] = (char)('0' + u%10);
        u /= 10;
    } while (u);
    if (neg) {
        dst[at++] = '-';
    }
    while (n) {
        dst[at++] = tmp[--n];
    }
    return at;
}

static long long number(char *s, int len)
{
    long long v = 0;
    for (int i = 0; i<len && s[i]>='0' && s[i]<='9'; i++) {
        v = v*10 + s[i] - '0';
    }
    return v;
}

// A string member of the input, into dst: its length, or 0 if missing.
static int text(char *ptr, int ptrlen, char *dst, int cap)
{
    int n = prospero_json_text(PROSPERO_INPUT, ptr, ptrlen, dst, cap);
    return n>0 && n<=cap ? n : 0;
}

static int raw(char *ptr, int ptrlen, char *dst, int cap)
{
    int n = prospero_json_raw(PROSPERO_INPUT, ptr, ptrlen, dst, cap);
    return n>0 && n<=cap ? n : 0;
}

int prospero_init(int len)
{
    static char in[1<<14];
    if (len > (int)sizeof(in)) {
        return 1;
    }
    prospero_input(in, len);
    int n = prospero_json_text(in, len, prospero_lit("/role"), role, (int)sizeof(role));
    rolelen = n>0 && n<=(int)sizeof(role) ? n : 0;
    char mode[16];
    int  m = prospero_json_text(in, len, prospero_lit("/config/mode"), mode, (int)sizeof(mode));
    char line[64];
    int  at = put(line, 0, "testtool: initialized as ", 25);
    at = put(line, at, role, rolelen);
    prospero_log(PROSPERO_INFO, line, at);
    if (m>0 && equal(mode, m, "workerfail") && equal(role, rolelen, "worker")) {
        prospero_reply(prospero_lit("testtool declines as a worker, as asked"));
        return 1;
    } else if (m>0 && equal(mode, m, "initfail")) {
        prospero_reply(prospero_lit("testtool declines, as asked"));
        return 1;
    }
    return 0;
}

// tt_fetch: the request built as JSON, the response read whole.
static int fetch(void)
{
    static char req[1<<13];
    static char body[1<<12];
    char url[2048], method[16], header[512], num[24];
    int  ul = text(prospero_lit("/input/url"), url, (int)sizeof(url));
    int  ml = text(prospero_lit("/input/method"), method, (int)sizeof(method));
    int  hl = text(prospero_lit("/input/header"), header, (int)sizeof(header));
    int  bl = text(prospero_lit("/input/body"), body, (int)sizeof(body));
    int  tl = raw(prospero_lit("/input/timeout"), num, (int)sizeof(num));
    long long timeout = number(num, tl);
    int  kl = raw(prospero_lit("/input/keep"), num, (int)sizeof(num));
    long long keep = kl ? number(num, kl) : 1<<16;
    keep = keep<(1<<16) ? keep : 1<<16;

    // Strings go in as they are: tests send no quotes or backslashes
    int at = put(req, 0, "{\"url\":\"", 8);
    at = put(req, at, url, ul);
    at = put(req, at, "\"", 1);
    if (ml) {
        at = put(req, at, ",\"method\":\"", 11);
        at = put(req, at, method, ml);
        at = put(req, at, "\"", 1);
    }
    if (hl) {
        at = put(req, at, ",\"headers\":{\"x-token\":\"", 23);
        at = put(req, at, header, hl);
        at = put(req, at, "\"}", 2);
    }
    if (timeout) {
        at = put(req, at, ",\"timeout\":", 11);
        at = putint(req, at, timeout);
    }
    at = put(req, at, "}", 1);

    int h = prospero_http_open(req, at, body, bl);
    if (h < 0) {
        int n = put(out, 0, "error ", 6);
        n = putint(out, n, h);
        prospero_reply(out, n);
        return 0;
    }
    int n    = prospero_http_head(h, out, (int)sizeof(out));
    int head = n>0 && n<(int)sizeof(out) ? n : 0;
    n = 0;
    int st = prospero_json_raw(out, head, prospero_lit("/status"), num, (int)sizeof(num));
    static char headjson[1<<14];
    int hj = prospero_json_raw(out, head, prospero_lit("/headers"), headjson, (int)sizeof(headjson));
    n = put(out, 0, num, st>0 ? st : 0);
    out[n++] = '\n';
    n = put(out, n, headjson, hj>0 && hj<=(int)sizeof(headjson) ? hj : 0);
    out[n++] = '\n';
    long long total = 0;
    for (;;) {
        static char chunk[1000];
        int r = prospero_http_read(h, chunk, (int)sizeof(chunk));
        if (r < 0) {
            n = put(out, n, "\nerror ", 7);
            n = putint(out, n, r);
            break;
        } else if (!r) {
            break;
        }
        int take = total+r<=keep ? r : (int)(keep - total);
        take = take>0 ? take : 0;
        n = put(out, n, chunk, take);
        total += take;
    }
    prospero_http_close(h);
    prospero_reply_body(out, n);  // past what a reply holds, maybe
    return 0;
}

int prospero_tool(int len)
{
    char name[32];
    int  nl = text(prospero_lit("/name"), name, (int)sizeof(name));
    char line[64];
    int  at = put(line, 0, "testtool: called ", 17);
    at = put(line, at, name, nl);
    prospero_log(PROSPERO_INFO, line, at);
    (void)len;

    if (equal(name, nl, "tt_echo")) {
        int n = put(out, 0, "tt_echo ", 8);
        n = put(out, n, role, rolelen);
        n = put(out, n, ": ", 2);
        int a = text(prospero_lit("/args"), out + n, (int)sizeof(out) - n);
        prospero_reply(out, n + a);
        return 0;
    } else if (equal(name, nl, "tt_fetch")) {
        return fetch();
    } else if (equal(name, nl, "tt_wait")) {
        char num[24];
        int  ml = raw(prospero_lit("/input/ms"), num, (int)sizeof(num));
        int  r  = prospero_sleep((int)number(num, ml));
        int  n  = put(out, 0, "waited: ", 8);
        n = putint(out, n, r);
        prospero_reply(out, n);
        return 0;
    } else if (equal(name, nl, "tt_fail")) {
        prospero_reply(prospero_lit("tt_fail failed, as asked"));
        return 1;
    } else if (equal(name, nl, "tt_trap")) {
        __builtin_trap();
    }
    prospero_reply(prospero_lit("testtool has no such tool"));
    return 1;
}
