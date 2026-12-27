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
    PLACE_COPY  = 1<<2,  // the line begins anew, though none began in between
    PLACE_NEED  = 1<<3,  // it stops here only if none of the line's others came
                         // before, as some way leads here past those
    // In dbgfunc:
    PLACE_TURN  = 1<<4,  // a loop's turn, by the call it leads to
    PLACE_MORE  = 1<<5,  // more of a statement before it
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
    WASM_THROWREF = 0x0a, WASM_END = 0x0b, WASM_BR = 0x0c, WASM_BRIF = 0x0d,
    WASM_BRTABLE = 0x0e, WASM_BRNULL = 0xd5, WASM_BRNONNULL = 0xd6,
    WASM_RETURN = 0x0f, WASM_CALL = 0x10, WASM_CALLINDIRECT = 0x11, WASM_TAILCALL = 0x12,
    WASM_TAILINDIRECT = 0x13, WASM_CALLREF = 0x14, WASM_TAILREF = 0x15, WASM_DELEGATE = 0x18,
    WASM_DROP = 0x1a, WASM_TRYTABLE = 0x1f, WASM_LOCALSET = 0x21, WASM_LOCALTEE = 0x22,
    WASM_GC = 0xfb,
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

struct DbgBegun {  // of an inlined call
    b32 row;       // a row of its own was come to
    u32 at;        // the latest place of its line, 0 for none yet,
    i32 first;     // and the first row with a line where that was first, or -1
};

// A row of the function at hand, beside what the line table has of it.
struct DbgRow {
    i32 call;  // the innermost call there
    i32 prev;  // the row before of the same line and call, or -1
    i32 eff;   // the row whose line is in effect, or -1
    b32 stmt;  // a statement begins there
};

struct DbgNest {  // a block of the function at hand, of any kind
    u32 at;
    u32 end;      // past its end
    i32 up;       // the one that it is in, or -1
    u8  op;
    u64 turns;    // for a loop, the bits of the ways that turned it (DbgFlow)
};

struct DbgBlock {  // in DbgFlow: a block that the site at hand is in,
    u64 out;       // the bits of the ways to its end, so far,
    u64 other;     // of those to its other arm, for an if,
    u64 thrown;    // and of those that may throw in it, for a try_table
    iz  nest;      // in DbgCode.nests, or -1 for the function
    i32 up;        // the nearest try_table around it, or -1
    b32 cond;      // it's an if, and that arm has yet to come
};

struct DbgCode {
    LineInfo       *li;
    DwInfo         *d;
    swashm_Module  *m;
    Str             wasm;     // the module's file
    Slice<DbgEntry> entries;  // those of the functions to come
    DbgBegun       *begun;    // of each call
    b32             cut;      // a function was too much work for all of its lines

    // The function at hand
    LineFunc        f;
    i64             work;     // steps left
    iz              last;     // its last site, 0 until that is looked for
    iz              pe;       // where its prologue ends
    iz              lo;       // its rows
    iz              hi;
    DbgRow         *rows;     // of each
    Slice<DbgNest>  nests;    // in order, each before those in it
    b32             lost;     // where they end isn't known
    DbgBlock       *in;       // room for DbgFlow, for as many as are within each other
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

static b32 dbgblock(u8 op)  // whether a block begins with it
{
    return op==WASM_BLOCK || op==WASM_LOOP || op==WASM_IF || op==WASM_TRYTABLE;
}

// The site where the code from an offset on begins to do something.
// Branches land past the sites of a block, a loop and an end, and an
// else at the start only ends the arm before it. With once, a loop's own
// site will do, which isn't come to again as it turns.
static iz dbgsite(DbgCode *c, iz at, b32 once = 0)
{
    for (iz k = dbgnext(c, at); k>=0 && c->work>0; k = dbgnext(c, k+1)) {
        u8  op   = c->wasm[k];
        b32 pass = op==WASM_IF ? 0 : op==WASM_LOOP ? !once : dbgblock(op);
        if (!pass && op!=WASM_END && (op!=WASM_ELSE || k!=at)) {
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

// Code that can't run, past one of those, has no sites. Compilers leave
// ends there, and LLVM the branches that some were for. This gives where
// one at an offset ends, or -1 for anything else.
static iz dbgdead(DbgCode *c, iz at)
{
    b32 end = c->wasm[at]==WASM_END || c->wasm[at]==WASM_ELSE;
    iz  r   = end ? at+1 : dbgleaves(c, at);
    return r ? r : -1;
}

// Whether a site is come to by a branch alone, not from the code before.
static b32 dbglanded(DbgCode *c, iz at)
{
    iz k = at - 1;
    for (; k>=(iz)c->f.beg && k>at-64 && c->work>0 && dbgnext(c, k)!=k; k--) {}
    return k>=(iz)c->f.beg && (c->wasm[k]==WASM_ELSE || c->wasm[at]==WASM_ELSE || dbgleaves(c, k));
}

// Where an instruction that branches goes to, or what a try_table catches,
// as blocks counted outward: dbgtarget gives the next of those that it
// names, or -1 past them.
struct DbgLabels {
    DwCur k;
    i64   left;
    b32   caught;  // a try_table's, each after what it catches
};

static DbgLabels dbglabels(DbgCode *c, iz at)
{
    DbgLabels r  = {{c->wasm, at+1}, 0, 0};
    u8        op = c->wasm[at];
    if (op==WASM_BR || op==WASM_BRIF || op==WASM_BRNULL || op==WASM_BRNONNULL) {
        r.left = 1;
    } else if (op == WASM_BRTABLE) {
        r.left = (i64)dwuleb(&r.k) + 1;
    } else if (op == WASM_TRYTABLE) {
        u8 type = c->wasm[at+1];
        dwuleb(&r.k);
        if (type==0x63 || type==0x64) {  // a reference's, of two parts
            dwuleb(&r.k);
        }
        r.left   = (i64)dwuleb(&r.k);
        r.caught = 1;
    } else if (op == WASM_GC) {
        u64 cast = dwuleb(&r.k);
        if (cast==0x18 || cast==0x19) {  // br_on_cast
            dwint(&r.k, 1);
            r.left = 1;
        }
    }
    return r;
}

static i64 dbgtarget(DbgCode *c, DbgLabels *l)
{
    if (l->left<=0 || l->k.bad || c->work<=0) {
        return -1;
    }
    l->left--;
    c->work--;
    if (l->caught && dwint(&l->k, 1)<2) {
        dwuleb(&l->k);  // the tag
    }
    i64 r = (i64)dwuleb(&l->k);
    return l->k.bad ? -1 : r;
}

static b32 dbgloops(DbgCode *c)  // whether the function has a loop
{
    b32 r = 0;
    for (iz k = c->f.beg; k<(iz)c->f.end && !r; k++) {
        r = c->wasm[k]==WASM_LOOP && dbgnext(c, k)==k;
    }
    return r;
}

// Find the function's blocks. This takes the most time of all, so it's only
// for a function that needs it.
static void dbgnests(DbgCode *c, Arena *a)
{
    i32 in   = -1;
    i32 deep = 0;
    i32 most = 0;  // of them within each other
    c->nests = {};
    c->lost  = 0;
    for (iz k = dbgnext(c, c->f.beg); k>=0 && c->work>0;) {
        u8 op    = c->wasm[k];
        iz after = dbgnext(c, k+1);
        iz stop  = after<0 ? (iz)c->f.end : after;
        iz gone  = dbgleaves(c, k);
        if (dbgblock(op)) {
            c->nests = push(a, c->nests, DbgNest{(u32)k, c->f.end, in, op, 0});
            in       = (i32)c->nests.len - 1;
            most     = ++deep>most ? deep : most;
        }
        iz i = gone ? gone : op==WASM_END ? k : stop;
        while (i>=0 && i<stop) {
            if (c->wasm[i]==WASM_END && in>=0) {
                c->nests[in].end = (u32)i + 1;
                in = c->nests[in].up;
                deep--;
            }
            i = dbgdead(c, i);
        }
        c->lost |= i < 0;
        k = after;
    }
    c->lost |= c->work <= 0;
    c->in    = alloc<DbgBlock>(a, (iz)most+1);
}

// The first of them at an offset or after it, past the last if there is none.
static iz dbgnestfrom(DbgCode *c, iz at)
{
    iz lo = 0;
    for (iz hi = c->nests.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)c->nests[mid].at < at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// The innermost that began before an offset and hasn't ended there, or -1.
static iz dbgnestat(DbgCode *c, iz at)
{
    iz r = c->lost ? -1 : dbgnestfrom(c, at) - 1;
    for (; r>=0 && (iz)c->nests[r].end<=at; r = c->nests[r].up) {}
    return r;
}

static iz dbgloopup(DbgCode *c, iz n)  // it, or the nearest around it that is a loop, or -1
{
    for (; n>=0 && c->nests[n].op!=WASM_LOOP; n = c->nests[n].up) {}
    return n;
}

static iz dbgloopat(DbgCode *c, iz at)  // the innermost loop that an offset is in, or -1
{
    return dbgloopup(c, dbgnestat(c, at));
}

static b32 dbgsame(LineRow *a, LineRow *b)
{
    return a->line==b->line && a->file==b->file;
}

static b32 dbgown(LineInfo *li, LineRow *r)
{
    return r->line && r->file>=0 && li->files[r->file].own;
}

// A walk over some of the function's code, which finds what the ways to each
// site went through, as bits: those that any of them has. Ways only go
// forward here, since a loop's turn comes after all that led to the loop. So
// all that lead to a site are known as the walk comes there, and whoever
// walks may set or clear bits for the code from there on.
struct DbgFlow {
    DbgCode *c;
    iz       at;     // the site at hand, -1 past the last, or if it can't be followed
    u64      now;    // the bits of the ways to it, 0 if there are none
    iz       n;      // blocks it is in, of c->in: the first is around it all
    i32      table;  // the nearest of them that is a try_table, or -1
};

// Begin one that comes to two sites, with the bits of the ways to where it
// begins. That is in the innermost block with both in it: at the first, or
// where the block begins that has the first there. Each way to either goes
// through that.
static DbgFlow dbgflow(DbgCode *c, iz from, iz to, u64 now)
{
    DbgFlow r = {c, from, now, 1, -1};
    iz      b = dbgnestat(c, from);
    for (; b>=0 && (iz)c->nests[b].end<=to; b = c->nests[b].up) {
        r.at = c->nests[b].at;
    }
    c->in[0]       = {};
    c->in[0].up    = -1;
    c->in[0].other = now;
    c->in[0].nest  = b;
    c->in[0].cond  = b>=0 && c->nests[b].op==WASM_IF;
    r.at = c->lost ? -1 : dbgnext(c, r.at);
    return r;
}

// Have some ways branch, out of a number of blocks.
static void dbgflowto(DbgFlow *f, i64 blocks, u64 bits)
{
    DbgCode *c = f->c;
    if (blocks < f->n) {
        DbgBlock *b    = &c->in[f->n-1-blocks];
        b32       loop = b->nest>=0 && c->nests[b->nest].op==WASM_LOOP;
        *(loop ? &c->nests[b->nest].turns : &b->out) |= bits;
    }
}

// Whether an instruction may throw, as far as the function that has it goes.
static b32 dbgthrows(u8 op)
{
    return op==WASM_CALL || op==WASM_CALLINDIRECT || op==WASM_CALLREF ||
           op==WASM_THROW || op==WASM_THROWREF;
}

static void dbgflowon(DbgFlow *f)  // to the next site
{
    DbgCode *c     = f->c;
    iz       k     = f->at;
    u8       op    = c->wasm[k];
    iz       after = dbgnext(c, k+1);
    iz       gone  = dbgleaves(c, k);
    if (f->table>=0 && dbgthrows(op)) {
        c->in[f->table].thrown |= f->now;
    }
    if (op != WASM_TRYTABLE) {
        DbgLabels l = dbglabels(c, k);
        for (i64 to; (to = dbgtarget(c, &l)) >= 0;) {
            dbgflowto(f, to, f->now);
        }
    }
    if (dbgblock(op)) {
        DbgBlock b = {};
        b.other = f->now;
        b.nest  = dbgnestfrom(c, k);
        b.up    = f->table;
        b.cond  = op == WASM_IF;
        f->table = op==WASM_TRYTABLE ? (i32)f->n : f->table;
        c->in[f->n++] = b;
    }
    f->now = gone ? 0 : f->now;

    // The end or the else at hand, or those after it that no way leads to
    iz stop = after<0 ? (iz)c->f.end : after;
    iz i    = gone ? gone : op==WASM_END || op==WASM_ELSE ? k : stop;
    for (; i>=0 && i<stop; i = dbgdead(c, i)) {
        DbgBlock *b = &c->in[f->n-1];
        if (c->wasm[i] == WASM_ELSE) {
            b->out |= f->now;
            b->cond = 0;
            f->now  = b->other;
        } else if (c->wasm[i]==WASM_END && f->n>1) {
            f->n--;
            f->table = b->up;
            if (c->nests[b->nest].op == WASM_TRYTABLE) {
                DbgLabels l = dbglabels(c, c->nests[b->nest].at);
                for (i64 to; (to = dbgtarget(c, &l)) >= 0;) {
                    dbgflowto(f, to, b->thrown);
                }
                c->in[f->table<0 ? 0 : f->table].thrown |= b->thrown;  // what it doesn't catch
            }
            f->now |= b->out | (b->cond ? b->other : 0);
        }
    }
    f->at = i<0 || c->work<=0 ? -1 : after;
}

// Whether a way leads from the code at an offset to that at another further
// on, with no loop's turn. A line in effect at the first isn't the second's
// otherwise, though the line table has no other for it. Yes if it can't be
// told.
static b32 dbgleads(DbgCode *c, iz from, iz to)
{
    DbgFlow f = dbgflow(c, from, to, 0);
    b32     had = 0;
    for (; f.at>=0 && f.at<to; dbgflowon(&f)) {
        f.now |= !had && f.at>=from;
        had   |= f.at >= from;
    }
    return f.at<0 || f.now;
}

// Whether a loop is an inlined call's own, so that no turn of it goes through
// code that has a line and isn't the call's: that around a call which is
// inlined in a loop has one, at least where that turns. Code that leaves the
// loop may be in it all the same. No if it can't be told.
//
// A turn of a loop within it may pass such code, too, and only then leave
// that. So the walk is anew until it learns of no more of those.
static b32 dbgloopof(DbgCode *c, iz loop, i32 call)
{
    DbgNest *n    = &c->nests[loop];
    LineRow *rows = c->li->rows.data;
    iz       row  = linefirst(c->li, n->at);
    b32      all  = 1;
    for (iz i = row; i<c->hi && rows[i].at<n->end && all && c->work>0; i++, c->work--) {
        all = !rows[i].line || c->wasm[rows[i].at]==WASM_END ||
              dwwithin(c->d, c->rows[i-c->lo].call, call);
    }
    if (all) {
        return !c->lost && c->work>0;
    }
    iz past = loop;  // the blocks in it
    for (; past<c->nests.len && c->nests[past].at<n->end; past++) {
        c->nests[past].turns = 0;
    }
    DbgFlow f = {};
    for (iz was = -1, had = 0; had!=was && !n->turns && f.at>=0;) {
        iz  k     = loop;
        iz  i     = row;
        u64 other = 0;  // the code at hand is such
        f = dbgflow(c, n->at, n->at, 0);
        for (; f.at>=0 && f.at<(iz)n->end; dbgflowon(&f)) {
            for (; i<c->hi && (iz)rows[i].at<=f.at; i++) {
                other = rows[i].line && c->wasm[rows[i].at]!=WASM_END &&
                        !dwwithin(c->d, c->rows[i-c->lo].call, call);
            }
            for (; k<past && (iz)c->nests[k].at<f.at; k++) {}
            f.now |= other | (k<past && (iz)c->nests[k].at==f.at ? c->nests[k].turns : 0);
        }
        was = had;
        had = 0;
        for (iz j = loop; j < past; j++) {
            had += c->nests[j].turns != 0;
        }
    }
    return f.at>=0 && !n->turns;
}

// Where a function's code from an offset on begins to do something.
static iz dbgfrom(LineInfo *li, swashm_Module *m, i64 at)
{
    DbgCode c = {};
    c.li   = li;
    c.m    = m;
    c.wasm = dbgbytes(m);
    c.f    = li->funcs[linefunc(li, (iz)at)];
    c.work = (i64)1 << 24;
    return dbgsite(&c, (iz)at);
}

// Where it goes on after a call it made, in the same way: in the call's line
// if that has more to do, else in another.
static iz dbgafter(LineInfo *li, swashm_Module *m, i64 call)
{
    return dbgfrom(li, m, call+1);
}

// The rows of a line in the function at hand, those of one call.
struct DbgLineRows {
    i32 line;  // 0 for none
    i32 file;
    i32 call;
    i32 last;  // the latest,
    u32 col;   // and the first's column
    b32 stmt;  // a statement begins at one
};

static DbgLineRows *dbglinerows(DbgLineRows *table, i32 exp, LineRow *r, i32 call)
{
    u64 h    = ((u64)(u32)r->line<<32 ^ (u64)(u32)r->file<<48 ^ (u32)call) * 0x9e3779b97f4a7c15;
    u32 mask = ((u32)1 << exp) - 1;
    u32 step = (u32)(h >> (64 - exp)) | 1;
    for (u32 i = (u32)(h >> 24);;) {
        i = (i + step) & mask;
        DbgLineRows *t = &table[i];
        if (!t->line) {
            *t = {r->line, r->file, call, -1, r->col, 0};
            return t;
        } else if (t->line==r->line && t->file==r->file && t->call==call) {
            return t;
        }
    }
}

// Find what the function's rows are, those from its prologue's end on, and
// where its statements begin: where the line table marks one, and at the
// first row of an inlined call's own, since clang marks none that is on the
// line of the row before, as a call of a call's is. Nor does it mark each
// line of optimized code: one without gets those in the column of its first.
//
// LLVM gives a loop's end the place in the source of some branch out of it,
// which says nothing of the code there. The table loses such a line here.
static void dbgrows(DbgCode *c, Arena scratch)
{
    LineRow *rows = c->li->rows.data;
    iz       n    = c->hi - c->lo;
    i32      exp  = 4;
    for (; (iz)1<<exp < 2*n; exp++) {}
    DbgLineRows *lines = alloc<DbgLineRows>(&scratch, (iz)1<<exp);
    iz s = dwspanfrom(c->d, rows[c->lo].at);
    i32 eff = -1;
    for (iz i = c->lo; i < c->hi; i++) {
        LineRow *r = &rows[i];
        DbgRow  *q = &c->rows[i-c->lo];
        for (; s<c->d->spans.len && c->d->spans[s].at<=r->at; s++) {}
        q->call = s ? c->d->spans[s-1].call : -1;
        q->prev = -1;
        eff     = r->flags&LINE_END ? -1 : eff;
        if ((iz)r->at>=c->pe && dbgown(c->li, r) && !(r->flags & LINE_END)) {
            DbgLineRows *t   = dbglinerows(lines, exp, r, q->call);
            b32          odd = 0;
            for (iz k = t->last; c->wasm[r->at]==WASM_END && k>=0 && !odd && c->work>0; c->work--) {
                odd = rows[k].col == r->col;
                k   = c->rows[k-c->lo].prev;
            }
            if (odd) {
                r->line   = 0;
                r->flags &= ~(u32)LINE_STMT & 0xff;
            } else {
                DbgBegun *b     = dwinlined(c->d, q->call) ? &c->begun[q->call] : 0;
                b32       first = b && !b->row;
                if (first) {
                    b->row = 1;
                }
                q->stmt  = first || r->flags&LINE_STMT;
                q->prev  = t->last;
                t->last  = (i32)i;
                t->stmt |= q->stmt;
            }
        }
        eff    = r->line && (iz)r->at>=c->pe && !(r->flags & LINE_END) ? (i32)i : eff;
        q->eff = eff;
    }
    for (iz i = c->lo+1; i < c->hi; i++) {
        LineRow *r = &rows[i];
        DbgRow  *q = &c->rows[i-c->lo];
        if (q->eff==i && !q->stmt && dbgown(c->li, r)) {
            DbgLineRows *t   = dbglinerows(lines, exp, r, q->call);
            i32          e   = q[-1].eff;
            q->stmt = !t->stmt && r->col==t->col && (e<0 || !dbgsame(rows+e, r));
        }
    }
}

// For a statement that only branches, its line's row in another column:
// the next one, before any other line's, else the latest statement before
// it that does more, else itself, i. The brace of "} else if (x) {" ends the
// arm before with a branch, and clang marks no statement at the condition;
// "while (x) {" has one back to its own.
static iz dbgbeside(DbgCode *c, iz i)
{
    LineRow *r = c->li->rows.data;
    for (iz k = i+1; k<c->hi && c->work>0 && (!r[k].line || dbgsame(r+k, r+i)); k++) {
        c->work--;
        if (r[k].line && r[k].col!=r[i].col) {
            return k;
        }
    }
    for (iz k = c->rows[i-c->lo].prev; k>=0 && c->work>0; k = c->rows[k-c->lo].prev) {
        c->work--;
        if (c->rows[k-c->lo].stmt && r[k].col!=r[i].col && c->wasm[dbgsite(c, r[k].at)]!=WASM_BR) {
            return k;
        }
    }
    return i;
}

// A statement of a line that has some which may not count.
struct DbgNeed {
    DbgPlace *place;
    u64       line;   // a bit
    b32       first;  // the line's first, or a copy, so it counts anyhow
};

static b32 dbgneedless(DbgNeed *a, DbgNeed *b)
{
    return a->place->at < b->place->at;
}

// Find the statements that the guest may come to without having passed one
// of the same line's before: a breakpoint there needs those (PLACE_NEED). In
// "} else if (x) {" the brace may end the life of an object, and is then the
// first, but only the arm before comes through it. This is for up to 64
// lines, those of which a way passed none a bit each. If the code can't be
// followed, it finds none.
static void dbgways(DbgCode *c, Arena scratch, Slice<DbgNeed> needs)
{
    sort(needs.data, needs.len, dbgneedless, scratch);
    iz      next = 0;
    DbgFlow f    = dbgflow(c, needs[0].place->at, needs[needs.len-1].place->at, (u64)-1);
    for (; f.at>=0 && next<needs.len; dbgflowon(&f)) {
        for (; next<needs.len && (iz)needs[next].place->at<=f.at; next++) {
            DbgNeed *e = &needs[next];
            e->place->flags |= (e->first || f.now & e->line ? (u32)PLACE_NEED : 0) & 0xff;
            f.now &= ~e->line;
        }
    }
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

// The places of a line, those of one call, in dbglineless's order.
struct DbgLineOf {
    iz  end;    // past the last
    iz  first;  // the first that counts for breakpoints, or -1,
    i32 col;    // and its column
    u32 skip;   // PLACE_JUMP if those that only jump don't, as others do more
};

static b32 dbgcounts(DbgLineOf *l, DbgPlace *p)
{
    return p->flags&PLACE_BREAK && !(p->flags & l->skip);
}

static DbgLineOf dbglineof(DbgPlace *p, iz n, iz i)
{
    DbgLineOf r   = {i, -1, -1, 0};
    b32       all = 1;  // of them only jump
    for (; r.end<n && p[r.end].file==p[i].file && p[r.end].line==p[i].line &&
            p[r.end].call==p[i].call; r.end++) {
        all &= !(p[r.end].flags&PLACE_BREAK) || p[r.end].flags&PLACE_JUMP;
    }
    r.skip = all ? 0 : (u32)PLACE_JUMP;
    for (iz k = i; k<r.end && r.first<0; k++) {
        r.first = dbgcounts(&r, p+k) ? k : -1;
        r.col   = r.first<0 ? -1 : (i32)p[k].col;
    }
    return r;
}

// The code of a statement, from its row up to the next one or another line,
// and the columns that it is in.
struct DbgCols {
    iz  end;
    u32 col[16];
    iz  n;
    b32 more;  // than fit here
};

static b32 dbghas(DbgCols *s, u32 col)
{
    b32 r = 0;
    for (iz i = 0; i<s->n && !r; i++) {
        r = s->col[i] == col;
    }
    return r;
}

static DbgCols dbgcols(DbgCode *c, iz row)
{
    LineRow *rows = c->li->rows.data;
    DbgRow  *more = c->rows - c->lo;
    DbgCols  r    = {};
    r.end = c->f.end;
    for (iz i = row; i < c->hi; i++) {
        b32 other = rows[i].line && (!dbgsame(rows+i, rows+row) || more[i].call!=more[row].call);
        if (i>row && (other || more[i].stmt || rows[i].flags&LINE_END)) {
            r.end = rows[i].at;
            break;
        } else if (rows[i].line && !r.more && !dbghas(&r, rows[i].col)) {
            r.more = r.n == countof(r.col);
            r.col[r.more ? 0 : r.n++] = rows[i].col;
        }
    }
    return r;
}

static b32 dbgcovers(DbgCols *a, DbgCols *b)  // whether one has all of another's
{
    b32 r = 1;
    for (iz i = 0; i<b->n && r; i++) {
        r = dbghas(a, b->col[i]);
    }
    return r;
}

static iz dbgoutward(DbgCode *c, iz at)  // the block that a branch goes to, or -1
{
    DbgLabels l = dbglabels(c, at);
    iz        n = dbgnestat(c, at);
    for (i64 to = dbgtarget(c, &l); to>0 && n>=0; to--) {
        n = c->nests[n].up;
    }
    return n;
}

// Whether the code of two statements is alike from their sites on, past what
// drops the value of the call before: by a few instructions, or up to a call
// of the same function or a branch. With only one before a branch, both have
// to go to the same place, or the second turns a loop: that is the condition
// at its end, which for its first turn came before the loop.
static b32 dbgtwins(DbgCode *c, iz a, iz enda, iz b, iz endb)
{
    enum : i32 { FEW = 4 };
    a = c->wasm[a]==WASM_DROP ? dbgsite(c, a+1) : a;
    b = c->wasm[b]==WASM_DROP ? dbgsite(c, b+1) : b;
    for (i32 i = 0; i < FEW; i++) {
        u8    op = a<0 || a>=enda || b<0 || b>=endb ? (u8)WASM_END : c->wasm[a];
        u8    is = op==WASM_END ? op : c->wasm[b];
        DwCur x  = {c->wasm, a+1};
        DwCur y  = {c->wasm, b+1};
        op = op==WASM_TAILCALL ? (u8)WASM_CALL : op;  // as the last one's may be
        is = is==WASM_TAILCALL ? (u8)WASM_CALL : is;
        if (op==WASM_END || op!=is) {
            return 0;
        } else if (op == WASM_CALL) {
            return dwuleb(&x) == dwuleb(&y);
        } else if (op==WASM_BRIF || dbgleaves(c, a)) {
            iz to = i==1 && op==WASM_BRIF ? dbgoutward(c, b) : -1;
            return i>1 || (to>=0 && (to==dbgoutward(c, a) || c->nests[to].op==WASM_LOOP));
        }
        a = dbgnext(c, a+1);
        b = dbgnext(c, b+1);
    }
    return 1;
}

// Tell a line's later statements from copies of its first. A copy is in that
// one's column, and has code in the same columns or in some of them:
// unrolling a loop makes them, or turning one inside out. If it is marked as
// a statement, and its code is like the first's too, the line begins anew
// there (PLACE_COPY).
//
// Others are more of a statement before them, past other lines (PLACE_MORE).
// The end of "x > 0 ? a : b" over three is in the first's column again, but
// has code in a column that the first lacks, and lacks some of that one's. A
// breakpoint takes such a one only if need be. The end of "a || b" is where
// the first, or the one before it, has code too, though neither began there.
// It takes those never.
static void dbgalike(DbgCode *c, DbgPlace *p, iz n)
{
    for (iz i = 0; i<n && c->work>0;) {
        DbgLineOf l     = dbglineof(p, n, i);
        DbgPlace *first = l.first<0 ? 0 : p+l.first;
        DbgPlace *last  = first;
        DbgCols   has   = {};  // the first's
        DbgCols   had   = {};  // the last one's
        for (i = first ? l.first+1 : l.end; i<l.end && first->scope>=0; i++) {
            DbgPlace *q = p + i;
            if (!dbgcounts(&l, q) || q->scope<0) {
                continue;
            }
            has = has.n ? has : dbgcols(c, first->scope);
            had = had.n ? had : has;
            DbgCols own  = dbgcols(c, q->scope);
            b32     like = has.more || own.more || dbgcovers(&has, &own) || dbgcovers(&own, &has);
            b32     more = q->col!=last->col && dbghas(&had, q->col);
            if (more || (q->col==first->col ? !like : dbghas(&has, q->col))) {
                q->flags |= PLACE_MORE & 0xff;
            } else if (q->col==first->col && c->li->rows[q->scope].flags&LINE_STMT &&
                       dbgtwins(c, first->at, has.end, q->at, own.end)) {
                q->flags |= PLACE_COPY & 0xff;
            }
            last = q;
            had  = own;
            c->work -= DBG_FIND;
        }
        i = l.end;
    }
}

// Mark the statements that breakpoints need beside those that count anyhow
// (dbgways).
static void dbgneeded(DbgCode *c, Arena scratch, DbgPlace *p, iz n)
{
    Slice<DbgNeed> needs = {};
    needs.cap  = n;
    needs.data = alloc<DbgNeed>(&scratch, n);
    i32 lines = 0;
    for (iz i = 0; i<n && c->work>0;) {
        DbgLineOf l   = dbglineof(p, n, i);
        b32       odd = 0;  // some don't
        iz        had = needs.len;
        for (; i < l.end; i++) {
            b32 same = (i32)p[i].col == l.col;
            b32 more = !!(p[i].flags & PLACE_MORE);
            if (dbgcounts(&l, p+i) && (same || !more)) {
                needs.data[needs.len++] = {p+i, (u64)1<<lines, same && !more};
                odd |= !same || more;
            }
        }
        needs.len = odd ? needs.len : had;
        lines    += odd;
        if (lines && (lines==64 || i==n)) {
            if (c->lost && !c->nests.len) {
                dbgnests(c, &scratch);
            }
            dbgways(c, scratch, needs);
            needs.len = 0;
            lines     = 0;
        }
    }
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

static void dbgput(DbgCode *c, Slice<DbgPlace> *out, DbgPlace p)  // if there is room
{
    c->cut |= out->len == out->cap;
    if (out->len < out->cap) {
        out->data[out->len++] = p;
    }
}

// The row whose line is in effect at an offset, or -1.
static iz dbgeffect(DbgCode *c, iz at)
{
    iz k = linefirst(c->li, at+1) - 1;
    c->work -= DBG_FIND;
    return k<c->lo ? -1 : c->rows[k-c->lo].eff;
}

// A statement's place is where its row's code begins to do something, if
// the line in effect there is still its own. The line before stays in effect
// over code without one.
static void dbgstatements(DbgCode *c, Slice<DbgPlace> *out)
{
    LineRow *rows = c->li->rows.data;
    for (iz i = c->lo; i<c->hi && c->work>0; i++) {
        if (!c->rows[i-c->lo].stmt) {
            continue;
        }
        iz k  = i;
        iz at = dbgsite(c, rows[k].at);
        if (c->wasm[at] == WASM_BR) {
            k  = dbgbeside(c, k);
            at = dbgsite(c, rows[k].at);
        }
        iz e = dbgeffect(c, at);
        if (e<0 || !dbgsame(rows+k, rows+e)) {
            continue;
        }
        // Past an end, it may be for a call
        b32       bare = (iz)rows[e].at<at && c->wasm[rows[k].at]==WASM_END;
        DbgEntry *n    = bare ? dbgargs(c, at) : 0;
        DwCall   *q    = n ? &c->d->calls[n->call] : 0;
        if (q && (q->line!=rows[k].line || q->file!=rows[k].file)) {
            continue;
        }
        DbgPlace p = {};
        p.at    = (u32)at;
        p.line  = rows[k].line;
        p.file  = rows[k].file;
        p.col   = rows[k].col;
        p.flags = (PLACE_BREAK | (c->wasm[at]==WASM_BR ? (u32)PLACE_JUMP : 0)) & 0xff;
        p.call  = dwcallat(c->d, at);
        p.scope = (i32)k;
        dbgput(c, out, p);
    }
}

// Whether the line in effect where a loop turns, a row's, is of the loop.
// If the code there has none, that is the last before it, which in optimized
// code may be of what came before the loop, and ran but once. For a loop
// without any it will do, as that of its head.
static b32 dbgturned(DbgCode *c, DbgNest *loop, iz at, iz row)
{
    LineRow *rows = c->li->rows.data;
    b32      its  = c->lost || linefirst(c->li, at+1)-1==row;
    b32      any  = its;
    for (iz i = linefirst(c->li, loop->at); i<c->hi && !its && c->work>0; i++) {
        if (rows[i].at >= loop->end) {
            break;
        } else if (c->rows[i-c->lo].stmt) {
            any = 1;
            its = dbgsame(rows+i, rows+row);
        }
        c->work--;
    }
    return its || !any;
}

// A loop's turn begins a line as well, for steps alone: a for may have no
// other row for it, as Rust's over a range or C's without a last part, and
// MoonBit's map has none for its condition. If the loop begins with what an
// inlined call takes, that is the call's line. But a loop that is such a
// call's own begins the call (DbgEntry.loop), if it is in the code of what
// calls it, not in another call's: else nothing there has the place's line.
static void dbgturns(DbgCode *c, Slice<DbgPlace> *out)
{
    LineRow *rows = c->li->rows.data;
    for (iz i = 0; i<c->nests.len && c->work>0; i++) {
        DbgNest *loop = &c->nests[i];
        if (loop->op != WASM_LOOP) {
            continue;
        }
        iz        at = dbgsite(c, (iz)loop->at+1);
        iz        e  = dbgeffect(c, at);
        DbgEntry *n  = e<0 || (iz)rows[e].at<at ? dbgargs(c, at) : 0;
        DbgPlace  p  = {};
        p.at    = (u32)at;
        p.call  = dwcallat(c->d, at);
        p.scope = -1;
        p.flags = c->wasm[at]==WASM_BR ? (u32)PLACE_JUMP & 0xff : 0;
        b32 there = n && dwcallat(c->d, loop->at)==c->d->calls[n->call].up;
        if (there && dbgloopof(c, i, n->call)) {
            n->loop = n->loop ? n->loop : loop->at;
            continue;
        } else if (n) {
            DwCall *k = &c->d->calls[n->call];
            p.line   = k->line;
            p.file   = k->file;
            p.col    = (u32)k->col & 0xffffff;
            p.flags |= PLACE_BREAK | PLACE_TURN;
        } else if (e>=0 && dbgown(c->li, rows+e) && c->rows[e-c->lo].call==p.call &&
                   dbgleads(c, rows[e].at, loop->at) && dbgturned(c, loop, at, e)) {
            p.line = rows[e].line;
            p.file = rows[e].file;
        } else {
            continue;
        }
        dbgput(c, out, p);
    }
}

// The site where an inlined call's code from an offset on begins to do
// something. A loop's own will do if that is the call's, since it isn't come
// to again as it turns. Of a loop around the call, each turn calls it, though
// clang takes that instruction too for the call's.
static iz dbgbegins(DbgCode *c, iz at, i32 call)
{
    iz s = dbgsite(c, at, 1);
    while (c->wasm[s]==WASM_LOOP && !c->lost && c->work>0) {
        iz n = dbgnestfrom(c, s);
        if (n==c->nests.len || dbgloopof(c, n, call)) {
            break;
        }
        s = dbgsite(c, s+1, 1);
    }
    return s;
}

// Whether a call put inline is no function's, but only says why clang has a
// trap there.
static b32 dbgtrapmsg(DwInfo *d, i32 call)
{
    return dwinlined(d, call) && startswith(dwname(d, dwcalldie(d, call)), "__clang_trap_msg$");
}

// The first row with a line of an inlined call's, or of one's in that, from
// an offset on, up to another's code. -1 for none.
static i32 dbgfirst(DbgCode *c, iz at, i32 call)
{
    LineRow *rows = c->li->rows.data;
    i32      r    = -1;
    for (iz i = linefirst(c->li, at); i<c->hi && r<0 && c->work>0; i++, c->work--) {
        if (!dwwithin(c->d, c->rows[i-c->lo].call, call)) {
            break;
        }
        r = rows[i].line ? (i32)i : -1;
    }
    return r;
}

// Whether the call begins again there, as it did where that was first.
static b32 dbgagain(DbgCode *c, iz at, i32 call)
{
    LineRow *rows = c->li->rows.data;
    i32      was  = c->begun[call].first;
    i32      is   = was<0 ? -1 : dbgfirst(c, at, call);
    return is>=0 && dbgsame(rows+is, rows+was) && rows[is].col==rows[was].col;
}

// Add a place for the line that calls a function inline, at a site where that
// begins, by its code from an offset on, or begins anew. The site must be the
// call's, or the loop that begins it (DbgEntry.loop), which may be before it.
static void dbgputcall(DbgCode *c, Slice<DbgPlace> *out, DbgEntry *e, iz from, iz at, b32 anew)
{
    i32       call = e->call;
    DbgBegun *b    = &c->begun[call];
    b32       its  = (e->loop && at==(iz)e->loop) || dwwithin(c->d, dwcallat(c->d, at), call);
    if (at<=(iz)b->at || !its) {
        return;
    }
    c->d->work = DW_LOOK;
    if (c->wasm[at]==WASM_UNREACHABLE && dbgtrapmsg(c->d, call)) {
        return;  // the guest comes there to trap, not whenever the line runs
    }
    DwCall  *k = &c->d->calls[call];
    DbgPlace p = {};
    p.at    = (u32)at;
    p.line  = k->line;
    p.file  = k->file;
    p.col   = (u32)k->col & 0xffffff;
    p.flags = (PLACE_BREAK | (anew ? (u32)PLACE_COPY : 0)) & 0xff;
    p.call  = k->up;
    p.scope = -1;
    dbgput(c, out, p);
    b->first = b->at ? b->first : dbgfirst(c, from, call);
    b->at    = (u32)at;
}

// An inlined call begins the line that it is on, which may have no other
// code, and seldom has a row for it. Of one in parts, that is the first that
// does more than branch, and any that no code before leads to, as in an if's
// other arm.
//
// It begins anew in each loop around it that isn't its own and that it began
// before: compilers have the first turn's before the loop.
static void dbgcalls(DbgCode *c, Slice<DbgPlace> *out)
{
    for (iz i = 0; i<c->entries.len && c->entries[i].at<c->f.end && c->work>0; i++) {
        DbgEntry *e = &c->entries[i];
        DwCall   *k = &c->d->calls[e->call];
        DbgBegun *b = &c->begun[e->call];
        if (!k->line || k->file<0 || !c->li->files[k->file].own) {
            continue;
        }

        // Optimized code may begin one with the function, and with a loop
        iz from = (iz)e->at<c->pe ? c->pe : (iz)e->at;
        iz s    = e->loop;
        for (iz n = s ? -1 : dbgloopat(c, from); n>=0; n = dbgloopup(c, c->nests[n].up)) {
            iz at = c->nests[n].at;
            s = at>=(iz)e->at && dwwithin(c->d, dwcallat(c->d, at), e->call) &&
                dbgloopof(c, n, e->call) ? at : s;
        }
        s = s ? s : dbgbegins(c, from, e->call);

        b32 anew = 0;
        for (iz n = b->at ? dbgloopat(c, e->at) : -1; n>=0 && c->nests[n].at>b->at && !anew;) {
            anew = !dbgloopof(c, n, e->call);
            n    = dbgloopup(c, c->nests[n].up);
        }
        anew = anew && dbgagain(c, e->at, e->call);
        b32 jump = e->parts && c->wasm[s]==WASM_BR;
        if (!jump && (!b->at || anew || dbglanded(c, e->at))) {
            dbgputcall(c, out, e, e->at, s, anew);
        }

        // The loops that begin in this part
        iz end = dwspanfrom(c->d, e->at);
        for (; end<c->d->spans.len && dwwithin(c->d, c->d->spans[end].call, e->call); end++) {}
        end = end<c->d->spans.len ? (iz)c->d->spans[end].at : (iz)c->f.end;
        for (iz n = dbgnestfrom(c, e->at); n<c->nests.len && b->at && !c->lost; n++) {
            DbgNest *l = &c->nests[n];
            if ((iz)l->at>=end || c->work<=0) {
                break;
            } else if (l->op==WASM_LOOP && l->at>b->at && !dbgloopof(c, n, e->call) &&
                       dbgagain(c, l->at, e->call)) {
                dbgputcall(c, out, e, l->at, dbgbegins(c, (iz)l->at+1, e->call), 1);
            }
            c->work--;
        }
    }
}

// Add the function's places: of its statements, its loops' turns, and the
// calls put inline in it.
static void dbgfunc(DbgCode *c, Slice<DbgPlace> *out, Arena scratch)
{
    LineInfo *li   = c->li;
    iz        skip = 0;
    for (; skip<c->entries.len && c->entries[skip].at<c->f.beg; skip++) {}
    c->entries.data += skip;
    c->entries.len  -= skip;
    c->last = 0;
    c->pe   = lineprologue(li, linefunc(li, c->f.beg));
    if (c->pe < 0) {
        return;  // it has no lines
    }
    c->lo = linefirst(li, c->f.beg);
    c->hi = linefirst(li, c->f.end);
    iz own = linefirst(li, c->pe);
    for (; own<c->hi && !dbgown(li, &li->rows[own]); own++) {}
    if (own==c->hi && !(c->entries.len && c->entries[0].at<c->f.end)) {
        return;  // a library's, most often
    }
    i64 most = ((i64)1<<16) + 256*((i64)(c->f.end-c->f.beg) + 4*(c->hi-c->lo));
    c->work  = most;
    c->rows  = alloc<DbgRow>(&scratch, c->hi - c->lo);
    c->nests = {};
    c->lost  = 1;
    c->in    = 0;
    dbgrows(c, scratch);
    if (dbgloops(c) || (c->entries.len && c->entries[0].at<c->f.end)) {
        dbgnests(c, &scratch);
    }

    iz beg = out->len;
    dbgstatements(c, out);
    dbgturns(c, out);
    dbgcalls(c, out);

    // One for each site. A line's breakpoint takes its first statement and
    // the others in that one's column, its copies (dbgalike), and any that a
    // way leads to past those (dbgneeded). One that only jumps, as back to a
    // loop's condition, counts if all do. Each inlined call has its own.
    DbgPlace *p    = out->data + beg;
    iz        n    = out->len - beg;
    iz        kept = 0;
    sort(p, n, dbglineless, scratch);
    dbgalike(c, p, n);
    c->cut |= c->work <= 0;
    c->work = most;
    dbgneeded(c, scratch, p, n);
    c->cut |= c->work <= 0;
    for (iz i = 0; i < n;) {
        DbgLineOf l = dbglineof(p, n, i);
        while (i < l.end) {
            DbgPlace r    = p[i];
            b32      same = 0;  // of those that count anyhow
            u32      need = 0;
            u32      copy = 0;
            u32      turn = PLACE_TURN;
            for (; i<l.end && p[i].at==r.at; i++) {
                b32 counts = dbgcounts(&l, p+i);
                same |= counts && (i32)p[i].col==l.col && !(p[i].flags & PLACE_MORE);
                need |= counts ? p[i].flags & PLACE_NEED : 0;
                copy |= p[i].flags & PLACE_COPY;
                turn &= p[i].flags;
            }
            r.flags = ((same || need ? (u32)PLACE_BREAK : 0) | (same ? 0 : need) |
                       (r.flags & PLACE_JUMP) | copy | turn) & 0xff;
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
        p[i].flags &= (PLACE_BREAK|PLACE_JUMP|PLACE_COPY|PLACE_NEED);
    }
    out->len = beg + n;
}

// The most places a module may have: a row's each, a call's and its parts',
// and for each byte of its code that may be a loop, that one's turn and the
// calls that begin anew with it, of which there are few.
static iz dbgmost(LineInfo *li, DwInfo *d, Str wasm)
{
    enum : iz { LOOP = 8 };
    iz n = li->rows.len + dbgentrymost(d);
    for (iz i = 0; i < li->funcs.len; i++) {
        for (iz k = li->funcs[i].beg; k < (iz)li->funcs[i].end; k++) {
            n += wasm[k]==WASM_LOOP ? (iz)LOOP : 0;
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
    iz code = 0;  // bytes of a function, each a block's at most
    for (iz i = 0; i < li->funcs.len; i++) {
        iz size = (iz)li->funcs[i].end - (iz)li->funcs[i].beg;
        code = size>code ? size : code;
    }
    DbgSize r = {};
    r.perm    = most*(iz)sizeof(DbgPlace) + 4096 +
                (li->funcs.len + d->calls.len)*(iz)sizeof(DbgScope);
    r.scratch = most*(2*(iz)sizeof(DbgPlace) + 2*(iz)sizeof(DbgNeed)) + 4096 +
                li->rows.len*((iz)sizeof(DbgRow) + 4*(iz)sizeof(DbgLineRows)) +
                code*(3*(iz)sizeof(DbgNest) + (iz)sizeof(DbgBlock)) + 16*(iz)sizeof(DbgLineRows) +
                dbgentrymost(d)*(2*(iz)sizeof(DbgEntry) + 8);
    return r;
}

// A debug module's places, in order. The arenas have dbgsize of most,
// dbgmost's. LineInfo.cut tells if some are missing.
static Slice<DbgPlace> dbgplaces(Arena *perm, Arena scratch, LineInfo *li, DwInfo *d,
                                 swashm_Module *m, iz most)
{
    DbgCode c = {};
    c.li      = li;
    c.d       = d;
    c.m       = m;
    c.wasm    = dbgbytes(m);
    Slice<DbgPlace> all = {};
    all.data  = alloc<DbgPlace>(&scratch, 0);
    all.cap   = most;
    allocbytes(&scratch, most*(iz)sizeof(DbgPlace));  // few modules need a tenth: not zeroed
    c.entries = dbgentries(&scratch, d);
    c.begun   = alloc<DbgBegun>(&scratch, d->calls.len);
    for (iz i = 0; i < li->funcs.len; i++) {
        c.f = li->funcs[i];
        dbgfunc(&c, &all, scratch);
    }
    li->cut = c.cut;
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
    i64 was;    // where it was at the line before in this turn of a loop, for one
                // that has places which then don't count (PLACE_NEED), else 0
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

// Whether a line has places that don't count once it was come to in the same
// turn of a loop: a step from there has to see that turn.
static b32 dbgturning(LineInfo *li, Slice<DbgPlace> places, DbgLine l)
{
    iz        f = l.at<0 ? -1 : linefunc(li, (iz)l.at);
    DbgPlace *p = f<0 ? 0 : dbgplacefrom(places, li->funcs[f].beg);
    b32       r = 0;
    for (; p && p<places.data+places.len && p->at<li->funcs[f].end && !r; p++) {
        r = p->flags&PLACE_NEED && p->line==l.line && p->file==l.file && p->call==l.call;
    }
    return r;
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
    b32 line = place->line==f->line && place->file==f->file;
    b32 more = line && place->at>f->at && !(place->flags & PLACE_COPY);
    f->at  = more ? (i64)place->at : (i64)I64MAX;
    f->was = place->at>f->was ? f->was : 0;  // it's another turn
    return more || (line && f->was && place->flags&PLACE_NEED);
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
        b32 done = !inner && !s->up.depth && place && !more && !s->in.was;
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
