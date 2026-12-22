// A limited network's Linux half (netns.cpp): the kernel's list of TCP
// servers, read, and what to hold for them on the other side.

// A server as "ADDRESS:PORT", an IPv6 one that takes IPv4 too with a "+".
static void netshow1(Buf *b, NetListen l)
{
    if (l.v6) {
        print(b, l.ip ? Str("[::1]") : Str("[::]"));
    } else {
        for (i32 i = 0; i < 4; i++) {
            if (i) putbyte(b, '.');
            print(b, (i64)(l.ip>>(24 - 8*i) & 255));
        }
    }
    putbyte(b, ':');
    print(b, (i64)l.port);
    if (l.dual) putbyte(b, '+');
}

static Str netshow(Arena *a, Slice<NetListen> ls)
{
    Buf b(a, 256);
    for (iz i = 0; i < ls.len; i++) {
        if (i) putbyte(&b, ' ');
        netshow1(&b, ls[i]);
    }
    return finish(&b);
}

static NetListen net4(u32 ip, i32 port)           { return {0, ip, port, 0}; }
static NetListen net6(u32 ip, i32 port, b32 dual) { return {1, ip, port, dual}; }

struct NetDiagTest {
    u8  family = 2;    // AF_INET
    u8  state  = 10;   // TCP_LISTEN
    i32 port   = 80;
    Str addr   = {};   // 4 or 16 bytes
    u32 iface  = 0;
    i32 v6only = -1;   // the attribute, or none
};

// One message of sock_diag's, as the kernel writes it.
static void netdiagput(Buf *b, u32 seq, NetDiagTest m)
{
    iz attr = m.v6only>=0 ? 8+8 : 0;  // one of another type before it
    netput(b, (u32)(16 + 72 + attr), 4);
    netput(b, 20, 2);  // SOCK_DIAG_BY_FAMILY
    netput(b, 2, 2);   // NLM_F_MULTI
    netput(b, seq, 4);
    netput(b, 0, 4);
    putbyte(b, m.family);
    putbyte(b, m.state);
    netput(b, 0, 2);
    putbyte(b, (u8)(m.port>>8));
    putbyte(b, (u8)m.port);
    netput(b, 0, 2);
    for (iz i = 0; i < 16; i++) {
        putbyte(b, i<m.addr.len ? m.addr[i] : (u8)0);
    }
    for (iz i = 0; i < 16; i++) {
        putbyte(b, 0);
    }
    netput(b, m.iface, 4);
    for (iz i = 44; i < 72; i++) {
        putbyte(b, 0);
    }
    if (attr) {
        netput(b, 4+1, 2);  // INET_DIAG_SHUTDOWN, one byte, then padding
        netput(b, 8, 2);
        netput(b, 0, 4);
        netput(b, 4+1, 2);
        netput(b, 11, 2);   // INET_DIAG_SKV6ONLY
        netput(b, (u32)m.v6only, 1);
        netput(b, 0, 2);
        netput(b, 0, 1);
    }
}

// The end of an answer (NLMSG_DONE), or an error's.
static void netdiagend(Buf *b, u32 seq, u32 type)
{
    netput(b, 20, 4);
    netput(b, type, 2);
    netput(b, 2, 2);
    netput(b, seq, 4);
    netput(b, 0, 4);
    netput(b, 0, 4);
}

// One message of a route socket's: a struct rtmsg or ifaddrmsg, then
// attributes of an address each.
static void netrouteput(Buf *b, u32 seq, i32 type, Str head, i32 t1 = 0, Str v1 = {},
                        i32 t2 = 0, Str v2 = {})
{
    iz n = 16 + head.len + (v1.len ? 4+v1.len : 0) + (v2.len ? 4+v2.len : 0);
    netput(b, (u32)n, 4);
    netput(b, (u32)type, 2);
    netput(b, 2, 2);
    netput(b, seq, 4);
    netput(b, 0, 4);
    print(b, head);
    for (i32 i = 0; i < 2; i++) {
        Str v = i ? v2 : v1;
        if (v.len) {
            netput(b, (u32)(4+v.len), 2);
            netput(b, (u32)(i ? t2 : t1), 2);
            print(b, v);
        }
    }
}

// Routes as "TYPE ADDRESS/BITS", the address in hexadecimal.
static Str netrouteshow(Arena *a, Slice<NetRoute> rs)
{
    static Str const types[] = {"?", "beyond", "local", "broadcast", "anycast"};
    Buf b(a, 256);
    for (iz i = 0; i < rs.len; i++) {
        if (i) print(&b, ", ");
        print(&b, types[rs[i].type]);
        putbyte(&b, ' ');
        for (i32 k = 0; k < (rs[i].v6 ? 16 : 4); k++) {
            putbyte(&b, (u8)"0123456789abcdef"[rs[i].ip[k]>>4]);
            putbyte(&b, (u8)"0123456789abcdef"[rs[i].ip[k]&15]);
        }
        putbyte(&b, '/');
        print(&b, (i64)rs[i].bits);
    }
    return finish(&b);
}

// The other limit's half: this computer's own addresses, read from its
// routes, and made the run's.
static void test_netroutes(Test *t)
{
    Arena *a = &t->perm;
    Str    lan  = "\xc0\xa8\x01\x02";
    Str    six  = "\xfd\x01\0\0\0\0\0\0\0\0\0\0\0\0\0\x09";
    {
        // family, bits, source's, tos, table, protocol, scope, type, flags
        static struct { Str name; i32 type; Str head; i32 t1; Str v1; i32 t2; Str v2; Str want; } cases[] = {
            {"an address", 24, "\x02\x20\0\0\xff\x02\xfe\x02\0\0\0\0", 15, "\xff\0\0\0",
             1, "\xc0\xa8\x01\x02", "local c0a80102/32"},
            {"a block", 24, "\x02\x08\0\0\xff\x02\xfe\x02\0\0\0\0", 1, "\x7f\0\0\0", 0, "",
             "local 7f000000/8"},
            {"a broadcast", 24, "\x02\x20\0\0\xff\x02\xfd\x03\0\0\0\0", 1, "\xc0\xa8\x01\xff", 0, "",
             "broadcast c0a801ff/32"},
            {"an anycast", 24, "\x0a\x80\0\0\xff\x02\0\x04\0\0\0\0", 1,
             "\xfd\x01\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 0, "",
             "anycast fd010000000000000000000000000000/128"},
            {"another table's", 24, "\x02\x20\0\0\x0a\x02\xfe\x02\0\0\0\0", 1, "\x0a\x01\x01\x01", 0, "",
             "local 0a010101/32"},
            {"the way out", 24, "\x02\x00\0\0\xfe\x04\0\x01\0\0\0\0", 5, "\xc0\xa8\x01\x01", 0, "",
             "beyond 00000000/0"},
            {"a network beyond", 24, "\x02\x18\0\0\xfe\x02\xfd\x01\0\0\0\0", 1, "\xc0\xa8\x01\0", 0, "", ""},
            {"all of it to a proxy here", 24, "\x02\x00\0\0\x64\x04\xfe\x02\0\0\0\0", 4, "\1\0\0\0", 0, "", ""},
            {"a group's", 24, "\x0a\x08\0\0\xff\x02\0\x05\0\0\0\0", 1,
             "\xff\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 0, "", ""},
            {"a wrong length", 24, "\x02\x20\0\0\xff\x02\xfe\x02\0\0\0\0", 1, "\x7f\0", 0, "", ""},
            {"too long a prefix", 24, "\x02\x21\0\0\xff\x02\xfe\x02\0\0\0\0", 1, "\x7f\0\0\1", 0, "", ""},
            {"one gone", 25, "\x02\x20\0\0\xff\x02\xfe\x02\0\0\0\0", 1, "\xc0\xa8\x01\x02", 0, "", ""},
            // family, bits, flags, scope, interface
            {"an interface's", 20, "\x02\x18\x80\0\2\0\0\0", 1, "\xc0\xa8\x01\x02", 2, "\xc0\xa8\x01\x02",
             "local c0a80102/32"},
            {"one with a peer", 20, "\x02\x20\x80\0\2\0\0\0", 1, "\x0a\0\0\1", 2, "\xc0\xa8\x01\x02",
             "local c0a80102/32"},
            {"that the other way", 20, "\x02\x20\x80\0\2\0\0\0", 2, "\xc0\xa8\x01\x02", 1, "\x0a\0\0\1",
             "local c0a80102/32"},
            {"an IPv6 one, not yet sure", 20, "\x0a\x40\x40\0\2\0\0\0", 1,
             "\xfd\x01\0\0\0\0\0\0\0\0\0\0\0\0\0\x09", 0, "",
             "local fd010000000000000000000000000009/128"},
            {"another family's", 24, "\x07\x20\0\0\xff\x02\xfe\x02\0\0\0\0", 1, "\xc0\xa8\x01\x02", 0, "", ""},
            {"half a head", 24, "\x02\x20\0\0", 0, "", 0, "", ""},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Buf b(a, 256);
            netrouteput(&b, 9, cases[i].type, cases[i].head, cases[i].t1, cases[i].v1,
                        cases[i].t2, cases[i].v2);
            Str             in = finish(&b);
            Slice<NetRoute> rs = {};
            Str name = concat(a, "netroutes reads ", cases[i].name);
            expect(t, name, istr(a, netroutes(a, in, 9, &rs)), istr(a, NET_MORE));
            expect(t, name, netrouteshow(a, rs), cases[i].want);
            rs = {};
            netroutes(a, in, 8, &rs);
            expect(t, name, netrouteshow(a, rs), "");  // another question's
            netroutes(a, in, 0, &rs);
            expect(t, name, netrouteshow(a, rs), cases[i].want);  // announced
        }
    }

    // What the run's network is asked to take reads back as its own, on
    // pasta's interface, after what the kernel has there
    for (i32 v6 = 0; v6 < 2; v6++) {
        NetRoute r = {v6, v6 ? 128 : 32, NETR_BROADCAST, {}};
        copybytes(r.ip, v6 ? six.data : lan.data, v6 ? 16 : 4);
        Str             ask = netholdask(a, 5, &r, 7);
        Slice<NetRoute> rs  = {};
        netroutes(a, ask, 5, &rs);
        expect(t, "netroutes holds", netrouteshow(a, rs),
               v6 ? Str("local fd010000000000000000000000000009/128") : Str("local c0a80102/32"));
        expect(t, "netroutes hold's head", istr(a, netget(ask, 0, 4)==(u32)ask.len &&
               netget(ask, 4, 2)==24 && netget(ask, 6, 2)==0xc05 && ask[16+4]==255 &&
               ask[16+6]==(v6 ? 0 : 254)), "1");
        Str at = cuthead(ask, 16+12), data = {};
        i32 oif = 0, metric = 0;
        for (i32 type; (type = netattr(&at, &data)) >= 0;) {
            oif    = type==4 ? (i32)netget(data, 0, 4) : oif;
            metric = type==6 ? (i32)netget(data, 0, 4) : metric;
        }
        expect(t, "netroutes hold's place", istr(a, oif==7 && metric==1 && !at.len), "1");
    }

    // The address asked about for each
    {
        Slice<NetRoute> rs = {};
        for (iz i = 0; i < countof(netnever); i++) {
            NetRoute r = netnever[i];
            rs = push(a, rs, netsample(&r));
        }
        NetRoute one = {0, 32, NETR_LOCAL, {192, 168, 1, 2}};
        rs = push(a, rs, netsample(&one));
        expect(t, "netroutes samples", netrouteshow(a, rs),
               "local 00000001/32, local 7f000001/32, broadcast e0000001/32, broadcast ffffffff/32, "
               "local 00000000000000000000000000000001/128, "
               "local 00000000000000000000ffff00000001/128, "
               "broadcast ff020000000000000000000000000001/128, local c0a80102/32");
        Str ask = netwhereask(a, 6, &one, 7);
        expect(t, "netroutes asks where", istr(a, netget(ask, 4, 2)==26 && netget(ask, 6, 2)==1 &&
               ask[16+1]==32 && !ask[16+4] && !ask[16+7]), "1");
    }

    // The kernel's word on a request
    {
        Buf b(a, 128);
        netput(&b, 36, 4);  // the errno, negative, then the request's head
        netput(&b, 2, 2);
        netput(&b, 0, 2);
        netput(&b, 5, 4);
        netput(&b, 0, 4);
        netput(&b, (u32)-17, 4);
        for (i32 i = 0; i < 4; i++) netput(&b, 0, 4);
        Str in = finish(&b);
        expect(t, "netroutes errno", istr(a, netanswered(in, 5)), "17");
        expect(t, "netroutes another's errno", istr(a, netanswered(in, 6)), "-1");
        expect(t, "netroutes no word", istr(a, netanswered({}, 5)), "-1");
        Buf c(a, 64);
        netdiagend(&c, 5, 2);
        expect(t, "netroutes done", istr(a, netanswered(finish(&c), 5)), "0");
    }

    // Pasta's interface among a new network's
    {
        // family, type, index, flags, change
        Str lo   = "\0\0\x04\x03\1\0\0\0\x49\0\1\0\0\0\0\0";
        Str sit  = "\0\0\x08\x03\2\0\0\0\x80\0\0\0\0\0\0\0";
        Str tap  = "\0\0\1\0\3\0\0\0\x43\x10\1\0\0\0\0\0";
        Str also = "\0\0\1\0\4\0\0\0\x43\x10\1\0\0\0\0\0";
        for (i32 n = 0; n < 4; n++) {
            Buf b(a, 256);
            netrouteput(&b, 3, 16, lo);
            if (n > 0) netrouteput(&b, 3, 16, sit);
            if (n > 1) netrouteput(&b, 3, 16, tap);
            if (n > 2) netrouteput(&b, 3, 16, also);
            netdiagend(&b, 3, 3);
            i32 got = 0;
            i32 r   = nettapof(finish(&b), 3, &got);
            expect(t, "netroutes interface", istr(a, r==NET_DONE ? got : -9),
                   n<2 ? Str("0") : n<3 ? Str("3") : Str("-1"));
        }
    }

    // resolv.conf, as the C library reads it
    {
        static struct { Str conf, want; } cases[] = {
            {"", "127.0.0.1"},
            {"nameserver 127.0.0.53\noptions edns0\nsearch lan\n", "127.0.0.53"},
            {"# nameserver 1.1.1.1\n nameserver 2.2.2.2\nnameserver\t3.3.3.3  # home\n", "3.3.3.3"},
            {"nameserver 1.1.1.1\nnameserver   ::1\r\nnameserver fe80::1%eth0", "1.1.1.1 ::1 fe80::1%eth0"},
            {"nameserver\nnameserver \nnameservers 1.1.1.1\nnameserver1.1.1.1\n", "127.0.0.1"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Slice<Str> r = netservers(a, cases[i].conf);
            Buf b(a, 128);
            for (iz k = 0; k < r.len; k++) {
                if (k) putbyte(&b, ' ');
                print(&b, r[k]);
            }
            expect(t, "netservers", finish(&b), cases[i].want);
        }
    }
}

// What a filter says of a system call, as the kernel runs it: its value,
// or -1 where it is not whole.
static i64 netfiltered(Slice<NetInsn> f, u32 arch, u32 nr, u32 lo, u32 hi)
{
    // struct seccomp_data, by its words: the arguments are 64 bits each
    b32 little  = !!(arch & 0x40000000);
    u32 data[6] = {nr, arch, 0, 0, little ? lo : hi, little ? hi : lo};
    u32 acc     = 0;
    for (iz i = 0; i>=0 && i<f.len; i++) {
        NetInsn in = f[i];
        switch (in.code) {
        case 0x20: if (in.k&3 || in.k/4>=6) return -1; acc = data[in.k/4]; break;
        case 0x54: acc &= in.k; break;
        case 0x15: i += acc==in.k ? in.jt : in.jf; break;
        case 0x06: return in.k;
        default:   return -1;
        }
    }
    return -1;
}

// The filter on each architecture, of which a host runs but its own.
static void test_netfilter(Test *t)
{
    Arena *a = &t->perm;
    // The numbers as unistd.h has them, apart from the filter's: read,
    // socket, request_key, connect and socketcall, or 0
    static struct { Str name; u32 arch, read, sock, key, con, call; } const cases[] = {
        {"x86-64",  0xc000003e,  0,  41, 249,  42,   0},
        {"x32",     0xc000003e,  0x40000000, 0x40000000+41, 0x40000000+249, 0x40000000+42, 0},
        {"i386",    0x40000003,  3, 359, 287, 362, 102},
        {"aarch64", 0xc00000b7, 63, 198, 218, 203,   0},
        {"arm",     0x40000028,  3, 281, 310, 283,   0},
        {"ppc64le", 0xc0000015,  3, 326, 270, 328, 102},
        {"ppc64",   0x80000015,  3, 326, 270, 328, 102},
        {"ppc",     0x00000014,  3, 326, 270, 328, 102},
        {"riscv64", 0xc00000f3, 63, 198, 218, 203,   0},
        {"s390x",   0x80000016,  3, 359, 279, 362, 102},
        {"loongarch64", 0xc0000102, 63, 198, 218, 203, 0},
    };
    i64 allow = 0x7fff0000, perm = 0x50001, family = 0x50061;
    for (i32 calls = 0; calls < 2; calls++) {
        Slice<NetInsn> f = netfilter(a, calls);
        for (iz i = 0; i < countof(cases); i++) {
            auto is = [&](Str what, u32 nr, u32 lo, u32 hi, i64 want) {
                Str name = concat(a, concat(a, concat(a, "netfilter ", cases[i].name), " "), what);
                expect(t, name, istr(a, netfiltered(f, cases[i].arch, nr, lo, hi)), istr(a, want));
            };
            is("reads", cases[i].read, 0, 0, allow);
            is("connects", cases[i].con, 3, 0, allow);
            is("asks for no key", cases[i].key, 0x1000, 0x7fff, perm);
            is("has no io_uring", (cases[i].read&0x40000000) + 425, 8, 0, perm);
            static u32 const ordinary[] = {1, 2, 10, 16, 38};
            for (iz k = 0; k < countof(ordinary); k++) {
                is("makes sockets", cases[i].sock, ordinary[k], 0, allow);
            }
            static u32 const others[] = {0, 3, 17, 31, 40, 42, 0xffffffff};
            for (iz k = 0; k < countof(others); k++) {
                is("but of no other family", cases[i].sock, others[k], 0, family);
                is("nor by what an int drops", cases[i].sock, others[k], 2, family);
            }
            if (cases[i].call) {
                is("socketcall", cases[i].call, 1, 0, calls ? allow : family);
                is("socketcall connects", cases[i].call, 3, 0, allow);
            }
        }
        expect(t, "netfilter elsewhere", istr(a, netfiltered(f, 0xc0009026, 1, 0, 0)),
               istr(a, 0x80000000ll));
    }
}

static void test_netns(Test *t)
{
    Arena *a = &t->perm;
    Str    v4loop = "\x7f\x00\x00\x01";
    Str    v4any  = "\x00\x00\x00\x00";

    // The question: a header, then the family, TCP, and listening alone
    {
        Str q = netdiagask(a, 7, 10);
        expect(t, "netns ask", istr(a, q.len==72 && netget(q, 0, 4)==72 && netget(q, 4, 2)==20 &&
               netget(q, 6, 2)==0x301 && netget(q, 8, 4)==7 && q[16]==10 && q[17]==6 &&
               netget(q, 20, 4)==1<<10), "1");
        b32 zero = 1;
        for (iz i = 24; i < q.len; i++) {
            zero &= !q[i];
        }
        expect(t, "netns ask names no socket", istr(a, zero), "1");
    }

    // Each kind of address: those the loopback leads to, and no other
    {
        static struct { Str name; NetDiagTest m; Str want; } cases[] = {
            {"loopback", {2, 10, 8080, "\x7f\x00\x00\x01"}, "127.0.0.1:8080"},
            {"another of its block", {2, 10, 65535, "\x7f\x09\x08\x07"}, "127.9.8.7:65535"},
            {"every address", {2, 10, 1, ""}, "0.0.0.0:1"},
            {"the LAN's", {2, 10, 80, "\xc0\xa8\x01\x02"}, ""},
            {"just past the block", {2, 10, 80, "\x80\x00\x00\x01"}, ""},
            {"IPv6 loopback", {10, 10, 80, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\1", 0, 1}, "[::1]:80"},
            {"IPv6 loopback, said not v6only",
             {10, 10, 80, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\1", 0, 0}, "[::1]:80"},
            {"every IPv6 address", {10, 10, 80, "", 0, 1}, "[::]:80"},
            {"every address of both", {10, 10, 80, "", 0, 0}, "[::]:80+"},
            {"every address, not said", {10, 10, 80, ""}, "[::]:80+"},
            {"IPv4 on an IPv6 socket",
             {10, 10, 80, "\0\0\0\0\0\0\0\0\0\0\xff\xff\x7f\0\0\1", 0, 0}, "127.0.0.1:80"},
            {"the LAN's so", {10, 10, 80, "\0\0\0\0\0\0\0\0\0\0\xff\xff\xc0\xa8\1\2"}, ""},
            {"a link's IPv6", {10, 10, 80, "\xfe\x80\0\0\0\0\0\0\0\0\0\0\0\0\0\1"}, ""},
            {"almost ::1", {10, 10, 80, "\0\0\0\0\0\0\0\0\1\0\0\0\0\0\0\1"}, ""},
            {"::2", {10, 10, 80, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\2"}, ""},
            {"on lo alone", {2, 10, 80, "", 1}, "0.0.0.0:80"},
            {"on another interface alone", {2, 10, 80, "", 2}, ""},
            {"connected", {2, 1, 80, "\x7f\x00\x00\x01"}, ""},
            {"no port", {2, 10, 0, "\x7f\x00\x00\x01"}, ""},
            {"another family", {1, 10, 80, "\x7f\x00\x00\x01"}, ""},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Buf b(a, 256);
            netdiagput(&b, 3, cases[i].m);
            netdiagend(&b, 3, 3);
            Slice<NetListen> ls = {};
            i32 r    = netdiag(a, finish(&b), 3, &ls);
            Str name = concat(a, "netns lists ", cases[i].name);
            expect(t, name, netshow(a, ls), cases[i].want);
            expect(t, name, istr(a, r), istr(a, NET_DONE));
        }
    }

    // An answer in parts, one with an earlier question's before it
    {
        Buf b(a, 512);
        netdiagput(&b, 4, {2, 10, 9, v4loop});
        netdiagend(&b, 4, 3);
        netdiagput(&b, 5, {2, 10, 10, v4loop});
        netdiagput(&b, 5, {2, 10, 11, v4any});
        Slice<NetListen> ls = {};
        expect(t, "netns first part", istr(a, netdiag(a, finish(&b), 5, &ls)), istr(a, NET_MORE));
        Buf c(a, 512);
        netdiagput(&c, 5, {2, 10, 12, v4loop});
        netdiagend(&c, 5, 3);
        expect(t, "netns last part", istr(a, netdiag(a, finish(&c), 5, &ls)), istr(a, NET_DONE));
        expect(t, "netns parts", netshow(a, ls), "127.0.0.1:10 0.0.0.0:11 127.0.0.1:12");
    }

    // An error of the kernel's, and what is no message
    {
        Slice<NetListen> ls = {};
        Buf b(a, 64);
        netdiagend(&b, 5, 2);
        expect(t, "netns error", istr(a, netdiag(a, finish(&b), 5, &ls)), istr(a, NET_BAD));
        Buf c(a, 256);
        netdiagput(&c, 5, {10, 10, 80, "", 0, 0});
        Str whole = finish(&c);
        b32 bad   = 1;
        for (iz n = 1; n < whole.len; n++) {
            Str cut = clone(a, takehead(whole, n));  // its own block, for the sanitizer
            bad &= netdiag(a, cut, 5, &ls) == NET_BAD;
        }
        expect(t, "netns cut short", istr(a, bad), "1");
        expect(t, "netns cut short lists none", istr(a, ls.len), "0");
        expect(t, "netns nothing", istr(a, netdiag(a, {}, 5, &ls)), istr(a, NET_MORE));

        // An attribute that says it is longer than its message, or empty
        for (u8 len = 0; len < 40; len += 39) {
            Str m = clone(a, whole);
            m[16+72] = len;
            m[16+73] = 0;
            ls = {};
            netdiag(a, m, 5, &ls);
            expect(t, "netns odd attribute", netshow(a, ls), "[::]:80+");
        }
    }

    // What to hold: this computer's servers in the run, as they are
    {
        NetListen here[] = {
            net4(netloop4, 80), net4(0, 81), net4(0x7f000005, 82), net6(1, 83, 0),
            net6(0, 84, 0), net6(0, 85, 1), net4(netloop4, 22), net4(0, 5432),
        };
        Slice<NetListen> ls   = {here, countof(here), countof(here)};
        i32              no[] = {22, 5432};
        Slice<i32>       shut = {no, countof(no), countof(no)};
        expect(t, "netns into the run", netshow(a, netwants(a, ls, {}, shut, 1)),
               "127.0.0.1:80 0.0.0.0:81 127.0.0.5:82 [::1]:83 [::]:84 [::]:85 0.0.0.0:85");

        // The run's, here, on the loopback alone
        expect(t, "netns out of the run", netshow(a, netwants(a, ls, {}, shut, 0)),
               "127.0.0.1:80 127.0.0.1:81 127.0.0.5:82 [::1]:83 [::1]:84 [::1]:85 127.0.0.1:85");

        // But for what the keeper itself holds there
        NetListen        held[] = {net4(0, 81), net6(0, 85, 0)};
        Slice<NetListen> ours   = {held, countof(held), countof(held)};
        expect(t, "netns not its own", netshow(a, netwants(a, ls, ours, shut, 1)),
               "127.0.0.1:80 127.0.0.5:82 [::1]:83 [::]:84");
    }

    // One port on two addresses: each once
    {
        NetListen here[] = {net4(0, 80), net6(0, 80, 1), net4(netloop4, 80), net6(1, 80, 0)};
        Slice<NetListen> ls = {here, countof(here), countof(here)};
        expect(t, "netns once each in", netshow(a, netwants(a, ls, {}, {}, 1)),
               "0.0.0.0:80 [::]:80 127.0.0.1:80 [::1]:80");
        expect(t, "netns once each out", netshow(a, netwants(a, ls, {}, {}, 0)),
               "127.0.0.1:80 [::1]:80");
    }

    // The ports never opened: those that lead beyond, and the hidden ones
    {
        SbGuardPath hidden[] = {{"7000", GUARDP_TCP}, {"/run/x", GUARDP_FILE},
                                {"0", GUARDP_TCP}, {"70000", GUARDP_TCP}, {"x", GUARDP_TCP}};
        SandboxPlan p = {};
        p.sockets = {hidden, countof(hidden), countof(hidden)};
        Slice<i32> shut = sbportshut(a, &p);
        Buf b(a, 64);
        for (iz i = 0; i < shut.len; i++) {
            print(&b, (i64)shut[i]);
            putbyte(&b, ' ');
        }
        expect(t, "netns ports shut", finish(&b), "22 25 53 631 7000 ");
    }
}
