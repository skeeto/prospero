// Memory report: the live reservations summed by where they were made
// (os_reserve's caller), beside the process's memory as the system
// counts it (os_memstat), for PROSPERO_MEMLOG and the Metrics pane
//
// This is free and unencumbered software released into the public domain.

struct MemSite {
    Str file;       // its base name
    i32 line;
    i32 count;      // live reservations made there
    i64 reserved;   // address space, headers included
    i64 committed;
};

struct MemReport {
    Slice<MemSite> sites;      // most committed first
    i64            count;
    i64            reserved;
    i64            committed;
    MemStat        os;
};

// A __builtin_FILE path's last component.
static Str memfile(char const *path)
{
    Str s = {};
    s.cdata = path;
    for (; path && path[s.len]; s.len++) {}
    iz i = s.len;
    for (; i>0 && s[i-1]!='/' && s[i-1]!='\\'; i--) {}
    return cuthead(s, i);
}

static b32 memsiteless(MemSite *a, MemSite *b)
{
    return a->committed > b->committed;
}

// Sum the live reservations by site, in a. Its room is taken before the
// list is locked: a's own region may be one of those listed.
static MemReport memreport(Os *os, Arena *a)
{
    enum : iz { SITES_MAX = 1 << 10 };
    MemReport r     = {};
    r.os = os_memstat(os, *a);
    MemSite  *sites = alloc<MemSite>(a, SITES_MAX);
    iz        n     = 0;
    regionlock();
    for (Region *g = regions.head; g; g = g->next) {
        i64 committed = __atomic_load_n(&g->committed, __ATOMIC_RELAXED);
        i64 reserved  = g->base + g->cap - (byte *)g;
        iz  i = 0;
        for (; i < n; i++) {
            // Compared as Str: strcmp would be the CRT's on Windows
            char const *f = sites[i].file.cdata;
            if (sites[i].line==g->line && (f==g->file ||
                    Str{(u8 *)f, (iz)__builtin_strlen(f)} ==
                    Str{(u8 *)g->file, (iz)__builtin_strlen(g->file)})) {
                break;
            }
        }
        if (i == n) {
            if (n == SITES_MAX) {
                i--;  // lumped with the last
            } else {
                sites[n].file.cdata = g->file;
                sites[n].line       = g->line;
                n++;
            }
        }
        sites[i].count++;
        sites[i].reserved  += reserved;
        sites[i].committed += committed;
        r.count++;
        r.reserved  += reserved;
        r.committed += committed;
    }
    regionunlock();

    sort(sites, n, memsiteless, *a);
    for (iz i = 0; i < n; i++) {
        sites[i].file = memfile(sites[i].file.cdata);
    }
    r.sites.data = sites;
    r.sites.len  = n;
    r.sites.cap  = n;
    return r;
}

// One JSON line of a report: when (epoch ms), the system's figures,
// the totals, gauges (name, value pairs, as the caller has them), and
// every site with memory committed, as [file, line, count, reserved,
// committed].
static Str memline(Arena *a, MemReport *m, i64 now, Str *gauges, i64 *vals,
                   iz ngauges)
{
    Buf     b(a, 1<<14);
    JsonOut w = {&b};
    putobject(&w);
    putintkey(&w, "time", now);
    putintkey(&w, "commit", m->os.commit);
    putintkey(&w, "resident", m->os.resident);
    putintkey(&w, "regions", m->count);
    putintkey(&w, "reserved", m->reserved);
    putintkey(&w, "committed", m->committed);
    for (iz i = 0; i < ngauges; i++) {
        putintkey(&w, gauges[i], vals[i]);
    }
    putkey(&w, "sites");
    putarray(&w);
    for (iz i = 0; i < m->sites.len; i++) {
        MemSite *s = &m->sites[i];
        if (!s->committed) {
            continue;
        }
        putarray(&w);
        putstr(&w, s->file);
        putint(&w, s->line);
        putint(&w, s->count);
        putint(&w, s->reserved);
        putint(&w, s->committed);
        putend(&w);
    }
    putend(&w);
    putend(&w);
    putbyte(&b, '\n');
    return finish(&b);
}
