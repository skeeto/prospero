// The guard file: the session's guard, and the sandbox's fields for it
// (sandbox.cpp), which the engine writes for the agent's runs and
// `prospero --sandbox` (main_posix.cpp) reads to confine one. Portable,
// so the tests cover it. bashguardgit also answers gitcontrol.
//
// The file, NUL-separated: a version line, then "mode" (build, plan or
// bypass), "cwd", "win" (0 or 1), "roots" with a count and that many
// lex, real and kind ("r" for reads only, else "w"), "holes" likewise
// with lex, real and deny (0 or 1), "config" with a count of real
// paths, "state" the state directory's real path, "plan" the plan
// file, "scratch" the scratch directory's real path, "keys" with a
// count of real paths, "sandbox" its backend (off, seatbelt, bwrap or
// landlock), a detail for it and a test's fail flag (0 or 1), "temps",
// "caches", "gitdirs", "gitkeep", "sockets" and "runtime", each a
// count of paths and kinds, "peers" the scratch directories' base, and
// "end". Roots and holes travel resolved, so reading one needs no look
// at the file system.

enum : i32 {
    BASHG_BUILD,
    BASHG_PLAN,
    BASHG_BYPASS,
};

enum : i32 {
    SANDBOX_OFF,
    SANDBOX_SEATBELT,  // macOS, applied in place
    SANDBOX_BWRAP,     // Linux, by re-exec under bubblewrap
    SANDBOX_LANDLOCK,  // Linux, applied in place
};

// A path of the sandbox's, and what it is (guardpkinds names them).
enum : i32 {
    GUARDP_FILE,      // one file
    GUARDP_DIR,       // a directory and all inside it
    GUARDP_CACHE,     // a cache folder of a known tool
    GUARDP_WRITABLE,  // a folder [sandbox] writable names
    GUARDP_TCP,       // a TCP port on localhost, path its number
    GUARDP_PREFIX,    // names in a directory beginning so: path DIR/PREFIX
    GUARDP_KEEP,      // Linux: inside XDG_RUNTIME_DIR, kept reachable
    GUARDP_RUNDIR,    // Linux: XDG_RUNTIME_DIR itself
};

struct BashGuardPath {
    Str path;
    i32 kind;
};

struct BashGuard {
    Guard      g;
    i32        mode;
    Slice<Str> config;      // the configuration's files, real paths
    Str        statereal;   // the state directory
    Str        planfile;    // normalized, absolute; empty: none
    Str        scratchreal; // the session's scratch directory
    Slice<Str> keys;        // the files of file:PATH secrets, real paths

    // The sandbox's (sandbox.cpp), all real paths
    i32              sandbox;   // SANDBOX_*
    Str              sbdetail;  // bwrap's path and features, Landlock's ABI
    b32              sbfail;    // a test's: the host fails to apply it
    Slice<Str>       temps;     // the system's temporary directories,
                                //   unless [guard] temp = ask
    Slice<BashGuardPath> caches;   // GUARDP_CACHE, GUARDP_WRITABLE
    Slice<Str>       gitdirs;   // linked worktrees' git dirs, writable
    Slice<BashGuardPath> gitkeep;  // git's control files: GUARDP_FILE, _DIR
    Slice<BashGuardPath> sockets;  // hidden services
    Slice<BashGuardPath> runtime;  // Linux: XDG_RUNTIME_DIR and what stays
    Str              peers;     // where all sessions' scratch goes
    b32              ok;
};

static Str const bashguardmagic = "prospero-guard 4";

static Str const sandboxnames[] = {"off", "seatbelt", "bwrap", "landlock"};

static Str const guardpkinds = "fdcwtpkr";

static void bashguardpaths(Buf *b, Str key, Slice<BashGuardPath> ps)
{
    bashfield(b, key);
    print(b, (i64)ps.len);
    putbyte(b, 0);
    for (iz i = 0; i < ps.len; i++) {
        bashfield(b, ps[i].path);
        bashfield(b, takehead(cuthead(guardpkinds, ps[i].kind), 1));
    }
}

static void bashguardstrs(Buf *b, Str key, Slice<Str> ss)
{
    bashfield(b, key);
    print(b, (i64)ss.len);
    putbyte(b, 0);
    for (iz i = 0; i < ss.len; i++) {
        bashfield(b, ss[i]);
    }
}

static void bashguardroots(Buf *b, Str key, Slice<GuardRoot> rs, b32 holes)
{
    bashfield(b, key);
    print(b, (i64)rs.len);
    putbyte(b, 0);
    for (iz i = 0; i < rs.len; i++) {
        bashfield(b, rs[i].lex);
        bashfield(b, rs[i].real);
        if (holes) {
            bashfield(b, rs[i].deny ? Str("1") : Str("0"));
        } else {
            bashfield(b, rs[i].read ? Str("r") : Str("w"));
        }
    }
}

static Str bashguardencode(Arena *a, BashGuard *bg)
{
    Buf b(a, 1024);
    bashfield(&b, bashguardmagic);
    bashfield(&b, "mode");
    bashfield(&b, bg->mode==BASHG_PLAN   ? Str("plan")   :
                  bg->mode==BASHG_BYPASS ? Str("bypass") : Str("build"));
    bashfield(&b, "cwd");
    bashfield(&b, bg->g.cwd);
    bashfield(&b, "win");
    bashfield(&b, bg->g.win ? Str("1") : Str("0"));
    bashguardroots(&b, "roots", bg->g.roots, 0);
    bashguardroots(&b, "holes", bg->g.holes, 1);
    bashfield(&b, "config");
    print(&b, (i64)bg->config.len);
    putbyte(&b, 0);
    for (iz i = 0; i < bg->config.len; i++) {
        bashfield(&b, bg->config[i]);
    }
    bashfield(&b, "state");
    bashfield(&b, bg->statereal);
    bashfield(&b, "plan");
    bashfield(&b, bg->planfile);
    bashfield(&b, "scratch");
    bashfield(&b, bg->scratchreal);
    bashguardstrs(&b, "keys", bg->keys);
    bashfield(&b, "sandbox");
    bashfield(&b, sandboxnames[bg->sandbox]);
    bashfield(&b, bg->sbdetail);
    bashfield(&b, bg->sbfail ? Str("1") : Str("0"));
    bashguardstrs(&b, "temps", bg->temps);
    bashguardpaths(&b, "caches", bg->caches);
    bashguardstrs(&b, "gitdirs", bg->gitdirs);
    bashguardpaths(&b, "gitkeep", bg->gitkeep);
    bashguardpaths(&b, "sockets", bg->sockets);
    bashguardpaths(&b, "runtime", bg->runtime);
    bashfield(&b, "peers");
    bashfield(&b, bg->peers);
    bashfield(&b, "end");
    return finish(&b);
}

// A count, then that many roots or holes, else bad.
static Slice<GuardRoot> bashguardrootsof(Arena *a, Str *in, b32 *bad, b32 holes)
{
    Slice<GuardRoot> r = {};
    Int n = parseint(bashnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        GuardRoot t = {};
        t.lex  = bashnext(in, bad);
        t.real = bashnext(in, bad);
        Str k  = bashnext(in, bad);
        if (holes) {
            *bad |= k!="0" && k!="1";
            t.deny = k == "1";
        } else {
            *bad  |= k!="r" && k!="w";
            t.read = k == "r";
        }
        *bad |= !t.lex.len || !t.real.len;
        r = push(a, r, t);
    }
    return r;
}

// A key, then a count and that many strings, else bad.
static Slice<Str> bashguardstrsof(Arena *a, Str *in, b32 *bad, Str key)
{
    Slice<Str> r = {};
    *bad |= bashnext(in, bad) != key;
    Int n = parseint(bashnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        r = push(a, r, bashnext(in, bad));
    }
    return r;
}

// A key, then a count and that many paths and kinds, else bad.
static Slice<BashGuardPath> bashguardpathsof(Arena *a, Str *in, b32 *bad, Str key)
{
    Slice<BashGuardPath> r = {};
    *bad |= bashnext(in, bad) != key;
    Int n = parseint(bashnext(in, bad));
    if (*bad || !n.ok || n.val<0 || n.val>in->len) {
        *bad = 1;
        return r;
    }
    for (i64 i = 0; i < n.val && !*bad; i++) {
        BashGuardPath p = {};
        p.path = bashnext(in, bad);
        Str k  = bashnext(in, bad);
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
static BashGuard bashguarddecode(Arena *a, Str data)
{
    BashGuard r   = {};
    BashGuard g   = {};
    Str       in  = data;
    b32       bad = 0;
    // An engine older than its binary, replaced under it, writes another
    // version: refused, never run unconfined
    if (bashnext(&in, &bad) != bashguardmagic) return r;
    if (bashnext(&in, &bad) != "mode")         return r;
    Str mode = bashnext(&in, &bad);
    g.mode = mode=="plan" ? BASHG_PLAN : mode=="bypass" ? BASHG_BYPASS : BASHG_BUILD;
    if (mode!="plan" && mode!="bypass" && mode!="build") return r;
    if (bashnext(&in, &bad) != "cwd")          return r;
    g.g.cwd  = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "win")          return r;
    Str win = bashnext(&in, &bad);
    if (win!="0" && win!="1")                  return r;
    g.g.win  = win == "1";
    if (bashnext(&in, &bad) != "roots")        return r;
    g.g.roots = bashguardrootsof(a, &in, &bad, 0);
    if (bad || bashnext(&in, &bad) != "holes") return r;
    g.g.holes = bashguardrootsof(a, &in, &bad, 1);
    if (bad || bashnext(&in, &bad) != "config") return r;
    Int n = parseint(bashnext(&in, &bad));
    if (bad || !n.ok || n.val<0 || n.val>in.len) return r;
    for (i64 i = 0; i < n.val; i++) {
        g.config = push(a, g.config, bashnext(&in, &bad));
    }
    if (bashnext(&in, &bad) != "state")        return r;
    g.statereal   = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "plan")         return r;
    g.planfile    = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "scratch")      return r;
    g.scratchreal = bashnext(&in, &bad);
    g.keys = bashguardstrsof(a, &in, &bad, "keys");
    if (bad || bashnext(&in, &bad) != "sandbox") return r;
    Str sb = bashnext(&in, &bad);
    g.sandbox = -1;
    for (i32 i = 0; i < countof(sandboxnames); i++) {
        g.sandbox = sandboxnames[i]==sb ? i : g.sandbox;
    }
    g.sbdetail = bashnext(&in, &bad);
    Str fail   = bashnext(&in, &bad);
    if (g.sandbox<0 || (fail!="0" && fail!="1")) return r;
    g.sbfail  = fail == "1";
    g.temps   = bashguardstrsof(a, &in, &bad, "temps");
    g.caches  = bashguardpathsof(a, &in, &bad, "caches");
    g.gitdirs = bashguardstrsof(a, &in, &bad, "gitdirs");
    g.gitkeep = bashguardpathsof(a, &in, &bad, "gitkeep");
    g.sockets = bashguardpathsof(a, &in, &bad, "sockets");
    g.runtime = bashguardpathsof(a, &in, &bad, "runtime");
    if (bad || bashnext(&in, &bad) != "peers") return r;
    g.peers   = bashnext(&in, &bad);
    if (bashnext(&in, &bad)!="end" || bad || in.len || !g.g.cwd.len) return r;
    g.ok = 1;
    return g;
}

static b32 bashguardsame(Str a, Str b, b32 win)
{
    return a.len && (win ? equalfold(a, b) : a==b);
}

// Whether a write reaches git's control files (gitkeep): its hooks and
// configuration, which git itself runs outside any sandbox.
static b32 bashguardgit(BashGuard *bg, Str lex, Str real)
{
    b32 win = bg->g.win;
    for (iz i = 0; i < bg->gitkeep.len; i++) {
        BashGuardPath *k = &bg->gitkeep[i];
        if (k->kind == GUARDP_DIR) {
            if (within(k->path, lex, win) || (real.data && within(k->path, real, win))) {
                return 1;
            }
        } else if (bashguardsame(k->path, lex, win) ||
                   (real.data && bashguardsame(k->path, real, win))) {
            return 1;
        }
    }
    return 0;
}
