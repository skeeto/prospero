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
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"calculate": "datum.a*2", "as": "b"}]})",
         "the transform calculate isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"as": ["x"], "window": []}]})",
         "the transform window isn't supported", 1},
        {R"({"data": {"values": [1]}, "mark": "bar", "transform": [{"filter": "datum.a > 2"}]})",
         "a filter expression isn't supported", 1},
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
        ok = chartloaded(&a, jsonrows, closed, (iz)1<<26);
        expect(t, "json rows at the limit", takehead(ok, 12), "100000 rows ");
        Str past = concat(&a, cuttail(closed, 1), ",1]");
        expect(t, "json rows past the limit", chartloaded(&a, jsonrows, past, (iz)1<<26),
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
// 14 and 14 units

static f32 chartfixedwidth(void *, i32, Str s)
{
    return 6.0f * (f32)chartcount(s);
}

static ChartMeasure chartfixed()
{
    ChartMeasure m = {};
    m.width    = chartfixedwidth;
    m.lineh[0] = 12;
    m.lineh[1] = 14;
    m.lineh[2] = 14;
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
           "hit box 98,39 300,57 item 3 \"n: 3 | name: A very long category name indeed\"\n"
           "hit box 98,19 300,37 item 4 \"n: 8 | name: B\"\n"
           "hit box 98,59 300,77 item 5 \"n: 1 | name: C\"\n");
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
           "path 17 38,78 53.4,66.8 68.8,56 84.2,45.8 99.6,36.8 115.1,29.1 130.5,23.2 145.9,19.3 161.3,18 164.6,18.9 168,21.4 171.3,25.2 174.6,30.2 178,36.1 181.3,42.7 184.7,49.8 188,57 w2 s0 clip\n"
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
           "seg 114,18 114,58 w1 rule\n"
           "seg 14,58 114,58 w1 rule\n"
           "seg 14,38 114,38 w1 rule\n"
           "seg 14,18 114,18 w1 rule\n"
           "rect 14,43 47.1,58 s0 clip\n"
           "rect 79.9,18 113,58 s0 clip\n"
           "seg 14,58 114,58 w1 dim\n"
           "seg 14,58 14,63 w1 dim\n"
           "text 14,65 \"2020\" small center top dim\n"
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
           "hit box 14,43 47.1,58 item 5 \"d (year-month): Jan 2020 | Median of v: 1.5\"\n"
           "hit box 79.9,18 113,58 item 6 \"d (year-month): Mar 2020 | Median of v: 4\"\n");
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
           "hit box 36,16 42,40 item 3 \"v: 1 | a: p | Distinct of a: 1\"\n"
           "hit box 111,36 117,60 item 4 \"v: 4 | a: q | Distinct of a: 1\"\n"
           "hit box 61,16 67,40 item 5 \"v: 2 | a: p | Distinct of a: 1\"\n");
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
           "path 3 14,85 117.3,70 214,55 w2 s0 clip\n"
           "circle 14,85 r3.1 s0 clip\n"
           "circle 117.3,70 r3.1 s0 clip\n"
           "circle 214,55 r3.1 s0 clip\n"
           "path 3 14,62.5 117.3,70 214,77.5 w2 s1 clip\n"
           "circle 14,62.5 r3.1 s1 clip\n"
           "circle 117.3,70 r3.1 s1 clip\n"
           "circle 214,77.5 r3.1 s1 clip\n"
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
           "circle 78,74 r3.1 w2 s0@0.7 clip\n"
           "circle 198,30 r3.1 w2 s0@0.7 clip\n"
           "circle 138,82 r3.1 w2 s0@0.7 clip\n"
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
           "text 50,95 \"b\" small center middle #000000 clip\n"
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
           "hit box 47,89 53,101 item 4 \"n: 2 | c: b\"\n"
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
           "seg 134,18 134,58 w1 rule\n"
           "seg 14,58 134,58 w1 rule\n"
           "seg 14,44.7 134,44.7 w1 rule\n"
           "seg 14,31.3 134,31.3 w1 rule\n"
           "seg 14,18 134,18 w1 rule\n"
           "path 3 14,44.7 54.9,44.7 134,24.7 w2 s0 clip\n"
           "seg 14,58 134,58 w1 dim\n"
           "seg 14,58 14,63 w1 dim\n"
           "text 14,65 \"Jan\" small center top dim\n"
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
        f32 w  = chartfixedwidth(0, it->font, it->text);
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
