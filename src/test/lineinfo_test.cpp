// Line info tests: tests/plugins/lines.c as built with DWARF 4 and 5, at
// -O0 and -O2, for wasm32 and wasm64, whole and damaged; line tables and
// source maps written here; paths; and too little memory (lineinfo.cpp).
// plugin_test.cpp has the traces that name lines.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 li_lines[] = {
    #embed "../../tests/plugins/lines.wasm"
};
static u8 li_lines64[] = {
    #embed "../../tests/plugins/lines64.wasm"
};
static u8 li_lineso[] = {
    #embed "../../tests/plugins/lineso.wasm"
};
static u8 li_lineso64[] = {
    #embed "../../tests/plugins/lineso64.wasm"
};
static u8 li_linesc[] = {
    #embed "../../tests/plugins/lines.c"
};
static u8 li_linesh[] = {
    #embed "../../tests/plugins/lines.h"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

// The line of lines.c, or lines.h, that ends in the comment //@NAME. No
// name begins another's.
static i64 liline(Arena scratch, b32 header, Str name)
{
    Str src  = header ? Str{li_linesh, countof(li_linesh)}
             : Str{li_linesc, countof(li_linesc)};
    iz  at   = find(src, concat(&scratch, "//@", name));
    i64 line = 1;
    for (iz i = 0; i < at; i++) {
        line += src[i] == '\n';
    }
    return at<0 ? 0 : line;
}

// A module's code and custom sections, as pluglines gives them.
static LineInput liinput(Arena *a, Str wasm)
{
    LineCode  code = linewalk(wasm);
    LineInput in   = {};
    in.code    = code.off;
    in.codelen = code.len;
    in.funcs   = linefuncs(a, wasm, code);
    for (DwCur c = {wasm, 8}; c.at < wasm.len;) {
        u64 id   = dwint(&c, 1);
        Str body = dwbytes(&c, dwuleb(&c));
        if (!id) {
            DwCur s    = {body};
            Str   name = dwbytes(&s, dwuleb(&s));
            linesection(&in, name, cuthead(body, s.at));
        }
    }
    return in;
}

// Rows as "AT:LINE", AT in hex from the start of the code, then "/FILE"
// for one of a file but the first, "s" where a statement begins and "p"
// where a prologue ends; and "AT$" for an end.
static Str lirows(Arena *a, LineInfo *li, LineInput *in)
{
    Buf b(a, 256);
    for (iz i = 0; i < li->rows.len; i++) {
        LineRow *r  = &li->rows[i];
        u64      at = (u64)((iz)r->at - in->code);
        print(&b, i ? Str(" ") : Str(""));
        printhex(&b, at, hexdigits(at));
        if (r->flags & LINE_END) {
            putbyte(&b, '$');
            continue;
        }
        putbyte(&b, ':');
        print(&b, (i64)r->line);
        if (r->file) {
            putbyte(&b, '/');
            print(&b, (i64)r->file);
        }
        print(&b, r->flags&LINE_STMT ? Str("s") : Str(""));
        print(&b, r->flags&LINE_PROLOGUE ? Str("p") : Str(""));
    }
    return finish(&b);
}

static void lile(Buf *b, u64 v, i32 n)  // of n bytes
{
    for (i32 i = 0; i < n; i++) {
        putbyte(b, (u8)(v >> (8*i)));
    }
}

static i64 linum(Str s, iz *i, i64 base)
{
    i64 n = 0;
    for (; *i<s.len && s[*i]!=' '; ++*i) {
        u8 c = s[*i];
        i32 d = digit(c) ? c-'0' : c>='a' && c<='f' ? c-'a'+10 : 99;
        if (d >= base) {
            break;
        }
        n = n*base + d;
    }
    return n;
}

// A line table's program: "@HEX" goes to an address and "+N" on by N,
// ".N" makes a row for line N there, "$" ends a sequence, "p" ends a
// prologue, "s" turns statements on or off, and "fN" is to file N.
static Str liprogram(Arena *a, Str text)
{
    Buf b(a, 256);
    i64 line = 1;
    for (iz i = 0; i < text.len;) {
        u8 c = text[i++];
        switch (c) {
        case '@':
            print(&b, "\0\5\2");
            lile(&b, (u64)linum(text, &i, 16), 4);
            break;
        case '+':
            putbyte(&b, 2);
            putbyte(&b, (u8)linum(text, &i, 10));  // below 128
            break;
        case '.': {
            i64 to = linum(text, &i, 10);
            putbyte(&b, 3);
            putbyte(&b, (u8)((to - line) & 0x7f));  // within 63 of it
            putbyte(&b, 1);
            line = to;
        } break;
        case '$':
            print(&b, "\0\1\1");
            line = 1;
            break;
        case 'p': putbyte(&b, 10); break;
        case 's': putbyte(&b,  6); break;
        case 'f':
            putbyte(&b, 4);
            putbyte(&b, (u8)linum(text, &i, 10));
            break;
        }
    }
    return finish(&b);
}

// A line table of a version, with its folders and files as given, in the
// version's form.
static Str litable(Arena *a, i32 version, Str names, Str program)
{
    Buf h(a, 256);
    putbyte(&h, 1);   // min_inst_length
    if (version >= 4) {
        putbyte(&h, 1);
    }
    putbyte(&h, 1);   // statements are on
    putbyte(&h, (u8)-3);
    putbyte(&h, 12);
    print(&h, "\x0d\0\1\1\1\1\0\0\0\1\0\0\1");
    print(&h, names);
    Str head = finish(&h);

    Buf b(a, 256);
    iz  addr = version>=5 ? 2 : 0;
    lile(&b, (u64)(2 + addr + 4 + head.len + program.len), 4);
    lile(&b, (u64)version, 2);
    if (addr) {
        print(&b, "\4\0");
    }
    lile(&b, (u64)head.len, 4);
    print(&b, head);
    print(&b, program);
    return finish(&b);
}

static LineInfo liread(Arena *a, LineInput *in)
{
    LineSize need    = linesize(in->line.len, in->map.len);
    Arena    scratch = carve(a, need.scratch - ((iz)16<<20) + (64<<10));  // for these
    return lineinfo(a, scratch, in);
}

// What tests/plugins/lines.c says of itself, whatever built it.
static void test_linemodules(Test *t)
{
    struct { Str name; Str wasm; b32 opt; } mods[] = {
        {"lines",    {li_lines,    countof(li_lines)},    0},
        {"lines64",  {li_lines64,  countof(li_lines64)},  0},
        {"lineso",   {li_lineso,   countof(li_lineso)},   1},
        {"lineso64", {li_lineso64, countof(li_lineso64)}, 1},
    };
    struct { Str name; b32 header; b32 opt; } marks[] = {
        {"down", 0, 0}, {"die", 0, 0}, {"long", 0, 0}, {"call", 0, 1}, {"trap", 1, 0},
    };
    for (iz m = 0; m < countof(mods); m++) {
        Arena     a  = t->perm;
        LineInput in = liinput(&a, mods[m].wasm);
        LineInfo  li = liread(&a, &in);
        Buf       b(&a, 256);
        print(&b, li.err);
        for (iz i = 0; i < li.files.len; i++) {
            print(&b, i ? Str(" ") : Str(""));
            print(&b, li.files[i].path);
            print(&b, li.files[i].own ? Str("") : Str("?"));
        }
        expect(t, concat(&a, mods[m].name, ".files"), finish(&b),
               "/prospero/tests/plugins/lines.c /prospero/tests/plugins/lines.h");
        expect(t, concat(&a, mods[m].name, ".source"),
               istr(&a, linesource(&li, "/prospero/tests/plugins/lines.h")), "1");

        // Optimized, down doesn't call itself, die is part of it, and
        // the other traps are one
        for (iz i = 0; i < countof(marks); i++) {
            i64 line = liline(a, marks[i].header, marks[i].name);
            b32 has  = 0;
            for (iz k = 0; k < li.rows.len; k++) {
                LineRow *r = &li.rows[k];
                has |= r->flags&LINE_STMT && r->line==line && r->file==marks[i].header;
            }
            if (!mods[m].opt || marks[i].opt) {
                Str name = concat(&a, concat(&a, mods[m].name, "."), marks[i].name);
                expect(t, name, istr(&a, line && has), "1");
            }
        }

        // Each function's code is known from its first row to its end, and
        // nothing is outside, nor of the bytes before it
        b32 ok = in.funcs.len == (mods[m].opt ? 2 : 3);
        for (iz i = 0; i < in.funcs.len; i++) {
            LineFunc f  = in.funcs[i];
            iz       up = lineprologue(&li, i);
            ok &= up>(iz)f.beg && up<(iz)f.end && linefunc(&li, up)==i;
            ok &= linefunc(&li, f.beg)==i && linefunc(&li, f.end-1)==i;
            ok &= !linerowat(&li, f.beg) && linerowat(&li, f.end-1);
            ok &= (iz)linerowat(&li, up)->at == up;
        }
        ok &= linefunc(&li, in.code)<0 && linefunc(&li, in.code+in.codelen)<0;
        ok &= !linerowat(&li, 0) && !linerowat(&li, in.code+in.codelen);
        expect(t, concat(&a, mods[m].name, ".places"), istr(&a, ok), "1");
    }
}

// Every section of a module cut short at each length, and with each byte
// changed: whatever is read stays in order and in range.
static void test_linedamage(Test *t)
{
    Str mods[] = {
        {li_lines,   countof(li_lines)},   {li_lines64,  countof(li_lines64)},
        {li_lineso,  countof(li_lineso)},  {li_lineso64, countof(li_lineso64)},
    };
    i64 bad  = 0;
    i64 none = 0;
    for (iz m = 0; m < countof(mods); m++) {
        Arena     a  = t->perm;
        LineInput in = liinput(&a, mods[m]);
        Str *parts[] = {&in.line, &in.info, &in.abbrev, &in.linestr, &in.str, &in.stroff};
        for (iz k = 0; k < countof(parts); k++) {
            Str whole = *parts[k];
            Str copy  = clone(&a, whole);
            for (iz i = 0; i < 4*whole.len; i++) {
                Arena x  = a;
                iz    at = i / 4;
                u8    v  = whole[at];
                switch (i % 4) {
                case 0: *parts[k] = takehead(whole, at); break;
                case 1: v ^= 0x80; break;
                case 2: v += 1; break;
                case 3: v = v ? 0 : 0xff; break;
                }
                if (i % 4) {
                    copy[at]  = v;
                    *parts[k] = copy;
                }
                LineInfo li = in.line.len ? liread(&x, &in) : LineInfo{};
                iz       to = in.code + in.codelen;
                none += !!li.err.len;
                bad  += !li.err.len != !!li.rows.len && in.line.len;
                for (iz r = 0; r < li.rows.len; r++) {
                    LineRow *w = &li.rows[r];
                    bad += (iz)w->at<=in.code || (iz)w->at>to || (r && w->at<w[-1].at) ||
                           w->file< -1 || w->file>=li.files.len || w->line<0 ||
                           (r==li.rows.len-1 && !(w->flags & LINE_END));
                }
                copy[at] = whole[at];
            }
            *parts[k] = whole;
        }
    }
    Arena a = t->perm;
    expect(t, "damaged.bad", istr(&a, bad), "0");
    expect(t, "damaged.none", istr(&a, none>0), "1");
}

static void test_linetables(Test *t)
{
    static Str const damaged = "its line info is damaged";
    static Str const empty   = "its line info is empty, as wasm-opt leaves it unless given -g";
    static struct { Str name; Str program; Str want; } cases[] = {
        {"rows",     "@10 .5 +4 p.6 +4 s.7 +8 $",  "10:5s 14:6sp 18:7 20$"},
        {"backline", "@10 .9 +4 .2 +4 $",          "10:9s 14:2s 18$"},
        {"same",     "@10 .5 .6 +4 $",             "10:5s 10:6s 14$"},
        {"files",    "@10 f2 .5 f9 .6 +4 $",       "10:5/1s 10:6/-1s 14$"},
        {"order",    "@20 .5 +4 $ @10 .6 +4 $",    "10:6s 14$ 20:5s 24$"},
        {"next",     "@20 .5 +4 $ @10 .6 +16 $",   "10:6s 20$ 20:5s 24$"},
        // The linker's addresses for a function it dropped
        {"gone0",    "@0 .5 +4 $ @10 .6 +4 $",         "10:6s 14$"},
        {"gone1",    "@ffffffff .5 +4 $ @10 .6 +4 $",  "10:6s 14$"},
        {"gone2",    "@fffffffe .5 +4 $ @10 .6 +4 $",  "10:6s 14$"},
        {"goneall",  "@0 .5 +4 $ @0 .6 +4 $",          empty},
        {"norows",   "",                               empty},
        // Outside the code, back in it, over another's, without an end
        {"past",     "@101 .5 $ @10 .6 +4 $",          "10:6s 14$"},
        {"upto",     "@fc .5 +4 $",                    "fc:5s 100$"},
        {"over",     "@fc .5 +5 $ @10 .6 +4 $",        "10:6s 14$"},
        {"back",     "@20 .5 @10 .6 +4 $ @30 .7 +4 $", "30:7s 34$"},
        {"overlap",  "@10 .5 +8 $ @14 .6 +8 $ @18 .7 +4 $", "10:5s 18$ 18:7s 1c$"},
        {"noend",    "@10 .5 +4 $ @20 .6 +4",          "10:5s 14$"},
        // An advance of 64 or more isn't signed
        {"far",      "@10 .5 +100 .6 +4 $",            "10:5s 74:6s 78$"},
    };
    static Str const v4 = "inc\0\0" "a.c\0\0\0\0" "b.h\0\1\0\0" "\0";
    // Version 5: its folders' and files' forms, each count, and each
    static Str const v5 = "\1\1\x8" "\2" "/s\0" "inc\0"
                          "\2\1\x8\2\xb" "\3" "z.c\0\0" "a.c\0\0" "b.h\0\1";
    for (iz i = 0; i < countof(cases); i++) {
        for (i32 v = 2; v <= 5; v++) {
            Arena     a  = t->perm;
            LineInput in = {};
            in.code    = 0x1000;
            in.codelen = 0x100;
            in.line    = litable(&a, v, v<5 ? v4 : v5, liprogram(&a, cases[i].program));
            LineInfo li   = liread(&a, &in);
            Str      name = concat(&a, concat(&a, cases[i].name, "."), istr(&a, v));
            for (iz k = 0; k<li.rows.len && v==5; k++) {
                li.rows[k].file -= li.rows[k].file >= 0;  // past z.c
            }
            expect(t, name, li.err.len ? li.err : lirows(&a, &li, &in), cases[i].want);
        }
    }

    // Paths by version, a table damaged beside one that isn't, and one of
    // DWARF's 64-bit form
    Arena     a  = t->perm;
    LineInput in = {};
    in.code    = 0x1000;
    in.codelen = 0x100;
    Str prog = liprogram(&a, "@10 .5 +4 $");
    in.line  = litable(&a, 5, v5, prog);
    LineInfo li = liread(&a, &in);
    expect(t, "v5.path", li.files.len==3 ? li.files[2].path : li.err, "/s/inc/b.h");
    in.line = litable(&a, 5, "\1\1\x8" "\2" "src\0" "inc\0"
                             "\2\1\x8\2\xb" "\2" "a.c\0\0" "b.h\0\1", prog);
    li = liread(&a, &in);
    expect(t, "v5.folder", li.files.len==2 ? li.files[0].path : li.err, "src/a.c");
    expect(t, "v5.below", li.files.len==2 ? li.files[1].path : li.err, "src/inc/b.h");
    in.line = litable(&a, 4, v4, prog);
    li = liread(&a, &in);
    expect(t, "v4.path", li.files.len==2 ? li.files[1].path : li.err, "inc/b.h");
    Str good = in.line;
    Str junk = "\4\0\0\0" "\6\0\0\0";
    in.line = concat(&a, junk, good);
    li = liread(&a, &in);
    expect(t, "junk.first", lirows(&a, &li, &in), "10:5s 14$");
    in.line = concat(&a, good, junk);
    li = liread(&a, &in);
    expect(t, "junk.last", lirows(&a, &li, &in), "10:5s 14$");
    in.line = junk;
    expect(t, "junk.alone", liread(&a, &in).err, damaged);
    in.line = concat(&a, "\xff\xff\xff\xff", good);
    expect(t, "dwarf64", liread(&a, &in).err, damaged);
    in.line = litable(&a, 6, v5, prog);
    expect(t, "v6", liread(&a, &in).err, damaged);

    // One cut short, after a sequence and without one, and one without an
    // end before another table: each keeps what it had whole
    Str cut = "\0\5\2\x20";
    in.line = litable(&a, 4, v4, cut);
    expect(t, "cut.alone", liread(&a, &in).err, damaged);
    in.line = litable(&a, 4, v4, concat(&a, prog, cut));
    li = liread(&a, &in);
    expect(t, "cut.after", lirows(&a, &li, &in), "10:5s 14$");
    in.line = concat(&a, litable(&a, 4, v4, liprogram(&a, "@20 .6 +4")), good);
    li = liread(&a, &in);
    expect(t, "noend.first", lirows(&a, &li, &in), "10:5s 14$");
    in.line = concat(&a, good, "\xff\xff\0\0" "\4\0");
    li = liread(&a, &in);
    expect(t, "cut.last", lirows(&a, &li, &in), "10:5s 14$");

    // Names of no file, and a folder of 9 bytes written as an address in
    // a table whose addresses are said to be of 9
    in.line = litable(&a, 4, "\0" ".\0\0\0\0" "x/..\0\0\0\0" "\0",
                      liprogram(&a, "@10 .5 f2 .6 +4 $"));
    li = liread(&a, &in);
    expect(t, "nofile", lirows(&a, &li, &in), "10:5/-1s 10:6/-1s 14$");
    expect(t, "nofile.files", istr(&a, li.files.len), "0");
    in.line = litable(&a, 5, "\1\1\1" "\1" "123456789" "\0\0", prog);
    in.line.data[6] = 9;
    expect(t, "addrsize", liread(&a, &in).err, damaged);

    // The program's other operations: special ones, on by a constant, by
    // two bytes, one unknown with its operands, and an extended one
    in.line = litable(&a, 4, v4,
                      "\0\5\2\x10\0\0\0"
                      "\x11"           // special: 0 on, line+1
                      "\x21"           // special: 1 on, line+5
                      "\x08\1"         // 20 on
                      "\x09\5\0\1"     // 5 on
                      "\x0c\x85\1"     // set_isa, with one operand
                      "\0\2\4\7"       // a discriminator
                      "\5\3\1"         // a column
                      "\0\1\1");
    li = liread(&a, &in);
    expect(t, "operations", lirows(&a, &li, &in), "10:2s 11:7s 25:7s 2a:7s 2a:7s 2a$");
    expect(t, "column", istr(&a, li.rows.len>4 ? (i64)li.rows[4].col : -1), "3");
}

// Functions side by side, whose last rows are where the next begin: where
// a prologue ends that nothing marks, and none for one without rows.
static void test_lineprologue(Test *t)
{
    Arena     a       = t->perm;
    LineFunc  funcs[] = {{0x1001, 0x1020}, {0x1020, 0x1040}, {0x1040, 0x1050}, {0x1050, 0x1060}};
    LineInput in      = {};
    in.code    = 0x1000;
    in.codelen = 0x100;
    in.funcs   = {funcs, countof(funcs), countof(funcs)};
    in.line    = litable(&a, 4, "\0a.c\0\0\0\0\0",
                         liprogram(&a, "@10 .5 +16 $ @22 .7 +30 $ @51 .8 +3 p.9 +4 $"));
    LineInfo li = liread(&a, &in);
    expect(t, "prologue.rows", lirows(&a, &li, &in), "10:5s 20$ 22:7s 40$ 51:8s 54:9sp 58$");
    static iz want[] = {0x1010, 0x1022, -1, 0x1054};
    for (iz i = 0; i < countof(want); i++) {
        expect(t, concat(&a, "prologue.", istr(&a, i)), istr(&a, lineprologue(&li, i)),
               istr(&a, want[i]));
    }
}

// Small modules made to take long are too large: tables that name a long
// string over and over, and units that read long abbreviations so.
static void test_linework(Test *t)
{
    static Str const large = "its line info is too large";
    Arena a = t->perm;
    Arena x = carve(&a, 1<<20);
    Buf   strs(&a, 4096);
    print(&strs, "/s\0");
    for (i32 i = 0; i < 4000; i++) {
        putbyte(&strs, 'x');
    }
    putbyte(&strs, 0);
    Str strings = finish(&strs);
    Str prog    = liprogram(&a, "@10 .5 +4 $");
    static struct { Str name; Str head; Str file; } cases[] = {
        // A short name in the long folder; and the long name, then none
        {"work.folder", "\1\1\x1f" "\2" "\0\0\0\0" "\3\0\0\0" "\2\1\x8\2\xb", "x\0\1"},
        {"work.name",   "\1\1\x1f" "\1" "\0\0\0\0" "\2\1\x1f\1\x8", "\3\0\0\0" "\0"},
        {"work.unit",   "", ""},
    };
    for (iz i = 0; i < 2*countof(cases); i++) {
        Arena     y    = a;
        Str       name = cases[i/2].name;
        i32       n    = i%2 ? 40000 : 40;
        LineInput in   = {};
        in.code    = 0x1000;
        in.codelen = 0x100;
        in.linestr = strings;
        Buf b(&y, 1<<20);
        if (cases[i/2].head.len) {
            print(&b, cases[i/2].head);
            for (i32 v = n, k = 0; k < 3; k++, v >>= 7) {
                putbyte(&b, (u8)((v & 0x7f) | (k<2 ? 0x80 : 0)));
            }
            for (i32 k = 0; k < n; k++) {
                print(&b, cases[i/2].file);
            }
            in.line = litable(&y, 5, finish(&b), prog);
        } else {
            // Units of a code that isn't in their abbreviations
            for (i32 k = 0; k < n; k++) {
                print(&b, "\x8\0\0\0" "\4\0" "\0\0\0\0" "\4" "\2");
            }
            in.info = finish(&b);
            Buf c(&y, 1<<20);
            for (i32 k = 0; k < n; k++) {
                print(&c, "\1\x11\0" "\x10\x17" "\0\0");
            }
            in.abbrev = finish(&c);
            in.line   = litable(&y, 4, "\0a.c\0\0\0\0\0", prog);
        }
        LineSize need = linesize(in.line.len, 0);
        Arena    p    = carve(&y, need.perm);
        Arena    s    = carve(&y, need.scratch);
        LineInfo li   = lineinfo(&p, s, &in);
        expect(t, concat(&y, name, i%2 ? Str(".much") : Str("")), li.err,
               i%2 ? large : Str(""));
    }

    // An attribute of many bytes, read again for each of many units
    Buf abbrev(&a, 1<<17);
    print(&abbrev, "\1\x11\0\x90");
    for (i32 i = 0; i < 1<<16; i++) {
        putbyte(&abbrev, 0x80);
    }
    print(&abbrev, "\0\x17\0\0\0");
    Buf info(&a, 1<<14);
    for (i32 i = 0; i < 1000; i++) {
        print(&info, "\x0c\0\0\0\4\0\0\0\0\0\4\1\0\0\0\0");
    }
    LineInput in = {};
    in.code    = 0x1000;
    in.codelen = 0x100;
    in.abbrev  = finish(&abbrev);
    in.info    = finish(&info);
    in.line    = litable(&a, 4, "\0a.c\0\0\0\0\0", prog);
    expect(t, "work.units", liread(&a, &in).err, large);
    in.info = takehead(in.info, 16*100);
    LineInfo li = liread(&a, &in);
    expect(t, "work.fewer", lirows(&a, &li, &in), "10:5s 14$");

    // Folders that take no bytes of the module, 100 of 8 fields each
    LineInput none = {};
    LineCtx   c    = {&none, &a};
    Buf       b(&a, 256);
    print(&b, "\x8" "\3\x19\3\x19\3\x19\3\x19\3\x19\3\x19\3\x19\3\x19" "\x64");
    for (i32 i = 0; i < 100; i++) {
        putbyte(&b, 0);
    }
    DwCur dirs = {finish(&b)};
    i64   was  = c.work;
    expect(t, "work.folders", istr(&x, dwentries(&c, &a, &dirs, 4).len), "100");
    expect(t, "work.fields", istr(&x, was-c.work >= 800), "1");

    // A unit's folder, which others may name too
    DwDir dir = {};
    none.abbrev = "\1\x11\0" "\x10\x17" "\x1b\x0e" "\0\0";
    none.str    = strings;
    was         = c.work;
    dwunit(&c, "\4\0" "\0\0\0\0" "\4" "\1" "\0\0\0\0" "\3\0\0\0", &dir);
    expect(t, "work.dir", istr(&x, dir.dir.len), "4000");
    expect(t, "work.dir.cost", istr(&x, was-c.work >= 4000), "1");

    // Names made to have one hash, here a chain of others in their place
    Map<i32>  *nodes = alloc<Map<i32>>(&a, 1000);
    Map<i32> **at    = &c.paths;
    u64        h     = hash("a.c");
    for (i32 i = 0; i < 1000; i++, h <<= 2) {
        nodes[i].key = "b.c";
        *at = nodes + i;
        at  = &nodes[i].child[h>>62];
    }
    was = c.work;
    expect(t, "work.found", istr(&x, linefile(&c, x, {}, {}, "a.c")), "0");
    expect(t, "work.chain", istr(&x, was-c.work >= 8000), "1");
    c.work = 4000;
    expect(t, "work.spent", istr(&x, linefile(&c, x, {}, {}, "a.c")), "-1");
    expect(t, "work.why", c.err, large);
}

// A source map of segments written "AT:SOURCE:LINE:COLUMN" from 0, or
// "AT", AT in hex from the start of the file.
static Str limap(Arena *a, Str head, Str segments)
{
    static Str const digits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Buf b(a, 256);
    print(&b, "{\"version\":3,");
    print(&b, head);
    print(&b, ",\"names\":[],\"mappings\":\"");
    i64 last[4] = {};
    for (iz i = 0; i < segments.len; i++) {
        for (i32 k = 0; k<4 && i<segments.len && segments[i]!=' '; k++) {
            i64 n = linum(segments, &i, k ? 10 : 16);
            i64 d = n - last[k];
            u64 v = (u64)(d<0 ? -d : d)<<1 | (d < 0);
            do {
                putbyte(&b, digits.cdata[(v & 31) | (v>>5 ? 32 : 0)]);
            } while (v >>= 5);
            last[k] = n;
            i += i<segments.len && segments[i]==':';
        }
        putbyte(&b, ',');
    }
    b.len -= b.len && b.data[b.len-1]==',';
    print(&b, "\"}");
    return finish(&b);
}

static void test_linemaps(Test *t)
{
    static Str const srcs    = "\"sources\":[\"a.ts\",\"b.ts\"]";
    static Str const damaged = "its source map is damaged";
    static Str const nolines = "its source map has no lines of its code";
    static struct { Str name; Str segments; Str want; } cases[] = {
        // A statement begins where the line changes, and at each function
        {"lines",    "1010:0:4:0 1014:0:4:6 1018:0:5:0 1020:0:5:0",
         "10:5s 14:5 18:6s 20:6"},
        {"funcs",    "1010:0:4:0 1044:0:4:0", "10:5s 44:5s"},
        {"files",    "1010:0:4:0 1014:1:4:0", "10:5s 14:5/1s"},
        {"none",     "1010:0:4:0 1014 1018:0:4:0", "10:5s 14:0/-1 18:5s"},
        {"nofile",   "1010:2:4:0 1014:0:4:0", "10:0/-1 14:5s"},
        {"order",    "1018:0:5:0 1010:0:4:0", "10:5s 18:6s"},
        {"outside",  "10:0:1:0 fff:0:2:0 1010:0:4:0 1100:0:8:0", "10:5s"},
        {"alone",    "10:0:1:0", nolines},
        {"empty",    "", nolines},
    };
    LineFunc funcs[] = {{0x1001, 0x1040}, {0x1040, 0x1100}};
    for (iz i = 0; i < countof(cases); i++) {
        Arena     a  = t->perm;
        LineInput in = {};
        in.code    = 0x1000;
        in.codelen = 0x100;
        in.funcs   = {funcs, 2, 2};
        in.map     = limap(&a, srcs, cases[i].segments);
        in.mapdir  = "/m";
        LineInfo li = liread(&a, &in);
        expect(t, concat(&a, "map.", cases[i].name),
               li.err.len ? li.err : lirows(&a, &li, &in), cases[i].want);
    }

    Arena     a  = t->perm;
    LineInput in = {};
    in.code    = 0x1000;
    in.codelen = 0x100;
    in.funcs   = {funcs, 2, 2};
    in.mapdir  = "/m/build";

    // A map ends no function: one without a row, or before its first,
    // isn't the one before's
    in.map = limap(&a, srcs, "1010:0:4:0");
    LineInfo two = liread(&a, &in);
    LineRow *row = linerowat(&two, 0x103f);
    expect(t, "map.at", istr(&a, row ? row->line : -1), "5");
    expect(t, "map.at.next", istr(&a, !linerowat(&two, 0x1040)), "1");

    // A source that is null keeps its place, one below the first is none,
    // and a segment may have a fifth field, a name's
    static struct { Str name; Str map; Str want; } raw[] = {
        {"null",  "\"sources\":[null,\"a.ts\"],\"mappings\":\"ghIAIA,ICAA\"", "10:5/-1s 14:5s"},
        {"below", "\"sources\":[\"a.ts\"],\"mappings\":\"ghIDAA,ICDA,IACA\"",
         "10:0/-1 14:0/-1 18:1s"},
        {"names", "\"sources\":[\"a.ts\"],\"names\":[\"f\"],\"mappings\":\"ghIAIAA,IACAA\"",
         "10:5s 14:6s"},
    };
    for (iz i = 0; i < countof(raw); i++) {
        in.map = concat(&a, concat(&a, "{\"version\":3,", raw[i].map), "}");
        LineInfo li = liread(&a, &in);
        expect(t, concat(&a, "map.", raw[i].name),
               li.err.len ? li.err : lirows(&a, &li, &in), raw[i].want);
    }

    static struct { Str head; Str want; } heads[] = {
        {"\"sources\":[\"../a.ts\"]", "/m/a.ts"},
        {"\"sourceRoot\":\"src\",\"sources\":[\"a.ts\"]", "/m/build/src/a.ts"},
        {"\"sourceRoot\":\"./x.wasm\",\"sources\":[\"~lib/a.ts\"]", "~lib/a.ts?"},
        {"\"sources\":[\"C:\\\\u\\\\.moon\\\\lib\\\\core\\\\a.mbt\"]", "C:/u/.moon/lib/core/a.mbt?"},
        {"\"sources\":[null,\"a.ts\"]", "/m/build/a.ts"},
    };
    for (iz i = 0; i < countof(heads); i++) {
        in.map = limap(&a, heads[i].head, "1010:0:4:0");
        LineInfo li = liread(&a, &in);
        Str path = li.files.len==1 ? li.files[0].path : li.err;
        b32 own  = li.files.len==1 && li.files[0].own;
        expect(t, concat(&a, "map.path ", heads[i].want), concat(&a, path, own ? Str("") : Str("?")),
               heads[i].want);
    }
    static struct { Str name; Str map; Str want; } bad[] = {
        {"json",    "{\"version\":3",  damaged},
        {"version", "{\"version\":2,\"sources\":[],\"mappings\":\"\"}", damaged},
        {"digit",   "{\"version\":3,\"sources\":[],\"mappings\":\"AA!A\"}", damaged},
        {"cut",     "{\"version\":3,\"sources\":[],\"mappings\":\"g\"}", damaged},
        {"long",    "{\"version\":3,\"sources\":[],\"mappings\":\"ggggggggA\"}", damaged},
        {"fields",  "{\"version\":3,\"sources\":[],\"mappings\":\"AAAAAA\"}", damaged},
        {"lines",   "{\"version\":3,\"sources\":[],\"mappings\":\"AAAA;AAAA\"}", damaged},
        {"nothing", "{\"version\":3}", nolines},
    };
    for (iz i = 0; i < countof(bad); i++) {
        in.map = bad[i].map;
        expect(t, concat(&a, "map.", bad[i].name), liread(&a, &in).err, bad[i].want);
    }

    // DWARF comes first, and the map only if that has no rows
    in.map  = limap(&a, srcs, "1010:0:4:0");
    in.line = litable(&a, 4, "\0a.c\0\0\0\0\0", liprogram(&a, "@20 .9 +4 $"));
    LineInfo li = liread(&a, &in);
    expect(t, "map.second", lirows(&a, &li, &in), "20:9s 24$");
    in.line = litable(&a, 4, "\0a.c\0\0\0\0\0", "");
    li = liread(&a, &in);
    expect(t, "map.instead", li.map ? lirows(&a, &li, &in) : li.err, "10:5s");
    in = {};
    expect(t, "map.neither", lineinfo(0, {}, &in).err,
           "it has no line info, as built without -g or stripped");
    in.apart = 1;
    expect(t, "map.apart", lineinfo(0, {}, &in).err,
           "its line info is in a file apart from it");

    // What a module's sections say of it
    in = {};
    linesection(&in, "external_debug_info", "\1x");
    linesection(&in, "sourceMappingURL", "\5" "a.map" "junk");
    expect(t, "section.apart", istr(&a, in.apart), "1");
    expect(t, "section.url", in.url, "a.map");

    // Where a map is
    static struct { Str url; Str want; } urls[] = {
        {"x.wasm.map", "x.wasm.map"}, {"./dice.wasm.map", "dice.wasm.map"},
        {"https://h:80/p/x.map?v=1#a", "x.map"}, {"..\\x.map", "x.map"},
        {"../..", ""}, {".", ""}, {"p/", ""}, {"", ""}, {"C:x.map", ""},
        {"data:application/json;base64,e30=", ""}, {"a\nb", ""},
    };
    for (iz i = 0; i < countof(urls); i++) {
        expect(t, concat(&a, "map.url ", urls[i].url), linemapname(urls[i].url), urls[i].want);
    }
    Str far = {allocbytes(&a, LINE_PATHMAX+1), LINE_PATHMAX+1};
    __builtin_memset(far.data, 'x', (uz)far.len);
    expect(t, "map.longest", istr(&a, linemapname(cuthead(far, 1)).len), istr(&a, LINE_PATHMAX));
    expect(t, "map.longer", linemapname(far), "");
    expect(t, "map.data", linemapdata(&a, "data:application/json;base64,e30="), "{}");
    expect(t, "map.plain", linemapdata(&a, "data:application/json,e30="), "");
    expect(t, "map.baddata", linemapdata(&a, "data:;base64,e3!="), "");
}

static void test_linepaths(Test *t)
{
    static struct { Str base, dir, name, want; } cases[] = {
        {"/src", "",             "a.c",         "/src/a.c"},
        {"/src", "sub",          "a.c",         "/src/sub/a.c"},
        {"/src", "../inc/.",     "a.h",         "/inc/a.h"},
        {"/src", "/usr/include", "x.h",         "/usr/include/x.h"},
        {"/src", "sub",          "/x//a.c",     "/x/a.c"},
        {"",     "",             "a.c",         "a.c"},
        {"",     "src/../lib",   "a.c",         "lib/a.c"},
        {"/a",   "",             "b\\c.c",      "/a/b\\c.c"},
        {"C:\\src", "sub",       "a.c",         "C:/src/sub/a.c"},
        {"c:/src",  "",          "..\\a.c",     "C:/a.c"},
        {"",     "src\\x",       "a.c",         "src/x/a.c"},
        {"/x",   "",             "D:\\u\\a.rs", "D:/u/a.rs"},
        {"/x",   "",             "file:///home/u/a.ts", "/home/u/a.ts"},
        {"/x",   "",             "file:///C:/u/a.ts",   "C:/u/a.ts"},
        {"/x",   "http://h/p",   "a.ts",        "http://h/p/a.ts"},
        // WSL's shares, as CMake writes them too; another's are POSIX'
        // unless written with a backslash
        {"C:/b", "//wsl.localhost/Debian/p", "a.c",    "//wsl.localhost/Debian/p/a.c"},
        {"//wsl$/Debian/p", "s\\t", "..\\a.c",         "//wsl$/Debian/p/s/a.c"},
        {"\\\\wsl.localhost\\Debian\\p", "", "a.c",   "//wsl.localhost/Debian/p/a.c"},
        {"/x",   "",             "//usr/include/a.h",  "/usr/include/a.h"},
        {"/home/u/.cargo/registry/src/x", "src", "lib.rs",
         "/home/u/.cargo/registry/src/x/src/lib.rs"},
        // Toolchains'
        {"/m",   "",             "~lib/rt/itcms.ts",   "~lib/rt/itcms.ts?"},
        {"/x",   "wasisdk://v27.0/build", "malloc.c",  "wasisdk://v27.0/build/malloc.c?"},
        {"/rustc/abc", "library/std/src", "lib.rs",    "/rustc/abc/library/std/src/lib.rs?"},
        {"/usr/src/rustc-1.97.1", "library/core/src", "lib.rs",
                                  "/usr/src/rustc-1.97.1/library/core/src/lib.rs?"},
        {"/home/me/.rustup/toolchains/x/lib/rustlib/src/rust", "library/core/src", "a.rs",
         "/home/me/.rustup/toolchains/x/lib/rustlib/src/rust/library/core/src/a.rs?"},
        {"/usr/src/wasi-libc-0.0~git2025-4", "dlmalloc/src", "malloc.c",
         "/usr/src/wasi-libc-0.0~git2025-4/dlmalloc/src/malloc.c?"},
        {"/usr/src/mine", "src",  "lib.rs",            "/usr/src/mine/src/lib.rs"},
        {"/rust/deps/dlmalloc-0.2", "src", "lib.rs",   "/rust/deps/dlmalloc-0.2/src/lib.rs?"},
        {"/emsdk/emscripten", "system/lib", "x.c",     "/emsdk/emscripten/system/lib/x.c?"},
        {"/x",   "",             "C:\\u\\.moon\\lib\\core\\a.mbt", "C:/u/.moon/lib/core/a.mbt?"},
        {"/x",   "/opt/wasi-sysroot/include", "stdio.h", "/opt/wasi-sysroot/include/stdio.h?"},
        {"/x",   "/opt/llvm/lib/clang/23/include", "stddef.h",
         "/opt/llvm/lib/clang/23/include/stddef.h?"},
        {"/x",   "/home/u/.cache/tinygo/wasi-libc-wasm32-unknown-wasi-generic-v1/include", "a.h",
         "/home/u/.cache/tinygo/wasi-libc-wasm32-unknown-wasi-generic-v1/include/a.h?"},
        {"/x",   "/home/u/go/pkg/mod/example.org/y@v1.2.3", "y.go",
         "/home/u/go/pkg/mod/example.org/y@v1.2.3/y.go?"},
        {"/x",   "/home/u/y/pkg/mod", "mod.go",        "/home/u/y/pkg/mod/mod.go"},
        {"/x",   "D:/gomod/example.org/y@v0.12.0-rc.1/z", "z.go",
         "D:/gomod/example.org/y@v0.12.0-rc.1/z/z.go?"},
        {"/x",   "/cache/go/mod/a@vb/y@v1.2.3", "y.go", "/cache/go/mod/a@vb/y@v1.2.3/y.go?"},
        {"/x",   "/home/u/y@v2", "y.go",               "/home/u/y@v2/y.go"},
        {"/x",   "/home/u", "y@v1",                    "/home/u/y@v1"},
        {"",     "", "<Go type>",                      "<Go type>?"},
        {"/x",   "", "<Go interface method>",          "/x/<Go interface method>?"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena     a    = t->perm;
        Arena     x    = carve(&a, 1<<16);
        LineInput in   = {};
        LineCtx   c    = {&in, &a};
        i32       f    = linefile(&c, x, cases[i].base, cases[i].dir, cases[i].name);
        i32       same = linefile(&c, x, cases[i].base, cases[i].dir, cases[i].name);
        Str       got  = f==0 && same==0 && c.files.len==1 ? c.files[0].path : Str("(none)");
        b32       own  = c.files.len==1 && c.files[0].own;
        expect(t, concat(&x, "path ", cases[i].want), concat(&x, got, own ? Str("") : Str("?")),
               cases[i].want);
    }

    // One file by either case where it is Windows', as its first path
    static struct { Str one, two; i32 want; } twice[] = {
        {"C:\\p\\Util.h", "c:/P/util.H",  0},
        {"\\\\h\\s\\p\\A.h", "\\\\H\\s\\p\\a.h", 0},
        {"//wsl$/D/p/A.h", "//wsl$/D/p/a.h", 1},  // Linux's
        {"C:/p/a.h",       "C:/p/b.h",     1},
        {"C:/p/a.h",       "D:/p/a.h",     1},
        {"/p/Util.h",      "/p/util.h",    1},
    };
    for (iz i = 0; i < countof(twice); i++) {
        Arena     a  = t->perm;
        Arena     x  = carve(&a, 1<<16);
        LineInput in = {};
        LineCtx   c  = {&in, &a};
        linefile(&c, x, {}, {}, twice[i].one);
        expect(t, concat(&x, "path.twice ", twice[i].two),
               istr(&x, linefile(&c, x, {}, {}, twice[i].two)), istr(&x, twice[i].want));
        LineInfo li = {};
        li.files = c.files;
        Str two  = linepath(&x, twice[i].two);
        expect(t, concat(&x, "path.source ", twice[i].two), istr(&x, linesource(&li, two)),
               istr(&x, twice[i].want));
        expect(t, "path.first", c.files[0].path, linepath(&x, twice[i].one));
    }

    // Prefixes within prefixes, in the memory that a path is checked for
    Arena a = t->perm;
    Buf   b(&a, LINE_PATHMAX);
    print(&b, "\\\\");
    while (b.len < LINE_PATHMAX-20) {
        print(&b, "?\\UNC\\");
    }
    print(&b, "h\\s\\a.c");
    Str       name = finish(&b);
    Arena     x    = carve(&a, 32*(name.len+2) + 256 + 64);
    LineInput in   = {};
    LineCtx   c    = {&in, &a};
    expect(t, "path.nested", linefile(&c, x, {}, {}, name)==0 ? c.files[0].path : c.err,
           "//h/s/a.c");
}

// Too little memory, of either kind, is a reason, and leaves perm as it
// was; and as many rows as fit are never exceeded.
static void test_lineroom(Test *t)
{
    Arena     a    = t->perm;
    LineInput dw   = liinput(&a, {li_lines64, countof(li_lines64)});
    LineFunc  func = {0x1001, 0x1100};
    LineInput sm   = {};
    sm.code    = 0x1000;
    sm.codelen = 0x100;
    sm.funcs   = {&func, 1, 1};
    sm.mapdir  = "/m";
    sm.map     = limap(&a, "\"sources\":[\"a.ts\",\"b.ts\"]",
                       "1010:0:4:0 1014:1:5:2 1018:0:6:0");

    // One of each with more: files, rows, and sequences not in order
    LineInput big = sm;
    LineInput two = {};
    Buf       seg(&a, 1<<10);
    Buf       src(&a, 1<<10);
    Buf       tab(&a, 1<<10);
    print(&src, "\"sources\":[");
    print(&tab, "\0");
    for (i32 i = 0; i < 40; i++) {
        printhex(&seg, (u64)(0x1010 + 4*(39-i)), 4);
        print(&seg, ":");
        print(&seg, (i64)i);
        print(&seg, ":4:0 ");
        print(&src, i ? Str(",\"") : Str("\""));
        print(&src, (i64)i);
        print(&src, ".ts\"");
        print(&tab, (i64)(i + 10));
        print(&tab, ".c\0\0\0\0");
    }
    print(&src, "]");
    print(&tab, "\0");
    big.map     = limap(&a, finish(&src), finish(&seg));
    two.code    = 0x1000;
    two.codelen = 0x100;
    two.line    = litable(&a, 4, finish(&tab),
                          liprogram(&a, "@40 .5 +4 $ @30 .5 +4 $ @20 .5 +4 $ @10 .5 +4 $"));
    LineInput *ins[]   = {&dw, &sm, &big, &two};
    Str        names[] = {"room.dwarf", "room.map", "room.bigmap", "room.two"};
    for (i32 i = 0; i < countof(ins); i++) {
        Arena    x    = a;
        LineInfo full = liread(&x, ins[i]);
        Str      want = lirows(&x, &full, ins[i]);
        i64      few = 0, all = 0, odd = 0;
        for (i32 k = 0; k < 2; k++) {
            iz most = k ? 1<<15 : 1<<14;
            for (iz n = 0; n < most; n += 8) {
                Arena    y   = x;
                Arena    p   = carve(&y, k ? 1<<14 : n);
                Arena    s   = carve(&y, k ? n : 1<<15);
                byte    *was = p.beg;
                LineInfo li  = lineinfo(&p, s, ins[i]);
                b32      ok  = !li.err.len && lirows(&y, &li, ins[i])==want;
                b32      out = endswith(li.err, "is too large") && p.beg==was && !li.rows.len;
                all += ok;
                few += out;
                odd += !ok && !out;
            }
        }
        expect(t, names[i], istr(&x, odd), "0");
        expect(t, concat(&x, names[i], ".both"), istr(&x, few && all), "1");
    }

    // A program with more rows than are ever read
    Str many = {allocbytes(&a, LINE_ROWMAX), LINE_ROWMAX};
    __builtin_memset(many.data, 1, (uz)many.len);  // a row each
    Str prog = concat(&a, liprogram(&a, "@10 .5"), many);
    prog = concat(&a, prog, "\0\1\1");
    LineInput in = {};
    in.code    = 0x1000;
    in.codelen = 0x100;
    in.line    = litable(&a, 4, "\0a.c\0\0\0\0\0", prog);
    expect(t, "room.rows", liread(&a, &in).err, "its line info is too large");

    // But as many as its bytes can make are: a row for each of a table's,
    // and for each two of a map's
    prog    = concat(&a, liprogram(&a, "@10 .5"), takehead(many, 1000));
    in.line = litable(&a, 4, "\0a.c\0\0\0\0\0", concat(&a, prog, "\0\1\1"));
    LineInfo li = liread(&a, &in);
    expect(t, "room.dense", li.err.len ? li.err : istr(&a, li.rows.len), "1002");
    Buf segs(&a, 1<<14);
    print(&segs, "1010:0:4:0");
    for (i32 i = 0; i < 1000; i++) {
        print(&segs, " 1011");
    }
    in.line = {};
    in.map  = limap(&a, "\"sources\":[\"a.ts\"]", finish(&segs));
    li = liread(&a, &in);
    expect(t, "room.densemap", li.err.len ? li.err : istr(&a, li.rows.len), "1001");
}

// Go's and TinyGo's libraries, wherever those are installed: a ? for each
// that isn't the plugin's own.
static void test_linego(Test *t)
{
    static struct { Str name; Str files; Str want; } cases[] = {
        {"windows",
         "C:\\u\\tinygo\\src\\runtime\\arch_tinygowasm.go c:/U/TinyGo/lib/wasi-libc/a.c "
         "C:/u/tinygo/src/os/file.go C:/u/golang/src/math/bits/bits.go "
         "C:/u/golang/src/strconv/itoa.go C:/u/golang/a.go C:/u/dice/dice.go C:/u/tinygone/a.go",
         "?????"},
        {"unix",
         "/usr/local/go/src/unicode/tables.go /usr/local/go/src/fmt/print.go "
         "/usr/local/lib/tinygo/src/runtime/runtime_tinygowasm.go "
         "/usr/local/lib/tinygo/src/internal/task/task.go /home/u/src/fmt/print.go",
         "????"},
        // Go's old layout, in the folder that Go itself is in
        {"gopath",
         "/home/u/go/src/math/bits/bits.go /home/u/go/src/vendor/golang.org/x/a.go "
         "/home/u/go/src/a.go /home/u/go/src/example.org/me/main.go",
         "???"},
        // With TinyGo in there too, whichever is found first
        {"within",
         "/home/u/go/src/math/bits/bits.go "
         "/home/u/go/src/example.org/tinygo/src/runtime/arch_tinygowasm.go "
         "/home/u/go/src/example.org/tinygo/lib/a.c /home/u/go/src/example.org/me/main.go",
         "???"},
        // Among Go's packages, where nothing tells which is the plugin
        {"among", "/usr/local/go/src/math/bits/bits.go /usr/local/go/src/app/main.go", ""},
        // A folder of projects isn't Go's for having some of its names
        {"none",
         "/home/u/src/runtime/main.go /home/u/src/math/a.go /home/u/src/runtime/tinygo/a.go "
         "/home/u/src/runtime/host_tinygo.go "
         "/src/runtime/arch_tinygowasm.go /src/math/bits/bits.go /src/a.go",
         ""},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Buf   b(&a, 1024);
        i32   n = 0;
        putbyte(&b, 0);
        for (Cut c = {{}, cases[i].files, 1}; c.tail.len; n++) {
            c = cut(c.tail, ' ');
            print(&b, c.head);
            print(&b, "\0\0\0\0");
        }
        putbyte(&b, 0);
        Str       names = finish(&b);
        LineInput in    = {};
        in.code    = 0x1000;
        in.codelen = 0x100;
        in.line    = litable(&a, 4, names, liprogram(&a, "@10 .5 +4 $"));
        LineInfo li = liread(&a, &in);
        Buf      got(&a, 64);
        for (iz k = 0; k < li.files.len; k++) {
            print(&got, li.files[k].own ? Str(".") : Str("?"));
        }
        Str name = concat(&a, "go.", cases[i].name);
        expect(t, concat(&a, name, ".files"), li.err.len ? li.err : istr(&a, li.files.len), istr(&a, n));
        Str is = finish(&got);
        Buf want(&a, 64);
        for (i32 k = 0; k < n; k++) {
            print(&want, k<cases[i].want.len ? Str("?") : Str("."));
        }
        expect(t, name, is, finish(&want));
    }
}

static void test_lineinfo(Test *t)
{
    test_linemodules(t);
    test_linedamage(t);
    test_linetables(t);
    test_lineprologue(t);
    test_linework(t);
    test_linemaps(t);
    test_linepaths(t);
    test_linego(t);
    test_lineroom(t);
}
