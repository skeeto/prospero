// Foundation tests: growable arenas, numbers, strings

static Str fstr(Arena *a, f64 v, i32 decimals)
{
    Buf b(a, 32);
    printfloat(&b, v, decimals);
    return finish(&b);
}

static Str parseshow(Arena *a, Str s)
{
    Float f = parsefloat(s);
    return f.ok ? fstr(a, f.val, 9) : Str("fail");
}

static Str intshow(Arena *a, Str s)
{
    Int r = parseint(s);
    return r.ok ? istr(a, r.val) : Str("fail");
}

// A list whose next element comes from a call that counts it. Without
// -fno-tree-ter (CMakeLists.txt) GCC, optimizing, reads the index after the
// call: a struct of two i32 is returned in registers on most targets.
struct Pair  { i32 x, y; };
struct Pairs { i32 n; Pair *v; };

__attribute__((noinline)) static Pair countpair(Pairs *p)
{
    p->n++;
    return {7, 7};
}

__attribute__((noinline)) static void pushpair(Pairs *p)
{
    i32 i = p->n;
    p->v[i] = countpair(p);
}

static void test_base(Test *t)
{
    Arena a = t->perm;

    // An index read before a call is what it was then
    {
        i32 volatile n    = 1;  // not known when compiled
        Pair         v[4] = {};
        Pairs        p    = {n, v};
        pushpair(&p);
        expect(t, "call.index", istr(&a, v[1].x), "7");
        expect(t, "call.next", istr(&a, v[2].x), "0");
        expect(t, "call.count", istr(&a, p.n), "2");
    }

    // A region-backed arena commits in grains as it grows, doubling from
    // 64 KiB to 1 MiB, and a scratch copy's growth is visible to the arena
    // it was copied from.
    {
        Os     *os = newos(&a, 1<<12);
        iz      mb = (iz)1<<20;
        iz      kb = (iz)1<<10;
        Region *r  = os_reserve(os, 8*mb);
        Arena   g  = newarena(r);
        expect(t, "arena.empty", istr(&a, g.end - g.beg), "0");
        alloc<u8>(&g, 100);
        expect(t, "arena.grain", istr(&a, r->committed), istr(&a, 64*kb));
        allocbytes(&g, 64*kb);
        expect(t, "arena.double", istr(&a, r->committed), istr(&a, 128*kb));
        allocbytes(&g, 200*kb);
        expect(t, "arena.again", istr(&a, r->committed), istr(&a, 512*kb));
        {
            Arena tmp = g;
            allocbytes(&tmp, 2*mb);
            expect(t, "arena.scratch", istr(&a, r->committed), istr(&a, 3*mb));
        }
        allocbytes(&g, mb);
        expect(t, "arena.parent", istr(&a, g.end - r->base), istr(&a, 3*mb));
        allocbytes(&g, 2*mb);
        expect(t, "arena.mib", istr(&a, r->committed), istr(&a, 4*mb));
        expect(t, "arena.fits", istr(&a, fits(&g, 2*mb)), "1");
        expect(t, "arena.nofit", istr(&a, fits(&g, 6*mb)), "0");
        Arena fixed = {g.beg, g.beg+10};
        expect(t, "arena.fixed", istr(&a, fits(&fixed, 11)), "0");

        // A request ending exactly at the reservation's limit is refused
        // by arenagrow, so fits must refuse it too.
        allocbytes(&g, r->cap - (g.beg - r->base) - 100);
        expect(t, "arena.exact", istr(&a, fits(&g, 100)), "0");
        expect(t, "arena.nearly", istr(&a, fits(&g, 99)), "1");
        allocbytes(&g, 99);
        os_release(os, r);
    }

    // Decommit: only explicit, only past the arena's beg (and keep),
    // only when worth DECOMMIT_MIN, the arena's end following; growth
    // commits again from the cut (#124)
    {
        Os     *os  = newos(&a, 1<<12);
        iz      mb  = (iz)1<<20;
        Region *r   = os_reserve(os, 64*mb);
        Arena   g   = newarena(r);
        i64     was = g_decommits;
        u8     *p   = allocbytes(&g, 40*mb);
        iz      cut = 10*mb + 5;
        p[cut-1] = 0x5a;
        g.beg = r->base + cut;
        arenadecommit(&g, 8*mb);
        expect(t, "decommit.keep", istr(&a, r->committed), istr(&a, 18*mb + 5));
        expect(t, "decommit.end", istr(&a, g.end - r->base), istr(&a, 18*mb + 5));
        arenadecommit(&g, 0);
        expect(t, "decommit.cut", istr(&a, r->committed), istr(&a, cut));
        expect(t, "decommit.kept", istr(&a, p[cut-1]), "90");
        expect(t, "decommit.calls", istr(&a, g_decommits-was), "2");
        allocbytes(&g, 2*mb);
        expect(t, "decommit.small", istr(&a, r->committed), istr(&a, 13*mb));
        arenadecommit(&g, 0);
        expect(t, "decommit.notworth", istr(&a, r->committed), istr(&a, 13*mb));
        allocbytes(&g, 20*mb);
        expect(t, "decommit.regrow", istr(&a, r->committed), istr(&a, 33*mb));
        regiondecommit(r, 0);
        expect(t, "decommit.region", istr(&a, r->committed), "0");
        expect(t, "decommit.calls2", istr(&a, g_decommits-was), "3");
        os_release(os, r);
    }

    struct { Str in, want; } ints[] = {
        {"0", "0"},
        {"-0", "0"},
        {"123", "123"},
        {"-123", "-123"},
        {"9223372036854775807", "9223372036854775807"},
        {"9223372036854775808", "fail"},
        {"-9223372036854775808", "-9223372036854775808"},
        {"-9223372036854775809", "fail"},
        {"99999999999999999999", "fail"},
        {"", "fail"},
        {"-", "fail"},
        {"+1", "fail"},
        {"1a", "fail"},
        {" 1", "fail"},
    };
    for (iz i = 0; i < countof(ints); i++) {
        expect(t, ints[i].in, intshow(&a, ints[i].in), ints[i].want);
    }

    struct { Str in, want; } floats[] = {
        {"0", "0"},
        {"-0", "0"},
        {"1.5", "1.5"},
        {"0.95", "0.95"},
        {"-12.25", "-12.25"},
        {"1e3", "1000"},
        {"1E-2", "0.01"},
        {"123.456e2", "12345.6"},
        {"2.5e+1", "25"},
        {"0.30000000000000004", "0.3"},
        {"0.000000001", "0.000000001"},
        {"1e400", "inf"},
        {"-1e400", "-inf"},
        {"1e-400", "0"},
        {"12345678901234567890", "1.23456789e19"},
        {"0.00000000000000000000000000001", "0"},
        {"", "fail"},
        {"-", "fail"},
        {"01", "fail"},
        {"1.", "fail"},
        {".5", "fail"},
        {"1e", "fail"},
        {"1e+", "fail"},
        {"+1", "fail"},
        {"1x", "fail"},
        {"0x10", "fail"},
        {" 1", "fail"},
        {"Infinity", "fail"},
        {"NaN", "fail"},
    };
    for (iz i = 0; i < countof(floats); i++) {
        expect(t, floats[i].in, parseshow(&a, floats[i].in), floats[i].want);
    }

    struct { f64 v; i32 decimals; Str want; } prints[] = {
        {0.1, 3, "0.1"},
        {2.0/3, 4, "0.6667"},
        {1234.5, 0, "1235"},
        {-1.25, 2, "-1.25"},
        {1e-7, 6, "0"},
        {0.000001, 6, "0.000001"},
        {100, 2, "100"},
        {1e18, 0, "1e18"},
        {9.99999e20, 2, "1e21"},
        {-0.0, 2, "0"},
        {__builtin_inf(), 2, "inf"},
        {-__builtin_inf(), 2, "-inf"},
        {__builtin_nan(""), 2, "nan"},
    };
    for (iz i = 0; i < countof(prints); i++) {
        Str got = fstr(&a, prints[i].v, prints[i].decimals);
        expect(t, prints[i].want, got, prints[i].want);
    }

    expect(t, "equalfold", istr(&a, equalfold("Content-Type", "content-TYPE")), "1");
    expect(t, "equalfold.diff", istr(&a, equalfold("ab", "ac")), "0");
    expect(t, "equalfold.len", istr(&a, equalfold("ab", "a")), "0");
    {
        Buf pb(&a, 64);
        printpad(&pb, 7, 3);
        putbyte(&pb, ' ');
        printpad(&pb, -7, 3);
        expect(t, "printpad", finish(&pb), "007 -07");
    }
    expect(t, "join", join(&a, "a/b", "c"), "a/b/c");
    expect(t, "join.empty", join(&a, "", "c"), "c");
    expect(t, "join.dot", join(&a, ".", "c"), "c");

    i32 points[] = {0, 0x41, 0x7f, 0x80, 0x7ff, 0x800, 0xfffd, 0xffff,
                    0x10000, 0x1f600, 0x10ffff};
    for (iz i = 0; i < countof(points); i++) {
        u8  buf[4];
        Str s   = {buf, utf8encode(buf, points[i])};
        iz  off = 0;
        i32 c   = utf8decode(s, &off);
        expect(t, "utf8.roundtrip", istr(&a, c), istr(&a, points[i]));
        expect(t, "utf8.length", istr(&a, off), istr(&a, s.len));
    }

    // What utf8decode makes of F5..F7 leads, encoded again: replaced
    {
        Str s   = "\xf7\xbf\xbf\xbf";
        iz  off = 0;
        u8  buf[4];
        Str e   = {buf, utf8encode(buf, utf8decode(s, &off))};
        expect(t, "utf8.beyond", e, "\xef\xbf\xbd");
    }
}
