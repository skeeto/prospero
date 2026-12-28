// The engine's own git, in the sandbox
//
// Prospero runs git by itself: status and diff-index for the Changes
// pane (git.cpp), worktree add and remove, and what goes with them, for
// worktree sessions (worktree.cpp). git runs what the repository tells
// it to: hooks, its attributes' filters, an fsmonitor, a promisor
// remote's uploadpack. One of the agent's commands may have written
// that: all of it in a repository it made, whose config and hooks no
// guard held then, or a hook where core.hooksPath leads into the
// project. So this git runs as the agent's own does. Where a session's
// commands run sandboxed, the git run for it does, `prospero --sandbox`
// around it; where they don't, by the user's choice, neither does this;
// and where none may run (mode = required with no sandbox here, or a
// limit on their network that nothing can hold), this doesn't either.
//
// It may write less than they may: never the workspace, but
//
// - for status and diff-index, only where a clean filter keeps what it
//   makes of a file, LFS's and annex's stores in the git directory, and
//   where a partial clone keeps what git fetches as it needs it;
// - for a worktree, the folder of worktrees, but no other in it, and the
//   repository's git directory, but not git's control files there
//   (sandboxgit: config, hooks), nor what git wrote of those in the new
//   worktree's record, which is looked at once it is done (gitrecord);
// - and for both, the temporary folders, the session's scratch, the
//   repository's caches and [sandbox] writable, as commands may.
//
// Hooks and filters that keep to that work as before. The paths the user
// denied the session are denied to this git too.
//
// The engine makes the session's part of the guard as it asks (gitbox),
// into the request: from the session in memory, else from its log
// (ghostsession). The worker adds the run's own just before the run, by
// the paths as they are then (gitboxread, gitboxwork), and writes the
// guard file, its own to write again: STATE/tmp/git-PID.guard.
//
// Nor may the engine believe what a command could have written of where
// to work: a .git file that names another repository, or a link in
// place of .git or .prospero. Such a place is refused, unless it is in
// a folder that the user opened to commands (gitplace).
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    GITBOX_DEPTH = 8,     // submodules in submodules, and folders in their names
    GITBOX_DIRS  = 1024,  // folders looked at for submodules' stores
};

// How the git run for a session runs (gitrule).
struct GitRule {
    b32        on;     // in the sandbox
    Str        why;    // else not at all, and why
    i32        sb;     // SANDBOX_*
    i32        net;    // SBNET_*
    Slice<Str> allow;  // the real folders that a link may lead into
};

// The session that git runs for, sid: itself if it is in memory, else as
// its log has it, or for none (null), as a new one in cwd would be: then
// *ghost, for the caller to drop. Null if out of memory.
static Session *gitsession(Engine *e, Arena scratch, Str sid, Str cwd, b32 *ghost)
{
    Session *s = sid.len ? findsession(e, sid) : 0;
    *ghost = !s;
    return s ? s : ghostsession(e, scratch, sid, cwd);
}

// How session s's git runs: as its commands do in its shell. While its
// worktree is made it has none yet, but will have its parent's, or that
// of [tools] shell (buildprefix).
static GitRule gitrule(Session *s, Arena *a, Arena scratch)
{
    Engine *e = s->e;
    GitRule r = {};
    upfresh(s, scratch);
    Shell had = s->te.shell;
    if (!had.path.len) {
        s->te.shell = s->shellfrom.path.len ? s->shellfrom
                                            : defaultshell(e, a, scratch, s->te.windows, 0);
    }
    Shell *sh  = &s->te.shell;
    Str    net = shellunheld(e, s, &scratch, sh);
    r.sb  = sandboxbackend(e, s);
    r.net = shellnet(e, s, sh);
    r.on  = !net.len && r.sb!=SANDBOX_OFF && e->te.self.len &&
            !shellboxless(e, s, r.sb, sh).len;
    if (net.len) {
        r.why = concat(a, "git is not run here, as commands are not: their network is "
                          "limited, and ", net);
    } else if (!r.on && sandboxmode(e, s)==SBMODE_REQUIRED) {
        r.why = concat(a, "git is not run here, as commands are not: [sandbox] mode = "
                          "required, and ", shellnobox(e, s, &scratch, sh));
    }
    s->te.shell = had;

    // The folders that the user opened to commands beside the project:
    // the configuration's, and the session's own and its write grants
    Slice<WsRoot>      ws   = wsroots(s, &scratch);
    Slice<SbGuardPath> more = sandboxwritable(e, &scratch);
    for (iz i = 0; r.on && i < ws.len; i++) {
        if (ws[i].why=="session" || ws[i].why=="config") {
            Str real = sbreal(e, &scratch, ws[i].path);
            r.allow = real.len ? push(a, r.allow, clone(a, real)) : r.allow;
        }
    }
    for (iz i = 0; r.on && i < s->grants.len; i++) {
        Grant *g = &s->grants[i];
        if (g->write && grantispath(*g)) {
            Str real = sbreal(e, &scratch, g->path);
            r.allow = real.len ? push(a, r.allow, clone(a, real)) : r.allow;
        }
    }
    for (iz i = 0; r.on && i < more.len; i++) {
        r.allow = push(a, r.allow, clone(a, more[i].path));
    }
    return r;
}

// The same for session sid, in memory or not, or for none in cwd.
static GitRule gitruleof(Engine *e, Arena *a, Arena scratch, Str sid, Str cwd)
{
    GitRule  r     = {};
    b32      ghost = 0;
    Session *s     = gitsession(e, scratch, sid, cwd, &ghost);
    if (!s) {
        r.why = "out of memory";
        return r;
    }
    r = gitrule(s, a, scratch);
    if (ghost) {
        dropsession(e, s);
    }
    return r;
}

// The guard of the git run for session s, but for what is the run's own:
// the session's workspace to read alone, which matters where it lies in
// the state directory or in a folder denied, the denies, and the rest as
// for its commands in Build. In Bypass too: what the user lets the agent
// do is not what a repository may.
static SbGuard gitguard(Session *s, Arena *a, i32 sb)
{
    Engine *e  = s->e;
    SbGuard bg = {};
    bg.mode    = GUARD_BUILD;
    bg.g       = s->guard;
    bg.g.holes = {};
    for (iz i = 0; i < s->guard.holes.len; i++) {
        if (s->guard.holes[i].deny) {
            bg.g.holes = push(a, bg.g.holes, s->guard.holes[i]);
        }
    }
    guardheld(s, a, &bg);
    sandboxsystem(s, a, &bg, sb);
    if (!bg.peers.len) {
        Str base = os_scratchdir(e->os, a);
        bg.peers = base.len ? sbreal(e, a, base) : Str{};
    }
    Slice<GuardRoot> roots = {};
    for (iz i = 0; i < bg.g.roots.len; i++) {
        GuardRoot r = bg.g.roots[i];
        r.read = 1;
        roots  = push(a, roots, r);
    }
    for (iz i = 0; i < bg.temps.len; i++) {
        GuardRoot r = {};
        r.lex    = bg.temps[i];
        r.real   = bg.temps[i];
        r.hidden = 1;
        roots    = push(a, roots, r);
    }
    bg.g.roots = roots;
    return bg;
}

// How the git run for session sid, or for none (null) in the folder cwd,
// is to run, as JSON for the worker's request, in a: null without the
// sandbox, {why} if not at all, else {self, net, allow, guard}.
static Str gitbox(Engine *e, Arena *a, Arena scratch, Str sid, Str cwd)
{
    b32      ghost = 0;
    Session *s     = gitsession(e, scratch, sid, cwd, &ghost);
    if (!s) {
        return "{\"why\":\"out of memory\"}";
    }
    Arena   keep = carve(&scratch, 1<<20);
    GitRule r    = gitrule(s, &keep, scratch);
    Str     data = {};
    if (r.on) {
        SbGuard bg = gitguard(s, &scratch, r.sb);
        data = base64(&scratch, sbguardencode(&scratch, &bg));
    }
    Buf     b(a, 1024 + r.why.len + data.len);
    JsonOut w = {&b};
    if (!r.on && !r.why.len) {
        print(&b, "null");
    } else {
        putobject(&w);
        if (r.why.len) {
            putstrkey(&w, "why", r.why);
        } else {
            putstrkey(&w, "self", e->te.self);
            putintkey(&w, "net", r.net);
            putkey(&w, "allow");
            putarray(&w);
            for (iz i = 0; i < r.allow.len; i++) {
                putstr(&w, r.allow[i]);
            }
            putend(&w);
            putstrkey(&w, "guard", data);
        }
        putend(&w);
    }
    if (ghost) {
        dropsession(e, s);
    }
    return finish(&b);
}


// The worker's side

struct GitBox {
    b32        on;     // the run is sandboxed
    Str        why;    // else why git may not run at all, if it may not
    b32        broke;  // the sandbox did not start for a run
    Str        self;   // this program, which confines it
    i32        net;    // SBNET_*
    Slice<Str> allow;  // the real folders that a link may lead into
    SbGuard    bg;     // the session's part of the guard
    Str        guard;  // the guard file
    Str        state;  // where bwrap's host leaves its mark (shpending)
    Slice<Str> keep;   // git's control files that the backend may not hold
    Slice<u64> sums;   // and what they held before the job (gitboxloose)
};

static GitBox gitboxparse(Arena *a, Json *j, Str errpath)
{
    GitBox b = {};
    b.why = jsonstr(jsonget(j, "why"));
    if (j->type!=JSON_OBJECT || b.why.len) {
        return b;
    }
    b.on   = 1;
    b.self = jsonstr(jsonget(j, "self"));
    b.net  = (i32)jsonint(jsonget(j, "net"), SBNET_NONE);
    for (Json *k = jsonget(j, "allow")->child; k; k = k->next) {
        b.allow = push(a, b.allow, jsonstr(k));
    }
    // One that cannot be read stays unusable: written again, no host
    // takes it, and git does not run
    Unbase64 u = unbase64(a, jsonstr(jsonget(j, "guard")));
    b.bg = u.ok ? sbguarddecode(a, u.data) : SbGuard{};
    Str stem = endswith(errpath, ".err") ? cuttail(errpath, 4) : errpath;
    b.guard = concat(a, stem, ".guard");
    b.state = concat(a, stem, ".state");
    return b;
}

static Str gitboxwrite(Os *os, Arena scratch, GitBox *b, SbGuard *bg)
{
    Str data = b->bg.ok ? sbguardencode(&scratch, bg) : Str{};
    return data.len && os_write(os, scratch, b->guard, data)
           ? Str{} : Str("cannot write the guard that git runs under");
}

static b32 gitallowed(Slice<Str> allow, Str real, b32 win)
{
    for (iz i = 0; i < allow.len; i++) {
        if (within(allow[i], real, win)) {
            return 1;
        }
    }
    return 0;
}

// Where a link leads that nothing allows.
static Str gitstray(Arena *a, Str path, Str real)
{
    Buf b(a, 256 + path.len + real.len);
    print(&b, path);
    print(&b, " leads through a link to ");
    print(&b, real);
    print(&b, ", where commands may not write: to allow it, add that folder to "
              "[guard] roots or [sandbox] writable");
    return finish(&b);
}

// The folder of the worktrees of the repository whose main checkout is
// main, for real: MAIN/.prospero/worktrees, there or not. A command can
// put a link in its place, or in .prospero's, so it must lie in the
// checkout, though not in its .git, or where commands may write anyway.
// Null, and why, if not. All in a.
static Str gittrees(Os *os, Arena *a, Str main, Slice<Str> allow, Str *why)
{
    b32 win  = HOST_WINDOWS;
    Str top  = sbreal(os, a, main);
    Str dir  = join(a, top, ".prospero/worktrees");
    Str real = sbreal(os, a, dir);
    b32 in   = within(top, real, win) && !within(join(a, top, ".git"), real, win);
    if (!in && !gitallowed(allow, real, win)) {
        *why = gitstray(a, dir, real);
        return {};
    }
    return real;
}

// The git directory of the repository whose main checkout is main, for
// real: MAIN/.git, a folder in its own place, or where commands may
// write anyway. Null, and why, if not. All in a.
static Str gitmaindir(Os *os, Arena *a, Str main, Slice<Str> allow, Str *why)
{
    Str top  = sbreal(os, a, main);
    Str git  = join(a, top, ".git");
    Str real = sbreal(os, a, git);
    if (os_stat(os, *a, git).type != STAT_DIR) {
        *why = concat(a, main, " has no git directory of its own");
        return {};
    } else if (sandboxcommon(os, a, top)!=git && !gitallowed(allow, real, HOST_WINDOWS)) {
        *why = gitstray(a, git, real);
        return {};
    }
    return real;
}

// Whether a worktree may be made for a checkout, root, in the repository
// whose main checkout its .git names, main: null, or why not, in a.
static Str gitplace(Os *os, Arena *a, Arena scratch, Str root, Str main, Slice<Str> allow)
{
    b32 win = HOST_WINDOWS;
    Str why = {};
    Str git = gitmaindir(os, &scratch, main, allow, &why);
    if (!why.len) {
        gittrees(os, &scratch, main, allow, &why);
    }
    if (why.len) {
        return clone(a, why);
    }
    Str top    = sbreal(os, &scratch, root);
    Str mine   = sbreal(os, &scratch, main);
    Str common = sandboxcommon(os, &scratch, top);
    b32 own    = win ? equalfold(top, mine) : top==mine;
    b32 known  = common.len && (win ? equalfold(common, git) : common==git);
    if (!own && !known) {
        Buf b(a, 256 + top.len + mine.len);
        print(&b, "the .git file in ");
        print(&b, top);
        print(&b, " names the repository in ");
        print(&b, mine);
        print(&b, ", which has no such worktree on record: if you moved the folder, "
                  "run git worktree repair in it");
        return finish(&b);
    }
    return {};
}

// Whether a git directory is a partial clone's, whose missing objects
// git fetches as it needs them: a pack that came so is marked.
static b32 gitpartial(Os *os, Arena scratch, Str dir)
{
    Str packs = join(&scratch, dir, "objects/pack");
    for (Dirent *d = os_list(os, &scratch, packs); d; d = d->next) {
        if (endswith(d->name, ".promisor")) {
            return 1;
        }
    }
    return 0;
}

// What git that only reads may write in a git directory, dir: the stores
// of large files, LFS's and annex's, which their clean filters write
// even to look at a file, a partial clone's objects, and those of its
// submodules. Only what is there, in its own place. Below modules/, a
// folder may be a part of a submodule's name.
static void gitstores(Os *os, Arena *a, SbGuard *bg, Str dir, i32 depth, i32 *left)
{
    static Str const names[] = {"lfs", "annex", "objects"};
    Str head = join(a, dir, "HEAD");
    b32 repo = !depth || os_stat(os, *a, head).type==STAT_FILE;
    for (i32 i = 0; repo && i<countof(names); i++) {
        Str name  = names[i];
        Str store = join(a, dir, name);
        if (os_stat(os, *a, store).type==STAT_DIR && sbreal(os, a, store)==store &&
                (name!="objects" || gitpartial(os, *a, dir))) {
            bg->gitdirs = push(a, bg->gitdirs, store);
        }
    }
    Str in = repo ? join(a, dir, "modules") : dir;
    if (depth>=GITBOX_DEPTH || sbreal(os, a, in)!=in) {
        return;
    }
    for (Dirent *d = os_list(os, a, in); d && *left>0; d = d->next) {
        if (d->isdir) {
            --*left;
            gitstores(os, a, bg, join(a, in, d->name), depth+1, left);
        }
    }
}

// Make LFS's store in the git directory that root's checkout uses, if
// there is none: LFS makes it at its first use, which git that only
// reads may not. Whether it did.
static b32 gitstoremake(Os *os, Arena scratch, Str root)
{
    Str common = sandboxcommon(os, &scratch, sbreal(os, &scratch, root));
    Str store  = common.len ? join(&scratch, common, "lfs") : Str{};
    return store.len && os_stat(os, scratch, store).type==STAT_MISSING &&
           os_mkdirs(os, scratch, store);
}

// The guard for git that only reads, in root, a checkout's top: written,
// or why not, in a. *skip gets pathspecs that leave out what the user
// denies of it, which git could not read, and would call deleted, or
// changed.
static Str gitboxread(Os *os, Arena *a, Arena scratch, GitBox *b, Str root,
                      Slice<Str> *skip)
{
    b32       win = HOST_WINDOWS;
    SbGuard   bg  = b->bg;
    Str       lex = normpath(&scratch, root, ".", win);
    Str       top = sbreal(os, &scratch, root);
    GuardPath gp  = guardpath(os, &scratch, &bg.g, top, 1);
    if (gp.deny.data) {
        return concat(a, gp.deny, ", which holds the repository, is denied to this "
                                  "session in the Permissions pane");
    }
    for (iz i = 0; i < bg.g.holes.len; i++) {
        GuardRoot *h  = &bg.g.holes[i];
        Str        in = within(top, h->real, win) ? cuthead(h->real, top.len) :
                        within(lex, h->lex, win)  ? cuthead(h->lex, lex.len)  : Str{};
        for (; in.len && in[0]=='/'; in = cuthead(in, 1)) {}
        if (h->deny && in.len) {
            *skip = push(a, *skip, concat(a, win ? Str(":(top,exclude,literal,icase)")
                                                 : Str(":(top,exclude,literal)"), in));
        }
    }
    sandboxgit(os, &scratch, &bg, root, {});
    bg.gitdirs = {};
    Str common = sandboxcommon(os, &scratch, top);
    if (common.len) {
        i32 left = GITBOX_DIRS;
        gitstores(os, &scratch, &bg, common, 0, &left);
    }
    bg.cachedir = sandboxcachedir(os, &scratch, root, bg.statereal, 0);
    bg.g.cwd    = lex;
    return gitboxwrite(os, scratch, b, &bg);
}

// What a job changed of git's control files, which the Linux backends may
// leave to be changed (shgitsnap), for a note, in a, else null.
static Str gitboxloose(Os *os, Arena *a, Arena scratch, GitBox *b)
{
    Buf n(a, 256);
    for (iz i = 0; i < b->keep.len; i++) {
        if (shgitsum(os, scratch, b->keep[i]) != b->sums[i]) {
            print(&n, n.len ? Str(", ") : Str("A hook or filter of the repository's "
                                              "changed "));
            print(&n, b->keep[i]);
        }
    }
    if (n.len) {
        print(&n, ", which git runs outside any sandbox and this system's cannot hold: "
                  "look at it before running git.");
    }
    return finish(&n);
}

// Look at the record of a worktree that git just made, at path, for the
// main checkout, main, as a hook or a filter could write it: git runs
// what its configuration names, and that of the repository its commondir
// names. Null if it leads to main's, else why the worktree is of no use,
// in a. Configuration there that main's worktree does not have is taken
// back, with a note.
static Str gitrecord(Os *os, Arena *a, Arena scratch, GitBox *b, Str main, Str path, Str *note)
{
    Str why = {};
    Str git = gitmaindir(os, &scratch, main, b->allow, &why);
    Str top = sbreal(os, &scratch, path);
    if (why.len) {
        return clone(a, why);
    } else if (sandboxcommon(os, &scratch, top) != git) {
        return concat(a, concat(a, "what git keeps of the worktree ", path),
                      " does not lead back to its repository, as if a hook or filter had "
                      "changed it: remove the worktree, and look at what git ran");
    }
    Str  rec  = sbreal(os, &scratch, gitdirat(os, &scratch, top, HOST_WINDOWS));
    Str  mine = join(&scratch, rec, "config.worktree");
    Read is   = os_read(os, &scratch, mine, 1<<20);
    Read was  = os_read(os, &scratch, join(&scratch, git, "config.worktree"), 1<<20);
    if (is.err==READ_NOTFOUND || (!is.err && !was.err && is.data==was.data)) {
        return {};
    }
    // git leaves out of its copy what tells of main's own place, so a
    // copy without that is left as it is
    b32 own = !was.err && (contains(was.data, "bare") || contains(was.data, "worktree"));
    if (!own) {
        os_remove(os, scratch, mine);
        if (!was.err) {
            os_write(os, scratch, mine, was.data);
        }
    }
    Buf n(a, 512 + mine.len);
    print(&n, own ? Str("The new worktree has git configuration of its own, ")
                  : Str("A hook or filter of the repository's gave the new worktree git "
                        "configuration of its own, "));
    print(&n, mine);
    print(&n, own ? Str(", which git runs programs by, outside any sandbox: look at it "
                        "before running git there.")
                  : Str(", which was taken back: git runs programs by it, outside any "
                        "sandbox."));
    *note = finish(&n);
    return {};
}

// The guard for git that makes or removes the worktree at path, in the
// main checkout, main: written, or why not, in a. What is denied of the
// worktree itself is git's to write, as it is in the commits anyway.
static Str gitboxwork(Os *os, Arena *a, Arena scratch, GitBox *b, Str main, Str path)
{
    b32     win  = HOST_WINDOWS;
    Str     why  = {};
    Str     git  = gitmaindir(os, &scratch, main, b->allow, &why);
    Str     dir  = why.len ? Str{} : gittrees(os, &scratch, main, b->allow, &why);
    if (why.len) {
        return clone(a, why);
    }
    SbGuard bg   = b->bg;
    Str     lex  = normpath(&scratch, path, ".", win);
    Str     name = basename(lex);
    Str     mine = join(&scratch, dir, name);

    // On macOS a rule holds for what isn't there yet, so the worktree alone
    // is enough, with none for each of the others, which cost time. Else
    // it is their folder, where git makes it and takes it away
    b32       byname = bg.sandbox == SANDBOX_SEATBELT;
    GuardRoot r      = {};
    r.lex  = byname ? mine : dir;
    r.real = r.lex;
    r.goes = byname;  // git's to take away
    bg.g.roots = push(&scratch, bg.g.roots, r);
    bg.g.holes = {};
    for (iz i = 0; i < b->bg.g.holes.len; i++) {
        GuardRoot h = b->bg.g.holes[i];
        if (!within(mine, h.real, win) && !within(lex, h.lex, win)) {
            bg.g.holes = push(&scratch, bg.g.holes, h);
        }
    }
    for (Dirent *d = byname ? 0 : os_list(os, &scratch, dir); d; d = d->next) {
        if (d->isdir && !(win ? equalfold(d->name, name) : d->name==name)) {
            GuardRoot h = {};
            h.lex  = join(&scratch, dir, d->name);
            h.real = h.lex;
            bg.g.holes = push(&scratch, bg.g.holes, h);  // another session's
        }
    }
    sandboxgit(os, &scratch, &bg, main, {}, path);
    bg.gitdirs = {};
    bg.gitdirs = push(&scratch, bg.gitdirs, git);
    bg.cachedir = sandboxcachedir(os, &scratch, main, bg.statereal, 0);
    bg.g.cwd    = normpath(&scratch, main, ".", win);

    b->keep = {};
    b->sums = {};
    b32 loose = bg.sandbox==SANDBOX_BWRAP || bg.sandbox==SANDBOX_LANDLOCK;
    for (iz i = 0; loose && i < bg.gitkeep.len; i++) {
        Str path = clone(a, bg.gitkeep[i].path);
        b->keep = push(a, b->keep, path);
        b->sums = push(a, b->sums, shgitsum(os, scratch, path));
    }
    return gitboxwrite(os, scratch, b, &bg);
}

// Put the sandbox around a run of git, as sessioncmd does around a
// command: what steers the loader goes past this program, which starts
// unconfined. On Windows git's ssh is Windows' own, as Git's cannot
// start there.
static void gitboxspawn(Os *os, Arena *a, GitBox *b, Spawn *sp, b32 gently)
{
    if (HOST_WINDOWS) {
        Str ssh = winssh(a, sp->env);
        if (ssh.len && os_stat(os, *a, ssh).type==STAT_FILE) {
            sp->env = sandboxsshenv(a, sp->env, ssh);
        }
        sp->wrap      = sandboxargv(a, b->self, b->guard, {}, {}, {}, b->net);
        sp->stopevent = gently;
        return;
    }
    Slice<Str> keep   = {};
    Slice<Str> loader = {};
    for (iz i = 0; i < sp->env.len; i++) {
        if (sandboxloader(cut(sp->env[i], '=').head)) {
            loader = push(a, loader, sp->env[i]);
        } else {
            keep = push(a, keep, sp->env[i]);
        }
    }
    Str state = b->bg.sandbox==SANDBOX_BWRAP ? b->state : Str{};
    if (state.len) {
        os_remove(os, *a, state);
    }
    sp->env  = keep;
    sp->argv = sandboxargv(a, b->self, b->guard, state, loader, sp->argv, b->net);
}

// Why a sandboxed run's sandbox did not start, so that git never ran, in
// a, else null: by the code it exited with, and its standard error.
static Str gitboxended(Os *os, Arena *a, Arena scratch, GitBox *b, i32 code, Str err)
{
    static Str const lead = "prospero: the sandbox did not start: ";
    Str why = {};
    if (b->bg.sandbox == SANDBOX_BWRAP) {
        Read rd = os_read(os, &scratch, b->state, 64);
        if (!rd.err && rd.data=="sandbox-pending") {
            Str said = trim(cut(err, '\n').head);
            why = said.len ? concat(a, "bubblewrap ended first: ", said)
                           : Str("bubblewrap ended first");
        }
        os_remove(os, scratch, b->state);
    }
    iz at = why.len || code!=126 ? -1 : find(err, lead);
    if (at >= 0) {
        why = trim(cut(cuthead(err, at+lead.len), '\n').head);
        iz hint = find(why, "; [sandbox] mode = off");
        why = hint>=0 ? takehead(why, hint) : why;
    }
    b->broke |= !!why.len;
    return why.len ? concat(a, "git was not run, as its sandbox did not start: ", why)
                   : Str{};
}
