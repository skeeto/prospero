// Syntax highlighting for fenced code blocks
// Copied from ssg (skeeto.github.com/_ssg), with its HTML output
// retargeted to a token sink for the transcript.
// This is free and unencumbered software released into the public domain.
//
// Each block is lexed in one linear pass, and the code is cut into
// tokens that cover it exactly, in order, each with one of a few
// classes shared by every language:
//
//   c  comment              m  number
//   k  keyword              p  preprocessor, directive, decorator
//   t  type                 v  variable, sigil, register, symbol
//   s  string, character    f  definition name, label
//   gi gd gh  diff inserted, deleted, header
//
// Lexers open and close classes, which nest (shell strings hold $( )
// substitutions holding strings), and a token takes the innermost class
// open around it. Concatenating the tokens' text gives back the code,
// byte for byte, which is what makes copied code exact.
//
// Most languages share a table-driven lexer (lexgeneric) configured by
// an HlLang. Lisps, assembly, shell, PowerShell, make, diff, markup, CSS,
// and a handful of line-oriented formats have their own small lexers. None
// has to be exact, only nice: when in doubt, text is left plain.

enum {
    HL_PLAIN,
    HL_COMMENT,
    HL_KEYWORD,
    HL_TYPE,
    HL_STRING,
    HL_NUMBER,
    HL_PREPROC,
    HL_VAR,
    HL_FUNC,
    HL_INSERTED,
    HL_DELETED,
    HL_HEADING,
    HL_COUNT,
};

static Str hlclasses[] = {"", "c", "k", "t", "s", "m", "p", "v", "f", "gi", "gd", "gh"};
static_assert(countof(hlclasses) == HL_COUNT);

enum { HL_STACK = 8 };  // open classes tracked; deeper ones nest in the 8th

// A run of code in one class: code[beg..end).
struct HlTok {
    i32 beg;
    i32 end;
    i32 cls;
};

struct Hl {
    Arena        *perm;   // tokens are pushed here
    Slice<HlTok>  toks;
    Str           s;      // the code
    iz            i;      // scan position
    iz            done;   // code before this position has been emitted
    i32           stack[HL_STACK];
    i32           depth;  // classes open, which may exceed HL_STACK
};

// Emit the pending text before the scan position in the innermost open
// class, extending the previous token when the class is the same.
static void hlflush(Hl *x)
{
    if (x->i == x->done) {
        return;
    }
    i32 d   = x->depth<HL_STACK ? x->depth : HL_STACK;
    i32 cls = d ? x->stack[d-1] : HL_PLAIN;
    if (x->toks.len && x->toks[x->toks.len-1].cls==cls) {
        x->toks[x->toks.len-1].end = (i32)x->i;
    } else {
        HlTok t = {(i32)x->done, (i32)x->i, cls};
        x->toks = push(x->perm, x->toks, t);
    }
    x->done = x->i;
}

static void hlopen(Hl *x, i32 cls)
{
    hlflush(x);
    if (x->depth < HL_STACK) {
        x->stack[x->depth] = cls;
    }
    x->depth++;
}

static void hlclose(Hl *x)
{
    hlflush(x);
    assert(x->depth > 0);
    x->depth--;
}

// Emit the code from the scan position to end as one token.
static void hltoken(Hl *x, i32 cls, iz end)
{
    assert(end >= x->i && end <= x->s.len);
    if (cls!=HL_PLAIN && end>x->i) {
        hlopen(x, cls);
        x->i = end;
        hlclose(x);
    }
    x->i = end;
}


// Scanning helpers

static u8 hlat(Str s, iz i)  // zero outside the string
{
    return i>=0 && i<s.len ? s.data[i] : 0;
}

static b32 hlin(u8 c, Str set)
{
    for (iz i = 0; i < set.len; i++) {
        if (c && c==set.data[i]) return 1;
    }
    return 0;
}

static b32 hlidchar(u8 c)
{
    return alnum(c) || c=='_' || c>=0x80;
}

static b32 hlidstart(u8 c)
{
    return letter(c) || c=='_' || c>=0x80;
}

static b32 hlhex(u8 c)
{
    return digit(c) || (lowercase(c)>='a' && lowercase(c)<='f');
}

static iz hlidend(Str s, iz i)
{
    for (; i<s.len && hlidchar(s.data[i]); i++) {}
    return i;
}

static iz hleol(Str s, iz i)
{
    for (; i<s.len && s.data[i]!='\n'; i++) {}
    return i;
}

static iz hlblank(Str s, iz i)  // skip spaces and tabs
{
    for (; i<s.len && (s.data[i]==' ' || s.data[i]=='\t'); i++) {}
    return i;
}

static b32 hlhas(Str s, iz i, Str pat)
{
    return pat.len && i+pat.len<=s.len && takehead(cuthead(s, i), pat.len)==pat;
}

// End of the UTF-8 sequence starting at s[i].
static iz hlcharend(Str s, iz i)
{
    u8 c = s.data[i];
    iz n = c>=0xf0 ? 4 : c>=0xe0 ? 3 : c>=0xc0 ? 2 : 1;
    return i+n<s.len ? i+n : s.len;
}

// End of a number starting with a digit, or a period and digit:
// decimal, hex, floats with exponents, and any alphanumeric suffix.
static iz hlnumber(Str s, iz i)
{
    b32 hex = s.data[i]=='0' && lowercase(hlat(s, i+1))=='x';
    iz  j   = i;
    for (; j < s.len; j++) {
        u8 c = s.data[j];
        if (alnum(c) || c=='_') {
            continue;
        } else if (c=='.' && digit(hlat(s, j+1))) {
            continue;
        } else if ((c=='+' || c=='-') && j>i) {
            u8 e = lowercase(s.data[j-1]);
            if (hex ? e=='p' : e=='e') continue;
        }
        break;
    }
    return j;
}

struct HlWords {
    Str *data;
    iz   len;
};

#define HLWORDS(a)  HlWords{a, countof(a)}

static b32 hlmember(HlWords w, Str s)
{
    for (iz lo = 0, hi = w.len; lo < hi;) {
        iz  mid = lo + (hi - lo)/2;
        i32 c   = compare(w.data[mid], s);
        if (!c) {
            return 1;
        } else if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

// Like hlmember, but optionally ignoring ASCII case (lowercase table).
static b32 hlword(HlWords w, Str s, b32 fold)
{
    u8 tmp[32];
    if (!fold) {
        return hlmember(w, s);
    } else if (s.len > countof(tmp)) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        tmp[i] = lowercase(s[i]);
    }
    return hlmember(w, {tmp, s.len});
}

#include "langs.cpp"


// Language configuration

enum {
    LEX_CPP       = 1<<0,   // # preprocessor lines
    LEX_FUNCDEF   = 1<<1,   // "type name(" at file scope defines name
    LEX_TSUFFIX   = 1<<2,   // names ending in _t are types
    LEX_CAMEL     = 1<<3,   // capitalized names are types
    LEX_REGEX     = 1<<4,   // /regex/ literals where an operand may start
    LEX_TRIPLE    = 1<<5,   // """triple-quoted""" strings
    LEX_TRANSPOSE = 1<<6,   // ' after an operand is an operator
    LEX_CASEFOLD  = 1<<7,   // keywords ignore case
    LEX_DOUBLING  = 1<<8,   // a doubled quote is a literal quote
    LEX_DOLLAR    = 1<<9,   // $name variables
    LEX_PERL      = 1<<10,  // @array, %hash, $$ref, $#array
    LEX_AT        = 1<<11,  // @decorators and @annotations
    LEX_SYMBOL    = 1<<12,  // :symbols
    LEX_BASIC     = 1<<13,  // name$ sigils, &H hex, REM comments
    LEX_VIM       = 1<<14,  // " comments, <key> notation
    LEX_KEYS      = 1<<15,  // "string": is a key
    LEX_IDDOLLAR  = 1<<16,  // $ is a name character
    LEX_ELISP     = 1<<17,  // ?c characters
    LEX_WAT       = 1<<18,  // WebAssembly text format
    LEX_NASM      = 1<<19,
    LEX_ATT       = 1<<20,
    LEX_ARM       = 1<<21,
    LEX_CLASSES   = 1<<22,  // a name declared after a tdef is a type
    LEX_METHODS   = 1<<23,  // with FUNCDEF: at any brace depth
    LEX_OUTPUTS   = 1<<24,  // "function out = name(": def after the "="
    LEX_RUST      = 1<<25,  // 'lifetimes, r#"raw"#, #[attributes], macros!
    LEX_CSHARP    = 1<<26,  // @"verbatim", $"...", """raw""", @names
    LEX_KOTLIN    = 1<<27,  // fun Type.name(, """raw""", `names`
    LEX_SWIFT     = 1<<28,  // #directives, #"raw"#, labels:, `names`
    LEX_CTORS     = 1<<29,  // with CAMEL: also when called, Some(x)
    LEX_GENERICS  = 1<<30,  // lone capitals, like T, are types
};

struct HlLang {
    void   (*lex)(Hl *, HlLang *);
    Str     comment;    // line comments
    Str     comment2;
    Str     open;       // block comments
    Str     close;
    Str     quotes;     // string delimiters
    u8      escape;     // escape character in strings, or zero
    i32     flags;
    HlWords keywords;
    HlWords soft;       // keywords only where hlsoft says
    HlWords types;
    HlWords defs;       // keywords after which a name is being defined
    HlWords tdefs;      // keywords after which a name is a type
    HlWords prefixes;   // string literal prefixes, like L"..."
};


// The table-driven lexer for C-like and other conventional languages

// End of the string literal starting at s[i]. Only backquoted strings,
// and Rust's, may span lines unless the newline is escaped.
static iz hlstring(Str s, iz i, HlLang *l)
{
    u8  q     = s.data[i];
    u8  esc   = l->escape;
    b32 multi = q=='`' || (q=='"' && (l->flags & LEX_RUST));
    if ((l->flags & LEX_TRIPLE) && hlat(s, i+1)==q && hlat(s, i+2)==q) {
        esc = l->flags & LEX_KOTLIN ? 0 : esc;
        for (iz j = i+3; j < s.len; j++) {
            if (esc && s.data[j]==esc) {
                j++;
            } else if (s.data[j]==q && hlat(s, j+1)==q && hlat(s, j+2)==q) {
                return j + 3;
            }
        }
        return s.len;
    }
    for (iz j = i+1; j < s.len; j++) {
        u8 c = s.data[j];
        if (esc && c==esc) {
            j++;
        } else if (c == q) {
            if (!(l->flags & LEX_DOUBLING) || hlat(s, j+1)!=q) {
                return j + 1;
            }
            j++;
        } else if (c=='\n' && !multi) {
            return j;
        }
    }
    return s.len;
}

// Capitalized with a lowercase letter, like Arena or Lisp_Object, but not
// a prefixed constant like SYS_write.
static b32 hlcamel(Str w)
{
    if (!w.len || w[0]<'A' || w[0]>'Z') {
        return 0;
    }
    iz  i     = 1;
    b32 lower = 0;
    for (; i<w.len && w[i]!='_'; i++) {
        lower |= w[i]>='a' && w[i]<='z';
    }
    if (!lower && i+1<w.len && w[i+1]>='a' && w[i+1]<='z') {
        return 0;
    }
    for (; i < w.len; i++) {
        lower |= w[i]>='a' && w[i]<='z';
    }
    return lower;
}

// End of the regular expression literal at s[i], or zero if none.
static iz hlregex(Str s, iz i)
{
    b32 inclass = 0;
    for (iz j = i+1; j < s.len; j++) {
        u8 c = s.data[j];
        if (c == '\n') {
            return 0;
        } else if (c == '\\') {
            j++;
        } else if (c == '[') {
            inclass = 1;
        } else if (c == ']') {
            inclass = 0;
        } else if (c=='/' && !inclass) {
            for (j++; j<s.len && letter(s.data[j]); j++) {}  // flags
            return j;
        }
    }
    return 0;
}

// End of the block comment at s[i], in which others nest, as they do in
// Rust, Kotlin and Swift.
static iz hlnested(Str s, iz i)
{
    i32 depth = 0;
    while (i < s.len) {
        if (hlhas(s, i, "/*")) {
            depth++;
            i += 2;
        } else if (hlhas(s, i, "*/")) {
            i += 2;
            if (!--depth) return i;
        } else {
            i++;
        }
    }
    return s.len;
}

// End of the raw string whose hashes, if any, and quote are at s[i], or
// zero if none. It ends at a quote with as many hashes after it.
static iz hlrawstring(Str s, iz i)
{
    iz hashes = 0;
    for (; hlat(s, i)=='#'; i++, hashes++) {}
    if (hlat(s, i) != '"') {
        return 0;
    }
    for (i++; i < s.len;) {
        if (s.data[i++] == '"') {
            iz n = 0;
            for (; n<hashes && hlat(s, i)=='#'; i++, n++) {}
            if (n == hashes) return i;
        }
    }
    return s.len;
}

// End of the C# string at s[i], or zero if none: "...", @"..." in which
// only a doubled quote is special, $"...", and raw """...""", which ends
// at as many quotes as began it.
static iz hlcsstring(Str s, iz i, HlLang *l)
{
    b32 verbatim = 0;
    for (; hlin(hlat(s, i), "$@"); i++) {
        verbatim |= s.data[i] == '@';
    }
    iz n = 0;
    for (; hlat(s, i+n)=='"'; n++) {}
    if (!n) {
        return 0;
    } else if (!verbatim && n<3) {
        return hlstring(s, i, l);
    }
    for (i += verbatim ? 1 : n; i < s.len;) {
        iz run = 0;
        for (; hlat(s, i+run)=='"'; run++) {}
        i += run ? run : 1;
        if (verbatim ? run%2 : run>=n) return i;
    }
    return s.len;
}

// The name that Kotlin's fun declares, of what follows the keyword: the
// last before the parameters, as in "fun <T> List<T>.name(", or -1.
static iz hlfunname(Str s, iz i)
{
    iz name = -1;
    s = takehead(s, s.len-i>500 ? i+500 : s.len);
    while (i<s.len && !hlin(s.data[i], "={}\n")) {
        u8 c = s.data[i];
        if (c == '(') {
            return name;
        } else if (c == '`') {
            name = i;
            for (i++; i<s.len && s.data[i]!='`' && s.data[i]!='\n'; i++) {}
            i += hlat(s, i)=='`';
        } else if (hlidchar(c)) {
            name = i;
            i = hlidend(s, i);
        } else {
            i++;
        }
    }
    return -1;
}

// The parenthesis after the type arguments at s[i], as in "<A, B>(", or
// zero if they are none.
static iz hltypeargs(Str s, iz i)
{
    i32 depth = 0;
    iz  max   = s.len-i>200 ? i+200 : s.len;
    for (; i < max; i++) {
        u8 c = s.data[i];
        depth += c=='<' ? 1 : c=='>' ? -1 : 0;
        if (!depth) {
            return hlat(s, i+1)=='(' ? i+1 : 0;
        } else if (!hlidchar(c) && !hlin(c, "<>,.?[] ")) {
            return 0;
        }
    }
    return 0;
}

// Is the "soft" keyword that ends at s[i] one here?
static b32 hlsoft(Str s, iz i)
{
    iz j = hlblank(s, i);
    return j>i && (hlidstart(hlat(s, j)) || hlin(hlat(s, j), "{[(\"'`@"));
}

static void lexgeneric(Hl *x, HlLang *l)
{
    Str s     = x->s;
    i32 flags = l->flags;
    b32 fold  = flags & LEX_CASEFOLD;
    b32 rust  = flags & LEX_RUST;
    b32 cs    = flags & LEX_CSHARP;
    b32 kt    = flags & LEX_KOTLIN;
    b32 swift = flags & LEX_SWIFT;
    b32 bol   = 1;         // nothing but whitespace so far on this line
    b32 value = 0;         // last token was an operand
    b32 pp    = 0;         // inside a preprocessor directive
    i32 depth = 0;         // brace depth
    i32 paren = 0;         // parenthesis depth
    b32 prev  = 0;         // last token was a name, or "name *"
    i32 next  = HL_PLAIN;  // class for a name following a def or tdef
    i32 tdef  = -1;        // brace depth of a typedef in progress
    iz  defat = -1;        // position of a name defined further on
    i32 attr  = 0;         // bracket depth in a Rust attribute
    Str known[16];         // type names declared so far
    i32 nknown = 0;

    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];

        if (c == '\n') {
            if (pp && hlat(s, i-1)!='\\') {
                pp   = 0;
                prev = 0;
            }
            bol  = 1;
            next = HL_PLAIN;
            prev &= !whitespace(hlat(s, i+1));  // "type\nname(" only unindented
            x->i++;
            continue;
        } else if (whitespace(c)) {
            x->i++;
            continue;
        }
        b32 first = bol;
        i32 want  = next;
        bol  = 0;
        next = HL_PLAIN;

        if (hlhas(s, i, l->open)) {
            iz end = find(cuthead(s, i+l->open.len), l->close);
            end = end<0 ? s.len : i+l->open.len+end+l->close.len;
            hltoken(x, HL_COMMENT, rust||kt||swift ? hlnested(s, i) : end);
            continue;
        }

        if (hlhas(s, i, l->comment) || hlhas(s, i, l->comment2) ||
                ((flags & LEX_VIM) && c=='"' && first)) {
            hltoken(x, HL_COMMENT, hleol(s, i));
            continue;
        }

        if ((flags & LEX_CPP) && c=='#' && first) {
            iz  beg = hlblank(s, i+1);
            iz  end = hlidend(s, beg);
            Str dir = span(s.data+beg, s.data+end);
            hltoken(x, HL_PREPROC, end);
            pp   = 1;
            prev = 0;
            if (dir=="include" || dir=="import") {
                iz j = hlblank(s, end);
                iz k = j;
                for (; k<s.len && s.data[k]!='>' && s.data[k]!='\n'; k++) {}
                if (hlat(s, j)=='<' && hlat(s, k)=='>') {
                    x->i = j;
                    hltoken(x, HL_STRING, k+1);
                }
            } else if (dir == "define") {
                next = HL_FUNC;
            }
            continue;
        }

        if ((flags & LEX_AT) && c=='@' && hlidstart(hlat(s, i+1))) {
            iz end = hlidend(s, i+1);
            if (!hlword(l->keywords, span(s.data+i+1, s.data+end), fold)) {
                while (hlat(s, end)=='.' && hlidstart(hlat(s, end+1))) {
                    end = hlidend(s, end+1);
                }
                hltoken(x, HL_PREPROC, end);
                value = prev = 0;
                continue;
            }
        }

        b32 perl = flags & LEX_PERL;
        if (((flags & LEX_DOLLAR) && c=='$') ||
                (perl && (c=='@' || (c=='%' && !value)))) {
            iz j = i + 1;
            if (perl && c=='$') {
                for (; hlat(s, j)=='$'; j++) {}
                j += hlat(s, j)=='#';
            }
            iz end = hlidend(s, j);
            if (perl && c=='$' && end==j && hlin(hlat(s, j), "/\\,;.!@&")) {
                end = j + 1;
            }
            if (end > j) {
                hltoken(x, HL_VAR, end);
                value = prev = 1;
                continue;
            }
        }

        if ((flags & LEX_SYMBOL) && c==':' && hlidstart(hlat(s, i+1)) &&
                !hlidchar(hlat(s, i-1)) && hlat(s, i-1)!=':') {
            hltoken(x, HL_VAR, hlidend(s, i+1));
            value = 1;
            continue;
        }

        if ((flags & LEX_VIM) && c=='<' && letter(hlat(s, i+1))) {
            iz end = i + 1;
            for (; end<s.len && (alnum(s.data[end]) || s.data[end]=='-'); end++) {}
            if (hlat(s, end) == '>') {
                hltoken(x, HL_VAR, end+1);
                continue;
            }
        }

        if ((flags & LEX_TRANSPOSE) && c=='\'' &&
                (hlidchar(hlat(s, i-1)) || hlin(hlat(s, i-1), ")]}.'"))) {
            x->i++;
            value = 1;
            continue;
        }

        // An attribute's class is around whatever tokens it holds
        if (rust && !attr && (hlhas(s, i, "#[") || hlhas(s, i, "#!["))) {
            hlopen(x, HL_PREPROC);
            x->i += hlat(s, i+1)=='!' ? 3 : 2;
            attr  = 1;
            continue;
        } else if (attr && (c=='[' || c==']')) {
            x->i++;
            attr += c=='[' ? 1 : -1;
            if (!attr) hlclose(x);
            continue;
        }

        // A quote is a character's only if another follows the character
        if (rust && c=='\'' && hlat(s, i+1)!='\\' &&
                (i+1>=s.len || hlat(s, hlcharend(s, i+1))!='\'')) {
            iz end = hlidstart(hlat(s, i+1)) ? hlidend(s, i+1) : i;
            hltoken(x, HL_VAR, end);  // lifetime or loop label
            x->i += end == i;
            continue;
        }

        if (cs && hlin(c, "\"$@")) {
            iz end = hlcsstring(s, i, l);
            if (end) {
                hltoken(x, HL_STRING, end);
                value = 1;
                prev  = 0;
                continue;
            } else if (c=='@' && hlidstart(hlat(s, i+1))) {
                x->i  = hlidend(s, i+1);  // @class: a name, no keyword
                value = prev = 1;
                continue;
            }
        }

        if (swift && c=='#') {
            iz raw = hlrawstring(s, i);
            iz end = hlidend(s, i+1);
            if (raw || end>i+1) {
                hltoken(x, raw ? HL_STRING : HL_PREPROC, raw ? raw : end);
                continue;
            }
        }

        if ((kt || swift) && c=='`') {
            iz end = i + 1;
            for (; end<s.len && s.data[end]!='`' && s.data[end]!='\n'; end++) {}
            end += hlat(s, end) == '`';
            hltoken(x, i==defat ? (i32)HL_FUNC : want, end);
            continue;
        }

        if (hlin(c, l->quotes)) {
            iz  end = hlstring(s, i, l);
            b32 key = (flags & LEX_KEYS) && hlat(s, hlblank(s, end))==':';
            hltoken(x, key ? HL_VAR : HL_STRING, end);
            value = 1;
            prev  = 0;
            continue;
        }

        // Rust's and Swift's floats have a digit first, and x.0 is a field
        if (digit(c) || (c=='.' && !rust && !swift && digit(hlat(s, i+1)) && hlat(s, i-1)!='.')) {
            hltoken(x, HL_NUMBER, hlnumber(s, i));
            value = 1;
            prev  = 0;
            continue;
        }

        if ((flags & LEX_BASIC) && c=='&' && lowercase(hlat(s, i+1))=='h' &&
                hlhex(hlat(s, i+2))) {
            iz end = i + 2;
            for (; end<s.len && hlhex(s.data[end]); end++) {}
            hltoken(x, HL_NUMBER, end + (hlat(s, end)=='&'));
            value = 1;
            continue;
        }

        if (hlidstart(c) || ((flags & LEX_IDDOLLAR) && c=='$')) {
            iz end = i;
            for (; end < s.len; end++) {
                u8  d    = s.data[end];
                b32 more = (d=='$' && (flags & LEX_IDDOLLAR)) ||
                           (d=='-' && (flags & LEX_VIM));  // utf-8
                if (!hlidchar(d) && !more) break;
            }
            if ((flags & LEX_BASIC) && hlin(hlat(s, end), "$%&!#")) {
                end++;
            }
            Str word = span(s.data+i, s.data+end);

            if (rust && hlmember(HLWORDS(rustraws), word)) {
                iz raw = hlrawstring(s, end);
                if (raw) {
                    hltoken(x, HL_STRING, raw);
                    continue;
                } else if (word=="r" && hlat(s, end)=='#' && hlidstart(hlat(s, end+1))) {
                    end  = hlidend(s, end+1);  // r#type: a name, no keyword
                    word = span(s.data+i, s.data+end);
                }
            }

            if (hlin(hlat(s, end), l->quotes) && hlmember(l->prefixes, word)) {
                hltoken(x, HL_STRING, hlstring(s, end, l));
                value = 1;
                prev  = 0;
                continue;
            }

            if ((flags & LEX_BASIC) && hlword(HLWORDS(basicrem), word, 1)) {
                hltoken(x, HL_COMMENT, hleol(s, i));
                continue;
            }

            // A name after a period is a member, never a keyword
            // (but for Rust's .await)
            b32 member  = hlat(s, i-1)=='.' && hlat(s, i-2)!='.' &&
                          !(rust && word=="await");
            // nor is a Swift argument's label, but for a case's default:
            b32 label = swift && paren && hlat(s, end)==':' && !(word=="default");
            if (swift && paren && !label && hlat(s, end)==' ') {  // (in x: T)
                iz j = i - 1;
                for (; hlat(s, j)==' ' || hlat(s, j)=='\n'; j--) {}
                label = hlin(hlat(s, j), "(,") && hlidstart(hlat(s, end+1)) &&
                        hlat(s, hlidend(s, end+1))==':';
            }
            b32 keyword = !member && !label && (hlword(l->keywords, word, fold) ||
                          (hlword(l->soft, word, fold) && hlsoft(s, end)));
            iz  open    = hlblank(s, end);
            if (cs && hlat(s, end)=='<') {
                iz args = hltypeargs(s, end);
                open = args ? args : open;
            }
            u8  after   = hlat(s, open);
            b32 call    = after == '(';
            b32 isknown = 0;
            for (i32 k = 0; k<nknown && !isknown; k++) {
                isknown = known[k] == word;
            }
            want = i==defat ? HL_FUNC : want;
            i32 cls = HL_PLAIN;
            if (keyword) {
                cls = HL_KEYWORD;
                if (hlword(l->defs, word, fold)) {
                    next = HL_FUNC;
                    if ((flags & LEX_OUTPUTS) && first) {
                        // function [a, b] = name(...)
                        iz eq = end;
                        for (; eq<s.len && !hlin(s.data[eq], "=(\n"); eq++) {}
                        if (hlat(s, eq) == '=') {
                            next  = HL_PLAIN;
                            defat = hlblank(s, eq+1);
                        }
                    }
                } else if (hlword(l->tdefs, word, fold)) {
                    next = HL_TYPE;
                } else if (kt && word=="fun") {
                    defat = hlfunname(s, end);
                }
            } else if (want != HL_PLAIN) {
                cls = want;
            } else if (member) {
                // plain
            } else if (isknown || hlword(l->types, word, fold)) {
                cls = HL_TYPE;
            } else if ((flags & LEX_TSUFFIX) && word.len>2 && endswith(word, "_t")) {
                cls = HL_TYPE;
            } else if ((flags & LEX_CAMEL) && !call && hlcamel(word)) {
                cls = HL_TYPE;
            } else if ((flags & LEX_CTORS) && hlcamel(word)) {
                cls = HL_TYPE;
            } else if ((flags & LEX_GENERICS) && !call && word.len==1 &&
                       word[0]>='A' && word[0]<='Z') {
                cls = HL_TYPE;
            }
            if (rust && !member && hlat(s, end)=='!' && hlat(s, end+1)!='=') {
                cls = keyword ? cls : HL_PREPROC;  // macro!
                end++;
            }
            // "type name(" declares a function at file scope (or in a
            // class, with METHODS), but not inside parentheses, nor when
            // the parenthesis holds an expression: C++ "Guard g(&lock)"
            u8  arg    = hlat(s, hlblank(s, open+1));
            b32 params = !digit(arg) && !hlin(arg, "&*!-\"'");
            b32 scope  = !depth || (flags & LEX_METHODS);
            if (cls==HL_PLAIN && (flags & LEX_FUNCDEF) && call && prev &&
                    params && scope && !paren && !pp && !member) {
                cls = HL_FUNC;
            }

            // Remember declared types: typedef names ("typedef ... T;"),
            // and in C++ also class names and template parameters.
            if (keyword && word=="typedef") {
                tdef = depth;
            }
            b32 declared = (want==HL_TYPE && (flags & LEX_CLASSES)) ||
                           (cls==HL_PLAIN && tdef==depth && !paren && hlin(after, ";,"));
            if (declared && !keyword && !isknown && nknown<countof(known)) {
                known[nknown++] = word;
            }
            cls = declared && !keyword ? HL_TYPE : cls;
            hltoken(x, cls, end);
            value = !keyword || hlmember(HLWORDS(valuekeywords), word);
            prev  = !keyword;
            continue;
        }

        // Operators and punctuation
        // (but JSX has </tag> and />)
        b32 tag = (flags & LEX_IDDOLLAR) && (hlat(s, i-1)=='<' || hlat(s, i+1)=='>');
        if (c=='/' && (flags & LEX_REGEX) && !value && !tag) {
            iz end = hlregex(s, i);
            if (end) {
                hltoken(x, HL_STRING, end);
                value = 1;
                prev  = 0;
                continue;
            }
        }
        if (!pp && c=='{') {
            depth++;
        } else if (!pp && c=='}') {
            depth -= depth > 0;
        } else if (c==';' && tdef==depth) {
            tdef = -1;
        } else if (!pp && c=='(') {
            paren++;
        } else if (!pp && c==')') {
            paren -= paren > 0;
        } else if (c==':' && hlat(s, i+1)==':') {
            x->i += 2;  // scope operator: keep prev for Class::method(
            value = 0;
            continue;
        }
        // Keep prev through a pointer declarator, but not multiplication
        // (spaced both sides), and through the end of template arguments
        // as in "span<T> f(", but not a comparison (space before).
        b32 lspace = hlin(hlat(s, i-1), " \t");
        b32 rspace = hlin(hlat(s, i+1), " \t");
        b32 ptr    = c=='*' && !(lspace && rspace);
        b32 targs  = c=='>' && !lspace && (rspace || hlat(s, i+1)=='>');
        // C# has "int? f(" and "int[] f("
        b32 suffix = cs && !lspace && ((c=='?' && rspace) ||
                     hlhas(s, i, "[]") || (c==']' && hlat(s, i-1)=='['));
        prev  = prev && (ptr || targs || suffix);
        value = c==')' || c==']';
        x->i++;
    }
}


// Lisp family: Emacs Lisp, Common Lisp, Scheme, Clojure, WebAssembly text

static b32 hllispdelim(u8 c)
{
    return whitespace(c) || hlin(c, "()[]{}\";'`,");
}

static iz hllispsym(Str s, iz i)  // end of the symbol at s[i]
{
    for (; i<s.len && !hllispdelim(s.data[i]); i++) {
        i += s.data[i] == '\\';  // escaped character
    }
    return i<s.len ? i : s.len;
}

static iz hllispstr(Str s, iz i)  // end of the string at s[i]
{
    for (iz j = i+1; j < s.len; j++) {
        if (s.data[j] == '\\') {
            j++;
        } else if (s.data[j] == '"') {
            return j + 1;
        }
    }
    return s.len;
}

static b32 hllispnum(Str w)
{
    iz i = 0;
    iz n = 0;  // digits
    i += w.len && (w[0]=='+' || w[0]=='-');
    for (; i<w.len && digit(w[i]); i++, n++) {}
    if (i<w.len && w[i]=='.') {
        for (i++; i<w.len && digit(w[i]); i++, n++) {}
    }
    if (n && i<w.len && lowercase(w[i])=='e') {
        i++;
        i += i<w.len && (w[i]=='+' || w[i]=='-');
        iz e = i;
        for (; i<w.len && digit(w[i]); i++) {}
        n *= i > e;
    } else if (n && i<w.len && w[i]=='/') {  // ratio
        iz d = ++i;
        for (; i<w.len && digit(w[i]); i++) {}
        n *= i > d;
    }
    return n && i==w.len;
}

static void lexlisp(Hl *x, HlLang *l)
{
    Str s    = x->s;
    b32 wat  = l->flags & LEX_WAT;
    b32 head = 0;         // next symbol is the head of a form
    i32 next = HL_PLAIN;  // class for the next symbol

    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (whitespace(c)) {
            x->i++;
            continue;
        }
        b32 ishead = head;
        i32 want   = next;
        head = 0;
        next = HL_PLAIN;

        if (c == ';') {
            hltoken(x, HL_COMMENT, hleol(s, i));

        } else if (wat && c=='(' && hlat(s, i+1)==';') {  // (; nesting ;)
            iz  j    = i;
            i32 nest = 0;
            while (j < s.len) {
                if (s.data[j]=='(' && hlat(s, j+1)==';') {
                    nest++;
                    j += 2;
                } else if (s.data[j]==';' && hlat(s, j+1)==')') {
                    j += 2;
                    if (!--nest) break;
                } else {
                    j++;
                }
            }
            hltoken(x, HL_COMMENT, j);

        } else if (c == '(') {
            head = 1;
            next = want==HL_FUNC ? HL_FUNC : HL_PLAIN;  // (define (name ...
            x->i++;

        } else if (c == '"') {
            hltoken(x, HL_STRING, hllispstr(s, i));

        } else if (c=='\'' || c=='`' || c==',') {
            iz j = i + 1 + (c==',' && hlat(s, i+1)=='@');
            iz end = hllispsym(s, j);
            if (c=='\'' && end>j) {
                hltoken(x, HL_VAR, end);  // 'symbol
            } else {
                x->i = j;
            }

        } else if (c == '#') {
            u8  d   = hlat(s, i+1);
            iz  end = hllispsym(s, i+1);
            Str w   = span(s.data+i+1, s.data+end);
            if (d=='\'' || d==':') {  // #'function #:uninterned
                end = hllispsym(s, i+2);
                hltoken(x, end>i+2 ? HL_VAR : HL_PLAIN, end);
            } else if (d == '\\') {  // #\c
                end = i+2<s.len ? hllispsym(s, hlcharend(s, i+2)) : s.len;
                hltoken(x, HL_STRING, end);
            } else if (d == '"') {  // #"regex"
                hltoken(x, HL_STRING, hllispstr(s, i+1));
            } else if (w=="t" || w=="f" || w=="true" || w=="false") {
                hltoken(x, HL_KEYWORD, end);
            } else if (w.len>1 && hlin(lowercase(d), "box")) {
                b32 ok = 1;
                for (iz k = 1; k < w.len; k++) {
                    ok &= hlhex(w[k]) || (k==1 && (w[k]=='-' || w[k]=='+'));
                }
                hltoken(x, ok ? HL_NUMBER : HL_PLAIN, ok ? end : i+1);
            } else {
                x->i++;
            }

        } else if ((l->flags & LEX_ELISP) && c=='?' && i+1<s.len) {  // ?c
            iz j = i + 1;
            j += s.data[j]=='\\' && j+1<s.len;
            hltoken(x, HL_STRING, hlcharend(s, j));

        } else if (hlin(c, ")[]{}")) {
            x->i++;

        } else {
            iz  end = hllispsym(s, i);
            end += end == i;  // lone backslash
            Str w   = span(s.data+i, s.data+end);
            i32 cls = HL_PLAIN;
            if (hllispnum(w)) {
                cls = HL_NUMBER;
            } else if (c == ':') {
                cls = HL_VAR;  // :keyword
            } else if (wat && c=='$') {
                cls = want==HL_FUNC ? HL_FUNC : HL_VAR;
            } else if (ishead && hlmember(wat ? HLWORDS(watdefs) : HLWORDS(lispdefs), w)) {
                cls  = HL_KEYWORD;
                next = HL_FUNC;
            } else if (ishead && (wat || hlmember(HLWORDS(lispheads), w))) {
                cls = HL_KEYWORD;
            } else if (want == HL_FUNC) {
                cls = HL_FUNC;
            } else if (wat) {
                cls = hlmember(HLWORDS(wattypes), w) ? HL_TYPE : HL_PLAIN;
            } else if (w=="t" || w=="nil" || w=="true" || w=="false") {
                cls = HL_KEYWORD;
            } else if (c=='&' && w.len>1) {
                cls = HL_KEYWORD;  // &optional
            }
            hltoken(x, cls, end);
        }
    }
}


// Assembly: NASM (Intel), GNU as (AT&T), AArch64

static b32 hlasmchar(u8 c)
{
    return hlidchar(c) || c=='.' || c=='@' || c=='?';
}

static b32 hlx86reg(Str w)  // lowercase
{
    static Str numbered[] = {"xmm", "ymm", "zmm", "mm", "st", "cr", "dr", "k", "r"};
    if (hlmember(HLWORDS(x86regs), w)) {
        return 1;
    }
    for (iz p = 0; p < countof(numbered); p++) {
        if (!startswith(w, numbered[p])) {
            continue;
        }
        Str rest = cuthead(w, numbered[p].len);
        iz  n    = 0;
        for (; n<rest.len && n<3 && digit(rest[n]); n++) {}
        rest = cuthead(rest, n);
        b32 size = numbered[p]=="r" && rest.len==1 && hlin(rest[0], "bwdl");  // r8d
        if (n && n<3 && (!rest.len || size)) {
            return 1;
        }
    }
    return 0;
}

static b32 hla64reg(Str w)  // lowercase
{
    if (hlmember(HLWORDS(a64regs), w)) {
        return 1;
    } else if (w.len<2 || w.len>3 || !hlin(w[0], "xwvqdshb")) {
        return 0;
    }
    for (iz i = 1; i < w.len; i++) {
        if (!digit(w[i])) return 0;
    }
    return 1;
}

static void lexasm(Hl *x, HlLang *l)
{
    Str s    = x->s;
    b32 nasm = l->flags & LEX_NASM;
    b32 att  = l->flags & LEX_ATT;
    b32 arm  = l->flags & LEX_ARM;
    b32 stmt = 1;         // expecting a label or mnemonic
    i32 next = HL_PLAIN;  // class for the next name

    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (c == '\n') {
            stmt = hlat(s, i-1) != '\\';
            next = HL_PLAIN;
            x->i++;
            continue;
        } else if (whitespace(c)) {
            x->i++;
            continue;
        }
        b32 start = stmt;
        i32 want  = next;
        stmt = 0;
        next = HL_PLAIN;

        b32 comment = att ? c=='#' : c==';';
        comment |= !nasm && c=='/' && hlat(s, i+1)=='/';
        if (comment) {
            hltoken(x, HL_COMMENT, hleol(s, i));

        } else if (c=='/' && hlat(s, i+1)=='*' && !nasm) {
            iz end = find(cuthead(s, i+2), "*/");
            hltoken(x, HL_COMMENT, end<0 ? s.len : i+2+end+2);

        } else if (c == ';') {  // GNU as statement separator
            stmt = 1;
            x->i++;

        } else if (c=='\'' && !nasm) {  // GNU as character: 'c or 'c'
            iz end = i + 1 + (hlat(s, i+1)=='\\');
            end = end<s.len && s.data[end]!='\n' ? hlcharend(s, end) : end;
            hltoken(x, HL_STRING, end + (hlat(s, end)=='\''));

        } else if (c=='"' || c=='\'' || (c=='`' && nasm)) {
            iz end = i + 1;
            for (; end<s.len && s.data[end]!=c && s.data[end]!='\n'; end++) {
                end += s.data[end]=='\\' && end+1<s.len && s.data[end+1]!='\n';
            }
            hltoken(x, HL_STRING, end + (hlat(s, end)==c));

        } else if (c=='%' && hlidstart(hlat(s, i+1)) && (att || start)) {
            iz  end = hlidend(s, i+1);
            Str dir = span(s.data+i+1, s.data+end);
            b32 def = dir=="define" || dir=="xdefine" || dir=="assign" || dir=="macro";
            if (nasm && def) {
                next = HL_FUNC;
            }
            hltoken(x, att ? HL_VAR : HL_PREPROC, end);  // %reg or %directive

        } else if (((att && c=='$') || (arm && c=='#')) &&
                (digit(hlat(s, i+1)) || (hlat(s, i+1)=='-' && digit(hlat(s, i+2))))) {
            iz j = i + 1 + (hlat(s, i+1)=='-');
            hltoken(x, HL_NUMBER, hlnumber(s, j));  // immediate

        } else if (digit(c)) {
            iz  end = hlnumber(s, i);
            iz  n   = i;
            for (; n<end && digit(s.data[n]); n++) {}
            b32 label = !nasm && start && hlat(s, end)==':' && n==end;
            b32 ref   = !nasm && n==end-1 && hlin(s.data[n], "bf");  // 1f, 0b
            hltoken(x, label||ref ? HL_FUNC : HL_NUMBER, end);
            if (label) {
                x->i++;  // colon
                stmt = 1;
            }

        } else if (hlasmchar(c) && !digit(c)) {
            iz end = i;
            for (; end < s.len; end++) {
                u8 d = s.data[end];
                if (!hlasmchar(d) && !(nasm && d=='$')) break;
            }
            Str w = span(s.data+i, s.data+end);
            u8  tmp[32];
            Str lw = {tmp, w.len<countof(tmp) ? w.len : 0};
            for (iz k = 0; k < lw.len; k++) {
                tmp[k] = lowercase(w[k]);
            }

            i32 cls = HL_PLAIN;
            if (start && hlat(s, end)==':') {
                hltoken(x, HL_FUNC, end);
                x->i++;  // colon
                stmt = 1;
                continue;
            } else if (start) {
                cls  = HL_KEYWORD;
                stmt = hlmember(HLWORDS(asmprefixes), lw);
                if ((!nasm && c=='.') || (nasm && hlmember(HLWORDS(nasmdirectives), lw))) {
                    cls = HL_PREPROC;
                }
            } else if (want == HL_FUNC) {
                cls = HL_FUNC;
            } else if (nasm ? hlx86reg(lw) : (arm && hla64reg(lw))) {
                cls = HL_VAR;
            } else if (nasm && hlmember(HLWORDS(nasmsizes), lw)) {
                cls = HL_TYPE;
            }
            hltoken(x, cls, end);

        } else {
            x->i++;
        }
    }
}


// Shell: sh and bash

enum { HL_SHDEPTH = 8 };  // limit on nested $( ) substitutions

static b32 hlshword(u8 c)
{
    return !whitespace(c) && !hlin(c, "'\"`$;|&()<>\\");
}

static void hlshcode(Hl *x, i32 depth, b32 nested);

// A $ expansion at the scan position.
static void hlshdollar(Hl *x, i32 depth)
{
    Str s = x->s;
    iz  i = x->i;
    u8  d = hlat(s, i+1);
    if (d == '{') {
        iz  end  = i + 1;
        i32 nest = 0;
        for (; end < s.len; end++) {
            nest += s.data[end]=='{';
            if (s.data[end]=='}' && !--nest) {
                end++;
                break;
            }
        }
        hltoken(x, HL_VAR, end<s.len ? end : s.len);
    } else if (d=='(' && depth<HL_SHDEPTH) {
        hltoken(x, HL_VAR, i+2);
        hlshcode(x, depth+1, 1);
        if (hlat(s, x->i) == ')') {
            hltoken(x, HL_VAR, x->i+1);
        }
    } else if (hlidstart(d)) {
        hltoken(x, HL_VAR, hlidend(s, i+1));
    } else if (digit(d) || hlin(d, "@*#?$!-")) {
        hltoken(x, HL_VAR, i+2);
    } else {
        x->i++;
    }
}

static void hlshquote(Hl *x, i32 depth)  // "double-quoted string"
{
    Str s = x->s;
    hlopen(x, HL_STRING);
    for (x->i++; x->i < s.len;) {
        u8 c = s.data[x->i];
        if (c == '\\') {
            x->i += 1 + (x->i+1 < s.len);
        } else if (c == '"') {
            x->i++;
            break;
        } else if (c == '$') {
            hlshdollar(x, depth);
        } else {
            x->i++;
        }
    }
    hlclose(x);
}

// Lex shell code, returning early at an unmatched ")" when nested.
static void hlshcode(Hl *x, i32 depth, b32 nested)
{
    Str s      = x->s;
    i32 parens = 0;
    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (c=='#' && (!i || whitespace(s.data[i-1]) || hlin(s.data[i-1], ";|&("))) {
            hltoken(x, HL_COMMENT, hleol(s, i));
        } else if (c == '\\') {
            x->i += 1 + (i+1 < s.len);
        } else if (c=='\'' || c=='`') {
            iz end = i + 1;
            for (; end<s.len && s.data[end]!=c; end++) {}
            hltoken(x, HL_STRING, end + (end<s.len));
        } else if (c == '"') {
            hlshquote(x, depth);
        } else if (c == '$') {
            hlshdollar(x, depth);
        } else if (c == '(') {
            parens++;
            x->i++;
        } else if (c == ')') {
            if (nested && !parens) {
                return;
            }
            parens--;
            x->i++;
        } else if (hlshword(c)) {
            iz end = i;
            for (; end<s.len && hlshword(s.data[end]); end++) {}
            iz name = hlidend(s, i);
            if (hlidstart(c) && hlat(s, name)=='=') {
                hltoken(x, HL_VAR, name);  // NAME=value
            } else if (hlmember(HLWORDS(shkeywords), span(s.data+i, s.data+end))) {
                hltoken(x, HL_KEYWORD, end);
            }
            x->i = end;
        } else {
            x->i++;
        }
    }
}

static void lexsh(Hl *x, HlLang *)
{
    hlshcode(x, 0, 0);
}


// PowerShell

static void hlpscode(Hl *x, i32 depth, b32 nested);

// A $ variable or $( ) at the scan position.
static void hlpsdollar(Hl *x, i32 depth)
{
    Str s = x->s;
    iz  i = x->i;
    u8  d = hlat(s, i+1);
    if (d == '{') {
        iz end = i + 2;
        for (; end<s.len && s.data[end]!='}' && s.data[end]!='\n'; end++) {}
        hltoken(x, HL_VAR, end + (hlat(s, end)=='}'));
    } else if (d=='(' && depth<HL_SHDEPTH) {
        hltoken(x, HL_VAR, i+2);
        hlpscode(x, depth+1, 1);
        if (hlat(s, x->i) == ')') {
            hltoken(x, HL_VAR, x->i+1);
        }
    } else if (hlidchar(d)) {
        iz end = hlidend(s, i+1);
        if (hlat(s, end)==':' && hlidstart(hlat(s, end+1))) {
            end = hlidend(s, end+1);  // $env:PATH
        }
        hltoken(x, HL_VAR, end);
    } else if (hlin(d, "$?^")) {
        hltoken(x, HL_VAR, i+2);
    } else {
        x->i++;
    }
}

// A "string" or, when here, a @"here-string"@ closed on its own line.
static void hlpsquote(Hl *x, i32 depth, b32 here)
{
    Str s = x->s;
    hlopen(x, HL_STRING);
    for (x->i += here ? 2 : 1; x->i < s.len;) {
        iz i = x->i;
        u8 c = s.data[i];
        if (c == '`') {
            x->i += 1 + (i+1 < s.len);
        } else if (c == '$') {
            hlpsdollar(x, depth);
        } else if (here && hlhas(s, i, "\n\"@")) {
            x->i += 3;
            break;
        } else if (!here && c=='"') {
            x->i++;
            if (hlat(s, i+1) != '"') break;
            x->i++;
        } else {
            x->i++;
        }
    }
    hlclose(x);
}

// Lex PowerShell, returning early at an unmatched ")" when nested.
static void hlpscode(Hl *x, i32 depth, b32 nested)
{
    Str s      = x->s;
    i32 parens = 0;
    i32 next   = HL_PLAIN;  // class for a name following a def
    while (x->i < s.len) {
        iz  i     = x->i;
        u8  c     = s.data[i];
        u8  last  = hlat(s, i-1);
        b32 start = !hlidchar(last) && last!='-';
        if (whitespace(c)) {
            next = c=='\n' ? (i32)HL_PLAIN : next;
            x->i++;
            continue;
        }
        i32 want = next;
        next = HL_PLAIN;
        if (hlhas(s, i, "<#")) {
            iz end = find(cuthead(s, i+2), "#>");
            hltoken(x, HL_COMMENT, end<0 ? s.len : i+2+end+2);
        } else if (c=='#' && start) {
            hltoken(x, HL_COMMENT, hleol(s, i));
        } else if (c == '`') {
            x->i += 1 + (i+1 < s.len);
        } else if (hlhas(s, i, "@'")) {
            iz end = find(cuthead(s, i+2), "\n'@");
            hltoken(x, HL_STRING, end<0 ? s.len : i+2+end+3);
        } else if (c == '\'') {  // a doubled quote is as another string
            iz end = i + 1;
            for (; end<s.len && s.data[end]!='\''; end++) {}
            hltoken(x, HL_STRING, end + (end<s.len));
        } else if (c=='"' || hlhas(s, i, "@\"")) {
            hlpsquote(x, depth, c=='@');
        } else if (c == '$') {
            hlpsdollar(x, depth);
        } else if (c=='@' && hlidstart(hlat(s, i+1))) {
            hltoken(x, HL_VAR, hlidend(s, i+1));  // splatting
        } else if (c == '(') {
            parens++;
            x->i++;
        } else if (c == ')') {
            if (nested && !parens) {
                return;
            }
            parens--;
            x->i++;
        } else if (c=='[' && !hlidchar(last) && !hlin(last, ")}\"'") &&
                   hlidstart(hlat(s, i+1))) {
            iz end = i + 1;
            for (; hlidchar(hlat(s, end)) || hlat(s, end)=='.'; end++) {}
            x->i++;
            hltoken(x, hlin(hlat(s, end), "[](,") ? HL_TYPE : HL_PLAIN, end);
        } else if (c=='-' && start && letter(hlat(s, i+1))) {
            iz  end = hlidend(s, i+1);
            b32 op  = hlword(HLWORDS(psoperators), span(s.data+i+1, s.data+end), 1);
            hltoken(x, op ? HL_KEYWORD : HL_PLAIN, end);  // else a parameter
        } else if (digit(c) && start) {
            hltoken(x, HL_NUMBER, hlnumber(s, i));
        } else if (hlidchar(c)) {
            iz end = i;  // cmdlets are Verb-Noun
            for (; end<s.len && (hlidchar(s.data[end]) || s.data[end]=='-'); end++) {}
            Str w       = span(s.data+i, s.data+end);
            b32 plain   = hlin(last, ".:-") || hlat(s, hlblank(s, end))=='=';
            b32 keyword = !plain && hlword(HLWORDS(pskeywords), w, 1);
            hltoken(x, keyword ? (i32)HL_KEYWORD : want, end);
            if (keyword && hlword(HLWORDS(psdefs), w, 1)) {
                next = HL_FUNC;
            }
        } else {
            x->i++;
        }
    }
}

static void lexps(Hl *x, HlLang *)
{
    hlpscode(x, 0, 0);
}


// CSS, and SCSS and Less, which have a line comment

static iz hlcssname(Str s, iz i)  // end of the name at s[i], if any
{
    for (; i<s.len && (hlidchar(s.data[i]) || s.data[i]=='-'); i++) {}
    return i;
}

static b32 hlcssstart(Str s, iz i)  // does a name start at s[i]?
{
    u8 d = hlat(s, i+1);
    return hlidstart(hlat(s, i)) || (hlat(s, i)=='-' && (hlidstart(d) || d=='-'));
}

static iz hlcssstring(Str s, iz i)
{
    for (iz j = i+1; j < s.len; j++) {
        if (s.data[j] == '\\') {
            j++;
        } else if (s.data[j]==s.data[i] || s.data[j]=='\n') {
            return j + (s.data[j]!='\n');
        }
    }
    return s.len;
}

// End of the comment, string or #{interpolation} at s[i], or i if none.
static iz hlcssskip(Str s, iz i, Str comment)
{
    if (hlhas(s, i, "/*")) {
        iz end = find(cuthead(s, i+2), "*/");
        return end<0 ? s.len : i+2+end+2;
    } else if (hlhas(s, i, comment) && hlat(s, i-1)!=':') {
        return hleol(s, i);
    } else if (hlin(hlat(s, i), "\"'")) {
        return hlcssstring(s, i);
    } else if (hlhas(s, i, "#{")) {
        iz end = find(cuthead(s, i), "}");
        return end<0 ? s.len : i+end+1;
    }
    return i;
}

// Is the statement at s[i] a selector, rather than a declaration? What
// ends it tells: "a:hover {" or "color: red;".
static b32 hlcssselector(Str s, iz i, Str comment)
{
    b32 colon = 0;
    i32 paren = 0;
    for (iz j = i; j < s.len;) {
        iz end = hlcssskip(s, j, comment);
        if (end > j) {
            j = end;
            continue;
        }
        u8 c = s.data[j++];
        paren += c=='(' ? 1 : c==')' ? -1 : 0;
        if (c == '{') {
            return 1;
        } else if (c=='}' || (c==';' && paren<=0)) {
            return 0;
        }
        colon |= c==':';
    }
    return !colon || hlin(hlat(s, i), ".#&*:[>");  // cut short
}

static void lexcss(Hl *x, HlLang *l)
{
    Str s    = x->s;
    b32 stmt = 1;         // at the start of a statement
    b32 sel  = 0;         // in a selector
    b32 prop = 0;         // before a declaration's colon
    b32 attr = 0;         // in a selector's [attribute]
    i32 next = HL_PLAIN;  // class for a name following a def
    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (whitespace(c)) {
            x->i++;
            continue;
        }

        iz skip = hlcssskip(s, i, l->comment);
        if (skip > i) {
            i32 cls = c=='/' ? HL_COMMENT : c=='#' ? HL_VAR : HL_STRING;
            if (stmt && c=='#') {
                sel  = hlcssselector(s, i, l->comment);
                prop = !sel;
                stmt = 0;
            }
            hltoken(x, cls, skip);
            continue;
        }

        if (hlin(c, "{};")) {
            x->i++;
            stmt = 1;
            sel  = prop = attr = 0;
            next = HL_PLAIN;
            continue;
        }
        if (stmt) {
            sel  = c!='@' && hlcssselector(s, i, l->comment);
            prop = c!='@' && !sel;
            stmt = 0;
        }

        u8 last = hlat(s, i-1);
        if (c=='@' && hlcssstart(s, i+1)) {
            iz  end = hlcssname(s, i+1);
            Str w   = span(s.data+i+1, s.data+end);
            hltoken(x, HL_PREPROC, end);
            next = hlmember(HLWORDS(cssdefs), w) ? HL_FUNC : HL_PLAIN;
        } else if (c=='$' && hlcssstart(s, i+1)) {
            hltoken(x, HL_VAR, hlcssname(s, i+1));
        } else if (sel && hlin(c, ".#%&") && hlcssname(s, i+1)>i+1) {
            x->i += c == '&';
            hltoken(x, HL_FUNC, hlcssname(s, i+1));
        } else if (c=='#' && hlhex(hlat(s, i+1))) {
            hltoken(x, HL_NUMBER, hlcssname(s, i+1));
        } else if (c=='!' && hlidstart(hlat(s, i+1))) {
            hltoken(x, HL_KEYWORD, hlcssname(s, i+1));  // !important
        } else if (digit(c) || (c=='.' && digit(hlat(s, i+1)))) {
            iz end = hlnumber(s, i);
            hltoken(x, HL_NUMBER, end + (hlat(s, end)=='%'));
        } else if (hlcssstart(s, i)) {
            iz  end = hlcssname(s, i);
            Str w   = span(s.data+i, s.data+end);
            i32 cls = next;
            if (next != HL_PLAIN) {
                next = HL_PLAIN;
            } else if (startswith(w, "--") || prop) {
                cls = HL_VAR;
            } else if (sel) {
                cls = attr ? HL_PLAIN : last==':' ? HL_KEYWORD : HL_TYPE;
            } else if (hlmember(HLWORDS(csskeywords), w)) {
                cls = HL_KEYWORD;
            }
            hltoken(x, cls, end);
            iz arg = hlblank(s, end+1);
            if (w=="url" && hlat(s, end)=='(' && !hlin(hlat(s, arg), "\"'$")) {
                x->i = arg<s.len ? arg : s.len;
                for (end = x->i; end<s.len && s.data[end]!=')' && s.data[end]!='\n'; end++) {}
                hltoken(x, HL_STRING, end);
            }
        } else {
            prop &= c != ':';
            attr  = c=='[' || (attr && c!=']');
            x->i++;
        }
    }
}


// Dockerfiles

// End of the instruction at s[i], with its continuation lines and the
// comments among them. A here-document's lines follow it, up to *doc.
static iz hldockend(Str s, iz i, iz *doc)
{
    Str tag = {};
    iz  end = i;
    for (iz beg = i;; beg = end+1) {
        end = hleol(s, beg);
        Str line = trim(span(s.data+beg, s.data+end));
        b32 skip = beg>i && (!line.len || line[0]=='#');
        iz  here = skip ? -1 : find(line, "<<");
        if (here>=0 && !tag.len) {
            iz j = here + 2;
            j += hlat(line, j)=='-';
            j += hlin(hlat(line, j), "\"'");
            if (hlidstart(hlat(line, j))) {
                tag = span(line.data+j, line.data+hlidend(line, j));
            }
        }
        if (end>=s.len || (!skip && !endswith(line, "\\"))) {
            break;
        }
    }
    *doc = end;
    while (tag.len && *doc<s.len) {
        iz beg = *doc + 1;
        *doc = hleol(s, beg);
        if (trim(span(s.data+beg, s.data+*doc)) == tag) {
            break;
        }
    }
    return end;
}

// The arguments of an instruction that isn't a command, up to x->s's end.
static void hldockargs(Hl *x, Str instr)
{
    Str s    = x->s;
    b32 from = equalfold(instr, "from");
    b32 bol  = 0;  // nothing but whitespace so far on this line
    i32 next = HL_PLAIN;
    while (x->i < s.len) {
        iz  i     = x->i;
        u8  c     = s.data[i];
        b32 first = bol;
        bol = c=='\n' || (bol && whitespace(c));
        if (c=='#' && first) {
            hltoken(x, HL_COMMENT, hleol(s, i));
        } else if (c == '"') {
            hlshquote(x, HL_SHDEPTH);
        } else if (c == '\'') {
            iz end = i + 1;
            for (; end<s.len && s.data[end]!=c; end++) {}
            hltoken(x, HL_STRING, end + (end<s.len));
        } else if (c == '$') {
            hlshdollar(x, HL_SHDEPTH);
        } else if (hlshword(c)) {
            iz end = i;
            for (; end<s.len && hlshword(s.data[end]); end++) {}
            Str w    = span(s.data+i, s.data+end);
            iz  name = i;
            for (; hlidchar(hlat(s, name)) || hlin(hlat(s, name), ".-"); name++) {}
            i32 cls = next;
            next = HL_PLAIN;
            if (from && equalfold(w, "as")) {
                cls  = HL_KEYWORD;
                next = HL_FUNC;
            } else if (equalfold(instr, "healthcheck") && equalfold(w, "cmd")) {
                hltoken(x, HL_KEYWORD, end);
                hlshcode(x, 0, 0);
                return;
            } else if (hlidstart(c) && hlat(s, name)=='=') {
                cls = HL_VAR;  // ENV name=value
                end = name;
            } else if (digit(c) && hlnumber(s, i)==end) {
                cls = HL_NUMBER;
            }
            hltoken(x, cls, end);
        } else {
            x->i++;
        }
    }
}

static void lexdocker(Hl *x, HlLang *)
{
    Str s = x->s;
    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (whitespace(c)) {
            x->i++;
            continue;
        } else if (c == '#') {
            hltoken(x, HL_COMMENT, hleol(s, i));
            continue;
        }
        iz  end   = hlidend(s, i);
        Str instr = span(s.data+i, s.data+end);
        hltoken(x, hlword(HLWORDS(dockerwords), instr, 1) ? HL_KEYWORD : HL_PLAIN, end);
        if (equalfold(instr, "onbuild")) {
            continue;  // another instruction follows
        }
        b32 shell = hlword(HLWORDS(dockershell), instr, 1);
        b32 run   = equalfold(instr, "run");
        iz  doc   = 0;
        end = hldockend(s, end, &doc);
        // The shell's lexer sees no further than the instruction
        x->s = takehead(s, run ? doc : end);
        if (shell) {
            hlshcode(x, 0, 0);
        } else {
            hldockargs(x, instr);
        }
        x->s = s;
        hltoken(x, HL_STRING, x->i>doc ? x->i : doc);  // COPY's document
    }
}


// Make: variables, rules, recipes (tab or space indented)

// End of the $ reference at s[i], like $@ or $(CC), not beyond end.
static iz hlmakeref(Str s, iz i, iz end)
{
    u8 open  = hlat(s, i+1);
    u8 close = open=='(' ? ')' : '}';
    iz j     = i + 2;
    if (open=='(' || open=='{') {
        i32 nest = 1;
        for (; j<end && (s.data[j]!=close || --nest); j++) {
            nest += s.data[j] == open;
        }
        j++;
    }
    return j<end ? j : end;
}

// References, comments, and quoted strings up to end.
static void hlmakevalue(Hl *x, iz end)
{
    Str s = x->s;
    while (x->i < end) {
        iz i = x->i;
        u8 c = s.data[i];
        if (c == '$') {
            hltoken(x, HL_VAR, hlmakeref(s, i, end));
        } else if (c=='#' && (i==0 || whitespace(s.data[i-1]))) {
            hltoken(x, HL_COMMENT, end);
        } else if (c=='"' || c=='\'') {
            iz j = i + 1;
            for (; j<end && s.data[j]!=c; j++) {}
            hltoken(x, HL_STRING, j<end ? j+1 : end);
        } else {
            x->i++;
        }
    }
}

// A line outside of recipes. Returns true if it is a rule.
static b32 hlmakeline(Hl *x, iz eol, b32 rule)
{
    Str s    = x->s;
    iz  beg  = hlblank(s, x->i);
    iz  word = beg;
    for (; word<eol && !whitespace(s.data[word]); word++) {}
    x->i = beg;
    if (hlmember(HLWORDS(makedirectives), span(s.data+beg, s.data+word))) {
        hltoken(x, HL_KEYWORD, word);
        hlmakevalue(x, eol);
        return rule;
    }

    // Find the first ':' or '=' outside of references
    iz  sep  = beg;
    i32 nest = 0;
    for (; sep < eol; sep++) {
        u8 c = s.data[sep];
        if (c=='$' && hlin(hlat(s, sep+1), "({")) {
            nest++;
            sep++;
        } else if (nest && hlin(c, ")}")) {
            nest--;
        } else if (!nest && (c==':' || c=='=' || c=='#')) {
            break;
        }
    }
    if (sep==eol || s.data[sep]=='#') {
        hlmakevalue(x, eol);
        return rule;
    }

    u8  c      = s.data[sep];
    b32 assign = c=='=' || hlat(s, sep+1)=='=' || hlhas(s, sep, "::=");
    iz  name   = sep - (c=='=' && sep>beg && hlin(s.data[sep-1], "+?!"));
    for (; name>beg && whitespace(s.data[name-1]); name--) {}
    if (assign) {
        hltoken(x, HL_VAR, name);
        hlmakevalue(x, eol);
        return 0;
    }

    while (x->i < name) {  // targets, like .POSIX or foo-$(V).tar
        iz i = x->i;
        u8 c = s.data[i];
        if (whitespace(c)) {
            x->i++;
            continue;
        } else if (c == '$') {
            hltoken(x, HL_VAR, hlmakeref(s, i, name));
            continue;
        }
        iz  end     = i;
        b32 special = c=='.' && (i==beg || whitespace(s.data[i-1]));
        for (; end<name && !whitespace(s.data[end]) && s.data[end]!='$'; end++) {}
        hltoken(x, special ? HL_PREPROC : HL_FUNC, end);
    }
    x->i = sep;
    hlmakevalue(x, eol);
    return 1;
}

static void lexmake(Hl *x, HlLang *)
{
    Str s    = x->s;
    b32 rule = 0;  // indented lines are recipes
    b32 cont = 0;  // this line continues the previous
    while (x->i < s.len) {
        iz  bol  = x->i;
        iz  eol  = hleol(s, bol);
        Str line = span(s.data+bol, s.data+eol);
        Str text = trimleft(line);
        b32 more = line.len && line[line.len-1]=='\\';
        if (cont || (text.len && text.data!=line.data && (rule || line[0]=='\t'))) {
            hlmakevalue(x, eol);  // recipe or continuation
        } else if (text.len && text[0]=='#') {
            x->i = text.data - s.data;
            hltoken(x, HL_COMMENT, eol);
        } else if (text.len) {
            rule = hlmakeline(x, eol, rule);
        }
        x->i = eol + (eol < s.len);
        cont = more;
    }
}


// Line-oriented formats

static void lexdiff(Hl *x, HlLang *)
{
    Str s      = x->s;
    b32 header = 0;  // between "diff" and the first hunk
    b32 files  = 0;  // previous line was a "---" file header
    while (x->i < s.len) {
        iz  bol  = x->i;
        iz  eol  = hleol(s, bol);
        Str line = span(s.data+bol, s.data+eol);
        Str next = eol<s.len ? span(s.data+eol+1, s.data+hleol(s, eol+1)) : Str{};
        b32 top  = startswith(line, "--- ") && startswith(next, "+++ ");
        i32 cls  = HL_PLAIN;
        header |= startswith(line, "diff ");
        header &= !startswith(line, "@@");
        if (header || top || (files && startswith(line, "+++ "))) {
            cls = HL_HEADING;
        } else if (startswith(line, "@@")) {
            cls = HL_PREPROC;
        } else if (line.len && line[0]=='+') {
            cls = HL_INSERTED;
        } else if (line.len && line[0]=='-') {
            cls = HL_DELETED;
        } else if (line.len && line[0]=='\\') {
            cls = HL_COMMENT;
        }
        files = top;
        hltoken(x, cls, eol);
        x->i += eol < s.len;
    }
}

static void lexini(Hl *x, HlLang *)
{
    Str s = x->s;
    while (x->i < s.len) {
        iz eol = hleol(s, x->i);
        x->i = hlblank(s, x->i);
        u8 c = hlat(s, x->i);
        if (c == '[') {
            iz end = x->i;
            for (; end<eol && s.data[end]!=']'; end++) {}
            hltoken(x, HL_KEYWORD, end + (end<eol));
        } else if (c==';' || c=='#') {
            hltoken(x, HL_COMMENT, eol);
        } else {
            iz eq = x->i;
            for (; eq<eol && s.data[eq]!='='; eq++) {}
            iz key = eq;
            for (; key>x->i && whitespace(s.data[key-1]); key--) {}
            if (eq < eol) {
                hltoken(x, HL_VAR, key);
                x->i = hlblank(s, eq+1);
                if (hlin(hlat(s, x->i), "\"'")) {
                    hltoken(x, HL_STRING, eol);
                }
            }
        }
        x->i = eol + (eol < s.len);
    }
}

// Whether word is one of those in words, a space between, in any case.
static b32 hlamong(Str words, Str word)
{
    Cut c = cut(words, ' ');
    for (; c.ok && !equalfold(c.head, word); c = cut(c.tail, ' ')) {}
    return word.len && equalfold(c.head, word);
}

// The words of the table's entry for word, which a kind's may go on
// after: "flowchart-elk". Null for none.
static Str hlafter(HlAfter *t, iz n, Str word, b32 kind)
{
    for (iz i = 0; i < n; i++) {
        iz len = t[i].word.len;
        if ((word.len==len || (kind && word.len>len && word[len]=='-')) &&
                equalfold(takehead(word, len), t[i].word)) {
            return t[i].next;
        }
    }
    return {};
}

// Mermaid: the kind of diagram, the words its lines begin with, those
// that may come after one of them, comments and strings. Names, arrows
// and text stay plain, though they be words of some kind.
static void lexmermaid(Hl *x, HlLang *)
{
    Str s     = x->s;
    Str words = {};  // a line may begin with
    b32 kind  = 0;   // known, or known not to be one
    b32 front = 0;   // in front matter, between lines of ---
    b32 last  = 0;   // no directive ends below: %%{ is just a comment
    while (x->i < s.len) {
        iz  eol   = hleol(s, x->i);
        b32 first = 1;
        x->i = hlblank(s, x->i);
        if (!last && hlhas(s, x->i, "%%{")) {  // over lines, maybe
            iz len = find(cuthead(s, x->i), "}%%");
            last = len < 0;
            if (!last) {
                hltoken(x, HL_COMMENT, x->i+len+3);
                continue;
            }
        }
        if (hlhas(s, x->i, "%%")) {
            hltoken(x, HL_COMMENT, eol);
        } else if (!kind && (front || hlhas(s, x->i, "---"))) {
            front = front != hlhas(s, x->i, "---");
            x->i  = eol;
        }
        Str next = words;  // that may come now, up to a colon
        while (x->i < eol) {
            u8 c   = s.data[x->i];
            iz end = x->i;
            for (; end<eol && (hlidchar(s.data[end]) ||
                               (s.data[end]=='-' && hlidchar(hlat(s, end+1)))); end++) {}
            Str word  = span(s.data+x->i, s.data+end);
            b32 whole = end==eol || hlin(s.data[end], " \t\r:;{");
            b32 key   = whole && (hlamong(next, word) || (first && hlamong("acctitle accdescr", word)));
            if (!kind) {
                words = hlafter(mermaidkinds, countof(mermaidkinds), word, 1);
                key   = whole && words.data;
                kind  = 1;
            }
            if (key) {
                next = hlafter(mermaidnext, countof(mermaidnext), word, 0);
                hltoken(x, HL_KEYWORD, end);
            } else if (word.len) {
                next = first ? Str{} : next;
                x->i = end;
            } else if (c == '"') {
                iz close = x->i + 1;
                for (; close<eol && s.data[close]!='"'; close++) {}
                hltoken(x, HL_STRING, close<eol ? close+1 : eol);
            } else {
                next = first || c==':' ? Str{} : next;
                x->i++;
            }
            first = 0;
        }
        x->i = eol + (eol < s.len);
    }
}

// pkg-config: "name=value" variables and "Field: value" keywords
static void lexpc(Hl *x, HlLang *)
{
    Str s = x->s;
    while (x->i < s.len) {
        iz eol = hleol(s, x->i);
        x->i = hlblank(s, x->i);
        iz end = x->i;
        for (; end<eol && (hlidchar(s.data[end]) || hlin(s.data[end], ".-")); end++) {}
        u8 sep = hlat(s, hlblank(s, end));  // "name = value" is allowed
        if (hlat(s, x->i) == '#') {
            hltoken(x, HL_COMMENT, eol);
        } else if (end>x->i && (sep==':' || sep=='=')) {
            hltoken(x, sep==':' ? HL_KEYWORD : HL_VAR, end);
        }
        while (x->i < eol) {
            iz i = x->i;
            if (hlhas(s, i, "${")) {
                iz j = i;
                for (; j<eol && s.data[j]!='}'; j++) {}
                hltoken(x, HL_VAR, j + (j<eol));
            } else if (s.data[i] == '"') {
                iz j = i + 1;
                for (; j<eol && s.data[j]!='"'; j++) {}
                hltoken(x, HL_STRING, j + (j<eol));
            } else {
                x->i++;
            }
        }
        x->i = eol + (eol < s.len);
    }
}

// Wavefront OBJ: a keyword then numbers per line
static void lexobj(Hl *x, HlLang *)
{
    Str s = x->s;
    while (x->i < s.len) {
        iz eol = hleol(s, x->i);
        x->i = hlblank(s, x->i);
        if (hlat(s, x->i) == '#') {
            hltoken(x, HL_COMMENT, eol);
        } else {
            iz end = x->i;
            for (; end<eol && !whitespace(s.data[end]); end++) {}
            hltoken(x, HL_KEYWORD, end);
        }
        while (x->i < eol) {
            iz  i = x->i;
            iz  j = i + hlin(s.data[i], "+-");
            b32 n = digit(hlat(s, j)) || (hlat(s, j)=='.' && digit(hlat(s, j+1)));
            b32 w = i==0 || !hlidchar(s.data[i-1]);
            if (n && w) {
                hltoken(x, HL_NUMBER, hlnumber(s, j));
            } else if (hlidchar(s.data[i])) {
                x->i = hlidend(s, i);
            } else {
                x->i++;
            }
        }
        x->i = eol + (eol < s.len);
    }
}

// Windows batch files
static void lexbat(Hl *x, HlLang *)
{
    Str s     = x->s;
    b32 first = 1;  // next word is a command
    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        if (c=='\n' || hlin(c, "&|(")) {
            first = 1;
            x->i++;
        } else if (whitespace(c) || (c=='@' && first)) {
            x->i++;
        } else if (first && hlhas(s, i, "::")) {
            hltoken(x, HL_COMMENT, hleol(s, i));
        } else if (c == '"') {
            iz end = i + 1;
            for (; end<s.len && s.data[end]!='"' && s.data[end]!='\n'; end++) {}
            hltoken(x, HL_STRING, end + (hlat(s, end)=='"'));
            first = 0;
        } else if (c == '%') {
            u8 d   = hlat(s, i+1);
            iz end = i + 1;
            if (d=='*' || digit(d)) {
                end = i + 2;
            } else if (d=='%' && letter(hlat(s, i+2))) {
                end = i + 3;
            } else if (d == '~') {
                for (end = i+2; end<s.len && letter(s.data[end]); end++) {}
                end += digit(hlat(s, end));
            } else {
                for (; end<s.len && (hlidchar(s.data[end]) || s.data[end]==' '); end++) {}
                end = hlat(s, end)=='%' ? end+1 : i+1;  // %name%
            }
            hltoken(x, end>i+1 ? HL_VAR : HL_PLAIN, end);
            first = 0;
        } else if (hlidchar(c)) {
            iz  end = hlidend(s, i);
            Str w   = span(s.data+i, s.data+end);
            if (first && hlword(HLWORDS(basicrem), w, 1)) {
                hltoken(x, HL_COMMENT, hleol(s, i));
            } else {
                b32 keyword = hlword(HLWORDS(batkeywords), w, 1);
                hltoken(x, keyword ? HL_KEYWORD : HL_PLAIN, end);
            }
            first = 0;
        } else {
            x->i++;
            first = 0;
        }
    }
}

// Tokens in a YAML value up to end.
static void hlyamlvalue(Hl *x, iz end)
{
    Str s = x->s;
    while (x->i < end) {
        iz i = x->i;
        u8 c = s.data[i];
        if (whitespace(c) || hlin(c, "[]{},")) {
            x->i++;
        } else if (c == '#') {
            hltoken(x, HL_COMMENT, end);
        } else if (c=='"' || c=='\'') {
            iz j = i + 1;
            for (; j<end && s.data[j]!=c; j++) {
                j += c=='"' && s.data[j]=='\\' && j+1<end;
            }
            hltoken(x, HL_STRING, j + (j<end));
        } else {
            iz j = i;  // plain scalar, up to a flow indicator
            for (; j<end && !whitespace(s.data[j]) && !hlin(s.data[j], ",[]{}"); j++) {}
            Str w  = span(s.data+i, s.data+j);
            iz  d  = hlin(c, "+-");
            b32 n  = d<w.len && (digit(w[d]) || w[d]=='.') && hlnumber(s, i+d)==j;
            i32 cl = HL_PLAIN;
            if (n) {
                cl = HL_NUMBER;
            } else if (hlmember(HLWORDS(yamlkeywords), w) || w=="~") {
                cl = HL_KEYWORD;
            } else if (hlin(c, "&*!") && w.len>1) {
                cl = HL_VAR;  // anchor, alias, tag
            }
            hltoken(x, cl, j);
        }
    }
}

static void lexyaml(Hl *x, HlLang *)
{
    Str s     = x->s;
    iz  block = -1;  // indentation of a line that opened a block scalar
    while (x->i < s.len) {
        iz bol    = x->i;
        iz eol    = hleol(s, bol);
        iz indent = 0;
        for (; bol+indent<eol && s.data[bol+indent]==' '; indent++) {}
        iz i = bol + indent;

        if (block>=0 && (i==eol || indent>block)) {
            x->i = i;
            hltoken(x, HL_STRING, eol);  // block scalar content
            x->i = eol + (eol < s.len);
            continue;
        }
        block = -1;

        x->i = i;
        Str rest = trimright(span(s.data+i, s.data+eol));
        if (bol==i && (rest=="---" || rest=="...")) {
            hltoken(x, HL_PREPROC, eol);
        } else if (hlat(s, i) == '#') {
            hltoken(x, HL_COMMENT, eol);
        } else {
            for (; hlat(s, x->i)=='-' && (x->i+1==eol || whitespace(hlat(s, x->i+1)));) {
                x->i = hlblank(s, x->i+1);  // sequence entries
            }
            // A key is a plain or quoted scalar followed by ": "
            iz k = x->i;
            u8 q = hlat(s, k);
            if (q=='"' || q=='\'') {
                for (k++; k<eol && s.data[k]!=q; k++) {}
                k += k < eol;
            } else {
                for (; k<eol && s.data[k]!='#' && !hlin(s.data[k], "[{"); k++) {
                    if (s.data[k]==':' && (k+1==eol || whitespace(s.data[k+1]))) break;
                }
            }
            if (k>x->i && hlat(s, k)==':' && (k+1==eol || whitespace(hlat(s, k+1)))) {
                hltoken(x, HL_VAR, k);
                x->i = k + 1;
            }
            // Block scalar indicator: | or > with optional modifiers
            iz v = hlblank(s, x->i);
            if (hlin(hlat(s, v), "|>")) {
                iz m = v + 1;
                for (; m<eol && hlin(s.data[m], "+-0123456789"); m++) {}
                iz after = hlblank(s, m);
                if (after==eol || s.data[after]=='#') {
                    x->i = v;
                    hltoken(x, HL_PREPROC, m);
                    block = indent;
                }
            }
            hlyamlvalue(x, eol);
        }
        x->i = eol + (eol < s.len);
    }
}


// XML and HTML

static b32 hlmarkupdelim(u8 c)  // ends a tag or attribute name
{
    return whitespace(c) || hlin(c, "=>/<\"'");
}

static void lexmarkup(Hl *x, HlLang *)
{
    Str s = x->s;
    while (x->i < s.len) {
        iz i = x->i;
        u8 c = s.data[i];
        u8 d = hlat(s, i+1);
        if (c == '&') {  // entity
            iz end = i + 1;
            for (; end<s.len && (alnum(s.data[end]) || s.data[end]=='#'); end++) {}
            if (end>i+1 && hlat(s, end)==';') {
                hltoken(x, HL_VAR, end+1);
            } else {
                x->i++;
            }
        } else if (c != '<') {
            x->i++;
        } else if (hlhas(s, i, "<!--")) {
            iz end = find(cuthead(s, i+4), "-->");
            hltoken(x, HL_COMMENT, end<0 ? s.len : i+4+end+3);
        } else if (d=='?' || d=='!') {  // <?xml ...?> and <!DOCTYPE ...>
            iz end = i;
            for (; end<s.len && s.data[end]!='>'; end++) {}
            hltoken(x, HL_PREPROC, end + (end<s.len));
        } else if (hlidstart(d) || (d=='/' && hlidstart(hlat(s, i+2)))) {
            iz end = i + 1 + (d=='/');
            for (; end<s.len && !hlmarkupdelim(s.data[end]); end++) {}
            hltoken(x, HL_KEYWORD, end);
            while (x->i < s.len) {  // attributes
                iz j = x->i;
                u8 a = s.data[j];
                if (a == '>') {
                    hltoken(x, HL_KEYWORD, j+1);
                    break;
                } else if (a=='/' && hlat(s, j+1)=='>') {
                    hltoken(x, HL_KEYWORD, j+2);
                    break;
                } else if (a == '<') {
                    break;  // malformed
                } else if (a=='"' || a=='\'') {
                    iz end = j + 1;
                    for (; end<s.len && s.data[end]!=a; end++) {}
                    hltoken(x, HL_STRING, end + (end<s.len));
                } else if (whitespace(a) || hlin(a, "=/")) {
                    x->i++;
                } else {  // name, or unquoted value
                    iz end = j;
                    for (; end<s.len && !hlmarkupdelim(s.data[end]); end++) {}
                    hltoken(x, hlat(s, j-1)=='=' ? HL_STRING : HL_VAR, end);
                }
            }
        } else {
            x->i++;
        }
    }
}


// Language table

static HlLang hllang(Str tag)
{
    HlLang l = {};
    l.lex    = lexgeneric;
    l.escape = '\\';

    if (tag=="c" || tag=="c++" || tag=="cpp") {
        b32 cpp    = tag != "c";
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_CPP | LEX_FUNCDEF | LEX_TSUFFIX | LEX_CAMEL;
        l.flags   |= cpp ? LEX_CLASSES : 0;
        l.keywords = cpp ? HLWORDS(cppkeywords) : HLWORDS(ckeywords);
        l.types    = HLWORDS(ctypes);
        l.tdefs    = cpp ? HLWORDS(cpptdefs) : HLWORDS(ctdefs);
        l.prefixes = HLWORDS(cprefixes);

    } else if (tag == "glsl") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"";
        l.flags    = LEX_CPP | LEX_FUNCDEF;
        l.keywords = HLWORDS(glslkeywords);
        l.types    = HLWORDS(glsltypes);
        l.tdefs    = HLWORDS(ctdefs);

    } else if (tag == "java") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_FUNCDEF | LEX_METHODS | LEX_CAMEL | LEX_AT;
        l.keywords = HLWORDS(javakeywords);
        l.types    = HLWORDS(javatypes);
        l.defs     = HLWORDS(javadefs);
        l.tdefs    = HLWORDS(javatdefs);

    } else if (tag=="javascript" || tag=="js") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'`";
        l.flags    = LEX_REGEX | LEX_IDDOLLAR;
        l.keywords = HLWORDS(jskeywords);
        l.defs     = HLWORDS(jsdefs);

    } else if (tag == "typescript") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'`";
        l.flags    = LEX_REGEX | LEX_IDDOLLAR | LEX_CAMEL | LEX_GENERICS | LEX_AT;
        l.keywords = HLWORDS(tskeywords);
        l.soft     = HLWORDS(tssoft);
        l.types    = HLWORDS(tstypes);
        l.defs     = HLWORDS(tsdefs);

    } else if (tag == "csharp") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_CSHARP | LEX_CPP | LEX_FUNCDEF | LEX_METHODS |
                     LEX_CAMEL | LEX_GENERICS;
        l.keywords = HLWORDS(cskeywords);
        l.soft     = HLWORDS(cssoft);
        l.types    = HLWORDS(cstypes);
        l.defs     = HLWORDS(csdefs);
        l.tdefs    = HLWORDS(cstdefs);

    } else if (tag == "kotlin") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_KOTLIN | LEX_CAMEL | LEX_CTORS | LEX_GENERICS |
                     LEX_TRIPLE | LEX_AT;
        l.keywords = HLWORDS(ktkeywords);
        l.soft     = HLWORDS(ktsoft);
        l.defs     = HLWORDS(ktdefs);

    } else if (tag == "swift") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"";
        l.flags    = LEX_SWIFT | LEX_CAMEL | LEX_CTORS | LEX_GENERICS |
                     LEX_TRIPLE | LEX_AT | LEX_DOLLAR;
        l.keywords = HLWORDS(swiftkeywords);
        l.soft     = HLWORDS(swiftsoft);
        l.defs     = HLWORDS(swiftdefs);

    } else if (tag == "go") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'`";
        l.keywords = HLWORDS(gokeywords);
        l.types    = HLWORDS(gotypes);
        l.defs     = HLWORDS(godefs);

    } else if (tag == "rust") {
        l.comment  = "//";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_RUST | LEX_CAMEL | LEX_CTORS | LEX_GENERICS | LEX_DOLLAR;
        l.keywords = HLWORDS(rustkeywords);
        l.types    = HLWORDS(rusttypes);
        l.defs     = HLWORDS(rustdefs);
        l.tdefs    = HLWORDS(rusttdefs);
        l.prefixes = HLWORDS(rustprefixes);

    } else if (tag=="py" || tag=="python") {
        l.comment  = "#";
        l.quotes   = "\"'";
        l.flags    = LEX_TRIPLE | LEX_AT;
        l.keywords = HLWORDS(pykeywords);
        l.types    = HLWORDS(pytypes);
        l.defs     = HLWORDS(pydefs);
        l.prefixes = HLWORDS(pyprefixes);

    } else if (tag == "lua") {
        l.comment  = "--";
        l.open     = "--[[";
        l.close    = "]]";
        l.quotes   = "\"'";
        l.keywords = HLWORDS(luakeywords);
        l.defs     = HLWORDS(luadefs);

    } else if (tag == "php") {
        l.comment  = "//";
        l.comment2 = "#";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.flags    = LEX_DOLLAR;
        l.keywords = HLWORDS(phpkeywords);
        l.defs     = HLWORDS(phpdefs);

    } else if (tag == "perl") {
        l.comment  = "#";
        l.quotes   = "\"'";
        l.flags    = LEX_DOLLAR | LEX_PERL | LEX_REGEX;
        l.keywords = HLWORDS(perlkeywords);
        l.defs     = HLWORDS(perldefs);

    } else if (tag == "ruby") {
        l.comment  = "#";
        l.quotes   = "\"'";
        l.flags    = LEX_SYMBOL | LEX_REGEX;
        l.keywords = HLWORDS(rubykeywords);
        l.defs     = HLWORDS(rubydefs);

    } else if (tag == "julia") {
        l.comment  = "#";
        l.open     = "#=";
        l.close    = "=#";
        l.quotes   = "\"'";
        l.flags    = LEX_TRIPLE | LEX_TRANSPOSE | LEX_CAMEL | LEX_AT;
        l.keywords = HLWORDS(juliakeywords);
        l.defs     = HLWORDS(juliadefs);

    } else if (tag=="matlab" || tag=="octave") {
        l.comment  = "%";
        l.comment2 = "#";
        l.quotes   = "\"'";
        l.escape   = 0;
        l.flags    = LEX_TRANSPOSE | LEX_DOUBLING | LEX_OUTPUTS;
        l.keywords = HLWORDS(matlabkeywords);
        l.defs     = HLWORDS(matlabdefs);

    } else if (tag == "sql") {
        l.comment  = "--";
        l.open     = "/*";
        l.close    = "*/";
        l.quotes   = "\"'";
        l.escape   = 0;
        l.flags    = LEX_CASEFOLD | LEX_DOUBLING;
        l.keywords = HLWORDS(sqlkeywords);
        l.types    = HLWORDS(sqltypes);

    } else if (tag == "qbasic") {
        l.comment  = "'";
        l.quotes   = "\"";
        l.escape   = 0;
        l.flags    = LEX_CASEFOLD | LEX_BASIC;
        l.keywords = HLWORDS(basickeywords);
        l.types    = HLWORDS(basictypes);
        l.defs     = HLWORDS(basicdefs);

    } else if (tag == "gnuplot") {
        l.comment  = "#";
        l.quotes   = "\"'";
        l.keywords = HLWORDS(gnuplotkeywords);

    } else if (tag == "vim") {
        l.quotes   = "\"'";
        l.flags    = LEX_VIM;
        l.keywords = HLWORDS(vimkeywords);

    } else if (tag == "json") {
        l.quotes   = "\"";
        l.flags    = LEX_KEYS;
        l.keywords = HLWORDS(jsonkeywords);

    } else if (tag=="cl" || tag=="lisp" || tag=="elisp" || tag=="scheme" ||
               tag=="clojure" || tag=="wat") {
        l.lex = lexlisp;
        if (tag == "wat") {
            l.flags = LEX_WAT;
        } else if (tag!="scheme" && tag!="clojure") {
            l.flags = LEX_ELISP;  // "cl" is used for Emacs Lisp too
        }

    } else if (tag == "nasm") {
        l.lex   = lexasm;
        l.flags = LEX_NASM;
    } else if (tag == "att") {
        l.lex   = lexasm;
        l.flags = LEX_ATT;
    } else if (tag == "aarch64") {
        l.lex   = lexasm;
        l.flags = LEX_ARM;

    } else if (tag=="sh" || tag=="bash") {
        l.lex = lexsh;
    } else if (tag == "powershell") {
        l.lex = lexps;
    } else if (tag=="css" || tag=="scss") {
        l.lex     = lexcss;
        l.comment = tag=="scss" ? Str("//") : Str("");
    } else if (tag == "dockerfile") {
        l.lex = lexdocker;
    } else if (tag=="make" || tag=="makefile") {
        l.lex = lexmake;
    } else if (tag=="diff" || tag=="udiff") {
        l.lex = lexdiff;
    } else if (tag=="xml" || tag=="html") {
        l.lex = lexmarkup;
    } else if (tag == "yaml") {
        l.lex = lexyaml;
    } else if (tag == "ini") {
        l.lex = lexini;
    } else if (tag == "mermaid") {
        l.lex = lexmermaid;
    } else if (tag == "pc") {
        l.lex = lexpc;
    } else if (tag == "obj") {
        l.lex = lexobj;
    } else if (tag == "bat") {
        l.lex = lexbat;

    } else {
        l.lex = 0;
    }
    return l;
}


// Language tags as written on fences: case-insensitive, with aliases.
static Str hlalias(Str tag, u8 *buf, iz cap)
{
    static struct { Str alias, tag; } aliases[] = {
        {"asm",         "nasm"},
        {"bas",         "qbasic"},
        {"cc",          "cpp"},
        {"cjs",         "javascript"},
        {"clj",         "clojure"},
        {"cmd",         "bat"},
        {"console",     "sh"},
        {"containerfile","dockerfile"},
        {"cs",          "csharp"},
        {"c#",          "csharp"},
        {"csx",         "csharp"},
        {"cts",         "typescript"},
        {"cxx",         "cpp"},
        {"docker",      "dockerfile"},
        {"el",          "elisp"},
        {"emacs-lisp",  "elisp"},
        {"frag",        "glsl"},
        {"gnumake",     "make"},
        {"golang",      "go"},
        {"gp",          "gnuplot"},
        {"h",           "c"},
        {"h++",         "cpp"},
        {"hh",          "cpp"},
        {"hpp",         "cpp"},
        {"htm",         "html"},
        {"hxx",         "cpp"},
        {"jl",          "julia"},
        {"jsonc",       "json"},
        {"jsonl",       "json"},
        {"jsx",         "javascript"},
        {"ksh",         "sh"},
        {"kt",          "kotlin"},
        {"kts",         "kotlin"},
        {"less",        "scss"},
        {"mak",         "make"},
        {"mjs",         "javascript"},
        {"mk",          "make"},
        {"mmd",         "mermaid"},
        {"mts",         "typescript"},
        {"patch",       "diff"},
        {"pl",          "perl"},
        {"pm",          "perl"},
        {"ps1",         "powershell"},
        {"psd1",        "powershell"},
        {"psm1",        "powershell"},
        {"pwsh",        "powershell"},
        {"py3",         "python"},
        {"python3",     "python"},
        {"rb",          "ruby"},
        {"rs",          "rust"},
        {"scm",         "scheme"},
        {"shell",       "sh"},
        {"shellsession","sh"},
        {"svg",         "xml"},
        {"toml",        "ini"},
        {"ts",          "typescript"},
        {"tsx",         "typescript"},
        {"vega",        "json"},
        {"vega-lite",   "json"},
        {"vegalite",    "json"},
        {"vert",        "glsl"},
        {"xhtml",       "xml"},
        {"yml",         "yaml"},
        {"zsh",         "sh"},
    };
    if (tag.len > cap) {
        return tag;
    }
    for (iz i = 0; i < tag.len; i++) {
        buf[i] = lowercase(tag[i]);
    }
    Str low = {buf, tag.len};
    for (iz i = 0; i < countof(aliases); i++) {
        if (aliases[i].alias == low) {
            return aliases[i].tag;
        }
    }
    return low;
}

// The language of a file by its name, a tag hllang knows, else empty:
// its extension as a fence's tag, or make's or Docker's own names. A tag
// in buf (cap bytes) as hlalias puts it.
static Str hlfile(Str name, u8 *buf, iz cap)
{
    Str base = basename(name);
    if (equalfold(base, "Makefile") || equalfold(base, "GNUmakefile")) {
        return "make";
    }
    if (equalfold(base, "Dockerfile") || equalfold(base, "Containerfile") ||
            startswith(base, "Dockerfile.")) {
        return "dockerfile";
    }
    iz dot = base.len;
    for (; dot>0 && base[dot-1]!='.'; dot--) {}
    if (dot <= 1) {
        return "";  // no extension, or a dot file's name
    }
    Str tag = hlalias(cuthead(base, dot), buf, cap);
    return hllang(tag).lex ? tag : Str("");
}

// True if the tokens cover the code exactly, in order.
static b32 hlroundtrip(Slice<HlTok> toks, Str code)
{
    i32 at = 0;
    for (iz i = 0; i < toks.len; i++) {
        HlTok t = toks[i];
        if (t.beg!=at || t.end<=t.beg || t.cls<0 || t.cls>=HL_COUNT) {
            return 0;
        }
        at = t.end;
    }
    return at == code.len;
}

struct Highlight {
    Slice<HlTok> toks;
    b32          known;  // the language was recognized (or none given)
};

// Cut code into classed tokens covering it exactly. An unknown language
// gives a single plain token. No language is not unknown. What follows a
// comma is left out, as in rustdoc's "rust,ignore".
static Highlight highlight(Arena *perm, Str lang, Str code)
{
    Highlight r = {};
    iz  comma = find(lang, ",");
    lang = comma<0 ? lang : takehead(lang, comma);
    u8  buf[16];
    HlLang l = hllang(hlalias(trim(lang), buf, countof(buf)));
    if (!l.lex) {
        Str t = trim(lang);
        r.known = !t.len || equalfold(t, "text") || equalfold(t, "plain") ||
                  equalfold(t, "txt") || equalfold(t, "markdown") ||
                  equalfold(t, "md");
        if (code.len) {
            HlTok tok = {0, (i32)code.len, HL_PLAIN};
            r.toks = push(perm, r.toks, tok);
        }
        return r;
    }

    Hl x = {};
    x.perm = perm;
    x.s    = code;
    l.lex(&x, &l);
    assert(x.i <= code.len);
    x.i     = code.len;
    hlflush(&x);

    #ifndef NDEBUG
    assert(hlroundtrip(x.toks, code));
    #endif
    r.toks  = x.toks;
    r.known = 1;
    return r;
}
