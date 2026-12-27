// Debugging plugins, the window's side: the Debug pane, and in Files a
// column beside a source's line numbers
//
// The pane has the plugins of the shown session's engine that are being
// debugged: what is stopped, its stack, breakpoints and sources, and the
// buttons that step it. In Files, a source of one takes breakpoints in
// the column, by a click or F9, and shows there where a call is stopped.
//
// An engine says by one record that something has changed (EV_DEBUG), and
// is then asked what is so (debughost.cpp). That is all the state there
// is: a button only sends a command, and what it did shows with the next
// answer. Every engine that can debug is asked as it comes up, by which
// it knows this window for one that may, and ends debugging as the last
// of them goes; and so that a stop is heard of whichever session shows.
//
// A stop of the shown session, or of none, shows itself: Files comes
// forward at the line, without the focus, which stays with whatever the
// user types in (paneraise). One of another session waits for the user to
// go there: a toast, its row in Sessions and the pane say so.
//
// Of the frame picked in the stack, the pane shows the variables, its
// source's globals, and what the watches are there. What is open of them is
// the window's to know, by their paths, and so stays open from stop to stop.
//
// The pane also runs a call of the user's own, of one of the plugin's
// tools or its judging, with the arguments that its latest call had until
// the user edits them. What it stops at shows as any call's does.
//
// A plugin delivered to a remote engine has its sources here. The window
// then finds them by this computer's engine, and moves their breakpoints
// itself as they are built again, which the engine there can't.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    GUIDEBUG_MEM  = sizeof(iz)>4 ? (iz)1<<26 : (iz)1<<24,  // an answer's
    GUIDEBUG_LINE = GUIDEBUG_MEM/8,   // the longest answer read
    GUIDEBUG_FILE = GUIDEBUG_MEM/8,   // a file's answer's memory
};

enum : i32 {
    GUIDEBUG_ROWS  = 256,  // plugins read of an answer
    GUIDEBUG_FOUND = 16,   // plugins that a file is a source of
    GUIDEBUG_SOURCES = 1 << 16,  // sources of a plugin
    GUIDEBUG_TRIES = 3,    // asking of a file, should the answer be lost
};

enum : i64 { GUIDEBUG_AGAIN = 1000*1000 };  // µs until a lost answer is asked for again


// What an engine debugs

static GuiHost *guidebughost(Gui *g, u64 uid)
{
    GuiHost *h = g->hosts;
    for (; h && h->uid!=uid; h = h->next) {}
    return h;
}

// What a host debugs, null until it has said.
static GuiDebug *guidebugof(GuiHost *h)
{
    return h && h->debug && h->debug->got ? h->debug : 0;
}

static DebugRow *guidebugrow(GuiDebug *d, Str name)
{
    for (iz i = 0; d && i<d->rows.len; i++) {
        if (d->rows[i].name == name) {
            return &d->rows[i];
        }
    }
    return 0;
}

// The plugin that the pane shows and the keys act on: of those being
// debugged, the one picked, else one that is stopped, else the first.
static DebugRow *guidebugcur(Gui *g)
{
    GuiDebug *d    = guidebugof(plughost(g));
    DebugRow *r    = 0;
    i32       best = 0;
    for (iz i = 0; d && i<d->rows.len; i++) {
        DebugRow *x    = &d->rows[i];
        i32       rank = !x->on ? 0 : x->name==g->dbg.sel ? 3 : x->stop ? 2 : 1;
        r    = rank>best ? x : r;
        best = rank>best ? rank : best;
    }
    return r;
}

static Str guidebugkeep(Gui *g, Str was, Str now)  // now, in perm
{
    return was==now ? was : clone(&g->perm, now);
}

static void guidebugpick(Gui *g, Str name)
{
    g->dbg.sel = guidebugkeep(g, g->dbg.sel, name);
}

// Ask a host what it debugs. One asked already, its answer on the way, is
// asked again once that is here, as it may tell of what was before.
static void guidebugask(Gui *g, GuiHost *h)
{
    if (g->enginekind==ENGINE_FAKE || g->quitting || !h->up || !hostcap(h, "debug")) {
        return;
    }
    h->debug = h->debug ? h->debug : alloc<GuiDebug>(&g->perm);
    GuiDebug *d = h->debug;
    if (awaiting(g, d->id)) {
        d->stale = 1;
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 64);
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", "state");
    d->id    = g->nextid;
    d->stale = 0;
    d->again = 0;
    cmdsend(g, &w, a);
}

// Whether to wait before asking again, one answer having been lost: a
// frame is to come then, whatever other frames do before.
static b32 guidebugwait(Gui *g, i64 again)
{
    if (g->sched.now < again) {
        schedat(&g->sched, again, DUE_APP);
        return 1;
    }
    return 0;
}

// What a host was asked is no longer waited for: its answers may have gone
// with the link.
static void guidebuglost(Gui *g, GuiHost *h)
{
    DebugPane *p = &g->dbg;
    GuiDebug  *d = h->debug;
    if (d) {
        d->id = 0;
    }
    for (iz i = 0; d && i<d->rows.len; i++) {
        d->rows[i].sent = 0;
        d->rows[i].want = 0;
    }
    for (i32 i = 0; i < countof(p->files); i++) {
        DebugFile *f = &p->files[i];
        f->id = f->engine==h->uid ? 0 : f->id;
    }
    if (p->go.engine == h->uid) {
        p->go.id = 0;
    }
    if (p->srchost == h->uid) {
        p->srcid    = 0;
        p->srcloads = -1;
    }
    if (p->calls.engine == h->uid) {
        p->calls.id     = 0;
        p->calls.engine = 0;
    }
    if (p->ran.engine == h->uid) {
        p->ran.id = 0;
    }
    if (p->values.asked.engine == h->uid) {
        p->values.id           = 0;
        p->values.asked.engine = 0;
    }
    p->runid = p->runhost==h->uid ? 0 : p->runid;
    p->addid = p->addhost==h->uid ? 0 : p->addid;
}

// Forget what a host debugged: it is another now, whose stops and loads
// count from one again.
static void guidebuganew(Gui *g, GuiHost *h)
{
    guidebuglost(g, h);
    if (h->debug) {
        h->debug->stale    = 0;
        h->debug->got      = 0;
        h->debug->again    = 0;
        h->debug->born     = 0;
        h->debug->followed = 0;
        h->debug->rows     = {};
    }
    g->dbg.srchost = g->dbg.srchost==h->uid ? 0 : g->dbg.srchost;
    for (i32 i = 0; i < countof(g->dbg.files); i++) {
        DebugFile *f = &g->dbg.files[i];
        f->engine = f->engine==h->uid ? 0 : f->engine;
    }
    for (i32 i = 0; i < countof(g->dbg.places); i++) {
        DebugPlace *p = &g->dbg.places[i];
        p->engine = p->engine==h->uid ? 0 : p->engine;
    }
    for (i32 i = 0; g->dbg.opened && i<DEBUG_OPENED; i++) {
        DebugOpened *o = &g->dbg.opened[i];
        o->engine = o->engine==h->uid ? 0 : o->engine;
    }
    DebugValues *v = &g->dbg.values;
    g->dbg.calls.engine = g->dbg.calls.engine==h->uid ? 0 : g->dbg.calls.engine;
    g->dbg.ran.engine   = g->dbg.ran.engine==h->uid   ? 0 : g->dbg.ran.engine;
    v->asked.engine     = v->asked.engine==h->uid     ? 0 : v->asked.engine;
    v->at.engine        = v->at.engine==h->uid        ? 0 : v->at.engine;
}

// A host is up, or up again, maybe as another process (anew).
static void guidebugup(Gui *g, GuiHost *h, b32 anew)
{
    if (anew) {
        guidebuganew(g, h);
    } else {
        guidebuglost(g, h);
    }
    guidebugask(g, h);
}

static i32 guidebugint(Json *j, i32 dflt)  // a line, say
{
    i64 n = jsonint(j, dflt);
    return n<-1 ? -1 : n>0x7fffffff ? 0x7fffffff : (i32)n;
}

static iz guidebuglen(Json *list, iz most)
{
    iz n = jsonlen(list);
    return n<most ? n : most;
}

static void guidebugread(Arena *m, DebugRow *r, Json *k)
{
    r->name     = clone(m, jsonstr(jsonget(k, "name")));
    r->from     = clone(m, jsonstr(jsonget(k, "from")));
    r->problem  = clone(m, jsonstr(jsonget(k, "problem")));
    r->why      = clone(m, jsonstr(jsonget(k, "why")));
    r->failed   = jsonflag(jsonget(k, "failed"), 0);
    r->on       = jsonflag(jsonget(k, "on"), 0);
    r->debugged = jsonflag(jsonget(k, "debugged"), 0);
    r->loading  = jsonflag(jsonget(k, "loading"), 0);
    r->next     = jsonflag(jsonget(k, "next"), 0);
    r->called   = jsonint(jsonget(k, "called"), 0);
    r->run      = jsonint(jsonget(jsonget(k, "run"), "id"), 0);
    r->runover  = jsonflag(jsonget(jsonget(k, "run"), "over"), 0);

    Json *list = jsonget(k, "breaks");
    iz    n    = guidebuglen(list, DBG_BREAKS);
    r->breaks = {alloc<DebugBreak>(m, n), n, n};
    Json *x = list->child;
    for (iz i = 0; i < n; i++, x = x->next) {
        DebugBreak *b = &r->breaks[i];
        b->id     = jsonint(jsonget(x, "id"), 0);
        b->source = clone(m, jsonstr(jsonget(x, "source")));
        b->file   = clone(m, jsonstr(jsonget(x, "file")));
        b->text   = clone(m, jsonstr(jsonget(x, "text")));
        b->line   = guidebugint(jsonget(x, "line"), 0);
        b->at     = guidebugint(jsonget(x, "at"), -1);
        b->off    = jsonflag(jsonget(x, "off"), 0);
    }

    list = jsonget(k, "watches");
    n    = guidebuglen(list, DBG_WATCH);
    r->watches = {alloc<DebugWatch>(m, n), n, n};
    x = list->child;
    for (iz i = 0; i < n; i++, x = x->next) {
        r->watches[i].id   = jsonint(jsonget(x, "id"), 0);
        r->watches[i].path = clone(m, utf8head(jsonstr(jsonget(x, "path")), DBG_PATH));
    }

    Json *s = jsonget(k, "stop");
    r->stop  = jsonint(jsonget(s, "id"), 0);
    r->kind  = clone(m, jsonstr(jsonget(s, "kind")));
    r->said  = clone(m, jsonstr(jsonget(s, "why")));
    r->call  = clone(m, jsonstr(jsonget(s, "call")));
    r->tool  = clone(m, jsonstr(jsonget(s, "tool")));
    r->sid   = clone(m, jsonstr(jsonget(s, "sid")));
    r->again = jsonflag(jsonget(s, "again"), 0);
    r->own   = jsonflag(jsonget(s, "run"), 0);
    r->depth = jsonint(jsonget(s, "depth"), 0);
    list = jsonget(s, "frames");
    n    = guidebuglen(list, DBG_FRAMES);
    r->frames = {alloc<DebugFrame>(m, n), n, n};
    x = list->child;
    for (iz i = 0; i < n; i++, x = x->next) {
        DebugFrame *f = &r->frames[i];
        f->func    = clone(m, jsonstr(jsonget(x, "func")));
        f->source  = clone(m, jsonstr(jsonget(x, "source")));
        f->line    = guidebugint(jsonget(x, "line"), 0);
        f->own     = jsonflag(jsonget(x, "own"), 0);
        f->inlined = jsonflag(jsonget(x, "inline"), 0);
    }
}

static b32 guidebugsamewatches(Slice<DebugWatch> a, Slice<DebugWatch> b)
{
    b32 r = a.len == b.len;
    for (iz i = 0; r && i<a.len; i++) {
        r = a[i].id==b[i].id && a[i].path==b[i].path;
    }
    return r;
}

// The frame that a stop shows first: the first of the plugin's own code
// that has a line, as a call may stop in a library's.
static i32 guidebugfirst(DebugRow *r)
{
    i32 any = -1;
    for (iz i = 0; i < r->frames.len; i++) {
        DebugFrame *f = &r->frames[i];
        if (f->line && f->source.len) {
            if (f->own) {
                return (i32)i;
            }
            any = any<0 ? (i32)i : any;
        }
    }
    return any<0 ? 0 : any;
}

// A host's answer to state, else it was lost, or is too long to read.
static void guidebugstate(Gui *g, GuiHost *h, Json *j, b32 ok)
{
    GuiDebug *d    = h->debug;
    i32       half = !d->half;
    d->id = 0;
    if (ok && !d->base[half]) {
        d->mem[half]  = newarena(os_reserve(g->os, GUIDEBUG_MEM));
        d->base[half] = d->mem[half].beg;
    }
    if (!ok || !d->base[half]) {
        d->again = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, d->again, DUE_APP);
        return;
    }
    i64 born = jsonint(jsonget(j, "engine"), 0);
    if (d->got && d->born!=born) {
        guidebuganew(g, h);  // one begun since, reached as the last was
    }
    d->born = born;
    Arena *m    = &d->mem[half];
    Json  *list = jsonget(j, "plugins");
    m->beg = d->base[half];
    iz              n    = guidebuglen(list, GUIDEBUG_ROWS);
    Slice<DebugRow> rows = {alloc<DebugRow>(m, n), n, n};
    Json           *k    = list->child;
    for (iz i = 0; i < n; i++, k = k->next) {
        DebugRow *r = &rows[i];
        guidebugread(m, r, k);
        DebugRow *was = guidebugrow(d, r->name);
        r->frame = guidebugfirst(r);
        if (was) {
            r->seen  = was->seen;
            r->told  = was->told;
            r->sent  = was->sent;
            r->want  = was->want;
            r->frame = was->stop==r->stop && was->frame<r->frames.len ? was->frame : r->frame;
            g->dbg.rev += !guidebugsamewatches(was->watches, r->watches);
        }
    }
    d->rows  = rows;
    d->half  = half;
    i64 loads = jsonint(jsonget(j, "loads"), 0);
    if (d->got && loads!=d->loads) {
        // A build of sources edited, perhaps, where breakpoints have moved:
        // Files is to show their lines as they are now
        filesstale(g, fileuid(h), 0, 0);
        filesstale(g, 0, 0, 0);  // a delivered plugin's
    }
    d->loads = loads;
    d->got   = 1;
    scheddirty(&g->sched);
    if (d->stale) {
        guidebugask(g, h);
    }
}

// Whether a session's call is stopped in the debugger, by its engine's
// latest answer.
static b32 guidebugstopped(GuiSession *s)
{
    GuiDebug *d = guidebugof(s->host);
    for (iz i = 0; d && i<d->rows.len; i++) {
        if (d->rows[i].stop && d->rows[i].sid==s->sid) {
            return 1;
        }
    }
    return 0;
}

// Whether one of a session's subagents, at any depth, is stopped so.
static b32 guidebugbelow(Gui *g, GuiSession *s)
{
    GuiDebug *d = guidebugof(s->host);
    for (iz i = 0; d && i<d->rows.len; i++) {
        DebugRow   *r = &d->rows[i];
        GuiSession *x = r->stop && r->sid.len ? findsess(g, s->host, r->sid) : 0;
        for (i32 n = 0; x && n<8; n++) {
            Str up = sessparent(x);
            x = up.len ? findsess(g, s->host, up) : 0;
            if (x == s) {
                return 1;
            }
        }
    }
    return 0;
}


// Commands

// A command of the debugger's, for the caller to finish and send
// (cmdsend). What the last one failed of is said until this one.
static EvOut guidebugcmd(Gui *g, Buf *b, GuiHost *h, Str op, Str plugin)
{
    EvOut w = cmdopen(g, b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", op);
    putstrkey(&w.json, "plugin", plugin);
    g->dbg.fail[0] = 0;
    g->dbg.cmds[g->dbg.ncmds++ % countof(g->dbg.cmds)] = g->nextid;
    scheddirty(&g->sched);
    return w;
}

// Whether a host takes a command now.
static b32 guidebugable(Gui *g, GuiHost *h)
{
    return h->up && !g->quitting && guidebugof(h);
}

// Begin debugging a plugin, or load it again (on), or end it.
static void guidebugturn(Gui *g, GuiHost *h, Str name, b32 on)
{
    if (guidebugable(g, h)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 256);
        EvOut w = guidebugcmd(g, &b, h, on ? Str("on") : Str("off"), name);
        cmdsend(g, &w, a);
    }
}

// Begin debugging a plugin from a button: the pane comes forward, and
// one of its sources with it (guidebuglisted), but for a button beside
// one.
static void guidebugbegin(Gui *g, GuiHost *h, Str name, b32 beside)
{
    guidebugpick(g, name);
    guidebugturn(g, h, name, 1);
    g->dbg.openfor  = beside ? Str{} : g->dbg.sel;
    g->dbg.openhost = h->uid;
    if (beside) {
        paneraise(g, PANE_DEBUG);
    } else {
        setpane(g, PANE_DEBUG, 1);
    }
}

// Go on from a stop, or pause: how as the command has it, each stop left
// but once, however fast the keys come; to a source's line for "line".
static void guidebuggo(Gui *g, GuiHost *h, DebugRow *r, Str how, Str source = {}, i32 line = 0,
                       Str text = {})
{
    if (!guidebugable(g, h) || (r->stop && r->sent==r->stop)) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 512 + 6*source.len);
    EvOut w = guidebugcmd(g, &b, h, "go", r->name);
    putstrkey(&w.json, "how", how);
    putintkey(&w.json, "stop", r->stop);
    if (line) {
        putstrkey(&w.json, "source", source);
        putintkey(&w.json, "line", line);
        putstrkey(&w.json, "text", dbgtext(text));
    }
    r->sent = r->stop;
    cmdsend(g, &w, a);
}

// Set a breakpoint on a line of a source, shown from file.
static void guidebugset(Gui *g, GuiHost *h, Str plugin, Str source, Str file, i32 line, Str text)
{
    if (guidebugable(g, h)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 512 + 6*(source.len + file.len));
        EvOut w = guidebugcmd(g, &b, h, "break", plugin);
        putstrkey(&w.json, "source", source);
        putstrkey(&w.json, "file", file);
        putintkey(&w.json, "line", line);
        putstrkey(&w.json, "text", dbgtext(text));
        cmdsend(g, &w, a);
    }
}

enum : i32 { BREAK_REMOVE, BREAK_OFF, BREAK_ON };

static void guidebugchange(Gui *g, GuiHost *h, Str plugin, i64 id, i32 what)
{
    if (guidebugable(g, h)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 256);
        EvOut w = guidebugcmd(g, &b, h, "break", plugin);
        putintkey(&w.json, "break", id);
        putintkey(&w.json, what==BREAK_REMOVE ? Str("remove") : Str("off"), what!=BREAK_ON);
        cmdsend(g, &w, a);
    }
}


// Which plugins a file shown in Files is a source of

// The answer for a tab's file, asked for if there is none as of the
// engine's latest load, the one before kept until it is here, so that
// what it draws doesn't come and go; null for none. A file of this
// computer is a source for the engines here, and elsewhere for the
// plugins that this computer delivered (away); a remote's, for its own.
static DebugFile *guidebugfile(Gui *g, FileTab *ft)
{
    GuiHost  *h    = plughost(g);
    GuiDebug *d    = guidebugof(h);
    b32       far  = h->kind == GH_REMOTE;
    b32       away = far && !ft->host;
    if (!d || !guidebugable(g, h) || ft->path.len>FS_PATHMAX ||
            (ft->host && (!far || ft->host!=h->uid))) {
        return 0;
    }
    Str cwd = g->sess && !away ? termcwd(g->sess) : Str{};
    cwd = cwd.len>FS_PATHMAX ? Str{} : cwd;
    DebugFile *f   = 0;
    DebugFile *old = &g->dbg.files[0];
    for (i32 i = 0; i < countof(g->dbg.files); i++) {
        DebugFile *x = &g->dbg.files[i];
        if (x->engine==h->uid && x->host==ft->host && x->path==ft->path && x->cwd==cwd) {
            f = x;
        }
        old = x->used<old->used ? x : old;
    }
    if (!f) {
        Arena mem  = old->mem;
        byte *base = old->base;
        if (!base) {
            mem  = newarena(os_reserve(g->os, GUIDEBUG_FILE));
            base = mem.beg;
        }
        if (!base) {
            return 0;
        }
        f = old;
        *f = {};
        f->mem     = mem;
        f->base    = base;
        f->mem.beg = base;
        f->engine  = h->uid;
        f->host    = ft->host;
        f->path    = clone(&f->mem, ft->path);
        f->cwd     = clone(&f->mem, cwd);
        f->keep    = f->mem.beg;
        f->loads   = -1;
    }
    f->used = g->total.frames + 1;
    f->id   = awaiting(g, f->id) ? f->id : 0;
    if (!f->id && f->loads!=d->loads && !guidebugwait(g, f->again)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 256 + 6*(f->path.len + f->cwd.len));
        EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
        putstrkey(&w.json, "op", "find");
        putstrkey(&w.json, "path", f->path);
        putstrkey(&w.json, "cwd", f->cwd);
        if (away) {
            putintkey(&w.json, "away", 1);
        }
        f->id = g->nextid;
        cmdsend(g, &w, a);
    }
    return f->got ? f : 0;
}

// The answer to find. One that is lost is asked for again, a few times;
// one refused, as for a path that can't be, finds none.
static void guidebugfound(Gui *g, DebugFile *f, Json *j, b32 ok)
{
    GuiDebug *d = guidebugof(guidebughost(g, f->engine));
    f->id = 0;
    if (!ok && ++f->tries<GUIDEBUG_TRIES) {
        f->again = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, f->again, DUE_APP);
        return;
    }
    Json *list = jsonget(j, "plugins");
    iz    n    = ok ? guidebuglen(list, GUIDEBUG_FOUND) : 0;
    Json *k    = list->child;
    f->mem.beg = f->keep;
    f->found   = {alloc<DebugSource>(&f->mem, n), n, n};
    f->tries   = 0;
    f->loads   = ok ? jsonint(jsonget(j, "loads"), 0) : d ? d->loads : 0;
    f->got     = 1;
    for (iz i = 0; i < n; i++, k = k->next) {
        DebugSource *s     = &f->found[i];
        Json        *lines = jsonget(k, "lines");
        iz           ints  = jsonlen(lines) & ~(iz)1;
        s->plugin = clone(&f->mem, jsonstr(jsonget(k, "name")));
        s->source = clone(&f->mem, jsonstr(jsonget(k, "source")));
        s->built  = jsonint(jsonget(k, "built"), 0);
        s->lined  = lines->type == JSON_ARRAY;
        s->lines  = {alloc<i32>(&f->mem, ints), ints, ints};
        Json *x = lines->child;
        for (iz e = 0; e < ints; e++, x = x->next) {
            s->lines[e] = guidebugint(x, 0);
        }
    }
    scheddirty(&g->sched);
}

// A file's breakpoints and stops are of one plugin, being debugged: the
// pane's, if the file is a source of it, else the first of its own.
struct DebugShown {
    GuiHost     *h;
    DebugRow    *r;  // null for none
    DebugSource *s;
};

static DebugShown guidebugshown(Gui *g, FileTab *ft)
{
    DebugShown r   = {};
    DebugRow  *cur = guidebugcur(g);
    DebugFile *f   = cur ? guidebugfile(g, ft) : 0;
    r.h = plughost(g);
    for (iz i = 0; f && i<f->found.len; i++) {
        DebugSource *s   = &f->found[i];
        DebugRow    *row = guidebugrow(r.h->debug, s->plugin);
        if (row && row->on && s->lined && (!r.r || row==cur)) {
            r.r = row;
            r.s = s;
        }
    }
    return r;
}

static i32 guidebugat(DebugBreak *b)  // the line that a breakpoint shows at
{
    return b->at>0 ? b->at : b->line;
}

// The breakpoint that shows at a line, else one that was set there, and
// went to the next line with code.
static DebugBreak *guidebugbreak(DebugShown *d, i32 line)
{
    DebugBreak *set = 0;
    for (iz i = 0; d->r && i<d->r->breaks.len; i++) {
        DebugBreak *b = &d->r->breaks[i];
        if (b->source != d->s->source) {
            continue;
        } else if (guidebugat(b) == line) {
            return b;
        }
        set = b->line==line ? b : set;
    }
    return set;
}

// What the column of a tab's text shows (drawlines).
static void guidebugmarks(Gui *g, Arena *a, FileTab *ft, DocLines *dl)
{
    DebugShown      d     = guidebugshown(g, ft);
    Slice<LineMark> marks = {};
    dl->marked = d.r != 0;
    dl->code   = d.r ? d.s->lines : Slice<i32>{};
    dl->mark   = d.r ? ft->mark : 0;
    dl->marks  = {};
    if (!d.r) {
        return;
    }
    for (iz i = 0; i < d.r->breaks.len; i++) {
        DebugBreak *b = &d.r->breaks[i];
        if (b->source == d.s->source) {
            u32 flags = LM_BREAK | (b->off ? (u32)LM_OFF : 0) | (!b->at ? (u32)LM_LOST : 0);
            marks = push(a, marks, LineMark{guidebugat(b), flags});
        }
    }
    for (iz i = 0; i < d.r->frames.len; i++) {
        DebugFrame *f = &d.r->frames[i];
        if (f->line && f->source==d.s->source) {
            u32 flags = (i ? LM_CALLER : LM_STOP) | (i==d.r->frame ? (u32)LM_PICKED : 0);
            marks = push(a, marks, LineMark{f->line, flags});
        }
    }
    dl->marks = marks;
}

// The text of a line of a file, 1-based.
static Str guidebugtext(FileBody *b, i32 line)
{
    View *v = b && b->kind==FBODY_TEXT && b->text ? b->text->v : 0;
    i32   k = (line - 1)/FILES_CHUNK;
    if (!v || line<1 || k>=v->msgs.len) {
        return {};
    }
    Str chunk = v->msgs[k].text;
    return cut(cuthead(chunk, filelineoff(chunk, (line - 1)%FILES_CHUNK)), '\n').head;
}

static i64 guidebugwatch(Gui *, GuiHost *, Str, i64, Str);

// Set a breakpoint on a line of a tab's file, or remove the one there. A
// line without code has the engine move it to the next that has some.
static void guidebugtoggle(Gui *g, FileTab *ft, i32 line)
{
    DebugShown  d = guidebugshown(g, ft);
    DebugBreak *b = guidebugbreak(&d, line);
    ft->mark = line;
    if (b) {
        guidebugchange(g, d.h, d.r->name, b->id, BREAK_REMOVE);
    } else if (d.r) {
        guidebugset(g, d.h, d.r->name, d.s->source, ft->path, line,
                    guidebugtext(ft->body, line));
    }
}

// Why a stopped plugin can't go on so now, or empty: only a call that
// has not failed steps.
static Str guidebugwhynot(Gui *g, GuiHost *h, DebugRow *r, b32 step)
{
    return !guidebugable(g, h) ? Str("Its host is not connected") :
           !r->stop            ? Str("Nothing is stopped") :
           step && r->kind=="trap"
                               ? Str("The call has failed: it can only go on, to its end") : Str{};
}

static void guidebugline(Gui *g, FileTab *ft, i32 line)  // run to it
{
    DebugShown d = guidebugshown(g, ft);
    if (d.r && !guidebugwhynot(g, d.h, d.r, 1).len) {
        guidebuggo(g, d.h, d.r, "line", d.s->source, line, guidebugtext(ft->body, line));
    }
}

// The items of the text's menu over a source being debugged, for the line
// it was opened on, and for what is selected.
static void guidebugitems(Gui *g, Arena a, DocLines *dl, View *v)
{
    FileTab    *ft   = filefront(g);
    i32         line = dl->menu;
    DebugShown  d    = ft && line ? guidebugshown(g, ft) : DebugShown{};
    DebugBreak *b    = d.r ? guidebugbreak(&d, line) : 0;
    if (!d.r) {
        return;
    }
    ImGui::Separator();
    if (menuitem(g, a, b ? Str("Remove breakpoint") : Str("Set breakpoint"), {}, "F9")) {
        guidebugtoggle(g, ft, line);
    }
    if (b && menuitem(g, a, b->off ? Str("Enable breakpoint") : Str("Disable breakpoint"), {})) {
        guidebugchange(g, d.h, d.r->name, b->id, b->off ? BREAK_ON : BREAK_OFF);
    }
    if (menuitem(g, a, "Run to this line", guidebugwhynot(g, d.h, d.r, 1))) {
        guidebugline(g, ft, line);
    }
    Range at  = selrange(&v->sel);
    Str   sel = at.beg.msg==at.end.msg && at.beg.off!=at.end.off ? copysel(v, &a, COPY_TEXT)
                                                                 : Str{};
    sel = trim(sel);
    if (sel.len && sel.len<=DBG_PATH && find(sel, "\n")<0 &&
            menuitem(g, a, "Add to watches", {})) {
        guidebugwatch(g, d.h, d.r->name, 0, sel);
        paneraise(g, PANE_DEBUG);
    }
}

// Files' button for a file that is a source: Debug NAME, on while it is
// debugged; or a list, for a source of several of which none is.
static void guidebugtool(Gui *g, Arena a, FileTab *ft)
{
    DebugFile *f   = guidebugfile(g, ft);
    GuiHost   *h   = plughost(g);
    DebugRow  *cur = guidebugcur(g);
    DebugRow  *r   = 0;  // the one debugged, the pane's first, else any
    i32        n   = 0;
    for (iz i = 0; f && i<f->found.len; i++) {
        DebugRow *x = guidebugrow(h->debug, f->found[i].plugin);
        if (x) {
            r = !r || (x->on && (!r->on || x==cur)) ? x : r;
            n++;
        }
    }
    if (!r) {
        return;
    } else if (n>1 && !r->on) {
        if (ImGui::Button("Debug...")) {
            ImGui::OpenPopup("##debugwhich");
        }
        itemnamed(g, "file debug");
        itemtip("It is a source of several plugins: pick which to debug");
        if (ImGui::BeginPopup("##debugwhich")) {
            for (iz i = 0; i < f->found.len; i++) {
                DebugRow *x = guidebugrow(h->debug, f->found[i].plugin);
                if (x && ImGui::MenuItem(cstr0(&a, x->name))) {
                    guidebugbegin(g, h, x->name, 1);
                }
                if (x) {
                    itemnamed(g, concat(&a, "file debug ", x->name));
                }
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        return;
    }
    Str label = concat(&a, concat(&a, "Debug ", shorten(&a, r->name, 24)), "###filedebug");
    b32 on    = r->on;
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, g->pal->btnon);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, g->pal->btnonhover);
    }
    if (ImGui::Button(cstr0(&a, label))) {
        on ? guidebugturn(g, h, r->name, 0) : guidebugbegin(g, h, r->name, 1);
    }
    if (on) {
        ImGui::PopStyleColor(2);
    }
    axchecked(g, on);
    itemnamed(g, "file debug");
    itemtip("%s", on ? "Stop debugging it (Shift+F5)" :
                  "This is a source of a plugin: load it for debugging, to set "
                  "breakpoints beside its lines and step through its calls");
    ImGui::SameLine();
}

// Whether a file changed since the module that runs was built, so that
// its lines may not be that one's.
static b32 guidebugnewer(Gui *g, FileTab *ft)
{
    DebugShown d = guidebugshown(g, ft);
    return d.r && d.s->built && ft->body && ft->body->mtime>d.s->built;
}


// Showing a source

// Files at a line of a file (0 for no line) of the host of uid host,
// without the focus. A tab opened by the debugger alone is taken for the
// next file it shows, so that stepping about leaves the rest be.
static void guidebugopen(Gui *g, GuiSession *s, u64 host, Str path, i32 line, b32 asked)
{
    GuiSession *root = s ? termroot(g, s) : &g->nosession;
    FileSet    *set  = &root->files;
    GuiHost    *h    = filehost(g, host);
    b32         win  = h ? hostwin(h) : (b32)HOST_WINDOWS;
    i32         i    = filesetfind(set, host, path, win);
    FileTab    *ft   = i<0 ? 0 : set->tabs[i];
    if (ft) {
        filetabstale(g, ft);
        filesetshow(set, i);
    } else {
        for (i32 k = set->n-1; k >= 0; k--) {
            if (set->tabs[k]->lent) {
                fileclose(g, set, k);
            }
        }
        ft = filetabnew(g, host, path, win);
        ft->lent = 1;
        FileTab *gone = filesetadd(set, ft);
        if (gone) {
            filedrop(g, gone);
        }
    }
    ft->lent = ft->lent && !asked;
    if (line) {
        ft->mode = FMODE_TEXT;
        ft->peek = line;
        ft->mark = line;
    }
    if (ft->state == FTAB_FAILED) {
        ft->state = FTAB_UNREAD;
    }
    paneraise(g, PANE_FILES);
    scheddirty(&g->sched);
    filesdirty(g);
}

static Str guidebugmachine(Gui *g)  // this computer's name, as it delivers by
{
    if (!g->machine.len) {
        Arena a = newarena(g->cmdr);
        g->machine = relaymachine(&g->perm, cut(os_hostname(g->os, &a), '.').head);
    }
    return g->machine;
}

// Show a line of a plugin's source, once it is known which file that is:
// kept from last time, else asked of the engine, which looks for it where
// the module names it, and below the session's folder. The latest wins.
// One the user asked for says so if it isn't found.
static void guidebugshow(Gui *g, GuiHost *h, DebugRow *r, Str source, i32 line, b32 asked)
{
    DebugPane *p   = &g->dbg;
    GuiHost   *at  = h;
    Str        cwd = g->sess ? termcwd(g->sess) : Str{};
    p->go.id = 0;
    if (!source.len || !guidebugable(g, h)) {
        return;
    } else if (r->from.len) {
        // This computer's, whose engine finds it by the same plugin's name
        if (r->from!=guidebugmachine(g) || !guidebugable(g, g->main)) {
            if (asked) {
                Arena t = newarena(g->cmdr);
                fieldput(p->fail, concat(&t, "Its sources are on ", r->from));
            }
            return;
        }
        at  = g->main;
        cwd = {};
    }
    cwd = cwd.len>FS_PATHMAX ? Str{} : cwd;
    i64 loads = at->debug->loads;
    for (i32 i = 0; i < countof(p->places); i++) {
        DebugPlace *k = &p->places[i];
        if (k->engine==at->uid && k->loads==loads && k->plugin==r->name && k->source==source &&
                k->cwd==cwd) {
            guidebugopen(g, g->sess, fileuid(at), k->file, line, asked);
            return;
        }
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 256 + 6*(source.len + cwd.len));
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, at);
    putstrkey(&w.json, "op", "source");
    putstrkey(&w.json, "plugin", r->name);
    putstrkey(&w.json, "source", source);
    putstrkey(&w.json, "cwd", cwd);
    // The tabs that may be it under another path, as through a link or a
    // subst drive: answered with one of these, it isn't opened twice
    FileSet *set = g->sess ? &termroot(g, g->sess)->files : &g->nosession.files;
    putkey(&w.json, "tabs");
    putarray(&w.json);
    for (i32 i = 0; i < set->n; i++) {
        FileTab *ft = set->tabs[i];
        if (ft->host==fileuid(at) && ft->path.len<=FS_PATHMAX &&
                equalfold(basename(ft->path), basename(source))) {
            putstr(&w.json, ft->path);
        }
    }
    putend(&w.json);
    p->go.id     = g->nextid;
    p->go.engine = at->uid;
    p->go.loads  = loads;
    p->go.s      = g->sess;
    p->go.line   = line;
    p->go.asked  = asked;
    p->go.plugin = guidebugkeep(g, p->go.plugin, r->name);
    p->go.source = guidebugkeep(g, p->go.source, source);
    p->go.cwd    = guidebugkeep(g, p->go.cwd, cwd);
    cmdsend(g, &w, a);
}

// The answer to source.
static void guidebugsourced(Gui *g, Arena a, GuiHost *h, Json *j, b32 ok, Str err)
{
    DebugPane *p    = &g->dbg;
    DebugGoto *go   = &p->go;
    Str        file = ok ? jsonstr(jsonget(j, "file")) : Str{};
    go->id = 0;
    if (file.len) {
        DebugPlace *k = &p->places[p->nplaces++ % countof(p->places)];
        k->engine = go->engine;
        k->loads  = go->loads;
        k->plugin = go->plugin;
        k->source = go->source;
        k->cwd    = go->cwd;
        k->file   = clone(&g->perm, file);
        // For the tabs shown now, unless the user has gone elsewhere
        if (go->s==g->sess || go->asked) {
            guidebugopen(g, go->s, fileuid(h), k->file, go->line, go->asked);
        }
    } else if (go->asked) {
        fieldput(p->fail, ok ? concat(&a, "Not found: ", go->source) : err);
        scheddirty(&g->sched);
    }
}

static void guidebugframe(Gui *g, GuiHost *h, DebugRow *r, i32 frame, b32 asked)
{
    if (frame>=0 && frame<r->frames.len) {
        DebugFrame *f = &r->frames[frame];
        r->frame = frame;
        guidebugshow(g, h, r, f->source, f->line, asked);
    }
}

// Ask for a plugin's sources, for the pane to list.
static void guidebugsources(Gui *g, GuiHost *h, DebugRow *r)
{
    DebugPane *p = &g->dbg;
    if (p->srcid && (p->srchost!=h->uid || !awaiting(g, p->srcid))) {
        p->srcid    = 0;  // another host's, or lost
        p->srcloads = -1;
    }
    if (p->srcid || !guidebugable(g, h) ||
            (p->srchost==h->uid && p->srcof==r->name && p->srcloads==h->debug->loads) ||
            guidebugwait(g, p->srcagain)) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 256);
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", "sources");
    putstrkey(&w.json, "plugin", r->name);
    if (p->srchost!=h->uid || !(p->srcof==r->name)) {
        p->sources = {};
        p->srchost = h->uid;
        p->srcof   = clone(&g->perm, r->name);
    }
    p->srcid    = g->nextid;
    p->srcloads = h->debug->loads;
    cmdsend(g, &w, a);
}

// The folder that all the paths are below, with its separator.
static iz guidebugcommon(Slice<Str> paths)
{
    iz n = paths.len ? paths[0].len - basename(paths[0]).len : 0;
    for (iz i = 1; i < paths.len; i++) {
        iz k = 0;
        for (; k<n && k<paths[i].len && paths[i][k]==paths[0][k]; k++) {}
        for (; k>0 && paths[0][k-1]!='/'; k--) {}
        n = k;
    }
    return n;
}

// The answer to sources. As debugging begins from a button, one of them
// comes up in Files, unless it shows one: the one named as the plugin is.
static void guidebuglisted(Gui *g, GuiHost *h, Json *j, b32 ok)
{
    DebugPane *p = &g->dbg;
    p->srcid = 0;
    if (ok && !p->srcbase) {
        p->srcmem  = newarena(os_reserve(g->os, GUIDEBUG_MEM));
        p->srcbase = p->srcmem.beg;
    }
    if (!ok || !p->srcbase) {
        // Asked too soon, as it loads, or lost
        p->srcloads = -1;
        p->srcagain = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, p->srcagain, DUE_APP);
        return;
    }
    Arena *m    = &p->srcmem;
    Json  *list = jsonget(j, "sources");
    iz     n    = guidebuglen(list, GUIDEBUG_SOURCES);
    Json  *k    = list->child;
    m->beg     = p->srcbase;
    p->sources = {alloc<Str>(m, n), n, n};
    for (iz i = 0; i < n; i++, k = k->next) {
        p->sources[i] = clone(m, jsonstr(k));
    }
    scheddirty(&g->sched);

    DebugRow *r = guidebugrow(guidebugof(h), p->srcof);
    if (!r || p->openhost!=h->uid || p->openfor!=r->name) {
        return;
    }
    p->openfor = {};
    FileTab *ft   = g->panes[PANE_FILES] ? filefront(g) : 0;
    Str      name = {};
    for (iz i = 0; i < n; i++) {
        Str base = basename(p->sources[i]);
        name = !name.len || (startswith(base, r->name) && base.len>r->name.len &&
                             base[r->name.len]=='.') ? p->sources[i] : name;
        if (ft && basename(ft->path)==base) {
            return;  // it shows one, or so it seems by its name
        }
    }
    if (name.len && !r->stop) {
        guidebugshow(g, h, r, name, 0, 0);
    }
}


// Running a call

enum : iz {
    GUIDEBUG_CALLS = 1 << 20,  // memory for what can be run,
    GUIDEBUG_RAN   = 1 << 20,  // for how a run went,
    GUIDEBUG_DRAFT = DBG_INPUT + (16<<10),  // and for an input
};

static b32 guidebugcallsame(DebugCall a, DebugCall b)
{
    return a.name==b.name && a.judge==b.judge;
}

// The input shown of a plugin's, null for none yet.
static DebugDraft *guidebugdraft(Gui *g, u64 engine, Str plugin)
{
    DebugDraft *r = 0;
    for (i32 i = 0; i < countof(g->dbg.drafts); i++) {
        DebugDraft *t = &g->dbg.drafts[i];
        if (t->used && t->engine==engine && t->plugin==plugin && (!r || t->used>r->used)) {
            r = t;
        }
    }
    return r;
}

// That of one of its calls, to be shown now, made if there is none: then
// one that the user didn't edit goes, else the one longest unseen. Null
// if there is no memory for it.
static DebugDraft *guidebugdraftof(Gui *g, u64 engine, Str plugin, DebugCall call)
{
    DebugDraft *r   = 0;
    DebugDraft *old = &g->dbg.drafts[0];
    for (i32 i = 0; i<countof(g->dbg.drafts) && !r; i++) {
        DebugDraft *t = &g->dbg.drafts[i];
        b32 is   = t->used && t->engine==engine && t->plugin==plugin &&
                   guidebugcallsame(t->call, call);
        b32 less = t->edited!=old->edited ? !t->edited : t->used<old->used;
        r   = is ? t : 0;
        old = less ? t : old;
    }
    if (!r) {
        r = old;
        if (!r->base) {
            r->mem  = newarena(os_reserve(g->os, GUIDEBUG_DRAFT));
            r->base = r->mem.beg;
            if (!r->base) {
                return 0;
            }
        }
        Arena m    = r->mem;
        byte *base = r->base;
        m.beg = base;
        *r = {};
        r->base    = base;
        r->text    = alloc<char>(&m, DBG_INPUT+1);
        r->moremem = allocbytes(&m, DEBUG_MORE);
        r->plugin  = clone(&m, plugin);
        r->call    = {clone(&m, call.name), call.judge};
        r->engine  = engine;
        r->mem     = m;
    }
    r->used = ++g->dbg.drafted;
    return r;
}

// Whether an input can be sent, and why not.
static void guidebugcheck(Gui *g, DebugDraft *t)
{
    Arena   a   = newarena(g->cmdr);
    Str     s   = {(u8 *)t->text, (iz)__builtin_strlen(t->text)};
    JsonDoc doc = jsonparse(&a, s);
    t->bad      = !doc.ok ? doc.err : Str{};
    t->badline  = 1;
    for (iz i = 0; i<doc.off && i<s.len && !doc.ok; i++) {
        t->badline += s[i] == '\n';
    }
    if (doc.ok && doc.root->type!=JSON_OBJECT) {
        t->bad = "it isn't an object";
    }
}

// The call whose input shows, if it is to stay: the user picked it, or is
// at its input. None if whichever was the last is to show.
static DebugCall guidebugcallkept(DebugDraft *t)
{
    return t && (t->kept || t->held) ? t->call : DebugCall{};
}

// Ask what can be run of the plugin shown, and the input of the call that
// shows, again as another call of it was seen.
static void guidebugcalls(Gui *g, GuiHost *h, DebugRow *r)
{
    DebugCalls *p = &g->dbg.calls;
    if (p->id && (p->engine!=h->uid || !awaiting(g, p->id))) {
        p->id     = 0;  // another host's, or lost
        p->engine = 0;
    }
    DebugCall pick = guidebugcallkept(guidebugdraft(g, h->uid, r->name));
    Str       sid  = g->sess && g->sess->host==h ? g->sess->sid : Str{};
    b32       same = p->engine==h->uid && p->plugin==r->name && p->loads==h->debug->loads &&
                     p->called==r->called && p->sid==sid && guidebugcallsame(p->pick, pick);
    if (same || p->id || !guidebugable(g, h) || guidebugwait(g, p->again)) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 1024);
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", "calls");
    putstrkey(&w.json, "plugin", r->name);
    if (sid.len) {
        putstrkey(&w.json, "sid", sid);
    }
    if (pick.name.len) {
        debugputcall(&w.json, pick.name, pick.judge);
    }
    p->all        = p->engine==h->uid && p->plugin==r->name ? p->all : Slice<DebugCall>{};
    p->id         = g->nextid;
    p->engine     = h->uid;
    p->plugin     = guidebugkeep(g, p->plugin, r->name);
    p->loads      = h->debug->loads;
    p->called     = r->called;
    p->sid        = guidebugkeep(g, p->sid, sid);
    p->pick.name  = guidebugkeep(g, p->pick.name, pick.name);
    p->pick.judge = pick.judge;
    cmdsend(g, &w, a);
}

static DebugCall guidebugcall(Arena *m, Json *j)
{
    Str name = utf8head(jsonstr(jsonget(j, "name")), DBG_NAME);
    return {clone(m, name), jsonflag(jsonget(j, "judge"), 0)};
}

// The answer to calls. An input that the user edited stays as it is, and
// so does one whose field has the focus, until it has not.
static void guidebugcalled(Gui *g, GuiHost *h, Json *j, b32 ok)
{
    DebugCalls *p = &g->dbg.calls;
    p->id = 0;
    if (ok && !p->base) {
        p->mem  = newarena(os_reserve(g->os, GUIDEBUG_CALLS));
        p->base = p->mem.beg;
    }
    // Its pick is no news if the user has gone to another meanwhile
    Json       *pick = jsonget(j, "pick");
    DebugCall   kept = guidebugcallkept(guidebugdraft(g, h->uid, p->plugin));
    b32         news = pick->type==JSON_OBJECT &&
                       (!kept.name.len || guidebugcallsame(kept, p->pick));
    DebugDraft *d    = 0;
    if (ok && p->base && news) {
        Arena t = newarena(g->cmdr);
        d = guidebugdraftof(g, h->uid, p->plugin, guidebugcall(&t, pick));
    }
    if (!ok || !p->base || (news && !d)) {
        p->engine = 0;  // lost, or it was asked too soon, as it loads
        p->again  = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, p->again, DUE_APP);
        return;
    }
    Json *list = jsonget(j, "calls");
    iz    n    = guidebuglen(list, DEBUG_CALLS);
    Json *k    = list->child;
    p->mem.beg = p->base;
    p->all     = {alloc<DebugCall>(&p->mem, n), n, n};
    for (iz i = 0; i < n; i++, k = k->next) {
        p->all[i] = guidebugcall(&p->mem, k);
    }
    scheddirty(&g->sched);
    if (!d) {
        return;
    }
    Str more = utf8head(jsonstr(jsonget(pick, "more")), DEBUG_MORE);
    copybytes(d->moremem, more.data, more.len);
    d->more = {d->moremem, more.len};
    if (!d->edited && !d->held) {
        Str args = jsonstr(jsonget(pick, "args"));
        args = args.len<=DBG_INPUT ? args : Str("{}");
        copybytes(d->text, args.data, args.len);
        d->text[args.len] = 0;
        d->filled = 1;
        d->gen    = ++g->dbg.drafted;
        guidebugcheck(g, d);
    }
}

// Run a call of a plugin as its input has it, for the session shown.
static void guidebugrun(Gui *g, GuiHost *h, DebugRow *r, DebugDraft *t)
{
    Str   args = {(u8 *)t->text, (iz)__builtin_strlen(t->text)};
    Arena a    = newarena(g->cmdr);
    Buf   b(&a, 1024 + 2*args.len);
    EvOut w    = guidebugcmd(g, &b, h, "run", r->name);
    debugputcall(&w.json, t->call.name, t->call.judge);
    putstrkey(&w.json, "args", args);
    if (g->sess && g->sess->host==h) {
        putstrkey(&w.json, "sid", g->sess->sid);
    }
    r->want        = r->run + 1;
    g->dbg.runid   = g->nextid;
    g->dbg.runhost = h->uid;
    cmdsend(g, &w, a);
}

// Whether a run of a plugin has yet to end, or to be told of.
static b32 guidebugrunning(DebugRow *r)
{
    return (r->run && !r->runover) || r->want>r->run;
}

// Ask how the latest run of the plugin shown went.
static void guidebugranask(Gui *g, GuiHost *h, DebugRow *r)
{
    DebugRan *p = &g->dbg.ran;
    b32       here = p->engine == h->uid;
    if (!r->run || guidebugrunning(r) || (here && awaiting(g, p->id)) ||
            (here && p->plugin==r->name && p->run==r->run) || !guidebugable(g, h) ||
            guidebugwait(g, p->again)) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 256);
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", "ran");
    putstrkey(&w.json, "plugin", r->name);
    putintkey(&w.json, "run", r->run);
    p->id     = g->nextid;
    p->engine = h->uid;
    p->plugin = guidebugkeep(g, p->plugin, r->name);
    p->run    = 0;  // until it is here
    cmdsend(g, &w, a);
}

// The answer to ran.
static void guidebugran(Gui *g, Json *j, b32 ok)
{
    DebugRan *p = &g->dbg.ran;
    p->id = 0;
    if (ok && !p->base) {
        p->mem  = newarena(os_reserve(g->os, GUIDEBUG_RAN));
        p->base = p->mem.beg;
    }
    if (!ok || !p->base) {
        p->again = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, p->again, DUE_APP);
        return;
    }
    Arena *m = &p->mem;
    m->beg = p->base;
    p->call    = guidebugcall(m, j);
    p->why     = clone(m, utf8head(jsonstr(jsonget(j, "why")), DBG_RUNWHY));
    p->verdict = clone(m, utf8head(jsonstr(jsonget(j, "verdict")), DBG_NAME));
    p->code    = jsonint(jsonget(j, "code"), 0);
    p->replied = jsonint(jsonget(j, "replied"), 0);
    p->fuel    = jsonint(jsonget(j, "fuel"), 0);
    p->us      = jsonint(jsonget(j, "us"), 0);
    p->run     = jsonint(jsonget(j, "run"), 0);
    Str *texts[] = {&p->reply, &p->display};
    Str  keys[]  = {"reply", "display"};
    for (i32 i = 0; i < countof(texts); i++) {
        Str s = utf8head(jsonstr(jsonget(j, keys[i])), DBG_SHOWN);
        *texts[i] = {(u8 *)cstr0(m, s), s.len};
    }
    scheddirty(&g->sched);
}


// Variables

enum : iz {
    GUIDEBUG_VARS    = 1 << 24,  // memory for what a frame's are,
    GUIDEBUG_VARLINE = 1 << 21,  // for an answer of so many bytes at most,
    GUIDEBUG_VARROWS = 1 << 15,  // and so many rows
};

// Whether the variable at a path is open, one of a watch's or, for none,
// of a frame's: null if it isn't.
static DebugOpened *guidebugopened(Gui *g, u64 engine, Str plugin, i64 watch, Str path)
{
    for (i32 i = 0; g->dbg.opened && i<DEBUG_OPENED; i++) {
        DebugOpened *o = &g->dbg.opened[i];
        if (o->engine==engine && o->watch==watch && o->plugin==plugin && o->path==path) {
            return o;
        }
    }
    return 0;
}

// Open one, or close it; or else show more of its rows.
static void guidebugexpand(Gui *g, u64 engine, Str plugin, i64 watch, Str path, b32 more)
{
    DebugPane *p = &g->dbg;
    if (path.len > DBG_PATH) {
        return;
    }
    if (!p->opened) {
        p->opened = alloc<DebugOpened>(&g->perm, DEBUG_OPENED);
    }
    DebugOpened *o = guidebugopened(g, engine, plugin, watch, path);
    p->rev++;
    scheddirty(&g->sched);
    if (o && !more) {
        o->engine = 0;
        return;
    } else if (!o) {
        o = p->opened;
        for (i32 i = 1; i < DEBUG_OPENED; i++) {
            DebugOpened *x = &p->opened[i];
            o = (x->engine ? x->used : 0)<(o->engine ? o->used : 0) ? x : o;
        }
        o->engine = engine;
        o->plugin = guidebugkeep(g, o->plugin, plugin);
        o->watch  = watch;
        o->most   = 0;
        o->path   = {o->text, path.len};
        copybytes(o->text, path.data, path.len);
    }
    o->used = p->rev;
    if (more) {
        i32 now = o->most ? o->most : (i32)DW_LEVEL;
        o->most = now<DW_ROWS/4 ? 4*now : (i32)DW_ROWS;
    }
}

// Ask what the variables of the frame picked are, and the watches there:
// at each stop, and as another frame is picked, or more is opened. What
// was here stays until the answer is.
static void guidebugvalues(Gui *g, GuiHost *h, DebugRow *r)
{
    DebugPane   *p = &g->dbg;
    DebugValues *v = &p->values;
    DebugView   *q = &v->asked;
    if (v->id && (q->engine!=h->uid || !awaiting(g, v->id))) {
        v->id     = 0;  // another host's, or lost
        q->engine = 0;
    }
    b32 same = q->engine==h->uid && q->plugin==r->name && q->stop==r->stop &&
               q->frame==r->frame && v->rev==p->rev && (v->wide || !p->wide);
    if (same || v->id || !r->stop || r->sent==r->stop || r->frame>=r->frames.len ||
            !guidebugable(g, h) || (v->failed==r->stop && guidebugwait(g, v->again))) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 1024);
    EvOut w = cmdopen(g, &b, CMD_DEBUG, 0, h);
    putstrkey(&w.json, "op", "vars");
    putstrkey(&w.json, "plugin", r->name);
    putintkey(&w.json, "stop", r->stop);
    putintkey(&w.json, "frame", r->frame);
    if (p->wide) {
        putintkey(&w.json, "globals", 1);
    }
    putkey(&w.json, "open");
    putarray(&w.json);
    for (i32 i = 0; p->opened && i<DEBUG_OPENED; i++) {
        DebugOpened *o = &p->opened[i];
        if (o->engine==h->uid && o->plugin==r->name) {
            putobject(&w.json);
            putstrkey(&w.json, "path", o->path);
            putintkey(&w.json, "watch", o->watch);
            putintkey(&w.json, "most", o->most);
            putend(&w.json);
        }
    }
    putend(&w.json);
    v->id     = g->nextid;
    v->rev    = p->rev;
    v->wide   = p->wide;
    v->later  = r->again;
    q->engine = h->uid;
    q->plugin = guidebugkeep(g, q->plugin, r->name);
    q->stop   = r->stop;
    q->frame  = r->frame;
    q->up     = r->depth - r->frame;
    q->func   = hash(r->frames[r->frame].func);
    cmdsend(g, &w, a);
}

// Of an answer's rows, left is how many more are read.
static Slice<DebugVar> guidebugvars(Arena *m, Json *list, iz *left)
{
    iz              n = guidebuglen(list, *left);
    Slice<DebugVar> r = {alloc<DebugVar>(m, n), n, n};
    Json           *k = list->child;
    *left -= n;
    for (iz i = 0; i < n; i++, k = k->next) {
        DebugVar *v     = &r[i];
        Str       path  = jsonstr(jsonget(k, "path"));
        Str       why   = jsonstr(jsonget(k, "why"));
        i32       depth = guidebugint(jsonget(k, "depth"), 0);
        v->depth = depth<0 ? 0 : depth;
        v->name  = clone(m, jsonstr(jsonget(k, "name")));
        v->path  = path.len<=DBG_PATH ? clone(m, path) : Str{};
        v->type  = clone(m, jsonstr(jsonget(k, "type")));
        v->value = clone(m, why.len ? why : jsonstr(jsonget(k, "value")));
        v->none  = why.len != 0;
        v->more  = jsonflag(jsonget(k, "more"), 0);
        v->kids  = jsonflag(jsonget(k, "kids"), 0) && v->path.len;
    }
    return r;
}

// Mark the values that aren't what they were at the stop before (was), or
// if that is this same stop, asked about again, those that it had marked.
static void guidebugnews(Gui *g, Slice<DebugVar> rows, Slice<DebugVar> was, b32 same)
{
    Arena    t   = newarena(g->cmdr);
    Map<iz> *all = 0;
    for (iz i = 0; i < was.len; i++) {
        if (was[i].path.len && !was[i].more) {
            *upsert(&all, was[i].path, &t) = i + 1;
        }
    }
    for (iz i = 0; i < rows.len; i++) {
        DebugVar *v = &rows[i];
        iz       *k = v->path.len && !v->more ? upsert(&all, v->path, (Arena *)0) : 0;
        if (k) {
            DebugVar *o = &was[*k - 1];
            v->news = same ? o->news : o->value!=v->value;
        }
    }
}

// The answer to vars. A call is known at its next stop by its function,
// and its callers, as many as before: then what has changed is marked.
static void guidebugvalued(Gui *g, Json *j, b32 ok)
{
    DebugValues *v    = &g->dbg.values;
    i32          half = !v->half;
    v->id = 0;
    if (ok && !v->base[half]) {
        v->mem[half]  = newarena(os_reserve(g->os, GUIDEBUG_VARS));
        v->base[half] = v->mem[half].beg;
    }
    if (!ok || !v->base[half]) {
        v->failed       = v->asked.stop;  // it may have gone on since
        v->asked.engine = 0;
        v->again        = g->sched.now + GUIDEBUG_AGAIN;
        schedat(&g->sched, v->again, DUE_APP);
        return;
    }
    DebugView was   = v->at;
    DebugView at    = v->asked;
    b32       here  = was.engine==at.engine && was.plugin==at.plugin && was.up==at.up &&
                      was.func==at.func;
    b32       same  = here && was.stop==at.stop;
    b32       after = here && (same || v->later);
    Arena    *m     = &v->mem[half];
    m->beg = v->base[half];
    DebugVars vars = {};
    iz        left = GUIDEBUG_VARROWS;
    vars.rows = guidebugvars(m, jsonget(j, "rows"), &left);
    guidebugnews(g, vars.rows, after ? v->vars.rows : Slice<DebugVar>{}, same);
    DebugVars globals = {};
    globals.id   = v->wide;
    globals.rows = guidebugvars(m, jsonget(j, "globals"), &left);
    guidebugnews(g, globals.rows, after ? v->globals.rows : Slice<DebugVar>{}, same);
    Json            *list = jsonget(j, "watches");
    iz               n    = guidebuglen(list, DBG_WATCH);
    Slice<DebugVars> all  = {alloc<DebugVars>(m, n), n, n};
    Json            *k    = list->child;
    for (iz i = 0; i < n; i++, k = k->next) {
        Slice<DebugVar> old = {};
        all[i].id   = jsonint(jsonget(k, "id"), 0);
        all[i].rows = guidebugvars(m, jsonget(k, "rows"), &left);
        for (iz x = 0; after && x<v->watches.len; x++) {
            old = v->watches[x].id==all[i].id ? v->watches[x].rows : old;
        }
        guidebugnews(g, all[i].rows, old, same);
    }
    v->vars    = vars;
    v->globals = globals;
    v->watches = all;
    v->wasm    = jsonflag(jsonget(j, "wasm"), 0);
    v->at      = at;
    v->half    = half;
    scheddirty(&g->sched);
}

// Add a watch (0), change what one is of, or, of nothing, remove it.
// Returns the command's id, 0 if none could be sent.
static i64 guidebugwatch(Gui *g, GuiHost *h, Str plugin, i64 watch, Str path)
{
    i64 id = 0;
    if (guidebugable(g, h)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 256 + 2*path.len);
        EvOut w = guidebugcmd(g, &b, h, "watch", plugin);
        if (watch) {
            putintkey(&w.json, "watch", watch);
        }
        if (path.len) {
            putstrkey(&w.json, "path", path);
        } else {
            putintkey(&w.json, "remove", 1);
        }
        id = g->nextid;
        cmdsend(g, &w, a);
    }
    return id;
}

// Copy a value, all of it, which the answer brings (guidebugreply).
static void guidebugcopy(Gui *g, GuiHost *h, DebugRow *r, Str path)
{
    if (guidebugable(g, h)) {
        Arena a = newarena(g->cmdr);
        Buf   b(&a, 256 + 2*path.len);
        EvOut w = guidebugcmd(g, &b, h, "value", r->name);
        putintkey(&w.json, "stop", r->stop);
        putintkey(&w.json, "frame", r->frame);
        putstrkey(&w.json, "path", path);
        g->dbg.copyid = g->nextid;
        cmdsend(g, &w, a);
    }
}


// The reply to a command: of those that ask, for the one it answers; of
// the rest, why it failed, said in the pane.
static void guidebugreply(Gui *g, GuiHost *h, Arena a, i64 id, Json *j, b32 ok, Str err, iz len)
{
    DebugPane *p = &g->dbg;
    ok = ok && len<=GUIDEBUG_LINE;
    if (h->debug && h->debug->id==id) {
        guidebugstate(g, h, j, ok);
        return;
    } else if (p->go.id == id) {
        guidebugsourced(g, a, h, j, ok, err);
        return;
    } else if (p->srcid == id) {
        guidebuglisted(g, h, j, ok);
        return;
    } else if (p->calls.id == id) {
        guidebugcalled(g, h, j, ok);
        return;
    } else if (p->ran.id == id) {
        guidebugran(g, j, ok);
        return;
    } else if (p->values.id == id) {
        guidebugvalued(g, j, ok && len<=GUIDEBUG_VARLINE);
        return;
    } else if (ok && p->addid==id) {
        Str added = trim({(u8 *)p->add, (iz)__builtin_strlen(p->add)});
        p->add[0] = hash(added)==p->addsent ? 0 : p->add[0];  // unless edited since
        p->addid  = 0;
        return;
    } else if (ok && p->copyid==id) {
        p->copyid = 0;
        ImGui::SetClipboardText(cstr0(&a, jsonstr(jsonget(j, "value"))));
        return;
    }
    for (i32 i = 0; i < countof(p->files); i++) {
        if (p->files[i].engine==h->uid && p->files[i].id==id) {
            guidebugfound(g, &p->files[i], j, ok && len<=GUIDEBUG_FILE/4);
            return;
        }
    }
    b32 told = 0;  // else it answers what isn't asked any more
    for (i32 i = 0; i < countof(p->cmds); i++) {
        told |= p->cmds[i] == id;
    }
    if (!ok && err.len && told) {
        Str first = clone(&a, err);
        first[0] = (u8)(first[0]>='a' && first[0]<='z' ? first[0]-0x20 : first[0]);
        fieldput(p->fail, first);
        for (iz i = 0; h->debug && i<h->debug->rows.len; i++) {
            h->debug->rows[i].sent = 0;  // its buttons again
            h->debug->rows[i].want = 0;
        }
        guidebugask(g, h);
        scheddirty(&g->sched);
    }
}


// Delivered plugins' breakpoints

// Read here the files that breakpoints were set in, of the plugins that
// this computer delivered to a host, each time that one has loaded: the
// engine there does so itself for its own plugins (plugfollow).
static void guidebugfollow(Gui *g, GuiHost *h)
{
    GuiDebug *d = guidebugof(h);
    if (!d || d->followed==d->loads) {
        return;
    }
    d->followed = d->loads;
    for (iz i = 0; i < d->rows.len; i++) {
        DebugRow *r = &d->rows[i];
        for (iz k = 0; r->on && r->from.len && r->from==guidebugmachine(g) &&
                       k<r->breaks.len; k++) {
            Str file = r->breaks[k].file;
            b32 seen = !file.len;
            for (iz n = 0; n<k && !seen; n++) {
                seen = r->breaks[n].file == file;
            }
            Region *own = seen ? 0 : os_reserve(g->os, DBG_SOURCE + (1<<16) + r->name.len +
                                                       file.len);
            if (!own) {
                continue;
            }
            Arena      a = newarena(own);
            GfsFollow *f = alloc<GfsFollow>(&a);
            f->engine = h->uid;
            f->plugin = clone(&a, r->name);
            f->file   = clone(&a, file);
            f->max    = DBG_SOURCE;
            f->buf    = allocbytes(&a, f->max);
            FsPut put = guifsjob(g, GFS_FOLLOW, &f->file);
            put.ctx  = f;
            put.own  = own;
            put.drop = guifsdrop;
            Str why  = {};
            if (!guifsput(g, &put, &why)) {
                os_release(g->os, own);
            }
        }
    }
}

// One of them was read: its breakpoints go to where their lines' text is
// now. One not back is still a worker's, and its Region the pool's.
static void guidebugfollowed(Gui *g, FsJob *job, b32 back)
{
    if (!back) {
        return;
    }
    GfsFollow *f  = (GfsFollow *)job->put.ctx;
    FileRead  *rd = job->err.len ? 0 : (FileRead *)job->res;
    GuiHost   *h  = guidebughost(g, f->engine);
    DebugRow  *r  = guidebugrow(guidebugof(h), f->plugin);
    Str        t  = rd && !rd->err.len ? Str{f->buf, rd->len} : Str{};
    for (iz i = 0; r && t.len && i<r->breaks.len; i++) {
        DebugBreak *b    = &r->breaks[i];
        i32         line = b->file==f->file ? dbgfollow(t, b->line, b->text) : 0;
        if (line && line!=b->line && guidebugable(g, h)) {
            Arena a = newarena(g->cmdr);
            Buf   o(&a, 512 + 6*b->text.len);
            EvOut w = guidebugcmd(g, &o, h, "break", r->name);
            putintkey(&w.json, "break", b->id);
            putintkey(&w.json, "line", line);
            putstrkey(&w.json, "text", b->text);
            cmdsend(g, &w, a);
        }
    }
    os_release(g->os, (Region *)job->put.own);
}

// This process's window goes, and its sessions run on without it: its
// engine's debugging ends, there being nobody to go on from a stop.
static void guidebugclose(Gui *g)
{
    GuiHost *h = g->hosts;  // the engine's
    if (!h->debug) {
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 64);
    EvOut w = cmdbegin(&b, CMD_DEBUG, 0);
    putstrkey(&w.json, "op", "off");
    putintkey(&w.json, "all", 1);
    g->cmdhost  = h;
    g->cmdquiet = 1;
    cmdsend(g, &w, a);
    guidebuganew(g, h);
}


// Stops

static Str guidebugplace(Arena *a, Str source, i32 line)
{
    if (!line || !source.len) {
        return "no line";
    }
    Buf b(a, 32);
    print(&b, basename(source));
    putbyte(&b, ':');
    print(&b, (i64)line);
    return finish(&b);
}

// What is stopped, but for whose call it is: "Stopped at a breakpoint,
// in its tool outline".
static Str guidebugsays(Arena *a, DebugRow *r)
{
    struct { Str kind, says; } static const kinds[] = {
        {"breakpoint", "Stopped at a breakpoint"}, {"line",  "Stopped at the line"},
        {"pause",      "Paused"},                  {"entry", "Stopped at its first line"},
        {"trap",       "Its call failed"},
    };
    struct { Str call, says; } static const calls[] = {
        {"prospero_on_tool_call",  "judging a call"},
        {"prospero_tool",          "in its tool"},
        {"prospero_skill",         "giving its skill"},
        {"prospero_search_encode", "preparing a web search"},
        {"prospero_search_decode", "reading a web search's results"},
        {"prospero_on_record",     "taking a record"},
        {"prospero_service",       "in its service"},
    };
    Str says = "Stopped";
    Str call = concat(a, "in ", r->call);
    for (i32 i = 0; i < countof(kinds); i++) {
        says = r->kind==kinds[i].kind ? kinds[i].says : says;
    }
    for (i32 i = 0; i < countof(calls); i++) {
        call = r->call==calls[i].call ? calls[i].says : call;
    }
    Buf b(a, 128);
    print(&b, says);
    print(&b, ", ");
    print(&b, call);
    if (r->tool.len) {
        print(&b, r->call=="prospero_on_tool_call" ? Str(" of ") : Str(" "));
        print(&b, r->tool);
    }
    print(&b, r->own ? Str(", run from here") : Str{});
    return finish(&b);
}

// Whether the user made a call stop there, by a step or the like.
static b32 guidebugstepped(DebugRow *r)
{
    return r->kind=="step" || r->kind=="line";
}

// A toast for a stop that the user isn't looking at: under its session's
// root, or for one of no session under the shown one's. One that a step
// came to is no news, nor is another stop of a call that the pane shows.
static void guidebugtoast(Gui *g, GuiHost *h, DebugRow *r)
{
    GuiSession *s    = r->sid.len ? findsess(g, h, r->sid) : g->sess;
    GuiSession *root = s ? sessroot(g, s) : 0;
    b32         here = r->again && plughost(g)==h && guidebugcur(g)==r && g->dbgshown &&
                       guifocused(g);
    r->told = r->stop;
    if (!root || root->gone || here || guidebugstepped(r) || toastlooking(g, root) ||
            !(g->notify & NOTIFY_ALLOW)) {
        return;
    }
    Arena       a  = g->frame;
    DebugFrame *f  = r->frame<r->frames.len ? &r->frames[r->frame] : 0;
    Str         ti = toasttitle(&a, root->view, root->title);
    Str         bo = concat(&a, r->name, ": ");
    bo = concat(&a, bo, guidebugsays(&a, r));
    if (f && f->line) {
        bo = concat(&a, bo, ", ");
        bo = concat(&a, bo, guidebugplace(&a, f->source, f->line));
    }
    toastshow(g, a, root, TOAST_STOP, ti, bo);
    root->toastsel  = s;
    root->toasthost = h->uid;
    root->toastplug = guidebugkeep(g, root->toastplug, r->name);
    root->toaststop = r->stop;
}

// Whether the stop that a session's toast tells of is over.
static b32 guidebugover(Gui *g, GuiSession *root)
{
    DebugRow *r = guidebugrow(guidebugof(guidebughost(g, root->toasthost)), root->toastplug);
    return !r || r->stop!=root->toaststop || r->sent==r->stop;
}

// Each time the mail is drained: a stop that shows itself, a toast for
// the rest, and what was lost asked for again.
static void guidebugpass(Gui *g)
{
    if (g->bg || g->quitting) {
        return;
    }
    GuiHost *shown = plughost(g);
    for (GuiHost *h = g->hosts; h; h = h->next) {
        GuiDebug *d = h->debug;
        if (!d || !h->up) {
            continue;
        } else if ((d->again && g->sched.now>=d->again) || (d->id && !awaiting(g, d->id))) {
            d->id = 0;
            guidebugask(g, h);
        } else if (d->again) {
            guidebugwait(g, d->again);
        }
        guidebugfollow(g, h);
        for (iz i = 0; i < d->rows.len; i++) {
            DebugRow *r = &d->rows[i];
            b32       mine = h==shown && (!r->sid.len || (g->sess && g->sess->sid==r->sid));
            if (r->stop && r->seen!=r->stop && mine) {
                r->seen = r->stop;
                guidebugpick(g, r->name);
                if (!guidebugstepped(r)) {
                    paneraise(g, PANE_DEBUG);
                }
                guidebugframe(g, h, r, r->frame, 0);
            }
            if (r->stop && r->told!=r->stop) {
                guidebugtoast(g, h, r);
            }
        }
    }
}


// Each frame, whose start forgot what was due: when to ask a host again.
static void guidebugdue(Gui *g)
{
    for (GuiHost *h = g->hosts; h; h = h->next) {
        if (h->debug && h->up && h->debug->again) {
            schedat(&g->sched, h->debug->again, DUE_APP);
        }
    }
}


// Keys, while a plugin of the shown session's engine is being debugged

enum : i32 {
    DKEY_GO, DKEY_PAUSE, DKEY_OVER, DKEY_INTO, DKEY_OUT, DKEY_BREAK, DKEY_END,
};

static void guidebugkey(Gui *g, i32 key)
{
    GuiHost  *h  = plughost(g);
    DebugRow *r  = guidebugcur(g);
    FileTab  *ft = g->panes[PANE_FILES] ? filefront(g) : 0;
    if (!r) {
        return;
    }
    Str how = key==DKEY_OVER ? Str("over") : key==DKEY_INTO ? Str("into") :
              key==DKEY_OUT  ? Str("out")  : Str{};
    if (how.len && !guidebugwhynot(g, h, r, 1).len) {
        guidebuggo(g, h, r, how);
    } else if (key==DKEY_GO && (r->stop || r->next)) {
        guidebuggo(g, h, r, "continue");
    } else if (key==DKEY_PAUSE && !r->stop && r->debugged) {
        guidebuggo(g, h, r, "pause");
    } else if (key == DKEY_END) {
        guidebugturn(g, h, r->name, 0);
    } else if (key==DKEY_BREAK && ft && ft->mark) {
        guidebugtoggle(g, ft, ft->mark);
    }
}

static void guidebugkeys(Gui *g)
{
    static struct { ImGuiKeyChord chord; i32 key; } const keys[] = {
        {ImGuiKey_F5,                 DKEY_GO},
        {ImGuiMod_Shift|ImGuiKey_F5,  DKEY_END},
        {ImGuiKey_F6,                 DKEY_PAUSE},
        {ImGuiKey_F9,                 DKEY_BREAK},
        {ImGuiKey_F10,                DKEY_OVER},
        {ImGuiKey_F11,                DKEY_INTO},
        {ImGuiMod_Shift|ImGuiKey_F11, DKEY_OUT},
    };
    if (!guidebugcur(g)) {
        return;
    }
    for (iz i = 0; i < countof(keys); i++) {
        if (ImGui::Shortcut(keys[i].chord, ImGuiInputFlags_RouteGlobal)) {
            guidebugkey(g, keys[i].key);
        }
    }
    // F11 is the Mac's own, for its desktop: there also as Chrome has it
    if (g->mac && ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Semicolon, ImGuiInputFlags_RouteGlobal)) {
        guidebugkey(g, DKEY_INTO);
    }
    if (g->mac && ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_Semicolon,
                                  ImGuiInputFlags_RouteGlobal)) {
        guidebugkey(g, DKEY_OUT);
    }
}


// The pane

static Str guidebugnth(Arena *a, Str what, i64 n)
{
    Buf b(a, what.len + 32);
    print(&b, what);
    print(&b, n);
    return finish(&b);
}

static void guidebugfail(Gui *g)  // why the last command failed, if it did
{
    if (g->dbg.fail[0]) {
        ImGui::PushStyleColor(ImGuiCol_Text, g->pal->bad);
        ImGui::TextWrapped("%s", g->dbg.fail);
        ImGui::PopStyleColor();
        itemnamed(g, "debug failure");
    }
}

static void guidebugsaid(Gui *g, Arena a, Str s, u32 color)  // wrapped
{
    ImGui::PushTextWrapPos(0);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(cstr0(&a, s));
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

// Text of any kind as a link: a label would end at a ## of its own.
static b32 guidebuglink(Gui *g, char const *id, Arena a, Str s)
{
    ImVec2 at    = ImGui::GetCursorScreenPos();
    ImVec2 size  = v2(textw(s), ImGui::GetTextLineHeight());
    b32    click = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    axname(g, s);
    u32 color = ImGui::GetColorU32(ImGuiCol_TextLink);
    f32 y     = at.y + size.y - 1;
    if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    ImGui::RenderNavCursor(ImRect(at, v2(at.x + size.x, at.y + size.y)), ImGui::GetItemID());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddText(at, color, cstr0(&a, s));
    dl->AddLine(v2(at.x, y), v2(at.x + size.x, y), color);
    return click;
}

// A plugin's Debug button, greyed if it can't be debugged, saying why.
static void guidebugstart(Gui *g, Arena a, GuiHost *h, DebugRow *r, Str item)
{
    ImGui::BeginDisabled(r->why.len || !guidebugable(g, h));
    if (ImGui::SmallButton("Debug")) {
        guidebugbegin(g, h, r->name, 0);
    }
    axname(g, concat(&a, "Debug ", r->name));
    ImGui::EndDisabled();
    itemnamed(g, concat(&a, item, r->name));
    if (r->why.len) {
        whytip(concat(&a, "It can't be debugged: ", r->why));
    } else {
        itemtip("%s", r->failed ? "Load it for debugging, stopped at its first line"
                                : "Load it for debugging, in the Debug pane");
    }
}

// The Plugins pane's, of the plugin that it shows, the next item beside
// it. None if its engine has no debugger.
static void guidebugbutton(Gui *g, Arena a, GuiHost *h, Str name)
{
    DebugRow *r = guidebugrow(guidebugof(h), name);
    if (!r) {
        return;
    } else if (r->on) {
        ImGui::BeginDisabled(!guidebugable(g, h));
        if (ImGui::SmallButton("Stop debugging")) {
            guidebugturn(g, h, name, 0);
        }
        ImGui::EndDisabled();
        itemnamed(g, concat(&a, "plugin debug ", name));
        itemtip("Load it plainly again: a call that is stopped goes on");
    } else {
        guidebugstart(g, a, h, r, "plugin debug ");
    }
    ImGui::SameLine();
}

// With none being debugged: the plugins, each with Debug, or why not.
static void drawdebuglist(Gui *g, Arena a, GuiHost *h, GuiDebug *d)
{
    Palette *pal = g->pal;
    guidebugsaid(g, a, "Debugging a plugin stops its calls at breakpoints, set beside the "
                       "lines of its source in Files, and steps through them.", pal->paneldim);
    ImGui::Spacing();
    if (!ImGui::BeginTable("##debugplugins", 2, ImGuiTableFlags_SizingFixedFit)) {
        return;
    }
    ImGui::TableSetupColumn("##do", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch);
    for (iz i = 0; i < d->rows.len; i++) {
        DebugRow *r = &d->rows[i];
        ImGui::PushID((i32)i);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        guidebugstart(g, a, h, r, "debug start ");
        ImGui::TableNextColumn();
        text(r->name);
        if (r->why.len) {
            guidebugsaid(g, a, r->why, pal->paneldim);
        }
        if (r->problem.len) {
            guidebugsaid(g, a, r->problem, r->failed ? pal->bad : pal->amber);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

// Which plugin, to load it again, and to stop debugging it.
static void drawdebughead(Gui *g, Arena a, GuiHost *h, GuiDebug *d, DebugRow *r)
{
    b32 open = ImGui::BeginCombo("##debugplugin", cstr0(&a, shorten(&a, r->name, 40)),
                                 ImGuiComboFlags_WidthFitPreview);
    axname(g, "Plugin");
    itemnamed(g, "debug plugin");
    if (open) {
        for (i32 on = 1; on >= 0; on--) {
            for (iz i = 0; i < d->rows.len; i++) {
                DebugRow *x = &d->rows[i];
                if (!!x->on != on) {
                    continue;
                }
                Str name = on ? concat(&a, x->name, x->stop ? Str(" (stopped)") : Str{})
                              : concat(&a, "Debug ", x->name);
                if (ImGui::Selectable(cstr0(&a, name), x==r,
                                      x->why.len && !on ? ImGuiSelectableFlags_Disabled : 0)) {
                    on ? guidebugpick(g, x->name) : guidebugbegin(g, h, x->name, 0);
                    scheddirty(&g->sched);
                }
                itemnamed(g, concat(&a, "debug pick ", x->name));
                whytip(on ? Str{} : x->why);
            }
        }
        ImGui::EndCombo();
    }
    samelineif(ImGui::CalcTextSize("Reload").x + 2*ImGui::GetStyle().FramePadding.x);
    ImGui::BeginDisabled(!guidebugable(g, h));
    if (ImGui::Button("Reload")) {
        guidebugturn(g, h, r->name, 1);
    }
    itemnamed(g, "debug reload");
    itemtip("Load it again, which runs its prospero_init again, breakpoints and all");
    samelineif(ImGui::CalcTextSize("Stop debugging").x + 2*ImGui::GetStyle().FramePadding.x);
    if (ImGui::Button("Stop debugging")) {
        guidebugturn(g, h, r->name, 0);
    }
    ImGui::EndDisabled();
    itemnamed(g, "debug stop");
    itemtip("Load it plainly again: a call that is stopped goes on (Shift+F5)");
}

static void drawdebugstep(Gui *g, GuiHost *h, DebugRow *r, char const *icon, Str how, Str name,
                          char const *tip)
{
    Str why = guidebugwhynot(g, h, r, 1);
    ImGui::SameLine();
    ImGui::BeginDisabled(why.len || r->sent==r->stop);
    if (iconbutton(icon)) {
        guidebuggo(g, h, r, how);
    }
    ImGui::EndDisabled();
    itemnamed(g, name);
    if (why.len) {
        whytip(why);
    } else {
        itemtip("%s", tip);
    }
}

static void drawdebugbuttons(Gui *g, GuiHost *h, DebugRow *r)
{
    b32 able = guidebugable(g, h);
    b32 left = r->stop && r->sent==r->stop;  // it was told to go on
    if (r->stop || r->next) {
        ImGui::BeginDisabled(!able || left);
        if (iconbutton(ICON_CONTINUE "##debuggo")) {
            guidebuggo(g, h, r, "continue");
        }
        ImGui::EndDisabled();
        itemnamed(g, "debug continue");
        itemtip("%s", r->stop ? "Continue, to the next breakpoint (F5)"
                              : "Let its next call run (F5)");
    } else {
        ImGui::BeginDisabled(!able || !r->debugged);
        if (iconbutton(ICON_PAUSE "##debugpause")) {
            guidebuggo(g, h, r, "pause");
        }
        ImGui::EndDisabled();
        itemnamed(g, "debug pause");
        if (r->debugged) {
            itemtip("Pause: stop the call that runs, else the next one at its first line (F6)");
        } else {
            whytip("The build that runs isn't one for debugging");
        }
    }
    drawdebugstep(g, h, r, ICON_STEPOVER "##debugover", "over", "debug over",
                  "Step over: to the next line, past what it calls (F10)");
    drawdebugstep(g, h, r, ICON_STEPINTO "##debuginto", "into", "debug into",
                  g->mac ? "Step into: into what the line calls (F11, Cmd+;)"
                         : "Step into: into what the line calls (F11)");
    drawdebugstep(g, h, r, ICON_STEPOUT "##debugout", "out", "debug out",
                  g->mac ? "Step out: to the function's caller (Shift+F11, Cmd+Shift+;)"
                         : "Step out: to the function's caller (Shift+F11)");
    ImGui::SameLine();
    ImGui::BeginDisabled(!able || !r->stop || left);
    if (ImGui::Button("End call")) {
        guidebuggo(g, h, r, "end");
    }
    ImGui::EndDisabled();
    itemnamed(g, "debug end");
    if (r->stop) {
        itemtip("End the call here: it fails, and nothing it did counts as its answer");
    } else {
        whytip("Nothing is stopped");
    }
}

// What is stopped, for which session, or what it waits for.
static void drawdebugsays(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    Palette *pal = g->pal;
    guidebugfail(g);
    if (r->problem.len) {
        guidebugsaid(g, a, r->problem, r->failed ? pal->bad : pal->amber);
        itemnamed(g, "debug problem");
    }
    if (!r->stop) {
        b32 some = 0;
        for (iz i = 0; i < r->breaks.len; i++) {
            some |= !r->breaks[i].off;
        }
        Str says = r->loading   ? Str("Loading it for debugging\xe2\x80\xa6") :
                   r->next      ? Str("Its next call stops at its first line.") :
                   !r->debugged ? Str("The build that runs isn't one for debugging. Reload "
                                      "tries again.") :
                   some         ? Str("Waiting for a call to reach a breakpoint.") :
                                  Str("No breakpoint is on. A call stops only if it fails.");
        guidebugsaid(g, a, says, pal->paneldim);
        itemnamed(g, "debug state");
        return;
    }
    GuiSession *s    = r->sid.len ? findsess(g, h, r->sid) : 0;
    Str         says = guidebugsays(&a, r);
    says = concat(&a, says, !r->sid.len          ? Str{} :
                            !s                   ? Str(", for another session") :
                            s==g->sess           ? Str(", for this session") : Str(", for"));
    guidebugsaid(g, a, says, r->kind=="trap" ? pal->bad : pal->amber);
    itemnamed(g, "debug state");
    if (s && s!=g->sess) {
        Str title = shorten(&a, sesstitle(s), 60);
        samelineif(textw(title));
        if (guidebuglink(g, "##debugsess", a, title)) {
            navjump(g);
            guiselect(g, s);
        }
        itemnamed(g, "debug session");
        itemtip("Go to the session");
    }
    if (r->said.len) {
        guidebugsaid(g, a, r->said, pal->bad);
        itemnamed(g, "debug why");
    }
}

static void drawdebugstack(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    if (!r->frames.len || !ImGui::CollapsingHeader("Stack", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    f32 w = 0;
    for (iz i = 0; i < r->frames.len; i++) {
        Arena t = a;
        f32   x = textw(guidebugplace(&t, r->frames[i].source, r->frames[i].line));
        w = x>w ? x : w;
    }
    f32 most = ImGui::GetContentRegionAvail().x*0.6f;
    w = w<most ? w : most;
    if (!ImGui::BeginTable("##debugstack", 2, ImGuiTableFlags_SizingFixedFit)) {
        return;
    }
    ImGui::TableSetupColumn("##func", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("##place", ImGuiTableColumnFlags_WidthFixed, w);
    for (iz i = 0; i < r->frames.len; i++) {
        DebugFrame *f     = &r->frames[i];
        Str         func  = f->func.len ? f->func : Str("(no name)");
        Str         place = guidebugplace(&a, f->source, f->line);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        f32 x0 = ImGui::GetCursorPosX();
        ImGuiSelectableFlags sf = ImGuiSelectableFlags_SpanAllColumns |
                                  ImGuiSelectableFlags_AllowOverlap;
        sf |= f->line ? 0 : ImGuiSelectableFlags_Disabled;
        ImGui::PushID((i32)i);
        b32 click = ImGui::Selectable("##frame", i==r->frame, sf);
        ImGui::PopID();
        Str name = concat(&a, func, f->inlined ? Str(", inlined, ") : Str(", "));
        axname(g, concat(&a, name, place));
        itemnamed(g, guidebugnth(&a, "debug frame ", i));
        if (f->line) {
            itemtip("%s", cstr0(&a, f->source));
        }
        if (click) {
            navjump(g);
            guidebugframe(g, h, r, (i32)i, 1);
        }
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(x0);
        ImGui::PushStyleColor(ImGuiCol_Text, f->own ? g->pal->paneltext : g->pal->paneldim);
        text(elidewidth(&a, func, ImGui::GetContentRegionAvail().x));
        if (f->inlined) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, g->pal->paneldim);
            text(elidewidth(&a, "inlined", ImGui::GetContentRegionAvail().x));
            ImGui::PopStyleColor();
        }
        ImGui::TableNextColumn();
        text(elidewidth(&a, place, ImGui::GetContentRegionAvail().x));
        ImGui::PopStyleColor();
    }
    ImGui::EndTable();
    if (r->depth > r->frames.len) {
        Buf b(&a, 64);
        print(&b, "and ");
        print(&b, r->depth - (i64)r->frames.len);
        print(&b, " more");
        ImGui::TextDisabled("%s", cstr0(&a, finish(&b)));
    }
}

static Str guidebugcallname(Arena *a, DebugCall c)
{
    return c.judge ? concat(a, "Judge ", c.name) : c.name;
}

// Which call to run, as its button and as the list of them.
static void drawdebugcalls(Gui *g, Arena a, u64 engine, Str plugin, DebugDraft *t)
{
    DebugCalls *p    = &g->dbg.calls;
    Str         name = guidebugcallname(&a, t->call);
    b32         open = ImGui::BeginCombo("##debugcall", cstr0(&a, shorten(&a, name, 40)),
                                         ImGuiComboFlags_WidthFitPreview |
                                         ImGuiComboFlags_HeightLargest);
    axname(g, "Call");
    itemnamed(g, "debug run call");
    if (!open) {
        itemtip("What to run: one of its tools, or its judging of a call");
        return;
    }
    for (iz i = 0; i < p->all.len; i++) {
        DebugCall c  = p->all[i];
        b32       is = guidebugcallsame(c, t->call);
        Str       s  = guidebugcallname(&a, c);
        if (ImGui::Selectable(cstr0(&a, s), is)) {
            DebugDraft *now = guidebugdraftof(g, engine, plugin, c);
            if (now) {
                now->kept = 1;
            }
            scheddirty(&g->sched);
        }
        axselected(g, is);
        itemnamed(g, concat(&a, "debug run pick ", s));
    }
    ImGui::EndCombo();
}

// A reply, to read and to copy from: as tall as it needs, to a dozen lines.
static void drawdebugreply(Gui *g, Arena a, char const *id, Str name, Str item, Str s)
{
    ImGuiStyle &st   = ImGui::GetStyle();
    Str         head = utf8head(s, 4<<10);
    ImGui::PushFont(g->fonts.mono, 0);
    f32 lh   = ImGui::GetTextLineHeight();
    f32 most = 12*lh;
    f32 w    = ImGui::GetContentRegionAvail().x - 2*st.FramePadding.x - st.ScrollbarSize;
    f32 h    = head.len<s.len ? most :
               ImGui::CalcTextSize(head.cdata, head.cdata+head.len, false, w>1 ? w : 1).y;
    h = h<lh ? lh : h>most ? most : h;
    ImGui::InputTextMultiline(id, (char *)s.data, (uz)s.len + 1,
                              v2(-FLT_MIN, h + 2*st.FramePadding.y),
                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
    ImGui::PopFont();
    axname(g, name);
    itemnamed(g, item);
    fieldmenu(g, a, (char const *)s.data, 1);
}

// How the last run went, or what it waits for.
static void drawdebugran(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    Palette  *pal = g->pal;
    DebugRan *p   = &g->dbg.ran;
    if (guidebugrunning(r)) {
        Str says = r->stop && r->own ? Str("It is stopped.") :
                   r->stop           ? Str("It waits for the call that is stopped.") :
                   r->loading        ? Str("It waits for the build that is loading.") :
                                       Str("Running\xe2\x80\xa6");
        guidebugsaid(g, a, says, pal->paneldim);
        itemnamed(g, "debug run state");
        return;
    } else if (!r->run || p->engine!=h->uid || p->plugin!=r->name || p->run!=r->run) {
        return;
    }
    Buf b(&a, 256 + p->why.len);
    if (p->why.len) {
        print(&b, p->call.judge ? Str("Its judging of ") : Str{});
        print(&b, p->call.name);
        print(&b, " failed: ");
        print(&b, p->why);
    } else if (p->call.judge) {
        print(&b, "Its verdict on ");
        print(&b, p->call.name);
        print(&b, ": ");
        print(&b, p->verdict);
    } else {
        print(&b, p->call.name);
        print(&b, " returned ");
        print(&b, p->code);
    }
    guidebugsaid(g, a, finish(&b), p->why.len || p->code ? pal->bad : pal->paneltext);
    itemnamed(g, "debug run result");

    Buf f(&a, 128);
    printms(&f, p->us);
    print(&f, " \xc2\xb7 ");
    printmfuel(&f, p->fuel);
    print(&f, " of fuel");
    if (p->replied > p->reply.len) {
        print(&f, " \xc2\xb7 The first of ");
        print(&f, p->replied);
        print(&f, " bytes");
    }
    if (p->fuel || p->us) {
        ImGui::TextDisabled("%s", cstr0(&a, finish(&f)));
    }
    if (p->reply.len) {
        copyallbutton(g, a, p->reply, "debug run copy", "Copy the reply");
        drawdebugreply(g, a, "##debugreply", "Reply", "debug run reply", p->reply);
    } else if (!p->why.len && !p->call.judge) {
        ImGui::TextDisabled("Its reply is empty");
    }
    if (p->display.len) {
        ImGui::TextDisabled("What the user sees of it");
        drawdebugreply(g, a, "##debugdisplay", "What the user sees", "debug run display",
                       p->display);
    }
}

// A call of the user's own.
static void drawdebugrun(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    if (!ImGui::CollapsingHeader("Run a call", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    guidebugcalls(g, h, r);
    guidebugranask(g, h, r);
    DebugCalls *p = &g->dbg.calls;
    DebugDraft *t = guidebugdraft(g, h->uid, r->name);
    if (t) {
        drawdebugcalls(g, a, h->uid, r->name, t);
    }
    if (!t || !t->filled) {
        b32 none = !t && !r->loading && p->engine==h->uid && p->plugin==r->name && !p->id;
        ImGui::TextDisabled("%s", none ? "It has no tools, and judges no calls"
                                       : "Reading\xe2\x80\xa6");
        return;
    }

    // Its input
    i32 n = 1;
    for (char *c = t->text; *c && n<10; c++) {
        n += *c == '\n';
    }
    n = n<3 ? 3 : n;
    ImGui::PushFont(g->fonts.mono, 0);
    ImGui::PushID((i32)t->gen);
    f32 fh    = (f32)n*ImGui::GetTextLineHeight() + 2*ImGui::GetStyle().FramePadding.y;
    b32 enter = ImGui::InputTextMultiline("##debuginput", t->text, DBG_INPUT+1, v2(-FLT_MIN, fh),
                                          ImGuiInputTextFlags_WordWrap |
                                          ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopID();
    ImGui::PopFont();
    b32 held = ImGui::IsItemActive();
    if (ImGui::IsItemEdited()) {
        t->edited = 1;
        t->kept   = 1;
        guidebugcheck(g, t);
    } else if (t->held && !held && !t->edited) {
        p->engine = 0;  // another call may have come meanwhile
    }
    t->held = held;
    axname(g, "Arguments");
    itemnamed(g, "debug run input");
    fieldmenu(g, a, t->text);
    if (t->bad.len) {
        Buf b(&a, 128);
        print(&b, "Line ");
        print(&b, t->badline);
        print(&b, ": ");
        print(&b, t->bad);
        guidebugsaid(g, a, finish(&b), g->pal->amber);
        itemnamed(g, "debug run bad");
    }

    b32 able = guidebugable(g, h) && !t->bad.len && !guidebugrunning(r) &&
               !(g->dbg.runhost==h->uid && awaiting(g, g->dbg.runid));
    ImGui::BeginDisabled(!able);
    b32 click = ImGui::Button("Run");
    ImGui::EndDisabled();
    itemnamed(g, "debug run");
    if (t->bad.len) {
        whytip("Its arguments aren't a JSON object");
    } else if (guidebugrunning(r)) {
        whytip("The last one hasn't ended");
    } else {
        b32 acts = g->sess && g->sess->host==h;
        itemtip("Run it%s (%s)", acts ? ", acting for the session shown as far as the rules "
                                        "allow it without asking" : ", for no session",
                cmdkey(g, &a, "Enter"));
    }
    if (able && (click || enter)) {
        guidebugrun(g, h, r, t);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!t->edited);
    if (ImGui::Button("Reset")) {
        t->edited = 0;
        p->engine = 0;  // asked for, and replaced as it is here
        scheddirty(&g->sched);
    }
    ImGui::EndDisabled();
    itemnamed(g, "debug run reset");
    itemtip("Its latest call's arguments again, or else those that it must have");
    if (t->more.len) {
        Str more = concat(&a, "Optional: ", t->more);
        guidebugsaid(g, a, more, g->pal->paneldim);
        itemnamed(g, "debug run more");
    }
    drawdebugran(g, a, h, r);
}

// The variables' table, the globals', or the watches'. One width of their
// columns is all three's, though each has a name of its own: with one name
// for all, what is in a later one would be known by other IDs as an earlier
// one goes.
static b32 begindebugvars(Gui *g, char const *name)
{
    if (!ImGui::BeginTable(name, 2, ImGuiTableFlags_Resizable |
                           ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_BordersInnerV |
                           ImGuiTableFlags_SizingStretchProp)) {
        return 0;
    }
    ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch, 2);
    ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 3);
    ImGuiTable *t     = ImGui::GetCurrentTable();
    f32        *split = g->dbg.split;
    for (i32 i = 0; i < countof(g->dbg.split); i++) {
        f32 *weight = &t->Columns[i].StretchWeight;
        split[i] = t->LastResizedColumn>=0 ? *weight : split[i];
        *weight  = split[i]>0 ? split[i] : *weight;
    }
    return 1;
}

static f32 debugvarheight(Gui *g)  // a row's, whatever is in it
{
    f32 h = ImGui::GetTextLineHeight();
    ImGui::PushFont(g->fonts.mono, 0);
    f32 m = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    return (h>m ? h : m) + 2*ImGui::GetStyle().CellPadding.y;
}

// The field of a watch being edited, in place of its name.
static void drawdebugedit(Gui *g, Arena a, GuiHost *h, DebugRow *r, DebugVar *v, i64 watch)
{
    DebugPane *p = &g->dbg;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (p->editnew) {
        ImGui::SetKeyboardFocusHere();
    }
    b32 enter = ImGui::InputText("##watchedit", p->edit, sizeof(p->edit),
                                 ImGuiInputTextFlags_EnterReturnsTrue |
                                 ImGuiInputTextFlags_AutoSelectAll);
    b32 left  = ImGui::IsItemDeactivated();
    axname(g, "Watch");
    itemnamed(g, "debug watch field");
    fieldmenu(g, a, p->edit);
    Str path = trim({(u8 *)p->edit, (iz)__builtin_strlen(p->edit)});
    if (enter && path.len && path!=v->path) {
        guidebugwatch(g, h, r->name, watch, path);
    }
    if (enter || (left && !p->editnew)) {
        p->editid = 0;
        scheddirty(&g->sched);
    }
    p->editnew = 0;
}

static void debugvaritems(Gui *g, Arena a, GuiHost *h, DebugRow *r, DebugVar *v, i64 watch)
{
    b32 own  = watch>0 && !v->depth;  // the watch itself
    Str gone = guidebugwhynot(g, h, r, 0);
    Str why  = gone.len ? gone : v->none ? Str("It has no value here") : Str{};
    if (menuitem(g, a, "Copy value", why)) {
        guidebugcopy(g, h, r, v->path);
    }
    if (menuitem(g, a, "Copy name", {})) {
        ImGui::SetClipboardText(cstr0(&a, v->path));
    }
    if (own) {
        if (menuitem(g, a, "Edit", {})) {
            g->dbg.editid   = watch;
            g->dbg.edithost = h->uid;
            g->dbg.editplug = guidebugkeep(g, g->dbg.editplug, r->name);
            g->dbg.editnew  = 1;
            fieldput(g->dbg.edit, v->path);
        }
        if (menuitem(g, a, "Remove", {})) {
            guidebugwatch(g, h, r->name, watch, {});
        }
    } else if (menuitem(g, a, "Add to watches", {})) {
        guidebugwatch(g, h, r->name, 0, v->path);
    }
}

// A row of the variables, or of a watch's: its name, further in as it is
// deeper, and what it holds. A click opens it, or closes it.
static void drawdebugvar(Gui *g, Arena a, GuiHost *h, DebugRow *r, DebugVar *v, i64 watch, iz i,
                         f32 rowh)
{
    Palette     *pal  = g->pal;
    ImGuiStyle  &st   = ImGui::GetStyle();
    f32          em   = ImGui::GetFontSize();
    DebugOpened *o    = v->path.len ? guidebugopened(g, h->uid, r->name, watch, v->path) : 0;
    Str          item = watch>0             ? Str("debug watch ")  :
                        watch==DBG_GLOBALS ? Str("debug global ") : Str("debug var ");
    b32          own  = watch>0 && !v->depth && !v->more;
    ImGui::TableNextRow(ImGuiTableRowFlags_None, rowh);
    ImGui::TableNextColumn();
    if (own && g->dbg.editid==watch) {
        drawdebugedit(g, a, h, r, v, watch);
        ImGui::TableNextColumn();
        return;
    }
    ImGui::PushID((i32)i);
    ImVec2 at = ImGui::GetCursorScreenPos();
    f32    x0 = ImGui::GetCursorPosX() + (f32)v->depth*em*0.8f;
    b32    on = v->more ? v->path.len && (!o || o->most<DW_ROWS) : 1;
    ImGuiSelectableFlags sf = ImGuiSelectableFlags_SpanAllColumns |
                              ImGuiSelectableFlags_AllowOverlap;
    sf |= on ? 0 : ImGuiSelectableFlags_Disabled;
    b32 click = ImGui::Selectable("##var", false, sf);
    if (v->more) {
        Str says = on ? Str("Show more") : Str("There are more than can be shown");
        axname(g, says);
        itemnamed(g, concat(&a, "debug more ", v->path));
        if (click) {
            guidebugexpand(g, h->uid, r->name, watch, v->path, 1);
        }
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(x0 + em);
        ImGui::PushStyleColor(ImGuiCol_Text, pal->paneldim);
        text(elidewidth(&a, says, ImGui::GetContentRegionAvail().x));
        ImGui::PopStyleColor();
        ImGui::PopID();
        return;
    }

    // One that a later one of its name hides goes by its path, as x#2
    Str name = !v->depth && startswith(v->path, v->name) && v->path.len>v->name.len &&
               v->path[v->name.len]=='#' ? v->path : v->name;
    Buf tip(&a, 256);
    print(&tip, v->type);
    print(&tip, v->type.len && v->value.len ? Str("\n") : Str{});
    print(&tip, v->value);
    print(&tip, name==v->name ? Str{} : Str("\nAnother of its name hides it here"));
    print(&tip, r->stop || !own ? Str{} : Str("Shown as a call stops"));
    char const *says = cstr0(&a, finish(&tip));
    Str label = concat(&a, name, v->none ? Str(", ") : Str(" = "));
    label = concat(&a, label, v->value);
    axname(g, concat(&a, label, v->news ? Str(", changed") : Str{}));
    if (v->kids) {
        axexpanded(g, o != 0);
    }
    itemnamed(g, concat(&a, item, v->path.len ? v->path : v->name));
    itemtip("%s", says);
    if (click && v->kids) {
        guidebugexpand(g, h->uid, r->name, watch, v->path, 0);
    }
    if (v->path.len && v->path!="$") {
        if (uirclicked(g)) {
            ImGui::OpenPopup("##varmenu");
        }
        if (ImGui::BeginPopup("##varmenu")) {
            debugvaritems(g, a, h, r, v, watch);
            ImGui::EndPopup();
        }
    }
    if (v->kids) {
        f32 arrow = 0.7f;
        f32 dy    = (ImGui::GetTextLineHeight() - em)/2;
        ImGui::RenderArrow(ImGui::GetWindowDrawList(),
                           v2(at.x + (f32)v->depth*em*0.8f, at.y + dy), pal->paneltext,
                           o ? ImGuiDir_Down : ImGuiDir_Right, arrow);
    }
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(x0 + em);
    text(elidewidth(&a, name, ImGui::GetContentRegionAvail().x));

    ImGui::TableNextColumn();
    f32 bw   = own ? ImGui::CalcTextSize(ICON_CLOSE).x + 2*st.FramePadding.x : 0;
    f32 left = ImGui::GetContentRegionAvail().x - (own ? bw + st.ItemSpacing.x : 0);
    f32 x1   = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - bw;
    if (!v->none) {
        ImGui::PushFont(g->fonts.mono, 0);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, v->none ? pal->paneldim :
                                         v->news ? pal->active : pal->paneltext);
    text(elidewidth(&a, v->value, left));
    ImGui::PopStyleColor();
    if (!v->none) {
        ImGui::PopFont();
    }
    if (own) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(x1);
        ImGui::BeginDisabled(!guidebugable(g, h));
        if (ImGui::SmallButton(ICON_CLOSE "##remove")) {
            guidebugwatch(g, h, r->name, watch, {});
        }
        ImGui::EndDisabled();
        axname(g, concat(&a, "Remove the watch of ", v->path));
        itemnamed(g, concat(&a, "debug watch remove ", v->path));
        itemtip("Remove it");
    }
    ImGui::PopID();
}

static void drawdebugrows(Gui *g, Arena a, GuiHost *h, DebugRow *r, Slice<DebugVar> rows,
                          i64 watch, i32 first)
{
    f32              rowh = debugvarheight(g);
    i32              n    = (i32)rows.len - first;
    ImGuiListClipper clip;
    clip.Begin(n>0 ? n : 0, rowh);
    while (clip.Step()) {
        for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            drawdebugvar(g, a, h, r, &rows[first + i], watch, first + i, rowh);
        }
    }
}

// The variables of the frame picked in the stack. Returns whether they
// show.
static b32 drawdebugvars(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    if (!r->frames.len || !ImGui::CollapsingHeader("Variables", ImGuiTreeNodeFlags_DefaultOpen)) {
        return 0;
    }
    DebugValues *v = &g->dbg.values;
    if (v->at.engine!=h->uid || v->at.plugin!=r->name) {
        ImGui::TextDisabled("Reading\xe2\x80\xa6");
        return 1;
    }
    if (v->wasm) {
        guidebugsaid(g, a, "By WebAssembly's own names: no debug info tells of them.",
                     g->pal->paneldim);
        itemnamed(g, "debug var note");
    }
    if (!v->vars.rows.len) {
        ImGui::TextDisabled("None");
    } else if (begindebugvars(g, "##debugvars")) {
        drawdebugrows(g, a, h, r, v->vars.rows, 0, 0);
        ImGui::EndTable();
    }
    return 1;
}

// The globals of the picked frame's source, which are asked for only while
// they show. Returns whether they do.
static b32 drawdebugglobals(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    b32 show = r->frames.len && ImGui::CollapsingHeader("Globals");
    if (r->frames.len) {
        itemnamed(g, "debug globals");
        itemtip("Those of the source of the function picked in the stack");
    }
    g->dbg.wide = show;
    if (!show) {
        return 0;
    }
    DebugValues *v = &g->dbg.values;
    if (v->at.engine!=h->uid || v->at.plugin!=r->name || !v->globals.id) {
        ImGui::TextDisabled("Reading\xe2\x80\xa6");
    } else if (!v->globals.rows.len) {
        ImGui::TextDisabled("None");
    } else if (begindebugvars(g, "##debugglobals")) {
        drawdebugrows(g, a, h, r, v->globals.rows, DBG_GLOBALS, 0);
        ImGui::EndTable();
    }
    return 1;
}

// The watches, with what they are in the frame picked while a call is
// stopped, and a field to add one. Returns whether they show.
static b32 drawdebugwatches(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    if (!ImGui::CollapsingHeader("Watches", ImGuiTreeNodeFlags_DefaultOpen)) {
        return 0;
    }
    DebugPane   *p    = &g->dbg;
    DebugValues *v    = &p->values;
    b32          here = r->stop && v->at.engine==h->uid && v->at.plugin==r->name;
    if (p->edithost!=h->uid || p->editplug!=r->name) {
        p->editid = 0;  // of a plugin that no longer shows
    }
    if (r->watches.len && begindebugvars(g, "##debugwatches")) {
        f32 rowh = debugvarheight(g);
        for (iz i = 0; i < r->watches.len; i++) {
            DebugWatch      w    = r->watches[i];
            DebugVar        none = {};
            Slice<DebugVar> rows = {};
            for (iz k = 0; here && k<v->watches.len; k++) {
                rows = v->watches[k].id==w.id ? v->watches[k].rows : rows;
            }
            none.name = w.path;
            none.path = w.path;
            ImGui::PushID((i32)w.id);
            drawdebugvar(g, a, h, r, rows.len && rows[0].path==w.path ? &rows[0] : &none, w.id, 0,
                         rowh);
            drawdebugrows(g, a, h, r, rows, w.id, 1);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    // What is typed is of the plugin that it was typed for, and waits for
    // that as another shows, until something is typed for the other
    b32   mine = p->addhost==h->uid && p->addplug==r->name;
    char *add  = mine ? p->add : p->addnew;
    ImGui::PushID((i32)(u32)(hash(r->name) ^ h->uid));
    ImGui::SetNextItemWidth(-FLT_MIN);
    b32 enter = ImGui::InputTextWithHint("##watchadd", "Add a watch: list->next, words[2], a global",
                                         add, sizeof(p->add),
                                         ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopID();
    axname(g, "Watch to add");
    itemnamed(g, "debug watch add");
    fieldmenu(g, a, add);
    if (!mine && add[0]) {
        fieldput(p->add, {(u8 *)add, (iz)__builtin_strlen(add)});
        add[0]     = 0;
        p->addhost = h->uid;
        p->addplug = guidebugkeep(g, p->addplug, r->name);
        p->addid   = 0;
    }
    Str path = trim({(u8 *)p->add, (iz)__builtin_strlen(p->add)});
    if (enter && path.len && !awaiting(g, p->addid)) {
        p->addid   = guidebugwatch(g, h, r->name, 0, path);
        p->addsent = hash(path);
    }
    return 1;
}

static void drawdebugbreaks(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    if (!ImGui::CollapsingHeader("Breakpoints", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    } else if (!r->breaks.len) {
        guidebugsaid(g, a, "None. A click beside a line of its source in Files sets one, as "
                           "does F9.", g->pal->paneldim);
        return;
    }
    ImGuiStyle &st = ImGui::GetStyle();
    f32         bw = iconw();
    for (iz i = 0; i < r->breaks.len; i++) {
        DebugBreak *b     = &r->breaks[i];
        Str         place = guidebugplace(&a, b->source, guidebugat(b));
        b32         on    = !b->off;
        ImGui::PushID((i32)b->id);
        ImGui::BeginDisabled(!guidebugable(g, h));
        if (checkbox("##on", &on)) {
            guidebugchange(g, h, r->name, b->id, on ? BREAK_ON : BREAK_OFF);
        }
        axname(g, concat(&a, "Breakpoint at ", place));
        ImGui::EndDisabled();
        itemnamed(g, concat(&a, "debug break on ", place));
        itemtip("%s", b->off ? "Switch it on" : "Switch it off, and keep it");
        ImGui::SameLine();

        f32 x0 = ImGui::GetCursorPosX();
        f32 w  = ImGui::GetContentRegionAvail().x - bw - st.ItemSpacing.x;
        w = w>1 ? w : 1;
        ImGui::AlignTextToFramePadding();
        if (ImGui::Selectable("##go", false, ImGuiSelectableFlags_AllowOverlap, v2(w, 0))) {
            navjump(g);
            guidebugshow(g, h, r, b->source, guidebugat(b), 1);
        }
        axname(g, concat(&a, "Show ", place));
        itemnamed(g, concat(&a, "debug break ", place));
        itemtip("%s", cstr0(&a, b->source));
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(x0);
        ImGui::PushStyleColor(ImGuiCol_Text, b->off ? g->pal->paneldim : g->pal->paneltext);
        text(elidewidth(&a, place, w));
        ImGui::PopStyleColor();
        Str more = !b->at ? Str("no code there") : trim(b->text);
        f32 left = x0 + w - rightof();
        if (more.len && left>textw("mmm")) {
            ImGui::SameLine();
            if (b->at) {
                ImGui::PushFont(g->fonts.mono, 0);
            }
            ImGui::PushStyleColor(ImGuiCol_Text, b->at ? g->pal->paneldim : g->pal->amber);
            text(elidewidth(&a, more, left));
            ImGui::PopStyleColor();
            if (b->at) {
                ImGui::PopFont();
            }
        }
        ImGui::SameLine(x0 + w + st.ItemSpacing.x);
        ImGui::BeginDisabled(!guidebugable(g, h));
        if (iconbutton(ICON_CLOSE "##remove")) {
            guidebugchange(g, h, r->name, b->id, BREAK_REMOVE);
        }
        ImGui::EndDisabled();
        axname(g, concat(&a, "Remove the breakpoint at ", place));
        itemnamed(g, concat(&a, "debug break remove ", place));
        itemtip("Remove it");
        ImGui::PopID();
    }
}

static void drawdebugsources(Gui *g, Arena a, GuiHost *h, DebugRow *r)
{
    DebugPane *p    = &g->dbg;
    b32        open = ImGui::CollapsingHeader("Sources", ImGuiTreeNodeFlags_DefaultOpen);
    if (open || p->openfor.len) {
        guidebugsources(g, h, r);
    }
    if (!open) {
        return;
    } else if (p->srchost!=h->uid || p->srcof!=r->name || !p->sources.len) {
        ImGui::TextDisabled(awaiting(g, p->srcid) || p->srcloads<0 ? "Reading\xe2\x80\xa6" : "None");
        return;
    }
    iz               common = guidebugcommon(p->sources);
    ImGuiListClipper clip;
    clip.Begin((i32)p->sources.len);
    while (clip.Step()) {
        for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            Str source = p->sources[i];
            Str name   = cuthead(source, common);
            f32 x0     = ImGui::GetCursorPosX();
            ImGui::PushID(i);
            b32 click = ImGui::Selectable("##source", false, ImGuiSelectableFlags_AllowOverlap);
            ImGui::PopID();
            axname(g, name);
            itemnamed(g, concat(&a, "debug source ", name));
            itemtip("%s", cstr0(&a, source));
            if (click) {
                navjump(g);
                guidebugshow(g, h, r, source, 0, 1);
            }
            ImGui::SameLine(0, 0);
            ImGui::SetCursorPosX(x0);
            text(elidewidth(&a, name, ImGui::GetContentRegionAvail().x));
        }
    }
}

static void drawdebug(Gui *g)
{
    GuiHost  *h    = plughost(g);
    GuiDebug *d    = guidebugof(h);
    Arena     a    = g->frame;
    Str       note = !h->up               ? Str("Its host is not connected.") :
                     !hostcap(h, "debug") ? Str("This engine is a version without a debugger "
                                                "for plugins.") :
                     !d                   ? Str("Reading\xe2\x80\xa6") :
                     !d->rows.len         ? Str("No plugins. Settings, Plugins, is where they "
                                                "are set up.") : Str{};
    if (note.len) {
        guidebugsaid(g, a, note, g->pal->paneldim);
        return;
    }
    DebugRow *r = guidebugcur(g);
    if (!r) {
        guidebugfail(g);
        drawdebuglist(g, a, h, d);
        return;
    }
    drawdebughead(g, a, h, d, r);
    drawdebugbuttons(g, h, r);
    drawdebugsays(g, a, h, r);
    if (ImGui::BeginChild("##debuglists")) {
        drawdebugstack(g, a, h, r);
        b32 vars    = drawdebugvars(g, a, h, r);
        b32 globals = drawdebugglobals(g, a, h, r);
        b32 watches = drawdebugwatches(g, a, h, r);
        if (vars || globals || (watches && r->watches.len)) {
            guidebugvalues(g, h, r);
        }
        drawdebugbreaks(g, a, h, r);
        drawdebugrun(g, a, h, r);
        drawdebugsources(g, a, h, r);
    }
    ImGui::EndChild();
}
