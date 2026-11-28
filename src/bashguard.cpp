// "bash (builtin)": the guard over what a script names itself, through
// libunabashed's access hook (decisions.md, 2026-11-23 and 2026-11-28).
// The engine writes the session's guard to a file (--guard FILE) for
// each agent run; the host (main_posix.cpp, main_win32.cpp) reads it
// and asks bashguardcheck at each access. Portable, and needing no
// library, so the tests cover it.
//
// The policy: the user's denies hold every access; a write (an open to
// write, create, truncate or append, and a rename's target) needs the
// workspace or a write grant, but for a device (/dev/null, /dev/tty);
// plan mode writes only the plan file and scratch; Bypass writes
// anywhere but the state directory; the configuration's files are
// refused, as the file tools ask about them each time. A here-document's
// file is held to the denies alone, and everything else (reads, stats,
// listings, PATH searches) is allowed. The hook cannot wait for an
// answer, so what the file tools would ask about is refused, with a
// reason that sends the agent to them. Programs the script runs are
// not held: they open what they like.
//
// The file, NUL-separated: a version line, then "mode" (build, plan or
// bypass), "cwd", "home", "win" (0 or 1), "roots" with a count and
// that many lex, real and kind ("r" for reads only, else "w"), "holes"
// likewise with lex, real and deny (0 or 1), "config" with a count of
// real paths, "state" lex and real, "plan" the plan file, "scratch"
// lex and real, and "end". Roots and holes travel resolved, so reading
// one needs no look at the file system.

enum : i32 {
    BASHG_BUILD,
    BASHG_PLAN,
    BASHG_BYPASS,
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
    b32        ok;
};

static Str const bashguardmagic = "prospero-bash-guard 1";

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

// A guard file's contents; ok 0 for one cut short, of another version,
// or otherwise wrong, which a host must refuse to run with.
static BashGuard bashguarddecode(Arena *a, Str data)
{
    BashGuard r   = {};
    BashGuard g   = {};
    Str       in  = data;
    b32       bad = 0;
    if (bashnext(&in, &bad) != bashguardmagic) return r;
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
    if (bashnext(&in, &bad)!="end" || bad || in.len || !g.g.cwd.len) return r;
    g.ok = 1;
    return g;
}

// What the hook asks, as the library's operations come down to here.
enum : i32 {
    BASHG_READ,   // an open to read, a stat, a listing, a link read
    BASHG_WRITE,  // an open to write, create, truncate or append
    BASHG_TEMP,   // a here-document's file, made in a directory
};

// The answer, and with a refusal, why.
enum : i32 {
    BASHG_ALLOW,
    BASHG_DENIED,   // the user's deny
    BASHG_OUTSIDE,  // a write outside the workspace and the grants
    BASHG_CONFIG,   // Prospero's configuration
    BASHG_PLANNED,  // plan mode
    BASHG_STATE,    // Bypass mode, under the state directory
};

static b32 bashguardsame(Str a, Str b, b32 win)
{
    return a.len && (win ? equalfold(a, b) : a==b);
}

// The decision, once the path is judged: lex its normalized form, real
// its real path (null if none), inside and deny as guardpath gave them
// for a read (op READ) or a write, and device whether a write's target
// is an existing device, not a file.
static i32 bashguarddecide(BashGuard *bg, i32 op, Str lex, Str real, b32 inside,
                           Str deny, b32 device)
{
    b32 win = bg->g.win;
    if (deny.data) {
        return BASHG_DENIED;
    } else if (op != BASHG_WRITE) {
        return BASHG_ALLOW;
    } else if (device) {
        return BASHG_ALLOW;
    }
    b32 plan = bashguardsame(bg->planfile, lex, win) ||
               (real.data && bashguardsame(bg->planfile, real, win));
    switch (bg->mode) {
    case BASHG_BYPASS:
        if (!inside && !plan &&
                ((bg->statelex.len && within(bg->statelex, lex, win)) ||
                 (bg->statereal.len && real.data && within(bg->statereal, real, win)))) {
            return BASHG_STATE;
        }
        return BASHG_ALLOW;
    case BASHG_PLAN:
        if (plan) {
            return BASHG_ALLOW;
        }
        return bg->scratchlex.len && bg->scratchreal.len &&
               within(bg->scratchlex, lex, win) && lex.len>bg->scratchlex.len &&
               real.data && within(bg->scratchreal, real, win)
               ? BASHG_ALLOW : BASHG_PLANNED;
    }
    for (iz i = 0; real.data && i < bg->config.len; i++) {
        if (bashguardsame(bg->config[i], real, win)) {
            return BASHG_CONFIG;
        }
    }
    return inside ? BASHG_ALLOW : BASHG_OUTSIDE;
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
    case BASHG_STATE:
        return "in Prospero's state directory, which Bypass mode keeps closed";
    }
    return {};
}

// The hook's question: an access of kind op to path, as the library
// names it (absolute; Windows: native with forward slashes). Without
// the user's denies, nothing but a write needs a look at the file
// system, so a PATH search costs nothing.
static i32 bashguardcheck(Os *os, Arena scratch, BashGuard *bg, i32 op, Str path)
{
    Guard *g = &bg->g;
    if (op!=BASHG_WRITE && !guardhasdeny(g)) {
        return BASHG_ALLOW;
    }
    if (!path.len || cut(path, 0).ok) {
        return op==BASHG_WRITE ? BASHG_OUTSIDE : BASHG_ALLOW;
    }
    // A device by name: Windows' //./NUL and the like, which stat may
    // not know
    b32 device = op==BASHG_WRITE && g->win && startswith(path, "//./");
    Str lex = device ? path : normpath(&scratch, g->cwd, path, g->win);
    GuardPath gp = device ? GuardPath{} : guardpath(os, &scratch, g, lex, op==BASHG_READ);
    if (!device && op==BASHG_WRITE) {
        Str at = gp.real.data ? gp.real : lex;
        device = os_stat(os, scratch, at).type == STAT_OTHER;
    }
    if (!device && !gp.inside && !gp.real.data && op==BASHG_WRITE) {
        gp.real = realpathof(os, &scratch, lex, g->win);  // for the config's files
    }
    return bashguarddecide(bg, op, lex, gp.real, gp.inside, gp.deny, device);
}
