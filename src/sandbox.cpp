// The OS sandbox around the agent's commands (decisions.md, 2026-12-06,
// Part D, and 2026-12-07): the plan of what programs a run starts may write, read and
// reach, worked out from the guard file alone (sandboxguard.cpp), and its
// renderings for each backend. Portable and pure, so the tests cover
// it; the hosts apply it (main_posix.cpp, main_win32.cpp). On Windows
// paths have roots of their own ("C:/", "//h/s/"), and "/", the base
// rule's, stands for all of them.
//
// The policy, as the file tools hold their paths: programs write the
// workspace and write grants in Build, the plan file in Plan, anywhere
// in Bypass; in Build and Plan also scratch, the temporary directories
// (unless [guard] temp = ask), the repository's own caches (in Bypass
// too), the folders of [sandbox] writable, devices, and in Build a
// linked worktree's git dir; never the user's denies, and in Build and Plan
// never Prospero's configuration, git's control files, other sessions'
// worktrees or scratch. They read anywhere but the denies, Prospero's
// state (but what the session may reach there) and the files of file:
// secrets, and reach no hidden service (sockets).
//
// Rules are matched last to first, as Seatbelt matches its own, in
// three tiers. The first holds the mode's allows and the soft denies
// (the state directory, other sessions' scratch), by depth, so that the
// deepest rule wins: a session's own folder inside the state directory
// opens again. The second holds the user's denies and the roots inside
// them, also by depth, as a grant inside a deny opens that part again.
// The third holds the hard denies, which nothing opens: the
// configuration, git, other sessions' worktrees, secrets, sockets.

// What os_sandboxprobe found: the backend (SANDBOX_*, OFF for none),
// its detail for the guard (bwrap's path and features, Landlock's
// ABI), or why there is none.
struct SandboxProbe {
    i32 backend;
    Str detail;
    Str why;
    b32 root;    // Linux: Prospero runs as root, whom no limit on the network
                 // holds: bwrap leaves it its capabilities, and root's
                 // sockets reach services that start programs outside
    Str rundir;  // Linux: /run/user/UID, there or not
    b32 setuid;  // Linux: bwrap runs as root, so the network it gives a run
                 // is root's, and nothing can be brought into it
    Str pasta;   // Linux: passt's pasta, its path, which external takes
                 // (netkeep.cpp), or empty with why not in nopasta
    Str nopasta;
    Slice<Str> lacks;  // Linux: the programs it would use and could not, by
                       // path: once one changes, it is worth asking again
};

// The networks (SBNET_*) a sandbox cannot hold commands to, a bit each,
// 1<<SBNET_*: those are refused, never run with more.
static i32 sandboxunheld(SandboxProbe *p)
{
    if (p->backend==SANDBOX_OFF || p->backend==SANDBOX_LANDLOCK || p->root) {
        return 1<<SBNET_EXTERNAL | 1<<SBNET_LOCALHOST | 1<<SBNET_NONE;
    } else if (p->setuid) {
        return 1<<SBNET_EXTERNAL | 1<<SBNET_LOCALHOST;
    }
    return p->backend==SANDBOX_BWRAP && !p->pasta.len ? 1<<SBNET_EXTERNAL : 0;
}

enum : i32 {
    SBR_ALLOW,
    SBR_DENY,
};

struct SandboxRule {
    Str path;   // real, absolute
    b32 tree;   // the path and all inside it, else the path alone
    i32 act;    // SBR_*
    i32 tier;   // 0 the base, then 1, 2, 3
    b32 fold;   // also deny the last name in any case (APFS ignores it)
    b32 weak;   // a deny Landlock leaves unheld, inside writable
                //   folders: git's, holes, the user's, peers, sockets
};

struct SandboxFile {
    Str path;
    Str data;
};

struct SandboxPlan {
    i32                  backend;  // SANDBOX_*
    i32                  mode;     // GUARD_*
    b32                  win;
    Slice<SandboxRule>   writes;   // in order: the last match decides
    Slice<SandboxRule>   reads;
    Slice<SbGuardPath> sockets;  // hidden services
    i32                  net;      // SBNET_*: what is denied, a bit each
    b32                  xpc;      // macOS: XPC services may start (sbstarters)
    Slice<SbGuardPath> gitkeep;  // git's control files, as the guard has them
    Slice<Str>           pins;     // writable folders that hold protected
                                   //   paths, or are opened by theirs, which
                                   //   must not move
    Str                  tmpdir;   // TMPDIR where the run's is not writable
    Str                  cachedir; // tools' caches (sandboxcacheenv)
    Slice<Str>           mkdirs;   // to make before the sandbox applies
    Slice<SandboxFile>   files;    // macOS: to write once confined, as in a
                                   //   folder programs write (sbxcode)
    Str                  xcdia;    // macOS: a folder whose *.dia files, and
    Str                  xcstamp;  //   a file, that Xcode must write there
    Str                  detail;   // the probe's (SbGuard sbdetail)
    Str                  state;    // the state directory, real
    Str                  cwd;      // where the run starts
    Slice<SbGuardPath> runtime;  // Linux: the runtime folders (GUARDP_RUNDIR)
                                   //   and what stays in it (GUARDP_KEEP)
};

// A path's depth: how many names it has.
static i32 sandboxdepth(Str p)
{
    i32 n = 0;
    for (iz i = 0; i < p.len; i++) {
        n += p[i]=='/' && i+1<p.len;
    }
    return n + (p.len>1);
}

// Whether path is root or inside it, where "/" holds every path, as
// on Windows no path is inside it.
static b32 sbwithin(Str root, Str path, b32 win)
{
    return root=="/" ? path.len>0 : within(root, path, win);
}

static b32 sandboxmatch(SandboxRule *r, Str path, b32 win)
{
    return r->tree ? sbwithin(r->path, path, win)
                   : (win ? equalfold(r->path, path) : r->path==path);
}

// The plan's verdict on a path, real and absolute: whether programs may
// write it, or read it.
static b32 sandboxallows(SandboxPlan *p, Str path, b32 write)
{
    Slice<SandboxRule> rs = write ? p->writes : p->reads;
    for (iz i = rs.len-1; i >= 0; i--) {
        if (sandboxmatch(&rs[i], path, p->win)) {
            return rs[i].act == SBR_ALLOW;
        }
    }
    return 1;  // the base rule always matches, so never here
}

static b32 sandboxless(SandboxRule *a, SandboxRule *b)
{
    if (a->tier != b->tier) {
        return a->tier < b->tier;
    } else if (a->tier == 3) {
        return 0;  // in the order given
    }
    i32 da = sandboxdepth(a->path), db = sandboxdepth(b->path);
    if (da != db) {
        return da < db;
    }
    return a->act==SBR_ALLOW && b->act!=SBR_ALLOW;  // a deny wins a tie
}

struct SandboxBuild {
    Arena             *a;
    Slice<SandboxRule> rs;
    b32                win;
};

static void sbrule(SandboxBuild *b, Str path, b32 tree, i32 act, i32 tier, b32 fold = 0,
                   b32 weak = 0)
{
    if (!path.len || (path!="/" && !pathroot(path, b->win)) || cut(path, 0).ok) {
        return;  // never a rule on nothing, nor on a relative path
    }
    SandboxRule r = {};
    r.path = path;
    r.tree = tree;
    r.act  = act;
    r.tier = tier;
    r.fold = fold;
    r.weak = weak;
    b->rs  = push(b->a, b->rs, r);
}

// Whether every path rule q matches, rule p matches too. Matching by
// fold widens a rule's set, so q may fold, but never p; and Landlock
// drops weak rules, so only a weak one may cover a weak one.
static b32 sbcovers(SandboxRule *q, SandboxRule *p, b32 win)
{
    if (p->fold || (q->weak && !p->weak)) {
        return 0;  // nor may a weak rule stand for one Landlock keeps
    } else if (q->tree) {
        return sbwithin(q->path, p->path, win);
    }
    return !p->tree && (win ? equalfold(q->path, p->path) : q->path==p->path);
}

// Whether some path matches both rules (a folding rule by any case).
static b32 sboverlaps(SandboxRule *r, SandboxRule *p, b32 win)
{
    b32 fw = win || r->fold || p->fold;
    return (r->tree && sbwithin(r->path, p->path, fw)) ||
           (p->tree && sbwithin(p->path, r->path, fw)) ||
           (fw ? equalfold(r->path, p->path) : r->path==p->path);
}

// Rules that never decide a verdict, dropped: each one costs Seatbelt
// time, superlinear past a few hundred, and a grant per folder inside
// the workspace adds up. A rule goes when a later one covers it, as the
// last match decides; then when an earlier one with its verdict covers
// it and none between them overlaps it. Each pass removes at once, which
// holds: what covers a removed rule is kept, or covers it in turn.
static Slice<SandboxRule> sbprune(Slice<SandboxRule> rs, b32 win, Arena *a)
{
    for (i32 pass = 0; pass < 2; pass++) {
        b32 *dead = alloc<b32>(a, rs.len);
        iz   live = rs.len;
        for (iz i = 0; i < rs.len; i++) {
            SandboxRule *p = &rs[i];
            if (p->fold) {
                // none covers it (sbcovers)
            } else if (pass == 0) {
                for (iz j = i+1; j<rs.len && !dead[i]; j++) {
                    dead[i] = sbcovers(&rs[j], p, win);
                }
            } else {
                for (iz j = i-1; j >= 0; j--) {
                    if (sbcovers(&rs[j], p, win) && rs[j].act==p->act) {
                        dead[i] = 1;
                        break;
                    } else if (sboverlaps(&rs[j], p, win)) {
                        break;
                    }
                }
            }
            live -= dead[i];
        }
        Slice<SandboxRule> keep = {};
        keep.data = alloc<SandboxRule>(a, live);
        for (iz i = 0; i < rs.len; i++) {
            if (!dead[i]) {
                keep.data[keep.len++] = rs[i];
            }
        }
        keep.cap = keep.len;
        rs = keep;
    }
    return rs;
}

static Slice<SandboxRule> sbsorted(SandboxBuild *b, Arena scratch)
{
    sort(b->rs.data, b->rs.len, sandboxless, scratch);
    return b->rs;
}

// Whether root r of the guard is in the mode's writable set: in Build
// and Bypass a write root, in Plan only scratch.
static b32 sbwroot(SbGuard *bg, GuardRoot *r)
{
    if (r->read) {
        return 0;
    } else if (bg->mode == GUARD_PLAN) {
        return bg->scratchreal.len && r->real==bg->scratchreal;
    }
    return 1;
}

static SandboxPlan sandboxplan(Arena *a, SbGuard *bg, i32 platform)
{
    (void)platform;
    SandboxPlan p   = {};
    b32         win = bg->g.win;
    p.backend = bg->sandbox;
    p.mode    = bg->mode;
    p.win     = win;
    b32 bypass = bg->mode == GUARD_BYPASS;
    b32 plan   = bg->mode == GUARD_PLAN;
    Str state  = bg->statereal;

    // Writes
    SandboxBuild w = {a, {}, win};
    sbrule(&w, "/", 1, bypass ? SBR_ALLOW : SBR_DENY, 0);
    if (!bypass) {
        if (!win) {
            sbrule(&w, "/dev", 1, SBR_ALLOW, 1);
        }
        sbrule(&w, bg->scratchreal, 1, SBR_ALLOW, 1);
        for (iz i = 0; i < bg->caches.len; i++) {
            sbrule(&w, bg->caches[i].path, 1, SBR_ALLOW, 1);
        }
        if (bg->peers.len) {
            sbrule(&w, bg->peers, 1, SBR_DENY, 1, 0, 1);
        }
    }
    if (plan) {
        for (iz i = 0; i < bg->temps.len; i++) {
            sbrule(&w, bg->temps[i], 1, SBR_ALLOW, 1);
        }
    } else {
        for (iz i = 0; i < bg->g.roots.len; i++) {
            GuardRoot *r = &bg->g.roots[i];
            if (!r->read && (!bypass || (state.len && within(state, r->real, win)))) {
                sbrule(&w, r->real, 1, SBR_ALLOW, 1);
            }
        }
    }
    if (!bypass && !plan) {
        for (iz i = 0; i < bg->gitdirs.len; i++) {
            sbrule(&w, bg->gitdirs[i], 1, SBR_ALLOW, 1);
        }
    }
    if (state.len) {
        sbrule(&w, state, 1, SBR_DENY, 1);
    }
    if (bg->cachedir.len) {
        // In the state directory, deeper, so that it opens again there
        sbrule(&w, bg->cachedir, 1, SBR_ALLOW, 1);
    }
    if ((plan || bypass) && bg->planfile.len) {
        sbrule(&w, bg->planfile, 0, SBR_ALLOW, 1);
    }

    // Reads
    SandboxBuild r = {a, {}, win};
    sbrule(&r, "/", 1, SBR_ALLOW, 0);
    if (state.len) {
        sbrule(&r, state, 1, SBR_DENY, 1);
        for (iz i = 0; i < bg->g.roots.len; i++) {
            GuardRoot *t = &bg->g.roots[i];
            if (within(state, t->real, win)) {
                sbrule(&r, t->real, 1, SBR_ALLOW, 1);
            }
        }
        if (bg->planfile.len && within(state, bg->planfile, win)) {
            sbrule(&r, bg->planfile, 0, SBR_ALLOW, 1);
        }
    }
    if (bg->cachedir.len) {
        sbrule(&r, bg->cachedir, 1, SBR_ALLOW, 1);
    }

    // The user's denies, and the roots inside them, which open them again
    for (iz i = 0; i < bg->g.holes.len; i++) {
        GuardRoot *h = &bg->g.holes[i];
        if (!h->deny) {
            continue;
        }
        sbrule(&w, h->real, 1, SBR_DENY, 2, 0, 1);
        sbrule(&r, h->real, 1, SBR_DENY, 2, 0, 1);
        for (iz j = 0; j < bg->g.roots.len; j++) {
            GuardRoot *t = &bg->g.roots[j];
            if (t->real!=h->real && within(h->real, t->real, win)) {
                sbrule(&r, t->real, 1, SBR_ALLOW, 2);
                if (sbwroot(bg, t)) {
                    sbrule(&w, t->real, 1, SBR_ALLOW, 2);
                }
            }
        }
        // The repository's caches, Prospero's own as the session's roots
        // there are, where the variables lead
        if (bg->cachedir.len && bg->cachedir!=h->real && within(h->real, bg->cachedir, win)) {
            sbrule(&r, bg->cachedir, 1, SBR_ALLOW, 2);
            sbrule(&w, bg->cachedir, 1, SBR_ALLOW, 2);
        }
    }

    // What nothing opens
    if (!bypass) {
        for (iz i = 0; i < bg->gitown.len; i++) {
            if (!i) {
                sbrule(&w, parentdir(bg->gitown[i]), 1, SBR_DENY, 3, 0, 1);
            }
            sbrule(&w, bg->gitown[i], 1, SBR_ALLOW, 3);
        }
        for (iz i = 0; i < bg->g.holes.len; i++) {
            if (!bg->g.holes[i].deny) {
                sbrule(&w, bg->g.holes[i].real, 1, SBR_DENY, 3, 0, 1);
            }
        }
        for (iz i = 0; i < bg->config.len; i++) {
            sbrule(&w, bg->config[i], 0, SBR_DENY, 3, 1);
        }
        for (iz i = 0; i < bg->configdirs.len; i++) {
            sbrule(&w, bg->configdirs[i], 1, SBR_DENY, 3, 1);
        }
        for (iz i = 0; i < bg->gitkeep.len; i++) {
            // One that is there needs no folding: it is matched by its true
            // name. Seatbelt takes its time over each regex, and a
            // repository may have many worktrees. A link is its own only to
            // Seatbelt: a mount, or BaseContainer's rule, is where it leads
            SbGuardPath *k = &bg->gitkeep[i];
            b32 now  = k->kind==GUARDP_DIRNOW || k->kind==GUARDP_LINK;
            b32 tree = k->kind==GUARDP_DIR    || k->kind==GUARDP_DIRNOW;
            if (k->kind!=GUARDP_LINK || p.backend==SANDBOX_SEATBELT) {
                sbrule(&w, k->path, tree, SBR_DENY, 3, !now, 1);
            }
        }
    }
    for (iz i = 0; i < bg->keys.len; i++) {
        sbrule(&w, bg->keys[i], 0, SBR_DENY, 3);
        sbrule(&r, bg->keys[i], 0, SBR_DENY, 3);
    }
    p.net = bg->net;
    p.xpc = bg->xpc && !bg->net;  // one outside would have the whole network
    for (iz i = 0; i < bg->sockets.len; i++) {
        p.sockets = push(a, p.sockets, bg->sockets[i]);
    }
    for (iz i = 0; p.net && i < bg->netsockets.len; i++) {
        p.sockets = push(a, p.sockets, bg->netsockets[i]);
    }
    for (iz i = 0; p.net&SBNET_LOCALHOST && i < bg->namesockets.len; i++) {
        p.sockets = push(a, p.sockets, bg->namesockets[i]);
    }
    for (iz i = 0; i < p.sockets.len; i++) {
        SbGuardPath *s = &p.sockets[i];
        if (s->kind==GUARDP_DIR || s->kind==GUARDP_FILE) {
            sbrule(&w, s->path, s->kind==GUARDP_DIR, SBR_DENY, 3, 0, 1);
        }
    }
    p.writes  = sbsorted(&w, *a);
    p.reads   = sbsorted(&r, *a);
    p.gitkeep = bypass ? Slice<SbGuardPath>{} : bg->gitkeep;

    // Pins: each writable folder above a protected path, which a rename
    // would carry it out of its rule; and each folder opened for writes,
    // with those above it, as a link in its place would open where it
    // leads from the next run on
    Slice<Str> prot = {};
    auto       pin  = [&](Str at) {
        if (!sandboxallows(&p, at, 1)) {
            return;
        }
        for (iz j = 0; j < p.pins.len; j++) {
            if (win ? equalfold(p.pins[j], at) : p.pins[j]==at) {
                return;
            }
        }
        p.pins = push(a, p.pins, at);
    };
    auto opened = [&](Str at) {
        if (!bypass && at.len>pathroot(at, win)) {
            pin(at);
            prot = push(a, prot, at);
        }
    };
    opened(bg->scratchreal);
    for (iz i = 0; i < bg->caches.len; i++) {
        opened(bg->caches[i].path);
    }
    for (iz i = 0; i < bg->g.roots.len; i++) {
        GuardRoot *r = &bg->g.roots[i];
        opened(r->read || r->goes ? Str{} : r->real);
    }
    for (iz i = 0; i < p.writes.len; i++) {
        if (p.writes[i].act==SBR_DENY && p.writes[i].tier>=1) {
            prot = push(a, prot, p.writes[i].path);
        }
    }
    for (iz i = 0; i < p.reads.len; i++) {
        if (p.reads[i].act == SBR_DENY && p.reads[i].tier>=1) {
            prot = push(a, prot, p.reads[i].path);
        }
    }
    Slice<Str> seen = {};  // folders above those so far, each with all above it
    for (iz i = 0; i < prot.len; i++) {
        Str at   = prot[i];
        iz  root = pathroot(at, win);  // which never moves
        for (;;) {
            iz n = at.len;
            for (; n>root && at[n-1]!='/'; n--) {}
            if (n <= root) {
                break;
            }
            at = takehead(at, n-1);
            iz k = seen.len;
            for (; k && !(win ? equalfold(seen[k-1], at) : seen[k-1]==at); k--) {}
            if (k) {
                break;
            }
            seen = push(a, seen, at);
            pin(at);
        }
    }

    // After the pins, which want every protected path
    p.writes = sbprune(p.writes, p.win, a);
    p.reads  = sbprune(p.reads,  p.win, a);

    if (bg->scratchreal.len) {
        p.tmpdir = bg->scratchreal;
        p.mkdirs = push(a, p.mkdirs, bg->scratchreal);
    }
    if (bg->cachedir.len) {
        p.cachedir = bg->cachedir;
        p.mkdirs   = push(a, p.mkdirs, bg->cachedir);
    }
    p.detail  = bg->sbdetail;
    p.state   = state;
    p.cwd     = bg->g.cwd;
    p.runtime = bg->runtime;
    return p;
}


// Tools' caches
//
// A cache a sandboxed program writes, the user's own runs later trust:
// none of uv, ccache, Go, Cargo or npm checks a cached entry against
// its source again, so a shared cache is a way out of the sandbox. Its
// programs write none of the user's caches; each tool's variable leads
// instead into the repository's own folder (cachedir), which only runs
// in that repository write, which write the repository itself anyway.
// The host sets them from the plan, where the run's value, or the
// tool's default, is not writable: one the user made so ([sandbox]
// writable) stays shared, by the user's choice. A few are pinned where
// they are, read in place (Hugging Face's home with its token, browsers
// installed for tests), so that XDG_CACHE_HOME's move does not hide
// them; and two read the user's own cache as a fallback they never
// write (NuGet's fallback folders, Maven's tail).

enum : i32 {
    SBC_LINUX = 1,
    SBC_MAC   = 2,
    SBC_WIN   = 4,
    SBC_POSIX = SBC_LINUX | SBC_MAC,
    SBC_ALL   = SBC_LINUX | SBC_MAC | SBC_WIN,
};

enum : i32 {
    SBC_MOVE,  // into the folder, unless writable where it is
    SBC_PIN,   // where it is
    SBC_HAVE,  // where it is if it exists or is writable, else moved
};

struct SbCacheVar {
    Str name;
    Str sub;   // in cachedir
    i32 how;   // SBC_MOVE, _PIN, _HAVE
    i32 on;    // SBC_LINUX, _MAC, _WIN
};

// In this order: XDG_CACHE_HOME first, as others follow it, and
// HF_HOME before the caches inside it
static SbCacheVar const sbcachevars[] = {
    {"XDG_CACHE_HOME",           "xdg",                  SBC_MOVE, SBC_ALL},
    {"UV_CACHE_DIR",             "uv",                   SBC_MOVE, SBC_ALL},
    {"PIP_CACHE_DIR",            "pip",                  SBC_MOVE, SBC_ALL},
    {"PRE_COMMIT_HOME",          "pre-commit",           SBC_MOVE, SBC_ALL},
    {"HF_HOME",                  "",                     SBC_PIN,  SBC_ALL},
    {"HF_HUB_CACHE",             "huggingface/hub",      SBC_MOVE, SBC_ALL},
    {"HF_XET_CACHE",             "huggingface/xet",      SBC_MOVE, SBC_ALL},
    {"HF_ASSETS_CACHE",          "huggingface/assets",   SBC_MOVE, SBC_ALL},
    {"HF_DATASETS_CACHE",        "huggingface/datasets", SBC_MOVE, SBC_ALL},
    {"HF_MODULES_CACHE",         "huggingface/modules",  SBC_MOVE, SBC_ALL},
    {"CCACHE_DIR",               "ccache",               SBC_MOVE, SBC_ALL},
    {"CLANG_MODULE_CACHE_PATH",  "clang/ModuleCache",    SBC_MOVE, SBC_ALL},
    // SwiftPM's for a package's manifest, which in xcodebuild leaves out
    // clang's
    {"SWIFTPM_MODULECACHE_OVERRIDE", "clang/ModuleCache", SBC_MOVE, SBC_MAC},
    {"GOCACHE",                  "go/build",             SBC_MOVE, SBC_ALL},
    {"GOMODCACHE",               "go/mod",               SBC_MOVE, SBC_ALL},
    {"CARGO_HOME",               "cargo",                SBC_MOVE, SBC_ALL},
    {"npm_config_cache",         "npm",                  SBC_MOVE, SBC_ALL},
    // Not YARN_CACHE_FOLDER: Yarn 2+ takes it over a project's own
    // .yarn/cache, and Yarn 1 follows XDG_CACHE_HOME, else falls back to
    // a temporary folder when its own is not writable
    {"YARN_GLOBAL_FOLDER",       "yarn/global",          SBC_MOVE, SBC_ALL},
    {"BUN_INSTALL_CACHE_DIR",    "bun",                  SBC_MOVE, SBC_ALL},
    {"DENO_DIR",                 "deno",                 SBC_MOVE, SBC_ALL},
    {"GRADLE_USER_HOME",         "gradle",               SBC_MOVE, SBC_ALL},
    {"NUGET_PACKAGES",           "nuget/packages",       SBC_MOVE, SBC_ALL},
    {"NUGET_HTTP_CACHE_PATH",    "nuget/http",           SBC_MOVE, SBC_ALL},
    {"NUGET_PLUGINS_CACHE_PATH", "nuget/plugins",        SBC_MOVE, SBC_ALL},
    {"HOMEBREW_CACHE",           "homebrew",             SBC_MOVE, SBC_POSIX},
    {"PLAYWRIGHT_BROWSERS_PATH", "ms-playwright",        SBC_HAVE, SBC_ALL},
    {"CYPRESS_CACHE_FOLDER",     "cypress",              SBC_HAVE, SBC_ALL},
};

// The run's environment as a tool sees it, for its defaults.
struct SbCacheSys {
    Arena *a;
    i32    on;      // SBC_LINUX, _MAC or _WIN
    Str    darwin;  // macOS: DARWIN_USER_CACHE_DIR
    Str    account; // macOS: the account's home, Xcode's whatever HOME says
    b32  (*exists)(void *ctx, Str path);
    void  *ctx;
};

static Str sbcget(SbCacheSys *c, Slice<Str> env, Str name)
{
    return envget(env, name, c->on==SBC_WIN);
}

static Str sbcat(SbCacheSys *c, Str dir, Str rest)
{
    return dir.len ? join(c->a, dir, rest) : Str{};
}

// Where a tool keeps what name names, by env as the tool works it out,
// or empty where unknown, or a value that is no absolute path (such as
// PLAYWRIGHT_BROWSERS_PATH=0), which the host leaves alone.
static Str sbcwhere(SbCacheSys *c, Slice<Str> env, Str name)
{
    Str v = sbcget(c, env, name);
    if (v.len) {
        return pathroot(v, c->on==SBC_WIN) ? v : Str{};
    }
    b32 mac    = c->on == SBC_MAC;
    b32 win    = c->on == SBC_WIN;
    Str home   = sbcget(c, env, win ? Str("USERPROFILE") : Str("HOME"));
    Str xdgset = sbcget(c, env, "XDG_CACHE_HOME");
    Str xdg    = xdgset.len ? xdgset : sbcat(c, home, ".cache");
    Str local  = win ? sbcget(c, env, "LOCALAPPDATA") : Str{};
    Str lib    = mac ? sbcat(c, home, "Library/Caches") : Str{};
    Str user   = win ? local : mac ? lib : xdg;  // the system's: Go's UserCacheDir
    Str datas  = sbcget(c, env, "XDG_DATA_HOME");
    Str data   = datas.len ? datas : sbcat(c, home, ".local/share");
    auto at = [&](Str dir, Str rest) { return sbcat(c, dir, rest); };

    if (name == "XDG_CACHE_HOME") {
        return xdg;
    } else if (name == "UV_CACHE_DIR") {
        return win ? at(local, "uv/cache") : at(xdg, "uv");
    } else if (name == "PIP_CACHE_DIR") {
        // pip on macOS follows XDG_CACHE_HOME only when it is set
        return win ? at(local, "pip/Cache") : mac && !xdgset.len ? at(lib, "pip") : at(xdg, "pip");
    } else if (name == "PRE_COMMIT_HOME") {
        return at(xdg, "pre-commit");
    } else if (name == "HF_HOME") {
        return at(xdg, "huggingface");
    } else if (name == "HF_HUB_CACHE") {
        return at(sbcwhere(c, env, "HF_HOME"), "hub");
    } else if (name == "HF_XET_CACHE") {
        return at(sbcwhere(c, env, "HF_HOME"), "xet");
    } else if (name == "HF_ASSETS_CACHE") {
        return at(sbcwhere(c, env, "HF_HOME"), "assets");
    } else if (name == "HF_DATASETS_CACHE") {
        return at(sbcwhere(c, env, "HF_HOME"), "datasets");
    } else if (name == "HF_MODULES_CACHE") {
        return at(sbcwhere(c, env, "HF_HOME"), "modules");
    } else if (name == "CCACHE_DIR") {
        Str legacy = at(home, ".ccache");
        if (legacy.len && c->exists(c->ctx, legacy)) {
            return legacy;
        }
        return win ? at(local, "ccache") : mac && !xdgset.len ? at(lib, "ccache") : at(xdg, "ccache");
    } else if (name=="CLANG_MODULE_CACHE_PATH" || name=="SWIFTPM_MODULECACHE_OVERRIDE") {
        return at(mac ? c->darwin : user, "clang/ModuleCache");
    } else if (name == "GOCACHE") {
        return at(user, "go-build");
    } else if (name == "GOMODCACHE") {
        Str gopath = cut(sbcget(c, env, "GOPATH"), win ? ';' : ':').head;
        return at(gopath.len ? gopath : at(home, "go"), "pkg/mod");
    } else if (name == "CARGO_HOME") {
        return at(home, ".cargo");
    } else if (name == "npm_config_cache") {
        return win ? at(local, "npm-cache") : at(home, ".npm");
    } else if (name == "YARN_GLOBAL_FOLDER") {
        return at(home, ".yarn/berry");
    } else if (name == "BUN_INSTALL_CACHE_DIR") {
        Str bun = sbcget(c, env, "BUN_INSTALL");
        return at(bun.len ? bun : at(home, ".bun"), "install/cache");
    } else if (name == "DENO_DIR") {
        return at(user, "deno");
    } else if (name == "GRADLE_USER_HOME") {
        return at(home, ".gradle");
    } else if (name == "NUGET_PACKAGES") {
        return at(home, ".nuget/packages");
    } else if (name == "NUGET_HTTP_CACHE_PATH") {
        return win ? at(local, "NuGet/v3-cache") : at(data, "NuGet/v3-cache");
    } else if (name == "NUGET_PLUGINS_CACHE_PATH") {
        return win ? at(local, "NuGet/plugins-cache") : at(data, "NuGet/plugins-cache");
    } else if (name == "HOMEBREW_CACHE") {
        return mac ? at(lib, "Homebrew") : at(xdg, "Homebrew");
    } else if (name == "PLAYWRIGHT_BROWSERS_PATH") {
        return at(user, "ms-playwright");
    } else if (name == "CYPRESS_CACHE_FOLDER") {
        return win ? at(local, "Cypress/Cache") : mac ? at(lib, "Cypress") : at(xdg, "Cypress");
    }
    return {};
}

// Whether two paths are one, by their spelling: on Windows either slash,
// any case.
static b32 sbcsame(Str x, Str y, b32 win)
{
    if (!win) {
        return x == y;
    } else if (x.len != y.len) {
        return 0;
    }
    for (iz i = 0; i < x.len; i++) {
        u8 p = x[i]=='\\' ? '/' : x[i];
        u8 q = y[i]=='\\' ? '/' : y[i];
        p = p>='A' && p<='Z' ? (u8)(p + 32) : p;
        q = q>='A' && q<='Z' ? (u8)(q + 32) : q;
        if (p != q) {
            return 0;
        }
    }
    return 1;
}

// A path of the folder's, in the system's spelling (backslashes on
// Windows).
static Str sbcpath(SbCacheSys *c, Str dir, Str sub)
{
    Str r = sub.len ? join(c->a, dir, sub) : clone(c->a, dir);
    if (c->on == SBC_WIN) {
        for (iz i = 0; i < r.len; i++) {
            r.data[i] = r[i]=='/' ? '\\' : r[i];
        }
    }
    return r;
}

static b32 sbcspace(Str s)
{
    for (iz i = 0; i < s.len; i++) {
        if (s[i]==' ' || s[i]=='\t' || s[i]=='"' || s[i]=='\'') {
            return 1;
        }
    }
    return 0;
}

static b32 sbcfind(Str hay, Str needle)
{
    for (iz i = 0; i+needle.len <= hay.len; i++) {
        if (takehead(cuthead(hay, i), needle.len) == needle) {
            return 1;
        }
    }
    return 0;
}

// Xcode (macOS). xcodebuild reads two files that the environment names:
// user defaults for this run alone, over the user's own, and build
// settings over the project's. They move its caches into the
// repository's folder: DerivedData, SwiftPM's repositories, the
// compiler's cache and the SDKs' stat caches, each unless writable where
// it is; and turn off the sandboxes that it runs parts of a build in (a
// package's manifest and plugins, script phases, Swift's macros), as
// none can start in this one. The files go by their contents, as two
// runs in a repository may differ (Bypass). One the user set stays: the
// build settings inside ours. Two more places no setting moves
// (sbxcwrites).
static void sbxmlkey(Buf *b, Str key, Str path)
{
    print(b, "<key>");
    print(b, key);
    print(b, "</key>");
    if (!path.len) {
        print(b, "<true/>\n");
        return;
    }
    print(b, "<string>");
    for (iz i = 0; i < path.len; i++) {
        switch (path[i]) {
        case '&': print(b, "&amp;"); break;
        case '<': print(b, "&lt;");  break;
        case '>': print(b, "&gt;");  break;
        default : putbyte(b, path[i]);
        }
    }
    print(b, "</string>\n");
}

// Whether an .xcconfig can hold a path as it is: no variable, quote,
// comment or end of line.
static b32 sbxcplain(Str path)
{
    for (iz i = 0; i < path.len; i++) {
        u8 c = path[i];
        if (c<0x20 || c=='$' || c=='"' || c=='\\' || c==';' ||
                (c=='/' && i+1<path.len && path[i+1]=='/')) {
            return 0;
        }
    }
    return 1;
}

template<typename W>
static Slice<Str> sbxcode(SbCacheSys *c, SandboxPlan *p, Slice<Str> env, W writable)
{
    Arena *a    = c->a;
    Str    dir  = join(a, p->cachedir, "xcode");
    Str    home = c->account;
    Str    xc   = sbcat(c, home, "Library/Developer/Xcode/DerivedData");
    Str    spm  = sbcat(c, home, "Library/Caches/org.swift.swiftpm");
    Str    tool = sbcat(c, c->darwin, "com.apple.DeveloperTools");
    auto   moves = [&](Str path) { return !path.len || !writable(path); };
    auto   put   = [&](Str name, Str ext, Buf *b) {
        Str data = finish(b);
        Buf n(a, dir.len + 64);
        print(&n, dir);
        putbyte(&n, '/');
        printhex(&n, hash(data), 16);
        print(&n, ext);
        Str path = finish(&n);
        p->files = push(a, p->files, SandboxFile{path, data});
        env = envset(a, env, name, path, 0);
    };

    if (!sbcget(c, env, "XCODE_USER_DEFAULTS_FILE").len) {
        Buf b(a, 12*dir.len + 1024);  // "&amp;" for each byte at most, twice
        print(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>\n");
        if (moves(xc)) {
            sbxmlkey(&b, "IDECustomDerivedDataLocation", join(a, dir, "DerivedData"));
        }
        if (moves(spm)) {
            sbxmlkey(&b, "IDEPackageCacheDirPath", join(a, dir, "swiftpm"));
        }
        sbxmlkey(&b, "IDEPackageSupportDisableManifestSandbox", {});
        sbxmlkey(&b, "IDEPackageSupportDisablePluginExecutionSandbox", {});
        print(&b, "</dict></plist>\n");
        put("XCODE_USER_DEFAULTS_FILE", ".plist", &b);
    }

    Str mine = sbcget(c, env, "XCODE_XCCONFIG_FILE");
    if ((!mine.len || pathroot(mine, 0)) && sbxcplain(mine) && sbxcplain(dir)) {
        Buf b(a, mine.len + 4*dir.len + 1024);
        if (mine.len) {
            print(&b, "#include \"");
            print(&b, mine);
            print(&b, "\"\n");
        }
        auto set = [&](Str name, Str sub) {
            print(&b, name);
            print(&b, " = ");
            print(&b, dir);
            print(&b, sub);
            print(&b, "\n");
        };
        if (moves(tool)) {
            set("SDK_STAT_CACHE_DIR", {});
        }
        if (moves(xc)) {
            set("COMPILATION_CACHE_CAS_PATH", "/CompilationCache.noindex");
        }
        print(&b, "ENABLE_USER_SCRIPT_SANDBOXING = NO\n"
                  "SWIFTC_DISABLE_SANDBOX = YES\n");
        put("XCODE_XCCONFIG_FILE", ".xcconfig", &b);
    }
    return env;
}

// The run's environment env with the tools' cache variables set for
// plan p (sandboxcacheenv's comment above), each a change only where a
// tool would otherwise use a cache the run may not write, or one that
// XDG_CACHE_HOME's move would hide. writable(path) says whether the
// plan lets programs write path, resolved as the host resolves it.
template<typename W>
static Slice<Str> sandboxcacheenv(SbCacheSys *c, SandboxPlan *p, Slice<Str> env, W writable)
{
    Str dir = p->cachedir;
    if (!dir.len) {
        return env;
    }
    b32        win   = c->on == SBC_WIN;
    Slice<Str> run   = env;  // as changed so far
    auto       moved = [&](Str name, Str sub) {
        Str now = sbcget(c, run, name);
        return now.len && sbcsame(now, sbcpath(c, dir, sub), win);
    };

    for (iz i = 0; i < countof(sbcachevars); i++) {
        SbCacheVar const *v = &sbcachevars[i];
        if (!(v->on & c->on)) {
            continue;
        }
        Str set  = sbcget(c, env, v->name);
        Str orig = sbcwhere(c, env, v->name);
        if (set.len && !orig.len) {
            continue;  // not a path: the tool's own meaning
        }
        Str  now = sbcwhere(c, run, v->name);  // where it goes as things are
        Str  to  = orig.len ? sbcpath(c, orig, {}) : orig;
        b32  ok  = orig.len && writable(orig);
        if (v->how==SBC_MOVE && !ok) {
            to = sbcpath(c, dir, v->sub);
        } else if (v->how==SBC_HAVE && !ok && !(orig.len && c->exists(c->ctx, orig))) {
            to = sbcpath(c, dir, v->sub);
        }
        if (to.len && !(now.len && sbcsame(now, to, win))) {
            run = envset(c->a, run, v->name, to, win);
        }
    }

    // ccache: its configuration, which CCACHE_DIR moves along with the
    // cache, and its temporary files, by default in XDG_RUNTIME_DIR
    if (moved("CCACHE_DIR", "ccache")) {
        // As ccache finds it: in its cache folder when CCACHE_DIR names
        // one, on Windows, or the legacy ~/.ccache; else in XDG's
        Str  cdir   = sbcwhere(c, env, "CCACHE_DIR");
        Str  home   = sbcget(c, env, win ? Str("USERPROFILE") : Str("HOME"));
        Str  legacy = sbcat(c, home, ".ccache");
        Str  conf   = {};
        if (sbcget(c, env, "CCACHE_DIR").len || win || (legacy.len && cdir==legacy)) {
            conf = join(c->a, cdir, "ccache.conf");
        } else {
            Str cfgs = sbcget(c, env, "XDG_CONFIG_HOME");
            conf = cfgs.len ? join(c->a, cfgs, "ccache/ccache.conf") :
                   c->on==SBC_MAC ? sbcat(c, home, "Library/Preferences/ccache/ccache.conf") :
                   sbcat(c, home, ".config/ccache/ccache.conf");
        }
        if (!sbcget(c, env, "CCACHE_CONFIGPATH").len && conf.len && c->exists(c->ctx, conf)) {
            run = envset(c->a, run, "CCACHE_CONFIGPATH", sbcpath(c, conf, {}), win);
        }
        if (!sbcget(c, env, "CCACHE_TEMPDIR").len) {
            run = envset(c->a, run, "CCACHE_TEMPDIR", sbcpath(c, dir, "ccache/tmp"), win);
        }
    }

    // NuGet: the user's packages as a fallback folder, which it reads in
    // place and never writes, and its scratch, where it keeps the locks
    // on the packages: one for all the repository's runs, whose TMP each
    // differs
    if (moved("NUGET_PACKAGES", "nuget/packages")) {
        Str pkgs = sbcwhere(c, env, "NUGET_PACKAGES");
        if (!sbcget(c, env, "NUGET_FALLBACK_PACKAGES").len && pkgs.len &&
                c->exists(c->ctx, pkgs)) {
            run = envset(c->a, run, "NUGET_FALLBACK_PACKAGES", sbcpath(c, pkgs, {}), win);
        }
        if (!sbcget(c, env, "NUGET_SCRATCH").len) {
            run = envset(c->a, run, "NUGET_SCRATCH", sbcpath(c, dir, "nuget/scratch"), win);
        }
    }

    // Maven: its local repository moved, and the user's read as its tail
    // (3.9 and later), unless the user names one, as system properties
    // in MAVEN_OPTS, which every version passes to Java. mvn splits it
    // into words, and mvn.cmd gives it to cmd.exe as it is: on Windows
    // quoted, elsewhere none with a space
    Str args = sbcget(c, env, "MAVEN_ARGS");
    Str opts = sbcget(c, env, "MAVEN_OPTS");
    Str m2   = sbcat(c, sbcget(c, env, win ? Str("USERPROFILE") : Str("HOME")), ".m2/repository");
    Str mine = sbcpath(c, dir, "maven");
    auto prop = [&](Buf *b, Str name, Str path) {
        b32 q = win;  // mvn.cmd's cmd.exe parses &, |, ^, ( and spaces
        print(b, b->len ? Str(" ") : Str{});
        print(b, q ? Str("\"-D") : Str("-D"));
        print(b, name);
        putbyte(b, '=');
        print(b, path);
        print(b, q ? Str("\"") : Str{});
    };
    if (m2.len && !sbcfind(args, "maven.repo.local") && !sbcfind(opts, "maven.repo.local") &&
            !writable(m2) && (win || !sbcspace(mine))) {
        Buf b(c->a, opts.len + mine.len + m2.len + 64);
        print(&b, opts);
        prop(&b, "maven.repo.local", mine);
        if (c->exists(c->ctx, m2) && (win || !sbcspace(m2))) {
            prop(&b, "maven.repo.local.tail", sbcpath(c, m2, {}));
        }
        run = envset(c->a, run, "MAVEN_OPTS", finish(&b), win);
    }
    return c->on==SBC_MAC ? sbxcode(c, p, run, writable) : run;
}


// A path as the plan matches it: real, or for a missing one, its
// nearest folder's real path and the rest, as a program would make it.
// Empty for one that is not absolute.
static Str sbresolve(Os *os, Arena *a, Str path, b32 win)
{
    if (!path.len || !pathroot(path, win)) {
        return {};
    }
    Str at   = normpath(a, path, path, win);
    Str rest = {};
    for (i32 n = 0; n < 256; n++) {
        Str real = os_realpath(os, a, at);
        if (real.len) {
            // In the plan's spelling (Windows' realpath gives backslashes)
            Str full = rest.len ? join(a, real, rest) : real;
            return normpath(a, full, full, win);
        }
        if (at.len <= pathroot(at, win)) {
            break;  // never above a root ("C:/", "//host/share/")
        }
        Str up = parentdir(at);
        if (win && up.len==2 && up[1]==':') {
            up = concat(a, up, "/");  // "C:" alone is that drive's cwd
        } else if (win && pathroot(at, win) > up.len) {
            up = takehead(at, pathroot(at, win));  // a share's root
        }
        if (!up.len || up==at) {
            break;
        }
        rest = rest.len ? join(a, basename(at), rest) : basename(at);
        at   = up;
    }
    return {};
}

struct SbExists {
    Os    *os;
    Arena *a;
    b32    win;
};

static b32 sbexists(void *ctx, Str path)
{
    SbExists *x = (SbExists *)ctx;
    if (!path.len || !pathroot(path, x->win)) {
        return 0;
    }
    Str at = normpath(x->a, path, path, x->win);  // either slash
    return os_stat(x->os, *x->a, at).type != STAT_MISSING;
}

// A host's run environment env with the tools' cache variables set for
// plan p (sandboxcacheenv), on system on (SBC_LINUX, _MAC or _WIN).
static Slice<Str> sbcachesfor(Os *os, Arena *a, SandboxPlan *p, Slice<Str> env,
                              i32 on, Str darwin, Str account)
{
    SbExists   x = {os, a, on==SBC_WIN};
    SbCacheSys c = {};
    c.a      = a;
    c.on     = on;
    c.darwin = darwin;
    c.exists = sbexists;
    c.account = account;
    c.ctx    = &x;
    b32 win  = on == SBC_WIN;
    return sandboxcacheenv(&c, p, env, [&](Str path) {
        Str real = sbresolve(os, a, path, win);
        return real.len && sandboxallows(p, real, 1);
    });
}

// Seatbelt (macOS): the plan as a profile for sandbox_init_with_parameters

// A path as Seatbelt matches it: canonical, a firmlinked folder by its
// plain name (/Users), never under /System/Volumes/Data.
static Str sbcanon(Arena *a, Str path, Slice<Str> firmlinks)
{
    Str data = "/System/Volumes/Data";
    if (!within(data, path, 0) || path==data) {
        return path;
    }
    Str rest = cuthead(path, data.len);  // "/NAME..."
    for (iz i = 0; i < firmlinks.len; i++) {
        if (within(firmlinks[i], rest, 0)) {
            return clone(a, rest);
        }
    }
    return path;
}

// Whether a path can go in a profile's string literal: no control
// characters, no NUL.
static b32 sbquotable(Str s)
{
    for (iz i = 0; i < s.len; i++) {
        if (s[i]<0x20 || s[i]==0x7f) {
            return 0;
        }
    }
    return 1;
}

static void sbstr(Buf *b, Str s)
{
    putbyte(b, '"');
    for (iz i = 0; i < s.len; i++) {
        if (s[i]=='"' || s[i]=='\\') {
            putbyte(b, '\\');
        }
        putbyte(b, s[i]);
    }
    putbyte(b, '"');
}

// The characters of a UTF-8 string, as Seatbelt's regexes count them.
static iz sbchars(Str s)
{
    iz n = 0;
    for (iz i = 0; i < s.len; i++) {
        n += (s[i] & 0xc0) != 0x80;
    }
    return n;
}

// A filter for path p, either (literal P) or (subpath P).
static b32 sbfilter(Buf *b, SandboxRule *r, Slice<Str> firmlinks)
{
    Str path = sbcanon(b->a, r->path, firmlinks);
    if (!sbquotable(path)) {
        return 0;
    }
    print(b, r->tree ? Str(" (subpath ") : Str(" (literal "));
    sbstr(b, path);
    putbyte(b, ')');
    return 1;
}

// Denies of names in one folder, in any ASCII case, as they may not be
// there yet (SandboxRule fold): a regex for them that holds nothing of
// the folder's path but how deep it is.
struct SbFold {
    Str dir;
    Str regex;
};

// Those in rs from *at on, up to the first rule of another kind, or of a
// name that no regex should hold (git's need no escape but a dot's).
static Slice<SbFold> sbfolds(Arena *a, Slice<SandboxRule> rs, iz *at, Slice<Str> firmlinks)
{
    Slice<SbFold> r = {};
    for (;;) {
        SbFold f = {};
        Buf    b(a, 256);
        for (; *at < rs.len; ++*at) {
            SandboxRule *rule = &rs[*at];
            Str path = sbcanon(a, rule->path, firmlinks);
            iz  n    = path.len;
            for (; n>1 && path[n-1]!='/'; n--) {}
            Str dir  = n>1 ? takehead(path, n-1) : Str{};
            Str name = cuthead(path, n);
            b32 ok   = rule->fold && rule->act==SBR_DENY && dir.len && name.len &&
                       sbquotable(dir) && (!f.dir.len || dir==f.dir);
            for (iz i = 0; ok && i < name.len; i++) {
                u8 c = name[i];
                ok = (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                     c=='.' || c=='-' || c=='_';
            }
            if (!ok) {
                break;
            }
            putbyte(&b, f.dir.len ? '|' : '^');
            for (iz i = 0; !f.dir.len && i < dir.len; i++) {
                print(&b, dir[i]=='/' ? Str("/[^/]+") : Str{});
            }
            print(&b, f.dir.len ? Str{} : Str("/("));
            f.dir = dir;
            for (iz i = 0; i < name.len; i++) {
                u8 c = name[i];
                if ((c>='a' && c<='z') || (c>='A' && c<='Z')) {
                    putbyte(&b, '[');
                    putbyte(&b, (u8)(c & ~0x20));
                    putbyte(&b, (u8)(c | 0x20));
                    putbyte(&b, ']');
                } else if (c == '.') {
                    print(&b, "\\.");
                } else {
                    putbyte(&b, c);
                }
            }
            print(&b, rule->tree ? Str("(/|$)") : Str("$"));
        }
        if (!f.dir.len) {
            return r;
        }
        putbyte(&b, ')');
        f.regex = finish(&b);
        r = push(a, r, f);
    }
}

enum : iz {
    SB_MAXRULES = 1500,  // past this many filters, a profile is refused
};

static Str const sbwrites = "file-write* file-link";
static Str const sbreads  = "file-read-data file-clone";

// Rules in order, each its own statement, as Seatbelt takes the last
// that matches. But of the denies that fold, all with one regex are one,
// as a repository's submodules' are: Seatbelt takes its time over each
// regex, and by far more than its share as they add up. *n counts the
// filters. Zero if a path cannot be written so.
static b32 sbrules(Buf *b, Slice<SandboxRule> rs, Str ops, b32 skipbase,
                   Slice<Str> firmlinks, iz *n)
{
    for (iz i = 0; i < rs.len;) {
        if (skipbase && rs[i].tier==0) {
            i++;
            continue;
        }
        Slice<SbFold> folds = sbfolds(b->a, rs, &i, firmlinks);
        *n += folds.len;
        for (iz j = 0; j < folds.len; j++) {
            Str regex = folds[j].regex;
            if (!regex.len) {
                continue;  // with an earlier one
            }
            print(b, "(deny ");
            print(b, ops);
            print(b, " (require-all (regex #\"");
            print(b, regex);
            print(b, "\") (require-any");
            for (iz k = j; k < folds.len; k++) {
                if (folds[k].regex == regex) {
                    folds[k].regex = {};
                    print(b, " (subpath ");
                    sbstr(b, folds[k].dir);
                    putbyte(b, ')');
                }
            }
            print(b, ")))\n");
        }
        if (!folds.len) {
            print(b, rs[i].act==SBR_ALLOW ? Str("(allow ") : Str("(deny "));
            print(b, ops);
            if (!sbfilter(b, &rs[i], firmlinks)) {
                return 0;
            }
            print(b, ")\n");
            ++*n;
            i++;
        }
    }
    return 1;
}

// This computer's servers that go beyond it for whoever asks, by their
// ports, which a run left localhost alone does not reach: ssh, mail,
// names, printing.
static i32 const sbbeyond[] = {22, 25, 53, 631};

// A hidden port, or 0 if this isn't one.
static i32 sbport(SbGuardPath *s)
{
    Int port = s->kind==GUARDP_TCP ? parseint(s->path) : Int{};
    return port.ok && port.val>0 && port.val<65536 ? (i32)port.val : 0;
}

// Those, and the plan's own hidden ports.
static Slice<i32> sbportshut(Arena *a, SandboxPlan *p)
{
    Slice<i32> r = {};
    for (iz i = 0; i < countof(sbbeyond); i++) {
        r = push(a, r, sbbeyond[i]);
    }
    for (iz i = 0; i < p->sockets.len; i++) {
        if (i32 port = sbport(&p->sockets[i])) {
            r = push(a, r, port);
        }
    }
    return r;
}

// A limited network's rules (macOS). Seatbelt names no address but
// "localhost", any of this computer's, those on its LAN too, and "*".
// (It takes fe80::1 for localhost on every interface, where that may be
// another computer's: a gap.) Its own Unix sockets stay in each.
//
// With localhost, a socket's rule goes by the far address where it
// sends: one not bound yet has a local address that counts as localhost,
// so that allowing it all by that would open everything. A server on
// every address (0.0.0.0) answers the LAN too: no rule keeps that out
// that still lets it listen.
//
// With external, IPv6 goes as a whole: an IPv4 address as IPv6
// (::ffff:0.0.0.0) is one, not localhost, and leads here. And in "ip4"
// and "ip6", never "ip" beside them: a profile with (remote ip
// "localhost:*") and any ip6 rule lets 127.0.0.1 through.
static Str const sbnoip =
    "(deny network* (local ip) (remote ip))\n";
static Str const sbhereip =
    "(allow network-outbound (remote ip \"localhost:*\"))\n"
    "(allow network-bind (local ip \"localhost:*\"))\n"
    "(allow network-inbound (local ip \"localhost:*\"))\n";
static Str const sboutip =
    "(deny network* (remote ip4 \"localhost:*\") (remote ip6 \"*:*\"))\n";

// What starts programs outside the sandbox for one inside, with the
// user's files and network: launchd, the XPC services of any app or
// framework a program brings, under any name, so that none is let
// through by its own, not Metal's compiler; smd and its kin, an app's
// agents; pkd, its extensions; and Xcode's simulators. [sandbox]
// services = xpc lets them, but where the network is limited.
static Str const sbstarters =
    "(deny mach-lookup\n"
    "  (xpc-service-name-regex #\".\")\n"
    "  (global-name \"com.apple.xpc.smd\")\n"
    "  (global-name \"com.apple.xpc.loginitemregisterd\")\n"
    "  (global-name \"com.apple.pluginkit.pkd\")\n"
    "  (global-name-regex #\"^com\\.apple\\.CoreSimulator\\.\"))\n";

// What would use the network for a run, as it is outside its sandbox:
// services for URL sessions, proxy scripts and directories
// (opendirectoryd asks any server it is given, by its address; users and
// groups are another name of its); WebKit's network process is an XPC
// service (sbstarters); and the
// kernel's own SMB client, which connects where its device is told. And
// but for external, those for names (mDNSResponder's socket and dnssd),
// and for certificates, which fetch the URLs in one, and which https
// needs: both go beyond this computer, unless a program gives
// mDNSResponder a server here to ask by https. Not every service there is.
static Str const sbfetchers =
    "(deny mach-lookup\n"
    "  (global-name \"com.apple.nsurlsessiond\")\n"
    "  (global-name \"com.apple.nsurlsessiond-launchondemand\")\n"
    "  (global-name \"com.apple.cfnetwork.cfnetworkagent\")\n"
    "  (global-name \"com.apple.networkserviceproxy\")\n"
    "  (global-name \"com.apple.system.opendirectoryd.api\"))\n"
    "(deny file-read-data file-write-data file-ioctl (regex #\"^/dev/nsmb\"))\n";
static Str const sbnames =
    "(deny network-outbound (remote unix-socket\n"
    "  (path-literal \"/private/var/run/mDNSResponder\")))\n"
    "(deny mach-lookup\n"
    "  (global-name \"com.apple.dnssd.service\")\n"
    "  (global-name \"com.apple.trustd\")\n"
    "  (global-name \"com.apple.trustd.agent\")\n"
    "  (global-name \"com.apple.ocspd\"))\n";

static void sbnetrules(Buf *b, i32 net)
{
    if (!net) {
        return;
    } else if (net == SBNET_EXTERNAL) {
        print(b, sboutip);
    } else {
        print(b, sbnoip);
    }
    if (net == SBNET_LOCALHOST) {
        print(b, sbhereip);
        print(b, "(deny network-outbound");
        for (iz i = 0; i < countof(sbbeyond); i++) {
            print(b, " (remote ip \"localhost:");
            print(b, (i64)sbbeyond[i]);
            print(b, "\")");
        }
        print(b, ")\n");
    }
    print(b, sbfetchers);
    if (net & SBNET_LOCALHOST) {
        print(b, sbnames);
    }
}

// What xcodebuild cannot do without, in fixed places among the user's
// caches: the compiler's diagnostics for a package's manifest, which it
// writes anew before it reads them; and an empty file whose time says
// when a build began. Neither is anything that a later build runs. Plain
// files alone, by name, so that none is a link to another file, and the
// folders that lead there, but not a removal.
static b32 sbxcwrites(Buf *b, SandboxPlan *p)
{
    static Str const ops = "file-write-create file-write-data file-write-times\n"
                           "  (require-all (vnode-type REGULAR-FILE) ";
    if (!sbquotable(p->xcdia) || !sbquotable(p->xcstamp)) {
        return 0;
    }
    if (p->xcdia.len) {
        print(b, "(allow ");
        print(b, ops);
        print(b, "(subpath ");
        sbstr(b, p->xcdia);
        print(b, ") (regex #\"^");
        for (iz k = sbchars(p->xcdia); k > 0; k--) {
            putbyte(b, '.');
        }
        print(b, "/[^/]+\\.dia$\")))\n");
    }
    if (p->xcstamp.len) {
        print(b, "(allow ");
        print(b, ops);
        print(b, "(literal ");
        sbstr(b, p->xcstamp);
        print(b, ")))\n");
    }
    Str dirs[] = {p->xcdia, parentdir(p->xcdia), parentdir(parentdir(p->xcdia)),
                  parentdir(p->xcstamp), parentdir(parentdir(p->xcstamp))};
    for (iz i = 0; i < countof(dirs); i++) {
        if (dirs[i].len > 1) {
            print(b, "(allow file-write-create (require-all (vnode-type DIRECTORY) (literal ");
            sbstr(b, dirs[i]);
            print(b, ")))\n");
        }
    }
    return 1;
}

// The profile, or null with why in *err.
static Str sandboxsbpl(Arena *a, SandboxPlan *p, Slice<Str> firmlinks, Str *err)
{
    b32 bypass = p->mode == GUARD_BYPASS;
    iz  n      = p->pins.len + p->sockets.len;
    Buf b(a, 4096);
    print(&b, "(version 1)\n(allow default)\n");
    b32 ok = sbrules(&b, p->writes, sbwrites, bypass, firmlinks, &n) && sbxcwrites(&b, p);
    for (iz i = 0; ok && i < p->pins.len; i++) {
        // A folder alone: what the user opened may be a file, which
        // programs replace as they save it
        SandboxRule r = {p->pins[i], 0, SBR_DENY, 0, 0, 0};
        print(&b, "(deny file-write-unlink (require-all (vnode-type DIRECTORY)");
        ok = sbfilter(&b, &r, firmlinks);
        print(&b, "))\n");
    }
    ok = ok && sbrules(&b, p->reads, sbreads, 1, firmlinks, &n);
    if (!ok) {
        *err = "a path holds a control character";
        return {};
    } else if (n > SB_MAXRULES) {
        *err = "too many paths for the sandbox's profile";
        return {};
    }

    // Before the hidden services, which localhost's rules would open
    sbnetrules(&b, p->net);

    // A hidden port is nobody's here to have, whatever the network, who
    // would get what is meant for its own server. (One that connects from
    // it while it is free isn't stopped: the server has it for itself
    // alone, or not at all.)
    for (iz i = 0; i < p->sockets.len; i++) {
        if (i32 port = sbport(&p->sockets[i])) {
            print(&b, "(deny network-bind (local ip \"*:");
            print(&b, (i64)port);
            print(&b, "\"))\n");
        }
    }

    // Hidden services: a socket by its path, as connect resolves it, a
    // name pattern in a folder, a port on localhost
    b32 any = 0;
    for (iz i = 0; i < p->sockets.len; i++) {
        SbGuardPath *s = &p->sockets[i];
        if (s->kind == GUARDP_TCP) {
            // One denied localhost has no port of it to hide (sboutip)
            i32 port = sbport(s);
            if (port && !(p->net & SBNET_EXTERNAL)) {
                if (!any) {
                    print(&b, "(deny network-outbound");
                    any = 1;
                }
                // As IPv6, ::ffff:0.0.0.0 leads here and isn't localhost, so
                // the port is closed everywhere by that. Not sshd's: that
                // would end ssh to other computers.
                b32 six = !p->net && port!=22;
                print(&b, "\n  (remote ");
                print(&b, six ? Str("tcp4") : Str("tcp"));
                print(&b, " \"localhost:");
                print(&b, (i64)port);
                print(&b, "\")");
                if (six) {
                    print(&b, " (remote tcp6 \"*:");
                    print(&b, (i64)port);
                    print(&b, "\")");
                }
            }
            continue;
        } else if (s->kind!=GUARDP_DIR && s->kind!=GUARDP_FILE && s->kind!=GUARDP_PREFIX) {
            continue;
        }
        Str path = sbcanon(a, s->path, firmlinks);
        if (!sbquotable(path)) {
            *err = "a path holds a control character";
            return {};
        }
        if (!any) {
            print(&b, "(deny network-outbound");
            any = 1;
        }
        if (s->kind == GUARDP_PREFIX) {
            iz n = path.len;
            for (; n>1 && path[n-1]!='/'; n--) {}
            Str dir    = n>1 ? takehead(path, n-1) : Str("/");
            Str prefix = cuthead(path, n);
            print(&b, "\n  (remote unix-socket (require-all (subpath ");
            sbstr(&b, dir);
            print(&b, ") (regex #\"^");
            for (iz k = sbchars(dir); k > 0; k--) {
                putbyte(&b, '.');
            }
            putbyte(&b, '/');
            for (iz k = 0; k < prefix.len; k++) {
                u8 c = prefix[k];
                b32 plain = (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                            c=='-' || c=='_';
                if (c == '.') {
                    print(&b, "\\.");
                } else if (plain) {
                    putbyte(&b, c);
                } else {
                    *err = "a socket's name pattern holds an odd character";
                    return {};
                }
            }
            print(&b, "\")))");
        } else {
            print(&b, "\n  (remote unix-socket (");
            print(&b, s->kind==GUARDP_DIR ? Str("subpath ") : Str("path-literal "));
            sbstr(&b, path);
            print(&b, "))");
        }
    }
    if (any) {
        print(&b, ")\n");
    }
    // A link to the state's sockets can be made only where a pattern
    // names it (the /tmp link): never made, nor removed, by a program
    for (iz i = 0; i < p->sockets.len; i++) {
        SbGuardPath *s = &p->sockets[i];
        if (s->kind != GUARDP_PREFIX) {
            continue;
        }
        Str path = sbcanon(a, s->path, firmlinks);
        iz  n    = path.len;
        for (; n>1 && path[n-1]!='/'; n--) {}
        Str dir    = n>1 ? takehead(path, n-1) : Str("/");
        Str prefix = cuthead(path, n);
        print(&b, "(deny file-write* (require-all (subpath ");
        sbstr(&b, dir);
        print(&b, ") (regex #\"^");
        for (iz k = sbchars(dir); k > 0; k--) {
            putbyte(&b, '.');
        }
        putbyte(&b, '/');
        for (iz k = 0; k < prefix.len; k++) {
            if (prefix[k] == '.') {
                print(&b, "\\.");
            } else {
                putbyte(&b, prefix[k]);  // checked above
            }
        }
        print(&b, "\")))\n");
    }

    // Everything outside the files: other apps, launchd, mounts, other
    // processes, and in Build and Plan the preferences
    print(&b,
        "(deny appleevent-send)\n"
        "(deny mach-lookup (global-name \"com.apple.coreservices.appleevents\"))\n"
        "(deny lsopen)\n"
        "(deny job-creation)\n");
    if (!p->xpc) {
        print(&b, sbstarters);
    }
    print(&b,
        "(deny file-mount file-unmount)\n"
        "(deny mach-priv-task-port mach-task-read mach-task-inspect\n"
        "  (require-not (target same-sandbox)))\n");
    if (!bypass) {
        print(&b, "(deny user-preference-write)\n");
    }
    // ps and top are setuid root, which no profile lets run: outside it
    print(&b, "(allow process-exec (literal \"/bin/ps\") (literal \"/usr/bin/top\")"
              " (with no-sandbox))\n");
    return finish(&b);
}


// Linux: the plan as mounts for bubblewrap, or as Landlock rules.
//
// Mounts go by depth, the deepest winning, where the plan's rules go by
// tier, so neither backend renders rules: each takes the plan's verdict
// at every path a rule names, for that path and all inside it, and adds
// what differs from its nearest parent's. Lookups go through Os, which
// the tests stand in for.

enum : i32 {
    SBM_RW,    // read and written
    SBM_RO,    // read only
    SBM_HIDE,  // neither: an empty folder, or /dev/null
};

// The plan's verdict on what lies inside path (a folder), or on path
// itself (a file). Without weak, Landlock's writes alone: written as if
// the weak denies were not there, leaving those unheld, else RO.
static i32 sbmstate(SandboxPlan *p, Arena scratch, Str path, b32 inside, b32 weak = 1)
{
    b32 slash = path.len && path[path.len-1]=='/';  // "/", "C:/"
    Str at    = inside ? concat(&scratch, path, slash ? Str("\x01") : Str("/\x01")) : path;
    b32 r  = sandboxallows(p, at, 0);
    b32 w  = 0;
    if (weak) {
        w = sandboxallows(p, at, 1);
    } else {
        for (iz i = p->writes.len-1; i >= 0; i--) {
            SandboxRule *rule = &p->writes[i];
            if (!rule->weak && sandboxmatch(rule, at, p->win)) {
                w = rule->act == SBR_ALLOW;
                break;
            }
        }
        return w ? SBM_RW : SBM_RO;
    }
    return !r ? SBM_HIDE : w ? SBM_RW : SBM_RO;
}

// A name in a folder, the root's too ("/x", never "//x").
static Str sbjoin(Arena *a, Str dir, Str name)
{
    return dir.len && dir[dir.len-1]=='/' ? concat(a, dir, name) : join(a, dir, name);
}

struct SbPoint {
    Str path;
    i32 state;   // SBM_*
    i32 forced;  // -1, or the state it must take whatever the plan says
    b32 pin;     // must be a mount point of its own, which cannot move
    b32 rundir;  // XDG_RUNTIME_DIR: hidden, but for what stays (KEEP)
    b32 dir;     // a folder, or names one the plan treats as such
};

static b32 sbpointless(SbPoint *a, SbPoint *b)
{
    i32 da = sandboxdepth(a->path), db = sandboxdepth(b->path);
    if (da != db) {
        return da < db;
    }
    iz n = a->path.len<b->path.len ? a->path.len : b->path.len;
    for (iz i = 0; i < n; i++) {
        if (a->path[i] != b->path[i]) {
            return a->path[i] < b->path[i];
        }
    }
    return a->path.len < b->path.len;
}

static void sbpoint(Arena *a, Slice<SbPoint> *ps, Str path, b32 dir, i32 forced = -1,
                    b32 pin = 0, b32 rundir = 0)
{
    if (!path.len || (path[0]!='/' && !pathroot(path, 1)) || path=="/" || cut(path, 0).ok) {
        return;
    }
    for (iz i = 0; i < ps->len; i++) {
        SbPoint *q = &(*ps)[i];
        if (q->path == path) {
            // Hidden wins over pinned, which wins over the plan's verdict
            if (forced==SBM_HIDE || (forced>=0 && q->forced<0)) {
                q->forced = forced;
            }
            q->pin    |= pin;
            q->rundir |= rundir;
            q->dir    |= dir;
            return;
        }
    }
    SbPoint q = {};
    q.path   = path;
    q.forced = forced;
    q.pin    = pin;
    q.rundir = rundir;
    q.dir    = dir;
    *ps = push(a, *ps, q);
}

// The hidden services: sockets by path, and by a name pattern in a
// folder, each that exists now (a link, the /tmp link to the state's
// sockets, leads into what the plan hides already).
static void sbsockets(Arena *a, Os *os, SandboxPlan *p, Slice<SbPoint> *ps)
{
    for (iz i = 0; i < p->sockets.len; i++) {
        SbGuardPath *s = &p->sockets[i];
        if (s->kind==GUARDP_DIR || s->kind==GUARDP_FILE) {
            sbpoint(a, ps, s->path, s->kind==GUARDP_DIR, SBM_HIDE);
        } else if (s->kind == GUARDP_PREFIX) {
            iz n = s->path.len;
            for (; n>1 && s->path[n-1]!='/'; n--) {}
            Str dir    = n>1 ? takehead(s->path, n-1) : Str("/");
            Str prefix = cuthead(s->path, n);
            for (Dirent *d = os_list(os, a, dir, LIST_SOCKETS); d; d = d->next) {
                if (startswith(d->name, prefix)) {
                    sbpoint(a, ps, sbjoin(a, dir, d->name), d->isdir, SBM_HIDE);
                }
            }
        }
    }
}

// The mounts for bwrap: its arguments before "--". With pidns, a pid
// namespace and its own /proc, for a kernel with no Landlock to fence
// /proc/PID/root (the host's fence, sandbox.cpp's callers). A path that
// must be held but is missing, inside a writable mount, gets an empty
// read-only folder or file (which bwrap leaves behind, empty); what
// stays unheld goes to gaps, as do git's links, since a mount would be on
// what they lead to. One missing under a read-only mount needs
// nothing, nor does a missing socket, with no service behind it.
static Slice<Str> sandboxbwrap(Arena *a, Os *os, SandboxPlan *p, b32 pidns, Slice<Str> *gaps)
{
    Slice<Str> args = {};
    auto arg = [&](Str s) { args = push(a, args, s); };

    Slice<SbPoint> ps = {};
    for (iz i = 0; i < p->writes.len; i++) {
        sbpoint(a, &ps, p->writes[i].path, p->writes[i].tree);
    }
    for (iz i = 0; i < p->reads.len; i++) {
        sbpoint(a, &ps, p->reads[i].path, p->reads[i].tree);
    }
    for (iz i = 0; i < p->pins.len; i++) {
        if (os_stat(os, *a, p->pins[i]).type != STAT_FILE) {
            sbpoint(a, &ps, p->pins[i], 1, SBM_RW, 1);
        }
    }
    sbsockets(a, os, p, &ps);
    for (iz i = 0; i < p->runtime.len; i++) {
        SbGuardPath *r = &p->runtime[i];
        if (r->kind == GUARDP_RUNDIR) {
            sbpoint(a, &ps, r->path, 1, SBM_HIDE, 0, 1);
        } else if (r->kind == GUARDP_KEEP) {
            sbpoint(a, &ps, r->path, os_stat(os, *a, r->path).type==STAT_DIR);
        }
    }
    sort(ps.data, ps.len, sbpointless, *a);

    // The base: the whole system, read-only but in Bypass, with devices
    // and /proc as they are
    i32 base = sbmstate(p, *a, "/", 1);
    arg(base==SBM_RW ? Str("--bind") : Str("--ro-bind"));
    arg("/");
    arg("/");
    arg("--dev-bind");
    arg("/dev");
    arg("/dev");
    if (pidns) {
        arg("--unshare-pid");
        arg("--proc");
        arg("/proc");
    } else {
        arg("--bind");
        arg("/proc");
        arg("/proc");
    }
    if (p->net) {
        // A namespace with a loopback of its own and nothing else, which
        // abstract sockets outside are not in either. What a run is left
        // of the network, the host brings in (netkeep.cpp)
        arg("--unshare-net");
    }

    Slice<Str> remount = {};
    for (iz i = 0; i < ps.len; i++) {
        SbPoint *q = &ps[i];
        i32 parent = base;
        for (iz j = i-1; j >= 0; j--) {
            if (within(ps[j].path, q->path, 0)) {
                parent = ps[j].state;
                break;
            }
        }
        if ((within("/dev", q->path, 0) || within("/proc", q->path, 0)) &&
            q->forced!=SBM_HIDE && parent!=SBM_HIDE) {
            q->state = SBM_RW;
            continue;  // as the base left them, but for what is hidden
        }
        Stat st     = os_stat(os, *a, q->path);
        b32  exists = st.type != STAT_MISSING;
        b32  isdir  = exists ? st.type==STAT_DIR : q->dir;
        q->state = q->forced>=0 ? q->forced : sbmstate(p, *a, q->path, isdir);
        if (q->state==parent && !q->pin && !q->rundir) {
            continue;
        }
        if (!exists) {
            // Only a writable mount lets a program make it, and only
            // there must it be held (bwrap could not make the mount
            // point anywhere else). What is held leaves its mount point
            // behind, empty: a strong deny (configuration, a key file),
            // as an empty file or folder, and git's hooks and info
            // folders. A missing socket has no service behind it; the
            // rest (the user's denies, holes, git's files, which an
            // empty file would break) is not held.
            if (parent!=SBM_RW || q->state<=parent) {
                continue;
            }
            b32 socket = 0, git = 0;
            for (iz k = 0; k < p->sockets.len; k++) {
                socket |= p->sockets[k].path == q->path;
            }
            for (iz k = 0; k < p->gitkeep.len; k++) {
                git |= p->gitkeep[k].path == q->path;
            }
            b32 strong = sbmstate(p, *a, q->path, q->dir, 0) != SBM_RW;
            if (socket) {
            } else if (q->dir && (strong || git)) {
                arg("--tmpfs");
                arg(q->path);
                remount = push(a, remount, q->path);
            } else if (strong && !git) {
                arg("--ro-bind");
                arg("/dev/null");
                arg(q->path);
            } else {
                *gaps = push(a, *gaps, q->path);
            }
            continue;  // nothing to open again
        }
        switch (q->state) {
        case SBM_RW:
            arg("--bind");
            arg(q->path);
            arg(q->path);
            break;
        case SBM_RO:
            arg("--ro-bind");
            arg(q->path);
            arg(q->path);
            break;
        case SBM_HIDE:
            if (isdir) {
                if (q->rundir) {
                    arg("--perms");
                    arg("0700");
                }
                arg("--tmpfs");
                arg(q->path);
                remount = push(a, remount, q->path);
                if (p->state.len && q->path==p->state) {
                    // A nested Prospero finds its sockets' folder, and
                    // leaves the engine's /tmp link to it alone
                    arg("--dir");
                    arg(join(a, q->path, "run"));
                }
            } else {
                arg("--ro-bind");
                arg("/dev/null");
                arg(q->path);
            }
            break;
        }
    }
    for (iz i = 0; i < remount.len; i++) {
        arg("--remount-ro");
        arg(remount[i]);
    }
    for (iz i = 0; i < p->gitkeep.len; i++) {
        if (p->gitkeep[i].kind == GUARDP_LINK) {
            *gaps = push(a, *gaps, p->gitkeep[i].path);  // no mount is on a link
        }
    }
    if (p->cwd.len) {
        arg("--chdir");
        arg(p->cwd);
    }
    return args;
}

// Landlock's rights (linux/landlock.h), by ABI
enum : u64 {
    LL_EXECUTE     = 1<<0,
    LL_WRITE_FILE  = 1<<1,
    LL_READ_FILE   = 1<<2,
    LL_READ_DIR    = 1<<3,
    LL_REMOVE_DIR  = 1<<4,
    LL_REMOVE_FILE = 1<<5,
    LL_MAKE_CHAR   = 1<<6,
    LL_MAKE_DIR    = 1<<7,
    LL_MAKE_REG    = 1<<8,
    LL_MAKE_SOCK   = 1<<9,
    LL_MAKE_FIFO   = 1<<10,
    LL_MAKE_BLOCK  = 1<<11,
    LL_MAKE_SYM    = 1<<12,
    LL_REFER       = 1<<13,  // ABI 2
    LL_TRUNCATE    = 1<<14,  // ABI 3

    LL_READ  = LL_READ_FILE | LL_READ_DIR,
    LL_MAKE  = LL_MAKE_CHAR | LL_MAKE_DIR | LL_MAKE_REG | LL_MAKE_SOCK |
               LL_MAKE_FIFO | LL_MAKE_BLOCK | LL_MAKE_SYM,
    LL_FILE  = LL_EXECUTE | LL_WRITE_FILE | LL_READ_FILE | LL_TRUNCATE,  // a file's own

    LL_SCOPE_ABSTRACT = 1<<0,  // ABI 6: abstract unix sockets
};

enum : iz {
    LL_MAXRULES = 4096,  // past this many, refused
};

struct SandboxLLRule {
    Str path;
    u64 access;  // the host keeps only a file's own rights for a file
};

struct SandboxLandlock {
    u64                   handled;  // handled_access_fs
    u64                   scoped;
    Slice<SandboxLLRule>  rules;
    Slice<Str>            gaps;     // weak denies inside writable folders
    Str                   err;
};

struct SbLLWalk {
    Arena         *a;
    Os            *os;
    SandboxPlan   *p;
    Slice<SbPoint> ps;     // where the verdict may change
    SandboxLandlock *ll;
    b32            write;  // the write walk, else the read walk
    u64            rights;
};

static b32 sbllgood(SbLLWalk *w, i32 state)
{
    return w->write ? state==SBM_RW : state!=SBM_HIDE;
}

static void sbllrule(SbLLWalk *w, Str path, u64 access)
{
    if (w->ll->rules.len >= LL_MAXRULES) {
        w->ll->err = "too many paths for Landlock";
        return;
    }
    w->ll->rules = push(w->a, w->ll->rules, SandboxLLRule{path, access});
}

// The rules for dir, whose own verdict is state: one rule when nothing
// inside it differs; else rights to list it, and each entry in turn, as
// Landlock rights pass to all below where they are given.
static void sbllwalk(SbLLWalk *w, Str dir, i32 state, i32 depth)
{
    b32 uniform = 1, inside = 0;
    for (iz i = 0; i < w->ps.len; i++) {
        SbPoint *q = &w->ps[i];
        if (q->path!=dir && within(dir, q->path, 0)) {
            inside = 1;
            uniform = uniform && sbllgood(w, q->state)==sbllgood(w, state);
        }
    }
    if (uniform) {
        if (sbllgood(w, state)) {
            sbllrule(w, dir, w->rights);
        }
        return;
    }
    if (depth > 64) {
        w->ll->err = "paths too deep for Landlock";  // never more than the plan
        return;
    }
    (void)inside;
    if (!w->write && sbllgood(w, state)) {
        sbllrule(w, dir, LL_READ_DIR);  // names show, their contents not
    }
    Dirent *list = os_list(w->os, w->a, dir, LIST_SOCKETS);
    for (Dirent *d = list; d && !w->ll->err.len; d = d->next) {
        Str c   = sbjoin(w->a, dir, d->name);
        b32 has = 0;
        for (iz i = 0; i<w->ps.len && !has; i++) {
            has = within(c, w->ps[i].path, 0);
        }
        if (has) {
            i32 cs = sbmstate(w->p, *w->a, c, d->isdir, !w->write);
            sbllwalk(w, c, cs, depth+1);
        } else if (sbllgood(w, state)) {
            sbllrule(w, c, w->rights);
        }
    }
}

// The rules for Landlock at abi (2 or later), for in place: reads around
// what is hidden, writes around the state and Prospero's configuration,
// the weak denies left unheld (gaps). In Bypass it handles reads
// alone, and so the state can be moved.
static SandboxLandlock sandboxlandlock(Arena *a, Os *os, SandboxPlan *p, i32 abi)
{
    SandboxLandlock ll = {};
    if (abi < 2) {
        ll.err = "Landlock is older than ABI 2";
        return ll;
    } else if (p->net != SBNET_FULL) {
        // It holds TCP ports alone, and no socket by its path: the
        // engine refuses the command before this (shellunheld)
        ll.err = "Landlock cannot limit a command's network";
        return ll;
    }
    b32 bypass = p->mode == GUARD_BYPASS;
    u64 writes = LL_WRITE_FILE | LL_REMOVE_DIR | LL_REMOVE_FILE | LL_MAKE |
                 (abi>=3 ? (u64)LL_TRUNCATE : 0);
    ll.handled = LL_READ | LL_REFER | (bypass ? 0 : writes);
    ll.scoped  = abi>=6 ? (u64)LL_SCOPE_ABSTRACT : 0;
    ll.rules   = push(a, ll.rules, SandboxLLRule{"/", LL_REFER});

    // A folder taken apart for reads gives rules to the entries it has
    // now, by inode: what programs make there later reads as denied
    // until the next run. So the weak read denies where programs write
    // are left unheld, as the weak write denies are, and only the strong
    // (the state, key files) take a writable folder apart.
    SandboxPlan rp = *p;
    rp.reads = {};
    for (iz i = 0; i < p->reads.len; i++) {
        SandboxRule *r = &p->reads[i];
        b32 writable = bypass || sbmstate(p, *a, r->path, r->tree, 0)==SBM_RW;
        if (r->weak && r->act==SBR_DENY && writable) {
            ll.gaps = push(a, ll.gaps, r->path);
        } else {
            rp.reads = push(a, rp.reads, *r);
        }
    }

    for (i32 pass = 0; pass < 2 && !ll.err.len; pass++) {
        b32 write = pass == 1;
        if (write && bypass) {
            break;
        }
        SandboxPlan *pp = write ? p : &rp;
        SbLLWalk w = {};
        w.a  = a;
        w.os = os;
        w.p  = pp;
        w.ll = &ll;
        w.write  = write;
        w.rights = write ? writes : (u64)LL_READ;
        Slice<SandboxRule> rs = write ? pp->writes : pp->reads;
        for (iz i = 0; i < rs.len; i++) {
            if (!(write && rs[i].weak)) {
                sbpoint(a, &w.ps, rs[i].path, rs[i].tree);
            }
        }
        for (iz i = 0; i < w.ps.len; i++) {
            SbPoint *q = &w.ps[i];
            b32 isdir = q->dir || os_stat(os, *a, q->path).type==STAT_DIR;
            q->state = sbmstate(pp, *a, q->path, isdir, !write);
        }
        sbllwalk(&w, "/", sbmstate(pp, *a, "/", 1, !write), 0);
    }
    if (!bypass) {
        ll.rules = push(a, ll.rules, SandboxLLRule{"/proc", LL_WRITE_FILE |
                                                   (abi>=3 ? (u64)LL_TRUNCATE : 0)});
        // What is left unheld: a weak deny where programs write
        for (iz i = 0; i < p->writes.len; i++) {
            SandboxRule *r = &p->writes[i];
            if (r->weak && r->act==SBR_DENY &&
                sbmstate(p, *a, r->path, r->tree, 0)==SBM_RW) {
                ll.gaps = push(a, ll.gaps, r->path);
            }
        }
    }
    return ll;
}


// BaseContainer (Windows): the plan as a process security environment
// (processmodel.dll's PSEC), which the host (main_win32.cpp) creates for
// one command. Its lists hold paths read-write, read-only and denied,
// the most specific winning, outside them nothing but what Windows
// grants every AppContainer. As for bwrap, the verdict is taken at each
// path a rule names, and given where it differs from its parent's. PSEC
// refuses to grant a path that is missing (ERROR_PATH_NOT_FOUND), so a
// missing one goes unlisted, as nothing could make it under a parent
// that is not writable; but a read-only one inside a writable folder is
// denied instead, which holds, and still reads as missing. A deny holds
// a missing path only where its parent exists (a deny below a missing
// folder fails the creation), so one deeper is held by denying its
// outermost missing folder. A hidden folder that holds something
// programs reach (a session's workspace in the state directory) is
// listed instead (fs_enumerate, policy 1.1): its names and attributes
// show, as under Seatbelt, so that git, which stats each folder above a
// repository, and fails on a refusal, still works there; its files'
// contents stay out. A host without fs_enumerate denies it. Pins are
// left to the host, which holds each open, so that it cannot move, as it
// does git's links, themselves and not what they lead to.

struct PsecPolicy {
    Slice<Str> rw;      // Win32 paths, \\?\ past MAX_PATH
    Slice<Str> ro;
    Slice<Str> deny;
    Slice<Str> listed;  // fs_enumerate: names and attributes, no contents
    Slice<Str> pins;
    Str        caps;    // the capabilities, comma-separated
    b32        egress;  // connections beyond this computer allowed
};

// A plan's path ("C:/x", "//h/s/x") as PSEC takes it: backslashes, and
// past 247 characters the extended form, as a longer one is dropped.
static Str psecpath(Arena *a, Str p)
{
    b32 unc  = p.len>=2 && p[0]=='/' && p[1]=='/';
    Str body = unc ? cuthead(p, 2) : p;
    iz  full = body.len + (unc ? 2 : 0);
    Str pre  = full<248 ? (unc ? Str("\\\\") : Str{})
                        : (unc ? Str("\\\\?\\UNC\\") : Str("\\\\?\\"));
    Buf b(a, pre.len + body.len);
    print(&b, pre);
    for (iz i = 0; i < body.len; i++) {
        putbyte(&b, body[i]=='/' ? '\\' : body[i]);
    }
    return finish(&b);
}

// The capabilities for each network (SBNET_*), and none for none. Of
// localhost, the loopback alone, both ways: with either of the others
// names would resolve, though nothing beyond answered. Of external, the
// two without it: this computer's own servers time out, by its LAN
// address too, and a run reaches those of its own.
static Str const psecnetcaps[] = {
    "internetClient,privateNetworkClientServer,networkLoopback",
    "internetClient,privateNetworkClientServer",
    "networkLoopback",
    "",
};

// The outermost missing folder above path, missing too, else path.
static Str psecmissing(Arena *a, Os *os, Str path, b32 win)
{
    iz root = pathroot(path, win);
    for (;;) {
        iz n = path.len;
        for (; n>root && path[n-1]!='/'; n--) {}
        if (n<=root || os_stat(os, *a, takehead(path, n-1)).type!=STAT_MISSING) {
            return path;
        }
        path = takehead(path, n-1);
    }
}

static void psecdeny(Arena *a, PsecPolicy *r, Str path)
{
    for (iz i = 0; i < r->deny.len; i++) {
        if (r->deny[i] == path) {
            return;
        }
    }
    r->deny = push(a, r->deny, path);
}

// Whether a folder holds a point that exists and programs may read.
static b32 psecholds(Arena *a, Os *os, SandboxPlan *p, Slice<SbPoint> ps, Str dir)
{
    for (iz i = 0; i < ps.len; i++) {
        Str at = ps[i].path;
        if (at.len>dir.len && sbwithin(dir, at, p->win)) {
            Stat st = os_stat(os, *a, at);
            if (st.type!=STAT_MISSING &&
                    sbmstate(p, *a, at, st.type==STAT_DIR)!=SBM_HIDE) {
                return 1;
            }
        }
    }
    return 0;
}

// The environment for plan p. drives are the fixed drives' roots ("C:/"),
// each readable as "/" is, and writable (Bypass) as its folders are:
// other drives (network, removable) stay out.
static PsecPolicy sandboxpsec(Arena *a, Os *os, SandboxPlan *p, Slice<Str> drives)
{
    PsecPolicy r   = {};
    b32        win = p->win;

    Slice<SbPoint> ps = {};
    for (iz i = 0; i < p->writes.len; i++) {
        sbpoint(a, &ps, p->writes[i].path, p->writes[i].tree);
    }
    for (iz i = 0; i < p->reads.len; i++) {
        sbpoint(a, &ps, p->reads[i].path, p->reads[i].tree);
    }
    sort(ps.data, ps.len, sbpointless, *a);

    // PSEC grants no writes through a drive's root, so a writable base
    // is each drive's folders, below a root that reads.
    i32        base = sbmstate(p, *a, "/", 1);
    Slice<Str> tops = {};
    for (iz i = 0; base!=SBM_HIDE && i < drives.len; i++) {
        r.ro = push(a, r.ro, psecpath(a, drives[i]));
        for (Dirent *e = base==SBM_RW ? os_list(os, a, drives[i]) : 0; e; e = e->next) {
            if (e->isdir) {
                tops = push(a, tops, psecpath(a, concat(a, drives[i], e->name)));
            }
        }
    }

    for (iz i = 0; i < ps.len; i++) {
        SbPoint *q      = &ps[i];
        Stat     st     = os_stat(os, *a, q->path);
        b32      exists = st.type != STAT_MISSING;
        b32      isdir  = exists ? st.type==STAT_DIR : q->dir;
        q->state = sbmstate(p, *a, q->path, isdir);

        i32 parent = base;
        for (iz j = i-1; j >= 0; j--) {
            if (sbwithin(ps[j].path, q->path, win)) {
                parent = ps[j].state;
                break;
            }
        }
        if (q->state == parent) {
            continue;
        }
        Str path = psecpath(a, q->path);
        Str top  = exists ? path : psecpath(a, psecmissing(a, os, q->path, win));
        switch (q->state) {
        case SBM_RW:
            if (exists) {
                r.rw = push(a, r.rw, path);
            } else {
                q->state = parent;  // as PSEC holds it
            }
            break;
        case SBM_RO:
            if (exists) {
                r.ro = push(a, r.ro, path);
            } else if (parent == SBM_RW) {
                psecdeny(a, &r, top);
                q->state = SBM_HIDE;
            } else {
                q->state = parent;
            }
            break;
        case SBM_HIDE:
            if (exists && psecholds(a, os, p, ps, q->path)) {
                r.listed = push(a, r.listed, path);
            } else if (exists) {
                psecdeny(a, &r, path);
            } else if (parent == SBM_RW) {
                psecdeny(a, &r, top);
            } else {
                q->state = parent;
            }
            break;
        }
    }
    for (iz i = 0; i < tops.len; i++) {
        b32 named = 0;
        for (iz j = 0; !named && j < r.ro.len; j++) {
            named = equalfold(r.ro[j], tops[i]);
        }
        for (iz j = 0; !named && j < r.deny.len; j++) {
            named = equalfold(r.deny[j], tops[i]);
        }
        for (iz j = 0; !named && j < r.listed.len; j++) {
            named = equalfold(r.listed[j], tops[i]);
        }
        if (!named) {
            r.rw = push(a, r.rw, tops[i]);
        }
    }
    for (iz i = 0; i < p->pins.len; i++) {
        r.pins = push(a, r.pins, psecpath(a, p->pins[i]));
    }
    for (iz i = 0; i < p->gitkeep.len; i++) {
        if (p->gitkeep[i].kind == GUARDP_LINK) {
            r.pins = push(a, r.pins, psecpath(a, p->gitkeep[i].path));
        }
    }
    r.egress = !(p->net & SBNET_LOCALHOST);
    r.caps   = psecnetcaps[p->net & 3];
    return r;
}

// A FlatBuffer built forward: each table's vtable just before it, each
// offset to what follows, little-endian, as PSEC's verifier takes it.
struct PsecFb {
    u8 *p;
    i32 len;
};

struct PsecTable {
    i32 vt;
    i32 tbl;
};

static void fbput(PsecFb *b, i32 at, u64 v, i32 n)
{
    for (i32 i = 0; i < n; i++) {
        b->p[at+i] = (u8)(v >> (8*i));
    }
}

static void fbpad(PsecFb *b, i32 align)
{
    for (; b->len%align; b->len++) {
        b->p[b->len] = 0;
    }
}

static i32 fbbytes(PsecFb *b, i32 n)
{
    i32 at = b->len;
    for (i32 i = 0; i < n; i++) {
        b->p[b->len++] = 0;
    }
    return at;
}

// A table of nfields slots and size inline bytes past its soffset
static PsecTable fbtable(PsecFb *b, i32 nfields, i32 size)
{
    PsecTable t = {};
    fbpad(b, 2);
    t.vt = fbbytes(b, 4 + 2*nfields);
    fbput(b, t.vt,   (u64)(4 + 2*nfields), 2);
    fbput(b, t.vt+2, (u64)(4 + size), 2);
    fbpad(b, 8);
    t.tbl = fbbytes(b, 4 + size);
    fbput(b, t.tbl, (u64)(u32)(t.tbl - t.vt), 4);
    return t;
}

static void fbfield(PsecFb *b, PsecTable t, i32 id, i32 off, u64 v = 0, i32 n = 0)
{
    fbput(b, t.vt + 4 + 2*id, (u64)off, 2);
    if (n) {
        fbput(b, t.tbl + off, v, n);
    }
}

static void fblink(PsecFb *b, i32 slot, i32 target)
{
    fbput(b, slot, (u64)(u32)(target - slot), 4);
}

static i32 fbstring(PsecFb *b, Str s)
{
    fbpad(b, 4);
    i32 at = fbbytes(b, 4 + (i32)s.len + 1);
    fbput(b, at, (u64)s.len, 4);
    for (iz i = 0; i < s.len; i++) {
        b->p[at+4+i] = s[i];
    }
    return at;
}

static i32 fbstrings(PsecFb *b, Slice<Str> ss)
{
    fbpad(b, 4);
    i32 at = fbbytes(b, 4 + 4*(i32)ss.len);
    fbput(b, at, (u64)ss.len, 4);
    for (iz i = 0; i < ss.len; i++) {
        fblink(b, at + 4 + 4*(i32)i, fbstring(b, ss[i]));
    }
    return at;
}

// The policy as PSEC's specification (ProcessSecurityEnvironment.fbs,
// notes/basecontainer-spike/api.md): schema 1.0, with no UI limits
// (which would put the program in a job of PSEC's).
static Str psecencode(Arena *a, PsecPolicy *pol)
{
    enum { VERSION, CAPS, NOWIN32K, UI, RW, RO, DENY, NETWORK, ENUMERATE, NFIELDS };
    enum { O_VERSION=4, O_CAPS=16, O_RW=20, O_RO=24, O_DENY=28, O_NET=32, O_ENUM=36,
           O_SIZE=44 };
    iz cap = 1024 + pol->caps.len;
    Slice<Str> lists[] = {pol->rw, pol->ro, pol->deny, pol->listed};
    for (iz k = 0; k < countof(lists); k++) {
        for (iz i = 0; i < lists[k].len; i++) {
            cap += lists[k][i].len + 16;
        }
    }
    PsecFb b = {};
    b.p = (u8 *)alloc<u64>(a, cap/8 + 1);

    i32 root = fbbytes(&b, 4);
    i32 id   = fbbytes(&b, 4);
    b.p[id+0] = 'P';
    b.p[id+1] = 'S';
    b.p[id+2] = 'E';
    b.p[id+3] = 'C';
    PsecTable t = fbtable(&b, NFIELDS, O_SIZE-4);
    fblink(&b, root, t.tbl);
    // 1.0, major then minor, or 1.1 for fs_enumerate
    fbfield(&b, t, VERSION, O_VERSION, pol->listed.len ? 0x10001 : 1, 4);
    if (pol->caps.len) {
        fbfield(&b, t, CAPS, O_CAPS);
        fblink(&b, t.tbl+O_CAPS, fbstring(&b, pol->caps));
    }
    i32 const ids[]  = {RW, RO, DENY, ENUMERATE};
    i32 const offs[] = {O_RW, O_RO, O_DENY, O_ENUM};
    for (i32 k = 0; k < 4; k++) {
        if (lists[k].len) {
            fbfield(&b, t, ids[k], offs[k]);
            fblink(&b, t.tbl+offs[k], fbstrings(&b, lists[k]));
        }
    }
    // NetworkPolicy {proxy@4, egress@8, peer@12}: EndpointPolicy
    // {default_action@4}, deny (0) or allow (1)
    fbfield(&b, t, NETWORK, O_NET);
    PsecTable n = fbtable(&b, 4, 12);
    fblink(&b, t.tbl+O_NET, n.tbl);
    fbfield(&b, n, 1, 8);
    PsecTable e = fbtable(&b, 3, 4);
    fblink(&b, n.tbl+8, e.tbl);
    fbfield(&b, e, 0, 4, pol->egress ? 1 : 0, 1);
    return Str{b.p, b.len};
}

// The policy as `prospero --sandbox-profile` shows it: one "rw", "ro",
// "deny", "list" or "pin" and a path per line, then the network.
static Str psecprofile(Arena *a, PsecPolicy *pol)
{
    Buf b(a, 1024);
    Str const        names[] = {"rw", "ro", "deny", "list", "pin"};
    Slice<Str> lists[] = {pol->rw, pol->ro, pol->deny, pol->listed, pol->pins};
    for (i32 k = 0; k < 5; k++) {
        for (iz i = 0; i < lists[k].len; i++) {
            print(&b, names[k]);
            putbyte(&b, ' ');
            print(&b, lists[k][i]);
            putbyte(&b, '\n');
        }
    }
    print(&b, "caps ");
    print(&b, pol->caps);
    print(&b, pol->egress ? Str("\negress allow\n") : Str("\negress deny\n"));
    return finish(&b);
}
