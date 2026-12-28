// Chart tests: values (numbers, dates, colors), d3's number and time
// formats, specs parsed and refused, and data loaded from each format.

static Str const charttypeletters[] = {"-", "Q", "T", "O", "N"};

static void chartshowlit(Buf *b, ChartLit l)
{
    if (l.str.data) {
        print(b, l.str);
    } else if (l.num == l.num) {
        printjsonnum(b, l.num);
    } else if (l.time == l.time) {
        printiso(b, (i64)l.time);
    } else {
        print(b, "null");
    }
}

static void chartshowrgb(Buf *b, u32 rgb)
{
    putbyte(b, '#');
    printhex(b, rgb & 255, 2);
    printhex(b, rgb>>8 & 255, 2);
    printhex(b, rgb>>16 & 255, 2);
}

// A spec as text: one line per layer, a channel per word,
// "chan=field:type/aggregate/binN/unit", then its title in quotes.
static Str chartshow(Arena *a, ChartSpec *s)
{
    static Str const aggs[] = {
        "", "count", "sum", "mean", "median", "min", "max", "distinct",
    };
    Buf b(a, 256);
    for (i32 i = 0; i < s->nlayers; i++) {
        ChartLayer *l = s->layers + i;
        if (i) putbyte(&b, '\n');
        print(&b, chartmarks[l->mark.type]);
        for (i32 c = 0; c < CC_N; c++) {
            ChartDef *d = l->enc + c;
            if (!d->kind) {
                continue;
            }
            putbyte(&b, ' ');
            print(&b, chartchans[c]);
            putbyte(&b, '=');
            switch (d->kind) {
            case CD_FIELD:
                print(&b, d->field<0 ? Str("*") : s->fields[d->field].name);
                break;
            case CD_DATUM:
                print(&b, "datum ");
                chartshowlit(&b, d->lit);
                break;
            case CD_VALUE:
                print(&b, "value ");
                if (d->hasrgb) {
                    chartshowrgb(&b, d->rgb);
                } else {
                    chartshowlit(&b, d->lit);
                }
                break;
            }
            putbyte(&b, ':');
            print(&b, charttypeletters[d->type]);
            if (d->aggregate) {
                putbyte(&b, '/');
                print(&b, aggs[d->aggregate]);
            }
            if (d->bin) {
                print(&b, "/bin");
                print(&b, (i64)d->bin);
            }
            if (d->timeunit) {
                putbyte(&b, '/');
                print(&b, chartunits[d->timeunit]);
            }
            if (d->title.data) {
                print(&b, " \"");
                print(&b, d->title);
                putbyte(&b, '"');
            }
        }
        print(&b, l->values ? Str(" inline") : Str(" file"));
    }
    return finish(&b);
}

// A table as text: each column "name:type[v,v,...]", values as text,
// numbers, ISO times, or null.
static Str chartshowtable(Arena *a, ChartSpec *s, ChartTable *t)
{
    Buf b(a, 256);
    print(&b, (i64)t->nrows);
    print(&b, " rows");
    for (i32 k = 0; k < t->ncols; k++) {
        ChartCol *c = t->cols + k;
        putbyte(&b, ' ');
        print(&b, s->fields[k].name);
        if (!c->found) {
            print(&b, ":absent");
            continue;
        }
        putbyte(&b, ':');
        print(&b, charttypeletters[c->type]);
        putbyte(&b, '[');
        for (iz r = 0; r < t->nrows; r++) {
            if (r) putbyte(&b, ',');
            f64 v = chartcellnum(c, r);
            Str s = chartcellstr(c, r);
            if (s.data) {
                print(&b, s);
            } else if (v != v) {
                print(&b, "null");
            } else if (c->type == CT_TEMPORAL) {
                printiso(&b, (i64)v);
            } else {
                printjsonnum(&b, v);
            }
        }
        putbyte(&b, ']');
    }
    return finish(&b);
}

static Str chartparsed(Arena *a, Str src, i32 lang = 1)
{
    Arena      scratch = carve(a, 1<<20);
    Str        why     = {};
    ChartSpec *s       = chartparse(a, scratch, src, lang, &why);
    return s ? chartshow(a, s) : why;
}

static Str chartwhyof(Arena *a, Str src, i32 lang = 1)
{
    Arena      scratch = carve(a, 1<<20);
    Str        why     = {};
    ChartSpec *s       = chartparse(a, scratch, src, lang, &why);
    return s ? Str("(drawn)") : why;
}

static Str chartdatestr(Arena *a, Str s)
{
    ChartDate d = isodate(s);
    if (!d.ok) {
        return "invalid";
    }
    Buf b(a, 40);
    printiso(&b, d.ms);
    i64 ms = d.ms - chartfloordiv(d.ms, 1000)*1000;
    if (ms) {
        putbyte(&b, '.');
        printpad(&b, ms, 3);
    }
    putbyte(&b, ' ');
    print(&b, (i64)d.prec);
    return finish(&b);
}

static Str chartnumstr(Arena *a, Str s)
{
    Float f = chartnum(s);
    if (!f.ok) {
        return "invalid";
    }
    Buf b(a, 32);
    printjsonnum(&b, f.val);
    return finish(&b);
}

static Str chartrgbstr(Arena *a, Str s)
{
    ChartRgb c = chartrgb(s);
    if (!c.ok) {
        return "invalid";
    }
    Buf b(a, 16);
    chartshowrgb(&b, c.rgb);
    printhex(&b, c.rgb>>24, 2);
    return finish(&b);
}

static void test_chartvalues(Test *t)
{
    Arena a = t->perm;

    expect(t, "chartlang vega-lite", istr(&a, chartlang("vega-lite")), "1");
    expect(t, "chartlang case", istr(&a, chartlang("  VegaLite {.x}")), "1");
    expect(t, "chartlang vega", istr(&a, chartlang("vega")), "2");
    expect(t, "chartlang json", istr(&a, chartlang("json")), "0");
    expect(t, "chartlang empty", istr(&a, chartlang("")), "0");
    expect(t, "chartlang prefix", istr(&a, chartlang("vega-lite5")), "0");
    expect(t, "chartlang mermaid", istr(&a, chartlang("Mermaid {theme: dark}")), "3");
    expect(t, "chartlang mmd", istr(&a, chartlang("mmd")), "0");

    struct { Str in, want; } nums[] = {
        {"1", "1"}, {"+1", "1"}, {".5", "0.5"}, {"-.5", "-0.5"},
        {"5.", "5"}, {" 42 ", "42"}, {"1e3", "1000"}, {"5.e3", "5000"},
        {"-1.25E-2", "-0.0125"}, {"", "invalid"}, {".", "invalid"},
        {"-", "invalid"}, {"+-5", "invalid"}, {"1,000", "invalid"},
        {"1e999", "invalid"}, {"NaN", "invalid"}, {"0x10", "invalid"},
        {"1e5.", "invalid"}, {".e3", "invalid"}, {"abc", "invalid"},
    };
    for (iz i = 0; i < countof(nums); i++) {
        Buf name(&a, 32);
        print(&name, "chartnum ");
        print(&name, nums[i].in);
        expect(t, finish(&name), chartnumstr(&a, nums[i].in), nums[i].want);
    }

    struct { Str in, want; } dates[] = {
        {"2020", "2020-01-01T00:00:00Z 1"},
        {"2020-03", "2020-03-01T00:00:00Z 2"},
        {"2020-03-15", "2020-03-15T00:00:00Z 3"},
        {"2020-03-15T10:20", "2020-03-15T10:20:00Z 4"},
        {"2020-03-15 10:20:30", "2020-03-15T10:20:30Z 4"},
        {"2020-03-15T10:20:30.5", "2020-03-15T10:20:30Z.500 4"},
        {"2020-03-15T10:20:30.123456Z", "2020-03-15T10:20:30Z.123 4"},
        {"2020-03-15T10:20:30+02:00", "2020-03-15T08:20:30Z 4"},
        {"2020-03-15T01:00-0530", "2020-03-15T06:30:00Z 4"},
        {"2020-03-15T23:00:00-05", "2020-03-16T04:00:00Z 4"},
        {"2020-03-15T24:00", "2020-03-16T00:00:00Z 4"},
        {"1969-12-31T23:59:59.999Z", "1969-12-31T23:59:59Z.999 4"},
        {"0001-01-01", "0001-01-01T00:00:00Z 3"},
        {"2020-02-29", "2020-02-29T00:00:00Z 3"},
        {"2019-02-29", "invalid"}, {"1900-02-29", "invalid"},
        {"2000-02-29", "2000-02-29T00:00:00Z 3"},
        {"2020-13-01", "invalid"}, {"2020-04-31", "invalid"},
        {"2020-01-01T25:00", "invalid"}, {"2020-01-01T24:01", "invalid"},
        {"2020-01-01T10", "invalid"}, {"2020-01-01T10:60", "invalid"},
        {"2020-01-01T10:00:60", "invalid"}, {"2020-01-01T10:00+24:00", "invalid"},
        {"2020-01T10:00", "invalid"}, {"20200101", "invalid"},
        {"2020/01/01", "invalid"}, {"Jan 5, 2020", "invalid"},
        {"12345", "invalid"}, {"", "invalid"}, {"2020-01-01Z", "invalid"},
    };
    for (iz i = 0; i < countof(dates); i++) {
        Buf name(&a, 48);
        print(&name, "isodate ");
        print(&name, dates[i].in);
        expect(t, finish(&name), chartdatestr(&a, dates[i].in), dates[i].want);
    }

    struct { Str in, want; } dts[] = {
        {R"({"year": 2020, "month": 3, "date": 15})", "2020-03-15T00:00:00Z"},
        {R"({"year": 2020, "month": "mar", "hours": 5})", "2020-03-01T05:00:00Z"},
        {R"({"month": "February", "date": 29})", "2012-02-29T00:00:00Z"},
        {R"({"year": 2021, "quarter": 3, "utc": true})", "2021-07-01T00:00:00Z"},
        {R"({"year": 2021, "month": 2, "date": 30})", "invalid"},
        {R"({"year": 2021, "month": 13})", "invalid"},
        {R"({"year": 2021, "month": "Smarch"})", "invalid"},
        {R"({"year": 2021, "week": 3})", "invalid"},
        {R"({"year": 2021.5})", "invalid"},
        {R"([2021])", "invalid"},
    };
    for (iz i = 0; i < countof(dts); i++) {
        Arena     s = a;
        ChartDate d = chartdatetime(jsonparse(&s, dts[i].in).root);
        Buf       b(&a, 32);
        if (d.ok) {
            printiso(&b, d.ms);
        } else {
            print(&b, "invalid");
        }
        Buf name(&a, 64);
        print(&name, "chartdatetime ");
        print(&name, dts[i].in);
        expect(t, finish(&name), finish(&b), dts[i].want);
    }

    struct { Str in, want; } rgbs[] = {
        {"#f00", "#ff0000ff"}, {"#ABCDEF", "#abcdefff"},
        {"#11223380", "#11223380"}, {"#1234", "#11223344"},
        {"steelblue", "#4682b4ff"}, {"SteelBlue", "#4682b4ff"},
        {" red ", "#ff0000ff"}, {"rebeccapurple", "#663399ff"},
        {"rgb(1, 2, 3)", "#010203ff"}, {"RGBA(255,0,0,0.5)", "#ff000080"},
        {"transparent", "#00000000"}, {"#12", "invalid"},
        {"#ggg", "invalid"}, {"rgb(256,0,0)", "invalid"},
        {"rgb(1,2)", "invalid"}, {"rgb(1,2,3", "invalid"},
        {"hsl(0,100%,50%)", "invalid"}, {"blurple", "invalid"},
        {"", "invalid"},
    };
    for (iz i = 0; i < countof(rgbs); i++) {
        Buf name(&a, 48);
        print(&name, "chartrgb ");
        print(&name, rgbs[i].in);
        expect(t, finish(&name), chartrgbstr(&a, rgbs[i].in), rgbs[i].want);
    }
    expect(t, "chartnamed count", istr(&a, countof(chartnamed)), "148");
    b32 sorted = 1;
    for (iz i = 1; i < countof(chartnamed); i++) {
        Str x = chartnamed[i-1].name;
        sorted &= compare(x, chartnamed[i].name) < 0;
    }
    expect(t, "chartnamed sorted", istr(&a, sorted), "1");

    // Time units
    i64 ms = isodate("2021-08-19T13:45:12.250").ms;  // a Thursday
    struct { i32 unit; Str want; } units[] = {
        {CU_NONE,               "2021-08-19T13:45:12Z"},
        {CU_YEAR,               "2021-01-01T00:00:00Z"},
        {CU_YEARMONTH,          "2021-08-01T00:00:00Z"},
        {CU_YEARMONTHDATE,      "2021-08-19T00:00:00Z"},
        {CU_YEARMONTHDATEHOURS, "2021-08-19T13:00:00Z"},
        {CU_MONTH,              "2012-08-01T00:00:00Z"},
        {CU_DATE,               "2012-01-19T00:00:00Z"},
        {CU_DAY,                "2012-01-05T00:00:00Z"},
        {CU_HOURS,              "2012-01-01T13:00:00Z"},
    };
    for (iz i = 0; i < countof(units); i++) {
        Buf b(&a, 32);
        printiso(&b, (i64)chartunit((f64)ms, units[i].unit));
        Buf name(&a, 32);
        print(&name, "chartunit ");
        print(&name, chartunits[units[i].unit]);
        expect(t, finish(&name), finish(&b), units[i].want);
    }
    {
        Buf b(&a, 32);
        printiso(&b, (i64)chartunit(-1, CU_DAY));  // 1969-12-31, a Wednesday
        expect(t, "chartunit day before 1970", finish(&b), "2012-01-04T00:00:00Z");
        f64 nan = chartunit(chartnan(), CU_YEAR);
        expect(t, "chartunit nan", istr(&a, nan != nan), "1");
        f64 far = chartunit(1e300, CU_YEAR);
        expect(t, "chartunit far", istr(&a, far != far), "1");
    }

    // Math
    expect(t, "chartfloor 2.5", istr(&a, (i64)chartfloor(2.5)), "2");
    expect(t, "chartfloor -2.5", istr(&a, (i64)chartfloor(-2.5)), "-3");
    expect(t, "chartfloor -3", istr(&a, (i64)chartfloor(-3)), "-3");
    expect(t, "chartexp10 1", istr(&a, chartexp10(1)), "0");
    expect(t, "chartexp10 999.9", istr(&a, chartexp10(999.9)), "2");
    expect(t, "chartexp10 1000", istr(&a, chartexp10(1000)), "3");
    expect(t, "chartexp10 0.001", istr(&a, chartexp10(0.001)), "-3");
    expect(t, "chartexp10 5e-324", istr(&a, chartexp10(5e-324)), "-324");
    expect(t, "chartexp10 1.7e308", istr(&a, chartexp10(1.7e308)), "308");
}

static Str chartfmt(Arena *a, Str spec, f64 v)
{
    ChartNumFmt f = chartnumfmt(spec);
    if (!f.ok) {
        return "bad";
    }
    Buf b(a, 64);
    chartfmtnum(&b, &f, v);
    return finish(&b);
}

static Str charttime(Arena *a, Str fmt, Str iso)
{
    Buf b(a, 64);
    chartfmttime(&b, fmt, (f64)isodate(iso).ms);
    return finish(&b);
}

static Str chartlabel(Arena *a, f64 v, f64 step, f64 mag)
{
    Buf b(a, 64);
    chartnumlabel(&b, v, step, mag);
    return finish(&b);
}

static void test_chartformats(Test *t)
{
    Arena a = t->perm;

    // Expected outputs are d3-format's (v3), but for its Unicode minus
    struct { Str spec; f64 v; Str want; } nums[] = {
        {",.2f", 1234.5, "1,234.50"},
        {".0f", 2.5, "3"},
        {"$,.2f", -1234.567, "-$1,234.57"},
        {".1%", 0.123, "12.3%"},
        {".0%", 0.5, "50%"},
        {"~s", 1500, "1.5k"},
        {".2s", 1500, "1.5k"},
        {"s", 1500, "1.50000k"},
        {".3s", 0.0012, "1.20m"},
        {"~s", 1e6, "1M"},
        {".2~s", 42e6, "42M"},
        {".1s", 15e6, "20M"},
        {"~s", 0.000001, "1\u00b5"},
        {".3~s", 0, "0"},
        {"s", 0, "0.00000"},
        {"d", 2.6, "3"},
        {",d", 1234567, "1,234,567"},
        {",d", -1234567.4, "-1,234,567"},
        {".2e", 12345, "1.23e+4"},
        {"~e", 1500, "1.5e+3"},
        {"e", 0, "0.000000e+0"},
        {".1e", 0.000123, "1.2e-4"},
        {".3g", 0.0001234, "0.000123"},
        {".3g", 1234, "1.23e+3"},
        {"g", 1.5, "1.50000"},
        {".2r", 1234, "1200"},
        {".3r", 0.0123456, "0.0123"},
        {"", 0.1+0.2, "0.3"},
        {"", 1234567, "1234567"},
        {"", 1e21, "1e+21"},
        {"", -0.0, "0"},
        {",", 1234567.891, "1,234,567.891"},
        {"+.1f", 5, "+5.0"},
        {"+.1f", -5, "-5.0"},
        {"(.1f", -5, "(5.0)"},
        {"(.1f", 5, "5.0"},
        {" .0f", 5, " 5"},
        {"08.2f", -3.14159, "-0003.14"},
        {"8.2f", 3.14159, "    3.14"},
        {"$08.2f", 3.14159, "$0003.14"},
        {"~f", 1.5, "1.5"},
        {".1f", -0.04, "0.0"},
        {".2f", 0.005, "0.01"},
        {".2f", 0.004, "0.00"},
        {".20f", 0.1, "0.10000000000000000000"},
        {",.0f", 1e20, "100,000,000,000,000,000,000"},
        {".2f", 1e21, "1e+21"},
        {",.2f", 999.999, "1,000.00"},
        {".1f", 9.96, "10.0"},
        {".1f", 0.96, "1.0"},
        {".3~f", 2, "2"},
        {"~%", 0.25, "25%"},
        {".2f", __builtin_inf(), "Infinity"},
        {".2f", -__builtin_inf(), "-Infinity"},
        {".2f", chartnan(), "NaN"},
        {"x", 1, "bad"},
        {".f", 1, "bad"},
        {"^10", 1, "bad"},
        {"#x", 1, "bad"},
        {".2fx", 1, "bad"},
        {",.2", 1234.5, "1.2e+3"},
        {",.6", 1234.5, "1,234.5"},
    };
    for (iz i = 0; i < countof(nums); i++) {
        Buf name(&a, 48);
        print(&name, "d3 format ");
        print(&name, nums[i].spec);
        putbyte(&name, ' ');
        printjsonnum(&name, nums[i].v==nums[i].v && chartfinite(nums[i].v) ? nums[i].v : 0);
        expect(t, finish(&name), chartfmt(&a, nums[i].spec, nums[i].v), nums[i].want);
    }

    struct { f64 v, step, mag; Str want; } labels[] = {
        {1500, 500, 2000, "1,500"},
        {2500000, 500000, 3e6, "2.5M"},
        {3000000, 500000, 3e6, "3.0M"},
        {500000, 500000, 3e6, "0.5M"},
        {3e9, 1e9, 3e9, "3G"},
        {-1500000, 500000, 2e6, "-1.5M"},
        {0.30000000000000004, 0.1, 1, "0.3"},
        {1e-17, 0.1, 1, "0.0"},
        {-1e-17, 0.1, 1, "0.0"},
        {0.5, 0.25, 1, "0.50"},
        {12, 2, 20, "12"},
        {0.002, 0.001, 0.01, "0.002"},
        {1234567.5, 0, 0, "1,234,567.5"},
        {0.1+0.2, 0, 0, "0.3"},
        {1e-7, 0, 0, "1e-7"},
        {42, 0, 0, "42"},
        {123456789012345678.0, 1e17, 2e17, "123P"},
        {5e-7, 5e-7, 2e-6, "5e-7"},
        {-1.5e-6, 5e-7, 2e-6, "-1.5e-6"},
        {0, 5e-7, 2e-6, "0"},
        {5.291772085e-11, 5e-20, 5.3e-11, "5.291772085e-11"},
        {5.29177209e-11, 5e-20, 5.3e-11, "5.29177209e-11"},
        {2.5e-25, 2.5e-25, 1e-24, "2.5e-25"},
        {0.0000005, 0.0000005, 1, "0.0000005"},
        {1.8e26, 2e25, 9e26, "180Y"},
        {5e26, 5e26, 2e27, "5e+26"},
        {-1.25e27, 2.5e26, 2e27, "-1.25e+27"},
        {0, 5e26, 2e27, "0"},
        {8e299, 2e299, 9e299, "8e+299"},
        {1.989e30, 0, 1e30, "1.989e+30"},
        {2.63e27, 0, 1e30, "2.63e+27"},  // with 16 figures 2.630000000000001
        {1e6, 0, 1e30, "1e+6"},
        {1000, 0, 1e30, "1,000"},
    };
    for (iz i = 0; i < countof(labels); i++) {
        Buf name(&a, 48);
        print(&name, "chartnumlabel ");
        printjsonnum(&name, labels[i].v);
        expect(t, finish(&name), chartlabel(&a, labels[i].v, labels[i].step, labels[i].mag),
               labels[i].want);
    }

    Str at = "2021-08-09T13:05:07.042";  // a Monday
    struct { Str fmt; Str want; } times[] = {
        {"%Y-%m-%d %H:%M:%S.%L", "2021-08-09 13:05:07.042"},
        {"%b %d, %Y", "Aug 09, 2021"},
        {"%B %e", "August  9"},
        {"%a %A", "Mon Monday"},
        {"%I:%M %p", "01:05 PM"},
        {"%-I%p", "1PM"},
        {"%y %j %q", "21 221 3"},
        {"%U %V %W %-V", "32 32 32 32"},
        {"%-m/%-d", "8/9"},
        {"%_m|%0e", " 8|09"},
        {"%u %w", "1 1"},
        {"%x", "8/9/2021"},
        {"%X", "1:05:07 PM"},
        {"%c", "8/9/2021, 1:05:07 PM"},
        {"%s %Q", "1628514307 1628514307042"},
        {"%f %Z %%", "042000 +0000 %"},
        {"%k %", "%k %"},
        {"plain", "plain"},
    };
    for (iz i = 0; i < countof(times); i++) {
        Buf name(&a, 48);
        print(&name, "chartfmttime ");
        print(&name, times[i].fmt);
        expect(t, finish(&name), charttime(&a, times[i].fmt, at), times[i].want);
    }
    expect(t, "chartfmttime midnight", charttime(&a, "%I %p", "2021-01-01"), "12 AM");
    expect(t, "chartfmttime sunday", charttime(&a, "%a %u %w", "2021-08-08"), "Sun 7 0");
    expect(t, "chartfmttime before 1970", charttime(&a, "%Y-%m-%d %a %L", "1969-12-31T23:59:59.5"),
           "1969-12-31 Wed 500");
    {
        Buf b(&a, 32);
        chartfmttime(&b, "%Y", chartnan());
        expect(t, "chartfmttime nan", finish(&b), "Invalid Date");
    }
    expect(t, "charttimebad ok", istr(&a, charttimebad("%Y-%m-%d %-H")), "-1");
    expect(t, "charttimebad k", istr(&a, charttimebad("%Y %k")), "3");
    expect(t, "charttimebad end", istr(&a, charttimebad("%Y %")), "3");
    expect(t, "charttuformat", charttuformat(CU_YEARMONTH), "%b %Y");
}

static void test_chartparse(Test *t)
{
    Arena a = t->perm;

    // The basics, with Vega-Lite's titles and default types
    expect(t, "bar", chartparsed(&a, R"({
        "$schema": "https://vega.github.io/schema/vega-lite/v5.json",
        "data": {"values": [{"a": "A", "b": 28}, {"a": "B", "b": 55}]},
        "mark": "bar",
        "encoding": {
            "x": {"field": "a", "type": "nominal"},
            "y": {"field": "b", "type": "quantitative", "aggregate": "sum"}
        }
    })"), R"(bar x=a:N "a" y=b:Q/sum "Sum of b" inline)");

    expect(t, "titles", chartparsed(&a, R"({
        "data": {"values": [{"date": "2020-01-01", "x": 1}]},
        "mark": {"type": "line", "point": true, "interpolate": "monotone"},
        "encoding": {
            "x": {"field": "date", "timeUnit": "yearmonth"},
            "y": {"aggregate": "count"},
            "color": {"field": "x", "bin": {"maxbins": 20}},
            "detail": {"field": "x", "aggregate": "average"},
            "text": {"field": "date", "timeUnit": "utcyearmonthdatehours"},
            "theta": {"field": "x", "aggregate": "distinct"}
        }
    })"), "line x=date:T/yearmonth \"date (year-month)\""
          " y=*:Q/count \"Count of Records\""
          " color=x:Q/bin20 \"x (binned)\""
          " theta=x:Q/distinct \"Distinct of x\""
          " text=date:T/yearmonthdatehours \"date (year-month-date-hours)\""
          " detail=x:Q/mean \"Average of x\" inline");

    expect(t, "defaults", chartparsed(&a, R"({
        "data": {"values": [{"a": 1}]},
        "mark": "point",
        "encoding": {
            "x": {"field": "a"}, "color": {"field": "a"},
            "xOffset": {"field": "a"}, "size": {"value": 30},
            "opacity": {"value": 0.5}, "y": {"datum": 5},
            "y2": {"datum": "2020-01-01"}
        }
    })"), R"(point x=a:- "a" y=datum 5:- y2=datum 2020-01-01:- color=a:N "a" xOffset=a:N "a" opacity=value 0.5:- size=value 30:- inline)");

    expect(t, "escaped field", chartparsed(&a, R"({
        "data": {"values": [{"a.b": 1, "c": {"d": 2}}]},
        "mark": "tick",
        "encoding": {"x": {"field": "a\\.b", "type": "quantitative"},
                     "y": {"field": "c.d", "type": "quantitative", "title": ["two", "lines"]},
                     "color": {"value": "steelblue"}}
    })"), "tick x=a\\.b:Q \"a.b\" y=c.d:Q \"two\nlines\" color=value #4682b4:- inline");

    // Every mark
    for (i32 m = 0; m < CM_N; m++) {
        Buf src(&a, 128);
        print(&src, R"({"data": {"values": [1]}, "mark": ")");
        print(&src, chartmarks[m]);
        print(&src, R"("})");
        Buf want(&a, 32);
        print(&want, chartmarks[m]);
        print(&want, " inline");
        expect(t, finish(&want), chartparsed(&a, finish(&src)), finish(&want));
    }

    // Layers: shared and own data, encodings, transforms, nesting
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s = chartparse(&a, scratch, R"({
            "title": {"text": "Sales", "subtitle": ["by", "region"], "anchor": "start"},
            "description": "A chart",
            "width": 300, "height": "container",
            "datasets": {"d1": [{"r": "east", "v": 3}, {"r": "west", "v": 4}]},
            "data": {"name": "d1"},
            "encoding": {"x": {"field": "r", "type": "nominal"}},
            "transform": [{"filter": {"field": "v", "gt": 1}}],
            "layer": [
                {"mark": {"type": "bar", "color": "#123"},
                 "encoding": {"y": {"field": "v", "type": "quantitative"}}},
                {"layer": [
                    {"mark": {"type": "text", "dy": -5, "align": "left", "baseline": "alphabetic"},
                     "encoding": {"y": {"field": "v", "type": "quantitative"},
                                  "text": {"field": "v", "type": "quantitative", "format": ".1f"}}}
                ]},
                {"data": {"values": [{"t": 3.5}]},
                 "mark": "rule",
                 "encoding": {"x": null, "y": {"field": "t", "type": "quantitative"}}}
            ],
            "config": {"axis": {"grid": false}},
            "params": [{"name": "p", "select": "interval"}]
        })", 1, &why);
        if (!s) {
            expect(t, "layers parse", why, "(drawn)");
        } else {
            expect(t, "layers", chartshow(&a, s),
                   "bar x=r:N \"r\" y=v:Q \"v\" inline\n"
                   "text x=r:N \"r\" y=v:Q \"v\" text=v:Q \"v\" inline\n"
                   "rule y=t:Q \"t\" inline");
            expect(t, "layers title", s->title, "Sales");
            expect(t, "layers subtitle", s->subtitle, "by\nregion");
            expect(t, "layers description", s->description, "A chart");
            expect(t, "layers width", istr(&a, (i64)s->width), "300");
            expect(t, "layers height", istr(&a, s->hcontainer), "1");
            expect(t, "layers shared table", istr(&a, s->layers[0].values==s->layers[1].values), "1");
            expect(t, "layers own table", istr(&a, s->layers[0].values!=s->layers[2].values), "1");
            expect(t, "layers transforms", istr(&a, s->layers[1].nxforms*10 + s->layers[2].nxforms), "10");
            expect(t, "layers mark color", istr(&a, s->layers[0].mark.rgb), istr(&a, 0xff332211));
            expect(t, "layers text props",
                   istr(&a, s->layers[1].mark.align*100 + s->layers[1].mark.baseline*10 +
                        (i64)-s->layers[1].mark.dy),
                   istr(&a, CA_LEFT*100 + CB_BOTTOM*10 + 5));
            expect(t, "layers format", s->layers[1].enc[CC_TEXT].format, ".1f");
            expect(t, "layers table", chartshowtable(&a, s, s->layers[0].values),
                   "2 rows r:N[east,west] v:Q[3,4] t:absent");
            expect(t, "layers own data", chartshowtable(&a, s, s->layers[2].values),
                   "1 rows r:absent v:absent t:Q[3.5]");
            ChartPred *q = s->layers[0].xforms[0].pred;
            expect(t, "layers filter", istr(&a, q->op*1000 + q->field*10 + (i64)q->lits[0].num),
                   istr(&a, CQ_GT*1000 + 1*10 + 1));
            expect(t, "layers url", istr(&a, !charturl(s).url.data), "1");
        }
    }

    // Field definitions in full
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s = chartparse(&a, scratch, R"({
            "data": {"url": "data/cars.json", "format": {"property": "rows", "parse": {"y": "date"}}},
            "mark": {"type": "area", "opacity": 2, "interpolate": "step-after", "tooltip": true},
            "encoding": {
                "x": {"field": "x", "type": "ordinal", "sort": "-y",
                      "axis": {"title": null, "grid": true, "format": "%Y", "labelAngle": 45}},
                "y": {"field": "y", "type": "quantitative", "stack": "normalize",
                      "scale": {"type": "log", "domain": [1, 100], "zero": false, "nice": 5, "padding": 3},
                      "axis": {"tickMinStep": 1, "format": ",.0f"}},
                "color": {"field": "c", "type": "nominal",
                          "sort": {"field": "y", "op": "mean", "order": "descending"},
                          "scale": {"domain": ["a", "b"], "range": ["red", "#00f"], "scheme": "x"},
                          "legend": {"orient": "top-left", "title": "Kind"}},
                "xOffset": {"field": "c", "sort": ["b", "a"]},
                "tooltip": [{"field": "secret"}]
            }
        })", 1, &why);
        if (!s) {
            expect(t, "defs parse", why, "(drawn)");
        } else {
            ChartLayer *l = s->layers;
            ChartDef   *x = l->enc + CC_X;
            ChartDef   *y = l->enc + CC_Y;
            ChartDef   *c = l->enc + CC_COLOR;
            ChartDef   *o = l->enc + CC_XOFFSET;
            expect(t, "defs show", chartshow(&a, s),
                   R"(area x=x:O "x" y=y:Q "y" color=c:N "c" xOffset=c:N "c" file)");
            expect(t, "defs mark", istr(&a, (i64)(l->mark.opacity*10) + l->mark.interp*100),
                   istr(&a, 10 + CN_STEPAFTER*100));
            expect(t, "defs x sort", istr(&a, x->sort*100 + x->sortchan*10 + x->sortdesc),
                   istr(&a, CS_CHANNEL*100 + CC_Y*10 + 1));
            expect(t, "defs x axis", istr(&a, x->guide.notitle*10 + x->guide.grid), "11");
            expect(t, "defs x format", x->guide.format, "%Y");
            expect(t, "defs y stack", istr(&a, y->stack), istr(&a, CK_NORMALIZE));
            expect(t, "defs y scale",
                   istr(&a, y->scale.type*1000 + y->scale.zero*100 + y->scale.nice*10 + y->scale.ndomain),
                   istr(&a, CL_LOG*1000 + 0 + 10 + 2));
            expect(t, "defs y domain", istr(&a, (i64)y->scale.domain[1].num), "100");
            expect(t, "defs y tickminstep", istr(&a, (i64)y->guide.tickminstep), "1");
            expect(t, "defs color sort",
                   istr(&a, c->sort*1000 + c->sortop*100 + c->sortdesc*10 + c->sortfield),
                   istr(&a, CS_FIELD*1000 + CG_MEAN*100 + 10 + 1));
            expect(t, "defs color legend", istr(&a, c->guide.orient), istr(&a, CO_RIGHT));
            expect(t, "defs color title", c->guide.title, "Kind");
            expect(t, "defs color range", chartrgbstr(&a, ""), "invalid");
            expect(t, "defs color range n", istr(&a, c->scale.nrange*1000 + (c->scale.range[1]>>16 & 255)),
                   "2255");
            expect(t, "defs color domain", c->scale.domain[1].str, "b");
            expect(t, "defs offset sort", istr(&a, o->sort*10 + o->nsort), istr(&a, CS_LIST*10 + 2));
            expect(t, "defs offset sort first", o->sortlist[0].str, "b");
            ChartUrl u = charturl(s);
            expect(t, "defs url", u.url, "data/cars.json");
            expect(t, "defs url format", istr(&a, u.format), istr(&a, CF_JSON));
            expect(t, "defs url property", u.property, "rows");
            expect(t, "defs fields", istr(&a, s->nfields), "3");
            expect(t, "defs field y want", istr(&a, s->fields[1].want), istr(&a, CT_TEMPORAL));
            expect(t, "defs field x needstr", istr(&a, s->fields[0].needstr), "1");
            expect(t, "defs field y needstr", istr(&a, s->fields[1].needstr), "0");
        }
    }

    // Data file formats by type, extension, and none
    struct { Str data; Str url; i32 format; } urls[] = {
        {R"({"url": "a.csv"})", "a.csv", CF_CSV},
        {R"({"url": "a.TSV"})", "a.TSV", CF_TSV},
        {R"({"url": "a.json?x=1"})", "a.json?x=1", CF_JSON},
        {R"({"url": "data"})", "data", CF_CSV},
        {R"({"url": "a.txt", "format": {"type": "tsv"}})", "a.txt", CF_TSV},
        {R"({"url": "file:///tmp/a.json"})", "file:///tmp/a.json", CF_JSON},
        {R"({"url": "C:\\data\\a.csv"})", "C:\\data\\a.csv", CF_CSV},
    };
    for (iz i = 0; i < countof(urls); i++) {
        Buf src(&a, 128);
        print(&src, R"({"mark": "bar", "encoding": {"x": {"field": "a"}}, "data": )");
        print(&src, urls[i].data);
        putbyte(&src, '}');
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s       = chartparse(&a, scratch, finish(&src), 1, &why);
        Buf        got(&a, 64);
        if (s) {
            print(&got, charturl(s).url);
            putbyte(&got, ' ');
            print(&got, (i64)charturl(s).format);
        } else {
            print(&got, why);
        }
        Buf want(&a, 64);
        print(&want, urls[i].url);
        putbyte(&want, ' ');
        print(&want, (i64)urls[i].format);
        expect(t, finish(&want), finish(&got), finish(&want));
    }

    // Inline data in its forms
    struct { Str data; Str want; } inl[] = {
        {R"({"values": [3, 1, 2]})", "3 rows data:Q[3,1,2]"},
        {R"({"values": "data\n4\n5\n"})", "2 rows data:Q[4,5]"},
        {R"({"values": "data\t\n6\t", "format": {"type": "tsv"}})", "1 rows data:Q[6]"},
        {R"({"values": " [{\"data\": 7}]"})", "1 rows data:Q[7]"},
        {R"({"values": {"rows": [{"data": 8}]}, "format": {"property": "rows"}})", "1 rows data:Q[8]"},
        {R"({"values": {"data": 9}})", "1 rows data:Q[9]"},
        {R"({"values": [{"data": "x"}, {"data": true}, {"data": null}, {}]})",
         "4 rows data:N[x,true,null,null]"},
        {R"({"values": [{"data": 1.50}, {"data": "2"}, {"data": 1e400}]})",
         "3 rows data:Q[1.5,2,null]"},
    };
    for (iz i = 0; i < countof(inl); i++) {
        Buf src(&a, 128);
        print(&src, R"({"mark": "bar", "encoding": {"x": {"field": "data"}}, "data": )");
        print(&src, inl[i].data);
        putbyte(&src, '}');
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s       = chartparse(&a, scratch, finish(&src), 1, &why);
        Str        got     = s ? chartshowtable(&a, s, s->layers[0].values) : why;
        expect(t, inl[i].data, got, inl[i].want);
    }

    // Constants alone need no data: one row
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s       = chartparse(&a, scratch,
            R"({"mark": "rule", "encoding": {"y": {"datum": 3}}})", 1, &why);
        expect(t, "no data, datum", s ? chartshowtable(&a, s, s->layers[0].values) : why,
               "1 rows");
    }

    // Selections stand aside: a condition on one takes its branch
    expect(t, "condition param", chartparsed(&a, R"({
        "data": {"values": [{"c": "a"}]}, "mark": "point",
        "params": [{"name": "brush", "select": "interval"}],
        "encoding": {"color": {"condition": {"param": "brush", "field": "c", "type": "nominal"},
                               "value": "lightgray"}}
    })"), R"(point color=c:N "c" inline)");
    expect(t, "condition empty false", chartparsed(&a, R"({
        "data": {"values": [{"c": "a"}]}, "mark": "point",
        "encoding": {"color": {"condition": {"param": "b", "empty": false, "field": "c"},
                               "value": "red"}}
    })"), R"(point color=value #ff0000:- inline)");
    expect(t, "filter param", chartparsed(&a, R"({
        "data": {"values": [{"c": "a"}]}, "mark": "point",
        "transform": [{"filter": {"param": "brush"}}],
        "encoding": {"x": {"field": "c", "type": "nominal"}}
    })"), R"(point x=c:N "c" inline)");

    // Predicates and folds
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s = chartparse(&a, scratch, R"({
            "data": {"values": [{"a": 1, "b": 2, "d": "2020-05-01"}]},
            "transform": [
                {"filter": {"and": [
                    {"field": "a", "range": [0, null]},
                    {"not": {"field": "a", "oneOf": [5, 6]}},
                    {"or": [{"field": "a", "valid": true}, {"field": "a", "equal": "x"}]},
                    {"field": "d", "timeUnit": "year", "gte": {"year": 2019}, "lt": 2030}
                ]}},
                {"fold": ["a", "b"], "as": ["k", "v"]}
            ],
            "mark": "bar",
            "encoding": {"x": {"field": "k"}, "y": {"field": "v", "type": "quantitative"}}
        })", 1, &why);
        if (!s) {
            expect(t, "predicates parse", why, "(drawn)");
        } else {
            ChartXform *x = s->layers[0].xforms;
            ChartPred  *q = x[0].pred;
            expect(t, "predicates and", istr(&a, q->op*10 + q->nkids), istr(&a, CQ_AND*10 + 4));
            ChartPred *r = q->kids;
            expect(t, "predicates range", istr(&a, r->op*10 + r->nlits), istr(&a, CQ_RANGE*10 + 2));
            expect(t, "predicates range open", istr(&a, r->lits[1].num != r->lits[1].num), "1");
            expect(t, "predicates not", istr(&a, q->kids[1].op*10 + q->kids[1].kids->op),
                   istr(&a, CQ_NOT*10 + CQ_ONEOF));
            expect(t, "predicates or", istr(&a, q->kids[2].op*10 + q->kids[2].nkids),
                   istr(&a, CQ_OR*10 + 2));
            ChartPred *d = q->kids + 3;
            expect(t, "predicates both", istr(&a, d->op*100 + d->nkids*10 + d->kids[0].timeunit),
                   istr(&a, CQ_AND*100 + 20 + CU_YEAR));
            Buf b(&a, 32);
            printiso(&b, (i64)d->kids[0].lits[0].time);
            expect(t, "predicates datetime", finish(&b), "2019-01-01T00:00:00Z");
            expect(t, "fold", istr(&a, x[1].kind*1000 + x[1].nfold*100 + x[1].askey*10 + x[1].asval),
                   istr(&a, CX_FOLD*1000 + 200 + 0*10 + 1));
            Str names = {};
            for (i32 i = 0; i < s->nfields; i++) {
                Buf nb(&a, 32);
                print(&nb, names);
                print(&nb, s->fields[i].name);
                print(&nb, charttypeletters[s->fields[i].want]);
                print(&nb, s->fields[i].derived ? Str("* ") : Str(" "));
                names = finish(&nb);
            }
            expect(t, "fold fields", names, "kN* vQ* aQ dT bQ ");
            expect(t, "fold table", chartshowtable(&a, s, s->layers[0].values),
                   "1 rows k:absent v:absent a:Q[1] d:T[2020-05-01T00:00:00Z] b:Q[2]");
        }
    }

    // vega with a Vega-Lite schema is a chart
    expect(t, "vega lang lite schema", chartwhyof(&a, R"({
        "$schema": "https://vega.github.io/schema/vega-lite/v5.json",
        "data": {"values": [1]}, "mark": "bar"})", 2), "(drawn)");
    // Ignored keys
    expect(t, "ignored keys", chartwhyof(&a, R"({
        "data": {"values": [1]}, "mark": "bar", "autosize": "fit", "padding": 5,
        "background": "white", "usermeta": {}, "resolve": {}, "view": {"stroke": null},
        "selection": {}, "name": "n",
        "encoding": {"tooltip": {"field": "data"}}})"), "(drawn)");
    // Sizes
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s = chartparse(&a, scratch, R"({"data": {"values": [1]}, "mark": "bar",
            "width": {"step": 20}, "height": 200.5, "title": ["A", "B"]})", 1, &why);
        expect(t, "sizes", s ? istr(&a, (i64)(s->wstep*10 + s->height*10)) : why, "2205");
        expect(t, "title lines", s ? s->title : why, "A\nB");
    }
}

static void test_chartreasons(Test *t)
{
    Arena a = t->perm;
    struct { Str src; Str want; i32 lang; } cases[] = {
        {"{\"mark\": bar}", "not JSON (unexpected character at 9)", 1},
        {"", "not JSON (unexpected end of input at 0)", 1},
        {"[1]", "not a Vega-Lite spec", 1},
        {R"({"$schema": "https://vega.github.io/schema/vega/v5.json", "marks": []})",
         "a Vega spec, not Vega-Lite", 1},
        {R"({"marks": []})", "a Vega spec, not Vega-Lite", 1},
        {R"({"data": [{"name": "t"}]})", "a Vega spec, not Vega-Lite", 1},
        {R"({"mark": "bar"})", "a Vega spec, not Vega-Lite", 2},
        {R"({"data": {"values": [1]}, "mark": "boxplot"})", "the mark boxplot isn't drawn here", 1},
        {R"({"data": {"values": [1]}, "mark": {"type": "geoshape"}})", "the mark geoshape isn't drawn here", 1},
        {R"({"data": {"values": [1]}, "mark": {"color": "red"}})", "the mark has no type", 1},
        {R"({"hconcat": []})", "facets and concatenated views aren't drawn here", 1},
        {R"({"facet": {"row": {"field": "a"}}, "spec": {}})", "facets and concatenated views aren't drawn here", 1},
        {R"({"repeat": ["a"], "spec": {}})", "facets and concatenated views aren't drawn here", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"row": {"field": "a"}}})",
         "facets and concatenated views aren't drawn here", 1},
        {R"({"layer": [{"vconcat": []}]})", "facets and concatenated views aren't drawn here", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"calculate": "datum.a*2"}]})",
         "the calculate has no as", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"calculate": 2, "as": "b"}]})",
         "the calculate isn't an expression", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"as": ["x"], "window": []}]})",
         "the transform window isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": "log(datum.a) > 2"}]})",
         "the expression function log isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"not": "datum.a >"}}]})",
         "the expression isn't supported (unexpected end of input at 9)", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"expr": 1}}]})",
         "the filter's expr isn't a string", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"field": "a", "gt": {"expr": "x"}}}]})",
         "an expression isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"field": "a"}}]})",
         "the filter has no comparison", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"gt": 3}}]})",
         "the filter has no field", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"field": "a", "lt": 1, "x": 2}}]})",
         "the filter's x isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": {"field": "a", "range": [1]}}]})",
         "the filter's range isn't a list", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"fold": "a"}]})",
         "the fold isn't a list of fields", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": {"fold": ["a"]}})",
         "the transform isn't a list", 1},
        {R"({"data": {"url": "https://example.com/a.csv"}, "mark": "bar"})", "data from the web isn't loaded", 1},
        {R"({"data": {"url": "//example.com/a.csv"}, "mark": "bar"})", "data from the web isn't loaded", 1},
        {R"({"mark": "bar", "encoding": {"x": {"field": "a"}}})", "no data", 1},
        {R"({"data": {"format": {"type": "csv"}}, "mark": "bar", "encoding": {"x": {"field": "a"}}})", "no data", 1},
        {R"({"data": {"sequence": {"start": 0}}, "mark": "bar"})", "the data generator sequence isn't supported", 1},
        {R"({"data": {"url": "a.json", "format": {"type": "topojson"}}, "mark": "bar"})",
         "the data format topojson isn't supported", 1},
        {R"({"data": {"url": "a.json", "format": {"feature": "x"}}, "mark": "bar"})",
         "the data format's feature isn't supported", 1},
        {R"({"data": {"name": "nope"}, "datasets": {}, "mark": "bar"})", "the dataset nope isn't defined", 1},
        {R"({"data": {"values": 5}, "mark": "bar"})", "the data values aren't a list", 1},
        {R"({"data": {"values": [1], "x": 1}, "mark": "bar"})", "the data's x isn't supported", 1},
        {R"({"data": {"values": [1]}})", "no mark", 1},
        {R"({"data": {"values": [1]}, "layer": []})", "no mark", 1},
        {R"({"data": {"values": [1]}, "layer": [5]})", "a layer isn't an object", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "projection": {}})", "the key projection isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "comment": "hi"})", "the key comment isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"shape": {"field": "a"}}})",
         "the channel shape isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"order": {"field": "a"}}})",
         "the channel order isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"size": {"field": "a"}}})",
         "the channel size takes only a value here", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"opacity": {"datum": 1}}})",
         "the channel opacity takes only a value here", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": "a:Q"}})", "the channel x isn't an object", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"type": "nominal"}}})",
         "the channel x has no field, datum or value", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": {"repeat": "row"}}}})",
         "the field of x isn't a string", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "impute": {}}}})",
         "the encoding's impute isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "type": "geojson"}}})",
         "the type geojson isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "aggregate": "q1"}}})",
         "the aggregate q1 isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "aggregate": {"argmax": "b"}}}})",
         "the aggregate argmax isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "bin": {"step": 5}}}})",
         "the bin's step isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "bin": "binned"}}})",
         "the bin binned isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "bin": {"maxbins": 1}}}})",
         "the maxbins isn't 2 to 1,000", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "timeUnit": "week"}}})",
         "the timeUnit week isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "timeUnit": {"unit": "month", "step": 2}}}})",
         "the timeUnit's step isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "sort": "-z"}}})",
         "the sort -z isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "sort": {"order": "up"}}}})",
         "the sort order up isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "sort": {"field": "b", "op": "q3"}}}})",
         "the aggregate q3 isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "sort": {"op": "sum"}}}})",
         "the sort has no field", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "sort": {"by": 1}}}})",
         "the sort's by isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "stack": "center"}}})",
         "the stack center isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "scale": {"type": "sqrt"}}}})",
         "the scale type sqrt isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "scale": {"range": [0, 100]}}}})",
         "the scale range for x isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"color": {"field": "a", "scale": {"range": ["red", "nope"]}}}})",
         "the color nope isn't supported", 1},
        {R"x({"data": {"values": [1]}, "mark": "bar", "encoding": {"color": {"value": "hsl(1,2%,3%)"}}})x",
         "the color hsl(1,2%,3%) isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": {"type": "bar", "color": "nope"}})", "the color nope isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": {"type": "line", "interpolate": "basis"}})",
         "the interpolate basis isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "test": 1, "condition": {"test": "datum.a"}}}})",
         "a conditional encoding isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "type": "quantitative", "axis": {"format": "%Y"}}}})",
         "the format %Y isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a", "type": "temporal", "axis": {"format": "%k"}}}})",
         "the format %k isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"text": {"field": "a", "format": "^x"}}})",
         "the format ^x isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"text": {"field": "a", "formatType": "pct"}}})",
         "the formatType pct isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"detail": [{"field": "a"}, {"field": "b"}]}})",
         "several detail fields aren't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"datum": [1]}}})",
         "a list isn't supported as a value", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"datum": {"day": 1, "x": 2}}}})",
         "the date object isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "width": -3})", "the width isn't a size", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "height": "tall"})", "the height isn't a size", 1},
        {R"({"layer": [{"data": {"url": "a.csv"}, "mark": "bar"}, {"data": {"url": "b.csv"}, "mark": "line"}]})",
         "layers with different data files aren't drawn here", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"x": {"field": "a\u0001b\u00e9cdefghijklmnopqrstuvwxyz0123456789ABCDEFG", "aggregate": "nope"}}})",
         "the aggregate nope isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "encoding": {"channel\u0001b\u00e9cdefghijklmnopqrstuvwxyz0123456789ABCDEFG": {}}})",
         "the channel channel?b\u00e9cdefghijklmnopqrstuvwxyz01234\u2026 isn't supported", 1},
        {R"({"data": {"values": "a,b\n1\u00002"}, "mark": "bar", "encoding": {"x": {"field": "a"}}})",
         "not CSV (a NUL byte at 5)", 1},
        {R"({"data": {"values": "[1,"}, "mark": "bar", "encoding": {"x": {"field": "a"}}})",
         "not JSON (unexpected end of input at 3)", 1},
    };
    for (iz i = 0; i < countof(cases); i++) {
        expect(t, cases[i].want, chartwhyof(&a, cases[i].src, cases[i].lang), cases[i].want);
    }

    // Too many layers and fields
    {
        Buf src(&a, 1<<14);
        print(&src, R"({"data": {"values": [1]}, "layer": [)");
        for (i32 i = 0; i <= CHART_LAYERMAX; i++) {
            print(&src, i ? Str(",") : Str(""));
            print(&src, R"({"mark": "bar"})");
        }
        print(&src, "]}");
        expect(t, "too many layers", chartwhyof(&a, finish(&src)), "too many layers");
    }
    {
        Buf src(&a, 1<<14);
        print(&src, R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"fold": [)");
        for (i32 i = 0; i <= CHART_FIELDMAX; i++) {
            print(&src, i ? Str(",\"f") : Str("\"f"));
            print(&src, (i64)i);
            putbyte(&src, '"');
        }
        print(&src, "]}]}");
        expect(t, "too many fields", chartwhyof(&a, finish(&src)), "too many fields");
    }

    // Too much: a spec past its limit, and arenas too small, each a
    // reason, perm as it was but for it
    {
        Str big = {};
        big.len  = CHART_SPECMAX + 1;
        big.data = alloc<u8>(&a, big.len);
        expect(t, "spec too big", chartwhyof(&a, big), "too much data");
    }
    Str spec = R"({"data": {"values": [{"a": "x", "b": 1}, {"a": "y", "b": 2}]},
                   "mark": "bar", "title": "T",
                   "encoding": {"x": {"field": "a"}, "y": {"field": "b"}}})";
    b32   allfail  = 1;
    b32   restored = 1;
    Arena scratch  = carve(&a, 1<<20);
    for (iz cap = 0; cap < 1<<14; cap += 97) {
        Arena perm = a;
        perm.end = perm.beg + cap;
        byte      *save    = perm.beg;
        Str        why     = {};
        ChartSpec *s       = chartparse(&perm, scratch, spec, 1, &why);
        if (!s) {
            allfail &= why=="too much data";
            restored &= perm.beg - save <= why.len + 16;
        }
    }
    expect(t, "small perm fails cleanly", istr(&a, allfail*10 + restored), "11");
    allfail = 1;
    for (iz cap = 0; cap < 1<<17; cap += 997) {
        Arena      tiny = carve(&a, cap);
        Str        why  = {};
        ChartSpec *s    = chartparse(&a, tiny, spec, 1, &why);
        allfail &= s || why=="too much data";
    }
    expect(t, "small scratch fails cleanly", istr(&a, allfail), "1");
}

static Str chartloaded(Arena *a, Str spec, Str bytes, iz cap = 1<<20)
{
    Arena      scratch = carve(a, cap);
    Str        why     = {};
    ChartSpec *s       = chartparse(a, scratch, spec, 1, &why);
    if (!s) {
        return why;
    }
    ChartTable *tb = chartload(a, scratch, s, bytes, &why);
    return tb ? chartshowtable(a, s, tb) : why;
}

static void test_chartdata(Test *t)
{
    Arena a = t->perm;
    Str csvspec = R"({"data": {"url": "d.csv"}, "mark": "point", "encoding": {
        "x": {"field": "n"}, "y": {"field": "t", "type": "temporal"},
        "color": {"field": "s"}, "text": {"field": "q", "type": "quantitative"}}})";

    expect(t, "csv basic", chartloaded(&a, csvspec, "n,t,s,q\n1,2020-01-02,a,5\n2,2021,b,x\n"),
           "2 rows n:Q[1,2] t:T[2020-01-02T00:00:00Z,2021-01-01T00:00:00Z] "
           "s:N[a,b] q:Q[5,null]");
    expect(t, "csv quoting",
           chartloaded(&a, csvspec, "\xef\xbb\xbf\"n\",s,t\r\n\"1\",\"a,\"\"b\"\"\nc\",0\r\n3,,\r\n"),
           "2 rows n:Q[1,3] t:T[1970-01-01T00:00:00Z,null] s:N[a,\"b\"\nc,null] q:absent");
    expect(t, "csv ragged and blank",
           chartloaded(&a, csvspec, "s,n,extra\n\nx\n\ny,4,9,10\n\n"),
           "2 rows n:Q[null,4] t:absent s:N[x,y] q:absent");
    expect(t, "csv unterminated quote",
           chartloaded(&a, csvspec, "s,n\n\"abc,1\n2"),
           "1 rows n:-[null] t:absent s:N[abc,1\n2] q:absent");
    expect(t, "csv quote then junk",
           chartloaded(&a, csvspec, "s,n\n\"a\"b,1\n"),
           "1 rows n:Q[1] t:absent s:N[a] q:absent");
    expect(t, "csv last header wins",
           chartloaded(&a, csvspec, "n,n\n1,2\n"),
           "1 rows n:Q[2] t:absent s:absent q:absent");
    expect(t, "csv trailing delimiter",
           chartloaded(&a, csvspec, "s,n,\nx,1,"),
           "1 rows n:Q[1] t:absent s:N[x] q:absent");
    expect(t, "csv lone cr", chartloaded(&a, csvspec, "s\rx\ry"),
           "2 rows n:absent t:absent s:N[x,y] q:absent");
    expect(t, "csv no rows", chartloaded(&a, csvspec, "n,s\n"), "no rows");
    expect(t, "csv empty", chartloaded(&a, csvspec, ""), "no rows");
    expect(t, "csv nul", chartloaded(&a, csvspec, Str{(u8 *)"n\n1\0", 4}), "not CSV (a NUL byte at 3)");

    // Inference: numbers, dates with a day, else text
    Str inferspec = R"({"data": {"url": "d.csv"}, "mark": "point", "encoding": {
        "x": {"field": "a"}, "y": {"field": "b"}, "x2": {"field": "c"}, "y2": {"field": "d"}}})";
    expect(t, "csv inference",
           chartloaded(&a, inferspec, "a,b,c,d\n+1,2020-01-01,2020,x\n.5,2020-02-03T04:05Z,,5\n"),
           "2 rows a:Q[1,0.5] b:T[2020-01-01T00:00:00Z,2020-02-03T04:05:00Z] "
           "c:Q[2020,null] d:N[x,5]");
    expect(t, "csv inference years stay numbers",
           chartloaded(&a, inferspec, "a,b\n2020,2020-05\n2021,2021-06\n"),
           "2 rows a:Q[2020,2021] b:N[2020-05,2021-06] c:absent d:absent");
    expect(t, "csv all null", chartloaded(&a, inferspec, "a,b\n,\n"),
           "1 rows a:-[null] b:-[null] c:absent d:absent");
    expect(t, "csv quoted quote is text", chartloaded(&a, inferspec, "a\n\"1\"\"\"\n"),
           "1 rows a:N[1\"] b:absent c:absent d:absent");

    // Temporal numbers are epoch ms, except four digits, a year
    expect(t, "csv temporal numbers",
           chartloaded(&a, csvspec, "t\n86400000\n1999\n-1\n"),
           "3 rows n:absent t:T[1970-01-02T00:00:00Z,1999-01-01T00:00:00Z,"
           "1969-12-31T23:59:59Z] s:absent q:absent");

    // TSV, with quotes
    Str tsvspec = R"({"data": {"url": "d.tsv"}, "mark": "point", "encoding": {
        "x": {"field": "a b"}, "y": {"field": "c", "type": "ordinal"}}})";
    expect(t, "tsv", chartloaded(&a, tsvspec, "a b\tc\n1\t\"x\ty\"\n2\t3\n"),
           "2 rows a b:Q[1,2] c:N[x\ty,3]");

    // Interning: equal strings share bytes
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s  = chartparse(&a, scratch, csvspec, 1, &why);
        ChartTable *tb = s ? chartload(&a, scratch, s, "s\nab\ncd\nab\n", &why) : 0;
        b32 shared = tb && tb->cols[2].str[0].data==tb->cols[2].str[2].data &&
                     tb->cols[2].str[0].data!=tb->cols[2].str[1].data;
        expect(t, "csv interned", istr(&a, shared), "1");
        Str spec = R"({"data": {"values": [{"d": 1}, {"d": "x"}, {"d": 1.0}, {"d": "x"}]},
            "mark": "point", "encoding": {"color": {"field": "d"}}})";
        s = chartparse(&a, scratch, spec, 1, &why);
        tb = s ? s->layers[0].values : 0;
        shared = tb && tb->cols[0].str[0].data==tb->cols[0].str[2].data &&
                 tb->cols[0].str[1].data==tb->cols[0].str[3].data &&
                 tb->cols[0].str[0].data!=tb->cols[0].str[1].data;
        expect(t, "json interned", istr(&a, shared), "1");
        expect(t, "json interned text", s ? chartshowtable(&a, s, tb) : why,
               "4 rows d:N[1,x,1,x]");
    }

    // JSON files
    Str jsonspec = R"({"data": {"url": "d.json", "format": {"property": "data.rows"}},
        "mark": "point", "encoding": {"x": {"field": "a"}, "y": {"field": "b.c"},
        "color": {"field": "d", "type": "nominal"}}})";
    expect(t, "json property",
           chartloaded(&a, jsonspec,
                       R"({"data": {"rows": [{"a": 1, "b": {"c": "2020-03-04"}, "d": 1.50},
                                             {"a": 2, "b": {"c": null}, "d": "x"}]}})"),
           "2 rows a:Q[1,2] b.c:T[2020-03-04T00:00:00Z,null] d:N[1.5,x]");
    expect(t, "json no property", chartloaded(&a, jsonspec, R"({"other": []})"), "no rows");
    expect(t, "json scalar", chartloaded(&a, jsonspec, R"({"data": {"rows": 5}})"), "no rows");
    expect(t, "json empty", chartloaded(&a, jsonspec, R"({"data": {"rows": []}})"), "no rows");
    expect(t, "json bad", chartloaded(&a, jsonspec, "{\"data\": nope}"),
           "not JSON (invalid literal at 9)");
    Str plainspec = R"({"data": {"url": "d.json"}, "mark": "point",
        "encoding": {"x": {"field": "t", "type": "temporal"}, "y": {"field": "v"}}})";
    expect(t, "json temporal",
           chartloaded(&a, plainspec,
                       R"([{"t": 0, "v": "1"}, {"t": "2020-01-01T12:00:00+01:00", "v": "2"},
                          {"t": "2020", "v": 3}, {"t": true, "v": false}])"),
           "4 rows t:T[1970-01-01T00:00:00Z,2020-01-01T11:00:00Z,"
           "2020-01-01T00:00:00Z,null] v:N[1,2,3,false]");
    {
        Str big = {};
        big.len  = CHART_JSONMAX + 1;
        big.data = alloc<u8>(&a, big.len);
        expect(t, "json too big", chartloaded(&a, plainspec, big), "too much data");
    }

    // The row limit
    {
        Buf csv(&a, 1<<20);
        print(&csv, "n\n");
        for (i32 i = 0; i < CHART_ROWMAX; i++) {
            print(&csv, "1\n");
        }
        Str at = finish(&csv);
        Str ok = chartloaded(&a, csvspec, at, (iz)1<<23);
        expect(t, "rows at the limit", takehead(ok, 12), "100000 rows ");
        print(&csv, "1\n");
        expect(t, "rows past the limit", chartloaded(&a, csvspec, finish(&csv), (iz)1<<23),
               "too much data");
        Buf json(&a, 1<<20);
        putbyte(&json, '[');
        for (i32 i = 0; i < CHART_ROWMAX; i++) {
            print(&json, i ? Str(",1") : Str("1"));
        }
        Str jsonrows = R"({"data": {"url": "d.json"}, "mark": "point",
            "encoding": {"x": {"field": "data"}}})";
        Str closed = concat(&a, finish(&json), "]");
        Str past   = concat(&a, cuttail(closed, 1), ",1]");
        Arena tmp  = a;  // given back in between, as it takes 64 MiB
        ok = chartloaded(&tmp, jsonrows, closed, (iz)1<<26);
        expect(t, "json rows at the limit", takehead(ok, 12), "100000 rows ");
        tmp = a;
        expect(t, "json rows past the limit", chartloaded(&tmp, jsonrows, past, (iz)1<<26),
               "too much data");
    }

    // Arenas too small give the reason, perm as it was but for it
    {
        Arena      scratch = carve(&a, 1<<20);
        Str        why     = {};
        ChartSpec *s = chartparse(&a, scratch, csvspec, 1, &why);
        Str        bytes = "n,t,s,q\n1,2020-01-02,a,5\n2,2021,b,x\n3,2022,c,7\n";
        b32 allfail  = 1;
        b32 restored = 1;
        b32 someok   = 0;
        for (iz cap = 0; cap < 1<<12; cap += 31) {
            Arena perm = a;
            perm.end = perm.beg + cap;
            byte       *save = perm.beg;
            ChartTable *tb   = chartload(&perm, scratch, s, bytes, &why);
            someok |= tb != 0;
            if (!tb) {
                allfail  &= why == "too much data";
                restored &= perm.beg - save <= why.len + 16;
            }
        }
        expect(t, "load small perm", istr(&a, allfail*100 + restored*10 + someok), "111");
        allfail = 1;
        for (iz cap = 0; cap < 1<<12; cap += 31) {
            Arena tiny = carve(&a, cap);
            ChartTable *tb = chartload(&a, tiny, s, bytes, &why);
            allfail &= tb || why=="too much data";
        }
        expect(t, "load small scratch", istr(&a, allfail), "1");
    }
}


// Scenes, with text measured as 6 units a code point and lines of 12,
// 14, 14 and 12 units

static f32 chartfixedwidth(void *, i32, f32 scale, Str s)
{
    return 6*scale * (f32)chartcount(s);
}

static ChartMeasure chartfixed()
{
    ChartMeasure m = {};
    m.width    = chartfixedwidth;
    m.lineh[0] = 12;
    m.lineh[1] = 14;
    m.lineh[2] = 14;
    m.lineh[3] = 12;
    m.lineh[4] = 12;
    return m;
}

// The scene of a spec, with its data file's bytes when it has one, as
// printscene prints it; or the reason.
static ChartScene chartscened(Arena *a, Str spec, f32 width, Str bytes = {}, f32 unit = 1)
{
    ChartScene   r       = {};
    Arena        scratch = carve(a, 1<<22);
    ChartMeasure m       = chartfixed();
    Str          w       = {};
    ChartSpec   *s       = chartparse(a, scratch, spec, 1, &w);
    ChartTable  *t       = 0;
    if (s && charturl(s).url.data) {
        t = chartload(a, scratch, s, bytes, &w);
        s = t ? s : 0;
    }
    ChartPrep *p = s ? chartprepare(a, scratch, s, t, &w) : 0;
    if (p) {
        r = chartscene(a, scratch, p, width, unit, &m);
    } else {
        r.why = w;
    }
    return r;
}

static Str chartscenestr(Arena *a, Str spec, f32 width, Str bytes = {}, f32 unit = 1)
{
    ChartScene s = chartscened(a, spec, width, bytes, unit);
    Buf        b(a, 1<<12);
    printscene(&b, &s);
    return finish(&b);
}

static void test_chartscene(Test *t)
{
    Arena a = t->perm;
    Str bar = R"({"data": {"values": [
        {"region": "East", "sales": 10}, {"region": "West", "sales": 25},
        {"region": "East", "sales": 5}, {"region": "North", "sales": 7}]},
      "mark": "bar",
      "encoding": {"x": {"field": "region", "type": "nominal"},
                   "y": {"aggregate": "sum", "field": "sales"}}})";
    expect(t, "scene bar", chartscenestr(&a, bar, 300),
           "chart 300x335 plot 20,18 300,298\n"
           "name \"Bar chart of Sum of sales by region\"\n"
           "seg 20,298 300,298 w1 rule\n"
           "seg 20,242 300,242 w1 rule\n"
           "seg 20,186 300,186 w1 rule\n"
           "seg 20,130 300,130 w1 rule\n"
           "seg 20,74 300,74 w1 rule\n"
           "seg 20,18 300,18 w1 rule\n"
           "rect 24.7,130 108.7,298 s0 clip\n"
           "rect 211.3,18 295.3,298 s0 clip\n"
           "rect 118,219.6 202,298 s0 clip\n"
           "seg 20,298 300,298 w1 dim\n"
           "seg 66.7,298 66.7,303 w1 dim\n"
           "text 66.7,305 \"East\" small center top dim\n"
           "seg 160,298 160,303 w1 dim\n"
           "text 160,305 \"North\" small center top dim\n"
           "seg 253.3,298 253.3,303 w1 dim\n"
           "text 253.3,305 \"West\" small center top dim\n"
           "text 160,321 \"region\" text center top text\n"
           "seg 20,18 20,298 w1 dim\n"
           "seg 15,298 20,298 w1 dim\n"
           "text 12,298 \"0\" small right middle dim\n"
           "seg 15,242 20,242 w1 dim\n"
           "text 12,242 \"5\" small right middle dim\n"
           "seg 15,186 20,186 w1 dim\n"
           "text 12,186 \"10\" small right middle dim\n"
           "seg 15,130 20,130 w1 dim\n"
           "text 12,130 \"15\" small right middle dim\n"
           "seg 15,74 20,74 w1 dim\n"
           "text 12,74 \"20\" small right middle dim\n"
           "seg 15,18 20,18 w1 dim\n"
           "text 12,18 \"25\" small right middle dim\n"
           "text 0,0 \"Sum of sales\" text left top text\n"
           "hit box 24.7,130 108.7,298 item 6 \"region: East | Sum of sales: 15\"\n"
           "hit box 211.3,18 295.3,298 item 7 \"region: West | Sum of sales: 25\"\n"
           "hit box 118,219.6 202,298 item 8 \"region: North | Sum of sales: 7\"\n");
    Str hbar = R"({"data": {"values": [
        {"name": "A very long category name indeed", "n": 3}, {"name": "B", "n": 8},
        {"name": "C", "n": 1}]},
      "mark": "bar", "height": {"step": 20},
      "encoding": {"y": {"field": "name", "sort": "-x"},
                   "x": {"field": "n", "type": "quantitative", "stack": "normalize"}}})";
    expect(t, "scene horizontal", chartscenestr(&a, hbar, 300),
           "chart 300x115 plot 98,18 300,78\n"
           "name \"Bar chart of n by name\"\n"
           "seg 98,18 98,78 w1 rule\n"
           "seg 199,18 199,78 w1 rule\n"
           "seg 300,18 300,78 w1 rule\n"
           "rect 98,39 300,57 s0 clip\n"
           "rect 98,19 300,37 s0 clip\n"
           "rect 98,59 300,77 s0 clip\n"
           "seg 98,78 300,78 w1 dim\n"
           "seg 98,78 98,83 w1 dim\n"
           "text 98,85 \"0%\" small center top dim\n"
           "seg 199,78 199,83 w1 dim\n"
           "text 199,85 \"50%\" small center top dim\n"
           "seg 300,78 300,83 w1 dim\n"
           "text 300,85 \"100%\" small right top dim\n"
           "text 199,101 \"n\" text center top text\n"
           "seg 98,18 98,78 w1 dim\n"
           "seg 93,28 98,28 w1 dim\n"
           "text 90,28 \"B\" small right middle dim\n"
           "seg 93,48 98,48 w1 dim\n"
           "text 90,48 \"A very long ca…\" small right middle dim\n"
           "seg 93,68 98,68 w1 dim\n"
           "text 90,68 \"C\" small right middle dim\n"
           "text 0,0 \"name\" text left top text\n"
           "hit box 98,39 300,57 item 3 \"name: A very long category name indeed | n: 3\"\n"
           "hit box 98,19 300,37 item 4 \"name: B | n: 8\"\n"
           "hit box 98,59 300,77 item 5 \"name: C | n: 1\"\n");
    Str misc = R"({"data": {"values": [
        {"t": "2019-03-04T10:00", "v": 10}, {"t": "2021-07-01", "v": 1000},
        {"t": "2022-01-01", "v": 50}]},
      "layer": [
        {"mark": {"type": "line", "interpolate": "monotone"},
         "encoding": {"x": {"field": "t", "type": "temporal"},
                      "y": {"field": "v", "type": "quantitative", "scale": {"type": "log"}}}},
        {"mark": "rule", "encoding": {"y": {"datum": 100}}},
        {"mark": {"type": "text", "dy": -5}, "encoding": {"x": {"field": "t", "type": "temporal"},
            "y": {"field": "v", "type": "quantitative"}, "text": {"field": "v", "format": ".1f"}}}],
      "width": 150, "height": 60})";
    expect(t, "scene misc", chartscenestr(&a, misc, 300),
           "chart 188x115 plot 38,18 188,78\n"
           "name \"Line chart of v by t\"\n"
           "seg 81.9,18 81.9,78 w1 rule\n"
           "seg 188,18 188,78 w1 rule\n"
           "seg 38,78 188,78 w1 rule\n"
           "seg 38,69 188,69 w1 rule\n"
           "seg 38,57 188,57 w1 rule\n"
           "seg 38,48 188,48 w1 rule\n"
           "seg 38,39 188,39 w1 rule\n"
           "seg 38,27 188,27 w1 rule\n"
           "seg 38,18 188,18 w1 rule\n"
           "path 17 38,78 53.4,66.8 68.8,56 84.2,45.8 99.6,36.8 115.1,29.1 130.5,23.2 145.9,19.3 161.3,18 164.6,18.9 168,21.4 171.3,25.2 174.6,30.2 178,36.1 181.3,42.7 184.7,49.8 188,57 w2 s0\n"
           "seg 38,48 188,48 w1 s0 clip\n"
           "seg 38,48 188,48 w1 s0 clip\n"
           "seg 38,48 188,48 w1 s0 clip\n"
           "text 38,73 \"10.0\" small center middle text clip\n"
           "text 161.3,13 \"1000.0\" small center middle text clip\n"
           "text 188,52 \"50.0\" small center middle text clip\n"
           "seg 38,78 188,78 w1 dim\n"
           "seg 81.9,78 81.9,83 w1 dim\n"
           "text 81.9,85 \"2020\" small center top dim\n"
           "seg 188,78 188,83 w1 dim\n"
           "text 188,85 \"2022\" small right top dim\n"
           "text 113,101 \"t\" text center top text\n"
           "seg 38,18 38,78 w1 dim\n"
           "seg 33,78 38,78 w1 dim\n"
           "text 30,78 \"10\" small right middle dim\n"
           "seg 33,69 38,69 w1 dim\n"
           "seg 33,57 38,57 w1 dim\n"
           "text 30,57 \"50\" small right middle dim\n"
           "seg 33,48 38,48 w1 dim\n"
           "seg 33,39 38,39 w1 dim\n"
           "text 30,39 \"200\" small right middle dim\n"
           "seg 33,27 38,27 w1 dim\n"
           "seg 33,18 38,18 w1 dim\n"
           "text 30,18 \"1,000\" small right middle dim\n"
           "text 0,0 \"v\" text left top text\n"
           "hit point 38,78 item -1 \"t: Mar 04, 2019 10:00 | v: 10\"\n"
           "hit point 161.3,18 item -1 \"t: Jul 01, 2021 | v: 1,000\"\n"
           "hit point 188,57 item -1 \"t: Jan 01, 2022 | v: 50\"\n"
           "hit box 26,67 50,79 item 13 \"t: Mar 04, 2019 10:00 | v: 10\"\n"
           "hit box 143.3,7 179.3,19 item 14 \"t: Jul 01, 2021 | v: 1,000\"\n"
           "hit box 176,46 200,58 item 15 \"t: Jan 01, 2022 | v: 50\"\n");
    Str bins = R"({"data": {"values": [{"x": 1}, {"x": 2}, {"x": 2.5}, {"x": 7}, {"x": 9.9}]},
      "mark": "bar", "width": 100, "height": 40,
      "encoding": {"x": {"field": "x", "bin": true}, "y": {"aggregate": "count"}}})";
    expect(t, "scene bins", chartscenestr(&a, bins, 300),
           "chart 114x95 plot 14,18 114,58\n"
           "name \"Bar chart of Count of Records by x (binned)\"\n"
           "seg 58.4,18 58.4,58 w1 rule\n"
           "seg 114,18 114,58 w1 rule\n"
           "seg 14,58 114,58 w1 rule\n"
           "seg 14,38 114,38 w1 rule\n"
           "seg 14,18 114,18 w1 rule\n"
           "rect 14,38 24.1,58 s0 clip\n"
           "rect 25.1,18 35.2,58 s0 clip\n"
           "rect 80.7,38 90.8,58 s0 clip\n"
           "rect 102.9,38 113,58 s0 clip\n"
           "seg 14,58 114,58 w1 dim\n"
           "seg 58.4,58 58.4,63 w1 dim\n"
           "text 58.4,65 \"5\" small center top dim\n"
           "seg 114,58 114,63 w1 dim\n"
           "text 114,65 \"10\" small right top dim\n"
           "text 64,81 \"x (binned)\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,58 14,58 w1 dim\n"
           "text 6,58 \"0\" small right middle dim\n"
           "seg 9,38 14,38 w1 dim\n"
           "text 6,38 \"1\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"2\" small right middle dim\n"
           "text 0,0 \"Count of Records\" text left top text\n"
           "hit box 14,38 24.1,58 item 5 \"x (binned): 1 – 2 | Count of Records: 1\"\n"
           "hit box 25.1,18 35.2,58 item 6 \"x (binned): 2 – 3 | Count of Records: 2\"\n"
           "hit box 80.7,38 90.8,58 item 7 \"x (binned): 7 – 8 | Count of Records: 1\"\n"
           "hit box 102.9,38 113,58 item 8 \"x (binned): 9 – 10 | Count of Records: 1\"\n");
    Str units = R"({"data": {"values": [{"d": "2020-01-15", "v": 1}, {"d": "2020-01-20", "v": 2},
        {"d": "2020-03-02", "v": 4}]},
      "mark": "bar", "width": 100, "height": 40,
      "encoding": {"x": {"field": "d", "timeUnit": "yearmonth"}, "y": {"field": "v", "aggregate": "median"}}})";
    expect(t, "scene units", chartscenestr(&a, units, 300),
           "chart 114x95 plot 14,18 114,58\n"
           "name \"Bar chart of Median of v by d (year-month)\"\n"
           "seg 14,18 14,58 w1 rule\n"
           "seg 48.1,18 48.1,58 w1 rule\n"
           "seg 79.9,18 79.9,58 w1 rule\n"
           "seg 114,18 114,58 w1 rule\n"
           "seg 14,58 114,58 w1 rule\n"
           "seg 14,38 114,38 w1 rule\n"
           "seg 14,18 114,18 w1 rule\n"
           "rect 14,43 47.1,58 s0 clip\n"
           "rect 79.9,18 113,58 s0 clip\n"
           "seg 14,58 114,58 w1 dim\n"
           "seg 14,58 14,63 w1 dim\n"
           "text 14,65 \"2020\" small center top dim\n"
           "seg 48.1,58 48.1,63 w1 dim\n"
           "text 48.1,65 \"Feb\" small center top dim\n"
           "seg 79.9,58 79.9,63 w1 dim\n"
           "text 79.9,65 \"Mar\" small center top dim\n"
           "seg 114,58 114,63 w1 dim\n"
           "text 114,65 \"Apr\" small right top dim\n"
           "text 64,81 \"d (year-month)\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,58 14,58 w1 dim\n"
           "text 6,58 \"0\" small right middle dim\n"
           "seg 9,38 14,38 w1 dim\n"
           "text 6,38 \"2\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"4\" small right middle dim\n"
           "text 0,0 \"Median of v\" text left top text\n"
           "hit box 14,43 47.1,58 item 7 \"d (year-month): Jan 2020 | Median of v: 1.5\"\n"
           "hit box 79.9,18 113,58 item 8 \"d (year-month): Mar 2020 | Median of v: 4\"\n");
    Str ticks = R"({"data": {"values": [{"a": "p", "v": 1}, {"a": "q", "v": 4}, {"a": "p", "v": 2}]},
      "mark": "tick", "width": 100, "height": 40,
      "encoding": {"x": {"field": "v", "type": "quantitative"}, "y": {"field": "a", "type": "nominal"},
                   "color": {"aggregate": "distinct", "field": "a"}}})";
    expect(t, "scene ticks", chartscenestr(&a, ticks, 300),
           "chart 208x136 plot 14,18 114,58\n"
           "name \"Strip plot of v by a and Distinct of a\"\n"
           "seg 14,18 14,58 w1 rule\n"
           "seg 64,18 64,58 w1 rule\n"
           "seg 114,18 114,58 w1 rule\n"
           "seg 39,19 39,37 w1 ramp0 clip\n"
           "seg 114,39 114,57 w1 ramp0 clip\n"
           "seg 64,19 64,37 w1 ramp0 clip\n"
           "seg 14,58 114,58 w1 dim\n"
           "seg 14,58 14,63 w1 dim\n"
           "text 14,65 \"0\" small center top dim\n"
           "seg 64,58 64,63 w1 dim\n"
           "text 64,65 \"2\" small center top dim\n"
           "seg 114,58 114,63 w1 dim\n"
           "text 114,65 \"4\" small center top dim\n"
           "text 64,81 \"v\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,28 14,28 w1 dim\n"
           "text 6,28 \"p\" small right middle dim\n"
           "seg 9,48 14,48 w1 dim\n"
           "text 6,48 \"q\" small right middle dim\n"
           "text 130,18 \"Distinct of a\" text left top text\n"
           "rect 130,36 140,42.3 ramp1\n"
           "rect 130,42.3 140,48.5 ramp0.9\n"
           "rect 130,48.5 140,54.8 ramp0.8\n"
           "rect 130,54.8 140,61 ramp0.8\n"
           "rect 130,61 140,67.3 ramp0.7\n"
           "rect 130,67.3 140,73.5 ramp0.7\n"
           "rect 130,73.5 140,79.8 ramp0.6\n"
           "rect 130,79.8 140,86 ramp0.5\n"
           "rect 130,86 140,92.3 ramp0.5\n"
           "rect 130,92.3 140,98.5 ramp0.4\n"
           "rect 130,98.5 140,104.8 ramp0.3\n"
           "rect 130,104.8 140,111 ramp0.3\n"
           "rect 130,111 140,117.3 ramp0.2\n"
           "rect 130,117.3 140,123.5 ramp0.2\n"
           "rect 130,123.5 140,129.8 ramp0.1\n"
           "rect 130,129.8 140,136 ramp0\n"
           "text 144,36 \"2\" small left top dim\n"
           "text 144,136 \"1\" small left bottom dim\n"
           "text 0,0 \"a\" text left top text\n"
           "hit box 36,16 42,40 item 3 \"a: p | v: 1 | Distinct of a: 1\"\n"
           "hit box 111,36 117,60 item 4 \"a: q | v: 4 | Distinct of a: 1\"\n"
           "hit box 61,16 67,40 item 5 \"a: p | v: 2 | Distinct of a: 1\"\n");
    Str stacked = R"({"data": {"values": [
        {"m": "Jan", "k": "a", "v": 3}, {"m": "Jan", "k": "b", "v": 4},
        {"m": "Feb", "k": "a", "v": 2}, {"m": "Feb", "k": "b", "v": 6},
        {"m": "Feb", "k": "a", "v": 1}]},
      "mark": "bar", "width": 120, "height": 100,
      "encoding": {"x": {"field": "m", "type": "ordinal", "sort": ["Jan", "Feb"]},
                   "y": {"aggregate": "sum", "field": "v", "type": "quantitative"},
                   "color": {"field": "k", "type": "nominal"}}})";
    expect(t, "scene stacked bar", chartscenestr(&a, stacked, 400),
           "chart 176x155 plot 20,18 140,118\n"
           "name \"Bar chart of Sum of v by m and k\"\n"
           "seg 20,118 140,118 w1 rule\n"
           "seg 20,68 140,68 w1 rule\n"
           "seg 20,18 140,18 w1 rule\n"
           "rect 23,88 77,118 s0 clip\n"
           "rect 23,48 77,88 s1 clip\n"
           "rect 83,88 137,118 s0 clip\n"
           "rect 83,28 137,88 s1 clip\n"
           "seg 20,118 140,118 w1 dim\n"
           "seg 50,118 50,123 w1 dim\n"
           "text 50,125 \"Jan\" small center top dim\n"
           "seg 110,118 110,123 w1 dim\n"
           "text 110,125 \"Feb\" small center top dim\n"
           "text 80,141 \"m\" text center top text\n"
           "seg 20,18 20,118 w1 dim\n"
           "seg 15,118 20,118 w1 dim\n"
           "text 12,118 \"0\" small right middle dim\n"
           "seg 15,68 20,68 w1 dim\n"
           "text 12,68 \"5\" small right middle dim\n"
           "seg 15,18 20,18 w1 dim\n"
           "text 12,18 \"10\" small right middle dim\n"
           "text 156,18 \"k\" text left top text\n"
           "rect 156,37 166,47 s0\n"
           "text 170,42 \"a\" small left middle dim\n"
           "rect 156,53 166,63 s1\n"
           "text 170,58 \"b\" small left middle dim\n"
           "text 0,0 \"Sum of v\" text left top text\n"
           "hit box 23,88 77,118 item 3 \"m: Jan | Sum of v: 3 | k: a\"\n"
           "hit box 23,48 77,88 item 4 \"m: Jan | Sum of v: 4 | k: b\"\n"
           "hit box 83,88 137,118 item 5 \"m: Feb | Sum of v: 3 | k: a\"\n"
           "hit box 83,28 137,88 item 6 \"m: Feb | Sum of v: 6 | k: b\"\n");
    Str grouped = R"({"data": {"values": [
        {"c": "x", "g": "a", "v": 3}, {"c": "x", "g": "b", "v": -2},
        {"c": "y", "g": "a", "v": 5}, {"c": "y", "g": "b", "v": 1}]},
      "mark": "bar", "height": 80,
      "encoding": {"x": {"field": "c"}, "xOffset": {"field": "g"},
                   "y": {"field": "v", "type": "quantitative"},
                   "color": {"field": "g", "legend": {"orient": "bottom"}}}})";
    expect(t, "scene grouped bar", chartscenestr(&a, grouped, 200),
           "chart 200x177 plot 20,18 200,98\n"
           "name \"Bar chart of v by c and g\"\n"
           "seg 20,98 200,98 w1 rule\n"
           "seg 20,58 200,58 w1 rule\n"
           "seg 20,18 200,18 w1 rule\n"
           "rect 24.5,34 65,58 s0 clip\n"
           "rect 65,58 105.5,74 s1 clip\n"
           "rect 114.5,18 155,58 s0 clip\n"
           "rect 155,50 195.5,58 s1 clip\n"
           "seg 20,98 200,98 w1 dim\n"
           "seg 65,98 65,103 w1 dim\n"
           "text 65,105 \"x\" small center top dim\n"
           "seg 155,98 155,103 w1 dim\n"
           "text 155,105 \"y\" small center top dim\n"
           "text 110,121 \"c\" text center top text\n"
           "seg 20,18 20,98 w1 dim\n"
           "seg 15,98 20,98 w1 dim\n"
           "text 12,98 \"-5\" small right middle dim\n"
           "seg 15,58 20,58 w1 dim\n"
           "text 12,58 \"0\" small right middle dim\n"
           "seg 15,18 20,18 w1 dim\n"
           "text 12,18 \"5\" small right middle dim\n"
           "text 20,143 \"g\" text left top text\n"
           "rect 20,162 30,172 s0\n"
           "text 34,167 \"a\" small left middle dim\n"
           "rect 52,162 62,172 s1\n"
           "text 66,167 \"b\" small left middle dim\n"
           "text 0,0 \"v\" text left top text\n"
           "hit box 24.5,34 65,58 item 3 \"c: x | v: 3 | g: a\"\n"
           "hit box 65,58 105.5,74 item 4 \"c: x | v: -2 | g: b\"\n"
           "hit box 114.5,18 155,58 item 5 \"c: y | v: 5 | g: a\"\n"
           "hit box 155,50 195.5,58 item 6 \"c: y | v: 1 | g: b\"\n");
    Str lines = R"({"title": "Prices", "data": {"values": [
        {"d": "2020-01-01", "s": "A", "p": 1}, {"d": "2020-03-01", "s": "A", "p": 3},
        {"d": "2020-02-01", "s": "A", "p": 2}, {"d": "2020-01-01", "s": "B", "p": 2.5},
        {"d": "2020-02-01", "s": "B", "p": 2}, {"d": "2020-03-01", "s": "B", "p": 1.5}]},
      "mark": {"type": "line", "point": true}, "width": 200, "height": 60,
      "encoding": {"x": {"field": "d", "type": "temporal"},
                   "y": {"field": "p", "type": "quantitative"},
                   "color": {"field": "s", "type": "nominal"}}})";
    expect(t, "scene lines", chartscenestr(&a, lines, 600),
           "chart 250x137 plot 14,40 214,100\n"
           "name \"Prices\"\n"
           "seg 14,40 14,100 w1 rule\n"
           "seg 117.3,40 117.3,100 w1 rule\n"
           "seg 214,40 214,100 w1 rule\n"
           "seg 14,100 214,100 w1 rule\n"
           "seg 14,70 214,70 w1 rule\n"
           "seg 14,40 214,40 w1 rule\n"
           "path 3 14,85 117.3,70 214,55 w2 s0\n"
           "circle 14,85 r3.1 s0\n"
           "circle 117.3,70 r3.1 s0\n"
           "circle 214,55 r3.1 s0\n"
           "path 3 14,62.5 117.3,70 214,77.5 w2 s1\n"
           "circle 14,62.5 r3.1 s1\n"
           "circle 117.3,70 r3.1 s1\n"
           "circle 214,77.5 r3.1 s1\n"
           "seg 14,100 214,100 w1 dim\n"
           "seg 14,100 14,105 w1 dim\n"
           "text 14,107 \"2020\" small center top dim\n"
           "seg 117.3,100 117.3,105 w1 dim\n"
           "text 117.3,107 \"Feb\" small center top dim\n"
           "seg 214,100 214,105 w1 dim\n"
           "text 214,107 \"Mar\" small center top dim\n"
           "text 114,123 \"d\" text center top text\n"
           "seg 14,40 14,100 w1 dim\n"
           "seg 9,100 14,100 w1 dim\n"
           "text 6,100 \"0\" small right middle dim\n"
           "seg 9,70 14,70 w1 dim\n"
           "text 6,70 \"2\" small right middle dim\n"
           "seg 9,40 14,40 w1 dim\n"
           "text 6,40 \"4\" small right middle dim\n"
           "text 230,40 \"s\" text left top text\n"
           "seg 230,64 240,64 w2 s0\n"
           "text 244,64 \"A\" small left middle dim\n"
           "seg 230,80 240,80 w2 s1\n"
           "text 244,80 \"B\" small left middle dim\n"
           "text 0,0 \"Prices\" bold left top text\n"
           "text 0,22 \"p\" text left top text\n"
           "hit point 14,85 item 7 \"d: Jan 01, 2020 | p: 1 | s: A\"\n"
           "hit point 117.3,70 item 8 \"d: Feb 01, 2020 | p: 2 | s: A\"\n"
           "hit point 214,55 item 9 \"d: Mar 01, 2020 | p: 3 | s: A\"\n"
           "hit point 14,62.5 item 11 \"d: Jan 01, 2020 | p: 2.5 | s: B\"\n"
           "hit point 117.3,70 item 12 \"d: Feb 01, 2020 | p: 2 | s: B\"\n"
           "hit point 214,77.5 item 13 \"d: Mar 01, 2020 | p: 1.5 | s: B\"\n");
    Str scatter = R"({"data": {"values": [
        {"a": 1.5, "b": 1200}, {"a": 3, "b": 3400}, {"a": 2.25, "b": 800}]},
      "mark": "point", "width": 160, "height": 80,
      "encoding": {"x": {"field": "a", "type": "quantitative", "scale": {"zero": false}},
                   "y": {"field": "b", "type": "quantitative", "axis": {"title": "Bees"}}}})";
    expect(t, "scene scatter", chartscenestr(&a, scatter, 600),
           "chart 198x135 plot 38,18 198,98\n"
           "name \"Scatter plot of Bees by a\"\n"
           "seg 38,18 38,98 w1 rule\n"
           "seg 118,18 118,98 w1 rule\n"
           "seg 198,18 198,98 w1 rule\n"
           "seg 38,98 198,98 w1 rule\n"
           "seg 38,58 198,58 w1 rule\n"
           "seg 38,18 198,18 w1 rule\n"
           "circle 78,74 r3.1 w2 s0@0.7\n"
           "circle 198,30 r3.1 w2 s0@0.7\n"
           "circle 138,82 r3.1 w2 s0@0.7\n"
           "seg 38,98 198,98 w1 dim\n"
           "seg 38,98 38,103 w1 dim\n"
           "text 38,105 \"1\" small center top dim\n"
           "seg 118,98 118,103 w1 dim\n"
           "text 118,105 \"2\" small center top dim\n"
           "seg 198,98 198,103 w1 dim\n"
           "text 198,105 \"3\" small right top dim\n"
           "text 118,121 \"a\" text center top text\n"
           "seg 38,18 38,98 w1 dim\n"
           "seg 33,98 38,98 w1 dim\n"
           "text 30,98 \"0\" small right middle dim\n"
           "seg 33,58 38,58 w1 dim\n"
           "text 30,58 \"2,000\" small right middle dim\n"
           "seg 33,18 38,18 w1 dim\n"
           "text 30,18 \"4,000\" small right middle dim\n"
           "text 0,0 \"Bees\" text left top text\n"
           "hit point 78,74 item 6 \"a: 1.5 | b: 1,200\"\n"
           "hit point 198,30 item 7 \"a: 3 | b: 3,400\"\n"
           "hit point 138,82 item 8 \"a: 2.25 | b: 800\"\n");
    Str area = R"({"data": {"values": [
        {"x": 0, "y": 1, "c": "p"}, {"x": 1, "y": 3, "c": "p"}, {"x": 2, "y": 2, "c": "p"},
        {"x": 0, "y": 2, "c": "q"}, {"x": 1, "y": 1, "c": "q"}, {"x": 2, "y": 2, "c": "q"}]},
      "mark": {"type": "area", "interpolate": "step-after"}, "width": 100, "height": 50,
      "encoding": {"x": {"field": "x", "type": "quantitative"},
                   "y": {"field": "y", "type": "quantitative"},
                   "color": {"field": "c"}}})";
    expect(t, "scene area", chartscenestr(&a, area, 600),
           "chart 150x105 plot 14,18 114,68\n"
           "name \"Area chart of y by x and c\"\n"
           "seg 14,18 14,68 w1 rule\n"
           "seg 64,18 64,68 w1 rule\n"
           "seg 114,18 114,68 w1 rule\n"
           "seg 14,68 114,68 w1 rule\n"
           "seg 14,43 114,43 w1 rule\n"
           "seg 14,18 114,18 w1 rule\n"
           "fill 10 14,55.5 64,55.5 64,30.5 114,30.5 114,43 114,68 114,68 64,68 64,68 14,68 s0 clip\n"
           "fill 10 14,30.5 64,30.5 64,18 114,18 114,18 114,43 114,30.5 64,30.5 64,55.5 14,55.5 s1 clip\n"
           "seg 14,68 114,68 w1 dim\n"
           "seg 14,68 14,73 w1 dim\n"
           "text 14,75 \"0\" small center top dim\n"
           "seg 64,68 64,73 w1 dim\n"
           "text 64,75 \"1\" small center top dim\n"
           "seg 114,68 114,73 w1 dim\n"
           "text 114,75 \"2\" small center top dim\n"
           "text 64,91 \"x\" text center top text\n"
           "seg 14,18 14,68 w1 dim\n"
           "seg 9,68 14,68 w1 dim\n"
           "text 6,68 \"0\" small right middle dim\n"
           "seg 9,43 14,43 w1 dim\n"
           "text 6,43 \"2\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"4\" small right middle dim\n"
           "text 130,18 \"c\" text left top text\n"
           "rect 130,37 140,47 s0\n"
           "text 144,42 \"p\" small left middle dim\n"
           "rect 130,53 140,63 s1\n"
           "text 144,58 \"q\" small left middle dim\n"
           "text 0,0 \"y\" text left top text\n"
           "hit point 14,55.5 item -1 \"x: 0 | y: 1 | c: p\"\n"
           "hit point 64,30.5 item -1 \"x: 1 | y: 3 | c: p\"\n"
           "hit point 114,43 item -1 \"x: 2 | y: 2 | c: p\"\n"
           "hit point 14,30.5 item -1 \"x: 0 | y: 2 | c: q\"\n"
           "hit point 64,18 item -1 \"x: 1 | y: 1 | c: q\"\n"
           "hit point 114,18 item -1 \"x: 2 | y: 2 | c: q\"\n");

    {
        // Bars: inside a box picks it; off every box, nothing
        ChartScene s = chartscened(&a, bar, 300);
        expect(t, "pick bar", istr(&a, chartpick(&s, 60, 200, 1)), "0");
        expect(t, "pick bar west", istr(&a, chartpick(&s, 250, 20, 1)), "1");
        expect(t, "pick bar gap", istr(&a, chartpick(&s, 113, 290, 1)), "-1");
        expect(t, "pick bar outside", istr(&a, chartpick(&s, -5, -5, 1)), "-1");

        // Lines: the nearest point within 12 units, scaled by unit
        s = chartscened(&a, lines, 600);
        expect(t, "pick line near", istr(&a, chartpick(&s, 20, 90, 1)), "0");
        expect(t, "pick line nearest", istr(&a, chartpick(&s, 214, 60, 1)), "2");
        expect(t, "pick line far", istr(&a, chartpick(&s, 40, 85, 1)), "-1");
        s = chartscened(&a, lines, 600, {}, 2);
        f32 x = s.hits[0].x0 + 20;
        expect(t, "pick line unit", istr(&a, chartpick(&s, x, s.hits[0].y0, 2)), "0");
        expect(t, "pick line unit far", istr(&a, chartpick(&s, x, s.hits[0].y0, 1)), "-1");

        // A box drawn over a point wins over it
        Str both = R"({"data": {"values": [{"c": "a", "v": 2}]}, "width": 100, "height": 50,
          "layer": [{"mark": "point", "encoding": {"x": {"field": "c"}, "y": {"field": "v", "type": "quantitative"}}},
                    {"mark": "bar", "encoding": {"x": {"field": "c"}, "y": {"field": "v", "type": "quantitative"}}}]})";
        s = chartscened(&a, both, 300);
        expect(t, "pick box over point",
               istr(&a, s.nhits*10 + chartpick(&s, s.hits[0].x0, s.hits[0].y0, 1)), "21");
    }

    {
        // The height reserved before the data loads matches the scene's,
        // but for a height by steps or a legend taller than the plot
        ChartMeasure m = chartfixed();
        Str          w = {};
        struct { Str spec; f32 width; } cases[] = {
            {bar, 300}, {stacked, 400}, {grouped, 200}, {lines, 600}, {scatter, 600},
            {area, 600}, {misc, 300}, {bins, 300}, {units, 300},
        };
        b32 same = 1;
        for (i32 i = 0; i < countof(cases); i++) {
            Arena      scratch = carve(&a, 1<<20);
            ChartSpec *s       = chartparse(&a, scratch, cases[i].spec, 1, &w);
            f32        h       = chartheight(s, cases[i].width, 1, &m);
            ChartScene c       = chartscened(&a, cases[i].spec, cases[i].width);
            if (h != c.h) {
                expect(t, "height", istr(&a, (i64)h), istr(&a, (i64)c.h));
                same = 0;
            }
        }
        expect(t, "height matches scene", istr(&a, same), "1");
    }

    {
        // Reasons: too many marks, and none
        Buf b(&a, 1<<20);
        print(&b, "{\"data\": {\"values\": [");
        for (i32 i = 0; i < 12345; i++) {
            if (i) print(&b, ",");
            print(&b, "{\"x\":");
            print(&b, (i64)i);
            print(&b, "}");
        }
        print(&b, "]}, \"mark\": \"point\", \"encoding\": {\"x\": {\"field\": \"x\", \"type\": \"quantitative\"}}}");
        Str many = finish(&b);
        expect(t, "reason marks", chartscenestr(&a, many, 300), "not drawn: 12,345 marks, past 10,000\n");
        Str none = R"({"data": {"values": [{"x": 1}]}, "transform": [{"filter": {"field": "x", "gt": 5}}],
          "mark": "bar", "encoding": {"x": {"field": "x", "type": "quantitative"}}})";
        expect(t, "reason no data", chartscenestr(&a, none, 300), "not drawn: no data\n");
        Str agg = R"({"data": {"values": [{"x": 1}, {"x": 2}]}, "mark": "bar",
          "encoding": {"y": {"aggregate": "count"}}})";
        ChartScene s = chartscened(&a, agg, 300);
        expect(t, "reason none aggregates", istr(&a, s.nhits), "1");
    }

}

// Scenes of the rest of the subset: bins, rects, arcs, layers, time
// units and folds
static void test_chartscene2(Test *t)
{
    Arena a = t->perm;
    Str hist = R"({"data": {"url": "h.csv"}, "mark": "bar", "width": 120, "height": 50,
      "encoding": {"x": {"field": "v", "bin": {"maxbins": 5}}, "y": {"aggregate": "count"}}})";
    expect(t, "scene histogram", chartscenestr(&a, hist, 300, "v\n0\n1\n3\n4\n4\n7\n10\n"),
           "chart 134x105 plot 14,18 134,68\n"
           "name \"Bar chart of Count of Records by v (binned)\"\n"
           "seg 14,18 14,68 w1 rule\n"
           "seg 134,18 134,68 w1 rule\n"
           "seg 14,68 134,68 w1 rule\n"
           "seg 14,43 134,43 w1 rule\n"
           "seg 14,18 134,18 w1 rule\n"
           "rect 14,18 37,68 s0 clip\n"
           "rect 38,43 61,68 s0 clip\n"
           "rect 62,18 85,68 s0 clip\n"
           "rect 86,43 109,68 s0 clip\n"
           "rect 110,43 133,68 s0 clip\n"
           "seg 14,68 134,68 w1 dim\n"
           "seg 14,68 14,73 w1 dim\n"
           "text 14,75 \"0\" small center top dim\n"
           "seg 134,68 134,73 w1 dim\n"
           "text 134,75 \"10\" small right top dim\n"
           "text 74,91 \"v (binned)\" text center top text\n"
           "seg 14,18 14,68 w1 dim\n"
           "seg 9,68 14,68 w1 dim\n"
           "text 6,68 \"0\" small right middle dim\n"
           "seg 9,43 14,43 w1 dim\n"
           "text 6,43 \"1\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"2\" small right middle dim\n"
           "text 0,0 \"Count of Records\" text left top text\n"
           "hit box 14,18 37,68 item 5 \"v (binned): 0 – 2 | Count of Records: 2\"\n"
           "hit box 38,43 61,68 item 6 \"v (binned): 2 – 4 | Count of Records: 1\"\n"
           "hit box 62,18 85,68 item 7 \"v (binned): 4 – 6 | Count of Records: 2\"\n"
           "hit box 86,43 109,68 item 8 \"v (binned): 6 – 8 | Count of Records: 1\"\n"
           "hit box 110,43 133,68 item 9 \"v (binned): 8 – 10 | Count of Records: 1\"\n");
    Str heat = R"({"data": {"values": [
        {"a": "p", "b": "u", "v": 1}, {"a": "q", "b": "u", "v": 4},
        {"a": "p", "b": "w", "v": 2}, {"a": "q", "b": "w", "v": 3}, {"a": "q", "b": "w", "v": 1}]},
      "mark": "rect", "width": 80, "height": 40,
      "encoding": {"x": {"field": "a", "type": "ordinal"}, "y": {"field": "b", "type": "nominal"},
                   "color": {"field": "v", "aggregate": "sum", "type": "quantitative"}}})";
    expect(t, "scene heatmap", chartscenestr(&a, heat, 300),
           "chart 158x136 plot 14,18 94,58\n"
           "name \"Heatmap of b by a and Sum of v\"\n"
           "rect 14,18 54,38 ramp0 clip\n"
           "rect 54,18 94,38 ramp1 clip\n"
           "rect 14,38 54,58 ramp0.3 clip\n"
           "rect 54,38 94,58 ramp1 clip\n"
           "seg 14,58 94,58 w1 dim\n"
           "seg 34,58 34,63 w1 dim\n"
           "text 34,65 \"p\" small center top dim\n"
           "seg 74,58 74,63 w1 dim\n"
           "text 74,65 \"q\" small center top dim\n"
           "text 54,81 \"a\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,28 14,28 w1 dim\n"
           "text 6,28 \"u\" small right middle dim\n"
           "seg 9,48 14,48 w1 dim\n"
           "text 6,48 \"w\" small right middle dim\n"
           "text 110,18 \"Sum of v\" text left top text\n"
           "rect 110,36 120,42.3 ramp1\n"
           "rect 110,42.3 120,48.5 ramp0.9\n"
           "rect 110,48.5 120,54.8 ramp0.8\n"
           "rect 110,54.8 120,61 ramp0.8\n"
           "rect 110,61 120,67.3 ramp0.7\n"
           "rect 110,67.3 120,73.5 ramp0.7\n"
           "rect 110,73.5 120,79.8 ramp0.6\n"
           "rect 110,79.8 120,86 ramp0.5\n"
           "rect 110,86 120,92.3 ramp0.5\n"
           "rect 110,92.3 120,98.5 ramp0.4\n"
           "rect 110,98.5 120,104.8 ramp0.3\n"
           "rect 110,104.8 120,111 ramp0.3\n"
           "rect 110,111 120,117.3 ramp0.2\n"
           "rect 110,117.3 120,123.5 ramp0.2\n"
           "rect 110,123.5 120,129.8 ramp0.1\n"
           "rect 110,129.8 120,136 ramp0\n"
           "text 124,36 \"4\" small left top dim\n"
           "text 124,136 \"1\" small left bottom dim\n"
           "text 0,0 \"b\" text left top text\n"
           "hit box 14,18 54,38 item 0 \"a: p | b: u | Sum of v: 1\"\n"
           "hit box 54,18 94,38 item 1 \"a: q | b: u | Sum of v: 4\"\n"
           "hit box 14,38 54,58 item 2 \"a: p | b: w | Sum of v: 2\"\n"
           "hit box 54,38 94,58 item 3 \"a: q | b: w | Sum of v: 4\"\n");
    Str donut = R"({"data": {"values": [{"c": "a", "n": 1}, {"c": "b", "n": 2}, {"c": "c", "n": 1}]},
      "height": 100,
      "encoding": {"theta": {"field": "n", "type": "quantitative", "stack": true},
                   "color": {"field": "c", "type": "nominal"}},
      "layer": [{"mark": {"type": "arc", "innerRadius": 20}},
                {"mark": {"type": "text", "radius": 45},
                 "encoding": {"text": {"field": "c"}, "color": {"value": "black"}}}]})";
    expect(t, "scene donut", chartscenestr(&a, donut, 300),
           "chart 136x100 plot 0,0 100,100\n"
           "name \"Donut chart of n by c\"\n"
           "arc 50,50 r20-50 a0-1.6 s0 clip\n"
           "arc 50,50 r20-50 a1.6-4.7 s1 clip\n"
           "arc 50,50 r20-50 a4.7-6.3 s2 clip\n"
           "text 81.8,18.2 \"a\" small center middle #000000 clip\n"
           "text 50,94 \"b\" small center middle #000000 clip\n"
           "text 18.2,18.2 \"c\" small center middle #000000 clip\n"
           "text 116,0 \"c\" text left top text\n"
           "rect 116,19 126,29 s0\n"
           "text 130,24 \"a\" small left middle dim\n"
           "rect 116,35 126,45 s1\n"
           "text 130,40 \"b\" small left middle dim\n"
           "rect 116,51 126,61 s2\n"
           "text 130,56 \"c\" small left middle dim\n"
           "hit arc 50,50 r20-50 a0-1.6 item 0 \"c: a | n: 1\"\n"
           "hit arc 50,50 r20-50 a1.6-4.7 item 1 \"c: b | n: 2\"\n"
           "hit arc 50,50 r20-50 a4.7-6.3 item 2 \"c: c | n: 1\"\n"
           "hit box 78.8,12.2 84.8,24.2 item 3 \"n: 1 | c: a\"\n"
           "hit box 47,88 53,100 item 4 \"n: 2 | c: b\"\n"
           "hit box 15.2,12.2 21.2,24.2 item 5 \"n: 1 | c: c\"\n");
    Str bartext = R"({"data": {"values": [{"k": "a", "v": 3}, {"k": "b", "v": 5}]},
      "width": 80, "height": 50,
      "encoding": {"x": {"field": "k", "type": "nominal"}, "y": {"field": "v", "type": "quantitative"}},
      "layer": [{"mark": "bar"},
                {"mark": {"type": "text", "baseline": "bottom", "dy": -2},
                 "encoding": {"text": {"field": "v"}}}]})";
    expect(t, "scene bar and text", chartscenestr(&a, bartext, 300),
           "chart 94x105 plot 14,18 94,68\n"
           "name \"Bar chart of v by k\"\n"
           "seg 14,68 94,68 w1 rule\n"
           "seg 14,51.3 94,51.3 w1 rule\n"
           "seg 14,34.7 94,34.7 w1 rule\n"
           "seg 14,18 94,18 w1 rule\n"
           "rect 16,43 52,68 s0 clip\n"
           "rect 56,26.3 92,68 s0 clip\n"
           "text 34,41 \"3\" small center bottom text clip\n"
           "text 74,24.3 \"5\" small center bottom text clip\n"
           "seg 14,68 94,68 w1 dim\n"
           "seg 34,68 34,73 w1 dim\n"
           "text 34,75 \"a\" small center top dim\n"
           "seg 74,68 74,73 w1 dim\n"
           "text 74,75 \"b\" small center top dim\n"
           "text 54,91 \"k\" text center top text\n"
           "seg 14,18 14,68 w1 dim\n"
           "seg 9,68 14,68 w1 dim\n"
           "text 6,68 \"0\" small right middle dim\n"
           "seg 9,51.3 14,51.3 w1 dim\n"
           "text 6,51.3 \"2\" small right middle dim\n"
           "seg 9,34.7 14,34.7 w1 dim\n"
           "text 6,34.7 \"4\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"6\" small right middle dim\n"
           "text 0,0 \"v\" text left top text\n"
           "hit box 16,43 52,68 item 4 \"k: a | v: 3\"\n"
           "hit box 56,26.3 92,68 item 5 \"k: b | v: 5\"\n"
           "hit box 31,29 37,41 item 6 \"k: a | v: 3\"\n"
           "hit box 71,12.3 77,24.3 item 7 \"k: b | v: 5\"\n");
    Str month = R"({"data": {"values": [
        {"d": "2020-01-05", "v": 1}, {"d": "2021-01-20", "v": 3},
        {"d": "2020-02-10", "v": 2}, {"d": "2020-04-01", "v": 5}]},
      "mark": "line", "width": 120, "height": 40,
      "encoding": {"x": {"field": "d", "timeUnit": "utcmonth", "type": "temporal"},
                   "y": {"field": "v", "aggregate": "mean"}}})";
    expect(t, "scene time unit", chartscenestr(&a, month, 300),
           "chart 134x95 plot 14,18 134,58\n"
           "name \"Line chart of Mean of v by d (month)\"\n"
           "seg 14,18 14,58 w1 rule\n"
           "seg 54.9,18 54.9,58 w1 rule\n"
           "seg 93.1,18 93.1,58 w1 rule\n"
           "seg 134,18 134,58 w1 rule\n"
           "seg 14,58 134,58 w1 rule\n"
           "seg 14,44.7 134,44.7 w1 rule\n"
           "seg 14,31.3 134,31.3 w1 rule\n"
           "seg 14,18 134,18 w1 rule\n"
           "path 3 14,44.7 54.9,44.7 134,24.7 w2 s0\n"
           "seg 14,58 134,58 w1 dim\n"
           "seg 14,58 14,63 w1 dim\n"
           "text 14,65 \"Jan\" small center top dim\n"
           "seg 54.9,58 54.9,63 w1 dim\n"
           "text 54.9,65 \"Feb\" small center top dim\n"
           "seg 93.1,58 93.1,63 w1 dim\n"
           "text 93.1,65 \"Mar\" small center top dim\n"
           "seg 134,58 134,63 w1 dim\n"
           "text 134,65 \"Apr\" small right top dim\n"
           "text 74,81 \"d (month)\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,58 14,58 w1 dim\n"
           "text 6,58 \"0\" small right middle dim\n"
           "seg 9,44.7 14,44.7 w1 dim\n"
           "seg 9,31.3 14,31.3 w1 dim\n"
           "text 6,31.3 \"4\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 0,0 \"Mean of v\" text left top text\n"
           "hit point 14,44.7 item -1 \"d (month): Jan | Mean of v: 2\"\n"
           "hit point 54.9,44.7 item -1 \"d (month): Feb | Mean of v: 2\"\n"
           "hit point 134,24.7 item -1 \"d (month): Apr | Mean of v: 5\"\n");
    Str fold = R"({"data": {"values": [{"t": "x", "a": 1, "b": 2}, {"t": "y", "a": 3, "b": 1}]},
      "transform": [{"fold": ["a", "b"], "as": ["kind", "n"]}],
      "mark": "bar", "width": 80, "height": 40,
      "encoding": {"x": {"field": "t", "type": "nominal"}, "y": {"field": "n", "type": "quantitative"},
                   "color": {"field": "kind", "type": "nominal"}}})";
    expect(t, "scene fold", chartscenestr(&a, fold, 300),
           "chart 134x95 plot 14,18 94,58\n"
           "name \"Bar chart of n by t and kind\"\n"
           "seg 14,58 94,58 w1 rule\n"
           "seg 14,38 94,38 w1 rule\n"
           "seg 14,18 94,18 w1 rule\n"
           "rect 16,48 52,58 s0 clip\n"
           "rect 16,28 52,48 s1 clip\n"
           "rect 56,28 92,58 s0 clip\n"
           "rect 56,18 92,28 s1 clip\n"
           "seg 14,58 94,58 w1 dim\n"
           "seg 34,58 34,63 w1 dim\n"
           "text 34,65 \"x\" small center top dim\n"
           "seg 74,58 74,63 w1 dim\n"
           "text 74,65 \"y\" small center top dim\n"
           "text 54,81 \"t\" text center top text\n"
           "seg 14,18 14,58 w1 dim\n"
           "seg 9,58 14,58 w1 dim\n"
           "text 6,58 \"0\" small right middle dim\n"
           "seg 9,38 14,38 w1 dim\n"
           "text 6,38 \"2\" small right middle dim\n"
           "seg 9,18 14,18 w1 dim\n"
           "text 6,18 \"4\" small right middle dim\n"
           "text 110,18 \"kind\" text left top text\n"
           "rect 110,37 120,47 s0\n"
           "text 124,42 \"a\" small left middle dim\n"
           "rect 110,53 120,63 s1\n"
           "text 124,58 \"b\" small left middle dim\n"
           "text 0,0 \"n\" text left top text\n"
           "hit box 16,48 52,58 item 3 \"t: x | n: 1 | kind: a\"\n"
           "hit box 16,28 52,48 item 4 \"t: x | n: 2 | kind: b\"\n"
           "hit box 56,28 92,58 item 5 \"t: y | n: 3 | kind: a\"\n"
           "hit box 56,18 92,28 item 6 \"t: y | n: 1 | kind: b\"\n");

    {
        // Arcs pick by radius and angle, from 12 o'clock clockwise
        ChartScene s = chartscened(&a, donut, 300);
        expect(t, "pick arc top", istr(&a, chartpick(&s, 52, 5, 1)), "0");
        expect(t, "pick arc right", istr(&a, chartpick(&s, 95, 52, 1)), "1");
        expect(t, "pick arc left", istr(&a, chartpick(&s, 5, 48, 1)), "2");
        expect(t, "pick arc hole", istr(&a, chartpick(&s, 50, 50, 1)), "-1");
        expect(t, "pick arc outside", istr(&a, chartpick(&s, 99, 99, 1)), "-1");
    }

    {
        // Ribbons pick by where they are at a place: here one 40 high, and one
        // over it that is 1 high but picks as if it were 3, and a bar at the
        // end of both
        ChartPt   thick[] = {{10, 10}, {90, 10}};
        ChartPt   thin[]  = {{10, 80}, {50, 40}, {60, 40}, {90, 0}};
        ChartItem items[3] = {};
        ChartHit  hits[3]  = {};
        items[0].kind = items[1].kind = CI_BAND;
        items[0].pts  = thick;
        items[0].npts = countof(thick);
        items[0].r1   = 40;
        items[1].pts  = thin;
        items[1].npts = countof(thin);
        items[1].r1   = 1;
        hits[0].kind = hits[1].kind = CH_BAND;
        hits[1].item = 1;
        hits[2] = {CH_BOX, 90, 0, 100, 50, 0, 0, 0, 0, 2, {}};
        ChartScene s = {};
        s.items = items;
        s.len   = countof(items);
        s.hits  = hits;
        s.nhits = countof(hits);
        s.w     = s.px1 = 200;
        s.h     = s.py1 = 200;
        static struct { f32 x, y, unit; Str want; } const spots[] = {
            {30, 30, 1, "0"},  {55, 40.5f, 1, "1"}, {55, 41.9f, 1, "1"}, {55, 42.2f, 1, "0"},
            {55, 39.1f, 1, "1"}, {55, 38.8f, 1, "0"}, {30, 60.5f, 1, "1"}, {30, 63.9f, 1, "1"},
            {30, 64.1f, 1, "-1"}, {75, 20.5f, 1, "1"}, {75, 10.1f, 1, "0"}, {30, 52.9f, 1, "0"},
            {30, 53.1f, 1, "-1"}, {8, 30, 1, "0"}, {6, 30, 1, "-1"}, {6, 30, 2, "0"},
            {55, 43.4f, 2, "1"}, {55, 43.6f, 2, "0"}, {95, 30, 1, "2"}, {90, 0.5f, 1, "2"},
        };
        for (iz i = 0; i < countof(spots); i++) {
            Arena one = a;
            expect(t, concat(&one, "pick ribbon ", istr(&one, i)),
                   istr(&one, chartpick(&s, spots[i].x, spots[i].y, spots[i].unit)), spots[i].want);
        }
        Buf b(&a, 64);
        for (i32 i = 0; i <= 8; i++) {  // level, in an S, level, in another
            printfloat(&b, chartbandy(items + 1, 10.0*i + 5), 1);
            putbyte(&b, ' ');
        }
        expect(t, "ribbon's top", finish(&b), "80 78.3 67.3 52.7 41.7 40 37 20 3 ");

        // Thin ones side by side, on a thick one: each where it is, and where
        // none is, the nearer
        ChartPt tops[][2] = {{{10, 12}, {90, 12}}, {{10, 10.8f}, {90, 10.8f}}, {{10, 10}, {90, 10}}};
        f32     high[]    = {40, 1.2f, 0.8f};
        for (i32 i = 0; i < countof(tops); i++) {
            items[i] = {};
            items[i].kind = CI_BAND;
            items[i].pts  = tops[i];
            items[i].npts = countof(tops[i]);
            items[i].r1   = high[i];
            hits[i] = {};
            hits[i].kind = CH_BAND;
            hits[i].item = i;
        }
        static struct { f32 y; Str want; } const rows[] = {
            {6.9f, "-1"}, {8.8f, "2"}, {10.1f, "2"}, {10.7f, "2"}, {10.9f, "1"}, {11.4f, "1"},
            {11.9f, "1"}, {12.5f, "1"}, {12.8f, "1"}, {13, "0"}, {30, "0"},
        };
        for (iz i = 0; i < countof(rows); i++) {
            Arena one = a;
            expect(t, concat(&one, "pick thin ribbon ", istr(&one, i)),
                   istr(&one, chartpick(&s, 50, rows[i].y, 1)), rows[i].want);
        }
    }

    {
        // The height reserved before the data loads matches the scene's
        ChartMeasure m = chartfixed();
        Str          w = {};
        Str cases[] = {donut, bartext, month, fold};
        b32 same = 1;
        for (i32 i = 0; i < countof(cases); i++) {
            Arena      scratch = carve(&a, 1<<20);
            ChartSpec *s       = chartparse(&a, scratch, cases[i], 1, &w);
            f32        h       = chartheight(s, 300, 1, &m);
            ChartScene c       = chartscened(&a, cases[i], 300);
            same &= h == c.h;
        }
        expect(t, "height matches scene 2", istr(&a, same), "1");
    }

    {
        // Sines and cosines without libm, to 1e-12, everywhere
        struct { f64 a, sin, cos; } cases[] = {
            {0, 0, 1},
            {0.5235987755982988, 0.5, 0.8660254037844387},
            {2.356194490192345, 0.7071067811865476, -0.7071067811865475},
            {3.141592653589793, 0, -1},
            {-1.0471975511965976, -0.8660254037844386, 0.5},
            {4.71238898038469, -1, 0},
            {5.5, -0.7055403255703919, 0.7086697742912600},
            {100, -0.5063656411097588, 0.8623188722876839},
        };
        b32 ok = 1;
        for (i32 i = 0; i < countof(cases); i++) {
            ChartSinCos r = chartsincos(cases[i].a);
            ok &= __builtin_fabs(r.sin - cases[i].sin) < 1e-12;
            ok &= __builtin_fabs(r.cos - cases[i].cos) < 1e-12;
        }
        expect(t, "sincos", istr(&a, ok), "1");
    }

    {
        // Bins: nice steps, the maximum in the last bin, and a lone value
        Str spec = R"({"data": {"url": "b.csv"}, "mark": "bar",
          "encoding": {"x": {"field": "v", "bin": true}, "y": {"aggregate": "count"}}})";
        struct { Str csv, want; } cases[] = {
            {"v\n0\n100\n",        "0 10 10"},
            {"v\n0.3\n0.9\n",      "0.2 0.1 7"},
            {"v\n-7\n13\n",        "-8 2 11"},
            {"v\n5\n5\n",          "5 1 1"},
            {"v\n1\n1e6\n",        "0 100000 10"},
        };
        for (i32 i = 0; i < countof(cases); i++) {
            Arena       scratch = carve(&a, 1<<20);
            Str         w       = {};
            ChartSpec  *s       = chartparse(&a, scratch, spec, 1, &w);
            ChartTable *tb      = chartload(&a, scratch, s, cases[i].csv, &w);
            ChartRows   rows    = {tb, 0, tb->nrows};
            ChartPL     pl      = {};
            pl.layer = s->layers;
            ChartBin bin = chartbinof(&pl, &rows, CC_X);
            Buf      b(&a, 64);
            printjsonnum(&b, bin.start);
            putbyte(&b, ' ');
            printjsonnum(&b, bin.step);
            putbyte(&b, ' ');
            print(&b, bin.n);
            expect(t, "bins", finish(&b), cases[i].want);
        }
    }

    {
        // Extremes end: ticks far from zero, where k++ can't count, and
        // bins over a span too small for a power of ten
        Str far = R"({"data": {"values": [{"x": 1e20, "y": 1}, {"x": 100000000000000100000, "y": 2}]},
          "mark": "point", "encoding": {"x": {"field": "x", "type": "quantitative", "scale": {"zero": false}},
                                        "y": {"field": "y", "type": "quantitative"}}})";
        ChartScene s = chartscened(&a, far, 300);
        expect(t, "far ticks", istr(&a, s.len>0 && !s.why.data), "1");
        Str tiny = R"({"data": {"values": [{"x": 0}, {"x": 5e-324}, {"x": 1e-310}]},
          "mark": "bar", "encoding": {"x": {"field": "x", "bin": true}, "y": {"aggregate": "count"}}})";
        s = chartscened(&a, tiny, 300);
        expect(t, "tiny bins", istr(&a, s.len>0 && !s.why.data), "1");
        Str times = R"({"data": {"values": [{"t": 8.6e15, "y": 1}, {"t": 8.6000000000001e15, "y": 2}]},
          "mark": "line", "encoding": {"x": {"field": "t", "type": "temporal"},
                                       "y": {"field": "y", "type": "quantitative"}}})";
        s = chartscened(&a, times, 300);
        expect(t, "far times", istr(&a, s.len>0 && !s.why.data), "1");
    }
}

// A spec prepared: its marks, and the x scale's categories, as
// "3 [A B C]"; or the reason it isn't drawn.
static Str chartprepstr(Arena *a, Str spec)
{
    Arena      scratch = carve(a, 1<<22);
    Str        w       = {};
    ChartSpec *s       = chartparse(a, scratch, spec, 1, &w);
    ChartPrep *p       = s ? chartprepare(a, scratch, s, 0, &w) : 0;
    if (!p) {
        return w;
    }
    Buf b(a, 1<<10);
    print(&b, p->nmarks);
    print(&b, " [");
    for (i32 i = 0; i < p->sc[CSC_X].ncats; i++) {
        if (i) print(&b, " ");
        print(&b, p->sc[CSC_X].cats[i]);
    }
    print(&b, "]");
    return finish(&b);
}

// Dates filtered, prepared
static Str chartyears(Arena *a, Str filter)
{
    Buf b(a, 1<<10);
    print(&b, R"({"data": {"values": [{"d": "2004-06-01"}, {"d": "2005-03-01"},
        {"d": "2005-07-01T13:00:00Z"}, {"d": "2007-01-01"}, {"d": "2009-01-01"}]},
      "transform": [{"filter": )");
    print(&b, filter);
    print(&b, R"(}], "mark": "point", "encoding": {"x": {"field": "d", "type": "temporal"}}})");
    return chartprepstr(a, finish(&b));
}

// Preparation: grouping by time units and bins, filters under a time
// unit, and the default op of a sort by a field
static void test_chartprep(Test *t)
{
    Arena a = t->perm;

    // Rows of one month, or one bin, are one group whatever their text
    expect(t, "prep month groups", chartprepstr(&a, R"({"data": {"values": [
        {"d": "2020-01-05", "v": 1}, {"d": "2020-01-20", "v": 3}, {"d": "2021-01-02", "v": 2},
        {"d": "2020-02-01", "v": 5}]}, "mark": "bar",
      "encoding": {"x": {"field": "d", "timeUnit": "month", "type": "ordinal"},
                   "y": {"field": "v", "aggregate": "mean"}}})"), "2 [Jan Feb]");
    expect(t, "prep bin groups", chartprepstr(&a, R"({"data": {"values": [
        {"a": "1", "v": 1}, {"a": "1.2", "v": 3}, {"a": "7", "v": 5}]}, "mark": "bar",
      "encoding": {"x": {"field": "a", "bin": true, "type": "ordinal"},
                   "y": {"aggregate": "count"}}})"), "2 [1 6]");

    // A number below 10,000, or a name, under a single unit is its value
    expect(t, "prep year equal",  chartyears(&a, R"({"field": "d", "timeUnit": "year", "equal": 2005})"), "2 []");
    expect(t, "prep year range",  chartyears(&a, R"({"field": "d", "timeUnit": "year", "range": [2006, 2008]})"), "1 []");
    expect(t, "prep year oneOf",  chartyears(&a, R"({"field": "d", "timeUnit": "year", "oneOf": [2004, 2009]})"), "2 []");
    expect(t, "prep year lt",     chartyears(&a, R"({"field": "d", "timeUnit": "year", "lt": 2005})"), "1 []");
    expect(t, "prep year lte",    chartyears(&a, R"({"field": "d", "timeUnit": "year", "lte": 2005})"), "3 []");
    expect(t, "prep year gt",     chartyears(&a, R"({"field": "d", "timeUnit": "year", "gt": 2007})"), "1 []");
    expect(t, "prep year gte",    chartyears(&a, R"({"field": "d", "timeUnit": "year", "gte": 2007})"), "2 []");
    expect(t, "prep year both",   chartyears(&a, R"({"field": "d", "timeUnit": "year", "gte": {"year": 2005}, "lt": 2009})"), "3 []");
    expect(t, "prep year date",   chartyears(&a, R"({"field": "d", "timeUnit": "year", "equal": "2005-01-01"})"), "2 []");
    expect(t, "prep month num",   chartyears(&a, R"({"field": "d", "timeUnit": "month", "equal": 3})"), "1 []");
    expect(t, "prep month name",  chartyears(&a, R"({"field": "d", "timeUnit": "month", "oneOf": ["Jan", "July"]})"), "3 []");
    expect(t, "prep month past",  chartyears(&a, R"({"field": "d", "timeUnit": "month", "lt": 13})"), "5 []");
    expect(t, "prep date",        chartyears(&a, R"({"field": "d", "timeUnit": "date", "gt": 1})"), "no data");
    expect(t, "prep date one",    chartyears(&a, R"({"field": "d", "timeUnit": "date", "equal": 1})"), "5 []");
    expect(t, "prep day num",     chartyears(&a, R"({"field": "d", "timeUnit": "day", "equal": 2})"), "2 []");
    expect(t, "prep day name",    chartyears(&a, R"({"field": "d", "timeUnit": "day", "equal": "tuesday"})"), "2 []");
    expect(t, "prep hours",       chartyears(&a, R"({"field": "d", "timeUnit": "hours", "gte": 12})"), "1 []");
    expect(t, "prep multi unit",  chartyears(&a, R"({"field": "d", "timeUnit": "yearmonth", "equal": 2005})"), "no data");

    // The parse test's predicates, prepared
    expect(t, "prep predicates", chartprepstr(&a, R"({
        "data": {"values": [{"a": 1, "b": 2, "d": "2020-05-01"}]},
        "transform": [
            {"filter": {"and": [
                {"field": "a", "range": [0, null]},
                {"not": {"field": "a", "oneOf": [5, 6]}},
                {"or": [{"field": "a", "valid": true}, {"field": "a", "equal": "x"}]},
                {"field": "d", "timeUnit": "year", "gte": {"year": 2019}, "lt": 2030}
            ]}},
            {"fold": ["a", "b"], "as": ["k", "v"]}
        ],
        "mark": "bar",
        "encoding": {"x": {"field": "k"}, "y": {"field": "v", "type": "quantitative"}}
    })"), "2 [a b]");

    // A sort by a field without an op: min, but sum for a stacked measure
    Str rows = R"("data": {"values": [{"k": "A", "v": 1, "c": "p"}, {"k": "A", "v": 10, "c": "q"},
        {"k": "B", "v": 5, "c": "p"}]},)";
    Buf b1(&a, 1<<10);
    print(&b1, "{");
    print(&b1, rows);
    print(&b1, R"("mark": "point", "encoding": {"x": {"field": "k", "sort": {"field": "v"}},
        "y": {"field": "v", "type": "quantitative"}}})");
    expect(t, "prep sort min", chartprepstr(&a, finish(&b1)), "3 [A B]");
    Buf b2(&a, 1<<10);
    print(&b2, "{");
    print(&b2, rows);
    print(&b2, R"("mark": "bar", "encoding": {"x": {"field": "k", "sort": {"field": "v"}},
        "y": {"field": "v", "type": "quantitative"}, "color": {"field": "c"}}})");
    expect(t, "prep sort sum", chartprepstr(&a, finish(&b2)), "3 [B A]");
    Buf b3(&a, 1<<10);
    print(&b3, "{");
    print(&b3, rows);
    print(&b3, R"("mark": "bar", "encoding": {"x": {"field": "k", "sort": {"field": "v", "op": "min"}},
        "y": {"field": "v", "type": "quantitative"}, "color": {"field": "c"}}})");
    expect(t, "prep sort op", chartprepstr(&a, finish(&b3)), "3 [A B]");
}

// The unclipped text of a scene that crosses the chart's sides: each as
// "label@x0-x1" with a space after, or "" when all of it lies inside.
static Str chartoutside(Arena *a, Str spec, f32 width)
{
    ChartScene s = chartscened(a, spec, width);
    Buf        b(a, 1<<10);
    if (s.why.data) {
        print(&b, s.why);
        return finish(&b);
    }
    for (iz i = 0; i < s.len; i++) {
        ChartItem *it = s.items + i;
        if (it->kind!=CI_TEXT || it->clip) {
            continue;
        }
        f32 w  = chartfixedwidth(0, it->font, 1, it->text);
        f32 x0 = it->align==CA_LEFT ? it->x0 : it->align==CA_CENTER ? it->x0-w/2 : it->x0-w;
        if (x0<0 || x0+w>s.w) {
            print(&b, it->text);
            print(&b, "@");
            print(&b, (i32)x0);
            print(&b, "-");
            print(&b, (i32)(x0 + w));
            print(&b, " ");
        }
    }
    return finish(&b);
}

// Edge cases from fuzzing: labels at the ends of a discrete x axis, and
// a fold's "as" naming a field twice, a folded field, or the data's
static void test_chartedges(Test *t)
{
    Arena a = t->perm;

    // Centered on a band's or a point's middle, the first and last labels
    // are cut to the room on both sides
    Str point = R"({"data": {"values": [
        {"k": "the first label", "v": 1}, {"k": "b", "v": 2}, {"k": "c", "v": 2},
        {"k": "d", "v": 2}, {"k": "e", "v": 2}, {"k": "f", "v": 2}, {"k": "g", "v": 2},
        {"k": "h", "v": 2}, {"k": "i", "v": 2}, {"k": "j", "v": 2}, {"k": "k", "v": 2},
        {"k": "the last label", "v": 3}]},
      "mark": "point", "encoding": {"x": {"field": "k", "type": "nominal", "sort": null},
                                    "y": {"field": "v", "type": "quantitative", "axis": null}}})";
    expect(t, "edge point labels", chartoutside(&a, point, 295), "");
    expect(t, "edge point labels narrow", chartoutside(&a, point, 120), "");
    Str bar = R"({"data": {"values": [
        {"k": "the first label", "v": 1}, {"k": "b", "v": 2}, {"k": "c", "v": 2},
        {"k": "d", "v": 2}, {"k": "e", "v": 2}, {"k": "f", "v": 2}, {"k": "g", "v": 2},
        {"k": "the last label", "v": 3}]},
      "mark": "bar", "encoding": {"x": {"field": "k", "type": "ordinal", "sort": null},
                                  "y": {"field": "v", "type": "quantitative", "axis": null}}})";
    expect(t, "edge band labels", chartoutside(&a, bar, 120), "");
    Str one = R"({"data": {"values": [{"k": "a single long label, wider than the chart", "v": 1}]},
      "mark": "bar", "width": 20, "encoding": {"x": {"field": "k", "type": "nominal"},
                                  "y": {"field": "v", "type": "quantitative"}}})";
    expect(t, "edge one label", chartoutside(&a, one, 300), "");
    {
        // Cut with an ellipsis, centered still
        ChartScene s   = chartscened(&a, point, 295);
        Str        cut = {};
        for (iz i = 0; i < s.len; i++) {
            ChartItem *it = s.items + i;
            if (it->kind==CI_TEXT && it->align==CA_CENTER && it->y0>200 && !cut.len) {
                cut = it->text;
            }
        }
        expect(t, "edge label cut", cut, "the…");
    }

    // fold: as names one field twice (the value wins), a field folded,
    // or one in the data
    Str rows = R"("data": {"values": [{"a": 1, "b": 2, "value": 9}]}, "mark": "bar",)";
    Str folds[][2] = {
        {R"([{"fold": ["a", "b"], "as": ["k", "k"]}], "encoding": {"x": {"field": "k", "type": "nominal"}})", "2 [1 2]"},
        {R"([{"fold": ["a", "b"], "as": ["a", "v"]}], "encoding": {"x": {"field": "v", "type": "nominal"}})", "2 [1 2]"},
        {R"([{"fold": ["a", "b"], "as": ["a", "v"]}], "encoding": {"x": {"field": "a", "type": "nominal"}})", "2 [a b]"},
        {R"([{"fold": ["a", "b"], "as": ["k", "a"]}], "encoding": {"x": {"field": "a", "type": "nominal"}})", "2 [1 2]"},
        {R"([{"fold": ["a", "b"], "as": ["b", "a"]}], "encoding": {"x": {"field": "a", "type": "nominal"}, "y": {"field": "b"}})", "2 [1 2]"},
        {R"([{"fold": ["a", "b"]}], "encoding": {"x": {"field": "value", "type": "nominal"}})", "2 [1 2]"},
    };
    for (i32 i = 0; i < countof(folds); i++) {
        Buf b(&a, 1<<10);
        print(&b, "{");
        print(&b, rows);
        print(&b, R"("transform": )");
        print(&b, folds[i][0]);
        print(&b, "}");
        expect(t, "edge fold as", chartprepstr(&a, finish(&b)), folds[i][1]);
    }
}

// The lines of a scene that start with prefix
static Str chartgrep(Arena *a, Str scene, Str prefix)
{
    Buf b(a, 256);
    for (Cut c = cut(scene, '\n'); c.head.len || c.ok; c = cut(c.tail, '\n')) {
        if (startswith(c.head, prefix)) {
            print(&b, c.head);
            putbyte(&b, '\n');
        }
        if (!c.ok) {
            break;
        }
    }
    return finish(&b);
}

static Str charttexts(Arena *a, Str scene)  // a | b |
{
    Buf b(a, 256);
    for (Cut c = cut(chartgrep(a, scene, "text"), '\n'); c.head.len; c = cut(c.tail, '\n')) {
        print(&b, cut(cut(c.head, '"').tail, '"').head);
        print(&b, " | ");
    }
    return finish(&b);
}

// The ticks of a time axis from lo to hi, about count of them, for values
// of a time unit (CU_*).
static Str charttimetickstr(Arena *a, Str lo, Str hi, i32 count, i32 unit)
{
    ChartSc sc = {};
    ChartAx ax = {};
    f64    *v  = alloc<f64>(a, 200);
    sc.unit = unit;
    ax.sc   = &sc;
    ax.lo   = (f64)isodate(lo).ms;
    ax.hi   = (f64)isodate(hi).ms;
    i32 n = charttimeticks(&ax, count, v, 200);
    Buf b(a, 256);
    for (i32 i = 0; i < n; i++) {
        print(&b, i ? Str(" ") : Str(""));
        chartfmttime(&b, charttickfmt(&ax, v[i]), v[i]);
    }
    return finish(&b);
}

// Time axes, and what lies along one from a time to another
static void test_charttimes(Test *t)
{
    Arena a = t->perm;
    static struct { Str lo, hi; i32 count, unit; Str want; } const ticks[] = {
        // The interval nearest to what is wanted, by ratio: a few more or less
        {"2026-01-05", "2026-02-10", 4, 0, "Jan 11 Jan 18 Jan 25 Feb 01 Feb 08"},
        {"2026-01-05", "2026-02-10", 2, 0, "Jan 18 Feb 01"},
        {"2026-01-05", "2026-01-13", 7, 0,
         "Jan 05 Jan 06 Jan 07 Jan 08 Jan 09 Jan 10 Jan 11 Jan 12 Jan 13"},
        {"2026-01-05", "2026-04-30", 4, 0, "Feb Mar Apr"},
        {"2026-01-05", "2027-06-30", 3, 0, "Jul 2027"},
        {"2026-01-05", "2027-06-30", 5, 0, "Apr Jul Oct 2027 Apr"},
        {"2020-03-05", "2026-02-10", 5, 0, "2021 2022 2023 2024 2025 2026"},
        {"1950-03-05", "2026-02-10", 5, 0, "1960 1980 2000 2020"},
        {"2026-01-05T09:00", "2026-01-05T17:00", 5, 0,
         "09:00 10:00 11:00 12:00 13:00 14:00 15:00 16:00 17:00"},
        {"2026-01-05T09:00", "2026-01-05T17:00", 9, 0,
         "09:00 10:00 11:00 12:00 13:00 14:00 15:00 16:00 17:00"},
        {"2026-01-05T09:00", "2026-01-05T09:07", 5, 0,
         "09:00 09:01 09:02 09:03 09:04 09:05 09:06 09:07"},
        {"2026-01-05T09:00:00", "2026-01-05T09:00:40", 5, 0, "09:00 :05 :10 :15 :20 :25 :30 :35 :40"},
        {"2026-01-05T09:00:00.200", "2026-01-05T09:00:01.100", 5, 0,
         ":00.200 :00.400 :00.600 :00.800 :01.000"},
        // Never finer than a time unit's values
        {"2020-01-01", "2020-04-01", 9, CU_MONTH, "Jan Feb Mar Apr"},
        {"2020-01-01", "2023-01-01", 9, CU_YEAR, "2020 2021 2022 2023"},
        {"2020-01-01", "2020-01-02", 9, CU_HOURS,
         "00:00 03:00 06:00 09:00 12:00 15:00 18:00 21:00 00:00"},
        // Weeks begin on Sunday, before 1970 too
        {"1969-12-20", "1970-01-20", 5, 0, "Dec 21 Dec 28 Jan 04 Jan 11 Jan 18"},
        {"1969-11-01", "1970-02-01", 5, 0, "Nov 09 Nov 23 Dec 07 Dec 21 Jan 04 Jan 18 Feb 01"},
    };
    for (i32 i = 0; i < countof(ticks); i++) {
        expect(t, "time ticks", charttimetickstr(&a, ticks[i].lo, ticks[i].hi, ticks[i].count, ticks[i].unit),
               ticks[i].want);
    }

    // Weeks of the year from Sunday, by ISO 8601, and from Monday
    static struct { Str day, want; } const weeks[] = {
        {"2027-01-01", "00 53 00"}, {"2023-01-01", "01 52 00"}, {"2026-01-04", "01 01 00"},
        {"2024-12-30", "52 01 53"}, {"1969-12-31", "52 01 52"},
    };
    for (i32 i = 0; i < countof(weeks); i++) {
        Buf b(&a, 32);
        chartfmttime(&b, "%U %V %W", (f64)isodate(weeks[i].day).ms);
        expect(t, "weeks", finish(&b), weeks[i].want);
    }

    // Bars from a time to another lie, a size being how high they are. The
    // end is a time as the beginning is, and the readout begins with what
    // the bar is of
    Str range = R"({"data": {"values": [
        {"k": "a", "from": 1767571200000, "to": 1767830400000},
        {"k": "b", "from": 1767830400000, "to": 1768003200000}]},
      "mark": {"type": "bar", "size": 10}, "width": 100, "height": {"step": 20},
      "encoding": {"y": {"field": "k", "type": "nominal", "title": null},
                   "x": {"field": "from", "type": "temporal", "title": null}, "x2": {"field": "to"}}})";
    expect(t, "time range", chartgrep(&a, chartscenestr(&a, range, 300), "rect"),
           "rect 14,11 73,21 s0 clip\nrect 74,31 113,41 s0 clip\n");
    expect(t, "time range tips", chartgrep(&a, chartscenestr(&a, range, 300), "hit"),
           "hit box 14,11 73,21 item 3 \"k: a | from: Jan 05, 2026 | to: Jan 08, 2026\"\n"
           "hit box 74,31 113,41 item 4 \"k: b | from: Jan 08, 2026 | to: Jan 10, 2026\"\n");

    // None finer than the axis's format shows, or than all its values are
    static struct { Str values, axis; f32 width; Str want; } const axes[] = {
        {"2026-01-01 2026-02-01 2026-03-01 2026-04-01 2026-05-01", R"({"format": "%b %Y"})", 640,
         "Jan 2026 | Feb 2026 | Mar 2026 | Apr 2026 | May 2026 | "},
        {"2026-01-01 2026-02-01 2026-03-01 2026-04-01 2026-05-01", "{}", 640,
         "2026 | Feb | Mar | Apr | May | "},
        {"2026-01-02 2026-02-01 2026-03-01 2026-04-01 2026-05-01", R"({"format": "%b %Y"})", 640,
         "Feb 2026 | Mar 2026 | Apr 2026 | May 2026 | "},
        {"2026-01-02 2026-02-01 2026-03-01 2026-04-01 2026-05-01", "{}", 640,
         "Jan 04 | Jan 18 | Feb 01 | Feb 15 | Mar 01 | Mar 15 | Mar 29 | Apr 12 | Apr 26 | "},
        {"2021-01-01 2022-01-01 2023-01-01 2024-01-01", "{}", 640, "2021 | 2022 | 2023 | 2024 | "},
        {"2021-03-05 2022-01-01 2023-01-01 2024-01-01", R"({"format": "%Y"})", 640,
         "2022 | 2023 | 2024 | "},
        {"2026-01-05T09:00 2026-01-05T09:05", R"({"format": "%H:%M"})", 640,
         "09:00 | 09:01 | 09:02 | 09:03 | 09:04 | 09:05 | "},
        {"2026-01-05T09:00 2026-01-07T09:00", R"({"format": "%-d"})", 640, "6 | 7 | "},
        {"2026-01-05T09:00 2026-01-05T09:05", R"({"format": "%S"})", 640,
         "00 | 30 | 00 | 30 | 00 | 30 | 00 | 30 | 00 | 30 | 00 | "},
        {"2026-01-05T09:00 2026-01-05T09:05", R"({"format": "at"})", 640, "at | "},
        {"2026-01-05 2026-07-20", R"({"format": "Q%q %Y"})", 640, "Q2 2026 | Q3 2026 | "},
        // One where it shows none
        {"2026-01-05 2026-01-26", R"({"format": "%b %Y"})", 640, "Jan 2026 | "},
        {"2026-02-05 2026-07-20", R"({"format": "%Y"})", 640, "2026 | "},
        {"2026-01-05T09:00 2026-01-05T16:00", R"({"format": "%m-%d"})", 640, "01-05 | "},
        {"2026-01-05T09:10 2026-01-05T09:40", R"({"format": "%I %p"})", 640, "09 AM | "},
        // Two at least, if they are no finer than that
        {"2026-01-12 2026-02-20", "{}", 200, "Jan 18 | Feb 01 | Feb 15 | "},
        {"2026-01-12 2026-02-20", R"({"format": "%b"})", 200, "Feb | "},
        {"2024-01-01 2024-01-13", R"({"format": "%-m/%-d"})", 200, "1/2 | 1/4 | 1/6 | 1/8 | 1/10 | 1/12 | "},
        {"1955-01-01 1990-01-01 2024-01-01", "{}", 200, "1960 | 1980 | 2000 | 2020 | "},
        {"2024-01-01 2024-01-20", R"({"format": "week %V"})", 640, "week 01 | week 02 | "},
    };
    for (i32 i = 0; i < countof(axes); i++) {
        Arena one = a;
        Buf b(&one, 1<<10);
        print(&b, R"({"data": {"values": [)");
        for (Cut c = cut(axes[i].values, ' '); c.head.len; c = cut(c.tail, ' ')) {
            print(&b, R"({"t": ")");
            print(&b, c.head);
            print(&b, c.ok ? Str(R"(", "v": 1}, )") : Str(R"(", "v": 1})"));
        }
        print(&b, R"(]}, "mark": "point", "encoding": {"y": {"field": "v", "type": "quantitative", "axis": null},
          "x": {"field": "t", "type": "temporal", "title": null, "axis": )");
        print(&b, axes[i].axis);
        print(&b, "}}}");
        expect(t, "time axis", charttexts(&one, chartscenestr(&one, finish(&b), axes[i].width)), axes[i].want);
    }

    // A range's end is a time as its beginning is, however it is written;
    // one without an end is thin, not from the left
    Str ends = R"({"data": {"values": [
        {"k": "a", "from": "2026-01", "to": "2026-03"}, {"k": "b", "from": "2026-03", "to": "ongoing"},
        {"k": "c", "from": "2026-03", "to": null}, {"k": "d", "from": "2025", "to": "2026"}]},
      "width": 100, "height": {"step": 20},
      "layer": [{"mark": "bar"}, {"mark": "rule"}],
      "encoding": {"y": {"field": "k", "type": "nominal", "title": null},
                   "x": {"field": "from", "type": "temporal", "title": null}, "x2": {"field": "to"}}})";
    Str scene = chartscenestr(&a, ends, 300);
    expect(t, "time range ends", concat(&a, chartgrep(&a, scene, "rect"), chartgrep(&a, scene, "hit")),
           "rect 100.1,7 113,25 s0 clip\nrect 108.4,27 114,45 s0 clip\n"
           "rect 108.4,47 114,65 s0 clip\nrect 14,67 99.1,85 s0 clip\n"
           "hit box 100.1,7 113,25 item 3 \"k: a | from: Jan 01, 2026 | to: Mar 01, 2026\"\n"
           "hit box 108.4,27 114,45 item 4 \"k: b | from: Mar 01, 2026 | to: null\"\n"
           "hit box 108.4,47 114,65 item 5 \"k: c | from: Mar 01, 2026 | to: null\"\n"
           "hit box 14,67 99.1,85 item 6 \"k: d | from: Jan 01, 2025 | to: Jan 01, 2026\"\n"
           "hit box 97.1,13 117,19 item 7 \"k: a | from: Jan 01, 2026 | to: Mar 01, 2026\"\n"
           "hit box 111,24 117,48 item 8 \"k: b | from: Mar 01, 2026 | to: null\"\n"
           "hit box 111,44 117,68 item 9 \"k: c | from: Mar 01, 2026 | to: null\"\n"
           "hit box 11,73 103.1,79 item 10 \"k: d | from: Jan 01, 2025 | to: Jan 01, 2026\"\n");

    // To the second, or less, where a time has them
    static struct { Str t, want; } const tips[] = {
        {"2026-01-05", "Jan 05, 2026"}, {"2026-01-05T09:30", "Jan 05, 2026 09:30"}, {"2026-01-05T09:30:05",
         "Jan 05, 2026 09:30:05"}, {"2026-01-05T09:30:05.250",
         "Jan 05, 2026 09:30:05.250"},
        {"1969-12-31T23:59:59.999", "Dec 31, 1969 23:59:59.999"},
    };
    for (i32 i = 0; i < countof(tips); i++) {
        Buf b(&a, 64);
        chartfmtval(&b, {}, 0, CT_TEMPORAL, 0, (f64)isodate(tips[i].t).ms);
        expect(t, "time readout", finish(&b), tips[i].want);
    }

    // A bar too thin to hold the mouse is picked beside it
    ChartScene thin = chartscened(&a, R"({"data": {"values": [
        {"k": "a", "from": 0, "to": 1}, {"k": "b", "from": 500, "to": 501}, {"k": "c", "from": 0, "to": 1000}]},
      "mark": "bar", "width": 100, "height": {"step": 20},
      "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
                   "x": {"field": "from", "type": "quantitative", "axis": null}, "x2": {"field": "to"}}})", 300);
    static struct { f32 x, y; Str want; } const picks[] = {
        {50, 30, "1"}, {52, 30, "1"}, {48, 30, "1"}, {54, 30, "-1"}, {2, 10, "0"}, {5, 10, "-1"}, {50, 50,
         "2"},
    };
    for (i32 i = 0; i < countof(picks); i++) {
        expect(t, "thin bar picked", istr(&a, chartpick(&thin, picks[i].x, picks[i].y, 1)), picks[i].want);
    }

    // Bars have a unit between them however thin they are, or half their own
    static struct { i32 n; Str want; } const many[] = {{60, "1"}, {150, "1"}, {300, "0.5"}};
    for (i32 i = 0; i < 2*countof(many); i++) {
        Arena one   = a;
        b32   bins  = i % 2;
        i32   n     = many[i/2].n;
        Buf   b(&one, 1<<14);
        print(&b, R"({"width": 300, "height": 20, "mark": "bar", "data": {"values": [)");
        for (i32 k = 0; k < n; k++) {
            print(&b, k ? Str(R"(, {"a": )") : Str(R"({"a": )"));
            print(&b, (i64)k);
            print(&b, bins ? Str(R"(.5, "b": )") : Str(R"(, "b": )"));
            print(&b, (i64)k + 1);
            putbyte(&b, '}');
        }
        print(&b, bins ? Str(R"(]}, "encoding": {"x": {"field": "a", "axis": null, "bin": {"maxbins": )") :
                         Str(R"(]}, "encoding": {"x2": {"field": "b"}, "x": {"field": "a", "type": "quantitative",
                              "axis": null, "scale": {"nice": false, "domainMax": )"));
        print(&b, (i64)n);
        print(&b, "}}}}");
        ChartScene s   = chartscened(&one, finish(&b), 400);
        f32        gap = s.len==n ? 0 : -1;
        for (iz k = 1; k < s.len; k++) {
            f32 to = s.items[k].x0 - s.items[k-1].x1;
            gap = k==1 || to<gap ? to : gap;
        }
        Buf r(&one, 32);
        printfloat(&r, gap, 2);
        expect(t, bins ? Str("gap between bins") : Str("gap between ranges"), finish(&r), many[i/2].want);
    }

    // Points over a span across the plot are picked if they are near, else
    // the span, which is hit 0; over any other box it is
    static Str const along[] = {
        R"("x": {"field": "from", "type": "quantitative", "axis": null}, "x2": {"field": "to"})",
        R"("y": {"field": "low", "type": "quantitative", "axis": null}, "y2": {"field": "high"})",
        R"("y": {"field": "none", "type": "quantitative", "axis": null}, "y2": {"field": "high"})",
    };
    static struct { i32 axes; f32 x, y; Str want; } const spots[] = {  // 1: x, 2: y, 4: y from the bottom
        {1, 50, 25, "1"}, {1, 54, 25, "2"}, {1, 50, 36, "1"}, {1, 50, 40, "0"}, {1, 78, 3, "0"}, {1, 90, 25, "-1"},
        {2, 50, 25, "1"}, {2, 5, 25, "0"}, {2, 5, 5, "-1"}, {3, 50, 25, "0"}, {3, 50, 5, "-1"}, {5, 50, 25, "0"},
    };
    for (i32 i = 0; i < countof(spots); i++) {
        Arena one = a;
        Str   src = concat(&one, R"({"width": 100, "height": 50, "data": {"values": [{"x": 50, "y": 5}, {"x": 55, "y": 5}]},
          "layer": [{"data": {"values": [{"from": 0, "to": 80, "low": 2, "high": 8, "none": 0}]}, "mark": "rect", "encoding": {)",
                               spots[i].axes&1 ? along[0] : Str(""));
        src = concat(&one, src, spots[i].axes>2 ? Str(", ") : Str(""));
        src = concat(&one, src, spots[i].axes&2 ? along[1] : spots[i].axes&4 ? along[2] : Str(""));
        src = concat(&one, src, R"(}},
          {"mark": "point",
           "encoding": {"x": {"field": "x", "type": "quantitative", "axis": null, "scale": {"domain": [0, 100]}},
                        "y": {"field": "y", "type": "quantitative", "axis": null, "scale": {"domain": [0, 10]}}}}]})");
        ChartScene s = chartscened(&one, src, 300);
        expect(t, "point over a span", istr(&one, chartpick(&s, spots[i].x, spots[i].y, 1)), spots[i].want);
    }

    // A rule aslant, hit 2, is pointed at along all its length: near it, over
    // the bar below it only right beside it, and never far from it
    static struct { f32 x, y; Str want; } const beside[] = {
        {50, 50, "2"}, {50, 54, "2"}, {50, 58, "2"}, {50, 60, "-1"}, {16, 18, "2"}, {12, 16, "-1"}, {101, 102, "2"},
        {106, 106, "-1"}, {20, 80, "0"}, {26, 86, "0"}, {80, 82, "2"}, {80, 86, "1"}, {80, 99, "1"},
    };
    ChartScene slope = chartscened(&a, R"({"width": 100, "height": 100, "data": {"values": [{"x": 20, "y": 2}]}, "layer": [
      {"mark": "point", "encoding": {"x": {"field": "x", "type": "quantitative", "axis": null, "scale": {"domain": [0, 100]}},
                                     "y": {"field": "y", "type": "quantitative", "axis": null, "scale": {"domain": [0, 10]}}}},
      {"data": {"values": [{"x": 80, "y": 6}]}, "mark": "bar", "encoding": {"x": {"field": "x", "type": "quantitative"},
                                     "y": {"field": "y", "type": "quantitative"}}},
      {"data": {"values": [{"a": 8, "b": 0}]}, "mark": "rule", "encoding": {"x": {"value": 20}, "x2": {"value": "width"},
                                     "y": {"field": "a", "type": "quantitative"}, "y2": {"field": "b"}}}]})", 300);
    for (i32 i = 0; i < countof(beside); i++) {
        expect(t, "beside a rule aslant", istr(&a, chartpick(&slope, beside[i].x, beside[i].y, 1)), beside[i].want);
    }

    // Points go before a span also at zooms at which its sides are rounded,
    // but not before a rule across the plot
    i32 picked[2] = {};
    for (i32 i = 0; i < 40; i++) {
        Arena one  = a;
        f32   unit = 0.5f + (f32)(i/2)*0.1f;
        Str   src  = concat(&one, R"({"width": 100, "height": 80, "data": {"values": [{"x": 50, "y": 5}]}, "layer": [
          {"data": {"values": [{"from": 20, "to": 80}]}, )",
                            i%2 ? Str(R"("mark": "rule", "encoding": {"y": {"datum": 5, "type": "quantitative"},
                                         "x": {"value": 0}, "x2": {"value": 100}, "detail": {"field": "from"}}},)") :
                                  Str(R"("mark": "rect", "encoding": {"y": {"value": 0}, "y2": {"value": 80},
                                         "x": {"field": "from", "type": "quantitative"}, "x2": {"field": "to"}}},)"));
        src = concat(&one, src, R"(
          {"mark": "point",
           "encoding": {"x": {"field": "x", "type": "quantitative", "axis": null, "scale": {"domain": [0, 100]}},
                        "y": {"field": "y", "type": "quantitative", "scale": {"domain": [0, 10]}}}}]})");
        ChartScene s = chartscened(&one, src, 400, {}, unit);
        picked[i%2] += s.nhits==2 && chartpick(&s, s.hits[1].x0 + 4*unit, s.hits[1].y0, unit)==1;
    }
    expect(t, "points over spans, zoomed", istr(&a, picked[0]), "20");
    expect(t, "points over a line", istr(&a, picked[1]), "0");

    // Lines over categories, and an area from the one end to the other
    Str ranks = R"({"data": {"values": [{"m": "Jan", "team": "A", "rank": 1}, {"m": "Feb", "team": "A", "rank": 2},
        {"m": "Jan", "team": "B", "rank": 2}, {"m": "Feb", "team": "B", "rank": 1}]},
      "mark": "line", "width": 100, "height": 40,
      "encoding": {"x": {"field": "m", "type": "ordinal", "sort": null}, "y": {"field": "rank", "type": "ordinal"},
                   "color": {"field": "team", "type": "nominal"}}})";
    expect(t, "line over categories", chartgrep(&a, chartscenestr(&a, ranks, 300), "path"),
           "path 2 39,28 89,48 w2 s0\n"
           "path 2 39,48 89,28 w2 s1\n");
    Str band = R"({"data": {"values": [{"m": 1, "lo": 40, "hi": 60}, {"m": 2, "lo": 42, "hi": 66}, {"m": 3, "lo": 45}]},
      "mark": "area", "width": 100, "height": 100,
      "encoding": {"x": {"field": "m", "type": "quantitative"}, "y": {"field": "lo", "type": "quantitative"},
                   "y2": {"field": "hi"}}})";
    expect(t, "area from y to y2", chartgrep(&a, chartscenestr(&a, band, 300), "fill"),
           "fill 4 51,78 76,76 76,52 51,58 s0 clip\n");

    // Rows as high as asked for, or more for a larger text, if they have
    // names, and all of those (and their title)
    static struct { Str axis; f32 lineh, want; i32 texts; } const rows[] = {
        {"{}", 10, 60, 4}, {"{}", 18, 60, 4}, {"{}", 19, 63, 4}, {"{}", 38, 120, 4}, {"null", 38, 60, 0},
    };
    for (i32 i = 0; i < countof(rows); i++) {
        Arena one = a;
        ChartMeasure m   = chartfixed();
        Str          why = {};
        Arena        tmp = carve(&one, 1<<22);
        Str          src = concat(&one, R"({"data": {"values": [{"k": "a"}, {"k": "b"}, {"k": "c"}]}, "mark": "bar",
          "height": {"step": 20}, "encoding": {"x": {"value": 9}, "y": {"field": "k", "type": "nominal", "axis": )",
                                      concat(&one, rows[i].axis, "}}}"));
        m.lineh[CHART_SMALL] = rows[i].lineh;
        ChartSpec *spec = chartparse(&one, tmp, src, 1, &why);
        ChartPrep *prep = chartprepare(&one, tmp, spec, 0, &why);
        ChartScene r    = chartscene(&one, tmp, prep, 300, 1, &m);
        i32 texts = 0;
        for (iz k = 0; k < r.len; k++) {
            texts += r.items[k].kind == CI_TEXT;
        }
        expect(t, "rows for names", istr(&one, (i64)(r.py1 - r.py0 + 0.5)), istr(&one, (i64)rows[i].want));
        expect(t, "rows' texts", istr(&one, texts), istr(&one, rows[i].texts));
    }

    // Room at both ends of a scale, for points there
    static struct { Str scale, want; } const pads[] = {
        {R"({"domain": [0, 80]})",                  "circle 0,"},
        {R"({"domain": [0, 80], "padding": 10})",   "circle 10,"},
        {R"({"domain": [0, 80], "padding": 90})",   "circle 25,"},
        {R"({"domain": [0, 80], "padding": -5})",   "circle 0,"},
        {R"({"type": "log", "domain": [1, 80], "padding": 10})", "circle 0,"},
    };
    for (i32 i = 0; i < countof(pads); i++) {
        Arena one = a;
        Str   src = concat(&one, R"({"data": {"values": [{"v": 1}]}, "mark": "circle", "width": 100, "height": 20,
          "encoding": {"y": {"value": 9}, "x": {"datum": )", i<4 ? Str("0") : Str("1"));
        src = concat(&one, concat(&one, src, R"(, "type": "quantitative", "axis": null, "scale": )"),
                     concat(&one, pads[i].scale, "}}}"));
        Str scene = chartgrep(&one, chartscenestr(&one, src, 300), "circle");
        expect(t, concat(&one, "scale's padding ", pads[i].scale), takehead(scene, pads[i].want.len), pads[i].want);
    }

    // on a time axis too, where 0 is no base of bars
    Str first = R"({"data": {"values": [{"k": "a", "from": 0, "to": 40}]}, "mark": "bar", "width": 100, "height": 20,
      "encoding": {"y": {"field": "k", "type": "nominal", "axis": null}, "x2": {"field": "to"},
        "x": {"field": "from", "type": "temporal", "axis": null, "scale": {"domain": [0, 80], "padding": 10}}}})";
    expect(t, "padding before the first time", chartgrep(&a, chartscenestr(&a, first, 300), "rect"),
           "rect 10,1 49,19 s0 clip\n");

    // Values have that room, but neither the zero that bars stand on nor
    // ends that are only asked for
    static struct { Str mark, values, scale, want; } const zeros[] = {  // from the top to the bottom, 100
        {"bar",    "3 7",   R"({"padding": 10, "nice": false})", "61.4-100 10-100 "},
        {"bar",    "0 7",   R"({"padding": 10, "nice": false})", "100-100 10-100 "},
        {"area",   "0 7",   R"({"padding": 10, "nice": false})", "10-100 "},
        {"bar",    "-3 -7", R"({"padding": 10, "nice": false})", "0-38.6 0-90 "},
        {"bar",    "-3 0",  R"({"padding": 10, "nice": false})", "0-90 0-0 "},
        {"bar",    "-7 7",  R"({"padding": 10, "nice": false})", "50-90 10-50 "},
        {"bar",    "0 7",   R"({"padding": 10, "domain": [0, 7]})", "100-100 10-100 "},
        {"circle", "3 7",   R"({"padding": 10, "nice": false})", "61.4-61.4 10-10 "},
        {"circle", "0 7",   R"({"padding": 10, "nice": false})", "90-90 10-10 "},
        {"circle", "-3 -7", R"({"padding": 10, "nice": false})", "38.6-38.6 90-90 "},
        {"circle", "3 7",   R"({"padding": 10, "domainMin": 3})", "100-100 10-10 "},
        {"circle", "3 7",   R"({"padding": 10, "domainMax": 7})", "90-90 0-0 "},
        {"circle", "3 7",   R"({"padding": 10, "domainMin": 3, "domainMax": 7})", "100-100 0-0 "},
    };
    for (i32 i = 0; i < countof(zeros); i++) {
        Arena one = a;
        Cut   v   = cut(zeros[i].values, ' ');
        Str   src = concat(&one, R"({"width": 100, "height": 100, "mark": ")", zeros[i].mark);
        src = concat(&one, concat(&one, src, R"(", "data": {"values": [{"k": 1, "v": )"), v.head);
        src = concat(&one, concat(&one, src, R"(}, {"k": 2, "v": )"), v.tail);
        src = concat(&one, src, R"(}]}, "encoding": {"x": {"field": "k", "type": "ordinal", "axis": null},
          "y": {"field": "v", "type": "quantitative", "axis": null, "scale": )");
        ChartScene s = chartscened(&one, concat(&one, concat(&one, src, zeros[i].scale), "}}}"), 300);
        Buf r(&one, 64);
        for (iz k = 0; k < s.len; k++) {
            ChartItem *it = s.items + k;
            f32 y0 = it->y0;
            f32 y1 = it->kind==CI_RECT ? it->y1 : it->y0;
            for (i32 n = 0; n < it->npts; n++) {
                y0 = n && y0<it->pts[n].y ? y0 : it->pts[n].y;
                y1 = n && y1>it->pts[n].y ? y1 : it->pts[n].y;
            }
            printfloat(&r, y0, 1);
            print(&r, "-");
            printfloat(&r, y1, 1);
            print(&r, " ");
        }
        expect(t, concat(&one, "padding and zero ", concat(&one, zeros[i].values, zeros[i].scale)), finish(&r),
               zeros[i].want);
    }

    // Ends that are constants: no range's, but a span between two of them
    static struct { Str name, spec, what, want; } const ends2[] = {
        {"bar", R"("mark": "bar", "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
          "x": {"field": "v", "type": "quantitative", "axis": null}, "x2": {"value": 0}})", "rect",
         "rect 0,2.5 50,47.5 s0 clip\nrect 0,52.5 100,97.5 s0 clip\n"},
        {"rule", R"("mark": "rule", "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
          "y": {"field": "v", "type": "quantitative", "axis": null}, "y2": {"value": 100}})", "seg",
         "seg 25,100 25,50 w1 s0 clip\nseg 75,100 75,0 w1 s0 clip\n"},
        {"stem lying", R"("mark": "rule", "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
          "x": {"field": "v", "type": "quantitative", "axis": null}})", "seg",
         "seg 0,25 50,25 w1 s0 clip\nseg 0,75 100,75 w1 s0 clip\n"},
        {"across a band", R"("layer": [{"mark": "bar"}, {"mark": "rule"}], "encoding": {
          "x": {"field": "k", "type": "nominal", "axis": null}, "y": {"field": "v", "type": "quantitative", "axis": null}})",
         "seg", "seg 2.5,50 47.5,50 w1 s0 clip\nseg 52.5,0 97.5,0 w1 s0 clip\n"},
        {"area", R"("mark": "area", "encoding": {"x": {"field": "v", "type": "quantitative", "axis": null},
          "y": {"field": "v", "type": "quantitative", "axis": null}, "y2": {"value": 100}})", "fill",
         "fill 4 50,50 100,0 100,100 50,100 s0 clip\n"},
        {"line down", R"("mark": "rule", "encoding": {"x": {"datum": 5, "type": "quantitative", "axis": null},
          "y": {"value": 10}, "y2": {"value": 90}})", "seg", "seg 83.3,10 83.3,90 w1 s0 clip\nseg 83.3,10 83.3,90 w1 s0 clip\n"},
        {"span", R"("mark": "rect", "encoding": {"x": {"datum": 5, "type": "quantitative", "axis": null},
          "x2": {"datum": 0}, "y": {"value": 10}, "y2": {"value": 90}})", "rect", "rect 0,10 83.3,90 s0 clip\nrect 0,10 83.3,90 s0 clip\n"},
        {"down a band", R"("mark": "rule", "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
          "y": {"value": 0}, "y2": {"value": 90}})", "seg", "seg 25,0 25,90 w1 s0 clip\nseg 75,0 75,90 w1 s0 clip\n"},
        {"along a row", R"("mark": "rule", "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
          "x": {"value": 0}, "x2": {"value": "width"}})", "seg",
         "seg 0,25 100,25 w1 s0 clip\nseg 0,75 100,75 w1 s0 clip\n"},
        {"text beside it", R"("mark": "text", "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
          "y": {"value": 0}, "y2": {"value": 90}, "text": {"field": "k"}})", "text",
         "text 25,0 \"a\" small center middle text clip\ntext 75,0 \"b\" small center middle text clip\n"},
        {"aslant", R"("mark": "rule", "encoding": {"x": {"value": 0}, "x2": {"value": "width"},
          "y": {"value": "height"}, "y2": {"value": 0}})", "seg", "seg 0,100 100,0 w1 s0 clip\nseg 0,100 100,0 w1 s0 clip\n"},
        {"aslant from a value", R"("mark": "rule", "encoding": {"x": {"value": 0}, "x2": {"value": "width"},
          "y": {"field": "v", "type": "quantitative", "axis": null}, "y2": {"datum": 0}})", "seg",
         "seg 0,50 100,100 w1 s0 clip\nseg 0,0 100,100 w1 s0 clip\n"},
        {"aslant, its readout", R"("mark": "rule", "encoding": {"x": {"value": 0}, "x2": {"value": "width"},
          "y": {"field": "v", "type": "quantitative", "axis": null}, "y2": {"datum": 0}})", "hit",
         "hit line 0,50 100,100 item 0 \"v: 5\"\nhit line 0,0 100,100 item 1 \"v: 10\"\n"},
        {"track", R"("mark": "bar", "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
          "x": {"value": 0}, "x2": {"value": "width"}})", "rect",
         "rect 0,2.5 100,47.5 s0 clip\nrect 0,52.5 100,97.5 s0 clip\n"},
        {"aslant, out of the plot", R"("mark": "rule", "encoding": {"x2": {"datum": 10}, "y2": {"datum": 10},
          "x": {"datum": 0, "type": "quantitative", "axis": null, "scale": {"domain": [2, 8]}},
          "y": {"datum": 0, "type": "quantitative", "axis": null}})", "seg",
         "seg 0,80 100,20 w1 s0 clip\nseg 0,80 100,20 w1 s0 clip\n"},
        {"aslant, beside the plot", R"("mark": "rule", "encoding": {"x2": {"datum": 10}, "y2": {"datum": 10},
          "x": {"datum": 0, "type": "quantitative", "axis": null, "scale": {"domain": [20, 80]}},
          "y": {"datum": 0, "type": "quantitative", "axis": null}})", "seg", ""},
        {"aslant to a constant too far", R"("mark": "rule", "encoding": {"x": {"value": 0}, "x2": {"value": 150},
          "y": {"value": 100}, "y2": {"value": 0}})", "seg", "seg 0,100 100,0 w1 s0 clip\nseg 0,100 100,0 w1 s0 clip\n"},
        {"track as high as said", R"("mark": {"type": "bar", "size": 20}, "encoding": {
          "y": {"field": "k", "type": "nominal", "axis": null}, "x": {"value": 0}, "x2": {"value": "width"}})", "rect",
         "rect 0,15 100,35 s0 clip\nrect 0,65 100,85 s0 clip\n"},
        {"marker at a number", R"("mark": "bar", "encoding": {"x": {"field": "v", "type": "quantitative",
          "axis": null}, "y": {"value": 0}, "y2": {"value": "height"}})", "rect",
         "rect 40,0 60,100 s0 clip\nrect 90,0 100,100 s0 clip\n"},
        {"area behind numbers", R"("mark": "area", "encoding": {"x": {"field": "v", "type": "quantitative",
          "axis": null}, "y": {"value": 0}, "y2": {"value": "height"}})", "fill",
         "fill 4 50,0 100,0 100,100 50,100 s0 clip\n"},
        {"from the side to a value", R"("mark": "rect", "encoding": {"x": {"value": 0}, "y": {"value": 10},
          "x2": {"field": "v", "type": "quantitative", "axis": null}, "y2": {"value": "height"}})", "rect",
         "rect 0,10 50,100 s0 clip\nrect 0,10 100,100 s0 clip\n"},
        {"from a value to the side", R"("mark": "rect", "encoding": {"x": {"field": "v", "type": "quantitative",
          "axis": null}, "x2": {"value": "width"}, "y": {"value": 10}, "y2": {"value": "height"}})", "rect",
         "rect 50,10 100,100 s0 clip\nrect 100,10 100,100 s0 clip\n"},
        {"up to a value", R"("mark": "bar", "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
          "y": {"datum": 2, "type": "quantitative", "axis": null}, "y2": {"field": "v"}})", "rect",
         "rect 2.5,50 47.5,80 s0 clip\nrect 52.5,0 97.5,80 s0 clip\n"},
        {"as far as a value", R"("mark": "bar", "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
          "x": {"datum": 2, "type": "quantitative", "axis": null}, "x2": {"field": "v"}})", "rect",
         "rect 20,2.5 49,47.5 s0 clip\nrect 20,52.5 99,97.5 s0 clip\n"},
    };
    for (i32 i = 0; i < countof(ends2); i++) {
        Arena one = a;
        Str   src = concat(&one, R"({"data": {"values": [{"k": "a", "v": 5}, {"k": "b", "v": 10}]}, "width": 100,
          "height": 100, )", concat(&one, ends2[i].spec, "}"));
        Str got = chartgrep(&one, chartscenestr(&one, src, 300), ends2[i].what);
        expect(t, concat(&one, "constant ends: ", ends2[i].name), got, ends2[i].want);
    }

    // The points of an area to y2 are at y, and one end that isn't there or
    // is a number costs no other its own
    Str plan = R"({"data": {"values": [{"m": 1, "p": 40}, {"m": 2, "p": 60}]}, "width": 100, "height": 100,
      "mark": {"type": "area", "point": true}, "encoding": {"x": {"field": "m", "type": "quantitative"},
       "y": {"field": "p", "type": "quantitative"}, "y2": {"datum": 0}}})";
    expect(t, "points of an area", chartgrep(&a, chartscenestr(&a, plan, 300), "hit"),
           "hit point 70,51.3 item 8 \"m: 1 | p: 40\"\nhit point 120,18 item 9 \"m: 2 | p: 60\"\n");
    Str spans = R"({"data": {"values": [
        {"k": "a", "from": "2026-01-01", "to": "2026-02-01"}, {"k": "b", "from": "2026-01-01", "to": null}]},
      "mark": "rule", "width": 100, "height": 40,
      "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
                   "x": {"field": "from", "type": "temporal", "axis": null}, "x2": {"field": "to"}}})";
    expect(t, "rule without an end", chartgrep(&a, chartscenestr(&a, spans, 300), "seg"),
           "seg 0,10 100,10 w1 s0 clip\n");
    Str upright = R"({"data": {"values": [{"k": "a", "from": "2026-01", "to": "2026-04"}]},
      "mark": "bar", "width": 40, "height": 100,
      "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
                   "y": {"field": "from", "type": "temporal", "axis": null}, "y2": {"field": "to"}}})";
    expect(t, "upright time range", chartgrep(&a, chartscenestr(&a, upright, 300), "rect"),
           "rect 2,1 38,100 s0 clip\n");
    Str number = R"({"data": {"values": [{"k": "a", "from": "2026-01-01", "to": 1775001600000}]},
      "mark": "bar", "width": 100, "height": 20,
      "encoding": {"y": {"field": "k", "type": "nominal", "axis": null},
                   "x": {"field": "from", "type": "temporal", "axis": null},
                   "x2": {"field": "to", "type": "quantitative"}}})";
    expect(t, "a time's end in numbers", chartgrep(&a, chartscenestr(&a, number, 300), "hit"),
           "hit box 0,1 99,19 item 0 \"k: a | from: Jan 01, 2026 | to: Apr 01, 2026\"\n");
    // Of texts around a pie that would overlap the larger slice's stays, and
    // the last label of an axis, flush with the chart's side, makes room too
    Str around = R"({"data": {"values": [{"k": "one", "v": 1}, {"k": "two", "v": 2}, {"k": "rest", "v": 97}]},
      "width": 200, "height": 200, "encoding": {"theta": {"field": "v", "type": "quantitative", "stack": true}},
      "layer": [{"mark": {"type": "arc", "outerRadius": 60},
                 "encoding": {"color": {"field": "k", "type": "nominal", "legend": null}}},
                {"mark": {"type": "text", "radius": 80}, "encoding": {"text": {"field": "k"}}}]})";
    Str kept = chartgrep(&a, chartscenestr(&a, around, 300), "text");
    expect(t, "crowded texts", concat(&a, istr(&a, find(kept, "\"one\"")>=0), istr(&a, find(kept, "\"two\"")>=0)), "01");
    Str flush = R"({"data": {"values": [{"v": 0}, {"v": 100}]}, "mark": "point", "width": 58, "height": 20,
      "encoding": {"x": {"field": "v", "type": "quantitative", "title": null}}})";
    expect(t, "last label", chartgrep(&a, chartscenestr(&a, flush, 300), "text"),
           "text 0,27 \"0\" small left top dim\ntext 58,27 \"100\" small right top dim\n");

    // Slices have outlines, but for those that one would hide
    Str thin2 = R"({"data": {"values": [{"k": "a", "v": 600}, {"k": "b", "v": 1}, {"k": "c", "v": 399}]},
      "mark": {"type": "arc", "stroke": "canvas"}, "width": 100, "height": 100,
      "encoding": {"theta": {"field": "v", "type": "quantitative"},
                   "color": {"field": "k", "type": "nominal", "legend": null}}})";
    expect(t, "thin slice", chartgrep(&a, chartscenestr(&a, thin2, 300), "arc"),
           "arc 50,50 r0-50 a0-3.8 s0 clip\narc 50,50 r0-50 a0-3.8 w1 bg clip\n"
           "arc 50,50 r0-50 a3.8-6.3 s2 clip\narc 50,50 r0-50 a3.8-6.3 w1 bg clip\n"
           "arc 50,50 r0-50 a3.8-3.8 s1 clip\n");

    // A legend's labels as wide as it says and as the chart, and the whole
    // title though a pie is narrower
    static struct { Str legend; f32 width; Str want; } const legends[] = {
        {"{}", 720,
         "chart 330x72 plot 0,22 50,72\n"
         "text 80,28 \"a name of more than twent…\" small left middle dim\n"
         "text 0,0 \"A title that is quite a bit wider than such a small pie\" bold left top text\n"}, {R"({"labelLimit": 300})", 720,
         "chart 330x72 plot 0,22 50,72\n"
         "text 80,28 \"a name of more than twenty letters [45]\" small left middle dim\n"
         "text 0,0 \"A title that is quite a bit wider than such a small pie\" bold left top text\n"}, {R"({"labelLimit": 60})", 720,
         "chart 330x72 plot 0,22 50,72\n"
         "text 80,28 \"a name of…\" small left middle dim\n"
         "text 0,0 \"A title that is quite a bit wider than such a small pie\" bold left top text\n"},
        {R"({"labelLimit": 0})", 720,
         "chart 330x72 plot 0,22 50,72\n"
         "text 80,28 \"a name of more than twenty letters [45]\" small left middle dim\n"
         "text 0,0 \"A title that is quite a bit wider than such a small pie\" bold left top text\n"}, {R"({"labelLimit": 300})", 150,
         "chart 150x96 plot 0,22 150,72\n"
         "text 14,86 \"a name of more than t…\" small left middle dim\n"
         "text 0,0 \"A title that is quite a…\" bold left top text\n"},
    };
    for (i32 i = 0; i < countof(legends); i++) {
        Arena one = a;
        Buf b(&one, 1<<10);
        print(&b, R"({"title": "A title that is quite a bit wider than such a small pie", "height": 50,
          "data": {"values": [{"n": 1, "k": "a name of more than twenty letters [45]"}]}, "mark": "arc",
          "encoding": {"theta": {"field": "n", "type": "quantitative"},
                       "color": {"field": "k", "type": "nominal", "title": null, "legend": )");
        print(&b, legends[i].legend);
        print(&b, "}}}");
        Str scene = chartscenestr(&one, finish(&b), legends[i].width);
        expect(t, "legend labels", concat(&one, chartgrep(&one, scene, "chart"), chartgrep(&one, scene, "text")),
               legends[i].want);
    }

    // Bands without a readout, and an outline in the text's color
    Str bands = R"({"data": {"values": [{"from": 1767571200000, "to": 1767830400000}]},
      "width": 100, "height": 20,
      "layer": [{"mark": {"type": "rect", "color": "gray", "opacity": 0.2, "tooltip": null}},
                {"mark": {"type": "bar", "stroke": "canvastext", "strokeWidth": 2}},
                {"mark": {"type": "bar", "stroke": "Canvas"}}, {"mark": {"type": "bar", "stroke": "black"}}],
      "encoding": {"x": {"field": "from", "type": "temporal", "axis": null}, "x2": {"field": "to"}}})";
    expect(t, "time bands", chartscenestr(&a, bands, 300),
           "chart 100x20 plot 0,0 100,20\nname \"Heatmap\"\nrect 0,0 100,20 #808080@0.2 clip\n"
           "rect 0,1 99,19 s0 clip\nrect 0,1 99,19 w2 text clip\nrect 0,1 99,19 s0 clip\n"
           "rect 0,1 99,19 w1 bg clip\nrect 0,1 99,19 s0 clip\nrect 0,1 99,19 w1 #000000 clip\n"
           "hit box 0,1 99,19 item 1 \"from: Jan 05, 2026 | to: Jan 08, 2026\"\n"
           "hit box 0,1 99,19 item 3 \"from: Jan 05, 2026 | to: Jan 08, 2026\"\n"
           "hit box 0,1 99,19 item 5 \"from: Jan 05, 2026 | to: Jan 08, 2026\"\n");
    expect(t, "canvastext elsewhere", chartwhyof(&a, R"({"data": {"values": [{"a": 1}]},
      "mark": {"type": "bar", "color": "canvastext"}, "encoding": {"x": {"field": "a"}}})"),
           "the color canvastext isn't supported");

    // Labels as wide as the axis lets them be, but for the plot's share
    static struct { Str limit; f32 width; Str want; } const limits[] = {
        {R"("format": "")", 400, "text 120,146 \"a name that is long…\" small right middle dim\n"},
        {R"("labelLimit": 300)", 400,
         "text 180,146 \"a name that is longer than on…\" small right middle dim\n"},
        {R"("labelLimit": 300)", 1000,
         "text 300,146 \"a name that is longer than one would think, and l…\" small right middle dim\n"},
        {R"("labelLimit": 60)", 400, "text 60,146 \"a name th…\" small right middle dim\n"},
        {R"("labelLimit": 0)", 2000,
         "text 324,146 \"a name that is longer than one would think, and longer\" small right middle dim\n"},
        {R"("labelLimit": 0)", 100, "text 42,146 \"a name…\" small right middle dim\n"},
        {R"("labelLimit": -5)", 400,
         "text 120,146 \"a name that is long…\" small right middle dim\n"},
        {R"("labelLimit": "a")", 400,
         "text 120,146 \"a name that is long…\" small right middle dim\n"},
    };
    for (i32 i = 0; i < countof(limits); i++) {
        Arena one = a;
        Buf b(&one, 1<<10);
        print(&b, R"({"data": {"values": [{"k": "a name that is longer than one would think, and longer", "v": 1}]},
          "mark": "bar", "encoding": {"x": {"field": "v", "type": "quantitative", "axis": null},
                                      "y": {"field": "k", "type": "nominal", "title": null, "axis": {)");
        print(&b, limits[i].limit);
        print(&b, "}}}}");
        expect(t, "label limit", chartgrep(&one, chartscenestr(&one, finish(&b), limits[i].width), "text"), limits[i].want);
    }

    // Text around a pie stays in the plot: the pie shrinks, not the gap
    static struct { Str outer, radius; f32 width; Str want; } const pies[] = {
        {"40", "46", 300,
         "arc 50,50 r0-29 a0-3.1 s0 clip\n"
         "arc 50,50 r0-29 a3.1-6.3 s0 clip\n"
         "text 88,50 \"ab\" small center middle text clip\n"
         "text 9,50 \"abc\" small center middle text clip\n"},
        {"45", "50", 300,
         "arc 50,50 r0-29 a0-3.1 s0 clip\n"
         "arc 50,50 r0-29 a3.1-6.3 s0 clip\n"
         "text 88,50 \"ab\" small center middle text clip\n"
         "text 9,50 \"abc\" small center middle text clip\n"},
        {"45", "50", 60,
         "arc 30,30 r0-15 a0-3.1 s0 clip\n"
         "arc 30,30 r0-15 a3.1-6.3 s0 clip\n"
         "text 54,30 \"ab\" small center middle text clip\n"
         "text 9,30 \"abc\" small center middle text clip\n"},
        {"90", "80", 300,
         "arc 50,50 r0-50 a0-3.1 s0 clip\n"
         "arc 50,50 r0-50 a3.1-6.3 s0 clip\n"
         "text 94,50 \"ab\" small center middle text clip\n"
         "text 9,50 \"abc\" small center middle text clip\n"},
        {"40", "49", 500,
         "arc 50,50 r0-29 a0-3.1 s0 clip\n"
         "arc 50,50 r0-29 a3.1-6.3 s0 clip\n"
         "text 88,50 \"ab\" small center middle text clip\n"
         "text 9,50 \"abc\" small center middle text clip\n"},
        {"45", "49", 20,
         "arc 10,10 r0-5 a0-3.1 s0 clip\n"
         "arc 10,10 r0-5 a3.1-6.3 s0 clip\n"
         "text 14,10 \"ab\" small center middle text clip\n"},
    };
    for (i32 i = 0; i < countof(pies); i++) {
        Arena one = a;
        Buf b(&one, 1<<10);
        print(&b, R"({"data": {"values": [{"n": 1, "s": "ab"}, {"n": 1, "s": "abc"}]}, "height": 100,
          "encoding": {"theta": {"field": "n", "type": "quantitative", "stack": true}},
          "layer": [{"mark": {"type": "arc", "outerRadius": )");
        print(&b, pies[i].outer);
        print(&b, R"(}}, {"mark": {"type": "text", "radius": )");
        print(&b, pies[i].radius);
        print(&b, R"(}, "encoding": {"text": {"field": "s", "type": "nominal"}}}]})");
        Str scene = chartscenestr(&one, finish(&b), pies[i].width);
        expect(t, "pie text", concat(&one, chartgrep(&one, scene, "arc"), chartgrep(&one, scene, "text")), pies[i].want);
    }
}

// Marks' style as Vega-Lite draws it: no grid under a hidden axis, fill
// and stroke both, text's font size, weight, limit and lines.
static void test_chartmarkstyle(Test *t)
{
    Arena a = t->perm;

    // Reported: boxes outlined, bold 17 px labels that overflow them, as
    // Vega-Lite's do, and no grid since every axis is null
    Str boxes = R"({"$schema":"https://vega.github.io/schema/vega-lite/v5.json","description":"Two adjacent small boxes whose long text labels overflow and flow into one another","data":{"values":[{"cell":"A","label":"Lorem ipsum dolor sit amet, consectetur","x0":0.48,"x1":1.00,"xc":0.74,"y0":0.30,"y1":0.70,"yc":0.50},{"cell":"B","label":"adipiscing elit, sed do eiusmod tempor","x0":1.00,"x1":1.52,"xc":1.26,"y0":0.30,"y1":0.70,"yc":0.50}]},"width":720,"height":150,"layer":[{"mark":{"type":"rect","fill":"#f2f2f2","stroke":"#666666","strokeWidth":1.5},"encoding":{"x":{"field":"x0","type":"quantitative","scale":{"domain":[0,2]},"axis":null},"x2":{"field":"x1","type":"quantitative","scale":{"domain":[0,2]}},"y":{"field":"y0","type":"quantitative","scale":{"domain":[0,1]},"axis":null},"y2":{"field":"y1","type":"quantitative","scale":{"domain":[0,1]}}}},{"mark":{"type":"text","fontSize":17,"fontWeight":"bold","align":"center","baseline":"middle"},"encoding":{"x":{"field":"xc","type":"quantitative","scale":{"domain":[0,2]},"axis":null},"y":{"field":"yc","type":"quantitative","scale":{"domain":[0,1]},"axis":null},"text":{"field":"label","type":"nominal"},"color":{"field":"cell","type":"nominal","scale":{"domain":["A","B"],"range":["#1f4e9c","#c0392b"]},"legend":null}}}]})";
    expect(t, "style reported", chartscenestr(&a, boxes, 800),
           "chart 720x150 plot 0,0 720,150\n"
           "name \"Two adjacent small boxes whose long text labels overflow and flow into one another\"\n"
           "rect 172.8,45 360,105 #f2f2f2 clip\n"
           "rect 172.8,45 360,105 w1.5 #666666 clip\n"
           "rect 360,45 547.2,105 #f2f2f2 clip\n"
           "rect 360,45 547.2,105 w1.5 #666666 clip\n"
           "text 266.4,75 \"Lorem ipsum dolor sit amet, consectetur\" smallbold x1.55 center middle #1f4e9c clip\n"
           "text 453.6,75 \"adipiscing elit, sed do eiusmod tempor\" smallbold x1.55 center middle #c0392b clip\n"
           "hit box 172.8,45 360,105 item 0 \"x0: 0.48 | y0: 0.3 | x1: 1 | y1: 0.7\"\n"
           "hit box 360,45 547.2,105 item 2 \"x0: 1 | y0: 0.3 | x1: 1.52 | y1: 0.7\"\n"
           "hit box 85.6,65.7 447.2,84.3 item 4 \"xc: 0.74 | yc: 0.5 | cell: A | label: Lorem ipsum dolor sit amet, consectetur\"\n"
           "hit box 277.4,65.7 629.8,84.3 item 5 \"xc: 1.26 | yc: 0.5 | cell: B | label: adipiscing elit, sed do eiusmod tempor\"\n");

    // A hidden axis has no grid; a shown one's grid is drawn, or not
    // when the spec says so
    static Str const grids[][2] = {
        {R"("x": {"field": "a", "type": "quantitative", "axis": null},
            "y": {"field": "b", "type": "quantitative"})",
         "seg 14,58 74,58 w1 rule\n"
         "seg 14,38 74,38 w1 rule\n"
         "seg 14,18 74,18 w1 rule\n"
         "seg 14,18 14,58 w1 dim\n"
         "seg 9,58 14,58 w1 dim\n"
         "seg 9,38 14,38 w1 dim\n"
         "seg 9,18 14,18 w1 dim\n"},
        {R"("x": {"field": "a", "type": "quantitative", "axis": {"grid": true}},
            "y": {"field": "b", "type": "quantitative", "axis": {"grid": false}})",
         "seg 14,18 14,58 w1 rule\n"
         "seg 44,18 44,58 w1 rule\n"
         "seg 74,18 74,58 w1 rule\n"
         "seg 14,58 74,58 w1 dim\n"
         "seg 14,58 14,63 w1 dim\n"
         "seg 44,58 44,63 w1 dim\n"
         "seg 74,58 74,63 w1 dim\n"
         "seg 14,18 14,58 w1 dim\n"
         "seg 9,58 14,58 w1 dim\n"
         "seg 9,38 14,38 w1 dim\n"
         "seg 9,18 14,18 w1 dim\n"},
        {R"("x": {"field": "a", "type": "quantitative", "axis": null},
            "y": {"field": "b", "type": "quantitative", "axis": null})", ""},
        {R"("x": {"field": "c", "type": "nominal", "axis": {"grid": true}},
            "y": {"field": "b", "type": "quantitative", "axis": null})",
         "seg 15,0 15,40 w1 rule\n"
         "seg 45,0 45,40 w1 rule\n"
         "seg 0,40 60,40 w1 dim\n"
         "seg 15,40 15,45 w1 dim\n"
         "seg 45,40 45,45 w1 dim\n"},
    };
    for (i32 i = 0; i < countof(grids); i++) {
        Buf b(&a, 256);
        print(&b, R"({"data": {"values": [{"a": 1, "b": 2, "c": "p"}, {"a": 3, "b": 4, "c": "q"}]},
            "mark": "point", "width": 60, "height": 40, "encoding": {)");
        print(&b, grids[i][0]);
        print(&b, "}}");
        Str scene = chartscenestr(&a, finish(&b), 300);
        expect(t, "style grid", chartgrep(&a, scene, "seg"), grids[i][1]);
    }

    // Fill and stroke: a filled mark's fill (over color), outlined by
    // its stroke; an unfilled mark's stroke (over color)
    static Str const fills[][2] = {
        {R"({"type": "bar", "stroke": "red"})",
         "rect 2,10 38,40 s0 clip\n"
         "rect 2,10 38,40 w1 #ff0000 clip\n"},
        {R"({"type": "bar", "color": "red", "fill": "blue", "strokeWidth": 3})",
         "rect 2,10 38,40 #0000ff clip\n"},
        {R"({"type": "bar", "color": "red", "stroke": "blue", "strokeWidth": 0})",
         "rect 2,10 38,40 #ff0000 clip\n"},
        {R"({"type": "bar", "fill": "red", "stroke": "blue", "fillOpacity": 0.5,
             "strokeOpacity": 0.25, "opacity": 0.8})",
         "rect 2,10 38,40 #ff0000@0.4 clip\n"
         "rect 2,10 38,40 w1 #0000ff@0.2 clip\n"},
        {R"({"type": "point", "color": "red", "stroke": "blue"})",
         "circle 20,10 r3.1 w2 #0000ff@0.7\n"},
        {R"({"type": "point", "color": "red", "fill": "green"})",
         "circle 20,10 r3.1 #008000@0.7\n"
         "circle 20,10 r3.1 w2 #ff0000@0.7\n"},
        {R"({"type": "point", "fill": "green", "stroke": "blue", "strokeWidth": 3})",
         "circle 20,10 r3.1 #008000@0.7\n"
         "circle 20,10 r3.1 w3 #0000ff@0.7\n"},
        {R"({"type": "point", "fill": "white"})",
         "circle 20,10 r3.1 #ffffff@0.7\n"
         "circle 20,10 r3.1 w2 s0@0.7\n"},
        {R"({"type": "point", "fill": "transparent"})",
         "circle 20,10 r3.1 w2 s0@0.7\n"},
        {R"({"type": "point", "fill": "white", "fillOpacity": 0.5, "strokeOpacity": 0.2})",
         "circle 20,10 r3.1 #ffffff@0.35\n"
         "circle 20,10 r3.1 w2 s0@0.14\n"},
        {R"({"type": "point", "fill": "green", "filled": false})",
         "circle 20,10 r3.1 w2 s0@0.7\n"},
        {R"({"type": "circle", "color": "red", "stroke": "blue", "strokeWidth": 2})",
         "circle 20,10 r3.1 #ff0000@0.7\n"
         "circle 20,10 r3.1 w2 #0000ff@0.7\n"},
        {R"({"type": "square", "filled": false, "color": "red", "stroke": "blue"})",
         "square 20,10 r2.7 w2 #0000ff@0.7\n"},
        {R"({"type": "tick", "color": "red", "stroke": "blue", "fill": "green"})",
         "seg 11,10 29,10 w1 #008000 clip\n"},
        {R"({"type": "tick", "fill": "red", "fillOpacity": 0.5, "strokeOpacity": 0.1})",
         "seg 11,10 29,10 w1 #ff0000@0.5 clip\n"},
        {R"({"type": "tick", "color": "red", "stroke": "blue"})",
         "seg 11,10 29,10 w1 #ff0000 clip\n"},
        {R"({"type": "text", "color": "red", "stroke": "blue", "fill": "green"})",
         "text 20,10 \"t\" small center middle #008000 clip\n"},
    };
    for (i32 i = 0; i < countof(fills); i++) {
        Buf b(&a, 256);
        print(&b, R"({"data": {"values": [{"k": "a", "v": 3}]}, "width": 40, "height": 40,
            "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
                         "y": {"field": "v", "type": "quantitative", "axis": null},
                         "text": {"value": "t"}}, "mark": )");
        print(&b, fills[i][0]);
        print(&b, "}");
        Str scene = chartscenestr(&a, finish(&b), 300);
        Buf r(&a, 256);
        print(&r, chartgrep(&a, scene, "rect"));
        print(&r, chartgrep(&a, scene, "circle"));
        print(&r, chartgrep(&a, scene, "square"));
        print(&r, chartgrep(&a, scene, "seg"));
        print(&r, chartgrep(&a, scene, "text"));
        expect(t, "style fill", finish(&r), fills[i][1]);
    }
    Str arcs = R"({"data": {"values": [{"c": "a", "n": 1}, {"c": "b", "n": 3}]}, "height": 40,
      "mark": {"type": "arc", "stroke": "white"},
      "encoding": {"theta": {"field": "n", "type": "quantitative"},
                   "color": {"field": "c", "type": "nominal", "legend": null}}})";
    expect(t, "style arcs", chartgrep(&a, chartscenestr(&a, arcs, 300), "arc"),
           "arc 20,20 r0-20 a0-1.6 s0 clip\n"
           "arc 20,20 r0-20 a0-1.6 w1 #ffffff clip\n"
           "arc 20,20 r0-20 a1.6-6.3 s1 clip\n"
           "arc 20,20 r0-20 a1.6-6.3 w1 #ffffff clip\n");
    Str area = R"({"data": {"values": [{"x": 1, "y": 1}, {"x": 2, "y": 3}]},
      "width": 40, "height": 40, "mark": {"type": "area", "stroke": "black"},
      "encoding": {"x": {"field": "x", "type": "quantitative", "axis": null},
                   "y": {"field": "y", "type": "quantitative", "axis": null}}})";
    Str areas = chartscenestr(&a, area, 300);
    expect(t, "style area", chartgrep(&a, areas, "fill"),
           "fill 4 20,30 40,10 40,40 20,40 s0 clip\n");
    expect(t, "style area outline", chartgrep(&a, areas, "path"),
           "path 4 20,30 40,10 40,40 20,40 w1 #000000 clip\n");

    // Text's size: fontSize, else size (mark or channel value), over 11
    // px, clamped; its weight; its width limit; its lines
    static Str const texts[][2] = {
        {R"("mark": {"type": "text", "size": 22})",
         "text 100,50 \"Lorem ipsum dolor\" small x2 center middle text clip\n"
         "hit box -2,38 202,62 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "size": 22, "fontSize": 5.5})",
         "text 100,50 \"Lorem ipsum dolor\" small x0.5 center middle text clip\n"
         "hit box 74.5,47 125.5,53 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "fontSize": 1000})",
         "text 100,50 \"Lorem ipsum dolor\" small x18.18 center middle text clip\n"
         "hit box -827.3,-59.1 1027.3,159.1 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "fontSize": 11, "fontWeight": 700})",
         "text 100,50 \"Lorem ipsum dolor\" smallbold center middle text clip\n"
         "hit box 49,44 151,56 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "fontWeight": "600"})",
         "text 100,50 \"Lorem ipsum dolor\" smallbold center middle text clip\n"
         "hit box 49,44 151,56 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "fontWeight": "normal"})",
         "text 100,50 \"Lorem ipsum dolor\" small center middle text clip\n"
         "hit box 49,44 151,56 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "limit": 40})",
         "text 100,50 \"Lorem…\" small center middle text clip\n"
         "hit box 82,44 118,56 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "lineBreak": " ", "baseline": "top"})",
         "text 100,50 \"Lorem\" small center top text clip\n"
         "text 100,62 \"ipsum\" small center top text clip\n"
         "text 100,74 \"dolor\" small center top text clip\n"
         "hit box 85,50 115,86 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "lineBreak": "ip", "align": "left"})",
         "text 100,44 \"Lorem \" small left middle text clip\n"
         "text 100,56 \"sum dolor\" small left middle text clip\n"
         "hit box 100,38 154,62 item 0 \"s: Lorem ipsum dolor\"\n"},
        {R"("mark": {"type": "text", "lineBreak": " ", "baseline": "bottom",
                     "limit": 20, "fontSize": 22})",
         "text 100,2 \"…\" small x2 center bottom text clip\n"
         "text 100,26 \"…\" small x2 center bottom text clip\n"
         "text 100,50 \"…\" small x2 center bottom text clip\n"
         "hit box 94,-22 106,50 item 0 \"s: Lorem ipsum dolor\"\n"},
    };
    for (i32 i = 0; i < countof(texts); i++) {
        Buf b(&a, 256);
        print(&b, R"({"data": {"values": [{"s": "Lorem ipsum dolor"}]}, "width": 200, "height": 100,
            "encoding": {"text": {"field": "s"}}, )");
        print(&b, texts[i][0]);
        print(&b, "}");
        Str scene = chartscenestr(&a, finish(&b), 300);
        Buf r(&a, 256);
        print(&r, chartgrep(&a, scene, "text"));
        print(&r, chartgrep(&a, scene, "hit"));
        expect(t, "style text", finish(&r), texts[i][1]);
    }
    Str lines = R"({"data": {"values": [{"s": "x"}]}, "mark": "text", "width": 200, "height": 100,
      "encoding": {"text": {"value": ["one", "three"]}}})";
    expect(t, "style text array", chartgrep(&a, chartscenestr(&a, lines, 300), "text"),
           "text 100,44 \"one\" small center middle text clip\n"
           "text 100,56 \"three\" small center middle text clip\n");
    // A field's newlines are spaces, its lines only its lineBreak's; a
    // literal's are lines when an array makes them
    static Str const breaks[][2] = {
        {R"("encoding": {"text": {"field": "s"}}, "mark": "text")",
         "text 100,50 \"a b c\" small center middle text clip\n"},
        {R"("encoding": {"text": {"field": "s"}}, "mark": {"type": "text", "lineBreak": "c"})",
         "text 100,44 \"a b \" small center middle text clip\n"
         "text 100,56 \"\" small center middle text clip\n"},
        {R"("mark": {"type": "text", "text": "x\ny"})",
         "text 100,50 \"x y\" small center middle text clip\n"},
        {R"("mark": {"type": "text", "text": ["x\ny", "z"]})",
         "text 100,44 \"x y\" small center middle text clip\n"
         "text 100,56 \"z\" small center middle text clip\n"},
        {R"("encoding": {"text": {"value": "p\nq"}}, "mark": "text")",
         "text 100,50 \"p q\" small center middle text clip\n"},
        {R"("encoding": {"text": {"datum": "p\nq"}}, "mark": "text")",
         "text 100,50 \"p q\" small center middle text clip\n"},
        {R"("encoding": {"text": {"value": ["p", "q|r"]}}, "mark": {"type": "text", "lineBreak": "|"})",
         "text 100,38 \"p\" small center middle text clip\n"
         "text 100,50 \"q\" small center middle text clip\n"
         "text 100,62 \"r\" small center middle text clip\n"},
    };
    for (i32 i = 0; i < countof(breaks); i++) {
        Arena tmp = a;
        Buf   b(&tmp, 256);
        print(&b, R"({"data": {"values": [{"s": "a\nb\nc"}]}, "width": 200, "height": 100, )");
        print(&b, breaks[i][0]);
        print(&b, "}");
        Str scene = chartscenestr(&tmp, finish(&b), 300);
        expect(t, "style text breaks", chartgrep(&tmp, scene, "text"), breaks[i][1]);
    }

    // At most 16 lines a mark, and the scene has room for them all
    {
        Arena tmp = a;
        Buf   one(&tmp, 1<<10);
        print(&one, R"({"data": {"values": [{"s": ")");
        for (i32 i = 0; i < 20; i++) print(&one, i ? Str("|l") : Str("l"));
        print(&one, R"("}]}, "mark": {"type": "text", "lineBreak": "|"},
            "encoding": {"text": {"field": "s"}}})");
        Str scene = chartscenestr(&tmp, finish(&one), 300);
        iz  n     = 0;
        for (Str g = chartgrep(&tmp, scene, "text"); g.len; g = cut(g, '\n').tail) {
            n++;
        }
        expect(t, "style text 16 lines", n==16 ? Str("16") : Str("not 16"), "16");

        tmp = a;
        Buf many(&tmp, 1<<17);
        print(&many, R"({"data": {"values": [)");
        for (i32 i = 0; i < 1200; i++) {
            print(&many, i ? Str(",") : Str(""));
            print(&many, R"({"x": )");
            print(&many, (i64)i);
            print(&many, R"(, "s": "ab|ab|ab|ab|ab|ab|ab|ab|ab|ab"})");
        }
        print(&many, R"(]}, "mark": {"type": "text", "lineBreak": "|"},
            "encoding": {"x": {"field": "x", "type": "quantitative"},
                         "text": {"field": "s"}}})");
        ChartScene sc    = chartscened(&tmp, finish(&many), 300);
        iz         texts = 0;
        for (iz i = 0; i < sc.len; i++) {
            texts += sc.items[i].kind==CI_TEXT && sc.items[i].clip;
        }
        expect(t, "style text room", sc.why.data ? sc.why : texts==12000 ? Str("12000") : Str("short"),
               "12000");
    }

    Str sized = R"({"data": {"values": [{"s": "Lorem"}]}, "width": 200, "height": 100,
      "mark": {"type": "text", "fontWeight": "bolder", "fontSize": 20},
      "encoding": {"text": {"field": "s"}, "size": {"value": 33}}})";
    expect(t, "style text size channel", chartgrep(&a, chartscenestr(&a, sized, 300), "text"),
           "text 100,50 \"Lorem\" smallbold x3 center middle text clip\n");
}

// Outlines: a hollow point's ring by its color field, a bar clamped at
// the plot without an edge there, and a thick outline as one rect
static void test_chartoutlines(Test *t)
{
    Arena a = t->perm;

    Str hollow = R"({"data": {"values": [{"k": "a", "v": 1}, {"k": "b", "v": 3}]},
      "width": 40, "height": 40, "mark": {"type": "point", "fill": "red"},
      "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
                   "y": {"field": "v", "type": "quantitative", "axis": null},
                   "color": {"field": "k", "type": "nominal"}}})";
    expect(t, "outline hollow color", chartgrep(&a, chartscenestr(&a, hollow, 300), "circle"),
           "circle 10,30 r3.1 #ff0000@0.7\n"
           "circle 10,30 r3.1 w2 s0@0.7\n"
           "circle 30,10 r3.1 #ff0000@0.7\n"
           "circle 30,10 r3.1 w2 s1@0.7\n"
           "circle 61,24 r4 w2 s0\n"
           "circle 61,40 r4 w2 s1\n");

    Str clamped = R"({"data": {"values": [{"k": "a", "v": 9}]}, "width": 40, "height": 40,
      "mark": {"type": "bar", "stroke": "black", "strokeWidth": 2},
      "encoding": {"x": {"field": "k", "type": "nominal", "axis": null},
                   "y": {"field": "v", "type": "quantitative", "axis": null,
                         "scale": {"domain": [0, 5]}}}})";
    expect(t, "outline clamped", chartgrep(&a, chartscenestr(&a, clamped, 300), "rect"),
           "rect 2,0 38,40 s0 clip\n"
           "rect 2,-6 38,40 w2 #000000 clip\n");

    // Strips 20 wide on a rect 5 wide: one rect, from 10 left of it to
    // 10 right; a thin stroke on a wide rect: its four sides
    static f32 const frames[][6] = {
        {10, 10, 15, 40, 20, 1},
        {10, 10, 100, 40, 2, 1},
        {10, 10, 100, 11, 4, 2},
    };
    static Str const want[] = {
        "0,0 25,50\n",
        "9,9 101,11\n9,39 101,41\n9,11 11,39\n99,11 101,39\n",
        "8,8 102,13\n",
    };
    for (i32 i = 0; i < countof(frames); i++) {
        f32 const *v = frames[i];
        ChartFrame f = chartframe(v[0], v[1], v[2], v[3], v[4], v[5]);
        Buf        b(&a, 256);
        for (i32 k = 0; k < f.n; k++) {
            printscenept(&b, f.x0[k], f.y0[k]);
            putbyte(&b, ' ');
            printscenept(&b, f.x1[k], f.y1[k]);
            putbyte(&b, '\n');
        }
        expect(t, "outline frame", finish(&b), want[i]);
    }
}

// What XY charts need of charts (diagram.cpp): bars beside others and lying
// ones, a legend with each series' own mark, dots that are whole at the
// plot's sides, lines that end where a value is missing, labels in lines, and
// axes of whole numbers or reversed ones.
static void test_chartseries(Test *t)
{
    static struct { Str name, of; f32 width; Str spec, want; } const cases[] = {
        {"yOffset", "rect", 200, R"({"data": {"values": [{"c": "x", "g": "a", "v": 3},
            {"c": "x", "g": "b", "v": 1}, {"c": "y", "g": "a", "v": 2}, {"c": "y", "g": "b", "v": 4}]},
          "mark": "bar", "height": 80, "encoding": {"y": {"field": "c"}, "yOffset": {"field": "g"},
            "x": {"field": "v", "type": "quantitative"}, "color": {"field": "g", "legend": null}}})",
         "rect 14,20 153.5,38 s0 clip\nrect 14,38 60.5,56 s1 clip\nrect 14,60 107,78 s0 clip\n"
         "rect 14,78 200,96 s1 clip\n"},
        {"yOffset in what is said", "hit", 200, R"({"data": {"values": [{"c": "x", "g": "a", "v": 3},
            {"c": "x", "g": "b", "v": 1}]}, "mark": "bar", "height": 80, "encoding": {
            "y": {"field": "c"}, "yOffset": {"field": "g"}, "x": {"field": "v", "type": "quantitative"}}})",
         "hit box 14,22 153.5,58 item 3 \"c: x | v: 3 | g: a\"\n"
         "hit box 14,58 60.5,94 item 4 \"c: x | v: 1 | g: b\"\n"},
        {"stacks beside others along y", "rect", 200, R"({"data": {"values": [{"c": "x", "g": "a", "s": 1, "v": 3},
            {"c": "x", "g": "a", "s": 2, "v": 1}, {"c": "x", "g": "b", "s": 1, "v": 2}]},
          "mark": "bar", "height": 80, "encoding": {"y": {"field": "c"}, "yOffset": {"field": "g"},
            "x": {"field": "v", "type": "quantitative"}, "color": {"field": "s", "type": "nominal", "legend": null}}})",
         "rect 14,22 153.5,58 s0 clip\nrect 153.5,22 200,58 s1 clip\nrect 14,58 107,94 s0 clip\n"},
        {"yOffset where y has no bands", "square", 200, R"({"data": {"values": [{"c": 1, "g": "a", "v": 3},
            {"c": 2, "g": "b", "v": 1}]}, "mark": "square", "height": 80, "encoding": {
            "y": {"field": "c", "type": "quantitative"}, "yOffset": {"field": "g"},
            "x": {"field": "v", "type": "quantitative"}}})",
         "square 153.5,58 r2.7 s0@0.7\nsquare 60.5,18 r2.7 s0@0.7\n"},
        {"bars that stand", "rect", 200, R"({"data": {"values": [{"a": 1, "b": 3}, {"a": 2, "b": 1}]}, "mark": "bar",
          "height": 80, "encoding": {"x": {"field": "a", "type": "quantitative"}, "y": {"field": "b", "type": "quantitative"}}})",
         "rect 97,38 117,98 s0 clip\nrect 190,78 200,98 s0 clip\n"},
        {"bars that lie", "rect", 200, R"({"data": {"values": [{"a": 1, "b": 3}, {"a": 2, "b": 1}]},
          "mark": {"type": "bar", "orient": "horizontal"}, "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative"}, "y": {"field": "b", "type": "quantitative"}}})",
         "rect 14,28 107,48 s0 clip\nrect 14,68 200,88 s0 clip\n"},
        {"a legend of bars and a line", "", 300, R"({"data": {"values": [{"c": "x", "s": "A", "v": 3},
            {"c": "x", "s": "B", "v": 1}, {"c": "x", "s": "C", "v": 2}]}, "height": 80, "encoding": {
            "x": {"field": "c", "axis": null}, "y": {"field": "v", "type": "quantitative", "axis": null},
            "color": {"field": "s"}}, "layer": [
            {"transform": [{"filter": {"field": "s", "oneOf": ["C", "A"]}}], "mark": "bar"},
            {"transform": [{"filter": {"field": "s", "equal": "B"}}], "mark": {"type": "line", "point": true}}]})",
         "chart 300x80 plot 0,0 264,80\nname \"Bar chart by s\"\nrect 13.2,40 250.8,80 s0 clip\n"
         "rect 13.2,13.3 250.8,40 s2 clip\ncircle 132,66.7 r3.1 s1\n"
         "text 280,0 \"s\" text left top text\nrect 280,19 290,29 s0\n"
         "text 294,24 \"A\" small left middle dim\nseg 280,40 290,40 w2 s1\n"
         "text 294,40 \"B\" small left middle dim\nrect 280,51 290,61 s2\n"
         "text 294,56 \"C\" small left middle dim\n"
         "hit box 13.2,40 250.8,80 item 0 \"c: x | v: 3 | s: A\"\n"
         "hit box 13.2,13.3 250.8,40 item 1 \"c: x | v: 2 | s: C\"\n"
         "hit point 132,66.7 item 2 \"c: x | v: 1 | s: B\"\n"},
        {"a legend of lines under points", "seg", 300, R"({"data": {"values": [{"c": "x", "s": "A", "v": 3},
            {"c": "y", "s": "A", "v": 1}, {"c": "x", "s": "B", "v": 2}]}, "height": 80, "encoding": {
            "x": {"field": "c", "axis": null}, "y": {"field": "v", "type": "quantitative", "axis": null},
            "color": {"field": "s"}}, "layer": [{"mark": "line"}, {"mark": "point"}]})",
         "seg 280,24 290,24 w2 s0\nseg 280,40 290,40 w2 s1\n"},
        {"what is at the plot's sides, and past them", "", 200, R"({"data": {"values": [{"a": 0, "b": 0, "s": 1},
            {"a": 10, "b": 10, "s": 1}, {"a": 5, "b": 5, "s": 2}, {"a": 11, "b": 5, "s": 2}]},
          "mark": {"type": "line", "point": true}, "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative", "axis": null, "scale": {"domain": [0, 10]}},
            "y": {"field": "b", "type": "quantitative", "axis": null}, "color": {"field": "s", "type": "nominal", "legend": null}}})",
         "chart 200x80 plot 0,0 200,80\nname \"Line chart by s\"\npath 2 0,80 200,0 w2 s0\n"
         "circle 0,80 r3.1 s0\ncircle 200,0 r3.1 s0\npath 2 100,40 220,40 w2 s1 clip\n"
         "circle 100,40 r3.1 s1\ncircle 220,40 r3.1 s1 clip\n"
         "hit point 0,80 item 1 \"a: 0 | b: 0 | s: 1\"\n"
         "hit point 200,0 item 2 \"a: 10 | b: 10 | s: 1\"\n"
         "hit point 100,40 item 4 \"a: 5 | b: 5 | s: 2\"\n"
         "hit point 220,40 item 5 \"a: 11 | b: 5 | s: 2\"\n"},
        {"a line where values are missing", "", 200, R"({"data": {"values": [{"a": 0, "b": 0}, {"a": 1, "b": 4},
            {"a": 2, "b": null}, {"a": 3, "b": 4}, {"a": 4, "b": null}, {"a": 6, "b": 0}, {"a": 5, "b": 2}, {"a": 7}]},
          "mark": "line", "height": 80, "encoding": {"x": {"field": "a", "type": "quantitative", "axis": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "chart 200x80 plot 0,0 200,80\nname \"Line chart\"\npath 2 0,80 20,0 w2 s0\n"
         "path 2 100,40 120,80 w2 s0\ncircle 60,0 r3.1 s0\n"
         "hit point 0,80 item -1 \"a: 0 | b: 0\"\nhit point 20,0 item -1 \"a: 1 | b: 4\"\n"
         "hit point 60,0 item 2 \"a: 3 | b: 4\"\nhit point 100,40 item -1 \"a: 5 | b: 2\"\n"
         "hit point 120,80 item -1 \"a: 6 | b: 0\"\n"},
        {"a line that goes on over them", "path", 200, R"({"data": {"values": [{"a": 0, "b": 0}, {"a": 1, "b": 4},
            {"a": 2, "b": null}, {"a": 4, "b": 2}]}, "mark": {"type": "line", "invalid": "filter"}, "height": 80,
          "encoding": {"x": {"field": "a", "type": "quantitative", "axis": null}, "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "path 3 0,80 50,0 200,40 w2 s0\n"},
        {"areas where values are missing", "", 200, R"({"data": {"values": [{"a": 0, "b": 1}, {"a": 1, "b": 4},
            {"a": 2, "b": null}, {"a": 3, "b": 4}, {"a": 4, "b": null}, {"a": 5, "b": 4}, {"a": 6, "b": 2}]},
          "mark": "area", "height": 80, "encoding": {"x": {"field": "a", "type": "quantitative", "axis": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "chart 200x80 plot 0,0 200,80\nname \"Area chart\"\n"
         "fill 4 0,60 33.3,0 33.3,80 0,80 s0 clip\n"
         "fill 4 166.7,0 200,40 200,80 166.7,80 s0 clip\ncircle 100,0 r3.1 s0\n"
         "hit point 0,60 item -1 \"a: 0 | b: 1\"\nhit point 33.3,0 item -1 \"a: 1 | b: 4\"\n"
         "hit point 100,0 item 2 \"a: 3 | b: 4\"\nhit point 166.7,0 item -1 \"a: 5 | b: 4\"\n"
         "hit point 200,40 item -1 \"a: 6 | b: 2\"\n"},
        {"one value of a line", "", 200, R"({"data": {"values": [{"a": "x", "b": 1}]}, "mark": "line", "height": 80,
          "encoding": {"x": {"field": "a", "axis": null}, "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "chart 200x80 plot 0,0 200,80\nname \"Line chart\"\ncircle 100,0 r3.1 s0\n"
         "hit point 100,0 item 0 \"a: x | b: 1\"\n"},
        {"labels in lines", "text", 240, R"({"data": {"values": [{"c": "Week 1", "v": 1},
            {"c": "the second week of it all, and more", "v": 2}, {"c": "  Donaudampfschifffahrt  Company ", "v": 2}, {"c": "", "v": 1}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": "When"},
            "y": {"field": "v", "type": "quantitative", "axis": null}}})",
         "text 30,87 \"Week 1\" small center top dim\ntext 90,87 \"the\" small center top dim\n"
         "text 90,99 \"second\" small center top dim\n"
         "text 90,111 \"week of…\" small center top dim\n"
         "text 150,87 \"Donaudam…\" small center top dim\n"
         "text 150,99 \"Company\" small center top dim\ntext 210,87 \"\" small center top dim\n"
         "text 120,127 \"When\" text center top text\n"},
        {"labels that break in words", "text", 240, R"({"data": {"values": [{"c": "payment-gateway"}, {"c": "/api/v1/products"},
            {"c": "data_management_service_of_all"}, {"c": "人力资源管理部门（产品研发）"}]}, "mark": "bar", "height": 80, "encoding": {
            "x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 30,87 \"payment-\" small center top dim\n"
         "text 30,99 \"gateway\" small center top dim\n"
         "text 90,87 \"/api/v1/\" small center top dim\n"
         "text 90,99 \"products\" small center top dim\n"
         "text 150,87 \"data_\" small center top dim\n"
         "text 150,99 \"manageme…\" small center top dim\n"
         "text 150,111 \"service_…\" small center top dim\n"
         "text 210,87 \"人力资源管理部门\" small center top dim\n"
         "text 210,99 \"（产品研发）\" small center top dim\n"},
        {"labels that break at blanks first", "text", 120, R"({"data": {"values": [{"c": "a max-rate"}, {"c": "a-b max"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 30,87 \"a\" small center top dim\ntext 30,99 \"max-rate\" small center top dim\n"
         "text 90,87 \"a-b max\" small center top dim\n"},
        {"labels left out, the others in more lines", "text", 242, R"({"data": {"values": [{"c": "category 10"},
            {"c": "category 11"}, {"c": "category 12"}, {"c": "category 13"}, {"c": "category 14"}, {"c": "category 15"},
            {"c": "category 16"}, {"c": "category 17"}, {"c": "category 18"}, {"c": "category 19"}, {"c": "category 20, the last"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 11,87 \"ca\u2026\" small center top dim\n"
         "text 77,87 \"category\" small center top dim\ntext 77,99 \"13\" small center top dim\n"
         "text 143,87 \"category\" small center top dim\ntext 143,99 \"16\" small center top dim\n"
         "text 209,87 \"category\" small center top dim\ntext 209,99 \"19\" small center top dim\n"},
        {"numbers whole on each line", "text", 240, R"({"data": {"values": [{"c": "$25,000–$49,999"}, {"c": "$50,000-$74,999"},
            {"c": "1.5e-7"},
            {"c": "12:30-13:45"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 30,87 \"$25,000–\" small center top dim\ntext 30,99 \"$49,999\" small center top "
         "dim\ntext 90,87 \"$50,000-\" small center top dim\ntext 90,99 \"$74,999\" small center top "
         "dim\ntext 150,87 \"1.5e-7\" small center top dim\ntext 210,87 \"12:30-\" small center top "
         "dim\ntext 210,99 \"13:45\" small center top dim\n"},
        {"numbers left out for others", "text", 240, R"({"data": {"values": [{"c": "Average"}, {"c": "2016"}, {"c": "2017"}, {"c": "2018"},
            {"c": "2019"}, {"c": "2020"}, {"c": "2021"}, {"c": "2022"}, {"c": "2023"},
            {"c": "2024"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 12,87 \"Ave…\" small center top dim\ntext 60,87 \"2017\" small center top dim\n"
         "text 108,87 \"2019\" small center top dim\ntext 156,87 \"2021\" small center top dim\n"
         "text 204,87 \"2023\" small center top dim\n"},
        {"numbers with units", "text", 240, R"({"data": {"values": [{"c": "100ms"}, {"c": "1000 ms"}, {"c": "10000ms"},
            {"c": "110000ms"}, {"c": "120000ms"}, {"c": "90000ms"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 20,87 \"100ms\" small center top dim\ntext 100,87 \"10000ms\" small center top dim\n"
         "text 180,87 \"120000ms\" small center top dim\n"},
        {"numbers that would break at their marks", "text", 200, R"({"data": {"values": [{"c": "£100,000"}, {"c": "€200.000"},
            {"c": "₹12,34,567"}, {"c": "12:30:45"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 25,87 \"£100,000\" small center top dim\ntext 125,87 \"₹12,34,567\" small center top "
         "dim\n"},
        {"no part of a number", "text", 120, R"({"data": {"values": [{"c": "Count 1234567 of them"},
            {"c": "version-1234567890"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 30,87 \"Count\" small center top dim\ntext 30,99 \"1234567\" small center top dim\n"
         "text 30,111 \"of them\" small center top dim\ntext 90,87 \"version-\" small center top "
         "dim\ntext 90,99 \"…\" small center top dim\n"},
        {"a number in parts, as it has a word", "text", 120, R"({"data": {"values": [{"c": "10,000,000 rows"},
            {"c": "n=1,234,567"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "text 30,87 \"10,000,\" small center top dim\ntext 30,99 \"000 rows\" small center top dim\n"
         "text 90,87 \"n=\" small center top dim\ntext 90,99 \"1,234,567\" small center top dim\n"},
        {"numbers on a log axis", "text", 240, R"({"data": {"values": [{"a": 10, "b": 1}, {"a": 100, "b": 100},
            {"a": 100000, "b": 1000000}]}, "mark": "point", "height": 160, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"type": "log"}, "title": null},
            "y": {"field": "b", "type": "quantitative", "scale": {"type": "log"}, "title": null}}})",
         "text 44,173 \"10\" small center top dim\ntext 191,173 \"10,000\" small center top dim\n"
         "text 36,166 \"1\" small right middle dim\ntext 36,112.7 \"100\" small right middle dim\n"
         "text 36,59.3 \"10,000\" small right middle dim\ntext 36,6 \"1M\" small right middle dim\n"},
        {"numbers past all suffixes on a log axis", "text", 240, R"({"data": {"values": [{"b": 1}, {"b": 1e30}]},
          "mark": "point", "height": 160, "encoding": {
            "y": {"field": "b", "type": "quantitative", "scale": {"type": "log"}, "title": null}}})",
         "text 30,166 \"1\" small right middle dim\ntext 30,123.3 \"1e+8\" small right middle dim\n"
         "text 30,80.7 \"1e+16\" small right middle dim\ntext 30,38 \"1e+24\" small right middle dim\n"},
        {"sums that are too large", "text", 300, R"({"data": {"values": [{"a": "x", "b": 1e308},
            {"a": "x", "b": 1e308}, {"a": "y", "b": -1e308}, {"a": "y", "b": -1e308}, {"a": "z", "b": 3}]},
          "mark": "bar", "height": 80, "encoding": {"y": {"field": "a", "title": null},
            "x": {"aggregate": "sum", "field": "b", "type": "ordinal", "title": null}}})",
         "text 61.7,93 \"-Infinity\" small center top dim\ntext 157,93 \"3\" small center top dim\n"
         "text 252.3,93 \"Infinity\" small center top dim\ntext 6,19.3 \"x\" small right middle dim\n"
         "text 6,46 \"y\" small right middle dim\ntext 6,72.7 \"z\" small right middle dim\n"},
        {"labels left out that would need more lines", "chart", 60, R"({"data": {"values": [{"c": "a0"},
            {"c": "more words 1"}, {"c": "a2"}]}, "mark": "bar", "height": 80, "encoding": {
            "x": {"field": "c", "sort": null, "title": null}, "y": {"value": 0}}})",
         "chart 60x99 plot 0,0 60,80\n"},
        {"numbers wider than their chart", "text", 300, R"({"data": {"values": [{"v": 1000000}, {"v": 1000002}]},
          "mark": "point", "width": 40, "height": 20, "encoding": {"x": {"field": "v", "type": "quantitative",
            "scale": {"zero": false}, "title": null}}})",
         ""},
        {"numbers without room at the side", "text", 90, R"({"data": {"values": [{"v": 0}, {"v": 1}]},
          "mark": "point", "height": 40, "encoding": {"y": {"field": "v", "type": "quantitative", "title": null,
            "axis": {"format": ".9f"}}}})",
         ""},
        {"no height for labels left out", "text", 140, R"({"data": {"values": [{"c": "a"}, {"c": "three words long 1"},
            {"c": "b"}, {"c": "three words long 2"}, {"c": "c"}, {"c": "three words long 3"}, {"c": "d"},
            {"c": "three words long 4"}, {"c": "e"}, {"c": "three words long 5"}, {"c": "f"}, {"c": "three words long 6"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": "Day"}, "y": {"value": 0}}})",
         "text 5.8,87 \"a\" small center top dim\ntext 75.8,87 \"d\" small center top dim\n"
         "text 70,103 \"Day\" text center top text\n"},
        {"nothing of a label to show", "text", 120, R"({"data": {"values": [{"c": "a"}, {"c": "1234567890abcd 1234567890abcd"}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "sort": null, "title": "Day"}, "y": {"value": 0}}})",
         "text 30,87 \"a\" small center top dim\ntext 60,103 \"Day\" text center top text\n"},
        {"numbers at rows", "text", 140, R"({"data": {"values": [{"c": "12345678901234567"}, {"c": "123,456"},
            {"c": "a word or two more"}, {"c": "row 1234567890"}, {"c": "a 1234ms or more"}]}, "mark": "bar", "height": 80, "encoding": {
            "y": {"field": "c", "sort": null, "title": null}, "x": {"value": 0}}})",
         "text 42,30 \"123,456\" small right middle dim\ntext 42,46 \"a word…\" small right middle "
         "dim\ntext 42,62 \"row…\" small right middle dim\ntext 42,78 \"a…\" small right middle "
         "dim\n"},
        {"figures at both ends", "text", 260, R"({"data": {"values": [{"a": 1234567890.25, "b": 1}, {"a": 1234567890.5, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {"y": {"field": "b", "type": "quantitative", "axis": null}, "x": {"field": "a",
            "type": "quantitative", "scale": {"zero": false, "nice": false}, "axis": {"format": ",.2f", "tickCount": 2, "title": null}}}})",
         "text 52,87 \"1,234,567,890.30\" small center top dim\ntext 260,87 \"1,234,567,890.50\" "
         "small right top dim\n"},
        {"figures where one has room", "text", 122, R"({"data": {"values": [{"a": 1234567890.25, "b": 1}, {"a": 1234567890.5, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {"y": {"field": "b", "type": "quantitative", "axis": null}, "x": {"field": "a",
            "type": "quantitative", "scale": {"zero": false, "nice": false}, "axis": {"format": ",.2f", "tickCount": 2, "title": null}}}})",
         "text 24.4,87 \"1,234,567,890.30\" small left top dim\n"},
        {"figures where none has", "text", 110, R"({"data": {"values": [{"a": 1234567890.25, "b": 1}, {"a": 1234567890.5, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {"y": {"field": "b", "type": "quantitative", "axis": null}, "x": {"field": "a",
            "type": "quantitative", "scale": {"zero": false, "nice": false}, "axis": {"format": ",.2f", "tickCount": 2, "title": null}}}})",
         ""},
        {"labels that need no more lines", "text", 240, R"({"data": {"values": [{"c": "Week 1", "v": 1},
            {"c": "Week 2", "v": 2}]}, "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "title": "When"},
            "y": {"field": "v", "type": "quantitative", "axis": null}}})",
         "text 60,87 \"Week 1\" small center top dim\n"
         "text 180,87 \"Week 2\" small center top dim\n"
         "text 120,103 \"When\" text center top text\n"},
        {"a label with no room at the end", "text", 90, R"({"data": {"values": [{"c": "Monday 1"}, {"c": "Monday 2"},
            {"c": "Monday 3"}, {"c": "Monday 4"}, {"c": "Monday 5"}, {"c": "Monday 6"}, {"c": "Monday 7"},
            {"c": "Monday 8"}, {"c": "Monday 9"}]}, "mark": "bar", "height": 80, "encoding": {
            "x": {"field": "c", "title": null}, "y": {"value": 0}}})",
         "text 65,87 \"Monday 7\" small center top dim\n"},
        {"a legend that goes lower than its plot", "text", 240, R"({"data": {"values": [{"b": 0, "s": "A"}, {"b": 9e4, "s": "B"},
            {"b": 0, "s": "C"}, {"b": 0, "s": "D"}]}, "mark": "point", "height": 40, "encoding": {
            "x": {"field": "b", "type": "quantitative", "title": "Some title that is rather long"},
            "y": {"field": "b", "type": "quantitative", "title": null}, "color": {"field": "s", "title": null}}})",
         "text 50,53 \"0\" small center top dim\ntext 127,53 \"50,000\" small center top dim\n"
         "text 204,53 \"100,000\" small right top dim\n"
         "text 127,69 \"Some title that is rather l…\" text center top text\n"
         "text 42,46 \"0\" small right middle dim\ntext 42,26 \"50,000\" small right middle dim\n"
         "text 42,6 \"100,000\" small right middle dim\ntext 234,12 \"A\" small left middle dim\n"
         "text 234,28 \"B\" small left middle dim\ntext 234,44 \"C\" small left middle dim\n"
         "text 234,60 \"D\" small left middle dim\n"},
        {"an axis of whole numbers", "text", 240, R"({"data": {"values": [{"a": 1, "b": 1}, {"a": 2, "b": 2}]},
          "mark": "point", "height": 200, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"zero": false}, "axis": {"tickMinStep": 1}, "title": null},
            "y": {"field": "b", "type": "quantitative", "axis": {"tickMinStep": 1}, "title": null}}})",
         "text 14,213 \"1\" small center top dim\ntext 240,213 \"2\" small right top dim\n"
         "text 6,206 \"0\" small right middle dim\ntext 6,106 \"1\" small right middle dim\n"
         "text 6,6 \"2\" small right middle dim\n"},
        {"an axis with none there", "text", 240, R"({"data": {"values": [{"a": 1.25, "b": 1}, {"a": 1.75, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"zero": false, "nice": false}, "axis": {"tickMinStep": 1}, "title": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})", ""},
        {"steps far longer than the axis", "seg", 240, R"({"data": {"values": [{"a": 2015, "b": 1}, {"a": 2017, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"zero": false, "nice": false}, "axis": {"tickMinStep": 1e14}, "title": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "seg 0,80 240,80 w1 dim\n"},
        {"a reversed axis", "text", 240, R"({"data": {"values": [{"a": 1000, "b": 1}, {"a": 5000, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"zero": false, "reverse": true}, "title": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "text 240,87 \"1,000\" small right top dim\ntext 180,87 \"2,000\" small center top dim\n"
         "text 120,87 \"3,000\" small center top dim\ntext 60,87 \"4,000\" small center top dim\n"
         "text 0,87 \"5,000\" small left top dim\n"},
        {"a reversed axis with less room", "text", 90, R"({"data": {"values": [{"a": 1000, "b": 1}, {"a": 5000, "b": 2}]},
          "mark": "point", "height": 80, "encoding": {
            "x": {"field": "a", "type": "quantitative", "scale": {"zero": false, "reverse": true}, "title": null},
            "y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "text 90,87 \"0\" small right top dim\ntext 30,87 \"4,000\" small center top dim\n"},
        {"colors", "rect", 100, R"({"data": {"values": [{"b": 1}]}, "height": 80,
          "mark": {"type": "bar", "color": "red"}, "encoding": {"y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "rect 5,0 95,80 #ff0000 clip\n"},
        {"colors that are hues", "rect", 100, R"({"usermeta": {"hues": true}, "data": {"values": [{"b": 1}]}, "height": 80,
          "mark": {"type": "bar", "color": "red"}, "encoding": {"y": {"field": "b", "type": "quantitative", "axis": null}}})",
         "rect 5,0 95,80 hue#ff0000 clip\n"},
        {"a reversed y axis", "text", 240, R"({"data": {"values": [{"a": 1, "b": 0}, {"a": 2, "b": 10}]},
          "mark": "point", "height": 80, "encoding": {"x": {"field": "a", "type": "quantitative", "axis": null},
            "y": {"field": "b", "type": "quantitative", "scale": {"reverse": true}, "title": null}}})",
         "text 12,6 \"0\" small right middle dim\ntext 12,46 \"5\" small right middle dim\n"
         "text 12,86 \"10\" small right middle dim\n"},
        {"seven rows", "text", 240, R"({"data": {"values": [{"c": "a", "v": 1}, {"c": "b", "v": 1}, {"c": "c", "v": 1},
            {"c": "d", "v": 1}, {"c": "e", "v": 1}, {"c": "f", "v": 1}, {"c": "g", "v": 1}]},
          "mark": "bar", "height": 140, "encoding": {"y": {"field": "c", "title": null},
            "x": {"field": "v", "type": "quantitative", "axis": null}}})",
         "text 6,16 \"a\" small right middle dim\ntext 6,36 \"b\" small right middle dim\n"
         "text 6,56 \"c\" small right middle dim\ntext 6,76 \"d\" small right middle dim\n"
         "text 6,96 \"e\" small right middle dim\ntext 6,116 \"f\" small right middle dim\n"
         "text 6,136 \"g\" small right middle dim\n"},
        {"seven columns", "text", 240, R"({"data": {"values": [{"c": "a", "v": 1}, {"c": "b", "v": 1}, {"c": "c", "v": 1},
            {"c": "d", "v": 1}, {"c": "e", "v": 1}, {"c": "f", "v": 1}, {"c": "g", "v": 1}]},
          "mark": "bar", "height": 80, "encoding": {"x": {"field": "c", "title": null},
            "y": {"field": "v", "type": "quantitative", "axis": null}}})",
         "text 17.1,87 \"a\" small center top dim\ntext 51.4,87 \"b\" small center top dim\n"
         "text 85.7,87 \"c\" small center top dim\ntext 120,87 \"d\" small center top dim\n"
         "text 154.3,87 \"e\" small center top dim\ntext 188.6,87 \"f\" small center top dim\n"
         "text 222.9,87 \"g\" small center top dim\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   s = chartscenestr(&a, cases[i].spec, cases[i].width);
        expect(t, concat(&a, "series: ", cases[i].name), chartgrep(&a, s, cases[i].of), cases[i].want);
    }

    // A chart is as much higher as its labels need, and its title goes down
    Arena      a    = t->perm;
    Str        spec = R"({"data": {"values": [{"c": "one two three", "v": 1}, {"c": "b", "v": 2}]},
      "mark": "bar", "encoding": {"x": {"field": "c", "title": "When"}, "y": {"field": "v", "type": "quantitative", "axis": null}}})";
    ChartScene wide = chartscened(&a, spec, 300);
    ChartScene thin = chartscened(&a, spec, 80);
    expect(t, "series: higher by its labels", istr(&a, (i32)(thin.h - wide.h)), "24");
}

// An expression evaluated with no data, as JavaScript would print it,
// strings in quotes; or the reason it isn't parsed.
static Str chartexprstr(Arena *a, Str src)
{
    Arena       scratch = carve(a, 1<<16);
    ChartParser p       = {};
    p.perm    = a;
    p.scratch = &scratch;
    p.fields  = chartalloc<ChartField>(&scratch, CHART_FIELDMAX);
    ChartExpr *e = chartexpr(&p, src);
    if (!e) {
        return whystr(a, &p.why);
    }
    ChartTable t  = {};
    ChartWhy   w  = {};
    ChartEval  ev = {&t, 0, a, &w};
    ChartVal   v  = chartevalx(&ev, e);
    Str        s  = charttostr(&ev, v);
    Buf        b(a, 64);
    if (v.type == CV_STR) putbyte(&b, '"');
    print(&b, s);
    if (v.type == CV_STR) putbyte(&b, '"');
    return finish(&b);
}

// A spec's x values, prepared (with CSV data from csv when given): per
// layer, the x channel's settled type, then each mark's value (text, a
// number, an ISO time, or null), layers apart by " | "; or the reason it
// isn't drawn.
static Str chartxvalues(Arena *a, Str spec, Str csv = {})
{
    Buf         b(a, 1<<12);  // the rest given back
    Arena       perm    = *a;
    Arena       scratch = carve(&perm, 1<<22);
    Str         w       = {};
    ChartSpec  *s       = chartparse(&perm, scratch, spec, 1, &w);
    ChartTable *t       = s && csv.data ? chartload(&perm, scratch, s, csv, &w) : 0;
    ChartPrep  *p       = s && (t || !csv.data) ? chartprepare(&perm, scratch, s, t, &w) : 0;
    if (!p) {
        print(&b, w);
        return finish(&b);
    }
    for (i32 k = 0; k < p->nlayers; k++) {
        ChartPL *pl = p->layers + k;
        if (k) print(&b, " | ");
        print(&b, charttypeletters[pl->type[CC_X]]);
        for (iz i = 0; i < pl->n; i++) {
            ChartMk *m = pl->mk + i;
            putbyte(&b, ' ');
            if (m->s[CC_X].data) {
                print(&b, m->s[CC_X]);
            } else if (m->v[CC_X] != m->v[CC_X]) {
                print(&b, "null");
            } else if (pl->type[CC_X] == CT_TEMPORAL) {
                printiso(&b, (i64)m->v[CC_X]);
            } else {
                printjsonnum(&b, m->v[CC_X]);
            }
        }
    }
    return finish(&b);
}

// A spec with values (or CSV data) and transforms, its field r on x, as
// chartxvalues gives it.
static Str chartcalcstr(Arena *a, Str values, Str xforms, Str type = {}, Str csv = {})
{
    Buf src(a, 1<<10);
    print(&src, R"({"data": )");
    if (csv.data) {
        print(&src, R"({"url": "d.csv"})");
    } else {
        print(&src, R"({"values": )");
        print(&src, values);
        putbyte(&src, '}');
    }
    print(&src, R"(, "transform": )");
    print(&src, xforms);
    print(&src, R"(, "mark": "point", "encoding": {"x": {"field": "r")");
    if (type.len) {
        print(&src, R"(, "type": ")");
        print(&src, type);
        putbyte(&src, '"');
    }
    print(&src, "}}}");
    return chartxvalues(a, finish(&src), csv);
}

// Expressions: parsing and its reasons, each operator and function as
// JavaScript's, filters and calculate
static void test_chartexpr(Test *t)
{
    Arena a = t->perm;

    static Str const cases[][2] = {
        // Literals
        {"42", "42"},
        {" 1.5e3 ", "1500"},
        {".25", "0.25"},
        {"5.", "5"},
        {"1e999", "Infinity"},
        {"'it\\'s'", "\"it's\""},
        {"\"a\\tb\\\\\"", "\"a\tb\\\""},
        {"'\\x41\\u00e9\\u{1F600}\\uD83D\\uDE00'", "\"A\xc3\xa9\xf0\x9f\x98\x80\xf0\x9f\x98\x80\""},
        {"'\\uD800!'", "\"\xef\xbf\xbd!\""},
        {"true", "true"},
        {"null", "null"},
        {"NaN", "NaN"},
        {"-Infinity", "-Infinity"},
        {"PI > 3.14 && PI < 3.15", "true"},
        {"datum.missing", "undefined"},

        // Arithmetic, as JavaScript's
        {"1 + 2 * 3", "7"},
        {"(1 + 2) * 3", "9"},
        {"10 - 4 - 3", "3"},
        {"2 * 3 % 4", "2"},
        {"-2 * -3", "6"},
        {"+'12' + 1", "13"},
        {"- -1", "1"},
        {"1 / 0", "Infinity"},
        {"-1 / 0", "-Infinity"},
        {"0 / 0", "NaN"},
        {"7 % 3", "1"},
        {"-7 % 3", "-1"},
        {"7 % -3", "1"},
        {"5.5 % 2", "1.5"},
        {"1e22 % 7", "4"},
        {"5 % 0", "NaN"},
        {"Infinity % 2", "NaN"},
        {"5 % Infinity", "5"},
        {"null + 1", "1"},
        {"true + true", "2"},
        {"datum.x + 1", "NaN"},
        {"1e21 * 1", "1e+21"},

        // Strings
        {"'a' + 1", "\"a1\""},
        {"1 + 2 + 'a'", "\"3a\""},
        {"'a' + 1 + 2", "\"a12\""},
        {"'n' + null + true", "\"nnulltrue\""},
        {"'' + 0.1 * 3", "\"0.30000000000000004\""},
        {"'' + 1e-7", "\"1e-7\""},
        {"'' + 1e21", "\"1e+21\""},

        // Numbers as JavaScript's toString: the fewest digits that read
        // back, plain from 1e-6 to 1e21
        {"'' + 1234567890123456", "\"1234567890123456\""},
        {"'' + 123456789012345680000", "\"123456789012345680000\""},
        {"'' + 1 / 3", "\"0.3333333333333333\""},
        {"'' + 2 / 3", "\"0.6666666666666666\""},
        {"'' + 0.000001", "\"0.000001\""},
        {"'' + 0.0000012345", "\"0.0000012345\""},
        {"'' + 1e20", "\"100000000000000000000\""},
        {"'' + -1.5e300", "\"-1.5e+300\""},
        {"'' + 5e-324", "\"5e-324\""},
        {"'' + 1.7976931348623157e308", "\"1.7976931348623157e+308\""},
        {"'' + 2.2250738585072014e-308", "\"2.2250738585072014e-308\""},
        {"'' + 9007199254740993", "\"9007199254740992\""},
        {"'' + 4.35", "\"4.35\""},
        {"'' + -0", "\"0\""},
        {"toString(0.1 + 0.2) === '0.30000000000000004'", "true"},
        {"0.1 + 0.2", "0.30000000000000004"},

        // Literals: leading zeros aren't, long ones are exact
        {"0", "0"},
        {"0.5", "0.5"},
        {"0e5", "0"},
        {"007", "the expression isn't supported (a leading zero at 0)"},
        {"1 + 00.5", "the expression isn't supported (a leading zero at 4)"},
        {"08", "the expression isn't supported (a leading zero at 0)"},
        {"1000000000000000000000000000000000000000000000000000000000000.",
         "1e+60"},
        {".0000000000000000000000000000000000000000000000000000000000005",
         "5e-61"},
        {"0.00000000000000000000000000000000000000000000000000000000000001e63",
         "10"},
        {"1e400 == Infinity", "true"},

        // Text as JavaScript's Number reads it
        {"toNumber('007')", "7"},
        {"+'00012'", "12"},
        {"toNumber('0x1f')", "31"},
        {"+'0X1F'", "31"},
        {"+'0o17'", "15"},
        {"+'0b101'", "5"},
        {"+'0b102'", "NaN"},
        {"+'-0x10'", "NaN"},
        {"+'0x'", "NaN"},
        {"+'1e400'", "Infinity"},
        {"+'-1e400'", "-Infinity"},
        {"+'+Infinity'", "Infinity"},
        {"+'-Infinity'", "-Infinity"},
        {"+'infinity'", "NaN"},
        {"+' \\t12\\n'", "12"},
        {"+'\\u00a0\\u2028 12\\u3000\\ufeff'", "12"},
        {"+''", "0"},
        {"+'  '", "0"},
        {"+'.'", "NaN"},
        {"+'1.'", "1"},
        {"+'.5e1'", "5"},
        {"+'1_0'", "NaN"},
        {"'007' == 7", "true"},
        {"+'000000000000000000000000000000000000000000000000000000000000001.5'", "1.5"},
        {"'5' * '2'", "10"},
        {"'5' - 2", "3"},
        {"' 12 ' * 1", "12"},
        {"'' * 1", "0"},
        {"'x' * 1", "NaN"},

        // Comparisons
        {"2 < 10", "true"},
        {"'2' < '10'", "false"},
        {"'2' < 10", "true"},
        {"'abc' <= 'abd'", "true"},
        {"'b' > 'abc'", "true"},
        {"3 >= 3", "true"},
        {"NaN < 1 || NaN >= 1", "false"},
        {"null < 1", "true"},
        {"1 == '1'", "true"},
        {"1 === '1'", "false"},
        {"1 != '1'", "false"},
        {"1 !== '1'", "true"},
        {"null == datum.x", "true"},
        {"null === datum.x", "false"},
        {"null == 0", "false"},
        {"true == 1", "true"},
        {"'true' == true", "false"},
        {"NaN == NaN", "false"},
        {"'a' === 'a'", "true"},

        // Logic: operands, short circuits, truthiness
        {"0 || 'x'", "\"x\""},
        {"1 && 'x'", "\"x\""},
        {"'' && 'x'", "\"\""},
        {"null || 0", "0"},
        {"!0", "true"},
        {"!''", "true"},
        {"!'0'", "false"},
        {"!NaN", "true"},
        {"!!null", "false"},
        {"1 || 1 / 0", "1"},
        {"1 > 2 ? 'a' : 'b'", "\"b\""},
        {"0 ? 1 : 2 ? 3 : 4", "3"},
        {"1 ? 0 ? 'p' : 'q' : 'r'", "\"q\""},
        {"1 || 0 && 0", "1"},
        {"1 + 1 == 2 && 3 > 2", "true"},

        // Functions
        {"isValid(1)", "true"},
        {"isValid(NaN)", "false"},
        {"isValid(null)", "false"},
        {"isValid(datum.x)", "false"},
        {"isValid('')", "true"},
        {"isNumber(NaN)", "true"},
        {"isNumber('1')", "false"},
        {"isString('1')", "true"},
        {"isBoolean(1 < 2)", "true"},
        {"toNumber('3.5') + 1", "4.5"},
        {"toNumber('')", "null"},
        {"toString(12) + 3", "\"123\""},
        {"toString(null)", "null"},
        {"toBoolean('false')", "false"},
        {"toBoolean('x')", "true"},
        {"abs(-3)", "3"},
        {"round(2.5)", "3"},
        {"round(-2.5)", "-2"},
        {"round(0.49999999999999994)", "0"},
        {"floor(-1.5)", "-2"},
        {"ceil(1.2)", "2"},
        {"sqrt(16)", "4"},
        {"sqrt(-1)", "NaN"},
        {"min(3, 1, 2)", "1"},
        {"max(3, '7', 2)", "7"},
        {"max()", "-Infinity"},
        {"min(1, NaN)", "NaN"},
        {"abs()", "NaN"},
        {"year('2024-03-05T06:07:08Z')", "2024"},
        {"month('2024-03-05')", "2"},
        {"date('2024-03-05')", "5"},
        {"day('2024-03-05')", "2"},
        {"hours('2024-03-05T06:07:08Z')", "6"},
        {"minutes('2024-03-05T06:07:08Z')", "7"},
        {"utcseconds('2024-03-05T06:07:08Z')", "8"},
        {"year(0)", "1970"},
        {"year(-1)", "1969"},
        {"year('soon')", "NaN"},
        {"year(1e300)", "NaN"},

        // Reasons
        {"", "the expression isn't supported (unexpected end of input at 0)"},
        {"1 +", "the expression isn't supported (unexpected end of input at 3)"},
        {"1 2", "the expression isn't supported (unexpected character at 2)"},
        {"a = 1", "the expression name a isn't supported"},
        {"datum.a = 1", "the expression isn't supported (unexpected character at 8)"},
        {"log(2)", "the expression function log isn't supported"},
        {"Math.abs(1)", "the expression name Math isn't supported"},
        {"'abc'.length", "the expression isn't supported (a member at 5)"},
        {"abs(1)(2)", "the expression isn't supported (a call at 6)"},
        {"datum.a.toFixed(2)", "the expression isn't supported (a call at 15)"},
        {"datum", "the expression isn't supported (datum without a field at 5)"},
        {"datum[0]", "the expression isn't supported (unexpected character at 6)"},
        {"/a/.test(datum.x)", "the expression isn't supported (unexpected character at 0)"},
        {"[1, 2]", "the expression isn't supported (unexpected character at 0)"},
        {"1 & 2", "the expression isn't supported (unexpected character at 2)"},
        {"1 ? 2", "the expression isn't supported (unexpected end of input at 5)"},
        {"(1", "the expression isn't supported (unexpected end of input at 2)"},
        {"'abc", "the expression isn't supported (unexpected end of input at 4)"},
        {"'\\x4'", "the expression isn't supported (a bad escape at 1)"},
        {"0x1f", "the expression isn't supported (unexpected character at 1)"},
        {"1e", "the expression isn't supported (unexpected character at 1)"},
        {"max(1,)", "the expression isn't supported (unexpected character at 6)"},
    };
    for (i32 i = 0; i < countof(cases); i++) {
        Arena tmp = a;
        expect(t, cases[i][0], chartexprstr(&tmp, cases[i][0]), cases[i][1]);
    }

    // Nesting and length past the limits are reasons, not deep stacks
    {
        Buf deep(&a, 1<<12);
        for (i32 i = 0; i < 70; i++) putbyte(&deep, '(');
        putbyte(&deep, '1');
        for (i32 i = 0; i < 70; i++) putbyte(&deep, ')');
        expect(t, "expr parens", chartexprstr(&a, finish(&deep)), "the expression nests too deeply");
        Buf nots(&a, 1<<12);
        for (i32 i = 0; i < 70; i++) putbyte(&nots, '!');
        putbyte(&nots, '1');
        expect(t, "expr nots", chartexprstr(&a, finish(&nots)), "the expression nests too deeply");
        Buf sum(&a, 1<<12);
        print(&sum, "1");
        for (i32 i = 0; i < 70; i++) print(&sum, "+1");
        expect(t, "expr long sum", chartexprstr(&a, finish(&sum)), "71");
        Buf ok(&a, 1<<12);
        print(&ok, "1");
        for (i32 i = 0; i < 60; i++) print(&ok, "+1");
        expect(t, "expr sum", chartexprstr(&a, finish(&ok)), "61");
        Buf ternary(&a, 1<<12);
        for (i32 i = 0; i < 70; i++) print(&ternary, "0 ? 1 : ");
        print(&ternary, "2");
        expect(t, "expr ternaries", chartexprstr(&a, finish(&ternary)), "the expression nests too deeply");
        Buf big(&a, 1<<13);
        print(&big, "1");
        for (i32 i = 0; i < 4100; i++) print(&big, " ");
        expect(t, "expr long", chartexprstr(&a, finish(&big)), "the expression is too long");

        // Chains of one precedence are flat, however long: 64 tests in
        // an ||, 2000 terms, each kind of operator
        Buf ors(&a, 1<<12);
        for (i32 i = 0; i < 64; i++) {
            print(&ors, i ? Str(" || ") : Str(""));
            print(&ors, "'z' == '");
            putbyte(&ors, (u8)('A' + i%26));
            putbyte(&ors, '\'');
        }
        expect(t, "expr or chain", chartexprstr(&a, finish(&ors)), "false");
        Buf terms(&a, 1<<13);
        print(&terms, "0");
        for (i32 i = 0; i < 2000; i++) print(&terms, "+1");
        expect(t, "expr 2000 terms", chartexprstr(&a, finish(&terms)), "2000");
        static Str const chains[][2] = {
            {"1 - 2 + 3 - 4", "-2"},
            {"2 * 3 / 4 % 1", "0.5"},
            {"1 < 2 == true", "true"},
            {"3 > 2 > 1", "false"},
            {"1 == 1 != false === true", "true"},
            {"0 || '' || 'x' || 1 / 0", "\"x\""},
            {"1 && 2 && 0 && 3", "0"},
            {"1 && 2 || 0 && 3", "2"},
            {"1 + 2 * 3 - 4 / 2", "5"},
            {"(1 - 2) - (3 - 4)", "0"},
            {"1 - (2 - (3 - 4))", "-2"},
        };
        for (i32 i = 0; i < countof(chains); i++) {
            Arena tmp = a;
            expect(t, chains[i][0], chartexprstr(&tmp, chains[i][0]), chains[i][1]);
        }

        // Nesting is still limited, inside a chain too
        Buf deepsum(&a, 1<<12);
        print(&deepsum, "1 + ");
        for (i32 i = 0; i < 70; i++) putbyte(&deepsum, '(');
        putbyte(&deepsum, '1');
        for (i32 i = 0; i < 70; i++) putbyte(&deepsum, ')');
        print(&deepsum, " + 1");
        expect(t, "expr deep in a sum", chartexprstr(&a, finish(&deepsum)),
               "the expression nests too deeply");

        // A string literal takes its own length in perm, not the rest of
        // the expression's
        Buf strs(&a, 1<<13);
        print(&strs, "min(''");
        for (i32 i = 0; i < 800; i++) print(&strs, ", ''");
        print(&strs, ")");
        Str         src     = finish(&strs);
        Arena       perm    = a;
        Arena       scratch = carve(&perm, 1<<16);
        ChartParser p       = {};
        p.perm    = &perm;
        p.scratch = &scratch;
        p.fields  = chartalloc<ChartField>(&scratch, CHART_FIELDMAX);
        byte      *before = perm.beg;
        ChartExpr *e      = chartexpr(&p, src);
        iz         used   = perm.beg - before;
        Buf        u(&a, 64);
        print(&u, e ? Str("parsed ") : whystr(&a, &p.why));
        print(&u, used<(iz)802*(iz)(sizeof(ChartExpr)+32) ? Str("small") : Str("large"));
        expect(t, "expr strings perm", finish(&u), "parsed small");
    }

    // Fields: read as the data has them, nested ones and escaped names
    Str rows = R"~([{"a": 3, "b": "x", "c": true, "d": {"e": 5}, "f.g": 7, "t": "2024-03-05"},
                   {"a": 1, "b": "", "c": false, "d": {"e": 6}, "f.g": 8, "t": "2023-12-31"},
                   {"a": null, "b": "y", "c": null, "d": null}])~";
    expect(t, "calc number", chartcalcstr(&a, rows, R"~([{"calculate": "datum.a * 2", "as": "r"}])~"),
           "Q 6 2 0");
    // Text of a calculated field that a later expression reads: its
    // JavaScript values are made after the text's trie (a fuzz crash)
    expect(t, "calc text read", chartcalcstr(&a,
           R"~([{"a": 1}, {"a": 2}, {"a": 1}, {"a": 3}, {"a": 2}])~",
           R"~([{"calculate": "datum.a * 2", "as": "r"}, {"filter": "datum.r > 2"}])~",
           "nominal"),
           "N 4 6 4");
    expect(t, "calc string", chartcalcstr(&a, rows, R"~([{"calculate": "datum.b + '!'", "as": "r"}])~"),
           "N x! ! y!");
    expect(t, "calc boolean", chartcalcstr(&a, rows, R"~([{"calculate": "datum.c ? 'yes' : 'no'", "as": "r"}])~"),
           "N yes no no");
    expect(t, "calc valid", chartcalcstr(&a, rows, R"~([{"calculate": "isValid(datum.a)", "as": "r"}])~"),
           "N true true false");
    expect(t, "calc nested", chartcalcstr(&a, rows,
           R"~([{"calculate": "datum.d.e + datum['d']['e'] + datum['f.g']", "as": "r"}])~"),
           "Q 17 20 null");
    expect(t, "calc null", chartcalcstr(&a, rows, R"~([{"calculate": "datum.a", "as": "r"}])~"),
           "Q 3 1 null");
    expect(t, "calc year", chartcalcstr(&a, rows, R"~([{"calculate": "year(datum.t)", "as": "r"}])~"),
           "Q 2024 2023 null");
    expect(t, "calc year as text", chartcalcstr(&a, rows,
           R"~([{"calculate": "year(datum.t)", "as": "r"}])~", "nominal"),
           "N 2024 2023 null");
    expect(t, "calc year of null", chartcalcstr(&a, rows,
           R"~([{"calculate": "year(datum.c)", "as": "r"}])~"),
           "Q 1970 1970 1970");
    expect(t, "calc dates", chartcalcstr(&a, rows,
           R"~([{"calculate": "datum.t", "as": "r"}, {"filter": "isValid(datum.r)"}])~"),
           "T 2024-03-05T00:00:00Z 2023-12-31T00:00:00Z");

    // Transforms in order: a filter after a calculate, a calculate of a
    // calculate, a fold of one, and a calculate replacing a field it reads
    expect(t, "calc filter", chartcalcstr(&a, rows,
           R"~([{"calculate": "datum.a * 10", "as": "r"}, {"filter": "datum.r > 15"}])~"), "Q 30");
    expect(t, "calc chain", chartcalcstr(&a, rows,
           R"~([{"calculate": "datum.a + 1", "as": "s"}, {"calculate": "datum.s * datum.s", "as": "r"}])~"),
           "Q 16 4 1");
    expect(t, "calc fold", chartcalcstr(&a, rows,
           R"~([{"calculate": "-datum.a", "as": "n"}, {"fold": ["a", "n"], "as": ["k", "r"]}])~"),
           "Q 3 -3 1 -1 null 0");
    expect(t, "calc replace", chartcalcstr(&a, R"~([{"r": 2}, {"r": 5}])~",
           R"~([{"calculate": "datum.r * datum.r", "as": "r"}])~"), "Q 4 25");
    expect(t, "calc before filter", chartcalcstr(&a, rows,
           R"~([{"filter": "datum.a >= 1"}, {"calculate": "'#' + datum.a", "as": "r"}])~"), "N #3 #1");

    // A calculate's field is the data's too: for transforms before it,
    // for rows a filter drops, and for other layers
    Str xs = R"~([{"x": 1}, {"x": 2}, {"x": 3}])~";
    expect(t, "calc as read before", chartcalcstr(&a, xs,
           R"~([{"calculate": "datum.x + 10", "as": "r"}, {"calculate": "0", "as": "x"}])~"),
           "Q 11 12 13");
    expect(t, "calc as filtered before", chartcalcstr(&a, xs,
           R"~([{"filter": "datum.x > 1"}, {"calculate": "7", "as": "x"},
               {"calculate": "datum.x", "as": "r"}])~"),
           "Q 7 7");
    expect(t, "calc as in a parent", chartxvalues(&a, R"~({"data": {"values": [{"x": 1}, {"x": 2}]},
      "transform": [{"calculate": "datum.x", "as": "r"}],
      "layer": [{"mark": "point", "encoding": {"x": {"field": "r"}}},
                {"mark": "point", "transform": [{"calculate": "5", "as": "x"}],
                 "encoding": {"x": {"field": "r"}}}]})~"),
           "Q 1 2 | Q 1 2");
    expect(t, "calc as in another layer", chartxvalues(&a, R"~({"layer": [
      {"data": {"values": [{"w": 1}]}, "mark": "point",
       "transform": [{"calculate": "datum.w * 3", "as": "r"}], "encoding": {"x": {"field": "r"}}},
      {"data": {"values": [{"r": 8}, {"r": 9}]}, "mark": "point",
       "encoding": {"x": {"field": "r"}}}]})~"),
           "Q 3 | Q 8 9");

    // Values as Vega's datum holds them: inline JSON's strings stay
    // strings (dates, numbers, true), its numbers numbers, whatever the
    // column's type; a field missing in a row is undefined
    Str dates = R"~([{"d": "2019-05-01"}, {"d": "2021-05-01"}])~";
    expect(t, "js date strings", chartcalcstr(&a, dates,
           R"~([{"filter": "datum.d >= '2020-01-01'"}, {"calculate": "datum.d + '!'", "as": "r"}])~"),
           "N 2021-05-01!");
    expect(t, "js date equal", chartcalcstr(&a, dates,
           R"~([{"filter": "datum.d == '2019-05-01'"}, {"calculate": "'Day ' + datum.d", "as": "r"}])~"),
           "N Day 2019-05-01");
    expect(t, "js date copied", chartcalcstr(&a, dates, R"~([{"calculate": "datum.d", "as": "r"}])~"),
           "T 2019-05-01T00:00:00Z 2021-05-01T00:00:00Z");
    expect(t, "js numeric strings", chartcalcstr(&a, R"~([{"n": "5"}, {"n": "6"}])~",
           R"~([{"filter": "datum.n === '5'"}, {"calculate": "datum.n + 1", "as": "r"}])~"),
           "Q 51");
    expect(t, "js true strings", chartcalcstr(&a, R"~([{"f": "true"}, {"f": "false"}, {"f": "x"}])~",
           R"~([{"filter": "datum.f"}, {"calculate": "datum.f === 'true' ? 'T' : datum.f", "as": "r"}])~"),
           "N T false x");
    expect(t, "js mixed column", chartcalcstr(&a, R"~([{"a": 3}, {"a": "n/a"}, {"a": 10}])~",
           R"~([{"calculate": "datum.a + 1", "as": "r"}])~", "nominal"),
           "N 4 n/a1 11");
    expect(t, "js mixed strict", chartcalcstr(&a, R"~([{"a": 3}, {"a": "n/a"}, {"a": 10}])~",
           R"~([{"filter": "datum.a === 10 || datum.a === 3"}, {"calculate": "datum.a", "as": "r"}])~"),
           "Q 3 10");
    expect(t, "js booleans", chartcalcstr(&a, R"~([{"b": true}, {"b": false}, {"b": "true"}])~",
           R"~([{"calculate": "datum.b === true ? 'yes' : 'no'", "as": "r"}])~"),
           "N yes no no");
    expect(t, "js undefined", chartcalcstr(&a, R"~([{"a": 1}, {"a": null}, {"b": 2}])~",
           R"~([{"calculate": "datum.a + 1", "as": "r"}])~"),
           "Q 2 1 null");
    expect(t, "js after fold", chartcalcstr(&a, R"~([{"p": "7", "q": 2}])~",
           R"~([{"fold": ["p", "q"], "as": ["k", "v"]}, {"calculate": "datum.v + 1", "as": "r"}])~",
           "nominal"),
           "N 71 3");

    // CSV as vega-loader's auto parse reads it: numbers and booleans
    // by column, a column of dates as Dates, empty cells null but in a
    // text column, where they're empty text
    Str csv = "n,b,d,s,z\n5,true,2024-03-05,007,1\n,false,2023-12-31,,x\n";
    expect(t, "csv number", chartcalcstr(&a, {}, R"~([{"calculate": "datum.n + 1", "as": "r"}])~", {}, csv),
           "Q 6 1");
    expect(t, "csv boolean", chartcalcstr(&a, {},
           R"~([{"calculate": "datum.b === true ? 'y' : 'n'", "as": "r"}])~", {}, csv),
           "N y n");
    expect(t, "csv date", chartcalcstr(&a, {}, R"~([{"calculate": "datum.d", "as": "r"}])~", {}, csv),
           "T 2024-03-05T00:00:00Z 2023-12-31T00:00:00Z");
    expect(t, "csv date year", chartcalcstr(&a, {},
           R"~([{"calculate": "year(datum.d) + isNumber(datum.d)", "as": "r"}])~", {}, csv),
           "Q 2025 2024");
    expect(t, "csv text", chartcalcstr(&a, {},
           R"~([{"calculate": "datum.s + '!' + (datum.s === '007')", "as": "r"}])~", {}, csv),
           "N 007!true !false");
    expect(t, "csv mixed", chartcalcstr(&a, {},
           R"~([{"calculate": "datum.z === '1' ? 'text' : 'other'", "as": "r"}])~", {}, csv),
           "N text other");

    // Filters by expression, alone and in and, or, not
    expect(t, "filter expr", chartcalcstr(&a, rows,
           R"~([{"filter": "datum.a > 1"}, {"calculate": "datum.a", "as": "r"}])~"), "Q 3");
    expect(t, "filter truthy", chartcalcstr(&a, rows,
           R"~([{"filter": "datum.b"}, {"calculate": "datum.b", "as": "r"}])~"), "N x y");
    expect(t, "filter bool", chartcalcstr(&a, rows,
           R"~([{"filter": "datum.c"}, {"calculate": "datum.b", "as": "r"}])~"), "N x");
    expect(t, "filter and", chartcalcstr(&a, rows,
           R"~([{"filter": {"and": ["datum.a >= 1", {"field": "b", "equal": ""}]}},
               {"calculate": "datum.a", "as": "r"}])~"), "Q 1");
    expect(t, "filter or", chartcalcstr(&a, rows,
           R"~([{"filter": {"or": ["datum.a === 3", "!isValid(datum.a)"]}},
               {"calculate": "datum.b", "as": "r"}])~"), "N x y");
    expect(t, "filter not", chartcalcstr(&a, rows,
           R"~([{"filter": {"not": "datum.b == 'x'"}}, {"calculate": "datum.b", "as": "r"}])~"), "N  y");
    expect(t, "filter expr object", chartcalcstr(&a, rows,
           R"~([{"filter": {"expr": "year(datum.t) == 2024"}}, {"calculate": "datum.b", "as": "r"}])~"), "N x");

    // A calculated field on an encoding: its type, title and tips
    Str scene = R"~({"data": {"values": [{"p": 2, "q": 4}, {"p": 3, "q": 1}]},
      "transform": [{"calculate": "datum.p / datum.q", "as": "ratio"},
                    {"calculate": "datum.q > 2 ? 'big' : 'small'", "as": "size"}],
      "mark": "bar", "encoding": {"x": {"field": "size"}, "y": {"field": "ratio"}}})~";
    Str shown = chartscenestr(&a, scene, 300);
    expect(t, "calc scene name", chartgrep(&a, shown, "name"),
           "name \"Bar chart of ratio by size\"\n");
    expect(t, "calc scene hits", chartgrep(&a, shown, "hit"),
           "hit box 32.8,251.3 156.1,298 item 7 \"size: big | ratio: 0.5\"\n"
           "hit box 169.9,18 293.1,298 item 8 \"size: small | ratio: 3\"\n");
}
