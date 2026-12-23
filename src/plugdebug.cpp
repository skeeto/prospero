// Where a plugin's code stops, by its source lines
//
// A module loaded for debugging (SWASHM_LOAD_DEBUG) has a site before
// each of its instructions that can run, and may stop at any of them.
// This says at which: where the statements of its lines begin
// (dbgplaces), where a breakpoint on a line goes (dbgsettle), what a step
// does at a site it comes to (dbgmove), and where a breakpoint is after
// an edit (dbgfollow). plugin.cpp does the stopping.
//
// Free of os_*, so that the unit tests can call it. Like lineinfo.cpp's,
// its input comes with a module, so its work is bounded, and its caller
// gives it room for the most it may need (dbgmost).
//
// This is free and unencumbered software released into the public domain.

enum : u32 {
    PLACE_BREAK = 1<<0,  // a breakpoint on its line stops here, as steps do
    PLACE_JUMP  = 1<<1,  // the statement only jumps, as an arm's end does
};

// A site where a statement of a line of the plugin's own begins.
struct DbgPlace {
    u32 at;         // its offset in the module's file
    i32 line;
    i32 file;       // in LineInfo.files
    u32 col   : 24;
    u32 flags : 8;  // PLACE_*
};

enum : u8 {
    WASM_BLOCK = 0x02, WASM_LOOP = 0x03, WASM_ELSE = 0x05, WASM_END = 0x0b, WASM_BR = 0x0c,
};


// Places

static Str dbgbytes(swashm_Module *m)  // its file's
{
    swashm_Str b = swashm_debuginfo(m).bytes;
    return {(u8 *)b.data, (iz)b.len};
}

struct DbgCode {
    LineInfo      *li;
    swashm_Module *m;
    Str            wasm;  // the module's file
    i64            work;  // steps left, past one a row
    LineFunc       f;     // the function at hand
    iz             last;  // its last site, 0 until that is looked for
};

enum : i64 { DBG_FIND = 32 };  // steps that finding a site takes

// The function's first site at an offset or after it, or -1.
static iz dbgnext(DbgCode *c, iz at)
{
    iz k = (iz)swashm_debugsite(c->m, at);
    c->work -= DBG_FIND;
    return k<(iz)c->f.end ? k : -1;
}

// The function's last site. It has one: its first instruction's.
static iz dbglast(DbgCode *c)
{
    iz lo = c->last ? c->last : c->f.beg;
    for (iz hi = c->last ? lo : c->f.end; hi-lo > 1;) {
        iz mid = lo + (hi - lo)/2;
        iz k   = dbgnext(c, mid);
        lo = k<0 ? lo : k;
        hi = k<0 ? mid : hi;
    }
    return c->last = lo;
}

// The site where the code from an offset on begins to do something.
// Branches land past the sites of a block, a loop and an end, and an
// else at the start only ends the arm before it.
static iz dbgsite(DbgCode *c, iz at)
{
    for (iz k = dbgnext(c, at); k>=0 && c->work>0; k = dbgnext(c, k+1)) {
        u8 op = c->wasm[k];
        if (op!=WASM_BLOCK && op!=WASM_LOOP && op!=WASM_END && (op!=WASM_ELSE || k!=at)) {
            return k;
        }
    }
    return dbglast(c);
}

// Where a function goes on after a call it made, in the same way: in the
// call's line if that has more to do, else in another.
static iz dbgafter(LineInfo *li, swashm_Module *m, i64 call)
{
    DbgCode c = {li, m, dbgbytes(m), (i64)1<<24, li->funcs[linefunc(li, (iz)call)], 0};
    return dbgsite(&c, (iz)call + 1);
}

// The function's first loop at an offset or after it, or -1.
static iz dbgloop(DbgCode *c, iz at)
{
    for (; at<(iz)c->f.end && c->work>0; at++) {
        if (c->wasm[at]==WASM_LOOP && dbgnext(c, at)==at) {
            return at;
        }
    }
    return -1;
}

static b32 dbgsame(LineRow *a, LineRow *b)
{
    return a->line==b->line && a->file==b->file;
}

static b32 dbgown(LineInfo *li, LineRow *r)
{
    return r->line && r->file>=0 && li->files[r->file].own;
}

// For a statement that only branches, its line's row in another column,
// of those from lo to hi: the next one, before any other line's, else the
// latest statement before it that does more, else itself, i. The brace of
// "} else if (x) {" ends the arm before with a branch, and clang marks no
// statement at the condition; "while (x) {" has one back to its own.
static iz dbgbeside(DbgCode *c, iz lo, iz i, iz hi)
{
    LineRow *r = c->li->rows.data;
    for (iz k = i+1; k<hi && c->work>0 && (!r[k].line || dbgsame(r+k, r+i)); k++) {
        c->work--;
        if (r[k].line && r[k].col!=r[i].col) {
            return k;
        }
    }
    for (iz k = i-1; k>=lo && c->work>0; k--) {
        c->work--;
        if (r[k].flags&LINE_STMT && dbgsame(r+k, r+i) && r[k].col!=r[i].col &&
                c->wasm[dbgsite(c, r[k].at)]!=WASM_BR) {
            return k;
        }
    }
    return i;
}

static b32 dbgless(DbgPlace *a, DbgPlace *b)
{
    return a->at < b->at;
}

static b32 dbglineless(DbgPlace *a, DbgPlace *b)
{
    return a->file!=b->file ? a->file<b->file
         : a->line!=b->line ? a->line<b->line : a->at<b->at;
}

// Add the function's places, one for each row and each loop at most. A
// statement's place is where its row's code begins to do something, if
// the line in effect there is still its own: a break has a row at its
// loop's end too, which isn't the break's alone. The line before stays in
// effect over code without one. A loop's turn begins a line as well, for
// steps alone: a for may have no other row for it, as Rust's over a range
// or C's without a last part, and MoonBit's map has none for its
// condition.
static void dbgfunc(DbgCode *c, Slice<DbgPlace> *out, Arena scratch)
{
    LineInfo *li   = c->li;
    LineRow  *rows = li->rows.data;
    iz        pe   = lineprologue(li, linefunc(li, c->f.beg));
    if (pe < 0) {
        return;  // it has no lines
    }
    iz lo  = linefirst(li, pe);
    iz hi  = linefirst(li, c->f.end);
    iz own = lo;
    for (; own<hi && !dbgown(li, rows+own); own++) {}
    if (own == hi) {
        return;  // a library's, most often
    }
    i32 *eff = alloc<i32>(&scratch, hi - lo);  // the row whose line is in effect, or -1
    for (iz i = lo; i < hi; i++) {
        eff[i-lo] = rows[i].flags&LINE_END ? -1
                  : rows[i].line ? (i32)i : i>lo ? eff[i-lo-1] : -1;
    }

    iz beg  = out->len;
    iz loop = dbgloop(c, pe);
    for (iz i = lo; (i<hi || loop>=0) && c->work>0;) {
        LineRow *of = 0;  // the statement's row
        iz       at = -1;
        if (i < hi) {
            of = &rows[i++];
            if (!(of->flags & LINE_STMT) || !dbgown(li, of)) {
                continue;
            }
            at = dbgsite(c, of->at);
            if (c->wasm[at] == WASM_BR) {
                of = &rows[dbgbeside(c, lo, i-1, hi)];
                at = dbgsite(c, of->at);
            }
        } else {
            at   = dbgsite(c, loop+1);
            loop = dbgloop(c, loop+1);
        }
        iz e = at<0 ? -1 : linefirst(li, at+1) - 1;
        e = e<lo ? -1 : eff[e-lo];
        if (e<0 || !dbgown(li, rows+e) || (of && !dbgsame(of, rows+e))) {
            continue;
        }
        DbgPlace p = {};
        p.at    = (u32)at;
        p.line  = rows[e].line;
        p.file  = rows[e].file;
        p.col   = of ? of->col : 0;
        p.flags = (of ? (u32)PLACE_BREAK : 0) | (c->wasm[at]==WASM_BR ? (u32)PLACE_JUMP : 0);
        out->data[out->len++] = p;
    }

    // One for each site. A line's breakpoint takes its first statement and
    // those in that one's column: its copies, as inlining makes.
    DbgPlace *p    = out->data + beg;
    iz        n    = out->len - beg;
    iz        kept = 0;
    sort(p, n, dbglineless, scratch);
    for (iz i = 0; i < n;) {
        iz  end = i;
        i32 col = -1;
        for (; end<n && p[end].file==p[i].file && p[end].line==p[i].line; end++) {
            col = col<0 && p[end].flags&PLACE_BREAK ? (i32)p[end].col : col;
        }
        while (i < end) {
            DbgPlace r = p[i];
            b32      b = 0;
            for (; i<end && p[i].at==r.at; i++) {
                b |= p[i].flags&PLACE_BREAK && (i32)p[i].col==col;
            }
            r.flags = (b ? (u32)PLACE_BREAK : 0) | (r.flags & PLACE_JUMP);
            p[kept++] = r;
        }
    }
    sort(p, kept, dbgless, scratch);
    out->len = beg + kept;
}

// The most places a module may have: a row's each, and one for each byte
// of its code that may be a loop.
static iz dbgmost(LineInfo *li, Str wasm)
{
    iz n = li->rows.len;
    for (iz i = 0; i < li->funcs.len; i++) {
        for (iz k = li->funcs[i].beg; k < (iz)li->funcs[i].end; k++) {
            n += wasm[k] == WASM_LOOP;
        }
    }
    return n;
}

struct DbgSize {
    iz perm;
    iz scratch;
};

static DbgSize dbgsize(iz most)
{
    DbgSize r = {};
    r.perm    = most*(iz)sizeof(DbgPlace) + 4096;
    r.scratch = most*(2*(iz)sizeof(DbgPlace) + 4) + 4096;
    return r;
}

// A debug module's places, in order. The arenas have dbgsize of most,
// dbgmost's.
static Slice<DbgPlace> dbgplaces(Arena *perm, Arena scratch, LineInfo *li, swashm_Module *m,
                                 iz most)
{
    DbgCode c = {li, m, dbgbytes(m), (i64)1<<28, {}, 0};
    Slice<DbgPlace> all = {};
    all.data = alloc<DbgPlace>(&scratch, most);
    all.cap  = most;
    for (iz i = 0; i < li->funcs.len; i++) {
        c.f    = li->funcs[i];
        c.last = 0;
        dbgfunc(&c, &all, scratch);
    }
    Slice<DbgPlace> r = {};
    r.data = alloc<DbgPlace>(perm, all.len);
    r.len  = r.cap = all.len;
    if (all.len) {
        copybytes(r.data, all.data, all.len*(iz)sizeof(DbgPlace));
    }
    return r;
}

// The first place at an offset or after it, null if there is none.
static DbgPlace *dbgplacefrom(Slice<DbgPlace> places, i64 at)
{
    iz lo = 0;
    for (iz hi = places.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if (places[mid].at < at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo<places.len ? &places[lo] : 0;
}

static DbgPlace *dbgplaceat(Slice<DbgPlace> places, i64 at)  // null if none is
{
    DbgPlace *p = dbgplacefrom(places, at);
    return p && p->at==at ? p : 0;
}

// Whether the function that holds an offset has places, and so is the
// plugin's own.
static b32 dbgmine(LineInfo *li, Slice<DbgPlace> places, i64 off)
{
    iz        f = linefunc(li, (iz)off);
    DbgPlace *p = f<0 ? 0 : dbgplacefrom(places, li->funcs[f].beg);
    return p && p->at<li->funcs[f].end;
}

// The row whose line is in effect at an offset, the line before for code
// without one; null if none is known.
static LineRow *dbgwhere(LineInfo *li, iz off)
{
    LineRow *r = linerowat(li, off);
    iz       f = r ? linefunc(li, off) : -1;
    for (; r && !r->line; r--) {
        if (r==li->rows.data || r[-1].at<li->funcs[f].beg || r[-1].flags&LINE_END) {
            return 0;
        }
    }
    return r;
}


// Breakpoints

// Whether a line, by its text, is one whose code only jumps where it has
// a branch alone: an else, which ends the arm before it, or a loop
// without a condition, which goes back to its start.
static b32 dbgjumps(Str text)
{
    static Str words[] = {"else", "for", "while", "loop", "do"};
    for (; text.len && (whitespace(text[0]) || text[0]=='}'); text = cuthead(text, 1)) {}
    b32 r = 0;
    for (iz i = 0; i < countof(words); i++) {
        Str rest = cuthead(text, words[i].len<text.len ? words[i].len : text.len);
        r |= startswith(text, words[i]) && !(rest.len && (alnum(rest[0]) || rest[0]=='_'));
    }
    return r;
}

// How far above a function's first row a line may be, by its text, and be
// of the function's head, which line info has no word of. The row is that
// of its brace or, if it needs no frame, of its first statement. A head
// begins with a type and a name, and its parameters may go on for some
// lines. 0 for a line that is of none.
static i32 dbghead(Str text)
{
    text = trim(text);
    if (!text.len || startswith(text, "//") || startswith(text, "/*") || text[0]=='*' ||
            text[0]=='#' || text[text.len-1]==';' || text[text.len-1]=='}') {
        return 0;
    }
    iz  n     = 0;  // of the words and stars it begins with
    i32 words = 0;
    for (; n<text.len && (alnum(text[n]) || text[n]=='_' || text[n]=='*' || text[n]==' '); n++) {
        words += text[n]!=' ' && (!n || text[n-1]==' ');
    }
    b32 type = words>1 && !startswith(text, "return ") && !startswith(text, "else ");
    return !type || (n<text.len && text[n]!='(') ? 2 : text[text.len-1]==',' ? 8 : 3;
}

// Where a breakpoint on a line goes, by the line's text: there if a
// statement of it begins somewhere, else the next line that has one in
// the same function, the innermost that holds it: from its first row's
// line on, as the calls inlined in it may be of any. A line outside all
// may be of one that is only inlined, so goes to the next if that is
// near. 0 for nowhere.
static i32 dbgsettle(LineInfo *li, Slice<DbgPlace> places, i32 file, i32 line, Str text)
{
    b32 any = 0;
    b32 all = 1;  // of its places only jump
    for (iz i = 0; i < places.len; i++) {
        if (places[i].file==file && places[i].line==line && places[i].flags&PLACE_BREAK) {
            any  = 1;
            all &= !!(places[i].flags & PLACE_JUMP);
        }
    }
    if (any && !(all && dbgjumps(text))) {
        return line;
    }

    i32      head = dbghead(text);
    LineFunc best = {};
    i64      size = I64MAX;
    i64      most = (i64)line + 2;  // the last to go to from outside, none that
                                    // another function begins before
    for (iz i = 0, k = 0; i < li->funcs.len; i++) {
        i64 lo = 0;
        i64 hi = 0;
        for (; k<li->rows.len && li->rows[k].at<li->funcs[i].beg; k++) {}
        for (; k<li->rows.len && li->rows[k].at<li->funcs[i].end; k++) {
            LineRow *r = &li->rows[k];
            if (r->line && !(r->flags & LINE_END)) {
                lo = lo ? lo : r->file==file ? (i64)r->line : (i64)I64MAX;
                hi = r->file==file && r->line>hi ? r->line : hi;
            }
        }
        most = lo>line && lo<=most ? lo - 1 : most;
        lo   = hi && line<lo && line>=lo-head ? line : lo;
        if (lo<=line && line<=hi && hi-lo<size) {
            best = li->funcs[i];
            size = hi - lo;
        }
    }
    i32 next = 0;
    i32 far  = 0;  // the last line so far: a jump to one before only goes back
    for (iz i = 0; i < places.len; i++) {
        DbgPlace *p = &places[i];
        if (best.end && (p->at<best.beg || p->at>=best.end)) {
            continue;
        } else if (p->file==file && p->flags&PLACE_BREAK) {
            b32 back = best.end && p->flags&PLACE_JUMP && p->line<far;
            far  = p->line>far ? p->line : far;
            next = p->line>line && !back && (!next || p->line<next) ? p->line : next;
        }
    }
    return best.end || next<=most ? next : 0;
}

enum : iz { DBG_TEXT = 200 };  // bytes kept of a breakpoint's line

// A line's text as a breakpoint keeps it: without the space around it,
// and no more than its beginning.
static Str dbgtext(Str line)
{
    return trim(utf8head(trim(line), DBG_TEXT));
}

// The line nearest to a line whose text, as a breakpoint keeps it, is
// text: where a breakpoint set there is once the file has been edited. 0
// if none is, or for no text.
static i32 dbgfollow(Str file, i32 line, Str text)
{
    i32 best = 0;
    i32 n    = 0;
    text = dbgtext(text);
    for (Str rest = file; rest.len && text.len;) {
        Cut c = cut(rest, '\n');
        rest = c.tail;
        n++;
        i32 d = n<line ? line - n : n - line;
        i32 b = best<line ? line - best : best - line;
        if ((!best || d<b) && dbgtext(c.head)==text) {
            best = n;
        } else if (best && n>line && d>=b) {
            break;
        }
    }
    return best;
}


// Steps

// A frame amid a line.
struct DbgLine {
    iz  depth;  // of the frames that are Wasm's, 0 for none
    i32 func;
    i32 file;
    i32 line;
    i64 at;     // where it was last, a caller at its call; I64MAX once it
                // has left the line, or begun it again
};

// A step under way, by the frame it began in: the innermost whose
// function has places, which a stop in a library's function is not in.
struct DbgStep {
    i32     how;   // SWASHM_STEP_*, 0 for none
    b32     rest;  // it is a call that only goes on, which won't stop for it
    b32     gone;  // that frame is gone, and others called since
    DbgLine in;    // that frame
    DbgLine up;    // and the nearest of its callers with places
};

// Whether a place that a call came to is more of the line that the step's
// frame, or its caller, is amid. The code of a line may be in pieces, each
// a statement, as Rust's is about a check and C++'s about an &&, of which
// only the first is to stop it.
static b32 dbgmore(DbgStep *s, iz depth, i32 func, DbgPlace *place)
{
    DbgLine *f = depth==s->up.depth ? &s->up : &s->in;
    if (!place || depth!=f->depth || func!=f->func || (s->gone && f==&s->in)) {
        return 0;
    }
    b32 r = place->line==f->line && place->file==f->file && place->at>f->at;
    f->at = r ? (i64)place->at : (i64)I64MAX;
    return r;
}

// What a step does at a site it came to, the place of a line or not
// (null), more of its line or not, at a depth, in a function, whose first
// site it may be. Returns SWASHM_STEP_NONE to stop there, else how to go
// on. It stops as another line begins in its frame, in one it steps into,
// or in a caller with places. Those between are others' code, and may
// call on, at any depth. A step out goes over what is left of its line
// first, since only by that is it known whether a breakpoint it comes to
// there is for more of the line.
static i32 dbgmove(DbgStep *s, iz depth, i32 func, DbgPlace *place, b32 more, b32 first)
{
    if (depth <= s->up.depth) {
        return SWASHM_STEP_NONE;
    }
    s->gone |= depth<s->in.depth || (depth==s->in.depth && (first || func!=s->in.func));
    b32 inner = depth>s->in.depth || s->gone;  // in a frame it may step into
    if (s->how==SWASHM_STEP_OUT || (inner && s->how!=SWASHM_STEP_INTO)) {
        return inner || (place && !more) ? SWASHM_STEP_OUT : SWASHM_STEP_OVER;
    }
    b32 line = place && (inner || place->line!=s->in.line || place->file!=s->in.file);
    return line ? (i32)SWASHM_STEP_NONE : s->how;
}


// The arguments of a run, a call of the user's own (DbgRun)

// An object for a person to edit, each of its members on a line. Null if
// it is none.
static Str dbgspread(Arena *a, Json *obj)
{
    if (obj->type != JSON_OBJECT) {
        return {};
    } else if (!obj->child) {
        return "{}";
    }
    Buf b(a, 1<<10);
    putbyte(&b, '{');
    for (Json *m = obj->child; m; m = m->next) {
        JsonOut w = {&b};
        print(&b, "\n  ");
        printjsonstr(&b, m->key);
        print(&b, ": ");
        putjson(&w, m);
        print(&b, m->next ? Str(",") : Str("\n}"));
    }
    return finish(&b);
}

static Str dbgtype(Json *param)  // a parameter's, the first if it may be several
{
    Json *t = jsonget(param, "type");
    return jsonstr(t->type==JSON_ARRAY ? jsonat(t, 0) : t);
}

static b32 dbgneeds(Json *schema, Str param)
{
    Json *k = jsonget(schema, "required")->child;
    for (; k && !(k->type==JSON_STRING && k->str==param); k = k->next) {}
    return k != 0;
}

// What a tool may be called with, by its parameters' JSON Schema: an
// object of those it must have, each with its default, else the first
// value that the schema has of it, else an empty one of its type; and the
// names and types of the rest.
struct DbgInput {
    Str args;
    Str more;
};

enum : i32 { DBG_PARAMS = 256 };  // looked at, of a tool's

static DbgInput dbginput(Arena *a, Json *schema)
{
    DbgInput r    = {};
    Json    *all  = jsonget(schema, "properties");
    Json    *head = all->type==JSON_OBJECT ? all->child : 0;
    b32      any  = 0;
    i32      n    = 0;
    Buf      b(a, 1<<10);
    for (Json *p = head; p && n<DBG_PARAMS; p = p->next, n++) {
        if (!dbgneeds(schema, p->key)) {
            continue;
        }
        print(&b, any ? Str(",\n  ") : Str("{\n  "));
        printjsonstr(&b, p->key);
        print(&b, ": ");
        any = 1;

        JsonOut w = {&b};
        Str     t = dbgtype(p);
        Json   *v = jsonget(p, "default");
        v = v->type==JSON_MISSING ? jsonat(jsonget(p, "enum"), 0) : v;
        v = v->type==JSON_MISSING ? jsonat(jsonget(p, "examples"), 0) : v;
        if (v->type != JSON_MISSING) {
            putjson(&w, v);
        } else if (t=="integer" || t=="number") {
            putint(&w, 0);
        } else if (t == "boolean") {
            putbool(&w, 0);
        } else if (t=="array" || t=="object") {
            t=="array" ? putarray(&w) : putobject(&w);
            putend(&w);
        } else {
            putstr(&w, "");
        }
    }
    print(&b, any ? Str("\n}") : Str("{}"));
    r.args = finish(&b);

    Buf m(a, 256);
    n = 0;
    for (Json *p = head; p && n<DBG_PARAMS; p = p->next, n++) {
        if (!dbgneeds(schema, p->key)) {
            print(&m, m.len ? Str(", ") : Str{});
            print(&m, p->key);
            print(&m, dbgtype(p).len ? Str(" (") : Str{});
            print(&m, dbgtype(p));
            print(&m, dbgtype(p).len ? Str(")") : Str{});
        }
    }
    r.more = finish(&m);
    return r;
}


// The state of debugging a plugin
//
// Kept by the engine by the plugin's name, since a Plugin goes as its
// new build takes its place. A stop is its build's (PlugHalt).

enum : i64 {
    DBG_BREAKS = 128,          // a plugin's breakpoints, at most
    DBG_NAME   = 256,          // bytes told of a function's name
    DBG_CALLS  = 32,           // calls whose arguments are kept,
    DBG_ARGS   = 64 << 10,     // of so many bytes at most,
    DBG_INPUT  = 2*DBG_ARGS,   // and a run's, which may be those spread
    DBG_SHOWN  = 64 << 10,     // bytes kept of a run's reply,
    DBG_RUNWHY = 8 << 10,      // and of why it failed
    DBG_FRAMES = 128,          // a stop's frames kept, the innermost
    DBG_WHY    = 512,          // bytes kept of why a call failed
    DBG_SOURCE = 4 << 20,      // bytes read of a source, for breakpoints to follow
    DBG_WAIT   = 2 * 1000000,  // os_ticks a build waits for its sources at most
};

enum : i32 {              // an instance's marks, past Swashm's
    MARK_POINT = 1 << 2,  // a breakpoint
    MARK_ONCE  = 1 << 3,  // the line its call is to run to
};

// Why a call stopped.
enum : i32 {
    HALT_NONE,
    HALT_BREAK,   // at a breakpoint
    HALT_LINE,    // at the line it was to run to
    HALT_STEP,    // its step ended
    HALT_PAUSE,   // as asked, wherever it was
    HALT_ENTRY,   // at the first line of a load that had failed
    HALT_TRAP,    // it trapped, or threw what nothing catches: it has ended
};

static Str halts[] = {"", "breakpoint", "line", "step", "pause", "entry", "trap"};

struct DbgBreak {
    i64 id;
    Str source;  // the file, as its line info names it
    Str file;    // where it is on this computer, or null
    Str text;    // the line's (dbgtext)
    i32 line;
    b32 off;
};

// A breakpoint in a build: the line that it stops at, 0 for none.
struct DbgPoint {
    i64 id;
    i32 file;  // in its LineInfo.files
    i32 line;
    b32 off;
};

// The latest arguments of a call of one of its tools, or of a call that it
// judged, in a region of its own.
struct DbgCall {
    DbgCall *next;
    b32      judge;
    Str      name;    // the tool, or that of the call judged
    Str      args;    // as JSON; null if they were too long to keep
    Region  *region;  // which this is in
};

// A call of the user's own, one at a time: of a tool, or its judging of a
// call. Once it is over, how that went.
struct DbgRun {
    i64     id;       // 0 for none yet
    b32     judge;
    b32     waits;    // for a build that loads
    b32     over;
    Str     name;
    Str     args;
    Str     sid;      // the session that it acts for, null for none
    i32     verdict;  // a judgment's: PLUG_*
    i32     code;     // a tool's return
    Str     why;      // it failed: why, else null
    Str     reply;    // DBG_SHOWN bytes of it at most,
    i64     replied;  // of so many
    Str     display;  // a tool's, likewise
    i64     fuel;     // spent
    i64     busy;     // and the µs it ran
    Region *region;   // the strings',
    Arena   mem;      // and the rest of it
};

struct PlugDebug {
    PlugDebug      *next;
    Str             name;
    b32             on;
    b32             stopnext;  // its next call stops at its first line
    b32             entry;     // as it begins again, having failed
    i64             changes;   // its breakpoints', which its builds heed (plugpoints)
    i64             serial;    // moves on as anything a window shows does
    i64             loads;     // and this, as a build of it comes or goes
    Stat            map;       // the source map its latest load had, if any
    i64             stops;     // so far: each is known by its number
    i64             ids;       // its breakpoints'
    i32             reads;     // sources being read (plugfollow),
    i64             readby;    // for which no build waits past this
    Slice<DbgBreak> breaks;
    Region         *region;    // the breakpoints'
    DbgCall        *calls;     // the latest first,
    i64             called;    // of so many seen
    DbgRun          run;
};

struct PlugSlot;

// A build's stop, one at a time. A trap's frames are kept as it stops,
// for its call has ended.
struct PlugHalt {
    PlugSlot          *slot;     // whose call stopped, null for none
    i32                kind;     // HALT_*
    i64                number;
    i64                at;       // in os_ticks
    b32                again;    // the call had stopped before
    iz                 depth;    // its frames
    iz                 nframes;  // and those kept
    swashm_DebugFrame *frames;   // DBG_FRAMES
};

// Keep a call's arguments, for the user to run it again.
static void dbgcalled(Os *os, PlugDebug *d, b32 judge, Str name, Str args)
{
    if (!d || name.len>DBG_NAME) {
        return;
    }
    DbgCall **at = &d->calls;
    for (i32 n = 1; *at && !((*at)->judge==judge && (*at)->name==name); n++) {
        if (n==DBG_CALLS && !(*at)->next) {
            break;  // the one longest ago makes room
        }
        at = &(*at)->next;
    }
    DbgCall *c = *at;
    Region  *r = c ? c->region : os_reserve(os, DBG_ARGS + (4<<10));
    if (!r) {
        return;  // as if it weren't seen
    }
    *at = c ? c->next : 0;
    Arena a = newarena(r);
    c = alloc<DbgCall>(&a);
    c->region = r;
    c->judge  = judge;
    c->name   = clone(&a, name);
    c->args   = args.len<=DBG_ARGS ? clone(&a, args) : Str{};
    c->next   = d->calls;
    d->calls  = c;
    d->called++;
    d->serial += d->on != 0;
}

// Replace its breakpoints, copied to a region of their own.
static void dbgkeep(Os *os, PlugDebug *d, Slice<DbgBreak> breaks, Arena scratch)
{
    Slice<DbgBreak> t = {};
    for (iz i = 0; i < breaks.len; i++) {
        DbgBreak b = breaks[i];
        b.source = clone(&scratch, b.source);  // from d's region, it may be
        b.file   = b.file.data ? clone(&scratch, b.file) : Str{};
        b.text   = clone(&scratch, b.text);
        t = push(&scratch, t, b);
    }
    if (!d->region && !(d->region = os_reserve(os, (iz)16 << 20))) {
        os_oom();
    }
    Arena a = newarena(d->region);
    d->breaks = {};
    for (iz i = 0; i < t.len; i++) {
        DbgBreak b = t[i];
        b.source = clone(&a, b.source);
        b.file   = b.file.data ? clone(&a, b.file) : Str{};
        b.text   = clone(&a, b.text);
        d->breaks = push(&a, d->breaks, b);
    }
    d->changes++;
    d->serial++;
}

// Move the breakpoints of a file to where their lines are now, by its
// text.
static void dbgfollowed(PlugDebug *d, Str file, Str text)
{
    for (iz i = 0; i < d->breaks.len; i++) {
        DbgBreak *b    = &d->breaks[i];
        i32       line = b->file==file ? dbgfollow(text, b->line, b->text) : 0;
        if (line && line!=b->line) {
            b->line = line;
            d->changes++;
            d->serial++;
        }
    }
}
