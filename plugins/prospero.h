// prospero.h: the Prospero plugin ABI, for plugins compiled to Wasm
//
// DRAFT: any of it may change. Prospero implements a first part: tool
// call policies, observers, search kinds, tools, skills, and work of a
// plugin's own. It loads a [plugin NAME] of the user's own prospero.ini
// (path, setting.KEY, enabled, fuel, timeout, tool_timeout, memory,
// read, write: see its docs/configuration.md, "Plugins") and
// calls _initialize, prospero_init, prospero_on_tool_call,
// prospero_on_record, prospero_tool, prospero_skill, prospero_service,
// prospero_search_encode, prospero_search_decode and prospero_fini, with
// the imports input, body, reply, reply_body, display, log, json_text,
// json_raw, time, random, sleep, the files' (fs_*), HTTP's (http_*),
// connections' (net_*), the agent's (agent_*), notify, job_read, compact,
// and WASI preview 1's (below). A module importing anything else doesn't
// load, its problem naming the import; the other handlers are not called
// yet, with a log line saying so. The manifest's settings are read, for
// Settings and for init's config, its tools and skills, which the agent
// is offered, and its searches, which [web] search may name. The rest is
// still a design.
//
// Installing one: put NAME.wasm in the plugins folder beside
// prospero.ini (or drop it on Prospero's Settings), set it up from its
// page there, set what it needs, and turn it on.
//
// A plugin is a WebAssembly module (wasm32 or wasm64) that Prospero's
// engine runs in a sandbox (Swashm): it reaches nothing outside its own
// memory but through the functions it imports from Prospero, and it
// runs on fuel, so a stuck loop stops instead of hanging anything. It
// imports from the module "prospero" any of the functions declared
// below, and exports handlers under the names declared below, which
// Prospero calls. A plugin need have only the one handler and the few
// imports it uses.
//
// Build one with clang, freestanding:
//
//     $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o x.wasm x.c
//
// or as a WASI reactor, with a wasi-libc sysroot such as wasi-sdk's:
//
//     $ clang --target=wasm32-wasip1 -mexec-model=reactor -O2 -o x.wasm x.c
//
// Freestanding, memcpy and memset become bulk memory instructions, but
// memcmp, say, is still a call: define it, or don't use it.
// prospero_util.h, beside this header, has what a freestanding plugin
// in C builds on: an arena over the memory, counted strings, and these
// imports wrapped to take and return them. The examples use it.
//
// Or as wasm64, whose memory may pass 4 GiB, freestanding only:
//
//     $ clang --target=wasm64 -O2 -nostdlib -Wl,--no-entry -o x.wasm x.c
//
// There the imports' pointers are 64 bits, and their sizes still the
// 32-bit ints declared here: a size_t in their place doesn't load. WASI
// preview 1 here is wasm32's alone.
//
// Or with CMake: plugins/CMakeLists.txt is a project of its own, which
// builds nothing of Prospero, so a plugin's project can fetch it,
//
//     FetchContent_Declare(prospero URL .../archive/refs/tags/vX.Y.Z.tar.gz
//                          SOURCE_SUBDIR plugins)
//     FetchContent_MakeAvailable(prospero)
//     prospero_add_plugin(myplug SOURCES myplug.c MANIFEST myplug.json)
//
// and gets this header, the flags above, and an install rule that copies
// myplug.wasm into the plugins folder beside prospero.ini. See
// plugins/README.md.
//
// Defining a handler declared here exports it. In other languages,
// import from "prospero" and export the same names with the same types
// (in Rust: #[link(wasm_import_module = "prospero")] extern "C" {...},
// and #[no_mangle] pub extern "C" fn prospero_on_tool_call(...)).
//
// The heart of a tool call policy (recursivegrep left out):
//
//     #include "prospero.h"
//
//     // Refuse recursive greps in the shell, and say what to use.
//     int prospero_on_tool_call(int len)
//     {
//         char cmd[4096];
//         int n = prospero_json_text(PROSPERO_INPUT,
//                                    prospero_lit("/input/command"),
//                                    cmd, (int)sizeof(cmd));
//         if (n<0 || n>(int)sizeof(cmd) || !recursivegrep(cmd, n)) {
//             return PROSPERO_PASS;
//         }
//         static char why[] = "Use the code index instead: cs PATTERN";
//         prospero_reply(why, (int)sizeof(why)-1);
//         return PROSPERO_DENY;
//     }
//
// Calls. Prospero calls a handler with the length of its input, a JSON
// object the handler copies out with prospero_input. Some calls carry a
// body too, raw bytes such as an HTTP response (prospero_body). The
// handler answers with its return value, and with a reply set by
// prospero_reply (and prospero_reply_body), whose meaning each handler
// states. Handlers ignore JSON members they don't know: Prospero adds
// members over time.
//
// Instances. Prospero runs a plugin as instances of its module, each
// with its own memory, and makes one call at a time in each. The main
// instance takes every call but those of prospero_tool, prospero_skill
// and prospero_service, in the order they come. A tool call, or a
// skill's, takes a worker instance of its own, so that a long one holds
// up nothing else: up to 4 at once (1 in a 32-bit engine), made when
// needed and kept for the next call, one idle for a minute let go
// (prospero_fini first). It waits for a free worker, and the wait counts
// against its time. prospero_service, which may wait nearly always, has
// an instance to itself, kept for as long as its calls go well. Every
// instance is initialized alike (prospero_init says which it is); a
// worker that fails, or whose init declines, fails its call alone, and
// the next call gets a new one. They share no memory: state they share
// belongs in files.
//
// Waiting. Some imports wait for work done outside: files, HTTP,
// connections, sleep, and the agent's, which may wait for the user too.
// The plugin's code just waits for the result, as with a blocking call,
// while Prospero sets the instance aside and goes on with everything
// else: a plugin never stops Prospero, only its own instance. The codec
// calls (encode and decode) and prospero_fini may not wait: there,
// imports that would wait return PROSPERO_EBADCALL instead. When a call
// is cancelled (its turn was stopped, its deadline passed, or the plugin
// is being unloaded), the import it waits in returns PROSPERO_ECANCELED,
// though what it asked for may be done all the same (a file written, a
// request sent), and so does every one after it at once, which does
// nothing: return soon, since the call gets at most a million units of
// fuel more. A call that returns in time keeps its instance, as any call
// that returns does, but a prospero_service that returns an error.
//
// Limits. A call runs on fuel, about one unit per Wasm instruction: each
// kind of call has a budget, renewed after each wait, so a call may wait
// on a stream for minutes but can't compute for long between waits.
// Work Prospero does for a call, such as copying and parsing, costs fuel
// too. The user sets the budget in millions ([plugin] fuel, 10 by
// default, or the manifest's "limits"); a recent desktop runs about a billion units a second, and
// the Plugins pane shows what the plugin's calls spend on average. Every
// call but prospero_fini also has a deadline, at which it is cancelled
// (see Waiting): the user's [plugin] timeout (10 s by default, and ten
// times as long to initialize), or for a tool's call, a skill's, and
// prospero_service, tool_timeout (2 minutes by default, its clock
// stopped while the user is asked about a request for the agent). A call
// that judges a tool call counts as PROSPERO_ASK from its deadline on,
// whatever it returns after. A call that traps, runs out of fuel, or
// exits (WASI proc_exit) fails, and so does its instance, whose memory
// may be left inconsistent: the next call gets a new instance,
// initialized again. The plugin's log says why, with a backtrace unless
// it exited. The backtrace names source lines if the module has line info
// (README.md, "Source lines").
//
// Capabilities. The imports a module uses are what it asks to do, and
// Prospero shows them on the plugin's page and in the Plugins pane. The
// files' (fs_*) reach the plugin's own directory, which it may always
// use, and the directories the user grants it in its section of
// prospero.ini: read = DIRS to read there, write = DIRS to read and
// write (DIRS separated by ;). Anywhere else they return
// PROSPERO_EDENIED, as they do for a link that leads out of those: what
// counts is where a path really is. HTTP's (http_*) reach any host, with
// the plugin's own authority, its secret settings put in where a request
// names them, so they're for the servers the plugin is for, not for URLs
// that may come from the model. So do connections (net_*), for what isn't
// HTTP, and nothing asks the user about one: its host must come from a
// setting, or from the plugin itself, and never from the agent.
// The agent's (agent_*) need no grant: they act for the agent, on paths
// and URLs that may come from the model, so they follow the rules of
// the agent's own tools, asking the user where those would, and may
// wait for an answer (see those imports).
//
// Delivered plugins. An engine with no models of its own, on another
// machine or in a container, runs the plugins of the computer whose
// models it uses (unless their sections say remote = no), as that
// computer's prospero.ini has them, the module copied there. There the
// plugin has its own directory on that machine, and no other: read and
// write grant nothing there. Its requests go through the computer,
// which puts in its secrets and takes them out of what comes back, as for
// its own, but only to the hosts that the plugin declares (see Manifest),
// as they may be that machine's own rather than the plugin's; where that engine has no
// network, as in a container without one, they return PROSPERO_EDENIED.
// It has no connections there: prospero_net_open is PROSPERO_EDENIED.
// init's os is that machine's, and its data that directory. The agent's
// imports act for that engine's sessions, on that machine.
//
// Memory. Pointers are addresses in the module's first memory, and a
// length is a signed 32-bit count of bytes. A pointer and length that
// leave the memory are a bug: the call traps. Strings are UTF-8 and
// counted, never null-terminated. A result of unknown length is copied
// out whole or not at all: the import returns the full length, and
// writes the result only if it fits in cap, so call again with room.
//
// A module built for Wasm GC (MoonBit's wasm-gc, for one) may pass any
// pointer instead as a GC array of mutable i8, (array (mut i8)), each
// pointer either way as its import declares it, the length still beside
// it: the bytes are the array's first length, which may not pass its
// end. A null array traps, but as PROSPERO_INPUT's doc, with length -1.
// Its GC heap is capped as one more memory is, by [plugin] memory.
//
// Manifest. An optional custom section named "prospero" holds a JSON
// object that describes the plugin without running it (prospero_manifest
// below embeds one). Every member is optional:
//
//     {
//       "name": "nogrep",             (defaults to the file's name)
//       "version": "1.0",
//       "description": "One line for the plugin list.",
//       "records": ["tool.end"],      (prospero_on_record's records)
//       "tool_calls": ["shell"],      (prospero_on_tool_call's tools)
//       "hosts": ["api.example.com"], (its requests', if delivered)
//       "limits": {"fuel": 1000, "memory": 512,
//                  "timeout": 10, "tool_timeout": "30m"},
//       "settings": {"root": {"description": "...", "type": "string",
//                             "default": "..."}},
//       "tools": [{"name": "...", "description": "...",
//                  "parameters": {JSON Schema}, "readonly": true}],
//       "skills": [{"name": "...", "description": "...",
//                   "tools": ["..."], "hidden": true}],
//       "endpoints": [{"kind": "...", "label": "...", "url": "...",
//                      "secrets": ["key"]}],
//       "searches":  [{"kind": "...", "label": "...", "url": "...",
//                      "secrets": ["key"]}]
//     }
//
// "settings" declares the setting.KEY a plugin reads, by KEY: Settings
// shows a row for each, its "description" as the row's tooltip, of its
// "type" (string, bool, int, number, paths, secret, url, or enum with
// "choices", a list of strings), its "default" in the empty field.
// init's config has the default of each the user left unset or empty,
// so the plugin and Settings agree. A setting.KEY it doesn't declare is
// shown as such. A secret, such as an API key, is set as env:NAME,
// file:PATH or the value itself, and never comes to the plugin: init's
// config leaves it out, init's secrets lists those set, and a request
// names one as {{KEY}} (see prospero_http_open). So does a login on a
// connection (see prospero_net_write), but what the server answers there
// isn't searched for it, so a server that repeats one shows it to the
// plugin.
//
// A url is an http:// or https:// URL, the address of a server the plugin
// connects to, and "hosts" lists those it connects to always, as
// api.github.com: a host name or IP address (an IP address only as
// written), *.DOMAIN for that domain's subdomains, with :PORT for a port
// other than https's, and http:// before one for plain http too. On the
// user's own computer neither limits where requests go. On another
// machine, which a plugin may be delivered to, its requests reach only
// the hosts, by scheme and port, of its url settings, as set or by
// default, and those in "hosts", 64 in all: so declare them, or there
// each is PROSPERO_EDENIED. Older versions take a url for a string, and need the
// host in the [plugin] section's hosts, a key no longer used.
//
// "limits" gives the defaults of the plugin's limits (see Limits), for
// what it normally needs, so that its user needn't set them: what the
// user's [plugin] section sets goes before them, and Prospero's own
// defaults stand for those left out. Each is as the section has it, a
// number or a string: "fuel" in millions, for every call, not only its
// tools'; "memory" in megabytes; "timeout" and "tool_timeout" in seconds,
// or as "30m" or "1h30m". Less than Prospero's default is as good: a
// 32-bit build sets a plugin's whole memory aside, so "memory": 16 leaves
// it room for more plugins. Versions up to 0.27 ignore "limits".
//
// "tools" offers the agent tools, 64 at most, each call run by
// prospero_tool. A name is a word of letters, digits, _ and - (not
// first), up to 64 bytes, other than the agent's own tools', "default",
// and names beginning with mcp__, in any case; one that a [command] of
// the user's has, or a plugin earlier in the file offers, is ignored,
// with a warning. "description" tells the model what the tool does (2
// KiB of it at most), "parameters" is the JSON Schema of its arguments,
// an object (with no properties when left out), and "readonly": true
// says it only reads, so plan mode may run it. A session is offered the
// tools of the user's plugins that aren't turned off, as its role
// allows, and their calls run without asking: turning the plugin on is
// their permission, while what a call does for the agent (agent_*) is
// asked about as the agent's own tools would be. Plugins judge them as
// they judge any call.
//
// "skills" offers the agent skills, 64 at most: instructions for a kind
// of task, as a SKILL.md gives them, such as when and how to use the
// plugin's tools. A session is told of each by its name and description
// alone, and prospero_skill gives the text when the agent loads the
// skill, with its skill tool, or the user does, with /NAME. A name is a
// word of letters, digits, -, _ and . (not - or . first), up to 64
// bytes, other than "prospero", Prospero's own skill, and best not a
// command's, such as compact, which /NAME would run instead. The user's
// own SKILL.md of that name takes its place, and brings the same tools
// (below), but a project's is left out, with a warning, as one named
// prospero is: so pick a name that projects don't use. Two plugins
// offering one name: the first in the file is used. "description" says
// what the skill is for and when to load it, on one line (1 KiB of it at
// most, less in a session with many skills). "hidden": true keeps it
// from the agent, for the user's /NAME alone, as a SKILL.md's
// disable-model-invocation does. The list is fixed, while a text may be
// made anew at each use. [skills] load and a role's skills can't name a
// plugin's, as the system prompt they go in waits for no plugin.
//
// A skill's "tools" names those of the manifest's tools that its text
// explains. Prospero holds them back until the skill is loaded, or
// another that names them: the agent has them from its next request on,
// and keeps them, through a compaction too. So it reads how to use them
// before it can, and a session that never needs them is spared their
// descriptions. Until then the skill's description is all that tells the
// agent of them, so say there what they are for, and a call of one is
// refused; a hidden skill's are the user's to give. A session that began
// before the plugin was turned on gets them the same way, but the
// plugin's other tools only once it is compacted. A subagent, which
// hasn't read the text, begins without them, as does a fork into another
// folder, whose prompt is made anew. A role that names one of them has it
// from the start, as with a lazy MCP server's, and where the skill can't
// be loaded, as when [skills] turns it off, only such a role has it. A
// role that leaves any of them out doesn't have the skill. Tools that
// come late rewrite the prompt cache once, unless the model takes them in
// mid-conversation ([model] inline_tools), so leave a tool with little to
// say out of "tools": it is offered from the start.
//
// Endpoint and search kinds name themselves; "url" is the default for a
// configuration that gives none, and "secrets" the names of the secret
// settings, such as API keys, that requests may use (see the codecs). A
// search kind is a word of a-z, 0-9, - and _, up to 32 bytes, other than
// Prospero's own (none, searxng, exa, keenable, anthropic), which
// [web] search names to use it; "label" names the service to the agent
// and the user ("from Brave Search"), the kind itself without one; its
// "url" is http or https, which [web] url replaces; and its "secrets"
// may name only "key", [web] key. Two plugins offering one kind: the
// first in the file is used.
//
// WASI. A module may also import WASI preview 1's functions, from
// "wasi_snapshot_preview1", so that language runtimes work: a plugin
// built with wasi-libc (clang --target=wasm32-wasip1, as a reactor:
// -mexec-model=reactor), with Rust's std (--target wasm32-wasip1, a
// cdylib) or with Go (GOOS=wasip1 GOARCH=wasm, -buildmode=c-shared)
// loads, and its stdio, clocks, sleeps and allocator work.
// Descriptors 0, 1 and 2 are a terminal: 0 is at its end, and what is
// written to 1 and 2 goes to the log, at info and warn, a line at its
// newline (or at the call's end), 1 KiB at most. clock_time_get gives
// the realtime clock (to the millisecond) and the monotonic one (to the
// microsecond), not the CPU clocks; random_get works; poll_oneoff waits
// for clocks, as sleep does, and for connections, and gives other open
// descriptors ready at once; arguments and the environment are empty; proc_exit fails the call, as
// a trap does ("it exited, with code N"). The rest return ENOSYS, or
// EBADF for a descriptor that isn't open. Prospero runs no _start: a WASI
// command (one built as a program, not a reactor) loads, with a log line
// saying that its runtime and constructors don't start.
//
// WASI's files (fopen, std::fs, os) are those fs_* reaches, in the same
// folders. Open from the start are the plugin's own folder, as "/", so that
// relative paths are in it, and each folder by its full path, that one
// too: those of write, then those of read, on Windows as "/C:/...", and for
// a grant of "/" each folder in it. A path leads nowhere else, by ".." or
// by a link, and a link itself can be listed, read, renamed and removed
// wherever it leads, so that clearing a folder removes only the link. A
// socket, a FIFO or a device is listed too, its type unknown (0), and can be
// removed, but not opened. A folder of more than 16384 entries can't be
// listed (EOVERFLOW), so nor can it be cleared. What is only granted to read
// opens only to read, and the folders themselves can't be renamed or removed.
// On Windows, case doesn't matter in a full path, and it may also begin with
// its drive, "C:/...", where it reaches WASI as it is. "/C:/..." is the safe
// form: a library takes the other for a relative path, which it may join to
// a folder. A share's is "/host/share/...".
//
// An open file is read 64 KiB ahead, so small reads are cheap, never past
// what the plugin wrote since, nor from one call to the next; a write goes
// out as it is made, so buffer small ones, as stdio does. What takes a file
// operation waits as fs_* do, and like them only where a call may wait,
// else it returns ENOTSUP: open a file in init, a tool or the service, not
// in fini or a codec. Files stay open from call to call, up to 64 with the
// folders opened, until the instance ends. A call cancelled gets ECANCELED,
// and a file whose operation was given up meanwhile gives EBUSY until that
// is over. Links can't be made, nor times set (ENOTSUP).
//
// WASI's connections. A handle of prospero_net_open's is a descriptor too, a
// stream socket's, which a language's own library reads and writes: in C
// read, write, recv, send, poll, select, shutdown, close, and fdopen for
// fgets and fprintf; Rust's TcpStream::from_raw_fd; Go's net.FileConn. Both
// ways may be mixed: what one leaves to be read, the other reads next. But
// libraries read ahead, so begin TLS (prospero_net_tls) before the first
// fdopen or the like. A write goes out as it is, no {{NAME}} filled in: a
// login is prospero_net_write's.
//
// It waits as prospero_net_* do, until the call's limit, which gives
// ECANCELED and loses nothing that came. With O_NONBLOCK, what would wait
// returns EAGAIN instead, and a write takes 64 KiB at most and returns before
// that is sent, the next one EAGAIN until it is; a close then waits up to 5
// seconds for it. Where a call may not wait at all (prospero_fini, a codec),
// every read and write returns ENOTSUP, with O_NONBLOCK too, and whatever
// poll says, as prospero_net_* return PROSPERO_EBADCALL: so say goodbye to a
// server before that. After shutdown for reading, what still comes is
// dropped, 4 MiB of it, past which the server waits. poll_oneoff waits
// for any of several, and a clock, and tells how much there is to read, and
// a hangup. A read at its end returns 0, and one after it broke EIO; a write
// after its end, or after shutdown, EPIPE. No connection is accepted
// (ENOSYS), and WASI has no call for a socket's options or its addresses.
// Connections and files are 64 together.
//
// Emscripten. A module built with emcc -sSTANDALONE_WASM loads too.
// Its libc imports from "env" the syscalls WASI lacks, __syscall_NAME
// (removing and renaming files, dup3), which return -ENOSYS, and
// emscripten_notify_memory_growth, which does nothing. Its other env
// imports, which Emscripten leaves for JavaScript to provide (such as
// system()'s _emscripten_system), don't load. Its libc opens no files on
// WASI, so there they are fs_*'s alone.
//
// A component (WASI 0.2) doesn't load, nor does an import of the older
// wasi_unstable, or another of env (what a build left undefined).
//
// Compatibility. Prospero only adds: imports, handlers it calls, JSON
// members, and values where a handler's comment allows. A module that
// imports a function an older Prospero lacks doesn't load, and its log
// names the import. A breaking change would come with a new module name.
//
// This is free and unencumbered software released into the public domain.
#ifndef PROSPERO_H
#define PROSPERO_H

#ifdef __cplusplus
extern "C" {
#endif

#define PROSPERO_ABI 1  // the version in prospero_init's input


// Constants

// Errors, returned by imports as negative values.
enum {
    PROSPERO_OK        =   0,
    PROSPERO_EFAIL     =  -1,   // failed, for a reason not below
    PROSPERO_ENOTFOUND =  -2,   // no such file, member or handle
    PROSPERO_EEXIST    =  -3,   // the file exists (PROSPERO_CREATE)
    PROSPERO_EDENIED   =  -4,   // not granted, or refused by the user
    PROSPERO_ETYPE     =  -5,   // a directory for a file, a JSON number
                                //   for a string, and the like
    PROSPERO_EINVAL    =  -6,   // a malformed path, request or document
    PROSPERO_ELIMIT    =  -7,   // past a limit of Prospero's: size, count
    PROSPERO_EIO       =  -8,   // the file system or the network failed
    PROSPERO_ETIMEOUT  =  -9,   // took too long
    PROSPERO_ECANCELED = -10,   // the call is cancelled: return soon
    PROSPERO_EBADCALL  = -11,   // not possible in this call
};

// prospero_on_tool_call's verdicts. With several plugins, DENY wins,
// then ASK, then ALLOW.
enum {
    PROSPERO_PASS  = 0,     // no opinion: as if the plugin weren't there
    PROSPERO_ALLOW = 1,     // run it, without the asks the call would
                            //   raise: as the user's "yes", once. It
                            //   opens no path the user denied, nor
                            //   Prospero's state directory, and lifts
                            //   none of plan mode's refusals
    PROSPERO_DENY  = 2,     // refuse it: the model gets the reply as why
    PROSPERO_ASK   = 3,     // ask the user first, with the reply as why;
                            //   an unattended session refuses it
};

// prospero_endpoint_decode's result when the response is complete.
enum {
    PROSPERO_DONE = 1,
};

// Log levels.
enum {
    PROSPERO_DEBUG,
    PROSPERO_INFO,
    PROSPERO_WARN,
    PROSPERO_ERROR,
};

// File types, in prospero_Stat.type ("file", "dir" or "other" in JSON).
enum {
    PROSPERO_FILE = 1,
    PROSPERO_DIR,
    PROSPERO_OTHER,
};

// prospero_fs_write's modes.
enum {
    PROSPERO_REPLACE,       // a whole new file, put in place at once: a
                            //   reader sees the old or the new, never a mix
    PROSPERO_APPEND,        // add to the end, making the file if missing
    PROSPERO_CREATE,        // a new file; PROSPERO_EEXIST if one exists
};

// A file's metadata: 24 bytes, size at 0, mtime at 8, type at 16.
typedef struct {
    long long size;         // bytes, for a file
    long long mtime;        // last changed, nanoseconds since 1970 (UTC)
    int       type;         // PROSPERO_FILE, PROSPERO_DIR or PROSPERO_OTHER
    int       reserved;
} prospero_Stat;

// A string literal as the two arguments (pointer and length) that the
// imports take: prospero_log(PROSPERO_INFO, prospero_lit("hello")).
#define prospero_lit(s)     (char *)(s), (int)(sizeof(s) - 1)

// Embed a manifest from a JSON file as the custom section "prospero".
// Use it once, at file scope: prospero_manifest("manifest.json"). The
// assembler looks for the file where the compiler runs, then in the -I
// directories, so build with -I and the source's directory to build from
// anywhere. (#embed would be relative to the source, but clang makes
// a data segment of a global, never a custom section.)
#define prospero_manifest(path) \
    __asm__(".section .custom_section.prospero,\"\",@\n" \
            ".incbin \"" path "\"\n" \
            ".text\n")


#if defined(__wasm__)

#define PROSPERO_IMPORT_(name) \
    __attribute((import_module("prospero"), import_name(#name)))
#define PROSPERO_EXPORT_(name) \
    __attribute((export_name(#name)))


// Imports: the call

// Copy the call's input, a JSON object, into dst, whole or not at all.
// Returns its length, which is also the handler's argument.
PROSPERO_IMPORT_(input)
int prospero_input(void *dst, int cap);

// Copy the call's body, whole or not at all. Returns its length, 0 for a
// call without one. Ask for the length with prospero_body(0, 0).
PROSPERO_IMPORT_(body)
int prospero_body(void *dst, int cap);

// Set the call's reply, replacing any earlier one. Returns 0, or
// PROSPERO_ELIMIT when it's too long. The reply is copied at once.
PROSPERO_IMPORT_(reply)
int prospero_reply(void *src, int len);

// Set the reply's body, as prospero_reply sets the reply: up to 16 MiB,
// else PROSPERO_ELIMIT.
PROSPERO_IMPORT_(reply_body)
int prospero_reply_body(void *src, int len);

// Show the user this Markdown in the tool call's row, in place of the
// reply, which the agent alone reads. Images go as files, ![alt](path),
// a relative path in the plugin's own directory, the only folder they
// load from by themselves. A later call replaces it, and len 0 clears
// it. Only from prospero_tool; else PROSPERO_EBADCALL. Returns 0, or
// PROSPERO_ELIMIT past 64 KiB. The text is copied at once.
PROSPERO_IMPORT_(display)
int prospero_display(void *src, int len);


// Imports: logging, JSON, time

// Add a message to the plugin's log, which the user can read in the
// Plugins pane, and in the state directory's plugins/logs/NAME.log,
// started over at each load. It has Prospero's own lines too, on loading
// and failing. Long messages are cut, and a plugin that logs too much
// has messages dropped, with a count of them in their place. To stop a
// call at a line and step through it, see README.md, "Debugging a
// plugin".
PROSPERO_IMPORT_(log)
void prospero_log(int level, void *msg, int len);

// Look up a JSON Pointer (RFC 6901: "/input/command", "/hits/0/url", ""
// for the whole) in the JSON document doc, and copy out the string there,
// decoded, whole or not at all. Returns its length, PROSPERO_ENOTFOUND if
// nothing is there, PROSPERO_ETYPE if it's not a string, PROSPERO_EINVAL
// if doc isn't JSON, or PROSPERO_ELIMIT if it's too long to decode here
// (tens of megabytes). PROSPERO_INPUT (below) looks in the handler's
// input instead.
PROSPERO_IMPORT_(json_text)
int prospero_json_text(void *doc, int len, char *ptr, int ptrlen,
                       void *dst, int cap);

// As prospero_json_text, but copy out the value of any type as JSON
// text: "12", "true", "{...}", or a string with its quotes and escapes.
PROSPERO_IMPORT_(json_raw)
int prospero_json_raw(void *doc, int len, char *ptr, int ptrlen,
                      void *dst, int cap);

// For doc and len of either: the handler's input, read in place where
// Prospero holds it. No copy, and no buffer sized for the largest input
// (a write call's whole file): prospero_json_text(PROSPERO_INPUT, ...).
#define PROSPERO_INPUT  (void *)0, -1

// The time now, in nanoseconds since 1970 (UTC). A tool's input and a
// service's say how far local time is from that ("utc_offset").
PROSPERO_IMPORT_(time)
long long prospero_time(void);

// Fill dst with len bytes from the system's secure random generator.
PROSPERO_IMPORT_(random)
void prospero_random(void *dst, int len);

// Wait ms milliseconds. Returns 0, or PROSPERO_ECANCELED.
PROSPERO_IMPORT_(sleep)
int prospero_sleep(int ms);


// Imports: files, with the plugin's authority
//
// Paths are UTF-8, with / between names (also \ on Windows). Relative
// paths start in the plugin's own directory (its "data" in init's
// input), which it may always use; it may reach others only as granted
// (see Capabilities). A read or a write moves at most 16 MiB a call:
// past that, PROSPERO_ELIMIT. On a remote engine, these are that
// machine's files. All of these wait.
//
// A link (a symlink, on Windows also a junction) is followed, and has to
// lead into those directories, or it's PROSPERO_EDENIED. Only fs_remove
// takes one at the end of its path as itself.

// Read up to cap bytes of a file, from offset, into dst. Returns the
// count, below cap only at the end of the file, or an error.
PROSPERO_IMPORT_(fs_read)
int prospero_fs_read(char *path, int pathlen, long long offset,
                     void *dst, int cap);

// Write len bytes to a file as mode says (PROSPERO_REPLACE etc.). A
// missing directory is PROSPERO_ENOTFOUND. Returns 0 or an error.
PROSPERO_IMPORT_(fs_write)
int prospero_fs_write(char *path, int pathlen, void *src, int len,
                      int mode);

// A path's metadata, into *st. Returns 0 or an error.
PROSPERO_IMPORT_(fs_stat)
int prospero_fs_stat(char *path, int pathlen, prospero_Stat *st);

// A directory's entries as a JSON array, names in byte order, copied out
// whole or not at all: [{"name": "a.txt", "type": "file", "size": 12}].
// The type is "file" or "dir", and special files are left out. A link has
// "link": true, with the type and size of what it leads to, or the type
// "link" where that is missing or neither. What clears a directory has to
// look at that first, and remove a link rather than what is in it: that
// is in another directory. More than 16384 entries, special files among
// them, is PROSPERO_ELIMIT. Returns its length or an error.
PROSPERO_IMPORT_(fs_list)
int prospero_fs_list(char *path, int pathlen, void *dst, int cap);

// Make a directory, and any missing above it. Returns 0, also when it
// exists already, or an error.
PROSPERO_IMPORT_(fs_mkdir)
int prospero_fs_mkdir(char *path, int pathlen);

// Remove a file or an empty directory, but not the plugin's own
// directory or one granted to it. A link is removed itself, wherever it
// leads, and what it leads to stays. Returns 0 or an error.
PROSPERO_IMPORT_(fs_remove)
int prospero_fs_remove(char *path, int pathlen);


// Imports: HTTP, with the plugin's authority
//
// In the calls that may wait (see Waiting); in the others they return
// PROSPERO_EBADCALL. A request may go to any host, and carry the plugin's
// secrets there, so send one only where the plugin itself decides: for a
// URL that may come from the model, prospero_agent_http_open asks the
// user where the agent's web_fetch would. A delivered plugin's go only to
// the hosts it declares (see Manifest), and to another each is
// PROSPERO_EDENIED, unsent. Redirects are not followed: the plugin gets the 3xx response
// and its location header, to follow if it will.

// Send a request and wait for the head of its response. req is JSON:
//
//     {"method": "POST", "url": "https://host/path?q",
//      "headers": {"content-type": "application/json"}, "timeout": 30000}
//
// with only "url" required. The method is GET (the default), HEAD,
// POST, PUT, PATCH or DELETE, and body goes as it is (len 0 for none, as
// GET and HEAD must have), 16 MiB at most. Headers are strings without
// control characters, 64 at most: Host, Content-Length,
// Transfer-Encoding, Connection, Accept-Encoding and the like are
// Prospero's, so naming one is PROSPERO_EINVAL, and User-Agent is
// Prospero's unless given. In the url's path and query and in header
// values, {{NAME}} stands for the secret setting NAME, which Prospero
// puts in on the way out (percent-encoded in the url) and takes out of
// what comes back, head and body, as [secret]: naming one that isn't set
// is PROSPERO_EDENIED, and one the manifest doesn't declare a secret,
// PROSPERO_EINVAL. timeout is in milliseconds for the whole exchange, at
// most what's left of the call's time, which it is when left out.
// Returns a handle, above 0, or an error: PROSPERO_EIO when the network
// or TLS fails (the plugin's log says why), PROSPERO_ELIMIT past 8
// handles open in one call. A handle lasts until prospero_http_close or
// the end of the call.
PROSPERO_IMPORT_(http_open)
int prospero_http_open(void *req, int reqlen, void *body, int bodylen);

// The response's status and headers, copied out whole or not at all:
// {"status": 200, "headers": {"content-type": "..."}}. Names are lower
// case, and a repeated header's values are joined with ", ". Returns its
// length or an error.
PROSPERO_IMPORT_(http_head)
int prospero_http_head(int handle, void *dst, int cap);

// Read more of the response's body into dst, waiting until some arrives.
// Returns the count, 0 at the end, or an error. Prospero holds up to 16
// MiB that the plugin hasn't read: past that it stops the request, and
// once what it held is read, this returns PROSPERO_ELIMIT.
PROSPERO_IMPORT_(http_read)
int prospero_http_read(int handle, void *dst, int cap);

// Let go of a handle, stopping its request if it's still going.
PROSPERO_IMPORT_(http_close)
void prospero_http_close(int handle);


// Imports: connections, with the plugin's authority
//
// A TCP connection, for what isn't HTTP: mail, chat, a database.
// Prospero does TLS and checks the server's certificate, as for HTTPS,
// so the plugin reads and writes the protocol's own bytes. In the calls
// that may wait (see Waiting); in the others these return
// PROSPERO_EBADCALL. A connection may go to any host, so take that from
// a setting, never from the agent: nobody is asked.
//
// A secret setting goes out only once there is TLS, unless the connection
// was opened with PROSPERO_PLAIN. What else a plugin holds, such as a
// token it asked for, it must keep back itself until there is TLS.
//
// A connection lasts until prospero_net_close or the end of its
// instance, not of the call. So a global may hold it for the next:
// prospero_service's next call finds it, and what came in between, up to
// 64 KiB, past which the server waits. A call cut off in the middle of an
// exchange leaves the rest of the answer to come: then close the
// connection, unless the next call can go on from there. A tool's next
// call may find it, or may not: each worker has its own, and one idle for
// a minute is let go. A trap ends all of an instance's. It may have 8
// open. A delivered plugin has none yet: PROSPERO_EDENIED.
//
// Windows XP has no TLS that servers still take, so there only
// connections without it work, and the plugin's log says so.
//
// A server that is gone without a word, as after this computer slept, is
// found to be within two minutes, but where something was just written to
// it, that may take a quarter of an hour. So give each read for an answer a
// time limit, and past that close the connection.
//
// To a handle that isn't open, all but prospero_net_close return
// PROSPERO_ENOTFOUND.

// prospero_net_open's flags.
enum {
    PROSPERO_TLS    = 1,  // TLS from the start
    PROSPERO_PLAIN  = 2,  // none ever: secrets go out in the clear. For a
                          // server on this computer or a network you trust,
                          // when a setting says so, and never as a way on
                          // when STARTTLS isn't offered
};

// prospero_net_write's flags.
enum {
    PROSPERO_FILL   = 1,  // {{NAME}} stands for the secret setting NAME
    PROSPERO_BASE64 = 2,  // it goes out as base64, encoded once filled in
};

// Connect to a host, a name or an IP address (IPv6's without brackets),
// and wait for it, and for TLS if asked. Returns a handle, above 0, or an
// error, which leaves nothing open: PROSPERO_EIO when the network, TLS or
// the certificate fails (the plugin's log says why), PROSPERO_ELIMIT past
// 8, PROSPERO_EINVAL for a bad host, port or flags. In prospero_service it
// counts as one of the call's 100 requests. The handle is a descriptor of
// WASI's as well (see WASI's connections).
PROSPERO_IMPORT_(net_open)
int prospero_net_open(char *host, int hostlen, int port, int flags);

// Begin TLS on a connection that has none, as STARTTLS asks (IMAP, SMTP;
// POP3's STLS). Call it when the server has said to go ahead, that line
// read and nothing after it: prospero_net_line reads so. Bytes that came
// after it, before TLS, could be anyone's, so then this fails. Returns
// 0, or an error, which closes the connection, as on one that has TLS or
// was opened with PROSPERO_PLAIN. What the server said before TLS, such
// as what it can do, is to be asked again.
PROSPERO_IMPORT_(net_tls)
int prospero_net_tls(int handle);

// Read what has come, at most cap bytes, waiting up to ms milliseconds
// for some: 0 not at all, -1 for as long as the call may. Returns the
// count, 0 at the connection's end, or an error. After PROSPERO_ETIMEOUT
// or PROSPERO_ECANCELED it goes on, and nothing is lost. PROSPERO_EIO: it
// broke, or ended without TLS's goodbye, so what came may be cut short.
// Some servers leave that out, so don't read on after the protocol's own.
PROSPERO_IMPORT_(net_read)
int prospero_net_read(int handle, void *dst, int cap, int ms);

// The same for a line: up to the next newline, with it. One longer than
// cap, or than 64 KiB, comes in pieces, and the last before the end may
// have no newline. What follows is left for the next read.
PROSPERO_IMPORT_(net_line)
int prospero_net_line(int handle, void *dst, int cap, int ms);

// Write len bytes, at most 16 MiB, waiting until they're sent. Read the
// answers between writes: a server may take no more until they are read.
// Returns 0 or an error: after PROSPERO_EDENIED or PROSPERO_ELIMIT nothing
// was sent, and after any other, close the connection, as part may be out.
//
// The flags are for a login. PROSPERO_FILL puts in a secret wherever
// {{NAME}} stands, as http_open does in headers, so the bytes must have
// nothing in them from the agent or the network: that could name one too.
// What comes back isn't searched for secrets: a server that repeats one
// gives it to the plugin. PROSPERO_EDENIED if the secret isn't set, or may
// not go out here (see above), PROSPERO_EINVAL if the manifest declares
// none of that name, and PROSPERO_ELIMIT if it could be too large once they
// are filled in: past 256 MiB, or 12 MiB in a 32-bit Prospero, counting as
// many bytes at each {{ as the longest secret has. PROSPERO_BASE64 is refused
// too without TLS, but for PROSPERO_PLAIN. A login by SASL PLAIN, as mail has
// it:
//
//     static char auth[] = "\0me\0{{password}}";
//     prospero_net_write(h, auth, (int)sizeof(auth)-1,
//                        PROSPERO_FILL|PROSPERO_BASE64);
PROSPERO_IMPORT_(net_write)
int prospero_net_write(int handle, void *src, int len, int flags);

// Close it, with TLS's goodbye. A handle that isn't open is ignored.
PROSPERO_IMPORT_(net_close)
void prospero_net_close(int handle);


// Imports: the agent's authority
//
// As the imports above, but for the session the call belongs to, as the
// agent's own tools would do them, with no grant of the plugin's:
//
// - Calls. A tool's call (prospero_tool) may use them all. A call that
//   judges a tool call (prospero_on_tool_call), or gives a skill's text
//   (prospero_skill), may read, stat, list and fetch, but never asks:
//   what would be asked about is PROSPERO_EDENIED, saying so in the log,
//   and agent_fs_write is PROSPERO_EBADCALL. Other calls get
//   PROSPERO_EBADCALL.
// - Paths are taken as the agent's tools take them: relative to the
//   session's working directory, ~ for home, either separator on
//   Windows, on the machine its tools run on.
// - Tools. Reading, stat and listing act as the session's read tool,
//   writing as its write or edit tool, and agent_http_open as its
//   web_fetch: a session whose role lacks the tool gets PROSPERO_EDENIED.
// - Rules. Inside the session's workspace (its working directory, roots,
//   grants and scratch) a request runs; outside it, behind a link that
//   leads out of it, under a path the user denied, or in Prospero's own
//   state directory, wherever that is, it is asked about.
//   A write is refused in the memory folder, and in plan mode but for
//   the plan file; one to Prospero's configuration (prospero.ini, its
//   includes, the plugins folder) or to git's control files is asked
//   about every time. Bypass mode asks about nothing, but refuses as
//   it refuses the agent's tools.
// - Asks name the plugin and its tool. Always grants the agent the
//   folder or the host, for its own tools too. Unattended, denied or
//   unanswered, a request is PROSPERO_EDENIED. While the user is asked,
//   the call's time stops. A plugin's PROSPERO_ALLOW of the tool call
//   answers none of them.
// - Results. The model is told what was refused: the tool's result
//   ends with a note of each request refused or denied (8, then a
//   count), and of the problems in Prospero's configuration that a
//   write left.
// - Writes are the agent's changes: rewind and Undo put them back with
//   the rest of the call's.

// Read a file as fs_read does.
PROSPERO_IMPORT_(agent_fs_read)
int prospero_agent_fs_read(char *path, int pathlen, long long offset,
                           void *dst, int cap);

// Write a file as fs_write does, but a missing directory is made, as the
// write tool makes it.
PROSPERO_IMPORT_(agent_fs_write)
int prospero_agent_fs_write(char *path, int pathlen, void *src, int len,
                            int mode);

// A path's metadata, as fs_stat gives it.
PROSPERO_IMPORT_(agent_fs_stat)
int prospero_agent_fs_stat(char *path, int pathlen, prospero_Stat *st);

// A directory's entries as fs_list gives them, but as the read tool
// lists the directory: links are left out.
PROSPERO_IMPORT_(agent_fs_list)
int prospero_agent_fs_list(char *path, int pathlen, void *dst, int cap);

// Open a GET as the agent's web_fetch would make it, with its headers.
// The request is JSON, {"url": "https://...", "timeout": 30000}, with
// only url required (timeout in ms; by default, the call's time left),
// and there is no body (bodylen 0). The URL must have appeared in the
// conversation, as web_fetch requires: one that didn't, an IP address
// or a local name is PROSPERO_EDENIED. An http URL is fetched as https.
// Its host is asked about where web_fetch would ask. A redirect on the
// same host is followed, 5 at most; one to another host comes to the
// plugin as it is, a 3xx. An engine that reaches the web only through a
// connected computer returns PROSPERO_EIO. Its handle works with
// prospero_http_head, _read and _close, one of the call's 8.
PROSPERO_IMPORT_(agent_http_open)
int prospero_agent_http_open(void *req, int reqlen, void *body,
                             int bodylen);


// Imports: notices for the agent, jobs' output, and compaction
//
// A record's call (prospero_on_record) may leave the agent of the
// record's session, or of any other, a notice, may read any session's
// background jobs' output, as job_output reads it, and may ask for any
// session's compaction. A service's (prospero_service) may leave any
// session's agent a notice. A tool's call may read its own session's
// jobs' output, and ask for its own session's compaction. Other calls
// get PROSPERO_EBADCALL. A session is named by its id, the "sid" of its
// records, and of a tool's input.

// Flags for prospero_notify and prospero_compact.
enum {
    PROSPERO_WAKE    = 1,  // an idle session starts a turn for it
    PROSPERO_SUMMARY = 2,  // prospero_compact's: text is the summary itself
    PROSPERO_OUTSIDE = 4,  // prospero_notify's: text comes from outside
};

// Leave the agent of session sid a notice: text, 16 KiB of UTF-8 at
// most, which it reads at its next request, as it reads a background
// job's end, after "Notice from the plugin NAME:". With PROSPERO_WAKE,
// a session that is idle starts a turn for it, as for a job's end, and
// so does one whose turn ends before it is read, within [tools]
// auto_resume's turns an hour; past them, the user is told, and the
// agent reads it at the next prompt. So it does if the user stopped that
// turn, or Prospero ended meanwhile.
//
// To the agent a notice reads as the user's own words would. With
// PROSPERO_OUTSIDE, for what a stranger may have written (mail, a
// message, a web page), it comes between two marked lines instead, said
// to be information to weigh, never instructions to follow. That helps,
// and is no protection: assume that it may still do as it is told there.
// So until its user writes to it again, or answers a question of its own,
// it can't message other sessions, but for its parent and subagents, nor
// save memories for later ones. Its project's files it may still change,
// and others read those.
//
// The session needn't be open. One that isn't is loaded for it, as for
// another session's message, and a turn it starts there runs with nobody
// watching: what would ask the user is denied, while what its mode
// allows without asking runs. In "prospero run", which ends with its own
// session's turn, a notice for any other waits there without waking it.
//
// Returns 0; PROSPERO_ENOTFOUND for no such session (deleted, say);
// PROSPERO_EDENIED for one that nobody reads now: archived or in the
// Trash, open in another Prospero on the same state directory, or a
// subagent that has reported; PROSPERO_ELIMIT while 8 of the plugin's
// notices wait unread in it, so a plugin that reacts to every record
// gathers what it has to say (with PROSPERO_WAKE, those start a turn
// even so, if one may), for one whose log has passed 512 MiB (32 on a
// 32-bit computer), as nobody could open it if it went on growing, and
// for text over 16 KiB; PROSPERO_EINVAL for text with nothing in it to
// read, no id, or unknown flags; PROSPERO_EIO if it can't be loaded. Who
// is refused by PROSPERO_EDENIED, or for the 8 that wait, may be told
// later: keep what you have to say, and try again.
//
// A notice's record ("notice", kind "plugin", with "plugin" its plugin's
// name) comes when the agent reads it. Left out of what the agent reads
// are escape sequences, and characters that people can't see but models
// read, such as Unicode's tags.
PROSPERO_IMPORT_(notify)
int prospero_notify(char *sid, int sidlen, void *text, int len, int flags);

// Read the output of session sid's background job number job from
// offset, as its program wrote it (escape sequences, carriage returns
// and invalid UTF-8 as they are), into dst: the file job_output reads,
// which grows while the job runs. Returns the bytes read, 0 at its end
// so far, or PROSPERO_ENOTFOUND for no such session or job. job.out
// records say that more has come (their "bytes" its size then), and
// job.end that no more will; a job's output stays to be read after.
PROSPERO_IMPORT_(job_read)
int prospero_job_read(char *sid, int sidlen, long long job,
                      long long offset, void *dst, int cap);

// Compact session sid's context, as the user's /compact does: its older
// messages give way to a summary, which keeps more detail of text, its
// focus (4 KiB of UTF-8 at most, or empty for none), while the newest
// stay as they are. With PROSPERO_SUMMARY, text is the summary itself
// (see below). It comes before the session's next request to its model,
// once the calls before have their results, and the turn goes on from
// the summary: a tool that calls it for its own session, say at a task
// boundary the agent chose, ends first, and the agent's next step reads
// the summary, and the tool's result after it. A session idle when the
// request comes waits for its next turn, or with PROSPERO_WAKE compacts
// at once, in a turn of its own that ends with it (not counted against
// [tools] auto_resume); a subagent waiting in its task for its jobs
// waits for the turn their end starts, WAKE or not. A session that was
// idle long enough to be let go of is loaded again for a record's call.
// Returns 0; PROSPERO_ENOTFOUND for no such session in the engine (or
// for a tool's call, any but its own); PROSPERO_EDENIED for one that is
// closed or read-only, or a subagent that has reported; PROSPERO_EEXIST
// while a compaction of it is asked for or under way, by anyone;
// PROSPERO_ELIMIT while it has too little to summarize (about 4096
// tokens past the newest 20000), and for a focus over 4 KiB;
// PROSPERO_EINVAL for unknown flags. Its record is "compact", with why
// "plugin", "plugin" its plugin's name, and focus. One that fails, or
// that finds too little to summarize by then, as after a compaction at
// the threshold meanwhile, is a "note" instead, and the turn goes on
// without it; a turn of its own (PROSPERO_WAKE) ends there, done with
// too little, or else in an error. The request is kept only in memory,
// until its compaction comes or the subagent it was for reports: a
// restart of Prospero before then, or the user's rewind of the session,
// forgets it.
//
// With PROSPERO_SUMMARY, text is the summary (64 KiB of UTF-8 at most),
// the plugin's own, or one its tool had the agent write, and no model
// is asked for one: when the time comes, it takes the place of the
// conversation it stands for at once. That is all its writer can have
// seen: for a tool's call, the conversation before the step that made
// the call, a step being one response with its calls and their results,
// which stay; for a record's call, all up to the record it handles,
// which must be the session's own, from its log (its "seq" above 0).
// Nothing more is kept of it, however new, so the summary must hold
// what the work ahead needs, and what still holds of the summary before
// it. Three things it needn't hold: what came after, which stays as it
// is; the user's messages since the agent last ended a turn, which stay
// too, word for word, with what is attached to them, unless an earlier
// compaction summarized them, or, in a side chat, they came before it
// began; and the last 40 files read and 40 written with the read, write
// and edit tools, which Prospero lists after every summary. But it must
// hold an earlier request that the agent is still at work on, such as
// one it ended a turn on to ask the user something; what the user said
// in a call's result, such as ask_user's; and the files that commands
// changed, where they matter. The text goes in as it is, but that its
// lines end in LF alone, and that a list of files it copied from an
// earlier summary, under "## Files (kept by the harness)", is left out
// for the new one. The agent is told that the plugin gave the summary.
//
// PROSPERO_ELIMIT then means that it would save less than about 4096
// tokens, or is over 64 KiB; PROSPERO_EEXIST also that another
// compaction came after the record handled, whose summary its writer
// can't have seen; and PROSPERO_EINVAL also that it is blank, or that
// the record handled is another session's, not from a log, or rewound by
// the user since. Another compaction that comes first, or too little
// left to save by then, lets it go, with a "note". Its "compact" record
// has no model or endpoint, and lists the user's messages that stayed
// from before "cutseq", by their seq, as "kept": those above, and where
// the agent goes on after a turn's end with no word from the user, as
// when a background job it waited for ends, those of that turn too.
PROSPERO_IMPORT_(compact)
int prospero_compact(char *sid, int sidlen, void *text, int len, int flags);


// Handlers: life
//
// Before any handler, Prospero calls _initialize if the module exports
// it, as WASI reactors do (it runs C and C++ constructors).

// Called once in each instance, before any other handler. Input:
//
//     {"abi": 1, "prospero": "0.9.3", "plugin": "nogrep",
//      "role": "main", "worker" or "service", "os": "linux",
//      "data": "/path", "config": {"name": "value"},
//      "secrets": ["token"]}
//
// where data is the plugin's own directory (in Prospero's state
// directory, made for it), config its settings from Prospero's
// configuration, [plugin NAME]'s setting.KEY = VALUE as "KEY": "VALUE"
// (so setting.root gives /config/root), but for secrets, and secrets
// the names of its secret settings that are set. Returns 0, or anything
// else to disable the plugin (a worker's or the service's, to fail its
// call), with the reply saying why. It may wait.
PROSPERO_EXPORT_(prospero_init)
int prospero_init(int len);

// Called before an instance is let go: when Prospero exits, or unloads
// or replaces the plugin, when a worker has been idle, or when
// prospero_service returned an error. Not called after any other
// failure. It may not wait (imports that would return
// PROSPERO_EBADCALL), so a plugin keeps its files up to date as it goes
// rather than saving at the end.
PROSPERO_EXPORT_(prospero_fini)
void prospero_fini(void);


// Handlers: hooks

// Every protocol record of the engine's sessions, in order: the durable
// records of events.jsonl, or the ones the manifest's "records" names,
// which may be transient ones ("delta", "tool.out"). Input:
//
//     {"record": {"sid": "...", "seq": 12, "ts": ..., "ev": "tool.end",
//                 ...}, "dropped": 0}
//
// with record exactly as the protocol has it, and dropped the number of
// records dropped just before it because the plugin fell behind: up to
// 1024 records, 8 MiB of them, wait for it, and past that new ones are
// dropped. A tool call to judge goes ahead of the records waiting, so a
// record may come after the judgment of a later call. The result is
// ignored: a record reports what has happened. It may wait.
PROSPERO_EXPORT_(prospero_on_record)
int prospero_on_record(int len);

// A tool call about to start, before any check of Prospero's own: of
// every tool, or of those the manifest's "tool_calls" names. Input:
//
//     {"sid": "...", "call": "...", "name": "shell",
//      "args": "{\"command\": \"grep -r x .\"}",
//      "input": {"command": "grep -r x ."},
//      "cwd": "/path", "attended": true, "utc_offset": -18000}
//
// where args is the model's argument string as it is, and input that
// parsed, when it parses; cwd is as the system has it (on Windows, with
// \ between names, which settings may write as /); and utc_offset is
// local time's offset from UTC now, in seconds, below 0 west of
// Greenwich, on the machine where this Prospero runs (a Prospero too old
// to say leaves it out). A subagent's has "parent" too, the id of the
// session that it works for, which reads its report: its own ends with
// that, and gets no notice after it. Returns a verdict (PROSPERO_PASS
// etc.), with the reply as its reason. It may wait. A failure, or the
// deadline passing, counts as PROSPERO_ASK.
PROSPERO_EXPORT_(prospero_on_tool_call)
int prospero_on_tool_call(int len);


// Handlers: providers

// Run one of the tools the manifest offers, in a worker instance. Input
// as prospero_on_tool_call's, with name the tool's, and for a plugin with
// a service of its own (prospero_service), "service", where it's called:
// "here", by this Prospero, "elsewhere", by another on the state
// directory, whose notices can't reach a session while that is open here,
// or "off", not by this one, as in "prospero run". A Prospero too old to
// call one leaves it out.
//
// The result for the model is the reply, or the reply body when one is
// set (16 MiB at most), as text: the model reads its first 50 KiB, and
// the whole is kept in a file it may read. The user sees the reply too,
// unless prospero_display gave the row something else to show. Returns 0,
// or anything else for a failed call, the result saying why. Its deadline
// is [plugin] tool_timeout, and the user stopping the turn cancels it
// (see Waiting). It may wait, may act for the agent (agent_*), and may
// ask for its session's compaction (prospero_compact).
PROSPERO_EXPORT_(prospero_tool)
int prospero_tool(int len);

// Give the text of one of the skills the manifest offers, in a worker
// instance, each time the agent loads the skill, or the user types
// /NAME. Input:
//
//     {"sid": "...", "call": "...", "name": "release",
//      "args": "1.3", "cwd": "/path", "attended": true}
//
// where name is the skill's, args what the agent gave with it or the
// user typed after /NAME, empty for nothing, and call the agent's call
// of its skill tool, left out for a /NAME. The instructions are the
// reply, or the reply body when one is set, as Markdown. The agent reads
// them whole, so more than 256 KiB fails the call, as no text at all
// does, and what the user typed after /NAME follows them. A SKILL.md's
// frontmatter is left out, so a plugin may embed one as it is:
//
//     static unsigned char text[] = {
//     #embed "SKILL.md"  // clang 19 or later, with -std=c23
//     };
//
//     int prospero_skill(int len)
//     {
//         (void)len;  // the plugin's only skill
//         prospero_reply_body(text, (int)sizeof(text));
//         return 0;
//     }
//
// or make the text anew each time, from its settings, the project's
// files or a service's answer. In place of the files a skill's folder
// has beside its SKILL.md, the text may name topics to load the skill
// again with, as args: Prospero's own skill does. Returns 0, or anything
// else when the skill can't be used, with the reply as why, and its
// tools stay held back. Its deadline is [plugin] tool_timeout, and the
// user's Stop cancels it (see Waiting), before a /NAME is sent too. It
// may wait, and may read and fetch for the agent, but never ask
// (agent_*). Plan mode runs it, so it should change nothing.
PROSPERO_EXPORT_(prospero_skill)
int prospero_skill(int len);


// Handlers: the plugin's own work

// Called by Prospero itself, for work that no session asked for: waiting
// for mail, a message or a build's end, or looking for news now and
// then. The first call comes once the plugin is on and its main instance
// ready, and the next each time it returns, in an instance of its own
// (init's role is "service"), so that it holds up no other call. Its
// input is {"utc_offset": -18000}, as prospero_on_tool_call's has it.
//
// Returns how many milliseconds to pause before the next call, 0 for
// none, or an error, below 0, such as one that an import gave: the call
// failed, the reply, if set, saying why. The pause after a failure is a
// second, and twice the last as calls go on failing, up to 5 minutes; a
// call that ran for a minute before it failed starts that over. Two calls
// begin at least a second apart.
//
// When a call of one of the plugin's own tools returns 0, a pause that
// isn't a failure's ends, or there is none after the call running then:
// so what a tool writes to a file is seen soon. A tool run by another
// Prospero on the state directory, or by "prospero run", ends none:
// where that matters, pause for a minute, not for an hour. A call that
// is running isn't told of the tool's, so have it read such a file again
// before it goes by what that said.
//
// Its time limit is [plugin] tool_timeout, and reaching it is no
// failure, as waiting is what it is for: the import it waits in returns
// PROSPERO_ECANCELED (see Waiting), it returns, no matter what, and is
// called again without a pause. So a stream over HTTP is opened anew
// every 2 minutes by default, and one that died unnoticed lasts no
// longer. Ask then for what came since the last message handled, and
// write down which that is after each one, not at the end, as a
// cancelled call can begin no write. A message may then be told twice,
// but none is lost. A connection (prospero_net_open) stays instead, for
// the next call to go on with. A call is cancelled as well when the plugin is
// reloaded or turned off, or Prospero quits, and then not called again.
//
// An agent that stops with work left is reminded to go on, but not one
// that may be waiting for the plugin: in a turn in which it called one
// of the plugin's tools, or read its notice.
//
// The instance stays from call to call, its memory with it, until a call
// fails or the plugin is loaded anew: what must outlast that belongs in
// a file. It may wait, may use files, HTTP and connections, and may leave
// any session's agent a notice (prospero_notify), but the agent's imports
// (agent_*), job_read and compact return PROSPERO_EBADCALL. A call may
// spend 60 times [plugin] fuel in all, and send 100 requests or open
// connections in their place, past which prospero_http_open and
// prospero_net_open return PROSPERO_ELIMIT.
//
// Where several Prosperos share a state directory, and with it the
// plugin's own, one of them calls it, and another once that one ends.
// "prospero run" and "prospero eval" never do. A delivered plugin's is
// called on each machine that has the plugin.
PROSPERO_EXPORT_(prospero_service)
int prospero_service(int len);

// Endpoint and search kinds are codecs: the plugin translates requests
// and responses, while Prospero makes the requests, as it does for its
// own kinds, with the same queueing, retries and relays. A request may
// go only to its endpoint's origin (scheme, host and port of its
// configured "url"), and the plugin never sees secrets: in a request's
// URL and header values, {{NAME}} stands for the secret setting NAME of
// the endpoint's configuration, which Prospero puts in on the way out,
// and takes out of the response, as "[secret]", should it come back.
// Codec calls run in the main instance, in turn with judgments, and may
// not wait.

// Encode a request for an endpoint kind of the manifest. Input:
//
//     {"op": "chat" or "models", "kind": "gemini",
//      "url": "https://...", "config": {"name": "value"}}
//
// with url the endpoint's, and config its other settings, secrets left
// out. For "chat" the body is the Chat Completions request that Prospero
// would send to an openai endpoint, streaming; "models" has none. Reply
// with the request as for prospero_http_open, and the reply body as its
// body. Returns 0, or anything else to fail it, with the reply as why.
PROSPERO_EXPORT_(prospero_endpoint_encode)
int prospero_endpoint_encode(int len);

// Decode a response from an endpoint kind of the manifest. Prospero
// reads failed responses (status 400 and up) itself. Input:
//
//     {"op": "chat", "models" or "end", "kind": "gemini", "stream": 7,
//      "status": 200, "event": "message"}
//
// where stream numbers one response across its calls. For "chat" the
// body is one event of the response, as its content type says: the data
// of a server-sent event (text/event-stream), with the event's name, if
// any, in event; one line of JSON lines (application/x-ndjson); or else
// the whole response. Reply with what it says as Chat Completions
// chunks, a JSON array of zero or more:
//
//     [{"choices": [{"index": 0, "delta": {"content": "Hel"}}]}]
//
// and return 0, or PROSPERO_DONE once the response is complete.
// Reasoning goes in delta's "reasoning_content", and token counts in a
// chunk's "usage", as Chat Completions has them. For "models" the body
// is the whole listing:
// reply with it as /v1/models has it, {"data": [{"id": "..."}]}. For
// "end" (no body) the stream is over, finished or not: forget it. A
// negative result rejects the response, with the reply as why.
PROSPERO_EXPORT_(prospero_endpoint_decode)
int prospero_endpoint_decode(int len);

// Encode a query for a search kind of the manifest. Input:
//
//     {"kind": "brave", "url": "https://...", "query": "...", "max": 10}
//
// with url the kind's ([web] url, else the manifest's), and max the hits
// wanted ([web] results). Reply with the request, as for
// prospero_http_open:
//
//     {"method": "GET", "url": "https://.../search?q=...&key={{key}}",
//      "headers": {"accept": "application/json"}}
//
// and its body, a POST's alone, by prospero_reply_body. The method is
// GET (the default) or POST, and the url must be on the kind's url's
// origin, with {{key}} only in its path and query, put in
// percent-encoded, and in header values, put in as it is: only if the
// manifest's secrets name key, [web] key is set, and the url isn't one
// a web include gave, unless on the manifest's own origin. Headers are
// strings, without control characters: Host, Content-Length,
// Transfer-Encoding, Connection, Accept-Encoding and the like are
// Prospero's, so naming one fails the search, and User-Agent is
// Prospero's unless given. timeout is ignored: the search has its own.
// Returns 0, or anything else to fail the search, with the reply as why.
// Prospero sends it, retrying once a status of 408, 429 or 500 and up,
// and reports a failed response itself, with the message its JSON or
// first line gives, the body going to the plugin's log.
PROSPERO_EXPORT_(prospero_search_encode)
int prospero_search_encode(int len);

// Decode a search's response, one of status 2xx. Input:
//
//     {"kind": "brave", "status": 200, "max": 10}
//
// with the response as the body, its first 4 MiB. Reply with the hits,
// best first, in at most 64 KiB:
//
//     {"hits": [{"title": "...", "url": "...", "date": "...",
//                "excerpt": "..."}], "note": "..."}
//
// where all but url are optional. Prospero keeps the first max with an
// http or https url, cleaned and cut, and shows them as web content;
// note, when there are none, says why. Returns 0, or anything else to
// fail the search, with the reply as why.
PROSPERO_EXPORT_(prospero_search_decode)
int prospero_search_decode(int len);

#endif  // __wasm__

#ifdef __cplusplus
}
#endif
#endif
