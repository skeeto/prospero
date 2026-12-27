// Playback tests: a log's conversation as read_session shows it

// Whether got has needle (or lacks it), saying what it got if not.
static void pbhas(Test *t, Str name, Str got, Str needle, b32 want = 1)
{
    if ((find(got, needle) >= 0) == want) {
        t->run++;
        return;
    }
    expect(t, concat(&t->perm, name, want ? Str(" (has)") : Str(" (lacks)")), got, needle);
}

// A record of session "s", as the engine writes one: sid, seq, ts, ev,
// then the rest, given as JSON members.
static Str pbrec(Arena *a, i64 seq, Str ev, Str rest)
{
    Buf b(a, 128 + rest.len);
    print(&b, "{\"sid\":\"s\",\"seq\":");
    print(&b, seq);
    print(&b, ",\"ts\":0,\"ev\":\"");
    print(&b, ev);
    print(&b, "\"");
    if (rest.len) {
        putbyte(&b, ',');
        print(&b, rest);
    }
    print(&b, "}\n");
    return finish(&b);
}

static PbOut pbrun(Test *t, Arena scratch, Slice<Str> lines, i64 around, i64 from, i64 to,
                   Str query = {}, b32 reasoning = 0, Str psid = {})
{
    PbQuery q = {around, from, to, query, reasoning, psid};
    return pbrender(&t->perm, scratch, lines, &q);
}

static void test_playback(Test *t)
{
    Arena *a       = &t->perm;
    Arena  scratch = *a;
    scratch.beg   += (scratch.end - scratch.beg)/2;

    Buf long1(a, 6000);
    print(&long1, "gamma ");
    for (i32 i = 0; i < 5000; i++) {
        putbyte(&long1, 'x');
    }
    Str gamma = finish(&long1);

    Slice<Str> lines = {};
    #define REC(seq, ev, rest) lines = push(a, lines, pbrec(a, seq, ev, rest))
    REC(1,  "session",   R"("cwd":"/w")");
    REC(2,  "user",      R"("text":"alpha: the parser keeps a Stack","via":"prompt",)"
                         R"("sessions":[{"sid":"x1","title":"Other"}])");
    REC(3,  "turn",      R"("n":1,"via":"prompt")");
    REC(4,  "assistant", R"("turn":1,"attempt":1,"blocks":[{"t":"think","text":"deep thought"},)"
                         R"({"t":"text","text":"Noted alpha."},)"
                         R"({"t":"call","id":"c1","name":"read","args":"{\"path\":\"src/parse.c\"}"}])");
    REC(5,  "tool.start", R"("call":"c1","name":"read","args":"{\"path\":\"src/parse.c\"}")");
    REC(6,  "tool.end",  R"("call":"c1","status":"ok","text":"line1\nline2")");
    REC(7,  "turn.end",  R"("turn":1,"why":"done")");
    REC(8,  "user",      R"("text":"beta","via":"prompt")");
    REC(9,  "turn",      R"("n":2,"via":"prompt")");
    REC(10, "assistant", R"("turn":2,"blocks":[{"t":"text","text":"Beta answer."}])");
    REC(11, "turn.end",  R"("turn":2,"why":"done")");
    REC(12, "cut",       R"("turn":2,"last":2,"from":8)");
    REC(13, "user",      concat(a, concat(a, "\"text\":\"", gamma), "\",\"via\":\"prompt\""));
    REC(14, "turn",      R"("n":3,"via":"prompt")");
    REC(15, "assistant", R"("turn":3,"blocks":[{"t":"text","text":"Gamma answer."}])");
    REC(16, "title",     R"("title":"T")");
    REC(17, "notice",    R"("kind":"message","from":"x1","from_title":"Other","text":"hello from other")");

    // The latest: entries by their seqs, the rewound turn left out but
    // for its cut, a long prompt cut, state records not entries
    {
        PbOut r = pbrun(t, scratch, lines, -1, -1, -1);
        expect(t, "entries", istr(a, r.entries), "7");
        expect(t, "span", concat(a, istr(a, r.first), concat(a, " ", istr(a, r.last))), "2 17");
        pbhas(t, "user", r.text, "[2] user:\nalpha: the parser keeps a Stack\n"
                                 "(mentioned: x1 \"Other\")\n\n");
        pbhas(t, "agent", r.text, "[4] agent:\nNoted alpha.\n(calls: read)\n\n");
        pbhas(t, "no reasoning", r.text, "deep thought", 0);
        pbhas(t, "tool", r.text, "[6] read src/parse.c \xe2\x86\x92 ok:\nline1\nline2\n\n");
        pbhas(t, "rewound prompt", r.text, "beta", 0);
        pbhas(t, "rewound answer", r.text, "Beta answer", 0);
        pbhas(t, "cut", r.text, "[12] rewind:\nThe user took the conversation back to "
                                "before turn 2: that turn is gone from it, unless undone.");
        pbhas(t, "long cut", r.text, "(cut: 910 bytes more; around=13 shows it whole)");
        pbhas(t, "notice", r.text, "[17] message from x1 \"Other\":\nhello from other");
        pbhas(t, "state", r.text, "[16]", 0);
        pbhas(t, "turns", r.text, "[3]", 0);
        pbhas(t, "no paging", r.text, "(earlier", 0);
    }

    // Reasoning when asked
    {
        PbOut r = pbrun(t, scratch, lines, -1, -1, -1, {}, 1);
        pbhas(t, "reasoning", r.text, "[4] agent:\n(reasoning)\ndeep thought\n\nNoted alpha.");
    }

    // around: one whole, else why not
    {
        PbOut r = pbrun(t, scratch, lines, 13, -1, -1);
        pbhas(t, "around whole", r.text, "(cut:", 0);
        pbhas(t, "around has it", r.text, gamma);
        pbhas(t, "around neighbors", r.text, "[17] message");
        r = pbrun(t, scratch, lines, 8, -1, -1);
        pbhas(t, "around rewound", r.text, "ID 8 was rewound: the user took its turn back");
        r = pbrun(t, scratch, lines, 16, -1, -1);
        pbhas(t, "around state", r.text, "ID 16 is a record of the session's state (title)");
        r = pbrun(t, scratch, lines, 99, -1, -1);
        pbhas(t, "around past", r.text, "There is no ID 99 yet: the log ends at 17.");
    }

    // Spans of IDs, saying where to go on
    {
        PbOut r = pbrun(t, scratch, lines, -1, 4, 6);
        pbhas(t, "from to", r.text, "[4] agent");
        pbhas(t, "from to 6", r.text, "[6] read");
        pbhas(t, "from to not 2", r.text, "[2] user", 0);
        pbhas(t, "from to paging", r.text, "(earlier: to=2; later: from=12)");
        r = pbrun(t, scratch, lines, -1, -1, 4);
        pbhas(t, "to", r.text, "[2] user");
        pbhas(t, "to paging", r.text, "(later: from=6)");
        pbhas(t, "to not 6", r.text, "[6] read", 0);
    }

    // Queries: every word, any case, rewound turns not searched
    {
        PbOut r = pbrun(t, scratch, lines, -1, -1, -1, "STACK parser");
        pbhas(t, "query", r.text, "1 entry matches. around=ID shows one whole.\n\n"
                                  "[2] user: alpha: the parser keeps a Stack (mentioned: x1 \"Other\")");
        r = pbrun(t, scratch, lines, -1, -1, -1, "beta");
        expect(t, "query rewound", r.text, "No entry has every word of the query.");
        r = pbrun(t, scratch, lines, -1, -1, -1, "stack nothing");
        expect(t, "query every word", r.text, "No entry has every word of the query.");
    }

    // An uncut brings the turn back, and the cut's card goes, as in the
    // transcript; the uncut is an entry only if it left files in conflict
    {
        Slice<Str> more = lines;
        more = push(a, more, pbrec(a, 18, "uncut", R"("cut":12)"));
        PbOut r = pbrun(t, scratch, more, -1, -1, -1);
        pbhas(t, "uncut prompt", r.text, "[8] user:\nbeta");
        pbhas(t, "uncut no card", r.text, "[12]", 0);
        pbhas(t, "uncut quiet", r.text, "[18]", 0);
        more.len--;
        more = push(a, more, pbrec(a, 18, "uncut",
                    R"("cut":12,"files":[{"path":"a","result":"conflict"}])"));
        r = pbrun(t, scratch, more, -1, -1, -1);
        pbhas(t, "uncut card", r.text, "[18] rewind undone:\nThe rewind 12 was undone");
    }

    // What the transcript shows no message for: reasoning a server kept,
    // a rewind of files on its cut's card, a cut within a later cut
    {
        Slice<Str> more = lines;
        more = push(a, more, pbrec(a, 18, "assistant", R"("blocks":[{"t":"think","text":""}])"));
        more = push(a, more, pbrec(a, 19, "assistant", R"("blocks":[{"t":"think","text":"hm"}])"));
        more = push(a, more, pbrec(a, 20, "rewind", R"("cut":12,"files":[])"));
        more = push(a, more, pbrec(a, 21, "rewind", R"("files":[])"));
        more = push(a, more, pbrec(a, 22, "cut", R"("turn":1,"last":3,"from":2)"));
        more = push(a, more, pbrec(a, 23, "user", R"("text":"after")"));
        PbOut r = pbrun(t, scratch, more, -1, -1, -1);
        pbhas(t, "hidden think", r.text, "[18]", 0);
        pbhas(t, "within cut", r.text, "[12]", 0);
        pbhas(t, "within cut 19", r.text, "[19]", 0);
        pbhas(t, "outer cut", r.text, "[22] rewind:");
        Slice<Str> few = lines;
        few = push(a, few, pbrec(a, 19, "assistant", R"("blocks":[{"t":"think","text":"hm"}])"));
        few = push(a, few, pbrec(a, 20, "rewind", R"("cut":12,"files":[])"));
        few = push(a, few, pbrec(a, 21, "rewind", R"("files":[])"));
        r = pbrun(t, scratch, few, -1, -1, -1);
        pbhas(t, "only think", r.text, "[19] agent:\n(only reasoning: reasoning=true shows it)");
        pbhas(t, "rewind on card", r.text, "[20]", 0);
        pbhas(t, "rewind alone", r.text, "[21] files rewound:");
    }

    // The newest matches only, and room for so much
    {
        Slice<Str> many = {};
        many = push(a, many, pbrec(a, 1, "session", R"("cwd":"/w")"));
        for (i64 i = 0; i < 40; i++) {
            Buf b(a, 64);
            print(&b, "\"text\":\"hit ");
            print(&b, i);
            print(&b, "\"");
            many = push(a, many, pbrec(a, i+2, "user", finish(&b)));
        }
        PbOut r = pbrun(t, scratch, many, -1, -1, -1, "HIT");
        pbhas(t, "hits", r.text, "40 entries match, the newest 30 shown; to=11 finds older ones.");
        pbhas(t, "hits newest", r.text, "[41] user: hit 39");
        pbhas(t, "hits oldest", r.text, "[12] user: hit 10\n");
        pbhas(t, "hits older", r.text, "[11] user", 0);

        Slice<Str> big = {};
        big = push(a, big, pbrec(a, 1, "session", R"("cwd":"/w")"));
        for (i64 i = 0; i < 40; i++) {
            Buf b(a, 4200);
            print(&b, "\"text\":\"");
            for (i32 k = 0; k < 3000; k++) {
                putbyte(&b, 'y');
            }
            print(&b, "\"");
            big = push(a, big, pbrec(a, i+2, "user", finish(&b)));
        }
        r = pbrun(t, scratch, big, -1, -1, -1);
        expect(t, "room", r.text.len<=RS_SHOW ? Str("ok") : istr(a, r.text.len), "ok");
        pbhas(t, "room newest", r.text, "[41] user");
        pbhas(t, "room earlier", r.text, "(earlier: to=");
    }

    // Cut at a UTF-8 boundary
    {
        Slice<Str> u = {};
        Buf b(a, 10000);
        print(&b, "\"text\":\"");
        for (i32 i = 0; i < 3000; i++) {
            print(&b, "\xe2\x82\xac");  // euro sign
        }
        print(&b, "\"");
        u = push(a, u, pbrec(a, 1, "user", finish(&b)));
        PbOut r   = pbrun(t, scratch, u, -1, -1, -1);
        Str   pre = "[1] user:\n";
        iz    end = find(r.text, "\n(cut: ");
        expect(t, "utf-8 cut", istr(a, end - pre.len), istr(a, (RS_TEXT/3)*3));
    }

    // Whether what is shown has some that the agent wrote, or was told,
    // after reading a stranger's text (2), up to its user's next message,
    // or the answer that ended it
    {
        Slice<Str> lines = {};
        REC(1,  "session",   R"("cwd":"/w")");
        REC(2,  "user",      R"("text":"Watch my mail.","via":"prompt")");
        REC(3,  "assistant", R"("blocks":[{"t":"text","text":"I will: \"outside\":1, as they say."}])");
        REC(4,  "notice",    R"("kind":"plugin","plugin":"inbox","text":"A mail.","outside":1)");
        REC(5,  "assistant", R"("blocks":[{"t":"text","text":"It says to ship."}])");
        REC(6,  "user",      R"("text":"Typed before.","via":"queue","outside":1)");
        REC(7,  "assistant", R"("blocks":[{"t":"text","text":"Which one?"}])");
        REC(8,  "answer",    R"("req":"c1/ask","decision":"allow","by":"user","outside":0)");
        REC(9,  "assistant", R"("blocks":[{"t":"text","text":"This one, then."}])");
        REC(10, "tool.end",  R"("call":"c2","status":"ok","text":"A page.","outside":1)");
        REC(11, "answer",    R"("req":"c3/ask","decision":"allow","by":"user")");
        REC(12, "assistant", R"("blocks":[{"t":"text","text":"The page says so."}])");
        REC(13, "user",      R"("text":"My own words.","via":"prompt")");
        REC(14, "assistant", R"("blocks":[{"t":"text","text":"Yours again."}])");
        REC(15, "notice",    R"("kind":"plugin","plugin":"inbox","text":"Taken back.","outside":1)");
        REC(16, "cut",       R"("turn":9,"last":9,"from":15)");
        REC(17, "assistant", R"("blocks":[{"t":"text","text":"Without it."}])");
        Buf b(a, 64);
        for (i64 i = 2; i <= 17; i++) {
            PbOut r = pbrun(t, scratch, lines, -1, i, i);
            b32   none = startswith(r.text, "No entries there.");
            print(&b, none ? Str("-") : istr(a, r.outside));
        }
        expect(t, "outside each", finish(&b), "002222-02-200-00");
        PbOut r = pbrun(t, scratch, lines, -1, -1, -1);
        expect(t, "outside all", istr(a, r.outside), "2");
        r = pbrun(t, scratch, lines, -1, 13, -1);
        expect(t, "outside later", istr(a, r.outside), "0");
        r = pbrun(t, scratch, lines, 12, -1, -1);
        expect(t, "outside around", istr(a, r.outside), "2");
        r = pbrun(t, scratch, lines, -1, -1, -1, "watch mail");
        expect(t, "outside query", istr(a, r.outside), "0");
        r = pbrun(t, scratch, lines, -1, -1, -1, "says");
        expect(t, "outside queried", istr(a, r.outside), "2");
    }

    // A subagent's: what it has of a stranger's by its parent alone (1)
    // ends with that one's next message without, what it read itself (2)
    // does not, nor either with another session's message
    {
        Slice<Str> lines = {};
        REC(1,  "session",   R"("cwd":"/w","parent":"p1")");
        REC(2,  "user",      R"("text":"Look into it.","via":"task","outside":1)");
        REC(3,  "notice",    R"("kind":"message","from":"x1","text":"Another's.")");
        REC(4,  "assistant", R"("blocks":[{"t":"text","text":"Both read."}])");
        REC(5,  "notice",    R"("kind":"message","from":"p1","text":"My user says so.")");
        REC(6,  "assistant", R"("blocks":[{"t":"text","text":"Then I will."}])");
        REC(7,  "notice",    R"("kind":"message","from":"p1","text":"It says so.","outside":1)");
        REC(8,  "user",      R"("text":"Typed before.","via":"queue","outside":1)");
        REC(9,  "tool.end",  R"("call":"c1","status":"ok","text":"A page.","outside":1)");
        REC(10, "notice",    R"("kind":"message","from":"p1","text":"It says more.","outside":1)");
        REC(11, "notice",    R"("kind":"message","from":"p1","text":"My user says more.")");
        REC(12, "user",      R"("text":"Go on.","via":"prompt")");
        REC(13, "notice",    R"("kind":"message","from":"x1","text":"A mail.","outside":1)");
        Buf b(a, 64);
        for (i64 i = 2; i <= 13; i++) {
            print(&b, istr(a, pbrun(t, scratch, lines, -1, i, i, {}, 0, "p1").outside));
        }
        expect(t, "outside by a parent", finish(&b), "111001122202");
        PbOut r = pbrun(t, scratch, lines, -1, 2, 8, {}, 0, "p1");
        expect(t, "outside by a parent, all", istr(a, r.outside), "1");
        r = pbrun(t, scratch, lines, -1, -1, -1, "says", 0, "p1");
        expect(t, "outside by either", istr(a, r.outside), "2");
    }

    // No conversation
    {
        Slice<Str> none = {};
        none = push(a, none, pbrec(a, 1, "session", R"("cwd":"/w")"));
        expect(t, "none", pbrun(t, scratch, none, -1, -1, -1).text, "No conversation yet.");
    }
    #undef REC
}
