// The words of `prospero --sandbox`'s command line, and the
// NUL-separated fields the guard file is made of (sandboxguard.cpp).
// Portable, so the tests cover it.

static void sbfield(Buf *b, Str v)
{
    print(b, v);
    putbyte(b, 0);
}

// The next NUL-terminated field, failing past the end.
static Str sbnext(Str *in, b32 *bad)
{
    Cut c = cut(*in, 0);
    *bad |= !c.ok;
    *in   = c.tail;
    return c.ok ? c.head : Str{};
}

// Whether an environment variable steers the loader, or glibc's code
// that runs before main, so that it must not reach a Prospero process
// before the sandbox holds it: a library the agent wrote where the
// user's LD_LIBRARY_PATH looks would run unconfined.
static b32 sandboxloader(Str name)
{
    static Str const unsafe[] = {
        "GCONV_PATH", "GETCONF_DIR", "GLIBC_TUNABLES", "HOSTALIASES",
        "LOCALDOMAIN", "LOCPATH", "MALLOC_TRACE", "NIS_PATH", "NLSPATH",
        "RESOLV_HOST_CONF", "RES_OPTIONS",
    };
    b32 bad = startswith(name, "LD_") || startswith(name, "DYLD_");
    for (iz i = 0; i < countof(unsafe); i++) {
        bad |= name == unsafe[i];
    }
    return bad;
}

// `prospero --sandbox`: one of the agent's commands, in a host shell,
// confined by the guard's sandbox before the shell starts.
//
//   prospero --sandbox --guard G [--network NET] [--state S]
//            [--loader NAME=VALUE]... -- PROG ARG...
//   prospero --sandbox --confined --guard G [--network NET] [--state-fd N]
//            [--net-fd N] [--loader NAME=VALUE]... -- PROG ARG...
//
// The host confines itself (sbconfine, main_posix.cpp), sets the
// --loader variables, which the engine took out of the run's
// environment so that they never reach an unconfined Prospero, and
// execs PROG. Each names what sandboxloader does. --state names the file
// where bwrap's outer host leaves its "sandbox-pending" marker, which
// the inner one, --confined inside bwrap, clears through descriptor N
// once its fence is on. --network is the run's (sbnetnames), full unless
// given: not the guard file's, which another run may have written again
// by the time this one reads it. --net-fd leads bwrap's inner host to
// what brings a limited network in (netkeep.cpp), which it waits for.
struct SandboxArgs {
    Str        guard;
    Str        state;
    Slice<Str> loader;  // NAME=VALUE
    Str err;      // why not ok
    i32 rest;     // index of PROG, after the --
    i32 statefd;  // --state-fd, else -1
    i32 netfd;    // --net-fd, else -1
    i32 net;      // --network: SBNET_*
    b32 confined;
    b32 ok;
};

// args[at] is "--sandbox".
static SandboxArgs sandboxargs(Arena *a, Str *args, i32 argc, i32 at)
{
    SandboxArgs r = {};
    r.statefd = -1;
    r.netfd   = -1;
    i32 i = at + 1;
    for (; i<argc && args[i]!="--"; i++) {
        if (args[i] == "--confined") {
            r.confined = 1;
        } else if (args[i]=="--state-fd" || args[i]=="--net-fd") {
            b32 state = args[i] == "--state-fd";
            Int fd    = i+1<argc ? parseint(args[i+1]) : Int{};
            if (!fd.ok || fd.val<3 || fd.val>1<<20) {
                r.err = state ? Str("--state-fd needs a descriptor past stdio")
                              : Str("--net-fd needs a descriptor past stdio");
                return r;
            }
            (state ? r.statefd : r.netfd) = (i32)fd.val;
            i++;
        } else if (args[i] == "--loader") {
            Cut c = i+1<argc ? cut(args[i+1], '=') : Cut{};
            if (!c.ok || !sandboxloader(c.head)) {
                r.err = "--loader takes NAME=VALUE, for what steers the loader";
                return r;
            }
            r.loader = push(a, r.loader, args[i+1]);
            i++;
        } else if (args[i] == "--network") {
            Str v = i+1<argc ? args[i+1] : Str{};
            r.net = sbnetof(v);
            if (v != sbnetnames[r.net]) {
                r.err = "--network takes full, external, localhost or none";
                return r;
            }
            i++;
        } else if (args[i]=="--guard" || args[i]=="--state") {
            if (i+1>=argc || !args[i+1].len) {
                r.err = "an option needs a value";
                return r;
            }
            (args[i]=="--guard" ? r.guard : r.state) = args[i+1];
            i++;
        } else {
            r.err = "unknown option";
            return r;
        }
    }
    if (!r.guard.len) {
        r.err = "--guard is required";
        return r;
    } else if (r.confined && r.state.len) {
        r.err = "--confined takes --state-fd for --state";
        return r;
    } else if (r.statefd>=0 && !r.confined) {
        r.err = "--state-fd goes with --confined";
        return r;
    } else if (r.netfd>=0 && !r.confined) {
        r.err = "--net-fd goes with --confined";
        return r;
    } else if (i+1 >= argc) {
        r.err = "needs -- and a program";
        return r;
    }
    r.rest = i + 1;
    r.ok   = 1;
    return r;
}

// The rest of a Windows command line after its word number idx (0 the
// program), its words found as splitcmdline finds them (wide.cpp), its
// leading blanks dropped: for `prospero --sandbox` on Windows, the
// command after the "--" (SandboxArgs.rest - 1), passed on verbatim, so
// that cmd.exe's own line reaches it as written. Empty if there is none.
static Str sandboxtail(Str line, i32 idx)
{
    iz i = 0;
    if (i<line.len && line[i]=='"') {
        for (i++; i<line.len && line[i]!='"'; i++) {}
        i += i < line.len;
    } else {
        for (; i<line.len && line[i]!=' ' && line[i]!='\t'; i++) {}
    }
    for (i32 word = 1; word <= idx; word++) {
        for (; i<line.len && (line[i]==' ' || line[i]=='\t'); i++) {}
        if (i == line.len) {
            return {};
        }
        b32 quoted = 0;
        while (i<line.len && (quoted || (line[i]!=' ' && line[i]!='\t'))) {
            if (line[i] == '\\') {
                iz n = 0;
                for (; i<line.len && line[i]=='\\'; i++, n++) {}
                if (n%2 && i<line.len && line[i]=='"') {
                    i++;  // escaped quote
                }
            } else if (line[i] == '"') {
                i++;
                if (quoted && i<line.len && line[i]=='"') {
                    i++;
                }
                quoted = !quoted;
            } else {
                i++;
            }
        }
    }
    for (; i<line.len && (line[i]==' ' || line[i]=='\t'); i++) {}
    return cuthead(line, i);
}
