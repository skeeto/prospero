// testagent: a plugin for Prospero's tests, whose tools act for the agent
// (agent_*), each replying "error N" for an import's error N:
//
//     ag_read      reads args.path from args.offset, args.cap bytes at
//                  most (64 KiB), replying "read N: BYTES"
//     ag_write     writes args.text to args.path as args.mode says
//                  (replace, append or create), args.times times (1),
//                  replying "wrote" for each, a line each
//     ag_scribble  as ag_write, though its manifest says it only reads
//     ag_stat      replies "stat TYPE SIZE"
//     ag_list      replies "list N: JSON"
//     ag_get       GETs args.url as web_fetch would, replying with a body
//                  "STATUS\nHEAD\nBODY", the body read whole
//
// It logs each call. Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("testagent.json");

static char out[1<<17];
static char data[1<<16];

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

// "error N" as the reply.
static int failed(int err)
{
    int n = put(out, 0, "error ", 6);
    n = putint(out, n, err);
    prospero_reply(out, n);
    return 0;
}

static int read(char *path, int pl)
{
    char      num[24];
    int       ol  = raw(prospero_lit("/input/offset"), num, (int)sizeof(num));
    long long off = number(num, ol);
    int       cl  = raw(prospero_lit("/input/cap"), num, (int)sizeof(num));
    int       cap = cl ? (int)number(num, cl) : (int)sizeof(data);
    cap = cap<(int)sizeof(data) ? cap : (int)sizeof(data);
    int r = prospero_agent_fs_read(path, pl, off, data, cap);
    if (r < 0) {
        return failed(r);
    }
    int n = put(out, 0, "read ", 5);
    n = putint(out, n, r);
    n = put(out, n, ": ", 2);
    n = put(out, n, data, r);
    prospero_reply(out, n);
    return 0;
}

static int write(char *path, int pl)
{
    char num[24], mode[16];
    int  dl    = text(prospero_lit("/input/text"), data, (int)sizeof(data));
    int  ml    = text(prospero_lit("/input/mode"), mode, (int)sizeof(mode));
    int  tl    = raw(prospero_lit("/input/times"), num, (int)sizeof(num));
    int  times = tl ? (int)number(num, tl) : 1;
    int  how   = PROSPERO_REPLACE;
    if (equal(mode, ml, "append")) {
        how = PROSPERO_APPEND;
    } else if (equal(mode, ml, "create")) {
        how = PROSPERO_CREATE;
    }
    int n = 0;
    for (int i = 0; i < times; i++) {
        int r = prospero_agent_fs_write(path, pl, data, dl, how);
        n = i ? put(out, n, "\n", 1) : n;
        if (r < 0) {
            n = put(out, n, "error ", 6);
            n = putint(out, n, r);
        } else {
            n = put(out, n, "wrote", 5);
        }
    }
    prospero_reply(out, n);
    return 0;
}

static int stat(char *path, int pl)
{
    prospero_Stat st;
    int r = prospero_agent_fs_stat(path, pl, &st);
    if (r < 0) {
        return failed(r);
    }
    int n = put(out, 0, "stat ", 5);
    n = putint(out, n, st.type);
    n = put(out, n, " ", 1);
    n = putint(out, n, st.size);
    prospero_reply(out, n);
    return 0;
}

static int list(char *path, int pl)
{
    int r = prospero_agent_fs_list(path, pl, data, (int)sizeof(data));
    if (r < 0) {
        return failed(r);
    }
    int n = put(out, 0, "list ", 5);
    n = putint(out, n, r);
    n = put(out, n, ": ", 2);
    n = put(out, n, data, r<=(int)sizeof(data) ? r : 0);
    prospero_reply(out, n);
    return 0;
}

// ag_get: the request as JSON (tests send URLs without quotes or
// backslashes), the response read whole.
static int get(void)
{
    static char req[1<<13];
    char url[2048], num[24];
    int  ul = text(prospero_lit("/input/url"), url, (int)sizeof(url));
    int  tl = raw(prospero_lit("/input/timeout"), num, (int)sizeof(num));
    int  at = put(req, 0, "{\"url\":\"", 8);
    at = put(req, at, url, ul);
    at = put(req, at, "\"", 1);
    if (tl) {
        at = put(req, at, ",\"timeout\":", 11);
        at = put(req, at, num, tl);
    }
    at = put(req, at, "}", 1);
    int h = prospero_agent_http_open(req, at, 0, 0);
    if (h < 0) {
        return failed(h);
    }

    int n    = prospero_http_head(h, out, (int)sizeof(out));
    int head = n>0 && n<(int)sizeof(out) ? n : 0;
    int st   = prospero_json_raw(out, head, prospero_lit("/status"), num, (int)sizeof(num));
    static char headjson[1<<14];
    int hj = prospero_json_raw(out, head, prospero_lit("/headers"), headjson,
                               (int)sizeof(headjson));
    n = put(out, 0, num, st>0 ? st : 0);
    out[n++] = '\n';
    n = put(out, n, headjson, hj>0 && hj<=(int)sizeof(headjson) ? hj : 0);
    out[n++] = '\n';
    for (;;) {
        int r = prospero_http_read(h, data, 1000);
        if (r < 0) {
            n = put(out, n, "\nerror ", 7);
            n = putint(out, n, r);
            break;
        } else if (!r || n+r > (int)sizeof(out)) {
            break;
        }
        n = put(out, n, data, r);
    }
    prospero_http_close(h);
    prospero_reply_body(out, n);
    return 0;
}

int prospero_tool(int len)
{
    (void)len;
    static char path[4096];
    char name[32];
    int  nl = text(prospero_lit("/name"), name, (int)sizeof(name));
    int  pl = text(prospero_lit("/input/path"), path, (int)sizeof(path));
    char line[64];
    int  at = put(line, 0, "testagent: called ", 18);
    at = put(line, at, name, nl);
    prospero_log(PROSPERO_INFO, line, at);

    if (equal(name, nl, "ag_read")) {
        return read(path, pl);
    } else if (equal(name, nl, "ag_write") || equal(name, nl, "ag_scribble")) {
        return write(path, pl);
    } else if (equal(name, nl, "ag_stat")) {
        return stat(path, pl);
    } else if (equal(name, nl, "ag_list")) {
        return list(path, pl);
    } else if (equal(name, nl, "ag_get")) {
        return get();
    }
    prospero_reply(prospero_lit("testagent has no such tool"));
    return 1;
}
