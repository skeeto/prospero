// testplug: a plugin for Prospero's tests, which judges every tool call
// as its setting.mode says:
//
//     pass    no opinion          spin    computes forever (out of fuel)
//     allow   allows it           trap    traps
//     deny    refuses it          slow    computes setting.loops times
//     ask     asks the user               (default 1000000), then passes
//     initfail  declines in prospero_init
//     sleep   sleeps 100 ms in init and 200 ms in each judgment, passing
//     sleepy  sleeps 60 s in each judgment, then logs what sleep returned
//     fs      runs the file operation a shell call's command names
//             ("OP PATH [TEXT]", below) and refuses the call, replying
//             with the result
//     records appends each record it gets to records.jsonl in its own
//             directory, logging its kind and the count dropped before it
//     finiwait  sleeps in prospero_fini, logging what sleep returned
//     finitrap  traps in prospero_fini
//     peek    reads the file the call names (its path) as the agent
//             would, logging what agent_fs_read returned, and refuses
//             the call if the file says "DO NOT EDIT"
//     peekwrite  tries agent_fs_write on that path, logging what it
//             returned, and passes
//     agentinit  tries agent_fs_stat in prospero_init and on its first
//             record, logging what it returned
//     notify  tries prospero_notify in init, and at its first turn.end
//             record a notice for a session that isn't, a job_read of a
//             job that isn't, then a notice that wakes, logging what
//             each returned
//     notifymany  at its first turn.end record, 9 notices that don't
//             wake, logging what each returned
//     display tries prospero_display in init, in each judgment and at
//             its first record, logging what it returned (only a tool's
//             call may display)
//     compact tries prospero_compact in init and in each judgment; at
//             its first turn record, while there is too little to
//             summarize; and at its first turn.end record, for a session
//             that isn't, with unknown flags, with a focus too long, then
//             one that wakes, and once more, logging what each returned
//     compactlater  at its first turn.end record, a compaction that
//             doesn't wake, logging what it returned
//     summary tries PROSPERO_SUMMARY at its first turn record, while it
//             would save too little; and at its first turn.end record,
//             a blank one, none, the flag on a notice, one too long,
//             then one that wakes, and once more, logging what each
//             returned
//     summarystep  at its sixth tool.end record, a summary for the turn
//             at work, logging what it returned
//     summarygo  at each turn.end record, once the test says so, a
//             summary for the first session, logging what it returned
//     summarytitle  at each title record, a summary that wakes, logging
//             what it returned
//
// Its manifest offers the search kind testsearch, whose encode POSTs
// {"query", "max"} to URL/search?key={{key}}, with {{key}} in the
// x-test-key header too, and whose decode replies with the response as
// it is, for the fake to answer with hits. The search modes vary that:
//
//     searchdecline  encode declines         searchtrap  decode traps
//     searchorigin   to another origin       searchjunk  decode replies
//     searchother    names {{other}}                     with no hits
//     searchsleep    encode sleeps, logging what sleep returned, first
//
// The fs operations: read PATH, write PATH TEXT, append PATH TEXT,
// create PATH TEXT, stat PATH, list PATH, mkdir PATH, remove PATH. The
// reply is "OP -> RESULT", with what was read, listed or stated after a
// colon.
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

static void logint(char *what, int whatlen, long long v)
{
    char line[96];
    int  at = put(line, 0, what, whatlen);
    at = putint(line, at, v);
    prospero_log(PROSPERO_INFO, line, at);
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
    } else if (equal(mode, modelen, "agentinit")) {
        prospero_Stat st;
        logint(prospero_lit("testplug: agent_fs_stat in init returned "),
               prospero_agent_fs_stat(prospero_lit("."), &st));
    } else if (equal(mode, modelen, "sleep")) {
        logint(prospero_lit("testplug: init slept, "), prospero_sleep(100));
    } else if (equal(mode, modelen, "notify")) {
        logint(prospero_lit("testplug: notify in init returned "),
               prospero_notify(prospero_lit("x"), prospero_lit("x"), 0));
    } else if (equal(mode, modelen, "display")) {
        logint(prospero_lit("testplug: display in init returned "),
               prospero_display(prospero_lit("x")));
    } else if (equal(mode, modelen, "compact")) {
        logint(prospero_lit("testplug: compact in init returned "),
               prospero_compact(prospero_lit("x"), 0, 0, 0));
    }
    return 0;
}

static volatile long long sink;
static char buf[1<<16];

// A word of s from *at, past spaces; *at moves past it.
static int word(char *s, int len, int *at, char **w)
{
    while (*at<len && s[*at]==' ') (*at)++;
    *w = s + *at;
    int beg = *at;
    while (*at<len && s[*at]!=' ') (*at)++;
    return *at - beg;
}

// The fs mode: an operation from the command, its result as the reply.
static void fsop(char *cmd, int len)
{
    int   at = 0;
    char *op, *path;
    int   oplen   = word(cmd, len, &at, &op);
    int   pathlen = word(cmd, len, &at, &path);
    at += at<len;  // the space before the text
    char *text    = cmd + at;
    int   textlen = len - at;

    long long r    = PROSPERO_EINVAL;
    char     *out  = 0;
    int       outn = 0;
    prospero_Stat st;
    if (equal(op, oplen, "read")) {
        r = prospero_fs_read(path, pathlen, 0, buf, (int)sizeof(buf));
        out  = buf;
        outn = r>0 ? (int)r : 0;
    } else if (equal(op, oplen, "write")) {
        r = prospero_fs_write(path, pathlen, text, textlen, PROSPERO_REPLACE);
    } else if (equal(op, oplen, "append")) {
        r = prospero_fs_write(path, pathlen, text, textlen, PROSPERO_APPEND);
    } else if (equal(op, oplen, "create")) {
        r = prospero_fs_write(path, pathlen, text, textlen, PROSPERO_CREATE);
    } else if (equal(op, oplen, "stat")) {
        r = prospero_fs_stat(path, pathlen, &st);
        if (!r) {
            int n = put(buf, 0, prospero_lit("size "));
            n = putint(buf, n, st.size);
            n = put(buf, n, prospero_lit(" type "));
            n = putint(buf, n, st.type);
            n = put(buf, n, prospero_lit(" mtime "));
            n = putint(buf, n, st.mtime > 0);
            out  = buf;
            outn = n;
        }
    } else if (equal(op, oplen, "list")) {
        r = prospero_fs_list(path, pathlen, buf, (int)sizeof(buf));
        out  = buf;
        outn = r>0 && r<=(int)sizeof(buf) ? (int)r : 0;
    } else if (equal(op, oplen, "mkdir")) {
        r = prospero_fs_mkdir(path, pathlen);
    } else if (equal(op, oplen, "remove")) {
        r = prospero_fs_remove(path, pathlen);
    }

    static char reply[1<<16];
    int n = put(reply, 0, op, oplen);
    n = put(reply, n, prospero_lit(" -> "));
    n = putint(reply, n, r);
    if (out) {
        n = put(reply, n, prospero_lit(": "));
        outn = outn < (int)sizeof(reply)-n ? outn : (int)sizeof(reply)-n;
        n = put(reply, n, out, outn);
    }
    prospero_reply(reply, n);
    prospero_log(PROSPERO_INFO, reply, n<200 ? n : 200);
}

// Whether s holds what.
static int holds(char *s, int len, char *what)
{
    int n = 0;
    for (; what[n]; n++) {}
    for (int i = 0; i+n <= len; i++) {
        if (equal(s+i, n, what)) {
            return 1;
        }
    }
    return 0;
}

// Read in place (PROSPERO_INPUT), where init copies its input out
int prospero_on_tool_call(int len)
{
    (void)len;
    if (equal(mode, modelen, "compact")) {
        logint(prospero_lit("testplug: compact in a judgment returned "),
               prospero_compact(prospero_lit("x"), 0, 0, 0));
        return PROSPERO_PASS;
    }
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
    if (equal(mode, modelen, "display")) {
        logint(prospero_lit("testplug: display in a judgment returned "),
               prospero_display(prospero_lit("x")));
    }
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
    } else if (equal(mode, modelen, "sleep")) {
        logint(prospero_lit("testplug: slept, "), prospero_sleep(200));
    } else if (equal(mode, modelen, "sleepy")) {
        logint(prospero_lit("testplug: sleep returned "), prospero_sleep(60000));
        logint(prospero_lit("testplug: then sleep returned "), prospero_sleep(1));
    } else if (equal(mode, modelen, "peek") || equal(mode, modelen, "peekwrite")) {
        static char path[1<<12];
        int p = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/path"),
                                   path, (int)sizeof(path));
        p = p>=0 && p<=(int)sizeof(path) ? p : 0;
        if (equal(mode, modelen, "peekwrite")) {
            logint(prospero_lit("testplug: agent_fs_write returned "),
                   prospero_agent_fs_write(path, p, prospero_lit("x"), PROSPERO_REPLACE));
            return PROSPERO_PASS;
        }
        int r = prospero_agent_fs_read(path, p, 0, buf, (int)sizeof(buf));
        logint(prospero_lit("testplug: agent_fs_read returned "), r);
        if (r>0 && holds(buf, r, "DO NOT EDIT")) {
            at = put(why, at, prospero_lit("testplug refuses "));
            at = put(why, at, name, n);
            at = put(why, at, prospero_lit(": the file says DO NOT EDIT"));
            prospero_reply(why, at);
            return PROSPERO_DENY;
        }
    } else if (equal(mode, modelen, "fs")) {
        static char cmd[1<<12];
        int c = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/command"),
                                   cmd, (int)sizeof(cmd));
        if (c>=0 && c<=(int)sizeof(cmd)) {
            fsop(cmd, c);
        }
        return PROSPERO_DENY;
    }
    return PROSPERO_PASS;
}

static int same(char *a, int alen, char *b, int blen)
{
    int i = 0;
    for (; i<alen && i<blen && a[i]==b[i]; i++) {}
    return i==alen && i==blen;
}

// Give a session's summary, for the record at hand, in modes: summary,
// at the first turn's end, to an idle session, after those refused;
// summarystep, at the sixth tool.end, as its turn goes on; summarygo, at
// each turn's end, once the test makes the file goN in the plugin's
// folder, N the turn's number, but not if it makes noN, and for a
// session other than the first seen, the first's; summarytitle, as the
// test names the session, with PROSPERO_WAKE.
static void summarize(void)
{
    static int  early, late, tools, firstn;
    static char first[64];
    char ev[16], sid[64], num[24];
    int  evn  = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/ev"),
                                   ev, (int)sizeof(ev));
    int  sidn = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/sid"),
                                   sid, (int)sizeof(sid));
    int  numn = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/record/turn"),
                                  num, (int)sizeof(num));
    evn = evn<0 || evn>(int)sizeof(ev) ? 0 : evn;
    if (sidn<=0 || sidn>(int)sizeof(sid)) {
        return;
    }
    if (equal(mode, modelen, "summarystep")) {
        tools += equal(ev, evn, "tool.end");
        if (tools==6 && !late) {
            late = 1;
            logint(prospero_lit("testplug: summary for a step returned "),
                   prospero_compact(sid, sidn, prospero_lit("STEP-SUMMARY"),
                                    PROSPERO_SUMMARY));
        }
        return;
    }
    if (equal(mode, modelen, "summarytitle")) {
        if (equal(ev, evn, "title")) {
            logint(prospero_lit("testplug: summary at a title returned "),
                   prospero_compact(sid, sidn, prospero_lit("TITLE-SUMMARY"),
                                    PROSPERO_SUMMARY|PROSPERO_WAKE));
        }
        return;
    }
    if (equal(mode, modelen, "summarygo")) {
        if (!equal(ev, evn, "turn.end") || numn<=0 || numn>(int)sizeof(num)) {
            return;
        } else if (!firstn) {
            firstn = put(first, 0, sid, sidn);
        }
        char line[96];
        int  at = put(line, 0, prospero_lit("go"));
        at = put(line, at, num, numn);
        int other = !same(sid, sidn, first, firstn);
        char no[96];
        int  noat = put(no, 0, prospero_lit("no"));
        noat = put(no, noat, num, numn);
        prospero_Stat st;
        while (!other && prospero_fs_stat(line, at, &st)) {
            if (!prospero_fs_stat(no, noat, &st) || prospero_sleep(20)) {
                return;  // or out of time
            }
        }
        at = put(line, 0, prospero_lit("testplug: summary "));
        at = other ? put(line, at, prospero_lit("for another"))
                   : put(line, at, num, numn);
        at = put(line, at, prospero_lit(" returned "));
        logint(line, at, prospero_compact(first, firstn, prospero_lit("LATE-SUMMARY"),
                                          PROSPERO_SUMMARY));
        return;
    }
    if (!early && equal(ev, evn, "turn")) {
        early = 1;
        logint(prospero_lit("testplug: early summary returned "),
               prospero_compact(sid, sidn, prospero_lit("too soon"), PROSPERO_SUMMARY));
    } else if (!late && equal(ev, evn, "turn.end")) {
        late = 1;
        logint(prospero_lit("testplug: blank summary returned "),
               prospero_compact(sid, sidn, prospero_lit(
                                " \r\n\n## Files (kept by the harness)\r\n"
                                "- read notread.txt\r\n"),
                                PROSPERO_SUMMARY));
        logint(prospero_lit("testplug: no summary returned "),
               prospero_compact(sid, sidn, 0, 0, PROSPERO_SUMMARY));
        logint(prospero_lit("testplug: notify with a summary's flag returned "),
               prospero_notify(sid, sidn, prospero_lit("x"), PROSPERO_SUMMARY));
        static char big[(64<<10) + 1];
        for (int i = 0; i < (int)sizeof(big); i++) {
            big[i] = 'x';
        }
        logint(prospero_lit("testplug: summary too long returned "),
               prospero_compact(sid, sidn, big, (int)sizeof(big), PROSPERO_SUMMARY));
        logint(prospero_lit("testplug: summary returned "),
               prospero_compact(sid, sidn, prospero_lit(
                                "## Goal\r\nIDLE-SUMMARY \x1b]0;kept\r\n\r\n"
                                "## Files (kept by the harness)\r\n"
                                "- read notread.txt\r\n\r\n"
                                "## Next steps\r\nWait for the user.\r\n"),
                                PROSPERO_SUMMARY|PROSPERO_WAKE));
        logint(prospero_lit("testplug: summary again returned "),
               prospero_compact(sid, sidn, prospero_lit("again"), PROSPERO_SUMMARY));
    }
}

// Each record, a line of records.jsonl, in the records mode.
int prospero_on_record(int len)
{
    (void)len;
    static int once;
    if (equal(mode, modelen, "display") && !once++) {
        logint(prospero_lit("testplug: display in a record returned "),
               prospero_display(prospero_lit("x")));
    }
    if (equal(mode, modelen, "agentinit") && !once++) {
        prospero_Stat st;
        logint(prospero_lit("testplug: agent_fs_stat in a record returned "),
               prospero_agent_fs_stat(prospero_lit("."), &st));
    }
    if (equal(mode, modelen, "compactlater")) {
        static int done;
        char ev[16], sid[64];
        int  evn  = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/ev"),
                                       ev, (int)sizeof(ev));
        int  sidn = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/sid"),
                                       sid, (int)sizeof(sid));
        if (!done && equal(ev, evn<0 ? 0 : evn, "turn.end") && sidn>0 &&
                sidn<=(int)sizeof(sid)) {
            done = 1;
            logint(prospero_lit("testplug: compact later returned "),
                   prospero_compact(sid, sidn, prospero_lit("the later focus"), 0));
        }
        return 0;
    }
    if (equal(mode, modelen, "compact")) {
        static int early, late;
        char ev[16], sid[64];
        int  evn  = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/ev"),
                                       ev, (int)sizeof(ev));
        int  sidn = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/sid"),
                                       sid, (int)sizeof(sid));
        evn = evn<0 ? 0 : evn;
        if (sidn<=0 || sidn>(int)sizeof(sid)) {
            return 0;
        } else if (!early && equal(ev, evn, "turn")) {
            early = 1;
            logint(prospero_lit("testplug: early compact returned "),
                   prospero_compact(sid, sidn, 0, 0, 0));
        } else if (!late && equal(ev, evn, "turn.end")) {
            late = 1;
            logint(prospero_lit("testplug: compact for no session returned "),
                   prospero_compact(prospero_lit("nosuchsession"), 0, 0, 0));
            logint(prospero_lit("testplug: compact with flags returned "),
                   prospero_compact(sid, sidn, 0, 0, 4));
            static char longfocus[5000];
            for (int i = 0; i < (int)sizeof(longfocus); i++) {
                longfocus[i] = 'x';
            }
            logint(prospero_lit("testplug: compact too long returned "),
                   prospero_compact(sid, sidn, longfocus, (int)sizeof(longfocus), 0));
            logint(prospero_lit("testplug: compact returned "),
                   prospero_compact(sid, sidn, prospero_lit("\x1b[1mthe idle focus\x1b[0m"),
                                    PROSPERO_WAKE));
            logint(prospero_lit("testplug: compact again returned "),
                   prospero_compact(sid, sidn, prospero_lit("again"), 0));
        }
        return 0;
    }
    if (equal(mode, modelen, "summary") || equal(mode, modelen, "summarystep") ||
            equal(mode, modelen, "summarygo") || equal(mode, modelen, "summarytitle")) {
        summarize();
        return 0;
    }
    if (equal(mode, modelen, "notify") || equal(mode, modelen, "notifymany")) {
        static int told;
        char ev[16], sid[64];
        int  evn  = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/ev"),
                                       ev, (int)sizeof(ev));
        int  sidn = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/sid"),
                                       sid, (int)sizeof(sid));
        if (told || !equal(ev, evn<0 ? 0 : evn, "turn.end") || sidn<=0 ||
                sidn>(int)sizeof(sid)) {
            return 0;
        }
        told = 1;
        if (equal(mode, modelen, "notifymany")) {
            for (int i = 0; i < 9; i++) {
                char text[32];
                int  at = put(text, 0, prospero_lit("quiet notice "));
                at = putint(text, at, i);
                logint(prospero_lit("testplug: quiet notify returned "),
                       prospero_notify(sid, sidn, text, at, 0));
            }
            return 0;
        }
        logint(prospero_lit("testplug: notify for no session returned "),
               prospero_notify(prospero_lit("nosuchsession"), prospero_lit("x"),
                               PROSPERO_WAKE));
        char b[8];
        logint(prospero_lit("testplug: job_read of no job returned "),
               prospero_job_read(sid, sidn, 99, 0, b, (int)sizeof(b)));
        logint(prospero_lit("testplug: notify returned "),
               prospero_notify(sid, sidn, prospero_lit("\x1b[1mtestplug woke you\x1b[0m"),
                               PROSPERO_WAKE));
        return 0;
    }
    if (!equal(mode, modelen, "records")) {
        return 0;
    }
    static char rec[1<<16];
    int n = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/record"),
                              rec, (int)sizeof(rec) - 1);
    if (n<0 || n>(int)sizeof(rec)-1) {
        prospero_log(PROSPERO_WARN, prospero_lit("testplug: a record too long"));
        return 0;
    }
    rec[n++] = '\n';
    int r = prospero_fs_write(prospero_lit("records.jsonl"), rec, n, PROSPERO_APPEND);

    char ev[32];
    int  evn = prospero_json_text(PROSPERO_INPUT, prospero_lit("/record/ev"),
                                  ev, (int)sizeof(ev));
    evn = evn>=0 && evn<=(int)sizeof(ev) ? evn : 0;
    char num[24];
    int  dn = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/dropped"),
                                num, (int)sizeof(num));
    dn = dn>=0 && dn<=(int)sizeof(num) ? dn : 0;
    char line[128];
    int  at = put(line, 0, prospero_lit("testplug: record "));
    at = put(line, at, ev, evn);
    at = put(line, at, prospero_lit(" dropped "));
    at = put(line, at, num, dn);
    at = put(line, at, prospero_lit(" appended "));
    at = putint(line, at, r);
    prospero_log(PROSPERO_DEBUG, line, at);
    return 0;
}

// The search kind: a POST of {"query", "max"} to URL/search, with the
// key in the URL and a header.
int prospero_search_encode(int len)
{
    (void)len;
    static char url[1<<12], q[1<<12], max[24], req[1<<14], body[1<<13];
    int un = prospero_json_text(PROSPERO_INPUT, prospero_lit("/url"), url, (int)sizeof(url));
    int qn = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/query"), q, (int)sizeof(q));
    int mn = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/max"), max, (int)sizeof(max));
    if (un<0 || un>(int)sizeof(url) || qn<0 || qn>(int)sizeof(q) ||
            mn<0 || mn>(int)sizeof(max)) {
        prospero_reply(prospero_lit("testplug: no url, query or max"));
        return 1;
    }
    for (; un>0 && url[un-1]=='/'; un--) {}

    if (equal(mode, modelen, "searchsleep")) {
        logint(prospero_lit("testplug: encode sleep returned "), prospero_sleep(10));
    } else if (equal(mode, modelen, "searchdecline")) {
        prospero_reply(prospero_lit("testplug declines the search"));
        return 1;
    }
    int at = put(req, 0, prospero_lit("{\"method\": \"POST\", \"url\": \""));
    if (equal(mode, modelen, "searchorigin")) {
        at = put(req, at, prospero_lit("https://elsewhere.example"));
    } else {
        at = put(req, at, url, un);
    }
    at = put(req, at, prospero_lit("/search?key={{key}}\", \"headers\": {"
                                   "\"content-type\": \"application/json\", "
                                   "\"x-test-key\": \"{{"));
    at = equal(mode, modelen, "searchother") ? put(req, at, prospero_lit("other"))
                                             : put(req, at, prospero_lit("key"));
    at = put(req, at, prospero_lit("}}\"}}"));
    prospero_reply(req, at);

    int bn = put(body, 0, prospero_lit("{\"query\": "));
    bn = put(body, bn, q, qn);
    bn = put(body, bn, prospero_lit(", \"max\": "));
    bn = put(body, bn, max, mn);
    bn = put(body, bn, prospero_lit("}"));
    prospero_reply_body(body, bn);
    prospero_log(PROSPERO_INFO, prospero_lit("testplug: encoded a search"));
    return 0;
}

int prospero_search_decode(int len)
{
    (void)len;
    static char body[1<<16];
    if (equal(mode, modelen, "searchtrap")) {
        __builtin_trap();
    }
    int n = prospero_body(body, (int)sizeof(body));
    if (n<0 || n>(int)sizeof(body)) {
        prospero_reply(prospero_lit("testplug: the response is too long"));
        return 1;
    } else if (equal(mode, modelen, "searchjunk")) {
        prospero_reply(prospero_lit("not json"));
        return 0;
    }
    prospero_reply(body, n);
    logint(prospero_lit("testplug: decoded bytes "), n);
    return 0;
}

void prospero_fini(void)
{
    prospero_log(PROSPERO_INFO, prospero_lit("testplug: fini"));
    if (equal(mode, modelen, "finiwait")) {
        logint(prospero_lit("testplug: fini sleep returned "), prospero_sleep(1));
    } else if (equal(mode, modelen, "finitrap")) {
        __builtin_trap();
    }
}
