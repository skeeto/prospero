// Variables of a stopped call by WebAssembly's own names
//
// For code without debug info, or with no more of it than its lines, as
// MoonBit's: what a call's locals hold, by the names that the module's name
// section may give them, and what they refer to on Wasm's GC heap, field by
// field. Listings and paths are as those of dwarfvars.cpp, in which $3 is
// the call's fourth local, and .2 the third field of an object whose
// fields have no names.
//
// A store has one type for all of a module's that are the same, so two
// structs of two integers can be told apart only by what they are kept in:
// a local, or a field, is declared with the module's own type (wasmwhat).
// Where that says no more than "any object", as for MoonBit's enums, the
// names of all the types that it may be are given.
//
// Free of os_*, and wary, as that is: the module has been validated, but
// not its names, which are read within bounds and so many bytes of them
// (WasmView.work), and Swashm checks each reference that it is given.
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    WASM_WORK   = (i64)1 << 25,  // bytes of names, or types, looked through:
    WASM_LOOK   = (i64)1 << 23,  // at first, and then for each listing
    WASM_CACHED = 256,           // types whose index is kept (a power of two)
    WASM_ALIKE  = 4,             // names given of types that are the same
};


// Names

// The subsections of the module's names that are used here, null for those
// it hasn't.
struct WasmNames {
    Str locals;
    Str types;
    Str globals;
    Str fields;
};

static WasmNames wasmnames(Str wasm, i64 *work)
{
    WasmNames r     = {};
    Str       names = {};
    for (DwCur c = {wasm, 8}; c.at<wasm.len && !c.bad && *work>=0; *work -= 2) {
        u64   section = dwint(&c, 1);
        DwCur body    = {dwbytes(&c, dwuleb(&c))};
        if (!section && dwbytes(&body, dwuleb(&body))=="name") {
            names = cuthead(body.b, body.at);
        }
    }
    for (DwCur c = {names}; c.at<names.len && !c.bad && *work>=0; *work -= 2) {
        u64 is   = dwint(&c, 1);
        Str body = dwbytes(&c, dwuleb(&c));
        body = c.bad ? Str{} : body;
        switch (is) {
        case  2: r.locals  = body; break;
        case  4: r.types   = body; break;
        case  7: r.globals = body; break;
        case 10: r.fields  = body; break;
        }
    }
    return r;
}

// The next name of a map of them, and what it is of (i).
static Str wasmnext(DwCur *c, u64 *i, i64 *work)
{
    *i = dwuleb(c);
    Str r = dwbytes(c, dwuleb(c));
    *work -= 2 + r.len;
    return c->bad || *work<0 ? Str{} : r;
}

// Past one, as a map of maps has for each.
static void wasmpast(DwCur *c, i64 *work)
{
    for (u64 n = dwuleb(c); n && !c->bad && *work>=0; n--) {
        u64 i = 0;
        wasmnext(c, &i, work);
    }
}

static Str wasmname(DwCur c, u64 i, i64 *work)  // null if it has none
{
    for (u64 n = dwuleb(&c); n && !c.bad && *work>=0; n--) {
        u64 at = 0;
        Str r  = wasmnext(&c, &at, work);
        if (at==i && r.len) {
            return r;
        }
    }
    return {};
}


// MoonBit's names
//
// Its compiler mangles them: _M0, and what it is: L a local, T a type, D a
// constructor of a type, F a function, M a method of a type, I one of a
// trait's for a type. All but a local's are then a path: P, the package (B
// for the builtin one, else how many parts that has, after a C if it is of
// the library, and those) and a name. A method's name follows, or the
// trait's path and that, and what it is generic over, which is left out
// here. Each part is its length and itself, in which __ is _, and _2a is
// *, which begins those of the compiler's own.

static i32 mbthex(u8 c)
{
    return digit(c) ? c-'0' : c>='a' && c<='f' ? c-'a'+10 : -1;
}

static Str mbtpart(Arena *a, Str *s)  // the next, null if none is
{
    iz n = 0;
    iz i = 0;
    for (; i<s->len && i<4 && digit((*s)[i]); i++) {
        n = 10*n + (*s)[i]-'0';
    }
    Str is = cuthead(*s, i);
    if (!n || n>is.len) {
        return {};
    }
    *s = cuthead(is, n);
    Buf b(a, n);
    for (i = 0; i < n; i++) {
        i32 hi = is[i]=='_' && i+2<n ? mbthex(is[i+1]) : -1;
        i32 lo = hi>=0 ? mbthex(is[i+2]) : -1;
        putbyte(&b, lo<0 ? is[i] : (u8)(hi<<4 | lo));
        i += lo>=0 ? 2 : is[i]=='_' && i+1<n && is[i+1]=='_';
    }
    return finish(&b);
}

// The last part of what follows a constructor's type, its own name.
static Str mbtlast(Arena *a, Str s)
{
    for (iz i = 0; i < s.len; i++) {
        iz n = 0;
        iz k = i;
        for (; k<s.len && k<i+4 && digit(s[k]) && (!i || !digit(s[i-1])); k++) {
            n = 10*n + s[k]-'0';
        }
        if (n && n==s.len-k) {
            Str rest = cuthead(s, i);
            Str r    = mbtpart(a, &rest);
            iz  dot  = r.len;  // an error's has its package before it
            for (; dot && r[dot-1]!='.'; dot--) {}
            return cuthead(r, dot);
        }
    }
    return {};
}

static Str mbtpath(Arena *a, Str *s)  // the name in it, null if none is
{
    b32 core = startswith(*s, "PC");
    Str rest = cuthead(*s, core ? 2 : startswith(*s, "P"));
    if (startswith(rest, "B") && !core) {
        rest = cuthead(rest, 1);
    } else if (rest.len && digit(rest[0])) {
        i32 parts = rest[0] - '0';
        for (rest = cuthead(rest, 1); parts && mbtpart(a, &rest).len; parts--) {}
        rest = parts ? Str{} : rest;
    } else {
        rest = {};
    }
    Str r = startswith(*s, "P") ? mbtpart(a, &rest) : Str{};
    *s = rest;
    return r;
}

// A name as the program has it, or s if it isn't one of those. That of
// what a type has is TYPE::NAME.
static Str mbtname(Arena *a, Str s)
{
    if (startswith(s, "moonbit.")) {  // its own
        return cuthead(s, 8);
    } else if (!startswith(s, "_M0") || s.len<6 || s.len>1000) {
        return s;
    }
    u8  kind = s[3];
    Str rest = cuthead(s, 4);
    Str r    = {};
    Str last = {};
    switch (kind) {
    case 'R':  // what a function has kept, and its code
        return "closure";
    case 'C':
        return "function";
    case 'L':
        rest = cuthead(rest, startswith(rest, "m"));  // one that changes
        r    = mbtpart(a, &rest);
        break;
    case 'T':
        r = startswith(rest, "A") || startswith(rest, "N") ? Str("FixedArray") :
            startswith(rest, "U")                          ? Str("tuple")      :
            startswith(rest, "W")                          ? Str("function")   :
                                                             mbtpath(a, &rest);
        break;
    case 'D':
        rest = cuthead(rest, startswith(rest, "T"));
        r    = mbtpath(a, &rest);
        last = mbtlast(a, rest);
        break;
    case 'F':
        r    = mbtpath(a, &rest);
        if (startswith(rest, "N")) {  // one in another
            rest = cuthead(rest, 1);
            last = mbtpart(a, &rest);
        }
        break;
    case 'M':
        r    = mbtpath(a, &rest);
        last = mbtpart(a, &rest);
        break;
    case 'I':
        r    = mbtpath(a, &rest);
        last = mbtpath(a, &rest).len ? mbtpart(a, &rest) : Str{};
        break;
    }
    r = r.len && last.len ? concat(a, r, "::") : r;
    return r.len ? concat(a, r, last) : s;
}


// What a call holds

struct WasmVar {  // a local
    Str name;     // null if it has none
    b32 own;      // the program's, as far as can be told
    b32 set;      // the function may have set it by now
    i64 type;     // the module's type it is declared with, or -1
};

struct WasmView {
    swashm_Store    *store;
    swashm_Instance *inst;
    swashm_Module   *module;
    Str              wasm;    // its bytes
    i32              func;    // the call's,
    i64              pc;      // and where in those it stopped
    swashm_Val      *vals;    // its locals
    iz               nvals;
    iz               most;    // bytes of a value's text, 0 for DW_VALUE

    // By wasmview
    Slice<WasmVar> vars;
    b32            named;     // some have names
    WasmNames      names;
    i32           *typeat;    // where in those each type's is, 0 for none,
    i32           *fieldat;
    i32           *alike;     // and the next type that is the same, or 0
    iz             ntypes;
    u64           *cached;    // types whose first index in the module is
    i32           *cachedat;  // known, and that
    i64            work;
};

// The type that a reference type of the module's names, or -1.
static i64 wasmindex(swashm_Type t)
{
    return t & SWASHM_CONCRETE ? (i64)(t>>32) : -1;
}

// What a module's type is, in a word for a hash: one of the group from beg
// by its place there, another by the first that is the same.
static u64 wasmkey(swashm_Type t, i64 beg, i32 *first)
{
    i64 i = wasmindex(t);
    return i<0 ? t : (t & 0xffffffff) | (i>=beg ? (u64)(i-beg)<<33 | (u64)1<<32
                                                : (u64)first[i]<<33);
}

static u64 wasmmix(u64 h, u64 x)
{
    h ^= x;
    h *= 1111111111111111111u;
    return h ^ h>>32;
}

// Find which of the module's types are the same: those of groups that are,
// one by one (alike).
static void wasmalike(WasmView *v, Arena scratch)
{
    swashm_Module *m   = v->module;
    iz             cap = 64;
    for (; cap < 2*v->ntypes; cap *= 2) {}
    i32 *first = alloc<i32>(&scratch, v->ntypes);
    i32 *last  = alloc<i32>(&scratch, v->ntypes);
    u64 *keys  = alloc<u64>(&scratch, cap);
    i32 *at    = alloc<i32>(&scratch, cap);
    for (i64 g = 0; g < v->ntypes;) {
        i64 n = (i64)swashm_moduletype(m, (swashm_Size)g).ngroup;
        n = n<1 ? 1 : n>v->ntypes-g ? v->ntypes-g : n;
        u64 h = wasmmix(1, (u64)n);
        for (i64 i = g; i < g+n; i++) {
            swashm_TypeInfo t = swashm_moduletype(m, (swashm_Size)i);
            i64 super  = (i64)t.super;
            i64 fields = t.kind==SWASHM_DEF_ARRAY ? 1 : (i64)t.nfields;
            h = wasmmix(h, (u64)t.kind<<1 | !!t.final);
            h = wasmmix(h, super<0 ? 0 : wasmkey(SWASHM_CONCRETE | (u64)super<<32, g, first));
            h = wasmmix(h, (u64)fields);
            for (i64 k = 0; k<fields && t.kind!=SWASHM_DEF_FUNC; k++) {
                swashm_Field f = swashm_modulefield(m, (swashm_Size)i, (swashm_Size)k);
                h = wasmmix(h, wasmkey(f.type, g, first));
                h = wasmmix(h, !!f.mut);
            }
            swashm_Signature s = {};
            s = t.kind==SWASHM_DEF_FUNC ? swashm_modulesig(m, (swashm_Size)i) : s;
            h = wasmmix(h, (u64)s.nparams);
            for (i64 k = 0; k < (i64)s.nparams; k++) {
                h = wasmmix(h, wasmkey(s.params[k], g, first));
            }
            for (i64 k = 0; k < (i64)s.nresults; k++) {
                h = wasmmix(h, wasmkey(s.results[k], g, first));
            }
        }
        h |= !h;
        i64 slot = (i64)(h>>1 & (u64)(cap-1));
        for (; keys[slot] && keys[slot]!=h; slot = (slot+1) & (cap-1)) {}
        b32 seen = keys[slot] != 0;
        at[slot]   = seen ? at[slot] : (i32)g;
        keys[slot] = h;
        for (i64 k = 0; k < n; k++) {
            i32 is = seen ? first[at[slot]+k] : (i32)(g+k);
            first[g+k] = is;
            last[g+k]  = (i32)(g+k);
            if (seen) {
                v->alike[last[is]] = (i32)(g+k);
                last[is]           = (i32)(g+k);
            }
        }
        g += n;
    }
}

// Find which locals the function may have set, as it has no other word of
// where each begins: its parameters, and those that an instruction before
// where it stopped sets, or one in a loop around that.
static void wasmsets(WasmView *v, swashm_DebugFunc *f)
{
    i64 depth = 0;
    i64 loop  = 0;  // the depth of the outermost one it is in, or 0
    i64 end   = (i64)f->body + (i64)f->size;
    for (iz i = 0; i < v->vars.len; i++) {
        v->vars[i].set = i<f->nparams || f->funcidx<0;
    }
    for (i64 at = (i64)f->start; f->funcidx>=0 && at>=0;) {
        at = (i64)swashm_debugsite(v->module, (swashm_Size)at);
        if (at<0 || at>=end || (at>=v->pc && !loop)) {
            return;
        }
        DwCur c = {v->wasm, (iz)at++};
        switch (dwint(&c, 1)) {
        case 0x03:              // loop
            depth++;
            loop = loop ? loop : depth;
            break;
        case 0x02:              // block
        case 0x04:              // if
        case 0x06:              // try
        case 0x1f:              // try_table
            depth++;
            break;
        case 0x0b:              // end
        case 0x18:              // delegate
            loop = loop==depth ? 0 : loop;
            depth--;
            break;
        case 0x21:              // local.set
        case 0x22:              // local.tee
            u64 i = dwuleb(&c);
            if (i < (u64)v->vars.len) {
                v->vars[(iz)i].set = 1;
            }
        }
    }
}

// Begin to look at a call. For most modules, 1 MiB of each arena is plenty:
// for more types than there is room for, they go without names.
static void wasmview(WasmView *v, Arena *a, Arena scratch)
{
    v->work = WASM_WORK;
    v->vars.len  = v->nvals<DW_VARS ? v->nvals : (iz)DW_VARS;
    v->vars.data = alloc<WasmVar>(a, v->vars.len);
    v->cached    = alloc<u64>(a, WASM_CACHED);
    v->cachedat  = alloc<i32>(a, WASM_CACHED);

    // The locals' names
    v->names = wasmnames(v->wasm, &v->work);
    DwCur c  = {v->names.locals};
    for (u64 n = dwuleb(&c); n && !c.bad && v->work>=0; n--) {
        if (dwuleb(&c) != (u64)v->func) {
            wasmpast(&c, &v->work);
            continue;
        }
        for (u64 k = dwuleb(&c); k && !c.bad && v->work>=0; k--) {
            u64 i = 0;
            Str s = wasmnext(&c, &i, &v->work);
            if (s.len && s.len<=DW_VALUE && i<(u64)v->vars.len && fits(a, 4<<10)) {
                WasmVar *x = &v->vars[(iz)i];
                x->name  = mbtname(a, s);
                x->own   = x->name[0] != '*';
                v->named = 1;
            }
        }
        break;
    }

    // The types they are declared with: parameters', then the others'
    swashm_DebugFunc f    = swashm_debugfunc(v->module, v->func);
    swashm_Signature sig  = swashm_modulesig(v->module, f.typeidx);
    Str              body = f.funcidx<0 ? Str{} : cuthead(v->wasm, (iz)f.body);
    iz               at   = 0;
    for (iz i = 0; i < v->vars.len; i++) {
        v->vars[i].own |= !v->named;
        v->vars[i].type = -1;
    }
    wasmsets(v, &f);
    for (; at<v->vars.len && at<sig.nparams; at++) {
        v->vars[at].type = wasmindex(sig.params[at]);
    }
    c = {body};
    for (u64 n = dwuleb(&c); n && !c.bad && at<v->vars.len; n--) {
        u64 count = dwuleb(&c);
        u64 code  = dwint(&c, 1);
        i64 type  = code==0x63 || code==0x64 ? dwsleb(&c) : -1;  // (ref null? $t)
        for (; count && at<v->vars.len; count--) {
            v->vars[at++].type = type<0 ? -1 : type;
        }
    }

    // The types' names
    iz n = 0;
    for (; swashm_moduletype(v->module, (swashm_Size)n).kind; n++) {}
    if (n>0x7fffffff/128 || !fits(a, 12*n+(256<<10)) || !fits(&scratch, 80*n+(64<<10))) {
        v->work = WASM_LOOK;
        return;
    }
    v->ntypes  = n;
    v->typeat  = alloc<i32>(a, n);
    v->fieldat = alloc<i32>(a, n);
    v->alike   = alloc<i32>(a, n);
    c = {v->names.types};
    for (u64 k = dwuleb(&c); k && !c.bad && v->work>=0; k--) {
        iz  was = c.at;
        u64 i   = 0;
        Str s   = wasmnext(&c, &i, &v->work);
        if (s.len && i<(u64)n) {
            v->typeat[i] = (i32)was;
        }
    }
    c = {v->names.fields};
    for (u64 k = dwuleb(&c); k && !c.bad && v->work>=0; k--) {
        u64 i   = dwuleb(&c);
        iz  was = c.at;
        wasmpast(&c, &v->work);
        if (i < (u64)n) {
            v->fieldat[i] = (i32)was;
        }
    }
    wasmalike(v, scratch);
    v->work = WASM_LOOK;
}


// Objects

struct WasmObj {
    swashm_Val v    = {};
    i32        pack = 0;   // SWASHM_I8 or SWASHM_I16, as it is in an object
    b32        text = 0;   // it is a character, of text
    i64        type = -1;  // the module's type of where it is, or -1
    Str        why  = {};  // there is none
};

static WasmObj wasmnone(Str why)
{
    WasmObj r = {};
    r.why = why;
    return r;
}

// The first of the module's types that a store's is, or -1.
static i64 wasmtypeat(WasmView *v, swashm_Type t)
{
    if (!(t & SWASHM_CONCRETE)) {
        return -1;
    }
    iz slot = (iz)(t>>32 & (WASM_CACHED-1));
    if (v->cached[slot] != t) {
        if (v->work < 0) {
            return -1;
        }
        i64 i = (i64)swashm_moduletypeof(v->inst, t);
        v->work          -= 1 + (i<0 ? v->ntypes : i)/8;
        v->cached[slot]   = t;
        v->cachedat[slot] = (i32)i;
    }
    return v->cachedat[slot];
}

static b32 wasmisfunc(WasmView *v, swashm_Type t)
{
    i64 i = wasmtypeat(v, t);
    return (t&0xff)==SWASHM_FUNCREF || (t&0xff)==SWASHM_NULLFUNCREF ||
           (i>=0 && swashm_moduletype(v->module, (swashm_Size)i).kind==SWASHM_DEF_FUNC);
}

// What it refers to on the GC heap: of kind -1 if it isn't such a
// reference.
static swashm_GcInfo wasmobject(WasmView *v, WasmObj *o)
{
    swashm_GcInfo r = {};
    swashm_Type   t = o->v.type;
    r.kind = -1;
    if (o->why.len) {
        return r;
    }
    switch (t & 0xff) {
    case SWASHM_ANYREF:
    case SWASHM_EQREF:
    case SWASHM_I31REF:
    case SWASHM_STRUCTREF:
    case SWASHM_ARRAYREF:
    case SWASHM_NULLREF:
        return swashm_gcinfo(v->store, o->v.as.ref);
    }
    return wasmtypeat(v, t)>=0 && !wasmisfunc(v, t) ? swashm_gcinfo(v->store, o->v.as.ref) : r;
}

// Its place says that it holds something, but it doesn't yet.
static b32 wasmunset(WasmObj *o)
{
    u32 t = o->v.type & 0xff;
    return o->v.type&SWASHM_NONNULL && !o->v.as.ref && t!=SWASHM_I32 && t!=SWASHM_I64 &&
           t!=SWASHM_F32 && t!=SWASHM_F64 && t!=SWASHM_V128;
}

// What the module calls the type of an object, or of the place of one.
struct WasmType {
    i64 at;      // its index, or -1
    b32 sure;    // it is just that one, not another that is the same
    Str name;    // null if it has none; of several, all of them
    Str ctor;    // the constructor of MoonBit's that made it
    b32 lib;     // it is of MoonBit's library
};

static WasmType wasmwhat(WasmView *v, Arena *a, WasmObj *o, swashm_Type t)
{
    WasmType r    = {};
    u64      any  = SWASHM_NONNULL;
    b32      just = o->type>=0 && (t|any)==(o->v.type|any);
    r.at   = just ? o->type : wasmtypeat(v, t);
    r.sure = just || (r.at>=0 && r.at<v->ntypes && !v->alike[r.at]);
    if (r.at<0 || r.at>=v->ntypes) {
        return r;
    }
    Str names[WASM_ALIKE] = {};
    i32 n     = 0;
    b32 many  = 0;
    b32 ctors = 1;
    for (i64 i = r.at; v->work>=0;) {
        Arena t    = *a;
        DwCur c    = {v->names.types, v->typeat[i]};
        u64   is   = 0;
        i64   free = WASM_WORK;
        Str   raw  = c.at ? wasmnext(&c, &is, &free) : Str{};
        raw = takehead(raw, raw.len<1000 ? raw.len : 1000);
        Str   name = utf8head(mbtname(&t, raw), DW_VALUE);
        iz    sep  = startswith(raw, "_M0D") ? find(name, "::") : -1;
        Str   ctor = sep<0 ? Str{} : cuthead(name, sep+2);
        b32   seen = !name.len;
        for (i32 k = 0; k < n; k++) {
            seen |= names[k] == name;
        }
        ctors &= !raw.len || (ctor.len && (!r.ctor.len || r.ctor==ctor));
        r.lib  = (startswith(raw, "_M0TPB") || startswith(raw, "_M0TPC")) && (!n || r.lib);
        many  |= !seen && n==WASM_ALIKE;  // no use, then
        b32 keep = !seen && n<WASM_ALIKE;
        if (keep || (ctor.len && !r.ctor.len)) {
            u8 *to = allocbytes(a, name.len);  // where it is, or just before
            __builtin_memmove(to, name.data, (uz)name.len);
            name.data = to;
            r.ctor = r.ctor.len || sep<0 ? r.ctor : cuthead(name, sep+2);
        }
        if (keep) {
            names[n++] = name;
        }
        v->work -= 8 + raw.len;
        if (r.sure || !v->alike[i]) {
            break;
        }
        i = v->alike[i];
    }
    r.ctor = ctors ? r.ctor : Str{};
    r.lib  = r.lib && n==1;
    r.name = names[0];
    if (many && o->type>=0) {  // what it is declared as says as much
        DwCur c  = {v->names.types, v->typeat[o->type]};
        u64   is = 0;
        r.name = c.at ? wasmnext(&c, &is, &v->work) : Str{};
        r.name = mbtname(a, takehead(r.name, r.name.len<1000 ? r.name.len : 1000));
        r.name = utf8head(r.name, DW_VALUE);
    } else if (n > 1) {
        Buf b(a, 256);
        for (i32 k = 0; k < n; k++) {
            print(&b, !k ? Str{} : k==n-1 && !many ? Str(" or ") : Str(", "));
            print(&b, names[k]);
        }
        print(&b, many ? Str(", ...") : Str{});
        r.name = finish(&b);
    }
    return r;
}

static Str wasmtypename(WasmView *v, Arena *a, WasmObj *o, swashm_Type t)
{
    switch (t & 0xff) {
    case SWASHM_I32:           return "i32";
    case SWASHM_I64:           return "i64";
    case SWASHM_F32:           return "f32";
    case SWASHM_F64:           return "f64";
    case SWASHM_V128:          return "v128";
    case SWASHM_I8:            return "i8";
    case SWASHM_I16:           return "i16";
    case SWASHM_FUNCREF:       return "funcref";
    case SWASHM_EXTERNREF:     return "externref";
    case SWASHM_EXNREF:        return "exnref";
    case SWASHM_NULLFUNCREF:   return "nullfuncref";
    case SWASHM_NULLEXTERNREF: return "nullexternref";
    case SWASHM_NULLEXNREF:    return "nullexnref";
    case SWASHM_ANYREF:        return "anyref";
    case SWASHM_EQREF:         return "eqref";
    case SWASHM_I31REF:        return "i31ref";
    case SWASHM_STRUCTREF:     return "structref";
    case SWASHM_ARRAYREF:      return "arrayref";
    case SWASHM_NULLREF:       return "nullref";
    }
    WasmType is = wasmwhat(v, a, o, t);
    if (is.name.len || is.at<0) {
        return is.name;
    }
    Buf b(a, 32);
    print(&b, "type ");
    print(&b, is.at);
    return finish(&b);
}

// A struct's field, or an array's element.
static WasmObj wasmmember(WasmView *v, WasmType *is, swashm_GcInfo g, u64 word, i64 i)
{
    WasmObj     r = {};
    b32         array = g.kind == SWASHM_GC_ARRAY;
    swashm_Size k     = array ? 0 : (swashm_Size)i;
    r.v    = swashm_gcget(v->store, word, (swashm_Size)i);
    r.pack = (i32)swashm_typefield(v->store, g.type, k).type;
    r.pack = r.pack==SWASHM_I8 || r.pack==SWASHM_I16 ? r.pack : 0;
    r.type = is->sure ? wasmindex(swashm_modulefield(v->module, (swashm_Size)is->at, k).type) : -1;
    r.why  = r.v.type ? Str{} : Str("it can't be read");
    return r;
}

// Where the names of a type's fields are, if it has some.
static DwCur wasmfields(WasmView *v, WasmType *is)
{
    b32 some = is->sure && is->at<v->ntypes && v->fieldat && v->fieldat[is->at];
    return some ? DwCur{v->names.fields, v->fieldat[is->at]} : DwCur{};
}

static Str wasmfield(WasmView *v, WasmType *is, i64 i)  // its name, or null
{
    DwCur c = wasmfields(v, is);
    Str   r = c.at ? wasmname(c, (u64)i, &v->work) : Str{};
    return r.len<=DW_VALUE ? r : Str{};
}

static i64 wasmfieldof(WasmView *v, WasmType *is, Str name)  // -1 if none is
{
    DwCur c = wasmfields(v, is);
    i64   r = -1;
    for (u64 n = c.at ? dwuleb(&c) : 0; n && r<0 && !c.bad && v->work>=0; n--) {
        u64 i = 0;
        r = wasmnext(&c, &i, &v->work)==name && i<=0x7fffffff ? (i64)i : -1;
    }
    return r;
}

// The elements that an object has: an array's, or those of a list of
// MoonBit's, which is a struct of an array and how many of it there are
// (Array, StringBuilder), or where they begin and end (the views).
struct WasmPart {
    b32           ok;
    b32           text;   // its elements are characters
    WasmType      is;     // the array's
    swashm_GcInfo array;
    u64           word;
    i64           beg;
    i64           end;
};

static b32 wasmtextual(Str name)  // a type with such a name is of characters
{
    b32 r = 0;
    for (iz i = 0; i < name.len; i++) {
        Str at = cuthead(name, i);
        r |= (at.len>=6 && equalfold(takehead(at, 6), "string")) ||
             (at.len>=4 && equalfold(takehead(at, 4), "char"));
    }
    return r;
}

static WasmPart wasmpart(WasmView *v, Arena *a, WasmObj *o, swashm_GcInfo g, WasmType *is)
{
    WasmPart r    = {};
    b32      view = is->lib && g.len==3 && endswith(is->name, "View");
    b32      list = is->lib && g.len==2 && (is->name=="Array" || is->name=="StringBuilder");
    if (g.kind == SWASHM_GC_ARRAY) {
        r = {1, wasmtextual(is->name), *is, g, o->v.as.ref, 0, (i64)g.len};
    } else if (g.kind==SWASHM_GC_STRUCT && (view || list)) {
        u64     w    = o->v.as.ref;
        WasmObj of   = wasmmember(v, is, g, w, 0);
        WasmObj beg  = wasmmember(v, is, g, w, 1);
        WasmObj end  = wasmmember(v, is, g, w, 2-list);
        r.array = wasmobject(v, &of);
        r.is    = wasmwhat(v, a, &of, r.array.type);
        r.text  = wasmtextual(is->name) || wasmtextual(r.is.name);
        r.word  = of.v.as.ref;
        r.beg   = view ? beg.v.as.i32 : 0;
        r.end   = end.v.as.i32;
        r.ok    = r.array.kind==SWASHM_GC_ARRAY && beg.v.type==SWASHM_I32 &&
                  end.v.type==SWASHM_I32 && r.beg>=0 && r.beg<=r.end &&
                  r.end<=(i64)r.array.len;
    }
    return r;
}


// Their text

static void wasmvalue(WasmView *v, Arena a, Buf *b, WasmObj *o, i32 deep = 0);

// UTF-16, as much of it as may be shown.
static Str wasmtext(Arena *a, u8 *data, i64 n, i64 most)
{
    n = n<most ? n : most;
    Buf b(a, 4*(iz)n+16);
    for (i64 i = 0; i < n; i++) {
        u8  tmp[4];
        i32 hi   = data[2*i] | data[2*i+1]<<8;
        i32 lo   = i+1<n ? data[2*i+2] | data[2*i+3]<<8 : 0;
        b32 pair = hi>=0xd800 && hi<0xdc00 && lo>=0xdc00 && lo<0xe000;
        i32 c    = pair ? 0x10000 + ((hi-0xd800)<<10) + (lo-0xdc00) : hi;
        print(&b, {tmp, utf8encode(tmp, c)});
        i += pair;
    }
    return finish(&b);
}

static void wasmelements(WasmView *v, Arena a, Buf *b, WasmPart *p, i32 deep)
{
    iz               most = v->most ? v->most : (iz)DW_STRING;
    i64              n    = p->end - p->beg;
    i32              each = (i32)swashm_typefield(v->store, p->array.type, 0).type;
    swashm_ArrayView w    = swashm_arrayview(v->store, p->word);
    u8              *data = w.data ? (u8 *)w.data + p->beg*w.size : 0;
    if (each==SWASHM_I8 && data && (p->text || (n && dwreads({data, (iz)n})))) {
        dwquote(b, {data, (iz)n}, most, 1);
        return;
    } else if (each==SWASHM_I16 && data && p->text && fits(&a, 4*(n<most ? (iz)n : most)+64)) {
        dwquote(b, wasmtext(&a, data, n, most), most, n<=most);
        return;
    }
    putbyte(b, '{');
    for (i64 i = 0; i < n; i++) {
        print(b, i ? Str(", ") : Str{});
        if (b->len>(v->most ? v->most : (iz)DW_VALUE) || i==(v->most ? 1000 : 16)) {
            print(b, "...");
            break;
        }
        WasmObj e = wasmmember(v, &p->is, p->array, p->word, p->beg+i);
        wasmvalue(v, a, b, &e, deep+1);
    }
    putbyte(b, '}');
}

static void wasmvalue(WasmView *v, Arena a, Buf *b, WasmObj *o, i32 deep)
{
    iz most = v->most ? v->most : (iz)DW_VALUE;
    if (o->why.len) {
        print(b, o->why);
        return;
    } else if (deep>(v->most ? 8 : 3) || b->len>most || !fits(&a, 32<<10)) {
        print(b, "...");
        return;
    }
    switch (o->v.type & 0xff) {
    case SWASHM_I32: {
        i32 u = o->v.as.i32;
        u8  raw[4];
        print(b, o->pack ? (i64)(u32)u : (i64)u);
        if (o->text && u>=0x20 && u!=0x7f && (u<0x7f || o->pack==SWASHM_I16) &&
                (u<0xd800 || u>0xdfff)) {
            print(b, " '");
            print(b, Str{raw, utf8encode(raw, u)});
            putbyte(b, '\'');
        }
        return;
    }
    case SWASHM_I64:
        print(b, (i64)o->v.as.i64);
        return;
    case SWASHM_F32: {
        f32 f;
        copybytes(&f, &o->v.as.f32, 4);
        dwfloat(b, (f64)f, 4);
        return;
    }
    case SWASHM_F64: {
        f64 f;
        copybytes(&f, &o->v.as.f64, 8);
        dwfloat(b, f, 8);
        return;
    }
    case SWASHM_V128:
        print(b, "0x");
        for (i32 i = 15; i >= 0; i--) {
            printhex(b, o->v.as.v128.bytes[i], 2);
        }
        return;
    }
    if (wasmisfunc(v, o->v.type)) {
        swashm_Str f = {};
        f = o->v.as.func ? swashm_funcinfo(o->v.as.func).name : f;
        Str name = {(u8 *)f.data, (iz)f.len};
        print(b, !o->v.as.func ? Str("null") : !name.len ? Str("a function") :
                 utf8head(mbtname(&a, takehead(name, name.len<1000 ? name.len : 1000)), DW_VALUE));
        return;
    }
    swashm_GcInfo g  = wasmobject(v, o);
    WasmType      is = wasmwhat(v, &a, o, g.type);
    WasmPart      p  = wasmpart(v, &a, o, g, &is);
    if (g.kind == SWASHM_GC_I31) {
        print(b, (i64)swashm_i31value(o->v.as.ref, 1));
        return;
    } else if (p.ok) {
        wasmelements(v, a, b, &p, deep);
        return;
    } else if (g.kind != SWASHM_GC_STRUCT) {
        print(b, o->v.as.ref ? Str("a reference of the host's") : Str("null"));
        return;
    }
    i64 i = is.ctor.len && g.len;  // past which constructor it is
    if (i) {
        print(b, utf8head(is.ctor, DW_VALUE));
        if (g.len == 1) {
            return;
        }
    }
    putbyte(b, i ? '(' : '{');
    for (i64 beg = i; i < (i64)g.len; i++) {
        print(b, i>beg ? Str(", ") : Str{});
        if (b->len>most || i==(v->most ? 1000 : 16)) {
            print(b, "...");
            break;
        }
        Str     name = wasmfield(v, &is, i);
        WasmObj e    = wasmmember(v, &is, g, o->v.as.ref, i);
        print(b, utf8head(name, DW_VALUE));
        print(b, name.len ? Str("=") : Str{});
        wasmvalue(v, a, b, &e, deep+1);
    }
    putbyte(b, is.ctor.len ? ')' : '}');
}


// Paths

// The local that a name alone is of, or -1: the last that may be set, else
// the last.
static iz wasmnamed(WasmView *v, Str name)
{
    iz r = -1;
    for (iz i = 0; i < v->vars.len; i++) {
        if (v->vars[i].name==name && (r<0 || v->vars[i].set || !v->vars[r].set)) {
            r = i;
        }
    }
    return r;
}

// The path of a local: its name, with a # and which of that name it is,
// counted from the last, if that alone is of another; or its number.
static Str wasmpathof(WasmView *v, Arena *a, iz i)
{
    Str name = v->vars[i].name;
    Buf b(a, name.len+24);
    if (dwisname(name)) {
        i64 nth = 1;
        for (iz k = i+1; k < v->vars.len; k++) {
            nth += v->vars[k].name == name;
        }
        print(&b, name);
        if (wasmnamed(v, name) != i) {
            putbyte(&b, '#');
            print(&b, nth);
        }
    } else {
        putbyte(&b, '$');
        print(&b, i);
    }
    return finish(&b);
}

static WasmObj wasmlocal(WasmView *v, Arena a, iz i)
{
    WasmObj r = {};
    r.v    = v->vals[i];
    r.type = i<v->vars.len ? v->vars[i].type : -1;
    if (i<v->vars.len && !v->vars[i].set) {
        r.why = "it isn't set yet";
        return r;
    }
    // One of MoonBit's that a function in this one may change is in an
    // object of its own
    swashm_GcInfo g  = wasmobject(v, &r);
    WasmType      is = wasmwhat(v, &a, &r, g.type);
    return is.lib && g.len==1 && is.name=="MutLocal" ? wasmmember(v, &is, g, r.v.as.ref, 0) : r;
}

// A global by its name, as the program has it or as the module does.
static WasmObj wasmglobal(WasmView *v, Arena a, Str name)
{
    WasmObj r = wasmnone("");
    DwCur   c = {v->names.globals};
    for (u64 n = dwuleb(&c); n && !c.bad && v->work>=0; n--) {
        Arena t = a;
        u64   i = 0;
        Str   s = wasmnext(&c, &i, &v->work);
        v->work -= startswith(s, "_M0") ? 4*s.len : 0;  // to have its own
        if (s.len<=1000 && i<=0x7fffffff && (s==name || mbtname(&t, s)==name)) {
            swashm_Global *g = swashm_globalof(v->inst, (i32)i);
            if (g) {
                r.v   = swashm_globalget(g);
                r.why = {};
                return r;
            }
        }
    }
    return r;
}

static WasmObj wasmpath(WasmView *v, Arena *a, DwPath *p)
{
    if (++p->deep>DW_DEEP || !fits(a, 64<<10)) {
        return wasmnone("it is too long");
    }
    WasmObj o    = {};
    Str     name = dwword(p);
    if (!name.len || digit(name[0])) {
        return wasmnone("it isn't a variable");
    } else if (name[0]=='$' && name.len>1 && digit(name[1])) {
        Int i = parseint(cuthead(name, 1));
        o = i.ok && i.val<v->nvals ? wasmlocal(v, *a, (iz)i.val)
                                   : wasmnone("there is no such local");
    } else {
        iz at = wasmnamed(v, name);
        if (dwpeek(p) == '#') {
            p->i++;
            Int k = parseint(dwword(p));
            i64 n = k.ok && k.val>0 ? k.val : I64MAX;
            at = v->vars.len - 1;
            for (; at>=0 && !(v->vars[at].name==name && !--n); at--) {}
        } else if (at < 0) {
            o = wasmglobal(v, *a, name);
        }
        o = at>=0 ? wasmlocal(v, *a, at) : o;
        if (at<0 && !o.v.type) {
            o = wasmnone(v->work<0 ? dwspent : dwbad(a, "there is no ", name, " here").why);
        }
    }
    for (;;) {
        u8  c     = dwpeek(p);
        b32 arrow = c=='-' && p->i+1<p->s.len && p->s[p->i+1]=='>';
        if (c!='.' && c!='[' && !arrow) {
            return o;
        }
        p->i += 1 + arrow;
        Str why = {};
        Str of  = {};
        i64 i   = 0;
        if (c == '[') {
            u8 next = dwpeek(p);
            if (digit(next)) {
                Int n = parseint(dwword(p));
                i   = n.ok ? n.val : 0;
                why = n.ok ? Str{} : Str("its index isn't a number");
            } else {
                WasmObj n = wasmpath(v, a, p);
                i   = n.v.type==SWASHM_I64 ? n.v.as.i64 : n.v.as.i32;
                why = n.why.len ? n.why : n.v.type==SWASHM_I32 || n.v.type==SWASHM_I64 ?
                      Str{} : Str("its index isn't a number");
            }
            if (dwpeek(p) != ']') {
                return o.why.len ? o : wasmnone(why.len ? why : Str("it lacks a ]"));
            }
            p->i++;
        } else {
            of = dwword(p);
        }
        if (o.why.len) {
            continue;
        }
        swashm_GcInfo g  = wasmobject(v, &o);
        WasmType      is = wasmwhat(v, a, &o, g.type);
        WasmPart      s  = wasmpart(v, a, &o, g, &is);
        if (g.kind == SWASHM_GC_NULL) {
            o = wasmnone(wasmunset(&o) ? Str("it isn't set yet") : Str("it is null"));
        } else if (c == '[') {
            o = why.len               ? wasmnone(why)                  :
                !s.ok                 ? wasmnone("it has no elements") :
                i<0 || i>=s.end-s.beg ? wasmnone("it is past the end") :
                                        wasmmember(v, &s.is, s.array, s.word, s.beg+i);
            o.text = !o.why.len && s.text;
        } else if (g.kind != SWASHM_GC_STRUCT) {
            o = wasmnone("it has no members");
        } else {
            Int n = of.len && digit(of[0]) ? parseint(of) : Int{};
            i = n.ok ? n.val : of.len ? wasmfieldof(v, &is, of) : -1;
            o = i>=0 && i<(i64)g.len ? wasmmember(v, &is, g, o.v.as.ref, i) :
                                       wasmnone(dwbad(a, "it has no ", of, {}).why);
        }
    }
}

static WasmObj wasmfind(WasmView *v, Arena *a, Str path)
{
    DwPath  p = {};
    p.s = path;
    WasmObj r    = wasmpath(v, a, &p);
    b32     rest = dwpeek(&p) != 0;
    return v->work<0  ? wasmnone(dwspent) :
           !r.why.len && rest ? wasmnone("there is more after it than it can have") : r;
}


// Listings, as dwarfvars.cpp's

static void wasmlistat(WasmView *v, DwListing *l, Arena scratch, Str name, Str path,
                       WasmObj *o, i32 depth);

static iz wasmopen(DwListing *l, Str path)  // rows of it to show, 0 if it isn't open
{
    iz r = 0;
    for (iz i = 0; i < l->open.len; i++) {
        r = l->open[i].path==path ? (l->open[i].most>0 ? l->open[i].most : (iz)DW_LEVEL) : r;
    }
    return r;
}

static void wasmlistin(WasmView *v, DwListing *l, Arena scratch, Str path, WasmObj *o,
                       i32 depth, iz most)
{
    Arena         t  = scratch;
    swashm_GcInfo g  = wasmobject(v, o);
    WasmType      is = wasmwhat(v, &t, o, g.type);
    WasmPart      p  = wasmpart(v, &t, o, g, &is);
    i64           n  = p.ok ? p.end-p.beg : (i64)g.len;
    for (i64 i = 0; i<n && i<most && !dwfull(l); i++) {
        Str     name = p.ok ? Str{} : wasmfield(v, &is, i);
        WasmObj e    = p.ok ? wasmmember(v, &p.is, p.array, p.word, p.beg+i)
                            : wasmmember(v, &is, g, o->v.as.ref, i);
        Buf     b(l->perm, path.len+name.len+24);
        e.text = p.ok && p.text;
        print(&b, path);
        putbyte(&b, p.ok ? '[' : '.');
        if (dwisname(name)) {
            print(&b, name);
        } else {
            print(&b, i);
        }
        print(&b, p.ok ? Str("]") : Str{});
        Str at = finish(&b);
        wasmlistat(v, l, t, name.len ? name : cuthead(at, path.len + !p.ok), at, &e, depth);
    }
    if (n>most && !dwfull(l)) {
        dwlistmore(l, path, depth);
    }
}

static void wasmlistat(WasmView *v, DwListing *l, Arena scratch, Str name, Str path,
                       WasmObj *o, i32 depth)
{
    if ((dwfull(l) && l->rows.len) || depth>DW_DEEP || !fits(&scratch, 64<<10)) {
        return;  // the first is there to say so
    }
    Arena t = scratch;
    DwRow r = {};
    r.depth = depth;
    r.name  = clone(l->perm, utf8head(name, DW_VALUE));
    r.path  = path;
    if (o->why.len) {
        r.why = clone(l->perm, o->why);
    } else {
        swashm_GcInfo g  = wasmobject(v, o);
        swashm_Type   is = o->pack ? (swashm_Type)o->pack : g.type ? g.type : o->v.type;
        r.type = clone(l->perm, utf8head(wasmtypename(v, &t, o, is), DW_VALUE));
        r.kids = (g.kind==SWASHM_GC_STRUCT || g.kind==SWASHM_GC_ARRAY) && g.len;
        if (wasmunset(o)) {
            r.why = "it isn't set yet";
        } else {
            Buf b(l->perm, 64);
            wasmvalue(v, t, &b, o);
            r.value = finish(&b);
        }
    }
    if (v->work < 0) {  // some names weren't looked for
        r.type = r.value = {};
        r.why  = dwspent;
        r.kids = 0;
    }
    iz most = r.kids ? wasmopen(l, path) : 0;
    r.open    = most > 0;
    l->rows   = push(l->perm, l->rows, r);
    l->bytes += r.name.len + r.path.len + r.type.len + r.value.len + r.why.len;
    if (r.open) {
        wasmlistin(v, l, scratch, path, o, depth+1, most);
    }
}

// The call's locals: those of the program by their names, as they are set,
// and in one more row, whose path is $, the others.
static Slice<DwRow> wasmlistvars(WasmView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwListing l = {};
    l.work = &v->work;
    l.perm = perm;
    l.open = open;
    iz  most   = wasmopen(&l, "$");
    i64 others = 0;
    for (iz i = 0; i < v->vars.len; i++) {
        v->vars[i].own &= v->vars[i].set;
        others += !v->vars[i].own;
    }
    for (i32 pass = 0; pass<2 && !dwfull(&l); pass++) {
        if (pass && others) {
            DwRow r = {};
            Buf   b(perm, 24);
            print(&b, others);
            r.name  = "other locals";
            r.path  = "$";
            r.value = finish(&b);
            r.kids  = 1;
            r.open  = most > 0;
            l.rows  = push(perm, l.rows, r);
        }
        i64 n = 0;
        for (iz i = 0; i<v->vars.len && !dwfull(&l) && (!pass || n<most); i++) {
            if (v->vars[i].own == !pass) {
                Str     path = wasmpathof(v, perm, i);
                WasmObj o    = wasmlocal(v, scratch, i);
                Str     name = v->vars[i].name;
                wasmlistat(v, &l, scratch, name.len ? name : path, path, &o, pass);
                n++;
            }
        }
        if (pass && most && others>most && !dwfull(&l)) {
            dwlistmore(&l, "$", 1);
        }
    }
    if (dwfull(&l) || v->nvals>v->vars.len) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

// Whether a global with a name is the program's own: not the compiler's,
// or of a library.
static b32 wasmowned(Str name)
{
    return startswith(name, "_M0")
        ? startswith(name, "_M0FP") && !startswith(name, "_M0FPB") && !startswith(name, "_M0FPC")
        : name.len && !startswith(name, "moonbit.") && !startswith(name, "~lib/");
}

// The module's globals that have names, the program's own. The path of one
// is its name, but where that is a local's, or an earlier one's: then the
// name that the module has, or else none.
static Slice<DwRow> wasmlistglobals(WasmView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwListing l = {};
    l.work = &v->work;
    l.perm = perm;
    l.open = open;
    Map<u64> *first = 0;  // of each name: which global it is to, and one
    for (i32 pass = 0; pass < 2; pass++) {
        DwCur c = {v->names.globals};
        for (u64 n = dwuleb(&c); n && !c.bad && v->work>=0 && !dwfull(&l); n--) {
            Arena t = scratch;
            u64   i = 0;
            Str   s = wasmnext(&c, &i, &v->work);
            if (!s.len || s.len>1000 || i>0x7fffffff || (pass && !wasmowned(s))) {
                continue;
            } else if (!fits(&scratch, 128<<10)) {
                break;
            }
            v->work -= startswith(s, "_M0") ? 4*s.len : 0;
            if (!pass) {
                Str name = mbtname(&scratch, s);
                for (i32 k = 0; k < 2; k++) {
                    u64 *at = upsert(&first, k ? s : name, &scratch);
                    *at = *at ? *at : i+1;
                }
                continue;
            }
            Str            name = mbtname(&t, s);
            Str            path = {};
            swashm_Global *g    = v->inst ? swashm_globalof(v->inst, (i32)i) : 0;
            for (i32 k = 0; k<2 && !path.len; k++) {
                Str  is = k ? s : name;
                u64 *at = upsert(&first, is, (Arena *)0);
                path = dwisname(is) && at && *at==i+1 && wasmnamed(v, is)<0 ? is : Str{};
            }
            if (g) {
                WasmObj o = {};
                o.v = swashm_globalget(g);
                wasmlistat(v, &l, t, name, path.len ? clone(perm, path) : Str{}, &o, 0);
            }
        }
    }
    if (dwfull(&l)) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

// What a path is to, for a watch.
static Slice<DwRow> wasmlistpath(WasmView *v, Arena *perm, Arena scratch, Str path,
                                 Slice<DwOpen> open)
{
    DwListing l = {};
    l.work = &v->work;
    l.perm = perm;
    l.open = open;
    WasmObj o = wasmfind(v, &scratch, path);
    wasmlistat(v, &l, scratch, path, path, &o, 0);
    if (dwfull(&l) && l.rows.len>1) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}
