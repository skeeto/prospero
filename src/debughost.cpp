// Debugging plugins: the engine's side of the Debug pane
//
// plugin.cpp stops a plugin's calls and steps them (its "Debugging"). A
// frontend asks for that by one command, and hears by one record that
// something it may show has changed, upon which it asks again: so every
// window shows a stop at once, and none polls.
//
//   debug {op, ...}, replied to late (host.cpp):
//
//   state                       each plugin, below
//   on {plugin}                 loads it for debugging; a failed one stops
//                               at the first line that it runs
//   off {plugin} or {all}       it goes on, and loads plainly
//   find {path, cwd, away?}     the plugins that a file is a source of
//   source {plugin, source, cwd, tabs?}   where a source is on this
//                               computer: as one of tabs, if that is the file
//   sources {plugin}            its own sources, those with code
//   break {plugin, source, line, text, file?, off?}   sets a breakpoint,
//   break {plugin, break, line?, text?, off?}   changes one, by its id,
//   break {plugin, break, remove}               and removes it
//   vars {plugin, stop, frame, open?}   the variables in one of the
//                               stop's frames, and what the watches are there
//   value {plugin, stop, frame, path}   all of one of them
//   watch {plugin, path}        adds a watch,
//   watch {plugin, watch, path}   changes one, by its id,
//   watch {plugin, watch, remove}   and removes it
//   go {plugin, how, stop?, source?, line?}   how is "pause", or of the
//                               stop: "continue", "over", "into", "out",
//                               "line" (to source's line) or "end"
//   calls {plugin, sid?, name?, judge?}   what of it can be run, and what
//                               the call named might have for arguments
//   run {plugin, name, judge?, args, sid?}   runs a call of its tool name,
//                               or its judging of a call of name
//   ran {plugin, run}           how that went, once it is over
//
//   debug {rev, loads}          the record. loads moves only with what
//                               find answers: a load, or debugging begun
//
// state's plugins: name; from, the computer that delivered it, where its
// sources are; on, and debugged once the build that runs is one loaded
// for it; loading, that another build is; problem; why it can't be
// debugged; next, that its next call is to stop; breaks, each {id,
// source, file, line, text, off, at}, at where it stops, 0 for nowhere,
// if a build for debugging is here; watches, each {id, path}; and stop,
// {id, kind, why, call, tool, sid, worker, again, depth, frames}: again,
// that the call had stopped before, and the frames innermost first, each
// {func, source, line, own, inline}, inline where the compiler put the
// call in the code of the next. A build may stop as it loads, before it
// runs. And run, the last call that was run, {id, name, judge, over}; a
// stop of it has run for its sid. called is how many calls were seen whose
// arguments a run may have, which a frontend asks for again (calls) as it
// moves.
//
// vars has rows, those of the variables, and watches, each {id, rows}. A
// row is {depth, name, path, type, value or why, kids, open}: why it has no
// value; path, by which it can be opened (kids), watched, or asked for
// whole, if it has one. Those in one that is open come after it, deeper.
// One with more in place of these says that there are more in path than
// were shown, or without a path, that there was no room for more. What is
// open is the frontend's to know: open lists it, {path, most, watch}, most
// how many rows of it to show, and watch the watch whose row it is. Where
// no debug info tells the frame's variables, wasm says that these are the
// function's locals by WebAssembly's own names (wasmvars.cpp).
//
// A source is known by its path in the plugin's line info. The file that
// a frontend shows is one if that is its path, or it has its name and is
// that file by a link. A plugin built on another computer has none of its
// own sources at their paths: then they are those files below the
// session's folder that a trailing part of their paths names, the longest
// there is, if the others of the same folder are beside it. Never so for
// a toolchain's: Rust's std has a src/lib.rs too. Whatever touches a
// source runs on the file workers (fswork.cpp), and a network's or a
// device's path, which a module may well name, is never touched.
//
// Debugging is a state, not a setting. It ends as the last frontend that
// asked anything goes for good (host.cpp), and as the engine stops. The
// breakpoints stay, in plugins/breakpoints.json of the state directory,
// each with its line's text, by which it follows an edit (plugfollow; the
// frontend moves those of a plugin delivered here, whose files it has).
// Another engine may keep its own there too, as a background host does.
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    DEBUG_KEPT  = 1 << 20,  // bytes read of the breakpoints kept
    DEBUG_PARTS = 64,       // trailing parts of a path that are looked for
    DEBUG_MAYBE = 256,      // sources that may be a file, looked for so
    DEBUG_NEAR  = 8,        // others of a plugin's that tell where it was built
    DEBUG_TABS  = 16,       // a frontend's tabs that may be a source
    DEBUG_LIST  = 1 << 20,  // bytes, about, told of its sources' paths
    DEBUG_ARG   = 3 << 19,  // bytes for a worker, whose region holds them
                            // thrice, and a frontend's inbox its reply
    DEBUG_CALLS = 256,      // calls told of that can be run
    DEBUG_MORE  = 1 << 10,  // bytes told of a tool's other parameters
    DEBUG_OPEN  = 256,      // paths open in a listing of variables
    DEBUG_SHOWN = 512 << 10,  // bytes of listings, then none has rows opened:
                              // a window takes a line of 2 MiB (INBOX_CAP)
    DEBUG_VALUE = 64 << 10, // bytes told of one of them
    DEBUG_VARS  = 8 << 20,  // and those that reading them takes
};

struct DebugHost {
    PlugDebug *plugs;  // of every plugin there has been, by name
    i64        born;   // when this engine began, by which a window knows it
    i64        rev;    // told of
    i64        saved;  // the breakpoints' changes kept
    i64        again;  // when to try that again, as it failed (os_ticks)
    Str        kept;   // this engine's breakpoints and watches as last kept:
    Region    *region; // what the file has beyond them is another engine's
};

static DebugHost *newdebughost(Arena *perm, i64 now)
{
    DebugHost *d = alloc<DebugHost>(perm);
    d->born = now;
    return d;
}

// A plugin's debugging, by its name, made if it has none yet.
static PlugDebug *debugof(Engine *e, Str name)
{
    PlugDebug **p = &e->debug->plugs;
    for (; *p && (*p)->name!=name; p = &(*p)->next) {}
    if (!*p) {
        *p = alloc<PlugDebug>(&e->perm);
        (*p)->name = clone(&e->perm, name);
    }
    return *p;
}

static b32 debugging(Engine *e, Str name)
{
    b32 r = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        r |= d->on && d->name==name;
    }
    return r;
}

static i32 debugcount(Engine *e)  // of those being debugged
{
    i32 r = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        r += d->on != 0;
    }
    return r;
}

// When to look for new builds of the plugins being debugged, whose
// modules are otherwise looked at only as there is mail.
static i64 debugnext(Engine *e)
{
    return debugcount(e) && !e->quitting ? e->cfg->polled+CFG_POLL : I64MAX;
}


// Breakpoints kept

static Str debugpath(Engine *e, Arena *a)
{
    return join(a, join(a, e->statedir, "plugins"), "breakpoints.json");
}

static i64 debugchanges(Engine *e)
{
    i64 n = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        n += d->changes;
    }
    return n;
}

static void debugaddwatch(Engine *e, Arena scratch, PlugDebug *d, Str path)
{
    Slice<DbgWatch> all = {};
    for (iz i = 0; i < d->watches.len; i++) {
        all = push(&scratch, all, d->watches[i]);
    }
    all = push(&scratch, all, {++d->ids, path});
    dbgwatch(e->os, d, all, scratch);
}

static Str debuglists[] = {"breakpoints", "watches"};  // that the file has

// Note those that this engine has kept, now that it read or wrote them.
static void debugkept(Engine *e, Str ours)
{
    DebugHost *h = e->debug;
    if (!h->region && !(h->region = os_reserve(e->os, (iz)2*DEBUG_KEPT))) {
        os_oom();
    }
    Arena a = newarena(h->region);
    h->kept = ours.len<=DEBUG_KEPT ? clone(&a, ours) : Str{};
}

// Whether a list of those kept has one, by whose it is, and where or of
// what.
static b32 debughas(Json *list, Json *b)
{
    b32 r = 0;
    for (Json *x = list->child; x && !r; x = x->next) {
        r = jsonstr(jsonget(x, "plugin"))==jsonstr(jsonget(b, "plugin")) &&
            linesame(jsonstr(jsonget(x, "source")), jsonstr(jsonget(b, "source"))) &&
            jsonstr(jsonget(x, "path"))==jsonstr(jsonget(b, "path")) &&
            jsonint(jsonget(x, "line"), 0)==jsonint(jsonget(b, "line"), 0);
    }
    return r;
}

// Those of this engine, as the file has them.
static Str debugours(Engine *e, Arena *a)
{
    Buf     b(a, 1<<14);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "breakpoints");
    putarray(&w);
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        for (iz i = 0; i < d->breaks.len; i++) {
            DbgBreak *k = &d->breaks[i];
            putobject(&w);
            putstrkey(&w, "plugin", d->name);
            putstrkey(&w, "source", k->source);
            if (k->file.len) {
                putstrkey(&w, "file", k->file);
            }
            putintkey(&w, "line", k->line);
            putstrkey(&w, "text", k->text);
            if (k->off) {
                putintkey(&w, "off", 1);
            }
            putend(&w);
        }
    }
    putend(&w);
    putkey(&w, "watches");
    putarray(&w);
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        for (iz i = 0; i < d->watches.len; i++) {
            putobject(&w);
            putstrkey(&w, "plugin", d->name);
            putstrkey(&w, "path", d->watches[i].path);
            putend(&w);
        }
    }
    putend(&w);
    putend(&w);
    return finish(&b);
}

static void debugread(Engine *e, Arena scratch)
{
    Read  rd = os_read(e->os, &scratch, debugpath(e, &scratch), DEBUG_KEPT);
    Json *j  = jsonparse(&scratch, rd.err==READ_OK ? rd.data : Str("{}")).root;
    for (Json *x = jsonget(j, "breakpoints")->child; x; x = x->next) {
        Str      name = jsonstr(jsonget(x, "plugin"));
        Str      file = jsonstr(jsonget(x, "file"));
        i64      line = jsonint(jsonget(x, "line"), 0);
        DbgBreak b    = {};
        b.source = jsonstr(jsonget(x, "source"));
        b.file   = file.len ? file : Str{};
        b.text   = jsonstr(jsonget(x, "text"));
        b.line   = line>0 && line<=0x7fffffff ? (i32)line : 0;
        b.off    = jsonflag(jsonget(x, "off"), 0);
        PlugDebug *d = name.len && b.source.len && b.line ? debugof(e, name) : 0;
        b32 twice = 0;  // as by two spellings, from before those were one
        for (iz i = 0; d && i<d->breaks.len; i++) {
            twice |= d->breaks[i].line==b.line && linesame(d->breaks[i].source, b.source);
        }
        if (d && !twice && d->breaks.len<DBG_BREAKS) {
            Arena a = scratch;
            b.id = ++d->ids;
            Slice<DbgBreak> all = {};
            for (iz i = 0; i < d->breaks.len; i++) {
                all = push(&a, all, d->breaks[i]);
            }
            all = push(&a, all, b);
            dbgkeep(e->os, d, all, a);
        }
    }
    for (Json *x = jsonget(j, "watches")->child; x; x = x->next) {
        Str        name = jsonstr(jsonget(x, "plugin"));
        Str        path = jsonstr(jsonget(x, "path"));
        PlugDebug *d    = name.len && path.len && path.len<=DBG_PATH ? debugof(e, name) : 0;
        if (d && d->watches.len<DBG_WATCH) {
            debugaddwatch(e, scratch, d, path);
        }
    }
    e->debug->saved = debugchanges(e);
    debugkept(e, debugours(e, &scratch));
}

// Keep them: returns 0 where that can't be. What another engine has kept
// stays, as does a file that can't be read, which none that is too large
// may become.
static b32 debugsave(Engine *e, Arena scratch)
{
    Str     path = debugpath(e, &scratch);
    Read    rd   = os_read(e->os, &scratch, path, DEBUG_KEPT);
    JsonDoc now  = jsonparse(&scratch, trim(rd.data).len ? rd.data : Str("{}"));
    if ((rd.err!=READ_OK && rd.err!=READ_NOTFOUND) || !now.ok) {
        return 0;
    }
    Str     text = debugours(e, &scratch);
    Json   *was  = jsonparse(&scratch, e->debug->kept).root;
    Json   *ours = jsonparse(&scratch, text).root;
    Buf     b(&scratch, 1<<14);
    JsonOut w = {&b};
    putobject(&w);
    for (iz i = 0; i < countof(debuglists); i++) {
        Json *mine = jsonget(ours, debuglists[i]);
        Json *had  = jsonget(was, debuglists[i]);
        putkey(&w, debuglists[i]);
        putarray(&w);
        for (Json *x = mine->child; x; x = x->next) {
            putjson(&w, x);
        }
        for (Json *x = jsonget(now.root, debuglists[i])->child; x; x = x->next) {
            if (!debughas(mine, x) && !debughas(had, x)) {
                putjson(&w, x);
            }
        }
        putend(&w);
    }
    putend(&w);
    putbyte(&b, '\n');
    Str out = finish(&b);
    Str dir = join(&scratch, e->statedir, "plugins");
    os_mkdirs(e->os, scratch, dir);
    b32 r = out.len<=DEBUG_KEPT && os_write(e->os, scratch, path, out);
    if (r) {
        debugkept(e, text);
    }
    return r;
}


// News

// Load the plugins being debugged whose source maps changed since their
// latest load, even one that failed, once more: a build may write the map
// after the module, which loads as it comes.
static void debugmaps(Engine *e, Arena scratch)
{
    b32 any = 0;
    for (Plugin *p = e->plugins; p; p = p->next) {
        Arena   a = scratch;
        Plugin *q = p->succ ? p->succ : p;
        if (!p->dbg->on || !q->mapped) {
            continue;
        }
        Stat now = plugmap(e->os, &a, q->conf.path, q->mapurl).file;
        if (!samefile(now, p->dbg->map)) {
            p->dbg->map = now;
            p->sum      = 0;
            any         = 1;
        }
    }
    if (any) {
        plugsync(e, scratch);
    }
}

static void debugrunnext(Engine *, Arena, PlugDebug *);

// After each round of the engine's loop: tell the frontends of what
// changed, and keep the breakpoints that did.
static void debugtick(Engine *e, Arena scratch)
{
    i64 rev   = 0;
    i64 loads = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        debugrunnext(e, scratch, d);
        rev   += d->serial;
        loads += d->loads;
    }
    i64 now     = os_ticks(e->os);
    i64 changes = debugchanges(e);
    if (changes!=e->debug->saved && (rev!=e->debug->rev || now>=e->debug->again)) {
        e->debug->again = now + CFG_POLL;
        e->debug->saved = debugsave(e, scratch) ? changes : e->debug->saved;
    }
    if (rev == e->debug->rev) {
        return;
    }
    e->debug->rev = rev;
    Buf   b(&scratch, 128);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_DEBUG);
    putintkey(&w.json, "rev", rev);
    putintkey(&w.json, "loads", loads);
    emit(e, evend(&w));
}


// Beginning and ending

// The build of a plugin that debugging shows: the one that runs, but the
// one to replace it where that stopped, or is the first for debugging.
static Plugin *debugbuild(Plugin *p)
{
    Plugin *s = p->succ;
    return s && s->module && s->conf.debug && (s->halt.slot || !p->conf.debug) ? s : p;
}

// Why a plugin can't be debugged, else null. One whose module declined
// can: that is what to look into.
static Str debugwhynot(Plugin *p, Arena scratch)
{
    if (p->state == PLUGIN_OFF) {
        return "it is off (enabled = no)";
    } else if (p->state == PLUGIN_FETCHING) {
        return "its module isn't here yet";
    } else if (!p->module) {
        return "its module doesn't load";
    }
    LineInfo *src = pluglines(p, scratch);
    return src->err.len ? src->err : p->srcown ? Str{} :
           Str("its own code has no line info, only its toolchain's");
}

// Debug a plugin, or load it for debugging once more, where its latest
// build so loaded failed: returns why not, else null.
static Str debugon(Engine *e, Plugin *p, Arena scratch)
{
    PlugDebug *d   = p->dbg;
    Str        why = debugwhynot(p, scratch);
    if (why.len) {
        return why;
    }
    if (p->state == PLUGIN_FAILED) {
        d->stopnext = d->entry = 1;  // it may fail again without a trap
    }
    if (d->on) {
        p->sum = 0;  // as a reload
    } else {
        plugredebug(p);
    }
    d->on = 1;
    d->serial++;
    d->loads++;
    plugsync(e, scratch);
    return {};
}

// A session that waits for a plugin being debugged waits however long
// that takes (T_TOOL), and as debugging ends, as long as for a new call.
static void debugoff(Engine *e, PlugDebug *d, Arena scratch)
{
    Plugin *p = d->on ? plugnamed(e, d->name) : 0;  // which it has, if on
    if (!p) {
        return;
    }
    d->loads++;
    plugundebug(p, os_ticks(e->os));
    for (Session *s = e->sessions; s; s = s->next) {
        if (!s->timers[T_TOOL]) {
            // it waits for nothing
        } else if (s->plugtool && s->plugtool->plugin==d->name) {
            arm(s, T_TOOL, p->conf.tooltimeout + 10*SEC);
        } else if (s->web && s->web->job && s->web->plug==d->name) {
            webagain(e, s->web);
        }
    }
    for (RelayServe *v = e->relay->serves; v; v = v->next) {
        if (v->web && v->web->job && v->web->plug==d->name) {
            webagain(e, v->web);
        }
    }
    for (SkillFetch *f = e->skillfetches; f; f = f->next) {
        if (f->plugin==d->name && !f->held) {
            f->by = os_ticks(e->os) + p->conf.tooltimeout + 10*SEC;
        }
    }
    if (!e->quitting) {
        plugsync(e, scratch);
    }
}

// Whether a call that was run from the debugger, and hasn't ended, acts for
// a session. It may be stopped for hours.
static b32 debugactsfor(Engine *e, Str sid)
{
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        if (d->run.id && !d->run.over && d->run.sid==sid) {
            return 1;
        }
    }
    return 0;
}

static void debugoffall(Engine *e, Arena scratch)
{
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        Plugin *p = plugnamed(e, d->name);
        DbgRun *x = &d->run;
        if (e->quitting && x->id && !x->over) {
            if (p && !x->waits) {
                plugforget(p, x->sid, -x->id);  // no turn's, so none ends it
            }
            x->over  = 1;
            x->waits = 0;
        }
        debugoff(e, d, scratch);
    }
}


// Sources

// A source at its own path on this computer, else null.
static Str debugat(FsCall *c, Arena *a, Str source)
{
    FsEnv *v = (FsEnv *)c->ctx;
    FsPath p = pathroot(source, HOST_WINDOWS) ? fspath(v, a, source, c) : FsPath{};
    b32    r = p.path.len && !p.bad && !p.marked && os_stat(v->os, *a, p.path).type==STAT_FILE;
    return r ? p.path : Str{};
}

// Whether a path below the session's folder is a file, unless a link on
// it goes to the network.
static b32 debugbelow(FsCall *c, Arena scratch, Str path)
{
    FsEnv *v = (FsEnv *)c->ctx;
    return !devicepath(path, HOST_WINDOWS) && fsat(c, path, 1) &&
           !os_linkfar(v->os, scratch, path) && os_stat(v->os, scratch, path).type==STAT_FILE;
}

// Whether a plugin was built on this computer: one of near, some of its
// own sources, is at its path.
static b32 debughere(FsCall *c, Arena scratch, Json *near)
{
    b32 r = 0;
    for (Json *x = near->child; x && !r; x = x->next) {
        Arena t = scratch;
        r = debugat(c, &t, jsonstr(x)).len != 0;
    }
    return r;
}

// Where a source of a plugin is on this computer: at its own path, or for
// a plugin built elsewhere, below cwd, unless that is null, by the longest
// trailing part of it that names a file there with those of beside, names
// of others in its folder. Null if it is nowhere.
static Str debuglocate(FsCall *c, Arena *a, Str source, Json *beside, Str cwd)
{
    FsEnv *v = (FsEnv *)c->ctx;
    Str    r = debugat(c, a, source);
    FsPath p = !r.len && cwd.len ? fspath(v, a, cwd, c) : FsPath{};
    if (!p.path.len || p.bad || p.marked) {
        return r;
    }
    iz at = source.len;
    iz is = -1;
    for (i32 i = 0; i<DEBUG_PARTS && at>0; i++) {
        for (at--; at>0 && source[at-1]!='/'; at--) {}
        Arena t    = *a;
        Str   part = join(&t, p.path, cuthead(source, at));
        b32   ok   = debugbelow(c, t, part);
        for (Json *x = beside->child; ok && x; x = x->next) {
            Arena u     = t;
            Str   other = join(&u, parentdir(part), jsonstr(x));
            ok = debugbelow(c, u, other);
        }
        is = ok ? at : is;  // a longer one may be there too
    }
    return is<0 ? Str{} : join(a, p.path, cuthead(source, is));
}

static b32 debugsamefile(FsCall *c, Arena scratch, Str a, Str b)
{
    FsEnv *v  = (FsEnv *)c->ctx;
    Str    ra = fsat(c, a, 1) ? os_realpath(v->os, &scratch, a) : Str{};
    Str    rb = ra.data && fsat(c, b, 1) ? os_realpath(v->os, &scratch, b) : Str{};
    return ra.data && rb.data && (HOST_WINDOWS ? equalfold(ra, rb) : ra==rb);
}

// find's reply, from a worker: the plugins found (debugfind), and those
// of maybe with a source that is the file, each as its text says.
static Str fsdofind(FsCall *c, Json *j)
{
    FsEnv *v    = (FsEnv *)c->ctx;
    Str    path = jsonstr(jsonget(j, "path"));
    Str    cwd  = jsonstr(jsonget(j, "cwd"));
    Buf    b(c->mem, 1024 + 6*path.len + c->arg.len);
    EvOut  w = evbegin(&b, {}, 0, os_time(v->os), EV_REPLY);
    putintkey(&w.json, "id", c->id);
    putintkey(&w.json, "ok", 1);
    putstrkey(&w.json, "path", path);
    putintkey(&w.json, "loads", jsonint(jsonget(j, "loads"), 0));
    putkey(&w.json, "plugins");
    putarray(&w.json);
    for (Json *x = jsonget(j, "found")->child; x; x = x->next) {
        putraw(&w.json, jsonstr(x));
    }
    FsPath p  = fspath(v, c->mem, path, c);
    b32    ok = p.path.len && !p.bad && !p.marked;
    for (Json *m = jsonget(j, "maybe")->child; ok && m; m = m->next) {
        Str below = debughere(c, *c->mem, jsonget(m, "near")) ? Str{} : cwd;
        for (Json *x = jsonget(m, "sources")->child; x; x = x->next) {
            Arena a      = *c->mem;  // each one's given back
            Str   source = jsonstr(jsonget(x, "source"));
            Str   at     = debuglocate(c, &a, source, jsonget(x, "beside"), below);
            if (at.len && debugsamefile(c, a, at, p.path)) {
                putraw(&w.json, jsonstr(jsonget(x, "text")));
            }
        }
    }
    putend(&w.json);
    return evend(&w);
}

// source's reply, from a worker.
static Str fsdosource(FsCall *c, Json *j)
{
    FsEnv *v      = (FsEnv *)c->ctx;
    Str    source = jsonstr(jsonget(j, "source"));
    Str    cwd    = debughere(c, *c->mem, jsonget(j, "near")) ? Str{} : jsonstr(jsonget(j, "cwd"));
    Str    file   = debuglocate(c, c->mem, source, jsonget(j, "beside"), cwd);
    Json  *tab    = file.len ? jsonget(j, "tabs")->child : 0;
    for (i32 i = 0; tab && i<DEBUG_TABS; i++, tab = tab->next) {
        Arena  a = *c->mem;
        FsPath p = fspath(v, &a, jsonstr(tab), c);
        if (p.path.len && !p.bad && !p.marked && debugsamefile(c, a, file, p.path)) {
            file = jsonstr(tab);
            break;
        }
    }
    Buf    b(c->mem, 1024 + 6*source.len + 6*file.len);
    EvOut  w = evbegin(&b, {}, 0, os_time(v->os), EV_REPLY);
    putintkey(&w.json, "id", c->id);
    putintkey(&w.json, "ok", 1);
    putstrkey(&w.json, "source", source);
    if (file.len) {
        putstrkey(&w.json, "file", file);
    }
    return evend(&w);
}

// Which of a plugin's files have code, by their rows.
static b32 *debugused(Arena *a, LineInfo *li)
{
    b32 *r = alloc<b32>(a, li->files.len);
    for (iz i = 0; i < li->rows.len; i++) {
        LineRow *k = &li->rows[i];
        if (k->line && k->file>=0) {
            r[k->file] = li->files[k->file].own;
        }
    }
    return r;
}

static b32 debuglineless(i32 *a, i32 *b)
{
    return *a < *b;
}

// The lines of a file where a breakpoint can go, as pairs of the first
// and the last of each run of them. They are in w's own arena, so that
// its text doesn't grow over them.
static void debugputlines(JsonOut *w, Plugin *p, i32 file, Arena *a)
{
    Slice<i32> t = {};
    for (iz i = 0; i < p->places.len; i++) {
        DbgPlace *l = &p->places[i];
        if (l->file==file && l->flags&PLACE_BREAK) {
            t = push(a, t, l->line);
        }
    }
    sort(t.data, t.len, debuglineless, *a);
    putarray(w);
    for (iz i = 0; i < t.len;) {
        iz k = i + 1;
        for (; k<t.len && t[k]-t[k-1]<=1; k++) {}
        putint(w, t[i]);
        putint(w, t[k-1]);
        i = k;
    }
    putend(w);
}

// What find says of a plugin that a file is a source of.
static Str debugfound(Plugin *p, i32 file, Arena *a)
{
    Plugin *q = debugbuild(p);
    Buf     b(a, 256);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "name", p->name);
    putstrkey(&w, "source", q->src.files[file].path);
    putintkey(&w, "on", p->dbg->on);
    if (!p->conf.sha.len) {
        putintkey(&w, "built", q->file.mtime);
    }
    if (p->dbg->on && q->places.len) {
        putkey(&w, "lines");
        debugputlines(&w, q, file, a);
    }
    putend(&w);
    return finish(&b);
}

// Some of a plugin's own sources, for debughere, or the names of those in
// the folder of one, for debuglocate.
static void debugputnear(JsonOut *w, LineInfo *li, b32 *used, Str of)
{
    putkey(w, of.len ? Str("beside") : Str("near"));
    putarray(w);
    for (iz i = 0, n = 0; i<li->files.len && n<DEBUG_NEAR; i++) {
        Str f = li->files[i].path;
        if (used[i] && (!of.len || (!linesame(f, of) && linesame(parentdir(f), parentdir(of))))) {
            putstr(w, of.len ? basename(f) : f);
            n++;
        }
    }
    putend(w);
}

static void debugpost(Engine *e, Arena scratch, i64 id, i32 kind, Str arg, Slice<Str> paths)
{
    FsPut put = {};
    Str   why = {};
    put.id    = id;
    put.kind  = kind;
    put.run   = fsengine;
    put.ctx   = &e->fsenv;
    put.arg   = arg;
    put.paths = paths;
    if (arg.len > DEBUG_ARG) {
        fspost(e, scratch, id, {}, "it has too much code to tell of");
    } else if (!fsput(enginefs(e), &put, &why, scratch)) {
        fspost(e, scratch, id, {}, why);
    }
}

// Which plugins the file at path is a source of: at once by its path as
// their line info has it, else, for a source of its name, by where that
// is, which a worker finds out. A delivered plugin's sources are on the
// frontend's computer, as is a file with away, for which there is only
// its path to go by.
static void debugfind(Engine *e, Arena scratch, i64 id, Json *j)
{
    Str path = jsonstr(jsonget(j, "path"));
    Str cwd  = jsonstr(jsonget(j, "cwd"));
    b32 away = jsonflag(jsonget(j, "away"), 0);
    if (!path.len || path.len>FS_PATHMAX || cwd.len>FS_PATHMAX) {
        fspost(e, scratch, id, {}, "path is required");
        return;
    }
    i64 loads = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        loads += d->loads;
    }
    b32  win   = away ? path[0]!='/' || startswith(path, "//")
                      : (b32)HOST_WINDOWS;  // that computer's
    Str  norm  = normpath(&scratch, path, ".", win);
    Str  name  = basename(norm);
    Buf  b(&scratch, 1<<16);
    JsonOut w  = {&b};
    putobject(&w);
    putstrkey(&w, "path", path);
    putstrkey(&w, "cwd", cwd);
    putintkey(&w, "loads", loads);
    i32 maybe = 0;
    for (i32 pass = 0; pass < 2; pass++) {
        putkey(&w, pass ? Str("maybe") : Str("found"));
        putarray(&w);
        for (Plugin *p = pass && away ? 0 : e->plugins; p; p = p->next) {
            if (!p->module || !!p->conf.sha.len!=away || debugwhynot(p, scratch).len) {
                continue;
            }
            LineInfo *li   = &debugbuild(p)->src;
            b32      *used = debugused(&scratch, li);
            i32       at   = -1;
            for (i32 i = 0; i<(i32)li->files.len && at<0; i++) {
                Str f = li->files[i].path;
                at = used[i] && (win ? equalfold(f, norm) : f==norm) ? i : -1;
            }
            if (!!pass == (at>=0)) {
                continue;  // it goes in the other
            } else if (!pass) {
                Str text = debugfound(p, at, &scratch);
                putstr(&w, text);
                continue;
            }
            putobject(&w);
            debugputnear(&w, li, used, {});
            putkey(&w, "sources");
            putarray(&w);
            for (i32 i = 0; i<(i32)li->files.len && maybe<DEBUG_MAYBE; i++) {
                Str f = li->files[i].path;
                if (used[i] && (win ? equalfold(basename(f), name) : basename(f)==name)) {
                    maybe++;
                    Str text = debugfound(p, i, &scratch);
                    putobject(&w);
                    putstrkey(&w, "source", f);
                    debugputnear(&w, li, used, f);
                    putstrkey(&w, "text", text);
                    putend(&w);
                }
            }
            putend(&w);
            putend(&w);
        }
        putend(&w);
    }
    putend(&w);

    Slice<Str> paths = {};
    Str        mark  = maybe ? fsmarkpath(e, &scratch, path) : Str{};
    if (mark.len) {
        paths = push(&scratch, paths, mark);
    }
    debugpost(e, scratch, id, FSK_FIND, finish(&b), paths);
}


// State

// The name in a call's input: the tool's it judges or runs, or the
// skill's whose text it gives.
static Str debugtool(Str input, Arena *a)
{
    return jsonstr(jsonget(jsonparse(a, input).root, "name"));
}

static void debugputstop(Engine *e, JsonOut *w, Plugin *p, Arena *a)
{
    PlugHalt *h    = &p->halt;
    PlugSlot *s    = h->slot;
    Str       call = "the start function";
    Str       tool = {};
    Str       sid  = {};
    b32       own  = 0;
    switch (s->phase) {
    case PH_INITIALIZE: call = "_initialize";   break;
    case PH_INIT:       call = "prospero_init"; break;
    case PH_JOB:
        call = plugjobfn(s->jobkind);
        if (s->job && (s->jobkind==PJ_JUDGE || s->jobkind==PJ_TOOL || s->jobkind==PJ_SKILL)) {
            tool = debugtool(s->job->input, a);
            own  = s->job->own;
            sid  = own ? Str{} : s->job->who;
        }
        for (Session *k = e->sessions; k && s->job && !sid.len; k = k->next) {
            sid = k->web && k->web->job==s->job->serial ? k->sid : Str{};
        }
        break;
    case PH_RECORD: {
        call = "prospero_on_record";
        Json *r = jsonparse(a, s->input).root;
        sid = jsonstr(jsonget(jsonget(r, "record"), "sid"));
        break;
    }
    case PH_SERVICE:    call = "prospero_service"; break;
    }
    putobject(w);
    putintkey(w, "id", h->number);
    putstrkey(w, "kind", halts[h->kind]);
    if (s->ended) {
        putstrkey(w, "why", Str{s->why, s->whylen});
    }
    putstrkey(w, "call", call);
    if (tool.len) {
        putstrkey(w, "tool", tool);
    }
    if (sid.len) {
        putstrkey(w, "sid", sid);
    }
    if (own) {
        putintkey(w, "run", 1);
    }
    if (s->role == PR_WORKER) {
        putintkey(w, "worker", 1);
    }
    if (h->again) {
        putintkey(w, "again", 1);
    }
    Slice<PlugFrame> frames = plugframes(p, a);
    putintkey(w, "depth", h->depth + frames.len - h->nframes);
    putkey(w, "frames");
    putarray(w);
    for (iz i = 0; i < frames.len; i++) {
        PlugFrame *f = &frames[i];
        putobject(w);
        putstrkey(w, "func", webclean(a, utf8head(f->name, DBG_NAME)));
        if (f->file>=0 && f->line) {
            putstrkey(w, "source", p->src.files[f->file].path);
            putintkey(w, "line", f->line);
        }
        if (f->own) {
            putintkey(w, "own", 1);
        }
        if (f->call>=0 && p->vars.calls[f->call].up>=0) {
            putintkey(w, "inline", 1);
        }
        putend(w);
    }
    putend(w);
    putend(w);
}

static void debugputcall(JsonOut *w, Str name, b32 judge)
{
    putstrkey(w, "name", name);
    if (judge) {
        putintkey(w, "judge", 1);
    }
}

static void debugputplugin(Engine *e, JsonOut *w, Plugin *p, Arena *a)
{
    PlugDebug *d   = p->dbg;
    Plugin    *q   = debugbuild(p);
    Str        why = debugwhynot(p, *a);
    putobject(w);
    putstrkey(w, "name", p->name);
    if (p->conf.sha.len) {
        putstrkey(w, "from", p->conf.from);
    }
    putintkey(w, "on", d->on);
    putintkey(w, "debugged", d->on && p->conf.debug && p->state==PLUGIN_ON);
    putintkey(w, "loading", p->succ || (p->state==PLUGIN_ON && p->eager));
    if (p->problem.len) {
        putstrkey(w, "problem", p->problem);
        putintkey(w, "failed", p->state==PLUGIN_FAILED);
    }
    if (why.len) {
        putstrkey(w, "why", why);
    }
    putintkey(w, "next", d->stopnext);
    putkey(w, "breaks");
    putarray(w);
    plugpoints(q);
    for (iz i = 0; i < d->breaks.len; i++) {
        DbgBreak *b  = &d->breaks[i];
        DbgPoint *at = 0;
        for (i32 k = 0; k<q->npoints && q->conf.debug; k++) {
            at = q->points[k].id==b->id ? &q->points[k] : at;
        }
        putobject(w);
        putintkey(w, "id", b->id);
        // As this build spells it, as find and a stop's frames do
        putstrkey(w, "source", at && at->file>=0 ? q->src.files[at->file].path : b->source);
        if (b->file.len) {
            putstrkey(w, "file", b->file);
        }
        putintkey(w, "line", b->line);
        putstrkey(w, "text", b->text);
        putintkey(w, "off", b->off);
        if (at) {
            putintkey(w, "at", at->line);
        }
        putend(w);
    }
    putend(w);
    putkey(w, "watches");
    putarray(w);
    for (iz i = 0; i < d->watches.len; i++) {
        putobject(w);
        putintkey(w, "id", d->watches[i].id);
        putstrkey(w, "path", d->watches[i].path);
        putend(w);
    }
    putend(w);
    putintkey(w, "called", d->called);
    if (d->run.id) {
        putkey(w, "run");
        putobject(w);
        debugputcall(w, d->run.name, d->run.judge);
        putintkey(w, "id", d->run.id);
        putintkey(w, "over", d->run.over);
        putend(w);
    }
    if (q->halt.slot) {
        putkey(w, "stop");
        debugputstop(e, w, q, a);
    }
    putend(w);
}

static void debugreply(Engine *e, Arena scratch, i64 id, Str err)
{
    Str line = err.len ? Str{} : replyline(&scratch, {}, os_time(e->os), id, 1, {});
    if (id) {  // the host's own has none (hostdrop)
        fspost(e, scratch, id, line, err);
    }
}

static void debugstate(Engine *e, Arena scratch, i64 id)
{
    Buf   b(&scratch, 1<<16);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    i64   rev   = 0;
    i64   loads = 0;
    for (PlugDebug *d = e->debug->plugs; d; d = d->next) {
        rev   += d->serial;
        loads += d->loads;
    }
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putintkey(&w.json, "rev", rev);
    putintkey(&w.json, "loads", loads);
    putintkey(&w.json, "engine", e->debug->born);
    putkey(&w.json, "plugins");
    putarray(&w.json);
    for (Plugin *p = e->plugins; p; p = p->next) {
        debugputplugin(e, &w.json, p, &scratch);
    }
    putend(&w.json);
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}


// Variables

// Text of a module's for one line of a window.
static Str debugtext(Arena *a, Str s)
{
    Str r = clone(a, webclean(a, s));
    for (iz i = 0; i < r.len; i++) {
        r[i] = r[i]<0x20 ? (u8)' ' : r[i];
    }
    return r;
}

static void debugputrows(JsonOut *w, Str key, Slice<DwRow> rows, Arena scratch)
{
    putkey(w, key);
    putarray(w);
    for (iz i = 0; i < rows.len; i++) {
        Arena  a = scratch;
        DwRow *r = &rows[i];
        putobject(w);
        putintkey(w, "depth", r->depth);
        if (r->path.len) {
            putstrkey(w, "path", r->path);
        }
        if (r->more) {
            putintkey(w, "more", 1);
            putend(w);
            continue;
        }
        putstrkey(w, "name", debugtext(&a, r->name));
        if (r->type.len) {
            putstrkey(w, "type", debugtext(&a, r->type));
        }
        putstrkey(w, r->why.len ? Str("why") : Str("value"),
                  debugtext(&a, r->why.len ? r->why : r->value));
        if (r->kids) {
            putintkey(w, "kids", 1);
            putintkey(w, "open", r->open);
        }
        putend(w);
    }
    putend(w);
}

// The paths open of the variables (0), of the globals (DBG_GLOBALS), or of
// a watch.
static Slice<DwOpen> debugopen(Arena *a, Json *open, i64 watch)
{
    Slice<DwOpen> r = {};
    for (Json *x = open->child; x && r.len<DEBUG_OPEN; x = x->next) {
        i64 most = jsonint(jsonget(x, "most"), 0);
        Str path = jsonstr(jsonget(x, "path"));
        if (path.len && jsonint(jsonget(x, "watch"), 0)==watch) {
            r = push(a, r, {path, most<0 || most>DW_ROWS ? (iz)DW_ROWS : (iz)most});
        }
    }
    return r;
}

// The frame of a plugin's stop that a command names.
struct DebugAt {
    Str       why;   // there is none
    Plugin   *p;     // the build that stopped
    PlugFrame at;
    DwView    view;  // its variables, or
    b32       wasm;  // it is of a function without debug info, so its
    WasmView  own;   // values are by Wasm's own names
};

static DebugAt debugframe(Plugin *p, Arena *a, Json *j)
{
    DebugAt r = {};
    i64     n = jsonint(jsonget(j, "frame"), 0);
    r.p = debugbuild(p);
    if (!r.p->halt.slot || r.p->halt.number!=jsonint(jsonget(j, "stop"), 0)) {
        r.why = "it has gone on since";
        return r;
    }
    Slice<PlugFrame> all = plugframes(r.p, a);
    if (n<0 || n>=all.len) {
        r.why = "there is no such frame";
        return r;
    }
    r.at   = all[(iz)n];
    r.wasm = r.at.call < 0;
    if (r.wasm) {
        Arena tmp = carve(a, DEBUG_VARS/2);
        r.own = plugwasm(r.p, a, tmp, &r.at);
    } else {
        r.view = plugview(r.p, a, &r.at);
    }
    return r;
}

// Its variables (0), its source's globals (DBG_GLOBALS), or what a watch is
// there.
static Slice<DwRow> debugrows(DebugAt *f, Arena *perm, Arena scratch, i64 of, Str watch,
                              Slice<DwOpen> open)
{
    if (of == DBG_GLOBALS) {
        return f->wasm ? wasmlistglobals(&f->own, perm, scratch, open)
                       : dwlistglobals(&f->view, perm, scratch, open);
    } else if (f->wasm) {
        return watch.data ? wasmlistpath(&f->own, perm, scratch, watch, open)
                          : wasmlistvars(&f->own, perm, scratch, open);
    }
    return watch.data ? dwlistpath(&f->view, perm, scratch, watch, open)
                      : dwlistvars(&f->view, perm, scratch, open);
}

static void debugvars(Engine *e, Arena scratch, i64 id, Plugin *p, Json *j)
{
    PlugDebug *d = p->dbg;
    DebugAt    f = debugframe(p, &scratch, j);
    if (f.why.len) {
        debugreply(e, scratch, id, f.why);
        return;
    }
    Arena  mem = carve(&scratch, DEBUG_VARS);
    Buf    b(&scratch, 1<<16);
    EvOut  w    = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    Json  *open = jsonget(j, "open");
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    if (f.wasm) {
        putintkey(&w.json, "wasm", 1);
    }
    i64 *work = f.wasm ? &f.own.work : &f.p->vars.work;
    b32  wide = jsonflag(jsonget(j, "globals"), 0);
    i64  look = f.wasm ? (i64)WASM_LOOK : (i64)DW_LOOK;  // for the variables, as
    i64  left = 2*look;             // much for the globals, and for the watches
    for (iz i = wide ? -2 : -1; i < d->watches.len; i++) {   // together
        Arena         t    = mem;
        Arena         rows = carve(&t, DEBUG_VARS/4);
        i64           n    = i<-1 ? (i64)DBG_GLOBALS : i<0 ? 0 : d->watches[i].id;
        Str           path = i<0 ? Str{} : d->watches[i].path;
        Slice<DwOpen> o    = b.len<DEBUG_SHOWN ? debugopen(&t, open, n) : Slice<DwOpen>{};
        i64           had  = i<0 ? look : look/4<left ? look/4 : left;
        if (i >= 0) {
            putobject(&w.json);
            putintkey(&w.json, "id", n);
        }
        *work = had;
        debugputrows(&w.json, i<-1 ? Str("globals") : Str("rows"),
                     debugrows(&f, &rows, t, n, path, o), t);
        left -= i<0 ? 0 : had - *work;
        if (i == -1) {
            putkey(&w.json, "watches");
            putarray(&w.json);
        } else if (i >= 0) {
            putend(&w.json);
        }
    }
    putend(&w.json);
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}

// All of what a path is to, but a very long one's.
static void debugvalue(Engine *e, Arena scratch, i64 id, Plugin *p, Json *j)
{
    Str     path = jsonstr(jsonget(j, "path"));
    DebugAt f    = debugframe(p, &scratch, j);
    if (f.why.len) {
        debugreply(e, scratch, id, f.why);
        return;
    }
    Arena t   = carve(&scratch, DEBUG_VARS);
    Str   why = {};
    Buf   val(&scratch, DEBUG_VALUE);
    if (f.wasm) {
        WasmObj o = wasmfind(&f.own, &t, path);
        why        = o.why.len ? o.why : wasmunset(&o) ? Str("it isn't set yet") : Str{};
        f.own.most = DEBUG_VALUE;
        wasmvalue(&f.own, t, &val, &o);
    } else {
        DwObj o = dwfind(&f.view, &t, path);
        why         = dwunread(&f.view, &o);
        f.view.most = DEBUG_VALUE;
        dwvalue(&f.view, t, &val, &o);
        why = f.p->vars.work<0 ? dwspent : why;
    }
    if (why.len) {
        debugreply(e, scratch, id, why);
        return;
    }
    Str   is = webclean(&scratch, finish(&val));
    Buf   b(&scratch, 256 + 2*is.len);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putstrkey(&w.json, "value", is);
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}

// Add a watch, change it or remove it: returns why not, else null.
static Str debugwatch(Engine *e, Arena scratch, PlugDebug *d, Json *j)
{
    i64             id   = jsonint(jsonget(j, "watch"), 0);
    Str             path = trim(jsonstr(jsonget(j, "path")));
    b32             gone = jsonflag(jsonget(j, "remove"), 0);
    Slice<DbgWatch> all  = {};
    b32             hit  = 0;
    if (!gone && (!path.len || path.len>DBG_PATH)) {
        return path.len ? Str("it is too long") : Str("path is required");
    } else if (!id && d->watches.len==DBG_WATCH) {
        return "it has as many watches as a plugin may have (32)";
    } else if (!id) {
        debugaddwatch(e, scratch, d, path);
        return {};
    }
    for (iz i = 0; i < d->watches.len; i++) {
        DbgWatch w  = d->watches[i];
        b32      is = w.id == id;
        hit   |= is;
        w.path = is ? path : w.path;
        all    = is && gone ? all : push(&scratch, all, w);
    }
    if (!hit) {
        return "there is no such watch";
    }
    dbgwatch(e->os, d, all, scratch);
    return {};
}


// The user's own calls
//
// Of one of a plugin's tools, or its judging of a call, with arguments
// that the user gave: one at a time, of a plugin being debugged. It waits
// for a build that loads, which the user may have just made, and fails if
// that one doesn't. It acts for the session shown as far as a judgment
// may (engine.cpp, "Acting for the agent"), and no session waits for it.

static Str debugshown(Arena *a, Arena scratch, Str reply)
{
    Str clean = webclean(&scratch, utf8head(reply, DBG_SHOWN));
    return clone(a, utf8head(clean, DBG_SHOWN));
}

// A run is over: how it went, kept until the next.
static void debugran(Engine *e, Arena scratch, Plugin *p, i64 id, PlugResult *r)
{
    DbgRun *x     = &p->dbg->run;
    Str     reply = r->body.len ? r->body : r->reply;
    if (x->id!=-id || x->over) {
        return;
    }
    x->over    = 1;
    x->waits   = 0;
    x->verdict = r->verdict;
    x->code    = r->code;
    x->why     = r->why.data ? clone(&x->mem, utf8head(r->why, DBG_RUNWHY)) : Str{};
    x->reply   = debugshown(&x->mem, scratch, reply);
    x->replied = reply.len;
    x->display = debugshown(&x->mem, scratch, r->display);
    x->fuel    = r->fuel;
    x->busy    = r->busy;
    p->dbg->serial++;
}

// Hand the run that waits to its plugin, once no build of it is loading.
static void debugrunnext(Engine *e, Arena scratch, PlugDebug *d)
{
    DbgRun *x = &d->run;
    Plugin *p = x->waits ? plugnamed(e, d->name) : 0;
    if (!x->waits || (p && d->on && (p->succ || p->state==PLUGIN_FETCHING))) {
        return;
    }
    Str why = {};
    if (!p || !d->on) {
        why = "debugging ended before it began";
    } else if (p->problem.len) {
        why = p->problem;  // of a new build that doesn't load, too
    } else if (!plugdebugged(p) || p->state!=PLUGIN_ON) {
        why = "the build that runs isn't one for debugging";
    } else if (x->judge ? !p->hasjudge : !p->hastool) {
        why = x->judge ? Str("it judges no calls") : Str("it runs no tools");
    }
    if (!why.len) {
        Session *s     = findsession(e, x->sid);
        Json    *input = jsonparse(&scratch, x->args).root;
        Buf      b(&scratch, 32);
        print(&b, "debug-");
        print(&b, x->id);
        Str      in = pluginputof(e, s, &scratch, finish(&b), x->name, x->args, input,
                                  x->judge ? 0 : p);
        why = plugsubmit(p, x->judge ? PJ_JUDGE : PJ_TOOL, in, 0, x->sid, -x->id, {}, 1);
        if (!why.len) {
            pluglogf(p, PLOG_HOST, "a call is run from the debugger: ",
                     x->judge ? Str("it judges ") : Str("its tool "), x->name);
            x->waits = 0;
            d->serial++;
            return;
        }
        why = concat(&scratch, "it ", why);
    }
    PlugResult r = plugfailure(why);
    if (p) {
        debugran(e, scratch, p, -x->id, &r);
    } else {
        x->over  = 1;
        x->waits = 0;
        x->why   = clone(&x->mem, why);
        d->serial++;
    }
}

// Run a call of a plugin. Returns why it can't, null once it is to run.
static Str debugrun(Engine *e, Arena *a, Str plugin, Json *j)
{
    plugsync(e, *a);  // a build made just now is to run
    Plugin    *p    = plugnamed(e, plugin);
    PlugDebug *d    = p ? p->dbg : 0;
    Str        name = jsonstr(jsonget(j, "name"));
    Str        args = jsonstr(jsonget(j, "args"));
    Str        sid  = jsonstr(jsonget(j, "sid"));
    if (!d) {
        return "there is no such plugin";
    } else if (!d->on) {
        return "it isn't being debugged";
    } else if (d->run.id && !d->run.over) {
        return "the last call that was run hasn't ended";
    } else if (!name.len || name.len>DBG_NAME) {
        return "name is required";
    } else if (args.len > DBG_INPUT) {
        return "the arguments are too long: 128 KiB is the most";
    }
    JsonDoc doc = jsonparse(a, args);
    if (!doc.ok) {
        return concat(a, "the arguments aren't JSON: ", doc.err);
    } else if (doc.root->type != JSON_OBJECT) {
        return "the arguments aren't a JSON object";
    }
    i64      first = 0;
    Session *s     = validsid(sid) ? findsession(e, sid) : 0;
    if (!s && validsid(sid)) {
        s = revive(e, *a, sid, {}, {}, &first);  // parked: as a message does
    }

    DbgRun  *x = &d->run;
    Region  *r = x->region;
    i64      n = x->id;
    if (!r && !(r = os_reserve(e->os, DBG_INPUT + 2*DBG_SHOWN + (32<<10)))) {
        os_oom();
    }
    *x = {};
    x->region = r;
    x->mem    = newarena(r);
    x->id     = n + 1;
    x->judge  = jsonflag(jsonget(j, "judge"), 0);
    x->waits  = 1;
    x->name   = clone(&x->mem, name);
    x->args   = clone(&x->mem, args);
    x->sid    = s ? clone(&x->mem, sid) : Str{};
    d->serial++;
    debugrunnext(e, *a, d);
    return {};
}

static void debugputran(Engine *e, Arena scratch, i64 id, PlugDebug *d, Json *j)
{
    static Str verdicts[] = {"pass", "allow", "deny", "ask"};
    static_assert(PLUG_PASS==0 && PLUG_ALLOW==1 && PLUG_DENY==2 && PLUG_ASK==3);
    DbgRun *x = &d->run;
    if (!x->over || x->id!=jsonint(jsonget(j, "run"), 0)) {
        debugreply(e, scratch, id, "there is no such run, or it hasn't ended");
        return;
    }
    Buf   b(&scratch, 1024 + 2*(x->reply.len + x->display.len));
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putintkey(&w.json, "run", x->id);
    debugputcall(&w.json, x->name, x->judge);
    if (x->why.len) {
        putstrkey(&w.json, "why", x->why);
    } else if (x->judge) {
        putstrkey(&w.json, "verdict", verdicts[x->verdict & 3]);
    } else {
        putintkey(&w.json, "code", x->code);
    }
    putstrkey(&w.json, "reply", x->reply);
    putintkey(&w.json, "replied", x->replied);
    if (x->display.len) {
        putstrkey(&w.json, "display", x->display);
    }
    putintkey(&w.json, "fuel", x->fuel);
    putintkey(&w.json, "us", x->busy);
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}

// A call that can be run.
struct DebugCall {
    Str name;
    b32 judge;
};

static Slice<DebugCall> debugaddcall(Arena *a, Slice<DebugCall> all, Str name, b32 judge)
{
    b32 seen = !name.len || name.len>DBG_NAME || all.len==DEBUG_CALLS;
    for (iz i = 0; i<all.len && !seen; i++) {
        seen = all[i].name==name && all[i].judge==judge;
    }
    return seen ? all : push(a, all, {name, judge});
}

static iz debugcallat(Slice<DebugCall> all, Str name, b32 judge)
{
    for (iz i = 0; i < all.len; i++) {
        if (all[i].name==name && all[i].judge==judge) {
            return i;
        }
    }
    return -1;
}

static Str debugtoolname(Json *tool)  // of one as a provider takes it
{
    return jsonstr(jsonget(jsonget(tool, "function"), "name"));
}

// The parameters of a call's tool, as its JSON Schema: from the plugin's
// manifest for its own, else from tools.
static Json *debugparams(Engine *e, Arena *a, Plugin *p, DebugCall c, Json *tools)
{
    CfgPlug *own = c.judge ? 0 : cfgplug(e->cfg, p->name);
    for (iz i = 0; own && i<own->tools.len; i++) {
        if (own->tools[i].name == c.name) {
            return jsonparse(a, own->tools[i].params).root;
        }
    }
    Json *t = c.judge ? tools->child : 0;
    for (; t && !(debugtoolname(t)==c.name); t = t->next) {}
    return jsonget(jsonget(t, "function"), "parameters");
}

// What can be run of a plugin: its tools, and its judging of each call
// that its manifest names, or else of those that the session sid may
// make. And of one of them, that named, else the latest made, else the
// first: its latest arguments, else some made of its parameters.
static void debugcalls(Engine *e, Arena scratch, i64 id, Plugin *p, Json *j)
{
    Plugin           *q     = debugbuild(p);
    DbgCall          *seen  = p->dbg->calls;
    Str               sid   = jsonstr(jsonget(j, "sid"));
    Session          *s     = validsid(sid) ? findsession(e, sid) : 0;
    ToolEnv           te    = {};
    Json             *tools = jsonparse(&scratch, s ? s->tools : tooljson(&scratch, &te)).root;
    Slice<DebugCall>  all   = {};
    for (iz i = 0; i<q->toolnames.len && q->hastool; i++) {
        all = debugaddcall(&scratch, all, q->toolnames[i], 0);
    }
    for (iz i = 0; i<q->tools.len && q->hasjudge; i++) {
        all = debugaddcall(&scratch, all, q->tools[i], 1);
    }
    for (DbgCall *c = seen; c && q->hasjudge && q->alltools; c = c->next) {
        all = c->judge ? debugaddcall(&scratch, all, c->name, 1) : all;
    }
    for (Json *t = tools->child; t && q->hasjudge && q->alltools; t = t->next) {
        all = debugaddcall(&scratch, all, debugtoolname(t), 1);
    }

    iz at = debugcallat(all, jsonstr(jsonget(j, "name")), jsonflag(jsonget(j, "judge"), 0));
    for (DbgCall *c = seen; c && at<0; c = c->next) {
        at = debugcallat(all, c->name, c->judge);
    }
    DebugCall pick = {};
    DbgInput  made = {};
    Str       last = {};
    if (all.len) {
        pick = all[at<0 ? 0 : at];
        made = dbginput(&scratch, debugparams(e, &scratch, p, pick, tools));
        for (DbgCall *c = seen; c && !last.len; c = c->next) {
            if (c->name==pick.name && c->judge==pick.judge) {
                last = dbgspread(&scratch, jsonparse(&scratch, c->args).root);
            }
        }
    }

    Buf   b(&scratch, 1<<12);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putkey(&w.json, "calls");
    putarray(&w.json);
    for (iz i = 0; i < all.len; i++) {
        putobject(&w.json);
        debugputcall(&w.json, all[i].name, all[i].judge);
        putend(&w.json);
    }
    putend(&w.json);
    if (all.len) {
        putkey(&w.json, "pick");
        putobject(&w.json);
        debugputcall(&w.json, pick.name, pick.judge);
        putstrkey(&w.json, "args", last.len ? last : made.args);
        putintkey(&w.json, "last", last.len!=0);
        putstrkey(&w.json, "more", utf8head(made.more, DEBUG_MORE));
        putend(&w.json);
    }
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}


// The command

static void debugsources(Engine *e, Arena scratch, i64 id, Plugin *p)
{
    Str why = debugwhynot(p, scratch);
    if (why.len) {
        debugreply(e, scratch, id, why);
        return;
    }
    LineInfo *li   = &p->src;
    b32      *used = debugused(&scratch, li);
    Buf       b(&scratch, 1<<14);
    EvOut     w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putkey(&w.json, "sources");
    putarray(&w.json);
    for (iz i = 0; i<li->files.len && b.len<DEBUG_LIST; i++) {
        if (used[i]) {
            putstr(&w.json, li->files[i].path);
        }
    }
    putend(&w.json);
    Str line = evend(&w);
    fspost(e, scratch, id, line, {});
}

// Set a breakpoint, change it or remove it: returns why not, else null.
static Str debugbreak(Engine *e, Arena scratch, PlugDebug *d, Json *j)
{
    i64             id   = jsonint(jsonget(j, "break"), 0);
    i64             line = jsonint(jsonget(j, "line"), 0);
    Str             text = dbgtext(jsonstr(jsonget(j, "text")));
    Slice<DbgBreak> all  = {};
    b32             hit  = 0;
    if (line<0 || line>0x7fffffff) {
        return "there is no such line";
    }
    for (iz i = 0; i < d->breaks.len; i++) {
        DbgBreak b = d->breaks[i];
        if (b.id == id) {
            hit = 1;
            if (jsonflag(jsonget(j, "remove"), 0)) {
                continue;
            }
            b.text = line ? text : b.text;
            b.line = line ? (i32)line : b.line;
            b.off  = jsonflag(jsonget(j, "off"), b.off);
        }
        all = push(&scratch, all, b);
    }
    if (id && !hit) {
        return "there is no such breakpoint";
    } else if (!id) {
        Str      file = jsonstr(jsonget(j, "file"));
        DbgBreak b    = {};
        b.id     = ++d->ids;
        b.source = jsonstr(jsonget(j, "source"));
        b.file   = file.len ? file : Str{};
        b.text   = text;
        b.line   = (i32)line;
        b.off    = jsonflag(jsonget(j, "off"), 0);
        if (!b.source.len || !line || b.source.len>LINE_PATHMAX || file.len>LINE_PATHMAX) {
            return "source and line are required";
        } else if (all.len == DBG_BREAKS) {
            return "it has as many breakpoints as a plugin may have (128)";
        }
        for (iz i = 0; i < all.len; i++) {
            if (linesame(all[i].source, b.source) && all[i].line==b.line) {
                return {};  // another window was first
            }
        }
        all = push(&scratch, all, b);
    }
    dbgkeep(e->os, d, all, scratch);
    return {};
}

// What the user wants of a call: returns why not, else null.
static Str debuggo(Arena scratch, Plugin *p, Json *j)
{
    static Str hows[] = {"continue", "over", "into", "out", "line", "end"};
    static i32 gos[]  = {GO_ON, GO_OVER, GO_INTO, GO_OUT, GO_LINE, GO_END};
    PlugDebug *d    = p->dbg;
    Str        how  = jsonstr(jsonget(j, "how"));
    i64        stop = jsonint(jsonget(j, "stop"), 0);
    Plugin    *q    = debugbuild(p);
    b32        held = q->halt.slot != 0;
    if (!d->on) {
        return "it isn't being debugged";
    } else if (how=="pause" && !held && !q->conf.debug) {
        return "the build that runs isn't one for debugging";
    } else if (how == "pause") {
        if (!held) {
            plugstop(q);
        }
        return {};
    } else if (how=="continue" && !held) {
        for (Plugin *b = p; b && d->stopnext; b = b->succ) {
            for (i32 i = 0; i < PLUG_SLOTS; i++) {
                plugstepend(&b->slots[i]);  // one begun, not yet at a line
            }
        }
        d->serial   += d->stopnext;
        d->stopnext  = 0;  // no longer to stop its next call
        return {};
    } else if (!held || q->halt.number!=stop) {
        return "it has gone on since";
    } else if (q->halt.kind==HALT_TRAP && how!="continue" && how!="end") {
        return "it has failed, so it can't step";
    }
    i32 file = -1;
    i32 line = 0;
    if (how == "line") {
        i64 want = jsonint(jsonget(j, "line"), 0);
        file = linesource(&q->src, jsonstr(jsonget(j, "source")));
        line = file<0 || want<1 || want>0x7fffffff ? 0 :
               dbgsettle(q->scopes, q->places, file, (i32)want, jsonstr(jsonget(j, "text")));
        if (!line) {
            return "there is no code there";
        }
    }
    for (i32 i = 0; i < countof(hows); i++) {
        if (how == hows[i]) {
            pluggo(q, scratch, gos[i], file, line);
            return {};
        }
    }
    return "how is unknown";
}

static void cmddebug(Engine *e, Arena scratch, i64 id, Json *j)
{
    Str     op   = jsonstr(jsonget(j, "op"));
    Str     name = jsonstr(jsonget(j, "plugin"));
    Plugin *p    = plugnamed(e, name);
    if (op == "state") {
        debugstate(e, scratch, id);
    } else if (op == "find") {
        debugfind(e, scratch, id, j);
    } else if (op=="off" && jsonflag(jsonget(j, "all"), 0)) {
        debugoffall(e, scratch);
        debugreply(e, scratch, id, {});
    } else if (!p) {
        debugreply(e, scratch, id, "there is no such plugin");
    } else if (op == "on") {
        debugreply(e, scratch, id, debugon(e, p, scratch));
    } else if (op == "off") {
        debugoff(e, p->dbg, scratch);
        debugreply(e, scratch, id, {});
    } else if (op == "break") {
        debugreply(e, scratch, id, debugbreak(e, scratch, p->dbg, j));
    } else if (op == "watch") {
        debugreply(e, scratch, id, debugwatch(e, scratch, p->dbg, j));
    } else if (op == "vars") {
        debugvars(e, scratch, id, p, j);
    } else if (op == "value") {
        debugvalue(e, scratch, id, p, j);
    } else if (op == "go") {
        debugreply(e, scratch, id, debuggo(scratch, p, j));
    } else if (op == "sources") {
        debugsources(e, scratch, id, p);
    } else if (op == "calls") {
        debugcalls(e, scratch, id, p, j);
    } else if (op == "run") {
        Str err = debugrun(e, &scratch, name, j);
        debugreply(e, scratch, id, err);
    } else if (op == "ran") {
        debugputran(e, scratch, id, p->dbg, j);
    } else if (op == "source") {
        Str     source = jsonstr(jsonget(j, "source"));
        Str     cwd    = jsonstr(jsonget(j, "cwd"));
        Buf     b(&scratch, 256 + 6*(source.len + cwd.len));
        JsonOut w = {&b};
        if (source.len>LINE_PATHMAX || cwd.len>FS_PATHMAX) {
            debugreply(e, scratch, id, "the path is too long");
            return;
        } else if (p->conf.sha.len) {
            debugreply(e, scratch, id, "its sources are on the computer that delivered it");
            return;
        }
        LineInfo *li   = pluglines(debugbuild(p), scratch);
        i32       file = linesource(li, source);
        putobject(&w);
        putstrkey(&w, "source", source);
        putkey(&w, "tabs");
        putarray(&w);
        Json *tab = jsonget(j, "tabs")->child;
        for (i32 i = 0; tab && i<DEBUG_TABS; i++, tab = tab->next) {
            if (jsonstr(tab).len <= FS_PATHMAX) {
                putstr(&w, jsonstr(tab));
            }
        }
        putend(&w);
        if (file>=0 && li->files[file].own) {  // else it is only at its path
            b32 *used = debugused(&scratch, li);
            putstrkey(&w, "cwd", cwd);
            debugputnear(&w, li, used, {});
            debugputnear(&w, li, used, source);
        }
        putend(&w);
        debugpost(e, scratch, id, FSK_SOURCE, finish(&b), {});
    } else {
        debugreply(e, scratch, id, "op is unknown");
    }
}
