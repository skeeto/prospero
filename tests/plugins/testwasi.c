// testwasi: a plugin for Prospero's tests that imports each of WASI
// preview 1's functions itself, without a libc, and offers one tool:
//
//     wasi {mode}   calls them as mode says, replying with what they gave:
//       print       writes lines to descriptors 1 and 2, in pieces, the
//                   last line without its newline; replies "printed"
//       clocks      "res R M, cpu E, monotonic ok"
//       sleep       sleeps args.ms on the monotonic clock: "slept MS,
//                   N events, userdata U, error E"
//       poll        a clock of a minute, with descriptors' events, which
//                   come at once: "N events: USERDATA ERROR TYPE FLAGS, ..."
//       random      "random 16 bytes, not all zero"
//       args        "args C B, environ C B"
//       fds         what each descriptor function gives, by name
//       nosys       what the others give
//       exit        exits, with code 3
//
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero.h"

prospero_manifest("testwasi.json");

#define WASI(name) __attribute((import_module("wasi_snapshot_preview1"), import_name(#name)))

typedef unsigned long long u64;
typedef struct { void *buf; int len; } Iov;

WASI(args_get)                int args_get(int, int);
WASI(args_sizes_get)          int args_sizes_get(int *, int *);
WASI(environ_get)             int environ_get(int, int);
WASI(environ_sizes_get)       int environ_sizes_get(int *, int *);
WASI(clock_res_get)           int clock_res_get(int, u64 *);
WASI(clock_time_get)          int clock_time_get(int, u64, u64 *);
WASI(fd_advise)               int fd_advise(int, u64, u64, int);
WASI(fd_allocate)             int fd_allocate(int, u64, u64);
WASI(fd_close)                int fd_close(int);
WASI(fd_datasync)             int fd_datasync(int);
WASI(fd_fdstat_get)           int fd_fdstat_get(int, void *);
WASI(fd_fdstat_set_flags)     int fd_fdstat_set_flags(int, int);
WASI(fd_fdstat_set_rights)    int fd_fdstat_set_rights(int, u64, u64);
WASI(fd_filestat_get)         int fd_filestat_get(int, void *);
WASI(fd_filestat_set_size)    int fd_filestat_set_size(int, u64);
WASI(fd_filestat_set_times)   int fd_filestat_set_times(int, u64, u64, int);
WASI(fd_pread)                int fd_pread(int, Iov *, int, u64, int *);
WASI(fd_prestat_get)          int fd_prestat_get(int, void *);
WASI(fd_prestat_dir_name)     int fd_prestat_dir_name(int, char *, int);
WASI(fd_pwrite)               int fd_pwrite(int, Iov *, int, u64, int *);
WASI(fd_read)                 int fd_read(int, Iov *, int, int *);
WASI(fd_readdir)              int fd_readdir(int, void *, int, u64, int *);
WASI(fd_renumber)             int fd_renumber(int, int);
WASI(fd_seek)                 int fd_seek(int, long long, int, u64 *);
WASI(fd_sync)                 int fd_sync(int);
WASI(fd_tell)                 int fd_tell(int, u64 *);
WASI(fd_write)                int fd_write(int, Iov *, int, int *);
WASI(path_create_directory)   int path_create_directory(int, char *, int);
WASI(path_filestat_get)       int path_filestat_get(int, int, char *, int, void *);
WASI(path_filestat_set_times) int path_filestat_set_times(int, int, char *, int, u64, u64, int);
WASI(path_link)               int path_link(int, int, char *, int, int, char *, int);
WASI(path_open)               int path_open(int, int, char *, int, int, u64, u64, int, int *);
WASI(path_readlink)           int path_readlink(int, char *, int, char *, int, int *);
WASI(path_remove_directory)   int path_remove_directory(int, char *, int);
WASI(path_rename)             int path_rename(int, char *, int, int, char *, int);
WASI(path_symlink)            int path_symlink(char *, int, int, char *, int);
WASI(path_unlink_file)        int path_unlink_file(int, char *, int);
WASI(poll_oneoff)             int poll_oneoff(void *, void *, int, int *);
WASI(proc_exit)               void proc_exit(int);
WASI(proc_raise)              int proc_raise(int);
WASI(random_get)              int random_get(void *, int);
WASI(sched_yield)             int sched_yield(void);
WASI(sock_accept)             int sock_accept(int, int, int *);
WASI(sock_recv)               int sock_recv(int, Iov *, int, int, int *, int *);
WASI(sock_send)               int sock_send(int, Iov *, int, int, int *);
WASI(sock_shutdown)           int sock_shutdown(int, int);

typedef struct {
    u64            userdata;
    unsigned char  type;
    unsigned char  pad[7];
    union {
        struct { int id; int pad; u64 timeout; u64 precision; short flags; } clock;
        struct { int fd; } fd;
    } u;
} Subscription;

typedef struct {
    u64            userdata;
    unsigned short error;
    unsigned char  type;
    unsigned char  pad[5];
    u64            nbytes;
    unsigned short flags;
    unsigned char  pad2[6];
} Event;

_Static_assert(sizeof(Subscription) == 48, "a subscription is 48 bytes");
_Static_assert(sizeof(Event) == 32, "an event is 32 bytes");

static char out[4096];
static int  outlen;

static void put(char *s, int len)
{
    for (int i = 0; i<len && outlen<(int)sizeof(out); i++) {
        out[outlen++] = s[i];
    }
}

#define L(s) prospero_lit(s)

static void putint(long long v)
{
    char tmp[24];
    int  n   = 0;
    int  neg = v < 0;
    unsigned long long u = neg ? -(unsigned long long)v : (unsigned long long)v;
    do {
        tmp[n++] = (char)('0' + u%10);
        u /= 10;
    } while (u);
    if (neg) {
        put("-", 1);
    }
    while (n) {
        put(&tmp[--n], 1);
    }
}

// "name=value " for a function's result.
static void said(char *name, int len, long long v)
{
    put(name, len);
    put("=", 1);
    putint(v);
    put(" ", 1);
}

static int equal(char *a, int alen, char *b)
{
    int i = 0;
    for (; b[i]; i++) {
        if (i>=alen || a[i]!=b[i]) return 0;
    }
    return i == alen;
}

static long long number(char *s, int len)
{
    long long v = 0;
    for (int i = 0; i<len && s[i]>='0' && s[i]<='9'; i++) {
        v = v*10 + s[i] - '0';
    }
    return v;
}

static int write(int fd, char *s, int n)
{
    Iov iov = {s, n};
    int got = 0;
    return fd_write(fd, &iov, 1, &got);
}

static void print(void)
{
    // A line in pieces, two lines in one write, a line across two buffers
    write(1, L("out "));
    write(1, L("one\n"));
    Iov two[] = {{"err two\nerr th", 14}, {"ree\r\n", 5}};
    int got   = 0;
    fd_write(2, two, 2, &got);
    write(2, L("\n"));  // an empty line
    write(1, L("out last, without its newline"));
    put(L("printed "));
    putint(got);
}

static void clocks(void)
{
    u64 rr = 0, rm = 0, t0 = 0, t1 = 0;
    clock_res_get(0, &rr);
    clock_res_get(1, &rm);
    put(L("res "));
    putint((long long)rr);
    put(" ", 1);
    putint((long long)rm);
    put(L(", cpu "));
    putint(clock_time_get(2, 1, &t0));
    put(L(", monotonic "));
    clock_time_get(1, 1, &t0);
    clock_time_get(1, 1, &t1);
    if (t0 && t1>=t0) {
        put(L("ok"));
    } else {
        put(L("bad"));
    }
    put(L(", realtime "));
    clock_time_get(0, 1, &t0);
    putint((long long)(t0 / 1000000000));
}

static void sleep_(long long ms)
{
    u64 t0 = 0, t1 = 0;
    clock_time_get(1, 1, &t0);
    Subscription s = {0};
    s.userdata         = 42;
    s.type             = 0;
    s.u.clock.id       = 1;
    s.u.clock.timeout  = (u64)ms * 1000000;
    Event e[1] = {0};
    int   n    = 0;
    int   r    = poll_oneoff(&s, e, 1, &n);
    clock_time_get(1, 1, &t1);
    put(L("slept "));
    putint((long long)((t1 - t0) / 1000000));
    put(L(", result "));
    putint(r);
    put(L(", "));
    putint(n);
    put(L(" events, userdata "));
    putint((long long)e[0].userdata);
    put(L(", error "));
    putint(e[0].error);
}

static void poll(void)
{
    Subscription s[4] = {0};
    s[0].userdata = 1;  s[0].type = 0;  s[0].u.clock.id = 1;
    s[0].u.clock.timeout = 60000000000ull;
    s[1].userdata = 2;  s[1].type = 2;  s[1].u.fd.fd = 1;
    s[2].userdata = 3;  s[2].type = 1;  s[2].u.fd.fd = 0;
    s[3].userdata = 4;  s[3].type = 1;  s[3].u.fd.fd = 7;
    Event e[4] = {0};
    int   n    = 0;
    int   r    = poll_oneoff(s, e, 4, &n);
    putint(n);
    put(L(" events, result "));
    putint(r);
    for (int i = 0; i < n; i++) {
        if (i) {
            put(L(", "));
        } else {
            put(L(": "));
        }
        putint((long long)e[i].userdata);
        put(" ", 1);
        putint(e[i].error);
        put(" ", 1);
        putint(e[i].type);
        put(" ", 1);
        putint(e[i].flags);
    }
    put(L("; none: "));
    putint(poll_oneoff(s, e, 0, &n));
    put(L("; a past clock: "));
    s[0].u.clock.timeout = 1;
    s[0].u.clock.flags   = 1;  // absolute
    r = poll_oneoff(s, e, 1, &n);
    putint(r);
    put(" ", 1);
    putint(n);
}

static void random(void)
{
    unsigned char b[16] = {0};
    int r = random_get(b, 16);
    int z = 1;
    for (int i = 0; i < 16; i++) {
        z &= !b[i];
    }
    put(L("random 16 bytes, "));
    if (r) {
        put(L("failed"));
    } else if (z) {
        put(L("all zero"));
    } else {
        put(L("not all zero"));
    }
}

static void args(void)
{
    int ac = -1, ab = -1, ec = -1, eb = -1;
    args_sizes_get(&ac, &ab);
    environ_sizes_get(&ec, &eb);
    put(L("args "));
    putint(ac);
    put(" ", 1);
    putint(ab);
    put(L(", environ "));
    putint(ec);
    put(" ", 1);
    putint(eb);
    put(L(", get "));
    putint(args_get(0, 0));
    put(" ", 1);
    putint(environ_get(0, 0));
}

static void fds(void)
{
    unsigned char st[64];
    u64           off  = 0;
    int           got  = -1;
    char          c[4] = {0};
    Iov           iov  = {c, 4};
    for (int fd = 0; fd < 4; fd++) {
        for (int i = 0; i < 64; i++) st[i] = 0xff;
        int r = fd_fdstat_get(fd, st);
        u64 rights = 0;
        for (int i = 0; i < 8; i++) rights |= (u64)st[8+i] << (8*i);
        put(L("fdstat"));
        putint(fd);
        put("=", 1);
        putint(r);
        if (!r) {
            put("/", 1);
            putint(st[0]);
            put("/", 1);
            putint((long long)rights);
        }
        put(" ", 1);
    }
    for (int i = 0; i < 64; i++) st[i] = 0xff;
    said(L("filestat2"), fd_filestat_get(2, st));
    said(L("filestat2type"), st[16]);
    said(L("filestat3"), fd_filestat_get(3, st));
    said(L("prestat3"), fd_prestat_get(3, st));
    said(L("prestat0"), fd_prestat_get(0, st));
    said(L("prestatname3"), fd_prestat_dir_name(3, c, 4));
    said(L("read0"), fd_read(0, &iov, 1, &got));
    said(L("read0got"), got);
    said(L("read1"), fd_read(1, &iov, 1, &got));
    said(L("write0"), fd_write(0, &iov, 1, &got));
    said(L("write5"), fd_write(5, &iov, 1, &got));
    said(L("seek1"), fd_seek(1, 0, 0, &off));
    said(L("seek4"), fd_seek(4, 0, 0, &off));
    said(L("tell2"), fd_tell(2, &off));
    said(L("close1"), fd_close(1));
    said(L("close9"), fd_close(9));
    said(L("write1after"), write(1, L("still open\n")));
}

static void nosys(void)
{
    unsigned char st[64];
    char          c[4] = {0};
    Iov           iov  = {c, 4};
    int           n    = 0;
    said(L("advise"), fd_advise(1, 0, 0, 0));
    said(L("advise8"), fd_advise(8, 0, 0, 0));
    said(L("allocate"), fd_allocate(1, 0, 0));
    said(L("datasync"), fd_datasync(2));
    said(L("setflags"), fd_fdstat_set_flags(1, 0));
    said(L("setrights"), fd_fdstat_set_rights(1, 0, 0));
    said(L("setsize"), fd_filestat_set_size(1, 0));
    said(L("settimes"), fd_filestat_set_times(1, 0, 0, 0));
    said(L("pread"), fd_pread(0, &iov, 1, 0, &n));
    said(L("pread7"), fd_pread(7, &iov, 1, 0, &n));
    said(L("pwrite"), fd_pwrite(1, &iov, 1, 0, &n));
    said(L("readdir"), fd_readdir(3, st, 64, 0, &n));
    said(L("renumber"), fd_renumber(1, 2));
    said(L("sync"), fd_sync(1));
    said(L("mkdir"), path_create_directory(3, c, 1));
    said(L("pathstat"), path_filestat_get(3, 0, c, 1, st));
    said(L("pathtimes"), path_filestat_set_times(3, 0, c, 1, 0, 0, 0));
    said(L("link"), path_link(3, 0, c, 1, 3, c, 1));
    said(L("open"), path_open(3, 0, c, 1, 0, 0, 0, 0, &n));
    said(L("readlink"), path_readlink(3, c, 1, c, 4, &n));
    said(L("rmdir"), path_remove_directory(3, c, 1));
    said(L("rename"), path_rename(3, c, 1, 3, c, 1));
    said(L("symlink"), path_symlink(c, 1, 3, c, 1));
    said(L("unlink"), path_unlink_file(3, c, 1));
    said(L("raise"), proc_raise(2));
    said(L("yield"), sched_yield());
    said(L("accept"), sock_accept(3, 0, &n));
    said(L("recv"), sock_recv(3, &iov, 1, 0, &n, &n));
    said(L("send"), sock_send(3, &iov, 1, 0, &n));
    said(L("shutdown"), sock_shutdown(3, 0));
}

PROSPERO_EXPORT_(prospero_tool)
int prospero_tool(int len)
{
    char mode[16], num[24];
    int  ml = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/mode"), mode,
                                 (int)sizeof(mode));
    int  nl = prospero_json_raw(PROSPERO_INPUT, prospero_lit("/input/ms"), num,
                                (int)sizeof(num));
    ml = ml>0 && ml<=(int)sizeof(mode) ? ml : 0;
    nl = nl>0 && nl<=(int)sizeof(num) ? nl : 0;
    (void)len;
    outlen = 0;
    if (equal(mode, ml, "print")) {
        print();
    } else if (equal(mode, ml, "clocks")) {
        clocks();
    } else if (equal(mode, ml, "sleep")) {
        sleep_(number(num, nl));
    } else if (equal(mode, ml, "poll")) {
        poll();
    } else if (equal(mode, ml, "random")) {
        random();
    } else if (equal(mode, ml, "args")) {
        args();
    } else if (equal(mode, ml, "fds")) {
        fds();
    } else if (equal(mode, ml, "nosys")) {
        nosys();
    } else if (equal(mode, ml, "exit")) {
        write(1, L("exiting"));
        proc_exit(3);
    } else {
        prospero_reply(prospero_lit("testwasi has no such mode"));
        return 1;
    }
    prospero_reply(out, outlen);
    return 0;
}
