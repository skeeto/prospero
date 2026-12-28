// testserve: a plugin for Prospero's tests, with work of its own. What a
// call of its service does is in the file do of its own directory, which
// its tool tv_do {text} writes:
//
//     return N            returns N
//     fail TEXT           returns PROSPERO_EFAIL, replying TEXT
//     trap                traps
//     sleep MS [N]        waits, returning N, or what sleep returned
//     hang                waits again and again, cancelled or not
//     burn                computes, and waits a little, again and again
//     fetch N URL         opens URL up to N times, one after another
//     open N URL          opens URL, leaves it so, and returns N
//     stream N URL        opens URL, reads until it ends, and returns N
//     tell FLAGS SID TEXT leaves SID's agent the notice TEXT, once,
//                         taken or not: the file is then removed
//     fill FLAGS SID TEXT the same, but again until one isn't taken
//     none                calls an import it may not
//
// and without the file, it returns 3600000, logging the local time's
// offset that it was given, as tv_do replies with its own to the text
// offset, writing nothing. Each call logs its number in
// its instance, and what it does, "service 1: return 0", and what an
// import returned, "service 1: tell -> 0". Its other tools are tv_fail,
// which fails, and tv_wait {ms}, which waits, and it judges calls, logging
// each, and takes records, logging the first: all of them would be more
// than a log takes in a busy second, which the lines above may then miss.
//
// With setting.mode servicefail, its service's instance declines in
// prospero_init, with servicetrap, it traps there, and with servicehang,
// it waits there for good, as its main one does for 5 seconds with
// mainslow. With recordtell, a record that has the word in it that the
// file record begins with, "WORD FLAGS SID TEXT", has it leave that
// notice a fifth of a second later, and log "record: tell -> 0".
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero_util.h"

prospero_manifest("testserve.json");

static u8  rolebuf[16];
static Str role;
static i64 calls;       // of the service, in its instance
static b32 recordtell;
static b32 took;        // a record

static void note(Arena scratch, Str head, Str tail)
{
    Out o = newout(&scratch);
    if (calls) {
        print(&o, S("service "));
        printi64(&o, calls);
    } else {
        print(&o, S("record"));
    }
    print(&o, S(": "));
    print(&o, head);
    print(&o, tail);
    logstr(PROSPERO_INFO, outstr(&o));
}

// Log what an import returned, and return it.
static i32 noted(Arena scratch, Str what, i32 got)
{
    Out o = newout(&scratch);
    print(&o, S(" -> "));
    printi64(&o, got);
    note(scratch, what, outstr(&o));
    return got;
}

static i32 openurl(Arena scratch, Str url)
{
    Out o = newout(&scratch);
    print(&o, S("{\"url\": "));
    printjson(&o, url);
    print(&o, S("}"));
    Str req = outstr(&o);
    return prospero_http_open(req.data, (int)req.len, 0, 0);
}

static Str offset(Arena *a)
{
    Out o = newout(a);
    printi64(&o, utcoffset(*a));
    return outstr(&o);
}

static void hang(void)
{
    for (;;) {
        prospero_sleep(1000);
    }
}

// Leave a notice as args has it, FLAGS SID TEXT, and remove file, which
// said so, or with fill, as many as are taken. Returns what came of the
// last.
static i32 tell(Arena scratch, Str args, Str file, b32 fill)
{
    Cut c     = cut(args, ' ');
    i32 flags = (i32)parseint(c.head, 0);
    i32 r     = 0;
    c = cut(c.tail, ' ');
    prospero_fs_remove((char *)file.data, (int)file.len);
    do {
        r = prospero_notify((char *)c.head.data, (int)c.head.len, c.tail.data,
                            (int)c.tail.len, flags);
    } while (fill && !r);
    return noted(scratch, S("tell"), r);
}

int prospero_init(int len)
{
    (void)len;
    Arena a    = newarena();
    Str   r    = jsontext(&a, INPUT, S("/role"));
    Str   mode = jsontext(&a, INPUT, S("/config/mode"));
    affirm(r.len <= countof(rolebuf));
    for (iz i = 0; i < r.len; i++) {
        rolebuf[i] = r.data[i];
    }
    role = (Str){rolebuf, r.len};
    recordtell = equals(mode, S("recordtell"));
    logstr(PROSPERO_INFO, concat(&a, S("testserve: initialized as "), role));
    if (equals(role, S("service")) && equals(mode, S("servicefail"))) {
        return reply(S("testserve declines as the service, as asked"), 1);
    } else if (equals(role, S("service")) && equals(mode, S("servicetrap"))) {
        __builtin_trap();
    } else if (equals(role, S("service")) && equals(mode, S("servicehang"))) {
        hang();
    } else if (equals(role, S("main")) && equals(mode, S("mainslow"))) {
        return prospero_sleep(5000);
    }
    return 0;
}

void prospero_fini(void)
{
    Arena a = newarena();
    logstr(PROSPERO_INFO, concat(&a, S("testserve: let go as "), role));
}

int prospero_service(int len)
{
    Arena a = newarena();
    calls++;
    u8 *buf = allocbytes(&a, 1<<12);
    i32 n   = prospero_input(buf, 1<<12);
    if (n!=len || !startswith((Str){buf, n}, S("{\"utc_offset\":"))) {
        return reply(S("its input isn't {\"utc_offset\":N}"), PROSPERO_EFAIL);
    }
    n = prospero_fs_read(prospero_lit("do"), 0, buf, 1<<12);
    if (n < 0) {
        note(a, S("nothing, offset "), offset(&a));
        return 3600000;
    }
    Str line = trim((Str){buf, n});
    Cut c    = cut(line, ' ');
    note(a, line, S(""));
    if (equals(c.head, S("return"))) {
        b32 neg = startswith(c.tail, S("-"));
        i32 r   = (i32)parseint(cuthead(c.tail, neg), 0);
        return neg ? -r : r;
    } else if (equals(c.head, S("fail"))) {
        return reply(c.tail, PROSPERO_EFAIL);
    } else if (equals(c.head, S("trap"))) {
        __builtin_trap();
    } else if (equals(c.head, S("sleep"))) {
        c = cut(c.tail, ' ');
        i32 r = noted(a, S("sleep"), prospero_sleep(parseint(c.head, 0)));
        return r<0 || !c.ok ? r : (i32)parseint(c.tail, 0);
    } else if (equals(c.head, S("hang"))) {
        hang();
    } else if (equals(c.head, S("burn"))) {
        for (volatile i32 x = 0;; x++) {
            if (x%100000 == 0) {
                prospero_sleep(1);
            }
        }
    } else if (equals(c.head, S("fetch"))) {
        c = cut(c.tail, ' ');
        for (i64 i = parseint(c.head, 1); i > 0; i--) {
            i32 h = openurl(a, c.tail);
            if (h < 0) {
                return noted(a, S("fetch"), h);
            }
            prospero_http_close(h);
        }
        return noted(a, S("fetch"), 0);
    } else if (equals(c.head, S("open"))) {
        c = cut(c.tail, ' ');
        i32 h = noted(a, S("open"), openurl(a, c.tail));
        return h<0 ? h : (i32)parseint(c.head, 0);
    } else if (equals(c.head, S("stream"))) {
        c = cut(c.tail, ' ');
        i32 h = openurl(a, c.tail);
        i32 r = h;
        for (; h>=0 && (r = prospero_http_read(h, buf, 1<<12))>0;) {}
        noted(a, S("stream"), r);
        return (i32)parseint(c.head, 0);
    } else if (equals(c.head, S("tell"))) {
        return tell(a, c.tail, S("do"), 0) ? 3600000 : 0;
    } else if (equals(c.head, S("fill"))) {
        tell(a, c.tail, S("do"), 1);
        return 3600000;
    } else if (equals(c.head, S("none"))) {
        noted(a, S("job_read"), prospero_job_read(prospero_lit("s1"), 1, 0, buf, 16));
        noted(a, S("compact"), prospero_compact(prospero_lit("s1"), 0, 0, 0));
        noted(a, S("agent"), prospero_agent_fs_read(prospero_lit("a.txt"), 0, buf, 16));
        return 60000;
    }
    return PROSPERO_EINVAL;
}

int prospero_tool(int len)
{
    (void)len;
    Arena a    = newarena();
    Str   name = jsontext(&a, INPUT, S("/name"));
    if (equals(name, S("tv_do"))) {
        Str text = jsontext(&a, INPUT, S("/input/text"));
        if (equals(text, S("offset"))) {
            return reply(offset(&a), 0);
        }
        i32 err  = prospero_fs_write(prospero_lit("do"), text.data, (int)text.len,
                                     PROSPERO_REPLACE);
        return reply(err ? S("not written") : S("written"), !!err);
    } else if (equals(name, S("tv_wait"))) {
        i32 err = prospero_sleep(jsonint(a, INPUT, S("/input/ms"), 0));
        return reply(err ? S("cancelled") : S("waited"), !!err);
    }
    return reply(S("tv_fail failed, as asked"), 1);
}

int prospero_on_tool_call(int len)
{
    (void)len;
    logstr(PROSPERO_INFO, S("testserve: judged"));
    return PROSPERO_PASS;
}

int prospero_on_record(int len)
{
    (void)len;
    if (!took) {
        took = 1;
        logstr(PROSPERO_INFO, S("testserve: took a record"));
    }
    if (recordtell) {
        Arena a   = newarena();
        u8   *buf = allocbytes(&a, 1<<12);
        i32   n   = prospero_fs_read(prospero_lit("record"), 0, buf, 1<<12);
        Cut   c   = cut(trim((Str){buf, n<0 ? 0 : n}), ' ');
        if (c.head.len && contains(jsonraw(&a, INPUT, S("/record")), c.head)) {
            prospero_sleep(200);
            tell(a, c.tail, S("record"), 0);
        }
    }
    return 0;
}
