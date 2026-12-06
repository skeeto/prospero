// Spell checking tests: which words of a prompt go to the checker, and
// how languages are named for each platform.

// The words spellwords picks, joined by '|'.
static Str spellstr(Arena *a, Str text)
{
    Slice<SpellWord> w = spellwords(a, text);
    Buf b(a, 256);
    for (iz i = 0; i < w.len; i++) {
        print(&b, i ? Str("|") : Str(""));
        print(&b, takehead(cuthead(text, w[i].beg), w[i].end-w[i].beg));
    }
    return finish(&b);
}

// A checker that knows a few misspellings, counting its lookups, with a
// clock that ticks once per reading.
struct SpellFake {
    i32 asks;
    i64 clock;
};

static b32 spellfakeok(void *ctx, Arena, Str word)
{
    SpellFake *f = (SpellFake *)ctx;
    f->asks++;
    return word!="teh" && word!="recieve" && word!="wrold" && word!="isn't";
}

static i64 spellfakenow(void *ctx)
{
    return ((SpellFake *)ctx)->clock++;
}

// The marked words of a spellmark, joined by '|', and '+' if pending.
static Str markstr(Arena *a, Str text, SpellMarks m)
{
    Buf b(a, 256);
    for (iz i = 0; i < m.marks.len; i++) {
        print(&b, i ? Str("|") : Str(""));
        print(&b, cuthead(takehead(text, m.marks[i].end), m.marks[i].beg));
    }
    if (m.pending) {
        print(&b, "+");
    }
    return finish(&b);
}

static void test_spell(Test *t)
{
    Arena a = t->perm;

    // Prose and punctuation
    expect(t, "spell.prose", spellstr(&a, "Fix teh parser, then run it."),
           "Fix|teh|parser|then|run|it");
    expect(t, "spell.quotes", spellstr(&a, "\"Hello\" (world) [ok] *bold* _em_"),
           "Hello|world|ok|bold|em");
    expect(t, "spell.curly", spellstr(&a, "\u201cquoted\u201d \u2018single\u2019 \u00abguill\u00bb"),
           "quoted|single|guill");
    expect(t, "spell.ellipsis", spellstr(&a, "wait... what?! why\u2026"),
           "wait|what|why");
    expect(t, "spell.lines", spellstr(&a, "one\ntwo\r\nthree"), "one|two|three");
    expect(t, "spell.empty", spellstr(&a, ""), "");

    // Apostrophes
    expect(t, "spell.apos", spellstr(&a, "don't it\u2019s dogs' 'tis"),
           "don't|it\u2019s|dogs|tis");
    expect(t, "spell.rocknroll", spellstr(&a, "rock 'n' roll"), "rock|roll");

    // Hyphens and dashes
    expect(t, "spell.hyphen", spellstr(&a, "well-known API-driven"),
           "well|known|driven");
    expect(t, "spell.dash", spellstr(&a, "this\u2014that \u2013 other"),
           "this|that|other");
    expect(t, "spell.flag", spellstr(&a, "pass --verbose or -v"), "pass|or");

    // Beyond ASCII
    expect(t, "spell.accents", spellstr(&a, "caf\u00e9 na\u00efve"), "caf\u00e9|na\u00efve");
    expect(t, "spell.combining", spellstr(&a, "cafe\u0301 ok"), "cafe\u0301|ok");
    expect(t, "spell.cyrillic", spellstr(&a, "\u043f\u0440\u0438\u0432\u0435\u0442"),
           "\u043f\u0440\u0438\u0432\u0435\u0442");
    expect(t, "spell.cjk", spellstr(&a, "\u65e5\u672c\u8a9e word \u0e2a\u0e27\u0e31\u0e2a"),
           "word");
    expect(t, "spell.emoji", spellstr(&a, "nice \U0001f600 job"), "nice|job");
    expect(t, "spell.nbsp", spellstr(&a, "one\u00a0two"), "one|two");
    expect(t, "spell.symbols", spellstr(&a, "a \u00d7 b \u2192 c"), "");

    // Not prose
    expect(t, "spell.single", spellstr(&a, "I a x"), "");
    expect(t, "spell.caps", spellstr(&a, "the HTTP API"), "the");
    expect(t, "spell.camel", spellstr(&a, "call fooBar and iPhone"), "call|and");
    expect(t, "spell.snake", spellstr(&a, "set foo_bar now"), "set|now");
    expect(t, "spell.call", spellstr(&a, "run main() or f(x)"), "run|or");
    expect(t, "spell.digits", spellstr(&a, "v2 and 42 and x86"), "and|and");
    expect(t, "spell.dotted", spellstr(&a, "edit file.txt e.g. .gitignore"), "edit");
    expect(t, "spell.mention", spellstr(&a, "see @src/app.cpp and @Explore"),
           "see|and");
    expect(t, "spell.email", spellstr(&a, "mail me@example.com"), "mail");
    expect(t, "spell.path", spellstr(&a, "in /usr/lib or C:\\Windows and/or ~/x"),
           "in|or");
    expect(t, "spell.url", spellstr(&a, "at https://example.com/x www.example.com"),
           "at");
    expect(t, "spell.slash", spellstr(&a, "/compact the log"), "the|log");
    expect(t, "spell.ops", spellstr(&a, "x=y a+b $HOME #tag a|b"), "");
    expect(t, "spell.long",
           spellstr(&a, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuv ok"),
           "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuv|ok");
    expect(t, "spell.toolong",
           spellstr(&a, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvw ok"),
           "ok");

    // Inline code
    expect(t, "spell.code", spellstr(&a, "use `teh foo` here"), "use|here");
    expect(t, "spell.codeedge", spellstr(&a, "`foo`bar baz`qux`"), "bar|baz");
    expect(t, "spell.code2", spellstr(&a, "a ``x ` y`` word"), "word");
    expect(t, "spell.codeopen", spellstr(&a, "half`open word"), "word");
    expect(t, "spell.codeline", spellstr(&a, "`open\nword` next"), "next");

    // Fenced and indented code
    expect(t, "spell.fence", spellstr(&a, "before\n```c\nteh code\n```\nafter"),
           "before|after");
    expect(t, "spell.tilde", spellstr(&a, "before\n~~~~\nteh\n~~~\nstill\n~~~~\nafter"),
           "before|after");
    expect(t, "spell.fencein", spellstr(&a, "a b\n   ```\nteh\n   ```\nafter"),
           "after");
    expect(t, "spell.fenceopen", spellstr(&a, "before\n```\nteh\nmore"), "before");
    expect(t, "spell.fenceinfo", spellstr(&a, "```\nteh\n``` not\nyet\n```\nafter"),
           "after");
    expect(t, "spell.indent", spellstr(&a, "text\n    int teh;\n\tfoo bar\nback"),
           "text|back");
    expect(t, "spell.list", spellstr(&a, "- one\n    - two\n    1. three\n  four"),
           "one|two|three|four");

    // Marks, cached answers and the deadline
    {
        Arena      s = a;
        SpellCache c = {};
        spellinit(&c, carve(&s, 1<<16));
        SpellFake f = {};
        SpellAsk  k = {spellfakeok, spellfakenow, &f};
        Str text = "teh cat saw teh wrold";

        SpellMarks m = spellmark(&c, s, 1, text, k, I64MAX);
        expect(t, "spell.marks", markstr(&s, text, m), "teh|teh|wrold");
        expect(t, "spell.asks", istr(&s, f.asks), istr(&s, 4));  // teh once

        f.asks = 0;
        m = spellmark(&c, s, 1, text, k, I64MAX);
        expect(t, "spell.reuse", markstr(&s, text, m), "teh|teh|wrold");
        expect(t, "spell.reuseasks", istr(&s, f.asks), istr(&s, 0));

        Str more = "teh cat saw teh wrold again";
        m = spellmark(&c, s, 1, more, k, I64MAX);
        expect(t, "spell.edit", markstr(&s, more, m), "teh|teh|wrold");
        expect(t, "spell.editasks", istr(&s, f.asks), istr(&s, 1));

        // A deadline leaves the rest pending, in order
        SpellCache d = {};
        spellinit(&d, carve(&s, 1<<16));
        f = {};
        Str long_ = "one two recieve three teh";
        m = spellmark(&d, s, 1, long_, k, 3);
        expect(t, "spell.late", markstr(&s, long_, m), "recieve+");
        expect(t, "spell.lateasks", istr(&s, f.asks), istr(&s, 3));
        f.clock = 0;
        m = spellmark(&d, s, 1, long_, k, 3);
        expect(t, "spell.later", markstr(&s, long_, m), "recieve|teh");

        // Learning a word clears its marks; the apostrophes are one
        spellset(&c, s, "teh", 1);
        m = spellmark(&c, s, 1, text, k, I64MAX);
        expect(t, "spell.learn", markstr(&s, text, m), "wrold");
        Str apos = "it isn\u2019t so";
        m = spellmark(&c, s, 2, apos, k, I64MAX);
        expect(t, "spell.curlyapos", markstr(&s, apos, m), "isn\u2019t");

        // Forgetting asks again about wrong answers only
        f.asks = 0;
        spellforget(&c);
        m = spellmark(&c, s, 1, text, k, I64MAX);
        expect(t, "spell.forget", markstr(&s, text, m), "wrold");
        expect(t, "spell.forgetasks", istr(&s, f.asks), istr(&s, 1));

        // A reset forgets the learned word too
        spellreset(&c);
        m = spellmark(&c, s, 1, text, k, I64MAX);
        expect(t, "spell.reset", markstr(&s, text, m), "teh|teh|wrold");

        // Too long for marks
        Str big = {};
        big.data = alloc<u8>(&s, SPELL_TEXTMAX+1);
        big.len  = SPELL_TEXTMAX + 1;
        for (iz i = 0; i < big.len; i++) {
            big[i] = i%4==3 ? ' ' : 'x';
        }
        f.asks = 0;
        m = spellmark(&c, s, 1, big, k, I64MAX);
        expect(t, "spell.big", markstr(&s, big, m), "");
        expect(t, "spell.bigasks", istr(&s, f.asks), istr(&s, 0));

        // A full trie starts over rather than running out
        SpellCache e = {};
        spellinit(&e, carve(&s, 1<<10));
        Buf many(&s, 1<<14);
        for (i32 i = 0; i < 200; i++) {
            print(&many, "wrold ab");
            for (i32 n = i; n; n /= 26) {
                putbyte(&many, (u8)('a' + n%26));
            }
            putbyte(&many, ' ');
        }
        Str mtext = finish(&many);
        m = spellmark(&e, s, 1, mtext, k, I64MAX);
        expect(t, "spell.full", istr(&s, m.marks.len), istr(&s, 200));
    }

    // Languages
    Slice<Str> tags = spelltags(&a, " en_US ;; fr;");
    expect(t, "spell.tags", argstr(&a, tags), "en_US|fr");
    expect(t, "spell.tagsempty", argstr(&a, spelltags(&a, " ; ")), "");
    expect(t, "spell.tagmac", spelltag(&a, "en-US", '_'), "en_US");
    expect(t, "spell.tagwin", spelltag(&a, "en_US.UTF-8@euro", '-'), "en-US");
    expect(t, "spell.tagc", spelltag(&a, "C.UTF-8", '_'), "");
    expect(t, "spell.tagposix", spelltag(&a, "POSIX", '_'), "");
    expect(t, "spell.lang", spelllang("pt_BR"), "pt");
    expect(t, "spell.langbare", spelllang("de"), "de");
}
