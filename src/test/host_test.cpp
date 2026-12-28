// The background host: which turns' ends a desktop notification tells of,
// and what its clients have open (the host runs end to end in
// tests/remote.py, and in tests/gui.py, --mode background)

// Sessions A, B under it, C under that, and D
static Str const hostsids[] = {
    "20260101-000000-000a", "20260101-000000-000b",
    "20260101-000000-000c", "20260101-000000-000d",
};

static b32 hostbelow(i32 s, i32 up)
{
    return s==up || (up<2 && s>up && s<3);
}

// What the engine has open and attended, by the commands it took, and what
// is in the Trash
struct HostEngine {
    b32 open[4];
    b32 attended[4];
    b32 trashed[4];
};

// The engine takes the host's next command, if any, and replies.
static b32 hoststep(Host *h, Arena scratch, HostEngine *e, Mail *m)
{
    Record r = mailnext(m);
    if (!r.ok) {
        *m = mailtake(h->e->in);
        r  = mailnext(m);
    }
    if (!r.ok) {
        return 0;
    }
    JsonDoc d   = jsonparse(&scratch, r.data);
    i32     cmd = cmdfind(jsonstr(jsonget(d.root, "cmd")));
    Str     sid = jsonstr(jsonget(d.root, "sid"));
    i32     s   = 0;
    for (; s<3 && !(hostsids[s]==sid); s++) {}
    b32   ok = cmd!=CMD_OPEN || !e->trashed[s];
    Buf   b(&scratch, 256);
    EvOut w = evbegin(&b, sid, 0, 0, EV_REPLY);
    putintkey(&w.json, "id", jsonint(jsonget(d.root, "id"), 0));
    putintkey(&w.json, "ok", ok);
    if (cmd==CMD_TRASH && jsonflag(jsonget(d.root, "on"), 1)) {
        putkey(&w.json, "trashed");
        putarray(&w.json);
        for (i32 i = 0; i < 4; i++) {
            if (hostbelow(i, s)) {
                e->open[i] = e->attended[i] = 0;
                e->trashed[i] = 1;
                putstr(&w.json, hostsids[i]);
            }
        }
        putend(&w.json);
    } else if (cmd == CMD_TRASH) {
        for (i32 i = 0; i < 4; i++) {
            e->trashed[i] = e->trashed[i] && !hostbelow(i, s);
        }
    } else if (ok) {
        e->open[s]     = cmd == CMD_OPEN;
        e->attended[s] = cmd==CMD_OPEN && jsonflag(jsonget(d.root, "attended"),
                                                   e->attended[s]);
    }
    hostrecord(h, scratch, evend(&w));
    return 1;
}

// Two clients open, close and leave at random, and put sessions in the Trash
// and back, the engine as slow as it likes: once it has caught up, each has
// what it opened and hasn't closed since, itself or with a session above it,
// but what a close kept, and which nobody put in the Trash since; and the
// engine has open what one of them has, attended if one of them attends it
// (and only then, unless one went into the Trash and back with opens under
// way, which count on each other).
static void testhostopens(Test *t)
{
    Arena    a     = t->perm;
    Os      *os    = newos(&a, 1<<20);
    HostCmd *ring  = alloc<HostCmd>(&a, HOST_CMDS);
    u64      rng   = 1;
    Str      wrong = {};
    for (i32 i = 0; i < 4; i++) {
        Arena s = a;
        Buf   b(&s, 256);
        print(&b, "{\"sid\":\"");
        print(&b, hostsids[i]);
        print(&b, "\",\"seq\":1,\"ts\":1,\"ev\":\"session\",\"cwd\":\"/w\"");
        if (i==1 || i==2) {
            print(&b, ",\"parent\":\"");
            print(&b, hostsids[i-1]);
            print(&b, "\"");
        }
        print(&b, "}\n");
        Str line = finish(&b);
        Str path = join(&s, join(&s, "/state/sessions", hostsids[i]), "events.jsonl");
        os_write(os, s, path, line);
    }

    for (i32 run = 0; run<4000 && !wrong.len; run++) {
        Arena       p       = a;
        Arena       scratch = carve(&p, 1<<20);
        Host       *h       = alloc<Host>(&p);
        HostEngine  e       = {};
        Mail        m       = {};
        HostClient *c[2]    = {};
        i32         has[2][4] = {};  // 1 open, 2 attended, as they think
        b32         gone[4]   = {};  // in the Trash, likewise
        b32         tossed    = 0;   // one was
        Buf         said(&p, 1<<12);
        h->os       = os;
        h->statedir = "/state";
        h->cmds     = ring;
        h->relays   = alloc<HostRelay>(&p, HOST_RELAYS);
        h->serves   = alloc<HostRelay>(&p, HOST_RELAYS);
        h->e        = alloc<Engine>(&p);
        h->e->in    = newmailbox(&p, 1<<16, 0, 0);
        h->perm     = carve(&p, 1<<16);
        for (i32 step = 0; step < 20; step++) {
            rng = rng*0x3243f6a8885a308d + 1;
            u32 x  = (u32)(rng >> 32);
            i32 k  = x>>4 & 1;
            i32 s  = x>>5 & 3;
            i32 on = x>>7 & 1;
            i32 up = x>>8 & 3;
            if (!c[k]) {
                c[k] = alloc<HostClient>(&p);
                c[k]->link = newlink(&p, 1, 1<<14, 1<<8);
                c[k]->perm = carve(&p, 1<<12);
                c[k]->next = h->clients;
                h->clients = c[k];
            }
            Buf     b(&scratch, 256);
            JsonOut w = {&b};
            putobject(&w);
            print(&said, k ? Str(" 2") : Str(" 1"));
            switch (x & 15) {
            default:
                hoststep(h, scratch, &e, &m);
                said.len -= 2;
                print(&said, " .");
                continue;
            case 0: case 1: case 2: case 3: case 4:
                print(&said, on ? Str("+") : Str("-"));
                putbyte(&said, (u8)('A' + s));
                putstrkey(&w, "cmd", "open");
                putstrkey(&w, "sid", hostsids[s]);
                putintkey(&w, "attended", on);
                has[k][s] = gone[s] ? 0 : 1 + on;
                break;
            case 5: case 6: case 7:
                if (tossed && !has[k][s]) {
                    said.len -= 2;
                    continue;  // it went into the Trash, which none closes
                }
                print(&said, "x");
                putbyte(&said, (u8)('A' + s));
                putstrkey(&w, "cmd", "close");
                putstrkey(&w, "sid", hostsids[s]);
                up = on && up!=s ? up : -1;
                if (up >= 0) {
                    print(&said, "/");
                    putbyte(&said, (u8)('A' + up));
                    putstrkey(&w, "keep", hostsids[up]);
                }
                for (i32 i = 0, had = has[k][s]; had && i<4; i++) {
                    has[k][i] = hostbelow(i, s) && i!=up ? 0 : has[k][i];
                }
                break;
            case 8:
                print(&said, "!");
                hostdrop(h, c[k], scratch);
                c[k] = 0;
                for (i32 i = 0; i < 4; i++) {
                    has[k][i] = 0;
                }
                continue;
            case 9: case 10:
                // A subagent goes with the session above it
                s = s==3 ? 3 : 0;
                print(&said, on ? Str("t") : Str("r"));
                putbyte(&said, (u8)('A' + s));
                putstrkey(&w, "cmd", "trash");
                putstrkey(&w, "sid", hostsids[s]);
                putintkey(&w, "on", on);
                break;
            }
            putintkey(&w, "id", step);
            putend(&w);
            i32 was = h->cmdlen;
            hostcommand(h, c[k], scratch, finish(&b));
            if ((x&15)<9 || h->cmdlen==was) {
                continue;  // or refused, as the other has it open
            }
            tossed |= on;
            for (i32 i = 0; i < 4; i++) {
                gone[i]   = hostbelow(i, s) ? on : gone[i];
                has[k][i] = gone[i] ? 0 : has[k][i];
            }
        }
        for (; hoststep(h, scratch, &e, &m);) {}

        b32 ok = 1;
        for (i32 s = 0; s < 4; s++) {
            b32 open = 0, attended = 0;
            for (i32 k = 0; k < 2; k++) {
                HostSub *sub = c[k] ? findsub(c[k], hostsids[s]) : 0;
                ok       &= (sub ? 1+(sub->attended!=0) : 0) == has[k][s];
                open     |= has[k][s] > 0;
                attended |= has[k][s] > 1;
            }
            ok &= (!open || e.open[s]) && (tossed ? e.attended[s]>=attended
                                                  : e.attended[s]==attended);
        }
        if (!ok) {
            wrong = finish(&said);
        }
        wrong = wrong.len ? clone(&t->perm, wrong) : wrong;
    }
    expect(t, "what a host's clients have open", wrong, "");
}

// The host sees to a client that is behind, as it does all the time: what the
// client's link has for it then, by name, which it takes.
static Str hosttook(Arena *a, Host *h, HostClient *c, HostSub *sub)
{
    Arena s = carve(a, 1<<18);
    if (sub->catchup) {
        hostcatchup(h, c, sub, s);
    }
    Link *l = &c->link;
    Buf   b(a, 256);
    Str   q = {allocbytes(&s, (iz)(l->qtail-l->qhead)), (iz)(l->qtail-l->qhead)};
    linkring(l, l->qhead, q.data, q.len, 0);
    linktrim(l, l->nextid-1);
    while (q.len) {
        Arena t    = s;
        iz    len  = (iz)frameget32(q.data+9);
        Str   line = {q.data+FRAME_HEAD, len};
        EvRec r    = evparse(&t, line);
        print(&b, evname(r.ev));
        print(&b, jsonflag(jsonget(r.root, "here"), 0) ? Str("!,") : ",");
        q.data += FRAME_HEAD + len;
        q.len  -= FRAME_HEAD + len;
    }
    return finish(&b);
}

// What no log has is lost to a client that there is no room for, but not
// that another process let go of a session: it comes once there is, after
// what the log has, and costs the client nothing else.
static void testhostreleased(Test *t)
{
    Arena       a       = t->perm;
    Arena       scratch = carve(&a, 1<<20);
    Os         *os      = newos(&a, 1<<20);
    Host       *h       = alloc<Host>(&a);
    HostClient *c       = alloc<HostClient>(&a);
    Str         log     = R"({"sid":"a","seq":1,"ts":1,"ev":"session","cwd":"/w"}
{"sid":"a","seq":2,"ts":1,"ev":"title","text":"T"}
)";
    Cut         title   = cut(log, '\n');
    Str         delta   = R"({"sid":"a","ts":1,"ev":"delta","text":"x"})";
    Str         freed   = R"({"sid":"a","ts":1,"ev":"released"})";
    Str         here    = R"({"sid":"a","ts":1,"ev":"released","here":1})";
    EvRec       d       = evparse(&a, delta);
    EvRec       f       = evparse(&a, freed);
    EvRec       r       = evparse(&a, here);
    EvRec       n       = evparse(&a, title.tail);
    h->os       = os;
    h->statedir = "/state";
    c->perm     = carve(&a, 1<<12);
    c->link     = newlink(&a, 1, 1<<14, 4);  // four records at most

    os_write(os, scratch, "/state/sessions/a/events.jsonl",
             Str{log.data, title.head.len+1});
    HostSub *s = hostsub(c, "a", 1, 1);
    expect(t, "a host's client caught up", hosttook(&a, h, c, s), "queue,");
    hostroute(c, s, &r, here);
    expect(t, "released", hosttook(&a, h, c, s), "released!,");
    expect(t, "released once", hosttook(&a, h, c, s), "");

    // It takes one of the four, which makes room for one more
    for (i32 i = 0; i < 5; i++) {
        hostroute(c, s, &d, delta);
    }
    hostroute(c, s, &f, freed);
    linktrim(&c->link, c->link.firstid);
    expect(t, "released, no room", hosttook(&a, h, c, s), "delta,delta,delta,released,");
    expect(t, "released, then the rest", hosttook(&a, h, c, s), "queue,");

    // The same with a record of the log's to come before it
    for (i32 i = 0; i < 5; i++) {
        hostroute(c, s, &d, delta);
    }
    hostroute(c, s, &r, here);
    os_write(os, scratch, "/state/sessions/a/events.jsonl", log);
    hostroute(c, s, &n, title.tail);
    linktrim(&c->link, c->link.firstid);
    expect(t, "released, the log first", hosttook(&a, h, c, s), "delta,delta,delta,title,");
    expect(t, "released after it", hosttook(&a, h, c, s), "released!,queue,");
}

// Whether a client tells of what a shared session asks, as the window is
// told with the share record: k works for m, which works for r. A client
// has sessions open, with "!" those that it attends.
static void testhosttells(Test *t)
{
    static struct {
        Str name;
        Str clients[2];
        i64 want;
    } const cases[] = {
        {"hosttells: nobody has it",           {},                 0},
        {"hosttells: open",                    {"k!"},             1},
        {"hosttells: with the top open",       {"r! k"},           1},
        {"hosttells: with the one between",    {"m! k"},           1},
        {"hosttells: the top without it",      {"r!"},             0},
        {"hosttells: not attended",            {"r k"},            0},
        {"hosttells: one the top, one it",     {"r!", "k"},        0},
        {"hosttells: the second one has both", {"r!", "r! m k"},   1},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a       = t->perm;
        Arena scratch = carve(&a, 1<<20);
        Host *h       = alloc<Host>(&a);
        h->os       = newos(&a, 1<<16);
        h->perm     = carve(&a, 1<<14);
        h->statedir = "/state";
        h->shares   = newmailbox(&a, 1<<12, 0, 0);
        hostsess(h, "k")->parent = "m";
        hostsess(h, "m")->parent = "r";
        for (iz k = 0; k < countof(cases[i].clients); k++) {
            HostClient *c = alloc<HostClient>(&a);
            c->perm    = carve(&a, 1<<12);
            c->link    = newlink(&a, 1, 1<<14, 4);
            c->next    = h->clients;
            h->clients = c;
            for (Cut w = cut(cases[i].clients[k], ' '); w.head.len; w = cut(w.tail, ' ')) {
                hostsub(c, Str{w.head.data, 1}, 0, w.head.len>1);
            }
        }
        hostrecord(h, scratch, R"({"sid":"k","ts":1,"ev":"share","on":1,"top":"r"})");
        Mail   m   = mailtake(h->shares);
        Record got = mailnext(&m);
        expect(t, cases[i].name, istr(&a, got.ok ? got.id : -1), istr(&a, cases[i].want));
    }
}

static void test_host(Test *t)
{
    testhostopens(t);
    testhostreleased(t);
    testhosttells(t);
    static struct {
        Str name;
        Str parent;
        Str line;
        Str news;
    } const cases[] = {
        {"hostnoted done", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done"})", "done"},
        {"hostnoted budget", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"budget","err":"x"})",
         "budget"},
        {"hostnoted cancel", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"cancel"})", ""},
        {"hostnoted before it hosted", {},
         R"({"sid":"a","seq":5,"ts":7,"ev":"turn.end","turn":1,"why":"done"})", ""},
        {"hostnoted a subagent's", "b",
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done"})", ""},
        {"hostnoted another follows", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done","resume":1})", ""},
        {"hostnoted a subagent reports yet", {},
         R"({"sid":"a","seq":5,"ts":9,"ev":"turn.end","turn":1,"why":"done","tasks":2})", ""},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena    a       = t->perm;
        Arena    scratch = carve(&a, 1<<20);
        Host    *h       = alloc<Host>(&a);
        HostSess ss      = {};
        EvRec    r       = evparse(&a, cases[i].line);
        h->os         = newos(&a, 1<<16);
        h->toastsince = 8;
        ss.sid        = "a";
        ss.parent     = cases[i].parent;
        hostnoted(h, scratch, &ss, &r);
        expect(t, cases[i].name, ss.end.why, cases[i].news);
        expect(t, cases[i].name, istr(&a, h->done!=0), istr(&a, cases[i].news.len>0));
    }

    // A session that began before this process was a host: what it is, its
    // log says
    static struct {
        Str name;
        Str head;
        Str news;
    } const heads[] = {
        {"hostnoted a root's by its log", R"("cwd":"/w")", "done"},
        {"hostnoted a subagent's by its log",
         R"("cwd":"/w","parent":"20260101-000000-abcd")", ""},
        {"hostnoted another host's by its log",
         R"("cwd":"/w","parent":"20260101-000000-abcd","remote":1)", ""},
    };
    for (iz i = 0; i < countof(heads); i++) {
        Arena    a       = t->perm;
        Arena    scratch = carve(&a, 1<<20);
        Host    *h       = alloc<Host>(&a);
        HostSess ss      = {};
        EvRec    r       = evparse(&a, cases[0].line);
        h->os       = newos(&a, 1<<16);
        h->statedir = "/state";
        ss.sid      = "a";
        Str line    = concat(&a, concat(&a, R"({"sid":"a","seq":1,"ts":1,"ev":"session",)",
                                        heads[i].head), "}\n");
        os_write(h->os, scratch, "/state/sessions/a/events.jsonl", line);
        hostnoted(h, scratch, &ss, &r);
        expect(t, heads[i].name, ss.end.why, heads[i].news);
    }

    // What the turn is that ran as the window went, from the window: a
    // compaction's end is no news, the end of the one after it is
    for (b32 compact = 0; compact < 2; compact++) {
        Arena     a       = t->perm;
        Arena     scratch = carve(&a, 1<<20);
        Host     *h       = alloc<Host>(&a);
        HostSess *ss      = 0;
        EvRec     r       = evparse(&a, cases[0].line);
        h->os   = newos(&a, 1<<16);
        h->perm = carve(&a, 1<<16);
        hostseed(h, "a", "b", 1, compact);
        ss = hostsess(h, "a");
        expect(t, "hostseed", concat(&a, ss->parent, istr(&a, ss->busy)), "b1");
        ss->parent = {};
        hostnoted(h, scratch, ss, &r);
        expect(t, "hostseed, its turn's end", ss->end.why, compact ? Str{} : Str("done"));
        hostnoted(h, scratch, ss, &r);
        expect(t, "hostseed, the next one's", ss->end.why, "done");
    }

    // None of one that a client has open
    for (b32 open = 0; open < 2; open++) {
        Arena    a       = t->perm;
        Arena    scratch = carve(&a, 1<<20);
        Host    *h       = alloc<Host>(&a);
        HostSess ss      = {};
        EvRec    r       = evparse(&a, cases[0].line);
        h->os      = newos(&a, 1<<16);
        h->toasts  = newmailbox(&a, 1<<12, 0, 0);
        h->clients = alloc<HostClient>(&a);
        h->clients->subs = alloc<HostSub>(&a);
        h->clients->subs->sid      = "a";
        h->clients->subs->attended = open;
        ss.sid = "a";
        hostnoted(h, scratch, &ss, &r);
        hosttoasts(h, scratch);
        Mail   m   = mailtake(h->toasts);
        Record got = mailnext(&m);
        expect(t, "hosttoasts", got.ok ? got.data : Str("none"),
               open ? Str("none") : Str("a\ndone\n5\n"));
    }
}
