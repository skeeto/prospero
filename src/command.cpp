// Commands: programs the agent runs as tools of their own, with no shell
//
// A [command NAME] section makes a program a tool named NAME. Its usage
// lines, in the man-page synopsis notation that models read untaught,
// say what it may be given, one form to a key:
//
//   [command rg]
//   description = Search file contents
//   usage = rg {--no-config} [-inw] [-m <n:int>] [-g <glob>]... [--] <pattern> [<path:read>...]
//   usage.files = rg {--no-config} --files [-g <glob>]... [<path:read>...]
//
// The model passes one args array. The matcher here tries it against
// each form in turn, the first that matches winning, and gives the argv
// to run, normalized so that the program reads the words as the matcher
// did: one option to a word or two, each in the usage's spelling, and a
// value beginning with - only where no option can be read into it. The
// words in { } are passed at their place, never matched and never shown
// to the model. Options are a bag, in any order before the call's --,
// and operands a regular expression over the words that remain, run as
// a Thompson program under a bounded backtracking search (BitState). A
// placeholder tagged read or write is a path, which the engine puts
// through the session's guard and then rewrites as cmdpathword says.
//
// This file needs no engine and no platform: names, the usage parser,
// the matcher, a call's words, and the texts the model sees. Every limit
// is checked before what it bounds is allocated, since the config lints
// usage lines in an arena that cannot grow (cmdlint).
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    CMD_NAMEMAX  = 64,         // a command's name
    CMD_TOOLS    = 64,         // commands one session offers
    CMD_FORMS    = 16,         // usage lines of one command
    CMD_FORMLEN  = 2048,       // bytes of one usage line
    CMD_TOKENS   = 512,        // words, brackets and bars in one
    CMD_NODES    = 256,        // parts of its tree
    CMD_DEPTH    = 16,         // brackets inside brackets
    CMD_OPTIONS  = 64,         // options of one form
    CMD_INSTS    = 256,        // steps of its operand program
    CMD_HIDDEN   = 32,         // words in { } of one form
    CMD_ARGS     = 256,        // words in one call
    CMD_ARGBYTES = 32 << 10,   // their bytes in all
    CMD_PATHS    = 64,         // path values in one call: fits a u64
    CMD_LINTCAP  = 1 << 18,    // cmdlint's carve, which every form fits
};

// A placeholder's tag: <name>, <name:read>, <name:write>, <name:int>,
// <name:any>. An any operand takes a word as given, one beginning with -
// too, in a form that lists no options and no -- (cmdparse).
enum : i32 { PH_STR, PH_READ, PH_WRITE, PH_INT, PH_ANY };

// An option a form lists: a flag, or one taking a value.
struct CmdOpt {
    Str name;   // -x or --name, as the usage spells it
    Str ph;     // its value's placeholder as written, null for a flag
    i32 type;   // PH_*: of the value
    b32 glued;  // -x<v> or --name=<v>: one word with its value
    b32 rep;    // marked ...: it may be given again
};

enum : i32 { CN_SEQ, CN_GROUP, CN_OPT, CN_PH, CN_LIT, CN_DD, CN_HIDDEN };

// A part of a usage line: a sequence, a group of alternatives, or one
// of the things a sequence holds.
struct CmdNode {
    CmdNode   *kids;      // a sequence's items, a group's alternatives
    CmdNode   *next;
    Str        text;      // a literal, or a placeholder as written
    Slice<Str> words;     // CN_HIDDEN: the words in { }
    i32        kind;
    i32        type;      // CN_PH: PH_*
    i32        opt;       // CN_OPT: index into the form's options
    i32        col;       // 1-based, in the usage line
    b32        optional;  // CN_GROUP: [ ] rather than ( )
    b32        rep;       // followed by ...
    b32        hasopt;    // holds an option
    b32        hasarg;    // holds an operand: a placeholder or literal
    b32        hasdd;     // holds --
};

enum : i32 { CI_MATCH, CI_CONSUME, CI_SPLIT, CI_JMP };

// A step of a form's operand program. A split tries x, then y.
struct CmdInst {
    CmdNode *node;     // CI_CONSUME: the literal or placeholder
    i32      op;
    i32      x;
    i32      y;
    i32      top;      // CI_CONSUME: the top-level item it is part of
    b32      afterdd;  // CI_CONSUME: the usage puts it after --
    b32      skip;     // CI_SPLIT: y skips what x could take ([ ], ...)
};

// One usage line, parsed.
struct CmdForm {
    Str            usage;
    CmdNode       *root;    // the top-level sequence, after the head
    Slice<CmdOpt>  opts;
    Slice<CmdInst> insts;
    i32            optat;   // the top-level item where options go, or -1
    b32            dd;      // it has --
    b32            writes;  // it has a write placeholder
    b32            any;     // it has an any placeholder: no options, no --
};

struct Command {
    Str            name;
    Str            base;    // the program's base name
    Slice<CmdForm> forms;   // those that parse, in order
    b32            writes;  // one of them has a write placeholder
    b32            any;     // one of them has an any placeholder
    Str            err;     // the first form that does not parse: why,
    i32            col;     //   where, 1-based,
    i32            errform; //   and which, 0-based
};

// A call's words, as the model gave them.
struct CmdArgs {
    Slice<Str> words;
    Slice<iz>  at;      // each word's index as given: args[I], word I+1
    Slice<Str> issues;  // why the words were refused, before matching
    Str        fix;     // how they were taken, if not as given
    b32        line;    // args was a command line, split here
};

// A path value in a matched argv, for the engine to guard and rewrite:
// argv[word] becomes glue and cmdpathword's word.
struct CmdPath {
    iz  word;   // index into the argv
    iz  arg;    // index into the call's words as given
    Str value;  // as given
    Str glue;   // "-o" of -o<out>, "--out=" of --out=<o>, else empty
    b32 write;
};

struct CmdMatch {
    b32           ok;
    Slice<Str>    argv;   // the words after the program
    Slice<CmdPath> paths;
    iz            form;   // the form that matched
    b32           any;    // it passes words as given (PH_ANY)
    Str           issue;  // why none did
    iz            blame;  // the word blamed, as given; the count for none
    Str           fix;    // how the words were taken, if not as given
};

static_assert(CMD_LINTCAP >= CMD_NODES*(iz)sizeof(CmdNode) +
                             CMD_OPTIONS*((iz)sizeof(CmdOpt) + 16) +
                             CMD_HIDDEN*(iz)sizeof(Str) +
                             CMD_INSTS*(iz)sizeof(CmdInst) + 4096);


// Names

// Why a command may not have this name, or null if it may.
static Str cmdnamebad(Str name)
{
    b32 ok = name.len>0 && name.len<=CMD_NAMEMAX && name[0]!='-';
    for (iz i = 0; ok && i < name.len; i++) {
        ok = alnum(name[i]) || name[i]=='_' || name[i]=='-';
    }
    if (!ok) {
        return "a command's name is letters, digits, _ and -, at most 64, "
               "not starting with -";
    }
    for (i32 i = 0; i < TOOL_COUNT; i++) {
        if (equalfold(name, toolnames[i])) {
            return "a built-in tool has this name";
        }
    }
    if (equalfold(name, "default")) {
        return "default stands for the default tools in a role's list";
    }
    if (name.len>=5 && equalfold(takehead(name, 5), "mcp__")) {
        return "names beginning with mcp__ are MCP servers' tools";
    }
    return {};
}

// Whether a word names the program: the command's name, or its
// program's base name, on Windows in any case and with or without .exe
// or .com.
static b32 cmdishead(Str word, Str name, Str base, b32 win)
{
    if (word==name || (base.len && word==base)) {
        return 1;
    }
    if (!win) {
        return 0;
    }
    Str b = base;
    Str w = word;
    if (b.len>4 && (equalfold(taketail(b, 4), ".exe") || equalfold(taketail(b, 4), ".com"))) {
        b = cuttail(b, 4);
    }
    if (w.len>4 && (equalfold(taketail(w, 4), ".exe") || equalfold(taketail(w, 4), ".com"))) {
        w = cuttail(w, 4);
    }
    return equalfold(word, name) || equalfold(w, name) ||
           (b.len && (equalfold(word, b) || equalfold(w, b)));
}

// Whether a role's list of tools offers a command, by mcpallowed's
// rules: every command unless it names tools at all (null), else by "*"
// or its name, read left to right, a leading "-" taking it away again.
// For one offered only by name (named), neither no list nor "*" will do.
static b32 cmdallowed(Str list, Str name, b32 named = 0)
{
    if (!list.data) {
        return !named;
    }
    b32 have = 0;
    for (Str rest = list; rest.len;) {
        iz i = 0;
        for (; i<rest.len && (whitespace(rest[i]) || rest[i]==','); i++) {}
        rest = cuthead(rest, i);
        for (i = 0; i<rest.len && !whitespace(rest[i]) && rest[i]!=','; i++) {}
        Str word = takehead(rest, i);
        rest     = cuthead(rest, i);
        b32 less = word.len>1 && word[0]=='-';
        Str w    = less ? cuthead(word, 1) : word;
        if (w==name || (w=="*" && (less || !named))) {
            have = !less;
        }
    }
    return have;
}


// Usage lines: tokens

enum : i32 {
    CT_END, CT_WORD, CT_PH, CT_DD, CT_LONG, CT_LONGV, CT_SHORT, CT_SHORTV,
    CT_CLUSTER, CT_LBRACK, CT_RBRACK, CT_LPAREN, CT_RPAREN, CT_BAR,
    CT_LBRACE, CT_RBRACE, CT_REPEAT,
};

struct CmdTok {
    Str text;  // an option's name, else the word as written
    Str ph;    // a placeholder as written, alone or glued to an option
    i32 kind;
    i32 type;  // PH_*: of the placeholder
    i32 col;   // 1-based
};

struct CmdLex {
    CmdTok *toks;   // CMD_TOKENS, and one more for the end
    iz      n;
    Str     err;
    i32     col;
};

static b32 cmdpunct(u8 c)
{
    return c=='[' || c==']' || c=='(' || c==')' || c=='|' || c=='{' || c=='}';
}

static b32 cmdlexfail(CmdLex *x, Str err, iz col)
{
    if (!x->err.data) {
        x->err = err;
        x->col = (i32)col;
    }
    return 0;
}

static CmdTok *cmdaddtok(CmdLex *x, i32 kind, Str text, iz col)
{
    if (x->n == CMD_TOKENS) {
        cmdlexfail(x, "too many words and brackets: at most 512", col);
        return 0;
    }
    CmdTok *t = x->toks + x->n++;
    t->kind = kind;
    t->text = text;
    t->col  = (i32)col;
    return t;
}

// A placeholder, the whole of s: <name> or <name:type>.
static b32 cmdlexph(CmdLex *x, Str s, iz col, i32 *type)
{
    iz close = 0;
    for (; close<s.len && s[close]!='>'; close++) {}
    if (close == s.len) {
        return cmdlexfail(x, "a < is not closed", col);
    } else if (close != s.len-1) {
        return cmdlexfail(x, "a placeholder is a word of its own, or glued "
                             "to an option as -x<v> or --name=<v>", col+close+1);
    }
    Cut c = cut(span(s.data+1, s.data+close), ':');
    if (!c.head.len) {
        return cmdlexfail(x, "a placeholder needs a name", col);
    }
    b32 ok = c.head.len <= 32;
    for (iz i = 0; ok && i < c.head.len; i++) {
        u8 b = c.head[i];
        ok = alnum(b) || b=='_' || b=='.' || b=='-';
    }
    if (!ok) {
        return cmdlexfail(x, "a placeholder's name is letters, digits, _, . "
                             "and -, at most 32", col);
    }
    if (!c.ok) {
        *type = PH_STR;
    } else if (c.tail == "read") {
        *type = PH_READ;
    } else if (c.tail == "write") {
        *type = PH_WRITE;
    } else if (c.tail == "int") {
        *type = PH_INT;
    } else if (c.tail == "any") {
        *type = PH_ANY;
    } else {
        return cmdlexfail(x, "a placeholder's type is read, write, int or any", col);
    }
    return 1;
}

static b32 cmdoptname(Str s)
{
    b32 ok = s.len && alnum(s[0]);
    for (iz i = 1; ok && i < s.len; i++) {
        ok = alnum(s[i]) || s[i]=='_' || s[i]=='.' || s[i]=='-';
    }
    return ok;
}

// One word of a usage line, outside { }.
static b32 cmdlexword(CmdLex *x, Str a, iz col)
{
    CmdTok *t = 0;
    i32     type = 0;
    if (a[0] == '<') {
        if (!cmdlexph(x, a, col, &type) || !(t = cmdaddtok(x, CT_PH, a, col))) {
            return 0;
        }
        t->ph   = a;
        t->type = type;
        return 1;
    } else if (a == "-") {
        return cmdlexfail(x, "- names standard input, which is closed: leave it out", col);
    } else if (a == "--") {
        return !!cmdaddtok(x, CT_DD, a, col);
    } else if (startswith(a, "--")) {
        Cut c = cut(cuthead(a, 2), '=');
        if (!cmdoptname(c.head)) {
            return cmdlexfail(x, "an option's name is letters, digits, _, . and -", col);
        }
        Str name = takehead(a, 2+c.head.len);
        if (!c.ok) {
            return !!cmdaddtok(x, CT_LONG, name, col);
        } else if (!c.tail.len || c.tail[0]!='<') {
            return cmdlexfail(x, "--name= takes a placeholder, as --name=<value>", col);
        }
        iz at = col + name.len + 1;
        if (!cmdlexph(x, c.tail, at, &type) || !(t = cmdaddtok(x, CT_LONGV, name, col))) {
            return 0;
        }
        t->ph   = c.tail;
        t->type = type;
        return 1;
    } else if (a[0] == '-') {
        iz lt = 1;
        for (; lt<a.len && a[lt]!='<'; lt++) {}
        b32 ok = lt > 1;
        for (iz i = 1; ok && i < lt; i++) {
            ok = alnum(a[i]);
        }
        if (!ok) {
            return cmdlexfail(x, "an option's letter is a letter or a digit", col);
        }
        if (lt == a.len) {
            return !!cmdaddtok(x, lt==2 ? CT_SHORT : CT_CLUSTER, a, col);
        } else if (lt != 2) {
            return cmdlexfail(x, "a cluster takes no value: write (-ab) <x> or "
                                 "-a -b <x>; single-dash long options, as "
                                 "find's -name, are not supported", col);
        }
        Str ph = cuthead(a, 2);
        if (!cmdlexph(x, ph, col+2, &type) || !(t = cmdaddtok(x, CT_SHORTV, takehead(a, 2), col))) {
            return 0;
        }
        t->ph   = ph;
        t->type = type;
        return 1;
    }
    for (iz i = 0; i < a.len; i++) {
        if (a[i] == '<') {
            return cmdlexfail(x, "a placeholder is a word of its own, or glued "
                                 "to an option as -x<v> or --name=<v>", col+i);
        }
    }
    return !!cmdaddtok(x, CT_WORD, a, col);
}

// Split a usage line into tokens, ending with CT_END. Brackets, bars
// and braces are tokens of their own wherever they stand, and "..."
// ends the word it follows. Inside { } words are taken as written.
static b32 cmdlex(CmdLex *x, Str s)
{
    b32 hidden = 0;
    for (iz i = 0; i < s.len;) {
        u8 c = s[i];
        if (whitespace(c)) {
            i++;
            continue;
        }
        iz col = i + 1;
        if (cmdpunct(c)) {
            static i32 const kinds[] = {
                CT_LBRACK, CT_RBRACK, CT_LPAREN, CT_RPAREN, CT_BAR, CT_LBRACE, CT_RBRACE,
            };
            static Str const punct = "[]()|{}";
            i32 kind = kinds[find(punct, {&c, 1})];
            hidden = kind==CT_LBRACE ? 1 : kind==CT_RBRACE ? 0 : hidden;
            if (!cmdaddtok(x, kind, {s.data+i, 1}, col)) {
                return 0;
            }
            i++;
            continue;
        }
        iz j = i;
        for (; j<s.len && !whitespace(s[j]) && !cmdpunct(s[j]); j++) {}
        Str a = span(s.data+i, s.data+j);
        i = j;
        if (hidden) {
            for (iz k = 0; k < a.len; k++) {
                if (a[k] == '<') {
                    return cmdlexfail(x, "hidden words are plain words, with "
                                         "no placeholder, bracket or |", col+k);
                }
            }
            if (!cmdaddtok(x, CT_WORD, a, col)) {
                return 0;
            }
            continue;
        }
        iz reps = 0;
        for (; endswith(a, "..."); reps++) {
            a = cuttail(a, 3);
        }
        if (a.len && !cmdlexword(x, a, col)) {
            return 0;
        }
        for (iz k = 0; k < reps; k++) {
            if (!cmdaddtok(x, CT_REPEAT, "...", col + a.len + 3*k)) {
                return 0;
            }
        }
    }
    CmdTok *end = x->toks + x->n;  // room for it was kept
    end->kind = CT_END;
    end->col  = (i32)s.len + 1;
    return 1;
}


// Usage lines: the tree

struct CmdParse {
    Arena        *perm;
    CmdTok       *toks;
    iz            at;
    Slice<CmdOpt> opts;    // room for CMD_OPTIONS
    i32           nodes;
    i32           hidden;
    Str           err;
    i32           col;
};

static b32 cmdfail(CmdParse *p, Str err, i32 col)
{
    if (!p->err.data) {
        p->err = err;
        p->col = col;
    }
    return 0;
}

static CmdNode *cmdnode(CmdParse *p, i32 kind, i32 col)
{
    if (p->nodes == CMD_NODES) {
        cmdfail(p, "too many parts: at most 256", col);
        return 0;
    }
    p->nodes++;
    CmdNode *n = alloc<CmdNode>(p->perm);
    n->kind = kind;
    n->col  = col;
    return n;
}

static i32 cmdaddopt(CmdParse *p, Str name, Str ph, i32 type, b32 glued, i32 col)
{
    for (iz i = 0; i < p->opts.len; i++) {
        if (p->opts[i].name == name) {
            cmdfail(p, "an option may appear only once in a usage", col);
            return -1;
        }
    }
    if (p->opts.len == CMD_OPTIONS) {
        cmdfail(p, "too many options: at most 64", col);
        return -1;
    } else if (type == PH_ANY) {
        cmdfail(p, "an any placeholder is an operand, not an option's value", col);
        return -1;
    }
    CmdOpt *o = p->opts.data + p->opts.len++;
    o->name  = name;
    o->ph    = ph;
    o->type  = type;
    o->glued = glued;
    return (i32)(p->opts.len - 1);
}

static CmdNode *cmdseq(CmdParse *p, i32 depth);

// Parse one item onto a sequence's tail: a cluster adds one per letter.
static b32 cmditem(CmdParse *p, i32 depth, CmdNode ***tail)
{
    CmdTok  *t = p->toks + p->at;
    CmdNode *n = 0;
    switch (t->kind) {
    case CT_LBRACK:
    case CT_LPAREN: {
        if (depth == CMD_DEPTH) {
            return cmdfail(p, "brackets nest too deep: at most 16", t->col);
        }
        if (!(n = cmdnode(p, CN_GROUP, t->col))) {
            return 0;
        }
        n->optional = t->kind == CT_LBRACK;
        p->at++;
        for (CmdNode **alt = &n->kids;;) {
            CmdNode *s = cmdseq(p, depth+1);
            if (!s) {
                return 0;
            }
            *alt = s;
            alt  = &s->next;
            if (p->toks[p->at].kind != CT_BAR) {
                break;
            }
            p->at++;
        }
        if (p->toks[p->at].kind != (n->optional ? CT_RBRACK : CT_RPAREN)) {
            return cmdfail(p, n->optional ? Str("a [ is not closed") : Str("a ( is not closed"), t->col);
        }
        p->at++;
        CmdNode *k = n->kids->kids;
        if (n->optional && !n->kids->next && k && !k->next && k->kind==CN_LIT &&
                (equalfold(k->text, "options") || equalfold(k->text, "option"))) {
            return cmdfail(p, "list the options: [options] would allow any", k->col);
        }
    } break;

    case CT_LBRACE: {
        if (depth) {
            return cmdfail(p, "hidden words go at the top level, not in [ ] or ( )", t->col);
        }
        iz j = p->at + 1;
        for (; p->toks[j].kind == CT_WORD; j++) {}
        if (p->toks[j].kind == CT_END) {
            return cmdfail(p, "a { is not closed", t->col);
        } else if (p->toks[j].kind != CT_RBRACE) {
            return cmdfail(p, "hidden words are plain words, with no "
                              "placeholder, bracket or |", p->toks[j].col);
        }
        iz count = j - p->at - 1;
        if (!count) {
            return cmdfail(p, "a { } holds no words", t->col);
        } else if (count > CMD_HIDDEN-p->hidden) {
            return cmdfail(p, "too many hidden words: at most 32",
                           p->toks[p->at + 1 + CMD_HIDDEN-p->hidden].col);
        }
        if (!(n = cmdnode(p, CN_HIDDEN, t->col))) {
            return 0;
        }
        n->words.data = alloc<Str>(p->perm, count);
        n->words.len  = n->words.cap = count;
        for (iz k = 0; k < count; k++) {
            n->words.data[k] = p->toks[p->at+1+k].text;
        }
        p->hidden += (i32)count;
        p->at = j + 1;
    } break;

    case CT_SHORT:
    case CT_LONG: {
        CmdTok *v     = t + 1;  // CT_END stops before the end
        b32     takes = v->kind==CT_PH && v[1].kind!=CT_REPEAT;
        i32     o     = cmdaddopt(p, t->text, takes ? v->ph : Str{},
                                  takes ? v->type : PH_STR, 0, t->col);
        if (o<0 || !(n = cmdnode(p, CN_OPT, t->col))) {
            return 0;
        }
        n->opt = o;
        p->at += 1 + takes;
    } break;

    case CT_SHORTV:
    case CT_LONGV: {
        i32 o = cmdaddopt(p, t->text, t->ph, t->type, 1, t->col);
        if (o<0 || !(n = cmdnode(p, CN_OPT, t->col))) {
            return 0;
        }
        n->opt = o;
        p->at++;
    } break;

    case CT_CLUSTER:
        if (t[1].kind == CT_PH) {
            return cmdfail(p, "a cluster takes no value: write (-ab) <x> or "
                              "-a -b <x>; single-dash long options, as "
                              "find's -name, are not supported", t->col);
        }
        for (iz k = 1; k < t->text.len; k++) {
            Str name = {allocbytes(p->perm, 2), 2};
            name.data[0] = '-';
            name.data[1] = t->text[k];
            i32 o = cmdaddopt(p, name, {}, PH_STR, 0, t->col);
            if (o<0 || !(n = cmdnode(p, CN_OPT, t->col))) {
                return 0;
            }
            n->opt = o;
            **tail = n;
            *tail  = &n->next;
        }
        p->at++;
        if (p->toks[p->at].kind == CT_REPEAT) {
            return cmdfail(p, "repeat each option on its own", p->toks[p->at].col);
        }
        return 1;

    case CT_PH:
        if (!(n = cmdnode(p, CN_PH, t->col))) {
            return 0;
        }
        n->text = t->ph;
        n->type = t->type;
        p->at++;
        break;

    case CT_DD:
    case CT_WORD:
        if (!(n = cmdnode(p, t->kind==CT_DD ? CN_DD : CN_LIT, t->col))) {
            return 0;
        }
        n->text = t->text;
        p->at++;
        break;

    case CT_RBRACE:
        return cmdfail(p, "a } closes nothing", t->col);

    default:  // CT_REPEAT: what ends a sequence never gets here
        return cmdfail(p, "... must follow what it repeats", t->col);
    }

    if (p->toks[p->at].kind == CT_REPEAT) {
        if (n->kind == CN_HIDDEN) {
            return cmdfail(p, "... must follow what it repeats", p->toks[p->at].col);
        }
        n->rep = 1;
        p->at++;
        if (p->toks[p->at].kind == CT_REPEAT) {
            return cmdfail(p, "... must follow what it repeats", p->toks[p->at].col);
        }
    }
    **tail = n;
    *tail  = &n->next;
    return 1;
}

static CmdNode *cmdseq(CmdParse *p, i32 depth)
{
    CmdNode *seq = cmdnode(p, CN_SEQ, p->toks[p->at].col);
    if (!seq) {
        return 0;
    }
    for (CmdNode **tail = &seq->kids;;) {
        i32 k = p->toks[p->at].kind;
        if (k==CT_END || k==CT_RBRACK || k==CT_RPAREN || k==CT_BAR) {
            return seq;
        } else if (!cmditem(p, depth, &tail)) {
            return 0;
        }
    }
}

static i32 cmdcountopts(CmdNode *n, i32 *opt)
{
    if (n->kind == CN_OPT) {
        *opt = n->opt;
        return 1;
    }
    i32 r = 0;
    for (CmdNode *k = n->kids; k; k = k->next) {
        r += cmdcountopts(k, opt);
    }
    return r;
}

// Note what each part holds, and refuse the groups that make no sense:
// options beside operands, -- anywhere but alone, a repeated choice.
static b32 cmdclassify(CmdParse *p, CmdNode *n)
{
    switch (n->kind) {
    case CN_OPT:
        n->hasopt = 1;
        p->opts.data[n->opt].rep |= n->rep;
        return 1;
    case CN_PH:
    case CN_LIT:
        n->hasarg = 1;
        return 1;
    case CN_DD:
        n->hasdd = 1;
        if (n->rep) {
            return cmdfail(p, "-- goes at the top level, once, as -- or [--]", n->col);
        }
        return 1;
    case CN_HIDDEN:
        return 1;
    }
    for (CmdNode *k = n->kids; k; k = k->next) {
        if (!cmdclassify(p, k)) {
            return 0;
        }
        n->hasopt |= k->hasopt;
        n->hasarg |= k->hasarg;
        n->hasdd  |= k->hasdd;
    }
    if (n->kind != CN_GROUP) {
        return 1;
    }
    if (n->hasopt && n->hasarg) {
        return cmdfail(p, "options and operands may not share a group", n->col);
    }
    if (n->hasdd) {
        CmdNode *k = n->kids->kids;
        if (n->rep || n->kids->next || !k || k->next || k->kind!=CN_DD) {
            return cmdfail(p, "-- goes at the top level, once, as -- or [--]", n->col);
        }
    }
    if (n->rep && n->hasopt) {
        i32 opt = 0;
        if (cmdcountopts(n, &opt) > 1) {
            return cmdfail(p, "repeat each option on its own", n->col);
        }
        p->opts.data[opt].rep = 1;
    }
    return 1;
}

// The first placeholder of a type in a part, or null.
static CmdNode *cmdfindph(CmdNode *n, i32 type)
{
    if (n->kind==CN_PH && n->type==type) {
        return n;
    }
    for (CmdNode *k = n->kids; k; k = k->next) {
        CmdNode *r = cmdfindph(k, type);
        if (r) {
            return r;
        }
    }
    return 0;
}


// Usage lines: the operand program

struct CmdComp {
    CmdInst *insts;  // room for CMD_INSTS
    i32      n;
    Str      err;
    i32      col;
};

static i32 cmdemit(CmdComp *c, i32 op, CmdNode *node, i32 top, b32 afterdd)
{
    if (c->n == CMD_INSTS) {
        if (!c->err.data) {
            c->err = "too complex to match: at most 256 steps";
            c->col = node->col;
        }
        return -1;
    }
    CmdInst *in = c->insts + c->n;
    *in = {};
    in->node    = node;
    in->op      = op;
    in->top     = top;
    in->afterdd = afterdd;
    return c->n++;
}

// Compile the operands of a part: [ ] tries its contents first, | the
// leftmost first, and ... repeats greedily, once or more.
static b32 cmdcompileop(CmdComp *c, CmdNode *n, i32 top, b32 afterdd)
{
    if (!n->hasarg) {
        return 1;  // options, --, hidden words: nothing to match
    }
    i32 start = c->n;
    switch (n->kind) {
    case CN_PH:
    case CN_LIT:
        if (cmdemit(c, CI_CONSUME, n, top, afterdd) < 0) {
            return 0;
        }
        break;
    case CN_SEQ:
        for (CmdNode *k = n->kids; k; k = k->next) {
            if (!cmdcompileop(c, k, top, afterdd)) {
                return 0;
            }
        }
        break;
    case CN_GROUP: {
        i32 skip = -1;
        if (n->optional && (skip = cmdemit(c, CI_SPLIT, n, top, afterdd)) < 0) {
            return 0;
        } else if (skip >= 0) {
            c->insts[skip].skip = 1;
        }
        i32 jumps = -1;  // a chain through x, patched at the end
        for (CmdNode *alt = n->kids; alt; alt = alt->next) {
            if (!alt->next) {
                if (!cmdcompileop(c, alt, top, afterdd)) {
                    return 0;
                }
                break;
            }
            i32 s = cmdemit(c, CI_SPLIT, n, top, afterdd);
            if (s<0 || !cmdcompileop(c, alt, top, afterdd)) {
                return 0;
            }
            i32 j = cmdemit(c, CI_JMP, n, top, afterdd);
            if (j < 0) {
                return 0;
            }
            c->insts[j].x = jumps;
            jumps = j;
            c->insts[s].x = s + 1;
            c->insts[s].y = c->n;
        }
        for (i32 j = jumps; j >= 0;) {
            i32 next = c->insts[j].x;
            c->insts[j].x = c->n;
            j = next;
        }
        if (skip >= 0) {
            c->insts[skip].x = skip + 1;
            c->insts[skip].y = c->n;
        }
    } break;
    }
    if (n->rep) {
        i32 s = cmdemit(c, CI_SPLIT, n, top, afterdd);
        if (s < 0) {
            return 0;
        }
        c->insts[s].x    = start;
        c->insts[s].y    = s + 1;
        c->insts[s].skip = 1;
    }
    return 1;
}

// Parse one usage line into f, its tables in perm. Null, or a literal
// reason and its 1-based column. Every limit is checked before what it
// bounds is allocated, and scratch holds at most a token table and an
// instruction table.
static Str cmdparse(Arena *perm, Arena scratch, Str usage, Str name, Str base,
                    b32 win, CmdForm *f, i32 *col)
{
    *f   = {};
    *col = 0;
    if (usage.len > CMD_FORMLEN) {
        *col = 1;
        return "the usage is too long: at most 2048 bytes";
    }

    CmdLex x = {};
    x.toks = alloc<CmdTok>(&scratch, CMD_TOKENS+1);
    if (!cmdlex(&x, usage)) {
        *col = x.col;
        return x.err;
    }
    if (x.toks[0].kind!=CT_WORD || !cmdishead(x.toks[0].text, name, base, win)) {
        *col = x.toks[0].col;
        return "the usage must begin with the command's name or its program's";
    }

    CmdParse p = {};
    p.perm = perm;
    p.toks = x.toks;
    p.at   = 1;
    p.opts.data = alloc<CmdOpt>(perm, CMD_OPTIONS);
    p.opts.cap  = CMD_OPTIONS;
    CmdNode *root = cmdseq(&p, 0);
    if (root) {
        CmdTok *t = p.toks + p.at;
        switch (t->kind) {
        case CT_RBRACK: cmdfail(&p, "a ] closes nothing", t->col);  break;
        case CT_RPAREN: cmdfail(&p, "a ) closes nothing", t->col);  break;
        case CT_BAR:    cmdfail(&p, "a | goes inside [ ] or ( )", t->col); break;
        }
    }
    if (root && !p.err.data) {
        cmdclassify(&p, root);
    }

    // -- once, at the top level, with no option after it; neither where
    // a word goes as given, since a word the call gives may be either
    CmdNode *any = root && !p.err.data ? cmdfindph(root, PH_ANY) : 0;
    i32 optat = -1;
    b32 dd    = 0;
    i32 top   = 0;
    for (CmdNode *k = root ? root->kids : 0; k && !p.err.data; k = k->next, top++) {
        if (any && (k->hasopt || k->hasdd)) {
            cmdfail(&p, "a usage with an any placeholder lists no options "
                        "and no --: the words go as given", k->col);
        } else if (k->hasdd && dd) {
            cmdfail(&p, "-- goes at the top level, once, as -- or [--]", k->col);
        } else if (k->hasopt && dd) {
            cmdfail(&p, "options must come before --", k->col);
        }
        dd   |= k->hasdd;
        optat = optat<0 && k->hasopt ? top : optat;
    }
    if (p.err.data) {
        *col = p.col;
        return p.err;
    }

    CmdComp c = {};
    c.insts = alloc<CmdInst>(&scratch, CMD_INSTS);
    b32 after = 0;
    top = 0;
    for (CmdNode *k = root->kids; k; k = k->next, top++) {
        after |= k->hasdd;
        if (!cmdcompileop(&c, k, top, after)) {
            *col = c.col;
            return c.err;
        }
    }
    if (cmdemit(&c, CI_MATCH, root, -1, 0) < 0) {
        *col = c.col;
        return c.err;
    }

    f->usage = usage;
    f->root  = root;
    f->opts  = p.opts;
    f->insts.data = alloc<CmdInst>(perm, c.n);
    f->insts.len  = f->insts.cap = c.n;
    for (i32 i = 0; i < c.n; i++) {
        f->insts.data[i] = c.insts[i];
    }
    f->optat  = optat;
    f->dd     = dd;
    f->any    = any != 0;
    f->writes = cmdfindph(root, PH_WRITE) != 0;
    for (iz i = 0; i < p.opts.len; i++) {
        f->writes |= p.opts[i].type == PH_WRITE;
    }
    return {};
}

// What a usage line does not parse for, as cmdparse says: for the
// config, which has no use for the form, in an arena that cannot grow.
static Str cmdlint(Arena scratch, Str usage, Str name, Str base, b32 win, i32 *col,
                   b32 *writes = 0)
{
    // arenalint: carve ok: cmdparse reads nothing, and its tables are
    // bounded by the limits (CMD_LINTCAP's static_assert)
    Arena   perm = carve(&scratch, CMD_LINTCAP);
    CmdForm f    = {};
    Str     why  = cmdparse(&perm, scratch, usage, name, base, win, &f, col);
    if (writes) {
        *writes = !why.data && f.writes;
    }
    return why;
}

// A command's forms, each parsed, keeping those that parse: the first
// that does not is noted in err.
static Command cmdcompile(Arena *a, Str name, Str base, Slice<Str> forms, b32 win)
{
    Command c = {};
    c.name = name;
    c.base = base;
    iz n = forms.len;
    if (n > CMD_FORMS) {
        c.err = "too many forms: at most 16";
        c.col = 1;
        c.errform = CMD_FORMS;
        n = CMD_FORMS;
    }
    // arenalint: carve ok: cmdparse's scratch is a token table and an
    // instruction table, and it reads nothing
    Arena scratch = carve(a, (CMD_TOKENS+1)*(iz)sizeof(CmdTok) +
                             CMD_INSTS*(iz)sizeof(CmdInst) + 64);
    c.forms.data = alloc<CmdForm>(a, n);
    c.forms.cap  = n;
    for (iz i = 0; i < n; i++) {
        CmdForm f   = {};
        i32     col = 0;
        Str     err = cmdparse(a, scratch, forms[i], name, base, win, &f, &col);
        if (err.data) {
            if (!c.err.data) {
                c.err     = err;
                c.col     = col;
                c.errform = (i32)i;
            }
            continue;
        }
        c.forms.data[c.forms.len++] = f;
        c.writes |= f.writes;
        c.any    |= f.any;
    }
    return c;
}


// Texts the model sees

// A usage line as the model sees it: its words in { } left out.
static Str cmdshown(Arena *a, Str usage)
{
    usage = trim(usage);
    Buf b(a, usage.len);
    for (iz i = 0; i < usage.len;) {
        if (usage[i] != '{') {
            putbyte(&b, usage[i++]);
            continue;
        }
        for (; i<usage.len && usage[i]!='}'; i++) {}
        i += i < usage.len;
        if (!b.len || whitespace(b.data[b.len-1])) {
            for (; i<usage.len && whitespace(usage[i]); i++) {}
        }
    }
    return trim(finish(&b));
}

// The tool as offered: one element of a request's tools array, shaped
// as tooljson shapes the built-in tools.
static Str cmdtooljson(Arena *a, Str name, Str desc, Slice<Str> usage)
{
    Buf d(a, 256);
    print(&d, trim(desc));
    for (iz i = 0; i < usage.len; i++) {
        if (d.len) {
            putbyte(&d, '\n');
        }
        print(&d, cmdshown(a, usage[i]));
    }
    Str text = finish(&d);

    Buf     b(a, 512 + text.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "type", "function");
    putkey(&w, "function");
    putobject(&w);
    putstrkey(&w, "name", name);
    putstrkey(&w, "description", text);
    putkey(&w, "parameters");
    putobject(&w);
    putstrkey(&w, "type", "object");
    putkey(&w, "properties");
    putobject(&w);
    putkey(&w, "args");
    putobject(&w);
    putstrkey(&w, "type", "array");
    putkey(&w, "items");
    putobject(&w);
    putstrkey(&w, "type", "string");
    putend(&w);
    putstrkey(&w, "description",
        "The words after the name, one per item, as a usage line shows "
        "them. No shell: nothing is expanded or quoted.");
    putend(&w);
    putend(&w);
    putkey(&w, "required");
    putarray(&w);
    putstr(&w, "args");
    putend(&w);
    putkey(&w, "additionalProperties");
    putbool(&w, 0);
    putend(&w);
    putend(&w);
    putend(&w);
    return finish(&b);
}

// The result of a call that does not match, beside argserror: what is
// wrong, the usage, and what came.
static Str cmderror(Arena *a, Str name, Str raw, Slice<Str> usage, Slice<Str> issues)
{
    Slice<Str> shown = {};
    for (iz i = 0; i < usage.len; i++) {
        shown = push(a, shown, cmdshown(a, usage[i]));
    }
    Buf b(a, 512);
    print(&b, "Invalid arguments for tool \"");
    print(&b, name);
    print(&b, "\", so it was not run:\n");
    for (iz i = 0; i<issues.len && i<5; i++) {
        print(&b, "- ");
        print(&b, issues[i]);
        putbyte(&b, '\n');
    }
    if (shown.len) {
        print(&b, "Usage:\n");
    }
    for (iz i = 0; i < shown.len; i++) {
        print(&b, shown[i]);
        putbyte(&b, '\n');
    }
    print(&b, "Arguments received: ");
    print(&b, raw.len>400 ? utf8head(raw, 400) : raw);
    if (raw.len > 400) print(&b, "...");
    print(&b, "\nUpdate the arguments and call the tool again.");
    return finish(&b);
}


// A call's words

// A command line as words, with no shell between: blanks separate them,
// single quotes keep what they hold, double quotes too but for \" and
// \\, and a backslash elsewhere is itself. What a shell would act on is
// refused rather than taken as a word: | ; & < > $ ` and line breaks
// unquoted, and $ or ` in double quotes. Null words and a literal
// reason in err if refused.
static Slice<Str> cmdsplit(Arena *a, Str s, Str *err)
{
    static Str const shell = "no shell here, one command: |, ;, &, <, >, $, "
                             "a backquote and a line break are only words "
                             "inside single quotes";
    Slice<Str> r = {};
    *err = {};
    for (iz i = 0; i < s.len;) {
        u8 c = s[i];
        if (c==' ' || c=='\t' || c=='\f' || c=='\v') {
            i++;
            continue;
        }
        Buf w(a, 64);
        for (; i < s.len; i++) {
            c = s[i];
            if (c==' ' || c=='\t' || c=='\f' || c=='\v') {
                break;
            } else if (c == '\'') {
                for (i++; i<s.len && s[i]!='\''; i++) {
                    putbyte(&w, s[i]);
                }
                if (i == s.len) {
                    *err = "a quote is not closed";
                    return {};
                }
            } else if (c == '"') {
                for (i++; i<s.len && s[i]!='"'; i++) {
                    if (s[i]=='$' || s[i]=='`') {
                        *err = shell;
                        return {};
                    }
                    if (s[i]=='\\' && i+1<s.len && (s[i+1]=='"' || s[i+1]=='\\')) {
                        i++;
                    }
                    putbyte(&w, s[i]);
                }
                if (i == s.len) {
                    *err = "a quote is not closed";
                    return {};
                }
            } else if (c=='|' || c==';' || c=='&' || c=='<' || c=='>' ||
                       c=='$' || c=='`' || c=='\r' || c=='\n') {
                *err = shell;
                return {};
            } else {
                putbyte(&w, c);
            }
        }
        r = push(a, r, finish(&w));
    }
    return r;
}

// A word's place as the model sent it, for messages.
static void cmdputwhere(Buf *b, b32 line, iz at)
{
    print(b, line ? Str("word ") : Str("args["));
    print(b, (i64)(line ? at+1 : at));
    print(b, line ? Str("") : Str("]"));
}

static void cmdwordissue(Arena *a, CmdArgs *r, iz at, Str msg)
{
    Buf b(a, 32 + msg.len);
    cmdputwhere(&b, r->line, at);
    print(&b, ": ");
    print(&b, msg);
    r->issues = push(a, r->issues, finish(&b));
}

// An array's elements as words: numbers and booleans as written.
static void cmdarray(Arena *a, CmdArgs *r, Json *j)
{
    if (jsonlen(j) > CMD_ARGS) {
        r->issues = push(a, r->issues, Str("args: too many words: at most 256"));
        return;
    }
    iz i = 0;
    for (Json *e = j->child; e; e = e->next, i++) {
        Str w = {};
        switch (e->type) {
        case JSON_STRING: w = e->str;                              break;
        case JSON_NUMBER: w = e->raw;                              break;
        case JSON_BOOL:   w = e->boolean ? Str("true") : Str("false"); break;
        default:
            cmdwordissue(a, r, i, "must be a string");
            continue;
        }
        r->words = push(a, r->words, w);
        r->at    = push(a, r->at, i);
    }
}

static Str cmdjoinfix(Arena *a, Str fix, Str more)
{
    return fix.len ? concat(a, concat(a, fix, "; "), more) : more;
}

// A call's arguments as words: its args array, or a string that holds
// one or is a command line. A command line's first word naming the
// program is dropped, while an array's is left to cmdmatch.
static CmdArgs cmdargs(Arena *a, Str raw, Command *c, b32 win)
{
    CmdArgs r  = {};
    Repair  rp = repairargs(a, raw);
    if (rp.root->type != JSON_OBJECT) {
        r.issues = push(a, r.issues, Str("the arguments are not a valid JSON object"));
        return r;
    }
    r.fix = rp.how;
    Json *args = (Json *)&jsonmissing;
    for (Json *m = rp.root->child; m; m = m->next) {
        if (m->key == "args") {
            args = m;
        } else {
            r.issues = push(a, r.issues, concat(a, m->key, ": not a parameter; the words go in args"));
        }
    }

    switch (args->type) {
    case JSON_MISSING:
    case JSON_NULL:
        break;
    case JSON_ARRAY:
        cmdarray(a, &r, args);
        break;
    case JSON_STRING: {
        Str s = trim(args->str);
        if (s.len && s[0]=='[') {
            JsonDoc d = jsonparse(a, s);
            if (d.ok && d.root->type==JSON_ARRAY) {
                r.fix = cmdjoinfix(a, r.fix, "args was a string holding an array, taken as the array");
                cmdarray(a, &r, d.root);
                break;
            }
        }
        r.line = 1;
        Str        err   = {};
        Slice<Str> words = cmdsplit(a, s, &err);
        if (err.data) {
            r.issues = push(a, r.issues, concat(a, "args: ", err));
            break;
        } else if (words.len > CMD_ARGS+1) {
            r.issues = push(a, r.issues, Str("args: too many words: at most 256"));
            break;
        }
        iz skip = words.len && cmdishead(words[0], c->name, c->base, win);
        for (iz i = skip; i < words.len; i++) {
            r.words = push(a, r.words, words[i]);
            r.at    = push(a, r.at, i);
        }
        Str fix = "args was a string, taken as a command line";
        if (skip) {
            Buf b(a, 128);
            print(&b, fix);
            print(&b, ", and its first word, ");
            print(&b, words[0]);
            print(&b, ", names the program, which args leaves out: it was dropped");
            fix = finish(&b);
        }
        r.fix = cmdjoinfix(a, r.fix, fix);
    } break;
    default:
        r.issues = push(a, r.issues, Str("args: must be an array of strings"));
    }

    if (r.words.len > CMD_ARGS) {
        r.issues = push(a, r.issues, Str("args: too many words: at most 256"));
    }
    iz bytes = 0;
    for (iz i = 0; i < r.words.len; i++) {
        Str w = r.words[i];
        bytes += w.len;
        b32 nul = 0;
        b32 bad = 0;
        for (iz k = 0; k < w.len;) {
            nul |= !w[k];
            i32 cp = utf8strict(w, &k);
            bad |= cp<0 || (cp>=0xd800 && cp<=0xdfff);
        }
        if (nul) {
            cmdwordissue(a, &r, r.at[i], "holds a NUL character");
        } else if (bad) {
            cmdwordissue(a, &r, r.at[i], "is not valid UTF-8");
        }
    }
    if (bytes > CMD_ARGBYTES) {
        r.issues = push(a, r.issues, Str("args: too long: at most 32768 bytes in all"));
    }
    return r;
}


// Matching

// What a word begins with that could be read as an option: "-", or on
// Windows "/" or a known look-alike of - (best effort: not every code
// page's). Null if nothing.
static Str cmddash(Str w, b32 win)
{
    if (!w.len) {
        return {};
    } else if (w[0] == '-') {
        return "-";
    } else if (!win) {
        return {};
    } else if (w[0] == '/') {
        return "/";
    } else if (w[0] >= 0x80) {
        iz  i  = 0;
        i32 cp = utf8decode(w, &i);
        if (cp==0xad || (cp>=0x2010 && cp<=0x2015) || cp==0x2212 ||
                cp==0xfe58 || cp==0xfe63 || cp==0xff0d) {
            return "-";
        }
    }
    return {};
}

// Why a path value is refused before the guard sees it, or null. On
// Windows also a device (NUL, a name with a stream after a ':', \\.\),
// a network path, which opening may send the user's credentials to, a
// * or ?, which no Windows file name holds and a runtime built with
// wildcard expansion expands even in quotes, and a known look-alike of
// / . or : that a program may get as one (bestfit, best effort), so that
// the program reads the path the guard judged.
static Str cmdpathbad(Str v, b32 win)
{
    if (!v.len) {
        return "a path must not be empty";
    } else if (v.len > PATH_BYTES) {
        return "a path is at most 4096 bytes";
    }
    iz parts = 1;
    for (iz i = 0; i < v.len; i++) {
        parts += v[i]=='/' || v[i]=='\\';
    }
    if (parts > PATH_PARTS) {
        return "a path has at most 256 parts";
    } else if (!win) {
        return {};
    } else if (netpath(v, 1)) {
        return "a network path, which commands are not given";
    } else if (devicepath(v, 1)) {
        return "names a device or a stream, which commands are not given";
    }
    for (iz i = 0; i < v.len; i++) {
        if (v[i]=='*' || v[i]=='?') {
            return "a * or ? names no file on Windows";
        }
    }
    for (iz i = 0; i < v.len; i++) {
        u8 f = bestfit(cuthead(v, i));
        if (f && f!='"' && f!='\\') {
            return "holds a look-alike of /, . or :, which a Windows program may "
                   "read as one";
        }
    }
    return {};
}

// A whole number in canonical form, or why not.
static Str cmdint(Arena *a, Str *v, Str ph)
{
    Int n = parseint(*v);
    if (!n.ok) {
        return concat(a, "not a whole number, for ", ph);
    }
    Buf b(a, 24);
    print(&b, n.val);
    *v = finish(&b);
    return {};
}

// An option's spelling in a message: -m <n>, -m<n>, --name=<v>, -x.
static Str cmdspell(Arena *a, CmdOpt *o)
{
    if (!o->ph.len) {
        return o->name;
    }
    Buf b(a, o->name.len + o->ph.len + 2);
    print(&b, o->name);
    if (!o->glued) {
        putbyte(&b, ' ');
    } else if (startswith(o->name, "--")) {
        putbyte(&b, '=');
    }
    print(&b, o->ph);
    return finish(&b);
}

static Str cmdor(Arena *a, Slice<Str> list)
{
    Buf b(a, 64);
    for (iz i = 0; i < list.len; i++) {
        print(&b, !i ? Str("") : i==list.len-1 ? Str(" or ") : Str(", "));
        print(&b, list[i]);
    }
    return finish(&b);
}

// The words of one attempt, and where each came from.
struct CmdWords {
    Str *w;
    iz  *at;
    iz   n;
    iz   total;  // the words as given, the blame for none in particular
    b32  line;
};

// The backtracking search's memory, enough for any form: a visited bit
// for each step and position, a stack of them, and the step that took
// each word.
struct CmdState {
    u64 *seen;
    i32 *stack;  // step, position, and whether it was only allowed
    i32 *taken;
};

// An option the call gave, in its order.
struct CmdOcc {
    i32 opt;
    Str value;  // canonical
    iz  word;   // the word holding the value
};

struct CmdTry {
    b32            ok;
    iz             blame;
    Str            issue;
    Slice<Str>     argv;
    Slice<CmdPath> paths;
};

static void cmdtryfail(Arena *a, CmdTry *r, CmdWords *x, iz w, Str reason)
{
    r->blame = w<0 ? x->total : x->at[w];
    Buf b(a, 64 + reason.len);
    if (w < 0) {
        print(&b, "args");
    } else {
        cmdputwhere(&b, x->line, x->at[w]);
        print(&b, " \"");
        Str word = x->w[w];
        print(&b, utf8head(word, 60));
        print(&b, word.len>60 ? Str("...\"") : Str("\""));
    }
    print(&b, ": ");
    print(&b, reason);
    r->issue = finish(&b);
}

static i32 cmdlong(CmdForm *f, Str name)
{
    for (i32 i = 0; i < (i32)f->opts.len; i++) {
        if (f->opts[i].name == name) {
            return i;
        }
    }
    return -1;
}

static i32 cmdshort(CmdForm *f, u8 c)
{
    for (i32 i = 0; i < (i32)f->opts.len; i++) {
        Str n = f->opts[i].name;
        if (n.len==2 && n[1]==c) {
            return i;
        }
    }
    return -1;
}

static Str cmdunknown(Arena *a, CmdForm *f, Str name, Str word)
{
    Buf b(a, 128);
    print(&b, "unknown option ");
    print(&b, name);
    if (f->dd) {
        print(&b, " (a word that begins with - goes after --)");
    }
    for (iz i = 0; i < word.len; i++) {
        if (word[i]==' ' || word[i]=='\t') {
            print(&b, " (one word per element)");
            break;
        }
    }
    return finish(&b);
}

// Why an option's value is refused, as it will be emitted; an int made
// canonical. A value the usage spells as a word of its own may not
// begin with -, however the call spelled it, but a path's becomes ./-x.
static Str cmdvaluebad(Arena *a, CmdOpt *o, Str *v, b32 win)
{
    if (o->type==PH_READ || o->type==PH_WRITE) {
        return cmdpathbad(*v, win);
    }
    if (o->glued && !v->len && !startswith(o->name, "--")) {
        // -x with nothing glued on would take the next word as its value
        Buf b(a, 64);
        print(&b, "the value of ");
        print(&b, o->name);
        print(&b, " may not be empty");
        return finish(&b);
    }
    Str d = o->glued ? Str{} : cmddash(*v, win);
    if (d.len) {
        Buf b(a, 64);
        print(&b, "the value of ");
        print(&b, o->name);
        print(&b, " may not begin with ");
        print(&b, d);
        return finish(&b);
    }
    return o->type==PH_INT ? cmdint(a, v, o->ph) : Str{};
}

// Why an operand's word does not fit the step that would take it.
static Str cmdoperandbad(Arena *a, CmdForm *f, CmdInst *in, Str w, b32 late, b32 win)
{
    CmdNode *n = in->node;
    if (n->kind == CN_LIT) {
        if (f->dd && !in->afterdd && late) {
            return "given after --, but the usage puts it before --";
        }
        return {};
    }
    if (n->type==PH_READ || n->type==PH_WRITE) {
        return cmdpathbad(w, win);
    } else if (n->type == PH_ANY) {
        return {};  // as given, an option word too
    }
    // On Windows a word led by / or a look-alike of - is no option word,
    // so it gets here before the call's -- too, where a native program,
    // which may not heed --, would read it as an option
    Str d = in->afterdd && (late || !win) ? Str{} : cmddash(w, win);
    if (d.len) {
        Buf b(a, 64);
        print(&b, "may not begin with ");
        print(&b, d);
        print(&b, f->dd ? Str(" before --") : Str(" (this usage has no --)"));
        return finish(&b);
    }
    if (n->type == PH_INT) {
        return cmdint(a, &w, n->text);
    }
    return {};
}

static b32 cmdpresent(CmdNode *n, i32 *seen)
{
    if (n->kind == CN_OPT) {
        return seen[n->opt] > 0;
    }
    for (CmdNode *k = n->kids; k; k = k->next) {
        if (cmdpresent(k, seen)) {
            return 1;
        }
    }
    return 0;
}

// The first option of a part, given (seen) or any.
static i32 cmdfirstopt(CmdNode *n, i32 *seen)
{
    if (n->kind == CN_OPT) {
        return !seen || seen[n->opt] ? n->opt : -1;
    }
    for (CmdNode *k = n->kids; k; k = k->next) {
        i32 r = cmdfirstopt(k, seen);
        if (r >= 0) {
            return r;
        }
    }
    return -1;
}

struct CmdCheck {
    Arena   *a;
    CmdForm *f;
    i32     *seen;   // occurrences of each option
    iz      *first;  // the word of the first
    iz       word;   // blamed: a word, or -1 for the end
    Str      why;
};

// Whether the options given meet a part's grouping: a bare option is
// required, [a b] makes each optional, [a|b] allows one, (a|b) wants
// one, and the alternative chosen must be whole.
static b32 cmdcheck(CmdCheck *c, CmdNode *n, b32 required)
{
    if (!n->hasopt) {
        return 1;
    }
    if (n->kind == CN_OPT) {
        if (required && !c->seen[n->opt]) {
            c->word = -1;
            c->why  = concat(c->a, "missing ", cmdspell(c->a, &c->f->opts[n->opt]));
            return 0;
        }
        return 1;
    } else if (n->kind == CN_SEQ) {
        for (CmdNode *k = n->kids; k; k = k->next) {
            if (!cmdcheck(c, k, required)) {
                return 0;
            }
        }
        return 1;
    }
    if (!n->kids->next) {
        return cmdcheck(c, n->kids, n->optional ? 0 : required);
    }
    CmdNode *chose = 0;
    for (CmdNode *alt = n->kids; alt; alt = alt->next) {
        if (!cmdpresent(alt, c->seen)) {
            continue;
        } else if (chose) {
            i32 x = cmdfirstopt(chose, c->seen);
            i32 y = cmdfirstopt(alt, c->seen);
            Buf b(c->a, 64);
            print(&b, c->f->opts[x].name);
            print(&b, " and ");
            print(&b, c->f->opts[y].name);
            print(&b, " are alternatives; give one");
            c->word = c->first[y];
            c->why  = finish(&b);
            return 0;
        }
        chose = alt;
    }
    if (chose) {
        return cmdcheck(c, chose, 1);
    } else if (required && !n->optional) {
        // An alternative that needs nothing, as in ([-a] | -b), is met
        Str why  = c->why;
        iz  word = c->word;
        for (CmdNode *alt = n->kids; alt; alt = alt->next) {
            if (cmdcheck(c, alt, 1)) {
                return 1;
            }
        }
        c->why  = why;
        c->word = word;
        Slice<Str> names = {};
        for (CmdNode *alt = n->kids; alt; alt = alt->next) {
            i32 o = cmdfirstopt(alt, 0);
            if (o >= 0) {
                names = push(c->a, names, c->f->opts[o].name);
            }
        }
        Buf b(c->a, 64);
        print(&b, "missing one of ");
        for (iz i = 0; i < names.len; i++) {
            print(&b, i ? Str(", ") : Str(""));
            print(&b, names[i]);
        }
        c->word = -1;
        c->why  = finish(&b);
        return 0;
    }
    return 1;
}

// The furthest failure of the operand search: an own reason beats a
// list of what was expected there, those the usage requires before
// those it would only allow ([ ], ...), and any list beats "unexpected".
enum : i32 { CF_UNEXPECTED = 1, CF_ALLOWED, CF_EXPECTED, CF_OWN };

struct CmdFar {
    iz         pos;
    i32        prio;
    Str        why;
    Slice<Str> expect;
};

static void cmdfar(Arena *a, CmdFar *f, iz pos, i32 prio, Str why)
{
    if (pos > f->pos) {
        *f = {};
        f->pos = pos;
    } else if (pos<f->pos || prio<f->prio) {
        return;
    }
    if (prio==CF_ALLOWED || prio==CF_EXPECTED) {
        if (f->prio < prio) {
            f->expect = {};
        }
        for (iz i = 0; i < f->expect.len; i++) {
            if (f->expect[i] == why) {
                f->prio = prio;
                return;
            }
        }
        f->expect = push(a, f->expect, why);
    } else if (prio > f->prio) {
        f->why = why;
    }
    f->prio = prio;
}

static b32 cmdvisit(CmdState *st, iz np, i32 pc, iz pos)
{
    iz  i   = pc*np + pos;
    u64 bit = (u64)1 << (i & 63);
    if (st->seen[i>>6] & bit) {
        return 0;
    }
    st->seen[i>>6] |= bit;
    return 1;
}

// Match the words against one form.
static CmdTry cmdtry(Arena *a, CmdForm *f, CmdWords *x, CmdState *st, b32 win)
{
    CmdTry r  = {};
    iz     n  = x->n;
    iz     no = f->opts.len;
    i32   *seen  = alloc<i32>(a, no);
    iz    *first = alloc<iz>(a, no);
    iz    *ops   = alloc<iz>(a, n);   // the operands' words
    b32   *late  = alloc<b32>(a, n);  // given after the call's --
    iz     nops  = 0;
    Slice<CmdOcc> occ = {};

    // Options, before the call's --; with an any placeholder none, and
    // the call's -- a word as any other
    b32 ended = f->any;
    for (iz i = 0; i < n; i++) {
        Str w = x->w[i];
        if (!ended && w=="--") {
            ended = 1;
            continue;
        } else if (ended || w.len<2 || w[0]!='-') {
            ops[nops]    = i;
            late[nops++] = ended && !f->any;
            continue;
        }

        b32 islong = w[1] == '-';
        for (iz j = 1; j < w.len; j++) {
            i32 k    = -1;
            Str name = {};
            Str v    = {};
            b32 hasv = 0;
            iz  at   = i;  // the word holding the name
            if (islong) {
                Cut c = cut(cuthead(w, 2), '=');
                name = takehead(w, 2+c.head.len);
                k    = cmdlong(f, name);
                v    = c.tail;
                hasv = c.ok;
                j    = w.len;
            } else {
                iz e = j;
                utf8decode(w, &e);  // a whole character in a message
                name = concat(a, "-", span(w.data+j, w.data+e));
                k    = cmdshort(f, w[j]);
                v    = cuthead(w, j+1);
                hasv = v.len > 0;
            }
            if (k < 0) {
                cmdtryfail(a, &r, x, i, cmdunknown(a, f, name, w));
                return r;
            }

            CmdOpt *o = &f->opts[k];
            if (!o->ph.len) {
                if (islong && hasv) {
                    cmdtryfail(a, &r, x, i, concat(a, name, " takes no value"));
                    return r;
                } else if (!seen[k] || o->rep) {
                    first[k] = seen[k]++ ? first[k] : i;
                    occ = push(a, occ, CmdOcc{k, {}, i});
                }
                continue;
            }

            if (seen[k] && !o->rep) {
                Buf b(a, 64);
                print(&b, o->name);
                print(&b, " is given twice; give it once");
                cmdtryfail(a, &r, x, i, finish(&b));
                return r;
            }
            iz vw = i;
            if (!hasv) {
                if (i+1 == n) {
                    Buf b(a, 64);
                    print(&b, o->name);
                    print(&b, " needs a value, ");
                    print(&b, o->ph);
                    cmdtryfail(a, &r, x, i, finish(&b));
                    return r;
                }
                v  = x->w[++i];
                vw = i;
            }
            Str why = cmdvaluebad(a, o, &v, win);
            if (why.data) {
                cmdtryfail(a, &r, x, vw, why);
                return r;
            }
            first[k] = seen[k]++ ? first[k] : at;
            occ = push(a, occ, CmdOcc{k, v, vw});
            break;
        }
    }

    // Their grouping
    CmdCheck chk = {};
    chk.a     = a;
    chk.f     = f;
    chk.seen  = seen;
    chk.first = first;
    if (!cmdcheck(&chk, f->root, 1)) {
        cmdtryfail(a, &r, x, chk.word, chk.why);
        return r;
    }

    // Operands, by a backtracking search over (step, position), each
    // visited once, so that no call can make it take long
    iz     np    = nops + 1;
    iz     ni    = f->insts.len;
    iz     words = (ni*np + 63) / 64;
    for (iz i = 0; i < words; i++) {
        st->seen[i] = 0;
    }
    CmdFar far = {};
    far.pos = -1;
    iz  sp  = 0;
    b32 ok  = 0;
    cmdvisit(st, np, 0, 0);
    st->stack[sp++] = 0;
    st->stack[sp++] = 0;
    st->stack[sp++] = 0;
    while (sp && !ok) {
        i32 opt = st->stack[--sp];  // only allowed since the last word
        i32 pos = st->stack[--sp];
        i32 pc  = st->stack[--sp];
        for (;;) {
            CmdInst *in = &f->insts[pc];
            if (in->op == CI_MATCH) {
                if (pos == nops) {
                    ok = 1;
                } else {
                    cmdfar(a, &far, pos, CF_UNEXPECTED, "unexpected");
                }
                break;
            } else if (in->op == CI_JMP) {
                pc = in->x;
            } else if (in->op == CI_SPLIT) {
                if (cmdvisit(st, np, in->y, pos)) {
                    st->stack[sp++] = in->y;
                    st->stack[sp++] = pos;
                    st->stack[sp++] = opt;
                }
                opt |= in->skip;
                pc   = in->x;
            } else {
                i32 prio = opt ? CF_ALLOWED : CF_EXPECTED;
                if (pos == nops) {
                    cmdfar(a, &far, pos, prio, in->node->text);
                    break;
                }
                Str w = x->w[ops[pos]];
                if (in->node->kind==CN_LIT && w!=in->node->text) {
                    cmdfar(a, &far, pos, prio, in->node->text);
                    break;
                }
                Str why = cmdoperandbad(a, f, in, w, late[pos], win);
                if (why.data) {
                    cmdfar(a, &far, pos, CF_OWN, why);
                    break;
                }
                st->taken[pos++] = pc++;
                opt = 0;
            }
            if (!cmdvisit(st, np, pc, pos)) {
                break;
            }
        }
    }
    if (!ok) {
        Str why = far.prio==CF_OWN ? far.why :
                  far.prio==CF_UNEXPECTED ? Str("unexpected") :
                  concat(a, far.pos==nops ? Str("missing ") : Str("expected "),
                         cmdor(a, far.expect));
        cmdtryfail(a, &r, x, far.pos==nops ? -1 : ops[far.pos], why);
        return r;
    }

    // The argv: the usage's order, the options one run where the first
    // of them stands, each in the usage's spelling
    iz  p   = 0;
    i32 top = 0;
    for (CmdNode *k = f->root->kids; k; k = k->next, top++) {
        if (top == f->optat) {
            for (iz i = 0; i < occ.len; i++) {
                CmdOpt *o    = &f->opts[occ[i].opt];
                b32     path = o->type==PH_READ || o->type==PH_WRITE;
                Str     glue = !o->glued ? Str{} :
                               startswith(o->name, "--") ? concat(a, o->name, "=") : o->name;
                if (!o->ph.len) {
                    r.argv = push(a, r.argv, o->name);
                    continue;
                } else if (!o->glued) {
                    r.argv = push(a, r.argv, o->name);
                }
                if (path) {
                    CmdPath cp = {};
                    cp.word  = r.argv.len;
                    cp.arg   = x->at[occ[i].word];
                    cp.value = occ[i].value;
                    cp.glue  = glue;
                    cp.write = o->type == PH_WRITE;
                    r.paths  = push(a, r.paths, cp);
                }
                r.argv = push(a, r.argv, o->glued ? concat(a, glue, occ[i].value) : occ[i].value);
            }
        }
        if (k->kind == CN_HIDDEN) {
            for (iz i = 0; i < k->words.len; i++) {
                r.argv = push(a, r.argv, k->words[i]);
            }
        } else if (k->hasdd) {
            r.argv = push(a, r.argv, Str("--"));
        }
        for (; p<nops && f->insts[st->taken[p]].top==top; p++) {
            CmdNode *node = f->insts[st->taken[p]].node;
            Str      w    = x->w[ops[p]];
            if (node->kind==CN_PH && node->type==PH_INT) {
                cmdint(a, &w, node->text);
            } else if (node->kind==CN_PH && (node->type==PH_READ || node->type==PH_WRITE)) {
                CmdPath cp = {};
                cp.word  = r.argv.len;
                cp.arg   = x->at[ops[p]];
                cp.value = w;
                cp.write = node->type == PH_WRITE;
                r.paths  = push(a, r.paths, cp);
            }
            r.argv = push(a, r.argv, w);
        }
    }
    r.ok = 1;
    return r;
}

// Match a call's words against a command's forms, the first that
// matches winning. An array whose first word names the program is
// matched as given first, and only if no form takes it, again without
// that word. When none match, the failure blamed on the furthest word
// is the one reported, a tie going to the earlier form, and between
// attempts to the one without the program's name.
static CmdMatch cmdmatch(Arena *a, Command *c, CmdArgs *ca, b32 win)
{
    CmdMatch m = {};
    m.fix = ca->fix;
    if (ca->issues.len) {
        m.issue = ca->issues[0];
        m.blame = -1;
        return m;
    } else if (!c->forms.len) {
        m.issue = "args: this command has no usage that parses";
        m.blame = -1;
        return m;
    }

    iz n  = ca->words.len;
    iz ni = 0;
    for (iz i = 0; i < c->forms.len; i++) {
        ni = c->forms[i].insts.len>ni ? c->forms[i].insts.len : ni;
    }
    CmdState st = {};
    st.seen  = alloc<u64>(a, (ni*(n+1) + 63)/64);
    st.stack = alloc<i32>(a, 3*ni*(n+1));
    st.taken = alloc<i32>(a, n);

    CmdWords x = {};
    x.w     = ca->words.data;
    x.at    = ca->at.data;
    x.n     = n;
    x.total = n ? ca->at[n-1]+1 : 0;
    x.line  = ca->line;

    CmdTry best = {};
    best.blame = -1;
    for (b32 again = 0; again < 2; again++) {
        if (again) {
            if (ca->line || !n || !cmdishead(ca->words[0], c->name, c->base, win)) {
                break;
            }
            x.w++;
            x.at++;
            x.n--;
        }
        CmdTry worst = {};
        worst.blame = -1;
        for (iz i = 0; i < c->forms.len; i++) {
            CmdTry r = cmdtry(a, &c->forms[i], &x, &st, win);
            if (r.ok) {
                m.ok    = 1;
                m.argv  = r.argv;
                m.paths = r.paths;
                m.form  = i;
                m.any   = c->forms[i].any;
                if (again) {
                    Buf b(a, 128);
                    print(&b, "the first word, ");
                    print(&b, ca->words[0]);
                    print(&b, ", is the command's own name, which args "
                              "leaves out: it was dropped");
                    m.fix = cmdjoinfix(a, m.fix, finish(&b));
                }
                return m;
            }
            worst = r.blame>worst.blame ? r : worst;
        }
        best = worst.blame>best.blame || (again && worst.blame==best.blame) ? worst : best;
    }
    m.issue = best.issue;
    m.blame = best.blame;
    return m;
}

// The word a path value is given to the program as: a read inside the
// working directory relative, "." for the directory itself and "./" in
// front where its first byte is not [A-Za-z0-9_.], so that the program
// never reads it as an option, a response file (@x) or such; every
// other path absolute. Normalized, so the program gets what the guard
// judged. On Windows with backslashes.
static Str cmdpathword(Arena *a, Str cwd, Str path, b32 write, b32 win)
{
    Str dir = normpath(a, cwd, cwd, win);
    Str p   = normpath(a, dir, path, win);
    Str r   = p;
    if (!write && within(dir, p, win)) {
        if (p.len == dir.len) {
            r = ".";
        } else {
            r = cuthead(p, dir.len + (dir[dir.len-1] != '/'));
            u8 c = r[0];
            if (!alnum(c) && c!='_' && c!='.') {
                r = concat(a, "./", r);
            }
        }
    }
    if (win) {
        r = clone(a, r);
        for (iz i = 0; i < r.len; i++) {
            r[i] = r[i]=='/' ? '\\' : r[i];
        }
    }
    return r;
}

// What a command runs, for its record, its ask and the user's view
// (view.cpp): the program's base name, then the words, each quoted for
// a POSIX shell where it would need it.
static Str cmdshowline(Arena *a, Slice<Str> argv)
{
    Buf b(a, 256);
    for (iz i = 0; i < argv.len; i++) {
        Str w     = i ? argv[i] : basename(argv[i]);
        b32 plain = w.len > 0;
        for (iz k = 0; k < w.len; k++) {
            u8 c = w[k];
            plain &= alnum(c) || c=='_' || c=='-' || c=='.' || c=='/' ||
                     c=='=' || c==':' || c==',' || c=='+' || c=='%' || c=='@';
        }
        print(&b, i ? Str(" ") : Str(""));
        if (plain) {
            print(&b, w);
            continue;
        }
        putbyte(&b, '\'');
        for (iz k = 0; k < w.len; k++) {
            print(&b, w[k]=='\'' ? Str("'\\''") : Str(&w[k], 1));
        }
        putbyte(&b, '\'');
    }
    return finish(&b);
}

// A command line for CreateProcessW that CommandLineToArgvW reads back
// as prog and words, by its rules: prog (backslashed) always in quotes,
// with no escapes, so it may not hold a "; a word in quotes where it is
// empty, holds a blank, ", a control character, any of * ? [ ] { } ( )
// ' or a byte past ASCII, or begins with ~ or @ (a home directory, a
// response file). Quotes stop some programs' own expansion of these, but
// not a runtime built with wildcard expansion (_dowildcard, setargv),
// which expands a quoted * or ? too: path values never hold one
// (cmdpathbad), but an untagged word may. In quotes, n backslashes
// become 2n before the closing quote and 2n+1 before a ". Null with
// *why where it cannot be made: a word with a known character that a
// program taking its arguments in the ANSI code page gets as " or as \,
// best effort (bestfit), and a line longer than CreateProcessW takes,
// 32766 UTF-16 units.
static Str winline(Arena *a, Str prog, Slice<Str> words, Str *why)
{
    Buf b(a, 256);
    putbyte(&b, '"');
    for (iz i = 0; i < prog.len; i++) {
        u8 c = prog[i];
        u8 f = bestfit(cuthead(prog, i));
        if (c=='"' || c<0x20 || f=='"' || f=='\\') {
            *why = concat(a, prog, ": a program's path with this character cannot be "
                                   "passed on Windows");
            return {};
        }
        putbyte(&b, c=='/' ? '\\' : c);
    }
    putbyte(&b, '"');

    for (iz i = 0; i < words.len; i++) {
        Str w     = words[i];
        b32 quote = !w.len || w[0]=='~' || w[0]=='@';
        for (iz k = 0; k < w.len; k++) {
            u8 c = w[k];
            u8 f = bestfit(cuthead(w, k));
            if (f=='"' || f=='\\') {
                Buf e(a, 128 + w.len);
                print(&e, "\"");
                print(&e, w);
                print(&e, "\": holds a character that a Windows program may read as ");
                print(&e, f=='"' ? Str("\"") : Str("\\"));
                print(&e, ", so it cannot be passed on");
                *why = finish(&e);
                return {};
            }
            quote |= c==' ' || c=='\t' || c=='"' || c<0x20 || c==0x7f || c>=0x80 ||
                     c=='*' || c=='?' || c=='[' || c==']' || c=='{' || c=='}' ||
                     c=='(' || c==')' || c=='\'';
        }
        putbyte(&b, ' ');
        if (!quote) {
            print(&b, w);
            continue;
        }
        putbyte(&b, '"');
        for (iz k = 0; k < w.len;) {
            iz n = 0;
            for (; k<w.len && w[k]=='\\'; k++, n++) {}
            n = k==w.len ? 2*n : w[k]=='"' ? 2*n+1 : n;  // before the closing ", a "
            for (iz j = 0; j < n; j++) {
                putbyte(&b, '\\');
            }
            if (k < w.len) {
                putbyte(&b, w[k++]);
            }
        }
        putbyte(&b, '"');
    }

    Str line  = finish(&b);
    iz  units = 0;
    for (iz i = 0; i < line.len; i++) {
        u8 c = line[i];
        units += c<0x80 || (c>=0xc0 && c<0xf0) ? 1 : c>=0xf0 ? 2 : 0;
    }
    if (units > 32766) {
        *why = "args: too long for a Windows command line: at most 32766 UTF-16 units";
        return {};
    }
    return line;
}

// Whether a program's file name may run as a command on Windows: CMDEXE_OK
// for a .exe or .com, CMDEXE_NONE for no extension at all (a name found
// on PATH then takes .exe, else .com), and CMDEXE_BAD for any other: a
// .bat or .cmd runs through cmd.exe, which parses its arguments again.
// Whether a file in a command's working directory is a DLL that a
// Windows program may load in place of one of its own: a name ending in
// .dll, in any case. The loader's search for a load-time import or a
// bare-name LoadLibrary looks in the current directory, after the
// program's and the system's, before PATH, and a parent cannot take it
// out of a child's search (SetDllDirectoryW and SetDefaultDllDirectories
// are not inherited), so a command runs only where none is.
static b32 cmddllname(Str name)
{
    return name.len>=4 && equalfold(cuthead(name, name.len-4), ".dll");
}

enum : i32 { CMDEXE_OK, CMDEXE_NONE, CMDEXE_BAD };

static i32 cmdexe(Str path)
{
    Str name = path;
    for (iz i = path.len; i > 0; i--) {
        if (path[i-1]=='/' || path[i-1]=='\\' || path[i-1]==':') {
            name = cuthead(path, i);
            break;
        }
    }
    iz dot = -1;
    for (iz i = 0; i < name.len; i++) {
        dot = name[i]=='.' ? i : dot;
    }
    if (dot < 0) {
        return CMDEXE_NONE;
    }
    Str ext = cuthead(name, dot);
    return equalfold(ext, ".exe") || equalfold(ext, ".com") ? CMDEXE_OK : CMDEXE_BAD;
}
