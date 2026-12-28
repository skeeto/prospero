// Tests of pies, Gantt charts and mindmaps: each form of their source read
// as text (dgshow), each reason one isn't drawn for, their accessible names,
// and scenes as printscene prints them. What holds of every scene is
// diagram_test.cpp's, on random ones of each kind.
#define GANTT "gantt\ndateFormat YYYY-MM-DD\n"
#define MIND  "mindmap\n"

static void test_plotparse(Test *t)
{
    static struct { Str name, src, want; } const cases[] = {
        // Pies
        {"slices", "pie title Pets\n\"Dogs\" : 386\n\"Cats\" : 85.9\n\"Rats\" : 15",
         "title \"Pets\"\nslice \"Dogs\" 386 79%\nslice \"Cats\" 85.9 18%\nslice \"Rats\" 15 3%\n"},
        {"the title on its own line, and values shown", "pie showData\n"
         "    title Where the time went (%)\n    \"Parsing\" : 45\n    \"Layout\" : 25.50\n"
         "    \"Rest\": 29.5",
         "title \"Where the time went (%)\"\nslice \"Parsing [45]\" 45 45%\n"
         "slice \"Layout [25.5]\" 25.5 26%\nslice \"Rest [29.5]\" 29.5 30%\n"},
        {"values and a title on the first line", "pie showData title A \"quoted\" title: with colon\n"
         "\"a\" : 1",
         "title \"A \"quoted\" title: with colon\"\nslice \"a [1]\" 1 100%\n"},
        {"labels", "pie\n'single' : 1\n\"with: colon\" : 2\nno quotes : 3\n"
         "\"a \\\"b\\\" c\" : 4\n\"R&amp;D #35;1 <b>x</b>\" : 5\n\"over<br/>two\" : 6\n\"\" : 7",
         "slice \"single\" 1 4%\nslice \"with: colon\" 2 7%\nslice \"no quotes\" 3 11%\n"
         "slice \"a \"b\" c\" 4 14%\nslice \"R&D #1 x\" 5 18%\nslice \"over|two\" 6 21%\n"
         "slice \"\" 7 25%\n"},
        {"values", "pie\n\"a\" : 30%\n\"b\" : 1e2\n\"c\" :.5\n\"d\":+7\n\"e\" : 0",
         "slice \"a\" 30 22%\nslice \"b\" 100 73%\nslice \"c\" 0.5 0.4%\nslice \"d\" 7 5%\n"
         "slice \"e\" 0 0%\n"},
        {"one name twice", "pie\n\"a\" : 1\n\"a\" : 2\n\"b\" : 3\n\"a\" : 4\n\"a\" : 5",
         "slice \"a\" 1 7%\nslice \"a~1\" 2 13%\nslice \"b\" 3 20%\nslice \"a~2\" 4 27%\n"
         "slice \"a~3\" 5 33%\n"},
        {"comments and blank lines", "%% before\npie\n%% a comment, \"x\" : 3\n\n"
         "\"a\" : 1 %% more\nshowData\n\"b\" : 2",
         "slice \"a [1]\" 1 33%\nslice \"b [2]\" 2 67%\n"},
        {"near nothing and near all", "pie\n\"a\" : 995\n\"b\" : 4\n\"c\" : 0.9\n\"d\" : 0.09\n"
         "\"e\" : 0.0001",
         "slice \"a\" 995 99.5%\nslice \"b\" 4 0.4%\nslice \"c\" 0.9 0.09%\n"
         "slice \"d\" 0.09 0.01%\nslice \"e\" 0.0001 0%\n"},
        {"shares that round", "pie\n\"a\" : 1\n\"b\" : 1\n\"c\" : 1",
         "slice \"a\" 1 33%\nslice \"b\" 1 33%\nslice \"c\" 1 33%\n"},
        {"the front matter's title", "---\ntitle: Front\n---\npie\n\"a\" : 1",
         "title \"Front\"\nslice \"a\" 1 100%\n"},
        {"its own title before that", "---\ntitle: Front\n---\npie\ntitle Own\n\"a\" : 1",
         "title \"Own\"\nslice \"a\" 1 100%\n"},
        {"why negative", "pie\n\"a\" : 1\n\"b\" : -2",
         "why: line 3: can't draw a slice of -2"},
        {"why no value", "pie\n\"a\" : 1\n\"b\" : many",
         "why: line 3: can't read \"b\" : many"},
        {"why no colon", "pie\n\"a\" 1",
         "why: line 2: can't read \"a\" 1"},
        {"why nothing", "pie title Pets",
         "why: nothing to draw"},
        {"why only zeros", "pie\n\"a\" : 0",
         "why: nothing to draw"},
        {"why a description has no end", "pie\naccDescr {\nsome words",
         "why: line 2: no } for its {"},

        // Gantt charts
        {"after others, and in a row", "gantt\n    title A Gantt Diagram\n"
         "    dateFormat YYYY-MM-DD\n    section Section\n"
         "        A task          :a1, 2014-01-01, 30d\n        Another task    :after a1, 20d\n"
         "    section Another\n        Task in Another :2014-01-12, 12d\n"
         "        another task    :24d",
         "title \"A Gantt Diagram\"\ntask \"A task\" in \"Section\" 2014-01-01 2014-01-31\n"
         "task \"Another task\" in \"Section\" 2014-01-31 2014-02-20\n"
         "task \"Task in Another\" in \"Another\" 2014-01-12 2014-01-24\n"
         "task \"another task\" in \"Another\" 2014-01-24 2014-02-17\n"},
        {"states", GANTT "Done :done, d1, 2014-01-06, 2014-01-08\n"
         "Active :active, d2, 2014-01-09, 3d\nFuture :d3, after d2, 5d\n"
         "Critical :crit, 2014-01-06, 24h\nCritical and done :crit, done, after d1, 2d\n"
         "Tags after the id :d4, crit, 2014-01-06, 1d\nLoud :DONE, 2014-01-06, 1d",
         "task \"Done\" 2014-01-06 2014-01-08 done\n"
         "task \"Active\" 2014-01-09 2014-01-12 active\ntask \"Future\" 2014-01-12 2014-01-17\n"
         "task \"Critical\" 2014-01-06 2014-01-07 critical\n"
         "task \"Critical and done\" 2014-01-08 2014-01-10 done, critical\n"
         "task \"Tags after the id\" 2014-01-06 2014-01-07 critical\n"
         "task \"Loud\" 2014-01-06 2014-01-07 done\n"},
        {"milestones and lines", GANTT "A :milestone, m1, 2026-01-15, 0d\n"
         "B :milestone, 2026-01-15, 4d\nC :milestone, m3, 2026-01-20\nD :milestone, 2026-01-21\n"
         "E :milestone, after m1\nF :vert, v1, 2026-01-22, 0d\n"
         "G :vert, milestone, crit, 2026-01-23\nH :milestone, 1d",
         "task \"A\" 2026-01-15 stone\ntask \"B\" 2026-01-17 stone\ntask \"C\" 2026-01-20 stone\n"
         "task \"D\" 2026-01-21 stone\ntask \"E\" 2026-01-15 stone\ntask \"F\" 2026-01-22 vert\n"
         "task \"G\" 2026-01-23 critical vert\ntask \"H\" 2026-01-23T12:00 stone\n"},
        {"until others", GANTT "A :a, 2026-01-05, until b\nB :b, 2026-01-20, 5d\n"
         "C :c, 2026-01-25, 1d\nD :after a, until c b",
         "task \"A\" 2026-01-05 2026-01-20\ntask \"B\" 2026-01-20 2026-01-25\n"
         "task \"C\" 2026-01-25 2026-01-26\ntask \"D\" 2026-01-20 2026-01-20\n"},
        {"the latest and the earliest of some", GANTT "A :a, 2026-01-05, 3d\n"
         "B :b, 2026-01-05, 9d\nC :c, after a b, 1d\nD :d, after b a, 1d\n"
         "E :e, 2026-01-01, until a c b",
         "task \"A\" 2026-01-05 2026-01-08\ntask \"B\" 2026-01-05 2026-01-14\n"
         "task \"C\" 2026-01-14 2026-01-15\ntask \"D\" 2026-01-14 2026-01-15\n"
         "task \"E\" 2026-01-01 2026-01-05\n"},
        {"before the tasks they wait for", GANTT "C :c, after b, 1d\nB :b, after a, 1d\nD :1d\n"
         "A :a, 2026-01-05, 1d",
         "task \"C\" 2026-01-07 2026-01-08\ntask \"B\" 2026-01-06 2026-01-07\n"
         "task \"D\" 2026-01-07 2026-01-08\ntask \"A\" 2026-01-05 2026-01-06\n"},
        {"weekends off", GANTT "excludes weekends\nA :a, 2026-01-08, 3d\nB :b, after a, 5d\n"
         "Fixed :2026-01-08, 2026-01-13\nUntil :2026-01-08, until b\n"
         "Stone :milestone, after b, 0d",
         "task \"A\" 2026-01-08 2026-01-13\ntask \"B\" 2026-01-13 2026-01-20\n"
         "task \"Fixed\" 2026-01-08 2026-01-13\ntask \"Until\" 2026-01-08 2026-01-13\n"
         "task \"Stone\" 2026-01-20 stone\noff 2026-01-10 2026-01-12\noff 2026-01-17 2026-01-19\n"},
        {"Fridays and Saturdays off", GANTT "excludes weekends\nweekend friday\n"
         "A :a, 2026-01-08, 3d",
         "task \"A\" 2026-01-08 2026-01-13\noff 2026-01-09 2026-01-11\n"},
        {"days off by name and date, but one", GANTT "excludes monday, 2026-01-07, 2026-01-14\n"
         "excludes sunday\nincludes 2026-01-12\nA :a, 2026-01-06, 6d",
         "task \"A\" 2026-01-06 2026-01-14\noff 2026-01-07 2026-01-08\n"
         "off 2026-01-11 2026-01-12\n"},
        {"words with colons", "gantt\ndateFormat: DD.MM.YYYY\nexcludes: weekends\n"
         "weekend: friday\nsection: One\ntitle: Two\nA: 08.01.2026, 2d",
         "title \"Two\"\ntask \"A\" in \"One\" 2026-01-08 2026-01-12\noff 2026-01-09 2026-01-11\n"},
        {"colons of times", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "Lunch at 12:30 :a, 2026-01-01 12:30, 1h\n"
         "Call at 2:05 PM: 2026-01-01 14:05, 2026-01-01 15:10",
         "task \"Lunch at 12:30\" 2026-01-01T12:30 2026-01-01T13:30\n"
         "task \"Call at 2:05 PM\" 2026-01-01T14:05 2026-01-01T15:10\n"},
        {"halves of the day in no format", "gantt\ndateFormat HH:mm\nLunch :2:05 PM, 30m\n"
         "Tea   :3:00pm, 30m",
         "axis \"%H:%M\"\nreadout \"%H:%M\"\ntask \"Lunch\" 1970-01-01T14:05 1970-01-01T14:35\n"
         "task \"Tea\" 1970-01-01T15:00 1970-01-01T15:30\n"},
        {"every day off", GANTT "excludes monday tuesday wednesday thursday friday saturday sunday\n"
         "A :a, 2026-01-06, 1h",
         "task \"A\" 2026-01-06 2026-01-06T01:00\noff 2026-01-06 2026-01-06T01:00\n"},
        {"a century of weekends off", GANTT "excludes weekends\nA :a, 2026-01-05, 100y",
         "task \"A\" 2026-01-05 2166-01-03\n"},
        {"short ids and ids in other scripts", GANTT "A :2026-01-01, 3d\nB :1, 3d\nF :12ab, 1d\n"
         "C :需求, 3d\nD :after 1, 1d\nE :after 需求, 1d",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"B\" 2026-01-04 2026-01-07\n"
         "task \"F\" 2026-01-07 2026-01-08\ntask \"C\" 2026-01-08 2026-01-11\n"
         "task \"D\" 2026-01-07 2026-01-08\ntask \"E\" 2026-01-11 2026-01-12\n"},
        {"colons before a length, and before a time", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "Task 1: Step 2:2026-01-15 10:30, 30m\nBuild: phase 2:3d\nTask one: part 3:30m\n"
         "10:00 Standup: after x: x, 2026-01-15 10:00, 15m",
         "task \"Task 1: Step 2\" 2026-01-15T10:30 2026-01-15T11:00\n"
         "task \"Build: phase 2\" 2026-01-15T11:00 2026-01-18T11:00\n"
         "task \"Task one: part 3\" 2026-01-18T11:00 2026-01-18T11:30\n"
         "task \"10:00 Standup: after x\" 2026-01-15T10:00 2026-01-15T10:15\n"},
        {"tags without their commas", GANTT "Plan :crit 2026-01-05, 3d\n"
         "Done early :done, 2026-01-06, 1d\nBuild :b, active  2026-01-12, 2026-01-14\n"
         "Ship :milestone 2026-01-15",
         "task \"Plan\" 2026-01-05 2026-01-08 critical\n"
         "task \"Done early\" 2026-01-06 2026-01-07 done\n"
         "task \"Build\" 2026-01-12 2026-01-14 active\ntask \"Ship\" 2026-01-15 stone\n"},
        {"ids that begin as tags", "gantt\nLaunch :milestone 2026, 2026-03-01, 5d\n"
         "Then :crit, done 1, after milestone 2026, 1d",
         "task \"Launch\" 2026-03-01 2026-03-06\ntask \"Then\" 2026-03-06 2026-03-07 critical\n"},
        {"and before clock times", "gantt\ndateFormat HH:mm:ss\n"
         "Alert fires :milestone 09:05:30, 0s\nPage sent :crit, 09:05:40, 20s\n"
         "Restart :active 09:06:00, 90s",
         "axis \"%H:%M:%S\"\nreadout \"%H:%M:%S\"\n"
         "task \"Alert fires\" 1970-01-01T09:05:30 stone\n"
         "task \"Page sent\" 1970-01-01T09:05:40 1970-01-01T09:06 critical\n"
         "task \"Restart\" 1970-01-01T09:06 1970-01-01T09:07:30 active\n"},
        {"a name that ends in a number before a date", "gantt\ndateFormat DD/MM/YYYY\n"
         "Phase 1: Step 1:08/01/2026, 3d\nPhase 1: Step 2:15/01/2026, 3d",
         "task \"Phase 1: Step 1\" 2026-01-08 2026-01-11\n"
         "task \"Phase 1: Step 2\" 2026-01-15 2026-01-18\n"},
        {"and before a clock time", "gantt\ndateFormat HH:mm\nDay 1: Step 12:09:30, 30m\n"
         "Day 1: Café 12:10:30, 30m\nDay 1: B 12:11:30, 30m\nDay 1: Lunch 12:15:4:05, 45m\n"
         "Step 12:13:30, 30m\nStep 9:30, 45m\nPhase 1: Step 2: 10, 3m",
         "axis \"%H:%M\"\nreadout \"%H:%M\"\n"
         "task \"Day 1: Step 12\" 1970-01-01T09:30 1970-01-01T10:00\n"
         "task \"Day 1: Café 12\" 1970-01-01T10:30 1970-01-01T11:00\n"
         "task \"Day 1: B 12\" 1970-01-01T11:30 1970-01-01T12:00\n"
         "task \"Day 1: Lunch 12:15\" 1970-01-01T04:05 1970-01-01T04:50\n"
         "task \"Step 12\" 1970-01-01T13:30 1970-01-01T14:00\n"
         "task \"Step 9\" 1970-01-01T14:00 1970-01-01T14:45\n"
         "task \"Phase 1: Step 2\" 1970-01-01T14:45 1970-01-01T14:48\n"},
        {"and before a number", "gantt\ndateFormat X\naxisFormat %s\nCore 1: Job 2:10, 20",
         "axis \"%s\"\nreadout \"%s\"\n"
         "task \"Core 1: Job 2\" 1970-01-01T00:00:10 1970-01-01T00:00:20\n"},
        {"why every day off", GANTT "excludes monday tuesday wednesday thursday friday saturday sunday\n"
         "A :a, 2026-01-06, 1d",
         "why: line 4: all days are off for A"},
        {"lengths", GANTT "A :2026-01-31, 1M\nB :2026-01-31, 1m\nC :2024-02-29, 1y\n"
         "D :2026-01-01, 1.5d\nE :2026-01-01, 1.5M\nF :2026-01-01, 2 weeks\n"
         "G :2026-01-01, 3 days\nH :2026-01-01, 90min\nI :2026-01-01, 250ms\n"
         "J :2026-01-01, 12 Months\nK :2026-12-31, 14M",
         "task \"A\" 2026-01-31 2026-02-28\ntask \"B\" 2026-01-31 2026-01-31T00:01\n"
         "task \"C\" 2024-02-29 2025-02-28\ntask \"D\" 2026-01-01 2026-01-02T12:00\n"
         "task \"E\" 2026-01-01 2026-02-16\ntask \"F\" 2026-01-01 2026-01-15\n"
         "task \"G\" 2026-01-01 2026-01-04\ntask \"H\" 2026-01-01 2026-01-01T01:30\n"
         "task \"I\" 2026-01-01 2026-01-01T00:00:00.250\ntask \"J\" 2026-01-01 2027-01-01\n"
         "task \"K\" 2026-12-31 2028-02-29\n"},
        {"all units of lengths", GANTT "A :a, 2026-01-01, 500ms\nB :a, 2026-01-01, 90s\n"
         "C :a, 2026-01-01, 30 sec\nD :a, 2026-01-01, 90m\nE :a, 2026-01-01, 45min\n"
         "F :a, 2026-01-01, 2 minutes\nG :a, 2026-01-01, 36h\nH :a, 2026-01-01, 2hr\n"
         "I :a, 2026-01-01, 1 hour\nJ :a, 2026-01-01, 2wk\nK :a, 2026-01-01, 3 weeks\n"
         "L :a, 2026-01-01, 2M\nM :a, 2026-01-01, 3mo\nN :a, 2026-01-01, 1 month\n"
         "O :a, 2026-01-01, 2y\nP :a, 2026-01-01, 1yr\nQ :a, 2026-01-01, 2 years\n"
         "R :a, 2026-01-01, 1 Second\nS :a, 2026-01-01, 1.5y",
         "task \"A\" 2026-01-01 2026-01-01T00:00:00.500\n"
         "task \"B\" 2026-01-01 2026-01-01T00:01:30\ntask \"C\" 2026-01-01 2026-01-01T00:00:30\n"
         "task \"D\" 2026-01-01 2026-01-01T01:30\ntask \"E\" 2026-01-01 2026-01-01T00:45\n"
         "task \"F\" 2026-01-01 2026-01-01T00:02\ntask \"G\" 2026-01-01 2026-01-02T12:00\n"
         "task \"H\" 2026-01-01 2026-01-01T02:00\ntask \"I\" 2026-01-01 2026-01-01T01:00\n"
         "task \"J\" 2026-01-01 2026-01-15\ntask \"K\" 2026-01-01 2026-01-22\n"
         "task \"L\" 2026-01-01 2026-03-01\ntask \"M\" 2026-01-01 2026-04-01\n"
         "task \"N\" 2026-01-01 2026-02-01\ntask \"O\" 2026-01-01 2028-01-01\n"
         "task \"P\" 2026-01-01 2027-01-01\ntask \"Q\" 2026-01-01 2028-01-01\n"
         "task \"R\" 2026-01-01 2026-01-01T00:00:01\ntask \"S\" 2026-01-01 2027-07-01\n"},
        {"days off before 1970", GANTT "excludes weekends\nA :1969-12-26, 3d",
         "task \"A\" 1969-12-26 1969-12-31\noff 1969-12-27 1969-12-29\n"},
        {"ends that are whole days", GANTT "inclusiveEndDates\nA :2026-01-01, 2026-01-02\nB :2d",
         "task \"A\" 2026-01-01 2026-01-03\ntask \"B\" 2026-01-03 2026-01-05\n"},
        {"clock times", "gantt\ndateFormat HH:mm\nA :09:00, 30m\nB :09:30, 10:45\n"
         "C :milestone, 11:00, 0m\nD :23:30, 1h",
         "axis \"%H:%M\"\nreadout \"%H:%M\"\ntask \"A\" 1970-01-01T09:00 1970-01-01T09:30\n"
         "task \"B\" 1970-01-01T09:30 1970-01-01T10:45\ntask \"C\" 1970-01-01T11:00 stone\n"
         "task \"D\" 1970-01-01T23:30 1970-01-02T00:30\n"},
        {"clock times with seconds, and a format for them", "gantt\ndateFormat HH:mm:ss\n"
         "axisFormat %M:%S\nA :00:00:10, 5s",
         "axis \"%M:%S\"\nreadout \"%H:%M:%S\"\n"
         "task \"A\" 1970-01-01T00:00:10 1970-01-01T00:00:15\n"},
        {"seconds before the half of the day", "gantt\ndateFormat h:mm:ss A\nA :9:00:05 pm, 5s",
         "axis \"%H:%M:%S\"\nreadout \"%H:%M:%S\"\n"
         "task \"A\" 1970-01-01T21:00:05 1970-01-01T21:00:10\n"},
        {"dates in other orders", "gantt\ndateFormat DD/MM/YYYY\nA :03/02/2026, 10/02/2026\n"
         "B :3/2/2026, 1d",
         "task \"A\" 2026-02-03 2026-02-10\ntask \"B\" 2026-02-03 2026-02-04\n"},
        {"dates and times", "gantt\ndateFormat YYYY-MM-DD HH:mm\nA :2026-02-03 08:05, 90m\n"
         "B :2026-02-03 08:05, 2026-02-03 24:00\nC :2026-02-03, 1d",
         "task \"A\" 2026-02-03T08:05 2026-02-03T09:35\ntask \"B\" 2026-02-03T08:05 2026-02-04\n"
         "task \"C\" 2026-02-03 2026-02-04\n"},
        {"months by name", "gantt\ndateFormat MMMM Do YYYY\nA :February 3rd 2026, 1d\n"
         "B :feb 21st 2026, 1d",
         "task \"A\" 2026-02-03 2026-02-04\ntask \"B\" 2026-02-21 2026-02-22\n"},
        {"what a format has besides", "gantt\ndateFormat [on] D/M/YYYY HH:mm Z\n"
         "A :on 3/2/2026 08:00 +01:30, 1h\nB :on 3/2/2026 08:00 -0800, 1h\n"
         "C :on 3/2/2026 08:00 Z, 1h\nD :on 3/2/2026 08:00 +02, 1h",
         "task \"A\" 2026-02-03T06:30 2026-02-03T07:30\n"
         "task \"B\" 2026-02-03T16:00 2026-02-03T17:00\n"
         "task \"C\" 2026-02-03T08:00 2026-02-03T09:00\n"
         "task \"D\" 2026-02-03T06:00 2026-02-03T07:00\n"},
        {"signs twice", "gantt\ndateFormat YYYY--MM--DD\nA :2026--02--03, 1d",
         "task \"A\" 2026-02-03 2026-02-04\n"},
        {"midnight at a day's end", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "A :2026-02-03 20:00, 2026-02-03 24:00",
         "task \"A\" 2026-02-03T20:00 2026-02-04\n"},
        {"which century", "gantt\ndateFormat YY-MM-DD\nA :68-01-01, 1d\nB :69-01-01, 1d",
         "task \"A\" 2068-01-01 2068-01-02\ntask \"B\" 1969-01-01 1969-01-02\n"},
        {"short years, and one alone", "gantt\ndateFormat D.M.YY\nA :3.2.26, 1d\nB :3.2.69, 1d\n"
         "C :2026, 1d",
         "task \"A\" 2026-02-03 2026-02-04\ntask \"B\" 1969-02-03 1969-02-04\n"
         "task \"C\" 2026-01-01 2026-01-02\n"},
        {"halves of the day", "gantt\ndateFormat YYYY-MM-DD hh:mm A\nA :2026-02-03 08:05 AM, 1h\n"
         "B :2026-02-03 08:05 pm, 1h\nC :2026-02-03 12:05 AM, 1h\nD :2026-02-03 12:05 PM, 1h",
         "task \"A\" 2026-02-03T08:05 2026-02-03T09:05\n"
         "task \"B\" 2026-02-03T20:05 2026-02-03T21:05\n"
         "task \"C\" 2026-02-03T00:05 2026-02-03T01:05\n"
         "task \"D\" 2026-02-03T12:05 2026-02-03T13:05\n"},
        {"numbers of seconds and milliseconds", "gantt\ndateFormat X\nA :1767571200, 1d",
         "task \"A\" 2026-01-05 2026-01-06\n"},
        {"and of milliseconds", "gantt\ndateFormat x\nA :1767571200000, 1767657600000",
         "task \"A\" 2026-01-05 2026-01-06\n"},
        {"counted seconds", "gantt\ndateFormat X\naxisFormat %s\nA :0, 3\nB :3, 7",
         "axis \"%s\"\nreadout \"%s\"\ntask \"A\" 1970-01-01 1970-01-01T00:00:03\n"
         "task \"B\" 1970-01-01T00:00:03 1970-01-01T00:00:07\n"},
        {"counted milliseconds, without a format", "gantt\ndateFormat x\nA :0, 120\nB :120, 1500",
         "readout \"%H:%M:%S.%L\"\ntask \"A\" 1970-01-01 1970-01-01T00:00:00.120\n"
         "task \"B\" 1970-01-01T00:00:00.120 1970-01-01T00:00:01.500\n"},
        {"counted milliseconds on an axis that begins again", "gantt\ndateFormat x\n"
         "axisFormat %L ms\nWait :140, 1350\nLoad :1350, 2100",
         "axis \"%L ms\"\nreadout \"%H:%M:%S.%L\"\n"
         "task \"Wait\" 1970-01-01T00:00:00.140 1970-01-01T00:00:01.350\n"
         "task \"Load\" 1970-01-01T00:00:01.350 1970-01-01T00:00:02.100\n"},
        {"and on one that doesn't", "gantt\ndateFormat x\naxisFormat %L ms\nWait :20, 140\n"
         "Load :140, 999",
         "axis \"%L ms\"\nreadout \"%L ms\"\n"
         "task \"Wait\" 1970-01-01T00:00:00.020 1970-01-01T00:00:00.140\n"
         "task \"Load\" 1970-01-01T00:00:00.140 1970-01-01T00:00:00.999\n"},
        {"counted seconds on an axis that begins again", "gantt\ndateFormat X\naxisFormat %S\n"
         "A :0, 40\nB :40, 130",
         "axis \"%S\"\nreadout \"%H:%M:%S\"\ntask \"A\" 1970-01-01 1970-01-01T00:00:40\n"
         "task \"B\" 1970-01-01T00:00:40 1970-01-01T00:02:10\n"},
        {"counted milliseconds on an axis too coarse for them", "gantt\ndateFormat x\n"
         "axisFormat %s\nA :0, 20\nB :20, 2000",
         "axis \"%s\"\nreadout \"%H:%M:%S.%L\"\ntask \"A\" 1970-01-01 1970-01-01T00:00:00.020\n"
         "task \"B\" 1970-01-01T00:00:00.020 1970-01-01T00:00:02\n"},
        {"counted days", "gantt\ndateFormat X\naxisFormat Day %j\nA :0, 86400\nB :86400, 259200",
         "axis \"Day %j\"\nreadout \"Day %j\"\ntask \"A\" 1970-01-01 1970-01-02\n"
         "task \"B\" 1970-01-02 1970-01-04\n"},
        {"more seconds than a day has", "gantt\ndateFormat X\nA :0, 90000",
         "task \"A\" 1970-01-01 1970-01-02T01:00\n"},
        {"numbers that are dates, by the day", "gantt\ndateFormat X\naxisFormat %m-%d\n"
         "A :1767571200, 2h\nB :1767657600, 2h",
         "axis \"%m-%d\"\ntask \"A\" 2026-01-05 2026-01-05T02:00\n"
         "task \"B\" 2026-01-06 2026-01-06T02:00\n"},
        {"milliseconds alone", "gantt\ndateFormat SSS\nA :120, 300ms\nB :500, 20ms",
         "axis \"%H:%M:%S.%L\"\nreadout \"%H:%M:%S.%L\"\n"
         "task \"A\" 1970-01-01T00:00:00.120 1970-01-01T00:00:00.420\n"
         "task \"B\" 1970-01-01T00:00:00.500 1970-01-01T00:00:00.520\n"},
        {"clock times with an axis of its own", "gantt\ndateFormat HH:mm\naxisFormat %H\n"
         "A :09:00, 30m",
         "axis \"%H\"\nreadout \"%H:%M\"\ntask \"A\" 1970-01-01T09:00 1970-01-01T09:30\n"},
        {"text in a format, and a zone", "gantt\ndateFormat YYYY-MM-DD[T]HH:mm:ss.SSSZ\n"
         "A :2026-02-03T08:05:01.25+01:30, 1s\nB :2026-02-03T08:05:01.5Z, 1s\n"
         "C :2026-02-03T08:05:01.007-0800, 1s",
         "task \"A\" 2026-02-03T06:35:01.250 2026-02-03T06:35:02.250\n"
         "task \"B\" 2026-02-03T08:05:01.500 2026-02-03T08:05:02.500\n"
         "task \"C\" 2026-02-03T16:05:01.007 2026-02-03T16:05:02.007\n"},
        {"dates with slashes, months, and years of two digits", "gantt\ntitle Q&amp;A;\n"
         "A :2026/02/01, 30d\nB :3/4/2026, 3/10/26\nC :May 2026, 30d",
         "title \"Q&A\"\ntask \"A\" 2026-02-01 2026-03-03\ntask \"B\" 2026-03-04 2026-03-10\n"
         "task \"C\" 2026-05-01 2026-05-31\n"},
        {"a format with minutes for months", "gantt\ndateFormat yyyy-mm-dd\naxisFormat\n"
         "A :2026-02-01, 30d",
         "task \"A\" 2026-02-01 2026-03-03\n"},
        {"more dates to be read", "gantt\nA :2026.02.01, 1d\nB :2026/02/03 12:00, 1d\n"
         "C :2/5/2026 12:00, 1d\nD :7-Feb-2026, 1d\nE :9 Feb 26, 1d",
         "task \"A\" 2026-02-01 2026-02-02\ntask \"B\" 2026-02-03T12:00 2026-02-04T12:00\n"
         "task \"C\" 2026-02-05T12:00 2026-02-06T12:00\ntask \"D\" 2026-02-07 2026-02-08\n"
         "task \"E\" 2026-02-09 2026-02-10\n"},
        {"days with clock times of another form", GANTT "A :2026-01-15 9:00, 1h\n"
         "B :2026-01-15 2:05 PM, 1h\nC :16-Jan-26, 1d",
         "task \"A\" 2026-01-15T09:00 2026-01-15T10:00\n"
         "task \"B\" 2026-01-15T14:05 2026-01-15T15:05\ntask \"C\" 2026-01-16 2026-01-17\n"},
        {"a format the dates aren't in", "gantt\ndateFormat DD-MM-YYYY\nA :2026-02-03, 1d\n"
         "B :02/28/2026, 1d\nC :3 Feb 2026, 1d\nD :Feb 3 2026, 1d\nE :2026-02, 2026-03",
         "task \"A\" 2026-02-03 2026-02-04\ntask \"B\" 2026-02-28 2026-03-01\n"
         "task \"C\" 2026-02-03 2026-02-04\ntask \"D\" 2026-02-03 2026-02-04\n"
         "task \"E\" 2026-02-01 2026-03-01\n"},
        {"no format", "gantt\nA :a, 2026-02-03, 1d",
         "task \"A\" 2026-02-03 2026-02-04\n"},
        {"the format last", "gantt\nA :03.02.2026, 1d\ntitle Late\ndateFormat DD.MM.YYYY",
         "title \"Late\"\ntask \"A\" 2026-02-03 2026-02-04\n"},
        {"names", GANTT "Task one: details :a, 2026-01-01, 3d\n"
         "A, with (all) [of] {it} :after a, 1d\n\"In quotes\" :1d\nR&amp;D #35;1 <b>x</b> :1d\n"
         "全角コロン：b, 2026-01-02, 1d\nhttps://example.com/x :1d\nSection 1 :2026-01-01, 1d",
         "task \"Task one: details\" 2026-01-01 2026-01-04\n"
         "task \"A, with (all) [of] {it}\" 2026-01-04 2026-01-05\n"
         "task \"In quotes\" 2026-01-05 2026-01-06\ntask \"R&D #1 x\" 2026-01-06 2026-01-07\n"
         "task \"全角コロン\" 2026-01-02 2026-01-03\n"
         "task \"https://example.com/x\" 2026-01-03 2026-01-04\n"},
        {"waiting for a name", GANTT "The design :2026-01-01, 3d\nB :b, after The design, 1d\n"
         "C :c, after the design, 1d\nD :after B C, 1d",
         "task \"The design\" 2026-01-01 2026-01-04\ntask \"B\" 2026-01-04 2026-01-05\n"
         "task \"C\" 2026-01-04 2026-01-05\ntask \"D\" 2026-01-05 2026-01-06\n"},
        {"one name and one id twice", GANTT "A :a, 2026-01-01, 3d\nA :a, 2026-01-11, 3d\n"
         "B :after a, 1d\nA :1d",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"A~1\" 2026-01-11 2026-01-14\n"
         "task \"B\" 2026-01-14 2026-01-15\ntask \"A~2\" 2026-01-15 2026-01-16\n"},
        {"an id and a length", GANTT "A :a, 2026-01-01, 3d\nB :b, 2d\nC :c, , 2d\nD :after b, 1d,",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"B\" 2026-01-04 2026-01-06\n"
         "task \"C\" 2026-01-06 2026-01-08\ntask \"D\" 2026-01-06 2026-01-07\n"},
        {"sections twice, and tasks in none", GANTT "First :2026-01-01, 1d\nsection One\nA :1d\n"
         "section Two: more\nB :1d\nsection One\nC :1d",
         "task \"First\" 2026-01-01 2026-01-02\ntask \"A\" in \"One\" 2026-01-02 2026-01-03\n"
         "task \"B\" in \"Two: more\" 2026-01-03 2026-01-04\n"
         "task \"C\" in \"One\" 2026-01-04 2026-01-05\n"},
        {"what is ignored", GANTT "todayMarker off\ntickInterval 1week\nweekday monday\ntopAxis\n"
         "A :a, 2026-01-01, 3d;\nclick a href \"https://example.com\"\nclick a call f()\n"
         "B :1d %% a comment\nClick tracking :1d\nCall customers :1d\nWeekend :1d\n"
         "Weekday work :1d",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"B\" 2026-01-04 2026-01-05\n"
         "task \"Click tracking\" 2026-01-05 2026-01-06\n"
         "task \"Call customers\" 2026-01-06 2026-01-07\ntask \"Weekend\" 2026-01-07 2026-01-08\n"
         "task \"Weekday work\" 2026-01-08 2026-01-09\n"},
        {"an axis format", GANTT "axisFormat Week %V, %m/%d\nA :2026-01-01, 3d",
         "axis \"Week %V, %m/%d\"\ntask \"A\" 2026-01-01 2026-01-04\n"},
        {"an axis format that isn't one", GANTT "axisFormat %k %\nA :2026-01-01, 3d",
         "task \"A\" 2026-01-01 2026-01-04\n"},
        {"names of those without one", GANTT "A :2026-01-01, 3d\nB :b, 2026-02-01, 3d\n"
         "C :2026-03-01, 3d\nD :after task2, 1d\nE :after task1, 1d\nF :after task3 b, 1d",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"B\" 2026-02-01 2026-02-04\n"
         "task \"C\" 2026-03-01 2026-03-04\ntask \"D\" 2026-03-04 2026-03-05\n"
         "task \"E\" 2026-01-04 2026-01-05\ntask \"F\" 2026-03-05 2026-03-06\n"},
        {"why there aren't as many", GANTT "A :2026-01-01, 3d\nB :after task3, 1d",
         "why: line 4: no task is called task3"},
        {"why nobody has that name", GANTT "A :a, 2026-01-01, 3d\nB :after c, 3d",
         "why: line 4: no task is called c"},
        {"why they wait for each other", GANTT "A :a, after b, 3d\nB :b, after a, 3d\n"
         "C :2026-01-01, 3d",
         "why: line 3: can't tell when A is, as it waits for itself"},
        {"why some wait for a circle", GANTT "A :2026-01-01, 3d\nB :b, after d, 3d\n"
         "C :c, after b, 3d\nD :d, after a e, 3d\nE :e, after f, 3d\nF :f, after d, 3d",
         "why: line 6: can't tell when D is, as it waits for itself"},
        {"why one waits for the one after it", GANTT "U :2026-01-01, 1d\nV :after Y, 1d\n"
         "X :2026-02-01, 1d\nY :y, after z, 1d\nW :1d\nZ :z, after W, 1d",
         "why: line 6: can't tell when Y is, as it waits for itself"},
        {"why some wait for one until itself", GANTT "A :a, after b, 3d\n"
         "B :b, 2026-01-01, until c\nC :c, after b, 3d",
         "why: line 4: can't tell when B is, as it waits for itself"},
        {"until itself", GANTT "A :2026-01-01, 3d\nB :b, after a, until b",
         "task \"A\" 2026-01-01 2026-01-04\ntask \"B\" 2026-01-04 2026-01-04\n"},
        {"why no beginning", GANTT "section One\nA :3d",
         "why: line 4: the first task doesn't say when it begins"},
        {"why no colon", GANTT "Design the thing",
         "why: line 3: can't read Design the thing"},
        {"why no date", GANTT "A :a, 2026-13-01, 3d",
         "why: line 3: can't read when it is: a, 2026-13-01, 3d"},
        {"why no date that is", GANTT "A :2026-02-30, 3d",
         "why: line 3: can't read when it is: 2026-02-30, 3d"},
        {"why nobody can read that", GANTT "A :2026-01-01, 3d\nB :Q2 2026, 90d",
         "why: line 4: can't read when it is: Q2 2026, 90d"},
        {"why it isn't an id either", GANTT "A :2026-01-01, 3d\nB :2026Q1, 3d",
         "why: line 4: can't read when it is: 2026Q1, 3d"},
        {"why the time isn't one", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "Page :b, 2026-01-15 25:05, 30m",
         "why: line 3: can't read when it is: b, 2026-01-15 25:05, 30m"},
        {"why an hour has no 60 minutes", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "A :2026-01-01 09:60, 1h",
         "why: line 3: can't read when it is: 2026-01-01 09:60, 1h"},
        {"why a minute has no 60 seconds", "gantt\ndateFormat YYYY-MM-DD HH:mm:ss\n"
         "A :2026-01-01 09:00:60, 1h",
         "why: line 3: can't read when it is: 2026-01-01 09:00:60, 1h"},
        {"why a day has no 25 hours", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "A :2026-01-01 25:00, 1h",
         "why: line 3: can't read when it is: 2026-01-01 25:00, 1h"},
        {"why it ends at 24:00", "gantt\ndateFormat YYYY-MM-DD HH:mm\nA :2026-01-01 24:01, 1h",
         "why: line 3: can't read when it is: 2026-01-01 24:01, 1h"},
        {"why a time of three parts isn't one", "gantt\ndateFormat HH:mm\nA :09:00, 1h\n"
         "Page :b, 9:05:30 PM, 30m",
         "why: line 4: can't read when it is: b, 9:05:30 PM, 30m"},
        {"why a time after a name without its comma", "gantt\ndateFormat HH:mm:ss\n"
         "A :a1, 09:00:00, 1h\nRestart :b 09:05:30, 90s",
         "why: line 4: can't read when it is: b 09:05:30, 90s"},
        {"why a time without the colon before it", "gantt\ndateFormat HH:mm:ss\n"
         "A :a1, 09:00:00, 1h\nRestart 09:05:30, 90s",
         "why: line 4: can't read Restart 09:05:30, 90s"},
        {"why a time alone", "gantt\ndateFormat HH:mm:ss\nA :a1, 09:00:00, 1h\n9:05:30, 90s",
         "why: line 4: can't read 9:05:30, 90s"},
        {"why a time at the end", "gantt\ndateFormat HH:mm\nA :a1, 09:00, 1h\nDay 1: Lunch 12:15",
         "why: line 4: can't read when it is: Lunch 12:15"},
        {"why a time as the chart has it doesn't end a name", "gantt\ndateFormat HH:mm:ss\n"
         "A :a1, 09:00:00, 1h\nPhase 1: Step 2:09:30, 30m",
         "why: line 4: can't read when it is: Step 2:09:30, 30m"},
        {"why a time isn't a name's end", "gantt\ndateFormat YYYY-MM-DD HH:mm\n"
         "A :2026-01-01 09:00, 1h\nLunch :9:60am, 30m",
         "why: line 4: can't read when it is: 9:60am, 30m"},
        {"why it isn't an id", GANTT "A :2026-01-01, 3d\nB :2026/13/01, 3d",
         "why: line 4: can't read when it is: 2026/13/01, 3d"},
        {"why no day", "gantt\ndateFormat YYYY-MM-DD HH:mm\nA :2026-01-01 09:00, 3h\nB :12:00, 1h",
         "why: line 4: can't tell what day B is on"},
        {"why no year", GANTT "A :26-01-01, 3d",
         "why: line 3: can't read when it is: 26-01-01, 3d"},
        {"why no length", GANTT "A :a, 2026-01-01, soon",
         "why: line 3: can't read when it is: a, 2026-01-01, soon"},
        {"why too many parts", GANTT "A :a, b, 2026-01-01, 3d",
         "why: line 3: can't read when it is: a, b, 2026-01-01, 3d"},
        {"why nothing after the colon", GANTT "A :",
         "why: line 3: can't read A :"},
        {"why no name", GANTT ":a, 2026-01-01, 3d",
         "why: line 3: can't read :a, 2026-01-01, 3d"},
        {"why nothing", "gantt\ntitle Plan\nsection One",
         "why: nothing to draw"},

        // Mindmaps
        {"topics", MIND "  root((mindmap))\n    Origins\n      Long history\n"
         "      ::icon(fa fa-book)\n      Popularisation\n"
         "        British popular psychology author Tony Buzan\n    Research\n"
         "      On effectiveness<br/>and features\n    Tools\n      Pen and paper\n      Mermaid",
         "((mindmap))\n  Origins\n    Long history\n    Popularisation\n"
         "      British popular psychology author Tony Buzan\n  Research\n"
         "    On effectiveness|and features\n  Tools\n    Pen and paper\n    Mermaid\n"},
        {"shapes", MIND "  id[square]\n    id(round)\n    id((circle))\n    id{{hexagon}}\n"
         "    id)cloud(\n    id))bang((\n    id(-pill-)\n    [no id]\n    ((circle, no id))\n"
         "    )cloud, no id(\n    just text",
         "[square]\n  (round)\n  ((circle))\n  {{hexagon}}\n  ([cloud])\n  {{bang}}\n  ([pill])\n"
         "  [no id]\n  ((circle, no id))\n  ([cloud, no id])\n  just text\n"},
        {"brackets that are text", MIND "  Memory (virtual)\n    Paging (4 KiB) and more\n"
         "    f(x) = y\n    a [b] c\n    open(but not closed\n    array[0]\n"
         "    root((OS (2026)))\n    empty[]\n    ()",
         "Memory (virtual)\n  Paging (4 KiB) and more\n  f(x) = y\n  a [b] c\n"
         "  open(but not closed\n  [0]\n  ((OS (2026)))\n  empty[]\n  ()\n"},
        {"brackets of texts of their own", MIND "  root((Notes))\n    fork() and exec()\n"
         "    fork()\n    O(1) vs O(n)\n    O(n log n)\n    dp[i][j] and dp[i+1][j]\n"
         "    max(a, max(b, c))\n    f{x} or g{x}\n    id(a) or b)\n    id(\"a) and (b\")\n"
         "    id[\"quoted\"]\n    )over (a) cloud(",
         "((Notes))\n  fork() and exec()\n  fork()\n  O(1) vs O(n)\n  O(n log n)\n"
         "  dp[i][j] and dp[i+1][j]\n  (a, max(b, c))\n  f{x} or g{x}\n  (a) or b)\n"
         "  (a) and (b)\n  [quoted]\n  ([over (a) cloud])\n"},
        {"an O that is a label's", MIND "  root((O(n)))\n    O(Opportunities)\n"
         "    O[Open/Closed]\n    O((Objective))\n    O{{Observe}}\n    O)Openness(\n    O(Own)\n"
         "    O(size)\n    O(机会)\n    O(Возможности)\n    O(\"n\")",
         "((O(n)))\n  (Opportunities)\n  [Open/Closed]\n  ((Objective))\n  {{Observe}}\n"
         "  ([Openness])\n  (Own)\n  (size)\n  (机会)\n  (Возможности)\n  (n)\n"},
        {"an O that is how fast it grows", MIND "  root\n    O(1)\n    O(n)\n    O(nlogn)\n"
         "    O(n log n)\n    O((V+E) log V)\n    O(sqrt n)\n    O(√n)\n    O(α(n))\n"
         "    O(n²·m)\n    O(2^n)\n    O(n×m)\n    O(1/ε)",
         "root\n  O(1)\n  O(n)\n  O(nlogn)\n  O(n log n)\n  O((V+E) log V)\n  O(sqrt n)\n"
         "  O(√n)\n  O(α(n))\n  O(n²·m)\n  O(2^n)\n  O(n×m)\n  O(1/ε)\n"},
        {"one bracket around two", MIND "  Costs((Fixed) and (Variable))\n    d{{x} {y}}\n"
         "    e((OS (2026)))",
         "((Fixed) and (Variable))\n  d{{x} {y}}\n  ((OS (2026)))\n"},
        {"brackets around quotes, and beside them", MIND "  root\n    f(\"a\") and g(\"b\")\n"
         "    id(\"a\" )\n    id(\"a\") b\n    id(\"\")\n    id[\"one\ntwo\" ]\n    after",
         "root\n  f(\"a\") and g(\"b\")\n  (a)\n  id(\"a\") b\n  id(\"\")\n  [one|two]\n  after\n"},
        {"brackets in quotes", MIND "  a((\":) or :(\"))\n  b(\"x) or (y\")\n  b(\"x) or (yz\")\n"
         "  c[\"i] and [j\"]\n  (\"a\") and (\"b\")\n  (5\") and (6\")",
         "((:) or :())\n(x) or (y)\n(x) or (yz)\n[i] and [j]\n(\"a\") and (\"b\")\n"
         "(5\") and (6\")\n"},
        {"quotes", MIND "  root[\"A (quoted) one\"]\n    a(\"with ] and )\")\n"
         "    b[\"`**Bold** and\n    a second line`\"]\n    \"just quotes\"\n    c[\"not closed]",
         "[A (quoted) one]\n  (with ] and ))\n  [Bold and|a second line]\n  just quotes\n"
         "  c[\"not closed]\n"},
        {"after a text of several lines", MIND "  a[\"one\ntwo\"]\n    b\n      c",
         "[one|two]\n  b\n    c\n"},
        {"depth by blanks", MIND "        a\n            b\n          c\n           d\n         e",
         "a\n  b\n  c\n    d\n  e\n"},
        {"tabs", MIND "\ta\n\t\tb\n\t\t\tc\n\t\td",
         "a\n  b\n    c\n  d\n"},
        {"several first ones", MIND "  a\n    b\n  c\n    d\n e",
         "a\n  b\nc\n  d\ne\n"},
        {"no blanks at all", MIND "a\nb",
         "a\nb\n"},
        {"classes and icons", MIND "  a\n    b:::hot\n    c[text]:::urgent large\n    :::cool\n"
         "    d ::icon(x)\n    std::vector<int>\n    e((x)) :::f",
         "a\n  b\n  [text]\n  d\n  std::vector<int>\n  ((x))\n"},
        {"comments", "%% first\nmindmap\n  a %% one\n  %% two\n    b\n\n    %%three\n    c",
         "a\n  b\n  c\n"},
        {"markdown and entities", MIND "  **bold** *it* `code`\n    a &amp; b #35;1\n"
         "    __init__.py\n    1 * 2 * 3",
         "bold it `code`\n  a & b #1\n  init.py\n  1 * 2 * 3\n"},
        {"on the first line", "mindmap root((Topic))\n    a",
         "((Topic))\n  a\n"},
        {"in any case", "MindMap\n  a",
         "a\n"},
        {"a title in front", "---\ntitle: Front\n---\nmindmap\n  a",
         "title \"Front\"\na\n"},
        {"why nothing", MIND "  %% nothing",
         "why: nothing to draw"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "plots: ", cases[i].name), dgparsed(&a, cases[i].src), cases[i].want);
    }

    static struct { Str name, src, want; } const names[] = {
        {"a pie's slices", "pie\n\"Dogs\" : 3\n\"Cats\" : 2",
         "Pie chart, 2 slices: Dogs, Cats"},
        {"one slice, described", "pie\naccDescr: What there is\n\"Dogs\" : 3",
         "Pie chart, 1 slice: Dogs. What there is"},
        {"a pie's title", "pie title Pets\naccTitle: Pets at home\naccDescr {\n  Dogs and\n"
         "  cats\n}\n\"Dogs\" : 3",
         "Pets at home. Dogs and cats"},
        {"a Gantt chart's tasks", "gantt\ntitle\nA :2026-01-01, 1d\nB, too :1d",
         "Gantt chart, 2 tasks: A, B, too"},
        {"a Gantt chart's title and description", "gantt\ntitle Plan\n"
         "accDescription: until the end of January\nA :2026-01-01, 1d",
         "Plan. until the end of January"},
        {"a mindmap's topics", "mindmap\n  root((A))\n    B<br/>C",
         "Mindmap, 2 topics: A, B C"},
        {"one topic", "mindmap\n  A",
         "Mindmap, 1 topic: A"},
        {"a mindmap's title", "---\ntitle: Front\n---\nmindmap\n  A",
         "Front"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "plots' name: ", names[i].name), dgnamed(&a, names[i].src), names[i].want);
    }
}

static void test_plotscene(Test *t)
{
    static struct { Str name; f32 width; Str src, want; } const cases[] = {
        {"a pie", 300, "pie showData\ntitle Pets\n\"Dogs\" : 3\n\"Cats\" : 1",
         "chart 300x244 plot 0,22 222,244\nname \"Pets\"\narc 111,133 r0-110 a0-4.7 s0 clip\n"
         "arc 111,133 r0-110 a0-4.7 w1 bg clip\narc 111,133 r0-110 a4.7-6.3 s1 clip\n"
         "arc 111,133 r0-110 a4.7-6.3 w1 bg clip\n"
         "text 202.9,224.9 \"75%\" small center middle text clip\n"
         "text 19.1,41.1 \"25%\" small center middle text clip\nrect 238,23 248,33 s0\n"
         "text 252,28 \"Dogs [3]\" small left middle dim\nrect 238,39 248,49 s1\n"
         "text 252,44 \"Cats [1]\" small left middle dim\ntext 0,0 \"Pets\" bold left top text\n"
         "hit arc 111,133 r0-110 a0-4.7 item 0 \"Slice: Dogs [3] | Value: 3 | Share: 75%\"\n"
         "hit arc 111,133 r0-110 a4.7-6.3 item 2 \"Slice: Cats [1] | Value: 1 | Share: 25%\"\n"},
        {"tasks of every state", 420, "gantt\ntitle Plan\ndateFormat YYYY-MM-DD\n"
         "excludes weekends\nsection One\nA :done, a, 2026-01-08, 3d\nB :crit, after a, 2d\n"
         "section Two\nC :active, 2026-01-08, 1d\nD :milestone, crit, after a, 0d\n"
         "E :vert, 2026-01-12, 0d",
         "chart 420x167 plot 14,28 372,148\nname \"Plan\"\nseg 70.9,28 70.9,148 w1 rule\n"
         "seg 168.6,28 168.6,148 w1 rule\nseg 266.3,28 266.3,148 w1 rule\n"
         "seg 364,28 364,148 w1 rule\nrect 119.7,28 217.4,148 #808080@0.15 clip\n"
         "rect 22,33 265.3,47 s0@0.45 clip\nrect 266.3,57 363,71 s0 clip\n"
         "rect 266.3,57 363,71 w2 text clip\nrect 22,81 69.9,95 s1 clip\n"
         "circle 266.3,112 r5.4 s1\ncircle 266.3,112 r5.4 w2 text\n"
         "circle 217.4,136 r5.4 s1\nseg 217.4,28 217.4,148 w1 s1 clip\n"
         "seg 14,148 372,148 w1 dim\nseg 70.9,148 70.9,153 w1 dim\n"
         "text 70.9,155 \"Jan 09\" small center top dim\nseg 168.6,148 168.6,153 w1 dim\n"
         "text 168.6,155 \"Jan 11\" small center top dim\nseg 266.3,148 266.3,153 w1 dim\n"
         "text 266.3,155 \"Jan 13\" small center top dim\nseg 364,148 364,153 w1 dim\n"
         "text 364,155 \"Jan 15\" small center top dim\nseg 14,28 14,148 w1 dim\n"
         "seg 9,40 14,40 w1 dim\ntext 6,40 \"A\" small right middle dim\nseg 9,64 14,64 w1 dim\n"
         "text 6,64 \"B\" small right middle dim\nseg 9,88 14,88 w1 dim\n"
         "text 6,88 \"C\" small right middle dim\nseg 9,112 14,112 w1 dim\n"
         "text 6,112 \"D\" small right middle dim\nseg 9,136 14,136 w1 dim\n"
         "text 6,136 \"E\" small right middle dim\nrect 388,29 398,39 s0\n"
         "text 402,34 \"One\" small left middle dim\nrect 388,45 398,55 s1\n"
         "text 402,50 \"Two\" small left middle dim\ntext 0,0 \"Plan\" bold left top text\nhit "
         "box 22,33 265.3,47 item 5 \"Task: A | Start: Jan 08, 2026 | End: Jan 13, 2026 | "
         "Section: One | State: done\"\nhit box 266.3,57 363,71 item 6 \"Task: B | Start: Jan "
         "13, 2026 | End: Jan 15, 2026 | Section: One | State: critical\"\nhit box 22,81 69.9,95 "
         "item 8 \"Task: C | Start: Jan 08, 2026 | End: Jan 09, 2026 | Section: Two | State: "
         "active\"\nhit point 266.3,112 item 9 \"Task: D | Start: Jan 13, 2026 | Section: Two | "
         "State: critical\"\n"
         "hit point 217.4,136 item 11 \"Task: E | Start: Jan 12, 2026 | Section: Two\"\n"
         "hit box 214.4,25 220.4,151 item 12 \"Start: Jan 12, 2026 | Section: Two | Task: E\"\n"},
        {"tasks in no section, by the clock", 300, "gantt\ndateFormat HH:mm\nA :09:00, 30m\nB :1h",
         "chart 300x73 plot 14,6 300,54\nname \"Gantt chart, 2 tasks: A, B\"\n"
         "seg 22,6 22,54 w1 rule\nseg 112,6 112,54 w1 rule\nseg 202,6 202,54 w1 rule\n"
         "seg 292,6 292,54 w1 rule\nrect 22,11 111,25 s0 clip\nrect 112,35 291,49 s0 clip\n"
         "seg 14,54 300,54 w1 dim\nseg 22,54 22,59 w1 dim\n"
         "text 22,61 \"09:00\" small center top dim\nseg 112,54 112,59 w1 dim\n"
         "text 112,61 \"09:30\" small center top dim\nseg 202,54 202,59 w1 dim\n"
         "text 202,61 \"10:00\" small center top dim\nseg 292,54 292,59 w1 dim\n"
         "text 292,61 \"10:30\" small right top dim\nseg 14,6 14,54 w1 dim\n"
         "seg 9,18 14,18 w1 dim\ntext 6,18 \"A\" small right middle dim\nseg 9,42 14,42 w1 dim\n"
         "text 6,42 \"B\" small right middle dim\n"
         "hit box 22,11 111,25 item 4 \"Task: A | Start: 09:00 | End: 09:30\"\n"
         "hit box 112,35 291,49 item 5 \"Task: B | Start: 09:30 | End: 10:30\"\n"},
        {"the first task at midnight", 300, "gantt\ndateFormat HH:mm\n"
         "Opens :milestone, 00:00, 0m\nBackup :00:00, 2h",
         "chart 300x73 plot 44,6 300,54\nname \"Gantt chart, 2 tasks: Opens, Backup\"\n"
         "seg 52,6 52,54 w1 rule\nseg 172,6 172,54 w1 rule\nseg 292,6 292,54 w1 rule\n"
         "rect 52,35 291,49 s0 clip\ncircle 52,18 r5.4 s0\nseg 44,54 300,54 w1 dim\n"
         "seg 52,54 52,59 w1 dim\ntext 52,61 \"00:00\" small center top dim\n"
         "seg 172,54 172,59 w1 dim\ntext 172,61 \"01:00\" small center top dim\n"
         "seg 292,54 292,59 w1 dim\ntext 292,61 \"02:00\" small right top dim\n"
         "seg 44,6 44,54 w1 dim\nseg 39,18 44,18 w1 dim\n"
         "text 36,18 \"Opens\" small right middle dim\nseg 39,42 44,42 w1 dim\n"
         "text 36,42 \"Backup\" small right middle dim\n"
         "hit box 52,35 291,49 item 3 \"Task: Backup | Start: 00:00 | End: 02:00\"\n"
         "hit point 52,18 item 4 \"Task: Opens | Start: 00:00\"\n"},
        {"tasks in the order given, one in no section", 300, "gantt\nZeta :crit, 2026-01-05, 1d\n"
         "section One\nAlpha :done, 1d\nMid :1d",
         "chart 300x97 plot 38,6 252,78\nname \"Gantt chart, 3 tasks: Zeta, Alpha, Mid\"\n"
         "seg 46,6 46,78 w1 rule\nseg 178,6 178,78 w1 rule\nrect 178,59 243,73 s0 clip\n"
         "rect 112,35 177,49 s0@0.45 clip\nrect 46,11 111,25 #808080 clip\n"
         "rect 46,11 111,25 w2 text clip\nseg 38,78 252,78 w1 dim\nseg 46,78 46,83 w1 dim\n"
         "text 46,85 \"Jan 05\" small center top dim\nseg 178,78 178,83 w1 dim\n"
         "text 178,85 \"Jan 07\" small center top dim\nseg 38,6 38,78 w1 dim\n"
         "seg 33,18 38,18 w1 dim\ntext 30,18 \"Zeta\" small right middle dim\n"
         "seg 33,42 38,42 w1 dim\ntext 30,42 \"Alpha\" small right middle dim\n"
         "seg 33,66 38,66 w1 dim\ntext 30,66 \"Mid\" small right middle dim\n"
         "rect 268,7 278,17 s0\ntext 282,12 \"One\" small left middle dim\nhit box 178,59 243,73 "
         "item 2 \"Task: Mid | Start: Jan 07, 2026 | End: Jan 08, 2026 | Section: One\"\nhit box "
         "112,35 177,49 item 3 \"Task: Alpha | Start: Jan 06, 2026 | End: Jan 07, 2026 | "
         "Section: One | State: done\"\nhit box 46,11 111,25 item 4 \"Task: Zeta | Start: Jan "
         "05, 2026 | End: Jan 06, 2026 | State: critical\"\n"},
        {"topics", 0, "mindmap\n  root((A topic))\n    sq[Square]\n      leaf\n      )cloud(\n"
         "    ro(Round)\n      {{hex}}\n      more\n        most",
         "chart 262x100 plot 0,0 262,100 any\n"
         "name \"Mindmap, 8 topics: A topic, Square, leaf, cloud, Round, hex, more, most\"\npath "
         "12 55,46 61,46 63.3,45.5 65.2,44.2 66.5,42.3 67,40 67,24 67.5,21.7 68.8,19.8 70.7,18.5 "
         "73,18 83,18 w1.2 dim\npath 11 137,18 143.5,18 145.6,17.6 147.4,16.4 148.6,14.6 "
         "149,12.5 149.4,10.4 150.6,8.6 152.4,7.4 154.5,7 165,7 w1.2 s0\npath 11 137,18 143,18 "
         "145.3,18.5 147.2,19.8 148.5,21.7 149,24 149.5,26.3 150.8,28.2 152.7,29.5 155,30 165,30 "
         "w1.2 s0\npath 12 55,46 61,46 63.3,46.5 65.2,47.8 66.5,49.7 67,52 67,69 67.5,71.3 "
         "68.8,73.2 70.7,74.5 73,75 83,75 w1.2 dim\npath 12 131,75 137,75 139.3,74.5 141.2,73.2 "
         "142.5,71.3 143,69 143,66 143.5,63.7 144.8,61.8 146.7,60.5 149,60 159,60 w1.2 s1\npath "
         "12 131,75 137,75 139.3,75.5 141.2,76.8 142.5,78.7 143,81 143,84 143.5,86.3 144.8,88.2 "
         "146.7,89.5 149,90 159,90 w1.2 s1\npath 2 201,90 229,90 w1.2 s1\n"
         "circle 28,46 r27 dim@0.12\ncircle 28,46 r27 w1 dim\n"
         "text 28,40 \"A\" bold center middle text\n"
         "text 28,52 \"topic\" bold center middle text\nrect 83,8 137,28 r2 s0@0.18\n"
         "rect 83,8 137,28 r2 w1 s0\ntext 110,18 \"Square\" text center middle text\n"
         "text 170,7 \"leaf\" small left middle text\nrect 165,21 217,39 r9 s0@0.18\n"
         "rect 165,21 217,39 r9 w1 s0\ntext 191,30 \"cloud\" small center middle text\n"
         "rect 83,65 131,85 r7 s1@0.18\nrect 83,65 131,85 r7 w1 s1\n"
         "text 107,75 \"Round\" text center middle text\n"
         "poly 6 163.5,51 199.5,51 204,60 199.5,69 163.5,69 159,60 s1@0.18\n"
         "poly 6 163.5,51 199.5,51 204,60 199.5,69 163.5,69 159,60 w1 s1\n"
         "text 181.5,60 \"hex\" small center middle text\nrect 159,81 201,99 r7 s1@0.18\n"
         "text 180,90 \"more\" small center middle text\n"
         "text 234,90 \"most\" small left middle text\n"},
        {"topics in little room", 180, "mindmap\n  A first topic\n    The second of them all\n"
         "      Another one of several words",
         "chart 180x22.2 plot 0,0 180,22.2\nname \"Mindmap, 3 topics: A first topic, The second "
         "of them all, Another one of several words\"\npath 2 39.8,11.1 58,11.1 w0.8 dim\n"
         "path 2 112.8,11.1 131.1,11.1 w0.8 s0\nrect 0.7,0.7 39.8,21.5 r4.6 dim@0.12\n"
         "rect 0.7,0.7 39.8,21.5 r4.6 w0.7 dim\n"
         "text 20.2,7.2 \"A first\" bold x0.65 center middle text\n"
         "text 20.2,15 \"topic\" bold x0.65 center middle text\n"
         "rect 58,0.7 112.8,21.5 r4.6 s0@0.18\n"
         "text 85.4,7.2 \"The second\" text x0.65 center middle text\n"
         "text 85.4,15 \"of them all\" text x0.65 center middle text\n"
         "text 134.3,4.6 \"Another one\" small x0.65 left middle text\n"
         "text 134.3,11.1 \"of several\" small x0.65 left middle text\n"
         "text 134.3,17.6 \"words\" small x0.65 left middle text\n"},
        {"boxed topics in little room", 260, "mindmap\n"
         "  root((A first topic of a few more words))\n"
         "    [boxed words as wide as there is room for them]\n"
         "    (round words as wide as there is room for them)\n"
         "    {{hexagon of some more words}}\n    words that are in no box at all",
         "chart 246x172 plot 0,0 246,172\nname \"Mindmap, 5 topics: A first topic of a few more "
         "words, boxed words as wide as there is room for them, round words as wide as there is "
         "room for them, hexagon of some more words, words that are in no box…\"\npath 12 93,90 "
         "99,90 101.3,89.5 103.2,88.2 104.5,86.3 105,84 105,29 105.5,26.7 106.8,24.8 108.7,23.5 "
         "111,23 121,23 w1.2 dim\npath 12 93,90 99,90 101.3,89.5 103.2,88.2 104.5,86.3 105,84 "
         "105,81 105.5,78.7 106.8,76.8 108.7,75.5 111,75 121,75 w1.2 dim\npath 12 93,90 99,90 "
         "101.3,90.5 103.2,91.8 104.5,93.7 105,96 105,115 105.5,117.3 106.8,119.2 108.7,120.5 "
         "111,121 121,121 w1.2 dim\npath 12 93,90 99,90 101.3,90.5 103.2,91.8 104.5,93.7 105,96 "
         "105,152 105.5,154.3 106.8,156.2 108.7,157.5 111,158 121,158 w1.2 dim\n"
         "circle 47,90 r46 dim@0.12\ncircle 47,90 r46 w1 dim\n"
         "text 47,72 \"A first\" bold center middle text\n"
         "text 47,84 \"topic of a\" bold center middle text\n"
         "text 47,96 \"few more\" bold center middle text\n"
         "text 47,108 \"words\" bold center middle text\nrect 121,1 235,45 r2 s0@0.18\n"
         "rect 121,1 235,45 r2 w1 s0\ntext 178,11 \"boxed words as\" text center middle text\n"
         "text 178,23 \"wide as there is\" text center middle text\n"
         "text 178,35 \"room for them\" text center middle text\nrect 121,53 235,97 r7 s1@0.18\n"
         "rect 121,53 235,97 r7 w1 s1\ntext 178,63 \"round words as\" text center middle text\n"
         "text 178,75 \"wide as there is\" text center middle text\n"
         "text 178,87 \"room for them\" text center middle text\n"
         "poly 6 129,105 237,105 245,121 237,137 129,137 121,121 s2@0.18\n"
         "poly 6 129,105 237,105 245,121 237,137 129,137 121,121 w1 s2\n"
         "text 183,115 \"hexagon of some\" text center middle text\n"
         "text 183,127 \"more words\" text center middle text\n"
         "text 126,152 \"words that are\" text left middle text\n"
         "text 126,164 \"in no box at all\" text left middle text\n"},
        {"topics in a map drawn smaller", 220, "mindmap\n  root((Some topic))\n"
         "    Internationalization\n      One of them\n        A few more of these words\n"
         "    A few more of these words\n    Another",
         "chart 220x39.9 plot 0,0 220,39.9\nname \"Mindmap, 6 topics: Some topic, "
         "Internationalization, One of them, A few more of these words, A few more of these "
         "words, Another\"\npath 12 28.1,22 31.2,22 32.4,21.8 33.4,21.1 34,20.1 34.3,18.9 "
         "34.3,11.8 34.5,10.6 35.2,9.6 36.2,8.9 37.3,8.7 42.5,8.7 w0.6 dim\n"
         "path 2 113.1,8.7 127.4,8.7 w0.6 s0\npath 2 170.4,8.7 184.7,8.7 w0.6 s0\npath 11 "
         "28.1,22 32,22 32.9,22.2 33.6,22.7 34.1,23.4 34.3,24.3 34.5,25.2 35,25.9 35.7,26.4 "
         "36.6,26.6 42.5,26.6 w0.6 dim\npath 12 28.1,22 31.2,22 32.4,22.2 33.4,22.9 34,23.9 "
         "34.3,25.1 34.3,32.7 34.5,33.9 35.2,34.9 36.2,35.6 37.3,35.8 42.5,35.8 w0.6 dim\n"
         "circle 14.3,22 r13.8 dim@0.12\ncircle 14.3,22 r13.8 w0.5 dim\n"
         "text 14.3,18.9 \"Some\" bold x0.51 center middle text\n"
         "text 14.3,25.1 \"topic\" bold x0.51 center middle text\n"
         "rect 42.5,3.6 113.1,13.8 r3.6 s0@0.18\n"
         "text 77.8,8.7 \"Internationalization\" text x0.51 center middle text\n"
         "rect 127.4,4.1 170.4,13.3 r3.6 s0@0.18\n"
         "text 148.9,8.7 \"One of them\" small x0.51 center middle text\n"
         "text 187.3,3.6 \"A few more\" small x0.51 left middle text\n"
         "text 187.3,8.7 \"of these\" small x0.51 left middle text\n"
         "text 187.3,13.8 \"words\" small x0.51 left middle text\n"
         "text 45,26.6 \"A few more of these words\" text x0.51 left middle text\n"
         "text 45,35.8 \"Another\" text x0.51 left middle text\n"},
        {"the reason", 300, "gantt\nA :soon",
         "not drawn: line 2: can't read when it is: soon\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        expect(t, concat(&a, "plots drawn: ", cases[i].name), dgscenestr(&a, cases[i].src, cases[i].width),
               cases[i].want);
    }
}

// A head, n lines of a kind, and how that ends: the reason, or nothing if
// its scene is drawn. In a line each % is its number, and each ^ is 50
// characters that take two in a spec.
static Str plotmany(Arena *a, Arena s, Str head, Str line, i32 n, Str end = {}, f32 width = 400)
{
    Buf b(a, 1<<12);
    print(&b, head);
    for (i32 i = 0; i < n; i++) {
        for (iz k = 0; k < line.len; k++) {
            if (line[k] == '%') {
                print(&b, (i64)i);
            } else if (line[k] == '^') {
                print(&b, "\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\");
            } else {
                putbyte(&b, line[k]);
            }
        }
    }
    print(&b, end);
    Str r = dgscenestr(a, s, finish(&b), width);
    return startswith(r, "not drawn: ") ? r : Str("");
}

// What is drawn of a source with that much room for what is kept, to read it
// and to draw it, or why nothing is.
static Str plotroomed(Arena *a, Arena room[3], Str src)
{
    ChartScene   r = {};
    ChartMeasure m = chartfixed();
    Diagram     *d = diagramparse(room, room[1], src, &r.why);
    r = !d ? r : d->spec.len ? dgplotscene(room, room[2], d, 300, 1, &m)
                             : diagramscene(room, room[2], d, 300, 1, &m);
    Buf b(a, 1<<12);
    printscene(&b, &r);
    return finish(&b);
}

// So too with only so many bytes for one of these: the scene, or empty if it
// is whole or has a reason.
static Str plotwithin(Arena *a, Arena all, i32 which, iz size, Str src, Str whole)
{
    Arena room[3] = {};
    for (i32 i = 0; i < 3; i++) {
        room[i] = i==which ? carve(a, size) : carve(&all, 1<<22);
    }
    Str r     = plotroomed(a, room, src);
    b32 known = r=="not drawn: too large to draw\n" || r=="not drawn: too much data\n";
    return r==whole ? Str("") : known ? Str{} : r;
}

static Str plotwhole(Arena *a, Arena all, Str src)
{
    Arena room[3] = {carve(&all, 1<<22), carve(&all, 1<<22), carve(&all, 1<<22)};
    return plotroomed(a, room, src);
}

// In too little room it has a reason, whichever allocation it is, and never
// a scene with less in it.
static void plotsmall(Test *t, Str name, Str src)
{
    Arena a     = t->perm;
    Str   whole = plotwhole(&a, t->room, src);
    i32   n[2]  = {};  // without a scene, and with one
    Str   bad   = {};
    for (i32 k = 0; k < 3; k++) {
        for (iz size = 0; size < 1<<21; size += k ? size/16 + 64 : 24 + size/64) {
            Arena one = a;
            Str   got = plotwithin(&one, t->room, k, size, src, whole);
            bad = !got.len || bad.len ? bad : clone(&a, got);
            n[!!got.data]++;
        }
    }
    expect(t, concat(&a, name, " in little room"), bad, "");
    expect(t, concat(&a, name, " in enough"), istr(&a, n[0]>20 && n[1]>20), "1");
}

// So too if a text in it, between these two, takes more room than all that
// comes after it, which then may have enough without it.
static void plotlong(Test *t, Str name, Str head, Str tail)
{
    Arena a = t->perm;
    Buf   b(&a, 1<<16);
    print(&b, head);
    for (i32 i = 0; i < 3000; i++) {
        print(&b, "word ");
    }
    print(&b, tail);
    Str src   = finish(&b);
    Str whole = plotwhole(&a, t->room, src);
    Str bad   = startswith(whole, "not drawn: ") ? whole : Str{};
    for (i32 k = 0; k < 3; k++) {
        iz few  = 0;
        iz much = 1<<22;
        while (much-few > 1<<10) {
            Arena one = a;
            iz    mid = few + (much - few)/2;
            Str   got = plotwithin(&one, t->room, k, mid, src, whole);
            b32   is  = got.data && !got.len;
            much = is ? mid : much;
            few  = is ? few : mid;
        }
        for (iz size = much; size>0 && size>much-100000; size -= 5000) {
            Arena one = a;
            Str   got = plotwithin(&one, t->room, k, size, src, whole);
            bad = !got.len || bad.len ? bad : clone(&a, got);
        }
    }
    expect(t, concat(&a, name, " in little room"), bad, "");
}

static void test_plotlimits(Test *t)
{
    Str large = "not drawn: too large to draw\n";
    static struct { Str name, head, line; i32 n; Str end; b32 large; } const cases[] = {
        {"slices",             "pie\n", "\"a%\" : 1\n", 500, "", 0},
        {"slices, one more",   "pie\n", "\"a%\" : 1\n", 501, "", 1},
        {"one name for all",   "pie\n", "a : 1\n", 500, "", 0},
        {"tasks",              GANTT, "a% :b%, 2026-01-05, 1d\n", 500, "", 0},
        {"tasks, one more",    GANTT, "a% :b%, 2026-01-05, 1d\n", 501, "", 1},
        {"tasks in a row",     GANTT "a :2026-01-05, 1d\n", "a :1d\n", 499, "", 0},
        {"tasks waiting",      GANTT, "a% :after z, 1d\n", 499, "z :2026-01-05, 1d\n", 0},
        {"names after after",  GANTT "a :a, 2026-01-05, 1d\nb :after", " a", 2000, ", 1d\n", 0},
        {"names, one more",    GANTT "a :a, 2026-01-05, 1d\nb :after", " a", 2001, ", 1d\n", 1},
        {"days off",           GANTT "a :2026-01-05, 1d\nexcludes", " 2026-01-01", 1000, "", 0},
        {"days off, one more", GANTT "a :2026-01-05, 1d\nexcludes", " 2026-01-01", 1001, "", 1},
        {"days, one more",     GANTT "a :2026-01-05, 1d\nincludes", " 2026-01-01", 1001, "", 1},
        {"days off to look at", GANTT "a :2026-01-05, 100y\nexcludes", " 2026-01-01", 1000, "", 1},
        {"sections",           GANTT, "section a%\nb :2026-01-05, 1d\n", 500, "", 0},
        {"sections, one more", GANTT, "section a%\n", 501, "", 1},
        {"topics",             MIND " a\n", "  b%\n", 499, "", 0},
        {"topics, one more",   MIND " a\n", "  b%\n", 500, "", 1},
        {"words in a topic",   MIND, "word ", 2000, "", 0},
        {"circles",            MIND " a\n", "  ((b% c))\n", 499, "", 0},
        {"a long circle",      MIND " ((", "\u4e2d((", 8000, "))", 0},
        {"names to be escaped", "pie showData\n", "\"^^\" : 1\n", 380, "", 0},
        {"tasks' names, too",   GANTT, "^:2026-01-05, 1d\n", 500, "", 0},
        {"a format",           "gantt\ndateFormat ", "d ", 12000, "\na :2026-01-05, 1d", 0},
        {"an axis's format",   GANTT "a :2026-01-05, 1d\naxisFormat ", "Y ", 12000, "", 0},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = t->perm;
        Str   r = plotmany(&a, t->room, cases[i].head, cases[i].line, cases[i].n, cases[i].end);
        expect(t, concat(&a, "plots' limit: ", cases[i].name), r, cases[i].large ? large : Str(""));
    }

    Arena a = t->perm;
    expect(t, "plots' limit: a topic too high", plotmany(&a, t->room, MIND, "word ", 9000, "", 100), large);

    // Tasks of every kind there is, in a section and in none: as many layers
    // as there can be
    static Str const tags[] = {"done, ", "crit, ", "active, ", "milestone, ", "vert, "};
    Buf   b(&a, 1<<12);
    print(&b, GANTT "excludes weekends\n");
    for (i32 i = 0; i < 64; i++) {
        print(&b, i==32 ? Str("section one\n") : Str(""));
        print(&b, "a :");
        for (i32 k = 0; k < countof(tags); k++) {
            print(&b, i>>k&1 ? tags[k] : Str(""));
        }
        print(&b, "2026-01-05, 9d\n");
    }
    Str scene = dgscenestr(&a, finish(&b), 400);
    expect(t, "plots' limit: kinds of tasks", takehead(scene, 9), "chart 400");

    plotsmall(t, "mindmap", "---\ntitle: x y z\n---\n" MIND "  root((A round topic of words))\n    a[one<br>two]\n"
                            "      b\n      c{{hex}}\n    )d(\n      ((another round one))\n");
    plotsmall(t, "pie", "pie showData title Pets\naccDescr: words\n\"Dogs\" : 386\n\"Dogs\" : 85.9\n\"Rats\" : 15");
    plotsmall(t, "Gantt chart", GANTT "title A plan\naxisFormat %m/%d\nexcludes weekends 2026-01-07\nsection One\n"
                                "A :done, a, 2026-01-05, 3d\nB :crit, after a, 5d\nsection Two\n"
                                "C :milestone, after b, 0d\nD :vert, 2026-01-09, 0d\nA :active, 2026-01-05, until b");
    plotlong(t, "mindmap, a long topic", MIND " a\n  b(", ")\n  c");
    plotlong(t, "pie, a long name", "pie\n\"", "\" : 1\n\"b\" : 2");
    plotlong(t, "pie, a long name with a quote", "pie\n\"a\\\"", "\" : 1\n\"b\" : 2");
    plotlong(t, "Gantt chart, a long name", GANTT, " :2026-01-05, 1d\nb :1d");
}
