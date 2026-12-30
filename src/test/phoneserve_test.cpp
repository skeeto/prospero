// The phones' server by hand: a phone's bytes and the engine's words go
// into its mailbox, the clock is the test's, and what it writes and asks
// for is looked at after each round. (With sockets, threads and the
// engine, tests/scenarios.py has it, phone_*.)

struct ServeTest {
    Test        *t;
    Arena        perm;
    Arena        scratch;
    Os          *os;
    Mailbox     *engine;
    PhoneServer *sv;
    PhoneNew     phone;  // one that is paired
    u64          conns;
    i64          asked;  // the id of the engine's latest command
    b32          over;   // the server was told to end
    b32          stalls; // nothing that a new connection is sent is read
};

static Str const phsid  = "20261227-222558-5e86";
static Str const phsid2 = "20261227-222558-5e87";

static ServeTest servetest(Test *t)
{
    ServeTest s = {};
    s.t       = t;
    s.perm    = t->perm;
    s.scratch = carve(&s.perm, (iz)4<<20);
    s.os      = newos(&s.perm, (iz)16<<20);
    s.os->now = (i64)1000*1000*1000*1000;
    testclock = &s.os->now;
    s.engine  = newmailbox(&s.perm, (iz)64<<10, 0, 0);

    PhoneServer *sv = alloc<PhoneServer>(&s.perm);
    sv->os       = s.os;
    sv->engine   = s.engine;
    sv->in       = newmailbox(&s.perm, (iz)256<<10, 0, 0);
    sv->scratch  = os_reserve(s.os, (iz)32<<20);
    sv->listmem  = os_reserve(s.os, (iz)1<<20);
    sv->sec      = SEC;
    sv->keep     = 60*(i64)SEC;
    sv->files    = phonefiles(s.os, &s.perm, "/st");
    sv->sessions = "/st/sessions";
    os_lockinit(&sv->lock);
    s.sv    = sv;
    s.phone = phoneadd(&sv->files, &s.perm, s.scratch, "Pixel");

    PhoneWant *w = &sv->want;
    w->serial = 1;
    w->listen = 1;
    w->port   = 8731;
    w->urllen = keepstr(w->url, countof(w->url), "https://mac.ts.net");
    return s;
}

static void phround(ServeTest *s, i64 ms = 0)
{
    s->os->now += ms*1000;
    s->over     = srvround(s->sv);
}

// A connection that sends this, a microsecond after the one before it.
static Conn *phdial(ServeTest *s, Str data)
{
    s->os->now++;
    Conn *c = alloc<Conn>(&s->perm);
    c->out    = Buf(&s->perm, 1<<12);
    c->stalls = s->stalls;
    s->conns++;
    mailpost(s->sv->in, CONN_NEW, s->conns, {(u8 *)&c, (iz)sizeof(c)}, 1);
    if (data.len) {
        mailpost(s->sv->in, CONN_DATA, s->conns, data, 1);
    }
    phround(s);
    return c;
}

// A request of the paired phone, or with another key or none.
static Str phrequest(ServeTest *s, Str path, Str body, Str key = "own")
{
    Buf b(&s->perm, 256 + body.len);
    print(&b, "POST ");
    print(&b, path);
    print(&b, " HTTP/1.1\r\nHost: mac.ts.net\r\nOrigin: https://mac.ts.net\r\nContent-Length: ");
    print(&b, body.len);
    if (key.len) {
        print(&b, "\r\nX-Prospero-Key: ");
        print(&b, key=="own" ? s->phone.key : key);
    }
    print(&b, "\r\n\r\n");
    print(&b, body);
    return finish(&b);
}

static Conn *phask(ServeTest *s, Str path, Str body, Str key = "own")
{
    return phdial(s, phrequest(s, path, body, key));
}

// What chunks hold: the last one shows as such only if it isn't last.
static Str phchunks(Arena *a, Str s)
{
    Buf b(a, s.len + 1);
    while (s.len) {
        iz eol = find(s, "\r\n");
        iz n   = 0;
        for (iz i = 0; i < eol; i++) {
            n = 16*n + (s[i]<='9' ? s[i]-'0' : s[i]-'a'+10);
        }
        Str data = eol>0 ? cuthead(s, eol+2) : Str{};
        b32 ok   = data.len>=n+2 && startswith(cuthead(data, n), "\r\n");
        print(&b, ok ? takehead(data, n) : Str("(a broken chunk)"));
        s = ok ? cuthead(data, n+2) : Str{};
        if (!n && s.len) {
            print(&b, "(more after the last chunk)");
        }
    }
    return finish(&b);
}

// What was written since the last look, without a reply's head, whose
// status it tells.
static Str phbody(ServeTest *s, Conn *c, Str *status)
{
    Str got = finish(&c->out);
    c->out.len = 0;
    *status = {};
    if (startswith(got, "HTTP/1.1 ")) {
        iz end = find(got, "\r\n\r\n");
        *status   = takehead(cuthead(got, 9), 3);
        c->chunks = find(takehead(got, end), "\r\nTransfer-Encoding: chunked") >= 0;
        got       = cuthead(got, end+4);
    }
    return c->chunks ? phchunks(&s->perm, got) : got;
}

// The same with the status before it, and S for the first session's sid.
static Str phtook(ServeTest *s, Conn *c)
{
    Str status = {};
    Str got    = phbody(s, c, &status);
    Buf b(&s->perm, got.len + 16);
    print(&b, status);
    print(&b, status.len ? Str(" ") : Str());
    while (got.len) {
        b32 sid = startswith(got, phsid);
        print(&b, sid ? Str("S") : takehead(got, 1));
        got = cuthead(got, sid ? phsid.len : 1);
    }
    return finish(&b);
}

// The commands that the engine was sent since the last look, without
// their ids, the first session's sid again S.
static Str phasked(ServeTest *s)
{
    Buf  b(&s->perm, 1024);
    Mail m = mailtake(s->engine);
    for (Record r; (r = mailnext(&m)).ok;) {
        Str line = r.type==MAIL_PHONE ? trim(r.data) : Str("?");
        s->asked = r.type==MAIL_PHONE ? (i64)r.id : s->asked;
        Json *j  = jsonparse(&s->perm, line).root;
        expect(s->t, "phoneserve.id", istr(&s->perm, jsonint(jsonget(j, "id"), 0)),
               istr(&s->perm, (i64)r.id));
        iz from = find(line, "\"id\":");
        iz to   = from<0 ? -1 : from + find(cuthead(line, from), ",") + 1;
        print(&b, b.len ? Str("|") : Str(""));
        print(&b, from<0 ? line : takehead(line, from));
        Str rest = from<0 ? Str{} : cuthead(line, to);
        while (rest.len) {
            b32 sid = startswith(rest, phsid);
            print(&b, sid ? Str("S") : takehead(rest, 1));
            rest = cuthead(rest, sid ? phsid.len : 1);
        }
    }
    return finish(&b);
}

static void phanswer(ServeTest *s, i64 id, Str line)
{
    mailpost(s->sv->in, PHONES_REPLY, (u64)id, line, 1);
    phround(s);
}

static void phlogged(ServeTest *s, Str sid, i64 seq)
{
    mailpost(s->sv->in, PHONES_LOGGED, hash(sid), {(u8 *)&seq, (iz)sizeof(seq)}, 1);
    phround(s);
}

static void phlive(ServeTest *s, Str sid, Str line)
{
    mailpost(s->sv->in, PHONES_LIVE, hash(sid), line, 1);
    phround(s);
}

// A session's log out of lines, S its sid in them. Returns its text.
static Str phlog(ServeTest *s, Str sid, Str text)
{
    Buf b(&s->perm, 2*text.len + 1024);
    for (iz i = 0; i < text.len; i++) {
        b32 own = startswith(cuthead(text, i), "\"S\"");
        print(&b, own ? concat(&s->perm, concat(&s->perm, "\"", sid), "\"")
                      : takehead(cuthead(text, i), 1));
        i += own ? 2 : 0;
    }
    Str log = finish(&b);
    os_write(s->os, s->scratch, join(&s->perm, join(&s->perm, "/st/sessions", sid),
                                     "events.jsonl"), log);
    return log;
}

// A stream of a session, opened, with what it took of the log.
static Conn *phopen(ServeTest *s, Str body, i64 lastseq, Str top = phsid)
{
    Conn *c = phask(s, "/stream", body);
    phasked(s);
    Buf b(&s->perm, 256);
    print(&b, "{\"ok\":1,\"top\":\"");
    print(&b, top);
    print(&b, "\",\"lastseq\":");
    print(&b, lastseq);
    print(&b, "}");
    phanswer(s, s->asked, finish(&b));
    return c;
}

static Str phfill(Arena *a, iz n)
{
    Buf b(a, n);
    while (b.len < n) {
        putbyte(&b, 'x');
    }
    return finish(&b);
}

static i64 phlines(Str s)
{
    i64 n = 0;
    for (iz i = 0; i < s.len; i++) {
        n += s[i] == '\n';
    }
    return n;
}

static char const phlist[]  = "{}";
static char const phwatch[] = "{\"sid\":\"20261227-222558-5e86\"}";

static void test_srvdo(Test *t)
{
    ServeTest s = servetest(t);
    Str cancel  = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    Conn *c = phask(&s, "/do", cancel);
    expect(t, "srvdo.asks", phasked(&s), R"({"cmd":"cancel","sid":"S","phone":"Pixel"})");
    expect(t, "srvdo.waits", phtook(&s, c), "");
    phanswer(&s, s.asked+1, "{\"ok\":1}");
    expect(t, "srvdo.other", phtook(&s, c), "");
    phanswer(&s, s.asked, "{\"ev\":\"reply\",\"id\":1,\"ok\":1,\"sid\":\"x\",\"secret\":1}");
    expect(t, "srvdo.ok", phtook(&s, c), R"(200 {"ok":1})");
    expect(t, "srvdo.ends", istr(&s.perm, c->shut), "1");
    c = phask(&s, "/do", cancel);
    phasked(&s);
    phanswer(&s, s.asked, "{\"ok\":0,\"err\":\"no \\\"turn\\\"\",\"text\":\"x\"}");
    expect(t, "srvdo.no", phtook(&s, c), R"(200 {"ok":0,"err":"no \"turn\""})");
    c = phask(&s, "/do", "{\"do\":\"unqueue\",\"sid\":\"20261227-222558-5e86\",\"item\":4}");
    phasked(&s);
    phanswer(&s, s.asked, "{\"ok\":1,\"text\":\"words\",\"images\":[\"i\"]}");
    expect(t, "srvdo.text", phtook(&s, c), R"(200 {"ok":1,"text":"words"})");

    // Not UTF-8, which would come to another session's id
    Str odd[] = {"\xff", "\xc3", "\xed\xa0\x80", "\xc0\xaf"};
    for (iz i = 0; i < countof(odd); i++) {
        Str bad = concat(&s.perm, "{\"do\":\"cancel\",\"sid\":\"20261227", odd[i]);
        c = phask(&s, "/do", concat(&s.perm, bad, "\"}"));
        expect(t, "srvdo.utf8", phtook(&s, c), R"(400 {"err":"the body must be a JSON object"})");
        expect(t, "srvdo.utf8.asks", phasked(&s), "");
    }
    c = phask(&s, "/do", "{\"do\":\"cancel\",\"sid\":\"20261227\xc3\xa9\xf0\x9f\x99\x82\"}");
    expect(t, "srvdo.utf8.fine", phasked(&s),
           "{\"cmd\":\"cancel\",\"sid\":\"20261227\xc3\xa9\xf0\x9f\x99\x82\",\"phone\":\"Pixel\"}");

    // Its head and body in pieces, and more than it said
    Str   whole = concat(&s.perm, phrequest(&s, "/do", cancel), "POST /do HTTP/1.1\r\n");
    Conn *p     = phdial(&s, {});
    for (iz i = 0; i < whole.len; i++) {
        mailpost(s.sv->in, CONN_DATA, s.conns, Str{whole.data+i, 1}, 1);
        if (i%7 == 0) {
            phround(&s);
        }
    }
    phround(&s);
    expect(t, "srvdo.pieces", phasked(&s), R"({"cmd":"cancel","sid":"S","phone":"Pixel"})");
    phanswer(&s, s.asked, "{\"ok\":1}");
    expect(t, "srvdo.pieces.ok", phtook(&s, p), R"(200 {"ok":1})");

    // One that asks before it sends its body
    Str wait = "POST /do HTTP/1.1\r\nHost: mac.ts.net\r\nExpect: 100-continue\r\n"
               "Content-Length: 2\r\nX-Prospero-Key: ";
    wait = concat(&s.perm, concat(&s.perm, wait, s.phone.key), "\r\n\r\n");
    p    = phdial(&s, wait);
    expect(t, "srvdo.continue", phtook(&s, p), "100 ");
    mailpost(s.sv->in, CONN_DATA, s.conns, "{}", 1);
    phround(&s);
    expect(t, "srvdo.continue.then", phtook(&s, p),
           R"(400 {"err":"a mobile device can't do this"})");
    p = phdial(&s, concat(&s.perm, wait, "{}"));
    expect(t, "srvdo.continue.no", phtook(&s, p), R"(400 {"err":"a mobile device can't do this"})");

    // A message goes along by its name each time it is sent, for the
    // session to know it by, and an answer may come too late
    Str   one = R"({"do":"prompt","sid":"20261227-222558-5e86","text":"hi","once":"a"})";
    Str   say = R"({"cmd":"prompt","sid":"S","phone":"Pixel","text":"hi","once":"a"})";
    Conn *c1  = phask(&s, "/do", one);
    expect(t, "srvdo.message", phasked(&s), say);
    i64   id1 = s.asked;
    Conn *c2  = phask(&s, "/do", one);
    expect(t, "srvdo.message.again", phasked(&s), say);
    phround(&s, 29900);
    expect(t, "srvdo.message.waits", concat(&s.perm, phtook(&s, c1), phtook(&s, c2)), "");
    phanswer(&s, s.asked, "{\"ok\":0,\"err\":\"not now\"}");
    expect(t, "srvdo.message.no", phtook(&s, c2), R"(200 {"ok":0,"err":"not now"})");
    phround(&s, 200);
    expect(t, "srvdo.message.late", phtook(&s, c1),
           R"(504 {"err":"Prospero doesn't answer: see whether it came through"})");
    phanswer(&s, id1, "{\"ok\":1}");
    expect(t, "srvdo.message.over", phtook(&s, c1), "");

    // The engine is too busy
    Str junk = phfill(&s.perm, (iz)40<<10);
    mailpost(s.engine, 1, 0, junk, 1);
    Str more = R"({"do":"prompt","sid":"20261227-222558-5e86","text":"hi","once":"b"})";
    c = phask(&s, "/do", more);
    expect(t, "srvdo.busy", phtook(&s, c), R"(503 {"err":"Prospero is too busy: try again"})");
    c = phask(&s, "/stream", phwatch);
    expect(t, "srvdo.busy.stream", phtook(&s, c), R"(503 {"err":"Prospero is too busy: try again"})");
    mailtake(s.engine);
    phask(&s, "/do", more);
    expect(t, "srvdo.busy.again", phasked(&s),
           R"({"cmd":"prompt","sid":"S","phone":"Pixel","text":"hi","once":"b"})");
}

static void test_srvstream(Test *t)
{
    ServeTest s = servetest(t);
    phlog(&s, phsid, R"({"sid":"S","seq":1,"a":1}
{"sid":"S","seq":2,"a":2}
{"sid":"S","seq":3,"a":3}
)");

    // Only what is shared: asked for as the first comes
    Conn *c = phask(&s, "/stream", phlist);
    Str hello = R"(200 {"hello":{"version":"VERSION","phone":"Pixel","now":1000000000}}
)";
    hello = concat(&s.perm, concat(&s.perm, takehead(hello, find(hello, "VERSION")),
                                   PROSPERO_VERSION), cuthead(hello, find(hello, "VERSION")+7));
    expect(t, "srvlist.hello", phtook(&s, c), hello);
    expect(t, "srvlist.asks", istr(&s.perm, s.sv->news.list), "1");
    expect(t, "srvlist.streams", istr(&s.perm, s.sv->news.streams), "1");
    mailpost(s.sv->in, PHONES_LIST, 0, "{\"sessions\":[1]}\n", 1);
    phround(&s);
    expect(t, "srvlist.list", phtook(&s, c), "{\"sessions\":[1]}\n");
    phround(&s);
    mailpost(s.sv->in, PHONES_LIST, 0, "{\"sessions\":[1]}\n", 1);
    phround(&s);
    expect(t, "srvlist.same", phtook(&s, c), "");
    mailpost(s.sv->in, PHONES_LIST, 0, "{\"sessions\":[2]}\n", 1);
    phround(&s);
    expect(t, "srvlist.changed", phtook(&s, c), "{\"sessions\":[2]}\n");
    mailpost(s.sv->in, PHONES_LIST, 0, "{\"sessions\":[1]}\n", 1);
    phround(&s);
    expect(t, "srvlist.back", phtook(&s, c), "{\"sessions\":[1]}\n");
    Conn *d = phask(&s, "/stream", phlist);
    expect(t, "srvlist.second", phtook(&s, d), concat(&s.perm, hello, "{\"sessions\":[1]}\n"));
    expect(t, "srvlist.kept", istr(&s.perm, s.sv->news.list), "1");
    expect(t, "srvlist.none", phasked(&s), "");

    // A session: its log, then its state, then what comes
    Conn *e = phask(&s, "/stream", phwatch);
    expect(t, "srvopen.watches", istr(&s.perm, s.sv->nwatch), "1");
    expect(t, "srvopen.asks", phasked(&s),
           R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1})");
    expect(t, "srvopen.waits", phtook(&s, e), "");
    mailpost(s.sv->in, PHONES_REPLY, (u64)s.asked,
             R"({"ok":1,"top":"20261227-222558-5e86","lastseq":2})", 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked, "{\"ev\":\"live\"}\n", 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked, {}, 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked+1, "{\"ev\":\"another's\"}\n", 1);
    mailpost(s.sv->in, PHONES_LIVE, hash(phsid), "{\"ev\":\"delta\"}\n", 1);
    mailpost(s.sv->in, PHONES_LIVE, hash(phsid2), "{\"ev\":\"elsewhere\"}\n", 1);
    phround(&s);
    expect(t, "srvopen", phtook(&s, e), concat(&s.perm, hello, R"({"sessions":[1]}
{"open":{"sid":"S","lastseq":2,"from":0,"bytes":135}}
{"sid":"S","seq":1,"a":1}
{"sid":"S","seq":2,"a":2}
{"ev":"live"}
{"now":{"seq":2}}
{"ev":"delta"}
)"));
    phlogged(&s, phsid, 3);
    phlogged(&s, phsid, 3);
    phlogged(&s, phsid2, 9);
    expect(t, "srvopen.logged", phtook(&s, e), "{\"sid\":\"S\",\"seq\":3,\"a\":3}\n");

    // Another of it: the first hears nothing of its state
    Conn *f = phask(&s, "/stream", R"({"sid":"20261227-222558-5e86","seq":2})");
    phasked(&s);
    mailpost(s.sv->in, PHONES_REPLY, (u64)s.asked,
             R"({"ok":1,"top":"20261227-222558-5e86","lastseq":3})", 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked, "{\"ev\":\"queue\"}\n", 1);
    phround(&s);
    expect(t, "srvopen.from", phtook(&s, f), concat(&s.perm, hello, R"({"sessions":[1]}
{"open":{"sid":"S","lastseq":3,"from":2,"bytes":135}}
{"sid":"S","seq":3,"a":3}
{"ev":"queue"}
)"));
    expect(t, "srvopen.alone", phtook(&s, e), "");
    expect(t, "srvopen.streams", istr(&s.perm, s.sv->news.streams), "4");
    expect(t, "srvopen.phones", istr(&s.perm, s.sv->news.non), "1");

    // A fifth takes the oldest's place
    Conn *g = phopen(&s, R"({"sid":"20261227-222558-5e86","seq":4})", 3);
    expect(t, "srvopen.ahead", phtook(&s, g), concat(&s.perm, hello, R"({"sessions":[1]}
{"open":{"sid":"S","lastseq":3,"from":0,"bytes":135}}
{"sid":"S","seq":1,"a":1}
{"sid":"S","seq":2,"a":2}
{"sid":"S","seq":3,"a":3}
)"));
    expect(t, "srvopen.replaced", phtook(&s, c),
           "{\"end\":\"replaced\",\"text\":\"this device has opened others since\"}\n");
    expect(t, "srvopen.replaced.ends", istr(&s.perm, c->shut), "1");
    expect(t, "srvopen.replaced.others", concat(&s.perm, phtook(&s, d), phtook(&s, e)), "");
    PhoneNew two = phoneadd(&s.sv->files, &s.perm, s.scratch, "Two");
    phask(&s, "/stream", phlist, two.key);
    expect(t, "srvopen.two", istr(&s.perm, s.sv->news.non), "2");
    expect(t, "srvopen.two.streams", istr(&s.perm, s.sv->news.streams), "5");

    // Its session, or the one above it, is shared no longer: only those
    // end, and nothing comes after
    Conn *h = phopen(&s, R"({"sid":"20261227-222558-5e87"})", 0, phsid2);
    phtook(&s, h);
    expect(t, "srvended.before", phtook(&s, d),
           "{\"end\":\"replaced\",\"text\":\"this device has opened others since\"}\n");
    mailpost(s.sv->in, PHONES_ENDED, 0, phsid, 1);
    mailpost(s.sv->in, PHONES_LIVE, hash(phsid), "{\"ev\":\"delta\"}\n", 1);
    phround(&s);
    Str ended = "{\"end\":\"unshared\",\"text\":\"this session is no longer shared with mobile devices\"}\n";
    expect(t, "srvended.1", phtook(&s, e), ended);
    expect(t, "srvended.2", phtook(&s, f), ended);
    expect(t, "srvended.3", phtook(&s, g), ended);
    expect(t, "srvended.other", phtook(&s, h), "");
    expect(t, "srvended.watches", istr(&s.perm, s.sv->nwatch), "1");
    expect(t, "srvended.watched", sidstr(&s.sv->watch[0]), phsid2);

    // Refused, at first and later
    c = phask(&s, "/stream", phwatch);
    phasked(&s);
    phanswer(&s, s.asked, "{\"ok\":0,\"err\":\"this session isn't shared with mobile devices\"}");
    expect(t, "srvopen.no", phtook(&s, c),
           R"(403 {"err":"this session isn't shared with mobile devices"})");
    expect(t, "srvopen.no.watches", istr(&s.perm, s.sv->nwatch), "1");
    phround(&s, 60*1000);
    expect(t, "srvseen", phasked(&s), concat(&s.perm, concat(&s.perm,
           "{\"cmd\":\"share\",\"sid\":\"", phsid2), "\",\"phone\":\"Pixel\",\"seen\":1}"));
    phtook(&s, h);
    i64 seen = s.asked;
    phround(&s, 1000);
    expect(t, "srvseen.once", phasked(&s), "");
    phanswer(&s, seen, "{\"ok\":1}");
    expect(t, "srvseen.ok", phtook(&s, h), "");
    phround(&s, 60*1000);
    phasked(&s);
    phtook(&s, h);
    phanswer(&s, s.asked, "{\"ok\":0,\"err\":\"it isn't shared\"}");
    expect(t, "srvseen.no", phtook(&s, h), "{\"end\":\"unshared\",\"text\":\"it isn't shared\"}\n");

    // Nothing to say
    ServeTest q = servetest(t);
    c = phask(&q, "/stream", phlist);
    phtook(&q, c);
    phround(&q, 19900);
    expect(t, "srvbeat.before", phtook(&q, c), "");
    phround(&q, 200);
    expect(t, "srvbeat", phtook(&q, c), "\n");
    c->queued = 1;
    phround(&q, 20000);
    expect(t, "srvbeat.unread", phtook(&q, c), "");
    c->queued = 0;
    phround(&q, 20000);
    expect(t, "srvbeat.again", phtook(&q, c), "\n");
    mailpost(q.sv->in, CONN_EOF, q.conns, {}, 1);
    phround(&q);
    expect(t, "srvstream.eof", istr(&q.perm, c->closed), "1");
    expect(t, "srvstream.eof.streams", istr(&q.perm, q.sv->news.streams), "0");
}

// A client that speaks HTTP/1.0, as a proxy may, is given no chunks: its
// reply ends with the connection.
static void test_srvold(Test *t)
{
    for (i32 old = 0; old < 2; old++) {
        ServeTest s   = servetest(t);
        Str       req = phrequest(&s, "/stream", phlist);
        req.data[find(req, "HTTP/1.1") + 7] = (u8)(old ? '0' : '1');
        Conn *c   = phdial(&s, req);
        Str   got = phtook(&s, c);
        expect(t, "srvold.hello", got.len>11 ? takehead(got, 11) : got, "200 {\"hello");
        expect(t, "srvold.chunks", istr(&s.perm, c->chunks), old ? "0" : "1");
        s.sv->want.serial++;
        s.sv->want.quit = 1;
        phround(&s);
        expect(t, "srvold.end", phtook(&s, c),
               "{\"end\":\"closing\",\"text\":\"Prospero is closing\"}\n");
        expect(t, "srvold.ends", istr(&s.perm, c->shut), "1");
    }
}

// A phone that falls behind, and one whose engine's words got lost.
static void test_srvbehind(Test *t)
{
    ServeTest s = servetest(t);
    Str text = R"({"sid":"S","seq":1,"a":1}
{"sid":"S","seq":2,"a":2}
{"sid":"S","seq":3,"a":3}
)";
    phlog(&s, phsid, text);
    Conn *c = phopen(&s, phwatch, 1);
    phtook(&s, c);
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":1}\n");
    expect(t, "srvbehind.live", phtook(&s, c), "{\"ev\":\"delta\",\"n\":1}\n");
    c->queued = SRV_FULL + 1;
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":2}\n");
    phlogged(&s, phsid, 2);
    mailpost(s.sv->in, PHONES_LIST, 0, "{\"sessions\":[]}\n", 1);
    phround(&s);
    expect(t, "srvbehind.full", phtook(&s, c), "");
    c->queued = SRV_FULL/2 + 1;
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":3}\n");
    expect(t, "srvbehind.waits", phtook(&s, c), "{\"sessions\":[]}\n");
    expect(t, "srvbehind.asks", phasked(&s), "");
    expect(t, "srvbehind.soon", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now), "25000");
    c->queued = SRV_FULL/2;
    phround(&s);
    expect(t, "srvbehind.log", phtook(&s, c), "{\"sid\":\"S\",\"seq\":2,\"a\":2}\n");
    expect(t, "srvbehind.state", phasked(&s),
           R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1})");
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":4}\n");
    phlogged(&s, phsid, 3);
    expect(t, "srvbehind.asked", phtook(&s, c), "");
    mailpost(s.sv->in, PHONES_REPLY, (u64)s.asked,
             R"({"ok":1,"top":"20261227-222558-5e86","lastseq":3})", 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked, "{\"ev\":\"snapshot\"}\n", 1);
    phround(&s);
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":5}\n");
    expect(t, "srvbehind.whole", phtook(&s, c), R"({"sid":"S","seq":3,"a":3}
{"ev":"snapshot"}
{"ev":"delta","n":5}
)");

    // Behind at a durable record: that alone waits for it
    c->queued = SRV_FULL/2 + 1;
    phlog(&s, phsid, concat(&s.perm, text, "{\"sid\":\"S\",\"seq\":4}\n{\"sid\":\"S\",\"seq\":5}\n"));
    phlogged(&s, phsid, 4);
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":6}\n");
    expect(t, "srvbehind.log.waits", phtook(&s, c), "");
    c->queued = 0;
    phround(&s, 25);
    expect(t, "srvbehind.log.then", phtook(&s, c), "{\"sid\":\"S\",\"seq\":4}\n");
    phasked(&s);

    // Behind again as the engine answers
    c->queued = SRV_FULL/2 + 1;
    mailpost(s.sv->in, PHONES_REPLY, (u64)s.asked,
             R"({"ok":1,"top":"20261227-222558-5e86","lastseq":5})", 1);
    mailpost(s.sv->in, PHONES_STATE, (u64)s.asked, "{\"ev\":\"snapshot\"}\n", 1);
    phround(&s);
    expect(t, "srvbehind.twice", concat(&s.perm, phtook(&s, c), phasked(&s)), "");
    c->queued = 0;
    phround(&s, 25);
    expect(t, "srvbehind.twice.log", phtook(&s, c), "{\"sid\":\"S\",\"seq\":5}\n");
    expect(t, "srvbehind.twice.asks", phasked(&s),
           R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1})");
    phanswer(&s, s.asked, R"({"ok":1,"top":"20261227-222558-5e86","lastseq":5})");
    expect(t, "srvbehind.twice.none", phtook(&s, c), "");

    // Too much for the mailbox: whatever was lost comes anew
    phlog(&s, phsid, concat(&s.perm, text, "{\"sid\":\"S\",\"seq\":4}\n{\"sid\":\"S\",\"seq\":5}\n"
                                           "{\"sid\":\"S\",\"seq\":6}\n"));
    Conn *w = phask(&s, "/stream", phwatch);
    phasked(&s);
    i64 first = s.asked;
    u32 list  = s.sv->news.list;
    mailpost(s.sv->in, PHONES_LIVE, hash(phsid), phfill(&s.perm, (iz)300<<10), 0);
    mailpost(s.sv->in, PHONES_REPLY, (u64)first,
             R"({"ok":1,"top":"20261227-222558-5e86","lastseq":6})", 0);
    mailpost(s.engine, 1, 0, phfill(&s.perm, (iz)40<<10), 1);
    phround(&s);
    mailtake(s.engine);  // too busy to be asked: a moment later
    expect(t, "srvlost.busy", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now), "25000");
    phround(&s, 25);
    expect(t, "srvlost.asks", phasked(&s),
           R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1}|{"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1})");
    expect(t, "srvlost.list", istr(&s.perm, s.sv->news.list - list), "1");
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":7}\n");
    expect(t, "srvlost.waits", concat(&s.perm, phtook(&s, c), phtook(&s, w)), "");
    phanswer(&s, s.asked-1, R"({"ok":1,"top":"20261227-222558-5e86","lastseq":6})");
    phanswer(&s, s.asked, R"({"ok":1,"top":"20261227-222558-5e86","lastseq":6})");
    expect(t, "srvlost.log", phtook(&s, c), "{\"sid\":\"S\",\"seq\":6}\n");
    expect(t, "srvlost.new", istr(&s.perm, phlines(phtook(&s, w))), "8");  // hello, open and 6

    // The engine can't be asked now: again soon
    c->queued = SRV_FULL + 1;
    phlive(&s, phsid, "{\"ev\":\"delta\",\"n\":8}\n");
    c->queued = 0;
    mailpost(s.engine, 1, 0, phfill(&s.perm, (iz)40<<10), 1);
    phround(&s, 25);
    mailtake(s.engine);
    expect(t, "srvbehind.busy", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now), "25000");
    phround(&s, 25);
    expect(t, "srvbehind.busy.asks", phasked(&s),
           R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1,"state":1})");
}

// A damaged log, whose valid lines alone go out, as a replay has them,
// whatever the phone has of it.
static void test_srvlog(Test *t)
{
    ServeTest s = servetest(t);
    Buf big(&s.perm, (iz)700<<10);
    print(&big, "{\"sid\":\"S\",\"seq\":9,\"text\":\"");
    for (i32 i = 0; i < 600<<10; i++) {
        putbyte(&big, 'x');
    }
    print(&big, "\"}\n");
    Str parts[] = {
        "{\"sid\":\"S\",\"seq\":1,\"ev\":\"session\"}\n",
        "{\"sid\":\"S\",\"seq\":2,\"ev\":\"us\n",                 // torn, then written again
        "{\"sid\":\"S\",\"seq\":2,\"ev\":\"user\"}\n",
        "\n",
        "{\"sid\":\"S\",\"seq\":2,\"ev\":\"twice\"}\n",
        "{\"sid\":\"S\",\"seq\":1,\"ev\":\"back\"}\n",
        "{\"sid\":\"20261227-222558-5e87\",\"seq\":3,\"ev\":\"another's\"}\n",
        "{\"seq\":4,\"ev\":\"other order\",\"sid\":\"S\"}\n",
        "{\"sid\":\"S\",\"seq\":99999999999999,\"ev\":\"far\"}\n",
        "{\"sid\":\"S\",\"ev\":\"no seq\"}\n",
        "garbage\n",
        "{\"sid\":\"S\",\"seq\":7,\"ev\":\"a gap\"}\n",
        finish(&big),
        "{\"sid\":\"S\",\"seq\":10,\"ev\":\"no event of ours\"}\r\n",
        "{\"sid\":\"S\",\"seq\":11,\"ev\":\"whole\"}\n",
        "{\"sid\":\"S\",\"seq\":12,\"ev\":\"to come",
    };
    Buf all(&s.perm, (iz)1<<20);
    for (iz i = 0; i < countof(parts); i++) {
        print(&all, parts[i]);
    }
    phlog(&s, phsid, finish(&all));
    for (i64 from = 0; from <= 11; from++) {
        Arena  keep = s.perm;
        Replay want = logreplay(s.os, &s.perm, s.scratch, concat(&s.perm, concat(&s.perm,
                                "/st/sessions/", phsid), "/events.jsonl"), phsid, from, (iz)1<<30);
        Buf w(&s.perm, (iz)1<<20);
        for (iz i = 0; i < want.lines.len; i++) {
            print(&w, want.lines[i]);
        }
        Buf b(&s.perm, 128);
        print(&b, "{\"sid\":\"");
        print(&b, phsid);
        print(&b, "\",\"seq\":");
        print(&b, from);
        print(&b, "}");
        Conn *c      = phopen(&s, finish(&b), 11);
        Str   status = {};
        Str   got    = phbody(&s, c, &status);
        iz    at     = find(got, "{\"open\"");
        got = cuthead(got, at);
        got = cuthead(got, find(got, "\n")+1);
        expect(t, concat(&s.perm, "srvlog.from.", istr(&s.perm, from)),
               istr(&s.perm, got==finish(&w)), "1");
        expect(t, "srvlog.len", istr(&s.perm, got.len), istr(&s.perm, w.len));
        mailpost(s.sv->in, CONN_EOF, s.conns, {}, 1);
        phround(&s);
        expect(t, "srvlog.closed", istr(&s.perm, c->closed), "1");
        s.perm = keep;
    }

    // One line at a time, as they are written, and a line too long to
    // be read at all is left out
    ServeTest q = servetest(t);
    os_release(q.os, q.sv->scratch);
    q.sv->scratch = os_reserve(q.os, (iz)2<<20);
    Str head = R"({"sid":"S","seq":1}
{"sid":"S","seq":2,"text":")";
    Buf l(&q.perm, (iz)4<<20);
    print(&l, head);
    for (i32 i = 0; i < 3<<20; i++) {
        putbyte(&l, 'y');
    }
    print(&l, "\"}\n{\"sid\":\"S\",\"seq\":3}\n");
    phlog(&q, phsid, finish(&l));
    Conn *c = phopen(&q, phwatch, 1);
    Str   got = phtook(&q, c);
    expect(t, "srvlog.long.before", cuthead(got, find(got, "{\"sid\":\"S\",\"seq\":1}")),
           "{\"sid\":\"S\",\"seq\":1}\n");
    phlogged(&q, phsid, 2);
    phlogged(&q, phsid, 3);
    expect(t, "srvlog.long.after", phtook(&q, c), "{\"sid\":\"S\",\"seq\":3}\n");

    // One that couldn't be written, and the next, which is there before
    // the engine says so
    phlog(&q, phsid, concat(&q.perm, finish(&l), "{\"sid\":\"S\",\"seq\":5}\n"));
    phlogged(&q, phsid, 4);
    phlive(&q, phsid, "{\"ev\":\"delta\"}\n");
    expect(t, "srvlog.early", phtook(&q, c), "{\"ev\":\"delta\"}\n");
    phlogged(&q, phsid, 5);
    expect(t, "srvlog.early.then", phtook(&q, c), "{\"sid\":\"S\",\"seq\":5}\n");

    // Shorter than the engine says, and gone
    phlogged(&q, phsid, 6);
    expect(t, "srvlog.short", phtook(&q, c), "");
    phlive(&q, phsid, "{\"ev\":\"delta\"}\n");
    expect(t, "srvlog.short.live", phtook(&q, c), "{\"ev\":\"delta\"}\n");
    os_remove(q.os, q.scratch, concat(&q.perm, concat(&q.perm, "/st/sessions/", phsid),
                                      "/events.jsonl"));
    phlogged(&q, phsid, 7);
    expect(t, "srvlog.gone", istr(&q.perm, c->closed), "1");
}

// What waits too long, and for how long.
static void test_srvtimes(Test *t)
{
    Str cancel = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    static struct {
        Str name;
        Str path;   // whose request comes but for its last byte
        i64 ms;
        Str want;
    } const cuts[] = {
        {"nothing", {},      10000, ""},
        {"do",      "/do",   30000, R"(408 {"err":"the request took too long"})"},
        {"pair",    "/pair", 10000, R"(408 {"err":"the request took too long"})"},
    };
    for (iz i = 0; i < countof(cuts); i++) {
        ServeTest s = servetest(t);
        PhoneWant *w = &s.sv->want;
        w->pair   = 1;
        w->pairby = s.os->now + 120*(i64)SEC;
        copybytes(w->code, cfgsha256(&s.perm, "CODE").data, countof(w->code));
        Str  name = concat(&s.perm, "srvtimes.", cuts[i].name);
        Str  path = cuts[i].path;
        b32  pair = path == "/pair";
        b32  own  = path == "/do";
        Str  req  = own || pair ? phrequest(&s, path, cancel, pair ? Str("CODE") : Str("own"))
                                : Str("GET / HT.");
        Conn *c   = phdial(&s, cuttail(req, 1));
        expect(t, name, phtook(&s, c), "");
        expect(t, name, istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now),
               istr(&s.perm, own ? (i64)SEC : cuts[i].ms*MS));
        phround(&s, cuts[i].ms-100);
        expect(t, name, phtook(&s, c), "");
        expect(t, name, istr(&s.perm, c->closed), "0");
        phround(&s, 200);
        expect(t, name, phtook(&s, c), cuts[i].want);
        expect(t, name, istr(&s.perm, c->closed), cuts[i].want.len ? Str("0") : Str("1"));
        expect(t, name, phasked(&s), "");
    }

    // Answered: its peer reads that, and closes, within reason
    ServeTest s = servetest(t);
    Conn *c = phask(&s, "/x", "{}");
    expect(t, "srvends", phtook(&s, c), R"(404 {"err":"no such request"})");
    phround(&s, 4900);
    expect(t, "srvends.open", istr(&s.perm, c->closed), "0");
    phround(&s, 200);
    expect(t, "srvends.closed", istr(&s.perm, c->closed), "1");
    s.stalls = 1;
    c = phask(&s, "/x", "{}");
    phround(&s, 30000);
    c->queued--;
    phround(&s);
    phround(&s, 59900);
    expect(t, "srvends.reads", istr(&s.perm, c->closed), "0");
    phround(&s, 200);
    expect(t, "srvends.reads.no", istr(&s.perm, c->closed), "1");
    c = phask(&s, "/x", "{}");
    mailpost(s.sv->in, CONN_EOF, s.conns, {}, 1);
    phround(&s);
    expect(t, "srvends.eof.unread", istr(&s.perm, c->closed), "0");
    c->queued = 0;
    phround(&s);
    expect(t, "srvends.eof", istr(&s.perm, c->closed), "1");
    s.stalls = 0;

    // One that sends no more still gets its answer; one cut short doesn't
    c = phask(&s, "/do", cancel);
    phasked(&s);
    mailpost(s.sv->in, CONN_EOF, s.conns, {}, 1);
    phround(&s, 1000);
    expect(t, "srvhalf.waits", istr(&s.perm, c->closed), "0");
    mailpost(s.sv->in, PHONES_REPLY, (u64)s.asked, "{\"ok\":1}", 1);
    phround(&s);
    expect(t, "srvhalf.answer", phtook(&s, c), R"(200 {"ok":1})");
    c = phdial(&s, cuttail(phrequest(&s, "/do", cancel), 1));
    mailpost(s.sv->in, CONN_EOF, s.conns, {}, 1);
    phround(&s);
    expect(t, "srvhalf.cut", istr(&s.perm, c->closed), "1");
    expect(t, "srvhalf.cut.asks", phasked(&s), "");

    // A stream whose phone takes nothing of it for a minute
    s.stalls = 1;
    c = phask(&s, "/stream", phlist);
    phround(&s, 59000);
    c->queued--;
    phround(&s);
    phround(&s, 59000);
    expect(t, "srvstuck.moves", istr(&s.perm, c->closed), "0");
    phround(&s, 1000);
    expect(t, "srvstuck", istr(&s.perm, c->closed), "1");
    s.stalls = 0;

    // Broken as it is written to
    c = phask(&s, "/stream", phlist);
    c->broken = 1;
    phround(&s, 20000);
    expect(t, "srvbroken", istr(&s.perm, c->closed), "1");
    phround(&s, 6000);
    expect(t, "srvidle", srvnext(s.sv, s.os->now)==I64MAX ? Str("nothing") : Str("a time"),
           "nothing");
}

// Who gets a place, and who has to go.
static void test_srvplaces(Test *t)
{
    ServeTest s = servetest(t);
    Conn *c[SRV_CONNS+1] = {};
    for (i32 i = 0; i < SRV_NEW; i++) {
        c[i] = phdial(&s, {});
    }
    expect(t, "srvplaces.all", istr(&s.perm, c[0]->closed), "0");
    Conn *d = phdial(&s, {});
    expect(t, "srvplaces.oldest", istr(&s.perm, c[0]->closed), "1");
    expect(t, "srvplaces.next", istr(&s.perm, c[1]->closed), "0");
    expect(t, "srvplaces.new", istr(&s.perm, d->closed), "0");

    // Phones have all of them: one without a key makes room, if any
    ServeTest q      = servetest(t);
    Str       cancel = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    Str       keys[SRV_CONNS/SRV_EACH + 1];
    for (iz i = 0; i < countof(keys); i++) {
        keys[i] = phoneadd(&q.sv->files, &q.perm, q.scratch, "Other").key;
    }
    for (i32 i = 0; i < SRV_CONNS; i++) {
        c[i] = i==7 ? phdial(&q, {}) : phask(&q, "/do", cancel, keys[i/SRV_EACH]);
        phasked(&q);
    }
    d = phask(&q, "/do", cancel);
    expect(t, "srvplaces.full", istr(&q.perm, c[7]->closed), "1");
    phasked(&q);
    phanswer(&q, q.asked, "{\"ok\":1}");
    expect(t, "srvplaces.full.new", phtook(&q, d), R"(200 {"ok":1})");
    Conn *e = phask(&q, "/do", cancel);
    expect(t, "srvplaces.keys", istr(&q.perm, e->closed), "1");
    i32 closed = 0;
    for (i32 i = 0; i < SRV_CONNS; i++) {
        closed += c[i]->closed;
    }
    expect(t, "srvplaces.keys.others", istr(&q.perm, closed), "1");
    expect(t, "srvplaces.keys.asks", phasked(&q), "");
}

// A phone's requests get few places, and its oldest makes room, but none
// of its streams do, nor another phone's requests.
static void test_srveach(Test *t)
{
    ServeTest s      = servetest(t);
    Str       cancel = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    Str       key    = phoneadd(&s.sv->files, &s.perm, s.scratch, "Two").key;
    Conn     *st     = phask(&s, "/stream", phlist);
    Conn     *other  = phask(&s, "/do", cancel, key);
    Conn     *blank  = phdial(&s, {});
    Conn     *c[SRV_EACH+2];
    for (i32 i = 0; i < SRV_EACH; i++) {
        c[i] = phask(&s, "/do", cancel);
    }
    phasked(&s);
    expect(t, "srveach.all", istr(&s.perm, c[0]->closed), "0");
    Str last = phrequest(&s, "/do", cancel);
    Conn *d = phdial(&s, takehead(last, last.len - cancel.len - 6));
    expect(t, "srveach.head", istr(&s.perm, c[0]->closed), "0");
    c[SRV_EACH] = phask(&s, "/do", cancel);
    expect(t, "srveach.oldest", istr(&s.perm, c[0]->closed), "1");
    expect(t, "srveach.next", istr(&s.perm, c[1]->closed), "0");
    expect(t, "srveach.asks", phasked(&s), R"({"cmd":"cancel","sid":"S","phone":"Pixel"})");
    phanswer(&s, s.asked, "{\"ok\":1}");
    expect(t, "srveach.new", phtook(&s, c[SRV_EACH]), R"(200 {"ok":1})");
    expect(t, "srveach.stream", istr(&s.perm, st->closed), "0");
    expect(t, "srveach.other", istr(&s.perm, other->closed), "0");
    expect(t, "srveach.blank", istr(&s.perm, blank->closed + d->closed), "0");

    // One that is a stream now is out of the count
    Conn *two = phask(&s, "/stream", phlist);
    expect(t, "srveach.stream.new", istr(&s.perm, c[1]->closed), "1");
    c[SRV_EACH+1] = phask(&s, "/do", cancel);
    expect(t, "srveach.stream.room", istr(&s.perm, c[2]->closed + two->closed), "0");
}

// Unpaired while it is connected.
static void test_srvunpaired(Test *t)
{
    ServeTest s = servetest(t);
    Conn *c = phask(&s, "/stream", phlist);
    Conn *d = phask(&s, "/do", "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}");
    PhoneNew two = phoneadd(&s.sv->files, &s.perm, s.scratch, "Two");
    Conn *e = phask(&s, "/stream", phlist, two.key);
    phtook(&s, c);
    phtook(&s, e);
    phasked(&s);
    Str id = {};
    phround(&s, 1000);
    expect(t, "srvunpaired.revoke", phonechange(&s.sv->files, &s.perm, s.scratch, "Pixel", 0, &id),
           "");
    phround(&s, 900);
    expect(t, "srvunpaired.soon", phtook(&s, c), "");
    phround(&s, 100);
    expect(t, "srvunpaired", phtook(&s, c),
           "{\"end\":\"unpaired\",\"text\":\"this device is no longer paired\"}\n");
    expect(t, "srvunpaired.do", istr(&s.perm, d->closed), "1");
    expect(t, "srvunpaired.other", phtook(&s, e), "");
    phanswer(&s, s.asked, "{\"ok\":1}");
    expect(t, "srvunpaired.late", phtook(&s, d), "");
    c = phask(&s, "/stream", phlist);
    expect(t, "srvunpaired.key", phtook(&s, c),
           R"(401 {"err":"this device isn't paired with this computer"})");

    // Between a request's head and its end
    Str cancel = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    PhoneNew three = phoneadd(&s.sv->files, &s.perm, s.scratch, "Three");
    Str whole = phrequest(&s, "/do", cancel, three.key);
    phasked(&s);
    c = phdial(&s, cuttail(whole, 4));
    phonechange(&s.sv->files, &s.perm, s.scratch, "Three", 0, &id);
    mailpost(s.sv->in, CONN_DATA, s.conns, cuthead(whole, whole.len-4), 1);
    phround(&s);
    expect(t, "srvunpaired.between", phtook(&s, c),
           R"(401 {"err":"this device isn't paired with this computer"})");
    expect(t, "srvunpaired.between.asks", phasked(&s), "");

    // Not so for a moment in which that can't be told
    s.os->failreads = 1;
    c = phask(&s, "/stream", phlist, two.key);
    expect(t, "srvunpaired.fault", phtook(&s, c),
           R"(503 {"err":"this computer can't read its mobile devices now: try again"})");
    s.os->failreads = 0;

    // Here, it is told at once
    expect(t, "srvunpaired.two", phonechange(&s.sv->files, &s.perm, s.scratch, "Two", 0, &id), "");
    s.sv->want.serial++;
    s.sv->want.look++;
    phround(&s);
    expect(t, "srvunpaired.at.once", phtook(&s, e),
           "{\"end\":\"unpaired\",\"text\":\"this device is no longer paired\"}\n");
}

static void test_srvpair(Test *t)
{
    ServeTest s = servetest(t);
    PhoneWant *w = &s.sv->want;
    Str no   = R"(403 {"err":"this code is no longer valid: show a new one at the computer"})";
    Str name = "{\"name\":\"New\"}";
    expect(t, "srvpair.none", phtook(&s, phask(&s, "/pair", name, "CODE")), no);
    w->serial++;
    w->pair   = 1;
    w->pairby = s.os->now + 120*(i64)SEC;
    copybytes(w->code, cfgsha256(&s.perm, "CODE").data, countof(w->code));
    expect(t, "srvpair.other", phtook(&s, phask(&s, "/pair", name, "CODF")), no);
    expect(t, "srvpair.nokey", phtook(&s, phask(&s, "/pair", name, "")), no);
    expect(t, "srvpair.sum", phtook(&s, phask(&s, "/pair", name, {w->code, countof(w->code)})), no);
    expect(t, "srvpair.do", phtook(&s, phask(&s, "/do", name, "CODE")),
           R"(401 {"err":"this device isn't paired with this computer"})");
    expect(t, "srvpair.long", phtook(&s, phask(&s, "/pair", phfill(&s.perm, SRV_PAIR+1), "CODE")),
           R"(413 {"err":"the request is too long"})");

    // Two come with it, and one is paired
    Str   req = phrequest(&s, "/pair", name, "CODE");
    Conn *a   = phdial(&s, cuttail(req, 1));
    Conn *b   = phdial(&s, cuttail(req, 1));
    expect(t, "srvpair.wait", concat(&s.perm, phtook(&s, a), phtook(&s, b)), "");
    mailpost(s.sv->in, CONN_DATA, s.conns-1, "}", 1);
    mailpost(s.sv->in, CONN_DATA, s.conns, "}", 1);
    phround(&s);
    Str got = phtook(&s, a);
    Str key = jsonstr(jsonget(jsonparse(&s.perm, cuthead(got, 4)).root, "key"));
    expect(t, "srvpair.key", phonebykey(&s.sv->files, &s.perm, key).name, "New");
    expect(t, "srvpair.reply", got, concat(&s.perm, concat(&s.perm, "200 {\"key\":\"", key),
                                           "\",\"name\":\"New\"}"));
    expect(t, "srvpair.twice", phtook(&s, b), no);
    expect(t, "srvpair.again", phtook(&s, phask(&s, "/pair", name, "CODE")), no);
    expect(t, "srvpair.news", istr(&s.perm, s.sv->news.pair), "1");
    expect(t, "srvpair.news.name", {s.sv->news.paired, s.sv->news.pairedlen}, "New");
    expect(t, "srvpair.phones", phnames(&s.sv->files, &s.perm), "New|Pixel");

    // The next one, until its time is up
    w->serial++;
    w->pair++;
    w->pairby = s.os->now + 120*(i64)SEC;
    phround(&s, 119999);
    a = phask(&s, "/pair", name, "CODE");
    expect(t, "srvpair.next", takehead(phtook(&s, a), 4), "200 ");
    w->serial++;
    w->pair++;
    w->pairby = s.os->now + 120*(i64)SEC;
    phround(&s, 120000);
    expect(t, "srvpair.late", phtook(&s, phask(&s, "/pair", name, "CODE")), no);

    // It can't be kept: the code is good still
    w->serial++;
    w->pair++;
    w->pairby = s.os->now + 120*(i64)SEC;
    iz lock = os_lockfile(s.os, s.scratch, "/st/phones/lock");
    expect(t, "srvpair.locked", phtook(&s, phask(&s, "/pair", name, "CODE")),
           R"(500 {"err":"can't write to phones/ in the state directory"})");
    os_unlockfile(s.os, lock);
    expect(t, "srvpair.unlocked", takehead(phtook(&s, phask(&s, "/pair", "{}", "CODE")), 4), "200 ");
    expect(t, "srvpair.noname", {s.sv->news.paired, s.sv->news.pairedlen}, "Mobile");
}

// How the server stands with its port, as the engine hears of it.
static Str phstate(ServeTest *s)
{
    PhoneNews *n = &s->sv->news;
    Str names[] = {"off", "on", "failed", "ours", "taken"};
    Buf b(&s->perm, 256);
    print(&b, names[n->state]);
    putbyte(&b, ' ');
    print(&b, (i64)s->os->listening);
    if (n->whylen) {
        putbyte(&b, ' ');
        print(&b, Str{n->why, n->whylen});
    }
    return finish(&b);
}

static void test_srvlisten(Test *t)
{
    ServeTest  s    = servetest(t);
    PhoneWant *w    = &s.sv->want;
    Str        lock = "/st/phones/8731.lock";
    s.os->portbusy = 1;
    phround(&s);
    expect(t, "srvlisten.first", phstate(&s), "off 0");
    expect(t, "srvlisten.first.next", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now), "200000");
    w->serial++;
    phround(&s, 100);
    expect(t, "srvlisten.first.anew", concat(&s.perm, phstate(&s),
           s.sv->news.heard==w->serial ? Str(" heard") : Str(" not heard")), "off 0 not heard");
    expect(t, "srvlisten.first.still", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now), "100000");
    phround(&s, 100);
    expect(t, "srvlisten.taken", phstate(&s), "taken 0");
    expect(t, "srvlisten.taken.heard", istr(&s.perm, s.sv->news.heard), istr(&s.perm, w->serial));
    expect(t, "srvlisten.taken.port", istr(&s.perm, s.sv->news.port), "8731");
    expect(t, "srvlisten.taken.next", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now),
           "5000000");

    // Told once, and again as another reason has it, twice in a row. One
    // that has the lock has the port, or is about to, or was just there
    expect(t, "srvlisten.taken.lock", istr(&s.perm, os_lockheld(s.os, s.scratch, lock)), "0");
    u32    told = s.sv->news.serial;
    VFile *mark = vfind(s.os, "/st/phones/taken", 0);
    i64    made = mark ? mark->mtime : 0;
    expect(t, "srvlisten.taken.mark", istr(&s.perm, os_time(s.os)-made), "0");
    phround(&s, 5000);
    expect(t, "srvlisten.told.once", istr(&s.perm, s.sv->news.serial-told), "0");
    iz other = os_lockfile(s.os, s.scratch, lock);
    phround(&s, 5000);
    expect(t, "srvlisten.ours.once", phstate(&s), "taken 0");
    phround(&s, 200);
    expect(t, "srvlisten.ours", phstate(&s), "ours 0");
    expect(t, "srvlisten.told.again", istr(&s.perm, s.sv->news.serial-told), "1");
    expect(t, "srvlisten.ours.next", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now),
           "1000000");
    s.os->portbusy = 0;
    phround(&s, 1000);
    expect(t, "srvlisten.ours.free", phstate(&s), "ours 0");
    s.os->portbusy = 1;
    os_unlockfile(s.os, other);
    phround(&s, 1000);
    expect(t, "srvlisten.let.go", phstate(&s), "ours 0");
    expect(t, "srvlisten.let.go.next", istr(&s.perm, srvnext(s.sv, s.os->now) - s.os->now),
           "200000");
    phround(&s, 200);
    expect(t, "srvlisten.taken.again", phstate(&s), "taken 0");
    mark = vfind(s.os, "/st/phones/taken", 0);
    expect(t, "srvlisten.taken.again.mark", istr(&s.perm, mark ? os_time(s.os)-mark->mtime : -1), "0");
    s.os->portbusy  = 0;
    s.os->portfault = 1;
    phround(&s, 5000);
    phround(&s, 200);
    expect(t, "srvlisten.failed", phstate(&s), "failed 0 not supported in tests");
    s.os->portfault = 0;
    phround(&s, 4900);
    expect(t, "srvlisten.waits", phstate(&s), "failed 0 not supported in tests");

    phround(&s, 100);
    expect(t, "srvlisten.on", phstate(&s), "on 8731");
    expect(t, "srvlisten.locked", istr(&s.perm, os_lockheld(s.os, s.scratch, lock)), "1");
    expect(t, "srvlisten.nothing", srvnext(s.sv, s.os->now)==I64MAX ? Str("nothing") :
           Str("a time"), "nothing");

    // What is wanted anew is tried at once, and told of at once if it
    // failed before
    s.os->portbusy = 1;
    w->serial++;
    w->port = 9000;
    phround(&s);
    expect(t, "srvlisten.port.taken", phstate(&s), "off 0");
    expect(t, "srvlisten.port.lock", istr(&s.perm, os_lockheld(s.os, s.scratch, lock)), "0");
    phround(&s, 200);
    expect(t, "srvlisten.port.told", phstate(&s), "taken 0");
    w->serial++;
    phround(&s);
    expect(t, "srvlisten.port.anew", concat(&s.perm, phstate(&s),
           s.sv->news.heard==w->serial ? Str(" heard") : Str(" not heard")), "taken 0 heard");
    s.os->portbusy = 0;
    w->serial++;
    phround(&s);
    expect(t, "srvlisten.port.freed", phstate(&s), "on 9000");

    // Elsewhere, and nowhere. A stream goes on at the port that it has,
    // whose lock stays with it
    Conn *c = phask(&s, "/stream", phlist);
    phtook(&s, c);
    iz left = s.os->portlock;
    s.os->portstays = 1;
    w->serial++;
    w->port = 8731;
    phround(&s);
    s.os->portstays = 0;
    expect(t, "srvlisten.port", phstate(&s), "on 8731");
    expect(t, "srvlisten.port.stream", phtook(&s, c), "");
    expect(t, "srvlisten.port.stream.lock",
           istr(&s.perm, os_lockheld(s.os, s.scratch, "/st/phones/9000.lock")), "1");

    // Back there before that stream is over, which is then in the way
    Conn *o = phask(&s, "/stream", phlist);
    phtook(&s, o);
    s.os->portbusy = 1;
    w->serial++;
    w->port = 9000;
    phround(&s);
    expect(t, "srvlisten.back", phstate(&s), "off 0");
    expect(t, "srvlisten.back.stream", istr(&s.perm, 10*c->closed + o->closed), "10");
    os_unlockfile(s.os, left);
    s.os->portbusy = 0;
    phround(&s, 200);
    expect(t, "srvlisten.back.on", phstate(&s), "on 9000");
    w->serial++;
    w->port = 8731;
    phround(&s);
    expect(t, "srvlisten.back.again", concat(&s.perm, phstate(&s), o->closed ? Str(" closed") :
           Str("")), "on 8731");
    c = o;

    // Without a url nobody is served, and it listens all the same
    iz urllen = w->urllen;
    w->serial++;
    w->urllen = 0;
    phround(&s);
    expect(t, "srvlisten.no.url", phstate(&s), "on 8731");
    expect(t, "srvlisten.no.url.stream", phtook(&s, c),
           "{\"end\":\"off\",\"text\":\"mobile access is switched off at the computer\"}\n");
    expect(t, "srvlisten.no.url.ask", phtook(&s, phask(&s, "/stream", phlist)),
           "503 {\"err\":\"mobile access is switched off at the computer\"}");
    w->serial++;
    w->urllen = urllen;
    phround(&s);
    c = phask(&s, "/stream", phlist);
    expect(t, "srvlisten.url.stream", takehead(phtook(&s, c), 4), "200 ");
    PhoneNew gone = phoneadd(&s.sv->files, &s.perm, s.scratch, "Gone");
    PhoneNew kept = s.phone;
    s.phone = gone;
    Conn *g = phask(&s, "/stream", phlist);
    phtook(&s, g);
    s.phone = kept;
    os_remove(s.os, s.scratch, phonepath(&s.sv->files, &s.perm, gone.phone.id, ".json"));
    w->serial++;
    w->listen = 0;
    phround(&s);
    expect(t, "srvlisten.off", phstate(&s), "off 0");
    expect(t, "srvlisten.off.lock", istr(&s.perm, os_lockheld(s.os, s.scratch, lock)), "0");
    expect(t, "srvlisten.off.stream", phtook(&s, c),
           "{\"end\":\"off\",\"text\":\"mobile access is switched off at the computer\"}\n");
    expect(t, "srvlisten.off.unpaired", phtook(&s, g),
           "{\"end\":\"unpaired\",\"text\":\"this device is no longer paired\"}\n");
    w->serial++;
    w->listen = 1;
    phround(&s);
    expect(t, "srvlisten.again", phstate(&s), "on 8731");

    // To the very end
    c = phask(&s, "/stream", phlist);
    phtook(&s, c);
    w->serial++;
    w->quit = 1;
    phround(&s);
    expect(t, "srvlisten.quit", istr(&s.perm, s.over), "1");
    expect(t, "srvlisten.quit.port", istr(&s.perm, s.os->listening), "8731");
    expect(t, "srvlisten.quit.stream", phtook(&s, c),
           "{\"end\":\"closing\",\"text\":\"Prospero is closing\"}\n");
    i64 now = s.os->now;
    srvquit(s.sv);
    expect(t, "srvlisten.quit.waits", istr(&s.perm, (s.os->now-now)/1000), "500");
    expect(t, "srvlisten.quit.closed", istr(&s.perm, c->closed), "1");
    expect(t, "srvlisten.quit.free", istr(&s.perm, s.os->listening), "0");
    expect(t, "srvlisten.quit.lock", istr(&s.perm, os_lockheld(s.os, s.scratch, lock)), "0");
}

// An engine for the server, both by hand.
struct PortTest {
    ServeTest s;
    Engine   *e;
    Phones   *ph;
};

// The user changes the settings.
static void ptconf(PortTest *p, Str ini)
{
    os_write(p->s.os, p->s.scratch, "/r/h.ini", ini);
    p->e->cfg       = newconfig(p->s.os, &p->s.perm, p->s.scratch, "/r/h.ini", 0);
    p->e->ini       = p->e->cfg->ini;
    p->ph->cfgread = 0;
}

static PortTest porttest(Test *t)
{
    PortTest r = {};
    r.s = servetest(t);
    Arena  *a = &r.s.perm;
    Engine *e = alloc<Engine>(a);
    e->os       = r.s.os;
    e->perm     = carve(a, 1<<16);
    e->statedir = "/st";
    e->minute   = 60*SEC;
    e->in       = r.s.engine;
    e->out      = newmailbox(a, (iz)64<<10, 0, 0);
    e->phones   = newphones(e);
    e->stays    = 1;
    e->phones->sv = r.s.sv;
    r.s.sv->want = {};
    r.e  = e;
    r.ph = e->phones;
    ptconf(&r, "[mobile]\nurl = https://mac.ts.net/\n");
    return r;
}

// What the engine does, and then the server, some ms later.
static void ptick(PortTest *p, i64 ms = 0)
{
    p->s.os->now += ms*1000;
    phonestick(p->e, p->s.scratch);
    phround(&p->s);
}

static void ptcmd(PortTest *p, i64 id, i32 cmd, Str args)
{
    Arena a = p->s.scratch;
    Json *j = jsonparse(&a, args).root;
    cmdphones(p->e, a, id, cmd, j);
}

// What the frontends have got since: replies by their id, with a code as
// CODE, which is kept, and news of the phones.
static Str ptgot(PortTest *p, Str *code = 0)
{
    Buf  b(&p->s.perm, 1024);
    Mail m = mailtake(p->e->out);
    for (Record r; (r = mailnext(&m)).ok;) {
        Arena a = p->s.scratch;
        Json *j = jsonparse(&a, r.data).root;
        print(&b, b.len ? Str(", ") : Str());
        if (jsonget(j, "id")->type == JSON_MISSING) {
            Str paired = jsonstr(jsonget(j, "paired"));
            print(&b, jsonstr(jsonget(j, "ev")));
            print(&b, paired.len ? Str(" ") : Str());
            print(&b, paired);
            continue;
        }
        print(&b, jsonint(jsonget(j, "id"), 0));
        print(&b, jsonint(jsonget(j, "ok"), 0) ? Str(" ok") : Str(" no: "));
        print(&b, jsonstr(jsonget(j, "err")));
        Str got = jsonstr(jsonget(j, "code"));
        if (got.len) {
            print(&b, jsonstr(jsonget(j, "url"))==concat(&a, "https://mac.ts.net/#", got) ?
                      Str(" CODE") : Str(" another address"));
        }
        if (got.len && code) {
            *code = clone(&p->s.perm, got);
        }
    }
    return finish(&b);
}

// The port is Prospero's while there is a url, or a phone is paired,
// whether anything is shared or not.
static void test_phonesport(Test *t)
{
    PortTest p = porttest(t);
    Arena   *a = &p.s.perm;
    auto shut  = [&]() { return istr(a, phonesport(p.e, p.s.scratch)); };  // to commands
    expect(t, "phonesport.starts", istr(a, phonesnext(p.e)), "0");
    ptick(&p);
    expect(t, "phonesport.starts.held", phstate(&p.s), "on 8731");
    expect(t, "phonesport.next", istr(a, phonesnext(p.e)-p.s.os->now), "60000000");
    ptcmd(&p, 3, CMD_PHONEREVOKE, R"({"which":"pixel"})");
    ptick(&p);
    ptick(&p);
    expect(t, "phonesport.revoked", phstate(&p.s), "on 8731");
    expect(t, "phonesport.revoked.reply", ptgot(&p), "phones, 3 ok, phones");
    expect(t, "phonesport.revoked.shut", shut(), "8731");
    ptconf(&p, "[mobile]\nport = 9000\n");
    ptick(&p);
    ptick(&p);
    expect(t, "phonesport.nothing", phstate(&p.s), "off 0");
    expect(t, "phonesport.nothing.next", phonesnext(p.e)==I64MAX ? Str("never") : Str("a time"),
           "never");
    expect(t, "phonesport.nothing.shut", shut(), "0");

    // Sharing alone takes no port: nobody could come
    shareset(p.e, phsid, os_time(p.s.os));
    phonesshares(p.e, {});
    ptick(&p);
    ptick(&p);
    expect(t, "phonesport.shared", phstate(&p.s), "off 0");

    // Another process pairs one
    PhoneNew n = phoneadd(&p.ph->files, a, p.s.scratch, "S22");
    expect(t, "phonesport.elsewhere.shut", shut(), "9000");
    ptconf(&p, "[mobile]\nurl = https://mac.ts.net/\n");
    ptick(&p);
    expect(t, "phonesport.elsewhere", phstate(&p.s), "on 8731");
    ptgot(&p);
    expect(t, "phonesport.why.none", phoneswhy(p.ph, a, 0), "");

    // The url is mistyped, then taken out: who is paired is so still
    ptconf(&p, "[mobile]\nurl = https//mac.ts.net/\n");
    ptick(&p);
    ptick(&p);
    expect(t, "phonesport.bad.url", phstate(&p.s), "on 8731");
    Str why = "[mobile] url gives no address for mobile devices, so none is served, but "
              "Prospero has port 8731 for as long as one is paired";
    expect(t, "phonesport.bad.url.why", phoneswhy(p.ph, a, 0), why);
    ptconf(&p, "");
    ptick(&p);
    ptick(&p);
    expect(t, "phonesport.no.url", phstate(&p.s), "on 8731");
    expect(t, "phonesport.no.url.why", phoneswhy(p.ph, a, 0), why);
    expect(t, "phonesport.no.url.next", istr(a, phonesnext(p.e)-p.s.os->now), "60000000");
    Str path = phonepath(&p.ph->files, a, n.phone.id, ".json");
    os_remove(p.s.os, p.s.scratch, path);
    ptick(&p, 59*1000);
    expect(t, "phonesport.elsewhere.gone.not.yet", phstate(&p.s), "on 8731");
    ptick(&p, 1000);
    expect(t, "phonesport.elsewhere.gone", phstate(&p.s), "off 0");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonesport.idle", phonesnext(p.e)==I64MAX ? Str("never") : Str("a time"), "never");
    ptconf(&p, "[mobile]\nurl = https://mac.ts.net\nport = 9000\n");
    ptick(&p);
    expect(t, "phonesport.no.phone", phstate(&p.s), "on 9000");
    expect(t, "phonesport.no.phone.next", istr(a, phonesnext(p.e)-p.s.os->now), "60000000");

    // Whatever may be a phone counts, and nothing else there does
    os_write(p.s.os, *a, "/st/phones/lock", "");
    os_write(p.s.os, *a, "/st/phones/8731.lock", "");
    os_write(p.s.os, *a, "/st/phones/0123456789abcdef.seen", "5");
    os_write(p.s.os, *a, "/st/phones/0123456789abcdef.json.tmp", "{}");
    expect(t, "phonesany.none", istr(a, phonesany(&p.ph->files, *a)), "0");
    os_write(p.s.os, *a, "/st/phones/0123456789abcdef.json", "not JSON");
    expect(t, "phonesany.broken", istr(a, phonesany(&p.ph->files, *a)), "1");
    os_remove(p.s.os, *a, "/st/phones/0123456789abcdef.json");
    vfind(p.s.os, "/st/phones", 1)->shut = 1;
    expect(t, "phonesany.shut", istr(a, phonesany(&p.ph->files, *a)), "1");
    PhoneFiles no = phonefiles(p.s.os, a, "/nowhere");
    expect(t, "phonesany.nowhere", istr(a, phonesany(&no, *a)), "0");
}

// What phones tells: which of them another program may know the key of,
// since when, and the first words of why.
static Str ptknown(PortTest *p)
{
    Arena *a = &p->s.perm;
    Buf    b(a, 256);
    ptcmd(p, 99, CMD_PHONES, "{}");
    Mail m = mailtake(p->e->out);
    for (Record r; (r = mailnext(&m)).ok;) {
        Json *j   = jsonparse(a, r.data).root;
        Str   why = jsonstr(jsonget(j, "why"));
        if (jsonget(j, "phones")->type != JSON_ARRAY) {
            continue;  // news of them
        }
        for (Json *k = jsonget(j, "phones")->child; k; k = k->next) {
            i64 at = jsonint(jsonget(k, "taken"), 0);
            print(&b, jsonstr(jsonget(k, "name")));
            print(&b, at ? Str(" since ") : Str());
            print(&b, at ? istr(a, at) : Str());
            print(&b, ", ");
        }
        print(&b, why.len ? takehead(why, find(why, " port")) : Str("nothing"));
    }
    return finish(&b);
}

// A phone whose key another program may know is told of until it is
// unpaired, also once that program is gone.
static void test_phonestaken(Test *t)
{
    PortTest p = porttest(t);
    Arena   *a = &p.s.perm;
    ptick(&p);
    expect(t, "phonestaken.none", ptknown(&p), "Pixel, nothing");
    p.s.sv->port     = 0;  // as if it had listened elsewhere
    p.s.os->now      = (i64)1700000000000*1000;
    p.s.os->portbusy = 1;
    p.ph->want.serial++;
    p.ph->given = 0;
    ptick(&p);
    ptick(&p, 100);
    expect(t, "phonestaken.not.yet", istr(a, phonestaken(&p.ph->files, *a)), "0");
    ptick(&p, 100);  // it is noted before it is news, but not as if it were over
    expect(t, "phonestaken.noted", ptknown(&p), "Pixel since 1700000000200, nothing");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonestaken.now", ptknown(&p), "Pixel since 1700000000200, another program has");

    // Where it is gone, that is still so, but not of phones paired since
    p.s.os->portbusy = 0;
    ptick(&p, 5000);
    phonestick(p.e, p.s.scratch);
    expect(t, "phonestaken.on", phstate(&p.s), "on 8731");
    PhoneNew kept = phoneadd(&p.ph->files, a, p.s.scratch, "S22");
    expect(t, "phonestaken.since", ptknown(&p),
           "Pixel since 1700000000200, S22, another program had the mobile");
    Str id = {};
    phonechange(&p.ph->files, a, p.s.scratch, "Pixel", 0, &id);
    expect(t, "phonestaken.over", ptknown(&p), "S22, nothing");
    expect(t, "phonestaken.kept", istr(a, kept.phone.id.len), istr(a, PHONE_IDLEN));

    // It is told of once for as long as it lasts, and not where nobody
    // is paired
    phonechange(&p.ph->files, a, p.s.scratch, "S22", 0, &id);
    VFile *mark = vfind(p.s.os, "/st/phones/taken", 0);
    i64    made = mark->mtime;
    p.s.os->portbusy = 1;
    p.ph->want.port  = 9000;
    p.ph->given      = 0;
    ptick(&p);
    ptick(&p, 200);
    expect(t, "phonestaken.nobody", concat(a, phstate(&p.s), mark->mtime==made ? Str("") :
           Str(" marked")), "taken 0");
}

// There is no code for a phone before the port is Prospero's.
static void test_phonespair(Test *t)
{
    PortTest p    = porttest(t);
    Arena   *a    = &p.s.perm;
    Str      code = {};
    phonechange(&p.ph->files, a, p.s.scratch, "Pixel", 0, &code);

    // Another program has the port
    p.s.os->portbusy = 1;
    ptcmd(&p, 5, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.waits", ptgot(&p), "");
    phround(&p.s, 200);
    ptick(&p);
    expect(t, "phonespair.taken", ptgot(&p),
           "phones, 5 no: another program has port 8731 of this computer: one that the agent "
           "started, perhaps, or a Prospero with another state directory");
    ptick(&p);
    expect(t, "phonespair.taken.off", concat(a, phstate(&p.s), p.ph->want.pair ? Str(" a code") :
           Str(" no code")), "taken 0 no code");
    p.s.os->portbusy = 0;
    ptgot(&p);

    // It comes once the server listens, and that is told before
    ptcmd(&p, 6, CMD_PHONEPAIR, "{}");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.not.yet", ptgot(&p), "");
    phround(&p.s);
    expect(t, "phonespair.held", phstate(&p.s), "on 8731");
    expect(t, "phonespair.no.code", takehead(phtook(&p.s, phask(&p.s, "/pair", "{}", "")), 4),
           "403 ");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.code", ptgot(&p, &code), "phones, phones, 6 ok CODE");
    // The phone comes before the server had a look at what is wanted
    Conn *c = phask(&p.s, "/pair", R"({"name":"S22"})", code);
    expect(t, "phonespair.paired", takehead(phtook(&p.s, c), 4), "200 ");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.told", ptgot(&p), "phones S22");
    expect(t, "phonespair.over", istr(a, p.ph->pairby), "0");
    ptick(&p, 130*1000);
    expect(t, "phonespair.stays", phstate(&p.s), "on 8731");
    p.s.os->portbusy = 1;  // where it listens already, it has to do nothing
    ptcmd(&p, 7, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.at.once", ptgot(&p), "phones, 7 ok CODE");
    ptick(&p, 119*1000);
    expect(t, "phonespair.good", ptgot(&p), "");
    ptick(&p, 1000);
    expect(t, "phonespair.expired", ptgot(&p), "phones");
    p.s.os->portbusy = 0;

    // One is asked for at a time, and none is owed a reply twice
    ptcmd(&p, 8, CMD_PHONEPAIR, "{}");
    ptcmd(&p, 9, CMD_PHONEPAIR, "{\"on\":1}");
    expect(t, "phonespair.another", ptgot(&p), "8 no: another code was asked for since");
    ptcmd(&p, 10, CMD_PHONEPAIR, "{\"on\":0}");
    expect(t, "phonespair.called.off", ptgot(&p), "9 no: the pairing was called off, phones, 10 ok");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.none", ptgot(&p), "");

    // The server may be pairing a phone as that is called off, the url
    // gone, so it goes on listening until it knows, and then for the phone
    Str pixel = {};
    phonechange(&p.ph->files, a, p.s.scratch, "S22", 0, &pixel);
    p.ph->lookat = 0;
    ptcmd(&p, 17, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    ptcmd(&p, 18, CMD_PHONEPAIR, "{\"on\":0}");
    ptconf(&p, "");
    phonestick(p.e, p.s.scratch);
    PhoneWant *w = &p.s.sv->want;
    expect(t, "phonespair.off", istr(a, w->pairby), "0");
    expect(t, "phonespair.off.listens", istr(a, w->listen), "1");
    PhoneNew late = phoneadd(&p.ph->files, a, p.s.scratch, "Late");
    p.s.sv->say.pair++;
    phround(&p.s);
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.off.late", phstate(&p.s), "on 8731");
    phonechange(&p.ph->files, a, p.s.scratch, late.phone.id, 0, &pixel);
    ptconf(&p, "[mobile]\nurl = https://mac.ts.net\n");
    ptcmd(&p, 19, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    ptcmd(&p, 20, CMD_PHONEPAIR, "{\"on\":0}");
    ptconf(&p, "");
    ptick(&p);
    expect(t, "phonespair.off.none.not.yet", phstate(&p.s), "on 8731");
    ptick(&p);
    expect(t, "phonespair.off.none", phstate(&p.s), "off 0");

    // A phone's key may be with whoever had the port first
    p = porttest(t);
    a = &p.s.perm;
    p.s.os->portbusy = 1;
    ptick(&p);
    ptick(&p, 200);
    ptcmd(&p, 11, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.may.know", ptgot(&p),
           "phones, 11 no: another program has port 8731 of this computer: one that the agent "
           "started, perhaps, or a Prospero with another state directory. It gets "
           "what a mobile device sends, its key too, and may leave a page of its own in the "
           "device's browser. Unpair each device that was used meanwhile, now. Once the program "
           "is gone, clear what that device's browser stored for the address, and pair it again");
    iz lock = os_lockfile(p.s.os, p.s.scratch, "/st/phones/8731.lock");
    ptick(&p, 5000);
    ptick(&p, 200);
    ptick(&p);
    ptgot(&p);
    ptcmd(&p, 12, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.ours", ptgot(&p),
           "12 no: another Prospero has port 8731 of this computer: mobile devices are paired "
           "there, if it has a [mobile] url");
    os_unlockfile(p.s.os, lock);
    p.s.os->portbusy  = 0;
    p.s.os->portfault = 1;
    ptcmd(&p, 13, CMD_PHONEPAIR, "{}");
    ptick(&p);
    ptick(&p);
    expect(t, "phonespair.fault.not.yet", ptgot(&p), "");  // as it may be over
    ptick(&p, 200);
    ptick(&p);
    expect(t, "phonespair.fault", ptgot(&p),
           "phones, 13 no: can't listen on port 8731 of this computer: not supported in tests");
    p.s.os->portfault = 0;

    // The server doesn't come to it, the address goes, or all ends
    ptcmd(&p, 14, CMD_PHONEPAIR, "{}");
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.by", istr(a, phonesnext(p.e)-p.s.os->now), "5000000");
    p.s.os->now += 4999*1000;
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.by.not.yet", ptgot(&p), "");
    p.s.os->now += 1000;
    phonestick(p.e, p.s.scratch);
    expect(t, "phonespair.no.answer", ptgot(&p),
           "14 no: the mobile server doesn't answer: try again");
    ptcmd(&p, 15, CMD_PHONEPAIR, "{}");
    p.ph->want.urllen = 0;
    ptick(&p);
    expect(t, "phonespair.no.url", ptgot(&p), "phones, 15 no: set [mobile] url or listen first, the "
           "address at which mobile devices reach this computer");
    p.ph->cfgread = 0;
    ptick(&p);
    expect(t, "phonespair.url.again", phstate(&p.s), "on 8731");
    ptgot(&p);
    ptcmd(&p, 16, CMD_PHONEPAIR, "{}");
    p.e->quitting = 1;
    phonesclosing(p.e, p.s.scratch);
    expect(t, "phonespair.closing", ptgot(&p), "16 no: the engine is stopping");
    ptick(&p, 10*1000);
    expect(t, "phonespair.closing.held", phstate(&p.s), "on 8731");
    p.ph->broken = 1;
    expect(t, "phonespair.broken", phoneswhy(p.ph, a, 0), "out of memory for the mobile server");
}

// The phones get a record from the log if that has it, synced or not, and
// else as it is: never both, which would show it twice.
static void test_srvlogged(Test *t)
{
    ServeTest s = servetest(t);
    phlog(&s, phsid, "{\"sid\":\"S\",\"seq\":1,\"ts\":5,\"ev\":\"session\",\"cwd\":\"/r\"}\n");
    phopen(&s, phwatch, 1);
    Engine *e = alloc<Engine>(&s.perm);
    e->os       = s.os;
    e->perm     = carve(&s.perm, 1<<16);
    e->statedir = "/st";
    e->minute   = 60*SEC;
    e->out      = newmailbox(&s.perm, (iz)64<<10, 0, 0);
    e->phones   = alloc<Phones>(&s.perm);
    e->stays    = 1;
    e->phones->sv = s.sv;
    shareset(e, phsid, os_time(s.os));
    Session *x = alloc<Session>(&s.perm);
    x->e    = e;
    x->sid  = phsid;
    x->perm = carve(&s.perm, 1<<16);
    x->log  = logopen(s.os, &x->perm, s.scratch, "/st/sessions/20261227-222558-5e86/events.jsonl",
                      phsid, LOG_MAX);
    expect(t, "srvlogged.open", istr(&s.perm, x->log.ok), "1");
    mailtake(s.sv->in);
    struct { Str what; b32 failsync; b32 failwrites; i32 ev; Str want; } cases[] = {
        {"in the log",  0, 0, EV_TURNEND, "logged 2 "},
        {"not synced",  1, 0, EV_TURNEND, "logged 3 "},
        {"not written", 0, 1, EV_TURNEND, "live "},
        {"none of it",  0, 0, EV_DELTA,   "live "},
        {"again",       0, 0, EV_TURNEND, "logged 4 "},
    };
    for (iz i = 0; i < countof(cases); i++) {
        s.os->failsync   = cases[i].failsync;
        s.os->failwrites = cases[i].failwrites;
        s.os->writes     = 0;
        Buf   b(&s.perm, 256);
        EvOut w = sbegin(x, &b, cases[i].ev);
        ssend(x, &w);
        Buf  got(&s.perm, 256);
        Mail m = mailtake(s.sv->in);
        for (Record r; (r = mailnext(&m)).ok;) {
            i64 seq = 0;
            if (r.type == PHONES_LOGGED) {
                copybytes(&seq, r.data.data, sizeof(seq));
                print(&got, "logged ");
                print(&got, seq);
                print(&got, " ");
            } else {
                print(&got, r.type==PHONES_LIVE ? Str("live ") : Str("? "));
            }
        }
        expect(t, concat(&s.perm, "srvlogged: ", cases[i].what), finish(&got), cases[i].want);
    }
    s.os->failsync = s.os->failwrites = 0;
}

// The engine stops, and refuses what comes from then on: that it closes
// is what the phones hear, not that nothing is shared.
static void test_srvclosing(Test *t)
{
    ServeTest s    = servetest(t);
    PhoneWant *w   = &s.sv->want;
    Str        no  = "{\"ok\":0,\"err\":\"the engine is stopping\"}";
    Str        bye = R"(503 {"err":"Prospero is closing"})";
    phlog(&s, phsid, "{\"sid\":\"S\",\"seq\":1}\n");
    Conn *list = phask(&s, "/stream", phlist);
    Conn *live = phopen(&s, phwatch, 1);
    Conn *seen = phopen(&s, phwatch, 1);
    phround(&s, 61*1000);  // each says that it is open still
    phasked(&s);
    i64 seenid = s.asked;
    phtook(&s, list);
    phtook(&s, live);
    phtook(&s, seen);

    // Asked for before, and answered as it stops
    Str   ask    = "{\"do\":\"cancel\",\"sid\":\"20261227-222558-5e86\"}";
    Conn *done   = phask(&s, "/do", ask);
    phasked(&s);
    i64   doneid = s.asked;
    Conn *late   = phask(&s, "/do", ask);
    phasked(&s);
    i64   lateid = s.asked;
    Conn *open   = phask(&s, "/stream", phwatch);
    phasked(&s);
    i64   openid = s.asked;
    Conn *file   = phask(&s, "/file", R"({"sid":"20261227-222558-5e86","name":"img/1.png"})");
    phasked(&s);
    i64   fileid = s.asked;
    Str   whole  = phrequest(&s, "/do", ask);
    Conn *half   = phdial(&s, cuttail(whole, 9));
    u64   halfid = s.conns;
    Conn *last   = phask(&s, "/do", ask);
    phasked(&s);
    i64   lastid = s.asked;
    w->serial++;
    w->closing = 1;
    mailpost(s.sv->in, PHONES_REPLY, (u64)doneid, "{\"ok\":1}", 1);
    mailpost(s.sv->in, PHONES_REPLY, (u64)lateid, no, 1);
    mailpost(s.sv->in, PHONES_REPLY, (u64)openid, "{\"ok\":1,\"top\":\"x\",\"lastseq\":1}", 1);
    mailpost(s.sv->in, PHONES_REPLY, (u64)fileid, no, 1);
    mailpost(s.sv->in, PHONES_REPLY, (u64)seenid, no, 1);
    srvround(s.sv);
    expect(t, "srvclosing.done", phtook(&s, done), R"(200 {"ok":1})");
    expect(t, "srvclosing.refused", phtook(&s, late), bye);
    expect(t, "srvclosing.stream", phtook(&s, open), bye);
    expect(t, "srvclosing.file", phtook(&s, file), bye);
    Str end = "{\"end\":\"closing\",\"text\":\"Prospero is closing\"}\n";
    expect(t, "srvclosing.seen", phtook(&s, seen), end);
    expect(t, "srvclosing.ends", concat(&s.perm, phtook(&s, live), phtook(&s, list)),
           concat(&s.perm, end, end));
    expect(t, "srvclosing.over", istr(&s.perm, s.over), "0");

    // It listens still, or another program could have the port while
    // commands may run, and refuses what comes, with a key or without
    phround(&s, 10*1000);
    expect(t, "srvclosing.port", phstate(&s), "on 8731");
    expect(t, "srvclosing.stream.new", phtook(&s, phask(&s, "/stream", phlist)), bye);
    expect(t, "srvclosing.do.new", phtook(&s, phask(&s, "/do", ask)), bye);
    expect(t, "srvclosing.pair.new", phtook(&s, phask(&s, "/pair", "{}", "x")), bye);
    mailpost(s.sv->in, CONN_DATA, halfid, cuthead(whole, whole.len-9), 1);
    phround(&s);
    phasked(&s);
    phanswer(&s, s.asked, no);
    expect(t, "srvclosing.half", phtook(&s, half), bye);

    // One done just before the end is still told
    mailpost(s.sv->in, PHONES_REPLY, (u64)lastid, "{\"ok\":1}", 1);
    w->serial++;
    w->quit = 1;
    b32 over = srvheed(s.sv, newarena(s.sv->scratch));
    // Each peer closes its connection, having read the end
    for (u64 i = 1; i <= s.conns; i++) {
        mailpost(s.sv->in, CONN_EOF, i, {}, 1);
    }
    i64 now = s.os->now;
    srvquit(s.sv);
    expect(t, "srvclosing.at.once", istr(&s.perm, s.os->now-now), "0");
    expect(t, "srvclosing.last", phtook(&s, last), R"(200 {"ok":1})");
    expect(t, "srvclosing.closed", istr(&s.perm, over && last->closed && list->closed), "1");
}

// An image as its phone takes it, and what is none.
static void test_srvfile(Test *t)
{
    ServeTest s   = servetest(t);
    Str       dir = concat(&s.perm, "/st/sessions/", phsid);
    Buf       png(&s.perm, (iz)1<<20);
    print(&png, "\x89PNG\r\n\x1a\n");
    for (i32 i = 0; i < 600*1000; i++) {
        putbyte(&png, (u8)(i*7 + i/251));
    }
    os_mkdirs(s.os, s.scratch, dir);
    os_mkdirs(s.os, s.scratch, concat(&s.perm, dir, "/img"));
    os_write(s.os, s.scratch, concat(&s.perm, dir, "/img/1.png"), finish(&png));
    os_write(s.os, s.scratch, concat(&s.perm, dir, "/img/2.jpg"), "\xff\xd8\xff.");
    os_write(s.os, s.scratch, concat(&s.perm, dir, "/img/3.png"), "GIF89a");
    os_write(s.os, s.scratch, concat(&s.perm, dir, "/img/4.png"), "\x89PNG");
    os_write(s.os, s.scratch, concat(&s.perm, dir, "/events.jsonl"), "\xff\xd8\xff.");
    static struct {
        Str name;
        Str want;
    } const names[] = {
        {"img/2.jpg", "200 \xff\xd8\xff."},
        {"img/3.png", R"(404 {"err":"no such image in the session"})"},
        {"img/4.png", R"(404 {"err":"no such image in the session"})"},
        {"img/5.png", R"(404 {"err":"no such image in the session"})"},
        {"events.jsonl", R"(404 {"err":"no such image in the session"})"},
        {"", R"(404 {"err":"no such image in the session"})"},
    };
    for (iz i = 0; i < countof(names); i++) {
        Buf b(&s.perm, 128);
        print(&b, R"({"sid":"20261227-222558-5e86","name":")");
        print(&b, names[i].name);
        print(&b, "\"}");
        Conn *c = phask(&s, "/file", finish(&b));
        if (phasked(&s).len) {
            phanswer(&s, s.asked, "{\"ok\":1}");
        }
        expect(t, concat(&s.perm, "srvfile.", names[i].name), phtook(&s, c), names[i].want);
        phround(&s, 6000);
    }

    Str   first = R"({"sid":"20261227-222558-5e86","name":"img/1.png"})";
    Conn *c     = phask(&s, "/file", first);
    expect(t, "srvfile.asks", phasked(&s), R"({"cmd":"share","sid":"S","phone":"Pixel","seen":1})");
    phanswer(&s, s.asked, "{\"ok\":0,\"err\":\"it isn't shared\"}");
    expect(t, "srvfile.no", phtook(&s, c), R"(403 {"err":"it isn't shared"})");
    c = phask(&s, "/file", first);
    phasked(&s);
    c->stalls = 1;
    phanswer(&s, s.asked, "{\"ok\":1}");
    iz got = c->out.len;
    expect(t, "srvfile.some", istr(&s.perm, got>SRV_FULL/2 && got<=SRV_FULL/2+SRV_CHUNK+1024), "1");
    phround(&s, 25);
    expect(t, "srvfile.waits", istr(&s.perm, c->out.len), istr(&s.perm, got));
    c->queued = 0;
    phround(&s, 25);
    c->queued = 0;
    phround(&s, 25);
    Str all  = finish(&c->out);
    Str body = cuthead(all, find(all, "\r\n\r\n")+4);
    expect(t, "srvfile.whole", istr(&s.perm, body==finish(&png)), "1");
    expect(t, "srvfile.ends", istr(&s.perm, c->shut), "1");
    expect(t, "srvfile.type", istr(&s.perm, find(all, "Content-Type: image/png\r\n")>0), "1");
}

static void test_phoneserve(Test *t)
{
    test_srvdo(t);
    test_srvstream(t);
    test_srvold(t);
    test_srvbehind(t);
    test_srvlog(t);
    test_srvtimes(t);
    test_srvplaces(t);
    test_srveach(t);
    test_srvunpaired(t);
    test_srvpair(t);
    test_srvlisten(t);
    test_phonesport(t);
    test_phonestaken(t);
    test_phonespair(t);
    test_srvlogged(t);
    test_srvclosing(t);
    test_srvfile(t);
}
