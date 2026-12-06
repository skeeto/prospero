// "bash (builtin)": the guard over what a script names itself, through
// libunabashed's access hook (decisions.md, 2026-11-23 and 2026-11-28).
// The engine writes the session's guard to a file (--guard FILE) for
// each agent run; the host (main_posix.cpp, main_win32.cpp) reads it
// and asks bashguardcheck at each access. Portable, and needing no
// library, so the tests cover it.
//
// The policy: the user's denies hold every access. A read (an open to
// read: a redirection, $(<f), source, BASH_ENV), a cd, and a glob's
// listing reach only what the read tool reads without asking: the
// workspace, the roots and grants, scratch, the session's records and
// plan files, and devices; in Bypass, anything. A write (an open to
// write, create, truncate or append, and a rename's target) needs the
// workspace or a write grant, but for a device (/dev/null, /dev/tty);
// plan mode writes only the plan file and scratch; either also writes
// where the sandbox lets programs (caches, [sandbox] writable, in Plan
// the temporary directories, in Build a linked worktree's git dir), but
// never another session's scratch; Bypass writes anywhere but the state
// directory; the configuration's files and, but in Bypass, git's control
// files (its config and hooks) are refused, as the file tools ask about
// them each time. A link is judged where it leads, a .. after a link where
// the kernel takes it, and on Windows a device, stream or network path
// is refused but for a device's own name (//./NUL). The library says
// what each access is for (ub_access.why, unabashed 0.10.0), and
// bashguardclass sorts them: a here-document's file, tests, PATH
// searches, cd's probes, and what a login profile reads, when nothing
// the script set could have steered it, are held to the denies alone. The hook cannot wait for an answer, so what the
// file tools would ask about is refused, with a reason that sends the
// agent to them. Programs the script runs are not held: they open what
// they like.
//
// Prospero's own state, the state directory but for what the session
// may reach there (the session's records, plan files and memory, read;
// a No folder working directory), and the files its configuration's
// file:PATH secrets name, are refused in every mode, for reads, writes,
// cd and globs: what is there steers Prospero itself (its socket, its
// approvals, its credentials). The engine leaves out of the file any
// grant inside the state directory, so only those roots remain there.
//
// The file, NUL-separated: a version line, then "mode" (build, plan or
// bypass), "cwd", "home", "win" (0 or 1), "roots" with a count and
// that many lex, real and kind ("r" for reads only, else "w"), "holes"
// likewise with lex, real and deny (0 or 1), "config" with a count of
// real paths, "state" lex and real, "plan" the plan file, "scratch"
// lex and real, "keys" with a count of real paths, then the sandbox's
// (sandbox.cpp): "sandbox" its backend (off, seatbelt, bwrap or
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
    Str        statelex;    // the state directory
    Str        statereal;
    Str        planfile;    // normalized, absolute; empty: none
    Str        scratchlex;  // the session's scratch directory
    Str        scratchreal;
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

static Str const bashguardmagic = "prospero-bash-guard 3";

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
    bashfield(&b, "home");
    bashfield(&b, bg->g.home);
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
    bashfield(&b, bg->statelex);
    bashfield(&b, bg->statereal);
    bashfield(&b, "plan");
    bashfield(&b, bg->planfile);
    bashfield(&b, "scratch");
    bashfield(&b, bg->scratchlex);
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
    // An engine older than its binary, replaced under it, writes the
    // version before, which has no sandbox: it runs unsandboxed
    Str  magic = bashnext(&in, &bad);
    b32  v2    = magic == "prospero-bash-guard 2";
    if (magic!=bashguardmagic && !v2)          return r;
    if (bashnext(&in, &bad) != "mode")         return r;
    Str mode = bashnext(&in, &bad);
    g.mode = mode=="plan" ? BASHG_PLAN : mode=="bypass" ? BASHG_BYPASS : BASHG_BUILD;
    if (mode!="plan" && mode!="bypass" && mode!="build") return r;
    if (bashnext(&in, &bad) != "cwd")          return r;
    g.g.cwd  = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "home")         return r;
    g.g.home = bashnext(&in, &bad);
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
    g.statelex    = bashnext(&in, &bad);
    g.statereal   = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "plan")         return r;
    g.planfile    = bashnext(&in, &bad);
    if (bashnext(&in, &bad) != "scratch")      return r;
    g.scratchlex  = bashnext(&in, &bad);
    g.scratchreal = bashnext(&in, &bad);
    g.keys = bashguardstrsof(a, &in, &bad, "keys");
    if (v2) {
        if (bashnext(&in, &bad)!="end" || bad || in.len || !g.g.cwd.len) return r;
        g.ok = 1;
        return g;
    }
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

// What the hook asks, as the library's operations come down to here.
enum : i32 {
    BASHG_READ,   // an open to read
    BASHG_WRITE,  // an open to write, create, truncate or append
    BASHG_TEMP,   // a here-document's file, made in a directory
    BASHG_LOOK,   // anything else: a test, a PATH search, a link read
    BASHG_ENTER,  // the directory cd, pushd or popd decides on
    BASHG_LIST,   // a glob's listing or probe
};

// The library's numbering of ub_access (unabashed.h, 0.10.0), copied so
// that this file needs no library; the hosts check that they agree.
enum : i32 {
    BASHG_UB_OPEN = 1, BASHG_UB_STAT, BASHG_UB_READLINK, BASHG_UB_LIST,
    BASHG_UB_TEMPFILE,
};
enum : i32 {
    BASHG_UB_WRITES = 2|4|8|16,  // UB_WRITE|UB_CREATE|UB_TRUNC|UB_APPEND
};
enum : i32 {
    BASHG_WHY_OTHER, BASHG_WHY_REDIRECT, BASHG_WHY_SOURCE, BASHG_WHY_SCRIPT,
    BASHG_WHY_COMMAND, BASHG_WHY_CHDIR, BASHG_WHY_CDPATH, BASHG_WHY_TEST,
    BASHG_WHY_GLOB, BASHG_WHY_COMPLETE, BASHG_WHY_HISTORY, BASHG_WHY_HEREDOC,
    BASHG_WHY_BUILTIN, BASHG_WHY_CONFIG,
    BASHG_WHY_STARTUP = 0x100,
};

// An access as the library asks it (op, flags, why), as the guard holds
// it. A write is always a write. With own, what the startup files read
// is the user's (a login profile), but for the BASH_ENV or ENV file
// itself (CONFIG); the host sets own only when the script cannot have
// steered startup: no BASH_ENV or ENV, and HOME the user's, since all
// of BASH_ENV's own work is marked startup too. A #! line is read only
// to report a bad interpreter. Any other open, a script without #!
// included (the shell runs it, and verbose shows it), is a read.
// Completion's listings (compgen -f) are a glob's.
static i32 bashguardclass(i32 op, i32 flags, i32 why, b32 own)
{
    i32 w = why & 0xff;
    if (op==BASHG_UB_OPEN && (flags & BASHG_UB_WRITES)) {
        return BASHG_WRITE;
    } else if (op == BASHG_UB_TEMPFILE) {
        return BASHG_TEMP;
    } else if (own && (why & BASHG_WHY_STARTUP) && w!=BASHG_WHY_CONFIG) {
        return BASHG_LOOK;
    } else if (op==BASHG_UB_OPEN || (op!=BASHG_UB_STAT && op!=BASHG_UB_READLINK &&
                                     op!=BASHG_UB_LIST)) {
        return w==BASHG_WHY_COMMAND ? BASHG_LOOK : BASHG_READ;
    } else if (op == BASHG_UB_READLINK) {
        return BASHG_LOOK;
    } else if (w == BASHG_WHY_CHDIR) {
        return BASHG_ENTER;
    } else if (w==BASHG_WHY_GLOB || w==BASHG_WHY_COMPLETE) {
        return BASHG_LIST;
    }
    return BASHG_LOOK;
}

// The answer, and with a refusal, why.
enum : i32 {
    BASHG_ALLOW,
    BASHG_DENIED,   // the user's deny
    BASHG_OUTSIDE,  // a write outside the workspace and the grants
    BASHG_CONFIG,   // Prospero's configuration
    BASHG_PLANNED,  // plan mode
    BASHG_HIDDEN,   // Prospero's own state, or a secret's file
    BASHG_GIT,      // git's control files (Build, Plan)
    BASHG_UNREAD,   // a read outside the workspace and the grants
    BASHG_LINKOUT,  // a read through a link leading out of them
    BASHG_FAR,      // Windows: a device, stream or network path
    BASHG_UNENTER,  // a cd outside the workspace and the grants
    BASHG_UNLIST,   // a glob outside them
    BASHG_QUIET,    // refused without a reason, so the shell passes it
                    // by: a glob's step into a deny, a link out or a hole,
                    // a PATH, source or CDPATH candidate in a deny
};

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

// Whether a write outside the workspace may go ahead all the same, as
// the sandbox lets programs (sandboxplan): into caches and the folders
// of [sandbox] writable, in Plan mode the temporary directories, in
// Build a linked worktree's git dir. Judged by the real path alone.
static b32 bashguardextra(BashGuard *bg, Str real)
{
    b32 win = bg->g.win;
    if (!real.data) {
        return 0;
    }
    for (iz i = 0; i < bg->caches.len; i++) {
        if (within(bg->caches[i].path, real, win)) {
            return 1;
        }
    }
    for (iz i = 0; bg->mode==BASHG_PLAN && i < bg->temps.len; i++) {
        if (within(bg->temps[i], real, win)) {
            return 1;
        }
    }
    for (iz i = 0; bg->mode==BASHG_BUILD && i < bg->gitdirs.len; i++) {
        if (within(bg->gitdirs[i], real, win)) {
            return 1;
        }
    }
    return 0;
}

// Whether a write lands in another session's scratch directory: under
// the base of them all (peers), but not in this session's own.
static b32 bashguardpeer(BashGuard *bg, Str lex, Str real)
{
    b32 win = bg->g.win;
    Str at  = real.data ? real : lex;
    if (!bg->peers.len || !within(bg->peers, at, win) || bashguardsame(bg->peers, at, win)) {
        return 0;
    }
    return !bg->scratchreal.len || !within(bg->scratchreal, at, win);
}

// The decision, once the path is judged: lex its normalized form, real
// its real path (null if none), inside, diverged and deny as guardpath
// gave them, and device whether the target is an existing device, not
// a file.
static i32 bashguarddecide(BashGuard *bg, i32 op, Str lex, Str real, b32 inside,
                           b32 diverged, Str deny, b32 device)
{
    b32 win  = bg->g.win;
    b32 plan = bashguardsame(bg->planfile, lex, win) ||
               (real.data && bashguardsame(bg->planfile, real, win));
    if (deny.data) {
        return BASHG_DENIED;
    } else if (op==BASHG_TEMP || op==BASHG_LOOK) {
        return BASHG_ALLOW;
    } else if (op==BASHG_ENTER || op==BASHG_LIST) {
        if (inside || bg->mode==BASHG_BYPASS) {
            return BASHG_ALLOW;
        }
        return op==BASHG_ENTER ? BASHG_UNENTER : BASHG_UNLIST;
    } else if (op == BASHG_READ) {
        if (inside || plan || device || bg->mode==BASHG_BYPASS) {
            return BASHG_ALLOW;
        }
        return diverged ? BASHG_LINKOUT : BASHG_UNREAD;
    } else if (device) {
        return BASHG_ALLOW;
    }
    b32 planning = bg->mode == BASHG_PLAN;
    if (bg->mode == BASHG_BYPASS) {
        return BASHG_ALLOW;  // but Prospero's state (bashguardhidden)
    } else if (planning && plan) {
        return BASHG_ALLOW;
    } else if (planning && bg->scratchlex.len && bg->scratchreal.len &&
               within(bg->scratchlex, lex, win) && lex.len>bg->scratchlex.len &&
               real.data && within(bg->scratchreal, real, win)) {
        return BASHG_ALLOW;
    }
    for (iz i = 0; real.data && i < bg->config.len; i++) {
        if (bashguardsame(bg->config[i], real, win)) {
            return BASHG_CONFIG;
        }
    }
    if (bashguardgit(bg, lex, real)) {
        return BASHG_GIT;
    } else if (bashguardpeer(bg, lex, real)) {
        return planning ? BASHG_PLANNED : BASHG_OUTSIDE;
    } else if ((inside && !planning) || bashguardextra(bg, real)) {
        return BASHG_ALLOW;
    }
    return planning ? BASHG_PLANNED : BASHG_OUTSIDE;
}

// The reason a refusal gives the script, on one line and well under the
// library's 255 bytes: the library puts the name the script used first.
static Str bashguardwhy(i32 r)
{
    switch (r) {
    case BASHG_DENIED:
        return "denied by the user; continue without it, and do not reach it another way";
    case BASHG_OUTSIDE:
        return "outside your workspace; write it with the file tools, which ask the user";
    case BASHG_CONFIG:
        return "Prospero's configuration; change it with the file tools, which ask the user";
    case BASHG_PLANNED:
        return "plan mode is on: only the plan file and your scratch files may change";
    case BASHG_HIDDEN:
        return "Prospero's own state, or a secret of its configuration: no command "
               "may read or change it; continue without it";
    case BASHG_GIT:
        return "git's own configuration or hooks, which git runs unsandboxed; change "
               "it with the file tools, which ask the user";
    case BASHG_UNREAD:
        return "outside your workspace; read it with the read tool, which asks the "
               "user; once they always allow its folder, commands can read it too";
    case BASHG_LINKOUT:
        return "a link leads it out of your workspace; read it with the read tool, "
               "which asks the user; once they always allow where it leads, "
               "commands can read it too";
    case BASHG_FAR:
        return "a Windows device, stream or network path; name the file by its "
               "drive path instead";
    case BASHG_UNENTER:
        return "outside your workspace, or a link leads out of it; look there with "
               "the read and glob tools, which ask the user; once they always allow "
               "it, cd can go there too";
    case BASHG_UNLIST:
        return "outside your workspace, or a link leads out of it; search there with "
               "the glob tool, which asks the user; once they always allow it, "
               "globs can match there too";
    }
    return {};
}

// A Windows device by its own name, as the library names /dev/null
// and /dev/tty: //./NUL, //./CONIN$, //./CONOUT$.
static b32 bashguardwindev(Str path)
{
    if (path.len<5 || !issep(path[0], 1) || !issep(path[1], 1) || path[2]!='.' ||
            !issep(path[3], 1)) {
        return 0;
    }
    Str name = cuthead(path, 4);
    for (iz i = 0; i < name.len; i++) {
        if (issep(name[i], 1)) {
            return 0;
        }
    }
    return windevname(name);
}

// A Windows path that may reach a device, a stream or the network
// rather than a file (devicepath, netpath): refused in every mode, as
// commands' paths are, but for a device's own name.
static b32 bashguardfar(Str path)
{
    return !bashguardwindev(path) && (devicepath(path, 1) || netpath(path, 1));
}

// An absolute POSIX path as the kernel takes it: each .. from where
// the path so far really is, as after a link it is the parent of the
// link's target, not of the link. Without a .. it is only normalized,
// with no lookups; a prefix that does not resolve keeps its name, as
// the kernel would fail there anyway.
static Str bashguardphys(Os *os, Arena *a, Str cwd, Str path)
{
    Str raw  = path.len && path[0]=='/' ? path : concat(a, concat(a, cwd, "/"), path);
    b32 dots = 0;
    for (Str rest = raw; rest.len && !dots;) {
        Cut c = cut(rest, '/');
        dots  = c.head == "..";
        rest  = c.tail;
        if (!c.ok) break;
    }
    if (!dots) {
        return normpath(a, cwd, path, 0);
    }
    Str cur = "/";
    for (Str rest = raw;;) {
        Cut c = cut(rest, '/');
        if (c.head == "..") {
            Str real = os_realpath(os, a, cur);
            Str at   = real.data ? real : cur;
            iz  n    = at.len;
            for (; n>1 && at[n-1]!='/'; n--) {}
            cur = n>1 ? takehead(at, n-1) : Str("/");
        } else if (c.head.len && c.head!=".") {
            cur = cur=="/" ? concat(a, "/", c.head) : concat(a, concat(a, cur, "/"), c.head);
        }
        if (!c.ok) break;
        rest = c.tail;
    }
    return cur;
}

// Whether what the startup files read is the user's own, for
// bashguardclass: not when the run's environment, which carried
// exports shape, names a BASH_ENV or ENV (whose whole run is marked
// startup), nor a home other than the user's (whose profile the agent
// could have written). Windows: USERPROFILE too, and either slash.
static b32 bashguardown(BashGuard *bg, Slice<Str> env)
{
    b32 win = bg->g.win;
    if (envget(env, "BASH_ENV", win).len || envget(env, "ENV", win).len) {
        return 0;
    }
    Str homes[] = {"HOME", "USERPROFILE"};
    for (iz i = 0; i < (win ? 2 : 1); i++) {
        Str v = envget(env, homes[i], win);
        if (!v.len) {
            continue;
        }
        Str h = bg->g.home;
        for (; v.len>1 && (v[v.len-1]=='/' || (win && v[v.len-1]=='\\')); v.len--) {}
        for (; h.len>1 && h[h.len-1]=='/'; h.len--) {}
        b32 same = v.len == h.len;
        for (iz j = 0; same && j < v.len; j++) {
            u8 a = v[j], b = h[j];
            if (win) {
                a = a=='\\' ? '/' : a>='A' && a<='Z' ? (u8)(a+32) : a;
                b = b=='\\' ? '/' : b>='A' && b<='Z' ? (u8)(b+32) : b;
            }
            same = a == b;
        }
        if (!same) {
            return 0;
        }
    }
    return 1;
}

// Whether a path, lexically (absolute and normalized), names the state
// directory or a secret's file: a look with no lookups, for an access
// otherwise judged without any (a read, cd or glob in Bypass).
static b32 bashguardnear(BashGuard *bg, Str lex)
{
    b32 win = bg->g.win;
    if ((bg->statelex.len && within(bg->statelex, lex, win)) ||
            (bg->statereal.len && within(bg->statereal, lex, win))) {
        return 1;
    }
    for (iz i = 0; i < bg->keys.len; i++) {
        if (bashguardsame(bg->keys[i], lex, win)) {
            return 1;
        }
    }
    return 0;
}

// Whether an access of kind op (READ, WRITE, ENTER or LIST) reaches
// Prospero's own state: a secret's file, or the state directory but for
// the plan file and the roots inside it (the session's records, plan
// files and memory for reads, a No folder working directory), lex the
// path as the kernel takes it and real its real path, if known.
static b32 bashguardhidden(BashGuard *bg, i32 op, Str lex, Str real)
{
    b32 win = bg->g.win;
    for (iz i = 0; i < bg->keys.len; i++) {
        if (bashguardsame(bg->keys[i], lex, win) ||
                (real.data && bashguardsame(bg->keys[i], real, win))) {
            return 1;
        }
    }
    b32 in = (bg->statelex.len && within(bg->statelex, lex, win)) ||
             (bg->statereal.len && within(bg->statereal, lex, win)) ||
             (bg->statereal.len && real.data && within(bg->statereal, real, win));
    if (!in) {
        return 0;
    } else if (bashguardsame(bg->planfile, lex, win) ||
               (real.data && bashguardsame(bg->planfile, real, win))) {
        return 0;  // judged as the plan file, by mode
    }
    b32 read = op != BASHG_WRITE;
    for (iz i = 0; i < bg->g.roots.len; i++) {
        GuardRoot *t = &bg->g.roots[i];
        if ((t->read && !read) || !bg->statereal.len ||
                !within(bg->statereal, t->real, win)) {
            continue;
        }
        if (real.data ? within(t->real, real, win)
                      : within(t->lex, lex, win) || within(t->real, lex, win)) {
            return 0;
        }
    }
    return 1;
}

// The hook's question: an access of kind op to path, as the library
// names it (absolute; Windows: native with forward slashes). Without
// the user's denies, only what is held (a write, and outside Bypass a
// read, a cd or a glob, or in Bypass one naming the state directory)
// needs a look at the file system: a stat, as a PATH search, a test or
// cd's probe of each candidate makes (BASHG_LOOK), never does.
static i32 bashguardcheck(Os *os, Arena scratch, BashGuard *bg, i32 op, Str path)
{
    Guard *g      = &bg->g;
    b32    bypass = bg->mode == BASHG_BYPASS;
    b32    hide   = op==BASHG_READ || op==BASHG_WRITE || op==BASHG_ENTER || op==BASHG_LIST;
    b32    held   = op==BASHG_WRITE || (hide && !bypass);
    if (g->win && bashguardwindev(path)) {
        return BASHG_ALLOW;
    } else if (g->win && bashguardfar(path)) {
        return BASHG_FAR;
    }
    if (hide && !held && !cut(path, 0).ok) {
        // Bypass: Prospero's state by name alone, keeping reads free
        held = bashguardnear(bg, normpath(&scratch, g->cwd, path, g->win));
    }
    if (!held && !guardhasdeny(g)) {
        return BASHG_ALLOW;
    } else if (!path.len || cut(path, 0).ok) {
        return op==BASHG_WRITE ? BASHG_OUTSIDE : op==BASHG_READ  ? BASHG_UNREAD  :
               op==BASHG_ENTER ? BASHG_UNENTER : op==BASHG_LIST ? BASHG_UNLIST  :
               BASHG_ALLOW;
    }

    Str lex = g->win ? normpath(&scratch, g->cwd, path, 1)
                     : bashguardphys(os, &scratch, g->cwd, path);
    // A write through a link to something missing creates its target,
    // which the real path, resolving only what exists, would miss
    for (i32 hops = 0; op==BASHG_WRITE && !g->win; hops++) {
        Str to = os_readlink(os, &scratch, lex);
        if (!to.data) {
            break;
        } else if (hops == 8) {
            return BASHG_OUTSIDE;
        }
        iz n = lex.len;
        for (; n>1 && lex[n-1]!='/'; n--) {}
        lex = bashguardphys(os, &scratch, n>1 ? takehead(lex, n-1) : Str("/"), to);
    }

    GuardPath gp = guardpath(os, &scratch, g, lex, op!=BASHG_WRITE && op!=BASHG_TEMP);
    if (g->win && gp.real.data && (devicepath(gp.real, 1) || netpath(gp.real, 1))) {
        return BASHG_FAR;
    }
    b32 device = 0;
    if (op==BASHG_WRITE || (op==BASHG_READ && held && !gp.inside && !gp.deny.data)) {
        Str at = gp.real.data ? gp.real : lex;
        device = os_stat(os, scratch, at).type == STAT_OTHER;
    }
    if (!device && !gp.inside && !gp.real.data && held &&
            (op==BASHG_WRITE || op==BASHG_READ || bashguardnear(bg, lex))) {
        gp.real = realpathof(os, &scratch, lex, g->win);  // the config, the plan file
    }
    i32 r = bashguarddecide(bg, op, lex, gp.real, gp.inside, gp.diverged, gp.deny, device);
    if (r!=BASHG_DENIED && hide && bashguardhidden(bg, op, lex, gp.real)) {
        r = BASHG_HIDDEN;
    }
    // A glob that names a place outside fails, saying why (UB_LOUD), but
    // one that meets a deny, a link out or another session's worktree
    // inside the workspace, as */x or ** may, passes it by, as it always
    // has, and so does one that meets Prospero's state; so does source's
    // PATH search, a CDPATH search or a test meeting a deny, which
    // UB_LOUD would otherwise stop there (a command's PATH lookup skips a
    // refused candidate either way)
    if ((op==BASHG_LIST && r==BASHG_UNLIST && (gp.diverged || gp.holed)) ||
            ((op==BASHG_LIST || op==BASHG_LOOK) && r==BASHG_DENIED) ||
            (op==BASHG_LIST && r==BASHG_HIDDEN)) {
        return BASHG_QUIET;
    }
    return r;
}
