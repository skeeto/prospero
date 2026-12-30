// Unit tests: a platform layer with an in-memory file system, a fake
// clock, and single-threaded stand-ins for threads, locks, and events.
// $ cmake --build build && ./build/prospero_test
// This is free and unencumbered software released into the public domain.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if PROSPERO_GUI
#  include "md4c.h"
#endif
#include "prospero.cpp"
#include "wide.cpp"
#include "reap.cpp"
#include "netns.cpp"

struct VFile {
    VFile *next;
    Str    path;
    Str    data;
    i64    mtime;     // os_time when last written
    b32    exists;
    b32    isdir;
    b32    shut;      // a folder that can't be listed, nor anything in it found
    b32    exec;      // a program
};

struct VLink {
    VLink *next;
    Str    from;  // absolute
    Str    to;
};

// An open file (os_fileopen), at its handle. One removed or replaced since
// is a VFile of its own, that no path finds (vletgo).
struct VOpen {
    VFile *f;    // null: free
    i32    how;  // OF_*
};

// A canned HTTP response, for a GET of its URL.
struct VRoute {
    VRoute *next;
    Str     url;
    i32     status;
    Str     headers;  // "Name: value\r\n" lines
    Str     body;
    Str     etag;     // sent, and a request with it gets 304
    i32     err;      // HTTP_OK, or a failure after connecting
    b32     open;     // a stream: more may come, though none does
};

struct Os {
    Arena      mem;       // file contents and names live here
    VFile     *files;
    VLink     *links;     // symlinks, for what is not there by its own path
    VRoute    *routes;    // HTTP responses by URL
    Str        request;   // the headers of the latest HTTP request
    i32        requests;  // os_http calls
    Net       *net;       // the latest connection, and how many
    i32        nets;
    b32        failnet;   // os_net fails
    Str        locks[16]; // held lock files, by os_lockfile handle
    VFile     *logs[16];  // log handles index this table
    iz         nlogs;
    VOpen      opens[64]; // open files, by os_fileopen's handles
    Slice<Str> env;       // "NAME=value" entries for os_getenv
    i64        now;       // microseconds, advanced by tests
    u64        rng;
    i32        syncs;     // os_logsync calls
    i32        realpaths; // os_realpath calls
    b32        winreal;   // os_realpath spells drive paths as Windows' does
    Slice<Str> farmounts; // os_farmount's mounts, the longest holding a path
    i32        writes;    // os_logwrite calls left while failwrites is set
    b32        failwrites;
    b32        failreads;
    b32        failtrunc;
    b32        failsync;
    i32        reserves;  // os_reserve calls left while failreserve is set
    b32        failreserve;
    Str        growpath;  // os_readat of it appends growby after every
    Str        growby;    //   growevery-th read, growtimes times
    i32        growevery;
    i32        growtimes;
    i32        growreads;
    Slice<Str> noenter;   // directories os_canenter refuses, VFiles having
                          //   no mode bits
    i32        listening; // os_listenport's port, or 0
    iz         portlock;  // and its lock, or -1
    b32        portstays; // which os_unlisten leaves, as a connection would
    b32        portbusy;  // another program has every port,
    b32        portfault; // or none can be had for another reason
};

static VFile *vfind(Os *os, Str path, b32 create)
{
    for (VFile *f = os->files; f; f = f->next) {
        if (f->path == path) {
            return f;
        }
    }
    if (!create) {
        return 0;
    }
    VFile *f = alloc<VFile>(&os->mem);
    f->path   = clone(&os->mem, path);
    f->next   = os->files;
    os->files = f;
    return f;
}

// What path had goes, to other, or by itself: its open files with it.
static void vletgo(Os *os, VFile *f, VFile *to = 0)
{
    for (iz i = 0; i < countof(os->opens); i++) {
        if (os->opens[i].f != f) {
            continue;
        } else if (!to) {
            to = alloc<VFile>(&os->mem);
            *to = *f;
            to->next = 0;
        }
        os->opens[i].f = to;
    }
}

// Where path leads by the links on its way, null if they go round.
static Str vfollow(Os *os, Arena *a, Str path)
{
    path = find(path, "/../")<0 ? path : normpath(a, path, path, 0);
    for (i32 hops = 0; hops < 40; hops++) {
        VLink *l = os->links;
        for (; l; l = l->next) {
            if (startswith(path, l->from) &&
                    (path.len==l->from.len || path[l->from.len]=='/')) {
                break;
            }
        }
        if (!l) {
            return path;
        }
        b32 rel = l->to[0]!='/' && find(l->to, ":")<0;
        Str to  = rel ? normpath(a, parentdir(l->from), l->to, 0) : l->to;
        path = concat(a, to, cuthead(path, l->from.len));
    }
    return {};
}

// What the system finds at path, by links too: null if nothing is there,
// or if it can't be told, as a folder above it is shut.
static VFile *vlook(Os *os, Arena scratch, Str path, b32 *shut = 0)
{
    b32 in = path.len>2 && endswith(path, "/.");  // in that folder, itself
    path = in ? cuttail(path, 2) : path;
    VFile *f = vfind(os, path, 0);
    if ((!f || !f->exists) && (os->links || find(path, "/../")>=0)) {
        path = vfollow(os, &scratch, path);
        f    = path.len ? vfind(os, path, 0) : 0;
    }
    b32 no = 0;
    for (VFile *d = os->files; d; d = d->next) {
        no |= d->shut && startswith(path, d->path) &&
              (path.len>d->path.len ? path[d->path.len]=='/' : in);
    }
    if (shut) {
        *shut = no;
    }
    return f && f->exists && !no ? f : 0;
}

[[noreturn]] static void os_oom() { __builtin_trap(); }

static void os_arenafault(Str msg)
{
    fwrite(msg.data, 1, (uz)msg.len, stderr);
}

// Reservations come from the C heap, with commits only bookkeeping.
// On Windows, whose heap commits all it gives, they are reserved and
// committed as os_commit asks instead, as the platform layer does, or a
// test's could add up past the commit limit. Each knows the platform it
// was made for, and goes with it (newos).
static i64 g_reserves;  // os_reserve calls, for tests that count them

struct OsRegion {
    Region r;
    Os    *os;
};
static_assert(sizeof(OsRegion) <= 64);

static Region *osregion(byte *p, Os *os, iz cap, char const *file, i32 line)
{
    OsRegion *r = (OsRegion *)p;
    *r = {};
    r->os     = os;
    r->r.base = p + 64;
    r->r.cap  = cap - 64;
    regionlink(&r->r, file, line);
    return &r->r;
}

// Null, which most tests take for granted won't be, saying where: past
// what a 32-bit process can address, say.
static Region *osnoroom(iz cap, char const *file, i32 line)
{
    fprintf(stderr, "%s:%d: no room for a region of %lld bytes\n", file, (int)line,
            (long long)cap);
    return 0;
}

#ifdef _WIN32
extern "C" __declspec(dllimport) void *__stdcall
    VirtualAlloc(void *, size_t, unsigned long, unsigned long) noexcept;
extern "C" __declspec(dllimport) int __stdcall
    VirtualFree(void *, size_t, unsigned long) noexcept;

static Region *os_reserve(Os *os, iz cap, char const *file, i32 line)
{
    g_reserves++;
    if (os && os->failreserve && os->reserves--<=0) {
        return 0;
    }
    byte *p = (byte *)VirtualAlloc(0, (uz)cap, 0x2000, 1);  // MEM_RESERVE
    if (!p || !VirtualAlloc(p, 64, 0x1000, 4)) {            // MEM_COMMIT
        if (p) VirtualFree(p, 0, 0x8000);
        return osnoroom(cap, file, line);
    }
    return osregion(p, os, cap, file, line);
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto > r->committed) {
        if (!VirtualAlloc(r->base, (uz)upto, 0x1000, 4)) {
            return 0;
        }
        regioncommitted(r, upto);
    }
    return 1;
}

static b32 os_committop(Region *r, iz n)
{
    if (n<=0 || n>r->cap) {
        return n == 0;
    } else if (!VirtualAlloc(r->base + r->cap - n, (uz)n, 0x1000, 4)) {
        return 0;
    }
    regioncommitted(r, n>r->committed ? n : r->committed);
    return 1;
}

static i64 g_decommits;  // os_decommit calls that gave pages back

static void os_decommit(Region *r, iz keep)
{
    if (keep >= r->committed) {
        return;
    }
    uz    page = 1<<12;
    byte *lo   = (byte *)((uz)(r->base + keep + page - 1) & -page);
    byte *hi   = r->base + r->committed;
    if (lo < hi) {
        arenaforget(lo, hi);
        VirtualFree(lo, (uz)(hi - lo), 0x4000);  // MEM_DECOMMIT
    }
    g_decommits++;
    regioncommitted(r, keep);
}

static void os_release(Os *, Region *r)
{
    regionunlink(r);
    arenaforget(r, r->base+r->cap);
    VirtualFree(r, 0, 0x8000);  // MEM_RELEASE
}
#else
static Region *os_reserve(Os *os, iz cap, char const *file, i32 line)
{
    g_reserves++;
    if (os && os->failreserve && os->reserves--<=0) {
        return 0;
    }
    byte *p = (byte *)calloc(1, (uz)cap);  // zeroed, as the platforms' are
    return p ? osregion(p, os, cap, file, line) : osnoroom(cap, file, line);
}

static b32 os_commit(Region *r, iz upto)
{
    regioncommitted(r, upto>r->committed ? upto : r->committed);
    return 1;
}

static b32 os_committop(Region *r, iz n)
{
    if (n<0 || n>r->cap) {
        return 0;
    }
    regioncommitted(r, n>r->committed ? n : r->committed);
    return 1;
}

static i64 g_decommits;  // os_decommit calls that gave pages back

// Whole pages given back are spoiled, as a stale use would find them;
// the page with the cut stays, as on the platforms.
static void os_decommit(Region *r, iz keep)
{
    if (keep >= r->committed) {
        return;
    }
    uz    page = 1<<12;
    byte *lo   = (byte *)((uz)(r->base + keep + page - 1) & -page);
    byte *hi   = r->base + r->committed;
    if (lo < hi) {
        arenaforget(lo, hi);
        __builtin_memset(lo, 0xa5, (uz)(hi - lo));
    }
    g_decommits++;
    regioncommitted(r, keep);
}

static void os_release(Os *, Region *r)
{
    regionunlink(r);
    arenaforget(r, r->base+r->cap);
    free(r);
}
#endif

static MemStat os_memstat(Os *, Arena) { return {-1, -1}; }

static i64 os_ticks(Os *os) { return os->now; }
static i64 os_time(Os *os) { return os->now / 1000; }
static i64 os_utcoffset(Os *, i64) { return 0; }

static u64 os_random(Os *os)
{
    os->rng += 0x9e3779b97f4a7c15;
    u64 x = os->rng;
    x ^= x >> 32;
    x *= 0xd6e8feb86659fd93;
    x ^= x >> 32;
    return x;
}

static b32 os_randbytes(Os *os, u8 *buf, iz len)
{
    for (iz i = 0; i < len; i++) {
        buf[i] = (u8)os_random(os);
    }
    return 1;
}

static Read os_read(Os *os, Arena *a, Str path, iz max)
{
    Read   r    = {};
    b32    shut = 0;
    VFile *f    = vlook(os, *a, path, &shut);
    if (!f) {
        r.err = shut ? READ_IO : READ_NOTFOUND;
    } else if (os->failreads) {
        r.err = READ_IO;
    } else if (f->isdir) {
        r.err = READ_NOTFILE;
    } else if (f->data.len > max) {
        r.size = f->data.len;
        r.err  = READ_TOOBIG;
    } else {
        r.size = f->data.len;
        r.data = clone(a, f->data);
        if (!r.data.data) r.data.data = (u8 *)"";
    }
    return r;
}

static b32 os_write(Os *os, Arena, Str path, Str data)
{
    VFile *f = vfind(os, path, 1);
    vletgo(os, f);
    f->data   = clone(&os->mem, data);
    f->mtime  = os_time(os);
    f->exists = 1;
    f->isdir  = 0;
    return 1;
}

static b32 os_writemode(Os *os, Arena scratch, Str path, Str data, i32)
{
    return os_write(os, scratch, path, data);
}

static i32 os_writenew(Os *os, Arena scratch, Str path, Str data)
{
    VFile *f = vfind(os, path, 0);
    if (f && f->exists) {
        return 0;
    }
    return os_write(os, scratch, path, data) ? 1 : -1;
}

static b32 os_mkdirs(Os *os, Arena, Str path)
{
    VFile *f = vfind(os, path, 1);
    f->exists = 1;
    f->isdir  = 1;
    return 1;
}

static b32 os_mkprivate(Os *os, Arena scratch, Str path)
{
    return os_mkdirs(os, scratch, path);
}

static Dirent *os_list(Os *os, Arena *a, Str path, i32 also, b32 *part)
{
    Dirent *head = 0;
    if (path.len && path[path.len-1]=='/') {
        path.len--;  // a root's entries, "/x" and "C:/x"
    }
    b32    shut = 0;
    VFile *dir  = vlook(os, *a, path, &shut);
    shut |= dir && dir->shut;
    path  = dir ? dir->path : path;
    if (part) {
        *part = shut;
    }
    if (shut) {
        return 0;
    }
    auto in = [&](Str p) {  // an entry of this folder
        return p.len>path.len+1 && startswith(p, path) && p[path.len]=='/' &&
               !cut(cuthead(p, path.len+1), '/').ok;
    };
    for (VLink *l = also&LIST_LINKS ? os->links : 0; l; l = l->next) {
        if (in(l->from)) {
            Dirent *d = alloc<Dirent>(a);
            d->name = clone(a, cuthead(l->from, path.len+1));
            d->link = 1;
            d->next = head;
            head = d;
        }
    }
    for (VFile *f = os->files; f; f = f->next) {
        Str p = f->path;
        if (!f->exists || !in(p) || (also&LIST_LINKS && os_readlink(os, a, p).len)) {
            continue;
        }
        Str     name = cuthead(p, path.len+1);
        Dirent *d    = alloc<Dirent>(a);
        d->name  = clone(a, name);
        d->size  = f->data.len;
        d->isdir = f->isdir;
        d->mtime = f->mtime;
        d->next  = head;
        head = d;
    }
    return head;
}

// Links listed as what they name, through os_realpath.
static Listing os_listall(Os *os, Arena *a, Str path, b32 dirs, iz max,
                          void (*beat)(void *), void *ctx)
{
    Listing r = {};
    VFile  *d = vfind(os, path, 0);
    r.ok = d && d->exists && d->isdir;
    for (Dirent *e = r.ok ? os_list(os, a, path) : 0; e; e = e->next) {
        if (beat) {
            beat(ctx);
        }
        if (dirs && !e->isdir) {
            continue;
        } else if (r.len == max) {
            r.more = 1;
            return r;
        }
        Dirent *c = alloc<Dirent>(a);
        *c = *e;
        c->next = r.head;
        r.head  = c;
        r.len++;
    }
    for (VLink *l = r.ok ? os->links : 0; l; l = l->next) {
        Str f = l->from;
        if (f.len<=path.len+1 || !startswith(f, path) || f[path.len]!='/' ||
                cut(cuthead(f, path.len+1), '/').ok) {
            continue;
        }
        Str    real = os_realpath(os, a, f);
        VFile *t    = real.data ? vfind(os, real, 0) : 0;
        if (!t || (dirs && !t->isdir)) {
            continue;
        } else if (r.len == max) {
            r.more = 1;
            return r;
        }
        Dirent *c = alloc<Dirent>(a);
        c->name  = cuthead(f, path.len+1);
        c->isdir = t->isdir;
        c->next  = r.head;
        r.head   = c;
        r.len++;
    }
    return r;
}

// Like the platforms' (cstr, widepath), it first writes
// the path out in scratch, wide as on Windows, so that a path in the
// scratch's own free space, from a copy of an arena taken before the
// path went in it, comes out mangled, as it would there.
static Stat os_stat(Os *os, Arena scratch, Str path)
{
    u8 *wide = alloc<u8>(&scratch, 2*path.len+2);
    for (iz i = 0; i < path.len; i++) {
        wide[2*i+0] = path[i];
        wide[2*i+1] = 0;
    }
    Stat   s = {};
    VFile *f = vlook(os, scratch, path);
    if (f) {
        s.type  = f->isdir ? STAT_DIR : STAT_FILE;
        s.size  = f->data.len;
        s.mtime = f->mtime;
        s.exec  = f->exec;
        s.id    = hash(f->path);
    }
    return s;
}

static b32 os_rename(Os *os, Arena, Str from, Str to)
{
    VFile *src = vfind(os, from, 0);
    if (!src || !src->exists) {
        return 0;
    }
    // A directory's files go with it (those made now come first, past
    // the walk)
    for (VFile *f = os->files; src->isdir && f; f = f->next) {
        Str p = f->path;
        if (f->exists && p.len>from.len && startswith(p, from) && p[from.len]=='/') {
            VFile *g = vfind(os, concat(&os->mem, to, cuthead(p, from.len)), 1);
            g->data   = f->data;
            g->isdir  = f->isdir;
            g->mtime  = f->mtime;
            g->exists = 1;
            f->exists = 0;
            vletgo(os, f, g);
        }
    }
    VFile *dst = vfind(os, to, 1);
    vletgo(os, dst);
    vletgo(os, src, dst);
    dst->data   = src->data;
    dst->isdir  = src->isdir;
    dst->mtime  = src->mtime;
    dst->exists = 1;
    src->exists = 0;
    return 1;
}

static b32 os_remove(Os *os, Arena, Str path)
{
    VFile *f = vfind(os, path, 0);
    if (!f || !f->exists) {
        return 0;
    }
    vletgo(os, f);
    f->exists = 0;
    return 1;
}

static b32 os_print(Os *, i32 fd, Str s)
{
    return fwrite(s.data, 1, (uz)s.len, fd==1 ? stdout : stderr) == (uz)s.len;
}

static Str os_getenv(Os *os, Arena *a, Str name)
{
    for (iz i = 0; i < os->env.len; i++) {
        Cut c = cut(os->env[i], '=');
        if (c.head == name) {
            return clone(a, c.tail);
        }
    }
    return {};
}
static Str os_exepath(Os *, Arena *) { return "prospero"; }
static Str os_self(Os *, Arena *) { return "/prospero"; }
static b32 os_canenter(Os *os, Arena scratch, Str dir)
{
    for (iz i = 0; i < os->noenter.len; i++) {
        if (os->noenter[i] == dir) return 0;
    }
    return os_stat(os, scratch, dir).type == STAT_DIR;
}

static b32  os_thread(Os *, void (*)(void *), void *) { return 0; }
static void os_lockinit(Lock *) {}
static void os_lock(Lock *) {}
static void os_unlock(Lock *) {}
static b32  testnoevent;  // tests: os_eventinit fails
static b32  os_eventinit(Event *e) { e->h[0] = 0; return !testnoevent; }
static void os_signal(Event *e) { e->h[0] = 1; }

static i64 *testclock;  // tests: a wait in vain moves it on, in microseconds

static b32 os_wait(Event *e, i32 ms)
{
    b32 r = (b32)e->h[0];
    e->h[0] = 0;
    if (!r && testclock && ms>0) {
        *testclock += 1000*(i64)ms;
    }
    return r;
}

static iz os_logopen(Os *os, Arena, Str path)
{
    if (os->nlogs == countof(os->logs)) {
        return -1;
    }
    VFile *f = vfind(os, path, 1);
    if (!f->exists) {
        f->data   = {};
        f->exists = 1;
    }
    os->logs[os->nlogs] = f;
    return os->nlogs++;
}

static b32 os_logwrite(Os *os, iz log, Str record)
{
    if (os->failwrites) {
        if (!os->writes) {
            return 0;
        }
        os->writes--;
    }
    VFile *f = os->logs[log];
    f->data = concat(&os->mem, f->data, record);
    return 1;
}

static b32 os_logsync(Os *os, iz)
{
    os->syncs++;
    return !os->failsync;
}

static b32 os_logtrunc(Os *os, iz log, i64 len)
{
    VFile *f = os->logs[log];
    if (os->failtrunc || len<0 || len>f->data.len) {
        return 0;
    }
    f->data.len = (iz)len;
    return 1;
}

static void os_logclose(Os *os, iz log)
{
    os->logs[log] = 0;
}

static Read os_readat(Os *os, Arena *a, Str path, i64 off, iz max)
{
    Read r = os_read(os, a, path, -1);
    if (r.err == READ_TOOBIG) {  // it's there: only the part is copied
        Str d = vfind(os, path, 0)->data;
        d = off<d.len ? cuthead(d, (iz)off) : cuthead(d, d.len);
        r.err  = READ_OK;
        r.data = clone(a, d.len>max ? takehead(d, max) : d);
        if (!r.data.data) r.data.data = (u8 *)"";
    }
    // A file growing as it is read: after this read, for the next
    if (os->growtimes>0 && path==os->growpath && ++os->growreads%os->growevery==0) {
        VFile *f = vfind(os, path, 0);
        f->data = concat(&os->mem, f->data, os->growby);
        os->growtimes--;
    }
    return r;
}

// A symlink at from.
static void vlink(Os *os, Str from, Str to)
{
    VLink *l = alloc<VLink>(&os->mem);
    l->from  = clone(&os->mem, from);
    l->to    = clone(&os->mem, to);
    l->next  = os->links;
    os->links = l;
}

// Paths are taken as given, except that links are followed wherever one
// covers a leading part of the path. Windows paths in tests use '/'.
static Str os_hostids(Os *, Arena *a) { return clone(a, Str("1000:1000")); }

// A link on the way that goes to a network's path, on any host here.
static b32 os_linkfar(Os *os, Arena, Str path)
{
    b32 r = 0;
    for (VLink *l = os->links; l; l = l->next) {
        r |= startswith(l->to, "//") && fsunder(l->from, 0, path, 0);
    }
    return r;
}

static b32 os_haslink(Os *, Arena, Str, iz) { return 0; }

static Str os_farmount(Os *os, Arena *, Str path)
{
    Str r = {};
    for (iz i = 0; i < os->farmounts.len; i++) {
        Str m = os->farmounts[i];
        r = m.len>r.len && fsunder(m, 0, path, 0) ? m : r;
    }
    return r;
}

static Str os_readlink(Os *os, Arena *a, Str path)
{
    for (VLink *l = os->links; l; l = l->next) {
        if (l->from == path) {
            return clone(a, l->to);
        }
    }
    return {};
}

// Reals: opened as they are, but for one with a link on it (vlink), where
// there is nothing, as on the platforms.
static b32 vlinked(Os *os, Real path)
{
    b32 r = 0;
    for (VLink *l = os->links; l && !path.byname; l = l->next) {
        r |= fsunder(l->from, 0, path.path, 0);
    }
    return r;
}

static void os_oldreal(Os *, b32) {}

static Read os_read(Os *os, Arena *a, Real path, iz max)
{
    Read none = {};
    none.err = READ_NOTFOUND;
    return vlinked(os, path) ? none : os_read(os, a, path.path, max);
}

static Read os_readat(Os *os, Arena *a, Real path, i64 off, iz max)
{
    Read none = {};
    none.err = READ_NOTFOUND;
    return vlinked(os, path) ? none : os_readat(os, a, path.path, off, max);
}

static b32 os_write(Os *os, Arena scratch, Real path, Str data)
{
    return !vlinked(os, path) && os_write(os, scratch, path.path, data);
}

static i32 os_writenew(Os *os, Arena scratch, Real path, Str data)
{
    return vlinked(os, path) ? -1 : os_writenew(os, scratch, path.path, data);
}

static b32 os_mkdirs(Os *os, Arena scratch, Real path)
{
    return !vlinked(os, path) && os_mkdirs(os, scratch, path.path);
}

static Dirent *os_list(Os *os, Arena *a, Real path)
{
    return vlinked(os, path) ? 0 : os_list(os, a, path.path);
}

static Listing os_listall(Os *os, Arena *a, Real path, b32 dirs, iz max,
                          void (*beat)(void *), void *ctx)
{
    return vlinked(os, path) ? Listing{} : os_listall(os, a, path.path, dirs, max, beat, ctx);
}

static Stat os_stat(Os *os, Arena scratch, Real path)
{
    return vlinked(os, path) ? Stat{} : os_stat(os, scratch, path.path);
}

static b32 os_remove(Os *os, Arena scratch, Real path)
{
    return !vlinked(os, path) && os_remove(os, scratch, path.path);
}

static iz os_logopen(Os *os, Arena scratch, Real path)
{
    return vlinked(os, path) ? -1 : os_logopen(os, scratch, path.path);
}

// The link that a path itself is, or null.
static VLink *vlinkat(Os *os, Str path)
{
    VLink *l = os->links;
    for (; l && !(l->from==path); l = l->next) {}
    return l;
}

// Whether a Real has no link on it, but for its last part, which may be one.
static b32 vplain(Os *os, Real path)
{
    b32 r = !cut(path.path, 0).ok;
    for (VLink *l = os->links; l && !path.byname; l = l->next) {
        r &= l->from==path.path || !fsunder(l->from, 0, path.path, 0);
    }
    return r;
}

// Whether something can be made there: also, its folder is one.
static b32 vfolder(Os *os, Real path)
{
    Str    up = parentdir(path.path);
    VFile *f  = vfind(os, up, 0);
    return vplain(os, path) && (up=="/" || endswith(up, ":") || (f && f->exists && f->isdir));
}

// What a path itself is, STAT_LINK where it is one.
static Stat os_lstat(Os *os, Arena, Real path)
{
    Stat   s = {};
    VLink *l = vlinkat(os, path.path);
    VFile *f = vfind(os, path.path, 0);
    if (!vplain(os, path)) {
        return s;
    } else if (l) {
        s.type = STAT_LINK;
        s.size = l->to.len;
        s.id   = hash(path.path);
    } else if (f && f->exists) {
        s.type  = f->isdir ? STAT_DIR : STAT_FILE;
        s.size  = f->data.len;
        s.mtime = f->mtime;
        s.exec  = f->exec;
        s.id    = hash(f->path);
    }
    return s;
}

static FileOpen os_fileopen(Os *os, Arena scratch, Real path, i32 how)
{
    FileOpen r     = {-1, FILE_OK};
    b32      fresh = how&OF_CREATE && how&OF_NEW;
    Stat     st    = os_lstat(os, scratch, path);
    if (st.type && fresh) {
        r.err = FILE_EEXIST;
    } else if (st.type && st.type!=STAT_FILE) {
        r.err = FILE_ETYPE;
    } else if (!st.type && (!(how & OF_CREATE) || !vfolder(os, path))) {
        r.err = FILE_ENOTFOUND;
    } else if (!st.type) {
        os_write(os, scratch, path.path, {});
    }
    iz slot = 0;
    for (; slot<countof(os->opens) && os->opens[slot].f; slot++) {}
    if (r.err || slot==countof(os->opens)) {
        r.err = r.err ? r.err : (i32)FILE_EIO;
        return r;
    }
    os->opens[slot] = {vfind(os, path.path, 0), how};
    r.fd = slot;
    if (how&OF_WRITE && how&OF_TRUNC) {
        os_filesize(os, slot, 0);
    }
    return r;
}

static iz os_fileread(Os *os, iz fd, i64 off, u8 *buf, iz len)
{
    VOpen o = os->opens[fd];
    if (off<0 || len<0 || os->failreads || (o.how&OF_WRITE && !(o.how & OF_READ))) {
        return -1;
    }
    Str d = off<o.f->data.len ? cuthead(o.f->data, (iz)off) : Str{};
    d = d.len>len ? takehead(d, len) : d;
    copybytes(buf, d.data, d.len);
    return d.len;
}

// A copy of a file's data, cut or grown with zeros, for it to have: what
// it had is never written to, as tests give files literals.
static void vresize(Os *os, VFile *f, iz len)
{
    iz  have = f->data.len;
    Buf b(&os->mem, len);
    print(&b, takehead(f->data, have<len ? have : len));
    while (b.len < len) {
        putbyte(&b, 0);
    }
    f->data  = finish(&b);
    f->mtime = os_time(os);
}

// Fails as os_logwrite does with failwrites, and past 64 MiB.
static b32 os_filewrite(Os *os, iz fd, i64 off, Str s)
{
    VFile *f = os->opens[fd].f;
    off = off==-1 ? f->data.len : off;
    if (off<0 || off>(1<<26)-s.len || !(os->opens[fd].how & OF_WRITE) ||
            (os->failwrites && os->writes--<=0)) {
        return 0;
    }
    iz end = (iz)off + s.len;
    if (s.len) {
        vresize(os, f, end>f->data.len ? end : f->data.len);
        copybytes(f->data.data+off, s.data, s.len);
    }
    return 1;
}

static Stat os_filestat(Os *os, iz fd)
{
    Stat s = {};
    s.type  = STAT_FILE;
    s.size  = os->opens[fd].f->data.len;
    s.mtime = os->opens[fd].f->mtime;
    s.exec  = os->opens[fd].f->exec;
    s.id    = hash(os->opens[fd].f->path);
    return s;
}

static b32 os_filesize(Os *os, iz fd, i64 len)
{
    VFile *f = os->opens[fd].f;
    if (len<0 || len>1<<26 || !(os->opens[fd].how & OF_WRITE)) {
        return 0;
    }
    vresize(os, f, (iz)len);
    return 1;
}

static b32 os_filesync(Os *os, iz)
{
    os->syncs++;
    return !os->failsync;
}

static void os_fileclose(Os *os, iz fd)
{
    os->opens[fd] = {};
}

static Str os_readlink(Os *os, Arena *a, Real path)
{
    return vplain(os, path) ? os_readlink(os, a, path.path) : Str{};
}

static void vunlink(Os *os, Str path)
{
    for (VLink **l = &os->links; *l; l = &(*l)->next) {
        if ((*l)->from == path) {
            *l = (*l)->next;
            return;
        }
    }
}

static b32 vempty(Os *os, Str dir)
{
    b32 r = 1;
    for (VFile *f = os->files; f; f = f->next) {
        r &= !f->exists || f->path==dir || !fsunder(dir, 0, f->path, 0);
    }
    for (VLink *l = os->links; l; l = l->next) {
        r &= !fsunder(dir, 0, l->from, 0);
    }
    return r;
}

static i32 os_unlink(Os *os, Arena scratch, Real path)
{
    switch (os_lstat(os, scratch, path).type) {
    case STAT_MISSING: return FILE_ENOTFOUND;
    case STAT_DIR:     return FILE_ETYPE;
    case STAT_LINK:    vunlink(os, path.path);
                       return FILE_OK;
    }
    os_remove(os, scratch, path.path);
    return FILE_OK;
}

static i32 os_rmdir(Os *os, Arena scratch, Real path)
{
    i32 type = os_lstat(os, scratch, path).type;
    if (type != STAT_DIR) {
        return type ? FILE_ETYPE : FILE_ENOTFOUND;
    } else if (!vempty(os, path.path)) {
        return FILE_ENOTEMPTY;
    }
    os_remove(os, scratch, path.path);
    return FILE_OK;
}

static i32 os_rename(Os *os, Arena scratch, Real from, Real to)
{
    i32 was = os_lstat(os, scratch, from).type;
    i32 is  = os_lstat(os, scratch, to).type;
    if (!was || !vfolder(os, to)) {
        return FILE_ENOTFOUND;
    } else if (from.path == to.path) {
        return FILE_OK;
    } else if (was==STAT_DIR && fsunder(from.path, 0, to.path, 0)) {
        return FILE_EDENIED;
    } else if (is && (was==STAT_DIR)!=(is==STAT_DIR)) {
        return FILE_ETYPE;
    } else if (is==STAT_DIR && !vempty(os, to.path)) {
        return FILE_ENOTEMPTY;
    } else if (is) {
        vunlink(os, to.path);
        os_remove(os, scratch, to.path);
    }
    for (VLink *l = os->links; l; l = l->next) {  // itself, or in the folder
        if (fsunder(from.path, 0, l->from, 0)) {
            l->from = concat(&os->mem, to.path, cuthead(l->from, from.path.len));
        }
    }
    if (was != STAT_LINK) {
        os_rename(os, scratch, from.path, to.path);
    }
    return FILE_OK;
}

static Listing os_listlinks(Os *os, Arena *a, Real path, iz max, void (*beat)(void *),
                            void *ctx)
{
    Listing r = {};
    r.ok = os_lstat(os, *a, path).type == STAT_DIR;
    for (Dirent *e = r.ok ? os_list(os, a, path.path, LIST_LINKS) : 0; e;) {
        Dirent *next = e->next;
        if (beat) {
            beat(ctx);
        }
        if (r.len == max) {
            r.more = 1;
            break;
        }
        e->next = r.head;
        r.head  = e;
        r.len++;
        e = next;
    }
    return r;
}

static Str os_realpath(Os *os, Arena *a, Str path)
{
    os->realpaths++;
    path = vfollow(os, a, path);
    if (!path.len || !vlook(os, *a, path)) {
        return {};
    }
    Str r = clone(a, path);
    for (iz i = 0; os->winreal && r.len>1 && r[1]==':' && i < r.len; i++) {
        r.data[i] = r[i]=='/' ? '\\' : r[i];
    }
    return r;
}

// Links are only os_realpath's, so the tree never reaches through one.
static b32 os_removetree(Os *os, Arena, Str path)
{
    for (VFile *f = os->files; f; f = f->next) {
        Str p = f->path;
        if (p==path || (startswith(p, path) && p.len>path.len && p[path.len]=='/')) {
            vletgo(os, f);
            f->exists = 0;
        }
    }
    return 1;
}

static b32 os_copyfile(Os *os, Arena scratch, Str from, Str to)
{
    VFile *src = vfind(os, from, 0);
    VFile *dst = vfind(os, to, 0);
    if (!src || !src->exists || src->isdir || (dst && dst->exists)) {
        return 0;
    }
    return os_write(os, scratch, to, src->data);
}

// $TMPDIR, else /tmp, as the test's environment has it.
static SandboxProbe os_sandboxprobe(Os *, Arena *, Str)
{
    SandboxProbe r = {};
    r.why = "no sandbox in the tests";
    return r;
}

static Slice<Str> os_tempdirs(Os *os, Arena *a)
{
    Slice<Str> r   = {};
    Str        env = os_getenv(os, a, "TMPDIR");
    if (env.len && !(env == "/tmp")) {
        r = push(a, r, env);
    }
    return push(a, r, Str("/tmp"));
}

static Str os_scratchdir(Os *os, Arena *a)
{
    Str dir = concat(a, os_tempdirs(os, a)[0], "/prospero-1");
    os_mkdirs(os, *a, dir);
    return dir;
}

static iz os_lockfile(Os *os, Arena, Str path)
{
    iz slot = -1;
    for (iz i = countof(os->locks)-1; i >= 0; i--) {
        if (os->locks[i].data && os->locks[i]==path) {
            return -1;
        }
        slot = os->locks[i].data ? slot : i;
    }
    if (slot >= 0) {
        os->locks[slot] = clone(&os->mem, path);
    }
    return slot;
}

static iz os_lockfile(Os *os, Arena scratch, Real path)
{
    return vlinked(os, path) ? -1 : os_lockfile(os, scratch, path.path);
}

static void os_unlockfile(Os *os, iz lock)
{
    os->locks[lock] = {};
}

static b32 os_lockheld(Os *os, Arena, Str path)
{
    for (iz i = 0; i < countof(os->locks); i++) {
        if (os->locks[i].data && os->locks[i]==path) {
            return 1;
        }
    }
    return 0;
}

// No processes or standard input: the engine is tested end to end by
// tests/scenarios.py against the real platforms.
static Slice<Str> os_environ(Os *, Arena *) { return {}; }
static Slice<Str> os_launchenv(Os *, Arena *) { return {}; }
static iz    os_stdin(Os *, u8 *, iz) { return 0; }
static Proc *os_spawn(Os *, Spawn *, Arena) { return 0; }
static Proc *os_spawnio(Os *, Spawn *, Arena) { return 0; }
static b32 os_launch(Os *, Arena, Slice<Str>, Str, Slice<Str>, Str, b32) { return 0; }
static b32   os_procwrite(Os *, Proc *, Str) { return 0; }
static void  os_kill(Os *, Proc *, b32) {}
static void  os_letgo(Os *, Proc *) {}
static void  os_procfree(Os *, Proc *) {}
static Proc *os_ptyspawn(Os *, Spawn *, PtySize, iz, Arena) { return 0; }
static Str   os_ptypeek(Os *, Proc *, iz) { return {}; }
static void  os_ptytake(Os *, Proc *, iz) {}
static b32   os_ptyresize(Os *, Proc *, PtySize) { return 0; }
static b32   os_ptybusy(Os *, Proc *) { return 0; }
static b32   os_ptyable(Os *) { return 0; }
static i32   os_ptymode(Os *, Proc *) { return PTY_UNKNOWN; }
static void  os_httpcancel(Os *, Http *) {}
static void  os_httpfree(Os *, Http *) {}

// A plugin's connection whose other side is the test, which posts its
// records: it keeps what was asked of it.
struct Net {
    Str      host;
    i32      port;
    b32      tls;       // from the start
    i32      connectms;
    Mailbox *mbox;
    u64      id;
    i64      room;      // given in all
    i32      begun;     // os_nettls calls
    i32      sends;     // os_netsend calls, and the latest's bytes
    Str      sent;
    b32      shut;
    i32      closes;    // os_netclose calls
};

static Net *os_net(Os *os, NetReq *r, Arena)
{
    if (os->failnet) {
        return 0;
    }
    Net *n = alloc<Net>(&os->mem);
    n->host      = clone(&os->mem, r->host);
    n->port      = r->port;
    n->tls       = r->tls;
    n->connectms = r->connectms;
    n->mbox      = r->mbox;
    n->id        = r->id;
    n->room      = r->room;
    os->net      = n;
    os->nets++;
    return n;
}

static void os_netsend(Os *os, Net *n, Str s)
{
    n->sent = clone(&os->mem, s);
    n->sends++;
}

static void os_nettls(Os *, Net *n)             { n->begun++; }
static void os_netshut(Os *, Net *n)            { n->shut = 1; }
static void os_netroom(Os *, Net *n, i64 more)  { n->room += more; }
static void os_netclose(Os *, Net *n)           { n->closes++; }

static Str   os_lasterr(Os *, Arena *) { return "not supported in tests"; }
static Str   os_endpoint(Os *, Arena *, Str, Str) { return {}; }
static Listener *os_listen(Os *, Arena, Str, Mailbox *) { return 0; }
static b32 os_loopback(Os *, Mailbox *, u32, u64, i32, Str, i32 *) { return 0; }
static Conn *os_connect(Os *, Arena, Str, Mailbox *, u64) { return 0; }
static b32   os_listening(Os *, Arena, Str) { return 0; }

static Listener *os_listenport(Os *os, i32 port, iz lock, Mailbox *, u64, i32, b32 *used,
                               u32)
{
    *used         = os->portbusy;
    os->listening = *used || os->portfault ? 0 : port;
    os->portlock  = os->listening ? lock : -1;
    return os->listening ? (Listener *)os : 0;
}

static b32 os_listenused(Os *, Listener *) { return 0; }

static void os_unlisten(Os *os, Listener *)
{
    os->listening = 0;
    if (os->portlock>=0 && !os->portstays) {
        os_unlockfile(os, os->portlock);
        os->portlock = -1;
    }
}

// A connection whose other side is the test: it keeps what is written.
struct Conn {
    Buf out;
    b32 stalls;  // nothing is taken of it,
    iz  queued;  // so that this much waits
    b32 broken;  // the other side is gone
    b32 chunks;  // the reply comes in chunks
    b32 shut;    // the output ended
    b32 closed;
};

static b32 os_connwrite(Os *, Conn *c, Str s)
{
    if (!c || c->broken || c->shut || c->closed) {
        return 0;
    }
    c->shut = !s.data;
    print(&c->out, s);
    c->queued += c->stalls ? s.len : 0;
    return 1;
}

static u32  os_connfar(Os *, Conn *) { return 0; }
static u32  os_lanaddr(Os *) { return 0xc0a80114; }  // 192.168.1.20
static b32  os_addrours(Os *, u32) { return 1; }
static iz   os_connqueued(Os *, Conn *c) { return c ? c->queued : 0; }
static void os_connclose(Os *, Conn *c)  { if (c) c->closed = 1; }
static Detached os_detach(Os *, Arena, Slice<Str>, Str, Str) { return {}; }
static i32   os_pid(Os *) { return 1; }
static b32   os_pidalive(Os *, i32) { return 0; }
static b32   os_fromterminal(Os *) { return 0; }
static Str   os_hostname(Os *, Arena *) { return "test-host.example"; }
static b32   os_onquit(Os *, Mailbox *, u32) { return 1; }
static i32   os_responsible(Os *, i32) { return 0; }

// A route's response, all of it posted before this returns, so the
// mailbox must hold it. Without a route the request does not start.
static Http *os_http(Os *os, HttpReq *req, Arena)
{
    os->requests++;
    os->request = clone(&os->mem, req->headers);
    VRoute *v = os->routes;
    for (; v && !(v->url==req->url); v = v->next) {}
    if (!v) {
        return 0;
    }

    i32 err = v->err;
    if (!err) {
        b32 same = v->etag.len && find(req->headers, concat(&os->mem,
                       concat(&os->mem, "If-None-Match: ", v->etag), "\r\n"))>=0;
        i32 status = same ? 304 : v->status;
        Buf h(&os->mem, 64 + v->headers.len + v->etag.len);
        print(&h, Str{(u8 *)&status, 4});
        print(&h, v->headers);
        if (v->etag.len) {
            print(&h, "ETag: ");
            print(&h, v->etag);
            print(&h, "\r\n");
        }
        mailpost(req->mbox, HTTP_HEAD, req->id, finish(&h), 1);
        if (!same && v->body.len>req->maxbytes) {
            err = HTTP_ETOOBIG;
        } else if (!same && v->body.len) {
            mailpost(req->mbox, HTTP_BODY, req->id, v->body, 1);
        }
    }
    if (!err && v->open) {
        return (Http *)v;
    }
    Buf d(&os->mem, 32);
    print(&d, Str{(u8 *)&err, 4});
    print(&d, err ? Str("refused") : Str(""));
    mailpost(req->mbox, HTTP_DONE, req->id, finish(&d), 1);
    return (Http *)v;
}

// Route GETs of url to a response.
static VRoute *vroute(Os *os, Str url, i32 status, Str headers, Str body)
{
    VRoute *v = alloc<VRoute>(&os->mem);
    v->url     = clone(&os->mem, url);
    v->status  = status;
    v->headers = clone(&os->mem, headers);
    v->body    = body;
    v->next    = os->routes;
    os->routes = v;
    return v;
}

// A fresh test platform with its own storage carved from the arena. The
// platforms made there before, in what is the arena's free space again,
// are gone, as the tests that made them are done. What those reserved
// and left goes too: all the suite's is more than a 32-bit process has.
static Os *newos(Arena *a, iz cap)
{
    for (Region *r = regions.head, *next = 0; r; r = next) {
        byte *os = (byte *)((OsRegion *)r)->os;
        next = r->next;
        if (os>=a->beg && os<a->end) {
            os_release(0, r);
        }
    }
    Os *os = alloc<Os>(a);
    testclock = 0;
    os->mem = carve(a, cap);
    return os;
}


// Cases that need much scratch work in copies of the room, which is as large
// as the app's for a chart (CHART_MEM, where that is least): with ASan and
// the arena checker, carving one for each case would take longer than most
// tests do.
struct Test {
    Arena perm;
    Arena room;
    i32   run;
    i32   failed;
};

static void printstr(FILE *f, Str s)
{
    fwrite(s.data, 1, (uz)s.len, f);
}

// Compare strings, printing both on mismatch.
static b32 expect(Test *t, Str name, Str got, Str want)
{
    t->run++;
    if (got == want) {
        return 1;
    }
    t->failed++;
    fprintf(stderr, "FAIL: ");
    printstr(stderr, name);
    fprintf(stderr, "\n  got:  [");
    printstr(stderr, got);
    fprintf(stderr, "]\n  want: [");
    printstr(stderr, want);
    fprintf(stderr, "]\n");
    return 0;
}

// Render an integer for comparison with expect.
static Str istr(Arena *a, i64 v)
{
    Buf b(a, 24);
    print(&b, v);
    return finish(&b);
}

#include "test/base_test.cpp"
#include "test/arenacheck_test.cpp"
#include "test/memreport_test.cpp"
#include "test/wide_test.cpp"
#include "test/reap_test.cpp"
#include "test/netns_test.cpp"
#include "test/json_test.cpp"
#include "test/sse_test.cpp"
#include "test/ini_test.cpp"
#include "test/web_test.cpp"
#include "test/mailbox_test.cpp"
#include "test/events_test.cpp"
#include "test/frame_test.cpp"
#include "test/provider_test.cpp"
#include "test/httpreq_test.cpp"
#include "test/phones_test.cpp"
#include "test/phoneserve_test.cpp"
#include "test/anthropic_test.cpp"
#include "test/responses_test.cpp"  // after anthropic_test.cpp: anblocks
#include "test/price_test.cpp"
#include "test/edit_test.cpp"
#include "test/tools_test.cpp"
#include "test/sandboxargs_test.cpp"
#include "test/guard_test.cpp"
#include "test/sandboxguard_test.cpp"  // after guard_test.cpp
#include "test/sandbox_test.cpp"
#include "test/fswork_test.cpp"
#include "test/editjump_test.cpp"
#include "test/fileref_test.cpp"
#include "test/admit_test.cpp"
#include "test/lineinfo_test.cpp"
#include "test/plugin_test.cpp"
#include "test/debug_test.cpp"
#include "test/dwarfvars_test.cpp"
#include "test/debugvisits.cpp"  // after debug_test.cpp
#include "test/wasmvars_test.cpp"
#include "test/compact_test.cpp"
#include "test/playback_test.cpp"
#include "test/search_test.cpp"
#include "test/instructions_test.cpp"
#include "test/memory_test.cpp"
#include "test/skills_test.cpp"
#include "test/command_test.cpp"
#include "test/config_test.cpp"
#include "test/mcp_test.cpp"
#include "test/engine_test.cpp"  // after config's test platform
#include "test/git_test.cpp"     // after engine's: makesessions
#include "test/worktree_test.cpp"
#include "test/gitbox_test.cpp"
#include "test/gitrepo_test.cpp"  // after gitbox_test.cpp: vdirs
#include "test/deploy_test.cpp"
#include "test/host_test.cpp"
#include "test/hostlink_test.cpp"
#include "test/container_test.cpp"
#include "test/eval_test.cpp"
#include "deskhelp.cpp"
#include "test/desktop_test.cpp"
#include "test/image_test.cpp"  // after deskhelp.cpp: dkpng
#include "test/zip_test.cpp"
#include "test/phoneweb_test.cpp"  // after phoneserve_test.cpp and zip_test.cpp
#include "test/pdf_test.cpp"
#include "test/pdfenc_test.cpp"
#include "test/pdfimage_test.cpp"  // after image_test.cpp: fxbaseline, imgdiff
#include "test/pdftext_test.cpp"   // after pdf_test.cpp: pdfbuild
#include "test/delta_test.cpp"
#include "test/relay_test.cpp"  // after config's test platform
#include "test/term_test.cpp"
#include "test/termset_test.cpp"
#include "dbus.cpp"
#include "test/dbus_test.cpp"
#include "test/door_test.cpp"
#if PROSPERO_GUI
#  include "sched.cpp"
#  include "highlight.cpp"
#  include "chart.cpp"
#  include "graph.cpp"
#  include "sankey.cpp"
#  include "diagram.cpp"
#  include "qr.cpp"
#  include "math.cpp"
#  include "doc.cpp"
#  include "layout.cpp"
#  include "view.cpp"
#  include "theme.cpp"
#  include "fonts.cpp"
#  include "place.cpp"
#  include "compose.cpp"
#  include "spell.cpp"
#  include "filewalk.cpp"
#  include "pathpick.cpp"
#  include "sidebar.cpp"
#  include "dock.cpp"
#  include "fileset.cpp"
#  include "palette.cpp"
#  include "modelpick.cpp"
#  include "nav.cpp"
#  include "dropto.cpp"
#  include "a11y.cpp"
#  include "test/sched_test.cpp"
#  include "test/highlight_test.cpp"
#  include "test/chart_test.cpp"
#  include "test/graphcheck.cpp"
#  include "test/sankeycheck.cpp"
#  include "test/diagramcheck.cpp"
#  include "test/graph_test.cpp"
#  include "test/diagram_test.cpp"
#  include "test/flow_test.cpp"
#  include "test/boxes_test.cpp"
#  include "test/plot_test.cpp"
#  include "test/xy_test.cpp"
#  include "test/gitgraph_test.cpp"
#  include "test/sankey_test.cpp"
#  include "test/qr_test.cpp"
#  include "test/math_test.cpp"
#  include "test/doc_test.cpp"
#  include "test/layout_test.cpp"
#  include "test/view_test.cpp"
#  include "test/theme_test.cpp"
#  include "test/thumb_test.cpp"
#  include "test/fonts_test.cpp"
#  include "test/help_test.cpp"
#  include "test/place_test.cpp"
#  include "test/compose_test.cpp"
#  include "test/spell_test.cpp"
#  include "test/filewalk_test.cpp"
#  include "test/pathpick_test.cpp"
#  include "test/sidebar_test.cpp"
#  include "test/dock_test.cpp"
#  include "test/fileset_test.cpp"
#  include "test/palette_test.cpp"
#  include "test/modelpick_test.cpp"
#  include "test/nav_test.cpp"
#  include "test/dropto_test.cpp"
#  include "test/a11y_test.cpp"
#  include "gemma.cpp"
#  include "gemmachat.cpp"
#  include "test/gemma_test.cpp"
#  include "test/gemmachat_test.cpp"
#endif

int main(int argc, char **argv)
{
    iz    cap  = (iz)1<<28;
    iz    big  = (iz)1<<26;
    byte *mem  = (byte *)malloc((uz)cap);
    byte *room = (byte *)malloc((uz)big);
    Test  t    = {};
    t.perm = {mem, mem+cap};
    t.room = {room, room+big};
    arenablank(mem, mem+cap);
    arenablank(room, room+big);
    if (argc==5 && !strcmp(argv[1], "--visits")) {
        return debugvisits(&t.perm, argv+2);
    }

    test_base(&t);
    test_arenacheck(&t);
    test_memreport(&t);
    test_wide(&t);
    test_reap(&t);
    test_netns(&t);
    test_netroutes(&t);
    test_netfilter(&t);
    test_json(&t);
    test_sse(&t);
    test_ini(&t);
    test_web(&t);
    test_mailbox(&t);
    test_fswork(&t);
    test_events(&t);
    test_frame(&t);
    test_remoteask(&t);
    test_remotehello(&t);
    test_provider(&t);
    test_httpreq(&t);
    test_phones(&t);
    test_phoneserve(&t);
    test_anthropic(&t);
    test_aninline(&t);
    test_responses(&t);
    test_price(&t);
    test_edit(&t);
    test_tools(&t);
    test_sandboxargs(&t);
    test_guard(&t);
    test_sandboxguard(&t);
    test_sandbox(&t);
    test_sandboxcache(&t);
    test_editjump(&t);
    test_fileref(&t);
    test_browse(&t);
    test_admit(&t);
    test_lineinfo(&t);
    test_plugin(&t);
    test_debug(&t);
    test_dwarfvars(&t);
    test_wasmvars(&t);
    test_compact(&t);
    test_playback(&t);
    test_search(&t);
    test_instructions(&t);
    test_memory(&t);
    test_skills(&t);
    test_helpskill(&t);
    test_skillpack(&t);
    test_engine(&t);
    test_git(&t);
    test_worktree(&t);
    test_gitbox(&t);
    test_gitsubs(&t);
    test_gitsums(&t);
    test_gitconf(&t);
    test_gitindex(&t);
    test_gitarms(&t);
    test_gitwalk(&t);
    test_gitlimits(&t);
    test_gitleft(&t);
    test_command(&t);
    test_config(&t);
    test_mcp(&t);
    test_deploy(&t);
    test_deploywsl(&t);
    test_deploywslsaid(&t);
    test_host(&t);
    test_hostlink(&t);
    test_container(&t);
    test_eval(&t);
    test_desktop(&t);
    test_image(&t);
    test_imagesize(&t);
    test_zip(&t);
    test_phoneweb(&t);
    test_pdf(&t);
    test_pdfreader(&t);
    test_pdffilters(&t);
    test_pdfdocument(&t);
    test_pdfenc(&t);
    test_pdfimage(&t);
    test_pdftext(&t);
    test_pdftextsweep(&t);
    test_pdflayout(&t);
    test_pdfbudget(&t);
    test_pdfshow(&t);
    test_pdfshowbig(&t);
    test_delta(&t);
    test_relay(&t);
    test_term(&t);
    test_termsecret(&t);
    test_termrun(&t);
    test_termmarks(&t);
    test_termrunstep(&t);
    test_termcmds(&t);
    test_termset(&t);
    test_termrunto(&t);
    test_dbus(&t);
    test_door(&t);
    #if PROSPERO_GUI
    test_sched(&t);
    test_highlight(&t);
    test_chartvalues(&t);
    test_chartformats(&t);
    test_chartparse(&t);
    test_chartreasons(&t);
    test_chartdata(&t);
    test_chartscene(&t);
    test_chartscene2(&t);
    test_chartmarkstyle(&t);
    test_chartoutlines(&t);
    test_chartseries(&t);
    test_chartprep(&t);
    test_chartedges(&t);
    test_charttimes(&t);
    test_chartexpr(&t);
    test_graphsolve(&t);
    test_graphborder(&t);
    test_graphplaces(&t);
    test_graphrules(&t);
    test_graphgroups(&t);
    test_graphtangles(&t);
    test_graphlimits(&t);
    test_diagramparse(&t);
    test_diagramlimits(&t);
    test_diagramscene(&t);
    test_diagramwrap(&t);
    test_diagramlayout(&t);
    test_diagramrules(&t);
    test_flowparse(&t);
    test_flowlimits(&t);
    test_flowlayout(&t);
    test_flowhubs(&t);
    test_flowtip(&t);
    test_flowcuts(&t);
    test_flowscene(&t);
    test_boxesparse(&t);
    test_boxeslayout(&t);
    test_boxesscene(&t);
    test_boxesends(&t);
    test_boxeslimits(&t);
    test_plotparse(&t);
    test_plotscene(&t);
    test_plotlimits(&t);
    test_xyparse(&t);
    test_xyscene(&t);
    test_xylabels(&t);
    test_xylimits(&t);
    test_gitgraphparse(&t);
    test_gitgraphscene(&t);
    test_gitgraphrules(&t);
    test_gitgraphlimits(&t);
    test_sankeycolumns(&t);
    test_sankeyplaces(&t);
    test_sankeyrules(&t);
    test_sankeyparts(&t);
    test_sankeyfill(&t);
    test_sankeylimits(&t);
    test_qr(&t);
    test_sankeyparse(&t);
    test_sankeynames(&t);
    test_sankeyscene(&t);
    test_sankeylarge(&t);
    test_mathlookup(&t);
    test_mathparse(&t);
    test_mathreasons(&t);
    test_mathscene(&t);
    test_mathsame(&t);
    test_mathsane(&t);
    test_doc(&t);
    test_docfront(&t);
    test_docmath(&t);
    test_layout(&t);
    test_layoutimage(&t);
    test_layoutchart(&t);
    test_layoutmath(&t);
    test_view(&t);
    test_viewpanels(&t);
    test_viewphones(&t);
    test_viewcuts(&t);
    test_viewwork(&t);
    test_viewcost(&t);
    test_viewthinking(&t);
    test_viewmsgtime(&t);
    test_viewbrief(&t);
    test_viewwords(&t);
    test_viewtranscript(&t);
    test_viewlines(&t);
    test_theme(&t);
    test_thumb(&t);
    test_fonts(&t);
    test_help(&t);
    test_place(&t);
    test_firstgeom(&t);
    test_compose(&t);
    test_spell(&t);
    test_filewalk(&t);
    test_pathpick(&t);
    test_sidebar(&t);
    test_dock(&t);
    test_fileset(&t);
    test_filekeep(&t);
    test_filereadall(&t);
    test_filefind(&t);
    test_palette(&t);
    test_modelpick(&t);
    test_nav(&t);
    test_dropto(&t);
    test_dropload(&t);
    test_a11y(&t);
    test_a11yname(&t);
    test_a11ytext(&t);
    test_a11ydoc(&t);
    test_gemmanumbers(&t);
    test_gemmakernels(&t);
    test_gemmaattend(&t);
    test_gemmatokens(&t);
    test_gemmagguf(&t);
    test_gemmapack(&t);
    test_gemmarender(&t);
    test_gemmacalls(&t);
    test_gemmacallprefix(&t);
    test_gemmastream(&t);
    test_gemmaargs(&t);
    test_gemmasample(&t);
    test_gemmawarm(&t);
    test_gemmacache(&t);
    test_a11ylog(&t);
    test_viewexport(&t);
    #endif

    fprintf(stderr, "%d tests, %d failed\n", t.run, t.failed);
    return t.failed ? 1 : 0;
}
