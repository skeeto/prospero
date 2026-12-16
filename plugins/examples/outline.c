// outline: a tool that lists the definitions in one of the agent's files
//
// It offers the agent outline, which reads a source file and lists the
// lines that start its definitions, with their numbers, so the agent can
// find its way around a large file and read only the parts it needs. It
// reads as the agent's read tool would (agent_fs_read): a relative path
// is in the session's working directory, and a file outside the
// workspace is asked about as the read tool would ask, so it needs no
// grants of its own. It knows these files, by their extensions, and
// lists these lines in them:
//
//     C, C++       at the start of a line: a function's head, whose
//                  parenthesis comes before any = there, then a brace
//                  before any semicolon; struct, union, enum, class,
//                  namespace and typedef; and #define
//     Python       def and class, nested ones too
//     Go           func and type, at the start of a line
//     Rust         fn, struct, enum, trait, impl and mod, nested ones
//                  too, after pub, async, unsafe and the like
//     JavaScript,  at the start of a line: function, class, export,
//     TypeScript   interface, type, enum, namespace, and a const, let
//                  or var given a function
//     Markdown     headings (#), outside fenced code
//
// Lines inside /* */ comments are skipped. It needs no settings:
//
//     [plugin outline]
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o outline.wasm outline.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef long long           i64;
typedef int                 b32;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define S(s)            (Str){(u8 *)s, sizeof(s)-1}
#define W(s)            {(u8 *)s, sizeof(s)-1}  // S, in a table
#define countof(a)      (iz)(sizeof(a) / sizeof(*(a)))

prospero_manifest("outline.json");

enum {
    FILE_MAX = 8 << 20,   // a file's bytes
    SHOW_MAX = 160,       // a line's bytes shown
    LIST_DEF = 300,       // lines listed, by default
    LIST_MAX = 5000,      // and at most
    HEAD_MAX = 4096,      // bytes searched for a C function's brace
    OUT_MAX  = 1 << 20,   // the result's bytes
};


// Memory and strings

typedef struct {
    byte *beg;
    byte *end;
} Arena;

// Room for count bytes, not zeroed: each use fills its own.
static u8 *allocbytes(Arena *a, iz count)
{
    if (count > a->end - a->beg) {
        __builtin_trap();  // out of memory: the call fails
    }
    u8 *r = (u8 *)a->beg;
    a->beg += count;
    return r;
}

typedef struct {
    u8 *data;
    iz  len;
} Str;

static b32 equals(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {
        if (a.data[i] != b.data[i]) {
            return 0;
        }
    }
    return 1;
}

static b32 startswith(Str s, Str prefix)
{
    return s.len>=prefix.len && equals((Str){s.data, prefix.len}, prefix);
}

static Str cuthead(Str s, iz n)
{
    n = n<s.len ? n : s.len;
    s.data += n;
    s.len  -= n;
    return s;
}

static Str trimleft(Str s)
{
    iz i = 0;
    for (; i<s.len && (s.data[i]==' ' || s.data[i]=='\t'); i++) {}
    return cuthead(s, i);
}

static Str trimright(Str s)
{
    for (; s.len && (s.data[s.len-1]==' ' || s.data[s.len-1]=='\t' ||
                     s.data[s.len-1]=='\r'); s.len--) {}
    return s;
}

// A decimal integer, or dflt if s is not one.
static i64 parseint(Str s, i64 dflt)
{
    i64 r = 0;
    if (!s.len || s.len>18) {
        return dflt;
    }
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]<'0' || s.data[i]>'9') {
            return dflt;
        }
        r = r*10 + (s.data[i] - '0');
    }
    return r;
}

// s cut to at most max bytes, at a UTF-8 boundary.
static Str cututf8(Str s, iz max)
{
    if (s.len > max) {
        s.len = max;
        for (; s.len && (s.data[s.len]&0xc0)==0x80; s.len--) {}
    }
    return s;
}

static b32 identbyte(u8 c)
{
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
           c=='_' || c=='$' || c>=0x80;
}

// Whether s starts with the word w, whole.
static b32 isword(Str s, Str w)
{
    return startswith(s, w) && (s.len==w.len || !identbyte(s.data[w.len]));
}

// Whether s starts with one of n words, whole.
static b32 anyword(Str s, Str *words, iz n)
{
    for (iz i = 0; i < n; i++) {
        if (isword(s, words[i])) {
            return 1;
        }
    }
    return 0;
}

// s past its first word and the blanks after it.
static Str skipword(Str s)
{
    iz i = 0;
    for (; i<s.len && identbyte(s.data[i]); i++) {}
    return trimleft(cuthead(s, i));
}

// Whether s holds sub.
static b32 contains(Str s, Str sub)
{
    for (; s.len >= sub.len; s = cuthead(s, 1)) {
        if (startswith(s, sub)) {
            return 1;
        }
    }
    return 0;
}

// s past the first c, and the blanks after it, or empty without one.
static Str skippast(Str s, u8 c)
{
    iz i = 0;
    for (; i<s.len && s.data[i]!=c; i++) {}
    return trimleft(cuthead(s, i+1));
}


// Output

typedef struct {
    u8 *buf;
    iz  len;
    iz  cap;
    b32 err;  // ran out of room
} Out;

static Out newout(Arena *a, iz cap)
{
    Out o = {};
    o.buf = allocbytes(a, cap);
    o.cap = cap;
    return o;
}

static void print(Out *o, Str s)
{
    if (o->err || s.len>o->cap-o->len) {
        o->err = 1;
        return;
    }
    if (s.len) __builtin_memcpy(o->buf+o->len, s.data, (uz)s.len);
    o->len += s.len;
}

static void printi64(Out *o, i64 x)
{
    u8  tmp[24];
    u8 *end = tmp + sizeof(tmp);
    u8 *beg = end;
    i64 t   = x<0 ? x : -x;  // negative, to reach the minimum
    do {
        *--beg = (u8)('0' - t%10);
    } while (t /= 10);
    if (x < 0) {
        *--beg = '-';
    }
    print(o, (Str){beg, end-beg});
}


// Languages

enum {
    LANG_NONE,
    LANG_C,         // and C++
    LANG_PYTHON,
    LANG_GO,
    LANG_RUST,
    LANG_JS,        // and TypeScript
    LANG_MARKDOWN,
};

// The language of the file at path, by its extension, in any case.
static i32 language(Str path)
{
    static struct {
        Str ext;
        i32 lang;
    } exts[] = {
        {W("c"),   LANG_C},      {W("h"),   LANG_C},      {W("cc"),  LANG_C},
        {W("cpp"), LANG_C},      {W("cxx"), LANG_C},      {W("hh"),  LANG_C},
        {W("hpp"), LANG_C},      {W("hxx"), LANG_C},      {W("py"),  LANG_PYTHON},
        {W("pyi"), LANG_PYTHON}, {W("go"),  LANG_GO},     {W("rs"),  LANG_RUST},
        {W("js"),  LANG_JS},     {W("mjs"), LANG_JS},     {W("cjs"), LANG_JS},
        {W("jsx"), LANG_JS},     {W("ts"),  LANG_JS},     {W("mts"), LANG_JS},
        {W("cts"), LANG_JS},     {W("tsx"), LANG_JS},     {W("md"),  LANG_MARKDOWN},
        {W("markdown"), LANG_MARKDOWN},
    };
    iz dot = path.len;
    for (; dot && path.data[dot-1]!='.' && path.data[dot-1]!='/' &&
           path.data[dot-1]!='\\'; dot--) {}
    if (!dot || path.data[dot-1]!='.') {
        return LANG_NONE;
    }
    u8  low[16];
    Str ext = cuthead(path, dot);
    if (ext.len > countof(low)) {
        return LANG_NONE;
    }
    for (iz i = 0; i < ext.len; i++) {
        u8 c = ext.data[i];
        low[i] = c>='A' && c<='Z' ? (u8)(c + 'a' - 'A') : c;
    }
    ext.data = low;
    for (iz i = 0; i < countof(exts); i++) {
        if (equals(ext, exts[i].ext)) {
            return exts[i].lang;
        }
    }
    return LANG_NONE;
}

// Whether the line after line starts in a /* comment, line starting in
// one if in is set. Strings and characters are skipped, as is what
// follows //.
static b32 comment(Str line, b32 in)
{
    for (iz i = 0; i < line.len; i++) {
        u8 c = line.data[i];
        u8 d = i+1<line.len ? line.data[i+1] : 0;
        if (in) {
            if (c=='*' && d=='/') {
                in = 0;
                i++;
            }
        } else if (c=='/' && d=='/') {
            break;
        } else if (c=='/' && d=='*') {
            in = 1;
            i++;
        } else if (c=='"' || c=='\'' || c=='`') {
            for (i++; i<line.len && line.data[i]!=c; i++) {
                i += line.data[i]=='\\';
            }
        }
    }
    return in;
}

// Whether a C or C++ definition starts at line, the first of text: at
// the start of a line, a #define; a struct, union, enum, class,
// namespace or typedef; or a function's head, its parenthesis before any
// = or ; on the line, then a brace before any semicolon, comments
// skipped.
static b32 cdef(Str line, Str text)
{
    static Str words[] = {
        W("struct"), W("union"), W("enum"), W("class"), W("namespace"), W("typedef"),
    };
    if (line.len && line.data[0]=='#') {
        return isword(trimleft(cuthead(line, 1)), S("define"));
    } else if (!line.len || !identbyte(line.data[0])) {
        return 0;
    } else if (anyword(line, words, countof(words))) {
        return 1;
    }

    iz i = 0;
    for (; i<line.len && line.data[i]!='(' && line.data[i]!='=' && line.data[i]!=';'; i++) {}
    if (i==line.len || line.data[i]!='(') {
        return 0;
    }
    iz end = text.len-i<HEAD_MAX ? text.len : i+HEAD_MAX;
    for (; i < end; i++) {
        u8 c = text.data[i];
        u8 d = i+1<end ? text.data[i+1] : 0;
        if (c=='/' && d=='/') {
            for (; i<end && text.data[i]!='\n'; i++) {}
        } else if (c=='/' && d=='*') {
            for (i += 2; i<end-1 && !(text.data[i]=='*' && text.data[i+1]=='/'); i++) {}
            i++;
        } else if (c == ';') {
            return 0;
        } else if (c == '{') {
            return 1;
        }
    }
    return 0;
}

// Whether a Python definition starts at line: def or class, at any
// depth, async or not.
static b32 pydef(Str line)
{
    Str s = trimleft(line);
    s = isword(s, S("async")) ? skipword(s) : s;
    return isword(s, S("def")) || isword(s, S("class"));
}

// Whether a Go definition starts at line: func or type, at its start.
static b32 godef(Str line)
{
    return isword(line, S("func")) || isword(line, S("type"));
}

// Whether a Rust item starts at line: fn, struct, enum, trait, impl or
// mod, at any depth, after modifiers such as pub(crate), async, unsafe,
// const and extern "C".
static b32 rustdef(Str line)
{
    static Str words[] = {W("fn"), W("struct"), W("enum"), W("trait"), W("impl"), W("mod")};
    static Str mods[]  = {
        W("pub"), W("async"), W("unsafe"), W("const"), W("default"), W("extern"),
    };
    for (Str s = trimleft(line);;) {
        if (anyword(s, words, countof(words))) {
            return 1;
        } else if (!anyword(s, mods, countof(mods))) {
            return 0;
        }
        s = skipword(s);
        if (s.len && s.data[0]=='(') {
            s = skippast(s, ')');  // pub(crate)
        } else if (s.len && s.data[0]=='"') {
            s = skippast(cuthead(s, 1), '"');  // extern "C"
        }
    }
}

// Whether a JavaScript or TypeScript definition starts at line, at its
// start: function, class, export, interface, type, enum, namespace and
// the like; or a const, let or var given a function, async or not: a
// function, or an arrow function, its parameters then =>.
static b32 jsdef(Str line)
{
    static Str words[] = {
        W("function"), W("async"), W("class"), W("export"), W("interface"), W("type"),
        W("enum"), W("namespace"), W("declare"), W("abstract"),
    };
    static Str vars[] = {W("const"), W("let"), W("var")};
    if (anyword(line, words, countof(words))) {
        return 1;
    } else if (!anyword(line, vars, countof(vars))) {
        return 0;
    }
    Str s = skippast(line, '=');
    s = isword(s, S("async")) ? skipword(s) : s;
    if (isword(s, S("function"))) {
        return 1;
    } else if (s.len && s.data[0]=='(') {
        return contains(s, S("=>"));
    } else if (s.len && identbyte(s.data[0])) {
        return startswith(skipword(s), S("=>"));
    }
    return 0;
}

// Whether a Markdown heading starts at line: one to six #, then a blank
// or nothing.
static b32 mdheading(Str line)
{
    iz n = 0;
    for (; n<line.len && line.data[n]=='#'; n++) {}
    return n>=1 && n<=6 && (n==line.len || line.data[n]==' ' || line.data[n]=='\t');
}

// The fence line opens or closes, ``` or ~~~, else 0.
static u8 mdfence(Str line)
{
    Str s = trimleft(line);
    return startswith(s, S("```")) ? '`' : startswith(s, S("~~~")) ? '~' : 0;
}


// Prospero

static Str input(Arena *a, i32 len)
{
    Str r = {};
    r.data = allocbytes(a, len);
    r.len  = prospero_input(r.data, len);
    return r;
}

// The string at JSON Pointer ptr in doc, null if there is none.
static Str jsontext(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                 (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, r.data, len);
    return r;
}

// The JSON text of the value at JSON Pointer ptr in doc, null if none.
static Str jsonraw(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                               (i32)ptr.len, r.data, len);
    return r;
}

// Fail the call: path, then why.
static i32 fail(Arena scratch, Str path, Str why)
{
    Out o = newout(&scratch, 512 + path.len);
    print(&o, path);
    print(&o, S(": "));
    print(&o, why);
    prospero_reply(o.buf, (i32)o.len);
    return 1;
}


// The outline

static i32 outline(Arena scratch, Str in)
{
    Str path = jsontext(&scratch, in, S("/input/path"));
    i64 max  = parseint(jsonraw(&scratch, in, S("/input/max")), LIST_DEF);
    i32 lang = language(path);
    max = max<1 ? 1 : max>LIST_MAX ? LIST_MAX : max;
    if (!path.len) {
        prospero_reply(prospero_lit("path must name a file"));
        return 1;
    } else if (!lang) {
        return fail(scratch, path, S("outline knows C and C++, Python, Go, Rust, "
                                     "JavaScript, TypeScript and Markdown, by their "
                                     "files' extensions: read other files instead"));
    }

    u8 *buf = allocbytes(&scratch, FILE_MAX+1);
    i32 len = prospero_agent_fs_read((char *)path.data, (i32)path.len, 0, buf, FILE_MAX+1);
    switch (len) {
    case PROSPERO_ENOTFOUND: return fail(scratch, path, S("there is no such file"));
    case PROSPERO_ETYPE:     return fail(scratch, path, S("it isn't a file"));
    case PROSPERO_EDENIED:   return fail(scratch, path, S("not read: permission denied"));
    case PROSPERO_ECANCELED: return fail(scratch, path, S("cancelled"));
    }
    if (len < 0) {
        return fail(scratch, path, S("it could not be read"));
    } else if (len > FILE_MAX) {
        return fail(scratch, path, S("it is over 8 MiB, too large to outline"));
    }

    Out o     = newout(&scratch, OUT_MAX);
    Str text  = {buf, len};
    b32 incom = 0;  // in a /* comment
    u8  fence = 0;  // Markdown's fenced code, ``` or ~~~
    i64 found = 0;
    i64 num   = 0;
    while (text.len) {
        iz eol = 0;
        for (; eol<text.len && text.data[eol]!='\n'; eol++) {}
        Str line = trimright((Str){text.data, eol});
        b32 def  = 0;
        num++;
        switch (lang) {
        case LANG_C:      def = !incom && cdef(line, text); break;
        case LANG_PYTHON: def = pydef(line);                break;
        case LANG_GO:     def = !incom && godef(line);      break;
        case LANG_RUST:   def = !incom && rustdef(line);    break;
        case LANG_JS:     def = !incom && jsdef(line);      break;
        case LANG_MARKDOWN:
            def   = !fence && mdheading(line);
            fence = fence ? (mdfence(line)==fence ? 0 : fence) : mdfence(line);
            break;
        }
        if (lang!=LANG_PYTHON && lang!=LANG_MARKDOWN) {
            incom = comment(line, incom);
        }
        if (def && ++found<=max) {
            Str show = cututf8(line, SHOW_MAX);
            printi64(&o, num);
            print(&o, S(": "));
            print(&o, show);
            print(&o, show.len<line.len ? S("...\n") : S("\n"));
        }
        text = cuthead(text, eol+1);
    }

    if (!found) {
        print(&o, S("No definitions found in its "));
        printi64(&o, num);
        print(&o, num==1 ? S(" line.") : S(" lines."));
    } else if (found > max) {
        print(&o, S("(and "));
        printi64(&o, found - max);
        print(&o, S(" more)"));
    } else {
        o.len--;  // its last newline
    }
    prospero_reply_body(o.buf, (i32)o.len);
    return 0;
}

int prospero_tool(int len)
{
    static byte heap[FILE_MAX + OUT_MAX + (1<<16)];
    Arena scratch = {heap, heap+sizeof(heap)};
    Str   in      = input(&scratch, len);
    Str   tool    = jsontext(&scratch, in, S("/name"));
    if (!equals(tool, S("outline"))) {
        prospero_reply(prospero_lit("this plugin has no such tool"));
        return 1;
    }
    return outline(scratch, in);
}
