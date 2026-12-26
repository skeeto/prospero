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
    PLACE_TURN  = 1<<2,  // in dbgfunc: a loop's turn, by the call it leads to
};

// A site where a statement of a line of the plugin's own begins. Where an
// inlined call's code begins, the line that calls it does too, before the
// callee's own: a site may have a place for each call it is in, the
// outermost first.
struct DbgPlace {
    u32 at;         // its offset in the module's file
    i32 line;
    i32 file;       // in LineInfo.files
    u32 col   : 24;
    u32 flags : 8;  // PLACE_*
    i32 call;       // the call whose line it is, in DwInfo.calls, or -1
    i32 scope;      // and the function, in dbgscopes' list
};

enum : u8 {
    WASM_UNREACHABLE = 0x00, WASM_BLOCK = 0x02, WASM_LOOP = 0x03, WASM_IF = 0x04,
    WASM_ELSE = 0x05, WASM_TRY = 0x06, WASM_THROW = 0x08, WASM_RETHROW = 0x09,
    WASM_THROWREF = 0x0a, WASM_END = 0x0b, WASM_BR = 0x0c, WASM_BRTABLE = 0x0e,
    WASM_RETURN = 0x0f, WASM_TAILCALL = 0x12, WASM_TAILINDIRECT = 0x13, WASM_TAILREF = 0x15,
    WASM_DELEGATE = 0x18, WASM_TRYTABLE = 0x1f, WASM_LOCALSET = 0x21, WASM_LOCALTEE = 0x22,
};


// Places

static Str dbgbytes(swashm_Module *m)  // its file's
{
    swashm_Str b = swashm_debuginfo(m).bytes;
    return {(u8 *)b.data, (iz)b.len};
}

struct DbgEntry {
    u32 at;     // where the code of an inlined call begins, or a later part
    i32 call;   // of it, past code that isn't its own
    u32 loop;   // the loop that leads to it alone, which begins it; else 0
    b32 part;   // it is a later part,
    b32 parts;  // or others follow it
};

enum : u8 {              // of an inlined call, in dbgfunc
    CALL_BEGUN  = 1<<0,  // a row of its own was come to
    CALL_PLACED = 1<<1,  // its line has its place
};

struct DbgCode {
    LineInfo       *li;
    DwInfo         *d;
    swashm_Module  *m;
    Str             wasm;     // the module's file
    i64             work;     // steps left, past one a row
    LineFunc        f;        // the function at hand
    iz              last;     // its last site, 0 until that is looked for
    Slice<DbgEntry> entries;  // those of the functions to come
    u8             *calls;    // CALL_* of each call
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
// else at the start only ends the arm before it. With once, a loop's own
// site will do, which isn't come to again as it turns.
static iz dbgsite(DbgCode *c, iz at, b32 once = 0)
{
    for (iz k = dbgnext(c, at); k>=0 && c->work>0; k = dbgnext(c, k+1)) {
        u8 op = c->wasm[k];
        if (op!=WASM_BLOCK && (op!=WASM_LOOP || once) && op!=WASM_END &&
                (op!=WASM_ELSE || k!=at)) {
            return k;
        }
    }
    return dbglast(c);
}

// Where an instruction after which the code doesn't go on ends, 0 for
// one of the rest.
static iz dbgleaves(DbgCode *c, iz at)
{
    DwCur k = {c->wasm, at+1};
    switch (c->wasm[at]) {
    case WASM_UNREACHABLE: case WASM_THROWREF: case WASM_RETURN:
        break;
    case WASM_BR: case WASM_THROW: case WASM_RETHROW: case WASM_TAILCALL: case WASM_TAILREF:
        dwuleb(&k);
        break;
    case WASM_TAILINDIRECT:
        dwuleb(&k);
        dwuleb(&k);
        break;
    case WASM_BRTABLE:
        for (u64 n = dwuleb(&k)+1; n && !k.bad && c->work>0; n--, c->work--) {
            dwuleb(&k);
        }
        break;
    default:
        return 0;
    }
    return k.bad ? 0 : k.at;
}

// Whether a site is come to by a branch alone, not from the code before.
static b32 dbglanded(DbgCode *c, iz at)
{
    iz k = at - 1;
    for (; k>=(iz)c->f.beg && k>at-64 && c->work>0 && dbgnext(c, k)!=k; k--) {}
    return k>=(iz)c->f.beg && (c->wasm[k]==WASM_ELSE || c->wasm[at]==WASM_ELSE || dbgleaves(c, k));
}

// Whether a loop is an inlined call's own, whose code begins at an offset
// in it: all from there on is the call's. No if that isn't known.
static b32 dbgloopof(DbgCode *c, iz loop, iz from, i32 call)
{
    i32 deep = 0;  // blocks begun
    for (iz k = loop; k>=0 && c->work>0;) {
        u8 op = c->wasm[k];
        deep += op==WASM_BLOCK || op==WASM_LOOP || op==WASM_IF || op==WASM_TRY || op==WASM_TRYTABLE;
        deep -= op==WASM_END || op==WASM_DELEGATE;
        if (deep <= 0) {
            return 1;
        } else if (op!=WASM_END && k>=from && !dwwithin(c->d, dwcallat(c->d, k), call)) {
            return 0;
        }
        iz next = dbgnext(c, k+1);
        iz gone = dbgleaves(c, k);
        for (; gone && gone<(next<0 ? (iz)c->f.end : next); gone++) {
            // What can't run has no sites: ends, as compilers have it
            if (c->wasm[gone]!=WASM_END && c->wasm[gone]!=WASM_ELSE) {
                return 0;
            }
            deep -= c->wasm[gone] == WASM_END;
            if (deep <= 0) {
                return 1;
            }
        }
        k = next;
    }
    return 0;
}

// Where a function goes on after a call it made, in the same way: in the
// call's line if that has more to do, else in another.
static iz dbgafter(LineInfo *li, swashm_Module *m, i64 call)
{
    DbgCode c = {li, 0, m, dbgbytes(m), (i64)1<<24, li->funcs[linefunc(li, (iz)call)], 0, {}, 0};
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

static b32 dbgless(DbgPlace *a, DbgPlace *b)  // the outer calls come first
{
    return a->at!=b->at ? a->at<b->at : a->call<b->call;
}

static b32 dbglineless(DbgPlace *a, DbgPlace *b)
{
    return a->file!=b->file ? a->file<b->file
         : a->line!=b->line ? a->line<b->line
         : a->call!=b->call ? a->call<b->call : a->at<b->at;
}

static b32 dbgentryless(DbgEntry *a, DbgEntry *b)
{
    return a->at!=b->at ? a->at<b->at : a->call<b->call;
}

static iz dbgentrymost(DwInfo *d)
{
    return d->calls.len + d->spans.len;
}

// Where each inlined call's code begins, and the later parts of those in
// several, which optimized code has, up to dbgentrymost; in order.
static Slice<DbgEntry> dbgentries(Arena *a, DwInfo *d)
{
    Slice<DbgEntry> r = {};
    r.cap  = dbgentrymost(d);
    r.data = alloc<DbgEntry>(a, r.cap);
    i32 *last = alloc<i32>(a, d->calls.len);  // each call's entry so far, from 1
    iz   left = d->spans.len;                 // of the parts
    i32  had  = -1;                           // the call before
    for (iz i = 0; i < d->spans.len; had = d->spans[i++].call) {
        for (i32 c = d->spans[i].call; dwinlined(d, c); c = d->calls[c].up) {
            b32 part = last[c] != 0;
            if (part && (!left || dwwithin(d, had, c))) {
                break;  // so are those that it is in
            }
            left -= part;
            if (part) {
                r[last[c]-1].parts = 1;
            }
            DbgEntry e = {};
            e.at   = d->spans[i].at;
            e.call = c;
            e.part = part;
            r.data[r.len++] = e;
            last[c] = (i32)r.len;
        }
    }
    sort(r.data, r.len, dbgentryless, *a);
    return r;
}

// The inlined call that the code from a site on is for, null if for none:
// clang gives no line to what stores such a call's arguments, so the line
// in effect there is an earlier one's.
static DbgEntry *dbgargs(DbgCode *c, iz at)
{
    iz lo = 0;
    for (iz hi = c->entries.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)c->entries[mid].at <= at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (; lo<c->entries.len && c->entries[lo].part && c->work>0; lo++) {
        c->work--;
    }
    iz n = linefirst(c->li, at+1);
    c->work -= DBG_FIND;
    if (lo==c->entries.len || c->entries[lo].at>=c->f.end ||
            (n<c->li->rows.len && c->li->rows[n].at<c->entries[lo].at)) {
        return 0;
    }
    DwCall *k = &c->d->calls[c->entries[lo].call];
    b32 own = k->line && k->file>=0 && c->li->files[k->file].own;
    return own && k->up==dwcallat(c->d, at) ? &c->entries[lo] : 0;
}

// Add the function's places, one for each row, loop and call at most. A
// statement's place is where its row's code begins to do something, if
// the line in effect there is still its own: a break has a row at its
// loop's end too, which isn't the break's alone. The line before stays in
// effect over code without one. A loop's turn begins a line as well, for
// steps alone: a for may have no other row for it, as Rust's over a range
// or C's without a last part, and MoonBit's map has none for its
// condition. So does an inlined call the line it is on, which may have no
// other code, and seldom has a row for it. The first row of such a call's
// own begins a statement whether it is marked so or not: clang marks none
// that is on the line of the row before, as a call of a call's is.
static void dbgfunc(DbgCode *c, Slice<DbgPlace> *out, Arena scratch)
{
    LineInfo *li   = c->li;
    DwInfo   *d    = c->d;
    LineRow  *rows = li->rows.data;
    iz        pe   = lineprologue(li, linefunc(li, c->f.beg));
    iz        skip = 0;
    for (; skip<c->entries.len && c->entries[skip].at<c->f.beg; skip++) {}
    c->entries.data += skip;
    c->entries.len  -= skip;
    if (pe < 0) {
        return;  // it has no lines
    }
    iz lo  = linefirst(li, pe);
    iz hi  = linefirst(li, c->f.end);
    iz own = lo;
    for (; own<hi && !dbgown(li, rows+own); own++) {}
    if (own==hi && !(c->entries.len && c->entries[0].at<c->f.end)) {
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
        LineRow *of   = 0;  // the statement's row
        iz       turn = 0;  // or the loop
        iz       at   = -1;
        if (i < hi) {
            of = &rows[i++];
            if (!dbgown(li, of)) {
                continue;
            }
            i32 in    = dwcallat(d, of->at);
            b32 first = dwinlined(d, in) && !(c->calls[in] & CALL_BEGUN);
            c->work  -= DBG_FIND;
            if (first) {
                c->calls[in] |= CALL_BEGUN;
            } else if (!(of->flags & LINE_STMT)) {
                continue;
            }
            at = dbgsite(c, of->at);
            if (c->wasm[at] == WASM_BR) {
                of = &rows[dbgbeside(c, lo, i-1, hi)];
                at = dbgsite(c, of->at);
            }
        } else {
            turn = loop;
            at   = dbgsite(c, loop+1);
            loop = dbgloop(c, loop+1);
        }
        iz e = at<0 ? -1 : linefirst(li, at+1) - 1;
        e = e<lo ? -1 : eff[e-lo];
        if (e<0 || !dbgown(li, rows+e) || (of && !dbgsame(of, rows+e))) {
            continue;
        }
        // Past the end of a loop, or begun one, it may be for a call
        b32       bare = (iz)rows[e].at<at && (!of || c->wasm[of->at]==WASM_END);
        DbgEntry *n    = bare ? dbgargs(c, at) : 0;
        DwCall   *k    = n ? &d->calls[n->call] : 0;
        if (k && of && (k->line!=of->line || k->file!=of->file)) {
            continue;
        } else if (k && !of && dbgloopof(c, turn, n->at, n->call)) {
            n->loop = n->loop ? n->loop : (u32)turn;
            continue;
        } else if (!k && !of && dwcallat(d, rows[e].at)!=dwcallat(d, at)) {
            continue;  // the line is of another's code
        }
        DbgPlace p = {};
        p.at    = (u32)at;
        p.line  = k ? k->line : rows[e].line;
        p.file  = k ? k->file : rows[e].file;
        p.col   = of ? of->col : k ? (u32)k->col & 0xffffff : 0;
        p.call  = dwcallat(d, at);
        p.flags = (of || k ? (u32)PLACE_BREAK : 0) | (k && !of ? (u32)PLACE_TURN : 0) |
                  (c->wasm[at]==WASM_BR ? (u32)PLACE_JUMP : 0);
        out->data[out->len++] = p;
    }
    for (iz i = 0; i<c->entries.len && c->entries[i].at<c->f.end && c->work>0; i++) {
        DbgEntry *e = &c->entries[i];
        DwCall   *k = &d->calls[e->call];
        b32       o = k->line && k->file>=0 && li->files[k->file].own;
        // Optimized code may begin one with the function
        iz        s = !o ? -1 : e->loop ? (iz)e->loop : dbgsite(c, (iz)e->at<pe ? pe : (iz)e->at, 1);
        u8       *f = &c->calls[e->call];
        // Of one in parts, the first that does more than branch, and those
        // that no code before leads to, as in an if's other arm
        b32       b = (e->parts && s>=0 && c->wasm[s]==WASM_BR) ||
                      (*f&CALL_PLACED && s>=0 && !dbglanded(c, (iz)e->at));
        if (s>=0 && !b && (e->loop || dwwithin(d, dwcallat(d, s), e->call))) {
            *f |= CALL_PLACED;
            DbgPlace p = {};
            p.at    = (u32)s;
            p.line  = k->line;
            p.file  = k->file;
            p.col   = (u32)k->col & 0xffffff;
            p.flags = PLACE_BREAK;
            p.call  = k->up;
            out->data[out->len++] = p;
        }
    }

    // One for each site. A line's breakpoint takes its first statement and
    // those in that one's column: its copies, as unrolling a loop makes.
    // One that only jumps, as back to a loop's condition, counts if all do.
    // Each inlined call has its own.
    DbgPlace *p    = out->data + beg;
    iz        n    = out->len - beg;
    iz        kept = 0;
    sort(p, n, dbglineless, scratch);
    for (iz i = 0; i < n;) {
        iz  end = i;
        i32 col = -1;
        b32 all = 1;  // of them only jump
        for (iz k = i; k<n && p[k].file==p[i].file && p[k].line==p[i].line &&
                p[k].call==p[i].call; k++) {
            all &= !(p[k].flags&PLACE_BREAK) || p[k].flags&PLACE_JUMP;
        }
        u32 skip = all ? 0 : (u32)PLACE_JUMP;
        for (; end<n && p[end].file==p[i].file && p[end].line==p[i].line &&
                p[end].call==p[i].call; end++) {
            b32 may = p[end].flags&PLACE_BREAK && !(p[end].flags & skip);
            col = col<0 && may ? (i32)p[end].col : col;
        }
        while (i < end) {
            DbgPlace r = p[i];
            b32      b = 0;
            u32      t = PLACE_TURN;
            for (; i<end && p[i].at==r.at; i++) {
                b32 may = p[i].flags&PLACE_BREAK && !(p[i].flags & skip);
                b |= may && (i32)p[i].col==col;
                t &= p[i].flags;
            }
            r.flags = ((b ? (u32)PLACE_BREAK : 0) | (r.flags & PLACE_JUMP) | t) & 0xff;
            p[kept++] = r;
        }
    }
    sort(p, kept, dbgless, scratch);

    // Nor has a site two lines of one call: a statement goes before the
    // call that a loop leads to
    n = 0;
    for (iz i = 0; i < kept; i++) {
        b32 same = n && p[n-1].at==p[i].at && p[n-1].call==p[i].call;
        if (!same || p[n-1].flags&PLACE_TURN) {
            n -= same;
            p[n++] = p[i];
        }
    }
    for (iz i = 0; i < n; i++) {
        p[i].flags &= (PLACE_BREAK|PLACE_JUMP);
    }
    out->len = beg + n;
}

// The most places a module may have: a row's each, a call's and its
// parts', and one for each byte of its code that may be a loop.
static iz dbgmost(LineInfo *li, DwInfo *d, Str wasm)
{
    iz n = li->rows.len + dbgentrymost(d);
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

// Lines of one function, wherever its code is: by itself, or inlined.
struct DbgScope {
    i32 file;
    i32 lo;    // 0 for none
    i32 hi;
};

static DbgSize dbgsize(iz most, LineInfo *li, DwInfo *d)
{
    DbgSize r = {};
    r.perm    = most*(iz)sizeof(DbgPlace) + 4096 +
                (li->funcs.len + d->calls.len)*(iz)sizeof(DbgScope);
    r.scratch = most*(2*(iz)sizeof(DbgPlace) + 4) + 4096 +
                dbgentrymost(d)*(2*(iz)sizeof(DbgEntry) + 8);
    return r;
}

// A debug module's places, in order. The arenas have dbgsize of most,
// dbgmost's.
static Slice<DbgPlace> dbgplaces(Arena *perm, Arena scratch, LineInfo *li, DwInfo *d,
                                 swashm_Module *m, iz most)
{
    DbgCode c = {li, d, m, dbgbytes(m), (i64)1<<28, {}, 0, dbgentries(&scratch, d), 0};
    c.calls = alloc<u8>(&scratch, d->calls.len);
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

static b32 dbgintless(i32 *a, i32 *b)
{
    return *a < *b;
}

static void dbgwiden(DbgScope *s, LineRow *r)  // over a row's line too
{
    if (!s->lo) {
        s->file = r->file;
        s->lo   = r->line;
    }
    s->hi = r->file==s->file && r->line>s->hi ? r->line : s->hi;
}

// The lines of each function of the module, then of each that is inlined,
// for dbgsettle; and which of them each place is in. A function's count
// from its first row's, not from the least, and an inlined one's from
// where it is declared. A line's code in an inlined call is the callee's.
static Slice<DbgScope> dbgscopes(Arena *perm, Arena scratch, LineInfo *li, DwInfo *d,
                                 Slice<DbgPlace> places)
{
    iz   nfuncs = li->funcs.len;
    iz   ncalls = d->calls.len;
    iz   n      = 0;
    i32 *origin = alloc<i32>(&scratch, ncalls);
    for (iz i = 0; i < ncalls; i++) {
        if (dwinlined(d, (i32)i) && d->calls[i].origin) {
            origin[n++] = d->calls[i].origin;
        }
    }
    sort(origin, n, dbgintless, scratch);
    iz kept = 0;
    for (iz i = 0; i < n; i++) {
        if (!kept || origin[kept-1]!=origin[i]) {
            origin[kept++] = origin[i];
        }
    }
    Slice<DbgScope> r = {};
    r.data = alloc<DbgScope>(perm, nfuncs + kept);
    r.len  = r.cap = nfuncs + kept;
    d->work = DW_LOOK;
    for (iz i = 0; i < kept; i++) {
        DwDecl k = dwdecl(d, li, origin[i]);
        r[nfuncs+i].file = k.file;
        r[nfuncs+i].lo   = k.file<0 ? 0 : k.line;
    }
    i32 *scope = alloc<i32>(&scratch, ncalls);  // each inlined call's, else -1
    for (iz i = 0; i < ncalls; i++) {
        iz lo = 0;
        for (iz hi = kept; lo < hi;) {
            iz mid = lo + (hi - lo)/2;
            if (origin[mid] < d->calls[i].origin) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        b32 one = dwinlined(d, (i32)i) && d->calls[i].origin;
        scope[i] = one ? (i32)(nfuncs + lo) : -1;
    }

    iz s = 0;  // the spans begun
    iz k = 0;
    iz p = 0;
    for (iz i = 0; i < nfuncs; i++) {
        LineFunc *f = &li->funcs[i];
        for (; k<li->rows.len && li->rows[k].at<f->beg; k++) {}
        for (; k<li->rows.len && li->rows[k].at<f->end; k++) {
            LineRow *row = &li->rows[k];
            for (; s<d->spans.len && d->spans[s].at<=row->at; s++) {}
            i32 call = s ? d->spans[s-1].call : -1;
            i32 of   = call<0 || scope[call]<0 ? (i32)i : scope[call];
            if (row->line && !(row->flags & LINE_END)) {
                dbgwiden(&r[of], row);
            }
        }
        for (; p<places.len && places[p].at<f->end; p++) {
            i32 call = places[p].call;
            places[p].scope = call<0 || scope[call]<0 ? (i32)i : scope[call];
        }
    }
    return r;
}

// The first place at an offset or after it, null if there is none; the
// first of those there.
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

// Where a step looks as the call at an offset has returned: at the first
// site that does something (dbgafter), or before that at a place. A loop
// that begins a call put inline has that at its own site, which it comes
// to but once.
static iz dbgreturned(LineInfo *li, swashm_Module *m, Slice<DbgPlace> places, i64 call)
{
    iz        at = dbgafter(li, m, call);
    DbgPlace *l  = dbgplacefrom(places, call+1);
    return l && (iz)l->at<at ? (iz)l->at : at;
}

static DbgPlace *dbgplaceat(Slice<DbgPlace> places, i64 at)  // null if none is
{
    DbgPlace *p = dbgplacefrom(places, at);
    return p && p->at==at ? p : 0;
}

// The place after one at the same site, null if there is none.
static DbgPlace *dbgdeeper(Slice<DbgPlace> places, DbgPlace *p)
{
    return p+1<places.data+places.len && p[1].at==p->at ? p+1 : 0;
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
static i32 dbgsettle(Slice<DbgScope> scopes, Slice<DbgPlace> places, i32 file, i32 line,
                     Str text)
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

    i32 head = dbghead(text);
    iz  best = -1;
    i64 size = I64MAX;
    i64 most = (i64)line + 2;  // the last to go to from outside, none that
                               // another function begins before
    for (iz i = 0; i < scopes.len; i++) {
        DbgScope *s = &scopes[i];
        if (!s->lo || s->file!=file) {
            continue;
        }
        i64 lo = s->lo;
        most = lo>line && lo<=most ? lo - 1 : most;
        lo   = line<lo && line>=lo-head ? line : lo;
        if (lo<=line && line<=s->hi && s->hi-lo<size) {
            best = i;
            size = s->hi - lo;
        }
    }
    i32 next = 0;
    i32 far  = 0;  // the last line so far: a jump to one before only goes back
    i32 call = -1;
    for (iz i = 0; i < places.len; i++) {
        DbgPlace *p = &places[i];
        if (best>=0 && p->scope!=best) {
            continue;
        } else if (p->file==file && p->flags&PLACE_BREAK) {
            far  = p->call==call ? far : 0;
            call = p->call;
            b32 back = best>=0 && p->flags&PLACE_JUMP && p->line<far;
            far  = p->line>far ? p->line : far;
            next = p->line>line && !back && (!next || p->line<next) ? p->line : next;
        }
    }
    return best>=0 || next<=most ? next : 0;
}

enum : iz { DBG_TEXT = 200 };  // bytes kept of a breakpoint's line

// A line's text as a breakpoint keeps it: without the space around it,
// and no more than its beginning.
static Str dbgtext(Str line)
{
    return trim(utf8head(trim(line), DBG_TEXT));
}

// Whether a line of a file that isn't UTF-8 is a breakpoint's text but for
// its bytes beyond ASCII, any run of which is as good as another: the text
// is as Files shows it, with windows-1252 and what isn't UTF-8 decoded.
static b32 dbglike(Str line, Str text)
{
    b32 odd = 0;
    for (iz i = 0; i<line.len && !odd;) {
        odd = utf8strict(line, &i) < 0;
    }
    iz i = 0;
    iz k = 0;
    line = trim(line);
    while (odd && i<line.len && k<text.len) {
        if (line[i]>=0x80 && text[k]>=0x80) {
            for (; i<line.len && line[i]>=0x80; i++) {}
            for (; k<text.len && text[k]>=0x80; k++) {}
        } else if (line[i++] != text[k++]) {
            return 0;
        }
    }
    // Its end may have been cut, where a character didn't fit, and then
    // the space there trimmed
    iz end = i;
    for (; end<line.len && whitespace(line[end]); end++) {}
    b32 cut = text.len+end-i > DBG_TEXT-4;
    return odd && k==text.len && (i==line.len || cut);
}

// The line nearest to a line whose text, as a breakpoint keeps it, is
// text, or with like, is like it. 0 if none is.
static i32 dbgnearest(Str file, i32 line, Str text, b32 like)
{
    i32 best = 0;
    i32 n    = 0;
    for (Str rest = file; rest.len && text.len;) {
        Cut c = cut(rest, '\n');
        rest = c.tail;
        n++;
        i32 d = n<line ? line - n : n - line;
        i32 b = best<line ? line - best : best - line;
        if ((!best || d<b) && (like ? dbglike(c.head, text) : dbgtext(c.head)==text)) {
            best = n;
        } else if (best && n>line && d>=b) {
            break;
        }
    }
    return best;
}

// Where a breakpoint set at a line of that text is once the file has been
// edited. 0 if nowhere, or for no text.
static i32 dbgfollow(Str file, i32 line, Str text)
{
    text = dbgtext(text);
    b32 plain = 1;
    for (iz i = 0; i < text.len; i++) {
        plain &= text[i] < 0x80;
    }
    i32 r = dbgnearest(file, line, text, 0);
    return r || plain ? r : dbgnearest(file, line, text, 1);
}


// Steps

// A frame amid a line. An inlined call is a frame too, within that of the
// function its code is in.
struct DbgLine {
    iz  depth;  // of the frames that are Wasm's, 0 for none
    i32 func;
    i32 call;   // in DwInfo.calls, or -1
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
    b32     left;  // Wasm's frame that it was in is gone, and others called since
    b32     gone;  // or only the inlined call is
    b32     back;  // it came back to its frame, but in a library's call that
                   // is inlined there: it ends with that
    DbgLine in;    // that frame
    DbgLine up;    // if it is an inlined call, the nearest of its callers in
                   // the same function with lines of the plugin's own
    DbgLine out;   // and the nearest whose function has places, beyond that
};

enum : i32 { DBG_INNER = -2 };  // the innermost call at an offset

// The line at an offset, of the innermost call there: its place's, if it
// has one, else that in effect; -1 and 0 if none is. The line in effect
// may be of another call's code, for one that has none yet: of a call that
// ended before, whose own line it is then on, or of one that this is in,
// which says nothing of this.
static DbgLine dbgline(LineInfo *li, DwInfo *d, Slice<DbgPlace> places, iz at)
{
    LineRow *row = dbgwhere(li, at);
    DbgLine  r   = {};
    r.call = dwcallat(d, at);
    r.file = row ? row->file : -1;
    r.line = row ? row->line : 0;
    r.at   = at;
    i32 of = row ? dwcallat(d, row->at) : r.call;
    if (of!=r.call && dwinlined(d, of) && dwwithin(d, of, r.call)) {
        for (; dwinlined(d, d->calls[of].up) && d->calls[of].up!=r.call; of = d->calls[of].up) {}
        r.file = d->calls[of].file;
        r.line = d->calls[of].line;
    } else if (of!=r.call && dwinlined(d, r.call)) {
        r.file = -1;
        r.line = 0;
    }
    for (DbgPlace *p = dbgplaceat(places, at); p; p = dbgdeeper(places, p)) {
        r.file = p->call==r.call ? p->file : r.file;
        r.line = p->call==r.call ? p->line : r.line;
    }
    return r;
}

// The line that a frame is on at an offset, as one of the calls there has
// it: the one given, or the innermost with a line of the plugin's own.
static DbgLine dbgamid(LineInfo *li, DwInfo *d, Slice<DbgPlace> places, iz at, i32 call)
{
    DbgLine r = dbgline(li, d, places, at);
    for (; dwinlined(d, r.call);) {
        if (call==DBG_INNER ? r.file>=0 && li->files[r.file].own : r.call==call) {
            break;
        }
        r.file = d->calls[r.call].file;
        r.line = d->calls[r.call].line;
        r.call = d->calls[r.call].up;
    }
    return r;
}

// Whether the code at an offset is the plugin's own: that of a function
// from a file of its own, or of a call that it has inlined in a library's.
static b32 dbgmine(LineInfo *li, DwInfo *d, Slice<DbgPlace> places, i64 off)
{
    iz        f = linefunc(li, (iz)off);
    DbgPlace *p = f<0 ? 0 : dbgplacefrom(places, li->funcs[f].beg);
    if (!p || p->at>=li->funcs[f].end) {
        return 0;  // no line of it is
    }
    iz beg = linefirst(li, li->funcs[f].beg);
    for (iz k = beg; k<li->rows.len && k<beg+256 && li->rows[k].at<li->funcs[f].end; k++) {
        if (li->rows[k].flags & LINE_END) {
            continue;  // of the function before it
        }
        if (li->rows[k].line && !dwinlined(d, dwcallat(d, li->rows[k].at))) {
            if (dbgown(li, &li->rows[k])) {
                return 1;
            }
            break;  // a library's, but for what is inlined in it
        }
    }
    DbgLine r = dbgamid(li, d, places, (iz)off, DBG_INNER);
    return r.file>=0 && li->files[r.file].own;
}

// The nearest caller of an inlined call with a line of the plugin's own,
// in the same function; none with a depth of 0.
static DbgLine dbgcaller(LineInfo *li, DwInfo *d, DbgLine of)
{
    for (; dwinlined(d, of.call);) {
        DwCall *c = &d->calls[of.call];
        of.file = c->file;
        of.line = c->line;
        of.call = c->up;
        if (of.file>=0 && li->files[of.file].own) {
            return of;
        }
    }
    return {};
}

// Whether a step came back to a caller, or a caller of that.
static b32 dbgback(DbgStep *s, DwInfo *d, iz depth, i32 func, i32 call)
{
    if (depth <= s->out.depth) {
        return depth<s->out.depth || func!=s->out.func || dwwithin(d, s->out.call, call);
    }
    return depth==s->up.depth && !s->left && dwwithin(d, s->up.call, call);
}

// Whether a place that a call came to is more of the line that the step's
// frame, or its caller, is amid. The code of a line may be in pieces, each
// a statement, as Rust's is about a check and C++'s about an &&, of which
// only the first is to stop it.
static b32 dbgmore(DbgStep *s, iz depth, i32 func, DbgPlace *place)
{
    DbgLine *f = depth==s->out.depth                         ? &s->out
               : s->left || !place                           ? 0
               : depth==s->up.depth && place->call!=s->in.call ? &s->up
               : s->gone                                     ? 0 : &s->in;
    if (!place || !f || depth!=f->depth || func!=f->func || place->call!=f->call) {
        return 0;
    }
    b32 r = place->line==f->line && place->file==f->file && place->at>f->at;
    f->at = r ? (i64)place->at : (i64)I64MAX;
    return r;
}

// A call came to a site, maybe the first of its function: whether the
// step's frame is gone.
static void dbgsited(DbgStep *s, iz depth, i32 func, b32 first)
{
    s->left |= depth<s->in.depth || (depth==s->in.depth && (first || func!=s->in.func));
    s->gone |= s->left;
}

// What a step does at a site it came to (dbgsited), the place of a line or
// not (null), more of its line or not, at a depth, in a function, and in
// one of the calls there. Returns SWASHM_STEP_NONE to stop there, else how
// to go on. It stops as another line begins in its frame, in one it steps
// into, or in a caller with places. Those between are others' code, and
// may call on, at any depth. A step out goes over what is left of its line
// first, since only by that is it known whether a breakpoint it comes to
// there is for more of the line; and over all of an inlined call.
static i32 dbgmove(DbgStep *s, DwInfo *d, iz depth, i32 func, i32 call, DbgPlace *place, b32 more)
{
    b32 back = s->back && !s->left && depth==s->in.depth && place && dwwithin(d, s->in.call, call);
    if (back || dbgback(s, d, depth, func, call)) {
        return SWASHM_STEP_NONE;
    }
    s->gone |= depth==s->in.depth && !dwwithin(d, call, s->in.call);
    b32 deep  = depth>s->in.depth || s->left;  // in another of Wasm's frames
    b32 inner = deep || s->gone ||             // in a frame it may step into
                (dwinlined(d, call) && call!=s->in.call);
    if (s->how==SWASHM_STEP_OUT || (inner && s->how!=SWASHM_STEP_INTO)) {
        b32 done = !inner && !s->up.depth && place && !more;
        return deep || done ? SWASHM_STEP_OUT : SWASHM_STEP_OVER;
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
    DBG_GLOBALS = -1,          // in place of a watch's id: a source's globals
    DBG_BREAKS = 128,          // a plugin's breakpoints, at most,
    DBG_WATCH  = 32,           // and its watches,
    DBG_PATH   = 1 << 10,      // of so many bytes
    DBG_NAME   = 256,          // bytes told of a function's name
    DBG_CALLS  = 32,           // calls whose arguments are kept,
    DBG_ARGS   = 64 << 10,     // of so many bytes at most,
    DBG_INPUT  = 2*DBG_ARGS,   // and a run's, which may be those spread
    DBG_SHOWN  = 64 << 10,     // bytes kept of a run's reply,
    DBG_RUNWHY = 8 << 10,      // and of why it failed
    DBG_FRAMES = 128,          // a stop's frames kept, the innermost,
    DBG_VALUES = 64 << 10,     // and what they held, where a trap ends them
    DBG_STACK  = 256,          // operands read of a frame,
    DBG_BODY   = 512 << 10,    // for which its function is read again: one of
    DBG_REPLAY = 2 << 20,      // so many bytes, and those of a trap's in all
    DBG_WHY    = 512,          // bytes kept of why a call failed
    DBG_SOURCE = 4 << 20,      // bytes read of a source, for breakpoints to follow
    DBG_WAIT   = 2 * 1000000,  // os_ticks a build waits for its sources at most
};

enum : i32 {              // an instance's marks, past Swashm's
    MARK_POINT = 1 << 2,  // a breakpoint
    MARK_ONCE  = 1 << 3,  // the line its call is to run to
    MARK_STEP  = 1 << 4,  // where its step may end, or learns where it is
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

// Something to be shown of each stop: a variable, or what is in one, by a
// path (dwarfvars.cpp).
struct DbgWatch {
    i64 id;
    Str path;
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
    i64             changes;   // its breakpoints', which its builds heed
                               // (plugpoints), and its watches': both are kept
    i64             serial;    // moves on as anything a window shows does
    i64             loads;     // and this, as a build of it comes or goes
    Stat            map;       // the source map its latest load had, if any
    i64             stops;     // so far: each is known by its number
    i64             ids;       // its breakpoints' and watches'
    i32             reads;     // sources being read (plugfollow),
    i64             readby;    // for which no build waits past this
    Slice<DbgBreak> breaks;
    Region         *region;    // the breakpoints'
    Slice<DbgWatch> watches;
    Region         *watched;   // the watches'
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
    i32                call;     // which of the calls there, its first frame's
    i64                number;
    i64                at;       // in os_ticks
    b32                again;    // the call had stopped before
    iz                 depth;    // its frames
    iz                 nframes;  // and those kept
    swashm_DebugFrame *frames;   // DBG_FRAMES

    // HALT_TRAP: what the frames' locals and operands were, in a region
    // of their own: frame i's are those from valsat[2*i] on, and from
    // valsat[2*i+1] on, each up to the next
    Region     *valregion;
    swashm_Val *vals;
    iz         *valsat;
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

// And its watches, likewise.
static void dbgwatch(Os *os, PlugDebug *d, Slice<DbgWatch> watches, Arena scratch)
{
    Slice<DbgWatch> t = {};
    for (iz i = 0; i < watches.len; i++) {
        t = push(&scratch, t, {watches[i].id, clone(&scratch, watches[i].path)});
    }
    if (!d->watched && !(d->watched = os_reserve(os, DBG_WATCH*(DBG_PATH+64) + (4<<10)))) {
        os_oom();
    }
    Arena a = newarena(d->watched);
    d->watches = {alloc<DbgWatch>(&a, t.len), t.len};
    for (iz i = 0; i < t.len; i++) {
        d->watches[i] = {t[i].id, clone(&a, t[i].path)};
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
