// The phones' page: which of its files a request names, and how the
// server hands them out

// A GET, with more headers, each after a CR LF.
static Conn *phget(ServeTest *s, Str path, Str more = {})
{
    Buf b(&s->perm, 256);
    print(&b, "GET ");
    print(&b, path);
    print(&b, " HTTP/1.1\r\nHost: mac.ts.net");
    print(&b, more);
    print(&b, "\r\n\r\n");
    return phdial(s, finish(&b));
}

static void test_phoneweb(Test *t)
{
    ServeTest s = servetest(t);
    Buf       big(&s.perm, (iz)2<<20);
    for (i32 i = 0; i < 1500*1000; i++) {
        putbyte(&big, (u8)(i*7 + i/251 + i%13*(i%17)));
    }
    ZipTestMember ms[] = {
        {"page/index.html", "<!DOCTYPE html>\n<p>aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa</p>", 1},
        {"page/icon.png", "\x89PNG", 0},
        {"page/prospero.wasm", finish(&big), 0},
        {"page/notes.txt", "none of the page's", 0},
        {"LICENSE.html", "nor this", 0},
    };
    Str zip = ziptest(&s.perm, ms, countof(ms));
    ZipMember html = zipfind(zip, ms[0].name);

    static struct {
        Str target;
        Str want;
    } const names[] = {
        {"/",                "text/html; charset=utf-8"},
        {"/index.html",      "text/html; charset=utf-8"},
        {"/?a=/icon.png",    "text/html; charset=utf-8"},
        {"/icon.png",        "image/png"},
        {"/icon.png?1",      "image/png"},
        {"/prospero.wasm",   "application/wasm"},
        {"/page.css",        ""},
        {"/notes.txt",       ""},
        {"/page/index.html", ""},
        {"/../LICENSE.html", ""},
        {"/..%2fLICENSE.html", ""},
        {"/LICENSE.html",    ""},
        {"//index.html",     ""},
        {"index.html",       ""},
        {"/.html",           ""},
        {"*",                ""},
        {"",                 ""},
        {"/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.html", ""},
    };
    for (iz i = 0; i < countof(names); i++) {
        PageFile f = pagefile(zip, names[i].target);
        expect(t, concat(&s.perm, "pagefile.", names[i].target), f.type, names[i].want);
        f = pagefile({}, names[i].target);
        expect(t, concat(&s.perm, "pagefile.none.", names[i].target), f.type, "");
    }

    // No page in this build
    Conn *c = phget(&s, "/");
    expect(t, "srvpage.none", phtook(&s, c),
           "404 Prospero is here, but this build has no page for mobile devices.\n");
    s.sv->page = zip;
    c = phget(&s, "/none.js");
    expect(t, "srvpage.other", phtook(&s, c), "404 There is no such page.\n");

    // Deflated in the zip: gzip's frame around that
    c = phget(&s, "/");
    Str all  = finish(&c->out);
    iz  end  = find(all, "\r\n\r\n") + 4;
    Buf want(&s.perm, 2048);
    print(&want, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: ");
    print(&want, (i64)html.data.len + 18);
    print(&want, "\r\nCache-Control: no-cache, no-transform\r\nX-Accel-Buffering: no\r\n"
                 "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
                 "Connection: close\r\nETag: ");
    PageFile f = pagefile(zip, "/");
    print(&want, pagetag(&f));
    print(&want, "\r\nContent-Encoding: gzip");
    print(&want, pageheads);
    print(&want, "\r\n\r\n");
    expect(t, "srvpage.head", takehead(all, end), finish(&want));
    Buf body(&s.perm, 256);
    print(&body, Str((u8 *)"\x1f\x8b\x08\0\0\0\0\0\x02\xff", 10));
    print(&body, html.data);
    zipput32(&body, zcrc32(0, ms[0].data.data, ms[0].data.len));
    zipput32(&body, (u32)ms[0].data.len);
    expect(t, "srvpage.gzip", istr(&s.perm, cuthead(all, end)==finish(&body)), "1");
    expect(t, "srvpage.ends", istr(&s.perm, c->shut), "1");

    // As it is, for one that isn't
    c   = phget(&s, "/icon.png");
    all = finish(&c->out);
    expect(t, "srvpage.stored", phtook(&s, c), "200 \x89PNG");
    expect(t, "srvpage.stored.plain", istr(&s.perm, find(all, "gzip")), "-1");
    expect(t, "srvpage.stored.type", istr(&s.perm, find(all, "Content-Type: image/png\r\n")>0), "1");

    // The browser has it, or another one
    Str same = concat(&s.perm, "\r\nIf-None-Match: ", pagetag(&f));
    c   = phget(&s, "/", same);
    all = finish(&c->out);
    expect(t, "srvpage.same", phtook(&s, c), "304 ");
    expect(t, "srvpage.same.bare", istr(&s.perm, find(all, "Content-Length")), "-1");
    expect(t, "srvpage.same.tag", istr(&s.perm, find(all, pagetag(&f))>0), "1");
    expect(t, "srvpage.same.ends", istr(&s.perm, c->shut), "1");
    c = phget(&s, "/", concat(&s.perm, "\r\nIf-None-Match: \"0-0\", W/", pagetag(&f)));
    expect(t, "srvpage.same.weak", phtook(&s, c), "304 ");
    c = phget(&s, "/icon.png", same);
    expect(t, "srvpage.changed", phtook(&s, c), "200 \x89PNG");

    // Another program's worker, gone at its next look
    c = phget(&s, "/sw.js", "\r\nService-Worker: script");
    expect(t, "srvpage.worker", phtook(&s, c), concat(&s.perm, "200 ", pageworker));

    // Only as fast as the phone takes it, with no end to that
    s.stalls = 1;
    c = phget(&s, "/prospero.wasm");
    iz got = c->out.len;
    expect(t, "srvpage.some", istr(&s.perm, got>SRV_FULL/2 && got<=SRV_FULL/2+SRV_CHUNK+2048), "1");
    phround(&s, 45*1000);
    expect(t, "srvpage.waits", istr(&s.perm, c->out.len), istr(&s.perm, got));
    for (i32 i = 0; i<20 && !c->shut; i++) {
        c->queued = 0;
        phround(&s, 45*1000);
    }
    all = finish(&c->out);
    expect(t, "srvpage.whole", istr(&s.perm, cuthead(all, find(all, "\r\n\r\n")+4)==finish(&big)), "1");
    expect(t, "srvpage.whole.ends", istr(&s.perm, c->shut), "1");
}
