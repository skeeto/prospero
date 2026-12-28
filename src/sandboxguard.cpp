// The guard file: the session's guard, and the sandbox's fields for it
// (sandbox.cpp), which the engine writes for the agent's runs and
// `prospero --sandbox` (main_posix.cpp, main_win32.cpp) reads to
// confine one. Portable, so the tests cover it. sbguardgit also answers
// gitcontrol.
//
// The file, NUL-separated: a version line, then "mode" (build, plan or
// bypass), "cwd", "win" (0 or 1), "roots" with a count and that many
// lex, real and kind ("r" for reads only, "g" for one that the run may
// take away, else "w"), "holes" likewise with lex, real and deny (0 or
// 1), "config" with a count of real paths, "state" the state directory's
// real path, "plan" the plan file, "scratch" the scratch directory's
// real path, "keys" with a count of real paths, "sandbox" its backend
// (off, seatbelt, bwrap, landlock or basecontainer), a detail for it and
// a test's fail flag (0 or 1), "temps", "caches", "gitdirs", "gitkeep",
// "gitown", "sockets" and "runtime", each a count of paths and kinds,
// "netsockets" and "namesockets" likewise, "xpc" whether [sandbox]
// services names it (0 or 1), "peers" the scratch directories' base,
// "cache" the repository's cache folder (sandboxcacheenv), and "end".
// Roots and holes travel resolved, so reading one needs no look at the
// file system.

enum : i32 {
    GUARD_BUILD,
    GUARD_PLAN,
    GUARD_BYPASS,
};

enum : i32 {
    SANDBOX_OFF,
    SANDBOX_SEATBELT,  // macOS, applied in place
    SANDBOX_BWRAP,     // Linux, by re-exec under bubblewrap
    SANDBOX_LANDLOCK,  // Linux, applied in place
    SANDBOX_BASECONTAINER,  // Windows, a launcher starting it in one
};

// A path of the sandbox's, and what it is (guardpkinds names them).
enum : i32 {
    GUARDP_FILE,      // one file
    GUARDP_DIR,       // a directory and all inside it
    GUARDP_CACHE,     // unused: tools' caches are the repository's own (cachedir)
    GUARDP_WRITABLE,  // a folder [sandbox] writable names
    GUARDP_TCP,       // a TCP port of this computer, path its number: neither
                      // to connect to, nor to have
    GUARDP_PREFIX,    // names in a directory beginning so: path DIR/PREFIX
    GUARDP_KEEP,      // Linux: inside XDG_RUNTIME_DIR, kept reachable
    GUARDP_RUNDIR,    // Linux: XDG_RUNTIME_DIR itself
    GUARDP_DIRNOW,    // a directory, as GUARDP_DIR, that is there now
    GUARDP_LINK,      // a link that is there now: itself, not what it leads to
};

struct SbGuardPath {
    Str path;
    i32 kind;
};

// A repository that git goes into by itself from the session's, or that
// one (sandboxgit), all real paths.
struct GitRepo {
    Str git;     // its git directory
    Str common;  // the one with its configuration and hooks, itself or another
    Str at;      // the folder that git finds it from, if known
    Str tree;    // where its files are, if known
    b32 told;    // by its configuration, not by at
    i32 hash;    // the length of its objects' names, 0 before a look
    i32 from;    // which of gitfrom led to it
    b32 kept;    // its control files are in gitkeep
    b32 shared;  // a worktree of one that is looked at too, whose config
                 //   and hooks it has
    Str odd;     // what git may find more in than was found, if anything
};

// Those repositories as they were when looked at last, to tell of what
// programs left in one since (gitknow, gitleft).
struct GitKnown {
    struct One {
        Str git;    // its git directory
        u64 arms;   // what git would run there (gitarms), a hash, if loose
        b32 loose;  // programs may change that: it isn't held, or wasn't
                    //   as one that still runs began
        b32 odd;    // it has something odd
        Str execs;  // the commands of a rebase stopped there (gitexecs)
        b32 here;
    };
    Slice<One> all;
    Slice<Str> from;     // the session's folders then (gitfrom)
    Str        ours;     // its repository's hooks (githooks)
    i32        sandbox;  // the backend, by which there is more room or less
    b32        on;
};

struct SbGuard {
    Guard      g;
    i32        mode;
    Slice<Str> config;      // the configuration's files, real paths
    Slice<Str> configdirs;  // and its folders, the plugins', real paths
    Str        statereal;   // the state directory
    Str        planfile;    // normalized, absolute; empty: none
    Str        scratchreal; // the session's scratch directory
    Slice<Str> keys;        // unread and unwritten, real paths: the files
                            //   of file:PATH secrets, and WSL's /init

    // The sandbox's (sandbox.cpp), all real paths
    i32              sandbox;   // SANDBOX_*
    Str              sbdetail;  // bwrap's path and features, Landlock's ABI
    b32              sbfail;    // a test's: the host fails to apply it
    Slice<Str>       temps;     // the system's temporary directories,
                                //   unless [guard] temp = ask
    Slice<SbGuardPath> caches;   // GUARDP_WRITABLE: [sandbox] writable
    Slice<Str>       gitdirs;   // git dirs above or beside the roots, writable
    Slice<SbGuardPath> gitkeep;  // git's control files: GUARDP_FILE, _DIR,
                                 //   _DIRNOW, _LINK
    Slice<Str>       gitown;    // records of worktrees, in .git/worktrees,
                                //   where this run may write these alone
    Slice<SbGuardPath> sockets;  // hidden services
    Slice<SbGuardPath> netsockets;  // hidden too from a run with a limited
                                 //   network: services that use it for
                                 //   whoever asks
    Slice<SbGuardPath> namesockets; // and those that only look names up, from
                                 //   one with nothing beyond this computer
    Slice<SbGuardPath> runtime;  // Linux: XDG_RUNTIME_DIR and what stays
    b32              xpc;       // macOS: what launchd starts for a program,
                                //   outside the sandbox, is let through
    Str              peers;     // where all sessions' scratch goes
    Str              cachedir;  // the repository's own caches, in the state
                                //   directory: tools' variables lead there
    i32              net;       // SBNET_*: from the host's own arguments, not
                                //   the file, which the session's runs share
                                //   whatever shell each is in
    b32              ok;

    // The engine's own, not in the file: how sandboxgit made the lists
    Slice<GitRepo>     gitrepos;
    Slice<Str>         gitfrom;   // the session's folders it began at
    b32                asking;    // for the file tools (gitcontrol), which ask
    Slice<SbGuardPath> gitasks;   //   where git would go into a new one, too
    Slice<Str>         gitwhole;  // folders of submodules held whole
    Str                githooks;  // the session's own repository's
    iz                 gitnow;    // gitkeep's length without those only held on to
    Map<iz>           *gitat;     // gitrepos by git directory, from 1
    Map<i32>          *gitseen;   // paths in gitkeep, and folders above them (GITSEEN_*)
    Map<b32>          *gitgone;   // repositories gone into, each with its tree
    i32                githeld;   // how much of GITKEEP_MOST is used,
    i32                gitnested; //   of GITNEST_MOST
    i32                gitwent;   //   and of GITWALK_MOST
};

// Bump it with any change to the format, so that a binary replaced
// under a running engine says so (sbguardwhy) rather than "bad".
static Str const sbguardmagic = "prospero-guard 12";

static Str const sandboxnames[] = {"off", "seatbelt", "bwrap", "landlock", "basecontainer"};

static Str const guardpkinds = "fdcwtpkrnl";

static void sbguardpaths(Buf *b, Str key, Slice<SbGuardPath> ps)
{
    sbfield(b, key);
    print(b, (i64)ps.len);
    putbyte(b, 0);
    for (iz i = 0; i < ps.len; i++) {
        sbfield(b, ps[i].path);
        sbfield(b, takehead(cuthead(guardpkinds, ps[i].kind), 1));
    }
}

static void sbguardstrs(Buf *b, Str key, Slice<Str> ss)
{
    sbfield(b, key);
    print(b, (i64)ss.len);
    putbyte(b, 0);
    for (iz i = 0; i < ss.len; i++) {
        sbfield(b, ss[i]);
    }
}

static void sbguardroots(Buf *b, Str key, Slice<GuardRoot> rs, b32 holes)
{
    sbfield(b, key);
    print(b, (i64)rs.len);
    putbyte(b, 0);
    for (iz i = 0; i < rs.len; i++) {
        sbfield(b, rs[i].lex);
        sbfield(b, rs[i].real);
        if (holes) {
            sbfield(b, rs[i].deny ? Str("1") : Str("0"));
        } else {
            sbfield(b, rs[i].read ? Str("r") : rs[i].goes ? Str("g") : Str("w"));
        }
    }
}

static Str sbguardencode(Arena *a, SbGuard *bg)
{
    Buf b(a, 1024);
    sbfield(&b, sbguardmagic);
    sbfield(&b, "mode");
    sbfield(&b, bg->mode==GUARD_PLAN   ? Str("plan")   :
                  bg->mode==GUARD_BYPASS ? Str("bypass") : Str("build"));
    sbfield(&b, "cwd");
    sbfield(&b, bg->g.cwd);
    sbfield(&b, "win");
    sbfield(&b, bg->g.win ? Str("1") : Str("0"));
    sbguardroots(&b, "roots", bg->g.roots, 0);
    sbguardroots(&b, "holes", bg->g.holes, 1);
    sbfield(&b, "config");
    print(&b, (i64)bg->config.len);
    putbyte(&b, 0);
    for (iz i = 0; i < bg->config.len; i++) {
        sbfield(&b, bg->config[i]);
    }
    sbfield(&b, "state");
    sbfield(&b, bg->statereal);
    sbfield(&b, "plan");
    sbfield(&b, bg->planfile);
    sbfield(&b, "scratch");
    sbfield(&b, bg->scratchreal);
    sbguardstrs(&b, "keys", bg->keys);
    sbguardstrs(&b, "configdirs", bg->configdirs);
    sbfield(&b, "sandbox");
    sbfield(&b, sandboxnames[bg->sandbox]);
    sbfield(&b, bg->sbdetail);
    sbfield(&b, bg->sbfail ? Str("1") : Str("0"));
    sbguardstrs(&b, "temps", bg->temps);
    sbguardpaths(&b, "caches", bg->caches);
    sbguardstrs(&b, "gitdirs", bg->gitdirs);
    sbguardpaths(&b, "gitkeep", bg->gitkeep);
    sbguardstrs(&b, "gitown", bg->gitown);
    sbguardpaths(&b, "sockets", bg->sockets);
    sbguardpaths(&b, "netsockets", bg->netsockets);
    sbguardpaths(&b, "namesockets", bg->namesockets);
    sbguardpaths(&b, "runtime", bg->runtime);
    sbfield(&b, "xpc");
    sbfield(&b, bg->xpc ? Str("1") : Str("0"));
    sbfield(&b, "peers");
    sbfield(&b, bg->peers);
    sbfield(&b, "cache");
    sbfield(&b, bg->cachedir);
    sbfield(&b, "end");
    return finish(&b);
}

// A count, then that many roots or holes, else bad.
static Slice<GuardRoot> sbguardrootsof(Arena *a, Str *in, b32 *bad, b32 holes)
{
    Slice<GuardRoot> r = {};
    Int n = parseint(sbnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        GuardRoot t = {};
        t.lex  = sbnext(in, bad);
        t.real = sbnext(in, bad);
        Str k  = sbnext(in, bad);
        if (holes) {
            *bad |= k!="0" && k!="1";
            t.deny = k == "1";
        } else {
            *bad  |= k!="r" && k!="w" && k!="g";
            t.read = k == "r";
            t.goes = k == "g";
        }
        *bad |= !t.lex.len || !t.real.len;
        r = push(a, r, t);
    }
    return r;
}

// A key, then a count and that many strings, else bad.
static Slice<Str> sbguardstrsof(Arena *a, Str *in, b32 *bad, Str key)
{
    Slice<Str> r = {};
    *bad |= sbnext(in, bad) != key;
    Int n = parseint(sbnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        r = push(a, r, sbnext(in, bad));
    }
    return r;
}

// A key, then a count and that many paths and kinds, else bad.
static Slice<SbGuardPath> sbguardpathsof(Arena *a, Str *in, b32 *bad, Str key)
{
    Slice<SbGuardPath> r = {};
    *bad |= sbnext(in, bad) != key;
    Int n = parseint(sbnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        SbGuardPath p = {};
        p.path = sbnext(in, bad);
        Str k  = sbnext(in, bad);
        p.kind = -1;
        for (i32 j = 0; k.len==1 && j < guardpkinds.len; j++) {
            p.kind = guardpkinds.data[j]==k.data[0] ? j : p.kind;
        }
        *bad |= p.kind<0 || !p.path.len;
        r = push(a, r, p);
    }
    return r;
}

// A guard file's contents; ok 0 for one cut short, of another version,
// or otherwise wrong, which a host must refuse to run with.
static SbGuard sbguarddecode(Arena *a, Str data)
{
    SbGuard r   = {};
    SbGuard g   = {};
    Str       in  = data;
    b32       bad = 0;
    // An engine older than its binary, replaced under it, writes another
    // version: refused, never run unconfined
    if (sbnext(&in, &bad) != sbguardmagic) return r;
    if (sbnext(&in, &bad) != "mode")         return r;
    Str mode = sbnext(&in, &bad);
    g.mode = mode=="plan" ? GUARD_PLAN : mode=="bypass" ? GUARD_BYPASS : GUARD_BUILD;
    if (mode!="plan" && mode!="bypass" && mode!="build") return r;
    if (sbnext(&in, &bad) != "cwd")          return r;
    g.g.cwd  = sbnext(&in, &bad);
    if (sbnext(&in, &bad) != "win")          return r;
    Str win = sbnext(&in, &bad);
    if (win!="0" && win!="1")                  return r;
    g.g.win  = win == "1";
    if (sbnext(&in, &bad) != "roots")        return r;
    g.g.roots = sbguardrootsof(a, &in, &bad, 0);
    if (bad || sbnext(&in, &bad) != "holes") return r;
    g.g.holes = sbguardrootsof(a, &in, &bad, 1);
    if (bad || sbnext(&in, &bad) != "config") return r;
    Int n = parseint(sbnext(&in, &bad));
    if (bad || !n.ok || n.val<0 || n.val>in.len) return r;
    for (i64 i = 0; i < n.val; i++) {
        g.config = push(a, g.config, sbnext(&in, &bad));
    }
    if (sbnext(&in, &bad) != "state")        return r;
    g.statereal   = sbnext(&in, &bad);
    if (sbnext(&in, &bad) != "plan")         return r;
    g.planfile    = sbnext(&in, &bad);
    if (sbnext(&in, &bad) != "scratch")      return r;
    g.scratchreal = sbnext(&in, &bad);
    g.keys = sbguardstrsof(a, &in, &bad, "keys");
    g.configdirs = sbguardstrsof(a, &in, &bad, "configdirs");
    if (bad || sbnext(&in, &bad) != "sandbox") return r;
    Str sb = sbnext(&in, &bad);
    g.sandbox = -1;
    for (i32 i = 0; i < countof(sandboxnames); i++) {
        g.sandbox = sandboxnames[i]==sb ? i : g.sandbox;
    }
    g.sbdetail = sbnext(&in, &bad);
    Str fail   = sbnext(&in, &bad);
    if (g.sandbox<0 || (fail!="0" && fail!="1")) return r;
    g.sbfail  = fail == "1";
    g.temps   = sbguardstrsof(a, &in, &bad, "temps");
    g.caches  = sbguardpathsof(a, &in, &bad, "caches");
    g.gitdirs = sbguardstrsof(a, &in, &bad, "gitdirs");
    g.gitkeep = sbguardpathsof(a, &in, &bad, "gitkeep");
    g.gitown  = sbguardstrsof(a, &in, &bad, "gitown");
    g.sockets = sbguardpathsof(a, &in, &bad, "sockets");
    g.netsockets = sbguardpathsof(a, &in, &bad, "netsockets");
    g.namesockets = sbguardpathsof(a, &in, &bad, "namesockets");
    g.runtime = sbguardpathsof(a, &in, &bad, "runtime");
    if (bad || sbnext(&in, &bad) != "xpc") return r;
    Str xpc = sbnext(&in, &bad);
    if (xpc!="0" && xpc!="1") return r;
    g.xpc = xpc == "1";
    if (bad || sbnext(&in, &bad) != "peers") return r;
    g.peers   = sbnext(&in, &bad);
    if (bad || sbnext(&in, &bad) != "cache") return r;
    g.cachedir = sbnext(&in, &bad);
    if (sbnext(&in, &bad)!="end" || bad || in.len || !g.g.cwd.len) return r;
    g.ok = 1;
    return g;
}

// Why a host refuses a guard file sbguarddecode refused, for its
// message. Writes replace the file whole, so a bad one is nearly always
// another format: a prospero rebuilt or upgraded under a running engine
// (te.self is a path, read again for each run).
static Str sbguardwhy(Str data)
{
    if (!data.len) {
        return "its guard file is missing";
    } else if (cut(data, 0).head != sbguardmagic) {
        return "its guard file is from another version of prospero, which "
               "was replaced since the session started: restart the session";
    }
    return "its guard file is bad, or prospero was rebuilt since the session "
           "started with another guard format: restart the session";
}

static b32 sbguardsame(Str a, Str b, b32 win)
{
    return a.len && (win ? equalfold(a, b) : a==b);
}

// Whether a write reaches git's control files (gitkeep): its hooks and
// configuration, which git itself runs outside any sandbox.
static b32 sbguardgit(SbGuard *bg, Str lex, Str real)
{
    b32 win = bg->g.win;
    for (iz i = 0; i < bg->gitkeep.len; i++) {
        SbGuardPath *k = &bg->gitkeep[i];
        if (k->kind!=GUARDP_FILE && k->kind!=GUARDP_LINK) {
            if (within(k->path, lex, win) || (real.data && within(k->path, real, win))) {
                return 1;
            }
        } else if (sbguardsame(k->path, lex, win) ||
                   (real.data && sbguardsame(k->path, real, win))) {
            return 1;
        }
    }
    return 0;
}
