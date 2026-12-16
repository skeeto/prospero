# Prospero plugins

A plugin is a WebAssembly module that Prospero runs in a sandbox:
[prospero.h](prospero.h) is its ABI, and [examples](examples) has five
(`nogrep`, `audit`, `brave`, `github`, `outline`). This directory is
also a small CMake project for building plugins, which configures
nothing of Prospero itself, so a plugin's own project can fetch it
rather than copy the header.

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
fetches and builds the whole application. The project's own languages
don't matter, since plugins are built by a separate compiler (below):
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

The `-I` directories are prospero.h's (so `#include "prospero.h"`), the
current source directory, and the directory of each source and of the
manifest. `prospero_manifest("file.json")` embeds the manifest with the
assembler's `.incbin`, which searches those, so the build works from any
directory.

- `SOURCES`: C files, relative to the current source directory. Each is
  compiled on its own, and a change to one, or to a header it includes,
  rebuilds it.
- `MANIFEST`: the JSON file the sources embed. Naming it here only
  makes a change to it rebuild the module; the embedding is the
  source's `prospero_manifest`.
- `FLAGS`: more arguments for clang, given to both compiling and
  linking, each step ignoring those it doesn't use: `-DDEBUG=1`,
  `-Wl,--export=NAME`.
- `NO_INSTALL`: no install rule.

The target `NAME` has the module's path in its property
`PROSPERO_WASM_FILE`. The target `prospero::plugin_headers`, and the
variable `PROSPERO_PLUGIN_INCLUDE_DIR`, name prospero.h's directory, for
builds of one's own.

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

## Building the examples

As a project of its own, this directory builds the five examples:

    $ cmake -S plugins -B build
    $ cmake --build build

`-DPROSPERO_PLUGIN_EXAMPLES=OFF` leaves them out. Fetched by another
project, it builds them only if that option is on. Installing them puts
all five into the plugins folder, each to be set up in Settings.

All five work in this version of Prospero: `nogrep`; `audit`, which
writes `audit.jsonl` in its own folder, `plugins/data/audit` in the
state directory; `brave`, a codec that makes web searches into
requests to Brave's Search API and reads their results, while
Prospero sends them, with the API key the plugin never sees. Set it
up, turn it on, and name its search kind with the key:

    [web]
    search = brave
    key    = env:BRAVE_API_KEY

`github` offers the agent a tool, `github_issue`, that reads
an issue or pull request with its comments through GitHub's API. Its
requests go only to the hosts granted to it, and a token, which is
optional, goes in as `{{token}}` where its requests name it, so the
plugin never sees it either. Set it up, grant the host, and turn it
on:

    [plugin github]
    hosts         = api.github.com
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
