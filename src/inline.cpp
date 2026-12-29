// Inline images: an image file a Markdown text links as ![alt](path),
// drawn in the text in place of its alt text (doc.cpp's DOC_IMAGE)
//
// Layout asks for an image's box through Measure.image (inlinebox) as
// it lays a text out, which also asks for the image to be read: the
// transcript lays out a screen past what shows, so an image's size is
// mostly known before it is scrolled to. Until then its alt text
// shows, dim; once known, its box, a placeholder until its texture is
// made. A size seen once is remembered (InlineDim) past its entry, so a
// text laid out again keeps its height while its image is read again.
//
// Which images load. A path inside the folder its text is from (its
// message's working directory, a Markdown file's own folder), resolved
// as inline code's paths are (filepath, unasked), loads by itself, but
// here not through a link below that folder (os_haslink), and there,
// on another host, not if its real path, as fs.read says, lies outside
// it. Any other local path, and one stopped so, waits for a click on
// its line's Show, which then holds for the window's life (allowed).
// URLs and network paths never load: they are no image blocks, or
// their alt text shows. Only the kinds Files shows as images are read
// (fileimgname); an SVG's line says it is not drawn here.
//
// Reads go where Files' go: here a job on the window's pool (GFS_IMAGE,
// inlinerun: read, decode, shrink), there fs.read's parts into the
// job's Region, then the same job, given the bytes, decodes them. The
// window's thread only makes textures. INLINE_JOBS at once, the most
// recently wanted first. An image is shrunk, by a box filter, to the
// device pixels of the largest box it is drawn in this frame (imgfit),
// and made again from its file's bytes, kept, as that box changes, the
// old texture drawn scaled meanwhile. Files and textures stay within
// INLINE_BUDGET, the least recently wanted let go first, never one
// wanted this frame or the last.
//
// An image may have changed whenever Files' tabs may have (filesstale):
// as a tool, job or turn ends, on a rewind, a cut, a reconnect. Wanted
// then, it is checked, FILES_GAP apart: here by its stat, in the job,
// which reads it only if it changed (filechanged); there by fs.read's
// first part, likewise. An image that failed is read again then, its
// file maybe made meanwhile. Each answer draws again: nothing polls.
//
// A chart's data file (chartui.cpp) is an entry here too (chart set),
// by its path and its spec's code: read, checked and let go as an image
// is, its job parsing its spec again and loading the rows it reads
// (chart.cpp's chartload), which are kept in place of a file's bytes.
//
// The page for phones has the script fetch an image, by its message's
// record and its source, and decode and shrink it (pagepicture). It asks
// once the message is in the log, for those in its folder alone, and has
// an entry for each message that shows one, as the file may have changed
// between two. None is checked again.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {  // InlineAt.kind
    INLAT_NONE,   // no file: its alt text alone
    INLAT_IMAGE,  // a file of a kind of image read (fileimgname)
    INLAT_SVG,    // an SVG, not drawn
    INLAT_OTHER,  // a file of another kind
};

enum : i32 {  // InlineShow.kind: what a text shows for an image
    INLS_TEXT,     // its alt text: not a file, or its size not known yet
    INLS_BOX,      // its box: the image, or a placeholder while it is read
    INLS_OUTSIDE,  // a note under its alt text: outside its folder, Show
    INLS_FAILED,   // a note: why it is not shown
    INLS_SVG,      // a note: an SVG is not drawn
    INLS_OTHER,    // a note: not an image
};

struct InlineAt {
    i32 kind;     // INLAT_*
    Str path;     // resolved, absolute and normalized
    iz  rootlen;  // inside its folder, the folder's bytes; else -1
    u64 key;
    b32 toolong;  // INLAT_NONE: its path, resolved, past INLINE_PATHMAX
};

struct InlineShow {
    i32        kind;  // INLS_*
    InlineImg *e;     // its entry, if any
    InlineAt   at;
    InlineRoom room;
    ImgFit     fit;   // INLS_BOX's
};

static u64 inlinekey(u64 host, Str path)
{
    Hash64 h = {};
    hashbytes(&h, &host, sizeof(host));
    hashbytes(&h, path.data, path.len);
    return hashfinal(&h);
}

static Str inlinepath(InlineImg *e)
{
    return {e->path, e->pathlen};
}

static Str inlineerr(InlineImg *e)
{
    return {e->err, e->errlen};
}

static void inlinewhy(InlineImg *e, Str why)
{
    iz n = why.len<INLINE_ERRMAX ? why.len : (iz)INLINE_ERRMAX;
    copybytes(e->err, why.data, n);
    e->errlen = (i32)n;
}

// Something that moves boxes changed: texts with images are laid out
// again (msglayout), and drawn.
static void inlinemoved(Gui *g)
{
    g->measure.imggen++;
    g->inl.missed = 0;
    scheddirty(&g->sched);
}

// The hook's scratch, its own: layout may run in the frame's.
static Arena inlinescratch(Gui *g)
{
    Inlines *m = &g->inl;
    if (!m->r) {
        m->r = os_reserve(g->os, INLINE_MEM);
    }
    return m->r ? newarena(m->r) : Arena{};
}

static InlineDim *inlinedim(Gui *g, u64 key)
{
    for (i32 i = 0; key && i < INLINE_DIMS; i++) {
        if (g->inl.dims[i].key == key) {
            return &g->inl.dims[i];
        }
    }
    return 0;
}

static void inlineremember(Gui *g, InlineImg *e)
{
    Inlines   *m = &g->inl;
    InlineDim *k = inlinedim(g, e->key);
    if (!k) {
        k = &m->dims[m->ndims];
        m->ndims = (m->ndims + 1) % INLINE_DIMS;
    }
    k->key = e->key;
    k->w   = e->w;
    k->h   = e->h;
    k->d   = e->d;
}

static b32 inlineallowed(Gui *g, u64 key)
{
    for (i32 i = 0; key && i < INLINE_ALLOWED; i++) {
        if (g->inl.allowed[i] == key) {
            return 1;
        }
    }
    return 0;
}

// Its read in flight (while r is set) given up: a job's Region, if its
// worker is in it still, left to the pool, which lets it go once its
// worker is done.
static void inlineabandon(Gui *g, InlineImg *e)
{
    if (!e->r) {
        return;
    }
    if (e->pooled && e->id && g->fs && fsabandon(g->fs, e->id)) {
        e->r = 0;
    }
    if (e->r) {
        os_release(g->os, e->r);
    }
    e->id     = 0;
    e->pooled = 0;
    e->r      = 0;
    e->job    = 0;
    e->check  = 0;
    g->inl.jobs--;
}

// Its file and texture let go.
static void inlineunload(Gui *g, InlineImg *e)
{
    if (e->raw) {
        g->inl.bytes -= e->data.len;
        os_release(g->os, e->raw);
    }
    if (e->tex) {
        g->inl.bytes -= (iz)e->tw * e->th * 4;
        killtex(g, e->tex);
    }
    e->raw   = 0;
    e->data  = {};
    e->table = 0;
    e->tex   = 0;
    e->tw    = 0;
    e->th    = 0;
}

static void inlinefree(Gui *g, InlineImg *e)
{
    inlineabandon(g, e);
    inlineunload(g, e);
    if (e->spec) {
        os_release(g->os, e->spec);
    }
    *e = {};
}

// Room for extra bytes more: images let go, the least recently wanted
// first, never keep, one in flight, or one wanted this frame or the
// last. It may stay over budget meanwhile.
static void inlinefit(Gui *g, InlineImg *keep, iz extra)
{
    Inlines *m   = &g->inl;
    i64      now = g->total.frames;
    while (m->bytes+extra > INLINE_BUDGET) {
        InlineImg *old = 0;
        for (i32 i = 0; i < INLINE_SLOTS; i++) {
            InlineImg *e = &m->imgs[i];
            if (e==keep || e->r || (!e->raw && !e->tex) || e->used>=now-1) {
                continue;
            } else if (!old || e->used<old->used) {
                old = e;
            }
        }
        if (!old) {
            break;
        }
        inlinefree(g, old);
    }
}

static InlineImg *inlinefind(Gui *g, u64 key, u64 host, Str path)
{
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &g->inl.imgs[i];
        if (e->state && e->key==key && e->host==host && inlinepath(e)==path) {
            return e;
        }
    }
    return 0;
}

// A new entry, to read, in a free slot or the least recently wanted's,
// not one in flight or wanted this frame or the last: what is drawn each
// frame keeps its slot while a layout past INLINE_SLOTS images asks for
// more, which show their alt text. Null if there is none.
static InlineImg *inlinemake(Gui *g, u64 key, u64 host, Str path, iz rootlen)
{
    if (path.len > INLINE_PATHMAX) {
        return 0;
    }
    i64        now = g->total.frames;
    InlineImg *old = 0;
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &g->inl.imgs[i];
        if (!e->state) {
            old = e;
            break;
        } else if (e->r || e->used>=now-1) {
            continue;
        } else if (!old || e->used<old->used) {
            old = e;
        }
    }
    if (!old) {
        return 0;
    }
    inlinefree(g, old);
    old->key     = key;
    old->host    = host;
    old->pathlen = (i32)path.len;
    copybytes(old->path, path.data, path.len);
    old->rootlen = rootlen;
    old->state   = INL_NEW;
    old->used    = now;
    InlineDim *k = inlinedim(g, key);
    if (k) {
        old->w = k->w;  // its box, while it is read
        old->h = k->h;
        old->d = k->d;
    }
    return old;
}

// Where an image's source is from where its text is (at).
static InlineAt inlineat(Gui *g, Arena *a, ImgWhere *at, Str src)
{
    InlineAt r = {};
    if (src.len>INLINE_PATHMAX || at->base.len>INLINE_PATHMAX) {
        r.toolong = 1;  // no such path here: its alt text, resolved in no time
        return r;
    }
    FileRef ref = fileref(a, src);
    if (ref.kind != FREF_PATH) {
        return r;
    }
    GuiHost *h    = filehost(g, at->host);
    Str      home = h ? h->home : g->main ? g->main->home : Str{};
    FilePath p    = filepath(a, ref, at->base, home, at->win, 1);
    r.rootlen = -1;
    if (p.path.len) {
        // Below the folder, by its parts' bytes, as inline code's
        Str root = normpath(a, at->base, ".", at->win);
        for (; root.len && issep(root[root.len-1], at->win); root.len--) {}
        r.rootlen = root.len;
    } else {
        p = filepath(a, ref, at->base, home, at->win, 0);
        if (!p.path.len) {
            return r;
        }
    }
    Str path = p.path;
    if (path.len > INLINE_PATHMAX) {
        // Short parts, long together: no entry holds it (inlinemake)
        r.toolong = 1;
        return r;
    }
    r.path = path;
    r.key  = inlinekey(PHONEPAGE ? (u64)at->seq : at->host, path);
    r.kind = fileimgname(path) ? INLAT_IMAGE :
             path.len>4 && equalfold(cuthead(path, path.len-4), ".svg") ? INLAT_SVG :
             INLAT_OTHER;
    return r;
}

// The box an image's texture fits, in a room width wide.
static InlineRoom inlineroom(Gui *g, f32 width)
{
    InlineRoom r  = {};
    f32        fb = ImGui::GetIO().DisplayFramebufferScale.x;
    r.unit = g->scale * g->zoom;
    r.fb   = fb>0 ? fb : 1;
    r.maxw = width>1 ? width : 1;
    r.maxh = (f32)IMG_INLINEH * r.unit;
    return r;
}

static ImgFit inlinefitroom(InlineImg *e, InlineRoom *r)
{
    return imgfit(e->w, e->h, e->d, r->unit, r->fb, r->maxw, r->maxh, IMG_TEXMAX);
}

// What a text shows for an image, its source src, from where the text
// is (at), in a room width wide; its entry wanted, made if new and it
// may be read by itself.
static InlineShow inlineshow(Gui *g, Arena *a, ImgWhere *at, Str src, f32 width)
{
    InlineShow r = {};
    r.at   = inlineat(g, a, at, src);
    r.room = inlineroom(g, width);
    switch (r.at.kind) {
    case INLAT_NONE:  return r;
    case INLAT_SVG:   r.kind = INLS_SVG;    return r;
    case INLAT_OTHER: r.kind = INLS_OTHER;  return r;
    }
    b32        ok = r.at.rootlen>=0 || inlineallowed(g, r.at.key);
    InlineImg *e  = inlinefind(g, r.at.key, at->host, r.at.path);
    if (!e && !ok) {
        r.kind = INLS_OUTSIDE;
        return r;
    } else if (!e) {
        // Shown on a click once: through links, wherever its text is
        iz rootlen = inlineallowed(g, r.at.key) ? -1 : r.at.rootlen;
        e = PHONEPAGE && !at->seq ? 0 : inlinemake(g, r.at.key, at->host, r.at.path, rootlen);
        if (e && PHONEPAGE) {
            e->spec = os_reserve(g->os, 4096 + src.len + at->base.len);
            Arena k = e->spec ? newarena(e->spec) : Arena{};
            e->code = e->spec ? clone(&k, src) : Str{};
            e->base = e->spec ? clone(&k, at->base) : Str{};
            e->seq  = at->seq;
        }
        if (!e) {
            // Laid out again once one is made, as a message is anyway
            // once it's in the log
            g->inl.missed |= !PHONEPAGE || at->seq;
            return r;  // no room: its alt text
        }
    }
    r.e     = e;
    e->used = g->total.frames;
    if (e->room.unit<=0 || r.room.maxw>e->room.maxw) {
        e->room = r.room;  // the largest wanted this frame
    }
    switch (e->state) {
    case INL_ASK:
        r.kind = INLS_OUTSIDE;
        break;
    case INL_FAILED:
        r.kind = INLS_FAILED;
        break;
    default:
        if (e->w > 0) {
            r.kind = INLS_BOX;
            r.fit  = inlinefitroom(e, &r.room);
        }
    }
    return r;
}

// Measure.image: an image's box in a text laid out from where the text
// is (at), width wide, asked for to be read if it may be (layout.cpp).
static ImgBox inlinebox(void *ctx, ImgWhere *at, Str src, f32 width)
{
    Gui   *g = (Gui *)ctx;
    Arena  a = inlinescratch(g);
    ImgBox r = {};
    if (!a.beg) {
        return r;
    }
    InlineShow sh = inlineshow(g, &a, at, src, width);
    Hash64     h  = {(u64)sh.kind + 1};
    if (sh.kind == INLS_BOX) {
        r.w = sh.fit.w;
        r.h = sh.fit.h;
        hashword(&h, (u64)sh.fit.dw);
        hashword(&h, (u64)sh.fit.dh);
        hashword(&h, (u64)(sh.room.fb*100 + 0.5f));
    } else if (sh.kind != INLS_TEXT) {
        r.note = 1;
    }
    r.key = hashfinal(&h);
    return r;
}


// Reading

static Str const chartbigwhy = "too much data";  // a chart's file past its max
static void chartdatarun(FsCall *, GfsImage *, Arena);

// A worker's read and decode (GFS_IMAGE): the file at c->arg, unless
// its bytes are given, decoded, its texture's pixels shrunk to its room,
// all in the job's Region past its GfsImage.
static void inlinerun(FsCall *c)
{
    GfsImage *j = (GfsImage *)c->ctx;
    Arena     w = j->work;
    c->res = j;
    if (j->read) {
        Str path = c->arg;
        if (!fsat(c, path, 1)) {
            j->err = "The file system is not responding";
            return;
        } else if (j->rootlen>=0 && os_haslink(c->os, w, path, j->rootlen+1)) {
            j->link = 1;
            return;
        }
        if (j->check) {
            Stat st = filestat(c->os, w, path);
            if (st.type==STAT_FILE &&
                    !filechanged(j->size, j->mtime, j->readat, st.size, st.mtime)) {
                j->same = 1;
                return;
            }
        }
        FileRead rd = filereadall(c, c->os, w, path, j->buf, j->max, 1);
        if (rd.err.len) {
            j->err = fswhy(rd.err);
            return;
        } else if (rd.toobig) {
            j->err = j->chart ? chartbigwhy : filebigwhy();
            return;
        }
        j->data    = {j->buf, rd.len};
        j->osize   = rd.size;
        j->omtime  = rd.mtime;
        j->oreadat = rd.readat;
        fsbeat(c);
    }
    if (j->chart) {
        chartdatarun(c, j, w);
        return;
    }
    Image p = imgdecode(&w, j->data, IMG_MAXPIXELS);
    fsbeat(c);
    if (p.err.data) {
        j->err = p.err;
        return;
    }
    j->w = p.width;
    j->h = p.height;
    j->d = imagedensity(j->name, j->data);
    InlineRoom *r = &j->room;
    ImgFit      f = imgfit(p.width, p.height, j->d, r->unit, r->fb, r->maxw, r->maxh,
                           IMG_TEXMAX);
    j->tw   = f.tw;
    j->th   = f.th;
    j->rgba = f.tw==p.width && f.th==p.height ? p.rgba
                                              : shrink(&w, p.rgba, p.width, p.height, f.tw, f.th);
}

// A Region for a read and decode, its GfsImage at the start, then the
// file's buffer, then the decoder's room. Null if there is no memory.
static GfsImage *inlinejob(Gui *g, InlineImg *e)
{
    Region *r = os_reserve(g->os, IMG_REGION);
    if (!r) {
        return 0;
    }
    Arena     a = newarena(r);
    GfsImage *j = alloc<GfsImage>(&a);
    j->name    = clone(&a, inlinepath(e));
    j->rootlen = e->rootlen;
    j->room    = e->room;
    j->max     = IMG_FILEMAX;
    j->buf     = allocbytes(&a, j->max);
    j->work    = a;
    e->r   = r;
    e->job = j;
    return j;
}

static void inlinefailed(Gui *, InlineImg *, Str);
static GfsImage *chartjob(Gui *, InlineImg *);
static void chartmade(Gui *, InlineImg *, GfsImage *);

// Put the entry's job on the window's pool: its read if read, else its
// bytes' decode. One the pool refuses fails as an answer would.
static void inlineput(Gui *g, InlineImg *e, b32 read)
{
    GfsImage *j    = e->job;
    Str       path = inlinepath(e);
    j->read = read;
    FsPut put = {};
    put.id    = ++g->nextid;
    put.kind  = GFS_IMAGE;
    put.run   = inlinerun;
    put.ctx   = j;
    put.own   = e->r;
    put.drop  = guifsdrop;
    put.arg   = read ? path : Str{};
    put.paths = read ? Slice<Str>{&path, 1, 1} : Slice<Str>{};
    e->id     = put.id;  // first: an inline job is answered in guifsput
    e->pooled = 1;
    Str why = {};
    if (!guifsput(g, &put, &why)) {
        e->pooled = 0;  // refused: its Region is still the entry's
        inlineabandon(g, e);
        inlinefailed(g, e, fswhy(why));
    }
}

static void inlinerequest(Gui *g, InlineImg *e);
static void pagepicture(Gui *, InlineImg *);  // phonepage.cpp

// Start what a wanted entry needs: its read; a check, stale; or its
// texture made again for this frame's box.
static void inlinestart(Gui *g, InlineImg *e, b32 check, b32 again)
{
    if (PHONEPAGE) {
        e->r = os_reserve(g->os, 4096);
        if (!e->r || !e->code.len) {
            if (e->r) os_release(g->os, e->r);
            e->r = 0;
            inlinefailed(g, e, "There is no memory to show it");
            return;
        }
        e->id     = ++g->nextid;
        e->pooled = 1;
        g->inl.jobs++;
        pagepicture(g, e);
        return;
    }
    GfsImage *j = e->chart ? chartjob(g, e) : inlinejob(g, e);
    if (!j) {
        e->state = INL_FAILED;
        inlinewhy(e, "There is no memory to show it");
        e->stale = 0;
        inlinemoved(g);
        return;
    }
    g->inl.jobs++;
    if (again) {
        j->again = 1;
        j->data  = clone(&j->work, e->data);  // the window keeps its own
        inlineput(g, e, 0);
        return;
    }
    e->checked = os_time(g->os);
    e->stale   = 0;
    e->check   = check;
    j->check   = check;
    j->size    = e->size;
    j->mtime   = e->mtime;
    j->readat  = e->readat;
    if (!e->host) {
        inlineput(g, e, 1);
        return;
    }
    e->off   = 0;
    e->ts    = 0;
    e->again = 0;
    e->lost  = 0;
    inlinerequest(g, e);
}

// The read there ended: its entry as it was, tried again as wanted.
static void inlineend(Gui *g, InlineImg *e)
{
    inlineabandon(g, e);
    e->stale = 1;
    scheddirty(&g->sched);
}

// A read failed, saying why: an image shown is let go, as its file is
// gone or no longer an image, unless only the pool was busy or stuck,
// then shown as it was. Either way that is tried again as wanted, past
// FILES_GAP (inlineneeds).
static void inlinefailed(Gui *g, InlineImg *e, Str why)
{
    b32 passing = why=="The file system is busy: try again" ||
                  why=="The file system is not responding";
    if (passing) {
        e->stale = 1;  // else as it is: marked meanwhile, checked again
    }
    if (e->state==INL_READY && passing) {
        return;
    }
    iz  n   = why.len<INLINE_ERRMAX ? why.len : (iz)INLINE_ERRMAX;
    b32 was = e->state==INL_FAILED && inlineerr(e)==takehead(why, n);  // no news
    inlineunload(g, e);
    e->state = INL_FAILED;
    inlinewhy(e, why);
    if (!was) {
        inlinemoved(g);
    }
}

// What came: the image of its job, its texture made, its file's bytes
// kept (unless made again from them), as read here or there.
static void inlinemade(Gui *g, InlineImg *e, GfsImage *j)
{
    b32 keep = j->again && e->raw;
    iz  tex  = (iz)j->tw * j->th * 4;
    iz  had  = (e->tex ? (iz)e->tw*e->th*4 : 0) + (keep ? 0 : e->data.len);
    inlinefit(g, e, tex + (keep ? 0 : j->data.len) - had);
    GuiTex *t = newtex(g, j->rgba, j->tw, j->th);
    Region *r = keep ? 0 : os_reserve(g->os, j->data.len + 4096);
    if (!t || (!keep && !r)) {
        if (t) killtex(g, t);
        if (r) os_release(g->os, r);
        inlinefailed(g, e, "There is no memory to show it");
        return;
    }
    if (keep) {
        if (e->tex) {
            g->inl.bytes -= (iz)e->tw * e->th * 4;
            killtex(g, e->tex);
        }
    } else {
        inlineunload(g, e);
        Arena k = newarena(r);
        e->raw  = r;
        e->data = clone(&k, j->data);
        g->inl.bytes += e->data.len;
    }
    // Its box laid out again only if it changed: a new entry's may be
    // known already (InlineDim), and it shows a box while read; but a
    // text that found no slot for it, or another, laid it out as text
    b32 moved = (e->state!=INL_READY && e->state!=INL_NEW) || g->inl.missed ||
                e->w!=j->w || e->h!=j->h || e->d!=j->d;
    e->tex   = t;
    e->tw    = j->tw;
    e->th    = j->th;
    e->w     = j->w;
    e->h     = j->h;
    e->d     = j->d;
    e->state = INL_READY;
    g->inl.bytes += tex;
    g->inl.loads++;
    inlineremember(g, e);
    if (moved) {
        inlinemoved(g);
    }
    scheddirty(&g->sched);
}

// Charts' data

// A chart's data, read (GFS_IMAGE's worker, on j->chart): its spec
// parsed again and the rows it reads loaded, in w. The rest of w, past
// the rows, the window's thread takes as scratch to copy them.
static void chartdatarun(FsCall *c, GfsImage *j, Arena w)
{
    // arenalint: carve ok: parsing and loading check what fits, the
    // rest "too much data"; no reader is given it
    Arena      s   = carve(&w, CHART_SCRATCH);
    Str        why = {};
    ChartSpec *sp  = chartparse(&w, s, j->code, j->lang, &why);
    fsbeat(c);
    ChartTable *t = sp ? chartload(&w, s, sp, j->data, &why) : 0;
    fsbeat(c);
    if (!t) {
        j->err = why.len ? why : chartbigwhy;
        return;
    }
    j->table = t;
    j->work  = w;
}

// A Region for a chart's data's read and load, its GfsImage at the
// start, then the file's buffer, then the worker's room. Null if there
// is no memory.
static GfsImage *chartjob(Gui *g, InlineImg *e)
{
    Region *r = os_reserve(g->os, CHART_REGION);
    if (!r) {
        return 0;
    }
    Arena     a = newarena(r);
    GfsImage *j = alloc<GfsImage>(&a);
    j->name    = clone(&a, inlinepath(e));
    j->rootlen = e->rootlen;
    j->chart   = 1;
    j->code    = clone(&a, e->code);
    j->lang    = e->lang;
    j->max     = CHART_CSVMAX;  // JSON's smaller max is chartload's
    j->buf     = allocbytes(&a, j->max);
    j->work    = a;
    e->r   = r;
    e->job = j;
    return j;
}

// The bytes a copy of t needs at most (charttablecopy): its strings
// counted each time, though equal ones share their bytes.
static iz charttablesize(ChartTable *t)
{
    iz n = (iz)sizeof(ChartTable) + (iz)t->ncols*(iz)sizeof(ChartCol) + 256;
    for (i32 i = 0; i < t->ncols; i++) {
        ChartCol *c = t->cols + i;
        n += c->num ? t->nrows*(iz)sizeof(f64) + 64 : 0;
        if (c->str) {
            n += t->nrows*(iz)sizeof(Str) + 64;
            for (iz k = 0; k < t->nrows; k++) {
                n += c->str[k].len;
            }
        }
    }
    return n;
}

// A copy of t's rows in perm, equal strings sharing their bytes as in
// t, which scratch keeps track of.
static ChartTable *charttablecopy(Arena *perm, Arena scratch, ChartTable *t)
{
    ChartTable *r    = alloc<ChartTable>(perm);
    Map<Str>   *seen = 0;
    r->ncols = t->ncols;
    r->nrows = t->nrows;
    r->cols  = alloc<ChartCol>(perm, t->ncols);
    for (i32 i = 0; i < t->ncols; i++) {
        ChartCol *c = t->cols + i;
        ChartCol *d = r->cols + i;
        d->type  = c->type;
        d->found = c->found;
        if (c->num) {
            d->num = alloc<f64>(perm, t->nrows);
            copybytes(d->num, c->num, t->nrows*(iz)sizeof(f64));
        }
        if (!c->str) {
            continue;
        }
        d->str = alloc<Str>(perm, t->nrows);
        for (iz k = 0; k < t->nrows; k++) {
            Str v = c->str[k];
            if (!v.data) {
                continue;  // null
            } else if (!v.len) {
                d->str[k] = Str("");
                continue;
            }
            Str *got = upsert(&seen, v, &scratch);
            if (!got->data) {
                *got = clone(perm, v);
            }
            d->str[k] = *got;
        }
    }
    return r;
}

// What came of a chart's data's read: its rows, copied out of its job's
// Region into one of their own, a new version of its table.
static void chartmade(Gui *g, InlineImg *e, GfsImage *j)
{
    iz need = charttablesize(j->table);
    inlinefit(g, e, need - e->data.len);
    Region *r = os_reserve(g->os, need + 4096);
    if (!r) {
        inlinefailed(g, e, "There is no memory to show it");
        return;
    }
    inlineunload(g, e);
    Arena k = newarena(r);
    e->table = charttablecopy(&k, j->work, j->table);
    e->raw   = r;
    e->data  = {(u8 *)r->base, k.beg - r->base};  // what it holds, for the budget
    e->ver   = ++g->chart.vers;
    e->state = INL_READY;
    g->inl.bytes += e->data.len;
    inlinemoved(g);  // a new version: its chart prepared again
    scheddirty(&g->sched);
}

// The script has a picture that pagepicture asked for: rgba, tw by th, of
// an image w by h, or err says why not.
static void pagepicturedone(Gui *g, i64 id, u8 *rgba, i32 tw, i32 th, i32 w, i32 h, Str err)
{
    InlineImg *e = 0;
    for (i32 i = 0; id && !e && i < INLINE_SLOTS; i++) {
        e = g->inl.imgs[i].id==id ? &g->inl.imgs[i] : 0;
    }
    if (!e) {
        return;
    }
    inlineabandon(g, e);
    if (rgba) {
        GfsImage j = {};
        j.rgba = rgba;
        j.tw   = tw;
        j.th   = th;
        j.w    = w;
        j.h    = h;
        j.d    = imagedensity(inlinepath(e), {});
        inlinemade(g, e, &j);
    } else {
        inlinefailed(g, e, err.len ? err : Str("it can't be shown"));
    }
    scheddirty(&g->sched);
}

// The window's pool answered an entry's job (GFS_IMAGE), back its
// worker's own answer, else the pool's, err, its Region the pool's then.
static void inlinelocal(Gui *g, FsJob *job, b32 back, Str err)
{
    InlineImg *e = 0;
    for (i32 i = 0; !e && i < INLINE_SLOTS; i++) {
        InlineImg *k = &g->inl.imgs[i];
        e = k->id==job->put.id && k->pooled ? k : 0;
    }
    if (!e) {
        if (back && job->put.own) {
            os_release(g->os, (Region *)job->put.own);  // given up
        }
        return;
    }
    GfsImage *j = e->job;
    Region   *r = e->r;
    e->id     = 0;
    e->pooled = 0;
    e->r      = 0;
    e->job    = 0;
    g->inl.jobs--;
    if (!back) {
        inlinefailed(g, e, fswhy(err.len ? err : fsstuck));
        scheddirty(&g->sched);
        return;  // its Region is the pool's
    }
    if (j->link) {
        inlineunload(g, e);
        e->state = INL_ASK;
        inlinemoved(g);
    } else if (j->same) {
        // as it was
    } else if (j->err.data) {
        inlinefailed(g, e, j->err);
    } else {
        if (j->read) {
            e->size   = j->osize;
            e->mtime  = j->omtime;
            e->readat = j->oreadat;
        }
        if (e->chart) {
            chartmade(g, e, j);
        } else {
            inlinemade(g, e, j);
        }
    }
    e->check = 0;
    os_release(g->os, r);
    scheddirty(&g->sched);
}

// Ask for the next part of a read there.
static void inlinerequest(Gui *g, InlineImg *e)
{
    GuiHost *h = filehost(g, e->host);
    if (filehostwhy(h).len) {
        inlineend(g, e);  // read once its host is back
        return;
    }
    Str   path = inlinepath(e);
    i64   want = e->job->max - e->off;
    Arena a    = newarena(g->cmdr);
    Buf   b(&a, 256 + 6*path.len);
    EvOut w = cmdopen(g, &b, CMD_FSREAD, 0, h);
    putkey(&w.json, "path");
    putstr(&w.json, path);
    putkey(&w.json, "off");
    putint(&w.json, e->off);
    putkey(&w.json, "max");
    putint(&w.json, want<FILES_PART ? want : (i64)FILES_PART);
    if (e->rootlen >= 0) {
        putkey(&w.json, "root");  // no links below its folder ("/" for /)
        putstr(&w.json, takehead(path, e->rootlen ? e->rootlen : 1));
    }
    e->id = g->nextid;
    cmdsend(g, &w, a);
}

// A part of a read there came, if id is one's: the next asked for, or,
// all here, decoded on the window's pool. Its first part stops a check
// of a file not changed. One reached through a link below its folder,
// as its host says (fs.read's root), waits for Show. A size or mtime
// changed meanwhile reads it again from the start, once; changed again,
// what came is kept.
static b32 inlinereply(Gui *g, Arena scratch, i64 id, Json *jr, b32 ok, Str err, i64 ts)
{
    InlineImg *e = 0;
    for (i32 i = 0; id && !e && i < INLINE_SLOTS; i++) {
        InlineImg *k = &g->inl.imgs[i];
        e = k->id==id && !k->pooled && k->host ? k : 0;
    }
    if (!e) {
        return 0;
    }
    GfsImage *j = e->job;
    e->id = 0;
    if (!ok && err=="the reply was lost: try again" && e->lost<3) {
        e->lost++;
        inlinerequest(g, e);
        return 1;
    } else if (!ok && filehostwhy(filehost(g, e->host)).len) {
        inlineend(g, e);  // its host went: read once it is back
        return 1;
    } else if (!ok && err=="through a link out of its folder") {
        inlineabandon(g, e);
        inlineunload(g, e);
        e->state = INL_ASK;
        inlinemoved(g);
        return 1;
    } else if (!ok) {
        inlineabandon(g, e);
        inlinefailed(g, e, fswhy(err));
        return 1;
    }
    Unbase64 u     = unbase64(&scratch, jsonstr(jsonget(jr, "data")));
    i64      size  = jsonint(jsonget(jr, "size"), -1);
    i64      mtime = jsonint(jsonget(jr, "mtime"), 0);
    i64      next  = jsonint(jsonget(jr, "off"), -1);
    b32      more  = jsonint(jsonget(jr, "more"), 0) != 0;
    if (e->rootlen>=0 && !jsonint(jsonget(jr, "rooted"), 0)) {
        // An older engine there, which follows links past its folder
        // (fs.read's root ignored): as a link would be, Show reads it
        inlineabandon(g, e);
        inlineunload(g, e);
        e->state = INL_ASK;
        inlinemoved(g);
        return 1;
    } else if (!u.ok || size<0 || u.data.len>FILES_PART) {
        inlineabandon(g, e);
        inlinefailed(g, e, "It could not be read");
        return 1;
    }
    if (!e->ts) {
        if (e->check && !filechanged(e->size, e->mtime, e->readat, size, mtime)) {
            inlineabandon(g, e);  // as it was
            scheddirty(&g->sched);
            return 1;
        } else if (size > j->max) {
            inlineabandon(g, e);
            inlinefailed(g, e, e->chart ? chartbigwhy : filebigwhy());
            return 1;
        }
        e->ts      = ts;
        j->osize   = size;
        j->omtime  = mtime;
        j->oreadat = ts;
    }
    b32 changed = size!=j->osize || mtime!=j->omtime || next!=e->off+u.data.len;
    if (changed && !e->again) {
        e->again = 1;  // from the start, once
        e->off   = 0;
        e->ts    = 0;
        inlinerequest(g, e);
        return 1;
    } else if (changed) {
        more = 0;  // what came is kept
    } else {
        iz n = u.data.len<j->max-e->off ? u.data.len : (iz)(j->max-e->off);
        copybytes(j->buf+e->off, u.data.data, n);
        e->off += n;
    }
    if (more && u.data.len && e->off<j->max) {
        inlinerequest(g, e);
        return 1;
    }
    e->size   = changed ? e->off : j->osize;
    e->mtime  = j->omtime;
    e->readat = j->oreadat;
    j->data   = {j->buf, (iz)e->off};
    inlineput(g, e, 0);
    return 1;
}

// Files on the host of uid host may have changed as of ts, epoch ms on
// its clock (0: now), as filesstale says of tabs: each image read before
// then is checked once wanted.
static void inlinestale(Gui *g, u64 host, i64 ts)
{
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &g->inl.imgs[i];
        if (e->state && e->host==host && (!ts || ts>=e->readat)) {
            e->stale = 1;
        }
    }
}

// Its host connected again: a part in flight asked for again, as its
// reply may have gone with the link.
static void inlineagain(Gui *g, GuiHost *h)
{
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &g->inl.imgs[i];
        if (e->r && !e->pooled && e->host==h->uid) {
            inlinerequest(g, e);
        }
    }
}

// Its host's link ended: reads there in flight are lost, to be made
// again once it is back and they are wanted.
static void inlinehostend(Gui *g, GuiHost *h)
{
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &g->inl.imgs[i];
        if (e->r && !e->pooled && e->host==h->uid) {
            inlineend(g, e);
        }
    }
}

enum : i32 {  // what a wanted entry needs now (inlineneeds)
    INLN_NONE,
    INLN_READ,
    INLN_CHECK,
    INLN_AGAIN,  // its texture made again for this frame's box
};

// What a wanted entry needs now; else when to look again (epoch ms in
// *wake, if sooner). One on a host that is down waits for it.
static i32 inlineneeds(Gui *g, InlineImg *e, i64 now, i64 *wake)
{
    if (e->r || e->room.unit<=0) {
        return INLN_NONE;
    } else if (e->host && filehostwhy(filehost(g, e->host)).len) {
        return INLN_NONE;
    }
    b32 due = e->stale && now-e->checked>=FILES_GAP;
    if (e->stale && !due) {
        i64 at = e->checked + FILES_GAP;
        *wake  = !*wake || at<*wake ? at : *wake;
    }
    switch (e->state) {
    case INL_NEW:
        return INLN_READ;
    case INL_FAILED:
        return due ? INLN_READ : INLN_NONE;
    case INL_READY:
        if (due) {
            return INLN_CHECK;
        } else if (e->chart) {
            return INLN_NONE;  // rows, no texture
        }
        ImgFit f = inlinefitroom(e, &e->room);
        if (PHONEPAGE) {
            // Fetched again only for much more room, as the phone is turned
            return f.tw>e->tw+e->tw/4 && e->tw<e->w ? INLN_AGAIN : INLN_NONE;
        }
        return f.tw!=e->tw || f.th!=e->th ? INLN_AGAIN : INLN_NONE;
    }
    return INLN_NONE;
}

// At the end of a frame's drawing: what the images wanted need, started,
// the most recently wanted first, INLINE_JOBS in flight at most; parts
// there whose request slot went (REQ_MAX) asked for again. Each image's
// room was this frame's, but a new one's, till its read starts.
static void inlinepump(Gui *g)
{
    Inlines *m    = &g->inl;
    i64      now  = os_time(g->os);
    i64      wake = 0;
    f32      fb   = ImGui::GetIO().DisplayFramebufferScale.x;
    if (m->fb>0 && fb!=m->fb) {
        inlinemoved(g);  // on another display: boxes snap to its pixels
    }
    m->fb = fb;
    while (m->jobs < INLINE_JOBS) {
        InlineImg *best = 0;
        i32        need = 0;
        for (i32 i = 0; i < INLINE_SLOTS; i++) {
            InlineImg *e = &m->imgs[i];
            i32        n = e->state ? inlineneeds(g, e, now, &wake) : 0;
            if (n && (!best || e->used>best->used)) {
                best = e;
                need = n;
            }
        }
        if (!best) {
            break;
        }
        inlinestart(g, best, need==INLN_CHECK, need==INLN_AGAIN);
        if (best->state!=INL_NEW || best->r) {
            best->room = {};  // till wanted again
        }
    }
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &m->imgs[i];
        if (!PHONEPAGE && e->r && !e->pooled && e->id && !reqheld(g, e->id)) {
            inlinerequest(g, e);
        }
        if (e->state!=INL_NEW || e->r) {
            e->room = {};
        }
    }
    if (wake) {
        schedat(&g->sched, g->sched.now + (wake - now)*1000 + 1000, DUE_APP);
    }
}

// Show, on an image outside its folder: it and its like load from now
// on, for the window's life.
static void inlineallow(Gui *g, u64 key)
{
    Inlines *m = &g->inl;
    if (!inlineallowed(g, key)) {
        m->allowed[m->nallowed] = key;
        m->nallowed = (m->nallowed + 1) % INLINE_ALLOWED;
    }
    for (i32 i = 0; i < INLINE_SLOTS; i++) {
        InlineImg *e = &m->imgs[i];
        u64        k = e->chart ? inlinekey(e->host, inlinepath(e)) : e->key;
        if (k==key && e->state==INL_ASK) {
            e->state   = INL_NEW;
            e->rootlen = -1;
        }
    }
    inlinemoved(g);
}


// Drawing

// An image block drawn, recorded for the checklist (InlineSeen): its
// box, bw by bh, if one was drawn.
static void inlineseen(Gui *g, Str src, InlineShow *sh, f32 bw, f32 bh)
{
    if (!g->drive) {
        return;
    }
    Inlines    *m = &g->inl;
    u64         h = inlinekey(0, src);
    InlineSeen *s = 0;
    for (i32 i = 0; !s && i < INLINE_SEEN; i++) {
        s = m->seen[i].src==h ? &m->seen[i] : 0;
    }
    if (!s) {
        s = &m->seen[m->nseen];
        m->nseen = (m->nseen + 1) % INLINE_SEEN;
    }
    s->src   = h;
    s->frame = g->total.frames;
    s->kind  = sh->kind;
    s->key   = sh->e ? sh->e->key : 0;
    s->bw    = bw;
    s->bh    = bh;
    s->room  = sh->room;
}

static f32 inlinesnap(f32 v, f32 fb)
{
    return (f32)(i32)(v*fb + (v>=0 ? 0.5f : -0.5f)) / fb;
}

// Why an image is not shown, as its note says it.
static Str inlinenote(Arena *a, InlineShow *sh)
{
    switch (sh->kind) {
    case INLS_OUTSIDE:
        return PHONEPAGE ? Str("Outside its folder: see it at the computer")
                         : Str("Image outside the working folder:");
    case INLS_SVG:     return "An SVG image, not drawn here";
    case INLS_OTHER:   return "Not an image this can show";
    case INLS_FAILED:  break;
    default:           return {};
    }
    Str why = inlineerr(sh->e);
    Buf b(a, 64 + why.len);
    print(&b, "Cannot show the image: ");
    if (why.len) {
        putbyte(&b, (u8)(why[0]>='A' && why[0]<='Z' ? why[0]+0x20 : why[0]));
        print(&b, cuthead(why, 1));
    }
    return finish(&b);
}

static void pagepicturewhole(Gui *, InlineImg *);  // phonepage.cpp

static Str inlinetip(Arena *a, InlineImg *e)
{
    if (e->state != INL_READY) {
        return "Loading the image...";
    }
    Buf b(a, 96);
    print(&b, (i64)e->w);
    print(&b, "\xc3\x97");  // x
    print(&b, (i64)e->h);
    print(&b, " pixels");
    if (e->d != 1) {
        print(&b, " (");
        printfloat(&b, e->d, 2);
        print(&b, "x)");
    }
    print(&b, ": open it in Files");
    return finish(&b);
}

// An image block of message msg (DOC_IMAGE), placed at pl in a text
// from origin, as inlineshow says now: its texture in its box, or a
// placeholder while it is read, tinted if selected; or under its alt
// text, why it is not shown. Unless still (a tail's), a button over the
// image opens it in Files, of session s's root (null for the window's),
// its menu copies it or its path, and it is named by its alt text;
// Show, by a note of one outside its folder, loads it. Drawn only as
// laid out: a box laid out at another size, or a note on no line, is
// left for the frame its change asked for.
static void drawinline(Gui *g, Arena scratch, ImDrawList *dl, ImDrawListSplitter *sp,
                       GuiSession *s, ImgWhere *at, Doc *d, i32 msg, Placed *pl,
                       ImVec2 origin, Range sel, f32 alpha, b32 still)
{
    DocBlock    *b  = &d->blocks[pl->block];
    BlockLayout *bl = pl->bl;
    if (b->type!=DOC_IMAGE || !at || !bl->lines.len || !bl->runs.len) {
        return;
    }
    Arena      a   = scratch;
    Str        src = d->links[b->img];
    Spacing    spc = spacing(&g->measure);
    f32        x0  = blockindent(&spc, b);
    f32        rm  = blockroom(&spc, b, bl->width);
    InlineShow sh  = inlineshow(g, &a, at, src, rm);
    Line      *l0  = &bl->lines[0];
    f32        fb  = sh.room.fb;
    ImVec2     p0  = v2(inlinesnap(origin.x + x0, fb), inlinesnap(origin.y + pl->y, fb));
    Str        alt = blocktext(&a, d, b);
    Palette   *pal = g->pal;

    if (sh.kind == INLS_BOX) {
        InlineImg *e  = sh.e;
        if (!(bl->runs[0].flags&RUN_NODRAW) || l0->h!=sh.fit.h) {
            return;  // laid out otherwise, as its next frame will not be
        }
        ImVec2 p1 = v2(p0.x + sh.fit.w, p0.y + sh.fit.h);
        sp->SetCurrentChannel(dl, CH_TEXT);
        if (e->state==INL_READY && e->tex) {
            dl->AddImage(e->tex->td.GetTexRef(), p0, p1, v2(0, 0), v2(1, 1),
                         fade(IM_COL32_WHITE, alpha));
            g->inl.drawn++;
        } else {
            dl->AddRectFilled(p0, p1, fade(pal->codebg, alpha));
            Str    msg  = "Loading the image...";
            ImVec4 clip = ImVec4(p0.x, p0.y, p1.x, p1.y);
            f32    sc   = g->scale;
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), v2(p0.x+6*sc, p0.y+4*sc),
                        fade(pal->dim, alpha), msg.cdata, msg.cdata+msg.len, 0, &clip);
        }
        b32 selected = !poseq(sel.beg, sel.end) && sel.beg.msg<=msg && msg<=sel.end.msg;
        i32 s0 = sel.beg.msg<msg ? 0 : sel.beg.off;
        i32 s1 = sel.end.msg>msg ? 0x7fffffff : sel.end.off;
        if (selected && b->off0<s1 && b->off1>s0) {
            dl->AddRectFilled(p0, p1, fade(pal->sel, 0.45f*alpha));
        }
        inlineseen(g, src, &sh, sh.fit.w, sh.fit.h);
        if (g->drive) {
            namedrect(g, concat(&a, "inline ", src), p0, p1);
        }
        if (still) {
            return;
        }
        ImGui::PushID(msg);
        ImGui::PushID(pl->block);
        ImGui::SetCursorScreenPos(p0);
        b32 open = ImGui::InvisibleButton("##inline", v2(sh.fit.w, sh.fit.h));
        axrole(g, AX_IMAGE);
        axname(g, alt.len ? alt : basename(sh.at.path));
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        itemtip("%s", cstr0(&a, inlinetip(&a, e)));
        if (PHONEPAGE) {
            if (open) {
                pagepicturewhole(g, e);
            }
            ImGui::PopID();
            ImGui::PopID();
            return;
        }
        if (open) {
            navjump(g);
            filelinkgo(g, s, e->host, sh.at.path, at->win, 0, 0, {});
        }
        if (uirclicked(g)) {
            ImGui::OpenPopup("##inlinemenu");
        }
        if (ImGui::BeginPopup("##inlinemenu", ImGuiWindowFlags_AlwaysAutoResize|
                              ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoSavedSettings)) {
            if (menutip(g, &a, "Open in Files", {}, "Show the image in the Files pane")) {
                navjump(g);
                filelinkgo(g, s, e->host, sh.at.path, at->win, 0, 0, {});
            }
            Str why = e->state==INL_READY && e->data.len ? Str{} : Str("It is not read yet");
            if (menutip(g, &a, "Copy image", why, "Put the image on the clipboard")) {
                imgcopy(g, e->data);
            }
            if (menutip(g, &a, "Copy path", {}, "Put the image's path on the clipboard")) {
                ImGui::SetClipboardText(cstr0(&a, sh.at.path));
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        ImGui::PopID();
        return;
    }

    Str note = inlinenote(&a, &sh);
    if (!note.len || bl->lines.len<2) {
        if (sh.kind == INLS_TEXT) {
            inlineseen(g, src, &sh, 0, 0);  // its alt text
        }
        return;
    }
    inlineseen(g, src, &sh, 0, 0);
    Line       *ln = &bl->lines[bl->lines.len-1];
    ImFontBaked *bk = stylebaked(&g->fonts, STYLE_DIM);
    ImVec2      at0 = v2(origin.x + x0, origin.y + pl->y + ln->y + ln->base - bk->Ascent);
    ImFont     *font = stylefont(&g->fonts, STYLE_DIM);
    f32         size = stylesize(&g->fonts, STYLE_DIM);
    u32         col  = fade(sh.kind==INLS_FAILED ? pal->bad : pal->dim, alpha);
    sp->SetCurrentChannel(dl, CH_TEXT);
    dl->AddText(font, size, at0, col, note.cdata, note.cdata+note.len);
    if (PHONEPAGE) {
        return;
    } else if ((sh.kind!=INLS_OUTSIDE && sh.kind!=INLS_SVG) || still) {
        return;
    }
    // Its button after it: Show, or an SVG's Open in browser
    f32 w = measure(&g->measure, STYLE_DIM, note) + 0.4f*spc.em;
    ImGui::PushID(msg);
    ImGui::PushID(pl->block);
    ImGui::SetCursorScreenPos(v2(origin.x + x0 + w, origin.y + pl->y + ln->y));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(4*g->scale, 0));
    if (sh.kind == INLS_OUTSIDE) {
        b32 show = ImGui::SmallButton("Show");
        itemnamed(g, concat(&a, "inline show ", src));
        itemtip("%s", cstr0(&a, concat(&a, "Load and show ", sh.at.path)));
        if (show) {
            inlineallow(g, sh.at.key);
        }
    } else {
        Str here = {};
        Str why  = browsewhy(g, &a, at->host, sh.at.path, &here);
        ImGui::BeginDisabled(why.len > 0);
        b32 open = ImGui::SmallButton("Open in browser");
        ImGui::EndDisabled();
        itemnamed(g, concat(&a, "inline browser ", src));
        whytip(why.len ? why : browsetip(g, &a, at->host, sh.at.path, here));
        if (open) {
            browseopen(g, a, at->host, sh.at.path);
        }
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    ImGui::PopID();
}
