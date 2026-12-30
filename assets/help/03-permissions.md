# Permissions and asks

The working directory is the agent's to read and write. Its file tools
(read, write, edit, grep and glob) go anywhere in it without asking,
and in the directories that `[guard] roots` adds. A path through a
symbolic link counts as where the link leads.

Anywhere else, reading as well as writing, the tool asks you first.
Shell commands do not ask: the agent is told to stay inside the
working directory, to reach outside it only with the file tools, so
that you are asked, and not to reach a denied path another way, and
[the sandbox](help:permissions#the-sandbox), on by default where the
system has one, holds them to it. Files
that commands change cannot be undone. After a denial the agent is
told to go on without the path and, if it cannot finish, to ask you
for it when it ends its turn.

Prospero's own state directory (`~/.local/state/prospero`, see
[Configuration](help:config)), which holds its sessions, approvals and
credentials, is no part of the working directory, even where that
holds it, as your home folder does. The file tools ask for each read or
write there, with no Always, but for what is the session's own: its
records, to read, its plan and its work folder. grep and glob leave the
rest out of their results.

What a command does (`rm`, `cp`, `sed -i`, a redirection) is held
only by [the sandbox](help:permissions#the-sandbox), where it is
on. A command sees the rules as
they were when it started: a grant made while a background job runs
reaches only later commands.

Commands of your own (`[command NAME]`, see
[Configuration](help:config#settings-worth-knowing)) are held to the
same rules for the paths they are given: one outside asks, "Allow rg
to read PATH?", a path holding a denied one is refused, and a folder
holding Prospero's state directory, such as your home folder, asks every
time, as one holding the configuration does for a write. What the
program then does with a path is its own: a folder hands it everything
inside.

## Answering an ask

An ask shows as a card in the transcript, "Allow TOOL PATH?", with a
countdown: it is denied unless you answer within `[guard] ask_timeout`
seconds (60 by default). **Keep waiting**, at the card's top right,
drops the countdown for that one ask, which then waits until you answer
it. Set to 0, every ask waits until you answer. Either way that holds
while a window has the session open; with none, asks are denied at
once. While a session is [shared with mobile devices](help:mobile), its
asks wait whether a window has it open or not, and for longer:
10 minutes, unless [`[mobile] ask_timeout`](settings:mobile#ask_timeout)
says otherwise. The card's buttons:

- **Allow** lets this one call go ahead.
- **Always allow DIR (read)**, or **(write)**, set apart from Allow,
  allows every read, or every read and write, in that directory from
  now on, for this session and its subagents, even after it is opened
  again.
- **Deny**: the agent reads why, and tries something else.
- **Deny with note...** denies, telling the agent what to do instead.

A message you send while an ask waits does not answer it: it waits
below the card, marked "Next step", and the agent reads it once you
answer, along with the outcome. To refuse and say what to do instead,
use **Deny with note...**. **Stop** ends the turn, ask and all.

A write or edit of Prospero's own configuration (its file, and the
local files it includes) asks every time, even inside the working
directory, the roots or a directory you always allowed, and offers no
Always: the file chooses what runs and where the agent may go. Only
Bypass mode writes it unasked, or a write grant on the file itself in
the [Permissions pane](help:permissions#the-permissions-pane). See
[Configuration](help:config#the-agent-changes-it).

## The Permissions pane

The shield at the top right of the Transcript, or **Permissions...**
in the Session menu, shows the [Permissions](view:permissions) pane:
what the agent may reach without asking, in this session and its
subagents. Grant ahead what you expect it to need, or take back what
it no longer does. The agent is told of each change before its next
step. These rules hold the file tools, the paths given to your
commands, and with [the sandbox](help:permissions#the-sandbox) on, every
command's programs; otherwise commands the agent is told to keep to
them.

Under **Commands**, choose how the session's commands run, in place of
what the configuration and the session's shell say:

- **Sandbox**: on or off ([The sandbox](help:permissions#the-sandbox)).
  Turn it off to let one session out for a while, as for sudo; the shield
  is amber while it is.
- **Network**: `full`, `external`, `localhost` or `none`
  ([Network](help:permissions#network)).

A session in a role that has a `sandbox` or `network` of its own begins
with those chosen ([Subagents](help:jobs#subagents)), and you change them
here as any other.

**Default** follows the configuration and the shell, and says what that
gives; its tooltip says which setting. A choice is for the next command
on, and stays with the session, and with a fork of it. Your latest word
counts: switch to a shell whose section has a `sandbox` or `network` of
its own, and that takes the choice's place. What cannot be had is
disabled, its tooltip saying why: off under `[sandbox] mode = required`
or while the network is limited, which only the sandbox can do, or a
limit this system cannot hold. Subagents follow the choice, those already
running too; in a subagent's own pane you can give it less than its
parent has, never more.

Under **Folders and files**, the workspace comes first: the session's
folder, the roots and the temporary directories, which you cannot
change here. Then each path granted or denied, with three boxes:

- **Read**: read it, and everything in it, without asking, with the
  read tool.
- **Write**: write there too.
- **Deny**: the file tools ask there every time, with no Always, even
  inside the session's folder or a grant; grep and glob leave it out of
  their results; and Bypass mode refuses it. A grant inside a denied
  folder opens that part of it again: the deepest rule wins.

Grants made by Always show here too, and can be taken back. Add a path
in the field at the end, typed with completion. A folder granted for
writes that holds Prospero's configuration still asks for it; grant
the file itself for writes to let the agent change it unasked, each
write reloading it. A folder that holds Prospero's state directory still
asks for that, which cannot be granted.

The other sections grant the desktop tool's classes (Input covers
Observe; starting programs always asks), each MCP server's tools, web
searches and the pages of a site, and container images for subagents,
as far as the session offers them.

Changes reach the session and its subagents open in this window or
process. One not open keeps what it had until you change it in its
own pane. A subagent in a worktree of its own gets a grant or deny in
its parent's checkout at the same place in its worktree, and a deny
holds in both.

## The sandbox

With `[sandbox] mode = auto`, the agent's commands, in every shell,
background jobs too, and every program they start, run in the
system's sandbox, which holds them to these rules: Seatbelt on macOS;
on Linux bubblewrap (`bwrap`, which most distributions package) or,
without it, Landlock, which holds less (below); on Windows 11
BaseContainer (below). This is the default; to turn it off:

    [sandbox]
    mode = off

A remote host whose own configuration sets no mode, such as an engine
deployed into WSL with no file of its own, follows yours: it takes the
strictest mode of the computers relaying its models, and the
Permissions pane names the one it comes from. Setting a mode on that
host, `off` too, takes its place. Containers keep their own.

Programs:

- write, in Build mode, the working directory, the roots and the
  write grants, the session's scratch and work folders, the temporary folders
  (unless `[guard] temp = ask`), the repository's own caches (below),
  the folders `[sandbox] writable` names, a linked worktree's git
  folder, and the `.git` folder of a repository the session works in a
  subfolder of, so that git commits there as from its top; in Plan
  mode only the plan file, scratch, the temporary folders and the
  repository's caches; in Bypass mode anywhere;
- never write, but in Bypass, Prospero's configuration (unless the
  file is granted for writes), git's own config and hooks
  (`.git/config`, `.git/hooks`, `.git/info`), nor other sessions'
  worktrees and scratch folders; and in no mode denied paths or
  Prospero's state directory;
- read anything but denied paths, Prospero's state directory (but the
  session's own records), and the files of `file:` secrets;
- reach none of Prospero's sockets, nor docker, tmux and screen, the
  display, your editors' remote control, or ssh on this computer,
  unless `[sandbox] services` names them (`docker`, `tmux`, `display`,
  `editors`), nor on Linux the session bus and the rest of
  `$XDG_RUNTIME_DIR` (`dbus`), through which `systemd-run` would start
  a program outside, nor in WSL a Windows program, which would run
  outside the sandbox (`windows`; `wslpath` goes with it);
- on macOS, send no Apple Events, `open` no app, add no launchd job, nor
  have the system start a helper outside the sandbox, with your files
  and network: Metal programs (many that use the GPU), hardware video,
  WebKit and Xcode's simulators need one and fail, and `say -o` writes an
  empty file. If your work needs them, `[sandbox] services = xpc` lets
  them, but then a command that means to can leave the sandbox. And in
  Build and Plan, `defaults write` fails;
- run no sudo, su or other setuid program, in any mode.

A refused write fails with the system's error ("Operation not
permitted" on macOS, "Read-only file system" under bubblewrap,
"Permission denied" under Landlock), and the agent is told why; so
does sudo, and the agent is told to ask you to run it. So do `git config`, `git remote add`,
`git push -u`, `git submodule init`, husky and `pre-commit install`:
the write tool still edits git's config and hooks, asking you each
time. A program with a sandbox of its own fails to start it: Chromium,
Electron and Puppeteer need `--no-sandbox`, SwiftPM
`--disable-sandbox`. Under `[guard] temp = ask`, TMPDIR moves into the
session's scratch folder, and programs that ignore it (macOS `mktemp`
without a template) fail. A shell's startup files that write outside
the workspace fail with every command: a login profile
(`[shell] login = true`) that writes a log, or fish's
`fish_variables`. On Linux, fusermount (AppImage, sshfs), newuidmap
(rootless podman), snaps and other programs that rely on file
capabilities fail too; under bubblewrap a command stopped by a signal
reads "exit code 143", a stop that comes in its first few milliseconds
waits for the kill at the end of `[tools] stop_grace`, and where git's
`hooks` or `info` folder, or a configuration file Prospero watches, was
missing inside a folder programs write, it is left behind, empty. On a
kernel before 6.12 the display (X11) and a session bus listening on an
abstract socket stay reachable; the Permissions pane says so.

Landlock, used where bubblewrap is missing or cannot run (in many
containers), cannot refuse what lies inside a folder programs may
write: there denied paths, other sessions' worktrees and git's config
and hooks are not held. When a program changes git's config or hooks,
the agent is told, to look before running git. It reaches sockets by
their paths (`systemd-run --user`, docker, tmux, and Prospero's own,
through which a program could drive Prospero as a window does),
shows the names (not the contents) of files in hidden folders, and in
Bypass it holds only reads. A file a program makes during a command
right inside a folder that holds Prospero's state or a secret's file
reads as denied until the next command. The Permissions pane says
Landlock holds less, and why bubblewrap was not used.

It leaves gaps: a repository a command creates is not protected, so look
at its config and hooks before you run git there yourself (Prospero's
own runs in the sandbox, below); services on TCP ports (databases, dev
servers) are reachable, unless `network` says otherwise
([Network](help:permissions#network)); a folder you add to `[sandbox]
writable` is shared with your own runs; and in Bypass mode a program can
change your shell's startup files or LaunchAgents.

### Prospero's own git

Prospero runs git by itself too, for the
[Changes pane](help:sessions#the-branch-and-its-changes) and to make and
remove the worktrees of [sessions](help:sessions#worktree-sessions) and
[subagents](help:jobs#subagents-in-worktrees). A repository tells git
which programs to run, as its hooks and its filters (Git LFS is one),
and a command may have written that. So where the session's commands run
in the sandbox, this git does too, with their network and denied paths.
In every mode it may write only the temporary folders, the session's
scratch folder, the repository's caches, the folders `[sandbox]
writable` names, and

- for the Changes pane, what Git LFS and git-annex keep in the `.git`
  folder, and what a partial clone fetches;
- for a worktree, that worktree and the `.git` folder, but for git's
  config and hooks.

So a `post-checkout` hook that installs a new worktree's packages works,
while one that writes elsewhere, as in the main checkout or your home
folder, fails: for that, add the folder to `[sandbox] writable`. A
worktree whose hook failed is used all the same, and a note tells you
and the agent what the hook said. git configuration that a hook gives
the worktree alone (`git config --worktree`) is taken back, with a note.

A worktree stays in its repository, too. Where `.prospero`, or
`worktrees` in it, is a link that leads out, as to a larger disk, it is
followed only into a folder that commands may write: one in `[guard]
roots` or `[sandbox] writable`, or granted to the session for writes.
Otherwise no worktree is made there, nor one there used, and the error
names the folder to add. If you move a worktree or its repository by
hand, run `git worktree repair` before you go on, as the error says.

Where commands are refused, as under `mode = required` with no sandbox,
this git does not run either. With the sandbox off, it runs as yours
does.

### Network

`[sandbox] network` says what commands may reach:

- **`full`**, the default: everything.
- **`external`**: the internet and your local network, but no server on
  this computer, such as a database or a dev server. A container or a
  virtual machine with an address of its own counts as another computer.
- **`localhost`**: this computer's own servers, by `localhost`, and
  nothing beyond it: no internet, and no names resolved.
- **`none`**: neither.

To choose for one session, pick its **Network** in
[the Permissions pane](help:permissions#the-permissions-pane). For a
choice you make often, give a role a `network`, which the sessions you
start in it begin with ([Subagents](help:jobs#subagents)). Or give one to
a shell of your own, which takes the place of `[sandbox]`'s, and switch
the session to it with the shell picker or `/shell NAME`:

    [shell offline]
    program = bash
    network = none

The other way too: `network = full` in a shell where `[sandbox]` says
`none`. The agent never picks a shell that allows what the session's
denies, and its subagents get no more than it does, also those started
before you switched and those on other hosts. A job that is already
running keeps the network it started with: stop it if it should not. If
the shell you chose is not found, the one that commands run in instead
is held to its network too, and if you remove or rename its section, the
session still is, as it was when last open, until you pick its shell
again (`/shell NAME`, for the same one too).

Only the sandbox holds commands to it, so where they cannot run in one
that does, they are refused, even under `mode = auto`: with `mode =
off`, in a shell with `sandbox = no` (unless it says `network = full`
too), on Linux without bubblewrap or as root, and on Windows in Git
Bash and WSL. On Linux `external` also takes the package `passt`.

How each system holds them differs a little:

- **A command's own servers**, as a test starts one, work with
  `localhost`, and other commands and your browser reach them. With
  `external` or `none` a command reaches only its own on Linux and
  Windows, and not even that on macOS, where such tests fail.
- **On macOS**, `external` leaves only IPv4. Java may need
  `-Djava.net.preferIPv4Stack=true` with it and with `localhost`, where
  programs that have the system connect for them (Swift's URLSession)
  must say 127.0.0.1, not `localhost`. With both, a server that a command
  starts on every address can be reached from your local network, as one
  of yours can. With both, and with `none`, `dscl` and `smbutil` fail, and
  `services = xpc` ([The sandbox](help:permissions#the-sandbox)) counts
  for nothing.
- **On Linux**, `localhost` is TCP alone, and a server must listen on a
  loopback address or on every one. `external` leaves out multicast and
  broadcast, so a program that looks for devices on your local network
  may find none. A 32-bit x86 program gets no sockets, unless `network`
  is `full`.
- **sshd, mail, names and printing** (ports 22, 25, 53 and 631) stay
  out of reach with `localhost`, as they lead beyond this computer, but
  on Windows, which cannot tell ports apart.
- **The port of your [mobile devices](help:mobile)** (`[mobile]`), once it
  has a `url` or `listen`, or a device is paired, is kept from commands: on
  macOS with each `network`, on Linux with `localhost`. Where another
  program has it all the same, as a command from before may, Prospero
  serves no mobile device, and says so. Nor can a command then change
  Tailscale's settings, and so have what your mobile device sends brought
  to a port of its own, unless `[sandbox] services` names `tailscale`. On
  a Mac that doesn't hold for the App Store's Tailscale, nor for a command
  that was running before Tailscale last started.

Unix sockets work with each.

It holds commands alone. Web search and fetch, MCP servers, plugins and
your own `[command NAME]` programs keep the whole network, and a subagent
on another host goes by that host's configuration. Where the session's
network is limited, one in a container has it only if you allow it when
asked, in Bypass mode too.

Nor is it airtight. A program can still ask one of yours that uses the
network for others: a proxy or a remote desktop on a port of this
computer (with `localhost`), or on a Unix socket, a shared SSH connection
(`ControlMaster`) or a service that `services` names (docker). On macOS
the system's own services that download for a program are refused, and
with `localhost` and `none` those for names and certificates too, but not
every one there is. On Windows a program can have the system's proxy
service fetch an address, and so look up its name, whatever `network`
says. On both, with `external`, what a program broadcasts to your local
network is heard by this computer's own programs too.

### Tools' caches

Programs never write your own tools' caches (`~/.cache`,
`~/Library/Caches`, uv's, ccache's, Go's, Cargo's, npm's and the
rest): your own builds trust what is there without checking it again,
so a command could leave something in one that runs later outside the
sandbox. Each repository gets caches of its own instead, in the state
directory's `cache` folder, shared by its sessions and their
worktrees, and by no other repository; Plan mode's commands get
another of their own, since they may not change what Build mode's
run. Commands find them through the tools' own variables, which the sandbox sets where your value, or the
tool's default, is not writable: `XDG_CACHE_HOME`, `UV_CACHE_DIR`,
`PIP_CACHE_DIR`, `PRE_COMMIT_HOME`, Hugging Face's `HF_HUB_CACHE` and
the like (its `HF_HOME`, with your token, stays where it is),
`CCACHE_DIR`, `CLANG_MODULE_CACHE_PATH`, SwiftPM's module cache,
`GOCACHE`, `GOMODCACHE`,
`CARGO_HOME`, `npm_config_cache`, Yarn's global folder, Bun's and
Deno's,
`GRADLE_USER_HOME`, NuGet's, `HOMEBREW_CACHE`, and Playwright's and
Cypress's browsers where none are installed yet.

So each repository's first build downloads and compiles afresh.
NuGet and Maven (its repository moved through `MAVEN_OPTS`) still read
your own packages, without writing them (Maven from 3.9). Cargo and Gradle keep their
settings in the same folder as their caches, so sandboxed runs go
without `~/.cargo/credentials.toml` and `~/.gradle/gradle.properties`.

On macOS `xcodebuild` works as it is, with its DerivedData there too
(`xcode/DerivedData` in the repository's folder), so what a command
builds is not where your Xcode looks. To share yours, add
`~/Library/Developer/Xcode/DerivedData` to `[sandbox] writable`. A
build's own sandboxes, for Swift packages, macros and script phases, are
off, since none can start inside Prospero's. `swift build` and `swift
test` need `--disable-sandbox` for the same reason.
A folder no command has used for 30 days is deleted. To share a cache
with your own runs anyway, knowing what that allows, add it to
`[sandbox] writable`: its variable then stays as it is.

Programs still cannot install a Python for uv, nor other tools' own
programs (`uv python install`, `uv tool install`): those are not
caches, so do it outside the sandbox.

On Windows the sandbox is BaseContainer, which Windows 11 has from
build 26100.9278 (26300.9550 on that branch). Programs read each fixed
drive (not network or removable ones) and write as above; temporary
files go in the session's scratch folder when `[guard] temp = ask`.
Git Bash and other MSYS2 or Cygwin shells cannot start in it, nor can
WSL reach it: under `auto` their commands run unsandboxed, with a
note, and `required` refuses them. Use w64devkit's `sh`, cmd or
PowerShell. No MSYS2 or Cygwin program starts inside a sandboxed
command either, so with Git for Windows its hooks (run by its `sh`),
git over ssh with its own `ssh`, cloning a local path (its `sh` starts
`git-upload-pack`), and its Perl commands fail, while git itself runs,
and clones over HTTPS. For ssh, git uses Windows' own OpenSSH
(`C:\Windows\System32\OpenSSH\ssh.exe`), as `GIT_SSH`, unless you set
`GIT_SSH`, or `core.sshCommand`, yourself; a password or host key
prompt fails at once. The same holds for [Prospero's own
git](help:permissions#prosperos-own-git): a worktree is made without the
repository's hooks, which a note says; the Changes pane lists a file of
Git LFS's as changed once it is touched; and a worktree of a repository
that uses LFS is not made, unless you turn the session's sandbox off.
Programs reach the network and services on this machine, an sshd among
them, as on Linux. While a command runs, the folders holding git's
control files (`.git` and those above it in the workspace) cannot be
renamed, by you either. There is no sandbox in the 32-bit build, on
older Windows, or in a session over OpenSSH (session 0).

`[sandbox] mode = off` runs commands
unsandboxed, as on a VM where the agent needs sudo. To let one session
out for a while, turn **Sandbox** off in
[the Permissions pane](help:permissions#the-permissions-pane), then back.
Or give a shell of your own `sandbox = no` and switch the session to it
([Configuration](help:config)); the agent never picks such a shell
itself. `mode = required`
refuses every command where the system has no sandbox (on Windows,
see above). Terminal tabs and their Run blocks, your commands
(`[command NAME]`), evals' task commands and searches are never
sandboxed. Each command starts in the working directory, sandboxed
or not. The Permissions pane says how commands run, and the session
bar's shell list shows it: amber where `auto` runs that shell's
commands unsandboxed (one with `sandbox = no` among them), red where `required` refuses them, its tooltip
saying why.

## Attended and unattended

A session is attended while a window has it open, or while it is
[shared with mobile devices](help:mobile), whether one is connected or
not. One nobody is watching cannot ask: its asks are denied at once. That
is so for `prospero run`, for evals, and for a window closed with "Keep
running in background", until a window opens the session again. So it is
for a session that isn't open, but in which another session's message or
a plugin's news started a turn.

## Temporary directories

Each session has a scratch directory of its own in the system's
temporary directory, for the agent's scratch files. The file tools may
use it, and the rest of the temporary directory, without asking,
unless `[guard] temp = ask`.

For files the agent keeps a while, such as tools it writes for the
task, notes on its progress, and git worktrees of its own, each session
also has a work folder, `work/SID` in the state directory, which its
subagents and forks share. A cleanup of temporary files leaves it, and
it goes once every session that uses it is deleted. The file tools may
use it without asking, but not in Plan mode. A No folder session works
in a folder of its own instead, which is its work folder too.

## Roots

`[guard] roots` lists more directories where the file tools go freely,
separated by `;`, with `~` for the home directory:

    [guard]
    roots = ~/src/shared; /tmp/scratch

## Bypass

Bypass mode, picked in red from the mode list on the Prompt's status line, is for an
agent left to work alone somewhere it can do no harm. Nothing is
asked, attended or not: the file tools read and write outside the
working directory, the desktop tool acts, starting programs too, and
the web tools search and read pages ([Web search](help:web)).
Asks already waiting when you pick it are allowed.

Even in Bypass, the agent's questions and plan approvals remain (it
cannot ask to plan, so that it neither waits on you nor leaves Bypass),
and the harness still refuses:

- reads and writes in Prospero's state directory, but for what is the
  session's own there, by the file tools and by sandboxed programs (see
  [the sandbox](help:permissions#the-sandbox)), and your commands given a
  folder that holds it;
- paths denied in the [Permissions pane](help:permissions#the-permissions-pane);
- a path that names nothing (one with a NUL byte);
- a web page whose address never appeared in the conversation, or a
  local one.

Only you turn Bypass on, never a new session, the agent or the
configuration. It stays through reopening and restarts, and subagents
follow it. A fork or an import starts in Build, and so does an
approved plan.
