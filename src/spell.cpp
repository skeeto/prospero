// Spell checking in the compose box, apart from ImGui and the system's
// checker: the words of a prompt worth checking, the answers so far, and
// what the platform layers share in naming languages
//
// The checker is the system's (os_spellopen), asked one word at a time
// on the GUI's thread. A prompt to a coding agent is full of what no
// dictionary holds, code, paths, mentions, identifiers, so most of the
// work here is in leaving those out (spellwords).
//
// This is free and unencumbered software released into the public domain.


// Languages

// The tags of a ';' separated list, each trimmed, empty ones dropped.
static Slice<Str> spelltags(Arena *a, Str langs)
{
    Slice<Str> r = {};
    for (Cut c = {{}, langs, 1}; c.ok;) {
        c = cut(c.tail, ';');
        Str t = trim(c.head);
        if (t.len) {
            r = push(a, r, t);
        }
    }
    return r;
}

// A tag as a platform spells it: its separator between language and
// region sep ('_' for macOS and Enchant, '-' for Windows), its codeset
// and modifier (en_US.UTF-8@euro) cut. Empty for C and POSIX.
static Str spelltag(Arena *a, Str tag, u8 sep)
{
    iz n = 0;
    for (; n<tag.len && tag[n]!='.' && tag[n]!='@'; n++) {}
    Str t = clone(a, takehead(tag, n));
    for (iz i = 0; i < t.len; i++) {
        t[i] = t[i]=='-' || t[i]=='_' ? sep : t[i];
    }
    if (t=="C" || t=="POSIX") {
        return {};
    }
    return t;
}

// A tag's language alone, en of en_US, or the tag itself.
static Str spelllang(Str tag)
{
    iz n = 0;
    for (; n<tag.len && tag[n]!='-' && tag[n]!='_'; n++) {}
    return takehead(tag, n);
}


// Words

struct SpellWord {
    iz beg;
    iz end;
};

// A letter for spelling: ASCII letters, and any code point past ASCII
// but Latin-1's punctuation, the general punctuation, symbol, arrow and
// math blocks, CJK punctuation, private use, specials and emoji.
// Combining marks count, so a decomposed é stays one word.
static b32 spellletter(i32 cp)
{
    if (cp < 0x80) {
        return letter((u8)cp);
    }
    return !(cp<0xc0 || cp==0xd7 || cp==0xf7 ||
             (cp>=0x2000 && cp<=0x2bff) || (cp>=0x3000 && cp<=0x303f) ||
             (cp>=0xe000 && cp<=0xf8ff) || (cp>=0xfe00 && cp<=0xfe0f) ||
             (cp>=0xfe30 && cp<=0xfe4f) || (cp>=0xff00 && cp<=0xff0f) ||
             cp>=0xfff0);
}

// Scripts written without spaces between words, which a word-at-a-time
// checker can't split: CJK, Thai, Lao, Myanmar, Khmer.
static b32 spellnospace(i32 cp)
{
    return cjkchar(cp) || (cp>=0x0e00 && cp<=0x0eff) ||
           (cp>=0x1000 && cp<=0x109f) || (cp>=0x1780 && cp<=0x17ff);
}

static b32 spellapos(i32 cp)
{
    return cp=='\'' || cp==0x2019;
}

static b32 spelldash(i32 cp)
{
    return cp=='-' || (cp>=0x2010 && cp<=0x2015);
}

static b32 spellspace(i32 cp)
{
    return cp==' ' || cp=='\t' || cp=='\r' || cp==0xa0 ||
           (cp>=0x2000 && cp<=0x200b) || cp==0x202f || cp==0x3000;
}

// Punctuation around a word, trimmed before judging it: quotes,
// brackets, emphasis and sentence marks. A leading '.' or '-' is
// left on (.txt, --verbose), so that chunk is skipped.
static b32 spelledge(i32 cp, b32 lead)
{
    switch (cp) {
    case '"': case '\'': case '(': case ')': case '[': case ']':
    case '{': case '}': case '<': case '>': case '*': case '_': case '~':
    case ',': case ';': case ':': case '!': case '?':
    case 0x2018: case 0x2019: case 0x201c: case 0x201d: case 0xab:
    case 0xbb: case 0xbf: case 0xa1: case 0x2026:
        return 1;
    case '.':
        return !lead;
    }
    return 0;
}

// The words of one whitespace-delimited chunk, text[beg..end), unless
// the chunk looks like anything but prose: code, a path, a URL, a
// mention, a number, a flag.
static Slice<SpellWord> spellchunk(Arena *a, Slice<SpellWord> r, Str text,
                                   iz beg, iz end)
{
    // A call, main() or f(x), before its parentheses are trimmed
    for (iz i = beg+1; i < end; i++) {
        if (text[i]=='(' && letter(text[i-1])) {
            return r;
        }
    }

    // Trim edge punctuation
    for (;;) {
        iz i  = beg;
        if (i==end || !spelledge(utf8decode(text, &i), 1) || i>end) break;
        beg = i;
    }
    for (;;) {
        iz s = end;
        if (s == beg) break;
        for (s--; s>beg && (text[s]&0xc0)==0x80; s--) {}
        iz i = s;
        if (!spelledge(utf8decode(text, &i), 0) || i!=end) break;
        end = s;
    }
    if (beg==end || text[beg]=='-') {
        return r;
    }

    // Only letters, apostrophes and dashes; no camelCase
    for (iz i = beg; i < end;) {
        iz  p  = i;
        i32 cp = utf8decode(text, &i);
        if (!spellletter(cp) && !spellapos(cp) && !spelldash(cp)) {
            return r;
        }
        if (cp>='A' && cp<='Z' && p>beg && text[p-1]>='a' && text[p-1]<='z') {
            return r;
        }
    }

    // Split at dashes into runs of letters with inner apostrophes
    for (iz i = beg; i < end;) {
        iz  wbeg = i;
        for (; i < end;) {
            iz  j  = i;
            if (spelldash(utf8decode(text, &j))) break;
            i = j;
        }
        iz wend = i;
        if (i < end) {
            utf8decode(text, &i);  // the dash
        }

        // Apostrophes at either end are quotes
        for (;;) {
            iz j = wbeg;
            if (j==wend || !spellapos(utf8decode(text, &j))) break;
            wbeg = j;
        }
        for (;;) {
            iz s = wend;
            if (s == wbeg) break;
            for (s--; s>wbeg && (text[s]&0xc0)==0x80; s--) {}
            iz j = s;
            if (!spellapos(utf8decode(text, &j))) break;
            wend = s;
        }

        i32 ncp   = 0;
        i32 upper = 0;
        b32 skip  = wend-wbeg > 48;
        for (iz j = wbeg; j<wend && !skip;) {
            i32 cp = utf8decode(text, &j);
            skip  |= spellnospace(cp);
            upper += cp>='A' && cp<='Z';
            ncp++;
        }
        skip |= ncp<2 || upper==ncp;  // single letters, ALL CAPS
        if (!skip) {
            r = push(a, r, SpellWord{wbeg, wend});
        }
    }
    return r;
}

// A fence line's char and length (``` or ~~~, up to 3 spaces in), or
// zero for none. A closing fence has nothing after its run.
struct SpellFence {
    u8 c;
    iz len;
    b32 bare;
};

static SpellFence spellfence(Str line)
{
    SpellFence r = {};
    iz i = 0;
    for (; i<line.len && i<4 && line[i]==' '; i++) {}
    if (i==4 || i==line.len || (line[i]!='`' && line[i]!='~')) {
        return r;
    }
    u8 c = line[i];
    iz n = 0;
    for (; i<line.len && line[i]==c; i++, n++) {}
    if (n < 3) {
        return r;
    }
    r.c    = c;
    r.len  = n;
    r.bare = !trim(cuthead(line, i)).len;
    return r;
}

// Indented code: a tab or 4+ spaces in, unless it's a list item.
static b32 spellindented(Str line)
{
    iz i = 0;
    for (; i<line.len && line[i]==' '; i++) {}
    if (i<4 && !(i<line.len && line[i]=='\t')) {
        return 0;
    }
    for (; i<line.len && (line[i]==' ' || line[i]=='\t'); i++) {}
    if (i == line.len) {
        return 0;
    }
    u8 c = line[i];
    if ((c=='-' || c=='*' || c=='+') && i+1<line.len && line[i+1]==' ') {
        return 0;
    }
    iz d = i;
    for (; d<line.len && digit(line[d]); d++) {}
    if (d>i && d+1<line.len && (line[d]=='.' || line[d]==')') &&
        line[d+1]==' ') {
        return 0;
    }
    return 1;
}

// The byte ranges of text worth asking a checker about, in order: the
// prose of a prompt, without code (fenced, indented or inline), paths,
// URLs, mentions, identifiers, numbers, acronyms, single letters, and
// words of scripts written without spaces.
static Slice<SpellWord> spellwords(Arena *a, Str text)
{
    Slice<SpellWord> r = {};
    SpellFence fence   = {};
    for (iz lbeg = 0; lbeg < text.len;) {
        iz lend = lbeg;
        for (; lend<text.len && text[lend]!='\n'; lend++) {}
        Str line = takehead(cuthead(text, lbeg), lend-lbeg);
        iz  next = lend + 1;

        SpellFence f = spellfence(line);
        if (fence.c) {
            if (f.c==fence.c && f.len>=fence.len && f.bare) {
                fence = {};
            }
            lbeg = next;
            continue;
        } else if (f.c) {
            fence = f;
            lbeg  = next;
            continue;
        } else if (spellindented(line)) {
            lbeg = next;
            continue;
        }

        // Chunks between whitespace and inline code spans
        iz cbeg = lbeg;
        for (iz i = lbeg; i <= lend;) {
            if (i == lend) {
                r = spellchunk(a, r, text, cbeg, i);
                break;
            }
            if (text[i] == '`') {
                iz n = 0;
                for (; i+n<lend && text[i+n]=='`'; n++) {}
                iz close = -1;
                for (iz j = i+n; j < lend;) {
                    if (text[j] != '`') {
                        j++;
                        continue;
                    }
                    iz m = 0;
                    for (; j+m<lend && text[j+m]=='`'; m++) {}
                    if (m == n) {
                        close = j;
                        break;
                    }
                    j += m;
                }
                if (close < 0) {
                    i += n;  // literal: its chunk is skipped
                    continue;
                }
                r    = spellchunk(a, r, text, cbeg, i);
                i    = close + n;
                cbeg = i;
                continue;
            }
            iz  j  = i;
            i32 cp = utf8decode(text, &j);
            if (spellspace(cp)) {
                r    = spellchunk(a, r, text, cbeg, i);
                cbeg = j;
            }
            i = j;
        }
        lbeg = next;
    }
    return r;
}


// Marks

enum { SPELL_CLOSED, SPELL_OPEN, SPELL_FAILED };

enum : iz {
    SPELL_TEXTMAX = (iz)1 << 16,  // a longer draft is pasted material
    SPELL_MARKMAX = 256,
};

// The checker, as spellmark asks it: ok says whether a word is right,
// and now (any unit) bounds how long a frame spends asking.
struct SpellAsk {
    b32  (*ok)(void *ctx, Arena scratch, Str word);
    i64  (*now)(void *ctx);
    void  *ctx;
};

// The answers so far, word to right or wrong, in a 4-ary hash trie.
struct SpellNode {
    SpellNode *child[4];
    Str        word;
    i32        gen;    // a wrong answer holds while gen is the cache's
    b32        right;
};

// Answers and the last marks, one per GUI. The trie lives in its own
// arena, reset (spellreset) when the languages change or it fills.
// Marks are reused while (id, len, hash, epoch) holds and nothing is
// pending; the epoch goes up whenever an answer may have changed.
struct SpellCache {
    Arena      base;   // the trie's arena as it was given
    Arena      trie;
    SpellNode *root;
    i32        gen;
    i32        epoch;

    u32        id;     // the marks' key
    iz         len;
    u64        hash;
    i32        markepoch;
    b32        pending;
    i32        nmarks;
    SpellWord  marks[SPELL_MARKMAX];
};

static void spellinit(SpellCache *c, Arena trie)
{
    *c      = {};
    c->base = trie;
    c->trie = trie;
    c->gen  = 1;
    c->epoch = 1;
}

// Forget every answer, for new languages.
static void spellreset(SpellCache *c)
{
    c->trie = c->base;
    c->root = 0;
    c->epoch++;
}

// Forget the wrong answers, which another program may have since taught
// the user's dictionary (on regaining focus).
static void spellforget(SpellCache *c)
{
    c->gen++;
    c->epoch++;
}

// The word as a checker is asked it: ’ as ', so either apostrophe works.
static Str spellnorm(Arena *a, Str word)
{
    Buf b(a, word.len);
    for (iz i = 0; i < word.len;) {
        iz  j  = i;
        i32 cp = utf8decode(word, &j);
        if (cp == 0x2019) {
            putbyte(&b, '\'');
        } else {
            print(&b, takehead(cuthead(word, i), j-i));
        }
        i = j;
    }
    return finish(&b);
}

// The node for a normalized word, made if create and there is room.
static SpellNode *spellfind(SpellCache *c, Str word, b32 create)
{
    SpellNode **m = &c->root;
    for (u64 h = hash(word); *m; h <<= 2) {
        if ((*m)->word == word) {
            return *m;
        }
        m = &(*m)->child[h>>62];
    }
    if (!create) {
        return 0;
    }
    if (!fits(&c->trie, (iz)sizeof(SpellNode) + word.len + 64)) {
        spellreset(c);
        m = &c->root;
    }
    *m = alloc<SpellNode>(&c->trie);
    (*m)->word = clone(&c->trie, word);
    return *m;
}

// Record an answer, as a learned word is right.
static void spellset(SpellCache *c, Arena scratch, Str word, b32 right)
{
    SpellNode *n = spellfind(c, spellnorm(&scratch, word), 1);
    n->right = right;
    n->gen   = c->gen;
    c->epoch++;
}

struct SpellMarks {
    Slice<SpellWord> marks;
    b32              pending;  // words not yet asked: ask again next frame
};

// The misspelled words of text, the box id is showing, asking the
// checker about words it hasn't answered until deadline (ask.now's
// unit). At most SPELL_MARKMAX marks; none for text over SPELL_TEXTMAX.
static SpellMarks spellmark(SpellCache *c, Arena scratch, u32 id, Str text,
                            SpellAsk ask, i64 deadline)
{
    SpellMarks r = {};
    if (text.len > SPELL_TEXTMAX) {
        c->id     = 0;
        c->nmarks = 0;
        return r;
    }

    u64 h = hash(text);
    if (c->id==id && c->len==text.len && c->hash==h &&
        c->markepoch==c->epoch && !c->pending) {
        r.marks = {c->marks, c->nmarks};
        return r;
    }

    Slice<SpellWord> words = spellwords(&scratch, text);
    i32 n     = 0;
    b32 late  = 0;
    for (iz i = 0; i < words.len; i++) {
        Arena tmp  = scratch;
        Str   word = cuthead(takehead(text, words[i].end), words[i].beg);
        word = spellnorm(&tmp, word);

        SpellNode *node = spellfind(c, word, 0);
        b32 known = node && (node->right || node->gen==c->gen);
        if (!known) {
            if (late || ask.now(ask.ctx)>=deadline) {
                late = 1;
                r.pending = 1;
                continue;
            }
            b32 right = ask.ok(ask.ctx, tmp, word);
            node = spellfind(c, word, 1);
            node->right = right;
            node->gen   = c->gen;
        }
        if (!node->right && n<SPELL_MARKMAX) {
            c->marks[n++] = words[i];
        }
    }

    c->id        = id;
    c->len       = text.len;
    c->hash      = h;
    c->markepoch = c->epoch;
    c->pending   = r.pending;
    c->nmarks    = n;
    r.marks      = {c->marks, n};
    return r;
}


// Menu

enum { SPELL_GUESSES = 5, SPELL_WORDMAX = 64 };

// The word a context menu opened on, and the checker's guesses for it,
// copied when it opened, in buffers of its own.
struct SpellMenu {
    b32 on;
    iz  lo, hi;  // the word's bytes in the draft
    iz  len;
    u8  word[SPELL_WORDMAX];
    i32 nguess;
    iz  glen[SPELL_GUESSES];
    u8  guess[SPELL_GUESSES][SPELL_WORDMAX];
};

static Str spellmenuword(SpellMenu *m)
{
    return {m->word, m->len};
}

static Str spellmenuguess(SpellMenu *m, i32 i)
{
    return {m->guess[i], m->glen[i]};
}

// Snapshot the word at [lo, hi) of text and its guesses.
static void spellmenuset(SpellMenu *m, Str text, iz lo, iz hi, Slice<Str> guesses)
{
    *m = {};
    if (lo<0 || hi>text.len || hi-lo>SPELL_WORDMAX) {
        return;
    }
    m->on  = 1;
    m->lo  = lo;
    m->hi  = hi;
    m->len = hi - lo;
    copybytes(m->word, text.data+lo, m->len);
    for (iz i = 0; i<guesses.len && m->nguess<SPELL_GUESSES; i++) {
        Str g = guesses[i];
        if (g.len && g.len<=SPELL_WORDMAX) {
            copybytes(m->guess[m->nguess], g.data, g.len);
            m->glen[m->nguess++] = g.len;
        }
    }
}
