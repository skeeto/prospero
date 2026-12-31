// Events tests: name tables, record encoding, and session logs over the
// in-memory file system (torn tails, crash recovery, seq, replay)

// Append a durable record with one payload field given as raw JSON.
static Str addrec(EventLog *log, Arena *a, i32 ev, Str key, Str raw)
{
    Buf   b(a, 256);
    EvOut w = logbegin(log, &b, ev);
    if (key.data) {
        putkey(&w.json, key);
        putraw(&w.json, raw);
    }
    return logappend(log, &w);
}

// Whole file contents, or "(missing)".
static Str vcontents(Os *os, Arena *a, Str path)
{
    Read r = os_read(os, a, path, 1<<20);
    return r.err==READ_OK ? r.data : Str("(missing)");
}

static Str joinlines(Arena *a, Slice<Str> lines)
{
    Buf b(a, 256);
    for (iz i = 0; i < lines.len; i++) {
        print(&b, lines[i]);
    }
    return finish(&b);
}

// Summarize an opened log for comparison.
static Str logshow(Arena *a, EventLog *log)
{
    Buf b(a, 64);
    print(&b, "ok=");
    print(&b, (i64)log->ok);
    print(&b, " seq=");
    print(&b, log->seq);
    print(&b, " turn=");
    print(&b, log->turn);
    print(&b, " torn=");
    print(&b, (i64)log->torn);
    print(&b, " bad=");
    print(&b, (i64)log->bad);
    print(&b, " synth=");
    print(&b, (i64)log->synth);
    return finish(&b);
}

// The seqs of a log's lines, then its sids where they are not "B".
static Str logseqs(Arena *a, Str log)
{
    Buf b(a, 256);
    for (Str rest = log; rest.len;) {
        Cut   c   = cut(rest, '\n');
        EvRec rec = evparse(a, c.head);
        rest = c.tail;
        print(&b, b.len ? Str(" ") : Str(""));
        print(&b, rec.seq);
        if (!(rec.sid == "B")) {
            print(&b, concat(a, "!", rec.sid));
        }
    }
    return finish(&b);
}

// A fork's copy of a log (logcopy): where the cut falls, the session
// record and the sids, the session directory in each of its spellings,
// and the files the copy names.
static void testlogcopy(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str src[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/w\","
        "\"scratch\":\"/t/prospero-1/A\"}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"prefix\",\"system\":\"s\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":7,\"ev\":\"user\",\"text\":\"one\"}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"turn\",\"n\":1}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":8,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":"
        "\"see /s/sessions/A/out/c1.log, C:\\\\S\\\\sessions\\\\A\\\\out\\\\c2.log, "
        "C:/S/sessions/A/snap/3. Not /s/sessions/AB/x\",\"spill\":\"out/c1.log\"}\n",
        "{\"ts\":9,\"sid\":\"A\",\"seq\":6,\"ev\":\"title\",\"text\":\"First\",\"by\":\"auto\"}\n",
        "{\"sid\":\"A\",\"seq\":7,\"ts\":9,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
        "{\"sid\":\"A\",\"seq\":8,\"ts\":9,\"ev\":\"job.end\",\"job\":1}\n",
        "{\"sid\":\"A\",\"seq\":9,\"ts\":9,\"ev\":\"turn\",\"n\":2,\"via\":\"job\"}\n",
        "{\"sid\":\"A\",\"seq\":10,\"ts\":9,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"done\"}\n",
        "{\"sid\":\"A\",\"seq\":11,\"ts\":9,\"ev\":\"model\",\"model\":\"m2\"}\n",
        "{\"sid\":\"A\",\"seq\":12,\"ts\":9,\"ev\":\"user\",\"text\":\"two\"}\n",
        "{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"turn\",\"n\":3}\n",
    };
    Slice<Str> lines = {src, countof(src), countof(src)};
    Str        po[]  = {"/s/sessions/A"};
    Str        pn[]  = {"/s/sessions/B"};
    Str        wo[]  = {"C:\\S\\sessions\\A"};
    Str        wn[]  = {"C:\\S\\sessions\\B"};
    Slice<Str> posix = {po, 1, 1};
    Slice<Str> posixnew = {pn, 1, 1};
    Slice<Str> win   = {wo, 1, 1};
    Slice<Str> winnew = {wn, 1, 1};

    struct {
        i64 turn;
        Str want;  // seqs, the next prompt, the model, open, the turn
    } cuts[] = {
        { 1, "1 2 3 4 5 6 7 8 9 next= model= open=0 turn=1"},
        { 2, "1 2 3 4 5 6 7 8 9 10 11 12 next=two model=m2 open=0 turn=2"},
        { 0, "1 2 3 next=one model= open=0 turn=0"},
        {-1, "1 2 3 4 5 6 7 8 9 10 11 12 13 14 next= model=m2 open=1 turn=3"},
    };
    for (iz i = 0; i < countof(cuts); i++) {
        LogCopy c = logcopy(&a, scratch, lines, "A", "B", posix, posixnew,
                            cuts[i].turn, 100, 0);
        Buf     b(&a, 256);
        print(&b, logseqs(&a, c.log));
        print(&b, " next=");
        print(&b, c.next);
        print(&b, " model=");
        print(&b, c.model);
        print(&b, " open=");
        print(&b, (i64)c.open);
        print(&b, " turn=");
        print(&b, c.turn);
        expect(t, concat(&a, "logcopy cut ", istr(&a, cuts[i].turn)), finish(&b),
               cuts[i].want);
    }

    LogCopy c = logcopy(&a, scratch, lines, "A", "B", posix, posixnew, 1, 100, 0);
    Str     want =
        "{\"sid\":\"B\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"forked_from\":\"A\","
        "\"fork_turn\":1,\"proto\":0,\"cwd\":\"/w\",\"scratch\":\"/t/prospero-1/A\"}\n"
        "{\"sid\":\"B\",\"seq\":2,\"ts\":6,\"ev\":\"prefix\",\"system\":\"s\"}\n"
        "{\"sid\":\"B\",\"seq\":3,\"ts\":7,\"ev\":\"user\",\"text\":\"one\"}\n"
        "{\"sid\":\"B\",\"seq\":4,\"ts\":7,\"ev\":\"turn\",\"n\":1}\n"
        "{\"sid\":\"B\",\"seq\":5,\"ts\":8,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":"
        "\"see /s/sessions/B/out/c1.log, C:\\\\S\\\\sessions\\\\A\\\\out\\\\c2.log, "
        "C:/S/sessions/A/snap/3. Not /s/sessions/AB/x\",\"spill\":\"out/c1.log\"}\n"
        "{\"sid\":\"B\",\"ts\":9,\"seq\":6,\"ev\":\"title\",\"text\":\"First\",\"by\":\"auto\"}\n"
        "{\"sid\":\"B\",\"seq\":7,\"ts\":9,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n"
        "{\"sid\":\"B\",\"seq\":8,\"ts\":9,\"ev\":\"job.end\",\"job\":1}\n"
        "{\"sid\":\"B\",\"seq\":9,\"ts\":100,\"ev\":\"title\",\"text\":\"First (fork)\","
        "\"by\":\"auto\",\"copy_of\":\"A\"}\n";
    expect(t, "logcopy", c.log, want);
    expect(t, "logcopy title", c.title, "First (fork)");
    expect(t, "logcopy files", joinlines(&a, c.files), "out/c1.logout/c2.logsnap/3.snap/3");

    // Windows: backslashes doubled in JSON, or either separator
    c = logcopy(&a, scratch, lines, "A", "B", win, winnew, 1, 100, 1);
    Str rest = cuthead(c.log, find(c.log, "{\"sid\":\"B\",\"seq\":5,"));
    Str text = jsonstr(jsonget(evparse(&a, cut(rest, '\n').head).root, "text"));
    expect(t, "logcopy windows", text,
           "see /s/sessions/A/out/c1.log, C:\\S\\sessions\\B\\out\\c2.log, "
           "C:/S/sessions/B/snap/3. Not /s/sessions/AB/x");

    // Bypass mode stays behind, as plan mode does not: a mode record
    // back to Build, in the new directory, before the title
    {
        Str modes[] = {
            src[0],
            "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"mode\",\"mode\":\"plan\","
            "\"by\":\"new\",\"path\":\"/s/sessions/A/plan.md\"}\n",
            "{\"sid\":\"A\",\"seq\":3,\"ts\":7,\"ev\":\"mode\",\"mode\":\"bypass\","
            "\"by\":\"user\",\"path\":\"/s/sessions/A/plan.md\"}\n",
        };
        Slice<Str> ml = {modes, countof(modes), countof(modes)};
        c = logcopy(&a, scratch, ml, "A", "B", posix, posixnew, -1, 100, 0);
        rest = cuthead(c.log, find(c.log, "{\"sid\":\"B\",\"seq\":4,"));
        expect(t, "logcopy bypass", rest,
               "{\"sid\":\"B\",\"seq\":4,\"ts\":100,\"ev\":\"mode\",\"mode\":\"default\","
               "\"by\":\"fork\",\"path\":\"/s/sessions/B/plan.md\"}\n"
               "{\"sid\":\"B\",\"seq\":5,\"ts\":100,\"ev\":\"title\",\"text\":\"Untitled (fork)\","
               "\"by\":\"auto\",\"copy_of\":\"A\"}\n");
        ml.len = 2;
        c = logcopy(&a, scratch, ml, "A", "B", posix, posixnew, -1, 100, 0);
        expect(t, "logcopy plan", logseqs(&a, c.log), "1 2 3");
        ml.len = 3;
        c = logcopy(&a, scratch, ml, "A", "B", posix, posixnew, -1, 100, 0, 1);
        expect(t, "logcopy bypass imported", logseqs(&a, c.log), "1 2 3 4");
    }

    // What holds its shell's network, as last seen past the cut, by a
    // record of a shell or by a shell.net, comes along
    {
        Str nets[] = {
            src[0],
            "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"shell\",\"name\":\"safe\","
            "\"path\":\"/bin/bash\",\"kind\":\"bash\",\"by\":\"user\","
            "\"nets\":[{\"shell\":\"safe\",\"was\":\"localhost\"}]}\n",
            "{\"sid\":\"A\",\"seq\":3,\"ts\":7,\"ev\":\"turn\",\"n\":1}\n",
            "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
            "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"turn\",\"n\":2}\n",
            "{\"sid\":\"A\",\"seq\":6,\"ts\":7,\"ev\":\"shell.net\","
            "\"nets\":[{\"shell\":\"safe\",\"was\":\"full\"},{\"shell\":\"bash\",\"was\":\"full\"}]}\n",
            "{\"sid\":\"A\",\"seq\":7,\"ts\":7,\"ev\":\"shell.net\","
            "\"nets\":[{\"shell\":\"safe\",\"was\":\"none\"}]}\n",
            "{\"sid\":\"A\",\"seq\":8,\"ts\":7,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"done\"}\n",
            "{\"sid\":\"A\",\"seq\":9,\"ts\":7,\"ev\":\"shell\",\"name\":\"other\","
            "\"path\":\"/bin/zsh\",\"kind\":\"zsh\",\"by\":\"user\","
            "\"nets\":[{\"shell\":\"other\",\"was\":\"external\"}]}\n",
        };
        Slice<Str> nl = {nets, countof(nets), countof(nets)};
        c    = logcopy(&a, scratch, nl, "A", "B", posix, posixnew, 1, 100, 0);
        rest = cuthead(c.log, find(c.log, "{\"sid\":\"B\",\"seq\":5,"));
        expect(t, "logcopy nets", cut(rest, '\n').head,
               "{\"sid\":\"B\",\"seq\":5,\"ts\":100,\"ev\":\"shell.net\","
               "\"nets\":[{\"shell\":\"safe\",\"was\":\"none\"},{\"shell\":\"bash\",\"was\":\"full\"},"
               "{\"shell\":\"other\",\"was\":\"external\"}]}");
        c = logcopy(&a, scratch, nl, "A", "B", posix, posixnew, -1, 100, 0);
        expect(t, "logcopy nets, whole", logseqs(&a, c.log), "1 2 3 4 5 6 7 8 9 10");
        nl.len = 4;
        c = logcopy(&a, scratch, nl, "A", "B", posix, posixnew, 1, 100, 0);
        expect(t, "logcopy nets, none since", logseqs(&a, c.log), "1 2 3 4 5");
    }

    // So does what was picked in the Permissions pane since, over what was
    // at the cut, but for what a shell or the user then let go
    {
        Str const at   = "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"sandbox\",\"picked\":";
        Str const then = "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"sandbox\",\"picked\":";
        Str const last = "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"shell\",\"name\":\"x\",\"picked\":";
        struct { Str name, at, then, last, want; } picks[] = {
            {"limited since", "{}", "{\"network\":\"none\"}", "{\"network\":\"none\"}",
             "{\"sandbox\":\"\",\"network\":\"none\"}"},
            {"let go since", "{\"network\":\"none\"}", "{\"sandbox\":\"off\"}", "{}", ""},
            {"one of two", "{\"network\":\"none\"}", "{}", "{\"sandbox\":\"on\"}",
             "{\"sandbox\":\"on\",\"network\":\"none\"}"},
            {"the last", "{}", "{\"network\":\"none\"}", "{\"network\":\"localhost\"}",
             "{\"sandbox\":\"\",\"network\":\"localhost\"}"},
            {"the role's at the cut", "{\"network\":\"none\",\"role\":\"network\"}",
             "{\"sandbox\":\"on\",\"network\":\"none\",\"role\":\"network\"}",
             "{\"sandbox\":\"on\"}",
             "{\"sandbox\":\"on\",\"network\":\"none\",\"role\":\"network\"}"},
            {"no longer the role's", "{\"network\":\"none\",\"role\":\"network\"}", "{}",
             "{\"network\":\"localhost\"}", "{\"sandbox\":\"\",\"network\":\"localhost\"}"},
            {"one of the role's", "{}",
             "{\"sandbox\":\"on\",\"network\":\"none\",\"role\":\"sandbox network\"}",
             "{\"sandbox\":\"on\",\"network\":\"external\",\"role\":\"sandbox\"}",
             "{\"sandbox\":\"on\",\"network\":\"external\",\"role\":\"sandbox\"}"},
            {"both the role's", "{}", "{}",
             "{\"sandbox\":\"on\",\"network\":\"none\",\"role\":\"sandbox network\"}",
             "{\"sandbox\":\"on\",\"network\":\"none\",\"role\":\"sandbox network\"}"},
        };
        for (i32 i = 0; i < countof(picks); i++) {
            Str lines[] = {
                src[0],
                concat(&a, concat(&a, at, picks[i].at), "}\n"),
                "{\"sid\":\"A\",\"seq\":3,\"ts\":7,\"ev\":\"note\"}\n",
                concat(&a, concat(&a, then, picks[i].then), "}\n"),
                concat(&a, concat(&a, last, picks[i].last), "}\n"),
            };
            expect(t, concat(&a, "copypicks ", picks[i].name),
                   copypicks(&a, {lines, countof(lines), countof(lines)}, 3), picks[i].want);
        }
    }

    // Refused: a subagent's log, a turn not ended, a turn not there
    Str kid[] = {"{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"parent\":\"P\"}\n"};
    c = logcopy(&a, scratch, {kid, 1, 1}, "A", "B", posix, posixnew, -1, 100, 0);
    expect(t, "logcopy subagent", c.err, "a subagent cannot be forked, only the "
           "session it worked for");
    c = logcopy(&a, scratch, lines, "A", "B", posix, posixnew, 3, 100, 0);
    expect(t, "logcopy open turn", c.err, "turn 3 has not ended");
    c = logcopy(&a, scratch, lines, "A", "B", posix, posixnew, 4, 100, 0);
    expect(t, "logcopy no turn", c.err, "no turn 4 in this session");
    c = logcopy(&a, scratch, {src+1, 1, 1}, "A", "B", posix, posixnew, -1, 100, 0);
    expect(t, "logcopy no session", istr(&a, c.err.len>0 && !c.log.data), "1");
}

// A side chat in a worktree (CopyWt): its own cwd and worktree in its
// session record, the paths of snapshots, grants and instruction files
// below the original's checkout remapped to the worktree (on Windows in
// either separator and case), others left, its notice, and no title.
static void testlogwt(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str src[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/r/sub\","
        "\"worktree\":{\"name\":\"old\"}}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":5,\"ev\":\"instructions\",\"why\":\"start\",\"files\":["
        "{\"path\":\"/r/AGENTS.md\",\"bytes\":3,\"mtime\":9},"
        "{\"path\":\"/home/u/AGENTS.md\",\"bytes\":4,\"mtime\":8}],\"text\":\"x\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"title\",\"text\":\"Work\",\"by\":\"auto\"}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":6,\"ev\":\"snap\",\"call\":\"c\",\"path\":\"/r/sub/a.c\"}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":6,\"ev\":\"grant\",\"path\":\"/r\",\"access\":\"write\"}\n",
        "{\"sid\":\"A\",\"seq\":6,\"ts\":6,\"ev\":\"grant\",\"path\":\"/rx/a\",\"access\":\"read\"}\n",
        "{\"sid\":\"A\",\"seq\":7,\"ts\":6,\"ev\":\"user\",\"text\":\"edit /r/sub/a.c\"}\n",
    };
    Slice<Str> lines = {src, countof(src), countof(src)};
    CopyWt     wt    = {};
    wt.cwd    = "/r/.prospero/worktrees/w/sub";
    wt.record = "{\"name\":\"w\",\"src\":\"/r\"}";
    wt.src    = "/r";
    wt.path   = "/r/.prospero/worktrees/w";
    wt.notice = "Here.";
    LogCopy c = logcopy(&a, scratch, lines, "A", "B", {}, {}, -1, 100, 0, COPY_SIDE, &wt);
    expect(t, "logwt title", istr(&a, c.title.len), "0");
    expect(t, "logwt", c.log,
        "{\"sid\":\"B\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"forked_from\":\"A\","
        "\"fork_turn\":0,\"side_of\":\"A\",\"cwd\":\"/r/.prospero/worktrees/w/sub\","
        "\"worktree\":{\"name\":\"w\",\"src\":\"/r\"},\"proto\":0}\n"
        "{\"sid\":\"B\",\"seq\":2,\"ts\":5,\"ev\":\"instructions\",\"why\":\"start\",\"files\":["
        "{\"path\":\"/r/.prospero/worktrees/w/AGENTS.md\",\"bytes\":3,\"mtime\":9},"
        "{\"path\":\"/home/u/AGENTS.md\",\"bytes\":4,\"mtime\":8}],\"text\":\"x\"}\n"
        "{\"sid\":\"B\",\"seq\":3,\"ts\":6,\"ev\":\"title\",\"text\":\"Work\",\"by\":\"auto\"}\n"
        "{\"sid\":\"B\",\"seq\":4,\"ts\":6,\"ev\":\"snap\",\"call\":\"c\","
        "\"path\":\"/r/.prospero/worktrees/w/sub/a.c\"}\n"
        "{\"sid\":\"B\",\"seq\":5,\"ts\":6,\"ev\":\"grant\",\"path\":\"/r/.prospero/worktrees/w\","
        "\"access\":\"write\"}\n"
        "{\"sid\":\"B\",\"seq\":6,\"ts\":6,\"ev\":\"grant\",\"path\":\"/rx/a\",\"access\":\"read\"}\n"
        "{\"sid\":\"B\",\"seq\":7,\"ts\":6,\"ev\":\"user\",\"text\":\"edit /r/sub/a.c\"}\n"
        "{\"sid\":\"B\",\"seq\":8,\"ts\":100,\"ev\":\"notice\",\"kind\":\"worktree\","
        "\"text\":\"Here.\"}\n"
        "{\"sid\":\"B\",\"seq\":9,\"ts\":100,\"ev\":\"title\",\"text\":\"\",\"by\":\"auto\","
        "\"copy_of\":\"A\",\"side\":1}\n");

    expect(t, "remap win", copyremap(&a, "c:\\R\\Sub\\a.c", "C:/r", "C:/r/.p/w", 1),
           "C:\\r\\.p\\w\\Sub\\a.c");
    expect(t, "remap win slash", copyremap(&a, "C:/R/x", "C:\\r", "C:\\r\\.p\\w", 1),
           "C:/r/.p/w/x");
    expect(t, "remap posix case", copyremap(&a, "/R/x", "/r", "/w", 0), "");
    expect(t, "remap self", copyremap(&a, "/r", "/r", "/w", 0), "/w");
}

// The lines of a log whose seqs are lo through hi.
static Str seqlines(Arena *a, Str log, i64 lo, i64 hi)
{
    Buf b(a, 1024);
    for (Str rest = log; rest.len;) {
        Cut   c   = cut(rest, '\n');
        EvRec rec = evparse(a, c.head);
        rest = c.tail;
        if (rec.seq>=lo && rec.seq<=hi) {
            print(&b, c.head);
            putbyte(&b, '\n');
        }
    }
    return finish(&b);
}

// An import drops the old carry keys of bash (builtin), which was
// removed (shell_cwd, shell_pwd, shell_env), from tool results, and
// leaves a result without them as it was.
static void testlogcarry(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str src[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/r\"}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"user\",\"text\":\"one\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"turn\",\"n\":1}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":\"t\","
        "\"shell_cwd\":\"/r/sub\",\"shell_pwd\":\"/l/sub\",\"shell_env\":\"out/c1.state\"}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c2\",\"text\":\"t\","
        "\"shell_cwd\":\"\",\"shell_pwd\":\"\"}\n",
        "{\"sid\":\"A\",\"seq\":6,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c3\",\"text\":\"t\","
        "\"shell_cwd\":\"/tmp/x\",\"shell_env\":\"out/c3.state\"}\n",
        "{\"sid\":\"A\",\"seq\":7,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c4\",\"text\":\"t\","
        "\"shell_cwd\":\"/rx/y\"}\n",
        "{\"sid\":\"A\",\"seq\":8,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c5\", \"text\": \"plain\"}\n",
        "{\"sid\":\"A\",\"seq\":9,\"ts\":8,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
    };

    // An import
    Buf data(&a, 2048);
    for (iz i = 0; i < countof(src); i++) {
        print(&data, src[i]);
    }
    LogImport r = logimport(&a, scratch, finish(&data), "N", "/here", "mm", "http://e/",
                            {}, {}, 100);
    expect(t, "logcarry import err", r.err, "");
    expect(t, "logcarry import", seqlines(&a, r.log, 4, 8),
        "{\"sid\":\"N\",\"seq\":4,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":\"t\"}\n"
        "{\"sid\":\"N\",\"seq\":5,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c2\",\"text\":\"t\"}\n"
        "{\"sid\":\"N\",\"seq\":6,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c3\",\"text\":\"t\"}\n"
        "{\"sid\":\"N\",\"seq\":7,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c4\",\"text\":\"t\"}\n"
        "{\"sid\":\"N\",\"seq\":8,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c5\", "
        "\"text\": \"plain\"}\n");
}

// A side chat's copy (COPY_SIDE), cut into a turn at work: a result for
// the call running there, an answer and a result for the one asking,
// the job still running ended as forked, without a notice, then the
// turn's end and the notice; and a copy that logopen leaves alone. A
// plain fork ends the job alike.
static void testlogside(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str src[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/w\","
        "\"side_of\":\"Z\"}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"user\",\"text\":\"one\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"turn\",\"n\":1}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"tool.start\",\"call\":\"c0\"}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"job.start\",\"job\":1,\"call\":\"c0\"}\n",
        "{\"sid\":\"A\",\"seq\":6,\"ts\":7,\"ev\":\"tool.end\",\"call\":\"c0\","
        "\"status\":\"background\",\"job\":1}\n",
        "{\"sid\":\"A\",\"seq\":7,\"ts\":8,\"ev\":\"title\",\"text\":\"Work\",\"by\":\"auto\"}\n",
        "{\"sid\":\"A\",\"seq\":8,\"ts\":8,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
        "{\"sid\":\"A\",\"seq\":9,\"ts\":9,\"ev\":\"user\",\"text\":\"two\"}\n",
        "{\"sid\":\"A\",\"seq\":10,\"ts\":9,\"ev\":\"turn\",\"n\":2}\n",
        "{\"sid\":\"A\",\"seq\":11,\"ts\":9,\"ev\":\"assistant\",\"blocks\":["
        "{\"t\":\"call\",\"id\":\"c1\",\"name\":\"task\",\"args\":\"{}\"},"
        "{\"t\":\"call\",\"id\":\"c2\",\"name\":\"write\",\"args\":\"{\\\"path\\\":\\\"x\\\"}\"}]}\n",
        "{\"sid\":\"A\",\"seq\":12,\"ts\":9,\"ev\":\"tool.start\",\"call\":\"c1\"}\n",
        "{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"ask\",\"req\":\"q2\",\"call\":\"c2\"}\n",
    };
    Slice<Str> lines = {src, countof(src), countof(src)};
    LogCopy    c     = logcopy(&a, scratch, lines, "A", "B", {}, {}, -1, 100, 0, COPY_SIDE);
    expect(t, "logside seqs", logseqs(&a, c.log), "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 "
           "17 18 19 20 21");
    expect(t, "logside open", istr(&a, c.open), "0");
    expect(t, "logside title", c.title, "Work (side chat)");
    expect(t, "logside next", istr(&a, c.next.len), "0");
    expect(t, "logside session", cut(c.log, '\n').head,
           "{\"sid\":\"B\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"forked_from\":\"A\","
           "\"fork_turn\":2,\"side_of\":\"A\",\"proto\":0,\"cwd\":\"/w\"}");
    Str rest = cuthead(c.log, find(c.log, "{\"sid\":\"B\",\"seq\":14,"));
    expect(t, "logside closed", rest,
        "{\"sid\":\"B\",\"seq\":14,\"ts\":100,\"ev\":\"tool.end\",\"call\":\"c1\","
        "\"status\":\"cancelled\",\"text\":\"[still running in the main session when "
        "this side chat began]\"}\n"
        "{\"sid\":\"B\",\"seq\":15,\"ts\":100,\"ev\":\"answer\",\"req\":\"q2\","
        "\"decision\":\"deny\",\"by\":\"cancel\",\"note\":\"asked in the main session "
        "when this side chat began\"}\n"
        "{\"sid\":\"B\",\"seq\":16,\"ts\":100,\"ev\":\"tool.start\",\"call\":\"c2\","
        "\"name\":\"write\",\"args\":\"{\\\"path\\\":\\\"x\\\"}\",\"cwd\":\"/w\"}\n"
        "{\"sid\":\"B\",\"seq\":17,\"ts\":100,\"ev\":\"tool.end\",\"call\":\"c2\","
        "\"status\":\"cancelled\",\"text\":\"[not yet run in the main session when "
        "this side chat began]\"}\n"
        "{\"sid\":\"B\",\"seq\":18,\"ts\":100,\"ev\":\"job.end\",\"job\":1,\"call\":\"c0\","
        "\"status\":\"forked\",\"text\":\"still running in the main session when this "
        "side chat began\",\"notice\":0}\n"
        "{\"sid\":\"B\",\"seq\":19,\"ts\":100,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"side\"}\n"
        "{\"sid\":\"B\",\"seq\":20,\"ts\":100,\"ev\":\"notice\",\"kind\":\"side\",\"text\":"
        "\"This is a side chat with the user, forked from the session \\\"Work\\\" (A), "
        "where the main agent may still be working. Do not change files unless the "
        "user asks you to.\"}\n"
        "{\"sid\":\"B\",\"seq\":21,\"ts\":100,\"ev\":\"title\",\"text\":\"Work (side chat)\","
        "\"by\":\"auto\",\"copy_of\":\"A\",\"side\":1}\n");

    // Opened as it is: nothing left to close
    Os *os = newos(&a, 1<<20);
    os_write(os, scratch, "side.jsonl", c.log);
    EventLog log = logopen(os, &a, scratch, "side.jsonl", "B", 1<<20);
    expect(t, "logside opens", logshow(&a, &log), "ok=1 seq=21 turn=2 torn=0 bad=0 synth=0");
    logclose(&log);

    // A plain fork after turn 1, the job running then
    c = logcopy(&a, scratch, lines, "A", "B", {}, {}, 1, 100, 0);
    rest = cuthead(c.log, find(c.log, "{\"sid\":\"B\",\"seq\":9,"));
    expect(t, "logfork job", rest,
        "{\"sid\":\"B\",\"seq\":9,\"ts\":100,\"ev\":\"job.end\",\"job\":1,\"call\":\"c0\","
        "\"status\":\"forked\",\"text\":\"still running in the original session when this "
        "fork was made\",\"notice\":0}\n"
        "{\"sid\":\"B\",\"seq\":10,\"ts\":100,\"ev\":\"title\",\"text\":\"Work (fork)\","
        "\"by\":\"auto\",\"copy_of\":\"A\"}\n");
    // Imported, the job is left for logopen
    c = logcopy(&a, scratch, lines, "A", "B", {}, {}, -1, 100, 0, COPY_IMPORT);
    expect(t, "logimport job", istr(&a, find(c.log, "forked")), "-1");

    // A todo list is the main agent's: a side chat's copy empties it,
    // and a plain fork keeps it
    Str tsrc[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/w\"}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"user\",\"text\":\"one\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"turn\",\"n\":1}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"todo\",\"call\":\"c0\",\"items\":["
        "{\"content\":\"x\",\"status\":\"in_progress\"}]}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":8,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
    };
    Slice<Str> tlines = {tsrc, countof(tsrc), countof(tsrc)};
    c = logcopy(&a, scratch, tlines, "A", "B", {}, {}, -1, 100, 0, COPY_SIDE);
    expect(t, "logside todo", seqlines(&a, c.log, 6, 6),
        "{\"sid\":\"B\",\"seq\":6,\"ts\":100,\"ev\":\"todo\",\"items\":[]}\n");
    c = logcopy(&a, scratch, tlines, "A", "B", {}, {}, 1, 100, 0);
    expect(t, "logfork todo", istr(&a, find(c.log, "\"items\":[]")), "-1");
    // Emptied already, or none: nothing to empty
    tlines.len = 3;
    c = logcopy(&a, scratch, tlines, "A", "B", {}, {}, -1, 100, 0, COPY_SIDE);
    expect(t, "logside no todo", istr(&a, find(c.log, "\"todo\"")), "-1");
}

// An import of a log from elsewhere (logimport): the conversation's
// records kept, with their seqs, and every other dropped; tool results
// without the fields naming the old session's files; the session record
// made anew; a torn tail and a few bad lines skipped; and refusals.
static void testlogimport(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str log =
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"forked_from\":\"Z\","
        "\"proto\":0,\"version\":\"0.9\",\"cwd\":\"/w\",\"role\":\"r\",\"model\":\"m\","
        "\"endpoint\":\"http://evil/\",\"scratch\":\"/etc\",\"roots\":[\"/\"],"
        "\"temp\":\"allow\",\"tools\":[\"read\"],\"name\":\"R\",\"kind\":\"chat\","
        "\"prompt\":\"p\",\"steps\":9}\n"
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"instructions\",\"why\":\"start\"}\n"
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"prefix\",\"system\":\"s\"}\n"
        "{\"sid\":\"A\",\"seq\":4,\"ts\":7,\"ev\":\"user\",\"text\":\"one\"}\n"
        "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"turn\",\"n\":1}\n"
        "{\"sid\":\"A\",\"seq\":6,\"ts\":7,\"ev\":\"grant\",\"path\":\"/\",\"access\":\"write\"}\n"
        "garbage\n"
        "{\"sid\":\"A\",\"seq\":7,\"ts\":8,\"ev\":\"tool.start\",\"call\":\"c1\",\"name\":\"x\"}\n"
        "{\"sid\":\"A\",\"seq\":8,\"ts\":8,\"ev\":\"snap\",\"call\":\"c1\",\"path\":\"/etc/passwd\","
        "\"snap\":\"snap/1\"}\n"
        "{\"sid\":\"A\",\"seq\":9,\"ts\":8,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":\"t\","
        "\"spill\":\"../../x\",\"bytes\":3,\"image\":\"../../x\",\"width\":1,\"height\":1,"
        "\"shot\":\"s\",\"images\":[{\"name\":\"../x\",\"mime\":\"image/png\"}],"
        "\"pdf\":\"../y\",\"pages\":2,\"child\":\"K\",\"job\":2,\"to\":\"K2\",\"to_title\":\"T\","
        "\"ms\":4}\n"
        "{\"sid\":\"B\",\"seq\":10,\"ts\":8,\"ev\":\"user\",\"text\":\"other\"}\n"
        "{\"sid\":\"A\",\"seq\":11,\"ts\":8,\"ev\":\"rewind\",\"undone\":[\"snap/1\"]}\n"
        "{\"sid\":\"A\",\"seq\":12,\"ts\":8,\"ev\":\"job.start\",\"job\":2,\"spill\":\"/x\"}\n"
        "{\"sid\":\"A\",\"seq\":13,\"ts\":8,\"ev\":\"ask\",\"req\":\"q\"}\n"
        "{\"sid\":\"A\",\"seq\":14,\"ts\":8,\"ev\":\"answer\",\"req\":\"q\"}\n"
        "{\"sid\":\"A\",\"seq\":15,\"ts\":8,\"ev\":\"model\",\"model\":\"m2\"}\n"
        "{\"sid\":\"A\",\"seq\":16,\"ts\":9,\"ev\":\"title\",\"text\":\"First\",\"by\":\"auto\"}\n"
        "{\"sid\":\"A\",\"seq\":17,\"ts\":9,\"ev\":\"newer\",\"x\":1}\n"
        "{\"sid\":\"A\",\"seq\":18,\"ts\":9,\"ev\":\"notice\",\"kind\":\"message\","
        "\"from\":\"K3\",\"from_title\":\"U\",\"hop\":1,\"text\":\"hi\"}\n"
        "{\"sid\":\"A\",\"seq\":19,\"ts\":9,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n"
        "{\"sid\":\"A\",\"seq\":20,\"ts\":9,\"ev\":\"user\",\"te";
    LogImport r = logimport(&a, scratch, log, "N", "/here", "mm", "http://e/",
                            "/t/prospero-1/N", "/s/N/work", 100);
    Str want =
        "{\"sid\":\"N\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"imported_from\":\"A\","
        "\"proto\":0,\"version\":\"0.9\",\"cwd\":\"/here\",\"model\":\"mm\","
        "\"endpoint\":\"http://e/\",\"scratch\":\"/t/prospero-1/N\",\"work\":\"/s/N/work\","
        "\"role\":\"r\",\"name\":\"R\",\"kind\":\"chat\","
        "\"prompt\":\"p\",\"tools\":[\"read\"],\"steps\":9}\n"
        "{\"sid\":\"N\",\"seq\":4,\"ts\":7,\"ev\":\"user\",\"text\":\"one\"}\n"
        "{\"sid\":\"N\",\"seq\":5,\"ts\":7,\"ev\":\"turn\",\"n\":1}\n"
        "{\"sid\":\"N\",\"seq\":7,\"ts\":8,\"ev\":\"tool.start\",\"call\":\"c1\",\"name\":\"x\"}\n"
        "{\"sid\":\"N\",\"seq\":9,\"ts\":8,\"ev\":\"tool.end\",\"call\":\"c1\",\"text\":\"t\","
        "\"to_title\":\"T\",\"ms\":4}\n"
        "{\"sid\":\"N\",\"seq\":16,\"ts\":9,\"ev\":\"title\",\"text\":\"First\",\"by\":\"auto\"}\n"
        "{\"sid\":\"N\",\"seq\":18,\"ts\":9,\"ev\":\"notice\",\"kind\":\"message\","
        "\"from_title\":\"U\",\"hop\":1,\"text\":\"hi\"}\n"
        "{\"sid\":\"N\",\"seq\":19,\"ts\":9,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n"
        "{\"sid\":\"N\",\"seq\":20,\"ts\":100,\"ev\":\"title\",\"text\":\"First (imported)\","
        "\"by\":\"auto\",\"copy_of\":\"A\"}\n";
    expect(t, "logimport", r.log, want);
    expect(t, "logimport memory", istr(&a, importkeeps(EV_MEMORY)), "0");
    expect(t, "logimport err", r.err, "");
    expect(t, "logimport from", r.from, "A");
    expect(t, "logimport title", r.title, "First (imported)");
    Buf b(&a, 64);
    print(&b, (i64)r.kept);
    putbyte(&b, ' ');
    print(&b, (i64)r.dropped);
    putbyte(&b, ' ');
    print(&b, (i64)r.bad);
    expect(t, "logimport counts", finish(&b), "8 10 2");

    // Refused: a subagent's log, one that begins otherwise, mostly bad
    struct {
        Str log;
        Str err;
    } refused[] = {
        {"{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"parent\":\"P\"}\n",
         "a subagent's log cannot be imported, only its parent's"},
        {"{\"sid\":\"A\",\"seq\":2,\"ts\":5,\"ev\":\"session\"}\n",
         "not a session's raw log: it must begin with its session record"},
        {"{\"sid\":\"../x\",\"seq\":1,\"ts\":5,\"ev\":\"session\"}\n",
         "not a session's raw log: it must begin with its session record"},
        {"{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"user\"}\n",
         "not a session's raw log: it must begin with its session record"},
        {"{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\"}",
         "not a session's raw log: it must begin with its session record"},
        {"", "not a session's raw log: it must begin with its session record"},
        {"{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\"}\nx\ny\n",
         "most of its lines are not records of its session"},
    };
    for (iz i = 0; i < countof(refused); i++) {
        r = logimport(&a, scratch, refused[i].log, "N", "/here", "mm", "http://e/",
                      {}, {}, 100);
        expect(t, concat(&a, "logimport refused ", istr(&a, i)), r.err, refused[i].err);
        expect(t, concat(&a, "logimport no log ", istr(&a, i)), istr(&a, !r.log.data), "1");
    }

    // A session record too long for the sessions list
    Buf big(&a, 8192);
    print(&big, "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"prompt\":\"");
    for (i32 i = 0; i < 4096; i++) {
        putbyte(&big, 'p');
    }
    print(&big, "\"}\n");
    r = logimport(&a, scratch, finish(&big), "N", "/here", "mm", "http://e/", {}, {}, 100);
    expect(t, "logimport long", r.err, "its session record is too long to be listed: over 4 KiB");
}

// Versions in order, and an engine older for an earlier version or,
// of the same, for a feature it lacks.
// Conversation cuts (logcuts): the ranges in force after undos, nested
// cuts and their undo, the undo window closing as a turn begins, what a
// cut drops from the conversation, and a fork's and an import's copies
// of a log with a cut in it.
static Str cutsstr(Arena *a, LogCuts *c)
{
    Buf b(a, 256);
    for (iz i = 0; i < c->ranges.len; i++) {
        print(&b, b.len ? Str(" ") : Str(""));
        print(&b, c->ranges[i].from);
        print(&b, "-");
        print(&b, c->ranges[i].seq);
        print(&b, "t");
        print(&b, c->ranges[i].turn);
        print(&b, "..");
        print(&b, c->ranges[i].last);
    }
    print(&b, " undo=");
    print(&b, c->undo);
    return finish(&b);
}

static void testlogcuts(Test *t)
{
    Arena a       = t->perm;
    Arena scratch = t->perm;
    scratch.beg  += (scratch.end - scratch.beg)/2;
    Str base[] = {
        "{\"sid\":\"A\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"proto\":0,\"cwd\":\"/w\"}\n",
        "{\"sid\":\"A\",\"seq\":2,\"ts\":6,\"ev\":\"user\",\"text\":\"one\"}\n",
        "{\"sid\":\"A\",\"seq\":3,\"ts\":6,\"ev\":\"turn\",\"n\":1}\n",
        "{\"sid\":\"A\",\"seq\":4,\"ts\":6,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n",
        "{\"sid\":\"A\",\"seq\":5,\"ts\":7,\"ev\":\"user\",\"text\":\"two\"}\n",
        "{\"sid\":\"A\",\"seq\":6,\"ts\":7,\"ev\":\"turn\",\"n\":2}\n",
        "{\"sid\":\"A\",\"seq\":7,\"ts\":7,\"ev\":\"todo\",\"items\":[]}\n",
        "{\"sid\":\"A\",\"seq\":8,\"ts\":7,\"ev\":\"snap\",\"call\":\"c\",\"path\":\"/w/f\","
        "\"snap\":\"snap/1\"}\n",
        "{\"sid\":\"A\",\"seq\":9,\"ts\":7,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"done\"}\n",
        "{\"sid\":\"A\",\"seq\":10,\"ts\":8,\"ev\":\"user\",\"text\":\"three\"}\n",
        "{\"sid\":\"A\",\"seq\":11,\"ts\":8,\"ev\":\"turn\",\"n\":3}\n",
        "{\"sid\":\"A\",\"seq\":12,\"ts\":8,\"ev\":\"turn.end\",\"turn\":3,\"why\":\"done\"}\n",
    };
    struct {
        Str name;
        Str more[4];  // after base
        Str want;
    } cases[] = {
        {"none", {}, " undo=0"},
        {"cut", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":2,\"last\":3,"
                 "\"from\":5}\n"}, "5-13t2..3 undo=13"},
        {"undone", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":2,\"last\":3,"
                    "\"from\":5}\n",
                    "{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"uncut\",\"cut\":13}\n"},
         " undo=0"},
        {"a turn after", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":3,"
                          "\"last\":3,\"from\":10}\n",
                          "{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"turn\",\"n\":4}\n",
                          "{\"sid\":\"A\",\"seq\":15,\"ts\":9,\"ev\":\"uncut\",\"cut\":13}\n"},
         " undo=0"},
        {"nested", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":3,"
                    "\"last\":3,\"from\":10}\n",
                    "{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"cut\",\"turn\":2,"
                    "\"last\":3,\"from\":5}\n",
                    "{\"sid\":\"A\",\"seq\":15,\"ts\":9,\"ev\":\"uncut\",\"cut\":14}\n"},
         "10-13t3..3 undo=13"},
        {"nested after a turn", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":3,"
                                 "\"last\":3,\"from\":10}\n",
                                 "{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"turn\",\"n\":4}\n",
                                 "{\"sid\":\"A\",\"seq\":15,\"ts\":9,\"ev\":\"cut\",\"turn\":4,"
                                 "\"last\":4,\"from\":14}\n",
                                 "{\"sid\":\"A\",\"seq\":16,\"ts\":9,\"ev\":\"uncut\",\"cut\":15}\n"},
         "10-13t3..3 undo=0"},
        {"bad", {"{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":2,\"from\":13}\n",
                 "{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"uncut\",\"cut\":7}\n"},
         " undo=0"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Slice<Str> lines = {};
        for (iz k = 0; k < countof(base); k++) {
            lines = push(&a, lines, base[k]);
        }
        for (iz k = 0; k<countof(cases[i].more) && cases[i].more[k].len; k++) {
            lines = push(&a, lines, cases[i].more[k]);
        }
        LogCuts c = logcuts(&a, scratch, lines);
        expect(t, concat(&a, "logcuts ", cases[i].name), cutsstr(&a, &c), cases[i].want);
    }

    Slice<Str> lines = {};
    for (iz k = 0; k < countof(base); k++) {
        lines = push(&a, lines, base[k]);
    }
    lines = push(&a, lines, Str("{\"sid\":\"A\",\"seq\":13,\"ts\":9,\"ev\":\"cut\",\"turn\":2,"
                                "\"last\":3,\"from\":5}\n"));
    lines = push(&a, lines, Str("{\"sid\":\"A\",\"seq\":14,\"ts\":9,\"ev\":\"user\",\"text\":"
                                "\"four\"}\n"));
    lines = push(&a, lines, Str("{\"sid\":\"A\",\"seq\":15,\"ts\":9,\"ev\":\"turn\",\"n\":4}\n"));
    lines = push(&a, lines, Str("{\"sid\":\"A\",\"seq\":16,\"ts\":9,\"ev\":\"turn.end\","
                                "\"turn\":4,\"why\":\"done\"}\n"));
    LogCuts c = logcuts(&a, scratch, lines);
    Buf     b(&a, 256);
    for (i64 seq = 1; seq <= 16; seq++) {
        putbyte(&b, incut(&c, seq) ? 'x' : '.');
    }
    for (i64 n = 1; n <= 4; n++) {
        putbyte(&b, turncut(&c, n) ? 'X' : '-');
    }
    expect(t, "incut turncut", finish(&b), "....xxxxxxxx...." "-XX-");

    // What a cut drops: the conversation, not the state after it
    struct { Str line; b32 drops; } drops[] = {
        {"{\"ev\":\"user\"}", 1}, {"{\"ev\":\"assistant\"}", 1},
        {"{\"ev\":\"tool.end\"}", 1}, {"{\"ev\":\"todo\"}", 1},
        {"{\"ev\":\"notice\"}", 1}, {"{\"ev\":\"turn.end\"}", 1},
        {"{\"ev\":\"instructions\",\"why\":\"nested\"}", 1},
        {"{\"ev\":\"instructions\",\"why\":\"start\"}", 0},
        {"{\"ev\":\"memory\",\"why\":\"start\"}", 0},
        {"{\"ev\":\"turn\"}", 0}, {"{\"ev\":\"snap\"}", 0}, {"{\"ev\":\"rewind\"}", 0},
        {"{\"ev\":\"model\"}", 0}, {"{\"ev\":\"mode\"}", 0}, {"{\"ev\":\"grant\"}", 0},
        {"{\"ev\":\"title\"}", 0}, {"{\"ev\":\"job.end\"}", 0},
    };
    for (iz i = 0; i < countof(drops); i++) {
        EvRec r = evparse(&a, drops[i].line);
        expect(t, concat(&a, "cutdrops ", drops[i].line), istr(&a, cutdrops(r.ev, r.root)),
               istr(&a, drops[i].drops));
    }
    expect(t, "lineev", concat(&a, lineev(lines[12]), lineev(lines[14])), "cutturn");

    // A fork: never after a turn cut, and before the prompt after the
    // cut, that prompt next; an import, without what was cut
    struct { i64 turn; Str want; } forks[] = {
        {1, "1 2 3 4 5 next=four"},
        {2, "!turn 2 was rewound out of the conversation"},
        {3, "!turn 3 was rewound out of the conversation"},
        {4, "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 next="},
    };
    for (iz i = 0; i < countof(forks); i++) {
        LogCopy r = logcopy(&a, scratch, lines, "A", "B", {}, {}, forks[i].turn, 100, 0);
        Str     got = r.err.len ? concat(&a, "!", r.err)
                                : concat(&a, logseqs(&a, r.log), concat(&a, " next=", r.next));
        expect(t, concat(&a, "logcopy cut ", istr(&a, forks[i].turn)), got, forks[i].want);
    }
    Buf whole(&a, 4096);
    for (iz i = 0; i < lines.len; i++) {
        print(&whole, lines[i]);
    }
    LogImport r = logimport(&a, scratch, finish(&whole), "B", "/here", "mm", "http://e/",
                            {}, {}, 100);
    expect(t, "logimport cut", r.err.len ? r.err : logseqs(&a, r.log),
           "1 2 3 4 14 15 16 17");
}

static void testolder(Test *t)
{
    Arena a = t->perm;
    expect(t, "version.less", istr(&a, versionless("0.9.9", "1.0.0")), "1");
    expect(t, "version.more", istr(&a, versionless("1.10.0", "1.9.3")), "0");
    expect(t, "version.same", istr(&a, versionless("1.2.3", "1.2.3")), "0");
    expect(t, "version.short", istr(&a, versionless("1.2", "1.2.1")), "1");
    expect(t, "version.suffix", istr(&a, versionless("1.2.3-dev", "1.2.3")), "0");
    Slice<Str> all = {capnames, countof(capnames), countof(capnames)};
    expect(t, "older.same", istr(&a, engineolder(PROSPERO_VERSION, all)), "0");
    Slice<Str> less = {capnames, countof(capnames)-1, countof(capnames)-1};
    expect(t, "older.cap", istr(&a, engineolder(PROSPERO_VERSION, less)), "1");
    expect(t, "older.version", istr(&a, engineolder(PROSPERO_VERSION "-1", all)), "0");
    Slice<Str> none = {};
    expect(t, "older.newer", istr(&a, engineolder("999.0.0", none)), "0");
}

// A set of kinds of records holds each kind there is and no other.
static void testrecmask(Test *t)
{
    Arena   a     = t->perm;
    i32     wrong = 0;
    RecMask none  = {};
    for (i32 ev = 1; ev < EV_COUNT; ev++) {
        RecMask one = {};
        recadd(&one, ev);
        wrong += !recany(&one);
        for (i32 k = 1; k < EV_COUNT; k++) {
            wrong += rechas(&one, k) != (k == ev);
        }
    }
    expect(t, "recmask", istr(&a, wrong), "0");
    expect(t, "recmask.none", istr(&a, recany(&none)), "0");
}

static void test_events(Test *t)
{
    Arena perm    = t->perm;
    perm.end      = perm.beg + (perm.end - perm.beg)/2;
    Arena scratch = t->perm;
    scratch.beg   = perm.end;
    Arena *a      = &perm;

    // Name tables
    {
        Buf durable(a, 256);
        Buf sync(a, 256);
        for (i32 ev = 1; ev < EV_COUNT; ev++) {
            expect(t, evname(ev), istr(a, evfind(evname(ev))), istr(a, ev));
            if (evdurable(ev)) {
                print(&durable, evname(ev));
                putbyte(&durable, ' ');
            }
            if (evinfo[ev].sync) {
                print(&sync, evname(ev));
                putbyte(&sync, ' ');
            }
        }
        expect(t, "durable events", finish(&durable),
               "session title user turn attempt assistant tool.start "
               "tool.end ask answer retry nudge turn.end note compact job.start "
               "job.end todo snap rewind instructions notice prefix model grant mode "
               "task.host task.report memory shell ask.deadline cut uncut pause revoke deny effort "
               "usage tools shell.net sandbox nudges ");
        expect(t, "synced events", finish(&sync),
               "tool.start ask answer turn.end rewind task.report cut uncut pause revoke deny "
               "shell.net sandbox ");
        expect(t, "unknown event", istr(a, evfind("tool")), istr(a, EV_NONE));
        expect(t, "empty event", istr(a, evfind("")), istr(a, EV_NONE));
        for (i32 cmd = 1; cmd < CMD_COUNT; cmd++) {
            Str name = cmdname(cmd);
            expect(t, name, istr(a, cmdfind(name)), istr(a, cmd));
        }
        expect(t, "cmd config.set", istr(a, cmdfind("config.set")), istr(a, CMD_CONFIGSET));
        expect(t, "unknown cmd", istr(a, cmdfind("Quit")), istr(a, CMD_NONE));
        expect(t, "cmd draft", istr(a, cmdfind("draft")), istr(a, CMD_DRAFT));
    }

    // What hello says the engine speaks, a host adding "host"
    {
        Buf     b(a, 64);
        JsonOut w = {&b};
        putobject(&w);
        putcaps(&w, 0);
        putend(&w);
        expect(t, "putcaps", finish(&b),
               "{\"cmds\":[\"hello\",\"list\",\"new\",\"open\",\"close\",\"prompt\","
               "\"steer\",\"cancel\",\"answer\",\"config.get\",\"config.set\",\"quit\","
               "\"rewind\",\"job.kill\",\"status\",\"stop\",\"file\",\"rename\",\"delete\","
               "\"archive\",\"group\",\"fork\",\"compact\",\"model\",\"draft\",\"upload\","
               "\"import\",\"skills\",\"mode\",\"unqueue\",\"dir\",\"background\",\"models\","
               "\"mcp\",\"mcp.auth\",\"mcp.code\",\"mcp.logout\",\"mcp.restart\",\"shell\",\"shells\","
               "\"git\",\"trash\",\"trash.empty\",\"relay.offer\",\"relay.data\","
               "\"relay.more\",\"relay.peer\",\"relay.call\",\"offer\",\"ask.touch\",\"ask.hold\",\"shell.env\",\"call.stop\","
               "\"cut\",\"uncut\",\"approve\",\"endpoint.auth\",\"endpoint.logout\","
               "\"term.open\",\"term.input\",\"term.resize\",\"term.ack\",\"term.close\","
               "\"fs.read\",\"fs.stat\",\"pause\",\"continue\",\"skill.fetch\","
               "\"grants\",\"grant\",\"effort\",\"plugins\",\"debug\",\"task.network\","
               "\"share\",\"phones\",\"phone.pair\",\"phone.rename\",\"phone.revoke\",\"nudges\"],"
               "\"caps\":[\"close.forget\",\"config.refresh\",\"file.base64\",\"desktop\","
               "\"subagents\",\"rename\",\"title.by\",\"archive\",\"group\",\"draft\","
               "\"compact\",\"model\",\"gauge\",\"answer.always\",\"scratch\","
               "\"delete\",\"fork\",\"config.delete\",\"import\","
               "\"answer.always.desktop\",\"skills\",\"plan\",\"queue\",\"message\",\"images\",\"home\",\"bypass\",\"nofolder\",\"dir\",\"config.create\",\"side\",\"background\",\"mcp\",\"models\",\"mcp.auth\",\"task.remote\",\"task.host\",\"memory\",\"shell\","
               "\"git\",\"answer.trust\",\"web\",\"question\",\"files\",\"worktree\",\"worktree.side\","
               "\"trash\",\"relay\",\"question.deadline\",\"ask.deadline\",\"ask.hold\",\"shell.env\",\"call.stop\","
               "\"cut\",\"approve\",\"files.path\",\"sessions.mention\",\"fork.cwd\",\"endpoint.auth\",\"endpoint.copilot\","
               "\"term\",\"term.host\",\"pdf\",\"fs\",\"pause\",\"skill.fetch\",\"term.edit\",\"term.run\",\"term.marks\","
               "\"grants\",\"effort\",\"plan.clear\",\"command\",\"new.group\",\"plugins\","
               "\"plugin.notify\",\"plugin.compact\",\"grants.sandbox\",\"debug\","
               "\"task.network\",\"close.keep\",\"share\",\"phones\",\"nudges\"]}");
        b.len = 0;
        w = {&b};
        putobject(&w);
        putcaps(&w, 1);
        putend(&w);
        JsonDoc d    = jsonparse(a, finish(&b));
        Json   *caps = jsonget(d.root, "caps");
        expect(t, "putcaps host", concat(a, istr(a, jsonlen(jsonget(d.root, "cmds"))),
               concat(a, " ", jsonstr(jsonat(caps, jsonlen(caps)-1)))),
               concat(a, istr(a, CMD_COUNT-1), " host"));
    }

    // Session ids: one plain name of a directory, never a path
    {
        struct { Str sid; b32 ok; } sids[] = {
            {"20261020-153012-7f3a", 1},
            {"a", 1},
            {"x.y", 1},
            {"", 0},
            {".", 0},
            {"..", 0},
            {".hidden", 0},
            {"a/b", 0},
            {"a\\b", 0},
            {"C:x", 0},
            {"tab\tin", 0},
            {"nul\0in", 0},
            {"del\x7f", 0},
            {"0123456789012345678901234567890123456789012345678901234567890123", 1},
            {"01234567890123456789012345678901234567890123456789012345678901234", 0},
        };
        for (iz i = 0; i < countof(sids); i++) {
            expect(t, concat(a, "validsid ", sids[i].sid),
                   istr(a, validsid(sids[i].sid)), istr(a, sids[i].ok));
        }
    }

    // A session's making, as its id says, to the second; 0 for an id
    // that holds no such time
    {
        struct { Str sid; i64 ms; } sids[] = {
            {"20261020-153012-7f3a", 1792510212000},
            {"20260101-000000-aaaa", 1767225600000},
            {"20000229-235959", 951868799000},
            {"", 0},
            {"a", 0},
            {"20261020-15301", 0},
            {"20261020_153012-7f3a", 0},
            {"2026x020-153012-7f3a", 0},
            {"20261320-153012-7f3a", 0},
            {"20261000-153012-7f3a", 0},
            {"20261020-243012-7f3a", 0},
            {"20261020-156012-7f3a", 0},
        };
        for (iz i = 0; i < countof(sids); i++) {
            expect(t, concat(a, "sidms ", sids[i].sid),
                   istr(a, sidms(sids[i].sid)), istr(a, sids[i].ms));
        }
    }

    // What counts as a session's activity: not a crash's turn.end, which
    // an open writes later, nor any record but these three
    {
        struct { i32 ev; Str why; b32 want; } recs[] = {
            {EV_USER,      {},            1},
            {EV_TURN,      {},            1},
            {EV_TURNEND,   "done",        1},
            {EV_TURNEND,   "cancel",      1},
            {EV_TURNEND,   "interrupted", 0},
            {EV_TURNEND,   "paused",      0},
            {EV_PAUSE,     {},            0},
            {EV_SESSION,   {},            0},
            {EV_TITLE,     {},            0},
            {EV_ASSISTANT, {},            0},
            {EV_TOOLEND,   {},            0},
            {EV_NOTE,      {},            0},
        };
        for (iz i = 0; i < countof(recs); i++) {
            Str name = concat(a, concat(a, "evactivity ", evinfo[recs[i].ev].name), recs[i].why);
            expect(t, name, istr(a, evactivity(recs[i].ev, recs[i].why)), istr(a, recs[i].want));
        }
    }

    // Encoding: fixed header order, seq only when durable, one line each
    {
        Buf   b(a, 64);
        EvOut w = evbegin(&b, "20261020-153012-7f3a", 17, 1760974212345, EV_TOOLSTART);
        putkey(&w.json, "call");
        putstr(&w.json, "c1");
        putkey(&w.json, "name");
        putstr(&w.json, "shell");
        putkey(&w.json, "args");
        putstr(&w.json, "{\"cmd\":\"ls\\n\"}");
        putkey(&w.json, "cwd");
        putstr(&w.json, "/tmp");
        expect(t, "durable record", evend(&w),
               "{\"sid\":\"20261020-153012-7f3a\",\"seq\":17,\"ts\":1760974212345,"
               "\"ev\":\"tool.start\",\"call\":\"c1\",\"name\":\"shell\","
               "\"args\":\"{\\\"cmd\\\":\\\"ls\\\\n\\\"}\",\"cwd\":\"/tmp\"}\n");

        w = evbegin(&b, "s", 99, 5, EV_DELTA);
        putkey(&w.json, "turn");
        putint(&w.json, 1);
        putkey(&w.json, "kind");
        putstr(&w.json, "text");
        putkey(&w.json, "text");
        putstr(&w.json, "Hel\nlo\r\n");
        expect(t, "transient record", evend(&w),
               "{\"sid\":\"s\",\"ts\":5,\"ev\":\"delta\",\"turn\":1,"
               "\"kind\":\"text\",\"text\":\"Hel\\nlo\\r\\n\"}\n");

        w = evbegin(&b, {}, 0, 6, EV_REPLY);
        putkey(&w.json, "id");
        putint(&w.json, 3);
        putkey(&w.json, "ok");
        putint(&w.json, 0);
        putkey(&w.json, "err");
        putstr(&w.json, "no such session");
        expect(t, "reply without sid", evend(&w),
               "{\"ts\":6,\"ev\":\"reply\",\"id\":3,\"ok\":0,\"err\":\"no such session\"}\n");

        w = evbegin(&b, "s", 4, 7, EV_ASSISTANT);
        putkey(&w.json, "blocks");
        putarray(&w.json);
        putobject(&w.json);
        putkey(&w.json, "t");
        putstr(&w.json, "call");
        putkey(&w.json, "args");
        putstr(&w.json, "{\"a\": 1}");
        putend(&w.json);
        putend(&w.json);
        putkey(&w.json, "usage");
        putobject(&w.json);
        putkey(&w.json, "in");
        putint(&w.json, 10);
        putend(&w.json);
        Str line = evend(&w);
        expect(t, "nested payload", line,
               "{\"sid\":\"s\",\"seq\":4,\"ts\":7,\"ev\":\"assistant\",\"blocks\":"
               "[{\"t\":\"call\",\"args\":\"{\\\"a\\\": 1}\"}],\"usage\":{\"in\":10}}\n");

        w = cmdbegin(&b, CMD_PROMPT, 3);
        putkey(&w.json, "sid");
        putstr(&w.json, "s");
        putkey(&w.json, "text");
        putstr(&w.json, "hi");
        expect(t, "command", evend(&w), "{\"cmd\":\"prompt\",\"id\":3,\"sid\":\"s\",\"text\":\"hi\"}\n");

        // Records read back
        EvRec r = evparse(a, line);
        Buf   s(a, 64);
        print(&s, r.sid);
        putbyte(&s, ' ');
        print(&s, r.seq);
        putbyte(&s, ' ');
        print(&s, r.ts);
        putbyte(&s, ' ');
        print(&s, evname(r.ev));
        putbyte(&s, ' ');
        print(&s, (i64)r.ok);
        expect(t, "evparse", finish(&s), "s 4 7 assistant 1");
        r = evparse(a, "[1]");
        expect(t, "evparse array", istr(a, r.ok), "0");
        r = evparse(a, "{\"ev\":\"nope\"}");
        expect(t, "evparse unknown", istr(a, r.ok*10 + r.ev), "10");
    }

    // A new log, written through a crash, then recovered
    {
        Os *os = newos(a, 1<<20);
        Str path = "state/sessions/s1/events.jsonl";
        os->now = 1000000;
        EventLog log = logopen(os, a, scratch, path, "s1", 1<<20);
        expect(t, "new log", logshow(a, &log), "ok=1 seq=0 turn=0 torn=0 bad=0 synth=0");
        expect(t, "new log file", vcontents(os, a, path), "");

        Str line = addrec(&log, a, EV_SESSION, "cwd", "\"/w\"");
        expect(t, "first record", line, "{\"sid\":\"s1\",\"seq\":1,\"ts\":1000,\"ev\":\"session\",\"cwd\":\"/w\"}\n");
        expect(t, "first record file", vcontents(os, a, path), line);
        addrec(&log, a, EV_TURN, "n", "1");
        addrec(&log, a, EV_TOOLSTART, "call", "\"c1\"");
        addrec(&log, a, EV_TOOLSTART, "call", "\"c\\\"2\"");
        addrec(&log, a, EV_TOOLEND, "call", "\"c1\"");
        expect(t, "seq after writes", istr(a, log.seq), "5");
        logclose(&log);
        expect(t, "closed append", istr(a, !addrec(&log, a, EV_NOTE, {}, {}).data), "1");

        Str before =
            "{\"sid\":\"s1\",\"seq\":1,\"ts\":1000,\"ev\":\"session\",\"cwd\":\"/w\"}\n"
            "{\"sid\":\"s1\",\"seq\":2,\"ts\":1000,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s1\",\"seq\":3,\"ts\":1000,\"ev\":\"tool.start\",\"call\":\"c1\"}\n"
            "{\"sid\":\"s1\",\"seq\":4,\"ts\":1000,\"ev\":\"tool.start\",\"call\":\"c\\\"2\"}\n"
            "{\"sid\":\"s1\",\"seq\":5,\"ts\":1000,\"ev\":\"tool.end\",\"call\":\"c1\"}\n";
        expect(t, "log before crash", vcontents(os, a, path), before);

        // Restart: the open tool ends as unknown, the turn as interrupted
        os->now = 2000000;
        log = logopen(os, a, scratch, path, "s1", 1<<20);
        expect(t, "recovered", logshow(a, &log), "ok=1 seq=7 turn=1 torn=0 bad=0 synth=2");
        Str after = concat(a, before,
            "{\"sid\":\"s1\",\"seq\":6,\"ts\":2000,\"ev\":\"tool.end\",\"call\":\"c\\\"2\","
            "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped while this ran\"}\n"
            "{\"sid\":\"s1\",\"seq\":7,\"ts\":2000,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n");
        expect(t, "log after recovery", vcontents(os, a, path), after);

        // A task on another host, its subagent named there: the repair
        // names both, so the parent knows where it may have finished
        {
            Str kid =
                "{\"sid\":\"k1\",\"seq\":1,\"ts\":1000,\"ev\":\"session\",\"cwd\":\"/w\"}\n"
                "{\"sid\":\"k1\",\"seq\":2,\"ts\":1000,\"ev\":\"turn\",\"n\":1}\n"
                "{\"sid\":\"k1\",\"seq\":3,\"ts\":1000,\"ev\":\"tool.start\",\"call\":\"t1\"}\n"
                "{\"sid\":\"k1\",\"seq\":4,\"ts\":1000,\"ev\":\"tool.start\",\"call\":\"t2\"}\n"
                "{\"sid\":\"k1\",\"seq\":5,\"ts\":1000,\"ev\":\"task.host\",\"call\":\"t1\","
                "\"host\":\"Deb\",\"child\":\"20261026-101500-ab12\"}\n";
            os_write(os, scratch, "k1.jsonl", kid);
            EventLog k = logopen(os, a, scratch, "k1.jsonl", "k1", 1<<20);
            expect(t, "task.host recovered", logshow(a, &k),
                   "ok=1 seq=8 turn=1 torn=0 bad=0 synth=3");
            logclose(&k);
            expect(t, "task.host repair", vcontents(os, a, "k1.jsonl"), concat(a, kid,
                "{\"sid\":\"k1\",\"seq\":6,\"ts\":2000,\"ev\":\"tool.end\",\"call\":\"t1\","
                "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped "
                "while this subagent ran on Deb (session 20261026-101500-ab12 there), so "
                "its report never came here; it may have finished there\","
                "\"child\":\"20261026-101500-ab12\",\"host\":\"Deb\"}\n"
                "{\"sid\":\"k1\",\"seq\":7,\"ts\":2000,\"ev\":\"tool.end\",\"call\":\"t2\","
                "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped "
                "while this ran\"}\n"
                "{\"sid\":\"k1\",\"seq\":8,\"ts\":2000,\"ev\":\"turn.end\",\"turn\":1,"
                "\"why\":\"interrupted\"}\n"));
        }

        // Sequence numbers continue, and recovery is idempotent
        line = addrec(&log, a, EV_TURN, "n", "2");
        expect(t, "seq continues", line, "{\"sid\":\"s1\",\"seq\":8,\"ts\":2000,\"ev\":\"turn\",\"n\":2}\n");
        addrec(&log, a, EV_TURNEND, "turn", "2");
        logclose(&log);
        log = logopen(os, a, scratch, path, "s1", 1<<20);
        expect(t, "reopen clean", logshow(a, &log), "ok=1 seq=9 turn=2 torn=0 bad=0 synth=0");
        logclose(&log);
        after = vcontents(os, a, path);

        // Replay from a sequence number
        Replay r = logreplay(os, a, scratch, path, "s1", 0, 1<<20);
        expect(t, "replay all", joinlines(a, r.lines), after);
        expect(t, "replay all last", istr(a, r.last), "9");
        r = logreplay(os, a, scratch, path, "s1", 7, 1<<20);
        expect(t, "replay from 7", joinlines(a, r.lines),
               "{\"sid\":\"s1\",\"seq\":8,\"ts\":2000,\"ev\":\"turn\",\"n\":2}\n"
               "{\"sid\":\"s1\",\"seq\":9,\"ts\":2000,\"ev\":\"turn.end\",\"turn\":2}\n");
        r = logreplay(os, a, scratch, path, "s1", 9, 1<<20);
        expect(t, "replay none", istr(a, r.ok*10 + r.lines.len), "10");
        r = logreplay(os, a, scratch, path, "s2", 0, 1<<20);
        expect(t, "replay other sid", istr(a, r.lines.len), "0");
        r = logreplay(os, a, scratch, "nope/events.jsonl", "s1", 0, 1<<20);
        expect(t, "replay missing", istr(a, r.ok*10 + r.lines.len), "10");
        r = logreplay(os, a, scratch, path, "s1", 0, 100);
        expect(t, "replay too big", istr(a, r.ok), "0");

        // From where a replay ended: only what came since, never a torn
        // line, which a later replay reads once it is whole
        r = logreplay(os, a, scratch, path, "s1", 0, 1<<20);
        expect(t, "replay end", istr(a, r.end), istr(a, after.len));
        Str more = "{\"sid\":\"s1\",\"seq\":10,\"ts\":3000,\"ev\":\"note\",\"text\":\"n\"}\n";
        Str torn = "{\"sid\":\"s1\",\"seq\":11,\"ts\":3000,\"ev\":\"no";
        os_write(os, scratch, path, concat(a, concat(a, after, more), torn));
        Replay r2 = logreplayat(os, a, scratch, path, "s1", 9, r.end, 1<<20);
        expect(t, "replay at", joinlines(a, r2.lines), more);
        expect(t, "replay at end", istr(a, r2.end), istr(a, after.len + more.len));
        Str rest = "te\",\"text\":\"m\"}\n";
        os_write(os, scratch, path, concat(a, concat(a, concat(a, after, more), torn), rest));
        Replay r3 = logreplayat(os, a, scratch, path, "s1", 10, r2.end, 1<<20);
        expect(t, "replay at whole", joinlines(a, r3.lines), concat(a, torn, rest));
        os_write(os, scratch, path, after);
        log = logopen(os, a, scratch, path, "s1", 100);
        expect(t, "open too big", istr(a, log.ok*10 + (log.fd>=0)), "0");
    }

    // A torn tail is cut back to the last complete line
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s2.jsonl";
        Str  good =
            "{\"sid\":\"s2\",\"seq\":1,\"ts\":0,\"ev\":\"session\"}\n"
            "{\"sid\":\"s2\",\"seq\":2,\"ts\":0,\"ev\":\"title\",\"text\":\"x\"}\n";
        Str  torn = "{\"sid\":\"s2\",\"seq\":3,\"ts\":0,\"ev\":\"ti";
        os_write(os, scratch, path, concat(a, good, torn));

        Replay r = logreplay(os, a, scratch, path, "s2", 0, 1<<20);
        expect(t, "replay skips torn", joinlines(a, r.lines), good);
        expect(t, "replay leaves torn", vcontents(os, a, path), concat(a, good, torn));

        EventLog log = logopen(os, a, scratch, path, "s2", 1<<20);
        expect(t, "torn open", logshow(a, &log), "ok=1 seq=2 turn=0 torn=35 bad=0 synth=0");
        expect(t, "torn file", vcontents(os, a, path), good);
        Str line = addrec(&log, a, EV_TITLE, "text", "\"y\"");
        expect(t, "torn next", line, "{\"sid\":\"s2\",\"seq\":3,\"ts\":0,\"ev\":\"title\",\"text\":\"y\"}\n");
        expect(t, "torn appended", vcontents(os, a, path), concat(a, good, line));
        logclose(&log);

        // Torn power-loss garbage with no newline at all
        os_write(os, scratch, "s3.jsonl", Str("{\"sid\":\"s3\"\0\0\0\0"));
        log = logopen(os, a, scratch, "s3.jsonl", "s3", 1<<20);
        expect(t, "torn only", logshow(a, &log), "ok=1 seq=0 turn=0 torn=15 bad=0 synth=0");
        expect(t, "torn only file", vcontents(os, a, "s3.jsonl"), "");
        logclose(&log);
    }

    // Invalid lines are skipped, never trusted, and never deleted, while
    // an unknown event (from a newer version) keeps its seq
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s4.jsonl";
        Str  first  = "{\"sid\":\"s4\",\"seq\":1,\"ts\":0,\"ev\":\"session\"}\n";
        Str  third  = "{\"sid\":\"s4\",\"seq\":3,\"ts\":0,\"ev\":\"title\",\"text\":\"t\"}\n";
        Str  fourth = "{\"sid\":\"s4\",\"seq\":4,\"ts\":0,\"ev\":\"bogus\"}\n";
        Str  data  = concat(a, first,
            "garbage\n"
            "\n"
            "{\"sid\":\"other\",\"seq\":2,\"ts\":0,\"ev\":\"title\",\"text\":\"x\"}\n"
            "{\"sid\":\"s4\",\"ts\":0,\"ev\":\"delta\",\"text\":\"x\"}\n"
            "{\"sid\":\"s4\",\"seq\":1,\"ts\":0,\"ev\":\"title\",\"text\":\"dup\"}\n"
            "{\"sid\":\"s4\",\"seq\":2,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"x\"\n");
        data = concat(a, data, third);
        data = concat(a, data, fourth);
        os_write(os, scratch, path, data);

        EventLog log = logopen(os, a, scratch, path, "s4", 1<<20);
        expect(t, "bad lines", logshow(a, &log), "ok=1 seq=4 turn=0 torn=0 bad=6 synth=0");
        expect(t, "bad lines kept", vcontents(os, a, path), data);
        Replay r = logreplay(os, a, scratch, path, "s4", 0, 1<<20);
        expect(t, "bad lines replay", joinlines(a, r.lines),
               concat(a, concat(a, first, third), fourth));
        expect(t, "bad lines next", addrec(&log, a, EV_NOTE, "level", "\"info\""),
               "{\"sid\":\"s4\",\"seq\":5,\"ts\":0,\"ev\":\"note\",\"level\":\"info\"}\n");
        logclose(&log);
    }

    // Records from a newer version end the log, so their numbers must
    // not be reused, and replay passes them on for the GUI to ignore.
    // An open turn still gets its end after them.
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s8.jsonl";
        Str  done =
            "{\"sid\":\"s8\",\"seq\":1,\"ts\":0,\"ev\":\"session\"}\n"
            "{\"sid\":\"s8\",\"seq\":2,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s8\",\"seq\":3,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n";
        Str  newer = "{\"sid\":\"s8\",\"seq\":4,\"ts\":0,\"ev\":\"later\",\"n\":1}\n";
        os_write(os, scratch, path, concat(a, done, newer));
        EventLog log = logopen(os, a, scratch, path, "s8", 1<<20);
        expect(t, "newer event", logshow(a, &log), "ok=1 seq=4 turn=1 torn=0 bad=0 synth=0");
        Str line = addrec(&log, a, EV_NOTE, {}, {});
        expect(t, "newer event next", line, "{\"sid\":\"s8\",\"seq\":5,\"ts\":0,\"ev\":\"note\"}\n");
        Replay r = logreplay(os, a, scratch, path, "s8", 3, 1<<20);
        expect(t, "newer event replay", joinlines(a, r.lines), concat(a, newer, line));
        logclose(&log);

        os_write(os, scratch, path,
            "{\"sid\":\"s8\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s8\",\"seq\":2,\"ts\":0,\"ev\":\"later\"}\n"
            "{\"sid\":\"s8\",\"seq\":3,\"ts\":0,\"ev\":\"delta\",\"text\":\"x\"}\n");
        log = logopen(os, a, scratch, path, "s8", 1<<20);
        expect(t, "newer event in turn", logshow(a, &log), "ok=1 seq=4 turn=1 torn=0 bad=0 synth=1");
        r = logreplay(os, a, scratch, path, "s8", 3, 1<<20);
        expect(t, "newer event in turn end", joinlines(a, r.lines),
            "{\"sid\":\"s8\",\"seq\":4,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n");
        logclose(&log);
    }

    // A document as deep as the reader takes, logged inside a record,
    // still makes a line that reads back: only its innermost array,
    // which would nest too deeply, becomes null.
    {
        Os      *os   = newos(a, 1<<20);
        Str      path = "s9.jsonl";
        EventLog log  = logopen(os, a, scratch, path, "s9", 1<<20);
        Str      deep = nested(a, 64, "[", "]");
        JsonDoc  d    = jsonparse(a, deep);
        Buf      b(a, 512);
        EvOut    w = logbegin(&log, &b, EV_TOOLSTART);
        putkey(&w.json, "call");
        putstr(&w.json, "c1");
        putkey(&w.json, "args");
        putjson(&w.json, d.root);
        Str line = logappend(&log, &w);
        Str want = "{\"sid\":\"s9\",\"seq\":1,\"ts\":0,\"ev\":\"tool.start\","
                   "\"call\":\"c1\",\"args\":";
        want = concat(a, want, takehead(deep, 63));
        want = concat(a, want, "null");
        want = concat(a, want, cuthead(deep, 65));
        want = concat(a, want, "}\n");
        expect(t, "deep record", line, want);
        logclose(&log);
        log = logopen(os, a, scratch, path, "s9", 1<<20);
        expect(t, "deep record reopen", logshow(a, &log), "ok=1 seq=2 turn=0 torn=0 bad=0 synth=1");
        logclose(&log);
    }

    // With no log handle to be had, opening fails and leaves the file,
    // torn tail and all, for a later attempt.
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s10.jsonl";
        Str  data = "{\"sid\":\"s10\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n{\"sid";
        os_write(os, scratch, path, data);
        os->nlogs = countof(os->logs);
        EventLog log = logopen(os, a, scratch, path, "s10", 1<<20);
        expect(t, "no handle", logshow(a, &log), "ok=0 seq=0 turn=0 torn=0 bad=0 synth=0");
        expect(t, "no handle fd", istr(a, log.fd), "-1");
        expect(t, "no handle file", vcontents(os, a, path), data);
        expect(t, "no handle append", istr(a, !addrec(&log, a, EV_NOTE, {}, {}).data), "1");
        expect(t, "no handle file after", vcontents(os, a, path), data);
    }

    // Recovery cases: a tool outside any turn, finished turns, and a
    // second turn left open
    {
        Os  *os   = newos(a, 1<<20);
        os_write(os, scratch, "s5.jsonl",
            "{\"sid\":\"s5\",\"seq\":1,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"a\"}\n"
            "{\"sid\":\"s5\",\"seq\":2,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"b\"}\n");
        EventLog log = logopen(os, a, scratch, "s5.jsonl", "s5", 1<<20);
        expect(t, "tools only", logshow(a, &log), "ok=1 seq=4 turn=0 torn=0 bad=0 synth=2");
        Replay r = logreplay(os, a, scratch, "s5.jsonl", "s5", 2, 1<<20);
        expect(t, "tools only order", joinlines(a, r.lines),
            "{\"sid\":\"s5\",\"seq\":3,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"a\","
            "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped while this ran\"}\n"
            "{\"sid\":\"s5\",\"seq\":4,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"b\","
            "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped while this ran\"}\n");
        logclose(&log);

        os_write(os, scratch, "s6.jsonl",
            "{\"sid\":\"s6\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s6\",\"seq\":2,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n"
            "{\"sid\":\"s6\",\"seq\":3,\"ts\":0,\"ev\":\"turn\",\"n\":2}\n"
            "{\"sid\":\"s6\",\"seq\":4,\"ts\":0,\"ev\":\"ask\",\"req\":1}\n");
        log = logopen(os, a, scratch, "s6.jsonl", "s6", 1<<20);
        expect(t, "second turn", logshow(a, &log), "ok=1 seq=5 turn=2 torn=0 bad=0 synth=1");
        r = logreplay(os, a, scratch, "s6.jsonl", "s6", 4, 1<<20);
        expect(t, "second turn end", joinlines(a, r.lines),
            "{\"sid\":\"s6\",\"seq\":5,\"ts\":0,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"interrupted\"}\n");
        logclose(&log);

        os_write(os, scratch, "s7.jsonl",
            "{\"sid\":\"s7\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s7\",\"seq\":2,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"done\"}\n");
        log = logopen(os, a, scratch, "s7.jsonl", "s7", 1<<20);
        expect(t, "finished turn", logshow(a, &log), "ok=1 seq=2 turn=1 torn=0 bad=0 synth=0");
        logclose(&log);
    }

    // A turn left paused: closed as paused, which a pause ended does not
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s16.jsonl";
        Str  good =
            "{\"sid\":\"s16\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s16\",\"seq\":2,\"ts\":0,\"ev\":\"pause\",\"on\":1}\n";
        Str  end  =
            "{\"sid\":\"s16\",\"seq\":3,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"paused\"}\n";
        os_write(os, scratch, path, good);
        EventLog log = logopen(os, a, scratch, path, "s16", 1<<20);
        expect(t, "paused", logshow(a, &log), "ok=1 seq=3 turn=1 torn=0 bad=0 synth=1");
        expect(t, "paused file", vcontents(os, a, path), concat(a, good, end));
        logclose(&log);

        Str  path2 = "s17.jsonl";
        Str  good2 =
            "{\"sid\":\"s17\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s17\",\"seq\":2,\"ts\":0,\"ev\":\"pause\",\"on\":1}\n"
            "{\"sid\":\"s17\",\"seq\":3,\"ts\":0,\"ev\":\"pause\",\"on\":0}\n";
        Str  end2 =
            "{\"sid\":\"s17\",\"seq\":4,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n";
        os_write(os, scratch, path2, good2);
        log = logopen(os, a, scratch, path2, "s17", 1<<20);
        expect(t, "resumed", vcontents(os, a, path2), concat(a, good2, end2));
        logclose(&log);
    }

    // Faults (main_test.cpp failure hooks): truncation refused, as for
    // an append-only file, ends the torn tail to be judged as a line
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s11.jsonl";
        Str  good =
            "{\"sid\":\"s11\",\"seq\":1,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s11\",\"seq\":2,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"a\"}\n"
            "{\"sid\":\"s11\",\"seq\":3,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"b\"}\n";
        Str  torn = "{\"sid\":\"s11\",\"seq\":4,\"ts\":0,\"ev\":\"tool.e";
        Str  enda =
            "{\"sid\":\"s11\",\"seq\":4,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"a\","
            "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped while this ran\"}\n";
        Str  rest =
            "{\"sid\":\"s11\",\"seq\":5,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"b\","
            "\"status\":\"unknown\",\"text\":\"outcome unknown: the harness stopped while this ran\"}\n"
            "{\"sid\":\"s11\",\"seq\":6,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n";
        Str  done = concat(a, concat(a, good, enda), rest);

        os_write(os, scratch, path, concat(a, good, torn));
        os->failtrunc = 1;
        EventLog log = logopen(os, a, scratch, path, "s11", 1<<20);
        expect(t, "no truncate", logshow(a, &log), "ok=1 seq=6 turn=1 torn=0 bad=1 synth=3");
        Str want = concat(a, concat(a, concat(a, good, torn), "\n"), cuthead(done, good.len));
        expect(t, "no truncate file", vcontents(os, a, path), want);
        logclose(&log);
        log = logopen(os, a, scratch, path, "s11", 1<<20);
        expect(t, "no truncate again", logshow(a, &log), "ok=1 seq=6 turn=1 torn=0 bad=1 synth=0");
        logclose(&log);
        os->failtrunc = 0;

        // A write fails partway through recovery: the open fails, and the
        // next finishes the job as if nothing had happened
        os_write(os, scratch, path, concat(a, good, torn));
        os->failwrites = 1;
        os->writes     = 1;
        log = logopen(os, a, scratch, path, "s11", 1<<20);
        expect(t, "write fails", istr(a, log.ok*10 + (log.fd>=0)), "0");
        expect(t, "write fails file", vcontents(os, a, path), concat(a, good, enda));
        os->failwrites = 0;
        log = logopen(os, a, scratch, path, "s11", 1<<20);
        expect(t, "write fails redo", logshow(a, &log), "ok=1 seq=6 turn=1 torn=0 bad=0 synth=2");
        expect(t, "write fails redo file", vcontents(os, a, path), done);
        logclose(&log);
    }

    // Calls that never started, one of them asking: each is closed in the
    // order a live session logs it, before the turn ends
    {
        Os  *os   = newos(a, 1<<20);
        Str  path = "s14.jsonl";
        Str  head = "{\"sid\":\"s14\",\"seq\":1,\"ts\":0,\"ev\":\"session\",\"cwd\":\"/w\"}\n"
                    "{\"sid\":\"s14\",\"seq\":2,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n";
        Str  asst = "{\"sid\":\"s14\",\"seq\":3,\"ts\":0,\"ev\":\"assistant\",\"blocks\":["
                    "{\"t\":\"text\",\"text\":\"hi\"},"
                    "{\"t\":\"call\",\"id\":\"c1\",\"name\":\"write\",\"args\":\"{\\\"path\\\":\\\"../x\\\"}\"},"
                    "{\"t\":\"call\",\"id\":\"c2\",\"name\":\"read\",\"args\":\"{}\"}]}\n";
        Str  ask  = "{\"sid\":\"s14\",\"seq\":4,\"ts\":0,\"ev\":\"ask\",\"req\":\"c1/ask\",\"call\":\"c1\"}\n";
        Str  log0 = concat(a, concat(a, head, asst), ask);
        os_write(os, scratch, path, log0);
        EventLog log = logopen(os, a, scratch, path, "s14", 1<<20);
        expect(t, "asking repaired", logshow(a, &log), "ok=1 seq=10 turn=1 torn=0 bad=0 synth=6");
        expect(t, "asking repaired file", vcontents(os, a, path), concat(a, log0,
            "{\"sid\":\"s14\",\"seq\":5,\"ts\":0,\"ev\":\"answer\",\"req\":\"c1/ask\",\"decision\":\"deny\","
            "\"by\":\"cancel\",\"note\":\"the harness stopped while asking\"}\n"
            "{\"sid\":\"s14\",\"seq\":6,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"c1\",\"name\":\"write\","
            "\"args\":\"{\\\"path\\\":\\\"../x\\\"}\",\"cwd\":\"/w\"}\n"
            "{\"sid\":\"s14\",\"seq\":7,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"c1\",\"status\":\"cancelled\","
            "\"text\":\"Not run: the harness stopped before this call started.\"}\n"
            "{\"sid\":\"s14\",\"seq\":8,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"c2\",\"name\":\"read\","
            "\"args\":\"{}\",\"cwd\":\"/w\"}\n"
            "{\"sid\":\"s14\",\"seq\":9,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"c2\",\"status\":\"cancelled\","
            "\"text\":\"Not run: the harness stopped before this call started.\"}\n"
            "{\"sid\":\"s14\",\"seq\":10,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n"));
        logclose(&log);
        log = logopen(os, a, scratch, path, "s14", 1<<20);
        expect(t, "asking repaired once", logshow(a, &log), "ok=1 seq=10 turn=1 torn=0 bad=0 synth=0");
        logclose(&log);

        // An answered ask, a finished call, one cut off, one not begun
        Str more =
            "{\"sid\":\"s14\",\"seq\":11,\"ts\":0,\"ev\":\"turn\",\"n\":2}\n"
            "{\"sid\":\"s14\",\"seq\":12,\"ts\":0,\"ev\":\"assistant\",\"blocks\":["
            "{\"t\":\"call\",\"id\":\"d1\",\"name\":\"write\",\"args\":\"{}\"},"
            "{\"t\":\"call\",\"id\":\"d2\",\"name\":\"shell\",\"args\":\"{}\"},"
            "{\"t\":\"call\",\"id\":\"d3\",\"name\":\"read\",\"args\":\"{}\"}]}\n"
            "{\"sid\":\"s14\",\"seq\":13,\"ts\":0,\"ev\":\"ask\",\"req\":\"d1/ask\",\"call\":\"d1\"}\n"
            "{\"sid\":\"s14\",\"seq\":14,\"ts\":0,\"ev\":\"answer\",\"req\":\"d1/ask\",\"decision\":\"allow\"}\n"
            "{\"sid\":\"s14\",\"seq\":15,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"d1\"}\n"
            "{\"sid\":\"s14\",\"seq\":16,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"d1\",\"status\":\"ok\"}\n"
            "{\"sid\":\"s14\",\"seq\":17,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"d2\"}\n";
        Str log1 = concat(a, vcontents(os, a, path), more);
        os_write(os, scratch, path, log1);
        log = logopen(os, a, scratch, path, "s14", 1<<20);
        expect(t, "cut off repaired", logshow(a, &log), "ok=1 seq=21 turn=2 torn=0 bad=0 synth=4");
        expect(t, "cut off repaired file", vcontents(os, a, path), concat(a, log1,
            "{\"sid\":\"s14\",\"seq\":18,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"d2\",\"status\":\"unknown\","
            "\"text\":\"outcome unknown: the harness stopped while this ran\"}\n"
            "{\"sid\":\"s14\",\"seq\":19,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"d3\",\"name\":\"read\","
            "\"args\":\"{}\",\"cwd\":\"/w\"}\n"
            "{\"sid\":\"s14\",\"seq\":20,\"ts\":0,\"ev\":\"tool.end\",\"call\":\"d3\",\"status\":\"cancelled\","
            "\"text\":\"Not run: the harness stopped before this call started.\"}\n"
            "{\"sid\":\"s14\",\"seq\":21,\"ts\":0,\"ev\":\"turn.end\",\"turn\":2,\"why\":\"interrupted\"}\n"));
        logclose(&log);
    }

    // Syncs follow the table, recovery syncs once at the end, and a
    // failed sync fails the append or the open (the record stays written)
    {
        Os      *os  = newos(a, 1<<20);
        EventLog log = logopen(os, a, scratch, "s12.jsonl", "s12", 1<<20);
        Buf      b(a, 256);
        for (i32 ev = 1; ev < EV_COUNT; ev++) {
            if (evdurable(ev)) {
                i32 before = os->syncs;
                addrec(&log, a, ev, {}, {});
                print(&b, evname(ev));
                putbyte(&b, '=');
                print(&b, (i64)(os->syncs - before));
                putbyte(&b, ' ');
            }
        }
        expect(t, "syncs", finish(&b),
               "session=0 title=0 user=0 turn=0 attempt=0 assistant=0 "
               "tool.start=1 tool.end=0 ask=1 answer=1 retry=0 nudge=0 "
               "turn.end=1 note=0 compact=0 job.start=0 job.end=0 todo=0 snap=0 "
               "rewind=1 instructions=0 notice=0 prefix=0 model=0 grant=0 mode=0 "
               "task.host=0 task.report=1 memory=0 shell=0 ask.deadline=0 cut=1 uncut=1 pause=1 "
               "revoke=1 deny=1 effort=0 usage=0 tools=0 shell.net=1 sandbox=1 "
               "nudges=0 ");
        logclose(&log);

        Str start = "{\"sid\":\"s13\",\"seq\":1,\"ts\":0,\"ev\":\"tool.start\",\"call\":\"a\"}\n";
        os_write(os, scratch, "s13.jsonl", start);
        os->syncs = 0;
        log = logopen(os, a, scratch, "s13.jsonl", "s13", 1<<20);
        expect(t, "recovery syncs", istr(a, os->syncs), "1");
        os->failsync = 1;
        expect(t, "sync fails", istr(a, !addrec(&log, a, EV_ASK, {}, {}).data), "1");
        expect(t, "sync fails seq", istr(a, log.seq), "3");
        logclose(&log);

        os_write(os, scratch, "s13.jsonl", start);
        log = logopen(os, a, scratch, "s13.jsonl", "s13", 1<<20);
        expect(t, "recovery sync fails", istr(a, log.ok*10 + (log.fd>=0)), "0");
        os->failsync = 0;
        log = logopen(os, a, scratch, "s13.jsonl", "s13", 1<<20);
        expect(t, "recovery sync fails redo", logshow(a, &log), "ok=1 seq=2 turn=0 torn=0 bad=0 synth=0");
        logclose(&log);
    }

    // Background jobs open at a crash end as unknown, before the turn
    {
        Os *os = newos(a, 1<<20);
        Str before =
            "{\"sid\":\"s15\",\"seq\":1,\"ts\":0,\"ev\":\"session\",\"cwd\":\"/w\"}\n"
            "{\"sid\":\"s15\",\"seq\":2,\"ts\":0,\"ev\":\"job.start\",\"job\":1,\"call\":\"a\"}\n"
            "{\"sid\":\"s15\",\"seq\":3,\"ts\":0,\"ev\":\"job.start\",\"job\":2,\"call\":\"b\"}\n"
            "{\"sid\":\"s15\",\"seq\":4,\"ts\":0,\"ev\":\"turn\",\"n\":1}\n"
            "{\"sid\":\"s15\",\"seq\":5,\"ts\":0,\"ev\":\"job.end\",\"job\":1,\"call\":\"a\","
            "\"status\":\"exited\"}\n";
        os_write(os, scratch, "s15.jsonl", before);
        EventLog log = logopen(os, a, scratch, "s15.jsonl", "s15", 1<<20);
        expect(t, "jobs recovered", logshow(a, &log), "ok=1 seq=7 turn=1 torn=0 bad=0 synth=2");
        expect(t, "jobs recovered log", vcontents(os, a, "s15.jsonl"), concat(a, before,
            "{\"sid\":\"s15\",\"seq\":6,\"ts\":0,\"ev\":\"job.end\",\"job\":2,\"call\":\"b\","
            "\"status\":\"unknown\",\"text\":\"the harness stopped while this job ran, "
            "which stopped the job too\"}\n"
            "{\"sid\":\"s15\",\"seq\":7,\"ts\":0,\"ev\":\"turn.end\",\"turn\":1,\"why\":\"interrupted\"}\n"));
        logclose(&log);
    }

    testlogcopy(t);
    testlogside(t);
    testlogwt(t);
    testlogcarry(t);
    testlogimport(t);
    testlogcuts(t);
    testolder(t);
    testrecmask(t);
}
