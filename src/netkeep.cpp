// Linux: what brings a sandboxed run the network it is left where that
// is limited (netns.cpp says how, and has the portable half). A part of
// main_posix.cpp.
//
// The outer host forks a keeper before it becomes bwrap (netstart), and
// bwrap passes the inner host the other end of a socket pair (--net-fd).
// Inside, the inner host sends the run's network namespace over it, and
// a hold on itself, and waits (netask): only the answer "ok" lets the
// command start, and an end of file, or anything else, refuses it.
// (bwrap's own --block-fd takes an end of file as go.)
//
// The keeper stays outside, in this computer's network. It forks a
// maker, which joins the run's namespaces and does one thing there: it
// makes sockets, for the keeper to use, as a socket stays in the network
// it was made in. The rights over that network that some calls take, a
// port below 1024 among them, the keeper has as the owner of the run's
// user namespace. Neither starts a program in there, nor heeds what one
// sends but to pass it on.
//
// For external, the keeper starts pasta, which joins that network too,
// and then, before the command starts, makes this computer's own
// addresses the run's (nethold), and any it gains later. It asks the
// kernel where it would send to each, and refuses the run if that is not
// to the run itself. Names go on working: a name server on this computer
// alone answers at its address in the run too (netname).
//
// None of them is confined, as the run is, whose fence keeps its
// programs from tracing them. Those may kill one, as they may any of the
// user's processes, and lose their network by it: each of the keeper and
// the maker ends pasta as the other ends. But one that stops the keeper
// keeps pasta, and an address gained meanwhile is not held.
//
// The keeper's parent is the reaper, or init, never bwrap: it is
// orphaned at once. It ends with the inner host, the command's shell
// since: what that left running, the reaper kills. It is in a session of
// its own, and ignores the stops that a run is asked to end with, so
// that the command keeps its network as it ends.

enum : i32 {
    NETSIDE_HERE,  // this computer's network
    NETSIDE_RUN,   // the run's
};

enum : i32 {
    NET_HELD  = 1024,   // listeners the keeper holds on a side
    NET_CONNS = 4096,   // connections it relays at once: more wait
    NET_NAMES = 8,      // name servers of this computer's
    NET_ASKS  = 1024,   // questions to them at once, if descriptors allow
    NET_FILES = 2*NET_CONNS + 2*NET_HELD + NET_ASKS + 64,
    NET_BATCH = 64,     // sockets the maker makes at once
    NET_CHUNK = 1<<18,  // bytes passed on at once
};

// The kernel's own, written out as netns.cpp's are: the release engines'
// toolchain, musl's, has no linux/ headers.
enum : i32 {
    NLP_ROUTE = 0,  // netlink's protocols (linux/netlink.h)
    NLP_DIAG  = 4,
    NLP_XFRM  = 6,

    NLG_ADDR4  = 0x010,  // rtnetlink's groups (linux/rtnetlink.h)
    NLG_ROUTE4 = 0x040,
    NLG_ADDR6  = 0x100,
    NLG_ROUTE6 = 0x400,

    NSFS_USERNS = 0xb701,  // NS_GET_USERNS (linux/nsfs.h)

    XFRM_NEWPOLICY = 0x13,  // linux/xfrm.h
    XFRM_OUT       = 1,
    XFRM_BLOCK     = 1,
};

#ifndef SO_BINDTOIFINDEX  // Linux 5.0
#  define SO_BINDTOIFINDEX 62
#endif
#ifndef SYS_pidfd_send_signal  // 5.1
#  define SYS_pidfd_send_signal 424
#endif
#ifndef SYS_pidfd_open  // 5.3
#  define SYS_pidfd_open 434
#endif

struct NlAddr {  // struct sockaddr_nl
    u16 family;
    u16 pad;
    u32 pid;
    u32 groups;
};
static_assert(sizeof(NlAddr) == 12);

struct XfrmPolicy {  // struct xfrm_userpolicy_info
    u8  daddr[16];   // its selector
    u8  saddr[16];
    u16 dport, dportmask;
    u16 sport, sportmask;
    u16 family;
    u8  dbits, sbits;
    u8  proto;
    i32 ifindex;
    u32 user;
    u64 softbytes, hardbytes;  // its limits, ~0 for none
    u64 softpackets, hardpackets;
    u64 times[4];
    u64 used[4];
    u32 priority;
    u32 index;
    u8  dir;
    u8  action;
    u8  flags;
    u8  share;       // 0: any
};
static_assert(sizeof(XfrmPolicy) == 164 + (alignof(XfrmPolicy)==8)*4);

struct NetHeld {
    NetListen on;
    i32       fd;
};

// A connection passed on. What waits to be, the kernel holds.
struct NetConn {
    NetConn *next;
    i32      fd[2];    // the one accepted, and the one it leads to
    b32      waiting;  // the second still connects
    b32      full[2];  // what came from fd[i] waits for room in the other
    b32      eof[2];   // no more comes from fd[i], and the other knows
};

// A name server of this computer's, at its address in the run too.
struct NetName {
    struct sockaddr_storage at;
    socklen_t               len;
    i32                     fd;  // there, for datagrams
};

// A question to one, passed on.
struct NetAsk {
    i64                     at;    // when
    i32                     name;  // into NetKeep.names
    i32                     fd;    // here, where the answer comes
    struct sockaddr_storage from;
    socklen_t               len;
};

struct NetKeep {
    i32        net;      // SBNET_LOCALHOST or SBNET_EXTERNAL
    i32        run;      // a pidfd: the inner host
    i32        maker;    // its socket
    i32        route[2]; // by side, the kernel's sockets for what it is
    u32        seq;      //   asked: localhost's sock_diag, external's rtnetlink
    NetHeld    held[2][NET_HELD];
    i32        nheld[2];
    NetConn   *conns;
    NetConn   *spare;
    i32        nconns;
    u8        *chunk;    // NET_CHUNK bytes

    // localhost
    Slice<i32> shut;     // ports never opened

    // external
    i32        pasta;    // a pidfd, or -1
    i32        pastapid; // a child of the keeper's, not waited for
    i32        said;     // what it writes, or -1
    i32        tap;      // its interface in the run's network, by number
    i32        policy;   // the socket for that network's xfrm policies
    i32        events;   // this computer's addresses as they come, or -1
    NetName    names[NET_NAMES];
    i32        nnames;
    NetAsk     asks[NET_ASKS];  // those not answered, in no order
    i32        nasks;
    i32        most;     // of them: one more ends the oldest
};

struct NetMake {
    i32 family, type, protocol, n;
};

// Send bytes over a unix socket, with up to NET_BATCH descriptors.
static b32 netsend(i32 s, Str data, i32 *fds, i32 nfds)
{
    struct iovec  io  = {data.data, (uz)data.len};
    struct msghdr msg = {};
    union {
        struct cmsghdr align;
        char           buf[CMSG_SPACE(NET_BATCH*sizeof(i32))];
    } ctl = {};
    msg.msg_iov    = &io;
    msg.msg_iovlen = 1;
    if (nfds) {
        msg.msg_control    = ctl.buf;
        msg.msg_controllen = (socklen_t)CMSG_SPACE((uz)nfds*sizeof(i32));  // musl's type
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type  = SCM_RIGHTS;
        c->cmsg_len   = (socklen_t)CMSG_LEN((uz)nfds*sizeof(i32));
        copybytes(CMSG_DATA(c), fds, nfds*(iz)sizeof(i32));
    }
    ssize_t n;
    while ((n = sendmsg(s, &msg, MSG_NOSIGNAL))<0 && errno==EINTR) {}
    return n == data.len;
}

// Receive one message and its descriptors, up to NET_BATCH, close-on-exec,
// those it lacks -1: the bytes received, 0 at the end, -1 if it failed.
// Into *pid, the sender's, as it is in this process's pid namespace, of a
// socket that asks for it (SO_PASSCRED).
static iz netrecv(i32 s, void *buf, iz cap, i32 *fds, i32 nfds, i32 *pid = 0)
{
    struct iovec  io  = {buf, (uz)cap};
    struct msghdr msg = {};
    union {
        struct cmsghdr align;
        char           buf[CMSG_SPACE(NET_BATCH*sizeof(i32)) + CMSG_SPACE(sizeof(struct ucred))];
    } ctl = {};
    msg.msg_iov        = &io;
    msg.msg_iovlen     = 1;
    msg.msg_control    = ctl.buf;
    msg.msg_controllen = sizeof(ctl.buf);
    for (i32 i = 0; i < nfds; i++) {
        fds[i] = -1;
    }
    ssize_t n;
    while ((n = recvmsg(s, &msg, MSG_CMSG_CLOEXEC))<0 && errno==EINTR) {}
    if (n < 0) {
        return -1;
    }
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
        if (pid && c->cmsg_level==SOL_SOCKET && c->cmsg_type==SCM_CREDENTIALS) {
            struct ucred who = {};
            copybytes(&who, CMSG_DATA(c), sizeof(who));
            *pid = who.pid;
        }
        if (c->cmsg_level!=SOL_SOCKET || c->cmsg_type!=SCM_RIGHTS) {
            continue;
        }
        i32 got = (i32)((c->cmsg_len - CMSG_LEN(0))/sizeof(i32));
        for (i32 i = 0; i < got; i++) {
            i32 fd = -1;
            copybytes(&fd, CMSG_DATA(c)+i*(iz)sizeof(i32), sizeof(fd));
            if (i < nfds) {
                fds[i] = fd;
            } else {
                close(fd);
            }
        }
    }
    return n;
}

// Make m.n sockets, close-on-exec and non-blocking, all or none: an errno.
static i32 netmakeall(NetMake m, i32 *fds)
{
    for (i32 i = 0; i < m.n; i++) {
        fds[i] = socket(m.family, m.type|SOCK_CLOEXEC|SOCK_NONBLOCK, m.protocol);
        if (fds[i] < 0) {
            i32 err = errno;
            while (i-- > 0) {
                close(fds[i]);
            }
            return err;
        }
    }
    return 0;
}

// The maker: in the run's network for good, and the user namespace that
// owns it, it answers each NetMake with an errno, and with the sockets
// where that is zero, until the keeper is gone. A pidfd sent with one is
// a process to end then, with no answer.
[[noreturn]] static void netmake(i32 s, i32 netns)
{
    i32 userns = ioctl(netns, NSFS_USERNS);
    i32 err    = userns<0 || setns(userns, CLONE_NEWUSER) || setns(netns, CLONE_NEWNET) ? errno : 0;
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);  // still, whatever joining them did
    prctl(PR_SET_PDEATHSIG, SIGCONT, 0, 0, 0);  // to end with the keeper though stopped
    close(userns);
    close(netns);

    // ping works here where it does out there, which is the user's group,
    // but in a new network no one's
    i32 ping = open("/proc/sys/net/ipv4/ping_group_range", O_WRONLY|O_CLOEXEC);
    if (ping >= 0) {
        dprintf(ping, "%d %d\n", (int)getegid(), (int)getegid());
        close(ping);
    }
    i32 pasta = -1;
    b32 ok    = netsend(s, Str{(u8 *)&err, sizeof(err)}, 0, 0) && !err;
    while (ok) {
        NetMake m = {};
        i32     fds[NET_BATCH];
        if (netrecv(s, &m, sizeof(m), fds, 1) != sizeof(m)) {
            break;
        } else if (fds[0] >= 0) {
            pasta = fds[0];
            continue;
        } else if (m.n<1 || m.n>NET_BATCH) {
            break;
        }
        err = netmakeall(m, fds);
        ok  = netsend(s, Str{(u8 *)&err, sizeof(err)}, fds, err ? 0 : m.n);
        for (i32 i = 0; !err && i<m.n; i++) {
            close(fds[i]);
        }
    }
    if (pasta >= 0) {
        syscall(SYS_pidfd_send_signal, pasta, SIGKILL, (void *)0, 0u);
    }
    _exit(0);
}

// Make m.n sockets on a side, up to NET_BATCH, all or none, with errno.
static b32 netsockets(NetKeep *k, i32 side, NetMake m, i32 *fds)
{
    i32 err = 0;
    if (side == NETSIDE_HERE) {
        err   = netmakeall(m, fds);
        errno = err;
        return !err;
    } else if (!netsend(k->maker, Str{(u8 *)&m, sizeof(m)}, 0, 0) ||
               netrecv(k->maker, &err, sizeof(err), fds, m.n) != sizeof(err)) {
        shutdown(k->maker, SHUT_RDWR);  // a late answer would pass for the next one's
        errno = EPIPE;
        return 0;
    } else if (err) {
        errno = err;
        return 0;
    }
    b32 all = 1;
    for (i32 i = 0; i < m.n; i++) {
        all &= fds[i] >= 0;  // cut short where there was no room for them
    }
    for (i32 i = 0; !all && i<m.n; i++) {
        close(fds[i]);
    }
    errno = all ? 0 : EMFILE;
    return all;
}

// Put a question to the kernel, and hand each read of what it answers to
// take (NET_*) until that is done. Zero if the kernel would not say.
template<typename Take>
static b32 netquestion(i32 fd, Arena *a, Str ask, Take take)
{
    iz  cap = 1<<15;  // as large as the kernel makes one
    u8 *buf = allocbytes(a, cap);
    if (send(fd, ask.data, (uz)ask.len, 0) != ask.len) {
        return 0;
    }
    for (i32 r = NET_MORE; r != NET_DONE;) {
        struct pollfd p = {fd, POLLIN, 0};
        if (r==NET_BAD || poll(&p, 1, 1000)<=0) {
            return 0;
        }
        ssize_t n = recv(fd, buf, (uz)cap, MSG_TRUNC);
        r = n<=0 || n>cap ? (i32)NET_BAD : take(Str{buf, (iz)n});
    }
    return 1;
}

// Every TCP server on a side that its loopback leads to. Zero if the
// kernel would not say.
static b32 netlist(NetKeep *k, Arena *a, i32 side, Slice<NetListen> *ls)
{
    static i32 const families[] = {AF_INET, AF_INET6};
    b32 ok = 1;
    *ls = {};
    for (iz f = 0; ok && f<countof(families); f++) {
        u32 seq = ++k->seq;
        ok = netquestion(k->route[side], a, netdiagask(a, seq, families[f]), [&](Str in) {
            return netdiag(a, in, seq, ls);
        });
    }
    return ok;
}

static socklen_t netsockaddr(struct sockaddr_storage *ss, NetListen *l)
{
    *ss = {};
    if (l->v6) {
        struct sockaddr_in6 in6 = {};
        in6.sin6_family = AF_INET6;
        in6.sin6_port   = htons((u16)l->port);
        in6.sin6_addr   = l->ip ? in6addr_loopback : in6addr_any;
        copybytes(ss, &in6, sizeof(in6));
        return sizeof(in6);
    }
    struct sockaddr_in in = {};
    in.sin_family      = AF_INET;
    in.sin_port        = htons((u16)l->port);
    in.sin_addr.s_addr = htonl(l->ip);
    copybytes(ss, &in, sizeof(in));
    return sizeof(in);
}

static void netaddress(NetName *n, b32 v6, u8 *ip, i32 port)
{
    struct sockaddr_in  in  = {};
    struct sockaddr_in6 in6 = {};
    in.sin_family   = AF_INET;
    in.sin_port     = htons((u16)port);
    in6.sin6_family = AF_INET6;
    in6.sin6_port   = htons((u16)port);
    copybytes(&in.sin_addr, ip, 4);
    copybytes(&in6.sin6_addr, ip, 16);
    n->at  = {};
    n->len = v6 ? (socklen_t)sizeof(in6) : (socklen_t)sizeof(in);
    if (v6) {
        copybytes(&n->at, &in6, sizeof(in6));
    } else {
        copybytes(&n->at, &in, sizeof(in));
    }
}

// Whether a socket now listens there: the address may be taken, as by the
// side's own server on the same port.
static b32 netlisten(i32 fd, NetListen *l)
{
    i32 on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    if (l->v6) {
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &on, sizeof(on));
    }
    struct sockaddr_storage ss;
    socklen_t len = netsockaddr(&ss, l);
    return !bind(fd, (struct sockaddr *)&ss, len) && !listen(fd, SOMAXCONN);
}

// Hold on each side what the servers on the other ask for, and no more.
// Zero, with nothing changed, if the kernel would not say what those are.
static b32 netsync(NetKeep *k, Arena scratch)
{
    Slice<NetListen> ls[2]   = {};
    Slice<NetListen> ours[2] = {};
    for (i32 side = 0; side < 2; side++) {
        if (!netlist(k, &scratch, side, &ls[side])) {
            return 0;
        }
        for (i32 i = 0; i < k->nheld[side]; i++) {
            ours[side] = push(&scratch, ours[side], k->held[side][i].on);
        }
    }
    for (i32 side = 0; side < 2; side++) {
        Slice<NetListen> want = netwants(&scratch, ls[!side], ours[!side], k->shut,
                                         side==NETSIDE_RUN);
        i32 n = 0;
        for (i32 i = 0; i < k->nheld[side]; i++) {
            NetHeld h = k->held[side][i];
            if (netamong(want, h.on)) {
                k->held[side][n++] = h;
            } else {
                close(h.fd);
            }
        }
        k->nheld[side] = n;

        Slice<NetListen> add[2] = {};  // IPv4, IPv6
        for (iz i = 0; i < want.len; i++) {
            if (!netamong(ours[side], want[i])) {
                add[want[i].v6] = push(&scratch, add[want[i].v6], want[i]);
            }
        }
        for (i32 v6 = 0; v6 < 2; v6++) {
            for (iz i = 0; i < add[v6].len;) {
                i32     fds[NET_BATCH];
                iz      room = NET_HELD - k->nheld[side];
                iz      left = add[v6].len - i;
                NetMake m    = {v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0, NET_BATCH};
                m.n = left<m.n ? (i32)left : m.n;
                m.n = room<m.n ? (i32)room : m.n;
                if (!m.n || !netsockets(k, side, m, fds)) {
                    break;
                }
                for (i32 j = 0; j < m.n; j++, i++) {
                    if (netlisten(fds[j], &add[v6][i])) {
                        k->held[side][k->nheld[side]++] = {add[v6][i], fds[j]};
                    } else {
                        close(fds[j]);
                    }
                }
            }
        }
    }
    return 1;
}

// End a connection, *at its place in the list: with a reset, or as both
// its ends did.
static void netclose(NetKeep *k, NetConn **at, b32 reset)
{
    NetConn *c = *at;
    for (i32 i = 0; i < 2; i++) {
        if (c->fd[i] < 0) {
            continue;
        } else if (reset) {
            struct linger l = {1, 0};
            setsockopt(c->fd[i], SOL_SOCKET, SO_LINGER, &l, sizeof(l));
        }
        close(c->fd[i]);
    }
    *at      = c->next;
    c->next  = k->spare;
    k->spare = c;
    k->nconns--;
}

static b32 netloops(struct sockaddr_storage *ss)
{
    struct sockaddr_in  in  = {};
    struct sockaddr_in6 in6 = {};
    copybytes(&in,  ss, sizeof(in));
    copybytes(&in6, ss, sizeof(in6));
    return ss->ss_family==AF_INET  ? ntohl(in.sin_addr.s_addr)>>24 == 127 :
           ss->ss_family==AF_INET6 ? !!IN6_IS_ADDR_LOOPBACK(&in6.sin6_addr) : 0;
}

// Take what waits at a listener on a side, each on to the address on the
// other that it came to on this: one of the loopback's, or of a name
// server's (netname). Zero to leave the listeners alone for a while.
static b32 netaccept(NetKeep *k, Arena *perm, i32 side, i32 listener)
{
    while (k->nconns < NET_CONNS) {
        i32 fd = accept4(listener, 0, 0, SOCK_NONBLOCK|SOCK_CLOEXEC);
        if (fd < 0) {
            return errno==EAGAIN || errno==EINTR || errno==ECONNABORTED;
        }
        struct sockaddr_storage to = {};
        socklen_t len = sizeof(to);
        i32       out = -1;
        b32       ok  = !getsockname(fd, (struct sockaddr *)&to, &len) &&
                        (k->net==SBNET_EXTERNAL || netloops(&to)) &&
                        netsockets(k, !side, {to.ss_family, SOCK_STREAM, 0, 1}, &out);
        NetConn *c = k->spare;
        if (c) {
            k->spare = c->next;
        } else {
            c = alloc<NetConn>(perm);
        }
        *c = {k->conns, {fd, ok ? out : -1}, 1, {}, {}};
        k->conns = c;
        k->nconns++;
        i32 on = 1;
        setsockopt(fd,  IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
        setsockopt(out, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
        if (!ok || (connect(out, (struct sockaddr *)&to, len) && errno!=EINPROGRESS)) {
            netclose(k, &k->conns, 1);
        }
    }
    return 1;
}

// Pass on what it can, both ways. Zero once both ends have closed, -1
// where one broke off.
static i32 netpump(NetConn *c, u8 *chunk)
{
    if (c->waiting) {
        i32       err = 0;
        socklen_t len = sizeof(err);
        if (getsockopt(c->fd[1], SOL_SOCKET, SO_ERROR, &err, &len) || err) {
            return -1;
        }
        c->waiting = 0;
    }
    for (i32 i = 0; i < 2; i++) {
        if (c->eof[i]) {
            continue;
        }
        ssize_t got  = recv(c->fd[i], chunk, NET_CHUNK, MSG_PEEK);
        ssize_t sent = 0;
        if (!got) {
            c->eof[i] = 1;
            shutdown(c->fd[!i], SHUT_WR);
        } else if (got > 0) {
            sent = send(c->fd[!i], chunk, (uz)got, MSG_NOSIGNAL);
        }
        if ((got<0 || sent<0) && errno!=EAGAIN && errno!=EINTR) {
            return -1;
        } else if (sent>0 && recv(c->fd[i], 0, (uz)sent, MSG_TRUNC)!=sent) {
            return -1;  // what was sent is dropped here
        }
        c->full[i] = got>0 && sent<got;
    }
    return !c->eof[0] || !c->eof[1];
}

// What the keeper ignores, as a run asked to end so keeps its network
// until it has.
static i32 const netstops[] = {SIGTERM, SIGINT, SIGHUP, SIGPIPE};

// Read what pasta says, into *b if given: left unread, it would wait.
static void netsaid(NetKeep *k, Buf *b)
{
    ssize_t n = k->said<0 ? -1 : read(k->said, k->chunk, NET_CHUNK);
    if (n > 0) {
        if (b) {
            print(b, Str{k->chunk, (iz)n});
        }
    } else if (k->said>=0 && (!n || (errno!=EAGAIN && errno!=EINTR))) {
        close(k->said);
        k->said = -1;
    }
}

// Start pasta on the network of process run, and wait until it is whole
// there. Why not, or empty.
static Str netpasta(NetKeep *k, Arena *a, Str path, i32 run)
{
    // It writes its pid as it is done, to a file of /tmp's: SELinux and
    // AppArmor let it write there, and maybe not to a pipe of this one's.
    // The file has no name, and is its standard input: commands write
    // /tmp too, and a link in its place would have it, unconfined, empty
    // any other. (AppArmor logs that it may make none there: it does not)
    i32 file = open("/tmp", O_TMPFILE|O_RDWR|O_CLOEXEC, 0600);
    if (file < 0) {
        char name[] = "/tmp/prospero-net-XXXXXX";
        file = mkostemp(name, O_CLOEXEC);
        if (file < 0) {
            return "no file in /tmp for pasta to say it has started";
        }
        unlink(name);
    }
    i32 out[2] = {-1, -1};
    if (pipe2(out, O_CLOEXEC)) {
        close(file);
        return "no pipe for pasta";
    }
    Buf num(a, 16);
    print(&num, (i64)run);
    char const *exe    = cstr(a, path);
    char const *argv[] = {
        "pasta", "--foreground", "--quiet", "--config-net", "-P", "/proc/self/fd/0",
        // This computer's own servers it would else bring in: by the
        // gateway's address, and by the loopback's; and the run's out
        "--no-map-gw", "-T", "none", "-U", "none", "-t", "none", "-u", "none",
        // Nor watch for the network's end, whose directory in /proc
        // Fedora's SELinux policy won't have it open: it quit at once.
        // The keeper and the maker end it.
        "--no-netns-quit",
        cstr(a, finish(&num)), 0,
    };
    char const *envp[] = {"LC_ALL=C", 0};
    pid_t pid = fork();
    if (!pid) {
        // An old one never ends by itself. (AppArmor's profile for it
        // drops this, so that the maker ends it too)
        prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);
        dup2(file, 0);
        dup2(out[1], 1);
        dup2(out[1], 2);
        for (iz i = 0; i < countof(netstops); i++) {
            signal(netstops[i], SIG_DFL);
        }
        execve(exe, (char *const *)argv, (char *const *)envp);
        _exit(127);
    }
    close(out[1]);
    fcntl(out[0], F_SETFL, O_NONBLOCK);
    k->said     = out[0];
    k->pastapid = pid;
    k->pasta    = pid>0 ? (i32)syscall(SYS_pidfd_open, pid, 0u) : -1;

    Str why = {};
    NetMake end = {};
    if (k->pasta<0 || !netsend(k->maker, Str{(u8 *)&end, sizeof(end)}, &k->pasta, 1)) {
        why = "no process for pasta";
    }
    Buf said(a, 1<<12);
    i64 by = monotonic() + 10000000;
    for (b32 up = 0; !up && !why.len;) {
        struct pollfd p[] = {{k->pasta, POLLIN, 0}, {k->run, POLLIN, 0}, {k->said, POLLIN, 0}};
        poll(p, countof(p), 1);
        netsaid(k, &said);
        u8      pidtext[16];
        ssize_t n = pread(file, pidtext, sizeof(pidtext), 0);
        up = n>0 && pidtext[n-1]=='\n';
        if (!up && p[0].revents) {
            netsaid(k, &said);
            Str text = trim(finish(&said));
            for (iz i = 0; i < text.len; i++) {
                text[i] = text[i]<' ' ? (u8)';' : text[i];
            }
            text = takehead(text, text.len<300 ? text.len : 300);
            why = text.len ? concat(a, "pasta: ", text) : Str("pasta ended");
        } else if (!up && p[1].revents) {
            why = "the run ended";
        } else if (!up && monotonic()>by) {
            why = "pasta took too long";
        }
    }
    close(file);
    return why;
}

// End it, as the keeper itself ends.
static void netpastaend(NetKeep *k)
{
    if (k->pastapid > 0) {
        sendsignal(k->pastapid, SIGKILL, 0);
        while (waitpid(k->pastapid, 0, 0)<0 && errno==EINTR) {}
        k->pastapid = 0;
    }
}

// Ask the kernel one thing, and wait for the read that begins with its
// answer. Empty if it would not say.
static Str nettell(i32 fd, Arena *a, Str ask, u32 seq)
{
    iz  cap = 1<<13;
    u8 *buf = allocbytes(a, cap);
    if (send(fd, ask.data, (uz)ask.len, 0) != ask.len) {
        return {};
    }
    for (;;) {
        struct pollfd p = {fd, POLLIN, 0};
        ssize_t       n = poll(&p, 1, 1000)>0 ? recv(fd, buf, (uz)cap, 0) : 0;
        if (n <= 0) {
            return {};
        }
        NetMsg m  = {};
        Str    in = {buf, (iz)n};
        if (netmsg(&in, &m) && m.seq==seq) {
            return Str{buf, (iz)n};
        }
    }
}

// All that is this computer's own, as the kernel has it now, and what
// leads beyond. Zero if it would not say.
static b32 netown(NetKeep *k, Arena *a, Slice<NetRoute> *rs)
{
    b32 ok = 1;
    for (i32 i = 0; ok && i<4; i++) {
        u32 seq = ++k->seq;
        Str ask = netrouteask(a, seq, i&1 ? NLT_GETADDR : NLT_GETROUTE, i>>1);
        ok = netquestion(k->route[NETSIDE_HERE], a, ask, [&](Str in) {
            return netroutes(a, in, seq, rs);
        });
    }
    return ok;
}

// The interface pasta made in the run's network: 0 if none, -1 if there
// are more, or the kernel would not say.
static i32 nettap(NetKeep *k, Arena scratch)
{
    i32 tap = 0;
    u32 seq = ++k->seq;
    b32 ok  = netquestion(k->route[NETSIDE_RUN], &scratch, netlinkask(&scratch, seq), [&](Str in) {
        return nettapof(in, seq, &tap);
    });
    return ok ? tap : -1;
}

// Refuse the run what goes to an address of more computers than one: a
// socket bound to an interface sends that past every route.
static void netrefuse(NetKeep *k, Arena scratch, NetRoute *r)
{
    XfrmPolicy p = {};
    copybytes(p.daddr, r->ip, r->v6 ? 16 : 4);
    p.family      = r->v6 ? AF_INET6 : AF_INET;
    p.dbits       = (u8)r->bits;
    p.proto       = r->v6 ? IPPROTO_UDP : 0;  // neighbors are found by ICMPv6
    p.softbytes   = ~(u64)0;
    p.hardbytes   = ~(u64)0;
    p.softpackets = ~(u64)0;
    p.hardpackets = ~(u64)0;
    p.dir         = XFRM_OUT;
    p.action      = XFRM_BLOCK;
    u32 seq = ++k->seq;
    Str ask = netwrite(&scratch, XFRM_NEWPOLICY, NLF_ASK|NLF_ACK|NLF_ADD, seq,
                       Str{(u8 *)&p, sizeof(p)});
    nettell(k->policy, &scratch, ask, seq);  // netheld finds whether it worked
}

// Whether what a program in the run sends there stays in its network, or
// goes nowhere, by the kernel's own word. From a socket bound to pasta's
// interface, which is the one that could leave it.
static b32 netheld(NetKeep *k, Arena scratch, NetRoute *r)
{
    u32 seq = ++k->seq;
    Str ask = netwhereask(&scratch, seq, r, k->tap);
    Str in  = nettell(k->route[NETSIDE_RUN], &scratch, ask, seq);
    i32 err = netanswered(in, seq);
    if (err==ENETUNREACH || err==EHOSTUNREACH || err==EAFNOSUPPORT || err==EOPNOTSUPP) {
        return 1;
    }
    Slice<NetRoute> at = {};
    netroutes(&scratch, in, seq, &at);
    if (at.len==1 && at[0].type==NETR_LOCAL) {
        return 1;
    } else if (r->type != NETR_BROADCAST) {
        return 0;
    }

    // It would go out, but for the policy, which only a socket meets
    i32 fd = -1;
    if (!netsockets(k, NETSIDE_RUN, {r->v6 ? AF_INET6 : AF_INET, SOCK_DGRAM, 0, 1}, &fd)) {
        return errno == EAFNOSUPPORT;
    }
    NetRoute s  = netsample(r);
    NetName  to = {};
    i32      on = 1;
    netaddress(&to, s.v6, s.ip, 9);
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    b32 ok = !setsockopt(fd, SOL_SOCKET, SO_BINDTOIFINDEX, &k->tap, sizeof(k->tap)) &&
             connect(fd, (struct sockaddr *)&to.at, to.len);  // which sends nothing
    close(fd);
    return ok;
}

// Make what is this computer's own the run's. Zero if it cannot be.
static b32 nethold(NetKeep *k, Arena scratch, NetRoute *r)
{
    if (r->type == NETR_BEYOND) {
        return 1;
    }
    u32 seq = ++k->seq;
    nettell(k->route[NETSIDE_RUN], &scratch, netholdask(&scratch, seq, r, k->tap), seq);
    if (r->type == NETR_BROADCAST) {
        netrefuse(k, scratch, r);
    }
    return netheld(k, scratch, r);  // it may be so already: this alone counts
}

// Hold what this computer has gained since, as the kernel announces it.
// What it lost stays held. Zero if one cannot be.
static b32 netgained(NetKeep *k, Arena scratch)
{
    iz  cap = 1<<16;
    u8 *buf = allocbytes(&scratch, cap);
    for (;;) {
        Arena           t  = scratch;
        Slice<NetRoute> rs = {};
        ssize_t         n  = recv(k->events, buf, (uz)cap, MSG_TRUNC);
        if (n<0 && (errno==EAGAIN || errno==EINTR)) {
            return 1;
        } else if (n>0 && n<=cap) {
            netroutes(&t, Str{buf, (iz)n}, 0, &rs);
        } else if (!netown(k, &t, &rs)) {
            return 0;
        }  // else some were lost, so all of them again
        for (iz i = 0; i < rs.len; i++) {
            if (!nethold(k, t, &rs[i])) {
                return 0;
            }
        }
    }
}

// A name server of resolv.conf's, if it is this computer's own: no other
// address can be bound.
static b32 netname(NetName *n, char const *s)
{
    u8  ip[16] = {};
    b32 v6     = inet_pton(AF_INET, s, ip) != 1;
    if (v6 && inet_pton(AF_INET6, s, ip)!=1) {
        return 0;
    }
    netaddress(n, v6, ip, 0);
    i32 fd = socket(n->at.ss_family, SOCK_DGRAM|SOCK_CLOEXEC, 0);
    b32 ok = fd>=0 && !bind(fd, (struct sockaddr *)&n->at, n->len);
    if (fd >= 0) {
        close(fd);
    }
    netaddress(n, v6, ip, 53);
    return ok;
}

// Let those answer in the run too, at the same address there, which the
// run's resolv.conf, the same one, names. The others it reaches by pasta.
static void netnames(NetKeep *k, Arena scratch)
{
    Os         os    = {};
    Read       conf  = os_read(&os, &scratch, "/etc/resolv.conf", 1<<16);
    Slice<Str> names = netservers(&scratch, conf.data);
    for (iz i = 0; i<names.len && k->nnames<NET_NAMES; i++) {
        NetName *n = &k->names[k->nnames];
        if (!netname(n, cstr(&scratch, names[i]))) {
            continue;
        }
        i32 fds[2] = {-1, -1};  // for datagrams, and for connections
        i32 on     = 1;
        for (i32 tcp = 0; tcp < 2; tcp++) {
            NetMake m = {n->at.ss_family, tcp ? SOCK_STREAM : SOCK_DGRAM, 0, 1};
            if (!netsockets(k, NETSIDE_RUN, m, &fds[tcp])) {
                continue;
            }
            // The address is the run's by a route alone
            setsockopt(fds[tcp], IPPROTO_IP, IP_FREEBIND, &on, sizeof(on));
            if (n->at.ss_family == AF_INET6) {
                setsockopt(fds[tcp], IPPROTO_IPV6, IPV6_V6ONLY, &on, sizeof(on));
            }
            if (bind(fds[tcp], (struct sockaddr *)&n->at, n->len) ||
                (tcp && listen(fds[tcp], SOMAXCONN))) {
                close(fds[tcp]);
                fds[tcp] = -1;
            }
        }
        if (fds[0] >= 0) {
            n->fd = fds[0];
            k->nnames++;
        }
        if (fds[1] >= 0) {
            k->held[NETSIDE_RUN][k->nheld[NETSIDE_RUN]++] = {{}, fds[1]};
        }
    }
}

// Pass a question on to one of this computer's name servers, in a socket
// of its own, which only that server can answer.
static void netquery(NetKeep *k, i32 name)
{
    NetName *to  = &k->names[name];
    NetAsk   ask = {monotonic(), name, -1, {}, sizeof(ask.from)};
    ssize_t  n   = recvfrom(to->fd, k->chunk, NET_CHUNK, 0, (struct sockaddr *)&ask.from, &ask.len);
    if (n<0 || !netsockets(k, NETSIDE_HERE, {to->at.ss_family, SOCK_DGRAM, 0, 1}, &ask.fd)) {
        return;
    }
    if (connect(ask.fd, (struct sockaddr *)&to->at, to->len) ||
        send(ask.fd, k->chunk, (uz)n, 0)!=n) {
        close(ask.fd);
        return;
    }
    if (k->nasks == k->most) {
        i32 old = 0;
        for (i32 i = 1; i < k->nasks; i++) {
            old = k->asks[i].at<k->asks[old].at ? i : old;
        }
        close(k->asks[old].fd);
        k->asks[old] = k->asks[--k->nasks];
    }
    k->asks[k->nasks++] = ask;
}

// And its answer back to who asked. The last takes its place in asks.
static void netreply(NetKeep *k, i32 i)
{
    NetAsk *ask = &k->asks[i];
    ssize_t n   = recv(ask->fd, k->chunk, NET_CHUNK, 0);
    if (n >= 0) {
        sendto(k->names[ask->name].fd, k->chunk, (uz)n, 0, (struct sockaddr *)&ask->from, ask->len);
    }
    close(ask->fd);
    *ask = k->asks[--k->nasks];
}

// Relay until the run ends, or pasta does.
static void netrelay(NetKeep *k, Arena *perm, Arena scratch)
{
    i64 start = monotonic();
    i64 due   = start + 50000;
    b32 tired = 0;  // out of descriptors: leave the listeners alone until due
    for (;;) {
        i64 now = monotonic();
        if (now >= due) {
            // Often at first, as a command waits for what it started
            // elsewhere, and seldom for one that runs on
            if (k->net == SBNET_LOCALHOST) {
                netsync(k, scratch);
            }
            i64 every = (now - start)/50;
            every = every<50000 ? 50000 : every>250000 ? 250000 : every;
            due   = monotonic() + every;
            tired = 0;
        }

        Arena          t   = scratch;
        i32            max = 5 + k->nnames + k->nasks + k->nheld[0] + k->nheld[1] + 2*k->nconns;
        struct pollfd *p   = alloc<struct pollfd>(&t, max);
        i32            n   = 0;
        p[n++] = {k->run,    POLLIN, 0};
        p[n++] = {k->maker,  POLLIN, 0};  // its end alone: it only answers
        p[n++] = {k->pasta,  POLLIN, 0};  // likewise
        p[n++] = {k->said,   POLLIN, 0};
        p[n++] = {k->events, POLLIN, 0};
        i32 names = n;
        for (i32 i = 0; i < k->nnames; i++) {
            p[n++] = {k->names[i].fd, POLLIN, 0};
        }
        i32 asks = n;
        for (i32 i = 0; i < k->nasks; i++) {
            p[n++] = {k->asks[i].fd, POLLIN, 0};
        }
        i32 helds = n;
        b32 full  = tired || k->nconns==NET_CONNS;
        for (i32 side = 0; side < 2; side++) {
            for (i32 i = 0; i < k->nheld[side]; i++) {
                p[n++] = {full ? -1 : k->held[side][i].fd, POLLIN, 0};
            }
        }
        i32 conns = n;
        for (NetConn *c = k->conns; c; c = c->next) {
            for (i32 i = 0; i < 2; i++) {
                b32   in  = !c->waiting && !c->eof[i] && !c->full[i];
                b32   out = c->waiting ? i : c->full[!i];
                short ev  = (short)(in*POLLIN | out*POLLOUT);
                p[n++] = {ev ? c->fd[i] : -1, ev, 0};
            }
        }
        i64 left = due - monotonic();
        i32 wait = left>0 ? (i32)((left+999)/1000) : 0;
        if (k->net==SBNET_EXTERNAL && !tired) {
            wait = -1;
        }
        if (poll(p, (nfds_t)n, wait) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        } else if (p[0].revents || p[1].revents || p[2].revents) {
            return;
        }
        if (p[3].revents) {
            netsaid(k, 0);
        }
        if (p[4].revents && !netgained(k, t)) {
            return;  // rather none than one that leads to this computer
        }
        for (i32 i = k->nasks; i-- > 0;) {
            if (p[asks+i].revents) {
                netreply(k, i);
            }
        }
        for (i32 i = 0; i < k->nnames; i++) {
            if (p[names+i].revents) {
                netquery(k, i);
            }
        }

        // The connections first, as polled: accepting adds to them
        i32 at = conns;
        for (NetConn **c = &k->conns; *c; at += 2) {
            i32 r = p[at].revents || p[at+1].revents ? netpump(*c, k->chunk) : 1;
            if (r > 0) {
                c = &(*c)->next;
            } else {
                netclose(k, c, r<0);
            }
        }
        at = helds;
        for (i32 side = 0; side < 2; side++) {
            for (i32 i = 0; i < k->nheld[side]; i++, at++) {
                if (p[at].revents && !netaccept(k, perm, side, k->held[side][i].fd)) {
                    tired = 1;
                }
            }
        }
    }
}

// Bring the run this computer's own servers, and it the run's: all there
// are now, before the command starts. Why not, or empty.
static Str netlocal(NetKeep *k, Arena scratch)
{
    for (i32 side = 0; side < 2; side++) {
        if (!netsockets(k, side, {AF_NETLINK, SOCK_DGRAM, NLP_DIAG, 1}, &k->route[side])) {
            return "the kernel has no sock_diag";
        }
    }
    return netsync(k, scratch) ? Str{} : Str("the kernel lists no TCP servers (tcp_diag)");
}

// Bring the run what is beyond this computer, by pasta, at path, on the
// network of process pid, the inner host. Why not, or empty.
static Str netbeyond(NetKeep *k, Arena *a, Arena scratch, Str path, i32 pid)
{
    if (!path.len || pid<=1) {
        return "no pasta (the package passt)";
    }

    // Heard of before they are listed, so that none is missed
    NlAddr sa = {};
    sa.family = AF_NETLINK;
    sa.groups = NLG_ADDR4 | NLG_ROUTE4 | NLG_ADDR6 | NLG_ROUTE6;
    Slice<NetRoute> rs = {};
    NetMake         m  = {AF_NETLINK, SOCK_DGRAM, NLP_ROUTE, 1};
    if (!netsockets(k, NETSIDE_HERE, m, &k->events) ||
        bind(k->events, (struct sockaddr *)&sa, sizeof(sa)) ||
        !netsockets(k, NETSIDE_HERE, m, &k->route[NETSIDE_HERE]) ||
        !netown(k, &scratch, &rs)) {
        return "the kernel lists no addresses (rtnetlink)";
    }
    b32 online = 0;
    for (iz i = 0; i < rs.len; i++) {
        online |= rs[i].type == NETR_BEYOND;
    }

    if (!netsockets(k, NETSIDE_RUN, m, &k->route[NETSIDE_RUN])) {
        return "the kernel has no rtnetlink there";
    }
    Str why = netpasta(k, a, path, pid);
    if (why.len) {
        // With this computer offline, pasta may have no interface to go
        // by. The run has what there is, then: nothing beyond
        netpastaend(k);
        return online || nettap(k, scratch) ? why : Str{};
    }
    m.protocol = NLP_XFRM;
    if (!netsockets(k, NETSIDE_RUN, m, &k->policy)) {
        return "the kernel has no xfrm policies (xfrm_user)";
    }
    k->tap = nettap(k, scratch);
    if (k->tap <= 0) {
        return "pasta made no interface, or more than one";
    }
    for (iz i = 0; i < countof(netnever); i++) {
        NetRoute r = netnever[i];
        if (!nethold(k, scratch, &r)) {
            return "the kernel would still send what is for this computer to pasta";
        }
    }
    for (iz i = 0; i < rs.len; i++) {
        if (!nethold(k, scratch, &rs[i])) {
            char text[INET6_ADDRSTRLEN] = {};
            inet_ntop(rs[i].v6 ? AF_INET6 : AF_INET, rs[i].ip, text, sizeof(text));
            return concat(a, "this computer's own address cannot be kept from it: ", sbcstr(text));
        }
    }
    netnames(k, scratch);
    return {};
}

// The keeper: s leads to the inner host.
[[noreturn]] static void netkeep(SandboxPlan *plan, i32 s, Arena perm)
{
    setsid();
    for (iz i = 0; i < countof(netstops); i++) {
        signal(netstops[i], SIG_IGN);
    }
    signal(SIGCHLD, SIG_DFL);  // its children's pids stay theirs
    prctl(PR_SET_NAME, "prospero-net", 0, 0, 0);
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    if (chdir("/")) {}

    // Nothing of the command's: its output would not end before this
    i32 null = open("/dev/null", O_RDWR|O_CLOEXEC);
    for (i32 fd = 0; fd < 3; fd++) {
        dup2(null, fd);
    }
    for (i32 fd = 3; fd < 1024; fd++) {
        if (fd != s) {
            close(fd);
        }
    }
    struct rlimit rl    = {};
    rlim_t        files = NET_FILES;
    if (!getrlimit(RLIMIT_NOFILE, &rl) && rl.rlim_cur<files) {
        rl.rlim_cur = rl.rlim_max<files ? rl.rlim_max : files;
        setrlimit(RLIMIT_NOFILE, &rl);
    }
    Os      os  = {};
    Region *reg = os_reserve(&os, (iz)1<<26);
    if (!reg) {
        _exit(1);
    }
    Arena scratch = newarena(reg);

    i32 got[2] = {-1, -1};
    i32 run    = 0;
    u8  hello  = 0;
    if (netrecv(s, &hello, 1, got, 2, &run) != 1) {
        _exit(0);  // bwrap never started it
    }
    NetKeep *k   = alloc<NetKeep>(&perm);
    Str      why = {};
    i32      netns = got[0];
    k->net    = plan->net;
    k->run    = got[1];
    k->shut   = sbportshut(&perm, plan);
    k->chunk  = allocbytes(&perm, NET_CHUNK);
    k->pasta  = -1;
    k->said   = -1;
    k->events = -1;
    // Where the hard limit is low, connections to them need some too
    k->most   = rl.rlim_cur/4<NET_ASKS ? (i32)(rl.rlim_cur/4) : (i32)NET_ASKS;
    k->most   = k->most ? k->most : 1;
    i32 m[2];
    if (netns<0 || k->run<0) {
        why = "the run sent no network namespace";
    } else if (socketpair(AF_UNIX, SOCK_SEQPACKET|SOCK_CLOEXEC, 0, m)) {
        why = "no socket for it";
    } else {
        struct timeval most = {10, 0};  // a run may stop it
        setsockopt(m[0], SOL_SOCKET, SO_RCVTIMEO, &most, sizeof(most));
        k->maker  = m[0];
        pid_t pid = fork();
        if (!pid) {
            close(s);
            close(m[0]);
            close(k->run);
            netmake(m[1], netns);
        }
        close(m[1]);
        i32 err = 0;
        if (pid < 0) {
            why = "no process for it";
        } else if (netrecv(k->maker, &err, sizeof(err), 0, 0)!=sizeof(err) || err) {
            why = "the run's network namespace cannot be joined";
        }
    }
    close(netns);
    if (!why.len) {
        why = k->net==SBNET_LOCALHOST ? netlocal(k, scratch) :
              netbeyond(k, &perm, scratch, sbdetail(plan->detail).pasta, run);
    }
    netsend(s, why.len ? why : Str("ok"), 0, 0);
    close(s);
    if (!why.len) {
        netrelay(k, &perm, scratch);
    }
    netpastaend(k);
    _exit(0);
}

// Fork the keeper for a run under plan p. *fd is then what the inner host
// is given (netask), close-on-exec. Why not, or empty.
static Str netstart(SandboxPlan *p, Arena scratch, i32 *fd)
{
    i32 s[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET|SOCK_CLOEXEC, 0, s)) {
        return "no socket for the run's network";
    }
    i32 on = 1;
    setsockopt(s[0], SOL_SOCKET, SO_PASSCRED, &on, sizeof(on));
    pid_t pid = fork();
    if (!pid) {
        pid = fork();
        if (pid) {
            _exit(pid < 0);
        }
        netkeep(p, s[0], scratch);
    }
    i32 status = 1;
    while (pid>0 && waitpid(pid, &status, 0)<0 && errno==EINTR) {}
    close(s[0]);
    if (status) {
        close(s[1]);
        return "no process for the run's network";
    }
    *fd = s[1];
    return {};
}

// In the inner host: hand its network namespace to the keeper, and wait
// for what that brings in. Why the command may not start, or empty.
static Str netask(Arena *a, i32 fd)
{
    i32 give[2] = {
        open("/proc/self/ns/net", O_RDONLY|O_CLOEXEC),
        (i32)syscall(SYS_pidfd_open, getpid(), 0u),
    };
    u8  hello = 0;
    Str why   = {};
    if (give[1] < 0) {
        why = "its network: the kernel has no pidfd_open (Linux 5.3)";
    } else if (give[0]<0 || !netsend(fd, Str{&hello, 1}, give, 2)) {
        why = "its network: the keeper of it ended";
    }
    close(give[0]);
    close(give[1]);
    if (why.len) {
        return why;
    }

    struct pollfd p   = {fd, POLLIN, 0};
    i64           by  = monotonic() + 20000000;
    i64           now = 0;
    i32           r   = 0;
    while ((now = monotonic())<by && (r = poll(&p, 1, (i32)((by-now+999)/1000)))<0 && errno==EINTR) {}
    iz  cap = 512;
    u8 *buf = allocbytes(a, cap);
    iz  n   = r>0 ? netrecv(fd, buf, cap, 0, 0) : -1;
    if (r <= 0) {
        return "its network: the keeper of it took too long";
    } else if (n <= 0) {
        return "its network: the keeper of it ended";
    }
    return Str{buf, n}=="ok" ? Str{} : concat(a, "its network: ", Str{buf, n});
}
