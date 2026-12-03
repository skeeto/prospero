// Memory report tests: reservations summed by site, and the log line

static MemSite *memsitefind(MemReport *m, i32 line)
{
    for (iz i = 0; i < m->sites.len; i++) {
        if (m->sites[i].line == line) {
            return &m->sites[i];
        }
    }
    return 0;
}

static void test_memreport(Test *t)
{
    Arena   a    = t->perm;
    Os     *os   = newos(&a, 1<<12);
    iz      mb   = (iz)1<<20;
    i32     line = __LINE__ + 3;  // the os_reserve line below
    Region *r[3] = {};
    for (i32 i = 0; i < 3; i++) {
        r[i] = os_reserve(os, 4*mb);
    }
    Arena g = newarena(r[1]);
    allocbytes(&g, 2*mb);

    MemReport m = memreport(os, &a);
    MemSite  *s = memsitefind(&m, line);
    expect(t, "memreport.site", s ? s->file : Str("none"), "memreport_test.cpp");
    expect(t, "memreport.count", istr(&a, s ? s->count : 0), "3");
    expect(t, "memreport.committed", istr(&a, s ? s->committed : 0),
           istr(&a, 2*mb + 64*1024));  // 2 MiB rounds up to a 64 KiB grain
    expect(t, "memreport.reserved", istr(&a, s ? s->reserved : 0),
           istr(&a, 3*4*mb));
    b32 sorted = 1;
    for (iz i = 1; i < m.sites.len; i++) {
        sorted &= m.sites[i-1].committed >= m.sites[i].committed;
    }
    expect(t, "memreport.sorted", istr(&a, sorted), "1");

    Str     names[] = {"views"};
    i64     vals[]  = {7};
    Str     line1   = memline(&a, &m, 1234, names, vals, 1);
    JsonDoc d       = jsonparse(&a, line1);
    expect(t, "memline.newline", istr(&a, endswith(line1, "\n")), "1");
    expect(t, "memline.time", jsonget(d.root, "time")->raw, "1234");
    expect(t, "memline.gauge", jsonget(d.root, "views")->raw, "7");
    expect(t, "memline.sites", istr(&a, jsonget(d.root, "sites")->len > 0), "1");

    for (i32 i = 0; i < 3; i++) {
        os_release(os, r[i]);
    }
    m = memreport(os, &a);
    expect(t, "memreport.released", istr(&a, !memsitefind(&m, line)), "1");
}
