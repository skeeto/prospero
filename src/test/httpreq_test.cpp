// HTTP request tests: what is taken and what refused, a request coming in
// pieces, and which hosts and pages are the server's own

// A request as read, or "more", or the status it is refused with.
static Str hrrender(Arena *a, HttpAsk r)
{
    if (r.state != HTTPREQ_OK) {
        return r.state==HTTPREQ_MORE ? Str("more") : istr(a, r.status);
    }
    Buf b(a, 256);
    print(&b, r.method);
    print(&b, " ");
    print(&b, r.target);
    struct {
        Str name;
        Str v;
    } parts[] = {
        {" host=", r.host}, {" origin=", r.origin}, {" proto=", r.proto}, {" key=", r.key},
        {" match=", r.match}, {" worker", r.worker ? Str("") : Str{}},
    };
    for (iz i = 0; i < countof(parts); i++) {
        if (parts[i].v.data) {
            print(&b, parts[i].name);
            print(&b, parts[i].v);
        }
    }
    if (r.length >= 0) {
        print(&b, " length=");
        print(&b, r.length);
    }
    print(&b, r.expect ? Str(" expect") : Str(""));
    print(&b, " body@");
    print(&b, (i64)r.head);
    return finish(&b);
}

// What would become of a request whose head never ends, with n bytes of
// one header.
static Str hrlong(Arena *a, iz n)
{
    Buf b(a, n+64);
    print(&b, "GET / HTTP/1.1\r\nHost: h\r\nX: ");
    for (iz i = 0; i < n; i++) {
        putbyte(&b, 'x');
    }
    return hrrender(a, httpreq(finish(&b)));
}

static void test_httpreq(Test *t)
{
    static struct {
        Str name;
        Str req;
        Str want;
    } const tests[] = {
        {"get", "GET / HTTP/1.1\r\nHost: h\r\n\r\n", "GET / host=h body@27"},
        {"post", "POST /do HTTP/1.1\r\nHost: mac.ts.net\r\nX-Prospero-Key: abc\r\n"
                 "Content-Length: 12\r\nOrigin: https://mac.ts.net\r\n\r\n",
         "POST /do host=mac.ts.net origin=https://mac.ts.net key=abc length=12 body@108"},
        {"old", "GET / HTTP/1.0\r\n\r\n", "GET / body@18"},
        {"oldhost", "GET / HTTP/1.0\r\nHost: h:80\r\n\r\n", "GET / host=h:80 body@30"},
        {"names", "POST / HTTP/1.1\r\nhOsT:h\r\ncontent-LENGTH:\t 7 \t\r\n\r\n",
         "POST / host=h length=7 body@49"},
        {"rest", "GET /a?b=c HTTP/1.1\r\nHost: h\r\nAccept: */*\r\nCookie: a=b; c=\"d\"\r\n"
                 "Tailscale-User-Name: J\xc3\xb6rg\r\n\r\nGET / HTTP/1.1\r\n",
         "GET /a?b=c host=h body@93"},
        {"proto", "GET / HTTP/1.1\r\nHost: h\r\nX-Forwarded-Proto: https\r\n"
                  "X-Forwarded-Proto: http\r\n\r\n", "GET / host=h proto=https body@78"},
        {"empty", "GET / HTTP/1.1\r\nHost:\r\nX-Prospero-Key: \r\n\r\n",
         "GET / host= key= body@43"},
        {"expect", "POST / HTTP/1.1\r\nHost: h\r\nExpect: 100-continue\r\n\r\n",
         "POST / host=h expect body@50"},
        {"expectwhat", "POST / HTTP/1.1\r\nHost: h\r\nExpect: tea\r\n\r\n", "417"},

        {"nothing", "", "more"},
        {"tls", "\x16\x03\x01", "400"},
        {"lower", "get / HTTP/1.1\r\n\r\n", "400"},
        {"blankfirst", "\r\nGET / HTTP/1.1\r\n\r\n", "400"},
        {"mixed", "GEt / HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"longverb", "ABCDEFGHIJKLMNOPQ / HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"nohost", "GET / HTTP/1.1\r\n\r\n", "400"},
        {"noversion", "GET /\r\n\r\n", "400"},
        {"notarget", "GET  HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"twospaces", "GET  / HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"whole", "GET http://h/ HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"star", "OPTIONS * HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"http2", "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", "400"},
        {"version", "GET / HTTP/1.2\r\nHost: h\r\n\r\n", "505"},
        {"notversion", "GET / HTML/1.1\r\nHost: h\r\n\r\n", "400"},
        {"trailing", "GET / HTTP/1.1 \r\nHost: h\r\n\r\n", "505"},
        {"targetbyte", "GET /\x80 HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"targettab", "GET /\t HTTP/1.1\r\nHost: h\r\n\r\n", "400"},
        {"bare", "GET / HTTP/1.1\nHost: h\n\n\r\n\r\n", "505"},
        {"barelf", "GET / HTTP/1.1\r\nHost: h\nX-Prospero-Key: k\r\n\r\n", "400"},
        {"barecr", "GET / HTTP/1.1\r\nHost: h\rX: y\r\n\r\n", "400"},
        {"nul", Str((u8 *)"GET / HTTP/1.1\r\nHost: h\r\nX: \0\r\n\r\n", 33), "400"},
        {"del", "GET / HTTP/1.1\r\nHost: h\r\nX: \x7f\r\n\r\n", "400"},
        {"folded", "GET / HTTP/1.1\r\nHost: h\r\n more\r\n\r\n", "400"},
        {"blankname", "GET / HTTP/1.1\r\nHost : h\r\n\r\n", "400"},
        {"blanklength", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length : 1\r\n\r\n", "400"},
        {"noname", "GET / HTTP/1.1\r\nHost: h\r\n: x\r\n\r\n", "400"},
        {"nocolon", "GET / HTTP/1.1\r\nHost: h\r\nthing\r\n\r\n", "400"},
        {"twohosts", "GET / HTTP/1.1\r\nHost: h\r\nHost: h\r\n\r\n", "400"},
        {"emptyhost", "GET / HTTP/1.1\r\nHost:\r\nHost: h\r\n\r\n", "400"},
        {"twoorigins", "GET / HTTP/1.1\r\nHost: h\r\nOrigin: a\r\nOrigin: b\r\n\r\n", "400"},
        {"twokeys", "GET / HTTP/1.1\r\nHost: h\r\nX-Prospero-Key: a\r\n"
                    "x-prospero-key: a\r\n\r\n", "400"},
        {"twolengths", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 1\r\n"
                       "Content-Length: 1\r\n\r\n", "400"},
        {"lengths", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 1, 1\r\n\r\n", "400"},
        {"signed", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: +1\r\n\r\n", "400"},
        {"negative", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: -1\r\n\r\n", "400"},
        {"nolength", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: \r\n\r\n", "400"},
        {"hexlength", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 0x1\r\n\r\n", "400"},
        {"toolong", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 1000000000000000\r\n\r\n",
         "400"},
        {"zero", "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: 0\r\n\r\n",
         "POST / host=h length=0 body@47"},
        {"page", "GET / HTTP/1.1\r\nHost: h\r\nif-none-match:  \"1-2\"\r\n"
                 "Service-Worker: script\r\n\r\n",
         "GET / host=h match=\"1-2\" worker body@74"},
        {"chunked", "POST / HTTP/1.1\r\nHost: h\r\nTransfer-Encoding: chunked\r\n\r\n", "501"},
    };
    for (iz i = 0; i < countof(tests); i++) {
        Arena a    = t->perm;
        Str   name = concat(&a, "httpreq.", tests[i].name);
        Str   req  = tests[i].req;
        expect(t, name, hrrender(&a, httpreq(req)), tests[i].want);

        // However it is cut, it is the same request once it is all there,
        // and nothing but refused before
        iz  end = find(req, "\r\n\r\n");
        Str bad = {};
        for (iz n = 0; n<req.len && !bad.data; n++) {
            Arena   b = a;
            HttpAsk r = httpreq(takehead(req, n));
            Str     s = hrrender(&b, r);
            b32     ok = n>=end+4 && end>=0 ? s==tests[i].want :
                         r.state==HTTPREQ_MORE || (r.state==HTTPREQ_BAD && s==tests[i].want);
            bad = ok ? Str{} : clone(&a, concat(&b, concat(&b, istr(&b, n), ": "), s));
        }
        expect(t, concat(&a, name, ".cut"), bad, "");
    }

    Arena a = t->perm;
    expect(t, "httpreq.head.fits", hrlong(&a, HTTPREQ_HEAD-29), "more");
    expect(t, "httpreq.head.full", hrlong(&a, HTTPREQ_HEAD-28), "431");
    expect(t, "httpreq.head.over", hrlong(&a, 2*HTTPREQ_HEAD), "431");
    for (iz over = 0; over < 2; over++) {
        Buf b(&a, 512);
        print(&b, "GET /");
        for (iz i = 1; i < HTTPREQ_TARGET+over; i++) {
            putbyte(&b, 'x');
        }
        print(&b, " HTTP/1.1\r\nHost: h\r\n\r\n");
        HttpAsk r = httpreq(finish(&b));
        expect(t, "httpreq.target", istr(&a, over ? r.status : (i64)r.target.len),
               over ? Str("414") : istr(&a, HTTPREQ_TARGET));
    }

    Buf h(&a, 512);
    httpreplyhead(&h, 200, "text/plain", 3);
    print(&h, "|");
    httpreplyhead(&h, 401, "application/json", HTTPREPLY_OPEN);
    print(&h, "|");
    httpreplyhead(&h, 200, "application/x-ndjson", HTTPREPLY_CHUNKS);
    expect(t, "httpreq.reply", finish(&h),
           "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 3\r\n"
           "Cache-Control: no-store, no-transform\r\nX-Accel-Buffering: no\r\n"
           "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
           "Connection: close\r\n\r\n|"
           "HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\n"
           "WWW-Authenticate: Prospero-Key\r\n"
           "Cache-Control: no-store, no-transform\r\nX-Accel-Buffering: no\r\n"
           "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
           "Connection: close\r\n\r\n|"
           "HTTP/1.1 200 OK\r\nContent-Type: application/x-ndjson\r\n"
           "Transfer-Encoding: chunked\r\n"
           "Cache-Control: no-store, no-transform\r\nX-Accel-Buffering: no\r\n"
           "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
           "Connection: close\r\n\r\n");
    expect(t, "httpreq.chunks", istr(&a, 10*httpreq("GET / HTTP/1.1\r\nHost: h\r\n\r\n").chunks +
           httpreq("GET / HTTP/1.0\r\n\r\n").chunks), "10");

    // The address in the settings
    static struct {
        Str url;
        Str want;  // host:port, or no
    } const urls[] = {
        {"https://mac.tail1234.ts.net", "mac.tail1234.ts.net:443"},
        {"https://mac.tail1234.ts.net/", "mac.tail1234.ts.net:443"},
        {"HTTPS://Home.example:8443", "Home.example:8443"},
        {"http://localhost:8731", "localhost:8731"},
        {"http://127.0.0.1:8731/", "127.0.0.1:8731"},
        {"http://[::1]:8731", "[::1]:8731"},
        {"https://192.168.1.20", "192.168.1.20:443"},
        {"http://192.168.1.20:8731", "192.168.1.20:8731"},
        {"http://mac.tail1234.ts.net", "mac.tail1234.ts.net:80"},
        {"http://localhost.evil.example", "localhost.evil.example:80"},
        {"https://home.example/prospero", "no"},
        {"https://home.example//", "no"},
        {"https://home.example?x", "no"},
        {"https://home.example/?x", "no"},
        {"https://home.example/#x", "no"},
        {"https://home.example#x", "no"},
        {"https://me@home.example", "no"},
        {"https://home example", "no"},
        {"https://home.example:", "no"},
        {"https://home.example:0", "no"},
        {"https://home.example:65536", "no"},
        {"https://", "no"},
        {"https://[::1", "no"},
        {"home.example", "no"},
        {"ftp://home.example", "no"},
        {"", "no"},
    };
    for (iz i = 0; i < countof(urls); i++) {
        Arena b = a;
        Url   u = phoneurl(urls[i].url);
        Buf   o(&b, 64);
        print(&o, u.host);
        print(&o, ":");
        print(&o, (i64)u.port);
        expect(t, concat(&b, "phoneurl.", urls[i].url), u.ok ? finish(&o) : Str("no"),
               urls[i].want);
    }

    // Which requests are to the server: by its host, and by the origin of
    // the page that sent it, if any
    static struct {
        Str url;
        Str host;
        Str origin;
        i32 want;
    } const asks[] = {
        {"https://mac.ts.net", "mac.ts.net",      {}, 0},
        {"https://mac.ts.net", "mac.ts.net",      "https://mac.ts.net", 0},
        {"https://mac.ts.net", "MAC.ts.net",      "https://Mac.ts.net", 0},
        {"https://mac.ts.net", "mac.ts.net:443",  "https://mac.ts.net:443", 0},
        {"https://mac.ts.net", "mac.ts.net:443",  "https://mac.ts.net", 0},
        {"https://mac.ts.net", "mac.ts.net:80",   {}, 421},
        {"https://mac.ts.net", "mac.ts.net:8731", {}, 421},
        {"https://mac.ts.net", "mac.ts.net.",     "https://mac.ts.net.", 421},
        {"https://mac.ts.net", "evil.example",    "https://evil.example", 421},
        {"https://mac.ts.net", "xmac.ts.net",     {}, 421},
        {"https://mac.ts.net", "mac.ts.net.evil", {}, 421},
        {"https://mac.ts.net", "",                {}, 421},
        {"https://mac.ts.net", {},                {}, 421},
        {"https://mac.ts.net", ":443",            {}, 421},
        {"https://mac.ts.net", "mac.ts.net:",     {}, 421},
        {"https://mac.ts.net", "mac.ts.net:4a3",  {}, 421},
        {"https://mac.ts.net", "mac.ts.net:0443", {}, 0},
        {"https://mac.ts.net", "mac.ts.net:00443", {}, 0},
        {"https://mac.ts.net", "mac.ts.net:000443", {}, 421},
        {"https://mac.ts.net", "mac.ts.net", "http://mac.ts.net", 403},  // not over https
        {"https://mac.ts.net", "mac.ts.net", "https://mac.ts.net:444", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://mac.ts.net.", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://evil.example", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://xmac.ts.net", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://mac.ts.net/", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://mac.ts.net/x", 403},
        {"https://mac.ts.net", "mac.ts.net", "mac.ts.net", 403},
        {"https://mac.ts.net", "mac.ts.net", "https://", 403},
        {"https://mac.ts.net", "mac.ts.net", "null", 403},
        {"https://mac.ts.net", "mac.ts.net", "", 403},

        // This computer's own names, whatever the port, as proxies ask
        {"https://mac.ts.net", "localhost:8731",  {}, 0},
        {"https://mac.ts.net", "localhost:8731",  "http://localhost:8731", 0},
        {"https://mac.ts.net", "127.0.0.1",       "https://mac.ts.net", 0},
        {"https://mac.ts.net", "[::1]:8731",      "http://[::1]:8731", 0},
        {"https://mac.ts.net", "[::1]x",          {}, 421},
        {"https://mac.ts.net", "[::1",            {}, 421},
        {"https://mac.ts.net", "127.0.0.1:8731",  "http://127.0.0.1:3000", 403},
        {"https://mac.ts.net", "localhost:8731",  "http://localhost:3000", 403},
        {"https://mac.ts.net", "127.0.0.1:8731",  "http://localhost:8731", 403},
        {"https://mac.ts.net", "127.0.0.1.evil.example", {}, 421},
        {"https://mac.ts.net", "localhost.evil.example", {}, 421},
        {"http://localhost:8731", "localhost:8731", "http://localhost:8731", 0},
        {"http://localhost:8731", "localhost:9000", "http://localhost:8731", 0},
        {"http://localhost:8731", "127.0.0.1:8731", "http://localhost:8732", 403},
        {"https://h.example:8443", "h.example:8443", "https://h.example:8443", 0},
        {"https://h.example:8443", "h.example",      {}, 421},
        {"https://h.example:8443", "h.example:8443", "https://h.example", 403},
    };
    for (iz i = 0; i < countof(asks); i++) {
        Arena   b = a;
        Url     u = phoneurl(asks[i].url);
        HttpAsk r = {};
        r.host    = asks[i].host;
        r.origin  = asks[i].origin;
        Buf name(&b, 256);
        print(&name, "httpnotours.");
        print(&name, asks[i].host);
        print(&name, " ");
        print(&name, asks[i].origin);
        expect(t, finish(&name), istr(&b, httpnotours(&r, &u)), istr(&b, asks[i].want));
    }

    // Where it listens for other computers, which come to it by address,
    // and never by a name that somebody else leads here
    static struct {
        Str host;
        Str origin;
        i32 want;
        i32 near;  // where it doesn't
    } const lans[] = {
        {"192.168.1.20:8731", {}, 0, 0},
        {"192.168.1.20:8731", "http://192.168.1.20:8731", 0, 0},
        {"10.0.0.7:8731",     {}, 0, 421},
        {"10.0.0.7:8731",     "http://10.0.0.7:8731", 0, 421},
        {"10.0.0.7:8731",     "http://10.0.0.7:80", 403, 421},
        {"10.0.0.7:8731",     "http://10.0.0.8:8731", 403, 421},
        {"10.0.0.7:8731",     "http://evil.example", 403, 421},
        {"10.0.0.7:8731",     "null", 403, 421},
        {"evil.example:8731", "http://evil.example:8731", 421, 421},
        {"10.0.0.7.evil.example", {}, 421, 421},
        {"10.0.0.256",        {}, 421, 421},
        {"10.0.7",            {}, 421, 421},
        {"167772167",         {}, 421, 421},
    };
    for (iz i = 0; i < countof(lans); i++) {
        Arena   b = a;
        Url     u = phoneurl("http://192.168.1.20:8731");
        HttpAsk r = {};
        r.host    = lans[i].host;
        r.origin  = lans[i].origin;
        Str name = concat(&b, concat(&b, "httpnotours.lan.", r.host), r.origin);
        expect(t, name, istr(&b, httpnotours(&r, &u, 1)), istr(&b, lans[i].want));
        expect(t, name, istr(&b, httpnotours(&r, &u)), istr(&b, lans[i].near));
    }

    // What the user's proxy took in without TLS
    static struct {
        Str url;
        Str proto;
        i32 want;
    } const protos[] = {
        {"https://mac.ts.net", {},           0},
        {"https://mac.ts.net", "",           0},
        {"https://mac.ts.net", "https",      0},
        {"https://mac.ts.net", "https, http", 0},
        {"https://mac.ts.net", "http",       403},
        {"https://mac.ts.net", "HTTP",       403},
        {"https://mac.ts.net", "http , https", 403},
        {"http://localhost:8731", "http",    0},
    };
    for (iz i = 0; i < countof(protos); i++) {
        Arena   b = a;
        Url     u = phoneurl(protos[i].url);
        HttpAsk r = {};
        r.host    = "localhost";
        r.proto   = protos[i].proto;
        expect(t, concat(&b, "httpnotours.proto.", protos[i].proto),
               istr(&b, httpnotours(&r, &u)), istr(&b, protos[i].want));
    }
}
