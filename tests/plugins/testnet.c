// testnet: a plugin for Prospero's tests, which has connections. What a
// call does is in a text of commands, each up to the next semicolon:
//
//     open HOST PORT FLAGS  opens a connection
//     tls H                 begins TLS on it
//     read H CAP MS         reads
//     line H CAP MS         reads a line
//     write H FLAGS TEXT    writes TEXT, where \r, \n, \0 and \\ are as in
//                           C, and \s a semicolon
//     big H LEN FLAGS       writes LEN times the letter x
//     close H               closes it
//     sleep MS              waits
//     trap                  traps
//     return N              ends the call, with N
//
// and what came of each is a line of the reply: "open 1", "tls 0", "read
// 5: hello", "line -9", its \r, \n and \0 as in the text. A read of more
// than 100 bytes has its count alone, as its last byte does: "read 65536:
// ...x". Its tool tn_do {text} does so, and so do prospero_init with
// setting.init, prospero_fini with setting.fini, a judgment with the
// command it judges, and prospero_search_encode with the query. Its
// service's first call does the first part of setting.service, up to |,
// its next the next, and later ones nothing, which pause for an hour. The
// log has the reply of each but the tool's: "service 1: open 1".
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero_util.h"

prospero_manifest("testnet.json");

static Arena perm;
static Str   finitext;
static Str   servetext;
static i64   calls;  // of its service

typedef struct {
    i32 code;
    b32 ended;  // by a return
} Done;

static Str unescape(Arena *a, Str s)
{
    Out o = newout(a);
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]!='\\' || i+1==s.len) {
            printu8(&o, s.data[i]);
            continue;
        }
        u8 c = s.data[++i];
        printu8(&o, c=='r' ? '\r' : c=='n' ? '\n' : c=='0' ? 0 : c=='s' ? ';' : c);
    }
    return outstr(&o);
}

static void printbytes(Out *o, Str s)
{
    if (s.len > 100) {
        print(o, S("..."));
        s = cuthead(s, s.len-1);
    }
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        switch (c) {
        case '\r': print(o, S("\\r")); break;
        case '\n': print(o, S("\\n")); break;
        case 0:    print(o, S("\\0")); break;
        default:   printu8(o, c);
        }
    }
}

static i32 word(Str *rest)
{
    Cut c   = cut(*rest, ' ');
    b32 neg = startswith(c.head, S("-"));
    i32 v   = (i32)parseint(cuthead(c.head, neg), 0);
    *rest = c.tail;
    return neg ? -v : v;
}

// Do what text says, in scratch, and print to o what came of it.
static Done run(Out *o, Arena scratch, Str text)
{
    Done r = {0};
    while (text.len && !r.ended) {
        Arena a    = scratch;
        Cut   c    = cut(text, ';');
        Cut   cmd  = cut(trim(c.head), ' ');
        Str   op   = cmd.head;
        Str   args = cmd.tail;
        i32   got  = 0;
        Str   in   = {0};
        text = c.tail;
        if (equals(op, S("open"))) {
            Cut host = cut(args, ' ');
            i32 port = word(&host.tail);
            got = prospero_net_open((char *)host.head.data, (i32)host.head.len, port,
                                    word(&host.tail));
        } else if (equals(op, S("tls"))) {
            got = prospero_net_tls(word(&args));
        } else if (equals(op, S("read")) || equals(op, S("line"))) {
            i32 h   = word(&args);
            i32 cap = word(&args);
            i32 ms  = word(&args);
            u8 *buf = allocbytes(&a, cap);
            got = equals(op, S("read")) ? prospero_net_read(h, buf, cap, ms)
                                        : prospero_net_line(h, buf, cap, ms);
            in  = (Str){buf, got<0 ? 0 : got};
        } else if (equals(op, S("write"))) {
            i32 h     = word(&args);
            i32 flags = word(&args);
            Str s     = unescape(&a, args);
            got = prospero_net_write(h, s.data, (i32)s.len, flags);
        } else if (equals(op, S("big"))) {
            i32 h   = word(&args);
            i32 len = word(&args);
            u8 *buf = allocbytes(&a, len);
            __builtin_memset(buf, 'x', (uz)len);
            got = prospero_net_write(h, buf, len, word(&args));
        } else if (equals(op, S("close"))) {
            prospero_net_close(word(&args));
        } else if (equals(op, S("sleep"))) {
            got = prospero_sleep(word(&args));
        } else if (equals(op, S("trap"))) {
            __builtin_trap();
        } else if (equals(op, S("return"))) {
            r.code  = word(&args);
            r.ended = 1;
            break;
        } else {
            op = S("what?");
        }
        print(o, o->len ? S("\n") : S(""));
        print(o, op);
        print(o, S(" "));
        printi64(o, got);
        if (in.len) {
            print(o, S(": "));
            printbytes(o, in);
        }
    }
    return r;
}

// The same for a call other than the tool's, logged as what.
static Done logged(Arena scratch, Str what, Str text)
{
    Arena a = {0};  // the reply's, past which run has its own
    a.beg = (byte *)allocbytes(&scratch, 1<<16);
    a.end = a.beg + (1<<16);
    Out o = newout(&a);
    Done r = run(&o, scratch, text);
    logstr(PROSPERO_INFO, concat(&scratch, what, outstr(&o)));
    return r;
}

int prospero_init(int len)
{
    (void)len;
    perm      = newarena();
    finitext  = jsontext(&perm, INPUT, S("/config/fini"));
    servetext = jsontext(&perm, INPUT, S("/config/service"));
    Arena scratch = perm;
    Str   role    = jsontext(&scratch, INPUT, S("/role"));
    Str   text    = jsontext(&scratch, INPUT, S("/config/init"));
    if (text.len) {
        logged(scratch, concat(&scratch, role, S(" init: ")), text);
    }
    return 0;
}

void prospero_fini(void)
{
    if (finitext.len) {
        logged(perm, S("fini: "), finitext);
    }
}

int prospero_tool(int len)
{
    (void)len;
    Arena scratch = perm;
    Str   text    = jsontext(&scratch, INPUT, S("/input/text"));
    Arena a       = {0};
    a.beg = (byte *)allocbytes(&scratch, 1<<16);
    a.end = a.beg + (1<<16);
    Out  o = newout(&a);
    Done r = run(&o, scratch, text);
    return reply(outstr(&o), r.code);
}

int prospero_service(int len)
{
    (void)len;
    Arena scratch = perm;
    Str   rest    = servetext;
    for (i64 i = 0; i < calls; i++) {
        rest = cut(rest, '|').tail;
    }
    calls++;
    Str text = cut(rest, '|').head;
    if (!text.len) {
        return 3600000;
    }
    Out o = newout(&scratch);
    print(&o, S("service "));
    printi64(&o, calls);
    print(&o, S(": "));
    return logged(scratch, outstr(&o), text).code;
}

int prospero_on_tool_call(int len)
{
    (void)len;
    Arena scratch = perm;
    logged(scratch, S("judged: "), jsontext(&scratch, INPUT, S("/input/command")));
    return PROSPERO_PASS;
}

int prospero_search_encode(int len)
{
    (void)len;
    Arena scratch = perm;
    logged(scratch, S("encode: "), jsontext(&scratch, INPUT, S("/query")));
    return reply(S("testnet makes no requests"), 1);
}

int prospero_search_decode(int len)
{
    (void)len;
    return 1;
}
