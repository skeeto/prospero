// Source lines of a WebAssembly module's code
//
// Which line of which file each instruction comes from, by the module's
// DWARF line tables (.debug_line, versions 2 to 5, as clang, emcc, rustc,
// TinyGo and Zig write them), or by its source map (version 3: MoonBit,
// AssemblyScript, emcc -gsource-map). Both name code by where it is:
// DWARF counts bytes from the code section's payload, and source maps
// from the start of the module's file, as Swashm's backtraces do, and
// everything here.
//
// Free of os_*, so the unit tests and the fuzzer include it. What it
// reads comes with a module, so it may hold anything: every count and
// offset is checked, and every allocation too, so too much of it, or too
// small an arena, is a reason (LineInfo.err), never an exit. The work is
// bounded as well (LINE_WORK), as small tables can name long paths over
// and over.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    LINE_ROWMAX  = (iz)2 << 20,   // rows read
    LINE_PATHMAX = 4096,          // a path's bytes, with its folder's
    LINE_MAPMAX  = (iz)16 << 20,  // a source map's bytes
    LINE_WORK    = (iz)1 << 25,   // bytes handled other than once each
};

static Str linetoobig = "its line info is too large";
static Str linedamage = "its line info is damaged";

enum : u32 {
    LINE_STMT     = 1<<0,  // a statement begins here
    LINE_PROLOGUE = 1<<1,  // its function's prologue ends here
    LINE_END      = 1<<2,  // one past a function's code: no line from here
};

// From byte at of the module's file up to the next row, the code is
// line's, of file.
struct LineRow {
    u32 at;
    i32 line;        // from 1, 0 for none
    i32 file;        // in LineInfo.files, -1 for none
    u32 col   : 24;  // from 1, 0 for none
    u32 flags : 8;
};
static_assert(sizeof(LineRow) == 16);

struct LineFile {
    Str path;  // normalized (normpath), and absolute if known to be
    b32 own;   // the plugin's: not one of a toolchain's
};

// A function's entry in the code section: from its size field up to one
// past its last instruction.
struct LineFunc {
    u32 beg;
    u32 end;
};

// A line table's files, as the units whose code it has number them.
struct LineTable {
    u64 off;    // in .debug_line
    iz  first;  // of its files, in LineInfo.names
    iz  count;
};

struct LineInfo {
    Slice<LineRow>   rows;    // by offset
    Slice<LineFile>  files;
    Slice<LineFunc>  funcs;   // as given
    Slice<LineTable> tables;  // by offset, none by a map
    Slice<i32>       names;   // places in files, -1 for none
    b32              map;     // by a source map, which marks no prologues
    b32              cut;     // some of the lines have no place (dbgplaces)
    Str              err;     // why there are no rows
};

struct LineInput {
    // The module's custom sections (linesection), null for those it hasn't
    Str info, abbrev, line, str, linestr, stroff;  // .debug_*
    Str addr, ranges, rnglists, loc, loclists;     // for dwarfvars.cpp
    b32 apart;  // they are in another file (external_debug_info)
    Str url;    // where its source map is (sourceMappingURL)
    // Its source map, for one without line tables, and the map's folder
    Str map;
    Str mapdir;
    // Its code section's payload in its file, and its functions
    iz              code;
    iz              codelen;
    Slice<LineFunc> funcs;
};


// Bytes

// A little-endian reader: past its end it reads zeroes, and sets bad.
struct DwCur {
    Str b   = {};
    iz  at  = 0;
    b32 bad = 0;
};

static Str dwbytes(DwCur *c, u64 n)
{
    if (c->bad || c->at<0 || c->at>c->b.len || n>(u64)(c->b.len-c->at)) {
        c->bad = 1;
        return {};
    }
    Str r = {c->b.data+c->at, (iz)n};
    c->at += r.len;
    return r;
}

static u64 dwint(DwCur *c, i32 n)  // of n bytes, 8 at most
{
    Str s = dwbytes(c, (u64)n);
    u64 v = 0;
    for (iz i = 0; i < s.len; i++) {
        v |= (u64)s[i] << (8*i);
    }
    return v;
}

static u64 dwuleb(DwCur *c)  // bits past 64 are lost
{
    u64 v = 0;
    for (i32 shift = 0;;) {
        u64 b = dwint(c, 1);
        v |= shift<64 ? (b & 0x7f)<<shift : 0;
        if (!(b & 0x80)) {
            return v;
        }
        shift += shift<64 ? 7 : 0;
    }
}

static i64 dwsleb(DwCur *c)
{
    u64 v = 0;
    for (i32 shift = 0;;) {
        u64 b = dwint(c, 1);
        v |= shift<64 ? (b & 0x7f)<<shift : 0;
        shift += shift<64 ? 7 : 0;
        if (!(b & 0x80)) {
            return (i64)(shift<64 && b&0x40 ? v | -((u64)1<<shift) : v);
        }
    }
}

// Up to a NUL, and past it.
static Str dwstr(DwCur *c)
{
    iz n = 0;
    for (; !c->bad && c->at+n<c->b.len && c->b.data[c->at+n]; n++) {}
    Str r = dwbytes(c, (u64)n);
    dwint(c, 1);
    return r;
}

// The string at an offset in a section of them, or null. No more than
// LINE_PATHMAX bytes and one, since many may name one.
static Str dwstrat(Str section, u64 off)
{
    if (off >= (u64)section.len) {
        return {};
    }
    Str s = cuthead(section, (iz)off);
    iz  n = 0;
    for (; n<s.len && n<=LINE_PATHMAX && s.data[n]; n++) {}
    return takehead(s, n);
}


// A module's sections

// Take a custom section of the module's, if it's to do with lines.
static void linesection(LineInput *in, Str name, Str data)
{
    struct { Str name; Str *to; } is[] = {
        {".debug_info", &in->info}, {".debug_abbrev",      &in->abbrev},
        {".debug_line", &in->line}, {".debug_line_str",    &in->linestr},
        {".debug_str",  &in->str},  {".debug_str_offsets", &in->stroff},
        {".debug_addr", &in->addr}, {".debug_ranges",      &in->ranges},
        {".debug_loc",  &in->loc},  {".debug_rnglists",    &in->rnglists},
        {".debug_loclists", &in->loclists},
    };
    for (iz i = 0; i < countof(is); i++) {
        *is[i].to = name==is[i].name ? data : *is[i].to;
    }
    in->apart |= name == "external_debug_info";
    if (name == "sourceMappingURL") {
        DwCur c = {data};
        in->url = dwbytes(&c, dwuleb(&c));
    }
}

// Its code section, as a walk over the file finds it.
struct LineCode {
    iz  off;      // of its payload, 0 if there is none
    iz  len;
    iz  count;    // its functions
    iz  largest;  // the largest one's body, in bytes
    iz  custom;   // bytes of custom sections, but for "name" and "prospero"
    b32 ok;       // its sections and functions could be told apart
};

static LineCode linewalk(Str wasm)
{
    LineCode r = {};
    DwCur    c = {wasm, 8};
    while (c.at < wasm.len) {
        iz  beg  = c.at;
        u64 id   = dwint(&c, 1);
        u64 len  = dwuleb(&c);
        iz  off  = c.at;
        Str body = dwbytes(&c, len);
        if (!id) {
            DwCur s = {body};
            Str name = dwbytes(&s, dwuleb(&s));  // these two take more a byte
            r.custom += name=="name" || name=="prospero" ? 0 : c.at - beg;
        }
        if (c.bad) {
            return r;
        } else if (id!=10 || r.off) {
            continue;
        }
        r.off = off;
        r.len = body.len;
        DwCur f = {body};
        u64   n = dwuleb(&f);
        for (; n && !f.bad; n--) {
            iz size = dwbytes(&f, dwuleb(&f)).len;
            r.largest = size>r.largest ? size : r.largest;
            r.count  += !f.bad;
        }
        if (f.bad) {
            return r;
        }
    }
    r.ok = 1;
    return r;
}

// Its functions, in room for count of them.
static Slice<LineFunc> linefuncs(Arena *perm, Str wasm, LineCode code)
{
    Slice<LineFunc> r = {};
    r.data = alloc<LineFunc>(perm, code.count);
    r.cap  = code.count;
    DwCur c = {takehead(wasm, code.off+code.len), code.off};
    for (dwuleb(&c); r.len < r.cap;) {
        LineFunc f = {};
        f.beg = (u32)c.at;
        dwbytes(&c, dwuleb(&c));
        f.end = (u32)c.at;
        r.data[r.len++] = f;
    }
    return r;
}


// Reading

struct LineCtx {
    LineInput      *in    = {};
    Arena          *perm  = {};
    Slice<LineFile> files = {};
    Map<i32>       *paths = {};  // each file's place in files, and one
    Slice<LineRow>  rows  = {};  // room for all, in scratch
    Slice<LineTable> tables = {};
    Slice<i32>       names  = {};
    i64             work  = LINE_WORK;
    Str             err   = {};
    b32             bad   = 0;   // a table was damaged
};

static b32 lineroom(LineCtx *x, Arena *a, iz need)
{
    if (!x->err.len && !fits(a, need)) {
        x->err = linetoobig;
    }
    return !x->err.len;
}

// Pay for work that the input's length doesn't bound: 0 if it has come to
// too much.
static b32 linework(LineCtx *x, i64 cost)
{
    x->work -= cost;
    if (!x->err.len && x->work<0) {
        x->err = linetoobig;
    }
    return !x->err.len;
}

template<typename T>
static Slice<T> linepush(LineCtx *x, Arena *a, Slice<T> s, T v)
{
    iz grow = s.len<s.cap ? 0 : 2*s.cap+9;
    return lineroom(x, a, grow*(iz)sizeof(T)+(iz)alignof(T)) ? push(a, s, v) : s;
}

static void lineadd(LineCtx *x, LineRow row)
{
    if (x->rows.len == x->rows.cap) {
        x->err = linetoobig;
        return;
    }
    x->rows.data[x->rows.len++] = row;
}

// Whether a path begins as a URL does, "wasisdk://", with more than a
// drive's letter.
static b32 lineurl(Str p)
{
    iz i = 0;
    for (; i<p.len && (alnum(p[i]) || p[i]=='+' || p[i]=='-' || p[i]=='.'); i++) {}
    return i>1 && startswith(cuthead(p, i), "://");
}

// Whether a path needs no folder before it. AssemblyScript names its own
// library's sources "~lib/...".
static b32 lineabs(Str p)
{
    return p.len && (p[0]=='/' || p[0]=='\\' || isdrive(p) || startswith(p, "~lib/") ||
                     lineurl(p));
}

// Whether a path, normalized, is of Windows' form, whose names are the
// same in either case, as those in WSL are not.
static b32 linewin(Str p)
{
    return isdrive(p) || netpath(p, 1);
}

// Whether two normalized paths name one file, as far as they tell. A
// compiler has a folder as its shell spelled it, and a header as its
// #include did, so on Windows one file may go by several.
static b32 linesame(Str a, Str b)
{
    return linewin(a) ? equalfold(a, b) : a==b;
}

// A path normalized by its own form, whatever this runs on: Windows' if
// it begins with a drive, a '\' or a WSL share, or has a '\' and isn't
// absolute. One that is no file's path is as it is, and a relative one
// stays so.
static Str linepath(Arena *a, Str p)
{
    if (startswith(p, "file://")) {
        p = cuthead(p, 7);
        p = p.len>2 && isdrive(cuthead(p, 1)) ? cuthead(p, 1) : p;
    } else if (startswith(p, "~lib/") || lineurl(p)) {
        return p;
    }
    b32 abs = lineabs(p);
    b32 win = isdrive(p) || (p.len && p[0]!='/' && find(p, "\\")>=0) ||
              (startswith(p, "//") && !netpath(p, 1));
    Str r   = normpath(a, {}, p, win);
    return !abs && r.len && r[0]=='/' ? cuthead(r, 1) : r;
}

// Whether a path is in Go's cache of modules, wherever that is: each is in
// a folder with its version, as y@v1.2.3.
static b32 linegomod(Str path)
{
    for (iz at; (at = find(path, "@v")) >= 0;) {
        path = cuthead(path, at+2);
        iz n = 0;
        for (; n<path.len && path[n]>='0' && path[n]<='9'; n++) {}
        if (n && n<path.len && path[n]=='.') {
            return 1;
        }
    }
    return 0;
}

// Whether a source is the plugin's own, by its path alone, so that it is
// the same on every computer: not as the releases of Rust (or std's source
// installed beside it), Emscripten and wasi-sdk, Debian's packages of
// them, AssemblyScript and MoonBit name their libraries', nor among the
// headers of clang, a C++ library or a sysroot, TinyGo's included, nor in
// Go's cache of modules, whose folders have their versions.
static b32 lineown(Str path)
{
    static Str at[] = {
        "/rustc/", "/rust/deps/", "/cargo/registry/", "/emsdk/", "wasisdk://", "~lib/",
        "/usr/src/rustc-", "/usr/src/wasi-libc-", "/usr/src/llvm-toolchain-",
        "<Go ",  // as "<Go type>", which is no file but TinyGo's own code
    };
    static Str in[] = {
        "/rustlib/src/rust/library/", "/.moon/lib/core/", "/include/c++/", "/lib/clang/",
        "sysroot/include/", "/tinygo/wasi-libc-wasm", "/<Go ",
    };
    b32 own = !linegomod(path);
    for (iz i = 0; i < countof(at); i++) {
        own &= !startswith(path, at[i]);
    }
    for (iz i = 0; i < countof(in); i++) {
        own &= find(path, in[i]) < 0;
    }
    return own;
}

// The folder that Go or TinyGo is installed in, by the path of a file that
// a module of TinyGo's always has of each, or null. It may be any folder,
// as neither has a name of its own that every install keeps.
static Str linegoroot(Str path)
{
    static Str std[] = {
        "math/bits/bits.go", "sync/atomic/doc.go", "internal/byteorder/byteorder.go",
        "unicode/tables.go",
    };
    static Str tiny = "/src/runtime/";
    iz  at   = find(path, tiny);
    Str name = at>0 ? cuthead(path, at+tiny.len) : Str{};
    b32 wasm = startswith(name, "arch_tinygowasm") || startswith(name, "runtime_tinygowasm");
    if (wasm && find(name, "/")<0 && endswith(name, ".go")) {
        return takehead(path, at);
    }
    for (iz i = 0; i < countof(std); i++) {
        Str root = endswith(path, std[i]) ? cuttail(path, std[i].len) : Str{};
        if (root.len>5 && endswith(root, "/src/")) {
            return cuttail(root, 5);
        }
    }
    return {};
}

// Whether a file is under src or lib where Go or TinyGo is: but not in a
// folder of src with a dot, which none of their packages has, as a plugin
// in Go's old layout is in src/example.org where the two are one folder.
static b32 linegolib(Str path, Str *root, i32 n)
{
    for (i32 k = 0; k < n; k++) {
        b32 in   = path.len>root[k].len && linesame(takehead(path, root[k].len), root[k]);
        Str rest = in ? cuthead(path, root[k].len) : Str{};
        Cut c    = cut(cuthead(rest, rest.len<5 ? rest.len : 5), '/');
        b32 dot  = c.ok && find(c.head, ".")>=0;
        if (startswith(rest, "/lib/") || (startswith(rest, "/src/") && !dot)) {
            return 1;
        }
    }
    return 0;
}

// Tell the libraries of Go and TinyGo from the plugin's own sources, once
// all of its files are known, unless that would leave none: then it is
// among them itself.
static void linegolibs(Slice<LineFile> files)
{
    Str root[8];
    i32 n = 0;
    for (iz i = 0; i<files.len && n<countof(root); i++) {
        Str r   = linegoroot(files[i].path);
        b32 had = !r.len;
        for (i32 k = 0; k<n && !had; k++) {
            had = linesame(root[k], r);
        }
        if (!had) {
            root[n++] = r;
        }
    }
    b32 any = 0;
    for (iz i = 0; i<files.len && n && !any; i++) {
        any = files[i].own && !linegolib(files[i].path, root, n);
    }
    for (iz i = 0; i<files.len && any; i++) {
        files[i].own = files[i].own && !linegolib(files[i].path, root, n);
    }
}

// The file of a name in dir, in base: its place in files, added if new,
// or -1, as for one that names no file (".").
static i32 linefile(LineCtx *x, Arena scratch, Str base, Str dir, Str name)
{
    iz len = base.len + dir.len + name.len + 2;
    if (!linework(x, len+64) || !name.len || len>LINE_PATHMAX ||
            !lineroom(x, &scratch, 32*len+256)) {
        return -1;
    }
    Str p = name;
    p = lineabs(p) ? p : join(&scratch, dir, p);
    p = lineabs(p) ? p : join(&scratch, base, p);
    p = linepath(&scratch, p);
    if (!p.len) {
        return -1;
    }
    Str key = p;
    if (linewin(p)) {
        key = clone(&scratch, p);
        for (iz i = 0; i < key.len; i++) {
            key.data[i] = lowercase(key[i]);
        }
    }
    Map<i32> *m = x->paths;
    for (u64 h = hash(key); m && !(m->key==key); h <<= 2) {
        if (!linework(x, 8+p.len/16)) {
            return -1;  // names may be made to have one hash
        }
        m = m->child[h>>62];
    }
    i32 *place = m ? &m->val : 0;
    if (!place) {
        if (!lineroom(x, x->perm, 2*p.len+2*(iz)sizeof(Map<i32>)+16)) {
            return -1;
        }
        LineFile f = {};
        f.path = clone(x->perm, p);
        f.own  = lineown(p);
        key    = linewin(p) ? clone(x->perm, key) : f.path;
        place  = upsert(&x->paths, key, x->perm);
        *place = (i32)x->files.len;
        x->files = linepush(x, x->perm, x->files, f);
    }
    return *place;
}


// DWARF

enum : u64 {
    DW_FORM_addr      = 0x01, DW_FORM_block2   = 0x03, DW_FORM_block4   = 0x04,
    DW_FORM_data2     = 0x05, DW_FORM_data4    = 0x06, DW_FORM_data8    = 0x07,
    DW_FORM_string    = 0x08, DW_FORM_block    = 0x09, DW_FORM_block1   = 0x0a,
    DW_FORM_data1     = 0x0b, DW_FORM_flag     = 0x0c, DW_FORM_sdata    = 0x0d,
    DW_FORM_strp      = 0x0e, DW_FORM_udata    = 0x0f, DW_FORM_refaddr  = 0x10,
    DW_FORM_ref1      = 0x11, DW_FORM_ref2     = 0x12, DW_FORM_ref4     = 0x13,
    DW_FORM_ref8      = 0x14, DW_FORM_refudata = 0x15, DW_FORM_indirect = 0x16,
    DW_FORM_secoff    = 0x17, DW_FORM_exprloc  = 0x18, DW_FORM_present  = 0x19,
    DW_FORM_strx      = 0x1a, DW_FORM_addrx    = 0x1b, DW_FORM_data16   = 0x1e,
    DW_FORM_linestrp  = 0x1f, DW_FORM_refsig8  = 0x20, DW_FORM_implicit = 0x21,
    DW_FORM_loclistx  = 0x22, DW_FORM_rnglistx = 0x23, DW_FORM_strx1    = 0x25,
    DW_FORM_strx4     = 0x28, DW_FORM_addrx1   = 0x29, DW_FORM_addrx4   = 0x2c,
};

// A value as read: a string's place is left to dwtext, since most values
// read are only passed over.
struct DwVal {
    u64 form = 0;  // 0: none
    u64 u    = 0;  // a number, an address, an offset or an index
    Str s    = {}; // an inline string, or a block
};

// A value of a form, in a unit with addresses of asz bytes, whose
// references are asz bytes too in version 2.
static DwVal dwform(DwCur *c, u64 form, i64 implicit, i32 asz, i32 version)
{
    form = form==DW_FORM_indirect ? dwuleb(c) : form;
    DwVal v = {form};
    switch (form) {
    case DW_FORM_addr:     v.u = dwint(c, asz); break;
    case DW_FORM_ref1:
    case DW_FORM_data1:
    case DW_FORM_flag:     v.u = dwint(c, 1); break;
    case DW_FORM_ref2:
    case DW_FORM_data2:    v.u = dwint(c, 2); break;
    case DW_FORM_ref4:
    case DW_FORM_data4:
    case DW_FORM_secoff:
    case DW_FORM_strp:
    case DW_FORM_linestrp: v.u = dwint(c, 4); break;
    case DW_FORM_refaddr:  v.u = dwint(c, version<3 ? asz : 4); break;
    case DW_FORM_ref8:
    case DW_FORM_data8:
    case DW_FORM_refsig8:  v.u = dwint(c, 8); break;
    case DW_FORM_sdata:    v.u = (u64)dwsleb(c); break;
    case DW_FORM_udata:
    case DW_FORM_refudata:
    case DW_FORM_strx:
    case DW_FORM_addrx:
    case DW_FORM_loclistx:
    case DW_FORM_rnglistx: v.u = dwuleb(c); break;
    case DW_FORM_data16:   v.s = dwbytes(c, 16); break;
    case DW_FORM_block1:   v.s = dwbytes(c, dwint(c, 1)); break;
    case DW_FORM_block2:   v.s = dwbytes(c, dwint(c, 2)); break;
    case DW_FORM_block4:   v.s = dwbytes(c, dwint(c, 4)); break;
    case DW_FORM_block:
    case DW_FORM_exprloc:  v.s = dwbytes(c, dwuleb(c)); break;
    case DW_FORM_string:   v.s = dwstr(c); break;
    case DW_FORM_present:  v.u = 1; break;
    case DW_FORM_implicit: v.u = (u64)implicit; break;
    default:
        if (form>=DW_FORM_strx1 && form<=DW_FORM_strx4) {
            v.u = dwint(c, (i32)(form - DW_FORM_strx1) + 1);
        } else if (form>=DW_FORM_addrx1 && form<=DW_FORM_addrx4) {
            v.u = dwint(c, (i32)(form - DW_FORM_addrx1) + 1);
        } else {
            c->bad = 1;
        }
    }
    return v;
}

// A string's text, or null: base is where its unit's offsets begin in
// .debug_str_offsets.
static Str dwtext(LineInput *in, u64 base, DwVal v)
{
    switch (v.form) {
    case DW_FORM_string:   return v.s;
    case DW_FORM_strp:     return dwstrat(in->str, v.u);
    case DW_FORM_linestrp: return dwstrat(in->linestr, v.u);
    }
    if (v.form==DW_FORM_strx || (v.form>=DW_FORM_strx1 && v.form<=DW_FORM_strx4)) {
        u64 most = (u64)in->stroff.len;
        if (base<most && v.u<most/4) {
            DwCur c   = {in->stroff, (iz)(base + 4*v.u)};
            u64   off = dwint(&c, 4);
            return c.bad ? Str{} : dwstrat(in->str, off);
        }
    }
    return {};
}

// A unit's folder, which its line table of version 4 or below leaves to
// .debug_info.
struct DwDir {
    u64 lines;  // where its table is
    Str dir;
};

static b32 dwdirless(DwDir *a, DwDir *b)
{
    return a->lines < b->lines;
}

// A unit's header and first entry, for where its line table is and its
// folder. Returns 0 if it has no table.
static b32 dwunit(LineCtx *x, Str unit, DwDir *r)
{
    LineInput *in = x->in;
    DwCur c       = {unit};
    i32   version = (i32)dwint(&c, 2);
    i32   type    = version<5 ? 1 : (i32)dwint(&c, 1);
    i32   asz     = version<5 ? 0 : (i32)dwint(&c, 1);
    u64   table   = dwint(&c, 4);
    asz = version<5 ? (i32)dwint(&c, 1) : asz;
    if (version<2 || version>5 || type!=1 || (asz!=4 && asz!=8)) {
        return 0;
    }

    // Its entry's layout, the first of its table as compilers write them
    u64   code = dwuleb(&c);
    DwCur t    = {in->abbrev, table<(u64)in->abbrev.len ? (iz)table : in->abbrev.len};
    for (iz from = t.at;;) {
        u64 is = dwuleb(&t);
        dwuleb(&t);     // its tag
        dwint(&t, 1);   // whether it has children
        if (!linework(x, t.at-from) || !code || !is || t.bad) {
            return 0;
        }
        from = t.at;
        if (is == code) {
            break;
        }
        for (b32 more = 1; more;) {
            u64 at   = dwuleb(&t);
            u64 form = dwuleb(&t);
            if (form == DW_FORM_implicit) {
                dwsleb(&t);
            }
            more = at || form;
        }
    }

    u64   base  = 0;
    DwVal lines = {};
    DwVal dir   = {};
    for (iz from = t.at; !t.bad && !c.bad;) {
        u64 at       = dwuleb(&t);
        u64 form     = dwuleb(&t);
        i64 implicit = form==DW_FORM_implicit ? dwsleb(&t) : 0;
        if (!at && !form) {
            break;
        }
        if (!linework(x, t.at-from)) {
            return 0;
        }
        from = t.at;
        DwVal v = dwform(&c, form, implicit, asz, version);
        switch (at) {
        case 0x10: lines = v; break;    // DW_AT_stmt_list
        case 0x1b: dir   = v; break;    // DW_AT_comp_dir
        case 0x72: base  = v.u; break;  // DW_AT_str_offsets_base
        }
    }
    if (t.bad || c.bad || !lines.form) {
        return 0;
    }
    r->lines = lines.u;
    r->dir   = dwtext(in, base, dir);
    return linework(x, r->dir.len);
}

static Slice<DwDir> dwdirs(LineCtx *x, Arena *a)
{
    Slice<DwDir> r      = {};
    b32          sorted = 1;
    for (DwCur c = {x->in->info}; c.at<c.b.len && !x->err.len;) {
        Str   unit = dwbytes(&c, dwint(&c, 4));
        DwDir d    = {};
        if (c.bad) {
            break;  // cut short, or DWARF's 64-bit format
        } else if (dwunit(x, unit, &d)) {
            sorted &= !r.len || r[r.len-1].lines<=d.lines;
            r = linepush(x, a, r, d);
        }
    }
    if (!sorted && lineroom(x, a, (r.len+1)*(iz)sizeof(DwDir)+16)) {
        sort(r.data, r.len, dwdirless, *a);
    }
    return r;
}

// Version 5's folders or files, each list with its own layout: the names
// of folders into dirs, or the files, each by its name and its folder.
struct DwEntry {
    Str name;
    u64 dir;
};

static Slice<DwEntry> dwentries(LineCtx *x, Arena *a, DwCur *c, i32 asz)
{
    Slice<DwEntry> r = {};
    u64 type[8] = {};
    u64 form[8] = {};
    i32 n = (i32)dwint(c, 1);
    if (n > countof(type)) {
        c->bad = 1;
        return r;
    }
    for (i32 i = 0; i < n; i++) {
        type[i] = dwuleb(c);
        form[i] = dwuleb(c);
    }
    u64 count = dwuleb(c);
    if (count > (u64)(c->b.len-c->at)) {
        c->bad = 1;  // each takes a byte at least
    }
    for (; count && !c->bad && linework(x, n+1); count--) {
        DwEntry e = {};
        for (i32 i = 0; i < n; i++) {
            DwVal v = dwform(c, form[i], 0, asz, 5);
            switch (type[i]) {
            case 1:
                e.name = dwtext(x->in, 0, v);
                linework(x, e.name.len);
                break;
            case 2: e.dir = v.u; break;
            }
        }
        r = linepush(x, a, r, e);
    }
    return r;
}

// The rows of one line table, its length passed, and its files: off is
// where it is, and folder its unit's.
static void dwtable(LineCtx *x, Arena scratch, Str table, u64 off, Str folder)
{
    DwCur c       = {table};
    i32   version = (i32)dwint(&c, 2);
    if (version<2 || version>5) {
        x->bad = 1;
        return;
    }
    i32 asz = version>=5 ? (i32)dwint(&c, 1) : 4;
    dwint(&c, version>=5);  // a segment selector's size
    u64 header  = dwint(&c, 4);
    u64 program = (u64)c.at + header;
    u64 unit    = dwint(&c, 1);  // bytes to an address's unit: 1
    dwint(&c, version>=4);       // operations to an instruction: for VLIW
    b32 stmt    = !!dwint(&c, 1);
    i32 base    = (i32)dwint(&c, 1);
    i32 range   = (i32)dwint(&c, 1);
    i32 opbase  = (i32)dwint(&c, 1);
    Str lengths = dwbytes(&c, (u64)(opbase ? opbase-1 : 0));
    base = base>127 ? base-256 : base;
    if (c.bad || (asz!=4 && asz!=8) || !range || !opbase || program>(u64)table.len) {
        x->bad = 1;
        return;
    }

    // Its files, by place in x->files: version 5 counts them from 0
    Slice<i32> files = {};
    if (version >= 5) {
        Slice<DwEntry> dirs  = dwentries(x, &scratch, &c, asz);
        Slice<DwEntry> names = dwentries(x, &scratch, &c, asz);
        Str            top   = dirs.len ? dirs[0].name : folder;  // the unit's
        for (iz i = 0; i<names.len && !x->err.len; i++) {
            u64 at  = names[i].dir;
            Str dir = at && at<(u64)dirs.len ? dirs[(iz)at].name : Str{};
            files = linepush(x, &scratch, files, linefile(x, scratch, top, dir, names[i].name));
        }
    } else {
        Slice<Str> dirs = {};
        dirs = linepush(x, &scratch, dirs, Str{});  // the unit's own
        for (Str s; !x->err.len && (s = dwstr(&c)).len;) {
            dirs = linepush(x, &scratch, dirs, s);
        }
        files = linepush(x, &scratch, files, (i32)-1);
        for (Str s; !x->err.len && (s = dwstr(&c)).len;) {
            u64 at  = dwuleb(&c);
            Str dir = at<(u64)dirs.len ? dirs[(iz)at] : Str{};
            dwuleb(&c);  // its time
            dwuleb(&c);  // its size
            files = linepush(x, &scratch, files, linefile(x, scratch, folder, dir, s));
        }
    }
    if (c.bad || x->err.len) {
        x->bad |= c.bad;
        return;
    }
    x->tables = linepush(x, x->perm, x->tables, LineTable{off, x->names.len, files.len});
    for (iz i = 0; i < files.len; i++) {
        x->names = linepush(x, x->perm, x->names, files[i]);
    }

    // Its program. A sequence of rows is a function's. The linker gives
    // those of functions it dropped an address of 0, -1 or -2.
    u64 addr = 0, last = 0;
    u64 file = 1;
    u64 line = 1;
    u64 col  = 0;
    b32 is   = stmt;
    b32 done = 0;  // the prologue
    b32 drop = 0;
    iz  seq  = x->rows.len;
    for (c.at = (iz)program; c.at<c.b.len && !c.bad && !x->err.len;) {
        b32 emit = 0;
        b32 end  = 0;
        i32 op   = (i32)dwint(&c, 1);
        if (op >= opbase) {
            op   -= opbase;
            addr += (u64)(op/range) * unit;
            line += (u64)(i64)(base + op%range);
            emit  = 1;
        } else if (!op) {
            u64   n = dwuleb(&c);
            DwCur e = {dwbytes(&c, n)};
            switch (dwint(&e, 1)) {
            case 1: emit = end = 1; break;
            case 2: addr = dwint(&e, e.b.len==9 ? 8 : 4); break;
            }
            c.bad |= e.bad;
        } else {
            switch (op) {
            case  1: emit  = 1; break;
            case  2: addr += dwuleb(&c) * unit; break;
            case  3: line += (u64)dwsleb(&c); break;
            case  4: file  = dwuleb(&c); break;
            case  5: col   = dwuleb(&c); break;
            case  6: is    = !is; break;
            case  8: addr += (u64)((255-opbase)/range) * unit; break;
            case  9: addr += dwint(&c, 2); break;
            case 10: done  = 1; break;
            default:
                for (i32 i = 0; i < lengths[op-1]; i++) {
                    dwuleb(&c);
                }
            }
        }
        if (emit) {
            drop |= !addr || addr>(u64)x->in->codelen || addr<last;
            last  = addr;
            if (!drop) {
                LineRow row = {};
                row.at    = (u32)(x->in->code + (iz)addr);
                row.line  = line<=0x7fffffff ? (i32)line : 0;
                row.file  = file<(u64)files.len ? files[(iz)file] : -1;
                row.col   = (u32)(col<0xffffff ? col : 0xffffff) & 0xffffff;
                row.flags = end ? (u32)LINE_END
                          : (is ? LINE_STMT : 0u) | (done ? LINE_PROLOGUE : 0u);
                lineadd(x, row);
            }
            done = 0;
        }
        if (end) {
            x->rows.len = drop ? seq : x->rows.len;
            seq  = x->rows.len;
            addr = last = 0;
            file = line = 1;
            col  = 0;
            is   = stmt;
            drop = 0;
        }
    }
    x->rows.len = seq;  // less one without an end
    x->bad     |= c.bad;
}

static void dwlines(LineCtx *x, Arena scratch)
{
    Slice<DwDir> dirs = dwdirs(x, &scratch);
    iz           at   = 0;  // in dirs
    for (DwCur c = {x->in->line}; c.at<c.b.len && !x->err.len;) {
        u64 off   = (u64)c.at;
        Str table = dwbytes(&c, dwint(&c, 4));
        if (c.bad) {
            x->bad = 1;
            break;
        }
        for (; at<dirs.len && dirs[at].lines<off; at++) {}
        Str dir = at<dirs.len && dirs[at].lines==off ? dirs[at].dir : Str{};
        dwtable(x, scratch, table, off, dir);
    }
}

// The sequences of rows, each up to its end, in the order of their code,
// into perm: tables have those of one source each. One over another's
// code is dropped.
struct LineSeq {
    u32 at;
    i32 beg;  // its rows
    i32 end;
};

static b32 lineseqless(LineSeq *a, LineSeq *b)
{
    return a->at < b->at;
}

static Slice<LineRow> lineorder(LineCtx *x, Arena scratch)
{
    Slice<LineRow> r = {};
    iz             n = 0;
    for (iz i = 0; i < x->rows.len; i++) {
        n += !!(x->rows[i].flags & LINE_END);
    }
    if (!lineroom(x, &scratch, (2*n+4)*(iz)sizeof(LineSeq)) ||
            !lineroom(x, x->perm, (x->rows.len+2)*(iz)sizeof(LineRow))) {
        return r;
    }
    LineSeq *seqs = alloc<LineSeq>(&scratch, n);
    iz       k    = 0;
    iz       beg  = 0;
    for (iz i = 0; i < x->rows.len; i++) {
        if (x->rows[i].flags & LINE_END) {
            seqs[k++] = {x->rows[beg].at, (i32)beg, (i32)i + 1};
            beg = i + 1;
        }
    }
    sort(seqs, n, lineseqless, scratch);

    r.data = alloc<LineRow>(x->perm, x->rows.len);
    r.cap  = x->rows.len;
    for (iz i = 0; i < n; i++) {
        if (r.len && seqs[i].at<r[r.len-1].at) {
            continue;
        }
        for (iz j = seqs[i].beg; j < seqs[i].end; j++) {
            r.data[r.len++] = x->rows[j];
        }
    }
    return r;
}


// Source maps
//
// A module is one line to a map, whose columns are bytes of its file.
// Each segment says where the code from there on comes from. Maps mark
// neither statements nor where a function begins or ends: here, a
// statement begins where the line isn't the one before it.

// A base64 VLQ, added to v.
static b32 mapvlq(Str s, iz *at, i64 *v)
{
    i64 n = 0;
    for (i32 shift = 0; *at<s.len && shift<35; shift += 5) {
        u8  c = s[*at];
        i32 d = c>='A' && c<='Z' ? c-'A'    :
                c>='a' && c<='z' ? c-'a'+26 :
                c>='0' && c<='9' ? c-'0'+52 :
                c=='+' ? 62 : c=='/' ? 63 : -1;
        if (d < 0) {
            return 0;
        }
        ++*at;
        n |= (i64)(d & 31) << shift;
        if (d < 32) {
            *v += n&1 ? -(n>>1) : n>>1;
            return 1;
        }
    }
    return 0;
}

static b32 linerowless(LineRow *a, LineRow *b)
{
    return a->at < b->at;
}

static Slice<LineRow> maplines(LineCtx *x, Arena scratch)
{
    static Str damaged = "its source map is damaged";
    Slice<LineRow> r   = {};
    LineInput     *in  = x->in;
    JsonDoc        doc = jsonparse(&scratch, in->map);
    if (!doc.ok || jsonint(jsonget(doc.root, "version"), 0)!=3) {
        b32 room = doc.ok || doc.err!="out of memory";
        x->err = room ? damaged : Str("its source map is too large");
        return r;
    }

    // Its sources, by place in x->files
    Str        root = jsonstr(jsonget(doc.root, "sourceRoot"));
    Slice<i32> files = {};
    for (Json *s = jsonget(doc.root, "sources")->child; s && !x->err.len; s = s->next) {
        i32 f = linefile(x, scratch, in->mapdir, root, jsonstr(s));
        files = linepush(x, &scratch, files, f);
    }

    Str m    = jsonstr(jsonget(doc.root, "mappings"));
    i64 v[5] = {};  // the offset, source, line, column and name so far
    for (iz i = 0; i<m.len && !x->err.len; i++) {
        i32 n = 0;
        for (; i<m.len && m[i]!=','; n++) {
            if (n==countof(v) || !mapvlq(m, &i, v+n)) {  // a ';', a new line, too
                x->err = damaged;
                return r;
            }
        }
        LineRow row  = {};
        b32     from = n>=4 && v[1]>=0 && v[1]<files.len && v[2]>=0 && v[2]<0x7fffffff;
        row.at   = v[0]>=0 && v[0]<=0xffffffff ? (u32)v[0] : 0;
        row.file = from ? files[(iz)v[1]] : -1;
        row.line = from ? (i32)v[2] + 1 : 0;
        row.col  = from && v[3]>=0 && v[3]<0xfffffe ? ((u32)v[3] + 1) & 0xffffff : 0;
        if (n && (iz)row.at>=in->code && (iz)row.at<in->code+in->codelen) {
            lineadd(x, row);
        }
    }
    if (x->err.len || !lineroom(x, &scratch, (x->rows.len+2)*(iz)sizeof(LineRow)) ||
            !lineroom(x, x->perm, (x->rows.len+2)*(iz)sizeof(LineRow))) {
        return r;
    }
    b32 sorted = 1;
    for (iz i = 1; i < x->rows.len; i++) {
        sorted &= x->rows[i-1].at <= x->rows[i].at;
    }
    if (!sorted) {
        sort(x->rows.data, x->rows.len, linerowless, scratch);
    }

    r.data = alloc<LineRow>(x->perm, x->rows.len);
    r.cap  = x->rows.len;
    iz f = 0;
    for (iz i = 0; i < x->rows.len; i++) {
        LineRow row   = x->rows[i];
        b32     first = !i;
        for (; f<in->funcs.len && in->funcs[f].end<=row.at; f++) {
            first = 1;
        }
        if (row.line && (first || row.line!=r[i-1].line || row.file!=r[i-1].file)) {
            row.flags = LINE_STMT;
        }
        r.data[r.len++] = row;
    }
    return r;
}


// Its lines

// The most rows that a line table and a source map may have, by their
// sizes: a row takes a byte of one, and two of the other.
static iz linemost(iz line, iz map)
{
    iz n = line>map/2 ? line : map/2;
    return n+2<LINE_ROWMAX ? n+2 : LINE_ROWMAX;
}

// What to reserve for lineinfo: more than any but the oddest takes.
struct LineSize {
    iz perm;
    iz scratch;
};

static LineSize linesize(iz line, iz map)
{
    iz       rows = linemost(line, map) * (iz)sizeof(LineRow);
    LineSize r    = {};
    r.perm    = rows + ((iz)8 << 20);
    r.scratch = 2*rows + 4*map + ((iz)16 << 20);
    return r;
}

// Read a module's lines into perm, which stays as it was if there are
// none (err). Neither arena is used for one with neither line tables nor
// a map.
static LineInfo lineinfo(Arena *perm, Arena scratch, LineInput *in)
{
    LineInfo r = {};
    r.funcs = in->funcs;
    if (!in->line.len && !in->map.len) {
        r.err = in->apart ? Str("its line info is in a file apart from it")
              : Str("it has no line info, as built without -g or stripped");
        return r;
    }
    LineCtx x    = {in, perm};
    byte   *save = perm->beg;
    iz      most = linemost(in->line.len, in->map.len);
    if (lineroom(&x, &scratch, (most+1)*(iz)sizeof(LineRow)+16)) {
        x.rows.data = alloc<LineRow>(&scratch, most);
        x.rows.cap  = most;
        if (in->line.len) {
            dwlines(&x, scratch);
            r.rows = lineorder(&x, scratch);
        }
        if (in->map.len && !r.rows.len && !x.err.len) {
            perm->beg  = save;  // and without the tables' files
            x.files    = {};
            x.paths    = {};
            x.tables   = {};
            x.names    = {};
            x.rows.len = 0;
            r.map      = 1;
            r.rows     = maplines(&x, scratch);
        }
    }
    r.err = x.err;
    if (!r.err.len && !r.rows.len) {
        r.err = x.bad ? linedamage
              : r.map ? Str("its source map has no lines of its code")
              : Str("its line info is empty, as wasm-opt leaves it unless given -g");
    }
    if (r.err.len) {
        perm->beg = save;
        r.rows = {};
    } else {
        linegolibs(x.files);
        r.files  = x.files;
        r.tables = x.tables;
        r.names  = x.names;
    }
    return r;
}

// The function whose code has an offset, by place in funcs, or -1.
static iz linefunc(LineInfo *li, iz off)
{
    iz lo = 0;
    for (iz hi = li->funcs.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)li->funcs[mid].end <= off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo<li->funcs.len && (iz)li->funcs[lo].beg<=off ? lo : -1;
}

// The first row at an offset or after it.
static iz linefirst(LineInfo *li, iz off)
{
    iz lo = 0;
    for (iz hi = li->rows.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)li->rows[mid].at < off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// The row in effect at an offset, or null where nothing is known: before
// its function's first, in a function without any, or outside them. The
// row itself may be without a line, for code that is no line's.
static LineRow *linerowat(LineInfo *li, iz off)
{
    iz f = linefunc(li, off);
    iz k = linefirst(li, off+1) - 1;
    if (f<0 || k<0 || li->rows[k].at<li->funcs[f].beg || li->rows[k].flags&LINE_END) {
        return 0;
    }
    return &li->rows[k];
}

// Where a function's prologue ends, after which its parameters can be
// read: at the first row marked so, else its first row with a line, as a
// map marks none and optimized code may have none. -1 without rows.
static iz lineprologue(LineInfo *li, iz func)
{
    iz first = -1;
    for (iz k = linefirst(li, li->funcs[func].beg);
            k<li->rows.len && li->rows[k].at<li->funcs[func].end; k++) {
        LineRow *row = &li->rows[k];
        if (row->flags & LINE_PROLOGUE) {
            return row->at;
        }
        first = first<0 && row->line && !(row->flags & LINE_END) ? (iz)row->at : first;
    }
    return first;
}

// The file of a normalized path, by place in files, or -1.
static i32 linesource(LineInfo *li, Str path)
{
    for (iz i = 0; i < li->files.len; i++) {
        if (linesame(li->files[i].path, path)) {
            return (i32)i;
        }
    }
    return -1;
}


// Where its source map is (LineInput.url)

// The name that the URL gives the map's file, whatever folder or server
// it is in, or null for one that can't be a file's.
static Str linemapname(Str url)
{
    Str name = basename(cut(cut(url, '?').head, '#').head);
    b32 bad  = name=="." || name==".." || name.len>LINE_PATHMAX || startswith(url, "data:");
    for (iz i = 0; i < name.len; i++) {
        bad |= name[i]==':' || name[i]<0x20;
    }
    return bad ? Str{} : name;
}

// The map that a data: URL holds, or null.
static Str linemapdata(Arena *a, Str url)
{
    Cut d = cut(url, ',');
    if (!startswith(d.head, "data:") || !endswith(d.head, ";base64") ||
            d.tail.len/4*3>LINE_MAPMAX || !fits(a, d.tail.len)) {
        return {};
    }
    Unbase64 u = unbase64(a, d.tail);
    return u.ok ? u.data : Str{};
}
