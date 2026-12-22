// Markdown document tests: structure, styles, source offsets, code
// exactness, and pathological input.

// Render a document compactly, one block per line:
//   TYPE[attrs]: piece|piece|...
// with " +" for a block that continues text an image split, and an
// image's source as " src=...",
// with each piece as "styles:text", styles from "bicslhdk" (bold,
// italic, code, strike, link, header, dim, key), "~" for synthetic
// text, "[" and "]" for a <kbd> span's first and last pieces, "/class"
// for a highlighted token, and newlines shown as \n.
static Str docshow(Arena *a, Doc *d)
{
    Buf b(a, 256);
    for (iz i = 0; i < d->blocks.len; i++) {
        DocBlock *k = &d->blocks[i];
        static char const types[] = "PHCIRTLSGM";
        putbyte(&b, (u8)types[k->type]);
        if (k->type == DOC_HEADING) print(&b, (i64)k->level);
        if (k->depth) { print(&b, " d"); print(&b, (i64)k->depth); }
        if (k->quote) { print(&b, " q"); print(&b, (i64)k->quote); }
        if (k->item) {
            if (k->number < 0) {
                print(&b, " -");
            } else {
                putbyte(&b, ' ');
                print(&b, (i64)k->number);
                putbyte(&b, '.');
            }
        }
        if (k->task) print(&b, k->task==2 ? Str(" [x]") : Str(" [ ]"));
        if (k->cont) print(&b, " +");
        if (k->type == DOC_IMAGE) { print(&b, " src="); print(&b, d->links[k->img]); }
        if (k->why.len) { print(&b, " why="); print(&b, k->why); }
        if (k->lang.len) { print(&b, " lang="); print(&b, k->lang); }
        if (k->type==DOC_CODE && k->fence && !k->closed) print(&b, " open");
        if (k->chart) { print(&b, " chart"); print(&b, (i64)k->chart); }
        if (k->type == DOC_CELL) {
            print(&b, " t");  print(&b, (i64)k->table);
            print(&b, "r");   print(&b, (i64)k->row);
            print(&b, "c");   print(&b, (i64)k->col);
            if (k->align) { print(&b, "a"); print(&b, (i64)k->align); }
            if (k->keyed) print(&b, " k");
        }
        print(&b, ":");
        for (i32 j = 0; j < k->npiece; j++) {
            Piece *p = &d->pieces[k->piece0+j];
            putbyte(&b, j ? '|' : ' ');
            static char const names[] = "bicslhdk";
            b32 any = 0;
            for (i32 s = 0; s < 8; s++) {
                if (p->style & (1<<s)) {
                    putbyte(&b, (u8)names[s]);
                    any = 1;
                }
            }
            if (p->flags & PIECE_SYNTH) { putbyte(&b, '~'); any = 1; }
            if (p->flags & PIECE_KBD0)  { putbyte(&b, '['); any = 1; }
            if (p->flags & PIECE_KBD1)  { putbyte(&b, ']'); any = 1; }
            if (p->flags & PIECE_MATH)  { putbyte(&b, p->flags&PIECE_DISPLAY ? '%' : '$'); any = 1; }
            if (p->hl) {
                putbyte(&b, '/');
                print(&b, hlclasses[p->hl]);
                any = 1;
            }
            if (any) putbyte(&b, ':');
            for (iz c = 0; c < p->text.len; c++) {
                if (p->text[c] == '\n') {
                    print(&b, "\\n");
                } else {
                    putbyte(&b, p->text[c]);
                }
            }
        }
        putbyte(&b, '\n');
    }
    return finish(&b);
}

// The code of a code block, as its piece texts concatenated.
static Str doccode(Arena *a, Doc *d, iz block)
{
    Buf    b(a, 64);
    DocBlock *k = &d->blocks[block];
    for (i32 j = 0; j < k->npiece; j++) {
        print(&b, d->pieces[k->piece0+j].text);
    }
    return finish(&b);
}

// Check the offset invariants of every piece, returning a description
// of the first violation, or "" if none.
static Str doccheck(Arena *a, Doc *d)
{
    Str src = d->src;
    for (iz i = 0; i < d->blocks.len; i++) {
        DocBlock *k = &d->blocks[i];
        if (k->off0<0 || k->off0>k->off1 || k->off1>src.len) {
            return concat(a, "block range ", istr(a, i));
        }
        i32 last = k->off0;
        for (i32 j = 0; j < k->npiece; j++) {
            Piece *p = &d->pieces[k->piece0+j];
            if (p->off<0 || p->len<0 || p->off+p->len>src.len) {
                return concat(a, "piece range ", istr(a, k->piece0+j));
            }
            if (p->off < last) {
                return concat(a, "piece order ", istr(a, k->piece0+j));
            }
            last = p->off;
            if (p->flags & PIECE_SYNTH) {
                if (p->len) return concat(a, "synthetic len ", istr(a, k->piece0+j));
            } else if (!pieceatomic(p)) {
                Str at = takehead(cuthead(src, p->off), p->len);
                if (!(at == p->text)) {
                    return concat(a, "piece text ", istr(a, k->piece0+j));
                }
            }
        }
    }
    return "";
}

static Str mdshow(Arena *a, Str src)
{
    Doc *d   = parsedoc(a, src, 0);
    Str  bad = doccheck(a, d);
    return bad.len ? bad : docshow(a, d);
}

// A source document's blocks' ranges: "off0-off1 ..."
static Str sourceranges(Arena *a, Doc *d)
{
    Buf b(a, 64);
    for (iz i = 0; i < d->blocks.len; i++) {
        if (i) putbyte(&b, ' ');
        print(&b, (i64)d->blocks[i].off0);
        putbyte(&b, '-');
        print(&b, (i64)d->blocks[i].off1);
    }
    return finish(&b);
}

static Str sourceshow(Arena *a, Str src, Slice<HlTok> toks, i32 tokoff)
{
    Doc *d   = parsesource(a, src, toks, tokoff);
    Str  bad = doccheck(a, d);
    return bad.len ? bad : docshow(a, d);
}

// Source files' lines (parsesource), as a Files tab shows them
static void test_docsource(Test *t)
{
    Arena perm = t->perm;

    {
        Arena a = perm;
        struct { Str name, src, want; } cases[] = {
            {"doc.source.lines", "a\nbb\n\n\tc ", "S: c:a\nS: c:bb\nS:\nS: c:\tc \n"},
            {"doc.source.final", "a\n", "S: c:a\n"},
            {"doc.source.blank", "a\n\n", "S: c:a\nS:\n"},
            {"doc.source.newline", "\n", "S:\n"},
            {"doc.source.empty", "", "S:\n"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            expect(t, cases[i].name, sourceshow(&a, cases[i].src, {}, 0), cases[i].want);
        }
    }

    // Empty lines are at their own offsets, not the previous line's end
    {
        Arena a = perm;
        Doc  *d = parsesource(&a, "ab\n\n\nc\n", {}, 0);
        expect(t, "doc.source.offsets", sourceranges(&a, d), "0-2 3-3 4-4 5-6");
        expect(t, "doc.source.nolinks", doclinkat(d, 0), "");
    }

    // Chunks share the file's tokens: a comment spanning a chunk
    // boundary is a comment in both
    {
        Arena        a    = perm;
        Str          text = "int x; /* one\ntwo\nthree */ y;\n";
        Slice<HlTok> toks = hlsource(&a, "c", text);
        i32          at   = (i32)(cut(cut(text, '\n').tail, '\n').tail.data - text.data);
        Str          one  = takehead(text, at);
        Str          two  = cuthead(text, at);
        expect(t, "doc.source.chunk0", sourceshow(&a, one, toks, 0),
               "S: c/t:int|c: x; |c/c:/* one\nS: c/c:two\n");
        expect(t, "doc.source.chunk1", sourceshow(&a, two, toks, at),
               "S: c/c:three */|c: y;\n");
    }

    // Text past DOC_HLMAX is plain
    {
        Arena a   = perm;
        Str   cmt = "/* c */\n";
        iz    n   = DOC_HLMAX/cmt.len + 2;
        Str   src = {allocbytes(&a, n*cmt.len), n*cmt.len};
        for (iz i = 0; i < n; i++) {
            copybytes(src.data+i*cmt.len, cmt.data, cmt.len);
        }
        Slice<HlTok> toks = hlsource(&a, "c", src);
        i32          last = (i32)(src.len - cmt.len);
        expect(t, "doc.source.hlhead", sourceshow(&a, takehead(src, cmt.len), toks, 0),
               "S: c/c:/* c */\n");
        expect(t, "doc.source.hlmax", sourceshow(&a, cuthead(src, last), toks, last),
               "S: c:/* c */\n");
    }
}

// A file's Markdown, its frontmatter a table of its keys (addfront)
static void test_docfront(Test *t)
{
    Arena perm = t->perm;

    struct { Str name, src, want; } cases[] = {
        {"docfront.folded",
         "---\nname: x\ndescription: >-\n  Line one\n  line two\n\n  Para\n---\n# Title\n",
         "T t0r0c0 k: b:name\n"
         "T t0r0c1 k: x\n"
         "T t0r1c0 k: b:description\n"
         "T t0r1c1 k: Line one|~:\\n|line two|~:\\n|Para\n"
         "H1: Title\n"},
        // Quotes dropped; a list's items and a literal's lines each on
        // a line, its blank line kept; comments left out
        {"docfront.kinds",
         "---\n# about\ntitle: \"Quoted: yes\"\ntags:\n  - a\n  - b\n"
         "body: |\n  one\n\n  two\n# end\n---\ntext",
         "T t0r0c0 k: b:title\n"
         "T t0r0c1 k: Quoted: yes\n"
         "T t0r1c0 k: b:tags\n"
         "T t0r1c1 k: - a|~:\\n|- b\n"
         "T t0r2c0 k: b:body\n"
         "T t0r2c1 k: one|~:\\n|~:\\n|two\n"
         "P: text\n"},
        {"docfront.crlf", "\xef\xbb\xbf---\r\na: b\r\n...\r\nx",
         "T t0r0c0 k: b:a\nT t0r0c1 k: b\nP: x\n"},
        {"docfront.only", "---\na: 1\n---",
         "T t0r0c0 k: b:a\nT t0r0c1 k: 1\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a   = perm;
        Doc  *d   = parsedoc(&a, cases[i].src, 0, 0, 1);
        Str   bad = doccheck(&a, d);
        expect(t, cases[i].name, bad.len ? bad : docshow(&a, d), cases[i].want);
    }

    // No frontmatter, or none a table shows: Markdown as before, rules
    // and all; and a message's opening rule is never frontmatter
    Str same[] = {
        "---\nJust text\n---\nmore",
        "---\na: b\n",
        "---\n---\nx",
        "---\n- a\n- b\n---\n",
        "---\nkey:value\n---\n",
        "x\n---\na: b\n---\n",
    };
    for (iz i = 0; i < countof(same); i++) {
        Arena a = perm;
        Str   s = docshow(&a, parsedoc(&a, same[i], 0, 0, 1));
        expect(t, concat(&a, "docfront.same.", istr(&a, i)), s, docshow(&a, parsedoc(&a, same[i], 0)));
    }
    Arena a = perm;
    expect(t, "docfront.message", mdshow(&a, "---\na: b\n---\n"),
           docshow(&a, parsedoc(&a, "---\na: b\n---\n", 0)));
    Str m = mdshow(&a, "---\na: b\n---\n");
    expect(t, "docfront.message.notable", find(m, "T t0")<0 ? Str("no table") : m, "no table");
}

static void test_doc(Test *t)
{
    Arena perm = t->perm;

    struct { Str name, src, want; } cases[] = {
        {"doc.empty", "", ""},
        {"doc.para", "Hello **world**, *it* is `code` and ~~gone~~.",
         "P: Hello |b:world|, |i:it| is |c:code| and |s:gone|.\n"},
        {"doc.soft", "one\ntwo  \nthree\\\nfour",
         "P: one|~:\\n|two|~:\\n|three|~:\\n|four\n"},
        {"doc.paras", "a\n\nb", "P: a\nP: b\n"},
        {"doc.heading", "# One\n### Three *x*",
         "H1: One\nH3: Three |i:x\n"},
        {"doc.link", "see [the site](http://x.y) now",
         "P: see |l:the site| now\n"},
        {"doc.autolink", "go to https://example.com.",
         "P: go to |l:https://example.com|.\n"},
        {"doc.nohtml", "a <b>bold</b> Vec<T> <thinking>",
         "P: a <b>bold</b> Vec<T> <thinking>\n"},
        // <kbd> alone is read, its tags hidden; a stray </kbd> is text,
        // and one left open ends with its block
        {"doc.kbd", "press <kbd>Ctrl+,</kbd> now",
         "P: press |k[]:Ctrl+,| now\n"},
        {"doc.kbdcase", "<KBD>Page Up</Kbd>", "P: k[]:Page Up\n"},
        {"doc.kbdpieces", "<kbd>Ctrl</kbd>+<kbd>&lt;</kbd>",
         "P: k[]:Ctrl|+|k[]:<\n"},
        {"doc.kbdstyled", "<kbd>a *b*</kbd>", "P: k[:a |ik]:b\n"},
        {"doc.kbdstray", "a </kbd> b", "P: a </kbd> b\n"},
        {"doc.kbdopen", "<kbd>x\n\ny", "P: k[:x\nP: y\n"},
        {"doc.kbdempty", "<kbd></kbd>x", "P: x\n"},
        {"doc.kbdcode", "`<kbd>x</kbd>`", "P: c:<kbd>x</kbd>\n"},
        {"doc.entity", "&amp; &lt;x&gt; &#65;&#x42; &nbsp; &bogus;",
         "P: &| |<|x|>| |A|B| |&nbsp;| |&bogus;\n"},
        {"doc.escape", "\\*not\\*", "P: *|not|*\n"},
        {"doc.tight", "- a\n- b\n  - c\n- d",
         "I d1 -: a\nI d1 -: b\nI d2 -: c\nI d1 -: d\n"},
        {"doc.loose", "1. a\n\n   more\n\n2. b",
         "P d1 1.: a\nP d1: more\nP d1 2.: b\n"},
        {"doc.start", "7) x\n8) y", "I d1 7.: x\nI d1 8.: y\n"},
        {"doc.tasks", "- [ ] todo\n- [x] done",
         "I d1 - [ ]: todo\nI d1 - [x]: done\n"},
        {"doc.emptyitem", "- \n- b", "I d1 -:\nI d1 -: b\n"},
        {"doc.quote", "> a\n>> b\n\nc", "P q1: a\nP q2: b\nP: c\n"},
        {"doc.listquote", "- > q", "P d1 q1 -: q\n"},
        {"doc.hr", "a\n\n---\n\nb", "P: a\nR:\nP: b\n"},
        {"doc.table", "| a | b |\n|:-:|--:|\n| 1 | 2 |",
         "T t0r0c0a1: h:a\nT t0r0c1a2: h:b\nT t0r1c0a1: 1\nT t0r1c1a2: 2\n"},
        {"doc.code", "```c\nint x;\n```",
         "C lang=c: c/t:int|c: x;|c~:\\n\n"},
        {"doc.indented", "    plain\n", "C: c:plain|c~:\\n\n"},
        {"doc.unclosed", "text\n```py\nx = 1\n\nmore",
         "P: text\nC lang=py open: c:x = |c/m:1|c~:\\n|c~:\\n|c:more|c~:\\n\n"},
        {"doc.blankclosed", "```sh\necho\n\n```\n\nafter",
         "C lang=sh: c/k:echo|c~:\\n|c~:\\n\nP: after\n"},
        {"doc.tildes", "~~~sh\necho\n~~~", "C lang=sh: c/k:echo|c~:\\n\n"},
        {"doc.tildeopen", "```sh\necho\n~~~", "C lang=sh open: c/k:echo|c~:\\n|c:~~~|c~:\\n\n"},
        {"doc.quoteopen", "> ```sh\n> echo\n\nafter",
         "C q1 lang=sh open: c/k:echo|c~:\\n\nP: after\n"},
        {"doc.listclosed", "- x\n\n  ```sh\n  echo\n\n  ```",
         "P d1 -: x\nC d1 lang=sh: c/k:echo|c~:\\n|c~:\\n\n"},
        {"doc.emptyclosed", "```sh\n```", "C lang=sh:\n"},
        // A chart's lang, set on fenced blocks alone (chart.cpp's chartlang)
        {"doc.chart", "```vega-lite\n1\n```", "C lang=vega-lite chart1: c/m:1|c~:\\n\n"},
        {"doc.chartcase", "```VegaLite\n1\n```", "C lang=VegaLite chart1: c/m:1|c~:\\n\n"},
        {"doc.chartvega", "```vega\n1", "C lang=vega open chart2: c/m:1|c~:\\n\n"},
        {"doc.chartjson", "```json\n1\n```", "C lang=json: c/m:1|c~:\\n\n"},
        {"doc.diagram", "```mermaid\npie\n```", "C lang=mermaid chart3: c/k:pie|c~:\\n\n"},
        // md4c, closing a fenced block, decides: a line of fence only
        // after a quote's or list item's code closes it lazily...
        {"doc.quoteout", "> ```vega-lite\n> 1\n```\nmore",
         "C q1 lang=vega-lite chart1: c/m:1|c~:\\n\nP: more\n"},
        {"doc.listout", "- x\n\n  ```vega-lite\n  1\n```\nmore",
         "P d1 -: x\nC d1 lang=vega-lite chart1: c/m:1|c~:\\n\nP: more\n"},
        {"doc.listblank", "- ```vega-lite\n  1\n\n```\nmore",
         "C d1 - lang=vega-lite chart1: c/m:1|c~:\\n|c~:\\n\nP: more\n"},
        // ...but past a blank line that ends the quote, opens a block of
        // its own, leaving the quote's open
        {"doc.quotebreak", "> ```vega-lite\n> 1\n\n> ```",
         "C q1 lang=vega-lite open chart1: c/m:1|c~:\\n\nC q1 open:\n"},
        {"doc.quotebreakout", "> ```sh\n> a\n\n```",
         "C q1 lang=sh open: c:a|c~:\\n\nC open:\n"},
        {"doc.quotebreaktext", "> ```sh\n> a\n\n> ```\n> b",
         "C q1 lang=sh open: c:a|c~:\\n\nC q1 open: c:b|c~:\\n\n"},
        // A close that is one, an empty block or one with text after
        {"doc.closedthenopen", "```sh\na\n```\n```vega-lite",
         "C lang=sh: c:a|c~:\\n\nC lang=vega-lite open chart1:\n"},
        {"doc.closedthenopennl", "```sh\na\n```\n```\n",
         "C lang=sh: c:a|c~:\\n\nC open:\n"},
        {"doc.closedthenempty", "```sh\na\n```\n```\n```",
         "C lang=sh: c:a|c~:\\n\nC:\n"},
        {"doc.closedthencode", "```sh\na\n```\n```\nb\n```",
         "C lang=sh: c:a|c~:\\n\nC: c:b|c~:\\n\n"},
        {"doc.listclosedout", "- ```sh\n  a\n  ```\n```\nb",
         "C d1 - lang=sh: c:a|c~:\\n\nC open: c:b|c~:\\n\n"},
        {"doc.codeinlist", "- x\n\n  ```\n  y\n  ```",
         "P d1 -: x\nC d1: c:y|c~:\\n\n"},
        {"doc.footnote", "a[^1]\n\n[^1]: note",
         "P: a|l~:[1]\nP: note\n"},
        // An image of a file is a block, splitting the text it is in;
        // the rest of that text, if any, continues it (+). Breaks
        // between images go. Other images stay alt text, and one in a
        // link keeps the link, after it too.
        {"doc.image", "![a plot](out/p.png)", "G src=out/p.png: id:a plot\n"},
        {"doc.imagenoalt", "![](dir/p.png)", "G src=dir/p.png: id~:p.png\n"},
        {"doc.imagetext", "Here: ![p](p.png) and more.",
         "P: Here: \nG + src=p.png: id:p\nP +:  and more.\n"},
        {"doc.imagelines", "See:\n![p](p.png)\nThat is all.",
         "P: See:\nG + src=p.png: id:p\nP +: That is all.\n"},
        {"doc.images", "![a](a.png)\n![b](b.png)  \n![c](c.png)",
         "G src=a.png: id:a\nG + src=b.png: id:b\nG + src=c.png: id:c\n"},
        {"doc.imagestyled", "![a *b* `c`](a.png)",
         "G src=a.png: id:a |id:b|id: |icd:c\n"},
        {"doc.imageitem", "- ![a](a.png) x\n- y",
         "G d1 - src=a.png: id:a\nI d1 +:  x\nI d1 -: y\n"},
        {"doc.imageloose", "1. ![a](a.png)\n\n2. b",
         "G d1 1. src=a.png: id:a\nP d1 2.: b\n"},
        {"doc.imagequote", "> ![a](a.png)", "G q1 src=a.png: id:a\n"},
        {"doc.imagefile", "![a](file:///tmp/a.png)", "G src=file:///tmp/a.png: id:a\n"},
        {"doc.imageurl", "![a](https://x.y/a.png) b", "P: il:a| b\n"},
        {"doc.imagenet", "![a](file://host/a.png)", "P: il:a\n"},
        {"doc.imagehead", "# ![a](a.png)", "H1: il:a\n"},
        {"doc.imagecell", "| ![a](a.png) |\n|---|\n| x |",
         "T t0r0c0: ilh:a\nT t0r1c0: x\n"},
        {"doc.imagelink", "[![a](a.png) b](https://x.y) c", "P: il:a|l: b| c\n"},
        {"doc.imagenest", "![a ![b](b.png) c](a.png)", "G src=a.png: id:a |id:b|id: c\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a = perm;
        expect(t, cases[i].name, mdshow(&a, cases[i].src), cases[i].want);
    }

    // Code is byte-exact: tabs, trailing spaces, inner blank lines, and
    // CRLF line ends (the CR is not code, as in a CRLF file it is not)
    {
        Arena a = perm;
        struct { Str src, code; } cases[] = {
            {"```\n\tx\t \n\n  y  \n```\n", "\tx\t \n\n  y  \n"},
            {"```make\nall:\n\tcc -o x x.c\n```", "all:\n\tcc -o x x.c\n"},
            {"> ```\n> \tq\n> ```", "\tq\n"},
            {"- ```\n  \t  t\n  ```", "\t  t\n"},
            {"```\n                    deep\n```", "                    deep\n"},
            {"```\r\na\r\n```\r\n", "a\n"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Doc *d = parsedoc(&a, cases[i].src, 0);
            iz   c = -1;
            for (iz k = 0; k < d->blocks.len && c<0; k++) {
                if (d->blocks[k].type == DOC_CODE) c = k;
            }
            Str name = concat(&a, "doc.exact", istr(&a, i));
            expect(t, name, c<0 ? Str("(no code)") : doccode(&a, d, c), cases[i].code);
            expect(t, concat(&a, name, ".check"), doccheck(&a, d), "");
        }
        // The tab came from the source, not md4c's spaces
        Doc   *d = parsedoc(&a, "```\n\tx\n```", 0);
        Piece *p = &d->pieces[d->blocks[0].piece0];
        expect(t, "doc.tabsource", istr(&a, p->off*10 + p->len), "41");
    }

    // Block ranges, and rules and empty code at their own lines
    {
        Arena a = perm;
        Str   s = "# T\n\npara text\n\n---\n\n```\n```\n";
        Doc  *d = parsedoc(&a, s, 0);
        Buf   b(&a, 64);
        for (iz i = 0; i < d->blocks.len; i++) {
            print(&b, (i64)d->blocks[i].off0);
            putbyte(&b, '-');
            print(&b, (i64)d->blocks[i].off1);
            putbyte(&b, ' ');
        }
        expect(t, "doc.ranges", finish(&b), "2-3 5-14 16-19 21-24 ");
        Doc *d0 = parsedoc(&a, "---", 0);
        expect(t, "doc.hrfirst", istr(&a, d0->blocks[0].off1), "3");
    }

    // As a person typed it: each line break kept, and raw HTML as text
    {
        Arena a  = perm;
        Str   s  = "one\ntwo <thinking>\n\n```\nx\n```";
        Doc  *d0 = parsedoc(&a, s, 0);
        Doc  *d1 = parsedoc(&a, s, 0, 1);
        i32   n[2][2] = {};
        Doc  *ds[2]   = {d0, d1};
        for (i32 k = 0; k < 2; k++) {
            for (iz i = 0; i < ds[k]->pieces.len; i++) {
                n[k][0] += !!(ds[k]->pieces[i].flags & PIECE_SOFT);
                n[k][1] += !!(ds[k]->pieces[i].flags & PIECE_HARD);
            }
        }
        expect(t, "doc.hardbreaks", istr(&a, n[0][0]*1000 + n[0][1]*100 +
                                             n[1][0]*10 + n[1][1]), "1001");
        expect(t, "doc.typed", docshow(&a, d1),
               "P: one|~:\\n|two <thinking>\nC: c:x|c~:\\n\n");
        Doc *d2 = parsedoc(&a, "<kbd>x</kbd>", 0, 1);
        expect(t, "doc.typedkbd", docshow(&a, d2), "P: <kbd>x</kbd>\n");
    }

    // Every line opening with bold: its soft breaks are hard. Each case
    // shows its line breaks in order, s soft and h hard.
    {
        struct { Str name, src, want; } bl[] = {
            {"doc.boldlines", "**7. a** — x\n**8. b** — y\n**9. c**", "hh"},
            {"doc.boldwhy", "**Why:** x\n**How:** y", "h"},
            {"doc.boldwrap", "has *it*, and\n**bold** text and\nmore", "ss"},
            {"doc.boldlast", "**a** x\n**b** y\nwrapped", "ss"},
            {"doc.boldmid", "**a** x\nthe **b** y", "s"},
            {"doc.boldbr", "**a** x  \n**b** y\n**c**", "hh"},
            {"doc.bolditem", "- **a** x\n  **b** y\n- c\n  d", "hs"},
            {"doc.boldquote", "> **a** x\n> **b** y", "h"},
            {"doc.boldunder", "__a__ x\n__b__ y", "s"},
            {"doc.boldone", "**a** x", ""},
        };
        for (iz c = 0; c < countof(bl); c++) {
            Arena a = perm;
            Doc  *d = parsedoc(&a, bl[c].src, 0);
            Buf   b(&a, 64);
            for (iz i = 0; i < d->pieces.len; i++) {
                u8 fl = d->pieces[i].flags;
                if (fl & (PIECE_SOFT|PIECE_HARD)) {
                    putbyte(&b, fl&PIECE_HARD ? 'h' : 's');
                }
            }
            expect(t, bl[c].name, finish(&b), bl[c].want);
        }
    }

    // A line of many <kbd> spans: read in a loop, not a call per tag
    {
        Arena a = perm;
        i32   n = 80000;  // under DOC_MAXSIZE
        Buf   b(&a, 12*n);
        for (i32 i = 0; i < n; i++) {
            print(&b, "<kbd>a</kbd>");
        }
        Doc *d    = parsedoc(&a, finish(&b), 0);
        i32  kbds = 0;
        for (iz i = 0; i < d->pieces.len; i++) {
            kbds += !!(d->pieces[i].flags & PIECE_KBD1);
        }
        expect(t, "doc.kbdmany", istr(&a, kbds), istr(&a, n));
    }

    // The layout key follows content, not position
    {
        Arena a  = perm;
        Doc  *d1 = parsedoc(&a, "same\n\nother", 0);
        Doc  *d2 = parsedoc(&a, "x\n\nsame", 0);
        Doc  *d3 = parsedoc(&a, "- same", 0);
        Doc  *d4 = parsedoc(&a, "*same*", 0);
        u64 h1 = d1->blocks[0].hash, h2 = d2->blocks[1].hash;
        u64 h3 = d3->blocks[0].hash, h4 = d4->blocks[0].hash;
        expect(t, "doc.hashpos", istr(&a, h1 == h2), "1");
        expect(t, "doc.hashctx", istr(&a, h1!=h3 && h1!=h4 && h3!=h4), "1");
    }

    // Plain text: a block per line, nothing interpreted
    {
        Arena a = perm;
        Doc  *d = parseplain(&a, "# no\n\n**x**", STYLE_DIM);
        expect(t, "doc.plain", docshow(&a, d), "L: d:# no\nL:\nL: d:**x**\n");
        expect(t, "doc.plaincheck", doccheck(&a, d), "");
    }

    // Highlighted code is memoized by content
    {
        Arena   a    = perm;
        HlMemo *memo = 0;
        Doc *d1 = parsedoc(&a, "```c\nint x;\n```", &memo);
        Doc *d2 = parsedoc(&a, "intro\n\n```c\nint x;\n```", &memo);
        Str  s1 = doccode(&a, d1, 0);
        Str  s2 = doccode(&a, d2, 1);
        expect(t, "doc.memo", istr(&a, memo && !memo->child[0] && s1==s2), "1");
    }

    // Every prefix of a document, as while streaming, parses with sound
    // offsets
    {
        Str src =
            "# Title\n\nSome *text* with `code` and a [link](u).\n\n"
            "- one\n- two\n  1. a\n  2. b\n\n> quote\n> > deeper\n\n"
            "| x | y |\n|---|---|\n| 1 | 2 |\n\n"
            "```sh\nfor f in *; do\n\techo \"$f\" &amp;\ndone\n```\n\n"
            "Done &amp; dusted.\n";
        Str bad = {};
        for (iz n = 0; n <= src.len && !bad.len; n++) {
            Arena a = perm;
            Doc  *d = parsedoc(&a, takehead(src, n), 0);
            bad = doccheck(&a, d);
            if (bad.len) bad = concat(&a, concat(&a, istr(&a, n), ": "), bad);
        }
        expect(t, "doc.prefixes", bad, "");
    }

    // Pathological input finishes, with sound offsets
    {
        Arena a = perm;
        struct { Str name; Str unit; iz count; Str tail; } cases[] = {
            {"doc.deepquote",  ">",   200,    " x"},
            {"doc.deeplist",   "- ",  200,    "x"},
            {"doc.backticks",  "`",   100000, "x"},
            {"doc.stars",      "*a",  50000,  ""},
            {"doc.brackets",   "[",   50000,  "]"},
            {"doc.fences",     "```\n", 20000, ""},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Arena tmp = a;
            Buf   b(&tmp, 1<<16);
            for (iz n = 0; n < cases[i].count; n++) {
                if (cases[i].unit == "- ") {
                    for (iz k = 0; k < n; k++) print(&b, "  ");
                    print(&b, "- x\n");
                } else {
                    print(&b, cases[i].unit);
                }
            }
            print(&b, cases[i].tail);
            Str  src = finish(&b);
            Doc *d   = parsedoc(&tmp, src, 0);
            expect(t, cases[i].name, doccheck(&tmp, d), "");
        }
    }

    // An oversized message falls back to plain text
    {
        Arena a   = perm;
        iz    len = DOC_MAXSIZE + 1;
        Str   src = {allocbytes(&a, len), len};
        for (iz i = 0; i < len; i++) src[i] = i%80==79 ? '\n' : '*';
        Doc *d = parsedoc(&a, src, 0);
        expect(t, "doc.huge", istr(&a, d->plain), "1");
    }

    // Prose with a span and a link a line, as a README has, nearly at
    // the cap: Markdown, here and in the Files tab's budget (#162)
    {
        Arena a    = perm;
        Str   para = "Some *prose*, with `code` and a [link](x.md).\n\n";
        iz    len  = DOC_MAXSIZE - para.len;
        Buf   b(&a, len + para.len);
        while (b.len < len) print(&b, para);
        Str   src = finish(&b);
        Arena c   = a;
        Doc  *d   = parsedoc(&c, src, 0);
        expect(t, "doc.big", istr(&c, d->plain), "0");
        c = a;
        expect(t, "doc.big.files", istr(&c, !!parsemd(&c, src, 0, 0, 1, FILES_MDCOST)), "1");
    }

    // Diagrams past DOC_DIAGRAMS stay code, and a chart after them is one
    {
        Arena a = perm;
        Buf   b(&a, 1<<12);
        for (i32 n = 0; n < DOC_DIAGRAMS + 2; n++) print(&b, "```mermaid\npie\n```\n\n");
        print(&b, "```vega-lite\n1\n```\n");
        Doc *d = parsedoc(&a, finish(&b), 0);
        Str  s = {};
        for (i32 k = DOC_DIAGRAMS-1; k < d->blocks.len; k++) {
            s = concat(&a, s, istr(&a, d->blocks[k].chart));
        }
        expect(t, "doc.diagrams", s, "3001");
        expect(t, "doc.diagrams.charts", istr(&a, d->charts), istr(&a, DOC_DIAGRAMS + 1));
    }

    // A table of one-letter cells, as gui.py's dense.md is, as Files
    // keeps it (FILES_LINES): too dense for the Files tab's budget. And
    // a paragraph of formulas, cheap to parse, its layout counted (#162)
    {
        Arena a = perm;
        Buf   b(&a, (iz)1<<20);
        print(&b, "|h|i|j|k|\n|-|-|-|-|\n");
        for (i32 n = 2; n < FILES_LINES; n++) print(&b, "|a|b|c|d|\n");
        Str   src = finish(&b);
        Arena c   = a;
        expect(t, "doc.dense.files", istr(&c, !parsemd(&c, src, 0, 0, 1, FILES_MDCOST)), "1");

        Buf m(&a, (iz)1<<16);
        for (i32 n = 0; n < 4000; n++) print(&m, "$a+b$ ");
        src = finish(&m);
        c   = a;
        Doc *d = parsemd(&c, src, 0, 0, 0, DOC_MAXCOST);
        expect(t, "doc.math.count", istr(&c, d ? d->maths : -1), "4000");
        c = a;
        expect(t, "doc.math.cost", istr(&c, !parsemd(&c, src, 0, 0, 0, 4000*DOC_MATHCOST)), "1");

        // A long formula costs by its TeX, three times over in a cell
        Buf e(&a, 1<<14);
        print(&e, "$");
        for (i32 n = 0; n < 1000; n++) print(&e, "=");
        print(&e, "a$");
        Str f = finish(&e);
        c = a;
        d = parsemd(&c, f, 0, 0, 0, DOC_MAXCOST);
        expect(t, "doc.math.long", istr(&c, d ? d->mathcost : -1),
               istr(&c, DOC_MATHCOST + 1001*DOC_MATHBYTE));
        c = a;
        d = parsemd(&c, concat(&c, "|h|\n|-|\n|", concat(&c, f, "|\n")), 0, 0, 0, DOC_MAXCOST);
        expect(t, "doc.math.cell", istr(&c, d ? d->mathcost : -1),
               istr(&c, 3*(DOC_MATHCOST + 1001*DOC_MATHBYTE)));
    }

    // Past its budget, a parse stops and gives back all it took, and the
    // message is plain text, no matter how small; within it, Markdown. At
    // its peak it overshot its budget by a bounded amount, as committed
    // in a Region shows. A nested list, a table, spans, each dense, and
    // frontmatter, which md4c never sees.
    {
        Os   *os      = newos(&perm, 1<<12);
        Str   units[] = {"- item\n  - sub *x*\n", "| **a** | `b` |\n",
                         "*a* **b** `c` [d](e) ", "k: v\n"};
        Str   heads[] = {"", "| h | i |\n|---|---|\n", "", "---\n"};
        for (i32 i = 0; i < countof(units); i++) {
            Arena a = perm;
            Buf   b(&a, (iz)1<<18);
            print(&b, heads[i]);
            while (b.len < ((iz)1<<18) - units[i].len - 4) print(&b, units[i]);
            if (heads[i].len) print(&b, heads[i]=="---\n" ? Str("---\n") : Str(""));
            Str   src    = finish(&b);
            iz    budget = (iz)1 << 18;
            b32   front  = heads[i] == "---\n";

            Region *r = os_reserve(os, (iz)64<<20);
            Arena   c = newarena(r);
            byte   *b0 = (byte *)c.beg;
            Doc    *d  = parsemd(&c, src, 0, 0, front, budget);
            expect(t, "doc.costly", istr(&a, !d), "1");
            expect(t, "doc.costly.back", istr(&a, (byte *)c.beg - b0), "0");
            expect(t, "doc.costly.bound", istr(&a, r->committed < 3*budget), "1");
            os_release(os, r);

            c = a;
            d = parsedoc(&c, src, 0, 0, front, budget);
            expect(t, "doc.costly.plain", istr(&c, d->plain), "1");

            c = a;
            d = parsedoc(&c, takehead(src, 4096), 0, 0, front, budget);
            expect(t, "doc.costly.small", istr(&c, d->plain), "0");

            c = a;
            d = parsedoc(&c, src, 0, 0, front);
            expect(t, "doc.costly.default", istr(&c, d->plain), "0");
        }
    }

    // A parse that stops empties the memo slots it filled: a code block
    // highlighted before keeps its entry, and the stopped parse's are gone
    {
        Arena   a    = perm;
        HlMemo *memo = 0;
        Str     one  = "```c\nint x;\n```\n";
        parsedoc(&a, one, &memo);
        expect(t, "doc.memo.kept", istr(&a, memo && memo->toks.len>0), "1");
        HlMemo  was  = *memo;

        Buf b(&a, (iz)1<<18);
        for (i32 n = 0; b.len < ((iz)1<<18) - 64; n++) {
            print(&b, "```c\nint y");
            print(&b, (i64)n);
            print(&b, ";\n```\n- a\n  - b\n");
        }
        Str   src = finish(&b);
        Arena c   = a;
        Doc  *d   = parsemd(&c, src, &memo, 0, 0, (iz)1<<18);
        expect(t, "doc.memo.stopped", istr(&a, !d), "1");
        b32 same = memo->key==was.key;
        for (i32 k = 0; k < 4; k++) {
            same &= memo->child[k] == was.child[k];
        }
        expect(t, "doc.memo.emptied", istr(&a, same), "1");
    }

    // Inline code that may name a file: a candidate, never a link; a
    // span inside a link is the link's, and the layout is the same
    {
        Arena a   = perm;
        Str   src = "See `src/a.c:3`, [`b.c`](b.c), `foo()`, `x.md`, ![`i.png`](i.png)\n"
                    "and ``y.c``.\n";
        Doc  *d   = parsedoc(&a, src, 0);
        Buf   b(&a, 128);
        for (iz i = 0; i < d->cands.len; i++) {
            DocCand *c = &d->cands[i];
            print(&b, i ? Str(" ") : Str(""));
            print(&b, c->text);
            putbyte(&b, '@');
            print(&b, (i64)c->off);
            expect(t, "doc.cands.source", takehead(cuthead(src, c->off), c->len), c->text);
        }
        expect(t, "doc.cands", finish(&b), "src/a.c:3@5 x.md@41 y.c@72");
        expect(t, "doc.cands.links", istr(&a, d->links.len), "2");
        expect(t, "doc.cands.link0", d->links[0], "b.c");
        expect(t, "doc.cands.notlink", doclinkat(d, 6), "");
        expect(t, "doc.cands.inlink", doclinkat(d, 19), "b.c");
        expect(t, "doc.cands.check", doccheck(&a, d), "");

        i32 flagged = 0, found = 0;
        for (iz i = 0; i < d->pieces.len; i++) {
            Piece   *pc = &d->pieces[i];
            DocCand *c  = doccand(d, pc);
            flagged += (pc->flags & PIECE_CAND) != 0;
            found   += c && c->off==pc->off && c->text==pc->text;
            if (pc->link >= 0) {
                expect(t, "doc.cands.linkpiece", istr(&a, pc->flags & PIECE_CAND), "0");
            }
        }
        expect(t, "doc.cands.flagged", istr(&a, flagged), "3");
        expect(t, "doc.cands.found", istr(&a, found), "3");

        Doc *e = parsedoc(&a, "`a.c`", 0);
        expect(t, "doc.cands.one", istr(&a, e->cands.len), "1");
        expect(t, "doc.cands.show", docshow(&a, e), "P: c:a.c\n");
        Doc *g = parsedoc(&a, "`a()`", 0);
        expect(t, "doc.cands.none", istr(&a, g->cands.len), "0");
    }

    // Lines listed after commas: each a candidate of its own, the same
    // file at those lines, the commas between not
    {
        Arena a   = perm;
        Str   src = "At `src/m.cpp:465-468,515-517,9` and `a/b.c:3,x`.\n";
        Doc  *d   = parsedoc(&a, src, 0);
        Buf   b(&a, 128);
        for (iz i = 0; i < d->cands.len; i++) {
            DocCand *c = &d->cands[i];
            print(&b, i ? Str(" ") : Str(""));
            print(&b, c->text);
            putbyte(&b, '@');
            print(&b, (i64)c->off);
            putbyte(&b, '+');
            print(&b, (i64)c->len);
        }
        expect(t, "doc.candlist", finish(&b),
               "src/m.cpp:465-468@4+17 src/m.cpp:515-517@22+7 src/m.cpp:9@30+1 a/b.c:3,x@38+9");
        expect(t, "doc.candlist.check", doccheck(&a, d), "");
        expect(t, "doc.candlist.comma", istr(&a, doccand(d, &d->pieces[2])!=0), "0");
        expect(t, "doc.candlist.second", doccand(d, &d->pieces[3])->text, "src/m.cpp:515-517");
        expect(t, "doc.candlist.third", doccand(d, &d->pieces[5])->text, "src/m.cpp:9");
        expect(t, "doc.candlist.show", docshow(&a, d),
               "P: At |c:src/m.cpp:465-468|c:,|c:515-517|c:,|c:9| and |c:a/b.c:3,x|.\n");
    }

    test_docsource(t);
}

// Math: each delimiter, prices kept text, formulas that fail as code,
// and display math split off as an image is
static void test_docmath(Test *t)
{
    Arena perm = t->perm;
    struct { Str name, src, want; } cases[] = {
        {"docmath.dollar", "so $x^2$ is", "P: so |$:$x^2$| is\n"},
        {"docmath.paren", "so \\(x^2\\) is", "P: so |$:\\(x^2\\)| is\n"},
        {"docmath.display", "a $$x$$ b", "P: a \nM +: %:$$x$$\nP +:  b\n"},
        {"docmath.bracket", "\\[\nx = \\frac12\n\\]",
         "M: %:\\[ x = \\frac12 \\]\n"},
        {"docmath.alone", "$$\nx\n$$\n\nnext", "M: %:$$ x $$\nP: next\n"},
        {"docmath.item", "- see \\[x^2\\] here",
         "I d1 -: see \nM d1 +: %:\\[x^2\\]\nI d1 +:  here\n"},
        {"docmath.prices", "$5 and $10", "P: $5 and $10\n"},
        // A $ in markup before a formula isn't its opener
        {"docmath.refdef", "[r]: http://e.com/$5\n\n$x$ b", "P: $:$x$| b\n"},
        {"docmath.linkdest", "[a](u$v)$x$ b", "P: l:a|$:$x$| b\n"},
        {"docmath.linkdestnl", "[a](u$)\n$x$ b", "P: l:a|~:\\n|$:$x$| b\n"},
        {"docmath.imgdest", "![i](p$.png)$x$", "G src=p$.png: id:i\nP +: $:$x$\n"},
        {"docmath.linktitle", "[a](u \"t$\")$x$", "P: l:a|$:$x$\n"},
        // A link edge between \( and \): text
        {"docmath.empty", "$$$$ a", "P: $$$$ a\n"},
        {"docmath.quotedisplay", "> $$\n> x\n> $$", "M q1: %:$$ x $$\n"},
        {"docmath.escdollar", "$\\$x$ y", "P: $:$\\$x$| y\n"},
        {"docmath.inlink", "[$x$](u$)", "P: l$:$x$\n"},
        {"docmath.parenlink", "[\\(a](u) b\\)", "P: l:(|l:a| b|)\n"},
        // Classic Mac line endings in a quote
        {"docmath.quotecr", "> a $x\r> y$ b", "P q1: a |$:$x y$| b\n"},
        {"docmath.quotecrparen", "> a \\(x\r> y\\) b", "P q1: a |$:\\(x y\\)| b\n"},
        {"docmath.earns", "costs $5 and earns $", "P: costs |$|5 and earns |$\n"},
        {"docmath.digit", "$x$5", "P: $x$5\n"},
        {"docmath.escaped", "\\$x\\$", "P: $|x|$\n"},
        {"docmath.code", "`$x$` and `\\(y\\)`", "P: c:$x$| and |c:\\(y\\)\n"},
        {"docmath.notopen", "\\\\(x\\\\)", "P: \\|(x|\\|)\n"},
        {"docmath.words", "\\[1\\] and \\[sic\\]", "P: [|1|]| and |[|sic|]\n"},
        {"docmath.unclosed", "\\(x\n\ny\\)", "P: (|x\nP: y|)\n"},
        {"docmath.fails", "a $\\foo$ b", "P: a |c$:$\\foo$| b\n"},
        {"docmath.failsblock", "$$\\foo$$",
         "M why=unknown command \\foo: c%:$$\\foo$$\n"},
        {"docmath.heading", "# A $$x$$", "H1: A |%:$$x$$\n"},
        {"docmath.cell", "|a|\n|-|\n|\\[x^2\\]|", "T t0r0c0: h:a\nT t0r1c0: %:\\[x^2\\]\n"},
        {"docmath.link", "[$$x$$](u)", "P: l%:$$x$$\n"},
        {"docmath.quote", "> \\[a\n> \\\\ b\\]", "M q1: %:\\[a \\\\ b\\]\n"},
        {"docmath.escapes", "$a\\\\b \\{c\\}$", "P: $:$a\\\\b \\{c\\}$\n"},
        {"docmath.styled", "*see $x$*", "P: i:see |i$:$x$\n"},
        // md4c pairs the inner $s, the formula's are text: \( \) for this
        {"docmath.text", "$\\text{a $y$ b}$", "P: $\\text{a |$:$y$| b}$\n"},
        {"docmath.textparen", "\\(\\text{a $y$ b}\\)", "P: $:\\(\\text{a $y$ b}\\)\n"},
    };
    for (iz i = 0; i < countof(cases); i++) {
        Arena a   = perm;
        Str   bad = {};
        Doc  *d   = parsedoc(&a, cases[i].src, 0);
        bad = doccheck(&a, d);
        expect(t, cases[i].name, bad.len ? bad : docshow(&a, d), cases[i].want);
    }

    // What the user typed, each line break kept
    Arena a = perm;
    Doc  *d = parsedoc(&a, "x\n$y$", 0, 1);
    expect(t, "docmath.typed", docshow(&a, d), "P: x|~:\\n|$:$y$\n");
}
