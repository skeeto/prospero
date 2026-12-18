// Open in browser: an HTML or SVG file opened by the program this
// computer opens it with (os_guilaunch): a browser for HTML, and for SVG
// a browser or an image viewer, as the system says. Offered by a file
// link's menu, a Files tab's menu and toolbar, and an inline SVG's note,
// and only ever on a click.
//
// What opens is always a copy Prospero wrote, at STATE/open/HASH/NAME
// (browsecopy), never the file itself: the state directory is kept from
// agents' commands, so a file swapped for a link to a program after it
// was checked, or bound to another program (as macOS's Open with keeps
// per file), still opens no program. Copies a day old go as the window
// starts (browseprune).
//
// A file of this computer is copied on the window's pool (GFS_LAUNCH,
// browserun): a regular file whose real path, its links followed, is
// still HTML or SVG (browsename), IMG_FILEMAX at most. An HTML copy
// begins with a <base> for the page's own folder, so its images, styles
// and scripts still load from there. A container's or WSL distro's file
// is copied where this computer sees it (filelocal). An ssh host's file
// is read there (fs.read), its real path checked the same, and copied
// as it is: what it links to does not come along.
//
// Under the checklist the open is noted (Gui.launched), not made, unless
// PROSPERO_TEST_REVEAL is set, as guishow's.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    BROWSE_KEEPMS = 24*60*60*1000,  // a copy's life, from its folder's mtime
    BROWSE_ROOM   = 8<<10,          // room for an HTML copy's <base>
};

// The file at path, of this computer, opened by its program, or noted.
static void guilaunch(Gui *g, Arena scratch, Str path)
{
    Arena a = scratch;
    g->launched = clone(&g->perm, path);
    g->launches++;
    if (!g->drive || g->realreveal) {
        b32 ok = os_guilaunch(g->os, a, path);
        guilog(g, concat(&a, ok ? Str("opened ") : Str("cannot open "), path));
        if (!ok) {
            g->lasterr = clone(&g->perm, concat(&a, "cannot open ", path));
        }
    }
}

// A worker's copy (GFS_LAUNCH) of the file at c->arg, a regular file
// still HTML or SVG past its links, none to another computer: read whole,
// an HTML page given browsebase's <base> after its doctype, and written
// below j->dir; its path in c->res, else why not in c->err. What opens is
// this copy, which no agent's command writes (the state directory is
// kept from them), so a file swapped, or bound to another program (as
// macOS keeps per file), after this check still opens no program.
static void browserun(FsCall *c)
{
    Arena     *a    = c->mem;
    BrowseJob *j    = (BrowseJob *)c->ctx;
    Str       *copy = alloc<Str>(a);
    c->res = copy;
    if (!fsat(c, c->arg, 1)) {
        c->err = fsstuck;
        return;
    }
    Stat st = filestat(c->os, *a, c->arg);
    if (st.type != STAT_FILE) {
        c->err = st.type==STAT_MISSING ? Str("No such file") : Str("Not a regular file");
        return;
    }
    Str r = os_realpath(c->os, a, c->arg);
    if (!r.data || !browsename(r)) {
        c->err = "Its links lead to a file that is not HTML or SVG";
        return;
    } else if (netpath(r, HOST_WINDOWS) || devicepath(r, HOST_WINDOWS)) {
        c->err = "Its links lead to another computer";  // as filestat refuses
        return;
    }

    FileRead rd = filereadall(c, c->os, *a, c->arg, j->buf+BROWSE_ROOM, j->max, 1);
    if (rd.toobig) {
        c->err = filebigwhy();
        return;
    } else if (rd.err.len) {
        c->err = rd.err;
        return;
    }
    Str data = {j->buf+BROWSE_ROOM, rd.len};
    Str name = c->arg;
    b32 html = !equalfold(cuthead(name, name.len>4 ? name.len-4 : 0), ".svg") &&
               !equalfold(cuthead(name, name.len>6 ? name.len-6 : 0), ".xhtml");
    if (html) {
        Str base = browsebase(a, c->arg);
        iz  at   = browsebaseat(data);
        if (at>=0 && base.len<=BROWSE_ROOM) {
            u8 *p = data.data - base.len;
            if (at) {
                __builtin_memmove(p, data.data, (uz)at);
            }
            __builtin_memcpy(p+at, base.data, (uz)base.len);
            data = {p, data.len+base.len};
        }
    }

    Str path = browsecopy(a, j->dir, 0, c->arg);
    iz  k    = path.len;
    for (; k>0 && path[k-1]!='/'; k--) {}
    Str dir = takehead(path, k>0 ? k-1 : 0);
    if (!os_mkdirs(c->os, *a, dir) || !os_write(c->os, *a, path, data)) {
        c->err = "It could not be copied here";
        return;
    }
    *copy = path;
}

// Why the file of a host (its uid, 0 for this computer) at path cannot
// open in a browser, else empty, with *here its path on this computer,
// or empty for one read there first (an ssh host's).
static Str browsewhy(Gui *g, Arena *a, u64 host, Str path, Str *here)
{
    *here = {};
    if (!browsename(path)) {
        return "Not an HTML or SVG file";
    } else if (path.len > INLINE_PATHMAX) {
        return "Its path is too long";
    }
    Str why = {};
    Str p   = filelocal(g, a, host, path, &why);
    if (p.len && !why.len) {
        *here = p;
        return {};
    }
    GuiHost *h   = filehost(g, host);
    b32      run = 0;
    if (!h || hostctr(g, h, &run)) {
        return why.len ? why : Str("Its file is not on this computer");
    }
    return filehostwhy(h);  // read there, its engine's fs.read
}

// What Open in browser does for the file of a host at path, here its
// path on this computer, if any.
static Str browsetip(Gui *g, Arena *a, u64 host, Str path, Str here)
{
    b32 svg = path.len>4 && equalfold(cuthead(path, path.len-4), ".svg");
    Str tip = svg ? Str("Open it as this computer opens an SVG file: "
                        "in a browser, or an image viewer")
                  : Str("Open it in your browser");
    if (!here.len) {
        tip = concat(a, tip, concat(a, ", a copy read from ", filehostname(g, a, host)));
        tip = concat(a, tip, ", without the files it links to");
    }
    return tip;
}

static void browsefail(Gui *g, Arena scratch, Str why);
static void browserequest(Gui *g, Arena scratch);

// Open in browser, clicked: the file checked here first, or read from
// its host, then opened. A far read in flight is given up for this one.
static void browseopen(Gui *g, Arena scratch, u64 host, Str path)
{
    Arena a    = scratch;
    Str   here = {};
    Str   why  = browsewhy(g, &a, host, path, &here);
    if (why.len) {
        browsefail(g, a, why);
        return;
    } else if (here.len) {
        if (!g->statedir.len) {
            browsefail(g, a, "Prospero has no state folder to copy it to");
            return;
        }
        Region *r = os_reserve(g->os, (iz)IMG_FILEMAX + (iz)BROWSE_ROOM + 4096 + 2*g->statedir.len);
        if (!r) {
            browsefail(g, a, "There is no memory to read it");
            return;
        }
        Arena      m = newarena(r);
        BrowseJob *j = alloc<BrowseJob>(&m);
        j->dir = join(&m, g->statedir, "open");
        j->max = IMG_FILEMAX;
        j->buf = allocbytes(&m, BROWSE_ROOM + j->max);

        Str   norm = normpath(&a, here, ".", HOST_WINDOWS);
        FsPut put  = {};
        put.id    = ++g->nextid;
        put.kind  = GFS_LAUNCH;
        put.run   = browserun;
        put.ctx   = j;
        put.arg   = norm;
        put.paths = {&norm, 1, 1};
        put.own   = r;
        put.drop  = guifsdrop;
        Str pwhy = {};
        if (!guifsput(g, &put, &pwhy)) {
            browsefail(g, a, fswhy(pwhy));
        }
        return;
    }

    BrowseFetch *b = &g->browse;
    if (b->r) {
        os_release(g->os, b->r);
    }
    *b = {};
    b->r = os_reserve(g->os, IMG_FILEMAX + 4096);
    if (!b->r) {
        browsefail(g, a, "There is no memory to read it");
        return;
    }
    Arena m = newarena(b->r);
    b->buf     = allocbytes(&m, IMG_FILEMAX);
    b->host    = host;
    b->pathlen = (i32)path.len;
    copybytes(b->path, path.data, path.len);
    browserequest(g, a);
}

// The pool's answer to a check (GFS_LAUNCH): the file opened, else why not.
static void browselocal(Gui *g, FsJob *job, b32 back, Str err)
{
    Arena a = g->fsmem;
    if (back && job->put.own) {
        os_release(g->os, (Region *)job->put.own);  // its worker is done
    }
    if (!back || err==fsstuck || err==fsbusy) {
        browsefail(g, a, fswhy(err.len ? err : fsstuck));
        return;
    } else if (err.len) {
        browsefail(g, a, err);  // browserun's own
        return;
    }
    Str *copy = (Str *)job->res;
    guilaunch(g, a, *copy);
}

static void browsefail(Gui *g, Arena scratch, Str why)
{
    Arena a = scratch;
    g->lasterr  = clone(&g->perm, concat(&a, "Cannot open it in a browser: ", why));
    g->launched = {};  // for the checklist: an open refused
    g->launches++;
    guilog(g, g->lasterr);
}

// The far read let go: its Region, and its request, whose reply is
// then dropped.
static void browseend(Gui *g)
{
    BrowseFetch *b = &g->browse;
    if (b->r) {
        os_release(g->os, b->r);
    }
    *b = {};
}

// Ask for the next part of the far read.
static void browserequest(Gui *g, Arena scratch)
{
    BrowseFetch *b = &g->browse;
    GuiHost     *h = filehost(g, b->host);
    Str          w = filehostwhy(h);
    if (w.len) {
        browseend(g);
        browsefail(g, scratch, w);
        return;
    }
    Str   path = {b->path, b->pathlen};
    i64   want = IMG_FILEMAX - b->off;
    Arena a    = newarena(g->cmdr);
    Buf   buf(&a, 256 + 6*path.len);
    EvOut o = cmdopen(g, &buf, CMD_FSREAD, 0, h);
    putkey(&o.json, "path");
    putstr(&o.json, path);
    putkey(&o.json, "off");
    putint(&o.json, b->off);
    putkey(&o.json, "max");
    putint(&o.json, want<FILES_PART ? want : (i64)FILES_PART);
    b->id = g->nextid;
    cmdsend(g, &o, a);
}

// A part of the far read came, if id is its: the next asked for, or, all
// here, written to its copy and that opened. A file changed meanwhile is
// read again from its start, once.
static b32 browsereply(Gui *g, Arena scratch, i64 id, Json *jr, b32 ok, Str err)
{
    BrowseFetch *b = &g->browse;
    if (!id || id!=b->id) {
        return 0;
    }
    b->id = 0;
    if (!ok && err=="the reply was lost: try again" && b->lost<3) {
        b->lost++;
        browserequest(g, scratch);
        return 1;
    } else if (!ok) {
        browseend(g);
        browsefail(g, scratch, fswhy(err));
        return 1;
    }
    Unbase64 u     = unbase64(&scratch, jsonstr(jsonget(jr, "data")));
    i64      size  = jsonint(jsonget(jr, "size"), -1);
    i64      mtime = jsonint(jsonget(jr, "mtime"), 0);
    i64      next  = jsonint(jsonget(jr, "off"), -1);
    b32      more  = jsonint(jsonget(jr, "more"), 0) != 0;
    if (!u.ok || size<0 || u.data.len>FILES_PART) {
        browseend(g);
        browsefail(g, scratch, "It could not be read");
        return 1;
    } else if (size > IMG_FILEMAX) {
        browseend(g);
        browsefail(g, scratch, filebigwhy());
        return 1;
    }
    if (!b->off) {
        // fs.read follows links: where they lead must still be a page
        Str real = jsonstr(jsonget(jr, "real"));
        if (real.len && !browsename(real)) {
            browseend(g);
            browsefail(g, scratch, "Its links lead to a file that is not HTML or SVG");
            return 1;
        }
        b->size  = size;
        b->mtime = mtime;
    }
    b32 changed = size!=b->size || mtime!=b->mtime || next!=b->off+u.data.len;
    if (changed && !b->again) {
        b->again = 1;
        b->off   = 0;
        browserequest(g, scratch);
        return 1;
    } else if (changed) {
        browseend(g);  // a page cut short would show as if whole
        browsefail(g, scratch, "It kept changing as it was read: try again");
        return 1;
    }
    iz n = u.data.len<IMG_FILEMAX-b->off ? u.data.len : (iz)(IMG_FILEMAX-b->off);
    copybytes(b->buf+b->off, u.data.data, n);
    b->off += n;
    if (more && u.data.len && b->off<IMG_FILEMAX) {
        browserequest(g, scratch);
        return 1;
    }

    Arena a    = scratch;
    Str   path = {b->path, b->pathlen};
    Str   copy = browsecopy(&a, join(&a, g->statedir, "open"), b->host, path);
    iz    k    = copy.len;
    for (; k>0 && copy[k-1]!='/'; k--) {}
    Str   dir  = takehead(copy, k>0 ? k-1 : 0);
    Str data = {b->buf, (iz)b->off};
    if (!g->statedir.len || !os_mkdirs(g->os, a, dir) || !os_write(g->os, a, copy, data)) {
        browseend(g);
        browsefail(g, scratch, "It could not be copied here");
        guilog(g, concat(&a, "cannot write ", copy));
        return 1;
    }
    browseend(g);
    guilaunch(g, a, copy);
    return 1;
}

// Each frame: a far read's part asked for again if its request slot went
// (REQ_MAX), and given up once its host goes.
static void browsetick(Gui *g)
{
    BrowseFetch *b = &g->browse;
    if (!b->r) {
        return;
    }
    Str w = filehostwhy(filehost(g, b->host));
    if (w.len) {
        browseend(g);
        browsefail(g, g->frame, w);
    } else if (b->id && !reqheld(g, b->id)) {
        browserequest(g, g->frame);
    }
}

// As the window starts: copies opened a day ago or more let go.
static void browseprune(Gui *g, Arena scratch)
{
    if (!g->statedir.len) {
        return;
    }
    Str dir = join(&scratch, g->statedir, "open");
    i64 now = os_time(g->os);
    for (Dirent *d = os_list(g->os, &scratch, dir); d; d = d->next) {
        if (d->isdir && now-d->mtime>=BROWSE_KEEPMS) {
            Arena t    = scratch;
            Str   path = join(&t, dir, d->name);
            os_removetree(g->os, t, path);
        }
    }
}
