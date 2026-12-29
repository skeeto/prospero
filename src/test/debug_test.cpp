// Debugger tests: the lines where a plugin may stop, breakpoints and
// steps, a breakpoint's line after an edit, and calls of each kind
// stopped, stepped through and ended, with limits, traps, waits and new
// builds (plugdebug.cpp, and plugin.cpp's Debugging). The plugin is
// tests/plugins/stops.c, whose lines are known here by their comments.

#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 db_stops[] = {
    #embed "../../tests/plugins/stops.wasm"
};
static u8 db_stops64[] = {
    #embed "../../tests/plugins/stops64.wasm"
};
static u8 db_serves[] = {
    #embed "../../tests/plugins/serves.wasm"
};
static u8 db_servesource[] = {
    #embed "../../tests/plugins/serves.c"
};
static u8 db_source[] = {
    #embed "../../tests/plugins/stops.c"
};
static u8 db_throws[] = {
    #embed "../../tests/plugins/throws.wasm"
};
static u8 db_uncaught[] = {
    #embed "../../tests/plugins/uncaught.wasm"
};
static u8 db_shapes[] = {
    #embed "../../tests/plugins/shapes.wasm"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

static Str const DB_SOURCE = "/prospero/tests/plugins/stops.c";

// The name in a line's comment, //@NAME, or null.
static Str dbmark(Str line)
{
    iz at = find(line, "//@");
    return at>0 ? trim(cuthead(line, at+3)) : Str{};
}

static Str dbline(i32 line)
{
    Cut c = {{}, {db_source, countof(db_source)}, 1};
    for (i32 i = 0; i < line; i++) {
        c = cut(c.tail, '\n');
    }
    return c.head;
}

// The line with a name, or 0.
static i32 dbnumber(Str name, Str source = {db_source, countof(db_source)})
{
    i32 n = 1;
    for (Str rest = source; rest.len; n++) {
        Cut c = cut(rest, '\n');
        if (dbmark(c.head) == name) {
            return n;
        }
        rest = c.tail;
    }
    return 0;
}

// A plugin being debugged, and the results of its jobs.
struct DbRig {
    Arena     *a;
    Arena      x;
    Os        *os;
    Plugin    *p;
    PlugDebug  d;
    PlugFs     fs;
    PlugNet    net;
    b32        far;   // no answer comes from the network
    Str        lock;  // its service's, null for none called
    PtSeen     seen;
    Str        source;  // of the plugin, where its tests name lines, and
    Str        file;    // its path (dwarfvars_test.cpp)
};

static Str const DB_TURNEND = "{\"ev\":\"turn.end\"}";

static PlugConf dbconf(DbRig *r, Str mode)
{
    PlugConf c = {};
    c.debug       = r->d.on;
    c.path        = "/p/x.wasm";
    c.config      = concat(r->a, concat(r->a, "{\"mode\":\"", mode), "\"}");
    c.datadir     = ptpath(r->a, "/p/x");
    c.logpath     = "/p/x.log";
    c.lockpath    = r->lock;
    c.fuel        = 10000000;
    c.timeout     = 10*PLUG_TICKS;
    c.tooltimeout = 60*PLUG_TICKS;
    c.memory      = (i64)256 << 20;
    c.enabled     = 1;
    return c;
}

static DbRig *dbrig(Arena *a, Str wasm, iz files = 1<<20)
{
    DbRig *r = alloc<DbRig>(a);
    r->a        = a;
    r->x        = carve(a, 4<<20);
    r->os       = newos(a, files);
    r->d.name   = "x";
    r->d.on     = 1;
    r->fs.os    = r->os;
    r->fs.perm  = a;
    r->net.mbox = newmailbox(a, 1<<20, 0, 0);
    r->seen.a   = a;
    r->p        = plugnew(r->os, "x");
    r->p->dbg   = &r->d;
    r->p->fs    = &r->fs;
    r->p->net   = &r->net;
    os_write(r->os, r->x, "/p/x.wasm", wasm);
    return r;
}

static void dbload(DbRig *r, Str mode = {})
{
    PlugConf c = dbconf(r, mode);
    plugconfigure(r->p, r->x, &c);
    plugload(r->p, r->x);
}

// Set a breakpoint on the line with a name.
static void dbbreak(DbRig *r, Str name, b32 off = 0)
{
    Slice<DbgBreak> all = {};
    for (iz i = 0; i < r->d.breaks.len; i++) {
        all = push(r->a, all, r->d.breaks[i]);
    }
    DbgBreak b = {};
    b.id     = ++r->d.ids;
    b.source = DB_SOURCE;
    b.line   = dbnumber(name);
    b.text   = trim(dbline(b.line));
    b.off    = off;
    dbgkeep(r->os, &r->d, push(r->a, all, b), r->x);
}

static void dbunbreak(DbRig *r)  // take its breakpoints away
{
    dbgkeep(r->os, &r->d, {}, r->x);
}

// A new build of it, or one with another mode, to take its place.
static void dbbuild(DbRig *r, Str mode = {})
{
    PlugConf c = dbconf(r, mode);
    plugtry(r->p, r->x, &c);
}

static void dboff(DbRig *r)  // it is debugged no more
{
    r->d.on = 0;
    plugundebug(r->p, os_ticks(r->os));
}

static void dbjudge(DbRig *r, i64 serial = 1, Str input = "{}")
{
    plugsubmit(r->p, PJ_JUDGE, ptjudge(r->a, "shell", input, "/w"),
               os_ticks(r->os) + r->p->conf.timeout, "s1", serial);
}

static void dbtool(DbRig *r, Str name, i64 serial = 1)
{
    plugsubmit(r->p, PJ_TOOL, pttoolin(r->a, name, "{}"),
               os_ticks(r->os) + r->p->conf.tooltimeout, "s1", serial);
}

// A row's line, by its name, or by its file and number if that isn't the
// source here.
static Str dbrow(Arena *a, LineInfo *li, LineRow *r)
{
    Str path = li->files[r->file].path;
    return path==DB_SOURCE ? dbmark(dbline(r->line)) :
           concat(a, concat(a, basename(path), ":"), istr(a, r->line));
}

// The line where its call stopped: that of the first frame of its own
// code.
static Str dbwhere(DbRig *r)
{
    PlugHalt *h = plugheld(r->p);
    Plugin   *p = h ? h->slot->p : 0;
    for (iz i = 0; h && i < h->nframes; i++) {
        i64 at = h->frames[i].frame.offset;
        if (at>=0 && dbgmine(&p->src, &p->vars, p->places, at)) {
            LineRow *row = dbgwhere(&p->src, (iz)at);
            return row ? dbrow(r->a, &p->src, row) : Str("?");
        }
    }
    return h ? Str("(none)") : Str{};
}

static Str dbstop(DbRig *r)  // "KIND LINE", or null if it runs
{
    PlugHalt *h = plugheld(r->p);
    return h ? concat(r->a, concat(r->a, halts[h->kind], " "), dbwhere(r)) : Str{};
}

// The frames of the stop, each its function and its line, by its name,
// one of others' code in parentheses.
static Str dbstack(DbRig *r)
{
    PlugHalt *h = plugheld(r->p);
    Plugin   *p = h ? h->slot->p : 0;
    Buf       b(r->a, 256);
    for (iz i = 0; h && i < h->nframes; i++) {
        swashm_Frame *f = &h->frames[i].frame;
        LineRow      *w = f->offset<0 ? 0 : dbgwhere(&p->src, (iz)f->offset);
        b32           o = f->offset>=0 && dbgmine(&p->src, &p->vars, p->places, f->offset);
        print(&b, i ? Str(" < ") : Str(""));
        print(&b, o ? Str("") : Str("("));
        print(&b, plugstr(f->name));
        print(&b, o ? Str(":") : Str(")"));
        print(&b, o && w ? dbrow(r->a, &p->src, w) : Str(""));
    }
    return finish(&b);
}

// Run as the engine does (plugtick), until its call stops or nothing is
// due: the stop.
static Str dbrun(DbRig *r)
{
    for (i32 n = 0; n < 100000; n++) {
        Mail m = r->far ? Mail{} : mailtake(r->net.mbox);
        for (Record q = mailnext(&m); q.ok; q = mailnext(&m)) {
            plughttprecord(r->p, r->x, q.type, q.id, q.data);
        }
        i64 now = os_ticks(r->os);
        i64 due = plugdue(r->p);
        i64 suc = plugsuccdue(r->p);
        if ((due<0 || due>now) && (suc<0 || suc>now)) {
            break;
        }
        if (due >= 0) {
            plugstep(r->p, r->x, now, ptdone, &r->seen);
        }
        if (plugsuccdue(r->p) >= 0) {
            r->p = plugsucceed(r->p, r->x, now, ptdone, &r->seen);
        }
    }
    return dbstop(r);
}

static void dbgo(DbRig *r, i32 how)
{
    pluggo(plugheld(r->p)->slot->p, r->x, how);
}

// Go on one way until it stops no more: the lines it stops at, from where
// it is, by their names.
static Str dbwalk(DbRig *r, i32 how, i32 max = 200)
{
    Buf b(r->a, 1024);
    for (i32 i = 0; i<max && plugheld(r->p); i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, dbwhere(r));
        dbgo(r, how);
        dbrun(r);
    }
    return finish(&b);
}

// The engine's command to go on, or to pause: null, or why it can't.
static Str dbcommand(DbRig *r, Str how)
{
    PlugHalt *h = plugheld(r->p);
    Buf       b(r->a, 64);
    JsonOut   w = {&b};
    putobject(&w);
    putstrkey(&w, "how", how);
    putintkey(&w, "stop", h ? h->number : 0);
    putend(&w);
    return clone(r->a, debuggo(r->x, r->p, jsonparse(r->a, finish(&b)).root));
}

// Go on by each letter in turn, (c)ontinue, (o)ver, (i)nto or o(u)t: the
// lines it stops at, from where it is, or "end". A - before them takes
// its breakpoints away.
static Str dbways(DbRig *r, Str how)
{
    if (how.len && how[0]=='-') {
        dbunbreak(r);
        how = cuthead(how, 1);
    }
    Buf b(r->a, 256);
    print(&b, plugheld(r->p) ? dbwhere(r) : Str("end"));
    for (iz i = 0; i<how.len && plugheld(r->p); i++) {
        dbgo(r, how[i]=='c' ? GO_ON : how[i]=='o' ? GO_OVER : how[i]=='i' ? GO_INTO : GO_OUT);
        dbrun(r);
        putbyte(&b, ' ');
        print(&b, plugheld(r->p) ? dbwhere(r) : Str("end"));
    }
    return finish(&b);
}

// The result of its last job: its reply, else why it failed.
static Str dbresult(DbRig *r)
{
    return !r->seen.n ? Str("(none)") : r->seen.why.len ? r->seen.why : r->seen.reply;
}

// Whether windows were told of something since the last time.
static Str dbtold(DbRig *r, i64 *last)
{
    b32 is = r->d.serial != *last;
    *last  = r->d.serial;
    return is ? Str("told") : Str("not told");
}

// The module with a start function: its export named starts.
static Str dbstarts(Arena *a, Str wasm)
{
    iz  exports = 0;
    iz  after   = 0;  // the first section that comes after it
    for (DwCur c = {wasm, 8}; c.at < wasm.len;) {
        iz  at = c.at;
        u64 id = dwint(&c, 1);
        iz  n  = (iz)dwuleb(&c);
        exports = id==7 ? c.at : exports;
        after   = id>8 && id<=12 && !after ? at : after;
        c.at += n;
    }
    DwCur c = {wasm, exports};
    i32   f = -1;
    for (u64 n = dwuleb(&c); n; n--) {
        Str name = dwbytes(&c, dwuleb(&c));
        dwint(&c, 1);
        u64 idx = dwuleb(&c);
        f = name=="starts" ? (i32)idx : f;
    }
    u8 sect[] = {8, 1, (u8)f};
    return f<0 || f>127 ? Str{} :
           concat(a, concat(a, takehead(wasm, after), Str{sect, 3}), cuthead(wasm, after));
}

// A statement begins on each line marked in the source, and on no other;
// and where a breakpoint on another line goes, or on one that only jumps.
static void testdebugplaces(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    Plugin *p = r->p;
    expect(t, "debug.load", p->problem, "");
    i32 file = linesource(&p->src, DB_SOURCE);
    Buf got(a, 1024);
    Buf want(a, 1024);
    i32 n = 1;
    for (Str rest = {db_source, countof(db_source)}; rest.len; n++) {
        Cut c = cut(rest, '\n');
        b32 any = 0;
        for (iz i = 0; i < p->places.len; i++) {
            any |= p->places[i].file==file && p->places[i].line==n &&
                   p->places[i].flags&PLACE_BREAK;
        }
        if (any) {
            print(&got, (i64)n);
            putbyte(&got, ' ');
        }
        if (dbmark(c.head).len && !startswith(c.head, "//")) {
            print(&want, (i64)n);
            putbyte(&want, ' ');
        }
        rest = c.tail;
    }
    expect(t, "debug.places", finish(&got), finish(&want));

    static struct { Str line; i32 past; Str want; } goes[] = {
        {"least",     0,  "least"},
        {"elseif",    0,  "elseif"},
        {"else",      0,  "even"},      // which only ends the arm before it
        {"break",     0,  "break"},
        {"least",    -2,  "least"},     // its function's first line, above it
        {"one",       1,  "recurse"},   // a } that ends an arm
        {"sum",       2,  "again"},     // an attribute's line
        {"triangle",  1,  "(none)"},    // between two functions
        {"turn",      0,  "more"},      // which only goes back
        {"round",    -1,  "round"},     // its function's, with a comment
        {"round",    -2,  "(none)"},    // above it
        {"done",      3,  "skill"},     // the next function's first line
        {"skills",    3,  "(none)"},    // past the last
    };
    for (iz i = 0; i < countof(goes); i++) {
        i32 line = dbnumber(goes[i].line) + goes[i].past;
        i32 to   = dbgsettle(p->scopes, p->places, file, line, trim(dbline(line)));
        expect(t, concat(a, concat(a, "debug.settle.", goes[i].line), istr(a, goes[i].past)),
               to ? dbmark(dbline(to)) : Str("(none)"), goes[i].want);
    }
    plugfree(p);
}

// An optimized build's: a call inlined has lines of its own, one of which
// clang marked no statement on, and a line's second statement, in another
// column, is for steps alone (*).
static void testdebuginlined(Test *t, Arena *a)
{
    DbRig *r = dbrig(a, {li_lineso, countof(li_lineso)});
    dbload(r);
    Plugin *p = r->p;
    Buf     b(a, 256);
    for (iz i = 0; i < p->places.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, basename(p->src.files[p->places[i].file].path));
        putbyte(&b, ':');
        print(&b, (i64)p->places[i].line);
        print(&b, p->places[i].flags&PLACE_BREAK ? Str("") : Str("*"));
    }
    expect(t, "debug.inlined", finish(&b), "lines.c:27 lines.c:29 lines.c:32 lines.c:32* "
           "lines.c:22 lines.h:7 lines.h:8 lines.c:23");
    plugfree(p);
}

// The places that rows give over a module's code, in the room that a
// load gives them and no more.
static Slice<DbgPlace> dbplaces(Arena *a, LineInfo *li, swashm_Module *m)
{
    DwInfo  none = {};
    iz      most = dbgmost(li, &none, dbgbytes(m));
    DbgSize need = dbgsize(most, li, &none);
    Arena   perm = carve(a, need.perm);
    Arena   work = carve(a, need.scratch);
    return dbgplaces(&perm, work, li, &none, m, most);
}

// Made-up rows over the module's code: a site of each instruction that
// does something begins a statement, and a row on another goes on to the
// next of those.
static void testdebugrows(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    swashm_Module *m     = r->p->module;
    Str            code  = dbgbytes(m);
    LineFunc       loops = r->p->funcs[linefunc(&r->p->src, r->p->places[0].at)];
    i32            here  = linesource(&r->p->src, DB_SOURCE);
    for (iz i = 0; i < r->p->places.len; i++) {
        DbgPlace *p = &r->p->places[i];
        b32       is = p->file==here && p->line==dbnumber("zero");
        loops = is ? r->p->funcs[linefunc(&r->p->src, p->at)] : loops;
    }
    LineFile file = {"/x.c", 1};
    LineInfo li   = {};
    li.files = {&file, 1, 1};

    // As many as there can be: a line at each site of each function, then
    // four statements of one at each of a function's
    for (i32 per = 1; per <= 4; per += 3) {
        Arena b    = *a;
        iz    want = 0;
        li.funcs = r->p->funcs;
        if (per > 1) {
            li.funcs = {&loops, 1, 1};
        }
        li.rows = {};
        for (iz i = 0; i < li.funcs.len; i++) {
            iz  end  = li.funcs[i].end;
            i32 last = 0;
            for (iz k = swashm_debugsite(m, li.funcs[i].beg); k>=0 && k<end;
                    k = swashm_debugsite(m, k+1)) {
                last  = code[k]==WASM_BLOCK || code[k]==WASM_LOOP || code[k]==WASM_END ||
                        code[k]==WASM_ELSE;
                want += !last;
                for (i32 n = 0; n < per; n++) {
                    LineRow row = {(u32)k, (i32)(li.rows.len/per) + 1, 0, ((u32)n + 1) & 0xffffff, LINE_STMT};
                    li.rows = push(&b, li.rows, row);
                }
            }
            want += last;  // the function's end is one, with nothing after it
        }
        expect(t, concat(&b, "debug.rows.most.", istr(&b, per)),
               istr(&b, dbplaces(&b, &li, m).len), istr(&b, want));
    }

    // One row of a function with two loops: each turn is one for steps
    {
        Arena   b    = *a;
        LineRow rows[] = {{(u32)swashm_debugsite(m, loops.beg), 7, 0, 1, LINE_STMT}};
        li.funcs = {&loops, 1, 1};
        li.rows  = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, m);
        Str got = {};
        for (iz i = 0; i < places.len; i++) {
            got = concat(&b, got, places[i].flags&PLACE_BREAK ? Str("break ") : Str("step "));
            got = concat(&b, got, istr(&b, places[i].line));
            got = concat(&b, got, ", ");
        }
        expect(t, "debug.rows.turns", got, "break 7, step 7, step 7, ");
    }

    // A line goes on over code without one, to where its code does
    // something
    {
        Arena b     = *a;
        iz    block = loops.beg;
        for (; block>=0 && code[block]!=WASM_BLOCK; block = swashm_debugsite(m, block+1)) {}
        iz      next   = swashm_debugsite(m, block + 1);
        LineRow rows[] = {
            {(u32)swashm_debugsite(m, loops.beg), 4, 0, 1, LINE_STMT},
            {(u32)block,     5, 0, 1, LINE_STMT},
            {(u32)next,      0, 0, 0, 0},
        };
        li.rows = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, m);
        i32 n = 0;
        for (iz i = 0; i < places.len; i++) {
            n += places[i].flags&PLACE_BREAK && places[i].line==5;
        }
        expect(t, "debug.rows.noline", istr(&b, n), "1");
    }

    plugfree(r->p);

    // A statement of a function's end, which has nothing after it, is at
    // the last of its bytes, if that is reached, as in this one
    {
        Arena b = *a;
        r = dbrig(&b, {db_throws, countof(db_throws)});
        dbload(r);
        LineFunc f      = r->p->funcs[r->p->funcs.len-1];
        LineRow  rows[] = {{f.beg, 5, 0, 1, LINE_STMT}, {f.end - 1, 6, 0, 1, LINE_STMT}};
        li.funcs = {&f, 1, 1};
        li.rows  = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, r->p->module);
        expect(t, "debug.rows.end", istr(&b, places.len==2 && places[1].at==f.end-1), "1");
        plugfree(r->p);
    }
}

// The places that rows give over the code of shapes.wat. Each row is
// "AT:LINE.COL", AT its byte there, and then x if it is no statement, l in
// a library's file, f in another of its own, or e for an end. Each place
// is "AT:LINE", then f in that file, * if for steps alone, and ! if it
// only jumps.
static Str dbshape(Arena *a, LineInfo *li, swashm_Module *m, Str rows)
{
    LineFunc f   = li->funcs[1];
    i64      beg = swashm_debugsite(m, f.beg);
    li->rows = {};
    for (Str rest = rows; rest.len;) {
        Cut     row  = cut(rest, ' ');
        Cut     at   = cut(row.head, ':');
        Cut     line = cut(at.tail, '.');
        LineRow r    = {};
        r.at    = (u32)(beg + parseint(at.head).val);
        r.line  = (i32)parseint(line.head).val;
        r.col   = (u32)(line.tail[0] - '0') & 0xffffff;
        r.flags = LINE_STMT;
        for (iz i = 1; i < line.tail.len; i++) {
            switch (line.tail[i]) {
            case 'x': r.flags = 0;        break;
            case 'e': r.flags = LINE_END; break;
            case 'l': r.file  = 1;        break;
            case 'f': r.file  = 2;        break;
            }
        }
        li->rows = push(a, li->rows, r);
        rest = row.tail;
    }
    Slice<DbgPlace> places = dbplaces(a, li, m);
    Buf b(a, 256);
    for (iz i = 0; i < places.len; i++) {
        DbgPlace *p = &places[i];
        print(&b, i ? Str(" ") : Str(""));
        print(&b, (i64)p->at - beg);
        putbyte(&b, ':');
        print(&b, (i64)p->line);
        print(&b, p->file==2             ? Str("f") : Str(""));
        print(&b, p->flags & PLACE_BREAK ? Str("")  : Str("*"));
        print(&b, p->flags & PLACE_JUMP  ? Str("!") : Str(""));
    }
    return finish(&b);
}

// Where a statement's place is, by the shape of the code at its row. The
// loop's turn, at 5, is one too, of the line in effect.
static void testdebugshapes(Test *t, Arena *a)
{
    DbRig *r = dbrig(a, {db_shapes, countof(db_shapes)});
    dbload(r);
    expect(t, "debug.shapes", r->p->problem, "");
    LineFile files[] = {{"/x.c", 1}, {"/rustc/x.rs", 0}, {"/y.c", 1}};
    LineInfo li      = {};
    li.files = {files, countof(files), countof(files)};
    li.funcs = r->p->funcs;
    static struct { Str rows; Str want; } shapes[] = {
        {"0:4.1",                        "0:4 5:4*"},
        {"0:4.1 1:5.1",                  "0:4 5:5"},         // past a block and a loop
        {"0:4.1 12:5.1",                 "0:4 5:4* 14:5"},   // and ends
        {"0:4.1 22:5.1",                 "0:4 5:4* 23:5"},   // an else at the row
        {"0:4.1 21:5.1",                 "0:4 5:4* 22:5"},   // one that ends the arm
        {"0:4.1 32:5.1",                 "0:4 5:4* 32:5"},   // the function's end
        // Another line at the place, and that of another file
        {"0:4.1 13:5.3 14:6.9 25:6.9",   "0:4 5:4* 14:6 25:6"},
        {"0:4.1 13:5.3 14:5.9f 25:5.9f", "0:4 5:4* 14:5f 25:5f"},
        // A line without a statement has one at its first row, and any in
        // that column that aren't more of it
        {"0:4.1 3:7.1x 14:5.1",          "0:4 5:7 14:5"},
        {"0:4.1 14:5.1x 22:6.1 25:5.1x", "0:4 5:4* 14:5 23:6 25:5"},
        {"0:4.1 14:5.1x 22:5.1x 25:6.1", "0:4 5:4* 14:5 25:6"},
        {"0:4.1 14:5.1x 22:6.1 25:5.3x", "0:4 5:4* 14:5 23:6"},
        // A turn's line may be a library's, or none
        {"0:4.1 1:7.1l 14:5.1",          "0:4 14:5"},
        {"0:4.1 1:4.1e 14:5.1",          "0:4 14:5"},
        {"0:4.1 1:0.0x 14:5.1",          "0:4 5:4* 14:5"},   // the line before goes on
        // A branch alone: at its line's next row in another column,
        {"0:4.1 10:5.1",                 "0:4 5:4* 10:5!"},
        {"0:4.1 10:5.1 14:5.9x",         "0:4 5:4* 14:5"},
        {"0:4.1 10:5.1 13:0.0x 14:5.9x", "0:4 5:4* 14:5"},
        {"0:4.1 10:5.1 14:5.1x 25:5.9",  "0:4 5:4* 25:5"},
        {"0:4.1 10:5.1 14:5.9f",         "0:4 5:4* 10:5! 14:5f"},
        {"0:4.1 10:5.1 14:6.1 25:5.9",   "0:4 5:4* 10:5*! 14:6 25:5"},
        // else at the statement before, if that does more
        {"0:5.9 10:5.1 14:6.1",          "0:5 5:5* 14:6"},
        {"0:5.9x 10:5.1 14:6.1",         "5:5* 10:5! 14:6"},
        // LLVM gives an end the place of some branch before it, which is no
        // line's of what follows
        {"0:4.1 10:5.1 12:4.1 14:6.1",   "0:4 5:4* 10:5! 14:6"},
        {"0:4.1 10:5.1 12:5.1",          "0:4 5:4* 10:5!"},
        {"0:4.1 10:5.1 12:5.3",          "0:4 5:4* 14:5"},   // though one of its own may be
        {"0:4.1 10:5.9 28:5.1 31:6.1",   "0:4 5:4* 28:5! 31:6"},
        // A line's breakpoint is its first column's
        {"0:4.1 14:5.2 23:5.7 25:5.2",   "0:4 5:4* 14:5 23:5* 25:5"},
    };
    for (iz i = 0; i < countof(shapes); i++) {
        Arena b = *a;
        expect(t, concat(&b, "debug.shape, ", shapes[i].rows),
               dbshape(&b, &li, r->p->module, shapes[i].rows), shapes[i].want);
    }

    // The line before goes on in its own function alone, and not past its
    // rows' end
    u32     one    = li.funcs[0].beg;
    u32     two    = li.funcs[1].beg;
    LineRow rows[] = {{one, 3, 0, 1, LINE_STMT}, {two, 0, 0, 0, 0},
                      {two + 1, 3, 0, 1, LINE_END}, {two + 2, 0, 0, 0, 0}};
    li.rows = {rows, countof(rows), countof(rows)};
    static struct { Str name; b32 two; i32 past; b32 want; } wheres[] = {
        {"debug.where", 0, 1, 1}, {"debug.where.other", 1, 0, 0}, {"debug.where.past", 1, 2, 0},
    };
    for (iz i = 0; i < countof(wheres); i++) {
        LineRow *row = dbgwhere(&li, (iz)(wheres[i].two ? two : one) + wheres[i].past);
        expect(t, wheres[i].name, istr(a, row!=0), istr(a, wheres[i].want));
    }
    plugfree(r->p);
}

// How far below a line its function's first row may be, by its text, for
// a line of the function's head; and which lines only jump where they
// have a branch alone.
static void testdebugtexts(Test *t, Arena *a)
{
    static struct { Str text; i32 want; } heads[] = {
        {"int main(void)",             3},
        {"  fn go() -> i32",           3},
        {"static Str *find(Str s, ",   8},
        {"static int",                 3},  // a head's on two lines
        {"gnu(int a, int b)",          2},
        {"int b,",                     2},
        {"{",                          2},
        {"template<class T>",          2},
        {"return a",                   2},
        {"else if (x)",                2},
        {"",                           0},
        {"// a",                       0},
        {"/* a",                       0},
        {" * a",                       0},
        {"#endif",                     0},
        {"int f(void);",               0},
        {"}",                          0},
        {"  x = 1;  ",                 0},
    };
    for (iz i = 0; i < countof(heads); i++) {
        expect(t, concat(a, "debug.head, ", heads[i].text), istr(a, dbghead(heads[i].text)),
               istr(a, heads[i].want));
    }
    static struct { Str text; b32 want; } jumps[] = {
        {"else", 1}, {"} else {", 1}, {"for (;;) {", 1}, {"while (1)", 1}, {"loop {", 1},
        {"do {", 1}, {"double x;", 0}, {"format(x);", 0}, {"done();", 0}, {"else_();", 0},
        {"break;", 0}, {"}", 0}, {"", 0},
    };
    for (iz i = 0; i < countof(jumps); i++) {
        expect(t, concat(a, "debug.jumps, ", jumps[i].text), istr(a, dbgjumps(jumps[i].text)),
               istr(a, jumps[i].want));
    }
}

// Where a breakpoint on a line without code goes: on in the innermost
// function that holds it, whichever comes first in the module, and never
// in one that only has another's lines inlined.
static void testdebugsettle(Test *t, Arena *a)
{
    LineRow rows[] = {
        // A closure's, amid its function's lines
        {12, 10, 0, 1, LINE_STMT}, {14, 13, 0, 1, LINE_STMT},
        // Its function: line 8 is a turn's, for steps alone
        {22,  5, 0, 1, LINE_STMT}, {24,  8, 0, 1, LINE_STMT}, {26, 20, 0, 1, LINE_STMT},
        // Another, a jump back to whose line 42 is the last of it
        {32, 40, 0, 1, LINE_STMT}, {34, 44, 0, 1, LINE_STMT}, {36, 42, 0, 1, LINE_STMT},
        // One that has line 2 of a helper inlined
        {42, 60, 0, 1, LINE_STMT}, {44,  2, 0, 1, LINE_STMT}, {46, 65, 0, 1, LINE_STMT},
    };
    LineFile file    = {"/x.c", 1};
    LineFunc funcs[] = {{10, 20}, {20, 30}, {30, 40}, {40, 50}};
    LineInfo li      = {};
    li.rows  = {rows, countof(rows), countof(rows)};
    li.files = {&file, 1, 1};
    li.funcs = {funcs, countof(funcs), countof(funcs)};
    DbgPlace at[countof(rows)] = {};
    for (iz i = 0; i < countof(rows); i++) {
        at[i].at    = rows[i].at;
        at[i].line  = rows[i].line;
        at[i].call  = -1;
        at[i].flags = rows[i].line==8 ? 0 : (u32)PLACE_BREAK;
        at[i].flags = rows[i].line==42 ? (u32)PLACE_BREAK|(u32)PLACE_JUMP : at[i].flags;
    }
    static struct { i32 line; Str text; i32 want; } goes[] = {
        {13, "x;",            13},
        {11, "x;",            13},  // in the closure
        {14, "x;",            20},  // past it, in its function
        {6,  "x;",            20},
        {8,  "x;",            20},
        {38, "int f(int n)",  40},  // a head
        {36, "int f(int a,",  40},  // of more lines
        {36, "int f(int n)",  0},   // too far above for that
        {39, "x;",            0},   // no head
        {40, "x;",            40},
        {43, "x;",            44},
        {42, "for (;;) {",    44},  // it only goes back
        {42, "x;",            42},
        {41, "x;",            44},  // past that
        {30, "x;",            0},   // in none
        {3,  "x;",            0},   // the helper's, whose lines are nowhere else
        {1,  "x;",            2},   // but for one near
        {61, "x;",            65},
        {66, "x;",            0},
    };
    DwInfo          none   = {};
    Slice<DbgPlace> places = {at, countof(at), countof(at)};
    Arena           work   = carve(a, 1<<16);
    Slice<DbgScope> scopes = dbgscopes(a, work, &li, &none, places);
    for (iz i = 0; i < countof(goes); i++) {
        i32 got = dbgsettle(scopes, places, 0, goes[i].line, goes[i].text);
        expect(t, concat(a, concat(a, concat(a, "debug.goes.", istr(a, goes[i].line)), ", "),
                         goes[i].text), istr(a, got), istr(a, goes[i].want));
    }
}

// What a step does at the sites it comes to, from a frame four calls
// below the nearest of its callers with places, at depth 2.
static void testdebugmove(Test *t, Arena *a)
{
    static struct {
        Str name;
        i32 how;
        iz  depth;
        i32 func;
        i32 file;
        i32 line;
        b32 first;
        i32 want;
    } moves[] = {
        // name                 how         depth, func, file, line, first
        {"its own line",        SWASHM_STEP_OVER, 6, 7, 0, 10, 0, SWASHM_STEP_OVER},
        {"another line",        SWASHM_STEP_OVER, 6, 7, 0, 11, 0, SWASHM_STEP_NONE},
        {"another file's",      SWASHM_STEP_OVER, 6, 7, 1, 10, 0, SWASHM_STEP_NONE},
        {"no line",             SWASHM_STEP_OVER, 6, 7, 0, 0,  0, SWASHM_STEP_OVER},
        {"out, its own line",   SWASHM_STEP_OUT,  6, 7, 0, 10, 0, SWASHM_STEP_OVER},
        {"out, no line",        SWASHM_STEP_OUT,  6, 7, 0, 0,  0, SWASHM_STEP_OVER},
        {"out, another line",   SWASHM_STEP_OUT,  6, 7, 0, 11, 0, SWASHM_STEP_OUT},
        {"out, called again",   SWASHM_STEP_OUT,  6, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"over a call",         SWASHM_STEP_OVER, 7, 7, 0, 11, 0, SWASHM_STEP_OUT},
        {"into a call",         SWASHM_STEP_INTO, 7, 7, 0, 0,  1, SWASHM_STEP_INTO},
        {"into its line",       SWASHM_STEP_INTO, 7, 7, 0, 10, 0, SWASHM_STEP_NONE},
        {"called again",        SWASHM_STEP_OVER, 6, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"into it again",       SWASHM_STEP_INTO, 6, 7, 0, 10, 1, SWASHM_STEP_NONE},
        {"another in place",    SWASHM_STEP_OVER, 6, 8, 0, 11, 0, SWASHM_STEP_OUT},
        {"over one nearer",     SWASHM_STEP_OVER, 4, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"over another nearer", SWASHM_STEP_OVER, 3, 8, 0, 11, 0, SWASHM_STEP_OUT},
        {"into one nearer",     SWASHM_STEP_INTO, 4, 7, 0, 0,  1, SWASHM_STEP_INTO},
        {"into its line there", SWASHM_STEP_INTO, 4, 7, 0, 10, 0, SWASHM_STEP_NONE},
        {"the caller",          SWASHM_STEP_OVER, 2, 9, 0, 0,  0, SWASHM_STEP_NONE},
        {"out to the caller",   SWASHM_STEP_OUT,  2, 9, 0, 0,  0, SWASHM_STEP_NONE},
        {"a caller past it",    SWASHM_STEP_OUT,  1, 9, 0, 30, 0, SWASHM_STEP_NONE},
    };
    DwInfo none = {};
    for (iz i = 0; i < countof(moves); i++) {
        DbgStep  s = {};
        DbgPlace p = {};
        s.how       = moves[i].how;
        s.in.func   = 7;
        s.in.depth  = 6;
        s.in.line   = 10;
        s.in.call   = -1;
        s.out.func  = 9;
        s.out.depth = 2;
        s.out.call  = -1;
        p.at        = 1;
        p.call      = -1;
        p.file      = moves[i].file;
        p.line      = moves[i].line;
        DbgPlace *place = p.line ? &p : 0;
        dbgsited(&s, moves[i].depth, moves[i].func, moves[i].first);
        b32 more = dbgmore(&s, moves[i].depth, moves[i].func, place);
        i32 got  = dbgmove(&s, &none, moves[i].depth, moves[i].func, -1, place, more);
        expect(t, concat(a, "debug.move, ", moves[i].name), istr(a, got), istr(a, moves[i].want));
    }

    // The same from an inlined call, 2, which 1 made on line 20, itself
    // inlined in the function; 3 is one that 2 makes, 4 another of 1's, 5
    // one of the function's. The site is one of line 10 but for the last
    // digit of line
    static struct {
        Str name;
        i32 how;
        iz  depth;
        i32 func;
        i32 call;
        i32 line;
        i32 want;
        i32 then;  // and at line 11 of 2, after it
    } inlines[] = {
        {"its own line",      SWASHM_STEP_OVER, 6, 7, 2, 10, SWASHM_STEP_OVER, SWASHM_STEP_NONE},
        {"another line",      SWASHM_STEP_OVER, 6, 7, 2, 11, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out, another line", SWASHM_STEP_OUT,  6, 7, 2, 11, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over a call",       SWASHM_STEP_OVER, 6, 7, 3, 30, SWASHM_STEP_OVER, SWASHM_STEP_NONE},
        {"into a call",       SWASHM_STEP_INTO, 6, 7, 3, 30, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"into its line",     SWASHM_STEP_INTO, 6, 7, 3, 10, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"the caller",        SWASHM_STEP_OVER, 6, 7, 1, 20, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out to the caller", SWASHM_STEP_OUT,  6, 7, 1, 20, SWASHM_STEP_NONE, SWASHM_STEP_OVER},
        {"a caller past it",  SWASHM_STEP_OVER, 6, 7, 0, 40, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"over the next",     SWASHM_STEP_OVER, 6, 7, 4, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"into the next",     SWASHM_STEP_INTO, 6, 7, 4, 50, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out, the next",     SWASHM_STEP_OUT,  6, 7, 4, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over one further",  SWASHM_STEP_OVER, 6, 7, 5, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over a real call",  SWASHM_STEP_OVER, 7, 7, 2, 11, SWASHM_STEP_OUT,  SWASHM_STEP_NONE},
        {"out, a real call",  SWASHM_STEP_OUT,  7, 7, 2, 11, SWASHM_STEP_OUT,  SWASHM_STEP_OVER},
        {"into a real call",  SWASHM_STEP_INTO, 7, 8, 9, 11, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"one in its place",  SWASHM_STEP_OVER, 6, 8, 9, 20, SWASHM_STEP_OUT,  SWASHM_STEP_OUT},
        {"out of all",        SWASHM_STEP_OVER, 2, 9, 8, 60, SWASHM_STEP_NONE, SWASHM_STEP_OUT},
    };
    DwCall calls[10] = {};
    static i32 ups[] = {-1, 0, 1, 2, 1, 0, -1, -1, -1, -1};
    for (i32 i = 0; i < countof(calls); i++) {
        calls[i].up = ups[i];
    }
    DwInfo d = {};
    d.calls = {calls, countof(calls), countof(calls)};
    for (iz i = 0; i < countof(inlines); i++) {
        DbgStep  s = {};
        DbgPlace p = {};
        s.how       = inlines[i].how;
        s.in.func   = s.up.func  = 7;
        s.in.depth  = s.up.depth = 6;
        s.in.line   = 10;
        s.in.call   = 2;
        s.up.line   = 20;
        s.up.call   = 1;
        s.out.func  = 9;
        s.out.depth = 2;
        s.out.call  = 8;
        p.at        = 1;
        p.line      = inlines[i].line;
        p.call      = inlines[i].call;
        dbgsited(&s, inlines[i].depth, inlines[i].func, 0);
        b32 more = dbgmore(&s, inlines[i].depth, inlines[i].func, &p);
        i32 got  = dbgmove(&s, &d, inlines[i].depth, inlines[i].func, p.call, &p, more);
        expect(t, concat(a, "debug.move.inline, ", inlines[i].name), istr(a, got),
               istr(a, inlines[i].want));
        p.at   = 2;
        p.line = 11;
        p.call = 2;
        dbgsited(&s, 6, 7, 0);
        more = dbgmore(&s, 6, 7, &p);
        got  = dbgmove(&s, &d, 6, 7, 2, &p, more);
        expect(t, concat(a, "debug.move.then, ", inlines[i].name), istr(a, got),
               istr(a, inlines[i].then));
    }

    // The places that a call amid line 10 at byte 100 comes to, one after
    // another, and whether each is more of that line: in its frame, and in
    // its caller's, amid line 20 at byte 50.
    static struct { iz depth; i32 func; i32 file; i32 line; u32 at; b32 want; } pieces[] = {
        {6, 7, 0, 10, 110, 1},
        {7, 7, 0, 10, 120, 0},  // of a call it made
        {6, 8, 0, 10, 125, 0},  // of another in its place
        {6, 7, 0, 10, 130, 1},
        {6, 7, 0, 10, 105, 0},  // back: the line again
        {6, 7, 0, 10, 110, 0},
        {2, 9, 0, 20, 60,  1},
        {2, 9, 1, 20, 65,  0},  // another file's
        {2, 9, 0, 20, 70,  0},  // past which it begins again
    };
    DbgStep s = {};
    s.how      = SWASHM_STEP_OUT;
    s.in.func  = 7;
    s.in.depth = 6;
    s.in.line  = 10;
    s.in.at    = 100;
    s.out.func  = 9;
    s.out.depth = 2;
    s.out.line  = 20;
    s.out.at    = 50;
    for (iz i = 0; i < countof(pieces); i++) {
        DbgPlace p = {};
        p.at   = pieces[i].at;
        p.file = pieces[i].file;
        p.line = pieces[i].line;
        b32 got = dbgmore(&s, pieces[i].depth, pieces[i].func, &p);
        expect(t, concat(a, "debug.more.", istr(a, i)), istr(a, got), istr(a, pieces[i].want));
    }

    // Its frame gone, another of its function in its place has its own
    // line 10
    DbgPlace p = {};
    p.at    = 110;
    p.line  = 10;
    s.in.at = 100;
    s.left  = 1;
    expect(t, "debug.more.gone", istr(a, dbgmore(&s, 6, 7, &p)), "0");
}

// Stops in each kind of call, at a breakpoint in it, which then ends as
// it would have.
static void testdebugkinds(Test *t, Arena *a, Str wasm)
{
    static struct { Str line; i32 kind; Str stack; Str want; } calls[] = {
        {"start",      0, "starts:start",                                   ""},
        {"initialize", 0, "initialize:initialize",                         ""},
        {"init",       0, "prospero_init:init",                             ""},
        {"judge",      PJ_JUDGE, "prospero_on_tool_call:judge",             "1"},
        {"record",     0, "prospero_on_record:record",                      ""},
        {"encoded",    PJ_SEARCHENC, "prospero_search_encode:encoded",      "{\"url\":1}"},
        {"decode",     PJ_SEARCHDEC, "prospero_search_decode:decode",
         "{\"hits\":[{\"url\":\"https://example.com/\"}]}"},
        {"add",        PJ_TOOL, "triangle:add < triangle:recurse < prospero_tool:torecurse", "6"},
    };
    Str starts = dbstarts(a, wasm);
    for (iz i = 0; i < countof(calls); i++) {
        Arena  b    = *a;
        Str    name = concat(&b, "debug.kind.", calls[i].line);
        DbRig *r    = dbrig(&b, starts);
        dbbreak(r, calls[i].line);
        dbload(r);
        if (calls[i].kind == PJ_TOOL) {
            dbtool(r, "recurse");
        } else if (calls[i].kind) {
            Str in = calls[i].kind==PJ_JUDGE ? ptjudge(&b, "shell", "{}", "/w") : Str("{\"url\":1}");
            plugsubmit(r->p, calls[i].kind, in, os_ticks(r->os) + PLUG_TICKS, "s1", 1);
        } else if (calls[i].line == "record") {
            plugrecord(r->p, EV_TURNEND, "{\"ev\":\"turn.end\"}");
        }
        expect(t, name, dbrun(r), concat(&b, "breakpoint ", calls[i].line));
        expect(t, concat(&b, name, ".stack"), dbstack(r), calls[i].stack);
        expect(t, concat(&b, name, ".due"), istr(&b, plugdue(r->p)), "-1");
        r->os->now += 3600 * PLUG_TICKS;  // however long the user takes
        expect(t, concat(&b, name, ".held"), istr(&b, plugdue(r->p)), "-1");
        expect(t, concat(&b, name, ".first"), istr(&b, r->p->halt.again), "0");
        dbgo(r, GO_ON);
        expect(t, concat(&b, name, ".on"), dbrun(r), calls[i].line=="add" ? Str("breakpoint add") : Str(""));
        if (plugheld(r->p)) {
            expect(t, concat(&b, name, ".again"), istr(&b, r->p->halt.again), "1");
        }
        for (i32 k = 0; k<9 && plugheld(r->p); k++) {
            dbgo(r, GO_ON);
            dbrun(r);
        }
        expect(t, concat(&b, name, ".ready"), istr(&b, r->p->slots[0].ready), "1");
        Str got = calls[i].kind==PJ_JUDGE ? istr(&b, r->seen.verdict) : dbresult(r);
        expect(t, concat(&b, name, ".result"), got, calls[i].kind ? calls[i].want : Str("(none)"));
        expect(t, concat(&b, name, ".why"), r->seen.why, "");
        if (calls[i].line == "record") {
            expect(t, concat(&b, name, ".got"), istr(&b, r->p->recsgot), "1");
        }
        plugfree(r->p);
    }
}

// Steps through each of its tools: every line that runs, in order, and
// no other.
static void testdebugsteps(Test *t, Arena *a, Str wasm)
{
    static struct { Str tool; i32 how; Str want; Str reply; } walks[] = {
        {"recurse", GO_OVER, "tool input ifrecurse torecurse digit reply done", "6"},
        {"recurse", GO_INTO, "tool input ifrecurse torecurse least recurse least recurse least one "
                             "triangle recurse add triangle recurse add triangle torecurse digit "
                             "reply done", "6"},
        {"recurse", GO_OUT,  "tool", "6"},
        {"tail",    GO_OVER, "tool input ifrecurse iftail totail digit reply done", "6"},
        {"tail",    GO_INTO, "tool input ifrecurse iftail totail empty again empty again empty "
                             "again empty sum tail totail digit reply done", "6"},
        {"loop",    GO_OVER, "tool input ifrecurse iftail ifloop toloop digit reply done", "1"},
        {"loop",    GO_INTO, "tool input ifrecurse iftail ifloop toloop zero for if elseif even "
                             "for if elseif odd else for if elseif even for if elseif odd else "
                             "for if break while less while less while less while turned toloop "
                             "digit reply done", "1"},
        {"library", GO_OVER, "tool input ifrecurse iftail ifloop iflibrary tolibrary digit reply "
                             "done", "9"},
        {"library", GO_INTO, "tool input ifrecurse iftail ifloop iflibrary tolibrary twice "
                             "twice tolibrary digit reply done", "9"},
    };
    for (iz i = 0; i < countof(walks); i++) {
        static Str hows[] = {"on", "over", "into", "out"};
        Arena  b    = *a;
        Str    name = concat(&b, concat(&b, concat(&b, "debug.step.", walks[i].tool), "."),
                             hows[walks[i].how]);
        DbRig *r    = dbrig(&b, wasm);
        dbload(r);
        dbrun(r);
        dbbreak(r, "tool");
        dbtool(r, walks[i].tool);
        dbrun(r);
        expect(t, name, dbwalk(r, walks[i].how), walks[i].want);
        expect(t, concat(&b, name, ".result"), dbresult(r), walks[i].reply);
        plugfree(r->p);
    }

    // A few of each kind, from a breakpoint on
    static struct { Str tool; Str at; Str how; Str want; } ways[] = {
        // A call in the place of its caller counts as a call
        {"tail",    "again",      "-o",       "again totail"},
        {"tail",    "again",      "-u",       "again totail"},
        {"tail",    "empty",      "-iii",     "empty again empty again"},
        // Back from a call that was the last of its line, to the next
        {"after",   "before",     "-iuo",     "before spin after afterone"},
        // Loops: a for begins once, one without a condition turns at its
        // head, and a break isn't where one ends by itself
        {"loop",    "for",        "c",        "for end"},
        {"forever", "round",      "oooooooooo", "round more enough turn more enough turn more "
                                                "enough forever toforever"},
        {"leave",   "leavefor",   "oooo",     "leavefor leaveadd leaveif leavemore leavefor"},
        {"leave",   "leavebreak", "",         "end"},
        // A line of three statements is one
        {"both",    "both",       "o",        "both bothed"},
        {"both",    "both",       "c",        "both end"},
        // Another file's line, of the same number, is another
        {"other",   "odd",        "",         "end"},
        {"other",   "toother",    "iiii",     "toother other.c:80 other.c:81 other.c:82 toother"},
    };
    for (iz i = 0; i < countof(ways); i++) {
        Arena  b    = *a;
        Str    name = concat(&b, concat(&b, concat(&b, "debug.way.", ways[i].at), ", "), ways[i].how);
        DbRig *r    = dbrig(&b, wasm);
        dbload(r);
        dbbreak(r, ways[i].at);
        dbtool(r, ways[i].tool);
        dbrun(r);
        expect(t, name, dbways(r, ways[i].how), ways[i].want);
        plugfree(r->p);
    }

    // Out of the third call down, one at a time
    Arena  b = *a;
    DbRig *r = dbrig(&b, wasm);
    dbload(r);
    dbbreak(r, "one");
    dbtool(r, "recurse");
    dbrun(r);
    expect(t, "debug.step.stack", dbstack(r),
           "triangle:one < triangle:recurse < triangle:recurse < prospero_tool:torecurse");
    expect(t, "debug.step.out", dbwalk(r, GO_OUT), "one recurse recurse torecurse");
    // At each turn that comes to a breakpoint; and none stops at an else,
    // where the arm before it ends
    dbbreak(r, "odd");
    dbbreak(r, "else");
    dbbreak(r, "break");
    dbbreak(r, "less");
    dbtool(r, "loop");
    dbrun(r);
    expect(t, "debug.step.breaks", dbwalk(r, GO_ON),
           "even odd even odd break less less less");
    // A breakpoint in what a step goes over stops it
    dbbreak(r, "twice");
    dbbreak(r, "tolibrary");
    dbtool(r, "library");
    dbrun(r);
    dbgo(r, GO_OVER);
    expect(t, "debug.step.within", dbrun(r), "breakpoint twice");
    expect(t, "debug.step.within.stack", dbstack(r),
           "twice:twice < (below) < (apply) < prospero_tool:tolibrary");
    // And a step out of that passes the library's next call, though that
    // one is nearer to where it goes
    dbgkeep(r->os, &r->d, {}, r->x);
    dbgo(r, GO_OUT);
    expect(t, "debug.step.within.out", dbrun(r), "step tolibrary");
    dbgo(r, GO_ON);
    expect(t, "debug.step.within.on", dbrun(r), "");
    // Of more frames than are kept, those are the innermost, and a step
    // knows its caller
    dbbreak(r, "one");
    dbtool(r, "deep");
    expect(t, "debug.step.deep", dbrun(r), "breakpoint one");
    PlugHalt *h = plugheld(r->p);
    expect(t, "debug.step.deep.depth", istr(&b, h->depth), "201");
    expect(t, "debug.step.deep.frames", istr(&b, h->nframes), istr(&b, DBG_FRAMES));
    expect(t, "debug.step.deep.out", dbways(r, "uuc"), "one recurse recurse end");
    expect(t, "debug.step.deep.result", dbresult(r), "3");
    // A judgment's line of two statements is one as well
    dbunbreak(r);
    dbbreak(r, "verdict");
    dbjudge(r);
    dbrun(r);
    expect(t, "debug.step.verdict", dbways(r, "c"), "verdict end");
    // One that is off stops nothing
    dbunbreak(r);
    dbbreak(r, "less", 1);
    dbtool(r, "loop");
    expect(t, "debug.step.off", dbrun(r), "");
    expect(t, "debug.step.off.result", dbresult(r), "1");
    plugfree(r->p);
}

static Str dbload1(Arena *a, DbRig **out, Str wasm, Str mode, Str at)
{
    DbRig *r = *out = dbrig(a, wasm);
    if (at.len) {
        dbbreak(r, at);
    }
    dbload(r, mode);
    return dbrun(r);
}

// Have a row of a line, by its column, begin a statement in another, or
// none, in a build that has yet to run. A statement has all of its code in
// that column then, up to the next.
static void dbedit(DbRig *r, Str name, i32 col, i32 to, b32 stmt)
{
    Plugin *p    = r->p;
    i32     file = linesource(&p->src, DB_SOURCE);
    b32     more = 0;
    for (iz i = 0; i < p->src.rows.len; i++) {
        LineRow *l  = &p->src.rows[i];
        b32      is = l->file==file && l->line==dbnumber(name);
        b32      it = is && l->col==(u32)col;
        more = it ? stmt : more && is && !(l->flags & LINE_STMT);
        if (it) {
            l->flags = stmt ? (u32)LINE_STMT : 0;
        }
        l->col = it || more ? (u32)to & 0xffffff : l->col;
    }
    os_release(p->os, p->placeregion);
    plugplaces(p, r->x);
}

// The places where a breakpoint on a line stops, the last one's offset.
static Slice<i64> dbstops(DbRig *r, Str name)
{
    Slice<i64> all  = {};
    i32        file = linesource(&r->p->src, DB_SOURCE);
    for (iz i = 0; i < r->p->places.len; i++) {
        DbgPlace *l = &r->p->places[i];
        if (l->file==file && l->line==dbnumber(name) && l->flags&PLACE_BREAK) {
            all = push(r->a, all, (i64)l->at);
        }
    }
    return all;
}

// Line tables that this compiler doesn't write, though others may: a line
// with more statements in the column of its first, as an inlined
// function's has in each of its copies, and one that begins amid its line.
static void testdebugedits(Test *t, Arena *a, Str wasm)
{
    for (i32 how = GO_ON; how <= GO_OUT; how++) {
        // What is left of a line stops nothing as a call goes on from it
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "both");
        dbload(r);
        dbedit(r, "both", 31, 13, 1);
        dbedit(r, "both", 24, 13, 1);
        expect(t, "debug.edits.both", istr(&b, dbstops(r, "both").len), "3");
        dbtool(r, "both");
        expect(t, "debug.edits.both.stop", dbrun(r), "breakpoint both");
        dbgo(r, how);
        static Str wants[] = {"", "step bothed", "step bothed", "step toboth"};
        expect(t, concat(&b, "debug.edits.both.", istr(&b, how)), dbrun(r), wants[how]);
        plugfree(r->p);
    }
    for (i32 how = GO_ON; how <= GO_OUT; how += GO_OUT) {
        // But as a loop comes around to it, it stops where that begins,
        // and once it is back at its condition
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "leavefor");
        dbload(r);
        dbedit(r, "leavefor", 35, 14, 1);
        dbedit(r, "leavefor", 21, 14, 1);
        Slice<i64> stops = dbstops(r, "leavefor");
        expect(t, "debug.edits.loop", istr(&b, stops.len), "3");
        dbtool(r, "leave");
        expect(t, "debug.edits.loop.stop", dbrun(r), "breakpoint leavefor");
        for (iz i = stops.len-1; i > 0; i--) {
            dbgo(r, how);
            expect(t, "debug.edits.loop.again", dbrun(r), "breakpoint leavefor");
            expect(t, "debug.edits.loop.where", istr(&b, r->p->halt.frames[0].frame.offset),
                   istr(&b, stops[i]));
        }
        plugfree(r->p);
    }
    {
        // A step back to a caller, amid the line after its call, goes on
        // to where that line's statement begins
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "before");
        dbload(r);
        dbedit(r, "after", 9, 9, 0);
        dbedit(r, "after", 11, 11, 1);
        dbtool(r, "after");
        expect(t, "debug.edits.back.stop", dbrun(r), "breakpoint before");
        dbgo(r, GO_INTO);
        dbrun(r);
        dbgo(r, GO_OUT);
        expect(t, "debug.edits.back", dbrun(r), "step after");
        plugfree(r->p);
    }
}

// Stops that no breakpoint makes: asked for while nothing runs, in the
// middle of a call, and while one waits; at the line a call is to run
// to; and at the first line of a plugin that had failed.
static void testdebugpauses(Test *t, Arena *a, Str wasm)
{
    {
        // The next call stops at its first line, whichever it is
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        plugstop(r->p);
        expect(t, "debug.pause.idle", dbrun(r), "");
        expect(t, "debug.pause.next", istr(&b, r->d.stopnext), "1");
        plugsubmit(r->p, PJ_JUDGE, ptjudge(&b, "shell", "{}", "/w"), 0, "s1", 1);
        expect(t, "debug.pause.judge", dbrun(r), "pause judge");
        expect(t, "debug.pause.once", istr(&b, r->d.stopnext), "0");
        dbgo(r, GO_ON);
        expect(t, "debug.pause.on", dbrun(r), "");
        expect(t, "debug.pause.result", istr(&b, r->seen.verdict), "1");
        // A tool's is that of its worker, new for it
        plugstop(r->p);
        dbtool(r, "loop");
        expect(t, "debug.pause.worker", dbrun(r), "pause initialize");
        dbgo(r, GO_ON);
        dbrun(r);
        expect(t, "debug.pause.worker.result", dbresult(r), "1");
        plugfree(r->p);
    }
    {
        // Of two calls that wait, it takes the tool's
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbjudge(r, 1, "\"nap\"");
        dbtool(r, "wait", 2);
        dbrun(r);
        plugstop(r->p);
        expect(t, "debug.pause.which", dbstop(r), "pause wait");
        plugfree(r->p);
    }
    for (i32 k = 0; k < 2; k++) {
        // Taken back while a call, or a new build's start, has begun and
        // is still in code without a line of its own, here all of it
        Arena b   = *a;
        Str   mod = clone(&b, wasm);
        Str   own = "/prospero";
        Str   lib = "/rustc/00";
        for (iz i = 0; i+own.len <= mod.len; i++) {
            if (takehead(cuthead(mod, i), own.len) == own) {
                copybytes(mod.data+i, lib.data, own.len);
            }
        }
        DbRig *r;
        dbload1(&b, &r, mod, {}, {});
        expect(t, "debug.pause.back.none", istr(&b, r->p->places.len + r->p->srcown), "0");
        expect(t, "debug.pause.back.asked", dbcommand(r, "pause"), "");
        if (k) {
            dbbuild(r, "slow");
        } else {
            dbjudge(r, 1, "\"nap\"");
        }
        dbrun(r);
        PlugSlot *s = k ? &r->p->succ->slots[0] : &r->p->slots[0];
        expect(t, "debug.pause.back.steps", istr(&b, s->step.how), istr(&b, (i32)SWASHM_STEP_INTO));
        expect(t, "debug.pause.back", dbcommand(r, "continue"), "");
        expect(t, "debug.pause.back.ends", istr(&b, s->step.how), "0");
        expect(t, "debug.pause.back.next", istr(&b, r->d.stopnext), "0");
        plugfree(r->p);
    }
    {
        // A call running, between its slices; and one that waits, whose
        // wait goes on, and which ends at once if it is to
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbtool(r, "spin");
        for (i32 i = 0; i < 4; i++) {
            plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
        }
        plugstop(r->p);
        Str at = dbstop(r);
        expect(t, "debug.pause.slice", at=="pause spinning" ? Str("pause spin") : at, "pause spin");
        dbgo(r, GO_OUT);
        // Not to the else that ends its caller's arm, but past it
        expect(t, "debug.pause.out", dbrun(r), "step digit");
        dbgo(r, GO_ON);
        dbrun(r);
        expect(t, "debug.pause.spun", dbresult(r), "0");
        for (i32 k = 0; k < 2; k++) {
            r->seen = {&b};
            dbtool(r, "wait");
            dbrun(r);
            expect(t, "debug.wait.due", istr(&b, plugdue(r->p)-r->os->now), istr(&b, 100000));
            plugstop(r->p);
            expect(t, "debug.wait.pause", dbstop(r), "pause wait");
            expect(t, "debug.wait.held", istr(&b, plugdue(r->p)), "-1");
            dbgo(r, k ? GO_END : GO_ON);
            expect(t, "debug.wait.on", dbrun(r), "");
            expect(t, "debug.wait.still", istr(&b, r->seen.n), istr(&b, k));
            r->os->now += PLUG_TICKS;
            dbrun(r);
            expect(t, "debug.wait.result", dbresult(r), k ? Str("it was ended in the debugger") : Str("0"));
        }
        plugfree(r->p);
    }
    {
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "toloop");
        dbtool(r, "loop");
        dbrun(r);
        i32 file = linesource(&r->p->src, DB_SOURCE);
        pluggo(r->p, r->x, GO_LINE, file, dbnumber("less"));
        expect(t, "debug.line", dbrun(r), "line less");
        dbgo(r, GO_ON);
        expect(t, "debug.line.once", dbrun(r), "");  // though it runs again
        // One that the call never comes to leaves no mark behind
        dbtool(r, "loop");
        dbrun(r);
        pluggo(r->p, r->x, GO_LINE, file, dbnumber("twice"));
        expect(t, "debug.line.never", dbrun(r), "");
        dbtool(r, "library");
        expect(t, "debug.line.gone", dbrun(r), "");
        // One at a breakpoint is that; and another file's, of the same
        // number, isn't it
        dbbreak(r, "less");
        dbtool(r, "loop");
        dbrun(r);
        pluggo(r->p, r->x, GO_LINE, file, dbnumber("less"));
        expect(t, "debug.line.break", dbrun(r), "breakpoint less");
        dbunbreak(r);
        dbbreak(r, "toother");
        dbgo(r, GO_ON);
        dbrun(r);
        dbtool(r, "other");
        dbrun(r);
        pluggo(r->p, r->x, GO_LINE, file, dbnumber("odd"));
        expect(t, "debug.line.other", dbrun(r), "");
        plugfree(r->p);
    }
    {
        // Debugging a plugin that had failed: it stops as it begins, and
        // loaded so again, as it begins again
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        r->d.stopnext = r->d.entry = 1;
        dbload(r, "decline");
        expect(t, "debug.entry", dbrun(r), "entry initialize");
        dbbreak(r, "decline");
        dbgo(r, GO_ON);
        expect(t, "debug.entry.on", dbrun(r), "breakpoint decline");
        dbgo(r, GO_OVER);
        expect(t, "debug.entry.over", dbrun(r), "step declined");
        dbgo(r, GO_ON);
        expect(t, "debug.entry.end", dbrun(r), "");
        expect(t, "debug.entry.failed", r->p->problem,
               "its prospero_init declined: as asked");
        expect(t, "debug.entry.state", istr(&b, r->p->state==PLUGIN_FAILED), "1");

        // Another build in its place has the breakpoints too
        dbunbreak(r);
        dbbreak(r, "ready");
        plugunload(r->p, r->x, ptdone, &r->seen);
        dbload(r);
        expect(t, "debug.entry.mended", dbrun(r), "breakpoint ready");
        plugfree(r->p);
    }
    {
        // In a start function; and a pause after it is a pause
        Arena  b = *a;
        DbRig *r = dbrig(&b, dbstarts(&b, wasm));
        r->d.stopnext = r->d.entry = 1;
        dbload(r);
        expect(t, "debug.entry.start", dbrun(r), "entry start");
        dbgo(r, GO_ON);
        dbrun(r);
        plugstop(r->p);
        dbjudge(r);
        expect(t, "debug.entry.pause", dbrun(r), "pause judge");
        plugfree(r->p);
    }
}

// Calls that wait, for a stop, for one another or amid a step: each stops
// in its turn.
static void testdebugwaits(Test *t, Arena *a, Str wasm)
{
    {
        // Tools run one at a time, so the next waits for one that sleeps
        // amid a step; and nothing is due for its deadline, which doesn't
        // count
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "wait");
        dbbreak(r, "toloop");
        dbtool(r, "wait", 1);
        plugsubmit(r->p, PJ_TOOL, pttoolin(&b, "loop", "{}"), os_ticks(r->os) + 5, "s1", 2);
        expect(t, "debug.waits.stop", dbrun(r), "breakpoint wait");
        dbgo(r, GO_OVER);
        expect(t, "debug.waits.step", dbrun(r), "");
        expect(t, "debug.waits.due", istr(&b, plugdue(r->p) - r->os->now), "100000");
        r->os->now += PLUG_TICKS;
        expect(t, "debug.waits.stepped", dbrun(r), "step digit");
        dbgo(r, GO_ON);
        expect(t, "debug.waits.next", dbrun(r), "breakpoint toloop");
        expect(t, "debug.waits.n", istr(&b, r->seen.n), "1");
        plugfree(r->p);
    }
    {
        // So with judgments
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbjudge(r, 1, "\"nap\"");
        dbrun(r);
        plugsubmit(r->p, PJ_JUDGE, ptjudge(&b, "shell", "{}", "/w"), os_ticks(r->os) + 5, "s1", 2);
        dbrun(r);
        expect(t, "debug.waits.judge.due", istr(&b, plugdue(r->p) - r->os->now), "100000");
        r->os->now += PLUG_TICKS;
        dbrun(r);
        expect(t, "debug.waits.judge.n", istr(&b, r->seen.n), "2");
        expect(t, "debug.waits.judge", istr(&b, r->seen.verdict), "1");
        plugfree(r->p);
    }
    {
        // A stop in another call ends a step
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "wait");
        dbbreak(r, "judge");
        dbtool(r, "wait", 1);
        dbrun(r);
        dbgo(r, GO_OVER);
        dbrun(r);
        dbjudge(r, 2);
        expect(t, "debug.waits.other", dbrun(r), "breakpoint judge");
        dbgo(r, GO_ON);
        dbrun(r);
        r->os->now += PLUG_TICKS;
        expect(t, "debug.waits.other.on", dbrun(r), "");
        expect(t, "debug.waits.other.n", istr(&b, r->seen.n), "2");
        plugfree(r->p);
    }
    {
        // Two that come to breakpoints at once: two stops
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "judge");
        dbbreak(r, "toloop");
        dbtool(r, "loop", 1);
        dbjudge(r, 2);
        expect(t, "debug.waits.both", dbrun(r), "breakpoint judge");
        dbgo(r, GO_ON);
        expect(t, "debug.waits.both.then", dbrun(r), "breakpoint toloop");
        dbgo(r, GO_ON);
        expect(t, "debug.waits.both.on", dbrun(r), "");
        expect(t, "debug.waits.both.n", istr(&b, r->seen.n), "2");
        plugfree(r->p);
    }
    {
        // A tool waits for its worker's start, however long that is held
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "ready");
        dbtool(r, "library");
        expect(t, "debug.waits.start", dbrun(r), "breakpoint ready");
        r->os->now += 3600*PLUG_TICKS;
        dbgo(r, GO_ON);
        dbrun(r);
        expect(t, "debug.waits.start.result", dbresult(r), "9");
        plugfree(r->p);
    }
}

// A trap stops at its line with its frames, and then only ends.
static void testdebugtraps(Test *t, Arena *a, Str wasm)
{
    static struct { Str tool; Str at; Str stack; } traps[] = {
        {"trap",    "trap trap",       "prospero_tool:trap"},
        {"libtrap", "trap tolibtrap",  "(fail) < prospero_tool:tolibtrap"},
    };
    for (iz i = 0; i < countof(traps); i++) {
        for (i32 how = GO_ON; how <= GO_END; how++) {
            Arena  b    = *a;
            Str    name = concat(&b, "debug.trap.", traps[i].tool);
            DbRig *r;
            dbload1(&b, &r, wasm, {}, {});
            dbtool(r, traps[i].tool);
            expect(t, name, dbrun(r), traps[i].at);
            expect(t, concat(&b, name, ".stack"), dbstack(r), traps[i].stack);
            PlugSlot *s = plugheld(r->p)->slot;
            expect(t, concat(&b, name, ".why"), {s->why, s->whylen}, "it trapped: unreachable");
            expect(t, concat(&b, name, ".waits"), istr(&b, r->seen.n), "0");
            expect(t, concat(&b, name, ".due"), istr(&b, plugdue(r->p)), "-1");
            pluggo(r->p, r->x, how, 0, dbnumber("done"));
            expect(t, concat(&b, name, ".on"), dbrun(r), "");
            expect(t, concat(&b, name, ".result"), dbresult(r),
                   how==GO_END ? Str("it was ended in the debugger") : Str("it trapped: unreachable"));
            expect(t, concat(&b, name, ".gone"), istr(&b, r->p->slots[1].inst != 0), "0");
            // The next has a new instance
            r->seen = {&b};
            dbtool(r, "library");
            dbrun(r);
            expect(t, concat(&b, name, ".next"), dbresult(r), "9");
            plugfree(r->p);
        }
    }

    // Its reason is its call's own: it comes with the result though another
    // call stops first, whose stop has none, or is asked to
    for (i32 k = 0; k < 2; k++) {
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbtool(r, "trap");
        dbrun(r);
        if (k) {
            dbgo(r, GO_ON);
            plugstop(r->p);
            expect(t, "debug.trap.paused", dbstop(r), "");
            expect(t, "debug.trap.paused.next", istr(&b, r->d.stopnext), "1");
        } else {
            dbbreak(r, "record");
            plugrecord(r->p, EV_TURNEND, DB_TURNEND);
            dbgo(r, GO_ON);
            expect(t, "debug.trap.between", dbrun(r), "breakpoint record");
            expect(t, "debug.trap.between.ended", istr(&b, plugheld(r->p)->slot->ended), "0");
            dbgo(r, GO_ON);
        }
        expect(t, "debug.trap.after", dbrun(r), "");
        expect(t, "debug.trap.after.result", dbresult(r), "it trapped: unreachable");
        plugfree(r->p);
    }

    Arena  b = *a;
    DbRig *r;
    expect(t, "debug.trap.init", dbload1(&b, &r, wasm, "trap", {}), "trap inittrap");
    dbgo(r, GO_ON);
    expect(t, "debug.trap.init.on", dbrun(r), "");
    expect(t, "debug.trap.init.failed", r->p->problem,
           "its prospero_init failed: it trapped: unreachable");
    expect(t, "debug.trap.init.trace", ptlogged(&b, r->p, "  at prospero_init, stops.c:"), "1");
    plugfree(r->p);
}

// What nothing catches is a trap, though line info says nothing of where,
// and neither an exception that is caught nor WASI's exit is a stop.
static void testdebugthrows(Test *t, Arena *a)
{
    {
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, {db_throws, countof(db_throws)}, {}, {});
        expect(t, "debug.throws.load", r->p->problem, "");
        dbjudge(r, 1);
        expect(t, "debug.throws.caught", dbrun(r), "");
        expect(t, "debug.throws.caught.result", istr(&b, r->seen.verdict), "1");
        u8 pad[500];
        for (iz i = 0; i < countof(pad); i++) {
            pad[i] = i && i<countof(pad)-1 ? 'x' : '"';
        }
        dbjudge(r, 2, {pad, countof(pad)});
        expect(t, "debug.throws", dbrun(r), "trap (none)");
        PlugSlot *s = plugheld(r->p)->slot;
        expect(t, "debug.throws.why", {s->why, s->whylen}, "it failed: uncaught exception");
        dbgo(r, GO_ON);
        expect(t, "debug.throws.on", dbrun(r), "");
        expect(t, "debug.throws.result", dbresult(r), "it failed: uncaught exception");
        plugfree(r->p);
    }
    {
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, {pt_testwasi, countof(pt_testwasi)}, {}, {});
        plugsubmit(r->p, PJ_TOOL, pttoolin(&b, "wasi", "{\"mode\":\"exit\"}"), 0, "s1", 1);
        expect(t, "debug.exits", dbrun(r), "");
        expect(t, "debug.exits.result", dbresult(r), "it exited, with code 3 (WASI proc_exit)");
        plugfree(r->p);
    }
}

// A judgment of uncaught.wasm's with an input of a length, to its stop,
// which says why it stopped.
static Str dbuncaught(DbRig *r, i64 serial, iz len)
{
    Str input = {allocbytes(r->a, len), len};
    for (iz i = 0; i < len; i++) {
        input.data[i] = i && i<len-1 ? 'x' : '"';
    }
    dbjudge(r, serial, input);
    Buf b(r->a, 128);
    print(&b, dbrun(r));
    PlugHalt *h = plugheld(r->p);
    print(&b, ": ");
    print(&b, !h ? dbresult(r) : h->slot->ended ? Str{h->slot->why, h->slot->whylen} : "?");
    return finish(&b);
}

// An exception that nothing catches stops its call as it is thrown, but
// ends it only once its object is paid for and made: that is one stop
// all the same, with the reason, though the fuel of a slice runs out in
// between, or there is no room for the object.
static void testdebuguncaught(Test *t, Arena *a)
{
    Arena  b = *a;
    DbRig *r;
    dbload1(&b, &r, {db_uncaught, countof(db_uncaught)}, {}, {});
    expect(t, "debug.uncaught.load", r->p->problem, "");

    // What a call takes by its length, then one that ends just into its
    // second slice: the object is 1 KiB, for 32 of fuel or a little more
    Str const why = "trap (none): it failed: uncaught exception";
    iz  len[]   = {10000, 20000, 0};
    i64 spent[] = {0, 0, 0};
    for (i32 i = 0; i < countof(len); i++) {
        if (i == 2) {
            i64 each = (spent[1] - spent[0]) / (len[1] - len[0]);
            expect(t, "debug.uncaught.each", istr(&b, each>0 && each<32), "1");
            each = each>0 ? each : 1;
            len[i] = len[0] + (iz)((PLUG_SLICE + 32 - spent[0]) / each);
        }
        i64 stops = r->d.stops;
        expect(t, "debug.uncaught.why", dbuncaught(r, i+1, len[i]), why);
        expect(t, "debug.uncaught.stops", istr(&b, r->d.stops - stops), "1");
        PlugHalt *h = plugheld(r->p);
        spent[i] = h ? h->slot->callfuel : 0;
        for (i32 k = 0; k<9 && plugheld(r->p); k++) {
            dbgo(r, GO_ON);
            dbrun(r);
        }
        expect(t, "debug.uncaught.result", dbresult(r), "it failed: uncaught exception");
    }
    expect(t, "debug.uncaught.slice", istr(&b, spent[2]>PLUG_SLICE && spent[2]<=PLUG_SLICE+32),
           "1");

    i64 stops = r->d.stops;
    Str full  = dbuncaught(r, 9, 100);
    expect(t, "debug.uncaught.full", full, "trap (none): it ran out of memory: out of memory");
    expect(t, "debug.uncaught.full.stops", istr(&b, r->d.stops - stops), "1");
    expect(t, "debug.uncaught.full.again", istr(&b, r->p->halt.again), "0");
    dbgo(r, GO_ON);
    expect(t, "debug.uncaught.full.on", dbrun(r), "");
    plugfree(r->p);
}

// End the call, of each kind: what it was for fails at once, and the
// plugin goes on, but where it was starting.
static void testdebugends(Test *t, Arena *a, Str wasm)
{
    static struct { Str line; i32 kind; } calls[] = {
        {"verdict", PJ_JUDGE}, {"encoded", PJ_SEARCHENC}, {"decode", PJ_SEARCHDEC},
        {"one", PJ_TOOL}, {"recorded", 0},
    };
    for (iz i = 0; i < countof(calls); i++) {
        Arena  b    = *a;
        Str    name = concat(&b, "debug.end.", calls[i].line);
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, calls[i].line);
        if (calls[i].kind == PJ_TOOL) {
            dbtool(r, "recurse");
        } else if (calls[i].kind) {
            Str in = calls[i].kind==PJ_JUDGE ? ptjudge(&b, "shell", "{}", "/w") : Str("{}");
            plugsubmit(r->p, calls[i].kind, in, 0, "s1", 1);
        } else {
            plugrecord(r->p, EV_TURNEND, "{\"ev\":\"turn.end\"}");
        }
        expect(t, name, dbrun(r), concat(&b, "breakpoint ", calls[i].line));
        dbgo(r, GO_END);
        expect(t, concat(&b, name, ".on"), dbrun(r), "");
        if (calls[i].kind) {
            expect(t, concat(&b, name, ".n"), istr(&b, r->seen.n), "1");
            expect(t, concat(&b, name, ".result"), dbresult(r), "it was ended in the debugger");
        }
        if (calls[i].kind == PJ_JUDGE) {
            expect(t, concat(&b, name, ".asks"), istr(&b, r->seen.verdict), istr(&b, PLUG_ASK));
        }
        expect(t, concat(&b, name, ".state"), ptstatus(&b, r->p, "/state"), "\"on\"");
        r->seen = {&b};
        dbtool(r, "library", 2);
        dbrun(r);
        expect(t, concat(&b, name, ".next"), dbresult(r), "9");

        // Nor are later ones ended, which take a while
        dbunbreak(r);
        r->seen = {&b};
        dbtool(r, "wait", 3);
        dbjudge(r, 4, "\"nap\"");
        dbrun(r);
        r->os->now += PLUG_TICKS;
        dbrun(r);
        expect(t, concat(&b, name, ".later"), istr(&b, r->seen.n), "2");
        expect(t, concat(&b, name, ".later.why"), r->seen.why, "");
        expect(t, concat(&b, name, ".later.failed"), istr(&b, r->p->toolfailed),
               calls[i].kind==PJ_TOOL ? Str("1") : Str("0"));
        plugfree(r->p);
    }
    {
        // One no longer wanted, as its turn was stopped, holds nothing
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "toloop");
        dbtool(r, "loop", 1);
        expect(t, "debug.forgot", dbrun(r), "breakpoint toloop");
        plugforget(r->p, "s1", 1);
        dbtool(r, "library", 2);  // which begins as that one is over
        expect(t, "debug.forgot.on", dbrun(r), "");
        expect(t, "debug.forgot.next", dbresult(r), "9");
        expect(t, "debug.forgot.n", istr(&b, r->seen.n), "1");
        iz others = 0;  // of its workers, of which a 32-bit build has one
        for (iz i = 2; i < PLUG_SLOTS; i++) {
            others += r->p->slots[i].inst != 0;
        }
        expect(t, "debug.forgot.one", istr(&b, others), "0");

        // Nor does an idle worker, let go: its end stops for nothing
        dbunbreak(r);
        dbbreak(r, "fini");
        plugstop(r->p);
        r->os->now += PLUG_IDLE;
        expect(t, "debug.idle", dbrun(r), "");
        expect(t, "debug.idle.gone", istr(&b, r->p->slots[1].inst != 0), "0");
        expect(t, "debug.idle.next", istr(&b, r->d.stopnext), "1");
        plugfree(r->p);
    }
}

// A call being debugged has no limits, one after debugging has its own
// again, and one that is stopped as debugging ends has them from then.
static void testdebuglimits(Test *t, Arena *a, Str wasm)
{
    Arena  b = *a;
    DbRig *r;
    dbload1(&b, &r, wasm, {}, {});
    dbtool(r, "spin");  // about 40 M of its 10 M
    dbrun(r);
    expect(t, "debug.fuel", dbresult(r), "0");
    expect(t, "debug.fuel.said", istr(&b, ptcount(r->p, "a call spent more than its fuel (10 M), "
           "and goes on, since it is being debugged")), "1");

    // Its time, and that of those behind it: one at a time
    dbbreak(r, "ifrecurse");
    r->seen = {&b};
    dbtool(r, "recurse", 1);
    dbtool(r, "loop", 2);
    plugsubmit(r->p, PJ_JUDGE, ptjudge(&b, "shell", "{}", "/w"),
               os_ticks(r->os) + r->p->conf.timeout, "s1", 3);
    expect(t, "debug.time.stop", dbrun(r), "breakpoint ifrecurse");
    // The judgment, which another instance makes
    expect(t, "debug.time.early", istr(&b, r->seen.n), "1");
    r->os->now += 24*3600*PLUG_TICKS;
    dbgo(r, GO_ON);
    expect(t, "debug.time.next", dbrun(r), "breakpoint ifrecurse");
    expect(t, "debug.time.one", dbstack(r), "prospero_tool:ifrecurse");
    r->os->now += 24*3600*PLUG_TICKS;
    dbgo(r, GO_ON);
    expect(t, "debug.time.on", dbrun(r), "");
    expect(t, "debug.time.n", istr(&b, r->seen.n), "3");
    expect(t, "debug.time.late", istr(&b, r->seen.late), "0");
    expect(t, "debug.time.why", r->seen.why, "");

    // Stopped, with another waiting, as debugging ends
    r->seen = {&b};
    dbtool(r, "spin", 4);
    dbrun(r);
    dbtool(r, "loop", 5);
    r->os->now += 24*3600*PLUG_TICKS;
    dboff(r);
    expect(t, "debug.off", dbrun(r), "");
    expect(t, "debug.off.n", istr(&b, r->seen.n), "2");
    expect(t, "debug.off.failed", istr(&b, r->p->toolfailed), "1");  // not the one that waited
    expect(t, "debug.off.fuel", ptlogged(&b, r->p, "it ran out of fuel (10 M"), "1");
    // None stops now, though it is still the build that could
    r->seen = {&b};
    dbtool(r, "library", 6);
    expect(t, "debug.off.none", dbrun(r), "");
    expect(t, "debug.off.result", dbresult(r), "9");
    plugfree(r->p);

    {
        // As debugging ends, the time and the fuel of each call, running
        // or waiting, begin: not one is late, whatever it had spent
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "spun");
        dbtool(r, "spin", 1);
        expect(t, "debug.ends.stop", dbrun(r), "breakpoint spun");
        dbtool(r, "library", 2);
        dbjudge(r, 3);
        r->os->now += 24*3600*PLUG_TICKS;
        dboff(r);
        expect(t, "debug.ends.time", istr(&b, r->p->slots[1].deadline - r->os->now),
               istr(&b, 60*PLUG_TICKS));
        i32 failed = 0;
        for (i32 i = 0; i < 100; i++) {
            plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
            failed += r->seen.late || r->seen.why.len;
        }
        expect(t, "debug.ends.failed", istr(&b, failed), "0");
        expect(t, "debug.ends.n", istr(&b, r->seen.n), "3");
        plugfree(r->p);
    }
    for (i32 k = 0; k < 2; k++) {
        // A tool call that its worker hasn't begun has a tool's time
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, k ? Str("ready") : Str("record"));
        plugrecord(r->p, EV_TURNEND, DB_TURNEND);
        dbtool(r, "wait");
        expect(t, "debug.ends.begun.stop", dbrun(r), k ? Str("breakpoint ready") : Str("breakpoint record"));
        PlugSlot *s = &r->p->slots[1];
        expect(t, "debug.ends.begun", istr(&b, s->job && s->phase!=PH_JOB), "1");
        r->os->now += 24*3600*PLUG_TICKS;
        dboff(r);
        expect(t, "debug.ends.begun.time", istr(&b, s->job->deadline - r->os->now),
               istr(&b, 60*PLUG_TICKS));
        if (k) {
            expect(t, "debug.ends.init.time", istr(&b, s->deadline - r->os->now),
                   istr(&b, 10*PLUG_TICKS*PLUG_INITTIMES));
        }
        dbrun(r);
        r->os->now += PLUG_TICKS;
        dbrun(r);
        expect(t, "debug.ends.begun.result", dbresult(r), "0");
        plugfree(r->p);
    }
    {
        // Begun again before a plain build is in its place, it has none
        // once more, and each call that spends more than its fuel is told
        // of once
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "tospin");
        dbbreak(r, "spun");
        dbtool(r, "spin", 1);
        dbrun(r);
        dbgo(r, GO_INTO);  // which is over as debugging is
        dboff(r);
        r->d.on = 1;
        plugredebug(r->p);
        r->os->now += 24*3600*PLUG_TICKS;
        expect(t, "debug.again", dbrun(r), "breakpoint spun");
        r->os->now += 24*3600*PLUG_TICKS;
        dbgo(r, GO_ON);
        dbrun(r);
        expect(t, "debug.again.result", dbresult(r), "0");
        expect(t, "debug.again.late", istr(&b, r->seen.late), "0");
        dbunbreak(r);
        dbtool(r, "spin", 2);
        dbrun(r);
        expect(t, "debug.again.said", istr(&b, ptcount(r->p, "a call spent more than its fuel (10 M), "
               "and goes on, since it is being debugged")), "2");
        plugfree(r->p);
    }
    {
        // One that has spent more than its fuel has all of it from then
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbtool(r, "spin");
        PlugSlot *s = &r->p->slots[1];
        for (i32 i = 0; i<1000 && s->spent<=r->p->conf.fuel; i++) {
            plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
        }
        expect(t, "debug.ends.spent", istr(&b, s->spent>r->p->conf.fuel && !r->seen.n), "1");
        dboff(r);
        for (i32 i = 0; i < 5; i++) {
            plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
        }
        expect(t, "debug.ends.anew", istr(&b, r->seen.n), "0");
        plugfree(r->p);
    }
    {
        // But for one cancelled, which has only what is left it to end
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbtool(r, "spin");
        plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
        plugforget(r->p, "s1", 1);
        dboff(r);
        PlugSlot *s = &r->p->slots[1];
        expect(t, "debug.ends.cancelled", istr(&b, s->cancel && s->phase==PH_JOB &&
                                                   s->budget-s->spent<=PLUG_CANCELFUEL), "1");
        plugfree(r->p);
    }
    {
        // Nor is a tool call late whose worker takes longer to begin than
        // it may take, nor anything due but that
        b = *a;
        dbload1(&b, &r, wasm, "slow", {});
        r->os->now += 2*PLUG_TICKS;
        dbrun(r);
        r->p->conf.tooltimeout = PLUG_TICKS;
        dbtool(r, "library");
        dbrun(r);
        r->os->now += 1200000;
        expect(t, "debug.time.slow.begins", istr(&b, r->p->slots[1].phase), istr(&b, PH_INIT));
        expect(t, "debug.time.slow.due", istr(&b, plugdue(r->p) - r->os->now), "300000");
        r->os->now += PLUG_TICKS;
        dbrun(r);
        expect(t, "debug.time.slow", dbresult(r), "9");
        plugfree(r->p);
    }
    {
        // Judgments that wait for one that sleeps
        b = *a;
        dbload1(&b, &r, wasm, {}, {});
        dbjudge(r, 1, "\"nap\"");
        dbjudge(r, 2);
        dbrun(r);
        r->os->now += 3600*PLUG_TICKS;
        dboff(r);
        dbrun(r);
        expect(t, "debug.ends.judge", istr(&b, r->seen.n), "2");
        expect(t, "debug.ends.judge.why", r->seen.why, "");
        expect(t, "debug.ends.judge.failed", istr(&b, r->p->failed), "0");
        plugfree(r->p);
    }
}

// Told of, by loads and by serial, since the last time.
static void dbnews(DbRig *r, Buf *b, PlugDebug *last)
{
    print(b, r->d.loads - last->loads);
    putbyte(b, '/');
    print(b, r->d.serial - last->serial);
    putbyte(b, ' ');
    *last = r->d;
}

// A new build takes over once the call being debugged has ended, itself
// debugged, its breakpoints in place; and debugging begins and ends so.
static void testdebugbuilds(Test *t, Arena *a, Str wasm)
{
    {
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "less");
        dbtool(r, "loop", 1);
        dbtool(r, "library", 2);
        expect(t, "debug.build.stop", dbrun(r), "breakpoint less");
        Plugin  *was = r->p;
        PlugConf c   = dbconf(r, {});
        plugtry(r->p, r->x, &c);
        expect(t, "debug.build.due", concat(&b, istr(&b, plugdue(r->p)), istr(&b, plugsuccdue(r->p))),
               "-1-1");
        dbgo(r, GO_ON);
        expect(t, "debug.build.again", dbrun(r), "breakpoint less");
        expect(t, "debug.build.waits", istr(&b, r->p==was && was->succ), "1");
        dbgo(r, GO_ON);
        dbrun(r);
        dbgo(r, GO_ON);
        expect(t, "debug.build.on", dbrun(r), "");
        expect(t, "debug.build.over", istr(&b, r->p!=was && !r->p->succ), "1");
        expect(t, "debug.build.n", istr(&b, r->seen.n), "2");  // the call begun before, whole
        expect(t, "debug.build.result", dbresult(r), "9");     // and the one that waited
        expect(t, "debug.build.tooled", istr(&b, r->p->tooled), "2");
        expect(t, "debug.build.toolfailed", istr(&b, r->p->toolfailed), "0");
        dbtool(r, "loop", 3);
        expect(t, "debug.build.breaks", dbrun(r), "breakpoint less");

        // Its own stop holds the build that goes on until it is ready
        dbbreak(r, "ready");
        dbgo(r, GO_END);
        expect(t, "debug.build.ended", dbrun(r), "");
        plugtry(r->p, r->x, &c);
        expect(t, "debug.build.init", dbrun(r), "breakpoint ready");
        expect(t, "debug.build.init.whose", istr(&b, plugheld(r->p)->slot->p==r->p->succ), "1");
        r->seen = {&b};
        plugsubmit(r->p, PJ_JUDGE, ptjudge(&b, "shell", "{}", "/w"),
                   os_ticks(r->os) + PLUG_TICKS, "s1", 4);
        r->os->now += 3600*PLUG_TICKS;
        expect(t, "debug.build.init.held", dbrun(r), "breakpoint ready");
        expect(t, "debug.build.init.none", istr(&b, r->seen.n), "0");

        // Another build instead: that stop goes with the one it was in
        was = r->p;
        plugtry(r->p, r->x, &c);
        expect(t, "debug.build.gone", dbrun(r), "breakpoint ready");
        dbgo(r, GO_ON);
        dbrun(r);
        expect(t, "debug.build.judged", istr(&b, r->seen.verdict), "1");
        expect(t, "debug.build.second", istr(&b, r->p!=was), "1");

        // One that declines is let go, and the last one goes on, debugged
        r->p->problem = {};
        PlugConf d = dbconf(r, "decline");
        plugtry(r->p, r->x, &d);
        dbrun(r);
        expect(t, "debug.build.declined", r->p->problem, "the new module doesn't load: its "
               "prospero_init declined: as asked; still running the previous one");
        dbtool(r, "loop", 5);
        expect(t, "debug.build.stays", dbrun(r), "breakpoint ready");
        dbgo(r, GO_ON);
        expect(t, "debug.build.stays.on", dbrun(r), "breakpoint less");

        // Unloaded amid a stop, its call fails, and nothing is left
        r->seen = {&b};
        plugunload(r->p, r->x, ptdone, &r->seen);
        expect(t, "debug.unload", dbresult(r), "the plugin was unloaded");
        expect(t, "debug.unload.free", istr(&b, plugheld(r->p) != 0), "0");
        expect(t, "debug.unload.due", istr(&b, plugdue(r->p)), "-1");
        plugfree(r->p);
    }
    {
        // From a plain build, amid a call of it, and back to one
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        r->d.on = 0;
        dbbreak(r, "less");
        dbload(r);
        dbtool(r, "wait", 1);
        expect(t, "debug.begin.plain", dbrun(r), "");
        r->d.on = 1;
        PlugConf c   = dbconf(r, {});
        Plugin  *was = r->p;
        plugtry(r->p, r->x, &c);
        expect(t, "debug.begin.waits", dbrun(r), "");
        expect(t, "debug.begin.still", istr(&b, r->p==was), "1");
        r->os->now += PLUG_TICKS;
        dbrun(r);
        expect(t, "debug.begin.over", istr(&b, r->p!=was), "1");
        expect(t, "debug.begin.result", dbresult(r), "0");
        dbtool(r, "loop", 2);
        expect(t, "debug.begin.stops", dbrun(r), "breakpoint less");

        r->d.on = 0;
        plugundebug(r->p, os_ticks(r->os));
        c   = dbconf(r, {});
        was = r->p;
        plugtry(r->p, r->x, &c);
        expect(t, "debug.finish.on", dbrun(r), "");
        expect(t, "debug.finish.result", dbresult(r), "1");
        expect(t, "debug.finish.over", istr(&b, r->p!=was && !r->p->conf.debug), "1");
        expect(t, "debug.finish.nohook", istr(&b, r->p->places.len), "0");
        plugfree(r->p);
    }

    static struct { Str name; b32 from; b32 to; } pairs[] = {
        {"begins", 0, 1}, {"ends", 1, 0}, {"goes on", 1, 1},
    };
    for (iz i = 0; i < countof(pairs); i++) {
        // A build that is ready waits for the call that runs, with nothing
        // due, and is the one to take a call that comes meanwhile
        Arena  b    = *a;
        Str    name = concat(&b, "debug.next, ", pairs[i].name);
        DbRig *r    = dbrig(&b, wasm);
        r->d.on = pairs[i].from;
        dbbreak(r, "toloop");
        dbload(r);
        dbtool(r, "wait", 1);
        dbrun(r);
        if (pairs[i].to) {
            r->d.on = 1;
        } else {
            dboff(r);
        }
        Plugin *was = r->p;
        dbbuild(r);
        dbrun(r);
        expect(t, concat(&b, name, ".ready"),
               istr(&b, r->p==was && was->succ && was->succ->slots[0].ready), "1");
        expect(t, concat(&b, name, ".due"), istr(&b, plugsuccdue(r->p)), "-1");
        dbtool(r, "loop", 2);
        expect(t, concat(&b, name, ".waits"), dbrun(r), "");
        expect(t, concat(&b, name, ".none"), istr(&b, r->seen.n), "0");
        r->os->now += PLUG_TICKS;
        expect(t, name, dbrun(r), pairs[i].to ? Str("breakpoint toloop") : Str(""));
        expect(t, concat(&b, name, ".n"), istr(&b, r->seen.n), pairs[i].to ? Str("1") : Str("2"));
        expect(t, concat(&b, name, ".over"), istr(&b, r->p!=was && !r->p->succ), "1");
        plugfree(r->p);
    }
    {
        // Until one for debugging is there, a plain build can't be paused,
        // nor does a stop in the next one hold it
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        r->d.on = 0;
        dbbreak(r, "ready");
        dbload(r);
        dbrun(r);
        r->d.on = 1;
        expect(t, "debug.plain.pause", dbcommand(r, "pause"),
               "the build that runs isn't one for debugging");
        dbbuild(r);
        dbrun(r);
        PlugHalt *h = &r->p->succ->halt;
        expect(t, "debug.plain.stop", istr(&b, h->slot && h->kind==HALT_BREAK), "1");
        dbjudge(r);
        dbrun(r);
        expect(t, "debug.plain.judged", istr(&b, r->seen.verdict), "1");
        expect(t, "debug.plain.next", istr(&b, r->d.stopnext), "0");
        plugfree(r->p);
    }
    {
        // The next one, for debugging, is what debugging shows meanwhile,
        // and what a pause stops
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        r->d.on = 0;
        dbload(r);
        dbrun(r);
        r->d.on = 1;
        dbbuild(r, "slow");
        dbrun(r);
        PlugHalt *h = &r->p->succ->halt;
        expect(t, "debug.plain.shown", istr(&b, debugbuild(r->p)==r->p->succ), "1");
        expect(t, "debug.plain.asleep", istr(&b, h->slot != 0), "0");
        expect(t, "debug.plain.pauses", dbcommand(r, "pause"), "");
        expect(t, "debug.plain.paused", istr(&b, h->slot && h->kind==HALT_PAUSE), "1");
        plugfree(r->p);
    }
    {
        // Debugging ends for the next one too, stopped as it loads
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "ready");
        dbbuild(r);
        dbrun(r);
        Plugin *next = r->p->succ;
        expect(t, "debug.ends.next.stop", istr(&b, next && next->halt.slot), "1");
        dboff(r);
        expect(t, "debug.ends.next", dbrun(r), "");
        expect(t, "debug.ends.next.over", istr(&b, r->p==next), "1");
        plugfree(r->p);
    }
    {
        // One that failed has its breakpoints where they were as it loads
        // again, in its place
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "judge");
        dbload(r, "decline");
        dbrun(r);
        expect(t, "debug.failed", istr(&b, r->p->state==PLUGIN_FAILED), "1");
        dbload(r);
        dbrun(r);
        dbjudge(r);
        expect(t, "debug.failed.again", dbrun(r), "breakpoint judge");
        plugfree(r->p);
    }
    {
        // One plain build takes another's place at once
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        r->d.on = 0;
        dbload(r);
        dbtool(r, "wait");
        dbrun(r);
        Plugin *was = r->p;
        dbbuild(r);
        dbrun(r);
        expect(t, "debug.plain.over", istr(&b, r->p!=was && !r->p->succ), "1");
        expect(t, "debug.plain.result", dbresult(r), "the plugin was reloaded while the call ran");
        plugfree(r->p);
    }
    {
        // A stop in the next build ends a step in this one
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "wait");
        dbtool(r, "wait");
        dbrun(r);
        dbgo(r, GO_OVER);
        dbrun(r);
        dbbreak(r, "ready");
        dbbuild(r);
        expect(t, "debug.next.stop", dbrun(r), "breakpoint ready");
        dbgo(r, GO_ON);
        dbrun(r);
        r->os->now += PLUG_TICKS;
        expect(t, "debug.next.on", dbrun(r), "");
        expect(t, "debug.next.result", dbresult(r), "0");
        plugfree(r->p);
    }
    {
        // Windows are told as a build loads, as it is ready or fails, as
        // it is let go, and as it takes another's place
        Arena     b    = *a;
        DbRig    *r    = dbrig(&b, wasm);
        PlugDebug last = r->d;
        Buf       got(&b, 128);
        dbload(r);
        dbnews(r, &got, &last);
        dbrun(r);
        dbnews(r, &got, &last);
        dbbuild(r, "decline");
        dbnews(r, &got, &last);
        dbrun(r);
        dbnews(r, &got, &last);
        dbbuild(r);
        dbnews(r, &got, &last);
        dbrun(r);
        dbnews(r, &got, &last);
        plugfree(r->p);
        expect(t, "debug.news", finish(&got), "1/1 1/1 1/1 2/2 1/1 2/2 ");
    }
    {
        // And of each stop, as a call goes on from it, and of what else a
        // window shows
        Arena  b    = *a;
        i64    last = 0;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbtold(r, &last);
        plugstop(r->p);
        expect(t, "debug.told.pause", dbtold(r, &last), "told");
        dbcommand(r, "continue");
        expect(t, "debug.told.unpause", dbtold(r, &last), "told");
        dbcommand(r, "continue");
        expect(t, "debug.told.nothing", dbtold(r, &last), "not told");
        dbbreak(r, "ifnap");
        expect(t, "debug.told.break", dbtold(r, &last), "told");
        dbjudge(r);
        dbrun(r);
        expect(t, "debug.told.stop", dbtold(r, &last), "told");
        dbgo(r, GO_ON);
        expect(t, "debug.told.on", dbtold(r, &last), "told");
        dbrun(r);
        expect(t, "debug.told.over", dbtold(r, &last), "not told");
        dboff(r);
        expect(t, "debug.told.off", dbtold(r, &last), "told");
        plugfree(r->p);
    }
    {
        // Breakpoints stay where they are in the build that runs while the
        // next is of an edited source; else they move as they are moved
        Arena  b = *a;
        DbRig *r;
        dbload1(&b, &r, wasm, {}, {});
        dbbreak(r, "less");
        dbtool(r, "loop");
        dbrun(r);
        dbbuild(r);
        r->d.breaks[0].line = dbnumber("turned");  // as dbgfollowed does
        r->d.changes++;
        plugpoints(r->p);
        plugpoints(r->p->succ);
        expect(t, "debug.points.stays", dbmark(dbline(r->p->points[0].line)), "less");
        expect(t, "debug.points.next", dbmark(dbline(r->p->succ->points[0].line)), "turned");
        dbunbreak(r);
        dbgo(r, GO_ON);
        dbrun(r);
        dbbreak(r, "less");
        plugpoints(r->p);
        r->d.breaks[0].line = dbnumber("turned");
        r->d.breaks[0].text = "total += n;";
        r->d.changes++;
        plugpoints(r->p);
        expect(t, "debug.points.moves", dbmark(dbline(r->p->points[0].line)), "turned");
        plugfree(r->p);
    }
    {
        // For one whose module is on its way from another computer, no
        // call is late
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        plugfree(r->p);
        ptdebug = 1;
        r->p = ptgift(r->os, r->x, wasm, "{}", 1);
        ptdebug = 0;
        r->p->dbg = &r->d;
        r->p->fs  = &r->fs;
        r->p->net = &r->net;
        dbbreak(r, "judge");
        dbjudge(r);
        r->os->now += 3600*PLUG_TICKS;
        expect(t, "debug.fetching.due", istr(&b, plugdue(r->p)), "-1");
        plugstep(r->p, r->x, os_ticks(r->os), ptdone, &r->seen);
        expect(t, "debug.fetching.waits", istr(&b, r->seen.n), "0");
        os_write(r->os, r->x, "/p/d/x.wasm", wasm);
        plugfetched(r->p, r->x, ptdone, &r->seen);
        expect(t, "debug.fetching", dbrun(r), "breakpoint judge");
        plugfree(r->p);
    }
}

static Str wasmwith(Arena *a, Str manifest, b32 typesec);  // config_test.cpp's

// A module that is mostly its manifest has room for it as it loads, with
// its thousands of names, though what debug info has gets less.
static void testdebugmanifest(Test *t, Arena *a)
{
    Buf b(a, 64 << 10);
    print(&b, "{\"tool_calls\": [\"a\"");
    for (i32 i = 0; i < 1<<13; i++) {
        print(&b, ",\"b\"");
    }
    print(&b, "]}");
    for (b32 on = 0; on < 2; on++) {
        Arena  c = *a;
        DbRig *r = dbrig(&c, wasmwith(&c, finish(&b), 1));
        r->d.on = on;
        dbload(r);
        expect(t, on ? Str("debug.manifest.on") : Str("debug.manifest"), istr(&c, r->p->tools.len),
               "8193");
        plugfree(r->p);
    }
}

// A breakpoint is where its line is after an edit, by its text, if the
// file is here to read: as a build loads, which waits for that, though
// not for long.
static void testdebugfollow(Test *t, Arena *a, Str wasm)
{
    static struct { Str file; i32 line; Str text; i32 want; } moves[] = {
        {"a\nb\nc\n",             2, "b", 2},
        {"new\na\n  b\nc\n",       2, "b", 3},
        {"b\na\nx\nb\nc",         3, "b", 4},
        {"b\nx\nb\n",             2, "b", 1},   // as near on either side: the first
        {"a\nb",                  9, "b", 2},
        {"a\nc\n",                2, "b", 0},
        {"a\n\nc\n",              2, "",  0},
        {"",                      1, "b", 0},
        {"a\r\nb\r\n",            1, "b", 2},
        {"bb\nab\n b\t\n",        1, "b", 3},
        {"b\na\na\na\nx\na\nb\n", 5, "b", 7},   // nearer than the one before
        // In windows-1252, which Files decodes, or not quite UTF-8
        {"new\r\nn++; // Z\xe4hl\r\n",        1, "n++; // Z\xc3\xa4hl", 2},
        {"new\nn++; // \xe4\xf6\n",            1, "n++; // \xc3\xa4\xc3\xb6", 2},
        {"\xc3\xa4\n\xe4 \xff\n",             1, "\xc3\xa4 \xef\xbf\xbd", 2},
        {"\xe4\n\xc3\xb6\n\xc3\xa4\n",        1, "\xc3\xa4", 3},  // the same first
        {"n++; // Zahl\nn++; // Z\xe4h\n",     1, "n++; // Z\xc3\xa4hl", 0},
        {"n++; // Z\xe4hler\n",                1, "n++; // Z\xc3\xa4hl", 0},
        {"a\ncase '\xc3\xa8': n++;\n",          1, "case '\xc3\xa9': n++;", 0},  // UTF-8
    };
    for (iz i = 0; i < countof(moves); i++) {
        i32 got = dbgfollow(moves[i].file, moves[i].line, moves[i].text);
        expect(t, concat(a, "debug.follow.", istr(a, i)), istr(a, got), istr(a, moves[i].want));
    }

    // A long line by its beginning, all that a breakpoint keeps
    Str big = {};
    for (i32 i = 0; i < DBG_TEXT/4; i++) {
        big = concat(a, big, i==DBG_TEXT/8 ? Str("a  b") : Str("ab c"));
    }
    Str lines = concat(a, concat(a, concat(a, "x\n  ", big), " d\n"), "y\n");
    Str kept  = dbgtext(concat(a, concat(a, "  ", big), " d"));
    expect(t, "debug.follow.kept", kept, big);
    expect(t, "debug.follow.long", istr(a, dbgfollow(lines, 9, kept)), "2");
    expect(t, "debug.follow.cut", dbgtext(concat(a, concat(a, takehead(big, DBG_TEXT-2), "  "), "z")),
           takehead(big, DBG_TEXT-2));
    Str most = concat(a, takehead(big, DBG_TEXT-2), "z");  // and half a character
    expect(t, "debug.follow.whole", dbgtext(concat(a, most, "\xc3\xa9")), most);

    Str ansi = concat(a, concat(a, "x\n\xe4", big), "\n");
    kept = dbgtext(concat(a, "\xc3\xa4", big));
    expect(t, "debug.follow.ansi", istr(a, dbgfollow(ansi, 9, kept)), "2");
    Str gap = {};
    for (i32 i = 0; i < DBG_TEXT/8; i++) {
        gap = concat(a, gap, " ");
    }
    Str head = takehead(big, DBG_TEXT-10);  // cut in the space, which goes too
    ansi = concat(a, concat(a, concat(a, "x\n\xe4", head), gap), "\\\n");
    kept = dbgtext(concat(a, concat(a, concat(a, "\xc3\xa4", head), gap), "\\"));
    expect(t, "debug.follow.gap", istr(a, dbgfollow(ansi, 9, kept)), "2");

    // One that moves is told of, and heeded by the builds
    DbgBreak  one   = {1, "/x.c", "/x.c", "b", 2, 0};
    PlugDebug d     = {};
    static Str texts[] = {"new\na\nb\n", "new\na\nb\n", "b\n"};
    d.breaks = {&one, 1, 1};
    for (iz i = 0; i < countof(texts); i++) {
        dbgfollowed(&d, i<2 ? Str("/x.c") : Str("/y.c"), texts[i]);
        expect(t, concat(a, "debug.follow.told.", istr(a, i)),
               concat(a, istr(a, one.line), concat(a, istr(a, d.changes), istr(a, d.serial))), "311");
    }

    // Those of the file, but not from what was read of one too long for
    // it, as past that there may be a nearer one
    Str text = {db_source, countof(db_source)};
    {
        Arena  b    = *a;
        DbRig *r    = dbrig(&b, wasm);
        Str    path = ptpath(&b, "/src/stops.c");
        os_mkdirs(r->os, r->x, ptpath(&b, "/src"));
        os_write(r->os, r->x, path, concat(&b, "// Two\n// more\n", text));
        dbbreak(r, "less");
        r->d.breaks[0].file = path;
        dbbreak(r, "twice");  // known by its line info's name alone
        dbbreak(r, "more");
        r->d.breaks[2].file = path;
        dbload(r);
        expect(t, "debug.followed.this",  istr(&b, r->d.breaks[0].line - dbnumber("less")), "2");
        expect(t, "debug.followed.that",  istr(&b, r->d.breaks[1].line - dbnumber("twice")), "0");
        expect(t, "debug.followed.third", istr(&b, r->d.breaks[2].line - dbnumber("more")), "2");
        expect(t, "debug.followed.where", r->d.breaks[0].file, path);
        // It was read once, for all of them, and not to be waited for long
        expect(t, "debug.followed.once", istr(&b, r->fs.serial), "1");
        expect(t, "debug.followed.until", istr(&b, r->d.readby - r->os->now), istr(&b, DBG_WAIT));
        // Where it can't be, none is waited for
        r->fs.pool->quit = 1;
        plugfollow(r->p, r->x);
        expect(t, "debug.followed.not", istr(&b, r->d.reads), "0");
        r->fs.pool->quit = 0;
        plugfree(r->p);
    }
    for (i32 late = 0; late < 2; late++) {
        Arena  b    = *a;
        DbRig *r    = dbrig(&b, wasm);
        Str    path = ptpath(&b, "/src/stops.c");
        os_mkdirs(r->os, r->x, ptpath(&b, "/src"));
        os_write(r->os, r->x, path, concat(&b, "// Two\n// more\n", text));
        dbbreak(r, "less");
        r->d.breaks[0].file = path;
        i32 line = r->d.breaks[0].line;
        dbload(r);
        expect(t, "debug.followed", istr(&b, r->d.breaks[0].line - line), "2");
        expect(t, "debug.followed.read", istr(&b, r->d.reads), "0");
        if (late) {
            r->d.reads  = 1;  // as if that took long
            r->d.readby = r->os->now + DBG_WAIT;
        }
        expect(t, "debug.followed.waits", istr(&b, plugdue(r->p)),
               late ? istr(&b, r->os->now + DBG_WAIT) : Str("0"));
        dbrun(r);
        if (late) {
            // A tool call has an instance of its own, which need not wait
            dbtool(r, "library");
            expect(t, "debug.followed.tool", istr(&b, plugdue(r->p)), "0");
            dbrun(r);
            expect(t, "debug.followed.tool.result", dbresult(r), "9");
        }
        expect(t, "debug.followed.ready", istr(&b, r->p->slots[0].ready), late ? Str("0") : Str("1"));
        r->os->now += DBG_WAIT;
        dbrun(r);
        expect(t, "debug.followed.begins", istr(&b, r->p->slots[0].ready), "1");

        // The files of one delivered are on another computer
        r->d.breaks[0].line = line;
        r->p->conf.sha      = "0";
        plugfollow(r->p, r->x);
        expect(t, "debug.followed.delivered", istr(&b, r->d.breaks[0].line - line), "0");
        plugfree(r->p);
    }
}

// A tool's call that waits for an answer from the network, for 5 seconds
// at most, which doesn't come.
static DbRig *dbfetch(Arena *a)
{
    DbRig *r = dbrig(a, {pt_testtool, countof(pt_testtool)});
    Str    hosts[] = {"api.example.com"};
    PlugConf c = dbconf(r, {});
    c.hosts = {hosts, 1, 1};
    plugconfigure(r->p, r->x, &c);
    plugload(r->p, r->x);
    vroute(r->os, "https://api.example.com/a", 200, "", "here");
    r->far = 1;
    plugsubmit(r->p, PJ_TOOL, pttoolin(a, "tt_fetch",
               "{\"url\":\"https://api.example.com/a\",\"timeout\":5000}"), 0, "s1", 1);
    dbrun(r);
    return r;
}

// The time that a stop takes is none of a request's.
static void testdebughttp(Test *t, Arena *a, Str wasm)
{
    for (i32 k = 0; k < 2; k++) {
        // Nor is that for which the user is asked, whichever ends first
        Arena     b = *a;
        DbRig    *r = dbfetch(&b);
        PlugSlot *s = &r->p->slots[1];
        r->os->now += PLUG_TICKS;
        plugpause(s, r->os->now);
        r->os->now += 7*PLUG_TICKS;
        plugstop(r->p);
        r->os->now += 11*PLUG_TICKS;
        if (k) {
            plugunpause(s, r->os->now);
            r->os->now += 13*PLUG_TICKS;
            dbgo(r, GO_ON);
        } else {
            dbgo(r, GO_ON);
            r->os->now += 13*PLUG_TICKS;
            plugunpause(s, r->os->now);
        }
        expect(t, k ? Str("debug.http.asked.first") : Str("debug.http.asked.last"),
               istr(&b, s->http[0].deadline - r->os->now), "4000000");
        plugfree(r->p);
    }
    for (i32 k = 0; k < 2; k++) {
        // Nor that of a stop in the next build, if that holds this one,
        // which a plain one isn't
        Arena  b = *a;
        DbRig *r = dbfetch(&b);
        os_write(r->os, r->x, "/p/x.wasm", wasm);
        dbbreak(r, "ready");
        dbbuild(r);
        dbrun(r);
        PlugHalt *h = &r->p->succ->halt;
        expect(t, "debug.http.next", istr(&b, h->slot && h->kind==HALT_BREAK), "1");
        r->p->conf.debug = !k;
        r->os->now += 3*PLUG_TICKS;
        pluggo(r->p->succ, r->x, GO_ON);
        expect(t, k ? Str("debug.http.plain.left") : Str("debug.http.next.left"),
               istr(&b, r->p->slots[1].http[0].deadline - r->os->now), k ? Str("2000000") : Str("5000000"));
        plugfree(r->p);
    }

    Arena  b = *a;
    DbRig *r = dbfetch(&b);
    expect(t, "debug.http.none", dbresult(r), "(none)");
    expect(t, "debug.http.due", istr(&b, plugdue(r->p) - r->os->now), "5000000");
    r->os->now += PLUG_TICKS;
    plugstop(r->p);
    expect(t, "debug.http.stop", istr(&b, plugheld(r->p)->kind==HALT_PAUSE), "1");
    r->os->now += 3600*PLUG_TICKS;
    dbgo(r, GO_ON);
    dbrun(r);
    expect(t, "debug.http.left", istr(&b, plugdue(r->p) - r->os->now), "4000000");
    r->far = 0;
    dbrun(r);
    Str body = r->seen.body;
    expect(t, "debug.http.result", takehead(body, 3), "200");
    plugfree(r->p);
}

// Nor is it a wait's for a connection, whose own limit moves with it; one
// that has none gets none.
static void testdebugconns(Test *t, Arena *a)
{
    Str calls[] = {"read 3 9 5000", "read 3 9 -1"};
    for (iz i = 0; i < countof(calls); i++) {
        Arena  b    = *a;
        DbRig *r    = dbrig(&b, ptnetmod);
        Str    args = concat(&b, concat(&b, "{\"text\":\"open mail.test 143 0;", calls[i]), "\"}");
        dbload(r);
        r->far = 1;
        plugsubmit(r->p, PJ_TOOL, pttoolin(&b, "tn_do", args), 0, "s1", 1);
        dbrun(r);
        plugnetrecord(r->p, r->x, NET_UP, r->os->net->id, {});
        dbrun(r);
        r->os->now += PLUG_TICKS;
        plugstop(r->p);
        expect(t, "debug.net.stop", istr(&b, plugheld(r->p)->kind==HALT_PAUSE), "1");
        r->os->now += 3600*PLUG_TICKS;
        dbrun(r);
        dbgo(r, GO_ON);
        dbrun(r);
        PlugSlot *s = &r->p->slots[1];
        expect(t, "debug.net.waits", plugwaits(s), "connection");
        expect(t, "debug.net.left", istr(&b, s->wait.until ? s->wait.until - r->os->now : 0),
               i ? Str("0") : Str("4000000"));
        plugnetrecord(r->p, r->x, NET_DATA, r->os->net->id, "here");
        dbrun(r);
        expect(t, "debug.net.reply", r->seen.reply, "open 3\nread 4: here");
        plugfree(r->p);
    }

    // Nor a poll's of one and two clocks, of which the first alone is due
    Arena  b = *a;
    DbRig *r = dbrig(&b, {pt_testfiles, countof(pt_testfiles)});
    dbload(r);
    r->far = 1;
    plugsubmit(r->p, PJ_TOOL,
               pttoolin(&b, "tf_do", "{\"text\":\"net 143 0;polls r5 m5000 m9000\"}"), 0, "s1", 1);
    dbrun(r);
    plugnetrecord(r->p, r->x, NET_UP, r->os->net->id, {});
    dbrun(r);
    r->os->now += PLUG_TICKS;
    plugstop(r->p);
    r->os->now += 3600*PLUG_TICKS;
    dbrun(r);
    dbgo(r, GO_ON);
    dbrun(r);
    PlugSlot *s = &r->p->slots[1];
    expect(t, "debug.poll.left", istr(&b, s->wait.until - r->os->now), "4000000");
    r->os->now = s->wait.until;
    dbrun(r);
    expect(t, "debug.poll.reply", r->seen.reply, "net 0 5\npolls 0 m5000=0/0/0");
    plugfree(r->p);
}

// A file worker's call, to run on this thread, with so much memory.
static FsCall *dbworker(Arena *a, Os *os, iz mem)
{
    FsCall *c = alloc<FsCall>(a);
    FsEnv  *v = alloc<FsEnv>(a);
    v->os  = os;
    c->os  = os;
    c->ctx = v;
    c->mem = alloc<Arena>(a);
    c->w   = &fsnew(os, a, 0, 0, 0, 0)->workers[0];
    *c->mem = carve(a, mem);
    return c;
}

static Json *dbjson(Arena *a, Str text)
{
    return jsonparse(a, text).root;
}

// Where a plugin's source is on this computer, and whether the file that
// a window shows is one: at its path, or for a plugin built elsewhere by
// a trailing part of it, below the session's folder.
static void testdebugsources(Test *t, Arena *a)
{
    static Str files[] = {
        "/w/tests/plugins/stops.c", "/w/tests/plugins/other.c", "/w/stops.c", "/w/far/x.c",
        "/here/a.c",
    };
    Os *os = newos(a, 1<<20);
    for (iz i = 0; i < countof(files); i++) {
        Str path = ptpath(a, files[i]);
        os_write(os, *a, path, "x");
    }
    vlink(os, ptpath(a, "/w/far"), "//box/share");
    vlink(os, ptpath(a, "/link"), ptpath(a, "/w"));

    static struct { Str source; Str beside; Str cwd; Str want; } finds[] = {
        {"/here/a.c",               "[]",                          "/w", "/here/a.c"},
        {"/p/tests/plugins/stops.c", "[]",                         "/w", "/w/tests/plugins/stops.c"},
        {"/p/tests/plugins/stops.c", "[\"other.c\"]",              "/w", "/w/tests/plugins/stops.c"},
        {"/p/tests/plugins/stops.c", "[\"other.c\", \"gone.c\"]",  "/w", ""},
        {"/p/plugins/stops.c",      "[]",                          "/w", "/w/stops.c"},
        {"/p/plugins/stops.c",      "[\"other.c\"]",               "/w", ""},
        {"/p/plugins/stops.c",      "[]",                          "",   ""},
        {"/p/none.c",               "[]",                          "/w", ""},
        {"//box/share/none.c",      "[]",                          "/w", ""},
        {"/p/far/x.c",              "[]",                          "/w", ""},  // past a link to it
    };
    FsCall *c = dbworker(a, os, 1<<20);
    for (iz i = 0; i < countof(finds); i++) {
        Arena b      = *a;
        Str   source = startswith(finds[i].source, "//") ? finds[i].source : ptpath(&b, finds[i].source);
        Str   got    = debuglocate(c, &b, source, dbjson(&b, finds[i].beside),
                                   finds[i].cwd.len ? ptpath(&b, finds[i].cwd) : Str{});
        expect(t, concat(&b, "debug.locate.", istr(&b, i)), got,
               finds[i].want.len ? ptpath(&b, finds[i].want) : Str{});
    }
    // What the file system hangs on is what was looked for, not the folder
    expect(t, "debug.locate.given",
           istr(a, c->w->given.len && !fsunder(c->w->given, 0, ptpath(a, "/w/stops.c"), HOST_WINDOWS)),
           "1");

    static struct { Str name; Str path; Str near; Str source; Str want; } shown[] = {
        {"elsewhere",       "/w/tests/plugins/stops.c",    "/gone.c",   "/p/tests/plugins/stops.c", "ab"},
        {"another's",       "/w/stops.c",                  "/gone.c",   "/p/tests/plugins/stops.c", "a"},
        {"by a link",       "/link/tests/plugins/stops.c", "/gone.c",   "/p/tests/plugins/stops.c", "ab"},
        {"at its path",     "/here/a.c",                   "/here/a.c", "/here/a.c",                "ab"},
        {"built here",      "/w/stops.c",                  "/here/a.c", "/p/stops.c",               "a"},
        {"not there",       "/w/none.c",                   "/gone.c",   "/p/none.c",                "a"},
    };
    for (iz i = 0; i < countof(shown); i++) {
        Arena   b = *a;
        Buf     q(&b, 1<<10);
        JsonOut w = {&q};
        putobject(&w);
        putstrkey(&w, "path", ptpath(&b, shown[i].path));
        putstrkey(&w, "cwd", ptpath(&b, "/w"));
        putintkey(&w, "loads", 7);
        putkey(&w, "found");
        putarray(&w);
        putstr(&w, "{\"name\":\"a\"}");
        putend(&w);
        putkey(&w, "maybe");
        putarray(&w);
        putobject(&w);
        putkey(&w, "near");
        putarray(&w);
        putstr(&w, ptpath(&b, shown[i].near));
        putend(&w);
        putkey(&w, "sources");
        putarray(&w);
        putobject(&w);
        putstrkey(&w, "source", ptpath(&b, shown[i].source));
        putstrkey(&w, "text", "{\"name\":\"b\"}");
        putend(&w);
        putend(&w);
        putend(&w);
        putend(&w);
        putend(&w);
        c->id  = 5;
        c->arg = finish(&q);
        Json *r   = dbjson(&b, fsdofind(c, dbjson(&b, c->arg)));
        Str   got = {};
        for (Json *x = jsonget(r, "plugins")->child; x; x = x->next) {
            got = concat(&b, got, jsonstr(jsonget(x, "name")));
        }
        expect(t, concat(&b, "debug.find, ", shown[i].name), got, shown[i].want);
        expect(t, concat(&b, "debug.find.id, ", shown[i].name),
               istr(&b, jsonint(jsonget(r, "id"), 0)*10 + jsonint(jsonget(r, "loads"), 0)), "57");
    }

    // As many as there may be, with the longest paths, in the least memory
    // that a worker has
    {
        Arena b    = *a;
        Str   deep = {};
        for (i32 i = 0; i < DEBUG_PARTS; i++) {
            deep = concat(&b, deep, "/abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefgh");
        }
        deep = ptpath(&b, concat(&b, deep, "/stops.c"));
        Buf     q(&b, 1<<21);
        JsonOut w = {&q};
        putobject(&w);
        putstrkey(&w, "path", ptpath(&b, "/w/stops.c"));
        putstrkey(&w, "cwd", ptpath(&b, "/w"));
        putkey(&w, "maybe");
        putarray(&w);
        putobject(&w);
        putkey(&w, "sources");
        putarray(&w);
        for (i32 i = 0; i < DEBUG_MAYBE; i++) {
            putobject(&w);
            putstrkey(&w, "source", deep);
            putstrkey(&w, "text", "{}");
            putend(&w);
        }
        putend(&w);
        putend(&w);
        putend(&w);
        putend(&w);
        FsCall *k = dbworker(&b, os, 8<<20);
        k->arg = finish(&q);
        Json *r = dbjson(&b, fsdofind(k, dbjson(k->mem, k->arg)));
        i32   n = 0;
        for (Json *x = jsonget(r, "plugins")->child; x; x = x->next) {
            n++;
        }
        expect(t, "debug.find.most", istr(&b, n), istr(&b, DEBUG_MAYBE));
    }
}

// An engine of plugins put into it by hand, below.
static Engine *dbengine(Arena *a, Os *os)
{
    Engine *e = alloc<Engine>(a);
    e->os    = os;
    e->perm  = carve(a, 4<<20);
    e->in    = newmailbox(a, 8<<20, 0, 0);
    e->out   = newmailbox(a, 8<<20, 0, 0);
    e->debug = newdebughost(&e->perm, 1);
    return e;
}

// A plugin being debugged whose sources each have code on every second of
// so many lines, from the first.
static Plugin *dbsourced(Arena *a, Engine *e, Str name, Slice<Str> files, i32 lines)
{
    Plugin *p = alloc<Plugin>(a);
    p->name       = name;
    p->module     = (swashm_Module *)p;  // which nothing here looks into
    p->state      = PLUGIN_ON;
    p->conf.debug = 1;
    p->srcread    = 1;
    p->srcown     = 1;
    p->dbg        = debugof(e, name);
    p->dbg->on    = 1;
    for (i32 i = 0; i < (i32)files.len; i++) {
        LineFile f = {};
        f.path = files[i];
        f.own  = !startswith(f.path, "/rustc/");
        p->src.files = push(a, p->src.files, f);
    }
    iz n = files.len * ((lines + 1)/2);
    p->src.rows.data = alloc<LineRow>(a, n);
    p->places.data   = alloc<DbgPlace>(a, n);
    for (iz i = 0; i < n; i++) {
        LineRow  *r = &p->src.rows.data[i];
        DbgPlace *l = &p->places.data[i];
        r->at    = l->at   = (u32)i;
        r->file  = l->file = (i32)(i % files.len);
        r->line  = l->line = 2*(i32)(i / files.len) + 1;
        r->flags = LINE_STMT;
        l->flags = PLACE_BREAK;
    }
    p->src.rows.len = p->src.rows.cap = p->places.len = p->places.cap = n;
    Plugin **q = &e->plugins;
    for (; *q; q = &(*q)->next) {}
    return *q = p;
}

// What the engine answers a window's command, a worker's job run here.
static Json *dbask(Engine *e, Arena *a, Str command)
{
    Json   *j = dbjson(a, command);
    FsPool *p = enginefs(e);
    p->manual = 1;
    cmddebug(e, *a, 5, j);
    for (i32 k; (k = fsbegin(p))>=0;) {
        fsrun(p, k);
        Mail m = mailtake(e->in);
        for (Record r; (r = mailnext(&m)).ok;) {
            fsdone(p, r, *a);
        }
    }
    Str  last = {};
    Mail m    = mailtake(e->out);
    for (Record r; (r = mailnext(&m)).ok;) {
        last = clone(a, r.data);
    }
    return dbjson(a, last);
}

static Str dbfindof(Arena *a, Str path, Str cwd, b32 away = 0)
{
    Buf     b(a, 256);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "op", "find");
    putstrkey(&w, "path", path);
    putstrkey(&w, "cwd", cwd);
    putintkey(&w, "away", away);
    putend(&w);
    return finish(&b);
}

// The plugins that find says a file is a source of, or its error.
static Str dbfinds(Engine *e, Arena *a, Str command)
{
    Json *r = dbask(e, a, command);
    Buf   b(a, 256);
    print(&b, jsonstr(jsonget(r, "err")));
    for (Json *x = jsonget(r, "plugins")->child; x; x = x->next) {
        print(&b, jsonstr(jsonget(x, "name")));
        putbyte(&b, '=');
        print(&b, basename(parentdir(jsonstr(jsonget(x, "source")))));
        putbyte(&b, ' ');
    }
    return finish(&b);
}

// The commands that tell of sources, the engine's part and a worker's.
static void testdebugfinds(Test *t, Arena *a)
{
    static Str files[] = {"/w/a/x.c", "/w/a/y.c", "/w/b/x.c", "/w/x.c", "/here/a/x.c",
                          "/w/library/core/src/lib.rs"};
    Os *os = newos(a, 4<<20);
    for (iz i = 0; i < countof(files); i++) {
        Str path = ptpath(a, files[i]);
        os_write(os, *a, path, "x");
    }
    static struct { Str name; Str own[3]; Str path; Str want; b32 from; b32 away; } finds[] = {
        {"by its path",      {"/here/a/x.c"},              "/here/a/x.c", "p=a ", 0, 0},
        {"another's path",   {"/here/a/x.c"},              "/w/a/x.c",    "",     0, 0},
        {"built elsewhere",  {"/p/a/x.c"},                 "/w/a/x.c",    "p=a ", 0, 0},
        {"not that one",     {"/p/a/x.c"},                 "/w/x.c",      "",     0, 0},
        {"with the others",  {"/p/a/x.c", "/p/a/y.c"},     "/w/a/x.c",    "p=a ", 0, 0},
        {"without one",      {"/p/b/x.c", "/p/b/y.c"},     "/w/b/x.c",    "",     0, 0},
        {"built here",       {"/here/a/x.c", "/p/a/y.c"},  "/w/a/y.c",    "",     0, 0},
        {"two of a name",    {"/p/a/x.c", "/p/b/x.c"},     "/w/b/x.c",    "p=b ", 0, 0},
        {"a toolchain's",    {"/rustc/0/library/core/src/lib.rs"},
                             "/w/library/core/src/lib.rs",                "",     0, 0},
        {"delivered",        {"/p/a/x.c"},                 "/p/a/x.c",    "p=a ", 1, 1},
        {"delivered, by it", {"/p/a/x.c"},                 "/w/a/x.c",    "",     1, 1},
        {"delivered, here",  {"/p/a/x.c"},                 "/p/a/x.c",    "",     1, 0},
        {"not delivered",    {"/p/a/x.c"},                 "/p/a/x.c",    "",     0, 1},
        {"another case",     {"/p/a/x.c"},                 "/p/A/x.c",    "",     1, 1},
        {"of Windows",       {"C:/users/me/a/x.c"}, "C:\\Users\\Me\\A\\x.c", "p=a ", 1, 1},
    };
    for (iz i = 0; i < countof(finds); i++) {
        Arena      b   = *a;
        Slice<Str> own = {};
        for (i32 k = 0; k<3 && finds[i].own[k].len; k++) {
            Str s = finds[i].own[k];
            own = push(&b, own, finds[i].away || startswith(s, "/rustc/") ? s : ptpath(&b, s));
        }
        Engine *e = dbengine(&b, os);
        Plugin *p = dbsourced(&b, e, "p", own, 3);
        p->conf.sha = finds[i].from ? Str("0123") : Str{};
        Str path = finds[i].away ? finds[i].path : ptpath(&b, finds[i].path);
        Str find = dbfindof(&b, path, ptpath(&b, "/w"), finds[i].away);
        expect(t, concat(&b, "debug.finds, ", finds[i].name), dbfinds(e, &b, find), finds[i].want);
    }

    // One not being debugged is found, without its lines; one that can't
    // be isn't
    {
        Arena      b   = *a;
        Slice<Str> own = {};
        own = push(&b, own, ptpath(&b, "/here/a/x.c"));
        own = push(&b, own, ptpath(&b, "/here/a/y.c"));
        Engine *e    = dbengine(&b, os);
        Plugin *p    = dbsourced(&b, e, "p", own, 7);
        Str     find = dbfindof(&b, own[0], ptpath(&b, "/w"));
        for (iz i = 0; i < p->places.len; i++) {
            DbgPlace *l = &p->places[i];
            l->line += l->file;               // another's lines,
            l->flags = l->line==7 ? 0 : l->flags;  // and one for steps alone
        }
        Json   *r    = jsonget(dbask(e, &b, find), "plugins")->child;
        Json   *l    = jsonget(r, "lines")->child;
        i32     n    = 0;
        for (Json *x = l; x; x = x->next, n++) {
            expect(t, "debug.finds.line", istr(&b, jsonint(x, 0)), istr(&b, n/2*2 + 1));
        }
        expect(t, "debug.finds.lines", istr(&b, n), "6");
        expect(t, "debug.finds.on", istr(&b, jsonint(jsonget(r, "on"), 0)), "1");
        p->dbg->on = p->conf.debug = 0;
        r = jsonget(dbask(e, &b, find), "plugins")->child;
        expect(t, "debug.finds.off", istr(&b, r && !jsonint(jsonget(r, "on"), 1)), "1");
        expect(t, "debug.finds.nolines", istr(&b, jsonget(r, "lines")->child != 0), "0");
        p->state = PLUGIN_OFF;
        expect(t, "debug.finds.none", dbfinds(e, &b, find), "");
        expect(t, "debug.finds.required", dbfinds(e, &b, "{\"op\":\"find\"}"), "path is required");
    }

    // More lines than fit where the reply began, all of them there; and
    // too many, of plugins with the same source
    for (i32 k = 0; k < 2; k++) {
        Arena      b   = *a;
        Slice<Str> own = {};
        own = push(&b, own, ptpath(&b, "/here/a/x.c"));
        Engine *e = dbengine(&b, os);
        i32     n = k ? 200000 : 30000;
        dbsourced(&b, e, "p", own, n);
        dbsourced(&b, e, "q", own, n);
        Json *r    = dbask(e, &b, dbfindof(&b, own[0], ptpath(&b, "/w")));
        i32   good = 0;
        for (Json *x = jsonget(r, "plugins")->child; x; x = x->next) {
            i32 i = 0;
            for (Json *l = jsonget(x, "lines")->child; l; l = l->next, i++) {
                good += jsonint(l, 0) == i/2*2 + 1;
            }
        }
        expect(t, "debug.finds.many", istr(&b, good), k ? Str("0") : Str("60000"));
        expect(t, "debug.finds.toomany", jsonstr(jsonget(r, "err")),
               k ? Str("it has too much code to tell of") : Str{});
    }

    // Many sources of the shown file's name, with long paths
    for (i32 k = 0; k < 2; k++) {
        Arena      b    = *a;
        Str        deep = {};
        Slice<Str> own  = {};
        for (i32 i = 0; i < (k ? 64 : 30); i++) {
            deep = concat(&b, deep, "/abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefgh");
        }
        deep = ptpath(&b, deep);
        for (i32 i = 0; i < 300; i++) {
            Str n = istr(&b, i);
            Str s = concat(&b, deep, "/");
            s   = concat(&b, s, n);
            s   = concat(&b, s, "/a/x.c");
            own = push(&b, own, s);
        }
        Engine *e = dbengine(&b, os);
        dbsourced(&b, e, "p", own, 1);
        Str find = dbfindof(&b, ptpath(&b, "/w/a/x.c"), ptpath(&b, "/w"));
        Str got  = dbfinds(e, &b, find);
        expect(t, "debug.finds.namesakes", istr(&b, got.len),
               istr(&b, k ? Str("it has too much code to tell of").len : 4*DEBUG_MAYBE));
    }

    // Where a source is: a toolchain's at its own path alone
    {
        Arena      b   = *a;
        Slice<Str> own = {};
        own = push(&b, own, Str("/p/a/x.c"));
        own = push(&b, own, Str("/p/a/y.c"));
        own = push(&b, own, Str("/p/b/x.c"));
        own = push(&b, own, Str("/rustc/0/library/core/src/lib.rs"));
        Engine *e = dbengine(&b, os);
        Plugin *p = dbsourced(&b, e, "p", own, 1);
        static Str wants[] = {"/w/a/x.c", "/w/a/y.c", "/w/b/x.c", ""};
        for (iz i = 0; i < own.len; i++) {
            Buf     q(&b, 256);
            JsonOut w = {&q};
            putobject(&w);
            putstrkey(&w, "op", "source");
            putstrkey(&w, "plugin", "p");
            putstrkey(&w, "source", own[i]);
            putstrkey(&w, "cwd", ptpath(&b, "/w"));
            putend(&w);
            Json *r = dbask(e, &b, finish(&q));
            expect(t, "debug.source.ok", istr(&b, jsonint(jsonget(r, "ok"), 0)), "1");
            expect(t, concat(&b, "debug.source, ", own[i]), jsonstr(jsonget(r, "file")),
                   wants[i].len ? ptpath(&b, wants[i]) : Str{});
        }
        p->conf.sha = "0123";
        Json *r = dbask(e, &b, "{\"op\":\"source\", \"plugin\":\"p\", \"source\":\"/p/a/x.c\"}");
        expect(t, "debug.source.delivered", jsonstr(jsonget(r, "err")),
               "its sources are on the computer that delivered it");
        p->conf.sha = {};
        for (i32 k = 0; k < 2; k++) {
            Buf q(&b, 1<<20);
            print(&q, "{\"op\":\"source\", \"plugin\":\"p\", \"source\":\"/p/a/x.c");
            for (i32 i = 0; i<LINE_PATHMAX && !k; i++) {
                putbyte(&q, 'x');
            }
            print(&q, "\", \"cwd\":\"/w");
            for (i32 i = 0; i<FS_PATHMAX && k; i++) {
                putbyte(&q, 'x');
            }
            print(&q, "\"}");
            r = dbask(e, &b, finish(&q));
            expect(t, "debug.source.long", jsonstr(jsonget(r, "err")), "the path is too long");
        }
        r = dbask(e, &b, "{\"op\":\"sources\", \"plugin\":\"p\"}");
        Str all = {};
        for (Json *x = jsonget(r, "sources")->child; x; x = x->next) {
            all = concat(&b, all, jsonstr(x));
        }
        expect(t, "debug.sources", all, "/p/a/x.c/p/a/y.c/p/b/x.c");
    }
    static struct { Str name; Str own[2]; } nots[] = {
        {"without the others", {"/p/b/x.c", "/p/b/y.c"}},     // /w/b/x.c alone is here
        {"built here",         {"/p/a/x.c", "/here/a/x.c"}},  // where one is at its path
    };
    for (iz i = 0; i < countof(nots); i++) {
        Arena      b   = *a;
        Slice<Str> own = {};
        own = push(&b, own, nots[i].own[0]);
        own = push(&b, own, startswith(nots[i].own[1], "/here") ? ptpath(&b, nots[i].own[1])
                                                                : nots[i].own[1]);
        Engine *e = dbengine(&b, os);
        dbsourced(&b, e, "p", own, 1);
        Buf     q(&b, 256);
        JsonOut w = {&q};
        putobject(&w);
        putstrkey(&w, "op", "source");
        putstrkey(&w, "plugin", "p");
        putstrkey(&w, "source", own[0]);
        putstrkey(&w, "cwd", ptpath(&b, "/w"));
        putend(&w);
        Json *r = dbask(e, &b, finish(&q));
        expect(t, concat(&b, "debug.source.not, ", nots[i].name), jsonstr(jsonget(r, "file")), "");
    }
}

// The service of tests/plugins/serves.c stops as any call does, which
// holds up the others, and says which it is; it may go on for longer than
// its time, until debugging ends; and of the calls that wait, Pause takes
// it last.
static void testdebugservice(Test *t, Arena *a)
{
    Str    src = {db_servesource, countof(db_servesource)};
    DbRig *r   = dbrig(a, {db_serves, countof(db_serves)});
    r->lock = "/p/x.lock";
    DbgBreak b = {};
    b.id     = 1;
    b.source = "/prospero/tests/plugins/serves.c";
    b.line   = dbnumber("service", src);
    dbgkeep(r->os, &r->d, push(a, Slice<DbgBreak>{}, b), r->x);
    Str at[4] = {};
    Str marks[] = {"service", "rest", "wait", "served"};
    for (i32 i = 0; i < countof(at); i++) {
        at[i] = concat(a, "serves.c:", istr(a, dbnumber(marks[i], src)));
    }

    dbload(r);
    expect(t, "debug.serve.stop", dbrun(r), concat(a, "breakpoint ", at[0]));
    Engine *e = dbengine(a, r->os);
    e->plugins      = r->p;
    e->debug->plugs = &r->d;
    Json *j = jsonget(jsonget(dbask(e, a, "{\"op\":\"state\"}"), "plugins")->child, "stop");
    expect(t, "debug.serve.call", jsonstr(jsonget(j, "call")), "prospero_service");
    expect(t, "debug.serve.sid", istr(a, jsonget(j, "sid")->type==JSON_STRING), "0");
    dbtool(r, "rest");
    dbrun(r);
    expect(t, "debug.serve.held", istr(a, r->p->slots[1].phase), istr(a, PH_NONE));
    dbgo(r, GO_OVER);
    expect(t, "debug.serve.step", dbrun(r), concat(a, "step ", at[1]));
    dbunbreak(r);
    dbgo(r, GO_ON);
    dbrun(r);
    PlugSlot *s = &r->p->slots[PLUG_SERVICE];
    expect(t, "debug.serve.waits", concat(a, istr(a, s->phase==PH_SERVICE),
                                          istr(a, r->p->slots[1].phase==PH_JOB)), "11");

    // Of two that wait, it takes the tool's
    plugstop(r->p);
    expect(t, "debug.serve.pause.tool", dbstop(r), concat(a, "pause ", at[2]));
    dbgo(r, GO_ON);
    plugforget(r->p, "s1", 1);
    dbrun(r);
    plugstop(r->p);
    expect(t, "debug.serve.pause", dbstop(r), concat(a, "pause ", at[1]));
    dbgo(r, GO_ON);

    // A day later it ends well; and the next has its time once debugging
    // is over
    r->os->now += 24*3600*PLUG_TICKS;
    dbrun(r);
    expect(t, "debug.serve.late", concat(a, istr(a, r->p->svcalls), istr(a, r->p->svfailed)), "10");
    r->os->now += PLUG_TICKS;
    dbrun(r);
    dboff(r);
    expect(t, "debug.serve.off", istr(a, s->deadline - r->os->now), istr(a, 60*PLUG_TICKS));
    plugfree(r->p);
}

// The state of a plugin whose stop has names of any length.
static void testdebugstate(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbbreak(r, "least");
    dbload(r);
    dbrun(r);
    dbtool(r, "deep");
    dbrun(r);
    Engine *e = dbengine(a, r->os);
    e->plugins      = r->p;
    e->debug->plugs = &r->d;
    r->p->vars = {};  // whose names would go before these
    Str name = {};
    for (i32 i = 0; i < 1000; i++) {
        name = concat(a, name, "\"\"\"\"\"\"\"\"\"\"");
    }
    for (iz i = 0; i < r->p->halt.nframes; i++) {
        r->p->halt.frames[i].frame.name = {name.data, name.len};
    }
    Json *j = jsonget(jsonget(dbask(e, a, "{\"op\":\"state\"}"), "plugins")->child, "stop");
    Json *f = jsonget(j, "frames")->child;
    expect(t, "debug.state.kind", jsonstr(jsonget(j, "kind")), "breakpoint");
    expect(t, "debug.state.nowhy", istr(a, jsonget(j, "why")->type==JSON_STRING), "0");
    expect(t, "debug.state.name", istr(a, jsonstr(jsonget(f, "func")).len), istr(a, DBG_NAME));
    plugfree(r->p);

    // What calls the start function has no name
    r = dbrig(a, dbstarts(a, wasm));
    dbbreak(r, "start");
    dbload(r);
    dbrun(r);
    e->plugins      = r->p;
    e->debug->plugs = &r->d;
    j = jsonget(jsonget(dbask(e, a, "{\"op\":\"state\"}"), "plugins")->child, "stop");
    expect(t, "debug.state.start", jsonstr(jsonget(j, "call")), "the start function");
    plugfree(r->p);

    // One that trapped says why
    dbload1(a, &r, wasm, {}, {});
    dbtool(r, "trap");
    dbrun(r);
    e->plugins      = r->p;
    e->debug->plugs = &r->d;
    j = jsonget(jsonget(dbask(e, a, "{\"op\":\"state\"}"), "plugins")->child, "stop");
    expect(t, "debug.state.trap", jsonstr(jsonget(j, "kind")), "trap");
    expect(t, "debug.state.why", jsonstr(jsonget(j, "why")), "it trapped: unreachable");
    plugfree(r->p);
}

// The breakpoints that a file has, as PLUGIN:LINE, or the watches, as
// PLUGIN:PATH.
static Str dbkept(Arena *a, Os *os, Str list = "breakpoints")
{
    Buf   b(a, 256);
    Json *j = dbjson(a, os_read(os, a, "/s/plugins/breakpoints.json", 1<<20).data);
    for (Json *x = jsonget(j, list)->child; x; x = x->next) {
        Str path = jsonstr(jsonget(x, "path"));
        print(&b, jsonstr(jsonget(x, "plugin")));
        putbyte(&b, ':');
        if (path.len) {
            print(&b, path);
        } else {
            print(&b, jsonint(jsonget(x, "line"), 0));
        }
        putbyte(&b, ' ');
    }
    return finish(&b);
}

static void dbkeeps(Engine *e, Arena scratch, Str name, i32 line, b32 remove = 0)
{
    PlugDebug      *d   = debugof(e, name);
    Slice<DbgBreak> all = {};
    for (iz i = 0; i < d->breaks.len; i++) {
        if (d->breaks[i].line != line) {
            all = push(&scratch, all, d->breaks[i]);
        }
    }
    DbgBreak b = {};
    b.id     = ++d->ids;
    b.source = "/x.c";
    b.line   = line;
    b.text   = "x;";
    all = remove ? all : push(&scratch, all, b);
    dbgkeep(e->os, d, all, scratch);
    e->os->now += CFG_POLL;
    debugtick(e, scratch);
}

// The breakpoints and watches kept: each of two engines, as a window's
// and a host's that goes on without it, keeps those of the other; and
// none writes over a file it can't read.
static void testdebugkept(Test *t, Arena *a)
{
    Os     *os   = newos(a, 1<<20);
    Str     file = "/s/plugins/breakpoints.json";
    Engine *e[2] = {};
    for (i32 i = 0; i < 2; i++) {
        e[i] = alloc<Engine>(a);
        e[i]->os       = os;
        e[i]->perm     = carve(a, 1<<20);
        e[i]->statedir = "/s";
        e[i]->out      = newmailbox(a, 1<<16, 0, 0);
        e[i]->debug    = newdebughost(&e[i]->perm, 1);
        debugread(e[i], *a);
    }
    dbkeeps(e[0], *a, "p", 1);
    expect(t, "debug.kept.one", dbkept(a, os), "p:1 ");
    dbkeeps(e[1], *a, "q", 2);
    expect(t, "debug.kept.both", dbkept(a, os), "q:2 p:1 ");
    dbkeeps(e[0], *a, "p", 3);
    expect(t, "debug.kept.more", dbkept(a, os), "p:1 p:3 q:2 ");
    dbkeeps(e[0], *a, "p", 1, 1);
    expect(t, "debug.kept.less", dbkept(a, os), "p:3 q:2 ");
    dbkeeps(e[1], *a, "q", 4);  // which last saw the one removed since
    expect(t, "debug.kept.gone", dbkept(a, os), "q:2 q:4 p:3 ");
    dbkeeps(e[1], *a, "q", 2, 1);
    expect(t, "debug.kept.theirs", dbkept(a, os), "q:4 p:3 ");
    dbkeeps(e[1], *a, "q", 2);

    // Their watches so too, and each other's kinds
    debugaddwatch(e[0], *a, debugof(e[0], "p"), "s.len");
    os->now += CFG_POLL;
    debugtick(e[0], *a);
    debugaddwatch(e[1], *a, debugof(e[1], "p"), "*n");
    os->now += CFG_POLL;
    debugtick(e[1], *a);
    expect(t, "debug.kept.watches", dbkept(a, os, "watches"), "p:*n p:s.len ");
    dbgwatch(os, debugof(e[0], "p"), {}, *a);
    os->now += CFG_POLL;
    debugtick(e[0], *a);
    expect(t, "debug.kept.unwatched", dbkept(a, os, "watches"), "p:*n ");
    expect(t, "debug.kept.watched", dbkept(a, os), "p:3 q:4 q:2 ");

    // A new one has them all, and ids of their own
    Engine *n = alloc<Engine>(a);
    n->os       = os;
    n->perm     = carve(a, 1<<20);
    n->statedir = "/s";
    n->debug    = newdebughost(&n->perm, 1);
    debugread(n, *a);
    Slice<DbgBreak> q = debugof(n, "q")->breaks;
    expect(t, "debug.kept.read", istr(a, q.len==2 && q[0].line==4 && q[1].line==2), "1");
    expect(t, "debug.kept.ids", istr(a, q[0].id != q[1].id), "1");
    expect(t, "debug.kept.text", q[0].text, "x;");
    n->out = newmailbox(a, 1<<16, 0, 0);
    dbkeeps(n, *a, "q", 4, 1);
    expect(t, "debug.kept.read.gone", dbkept(a, os), "p:3 q:2 ");
    expect(t, "debug.kept.read.watch", istr(a, debugof(n, "p")->watches.len), "1");

    // Damaged, it stays so, until it is mended, for which it is tried again
    os_write(os, *a, file, "{\"breakpoints\": [");
    dbkeeps(e[0], *a, "p", 5);
    expect(t, "debug.kept.damaged", os_read(os, a, file, 1<<20).data, "{\"breakpoints\": [");
    os_write(os, *a, file, "{}");
    os->now += CFG_POLL;
    debugtick(e[0], *a);
    expect(t, "debug.kept.mended", dbkept(a, os), "p:3 p:5 ");

    // One that it couldn't read again isn't written
    Str long_ = "/";
    for (i32 i = 0; i < 1200; i++) {
        long_ = concat(a, long_, "abcdefgh");
    }
    Slice<DbgBreak> many = {};
    for (i32 i = 0; i < DBG_BREAKS; i++) {
        DbgBreak b = {};
        b.id     = i + 1;
        b.source = long_;
        b.line   = i + 1;
        many = push(a, many, b);
    }
    dbgkeep(os, debugof(e[0], "p"), many, *a);
    os->now += CFG_POLL;
    debugtick(e[0], *a);
    expect(t, "debug.kept.toolarge", dbkept(a, os), "p:3 p:5 ");
}

// The arguments that a run begins with: made of a tool's parameters, or
// those of a call before, an object's members a line each.
static void testdebuginputs(Test *t, Arena *a)
{
    static struct { Str name; Str schema; Str args; Str more; } inputs[] = {
        {"none",  "null", "{}", ""},
        {"empty", R"({"type":"object","properties":{}})", "{}", ""},
        {"types", R"({"properties":{"s":{"type":"string"},"i":{"type":"integer"},)"
                  R"("n":{"type":"number"},"b":{"type":"boolean"},"a":{"type":"array"},)"
                  R"("o":{"type":"object"},"m":{"type":["integer","null"]},"x":{}},)"
                  R"("required":["s","i","n","b","a","o","m","x"]})",
                  "{\n  \"s\": \"\",\n  \"i\": 0,\n  \"n\": 0,\n  \"b\": false,\n  \"a\": [],\n"
                  "  \"o\": {},\n  \"m\": 0,\n  \"x\": \"\"\n}", ""},
        {"given", R"({"properties":{"d":{"type":"integer","default":7,"enum":[1]},)"
                  R"("e":{"enum":["b","a"],"examples":["c"]},"x":{"examples":[["y z"],2]}},)"
                  R"("required":["x","e","d"]})",
                  "{\n  \"d\": 7,\n  \"e\": \"b\",\n  \"x\": [\"y z\"]\n}", ""},
        {"more",  R"({"properties":{"p":{"type":"string"},"max":{"type":"integer"},)"
                  R"("any":{},"k":{"type":["string","null"]}},"required":["p","gone",3]})",
                  "{\n  \"p\": \"\"\n}", "max (integer), any, k (string)"},
        {"key",   R"({"properties":{"a\"b\n":{}},"required":["a\"b\n"]})",
                  "{\n  \"a\\\"b\\n\": \"\"\n}", ""},
        {"wrong", R"({"properties":[1,2],"required":"p"})", "{}", ""},
    };
    for (iz i = 0; i < countof(inputs); i++) {
        Arena    b    = *a;
        Str      name = concat(&b, "debug.input.", inputs[i].name);
        DbgInput got  = dbginput(&b, jsonparse(&b, inputs[i].schema).root);
        expect(t, name, got.args, inputs[i].args);
        expect(t, concat(&b, name, ".more"), got.more, inputs[i].more);
        expect(t, concat(&b, name, ".parses"), istr(&b, jsonparse(&b, got.args).ok), "1");
    }

    static struct { Str json; Str want; } spreads[] = {
        {R"({"a":1,"b":{"c":[1, 2]},"d":"x\ny"})",
         "{\n  \"a\": 1,\n  \"b\": {\"c\":[1,2]},\n  \"d\": \"x\\ny\"\n}"},
        {"{}", "{}"},
        {"[1]", "(none)"},
        {"", "(none)"},
    };
    for (iz i = 0; i < countof(spreads); i++) {
        Arena b   = *a;
        Str   got = dbgspread(&b, jsonparse(&b, spreads[i].json).root);
        expect(t, concat(&b, "debug.spread.", spreads[i].json), got.data ? got : Str("(none)"),
               spreads[i].want);
    }
}

// The calls whose arguments are kept: each once, the latest first, and
// the one longest ago given up for a new one.
static void testdebugcalled(Test *t, Arena *a)
{
    Os       *os = newos(a, 1<<20);
    PlugDebug d  = {};
    dbgcalled(os, 0, 0, "x", "{}");  // a plugin that no one could debug
    dbgcalled(os, &d, 0, "read", "{\"a\":1}");
    dbgcalled(os, &d, 1, "read", "{\"b\":1}");
    dbgcalled(os, &d, 0, "edit", "{\"c\":1}");
    dbgcalled(os, &d, 0, "read", "{\"a\":2}");
    dbgcalled(os, &d, 0, "edit", {allocbytes(a, DBG_ARGS+1), DBG_ARGS+1});
    dbgcalled(os, &d, 0, {allocbytes(a, DBG_NAME+1), DBG_NAME+1}, "{}");
    Buf b(a, 256);
    for (DbgCall *c = d.calls; c; c = c->next) {
        print(&b, c->judge ? Str("judge ") : Str("tool "));
        print(&b, c->name);
        putbyte(&b, ' ');
        print(&b, c->args.data ? c->args : Str("(too long)"));
        print(&b, "; ");
    }
    expect(t, "debug.called", finish(&b),
           "tool edit (too long); tool read {\"a\":2}; judge read {\"b\":1}; ");

    for (i32 i = 0; i < 2*DBG_CALLS; i++) {
        dbgcalled(os, &d, 0, istr(a, i), "{}");
    }
    i32 n    = 0;
    Str last = {};
    for (DbgCall *c = d.calls; c; c = c->next, n++) {
        last = c->name;
    }
    expect(t, "debug.called.most", istr(a, n), istr(a, DBG_CALLS));
    expect(t, "debug.called.first", d.calls->name, istr(a, 2*DBG_CALLS-1));
    expect(t, "debug.called.last", last, istr(a, DBG_CALLS));
}

// Calls of the user's own: each ends with what it spent, and none counts
// as a session's.
static void testdebugown(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    dbrun(r);
    Str in = R"({"name":"args","input":{"text":"hi"}})";
    plugsubmit(r->p, PJ_TOOL, in, 0, "s1", -7, {}, 1);
    expect(t, "debug.own.run", dbrun(r), "");
    expect(t, "debug.own.reply", r->seen.reply, in);
    expect(t, "debug.own.serial", istr(a, r->seen.serial), "-7");
    expect(t, "debug.own.fuel", istr(a, r->seen.fuel>100 && r->seen.fuel<100000), "1");
    dbbreak(r, "judge");
    plugsubmit(r->p, PJ_JUDGE, ptjudge(a, "shell", "{}", "/w"), 0, {}, -8, {}, 1);
    expect(t, "debug.own.stop", dbrun(r), "breakpoint judge");
    dbgo(r, GO_ON);
    expect(t, "debug.own.judge", dbrun(r), "");
    expect(t, "debug.own.verdict", istr(a, r->seen.verdict), istr(a, PLUG_ALLOW));
    plugsubmit(r->p, PJ_TOOL, pttoolin(a, "trap", "{}"), 0, {}, -9, {}, 1);
    expect(t, "debug.own.trap", dbrun(r), "trap trap");
    dbgo(r, GO_ON);
    dbrun(r);
    expect(t, "debug.own.why", r->seen.why, "it trapped: unreachable");
    Buf b(a, 64);
    print(&b, r->p->tooled);
    putbyte(&b, ' ');
    print(&b, r->p->toolfailed);
    putbyte(&b, ' ');
    print(&b, r->p->judged);
    putbyte(&b, ' ');
    print(&b, r->p->failed);
    expect(t, "debug.own.counted", finish(&b), "0 0 0 0");
    dbtool(r, "args");
    dbrun(r);
    expect(t, "debug.own.others", istr(a, r->p->tooled), "1");
    plugfree(r->p);
}

static void test_debug(Test *t)
{
    Arena perm = t->perm;
    Str   mods[]  = {{db_stops, countof(db_stops)}, {db_stops64, countof(db_stops64)}};
    for (iz i = 0; i < countof(mods); i++) {
        i32   failed = t->failed;
        Arena a      = perm;
        testdebugplaces(t, &a, mods[i]);
        a = perm;
        testdebugkinds(t, &a, mods[i]);
        a = perm;
        testdebugsteps(t, &a, mods[i]);
        a = perm;
        testdebugrows(t, &a, mods[i]);
        a = perm;
        testdebugedits(t, &a, mods[i]);
    testdebugpauses(t, &a, mods[i]);
        a = perm;
        testdebugwaits(t, &a, mods[i]);
        a = perm;
        testdebugtraps(t, &a, mods[i]);
        a = perm;
        testdebugends(t, &a, mods[i]);
        a = perm;
        testdebuglimits(t, &a, mods[i]);
        a = perm;
        testdebugbuilds(t, &a, mods[i]);
        a = perm;
        testdebugfollow(t, &a, mods[i]);
        a = perm;
        testdebugown(t, &a, mods[i]);
        if (i && t->failed>failed) {
            fprintf(stderr, "(those debugger tests failed with wasm64's module)\n");
        }
    }
    Arena a = perm;
    testdebughttp(t, &a, mods[0]);
    testdebugconns(t, &a);
    a = perm;
    testdebugmanifest(t, &a);
    a = perm;
    testdebugsources(t, &a);
    a = perm;
    testdebugfinds(t, &a);
    a = perm;
    testdebugservice(t, &a);
    testdebugstate(t, &a, mods[0]);
    a = perm;
    testdebugkept(t, &a);
    a = perm;
    testdebugthrows(t, &a);
    testdebuguncaught(t, &a);
    a = perm;
    testdebuginlined(t, &a);
    a = perm;
    testdebugshapes(t, &a);
    a = perm;
    testdebugtexts(t, &a);
    a = perm;
    testdebugsettle(t, &a);
    a = perm;
    testdebugmove(t, &a);
    a = perm;
    testdebuginputs(t, &a);
    a = perm;
    testdebugcalled(t, &a);
}
