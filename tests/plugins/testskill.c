// testskill: a plugin for Prospero's tests, which offers skills:
//
//     ts-guide  brings the tools ts_alpha and ts_beta
//     ts-more   brings ts_beta
//     ts-mine   is the user's alone, and brings ts_gamma
//     ts-plain  brings none
//
// and those tools, with ts_free, which no skill brings: each replies
// "NAME ran". A skill's text is "The text of NAME.", unless its args
// start with a word that asks for something else:
//
//     input     the call's input, as it came
//     front     that text after frontmatter, as in a SKILL.md
//     big N     N bytes, as the reply body
//     empty     no text
//     decline   returns 1, its reason "not today"
//     trap      traps
//     wait MS   waits first, then "waited: N", what sleep returned
//     read P    "read N: BYTES", the file P read for the agent
//     write P   "write N", from writing the file P for the agent
//
// It logs each call. With setting.mode initfail, it declines to start.
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero_util.h"

prospero_manifest("testskill.json");

int prospero_init(int len)
{
    (void)len;
    Arena a    = newarena();
    Str   mode = jsontext(&a, INPUT, S("/config/mode"));
    if (equals(mode, S("initfail"))) {
        return reply(S("testskill declines, as asked"), 1);
    }
    return 0;
}

static void called(Arena scratch, Str what, Str name)
{
    Str line = concat(&scratch, S("testskill: "), what);
    logstr(PROSPERO_INFO, concat(&scratch, line, name));
}

int prospero_skill(int len)
{
    (void)len;
    Arena a    = newarena();
    Str   name = jsontext(&a, INPUT, S("/name"));
    Str   args = jsontext(&a, INPUT, S("/args"));
    Cut   c    = cut(args, ' ');
    called(a, S("gives "), name);

    Out o = newout(&a);
    if (equals(c.head, S("input"))) {
        print(&o, jsonraw(&a, INPUT, S("")));
    } else if (equals(c.head, S("front"))) {
        print(&o, S("---\nname: other\ndescription: Another\n---\n\nThe text of "));
        print(&o, name);
        print(&o, S(".\n"));
    } else if (equals(c.head, S("big"))) {
        Str big = {};
        big.len  = (iz)parseint(c.tail, 0);
        big.data = allocbytes(&a, big.len);
        __builtin_memset(big.data, 'x', (uz)big.len);
        return replybody(big, 0);
    } else if (equals(c.head, S("empty"))) {
        // nothing
    } else if (equals(c.head, S("decline"))) {
        return reply(S("not today"), 1);
    } else if (equals(c.head, S("trap"))) {
        __builtin_trap();
    } else if (equals(c.head, S("wait"))) {
        print(&o, S("waited: "));
        printi64(&o, prospero_sleep((i32)parseint(c.tail, 0)));
    } else if (equals(c.head, S("read"))) {
        u8  buf[256];
        i32 n    = prospero_agent_fs_read((char *)c.tail.data, (i32)c.tail.len, 0,
                                          buf, (i32)sizeof(buf));
        Str data = {buf, n>0 ? n : 0};
        print(&o, S("read "));
        printi64(&o, n);
        print(&o, S(": "));
        print(&o, data);
    } else if (equals(c.head, S("write"))) {
        print(&o, S("write "));
        printi64(&o, prospero_agent_fs_write((char *)c.tail.data, (i32)c.tail.len, "x", 1,
                                             PROSPERO_REPLACE));
    } else {
        print(&o, S("The text of "));
        print(&o, name);
        print(&o, S("."));
    }
    return reply(outstr(&o), 0);
}

int prospero_tool(int len)
{
    (void)len;
    Arena a    = newarena();
    Str   name = jsontext(&a, INPUT, S("/name"));
    called(a, S("runs "), name);
    return reply(concat(&a, name, S(" ran")), 0);
}
