# Configuration

Prospero reads one INI file:

- `$XDG_CONFIG_HOME/prospero/prospero.ini`, which defaults to
  `~/.config/prospero/prospero.ini`;
- on Windows, home is `%HOME%`, else `%USERPROFILE%`, and
  `%APPDATA%\prospero\prospero.ini` is used only while there is none
  under home.

`-c FILE` names another. Until a setting is first saved, there is no
file, which is the same as an empty one: nothing is configured. The
first save, from Settings or by the agent, writes the file from its
built-in copy, whose comments document every section and key: read it
there for the full list. Changes take effect while Prospero runs.
Session → Open configuration folder shows the file in its folder.

The Settings pane ([View → Settings](view:settings), or <kbd>Ctrl+,</kbd> and
<kbd>Cmd+,</kbd> on macOS) edits the file in place, a page for each section,
changing only the lines it sets and keeping your comments. The model
and shell lists on the Prompt's status line end with Endpoints and models...
and Shells..., which show their pages. Its top line says which file it edits.
[Diagnostics](settings:diagnostics), at the end of its list, shows each
problem found in the files, with where it is; a bad value falls back to
its default. Select text there to copy it, or Copy all for every one,
a line each, to paste into a bug report or an editor.

The search field above the pages (<kbd>Ctrl+F</kbd>, or <kbd>Cmd+F</kbd> on macOS, while
Settings has the focus) finds a setting by name: keys that match come
first, then those whose section's name matches, then those whose
description does. Every word typed must match. Pick a result, or press
<kbd>Enter</kbd> for the first, to go to that setting on its page. <kbd>Esc</kbd>, or
the X at the field's end, empties it.

**Open in editor**, beside Reload, opens the file itself in your
editor (`[ui] editor`, else `$VISUAL` or `$EDITOR`), to edit it by
hand, in an editor with a window of its own: a `[ui] editor` that runs
in a terminal, such as `vim`, is refused here, as for drafts (plans
open in a Terminal tab), while on macOS one named only by `$VISUAL` or `$EDITOR` gives
way to the default text editor. A missing file is first created: from
the built-in copy, as by a first save, or empty for one named by `-c`.
Once the editor exits, Settings reads the file again.
Cancel stops the editor and keeps the file as it left it.

The state directory holds the sessions, those in the Trash too, the
window's layout (with the paths of the files open in Files) and
`gui.log`: `$XDG_STATE_HOME/prospero`, else
`~/.local/state/prospero`, which no other account on the computer can
enter. On Windows `%LOCALAPPDATA%\prospero` is used while there is
none under home. `--statedir DIR` names another, for a separate
instance; on macOS and Linux one that is there keeps its permissions.

## The agent changes it

Ask the agent about Prospero, or to change a setting, and it reads
Prospero's own skill ([Skills](help:instructions#skills)): this Help,
and every setting with its type, default and meaning. Its answers link
what they name, a Help topic, a setting or a pane, and a click there
goes to it. A link to a file opens it in the Files pane
([Files](help:sessions#files)); a link in Help, the greeting or
Diagnostics to a file opens nothing.

It changes the file with its edit and write tools. Each change asks
you first, with no Always, even where its writes need no asking, but
not in Bypass mode ([Permissions](help:permissions)). Once written,
Prospero reads the configuration again at once: the agent is told of
any problem in what it wrote, and Settings and the window show the
change. A session on a remote host changes that host's file.

## Includes

Above the first section, `include = FILE` adds a shared file, such as
a team's endpoints and models, whose settings yours may override
below it. A relative path is from your file's directory, and `~/` is
your home directory. An include may be an http or https URL, fetched at startup,
kept, refreshed in the background, and optionally pinned to a
SHA-256.

The Settings pane never edits an included file. An included file
cannot choose what runs, so these are ignored in one:

- plaintext secrets (a `key` not written as `env:NAME`), and secrets
  read from files (`file:PATH`);
- `[remote]`, `[container]`, `[sandbox]`, `[shell]`, `[mcp]`,
  `[command]`, `[plugin]`, `[desktop]` and `[web]` settings;
- `[tools] path_prepend`, `path_append`, `shells` and `git`;
- a `[tools] shell` other than `auto`, `sh`, `bash`, `powershell` or
  `cmd`;
- `[ui] editor`, `[ui] editor_line`, `[ui] editor_remote` and
  `[ui] terminal`.

## Color themes

A `[theme NAME]` section is a color theme of your own, which
`[ui] theme = NAME` or View → Theme picks:

```ini
[ui]
theme = dusk

[theme dusk]
base = dark
panel = #1e2030
text = #c8d3f5
link = #82aaff
```

Colors are `#rgb` or `#rrggbb`. A theme starts from the built-in theme
its `base` names, `dark` (the default) or `light`, so it sets only the
colors it changes. Hover and pressed shades of buttons, fields and
scrollbars follow their color unless set too. A chart colors its series in turn
with `chart_1` through `chart_10`, and a quantity from `chart_low` to
`chart_high`. The Settings pane lists every color of
a theme with a swatch, the base's color as the hint, and a change there
recolors the window at once. `system`, `dark` and `light` name the
built-in themes and cannot be reused.

A theme is an ordinary section, so it may come from an include.

The [monocream](https://github.com/skeeto/prospero/blob/master/assets/themes/monocream.ini)
theme, by Stian Gudmundsen Høiland (stianhoiland), lists every color there
is to set as well: a minimal, monochrome-ish, amber, no-blue dark theme
inspired by the plan9's sam color palette--but dark!

## Session titles

After a session's first turn, its model is asked for a title, on the
conversation as it stands: a server with a prompt cache already holds
nearly all of it, so the request costs little more than the title it
writes. It runs only while the session is idle, and a prompt sent
meanwhile goes at once, the title asked for again after that turn.
Its tokens count in the session's usage, and in its cost, whether or
not its title is used.

A model of its own, small and fast, may title sessions instead, from
the first prompt and the reply, with `titler` in the model's section,
as `MODEL` or `ENDPOINT/MODEL`; `titler = none` keeps the first prompt
as the title:

```ini
[model claude-opus-5-5]
titler = claude-haiku-5-5

[model local-model]
titler = none
```

## Approving web includes' urls

A file included by URL can change at any time, so a url it gives an
endpoint or MCP server gets nothing of yours until you approve it:
an environment variable a value takes (`env:NAME`, from either file),
a `key`, `token`, `client_secret` or `header.NAME` your own file adds,
or your `trust = yes` for the server. Until then Prospero does not
contact that url at all.

A session about to use such an endpoint or server asks once, listing
each url and what would go there. Allowing it holds for good, for
every session, and answers every other session waiting on the same
thing. Should the include change the url, it asks again. A session
nobody watches (`prospero run`) cannot ask, and says so. The section's
page in Settings also has Approve, and `prospero approve` lists what
waits, `prospero approve URL` approving it, also for an engine on
another host. Approvals are kept by the url's SHA-256 in the state
directory's `approvals.json`. Bypass mode does not approve them.

A url from a local include, or from your own file, needs no approval.

## Signing in with ChatGPT

A ChatGPT subscription can run Prospero's sessions, billed to the plan
rather than by the token. In Settings, at Endpoints, choose Add
endpoint..., name it, and pick **chatgpt: ChatGPT, signed in to your
account**: its URL is filled in. On its page, **Sign in** opens the
browser at ChatGPT's sign-in; once you sign in there, the browser comes
back to Prospero, and the page says who is signed in and on which plan.
Then pick its models, such as `gpt-5-codex`, as any others.

The browser returns to this computer at `localhost:1455` (else 1457),
as for OpenAI's Codex CLI, so sign in on the computer that runs the
engine; `prospero endpoint auth NAME` does the same from a terminal.
The tokens are kept in the state directory, readable only by you, and
refreshed as they expire. **Sign out** forgets them. A remote host that
relays its model calls through this computer uses this sign-in, and
needs none of its own. When the plan's usage limit is reached, the turn
ends saying when it resets.

`kind = responses` is the same API with an OpenAI API key instead,
billed by the token.

## Signing in with GitHub Copilot

A GitHub Copilot plan, Copilot Free included, can run sessions too.
Add an endpoint and pick **copilot: GitHub Copilot, signed in to your
account**. On its page, **Sign in** shows a code and opens GitHub's
page, where you enter it and authorize Prospero; the page then says who
is signed in and on which plan. The code can be entered in a browser on
any computer, and `prospero endpoint auth NAME` prints it in a
terminal, so this works for an engine over ssh as well.

GitHub gives each app its own models, and Prospero's own app gets only
the older ones, such as `gpt-4o`, `gpt-4o-mini` and `gpt-4.1`, not the
newer models your plan offers on github.com. The endpoint's
`client_id` setting signs in as another OAuth app instead, at your own
risk, and `integration_id` names the product the requests are for (the
`Copilot-Integration-Id` header), when Copilot says a model "is not
available for integrator". If the account has no Copilot, the sign-in
fails with a link to sign up for Copilot Free.

## The built-in model

An endpoint of kind **builtin** is Gemma 4 E2B, a small model by Google
(Apache 2.0) that Prospero's own window runs, on this computer's
processor: no server, no account, nothing sent anywhere. The first-run
card's Download sets it up; so does Add endpoint... with **builtin**,
then Download on its page, which also shows where the file is. The file
is 3.3 GB, from Hugging Face, kept in the state directory's `models`
folder.

It suits trying Prospero out, not real work: it is slow, and a 2B
model makes many more mistakes than a service's. It takes a processor
with AVX2 (x86-64) or the dot product instructions (arm64, every Apple
processor), and 6 GB of memory; on another, its page says why it can't
run. It answers one request at a time, so a second session's turn says
"1 in line" until the first's is done. Its sessions wait, paused, while
Prospero's window is closed, and go on once it opens. It reads no
images. A remote host with no endpoint of its own can use it too, while
this window is open: its sessions' turns run here, in the same line.
Its sessions get fewer tools (read, write, edit, shell, grep and glob)
and are asked to test their work, which a small model needs.

## Plugins

A plugin is a WebAssembly module, named by a `[plugin NAME]` section of
your own prospero.ini, that judges the agent's tool calls before they
run, watches what the sessions do, offers the agent tools and skills of
its own, offers a web search service that `[web] search` may name
(Web search), or works by itself, as to wait for a message. It may let a
call run, refuse it
with a reply the agent reads (as a hint to search an index instead of
grepping a huge tree), ask you about it, or allow it, answering the
asks the call raises (never for a path you denied, a configuration file
or Prospero's state directory). It runs inside Prospero's engine,
limited to what Prospero gives it, on a budget of fuel. It may keep
files in its own folder, `plugins/data/NAME` in the state directory, and
use the folders that `read` and `write` grant it (separated by `;`),
nothing else.

    [plugin nogrep]
    setting.root = /src/mono
    setting.hint = Use csearch PATTERN instead: it searches the index.

The module is `plugins/NAME.wasm` beside prospero.ini unless `path`
says otherwise, and each `setting.KEY` is a setting it reads. A module
put in that plugins folder shows in Settings under Plugins, to be set
up from its page, turned off until you turn it on; dropping a `.wasm`
file on Settings puts it there. The settings its manifest declares are
rows of its page, each described in its tooltip, with its default.

A plugin's tools are offered to sessions as your commands are, as
their roles allow, and run without asking: turning the plugin on is
their permission. `offer = roles` in its section keeps them to roles
that name them, as `tools = +NAME`: a session with no role doesn't have
them, nor does a subagent unless its own role names them. The plugin's
page says which roles have them. A tool may also act for the agent, reading and
writing its files and fetching pages as its own tools would, with no
grant: what those tools would ask about is asked about as the call
runs, naming the plugin, and Always covers the agent's own tools too.
A tool may show you something of its own in its row, in place of its
reply: text, or images from the plugin's folder. Output then shows
what the agent read.
A tool may come with one of the plugin's skills
([Skills](help:instructions#skills)): the agent doesn't have it until it
loads that skill, or you do with `/NAME`, unless its role names the
tool. The plugin's page lists its skills, and the tools each brings.
Plan mode runs only those its manifest says only read. `tool_timeout` is how many seconds a call of one may take (120).
A plugin's own requests may go to any host, but those of one that this
computer delivers to a remote or a container
([Hosts](help:hosts#a-remote-with-no-models-of-its-own)) only to the
hosts of its settings that are URLs and those its manifest names. So may
its connections, for what isn't HTTP, such as mail, but on those other
machines it has none. A setting its manifest declares a secret, such as a token, is set as
`env:NAME`, `file:PATH` or the value, and the plugin never sees it:
Prospero puts it in the requests that name it. On a connection it is
sent only under TLS, unless the plugin opened it as one that never has
any, and there a server that repeats it shows it to the plugin.

    [plugin github]
    setting.token = env:GITHUB_TOKEN

A plugin that fails, or takes longer than `timeout` seconds, asks about
the call instead, and a call that takes too long is cancelled; one
that can't load asks about every call it might judge, so `enabled = no`
is the way to set it aside. A plugin that watches gets each session
record its manifest names, after the judgments waiting; past 1024
waiting, they are dropped and counted. A plugin whose new
module doesn't load keeps judging with the one it had, and says so;
Reload loads its module again. View → Plugins shows each plugin's state
and its log, what it judges, the searches, tools and skills it offers
and their calls, what it uses, its records, and a button to show its
folder, and
the agent's writes in the plugins folder ask, as
writes to prospero.ini do. The plugin ABI and examples are in the
source's `plugins` folder. A plugin built with wasi-libc, Rust's std,
Go or Emscripten (for WASI) works too, what it prints going to its log,
and its language's own files, but Emscripten's, being those of its folder
and of the folders you grant it.

A plugin may work by itself for as long as Prospero runs, as to wait for
mail, and leave a session's agent a notice when something comes. That
may start a turn if the session is idle, as a job's end does (`[tools]
auto_resume`), also in a session that isn't open. Nobody watches such a
turn, so what would ask you is denied, or waits for you if the session
is [shared with mobile devices](help:mobile), but what the session may do
without asking, it does: mind that before you have an agent wait for
what strangers may send. Once it has read such text, it can't message
your other sessions, nor save memories, until you write to it again or
answer a question of its own. It may still change the project's files,
though, such as `AGENTS.md`, which they read. With the example `inbox`,
messages that your phone, a script or a mail sends to a topic of
[ntfy](https://ntfy.sh) come to the agent that asks for them with its
tool. View → Plugins says what such a plugin waits for, and why it fails
if it does.

A plugin that you write, built with its debug info, can be debugged.
Debug, in the Plugins pane or in the Files pane over its source, loads
it for that and shows View → Debug. A click beside a line of the source
sets a breakpoint, and a call of the plugin stops there: Files shows the
line, and the Debug pane the stack and the variables, with buttons to
step, continue or end the call ([the
keys](help:keys#debugging-a-plugin)). Under Watches, add what to see at
every stop, such as `list->next` or `words[2]`. A call that
fails stops too, where it failed. Run a call, in that pane, calls one of
the plugin's tools without an agent, with the arguments that you give,
and shows its reply. While a call is stopped, every session
that needs the plugin waits, and a plugin being debugged has no limits
of fuel or time, so stop debugging once you're done. Build it again, and
the new module takes over with the breakpoints in place.

A remote, WSL distro or container with no models of its own, which
uses this computer's, runs your plugins too, unless a plugin's section
says `remote = no`: its module goes there, and its requests come back
through this computer, which keeps its secrets
([Hosts](help:hosts#a-remote-with-no-models-of-its-own)).

## Settings worth knowing

- **API keys** never go in the file: `key = env:NAME` reads one from
  the environment variable NAME, and `key = file:PATH` from a file
  holding just the key (PATH absolute or under `~`). A file suits an
  engine whose environment you cannot set, such as one on a remote
  host or in WSL, where the host's own configuration names a file
  there. Keep it private (`chmod 600`).
- **`[model] price`**: the model's price for the cost in Info, in
  dollars per million tokens, as `INPUT OUTPUT [CACHE_READ
  [CACHE_WRITE]]`: an omitted cache read costs a tenth of input, and
  an omitted cache write a quarter more than input. `price = 0` is
  free, and `price = none` leaves the model unpriced. Without it,
  Anthropic's models have Anthropic's list prices (as of November
  2026), by the id the response names, else the one sent, whichever
  endpoint serves them, so a proxy's alias for a Claude model is
  priced as that model; others have no price. A ChatGPT or Copilot
  sign-in has none, as a plan pays for it, and the built-in model is
  free:

      [model large]
      price = 0.6 2.4

- **[`[tools] path_prepend`](settings:tools#path_prepend) and
  [`path_append`](settings:tools#path_append)**: directories, separated
  by `;`, added before and after PATH, for the agent's commands, its
  shell and ripgrep, and for the editor and ssh. On macOS, Prospero
  started from the Finder, the Dock or Spotlight takes its environment
  from your login shell, as a terminal would have it (a profile can
  tell by `PROSPERO_RESOLVING_ENVIRONMENT=1`; one taking over five
  seconds is stopped). Started from the Start menu or a desktop menu,
  it has a shorter PATH than a shell gives it:

      [tools]
      path_prepend = ~/.local/bin; /opt/homebrew/bin

- **[`[tools] shell`](settings:tools#shell)**: the agent's shell for new sessions: `auto` (on
  Linux and macOS `bash` on PATH, which models expect, else `/bin/sh`;
  on macOS a Homebrew or MacPorts bash ahead of the system's own bash
  3.2, whose limits the agent is told;
  on Windows, `sh.exe` or `busybox.exe` next to Prospero or on PATH,
  else PowerShell, then `cmd`), `sh` (`/bin/sh`, even where that is
  bash), `bash` (not a keyword on Windows, where it is a program),
  `zsh` (likewise; the agent is told it is not bash, though it is
  never auto's choice), `powershell`, `cmd`, a `[shell]` section's name, or a program by its
  path or name. A
  session keeps the shell it began with, until you switch it (see
  Sessions and modes). Each command starts in the working directory:
  a `cd` or an export does not carry to the next. `builtin`, for
  bash (builtin), was removed in 0.25.0: here Prospero warns and uses
  `auto`'s shell, and a `shells` list drops it with a warning.
- **`[shell NAME]`**: a shell you name, for `[tools] shell`, `shells`
  and the shell picker. `program` is a path, a name on PATH, or `sh`,
  `powershell` or `cmd`, and defaults to NAME. `login = true` starts
  it as a login shell (`sh -l`, PowerShell with your profile, cmd with
  its AutoRun). On Windows, MSYS2's and Git's profile then keep the
  working directory and Prospero's PATH, after their own directories
  (`env.MSYS2_PATH_TYPE = minimal` for MSYS2's own default, which
  drops it). w64devkit's sh, which finds `~/.profile` by HOME alone,
  gets HOME as w64devkit's own window sets it, `%USERPROFILE%`, when
  Prospero has none, as when started from the Start menu (a home set
  in `w64devkit.ini` needs `env.HOME`). `env.NAME` sets a variable for
  its commands, and Open in external terminal's (a value, or `env:VAR` from
  Prospero's own environment). `path_prepend` and
  `path_append` add directories around `[tools]`'s, `description`
  tells the agent what the shell is for, and `sandbox = no` runs its
  commands outside the sandbox (below):

      [shell msys2]
      program = C:/msys64/usr/bin/bash.exe
      login = true
      env.MSYSTEM = UCRT64
      description = MSYS2 UCRT64, with pacman to install packages

  On Windows, `program = wsl` runs commands in WSL, in the `sh` of
  the distro that `distro` names (by default the default one), in the
  working directory as WSL sees it (`/mnt/c/...`). Its `path_prepend`
  and `path_append` are Linux directories, `~` for the distro's home,
  and its `env.NAME` reach Linux through `WSLENV`. A command stopped or
  killed ends its Linux processes too. To run a whole session inside a
  distro, its files and tools Linux's, connect to the distro as a host
  instead (Hosts):

      [shell debian]
      program = wsl
      distro = Debian
      path_prepend = ~/.local/bin
      description = Debian, with apt to install packages

  A shell with `sandbox = no` lets a session out of the sandbox for a
  while ([Permissions](help:permissions#the-sandbox)), as the Permissions
  pane does with no shell of its own: switch the
  session to it with the shell picker or `/shell NAME`, and back when
  it is done. Only you switch to it: `[tools] shells` leaves it out,
  with a warning, so the agent never picks it, though a subagent starts
  in its parent's shell. `[sandbox] mode = required` refuses its
  commands:

      [shell open]
      program = bash
      sandbox = no
      description = Unsandboxed, for sudo and changes to the system

  `network` (`full`, `external`, `localhost` or `none`) takes the place
  of `[sandbox] network` for a shell's commands, so you choose a
  session's network by its shell, by its role, or in the Permissions
  pane ([Permissions](help:permissions#network)). The agent may pick a
  shell that denies more than the session's, never one that allows what
  the session's denies:

      [shell offline]
      program = bash
      network = none

- **[`[tools] shells`](settings:tools#shells)**: shells the agent may pick per command, by name,
  separated by blanks. The shell tool then lists them and takes one by
  name. A name not found is left out, with a warning.
- **[`[tools] git`](settings:tools#git)**: the git that the Changes pane runs (see
  [Sessions and modes](help:sessions)), by its path or its name on
  PATH (with `path_prepend` and `path_append`); empty for `git`. On
  macOS, `/usr/bin/git` without the Command Line Tools counts as
  missing, rather than asking to install them. The branch on the
  session bar needs no git. A remote host's engine uses its own
  configuration's.
- **`[sandbox]`**: the system's sandbox around the agent's commands
  ([Permissions](help:permissions#the-sandbox)): `mode` (`auto`, the
  default, `off` or `required`), `network` (`full`, the default,
  `external`, `localhost` or `none`), `writable` folders beyond the
  workspace (such as a tool's cache you share with the sandbox), and
  `services` to let through (`docker`,
  `tmux`, `display`, `editors`, `tailscale`, `dbus`, `windows`, `xpc`). Only your own file may set it.
- **`[command NAME]`**: a program the agent runs as a tool of its own,
  named NAME, with no shell. `usage` is a form in a man page's synopsis
  notation, and `usage.NAME` another, which the agent's words must
  match; paths tagged `<x:read>` or `<x:write>` go through the guard,
  and `{words}` are passed but never shown, to harden a program that
  reads its own config. `<x:any>...` takes any words, unchecked, as
  `usage = cymbal [<args:any>...]`, in a form with no options;
  `readonly = yes` lets plan mode run such a form, on your word. `program` defaults to NAME, and one in a
  directory the agent may write to is refused. Only your own file's
  count; a role's tools list names them as it names tools, and
  `offer = roles` keeps one to the roles that name it. It is not a
  sandbox: a program does as it likes with what it is given. A
  command's page in Settings shows whether sessions are offered it and
  why not:

      [command rg]
      usage = rg {--no-config} [-in] [-g <glob>]... [--] <pattern> [<path:read>...]
- **[`[plan] prompt`](settings:plan#prompt)** and
  **[`[plan] prompt_file`](settings:plan#prompt_file)**: instructions
  of your own for Plan mode, added to what the agent is told as it
  turns on, the file's contents after prompt, read each time:
  absolute, under `~`, or relative to the configuration file, at most
  256 KiB, and not from an include by URL
  ([Plan mode](help:plan#your-own-instructions-for-plan-mode)).
- **[`[ui] editor`](settings:ui#editor)**: the command that opens a draft (<kbd>Ctrl+G</kbd>), a plan
  or the configuration file in an editor, given the file as one more
  word, and the editor of the Files pane's Open in editor. For a
  draft, a plan or the configuration file it must wait until you are
  done, as `code --wait`, `subl -w` or `gvim -f` do, and for a draft
  or the configuration file open a window of its own. Empty, it is
  `$VISUAL`, else `$EDITOR`, else on macOS the default text editor,
  which you then quit; on macOS a terminal editor named only by
  `$VISUAL` or `$EDITOR` gives way to that default for drafts and the
  configuration file. Open in editor and Edit plan run an
  editor that runs in a terminal (`vim`, `nvim`, `nano`, `hx`,
  `emacs -nw`) in a Terminal tab of the file's session
  ([Files](help:sessions#files)), on Linux and macOS through your login
  shell, so `$PATH` and the rest of your profile apply; a profile that
  starts something interactive, such as `exec tmux`, can skip it where
  `PROSPERO_TAB` is set: to `edit` there (`PROSPERO_EDIT_FILE` works
  too). On Windows, which has no login shell, it
  is found on PATH and runs through cmd.exe. Another host's file (over
  ssh, in WSL or in a container) opens in a Terminal tab there
  ([Hosts](help:hosts#sessions-on-a-remote)), with this editor only if
  it runs in a terminal: as written on a host of the same OS family
  (Windows, or not), else by its name alone, as `nvim`; otherwise that
  host's own `$VISUAL` or `$EDITOR` runs there, else `vi`, never this
  computer's. An editor with a window of its own still opens a file in
  a container's folder mounted here, or in a WSL distro, here, and an
  ssh remote's file and plan too when it reaches them over ssh itself
  (`gvim`, `mvim`, `vim` or `nvim` in a window, by `scp://`; `emacs` and
  `emacsclient` by `/ssh:`), else as `[ui] editor_remote` says. Started
  from the Finder or a desktop menu, Prospero has no `$VISUAL` or `$EDITOR`: set this,
  with a full path if need be. On Windows its program is looked for by
  its full path or on PATH, and run by the full path found, so a
  program of that name in the file's folder never runs instead, and a
  relative path does not work.
- **[`[ui] editor_line`](settings:ui#editor_line)**: the command that
  the Files pane's Open in editor runs, for an editor whose arguments
  for a line Prospero does not know: `{file}` is the file's path,
  quoted already (do not put it in quotes), `{line}` its line and `{col}` its column (1 if none), as in
  `myedit --goto {file}:{line}`; with no `{file}`, the path goes last.
  Empty, it is the editor's command with the arguments its editor
  takes: `code -g`, `cursor`, `windsurf`, `zed`, `subl`, `gvim +N`,
  `emacs`, `gedit`, JetBrains' `--line`, `mate` and `kate`'s `-l`,
  `notepad++ -n`. Open in editor does not wait for an editor with a
  window of its own; one that runs in a terminal (`vim`, `nano`,
  `emacs -nw`) runs in a Terminal tab of the file's session, as
  `[ui] editor` says, and one opened by a terminal of its own, as
  `alacritty -e nvim`, opens as a window would. On Linux with no editor set at all, Open in
  editor opens a Terminal tab with your login shell's `$VISUAL` or
  `$EDITOR`, else `vi`. Another host's file gets it only on a host of
  the same OS family, and only when it runs in a terminal; otherwise
  as `[ui] editor` says, an ssh remote's file opening here in an
  editor that reaches it, `{file}` its address.
- **[`[ui] editor_remote`](settings:ui#editor_remote)**: the command
  that opens an ssh remote's file here, from Files' Open in editor and
  Edit plan, in an editor that reaches it over ssh itself
  ([Hosts](help:hosts#sessions-on-a-remote)). As `[ui] editor_line`,
  with `{file}` the path there and `{host}` the remote's `ssh`
  destination as written, both quoted already: `fresh ssh://{host}{file}`,
  or `gvim --remote-silent +{line} scp://{host}/{file}`. Empty, a known
  editor gets its own address (`scp://` or `/ssh:`), and any other a
  Terminal tab there. It must open a window of its own, and for a plan
  wait until you are done; its ssh has no terminal to ask for a password
  in.
- **[`[ui] terminal`](settings:ui#terminal)**: the terminal that Open in external terminal opens: on
  macOS an application's name (`iTerm`, `Ghostty`), elsewhere a program
  (`wt.exe`, `konsole`, `kitty`, `wezterm`), whose options for its
  folder and command Prospero knows; another gets `-e`.
- **[`[terminal] agent`](settings:terminal#agent)**: whether the agent
  may read the session's Terminal pane tabs (read_terminal), for which
  the engine keeps a copy of each tab's screen. What is typed at
  password prompts is hidden from it ([Sessions](help:sessions)).
- **[`[terminal] integration`](settings:terminal#integration)**: whether
  a tab's zsh, bash or PowerShell runs Prospero's hooks around your
  startup files, marking its prompts and commands and saying its folder:
  Run in Terminal then knows when a tab waits at its prompt, the agent
  hears how a block it ran ended, and a tab keeps a record of its
  commands ([Sessions](help:sessions#shell-integration)).
- **[`[ui] notify`](settings:ui#notify)**: desktop notifications while the window is in the
  background, minimized, or showing another session: `allow` when a
  permission ask waits for your answer, `done` when a session stops by
  itself (finished, failed, or out of budget, not stopped by you), or
  `none`. Both by default. Clicking one brings the window to that
  session, and one that no longer matters goes away by itself. A window
  kept running in the background still tells of sessions done. Where
  notifications are off or unavailable, the window asks for attention
  instead (a flashing taskbar button, a bouncing Dock icon). On macOS
  only Prospero.app can show them, after you allow it once.
- **[`[ui] mentions`](settings:ui#mentions)**: `false` turns off the
  `@` picker of files, folders and sessions in the compose box, leaving
  `@` as plain text. On by default.
- **[`[ui] spellcheck`](settings:ui#spellcheck)**: misspelled words in
  the compose box get a wavy underline, and a right click on one offers
  suggestions and Add to dictionary at the top of its menu. `auto`, the
  default, asks the system's own checker in your languages (macOS's,
  Windows', or Enchant's on Linux, with Hunspell's dictionaries), and
  learned words go to the list it shares with your other programs.
  `off` turns it off, or name languages separated by `;` (`en_US; fr`):
  a word any of them knows is right. Code, paths, mentions and
  identifiers are left alone, as is the word you are still typing.
- **[`[ui] keep_awake`](settings:ui#keep_awake)**: `true` keeps the
  computer from going to sleep for want of input while a session open in
  the window works, here or on another host, and lets it sleep again
  once none does. A session waiting for your answer, or paused, doesn't
  count. The display still turns off as it would, and a window kept
  running in the background lets go. On Linux it asks the desktop
  portal (GNOME, KDE), else logind. Off by default. While a session is
  [shared with mobile devices](help:mobile), the computer is kept from
  going to sleep either way, in the background too.
- **[`[ui] accessibility`](settings:ui#accessibility)**: what assistive
  tools (dictation, voice control, screen readers) see of the window:
  its panes, its controls and the text being edited. `auto`, the
  default, from when one first asks; `on` from the start; `off` for
  nothing. Read at startup.
- **[`[ui] font_size`](settings:ui#font_size)**: the text's size in
  pixels, 8 to 40 (17 by default). The View menu's zoom scales it until Prospero exits.
- **[`[ui] theme`](settings:ui#theme)**: `system`, `dark` or `light`,
  or the name of a theme of your own (see [Color themes](help:config#color-themes)),
  also in View → Theme. `system` follows the desktop's light or dark
  setting as it changes. On Linux that is the desktop portal's, where
  "no preference" (GNOME's default style) counts as light, and with no
  portal it is dark.
- **`[ui] thinking`** and **`[ui] tools`**: whether reasoning and tool
  output show folded or open in the transcript. With `tail`, reasoning
  folds, but while it streams its last lines show in a window under its
  header, the newest always in view, and a running command's output does
  the same under `tools` (otherwise `tail` folds tools as `auto` does).
  Once the reasoning ends, or the command, only the header is left,
  after a second in which the window stays as it was. Every fold the
  transcript makes by itself waits that second: `auto` folding a
  command's long output as it ends, or a command moved to the
  background. A click opens or folds at once.
- **[`[ui] tail_lines`](settings:ui#tail_lines)**: how many lines that
  window holds, 2 to 40 (8 by default).
- **`[ui] count`**: whether folded reasoning's line counts `words` (the
  default) or `characters` as it streams.
- **`[guard]`**: see [Permissions and asks](help:permissions).
- **`[instructions]`** and **`[skills]`**: see
  [Instructions and skills](help:instructions).
- **`[remote NAME]`** and **`[host]`**: see
  [Hosts and remotes](help:hosts).
- **`[mobile]`**: how mobile devices reach the sessions you share with
  them. `listen` is this computer's address on your own network, or `*`,
  for plain HTTP there. `url` is the address they open otherwise, such as
  Tailscale's. With neither, which is the default, none can connect.
  `pairing` is whether a device must be paired first (yes), and `port` is
  where Prospero listens (8731). It keeps that port for as long as it
  runs, so that no other program can take it. `ask_timeout` is how many seconds an ask in a
  shared session waits at least (600). See [Mobile](help:mobile).
- **`[desktop]`**: see [Desktop control](help:desktop).
- **`[web]`**: see [Web search](help:web).
