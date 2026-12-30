// testfiles: a plugin for Prospero's tests, which calls WASI's functions on
// files and connections itself. What a call does is in a text of commands,
// each up to the next semicolon, its words apart by a space. In a path or a TEXT, %XX is a
// byte in hexadecimal, and % alone is no bytes at all:
//
//     prestat FD [LESS]        "3 /": its name's length, then the name, asked
//                              for with a buffer LESS bytes shorter
//     open FD PATH LOOK OFLAGS RIGHTS FLAGS    the number
//     close FD
//     read FD N, pread FD N OFF                the bytes
//     write FD TEXT, pwrite FD TEXT OFF        how many
//     big FD N                 writes N times the letter x
//     readv FD N M             two buffers, of N and M bytes: "ab|cde"
//     writev FD TEXT TEXT
//     readover FD N            two buffers, the first of 16 bytes over the
//                              very array that says where both are, the
//                              second of N: how many
//     seek FD OFF WHENCE, tell FD              where it is
//     fdstat FD                its type, flags, rights and inherited rights
//     stat FD, pstat FD PATH LOOK              type, size and time in ms
//     same FD PATH LOOK        whether its number is that of the path
//     dir FD CAP COOKIE        bytes given: each entry's name, type and
//                              cookie, one cut as "..."
//     walk FD CAP              all of its entries, by as many calls as it takes
//     size FD N, alloc FD OFF LEN, advise FD ADVICE, sync FD, dsync FD
//     flags FD FLAGS, rights FD, times FD, renumber FD FD
//     mkdir FD PATH, rmdir FD PATH, unlink FD PATH
//     rename FD PATH FD PATH
//     readlink FD PATH CAP     where it leads
//     link FD PATH, symlink FD PATH, ptimes FD PATH
//     poll FD TYPE             the event's error, type and flags
//     polls SUB...             of several, each r or w and a FD, or m and so
//                              many ms from now, or t and a time in ms since
//                              the epoch: "r7=0/5/1", each event's error, bytes
//                              and flags
//     pollover SUB...          the same, the events over the subscriptions
//     recv FD N FLAGS, send FD TEXT FLAGS      as read and write
//     shut FD HOW, accept FD
//     net PORT FLAGS           prospero_net_open to mail.test: the number
//     tls FD, nclose FD        prospero_net_tls, prospero_net_close
//     nread FD N MS, nline FD N MS             prospero_net_read, _line: how
//                              many, and the bytes
//     nwrite FD FLAGS TEXT     prospero_net_write
//     fswrite PATH TEXT        prospero_fs_write
//     fslist PATH              prospero_fs_list: its JSON
//     rawover TEXT             prospero_json_raw of the document's "k", put
//                              over the document from its byte 8 on
//     sleep MS
//
// RIGHTS is any of r, to read, w, to write, and - for neither. What came of
// each is a line of the reply: its name, WASI's error, and if that is 0 what
// the command gives: "open 0 5", "read 0 hello", "open 44". Its tool tf_do
// {text} does so, and so do prospero_init with setting.init, prospero_fini
// with setting.fini, and prospero_search_encode with the query, which log
// the reply: "fini: read 58".
// Build with tests/plugins/build.py.
//
// This is free and unencumbered software released into the public domain.
#include "../../plugins/prospero_util.h"

prospero_manifest("testfiles.json");

#define WASI(name) __attribute((import_module("wasi_snapshot_preview1"), import_name(#name)))

typedef struct { void *buf; i32 len; } Iov;

WASI(fd_advise)               i32 fd_advise(i32, u64, u64, i32);
WASI(fd_allocate)             i32 fd_allocate(i32, u64, u64);
WASI(fd_close)                i32 fd_close(i32);
WASI(fd_datasync)             i32 fd_datasync(i32);
WASI(fd_fdstat_get)           i32 fd_fdstat_get(i32, void *);
WASI(fd_fdstat_set_flags)     i32 fd_fdstat_set_flags(i32, i32);
WASI(fd_fdstat_set_rights)    i32 fd_fdstat_set_rights(i32, u64, u64);
WASI(fd_filestat_get)         i32 fd_filestat_get(i32, void *);
WASI(fd_filestat_set_size)    i32 fd_filestat_set_size(i32, u64);
WASI(fd_filestat_set_times)   i32 fd_filestat_set_times(i32, u64, u64, i32);
WASI(fd_pread)                i32 fd_pread(i32, Iov *, i32, u64, i32 *);
WASI(fd_prestat_get)          i32 fd_prestat_get(i32, void *);
WASI(fd_prestat_dir_name)     i32 fd_prestat_dir_name(i32, u8 *, i32);
WASI(fd_pwrite)               i32 fd_pwrite(i32, Iov *, i32, u64, i32 *);
WASI(fd_read)                 i32 fd_read(i32, Iov *, i32, i32 *);
WASI(fd_readdir)              i32 fd_readdir(i32, void *, i32, u64, i32 *);
WASI(fd_renumber)             i32 fd_renumber(i32, i32);
WASI(fd_seek)                 i32 fd_seek(i32, i64, i32, i64 *);
WASI(fd_sync)                 i32 fd_sync(i32);
WASI(fd_tell)                 i32 fd_tell(i32, i64 *);
WASI(fd_write)                i32 fd_write(i32, Iov *, i32, i32 *);
WASI(path_create_directory)   i32 path_create_directory(i32, u8 *, i32);
WASI(path_filestat_get)       i32 path_filestat_get(i32, i32, u8 *, i32, void *);
WASI(path_filestat_set_times) i32 path_filestat_set_times(i32, i32, u8 *, i32, u64, u64, i32);
WASI(path_link)               i32 path_link(i32, i32, u8 *, i32, i32, u8 *, i32);
WASI(path_open)               i32 path_open(i32, i32, u8 *, i32, i32, u64, u64, i32, i32 *);
WASI(path_readlink)           i32 path_readlink(i32, u8 *, i32, u8 *, i32, i32 *);
WASI(path_remove_directory)   i32 path_remove_directory(i32, u8 *, i32);
WASI(path_rename)             i32 path_rename(i32, u8 *, i32, i32, u8 *, i32);
WASI(path_symlink)            i32 path_symlink(u8 *, i32, i32, u8 *, i32);
WASI(path_unlink_file)        i32 path_unlink_file(i32, u8 *, i32);
WASI(poll_oneoff)             i32 poll_oneoff(void *, void *, i32, i32 *);
WASI(sock_accept)             i32 sock_accept(i32, i32, i32 *);
WASI(sock_recv)               i32 sock_recv(i32, Iov *, i32, i32, i32 *, i32 *);
WASI(sock_send)               i32 sock_send(i32, Iov *, i32, i32, i32 *);
WASI(sock_shutdown)           i32 sock_shutdown(i32, i32);

static Arena perm;
static Str   finitext;

static i64 word(Str *rest)
{
    Cut c   = cut(*rest, ' ');
    b32 neg = startswith(c.head, S("-"));
    i64 v   = 0;
    for (iz i = neg; i < c.head.len; i++) {
        v = v*10 + c.head.data[i] - '0';
    }
    *rest = c.tail;
    return neg ? -v : v;
}

static i32 hex(u8 c)
{
    return c<='9' ? c-'0' : (c|32)-'a'+10;
}

static Str text(Arena *a, Str *rest)
{
    Cut c = cut(*rest, ' ');
    Out o = newout(a);
    *rest = c.tail;
    if (equals(c.head, S("%"))) {
        return (Str){(u8 *)"", 0};
    }
    for (iz i = 0; i < c.head.len; i++) {
        u8 b = c.head.data[i];
        if (b=='%' && i+2<c.head.len) {
            b = (u8)(hex(c.head.data[i+1])<<4 | hex(c.head.data[i+2]));
            i += 2;
        }
        printu8(&o, b);
    }
    return outstr(&o);
}

static i64 get(u8 *p, i32 n)
{
    u64 v = 0;
    for (i32 i = 0; i < n; i++) {
        v |= (u64)p[i] << (8*i);
    }
    return (i64)v;
}

static void printbytes(Out *o, Str s)
{
    if (s.len > 100) {
        printi64(o, s.len);
        print(o, S("..."));
        s = cuthead(s, s.len-1);
    }
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (c == '\n') {
            print(o, S("\\n"));
        } else if (!c) {
            print(o, S("\\0"));
        } else {
            printu8(o, c);
        }
    }
}

static void put(u8 *p, i64 v, i32 n)
{
    for (i32 i = 0; i < n; i++) {
        p[i] = (u8)(v >> (8*i));
    }
}

// Poll what the words of args say, and print the events, which with over
// are put where the subscriptions are.
static i32 polls(Out *o, Arena scratch, Str args, b32 over)
{
    u8  *subs = new(&scratch, 48*32, u8);
    u8  *evs  = over ? subs : new(&scratch, 32*32, u8);
    Str *said = new(&scratch, 32, Str);
    i32  n    = 0;
    i32  got  = 0;
    while (args.len) {
        Cut c   = cut(args, ' ');
        u8 *sub = subs + 48*n;
        u8  k   = c.head.data[0];
        Str num = cuthead(c.head, 1);
        i64 v   = word(&num);
        args    = c.tail;
        put(sub, n, 8);
        sub[8] = k=='r' ? 1 : k=='w' ? 2 : 0;
        put(sub+16, sub[8] ? v : k=='m', 4);
        put(sub+24, sub[8] ? 0 : v*1000000, 8);
        sub[40] = k == 't';
        said[n++] = c.head;
    }
    i32 err = poll_oneoff(subs, evs, n, &got);
    for (i32 i = 0; !err && i<got; i++) {
        u8 *ev = evs + 32*i;
        print(o, i ? S(" ") : S(""));
        print(o, said[get(ev, 8)]);
        print(o, S("="));
        printi64(o, get(ev+8, 2));
        print(o, S("/"));
        printi64(o, get(ev+16, 8));
        print(o, S("/"));
        printi64(o, get(ev+24, 2));
    }
    return err;
}

static void printstat(Out *o, u8 *st)
{
    printi64(o, st[16]);
    print(o, S(" "));
    printi64(o, get(st+32, 8));
    print(o, S(" "));
    printi64(o, get(st+48, 8)/1000000);
}

// Print a buffer's entries, but one that is cut only with cuts. Returns the
// last whole one's cookie, else from.
static i64 printdir(Out *o, u8 *b, i32 n, i64 from, b32 cuts)
{
    for (i32 i = 0; i < n;) {
        i32 len = n-i>=24 ? (i32)get(b+i+16, 4) : n;
        if (len > n-i-24) {
            print(o, cuts ? S(" ...") : S(""));
            break;
        }
        from = get(b+i, 8);
        print(o, S(" "));
        printbytes(o, (Str){b+i+24, len});
        print(o, S("/"));
        printi64(o, b[i+20]);
        if (cuts) {
            print(o, S("/"));
            printi64(o, from);
        }
        print(o, get(b+i+8, 8) ? S("") : S("/no number"));
        i += 24 + len;
    }
    return from;
}

static i32 walk(Out *o, i32 fd, u8 *buf, i32 cap)
{
    for (i64 at = 0;;) {
        i32 n   = 0;
        i32 err = fd_readdir(fd, buf, cap, (u64)at, &n);
        i64 was = at;
        if (err) {
            return err;
        }
        at = printdir(o, buf, n, at, 0);
        if (n<cap || at==was) {
            return 0;
        }
    }
}

// Do what script says, in scratch, and print to o what came of it.
static void run(Out *o, Arena scratch, Str script)
{
    while (script.len) {
        Arena a    = scratch;
        Cut   c    = cut(script, ';');
        Cut   cmd  = cut(trim(c.head), ' ');
        Str   op   = cmd.head;
        Str   args = cmd.tail;
        i32   err  = -1;
        i32   n    = 0;
        i64   v    = -1;     // what it gives: a number,
        Str   out  = {0};    // or bytes
        u8   *st   = 0;      // or a filestat
        Out   more = {0};    // or this
        script = c.tail;

        if (equals(op, S("fswrite"))) {
            Str path = text(&a, &args);
            Str data = text(&a, &args);
            err = prospero_fs_write((char *)path.data, (i32)path.len, data.data,
                                    (i32)data.len, PROSPERO_REPLACE);
        } else if (equals(op, S("fslist"))) {
            Str path = text(&a, &args);
            out.data = allocbytes(&a, 1<<12);
            n        = prospero_fs_list((char *)path.data, (i32)path.len, out.data, 1<<12);
            err      = n<0 ? n : 0;
            out.len  = n<0 || n>1<<12 ? 0 : n;
        } else if (equals(op, S("rawover"))) {
            Str doc  = text(&a, &args);
            out.data = doc.data + 8;
            n        = prospero_json_raw(doc.data, (i32)doc.len, "/k", 2, out.data,
                                         (i32)doc.len - 8);
            err      = n<0 ? n : 0;
            out.len  = n<0 || n>doc.len-8 ? 0 : n;
        } else if (equals(op, S("sleep"))) {
            err = prospero_sleep((i32)word(&args));
        } else if (equals(op, S("polls")) || equals(op, S("pollover"))) {
            Arena b = {0};  // the events' text's, apart from its work
            b.beg = (byte *)allocbytes(&a, 1<<12);
            b.end = b.beg + (1<<12);
            more  = newout(&b);
            err   = polls(&more, a, args, equals(op, S("pollover")));
        } else if (equals(op, S("net"))) {
            i32 port = (i32)word(&args);
            n   = prospero_net_open("mail.test", 9, port, (i32)word(&args));
            err = n<0 ? n : 0;
            v   = n;
        } else {
            i32 fd = (i32)word(&args);
            u8  b[64] = {0};
            if (equals(op, S("prestat"))) {
                err = fd_prestat_get(fd, b);
                out = (Str){allocbytes(&a, 4096), (iz)get(b+4, 4)};
                err = err ? err :
                      fd_prestat_dir_name(fd, out.data, (i32)(out.len - word(&args)));
                err = err ? err : b[0];
                v   = out.len;
            } else if (equals(op, S("open"))) {
                Str path   = text(&a, &args);
                i32 look   = (i32)word(&args);
                i32 oflags = (i32)word(&args);
                Str how    = cut(args, ' ').head;
                args = cut(args, ' ').tail;
                u64 rights = 1<<2 | 1<<5 | 1<<21;  // seek, tell, stat
                for (iz i = 0; i < how.len; i++) {
                    rights |= how.data[i]=='r' ? 1<<1 | 1<<14 :
                              how.data[i]=='w' ? 1<<0 | 1<<6 | 1<<8 | 1<<22 : 0;
                }
                err = path_open(fd, look, path.data, (i32)path.len, oflags, rights,
                                ~(u64)0, (i32)word(&args), &n);
                v   = n;
            } else if (equals(op, S("close"))) {
                err = fd_close(fd);
            } else if (equals(op, S("read")) || equals(op, S("pread"))) {
                i32 cap = (i32)word(&args);
                Iov v1  = {allocbytes(&a, cap+1), cap};
                err = equals(op, S("read")) ? fd_read(fd, &v1, 1, &n)
                                            : fd_pread(fd, &v1, 1, (u64)word(&args), &n);
                out = (Str){(u8 *)v1.buf, n};
            } else if (equals(op, S("recv"))) {
                i32 cap = (i32)word(&args);
                Iov v1  = {allocbytes(&a, cap+1), cap};
                i32 how = -1;  // whose first two bytes it writes
                err = sock_recv(fd, &v1, 1, (i32)word(&args), &n, &how);
                err = !err && how!=-1-0xffff ? -99 : err;
                out = (Str){(u8 *)v1.buf, n};
            } else if (equals(op, S("send"))) {
                Str s  = text(&a, &args);
                Iov v1 = {s.data, (i32)s.len};
                err = sock_send(fd, &v1, 1, (i32)word(&args), &n);
                v   = n;
            } else if (equals(op, S("shut"))) {
                err = sock_shutdown(fd, (i32)word(&args));
            } else if (equals(op, S("accept"))) {
                err = sock_accept(fd, 0, &n);
            } else if (equals(op, S("tls"))) {
                err = prospero_net_tls(fd);
            } else if (equals(op, S("nclose"))) {
                prospero_net_close(fd);
                err = 0;
            } else if (equals(op, S("nread")) || equals(op, S("nline"))) {
                i32 cap = (i32)word(&args);
                i32 ms  = (i32)word(&args);
                out.data = allocbytes(&a, cap+1);
                n   = equals(op, S("nread")) ? prospero_net_read(fd, out.data, cap, ms)
                                             : prospero_net_line(fd, out.data, cap, ms);
                err     = n<0 ? n : 0;
                v       = n;
                out.len = n<0 ? 0 : n;
            } else if (equals(op, S("nwrite"))) {
                i32 how = (i32)word(&args);
                Str s   = text(&a, &args);
                err = prospero_net_write(fd, s.data, (i32)s.len, how);
            } else if (equals(op, S("readv"))) {
                i32 one = (i32)word(&args);
                i32 two = (i32)word(&args);
                Iov v2[] = {{allocbytes(&a, one+1), one}, {allocbytes(&a, two+1), two}};
                err  = fd_read(fd, v2, 2, &n);
                more = newout(&a);
                printbytes(&more, (Str){(u8 *)v2[0].buf, n<one ? n : one});
                print(&more, S("|"));
                printbytes(&more, (Str){(u8 *)v2[1].buf, n<one ? 0 : n-one});
            } else if (equals(op, S("readover"))) {
                i32  two = (i32)word(&args);
                Iov *v2  = new(&a, 2, Iov);
                v2[0] = (Iov){v2, 16};
                v2[1] = (Iov){allocbytes(&a, two+1), two};
                err = fd_read(fd, v2, 2, &n);
                v   = n;
            } else if (equals(op, S("write")) || equals(op, S("pwrite"))) {
                Str s  = text(&a, &args);
                Iov v1 = {s.data, (i32)s.len};
                err = equals(op, S("write")) ? fd_write(fd, &v1, 1, &n)
                                             : fd_pwrite(fd, &v1, 1, (u64)word(&args), &n);
                v   = n;
            } else if (equals(op, S("big"))) {
                i32 len = (i32)word(&args);
                Iov v1  = {allocbytes(&a, len), len};
                __builtin_memset(v1.buf, 'x', (uz)len);
                err = fd_write(fd, &v1, 1, &n);
                v   = n;
            } else if (equals(op, S("writev"))) {
                Str one  = text(&a, &args);
                Str two  = text(&a, &args);
                Iov v2[] = {{one.data, (i32)one.len}, {two.data, (i32)two.len}};
                err = fd_write(fd, v2, 2, &n);
                v   = n;
            } else if (equals(op, S("seek"))) {
                i64 off = word(&args);
                err = fd_seek(fd, off, (i32)word(&args), &v);
            } else if (equals(op, S("tell"))) {
                err = fd_tell(fd, &v);
            } else if (equals(op, S("fdstat"))) {
                err  = fd_fdstat_get(fd, b);
                more = newout(&a);
                printi64(&more, b[0]);
                print(&more, S(" "));
                printi64(&more, get(b+2, 2));
                print(&more, S(" "));
                printi64(&more, get(b+8, 8));
                print(&more, S(" "));
                printi64(&more, get(b+16, 8));
            } else if (equals(op, S("stat"))) {
                err = fd_filestat_get(fd, b);
                st  = b;
            } else if (equals(op, S("pstat"))) {
                Str path = text(&a, &args);
                err = path_filestat_get(fd, (i32)word(&args), path.data, (i32)path.len, b);
                st  = b;
            } else if (equals(op, S("same"))) {
                u8  t[64] = {0};
                Str path  = text(&a, &args);
                err = fd_filestat_get(fd, b);
                err = err ? err : path_filestat_get(fd<4 ? fd : 3, (i32)word(&args), path.data,
                                                    (i32)path.len, t);
                v   = get(b+8, 8) && get(b, 8)==get(t, 8) && get(b+8, 8)==get(t+8, 8);
            } else if (equals(op, S("dir"))) {
                i32 cap  = (i32)word(&args);
                u8 *buf  = allocbytes(&a, cap+1);
                i64 from = word(&args);
                err  = fd_readdir(fd, buf, cap, (u64)from, &n);
                more = newout(&a);
                printi64(&more, n);
                printdir(&more, buf, n, 0, 1);
            } else if (equals(op, S("walk"))) {
                i32 cap = (i32)word(&args);
                u8 *buf = allocbytes(&a, cap+1);
                more = newout(&a);
                err  = walk(&more, fd, buf, cap);
            } else if (equals(op, S("size"))) {
                err = fd_filestat_set_size(fd, (u64)word(&args));
            } else if (equals(op, S("alloc"))) {
                i64 off = word(&args);
                err = fd_allocate(fd, (u64)off, (u64)word(&args));
            } else if (equals(op, S("advise"))) {
                err = fd_advise(fd, 0, 0, (i32)word(&args));
            } else if (equals(op, S("sync"))) {
                err = fd_sync(fd);
            } else if (equals(op, S("dsync"))) {
                err = fd_datasync(fd);
            } else if (equals(op, S("flags"))) {
                err = fd_fdstat_set_flags(fd, (i32)word(&args));
            } else if (equals(op, S("rights"))) {
                err = fd_fdstat_set_rights(fd, 0, 0);
            } else if (equals(op, S("times"))) {
                err = fd_filestat_set_times(fd, 0, 0, 0);
            } else if (equals(op, S("renumber"))) {
                err = fd_renumber(fd, (i32)word(&args));
            } else if (equals(op, S("poll"))) {
                u8 ev[32] = {0};
                b[8]  = (u8)word(&args);
                b[16] = (u8)fd;
                err   = poll_oneoff(b, ev, 1, &n);
                more  = newout(&a);
                printi64(&more, get(ev+8, 2));
                print(&more, S(" "));
                printi64(&more, ev[10]);
                print(&more, S(" "));
                printi64(&more, ev[24]);
            } else {
                Str path = text(&a, &args);
                u8 *p    = path.data;
                i32 len  = (i32)path.len;
                if (equals(op, S("mkdir"))) {
                    err = path_create_directory(fd, p, len);
                } else if (equals(op, S("rmdir"))) {
                    err = path_remove_directory(fd, p, len);
                } else if (equals(op, S("unlink"))) {
                    err = path_unlink_file(fd, p, len);
                } else if (equals(op, S("rename"))) {
                    i32 fd2 = (i32)word(&args);
                    Str to  = text(&a, &args);
                    err = path_rename(fd, p, len, fd2, to.data, (i32)to.len);
                } else if (equals(op, S("readlink"))) {
                    i32 cap = (i32)word(&args);
                    out.data = allocbytes(&a, cap+1);
                    err = path_readlink(fd, p, len, out.data, cap, &n);
                    out.len = n;
                } else if (equals(op, S("link"))) {
                    err = path_link(fd, 0, p, len, fd, p, len);
                } else if (equals(op, S("symlink"))) {
                    err = path_symlink(p, len, fd, p, len);
                } else if (equals(op, S("ptimes"))) {
                    err = path_filestat_set_times(fd, 0, p, len, 0, 0, 0);
                } else {
                    op = S("what?");
                }
            }
            if (st && !err) {
                more = newout(&a);
                printstat(&more, st);
            }
        }

        print(o, o->len ? S("\n") : S(""));
        print(o, op);
        print(o, S(" "));
        printi64(o, err);
        if (!err && v>=0) {
            print(o, S(" "));
            printi64(o, v);
        }
        if (!err && (out.data || more.len)) {
            print(o, S(" "));
            printbytes(o, out);
            print(o, outstr(&more));
        }
    }
}

// The same for a call other than the tool's, logged as what.
static void logged(Arena scratch, Str what, Str script)
{
    Arena a = {0};  // the reply's, past which run has its own
    a.beg = (byte *)allocbytes(&scratch, 1<<16);
    a.end = a.beg + (1<<16);
    Out o = newout(&a);
    run(&o, scratch, script);
    logstr(PROSPERO_INFO, concat(&scratch, what, outstr(&o)));
}

int prospero_init(int len)
{
    (void)len;
    perm     = newarena();
    finitext = jsontext(&perm, INPUT, S("/config/fini"));
    Str script = jsontext(&perm, INPUT, S("/config/init"));
    if (script.len) {
        logged(perm, S("init: "), script);
    }
    return 0;
}

void prospero_fini(void)
{
    if (finitext.len) {
        logged(perm, S("fini: "), finitext);
    }
}

int prospero_tool(int len)
{
    (void)len;
    Arena scratch = perm;
    Str   script  = jsontext(&scratch, INPUT, S("/input/text"));
    Arena a       = {0};
    a.beg = (byte *)allocbytes(&scratch, 1<<16);
    a.end = a.beg + (1<<16);
    Out o = newout(&a);
    run(&o, scratch, script);
    return reply(outstr(&o), 0);
}

int prospero_search_encode(int len)
{
    (void)len;
    Arena scratch = perm;
    logged(scratch, S("encode: "), jsontext(&scratch, INPUT, S("/query")));
    return reply(S("testfiles makes no requests"), 1);
}

int prospero_search_decode(int len)
{
    (void)len;
    return reply(S("testfiles makes no requests"), 1);
}
