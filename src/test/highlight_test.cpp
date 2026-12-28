// Syntax highlighter tests, from ssg. The tokens are rendered as ssg's
// HTML so its vectors carry over, except that classes no longer nest:
// each token is wrapped in its innermost class (see hlflatten).

// Render tokens as HTML: escaped text, non-plain tokens in spans.
static Str hlhtml(Arena *perm, Slice<HlTok> toks, Str code)
{
    Buf b(perm, 256);
    for (iz i = 0; i < toks.len; i++) {
        HlTok t    = toks[i];
        Str   text = span(code.data+t.beg, code.data+t.end);
        if (t.cls == HL_PLAIN) {
            printhtml(&b, text);
        } else {
            print(&b, "<span class=\"");
            print(&b, hlclasses[t.cls]);
            print(&b, "\">");
            printhtml(&b, text);
            print(&b, "</span>");
        }
    }
    return finish(&b);
}

static Str hlrender(Arena *perm, Str lang, Str code, Arena, b32 *known = 0)
{
    Highlight h = highlight(perm, lang, code);
    if (known) *known = h.known;
    if (!hlroundtrip(h.toks, code)) {
        return "(tokens do not cover the code)";
    }
    return hlhtml(perm, h.toks, code);
}

// Flatten nested spans to runs in their innermost class, as tokens are.
static Str hlflatten(Arena *perm, Str html)
{
    Buf b(perm, 256);
    Str stack[8] = {};
    i32 depth    = 0;
    Str cur      = "";  // class of the open output span, "" if none
    for (iz i = 0; i < html.len;) {
        Str rest = cuthead(html, i);
        if (startswith(rest, "</span>")) {
            depth--;
            i += 7;
            continue;
        } else if (startswith(rest, "<span class=\"")) {
            iz end = find(rest, "\">");
            stack[depth++] = takehead(cuthead(rest, 13), end-13);
            i += end + 2;
            continue;
        }
        Str cls = depth ? stack[depth-1] : Str("");
        if (!(cls == cur)) {
            if (cur.len) print(&b, "</span>");
            if (cls.len) {
                print(&b, "<span class=\"");
                print(&b, cls);
                print(&b, "\">");
            }
            cur = cls;
        }
        putbyte(&b, html[i++]);
    }
    if (cur.len) print(&b, "</span>");
    return finish(&b);
}

// Class of the first span wrapping exactly tok (escaped), or "" if none.
static Str hlclassof(Str html, Str tok)
{
    for (iz off = 0; off < html.len;) {
        iz i = find(cuthead(html, off), tok);
        if (i < 0) {
            break;
        }
        i += off;
        Str before = takehead(html, i);
        Str after  = cuthead(html, i+tok.len);
        if (endswith(before, "\">") && startswith(after, "</span>")) {
            before = cuttail(before, 2);
            iz k = before.len;
            for (; k>0 && before[k-1]!='"'; k--) {}
            if (endswith(takehead(before, k), "<span class=\"")) {
                return cuthead(before, k);
            }
        }
        off = i + 1;
    }
    return "";
}

static iz hlcount(Str s, Str needle)
{
    iz n = 0;
    for (iz i; (i = find(s, needle)) >= 0; n++) {
        s = cuthead(s, i+needle.len);
    }
    return n;
}

static Str hltags[] = {
    "aarch64", "att", "bash", "bat", "c", "c++", "cl", "clojure", "cpp", "css",
    "csharp", "diff", "dockerfile", "elisp", "glsl", "gnuplot", "go", "html", "ini", "java",
    "javascript", "js", "json", "julia", "kotlin", "lisp", "make", "makefile",
    "matlab", "mermaid", "nasm", "obj", "octave", "pc", "perl", "php", "py",
    "python",
    "qbasic", "ruby", "rust", "scheme", "scss", "sh", "sql", "swift",
    "powershell", "typescript", "udiff", "vim", "wat", "xml",
    "yaml", "lua",
};

static void test_highlight(Test *t)
{
    Arena perm    = t->perm;
    Arena scratch = perm;
    perm.end    -= 1<<20;
    scratch.beg  = perm.end;

    // Token classes: {language, code, token as escaped HTML, class}
    struct { Str lang, code, tok, cls; } cases[] = {
        {"c", "int main(void) { return 0; }", "int", "t"},
        {"c", "int main(void) { return 0; }", "main", "f"},
        {"c", "int main(void) { return 0; }", "return", "k"},
        {"c", "int main(void) { return 0; }", "0", "m"},
        {"c", "x = 1; // don't\ny = 'a';", "// don't", "c"},
        {"c", "x = 1; // don't\ny = 'a';", "'a'", "s"},
        {"c", "c = '\\'';", "'\\''", "s"},
        {"c", "p = \"say \\\"hi\\\"\";", "\"say \\\"hi\\\"\"", "s"},
        {"c", "/* multi\nline */ int x;", "/* multi\nline */", "c"},
        {"c", "#include <stdio.h>", "#include", "p"},
        {"c", "#include <stdio.h>", "&lt;stdio.h&gt;", "s"},
        {"c", "#define MAX(a, b) ((a) > (b) ? (a) : (b))", "MAX", "f"},
        {"c", "uint32_t x = 0x9b60933458e17dULL;", "uint32_t", "t"},
        {"c", "uint32_t x = 0x9b60933458e17dULL;", "0x9b60933458e17dULL", "m"},
        {"c", "float f = 1.5e-3f;", "1.5e-3f", "m"},
        {"c", "wchar_t *s = L\"wide\";", "L\"wide\"", "s"},
        {"c", "Arena *a = new(&scratch, Arena);", "Arena", "t"},
        {"c", "syscall(SYS_write, 1);", "SYS_write", ""},
        {"c", "CreateFileW(path);", "CreateFileW", ""},
        {"c", "int ifdef_count;", "if", ""},
        {"c", "if (x) foo(y);", "foo", ""},
        {"c", "a = b * sqrt(c);", "sqrt", ""},
        {"c", "if (a && ready()) {}", "ready", ""},
        {"c", "static int\nfoo(void)\n{\n}", "foo", "f"},
        {"c", "static Str *lookup(Env **env, Str key)", "lookup", "f"},
        {"c", "struct node *next;", "node", "t"},
        {"c", "x = s.int_value;", "int_value", ""},
        {"c", "typedef void (*fn)(char *key);", "key", ""},
        {"c++", "template<typename T> T *alloc(Arena *a);", "typename", "k"},
        {"cpp", "template<typename T> T *alloc(Arena *a);", "alloc", "f"},
        {"c++", "auto p = new Foo;", "new", "k"},
        {"c++", "return nullptr;", "nullptr", "k"},
        {"c++", "Guard g(&lock);", "g", ""},
        {"c++", "for (Guard g(lock); n;) {}", "g", ""},
        {"c++", "span<T> concat(Arena *a, span<T> s);", "concat", "f"},
        {"c++", "list<list<T>> f(Arena *a);", "f", "f"},
        {"c", "if (a > f(x)) {}", "f", ""},
        {"c", "a>>f(x);", "f", ""},
        {"c", "#define LP (\nint main(void) {}", "main", "f"},
        {"glsl", "uniform vec2 pos;\nvoid main() { }", "uniform", "k"},
        {"glsl", "uniform vec2 pos;\nvoid main() { }", "vec2", "t"},
        {"glsl", "uniform vec2 pos;\nvoid main() { }", "main", "f"},

        {"js", "s.replace(/[^a-z/]/g, '')", "/[^a-z/]/g", "s"},
        {"rust", "pub fn main() -> i32 { 0 }", "pub", "k"},
        {"rust", "pub fn main() -> i32 { 0 }", "main", "f"},
        {"rust", "pub fn main() -> i32 { 0 }", "i32", "t"},
        {"rust", "fn r#match() {}", "r#match", "f"},
        {"rust", "let r#type = 1;", "r#type", ""},
        {"rust", "struct Foo<'a>(&'a str);", "Foo", "t"},
        {"rust", "fn f<'a, T>(x: &'a T) {}", "'a", "v"},
        {"rust", "fn f<'a, T>(x: &'a T) {}", "T", "t"},
        {"rust", "'outer: loop { break 'outer; }", "loop", "k"},
        {"rust", "let c = 'a';", "'a'", "s"},
        {"rust", "let c = '\xce\xbb';", "'\xce\xbb'", "s"},
        {"rust", "let c = '\\'';", "'\\''", "s"},
        {"rust", "let c = '\\u{1F600}';", "'\\u{1F600}'", "s"},
        {"rust", "let c = b'x';", "b'x'", "s"},
        {"rust", "f('\"', 1, \"x\")", "'\"'", "s"},
        {"rust", "let s = \"a\nlet b\";", "\"a\nlet b\"", "s"},
        {"rust", "let s = r\"C:\\\"; x", "r\"C:\\\"", "s"},
        {"rust", "let s = br##\"a\"# b\"##; x", "br##\"a\"# b\"##", "s"},
        {"rust", "/* a /* b */ c */ fn f() {}", "/* a /* b */ c */", "c"},
        {"rust", "/// Doc's\nfn f() {}", "/// Doc's", "c"},
        {"rust", "println!(\"{x}\");", "println!", "p"},
        {"rust", "if x!=y {}", "x", ""},
        {"rust", "macro_rules! hello { ($x:expr) => { $x } }", "macro_rules!", "k"},
        {"rust", "macro_rules! hello { ($x:expr) => { $x } }", "$x", "v"},
        {"rust", "f().await?;", "await", "k"},
        {"rust", "x.type_id().loop", "loop", ""},
        {"rust", "for i in 0..10 {}", "10", "m"},
        {"rust", "self.0 = 1.5;", "0", "m"},
        {"rust", "Some(x)", "Some", "t"},
        {"rust", "const MAX_LEN: usize = 1;", "MAX_LEN", ""},
        {"rust", "#[inline]\nfn f() {}", "#[inline]", "p"},
        {"rust", "#![allow(dead_code)]\nfn f() {}", "#![allow(dead_code)]", "p"},
        {"rust", "#[path = \"]\"] mod x;", "\"]\"", "s"},
        {"rust", "#[path = \"]\"] mod x;", "mod", "k"},
        {"rust", "#[a([1])] x[0]", "x", ""},
        {"ts", "export interface Foo<T> { readonly id: string; }", "interface", "k"},
        {"ts", "export interface Foo<T> { readonly id: string; }", "Foo", "f"},
        {"ts", "export interface Foo<T> { readonly id: string; }", "T", "t"},
        {"ts", "export interface Foo<T> { readonly id: string; }", "readonly", "k"},
        {"ts", "export interface Foo<T> { readonly id: string; }", "string", "t"},
        {"ts", "export interface Foo<T> { readonly id: string; }", "id", ""},
        {"ts", "type Id = number | null;", "type", "k"},
        {"ts", "type Id = number | null;", "Id", "f"},
        {"ts", "type Id = number | null;", "number", "t"},
        {"ts", "let a = { type: 'x', of: 1 };", "type", ""},
        {"ts", "let a = { type: 'x', of: 1 };", "of", ""},
        {"ts", "let a = { type: 'x', of: 1 };", "'x'", "s"},
        {"ts", "const x = y as const;", "as", "k"},
        {"ts", "@Injectable() class A {}", "@Injectable", "p"},
        {"ts", "import type { X } from './x';", "type", "k"},
        {"ts", "import type { X } from './x';", "from", "k"},
        {"ts", "import type { X } from './x';", "X", "t"},
        {"tsx", "<Foo a={x}><b>hi</b> <i>c</i></Foo>", "Foo", "t"},
        {"tsx", "<Foo a={x}><b>hi</b> <i>c</i></Foo>", "c", ""},
        {"tsx", "<Foo a={x} /> /* c */", "/* c */", "c"},
        {"cs", "public async Task<int> Run(string s) { }", "async", "k"},
        {"cs", "public async Task<int> Run(string s) { }", "Task", "t"},
        {"cs", "public async Task<int> Run(string s) { }", "Run", "f"},
        {"cs", "public async Task<int> Run(string s) { }", "string", "t"},
        {"cs", "class A { int[] F(int? x) {} int? G() {} }", "F", "f"},
        {"cs", "class A { int[] F(int? x) {} int? G() {} }", "G", "f"},
        {"cs", "class A { int[] F(int? x) {} int? G() {} }", "A", "f"},
        {"cs", "T Get<T>(string k) { return Foo<T>(k); }", "Get", "f"},
        {"cs", "T Get<T>(string k) { return Foo<T>(k); }", "Foo", ""},
        {"cs", "var p = @\"C:\\\"; int x;", "@\"C:\\\"", "s"},
        {"cs", "var p = @\"C:\\\"; int x;", "int", "t"},
        {"cs", "x = @\"a \"\"b\"\" c\"; y", "@\"a \"\"b\"\" c\"", "s"},
        {"cs", "x = @\"a \"\"b\"\" c\"; y", "y", ""},
        {"cs", "x = \"\"\"\na \"b\" \\\n\"\"\"; int y;", "\"\"\"\na \"b\" \\\n\"\"\"", "s"},
        {"cs", "x = \"\"\"\na \"b\" \\\n\"\"\"; int y;", "int", "t"},
        {"cs", "x = $\"hi {name}\";", "$\"hi {name}\"", "s"},
        {"cs", "var @class = from + 1;", "@class", ""},
        {"cs", "var @class = from + 1;", "from", ""},
        {"cs", "var q = from a in b where a > 1 select a;", "from", "k"},
        {"cs", "var q = from a in b where a > 1 select a;", "where", "k"},
        {"cs", "var q = from a in b where a > 1 select a;", "select", "k"},
        {"cs", "#region Foo\npublic int X { get; set; }", "#region", "p"},
        {"cs", "#region Foo\npublic int X { get; set; }", "get", "k"},
        {"cs", "#region Foo\npublic int X { get; set; }", "set", "k"},
        {"cs", "public record Point(int X);", "record", "k"},
        {"kt", "fun <T> List<T>.second(n: Int): T = this[1]", "second", "f"},
        {"kt", "fun <T> List<T>.second(n: Int): T = this[1]", "List", "t"},
        {"kt", "fun <T> List<T>.second(n: Int): T = this[1]", "Int", "t"},
        {"kt", "fun <T> List<T>.second(n: Int): T = this[1]", "T", "t"},
        {"kt", "data class P(val x: Int)", "data", "k"},
        {"kt", "data class P(val x: Int)", "P", "f"},
        {"kt", "data class P(val x: Int)", "val", "k"},
        {"kt", "val data = value + 1", "data", ""},
        {"kt", "val data = value + 1", "value", ""},
        {"kt", "val r = \"\"\"\\\"\"\"; val y = 1", "\"\"\"\\\"\"\"", "s"},
        {"kt", "fun `it's (ok)`() {}", "`it's (ok)`", "f"},
        {"kt", "/* a /* b */ c */ val x = 'c'", "/* a /* b */ c */", "c"},
        {"kt", "/* a /* b */ c */ val x = 'c'", "'c'", "s"},
        {"kt", "@Composable fun Foo() { Text(1) }", "@Composable", "p"},
        {"kt", "@Composable fun Foo() { Text(1) }", "Foo", "f"},
        {"kt", "@Composable fun Foo() { Text(1) }", "Text", "t"},
        {"kt", "for (i in 0..10) {}", "10", "m"},
        {"swift", "func move(from a: Int, in b: T) -> Foo? {", "move", "f"},
        {"swift", "func move(from a: Int, in b: T) -> Foo? {", "in", ""},
        {"swift", "func move(from a: Int, in b: T) -> Foo? {", "Int", "t"},
        {"swift", "func move(from a: Int, in b: T) -> Foo? {", "T", "t"},
        {"swift", "switch x { case .default: y() default: z() }", "case", "k"},
        {"swift", "f(x: .default)", "default", ""},
        {"swift", "switch x { default: z() }", "default", "k"},
        {"swift", "let s = #\"a \"b\" \\\"#; let y", "#\"a \"b\" \\\"#", "s"},
        {"swift", "#if DEBUG\n@State private var x = 1", "#if", "p"},
        {"swift", "#if DEBUG\n@State private var x = 1", "@State", "p"},
        {"swift", "#if DEBUG\n@State private var x = 1", "private", "k"},
        {"swift", "a.map { $0 + 1 }; let some = 1", "$0", "v"},
        {"swift", "a.map { $0 + 1 }; let some = 1", "some", ""},
        {"swift", "var body: some View { get { `self` } }", "some", "k"},
        {"swift", "var body: some View { get { `self` } }", "get", "k"},
        {"swift", "var body: some View { get { `self` } }", "`self`", ""},
        {"swift", "var body: some View { get { `self` } }", "View", "t"},
        {"powershell", "function Get-Foo { param([string]$Name) }", "function", "k"},
        {"powershell", "function Get-Foo { param([string]$Name) }", "Get-Foo", "f"},
        {"powershell", "function Get-Foo { param([string]$Name) }", "string", "t"},
        {"powershell", "function Get-Foo { param([string]$Name) }", "$Name", "v"},
        {"powershell", "function Get-Foo { param([string]$Name) }", "param", "k"},
        {"powershell", "if ($a -eq 10MB) { Get-Process -Name x } # don't", "-eq", "k"},
        {"powershell", "if ($a -eq 10MB) { Get-Process -Name x } # don't", "10MB", "m"},
        {"powershell", "if ($a -eq 10MB) { Get-Process -Name x } # don't", "-Name", ""},
        {"powershell", "if ($a -eq 10MB) { Get-Process -Name x } # don't", "Get-Process", ""},
        {"powershell", "if ($a -eq 10MB) { Get-Process -Name x } # don't", "# don't", "c"},
        {"powershell", "\"a`\"b $env:PATH $( $x )\" + 1", "$env:PATH", "v"},
        {"powershell", "\"a`\"b $env:PATH $( $x )\" + 1", "$x", "v"},
        {"powershell", "\"a`\"b $env:PATH $( $x )\" + 1", "1", "m"},
        {"powershell", "'C:\\'; $a[$i]; [int]3", "'C:\\'", "s"},
        {"powershell", "'C:\\'; $a[$i]; [int]3", "int", "t"},
        {"powershell", "<# a\nb #> foreach", "&lt;# a\nb #&gt;", "c"},
        {"powershell", "<# a\nb #> foreach", "foreach", "k"},
        {"powershell", "@\"\na \"b\"\n\"@; $x", "@\"\na \"b\"\n\"@", "s"},
        {"powershell", "@\"\na \"b\"\n\"@; $x", "$x", "v"},
        {"powershell", "@{ Process = 1 }; Foo @args", "Process", ""},
        {"powershell", "@{ Process = 1 }; Foo @args", "@args", "v"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "a", "t"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", ".btn", "f"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "hover", "k"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "color", "v"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "#fff", "m"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "1.5em", "m"},
        {"css", "a.btn:hover { color: #fff; margin: -1.5em 50%; }", "50%", "m"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "@media", "p"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "600px", "m"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "and", "k"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "#id", "f"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "p", "t"},
        {"css", "@media (min-width: 600px) and (x) { #id > p { top: 0 } }", "top", "v"},
        {"css", "a { background: url(http://x.y/z;w) red !important }", "http://x.y/z;w", "s"},
        {"css", "a { background: url(http://x.y/z;w) red !important }", "!important", "k"},
        {"css", "a { background: url(http://x.y/z;w) red !important }", "red", ""},
        {"css", ":root { --main-bg: 1px; x: var(--y) }", "root", "k"},
        {"css", ":root { --main-bg: 1px; x: var(--y) }", "--main-bg", "v"},
        {"css", ":root { --main-bg: 1px; x: var(--y) }", "--y", "v"},
        {"css", "input[type=\"a;b\"] { }", "input", "t"},
        {"css", "input[type=\"a;b\"] { }", "type", ""},
        {"css", "input[type=\"a;b\"] { }", "\"a;b\"", "s"},
        {"css", "color: red", "color", "v"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", "$w", "v"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", "// don't", "c"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", ".a", "f"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", "hover", "k"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", "-b", "f"},
        {"scss", "$w: 10px; // don't\n.a { &:hover { x: $w; } &-b { y: 1 } }", "y", "v"},
        {"scss", "@mixin foo($a) { @include bar; .x-#{$i} { z: 1 } }", "@mixin", "p"},
        {"scss", "@mixin foo($a) { @include bar; .x-#{$i} { z: 1 } }", "foo", "f"},
        {"scss", "@mixin foo($a) { @include bar; .x-#{$i} { z: 1 } }", "bar", "f"},
        {"scss", "@mixin foo($a) { @include bar; .x-#{$i} { z: 1 } }", "#{$i}", "v"},
        {"scss", "@mixin foo($a) { @include bar; .x-#{$i} { z: 1 } }", ".x-", "f"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "# c", "c"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "FROM", "k"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "AS", "k"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "build", "f"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "RUN", "k"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "$X", "v"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "# d", "c"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "cd", "k"},
        {"dockerfile", "# c\nFROM node:20 AS build\nRUN echo \"$X\" && \\\n  # d\n  cd /x\nCOPY --from=build a b", "COPY", "k"},
        {"dockerfile", "ENV A=1 B=\"x y\"\nEXPOSE 80\nCMD [\"a\", \"b\"]", "A", "v"},
        {"dockerfile", "ENV A=1 B=\"x y\"\nEXPOSE 80\nCMD [\"a\", \"b\"]", "\"x y\"", "s"},
        {"dockerfile", "ENV A=1 B=\"x y\"\nEXPOSE 80\nCMD [\"a\", \"b\"]", "80", "m"},
        {"dockerfile", "ENV A=1 B=\"x y\"\nEXPOSE 80\nCMD [\"a\", \"b\"]", "\"b\"", "s"},
        {"dockerfile", "RUN <<EOF\nfor x in $Y; do\nEOF\nUSER me", "for", "k"},
        {"dockerfile", "RUN <<EOF\nfor x in $Y; do\nEOF\nUSER me", "$Y", "v"},
        {"dockerfile", "RUN <<EOF\nfor x in $Y; do\nEOF\nUSER me", "USER", "k"},
        {"dockerfile", "COPY <<EOF /a\nit's\nEOF\nLABEL a=don't\nUSER me", "\nit's\nEOF", "s"},
        {"dockerfile", "COPY <<EOF /a\nit's\nEOF\nLABEL a=don't\nUSER me", "USER", "k"},
        {"dockerfile", "HEALTHCHECK --interval=5m CMD curl $H\nONBUILD RUN ls", "CMD", "k"},
        {"dockerfile", "HEALTHCHECK --interval=5m CMD curl $H\nONBUILD RUN ls", "$H", "v"},
        {"dockerfile", "HEALTHCHECK --interval=5m CMD curl $H\nONBUILD RUN ls", "RUN", "k"},
        {"javascript", "if (/blue/.test(c)) {}", "/blue/", "s"},
        {"javascript", "let r = a / b / c;", "/ b /", ""},
        {"javascript", "let r = (a) / 2 / (b);", "2", "m"},
        {"js", "let s = `multi\nline ${x}`;", "`multi\nline ${x}`", "s"},
        {"js", "function foo() {}", "foo", "f"},
        {"js", "obj.default = null;", "default", ""},
        {"js", "obj.default = null;", "null", "k"},
        {"java", "@Override public String toString() {}", "@Override", "p"},
        {"java", "@Override public String toString() {}", "String", "t"},
        {"java", "class Foo {}", "Foo", "f"},
        {"java", "class A {\n  int mix(int a) {\n    return b(a);\n  }\n}", "mix", "f"},
        {"java", "class A {\n  int mix(int a) {\n    return b(a);\n  }\n}", "b", ""},
        {"java", "x = new Thread(r);", "Thread", "t"},
        {"go", "func main() {\n\tvar r []rune\n}", "main", "f"},
        {"go", "func main() {\n\tvar r []rune\n}", "rune", "t"},
        {"go", "s := `raw\\n`", "`raw\\n`", "s"},

        {"py", "@lru_cache(maxsize=32)\ndef f(n): return f\"{n}\"", "@lru_cache", "p"},
        {"py", "@lru_cache(maxsize=32)\ndef f(n): return f\"{n}\"", "f\"{n}\"", "s"},
        {"py", "@lru_cache(maxsize=32)\ndef f(n): return f\"{n}\"", "f", "f"},
        {"python", "x = b'\\x00'  # it's", "b'\\x00'", "s"},
        {"python", "x = b'\\x00'  # it's", "# it's", "c"},
        {"py", "s = '''a\n'b'\nc'''", "'''a\n'b'\nc'''", "s"},
        {"py", "nums: list[int] = []", "list", "t"},
        {"ruby", "f = lambda { i } # => 1\nx = :sym", ":sym", "v"},
        {"ruby", "f = lambda { i } # => 1\nx = :sym", "# =&gt; 1", "c"},
        {"julia", "c = 'π'  # char\ny = x'", "'π'", "s"},
        {"julia", "c = 'π'  # char\ny = x'", "# char", "c"},
        {"lua", "local function f(x) -- hi\nreturn x ~= nil end", "-- hi", "c"},
        {"lua", "local function f(x) -- hi\nreturn x ~= nil end", "f", "f"},
        {"lua", "local function f(x) -- hi\nreturn x ~= nil end", "nil", "k"},
        {"lua", "--[[ block\ncomment ]] x = 1", "--[[ block\ncomment ]]", "c"},
        {"php", "$r = bar(1)();  // $r = 1", "$r", "v"},
        {"php", "$r = bar(1)();  // $r = 1", "// $r = 1", "c"},
        {"perl", "my @a = ($x % 2); # c", "@a", "v"},
        {"perl", "my @a = ($x % 2); # c", "$x", "v"},
        {"perl", "my @a = ($x % 2); # c", "# c", "c"},
        {"perl", "print $$ref{x}, $#arr;", "$$ref", "v"},
        {"perl", "print $$ref{x}, $#arr;", "$#arr", "v"},

        {"matlab", "q = floor(p) + dirs'; % it's", "% it's", "c"},
        {"octave", "x = [1 2]';\ny = 'str';", "'str'", "s"},
        {"octave", "disp('it''s') # c", "'it''s'", "s"},
        {"octave", "disp('it''s') # c", "# c", "c"},
        {"matlab", "function img = mandel (w)\n  img = w;\nend", "mandel", "f"},
        {"matlab", "function img = mandel (w)\n  img = w;\nend", "img", ""},
        {"matlab", "function [a, b] = f(x) % a = b\n", "f", "f"},
        {"matlab", "function [a, b] = f(x) % a = b\n", "a", ""},
        {"octave", "function show(x)\n  disp(x)\nend", "show", "f"},
        {"sql", "select a from t where b = 'it''s' -- note", "select", "k"},
        {"sql", "select a from t where b = 'it''s' -- note", "'it''s'", "s"},
        {"sql", "select a from t where b = 'it''s' -- note", "-- note", "c"},
        {"sql", "CREATE TABLE t (id INTEGER)", "INTEGER", "t"},
        {"qbasic", "PRINT \"hi\" ' it's", "' it's", "c"},
        {"qbasic", "PRINT \"hi\" ' it's", "PRINT", "k"},
        {"qbasic", "x& = &H10000 MOD n", "&amp;H10000", "m"},
        {"qbasic", "FUNCTION squeeze% (r AS sponge4)", "squeeze%", "f"},
        {"qbasic", "for i = 1 to 10", "to", "k"},
        {"qbasic", "REM a \"comment\"", "REM a \"comment\"", "c"},
        {"vim", "\" comment\nmap <leader>d :call system(\"x\")<cr>", "\" comment", "c"},
        {"vim", "\" comment\nmap <leader>d :call system(\"x\")<cr>", "&lt;leader&gt;", "v"},
        {"vim", "\" comment\nmap <leader>d :call system(\"x\")<cr>", "\"x\"", "s"},
        {"vim", "set encoding=utf-8", "8", ""},
        {"gnuplot", "plot 'a.csv' using 1:2 # c", "plot", "k"},
        {"gnuplot", "plot 'a.csv' using 1:2 # c", "'a.csv'", "s"},
        {"json", "{\"a\": [1, true, \"s\"]}", "\"a\"", "v"},
        {"json", "{\"a\": [1, true, \"s\"]}", "true", "k"},
        {"json", "{\"a\": [1, true, \"s\"]}", "\"s\"", "s"},

        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "defun", "k"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "foo", "f"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "&amp;optional", "k"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "\"doc\"", "s"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "; c", "c"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "?\"", "s"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "'sym", "v"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", ":key", "v"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "#'car", "v"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "#x1F", "m"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "1.5", "m"},
        {"cl", "(defun foo (x &optional y)\n  \"doc\" ; c\n  (list ?\" ?a 'sym :key #'car #x1F 1.5))", "list", ""},
        {"elisp", "(let ((x 1)) (setq x (1+ x)))", "let", "k"},
        {"elisp", "(let ((x 1)) (setq x (1+ x)))", "1+", ""},
        {"lisp", "(let-alist x)", "let", ""},
        {"scheme", "(define (square x) (* x x)) #t #\\a", "square", "f"},
        {"scheme", "(define (square x) (* x x)) #t #\\a", "#t", "k"},
        {"scheme", "(define (square x) (* x x)) #t #\\a", "#\\a", "s"},
        {"clojure", "(defn f [x] (re-find #\"a+\" x)) ; c", "#\"a+\"", "s"},
        {"clojure", "(defn f [x] (re-find #\"a+\" x)) ; c", "f", "f"},
        {"clojure", "(identical? a b)", "?", ""},
        {"wat", "(func $f (param i32) (;c;) (i32.const 1)) ;; x", "$f", "f"},
        {"wat", "(func $f (param i32) (;c;) (i32.const 1)) ;; x", "i32", "t"},
        {"wat", "(func $f (param i32) (;c;) (i32.const 1)) ;; x", "(;c;)", "c"},
        {"wat", "(func $f (param i32) (;c;) (i32.const 1)) ;; x", "i32.const", "k"},
        {"wat", "(func $f (param i32) (;c;) (i32.const 1)) ;; x", ";; x", "c"},

        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "x", "f"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "dd", "p"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", ".L0", "f"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "mov", "k"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "eax", "v"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "dword", "t"},
        {"nasm", "x: dd 0\n.L0: mov eax, dword [rel x] ; c", "; c", "c"},
        {"nasm", "%define N 9\nvmovdqu64 zmm0, [r8d+N]", "%define", "p"},
        {"nasm", "%define N 9\nvmovdqu64 zmm0, [r8d+N]", "N", "f"},
        {"nasm", "%define N 9\nvmovdqu64 zmm0, [r8d+N]", "zmm0", "v"},
        {"nasm", "%define N 9\nvmovdqu64 zmm0, [r8d+N]", "r8d", "v"},
        {"nasm", "mov rdi, 1 # not a comment", "# not a comment", ""},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "1", "f"},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "cmp", "k"},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "%rax", "v"},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "// it's", "c"},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "1b", "f"},
        {"att", "1:  cmp %rax, %rcx  // it's\n    ja 1b # c", "# c", "c"},
        {"att", "movl $1048616, 8(%esp); ret", "$1048616", "m"},
        {"att", "movl $1048616, 8(%esp); ret", "ret", "k"},
        {"att", "movb $'a, %al\ncmpb $'\\n', %al", "'a", "s"},
        {"att", "movb $'a, %al\ncmpb $'\\n', %al", "%al", "v"},
        {"att", "movb $'a, %al\ncmpb $'\\n', %al", "'\\n'", "s"},
        {"att", ".globl f\nf: ret", ".globl", "p"},
        {"att", ".globl f\nf: ret", "f", "f"},
        {"aarch64", "_start: ldr w0, [sp] ; argc", "_start", "f"},
        {"aarch64", "_start: ldr w0, [sp] ; argc", "ldr", "k"},
        {"aarch64", "_start: ldr w0, [sp] ; argc", "w0", "v"},
        {"aarch64", "_start: ldr w0, [sp] ; argc", "sp", "v"},
        {"aarch64", "_start: ldr w0, [sp] ; argc", "; argc", "c"},

        {"sh", "#!/bin/sh\nexport PATH=\"$HOME/bin:$PATH\" # c", "#!/bin/sh", "c"},
        {"sh", "#!/bin/sh\nexport PATH=\"$HOME/bin:$PATH\" # c", "export", "k"},
        {"sh", "#!/bin/sh\nexport PATH=\"$HOME/bin:$PATH\" # c", "PATH", "v"},
        {"sh", "#!/bin/sh\nexport PATH=\"$HOME/bin:$PATH\" # c", "$HOME", "v"},
        {"sh", "#!/bin/sh\nexport PATH=\"$HOME/bin:$PATH\" # c", "# c", "c"},
        {"bash", "echo a#b $# 'it'", "a#b", ""},
        {"bash", "echo a#b $# 'it'", "$#", "v"},
        {"bash", "echo a#b $# 'it'", "'it'", "s"},
        {"sh", "x=\"$(cmd \"$y\")\"; done", "$(", "v"},
        {"sh", "x=\"$(cmd \"$y\")\"; done", "$y", "v"},
        {"sh", "x=\"$(cmd \"$y\")\"; done", "done", "k"},
        {"sh", "for x in a b; do rm x-done; done", "in", "k"},
        {"sh", "for x in a b; do rm x-done; done", "x-done", ""},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", ".POSIX", "p"},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", "CC", "v"},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", "all", "f"},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", "$(CC)", "v"},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", "$@", "v"},
        {"make", ".POSIX:\nCC = cc\nall: main.o\n\t$(CC) -o $@ $^ # c\n", "# c", "c"},
        {"makefile", "x.o: x.c\n    $(CC) -c x.c\n", "$(CC)", "v"},
        {"makefile", "LIBS += -lm\n", "LIBS", "v"},
        {"make", "foo-$(V).tar: $(EL)\n", "foo-", "f"},
        {"make", "foo-$(V).tar: $(EL)\n", "$(V)", "v"},
        {"make", "foo-$(V).tar: $(EL)\n", ".tar", "f"},
        {"diff", "--- a/x\n+++ b/x\n@@ -1 +1 @@\n-old\n+new\n ctx\n", "--- a/x", "gh"},
        {"diff", "--- a/x\n+++ b/x\n@@ -1 +1 @@\n-old\n+new\n ctx\n", "+++ b/x", "gh"},
        {"diff", "--- a/x\n+++ b/x\n@@ -1 +1 @@\n-old\n+new\n ctx\n", "@@ -1 +1 @@", "p"},
        {"diff", "--- a/x\n+++ b/x\n@@ -1 +1 @@\n-old\n+new\n ctx\n", "-old", "gd"},
        {"diff", "--- a/x\n+++ b/x\n@@ -1 +1 @@\n-old\n+new\n ctx\n", "+new", "gi"},
        {"udiff", "--- removed comment\n", "--- removed comment", "gd"},

        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "&lt;?xml version=\"1.0\"?&gt;", "p"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "&lt;a", "k"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "href", "v"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "\"x\"", "s"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "&amp;amp;", "v"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "&lt;!-- c --&gt;", "c"},
        {"xml", "<?xml version=\"1.0\"?>\n<a href=\"x\">t &amp; u<!-- c --></a>", "&lt;/a&gt;", "k"},  // merged
        {"html", "<!DOCTYPE html>\n<br/>", "&lt;!DOCTYPE html&gt;", "p"},
        {"html", "<!DOCTYPE html>\n<br/>", "&lt;br/&gt;", "k"},  // merged
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "---", "p"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "key", "v"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "\"v\"", "s"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "# c", "c"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "2", "m"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "&gt;-", "p"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "folded", "s"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "next", "v"},
        {"yaml", "---\nkey: \"v\" # c\nlist: [a, 2]\ntext: >-\n  folded\n  lines\nnext: true\n", "true", "k"},
        {"yaml", "color: \"#ecffdc\"\n", "\"#ecffdc\"", "s"},
        {"ini", "[core]\nname = value\n; x\n", "[core]", "k"},
        {"ini", "[core]\nname = value\n; x\n", "name", "v"},
        {"ini", "[core]\nname = value\n; x\n", "; x", "c"},
        {"mermaid", "sequenceDiagram\n  %% who\n  A->>B: loop", "sequenceDiagram", "k"},
        {"mermaid", "sequenceDiagram\n  %% who\n  A->>B: loop", "%% who", "c"},
        {"mermaid", "sequenceDiagram\n  %% who\n  A->>B: loop", "loop", ""},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "participant", "k"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "as", "k"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "\"end\"", "s"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "Note", "k"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "right", "k"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "of", "k"},
        {"mermaid", "sequenceDiagram\nparticipant A as \"end\"\nNote right of A: left", "left", ""},
        {"mermaid", "sequenceDiagram\nactor A as the right actor", "right", ""},   // a label
        {"mermaid", "sequenceDiagram\nactor A as the right end", "actor", "k"},
        {"mermaid", "sequenceDiagram\ncreate participant left", "participant", "k"},
        {"mermaid", "sequenceDiagram\ncreate participant left", "left", ""},       // a name
        {"mermaid", "sequenceDiagram\nclass ->> B: x", "class", ""},   // another kind's
        {"mermaid", "sequenceDiagram\nnote over over: x", "note", "k"},
        {"mermaid", "xychart-beta horizontal\nline horizontal [1]", "horizontal", "k"},
        {"mermaid", "gitGraph LR:\ncherry-pick id: \"a\"", "cherry-pick", "k"},
        {"mermaid", "sequenceDiagram\naccTitle: note", "accTitle", "k"},
        {"mermaid", "sequenceDiagram\naccTitle: note", "note", ""},
        {"mermaid", "%% a\n---\ntitle: x\n---\nflowchart LR\nclass a b", "title", ""},
        {"mermaid", "%% a\n---\ntitle: x\n---\nflowchart LR\nclass a b", "flowchart", "k"},
        {"mermaid", "%% a\n---\ntitle: x\n---\nflowchart LR\nclass a b", "class", "k"},
        {"mermaid", "flowchart-elk TD\nnote --> loop\nend", "flowchart-elk", "k"},
        {"mermaid", "flowchart-elk TD\nnote --> loop\nend", "note", ""},
        {"mermaid", "flowchart-elk TD\nnote --> loop\nend", "end", "k"},
        {"mermaid", "pie showData title loop\n\"title\": 3", "showData", "k"},
        {"mermaid", "pie showData title loop\n\"title\": 3", "title", "k"},
        {"mermaid", "C4Context\ntitle x", "C4Context", "k"},
        {"mermaid", "C4Context\ntitle x", "title", "k"},
        {"mermaid", "wardley-beta\ntitle x", "wardley-beta", "k"},
        {"mermaid", "sequenceDiagram\ndetails A: {}", "details", "k"},
        {"mermaid", "%%{init: {\n  'theme': 'dark'\n}}%%\nflowchart TD\nend",
            "%%{init: {\n  'theme': 'dark'\n}}%%", "c"},
        {"mermaid", "%%{init: {\n  'theme': 'dark'\n}}%%\nflowchart TD\nend", "flowchart", "k"},
        {"mermaid", "%%{init: {}}%% flowchart TD\nend", "flowchart", "k"},
        {"mermaid", "%%{init: {}\nflowchart TD\nend", "flowchart", "k"},     // not closed
        {"mermaid", "%%{init: {}\nflowchart TD\nend", "%%{init: {}", "c"},
        {"mermaid", "a\ntitle x", "a", ""},      // shorter than any kind
        {"mermaid", "sankey-beta\n%% a,b,1\n\"note, end\",end,5", "sankey-beta", "k"},
        {"mermaid", "sankey-beta\n%% a,b,1\n\"note, end\",end,5", "%% a,b,1", "c"},
        {"mermaid", "sankey-beta\n%% a,b,1\n\"note, end\",end,5", "\"note, end\"", "s"},
        {"mermaid", "sankey-beta\n%% a,b,1\n\"note, end\",end,5", ",end,5", ""},
        {"mermaid", "sankey\nclass a,note over,5", "sankey", "k"},
        {"mermaid", "sankey\nclass a,note over,5", "class a,note over", ""},  // names
        {"mermaid", "->\ntitle x", "title", ""},
        {"mermaid", "pie\nshowData\n\"a\": 3", "showData", "k"},
        {"mermaid", "gantt\ninclusiveEndDates\ntopAxis", "inclusiveEndDates", "k"},
        {"mermaid", "gantt\ninclusiveEndDates\ntopAxis", "topAxis", "k"},
        {"mermaid", "pie-", "pie", ""},
        {"mermaid", "end-note\ntitle x", "end-note", ""},
        {"mermaid", "pies\ntitle x", "pies", ""},
        {"mermaid", "pies\ntitle x", "title", ""},
        {"mermaid", "stateDiagram-v2\n  end-user --> loop", "stateDiagram-v2", "k"},
        {"mermaid", "stateDiagram-v2\n  end-user --> loop", "end-user", ""},
        {"mermaid", "stateDiagram-v2\n  end-user --> loop", "loop", ""},
        {"mermaid", "stateDiagram-v2\nstate \"a b\" as end\nend note", "as", "k"},
        {"mermaid", "stateDiagram-v2\nstate \"a b\" as c\nend note", "note", "k"},
        {"mermaid", "stateDiagram-v2\ntitle x\nclick a href \"u\"", "title", "k"},
        {"mermaid", "stateDiagram-v2\ntitle x\nclick a href \"u\"", "click", "k"},
        {"mermaid", "classDiagram\ncssClass \"A\" b\nnote for A \"x\"", "cssClass", "k"},
        {"mermaid", "classDiagram\ncssClass \"A\" b\nnote for A \"x\"", "note", "k"},
        {"mermaid", "erDiagram\ntitle x\nA ||--o{ B : click", "title", "k"},
        {"mermaid", "erDiagram\ntitle x\nA ||--o{ B : click", "click", ""},
        {"pc", "prefix=/usr\nCflags: -I${prefix}/include", "prefix", "v"},
        {"pc", "prefix=/usr\nCflags: -I${prefix}/include", "Cflags", "k"},
        {"pc", "prefix=/usr\nCflags: -I${prefix}/include", "${prefix}", "v"},
        {"obj", "# cube\nv -1.0 +1.0 0\nf 1//2 3//4", "# cube", "c"},
        {"obj", "# cube\nv -1.0 +1.0 0\nf 1//2 3//4", "v", "k"},
        {"obj", "# cube\nv -1.0 +1.0 0\nf 1//2 3//4", "-1.0", "m"},
        {"obj", "# cube\nv -1.0 +1.0 0\nf 1//2 3//4", "+1.0", "m"},
        {"obj", "# cube\nv -1.0 +1.0 0\nf 1//2 3//4", "4", "m"},
        {"bat", "@echo off\nrem comment\ncc %* %1 %PATH%", "echo", "k"},
        {"bat", "@echo off\nrem comment\ncc %* %1 %PATH%", "rem comment", "c"},
        {"bat", "@echo off\nrem comment\ncc %* %1 %PATH%", "%*", "v"},
        {"bat", "@echo off\nrem comment\ncc %* %1 %PATH%", "%1", "v"},
        {"bat", "@echo off\nrem comment\ncc %* %1 %PATH%", "%PATH%", "v"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a    = perm;
        Str   html = hlrender(&a, cases[i].lang, cases[i].code, scratch);
        Str   name = concat(&a, concat(&a, cases[i].lang, ": "), cases[i].tok);
        if (!expect(t, name, hlclassof(html, cases[i].tok), cases[i].cls)) {
            fprintf(stderr, "  in:   [");
            printstr(stderr, html);
            fprintf(stderr, "]\n");
        }
    }

    // Exact output, unknown languages, and no language
    {
        Arena a     = perm;
        b32   known = 0;
        Str   html  = hlrender(&a, "c", "a<b && c>d", scratch, &known);
        expect(t, "hl.escape", html, "a&lt;b &amp;&amp; c&gt;d");
        expect(t, "hl.known", known ? Str("yes") : Str("no"), "yes");
        html = hlrender(&a, "c", "x = 'a'; // <b>", scratch);
        expect(t, "hl.exact", html,
               "x = <span class=\"s\">'a'</span>; "
               "<span class=\"c\">// &lt;b&gt;</span>");
        html = hlrender(&a, "bf", "<+>", scratch, &known);
        expect(t, "hl.unknown", html, "&lt;+&gt;");
        expect(t, "hl.unknown.ret", known ? Str("yes") : Str("no"), "no");
        html = hlrender(&a, "", "<+>", scratch, &known);
        expect(t, "hl.nolang", html, "&lt;+&gt;");
        expect(t, "hl.nolang.ret", known ? Str("yes") : Str("no"), "yes");
        html = hlrender(&a, "sh", "x=\"$(cmd \"$y\")\"", scratch);
        expect(t, "hl.nested", html, hlflatten(&a,
               "<span class=\"v\">x</span>=<span class=\"s\">\""
               "<span class=\"v\">$(</span>cmd <span class=\"s\">\""
               "<span class=\"v\">$y</span>\"</span><span class=\"v\">)</span>"
               "\"</span>"));
        expect(t, "hl.flatten", html,
               "<span class=\"v\">x</span>=<span class=\"s\">\"</span>"
               "<span class=\"v\">$(</span><span class=\"s\">cmd \"</span>"
               "<span class=\"v\">$y</span><span class=\"s\">\"</span>"
               "<span class=\"v\">)</span><span class=\"s\">\"</span>");
        html = hlrender(&a, "c++", "template<typename T>\nT *f(T x);", scratch);
        expect(t, "hl.known", hlcount(html, "<span class=\"t\">T</span>") == 3 ? Str("ok") : html, "ok");
        html = hlrender(&a, "c", "typedef long size;\nsize n;", scratch);
        expect(t, "hl.typedef", hlcount(html, "<span class=\"t\">size</span>") == 2 ? Str("ok") : html, "ok");
    }

    // Every tag used by the blog is known
    for (iz i = 0; i < countof(hltags); i++) {
        Arena a     = perm;
        b32   known = 0;
        hlrender(&a, hltags[i], "x", scratch, &known);
        expect(t, hltags[i], known ? Str("known") : Str("unknown"), "known");
    }

    // Word tables must be sorted for bisection
    {
        Slice<HlWords> tables = {};
        Arena a = perm;
        for (iz i = 0; i < countof(hltags); i++) {
            HlLang l = hllang(hltags[i]);
            tables = push(&a, tables, l.keywords);
            tables = push(&a, tables, l.soft);
            tables = push(&a, tables, l.types);
            tables = push(&a, tables, l.defs);
            tables = push(&a, tables, l.tdefs);
            tables = push(&a, tables, l.prefixes);
        }
        HlWords special[] = {
            HLWORDS(valuekeywords), HLWORDS(lispheads), HLWORDS(lispdefs),
            HLWORDS(watdefs), HLWORDS(wattypes), HLWORDS(nasmdirectives),
            HLWORDS(nasmsizes), HLWORDS(asmprefixes), HLWORDS(x86regs),
            HLWORDS(a64regs), HLWORDS(shkeywords), HLWORDS(makedirectives),
            HLWORDS(batkeywords), HLWORDS(yamlkeywords), HLWORDS(basicrem),
            HLWORDS(rustraws), HLWORDS(pskeywords), HLWORDS(psoperators),
            HLWORDS(psdefs), HLWORDS(csskeywords), HLWORDS(cssdefs),
            HLWORDS(dockerwords), HLWORDS(dockershell),
        };
        for (iz i = 0; i < countof(special); i++) {
            tables = push(&a, tables, special[i]);
        }
        Str bad = {};
        for (iz i = 0; i < tables.len; i++) {
            HlWords w = tables[i];
            for (iz j = 1; j < w.len; j++) {
                if (compare(w.data[j-1], w.data[j]) >= 0) bad = w.data[j];
            }
        }
        expect(t, "hl.sorted", bad, "");
    }

    // Arbitrary input never loses text or runs away
    {
        static u8 alphabet[] =
            "\"'`/\\*#;%$@(){}[]<>&:=.-+!?,|~^ \t\n\n0x1aeZ_Lr\xce\xbb";
        u64 rng  = 1;
        Str fail = {};
        for (i32 n = 0; n < 300 && !fail.len; n++) {
            u8 buf[64];
            rng = rng*0x3243f6a8885a308d + 1;
            iz len = (iz)(rng >> 58);
            for (iz k = 0; k < len; k++) {
                rng = rng*0x3243f6a8885a308d + 1;
                buf[k] = alphabet[(rng >> 33) % (countof(alphabet) - 1)];
            }
            Str code = {buf, len};
            for (iz i = 0; i < countof(hltags); i++) {
                Arena     a = perm;
                Highlight h = highlight(&a, hltags[i], code);
                if (!hlroundtrip(h.toks, code)) {
                    fail = concat(&perm, concat(&perm, hltags[i], ": "), code);
                    break;
                }
            }
        }
        expect(t, "hl.fuzz", fail, "");
    }

    // Tags are case-insensitive and have aliases
    {
        Arena a = perm;
        struct { Str tag; b32 known; } tags[] = {
            {"C", 1}, {"Python", 1}, {"h", 1}, {"hpp", 1}, {"cc", 1},
            {"cxx", 1}, {"shell", 1}, {"console", 1}, {"zsh", 1},
            {"rs", 1}, {"rust,ignore", 1}, {"rust,should_panic", 1},
            {"ts", 1}, {"tsx", 1}, {"jsx", 1}, {"yml", 1}, {"YAML", 1},
            {" c ", 1}, {"text", 1}, {"Markdown", 1}, {"brainfuck", 0},
            {"averyveryverylongtagname", 0},
        };
        for (iz i = 0; i < countof(tags); i++) {
            b32 known = 0;
            hlrender(&a, tags[i].tag, "x", scratch, &known);
            Str name = concat(&a, "hl.alias.", tags[i].tag);
            expect(t, name, istr(&a, known), istr(&a, tags[i].known));
        }
        Str c   = hlrender(&a, "c", "int x; // y", scratch);
        Str cap = hlrender(&a, "C", "int x; // y", scratch);
        Str hpp = hlrender(&a, "hpp", "template<typename T> T x;", scratch);
        Str cpp = hlrender(&a, "cpp", "template<typename T> T x;", scratch);
        expect(t, "hl.alias.same", istr(&a, c==cap && hpp==cpp), "1");
    }

    // Unknown and empty code: one plain token, or none
    {
        Arena     a = perm;
        Highlight h = highlight(&a, "bf", "<+>");
        expect(t, "hl.plaintok", istr(&a, h.toks.len==1 && h.toks[0].cls==HL_PLAIN), "1");
        h = highlight(&a, "c", "");
        expect(t, "hl.empty", istr(&a, h.toks.len), "0");
        h = highlight(&a, "", "");
        expect(t, "hl.emptynolang", istr(&a, h.toks.len), "0");
    }

    // Adjacent runs of one class merge into one token
    {
        Arena     a = perm;
        Str       code = "/* a */// b\n";
        Highlight h = highlight(&a, "c", code);
        expect(t, "hl.merge", istr(&a, h.toks.len), "2");
    }

    // Deep shell nesting stays balanced past the class stack
    {
        Arena a    = perm;
        Buf   code(&a, 256);
        for (i32 i = 0; i < 20; i++) print(&code, "\"$(");
        print(&code, "x");
        for (i32 i = 0; i < 20; i++) print(&code, ")\"");
        Highlight h = highlight(&a, "sh", finish(&code));
        expect(t, "hl.deep", istr(&a, hlroundtrip(h.toks, finish(&code))), "1");
    }

    // Files' languages by name
    {
        struct { Str name; Str want; } files[] = {
            {"main.c", "c"},
            {"src/ui.CPP", "cpp"},
            {"a/b.hpp", "cpp"},
            {"x.ts", "typescript"},
            {"A.cs", "csharp"},
            {"a.module.css", "css"},
            {"build.gradle.kts", "kotlin"},
            {"App.swift", "swift"},
            {"x.ps1", "powershell"},
            {"docker/Dockerfile", "dockerfile"},
            {"Dockerfile.dev", "dockerfile"},
            {"Containerfile", "dockerfile"},
            {"C:\\w\\run.py", "py"},
            {"Makefile", "make"},
            {"src/GNUmakefile", "make"},
            {"rules.mk", "make"},
            {"Cargo.toml", "ini"},
            {"lib.pm", "perl"},
            {"notes.md", ""},
            {"main.rs", "rust"},
            {"main.zig", ""},
            {"README", ""},
            {".bashrc", ""},
            {"dir.c/x", ""},
            {"x.", ""},
        };
        for (iz i = 0; i < countof(files); i++) {
            u8 buf[16];
            expect(t, concat(&perm, "hl.file.", files[i].name),
                   hlfile(files[i].name, buf, countof(buf)), files[i].want);
        }

        // Fences take the same aliases
        u8 buf[16];
        expect(t, "hl.alias.toml", hlalias("TOML", buf, countof(buf)), "ini");
        expect(t, "hl.alias.vegalite", hlalias("Vega-Lite", buf, countof(buf)), "json");
        expect(t, "hl.alias.vega", hlalias("vega", buf, countof(buf)), "json");
        expect(t, "hl.alias.pl", hlalias("pl", buf, countof(buf)), "perl");
    }
}
