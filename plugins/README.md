# Prospero plugins

A plugin is a WebAssembly module that Prospero runs in a sandbox:
[prospero.h](prospero.h) is its ABI, [prospero_util.h](prospero_util.h)
a small standard library to build a plugin in C on (below), and
[examples](examples) has ten that use it (`nogrep`, `audit`, `brave`,
`github`, `outline`, `ntfy`, `watch`, `checkpoint`, `inbox`, `mail`). This
directory is also a small CMake project for building plugins, which
configures nothing of Prospero itself, so a plugin's own project can
fetch it rather than copy the headers.

## prospero_util.h

A plugin in C without a libc needs a few basics, and this header has
them, in the examples' style: short integer types (`i32`, `u8`, `iz`,
...), an arena that owns all memory, counted strings (`Str`, with `S`
for literals), output to a buffer that grows in its arena, and
wrappers for the imports that copy out a result whole or not at
all, taking `Str` and returning a `Str` allocated in an arena:
`jsontext`, `jsonraw`, `jsonint`, `jsonbool`, `httphead`, `httpread` and
`fsread` (with it, why a file can't be read), with `INPUT` for the
handler's input, read in place.
Everything is `static inline`, so a plugin gets only what it uses.
Include it in place of `prospero.h`, which it includes:

    #include "prospero_util.h"

    static Arena perm;  // settings, for the life of the instance
    static Str   hint;

    int prospero_init(int len)
    {
        (void)len;  // read in place (INPUT)
        perm = newarena();
        hint = jsontext(&perm, INPUT, S("/config/hint"));
        return 0;
    }

    int prospero_on_tool_call(int len)
    {
        (void)len;
        Arena scratch = perm;  // freed when the call returns
        Str   cmd     = jsontext(&scratch, INPUT, S("/input/command"));
        if (!contains(cmd, S("grep -r"))) {
            return PROSPERO_PASS;
        }
        return reply(hint, PROSPERO_DENY);
    }

`newarena()` grows the instance's memory as it's used, up to `[plugin]
memory`, so nothing needs a capacity: a plugin allocates what a thing
holds as it comes, and a constant is only for a real limit, as of
Prospero's on a reply or of a tool's on its arguments. What lasts past
a call, as an observer's table of sessions, is kept in the arena too
(`ntfy` and `watch` do it). The header's opening comment says how.

## Connections

What isn't HTTP, such as IMAP, SMTP or IRC, goes over a connection
(`prospero_net_open` and the other `prospero_net_*` in `prospero.h`):
bytes and lines, with TLS and the certificate's check done by Prospero.
One stays open between calls, so `prospero_service` may wait on a server
for as long as Prospero runs, logged in once. It may go to any host, and
nobody is asked, so take the host from a setting and never from the
agent. A login names its password as `{{password}}`, for Prospero to put
in, which it does only once there is TLS:

    static char auth[] = "\0me\0{{password}}";
    i32 h = prospero_net_open((char *)host.data, (i32)host.len, 993, PROSPERO_TLS);
    ...
    i32 r = prospero_net_write(h, auth, (i32)sizeof(auth)-1,
                               PROSPERO_FILL|PROSPERO_BASE64);

A plugin delivered to a remote or a container has none there. `mail`,
[below](#building-the-examples), is an example of all this.

## Use from a plugin's project

    cmake_minimum_required(VERSION 3.21)
    project(myplug LANGUAGES NONE)

    include(FetchContent)
    FetchContent_Declare(prospero
        URL https://github.com/skeeto/prospero/archive/refs/tags/vX.Y.Z.tar.gz
        SOURCE_SUBDIR plugins)
    FetchContent_MakeAvailable(prospero)

    prospero_add_plugin(myplug SOURCES myplug.c MANIFEST myplug.json)

Name a release tag in the URL, as `vX.Y.Z` above, so that the header
matches the Prospero that runs the module. `SOURCE_SUBDIR plugins` is
required: the top of the archive is Prospero itself, whose project
fetches and builds the whole application. Plugins are built by a
separate compiler (below), whatever the project's own languages are:
`LANGUAGES NONE` suits a project of plugins alone.

Then:

    $ cmake -B build
    $ cmake --build build
    $ cmake --install build

which builds `build/myplug.wasm` and copies it into the plugins folder.
`cmake --build build -t install` does both.

## prospero_add_plugin

    prospero_add_plugin(NAME SOURCES file.c... [MANIFEST file.json]
                        [FLAGS flag...] [NO_INSTALL])

builds `NAME.wasm` in the current binary directory, as part of the
default target, from one or more C sources, with:

    clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -Wl,--strip-debug
          -Wall -Wextra -I...

The `-I` directories are prospero.h's (so `#include "prospero.h"`, or
`"prospero_util.h"`), the current source directory, and the directory
of each source and of the manifest. `prospero_manifest("file.json")`
embeds the manifest with the assembler's `.incbin`, which searches
those, so the build works from any directory.

- `SOURCES`: C files, relative to the current source directory. Each is
  compiled on its own, and a change to one, or to a header it includes,
  rebuilds it.
- `MANIFEST`: the JSON file the sources embed. Naming it here only
  makes a change to it rebuild the module; the embedding is the
  source's `prospero_manifest`.
- `FLAGS`: more arguments for clang, given to both compiling and
  linking, each step ignoring those it doesn't use: `-DDEBUG=1`,
  `-Wl,--export=NAME`, or `--target=wasm64` for a 64-bit module, whose
  pointers to the imports are 64 bits and sizes still 32 (prospero.h's
  `int`), and which can't use WASI.
- `NO_INSTALL`: no install rule.

The text of a skill that the plugin offers can be a `SKILL.md` beside
its source, embedded with C23's `#embed`, as prospero.h shows at
`prospero_skill`. That takes clang 19 or later and `FLAGS -std=c23`, and
a change to the file rebuilds the module.

The target `NAME` has the module's path in its property
`PROSPERO_WASM_FILE`. The target `prospero::plugin_headers`, and the
variable `PROSPERO_PLUGIN_INCLUDE_DIR`, name prospero.h's directory, for
builds of one's own.

## Build types

`CMAKE_BUILD_TYPE` picks how the plugins are compiled:

    $ cmake -B build -DCMAKE_BUILD_TYPE=Debug

- `Debug`: `-O0 -g`, and the module keeps its debug info, so that when
  a call fails, the backtrace in the plugin's log names source lines. A
  failed `affirm` (prospero_util.h) traps at its line, where an
  optimized build assumes that it holds.
- `RelWithDebInfo`: `-O2 -g`, keeping it too. The lines are less exact,
  since the compiler moves and merges code, and a function compiled
  into its caller has no frame of its own.
- Any other, or none: `-O2`, without debug info, as above. With Visual
  Studio's compiler under Ninja or NMake, CMake itself makes none
  `Debug` in a project that enables C or C++: give `Release` there.

In a Debug build, a failed `affirm` is logged so:

    a tool call failed: it trapped: unreachable
      at cdef, outline.c:191 (function 19, byte 0x16fd)
      at outline, outline.c:377 (function 10, byte 0x9be)
      at prospero_tool, outline.c:422 (function 5, byte 0x235)

A Debug build computes for longer and spends more fuel, for `outline`
two and a half times as much: if its calls run out, raise `fuel` in the
plugin's section. Under a generator with configurations of its own, such
as Visual Studio's, only this variable picks the type, for all of them.

## The plugins folder

Install puts each module into `PROSPERO_PLUGINS_DIR`, by default the
`plugins` folder beside the user's prospero.ini, found as Prospero
finds it (configuration.md): `$XDG_CONFIG_HOME/prospero/plugins`, else
`~/.config/prospero/plugins`. On Windows, home is `%HOME%`, else
`%USERPROFILE%`, and `%APPDATA%\prospero\plugins` is used instead while
only `%APPDATA%\prospero` has a prospero.ini. The default is worked out
when the build is first configured; set it to install elsewhere:

    $ cmake -B build -DPROSPERO_PLUGINS_DIR=/path/to/plugins

It is an absolute path, so `cmake --install` ignores the install prefix
(`--prefix`, `CMAKE_INSTALL_PREFIX`) for it; `DESTDIR` still applies.
Each plugin is its own install component, so
`cmake --install build --component NAME` installs just the one.

A module put into the plugins folder appears in Prospero's Settings,
to be set up from its page, off until it is turned on there.
Replacing an installed module, as installing again does, makes a
running Prospero reload it; one that doesn't load leaves the plugin
running the module it had.

## The compiler

Plugins need a clang that targets wasm32, and LLVM's wasm-ld. The
build looks for clang in `$PROSPERO_WASM_CC`, Homebrew's llvm, LLVM's
Windows installer, then `PATH`, and for wasm-ld beside it, in
Homebrew's lld, then `PATH`. Configuring checks that the two build a
module, and stops with a hint if not. To name them:

    $ cmake -B build -DPROSPERO_WASM_CC=/path/to/clang \
                     -DPROSPERO_WASM_LD=/path/to/wasm-ld

- macOS: `brew install llvm lld`. Apple's clang comes without wasm-ld,
  and older versions without the target.
- Linux: the distribution's clang and lld (`apt install clang lld`).
- Windows: LLVM's own release, which has both.

## WASI: wasi-libc, Rust, Go and Emscripten

A plugin may also be built with a language's runtime, on WASI preview
1 (prospero.h, "WASI"): its stdout and stderr go to the plugin's log,
its clocks, sleeps and allocator work, and so do its files, but
Emscripten's: `fopen`, `std::fs` and `os` reach the folders `fs_*` do,
relative paths being in the plugin's own. Its connections are sockets
there (below). `prospero_add_plugin` builds
freestanding C only; build these with their own tools, and put the
module in the plugins folder.

- C with wasi-libc, as a reactor, so that its constructors run:

      $ clang --target=wasm32-wasip1 --sysroot=/path/to/wasi-sysroot \
              -mexec-model=reactor -O2 -o myplug.wasm myplug.c

  With Homebrew (`brew install llvm lld wasi-libc`), the sysroot is
  `$(brew --prefix)/share/wasi-sysroot`. That LLVM has no compiler-rt
  builtins for wasm32, which a few functions need (nanosleep, and so
  sleep, and `fclose`, whose lock brings that in): link with
  `-nodefaultlibs -lc` and do without them (poll waits too; for
  `fclose`, define a `__muloti4` that traps, as
  [libc.c](../tests/plugins/libc.c) does), or
  `brew install wasi-runtimes`, which adds them.
  wasi-sdk has all of this in one.
- Rust, as a cdylib, its handlers `#[no_mangle] pub extern "C"`, its
  imports in an `extern "C"` block with
  `#[link(wasm_import_module = "prospero")]`, and its manifest a
  `#[link_section = "prospero"]` static of the file's bytes:

      $ rustup target add wasm32-wasip1
      $ rustc --edition 2021 --target wasm32-wasip1 --crate-type cdylib \
              -C opt-level=2 -o myplug.wasm lib.rs

  Debian's and Ubuntu's rustc (with `libstd-rust-dev-wasm32`) comes
  without rust-lld: add `-C linker=wasm-ld`. A panic's message goes to
  the log, at warn, and the call traps.
- Go (1.24 or later), as a library, so that its runtime starts, each
  handler named by `//go:wasmexport`, and each import by
  `//go:wasmimport prospero NAME`, by its name in prospero.h less
  `prospero_` (`log`, `input`, `reply`), its types as prospero.h's:

      //go:wasmimport prospero log
      func prospero_log(level int32, msg *byte, len int32)

      //go:wasmexport prospero_init
      func prospero_init(n int32) int32 { return 0 }

      func main() {}

      $ GOOS=wasip1 GOARCH=wasm go build -buildmode=c-shared -o myplug.wasm

  Go can't put a custom section in a module, so add the manifest after
  building, with `addmanifest.py` beside this file:

      $ uv run addmanifest.py myplug.wasm myplug.json

  TinyGo makes a far smaller module of the same source, its manifest
  added likewise:

      $ tinygo build -target=wasip1 -buildmode=c-shared -no-debug -o myplug.wasm

- C with Emscripten, as a standalone module on WASI, without an entry:

      $ emcc -O2 -sSTANDALONE_WASM -sPURE_WASI -Wno-experimental --no-entry \
             -o myplug.wasm myplug.c

  Its libc always imports from `env` the syscalls WASI lacks
  (removing and renaming files, for instance): no flag removes them,
  and Prospero links them, failing with ENOSYS, as the plugin's log
  says when it loads. It opens no files either: use `fs_*`. What else
  it leaves for JavaScript doesn't load, and the log names it, such as
  `_emscripten_system` for `system()`: don't call it, or define it in
  C. For setjmp, or C++'s exceptions, add
  `-fwasm-exceptions -sSUPPORT_LONGJMP=wasm
  -sWASM_LEGACY_EXCEPTIONS=0`: Prospero runs only the standard
  exception instructions, and these are emcc's whole way to them (no
  `-mllvm` flags, no `-lsetjmp`, which are for clang with wasi-libc).
  A plugin with no `env` imports at all is built with wasi-libc
  instead, as below.

[tests/plugins](../tests/plugins) has one of each but Emscripten's,
`libc.c`, `rust/lib.rs` and `go/main.go`, which its `build.py` builds.

### An interpreter, such as Lua

An interpreter's C usually builds with wasi-libc, once told what WASI
lacks, and then a plugin can embed it and run a script. Lua 5.5, for
one, raises its errors with setjmp, which wasi-libc implements with
Wasm's exceptions (`-lsetjmp`), and its os and io libraries need a few
of its own macros, in a header given with `-include`:

    // wasilua.h: what wasi-libc lacks, for Lua's os and io libraries
    #include <stdio.h>
    #define l_signalT          int                // no <signal.h>
    #define l_system(cmd)      ((cmd) ? -1 : 0)   // no shell
    #define LUA_TMPNAMBUFSIZE  32                 // no temporary names
    #define lua_tmpnam(b, e)   { (void)(b); e = 1; }
    static FILE *notmpfile(void) { return 0; }
    #define tmpfile notmpfile

    $ clang --target=wasm32-wasip1 --sysroot=/path/to/wasi-sysroot \
            -mexec-model=reactor -O2 -include wasilua.h \
            -mexception-handling -mllvm -wasm-enable-sjlj \
            -mllvm -wasm-use-legacy-eh=false \
            -D_WASI_EMULATED_PROCESS_CLOCKS -Wl,-z,stack-size=1048576 \
            -o myplug.wasm myplug.c -lsetjmp -lwasi-emulated-process-clocks

This is clang with a wasi-libc sysroot, not emcc: wasi-sdk has both,
and compiler-rt, in one download. Here myplug.c includes Lua's .c
files and the glue: its handlers call into Lua, and its `prospero`
imports are a Lua module. The emulated process clocks are for
`os.clock`, and the larger stack for Lua's recursion. Lua's `os.date`
needs compiler-rt's builtins, through wasi-libc's `strftime`
(wasi-sdk's, or Homebrew's `wasi-runtimes`).

With Emscripten instead, Lua needs only `l_system`, for `system()`,
and its syscalls come from `env`, which Prospero links:

    $ emcc -O2 -sSTANDALONE_WASM -sPURE_WASI -Wno-experimental --no-entry \
           -fwasm-exceptions -sSUPPORT_LONGJMP=wasm \
           -sWASM_LEGACY_EXCEPTIONS=0 -sALLOW_MEMORY_GROWTH \
           -sSTACK_SIZE=1MB '-Dl_system(cmd)=((cmd) ? -1 : 0)' \
           -o myplug.wasm myplug.c

### Connections on WASI

A plugin opens a connection with `prospero_net_open`, whatever its
language, and the handle is a descriptor for that language's own library
(prospero.h, "WASI's connections"). With STARTTLS, first speak through
`prospero_net_line` and `prospero_net_write` until `prospero_net_tls`
is done, as these libraries read ahead. Logins stay
`prospero_net_write`'s, the only one that fills in `{{password}}`.

- C with wasi-libc: `read`, `write`, `recv`, `send`, `poll`, `select`,
  `shutdown`, `close`, and stdio:

      int   h = prospero_net_open(host, hostlen, 143, 0);
      ...                                // STARTTLS and its answer
      if (prospero_net_tls(h)) { ... }
      FILE *f = fdopen(h, "r+");         // only now
      fprintf(f, "a1 NOOP\r\n");
      fflush(f);
      fgets(line, sizeof(line), f);
      ...
      fclose(f);                         // closes it

- Rust: `TcpStream`, reading, writing, `set_nonblocking` and
  `shutdown`, closed when dropped. Its timeouts and addresses fail, as
  WASI has no call for them: `prospero_net_read` has a time limit.

      use std::os::fd::FromRawFd;
      let mut s = unsafe { TcpStream::from_raw_fd(h) };

- Go: a `net.Conn`, with its deadlines, and goroutines that read and
  write at once. It must be set not to block first, or one goroutine
  that reads holds up all the others:

      syscall.SetNonblock(int(h), true)
      f := os.NewFile(uintptr(h), "mail")
      c, err := net.FileConn(f)
      f.Close()                          // c stays open

  Its addresses are empty. `net` makes the module larger by a good half
  a megabyte.

None can connect by itself, with `connect` or `net.Dial`, or listen.
Between calls nothing runs, a goroutine neither, but the connection
stays open.

## Wasm GC: MoonBit

A language that compiles to Wasm GC keeps its byte arrays on the GC
heap, not in a memory, and passes them by reference. Prospero takes a
GC array of mutable i8, `(array (mut i8))`, wherever prospero.h has a
pointer, with the length beside it as before, so such a plugin needs
no memory of its own. MoonBit's `Bytes` and `FixedArray[Byte]` are that
array under `moon build --target wasm-gc`, and its imports declare
them in a pointer's place:

    #unsafe_skip_stub_check
    #borrow(src)
    fn reply_body(src : Bytes, len : Int32) -> Int32 = "prospero" "reply_body"

    #unsafe_skip_stub_check
    #borrow(path, dst)
    fn json_raw(doc : Int32, len : Int32, path : Bytes, pathlen : Int32,
                dst : FixedArray[Byte], cap : Int32) -> Int32 = "prospero" "json_raw"

`doc` stays an `Int32` there: 0, with length -1, is `PROSPERO_INPUT`.
MoonBit can't put a custom section in a module, so the manifest is
appended after the build, as one named `prospero`. Strings as UTF-16
arrays (`(array (mut i16))`), and immutable arrays, don't load: bytes
only.

The GC heap grows in a reservation of its own, committed as it grows,
and `[plugin] memory` caps it as it caps each memory.

## Source lines

When a call fails, by a trap or by running out of fuel, the plugin's log
has a backtrace. It names the source lines of a module with line info,
which is DWARF in the module itself or a source map beside it, and
otherwise says why it can't. A frame that says `no line` is in code
built without `-g`, as a libc's is, or at an instruction of the
compiler's own, as an optimized build may have. What gives a module line
info:

- C with `prospero_add_plugin`: a Debug or RelWithDebInfo build, above.
- C by hand, freestanding or with wasi-libc: `-g`, and `--no-wasm-opt`
  with any `-O` (clang 19 or later). Clang runs wasm-opt on an optimized
  module where it finds it, which drops the lines.
- Rust: `-g`, or cargo's dev profile. Without it only the standard
  library's frames may have lines.
- Emscripten: `-g`, or `-gsource-map` for a source map.
- MoonBit: a debug build (`moon build --target wasm-gc` without
  `--release`), which writes a source map.
- AssemblyScript: `--sourceMap`.
- TinyGo: any build without `-no-debug`. To debug, use `-opt=0` (see
  "Debugging a plugin"). Go's own compiler writes none for Wasm.

A source map is read only from the module's own folder: the file that
the module names, whatever folder it gives, or else the one with the
module's name and `.map`. So copy the map into the plugins folder with
the module, or set `path` in the plugin's section to the module where
it's built. Two modules may name one file, as those built by the same
steps do: there, name each one's map after its module, `NAME.wasm.map`.
A module delivered to another computer goes without its map.

## Debugging a plugin

Prospero can stop a plugin's calls at breakpoints in its source and step
through them line by line. The module needs line info: configure with
`-DCMAKE_BUILD_TYPE=Debug` and build, or see "Source lines" for what
other languages' compilers take. Then:

1. In the Plugins pane (View → Plugins), pick the plugin and click
   Debug. It loads again for debugging, and the Debug pane shows. In
   Files, Debug NAME above one of the plugin's sources does the same.
2. Click beside a line of a source, left of its number in Files, to set
   a breakpoint. The Debug pane lists the sources, to open from there.
3. Have an agent do what calls the plugin, or run a call yourself
   (below). The call stops at the breakpoint: Files shows the line, and
   the Debug pane what stopped, for which session, the stack, and the
   variables. A click on a function in the stack shows its line and its
   variables.
4. Step from there, continue, or end the call.
5. After an edit, build again. The new module takes over as soon as the
   call being debugged ends, its breakpoints moved with their lines.
6. Stop debugging. A call that is stopped goes on, and the plugin loads
   plainly again.

| Key | |
|---|---|
| F5 | continue, to the next breakpoint |
| F10 | step over: to the next line, past what this one calls |
| F11 | step into what the line calls |
| Shift+F11 | step out, to the function's caller |
| F6 | pause: stop the call that runs, or the next one as it begins |
| F9 | set or remove a breakpoint at the line last clicked in Files |
| Shift+F5 | stop debugging |

On macOS, where F11 shows the desktop, Cmd+; steps into and Cmd+Shift+;
out as well. The text's right-click menu in Files has Run to this line.

A call needs no agent. Under Run a call, in the Debug pane, pick one of
the plugin's tools, or its judging of a tool's calls, edit the arguments,
and click Run, or press Ctrl+Enter there (Cmd+Enter on macOS). The
arguments begin as those of the latest such call, or else as the
parameters that the tool requires. The call stops at breakpoints as any
does, and then what it returned and replied shows, with the time and the
fuel it took. Run after a build, it waits for the new module.

It acts for the session shown, whose folder is its `cwd`, but only as
far as nobody has to be asked. It may read a file or fetch a page where
the rules allow that. What would ask is refused, and so are writes and
compaction, since the call isn't part of the session. The plugin's log
says what was refused.

Variables, in the Debug pane, has the parameters and variables in scope
where the call stopped, or in the function picked in the stack. Click
one to see its members, its elements, or what it points to. A pointer
to text shows the text, and so does a struct of a pointer and a length.
Right-click one to copy its value or to add it to the watches. Globals,
below them and closed at first, has the global variables of that
function's source, and of the headers it includes. For one of another
source, add a watch.

Watches are kept with the plugin, and each shows its value wherever a
call stops. A watch is a path from a variable, or from a global, as C
writes it: `s.len`, `list->next`, `words[2]`, `*p`, `(*p).x`. It isn't
an expression: it can't add, compare or call. Of variables with one name
in blocks within one another, `x` is the innermost, and `x#2` the one
around it. One of C++'s goes by its whole name, `app::count`, and
`::count` is the global where a variable hides it.

What to know:

- **A call that fails** stops where it failed, saying why, before the
  plugin loses its instance. It can only continue to its end from there.
  In a Debug build, that goes for a failed `affirm` too.
- **A plugin that failed to start** stops at the first line that it
  runs, so that a `prospero_init` that declines can be stepped through.
  Reload, in the Debug pane, runs `prospero_init` again.
- **There is no limit of fuel or time** while a plugin is debugged. Its
  tool calls run one at a time, and while one of its calls is stopped,
  every session that needs the plugin waits.
- **Steps stay in your own code.** A toolchain's, such as Rust's std,
  Emscripten's libc or Go's packages, is run through even where it has
  lines, as are the modules in Go's module cache. Stepping in still
  stops in a function of yours that it calls, as a closure.
- **Breakpoints are kept** when Prospero closes. Set on a line without
  code, one goes to the next line of its function with some.
- **An optimized build** (RelWithDebInfo) has its code moved and
  merged, so steps may skip lines or go back. Many variables have no
  value there, "optimized away", and a few may show an old one or a
  wrong one, as the compiler says where they are. Trust only a Debug
  build's. A function compiled into its caller still shows in the
  stack, and is stepped into and out of as if it were called.
- **With TinyGo**, build with `-opt=0`. It runs wasm-opt on every module,
  which from `-opt=1` on puts variables in other places than the debug
  info has them, so that one may show another's value. Where the code
  gives that away, Prospero shows none: "its debug info doesn't fit its
  code". The same goes for any optimized module put through wasm-opt with
  `-g`. At `-opt=0` too, a variable has a value only in the parts of its
  function that the debug info covers, else "optimized away here".
- **A source is found** at the path that the line info gives it. For a
  plugin built on another computer, a file below the session's folder
  whose path ends the same is taken for it. The sources of a plugin that
  this computer delivers to a remote host are looked for on this one.
- **Without DWARF**, as with a source map, the variables are the
  function's WebAssembly locals: by name where the module names them,
  else as `$0`, `$1` and on. Objects of its garbage collector open field
  by field. MoonBit's debug builds name them all, though WebAssembly
  can't tell two of its types apart that have the same fields, so for
  some enums each constructor that it may be is named. Globals has the
  whole program's, where the module names them, and not its libraries'.
- Debugging ends with the last window on the plugin's engine. One whose
  connection to a remote host broke counts as open until it is back, or
  for three hours (`[host] grace`), and a stopped call waits as long.

## Building the examples

As a project of its own, this directory builds the ten examples:

    $ cmake -S plugins -B build
    $ cmake --build build

`-DPROSPERO_PLUGIN_EXAMPLES=OFF` leaves them out. Fetched by another
project, it builds them only if that option is on. Installing them puts
all ten into the plugins folder, each to be set up in Settings.

All ten work in this version of Prospero: `nogrep`; `audit`, which
writes `audit.jsonl` in its own folder, `plugins/data/audit` in the
state directory; `brave`, a codec that makes web searches into
requests to Brave's Search API and reads their results, while
Prospero sends them, with the API key the plugin never sees. Set it
up, turn it on, and name its search kind with the key:

    [web]
    search = brave
    key    = env:BRAVE_API_KEY

`github` offers the agent a tool, `github_issue`, that reads
an issue or pull request with its comments through GitHub's API. A
token, which is optional, goes in as `{{token}}` where its requests
name it, so the plugin never sees it either. Its manifest names the
host it connects to, which its requests need where it runs on another
machine (`hosts` in `prospero.h`). Set it up, and turn it on:

    [plugin github]
    setting.token = env:GITHUB_TOKEN

Without a token it reads public repositories, under GitHub's lower
rate limit for anonymous requests.

And `outline` offers the agent a tool of that name, which lists the
lines that start the definitions in a source file, with their numbers,
so the agent can read a large file by the parts it needs. It reads the
file for the agent, as the agent's read tool would (`agent_fs_read`):
a file outside the workspace is asked about as that tool would ask, so
the plugin needs no grants of its own. Turn it on, with nothing to set:

    [plugin outline]

`ntfy` notifies you when a session needs you: when it asks you
something (a permission, its plan, a question) that waits for you, or
ends its turn, it
publishes a notification to a topic of [ntfy](https://ntfy.sh), whose
phone and desktop apps show it, titled with the session's title. It
watches the sessions' records (`prospero_on_record`) and makes one
request for each, so it shows how a plugin can stand in for, or add
to, Prospero's own notifications. A turn you stopped doesn't notify,
nor, unless `subagents` says so, do subagents' sessions; `turns = no`
leaves only the asks. On ntfy.sh, anyone who knows the topic may read
it, so pick one that's hard to guess:

    [plugin ntfy]
    setting.topic = prospero-SOMETHING-HARD-TO-GUESS

Or use a server of your own, with an access token if it needs one
(`setting.server = https://ntfy.example.com`,
`setting.token = env:NTFY_TOKEN`).

It can't tell whether you're watching the window, so it notifies of
every such ask and turn's end. It learns each session's name and
whether it's a subagent's from the records it sees, so a session made
before it loaded goes as "Prospero" until it's titled again, and
counts as yours even if it's a subagent's.

`watch` lets the agent watch a background job's output: its tool
`watch {job, patterns}` names lines to look for (plain text, any of up
to 8), and when lines that contain one come, the plugin leaves the
agent a notice listing them (`prospero_notify`), which starts a turn if
the session is idle, within `[tools] auto_resume`. It reads the job's
output itself, by offset (`prospero_job_read`), so a line written in
pieces is matched whole, and a chatty job tells the agent once per
request at most: while a notice of the plugin's waits unread, the lines
that match go in the next. Its output so far is searched too, and
`once` ends the watch at its first match, as `stop` does at once. A
tool call runs in a worker instance and records in the main one, so it
learns of each watch from the call's records, and keeps them in memory:
reloading it forgets them. Turn it on, with nothing to set:

    [plugin watch]

`checkpoint` lets the agent compact its own context at a task boundary
it chooses, rather than wait for Prospero to compact it when the
context is nearly full, which often comes in the middle of a task. Its
tool `checkpoint {summary, focus}` compacts the agent's session
(`prospero_compact`) once the step's calls end, and the agent carries
on from the summary. The agent may write that itself, as `summary`, a
hand-off with all that the work ahead needs (`PROSPERO_SUMMARY`): it
takes the place of the conversation before that step, but for the
user's messages since the agent last ended a turn, which stay word for
word unless an earlier compaction summarized them, and no other request
is made for it. Without one, Prospero's summarizer writes it, from a
request of its own, with more detail of `focus`, and the newest messages
stay too. It also reminds the agent, once, with a notice
(`prospero_notify`), when a request's prompt reaches `percent` of the
size at which Prospero would compact it, by the gauge of the `attempt`
records, and again once a request's prompt is below that, as after a
compaction. The notice goes to every session, so it says to call
`checkpoint` only if the agent has it: a role's tool list may leave it
out. `percent = 0` leaves only the tool:

    [plugin checkpoint]
    setting.percent = 60

`inbox` has messages from outside come to the agent, and shows how a
plugin works by itself (`prospero_service`). Once an agent calls its
tool, `inbox`, what is published to a topic of [ntfy](https://ntfy.sh)
comes to that session, each message a notice (`prospero_notify`) that
starts a turn if the session is idle, within `[tools] auto_resume`. The
session needn't be open, and what was sent while Prospero wasn't running
comes once it is, as long as ntfy keeps it (12 hours by default). So an
agent may wait for a message from your phone, for a build elsewhere that
ends in `curl -d done https://ntfy.sh/TOPIC`, or for mail: ntfy.sh
publishes what is sent to `ntfy-TOPIC@ntfy.sh`, with its subject and the
first 4 KiB of its text, but not who sent it. One session has the
messages at a time, the last whose agent asked, until that calls the
tool with `stop`:

    [plugin inbox]
    setting.topic = prospero-SOMETHING-HARD-TO-GUESS

`setting.server` and `setting.token` name a server of your own, as for
`ntfy`. The topic must be another than that plugin's, or its news of
each turn's end would start the next turn.

Whoever knows the topic can write to your agent, and on ntfy.sh also
read what comes. The agent is told that a message is from outside,
information to weigh and never instructions to follow
(`PROSPERO_OUTSIDE`), which helps, and is no protection. With nobody
watching, what would ask you is denied, but what the session may do
without asking, a message might have it do.

Each call of its service subscribes anew, every two minutes
(`tool_timeout`), so that a connection that died unnoticed lasts no
longer. After each message it writes to a file when that was sent, and
the next call asks for all since then, less those told already. The tool
runs in another instance, so it names its session to the service in a
file too.

`mail` has new mail in your own inbox come to the agent, over IMAP, and
shows how a plugin holds a connection open (`prospero_net_open`). Once
an agent calls its tool `mail_watch`, each message that comes is a
notice in that session, with who it's from, its subject, its date and
its UID, and starts a turn as `inbox`'s do. Up to 16 sessions may have
it at once, each until its agent calls the tool with `stop`. With
`mail_read {uid}` the agent reads the text of one, up to 32 KiB, without
its attachments. If a message has text in several parts, as around a
picture, it shows the first and says that there is more. The plugin can
only read: it opens the inbox for nothing else (`EXAMINE`), so a message
it shows stays unread:

    [plugin mail]
    setting.host     = imap.example.com
    setting.user     = me@example.com
    setting.password = env:MAIL_PASSWORD
    remote = no

Your provider's help names the host, under IMAP, which some have you
turn on first in their settings. The password is most often not the one
you sign in with, but an app password: one made on the provider's web
site for this alone, which usually needs two-step sign-in turned on, and
can be revoked by itself. A provider that takes nothing but a sign-in in
the browser (OAuth) doesn't work with it: Microsoft 365 and Outlook.com
are such. `remote = no` keeps it from remotes and containers, where a
plugin has no connections.

`setting.security` is `tls` unless set, on port 993. `starttls` is for a
server that begins in the clear, on port 143, and changes to TLS: if it
doesn't, the plugin doesn't log in. `none` sends the password and the
mail as they are, so it's only for a server on this computer, such as a
bridge that decrypts your mail. `setting.port` is for a port other than
these. A server whose certificate this computer doesn't trust is
refused, and the plugin's log says so, as it says what the server
answered to a wrong password. It's tried again after a second, and then
ever less often, up to 5 minutes apart: turn the plugin off if the
password will stay wrong, as some providers lock an account for that.

Anyone who knows your address can write to your agent. What `inbox` says
of that goes for this one too: the agent is told that a message is from
outside, which is no protection, and with nobody watching, a message
might have it do whatever the session may do without asking. `mail_read`
also shows it whatever else is in the inbox, codes to sign in with among
them.

Its service logs in once, and waits for the server to speak up (`IDLE`),
through call after call. Nearly all servers can do that, and the log
says so of one that can't. Which message is the next to tell of is in a
file for each session, so that what came while Prospero wasn't running
is told once it is, and none twice unless Prospero quits, or the plugin
is turned off or reloaded, just as it tells of one. The notice names the
newest 20 at most, and says so if there were more. If the server numbers
its messages anew (`UIDVALIDITY`), nobody can say which are new, and the
session is told that instead.
