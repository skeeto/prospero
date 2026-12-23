// Variables by WebAssembly's own names (wasmvars.cpp), of a plugin that
// has no more debug info than a source map: tests/plugins/moon/vars.mbt,
// in MoonBit, whose lines are known here by their comments.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 wm_moon[] = {
    #embed "../../tests/plugins/moon.wasm"
};
static u8 wm_map[] = {
    #embed "../../tests/plugins/moon.wasm.map"
};
static u8 wm_source[] = {
    #embed "../../tests/plugins/moon/vars.mbt"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

static DbRig *wmrig(Arena *a, Str tool)
{
    DbRig *r = dbrig(a, {wm_moon, countof(wm_moon)});
    os_write(r->os, r->x, "/p/moon.wasm.map", {wm_map, countof(wm_map)});
    return vrcall(r, {wm_source, countof(wm_source)}, "/prospero/tests/plugins/moon/vars.mbt",
                  tool);
}

static void testwasmlists(Test *t, Arena *a)
{
    static struct {
        Str tool;
        Str mark;
        i32 nth;
        iz  frame;
        Str open;
        Str stack;
        Str want;
    } all[] = {
        {"values", "begin", 1, 0, "",
            "tool:begin",
            "n: i32 = 90\n"
            "+ other locals ($):  = 42\n"
        },
        {"values", "sum", 1, 0, "xs f",
            "sum:sum < tool",
            "- xs: Array = {1, 2, 3}\n"
            "  [0]: i32 = 1\n"
            "  [1]: i32 = 2\n"
            "  [2]: i32 = 3\n"
            "- f: closure = {tool::add, {1}, -42}\n"
            "  0: function = tool::add\n"
            "  + 1: MutLocal = {1}\n"
            "  2: i32 = -42\n"
            "total: i32 = 0\n"
            "i: i32 = 0\n"
            "x: i32 = 1\n"
            "y: i32 = -41\n"
            "last: i32 = 0\n"
            "+ other locals ($):  = 2\n"
        },
        {"values", "sum", 2, 0, "$",
            "sum:sum < tool",
            "+ xs: Array = {1, 2, 3}\n"
            "+ f: closure = {tool::add, {2}, -42}\n"
            "total: i32 = -41\n"
            "i: i32 = 1\n"
            "x: i32 = 2\n"
            "y: i32 = -40\n"
            "last: i32 = 0\n"
            "- other locals ($):  = 2\n"
            "  *bind: i32 = 3\n"
            "  + *bind: array_i32 = {1, 2, 3}\n"
        },
        {"values", "summed", 1, 0, "",
            "sum:summed < tool",
            "+ xs: Array = {1, 2, 3}\n"
            "+ f: closure = {tool::add, {3}, -42}\n"
            "total: i32 = -117\n"
            "i: i32 = 3\n"
            "x: i32 = 3\n"
            "y: i32 = -39\n"
            "last: i32 = -234\n"
            "+ other locals ($):  = 2\n"
        },
        {"values", "summed", 1, 1, "point person person.2 person.3 list list.1 fixed names tuple circle",
            "sum:summed < tool",
            "n: i32 = 90\n"
            "+ call: bytes = \"{\\\"sid\\\":\\\"s1\\\",\\\"call\\\":\\\"c1\\\",\\\"name\\\":\\\"values\\\",\\\"args\\\":\\\"{}\\\",\\\"input\\\":{},\\\"cwd\\\":\\\"/w\\\",\\\"attended\\\":true}\"\n"
            "neg: i32 = -42\n"
            "unsigned: i32 = -294967296\n"
            "big: i64 = 9007199254740993\n"
            "double: f64 = 2.5\n"
            "float: f32 = 0.1\n"
            "yes: i32 = 1\n"
            "char: i32 = 233\n"
            "+ text: string = \"héllo 🎲\"\n"
            "+ bytes: bytes = \"bytes\"\n"
            "+ array: Array = {1, 2, 3}\n"
            "- names: Array = {\"a\", \"b\"}\n"
            "  + [0]: string = \"a\"\n"
            "  + [1]: string = \"b\"\n"
            "+ doubles: Array = {0.5, 1.5}\n"
            "- fixed: FixedArray = {7, 8, 9}\n"
            "  [0]: i16 = 7\n"
            "  [1]: i16 = 8\n"
            "  [2]: i16 = 9\n"
            "- point: Point = {1, 2}\n"
            "  0: i32 = 1\n"
            "  1: i32 = 2\n"
            "+ size: Size = {3, 4}\n"
            "- circle: Shape::Square or Shape::Circle = {0, 5}\n"
            "  0: i32 = 0\n"
            "  1: i32 = 5\n"
            "+ rect: Shape::Rect = Rect(1, 2)\n"
            "+ named: Result::Err or Shape::Named = {3, \"shape\"}\n"
            "+ empty: enum = {4}\n"
            "+ somepoint: Point = {1, 2}\n"
            "nopoint: Point = null\n"
            "+ bad: Result::Err or Shape::Named = {0, \"bad\"}\n"
            "- tuple: tuple = {1, \"two\", 3.5}\n"
            "  0: i32 = 1\n"
            "  + 1: string = \"two\"\n"
            "  2: f64 = 3.5\n"
            "- list: Node = {1, {2, null}}\n"
            "  0: i32 = 1\n"
            "  - 1: Node = {2, null}\n"
            "    0: i32 = 2\n"
            "    1: Node = null\n"
            "- person: Person = {\"Ann\", 30, {\"x\", \"y\"}, {1, \"here\"}}\n"
            "  + 0: string = \"Ann\"\n"
            "  1: i32 = 30\n"
            "  - 2: Array = {\"x\", \"y\"}\n"
            "    + [0]: string = \"x\"\n"
            "    + [1]: string = \"y\"\n"
            "  - 3: tuple = {1, \"here\"}\n"
            "    0: i32 = 1\n"
            "    + 1: string = \"here\"\n"
            "count: i32 = 3\n"
            "+ add: closure = {tool::add, {3}, -42}\n"
            "+ other locals ($):  = 14\n"
        },
        {"values", "area", 1, 0, "shape $",
            "area:area < tool",
            "- shape: Shape::Square or Shape::Circle = {0, 5}\n"
            "  0: i32 = 0\n"
            "  1: i32 = 5\n"
            "r (r#2): i32 = 75\n"
            "s (s#2): string <it isn't set yet>\n"
            "w: i32 = 0\n"
            "h: i32 = 0\n"
            "s: i32 = 0\n"
            "r: i32 = 5\n"
            "tag: i32 = 0\n"
            "- other locals ($):  = 9\n"
            "  + *Circle: Shape::Circle = Circle(5)\n"
            "  *r: i32 = 5\n"
            "  *Square: Shape::Square <it isn't set yet>\n"
            "  *s: i32 = 0\n"
            "  *Rect: Shape::Rect <it isn't set yet>\n"
            "  *w: i32 = 0\n"
            "  *h: i32 = 0\n"
            "  *Named: Shape::Named <it isn't set yet>\n"
            "  *s: string <it isn't set yet>\n"
        },
        {"values", "area", 4, 0, "",
            "area:area < tool",
            "+ shape: Result::Err or Shape::Named = {3, \"shape\"}\n"
            "r (r#2): i32 = 5\n"
            "+ s (s#2): string = \"shape\"\n"
            "w: i32 = 0\n"
            "h: i32 = 0\n"
            "s: i32 = 0\n"
            "r: i32 = 0\n"
            "tag: i32 = 3\n"
            "+ other locals ($):  = 9\n"
        },
        {"values", "describe", 1, 0, "p view text",
            "describe:describe < tool",
            "- p: Person = {\"Ann\", 30, {\"x\", \"y\"}, {1, \"here\"}}\n"
            "  + 0: string = \"Ann\"\n"
            "  1: i32 = 30\n"
            "  + 2: Array = {\"x\", \"y\"}\n"
            "  + 3: tuple = {1, \"here\"}\n"
            "- view: ArrayView = {2, 3}\n"
            "  [0]: i32 = 2\n"
            "  [1]: i32 = 3\n"
            "- text: StringView = \"éll\"\n"
            "  [0]: i16 = 233 'é'\n"
            "  [1]: i16 = 108 'l'\n"
            "  [2]: i16 = 108 'l'\n"
            "+ out: StringBuilder = \"Ann 2 3\"\n"
            "_: i32 = 2\n"
            "x: i32 = 3\n"
            "+ tag: string = \"x\"\n"
            "+ other locals ($):  = 2\n"
        },
        {"values", "values", 1, 0, "",
            "tool:values",
            "n: i32 = 90\n"
            "+ call: bytes = \"{\\\"sid\\\":\\\"s1\\\",\\\"call\\\":\\\"c1\\\",\\\"name\\\":\\\"values\\\",\\\"args\\\":\\\"{}\\\",\\\"input\\\":{},\\\"cwd\\\":\\\"/w\\\",\\\"attended\\\":true}\"\n"
            "neg: i32 = -42\n"
            "unsigned: i32 = -294967296\n"
            "big: i64 = 9007199254740993\n"
            "double: f64 = 2.5\n"
            "float: f32 = 0.1\n"
            "yes: i32 = 1\n"
            "char: i32 = 233\n"
            "+ text: string = \"héllo 🎲\"\n"
            "+ bytes: bytes = \"bytes\"\n"
            "+ array: Array = {1, 2, 3}\n"
            "+ names: Array = {\"a\", \"b\"}\n"
            "+ doubles: Array = {0.5, 1.5}\n"
            "+ fixed: FixedArray = {7, 8, 9}\n"
            "+ point: Point = {1, 2}\n"
            "+ size: Size = {3, 4}\n"
            "+ circle: Shape::Square or Shape::Circle = {0, 5}\n"
            "+ rect: Shape::Rect = Rect(1, 2)\n"
            "+ named: Result::Err or Shape::Named = {3, \"shape\"}\n"
            "+ empty: enum = {4}\n"
            "+ somepoint: Point = {1, 2}\n"
            "nopoint: Point = null\n"
            "+ bad: Result::Err or Shape::Named = {0, \"bad\"}\n"
            "+ tuple: tuple = {1, \"two\", 3.5}\n"
            "+ list: Node = {1, {2, null}}\n"
            "+ person: Person = {\"Ann\", 30, {\"x\", \"y\"}, {1, \"here\"}}\n"
            "count: i32 = 3\n"
            "+ add: closure = {tool::add, {3}, -42}\n"
            "total: i32 = -351\n"
            "areas: i32 = 123\n"
            "+ out: string = \"Ann 2 3éllx\"\n"
            "+ all: string = \"-351 123 Ann 2 3éllx 4000000000 9007199254740993 2.5 0.1 é héllo 🎲\"\n"
            "+ more: string = \"5 2 2 3 true\"\n"
            "+ rest: string = \"3 7 30 false true false\"\n"
            "+ encoded: bytes = \"-351 123 Ann 2 3éllx 4000000000 9007199254740993 2.5 0.1 é héllo 🎲 5 2 2 3 true 3 7 30 false true false 1 1 false\"\n"
            "tag: i32 = 0\n"
            "+ other locals ($):  = 6\n"
        },
        {"crash", "crash", 2, 0, "",
            "tool:crash",
            "n: i32 = 89\n"
            "+ call: bytes = \"{\\\"sid\\\":\\\"s1\\\",\\\"call\\\":\\\"c1\\\",\\\"name\\\":\\\"crash\\\",\\\"args\\\":\\\"{}\\\",\\\"input\\\":{},\\\"cwd\\\":\\\"/w\\\",\\\"attended\\\":true}\"\n"
            "neg: i32 = -42\n"
            "unsigned: i32 = -294967296\n"
            "big: i64 = 9007199254740993\n"
            "double: f64 = 2.5\n"
            "float: f32 = 0.1\n"
            "yes: i32 = 1\n"
            "char: i32 = 233\n"
            "+ text: string = \"héllo 🎲\"\n"
            "+ bytes: bytes = \"bytes\"\n"
            "+ array: Array = {1, 2, 3}\n"
            "+ names: Array = {\"a\", \"b\"}\n"
            "+ doubles: Array = {0.5, 1.5}\n"
            "+ fixed: FixedArray = {7, 8, 9}\n"
            "+ point: Point = {1, 2}\n"
            "+ size: Size = {3, 4}\n"
            "+ circle: Shape::Square or Shape::Circle = {0, 5}\n"
            "+ rect: Shape::Rect = Rect(1, 2)\n"
            "+ named: Result::Err or Shape::Named = {3, \"shape\"}\n"
            "+ empty: enum = {4}\n"
            "+ somepoint: Point = {1, 2}\n"
            "nopoint: Point = null\n"
            "+ bad: Result::Err or Shape::Named = {0, \"bad\"}\n"
            "+ tuple: tuple = {1, \"two\", 3.5}\n"
            "+ list: Node = {1, {2, null}}\n"
            "+ person: Person = {\"Ann\", 30, {\"x\", \"y\"}, {1, \"here\"}}\n"
            "count: i32 = 3\n"
            "+ add: closure = {tool::add, {3}, -42}\n"
            "total: i32 = -351\n"
            "areas: i32 = 123\n"
            "+ out: string = \"Ann 2 3éllx\"\n"
            "+ all: string = \"-351 123 Ann 2 3éllx 4000000000 9007199254740993 2.5 0.1 é héllo 🎲\"\n"
            "+ more: string = \"5 2 2 3 true\"\n"
            "+ rest: string = \"3 7 30 false true false\"\n"
            "+ encoded: bytes = \"-351 123 Ann 2 3éllx 4000000000 9007199254740993 2.5 0.1 é héllo 🎲 5 2 2 3 true 3 7 30 false true false 1 1 false\"\n"
            "tag: i32 = 0\n"
            "+ other locals ($):  = 6\n"
        },
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena  x  = *a;
        DbRig *r  = wmrig(&x, all[i].tool);
        Str    is = concat(&x, concat(&x, "wasm.", all[i].mark), ".");
        is = concat(&x, is, istr(&x, all[i].frame));
        if (expect(t, concat(&x, is, ".stops"), vrgo(r, all[i].mark, all[i].nth) ? "1" : "0", "1")) {
            expect(t, concat(&x, is, ".stack"), vrstack(r), all[i].stack);
            expect(t, is, vrlist(r, all[i].frame, all[i].open), all[i].want);
        }
        plugfree(r->p);
    }
}

// What a path is to: the rows of a watch of it.
static void testwasmpaths(Test *t, Arena *a)
{
    static struct {
        Str mark;
        i32 nth;
        iz  frame;
        Str path;
        Str want;
    } all[] = {
        {"summed", 1, 1, "n",                   "i32 = 90"},
        {"summed", 1, 1, "$0",                  "i32 = 90"},
        {"summed", 1, 1, "$9999",               "<there is no such local>"},
        {"summed", 1, 1, "text",                "string = \"héllo 🎲\""},
        {"summed", 1, 1, "text[1]",             "i16 = 233 'é'"},
        {"summed", 1, 1, "text[6]",             "i16 = 55356"},          // half of a pair
        {"summed", 1, 1, "text[8]",             "<it is past the end>"},
        {"summed", 1, 1, "bytes[0]",            "i8 = 98"},
        {"summed", 1, 1, "array[2]",            "i32 = 3"},
        {"summed", 1, 1, "array[3]",            "<it is past the end>"},  // of 3, whatever
        {"summed", 1, 1, "array[person.3.0]",   "i32 = 2"},
        {"summed", 1, 1, "array[count]",        "<it is past the end>"},
        {"summed", 1, 1, "array[big]",          "<it is past the end>"},
        {"summed", 1, 1, "array[double]",       "<its index isn't a number>"},
        {"summed", 1, 1, "array[text]",         "<its index isn't a number>"},
        {"summed", 1, 1, "array[none]",         "<there is no none here>"},
        {"summed", 1, 1, "array[1z]",           "<its index isn't a number>"},
        {"summed", 1, 1, "array[1",             "<it lacks a ]>"},
        {"summed", 1, 1, "array.0",             "array_i32 = {1, 2, 3}"},  // as Wasm has it
        {"summed", 1, 1, "array.1",             "i32 = 3"},
        {"summed", 1, 1, "names[1]",            "string = \"b\""},
        {"summed", 1, 1, "person",              "Person = {\"Ann\", 30, {\"x\", \"y\"}, {1, \"here\"}}"},
        {"summed", 1, 1, " person . 2 [ 1 ] ",  "string = \"y\""},
        {"summed", 1, 1, "person->3.1",         "string = \"here\""},
        {"summed", 1, 1, "person.4",            "<it has no 4>"},
        {"summed", 1, 1, "person.name",         "<it has no name>"},
        {"summed", 1, 1, "person[0]",           "<it has no elements>"},
        {"summed", 1, 1, "list.1.0",            "i32 = 2"},
        {"summed", 1, 1, "list.1.1",            "Node = null"},
        {"summed", 1, 1, "list.1.1.0",          "<it is null>"},
        {"summed", 1, 1, "neg.0",               "<it has no members>"},
        {"summed", 1, 1, "neg[0]",              "<it has no elements>"},
        {"summed", 1, 1, "neg 1",               "<there is more after it than it can have>"},
        {"summed", 1, 1, "out",                 "<it isn't set yet>"},
        {"summed", 1, 1, "out[0]",              "<it isn't set yet>"},
        {"summed", 1, 1, "primes",              "array_i32 = {2, 3, 5, 7}"},  // a global
        {"summed", 1, 1, "primes[1]",           "i32 = 3"},
        {"summed", 1, 1, "_M0FP28prospero4moon6primes[3]", "i32 = 7"},
        {"summed", 1, 1, "nothing",             "<there is no nothing here>"},
        {"summed", 1, 1, "nothing.0[1]",        "<there is no nothing here>"},
        {"summed", 1, 1, "",                    "<it isn't a variable>"},
        {"summed", 1, 1, "12",                  "<it isn't a variable>"},
        {"summed", 1, 1, "*list",               "<it isn't a variable>"},
        {"area",   4, 0, "s",                   "i32 = 0"},
        {"area",   4, 0, "s#2",                 "string = \"shape\""},
        {"area",   4, 0, "s#3",                 "<there is no s here>"},
        {"area",   1, 0, "s#2",                 "<it isn't set yet>"},
        {"area",   1, 0, "$7.1",                "i32 = 5"},
    };
    for (iz i = 0; i < countof(all);) {
        Arena  x    = *a;
        iz     beg  = i;
        DbRig *r    = wmrig(&x, "values");
        b32    ok   = vrgo(r, all[i].mark, all[i].nth);
        expect(t, concat(&x, "wasm.paths.", all[i].mark), ok ? "1" : "0", "1");
        for (; i<countof(all) && all[i].mark==all[beg].mark && all[i].nth==all[beg].nth; i++) {
            Arena y    = x;
            Str   path = all[i].path.len ? all[i].path : Str(" ");
            r->a = &y;
            Str got = ok ? trim(vrlist(r, all[i].frame, {}, path)) : Str{};
            expect(t, concat(&y, "wasm.path ", all[i].path),
                   cuthead(got, find(got, all[i].want)<0 ? 0 : find(got, all[i].want)), all[i].want);
        }
        plugfree(r->p);
    }
}

// A module's globals: the program's own, by their names.
static void testwasmglobals(Test *t, Arena *a)
{
    DbRig *r = wmrig(a, "values");
    if (expect(t, "wasm.globals.stops", vrgo(r, "summed") ? "1" : "0", "1")) {
        expect(t, "wasm.globals", vrlist(r, 1, "primes", {}, 1),
               "- primes: FixedArray or array_i32 = {2, 3, 5, 7}\n"
               "  [0]: i32 = 2\n"
               "  [1]: i32 = 3\n"
               "  [2]: i32 = 5\n"
               "  [3]: i32 = 7\n");
    }
    plugfree(r->p);
}

// MoonBit's names as its programs have them, and others as they are.
static void testwasmnames(Test *t, Arena *a)
{
    static struct {
        Str name;
        Str want;
    } all[] = {
        {"_M0L5countS967",                  "count"},
        {"_M0Lm3sumS5",                     "sum"},
        {"_M0L9blit__lenS127",              "blit_len"},
        {"_M0L7_2abindS848",                "*bind"},
        {"_M0L1_S3",                        "_"},
        {"_M0TPC16string10StringView",      "StringView"},
        {"_M0TP24test4vars6Person",         "Person"},
        {"_M0TPB5ArrayGsE",                 "Array"},
        {"_M0TAk",                          "FixedArray"},
        {"_M0TNj",                          "FixedArray"},
        {"_M0TUisdE",                       "tuple"},
        {"_M0TWiEj",                        "function"},
        {"_M0CTWiEj",                       "function"},
        {"_M0R33_24test_2fvars_2etool_2eadd_7c851", "closure"},
        {"_M0DTPC16option6OptionGlE4Some",  "Option::Some"},
        {"_M0DTPC16option6OptionGRPC16random6SourceE4Some", "Option::Some"},
        {"_M0DTPC15error5Error48moonbitlang_2fcore_2fbuiltin_2eFailure_2eFailure", "Error::Failure"},
        {"_M0FP27wellons4dice4tool",        "tool"},
        {"_M0FP017____moonbit__init",       "__moonbit_init"},
        {"_M0FPC13env4randN6constrS814",    "rand::constr"},
        {"_M0FPC28encoding4utf814encode_2einner", "encode.inner"},
        {"_M0MPC15bytes5Bytes11from__array", "Bytes::from_array"},
        {"_M0IPB13StringBuilderPB6Logger13write__string", "StringBuilder::write_string"},
        {"moonbit.string",                  "string"},
        {"main",                            "main"},
        {"",                                ""},
        {"_M0",                             "_M0"},
        {"_M0L",                            "_M0L"},
        {"_M0L9abc",                        "_M0L9abc"},      // shorter than it says
        {"_M0L0S1",                         "_M0L0S1"},
        {"_M0L99999999999999999999x",       "_M0L99999999999999999999x"},
        {"_M0TP24test4va",                  "_M0TP24test4va"},
        {"_M0TPC",                          "_M0TPC"},
        {"_M0TPCB3abc",                     "_M0TPCB3abc"},
        {"_M0DTPB",                         "_M0DTPB"},
        {"_M0DTPB3abc",                     "abc"},
        {"_M0XPB3abc",                      "_M0XPB3abc"},
        {"_M0L3a_2",                        "a_2"},           // a hex digit short
    };
    for (iz i = 0; i < countof(all); i++) {
        expect(t, concat(a, "wasm.name ", all[i].name), mbtname(a, all[i].name), all[i].want);
    }
}

// As testvarspent.
static void testwasmspent(Test *t, Arena *a)
{
    DbRig *r = wmrig(a, "values");
    if (!expect(t, "wasm.spent.stops", vrgo(r, "sum") ? "1" : "0", "1")) {
        return;
    }
    Slice<PlugFrame> f    = plugframes(r->p, a);
    Slice<DwOpen>    open = vropen(a, "xs f f.1 $");
    Arena            all  = carve(a, 1<<20);
    Arena            x    = carve(a, 4<<20);
    Arena            y    = carve(a, 2<<20);
    WasmView         v    = plugwasm(r->p, &x, y, &f[0]);
    Slice<DwRow>     want = wasmlistvars(&v, &all, x, open);
    i64              used = WASM_LOOK - v.work;
    i32              bad  = 0;
    i32              cut  = 0;
    for (i64 work = 0; work < used+2; work += 1 + used/400) {
        Arena    rows = *a;
        Arena    part = carve(&rows, 1<<20);
        WasmView w    = v;
        w.work = work;
        Slice<DwRow> got = wasmlistvars(&w, &part, x, open);
        for (iz i = 0; i < got.len; i++) {
            DwRow *g = &got[i];
            b32    is = i<want.len && !g->more && g->name==want[i].name;
            bad += !g->more && !(g->why==dwspent) && !(is && g->value==want[i].value);
            cut += g->why==dwspent || g->more;
        }
        w.work = work/8;
        got  = wasmlistpath(&w, &part, x, "xs[1]", {});
        bad += got.len!=1 || !(got[0].why==dwspent || got[0].value=="2");
    }
    expect(t, "wasm.spent", bad ? Str("wrong") : cut ? Str("right") : Str("none cut"),
           "right");
    plugfree(r->p);
}

static void test_wasmvars(Test *t)
{
    Arena a = t->perm;
    testwasmlists(t, &a);
    a = t->perm;
    testwasmpaths(t, &a);
    a = t->perm;
    testwasmglobals(t, &a);
    a = t->perm;
    testwasmnames(t, &a);
    a = t->perm;
    testwasmspent(t, &a);
}
