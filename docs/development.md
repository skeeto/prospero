# Development

    $ cmake -B build -DCMAKE_BUILD_TYPE=Debug
    $ cmake --build build
    $ ctest --test-dir build -j8

The suites:

- `unit`: the core on a platform layer with an in-memory file system
  and a fake clock (`src/main_test.cpp`).
- `selftest`: `prospero --selftest`, the real platform layer: threads,
  the file system, and processes. On macOS, `selftest_disclaimed` runs
  it again as its own responsible process, as an app runs. Two more by
  hand, for plugins' connections, on any system: `prospero --selftest
  tls://HOST:PORT` also connects to a TLS server whose certificate must
  be refused, such as `openssl s_server` with one of its own, and
  `prospero --selftest "net|HOST|PORT|STEP|..."` makes one connection
  alone and prints what each step came to, as in
  `"net|imap.example.com|993|tls|line|>a LOGOUT|end"`. The words and
  steps are listed at `NetScript` in `src/selftest_io.cpp`.
- `scenarios`: the engine end to end against a fault-injecting fake
  provider (`tests/fake_provider.py`), and for the desktop tool, a fake
  helper (`tests/fake_desktop.py`). Mobile devices that sessions are
  shared with are fakes, too (`tests/fake_phone.py`). On Linux with Xvfb,
  the real X11 helper too, on displays of their own (`tests/xprobe.py`),
  under each window manager installed of openbox, xfwm4, metacity,
  kwin_x11, icewm and fluxbox (`desktop_x11_wms`; with zenity, a GTK
  dialog too).
- `cleanup`: the harness killed hard while its tools run, which must
  leave no process behind.
- `remote`, `includes`, `deploy`: hosts and their clients, URL includes
  against a fake web server, and deploying through a fake ssh and scp.
- `phonepage`, in a build with the page for mobile devices inside: that
  page in Chrome without a window, from pairing it to answering asks on it
  (`tests/phonepage.py`; `--shots DIR` saves how each case ended).
  Without a Chrome it is skipped.
- `desktop_unit`, `desktop` (macOS): the desktop helper's own layer
  (`src/test/desktop_macos_test.cpp`), and the helper itself, its
  commands and frames, with its permissions treated as missing, so that
  nothing touches the screen. `tests/desktop_live_macos.py` drives
  TextEdit for real, under supervision; its header says how, and
  `tests/desktop_live_wayland.py` drives GNOME Text Editor or Kate on a
  Wayland desktop. On Linux, the `desktop_x11` scenarios also run the
  helper as if under Wayland, against no session bus and against a
  `dbus-daemon` of their own.
- `bundle` (macOS): Prospero.app's bundle identifier and signatures,
  never the real app's in a build without a signing identity.
- `sectrust` (macOS and Linux): which https servers the HTTP layer
  trusts (`src/main_edgetest.cpp`), on macOS by the system's word, with
  certificates that openssl makes for the test and that are never
  installed; many requests at once; how a response may end; and
  timeouts and cancels at every stage of a request to a server that has
  fallen silent. With `--net`, real servers too, badssl.com's bad ones
  among them.
- `arenalint`: the sources, for one arena given to a call both as the
  place for its results and, by value, as its scratch (`f(&a, a)`),
  and for a Buf left bound to a local arena (`tests/arenalint.py`).

Debug builds, and `unit` always, check arenas for aliasing as they run
(`src/arenacheck.cpp`; `-DPROSPERO_ARENACHECK=OFF` to leave it out): an
arena allocating again over bytes another one allocated over while it
held them, a copy allocating over what a live copy of the same arena
holds, or an allocation through an arena already destroyed. Each is
reported on stderr as an "arena fault", with where the arenas were
made, and traps; the suites fail on one.

Where the toolchain has AddressSanitizer (not Windows, nor a static
build), Debug builds also run under it (`-DPROSPERO_ASAN=OFF` to leave
it out), and arena memory that no live arena holds is poisoned: a
region's fresh space, a copy's allocations once the copy ends, and what
a restore gives back. ASan then reports a read of results left in a
callee's scratch, or of anything after its arena moved on.

The Python suites need [uv][]. They also run against other machines
from this one: `--host` runs Prospero on a Windows host over ssh,
`--xp` on Windows XP, and `--ssh` connects and deploys to a real
remote host. `tests/gui.py` drives the GUI through a scripted
checklist, which fails on a stale frame, and `tests/imports.py` checks
a headless Windows engine's imports, its desktop helper's among them,
against what XP exports (CTest runs it in those builds). The scenario
`desktop_xp`, run by name with `--xp` and `PROSPERO_TEST_XP_DESKTOP=1`,
drives Notepad on XP's desktop with the real helper. Each script's header says how to run it.

To try the page for mobile devices
([Building](building.md#the-page-for-mobile-devices)) no mobile device is
needed: with `url = http://localhost:8731` in `[mobile]`, open the address
that Share with mobile gives in a browser here, whose developer tools can
imitate one. Set `PROSPERO_TEST_PHONE_PAGE` to a page's zip, and the
program serves that instead of its own, or with `none`, none. What the
page does with a session's records is `src/phonepage.cpp`, which every
build with a window compiles, so that a change elsewhere that breaks it is
noticed. Its platform layer, `src/main_web.cpp`, and the rest of the page,
`assets/phone`, are not.

The unit tests also run as 32-bit x86 code, as the Windows XP engine is
built, where memory is short and the x87 rounds differently. They
cross-build with mingw-w64, and the program runs on any Windows machine:

    $ cmake -B build-i686 -DCMAKE_TOOLCHAIN_FILE=cmake/Toolchain-Mingw32.cmake -DPROSPERO_CROSS_TESTS=ON
    $ cmake --build build-i686 --target prospero_test

`tests/land.py`, the check before anything lands on master, does this
beside the suites here and the GUI checklists on Linux. A warning or a
failed test stops the landing. Where neither of its Windows hosts can be
reached, it skips the run, not the build, and says so at the end. It
also builds the page for mobile devices, which takes Emscripten, and tries
it in Chrome.
Prefer a real x86 processor: Windows on ARM emulates the x87 with 64
bits rather than 80, which hides some rounding failures.

`tools/showcase.py` makes the state behind the README's screenshot: a
small C project and four sessions, with subagents, a plan, a todo list
and images, recorded against the fake provider. It then opens the GUI
on that state, and with `--shot` saves the window as a PNG (`prospero
gui --quit-after S --shot FILE`, SDL builds only):

    $ uv run tools/showcase.py --prospero build/Prospero.app --work ~/src/mandel build-showcase
    $ uv run tools/showcase.py --prospero build/Prospero.app build-showcase --open --shot docs/screenshot.png
    $ sips -Z 1440 docs/screenshot.png

`--theme dark` takes the same shot in dark colors, as
`docs/screenshot-dark.png`, which the itch.io page shows.

## The sandbox

With `[sandbox] mode` on, each of the agent's commands runs its shell
inside `prospero` itself, which confines itself and then execs the
shell's own argv (`sandboxargv`, through the reaper as any command), so
the shell keeps the pid the reaper knows:

    prospero --sandbox --guard G [--network NET] [--state S] [--loader NAME=VALUE]... -- PROG ARG...

The guard file is the engine's `out/shell.guard`, written for each of
the agent's runs, foreground and background, and replaced whole each
time. It is NUL-separated: a version line, the mode (build, plan or
bypass), the working directory, whether it is Windows, the guard's roots and holes
already resolved, the configuration's files, the state directory, the
plan file, the scratch directory and the files of the configuration's
`file:` secrets, then the sandbox's fields. Each ancestor session's
plan file, which a subagent may read, travels among the roots as a
hidden read-only root. The engine leaves out any grant inside the
state directory, so the only roots there are the session's own (its
records, a No folder working directory, memory, plan files). The hole
that the state directory is for the file tools (`guardstate`) stays out
of the file, since its field says as much, and more.

The sandbox's fields, which `src/sandbox.cpp` turns into a plan, are
the backend the engine chose (`seatbelt`, `bwrap`, `landlock`, or
`off`) and a test's fail flag, the temporary directories,
`[sandbox] writable`, linked worktrees' git dirs (writable), git's
control files (never: `sandboxgit`), the hidden services' sockets, Linux's runtime
dir, the scratch directories' base, and the repository's cache folder
(`STATE/cache/KEY`), where the hosts point tools' cache variables
(`sandboxcacheenv`). `sandboxplan` works from the
file alone, never from the run's environment, which the agent's
commands could steer: rules for writes and reads, matched last to
first in three tiers (the mode's allows and the soft denies by depth;
the user's denies and the roots inside them by depth; then the hard
denies), pins (writable folders above protected paths, which must not
move), and TMPDIR's home in scratch where the run's is not writable.
Rules that never decide a verdict are dropped (`sbprune`: covered by a
later rule, or by an earlier one with the same verdict and nothing
overlapping between), since Seatbelt's compile grows faster than
linearly: 400 write rules cost about 170 ms a run, while a grant
inside the workspace now costs nothing. A run costs about 9 ms more
sandboxed (Release, this Mac). `sandboxallows` gives its verdict, and
`sandboxsbpl` renders it as a Seatbelt profile: literals only, but for
a protected path's last name folded for case, in a regex that holds
nothing of its folder but how deep it is, so no path goes into one.
Regexes cost the most, and more each the more there are, so the names
in one folder share one, and folders alike in both share a statement
(`sbrules`): 25 submodules cost 4.7 s a run with one for each name, and
400 cost 0.2 s so.

`sandboxgit` lists git's control files, for the plan, the file tools'
ask (`gitcontrol`) and Linux's sums (`shgitsnap`) alike, from what is
there as a run starts. `gitsubs` finds the submodules' git directories,
which are at any depth in `.git/modules` as a name may be a path, in
each other's `modules`, and in a linked worktree's record. `gitwalk`
goes on into each repository that an index names (`gitindex`), as git's
status, diff and commit do by themselves, by its `.git` folder, file or
link, and into the linked worktrees that a repository has records of
(`gittrees`), where the user's git runs too. `src/gitrepo.cpp` reads
what git does: configuration, indexes and hooks. Where it can't tell
what git would find there, it says so (`odd`), never that there is
nothing. A link among these files is a `GUARDP_LINK`, which only
Seatbelt holds: a mount is on what it leads to.

Commands write in the same folders, so what one leaves there must not
hide a git directory from the next one's list: a folder that can't be
listed is held whole, as is all of a `modules` that there is no room
for; and while something is odd, what the session's last run held is
held on, unless it is gone (`sandboxgits`). One budget is for the whole
list (`GITKEEP_MOST`, 500 folders and links), for bwrap takes 9000
arguments, and at most 100 repositories that an index names are in it.

What a command makes or leads git to can't be on its own list. `gitknow`
notes before a run which repositories git goes into and what would run a
program in each (`gitarms`: settings but for those known to start none,
hooks but for samples, Git LFS's and copies of those that the session's
own repository has), and `gitleft` looks again after it, and at a
background job's end, and says what is new, once. The `.git` file of a
submodule or of another worktree is not held, so that `git rm` and
moving or deleting a folder work; where it leads is told of so. The same
two compare the commands in a stopped rebase's list (`gitexecs`): a
rebase takes its steps from the front, so any list that isn't the end of
the one before has a new one. It is not held, as an agent may have to go
on with a rebase.

`sbconfine` decodes nothing itself: given the guard, it builds the
plan, moves TMPDIR, makes the plan's folders, and applies Seatbelt or
Landlock in place, the fence inside bwrap, or the re-exec under bwrap
(below), with one thread; on macOS by `sandbox_init_with_parameters`,
looked up with dlsym. Then the host sets the `--loader` variables,
which the engine moved there from the run's environment
(`sandboxloader`: so a library the agent wrote where `LD_LIBRARY_PATH`
looks never loads into an unconfined Prospero), unblocks every signal
(a mask survives execve), and execs the shell. An unreadable guard,
one naming no sandbox, or a failure to confine prints "the sandbox did
not start" and exits 126, never running unconfined; a missing program
exits 127, and an option without its value 2.

On Linux, `sandboxbwrap` renders the plan as bwrap's mounts. Rules
match last-wins, while mounts go deepest-wins, so it works from
verdicts (read-write, read-only, hidden) at every rule's path, pin,
socket and runtime entry, sorted by depth, and mounts only where the
verdict differs from the nearest one above. A missing path is held
only inside a writable mount: a strong deny as an empty read-only file
or folder, git's hooks and info as folders; a missing socket never,
and the rest (the user's denies, holes, git's files) not at all. The
host re-execs itself under bwrap: it opens /proc/self/exe, writes
"sandbox-pending" to the state file (`--state S`, opened `O_NOFOLLOW`),
blocks TERM, INT and HUP (blocked, so a stop during setup is not
lost), and execs `bwrap ARGS -- /proc/self/fd/X --sandbox --confined
--state-fd N --guard /proc/self/fd/M ... -- PROG ...` (arguments past
60000 bytes through `--args` and a memfd), in the environment the
engine gave it, less the loader's variables (`LD_*`, `GCONV_PATH` and
the like), so nothing the agent exported puts code into bwrap or the
inner host before its fence. The inner host reads the guard the outer
one opened, as the engine rewrites the file for the session's next
run. `--chdir` is the host's own directory. The inner host,
`--confined`, moves TMPDIR again and puts on the fence
(`llfence`: a Landlock domain scoping abstract sockets, or handling
REFER, so /proc/PID/root of a process outside fails; or nothing when
bwrap made a pid namespace), makes itself not dumpable (its
/proc/PID/fd holds the state file, opened outside), clears the
marker, and execs the shell. An engine that finds the marker after a
run says the sandbox did not start, and probes again. The state file
exists only under bwrap, for the marker, and is removed after the
run. No `--die-with-parent`, `--new-session` or pid namespace by
default: pids stay the host's, for `$$`, pkill and stops. If bwrap
cannot exec, the host exits 126 with the marker left, never Landlock
in place, which the engine would not know held less. A TERM that
comes after the outer host blocks it and before bwrap forks stays
pending in bwrap's own process, so that stop waits for the kill.

A run whose network is limited has `--network NET`, not a field of the
guard file, which a session's runs share. Seatbelt gets rules for it
(`sbnetrules`) and PSEC capabilities (`psecnetcaps`). bwrap gets
`--unshare-net` and a seccomp filter (`sbnetfilterfd`), and what the run
is left comes from outside (`src/netkeep.cpp`): before the outer host
becomes bwrap it forks a keeper, which stays in this computer's network.
The inner host sends it the run's namespace (`--net-fd`, `netask`)
before its fence, and execs the shell only once the keeper answers
"ok"; any other answer, or none, is why the run did not start. The
keeper's own child joins the namespace and only makes sockets there, and
passes them back. For `localhost` the keeper lists both sides' TCP
servers (sock_diag) and relays between them. For `external` it starts
pasta, makes this computer's addresses the run's by routes in its local
table, as rtnetlink announces new ones too, refuses multicast and
broadcast by xfrm policies, since a socket bound to an interface sends
those past every route, and then asks the run's kernel where each would
go: a run that could still send one out does not start. `src/netns.cpp`
has the messages and choices, which `test_netns` and `test_netroutes`
check on every system.

`sandboxlandlock` walks the plan into Landlock rules: a folder whose
verdict is the same throughout gets one rule; otherwise only READ_DIR
(names show) and each entry is walked. Writes are taken apart only
around the strong denies (the state directory, configuration and key
files); weak ones (the user's denies, for reads too, holes, git's
control files, peers, sockets) inside writable folders are not held,
and are listed as gaps, since rules go by inode: a folder taken apart
gives none to what is made in it later. The engine sums git's control
files (`shgitsnap`: content and execute bits, of other worktrees'
admin folders only their config and their submodules') and compares
after a run and at a background job's end, to say when a program
changed git's config or hooks. A folder held whole because it could not
be looked through is said once, as a sum can't tell what changes deep
in it. At most 4096 rules, and 64 levels; past either a run is
refused.

The engine's own git (`src/gitbox.cpp`) runs the same way, `prospero
--sandbox` around each run of it by the worker threads of the Changes
pane (`src/git.cpp`) and of worktrees (`src/worktree.cpp`), its guard
files in the state directory's `tmp`: `git-PID.guard` and
`git-PID-worktree.guard`. The engine thread puts the session's part of
the guard in the request (`gitbox`): from the session, or from its log
for one not in memory, with its roots read-only, or `null` where its
commands run unsandboxed, or why git may not run. The worker adds what
the run may write by the paths as they are then, and never by what a
command could have written of them: `gitboxread` for `status` and
`diff-index`, `gitboxwork` for a worktree, after `gitplace` has checked
where it goes, and `gitrecord` looks at what git keeps of a new worktree
before the engine believes it. A run that ends with the sandbox not
started says so (`gitboxended`), and the engine probes again. The tests
are `test_gitbox` and the `gitbox_*` scenarios, in which a program left
for git to run says that it ran, then tries for a file outside.

    $ build/prospero --sandbox-probe
    seatbelt
    $ build/prospero --sandbox-probe        # Linux
    bwrap /usr/bin/bwrap 0.11.1 fence=scope landlock=8 pasta=/usr/bin/pasta
    $ build/prospero --sandbox-profile st/sessions/SID/out/shell.guard

The engine asks `os_sandboxprobe` once, in place (macOS: Seatbelt's
calls are there, and Prospero is not sandboxed already; Linux: a
trusted bwrap that runs `prospero --sandbox-selftest` inside it, else
Landlock's ABI). On Linux `--sandbox-profile` prints bwrap's
arguments one per line, or Landlock's rules and the gaps.
`PROSPERO_TEST_SANDBOX` in the engine's environment steers it for the
tests: `none` for no sandbox, `fail` for one whose every run fails to
apply it (the guard's fail flag), `landlock[:ABI]` for Landlock in
place of bwrap, `bwrap:pidns` for the pid namespace fence,
`bwrap:false` for a bwrap that ends before the run starts,
`bwrap:nopasta` for one with no pasta (`bwrap:nopasta:FILE`: until FILE
is there, as if installed since), and `bwrap:setuid` for one that runs as
root. Only the engine reads it.

On Windows the sandbox is BaseContainer: processmodel.dll's process
security environments (PSEC), loaded with `LOAD_LIBRARY_SEARCH_SYSTEM32`
and looked up by name, so the binary still runs on XP. `sandboxpsec`
renders the plan as PSEC's lists, read-write, read-only and deny, the
most specific path winning, from verdicts as for bwrap. PSEC fails to
create an environment that grants a missing path, so a missing grant
is left out; a protected path missing inside a writable folder is
denied instead, or, below a missing folder, its outermost missing
folder, as a deny under a missing parent fails too. A deny refuses
even a folder's attributes, and git fails on a refused stat of a
folder above its repository, so a hidden folder that holds a point
programs reach is listed instead (`fs_enumerate`, policy 1.1: names
and attributes, no contents), or denied where Windows lacks it
(`psecfit`). A drive's root
takes no writes, so a writable base (Bypass) grants each top-level
folder. `psecencode` writes the FlatBuffer (schema 1.0).
`prospero --sandbox --guard G -- LINE` is the host, unconfined, and
LINE is the rest of its command line verbatim (`sandboxtail`), as
cmd.exe's line must reach it as written: the engine puts
`quoteargv(self --sandbox --guard G --)` before the shell's line
(`Spawn.wrap`). The host builds the plan, holds the pins open without
FILE_SHARE_DELETE, creates the environment (TERMINATE_ON_CLOSE),
starts the program suspended in it, with no window and a process group
of its own, checks that it is in an AppContainer, writes the run's
TMP, TEMP and LOCALAPPDATA back into its environment block through its
PEB (PSEC puts its own there), puts it in a kill-on-close job, and
resumes it. A soft stop sets the event `Local\prospero-stop-PID`,
which spawnproc makes for the host before resuming it
(`Spawn.stopevent`): the host attaches to the program's console and
sends CTRL_BREAK to its group. Failures exit 126 with the POSIX wording.
`os_sandboxprobe` refuses the 32-bit build, session 0, a process
already in an AppContainer and a Windows without the API, then runs
`cmd /d /c exit 0` in an environment as a trial; its detail is PSEC's
version. `--sandbox-profile` prints one `rw|ro|deny|pin PATH` per
line, then the capabilities and egress.

## Evals

`prospero eval` measures models on a suite of tasks: how often each
passes, and what it took, so that a model's edit format and the
harness's heuristics can be chosen from data. A suite is a directory of
task files, `NAME.ini`, with settings for all of them in `suite.ini`:

    prompt   = "Change wrold to world in greet.txt."
    fixture  = base           # copied as the working directory
    patch    = typo.patch     # a mutation, in the edit tool's patch format
    expect   = base           # these files, byte for byte, afterward
    check    = sh "$PROSPERO_EVAL_SUITE/test.sh"   # and exit 0
    timeout  = 600            # seconds, not counting the endpoint's queue
    steps    = 100            # model requests at most
    tools    = read edit grep glob

`setup` runs a command before the agent starts, `prompt_file` reads the
prompt from a file (a task's own `prompt` or `prompt_file` wins over
`suite.ini`'s), `role` names a configured role, and `check_timeout`
limits setup and check commands. A run goes on past a turn that another
follows by itself, as when a subagent the agent sent back to work
reports: `timeout` and `steps` are for all its turns together.

Each run works on its own copy in a temporary directory, so no
repository is ever touched: a fixture may hold a `.git` directory, but
not a `.git` file (a worktree's or a submodule's), which would have the
copy share another repository. The session is unattended, so asks are
denied, gets the project's instruction files but not the user's own, and
never moves to a fallback model; commands run without the variables that
endpoints' keys come from.

    prospero eval -m MODEL,... [-e ENDPOINT] [-f FORMAT,...|all] [-n N]
                  [-j N] [-t TASK,...] [-o FILE] [-c FILE] SUITE...
    prospero eval --report [-c FILE] FILE...

Every model runs every task in each edit format, `-n` times, up to `-j`
runs at once. A model is `MODEL` at the `-e` endpoint, or
`ENDPOINT/MODEL` with a configured endpoint. Model requests wait their
turn at each endpoint as any session's do (its `max_concurrent`,
`max_models`, and a model's `max_concurrent`), and runs go model by
model, so a llama.cpp router that keeps one model loaded swaps rarely.
Each run appends a JSON line to the results file (`-o`, by default
`eval.jsonl`): pass or fail and why, steps and tool calls, failed edits
(alike in every format) and tool errors by kind (edit misses, invalid
calls), guard denials, what the harness repaired, nudges, retries,
tokens with cache reads, the run's own time and its time in the queue,
and the diff it left. A run already in the file is skipped, so an eval
stopped part way goes on where it stopped. A run that measured no
model, because the model never answered (a key refused, an endpoint
down), is recorded as an error and made again next time; after three
such runs of a model in a row (or `-j`, if more), its runs not yet
started are left out, and the eval exits 1. The summary, printed after
the runs and by `--report`, is a table by model and format, the failed
runs, and for each model the edit format to give it, with the numbers
that decide it: formats are compared on the runs each made of the same
tasks, task by task, and one is recommended only if it did better than
every other beyond chance (sign tests, p < 0.05), on the pass rate,
else failed edits, steps or tokens. Otherwise the model keeps its own.

`tests/bench/editbench` is the edit-format benchmark as a suite: 40
one-line bugs in real code, to fix with the file tools alone. For a
llama.cpp router on this machine, and a model at Anthropic:

    $ prospero eval -e http://localhost/ -m MODEL1,MODEL2 -f all -n 2 \
          -o local.jsonl tests/bench/editbench
    $ prospero eval -m anthropic/claude-haiku-5-5 -f all -t t00-operator,t09-delete \
          -o claude.jsonl tests/bench/editbench

`tests/bench/starter` is six small agentic tasks (write a program,
fix a failing test, rename across files, add a feature, answer from
the code), each checked by a script, for tuning what small local models
such as the built-in one are given: compare roles with a copy of the
suite whose `suite.ini` adds `role = NAME`.

`tests/pdfcorpus.py` builds a corpus of PDFs for testing PDF reading,
from this machine's programs (TeX Live, Chrome, Quartz, Ghostscript,
qpdf, tesseract), each skipped if missing: real producers' output,
structural variants (object streams, LZW and other filters, an
incremental update), damaged and hostile files, oddities of text
(Type 3 fonts, ToUnicode, forms, invisible text) and images in every
encoding. Its manifest says what each file is and what a reader should
make of it; Poppler's reading of each is recorded beside. Its eval
suite asks one question a task, answered through `read` alone:

    $ uv run tests/pdfcorpus.py build-pdfcorpus
    $ prospero eval -m MODEL -o pdf.jsonl build-pdfcorpus/eval

The built-in PDF reader, which `read`, `web_fetch` and attachments use
for models not sent PDFs as documents, runs alone too: `prospero --pdf
FILE` prints a PDF's text as `read` would show it, with `--offset N`
and `--limit N` for a window, `--all` for the whole text, and `--images
DIR` to write the images that window shows, as a vision model would get
them, with stats on standard error. `tests/pdfcheck.py` (CTest
`pdfcorpus`, skipped when the corpus's programs are missing) builds the
corpus and checks the reader's text and images against its manifest,
known gaps listed in its XFAIL table:

    $ prospero --pdf report.pdf --offset 100 --limit 50 --images /tmp/imgs
    $ uv run tests/pdfcheck.py --prospero build/prospero

The reader, its text encodings and its image decoding are fuzzed with
AFL++, as the targets `FUZZ_PDF`, `FUZZ_PDFENC` and `FUZZ_PDFIMG` of
`src/main_fuzz.cpp`, whose head gives the build and the seeds; the PDF
target has a dictionary, `tests/pdffuzz.dict`:

    $ afl-clang-fast -O2 -g3 -fsanitize=address,undefined \
          -fsanitize-trap=undefined -I build/_deps/wuffs-src \
          -c -o wuffs.o src/wuffs.c
    $ afl-clang-fast -std=c11 -O2 -g3 -fsanitize=address,undefined \
          -fsanitize-trap=undefined -c -o ariel.o \
          build/_deps/ariel-src/ariel.c
    $ clang++ -std=c++20 -O2 -fno-exceptions -fno-rtti \
          -fno-threadsafe-statics -fno-stack-protector -ffp-contract=off \
          -fno-math-errno -c -o swashm.o build/_deps/swashm-src/src/swashm.cpp
    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -I build/_deps/swashm-src -I build/_deps/ariel-src \
          -DFUZZ_PDF -o fuzzpdf \
          src/main_fuzz.cpp wuffs.o ariel.o swashm.o
    $ afl-fuzz -i i -o o -x tests/pdffuzz.dict ./fuzzpdf

A crash too big for the fuzzer's 64 KiB inputs is triaged with
`prospero --pdf`.

Charts (`src/chart.cpp`) are fuzzed likewise as `FUZZ_CHART`: an input
is a spec, a NUL byte, a byte that picks the data file's format (its low
two bits: CSV, TSV, JSON, or as the spec says) and a width, then the
bytes of its data file. Seeds are in `tests/chartfuzz/`, from the unit
tests' specs, with a dictionary, `tests/chartfuzz.dict`. Each input is
parsed, loaded, prepared and laid out at three widths and once for a
window of its own, twice and then in a small scratch arena, and checked:
reasons short and perm as it was on failure, at most 10,000 marks, every
coordinate finite and inside the chart, text valid UTF-8, hits and picks
in range, the same scene each time, and "too much data" rather than a
trap. Run its campaigns on Linux (the Ubuntu VM) under `nice -n 19`, in
a folder that outlives a reboot; a crashing target can stall macOS with
crash reports. On a Mac, replay single inputs with a build without AFL++
(`clang++` in place of `afl-clang-fast++`, the same flags), each on
standard input.

    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -I build/_deps/swashm-src -I build/_deps/ariel-src \
          -DFUZZ_CHART -o fuzzchart \
          src/main_fuzz.cpp wuffs.o ariel.o swashm.o
    $ nice -n 19 afl-fuzz -i tests/chartfuzz -o o \
          -x tests/chartfuzz.dict ./fuzzchart

Diagrams (`src/diagram.cpp`, with `src/graph.cpp`, which places boxes
and links, and `src/sankey.cpp`, which places a Sankey diagram's nodes
and ribbons) are fuzzed as `FUZZ_DIAGRAM`: an input is Mermaid source.
Seeds are in `tests/diagramfuzz/`, 60 of them diagrams that models
wrote, with a dictionary, `tests/diagramfuzz.dict`. Each is parsed and
laid out as a chart's spec is, at three widths and once to fit a height
too, and its scene checked as a chart's is; the spec that the parser of
a pie, a Gantt chart or an XY chart writes is run whole as a chart's.
Any other small scene must pass `src/test/diagramcheck.cpp`, as the unit
tests' random diagrams do: nothing outside it, no two texts overlapping,
no line through a text; in a sequence no message's text wider than its
line, and no block's side against a lifeline or a bar; in a mindmap no
topic over another or under a link; in a Sankey diagram nodes and
ribbons to scale, each ribbon joined to its two nodes and over no other;
in a git graph each commit in its branch's row and joined to just those
it comes from, in their colors, and no line on another, at a mark or
close to a text; and in both every mark found where one points at it.
(The unit tests' random XY charts are checked against the numbers they
are of, too: each has its mark, at its place and to scale.) A Sankey
diagram's layout must pass `src/test/sankeycheck.cpp` too, and that of
any other with boxes `src/test/graphcheck.cpp`, as random graphs do: no
two boxes overlapping, each group around what is in it, and no link over
a box or a group it doesn't join, or over another's label. Run its
campaigns as the charts' are.

    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -I build/_deps/swashm-src -I build/_deps/ariel-src \
          -DFUZZ_DIAGRAM -o fuzzdiagram \
          src/main_fuzz.cpp wuffs.o ariel.o swashm.o
    $ nice -n 19 afl-fuzz -i tests/diagramfuzz -o o \
          -x tests/diagramfuzz.dict ./fuzzdiagram

Math (`src/math.cpp`) is fuzzed as `FUZZ_MATH`: an input is a byte
whose low bit picks display math, then TeX. Seeds are in
`tests/mathfuzz/`, with a dictionary, `tests/mathfuzz.dict`. Each is
parsed and laid out at two measures of the characters KaTeX's fonts
lack, then again at another offset, and checked: reasons short and
clean, every number finite, boxes not negative, items within the cap,
known kinds and fonts, and segments that tile the items in order. Its
data, `src/mathdata.cpp`, is generated by `tools/katex.py` from
KaTeX's npm package at a pinned version and digest; `--check` compares
the checked-in file with a fresh build. Run its campaigns as the
charts' are.

    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -I build/_deps/swashm-src -I build/_deps/ariel-src \
          -DFUZZ_MATH -o fuzzmath \
          src/main_fuzz.cpp wuffs.o ariel.o swashm.o
    $ nice -n 19 afl-fuzz -i tests/mathfuzz -o o \
          -x tests/mathfuzz.dict ./fuzzmath

Where the debugger's breakpoints stop (`src/plugdebug.cpp`) rests on how
LLVM writes its line tables, which a new clang may change.
`tests/debugvisits.py` checks it on random C programs: a native build
counts how often each line runs, and a breakpoint on it has to stop as
often in a plugin, always at `-O0` and for most lines of optimized code.
Run it after a change to that file, with `--against` a `prospero_test`
from before it, and before the test plugins are built with a new clang.
It needs Homebrew's `llvm` and `lld`, or a `CLANG` for WebAssembly, and
takes about a minute.

    $ uv run tests/debugvisits.py --seeds 0-24 --against OLD/prospero_test

Plugins' debug info (`src/lineinfo.cpp`, `src/dwarfvars.cpp`, and the
names that `src/wasmvars.cpp` reads) is fuzzed as `FUZZ_LINEINFO`: an
input is a module, a source map, or a module's debug sections apart,
their lengths first, so that a change inside one leaves the others as
they were. Seeds are in `tests/linefuzz/`, with a dictionary,
`tests/linefuzz.dict`. Each is read twice, and again in little memory,
and checked: rows in order and inside the code, lookups the same as a
search of every row, and a reason, never an exit, for what can't be
read. Of a module that loads, so are the places where the debugger
stops, and the variables that calls made up have at some of them, each
the same by its path as in its listing. Run its campaigns as the
charts' are.

    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -I build/_deps/swashm-src -I build/_deps/ariel-src \
          -DFUZZ_LINEINFO -o fuzzlineinfo \
          src/main_fuzz.cpp wuffs.o ariel.o swashm.o
    $ nice -n 19 afl-fuzz -i tests/linefuzz -o o \
          -x tests/linefuzz.dict ./fuzzlineinfo

What mobile devices send to their server (`src/httpreq.cpp`, and the
commands that `src/phoneserve.cpp` makes of it) is fuzzed as
`FUZZ_HTTPREQ`: an input is the address in `[mobile] url`, a NUL byte, and
a request. Seeds are in `tests/httpfuzz/`, with a dictionary,
`tests/httpfuzz.dict`. A request is read as it comes in pieces, and
against a reader that is less strict, as a proxy's may be; what passes as
the server's own names it or this computer; and a body makes a command
with nothing in it but what a mobile device may say. Built and run as the
others are, with `-DFUZZ_HTTPREQ`.

[uv]: https://docs.astral.sh/uv/
