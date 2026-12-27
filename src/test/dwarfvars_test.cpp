// Variables: what the calls of a plugin hold where they stop, by its debug
// info (dwarfvars.cpp, and plugin.cpp's views of a stop). The plugin is
// tests/plugins/vars.c, whose lines are known here by their comments, in
// its four builds: at -O0 and -O2, each for wasm32 and wasm64.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 vr_vars[] = {
    #embed "../../tests/plugins/vars.wasm"
};
static u8 vr_vars64[] = {
    #embed "../../tests/plugins/vars64.wasm"
};
static u8 vr_varso[] = {
    #embed "../../tests/plugins/varso.wasm"
};
static u8 vr_varso64[] = {
    #embed "../../tests/plugins/varso64.wasm"
};
static u8 vr_source[] = {
    #embed "../../tests/plugins/vars.c"
};
static u8 vr_inlines[] = {
    #embed "../../tests/plugins/inlines.wasm"
};
static u8 vr_inlineso[] = {
    #embed "../../tests/plugins/inlineso.wasm"
};
static u8 vr_insource[] = {
    #embed "../../tests/plugins/inlines.cpp"
};
static u8 vr_returnso[] = {
    #embed "../../tests/plugins/returnso.wasm"
};
static u8 vr_returnsource[] = {
    #embed "../../tests/plugins/returns.c"
};
static u8 vr_ways[] = {
    #embed "../../tests/plugins/ways.wasm"
};
static u8 vr_wayso[] = {
    #embed "../../tests/plugins/wayso.wasm"
};
static u8 vr_waysource[] = {
    #embed "../../tests/plugins/ways.c"
};
static u8 vr_visits[] = {
    #embed "../../tests/plugins/visits.wasm"
};
static u8 vr_visitsog[] = {
    #embed "../../tests/plugins/visitsog.wasm"
};
static u8 vr_visitso[] = {
    #embed "../../tests/plugins/visitso.wasm"
};
static u8 vr_visitsource[] = {
    #embed "../../tests/plugins/visits.c"
};
static u8 vr_zeroedo[] = {
    #embed "../../tests/plugins/zeroedo.wasm"
};
static u8 vr_zeroedsource[] = {
    #embed "../../tests/plugins/zeroed.c"
};
static u8 vr_classes[] = {
    #embed "../../tests/plugins/classes.wasm"
};
static u8 vr_classes64[] = {
    #embed "../../tests/plugins/classes64.wasm"
};
static u8 vr_cxxsource[] = {
    #embed "../../tests/plugins/classes.cpp"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

static Str vrmark(DbRig *r, i32 line)  // its name, or null
{
    Cut c = {{}, r->source, 1};
    for (i32 i = 0; i < line; i++) {
        c = cut(c.tail, '\n');
    }
    return line>0 ? dbmark(c.head) : Str{};
}

// Load a build, stopping on each line that has a name, and call its tool.
static DbRig *vrcall(DbRig *r, Str source, Str file, Str tool)
{
    Arena           *a    = r->a;
    Slice<DbgBreak>  all  = {};
    i32              line = 1;
    r->source = source;
    r->file   = file;
    for (Str rest = source; rest.len; line++) {
        Cut c = cut(rest, '\n');
        if (dbmark(c.head).len && !startswith(c.head, "//")) {
            DbgBreak b = {};
            b.id     = line;
            b.source = file;
            b.line   = line;
            b.text   = dbgtext(c.head);
            all = push(a, all, b);
        }
        rest = c.tail;
    }
    dbgkeep(r->os, &r->d, all, r->x);
    dbload(r);
    dbtool(r, tool);
    return r;
}

static DbRig *vrrig(Arena *a, Str wasm, Str tool)
{
    return vrcall(dbrig(a, wasm), {vr_source, countof(vr_source)},
                  "/prospero/tests/plugins/vars.c", tool);
}

// The frames of its stop, each its function and the name of its line.
static Str vrstack(DbRig *r)
{
    Slice<PlugFrame> f = plugheld(r->p) ? plugframes(r->p, r->a) : Slice<PlugFrame>{};
    Buf              b(r->a, 128);
    for (iz i = 0; i < f.len; i++) {
        print(&b, i ? Str(" < ") : Str{});
        print(&b, f[i].name);
        print(&b, vrmark(r, f[i].line).len ? Str(":") : Str{});
        print(&b, vrmark(r, f[i].line));
    }
    return finish(&b);
}

// Go on until it stops on a line with a name, the nth time.
static b32 vrgo(DbRig *r, Str name, i32 nth = 1)
{
    for (i32 i = 0; i < 1000; i++) {
        dbrun(r);
        if (!plugheld(r->p)) {
            return 0;
        }
        Slice<PlugFrame> f = plugframes(r->p, r->a);
        if (f.len && vrmark(r, f[0].line)==name && !--nth) {
            return 1;
        }
        dbgo(r, GO_ON);
    }
    return 0;
}

// With the addresses that aren't null, which a build may move, as 0x*.
static Str vrmask(Arena *a, Str s)
{
    Buf b(a, s.len+16);
    for (iz i = 0; i < s.len;) {
        iz n = 0;
        for (Str x = cuthead(s, i+2<s.len ? i+2 : s.len);
             startswith(cuthead(s, i), "0x") && n<x.len &&
             (digit(x[n]) || (x[n]>='a' && x[n]<='f')); n++) {}
        if (n>0 && n<=8 && !(n==1 && s[i+2]=='0')) {
            print(&b, "0x*");
            i += 2 + n;
        } else {
            putbyte(&b, s[i++]);
        }
    }
    return finish(&b);
}

// The rows of a listing, a line each: "NAME: TYPE = VALUE", with + where
// it can be opened, - where it is, and why in place of a value it lacks.
static Str vrrows(Arena *a, Slice<DwRow> rows)
{
    Buf b(a, 4096);
    for (iz i = 0; i < rows.len; i++) {
        DwRow *w = &rows[i];
        for (i32 k = 0; k < w->depth; k++) {
            print(&b, "  ");
        }
        if (w->more) {
            print(&b, "... of ");
            print(&b, w->path);
            putbyte(&b, '\n');
            continue;
        }
        print(&b, !w->kids ? Str{} : w->open ? Str("- ") : Str("+ "));
        print(&b, w->name);
        print(&b, w->path.len && !(w->path==w->name) && !w->depth ? Str(" (") : Str{});
        print(&b, w->path.len && !(w->path==w->name) && !w->depth ? w->path : Str{});
        print(&b, w->path.len && !(w->path==w->name) && !w->depth ? Str(")") : Str{});
        print(&b, ": ");
        print(&b, w->type);
        print(&b, w->why.len ? Str(" <") : Str(" = "));
        print(&b, w->why.len ? w->why : w->value);
        print(&b, w->why.len ? Str(">\n") : Str("\n"));
    }
    return vrmask(a, finish(&b));
}

// The paths open: words.
static Slice<DwOpen> vropen(Arena *a, Str s)
{
    Slice<DwOpen> r = {};
    for (Cut c = {{}, s, 1}; c.tail.len;) {
        c = cut(c.tail, ' ');
        r = c.head.len ? push(a, r, {c.head, 0}) : r;
    }
    return r;
}

static Str vrlist(DbRig *r, iz frame, Str open, Str path = {}, b32 globals = 0)
{
    Slice<PlugFrame> f = plugframes(r->p, r->a);
    if (frame >= f.len) {
        return "(no such frame)";
    }
    Arena         rows = carve(r->a, 1<<20);
    Arena         x    = carve(r->a, 4<<20);
    Slice<DwOpen> o    = vropen(r->a, open);
    if (f[frame].call < 0) {  // no debug info has it
        Arena    y = carve(r->a, 2<<20);
        WasmView v = plugwasm(r->p, &x, y, &f[frame]);
        return vrrows(r->a, globals  ? wasmlistglobals(&v, &rows, x, o)    :
                            path.len ? wasmlistpath(&v, &rows, x, path, o) :
                                       wasmlistvars(&v, &rows, x, o));
    }
    DwView v = plugview(r->p, &x, &f[frame]);
    return vrrows(r->a, globals  ? dwlistglobals(&v, &rows, x, o)    :
                        path.len ? dwlistpath(&v, &rows, x, path, o) :
                                   dwlistvars(&v, &rows, x, o));
}

// Where the builds have the variables of each scope, and their values. A
// build is at -O0 (0) or -O2 (1), or it is the same in both (2).
static void testvarlists(Test *t, Arena *a, Str name, Str wasm, i32 opt)
{
    static struct {
        i32 opt;
        Str tool;
        Str mark;
        i32 nth;
        iz  frame;
        Str open;
        Str stack;
        Str want;
    } all[] = {
        {2, "vars", "scalars", 1, 0, "",
            "scalars:scalars < prospero_tool",
            "count: int = 3\n"
            "letter: char = 113 'q'\n"
            "tiny: i8 = -5\n"
            "octet: u8 = 200\n"
            "small: i16 = -3000\n"
            "port: u16 = 65535\n"
            "mask: u32 = 4294967280\n"
            "far: i64 = -1099511627776\n"
            "most: u64 = 18446744073709551615\n"
            "yes: _Bool = true\n"
            "third: float = 0.1\n"
            "pi: double = 3.141592653589793\n"
            "none: double = nan\n"
            "least: float = -inf\n"
            "quad: long double = 1.5\n"
            "huge: __int128 = 0x10000000000000000000000000\n"
            "minus: __int128 = -7\n"
            "ascii: unsigned char = 122 'z'\n"
            "color: Color = BLUE\n"
            "other: Color = 9\n"
            "flags: Flags = LOUD|BRIGHT\n"
            "both: complex = 1 - 2.5i\n"
            "fixed: const int = 11\n"
        },
        {0, "vars", "structs", 1, 0, "given list list->next where *where bits mixed mixed.raw text "
            "text.data word grid grid[1] words words[1] row *row message "
            "steps colors pair",
            "structs:structs < prospero_tool",
            "- given: Node = {next=0x0, value=20, name=\"twenty\"}\n"
            "  next: Node * = 0x0\n"
            "  value: i32 = 20\n"
            "  + name: Str = \"twenty\"\n"
            "+ last: Node = {next=0x0, value=3, name=\"last\"}\n"
            "+ first: Node = {next=0x*, value=1, name=\"first\"}\n"
            "- list: Node * = 0x* {next=0x*, value=1, name=\"first\"}\n"
            "  - next: Node * = 0x* {next=0x0, value=3, name=\"last\"}\n"
            "    next: Node * = 0x0\n"
            "    value: i32 = 3\n"
            "    + name: Str = \"last\"\n"
            "  value: i32 = 1\n"
            "  + name: Str = \"first\"\n"
            "- where: Node ** = 0x*\n"
            "  - *where: Node * = 0x* {next=0x*, value=1, name=\"first\"}\n"
            "    + next: Node * = 0x* {next=0x0, value=3, name=\"last\"}\n"
            "    value: i32 = 1\n"
            "    + name: Str = \"first\"\n"
            "- bits: Bits = {kind=5, delta=-9, wide=737894400291, last=true}\n"
            "  kind: u32 = 5\n"
            "  delta: i32 = -9\n"
            "  wide: u64 = 737894400291\n"
            "  last: _Bool = true\n"
            "- mixed: Mixed = {kind=2, real=2.59032e-318, x=-1, y=7, raw={word=1684234849, bytes=\"abcd\"}}\n"
            "  kind: i32 = 2\n"
            "  real: double = 2.59032e-318\n"
            "  x: i16 = -1\n"
            "  y: i16 = 7\n"
            "  - raw: union {...} = {word=1684234849, bytes=\"abcd\"}\n"
            "    word: u32 = 1684234849\n"
            "    + bytes: u8[4] = \"abcd\"\n"
            "- text: Str = \"a \\\"quote\\\"\\n\\x01\\xff π\"\n"
            "  - data: u8 * = 0x* \"a \\\"quote\\\"\\n\\x01\\xff π\"\n"
            "    *data: u8 = 97 'a'\n"
            "  len: iz = 15\n"
            "+ empty: Str = \"\"\n"
            "- word: char[8] = \"hello\"\n"
            "  [0]: char = 104 'h'\n"
            "  [1]: char = 101 'e'\n"
            "  [2]: char = 108 'l'\n"
            "  [3]: char = 108 'l'\n"
            "  [4]: char = 111 'o'\n"
            "  [5]: char = 0\n"
            "  [6]: char = 0\n"
            "  [7]: char = 0\n"
            "- grid: i32[2][3] = {{1, 2, 3}, {4, 5, 6}}\n"
            "  + [0]: i32[3] = {1, 2, 3}\n"
            "  - [1]: i32[3] = {4, 5, 6}\n"
            "    [0]: i32 = 4\n"
            "    [1]: i32 = 5\n"
            "    [2]: i32 = 6\n"
            "- words: Str[2] = {\"one\", \"two\"}\n"
            "  + [0]: Str = \"one\"\n"
            "  - [1]: Str = \"two\"\n"
            "    + data: u8 * = 0x* \"two\"\n"
            "    len: iz = 3\n"
            "- row: i32[3] * = 0x* {4, 5, 6}\n"
            "  - *row: i32[3] = {4, 5, 6}\n"
            "    [0]: i32 = 4\n"
            "    [1]: i32 = 5\n"
            "    [2]: i32 = 6\n"
            "call: int (*)(int) = 0x* triple\n"
            "any: void * = 0x*\n"
            "- message: char * = 0x* \"a message\"\n"
            "  *message: char = 97 'a'\n"
            "wild: char * = 0x* (outside of memory)\n"
            "- steps: double[3] = {0.5, 1, 1e100}\n"
            "  [0]: double = 0.5\n"
            "  [1]: double = 1\n"
            "  [2]: double = 1e100\n"
            "- colors: Color[2] = {RED, GREEN}\n"
            "  [0]: Color = RED\n"
            "  [1]: Color = GREEN\n"
            "- pair: struct {...} = {a=1, b=2}\n"
            "  a: int = 1\n"
            "  b: int = 2\n"
        },
        {0, "vars", "lengths", 1, 0, "squares",
            "lengths:lengths < prospero_tool",
            "n: int = 4\n"
            "- squares: i32[4] = {0, 1, 4, 9}\n"
            "  [0]: i32 = 0\n"
            "  [1]: i32 = 1\n"
            "  [2]: i32 = 4\n"
            "  [3]: i32 = 9\n"
        },
        {2, "vars", "inner", 1, 0, "x",
            "scopes:inner < prospero_tool",
            "x (x#3): int = 1\n"
            "y: int = 2\n"
            "calls: int = 7\n"
            "x (x#2): int = 20\n"
            "- x: char * = 0x* \"inner\"\n"
            "  *x: char = 105 'i'\n"
        },
        {2, "vars", "middle", 1, 0, "",
            "scopes:middle < prospero_tool",
            "x (x#2): int = 1\n"
            "y: int = 2\n"
            "calls: int = 7\n"
            "x: int = 20\n"
        },
        {2, "vars", "turn", 2, 0, "",
            "scopes:turn < prospero_tool",
            "x: int = 1\n"
            "y (y#2): int = 2\n"
            "calls: int = 7\n"
            "i: int = 1\n"
            "y: int = 101\n"
        },
        {2, "vars", "outer", 1, 0, "",
            "scopes:outer < prospero_tool",
            "x: int = 1\n"
            "y: int = 2\n"
            "calls: int = 7\n"
        },
        {2, "vars", "doubled", 1, 0, "",
            "twice:doubled < fourfold:half < inlines:inlines < prospero_tool",
            "n: int = 5\n"
            "r: int = 10\n"
        },
        {1, "vars", "doubled", 1, 1, "",
            "twice:doubled < fourfold:half < inlines:inlines < prospero_tool",
            "n: int = 5\n"
            "half: int <optimized away here>\n"
        },
        {0, "vars", "doubled", 2, 0, "",
            "twice:doubled < fourfold:fourfold < inlines:inlines < prospero_tool",
            "n: int = 10\n"
            "r: int = 20\n"
        },
        {0, "vars", "doubled", 2, 1, "",
            "twice:doubled < fourfold:fourfold < inlines:inlines < prospero_tool",
            "n: int = 5\n"
            "half: int = 10\n"
        },
        {2, "vars", "inlined", 1, 0, "",
            "inlines:inlined < prospero_tool",
            "n: int = 5\n"
            "a: int = 20\n"
            "b: int = 42\n"
        },
        {0, "vars", "space", 2, 0, "s",
            "spaces:space < prospero_tool",
            "- s: Str = \" two\"\n"
            "  + data: u8 * = 0x* \" two\"\n"
            "  len: iz = 4\n"
            "n: iz = 1\n"
        },
        {0, "vars", "spaces", 1, 0, "",
            "spaces:spaces < prospero_tool",
            "+ s: Str = \"two\"\n"
            "n: iz = 2\n"
        },
        {1, "vars", "spaces", 1, 0, "",
            "spaces:spaces < prospero_tool",
            "s: Str <optimized away>\n"
            "n: iz <optimized away here>\n"
        },
        {0, "crash", "crash", 2, 0, "at at->next",
            "crash:crash < crash:crashing < crash:crashing < prospero_tool",
            "- at: Node * = 0x* {next=0x0, value=20, name=\"twenty\"}\n"
            "  next: Node * = 0x0\n"
            "  value: i32 = 20\n"
            "  + name: Str = \"twenty\"\n"
            "depth: int = 0\n"
            "here: int = 0\n"
            "lost: Node * = 0x* (outside of memory)\n"
        },
        {1, "crash", "crash", 2, 0, "at at->next",
            "crash:crash < prospero_tool",
            "at: Node * <optimized away>\n"
            "depth: int <optimized away here>\n"
            "here: int <optimized away here>\n"
            "lost: Node * = 0x* (outside of memory)\n"
        },
        {0, "crash", "crash", 2, 1, "at",
            "crash:crash < crash:crashing < crash:crashing < prospero_tool",
            "- at: Node * = 0x* {next=0x0, value=20, name=\"twenty\"}\n"
            "  next: Node * = 0x0\n"
            "  value: i32 = 20\n"
            "  + name: Str = \"twenty\"\n"
            "depth: int = 1\n"
            "here: int = 10\n"
        },
        {1, "crash", "crash", 2, 1, "at",
            "crash:crash < prospero_tool",
            "len: int <optimized away>\n"
            "+ name: char[16] = \"crash\"\n"
        },
        {0, "crash", "crash", 2, 2, "",
            "crash:crash < crash:crashing < crash:crashing < prospero_tool",
            "+ at: Node * = 0x* {next=0x*, value=10, name=\"ten\"}\n"
            "depth: int = 2\n"
            "here: int = 20\n"
        },
    };
    for (iz i = 0; i < countof(all); i++) {
        if (all[i].opt!=2 && all[i].opt!=opt) {
            continue;
        }
        Arena  x  = *a;
        Str    is = concat(&x, concat(&x, concat(&x, name, "."), all[i].mark), ".");
        DbRig *r  = vrrig(&x, wasm, all[i].tool);
        is = concat(&x, is, istr(&x, all[i].frame));
        if (expect(t, concat(&x, is, ".stops"), vrgo(r, all[i].mark, all[i].nth) ? "1" : "0", "1")) {
            expect(t, concat(&x, is, ".stack"), vrstack(r), all[i].stack);
            expect(t, is, vrlist(r, all[i].frame, all[i].open), all[i].want);
        }
        plugfree(r->p);
    }
}

// What a path is to: the rows of a watch of it.
static void testvarpaths(Test *t, Arena *a, Str name, Str wasm)
{
    static struct {
        Str mark;
        Str path;
        Str want;
    } all[] = {
        {"structs", "first.value",               "i32 = 1"},
        {"structs", "list->next->name",          "Str = \"last\""},
        {"structs", "list.next.value",           "i32 = 3"},          // . as ->
        {"structs", "*list",                     "Node = {next=0x*, value=1, name=\"first\"}"},
        {"structs", "(*list).value",             "i32 = 1"},
        {"structs", "(**where).next->value",     "i32 = 3"},
        {"structs", "where->value",              "i32 = 1"},
        {"structs", "*list->next",               "Node = {next=0x0, value=3, name=\"last\"}"},
        {"structs", "words[1].len",              "iz = 3"},
        {"structs", "grid[1]",                   "i32[3] = {4, 5, 6}"},
        {"structs", "grid[1][2]",                "i32 = 6"},
        {"structs", "grid[words[0].len-2]",      "<it lacks a ]>"},   // no arithmetic
        {"structs", "grid[pair.a][0x1]",         "i32 = 5"},
        {"structs", " grid [ 1 ] [ 0 ] ",        "i32 = 4"},
        {"structs", "(*row)[1]",                 "i32 = 5"},
        {"structs", "row[-1]",                   "i32[3] = {1, 2, 3}"},
        {"structs", "mixed.raw.bytes[1]",        "u8 = 98 'b'"},
        {"structs", "mixed.y",                   "i16 = 7"},
        {"structs", "bits.delta",                "i32 = -9"},
        {"structs", "text[2]",                   "u8 = 34 '\"'"},      // past its pointer
        {"structs", "text[15]",                  "<it is past the end>"},
        {"structs", "text[-1]",                  "<it is past the end>"},
        {"structs", "message[9]",                "char = 0"},
        {"structs", "grid[2]",                   "<it is past the array's end>"},
        {"structs", "grid[x]",                   "<there is no x here>"},
        {"structs", "grid[12z]",                 "<its index isn't a number>"},
        {"structs", "grid[1",                    "<it lacks a ]>"},
        {"structs", "(grid[1]",                  "<it lacks a )>"},
        {"structs", "nodes[0].next->name",       "Str = \"twenty\""},  // globals
        {"structs", "hidden",                    "int = 42"},
        {"structs", "colors[1]",                 "Color = GREEN"},
        {"structs", "nothing",                   "<there is no nothing here>"},
        {"structs", "list->none",                "<it has no none>"},
        {"structs", "list->value.x",             "<it has no members>"},
        {"structs", "bits[0]",                   "<it has no elements>"},
        {"structs", "*bits",                     "<it isn't a pointer>"},
        {"structs", "*wild",                     "<its address is outside of memory>"},
        {"structs", "list->next->next->value",   "<it is a null pointer>"},
        {"structs", "list + 1",                  "<there is more after it than it can have>"},
        {"structs", " ",                         "<it isn't a variable>"},
        {"structs", "12",                        "<it isn't a variable>"},
        {"structs", "last#2",                    "<there is no last here>"},
        {"inner",   "x",                         "char * = 0x* \"inner\""},
        {"inner",   "x#2",                       "int = 20"},
        {"inner",   "x#3",                       "int = 1"},
        {"inner",   "x#4",                       "<there is no x here>"},
        {"inner",   "total",                     "volatile int = "},   // by its beginning
    };
    for (iz i = 0; i < countof(all);) {
        Arena  x = *a;
        Str    mark = all[i].mark;
        DbRig *r    = vrrig(&x, wasm, "vars");
        b32    ok   = vrgo(r, mark);
        expect(t, concat(&x, concat(&x, name, ".paths."), mark), ok ? "1" : "0", "1");
        for (; i<countof(all) && all[i].mark==mark; i++) {
            Arena y   = x;
            Str   got = {};
            r->a = &y;
            got  = ok ? trim(vrlist(r, 0, {}, all[i].path)) : Str{};
            Str is = cuthead(got, find(got, all[i].want)<0 ? 0 : find(got, all[i].want));
            is = endswith(all[i].want, "= ") ? takehead(is, all[i].want.len) : is;
            expect(t, concat(&y, concat(&y, name, ".path "), all[i].path), is, all[i].want);
        }
        plugfree(r->p);
    }
}

// What C++ has: names by scope, base classes, and pointers to members. A
// path's "=" is for the whole listing, with what it names open.
static void testvarclasses(Test *t, Arena *a, Str name, Str wasm)
{
    static struct {
        Str mark;
        Str path;
        Str want;
    } all[] = {
        {"one",     "state",             "volatile int = 111"},
        {"one",     "level",             "volatile int = 5"},   // the only one
        {"one",     "deep::level",       "volatile int = 5"},
        {"one",     "::state",           "volatile int = 1"},
        {"one",     "two::state",        "volatile int = 222"},
        {"one",     "one::Limits::most", "int = 333"},
        {"one",     "Limits::most",      "int = 333"},
        {"one",     "one::none",         "<there is no one::none here>"},
        {"two",     "state",             "volatile int = 222"},
        {"two",     "most",              "int = 444"},
        {"two",     "own",               "int = 6"},          // by this
        {"two",     "::one::state",      "volatile int = 111"},
        {"hidden",  "name",              "const char * = 0x* \"rex\""},
        {"hidden",  "legs",              "int = 4"},
        {"hidden",  "this->name",        "const char * = 0x* \"rex\""},
        {"diamond", "w.top",             "int = 21"},
        {"diamond", "other->top",        "int = 21"},
        {"diamond", "half->top",         "int = 7"},
        {"diamond", "=w",
            "+ half: Left * = 0x* {top=7, _vptr$Left=0x*, left=0}\n"
            "- w: Whole = {top=21, _vptr$Left=0x*, left=22, top=21, _vptr$Right=0x*, right=23, whole=24}\n"
            "  top: int = 21\n"
            "  + _vptr$Left: __vtbl_ptr_type * = 0x*\n"
            "  left: int = 22\n"
            "  top: int = 21\n"
            "  + _vptr$Right: __vtbl_ptr_type * = 0x*\n"
            "  right: int = 23\n"
            "  whole: int = 24\n"
            "+ other: Right * = 0x* {top=21, _vptr$Right=0x*, right=23}\n"},
        {"members", "s->sides",          "int = 3"},
        {"members", "table[0].method",   "Method = 0x* Shape::plain(int)"},
        {"members", "table[1].method",   "Method = 0x* Shape::twice(int)"},
        {"members", "table[2].method",   "Method = virtual, at 0x0"},
        {"members", "table[1].after",    "int = 2"},
        {"members", "list",              "Amount[4] = {MANY, ONE, NIL, 9}"},
        {"members", "*grid",             "int[3] = {1, 2, 3}"},
        {"members", "**grid",            "int = 1"},
        {"wide",    "big",               "u100 = 0x140000000000000000000007"},
        {"wide",    "minus",             "i128 = -9"},
        {"wide",    "pair",              "complex = 3 + 4i"},
    };
    for (iz i = 0; i < countof(all);) {
        Arena  x    = *a;
        Str    mark = all[i].mark;
        DbRig *r    = vrcall(dbrig(&x, wasm), {vr_cxxsource, countof(vr_cxxsource)},
                             "/prospero/tests/plugins/classes.cpp", "classes");
        b32    ok   = vrgo(r, mark);
        expect(t, concat(&x, concat(&x, name, ".classes."), mark), ok ? "1" : "0", "1");
        for (; i<countof(all) && all[i].mark==mark; i++) {
            Arena y    = x;
            Str   path = all[i].path;
            b32   list = startswith(path, "=");
            Str   got  = {};
            r->a = &y;
            got  = !ok  ? Str{} :
                   list ? vrlist(r, 0, cuthead(path, 1)) : trim(vrlist(r, 0, {}, path));
            iz    at   = list ? 0 : find(got, all[i].want);
            expect(t, concat(&y, concat(&y, name, ".class "), path),
                   cuthead(got, at<0 ? 0 : at), all[i].want);
        }
        plugfree(r->p);
    }
}

// The globals of a source, by paths that are to them where the call is, and
// so are watches of them.
static void testvarglobals(Test *t, Arena *a, Str name, Str wasm, Str tool, Str mark, Str open,
                           Str want)
{
    DbRig *r = tool=="classes"
        ? vrcall(dbrig(a, wasm), {vr_cxxsource, countof(vr_cxxsource)},
                 "/prospero/tests/plugins/classes.cpp", "classes")
        : vrrig(a, wasm, tool);
    name = concat(a, concat(a, name, ".globals."), mark);
    if (!expect(t, name, vrgo(r, mark) ? "1" : "0", "1")) {
        return;
    }
    expect(t, name, vrlist(r, 0, open, {}, 1), want);

    Slice<PlugFrame> f    = plugframes(r->p, a);
    Arena            rows = carve(a, 1<<20);
    Arena            x    = carve(a, 4<<20);
    DwView           v    = plugview(r->p, &x, &f[0]);
    Slice<DwRow>     all  = dwlistglobals(&v, &rows, x, {});
    for (iz i = 0; i < all.len; i++) {
        Slice<DwRow> got = all[i].path.len ? dwlistpath(&v, &rows, x, all[i].path, {})
                                           : Slice<DwRow>{};
        expect(t, concat(a, concat(a, name, " watched "), all[i].name),
               got.len ? got[0].value : Str("no path"), all[i].value);
    }
    plugfree(r->p);
}

// Rows past those shown of a level, how a string is cut, and all of it.
static void testvarmore(Test *t, Arena *a, Str wasm)
{
    DbRig *r = vrrig(a, wasm, "vars");
    if (!expect(t, "vars.more.stops", vrgo(r, "structs") ? "1" : "0", "1")) {
        return;
    }
    Slice<PlugFrame> f    = plugframes(r->p, a);
    Arena            rows = carve(a, 1<<20);
    Arena            x    = carve(a, 4<<20);
    DwView           v    = plugview(r->p, &x, &f[0]);
    DwOpen           word = {"word", 3};
    Slice<DwOpen>    open = push(a, Slice<DwOpen>{}, word);
    Slice<DwRow>     got  = dwlistpath(&v, &rows, x, "word", open);
    expect(t, "vars.more", vrrows(a, got),
           "- word: char[8] = \"hello\"\n"
           "  [0]: char = 104 'h'\n"
           "  [1]: char = 101 'e'\n"
           "  [2]: char = 108 'l'\n"
           "  ... of word\n");
    // All of memory as text, by a pointer into it
    DwObj o = dwfind(&v, &x, "message");
    Buf   b(a, 1<<10);
    dwvalue(&v, x, &b, &o);
    expect(t, "vars.whole", vrmask(a, finish(&b)), "0x* \"a message\"");

    // A function pointer, as the table is by then
    swashm_Instance *inst  = r->p->halt.frames[f[0].frame].frame.instance;
    i32              self  = r->p->halt.frames[f[0].frame].frame.funcidx;
    swashm_Table    *table = swashm_tableof(inst, 0);
    Str              why   = {};
    o = dwfind(&v, &x, "call");
    u64 at = dwbits(&v, &o, &why);
    swashm_Val  to[2]   = {};
    static Str  want[2] = {"0x* structs", "0x*"};
    to[0].type    = to[1].type = SWASHM_FUNCREF;
    to[0].as.func = swashm_funcof(inst, self);
    for (i32 i = 0; i < 2; i++) {
        Buf is(a, 256);
        expect(t, "vars.table.set", istr(a, swashm_tableset(table, at, to[i])), "0");
        dwvalue(&v, x, &is, &o);
        expect(t, "vars.table", vrmask(a, finish(&is)), want[i]);
    }
    plugfree(r->p);
}

// A float as itself: the x87 would keep more of a literal than fits in one.
static f64 vrf32(f32 v)
{
    f32 volatile r = v;
    return r;
}

static void testvarfloats(Test *t, Arena *a)
{
    static struct {
        f64 v;
        i32 size;
        Str want;
    } all[] = {
        {0,                       8, "0"},      {-0.0,         8, "-0"},
        {0.1,                     8, "0.1"},    {vrf32(0.1f),    4, "0.1"},
        {vrf32(0.1f),               8, "0.10000000149011612"},
        {1e23,                    8, "1e23"},   {5e-324,       8, "5e-324"},
        {1.7976931348623157e308,  8, "1.7976931348623157e308"},
        {2.2250738585072014e-308, 8, "2.2250738585072014e-308"},
        {9007199254740992.0,      8, "9007199254740992"},
        {vrf32(123456789.0f),       4, "123456790"},
        {vrf32(3.4028234663852886e38f), 4, "3.4028235e38"},
        {vrf32(1e-45f),             4, "1e-45"},  {1e21,         8, "1e21"},
        {-1.5,                    8, "-1.5"},   {100,          8, "100"},
        {1e-7,                    8, "1e-7"},   {0.000001,     8, "0.000001"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Buf b(a, 64);
        dwfloat(&b, all[i].v, all[i].size);
        expect(t, concat(a, "vars.float ", all[i].want), finish(&b), all[i].want);
    }
    static struct {
        u32 bits;
        Str want;
    } halves[] = {
        {0x0000, "0"},      {0x8000, "-0"},   {0x3c00, "1"},    {0x3555, "0.3333"},
        {0x7bff, "65500"},  {0x0001, "6e-8"}, {0x0400, "0.00006104"}, {0xc248, "-3.14"},
        {0x7c00, "inf"},    {0xfc00, "-inf"}, {0x7e00, "nan"},
    };
    for (iz i = 0; i < countof(halves); i++) {
        Buf b(a, 64);
        dwfloat(&b, dwhalf(halves[i].bits), 2);
        expect(t, concat(a, "vars.half ", halves[i].want), finish(&b), halves[i].want);
    }
    static struct {
        u64 lo;
        u64 hi;
        Str want;
    } quads[] = {
        {0,                  0x3fff000000000000, "1"},
        {0,                  0xc000400000000000, "-2.5"},
        {0x999999999999999a, 0x3ffb999999999999, "0.1"},
        {0,                  0,                  "0"},
        {0,                  0x7fff000000000000, "inf"},
        {0,                  0x7fff800000000000, "nan"},
        {0,                  0x7000000000000000, "0x1p12289"},   // past a double's
    };
    for (iz i = 0; i < countof(quads); i++) {
        Buf b(a, 64);
        dwquad(&b, quads[i].lo, quads[i].hi);
        expect(t, concat(a, "vars.quad ", quads[i].want), finish(&b), quads[i].want);
    }
}

// Its stops as it is told to go, from where "inlines" stops it: each by
// what stopped it, the function, and the line's name or its number.
static Str vrsteps(DbRig *r, Str breaks, Str script)
{
    Arena           *a   = r->a;
    Slice<DbgBreak>  all = {};
    i32              n   = 1;
    for (Str rest = r->source; rest.len; n++) {
        Cut c = cut(rest, '\n');
        Str m = dbmark(c.head);
        for (Str names = breaks; m.len && names.len;) {
            Cut name = cut(names, ' ');
            if (name.head==m && !startswith(c.head, "//")) {
                DbgBreak b = {};
                b.id     = n;
                b.source = r->file;
                b.line   = n;
                b.text   = dbgtext(c.head);
                all = push(a, all, b);
            }
            names = name.tail;
        }
        rest = c.tail;
    }
    dbgkeep(r->os, &r->d, all, r->x);  // for the first step to find

    Buf b(a, 1<<10);
    for (iz i = 0; i < script.len; i++) {
        dbgo(r, script[i]=='o' ? GO_OVER : script[i]=='i' ? GO_INTO :
                script[i]=='u' ? GO_OUT  : GO_ON);
        dbrun(r);
        PlugHalt *h = plugheld(r->p);
        print(&b, i ? Str(", ") : Str{});
        if (!h) {
            print(&b, "over");
            break;
        }
        Slice<PlugFrame> f = plugframes(r->p, a);
        print(&b, f.len && f[0].name=="prospero_tool" ? f[0].name : Str{});
        for (iz k = 0; k<f.len && f[k].name!="prospero_tool"; k++) {
            print(&b, k ? Str(" < ") : h->kind==HALT_BREAK ? Str("!") : Str{});
            print(&b, cut(f[k].name, '<').head);  // less what a template is of
            putbyte(&b, ':');
            if (vrmark(r, f[k].line).len) {
                print(&b, vrmark(r, f[k].line));
            } else {
                print(&b, (i64)f[k].line);
            }
        }
    }
    return finish(&b);
}

// Steps and breakpoints of calls put inline, two deep, are as if they were
// calls: one of them has no code of its own where the next begins, so that
// a site can be on two lines, and going on from one can stop at the other
// without anything having run.
static void testvarinlined(Test *t, Arena *a, Str name, Str wasm, b32 opt)
{
    static struct { b32 opt; Str breaks; Str script; Str want; } all[] = {
        {0, "", "oo",
         "inlines:again, "
         "inlines:inlined"},
        {0, "", "iiiiiiiiii",
         "fourfold:half < inlines:inlines, "
         "twice:twice < fourfold:half < inlines:inlines, "
         "twice:doubled < fourfold:half < inlines:inlines, "
         "twice:77 < fourfold:half < inlines:inlines, "
         "fourfold:half < inlines:inlines, "
         "fourfold:fourfold < inlines:inlines, "
         "twice:twice < fourfold:fourfold < inlines:inlines, "
         "twice:doubled < fourfold:fourfold < inlines:inlines, "
         "twice:77 < fourfold:fourfold < inlines:inlines, "
         "inlines:inlines"},
        {0, "", "iiiu",
         "fourfold:half < inlines:inlines, "
         "twice:twice < fourfold:half < inlines:inlines, "
         "twice:doubled < fourfold:half < inlines:inlines, "
         "fourfold:half < inlines:inlines"},
        {0, "", "iiuo",
         "fourfold:half < inlines:inlines, "
         "twice:twice < fourfold:half < inlines:inlines, "
         "fourfold:half < inlines:inlines, "
         "fourfold:fourfold < inlines:inlines"},
        {0, "half twice", "cccc",
         "!fourfold:half < inlines:inlines, "
         "!twice:twice < fourfold:half < inlines:inlines, "
         "!twice:twice < fourfold:fourfold < inlines:inlines, "
         "!twice:twice < inlines:again"},
        {0, "twice", "cccc",
         "!twice:twice < fourfold:half < inlines:inlines, "
         "!twice:twice < fourfold:fourfold < inlines:inlines, "
         "!twice:twice < inlines:again, "
         "over"},
        {0, "fourfold doubled", "cccc",
         "!twice:doubled < fourfold:half < inlines:inlines, "
         "!fourfold:fourfold < inlines:inlines, "
         "!twice:doubled < fourfold:fourfold < inlines:inlines, "
         "!twice:doubled < inlines:again"},
        {0, "doubled", "oo",
         "!twice:doubled < fourfold:half < inlines:inlines, "
         "twice:77 < fourfold:half < inlines:inlines"},
        {0, "fourfold", "cio",
         "!fourfold:fourfold < inlines:inlines, "
         "twice:twice < fourfold:fourfold < inlines:inlines, "
         "twice:doubled < fourfold:fourfold < inlines:inlines"},
        // Optimized code has none left for most of these lines
        {1, "", "iiiiii",
         "fourfold:half < inlines:inlines, "
         "twice:doubled < fourfold:half < inlines:inlines, "
         "fourfold:fourfold < inlines:inlines, "
         "twice:doubled < fourfold:fourfold < inlines:inlines, "
         "inlines:again, "
         "twice:doubled < inlines:again"},
        {1, "", "oo",
         "inlines:again, "
         "inlines:inlined"},
        {1, "", "iioo",
         "fourfold:half < inlines:inlines, "
         "twice:doubled < fourfold:half < inlines:inlines, "
         "fourfold:fourfold < inlines:inlines, "
         "inlines:again"},
        {1, "half twice", "ccc",
         "!fourfold:half < inlines:inlines, "
         "!twice:doubled < fourfold:half < inlines:inlines, "
         "!twice:doubled < fourfold:fourfold < inlines:inlines"},
        {1, "fourfold inlined", "ccc",
         "!fourfold:fourfold < inlines:inlines, "
         "!inlines:inlined, "
         "over"},
    };
    for (iz i = 0; i < countof(all); i++) {
        if (all[i].opt != opt) {
            continue;
        }
        Arena  x = *a;
        DbRig *r = vrrig(&x, wasm, "vars");
        Str    is = concat(&x, concat(&x, name, ".inlined."), all[i].breaks);
        is = concat(&x, concat(&x, is, ":"), all[i].script);
        if (expect(t, is, vrgo(r, "inlines") ? "1" : "0", "1")) {
            expect(t, is, vrsteps(r, all[i].breaks, all[i].script), all[i].want);
        }
        plugfree(r->p);
    }
}

// Lines whose code is mostly of calls put inline, a loop or a call at the
// beginning of another, one in several parts, and a library's that call back
// and are never stopped in.
static void testvarinlines(Test *t, Arena *a, Str name, Str wasm, b32 opt)
{
    static struct { b32 opt; Str from; Str breaks; Str script; Str want; } all[] = {
        {0, "turn", "", "oooooooo",
         "turns:puts, turns:last, turns:for, turns:turn, turns:puts, "
         "turns:last, turns:for, turns:turn"},
        {0, "turn", "", "iiii",
         "turns:puts, put:put < turns:puts, turns:last, turns:for"},
        {0, "turn", "puts", "cccc",
         "!turns:puts, !turns:puts, !turns:puts, over"},
        {0, "turn", "put", "cuuc",
         "!put:put < turns:puts, turns:last, !put:put < turns:puts, "
         "!put:put < turns:puts"},
        {0, "count", "", "iiiii",
         "count:length, length:zero < count:length, "
         "length:while < count:length, length:counting < count:length, "
         "length:while < count:length"},
        {0, "count", "", "ooo",
         "count:length, count:after, count:done"},
        {0, "count", "length", "cc",
         "!count:length, over"},
        {0, "count", "while", "ccccccc",
         "!length:while < count:length, !length:while < count:length, "
         "!length:while < count:length, !length:while < count:length, "
         "!length:while < count:length, !length:while < count:length, over"},
        {0, "twice", "", "iiiiii",
         "more:more < twice:twice, twice:twice, more:more < twice:twice, "
         "twice:twice, twice:twiced, prospero_tool"},
        {0, "twice", "", "oo",
         "twice:twiced, prospero_tool"},
        {0, "twice", "more", "cccc",
         "!more:more < twice:twice, !more:more < twice:twice, "
         "!more:more < calls:applied, over"},
        {0, "twice", "twice", "c",
         "over"},
        {0, "parts", "one two three", "cccc",
         "!parts:two, !parts:three, !parts:one, !parts:three"},
        {0, "parts", "swap", "cccccc",
         "!swap:swap < parts:two, !swap:swap < parts:three, "
         "!swap:swap < parts:one, !swap:swap < parts:three, over"},
        {0, "mixed", "", "iiiiiiiiii",
         "operator():lambda < mixed:17 < calls:mixed, "
         "own:own < mixed:18 < calls:mixed, "
         "own:owned < mixed:18 < calls:mixed, "
         "own:own < mixed:18 < calls:mixed, "
         "own:owned < mixed:18 < calls:mixed, "
         "operator():lambda < mixed:19 < calls:mixed, calls:mixed, "
         "calls:applied, own:own < applied:10 < calls:applied, "
         "own:owned < applied:10 < calls:applied"},
        {0, "mixed", "", "ooo",
         "calls:applied, calls:called, prospero_tool"},
        {0, "own", "", "uuu",
         "calls:mixed, prospero_tool, over"},
        {0, "own", "own", "uuuu",
         "!own:own < mixed:18 < calls:mixed, calls:mixed, "
         "!own:own < applied:10 < calls:applied, calls:applied"},
        {0, "lambda", "lambda", "uuu",
         "!operator():lambda < mixed:19 < calls:mixed, calls:mixed, "
         "prospero_tool"},
        {0, "applied", "", "iiiii",
         "own:own < applied:10 < calls:applied, "
         "own:owned < applied:10 < calls:applied, calls:applied, "
         "more:more < calls:applied, calls:applied"},
        {1, "turn", "", "oooooo",
         "turns:puts, turns:last, turns:turn, turns:puts, turns:last, "
         "turns:turn"},
        {1, "turn", "", "iiii",
         "turns:puts, put:put < turns:puts, turns:last, turns:turn"},
        {1, "turn", "puts", "cccc",
         "!turns:puts, !turns:puts, !turns:puts, over"},
        {1, "count", "length", "cc",
         "!count:length, over"},
        {1, "count", "counting", "cccccc",
         "!length:counting < count:length, "
         "!length:counting < count:length, "
         "!length:counting < count:length, "
         "!length:counting < count:length, "
         "!length:counting < count:length, over"},
        {1, "twice", "more", "cccc",
         "!more:more < twice:twice, !more:more < twice:twice, "
         "!more:more < calls:applied, over"},
        {1, "twice", "twice", "c",
         "over"},
        {1, "parts", "one two three", "cccc",
         "!parts:two, !parts:three, !parts:one, !parts:three"},
        {1, "parts", "swap", "cccccc",
         "!swap:swap < parts:two, !swap:swap < parts:three, "
         "!swap:swap < parts:one, !swap:swap < parts:three, over"},
        {1, "own", "", "uuu",
         "calls:applied, prospero_tool, over"},
        {1, "own", "own", "uuuu",
         "!own:own < mixed:18 < calls:mixed, calls:applied, "
         "!own:own < applied:10 < calls:applied, calls:applied"},
        {1, "lambda", "lambda", "uuu",
         "!operator():lambda < mixed:19 < calls:mixed, calls:applied, "
         "prospero_tool"},
        {1, "applied", "", "iiiii",
         "own:own < applied:10 < calls:applied, "
         "own:owned < applied:10 < calls:applied, calls:applied, "
         "more:more < calls:applied, calls:applied"},
    };
    for (iz i = 0; i < countof(all); i++) {
        if (all[i].opt != opt) {
            continue;
        }
        Arena  x = *a;
        DbRig *r = vrcall(dbrig(&x, wasm), {vr_insource, countof(vr_insource)},
                          "/prospero/tests/plugins/inlines.cpp", "inlines");
        Str    is = concat(&x, concat(&x, name, "."), all[i].from);
        is = concat(&x, concat(&x, is, "."), all[i].breaks);
        is = concat(&x, concat(&x, is, ":"), all[i].script);
        if (expect(t, is, vrgo(r, all[i].from) ? "1" : "0", "1")) {
            expect(t, is, vrsteps(r, all[i].breaks, all[i].script), all[i].want);
        }
        plugfree(r->p);
    }
}

// A complex type of one byte, whose parts have none, as no compiler makes.
static void testvarodd(Test *t, Arena *a)
{
    // What precedes a global's name, as debug info may have it: a ':' alone
    // is no scope's, and at the outermost, only :: is one
    static struct {
        Str  in;
        Str  want;
    } scopes[] = {
        {"",      "-1"},
        {"::",    "-1"},
        {":",     "-2"},
        {":::",   "-2"},
        {"a:",    "-2"},
        {"a::",   "-2"},
        {":a::",  "-2"},
        {"::a:",  "-2"},
    };
    for (iz i = 0; i < countof(scopes); i++) {
        Arena  x = *a;
        DwInfo d = {};
        Str    is = concat(&x, "dwisin ", scopes[i].in);
        Buf    b(&x, 16);
        print(&b, dwisin(&d, -1, scopes[i].in));
        expect(t, is, finish(&b), scopes[i].want);
    }

    Str wasm = clone(a, Str{vr_vars, countof(vr_vars)});
    iz  info = find(wasm, ".debug_info");
    i32 n    = 0;
    for (iz i = info; i>=0 && i+1<wasm.len; i++) {
        if (wasm[i]==DW_ATE_complex && wasm[i+1]==16) {
            wasm[i+1] = 1;
            n++;
        }
    }
    DbRig *r  = vrrig(a, wasm, "vars");
    b32    ok = n && vrgo(r, "scalars");
    Str    is = ok ? vrlist(r, 0, {}, "both") : Str{};
    expect(t, "vars.odd", trim(is), "both: complex = 0x0 + 0x0i");
    plugfree(r->p);
}

// Work that is spent is said to be, and nothing else is then: each row is as
// with all of it, or lacks its value for that alone.
static void testvarspent(Test *t, Arena *a, Str name, Str wasm)
{
    DbRig *r = vrrig(a, wasm, "vars");
    if (!expect(t, concat(a, name, ".spent.stops"), vrgo(r, "structs") ? "1" : "0", "1")) {
        return;
    }
    Slice<PlugFrame> f    = plugframes(r->p, a);
    Slice<DwOpen>    open = vropen(a, "given list list->next colors text");
    Str              path = "list->next->name";
    Arena            all  = carve(a, 1<<20);
    Arena            x    = carve(a, 4<<20);
    DwView           v    = plugview(r->p, &x, &f[0]);
    DwInfo          *d    = &r->p->vars;
    Slice<DwRow>     want = dwlistvars(&v, &all, x, open);
    i64              used = DW_LOOK - d->work;
    i32              bad  = 0;
    i32              cut  = 0;
    for (i64 work = 0; work < used+2; work += 1 + used/400) {
        Arena        rows = *a;
        Arena        part = carve(&rows, 1<<20);
        DwView       w    = v;
        d->work = work;
        w.enums = 0;
        Slice<DwRow> got  = dwlistvars(&w, &part, x, open);
        for (iz i = 0; i < got.len; i++) {
            DwRow *g = &got[i];
            b32    is = i<want.len && !g->more && g->name==want[i].name;
            bad += !g->more && !(g->why==dwspent) &&
                   !(is && g->value==want[i].value && g->why==want[i].why);
            cut += g->why==dwspent || g->more;
        }
        d->work = work/8;
        got  = dwlistpath(&w, &part, x, path, {});
        bad += got.len!=1 || !(got[0].why==dwspent || got[0].value=="\"last\"");
    }
    expect(t, concat(a, name, ".spent"), bad ? Str("wrong") : cut ? Str("right") : Str("none cut"), "right");
    plugfree(r->p);
}

static void vrleb(Buf *b, u64 v)
{
    for (; v > 127; v >>= 7) {
        putbyte(b, (u8)(v | 128));
    }
    putbyte(b, (u8)v);
}

static void vrword(Buf *b, i64 v, i32 size = 4)
{
    for (i32 i = 0; i < size; i++) {
        putbyte(b, (u8)(v >> 8*i));
    }
}

static void vrtext(Buf *b, Str s, iz longer = 0)  // and so many more
{
    print(b, s);
    for (iz i = 0; i < longer; i++) {
        putbyte(b, 'z');
    }
    putbyte(b, 0);
}

static void vrvariable(Buf *b, Str name, iz longer, i64 type)
{
    vrleb(b, 3);
    vrtext(b, name, longer);
    vrword(b, type);
    putbyte(b, 5);      // at 1024
    putbyte(b, 3);
    vrword(b, 1024);
}

static void vrblocks(Buf *b, i64 lo, i64 size, i64 type, i32 depth, i32 *n)
{
    if (*n > 0) {
        --*n;
        vrleb(b, 5);
        vrword(b, lo);
        vrword(b, size);
        vrvariable(b, "v", 0, type);
        for (i32 i = 0; i<4 && depth<6; i++) {
            vrblocks(b, lo, size, type, depth+1, n);
        }
        putbyte(b, 0);
    }
}

// The module with other debug info, but for its lines: a unit's, less its
// length, its layouts, and its lists of locations.
static Str vrdebug(Arena *a, Str wasm, Str abbrev, Str info, Str loc)
{
    Buf r(a, wasm.len + abbrev.len + info.len + loc.len + 1024);
    print(&r, takehead(wasm, 8));
    for (DwCur c = {wasm, 8}; c.at < wasm.len;) {
        iz    beg  = c.at;
        u64   id   = dwint(&c, 1);
        DwCur body = {dwbytes(&c, dwuleb(&c))};
        Str   name = id ? Str{} : dwbytes(&body, dwuleb(&body));
        if (!startswith(name, ".debug") || name==".debug_line") {
            print(&r, takehead(cuthead(wasm, beg), c.at-beg));
        }
    }
    struct { Str name; Str data; } own[] = {
        {".debug_info", info}, {".debug_abbrev", abbrev}, {".debug_loc", loc},
    };
    for (iz i = 0; i < countof(own); i++) {
        iz len = own[i].data.len + (i ? 0 : 4);
        putbyte(&r, 0);
        vrleb(&r, (u64)(1 + own[i].name.len + len));
        vrleb(&r, (u64)own[i].name.len);
        print(&r, own[i].name);
        if (!i) {
            vrword(&r, info.len);
        }
        print(&r, own[i].data);
    }
    return finish(&r);
}

// The module with other debug info for a function of its own, which begins
// at an address: what a compiler wouldn't write. Its names have many MB, or
// its blocks are all of the same code.
enum { VR_LOCAL, VR_MEMBER, VR_TYPE, VR_BLOCKS, VR_EMPTY };

static Str vrhostile(Arena *a, Str wasm, i32 kind, i64 lo, i64 size)
{
    static u8 abbrev[] = {
        1, 0x11, 1, 0x03, 0x08, 0x10, 0x17, 0x1b, 0x08, 0, 0,             // unit
        2, 0x2e, 1, 0x03, 0x08, 0x11, 0x01, 0x12, 0x06, 0x40, 0x18, 0, 0, // function
        3, 0x34, 0, 0x03, 0x08, 0x49, 0x13, 0x02, 0x18, 0, 0,             // variable
        4, 0x24, 0, 0x03, 0x08, 0x3e, 0x0b, 0x0b, 0x0b, 0, 0,             // base type
        5, 0x0b, 1, 0x11, 0x01, 0x12, 0x06, 0, 0,                         // block
        6, 0x13, 1, 0x03, 0x08, 0x0b, 0x0b, 0, 0,                         // struct
        7, 0x0d, 0, 0x03, 0x08, 0x49, 0x13, 0x38, 0x0b, 0, 0,             // member
        0,
    };
    iz  more = 3 << 20;
    Buf b(a, 5<<20);
    vrword(&b, 4, 2);
    vrword(&b, 0);
    putbyte(&b, 4);
    vrleb(&b, 1);
    vrtext(&b, "tests/plugins/vars.c");
    vrword(&b, 0);
    vrtext(&b, "/prospero");
    i64 word = 4 + b.len;
    vrleb(&b, 4);
    vrtext(&b, "int", kind==VR_TYPE ? more : 0);
    putbyte(&b, kind==VR_EMPTY ? DW_ATE_csigned : DW_ATE_signed);
    putbyte(&b, kind==VR_EMPTY ? 0 : 4);
    i64 type = 4 + b.len;
    vrleb(&b, 6);
    vrtext(&b, "S");
    putbyte(&b, 4);
    vrleb(&b, 7);
    vrtext(&b, "m", kind==VR_MEMBER ? more : 0);
    vrword(&b, word);
    putbyte(&b, 0);
    putbyte(&b, 0);
    vrleb(&b, 2);
    vrtext(&b, "structs");
    vrword(&b, lo);
    vrword(&b, size);
    putbyte(&b, 4);
    putbyte(&b, 0xed);
    putbyte(&b, 0);
    putbyte(&b, 1);
    putbyte(&b, 0x9f);
    vrvariable(&b, "first", 0, kind==VR_MEMBER ? type : word);
    if (kind == VR_LOCAL) {
        vrvariable(&b, "v", more, word);
    } else if (kind == VR_BLOCKS) {
        i32 n = 700;
        vrblocks(&b, lo, size, word, 0, &n);
    }
    putbyte(&b, 0);
    putbyte(&b, 0);
    return vrdebug(a, wasm, {abbrev, countof(abbrev)}, finish(&b), {});
}

static void testvarhostile(Test *t, Arena *a)
{
    static struct {
        Str name;
        i32 kind;
        i32 rows;
        Str want;  // how they begin
    } all[] = {
        {"local",  VR_LOCAL,  2,   "first: int = 0\nvzzz"},
        {"member", VR_MEMBER, 2,   "first:  <there is too much debug info to look through>\n"},
        {"type",   VR_TYPE,   2,   "first:  <there is too much debug info to look through>\n"},
        {"blocks", VR_BLOCKS, 701, "first: int = 0\nv (v#"},
        {"empty",  VR_EMPTY,  1,   "first: int = 0 + 0i\n"},
    };
    Str    wasm = {vr_vars, countof(vr_vars)};
    DbRig *r    = vrrig(a, wasm, "vars");
    b32    ok   = vrgo(r, "structs");
    i64    lo   = 0;
    i64    size = 0;
    if (ok) {
        iz k = linefunc(&r->p->src, r->p->halt.frames[0].frame.offset);
        lo   = k<0 ? 0 : r->p->src.funcs[k].beg - r->p->code.off;
        size = k<0 ? 0 : r->p->src.funcs[k].end - r->p->src.funcs[k].beg;
    }
    plugfree(r->p);
    for (iz i = 0; i<countof(all) && expect(t, "vars.hostile", size>0 ? "1" : "0", "1"); i++) {
        Arena x   = *a;
        Str   got = {};
        Str   bad = vrhostile(&x, wasm, all[i].kind, lo, size);
        r = vrcall(dbrig(&x, bad, 8<<20), {vr_source, countof(vr_source)},
                   "/prospero/tests/plugins/vars.c", "vars");
        if (vrgo(r, "structs")) {
            got = vrlist(r, 0, "first");
            got = vrlist(r, 0, "first", "first").len ? got : Str{};
        }
        i32 rows = 0;
        for (iz k = 0; k < got.len; k++) {
            rows += got[k] == '\n';
        }
        Str name = concat(&x, "vars.hostile.", all[i].name);
        expect(t, name, takehead(got, all[i].want.len<got.len ? all[i].want.len : got.len),
               all[i].want);
        expect(t, concat(&x, name, ".rows"), istr(&x, rows), istr(&x, all[i].rows));
        expect(t, concat(&x, name, ".len"), got.len<100000 ? Str("short") : Str("long"), "short");
        plugfree(r->p);
    }
}

// A function's variables as said to be in its locals, which the code may
// contradict, as after wasm-opt: @N is local N, whole, +N as much more, /N
// a piece of so many bytes, and fN what is N past the frame's base. A list
// has it for all of the code (~), after so many entries for none, and a type
// is i(nt), l(ong), d(ouble), a struct of 8 bytes, an array of as many as the
// last such variable says (v), or an enum of that (e). Those of one in it
// follow a (.
static Str vrlocals(Arena *a, Str wasm, i64 lo, i64 size, i32 base, Str vars, i32 many = 0)
{
    static u8 abbrev[] = {
        1, 0x11, 1, 0x03, 0x08, 0x10, 0x17, 0x1b, 0x08, 0, 0,             // unit
        2, 0x2e, 1, 0x03, 0x08, 0x11, 0x01, 0x12, 0x06, 0x40, 0x18, 0, 0, // function
        3, 0x34, 0, 0x03, 0x08, 0x49, 0x13, 0x02, 0x18, 0, 0,             // variable
        4, 0x24, 0, 0x03, 0x08, 0x3e, 0x0b, 0x0b, 0x0b, 0, 0,             // base type
        5, 0x0b, 1, 0x11, 0x01, 0x12, 0x06, 0, 0,                         // block
        6, 0x13, 0, 0x03, 0x08, 0x0b, 0x0b, 0, 0,                         // struct
        7, 0x34, 0, 0x03, 0x08, 0x49, 0x13, 0x02, 0x17, 0, 0,             // one with a list
        8, 0x2e, 1, 0x03, 0x08, 0, 0,                                     // a function in it
        9, 0x01, 1, 0x49, 0x13, 0, 0,                                     // array
        10, 0x21, 0, 0x37, 0x13, 0, 0,                                    // its count
        11, 0x04, 0, 0x03, 0x08, 0x49, 0x13, 0, 0,                        // enum
        0,
    };
    Buf b(a, 1024);
    Buf l(a, 1024+(vars.len/4+1)*many*10);
    vrword(&b, 4, 2);
    vrword(&b, 0);
    putbyte(&b, 4);
    vrleb(&b, 1);
    vrtext(&b, "tests/plugins/vars.c");
    vrword(&b, 0);
    vrtext(&b, "/prospero");
    static struct { Str name; u8 as; u8 size; } types[] = {
        {"int", DW_ATE_signed, 4}, {"long", DW_ATE_signed, 8}, {"double", DW_ATE_float, 8}, {"S", 0, 8},
    };
    i64 type[countof(types)];
    for (iz i = 0; i < countof(types); i++) {
        type[i] = 4 + b.len;
        vrleb(&b, types[i].as ? 4 : 6);
        vrtext(&b, types[i].name);
        if (types[i].as) {
            putbyte(&b, types[i].as);
        }
        putbyte(&b, types[i].size);
    }
    vrleb(&b, 2);
    vrtext(&b, "scalars");
    vrword(&b, lo);
    vrword(&b, size);
    putbyte(&b, 4);
    print(&b, "\xed\0");
    putbyte(&b, (u8)base);
    putbyte(&b, 0x9f);
    i64 self = 0;  // the last of an odd type, and where that is to go
    iz  odd  = 0;
    b32 ofe  = 0;
    for (Cut c = {{}, vars, 1}; c.tail.len;) {
        c = cut(c.tail, ' ');
        Str s = c.head;  // NAME:TYPE~@N+N/N, {, ( or )
        if (s==")") {
            putbyte(&b, 0);
            continue;
        } else if (s=="{") {
            vrleb(&b, 5);
            vrword(&b, lo);
            vrword(&b, size);
            continue;
        } else if (s=="(") {
            vrleb(&b, 8);
            vrtext(&b, "within");
            continue;
        }
        Cut n    = cut(s, ':');
        b32 list = n.tail[1] == '~';
        u8  kind = n.tail[0];
        Buf x(a, 16);
        for (iz i = 1+list; i < n.tail.len; i += 2) {
            u8 v = (u8)(n.tail[i+1] - 'A');
            switch (n.tail[i]) {
            case '@': print(&x, "\xed\0"); putbyte(&x, v);    break;
            case '+': putbyte(&x, 0x23);    putbyte(&x, v);    break;
            case 'f': putbyte(&x, 0x91);    putbyte(&x, v);    break;
            }
            if (n.tail[i] != 'f' && i+2>=n.tail.len) {
                putbyte(&x, 0x9f);
            } else if (i+2<n.tail.len && n.tail[i+2]=='/') {
                print(&x, "\x9f\x93");
                putbyte(&x, (u8)(n.tail[i+3] - 'A'));
                break;
            }
        }
        Str expr = finish(&x);
        self = kind=='v' || kind=='e' ? 4+b.len : self;
        vrleb(&b, list ? 7 : 3);
        vrtext(&b, n.head);
        odd  = kind=='v' || kind=='e' ? b.len : odd;
        ofe  = kind=='e';
        vrword(&b, type[kind=='i' ? 0 : kind=='l' ? 1 : kind=='d' ? 2 : 3]);
        if (list) {
            vrword(&b, l.len);
            for (i32 i = 0; i < many; i++) {
                vrword(&l, 1);
                vrword(&l, 2);
                vrword(&l, 0, 2);
            }
            vrword(&l, lo);
            vrword(&l, lo+size);
            vrword(&l, expr.len, 2);
            print(&l, expr);
            vrword(&l, 0, 8);
        } else {
            vrleb(&b, (u64)expr.len);
            print(&b, expr);
        }
    }
    putbyte(&b, 0);
    i64 array = 4 + b.len;
    vrleb(&b, 9);
    vrword(&b, type[0]);
    vrleb(&b, 10);
    vrword(&b, self ? self : type[0]);
    putbyte(&b, 0);
    i64 num = 4 + b.len;
    vrleb(&b, 11);
    vrtext(&b, "E");
    vrword(&b, array);
    putbyte(&b, 0);
    Str info = finish(&b);
    for (i32 i = 0; i<4 && odd; i++) {
        info.data[odd+i] = (u8)((ofe ? num : array) >> 8*i);
    }
    return vrdebug(a, wasm, {abbrev, countof(abbrev)}, info, finish(&l));
}

// The function's locals, as -O0 has them: its parameters, 3 and 'q' as A
// and B, which are of 32 bits, C the frame's base, D and E of 64 bits, and
// [ of 64, set only past where it stops.
static void testvarlocals(Test *t, Arena *a)
{
    static struct {
        Str name;
        i32 base;
        Str vars;
        Str want;
    } all[] = {
        {"fit", 2, "a:i@A b:l~@D c:l@A+B",
            "a: int = 3\nb: long = -1\nc: long = 4\n"},
        {"unset", 2, "a:i@A b:l@[ c:l~@[",
            "a: int = 3\nb: long <its place can't be made out>\nc: long <its place can't be made out>\n"},
        // One of them that isn't a number tells nothing of the rest
        {"part", 2, "a:i@A b:S@A c:l@A/I d:i~@B",
            "a: int = 3\nb: S <its place can't be made out>\nc: long <optimized away>\n"
            "d: int = 113\n"},
        {"narrow", 2, "a:i@A b:l@A c:d@D d:ifA",
            "a: int <its debug info doesn't fit its code>\n"
            "b: long <its debug info doesn't fit its code>\n"
            "c: double <its debug info doesn't fit its code>\n"
            "d: int <its debug info doesn't fit its code>\n"},
        {"float", 2, "a:i@A b:d~@B",
            "a: int <its debug info doesn't fit its code>\n"
            "b: double <its debug info doesn't fit its code>\n"},
        {"block", 2, "a:i@A { b:l~@A )",
            "a: int <its debug info doesn't fit its code>\n"
            "b: long <its debug info doesn't fit its code>\n"},
        {"within", 2, "a:i@A ( b:l@A { c:l@A ) ) d:i@B",
            "a: int = 3\nd: int = 113\n"},
        {"after", 2, "( { ) ) a:i@A b:l@A",
            "a: int <its debug info doesn't fit its code>\n"
            "b: long <its debug info doesn't fit its code>\n"},
        {"base", 3, "a:ifA b:i@A", "a: int <its place can't be made out>\nb: int = 3\n"},
        // An array's count in a variable that is itself of that type
        {"self", 2, "a:i@A b:v@A", "a: int = 3\nb: int[] = {...}\n"},
        {"selfenum", 2, "a:i@A b:e@A", "a: int = 3\nb: E = its size isn't known\n"},
    };
    Str    wasm = {vr_vars, countof(vr_vars)};
    DbRig *r    = vrrig(a, wasm, "vars");
    b32    ok   = vrgo(r, "scalars");
    i64    lo   = 0;
    i64    size = 0;
    if (ok) {
        iz k = linefunc(&r->p->src, r->p->halt.frames[0].frame.offset);
        lo   = k<0 ? 0 : r->p->src.funcs[k].beg - r->p->code.off;
        size = k<0 ? 0 : r->p->src.funcs[k].end - r->p->src.funcs[k].beg;
    }
    plugfree(r->p);
    for (iz i = 0; i<countof(all) && expect(t, "vars.locals", size>0 ? "1" : "0", "1"); i++) {
        Arena x   = *a;
        Str   got = "it didn't stop";
        Str   its = vrlocals(&x, wasm, lo, size, all[i].base, all[i].vars);
        r = vrcall(dbrig(&x, its), {vr_source, countof(vr_source)},
                   "/prospero/tests/plugins/vars.c", "vars");
        if (vrgo(r, "scalars")) {
            got = vrlist(r, 0, "");
        }
        expect(t, concat(&x, "vars.locals.", all[i].name), got, all[i].want);
        plugfree(r->p);
    }

    // What looking for them reads is counted: 3 lists of 5000
    Arena x   = *a;
    Str   its = vrlocals(&x, wasm, lo, size, 2, "a:i~@A b:i~@A c:i~@A", 5000);
    r = vrcall(dbrig(&x, its), {vr_source, countof(vr_source)},
               "/prospero/tests/plugins/vars.c", "vars");
    Str got = "it didn't stop";
    if (vrgo(r, "scalars")) {
        Slice<PlugFrame> f = plugframes(r->p, &x);
        DwView           v = plugview(r->p, &x, &f[0]);
        DwInfo          *d = v.d;
        d->work = 1 << 20;
        Str is  = dwmisfits(&v, dwcalldie(d, f[0].call));
        i64 did = (1<<20) - d->work;
        d->work = 1000;
        Str cut = dwmisfits(&v, dwcalldie(d, f[0].call));
        got = is.len ? is : did<15000 ? Str("not counted") : !(cut==dwspent) ? Str("not told") :
              d->work<-100 ? Str("went on") : Str("counted");
        d->work = DW_LOOK;
    }
    expect(t, "vars.locals.work", got, "counted");
    plugfree(r->p);
}

// Out of a call that a loop follows at once, one that begins a function put
// inline: to the line that calls that one, not past it.
static void testvarreturns(Test *t, Arena *a)
{
    static struct { Str script; Str want; } all[] = {
        {"uo", "calls:waited, calls:ponged"},
        {"oo", "ping:pingend < calls:pinged, calls:waited"},
        {"ii", "ping:pingend < calls:pinged, calls:waited"},
        {"ui", "calls:waited, waitfor:while < calls:waited"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena  x = *a;
        DbRig *r = vrcall(dbrig(&x, {vr_returnso, countof(vr_returnso)}),
                          {vr_returnsource, countof(vr_returnsource)},
                          "/prospero/tests/plugins/returns.c", "returns");
        Str    is = concat(&x, "returnso:", all[i].script);
        if (expect(t, is, vrgo(r, "ping") ? "1" : "0", "1")) {
            expect(t, is, vrsteps(r, "", all[i].script), all[i].want);
        }
        plugfree(r->p);
    }
}

// A breakpoint stops whichever way the program comes to its line, and steps
// through a loop don't stop where it doesn't come, at a return before it. The
// optimized build has both conditions in one instruction, at none of theirs.
static void testvarways(Test *t, Arena *a)
{
    static struct { b32 opt; Str at; Str breaks; Str script; Str want; } all[] = {
        {0, "one", "one", "ccc", "!arms:one, !arms:one, over"},
        {1, "one", "one", "ccc", "over"},
        {0, "for", "", "oooooooooo",
         "total:add, total:count, total:for, total:add, total:count, total:for, "
         "total:add, total:count, total:for, total:result"},
        {1, "for", "", "oooooooooo",
         "total:count, total:add, total:for, total:count, total:add, total:for, "
         "total:count, total:add, total:for, total:result"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena  x    = *a;
        Str    wasm = all[i].opt ? Str{vr_wayso, countof(vr_wayso)} : Str{vr_ways, countof(vr_ways)};
        DbRig *r    = vrcall(dbrig(&x, wasm), {vr_waysource, countof(vr_waysource)},
                             "/prospero/tests/plugins/ways.c", "ways");
        Str    is   = concat(&x, all[i].opt ? Str("wayso:") : Str("ways:"), all[i].script);
        if (expect(t, is, vrgo(r, all[i].at) ? "1" : "0", "1")) {
            expect(t, is, vrsteps(r, all[i].breaks, all[i].script), all[i].want);
        }
        plugfree(r->p);
    }
}

// How often a breakpoint on a line stops the guest, as the line says that it
// comes there: without a dash in optimized code, and with a plus at -O2.
static void testvarvisits(Test *t, Arena *a)
{
    static struct { Str name; Str wasm; i32 level; } all[] = {
        {"visits",   {vr_visits,   countof(vr_visits)},   0},
        {"visitsog", {vr_visitsog, countof(vr_visitsog)}, 1},
        {"visitso",  {vr_visitso,  countof(vr_visitso)},  2},
    };
    for (iz i = 0; i < countof(all); i++) {
        i32 line = 1;
        for (Str rest = {vr_visitsource, countof(vr_visitsource)}; rest.len; line++) {
            Cut c     = cut(rest, '\n');
            iz  at    = find(c.head, "//@");
            Str tag   = at<0 ? Str{} : trim(cuthead(c.head, at+3));
            b32 plain = startswith(tag, "-");
            b32 fast  = tag.len && tag[tag.len-1]=='+';
            Int want  = parseint(cuthead(takehead(tag, tag.len-fast), plain));
            rest = c.tail;
            if (!want.ok || (plain && all[i].level) || (!fast && all[i].level>1)) {
                continue;
            }
            Arena    x = *a;
            DbRig   *r = dbrig(&x, all[i].wasm);
            DbgBreak b = {};
            i32      n = 0;
            b.id     = 1;
            b.source = "/prospero/tests/plugins/visits.c";
            b.line   = line;
            b.text   = dbgtext(c.head);
            dbgkeep(r->os, &r->d, push(&x, Slice<DbgBreak>{}, b), r->x);
            dbload(r);
            dbtool(r, "visits");
            for (dbrun(r); plugheld(r->p) && n<100; n++) {
                dbgo(r, GO_ON);
                dbrun(r);
            }
            expect(t, concat(&x, concat(&x, all[i].name, ":"), istr(&x, line)), istr(&x, n),
                   istr(&x, want.val));
            plugfree(r->p);
        }
    }
}

// Variables that begin as zeros and are then filled in: that constant isn't
// their value, but a union's is, and that of a struct without an array.
static void testvarzeroed(Test *t, Arena *a)
{
    static struct { Str mark; i32 nth; Str path; Str want; } all[] = {
        {"squares", 3, "all",  "all: int[8] <optimized away>\n"},
        {"pair",    1, "both", "both: int[2] <optimized away>\n"},
        {"two",     1, "t",    "t: Two <optimized away>\n"},
        {"one",     1, "o",    "+ o: One = {i=0}\n"},
        {"word",    1, "w",    "+ w: Word = {i=1069547520, f=1.5}\n"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena  x = *a;
        DbRig *r = vrcall(dbrig(&x, {vr_zeroedo, countof(vr_zeroedo)}),
                          {vr_zeroedsource, countof(vr_zeroedsource)},
                          "/prospero/tests/plugins/zeroed.c", "zeroed");
        Str    is = concat(&x, "zeroedo.", all[i].path);
        if (expect(t, is, vrgo(r, all[i].mark, all[i].nth) ? "1" : "0", "1")) {
            expect(t, is, vrlist(r, 0, "", all[i].path), all[i].want);
        }
        plugfree(r->p);
    }
}

static void test_dwarfvars(Test *t)
{
    static struct {
        Str name;
        Str wasm;
        i32 opt;
    } mods[] = {
        {"vars",     {vr_vars,    countof(vr_vars)},    0},
        {"vars64",   {vr_vars64,  countof(vr_vars64)},  0},
        {"varso",    {vr_varso,   countof(vr_varso)},   1},
        {"varso64",  {vr_varso64, countof(vr_varso64)}, 1},
    };
    for (iz i = 0; i < countof(mods); i++) {
        Arena a = t->perm;
        testvarlists(t, &a, mods[i].name, mods[i].wasm, mods[i].opt);
        a = t->perm;
        testvarpaths(t, &a, mods[i].name, mods[i].wasm);
        a = t->perm;
        testvarmore(t, &a, mods[i].wasm);
        a = t->perm;
        testvarinlined(t, &a, mods[i].name, mods[i].wasm, mods[i].opt);
        if (!mods[i].opt) {
            a = t->perm;
            testvarspent(t, &a, mods[i].name, mods[i].wasm);
        }
    }
    Arena a = t->perm;
    testvarlocals(t, &a);
    a = t->perm;
    testvarinlines(t, &a, "inlines",  {vr_inlines,  countof(vr_inlines)},  0);
    testvarinlines(t, &a, "inlineso", {vr_inlineso, countof(vr_inlineso)}, 1);
    testvarreturns(t, &a);
    testvarways(t, &a);
    testvarvisits(t, &a);
    testvarzeroed(t, &a);
    testvarclasses(t, &a, "classes", {vr_classes, countof(vr_classes)});
    a = t->perm;
    static struct {
        Str name;
        Str wasm;
        Str tool;
        Str mark;
        Str open;
        Str want;
    } globals[] = {
        {"vars",    {vr_vars,    countof(vr_vars)},    "vars",    "structs", "nodes nodes[0]",
            "total: volatile int = 116\n"
            "- nodes: Node[2] = {{next=0x*, value=10, name=\"ten\"}, {next=0x0, value=20, name=\"twenty\"}}\n"
            "  - [0]: Node = {next=0x*, value=10, name=\"ten\"}\n"
            "    + next: Node * = 0x* {next=0x0, value=20, name=\"twenty\"}\n"
            "    value: i32 = 10\n"
            "    + name: Str = \"ten\"\n"
            "  + [1]: Node = {next=0x0, value=20, name=\"twenty\"}\n"
            "hidden: int = 42\n"
            "astray: Node *volatile = 0x* (outside of memory)\n"},
        {"varso64", {vr_varso64, countof(vr_varso64)}, "vars",    "structs", "",
            "total: volatile int = 116\n"
            "+ nodes: Node[2] = {{next=0x*, value=10, name=\"ten\"}, {next=0x0, value=20, name=\"twenty\"}}\n"
            "hidden: int = 42\n"
            "astray: Node *volatile = 0x* (outside of memory)\n"},
        {"classes", {vr_classes, countof(vr_classes)}, "classes", "one",     "",
            "state (::state): volatile int = 1\n"
            "one::state: volatile int = 111\n"
            "one::deep::level: volatile int = 5\n"
            "one::Limits::most: int = 333\n"
            "two::state: volatile int = 222\n"
            "two::Limits::most: int = 444\n"},
        {"classes", {vr_classes, countof(vr_classes)}, "classes", "two",     "",
            "state (::state): volatile int = 1\n"
            "one::state: volatile int = 111\n"
            "one::deep::level: volatile int = 5\n"
            "one::Limits::most: int = 333\n"
            "two::state: volatile int = 222\n"
            "two::Limits::most: int = 444\n"},
        {"classes", {vr_classes, countof(vr_classes)}, "classes", "members", "",
            "state: volatile int = 1\n"
            "one::state: volatile int = 111\n"
            "one::deep::level: volatile int = 5\n"
            "one::Limits::most: int = 333\n"
            "two::state: volatile int = 222\n"
            "two::Limits::most: int = 444\n"},
    };
    for (iz i = 0; i < countof(globals); i++) {
        a = t->perm;
        testvarglobals(t, &a, globals[i].name, globals[i].wasm, globals[i].tool, globals[i].mark,
                       globals[i].open, globals[i].want);
    }
    a = t->perm;
    a = t->perm;
    testvarclasses(t, &a, "classes64", {vr_classes64, countof(vr_classes64)});
    a = t->perm;
    testvarfloats(t, &a);
    a = t->perm;
    testvarodd(t, &a);
    a = t->perm;
    testvarhostile(t, &a);
}
