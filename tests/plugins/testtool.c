// testtool: a plugin for Prospero's tests, which offers tools:
//
//     tt_echo   replies "tt_echo ROLE: ARGS", ARGS as the model wrote them
//     tt_fetch  opens args.url (with args.method, args.body, and
//               args.header as x-token, where {{token}} names the
//               secret), replying with a body "STATUS\nHEAD\nBODY", the
//               body read to its end in reads of 1000 bytes, args.keep
//               bytes of it at most (64 KiB); or "error N" for an
//               import's error N
//     tt_body   replies with a body args.n times, each args.step bytes
//               longer than the last, until one fails, replying
//               "tt_body: N" for what the last returned
//     tt_wait   waits args.ms, replying "waited: N", what sleep returned
//     tt_fail   returns 1, replying "tt_fail failed, as asked"
//     tt_trap   traps
//     tt_display  writes dot.png in its own directory (a 40 by 30
//               gradient) and displays args.text (default a line, the
//               image, a line), replying "tt_display: N" for what display
//               returned; args.mode "twice" displays "first" before it,
//               "clear" displays it then clears it (len 0), "big" 64 KiB
//               and a byte, "none" nothing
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

// tt_body: its bodies, from zeros past the module's own memory.
static int bodies(void)
{
    char      num[24];
    long long n     = number(num, raw(prospero_lit("/input/n"), num, (int)sizeof(num)));
    long long step  = number(num, raw(prospero_lit("/input/step"), num, (int)sizeof(num)));
    long long pages = (n*step + 65535) >> 16;
    char     *zeros = (char *)(__builtin_wasm_memory_grow(0, (unsigned long)pages) << 16);
    int       r     = 0;
    for (long long i = 1; i<=n && !r; i++) {
        r = prospero_reply_body(zeros, (int)(i*step));
    }
    int at = put(out, 0, "tt_body: ", 9);
    prospero_reply(out, putint(out, at, r));
    return 0;
}

// dot.png, a 40 by 30 gradient, as tests/gui.py's pngfixture makes it
static unsigned char dotpng[] = {
    137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,40,0,0,0,30,8,2,0,0,0,
    209,191,203,138,0,0,9,13,73,68,65,84,120,218,13,205,161,174,130,0,0,64,81,
    146,163,24,152,141,228,70,48,48,27,201,141,96,193,38,201,17,44,204,36,201,
    141,205,4,225,78,146,27,155,9,147,163,24,216,44,216,164,24,216,76,52,71,
    48,176,153,104,142,96,97,54,222,59,63,112,4,65,160,39,208,23,24,8,200,2,
    67,129,145,192,88,64,19,152,8,76,5,102,2,115,129,133,192,82,96,37,176,22,
    216,8,108,5,124,129,157,192,94,224,32,112,20,56,9,156,5,46,2,87,129,155,
    192,93,224,33,80,8,60,5,94,2,111,129,90,224,35,240,21,248,9,116,2,130,32,
    210,19,233,139,12,68,100,145,161,200,72,100,44,162,137,76,68,166,34,51,
    145,185,200,66,100,41,178,18,89,139,108,68,182,34,190,200,78,100,47,114,
    16,57,138,156,68,206,34,23,145,171,200,77,228,46,242,16,41,68,158,34,47,
    145,183,72,45,242,17,249,138,252,68,58,241,63,150,232,73,244,37,6,18,178,
    196,80,98,36,49,150,208,36,38,18,83,137,153,196,92,98,33,177,148,88,73,
    172,37,54,18,91,9,95,98,39,177,151,56,72,28,37,78,18,103,137,139,196,85,
    226,38,113,151,120,72,20,18,79,137,151,196,91,162,150,248,72,124,37,126,
    18,157,244,31,203,244,100,250,50,3,25,89,102,40,51,146,25,203,104,50,19,
    153,169,204,76,102,46,179,144,89,202,172,100,214,50,27,153,173,140,47,179,
    147,217,203,28,100,142,50,39,153,179,204,69,230,42,115,147,185,203,60,100,
    10,153,167,204,75,230,45,83,203,124,100,190,50,63,153,78,254,143,21,122,
    10,125,133,129,130,172,48,84,24,41,140,21,52,133,137,194,84,97,166,48,87,
    88,40,44,21,86,10,107,133,141,194,86,193,87,216,41,236,21,14,10,71,133,
    147,194,89,225,162,112,85,184,41,220,21,30,10,133,194,83,225,165,240,86,
    168,21,62,10,95,133,159,66,167,252,199,42,61,149,190,202,64,69,86,25,170,
    140,84,198,42,154,202,68,101,170,50,83,153,171,44,84,150,42,43,149,181,
    202,70,101,171,226,171,236,84,246,42,7,149,163,202,73,229,172,114,81,185,
    170,220,84,238,42,15,149,66,229,169,242,82,121,171,212,42,31,149,175,202,
    79,165,83,255,99,141,158,70,95,99,160,33,107,12,53,70,26,99,13,77,99,162,
    49,213,152,105,204,53,22,26,75,141,149,198,90,99,163,177,213,240,53,118,
    26,123,141,131,198,81,227,164,113,214,184,104,92,53,110,26,119,141,135,70,
    161,241,212,120,105,188,53,106,141,143,198,87,227,167,209,105,255,177,78,
    79,167,175,51,208,145,117,134,58,35,157,177,142,166,51,209,153,234,204,
    116,230,58,11,157,165,206,74,103,173,179,209,217,234,248,58,59,157,189,
    206,65,231,168,115,210,57,235,92,116,174,58,55,157,187,206,67,167,208,121,
    234,188,116,222,58,181,206,71,231,171,243,211,233,244,255,216,160,103,208,
    55,24,24,200,6,67,131,145,193,216,64,51,152,24,76,13,102,6,115,131,133,
    193,210,96,101,176,54,216,24,108,13,124,131,157,193,222,224,96,112,52,56,
    25,156,13,46,6,87,131,155,193,221,224,97,80,24,60,13,94,6,111,131,218,224,
    99,240,53,248,25,116,198,127,108,210,51,233,155,12,76,100,147,161,201,200,
    100,108,162,153,76,76,166,38,51,147,185,201,194,100,105,178,50,89,155,108,
    76,182,38,190,201,206,100,111,114,48,57,154,156,76,206,38,23,147,171,201,
    205,228,110,242,48,41,76,158,38,47,147,183,73,109,242,49,249,154,252,76,
    58,243,63,182,232,89,244,45,6,22,178,197,208,98,100,49,182,208,44,38,22,
    83,139,153,197,220,98,97,177,180,88,89,172,45,54,22,91,11,223,98,103,177,
    183,56,88,28,45,78,22,103,139,139,197,213,226,102,113,183,120,88,20,22,79,
    139,151,197,219,162,182,248,88,124,45,126,22,157,245,31,219,244,108,250,
    54,3,27,217,102,104,51,178,25,219,104,54,19,155,169,205,204,102,110,179,
    176,89,218,172,108,214,54,27,155,173,141,111,179,179,217,219,28,108,142,
    54,39,155,179,205,197,230,106,115,179,185,219,60,108,10,155,167,205,203,
    230,109,83,219,124,108,190,54,63,155,206,254,143,29,122,14,125,135,129,
    131,236,48,116,24,57,140,29,52,135,137,195,212,97,230,48,119,88,56,44,29,
    86,14,107,135,141,195,214,193,119,216,57,236,29,14,14,71,135,147,195,217,
    225,226,112,117,184,57,220,29,30,14,133,195,211,225,229,240,118,168,29,62,
    14,95,135,159,67,231,252,199,46,61,151,190,203,192,69,118,25,186,140,92,
    198,46,154,203,196,101,234,50,115,153,187,44,92,150,46,43,151,181,203,198,
    101,235,226,187,236,92,246,46,7,151,163,203,201,229,236,114,113,185,186,
    220,92,238,46,15,151,194,229,233,242,114,121,187,212,46,31,151,175,203,
    207,165,115,255,99,143,158,71,223,99,224,33,123,12,61,70,30,99,15,205,99,
    226,49,245,152,121,204,61,22,30,75,143,149,199,218,99,227,177,245,240,61,
    118,30,123,143,131,199,209,227,228,113,246,184,120,92,61,110,30,119,143,
    135,71,225,241,244,120,121,188,61,106,143,143,199,215,227,231,209,121,255,
    113,64,47,160,31,48,8,144,3,134,1,163,128,113,128,22,48,9,152,6,204,2,230,
    1,139,128,101,192,42,96,29,176,9,216,6,248,1,187,128,125,192,33,224,24,
    112,10,56,7,92,2,174,1,183,128,123,192,35,160,8,120,6,188,2,222,1,117,192,
    39,224,27,240,11,232,130,255,56,164,23,210,15,25,132,200,33,195,144,81,
    200,56,68,11,153,132,76,67,102,33,243,144,69,200,50,100,21,178,14,217,132,
    108,67,252,144,93,200,62,228,16,114,12,57,133,156,67,46,33,215,144,91,200,
    61,228,17,82,132,60,67,94,33,239,144,58,228,19,242,13,249,133,116,225,127,
    28,209,139,232,71,12,34,228,136,97,196,40,98,28,161,69,76,34,166,17,179,
    136,121,196,34,98,25,177,138,88,71,108,34,182,17,126,196,46,98,31,113,136,
    56,70,156,34,206,17,151,136,107,196,45,226,30,241,136,40,34,158,17,175,
    136,119,68,29,241,137,248,70,252,34,186,232,63,142,233,197,244,99,6,49,
    114,204,48,102,20,51,142,209,98,38,49,211,152,89,204,60,102,17,179,140,89,
    197,172,99,54,49,219,24,63,102,23,179,143,57,196,28,99,78,49,231,152,75,
    204,53,230,22,115,143,121,196,20,49,207,152,87,204,59,166,142,249,196,124,
    99,126,49,93,252,31,39,244,18,250,9,131,4,57,97,152,48,74,24,39,104,9,147,
    132,105,194,44,97,158,176,72,88,38,172,18,214,9,155,132,109,130,159,176,
    75,216,39,28,18,142,9,167,132,115,194,37,225,154,112,75,184,39,60,18,138,
    132,103,194,43,225,157,80,39,124,18,190,9,191,132,46,249,143,83,122,41,
    253,148,65,138,156,50,76,25,165,140,83,180,148,73,202,52,101,150,50,79,89,
    164,44,83,86,41,235,148,77,202,54,197,79,217,165,236,83,14,41,199,148,83,
    202,57,229,146,114,77,185,165,220,83,30,41,69,202,51,229,149,242,78,169,
    83,62,41,223,148,95,74,151,254,199,25,189,140,126,198,32,67,206,24,102,
    140,50,198,25,90,198,36,99,154,49,203,152,103,44,50,150,25,171,140,117,
    198,38,99,155,225,103,236,50,246,25,135,140,99,198,41,227,156,113,201,184,
    102,220,50,238,25,143,140,34,227,153,241,202,120,103,212,25,159,140,111,
    198,47,163,203,254,227,156,94,78,63,103,144,35,231,12,115,70,57,227,28,45,
    103,146,51,205,153,229,204,115,22,57,203,156,85,206,58,103,147,179,205,
    241,115,118,57,251,156,67,206,49,231,148,115,206,185,228,92,115,110,57,
    247,156,71,78,145,243,204,121,229,188,115,234,156,79,206,55,231,151,211,
    229,255,113,65,175,160,95,48,40,144,11,134,5,163,130,113,129,86,48,41,152,
    22,204,10,230,5,139,130,101,193,170,96,93,176,41,216,22,248,5,187,130,125,
    193,161,224,88,112,42,56,23,92,10,174,5,183,130,123,193,163,160,40,120,22,
    188,10,222,5,117,193,167,224,91,240,43,232,138,255,184,164,87,210,47,25,
    148,200,37,195,146,81,201,184,68,43,153,148,76,75,102,37,243,146,69,201,
    178,100,85,178,46,217,148,108,75,252,146,93,201,190,228,80,114,44,57,149,
    156,75,46,37,215,146,91,201,189,228,81,82,148,60,75,94,37,239,146,186,228,
    83,242,45,249,149,116,229,127,92,209,171,232,87,12,42,228,138,97,197,168,
    98,92,161,85,76,42,166,21,179,138,121,197,162,98,89,177,170,88,87,108,42,
    182,21,126,197,174,98,95,113,168,56,86,156,42,206,21,151,138,107,197,173,
    226,94,241,168,40,42,158,21,175,138,119,69,93,241,169,248,86,252,42,186,
    234,63,174,233,213,244,107,6,53,114,205,176,102,84,51,174,209,106,38,53,
    211,154,89,205,188,102,81,179,172,89,213,172,107,54,53,219,26,191,102,87,
    179,175,57,212,28,107,78,53,231,154,75,205,181,230,86,115,175,121,212,20,
    53,207,154,87,205,187,166,174,249,212,124,107,126,53,93,253,31,55,244,26,
    250,13,131,6,185,97,216,48,106,24,55,104,13,147,134,105,195,172,97,222,
    176,104,88,54,172,26,214,13,155,134,109,131,223,176,107,216,55,28,26,142,
    13,167,134,115,195,165,225,218,112,107,184,55,60,26,138,134,103,195,171,
    225,221,80,55,124,26,190,13,191,134,174,249,143,91,122,45,253,150,65,139,
    220,50,108,25,181,140,91,180,150,73,203,180,101,214,50,111,89,180,44,91,
    86,45,235,150,77,203,182,197,111,217,181,236,91,14,45,199,150,83,203,185,
    229,210,114,109,185,181,220,91,30,45,69,203,179,229,213,242,110,169,91,62,
    45,223,150,95,75,215,254,199,29,189,142,126,199,160,67,238,24,118,140,58,
    198,29,90,199,164,99,218,49,235,152,119,44,58,150,29,171,142,117,199,166,
    99,219,225,119,236,58,246,29,135,142,99,199,169,227,220,113,233,184,118,
    220,58,238,29,143,142,162,227,217,241,234,120,119,212,29,159,142,111,199,
    175,163,235,248,3,78,150,255,95,173,11,88,69,0,0,0,0,73,69,78,68,174,66,
    96,130
};

// tt_display: its image written, then its display, as args.mode says.
static int display(void)
{
    static char big[(64<<10) + 1];
    char mode[16];
    int  ml = text(prospero_lit("/input/mode"), mode, (int)sizeof(mode));
    int  w  = prospero_fs_write(prospero_lit("dot.png"), dotpng, (int)sizeof(dotpng),
                                PROSPERO_REPLACE);
    int  r  = 0;
    if (equal(mode, ml, "big")) {
        for (int i = 0; i < (int)sizeof(big); i++) {
            big[i] = 'x';
        }
        r = prospero_display(big, (int)sizeof(big));
    } else if (!equal(mode, ml, "none")) {
        if (equal(mode, ml, "twice")) {
            prospero_display(prospero_lit("first"));
        }
        int n = text(prospero_lit("/input/text"), out, (int)sizeof(out));
        if (!n) {
            n = put(out, 0, "Displayed for you:\n\n![A gradient](dot.png)\n\nThe end.\n", 53);
        }
        r = prospero_display(out, n);
        if (equal(mode, ml, "clear")) {
            r = prospero_display(out, 0);
        }
    }
    int n = put(out, 0, "tt_display: ", 12);
    n = putint(out, n, r);
    if (w) {
        n = put(out, n, ", write ", 8);
        n = putint(out, n, w);
    }
    prospero_reply(out, n);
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
    } else if (equal(name, nl, "tt_body")) {
        return bodies();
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
    } else if (equal(name, nl, "tt_display")) {
        return display();
    }
    prospero_reply(prospero_lit("testtool has no such tool"));
    return 1;
}
