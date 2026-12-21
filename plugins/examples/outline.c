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
#include "../prospero_util.h"

prospero_manifest("outline.json");

enum {
    SHOW_CUT   = 160,     // a line's bytes shown
    LIST_DEF   = 300,     // lines listed, by default
    LIST_LIMIT = 5000,    // and at most
    HEAD_SCAN  = 4096,    // bytes searched for a C function's brace
};


// Strings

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

// s past the first c, and the blanks after it, or empty without one.
static Str skippast(Str s, u8 c)
{
    iz i = 0;
    for (; i<s.len && s.data[i]!=c; i++) {}
    return trimleft(cuthead(s, i+1));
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

// Whether s, in any case, is low, in lower case.
static b32 lowerequals(Str s, Str low)
{
    if (s.len != low.len) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        if (lower(s.data[i]) != low.data[i]) {
            return 0;
        }
    }
    return 1;
}

// The language of the file at path, by its extension, in any case.
static i32 language(Str path)
{
    static struct {
        Str ext;
        i32 lang;
    } exts[] = {
        {STR("c"),   LANG_C},      {STR("h"),   LANG_C},      {STR("cc"),  LANG_C},
        {STR("cpp"), LANG_C},      {STR("cxx"), LANG_C},      {STR("hh"),  LANG_C},
        {STR("hpp"), LANG_C},      {STR("hxx"), LANG_C},      {STR("py"),  LANG_PYTHON},
        {STR("pyi"), LANG_PYTHON}, {STR("go"),  LANG_GO},     {STR("rs"),  LANG_RUST},
        {STR("js"),  LANG_JS},     {STR("mjs"), LANG_JS},     {STR("cjs"), LANG_JS},
        {STR("jsx"), LANG_JS},     {STR("ts"),  LANG_JS},     {STR("mts"), LANG_JS},
        {STR("cts"), LANG_JS},     {STR("tsx"), LANG_JS},     {STR("md"),  LANG_MARKDOWN},
        {STR("markdown"), LANG_MARKDOWN},
    };
    iz dot = path.len;
    for (; dot && path.data[dot-1]!='.' && path.data[dot-1]!='/' &&
           path.data[dot-1]!='\\'; dot--) {}
    if (!dot || path.data[dot-1]!='.') {
        return LANG_NONE;
    }
    Str ext = cuthead(path, dot);
    for (iz i = 0; i < countof(exts); i++) {
        if (lowerequals(ext, exts[i].ext)) {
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
        STR("struct"), STR("union"), STR("enum"), STR("class"), STR("namespace"), STR("typedef"),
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
    iz end = text.len-i<HEAD_SCAN ? text.len : i+HEAD_SCAN;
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
    static Str words[] = {STR("fn"), STR("struct"), STR("enum"), STR("trait"), STR("impl"), STR("mod")};
    static Str mods[]  = {
        STR("pub"), STR("async"), STR("unsafe"), STR("const"), STR("default"), STR("extern"),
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
        STR("function"), STR("async"), STR("class"), STR("export"), STR("interface"), STR("type"),
        STR("enum"), STR("namespace"), STR("declare"), STR("abstract"),
    };
    static Str vars[] = {STR("const"), STR("let"), STR("var")};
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


typedef struct {
    Str text;
    i32 err;    // an error of agent_fs_read's, else 0
} Read;

// The file at path, read whole as the agent's read tool reads: in one
// read when it's under 1 MiB, else in reads that double what's read.
static Read readfile(Arena *a, Str path)
{
    Read r = {};
    r.text.data = allocbytes(a, 0);
    for (;;) {
        iz  want = r.text.len<(1<<20) ? 1<<20 : r.text.len;
        u8 *dst  = allocbytes(a, want);  // just past what's read so far
        i32 n    = prospero_agent_fs_read((char *)path.data, (i32)path.len,
                                          r.text.len, dst, (i32)want);
        a->beg = (byte *)dst + (n>0 ? n : 0);  // the rest given back
        if (n < 0) {
            r.err = n;
            return r;
        }
        r.text.len += n;
        if (n < want) {
            return r;  // its end
        }
    }
}

// Fail the call: path, then why.
static i32 fail(Arena scratch, Str path, Str why)
{
    Out o = newout(&scratch);
    print(&o, path);
    print(&o, S(": "));
    print(&o, why);
    return reply(outstr(&o), 1);
}


// The outline

static i32 outline(Arena scratch)
{
    Str path = jsontext(&scratch, INPUT, S("/input/path"));
    i64 max  = jsonint(scratch, INPUT, S("/input/max"), LIST_DEF);
    i32 lang = language(path);
    max = max<1 ? 1 : max>LIST_LIMIT ? LIST_LIMIT : max;
    if (!path.len) {
        return reply(S("path must name a file"), 1);
    } else if (!lang) {
        return fail(scratch, path, S("outline knows C and C++, Python, Go, Rust, "
                                     "JavaScript, TypeScript and Markdown, by their "
                                     "files' extensions: read other files instead"));
    }

    Read f   = readfile(&scratch, path);
    i32  len = f.err;
    switch (len) {
    case PROSPERO_ENOTFOUND: return fail(scratch, path, S("there is no such file"));
    case PROSPERO_ETYPE:     return fail(scratch, path, S("it isn't a file"));
    case PROSPERO_EDENIED:   return fail(scratch, path, S("not read: permission denied"));
    case PROSPERO_ECANCELED: return fail(scratch, path, S("cancelled"));
    }
    if (len < 0) {
        return fail(scratch, path, S("it could not be read"));
    }

    Out o     = newout(&scratch);
    Str text  = f.text;
    b32 incom = 0;  // in a /* comment
    u8  fence = 0;  // Markdown's fenced code, ``` or ~~~
    i64 found = 0;
    i64 num   = 0;
    while (text.len) {
        iz eol = 0;
        for (; eol<text.len && text.data[eol]!='\n'; eol++) {}
        Str line = trimright(takehead(text, eol));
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
            Str show = cututf8(line, SHOW_CUT);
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
    return replybody(outstr(&o), 0);
}

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = newarena();
    Str   tool    = jsontext(&scratch, INPUT, S("/name"));
    if (!equals(tool, S("outline"))) {
        return reply(S("this plugin has no such tool"), 1);
    }
    return outline(scratch);
}
