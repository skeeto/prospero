// A repository as git itself reads it
//
// The user's own git runs programs that a repository names, hooks and
// settings among them, outside any sandbox. It does so in the user's
// repository, and in each that it goes into from there by itself, those
// that the index names, as submodules are. Commands could leave one
// there, so the engine holds these from them, or tells of one that was
// left (engine.cpp: sandboxgit, gitleft), and for that has to find
// what git will: the repositories that an index names, where a .git
// leads, and what in one starts a program.
//
// Commands write in the same files. So each is read as git does, down
// to the odd path that git would take, and one that git may find more
// in than is found here is said to be odd, never taken as empty.
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    GITLINE_MAX  = 1 << 20,    // a file that holds a path: git takes no more
    GITCONF_MAX  = 1 << 20,    // a configuration's
    GITHOOK_MAX  = 1 << 20,    // a hook's, to tell whose it is
    GITTODO_MAX  = 1 << 22,    // a rebase's list of steps
    GITINDEX_MAX = 1 << 28,    // an index's: a million files take 100 MB
    GITPATH_MAX  = 1 << 16,    // a name in one, of its version 4
};


// Paths

// The real path of path as the system takes it, where ".." after a link
// leaves what that leads to: null if nothing is there.
static Str gitreal(Os *os, Arena *a, Str path)
{
    Str r = os_realpath(os, a, path);
    if (HOST_WINDOWS) {
        r = r.len ? normpath(a, r, r, 1) : r;
    }
    return r;
}

// The first folder from top down to path, each a real one, in which
// nothing can be found, as its permissions may say: null if there is none.
static Str gitshut(Os *os, Arena scratch, Str top, Str path)
{
    for (iz i = top.len; i <= path.len; i++) {
        Str at = takehead(path, i);
        if (!at.len || (i<path.len && path[i]!='/')) {
            continue;
        }
        Arena t    = scratch;
        Str   self = concat(&t, at, "/.");
        if (os_stat(os, t, at).type==STAT_DIR && os_stat(os, t, self).type==STAT_MISSING) {
            return at;
        }
    }
    return {};
}

// The path that the file name of dir holds, after prefix: all of it but
// the newlines at its end, and from dir if it is relative. As it says,
// links and all, or null without such a file, or if it can't be read (bad).
static Str gitpathin(Os *os, Arena *a, Str dir, Str name, Str prefix, b32 *bad = 0)
{
    Read rd = os_read(os, a, join(a, dir, name), GITLINE_MAX);
    Str  s  = rd.err ? Str{} : rd.data;
    if (bad) {
        *bad = rd.err && rd.err!=READ_NOTFOUND;
    }
    for (; s.len && (s[s.len-1]=='\n' || s[s.len-1]=='\r'); s.len--) {}
    s = startswith(s, prefix) ? cut(cuthead(s, prefix.len), 0).head : Str{};
    return !s.len       ? s :
           HOST_WINDOWS ? normpath(a, dir, s, 1) :
           s[0]=='/'    ? s : join(a, dir, s);
}

// The git directory whose configuration and hooks git takes for git, one
// too: itself, or that which its commondir names, as a linked worktree's
// does.
static Str gitcommonof(Os *os, Arena *a, Str git, b32 *bad = 0)
{
    Str c = gitpathin(os, a, git, "commondir", {}, bad);
    c = c.len ? gitreal(os, a, c) : c;
    return c.len ? c : git;
}

// Where path leads, a path with links on the way or to nothing yet, and
// each of those links, put in links by its own path: another in its
// place would lead elsewhere. Null if they go round.
static Str gitlinkway(Os *os, Arena *a, Str path, Slice<Str> *links)
{
    if (HOST_WINDOWS) {  // which tells only where it ends
        Str real = gitreal(os, a, path);
        *links = real.len ? push(a, *links, path) : *links;
        return real.len ? real : normpath(a, path, path, 1);
    }
    Str done = "/";
    Str rest = path;
    for (i32 hops = 0; rest.len;) {
        Cut c = cut(rest, '/');
        rest = c.tail;
        if (!c.head.len || c.head==".") {
            continue;
        } else if (c.head == "..") {
            done = parentdir(done);
            continue;
        }
        Str at = concat(a, concat(a, done, done.len>1 ? Str("/") : Str{}), c.head);
        Str to = os_readlink(os, a, at);
        if (!to.len) {
            done = at;
            continue;
        } else if (++hops > 40) {
            return {};
        }
        *links = push(a, *links, at);
        rest   = concat(a, concat(a, to, "/"), rest);
        done   = to[0]=='/' ? Str("/") : done;
    }
    return done;
}


// Configuration

// A configuration file's settings, one at a time.
struct GitConf {
    Str text;     // what is left
    Str section;  // the current one's name, in lower case
    b32 sub;      // it is a subsection
    b32 end;
    b32 bad;      // what git stops at, refusing the repository
};

struct GitSetting {
    Str name;   // SECTION.KEY, or SECTION.*.KEY for any subsection's, in lower case
    Str value;  // null if it has none
};

// The next character, or a newline at the end, as a carriage return
// before one is no part of it.
static u8 gitconfchar(GitConf *c)
{
    if (!c->text.len) {
        c->end = 1;
        return '\n';
    }
    iz n = startswith(c->text, "\r\n") ? 2 : 1;
    u8 r = c->text[n-1];
    c->text = cuthead(c->text, n);
    return r;
}

static b32 gitblank(u8 c)
{
    return c==' ' || c=='\t' || c=='\r' || c=='\n';
}

// [SECTION] or [SECTION "SUBSECTION"], from after the bracket. A dot in
// the first is where a subsection starts, too.
static b32 gitsection(Arena *a, GitConf *c)
{
    Buf b(a, 32);
    u8  ch = 0;
    for (c->sub = 0; (ch = gitconfchar(c)) != ']';) {
        if (gitblank(ch)) {
            for (; ch!='\n' && gitblank(ch); ch = gitconfchar(c)) {}
            if (ch != '"') {
                return 0;
            }
            while ((ch = gitconfchar(c)) != '"') {
                ch = ch=='\\' ? gitconfchar(c) : ch;
                if (ch == '\n') {
                    return 0;
                }
            }
            c->sub = 1;
            if (gitconfchar(c) != ']') {
                return 0;
            }
            break;
        } else if (!alnum(ch) && ch!='-' && ch!='.') {
            return 0;
        }
        c->sub |= ch == '.';
        if (!c->sub) {
            putbyte(&b, lowercase(ch));
        }
    }
    c->section = finish(&b);
    return 1;
}

// A setting's value, from after its equals sign: without the blanks
// around it and any comment, quotes and escapes undone. Blanks before a
// line's last backslash stay, though nothing may follow.
static b32 gitvalue(Arena *a, GitConf *c, Str *value)
{
    Buf b(a, 64);
    iz  blank = 0;  // where the blanks at its end start, if it has any
    b32 quote = 0;
    b32 note  = 0;
    for (;;) {
        u8 ch = gitconfchar(c);
        if (ch == '\n') {
            *value = cut(takehead(finish(&b), blank ? blank : b.len), 0).head;
            return !quote;
        } else if (note) {
            continue;
        } else if (!quote && gitblank(ch)) {
            blank = blank ? blank : b.len;
            if (b.len) {
                putbyte(&b, ch);
            }
            continue;
        } else if (!quote && (ch=='#' || ch==';')) {
            note = 1;
            continue;
        }
        blank = 0;
        if (ch == '"') {
            quote = !quote;
            continue;
        } else if (ch == '\\') {
            ch = gitconfchar(c);
            if (ch == '\n') {
                continue;  // it goes on in the next line
            }
            iz at = find("tbn\\\"", Str{&ch, 1});
            if (at < 0) {
                return 0;
            }
            ch = at<3 ? (u8)"\t\b\n"[at] : ch;
        }
        putbyte(&b, ch);
    }
}

// The next setting, zero at the end or where git stops (bad).
static b32 gitsetting(Arena *a, GitConf *c, GitSetting *r)
{
    for (;;) {
        u8 ch = gitconfchar(c);
        if (c->end) {
            return 0;
        } else if (gitblank(ch)) {
            continue;
        } else if (ch=='#' || ch==';') {
            while (gitconfchar(c) != '\n') {}
            continue;
        } else if (ch == '[') {
            if (!gitsection(a, c)) {
                break;
            }
            continue;
        } else if (!letter(ch)) {
            break;
        }
        Buf b(a, c->section.len + 32);
        print(&b, c->section);
        print(&b, c->sub ? Str(".*.") : Str("."));
        for (; !c->end && (alnum(ch) || ch=='-'); ch = gitconfchar(c)) {
            putbyte(&b, lowercase(ch));
        }
        for (; ch==' ' || ch=='\t'; ch = gitconfchar(c)) {}
        *r = {};
        r->name = finish(&b);
        if (ch!='\n' && (ch!='=' || !gitvalue(a, c, &r->value))) {
            break;
        }
        return 1;
    }
    c->bad = 1;
    return 0;
}

static GitConf gitconf(Str text)
{
    GitConf c = {};
    c.text = startswith(text, "\xef\xbb\xbf") ? cuthead(text, 3) : text;
    return c;
}

// What of a repository's configuration its index and files go by.
struct GitForm {
    i32 hash;  // the length of an object's name: SHA-1's, or SHA-256's
    Str tree;  // where it says that its files are, if it does
};

static GitForm gitform(Os *os, Arena *a, Str git, Str common)
{
    GitForm r    = {20, {}};
    b32     more = 1;  // whether git reads the next one
    Str     confs[] = {join(a, common, "config"), join(a, git, "config.worktree")};
    for (iz i = 0; i<countof(confs) && more; i++) {
        Read    rd = os_read(os, a, confs[i], GITCONF_MAX);
        GitConf c  = gitconf(rd.err ? Str{} : rd.data);
        more = 0;
        for (GitSetting s; gitsetting(a, &c, &s);) {
            if (s.name == "extensions.objectformat") {
                r.hash = s.value=="sha256" ? 32 : 20;
            } else if (s.name == "extensions.worktreeconfig") {
                more = s.value != "false";
            } else if (s.name=="core.worktree" && s.value.len) {
                r.tree = HOST_WINDOWS   ? normpath(a, git, s.value, 1) :
                         s.value[0]=='/' ? s.value : join(a, git, s.value);
            }
        }
    }
    return r;
}


// The index

struct GitIndex {
    Str names;  // r and a repository's folder, or d and one that stands for
                //   all in it (a sparse index's), a NUL after each
    b32 odd;    // git may find more in it
};

// Add what of an index's entries, count of them from at in s, is no file
// to names. Where they end, or -1 if git would not have them so. hash is
// the length of an object's name, and path is where version 4's names go,
// each of which starts as the one before.
static iz gitentries(GitIndex *r, Buf *names, Str s, i64 from, i64 count, i32 hash,
                     u32 version, Str path)
{
    if (from > s.len) {
        return -1;
    }
    iz at  = (iz)from;
    iz was = 0;  // the length of the name before
    for (i64 i = 0; i < count; i++) {
        iz beg = at;
        at += 40 + hash + 2;  // times, numbers, the mode among them, name, flags
        if (at > s.len) {
            return -1;
        }
        u32 type  = loadbe32(s.data+beg+24) >> 12;
        u32 flags = (u32)s[at-2]<<8 | s[at-1];
        at += flags&0x4000 ? 2 : 0;  // more of them
        if (at >= s.len) {
            return -1;
        }

        iz same = 0;  // of the name before
        if (version == 4) {
            u8  c    = s[at++];
            i64 drop = c & 127;
            while (c & 128) {
                if (at==s.len || drop>>40) {
                    return -1;
                }
                c    = s[at++];
                drop = (drop+1)<<7 | (c & 127);
            }
            if (i && drop>was) {
                return -1;
            }
            same = i ? was - (iz)drop : 0;
        }
        iz len = flags & 0xfff;
        if (len == 0xfff) {  // or more
            for (len = 0; at+len<s.len && s[at+len]; len++) {}
            len += same;
        }
        iz rest = len - same;
        if (rest<0 || rest>=s.len-at || s[at+rest]) {
            return -1;
        }
        Str name = {s.data+at, rest};
        if (version == 4) {
            if (len > path.len) {
                return -1;
            }
            copybytes(path.data+same, name.data, rest);
            name = takehead(path, len);
            at  += rest + 1;
        } else {
            at += rest;
            at += 8 - (at-beg)%8;  // one NUL or more
        }
        was = len;

        if (type==016 || type==004) {
            // None in an index split from another, which then has it
            r->odd |= !len || cut(name, 0).ok;
            putbyte(names, type==016 ? 'r' : 'd');
            print(names, name);
            putbyte(names, 0);
        } else if (type!=010 && type!=012) {
            return -1;
        }
    }
    return at<=s.len ? at : -1;
}

// Read an index's text, s. base gets the name of the one that it is split
// from, if any. Zero if git would not have it so.
static b32 gitindextext(GitIndex *r, Buf *names, Str s, i32 hash, Str path, Str *base)
{
    if (s.len<12+hash || takehead(s, 4)!="DIRC") {
        return 0;
    }
    u32 version = loadbe32(s.data+4);
    if (version<2 || version>4) {
        return 0;
    }
    s = cuttail(s, hash);  // its own
    iz first = names->len;
    iz at    = gitentries(r, names, s, 12, loadbe32(s.data+8), hash, version, path);
    iz ends  = at;
    while (at>=0 && s.len-at>=8) {
        Str kind = {s.data+at, 4};
        i64 size = loadbe32(s.data+at+4);
        at += 8;
        if (size > s.len-at) {
            return 0;
        }
        Str x = {s.data+at, (iz)size};
        at += x.len;
        if (kind == "link") {
            if (x.len < hash) {
                return 0;
            }
            Str id = takehead(x, hash);
            for (iz i = 0; i < id.len; i++) {
                *base = id[i] ? id : *base;  // all zeros name none
            }
        } else if (kind == "IEOT") {
            // Where in the entries git's threads each start: what they
            // find from there, if not what is there from the start on
            iz two = names->len;
            if (x.len<4 || loadbe32(x.data)!=1) {
                return 0;
            }
            for (iz i = 4; i+8 <= x.len; i += 8) {
                if (gitentries(r, names, s, loadbe32(x.data+i), loadbe32(x.data+i+4), hash,
                               version, path) < 0) {
                    return 0;
                }
            }
            Str one = {names->data+first, two-first};
            if (one == Str{names->data+two, names->len-two}) {
                names->len = two;
            }
        } else if (kind == "EOIE") {
            // Where git's threads look for these
            if (x.len<4 || (i64)loadbe32(x.data)!=ends) {
                return 0;
            }
        } else if (kind!="sdir" && (kind[0]<'A' || kind[0]>'Z')) {
            return 0;  // one that git has to know, and this doesn't
        }
    }
    return at == s.len;
}

// What an index in a git directory names that is no file.
static GitIndex gitindex(Os *os, Arena *a, Str git, i32 hash)
{
    GitIndex r    = {};
    Arena    tmp  = *a;
    Buf      names(&tmp, 1<<10);
    Str      path = {allocbytes(&tmp, GITPATH_MAX), GITPATH_MAX};
    Str      base = {};
    for (i32 n = 0; n<2 && (!n || base.len); n++) {
        Str file = join(&tmp, git, "index");
        if (n) {
            Buf b(&tmp, git.len + 128);
            print(&b, git);
            print(&b, "/sharedindex.");
            for (iz i = 0; i < base.len; i++) {
                putbyte(&b, (u8)"0123456789abcdef"[base[i]>>4]);
                putbyte(&b, (u8)"0123456789abcdef"[base[i]&15]);
            }
            file = finish(&b);
        }
        Stat st = os_stat(os, tmp, file);
        if (!n && st.type==STAT_MISSING) {
            r.odd = gitshut(os, tmp, git, git).len > 0;
            break;
        }
        base = {};
        Read rd = {};
        rd.err = READ_TOOBIG;
        if (st.size<=GITINDEX_MAX && fits(&tmp, (iz)st.size + (1<<20))) {
            rd = os_read(os, &tmp, file, (iz)st.size + (1<<16));
        }
        r.odd |= rd.err || !gitindextext(&r, &names, rd.data, hash, path, &base) ||
                 (n && base.len);
    }
    // Behind the scratch, then moved down to the front
    Str s   = finish(&names);
    r.names = {allocbytes(a, s.len), s.len};
    __builtin_memmove(r.names.data, s.data, (uz)s.len);
    return r;
}


// What starts a program

// Settings that start none, and name no other file of settings: those of
// a clone and its submodules, large files', and what agents set in a
// repository of their own.
static Str const gitplain[] = {
    "branch.*.description", "branch.*.gh-merge-base", "branch.*.merge", "branch.*.pushremote",
    "branch.*.rebase", "branch.*.remote", "branch.*.vscode-merge-base", "commit.gpgsign",
    "core.autocrlf", "core.bare", "core.compression", "core.eol", "core.filemode",
    "core.ignorecase", "core.logallrefupdates", "core.longpaths", "core.precomposeunicode",
    "core.quotepath", "core.repositoryformatversion", "core.safecrlf", "core.sharedrepository",
    "core.sparsecheckout", "core.sparsecheckoutcone", "core.symlinks", "core.untrackedcache",
    "fetch.prune", "gc.auto", "gc.autodetach", "index.sparse", "index.version",
    "init.defaultbranch", "lfs.*.access", "lfs.*.locksverify", "lfs.repositoryformatversion",
    "maintenance.auto", "merge.ff", "pull.ff", "pull.rebase", "push.autosetupremote",
    "push.default", "receive.denycurrentbranch", "remote.*.fetch", "remote.*.gh-resolved",
    "remote.*.mirror", "remote.*.partialclonefilter", "remote.*.promisor", "remote.*.prune",
    "remote.*.push", "remote.*.tagopt", "submodule.*.active", "submodule.*.branch",
    "submodule.*.fetchrecursesubmodules", "submodule.*.ignore", "submodule.*.shallow",
    "submodule.*.url", "submodule.active", "submodule.alternateerrorstrategy",
    "submodule.alternatelocation", "submodule.fetchjobs", "submodule.propagatebranches",
    "submodule.recurse", "tag.gpgsign", "user.email", "user.name", "user.useconfigonly",
};

// And Git LFS's, as that puts them.
static struct {
    Str name;
    Str value;
} const gitlfs[] = {
    {"filter.*.clean",    "git-lfs clean -- %f"},
    {"filter.*.smudge",   "git-lfs smudge -- %f"},
    {"filter.*.smudge",   "git-lfs smudge --skip -- %f"},
    {"filter.*.process",  "git-lfs filter-process"},
    {"filter.*.process",  "git-lfs filter-process --skip"},
    {"filter.*.required", "true"},
};

// Whether a setting is one of those, for the repository of git directory
// git, which git finds from the folder at, if that is known.
static b32 gitisplain(Os *os, Arena scratch, GitSetting *s, Str git, Str at)
{
    if (s->name == "core.worktree") {
        // As git says where a submodule's files are. Were it another
        // folder, a checkout would write there
        Str tree = HOST_WINDOWS ? normpath(&scratch, git, s->value, 1) :
                   startswith(s->value, "/") ? s->value : join(&scratch, git, s->value);
        return !at.len || gitreal(os, &scratch, tree)==at;
    } else if (s->name == "submodule.*.update") {
        return !startswith(s->value, "!");
    } else if (s->name=="remote.*.url" || s->name=="remote.*.pushurl") {
        iz n = 0;  // HELPER::ADDRESS starts git-remote-HELPER
        for (; n<s->value.len && (alnum(s->value[n]) || s->value[n]=='+' ||
                                  s->value[n]=='-' || s->value[n]=='.'); n++) {}
        return !startswith(cuthead(s->value, n), "::");
    } else if (startswith(s->name, "extensions.") && !startswith(s->name, "extensions.*")) {
        return 1;  // git refuses one it doesn't know
    }
    for (auto lfs : gitlfs) {
        if (s->name==lfs.name && s->value==lfs.value) {
            return 1;
        }
    }
    for (Str p : gitplain) {
        if (p == s->name) {
            return 1;
        }
    }
    return 0;
}

// Whether hook name, its text s, is Git LFS's, which that puts by itself
// into each repository it is used in: a message if git-lfs isn't there,
// else git lfs NAME.
static b32 gitlfshook(Str name, Str s)
{
    b32  ok = 1;
    auto is = [&](Str t) {
        b32 r = startswith(s, t);
        s = r ? cuthead(s, t.len) : s;
        return r;
    };
    ok = ok && is("#!/bin/sh\ncommand -v git-lfs >/dev/null 2>&1 || { ");
    ok = ok && (is("printf >&2") || is("echo >&2"));
    while (ok && is(" \"")) {  // strings that the shell expands nothing in
        for (; s.len && s[0]!='"'; s = cuthead(s, 1)) {
            ok &= s[0]!='$' && s[0]!='`' && (s[0]!='\\' || startswith(s, "\\n"));
        }
        ok &= is("\"");
    }
    return ok && is("; exit 2; }\ngit lfs ") && is(name) && is(" \"$@\"") && !trim(s).len;
}

// What git would run of repository r that it would not of one just
// cloned: the files that say so, each with what in it does, or null. But
// for hooks that ours, the hooks of another, has too.
static Str gitarms(Os *os, Arena *a, GitRepo *r, Str ours)
{
    enum { MOST = 3 };  // named of a file's settings, and of the hooks
    Buf b(a, 256);
    auto file = [&](Str path) {
        print(&b, b.len ? Str(", ") : Str{});
        print(&b, path);
    };

    Str confs[] = {join(a, r->common, "config"), join(a, r->git, "config.worktree")};
    for (Str conf : confs) {
        if (r->shared && conf==confs[0]) {
            continue;
        }
        Read rd = os_read(os, a, conf, GITCONF_MAX);
        if (rd.err == READ_NOTFOUND) {
            continue;
        }
        GitConf    c = gitconf(rd.data);
        Slice<Str> n = {};
        for (GitSetting s; n.len<=MOST && gitsetting(a, &c, &s);) {
            b32 said = gitisplain(os, *a, &s, r->git, r->at);
            for (iz i = 0; i < n.len; i++) {
                said |= n[i] == s.name;
            }
            n = said ? n : push(a, n, s.name);
        }
        if (n.len || rd.err || c.bad) {
            file(conf);
            print(&b, " (");
            for (iz i = 0; i < n.len; i++) {
                print(&b, i ? Str(", ") : Str{});
                print(&b, i<MOST ? takehead(n[i], n[i].len<80 ? n[i].len : 80) : Str("more"));
            }
            print(&b, n.len ? Str(")") : Str("not readable)"));
        }
    }

    Str     hooks = join(a, r->common, "hooks");
    b32     part  = 0;
    iz      n     = 0;
    Dirent *list  = r->shared ? 0 : os_list(os, a, hooks, LIST_LINKS, &part);
    for (Dirent *d = list; d && n<=MOST; d = d->next) {
        Str  at = join(a, hooks, d->name);
        Stat st = os_stat(os, *a, at);
        b32  run = st.exec | HOST_WINDOWS;  // where none is marked so
        if (st.type!=STAT_FILE || !run || endswith(d->name, ".sample")) {
            continue;
        }
        Read rd = os_read(os, a, at, GITHOOK_MAX);
        Read we = {};
        we.err = READ_NOTFOUND;
        if (ours.len) {
            we = os_read(os, a, join(a, ours, d->name), GITHOOK_MAX);
        }
        if (!rd.err && ((!we.err && we.data==rd.data) || gitlfshook(d->name, rd.data))) {
            continue;
        }
        file(n++<MOST ? at : Str("more"));
    }
    if (part) {
        file(hooks);
        print(&b, " (not readable)");
    }
    return finish(&b);
}

// The list of what a stopped rebase has left to do, which git takes up
// with the user's git rebase --continue.
static Str const gittodo = "rebase-merge/git-rebase-todo";

// The lines in it that run a command, one after another, in a git
// directory. One that can't be read may have some.
static Str gitexecs(Os *os, Arena *a, Str git)
{
    Read rd = os_read(os, a, join(a, git, gittodo), GITTODO_MAX);
    if (rd.err == READ_NOTFOUND) {
        return {};
    } else if (rd.err) {
        return "?\n";
    }
    Buf b(a, 64);
    for (Cut c = {{}, rd.data, rd.data.len>0}; c.ok;) {
        c = cut(c.tail, '\n');
        Str line = c.head;
        for (; line.len && line[0]<=' '; line = cuthead(line, 1)) {}
        iz n = 0;
        for (; n<line.len && line[n]>' '; n++) {}
        Str word = takehead(line, n);
        if (word=="x" || word=="exec") {
            print(&b, line);
            print(&b, "\n");
        }
    }
    return finish(&b);
}

// Whether a list of such lines, now, has none that was did not have: a
// rebase takes its steps from the front.
static b32 gitexecsleft(Str was, Str now)
{
    return endswith(was, now) &&
           (!now.len || now.len==was.len || was[was.len-now.len-1]=='\n');
}
