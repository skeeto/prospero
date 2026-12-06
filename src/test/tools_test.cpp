// Tools tests: argument validation, error texts, output cleaning, the
// file tools over the in-memory file system, and the shell environment

static Str argsshow(Arena *a, i32 tool, Str raw)
{
    Args r = parseargs(a, tool, raw, EDIT_REPLACE);
    Buf  b(a, 256);
    for (iz i = 0; i < r.issues.len; i++) {
        print(&b, r.issues[i]);
        print(&b, "; ");
    }
    if (r.issues.len) {
        return finish(&b);
    }
    switch (tool) {
    case TOOL_READ:
        print(&b, r.path);
        putbyte(&b, ' ');
        print(&b, r.offset);
        putbyte(&b, ' ');
        print(&b, r.limit);
        break;
    case TOOL_EDIT:
        print(&b, r.path);
        putbyte(&b, ' ');
        print(&b, (i64)r.replaceall);
        break;
    case TOOL_SHELL:
        print(&b, r.command);
        putbyte(&b, ' ');
        print(&b, r.timeout);
        if (r.desc.data) {
            print(&b, " [");
            print(&b, r.desc);
            putbyte(&b, ']');
        }
        break;
    case TOOL_WRITE:
        print(&b, r.path);
        putbyte(&b, '=');
        print(&b, r.content);
        break;
    }
    return finish(&b);
}

static Str vread(Os *os, Arena *a, Str path)
{
    Read r = os_read(os, a, path, 1<<20);
    return r.err ? Str("(missing)") : r.data;
}

static Str editrun(Os *os, Arena *a, Str path, Str oldstr, Str newstr, b32 all)
{
    Args args = {};
    args.path       = path;
    args.oldstr     = oldstr;
    args.newstr     = newstr;
    args.replaceall = all;
    ToolOut o = tooledit(os, a, "/w", path, &args);
    return o.ok ? Str("ok") : o.text;
}

static void test_tools(Test *t)
{
    Arena *a = &t->perm;

    // Validation and coercion
    {
        expect(t, "toolfind", istr(a, toolfind("edit")*10 + (toolfind("bash")==TOOL_NONE)), "21");
        expect(t, "read coerced", argsshow(a, TOOL_READ, "{\"path\":\"x\",\"offset\":\"10\",\"limit\":5.0}"),
               "x 10 5");
        expect(t, "read null is absent", argsshow(a, TOOL_READ, "{\"path\":\"x\",\"offset\":null}"),
               "x 0 0");
        expect(t, "read bad offset", argsshow(a, TOOL_READ, "{\"path\":\"x\",\"offset\":\"ten\"}"),
               "offset: must be an integer; ");
        expect(t, "read missing path", argsshow(a, TOOL_READ, "{}"),
               "path: required string is missing; ");
        expect(t, "read empty path", argsshow(a, TOOL_READ, "{\"path\":\"\"}"),
               "path: must not be empty; ");
        {
            // Paths are bounded, before the guard ever looks at them
            Buf b(a, 1<<14);
            print(&b, "{\"path\":\"");
            for (i32 i = 0; i < 255; i++) {
                print(&b, "a/");
            }
            print(&b, "f\"}");
            Str ok = finish(&b);
            expect(t, "path of 256 names", istr(a, argsshow(a, TOOL_READ, ok).len > 500), "1");
            Buf c(a, 1<<14);
            print(&c, "{\"path\":\"");
            for (i32 i = 0; i < 128; i++) {
                print(&c, "a/b\\\\");
            }
            print(&c, "f\"}");
            expect(t, "path of 257 names", argsshow(a, TOOL_READ, finish(&c)),
                   "path: too many components: at most 256; ");
            Buf d(a, 1<<14);
            print(&d, "{\"path\":\"");
            for (i32 i = 0; i < 4097; i++) {
                putbyte(&d, 'x');
            }
            print(&d, "\"}");
            expect(t, "path of 4097 bytes", argsshow(a, TOOL_WRITE, finish(&d)),
                   "content: required string is missing; path: too long: at most 4096 bytes; ");
        }
        expect(t, "read extra keys ignored", argsshow(a, TOOL_READ, "{\"path\":\"x\",\"why\":1}"),
               "x 0 0");
        expect(t, "edit bool coercions",
               argsshow(a, TOOL_EDIT, "{\"path\":\"p\",\"old_string\":\"a\",\"new_string\":\"b\","
                                       "\"replace_all\":\"yes\"}"), "p 1");
        expect(t, "edit bad bool",
               argsshow(a, TOOL_EDIT, "{\"path\":\"p\",\"old_string\":\"a\",\"new_string\":\"b\","
                                       "\"replace_all\":\"maybe\"}"), "replace_all: must be true or false; ");
        expect(t, "shell default timeout", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\"}"), "ls -1");
        expect(t, "shell clamped", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\",\"timeout\":7200}"),
               "ls 600");
        expect(t, "job timeout", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\",\"timeout\":7200,"
                                                          "\"background\":true}"), "ls 7200");
        expect(t, "job clamped", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\",\"timeout\":9999,"
                                                          "\"background\":\"yes\"}"), "ls 7200");
        // A description is a job's name: one line, spaces collapsed,
        // cut on a UTF-8 boundary, nothing if only space
        expect(t, "shell desc", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\","
                                                         "\"description\":\"  Run\\n\\tthe  tests \"}"),
               "ls -1 [Run the tests]");
        expect(t, "shell desc blank", argsshow(a, TOOL_SHELL, "{\"command\":\"ls\","
                                                               "\"description\":\" \\n \"}"), "ls -1");
        {
            Buf d(a, 256);
            print(&d, "{\"command\":\"ls\",\"description\":\"");
            for (i32 i = 0; i < 39; i++) print(&d, "x");
            for (i32 i = 0; i < 30; i++) print(&d, "\xc3\xa9");  // é, 2 bytes
            print(&d, "\"}");
            Str r = argsshow(a, TOOL_SHELL, finish(&d));
            // 39 + 2*20 = 79 bytes: the 80th would split an é
            expect(t, "shell desc cut", istr(a, r.len - 8), "79");
        }
        expect(t, "grep pattern", argsshow(a, TOOL_GREP, "{\"pattern\":\"\"}"),
               "pattern: must not be empty; ");
        expect(t, "grep no pattern", argsshow(a, TOOL_GREP, "{\"path\":\"x\"}"),
               "pattern: required string is missing; ");
        {
            Args g = parseargs(a, TOOL_GREP, "{\"pattern\":\"a\",\"path\":\"\","
                                             "\"ignore_case\":1,\"literal\":\"true\"}", EDIT_REPLACE);
            expect(t, "grep args", istr(a, !g.issues.len && !g.path.data && g.ignorecase &&
                                           g.literal), "1");
        }
        expect(t, "glob pattern", argsshow(a, TOOL_GLOB, "{\"pattern\":\" \"}"),
               "pattern: must not be empty; ");
        expect(t, "todo missing", argsshow(a, TOOL_TODO, "{}"),
               "todos: give todos, the whole list, or the changes to it: done, start, "
               "add, remove or rename; ");
        expect(t, "todo bad renames",
               argsshow(a, TOOL_TODO, "{\"rename\":[{\"from\":\"x\"},{\"from\":\" \",\"to\":\"y\"}]}"),
               "rename[0]: must be an object with from and to, both text; "
               "rename[1].from: must name an item by its text; ");
        expect(t, "todo rename not array", argsshow(a, TOOL_TODO, "{\"rename\":5}"),
               "rename: must be an array of {from, to} objects; ");
        expect(t, "todo bad names", argsshow(a, TOOL_TODO, "{\"done\":[\"\",3],\"start\":\" \"}"),
               "done[0]: must name an item by its text; done[1]: must name an item by "
               "its text; start: must name an item by its text; ");
        {
            Args d = parseargs(a, TOOL_TODO, "{\"done\":\"x\",\"add\":\"[\\\"y\\\",\\\"z\\\"]\","
                                             "\"remove\":[{\"content\":\"w\"}],\"start\":\"v\"}",
                               EDIT_REPLACE);
            expect(t, "todo changes", istr(a, !d.issues.len && !d.haslist && d.tdone.len==1 &&
                                              d.tadd.len==2 && d.tadd[1]=="z" &&
                                              d.tremove[0]=="w" && d.tstart=="v"), "1");
        }
        expect(t, "todo not array", argsshow(a, TOOL_TODO, "{\"todos\":5}"),
               "todos: must be an array of {content, status} objects; ");
        expect(t, "todo bad items",
               argsshow(a, TOOL_TODO, "{\"todos\":[{\"content\":\"\",\"status\":\"done\"},"
                                      "{\"content\":\"x\",\"status\":\"later\"},7]}"),
               "todos[0]: content must be a non-empty string; todos[1]: status must be "
               "pending, in_progress or done; todos[2]: must be an object with content and "
               "status; ");
        {
            Args d = parseargs(a, TOOL_TODO, "{\"todos\":\"[{\\\"content\\\":\\\"x\\\","
                                             "\\\"status\\\":\\\"completed\\\"}]\"}", EDIT_REPLACE);
            expect(t, "todo as a string", istr(a, d.todos.len*10 + d.todos[0].status), "12");
        }
        expect(t, "job_output job", argsshow(a, TOOL_JOBOUT, "{\"from\":\"middle\",\"lines\":9999}"),
               "job: a job number is required; lines: must be 1 to 2000; from: must be head "
               "or tail; ");
        expect(t, "job_kill job", argsshow(a, TOOL_JOBKILL, "{\"job\":\"x\"}"),
               "job: must be an integer; job: a job number is required; ");
        expect(t, "shell zero rejected",
               istr(a, startswith(argsshow(a, TOOL_SHELL, "{\"command\":\"ls\",\"timeout\":0}"),
                                  "timeout: 0 is not allowed")), "1");
        expect(t, "shell blank command", argsshow(a, TOOL_SHELL, "{\"command\":\"  \"}"),
               "command: must not be empty; ");
        expect(t, "write object content", argsshow(a, TOOL_WRITE, "{\"path\":\"p\",\"content\":{}}"),
               "content: must be a string; ");
        expect(t, "write number content", argsshow(a, TOOL_WRITE, "{\"path\":\"p\",\"content\":42}"),
               "p=42");
        expect(t, "not an object", argsshow(a, TOOL_WRITE, "[1]"),
               "the arguments are not a valid JSON object; ");

        // read under other tools' names (#117): stand-ins when offset
        // or limit is absent, others ignored, and a note says which
        expect(t, "read start_line", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"start_line\":1200,\"lines\":50}"), "p 1200 50");
        expect(t, "read end_line", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"start_line\":10,\"end_line\":19}"), "p 10 10");
        expect(t, "read end_line alone", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"end_line\":5}"), "p 0 5");
        expect(t, "read end before start", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"line\":9,\"end\":3}"), "p 9 1");
        expect(t, "read offset wins", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"offset\":7,\"line\":3}"), "p 7 0");
        expect(t, "read bad alias", argsshow(a, TOOL_READ,
               "{\"path\":\"p\",\"start\":\"x\"}"), "start: must be an integer; ");
        {
            Args n = parseargs(a, TOOL_READ,
                "{\"path\":\"p\",\"offset\":7,\"line\":3,\"lines\":4,\"why\":1}",
                EDIT_REPLACE);
            expect(t, "read note", n.note,
                   "[read takes path, offset (the line to start from, default 1) "
                   "and limit (how many lines, default and at most 2000). Taken as "
                   "offset or limit: lines. Ignored: line, why.]\n");
            n = parseargs(a, TOOL_READ, "{\"path\":\"p\",\"offset\":7}", EDIT_REPLACE);
            expect(t, "read no note", istr(a, n.note.len), "0");
        }

        Args bad = parseargs(a, TOOL_READ, "{}", EDIT_REPLACE);
        Str  err = argserror(a, "read", "{}", &bad);
        expect(t, "argserror says how", istr(a, find(err, "Invalid arguments for tool \"read\"")==0 &&
                                                find(err, "call the tool again")>0), "1");
        expect(t, "unknown tool alias", istr(a, find(unknowntool(a, "functions.bash", 0),
                                                     "Did you mean \"shell\"")>0), "1");
        expect(t, "unknown tool plain", istr(a, find(unknowntool(a, "frobnicate", 0), "Did you")), "-1");

        // A role's tools: the rest are unknown, and never suggested
        u32 deny = tooldeny("read, grep  glob fly");
        expect(t, "tooldeny", istr(a, deny), istr(a, (((u32)1<<TOOL_COUNT) - 1) &
               ~((u32)1<<TOOL_READ | (u32)1<<TOOL_GREP | (u32)1<<TOOL_GLOB)));
        expect(t, "tooldeny all but desktop", istr(a, tooldeny("read write edit "
               "shell grep glob todo_write jobs job_output job_kill task skill sessions "
               "send_message memory web_search web_fetch read_terminal open_mcp_server")),
               istr(a, TOOL_OFFMASK|TOOL_PLANMASK|TOOL_ASKMASK));
        expect(t, "tooldeny all", istr(a, tooldeny("read write edit shell grep glob "
               "todo_write jobs job_output job_kill task desktop skill sessions "
               "send_message memory web_search web_fetch read_terminal open_mcp_server")),
               istr(a, TOOL_PLANMASK|TOOL_ASKMASK));
        expect(t, "tooldeny none", istr(a, tooldeny("")), istr(a, ((u32)1<<TOOL_COUNT) - 1));
        expect(t, "unknown for the role", unknowntool(a, "write", deny),
               "The tool \"write\" is not available in this session, so nothing "
               "was run. The tools are: read, grep, glob.");
        expect(t, "no alias outside the role", unknowntool(a, "bash", deny),
               "No tool named \"bash\" is available, so nothing was run. The "
               "tools are: read, grep, glob.");

        // Commands: listed after the built-in tools, suggested for a
        // namespaced name before an alias (rg is grep's), and a command
        // of the user's that the session does not offer said to be so
        Str cmds[] = {"rg", "ctags"};
        expect(t, "unknown with commands", unknowntool(a, "functions.rg", deny, {cmds, 2, 2}),
               "No tool named \"functions.rg\" is available, so nothing was run. "
               "The tools are: read, grep, glob, rg, ctags. Did you mean \"rg\"?");
        expect(t, "rg is grep's without commands",
               istr(a, find(unknowntool(a, "functions.rg", deny), "Did you mean \"grep\"?")>0), "1");
        expect(t, "a command not offered", unknowntool(a, "lint", deny, {cmds, 2, 2}, 1),
               "No tool named \"lint\" is available, so nothing was run. The "
               "tools are: read, grep, glob, rg, ctags. [command lint] is not "
               "among this session's tools.");
        expect(t, "only commands", unknowntool(a, "x", ~(u32)0, {cmds, 1, 1}),
               "No tool named \"x\" is available, so nothing was run. The tools "
               "are: rg.");

        // task: description is forgiven, the prompt is not
        Args ta = parseargs(a, TOOL_TASK, "{\"description\":\" Find it \","
                            "\"prompt\":\"Find the parser\",\"role\":\"explore\","
                            "\"model\":\"\"}", EDIT_REPLACE);
        expect(t, "task args", concat(a, concat(a, concat(a, ta.desc, "|"), ta.prompt),
               concat(a, concat(a, "|", ta.role), concat(a, "|", istr(a, !ta.model.data)))),
               "Find it|Find the parser|explore|1");
        expect(t, "task no issues", istr(a, ta.issues.len), "0");
        Args tb = parseargs(a, TOOL_TASK, "{\"prompt\":\"  \"}", EDIT_REPLACE);
        expect(t, "task empty prompt", istr(a, tb.issues.len), "1");
        Args tc = parseargs(a, TOOL_TASK, "{\"description\":\"x\"}", EDIT_REPLACE);
        expect(t, "task no prompt", tc.issues.len ? tc.issues[0] : Str{},
               "prompt: required string is missing");
        // host and cwd: a cwd only with a host
        Args td = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"host\":\" deb \","
                            "\"cwd\":\"/home/me\"}", EDIT_REPLACE);
        expect(t, "task host", concat(a, concat(a, td.host, "|"), td.cwd), "deb|/home/me");
        expect(t, "task host no issues", istr(a, td.issues.len), "0");
        Args tf = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"cwd\":\"/x\"}", EDIT_REPLACE);
        expect(t, "task cwd without host", tf.issues.len ? tf.issues[0] : Str{},
               "cwd: only with host or image: here, a subagent works in your working "
               "directory");
        expect(t, "task cwd here", istr(a, tf.cwdhere*10 + td.cwdhere), "10");
        Args tg = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"host\":\"\"}", EDIT_REPLACE);
        expect(t, "task empty host", istr(a, !tg.host.data && !tg.issues.len), "1");
        // image: not with host; copy and network only with it
        Args th = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"image\":\" debian:12 \","
                            "\"copy\":\"src\",\"network\":true,\"cwd\":\"/work/src\"}",
                            EDIT_REPLACE);
        expect(t, "task image", concat(a, concat(a, th.image, "|"), th.copy), "debian:12|src");
        expect(t, "task image ok", istr(a, th.network*10 + th.issues.len), "10");
        Args ti = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"image\":\"x\",\"host\":\"y\"}",
                            EDIT_REPLACE);
        expect(t, "task image and host", ti.issues.len ? ti.issues[0] : Str{},
               "image: not with host: a container is a host of its own");
        Args tj = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"copy\":\"src\"}",
                            EDIT_REPLACE);
        expect(t, "task copy without image", tj.issues.len ? tj.issues[0] : Str{},
               "copy: only with image: here, a subagent shares your files");
        Args tk = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"network\":true}",
                            EDIT_REPLACE);
        expect(t, "task network without image", tk.issues.len ? tk.issues[0] : Str{},
               "network: only with image");
        // worktree: here only
        Args tw = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"worktree\":true}",
                            EDIT_REPLACE);
        expect(t, "task worktree", istr(a, tw.worktree*10 + tw.issues.len), "10");
        Args tx = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"worktree\":true,"
                            "\"host\":\"deb\"}", EDIT_REPLACE);
        expect(t, "task worktree and host", tx.issues.len ? tx.issues[0] : Str{},
               "worktree: not with host or image: a worktree is for a subagent here");
        Args ty = parseargs(a, TOOL_TASK, "{\"prompt\":\"p\",\"worktree\":true,"
                            "\"image\":\"debian:12\"}", EDIT_REPLACE);
        expect(t, "task worktree and image", ty.issues.len ? ty.issues[0] : Str{},
               "worktree: not with host or image: a worktree is for a subagent here");

        // send_message: a target and some text, at most 16 KiB of it
        Args ma = parseargs(a, TOOL_MESSAGE, "{\"to\":\" k1 \",\"text\":\"hi\"}", EDIT_REPLACE);
        expect(t, "message args", concat(a, concat(a, ma.to, "|"), ma.text), "k1|hi");
        expect(t, "message no issues", istr(a, ma.issues.len), "0");
        Args mb = parseargs(a, TOOL_MESSAGE, "{\"to\":\"\",\"text\":\" \"}", EDIT_REPLACE);
        expect(t, "message empty", concat(a, concat(a, mb.issues[0], "|"), mb.issues[1]),
               "to: must not be empty|text: must not be empty");
        Buf big(a, MESSAGE_MAX + 64);
        print(&big, "{\"to\":\"k\",\"text\":\"");
        for (iz i = 0; i <= MESSAGE_MAX; i++) {
            putbyte(&big, 'x');
        }
        print(&big, "\"}");
        Args mc = parseargs(a, TOOL_MESSAGE, finish(&big), EDIT_REPLACE);
        expect(t, "message too long", mc.issues.len ? mc.issues[0] : Str{},
               "text: too long: at most 16 KiB");
        expect(t, "message alias", istr(a, find(unknowntool(a, "sendmessage", 0),
               "Did you mean \"send_message\"")>0), "1");
    }

    // memory: a save takes everything, a forget a name
    {
        Args ma = parseargs(a, TOOL_MEMORY, "{\"action\":\"save\",\"name\":\"hosts.md\","
                            "\"description\":\" Test hosts \",\"type\":\"reference\","
                            "\"text\":\"biron\"}", EDIT_REPLACE);
        expect(t, "memory save", concat(a, concat(a, concat(a, ma.name, "|"), ma.desc),
               concat(a, "|", ma.kind)), "hosts|Test hosts|reference");
        expect(t, "memory save ok", istr(a, ma.issues.len), "0");
        Args mb = parseargs(a, TOOL_MEMORY, "{\"action\":\"forget\",\"name\":\"hosts\"}",
                            EDIT_REPLACE);
        expect(t, "memory forget ok", istr(a, mb.issues.len), "0");
        Args mc = parseargs(a, TOOL_MEMORY, "{\"action\":\"save\",\"name\":\"Hosts\","
                            "\"description\":\"a\\nb\",\"type\":\"fact\"}", EDIT_REPLACE);
        Buf b(a, 256);
        for (iz i = 0; i < mc.issues.len; i++) {
            print(&b, mc.issues[i]);
            print(&b, "|");
        }
        expect(t, "memory issues", finish(&b),
               "name: only lowercase letters, digits, - and _, as in build-steps|"
               "text: required string is missing|description: must be one line|"
               "type: must be user, feedback, project or reference|");
        Args md = parseargs(a, TOOL_MEMORY, "{\"action\":\"keep\",\"name\":\"memory\"}",
                            EDIT_REPLACE);
        expect(t, "memory action", concat(a, concat(a, md.issues[0], "|"), md.issues[1]),
               "action: must be save or forget|"
               "name: memory is MEMORY.md's own name: choose another");
        ToolEnv te = {};
        te.deny = TOOL_OFFMASK;
        expect(t, "memory offered", istr(a, find(tooljson(a, &te), "\"name\":\"memory\"")>0), "1");
        te.deny |= TOOL_MEMMASK;
        expect(t, "memory not offered", istr(a, find(tooljson(a, &te), "\"memory\"")), "-1");
    }

    // Output cleaning
    {
        expect(t, "ansi", cleanoutput(a, "\x1b[1;31mred\x1b[0m \x1b]0;title\x07ok\n"), "red ok\n");
        expect(t, "progress", cleanoutput(a, "10%\r20%\r30%\ndone\n"), "30%\ndone\n");
        expect(t, "crlf", cleanoutput(a, "a\r\nb\r\n"), "a\nb\n");
        expect(t, "utf8head", utf8head("a\xc3\xa9z", 2), "a");
        expect(t, "utf8tail", utf8tail("a\xc3\xa9z", 2), "z");
        expect(t, "countlines", istr(a, countlines("a\nb")*10 + countlines("a\nb\n")), "22");
    }

    // The final newline of a file written whole: content, whether a file
    // existed, its size and last bytes (null: unreadable), the suffix
    {
        struct {
            Str content;
            b32 existed;
            i64 size;
            Str tail;
            Str want;
        } cases[] = {
            {"x", 0, 0, {}, "\n"},                  // no line breaks: LF
            {"a\nb", 0, 0, {}, "\n"},
            {"a\r\nb", 0, 0, {}, "\r\n"},           // CRLF as the content's
            {"a\r\nb\nc\r\nd", 0, 0, {}, "\r\n"},   // mixed: as most are,
            {"a\nb\nc\r\nd", 0, 0, {}, "\n"},
            {"a\r\nb\nc", 0, 0, {}, "\r\n"},        // CRLF on a tie
            {"a\r\nb\r", 0, 0, {}, "\n"},           // a lone CR gains an LF
            {"a\nb\r", 0, 0, {}, "\n"},
            {"\r", 0, 0, {}, "\n"},
            {"", 0, 0, {}, ""},                     // empty stays empty
            {"\xef\xbb\xbf", 0, 0, {}, ""},
            {"\xef\xbb\xbfx", 0, 0, {}, "\n"},
            {"a\n", 0, 0, {}, ""},                  // already ended
            {"a\r\n", 0, 0, {}, ""},
            {"\n", 0, 0, {}, ""},
            {"a\0b", 0, 0, {}, ""},                 // binary
            {"x", 1, 0, "", "\n"},                  // an existing empty file
            {"x", 1, 0, {}, "\n"},
            {"x", 1, 3, "\xef\xbb\xbf", "\n"},      // or only a BOM
            {"a\r\nb", 1, 3, "\xef\xbb\xbf", "\r\n"},
            {"x", 1, 4, "\xbb\xbf\n", "\n"},        // a BOM and a newline
            {"x", 1, 5, "\xbf\r\n", "\r\n"},
            {"x", 1, 9, "y\n", "\n"},               // old ended: so does this,
            {"x", 1, 9, "y\r\n", "\r\n"},           // with no line breaks as it
            {"x", 1, 1, "\n", "\n"},
            {"x\r", 1, 9, "y\r\n", "\n"},
            {"a\nb", 1, 9, "\r\n", "\n"},           // else as the content
            {"a\r\nb", 1, 9, "y\n", "\r\n"},
            {"a\n", 1, 9, "yz", ""},
            {"x", 1, 9, "yz", ""},                  // old unended: as given
            {"x", 1, 9, "\xef\xbb\xbf", ""},        // a BOM's bytes, not a BOM
            {"a\r\nb", 1, 9, "y\r", ""},
            {"a\nb", 1, 1, "z", ""},
            {"", 1, 9, "y\n", ""},
            {"x", 1, 9, {}, "\n"},                  // unreadable: as new
            {"a\r\nb", 1, 9, {}, "\r\n"},
            {"x", 1, 9, "", "\n"},
            {"x", 0, 9, "y", "\n"},                 // no file, whatever else
        };
        for (iz i = 0; i < countof(cases); i++) {
            expect(t, concat(a, "finalnewline ", istr(a, i)),
                   finalnewline(cases[i].content, cases[i].existed, cases[i].size,
                                cases[i].tail), cases[i].want);
        }
    }

    // The file tools
    {
        Os *os = newos(a, 1<<20);
        os_write(os, *a, "/w/f.txt", "alpha\nbeta  \ngamma\nalpha\n");
        expect(t, "edit unique", editrun(os, a, "/w/f.txt", "beta", "BETA", 0), "ok");
        expect(t, "edit result", vread(os, a, "/w/f.txt"), "alpha\nBETA  \ngamma\nalpha\n");
        Str multi = editrun(os, a, "/w/f.txt", "alpha", "x", 0);
        expect(t, "edit ambiguous", istr(a, find(multi, "matches 2 places")>0 &&
                                            find(multi, "(lines 1, 4)")>0), "1");
        expect(t, "edit replace_all", editrun(os, a, "/w/f.txt", "alpha", "x", 1), "ok");
        expect(t, "edit all result", vread(os, a, "/w/f.txt"), "x\nBETA  \ngamma\nx\n");
        expect(t, "edit trailing whitespace", editrun(os, a, "/w/f.txt", "BETA\ngamma\n", "b\n", 0), "ok");
        expect(t, "edit trailing result", vread(os, a, "/w/f.txt"), "x\nb\nx\n");
        Str miss = editrun(os, a, "/w/f.txt", "nothing here", "y", 0);
        expect(t, "edit not found", istr(a, startswith(miss, "old_string was not found")), "1");
        expect(t, "edit same", istr(a, startswith(editrun(os, a, "/w/f.txt", "x", "x", 0),
                                                  "old_string and new_string are the same")), "1");

        os_write(os, *a, "/w/q.txt", "say \xe2\x80\x9chello\xe2\x80\x9d \xe2\x80\x94 bye\n");
        expect(t, "edit typographic", editrun(os, a, "/w/q.txt", "\"hello\" - bye", "hi", 0), "ok");
        expect(t, "edit typographic result", vread(os, a, "/w/q.txt"), "say hi\n");

        os_write(os, *a, "/w/crlf.txt", "\xef\xbb\xbfone\r\ntwo\r\nthree\r\n");
        expect(t, "edit crlf", editrun(os, a, "/w/crlf.txt", "one\ntwo\n", "1\n2\n", 0), "ok");
        expect(t, "edit crlf kept", vread(os, a, "/w/crlf.txt"), "\xef\xbb\xbf" "1\r\n2\r\nthree\r\n");

        expect(t, "edit creates", editrun(os, a, "/w/new.txt", "", "fresh\n", 0), "ok");
        expect(t, "edit created", vread(os, a, "/w/new.txt"), "fresh\n");
        expect(t, "edit missing", istr(a, startswith(editrun(os, a, "/w/none.txt", "a", "b", 0),
                                                     "File not found: none.txt")), "1");

        Args r = {};
        os_write(os, *a, "/w/r.txt", "first\r\nsecond\nthird");
        ToolOut o = toolread(os, a, "/w", "/w/r.txt", &r, 0);
        expect(t, "read numbered", o.text, "     1\tfirst\n     2\tsecond\n     3\tthird\n");
        r.offset = 2;
        r.limit  = 1;
        o = toolread(os, a, "/w", "/w/r.txt", &r, 0);
        expect(t, "read window", o.text,
               "     2\tsecond\n[Showing lines 2-2 of 3. To read more, call read with offset=3.]\n");
        r.note = "[note]\n";
        o = toolread(os, a, "/w", "/w/r.txt", &r, 0);
        expect(t, "read with note", o.text,
               "     2\tsecond\n[Showing lines 2-2 of 3. To read more, call read with "
               "offset=3.]\n[note]\n");
        r.note   = {};
        r.offset = 9;
        o = toolread(os, a, "/w", "/w/r.txt", &r, 0);
        expect(t, "read past the end", o.text, "The file has only 3 lines, so offset 9 is past its end.");
        Args none = {};
        os_write(os, *a, "/w/bin", Str{(u8 *)"a\0b", 3});
        o = toolread(os, a, "/w", "/w/bin", &none, 0);
        expect(t, "read binary", istr(a, !o.ok && startswith(o.text, "This is a binary file")), "1");

        // read's body and its binary test, as attached files have them
        expect(t, "readbinary nul", istr(a, readbinary(Str{(u8 *)"a\0b", 3})), "1");
        expect(t, "readbinary text", istr(a, readbinary("plain\n")), "0");
        {
            Buf late(a, 9000);
            for (i32 i = 0; i < 8192; i++) putbyte(&late, 'x');
            putbyte(&late, 0);
            expect(t, "readbinary late nul", istr(a, readbinary(finish(&late))), "0");
        }
        expect(t, "readbody head", readbody(a, "\xef\xbb\xbfone\ntwo\n", "[H]\n", 1, 1),
               "[H]\n     1\tone\n[Showing lines 1-1 of 2. To read more, call read with "
               "offset=2.]\n");
        expect(t, "readbody empty", readbody(a, "", "[H]\n", 1, 10), "[H]\n(empty file)");

        // readwin: the window's last line and the file's total, for a
        // caller that maps lines to pages; no head at all for a PDF
        {
            Str     five = "a\nb\nc\nd\ne\n";
            ReadWin w    = readwin(a, five, {}, 2, 2);
            expect(t, "readwin text", w.text,
                   "     2\tb\n     3\tc\n[Showing lines 2-3 of 5. To read more, call read "
                   "with offset=4.]\n");
            expect(t, "readwin last total", istr(a, w.last*10 + w.total), "35");
            w = readwin(a, five, {}, 4, 100);
            expect(t, "readwin to the end", w.text, "     4\td\n     5\te\n");
            expect(t, "readwin end last", istr(a, w.last*10 + w.total), "55");
            w = readwin(a, "x\r\ny", "[T]\n", 1, 10);
            expect(t, "readwin no newline", w.text, "[T]\n     1\tx\n     2\ty\n");
            expect(t, "readwin no newline last", istr(a, w.last*10 + w.total), "22");
            w = readwin(a, five, {}, 9, 10);
            expect(t, "readwin past the end", w.text,
                   "The file has only 5 lines, so offset 9 is past its end.");
            expect(t, "readwin past last", istr(a, w.last*10 + w.total), "85");
            w = readwin(a, "\xef\xbb\xbf", {}, 1, 10);
            expect(t, "readwin empty", w.text, "(empty file)");
            expect(t, "readwin empty last", istr(a, w.last*10 + w.total), "0");

            // Cut at READ_BYTES: last is the last line that fit
            Buf big(a, READ_BYTES + 4096);
            for (i32 i = 0; i < 2000; i++) {
                for (i32 k = 0; k < 99; k++) putbyte(&big, 'y');
                putbyte(&big, '\n');
            }
            w = readwin(a, finish(&big), {}, 1, 2000);
            iz shown = 0;
            for (iz i = 0; i < w.text.len; i++) shown += w.text[i] == '\n';
            Buf want(a, 128);
            print(&want, "[Showing lines 1-");
            print(&want, (i64)w.last);
            print(&want, " of 2000 (output limit reached).");
            expect(t, "readwin cut", istr(a, w.last>0 && w.last<2000 && shown==w.last+1 &&
                   w.total==2000 && find(w.text, finish(&want))>0), "1");
        }
        Buf longline(a, 5000);
        for (i32 i = 0; i < 2500; i++) putbyte(&longline, 'x');
        os_write(os, *a, "/w/long.txt", finish(&longline));
        o = toolread(os, a, "/w", "/w/long.txt", &none, 0);
        expect(t, "read long line", istr(a, endswith(o.text, "... [line truncated]\n")), "1");
        os_write(os, *a, "/w/note.txt", "x");
        o = toolread(os, a, "/w", "/w/nope.txt", &none, 0);
        expect(t, "read suggests", o.text, "File not found: nope.txt. Did you mean: note.txt");

        Args w = {};
        w.path    = "/w/sub/dir/out.txt";
        w.content = "a\nb\n";
        o = toolwrite(os, a, "/w", w.path, &w);
        expect(t, "write", o.text, "Created sub/dir/out.txt (4 bytes, 2 lines).");

        // A whole file written ends in a newline, unless it replaces one
        // that did not, and what was written is exactly what rewind finds
        struct {
            Str name;
            Str old;      // null: no such file
            Str content;
            Str want;     // on disk
            Str text;
        } writes[] = {
            {"new", {}, "int main(void) { return 0; }", "int main(void) { return 0; }\n",
             "Created f.c (29 bytes, 1 lines; added a final newline)."},
            {"new crlf", {}, "a\r\nb", "a\r\nb\r\n",
             "Created f.c (6 bytes, 2 lines; added a final newline)."},
            {"new ended", {}, "a\n", "a\n", "Created f.c (2 bytes, 1 lines)."},
            {"new empty", {}, "", "", "Created f.c (0 bytes, 0 lines)."},
            {"empty file", "", "x", "x\n",
             "Replaced f.c (2 bytes, 1 lines; added a final newline)."},
            {"old bom only", "\xef\xbb\xbf", "x", "x\n",
             "Replaced f.c (2 bytes, 1 lines; added a final newline)."},
            {"old bom unended", "\xef\xbb\xbfz", "x", "x",
             "Replaced f.c (1 bytes, 1 lines)."},
            {"old ended", "old\n", "a\nb", "a\nb\n",
             "Replaced f.c (4 bytes, 2 lines; added a final newline)."},
            {"old crlf", "\xef\xbb\xbfold\r\n", "x", "x\r\n",
             "Replaced f.c (3 bytes, 1 lines; added a final newline)."},
            {"old unended", "no newline", "still none", "still none",
             "Replaced f.c (10 bytes, 1 lines)."},
            {"old unended lf", "x", "a\nb", "a\nb", "Replaced f.c (3 bytes, 2 lines)."},
        };
        for (iz i = 0; i < countof(writes); i++) {
            Str name = concat(a, "write ", writes[i].name);
            os_remove(os, *a, "/w/f.c");
            if (writes[i].old.data) {
                os_write(os, *a, "/w/f.c", writes[i].old);
            }
            Args wa = {};
            wa.content = writes[i].content;
            o = toolwrite(os, a, "/w", "/w/f.c", &wa);
            expect(t, name, o.text, writes[i].text);
            expect(t, concat(a, name, " on disk"), vread(os, a, "/w/f.c"), writes[i].want);
            expect(t, concat(a, name, " wrote"), istr(a, o.ok && o.wrote.data &&
                   o.wrote==vread(os, a, "/w/f.c")), "1");
        }

        // A longer file replaced: its last bytes decide
        Buf big(a, 1<<16);
        for (i32 i = 0; i < 4096; i++) print(&big, "0123456789abcd\r\n");
        os_write(os, *a, "/w/big.txt", finish(&big));
        Args bw = {};
        bw.content = "small";
        o = toolwrite(os, a, "/w", "/w/big.txt", &bw);
        expect(t, "write over a long file", vread(os, a, "/w/big.txt"), "small\r\n");

        // edit with an empty old_string creates a file as write does
        Args ec = {};
        ec.path   = "/w/made.txt";
        ec.newstr = "fresh";
        o = tooledit(os, a, "/w", ec.path, &ec);
        expect(t, "edit creates ended", o.text,
               "Created made.txt (6 bytes, 1 lines; added a final newline).");
        expect(t, "edit created ended", vread(os, a, "/w/made.txt"), "fresh\n");
        expect(t, "edit created wrote", istr(a, o.wrote==vread(os, a, "/w/made.txt")), "1");

        // hashline: read shows the tag, and edit checks it
        os_write(os, *a, "/w/h.txt", "one\ntwo\n");
        Str tag = filetag(a, "one\ntwo\n");
        o = toolread(os, a, "/w", "/w/h.txt", &none, 1);
        expect(t, "read tagged", o.text, concat(a, concat(a, "[h.txt#", tag),
                                                "]\n     1\tone\n     2\ttwo\n"));
        os_write(os, *a, "/w/e.txt", "");
        o = toolread(os, a, "/w", "/w/e.txt", &none, 1);
        expect(t, "read tagged empty", o.text, concat(a, concat(a, "[e.txt#", filetag(a, "")),
                                                      "]\n(empty file)"));
        Str  hraw = concat(a, concat(a, "{\"path\":\"h.txt\",\"tag\":\"", tag),
                           "\",\"edits\":[{\"op\":\"replace\",\"line\":2,\"text\":\"TWO\"}]}");
        Args h    = parseargs(a, TOOL_EDIT, hraw, EDIT_HASHLINE);
        expect(t, "hashline args", istr(a, h.issues.len*10 + h.hedits.len), "1");
        o = toolhash(os, a, "/w", "/w/h.txt", &h);
        expect(t, "hashline edit", concat(a, istr(a, o.ok), vread(os, a, "/w/h.txt")), "1one\nTWO\n");
        o = toolhash(os, a, "/w", "/w/h.txt", &h);
        expect(t, "hashline stale", istr(a, !o.ok && find(o.text, "does not match h.txt")>0), "1");
        o = toolhash(os, a, "/w", "/w/nope.txt", &h);
        expect(t, "hashline missing", istr(a, endswith(o.text, "To create a file, use write.")), "1");
        Args hb = parseargs(a, TOOL_EDIT, "{\"path\":\"h\",\"tag\":\"x\",\"edits\":["
                            "{\"op\":\"move\",\"line\":1},{\"op\":\"insert\",\"line\":-1,\"text\":\"\"},"
                            "{\"op\":\"replace\",\"line\":3,\"end\":2,\"text\":\"\"},"
                            "{\"op\":\"insert\",\"line\":1}]}", EDIT_HASHLINE);
        expect(t, "hashline bad args", argserror(a, "edit", "{}", &hb),
               "Invalid arguments for tool \"edit\", so it was not run:\n"
               "- edits[0]: op must be replace, insert or delete\n"
               "- edits[1]: line must be 0 or more: the line to insert after\n"
               "- edits[2]: end must not be before line\n"
               "- edits[3]: text is required for replace and insert\n"
               "Arguments received: {}\nUpdate the arguments and call the tool again.");
        Args hc = parseargs(a, TOOL_EDIT, "{\"path\":\"h\",\"tag\":\"x\",\"edits\":"
                            "\"{\\\"op\\\":\\\"delete\\\",\\\"line\\\":\\\"2\\\"}\"}", EDIT_HASHLINE);
        expect(t, "hashline forgiving", istr(a, hc.issues.len*100 + hc.hedits.len*10 +
                                             hc.hedits[0].end), "12");
        // An empty file gains whole lines, so it ends in a newline
        Str  eraw = concat(a, concat(a, "{\"path\":\"e.txt\",\"tag\":\"", filetag(a, "")),
                           "\",\"edits\":[{\"op\":\"insert\",\"line\":0,\"text\":\"x\"}]}");
        Args he   = parseargs(a, TOOL_EDIT, eraw, EDIT_HASHLINE);
        o = toolhash(os, a, "/w", "/w/e.txt", &he);
        expect(t, "hashline into an empty file", concat(a, istr(a, o.ok), vread(os, a, "/w/e.txt")),
               "1x\n");
        expect(t, "hashline wrote", istr(a, o.wrote==vread(os, a, "/w/e.txt")), "1");

        // patch: every file is worked out before any changes
        os_write(os, *a, "/w/p.c", "int x = 1;\nint y = 2;\n");
        os_write(os, *a, "/w/gone.c", "bye\n");
        Args pa = parseargs(a, TOOL_EDIT, "{\"patch\":\"*** Begin Patch\\n*** Update File: p.c\\n"
                            "*** Move to: q.c\\n@@\\n int x = 1;\\n-int y = 2;\\n+int y = 3;\\n"
                            "*** Delete File: gone.c\\n*** Add File: new/n.c\\n+fresh\\n"
                            "*** End Patch\"}", EDIT_PATCH);
        expect(t, "patch args", istr(a, pa.issues.len*10 + pa.patch.files.len), "3");
        Str files[][2] = {{"/w/p.c", "/w/q.c"}, {"/w/gone.c", {}}, {"/w/new/n.c", {}}};
        for (iz i = 0; i < countof(files); i++) {
            pa.patch.files[i].file   = files[i][0];
            pa.patch.files[i].fileto = files[i][1];
        }
        PatchPlan plan = planpatch(os, a, "/w", &pa.patch);
        expect(t, "patch plan", plan.text, "Applied the patch: moved p.c to q.c, deleted gone.c, "
                                           "added new/n.c.");
        expect(t, "patch changes", istr(a, plan.changes.len), "4");
        expect(t, "patch move to", plan.changes[0].data, "int x = 1;\nint y = 3;\n");
        expect(t, "patch move from", istr(a, plan.changes[1].path=="/w/p.c" &&
                                             !plan.changes[1].data.data), "1");
        expect(t, "patch added ended", plan.changes[3].data, "fresh\n");
        expect(t, "patch nothing yet", vread(os, a, "/w/p.c"), "int x = 1;\nint y = 2;\n");
        pa.patch.files[1].file = "/w/none.c";
        plan = planpatch(os, a, "/w", &pa.patch);
        expect(t, "patch all or nothing", istr(a, !plan.ok &&
                                                  startswith(plan.text, "The patch was not applied, "
                                                  "and no file was changed: *** Delete File: File "
                                                  "not found: none.c")), "1");
        // One file under two spellings that differ in case: on macOS,
        // where a volume ignores case, the same file, and refused
        os_write(os, *a, "/w/Foo.c", "a\n");
        Args pd = parseargs(a, TOOL_EDIT, "{\"patch\":\"*** Begin Patch\\n*** Update File: Foo.c\\n"
                            "@@\\n-a\\n+b\\n*** Update File: foo.c\\n@@\\n-a\\n+c\\n"
                            "*** End Patch\"}", EDIT_PATCH);
        pd.patch.files[0].file = "/w/Foo.c";
        pd.patch.files[1].file = "/w/foo.c";
        plan = planpatch(os, a, "/w", &pd.patch);
#ifdef __APPLE__
        Str folded = "1";
#else
        Str folded = "0";
#endif
        expect(t, "patch case twice", istr(a, !plan.ok && find(plan.text, "appears twice")>=0),
               folded);
        Args pb = parseargs(a, TOOL_EDIT, "{\"input\":\"*** Begin Patch\\n*** End Patch\"}", EDIT_PATCH);
        expect(t, "patch bad args", pb.issues.len ? pb.issues[0] : Str{},
               "patch: not a valid patch: it changes no files");
        Args pc = parseargs(a, TOOL_EDIT, "{\"path\":\"x\"}", EDIT_PATCH);
        expect(t, "patch missing", pc.issues.len ? pc.issues[0] : Str{},
               "patch: required string is missing");
    }

    // The shell
    {
        Str inherited[] = {"PATH=/bin", "GIT_DIR=/elsewhere", "git_dir=/x", "PAGER=less",
                           "HOME=/h", "=C:=C:\\x", "MY_KEY=sk-123", "my_key=lower",
                           "MY_KEYS=kept"};
        Str secret[] = {"MY_KEY"};
        Slice<Str> secrets = {secret, countof(secret), countof(secret)};
        Slice<Str> env = shellenv(a, {inherited, countof(inherited), countof(inherited)}, 0,
                                  secrets);
        Buf b(a, 4096);
        for (iz i = 0; i < env.len; i++) {
            print(&b, env[i]);
            putbyte(&b, '\n');
        }
        Str all = finish(&b);
        expect(t, "env strips GIT_DIR", istr(a, find(all, "GIT_DIR=")), "-1");
        expect(t, "env case on POSIX", istr(a, find(all, "git_dir=/x")>=0), "1");
        expect(t, "env pager", istr(a, find(all, "PAGER=cat\n")>=0 && find(all, "PAGER=less")<0), "1");
        expect(t, "env prospero", istr(a, find(all, "\nPROSPERO=1\n")>0), "1");
        expect(t, "env keeps the rest", istr(a, find(all, "HOME=/h\n")>=0), "1");
        expect(t, "env drops secrets", istr(a, find(all, "sk-123")<0 &&
               find(all, "my_key=lower\n")>=0 && find(all, "MY_KEYS=kept\n")>=0), "1");

        Slice<Str> wenv = shellenv(a, {inherited, countof(inherited), countof(inherited)}, 1,
                                   secrets);
        b32 gitdir = 0, drive = 0, utf8 = 0, key = 0;
        for (iz i = 0; i < wenv.len; i++) {
            gitdir |= equalfold(cut(wenv[i], '=').head, "git_dir");
            drive  |= wenv[i] == "=C:=C:\\x";
            utf8   |= wenv[i] == "PYTHONUTF8=1";
            key    |= equalfold(cut(wenv[i], '=').head, "my_key");
        }
        expect(t, "env windows", istr(a, !gitdir && drive && utf8 && !key), "1");

        // An entry with no '=' is no variable, PATH's or another's
        {
            Str bare[] = {"PATH", "HOME", "PATH=/usr/bin"};
            Slice<Str> e = {bare, countof(bare), countof(bare)};
            expect(t, "env bare path", envpath(e, 0), "/usr/bin");
            expect(t, "env bare get", istr(a, envget(e, "HOME", 0).data==0), "1");
        }

        // A window the desktop started: the login shell's environment
        expect(t, "login wanted", istr(a, loginwanted("/usr/bin:/bin:/usr/sbin:/sbin")), "1");
        expect(t, "login not wanted", istr(a, loginwanted("/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin")), "0");
        Slice<Str> la = loginargv(a, "/bin/zsh");
        expect(t, "login argv", istr(a, la.len==5 && la[0]=="/bin/zsh" && la[1]=="-l" &&
               la[2]=="-i" && la[3]=="-c" && find(la[4], "/usr/bin/env -0")>0), "1");
        expect(t, "login argv fish", istr(a, loginargv(a, "/opt/homebrew/bin/fish").len), "5");
        expect(t, "login argv csh", istr(a, loginargv(a, "/bin/tcsh").len), "0");
        expect(t, "login argv nu", istr(a, loginargv(a, "/opt/homebrew/bin/nu").len), "0");
        expect(t, "login argv relative", istr(a, loginargv(a, "zsh").len), "0");
        expect(t, "login argv empty", istr(a, loginargv(a, "").len), "0");

        u8 printed[] = "Welcome!\n--prospero-login-environment--PATH=/opt/homebrew/bin:/usr/bin\0"
                       "PWD=/\0SHLVL=2\0_=/usr/bin/env\0MULTI=a\nb\0bad name=x\0=x\0"
                       "1X=y\0PROSPERO_RESOLVING_ENVIRONMENT=1\0EMPTY=\0X_1=z\0"
                       "--prospero-login-environment--trailing";
        Slice<Str> le = loginenv(a, {printed, countof(printed)-1});
        Buf lb(a, 1024);
        for (iz i = 0; i < le.len; i++) {
            print(&lb, le[i]);
            putbyte(&lb, '|');
        }
        expect(t, "login env", finish(&lb), "PATH=/opt/homebrew/bin:/usr/bin|MULTI=a\nb|EMPTY=|X_1=z|");
        u8 cutoff[] = "--prospero-login-environment--PATH=/x\0";
        expect(t, "login env cut off", istr(a, loginenv(a, {cutoff, countof(cutoff)-1}).len), "0");
        expect(t, "login env no marks", istr(a, loginenv(a, "PATH=/x").len), "0");

        ToolEnv te = {};
        te.shell.path = "C:\\bb\\busybox.exe";
        te.shell.kind = SHELL_BUSYBOX;
        te.windows    = 1;
        ShellCmd c = shellcmd(a, &te.shell, te.windows, "ls -l");
        expect(t, "busybox argv", istr(a, c.argv.len==4 && c.argv[1]=="sh" && c.argv[3]=="ls -l"), "1");
        te.shell.path = "C:\\Windows\\System32\\cmd.exe";
        te.shell.kind = SHELL_CMD;
        c = shellcmd(a, &te.shell, te.windows, "dir \"a b\" & echo %X%");
        expect(t, "cmd line", c.cmdline,
               "\"C:\\Windows\\System32\\cmd.exe\" /d /s /c \"dir \"a b\" & echo %X%\"");
        expect(t, "cmd description, chosen", istr(a, find(shelldesc(a, &te), "No POSIX shell")<0 &&
               find(shelldesc(a, &te), "use cmd syntax")>0), "1");
        te.shell.fallback = 1;
        expect(t, "cmd description, fallen back", istr(a, find(shelldesc(a, &te), "No POSIX shell")>0), "1");
        te.shell = {};
        te.shell.path = "C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        te.shell.kind = SHELL_PS;
        c = shellcmd(a, &te.shell, te.windows, "echo \"a b\"; exit 3");
        expect(t, "ps argv", istr(a, c.argv.len==8 && c.argv[0]==te.shell.path &&
               c.argv[5]=="Bypass" && c.argv[6]=="-Command" && !c.cmdline.len), "1");
        expect(t, "ps env", c.env, "PROSPERO_COMMAND=echo \"a b\"; exit 3");
        expect(t, "ps boot quoting", istr(a, find(c.argv[7], "\"")<0), "1");
        expect(t, "ps description", istr(a, find(shelldesc(a, &te), "no && or ||")>0), "1");
        te.shell.path = "/usr/bin/pwsh";
        te.shell.kind = SHELL_PWSH;
        te.windows    = 0;
        c = shellcmd(a, &te.shell, te.windows, "ls");
        expect(t, "pwsh argv", istr(a, c.argv.len==6 && c.argv[4]=="-Command"), "1");
        expect(t, "pwsh description", istr(a, find(shelldesc(a, &te), "PowerShell 7")>0 &&
               find(shelldesc(a, &te), "no &&")<0), "1");

        // A POSIX sh is said to be one by its name; on Windows, by what
        // it is, its paths
        struct { Str path; i32 flavor; Str has; Str hasnt; } sh[] = {
            {"/bin/sh",                        FLAVOR_NONE,    "/bin/sh -c (a POSIX shell). Each", "busybox"},
            {"/usr/bin/zsh",                   FLAVOR_NONE,    "/usr/bin/zsh -c. Each", "POSIX shell"},
            {"C:\\w64devkit\\bin\\sh.exe",     FLAVOR_BUSYBOX, "sh.exe -c, w64devkit's shell, with the usual Unix tools. Write POSIX sh", "not bash"},
            {"C:\\w64devkit\\bin\\sh.exe",     FLAVOR_BUSYBOX, "/c/x and /cygdrive/c/x do not exist", "(a POSIX"},
            {"C:\\msys64\\usr\\bin\\bash.exe", FLAVOR_MSYS,    "an MSYS2 shell", "do not exist"},
            {"C:\\msys64\\usr\\bin\\bash.exe", FLAVOR_MSYS,    "cygpath -m prints", "/cygdrive/c/x"},
            {"C:\\cygwin64\\bin\\bash.exe",    FLAVOR_CYGWIN,  "drives as /cygdrive/c/x", "MSYS2"},
            {"/bin/bash",                      FLAVOR_BASH3,   "/bin/bash -c, macOS's own bash, version 3.2", "POSIX shell"},
            {"/bin/bash",                      FLAVOR_BASH3,   "no associative arrays (declare -A), mapfile", "cygpath"},
            {"/opt/homebrew/bin/bash",         FLAVOR_NONE,    "/opt/homebrew/bin/bash -c. Each", "3.2"},
            {"/bin/zsh",                       FLAVOR_ZSH,     "/bin/zsh -c, zsh, not bash: a glob", "POSIX shell"},
            {"/bin/zsh",                       FLAVOR_ZSH,     "arrays count from 1", "3.2"},
        };
        for (iz i = 0; i < countof(sh); i++) {
            te.shell        = {};
            te.shell.path   = sh[i].path;
            te.shell.kind   = SHELL_SH;
            te.shell.flavor = sh[i].flavor;
            Str desc = shelldesc(a, &te);
            expect(t, concat(a, "sh description has: ", sh[i].has),
                   istr(a, find(desc, sh[i].has)>=0), "1");
            expect(t, concat(a, "sh description lacks: ", sh[i].hasnt),
                   istr(a, find(desc, sh[i].hasnt)<0), "1");
        }
        te.shell        = {};
        te.shell.path   = "C:\\bb\\busybox.exe";
        te.shell.kind   = SHELL_BUSYBOX;
        te.shell.flavor = FLAVOR_BUSYBOX;
        expect(t, "busybox description", istr(a, find(shelldesc(a, &te),
               "busybox.exe sh -c, busybox-w32's ash with the usual Unix tools "
               "built in. It is not bash: write POSIX sh")>0), "1");

        // A login shell, and a description from its section
        te.shell.login = 1;
        c = shellcmd(a, &te.shell, 1, "ls");
        expect(t, "busybox login argv", istr(a, c.argv.len==5 && c.argv[1]=="sh" &&
               c.argv[2]=="-l" && c.argv[3]=="-c"), "1");
        te.shell.kind = SHELL_SH;
        te.shell.path = "/bin/bash";
        c = shellcmd(a, &te.shell, 0, "ls");
        expect(t, "sh login argv", istr(a, c.argv.len==4 && c.argv[1]=="-l"), "1");
        te.shell.path = "C:\\Windows\\System32\\cmd.exe";
        te.shell.kind = SHELL_CMD;
        c = shellcmd(a, &te.shell, 1, "dir");
        expect(t, "cmd login line", c.cmdline,
               "\"C:\\Windows\\System32\\cmd.exe\" /s /c \"dir\"");
        te.shell.path = "/usr/bin/pwsh";
        te.shell.kind = SHELL_PWSH;
        c = shellcmd(a, &te.shell, 0, "ls");
        expect(t, "pwsh login argv", istr(a, c.argv.len==5 && c.argv[2]=="-NonInteractive"), "1");
        // WSL: sh run directly, in a distribution or the default one, the
        // section's PATH before the command
        te.shell         = {};
        te.shell.path    = "C:\\Windows\\System32\\wsl.exe";
        te.shell.kind    = SHELL_WSL;
        c = shellcmd(a, &te.shell, 1, "ls \"a b\"");
        expect(t, "wsl argv", istr(a, c.argv.len==7 && c.argv[1]=="--exec" &&
               c.argv[2]=="sh" && c.argv[3]=="-c" && c.argv[4]==Str(wslboot) &&
               c.argv[5]=="sh" && c.argv[6]=="ls \"a b\"" && c.holdin), "1");
        expect(t, "wsl description, default", istr(a, find(shelldesc(a, &te),
               "in its default distribution: use Linux tools")>0 &&
               find(shelldesc(a, &te), "wslpath -m")>0), "1");
        te.shell.distro  = "Debian";
        te.shell.login   = 1;
        te.shell.prelude = "PATH=/x:\"$PATH\"; export PATH; ";
        c = shellcmd(a, &te.shell, 1, "ls");
        expect(t, "wsl distro login argv", istr(a, c.argv.len==10 && c.argv[1]=="-d" &&
               c.argv[2]=="Debian" && c.argv[3]=="--exec" && c.argv[5]=="-l" &&
               c.argv[9]=="PATH=/x:\"$PATH\"; export PATH; ls"), "1");
        expect(t, "wsl description, distro", istr(a, find(shelldesc(a, &te),
               "in its Debian distribution")>0), "1");

        te.shell        = {};
        te.shell.path   = "/bin/zsh";
        te.shell.kind   = SHELL_SH;
        te.shell.desc   = "zsh, with the Homebrew tools";
        expect(t, "description, period added", istr(a, find(shelldesc(a, &te),
               "/bin/zsh -c. zsh, with the Homebrew tools. Each")>0), "1");
        te.shell.desc   = "Has GCC!";
        expect(t, "description, own ending", istr(a, find(shelldesc(a, &te),
               "-c. Has GCC! Each")>0), "1");

        // The notices of a shell: switched to by the user, back to the
        // tool's own, and in place of one gone
        {
            Shell pre = {}, now = {}, gone = {};
            pre.name = "sh";   pre.path = "/bin/sh";   pre.kind = SHELL_SH;
            now.name = "zsh";  now.path = "/bin/zsh";  now.kind = SHELL_SH;
            now.desc = "Zsh here";
            expect(t, "shell notice, user", shellnotice(a, &now, &pre, &gone, 1),
                   "The user switched your shell to zsh. It replaces the one the "
                   "shell tool names, whose other rules still hold. Run a command "
                   "with /bin/zsh -c. Zsh here.");
            expect(t, "shell notice, back", shellnotice(a, &pre, &pre, &gone, 1),
                   "The user switched your shell to sh, the one the shell tool "
                   "names, from now on.");
            gone = now;
            expect(t, "shell notice, gone", shellnotice(a, &pre, &pre, &gone, 0),
                   "Your shell, zsh (/bin/zsh), is not found now, so commands run "
                   "in sh, the one the shell tool names, from now on.");
            expect(t, "sameshell", istr(a, sameshell(&pre, &pre)*10 + sameshell(&pre, &now)), "10");
        }

        // bash (builtin): cd carries, and exports too only where the
        // library reports them; on Windows its Unix tools by their
        // flavor, which counts only with a root, or none at all
        {
            struct {
                b32 win; Str tools; Str root; i32 flavor; b32 exports;
                Str has; Str hasnt;
            } bt[] = {
                {0, "", "", FLAVOR_NONE, 0,
                 "Run a command with bash (builtin), Prospero's own bash 5.3 "
                 "(bash -c). Each command starts in the directory the last one "
                 "ended in, but variables don't carry over; a directory outside "
                 "your workspace starts the next one back in the working "
                 "directory.", "exported functions"},
                {0, "", "", FLAVOR_NONE, 1,
                 "ended in, with its exports and exported functions: other "
                 "functions, aliases and unexported variables don't carry over;",
                 ", but variables"},
                {0, "", "", FLAVOR_NONE, 0,
                 "working directory. A <, source, cd or glob reaches only what "
                 "the read tool reads without asking; elsewhere it fails at "
                 "once, saying why, and such a glob ends the command. Run a "
                 "script", "Unix tools"},
                {1, "", "", FLAVOR_NONE, 0,
                 "A <, source, cd or glob reaches only what the read tool", "cygpath -m"},
                {0, "", "", FLAVOR_NONE, 0,
                 "its #! interpreter, and bash or sh as a command is the "
                 "system's own.", "Unix tools"},
                {1, "", "", FLAVOR_NONE, 0,
                 "(sh and bash scripts in this shell), and bash or sh as a "
                 "command is another program, if any. There are no Unix tools "
                 "here: no ls, grep or sed", "Its Unix tools"},
                {1, "", "", FLAVOR_NONE, 0,
                 "/ is the root of the drive it starts on, which a cd to "
                 "another drive changes.", "cygpath"},
                {1, "C:/Git/usr/bin", "C:/Git/usr/bin", FLAVOR_MSYS, 0,
                 "Its Unix tools are in C:/Git/usr/bin, MSYS2's, as Git Bash "
                 "has them. It names drives as /c/x, as they do.", "no ls"},
                {1, "C:/Git/usr/bin", "C:/Git/usr/bin", FLAVOR_MSYS, 0,
                 "like /tmp or ~, what cygpath -m prints.", "/cygdrive"},
                {1, "C:/cygwin64/bin", "C:/cygwin64/bin", FLAVOR_CYGWIN, 0,
                 "Its Unix tools are in C:/cygwin64/bin, Cygwin's. It names "
                 "drives as /c/x, and they as /cygdrive/c/x.", "MSYS2"},
                {1, "C:/w64devkit/bin", "C:/w64devkit/bin", FLAVOR_BUSYBOX, 0,
                 "Its Unix tools are in C:/w64devkit/bin, busybox's (w64devkit), "
                 "with fewer options than GNU's.", "cygpath"},
                {1, "C:/tools", "", FLAVOR_NONE, 0,
                 "Its Unix tools are in C:/tools. It names drives as /c/x. Give "
                 "the file tools Windows paths: C:/x for /c/x.", "no ls"},
                {1, "C:/tools", "", FLAVOR_MSYS, 0,  // not an install's: no root
                 "Its Unix tools are in C:/tools. It names", "MSYS2"},
            };
            for (iz i = 0; i < countof(bt); i++) {
                ToolEnv be = {};
                be.shell.name    = BUILTIN_NAME;
                be.shell.path    = "/exe/prospero";
                be.shell.kind    = SHELL_BUILTIN;
                be.shell.win     = bt[i].win;
                be.shell.tools   = bt[i].tools;
                be.shell.root    = bt[i].root;
                be.shell.flavor  = bt[i].flavor;
                be.shell.exports = bt[i].exports;
                be.windows       = bt[i].win;
                Str desc = shelldesc(a, &be);
                Str name = concat(a, istr(a, i), concat(a, ": ", bt[i].has));
                expect(t, concat(a, "builtin description has ", name),
                       istr(a, find(desc, bt[i].has)>=0), "1");
                expect(t, concat(a, "builtin description lacks ",
                                 concat(a, istr(a, i), concat(a, ": ", bt[i].hasnt))),
                       istr(a, find(desc, bt[i].hasnt)<0), "1");
                // The shared clause says that cd carries, as said above
                expect(t, concat(a, "builtin description, clause ", istr(a, i)),
                       istr(a, find(desc, ". Each command runs in a fresh shell, "
                                    "where the last one ended, as said. There is "
                                    "no input")>0), "1");
                expect(t, concat(a, "builtin description, no fresh cd ", istr(a, i)),
                       istr(a, find(desc, "cd does not carry over")<0), "1");
            }

            // With no builtin anywhere, the shared clause is as it always
            // was, byte for byte, with shells listed or not; with one
            // listed, it says which carries
            Str same = " Each command runs in the working directory, in a fresh "
                       "shell (cd does not carry over). There is no input or "
                       "terminal: use non-interactive flags. GIT_EDITOR is true.";
            Shell sv[3] = {};
            sv[0].name = "sh";  sv[0].path = "/bin/sh";  sv[0].kind = SHELL_SH;
            sv[1].name = "zsh"; sv[1].path = "/bin/zsh"; sv[1].kind = SHELL_SH;
            sv[2].name = BUILTIN_NAME; sv[2].path = "/exe/prospero";
            sv[2].kind = SHELL_BUILTIN;
            ToolEnv pe = {};
            pe.shell = sv[0];
            expect(t, "plain description, shared clause",
                   istr(a, find(shelldesc(a, &pe), concat(a, "(a POSIX shell).", same))>0), "1");
            pe.shells = {sv, 2, 2};
            expect(t, "plain description, shared clause, shells",
                   istr(a, find(shelldesc(a, &pe), concat(a, "(a POSIX shell).", same))>0), "1");
            Shell lv[2] = {sv[0], sv[2]};
            pe.shells = {lv, 2, 2};
            Str ld = shelldesc(a, &pe);
            expect(t, "plain description, builtin listed",
                   istr(a, find(ld, "(a POSIX shell). Each command runs in the working "
                                "directory, in a fresh shell (cd does not carry over, "
                                "but in bash (builtin)). There is no input")>0 &&
                           find(ld, "(cd does not carry over).")<0 &&
                           find(ld, "\n- bash (builtin): Run a command with bash "
                                "(builtin), Prospero's own bash 5.3 (bash -c). Each "
                                "command starts in the directory the last one ended "
                                "in")>0), "1");

            // The builtin first, with another listed: cd carries only in it,
            // which the listed one's own entry never says
            Shell bv[2] = {sv[2], sv[1]};
            ToolEnv bo = {};
            bo.shell  = sv[2];
            bo.shells = {bv, 2, 2};
            Str bd = shelldesc(a, &bo);
            expect(t, "builtin description, others listed",
                   istr(a, find(bd, ". Each command runs in a fresh shell, in bash "
                                "(builtin) where the last one there ended, as said, "
                                "and in another shell in the working directory (cd "
                                "does not carry over). There is no input")>0 &&
                           find(bd, "where the last one ended, as said.")<0), "1");
            bo.shells = {bv, 1, 1};
            expect(t, "builtin description, alone listed",
                   istr(a, find(shelldesc(a, &bo), "where the last one ended, as "
                                "said. There is no input")>0), "1");

            // Two builtins are the same shell by name, wherever Prospero is
            Shell moved = sv[2];
            moved.path  = "/new/prospero";
            Shell other = sv[2];
            other.name  = "mine";
            expect(t, "sameshell, builtin", istr(a, sameshell(&sv[2], &moved)*100 +
                   sameshell(&sv[2], &other)*10 + sameshell(&sv[2], &sv[0])), "100");

            // Notices: a builtin not in this build, by its name and not
            // its path, the default in its place; switching away from it,
            // the cd rule as it now is; switching to it, its own
            Shell none = {};
            expect(t, "shell notice, builtin gone",
                   shellnotice(a, &sv[0], &sv[2], &sv[2], 0),
                   "Your shell, bash (builtin), is not in this build of Prospero, "
                   "so commands run in sh. It replaces the one the shell tool "
                   "names, whose other rules still hold. Run a command with "
                   "/bin/sh -c (a POSIX shell). Each command starts in the working "
                   "directory: cd does not carry over.");
            expect(t, "shell notice, builtin gone, back",
                   shellnotice(a, &sv[0], &sv[0], &sv[2], 0),
                   "Your shell, bash (builtin), is not in this build of Prospero, "
                   "so commands run in sh, the one the shell tool names, from now on.");
            expect(t, "shell notice, from builtin",
                   shellnotice(a, &sv[1], &sv[2], &none, 1),
                   "The user switched your shell to zsh. It replaces the one the "
                   "shell tool names, whose other rules still hold. Run a command "
                   "with /bin/zsh -c. Each command starts in the working "
                   "directory: cd does not carry over.");
            Str to = shellnotice(a, &sv[2], &sv[0], &none, 1);
            expect(t, "shell notice, to builtin",
                   istr(a, startswith(to, "The user switched your shell to bash "
                                      "(builtin). It replaces the one the shell "
                                      "tool names, whose other rules still hold. "
                                      "Run a command with bash (builtin)") &&
                           find(to, "Each command starts in the directory the "
                                "last one ended in")>0 &&
                           find(to, "cd does not carry over")<0), "1");
            // From a builtin to a shell the tool lists: the tool said that
            // cd carries, so the notice must say it no longer does
            Shell bl[2] = {sv[2], sv[1]};
            Str  fl = shellnotice(a, &sv[1], &sv[2], &none, 1, {bl, 2, 2});
            expect(t, "shell notice, from builtin to listed",
                   istr(a, startswith(fl, "The user switched your shell to zsh, one "
                                      "of the shells the shell tool lists") &&
                           find(fl, "cd does not carry over")>0), "1");
        }

        Slice<Str> ev = {};
        ev = push(a, ev, Str("Path=C:\\x"));
        ev = push(a, ev, Str("A=1"));
        ev = envset(a, ev, "PATH", "C:\\y", 1);
        ev = envset(a, ev, "B", "2", 1);
        expect(t, "envset windows", istr(a, ev.len==3 && ev[0]=="PATH=C:\\y" &&
               ev[2]=="B=2"), "1");
        ev = envset(a, ev, "a", "3", 0);
        expect(t, "envset posix is exact", istr(a, ev.len==4 && ev[1]=="A=1"), "1");
        Slice<Str> eh = envhome(a, ev, "C:\\Users\\me", 1);
        expect(t, "envhome", eh.len==5 ? eh[4] : Str{}, "HOME=C:\\Users\\me");
        expect(t, "envhome posix", istr(a, envhome(a, ev, "/home/me", 0).len), "4");
        eh = envset(a, ev, "home", "D:\\h", 1);
        expect(t, "envhome kept", istr(a, envhome(a, eh, "C:\\x", 1).len), "5");
        te.windows   = 1;
        te.jobtimeout = 90;
        te.jobmax     = 3600;
        Str desc = shelldesc(a, &te);
        expect(t, "job limits described", istr(a, find(desc, "stopped after 90 seconds")>0 &&
               find(desc, "at most 60 minutes")>0), "1");
    }

    // Tools JSON: byte-stable, and valid
    {
        ToolEnv te = {};
        te.shell.path = "/bin/sh";
        Str     j1 = tooljson(a, &te);
        Str     j2 = tooljson(a, &te);
        JsonDoc d  = jsonparse(a, j1);
        expect(t, "tooljson stable", istr(a, j1 == j2), "1");
        expect(t, "tooljson valid", istr(a, d.ok*100 + jsonlen(d.root)), istr(a, 100+TOOL_COUNT));
        Json *todo = jsonget(jsonget(jsonat(d.root, TOOL_TODO), "function"), "parameters");
        Json *item = jsonget(jsonget(jsonget(todo, "properties"), "todos"), "items");
        expect(t, "todo schema", jsonstr(jsonget(item, "type")), "object");
        expect(t, "todo nothing required", istr(a, jsonlen(jsonget(todo, "required"))), "0");

        // The edit tool in each format: its own parameters
        static Str const want[] = {
            "path old_string new_string replace_all ", "patch ", "path tag edits ",
        };
        for (i32 f = 0; f < EDIT_COUNT; f++) {
            ToolEnv ef = te;
            ef.edit = f;
            JsonDoc e  = jsonparse(a, tooljson(a, &ef));
            Json   *pp = jsonget(jsonget(jsonget(jsonat(e.root, TOOL_EDIT), "function"),
                                         "parameters"), "properties");
            Buf ps(a, 64);
            for (Json *p = pp->child; p; p = p->next) {
                print(&ps, p->key);
                putbyte(&ps, ' ');
            }
            expect(t, "edit schema", concat(a, istr(a, e.ok), finish(&ps)), concat(a, "1", want[f]));
        }
        {
            ToolEnv ef = te;
            ef.edit = EDIT_HASHLINE;
            JsonDoc e  = jsonparse(a, tooljson(a, &ef));
            Json   *ed = jsonget(jsonget(jsonget(jsonget(jsonat(e.root, TOOL_EDIT), "function"),
                                         "parameters"), "properties"), "edits");
            Json   *op = jsonget(jsonget(jsonget(ed, "items"), "properties"), "op");
            expect(t, "hashline ops", istr(a, jsonlen(jsonget(op, "enum"))), "3");
        }

        // A role's tools only, and the task tool's roles
        te.deny     = tooldeny("read glob task");
        te.roles    = "\n- explore: reads";
        te.roleenum = "\"enum\":[\"explore\",\"general\"]";
        JsonDoc r   = jsonparse(a, tooljson(a, &te));
        Buf     names(a, 128);
        for (Json *f = r.root->child; f; f = f->next) {
            print(&names, jsonstr(jsonget(jsonget(f, "function"), "name")));
            putbyte(&names, ' ');
        }
        expect(t, "tooljson for a role", istr(a, r.ok), "1");
        expect(t, "tooljson role tools", finish(&names), "read glob task ");
        Json *task = jsonget(jsonat(r.root, 2), "function");
        Json *role = jsonget(jsonget(jsonget(task, "parameters"), "properties"), "role");
        expect(t, "task roles enum", istr(a, jsonlen(jsonget(role, "enum"))), "2");
        expect(t, "task roles described", istr(a, find(jsonstr(jsonget(task, "description")),
               "Roles:\n- explore: reads")>0), "1");
        Json *props = jsonget(jsonget(task, "parameters"), "properties");
        expect(t, "task no hosts", istr(a, jsonget(props, "host")->type==JSON_MISSING &&
               jsonget(props, "cwd")->type==JSON_MISSING &&
               find(jsonstr(jsonget(task, "description")), "Hosts:")<0), "1");

        // With hosts: listed, and host and cwd offered
        te.hosts = "\n- deb: Linux (WSL) on this machine";
        JsonDoc h = jsonparse(a, tooljson(a, &te));
        Json *ht  = jsonget(jsonat(h.root, 2), "function");
        Json *hp  = jsonget(jsonget(ht, "parameters"), "properties");
        expect(t, "task hosts params", istr(a, jsonget(hp, "host")->type==JSON_OBJECT &&
               jsonget(hp, "cwd")->type==JSON_OBJECT), "1");
        Str hd = jsonstr(jsonget(ht, "description"));
        expect(t, "task hosts described", istr(a, endswith(hd, "\nHosts: a subagent runs "
               "here unless host names one of these. There it works under that host's "
               "own settings and permissions, in cwd, and only its report comes back; "
               "role and model are that host's.\n- deb: Linux (WSL) on this machine")), "1");
        te.hosts = {};

        // In a git repository: worktree offered, and told of; else not
        expect(t, "task no worktree", istr(a, jsonget(props, "worktree")->type==JSON_MISSING &&
               find(jsonstr(jsonget(task, "description")), "worktree")<0), "1");
        te.wt = 1;
        JsonDoc w  = jsonparse(a, tooljson(a, &te));
        Json   *wt = jsonget(jsonat(w.root, 2), "function");
        Json   *wp = jsonget(jsonget(wt, "parameters"), "properties");
        Str     wd = jsonstr(jsonget(wt, "description"));
        expect(t, "task worktree param", jsonstr(jsonget(jsonget(wp, "worktree"), "type")),
               "boolean");
        expect(t, "task worktree described", istr(a, find(wd, "Subagents share your files, "
               "unless given worktree true, which makes each its own git worktree and "
               "branch (Worktrees, below): never")>0 && find(wd, "\nWorktrees: with "
               "worktree true,")>0 && find(wd, "make none yourself (no git worktree "
               "add)")>0 && find(wd, "git init and commit first")>0), "1");
        expect(t, "task worktree param made", jsonstr(jsonget(jsonget(wp, "worktree"),
               "description")), "Run it in a new git worktree and branch of its own, "
               "made for it: make none yourself");
        te.wt = 0;

        // With shells to pick: the shell tool lists them, and takes one
        // last, by its enum; else, no shell parameter
        te.deny = tooldeny("shell");
        JsonDoc ns = jsonparse(a, tooljson(a, &te));
        Json   *np = jsonget(jsonget(jsonget(jsonat(ns.root, 0), "function"),
                                     "parameters"), "properties");
        expect(t, "shell no shells", istr(a, ns.ok && jsonget(np, "shell")->type==JSON_MISSING), "1");
        Shell sv[2] = {};
        sv[0].name = "sh";  sv[0].path = "/bin/sh";  sv[0].kind = SHELL_SH;
        sv[1].name = "zsh"; sv[1].path = "/bin/zsh"; sv[1].kind = SHELL_SH;
        sv[1].desc = "With Homebrew";
        te.shells    = {sv, 2, 2};
        te.shellenum = "\"enum\":[\"sh\",\"zsh\"]";
        JsonDoc ss = jsonparse(a, tooljson(a, &te));
        Json   *sf = jsonget(jsonat(ss.root, 0), "function");
        Json   *sp = jsonget(jsonget(sf, "parameters"), "properties");
        Json   *last = 0;
        for (Json *k = sp->child; k; k = k->next) {
            last = k;
        }
        expect(t, "shell shells params", istr(a, ss.ok && last && last->key=="shell" &&
               jsonlen(jsonget(last, "enum"))==2), "1");
        expect(t, "shell shells described", istr(a, endswith(jsonstr(jsonget(sf, "description")),
               "\n\nShells: by default commands run in sh, as above. Give shell to "
               "run one in another:\n- zsh: Run a command with /bin/zsh -c. With "
               "Homebrew.")), "1");
        expect(t, "shell notice, listed", shellnotice(a, &sv[1], &sv[0], &sv[0]+0, 1, te.shells),
               "Your shell, sh (/bin/sh), is not found now, so commands run in zsh, "
               "one of the shells the shell tool lists, for commands that name none "
               "from now on.");
        Shell none = {};
        expect(t, "shell notice, listed by the user", shellnotice(a, &sv[1], &sv[0], &none, 1, te.shells),
               "The user switched your shell to zsh, one of the shells the shell tool "
               "lists, for commands that name none from now on.");
        te.shells    = {};
        te.shellenum = {};
        te.deny      = tooldeny("read glob task");
        Str sys = systemprompt(a, "/w", &te);
        expect(t, "system prompt for a role", istr(a, find(sys, "grep and glob")<0 &&
               find(sys, "another session")<0), "1");
    }

    // Questions to the user (ask_user)
    {
        Str  qs   = R"j({"questions":[{"question":"Which?","header":"DB",)j"
                    R"j("options":["PostgreSQL (Recommended)",{"label":"SQLite",)j"
                    R"j("description":"A file"},"Other"]},{"question":"And?",)j"
                    R"j("header":"Feat","multiSelect":true,"options":[)j"
                    R"j({"label":"A","recommended":true},{"label":"B","recommended":"true"}]}]})j";
        Args q = parseargs(a, TOOL_ASKUSER, qs, EDIT_REPLACE);
        expect(t, "ask parsed", istr(a, q.issues.len*100 + q.questions.len*10 +
                                        q.questions[0].opts.len), "22");
        expect(t, "ask recommended by label", istr(a, q.questions[0].opts[0].rec*10 +
               q.questions[0].opts[1].rec), "10");
        expect(t, "ask label cut", q.questions[0].opts[0].label, "PostgreSQL");
        expect(t, "ask multi", istr(a, q.questions[1].multi*10 + q.questions[1].opts[1].rec), "11");
        Args one = parseargs(a, TOOL_ASKUSER, R"j({"questions":"{\"question\":\"Q\",\"header\":\"H\",\"options\":[\"x\",\"y\"]}"})j", EDIT_REPLACE);
        expect(t, "ask one object in a string", istr(a, one.questions.len*10 + one.issues.len), "10");

        struct { Str raw; Str want; } bad[] = {
            {"{}", "questions: required array is missing; "},
            {R"j({"questions":[]})j", "questions: must hold 1 to 4 questions; "},
            {R"j({"questions":[{"question":"Q","header":"H","options":["x"]}]})j",
             "questions[0].options: must be 2 to 4 alternatives; "},
            {R"j({"questions":[{"question":"Q","header":"H","options":["x","Other"]}]})j",
             "questions[0].options: must be 2 to 4 alternatives besides Other, which "
             "the user always has: leave it out; "},
            {R"j({"questions":[{"question":"Q","header":"H","options":["x","X"]}]})j",
             "questions[0].options[1].label: repeats another option's label; "},
            {R"j({"questions":[{"question":"","header":"","options":["x","y"]}]})j",
             "questions[0].question: must be a non-empty string; questions[0].header: "
             "must be a non-empty string, a word or two; "},
            {R"j({"questions":[{"question":"Q","header":"H","options":["x (Recommended)",)j"
             R"j({"label":"y","recommended":true}]}]})j",
             "questions[0].options: recommend at most one option, unless multi_select; "},
        };
        for (iz i = 0; i < countof(bad); i++) {
            expect(t, "ask issues", argsshow(a, TOOL_ASKUSER, bad[i].raw), bad[i].want);
        }
        Str five = R"j({"questions":[)j";
        for (i32 i = 0; i < 5; i++) {
            five = concat(a, five, i ? Str(",") : Str(""));
            five = concat(a, five, R"j({"question":"Q","header":"H","options":["x","y"]})j");
        }
        five = concat(a, five, "]}");
        expect(t, "ask too many", istr(a, find(argsshow(a, TOOL_ASKUSER, five), "too many")>=0), "1");

        // Answers
        auto check = [&](Str raw, b32 allow) {
            JsonDoc d = jsonparse(a, raw.len ? raw : Str("null"));
            Json   *j = raw.len ? d.root : jsonget(d.root, "none");
            QCheck  c = checkanswers(a, q.questions, j, allow);
            if (c.err.len) {
                return c.err;
            }
            Buf      b(a, 256);
            JsonOut  w = {&b};
            putanswers(&w, &c.qa);
            return concat(a, c.qa.dflt ? Str("dflt ") : Str(""), finish(&b));
        };
        expect(t, "answers", check(R"j([{"pick":[1]},{"pick":[0,1],"text":" more "}])j", 1),
               R"j([{"pick":[1]},{"pick":[0,1],"text":"more"}])j");
        expect(t, "answers default", check({}, 1), R"j(dflt [{"pick":[0]},{"pick":[0,1]}])j");
        expect(t, "answers skip", check({}, 0), "[]");
        expect(t, "answers on a skip", check(R"j([])j", 0),
               "a skip takes no answers: send words of your own as its note");
        expect(t, "answers count", check(R"j([{"pick":[0]}])j", 1),
               "answers must have one {pick, text} for each of the 2 questions");
        expect(t, "answers range", check(R"j([{"pick":[2]},{"pick":[0]}])j", 1),
               "answers[0]: pick holds an index that names no option");
        expect(t, "answers twice", check(R"j([{"pick":[0]},{"pick":[1,1]}])j", 1),
               "answers[1]: pick names an option twice");
        expect(t, "answers single", check(R"j([{"pick":[0,1]},{"pick":[0]}])j", 1),
               "answers[0]: this question takes one answer: pick one option");
        expect(t, "answers both", check(R"j([{"pick":[0],"text":"x"},{"pick":[0]}])j", 1),
               "answers[0]: this question takes one answer: pick an option or give text, not both");
        expect(t, "answers none", check(R"j([{"pick":[0]},{"text":" "}])j", 1),
               "answers[1]: no answer: pick an option or give text");

        expect(t, "ask detail", istr(a, find(questiondetail(a, q.questions), "Which?")>=0 &&
               find(questiondetail(a, q.questions), "Allow takes the recommended")>=0), "1");

        // Never with "*" or "default", only by name
        expect(t, "ask in no list", istr(a, (tooldeny("*") & TOOL_ASKMASK) != 0 &&
               (tooldeny("default") & TOOL_ASKMASK) != 0 &&
               (tooldeny("read ask_user") & TOOL_ASKMASK) == 0), "1");
        ToolEnv qe = {};
        qe.deny = TOOL_OFFMASK;
        Str with = systemprompt(a, "/w", &qe);
        qe.deny |= TOOL_ASKMASK;
        Str without = systemprompt(a, "/w", &qe);
        expect(t, "ask in the system prompt", istr(a, find(with, "ask with ask_user")>=0 &&
               find(without, "cannot answer questions")>=0 && find(without, "ask_user")<0), "1");

        // File links, only where asked for, as the last guideline but for
        // the Run button's, which needs read_terminal too
        ToolEnv re   = qe;
        re.deny     |= TOOL_TERMMASK;
        Str links  = systemprompt(a, "/w", &re, 0, 1);
        Str bullet = "- When you mention files in replies, link them in Markdown";
        iz  at     = find(links, bullet);
        expect(t, "file links in the system prompt", istr(a, at>=0 &&
               find(links, "around a path with spaces.\n\nWorking directory: /w\n")>at &&
               find(with, bullet)<0 && find(without, bullet)<0), "1");
        re.deny &= ~(u32)TOOL_TERMMASK;
        Str run    = "- When the user must run a command themselves";
        Str runs   = systemprompt(a, "/w", &re, 0, 1);
        expect(t, "run blocks in the system prompt",
               istr(a, find(runs, run)>find(runs, bullet) &&
                       find(runs, "(sh, bash, or zsh)")>=0 &&
                       find(systemprompt(a, "/w", &re, 0, 0), run)<0 && find(links, run)<0), "1");
        re.windows = 1;
        expect(t, "run blocks on Windows",
               istr(a, find(systemprompt(a, "/w", &re, 0, 1), "(powershell, cmd, or sh)")>=0), "1");
        expect(t, "ask alias", istr(a, find(unknowntool(a, "AskUserQuestion", TOOL_ASKMASK),
                                            "cannot ask the user")>=0), "1");
        expect(t, "ask in tooljson", istr(a, find(tooljson(a, &qe), "\"ask_user\"")<0), "1");
        qe.deny &= ~(u32)TOOL_ASKMASK;
        expect(t, "ask in tooljson offered", istr(a, find(tooljson(a, &qe), "\"ask_user\"")>=0), "1");
    }

    // Todo lists
    {
        Slice<TodoItem> old = {}, now = {};
        TodoItem x = {"write", TODO_ACTIVE}, y = {"test", TODO_PENDING};
        old = push(a, old, x);
        old = push(a, old, y);
        expect(t, "todoshow", todoshow(a, old),
               "Todo list, 0 of 2 done; in progress: write.\n");
        expect(t, "todoleft", todoleft(a, old), "[>] write\n[ ] test\n");
        expect(t, "todoshow empty", todoshow(a, now), "The todo list is empty now.");
        {
            Slice<TodoItem> one = {};
            TodoItem s1 = {"Write the lexer.", TODO_ACTIVE};
            one = push(a, one, s1);
            expect(t, "todoshow one period", todoshow(a, one),
                   "Todo list, 0 of 1 done; in progress: Write the lexer.\n");
        }
        expect(t, "todo same", istr(a, todoprogress(old, old)), "0");
        x.status = TODO_DONE;
        y.status = TODO_ACTIVE;
        now = push(a, now, x);
        now = push(a, now, y);
        expect(t, "todo progress", istr(a, todoprogress(old, now)), "1");
        expect(t, "todo left none", istr(a, !todoleft(a, Slice<TodoItem>{}).data), "1");
        Slice<TodoItem> fewer = {};
        fewer = push(a, fewer, old[0]);
        expect(t, "todo fewer", istr(a, todoprogress(old, fewer)), "1");
        Slice<TodoItem> swapped = {};
        TodoItem z = {"test", TODO_ACTIVE}, w = {"write", TODO_PENDING};
        swapped = push(a, swapped, w);
        swapped = push(a, swapped, z);
        expect(t, "todo new active", istr(a, todoprogress(old, swapped)), "1");
        Slice<TodoItem> alldone = {};
        TodoItem d1 = {"write", TODO_DONE}, d2 = {"test", TODO_DONE};
        alldone = push(a, alldone, d1);
        alldone = push(a, alldone, d2);
        expect(t, "todoshow all done", todoshow(a, alldone), "Todo list, 2 of 2 done.\n");

        // What the summary hides: an item added past open ones, and the
        // item in progress set back by starting another (the "1a" case)
        {
            Slice<TodoItem> three = {};
            TodoItem m1 = {"1. Scaffold", TODO_ACTIVE}, m2 = {"2. Rules", TODO_PENDING},
                     m3 = {"3. Saving", TODO_PENDING};
            three = push(a, three, m1);
            three = push(a, three, m2);
            three = push(a, three, m3);
            Str  json = "{\"add\":[\"1a. part\"],\"start\":\"1a. part\"}";
            Args r    = parseargs(a, TOOL_TODO, json, EDIT_REPLACE);
            Str  err  = {};
            Slice<TodoItem> l = todoapply(a, three, &r, &err);
            expect(t, "todomoved 1a", todomoved(a, three, l, &r),
                   "The added item is at the end, after \"3. Saving\": add puts "
                   "items there. \"1. Scaffold\" is pending again, as one item "
                   "is in progress at a time. To note progress on an item still "
                   "underway, rename it.\n");
            Args r2 = parseargs(a, TOOL_TODO, "{\"done\":[\"1. Scaffold\"]}", EDIT_REPLACE);
            Slice<TodoItem> l2 = todoapply(a, three, &r2, &err);
            expect(t, "todomoved done", istr(a, !todomoved(a, three, l2, &r2).data), "1");
            Args r3 = parseargs(a, TOOL_TODO, "{\"add\":[\"4. Sound\"]}", EDIT_REPLACE);
            Slice<TodoItem> l3 = todoapply(a, alldone, &r3, &err);
            expect(t, "todomoved after done", istr(a, !todomoved(a, alldone, l3, &r3).data), "1");
        }

        // Changes applied to a list, by name
        auto apply = [&](Slice<TodoItem> cur, Str json) -> Str {
            Args r   = parseargs(a, TOOL_TODO, json, EDIT_REPLACE);
            Str  err = {};
            Slice<TodoItem> l = todoapply(a, cur, &r, &err);
            return err.data ? concat(a, "error: ", err) : todolist(a, l);
        };
        Slice<TodoItem> three = {};
        TodoItem p = {"Read the parser", TODO_ACTIVE}, q = {"Fix the bug", TODO_PENDING},
                 u = {"Run tests", TODO_PENDING};
        three = push(a, three, p);
        three = push(a, three, q);
        three = push(a, three, u);
        expect(t, "todo done starts next", apply(three, "{\"done\":[\"Read the parser\"]}"),
               "[x] Read the parser\n[>] Fix the bug (in progress)\n[ ] Run tests\n");
        expect(t, "todo start demotes", apply(three, "{\"start\":\"run tests\"}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[>] Run tests (in progress)\n");
        expect(t, "todo by part", apply(three, "{\"done\":[\"parser\",\"BUG\"]}"),
               "[x] Read the parser\n[x] Fix the bug\n[>] Run tests (in progress)\n");
        expect(t, "todo add remove", apply(three, "{\"add\":[\"Ship\",\"fix  THE bug\"],"
                                                  "\"remove\":\"Run tests\"}"),
               "[>] Read the parser (in progress)\n[ ] Fix the bug\n[ ] Ship\n");
        // #81: an item added and started in one call
        expect(t, "todo add then start", apply(three, "{\"add\":\"Ship it\",\"start\":\"ship it\"}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[ ] Run tests\n[>] Ship it (in progress)\n");
        expect(t, "todo add with status",
               apply(three, "{\"add\":[{\"content\":\"Bisect\",\"status\":\"done\"},"
                            "{\"content\":\"Ship\",\"status\":\"in_progress\"},"
                            "{\"content\":\"Tag\",\"status\":\"in_progress\"},"
                            "{\"content\":\"Announce\"}]}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[ ] Run tests\n[x] Bisect\n"
               "[>] Ship (in progress)\n[ ] Tag\n[ ] Announce\n");
        expect(t, "todo add status, start wins",
               apply(three, "{\"add\":{\"content\":\"Ship\",\"status\":\"in_progress\"},"
                            "\"start\":\"Run tests\"}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[>] Run tests (in progress)\n[ ] Ship\n");
        expect(t, "todo add bad status",
               argsshow(a, TOOL_TODO, "{\"add\":[{\"content\":\"Ship\",\"status\":\"soon\"}]}"),
               "add[0]: status must be pending, in_progress or done; ");
        expect(t, "todo unknown", apply(three, "{\"done\":[\"parser\",\"deploy\"],\"start\":\"the\"}"),
               "error: done: no item \"deploy\"\nstart: more than one item matches \"the\"\n"
               "The list is unchanged:\n[>] Read the parser (in progress)\n[ ] Fix the bug\n"
               "[ ] Run tests\nName items by their text, as listed.");
        expect(t, "todo whole then done",
               apply(three, "{\"todos\":[{\"content\":\"a1\",\"status\":\"pending\"},"
                            "{\"content\":\"b2\",\"status\":\"in_progress\"},"
                            "{\"content\":\"c3\",\"status\":\"in_progress\"}],\"done\":\"b2\"}"),
               "[ ] a1\n[x] b2\n[>] c3 (in progress)\n");
        expect(t, "todo rename in place",
               apply(three, "{\"rename\":[{\"from\":\"fix the bug\",\"to\":\"Fix the lexer bug\"}]}"),
               "[>] Read the parser (in progress)\n[ ] Fix the lexer bug\n[ ] Run tests\n");
        expect(t, "todo rename then done by old name",
               apply(three, "{\"rename\":{\"old\":\"Run tests\",\"new\":\"Run all tests\"},"
                            "\"done\":[\"Read the parser\",\"Run tests\"]}"),
               "[x] Read the parser\n[>] Fix the bug (in progress)\n[x] Run all tests\n");
        expect(t, "todo rename start by new name",
               apply(three, "{\"rename\":[[\"Run tests\",\"Run all tests\"]],\"start\":\"run all tests\"}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[>] Run all tests (in progress)\n");
        expect(t, "todo rename pair as string",
               apply(three, "{\"rename\":\"[\\\"Fix the bug\\\",\\\"Fix it\\\"]\"}"),
               "[>] Read the parser (in progress)\n[ ] Fix it\n[ ] Run tests\n");
        expect(t, "todo rename errors",
               apply(three, "{\"rename\":[{\"from\":\"deploy\",\"to\":\"x\"},"
                            "{\"from\":\"Run tests\",\"to\":\"fix THE bug\"}]}"),
               "error: rename: no item \"deploy\"\nrename: another item is already \"fix THE bug\"\n"
               "The list is unchanged:\n[>] Read the parser (in progress)\n[ ] Fix the bug\n"
               "[ ] Run tests\nName items by their text, as listed.");
        expect(t, "todo rename case only",
               apply(three, "{\"rename\":{\"from\":\"Run tests\",\"to\":\"Run TESTS\"}}"),
               "[>] Read the parser (in progress)\n[ ] Fix the bug\n[ ] Run TESTS\n");
        {
            // An item quoting a command, its name with backslashes doubled
            Slice<TodoItem> q1 = {};
            TodoItem c1 = {"Check printf \"a b\\n\" | ./wc", TODO_ACTIVE};
            q1 = push(a, q1, c1);
            expect(t, "todo extra backslashes",
                   apply(q1, "{\"done\":\"Check printf \\\\\\\"a b\\\\\\\\n\\\\\\\" | ./wc\"}"),
                   "[x] Check printf \"a b\\n\" | ./wc\n");
        }
        // #96: names wrapped in quote marks, the item's own quotes first
        expect(t, "todo quoted start",
               apply(three, "{\"start\":\"\\\"Run tests\\\"\",\"done\":[\"'Read the parser'\"],"
                            "\"remove\":[\"`fix the bug`\"]}"),
               "[x] Read the parser\n[>] Run tests (in progress)\n");
        expect(t, "todo quoted renamed",
               apply(three, "{\"rename\":{\"from\":\"Run tests\",\"to\":\"Run all\"},"
                            "\"start\":\"\\\"Run tests\\\"\"}"),
               "[ ] Read the parser\n[ ] Fix the bug\n[>] Run all (in progress)\n");
        {
            Slice<TodoItem> q2 = {};
            TodoItem e1 = {"\"Run tests\"", TODO_PENDING}, e2 = {"Run tests", TODO_ACTIVE};
            q2 = push(a, q2, e1);
            q2 = push(a, q2, e2);
            expect(t, "todo quoted item exact", apply(q2, "{\"done\":\"\\\"Run tests\\\"\"}"),
                   "[x] \"Run tests\"\n[>] Run tests (in progress)\n");
        }
        expect(t, "todo quoted unknown", apply(three, "{\"done\":\"\\\"deploy\\\"\"}"),
               "error: done: no item \"\"deploy\"\"\nThe list is unchanged:\n"
               "[>] Read the parser (in progress)\n[ ] Fix the bug\n[ ] Run tests\n"
               "Name items by their text, as listed.");
        {
            Args w = parseargs(a, TOOL_TODO, "{\"todos\":[{\"content\":\"Read the parser\","
                "\"status\":\"done\"},{\"content\":\"Fix the bug\",\"status\":\"pending\"},"
                "{\"content\":\"Run tests\",\"status\":\"pending\"}]}", EDIT_REPLACE);
            Args d = parseargs(a, TOOL_TODO, "{\"done\":\"Run tests\"}", EDIT_REPLACE);
            expect(t, "todo resent", istr(a, todoresent(three, &w)*100 + todoresent({}, &w)*10 +
                                             todoresent(three, &d)), "100");
            Args rw = parseargs(a, TOOL_TODO, "{\"todos\":[{\"content\":\"Read the parser\","
                "\"status\":\"done\"},{\"content\":\"Fix the lexer bug\",\"status\":\"pending\"},"
                "{\"content\":\"Run tests\",\"status\":\"pending\"}]}", EDIT_REPLACE);
            Args nw = parseargs(a, TOOL_TODO, "{\"todos\":[{\"content\":\"a\","
                "\"status\":\"done\"},{\"content\":\"b\",\"status\":\"pending\"},"
                "{\"content\":\"Run tests\",\"status\":\"pending\"}]}", EDIT_REPLACE);
            expect(t, "todo reworded", istr(a, todoresent(three, &rw)*10 + todoresent(three, &nw)),
                   istr(a, TODO_REWORDED*10));
        }
        expect(t, "todo first pending starts",
               apply({}, "{\"todos\":[{\"content\":\"a1\",\"status\":\"pending\"}]}"),
               "[>] a1 (in progress)\n");
        expect(t, "todo on empty", apply({}, "{\"done\":\"x\"}"),
               "error: done: no item \"x\"\nThe list is unchanged:\nThe todo list is empty.\n"
               "Name items by their text, as listed.");
    }

    // Job output
    {
        Os *os = newos(a, 1<<20);
        Buf b(a, 1024);
        for (i32 i = 1; i <= 30; i++) {
            print(&b, "line ");
            print(&b, (i64)i);
            print(&b, i==5 ? Str("\x1b[1mbold\x1b[0m\r\n") : Str("\n"));
        }
        os_write(os, *a, "/s/out.log", finish(&b));
        JobLines jl = joblines(os, a, "/s/out.log", JOBLINES_TAIL, 2, 0);
        expect(t, "joblines tail", jl.text, "line 29\nline 30\n");
        expect(t, "joblines tail more", istr(a, jl.before*10 + jl.after), "10");
        jl = joblines(os, a, "/s/out.log", JOBLINES_HEAD, 2, 0);
        expect(t, "joblines head", jl.text, "line 1\nline 2\n");
        expect(t, "joblines head more", istr(a, jl.first*100 + jl.before*10 + jl.after), "101");
        jl = joblines(os, a, "/s/out.log", JOBLINES_AT, 2, 5);
        expect(t, "joblines at", jl.text, "line 5bold\nline 6\n");
        expect(t, "joblines at first", istr(a, jl.first), "5");
        jl = joblines(os, a, "/s/out.log", JOBLINES_AT, 2, 99);
        expect(t, "joblines past", istr(a, jl.count*10 + jl.before), "1");
        jl = joblines(os, a, "/s/none.log", JOBLINES_TAIL, 2, 0);
        expect(t, "joblines none", istr(a, jl.count + jl.text.len), "0");

        Str tail = jobtail(os, a, "/s/out.log");
        expect(t, "jobtail", istr(a, startswith(tail, "line 11\n") &&
               endswith(tail, "line 30\n")), "1");

        ShellEnd e = {};
        e.job     = 3;
        e.timeout = 120;
        ToolOut o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "moved to a job", o.text, "[still running after 2 minutes, so it "
               "continues in the background as job 3. You will be told when it "
               "ends, at your next request after that: do not poll it or wait for "
               "it, but go on with other work, or end your turn if there is nothing "
               "else to do. Use job_output to read more of its output, and job_kill "
               "to stop it]");
        e.resume = 1;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "moved to a job, resumed", o.text, "[still running after 2 minutes, "
               "so it continues in the background as job 3. You will be told when it "
               "ends, and if your turn has ended by then, a new one starts for it: do "
               "not poll it, sleep, or wait for it, but go on with other work, or end "
               "your turn if there is nothing else to do. Use job_output to read more "
               "of its output, and job_kill to stop it]");
        e.resume = 0;
        e.moved = 1;
        e.ms    = 7300;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "moved by the user", o.text, "[the user moved it to the background "
               "after 7.3 s, so it continues as job 3. You will be told when it "
               "ends, at your next request after that: do not poll it or wait for "
               "it, but go on with other work, or end your turn if there is nothing "
               "else to do. Use job_output to read more of its output, and job_kill "
               "to stop it]");
        e.moved      = 0;
        e.nojobtools = 1;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "a job without the job tools", o.text, "[still running after 2 "
               "minutes, so it continues in the background as job 3. You will be "
               "told when it ends, at your next request after that: do not poll it "
               "or wait for it, but go on with other work, or end your turn if there "
               "is nothing else to do.]");
        e = {};
        e.timedout = 1;
        e.nojob    = 1;
        e.timeout  = 5;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "no room for a job", istr(a, find(o.text, "too many background jobs")>0), "1");
        e.direct = 1;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "no room for a command's job", istr(a, find(o.text, "too many background jobs")>0), "1");
        e.nojob = 0;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "a command timed out", o.text, "[timed out after 5 seconds: the "
               "command was killed. Give it less to do at once, as fewer or narrower "
               "paths]");
        e.direct = 0;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "the shell timed out", o.text, "[timed out after 5 seconds: the "
               "command was killed. Run long jobs with a larger timeout, or in "
               "smaller steps]");

        e = {};
        e.ms = 3249;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "exit after", o.text, "[exit code 0, after 3.2 s]");
        e.code = 2;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "failed after", istr(a, o.text=="[exit code 2, after 3.2 s]" && !o.ok), "1");
        e.signal = 9;
        e.ms     = 46;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "signal after", o.text, "[killed by signal 9, after 46 ms]");
        e.limited = 1;
        e.ms      = 41000;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "limit after", o.text, "[the output passed 1 GiB after 41 s, so the "
               "command was killed]");
        e.cancelled = 1;
        e.ms        = 12000;
        o = shellresult(os, a, "/s/none.log", &e);
        expect(t, "cancel after", o.text, "[cancelled by the user after 12 s: the "
               "command was killed]");
    }

    {
        // Measured durations: ms, tenths of a second, then whole seconds
        struct { i64 ms; Str want; } cases[] = {
            {0, "0 ms"}, {46, "46 ms"}, {999, "999 ms"}, {1000, "1 s"},
            {3249, "3.2 s"}, {3250, "3.3 s"}, {59949, "59.9 s"},
            {59950, "1 min 0 s"}, {192000, "3 min 12 s"},
            {3599499, "59 min 59 s"}, {7500000, "2 h 5 min"},
        };
        for (iz i = 0; i < countof(cases); i++) {
            Buf b(a, 64);
            printelapsed(&b, cases[i].ms);
            expect(t, "printelapsed", finish(&b), cases[i].want);
        }
    }
}
