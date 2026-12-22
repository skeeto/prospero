// Portable half of the network a Linux run is left where it is limited
// (SBNET_LOCALHOST and SBNET_EXTERNAL): the kernel's messages, read and
// written, what to do about them, and the filter that keeps a run in its
// network. No system calls, so the unit tests cover it on every host;
// main_posix.cpp has the rest (netkeep.cpp).
//
// bwrap gives such a run a network namespace, with a loopback of its own
// and nothing else in it. For localhost, a keeper outside it relays TCP
// between the two loopbacks: for each server on this computer's, a
// socket listens at the same address and port on the run's, and for each
// of the run's own, on this computer's, for the user's browser and the
// other runs. Only loopback addresses are ever listened on or connected
// to, so nothing beyond this computer is reached, or reaches a run.
//
// For external, pasta, from the package passt, takes what leaves the
// run's network and passes it on by sockets of its own out here, as it
// does for Podman. It would so reach this computer too, by any address
// it has but the loopback's, and what listens on them all. So each of
// those the keeper makes the run's own, by a route in the run's network
// which delivers what is sent there in that network itself, on pasta's
// interface, so that pasta never sees it. (Not as an address of the
// run's: those it would also send from.) Which they are, the kernel
// says: they are what this computer's own routes deliver to itself.
//
// This is free and unencumbered software released into the public domain.

// A TCP server that a loopback leads to.
struct NetListen {
    b32 v6;
    u32 ip;    // IPv4: the address, 127.x.y.z, or 0 for every address;
               //   IPv6: 1 for ::1, 0 for every address
    i32 port;
    b32 dual;  // IPv6, every address: it takes IPv4 too
};

static u32 const netloop4 = 0x7f000001;  // 127.0.0.1

static b32 netsame(NetListen *a, NetListen *b)
{
    return a->v6==b->v6 && a->ip==b->ip && a->port==b->port;
}

static b32 netamong(Slice<NetListen> ls, NetListen l)
{
    for (iz i = 0; i < ls.len; i++) {
        if (netsame(&ls[i], &l)) {
            return 1;
        }
    }
    return 0;
}

// Netlink's numbers are in the machine's byte order, addresses and ports
// in the network's. The caller checks the length.
static u32 netget(Str s, iz at, i32 size)
{
    u32 r = 0;
    if (size == 2) {
        u16 v = 0;
        copybytes(&v, s.data+at, 2);
        r = v;
    } else {
        copybytes(&r, s.data+at, 4);
    }
    return r;
}

// Append a number of 1, 2 or 4 bytes in the machine's order.
static void netput(Buf *b, u32 v, i32 size)
{
    u8  one = (u8)v;
    u16 two = (u16)v;
    u8  raw[4];
    if (size == 1) {
        copybytes(raw, &one, 1);
    } else if (size == 2) {
        copybytes(raw, &two, 2);
    } else {
        copybytes(raw, &v, 4);
    }
    print(b, Str{raw, size});
}

static u32 netaddr4(Str s, iz at)
{
    return (u32)s[at]<<24 | (u32)s[at+1]<<16 | (u32)s[at+2]<<8 | s[at+3];
}

enum : i32 {
    NET_MORE,  // read on
    NET_DONE,
    NET_BAD,   // an error of the kernel's, or not a message of its
};

enum : iz {
    NL_HEAD  = 16,  // struct nlmsghdr: len, type, flags, seq, pid
    NL_DIAG  = 72,  // struct inet_diag_msg
    NL_ROUTE = 12,  // struct rtmsg
    NL_ADDR  = 8,   // struct ifaddrmsg
    NL_LINK  = 16,  // struct ifinfomsg
    NL_ATTR  = 4,   // struct rtattr: len, type
};

// Types of message, and their flags (linux/netlink.h, rtnetlink.h)
enum : i32 {
    NLT_ERROR    = 2,
    NLT_DONE     = 3,
    NLT_NEWLINK  = 16,
    NLT_GETLINK  = 18,
    NLT_NEWADDR  = 20,
    NLT_GETADDR  = 22,
    NLT_NEWROUTE = 24,
    NLT_GETROUTE = 26,
    NLT_DIAG     = 20,  // sock_diag's own

    NLF_ASK  = 0x001,
    NLF_ACK  = 0x004,
    NLF_DUMP = 0x300,   // all there are
    NLF_ADD  = 0xc00,   // make it, after any like it
};

struct NetMsg {
    i32 type;
    u32 seq;
    Str body;
};

// Cut the next message off what one read of a netlink socket holds. Zero
// at its end, or where the rest is no message, which *in then keeps.
static b32 netmsg(Str *in, NetMsg *m)
{
    iz n = in->len>=NL_HEAD ? (iz)netget(*in, 0, 4) : 0;
    if (n<NL_HEAD || n>in->len) {
        return 0;
    }
    m->type = (i32)netget(*in, 4, 2);
    m->seq  = netget(*in, 8, 4);
    m->body = takehead(cuthead(*in, NL_HEAD), n-NL_HEAD);
    n   = (n+3) & ~(iz)3;
    *in = cuthead(*in, n<in->len ? n : in->len);
    return 1;
}

// Cut the next attribute off a message's: its type, or -1 at their end.
static i32 netattr(Str *in, Str *data)
{
    iz n = in->len>=NL_ATTR ? (iz)netget(*in, 0, 2) : 0;
    if (n<NL_ATTR || n>in->len) {
        return -1;
    }
    i32 type = (i32)netget(*in, 2, 2);
    *data = takehead(cuthead(*in, NL_ATTR), n-NL_ATTR);
    n   = (n+3) & ~(iz)3;
    *in = cuthead(*in, n<in->len ? n : in->len);
    return type;
}

static Str netwrite(Arena *a, i32 type, i32 flags, u32 seq, Str body)
{
    Buf b(a, NL_HEAD+body.len);
    netput(&b, (u32)(NL_HEAD+body.len), 4);
    netput(&b, (u32)type, 2);
    netput(&b, (u32)flags, 2);
    netput(&b, seq, 4);
    netput(&b, 0, 4);
    print(&b, body);
    return finish(&b);
}

// The kernel's word on request seq in what one read holds: an errno, 0
// if it is done, or -1 for none there.
static i32 netanswered(Str in, u32 seq)
{
    for (NetMsg m = {}; netmsg(&in, &m);) {
        if (m.seq==seq && m.type==NLT_ERROR && m.body.len>=4) {
            return -(i32)netget(m.body, 0, 4);
        }
    }
    return -1;
}

// The question for sock_diag: a family's (AF_INET, AF_INET6) TCP sockets
// that listen, all of them. The body is an inet_diag_req_v2.
static Str netdiagask(Arena *a, u32 seq, i32 family)
{
    enum { TCP = 6, LISTEN = 10, SIZE = 56 };
    Buf b(a, SIZE);
    netput(&b, (u32)family, 1);
    netput(&b, TCP, 1);
    netput(&b, 0, 2);
    netput(&b, 1u<<LISTEN, 4);
    while (b.len < SIZE) {
        putbyte(&b, 0);  // no socket named
    }
    return netwrite(a, NLT_DIAG, NLF_ASK|NLF_DUMP, seq, finish(&b));
}

// One TCP socket from the kernel's sock_diag, a struct inet_diag_msg and
// its attributes, added to *ls if it listens where the loopback leads: on
// 127.0.0.0/8, ::1 or every address, and on no one interface but lo.
static void netdiagone(Arena *a, Str m, Slice<NetListen> *ls)
{
    enum { INET = 2, INET6 = 10, LISTEN = 10, LO = 1, SKV6ONLY = 11 };
    if (m.len<NL_DIAG || m[1]!=LISTEN || (m[0]!=INET && m[0]!=INET6)) {
        return;
    }
    u32 iface = netget(m, 40, 4);
    if (iface && iface!=LO) {
        return;
    }
    NetListen l = {};
    l.port = m[4]<<8 | m[5];
    Str src = takehead(cuthead(m, 8), 16);
    if (m[0] == INET) {
        l.ip = netaddr4(src, 0);
    } else {
        b32 zero = 1;
        for (iz i = 0; i < 10; i++) {
            zero &= !src[i];
        }
        u32 mid = (u32)src[10]<<8 | src[11];
        u32 low = netaddr4(src, 12);
        if (zero && mid==0xffff) {
            l.ip = low;  // an IPv6 socket on an IPv4 address
        } else if (zero && !mid && low<=1) {
            l.v6   = 1;
            l.ip   = low;
            l.dual = !low;
            Str data = {};
            Str at   = cuthead(m, NL_DIAG);
            for (i32 type; (type = netattr(&at, &data)) >= 0;) {
                if (type==SKV6ONLY && data.len && data[0]) {
                    l.dual = 0;
                }
            }
        } else {
            return;
        }
    }
    if (l.port && (l.v6 || !l.ip || l.ip>>24==127)) {
        *ls = push(a, *ls, l);
    }
}

// What one read from a sock_diag socket holds of the answer to request
// seq: NET_MORE, or NET_DONE at its end.
static i32 netdiag(Arena *a, Str in, u32 seq, Slice<NetListen> *ls)
{
    for (NetMsg m = {}; netmsg(&in, &m);) {
        if (m.seq != seq) {
            // An earlier request's, given up on
        } else if (m.type == NLT_DONE) {
            return NET_DONE;
        } else if (m.type == NLT_ERROR) {
            return NET_BAD;
        } else if (m.type == NLT_DIAG) {
            netdiagone(a, m.body, ls);
        }
    }
    return in.len ? NET_BAD : NET_MORE;
}

// What to listen on, on one side, for the servers on the other (ls),
// less those the keeper itself holds there (ours), and the ports in shut
// (sbportshut). Into the run (in), as they are, on every address of its
// loopback for one on every address of this computer; out of it, only on
// this computer's loopback, whatever the run's server took. An IPv6
// socket of the keeper's takes no IPv4, so one that did takes two.
static Slice<NetListen> netwants(Arena *a, Slice<NetListen> ls, Slice<NetListen> ours,
                                 Slice<i32> shut, b32 in)
{
    Slice<NetListen> r = {};
    for (iz i = 0; i < ls.len; i++) {
        NetListen l    = ls[i];
        b32       skip = netamong(ours, l);
        for (iz k = 0; k < shut.len; k++) {
            skip |= shut[k] == l.port;
        }
        if (skip) {
            continue;
        }
        NetListen v4 = {0, in ? 0 : netloop4, l.port, 0};
        b32       two = l.dual;
        l.dual = 0;
        if (!l.ip && !in) {
            l.ip = l.v6 ? 1 : netloop4;
        }
        if (!netamong(r, l)) {
            r = push(a, r, l);
        }
        if (two && !netamong(r, v4)) {
            r = push(a, r, v4);
        }
    }
    return r;
}

enum : i32 {              // linux/rtnetlink.h's RTN_*
    NETR_BEYOND    = 1,   // sent on
    NETR_LOCAL     = 2,   // delivered here
    NETR_BROADCAST = 3,
    NETR_ANYCAST   = 4,
};

// What a route leads to, or an interface's address.
struct NetRoute {
    b32 v6;
    i32 bits;    // of the prefix
    i32 type;    // NETR_*
    u8  ip[16];  // IPv4: the first four
};

// Networks that are no other computer's, whatever this one's routes say.
// pasta takes the IPv4 ones mapped into IPv6 for those they hold, and
// sends to groups, and to all on a link, so that this computer hears it.
static NetRoute const netnever[] = {
    {0,  8, NETR_LOCAL,     {0}},
    {0,  8, NETR_LOCAL,     {127}},
    {0,  4, NETR_BROADCAST, {224}},
    {0, 32, NETR_BROADCAST, {255, 255, 255, 255}},
    {1, 96, NETR_LOCAL,     {0}},  // ::, ::1
    {1, 96, NETR_LOCAL,     {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255}},
    {1,  8, NETR_BROADCAST, {255}},
};

// Every route there is of a family, in any table, or with type
// NLT_GETADDR every address.
static Str netrouteask(Arena *a, u32 seq, i32 type, b32 v6)
{
    enum { INET = 2, INET6 = 10 };
    iz  size = type==NLT_GETADDR ? NL_ADDR : NL_ROUTE;
    Buf b(a, size);
    putbyte(&b, v6 ? (u8)INET6 : (u8)INET);
    while (b.len < size) {
        putbyte(&b, 0);
    }
    return netwrite(a, type, NLF_ASK|NLF_DUMP, seq, finish(&b));
}

// A struct rtmsg, and what follows it for a route by interface tap.
static Str netrouteof(Arena *a, NetRoute *r, i32 tap, b32 make)
{
    enum { INET = 2, INET6 = 10, LOCAL = 255, STATIC = 4, HOST = 254, DST = 1, OIF = 4, METRIC = 6 };
    iz  size = r->v6 ? 16 : 4;
    Buf b(a, 64);
    putbyte(&b, r->v6 ? (u8)INET6 : (u8)INET);
    putbyte(&b, (u8)r->bits);
    netput(&b, 0, 2);
    putbyte(&b, make ? (u8)LOCAL  : (u8)0);      // the table
    putbyte(&b, make ? (u8)STATIC : (u8)0);
    putbyte(&b, make && !r->v6 ? (u8)HOST : (u8)0);
    putbyte(&b, make ? (u8)NETR_LOCAL : (u8)0);
    netput(&b, 0, 4);
    netput(&b, (u32)(NL_ATTR+size), 2);
    netput(&b, DST, 2);
    print(&b, Str{r->ip, size});
    netput(&b, NL_ATTR+4, 2);
    netput(&b, OIF, 2);
    netput(&b, (u32)tap, 4);
    if (make) {
        netput(&b, NL_ATTR+4, 2);
        netput(&b, METRIC, 2);
        netput(&b, 1, 4);  // after the kernel's own there
    }
    return finish(&b);
}

// Ask, of the run's network, that what is sent there be delivered in it.
// By pasta's interface, tap: a socket bound to that sees no route by
// another.
static Str netholdask(Arena *a, u32 seq, NetRoute *r, i32 tap)
{
    return netwrite(a, NLT_NEWROUTE, NLF_ASK|NLF_ACK|NLF_ADD, seq, netrouteof(a, r, tap, 1));
}

// An address in it, as a program would name one.
static NetRoute netsample(NetRoute *r)
{
    NetRoute s = *r;
    s.bits = r->v6 ? 128 : 32;
    if (r->bits < s.bits) {
        s.ip[s.bits/8 - 1] |= 1;
        if (r->v6 && r->ip[0]==255) {
            s.ip[1] = 2;  // all there are on the link
        }
    }
    return s;
}

// Ask where a socket bound to tap would send what is for an address in
// it: one route comes back.
static Str netwhereask(Arena *a, u32 seq, NetRoute *r, i32 tap)
{
    NetRoute s = netsample(r);
    return netwrite(a, NLT_GETROUTE, NLF_ASK, seq, netrouteof(a, &s, tap, 0));
}

// What a message says is this computer's own: what its routes deliver to
// it, or an interface's address, which is announced before the route is
// (an IPv6 one by a second or more, while no one else is found to have
// it). And the route to all the rest. One that delivers everything here
// is a proxy's, for what is marked for it, and says nothing of who has
// an address.
static void netrouteone(Arena *a, NetMsg *m, Slice<NetRoute> *rs)
{
    enum { INET = 2, INET6 = 10, DST = 1, ADDRESS = 1, LOCAL = 2 };
    b32 route = m->type == NLT_NEWROUTE;
    iz  head  = route ? NL_ROUTE : NL_ADDR;
    if ((!route && m->type!=NLT_NEWADDR) || m->body.len<head ||
        (m->body[0]!=INET && m->body[0]!=INET6)) {
        return;
    }
    NetRoute r    = {};
    r.v6          = m->body[0] == INET6;
    iz       size = r.v6 ? 16 : 4;
    r.bits = route ? m->body[1] : (i32)size*8;
    r.type = route ? m->body[7] : (i32)NETR_LOCAL;
    b32 named = 0;
    Str data  = {};
    Str at    = cuthead(m->body, head);
    for (i32 type; (type = netattr(&at, &data)) >= 0;) {
        // Of an interface with a peer, ADDRESS is the peer's
        b32 is = route ? type==DST : type==LOCAL || (type==ADDRESS && !named);
        if (is && data.len==size) {
            copybytes(r.ip, data.data, size);
            named = 1;
        }
    }
    b32 own = r.type==NETR_LOCAL || r.type==NETR_BROADCAST || r.type==NETR_ANYCAST;
    if (r.bits<=size*8 && (own ? named : r.type==NETR_BEYOND && !r.bits)) {
        *rs = push(a, *rs, r);
    }
}

// What one read of a route socket holds: of the answer to request seq,
// or, with none, of what the kernel announces.
static i32 netroutes(Arena *a, Str in, u32 seq, Slice<NetRoute> *rs)
{
    for (NetMsg m = {}; netmsg(&in, &m);) {
        if (seq && m.seq!=seq) {
            // An earlier request's, given up on
        } else if (m.type == NLT_DONE) {
            return NET_DONE;
        } else if (m.type == NLT_ERROR) {
            return NET_BAD;
        } else {
            netrouteone(a, &m, rs);
        }
    }
    return in.len ? NET_BAD : NET_MORE;
}

static Str netlinkask(Arena *a, u32 seq)
{
    static u8 const zero[NL_LINK] = {};
    return netwrite(a, NLT_GETLINK, NLF_ASK|NLF_DUMP, seq, Str{(u8 *)zero, sizeof(zero)});
}

// The interface that pasta made, of those in the run's network, from what
// one read holds: the one that is up, past the loopback. (Kernels put
// others there, for tunnels, all down.) Into *tap, or -1 for more than
// one.
static i32 nettapof(Str in, u32 seq, i32 *tap)
{
    enum { UP = 1, LOOPBACK = 8 };
    for (NetMsg m = {}; netmsg(&in, &m);) {
        if (m.seq != seq) {
            // An earlier request's
        } else if (m.type == NLT_DONE) {
            return NET_DONE;
        } else if (m.type == NLT_ERROR) {
            return NET_BAD;
        } else if (m.type==NLT_NEWLINK && m.body.len>=NL_LINK) {
            u32 flags = netget(m.body, 8, 4);
            if (flags&UP && !(flags&LOOPBACK)) {
                *tap = *tap ? -1 : (i32)netget(m.body, 4, 4);
            }
        }
    }
    return in.len ? NET_BAD : NET_MORE;
}

// The name servers of a resolv.conf, as the C library reads it: with
// none, the one on this computer.
static Slice<Str> netservers(Arena *a, Str conf)
{
    Slice<Str> r = {};
    while (conf.len) {
        Cut line = cut(conf, '\n');
        Str key  = "nameserver";
        conf = line.tail;
        if (!startswith(line.head, key)) {
            continue;
        }
        Str rest = cuthead(line.head, key.len);
        Str word = trimleft(rest);
        iz  n    = 0;
        for (; n<word.len && !whitespace(word[n]); n++) {}
        if (n && word.len<rest.len) {  // else another key, that begins so
            r = push(a, r, takehead(word, n));
        }
    }
    return r.len ? r : push(a, r, Str("127.0.0.1"));
}

// An instruction of a seccomp filter (struct sock_filter): jt or jf is
// how many it skips.
struct NetInsn {
    u16 code;
    u8  jt, jf;
    u32 k;
};

enum { NETNR_URING = 425 };  // io_uring_setup, the same everywhere

// A filter of system calls that refuses what leads out of a network
// namespace:
// - request_key, which the kernel answers with a program it starts
//   outside every one (/sbin/request-key), and for the type dns_resolver
//   (with keyutils installed) that looks a name up on the host's network.
// - Sockets of any but the ordinary families: those between virtual
//   machines and their hosts (vsock) no namespace divides, and with the
//   kernel's loopback for them they reach this computer's own servers.
// - socketcall's sockets, of a family no filter sees, but with calls.
// - io_uring, which makes sockets that no filter sees. Programs do
//   without it in most containers.
// By each architecture's numbers that may run here; a program of any
// other is killed at its first call.
static Slice<NetInsn> netfilter(Arena *a, b32 calls)
{
    // AUDIT_ARCH_*, and the numbers of request_key, socket and
    // socketcall: linux/audit.h, unistd.h
    enum : u32 { NONE = 0xffffffff };
    static struct { u32 arch, key, socket, call; } const archs[] = {
        {0xc000003e, 249,  41, NONE},  // x86-64, x32 too (its bit is masked)
        {0x40000003, 287, 359,  102},  // i386
        {0xc00000b7, 218, 198, NONE},  // aarch64
        {0x40000028, 310, 281, NONE},  // arm
        {0xc0000015, 270, 326,  102},  // ppc64le
        {0x80000015, 270, 326,  102},  // ppc64
        {0x00000014, 270, 326,  102},  // ppc
        {0xc00000f3, 218, 198, NONE},  // riscv64
        {0x80000016, 279, 359,  102},  // s390x
        {0xc0000102, 218, 198, NONE},  // loongarch64
    };
    // Unix, IPv4, IPv6, netlink, and the kernel's crypto (AF_ALG)
    static u32 const families[] = {1, 2, 10, 16, 38};

    enum : u16 { LDW = 0x20, JEQ = 0x15, AND = 0x54, RET = 0x06 };
    enum : u32 {
        ALLOW = 0x7fff0000, ERRNO = 0x00050000, KILL = 0x80000000,
        PERM = 1, AFNOSUPPORT = 97,  // Linux's errnos
    };
    enum : i32 {
        FAMILY = 10,  // the first of families, after the block's own
        NO     = FAMILY + countof(families),
        YES, DENY, LEN,
    };
    Slice<NetInsn> f = {};
    f = push(a, f, NetInsn{LDW, 0, 0, 4});  // seccomp_data.arch
    for (iz i = 0; i < countof(archs); i++) {
        // The first argument's low half is the second in big-endian
        u32  call = calls ? (u32)NONE : archs[i].call;
        u32  arg0 = archs[i].arch&0x40000000 ? 16 : 20;
        auto jeq  = [](i32 at, u32 k, i32 yes, i32 no) {
            return NetInsn{JEQ, (u8)(yes-at-1), (u8)(no-at-1), k};
        };
        NetInsn b[LEN] = {
            jeq(0, archs[i].arch, 1, LEN),
            {LDW, 0, 0, 0},  // seccomp_data.nr
            {AND, 0, 0, ~(u32)0x40000000},
            jeq(3, archs[i].key, DENY, 4),
            jeq(4, NETNR_URING, DENY, 5),
            jeq(5, archs[i].socket, 9, 6),
            jeq(6, call, 7, YES),
            {LDW, 0, 0, arg0},
            jeq(8, 1, NO, YES),  // SYS_SOCKET
            {LDW, 0, 0, arg0},
        };
        for (i32 j = 0; j < countof(families); j++) {
            b[FAMILY+j] = jeq(FAMILY+j, families[j], YES, FAMILY+j+1);
        }
        b[NO]   = {RET, 0, 0, ERRNO | AFNOSUPPORT};
        b[YES]  = {RET, 0, 0, ALLOW};
        b[DENY] = {RET, 0, 0, ERRNO | PERM};
        for (i32 j = 0; j < LEN; j++) {
            f = push(a, f, b[j]);
        }
    }
    return push(a, f, NetInsn{RET, 0, 0, KILL});
}
