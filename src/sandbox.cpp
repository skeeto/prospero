// The OS sandbox around bash (builtin)'s runs (decisions.md, 2026-12-06,
// Part D): the plan of what programs a run starts may write, read and
// reach, worked out from the guard file alone (bashguard.cpp), and its
// renderings for each backend. Portable and pure, so the tests cover
// it; the hosts apply it (os_sandbox, main_posix.cpp).
//
// The policy, as the hook holds a script's own paths: programs write the
// workspace and write grants in Build, the plan file in Plan, anywhere
// in Bypass; in Build and Plan also scratch, the temporary directories
// (unless [guard] temp = ask), caches, devices, and in Build a linked
// worktree's git dir; never the user's denies, and in Build and Plan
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
};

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
};

struct SandboxPlan {
    i32                  backend;  // SANDBOX_*
    i32                  mode;     // BASHG_*
    b32                  win;
    Slice<SandboxRule>   writes;   // in order: the last match decides
    Slice<SandboxRule>   reads;
    Slice<BashGuardPath> sockets;  // hidden services
    Slice<Str>           pins;     // writable folders that hold protected
                                   //   paths, which must not move
    Str                  tmpdir;   // TMPDIR where the run's is not writable
    Slice<Str>           mkdirs;   // to make before the sandbox applies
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

static b32 sandboxmatch(SandboxRule *r, Str path, b32 win)
{
    return r->tree ? within(r->path, path, win)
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
};

static void sbrule(SandboxBuild *b, Str path, b32 tree, i32 act, i32 tier, b32 fold = 0)
{
    if (!path.len || path[0]!='/' || cut(path, 0).ok) {
        return;  // never a rule on nothing, nor on a relative path
    }
    SandboxRule r = {};
    r.path = path;
    r.tree = tree;
    r.act  = act;
    r.tier = tier;
    r.fold = fold;
    b->rs  = push(b->a, b->rs, r);
}

// Whether every path rule q matches, rule p matches too. Matching by
// fold widens a rule's set, so q may fold, but never p.
static b32 sbcovers(SandboxRule *q, SandboxRule *p, b32 win)
{
    if (p->fold) {
        return 0;
    } else if (q->tree) {
        return within(q->path, p->path, win);
    }
    return !p->tree && (win ? equalfold(q->path, p->path) : q->path==p->path);
}

// Whether some path matches both rules (a folding rule by any case).
static b32 sboverlaps(SandboxRule *r, SandboxRule *p, b32 win)
{
    b32 fw = win || r->fold || p->fold;
    return (r->tree && within(r->path, p->path, fw)) ||
           (p->tree && within(p->path, r->path, fw)) ||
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
            if (pass == 0) {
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
static b32 sbwroot(BashGuard *bg, GuardRoot *r)
{
    if (r->read) {
        return 0;
    } else if (bg->mode == BASHG_PLAN) {
        return bg->scratchreal.len && r->real==bg->scratchreal;
    }
    return 1;
}

static SandboxPlan sandboxplan(Arena *a, BashGuard *bg, i32 platform)
{
    (void)platform;
    SandboxPlan p   = {};
    b32         win = bg->g.win;
    p.backend = bg->sandbox;
    p.mode    = bg->mode;
    p.win     = win;
    b32 bypass = bg->mode == BASHG_BYPASS;
    b32 plan   = bg->mode == BASHG_PLAN;
    Str state  = bg->statereal;

    // Writes
    SandboxBuild w = {a, {}};
    sbrule(&w, "/", 1, bypass ? SBR_ALLOW : SBR_DENY, 0);
    if (!bypass) {
        sbrule(&w, "/dev", 1, SBR_ALLOW, 1);
        sbrule(&w, bg->scratchreal, 1, SBR_ALLOW, 1);
        for (iz i = 0; i < bg->caches.len; i++) {
            sbrule(&w, bg->caches[i].path, 1, SBR_ALLOW, 1);
        }
        if (bg->peers.len) {
            sbrule(&w, bg->peers, 1, SBR_DENY, 1);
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
    if ((plan || bypass) && bg->planfile.len) {
        sbrule(&w, bg->planfile, 0, SBR_ALLOW, 1);
    }

    // Reads
    SandboxBuild r = {a, {}};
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

    // The user's denies, and the roots inside them, which open them again
    for (iz i = 0; i < bg->g.holes.len; i++) {
        GuardRoot *h = &bg->g.holes[i];
        if (!h->deny) {
            continue;
        }
        sbrule(&w, h->real, 1, SBR_DENY, 2);
        sbrule(&r, h->real, 1, SBR_DENY, 2);
        for (iz j = 0; j < bg->g.roots.len; j++) {
            GuardRoot *t = &bg->g.roots[j];
            if (t->real!=h->real && within(h->real, t->real, win)) {
                sbrule(&r, t->real, 1, SBR_ALLOW, 2);
                if (sbwroot(bg, t)) {
                    sbrule(&w, t->real, 1, SBR_ALLOW, 2);
                }
            }
        }
    }

    // What nothing opens
    if (!bypass) {
        for (iz i = 0; i < bg->g.holes.len; i++) {
            if (!bg->g.holes[i].deny) {
                sbrule(&w, bg->g.holes[i].real, 1, SBR_DENY, 3);
            }
        }
        for (iz i = 0; i < bg->config.len; i++) {
            sbrule(&w, bg->config[i], 0, SBR_DENY, 3, 1);
        }
        for (iz i = 0; i < bg->gitkeep.len; i++) {
            BashGuardPath *k = &bg->gitkeep[i];
            sbrule(&w, k->path, k->kind==GUARDP_DIR, SBR_DENY, 3, 1);
        }
    }
    for (iz i = 0; i < bg->keys.len; i++) {
        sbrule(&w, bg->keys[i], 0, SBR_DENY, 3);
        sbrule(&r, bg->keys[i], 0, SBR_DENY, 3);
    }
    for (iz i = 0; i < bg->sockets.len; i++) {
        BashGuardPath *s = &bg->sockets[i];
        if (s->kind==GUARDP_DIR || s->kind==GUARDP_FILE) {
            sbrule(&w, s->path, s->kind==GUARDP_DIR, SBR_DENY, 3);
        }
    }
    p.writes  = sbsorted(&w, *a);
    p.reads   = sbsorted(&r, *a);
    p.sockets = bg->sockets;

    // Pins: each writable folder above a protected path, which a rename
    // would carry it out of its rule
    Slice<Str> prot = {};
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
    for (iz i = 0; i < prot.len; i++) {
        Str at = prot[i];
        for (;;) {
            iz n = at.len;
            for (; n>1 && at[n-1]!='/'; n--) {}
            if (n <= 1) {
                break;
            }
            at = takehead(at, n-1);
            if (!sandboxallows(&p, at, 1)) {
                continue;
            }
            b32 dup = 0;
            for (iz j = 0; j<p.pins.len && !dup; j++) {
                dup = p.pins[j] == at;
            }
            if (!dup) {
                p.pins = push(a, p.pins, at);
            }
        }
    }

    // After the pins, which want every protected path
    p.writes = sbprune(p.writes, p.win, a);
    p.reads  = sbprune(p.reads,  p.win, a);

    if (bg->scratchreal.len) {
        p.tmpdir = bg->scratchreal;
        p.mkdirs = push(a, p.mkdirs, bg->scratchreal);
    }
    return p;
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

// A filter for path p, either (literal P) or (subpath P), and with fold
// a second one matching its last name in any ASCII case, for a path
// that may not exist yet: a regex holding no part of any path, only as
// many dots as the folder has characters, then the name folded.
static b32 sbfilter(Buf *b, Arena scratch, SandboxRule *r, Slice<Str> firmlinks)
{
    Str path = sbcanon(&scratch, r->path, firmlinks);
    if (!sbquotable(path)) {
        return 0;
    }
    print(b, r->tree ? Str(" (subpath ") : Str(" (literal "));
    sbstr(b, path);
    putbyte(b, ')');
    if (!r->fold) {
        return 1;
    }
    iz n = path.len;
    for (; n>1 && path[n-1]!='/'; n--) {}
    Str dir  = n>1 ? takehead(path, n-1) : Str("/");
    Str name = cuthead(path, n);
    b32 ok   = name.len && dir.len>1;
    for (iz i = 0; ok && i < name.len; i++) {
        u8 c = name[i];
        ok = (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
             c=='.' || c=='-' || c=='_';
    }
    if (!ok) {
        return 1;  // the literal alone: names like these are git's
    }
    print(b, " (require-all (subpath ");
    sbstr(b, dir);
    print(b, ") (regex #\"^");
    for (iz i = sbchars(dir); i > 0; i--) {
        putbyte(b, '.');
    }
    putbyte(b, '/');
    for (iz i = 0; i < name.len; i++) {
        u8 c = name[i];
        if ((c>='a' && c<='z') || (c>='A' && c<='Z')) {
            putbyte(b, '[');
            putbyte(b, (u8)(c & ~0x20));
            putbyte(b, (u8)(c | 0x20));
            putbyte(b, ']');
        } else if (c == '.') {
            print(b, "\\.");
        } else {
            putbyte(b, c);
        }
    }
    print(b, r->tree ? Str("(/|$)\"))") : Str("$\"))"));
    return 1;
}

enum : iz {
    SB_MAXRULES = 1500,  // past this many, a profile is refused
};

static Str const sbwrites = "file-write* file-link";
static Str const sbreads  = "file-read-data file-clone";

// Rules in order, each its own statement, as Seatbelt takes the last
// that matches. Zero if a path cannot be written so.
static b32 sbrules(Buf *b, Arena scratch, Slice<SandboxRule> rs, Str ops, b32 skipbase,
                   Slice<Str> firmlinks)
{
    for (iz i = 0; i < rs.len; i++) {
        if (skipbase && rs[i].tier==0) {
            continue;
        }
        print(b, rs[i].act==SBR_ALLOW ? Str("(allow ") : Str("(deny "));
        print(b, ops);
        if (!sbfilter(b, scratch, &rs[i], firmlinks)) {
            return 0;
        }
        print(b, ")\n");
    }
    return 1;
}

// The profile, or null with why in *err.
static Str sandboxsbpl(Arena *a, SandboxPlan *p, Slice<Str> firmlinks, Str *err)
{
    if (p->writes.len+p->reads.len+p->pins.len+p->sockets.len > SB_MAXRULES) {
        *err = "too many paths for the sandbox's profile";
        return {};
    }
    b32 bypass = p->mode == BASHG_BYPASS;
    Buf b(a, 4096);
    print(&b, "(version 1)\n(allow default)\n");
    b32 ok = sbrules(&b, *a, p->writes, sbwrites, bypass, firmlinks);
    for (iz i = 0; ok && i < p->pins.len; i++) {
        SandboxRule r = {p->pins[i], 0, SBR_DENY, 0, 0};
        print(&b, "(deny file-write-unlink");
        ok = sbfilter(&b, *a, &r, firmlinks);
        print(&b, ")\n");
    }
    ok = ok && sbrules(&b, *a, p->reads, sbreads, 1, firmlinks);
    if (!ok) {
        *err = "a path holds a control character";
        return {};
    }

    // Hidden services: a socket by its path, as connect resolves it, a
    // name pattern in a folder, a port on localhost
    b32 any = 0;
    for (iz i = 0; i < p->sockets.len; i++) {
        BashGuardPath *s = &p->sockets[i];
        if (s->kind == GUARDP_TCP) {
            Int port = parseint(s->path);
            if (port.ok && port.val>0 && port.val<65536) {
                if (!any) {
                    print(&b, "(deny network-outbound");
                    any = 1;
                }
                print(&b, "\n  (remote tcp \"localhost:");
                print(&b, port.val);
                print(&b, "\")");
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
        BashGuardPath *s = &p->sockets[i];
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
        "(deny job-creation)\n"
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
