// nogrep: refuse recursive searches of a whole tree, with a hint
//
// A tool call policy (issue #8): in a tree too big to search, such as a
// huge FUSE-mounted monorepo, the agent's recursive greps from the top
// never finish, so refuse them and tell the model what to use instead.
// A shell command with a recursive grep (grep -r, rg) at the root, and a
// grep tool call without a narrower path there, are refused. Settings,
// root the tree (empty: every directory; on Windows, matched with either
// separator and in any case) and hint the reply:
//
//     [plugin nogrep]
//     path = ~/.prospero/plugins/nogrep.wasm
//     setting.root = /src/monorepo
//     setting.hint = Use the code index instead: cs PATTERN
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -I. -o nogrep.wasm nogrep.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef int                 b32;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define new(a, n, t)    (t *)alloc(a, n, sizeof(t), _Alignof(t))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("nogrep.json");


// Memory

typedef struct {
    byte *beg;
    byte *end;
} Arena;

static void *alloc(Arena *a, iz count, iz size, iz align)
{
    iz pad = -(uz)a->beg & (align - 1);
    if (count >= (a->end - a->beg - pad)/size) {
        __builtin_trap();  // out of memory: the call fails
    }
    byte *r = a->beg + pad;
    a->beg += pad + count*size;
    return __builtin_memset(r, 0, (uz)(count*size));
}


// Strings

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

static b32 endswith(Str s, Str suffix)
{
    return s.len>=suffix.len &&
           equals((Str){s.data+s.len-suffix.len, suffix.len}, suffix);
}

static b32 windows;  // paths as Windows has them: '\\' a separator, any case

static Str trimslash(Str s)
{
    for (; s.len>1 && (s.data[s.len-1]=='/' || (windows && s.data[s.len-1]=='\\'));
         s.len--) {}
    return s;
}

// Whether two paths are the same, as the system compares them.
static b32 samepath(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {
        u8 x = a.data[i];
        u8 y = b.data[i];
        if (windows) {
            x = x=='\\' ? '/' : x>='A' && x<='Z' ? (u8)(x + 32) : x;
            y = y=='\\' ? '/' : y>='A' && y<='Z' ? (u8)(y + 32) : y;
        }
        if (x != y) {
            return 0;
        }
    }
    return 1;
}

static Str clone(Arena *a, Str s)
{
    Str r = s;
    r.data = new(a, s.len, u8);
    if (r.len) __builtin_memcpy(r.data, s.data, (uz)r.len);
    return r;
}


// Prospero

// The string at JSON Pointer ptr in the handler's input, read where
// Prospero holds it, null if there is none.
static Str inputtext(Arena *a, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_text(PROSPERO_INPUT, (char *)ptr.data,
                                 (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = new(a, len, u8);
    r.len  = prospero_json_text(PROSPERO_INPUT, (char *)ptr.data,
                                (i32)ptr.len, r.data, len);
    return r;
}


// Policy

static byte  permmem[1<<12];  // settings, for the life of the instance
static byte  heap[1<<20];     // each call's scratch, from empty
static Str   root;            // empty: every directory
static Str   hint;

static Arena newscratch(void)
{
    Arena a = {heap, heap+sizeof(heap)};
    return a;
}

static b32 separator(u8 c)
{
    return c=='|' || c==';' || c=='&' || c=='(' || c==')' || c=='\n';
}

static b32 whitespace(u8 c)
{
    return c==' ' || c=='\t' || c=='\r';
}

// Whether a grep option, such as "-rn", "-R" or "--recursive", makes the
// search recursive. Short options stop at one that takes an argument.
static b32 recursiveopt(Str opt)
{
    if (equals(opt, S("--recursive")) ||
        equals(opt, S("--dereference-recursive"))) {
        return 1;
    }
    if (opt.len<2 || opt.data[0]!='-' || opt.data[1]=='-') {
        return 0;
    }
    for (iz i = 1; i < opt.len; i++) {
        switch (opt.data[i]) {
        case 'r': case 'R':
            return 1;
        case 'e': case 'f': case 'm': case 'A': case 'B': case 'C':
        case 'd': case 'D':
            return 0;  // the rest is its argument
        }
    }
    return 0;
}

// Whether a shell command runs a recursive search: grep with a recursive
// option anywhere in it (which searches the directory even in a pipe),
// or ripgrep, unless a pipe feeds it. Quotes are kept within words, not
// interpreted, which is enough to tell.
static b32 recursivegrep(Str cmd)
{
    b32 ingrep = 0;  // in a grep's simple command
    b32 piped  = 0;  // the simple command reads a pipe
    b32 first  = 1;  // the next word starts a simple command
    for (iz i = 0; i < cmd.len;) {
        u8 c = cmd.data[i];
        if (separator(c)) {
            b32 pipe = c=='|' && (i+1==cmd.len || cmd.data[i+1]!='|');
            i += c=='|' && !pipe ? 2 : 1;  // "||" is not a pipe
            ingrep = 0;
            piped  = pipe;
            first  = 1;
            continue;
        } else if (whitespace(c)) {
            i++;
            continue;
        }

        iz beg = i;
        for (u8 quote = 0; i < cmd.len; i++) {
            c = cmd.data[i];
            if (quote) {
                quote = c==quote ? 0 : quote;
            } else if (c=='\'' || c=='"') {
                quote = c;
            } else if (separator(c) || whitespace(c)) {
                break;
            }
        }
        Str word = {cmd.data+beg, i-beg};
        b32 lead = first;
        first = 0;

        if (lead && equals(word, S("cd"))) {
            for (; i<cmd.len && whitespace(cmd.data[i]); i++) {}
            u8 d = i<cmd.len ? cmd.data[i] : 0;
            b32 down = d && d!='/' && d!='~' && d!='.' && d!='$' &&
                       !separator(d);
            if (down) {
                return 0;  // the rest runs in a subdirectory
            }
        } else if (lead && !piped &&
                   (equals(word, S("rg")) || endswith(word, S("/rg")))) {
            return 1;  // ripgrep is recursive, unless it reads a pipe
        } else if (equals(word, S("grep")) || equals(word, S("egrep")) ||
                   equals(word, S("fgrep")) || endswith(word, S("/grep"))) {
            ingrep = 1;
        } else if (ingrep && recursiveopt(word)) {
            return 1;
        }
    }
    return 0;
}

int prospero_init(int len)
{
    (void)len;  // read in place (PROSPERO_INPUT)
    Arena perm    = {permmem, permmem+sizeof(permmem)};
    Arena scratch = newscratch();
    windows = equals(inputtext(&scratch, S("/os")), S("windows"));
    root = clone(&perm, trimslash(inputtext(&scratch, S("/config/root"))));
    hint = clone(&perm, inputtext(&scratch, S("/config/hint")));
    if (!hint.len) {
        hint = S("Not run: searching this whole tree takes too long. "
                 "Search a narrower directory, or use an index.");
    }
    if (root.len) {
        Str msg = S("judging searches of ");
        Str log = clone(&scratch, msg);
        log.len += clone(&scratch, root).len;  // in place, at the front
        prospero_log(PROSPERO_INFO, log.data, (i32)log.len);
    }
    return 0;
}

int prospero_on_tool_call(int len)
{
    (void)len;
    Arena scratch = newscratch();
    Str   name    = inputtext(&scratch, S("/name"));
    Str   cwd     = trimslash(inputtext(&scratch, S("/cwd")));
    if (root.len && !samepath(cwd, root)) {
        return PROSPERO_PASS;  // in a subtree, where searching is fine
    }

    b32 refuse = 0;
    if (equals(name, S("shell"))) {
        refuse = recursivegrep(inputtext(&scratch, S("/input/command")));
    } else if (equals(name, S("grep"))) {
        Str path = trimslash(inputtext(&scratch, S("/input/path")));
        refuse = !path.len || equals(path, S(".")) ||
                 (root.len && samepath(path, root));
    }
    if (!refuse) {
        return PROSPERO_PASS;
    }
    prospero_reply(hint.data, (i32)hint.len);
    return PROSPERO_DENY;
}
