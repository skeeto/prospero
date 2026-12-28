// Tests of XY charts, which are charts from Mermaid's source (diagram.cpp):
// each form of it read as text (dgshowxy), each reason one isn't drawn for,
// their accessible names, and scenes as printscene prints them. What holds of
// every one is diagram_test.cpp's, on random ones.
//
// This is free and unencumbered software released into the public domain.

#define XY "xychart-beta\n"

static void test_xyparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        {"bars and a line over categories", XY "    title \"Sales Revenue\"\n    x-axis [jan, feb, mar]\n"
         "    y-axis \"Revenue (in $)\" 4000 --> 11000\n    bar [5000, 6000, 7500]\n"
         "    line [5000, 6000, 7500]",
         "title \"Sales Revenue\"\nx \"\" \"jan\" \"feb\" \"mar\"\n"
         "y \"Revenue (in $)\" 4000 to 11000\nbar jan=5000 feb=6000 mar=7500\n"
         "line jan=5000 feb=6000 mar=7500\n"},
        {"all on one line", "xychart horizontal; title \"A\"; bar [1,2]",
         "title \"A\"\nlying\nx \"\" \"2\" \"1\"\ny \"\"\nbar 1=1 2=2\n"},
        {"no axes, no blanks", "xychart\nx-axis[a,b]\nbar[1,2]\nline[3,4]",
         "x \"\" \"a\" \"b\"\ny \"\"\nbar a=1 b=2\nline a=3 b=4\n"},
        {"lists over more lines", XY "x-axis [\n  Jan,\n  Feb, %% a comment\n  Mar\n]\nbar [\n  1, 2,\n"
         "  %% another one ] here\n  3,\n]",
         "x \"\" \"Jan\" \"Feb\" \"Mar\"\ny \"\"\nbar Jan=1 Feb=2 Mar=3\n"},
        {"names of bars and lines", XY "x-axis [a, b]\nbar \"Before\" [1, 2]\nbar After [2, 1]\n"
         "line \"The %#35; of it\" [3, 3]",
         "x \"\" \"a\" \"b\"\ny \"\"\nbar beside \"Before\" a=1 b=2\n"
         "bar beside \"After\" a=2 b=1\nline \"The %# of it\" a=3 b=3\n"},
        {"some without a name", XY "y-axis \"Things\"\nbar \"a\" [1]\nbar [2]",
         "x \"\" \"1\"\ny \"Things\"\nbar beside \"a\" 1=1\nbar beside \"Things\" 1=2\n"},
        {"some without, of a kind each", XY "bar [1]\nline \"b\" [2]",
         "x \"\" \"1\"\ny \"\"\nbar \"Bars\" 1=1\nline \"b\" 1=2\n"},
        {"two without", XY "bar \"a\" [1]\nbar [2]\nbar [3]",
         "x \"\" \"1\"\ny \"\"\nbar beside \"a\" 1=1\nbar beside \"Series 2\" 1=2\n"
         "bar beside \"Series 3\" 1=3\n"},
        {"names that are the same", XY "x-axis [Jan, Feb, Jan]\nbar \"A\" [1, 2, 3]\nline \"A\" [3, 2, 1]",
         "x \"\" \"Jan\" \"Feb\" \"Jan~1\"\ny \"\"\nbar \"A\" Jan=1 Feb=2 Jan~1=3\n"
         "line \"A~1\" Jan=3 Feb=2 Jan~1=1\n"},
        {"one name, the axis has none", XY "bar \"Price\" [1, 2]",
         "x \"\" \"1\" \"2\"\ny \"Price\"\nbar 1=1 2=2\n"},
        {"one name, the same as the axis", XY "y-axis \"Sales\"\nbar \"sales\" [1, 2]",
         "x \"\" \"1\" \"2\"\ny \"sales\"\nbar 1=1 2=2\n"},
        {"one name, the axis has another", XY "y-axis \"Dollars\"\nbar \"Sales\" [1, 2]",
         "x \"\" \"1\" \"2\"\ny \"Dollars\"\nbar \"Sales\" 1=1 2=2\n"},
        {"a range of numbers under lines", XY "x-axis Time (s) 0 --> 10\ny-axis 0-->5\nline [1, 2, 3]\n"
         "line [1, 2, 3, 4, 5]",
         "x \"Time (s)\" 0 to 10 as ,.1~f\ny \"\" 0 to 5\nline 0=1 5=2 10=3\n"
         "line 0=1 2.5=2 5=3 7.5=4 10=5\n"},
        {"a range of numbers under bars", XY "x-axis 0 --> 10\nbar [1, 2, 3, 4, 5, 6]\nline [1, 6]",
         "x \"\" \"0\" \"2\" \"4\" \"6\" \"8\" \"10\"\ny \"\"\nbar 0=1 2=2 4=3 6=4 8=5 10=6\n"
         "line 0=1 10=6\n"},
        {"fractions under bars", XY "x-axis 0 --> 1\nbar [1,2,3,4,5,6,7]",
         "x \"\" \"0.000\" \"0.167\" \"0.333\" \"0.500\" \"0.667\" \"0.833\" \"1.000\"\ny \"\"\n"
         "bar 0.000=1 0.167=2 0.333=3 0.500=4 0.667=5 0.833=6 1.000=7\n"},
        {"years", XY "x-axis \"Year\" 2015 --> 2020\nbar [1, 2, 3, 4, 5, 6]",
         "x \"Year\" \"2015\" \"2016\" \"2017\" \"2018\" \"2019\" \"2020\"\ny \"\"\n"
         "bar 2015=1 2016=2 2017=3 2018=4 2019=5 2020=6\n"},
        {"years under a line", XY "x-axis \"Year\" 2015 --> 2020\nline [1, 2, 3, 4, 5, 6]",
         "x \"Year\" 2015 to 2020 whole years\ny \"\" anywhere\n"
         "line 2015=1 2016=2 2017=3 2018=4 2019=5 2020=6\n"},
        {"years that are not whole", XY "x-axis \"Year\" 2015 --> 2020\nbar [1, 2, 3]",
         "x \"Year\" \"2015.0\" \"2017.5\" \"2020.0\"\ny \"\"\nbar 2015.0=1 2017.5=2 2020.0=3\n"},
        {"years that are not whole under a line", XY "x-axis \"Year\" 2015 --> 2020\nline [1, 2, 3]",
         "x \"Year\" 2015 to 2020 whole years as .1~f\ny \"\" anywhere\nline 2015=1 2017.5=2 2020=3\n"},
        {"years up the side", "xychart horizontal\nx-axis \"Year\" 2015 --> 2017\nbar [1, 2, 3]\nline [3, 2, 1]",
         "lying\nx \"Year\" \"2017\" \"2016\" \"2015\"\ny \"\"\nbar 2015=1 2016=2 2017=3\nline 2015=3 2016=2 2017=1\n"},
        {"small steps under bars", XY "x-axis \"s\" 0 --> 0.000002\nbar [5, 3, 2, 4, 6]",
         "x \"s\" \"0.0000000\" \"0.0000005\" \"0.0000010\" \"0.0000015\" \"0.0000020\"\ny \"\"\n"
         "bar 0.0000000=5 0.0000005=3 0.0000010=2 0.0000015=4 0.0000020=6\n"},
        {"small steps under a line", XY "x-axis 1e-7 --> 5e-7\nline [5, 3, 2]",
         "x \"\" 1e-7 to 5e-7 as ,.7~f\ny \"\" anywhere\nline 1e-7=5 3e-7=3 5e-7=2\n"},
        {"large numbers under bars", XY "x-axis 0 --> 1000000\nbar [1, 2, 3, 4, 5, 6]",
         "x \"\" \"0\" \"200,000\" \"400,000\" \"600,000\" \"800,000\" \"1,000,000\"\ny \"\"\n"
         "bar 0=1 200,000=2 400,000=3 600,000=4 800,000=5 1,000,000=6\n"},
        {"ranges the other way", XY "x-axis 5 --> 1\ny-axis 10 --> 0\nline [1, 2, 12]",
         "x \"\" 5 to 1 whole as ,.0~f\ny \"\" 12 to 0 or so\nline 5=1 3=2 1=12\n"},
        {"values outside the range", XY "y-axis 10 --> 20\nbar [5, 25]",
         "x \"\" \"1\" \"2\"\ny \"\" 5 to 25 or so\nbar 1=5 2=25\n"},
        {"more values than categories", XY "x-axis [a]\nbar [1, 2, 3]",
         "x \"\" \"a\" \"\" \"~1\"\ny \"\"\nbar a=1 =2 ~1=3\n"},
        {"fewer values than categories", XY "x-axis [a, b, c]\nbar [1]",
         "x \"\" \"a\" \"b\" \"c\"\ny \"\"\nbar a=1\n"},
        {"values left out", XY "line [1, null, 3,, n/a, \"–\", 7]",
         "x \"\" 1 to 7 whole\ny \"\" anywhere\nline 1=1 2=none 3=3 4=none 5=none 6=none 7=7\n"},
        {"values left out of bars", XY "bar [1, null, 3,, 5]\nline [-, 2, 1]",
         "x \"\" \"1\" \"2\" \"3\" \"4\" \"5\"\ny \"\"\nbar 1=1 3=3 5=5\nline 1=none 2=2 3=1\n"},
        {"signs and quotes", XY "bar [-1, +2, -.5, 3., 1e3, \"4\", '5', 1,200]",
         "x \"\" \"1\" \"2\" \"3\" \"4\" \"5\" \"6\" \"7\" \"8\" \"9\"\ny \"\"\n"
         "bar 1=-1 2=2 3=-0.5 4=3 5=1000 6=4 7=5 8=1 9=200\n"},
        {"units", XY "y-axis \"Latency\"\nbar [10ms, 20 ms, 0]",
         "x \"\" \"1\" \"2\" \"3\"\ny \"Latency (ms)\"\nbar 1=10 2=20 3=0\n"},
        {"a unit that is only letters of the title", XY "y-axis \"Tokens\"\nbar [12k, 30k]",
         "x \"\" \"1\" \"2\"\ny \"Tokens (k)\"\nbar 1=12 2=30\n"},
        {"units that are those of other words", XY "x-axis \"Time in months\" 0m --> 10m\n"
         "y-axis \"MB/s, MAU\"\nline [1M, 2M]",
         "x \"Time in months (m)\" 0 to 10 whole as ,.0~f\ny \"MB/s, MAU (M)\" anywhere\nline 0=1 10=2\n"},
        {"units that are words of the title", XY "x-axis \"Time in s\" 0s --> 10s\ny-axis \"RSS/MB\"\nline [1MB, 2MB]",
         "x \"Time in s\" 0 to 10 whole as ,.0~f\ny \"RSS/MB\" anywhere\nline 0=1 10=2\n"},
        {"a unit beside a letter that isn't Latin", XY "y-axis \"\u00c4k\"\nbar [1k]",
         "x \"\" \"1\"\ny \"\u00c4k (k)\"\nbar 1=1\n"},
        {"units that the title has", XY "y-axis \"Share (%)\" 0% --> 100 %\nline [45%, 50%]",
         "x \"\" 1 to 2 whole\ny \"Share (%)\" 0 to 100\nline 1=45 2=50\n"},
        {"nothing, of any multiple", XY "y-axis \"Revenue\" $0 --> $5M\nbar [$1M, $0, $0k, 4M]",
         "why: line 3: can't compare 4M with values in another unit"},
        {"nothing first", XY "y-axis \"Time\" 0ms --> 2s\nbar [0ms, 1.5s, 0]",
         "x \"\" \"1\" \"2\" \"3\"\ny \"Time (s)\" 0 to 2\nbar 1=0 2=1.5 3=0\n"},
        {"nothing only", XY "bar [$0, 0]",
         "x \"\" \"1\" \"2\"\ny \"$\"\nbar 1=0 2=0\n"},
        {"money", XY "bar [-$5, $-3, $1200.50]",
         "x \"\" \"1\" \"2\" \"3\"\ny \"$\"\nbar 1=-5 2=-3 3=1200.5\n"},
        {"a unit that the range lacks", XY "bar [94%, 81%]\ny-axis \"Coverage\" 50 --> 100",
         "x \"\" \"1\" \"2\"\ny \"Coverage (%)\" 50 to 100\nbar 1=94 2=81\n"},
        {"a unit that only the range has", XY "y-axis \"Coverage\" 50 --> 100%\nbar [94, 81]",
         "x \"\" \"1\" \"2\"\ny \"Coverage (%)\" 50 to 100\nbar 1=94 2=81\n"},
        {"a unit before the arrow", XY "x-axis \"Hour\" 0 h --> 24 h\nline [1, 2, 3]",
         "x \"Hour (h)\" 0 to 24 whole as ,.0~f\ny \"\" anywhere\nline 0=1 12=2 24=3\n"},
        {"a unit in brackets", XY "x-axis Time [s] [1, 2]\ny-axis Latency [ms]\nbar [10, 20]",
         "x \"Time [s]\" \"1\" \"2\"\ny \"Latency [ms]\"\nbar 1=10 2=20\n"},
        {"a range in brackets", XY "y-axis [0, 100]\nbar [1, 2]",
         "x \"\" \"1\" \"2\"\ny \"\" 0 to 100\nbar 1=1 2=2\n"},
        {"one value of a line", XY "line [1.5]",
         "x \"\" \"1\"\ny \"\" anywhere\nline 1=1.5\n"},
        {"an empty list", XY "x-axis []\nbar []\nline [1]",
         "x \"\" \"1\"\ny \"\"\nbar\nline 1=1\n"},
        {"quotes", XY "title What's up in \"quotes\" there\n"
         "x-axis [\"a, b\", \"c]\", 'd', \"e\\\"f\", Mon's]\nbar [1, 2, 3, 4, 5]",
         "title \"What's up in \"quotes\" there\"\n"
         "x \"\" \"a, b\" \"c]\" \"d\" \"e\"f\" \"Mon's\"\ny \"\"\n"
         "bar a, b=1 c]=2 d=3 e\"f=4 Mon's=5\n"},
        {"a title, quotes and all", XY "title \"The \\\"best\\\" months\"\nbar [1]",
         "title \"The \"best\" months\"\nx \"\" \"1\"\ny \"\"\nbar 1=1\n"},
        {"a title with a backslash", XY "title \"C:\\\"\nbar [1]",
         "title \"C:\\\"\nx \"\" \"1\"\ny \"\"\nbar 1=1\n"},
        {"quotes with a backslash", XY "x-axis [\"13\\\" Air\", \"the \\\"best\\\", or\", '5\\' tall', "
         "\"6\\\"\", \"C:\\\", \"D:\\\"]\nbar [1, 2, 3, 4, 5, 6]",
         "x \"\" \"13\" Air\" \"the \"best\", or\" \"5' tall\" \"6\"\" \"C:\\\" \"D:\\\"\ny \"\"\n"
         "bar 13\" Air=1 the \"best\", or=2 5' tall=3 6\"=4 C:\\=5 D:\\=6\n"},
        {"apostrophes", XY "x-axis Year '24 [Jan '24, \"b]\", 'c, d', e's]\nbar [1, 2, 3, 4]",
         "x \"Year '24\" \"Jan '24\" \"b]\" \"c, d\" \"e's\"\ny \"\"\nbar Jan '24=1 b]=2 c, d=3 "
         "e's=4\n"},
        {"quotes in what has none around it", XY "x-axis The \"best\" months [a, b]\ny-axis Screen size (\") 0 --> 20\n"
         "bar [1, 2]",
         "x \"The \"best\" months\" \"a\" \"b\"\ny \"Screen size (\")\" 0 to 20\nbar a=1 b=2\n"},
        {"quotes that do not end", XY "title \"unclosed\nx-axis [\"a, 'tis]\nbar [1, 2]",
         "title \"\"unclosed\"\nx \"\" \"\"a\" \"'tis\"\ny \"\"\nbar \"a=1 'tis=2\n"},
        {"entities", XY "x-axis \"A #35;1 &amp; B\" [a#59;b, c]\nbar [1, 2]",
         "x \"A #1 & B\" \"a;b\" \"c\"\ny \"\"\nbar a;b=1 c=2\n"},
        {"comments in quotes, and right after them", XY "title \"50 %% off\"%% but not here\n"
         "x-axis [\"a %% b\"%% ]\n, c]%%\nbar [1, 2]",
         "title \"50 %% off\"\nx \"\" \"a %% b\" \"c\"\ny \"\"\nbar a %% b=1 c=2\n"},
        {"comments", "%% before\nxychart-beta %% hello\n  %% bar [2]\n  bar [1, 2 %% 3\n  , 4] %% there\n"
         "  title 50%% off",
         "title \"50%% off\"\nx \"\" \"1\" \"2\" \"3\"\ny \"\"\nbar 1=1 2=2 3=4\n"},
        {"comments right after a list and a range", XY "x-axis [a, b]%% names\n"
         "y-axis \"Load\" 0% --> 50%% at most\nbar [1, 2]%% old",
         "x \"\" \"a\" \"b\"\ny \"Load (%)\" 0 to 50\nbar a=1 b=2\n"},
        {"an arrow in a title, and percents", XY "title From 0 --> 50%% done\nbar [1]",
         "title \"From 0 --> 50%% done\"\nx \"\" \"1\"\ny \"\"\nbar 1=1\n"},
        {"colons after the words", XY "title: My title\nx-axis: \"X\": [a, b]\nbar: [1, 2]\nline: \"L\": [2, 1]",
         "title \"My title\"\nx \"X\" \"a\" \"b\"\ny \"\"\nbar \"Bars\" a=1 b=2\n"
         "line \"L\" a=2 b=1\n"},
        {"colons, and marks after them", XY "title: \"Cost per line [1]\"\nx-axis: \"Bars per line\" [a, b]\n"
         "y-axis: Latency [ms]\nbar: [1, 2]",
         "title \"Cost per line [1]\"\nx \"Bars per line\" \"a\" \"b\"\ny \"Latency [ms]\"\n"
         "bar a=1 b=2\n"},
        {"other letters", "XYCHART-beta\nX-AXIS Time: 0 --> 10\nyAxis \"Y\": 0 --> 5\nLINE [1.5, 2]",
         "x \"Time\" 0 to 10 whole as ,.0~f\ny \"Y\" 0 to 5\nline 0=1.5 10=2\n"},
        {"the last of each counts", XY "x-axis \"one\" [a, b]\nx-axis \"two\"\nx-axis 0 --> 5\ny-axis \"Y\"\n"
         "y-axis 0 --> 3\nline [1, 2]",
         "x \"two\" 0 to 5 whole as ,.0~f\ny \"Y\" 0 to 3\nline 0=1 5=2\n"},
        {"categories after a range", XY "x-axis \"one\" 0 --> 5\nx-axis [a, b]\nline [1, 2]",
         "x \"one\" \"a\" \"b\"\ny \"\" anywhere\nline a=1 b=2\n"},
        {"a semicolon in a description", XY "accTitle: One; two\naccDescr: Jan is 1; line [2] is Feb.\nbar [1]",
         "x \"\" \"1\"\ny \"\"\nbar 1=1\n"},
        {"semicolons", XY "bar \"x\" [1] ; line \"y\" [2] ;;\n  ;",
         "x \"\" \"1\"\ny \"\"\nbar \"x\" 1=1\nline \"y\" 1=2\n"},
        {"statements after others", "xychart horizontal title \"A\" x-axis \"X\"[a, b]y-axis \"Y\" 0 --> 3 "
         "bar \"B\"[1, 2] line [2, 1],title \"C\"",
         "title \"C\"\nlying\nx \"X\" \"a\" \"b\"\ny \"Y\" 0 to 3\nbar \"B\" a=1 b=2\n"
         "line \"Y\" a=2 b=1\n"},
        {"keywords that begin none", XY "title Lines per bar title\nx-axis the bar line [bar, line]\n"
         "y-axis title 0 --> 3\nbar line [1, 2]",
         "title \"Lines per bar title\"\nx \"the bar line\" \"bar\" \"line\"\ny \"title\" 0 to 3\n"
         "bar \"line\" bar=1 line=2\n"},
        {"no blank before quotes", XY "title\"A\"\nx-axis\"X\"[a]\ny-axis:\"Y\"\nbar\"B\"[1]",
         "title \"A\"\nx \"X\" \"a\"\ny \"Y\"\nbar \"B\" a=1\n"},
        {"settings", "%%{init: {\"xyChart\": {\"chartOrientation\": \"horizontal\"}, \"themeVariables\": "
         "{\"xyChart\": {\"plotColorPalette\": \"#ff0000, rgb(0, 0, 255), #888\"}}}}%%\n"
         XY "x-axis [a, b]\nbar \"R\" [1, 2]\nbar \"B\" [2, 1]\nline \"Gray\" [1, 1]",
         "lying\nx \"\" \"a\" \"b\"\ny \"\"\nbar beside \"R\" #c80000 a=1 b=2\n"
         "bar beside \"B\" #0000c8 a=2 b=1\nline \"Gray\" #888888 a=1 b=1\n"},
        {"fewer colors than series", "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": "
         "\"#ff0000, #0000ff\"}}}}%%\n" XY "bar \"R\" [1]\nbar \"B\" [2]\nline \"R again\" [2]",
         "x \"\" \"1\"\ny \"\"\nbar beside \"R\" 1=1\nbar beside \"B\" 1=2\nline \"R again\" 1=2\n"},
        {"shades of one color", "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": "
         "\"#1e3a8a, #2563eb, #60a5fa\"}}}}%%\n" XY "bar \"a\" [1]\nbar \"b\" [2]",
         "x \"\" \"1\"\ny \"\"\nbar beside \"a\" 1=1\nbar beside \"b\" 1=2\n"},
        {"shades of one color for one series", "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": "
         "\"#ff0000, #cc0000, #800000\"}}}}%%\n" XY "bar [1]",
         "x \"\" \"1\"\ny \"\"\nbar #c80000 1=1\n"},
        {"settings in front matter, and the word after", "---\ntitle: Front\nconfig:\n  xyChart:\n"
         "    chartOrientation: horizontal\n  themeVariables:\n    xyChart:\n      plotColorPalette: \"tomato\"\n---\n"
         "xychart vertical\n  bar [1, 2]",
         "title \"Front\"\nx \"\" \"1\" \"2\"\ny \"\"\nbar #c81e00 1=1 2=2\n"},
        {"a color that cannot be read", "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": \"red, "
         "blurple\"}}}}%%\nxychart-beta\nbar [1]",
         "x \"\" \"1\"\ny \"\"\nbar 1=1\n"},

        // Why one isn't drawn
        {"another word", XY "legend [a, b]\nbar [1, 2]",
         "why: line 2: can't read legend [a, b]"},
        {"a mark there is not", XY "bar [1, 2]\narea [1, 2]",
         "why: line 3: can't read area [1, 2]"},
        {"no end to a list", XY "bar [1, 2\nline [3]",
         "why: line 2: no ] for its ["},
        {"a list in a list", XY "bar [[1, 2], 3]",
         "why: line 2: can't read bar [[1, 2], 3]"},
        {"two lists", XY "bar [1, 2] and [3, 4]",
         "why: line 2: can't read bar [1, 2] and [3, 4]"},
        {"a semicolon in a list", XY "bar [1; 2]",
         "why: line 2: no ] for its ["},
        {"more after a list", XY "bar [1, 2] of them",
         "why: line 2: can't read bar [1, 2] of them"},
        {"no list", XY "bar 1, 2",
         "why: line 2: can't read bar 1, 2"},
        {"no list before the next", XY "bar \"A\" line [1, 2]\nbar 3",
         "why: line 3: can't read bar 3"},
        {"a value", XY "bar [\n  1,\n  many\n]",
         "why: line 4: can't read many as a number"},
        {"a value over lines, after comments", XY "bar [ %% one\n  1\n  , %% two\n  %% three\n\n  a\n  b, 2]",
         "why: line 7: can't read a   b as a number"},
        {"digits kept apart", XY "bar [1_000]",
         "why: line 2: can't read 1_000 as a number"},
        {"other units", XY "bar [900 ms, 1.2 s]",
         "why: line 2: can't compare 1.2 s with values in another unit"},
        {"a range that may be of another multiple", XY "y-axis 0 --> 9000\nbar [2k, 5k]",
         "why: line 3: can't compare 2k with values in another unit"},
        {"a range with a unit, and nothing without", XY "y-axis $0 --> 100\nbar [5€]",
         "why: line 3: can't compare 5€ with values in another unit"},
        {"nothing with a unit, and one without", XY "bar [$0, 5]",
         "why: line 2: can't compare 5 with values in another unit"},
        {"a unit that some lack", XY "y-axis 0MB --> 500MB\nbar [20, 30MB]",
         "why: line 3: can't compare 30MB with values in another unit"},
        {"a list and then its name", XY "x-axis [\"Jan\", \"Feb\"] \"Month\"\nbar [1, 2]",
         "why: line 2: can't read x-axis [\"Jan\", \"Feb\"] \"Month\""},
        {"a range and then its name", XY "y-axis [0, 100] \"Users\"\nbar [1, 2]",
         "why: line 2: can't read y-axis [0, 100] \"Users\""},
        {"no commas", XY "x-axis [\"Jan\" \"Feb\"]\nbar [1, 2]",
         "why: line 2: can't read x-axis [\"Jan\" \"Feb\"]"},
        {"no brackets", XY "x-axis Jan, Feb\nbar [1, 2]",
         "why: line 2: can't read x-axis Jan, Feb"},
        {"a title that goes on with a list", XY "title T x-axis [a, b]\nbar [1, 2]",
         "why: line 2: can't read title T x-axis [a, b]"},
        {"a title that goes on with a range", XY "title T y-axis ms 0 --> 5\nbar [1, 2]",
         "why: line 2: can't read title T y-axis ms 0 --> 5"},
        {"a title that goes on with values", XY "y-axis Sales bar [1, 2]\nbar [1, 2]",
         "why: line 2: can't read y-axis Sales bar [1, 2]"},
        {"titles with the words of statements", XY "title Sales by line\nx-axis Bar height [a, b]\n"
         "y-axis Cost per line [USD]\nbar [1, 2]",
         "title \"Sales by line\"\nx \"Bar height\" \"a\" \"b\"\ny \"Cost per line [USD]\"\n"
         "bar a=1 b=2\n"},
        {"a title that ends with such a word", XY "title What is an x-axis\nbar [1]",
         "title \"What is an x-axis\"\nx \"\" \"1\"\ny \"\"\nbar 1=1\n"},
        {"a title with a comma", XY "y-axis Users, thousands 0 --> 100\nline [1, 2]",
         "x \"\" 1 to 2 whole\ny \"Users, thousands\" 0 to 100\nline 1=1 2=2\n"},
        {"a line's numbers over many", XY "x-axis \"Users\" 0 --> 1000\nline [12, 15, 22, 48]",
         "x \"Users\" 0 to 1000 whole as ,.0~f\ny \"\" anywhere\nline 0=12 333.333333333333=15 "
         "666.666666666667=22 1000=48\n"},
        {"a line's numbers between another's", XY "x-axis 0 --> 4\nline [1, 2, 3, 4, 5]\nline [1, 2, 3, 4]",
         "x \"\" 0 to 4 whole as ,.2~f\ny \"\" anywhere\nline 0=1 1=2 2=3 3=4 4=5\n"
         "line 0=1 1.33333333333333=2 2.66666666666667=3 4=4\n"},
        {"a range of words", XY "x-axis low --> high\nline [1, 2]",
         "why: line 2: can't read x-axis low --> high"},
        {"a range of one number", XY "x-axis 3 --> 3\nline [1]",
         "why: line 2: can't read x-axis 3 --> 3"},
        {"a range too wide", XY "x-axis -1e308 --> -7\nline [1, 2, 3, 4, 5]",
         "why: line 2: -1e308 is too large to draw"},
        {"a list for a range too wide", XY "y-axis [-9, 9e307]\nline [1, 2, 3]",
         "why: line 2: 9e307 is too large to draw"},
        {"a value too large", XY "bar [1, 2,\n 1e300 ms]", "why: line 3: 1e300 ms is too large to draw"},
        {"values almost too large", XY "x-axis -9e299 --> 9e299\nline [1, 9e299, 3]",
         "x \"\" -9e299 to 9e299 whole as ,.0~f\ny \"\" anywhere\nline -9e299=1 0=9e299 9e299=3\n"},
        {"ten colors for eleven series", "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": "
         "\"#f00, #0a0, #00f, #f80, #80f, #088, #888, #f0f, #8a0, #08f\"}}}}%%\n" XY
         "line a [1]\nline b [1]\nline c [1]\nline d [1]\nline e [1]\nline f [1]\nline g [1]\n"
         "line h [1]\nline i [1]\nline j [1]\nline k [1]",
         "x \"\" \"1\"\ny \"\" anywhere\nline \"a\" #c80000 1=1\nline \"b\" #00c800 1=1\nline \"c\" #0000c8 1=1\n"
         "line \"d\" #c86b00 1=1\nline \"e\" #6b00c8 1=1\nline \"f\" #00c8c8 1=1\nline \"g\" #888888 1=1\n"
         "line \"h\" #c800c8 1=1\nline \"i\" #a0c800 1=1\nline \"j\" #006bc8 1=1\nline \"k\" #c80000 1=1\n"},
        {"a range and a list for it", XY "y-axis \"T\" 0 --> 10 [1, 2]\nbar [1, 2]",
         "why: line 2: can't read y-axis \"T\" 0 --> 10 [1, 2]"},
        {"a title with a quote in it", XY "x-axis Size of 5\" disks\nbar [1, 2]",
         "why: line 2: can't read x-axis Size of 5\" disks"},
        {"a unit at the end of a title", XY "y-axis \"Price in US$\"\nbar [$5, $10]",
         "x \"\" \"1\" \"2\"\ny \"Price in US$\"\nbar 1=5 2=10\n"},
        {"a word with an apostrophe, and one in quotes", XY "x-axis [Rock 'n, \"A, B\"]\nbar [1, 2]",
         "x \"\" \"Rock 'n\" \"A, B\"\ny \"\"\nbar Rock 'n=1 A, B=2\n"},
        {"a range and a list", XY "x-axis 0 --> 10 [a, b]\nbar [1, 2]",
         "why: line 2: can't read x-axis 0 --> 10 [a, b]"},
        {"a list beside", XY "y-axis [a, b, c]\nbar [1, 2]",
         "why: line 2: can't read y-axis [a, b, c]"},
        {"no range", XY "y-axis \"x\" 0 to 500\nline [100]",
         "why: line 2: can't read y-axis \"x\" 0 to 500"},
        {"numbers no bar can stand at", XY "x-axis 0 --> 10\nbar [1, 2, 3, 4, 5]\nline [1, 2, 3, 4]",
         "why: line 4: can't tell which numbers its values are for"},
        {"numbers for too many bars", XY "x-axis 0 --> 10\nbar [1, 2, 3, 4]\nbar [1, 2, 3]\ntitle \"End\"",
         "why: line 4: can't tell which numbers its values are for"},
        {"nothing", XY "title \"Nothing\"\nx-axis [a, b]",
         "why: nothing to draw"},
        {"nothing but gaps", XY "bar [null, -]",
         "why: nothing to draw"},
        {"no end to a description", XY "accDescr {\nsome words",
         "why: line 2: no } for its {"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   name = concat(&a, "XY charts: ", cases[i].name);
        Str   got  = dgparsed(&a, cases[i].src);
        expect(t, name, got, cases[i].want);
        if (!startswith(got, "why: ")) {
            dgplotheld(t, a, DGC_XY, name, cases[i].src);
        }
    }

    static struct { Str name, src, want; } const names[] = {
        {"its title", XY "title \"Sales\"\nbar [1]",
         "Sales"},
        {"its axes", XY "x-axis \"Month\" [Jan, Feb]\ny-axis \"Sales ($)\"\nbar [1, 2]",
         "Bar chart of Sales ($) by Month"},
        {"its one series, and the unit", XY "line \"Latency\" [1ms, 2ms]",
         "Line chart of Latency (ms)"},
        {"of both kinds", XY "x-axis \"Month\" [Jan, Feb]\nbar [1, 2]\nline [1, 2]",
         "Bar and line chart by Month"},
        {"its categories", XY "x-axis [Jan, Feb]\nline [1, 2]",
         "Line chart, 2 categories: Jan, Feb"},
        {"its categories, not the values past them", XY "x-axis [Jan, Feb]\nline [1, 2, 3, 4]",
         "Line chart, 2 categories: Jan, Feb"},
        {"nothing to say of it", XY "bar [1, 2]",
         "Bar chart"},
        {"its own", XY "title \"Sales\"\naccTitle: Sales by month\naccDescr {\n  They rise\n"
         "  all year.\n}\nbar [1, 2]",
         "Sales by month. They rise all year."},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "an XY chart's name: ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

static void test_xyscene(Test *t)
{
    static struct { Str name; f32 width; Str src, want; } const cases[] = {
        {"bars beside others that lie", 300, "xychart-beta horizontal\nx-axis [a, b]\ny-axis \"ms\"\n"
         "bar \"Old\" [2, 4]\nbar \"New\" [1, 3]",
         "chart 300x107 plot 14,6 252,70\nname \"Bar chart of ms\"\nseg 14,6 14,70 w1 rule\n"
         "seg 133,6 133,70 w1 rule\nseg 252,6 252,70 w1 rule\nrect 14,7.6 133,22 s0 clip\n"
         "rect 14,39.6 252,54 s0 clip\nrect 14,22 73.5,36.4 s1 clip\n"
         "rect 14,54 192.5,68.4 s1 clip\nseg 14,70 252,70 w1 dim\nseg 14,70 14,75 w1 dim\n"
         "text 14,77 \"0\" small center top dim\nseg 133,70 133,75 w1 dim\n"
         "text 133,77 \"2\" small center top dim\nseg 252,70 252,75 w1 dim\n"
         "text 252,77 \"4\" small center top dim\ntext 133,93 \"ms\" text center top text\n"
         "seg 14,6 14,70 w1 dim\nseg 9,22 14,22 w1 dim\ntext 6,22 \"a\" small right middle dim\n"
         "seg 9,54 14,54 w1 dim\ntext 6,54 \"b\" small right middle dim\nrect 268,7 278,17 s0\n"
         "text 282,12 \"Old\" small left middle dim\nrect 268,23 278,33 s1\n"
         "text 282,28 \"New\" small left middle dim\n"
         "hit box 14,7.6 133,22 item 3 \"Category: a | ms: 2 | Series: Old\"\n"
         "hit box 14,39.6 252,54 item 4 \"Category: b | ms: 4 | Series: Old\"\n"
         "hit box 14,22 73.5,36.4 item 5 \"Category: a | ms: 1 | Series: New\"\n"
         "hit box 14,54 192.5,68.4 item 6 \"Category: b | ms: 3 | Series: New\"\n"},
        {"labels in lines, and lines with dots", 160, XY "title T\nx-axis \"Week\" [\"Week 1\", \"Week 2 (sale)\"]\n"
         "y-axis 0 --> 2\nline [1, 2]",
         "chart 160x357 plot 26,28 160,308\nname \"T\"\nseg 26,308 160,308 w1 rule\n"
         "seg 26,280 160,280 w1 rule\nseg 26,252 160,252 w1 rule\nseg 26,224 160,224 w1 rule\n"
         "seg 26,196 160,196 w1 rule\nseg 26,168 160,168 w1 rule\nseg 26,140 160,140 w1 rule\n"
         "seg 26,112 160,112 w1 rule\nseg 26,84 160,84 w1 rule\nseg 26,56 160,56 w1 rule\n"
         "seg 26,28 160,28 w1 rule\npath 2 59.5,168 126.5,28 w2 s0\ncircle 59.5,168 r3.1 s0\n"
         "circle 126.5,28 r3.1 s0\nseg 26,308 160,308 w1 dim\nseg 59.5,308 59.5,313 w1 dim\n"
         "text 59.5,315 \"Week 1\" small center top dim\nseg 126.5,308 126.5,313 w1 dim\n"
         "text 126.5,315 \"Week 2\" small center top dim\n"
         "text 126.5,327 \"(sale)\" small center top dim\n"
         "text 93,343 \"Week\" text center top text\nseg 26,28 26,308 w1 dim\n"
         "seg 21,308 26,308 w1 dim\ntext 18,308 \"0.0\" small right middle dim\n"
         "seg 21,280 26,280 w1 dim\ntext 18,280 \"0.2\" small right middle dim\n"
         "seg 21,252 26,252 w1 dim\ntext 18,252 \"0.4\" small right middle dim\n"
         "seg 21,224 26,224 w1 dim\ntext 18,224 \"0.6\" small right middle dim\n"
         "seg 21,196 26,196 w1 dim\ntext 18,196 \"0.8\" small right middle dim\n"
         "seg 21,168 26,168 w1 dim\ntext 18,168 \"1.0\" small right middle dim\n"
         "seg 21,140 26,140 w1 dim\ntext 18,140 \"1.2\" small right middle dim\n"
         "seg 21,112 26,112 w1 dim\ntext 18,112 \"1.4\" small right middle dim\n"
         "seg 21,84 26,84 w1 dim\ntext 18,84 \"1.6\" small right middle dim\n"
         "seg 21,56 26,56 w1 dim\ntext 18,56 \"1.8\" small right middle dim\n"
         "seg 21,28 26,28 w1 dim\ntext 18,28 \"2.0\" small right middle dim\n"
         "text 0,0 \"T\" bold left top text\n"
         "hit point 59.5,168 item 12 \"Week: Week 1 | Value: 1\"\n"
         "hit point 126.5,28 item 13 \"Week: Week 2 (sale) | Value: 2\"\n"},
        {"colors as hues", 120, "%%{init: {\"themeVariables\": {\"xyChart\": {\"plotColorPalette\": "
         "\"#0000ff\"}}}}%%\nxychart\nx-axis [a]\nbar [1]",
         "chart 120x305 plot 26,6 120,286\nname \"Bar chart, 1 category: a\"\n"
         "seg 26,286 120,286 w1 rule\nseg 26,230 120,230 w1 rule\nseg 26,174 120,174 w1 rule\n"
         "seg 26,118 120,118 w1 rule\nseg 26,62 120,62 w1 rule\nseg 26,6 120,6 w1 rule\n"
         "rect 30.7,6 115.3,286 hue#0000c8 clip\nseg 26,286 120,286 w1 dim\n"
         "seg 73,286 73,291 w1 dim\ntext 73,293 \"a\" small center top dim\n"
         "seg 26,6 26,286 w1 dim\nseg 21,286 26,286 w1 dim\n"
         "text 18,286 \"0.0\" small right middle dim\nseg 21,230 26,230 w1 dim\n"
         "text 18,230 \"0.2\" small right middle dim\nseg 21,174 26,174 w1 dim\n"
         "text 18,174 \"0.4\" small right middle dim\nseg 21,118 26,118 w1 dim\n"
         "text 18,118 \"0.6\" small right middle dim\nseg 21,62 26,62 w1 dim\n"
         "text 18,62 \"0.8\" small right middle dim\nseg 21,6 26,6 w1 dim\n"
         "text 18,6 \"1.0\" small right middle dim\n"
         "hit box 30.7,6 115.3,286 item 6 \"Category: a | Value: 1\"\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "XY charts drawn: ", cases[i].name),
               dgscenestr(&a, cases[i].src, cases[i].width), cases[i].want);
    }
}

static Str xytexts(Arena *a, Str src, f32 width)  // a chart's texts, and its readouts
{
    ChartMeasure m   = chartfixed();
    Arena        s   = carve(a, 1<<22);
    Str          why = {};
    Diagram     *d   = diagramparse(a, s, src, &why);
    ChartScene   r   = d ? dgplotscene(a, s, d, width, 1, &m) : ChartScene{};
    Buf          b(a, 1<<12);
    print(&b, r.why.len ? r.why : why);
    for (i32 i = 0; i < r.len; i++) {
        ChartItem *it = r.items + i;
        if (it->kind == CI_TEXT) {
            print(&b, b.len ? Str(" | ") : Str(""));
            print(&b, it->text);
        }
    }
    for (i32 i = 0; i < r.nhits; i++) {
        print(&b, i ? Str(" | ") : Str("\n"));
        for (iz k = 0; k < r.hits[i].tip.len; k++) {
            putbyte(&b, r.hits[i].tip[k]=='\n' ? ',' : r.hits[i].tip[k]);
        }
    }
    return finish(&b);
}

static void test_xylabels(Test *t)
{
    static struct { Str name; f32 width; Str src, want; } const cases[] = {
        {"days that have a line and a half", 330, XY "x-axis [\"2026-01-15\", \"2026-02-15\", \"2026-03-15\", "
         "\"2026-04-15\", \"2026-05-15\"]\nbar [1, 2, 1, 2, 1]",
         "2026-01- | 15 | 2026-02- | 15 | 2026-03- | 15 | 2026-04- | 15 | 2026-05- | 15 | 0.0 | "
         "0.2 | 0.4 | 0.6 | 0.8 | 1.0 | 1.2 | 1.4 | 1.6 | 1.8 | 2.0\nCategory: 2026-01-15,Value: 1 "
         "| Category: 2026-02-15,Value: 2 | Category: 2026-03-15,Value: 1 | Category: "
         "2026-04-15,Value: 2 | Category: 2026-05-15,Value: 1"},
        {"days that have no room", 150, XY "x-axis [\"2026-01-15\", \"2026-02-15\", \"2026-03-15\", "
         "\"2026-04-15\", \"2026-05-15\"]\nbar [1, 2, 1, 2, 1]",
         "2026-01-15 | 2026-04-15 | 0.0 | 0.2 | 0.4 | 0.6 | 0.8 | 1.0 | 1.2 | 1.4 | 1.6 | 1.8 | "
         "2.0\nCategory: 2026-01-15,Value: 1 | Category: 2026-02-15,Value: 2 | Category: "
         "2026-03-15,Value: 1 | Category: 2026-04-15,Value: 2 | Category: 2026-05-15,Value: 1"},
        {"numbers without a place to break them at", 260, XY "x-axis [\"16384\", \"32768\", \"65536\", "
         "\"131072\", \"262144\", \"524288\"]\nbar [1, 2, 1, 2, 1, 2]",
         "16384 | 65536 | 262144 | 0.0 | 0.2 | 0.4 | 0.6 | 0.8 | 1.0 | 1.2 | 1.4 | 1.6 | 1.8 | "
         "2.0\nCategory: 16384,Value: 1 | Category: 32768,Value: 2 | Category: 65536,Value: 1 | "
         "Category: 131072,Value: 2 | Category: 262144,Value: 1 | Category: 524288,Value: 2"},
        {"words are cut", 140, XY "x-axis [Alphabet, Betatest, Gammaray]\nbar [1, 2, 1]",
         "Alph… | Beta… | Gamm… | 0.0 | 0.2 | 0.4 | 0.6 | 0.8 | 1.0 | 1.2 | 1.4 | 1.6 | 1.8 | 2.0\n"
         "Category: Alphabet,Value: 1 | Category: Betatest,Value: 2 | Category: Gammaray,Value: 1"},
        {"long numbers at the side", 200, "xychart horizontal\nx-axis [\"1234567890123\", "
         "\"1234567890124\"]\nbar [1, 2]",
         "0 | 1 | 2 | 1234567890123 | 1234567890124\nCategory: 1234567890123,Value: 1 | Category: "
         "1234567890124,Value: 2"},
        {"tiny values", 200, XY "bar [0.0000005, 0.0000012]",
         "1 | 2 | 0 | 2e-7 | 4e-7 | 6e-7 | 8e-7 | 1e-6 | 1.2e-6\nCategory: 1,Value: 5e-7 | "
         "Category: 2,Value: 0.0000012"},
        {"tiny values with a sign", 140, XY "line [-0.0000075, -0.0000099]",
         "1 | 2 | -1e-5 | -9.5e-6 | -9e-6 | -8.5e-6 | -8e-6 | -7.5e-6\nx: 1,Value: -0.0000075 | x: "
         "2,Value: -0.0000099"},
        {"small ones", 200, XY "bar [0.0005, 0.0012]",
         "1 | 2 | 0.0000 | 0.0002 | 0.0004 | 0.0006 | 0.0008 | 0.0010 | 0.0012\nCategory: 1,Value: "
         "0.0005 | Category: 2,Value: 0.0012"},
        {"a value without a category", 200, XY "x-axis \"Month\" [Jan]\nbar [1, 2]",
         "Jan |  | Month | 0.0 | 0.2 | 0.4 | 0.6 | 0.8 | 1.0 | 1.2 | 1.4 | 1.6 | 1.8 | 2.0\n"
         "Month: Jan,Value: 1 | Value: 2"},
        {"a category without a name", 200, XY "x-axis [Jan, \"\", Mar]\nbar [1, 2, 3]",
         "Jan |  | Mar | 0.0 | 0.5 | 1.0 | 1.5 | 2.0 | 2.5 | 3.0\nCategory: Jan,Value: 1 | Value: "
         "2 | Category: Mar,Value: 3"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "an XY chart's labels: ", cases[i].name),
               xytexts(&a, cases[i].src, cases[i].width), cases[i].want);
    }
}

static void test_xylimits(Test *t)
{
    Str large = "not drawn: too large to draw\n";
    static struct { Str name, head, line; i32 n; Str end; b32 large; } const cases[] = {
        {"categories",           XY "x-axis [", "a%,", 500, "]\nbar [1]", 0},
        {"categories, one more", XY "x-axis [", "a%,", 501, "]\nbar [1]", 1},
        {"bars",                 XY "bar [", "%,", 500, "]", 0},
        {"bars, one more",       XY "bar [", "%,", 501, "]", 1},
        {"values",               XY "line [", "%,", 4000, "]", 0},
        {"values, one more",     XY "line [", "%,", 4001, "]", 1},
        {"values of many",       XY, "line [1,2,3,4]\nbar [1,2,3,4]\n", 25, "", 0},
        {"one more line",        XY, "line [1]\nbar [1]\n", 25, "line [1]", 1},
        {"values for categories", XY "x-axis [a]\nline [", "%,", 500, "]", 0},
        {"values, too many for them", XY "x-axis [a]\nline [", "%,", 501, "]", 1},
        {"semicolons",           XY "bar [1]", ";", 49900, "", 0},
        {"titles",               XY "bar [1]", ";title a", 6000, "", 0},
        {"brackets",             XY "bar ", "[1] ", 12000, "", 0},
        {"quotes that do not end", XY "x-axis [", "'a ", 16000, "]\nbar [1]", 0},
        {"names to be escaped",  XY "bar \"^^\" [1]\n", "line \"^^\" [1, 2, 3]\n", 49, "", 0},
        {"dashes",               XY "x-axis ", "- ", 24000, "> 1\nbar [1]", 0},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   r = plotmany(&a, t->room, cases[i].head, cases[i].line, cases[i].n, cases[i].end);
        expect(t, concat(&a, "XY charts' limit: ", cases[i].name), r, cases[i].large ? large : Str(""));
    }
    plotsmall(t, "XY chart", XY "title T\nx-axis \"Week\" [\"Week 1\", \"Week 2 (sale)\"]\ny-axis \"ms\" 0ms --> 3 ms\n"
                             "bar \"Old\" [2ms, 1ms]\nbar [1ms, 2ms]\nline \"New\" [1ms, 3ms]");
    plotlong(t, "XY chart, a long name", XY "x-axis [\"", "\", b]\nbar [1, 2]\nline [2, 1]");
    plotlong(t, "XY chart, a long name with a quote", XY "x-axis [\"a\\\"", "\", b]\nbar [1, 2]");
    plotlong(t, "XY chart, a long title with a quote", XY "y-axis \"a\\\"", "\"\nbar [1, 2]");
}
