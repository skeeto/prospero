// Guard: where the file tools may go
//
// A tool's path is resolved twice. Lexically: relative to the working
// directory, with "~" expanded and "." and ".." folded away. And for
// real: with symlinks resolved (os_realpath) as far as the path exists,
// then the missing rest appended. Both must lie within a workspace root:
// the working directory, any extra roots from the configuration, and for
// reads only, the session's own directory, where shell output is
// spilled. Hidden roots, which the agent is never told of nor hinted
// at, add the session's scratch directory, the system's temporary
// directories, and what the user allowed for good (guardgrant), which
// may be a directory not made yet, or a single file. A path inside
// lexically whose real path leaves is a symlink pointing out, and is
// reported as such.
//
// Prospero's own state directory is in no root, not even in one that
// holds it, as the home directory does (guardstate): a path there is
// asked about each time, but for the session's own folders in it, which
// are roots themselves.
//
// A path outside is not an error of the harness: it becomes a request
// for permission (an ask), which an attended session puts to the user
// and an unattended one denies at once. Either way a denial is a tool
// result the agent can act on, with a hint: the nearest path inside the
// workspace with the same trailing components, when one exists.
//
// Windows paths take either separator and compare without case. Drive
// letters, drive-relative paths ("C:x"), UNC paths, and the
// extended-length forms ("\\?\C:\", "\\?\UNC\") are understood. Win32
// drops trailing dots from names, and trailing spaces too from the last
// one; here both go from every name, and a name of nothing else drops
// out ("..." and ".. " are not parents). The tools then use the
// normalized path itself, which Win32 changes no further, so what was
// judged is what is opened. The normalized form uses '/' throughout and
// keeps the root: "/" on POSIX, "C:/" or "//server/share/" on Windows.
// Device paths ("\\.\x") keep a root of their own, outside any
// workspace.
//
// This is free and unencumbered software released into the public domain.

#ifdef _WIN32
enum { HOST_WINDOWS = 1 };
#else
enum { HOST_WINDOWS = 0 };
#endif

static b32 issep(u8 c, b32 win)
{
    return c=='/' || (win && c=='\\');
}

static b32 isdrive(Str p)  // "C:" and more
{
    return p.len>=2 && letter(p[0]) && p[1]==':';
}

// Length of the root of a path, 0 if relative: "/", "C:/", "//h/s/".
// On Windows, "\x" is rooted but has no root of its own: it takes the
// working directory's drive.
static iz pathroot(Str p, b32 win)
{
    if (!win) {
        return p.len && p[0]=='/';
    }
    if (p.len>=3 && isdrive(p) && issep(p[2], 1)) {
        return 3;
    }
    if (p.len>=2 && issep(p[0], 1) && issep(p[1], 1)) {
        iz i = 2;
        for (i32 parts = 0; parts < 2; parts++) {
            for (; i<p.len && !issep(p[i], 1); i++) {}
            i += i < p.len;
        }
        return i;
    }
    return 0;
}

// The Win32 form of an extended-length path: "\\?\C:\x" is "C:\x" and
// "\\?\UNC\h\s" is "\\h\s". Anything else after "\\?\" stays as it is.
// Repeated until nothing changes, so that the result never has another
// such prefix to strip.
static Str dosform(Arena *a, Str p)
{
    for (b32 own = 0;;) {
        if (p.len<4 || !issep(p[0], 1) || !issep(p[1], 1) || p[2]!='?' ||
                !issep(p[3], 1)) {
            return p;
        }
        Str rest = cuthead(p, 4);
        if (rest.len>=3 && isdrive(rest) && issep(rest[2], 1)) {
            p = rest;
        } else if (rest.len>=4 && equalfold(takehead(rest, 3), "UNC") &&
                   issep(rest[3], 1)) {
            // Copied once however many there are, "C/" becoming "//"
            p   = cuthead(own ? rest : clone(a, rest), 2);
            own = 1;
            p[0] = p[1] = '/';
        } else {
            return p;
        }
    }
}

// A path component as Win32 opens it: trailing dots and spaces dropped,
// except from "." and "..". The result may be empty.
static Str wincomp(Str c)
{
    if (c=="." || c=="..") {
        return c;
    }
    for (; c.len && (c[c.len-1]=='.' || c[c.len-1]==' '); c.len--) {}
    return c;
}

// Absolute, with "." and ".." folded and '/' separators. The working
// directory must be absolute. A ".." at the root stays at the root.
static Str normpath(Arena *a, Str cwd, Str path, b32 win)
{
    Str full = win ? dosform(a, path) : path;
    cwd = win ? dosform(a, cwd) : cwd;
    if (!pathroot(full, win)) {
        if (win && isdrive(full)) {
            // Drive-relative: the working directory if on that drive,
            // else the drive's root (other drives' directories are not
            // known here)
            Str rest  = cuthead(full, 2);
            iz  croot = pathroot(cwd, 1);
            if (croot==3 && equalfold(takehead(cwd, 2), takehead(full, 2))) {
                full = concat(a, concat(a, cwd, "/"), rest);
            } else {
                full = concat(a, concat(a, takehead(full, 2), "/"), rest);
            }
        } else if (win && full.len>=1 && issep(full[0], 1)) {
            // Rooted on the working directory's drive, if it has one: a
            // working directory from elsewhere (a log's) may not
            iz croot = pathroot(cwd, 1);
            full = croot ? concat(a, takehead(cwd, croot - 1), full) : full;
        } else {
            full = concat(a, concat(a, cwd, "/"), full);
        }
    }
    iz root = pathroot(full, win);

    Buf b(a, full.len + 2);
    for (iz i = 0; i < root; i++) {
        putbyte(&b, issep(full[i], win) ? '/' : full[i]);
    }
    if (win && root==3 && isdrive(full)) {
        b.data[0] = (u8)(full[0] & ~0x20);  // drive letters in upper case
    } else if (win && root>2 && b.data[root-1]!='/') {
        putbyte(&b, '/');  // "//h/s" as "//h/s/"
    }
    iz        broot = b.len;
    Slice<iz> kept  = {};  // length of b before each kept component
    for (iz i = root; i < full.len;) {
        iz j = i;
        for (; j<full.len && !issep(full[j], win); j++) {}
        Str comp = span(full.data+i, full.data+j);
        i = j + (j < full.len);
        if (win) {
            comp = wincomp(comp);
        }
        if (!comp.len || comp==".") {
            continue;
        } else if (comp == "..") {
            if (kept.len) {
                b.len = kept[kept.len-1];
                kept.len--;
            }
            continue;
        }
        kept = push(a, kept, b.len);
        if (b.len > broot) {
            putbyte(&b, '/');
        }
        print(&b, comp);
    }
    return finish(&b);
}

// Whether path is root itself or lies below it, both normalized.
static b32 within(Str root, Str path, b32 win)
{
    if (root.len > path.len) {
        return 0;
    }
    Str head = takehead(path, root.len);
    if (win ? !equalfold(head, root) : head!=root) {
        return 0;
    }
    return path.len==root.len || root[root.len-1]=='/' || path[root.len]=='/';
}

// Whether dir, absolute, is where a launcher leaves a process rather
// than a folder anyone works in (#90): the root, as the Dock and Finder
// leave it, or on Windows the Windows folder or below, sysroot (its
// %SystemRoot%), as the Start menu leaves it in System32.
static b32 launcherdir(Arena scratch, Str dir, Str sysroot, b32 win)
{
    if (!pathroot(dir, win)) {
        return 0;
    }
    Str d = normpath(&scratch, dir, dir, win);
    if (!win) {
        return d == "/";
    }
    if (!pathroot(sysroot, 1)) {
        return 0;
    }
    Str s = normpath(&scratch, sysroot, sysroot, 1);
    return pathroot(s, 1)<s.len && within(s, d, 1);  // never a whole drive
}

// "~" and "~/x" in the home directory, given one; anything else as is.
static Str expandhome(Arena *a, Str path, Str home, b32 win)
{
    if (!home.len || !path.len || path[0]!='~') {
        return path;
    }
    if (path.len==1 || issep(path[1], win)) {
        return concat(a, home, cuthead(path, 1));
    }
    return path;  // "~user" is a plain name
}

// A drive as MSYS2 and Git Bash print it, "/c/x" or "/c", or as Cygwin
// does, "/cygdrive/c/x", in Windows' form, "c:/x". Win32 would root
// these on the current drive instead, in a folder named c. Anything
// else, "/mnt/c" or "\c" among them, is as it is.
static Str msysdrive(Arena *a, Str path)
{
    Str p = startswith(path, "/cygdrive/") ? cuthead(path, 9) : path;
    if (p.len<2 || p[0]!='/' || !letter(p[1]) || (p.len>2 && p[2]!='/')) {
        return path;
    }
    Buf b(a, p.len + 2);
    putbyte(&b, p[1]);
    putbyte(&b, ':');
    print(&b, p.len>2 ? cuthead(p, 2) : Str("/"));
    return finish(&b);
}

// A Windows path past its "\\?\" and "\\.\" prefixes, either separator,
// with *dot set if any was "\\.\".
static Str winunprefix(Str p, b32 *dot)
{
    *dot = 0;
    while (p.len>=4 && issep(p[0], 1) && issep(p[1], 1) && (p[2]=='?' || p[2]=='.') &&
           issep(p[3], 1)) {
        *dot |= p[2] == '.';
        p = cuthead(p, 4);
    }
    return p;
}

// Whether a name is one Win32 opens as a device in any folder: CON,
// PRN, AUX, NUL, COM and LPT with a digit (or ¹²³), CONIN$ and CONOUT$,
// in any case, with any extension, trailing spaces ignored.
static b32 windevname(Str name)
{
    iz n = 0;
    for (; n<name.len && name[n]!='.'; n++) {}
    for (; n>0 && name[n-1]==' '; n--) {}
    Str base = takehead(name, n);
    if (equalfold(base, "CON") || equalfold(base, "PRN") || equalfold(base, "AUX") ||
            equalfold(base, "NUL") || equalfold(base, "CONIN$") ||
            equalfold(base, "CONOUT$")) {
        return 1;
    }
    if (base.len<4 || (!equalfold(takehead(base, 3), "COM") &&
                       !equalfold(takehead(base, 3), "LPT"))) {
        return 0;
    }
    Str num = cuthead(base, 3);
    return (num.len==1 && digit(num[0])) || num=="\xc2\xb9" || num=="\xc2\xb2" ||
           num=="\xc2\xb3";
}

// Whether opening a path on a Windows host (win) could reach a device
// rather than a file: the "\\.\" and "\??\" forms, "\\?\" but for a
// drive or UNC, a reserved name in any folder, or a ':' after the root
// (an alternate data stream). POSIX devices are left to os_stat, which
// sees them for what they are without opening them.
static b32 devicepath(Str path, b32 win)
{
    if (!win) {
        return 0;
    }
    if (path.len>=4 && issep(path[0], 1) && path[1]=='?' && path[2]=='?' &&
            issep(path[3], 1)) {
        return 1;  // NT's own namespace, which Win32 passes through
    }
    b32 dot = 0;
    Str p   = winunprefix(path, &dot);
    iz  root;
    if (dot) {
        return 1;
    } else if (p.len < path.len) {
        if (p.len>=3 && isdrive(p) && issep(p[2], 1)) {
            root = 3;
        } else if (p.len>=4 && equalfold(takehead(p, 3), "UNC") && issep(p[3], 1)) {
            root = 4;  // and past the host and share, "UNC\h\s\"
            for (i32 parts = 0; parts < 2; parts++) {
                for (; root<p.len && !issep(p[root], 1); root++) {}
                root += root < p.len;
            }
        } else {
            return 1;
        }
    } else {
        root = pathroot(p, 1);
        root = !root && isdrive(p) ? 2 : root;
    }
    for (iz i = root; i < p.len;) {
        iz j = i;
        for (; j<p.len && !issep(p[j], 1); j++) {}
        Str name = span(p.data+i, p.data+j);
        for (iz k = 0; k < name.len; k++) {
            if (name[k] == ':') {
                return 1;
            }
        }
        if (windevname(name)) {
            return 1;
        }
        i = j + 1;
    }
    return 0;
}

// Whether a path on a Windows host (win) may reach over the network: a
// UNC path, "\\h\s" or "\\?\UNC\h\s", but for WSL's own,
// "\\wsl.localhost\" and "\\wsl$\", and any prefixed path but a
// drive's, since the device namespace reaches the network too
// ("\\?\GLOBALROOT\Device\Mup\h\s"). Opening one may send the
// user's credentials (NTLM) to the host named. POSIX paths never are:
// network mounts look like any other folder.
static b32 netpath(Str path, b32 win)
{
    if (!win) {
        return 0;
    }
    b32 dot = 0;
    b32 nt  = path.len>=4 && issep(path[0], 1) && path[1]=='?' && path[2]=='?' &&
              issep(path[3], 1);
    Str p   = nt ? cuthead(path, 4) : winunprefix(path, &dot);
    if (p.len < path.len) {
        if (isdrive(p) && (p.len==2 || issep(p[2], 1))) {
            return 0;
        } else if (p.len<4 || !equalfold(takehead(p, 3), "UNC") || !issep(p[3], 1)) {
            return 1;
        }
        p = cuthead(p, 4);
    } else if (p.len>=2 && issep(p[0], 1) && issep(p[1], 1)) {
        p = cuthead(p, 2);
    } else {
        return 0;
    }
    iz i = 0;
    for (; i<p.len && !issep(p[i], 1); i++) {}
    Str host = takehead(p, i);
    return !equalfold(host, "wsl.localhost") && !equalfold(host, "wsl$");
}

// The drive letter a Windows path is on, in upper case, by its "C:"
// with or without a "\\?\", "\\.\" or "\??\" before it, else 0: UNC
// paths, the device namespace's others, and relative paths name none.
static u8 windriveof(Str path)
{
    b32 dot = 0;
    b32 nt  = path.len>=4 && issep(path[0], 1) && path[1]=='?' && path[2]=='?' &&
              issep(path[3], 1);
    Str p   = nt ? cuthead(path, 4) : winunprefix(path, &dot);
    if (!isdrive(p) || (p.len>2 && !issep(p[2], 1))) {
        return 0;
    }
    return (u8)(p[0] & ~0x20);
}

// What a Windows drive is, by its DOS device's target as QueryDosDeviceW
// gives it for "X:", which only looks up the name and touches nothing
// on the drive: far, a network redirector's, when the target is under
// "\Device\Mup\" or has a component starting with ';', as a mapped
// drive's has ("\Device\LanmanRedirector\;Z:000...\host\share", and
// WebDAV's, RDP's and VirtualBox's alike), or names a UNC path
// ("\??\UNC\"); a subst onto another drive ("\??\C:\work"), whose own
// target the caller asks for once in turn; else local, a volume or an
// optical or floppy drive ("\Device\HarddiskVolume3", "\Device\CdRom0"),
// for GetDriveTypeW to tell apart.
enum : i32 {
    DOSDRIVE_LOCAL,
    DOSDRIVE_FAR,
    DOSDRIVE_SUBST,  // onto the drive DosDrive.onto
};

struct DosDrive {
    i32 kind;
    u8  onto;  // DOSDRIVE_SUBST's drive letter, in upper case
};

static DosDrive dosdrive(Str target)
{
    DosDrive r = {DOSDRIVE_LOCAL, 0};
    Str      t = target;
    if (t.len>=4 && t[0]=='\\' && t[1]=='?' && t[2]=='?' && t[3]=='\\') {
        t = cuthead(t, 4);
        if (t.len>=11 && equalfold(takehead(t, 11), "GLOBALROOT\\")) {
            t = cuthead(t, 10);  // the NT path it names, "\Device\..."
        } else if (t.len>=4 && equalfold(takehead(t, 4), "UNC\\")) {
            r.kind = DOSDRIVE_FAR;
            return r;
        } else if (isdrive(t) && (t.len==2 || t[2]=='\\')) {
            r.kind = DOSDRIVE_SUBST;
            r.onto = (u8)(t[0] & ~0x20);
            return r;
        }
    }
    if ((t.len>=12 && equalfold(takehead(t, 12), "\\Device\\Mup\\")) ||
            equalfold(t, "\\Device\\Mup")) {
        r.kind = DOSDRIVE_FAR;
        return r;
    }
    for (iz i = 0; i+1 < t.len; i++) {
        if (t[i]=='\\' && t[i+1]==';') {
            r.kind = DOSDRIVE_FAR;
            return r;
        }
    }
    return r;
}

// Whether path begins with dir, a whole folder's path without a slash at
// its end: byte for byte, but on Windows (win) in any case, with either
// separator.
static b32 headdir(Str path, Str dir, b32 win)
{
    if (path.len < dir.len) {
        return 0;
    }
    for (iz i = 0; i < dir.len; i++) {
        u8  x    = path[i];
        u8  y    = dir[i];
        b32 same = win ? (issep(x, 1) && issep(y, 1)) || equalfold({&x, 1}, {&y, 1}) : x==y;
        if (!same) {
            return 0;
        }
    }
    return path.len==dir.len || issep(path[dir.len], win);
}

// A path below dir, a session's folder, relative to it, else as it is.
// On Windows, as dir's drive or "\\" tells, the folder is recorded with
// backslashes, while the engine names files with slashes.
static Str belowdir(Str dir, Str path)
{
    b32 win = isdrive(dir) || startswith(dir, "\\\\");
    return dir.len && path.len>dir.len+1 && headdir(path, dir, win)
         ? cuthead(path, dir.len+1) : path;
}

// The other way: a path in the home directory as "~" or "~/x", else as
// it is. A home with a drive (C:) is a Windows path, compared without
// case, its separators either. The path keeps its own separators.
static Str tildeform(Arena *a, Str path, Str home)
{
    b32 win  = home.len>=2 && home[1]==':';
    iz  root = pathroot(home, win);
    for (; home.len>root && issep(home[home.len-1], win); home.len--) {}
    if (!root || root==home.len) {
        return path;  // no home, or a root: the whole file system
    }
    if (!headdir(path, home, win)) {
        return path;
    }
    return concat(a, "~", cuthead(path, home.len));
}

// The real path of a normalized one: symlinks resolved through the
// deepest ancestor that exists, then the missing rest appended. Null if
// not even the root resolves. The deepest few ancestors are tried one
// by one, since the answer is usually among them, and then the rest by
// binary search, as an ancestor resolves only if its own ancestors do:
// however deep a path the agent makes up, the lookups stay few.
static Str realpathof(Os *os, Arena *a, Str path, b32 win)
{
    // Where each ancestor ends, from the root down to the path itself
    iz        root = pathroot(path, win);
    Slice<iz> ends = {};
    ends = push(a, ends, root);
    for (iz i = root; i < path.len; i++) {
        if (path[i] == '/') {
            ends = push(a, ends, i);
        }
    }
    if (path.len > root) {
        ends = push(a, ends, path.len);
    }

    Str real = {};
    iz  lo   = -1;        // ends[lo] resolves
    iz  hi   = ends.len;  // ends[hi] does not
    for (i32 n = 0; n<8 && hi-lo>1; n++) {
        Str r = os_realpath(os, a, takehead(path, ends[hi-1]));
        if (r.data) {
            lo   = hi - 1;
            real = r;
        } else {
            hi--;
        }
    }
    while (hi-lo > 1) {
        iz  mid = lo + (hi-lo)/2;
        Str r   = os_realpath(os, a, takehead(path, ends[mid]));
        if (r.data) {
            lo   = mid;
            real = r;
        } else {
            hi = mid;
        }
    }
    if (lo < 0) {
        return {};
    }
    Str rest = cuthead(path, ends[lo]);
    if (rest.len && !issep(rest[0], win) && real.len &&
            !issep(real[real.len-1], win)) {
        real = concat(a, real, "/");
    }
    return normpath(a, takehead(path, root), concat(a, real, rest), win);
}

// The real path of a folder that Prospero made for a session, two names
// down from one that is not only its own: PLACE/prospero-UID/SID, or
// STATE/work/SID. Null if a link has taken the place of either, as a
// command may put there, and which would open where it leads.
static Str ownreal(Os *os, Arena *a, Str lex, b32 win)
{
    Str top  = normpath(a, lex, "../..", win);
    Str at   = realpathof(os, a, top, win);
    Str real = realpathof(os, a, lex, win);
    if (!at.data || !real.data) {
        return {};
    }
    Str own = normpath(a, at, concat(a, "./", cuthead(lex, top.len)), win);
    return (win ? equalfold(own, real) : own==real) ? real : Str{};
}

struct GuardRoot {
    Str lex;     // normalized
    Str real;    // its real path, normalized
    b32 read;    // only for reads
    b32 hidden;  // never named to the agent, nor hinted at: the system's
                 // temporary directories, and grants from the user
    b32 deny;    // a hole the user made (a deny, the Permissions pane)
    b32 state;   // a hole that is Prospero's state directory (guardstate)
    b32 goes;    // the run may take it away too: a worktree (gitboxwork)
};

// The workspace of one session.
struct Guard {
    Slice<GuardRoot> roots;
    Slice<GuardRoot> holes;  // carved out of the roots holding them: the
                             // worktrees of a repository (worktree.cpp),
                             // the state directory (guardstate), and the
                             // user's denies (guarddeny)
    Str              cwd;    // normalized
    Str              home;   // for "~", empty if unknown
    b32              win;
};

enum : i32 {
    ROOT_READ    = 1<<0,  // only for reads
    ROOT_HIDDEN  = 1<<1,  // GuardRoot hidden
    ROOT_MISSING = 1<<2,  // kept though it does not exist (yet)
    ROOT_OWN     = 1<<3,  // likewise, one that Prospero made (ownreal)
};

// Add a root, as a path relative to the working directory or absolute.
// A root that does not exist is ignored, unless ROOT_MISSING keeps it,
// with the real path of its deepest existing ancestor (realpathof): a
// directory the user allowed before it was made, or a file to be. With
// real, one that led there when the user allowed it, wherever it does now.
static void guardadd(Os *os, Arena *perm, Guard *g, Str path, i32 flags, Str real = {})
{
    if (!path.len || cut(path, 0).ok) {
        return;
    }
    GuardRoot r = {};
    r.lex    = normpath(perm, g->cwd, expandhome(perm, path, g->home, g->win), g->win);
    r.read   = !!(flags & ROOT_READ);
    r.hidden = !!(flags & ROOT_HIDDEN);
    if (real.len) {
        r.real = normpath(perm, r.lex, real, g->win);
    } else if (flags & ROOT_OWN) {
        r.real = ownreal(os, perm, r.lex, g->win);
    } else if (flags & ROOT_MISSING) {
        r.real = realpathof(os, perm, r.lex, g->win);
    } else {
        r.real = os_realpath(os, perm, r.lex);
        r.real = r.real.data ? normpath(perm, r.lex, r.real, g->win) : Str{};
    }
    if (r.real.data) {
        g->roots = push(perm, g->roots, r);
    }
}

// A directory carved out of whichever roots hold it, but not out of one
// inside it (a grant there): its files are asked about as outside.
static void guardhole(Os *os, Arena *perm, Guard *g, Str path)
{
    GuardRoot h = {};
    h.lex  = normpath(perm, g->cwd, path, g->win);
    h.real = realpathof(os, perm, h.lex, g->win);
    h.real = h.real.data ? h.real : h.lex;
    g->holes = push(perm, g->holes, h);
}

// A path the user keeps the file tools out of (a deny): a hole, which
// also judges what lies under it outside the roots (guarddenyof).
static void guarddeny(Os *os, Arena *perm, Guard *g, Str path)
{
    guardhole(os, perm, g, path);
    g->holes[g->holes.len-1].deny = 1;
}

// Prospero's state directory: its sessions' logs, approvals, credentials
// and caches. A hole even in a root that is that very folder, which also
// judges what lies under it outside the roots, as a deny does. What is a
// root inside it stays open: the session's own folders there, and what
// the user or a skill opened.
static void guardstate(Os *os, Arena *perm, Guard *g, Str path)
{
    guardhole(os, perm, g, path);
    g->holes[g->holes.len-1].state = 1;
}

// The user's deny that holds a path, by the lexical or real form of its
// paths and the roots', else null: the deepest deny the path lies in,
// unless a root inside that deny (a grant, opening a part again) holds
// the path too, for reads, or with read false for writes. With state,
// the state directory in place of a deny.
static Str guarddenyform(Guard *g, Str path, b32 read, b32 real, b32 state = 0)
{
    GuardRoot *d = 0;
    for (iz i = 0; i < g->holes.len; i++) {
        GuardRoot *h  = &g->holes[i];
        Str        at = real ? h->real : h->lex;
        if ((state ? h->state : h->deny) && within(at, path, g->win) &&
                (!d || at.len>(real ? d->real : d->lex).len)) {
            d = h;
        }
    }
    if (!d) {
        return {};
    }
    Str dat = real ? d->real : d->lex;
    for (iz i = 0; i < g->roots.len; i++) {
        GuardRoot *t  = &g->roots[i];
        Str        at = real ? t->real : t->lex;
        if ((!t->read || read) && within(dat, at, g->win) && !(at == dat) &&
                within(at, path, g->win)) {
            return {};
        }
    }
    return d->lex;
}

// Whether the guard has a deny of the user's.
static b32 guardhasdeny(Guard *g)
{
    for (iz i = 0; i < g->holes.len; i++) {
        if (g->holes[i].deny) {
            return 1;
        }
    }
    return 0;
}

// The user's deny that holds a path lexically, by either form of the
// denies and roots, or with state, the state directory if it does: for
// the many paths a search lists, which cost no look at the file system.
static Str guarddenylex(Guard *g, Str path, b32 state = 0)
{
    if (!state && !guardhasdeny(g)) {
        return {};
    }
    Str d = guarddenyform(g, path, 1, 0, state);
    return d.data ? d : guarddenyform(g, path, 1, 1, state);
}

// The state directory, if it lies strictly under path, or under its real
// path, else null: a program given that path, outside the sandbox, would
// be handed it too. Real may be null.
static Str guardstateunder(Guard *g, Str path, Str real)
{
    for (iz i = 0; i < g->holes.len; i++) {
        GuardRoot *h     = &g->holes[i];
        b32        under = (within(path, h->lex, g->win)  && !within(h->lex, path, g->win)) ||
                           (within(path, h->real, g->win) && !within(h->real, path, g->win)) ||
                           (real.data && within(real, h->real, g->win) &&
                            !within(h->real, real, g->win));
        if (h->state && under) {
            return h->lex;
        }
    }
    return {};
}

// The user's deny strictly under path, by the lexical or real form of
// each, or null: a directory named to a program hands it the whole
// subtree, which it walks with no regard for holes, as built-in grep
// has. A grant inside the deny opens nothing here, since the program
// reaches the rest of it too. A deny that is the path itself is not
// under it: the guard judges that one (GuardPath deny), asking each
// time. Real may be null. With any, a hole not the user's counts too:
// other sessions' worktrees, which the program would be handed as well.
// Never the state directory (guardstateunder).
static Str guarddenyunder(Guard *g, Str path, Str real, b32 any = 0)
{
    Str forms[2] = {path, real};
    for (iz i = 0; i < g->holes.len; i++) {
        GuardRoot *h = &g->holes[i];
        if (h->state || (!h->deny && !any)) {
            continue;
        }
        Str  at[2] = {h->lex, h->real};
        b32  same  = 0;
        b32  under = 0;
        for (i32 p = 0; p < 2; p++) {
            for (i32 d = 0; forms[p].data && d < 2; d++) {
                b32 in  = within(forms[p], at[d], g->win);
                b32 out = within(at[d], forms[p], g->win);
                same  |= in && out;
                under |= in && !out;
            }
        }
        if (under && !same) {
            return h->lex;
        }
    }
    return {};
}

// Whether path, or its real path, lies in a root not only for reads:
// the working directory, the extra roots, scratch, the temporary
// directories, and grants for writes. Holes are ignored: this asks
// where a write could land at all, for a program that must not be one
// the agent could have written. Real may be null.
static b32 guardwritable(Guard *g, Str path, Str real)
{
    for (iz i = 0; i < g->roots.len; i++) {
        GuardRoot *t = &g->roots[i];
        if (t->read) {
            continue;
        }
        if (within(t->lex, path, g->win) || within(t->real, path, g->win) ||
                (real.data && (within(t->real, real, g->win) ||
                               within(t->lex, real, g->win)))) {
            return 1;
        }
    }
    return 0;
}

// Whether a hole takes path out of root t: not out of one that is the
// hole itself, but for the state directory's.
static b32 guardholed(Guard *g, GuardRoot *t, Str real)
{
    for (iz i = 0; i < g->holes.len; i++) {
        GuardRoot *h = &g->holes[i];
        if (within(t->real, h->real, g->win) && (h->state || !(t->real == h->real)) &&
                within(h->real, real, g->win)) {
            return 1;
        }
    }
    return 0;
}

static void guardroot(Os *os, Arena *perm, Guard *g, Str path, b32 read)
{
    guardadd(os, perm, g, path, read ? ROOT_READ : 0);
}

// The workspace: the working directory (absolute), extra roots, and a
// directory open to reads (the session's own, or empty for none).
static Guard newguard(Os *os, Arena *perm, Str cwd, Str home, Slice<Str> extra,
                      Str readdir, b32 win)
{
    Guard g = {};
    g.win  = win;
    g.home = home;
    g.cwd  = normpath(perm, cwd, ".", win);
    guardroot(os, perm, &g, g.cwd, 0);
    for (iz i = 0; i < extra.len; i++) {
        guardroot(os, perm, &g, extra[i], 0);
    }
    guardroot(os, perm, &g, readdir, 1);
    return g;
}

// A tool's path argument, absolute and normalized: its links are not
// followed, so nothing is looked up.
static Str guardlex(Arena *a, Guard *g, Str path)
{
    path = g->win ? msysdrive(a, path) : path;
    return normpath(a, g->cwd, expandhome(a, path, g->home, g->win), g->win);
}

struct GuardPath {
    Str path;      // lexical: absolute and normalized, what the tool shows
    Str real;      // symlinks resolved, what it opens (guardreal): null
                   // where that is unknown, or was not looked for
    Str link;      // the path itself by its folder's real path, where it is
                   // a link and is what goes (guardlink), else null
    b32 inside;    // allowed without asking
    b32 diverged;  // inside lexically, but a symlink leads out
    b32 linkout;   // and it's link that is out, not real
    b32 holed;     // inside lexically, but in a hole (another session's)
    b32 config;    // Prospero's own configuration: asked about each time
    Str deny;      // the user's deny holding it, when not inside: asked
                   // about each time, never always, and refused in Bypass
    Str state;     // the state directory, if it holds it, likewise
    b32 holds;     // state is under the path, not the path in it: for one
                   // that a program is given whole
};

// What holds a path that is not allowed, by its real path, null where
// that is unknown or was not looked for: a deny of the user's, and the
// state directory, that one by its own name too where a link in it leads
// elsewhere.
static void guardkept(Guard *g, GuardPath *r, Str real, b32 read)
{
    Str at   = real.data ? real : r->path;
    b32 in   = 0;
    r->deny  = guarddenyform(g, at, read, 1);
    r->state = guarddenyform(g, at, read, 1, 1);
    for (iz i = 0; i < g->holes.len; i++) {
        in |= g->holes[i].state && within(g->holes[i].real, at, g->win);
    }
    if (!in) {
        r->state = guarddenyform(g, r->path, read, 0, 1);
    }
}

// Whether a path is in a root by its name, against either form of each:
// the real path of a root is the same place.
static b32 guardnamed(Guard *g, Str path, b32 read)
{
    for (iz i = 0; i < g->roots.len; i++) {
        GuardRoot *t = &g->roots[i];
        if ((!t->read || read) &&
                (within(t->lex, path, g->win) || within(t->real, path, g->win))) {
            return 1;
        }
    }
    return 0;
}

// Whether a root holds a real path, and not in a hole, else holed is set.
static b32 guardholds(Guard *g, Str real, b32 read, b32 *holed)
{
    for (iz i = 0; real.data && i<g->roots.len; i++) {
        GuardRoot *t  = &g->roots[i];
        b32        in = (!t->read || read) && within(t->real, real, g->win);
        if (in && !guardholed(g, t, real)) {
            return 1;
        }
        *holed |= in;
    }
    return 0;
}

// Judge a path by its forms, r->path, r->real and r->link, without a look
// at the file system: also one resolved before, as the guard is now.
static void guardjudge(Guard *g, GuardPath *r, b32 read)
{
    r->inside = r->diverged = r->linkout = r->holed = 0;
    r->deny   = r->state = {};
    if (cut(r->path, 0).ok) {
        return;  // names nothing: never inside
    }
    b32 named = guardnamed(g, r->path, read);
    b32 holed = 0;
    b32 in    = named && guardholds(g, r->real, read, &holed);
    r->inside   = in && (!r->link.data || guardholds(g, r->link, read, &holed));
    r->diverged = named && !r->inside && !holed;
    r->linkout  = in && !r->inside;
    r->holed    = named && !r->inside && holed;
    if (!r->inside) {
        guardkept(g, r, r->real, read);
        if (r->link.data && !r->deny.data && !r->state.data) {
            guardkept(g, r, r->link, read);
        }
    }
}

// Resolve a tool's path argument and judge it. Where it leads is looked
// up once, here, and what was judged is what the tool opens (guardreal):
// a link that takes its place since leads nowhere. On a device or over
// the network it is not looked up, but for a deny, as the user has not
// let anyone go there yet.
static GuardPath guardpath(Os *os, Arena *a, Guard *g, Str path, b32 read)
{
    GuardPath r = {};
    if (cut(path, 0).ok) {
        r.path = path;
        return r;  // names nothing: never inside
    }
    r.path  = guardlex(a, g, path);
    b32 far = devicepath(r.path, g->win) || netpath(r.path, g->win);
    if (!far || guardhasdeny(g) || guardnamed(g, r.path, read)) {
        r.real = realpathof(os, a, r.path, g->win);
    }
    guardjudge(g, &r, read);
    return r;
}

// For what removes a path judged: a link goes itself, not what it leads
// to, so it is judged by its own place too.
static void guardlink(Os *os, Arena *a, Guard *g, GuardPath *r)
{
    Str name = basename(r->path);
    if (!r->real.data || !name.len) {
        return;
    }
    Str dir = realpathof(os, a, realparent({r->path, 1}).path, g->win);
    Str at  = dir.data ? normpath(a, dir, name, g->win) : Str{};
    if (!at.data || at==r->real || os_stat(os, *a, Real{at, 0}).type==STAT_FILE) {
        return;  // no link: at most the name in another case
    }
    r->link = at;
    guardjudge(g, r, 0);
}

// What a tool opens for a path judged: where it led then, or its name
// where that is unknown.
static Real guardreal(GuardPath *gp)
{
    return gp->real.data ? Real{gp->real, 0} : Real{gp->path, 1};
}

// The real path of what a tool opens, or null where it is unknown.
static Str realof(Real r)
{
    return r.byname ? Str{} : r.path;
}

// What "always allow" grants with an ask's answer: the directory of
// the path asked about, or with isdir (a search) the path itself, on
// its real path where a symlink leads out. A filesystem root or the
// home directory is too much to give at once: then the path alone, or
// nothing if it is one of those itself. Null if nothing.
static Str guardgrant(Arena *a, Guard *g, GuardPath *gp, b32 isdir)
{
    Str path = gp->diverged ? gp->real : gp->path;
    if (!path.data || gp->linkout) {
        return {};
    }
    Str home = g->home.len ? normpath(a, g->cwd, g->home, g->win) : Str{};
    Str dir  = isdir ? path : normpath(a, path, "..", g->win);
    for (i32 pass = 0; pass < 2; pass++) {
        b32 big = pathroot(dir, g->win)==dir.len ||
                  (home.len && (g->win ? equalfold(dir, home) : dir==home));
        if (!big) {
            return dir;
        } else if (isdir || pass) {
            return {};
        }
        dir = path;
    }
    return {};
}

struct GuardHint {
    Str path;    // null if no hint
    b32 exists;  // names something now, rather than a likely place
};

enum : i32 {
    HINT_PARTS = 8,  // trailing components a hint keeps, at most
};

// The path inside the workspace that the agent likely meant: the
// longest trailing part of path, of at most HINT_PARTS components, that
// exists under a root. Failing that, when the tool creates files, the
// longest whose directory exists there, which is at least the file name
// in the root itself. A candidate costs a stat, and the full judgment
// only once it matches, so the work is bounded however long the path.
static GuardHint guardhint(Os *os, Arena *a, Guard *g, Str path, b32 read,
                           b32 create)
{
    GuardHint r     = {};
    Str       rel   = cuthead(path, pathroot(path, g->win));
    iz        first = rel.len;  // where the trailing components begin
    for (i32 n = 0; n<HINT_PARTS && first>0; n++) {
        for (first--; first>0 && rel[first-1]!='/'; first--) {}
    }
    for (i32 pass = 0; pass < 1+create; pass++) {
        for (iz i = first; i < rel.len;) {
            Str suffix = cuthead(rel, i);
            for (iz k = 0; k < g->roots.len; k++) {
                GuardRoot *t = &g->roots[k];
                if ((t->read && !read) || t->hidden) {
                    continue;
                }
                Str cand = normpath(a, t->lex, suffix, g->win);
                if (cand==path || !within(t->lex, cand, g->win)) {
                    continue;
                }
                Str probe = pass ? normpath(a, cand, "..", g->win) : cand;
                i32 type  = os_stat(os, *a, probe).type;
                if (pass ? type!=STAT_DIR : type==STAT_MISSING) {
                    continue;
                }
                if (guardpath(os, a, g, cand, read).inside) {
                    r.path   = cand;
                    r.exists = !pass;
                    return r;
                }
            }
            for (; i<rel.len && rel[i]!='/'; i++) {}
            i++;
        }
    }
    return r;
}

enum : i32 {
    DENY_POLICY,   // unattended: nobody can answer
    DENY_USER,     // the user refused
    DENY_TIMEOUT,  // nobody answered in time
    DENY_STEER,    // the user sent a message instead of answering (old logs:
                   // a steer now waits behind an ask)
    DENY_CANCEL,   // the turn was cancelled while asking
    DENY_BYPASS,   // not denied: the user turned on Bypass mode
    DENY_SHARED,   // not denied: approved in another session, or apart
                   // from any (approve), for every session waiting
    DENY_PLUGIN,   // not denied: a plugin allowed the call (plugcheck)
    DENY_COUNT,
};

struct GuardDenial {
    Str       tool;
    GuardPath gp;
    Str       cwd;
    GuardHint hint;
    i32       by;     // DENY_*
    Str       note;   // the user's, if any
    i64       wait;   // seconds the ask was open, for DENY_TIMEOUT
};

// Why a path needs the user's approval, in a clause: the ask's detail.
static Str guardwhy(Arena *a, Str tool, GuardPath *gp, Str cwd)
{
    Str to = gp->linkout ? gp->link : gp->real;
    Buf b(a, 256);
    print(&b, tool);
    print(&b, " of ");
    print(&b, gp->path);
    if (gp->deny.data) {
        // Inside the working directory or not: the user keeps it out
        print(&b, " is denied in the Permissions pane");
        if (!(gp->deny == gp->path)) {
            print(&b, " (");
            print(&b, gp->deny);
            putbyte(&b, ')');
        }
        print(&b, gp->config ? Str(", and changes Prospero's own configuration")
                             : Str(""));
        print(&b, ", so each use of it is asked about");
        return finish(&b);
    }
    if (gp->state.data) {
        // Likewise: no root holds it
        if (gp->diverged && to.data) {
            print(&b, " leads through a symbolic link to ");
            print(&b, to);
            print(&b, ", which");
        }
        b32 is = gp->state==gp->path;
        print(&b, is                        ? Str(" is Prospero's own state directory")
                : !gp->holds                ? Str(" is in Prospero's own state directory")
                : gp->config                ? Str(" covers Prospero's own configuration and "
                                                  "state directory")
                                            : Str(" covers Prospero's own state directory"));
        if (!is) {
            print(&b, " (");
            print(&b, gp->state);
            putbyte(&b, ')');
        }
        print(&b, ", which holds its sessions, approvals and credentials");
        print(&b, gp->config && !gp->holds ? Str(", and changes its configuration") : Str(""));
        print(&b, ", so each use of it is asked about");
        return finish(&b);
    }
    if (gp->config && gp->inside) {
        // Inside the working directory, yet asked about
        print(&b, " changes Prospero's own configuration");
    } else {
        if (gp->diverged) {
            print(&b, " leads through a symbolic link to ");
            print(&b, to.data ? to : Str("an unknown place"));
            print(&b, ", which is outside the working directory ");
        } else {
            print(&b, " is outside the working directory ");
        }
        print(&b, cwd);
        if (gp->config) {
            print(&b, ", and changes Prospero's own configuration");
        }
    }
    if (gp->config) {
        print(&b, ", which chooses what runs and where the agent may go, "
                  "so each change to it is asked about");
    }
    return finish(&b);
}

// The tool result for a denied path: what happened, why, and what to do
// instead, so that the agent can carry on.
static Str guarddenial(Arena *a, GuardDenial *d)
{
    Buf b(a, 1024);
    Str why = guardwhy(a, d->tool, &d->gp, d->cwd);
    switch (d->by) {
    case DENY_POLICY:
        print(&b, "Permission denied: ");
        print(&b, why);
        print(&b, ", which needs the user's approval. This non-interactive "
                  "run cannot ask the user, so the request was rejected and "
                  "nothing was done.");
        break;
    case DENY_USER:
        print(&b, "Permission denied by the user: ");
        print(&b, why);
        print(&b, ". Nothing was done.");
        break;
    case DENY_TIMEOUT:
        print(&b, "Permission denied: ");
        print(&b, why);
        print(&b, ", which needs the user's approval, and nobody answered "
                  "within ");
        print(&b, d->wait);
        print(&b, " seconds, so the request was rejected and nothing was "
                  "done.");
        break;
    case DENY_STEER:
        print(&b, "Not done: ");
        print(&b, why);
        print(&b, ", which needs the user's approval, and the user sent a "
                  "new message instead of answering. Read that message "
                  "(it follows these results) and do what it says.");
        return finish(&b);
    case DENY_CANCEL:
        return "Not run: the user cancelled the turn.";
    }

    if (d->gp.holds) {
        // The rest of what the path holds is as free as before
        print(&b, " Give paths that leave ");
        print(&b, d->gp.state);
        print(&b, " out.");
        return finish(&b);
    }

    print(&b, d->by==DENY_USER
              ? Str(" Do not retry this path unless the user asks you to, "
                    "and do not reach it or anything in it another way, as "
                    "with the shell or through another path to it. Continue "
                    "without it, working inside ")
              : Str(" Do not retry this path, and do not reach it or "
                    "anything in it another way, as with the shell or "
                    "through another path to it. Continue without it, "
                    "working inside "));
    print(&b, d->cwd);
    if (d->hint.path.data && d->hint.exists) {
        print(&b, ". Did you mean ");
        print(&b, d->hint.path);
        print(&b, "? It exists inside the working directory.");
    } else if (d->hint.path.data) {
        print(&b, " (for example ");
        print(&b, d->hint.path);
        print(&b, ").");
    } else {
        putbyte(&b, '.');
    }
    print(&b, " If you cannot finish without it, finish what you can, then "
              "ask the user for it in your final response.");
    // The note last, in its own paragraph, so that none of the guidance
    // above reads as the user's words (#108)
    if (d->by==DENY_USER && d->note.len) {
        print(&b, "\n\nThe user's note: ");
        print(&b, d->note);
    }
    return finish(&b);
}

// The tool result for a write under the harness's state directory,
// which Bypass mode refuses, though it allows writes elsewhere outside
// the working directory: the sessions' logs, locks and caches are there.
// With holds, a use of all that is in a directory that holds it (a
// command's value). With read, for a read, refused as well.
static Str guardstatedenial(Arena *a, Str tool, Str path, Str statedir, Str cwd,
                            b32 holds = 0, b32 read = 0)
{
    Buf b(a, 512 + path.len + statedir.len + cwd.len);
    if (read) {
        print(&b, "Permission denied: ");
        print(&b, tool);
        print(&b, " of ");
        print(&b, path);
        print(&b, holds ? Str(" would read all that is in it, and it holds the "
                              "harness's state directory ")
                        : Str(" would read the harness's state directory "));
        print(&b, statedir);
        print(&b, ", where it keeps its sessions' logs, approvals and "
                  "credentials. Bypass mode lets you go anywhere else, but "
                  "never there, so nothing was done.");
        print(&b, holds ? Str(" Give paths that leave that directory out.")
                        : Str(" Do not retry this path, and do not reach it or "
                              "anything in it another way, as with the shell. "
                              "Continue without it."));
        return finish(&b);
    }
    print(&b, "Permission denied: ");
    print(&b, tool);
    print(&b, " of ");
    print(&b, path);
    print(&b, holds ? Str(" would write anywhere in it, and it holds the "
                          "harness's state directory ")
                    : Str(" would write under the harness's state directory "));
    print(&b, statedir);
    print(&b, ", where it keeps its sessions' logs, locks and caches. Bypass "
              "mode allows writes outside the working directory, but never "
              "there, so nothing was done. Do not retry this path. Write "
              "somewhere else instead, for example inside ");
    print(&b, cwd);
    putbyte(&b, '.');
    return finish(&b);
}

// The tool result for a path the user denied in the Permissions pane,
// which Bypass mode refuses, though it asks about nothing else.
static Str guarddenyrefusal(Arena *a, Str tool, Str path, Str deny)
{
    Buf b(a, 512 + path.len + deny.len);
    print(&b, "Permission denied: ");
    print(&b, tool);
    print(&b, " of ");
    print(&b, path);
    print(&b, " is denied in the Permissions pane");
    if (!(deny == path)) {
        print(&b, " (");
        print(&b, deny);
        putbyte(&b, ')');
    }
    print(&b, ". Bypass mode lets the file tools go anywhere else, but the "
              "user keeps you out of there, so nothing was done. Do not "
              "retry this path, and do not reach it or anything in it "
              "another way, as with the shell. Continue without it.");
    return finish(&b);
}
