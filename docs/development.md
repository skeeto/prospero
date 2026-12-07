# Development

    $ cmake -B build -DCMAKE_BUILD_TYPE=Debug
    $ cmake --build build
    $ ctest --test-dir build -j8

The suites:

- `unit`: the core on a platform layer with an in-memory file system
  and a fake clock (`src/main_test.cpp`).
- `selftest`: `prospero --selftest`, the real platform layer: threads,
  the file system, and processes. On macOS, `selftest_disclaimed` runs
  it again as its own responsible process, as an app runs.
- `scenarios`: the engine end to end against a fault-injecting fake
  provider (`tests/fake_provider.py`), and for the desktop tool, a fake
  helper (`tests/fake_desktop.py`). On Linux with Xvfb, the real X11
  helper too, on displays of their own (`tests/xprobe.py`), under each
  window manager installed of openbox, xfwm4, metacity, kwin_x11, icewm
  and fluxbox (`desktop_x11_wms`; with zenity, a GTK dialog too).
- `cleanup`: the harness killed hard while its tools run, which must
  leave no process behind.
- `remote`, `includes`, `deploy`: hosts and their clients, URL includes
  against a fake web server, and deploying through a fake ssh and scp.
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
- `sectrust` (macOS): the system's trust in https servers, through the
  HTTP layer (`src/main_edgetest.cpp`), with certificates that openssl
  makes for the test and that are never installed. With `--net`, real
  servers too, badssl.com's bad ones among them.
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

## bash (builtin)

The shell `builtin` is libunabashed ([Building](building.md)), run in
a process of its own for each command, as a host bash would be: the
reaper's program on Linux and macOS, the program in the call's job on
Windows. That process is `prospero` itself, which runs one command and
exits with its status:

    prospero --bash [--root DIR] [--carry IN] [--state OUT] [--guard FILE] -c CMD

The arguments after the options are bash's own (`-c CMD`, `-l`), with
`$0` `bash`; `src/bashstate.cpp`'s head describes them all. `--root`,
on Windows, is the directory of the Unix tools Prospero found for it
(`ub_config.root`), whose install's `/`, fstab and profile the library
then takes as its own. `--state OUT` is where a command that ended on
its own (by `exit` or its end, not by a signal) leaves the directory
it ended in, for the next: `out/STEM.state`, beside the command's
output in the session's records, for foreground calls only. It is
NUL-separated: a version line, `pwd` and `cwd` (logical and native),
then, only once the library reports what a command itself exported,
those exports, then `changed` and `end`; a file cut short or of
another version reads as none. `--carry IN` names the file whose
exports the command starts with. Its exports are those it started
with, with the changes the library reports (`ub_exit.delta`, from
unabashed 0.7.0) over them, and `changed` says whether there were any;
the directory carries as the next command's working directory and
`PWD`. By hand:

    $ build/prospero --bash --state st -c 'cd /tmp; exit 3'; echo $?
    3

`--guard FILE` holds the command to the session's guard, through the
library's access hook (`ub_config.access`): each file the script names
itself is checked as `src/bashguard.cpp` decides, and a refusal fails
that access with a one-line reason, as the script sees a missing
permission. The engine writes it to `out/shell.guard` for each of the
agent's runs, foreground and background, replaced whole each time: the
mode (build, plan or bypass), the guard's roots and holes already
resolved, the configuration's files, the state directory, the plan
file, the scratch directory and the files of the configuration's
`file:` secrets, NUL-separated (`bashguard.cpp`'s head gives the
layout). Each ancestor session's plan file, which a subagent may read,
travels among the roots as a hidden read-only root. Prospero's state
is refused in every mode for reads, writes, `cd` and globs
(`bashguardhidden`): the state directory, but for the roots inside it,
which are only the session's own (its records, a No folder working
directory, memory, plan files), as the engine leaves out any grant
there, and the secrets' files. In Bypass, where a read is otherwise
judged with no lookups, only one naming the state directory is
resolved. The
library says what each access is for (`ub_access.why`, unabashed
0.10.0), and `bashguardclass` sorts them: outside Bypass, a content
read (redirections, `source`, `BASH_ENV`), the directory a `cd`
decides on, and a glob's or completion's listing follow the read
tool's rule (a script without `#!` is a read too); tests, PATH
searches and cd's probes only the denies, and so does what the
startup files read, but only when the run's environment has no
`BASH_ENV` or `ENV` and the user's `HOME` (`bashguardown`), since all
of `BASH_ENV`'s work is marked startup. The run sets `UB_LOUD`,
so a glob that names a place outside fails with its reason rather
than matching nothing, while its steps into a deny or a link out
inside the workspace are refused without one (`BASHG_QUIET`), so it
passes them by. A file that cannot be read, or of another
version, exits 2 rather than run unguarded. Terminal tabs, eval's commands and
runs by hand take none.

The guard file (version 4) also carries the OS sandbox's fields,
which `src/sandbox.cpp` turns into a plan: the backend the engine
chose (`seatbelt`, `bwrap`, `landlock`, or `off`) and a test's fail
flag, the temporary directories, caches and `[sandbox] writable`,
linked worktrees' git dirs (writable), git's control files (never),
the hidden services' sockets, Linux's runtime dir, the scratch
directories' base. `sandboxplan` works from the file alone, never
from the run's environment, which carried exports steer: rules for
writes and reads, matched last to first in three tiers (the mode's
allows and the soft denies by depth; the user's denies and the roots
inside them by depth; then the hard denies), pins (writable folders
above protected paths, which must not move), and TMPDIR's home in
scratch where the run's is not writable. Rules that never decide a
verdict are dropped (`sbprune`: covered by a later rule, or by an
earlier one with the same verdict and nothing overlapping between),
since Seatbelt's compile grows faster than linearly: 400 write rules
cost about 170 ms a run, while a grant inside the workspace now costs
nothing. A run costs about 9 ms more sandboxed (Release, this Mac).
`sandboxallows` gives its
verdict, which the tests hold the hook to, and `sandboxsbpl` renders
it as a Seatbelt profile: literals only, but for a protected path's
last name folded for case, behind as many regex dots as its folder
has characters, so no path goes into a regex. The host applies it
after reading the guard and carry and opening the state file
(`O_NOFOLLOW`, written through that descriptor at the end), with one
thread, before `ub_new`: on macOS by `sandbox_init_with_parameters`,
looked up with dlsym. A failure prints why and exits 126, never
running unconfined. When sandboxed, `ub_config.spawn` refuses sudo,
su and the like by name. A version-2 file reads as unsandboxed.

On Linux, `sandboxbwrap` renders the plan as bwrap's mounts. Rules
match last-wins, while mounts go deepest-wins, so it works from
verdicts (read-write, read-only, hidden) at every rule's path, pin,
socket and runtime entry, sorted by depth, and mounts only where the
verdict differs from the nearest one above. A missing path is held
only inside a writable mount: a strong deny as an empty read-only file
or folder, git's hooks and info as folders; a missing socket never,
and the rest (the user's denies, holes, git's files) is the hook's.
The host re-execs itself under bwrap: it opens /proc/self/exe, writes
"sandbox-pending" to the state file, blocks TERM, INT and HUP
(blocked, so a stop during setup is not lost), and execs `bwrap ARGS
-- /proc/self/fd/X --bash --confined --state-fd N [--carry F] --guard
G ...` (arguments past 60000 bytes through `--args` and a memfd), in
the environment the engine gave it, less the loader's variables
(`LD_*`, `GCONV_PATH` and the like), so no carried export puts code
into bwrap or the inner host before its fence. `--chdir` is the host's
own directory, where a carried `cd` started it. The inner host, `--confined`, builds
no plan; it puts on the fence (`llfence`: a Landlock domain scoping
abstract sockets, or handling REFER, so /proc/PID/root of a process
outside fails; or nothing when bwrap made a pid namespace), makes
itself not dumpable (its /proc/PID/fd holds the state file, opened
outside), applies the carry and the plan's TMPDIR again, clears the
marker, and runs. An engine that finds the marker after a run
says the sandbox did not start, and probes again. No
`--die-with-parent`, `--new-session` or pid namespace by default:
pids stay the host's, for `$$`, pkill and stops. If bwrap cannot
exec, the host exits 126 with the marker left, never Landlock in
place, which the engine would not know held less.

Host shells run sandboxed the same way, by `prospero --sandbox
--guard G [--state S] [--loader NAME=VALUE]... -- PROG ARG...` around
the shell's own argv (`sandboxargv`, through the reaper as any
command). `sbconfine`, which bash (builtin)'s host shares, decodes
nothing itself: given the guard, it builds the plan, moves TMPDIR,
makes the plan's folders, and applies Seatbelt or Landlock in place,
the fence inside bwrap, or the re-exec under bwrap (`--sandbox
--confined --state-fd N --guard /proc/self/fd/M ... -- PROG ...`: the
inner host reads the guard the outer one opened, as the engine
rewrites the file for the session's next run). Then the host sets the
`--loader` variables, which the engine moved there from the run's
environment (`sandboxloader`: so a library the agent wrote where
`LD_LIBRARY_PATH` looks never loads into an unconfined Prospero),
unblocks every signal (a mask survives
execve), and execs the shell, which keeps the pid the reaper knows.
The state file exists only under bwrap, for the marker, and is removed
after the run. An unreadable guard, one naming no sandbox, or a
failure to confine prints "the sandbox did not start" and exits 126; a
missing program exits 127. Under bwrap, a TERM that comes after the
outer host blocks it and before bwrap forks stays pending in bwrap's
own process, so that stop waits for the kill.

`sandboxlandlock` walks the plan into Landlock rules: a folder whose
verdict is the same throughout gets one rule; otherwise only READ_DIR
(names show) and each entry is walked. Writes are taken apart only
around the strong denies (the state directory, configuration and key
files); weak ones (the user's denies, for reads too, holes, git's
control files, peers, sockets) inside writable folders fall to the
hook and are listed as gaps, since rules go by inode: a folder taken
apart gives none to what is made in it later. The engine sums git's
control files (`shgitsnap`: content and execute bits, of other
worktrees' admin folders only their config) and compares after a run
and at a background job's end, to say when a program changed git's
config or hooks. At most 4096 rules, and 64 levels; past either a run
is refused.

    $ build/prospero --sandbox-probe
    seatbelt
    $ build/prospero --sandbox-probe        # Linux
    bwrap /usr/bin/bwrap 0.11.1 fence=scope landlock=8
    $ build/prospero --sandbox-profile st/sessions/SID/out/shell.guard

The engine asks `os_sandboxprobe` once, in place (macOS: Seatbelt's
calls are there, and Prospero is not sandboxed already; Linux: a
trusted bwrap that runs `prospero --sandbox-selftest` inside it, else
Landlock's ABI). On Linux `--sandbox-profile` prints bwrap's
arguments one per line, or Landlock's rules and the gaps.
`PROSPERO_TEST_SANDBOX` in the engine's environment steers it for the
tests: `none` for no sandbox, `fail` for one whose every run fails to
apply it (the guard's fail flag), `landlock[:ABI]` for Landlock in
place of bwrap, `bwrap:pidns` for the pid namespace fence, and
`bwrap:false` for a bwrap that ends before the run starts. Only the
engine reads it.

A build without the library prints that bash (builtin) is not in it,
and exits 126, as does a run that fails to start (2 when out of
memory); an option without its value exits 2.

A Terminal tab of a session whose shell is bash (builtin) runs, on
Linux and macOS, an interactive one on its terminal:

    prospero --bash --term [-l]

with the hooks' `--init-file` after it, as for a bash tab. It carries
nothing, so it takes no other option. It runs under `--reap-tty`, which
makes it its terminal's session leader with its group in front, as
the library's terminal mode (`UB_TERMINAL`, unabashed 0.9.0) requires;
elsewhere it refuses to start and exits 2. It forwards every signal
to the run plainly, as it comes, SIGCHLD included: that one only
wakes the run, which on Linux then sees a foreground program's stop at
once rather than within 16 ms. It has job control as bash's: a program
in front, a loop's or a function's too, or a pipeline of programs
alone, gets a group of its own and the terminal, so Ctrl+Z stops it
(and breaks the loop, as in bash), and `jobs`, `fg`, `bg` and `%N`
work. `( )` and pipelines with a builtin or a function in them keep
the host's group in front and cannot stop. Background pipelines,
`( prog )&` and coprocs stay in the host's group: `fg` and `bg` refuse
them, and they die with the host even when disowned. A hang-up sends
HUP to every job but those `disown -h`'d, so disowned and nohup'd jobs
live on, and `suspend` is refused. Windows refuses `--term`: the GUI's
executable has no console to give the library. Since shell code runs
with the host's group in front, between programs and in `read`, a
hooked tab is busy by the hooks' marks (from a C to its D), and without them (`[terminal] integration
= false`) by its foreground group, as other shells' tabs. By
hand, in a terminal of its own, on macOS and on Linux:

    $ script -q /dev/null build/prospero --bash --term
    $ script -q -c 'build/prospero --bash --term' /dev/null

A command killed by a signal exits as its own bash would have, but
for the signals that would dump core and leave a crash report naming
`prospero`: QUIT, ILL, TRAP, ABRT, BUS, FPE, SEGV, SYS, XCPU, XFSZ,
and EMT on macOS. For those it exits 128+n, as for a program killed by
one, so `kill -ABRT $$` reads as exit code 134. On Windows every
signal death exits 0xE0550000 plus 128+n, which Prospero reads back as
signal n. A soft stop there is the named event
`Local\prospero-stop-PID`, PID the host's own process ID, which the
engine makes as it starts the host and sets to stop it, since a GUI
build's host can't take CTRL_BREAK; the host sends TERM to the command
and to every program it runs. On Linux and macOS a stop's TERM goes to
the host, which passes it on the same way, since each program leads a
session of its own. Either way, the library kills what its programs
left running as soon as the command ends, so they get no stop grace of
their own yet.

On Linux and macOS, the host raises its soft limit on open files to
1024, or the hard limit if lower, when it is below 512, and the
programs a command runs inherit that limit. In a Debug build on Linux
other than x86-64, whose fibers switch with `swapcontext`, ASan warns
on standard error, once for each command, that it doesn't fully
support `swapcontext`; the warning lands in the command's output, and
means nothing more.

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
limits setup and check commands. Each run works on its own copy in a
temporary directory, so no repository is ever touched: a fixture may
hold a `.git` directory, but not a `.git` file (a worktree's or a
submodule's), which would have the copy share another repository. The
session is unattended, so asks are denied, gets the project's
instruction files but not the user's own, and never moves to a
fallback model; commands run without the variables that endpoints'
keys come from.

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
    $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
          -fsanitize=address,undefined -fsanitize-trap=undefined \
          -DFUZZ_PDF -o fuzzpdf src/main_fuzz.cpp wuffs.o
    $ afl-fuzz -i i -o o -x tests/pdffuzz.dict ./fuzzpdf

A crash too big for the fuzzer's 64 KiB inputs is triaged with
`prospero --pdf`.

[uv]: https://docs.astral.sh/uv/
