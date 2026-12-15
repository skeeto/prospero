// testplug: a plugin for Prospero's tests, which judges every tool call
// as its setting.mode says:
//
//     pass    no opinion          spin    computes forever (out of fuel)
//     allow   allows it           trap    traps
//     deny    refuses it          slow    computes setting.loops times
//     ask     asks the user               (default 1000000), then passes
//     initfail  declines in prospero_init
//
// Its replies name the tool, so tests can tell whose they are, and it
// logs each call. Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("testplug.json");

static char in[1<<16];
static char mode[32];
static int  modelen;
static long long loops = 1000000;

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

int prospero_init(int len)
{
    if (len > (int)sizeof(in)) {
        return 1;
    }
    prospero_input(in, len);
    modelen = prospero_json_text(in, len, prospero_lit("/config/mode"),
                                 mode, (int)sizeof(mode));
    if (modelen<0 || modelen>(int)sizeof(mode)) {
        modelen = 0;
    }
    char num[24];
    int  n = prospero_json_text(in, len, prospero_lit("/config/loops"),
                                num, (int)sizeof(num));
    if (n>0 && n<=(int)sizeof(num)) {
        loops = 0;
        for (int i = 0; i<n && num[i]>='0' && num[i]<='9'; i++) {
            loops = loops*10 + num[i] - '0';
        }
    }
    prospero_log(PROSPERO_INFO, prospero_lit("testplug: initialized"));
    char said[64];
    int  at = put(said, 0, "testplug: mode ", 15);
    at = put(said, at, mode, modelen);
    prospero_log(PROSPERO_DEBUG, said, at);
    if (equal(mode, modelen, "initfail")) {
        prospero_reply(prospero_lit("testplug declines, as asked"));
        return 1;
    }
    return 0;
}

static volatile long long sink;

// Read in place (PROSPERO_INPUT), where init copies its input out
int prospero_on_tool_call(int len)
{
    (void)len;
    char name[64];
    int  n = prospero_json_text(PROSPERO_INPUT, prospero_lit("/name"),
                                name, (int)sizeof(name));
    if (n<0 || n>(int)sizeof(name)) {
        n = 0;
    }

    char line[128];
    int  at = put(line, 0, prospero_lit("testplug: judging "));
    at = put(line, at, name, n);
    prospero_log(PROSPERO_INFO, line, at);

    char why[128];
    at = 0;
    if (equal(mode, modelen, "allow")) {
        at = put(why, at, prospero_lit("testplug allows "));
        at = put(why, at, name, n);
        prospero_reply(why, at);
        return PROSPERO_ALLOW;
    } else if (equal(mode, modelen, "deny")) {
        at = put(why, at, prospero_lit("testplug refuses "));
        at = put(why, at, name, n);
        prospero_reply(why, at);
        return PROSPERO_DENY;
    } else if (equal(mode, modelen, "ask")) {
        at = put(why, at, prospero_lit("testplug asks about "));
        at = put(why, at, name, n);
        prospero_reply(why, at);
        return PROSPERO_ASK;
    } else if (equal(mode, modelen, "spin")) {
        for (;;) {
            sink++;
        }
    } else if (equal(mode, modelen, "trap")) {
        __builtin_trap();
    } else if (equal(mode, modelen, "slow")) {
        for (long long i = 0; i < loops; i++) {
            sink += i;
        }
    }
    return PROSPERO_PASS;
}

void prospero_fini(void)
{
    prospero_log(PROSPERO_INFO, prospero_lit("testplug: fini"));
}
