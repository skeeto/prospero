// Math tests: KaTeX's tables looked up, TeX parsed and refused, scenes
// laid out (to KaTeX's numbers, checked by hand against its source), and
// every scene's numbers sane.

static f32 mathtestadvance(void *, i32, i32)
{
    return .5f;
}

static MathScene mathtestscene(Arena *a, Str tex, b32 display)
{
    MathMeasure m = {mathtestadvance, 0};
    MathTree    t = mathparse(a, tex, display);
    Arena scratch = carve(a, MATH_LAYOUTROOM);
    return mathlayout(a, t, &m, scratch);
}

static void test_mathlookup(Test *t)
{
    Arena a = t->perm;
    Buf   b(&a, 256);

    MathSym const *s = mathsym(0, "\\alpha");
    print(&b, !s ? Str("-") : s->ams ? Str("AMS") : Str("Main"));
    putbyte(&b, ' ');
    printhex(&b, s ? (u64)s->cp : 0, 4);
    s = mathsym(0, "≤");
    print(&b, s && s->group==MG_REL ? Str(" rel") : Str(" -"));
    s = mathsym(1, "\\ae");
    print(&b, s ? Str(" ae") : Str(" -"));
    print(&b, mathsym(0, "\\nosuch") ? Str(" found") : Str(" none"));

    MathMetric const *m = mathmetric(MF_SIZE2, 0x2211);
    print(&b, " ");
    print(&b, m && m->height>1.04f && m->height<1.06f && m->depth>.54f && m->depth<.56f ? Str("size2") : Str("-"));
    print(&b, mathmetric(MF_MAIN, 0x10ffff) ? Str(" found") : Str(" none"));

    MathMacro const *mc = mathmacro("\\neq");
    print(&b, " ");
    print(&b, mc && startswith(mc->body, "\\html@mathml{\\mathrel{\\not=}}") ? Str("neq") : Str("-"));
    MathScript const *sc = mathscript(0x208c);  // ₌
    print(&b, sc && sc->sub && sc->base=='=' ? Str(" sub=") : Str(" -"));
    expect(t, "math lookups", {b.data, b.len},
           "Main 03b1 rel ae none size2 none neq sub=");
}

static void test_mathparse(Test *t)
{
    static Str const ok[] = {
        "x^2", "x_i^2", "\\frac{a}{b}", "\\dfrac12 \\tfrac12 \\cfrac{1}{2}",
        "\\sum_{n=0}^\\infty \\frac{f^{(n)}(a)}{n!}(x-a)^n",
        "\\begin{pmatrix}1&2\\\\3&4\\end{pmatrix}",
        "\\neq \\notin \\iff \\implies \\dots + \\cdots", "f''(x)",
        "∑ₙ₌₀^∞ f⁽ⁿ⁾(a)", "\\text{if $y$ then } x>0", "\\color{red} x",
        "\\textcolor{#f80}{x}", "\\kern3mu \\hspace{1em} \\quad \\, \\! \\;",
        "\\boxed{x}", "\\begin{aligned} a&=b\\\\ &=c\\end{aligned}",
        "\\begin{array}{c|l} a & b\\\\ \\hline c&d \\end{array}",
        "\\operatorname*{arg\\,max}_x f", "\\lim\\limits_{x\\to0}",
        "\\sqrt[3]{x}", "\\overbrace{a+b}^{n} \\underbrace{a}_{m}",
        "\\xrightarrow[below]{above}", "\\mathbb{R} \\R \\pmod{p}",
        "x \\over y", "\\binom nk", "\\hat x \\vec v \\widehat{abc}",
        "\\Bigl( x \\Bigr)", "\\left( a \\middle| b \\right.",
        "\\colon \\coloneqq \\TeX", "\\begin{cases} 1 & x\\\\ 0 & y\\end{cases}",
        "\\not= \\not\\in", "\\substack{a\\\\b}", "\\bra{x}\\ket{y}",
        "\\mathchoice{a}{b}{c}{d}", "\\cancel{x} \\bcancel{xy} \\xcancel{z}",
        "\\rule{1em}{2pt}", "\\raisebox{1ex}{a}", "\\smash[b]{y} \\mathllap{a}",
        "\\overset{def}{=} \\underset{n}{\\max} \\stackrel{?}{=}",
        "\\varinjlim", "α≤β", "é 中", "\\label{x} \\nonumber y",
    };
    Str failed = {};
    for (iz i = 0; i < countof(ok); i++) {
        Arena a = t->perm;
        MathTree r = mathparse(&a, ok[i], 1);
        if (r.why.len && !failed.data) failed = ok[i];
    }
    expect(t, "math formulas parse", failed, {});
}

static void test_mathreasons(Test *t)
{
    Arena perm  = t->perm;
    Arena *a    = &perm;
    Str   big   = {};
    Str   deep  = {};
    Str   cells = {};
    Str   ragged = {};
    {
        Buf b(a, 9000);
        for (i32 i = 0; i < 4100; i++) print(&b, "x+");
        big = {b.data, b.len};
        Buf d(a, 200);
        for (i32 i = 0; i < 70; i++) putbyte(&d, '{');
        for (i32 i = 0; i < 70; i++) putbyte(&d, '}');
        deep = {d.data, d.len};
        Buf r(a, 3000);
        print(&r, "\\begin{aligned}");
        for (i32 i = 0; i < 40; i++) print(&r, "a&");
        for (i32 i = 0; i < 40; i++) print(&r, "\\\\b");
        print(&r, "\\end{aligned}");
        ragged = {r.data, r.len};
        Buf c(a, 3000);
        print(&c, "\\begin{matrix}");
        for (i32 i = 0; i < 1100; i++) print(&c, "a&");
        print(&c, "\\end{matrix}");
        cells = {c.data, c.len};
    }
    struct { Str tex; b32 display; Str want; } cases[] = {
        {"\\foo", 1, "unknown command \\foo"},
        {"\\left( x", 1, "missing \\right"},
        {"\\frac{a", 1, "missing }"},
        {"a}", 1, "unexpected }"},
        {"x_1_2", 1, "double subscript"},
        {"x^1^2", 1, "double superscript"},
        {"x^", 1, "missing script after ^ or _"},
        {"\\begin{tikzcd}a\\end{tikzcd}", 1, "\\begin{tikzcd} isn't supported"},
        {"\\newcommand\\a{x}", 1, "\\newcommand isn't supported"},
        {"\\def\\a{x}", 1, "\\def isn't supported"},
        {"\\href{u}{x}", 1, "\\href isn't supported"},
        {"a & b", 1, "& outside an array"},
        {"\\end{matrix}", 1, "\\end without \\begin"},
        {"x\\right)", 1, "\\right without \\left"},
        {"\\tag{1} x", 0, "\\tag works only in display math"},
        {"\\tag{1}\\tag{2} x", 1, "more than one \\tag"},
        {"\\begin{align}a\\end{align}", 0, "\\begin{align} works only in display math"},
        {"\\text{if } x>0 $y$", 1, "unexpected $"},
        {big, 1, "too long (8,200 bytes, past 8 KiB)"},
        {deep, 1, "too deeply nested"},
        {cells, 1, "too many cells"},
        {ragged, 1, "too many cells"},  // 41 rows of 41: a grid of 1,681
        // Input quoted in a reason, clean: invalid UTF-8 and controls
        {"\\\xdc", 1, "unknown command \\\xef\xbf\xbd"},
        {"x\x1b", 1, "unexpected \xef\xbf\xbd"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena    s = perm;
        MathTree r = mathparse(&s, cases[i].tex, cases[i].display);
        expect(t, takehead(cases[i].tex, cases[i].tex.len<40 ? cases[i].tex.len : 40),
               r.why, cases[i].want);
    }
}

// Scenes as mathscenestr prints them: the box, segments, items
static void test_mathscene(Test *t)
{
    struct { b32 display; Str tex; Str want; } cases[] = {
        {1, R"(x_i^2)",
         "box 0.972 0.864 0.247\n"
         "seg 0-3 0 0.972\n"
         "G Math-Italic U+0078 0 0\n"
         "G Main-Regular U+0032 0.572 -0.413 @0.7\n"
         "G Math-Italic U+0069 0.572 0.247 @0.7"
        },
        {1, R"(\frac ab)",
         "box 0.769 1.108 0.686\n"
         "seg 0-3 0 0.769\n"
         "G Math-Italic U+0061 0.12 -0.677\n"
         "G Math-Italic U+0062 0.17 0.686\n"
         "R 0.12 -0.27 0.529 0.04"
        },
        {1, R"(\sqrt[3]{x})",
         "box 1.405 0.849 0.191\n"
         "seg 0-4 0 1.405\n"
         "G Main-Regular U+0033 0.278 -0.395 @0.5\n"
         "G Math-Italic U+0078 0.833 0\n"
         "G Main-Regular U+221a 0 -0.009\n"
         "R 0.813 -0.809 0.592 0.04"
        },
        {1, R"(\sum_{n=0}^\infty)",
         "box 1.444 1.651 1.267\n"
         "seg 0-5 0 1.444\n"
         "G Size2-Regular U+2211 0 0\n"
         "G Main-Regular U+221e 0.372 -1.25 @0.7\n"
         "G Math-Italic U+006e 0.065 1.167 @0.7\n"
         "G Main-Regular U+003d 0.485 1.167 @0.7\n"
         "G Main-Regular U+0030 1.03 1.167 @0.7"
        },
        {1, R"(\left(\frac ab\right))",
         "box 1.963 1.15 0.686\n"
         "seg 0-5 0 1.963\n"
         "G Math-Italic U+0061 0.717 -0.677\n"
         "G Math-Italic U+0062 0.767 0.686\n"
         "R 0.717 -0.27 0.529 0.04\n"
         "G Size2-Regular U+0028 0 0\n"
         "G Size2-Regular U+0029 1.366 0"
        },
        {1, R"(\hat f)",
         "box 0.597 0.958 0.194\n"
         "seg 0-2 0 0.597\n"
         "G Math-Italic U+0066 0 0\n"
         "G Main-Regular U+005e 0.215 -0.263"
        },
        {1, R"(\not=)",
         "box 0.778 0.694 0.194\n"
         "seg 0-2 0 0.778\n"
         "G Main-Regular U+e020 0 0\n"
         "G Main-Regular U+003d 0 0"
        },
        {0, R"(\frac ab)",
         "box 0.61 0.695 0.345\n"
         "seg 0-3 0 0.61\n"
         "G Math-Italic U+0061 0.12 -0.394 @0.7\n"
         "G Math-Italic U+0062 0.155 0.345 @0.7\n"
         "R 0.12 -0.27 0.37 0.04"
        },
        {0, R"(\sum_{n=0}^\infty)",
         "box 2.42 0.804 0.3\n"
         "seg 0-5 0 2.42\n"
         "G Size1-Regular U+2211 0 0\n"
         "G Main-Regular U+221e 1.056 -0.503 @0.7\n"
         "G Math-Italic U+006e 1.056 0.3 @0.7\n"
         "G Main-Regular U+003d 1.476 0.3 @0.7\n"
         "G Main-Regular U+0030 2.02 0.3 @0.7"
        },
        {0, R"(a+-b)",
         "box 2.958 0.694 0.083\n"
         "seg 0-2 0 1.529 gap 0.222\n"
         "seg 2-4 1.751 1.207\n"
         "G Math-Italic U+0061 0 0\n"
         "G Main-Regular U+002b 0.751 0\n"
         "G Main-Regular U+2212 1.751 0\n"
         "G Math-Italic U+0062 2.529 0"
        },
        {0, R"(f'')",
         "box 1.032 0.752 0.194\n"
         "seg 0-3 0 1.032\n"
         "G Math-Italic U+0066 0 0\n"
         "G Main-Regular U+2032 0.597 -0.363 @0.7\n"
         "G Main-Regular U+2032 0.79 -0.363 @0.7"
        },
        {0, R"(α≤β)",
         "box 2.595 0.694 0.194\n"
         "seg 0-2 0 1.699 gap 0.278\n"
         "seg 2-3 1.977 0.618\n"
         "G Math-Italic U+03b1 0 0\n"
         "G Main-Regular U+2264 0.921 0\n"
         "G Math-Italic U+03b2 1.977 0"
        },
        {0, R"(\text{if } x>0)",
         "box 3.238 0.694 0.039\n"
         "seg 0-4 0 2.46 gap 0.278\n"
         "seg 4-5 2.738 0.5\n"
         "G Main-Regular U+0069 0 0\n"
         "G Main-Regular U+0066 0.278 0\n"
         "G Math-Italic U+0078 0.833 0\n"
         "G Main-Regular U+003e 1.683 0\n"
         "G Main-Regular U+0030 2.738 0"
        },
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        MathScene s = mathtestscene(&a, cases[i].tex, cases[i].display);
        expect(t, cases[i].tex, mathscenestr(&a, s), cases[i].want);
    }
}

// Scenes the same as another's, laid out the same way TeX would
static void test_mathsame(Test *t)
{
    struct { Str name; b32 display; Str tex, same; } cases[] = {
        // \tfrac and \dfrac set their style whatever is around them
        {"math.tfracsup", 1, R"(x^{\tfrac12})", R"(x^{\textstyle\frac12})"},
        {"math.dfracsup", 1, R"(x^{\dfrac12})", R"(x^{\displaystyle\frac12})"},
        {"math.tbinomd",  1, R"(\tbinom nk)",   R"({\textstyle\binom nk})"},
        // Old-style \rm's list isn't one character
        {"math.rmlist",   1, R"({\rm km}^2)",   R"(\mathrm{km}^2)"},
        // A control space, before a newline or a tab too
        {"math.ctlnl",    0, "a\\\nb",         R"(a\ b)"},
        {"math.ctltab",   0, "a\\\t  b",       R"(a\ b)"},
        // A macro's control word doesn't take an argument's letters
        {"math.braletter", 0, R"(\Bra{x})",     R"(\left\langle x\right|)"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   got  = mathscenestr(&a, mathtestscene(&a, cases[i].tex, cases[i].display));
        Str   want = mathscenestr(&a, mathtestscene(&a, cases[i].same, cases[i].display));
        expect(t, cases[i].name, got, want);
    }

    // Negative space alone takes no room
    {
        Arena     b  = t->perm;
        MathScene sc = mathtestscene(&b, R"(\!)", 0);
        expect(t, "math.negspace", istr(&b, sc.w>=0 && sc.segs[0].w>=0), "1");
        sc = mathtestscene(&b, R"(x{\!}\!\!\!)", 1);
        expect(t, "math.negspaced", istr(&b, sc.w>=0 && sc.segs[0].w>=0), "1");
    }

    // A \middle in a \phantom keeps its room and isn't drawn
    Arena a = t->perm;
    Str   s = mathscenestr(&a, mathtestscene(&a, R"(\left(\phantom{\middle|}\right))", 1));
    expect(t, "math.phantommiddle", istr(&a, find(s, "U+2223") >= 0), "0");
}

// Every scene's numbers are finite, its boxes not negative, its items
// within their arrays, and its segments in order
static void test_mathsane(Test *t)
{
    static Str const corpus[] = {
        "\\left(\\frac{\\frac{\\frac ab}{c}}{d}\\right)",
        "\\left\\{\\begin{matrix}1\\\\2\\\\3\\\\4\\\\5\\\\6\\end{matrix}\\right.",
        "\\sqrt{\\frac{\\frac{\\frac ab}{c}}{\\frac{d}{e}}}",
        "\\int_a^b f(x)\\,dx \\iint \\oint", "\\big\\| \\Bigg\\langle \\bigg\\uparrow",
        "\\overrightarrow{AB} \\overleftarrow{x} \\overleftrightarrow{abc}",
        "\\underrightarrow{lim} \\overline{x} \\underline{y}",
        "\\xrightarrow{} \\xleftarrow[a]{} \\xRightarrow{xyz} \\xmapsto{a}",
        "\\widetilde{abcdefghijklmnop} \\widehat{x}",
        "\\overbrace{a+b+c+d+e+f+g+h+i+j}^{\\text{ten}}",
        "\\begin{array}{||c|c||} \\hline\\hline a & b \\\\[2em] c & d \\\\ \\hline \\end{array}",
        "\\begin{gathered} a \\\\ bb \\end{gathered} \\begin{smallmatrix} a&b\\\\c&d\\end{smallmatrix}",
        "\\begin{dcases} a & b \\\\ c & d \\end{dcases} \\begin{rcases} a \\end{rcases}",
        "\\phantom{x} \\hphantom{y} \\vphantom{\\frac ab} \\mathclap{xyz}",
        "\\mathbin{x} \\mathrel{y} \\mathop{z}\\limits^1 \\mathinner{w} \\mathpunct{,}",
        "\\displaystyle\\sum \\textstyle\\sum \\scriptstyle\\sum \\scriptscriptstyle\\sum",
        "\\Huge x \\tiny y \\boldsymbol{\\alpha} \\bm{x} \\mathbf{x}",
        "\\rule[-1em]{0pt}{3em} \\raisebox{-2ex}{y} \\smash{\\frac ab}",
        "a\\\\b\\\\ \\tag{7}", "\\char\"41 \\char65", "",
        "\\color{red}*******", "x \\color{blue} a+b=c+d=e \\displaystyle f+g",
        "\\mathchoice{a+b+c+d}{e}{f}{g} + \\phantom{a+b+c+d+e} + h",
    };
    for (iz i = 0; i < countof(corpus); i++) {
        for (b32 display = 0; display < 2; display++) {
            Arena a = t->perm;
            MathScene s = mathtestscene(&a, corpus[i], display);
            Str bad = {};
            f32 sum = s.w + s.h + s.d + s.tagw + s.tagh + s.tagd;
            if (s.why.len && !(display==0 && corpus[i]==Str("a\\\\b\\\\ \\tag{7}"))) {
                bad = s.why;
            } else if (sum != sum || sum-sum != 0) {
                bad = "not finite";
            } else if (s.w<0 || s.h+s.d<0) {
                bad = "negative box";
            }
            for (iz j = 0; j < s.len && !bad.len; j++) {
                MathItem *it = s.items + j;
                f32 v = it->x + it->y + it->w + it->h + it->size;
                if (v != v || v-v != 0) bad = "item not finite";
                if (it->size <= 0) bad = "item without size";
            }
            iz last = 0;
            for (iz j = 0; j < s.nsegs && !bad.len; j++) {
                MathSeg *g = s.segs + j;
                if (g->beg<last || g->end<g->beg || g->end>s.len) bad = "segments out of order";
                last = g->end;
            }
            iz end = s.tagend>s.tagbeg ? s.tagbeg : s.len;
            if (!bad.len && s.nsegs && last!=end) bad = "segments don't tile the items";
            expect(t, corpus[i], bad, {});
        }
    }
}
