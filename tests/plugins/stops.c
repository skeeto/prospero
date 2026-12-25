// stops: a plugin for the tests of Prospero's debugger, which stop its
// calls, of each kind there is, and step through them. The tests know a
// line by its comment, //@NAME: each line where a statement begins has
// one, and no other does. By their #line, one of the functions at its end
// is from another file, other.c, and the last ones pass for a
// toolchain's. Its tools reply with a digit:
//
//     recurse   down three calls and back
//     deep      down two hundred
//     tail      as recurse, each call in the place of the one before it
//     loop      the turns of a for and of a while
//     forever   a loop without a condition
//     leave     a loop that a break may leave, but doesn't
//     both      a line of three statements
//     after     what follows a call
//     other     other.c's function
//     library   through code that isn't its own, which calls its own
//     trap      traps in its own code
//     libtrap   traps in code that isn't
//     wait      sleeps for 100 ms
//     spin      spends about 40 M of fuel
//
// and two that don't: args, with its whole input, and agent, with a
// letter for each of what it asks for on behalf of its session, y if it
// may, else its error's, a for -1, so d if denied: to read stops.txt, to
// read ../away.txt, to write stops.txt, and to compact.
//
// It allows each call that it judges, after 100 ms if its input has "nap".
// Its search's request is its input, which has the url, and its skill's
// text is its input too. setting.mode has prospero_init decline, trap, or
// be slow. The export named starts is for the tests to make the module's
// start function.
//
// tests/plugins/build.py builds it at -O0 with its debug info:
//
//     stops.wasm   wasm32, DWARF 4       stops64.wasm   wasm64, DWARF 5
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("stops.json");

#define TOOL(name) has(len, "\"name\":\"" name "\"")
#define MODE(name) has(len, "\"mode\":\"" name "\"")

static char         in[4096];
static volatile int total;

static char hits[] = "{\"hits\":[{\"url\":\"https://example.com/\"}]}";

static int  has(int len, char *text);
static int  apply(int (*f)(int), int n);
static void fail(int n);
static int  other(int n);

static int triangle(int n)
{
    if (n < 2) {                       //@least
        return n;                      //@one
    }
    int below = triangle(n - 1);       //@recurse
    return below + n;                  //@add
}                                      //@triangle

static int tail(int n, int sum)
{
    if (!n) {                          //@empty
        return sum;                    //@sum
    }
    __attribute((musttail))
    return tail(n - 1, sum + n);       //@again
}                                      //@tail

static int twice(int n)
{
    return 2 * n;                      //@twice
}

static int turns(int n)
{
    int r = 0;                         //@zero
    for (int i = 0;; i++) {            //@for
        if (i == n) {                  //@if
            break;                     //@break
        } else if (i & 1) {            //@elseif
            r += i;                    //@odd
        } else {                       //@else
            r += 0;                    //@even
        }
    }
    while (r > 1) {                    //@while
        r--;                           //@less
    }
    return r;                          //@turned
}

static void spin(int n)
{
    for (int i = 0; i < n; i++) {      //@spin
        total += i;                    //@spinning
    }
}                                      //@spun

static int both(int n)
{
    int r = n; total = r; r = total;   //@both
    return r;                          //@bothed
}

static int after(int n)
{
    spin(n);                           //@before
    if (n > 0) {                       //@after
        n--;                           //@afterone
    }
    return n;                          //@aftered
}

static int leave(int n)
{
    int r = 0;                         //@leave
    for (int i = 0; i<9 && r<99; i++) {  //@leavefor
        r += i;                        //@leaveadd
        if (r > n) {                   //@leaveif
            r = n;                     //@leaveset
            break;                     //@leavebreak
        }
        total++;                       //@leavemore
    }
    total = r;                         //@leaveout
    return r;                          //@left
}

// A comment right above a head, with its brace.
static int forever(int n) {
    int r = 0;                         //@round
    for (;;) {                         //@turn
        r++;                           //@more
        if (r == n) {                  //@enough
            return r;                  //@forever
        }
    }
}

static int args(int len)
{
    prospero_reply(in, len);           //@args
    return -1;                         //@answered
}

static char mark(int n)
{
    return (char)(n<0 ? 'a' - 1 - n : 'y');  //@mark
}

static int agent(void)
{
    static char sid[64], seen[64];
    char r[4];
    int  n = prospero_json_text(PROSPERO_INPUT, "/sid", 4, sid, sizeof(sid));     //@sid
    r[0] = mark(prospero_agent_fs_read("stops.txt", 9, 0, seen, sizeof(seen)));     //@read
    r[1] = mark(prospero_agent_fs_read("../away.txt", 11, 0, seen, sizeof(seen)));  //@away
    r[2] = mark(prospero_agent_fs_write("stops.txt", 9, "x", 1, PROSPERO_REPLACE)); //@write
    r[3] = mark(prospero_compact(sid, n, 0, 0, 0));                                 //@compact
    prospero_reply(r, 4);              //@acted
    return -1;                         //@agent
}

__attribute((export_name("starts")))
void starts(void)
{
    total = 1;                         //@start
}                                      //@started

__attribute((export_name("_initialize")))
void initialize(void)
{
    total = 2;                         //@initialize
}                                      //@initialized

int prospero_init(int len)
{
    prospero_input(in, sizeof(in));    //@init
    if (MODE("decline")) {             //@ifdecline
        prospero_reply("as asked", 8); //@decline
        return 1;                      //@declined
    } else if (MODE("slow")) {         //@ifslow
        prospero_sleep(1500);          //@slow
    } else if (MODE("trap")) {         //@iftrap
        __builtin_trap();              //@inittrap
    }
    return 0;                          //@ready
}                                      //@inited

void prospero_fini(void)
{
    total = 0;                         //@fini
}                                      //@finied

int prospero_on_tool_call(int len)
{
    int r = triangle(2);               //@judge
    prospero_input(in, sizeof(in));    //@judging
    if (has(len, "nap")) {             //@ifnap
        prospero_sleep(100);           //@nap
    }
    return r==3 ? PROSPERO_ALLOW : PROSPERO_DENY;  //@verdict
}

int prospero_on_record(int len)
{
    total += len;                      //@record
    return 0;                          //@recorded
}

int prospero_search_encode(int len)
{
    prospero_input(in, sizeof(in));    //@encode
    prospero_reply(in, len);           //@encoded
    return 0;                          //@encodes
}

int prospero_search_decode(int len)
{
    (void)len;
    prospero_reply(hits, sizeof(hits) - 1);  //@decode
    return 0;                          //@decoded
}

int prospero_tool(int len)
{
    int r = 0;                         //@tool
    prospero_input(in, sizeof(in));    //@input
    if (TOOL("recurse")) {             //@ifrecurse
        r = triangle(3);               //@torecurse
    } else if (TOOL("tail")) {         //@iftail
        r = tail(3, 0);                //@totail
    } else if (TOOL("loop")) {         //@ifloop
        r = turns(4);                  //@toloop
    } else if (TOOL("library")) {      //@iflibrary
        r = apply(twice, 4);           //@tolibrary
    } else if (TOOL("trap")) {         //@iftrap2
        __builtin_trap();              //@trap
    } else if (TOOL("libtrap")) {      //@iflibtrap
        fail(1);                       //@tolibtrap
    } else if (TOOL("deep")) {         //@ifdeep
        r = triangle(200) / 6700;      //@todeep
    } else if (TOOL("forever")) {      //@ifforever
        r = forever(3);                //@toforever
    } else if (TOOL("leave")) {        //@ifleave
        r = leave(50) / 9;             //@toleave
    } else if (TOOL("both")) {         //@ifboth
        r = both(3);                   //@toboth
    } else if (TOOL("after")) {        //@ifafter
        r = after(1);                  //@toafter
    } else if (TOOL("other")) {        //@ifother
        r = other(4);                  //@toother
    } else if (TOOL("spin")) {         //@ifspin
        spin(2000000);                 //@tospin
    } else if (TOOL("wait")) {         //@ifwait
        r = prospero_sleep(100);       //@wait
    } else if (TOOL("args")) {         //@ifargs
        r = args(len);                 //@toargs
    } else if (TOOL("agent")) {        //@ifagent
        r = agent();                   //@toagent
    }
    char digit = (char)('0' + r);      //@digit
    if (r >= 0) prospero_reply(&digit, 1);  //@reply
    return 0;                          //@done
}

int prospero_skill(int len)
{
    prospero_input(in, sizeof(in));    //@skill
    prospero_reply(in, len);           //@skilled
    return 0;                          //@skills
}


#line 78 "/prospero/tests/plugins/other.c"
static int other(int n)
{
    int r = n;
    r += 1;
    return r;
}

#line 1 "/rustc/0/library/core/src/stops.rs"
static int has(int len, char *text)
{
    for (int i = 0; i < len; i++) {
        int k = 0;
        for (; text[k] && i+k<len && in[i+k]==text[k]; k++) {}
        if (!text[k]) {
            return 1;
        }
    }
    return 0;
}

static int below(int (*f)(int), int n)
{
    return f(n);
}

static int apply(int (*f)(int), int n)  // twice, from two depths
{
    int r = below(f, n);
    return f(r/2) + 1;
}

static void fail(int n)
{
    if (n) {
        __builtin_trap();
    }
}
