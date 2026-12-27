// Variables of a WebAssembly module's functions
//
// What a stopped call's variables are and hold, by the module's DWARF
// (.debug_info, versions 2 to 5). A compiler keeps a variable on the
// shadow stack, in the module's memory, or in Wasm's own locals, or when
// it optimizes in pieces, for a part of the code alone, or nowhere. It
// also says which calls it put inline, within the functions that made
// them.
//
// dwindex reads a module once: its functions and the calls inlined in
// them, by their code, and its global variables. What a call holds is then
// read as it is asked for (DwView). A variable, or what is in one, has a
// path, as the user's watches do: s.len, p->next, a[3], *p. A listing of
// all (dwlistvars), of a source's globals (dwlistglobals), or of a path's
// (dwlistpath), opens those it is told to.
//
// Free of os_*, as lineinfo.cpp is, whose readers it uses, and as wary:
// what it reads came with a module, and may lie. So entries are read by
// offset, with a count of what may be read in all (DwInfo.work), and
// whatever makes no sense is none.
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    DW_WORK = (i64)1 << 25,  // attributes read for the index, at most,
    DW_LOOK = (i64)1 << 20,  // and for a listing
};

enum : iz {
    DW_DEEP   = 64,           // entries within one another, inlined calls,
    DW_UNITS  = (iz)1 << 16,
    DW_CALLS  = (iz)1 << 20,
    DW_NAME   = 256,          // bytes of a name that a path may have
    DW_VALUE  = 200,          // bytes of a value's text, more or less,
    DW_STRING = 160,          // and of a string's
    DW_LEVEL  = 50,           // rows shown of a level, unless more are asked for,
    DW_ROWS   = 2000,         // and in all,
    DW_BYTES  = (iz)1 << 18,  // of so many bytes
    DW_VARS   = 1000,         // variables in scope
    DW_PIECES = 4096,         // bytes of a variable put together from pieces
    DW_ENUMS  = 256,          // enumerators kept that were found (a power of two)
    DW_NOWHERE = -2,          // no scope, not even the outermost, which is -1
};

enum : u32 {
    DW_TAG_array     = 0x01, DW_TAG_class     = 0x02, DW_TAG_enum      = 0x04,
    DW_TAG_param     = 0x05, DW_TAG_block     = 0x0b, DW_TAG_member    = 0x0d,
    DW_TAG_pointer   = 0x0f, DW_TAG_reference = 0x10, DW_TAG_struct    = 0x13,
    DW_TAG_functype  = 0x15, DW_TAG_typedef   = 0x16, DW_TAG_union     = 0x17,
    DW_TAG_variant   = 0x19, DW_TAG_inherit   = 0x1c, DW_TAG_inlined   = 0x1d,
    DW_TAG_memberptr = 0x1f, DW_TAG_subrange  = 0x21, DW_TAG_base      = 0x24,
    DW_TAG_const     = 0x26, DW_TAG_enumerator = 0x28, DW_TAG_function = 0x2e,
    DW_TAG_variants  = 0x33, DW_TAG_variable  = 0x34, DW_TAG_volatile  = 0x35,
    DW_TAG_restrict  = 0x37, DW_TAG_namespace = 0x39, DW_TAG_unknown   = 0x3b,
    DW_TAG_rvalue    = 0x42,
    DW_TAG_atomic    = 0x47,
};

enum : u64 {
    DW_AT_location   = 0x02, DW_AT_name       = 0x03, DW_AT_size       = 0x0b,
    DW_AT_bitoffset  = 0x0c, DW_AT_bitsize    = 0x0d, DW_AT_lines      = 0x10,
    DW_AT_low        = 0x11, DW_AT_high       = 0x12, DW_AT_discr      = 0x15,
    DW_AT_discrvalue = 0x16, DW_AT_value      = 0x1c, DW_AT_lower      = 0x22,
    DW_AT_upper      = 0x2f, DW_AT_origin     = 0x31, DW_AT_artificial = 0x34,
    DW_AT_count      = 0x37, DW_AT_member     = 0x38, DW_AT_declfile   = 0x3a,
    DW_AT_declline   = 0x3b, DW_AT_declared   = 0x3c,
    DW_AT_encoding   = 0x3e, DW_AT_external   = 0x3f, DW_AT_frame      = 0x40,
    DW_AT_spec       = 0x47, DW_AT_type       = 0x49, DW_AT_ranges     = 0x55,
    DW_AT_callcolumn = 0x57, DW_AT_callfile   = 0x58, DW_AT_callline   = 0x59,
    DW_AT_databit    = 0x6b,
    DW_AT_strbase    = 0x72, DW_AT_addrbase   = 0x73, DW_AT_rangebase  = 0x74,
    DW_AT_locbase    = 0x8c,
};

enum : u64 {  // DW_AT_encoding's
    DW_ATE_address  = 1, DW_ATE_boolean = 2, DW_ATE_complex   = 3, DW_ATE_float = 4,
    DW_ATE_signed   = 5, DW_ATE_char    = 6, DW_ATE_unsigned  = 7, DW_ATE_uchar = 8,
    DW_ATE_utf      = 0x10,
    DW_ATE_csigned  = 0x80, DW_ATE_cunsigned = 0x81,  // clang's, for a _Complex int
};

struct DwAbbrev {     // an entry's layout
    u64 code;
    u32 tag;
    b32 kids;
    iz  attrs;        // its attributes and their forms, in .debug_abbrev
};

struct DwUnit {
    iz  beg;          // its header, which its references count from
    iz  die;          // its first entry
    iz  end;
    i32 version;
    i32 asz;          // bytes of an address
    iz  abbrevs;      // its layouts, in DwInfo.abbrevs
    iz  nabbrevs;
    iz  table;        // its line table, in LineInfo.tables, or -1
    u64 base;         // where its lists of ranges count from
    u64 strbase, addrbase, rangebase, locbase;
};

// A function, or an inlined call of one.
struct DwCall {
    i32 off;          // its entry
    i32 unit;
    i32 up;           // the call that it is in, in DwInfo.calls; -1 for a function
    i32 file;         // where that calls it: in LineInfo.files, or -1,
    i32 line;         // and the line, 0 if it isn't known,
    i32 col;          // and the column, likewise
    i32 origin;       // the entry of what is inlined, 0 for none
};

// From a byte of the module's file up to the next span, the code is that
// of a call, the innermost, or of none known (-1).
struct DwSpan {
    u32 at;
    i32 call;
};

struct DwGlobal {
    i32 off;
    i32 unit;
    u32 name;         // its name's hash
    b32 own;          // declared in a source of the plugin's own
};

// A namespace, or a class, which has names of its own.
struct DwNest {
    i32 off;          // its entry,
    i32 end;          // and where what is in that ends
    i32 up;           // the one that it is in, in DwInfo.nests, or -1
    i32 size;         // a class's that is defined, else -1
    u32 name;         // its name's hash, 0 for none
    b32 some;         // other classes of its whole name have another size
    u64 full;         // the hash of its whole name; one's own, if it has none
};

struct DwInfo {
    LineInput       in;       // its sections
    Slice<DwUnit>   units;    // by offset
    Slice<DwAbbrev> abbrevs;
    Slice<DwCall>   calls;    // each after the one that it is in
    Slice<DwSpan>   spans;    // by offset
    Slice<DwGlobal> globals;
    Slice<DwNest>   nests;    // by offset
    Slice<i32>      types;    // a table of the classes that are defined, by
                              // their whole names: in nests, and one, or 0
    Str             err;      // why there are none
    i64             work;     // attributes that may still be read
};


// Entries

struct DwDie {
    DwUnit *u     = {};
    iz      off   = {};
    iz      at    = {};  // its attributes' values
    iz      attrs = {};  // and their layout
    u32     tag   = {};  // 0 for none, as at the end of another's
    b32     kids  = {};
    b32     bad   = {};  // there is no more to read
};

static DwDie dwdie(DwInfo *d, DwUnit *u, iz off)
{
    DwDie r    = {u, off};
    DwCur c    = {takehead(d->in.info, u->end), off};
    u64   code = dwuleb(&c);
    r.at  = c.at;
    r.bad = c.bad || off<u->die || d->work<0;
    if (!code || r.bad) {
        return r;
    }
    DwAbbrev *all = d->abbrevs.data + u->abbrevs;
    DwAbbrev *ab  = code<=(u64)u->nabbrevs ? all + (code - 1) : 0;
    for (iz i = 0; (!ab || ab->code!=code) && i<u->nabbrevs; i++) {
        ab = &all[i];  // not numbered from 1 up, as compilers do
        d->work--;
    }
    r.bad = !ab || ab->code!=code;
    if (!r.bad) {
        r.tag   = ab->tag;
        r.kids  = ab->kids;
        r.attrs = ab->attrs;
    }
    return r;
}

// Read an entry's attributes: those in want, n of them, into got. Returns
// where it ends, for an entry that is damaged where its unit does. One that
// isn't there, or that there was no work left to read, has none.
static iz dwattrs(DwInfo *d, DwDie *e, u64 const *want, DwVal *got, i32 n)
{
    DwUnit *u = e->u;
    if (!u) {
        return 0;
    }
    DwCur t = {d->in.abbrev, e->attrs};
    DwCur c = {takehead(d->in.info, u->end), e->at};
    for (; e->tag && d->work>=0; d->work--) {
        u64 at       = dwuleb(&t);
        u64 form     = dwuleb(&t);
        i64 implicit = form==DW_FORM_implicit ? dwsleb(&t) : 0;
        if (t.bad || c.bad) {
            break;
        } else if (!at && !form) {
            return c.at;
        }
        DwVal v = dwform(&c, form, implicit, u->asz, u->version);
        d->work -= form==DW_FORM_string ? v.s.len/16 : 0;  // to find its end
        for (i32 i = 0; i < n; i++) {
            got[i] = want[i]==at && !c.bad ? v : got[i];
        }
    }
    return u->end;
}

static DwVal dwattr(DwInfo *d, DwDie *e, u64 at)
{
    DwVal v = {};
    dwattrs(d, e, &at, &v, 1);
    return v;
}

// The entry that an attribute's value names.
static DwDie dwref(DwInfo *d, DwUnit *u, DwVal v)
{
    switch (v.form) {
    case DW_FORM_ref1:
    case DW_FORM_ref2:
    case DW_FORM_ref4:
    case DW_FORM_ref8:
    case DW_FORM_refudata:
        return v.u<(u64)(u->end-u->beg) ? dwdie(d, u, u->beg+(iz)v.u) : DwDie{};
    case DW_FORM_refaddr:
        iz lo = 0;
        for (iz hi = d->units.len; lo < hi;) {
            iz mid = lo + (hi - lo)/2;
            if ((u64)d->units[mid].end <= v.u) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo<d->units.len && v.u<=(u64)d->in.info.len ?
               dwdie(d, &d->units[lo], (iz)v.u) : DwDie{};
    }
    return {};
}

static DwDie dwfollow(DwInfo *d, DwDie *e, u64 at)
{
    return e->tag ? dwref(d, e->u, dwattr(d, e, at)) : DwDie{};
}

// A number that is there as such, or dflt: what an expression would have
// to compute is not.
static i64 dwnum(DwVal v, i64 dflt)
{
    switch (v.form) {
    case DW_FORM_data1:
    case DW_FORM_data2:
    case DW_FORM_data4:
    case DW_FORM_data8:
    case DW_FORM_sdata:
    case DW_FORM_udata:
    case DW_FORM_implicit: return (i64)v.u;
    }
    return dflt;
}

static u64 dwaddrx(DwInfo *d, DwUnit *u, u64 i)  // -1 if there is none
{
    u64   most = (u64)d->in.addr.len;
    DwCur c    = {d->in.addr, u->addrbase<=most && i<=most ? (iz)(u->addrbase) : -1};
    dwbytes(&c, i*(u64)u->asz);
    u64 r = dwint(&c, u->asz);
    return c.bad ? (u64)-1 : r;
}

static u64 dwaddr(DwInfo *d, DwUnit *u, DwVal v)
{
    return v.form==DW_FORM_addr ? v.u : v.form ? dwaddrx(d, u, v.u) : (u64)-1;
}

// An entry's name: its own, or that of the one it is an instance of, or
// that it completes.
static Str dwname(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_name, DW_AT_origin, DW_AT_spec};
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal v[3] = {};
        dwattrs(d, &e, want, v, 3);
        if (v[0].form) {
            Str r = dwtext(&d->in, e.u->strbase, v[0]);
            d->work -= r.len/16;
            return r;
        }
        e = dwref(d, e.u, v[1].form ? v[1] : v[2]);
    }
    return {};
}

// The entries within another, not those within them.
struct DwKids {
    DwUnit *u;
    iz      at;     // the next to read
    i32     depth;  // of those read, the entries it is in
    b32     over;
};

static DwKids dwkids(DwInfo *d, DwDie *e)
{
    DwKids r = {};
    r.u    = e->u;
    r.over = !e->tag || !e->kids;
    r.at   = r.over ? 0 : dwattrs(d, e, 0, 0, 0);
    return r;
}

static DwDie dwkid(DwInfo *d, DwKids *k)  // the next, none past the last
{
    while (!k->over) {
        DwDie e = dwdie(d, k->u, k->at);
        if (e.bad || (!e.tag && !k->depth)) {
            k->over = 1;
        } else if (!e.tag) {
            k->at = e.at;
            k->depth--;
        } else {
            b32 own = !k->depth;
            k->at     = dwattrs(d, &e, 0, 0, 0);
            k->depth += e.kids;
            if (own) {
                return e;
            }
        }
        d->work--;
    }
    return {};
}


// Ranges of code
//
// .debug_ranges and .debug_loc before version 5, .debug_rnglists and
// .debug_loclists from it on. A location's range has its expression.

struct DwList {
    DwUnit *u;
    DwCur   c;
    u64     base;
    b32     locs;
};

struct DwRange {
    b32 ok;
    u64 lo;   // from the code section's payload
    u64 hi;
    Str expr;
};

static DwList dwlist(DwInfo *d, DwUnit *u, DwVal v, b32 locs)
{
    DwList r = {};
    Str old  = locs ? d->in.loc : d->in.ranges;
    Str now  = locs ? d->in.loclists : d->in.rnglists;
    u64 from = locs ? u->locbase : u->rangebase;
    r.u    = u;
    r.c.b  = u->version<5 ? old : now;
    r.base = u->base;
    r.locs = locs;
    u64 most = (u64)r.c.b.len;
    u64 off  = v.u;
    if (v.form==DW_FORM_loclistx || v.form==DW_FORM_rnglistx) {
        DwCur t = {r.c.b, from<=most ? (iz)from : -1};
        dwbytes(&t, v.u<=most ? 4*v.u : most+1);
        off = from + dwint(&t, 4);
        off = t.bad ? most+1 : off;
    }
    r.c.at = off<=most ? (iz)off : -1;
    return r;
}

static DwRange dwrange(DwInfo *d, DwList *l)  // the next, not ok past the last
{
    DwUnit *u   = l->u;
    DwCur  *c   = &l->c;
    i32     asz = u->asz;
    while (!c->bad && d->work>=0) {
        DwRange r = {};
        d->work--;
        if (u->version < 5) {
            r.lo = dwint(c, asz);
            r.hi = dwint(c, asz);
            if (!r.lo && !r.hi) {
                return {};
            } else if (r.lo == (u64)-1>>(64-8*asz)) {
                l->base = r.hi;
                continue;
            }
            r.lo  += l->base;
            r.hi  += l->base;
            r.expr = l->locs ? dwbytes(c, dwint(c, 2)) : Str{};
            r.ok   = !c->bad;
            return r;
        }
        i32 op = (i32)dwint(c, 1);
        if (l->locs && op==5) {
            r.hi = (u64)-1;  // for the code that no other covers
            op   = -1;
        }
        op -= l->locs && op>5;  // from there on, those of ranges
        switch (op) {
        case 1: l->base = dwaddrx(d, u, dwuleb(c)); continue;
        case 5: l->base = dwint(c, asz); continue;
        case 2: r.lo = dwaddrx(d, u, dwuleb(c)); r.hi = dwaddrx(d, u, dwuleb(c)); break;
        case 3: r.lo = dwaddrx(d, u, dwuleb(c)); r.hi = r.lo + dwuleb(c); break;
        case 4: r.lo = l->base + dwuleb(c); r.hi = l->base + dwuleb(c); break;
        case 6: r.lo = dwint(c, asz); r.hi = dwint(c, asz); break;
        case 7: r.lo = dwint(c, asz); r.hi = r.lo + dwuleb(c); break;
        case -1: break;
        default: return {};
        }
        r.expr = l->locs ? dwbytes(c, dwuleb(c)) : Str{};
        r.ok   = !c->bad;
        return r;
    }
    return {};
}

// The code of a function, a call or a block: the range from low to high,
// or a list of them.
struct DwCode {
    b32     one;
    DwRange range;
    DwList  list;
};

static DwCode dwcode(DwInfo *d, DwUnit *u, DwVal low, DwVal high, DwVal ranges)
{
    DwCode r = {};
    if (low.form && high.form) {
        r.one      = 1;
        r.range.lo = dwaddr(d, u, low);
        r.range.hi = dwnum(high, -1)<0 ? dwaddr(d, u, high) : r.range.lo + high.u;
        r.range.ok = 1;
    } else if (ranges.form) {
        r.list = dwlist(d, u, ranges, 0);
    }
    return r;
}

static DwRange dwnext(DwInfo *d, DwCode *c)
{
    DwRange r = c->one ? c->range : c->list.u ? dwrange(d, &c->list) : DwRange{};
    c->range = {};
    return r;
}

static b32 dwcovers(DwInfo *d, DwDie *e, u64 pc)
{
    static u64 const want[] = {DW_AT_low, DW_AT_high, DW_AT_ranges};
    DwVal v[3] = {};
    dwattrs(d, e, want, v, 3);
    DwCode c = dwcode(d, e->u, v[0], v[1], v[2]);
    for (DwRange r; (r = dwnext(d, &c)).ok;) {
        if (r.lo<=pc && pc<r.hi) {
            return 1;
        }
    }
    return 0;
}


// The index

static Str dwtoobig = "its debug info is too large";

struct DwRaw {     // a range of a call's code
    u32 lo;
    u32 hi;
    i32 call;
    i32 deep;      // the calls that it is in
};

static b32 dwrawless(DwRaw *a, DwRaw *b)
{
    return a->lo!=b->lo ? a->lo<b->lo : a->deep<b->deep;
}

struct DwBuild {
    LineCtx         x;         // for its checks of room
    LineInfo       *li;
    DwInfo          d;
    Slice<DwRaw>    raws;
    iz              ntypes;    // nests that go into DwInfo.types
};

static u32 dwhash(Str s)  // of a name, 0 for none
{
    return s.len ? (u32)hash(s) | 1 : 0;
}

static u64 dwfullname(Slice<DwNest> all, i32 up, u64 name)  // of one in another
{
    u64 h = ((up<0 ? 0 : all[up].full) ^ name) * 1111111111111111111u;
    return h ^ h>>32;
}

static b32 dwisstruct(u32 tag)
{
    return tag==DW_TAG_struct || tag==DW_TAG_class || tag==DW_TAG_union;
}

static void dwreadunits(DwBuild *x, Arena *a)
{
    static u64 const want[] = {
        DW_AT_low, DW_AT_lines, DW_AT_strbase, DW_AT_addrbase, DW_AT_rangebase, DW_AT_locbase,
    };
    DwInfo *d    = &x->d;
    u64     same = 0;  // the last one's layouts, and one: units may share them
    for (DwCur c = {d->in.info}; c.at<c.b.len && !x->x.err.len;) {
        DwUnit u = {};
        u.beg = c.at;
        Str   s  = dwbytes(&c, dwint(&c, 4));
        DwCur h  = {s};
        u.end     = c.at;
        u.version = (i32)dwint(&h, 2);
        i32 type  = u.version<5 ? 1 : (i32)dwint(&h, 1);
        u.asz     = u.version<5 ? 0 : (i32)dwint(&h, 1);
        u64 table = dwint(&h, 4);
        u.asz     = u.version<5 ? (i32)dwint(&h, 1) : u.asz;
        u.die     = u.beg + 4 + h.at;
        if (c.bad) {
            break;  // cut short, or DWARF's 64-bit format
        } else if (h.bad || u.version<2 || u.version>5 || type!=1 || (u.asz!=4 && u.asz!=8)) {
            continue;
        }

        DwUnit *last = d->units.len ? &d->units[d->units.len-1] : 0;
        if (last && same==table+1) {
            u.abbrevs  = last->abbrevs;
            u.nabbrevs = last->nabbrevs;
        } else {
            u.abbrevs = d->abbrevs.len;
            DwCur t = {d->in.abbrev, table<(u64)d->in.abbrev.len ? (iz)table : -1};
            while (!t.bad && !x->x.err.len && d->work>=0) {
                DwAbbrev ab = {};
                ab.code = dwuleb(&t);
                if (!ab.code) {
                    break;
                }
                ab.tag   = (u32)dwuleb(&t);
                ab.kids  = !!dwint(&t, 1);
                ab.attrs = t.at;
                for (b32 more = 1; more && d->work>=0; d->work--) {
                    u64 at   = dwuleb(&t);
                    u64 form = dwuleb(&t);
                    if (form == DW_FORM_implicit) {
                        dwsleb(&t);
                    }
                    more = !t.bad && (at || form);
                }
                d->abbrevs = linepush(&x->x, a, d->abbrevs, ab);
            }
            u.nabbrevs = d->abbrevs.len - u.abbrevs;
        }
        same = table + 1;
        d->units = linepush(&x->x, a, d->units, u);
        if (x->x.err.len || d->units.len>DW_UNITS) {
            x->x.err = dwtoobig;
            break;
        }

        // Its bases come after what counts from them, so they are read twice
        DwUnit *k    = &d->units[d->units.len-1];
        DwDie   e    = dwdie(d, k, k->die);
        DwVal   v[6] = {};
        dwattrs(d, &e, want, v, countof(v));
        k->strbase   = v[2].u;
        k->addrbase  = v[3].u;
        k->rangebase = v[4].u;
        k->locbase   = v[5].u;
        k->base      = v[0].form ? dwaddr(d, k, v[0]) : 0;
        k->table     = -1;
        for (iz lo = 0, hi = x->li->tables.len; v[1].form && lo<hi;) {
            iz mid = lo + (hi - lo)/2;
            u64 at = x->li->tables[mid].off;
            k->table = at==v[1].u ? mid : k->table;
            lo = at<v[1].u ? mid+1 : lo;
            hi = at<v[1].u ? hi : mid;
        }
    }
}

// A unit's file, by its line table's number for it: in LineInfo.files, or
// -1.
static i32 dwfile(LineInfo *li, DwUnit *u, i64 i)
{
    LineTable *t = u->table<0 ? 0 : &li->tables[u->table];
    return t && i>=0 && i<t->count ? li->names[t->first+(iz)i] : -1;
}

// A unit's functions, the calls inlined in them, its variables that are
// no function's, and its scopes.
static void dwreadcalls(DwBuild *x, Arena *a, iz unit)
{
    static u64 const wantcall[] = {
        DW_AT_low, DW_AT_high, DW_AT_ranges, DW_AT_callfile, DW_AT_callline,
        DW_AT_callcolumn, DW_AT_origin,
    };
    static u64 const wantvar[] = {
        DW_AT_name, DW_AT_spec, DW_AT_declared, DW_AT_size, DW_AT_declfile,
    };
    DwInfo *d           = &x->d;
    DwUnit *u           = &d->units[unit];
    u64     most        = (u64)d->in.codelen;
    i32     in[DW_DEEP] = {};  // the call that each entry at hand is in, and one;
                               // -1 in a function without code
    i32     deep[DW_DEEP] = {};
    i32     nest[DW_DEEP] = {};  // the one that each entry at hand is in, and one
    i32     mine[DW_DEEP] = {};  // and that which its parent is, likewise
    iz      depth       = 0;
    for (iz off = u->die; !x->x.err.len;) {
        DwDie e = dwdie(d, u, off);
        if (e.bad) {
            break;
        } else if (!e.tag) {
            off = e.at;
            if (depth<DW_DEEP && mine[depth]) {
                d->nests[mine[depth]-1].end = (i32)off;
            }
            if (--depth <= 0) {
                break;
            }
            continue;
        }
        iz  at   = depth<DW_DEEP ? depth : DW_DEEP-1;
        i32 call = in[at];
        i32 many = deep[at];
        b32 code = e.tag==DW_TAG_function || e.tag==DW_TAG_inlined;
        b32 var  = e.tag==DW_TAG_variable && !call;
        b32 type = dwisstruct(e.tag);
        b32 scope  = type || e.tag==DW_TAG_namespace;
        i32 self = 0;
        DwVal v[countof(wantcall)] = {};
        i32   want = code ? (i32)countof(wantcall) : var || scope ? (i32)countof(wantvar) : 0;
        off = dwattrs(d, &e, code ? wantcall : wantvar, v, want);
        if (code) {
            DwCall k = {};
            k.off  = (i32)e.off;
            k.unit = (i32)unit;
            k.up   = e.tag==DW_TAG_inlined ? call-1 : -1;
            k.file = k.up<0 ? -1 : dwfile(x->li, u, dwnum(v[3], -1));
            i64 line = dwnum(v[4], 0);
            k.line = k.up<0 || line<0 || line>0x7fffffff ? 0 : (i32)line;
            i64 col = dwnum(v[5], 0);
            k.col    = k.up<0 || col<0 || col>0xffffff ? 0 : (i32)col;
            k.origin = k.up<0 ? 0 : (i32)dwref(d, u, v[6]).off;
            many   = k.up<0 ? 0 : many+1;
            iz     had = x->raws.len;
            DwCode c   = dwcode(d, u, v[0], v[1], v[2]);
            for (DwRange r; many<DW_DEEP && (r = dwnext(d, &c)).ok;) {
                if (r.lo && r.lo<r.hi && r.hi<=most) {
                    DwRaw s = {};
                    s.lo   = (u32)(d->in.code + (iz)r.lo);
                    s.hi   = (u32)(d->in.code + (iz)r.hi);
                    s.call = (i32)d->calls.len;
                    s.deep = many;
                    x->raws = linepush(&x->x, a, x->raws, s);
                }
            }
            call = -1;
            if (x->raws.len>had && (k.up>=0 || e.tag==DW_TAG_function)) {
                d->calls = linepush(&x->x, a, d->calls, k);
                call     = (i32)d->calls.len;
            }
            x->raws.len = call>0 ? x->raws.len : had;
            if (d->calls.len>DW_CALLS || x->raws.len>2*DW_CALLS) {
                x->x.err = dwtoobig;
            }
        } else if (var && (v[0].form || v[1].form) && !v[2].form) {
            DwDie    of  = v[4].form ? DwDie{} : dwref(d, u, v[1]);
            DwVal    at  = of.tag ? dwattr(d, &of, DW_AT_declfile) : v[4];
            i32      f   = dwfile(x->li, u, dwnum(at, -1));
            b32      own = f>=0 && x->li->files[f].own;
            DwGlobal g   = {(i32)e.off, (i32)unit, dwhash(dwname(d, e)), own};
            d->globals = linepush(&x->x, a, d->globals, g);
        } else if (scope) {
            i64    size = v[2].u ? -1 : dwnum(v[3], -1);
            DwNest k    = {};
            k.off  = (i32)e.off;
            k.end  = (i32)off;
            k.up   = nest[at] - 1;
            k.size = type && size>=0 && size<=0x7fffffff ? (i32)size : -1;
            k.name = dwhash(dwname(d, e));
            k.full = dwfullname(d->nests, k.up, k.name ? k.name : (u64)e.off<<32);
            k.size = k.name ? k.size : -1;
            if (e.kids || k.size>=0) {
                x->ntypes += k.size >= 0;
                d->nests   = linepush(&x->x, a, d->nests, k);
                self       = (i32)d->nests.len;
            }
        }
        if (e.kids) {
            depth++;
            if (depth < DW_DEEP) {
                in[depth]   = call;
                deep[depth] = many;
                nest[depth] = self ? self : nest[at];
                mine[depth] = self;
            }
        } else if (!depth) {
            break;
        }
    }
}

template<typename T>
static Slice<T> dwkeep(DwBuild *x, Arena *perm, Slice<T> s)
{
    Slice<T> r = {};
    if (lineroom(&x->x, perm, s.len*(iz)sizeof(T)+16)) {
        r.data = alloc<T>(perm, s.len);
        r.len  = r.cap = s.len;
        if (s.len) {
            copybytes(r.data, s.data, s.len*(iz)sizeof(T));
        }
    }
    return r;
}

static void dwspanpush(Slice<DwSpan> *s, u32 at, i32 call)
{
    if (s->len && s->data[s->len-1].at==at) {
        s->data[s->len-1].call = call;
    } else if (!s->len || s->data[s->len-1].call!=call) {
        s->data[s->len++] = {at, call};
    }
}

// The innermost call at each byte. A call's code lies within the code of
// the call it is in, but where the module lies.
static Slice<DwSpan> dwspans(DwBuild *x, Arena *perm, Arena scratch)
{
    Slice<DwSpan> r = {};
    Slice<DwRaw>  s = x->raws;
    if (!lineroom(&x->x, &scratch, s.len*(iz)sizeof(DwRaw)+16) ||
            !lineroom(&x->x, perm, 2*s.len*(iz)sizeof(DwSpan)+16)) {
        return r;
    }
    sort(s.data, s.len, dwrawless, scratch);
    r.data = alloc<DwSpan>(perm, 2*s.len);
    r.cap  = 2*s.len;
    DwRaw in[DW_DEEP+1];
    i32   n = 0;
    for (iz i = 0; i < s.len; i++) {
        for (; n && in[n-1].hi<=s[i].lo; n--) {
            dwspanpush(&r, in[n-1].hi, n>1 ? in[n-2].call : -1);
        }
        if (n < countof(in)) {
            dwspanpush(&r, s[i].lo, s[i].call);
            in[n] = s[i];
            in[n].hi = n && in[n-1].hi<s[i].hi ? in[n-1].hi : s[i].hi;
            n++;
        }
    }
    for (; n; n--) {
        dwspanpush(&r, in[n-1].hi, n>1 ? in[n-2].call : -1);
    }
    return r;
}

// The table of the classes by their whole names, the first of each: they
// are defined in each file that needs them.
static Slice<i32> dwtypes(DwBuild *x, Arena *perm, Slice<DwNest> nests)
{
    Slice<i32> r   = {};
    iz         cap = 16;
    for (; cap < 2*x->ntypes; cap *= 2) {}
    if (x->x.err.len || !lineroom(&x->x, perm, cap*(iz)sizeof(i32)+16)) {
        return r;
    }
    r = {alloc<i32>(perm, cap), cap, cap};
    for (iz i = 0; i<nests.len && x->d.work>=0; i++) {
        DwNest *n = &nests[i];
        iz      k = (iz)(n->full & (u64)(cap-1));
        for (; n->size>=0 && r[k] && nests[r[k]-1].full!=n->full; x->d.work--) {
            k = (k+1) & (cap-1);
        }
        if (n->size>=0 && r[k]) {
            nests[r[k]-1].some |= nests[r[k]-1].size != n->size;
        } else if (n->size >= 0) {
            r[k] = (i32)i + 1;
        }
    }
    return r;
}

struct DwSize {
    iz perm;
    iz scratch;
};

static DwSize dwsize(LineInput *in)  // what to reserve for dwindex
{
    DwSize r = {};
    r.perm    = 6*in->info.len + 4*in->abbrev.len + ((iz)1 << 20);
    r.scratch = 3*r.perm;
    return r;
}

// Read a module's functions, inlined calls and globals into perm, by its
// sections and its lines. The arenas have dwsize's room.
static DwInfo dwindex(Arena *perm, Arena scratch, LineInput *in, LineInfo *li)
{
    DwInfo r = {};
    r.in = *in;
    if (!in->info.len || !in->abbrev.len) {
        r.err = "it has no debug info";
        return r;
    }
    DwBuild x = {};
    x.x.in   = in;
    x.li     = li;
    x.d.in   = *in;
    x.d.work = DW_WORK;
    byte *save = perm->beg;
    dwreadunits(&x, &scratch);
    for (iz i = 0; i<x.d.units.len && !x.x.err.len; i++) {
        dwreadcalls(&x, &scratch, i);
    }
    r.units   = dwkeep(&x, perm, x.d.units);
    r.abbrevs = dwkeep(&x, perm, x.d.abbrevs);
    r.calls   = dwkeep(&x, perm, x.d.calls);
    r.globals = dwkeep(&x, perm, x.d.globals);
    r.nests   = dwkeep(&x, perm, x.d.nests);
    r.types   = dwtypes(&x, perm, r.nests);
    r.spans   = dwspans(&x, perm, scratch);
    if (x.x.err.len || x.d.work<0) {
        perm->beg = save;
        r = {};
        r.in  = *in;
        r.err = dwtoobig;
    } else if (!r.calls.len) {
        r.err = "its debug info has no functions";
    }
    return r;
}

// The first span that begins past an offset, by place.
static iz dwspanfrom(DwInfo *d, iz off)
{
    iz lo = 0;
    for (iz hi = d->spans.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)d->spans[mid].at <= off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// The innermost call whose code a byte of the module's file is, by place
// in calls, or -1.
static i32 dwcallat(DwInfo *d, iz off)
{
    iz s = dwspanfrom(d, off);
    return s ? d->spans[s-1].call : -1;
}

static DwDie dwcalldie(DwInfo *d, i32 call)
{
    DwCall *c = &d->calls[call];
    return dwdie(d, &d->units[c->unit], c->off);
}

static DwDie dwentry(DwInfo *d, i32 off)  // by its offset alone
{
    DwVal at = {};
    at.form = DW_FORM_refaddr;
    at.u    = (u64)off;
    return dwref(d, 0, at);
}

// Where a function is declared, by its entry: the file in LineInfo.files,
// or -1, and the line.
struct DwDecl {
    i32 file;
    i32 line;
};

static DwDecl dwdecl(DwInfo *d, LineInfo *li, i32 off)
{
    static u64 const want[] = {
        DW_AT_declfile, DW_AT_declline, DW_AT_origin, DW_AT_spec,
    };
    DwDecl r = {-1, 0};
    DwDie  e = dwentry(d, off);
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal v[4] = {};
        dwattrs(d, &e, want, v, 4);
        i64 line = dwnum(v[1], 0);
        if (line>0 && line<=0x7fffffff) {
            r.file = dwfile(li, e.u, dwnum(v[0], -1));
            r.line = (i32)line;
            return r;
        }
        e = dwref(d, e.u, v[2].form ? v[2] : v[3]);
    }
    return r;
}

static b32 dwinlined(DwInfo *d, i32 call)
{
    return call>=0 && d->calls[call].up>=0;
}

// Whether a call is another, or one in it. One not known is a function's.
static b32 dwwithin(DwInfo *d, i32 call, i32 of)
{
    if (!dwinlined(d, of)) {
        return 1;  // they are of one function
    }
    for (; call>of; call = d->calls[call].up) {}
    return call == of;
}


// A stopped call

// A value of Wasm's own: a local's, a global's, or an operand's.
struct DwWord {
    b32 ok;
    i32 size;  // in bytes; of a local that isn't set yet too, which isn't ok
    u64 u;
    u64 hi;    // of 16 bytes
};

enum : i32 {   // where one is (DW_OP_WASM_location)
    DW_LOCAL,
    DW_GLOBAL,
    DW_OPERAND,
};

// What a function's frame holds, which the debugger reads for this.
typedef DwWord DwReader(void *ctx, i32 kind, u64 i);
// The name of the function that a function pointer is to, or null.
typedef Str    DwNamer(void *ctx, u64 i);

struct DwVar {
    DwDie e;
    Str   name;
    iz    from;  // the entry that it is a copy of (DW_AT_abstract_origin), or -1
};

struct DwEnum {  // an enumerator that was found
    i32 type;    // its enum's entry,
    i32 off;     // and its own
    u64 value;
};

struct DwView {
    DwInfo   *d;
    Str       mem;    // the module's memory
    DwReader *read;
    DwNamer  *namer;
    void     *ctx;
    u64       pc;     // where it is, from the code section's payload
    i32       call;   // which of its calls to look at, in DwInfo.calls
    b32       early;  // before the end of its function's prologue
    iz        most;   // bytes of a value's text, 0 for DW_VALUE

    // By dwview
    Arena        tmp;    // for what is done with at once
    Slice<DwVar> vars;   // in scope, the outermost first
    DwUnit      *unit;
    Str          frame;  // its function's DW_AT_frame_base
    i32          nest;   // what its function is in, in DwInfo.nests, or -1
    b32          part;   // there may be more in scope than was looked through
    Str          unfit;  // why its function's locals can't be trusted, if so
    b32          count;  // an array's is being read from a variable
    DwEnum      *enums;  // DW_ENUMS
};

// Something with a type, in memory or as its bytes are here, as those of
// a value in one of Wasm's locals are.
struct DwObj {
    DwDie type  = {};  // as it was declared, none for void
    i32   dim   = {};  // of an array, the dimensions its path went by
    b32   mem   = {};
    u64   at    = {};
    Str   bytes = {};
    Str   known = {};  // a 0 for each of the bytes that isn't; null for all
    i32   bit   = {};  // a bit field's first, and how many: 0 for no such
    i32   bits  = {};
    Str   why   = {};  // why it has no value, null if it has
};

static Str dwgone  = "optimized away";
static Str dwsome  = "partly optimized away";
static Str dwlost  = "its address is outside of memory";
static Str dwodd   = "its place can't be made out";
static Str dwmoved = "its debug info doesn't fit its code";
static Str dwspent = "there is too much debug info to look through";
static Str dwforeign = "its type isn't defined in the debug info";
static Str dwwide  = "it is too wide to show";

static DwObj dwnone(DwDie type, Str why)
{
    DwObj r = {type};
    r.why = why;
    return r;
}


// Types

static b32 dwnamesonly(u32 tag)  // it only names or qualifies another
{
    switch (tag) {
    case DW_TAG_typedef:
    case DW_TAG_const:
    case DW_TAG_volatile:
    case DW_TAG_restrict:
    case DW_TAG_atomic: return 1;
    }
    return 0;
}

// The innermost of the scopes that an entry is in, or -1.
static i32 dwnestof(DwInfo *d, i32 off)
{
    iz lo = 0;
    for (iz hi = d->nests.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if (d->nests[mid].off < off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    i32 r = (i32)lo - 1;
    for (; r>=0 && d->nests[r].end<=off; r = d->nests[r].up) {}
    return r;
}

static b32 dwdeclared(DwInfo *d, DwDie *t)  // a class, defined elsewhere
{
    return dwisstruct(t->tag) && dwattr(d, t, DW_AT_declared).u;
}

// A class that is only declared, as its definition, if the module has just
// the one, or some that are of a size: C++ has its classes described with
// their constructors alone, or their first virtual function.
static DwDie dwdefined(DwInfo *d, DwDie t)
{
    u32 name = dwhash(dwname(d, t));
    iz  cap  = d->types.len;
    if (!name || !cap) {
        return t;
    }
    u64 full = dwfullname(d->nests, dwnestof(d, (i32)t.off), name);
    iz  k    = (iz)(full & (u64)(cap-1));
    for (; d->types[k] && d->work>=0; k = (k+1) & (cap-1)) {
        DwNest *n = &d->nests[d->types[k]-1];
        if (n->full == full) {
            return n->some ? t : dwentry(d, n->off);
        }
        d->work--;
    }
    return t;
}

// A type past its names and qualifiers, none for void.
static DwDie dwbare(DwInfo *d, DwDie t)
{
    for (i32 i = 0; i<DW_DEEP && dwnamesonly(t.tag); i++) {
        t = dwfollow(d, &t, DW_AT_type);
    }
    return dwnamesonly(t.tag) ? DwDie{} : dwdeclared(d, &t) ? dwdefined(d, t) : t;
}

// Whether it is a pointer to a member function, which is two words: the
// function's pointer, or for a virtual one its place in the class's table,
// and twice what to add to the object's address, and one if it is virtual.
static b32 dwismethod(DwInfo *d, DwDie *t)
{
    return t->tag==DW_TAG_memberptr &&
           dwbare(d, dwfollow(d, t, DW_AT_type)).tag==DW_TAG_functype;
}

static b32 dwispointer(u32 tag)
{
    return tag==DW_TAG_pointer || tag==DW_TAG_reference || tag==DW_TAG_rvalue;
}

static DwObj dwvariable(DwView *v, Arena *a, DwDie e);
static u64   dwinteger(DwView *v, DwObj *o, Str *why);

// How many an array has in its dimension after dim others, -1 if it isn't
// known, and whether there is another after it.
struct DwDim {
    b32 ok;
    b32 more;
    i64 count;
};

static DwDim dwdim(DwView *v, DwDie t, i32 dim)
{
    static u64 const want[] = {DW_AT_count, DW_AT_upper, DW_AT_lower};
    DwDim  r = {};
    DwKids k = dwkids(v->d, &t);
    for (DwDie e; (e = dwkid(v->d, &k)).tag;) {
        if (e.tag != DW_TAG_subrange) {
            continue;
        } else if (dim--) {
            if (dim < 0) {
                r.more = 1;
                break;
            }
            continue;
        }
        DwVal n[3] = {};
        dwattrs(v->d, &e, want, n, 3);
        r.ok    = 1;
        r.count = n[0].form ? dwnum(n[0], -1) : n[1].form ? dwnum(n[1], -2) + 1 : -1;
        r.count = r.count>0 ? r.count - (n[0].form ? 0 : dwnum(n[2], 0)) : r.count;
        DwDie at = dwref(v->d, e.u, n[0]);
        if (at.tag==DW_TAG_variable && v->count) {
            r.count = -1;  // of the type of such a count: it may be its own
        } else if (at.tag == DW_TAG_variable) {  // a VLA's, in a variable
            Arena a   = v->tmp;
            Str   why = {};
            v->count = 1;
            DwObj o   = dwvariable(v, &a, at);
            u64   len = dwinteger(v, &o, &why);
            v->count = 0;
            r.count  = why.len || len>>40 ? -1 : (i64)len;
        }
    }
    return r;
}

// A type's size in bytes, past dim of its dimensions: -1 if it isn't
// known.
static i64 dwbytesof(DwView *v, DwDie type, i32 dim = 0, i32 deep = 0)
{
    enum : i64 { MOST = (i64)1 << 40 };
    DwDie t = dwbare(v->d, type);
    i64   n = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_size), -1) : -1;
    if (n>MOST || deep>8) {
        return -1;
    } else if (n>=0 && !dim) {
        return n;
    } else if (dwispointer(t.tag) || t.tag==DW_TAG_memberptr) {
        return t.u->asz * (dwismethod(v->d, &t) ? 2 : 1);
    } else if (t.tag == DW_TAG_enum) {
        return dwbytesof(v, dwfollow(v->d, &t, DW_AT_type), 0, deep+1);
    } else if (t.tag != DW_TAG_array) {
        return -1;
    }
    n = dwbytesof(v, dwfollow(v->d, &t, DW_AT_type), 0, deep+1);
    for (b32 more = 1; more && n>=0; dim++) {
        DwDim k = dwdim(v, t, dim);
        n    = !k.ok || k.count<0 || (n && k.count>MOST/n) ? -1 : n*k.count;
        more = k.more;
    }
    return n;
}

// A type as C writes it, or by the name it has: an array's past dim of
// its dimensions.
static void dwtypename(DwView *v, Buf *b, DwDie t, i32 dim = 0, i32 deep = 0)
{
    t = dim ? dwbare(v->d, t) : t;
    Str name = t.tag ? dwname(v->d, t) : Str("void");
    if (name.len) {
        print(b, utf8head(name, DW_VALUE));
        return;
    } else if (deep>8 || b->len>DW_VALUE) {
        print(b, "...");
        return;
    }
    DwDie of = dwfollow(v->d, &t, DW_AT_type);
    switch (t.tag) {
    case DW_TAG_const:
    case DW_TAG_volatile:
    case DW_TAG_restrict:
    case DW_TAG_atomic: {
        Str is = t.tag==DW_TAG_const    ? Str("const")    :
                 t.tag==DW_TAG_volatile ? Str("volatile") :
                 t.tag==DW_TAG_restrict ? Str("restrict") : Str("_Atomic");
        b32 last = dwispointer(of.tag);  // char *const
        print(b, last ? Str{} : is);
        print(b, last ? Str{} : Str(" "));
        dwtypename(v, b, of, 0, deep+1);
        print(b, last ? is : Str{});
    } break;
    case DW_TAG_typedef: dwtypename(v, b, of, 0, deep+1); break;
    case DW_TAG_pointer:
    case DW_TAG_reference:
    case DW_TAG_rvalue:
        if (dwbare(v->d, of).tag==DW_TAG_functype && !dwnamesonly(of.tag)) {
            dwtypename(v, b, dwfollow(v->d, &of, DW_AT_type), 0, deep+1);
            print(b, " (*)(");
            DwKids k   = dwkids(v->d, &of);
            Str    sep = {};
            for (DwDie e; b->len<=DW_VALUE && (e = dwkid(v->d, &k)).tag; sep = ", ") {
                print(b, sep);
                if (e.tag == DW_TAG_param) {
                    dwtypename(v, b, dwfollow(v->d, &e, DW_AT_type), 0, deep+1);
                } else {
                    print(b, "...");
                }
            }
            putbyte(b, ')');
            break;
        }
        dwtypename(v, b, of, 0, deep+1);
        if (b->len && b->data[b->len-1]!='*') {
            putbyte(b, ' ');
        }
        print(b, t.tag==DW_TAG_pointer ? Str("*") : t.tag==DW_TAG_reference ? Str("&")
                                                                            : Str("&&"));
        break;
    case DW_TAG_array:
        dwtypename(v, b, of, 0, deep+1);
        for (b32 more = 1; more && b->len<=DW_VALUE; dim++) {
            DwDim k = dwdim(v, t, dim);
            more = k.more;
            if (k.ok) {
                putbyte(b, '[');
                if (k.count >= 0) {
                    print(b, k.count);
                }
                putbyte(b, ']');
            }
        }
        break;
    case DW_TAG_functype: dwtypename(v, b, of, 0, deep+1); print(b, " ()"); break;
    case DW_TAG_struct:   print(b, "struct {...}"); break;
    case DW_TAG_class:    print(b, "class {...}");  break;
    case DW_TAG_union:    print(b, "union {...}");  break;
    case DW_TAG_enum:     print(b, "enum {...}");   break;
    default:              print(b, "?");
    }
}


// Where things are

// The bytes of memory at an address, null if they aren't all in it.
static Str dwmem(DwView *v, u64 at, i64 n)
{
    u64 most = (u64)v->mem.len;
    if (n<0 || at>most || (u64)n>most-at) {
        return {};
    }
    return {v->mem.data+(iz)at, (iz)n};
}

struct DwStack {   // an operand of an expression's
    u64 u;
    u64 hi;
    i32 size;
    b32 any;       // a constant, of any size: LLVM's may be of a 64-bit value
                   // for 32-bit addresses too, -1 as DW_OP_lit0, DW_OP_not
    b32 sign;      // as it was converted (DW_OP_convert)
    b32 word;      // one of Wasm's values, as it is
};

static u64 dwmask(u64 u, i32 size)
{
    return size>=8 ? u : u & (((u64)1 << 8*size) - 1);
}

static i64 dwsigned(u64 u, i32 size)
{
    if (size < 1) {
        return 0;
    }
    i32 s = size<8 ? 64 - 8*size : 0;
    return (i64)(u << s) >> s;
}

static b32 dwcompute(i32 op, DwStack *x, DwStack y)  // x op= y
{
    i32 size = x->any ? y.size : y.any || x->size>y.size ? x->size : y.size;
    x->size = x->any ? size : x->size;
    y.size  = y.any  ? size : y.size;
    x->u    = dwmask(x->u, x->size);
    y.u     = dwmask(y.u, y.size);
    x->any &= y.any;
    i64 a    = dwsigned(x->u, x->size);
    i64 b    = dwsigned(y.u, y.size);
    u64 u    = x->u;
    switch (op) {
    case 0x1a: u &= y.u; break;
    case 0x1b:
        if (!b || (b==-1 && a==I64MIN)) {
            return 0;
        }
        u = (u64)(a / b);
        break;
    case 0x1c: u -= y.u; break;
    case 0x1d:
        if (!y.u) {
            return 0;
        }
        u %= y.u;
        break;
    case 0x1e: u *= y.u; break;
    case 0x21: u |= y.u; break;
    case 0x22: u += y.u; break;
    case 0x24: u = y.u<64 ? u<<y.u : 0; break;
    case 0x25: u = y.u<64 ? u>>y.u : 0; break;
    case 0x26: u = (u64)(a >> (y.u<63 ? y.u : 63)); break;
    case 0x27: u ^= y.u; break;
    case 0x29: u = a == b; break;
    case 0x2a: u = a >= b; break;
    case 0x2b: u = a >  b; break;
    case 0x2c: u = a <= b; break;
    case 0x2d: u = a <  b; break;
    case 0x2e: u = a != b; break;
    default:   return 0;
    }
    x->size = size;
    x->u    = dwmask(u, size);
    x->hi   = 0;
    x->word = 0;
    return 1;
}

// What a location expression of a unit's comes to, for something of a
// type. Put together from pieces, its bytes are in the arena, with none
// where there isn't the room. A member's begins with the address of what
// has it (of).
static DwObj dwlocate(DwView *v, Arena *a, DwUnit *u, Str expr, DwDie type, i32 deep = 0,
                      DwObj *of = 0)
{
    DwObj   r     = {type};
    DwStack st[8] = {};
    i32     n     = of != 0;
    st[0].u    = of ? of->at : 0;
    st[0].size = u->asz;
    b32     value = 0;
    Str     here  = {};  // the value itself (DW_OP_implicit_value)
    iz      size  = 0;   // of the pieces so far
    b32     some  = 0;
    for (DwCur c = {expr}; c.at < expr.len;) {
        i32     op  = (i32)dwint(&c, 1);
        DwStack x   = {};
        b32     add = 1;     // x, to the operands
        x.size = u->asz;
        if (n==countof(st) || v->d->work-- < 0) {
            return dwnone(type, dwodd);
        }
        if (op>=0x30 && op<=0x4f) {
            x.u    = (u64)op - 0x30;  // lit
            x.size = 8;
            x.any  = 1;
        } else if (n>1 && op>=0x1a && op<=0x2e && op!=0x1f && op!=0x20 && op!=0x23) {
            n--;
            add = 0;
            if (!dwcompute(op, &st[n-1], st[n])) {
                return dwnone(type, dwodd);
            }
        } else switch (op) {
        case 0x03: x.u = dwint(&c, u->asz); break;                    // addr
        case 0xa1:
        case 0xa2: x.u = dwaddrx(v->d, u, dwuleb(&c)); break;         // addrx, constx
        case 0x08:                                                    // const1u,
        case 0x09:                                                    // const1s, 2, 4, 8
        case 0x0a:
        case 0x0b:
        case 0x0c:
        case 0x0d:
        case 0x0e:
        case 0x0f:
        case 0x10:                                                    // constu,
        case 0x11: {                                                  // consts
            i32 k = 1 << (op-0x08)/2;
            x.u    = op==0x10 ? dwuleb(&c) : op==0x11 ? (u64)dwsleb(&c) : dwint(&c, k);
            x.u    = op<0x10 && op&1 ? (u64)dwsigned(x.u, k) : x.u;
            x.size = 8;
            x.any  = 1;
        } break;
        case 0x12:                                                    // dup
        case 0x14: {                                                  // over
            i32 k = op==0x12 ? 1 : 2;
            c.bad |= n < k;
            x = c.bad ? x : st[n-k];
        } break;
        case 0x13:                                                    // drop
            add    = 0;
            c.bad |= !n;
            n     -= !!n;
            break;
        case 0x16:                                                    // swap
            add    = 0;
            c.bad |= n < 2;
            if (!c.bad) {
                x       = st[n-1];
                st[n-1] = st[n-2];
                st[n-2] = x;
            }
            break;
        case 0x1f:                                                    // neg
        case 0x20:                                                    // not
        case 0x23: {                                                  // plus_uconst
            u64 k = op==0x23 ? dwuleb(&c) : 0;
            add    = 0;
            c.bad |= !n;
            if (!c.bad) {
                DwStack *t = &st[n-1];
                t->word = 0;
                t->u = dwmask(op==0x1f ? 0-t->u : op==0x20 ? ~t->u : t->u+k, t->size);
            }
        } break;
        case 0x06:                                                    // deref
        case 0x94: {                                                  // deref_size
            i32 k = op==0x06 ? u->asz : (i32)dwint(&c, 1);
            Str s = n && k>0 && k<=8 ? dwmem(v, st[n-1].u, k) : Str{};
            DwCur m = {s};
            add = 0;
            if (!s.len) {
                return dwnone(type, n ? dwlost : dwodd);
            }
            st[n-1] = {};
            st[n-1].u    = dwint(&m, k);
            st[n-1].size = k<u->asz ? u->asz : k;
        } break;
        case 0x91: {                                                  // fbreg
            i64 off = dwsleb(&c);
            if (v->early) {
                return dwnone(type, "its function has yet to set up its frame");
            }
            DwObj f = deep ? dwnone(type, dwodd) :
                      dwlocate(v, a, v->unit ? v->unit : u, v->frame, {}, 1);
            if (f.why.len || f.mem || f.bytes.len<u->asz) {
                return dwnone(type, f.why.len && f.why==v->unfit ? f.why : dwodd);
            }
            DwCur m = {f.bytes};
            x.u = dwint(&m, u->asz) + (u64)off;
        } break;
        case 0xed: {                                                  // WASM_location
            u64    kind = dwuleb(&c);
            u64    i    = kind==3 ? dwint(&c, 4) : dwuleb(&c);
            i32    of   = kind==1 || kind==3 ? DW_GLOBAL : kind==2 ? DW_OPERAND : DW_LOCAL;
            DwWord w    = kind>3 || c.bad ? DwWord{} : v->read(v->ctx, of, i);
            if (of==DW_LOCAL && v->unfit.len) {
                return dwnone(type, v->unfit);
            } else if (!w.ok || (deep && w.size!=u->asz)) {
                return dwnone(type, dwodd);
            }
            x.u    = w.u;
            x.hi   = w.hi;
            x.size = w.size;
            x.word = 1;
        } break;
        case 0xa8: {                                                  // convert
            u64 to = dwuleb(&c);
            add    = 0;
            c.bad |= !n;
            if (!c.bad) {
                DwVal    at = {DW_FORM_refudata, to};
                DwDie    t  = to ? dwref(v->d, u, at) : DwDie{};
                i64      k  = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_size), 0) : u->asz;
                i64      as = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
                DwStack *s  = &st[n-1];
                if (k<1 || k>8 || as==DW_ATE_float) {
                    return dwnone(type, dwodd);
                }
                s->u    = dwmask(s->sign ? (u64)dwsigned(s->u, s->size) : s->u, (i32)k);
                s->size = (i32)k;
                s->any  = 0;
                s->word = 0;
                s->sign = as==DW_ATE_signed || as==DW_ATE_char;
            }
        } break;
        case 0x96: add = 0; break;                                    // nop
        case 0x9f: add = 0; value = 1; break;                         // stack_value
        case 0x9e:                                                    // implicit_value
            add   = 0;
            value = 1;
            here  = dwbytes(&c, dwuleb(&c));
            break;
        case 0x93: {                                                  // piece
            u64 k = dwuleb(&c);
            add = 0;
            if (k > (u64)(DW_PIECES-size) || c.bad) {
                return dwnone(type, dwodd);
            } else if (!r.bytes.data) {
                if (!fits(a, 2*DW_PIECES)) {
                    return dwnone(type, dwodd);
                }
                r.bytes = {alloc<u8>(a, DW_PIECES), DW_PIECES};
                r.known = {alloc<u8>(a, DW_PIECES), DW_PIECES};
            }
            u8  raw[16];
            Str s = here;
            if (!here.data && n && value) {
                for (i32 i = 0; i < 16; i++) {
                    raw[i] = (u8)((i<8 ? st[n-1].u : st[n-1].hi) >> (i%8 * 8));
                }
                s = {raw, k<16 ? (iz)k : 16};
                s = st[n-1].word && (u64)st[n-1].size<k ? Str{} : s;  // it can't be all there
            } else if (!here.data && n) {
                s = dwmem(v, st[n-1].u, (i64)k);
            }
            for (iz i = 0; i<s.len && i<(iz)k; i++) {
                r.bytes[size+i] = s[i];
                r.known[size+i] = 1;
                some = 1;
            }
            size += (iz)k;
            n     = 0;
            value = 0;
            here  = {};
        } break;
        default: return dwnone(type, dwodd);
        }
        if (c.bad) {
            return dwnone(type, dwodd);
        } else if (add) {
            x.u = x.size==16 ? x.u : dwmask(x.u, x.size);
            st[n++] = x;
        }
    }
    if (r.bytes.data) {
        r.bytes.len = r.known.len = size;
        r.why = some ? Str{} : dwgone;
    } else if (here.data) {
        r.bytes = here;
    } else if (!n) {
        r.why = dwgone;
    } else if (value) {
        b32 cut = st[n-1].word && dwbytesof(v, type)>st[n-1].size;
        if (cut || !fits(a, 32)) {
            return dwnone(type, dwodd);
        }
        r.bytes = {alloc<u8>(a, 16), 16};
        for (i32 i = 0; i < 16; i++) {
            r.bytes[i] = (u8)((i<8 ? st[n-1].u : st[n-1].hi) >> (i%8 * 8));
        }
    } else {
        r.mem = 1;
        r.at  = dwmask(st[n-1].u, u->asz);
    }
    return r;
}

// Whether a type is an array or has one in it.
static b32 dwhasarray(DwInfo *d, DwDie type, i32 deep = 0)
{
    DwDie  t = dwbare(d, type);
    b32    r = t.tag == DW_TAG_array;
    DwKids k = dwkids(d, &t);
    for (DwDie e; !r && deep<8 && dwisstruct(t.tag) && d->work-->0 && (e = dwkid(d, &k)).tag;) {
        r = (e.tag==DW_TAG_member || e.tag==DW_TAG_inherit) &&
            dwhasarray(d, dwfollow(d, &e, DW_AT_type), deep+1);
    }
    return r;
}

// Whether a variable's constant, given as a number, can't be its value: it
// has no more than 8 bytes of one. And clang gives an array that begins as
// zeros, then is written to by index but never kept in memory, a 0 for all
// of its life. A struct's or a union's 0 is true if no array is in it.
static b32 dwfalse(DwView *v, DwDie type, DwVal val)
{
    return !val.s.data && (dwbytesof(v, type)>8 || (!val.u && dwhasarray(v->d, type)));
}

// A variable or a parameter, by its entry.
static DwObj dwvariable(DwView *v, Arena *a, DwDie e)
{
    static u64 const want[] = {
        DW_AT_type, DW_AT_location, DW_AT_value, DW_AT_origin, DW_AT_spec,
    };
    DwInfo *d    = v->d;
    DwDie   type = {};
    DwVal   loc  = {};
    DwVal   val  = {};
    DwUnit *u    = e.u;
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal t[5] = {};
        dwattrs(d, &e, want, t, 5);
        type = type.tag ? type : dwref(d, e.u, t[0]);
        if (!loc.form && !val.form) {
            loc = t[1];
            val = t[2];
            u   = e.u;
        }
        e = dwref(d, e.u, t[3].form ? t[3] : t[4]);
    }
    if (val.form && dwfalse(v, type, val)) {
        return dwnone(type, dwgone);
    } else if (val.form) {
        DwObj r = {type};
        r.bytes = val.s;
        if (!r.bytes.data && fits(a, 16)) {
            r.bytes = {alloc<u8>(a, 8), 8};
            for (i32 i = 0; i < 8; i++) {
                r.bytes[i] = (u8)(val.u >> 8*i);
            }
        }
        return r;
    } else if (!loc.form) {
        return dwnone(type, dwgone);
    } else if (loc.s.data) {
        return dwlocate(v, a, u, loc.s, type);
    }
    DwList l = dwlist(d, u, loc, 1);
    DwObj  r = dwnone(type, "optimized away here");
    b32    any = 0;
    for (DwRange k; !any && (k = dwrange(d, &l)).ok;) {
        if (k.lo<=v->pc && v->pc<k.hi && k.expr.len) {
            r   = dwlocate(v, a, u, k.expr, type);
            any = 1;
        }
    }
    return r;
}

// What is at an offset of another.
static DwObj dwwithin(DwObj *o, i64 off, DwDie type)
{
    DwObj r = *o;
    r.type = type;
    r.dim  = 0;
    r.bit  = r.bits = 0;
    if (o->why.len) {
        // as it is
    } else if (o->mem) {
        r.at += (u64)off;
    } else if (off<0 || off>o->bytes.len) {
        r.why = off<0 ? dwodd : dwgone;
    } else {
        r.bytes = cuthead(o->bytes, (iz)off);
        r.known = o->known.data ? cuthead(o->known, (iz)off) : Str{};
    }
    return r;
}

// An object's first bytes, or why they can't be had. A place that is but
// the beginning's (dwlocate) says nothing of the rest.
static Str dwload(DwView *v, DwObj *o, i64 n, Str *why)
{
    Str r = {};
    *why = o->why;
    if (o->why.len) {
        return r;
    } else if (o->mem) {
        r    = dwmem(v, o->at, n);
        *why = r.data ? Str{} : n<0 ? Str("its size isn't known") : dwlost;
        return r;
    } else if (n < 0) {
        *why = "its size isn't known";
        return r;
    }
    iz here = n<o->bytes.len ? (iz)n : o->bytes.len;
    iz some = o->known.data ? 0 : here;
    for (iz i = 0; i<here && o->known.data; i++) {
        some += o->known[i];
    }
    if (some == n) {
        return takehead(o->bytes, here);
    }
    *why = some ? dwsome : dwgone;
    return r;
}

// Why nothing of something can be read, null if there is no such reason.
static Str dwunread(DwView *v, DwObj *o)
{
    Str   why = o->why;
    i64   n   = o->bits ? (o->bit + o->bits + 7)/8 : dwbytesof(v, o->type, o->dim);
    DwDie t   = dwbare(v->d, o->type);
    if (!why.len && n>0) {
        dwload(v, o, n, &why);
        why = why==dwsome && (t.tag==DW_TAG_array || dwisstruct(t.tag)) ? Str{} : why;
    } else if (!why.len && dwdeclared(v->d, &t)) {
        why = dwforeign;
    }
    return why;
}

// A number's bits, or a pointer's, an enumerator's: at most 8 bytes,
// zero-extended. A bit field's are its own alone.
static u64 dwbits(DwView *v, DwObj *o, Str *why)
{
    i64 n = o->bits ? (o->bit + o->bits + 7)/8 : dwbytesof(v, o->type, o->dim);
    if (n > (o->bits ? 9 : 8)) {
        *why = "it isn't a number";
        return 0;
    }
    Str   s = dwload(v, o, n, why);
    DwCur c = {s};
    if (!o->bits) {
        return dwint(&c, (i32)s.len);
    }
    u64 r = 0;
    for (i32 i = 0; i<o->bits && s.len; i++) {
        i32 k = o->bit + i;
        r |= (u64)(s[k/8]>>(k%8) & 1) << i;
    }
    return r;
}

static b32 dwissigned(DwView *v, DwDie type)
{
    DwDie t = dwbare(v->d, type);
    for (i32 i = 0; i<4 && t.tag==DW_TAG_enum; i++) {
        t = dwbare(v->d, dwfollow(v->d, &t, DW_AT_type));
    }
    i64 as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    return as==DW_ATE_signed || as==DW_ATE_char;
}

// An integer's value, sign-extended if its type has a sign.
static u64 dwinteger(DwView *v, DwObj *o, Str *why)
{
    DwDie t  = dwbare(v->d, o->type);
    i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    if ((t.tag!=DW_TAG_base && t.tag!=DW_TAG_enum) || as==DW_ATE_float || as==DW_ATE_complex ||
            as==DW_ATE_csigned || as==DW_ATE_cunsigned) {
        *why = o->why.len ? o->why : Str("it isn't an integer");
        return 0;
    }
    u64 r = dwbits(v, o, why);
    if (!why->len && dwissigned(v, o->type)) {
        i32 bits = o->bits ? o->bits : 8*(i32)dwbytesof(v, o->type);
        r = bits>0 && bits<64 ? (u64)((i64)(r<<(64-bits)) >> (64-bits)) : r;
    }
    return r;
}

// What a pointer, or a reference, is to.
static DwObj dwderef(DwView *v, DwObj *o)
{
    DwDie t = dwbare(v->d, o->type);
    if (o->why.len) {
        return *o;
    } else if (!dwispointer(t.tag)) {
        return dwnone({}, "it isn't a pointer");
    }
    DwObj r  = {dwfollow(v->d, &t, DW_AT_type)};
    r.mem = 1;
    r.at  = dwbits(v, o, &r.why);
    r.why = r.why.len ? r.why : !r.at ? Str("it is a null pointer") : Str{};
    return r;
}

// What a reference is to, and anything else as it is.
static DwObj dwreferred(DwView *v, DwObj o)
{
    for (i32 i = 0; i<4 && !o.why.len; i++) {
        u32 tag = dwbare(v->d, o.type).tag;
        if (tag!=DW_TAG_reference && tag!=DW_TAG_rvalue) {
            break;
        }
        o = dwderef(v, &o);
    }
    return o;
}

// An array's element, past those of its dimensions that it went by, or
// what is there past a pointer.
static DwObj dwelement(DwView *v, DwObj *o, i64 i)
{
    DwDie t = dwbare(v->d, o->type);
    if (dwispointer(t.tag)) {
        DwObj at = dwderef(v, o);
        i64   n  = dwbytesof(v, at.type);
        if (n<=0 && !at.why.len) {
            return dwnone(at.type, "the size of what it points to isn't known");
        }
        u64 off = (u64)i * (u64)(n>0 ? n : 0);
        return dwwithin(&at, (i64)off, at.type);
    } else if (t.tag != DW_TAG_array) {
        return dwnone({}, "it has no elements");
    }
    DwDim dim = dwdim(v, t, o->dim);
    i64   n   = dim.more ? dwbytesof(v, o->type, o->dim+1)
                         : dwbytesof(v, dwfollow(v->d, &t, DW_AT_type));
    if (n < 0) {
        return dwnone({}, "the size of its elements isn't known");
    }
    u64   off = (u64)i * (u64)n;
    DwObj r   = dwwithin(o, (i64)off, dim.more ? o->type : dwfollow(v->d, &t, DW_AT_type));
    r.dim = dim.more ? o->dim + 1 : 0;
    if (i<0 || (dim.count>=0 && i>=dim.count)) {
        r.why = "it is past the array's end";
    }
    return r;
}


// What is in a struct

struct DwPart {
    Str   name;
    DwObj o;
    i32   base;     // how many bases away it is, 0 for the class's own
    b32   variant;  // the one that an enum of Rust's is
};

// A member, at its place in what has it.
static DwObj dwmember(DwView *v, DwObj *o, DwDie *e)
{
    static u64 const want[] = {
        DW_AT_type, DW_AT_member, DW_AT_bitsize, DW_AT_databit, DW_AT_bitoffset, DW_AT_size,
    };
    DwVal at[6] = {};
    dwattrs(v->d, e, want, at, 6);
    DwDie type = dwref(v->d, e->u, at[0]);
    i64   off  = dwnum(at[1], 0);
    if (at[1].s.len) {  // an expression, as for all in version 2
        DwCur c = {at[1].s};
        off = dwint(&c, 1)==0x23 ? (i64)dwuleb(&c) : 0;
        if (at[1].s[0]!=0x23 || c.bad || c.at<c.b.len) {  // a virtual base
            Arena t = v->tmp;
            DwObj r = o->why.len ? dwnone(type, o->why) :
                      !o->mem    ? dwnone(type, dwodd)  :
                                   dwlocate(v, &t, e->u, at[1].s, type, 1, o);
            return r.why.len || r.mem ? r : dwnone(type, dwodd);
        }
    }
    i64 bits = dwnum(at[2], 0);
    if (bits <= 0) {
        return dwwithin(o, off, type);
    } else if (bits > 64) {
        return dwnone(type, o->why.len ? o->why : dwwide);
    }
    i64 bit = dwnum(at[3], 0);
    if (!at[3].form) {  // from the top of what it is stored in
        i64 size = at[5].form ? dwnum(at[5], 0) : dwbytesof(v, type);
        bit = 8*(size>0 && size<=16 ? size : 0) - dwnum(at[4], 0) - bits;
    }
    bit = bit>=0 && bit<(i64)1<<40 ? bit : 0;
    DwObj r = dwwithin(o, off + bit/8, type);
    r.bit  = (i32)(bit % 8);
    r.bits = (i32)bits;
    return r;
}

// Add what is in a struct, a class or a union, up to most in all: what is
// in a member without a name, or in a base, as if it were its own, and of
// Rust's enums the variant that it is.
static Slice<DwPart> dwparts(DwView *v, Arena *a, DwObj *o, Slice<DwPart> r, iz most,
                             i32 deep = 0, i32 base = 0);

static b32 dwroom(Arena *a, Slice<DwPart> r, iz most)  // for another
{
    return r.len<most && fits(a, (2*r.len+8)*(iz)sizeof(DwPart));
}

static Slice<DwPart> dwparts(DwView *v, Arena *a, DwObj *o, Slice<DwPart> r, iz most, i32 deep,
                             i32 base)
{
    DwInfo *d = v->d;
    DwDie   t = dwbare(d, o->type);
    DwKids  k = dwkids(d, &t);
    for (DwDie e; deep<16 && dwroom(a, r, most) && (e = dwkid(d, &k)).tag;) {
        if (e.tag==DW_TAG_member || e.tag==DW_TAG_inherit) {
            static u64 const want[] = {DW_AT_external, DW_AT_declared};
            DwVal is[2] = {};
            dwattrs(d, &e, want, is, 2);
            if (is[0].u || is[1].u) {
                continue;  // a class's own, and no object's
            }
            DwPart p = {};
            p.name = e.tag==DW_TAG_member ? dwname(d, e) : Str{};
            p.o    = dwmember(v, o, &e);
            p.base = base;
            if (p.name.len) {
                r = push(a, r, p);
            } else if (dwisstruct(dwbare(d, p.o.type).tag)) {
                r = dwparts(v, a, &p.o, r, most, deep+1, base+(e.tag==DW_TAG_inherit));
            }
        } else if (e.tag == DW_TAG_variants) {
            DwDie by   = dwfollow(d, &e, DW_AT_discr);
            Str   why  = {};
            DwObj what = by.tag ? dwmember(v, o, &by) : dwnone({}, dwodd);
            u64   is   = dwbits(v, &what, &why);
            DwDie best = {};
            DwKids ks  = dwkids(d, &e);
            for (DwDie w; (w = dwkid(d, &ks)).tag;) {
                if (w.tag == DW_TAG_variant) {
                    DwVal n    = dwattr(d, &w, DW_AT_discrvalue);
                    i64   size = by.tag ? dwbytesof(v, what.type) : -1;
                    b32   it   = n.form && !why.len && size>0 && size<=8 &&
                                 dwmask(n.u, (i32)size)==is;
                    best = it || (!n.form && !best.tag) ? w : best;
                    if (it) {
                        break;
                    }
                }
            }
            ks = dwkids(d, &best);
            for (DwDie w; dwroom(a, r, most) && (w = dwkid(d, &ks)).tag;) {
                if (w.tag == DW_TAG_member) {
                    DwPart p = {};
                    p.name    = dwname(d, w);
                    p.o       = dwmember(v, o, &w);
                    p.variant = 1;
                    r = p.name.len ? push(a, r, p) : r;
                }
            }
        }
    }
    return r;
}

// The member that a name is of, or -1: a class's own hides its bases'.
static iz dwpart(DwView *v, Slice<DwPart> p, Str name)
{
    iz r = -1;
    for (iz i = 0; i<p.len && (r<0 || p[r].base); i++) {
        r = p[i].name==name && (r<0 || p[i].base<p[r].base) ? i : r;
    }
    v->d->work -= p.len/4;
    return r;
}

// Whether a member's name says that it is how many there are, or for how
// many there is room.
static b32 dwcounts(Str name, b32 room)
{
    static Str const names[] = {"len", "length", "size", "count", "num", "n"};
    for (; startswith(name, "_"); name = cuthead(name, 1)) {}
    for (; endswith(name, "_"); name = cuttail(name, 1)) {}
    b32 r = room ? equalfold(takehead(name, name.len<3 ? name.len : 3), "cap")
                 : name.len>3 && equalfold(taketail(name, 3), "len");
    for (i32 i = 0; i<countof(names) && !room; i++) {
        r |= equalfold(name, names[i]);
    }
    return r;
}

// Something that is no more than a pointer and how many it points to, and
// for how many there is room: C's strings that have their length, Rust's
// and Zig's slices, Go's. All of them have to be in memory.
struct DwSlice {
    b32   ok;
    DwObj data;  // the pointer
    DwDie type;  // of what it is to
    i64   len;
    Str   all;   // the bytes of all
};

static DwSlice dwslice(DwView *v, Arena scratch, DwObj *o)
{
    DwSlice r = {};
    DwDie   t = dwbare(v->d, o->type);
    if ((t.tag!=DW_TAG_struct && t.tag!=DW_TAG_class) || o->why.len || !fits(&scratch, 4096)) {
        return r;
    }
    Slice<DwPart> p    = dwparts(v, &scratch, o, {}, 4);
    b32           ptr  = 0;
    b32           len  = 0;
    b32           room = 0;
    for (iz i = 0; i<p.len && p.len<4; i++) {
        DwDie of  = dwbare(v->d, p[i].o.type);
        Str   why = {};
        if (of.tag==DW_TAG_pointer && !ptr) {
            ptr    = 1;
            r.data = p[i].o;
            r.type = dwfollow(v->d, &of, DW_AT_type);
        } else if (dwcounts(p[i].name, 0) && !len) {
            r.len = (i64)dwinteger(v, &p[i].o, &why);
            len   = !why.len && r.len>=0;
        } else {
            room = dwcounts(p[i].name, 1);
        }
    }
    i64 each = dwbytesof(v, r.type);
    if (ptr && len && p.len<4 && 2+room==p.len && each>0 && r.len<=v->mem.len/each) {
        Str why = {};
        u64 at  = dwbits(v, &r.data, &why);
        r.all = why.len ? Str{} : dwmem(v, at, r.len*each);
        r.ok  = r.all.data && (at || !r.len) && dwbare(v->d, r.type).off!=t.off;
    }
    return r;
}


// Values as text

// A string's, as C writes one, the rest left out past most bytes.
static void dwquote(Buf *b, Str s, iz most, b32 whole)
{
    putbyte(b, '"');
    iz beg = b->len;
    iz i   = 0;
    while (i<s.len && b->len-beg<most) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        u8  k  = s[at];
        if (c<0 || (c>=0xd800 && c<=0xdfff) || c==0x7f || (c<0x20 && c!='\n' && c!='\r' &&
                c!='\t' && c)) {
            print(b, "\\x");
            printhex(b, k, 2);
            i = at + 1;
        } else if (c=='"' || c=='\\') {
            putbyte(b, '\\');
            putbyte(b, k);
        } else if (c < 0x20) {
            print(b, c=='\n' ? Str("\\n") : c=='\r' ? Str("\\r") : c=='\t' ? Str("\\t")
                                                                           : Str("\\0"));
        } else {
            print(b, takehead(cuthead(s, at), i-at));
        }
    }
    putbyte(b, '"');
    if (i<s.len || !whole) {
        print(b, "...");
    }
}

static void dwunsigned(Buf *b, u64 v)
{
    if (v > (u64)I64MAX) {
        print(b, (i64)(v/10));
        v %= 10;
    }
    print(b, (i64)v);
}

static void dwhex(Buf *b, u64 v)
{
    print(b, "0x");
    printhex(b, v, hexdigits(v));
}

// A whole number, its lowest bits first: a float's take 1,082 at most.
struct DwBig {
    u32 w[36];
};

static void bigscale(DwBig *x, u32 base, i32 n)  // by base^n, of 2 or 10
{
    i32 step = base==2 ? 30 : 9;
    u32 most = base==2 ? 1u<<30 : 1000000000;
    while (n > 0) {
        u32 k = most;
        if (n < step) {
            for (k = 1; n > 0; n--) k *= base;
        }
        n -= step;
        u64 carry = 0;
        for (i32 i = 0; i < countof(x->w); i++) {
            carry  += (u64)x->w[i] * k;
            x->w[i] = (u32)carry;
            carry >>= 32;
        }
    }
}

static void bigadd(DwBig *x, DwBig *y, i32 sign)  // x += y, or less it
{
    i64 carry = 0;
    for (i32 i = 0; i < countof(x->w); i++) {
        carry  += (i64)x->w[i] + sign*(i64)y->w[i];
        x->w[i] = (u32)carry;
        carry >>= 32;
    }
}

static i32 bigcompare(DwBig *x, DwBig *y)
{
    i32 i = countof(x->w) - 1;
    for (; i && x->w[i]==y->w[i]; i--) {}
    return x->w[i]<y->w[i] ? -1 : x->w[i]>y->w[i];
}

// A float of 2, 4 or 8 bytes, by the fewest digits that no other of its
// kind is nearer to (Steele and White's way, with whole numbers).
static void dwfloat(Buf *b, f64 v, i32 size)
{
    i32 less = size==8 ? 0 : size==4 ? 29 : 42;           // bits that it has not
    i32 low  = size==8 ? -1074 : size==4 ? -149 : -24;    // its last bit's, at least
    if (v!=v || v-v!=0) {
        print(b, v!=v ? Str("nan") : v<0 ? Str("-inf") : Str("inf"));
        return;
    }
    // m * 2^e, in as many bits as its kind has
    u64 bits;
    copybytes(&bits, &v, 8);
    print(b, bits>>63 ? Str("-") : Str{});
    i32 e = (i32)(bits>>52 & 0x7ff);
    u64 m = bits & (((u64)1<<52) - 1);
    m |= e ? (u64)1<<52 : 0;
    e  = (e ? e : 1) - 1075 + less;
    m >>= less;
    for (; e < low; e++) m >>= 1;
    if (!m) {
        putbyte(b, '0');
        return;
    }

    // It is r/s, and up/s and down/s are half the way to those next to it
    b32   edge = !(m & (m-1)) && e>low;
    DwBig r = {}, s = {}, up = {}, down = {};
    r.w[0]  = (u32)m;
    r.w[1]  = (u32)(m >> 32);
    s.w[0]  = up.w[0] = down.w[0] = 1;
    bigscale(&r,    2, 1 + edge + (e>0 ? e : 0));
    bigscale(&s,    2, 1 + edge + (e<0 ? -e : 0));
    bigscale(&up,   2, edge + (e>0 ? e : 0));
    bigscale(&down, 2, e>0 ? e : 0);
    i32 top = e + 63 - __builtin_clzll(m);  // floor(log2)
    i32 e10 = (top*78913) >> 18;            // floor(log10), or one less
    bigscale(&s,    10,  e10);
    bigscale(&r,    10, -e10);
    bigscale(&up,   10, -e10);
    bigscale(&down, 10, -e10);
    b32   even = !(m & 1);
    DwBig t    = s;
    bigscale(&t, 10, 1);
    DwBig sum = r;
    bigadd(&sum, &up, 1);
    if (bigcompare(&sum, &t)+even > 0) {
        s = t;
        e10++;
    }
    u8  digits[20];
    i32 n = 0;
    for (b32 more = 1; more && n<countof(digits);) {
        u8 d = '0';
        for (; bigcompare(&r, &s) >= 0; d++) {
            bigadd(&r, &s, -1);
        }
        sum = r;
        bigadd(&sum, &up, 1);
        b32 low  = bigcompare(&r, &down) < even;
        b32 high = bigcompare(&sum, &s)+even > 0;
        if (low && high) {  // to the nearer, or the even one
            sum = r;
            bigadd(&sum, &r, 1);
            high = bigcompare(&sum, &s)+(d & 1) > 0;
        }
        digits[n++] = (u8)(d + (high ? 1 : 0));
        more = !low && !high;
        bigscale(&r,    10, 1);
        bigscale(&up,   10, 1);
        bigscale(&down, 10, 1);
    }
    printdigits(b, digits, n, e10);
}

// A half's, exactly.
static f64 dwhalf(u64 u)
{
    i32 e = (i32)(u>>10 & 31);
    f64 r = (f64)(i64)(e ? (u&1023) | 1024 : u&1023);
    if (e == 31) {
        r = 1e308 * 10;
        r = u&1023 ? r-r : r;
    }
    for (i32 i = e ? e : 1; e<31 && i<25; i++) r /= 2;
    for (i32 i = e; e<31 && i>25; i--) r *= 2;
    return u>>15 & 1 ? -r : r;
}

// A quadruple: as the double nearest to it, or as C's %La has it where it
// is out of a double's range.
static void dwquad(Buf *b, u64 lo, u64 hi)
{
    i32 e    = (i32)(hi>>48 & 0x7fff);
    u64 m    = (hi & (((u64)1 << 48) - 1))<<4 | lo>>60;  // of a double's size,
    u64 rest = lo << 4;                                  // and what is past it
    if (e!=0x7fff && (e>=16383+1024 || (e<16383-1022 && (e || m || rest)))) {
        print(b, hi>>63 ? Str("-0x") : Str("0x"));
        putbyte(b, e ? '1' : '0');
        putbyte(b, '.');
        printhex(b, m, 13);
        printhex(b, rest>>4, 15);
        for (; b->data[b->len-1] == '0'; b->len--) {}
        b->len -= b->data[b->len-1] == '.';
        putbyte(b, 'p');
        print(b, (i64)(e ? e : 1) - 16383);
        return;
    }
    e = e==0x7fff ? 2047 : e ? e-16383+1023 : 0;
    u64 r = (u64)e<<52 | m;
    r += e<2047 && rest>>63 && (rest<<1 || r&1);
    r  = e==2047 ? r | (rest!=0) : r;
    r |= hi>>63 << 63;
    f64 f;
    copybytes(&f, &r, 8);
    dwfloat(b, f, 8);
}

// An integer of more than 8 bytes, or a part of a complex one: in decimal
// if it would fit in 8, else all of it.
static void dwwhole(Buf *b, Str s, b32 sign)
{
    iz    n   = s.len;
    DwCur c   = {s};
    u64   u   = dwint(&c, n<8 ? (i32)n : 8);
    b32   neg = sign && n && s[n-1]>>7;
    b32   all = 1;  // what is past the 8 says no more
    for (iz i = 8; i < n; i++) {
        all &= s[i] == (neg ? 0xff : 0);
    }
    all &= n<=8 || !sign || (u>>63 != 0)==neg;
    if (all && sign) {
        print(b, dwsigned(u, n<8 ? (i32)n : 8));
    } else if (all) {
        dwunsigned(b, u);
    } else {
        for (; n>1 && !s[n-1]; n--) {}
        print(b, "0x");
        printhex(b, s[n-1], s[n-1]<16 ? 1 : 2);
        for (n--; n; n--) {
            printhex(b, s[n-1], 2);
        }
    }
}

static void dwbasevalue(DwView *v, Buf *b, DwObj *o, DwDie t)
{
    u64 as   = (u64)dwnum(dwattr(v->d, &t, DW_AT_encoding), 0);
    i64 size = o->bits ? 8 : dwbytesof(v, o->type);
    Str why  = {};
    b32 pair = as==DW_ATE_csigned || as==DW_ATE_cunsigned;
    if (pair || (size>8 && as!=DW_ATE_float && as!=DW_ATE_complex)) {
        Str s    = dwload(v, o, size, &why);
        iz  each = pair ? s.len/2 : s.len;
        b32 sign = as==DW_ATE_signed || as==DW_ATE_csigned;
        if (why.len || each>DW_STRING/2) {
            print(b, why.len ? why : dwwide);
            return;
        }
        dwwhole(b, takehead(s, each), sign);
        if (pair) {
            print(b, " + ");
            dwwhole(b, cuthead(s, each), sign);
            putbyte(b, 'i');
        }
        return;
    } else if (as==DW_ATE_float || as==DW_ATE_complex) {
        i32 parts = as==DW_ATE_complex ? 2 : 1;
        i64 each  = size/parts;
        i32 bits  = each>0 && each<8 ? 8*(i32)each : 64;  // of lo, with the sign
        Str s     = dwload(v, o, size, &why);
        if (why.len) {
            print(b, why);
            return;
        }
        for (i32 i = 0; i < parts; i++) {
            DwCur c  = {cuthead(s, (iz)(i*each))};
            u64   lo = dwint(&c, each<8 ? (i32)each : 8);
            u64   hi = each==16 ? dwint(&c, 8) : 0;
            f64   f  = 0;
            f32   g  = 0;
            u32   lo32 = (u32)lo;
            b32   neg  = (each==16 ? hi>>63 : lo>>(bits-1) & 1) != 0;
            if (i) {
                print(b, neg ? Str(" - ") : Str(" + "));
                hi &= ~((u64)neg << 63);
                lo &= ~(each<16 ? (u64)neg << (bits-1) : 0);
                lo32 = (u32)lo;
            }
            if (each == 16) {
                dwquad(b, lo, hi);
            } else if (each==8 || each==4 || each==2) {
                if (each == 8) {
                    copybytes(&f, &lo, 8);
                } else if (each == 4) {
                    copybytes(&g, &lo32, 4);
                    f = g;
                } else {
                    f = dwhalf(lo);
                }
                dwfloat(b, f, (i32)each);
            } else {
                dwhex(b, lo);
            }
            print(b, i ? Str("i") : Str{});
        }
        return;
    }
    u64 u = as==DW_ATE_address || as==DW_ATE_boolean ? dwbits(v, o, &why) : dwinteger(v, o, &why);
    if (why.len) {
        print(b, why);
    } else if (as==DW_ATE_boolean && u<=1) {
        print(b, u ? Str("true") : Str("false"));
    } else if (as == DW_ATE_address) {
        dwhex(b, u);
    } else if (as==DW_ATE_signed || as==DW_ATE_char) {
        print(b, (i64)u);
    } else {
        dwunsigned(b, u);
    }
    b32 ch = as==DW_ATE_char || as==DW_ATE_uchar || as==DW_ATE_utf;
    if (ch && !why.len && u>=0x20 && u!=0x7f && u<=(as==DW_ATE_utf && size>1 ? 0x10ffff : 0x7e)) {
        u8 raw[4];
        print(b, " '");
        print(b, Str{raw, utf8encode(raw, (i32)u)});
        putbyte(b, '\'');
    }
}

// An enumerator's name, or those of the flags that it has together.
static void dwenumvalue(DwView *v, Buf *b, DwObj *o, DwDie t)
{
    Str    why  = {};
    u64    u    = dwinteger(v, o, &why);
    if (why.len) {
        print(b, why);
        return;
    }
    i64    size = dwbytesof(v, o->type);
    i32    n    = size>0 && size<8 ? (i32)size : 8;
    u64    left = dwmask(u, n);
    iz     beg  = b->len;
    DwEnum *hit = v->enums ? &v->enums[((u64)t.off ^ left) & (DW_ENUMS-1)] : 0;
    if (hit && hit->type==(i32)t.off && hit->value==left) {
        print(b, utf8head(dwname(v->d, dwdie(v->d, t.u, hit->off)), DW_VALUE));
        return;
    }
    DwKids k    = dwkids(v->d, &t);
    for (DwDie e; (e = dwkid(v->d, &k)).tag;) {
        DwVal at = e.tag==DW_TAG_enumerator ? dwattr(v->d, &e, DW_AT_value) : DwVal{};
        u64   is = dwmask(at.u, n);
        if (at.form && is==dwmask(u, n)) {
            b->len = beg;
            print(b, utf8head(dwname(v->d, e), DW_VALUE));
            if (hit) {
                *hit = {(i32)t.off, (i32)e.off, is};
            }
            return;
        } else if (at.form && is && !(is & (is-1)) && left&is) {
            left &= ~is;
            print(b, b->len>beg ? Str("|") : Str{});
            print(b, utf8head(dwname(v->d, e), DW_VALUE));
        }
    }
    if (left || b->len==beg) {
        b->len = beg;
        if (dwissigned(v, o->type)) {
            print(b, (i64)u);
        } else {
            dwunsigned(b, u);
        }
    }
}

static b32 dwreads(Str s)  // most of it looks like text
{
    iz odd = 0;
    s = takehead(s, s.len<DW_STRING ? s.len : (iz)DW_STRING);
    for (iz i = 0; i < s.len;) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        i    = c<0 ? at+1 : i;
        odd += c<0 || c==0x7f || (c<0x20 && c!='\n' && c!='\r' && c!='\t');
    }
    return 4*odd <= s.len;
}

// Whether it is of a byte that may be of text, and then whether these are
// text: one of C's plain char always, others if most of them look so.
static b32 dwisbyte(DwView *v, DwDie type)
{
    DwDie t  = dwbare(v->d, type);
    i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    return dwbytesof(v, t)==1 && (as==DW_ATE_char || as==DW_ATE_uchar || as==DW_ATE_unsigned ||
                                  as==DW_ATE_utf);
}

static b32 dwistext(DwView *v, DwDie type, Str s)
{
    DwDie t = dwbare(v->d, type);
    return dwnum(dwattr(v->d, &t, DW_AT_encoding), 0)==DW_ATE_char || dwreads(s);
}

// Print what something holds, in about DW_VALUE bytes, or as many as are
// asked for (DwView.most), as for all of a text.
static void dwvalue(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep = 0);

static iz dwlong(DwView *v, iz most)
{
    return v->most ? v->most : most;
}

static i64 dwmany(DwView *v)  // elements, or members
{
    return v->most ? 1000 : 16;
}

// An array's, or what a pointer is to: n of them, -1 for no one knows.
static void dwelements(DwView *v, Arena a, Buf *b, DwObj *o, i64 n, i32 deep)
{
    putbyte(b, '{');
    for (i64 i = 0; i < n; i++) {
        print(b, i ? Str(", ") : Str{});
        if (b->len>dwlong(v, DW_VALUE) || i==dwmany(v)) {
            print(b, "...");
            break;
        }
        DwObj e = dwelement(v, o, i);
        dwvalue(v, a, b, &e, deep+1);
    }
    print(b, n<0 ? Str("...}") : Str("}"));
}

static void dwvalue(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep)
{
    DwInfo *d  = v->d;
    DwObj   at = dwreferred(v, *of);
    DwObj  *o  = &at;
    DwDie   t  = dwbare(d, o->type);
    if (o->why.len) {
        print(b, o->why);
        return;
    } else if (deep>(v->most ? 8 : 3) || b->len>dwlong(v, DW_VALUE) || !fits(&a, 8<<10)) {
        print(b, "...");
        return;
    }
    if (dwismethod(d, &t)) {
        Str   why = {};
        Str   s   = dwload(v, o, 2*t.u->asz, &why);
        DwCur c   = {s};
        u64   at  = dwint(&c, t.u->asz);
        i64   add = dwsigned(dwint(&c, t.u->asz), t.u->asz);
        Str   is  = at && !(add & 1) && v->namer ? v->namer(v->ctx, at) : Str{};
        if (why.len) {
            print(b, why);
            return;
        }
        print(b, add&1 ? Str("virtual, at ") : Str{});
        dwhex(b, at);
        print(b, is.len ? Str(" ") : Str{});
        print(b, utf8head(is, DW_VALUE));
        if (add>>1) {
            print(b, " of the base at ");
            print(b, add>>1);
        }
        return;
    } else if (dwdeclared(d, &t)) {
        print(b, dwforeign);
        return;
    }
    switch (t.tag) {
    case DW_TAG_base: dwbasevalue(v, b, o, t); return;
    case DW_TAG_enum: dwenumvalue(v, b, o, t); return;
    case DW_TAG_pointer:
    case DW_TAG_memberptr: {
        Str   why = {};
        u64   at  = dwbits(v, o, &why);
        DwDie of  = dwfollow(d, &t, DW_AT_type);
        if (why.len) {
            print(b, why);
            return;
        }
        dwhex(b, at);
        if (!at || t.tag==DW_TAG_memberptr) {
            return;
        } else if (dwbare(d, of).tag == DW_TAG_functype) {
            Str name = v->namer ? v->namer(v->ctx, at) : Str{};
            if (name.len) {
                print(b, " ");
                print(b, utf8head(name, DW_VALUE));
            }
            return;
        } else if (at > (u64)v->mem.len) {
            print(b, " (outside of memory)");
            return;
        } else if (dwisbyte(v, of)) {
            Str s    = cuthead(v->mem, (iz)at);
            iz  most = dwlong(v, DW_STRING);
            iz  n    = 0;
            for (; n<s.len && n<most && s[n]; n++) {}
            if (s.len && dwistext(v, of, takehead(s, n))) {
                print(b, " ");
                dwquote(b, takehead(s, n), most, n<most);
            }
            return;
        }
        DwDie to = dwbare(d, of);
        DwObj p  = dwderef(v, o);
        if (!deep && (dwisstruct(to.tag) || to.tag==DW_TAG_array) && !dwunread(v, &p).len) {
            print(b, " ");
            dwvalue(v, a, b, &p, deep+1);
        }
        return;
    }
    case DW_TAG_array: {
        DwDim dim  = dwdim(v, t, o->dim);
        DwDie of   = dwfollow(d, &t, DW_AT_type);
        i64   most = dim.count<0 ? 0 : dim.count;
        if (!dim.more && dwisbyte(v, of) && most>1) {
            Str why = {};
            Str s   = dwload(v, o, most, &why);
            iz  n   = 0;
            for (; n<s.len && n<=dwlong(v, DW_STRING) && s[n]; n++) {}
            b32 is = s.len && dwistext(v, of, n ? takehead(s, n) : takehead(s, 1));
            if (why.len || is) {
                print(b, why);
                why.len ? (void)0 : dwquote(b, takehead(s, n), dwlong(v, DW_STRING), 1);
                return;
            }
        }
        dwelements(v, a, b, o, dim.count, deep);
        return;
    }
    case DW_TAG_struct:
    case DW_TAG_class:
    case DW_TAG_union: {
        DwSlice s = dwslice(v, a, o);
        if (s.ok && dwisbyte(v, s.type) && dwistext(v, s.type, s.all)) {
            dwquote(b, s.all, dwlong(v, DW_STRING), 1);
            return;
        } else if (s.ok) {
            dwelements(v, a, b, &s.data, s.len, deep);
            return;
        }
        Slice<DwPart> p = dwparts(v, &a, o, {}, (iz)dwmany(v)+1);
        if (p.len==1 && p[0].variant) {  // Some(42), as Rust has it
            print(b, utf8head(p[0].name, DW_VALUE));
            if (dwparts(v, &a, &p[0].o, {}, 1).len) {
                dwvalue(v, a, b, &p[0].o, deep);
            }
            return;
        }
        b32 tuple = p.len && p[0].name=="__0";
        putbyte(b, tuple ? '(' : '{');
        for (iz i = 0; i < p.len; i++) {
            print(b, i ? Str(", ") : Str{});
            if (b->len>dwlong(v, DW_VALUE) || i==dwmany(v)) {
                print(b, "...");
                break;
            }
            print(b, tuple ? Str{} : utf8head(p[i].name, DW_VALUE));
            print(b, tuple ? Str{} : Str("="));
            dwvalue(v, a, b, &p[i].o, deep+1);
        }
        putbyte(b, tuple ? ')' : '}');
        return;
    }
    }
    print(b, t.tag ? Str("?") : Str("it has no type"));
}


// Paths

static b32 dwnamebyte(u8 c)
{
    return alnum(c) || c=='_' || c=='$' || c>=0x80;
}

static b32 dwisname(Str s)
{
    b32 r = s.len && s.len<=DW_NAME && !digit(s[0]);
    for (iz i = 0; i<s.len && r;) {
        r = dwnamebyte(s[i]) && utf8strict(s, &i)>=0;
    }
    return r;
}

// A variable or a parameter with a name of the program's own.
static DwVar dwvar(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_artificial, DW_AT_origin};
    DwVar r = {};
    if (e.tag==DW_TAG_variable || e.tag==DW_TAG_param) {
        DwVal at[2] = {};
        dwattrs(d, &e, want, at, 2);
        r.e    = e;
        r.name = e.tag==DW_TAG_variable && at[0].u ? Str{} : dwname(d, e);
        r.from = at[1].form ? dwref(d, e.u, at[1]).off : -1;
    }
    return r;
}

// Add what a call, or a block of its, declares, and then what the blocks
// in it do that the place is in. A call inlined, or a function that was
// inlined elsewhere, is a copy: what it lacks of the original was
// optimized away.
static void dwscope(DwView *v, Arena *a, DwDie of, i32 deep)
{
    DwInfo      *d = v->d;
    Arena        t = v->tmp;  // the blocks', once these are in vars
    Slice<DwVar> mine = {};
    DwDie        blocks[4];
    i32          n = 0;
    DwKids       k = dwkids(d, &of);
    for (DwDie e; v->vars.len+mine.len<DW_VARS && (e = dwkid(d, &k)).tag;) {
        DwVar x = dwvar(d, e);
        if (x.name.len) {
            mine = push(&t, mine, x);
        } else if (e.tag==DW_TAG_block && n<countof(blocks) && dwcovers(d, &e, v->pc)) {
            blocks[n++] = e;
        }
    }
    DwDie from = dwfollow(d, &of, DW_AT_origin);
    k = dwkids(d, &from);
    for (DwDie e; v->vars.len<DW_VARS && (e = dwkid(d, &k)).tag;) {
        DwVar x = dwvar(d, e);
        for (iz i = 0; i<mine.len && x.name.len; i++) {
            if (mine[i].from == e.off) {
                x = mine[i];
                mine[i].name = {};
                break;
            }
        }
        v->vars = x.name.len ? push(a, v->vars, x) : v->vars;
    }
    for (iz i = 0; i<mine.len && v->vars.len<DW_VARS; i++) {
        v->vars = mine[i].name.len ? push(a, v->vars, mine[i]) : v->vars;
    }
    for (i32 i = 0; i<n && deep<DW_DEEP; i++) {
        dwscope(v, a, blocks[i], deep+1);
    }
}

// The entry that says what one is, and where: that of the function that a
// call was inlined from, or the declaration in its class of one that is
// defined out of it.
static DwDie dworigin(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_origin, DW_AT_spec};
    for (i32 i = 0; i < 4; i++) {
        DwVal at[2] = {};
        dwattrs(d, &e, want, at, 2);
        DwDie next = dwref(d, e.u, at[0].form ? at[0] : at[1]);
        if (!next.tag) {
            break;
        }
        e = next;
    }
    return e;
}

// Whether a variable is said to be in a local of 32 bits, and is a number
// or a pointer of more. (An aggregate may be, as TinyGo has only the first
// part of a slice.)
static b32 dwmisfit(DwView *v, DwDie e, DwVal loc)
{
    DwInfo *d     = v->d;
    b32     small = 0;
    DwList  l     = loc.s.data ? DwList{} : dwlist(d, e.u, loc, 1);
    DwRange k     = {1, 0, 1, loc.s};
    k = loc.s.data ? k : dwrange(d, &l);
    while (k.ok && !small) {
        DwCur c  = {k.expr.len<=16 ? k.expr : Str{}};  // no more is needed
        b32   is = dwint(&c, 1)==0xed && !dwuleb(&c);
        u64   i  = dwuleb(&c);
        is    = is && dwint(&c, 1)==0x9f && !c.bad && c.at==c.b.len && k.lo<k.hi;
        small = is && v->read(v->ctx, DW_LOCAL, i).size==4;
        k     = l.u ? dwrange(d, &l) : DwRange{};
    }
    for (i32 i = 0; i<4 && small && e.tag; i++) {
        static u64 const want[] = {DW_AT_type, DW_AT_origin, DW_AT_spec};
        DwVal at[3] = {};
        dwattrs(d, &e, want, at, 3);
        if (at[0].form) {
            DwDie t  = dwbare(d, dwref(d, e.u, at[0]));
            i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(d, &t, DW_AT_encoding), 0) : 0;
            b32   is = as==DW_ATE_signed || as==DW_ATE_unsigned || as==DW_ATE_float ||
                       dwispointer(t.tag);
            return is && dwbytesof(v, t)==8;
        }
        e = dwref(d, e.u, at[1].form ? at[1] : at[2]);
    }
    return 0;
}

// Why a function's locals can't be trusted, or null: it has such a
// variable, its inlined calls' included, or too many to look through. No
// compiler writes that. Its locals were changed since, as wasm-opt does
// from -O1 on without telling the debug info, so that others may be named
// there too whose size doesn't show it.
static Str dwmisfits(DwView *v, DwDie func)
{
    static u64 const want[] = {DW_AT_location};
    DwInfo *d     = v->d;
    i32     depth = 0;
    i32     skip  = 0;  // the depth of a function within it, and one
    for (iz off = func.off; func.tag && d->work>0; d->work--) {
        DwDie e = dwdie(d, func.u, off);
        if (e.bad) {
            break;
        } else if (!e.tag) {
            off  = e.at;
            skip = --depth<skip ? 0 : skip;
            if (depth <= 0) {
                break;
            }
            continue;
        }
        b32   var = !skip && (e.tag==DW_TAG_variable || e.tag==DW_TAG_param);
        DwVal at  = {};
        off = dwattrs(d, &e, want, &at, var);
        if (at.form && dwmisfit(v, e, at)) {
            return dwmoved;
        }
        depth += e.kids;
        skip   = !skip && e.kids && depth>1 && e.tag==DW_TAG_function ? depth : skip;
        if (!depth) {
            break;
        }
    }
    return d->work>0 ? Str{} : dwspent;
}

// Begin to look at a call. The arena is to have 512 KiB. A listing, or a
// path, may then read as much again (DwInfo.work), unless it is told less.
static void dwview(DwView *v, Arena *a)
{
    DwInfo *d   = v->d;
    Arena   tmp = carve(a, 32<<10);
    d->work  = DW_LOOK;
    v->tmp   = carve(a, 256<<10);  // for dwscope
    v->enums = alloc<DwEnum>(a, DW_ENUMS);
    v->vars  = {};
    v->nest  = -1;
    v->part  = 0;
    v->unfit = {};
    if (v->call < 0) {
        return;
    }
    v->nest = dwnestof(d, (i32)dworigin(d, dwcalldie(d, v->call)).off);
    i32 f = v->call;
    for (; d->calls[f].up >= 0; f = d->calls[f].up) {}
    DwDie func = dwcalldie(d, f);
    v->unit  = func.u;
    v->frame = dwattr(d, &func, DW_AT_frame).s;
    dwscope(v, a, dwcalldie(d, v->call), 0);
    v->tmp  = tmp;
    v->part = d->work<0 || v->vars.len>=DW_VARS;
    d->work = DW_LOOK;
    v->unfit = dwmisfits(v, func);
    d->work  = DW_LOOK;
}

// Which of the variables in scope that have its name one is, counted from
// the innermost: the first is what the name alone means.
static i32 dwnth(DwView *v, iz i)
{
    i32 r = 1;
    for (iz k = i+1; k < v->vars.len; k++) {
        r += v->vars[k].name == v->vars[i].name;
    }
    return r;
}

struct DwPath {
    Str s;
    iz  i;
    i32 deep;
};

static u8 dwpeek(DwPath *p)  // past spaces, 0 at its end
{
    for (; p->i<p->s.len && whitespace(p->s[p->i]); p->i++) {}
    return p->i<p->s.len ? p->s[p->i] : 0;
}

static Str dwword(DwPath *p)
{
    dwpeek(p);
    iz beg = p->i;
    for (; p->i<p->s.len && dwnamebyte(p->s[p->i]); p->i++) {}
    return takehead(cuthead(p->s, beg), p->i-beg);
}

static DwObj dwbad(Arena *a, Str head, Str name, Str tail)
{
    Str s = concat(a, head, utf8head(name, 80));
    return dwnone({}, concat(a, s, tail));
}

// How a name that is in a scope is seen from the function: how many scopes
// that one is in, and one, if the function is in it too, else 0. What is in
// a scope without a name is seen as if it were outside of it.
static i32 dwseen(DwView *v, i32 nest)
{
    DwInfo *d = v->d;
    for (;; nest = d->nests[nest].up) {
        i32 at = v->nest;
        for (; at>=0 && nest>=0 && d->nests[at].full!=d->nests[nest].full;) {
            at = d->nests[at].up;
        }
        if (nest<0 || at>=0) {
            i32 r = 1;
            for (; nest >= 0; nest = d->nests[nest].up) {
                r++;
            }
            return r;
        } else if (d->nests[nest].name) {
            return 0;
        }
    }
}

// The scope that what precedes a name (a::b::) is in, if a scope is so, or
// ends so, or DW_NOWHERE; from the outermost on if that begins with ::.
static i32 dwisin(DwInfo *d, i32 nest, Str in)
{
    b32 whole = startswith(in, "::");
    in = cuthead(in, 2*whole);
    while (in.len) {
        if (!endswith(in, "::")) {
            return DW_NOWHERE;  // a ':' alone
        }
        in = cuttail(in, 2);
        iz beg = in.len;
        for (; beg && in[beg-1]!=':'; beg--) {}
        for (; nest>=0 && !d->nests[nest].name; nest = d->nests[nest].up) {}
        if (nest<0 || d->nests[nest].name!=dwhash(cuthead(in, beg))) {
            return DW_NOWHERE;
        }
        nest = d->nests[nest].up;
        in   = takehead(in, beg);
    }
    for (; nest>=0 && !d->nests[nest].name; nest = d->nests[nest].up) {}
    return whole && nest>=0 ? (i32)DW_NOWHERE : nest;
}

// A global by its name, as the function would have it: of those in scopes
// that it is in too, the innermost's, else one that is alone. Those of its
// own source file come first, and of the others' those that it could be
// linked with. None if several are as good.
struct DwFound {
    DwDie e;
    b32   many;
};

static DwFound dwglobalof(DwView *v, Str whole)
{
    DwInfo *d    = v->d;
    iz      cut  = whole.len;
    for (; cut && whole[cut-1]!=':'; cut--) {}
    Str     in   = takehead(whole, cut);
    u32     name = dwhash(cuthead(whole, cut));
    DwFound r    = {};
    i32     most = -1;
    for (iz i = 0; i<d->globals.len && d->work>=0; i++) {
        DwGlobal *g = &d->globals[i];
        d->work -= !(i & 63);
        if (g->name != name) {
            continue;
        }
        d->work -= DW_DEEP;
        DwUnit *u    = &d->units[g->unit];
        DwDie   e    = dwdie(d, u, g->off);
        DwDie   is   = dworigin(d, e);
        i32     nest = dwisin(d, dwnestof(d, (i32)is.off), in);
        b32     own  = u == v->unit;
        b32     link = dwattr(d, &is, DW_AT_external).u != 0;
        i32     seen = own || link ? dwseen(v, nest) : 0;
        i32     k    = 4*seen + 2*own + link;
        if (nest == DW_NOWHERE) {
            continue;
        }
        r.many = k>most ? 0 : r.many | (k==most && !seen);
        r.e    = k>most ? e : r.e;
        most   = k>most ? k : most;
    }
    return r;
}

static DwObj dwglobal(DwView *v, Arena *a, Str whole)
{
    DwFound f = dwglobalof(v, whole);
    if (v->d->work<0 || (!f.e.tag && v->part)) {
        return dwnone({}, dwspent);
    } else if (f.many) {
        iz cut = whole.len;
        for (; cut && whole[cut-1]!=':'; cut--) {}
        return dwbad(a, "there are several: name its scope too, as in a::", cuthead(whole, cut), {});
    }
    return f.e.tag ? dwvariable(v, a, f.e) : dwbad(a, "there is no ", whole, " here");
}

// A variable by its name, the nth of it from the innermost out: one in
// scope, one of the object that a method is of, or a global.
static DwObj dwnamed(DwView *v, Arena *a, Str name, i32 nth)
{
    i32   n    = nth;
    DwDie self = {};
    for (iz i = v->vars.len-1; i >= 0; i--) {
        Str is = v->vars[i].name;
        if (is==name && !--n) {
            return dwvariable(v, a, v->vars[i].e);
        }
        self = is=="this" ? v->vars[i].e : self;
    }
    if (self.tag && nth==1) {
        DwObj at = dwvariable(v, a, self);
        at = dwderef(v, &at);
        Slice<DwPart> p = dwparts(v, a, &at, {}, DW_VARS);
        iz            i = dwpart(v, p, name);
        if (i >= 0) {
            return p[i].o;
        }
    }
    return nth==1 ? dwglobal(v, a, name) : dwbad(a, "there is no ", name, " here");
}

// Past a name in a path, and what it is in: a::b::name, ::name.
static Str dwscoped(DwPath *p)
{
    dwpeek(p);
    iz beg = p->i;
    for (;;) {
        dwword(p);
        if (!startswith(cuthead(p->s, p->i), "::")) {
            return takehead(cuthead(p->s, beg), p->i-beg);
        }
        p->i += 2;
    }
}

static DwObj dwpath(DwView *v, Arena *a, DwPath *p);

// What is between brackets: a number, or a path to one.
static i64 dwindexof(DwView *v, Arena *a, DwPath *p, Str *why)
{
    u8  c   = dwpeek(p);
    b32 neg = c == '-';
    p->i += neg;
    if (neg || digit(c)) {
        Str s   = dwword(p);
        b32 hex = startswith(s, "0x");
        i64 r   = 0;
        s = hex ? cuthead(s, 2) : s;
        for (iz i = 0; i < s.len; i++) {
            u8  k = lowercase(s[i]);
            i32 x = digit(k) ? k-'0' : hex && k>='a' && k<='f' ? k-'a'+10 : -1;
            if (x<0 || r>((i64)1<<40)) {
                *why = "its index isn't a number";
                return 0;
            }
            r = r*(hex ? 16 : 10) + x;
        }
        *why = s.len ? Str{} : Str("its index isn't a number");
        return neg ? -r : r;
    }
    DwObj o = dwpath(v, a, p);
    i64   r = (i64)dwinteger(v, &o, why);
    return r;
}

static DwObj dwpath(DwView *v, Arena *a, DwPath *p)
{
    if (++p->deep>DW_DEEP || !fits(a, 64<<10) || v->d->work<0) {
        return dwnone({}, "it is too long");
    }
    u8 c = dwpeek(p);
    if (c == '*') {
        p->i++;
        DwObj o = dwpath(v, a, p);
        DwObj r = dwreferred(v, o);
        return dwbare(v->d, r.type).tag==DW_TAG_array ? dwelement(v, &r, 0) : dwderef(v, &r);
    }
    DwObj o = {};
    if (c == '(') {
        p->i++;
        o = dwpath(v, a, p);
        if (dwpeek(p) != ')') {
            return o.why.len ? o : dwnone({}, "it lacks a )");
        }
        p->i++;
    } else {
        Str name = dwscoped(p);
        if (!name.len || digit(name[0]) || name[name.len-1]==':') {
            return dwnone({}, "it isn't a variable");
        }
        i32 nth = 1;
        if (dwpeek(p) == '#') {  // one that others hide (dwnth)
            p->i++;
            Int k = parseint(dwword(p));
            nth = k.ok && k.val>0 && k.val<=DW_VARS ? (i32)k.val : (i32)DW_VARS;
        }
        o = find(name, "::")<0 ? dwnamed(v, a, name, nth) : dwglobal(v, a, name);
    }
    for (;;) {
        c = dwpeek(p);
        b32 arrow = c=='-' && p->i+1<p->s.len && p->s[p->i+1]=='>';
        if (c=='.' || arrow) {
            p->i += arrow + 1;
            Str name = dwword(p);
            if (o.why.len) {
                continue;
            }
            for (i32 i = 0; i<4 && dwispointer(dwbare(v->d, o.type).tag); i++) {
                o = dwderef(v, &o);
            }
            if (o.why.len) {
                continue;
            }
            DwDie t = dwbare(v->d, o.type);
            if (!dwisstruct(t.tag) || dwdeclared(v->d, &t)) {
                o = dwnone({}, dwisstruct(t.tag) ? dwforeign : Str("it has no members"));
                continue;
            }
            Slice<DwPart> all = dwparts(v, a, &o, {}, DW_VARS);
            iz            i   = dwpart(v, all, name);
            o = i<0 ? dwbad(a, "it has no ", name, {}) : all[i].o;
        } else if (c == '[') {
            p->i++;
            Str why = {};
            i64 i   = dwindexof(v, a, p, &why);
            if (dwpeek(p) != ']') {
                return o.why.len ? o : dwnone({}, why.len ? why : Str("it lacks a ]"));
            }
            p->i++;
            if (o.why.len) {
                continue;
            } else if (why.len) {
                o = dwnone({}, why);
                continue;
            }
            o = dwreferred(v, o);
            DwSlice s = dwslice(v, *a, &o);
            if (s.ok && (i<0 || i>=s.len)) {
                o = dwnone({}, "it is past the end");
                continue;
            }
            o = s.ok ? s.data : o;
            o = dwelement(v, &o, i);
        } else {
            return o;
        }
    }
}

// What a path, the user's or a row's, is to.
static DwObj dwfind(DwView *v, Arena *a, Str path)
{
    DwPath p = {};
    p.s = path;
    DwObj  r = dwpath(v, a, &p);
    b32 rest = dwpeek(&p) != 0;
    return v->d->work<0       ? dwnone({}, dwspent) :
           !r.why.len && rest ? dwnone({}, "there is more after it than it can have") : r;
}


// Listings

struct DwOpen {     // a path that is open, and how many rows of it to show
    Str path;
    iz  most;
};

struct DwRow {
    i32 depth;
    Str name;
    Str path;       // null if it can have none
    Str type;
    Str value;
    Str why;        // instead of a value
    b32 kids;       // it can be opened,
    b32 open;       // and is, what is in it next
    b32 more;       // no more than that its path has more than were shown,
};                  // or that there is no room for more, with none

struct DwListing {
    DwView       *v;
    i64          *work;   // what is left of it
    Arena        *perm;
    Slice<DwRow>  rows;
    Slice<DwOpen> open;
    iz            bytes;  // of their text
};

static b32 dwfull(DwListing *l)
{
    return l->rows.len>=DW_ROWS || l->bytes>=DW_BYTES || !fits(l->perm, 64<<10) || *l->work<0;
}

static void dwlistmore(DwListing *l, Str path, i32 depth)
{
    DwRow r = {};
    r.depth = depth;
    r.path  = path;
    r.more  = 1;
    l->rows = push(l->perm, l->rows, r);
}

// Whether there is anything to open.
static b32 dwopens(DwView *v, Arena scratch, DwObj *of)
{
    DwObj o = dwreferred(v, *of);
    DwDie t = dwbare(v->d, o.type);
    if (o.why.len) {
        return 0;
    } else if (t.tag == DW_TAG_pointer) {
        DwObj p = dwderef(v, &o);
        i64   n = p.why.len ? -1 : dwbytesof(v, p.type);
        return n>=0 && dwmem(v, p.at, n?n:1).data && dwbare(v->d, p.type).tag!=DW_TAG_functype;
    } else if (t.tag == DW_TAG_array) {
        return dwdim(v, t, o.dim).count > 0;
    }
    return dwisstruct(t.tag) && fits(&scratch, 4096) &&
           dwparts(v, &scratch, &o, {}, 1).len;
}

static void dwlistat(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth);

// What a path is to, by it, for one more: "p->" or "s.", "(*p)" or "a".
static Str dwstem(DwListing *l, Str path, Str tail)
{
    b32 star = path.len && path[0]=='*';
    Str s    = star ? concat(l->perm, "(", path) : path;
    s = star ? concat(l->perm, s, ")") : s;
    return concat(l->perm, s, tail);
}

// An array's first n elements, or a slice's.
static void dwlistall(DwListing *l, Arena scratch, Str path, DwObj *o, i32 depth, i64 n)
{
    Str stem = dwstem(l, path, "[");
    for (i64 i = 0; i<n && !dwfull(l); i++) {
        Buf b(l->perm, stem.len+24);
        print(&b, stem);
        print(&b, i);
        putbyte(&b, ']');
        Str   is = finish(&b);
        DwObj e  = dwelement(l->v, o, i);
        dwlistat(l, scratch, cuthead(is, stem.len-1), is, &e, depth);
    }
}

// What is in something: up to most of it, and a row for more.
static void dwlistin(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth,
                     iz most)
{
    DwView *v    = l->v;
    DwObj   at   = dwreferred(v, *o);
    Str     link = ".";
    i64     n    = 0;
    if (dwbare(v->d, at.type).tag == DW_TAG_pointer) {
        at   = dwderef(v, &at);
        link = "->";
        if (!dwisstruct(dwbare(v->d, at.type).tag)) {
            Str star = concat(l->perm, "*", name);
            Str is   = concat(l->perm, "*", path);
            dwlistat(l, scratch, star, is, &at, depth);
            return;
        }
    }
    DwDie t = dwbare(v->d, at.type);
    if (t.tag == DW_TAG_array) {
        n = dwdim(v, t, at.dim).count;
        dwlistall(l, scratch, path, &at, depth, n<most ? n : most);
    } else {
        Slice<DwPart> p    = dwparts(v, &scratch, &at, {}, most<DW_VARS ? (iz)DW_VARS : most+1);
        Str           stem = dwstem(l, path, link);
        b32           base = 0;  // some may be hidden by a class's own
        for (iz i = 0; i < p.len; i++) {
            base |= p[i].base;
        }
        for (iz i = 0; i<p.len && i<most && !dwfull(l); i++) {
            b32 is = dwisname(p[i].name) && (!base || dwpart(v, p, p[i].name)==i);
            Str by = is ? concat(l->perm, stem, p[i].name) : Str{};
            dwlistat(l, scratch, p[i].name, by, &p[i].o, depth);
        }
        n = p.len;
        DwSlice s = dwslice(v, scratch, &at);
        if (s.ok && link=="." && !(dwisbyte(v, s.type) && dwistext(v, s.type, s.all))) {
            n += s.len<DW_ROWS ? s.len : (iz)DW_ROWS;
            dwlistall(l, scratch, path, &s.data, depth, n<most ? n-p.len : most-p.len);
        }
    }
    if (n>most && !dwfull(l)) {
        dwlistmore(l, path, depth);
    }
}

// Add a row, and those in it if it is open.
static void dwlistat(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth)
{
    DwView *v = l->v;
    if ((dwfull(l) && l->rows.len) || depth>DW_DEEP || !fits(&scratch, 64<<10)) {
        return;  // the first is there to say so
    }
    DwRow r = {};
    r.depth = depth;
    r.name  = clone(l->perm, utf8head(name, DW_VALUE));
    r.path  = path;
    if (o->type.tag) {
        Buf b(l->perm, 64);
        dwtypename(v, &b, o->type, o->dim);
        r.type = finish(&b);
    }
    r.why = dwunread(v, o);
    if (r.why.len) {
        r.why = clone(l->perm, r.why);
    } else {
        Buf b(l->perm, 64);
        dwvalue(v, scratch, &b, o);
        r.value = finish(&b);
        r.kids  = path.data && dwopens(v, scratch, o);
    }
    if (*l->work < 0) {  // what was read of it may be wrong
        r.type = r.value = {};
        r.why  = dwspent;
        r.kids = 0;
    }
    iz most = 0;
    for (iz i = 0; i<l->open.len && r.kids; i++) {
        most = l->open[i].path==path ? (l->open[i].most>0 ? l->open[i].most : DW_LEVEL) : most;
    }
    r.open    = most > 0;
    l->rows   = push(l->perm, l->rows, r);
    l->bytes += r.name.len + r.path.len + r.type.len + r.value.len + r.why.len;
    if (r.open) {
        dwlistin(l, scratch, r.name, path, o, depth+1, most);
    }
}

// The variables in scope of the call looked at (dwview), each with what
// is open of it.
static Slice<DwRow> dwlistvars(DwView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwListing l = {};
    l.v    = v;
    l.work = &v->d->work;
    l.perm = perm;
    l.open = open;
    for (iz i = 0; i<v->vars.len && !dwfull(&l); i++) {
        Arena t    = scratch;
        DwObj o    = dwvariable(v, &t, v->vars[i].e);
        Str   name = v->vars[i].name;
        Str   path = dwisname(name) ? clone(perm, name) : Str{};
        i32   nth  = path.len ? dwnth(v, i) : 1;
        if (nth > 1) {
            Buf b(perm, name.len+16);
            print(&b, name);
            putbyte(&b, '#');
            print(&b, (i64)nth);
            path = finish(&b);
        }
        dwlistat(&l, t, name, path, &o, 0);
    }
    if (dwfull(&l) || v->part) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

// A global's name after those of the scopes that it is in: a::b::name.
static Str dwwhole(DwInfo *d, Arena *a, DwDie e)
{
    i32 in[DW_DEEP];
    i32 n = 0;
    Buf b(a, 64);
    for (i32 k = dwnestof(d, (i32)dworigin(d, e).off); k>=0 && n<DW_DEEP; k = d->nests[k].up) {
        in[n] = k;
        n    += d->nests[k].name != 0;
    }
    while (n) {
        print(&b, utf8head(dwname(d, dwentry(d, d->nests[in[--n]].off)), DW_NAME));
        print(&b, "::");
    }
    print(&b, utf8head(dwname(d, e), DW_NAME));
    return finish(&b);
}

// The path that a global has in the function: its name, but where that is
// another's, or a variable's in scope, from the outermost scope on. Null
// if neither is to it.
static Str dwglobalpath(DwView *v, Arena *a, DwDie e, Str name)
{
    b32 is     = name.len && !digit(name[0]);
    b32 scoped = find(name, "::") >= 0;
    b32 hidden = 0;
    for (iz i = 0; i < name.len; i++) {
        is &= dwnamebyte(name[i]) || name[i]==':';
    }
    for (iz i = 0; i<v->vars.len && !scoped; i++) {
        hidden |= v->vars[i].name==name || v->vars[i].name=="this";
    }
    for (i32 i = hidden; i<2 && is; i++) {
        Str     path = i ? concat(a, "::", name) : name;
        DwFound f    = dwglobalof(v, path);
        if (f.e.tag && !f.many && f.e.off==e.off) {
            return path;
        }
    }
    return {};
}

struct DwDeclared {
    DwDie e;
    i64   file;
    i64   line;
};

static b32 dwdeclaredless(DwDeclared *a, DwDeclared *b)
{
    return a->file!=b->file ? a->file<b->file : a->line<b->line;
}

// The globals of the source that the call looked at is compiled from, and
// of what that includes, a toolchain's aside: in the order they are
// declared, each with what is open of it.
static Slice<DwRow> dwlistglobals(DwView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwInfo           *d    = v->d;
    Slice<DwDeclared> all  = {};
    b32               part = 0;
    DwListing l = {};
    l.v    = v;
    l.work = &d->work;
    l.perm = perm;
    l.open = open;
    for (iz i = 0; i<d->globals.len && v->unit && d->work>=0; i++) {
        DwGlobal *g = &d->globals[i];
        d->work -= !(i & 63);
        if (!g->own || !g->name || &d->units[g->unit]!=v->unit) {
            continue;
        } else if (all.len == DW_VARS) {
            part = 1;
            break;
        }
        DwDie      e = dwdie(d, v->unit, g->off);
        DwDeclared x = {e, 0, 0};
        for (i32 k = 0; k<2 && e.tag && !x.line; k++) {  // its own word, or
            static u64 const want[] = {DW_AT_declfile, DW_AT_declline, DW_AT_spec};
            DwVal at[3] = {};                            // its class's
            dwattrs(d, &e, want, at, 3);
            x.file = dwnum(at[0], x.file);
            x.line = dwnum(at[1], 0);
            e      = dwref(d, e.u, at[2]);
        }
        all = push(&scratch, all, x);
    }
    sort(all.data, all.len, dwdeclaredless, scratch);
    for (iz i = 0; i<all.len && !dwfull(&l); i++) {
        Arena t    = scratch;
        Str   name = dwwhole(d, &t, all[i].e);
        Str   path = clone(perm, dwglobalpath(v, &t, all[i].e, name));
        DwObj o    = dwvariable(v, &t, all[i].e);
        dwlistat(&l, t, name, path.len ? path : Str{}, &o, 0);
    }
    if (dwfull(&l) || part) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

// The same of a watch.
static Slice<DwRow> dwlistpath(DwView *v, Arena *perm, Arena scratch, Str path,
                               Slice<DwOpen> open)
{
    DwListing l = {};
    l.v    = v;
    l.work = &v->d->work;
    l.perm = perm;
    l.open = open;
    DwObj o = dwfind(v, &scratch, path);
    dwlistat(&l, scratch, path, path, &o, 0);
    if (dwfull(&l) && l.rows.len>1) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}
