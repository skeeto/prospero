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
#include "../prospero_util.h"

prospero_manifest("nogrep.json");


// Paths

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
            x = x=='\\' ? '/' : lower(x);
            y = y=='\\' ? '/' : lower(y);
        }
        if (x != y) {
            return 0;
        }
    }
    return 1;
}


// Policy

static Arena perm;  // settings, for the life of the instance
static Str   root;  // empty: every directory
static Str   hint;

static b32 separator(u8 c)
{
    return c=='|' || c==';' || c=='&' || c=='(' || c==')' || c=='\n';
}

// A blank between words: unlike whitespace, not a newline, which ends
// a command.
static b32 blank(u8 c)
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
        } else if (blank(c)) {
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
            } else if (separator(c) || blank(c)) {
                break;
            }
        }
        Str word = {cmd.data+beg, i-beg};
        b32 lead = first;
        first = 0;

        if (lead && equals(word, S("cd"))) {
            for (; i<cmd.len && blank(cmd.data[i]); i++) {}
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
    (void)len;  // read in place (INPUT)
    perm    = newarena();
    windows = equals(jsontext(&perm, INPUT, S("/os")), S("windows"));
    root    = trimslash(jsontext(&perm, INPUT, S("/config/root")));
    hint    = jsontext(&perm, INPUT, S("/config/hint"));
    if (!hint.len) {
        hint = S("Not run: searching this whole tree takes too long. "
                 "Search a narrower directory, or use an index.");
    }
    if (root.len) {
        Arena scratch = perm;
        logstr(PROSPERO_INFO, concat(&scratch, S("judging searches of "), root));
    }
    return 0;
}

int prospero_on_tool_call(int len)
{
    (void)len;
    Arena scratch = perm;
    Str   name    = jsontext(&scratch, INPUT, S("/name"));
    Str   cwd     = trimslash(jsontext(&scratch, INPUT, S("/cwd")));
    if (root.len && !samepath(cwd, root)) {
        return PROSPERO_PASS;  // in a subtree, where searching is fine
    }

    b32 refuse = 0;
    if (equals(name, S("shell"))) {
        refuse = recursivegrep(jsontext(&scratch, INPUT, S("/input/command")));
    } else if (equals(name, S("grep"))) {
        Str path = trimslash(jsontext(&scratch, INPUT, S("/input/path")));
        refuse = !path.len || equals(path, S(".")) ||
                 (root.len && samepath(path, root));
    }
    return refuse ? reply(hint, PROSPERO_DENY) : PROSPERO_PASS;
}
