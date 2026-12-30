#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""The GUI's scripted checklist against the fake provider.

Runs "prospero gui --drive" with a real engine, in this process or as
"prospero --headless" (--subprocess), in fresh working, state and
configuration directories, against fake_provider.py's "gui" scenario.
It passes when the checklist reports no failed checks and no stale
frames, the harness exits cleanly in time, the settings edit changed one
line of the configuration file, and the commands it cancelled or stopped
by quitting are gone, with no engine process left behind.

  uv run tests/gui.py --prospero build/prospero [--subprocess] [--inbox-cap N]
  uv run tests/gui.py --prospero build/prospero --mode idle      (60 s)
  uv run tests/gui.py --prospero build/prospero --mode streamtest
  uv run tests/gui.py --prospero build/prospero --mode signals   (POSIX)
  uv run tests/gui.py --prospero build/prospero --mode settings [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode enginestop
  uv run tests/gui.py --prospero build/prospero --mode sessions [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --fake [--mode idle]   (M1's)
  uv run tests/gui.py --prospero build/prospero --mode bench   (M1's scale)
  uv run tests/gui.py --prospero build/prospero --mode compose [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode plan [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode launch [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode firstrun [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode changes [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode builtin [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode debug [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode chat [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode phones [--shots DIR]
  uv run tests/gui.py --prospero build/prospero --mode containers [--image IMAGE]
      (a real Docker or Podman, running, with IMAGE, a Linux one, already
      pulled; a Linux engine for it in the engines directory)

The settings mode edits a value longer than a field's slack and picks
the theme, dark then light, from its list over a transcript that shows
most of what one can (screenshots of each with --shots). It goes
through the settings' pages narrow (a combo) and wide (a list), checking
that nothing scrolls sideways, edits the guard's roots one a line,
deletes a section after cancelling once, finds an included one it cannot
delete, and adds a model; the file must then hold those edits and no
other change. The sessions mode goes through the sidebar's tree and its
context menus: folding, renaming, a group, archiving, a model switch,
exports as Markdown and as the raw log (which must hold what they
should), a whole session forked, another forked before its prompt (the
prompt then in the fork's box), a session with its subagents
deleted, and the raw log exported imported as a new session, which
goes on. The enginestop
mode kills the engine process mid-turn and mid-ask: the GUI must stop
counting either, and quit at once when closed. The compose mode runs
the compose box's checklist, with [ui] editor a test script (an editor
that appends a line, one that exits 1, and one cancelled), and leaves
Files tabs in a session and with none, then the GUI again, to find each
session's draft back from its engine and the tabs back as they were,
only the shown one read, beside Files records appended to the layout
file in between (a session gone, a remote's, a duplicate); no draft
file for the editor may be left over. The remote mode connects a remote
host "r" (this computer through a stand-in for ssh, or --ssh's), makes
a session there and works in it, its files read there, then runs the
GUI again (--remote-again): the Files tabs left in that session wait in
the layout file until r is connected again and lists it, then are back
as they were, read there. The plan mode makes a session in plan
mode from the new session dialog, its agent refused a change, then
asking to approve its plan: kept planning with a note, revised by hand
with Edit plan ([ui] editor a test script, here only), then approved;
the Plan window shows each plan, and the toggle by Send and /plan off
turn plan mode on and off; then Bypass from the list, in red, and Plan
from there, whose approval lands in Build. The launch mode is prospero
DIR's: a window started with a directory has a session there, another
launch with one hands off to it as a new session shown, an open event makes another,
and the new session dialog one with no folder, and one in a directory
completed as typed (Tab, Esc, Down, Enter, a click); then, here on POSIX,
two launches from a terminal with no window both detach, returning once
a window is up, leaving one window with both sessions, which is then
told to quit. The mcp mode shows an
MCP server's page in Settings, a fake server over HTTP that wants a
sign-in: Sign in, through the window's stand-in browser, then a call
from a session, which sends the token it got, then Sign out. The
changes mode's working directory is a git repository on a long branch,
a file changed and one new: the session bar shows the branch, cut in
its middle, and a click on it the Changes pane, which lists both, with
no frames while idle; a file
made while the window is away shows once it is back, and another
click hides the pane. Without git it is skipped. The terminal mode's
shell is bash without rc files where there is one (dash, Ubuntu's sh,
edits no lines), else sh, and on Windows busybox's sh: Ctrl+` opens the Terminal pane, then a probe
echo, a cat -v key round trip, a resize, less and vim, no frames once
output stops, a forced 300x80 grid past 64K vertices (an imgui
assertion fails the run), the shell's exit, and a quit that hangs up
the next shell, which a HUP trap writes down (on Windows, which busybox's
sh traps no hang-up in, its pid is gone). Before that it connects a
remote host "r" over ssh to this computer (as hosttask does) and opens
a tab for a session there: its shell runs in the remote's folder, goes
busy and idle, says Reconnecting while the link is dropped and shows
what it printed meanwhile once it's back, and quitting hangs it up too.

Every checklist starts as a first run, its state directory fresh: the
window at its first size, and Help in front, then View → Layout → Standard. The
firstrun mode's configuration has no endpoint, no model and no remote
host, so Settings is in front with Help, the empty transcript
offers to set up a model, and its button opens the Add endpoint dialog;
its display is too small for the first size (--display), so the window
opens maximized.

The builtin mode's one endpoint is of kind builtin, the window's own
model, which PROSPERO_TEST_BUILTIN=fake answers for: a turn streams, a
second session's waits in line behind it, and one cancelled while it
streams ends so. Then a thin host r, added as Settings would, runs a
session's turn on it, relayed by this computer.

The phones mode shares sessions with a phone, played here (PhonePart)
with the code that the window shows, which it logs for that: from the
address asked for first to the phone's prompt that comes in with the
window gone, in the background, and its end of the sharing.

On Linux without a display it makes a desktop of its own
(tests/headless.py: Xvfb at --screen, openbox or --wm, and a session
bus), as many at once as tests/slots.py has slots. Otherwise it first
waits for any other checklist on this desktop
(~/.cache/prospero-gui.lock), since two at once share the clipboard and
the pointer. MODES gives each mode's
timeout, and --modes-json prints it for tests/vm.py.
"""

import argparse
import atexit
import base64
import fnmatch
import difflib
import hashlib
import io
import json
import os
import queue
import random
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import zipfile
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_phone  # noqa: E402
import fake_provider  # noqa: E402
import headless  # noqa: E402
import slots  # noqa: E402
import pids as P  # noqa: E402


def e2econfig(url, model, builtin=False):
    where = "kind = builtin\n" if builtin else f"url = {url}\n"
    return (
        "# The end-to-end checklist's configuration\n"
        "endpoint = local\n"
        f"model = {model}\n"
        "\n"
        "# The model's host\n"
        "[endpoint local]\n"
        f"{where}"
        "idle_timeout = 120\n"
        "\n"
        "# Asks wait a little, and the temporary directory asks too\n"
        "[guard]\n"
        "ask_timeout = 10\n"
        "temp = ask\n"
    )


# A value longer than a settings field's slack of 1024 bytes
LONG_PROMPT = " ".join(f"Rule {i}: keep every change small and tested." for i in range(40))

# The settings mode's sections: the long value, an endpoint to delete
# with the comment above it, and a remote never connected
SETTINGS_GONE = ("# An endpoint to delete, with this comment\n"
                 "[endpoint gone]\n"
                 "url = http://gone.invalid/\n")
SETTINGS_EXTRA = (f"\n# A long value\n[role long]\nprompt = {LONG_PROMPT}\n"
                  f"\n{SETTINGS_GONE}"
                  "\n# A remote host, never connected\n"
                  "[remote far]\nssh = far.invalid\nlist = connected\n")


# The compose mode's editor: it fails for a draft that asks it to, waits
# to be cancelled for one that says sleep, and otherwise appends a line
COMPOSE_EDITOR = """#!/bin/sh
case $(cat "$1") in
*"exit 1"*) echo "the test editor refuses" >&2; exit 1;;
*sleep*) sleep 60;;
esac
sleep 1
printf '\nEdited by the test editor.\n' >> "$1"
"""


def shword(path):
    """A script's path as the editor's command has it: run by sh -c, or
    on Windows by cmd.exe, which knows only double quotes."""
    return (f'"{path}"' if os.name == "nt" else
            "'" + path.replace("'", "'\\''") + "'")


# The plan mode's editor: Edit plan revises the plan file by hand
PLAN_EDITOR = """#!/bin/sh
sleep 1
printf -- '- Revised by hand.\\n' >> "$1"
"""


# The remote mode's fake gvim, found on [tools] path_prepend: Open in
# editor and Edit plan run it here with the file's scp:// address there,
# which, far being this machine, names a file here; it revises the file
# as the plan mode's editor does
FAR_GVIM = """#!/bin/sh
for f in "$@"; do :; done
case $f in scp://*//*) f=/${f#scp://*//};; esac
sleep 1
printf -- '- Revised by hand.\\n' >> "$f"
"""


# The drive mode's editor: Open in editor in Settings adds a model to
# the configuration file by hand, which the diff of the file allows for
CONFIG_EDITED = "\n# Added in the editor\n[model edited-by-hand]\ntemperature = 0.3\n"
CONFIG_EDITOR = """#!/bin/sh
sleep 1
printf '\\n# Added in the editor\\n[model edited-by-hand]\\ntemperature = 0.3\\n' >> "$1"
"""


# The terminal mode's fake terminal editor, mg by name (a terminal editor
# Prospero knows, which no system ships): it prints its arguments, then
# takes a line, 'w TEXT' to write TEXT as its file (its last argument)
# and exit 0, or 'q N' to exit N
MG_EDITOR = """#!/bin/sh
printf 'fake mg'
for a in "$@"; do printf ' [%s]' "$a"; done
printf '\\n'
for f in "$@"; do :; done
while IFS= read -r line; do
    case $line in
    "w "*) printf '%s\\n' "${line#w }" >"$f"; exit 0;;
    "q "*) exit "${line#q }";;
    esac
done
exit 1
"""


def composeconfig(editor, nonce):
    """The compose mode's: the test editor, by its name alone, found in
    a directory of [tools] path_prepend as a desktop-started GUI finds
    one (on Windows, run by sh), and a model for /model."""
    if os.name == "nt":
        ui = f"[ui]\neditor = sh {shword(editor)}\n"
    else:
        ui = (f"[tools]\npath_prepend = {os.path.dirname(editor)}\n"
              f"[ui]\neditor = {os.path.basename(editor)}\n")
    return (
        "\n# The compose box's editor, a test script on the added PATH\n"
        f"{ui}"
        "\n# A model for /model to list\n"
        f"[model fake:gui_b:{nonce}]\n"
        "context = 100000\n"
    )


def config(url, model, ask=3, extra="", top=""):
    return (
        "# The GUI checklist's configuration\n"
        f"endpoint = fake\n"
        f"model = {model}\n"
        f"{top}"
        "colour = blue  # unknown: the settings window lists the warning\n"
        "\n"
        "# The fake provider: a first byte may take longer than the GUI's\n"
        "# 15 s amber\n"
        "[endpoint fake]\n"
        f"url = {url}/\n"
        "first_byte_timeout = 25\n"
        "idle_timeout = 10\n"
        "progress_timeout = 30\n"
        "connect_timeout = 2\n"
        "\n"
        "# Asks wait briefly, and the temporary directory asks too, as the\n"
        "# checklist's directories are in it on Linux (/tmp)\n"
        "[guard]\n"
        f"ask_timeout = {ask}\n"
        "temp = ask\n"
    ) + extra


def firstconfig(url):
    """The firstrun mode's: nothing configured, no endpoint, no model and
    no remote, as Prospero's own first run has it."""
    return "# A first run's configuration: nothing set up\n"


def builtinenv(url):
    """The builtin mode's environment: the window answers for its model
    without it (PROSPERO_TEST_BUILTIN=fake), and its file is 3 MiB of
    zeros from the fake provider, sent at 1 MiB a second, by way of a
    redirect, as Hugging Face's go to its CDN."""
    n = 3 << 20
    to = urllib.parse.quote(f"/fake/bytes?n={n}&rate={1 << 20}", safe="")
    return {"PROSPERO_TEST_BUILTIN": "fake",
            "PROSPERO_TEST_BUILTIN_URL": f"{url}/fake/moved?to={to}",
            "PROSPERO_TEST_BUILTIN_SIZE": str(n),
            "PROSPERO_TEST_BUILTIN_SHA256": hashlib.sha256(bytes(n)).hexdigest()}


def m4config(url, nonce):
    """The M4 part of the checklist's configuration: a router of one
    model for the queue, roles for sessions on other models (small and
    big windows to compact, and one whose limit sends it to a fallback)."""
    return (
        "\n# A router that loads one model at a time\n"
        "[endpoint q]\n"
        f"url = {url}/router1-gui/\n"
        "first_byte_timeout = 25\n"
        "idle_timeout = 10\n"
        "connect_timeout = 2\n"
        "\n"
        "# Two models there, the second queued behind the first\n"
        "[role lead]\n"
        f"model = fake:gui:{nonce}\n"
        "endpoint = q\n"
        "\n"
        "[role rival]\n"
        f"model = fake:gui_b:{nonce}\n"
        "endpoint = q\n"
        "\n"
        "# Windows small enough to compact in\n"
        "[role small]\n"
        f"model = fake:gui_small:{nonce}\n"
        "\n"
        "[role prune]\n"
        f"model = fake:gui_prune:{nonce}\n"
        "\n"
        "# Its sessions begin with the sandbox off\n"
        "[role bare]\n"
        "sandbox = no\n"
        "network = full\n"
        "\n"
        "# Over its limit at once: the fallback takes over\n"
        "[role failover]\n"
        f"model = fake:guifail:{nonce}\n"
        "\n"
        f"[model fake:guifail:{nonce}]\n"
        f"fallback = fake:guifail_b:{nonce}\n"
    )


DESKROLE = (
    "\n# A subagent's desktop ask, allowed always (the fake helper)\n"
    "[desktop]\n"
    "offer = roles\n"
    "\n"
    "[role desk]\n"
    "description = Uses the desktop\n"
    "tools = desktop\n"
)


M4MODELS = {"gui_b": {}, "guifail": {}, "guifail_b": {},
            "gui_small": {"meta": {"n_ctx": 24000, "n_ctx_train": 262144}},
            "gui_prune": {"meta": {"n_ctx": 100000, "n_ctx_train": 262144}}}


# The changes mode's branch, longer than the session bar's room for it
LONG_BRANCH = "feature/a-branch-whose-name-goes-on-and-on-well-past-the-room-the-session-bar-has-for-it-at-its-end"


def gitrepo(work):
    """work a repository on LONG_BRANCH, hello.txt committed and then changed,
    a line for a line, and new.txt new, of two lines. git as configured
    here could hide untracked files, so neither git here nor the one the
    window's engine runs reads any configuration but the repository's."""
    os.environ.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
    env = {**os.environ, "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
           "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"}
    for args in (["init", "-q"], ["symbolic-ref", "HEAD", "refs/heads/" + LONG_BRANCH],
                 ["add", "hello.txt"], ["commit", "-q", "-m", "hello"]):
        subprocess.run(["git", "-C", work, *args], env=env, check=True,
                       capture_output=True)
    with open(os.path.join(work, "hello.txt"), "w") as f:
        f.write("hello there\n")
    with open(os.path.join(work, "new.txt"), "w") as f:
        f.write("one\ntwo\n")


def bigfiles(host, prefix, n, lines):
    """Files PREFIXf0.txt.. of about 78 bytes a line, made on the host
    (a Windows command line is too short to carry them)."""
    fill = "abcdefghij" * 6
    if isinstance(host, Remote):
        host.h.sh("".join(
            f"awk 'BEGIN {{ for (j = 0; j < {lines}; j++) "
            f"printf \"file {i} line %d: {fill}\\n\", j }}' > "
            f"{host.path('work', f'{prefix}f{i}.txt')}\n" for i in range(n)))
        return
    for i in range(n):
        host.write(host.path("work", f"{prefix}f{i}.txt"),
                   "".join(f"file {i} line {j}: {fill}\n" for j in range(lines)))


def memsummary(text):
    """PROSPERO_MEMLOG's lines summed up: the system's figures and the
    regions' at the first, the peak and the last, and the sites that
    grew most from first to last."""
    recs = [json.loads(l) for l in text.splitlines() if l.startswith("{")]
    if not recs:
        print("memsoak: the memory log is empty")
        return
    mib = lambda v: "?" if v is None or v < 0 else f"{v / (1 << 20):.0f}"
    first, last = recs[0], recs[-1]
    key = "commit" if first.get("commit", -1) >= 0 else "resident"
    peak = max(recs, key=lambda r: r.get(key, -1))
    for name, r in (("first", first), ("peak", peak), ("last", last)):
        gauges = " ".join(f"{k} {r[k]}" for k in r if k not in
                          ("time", "commit", "resident", "regions", "reserved",
                           "committed", "sites"))
        print(f"memsoak: {name}: commit {mib(r.get('commit'))} MiB, resident "
              f"{mib(r.get('resident'))} MiB, regions {r.get('regions')} with "
              f"{mib(r.get('committed'))} MiB committed; {gauges}")
    site = lambda r: {f"{s[0]}:{s[1]}": s for s in r.get("sites", [])}
    a, b = site(first), site(last)
    grew = sorted(b, key=lambda k: b[k][4] - (a[k][4] if k in a else 0), reverse=True)
    for k in grew[:10]:
        was = a[k][4] if k in a else 0
        print(f"memsoak:   {k:24} x{b[k][2]:<4} {mib(was):>5} -> {mib(b[k][4]):>5} MiB")


def pngfixture(w, h):
    """A PNG, w by h, of a gradient: small enough for a Windows command
    line (Remote.write), and shown as an image in Files."""
    raw = b"".join(b"\x00" + bytes(v for x in range(w) for v in
                                   (x*255//(w - 1), y*255//(h - 1), 128))
                   for y in range(h))

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def flatpng(w, h, rgb, dpi=0):
    """A PNG, w by h, of one color, small however big, with a pHYs of
    dpi dots an inch if given."""
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))
    ppm = round(dpi/0.0254)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            (chunk(b"pHYs", struct.pack(">IIB", ppm, ppm, 1)) if dpi else b"") +
            chunk(b"IDAT", zlib.compress((b"\x00" + bytes(rgb)*w)*h, 9)) + chunk(b"IEND", b""))


# A PNG that ends in its header, which Files says it cannot show
BADPNG = b"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR\x00\x00"


def imagefixtures(host):
    """Images a message shows inline (fake_provider's GUI_IMAGES), in
    work/files: plain, denser by name and by a pHYs of 200 dpi, one a tool
    swaps for another, one too wide for the column, an SVG, and one
    outside the folder; and two higher than Files' pane."""
    d = lambda *p: host.path("work", "files", *p)
    host.mkdir(d())
    host.write(d("pixels.png"), pngfixture(40, 30))
    host.write(d("pixels@2x.png"), pngfixture(40, 30))
    host.write(d("dense.png"), flatpng(80, 60, (200, 120, 40), dpi=200))
    host.write(d("swap.png"), pngfixture(40, 30))
    host.write(d("swap-b.png"), flatpng(60, 20, (40, 160, 200)))
    host.write(d("wide.png"), flatpng(1600, 90, (90, 90, 160)))
    host.write(d("tall-a.png"), flatpng(300, 2000, (90, 160, 90)))
    host.write(d("tall-b.png"), flatpng(300, 1900, (160, 90, 160)))
    host.write(d("shape.svg"), '<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8"/>\n')
    host.write(host.path("outside.png"), flatpng(30, 30, (160, 60, 60)))
    chartfixtures(host)


def chartfixtures(host):
    """A chart's data file (fake_provider's GUI_CHARTS), in work/files:
    six months of visits, three that "Swap the data" copies over them, and
    Markdown whose chart reads it from beside it (data.url data.csv)."""
    d = lambda *p: host.path("work", "files", *p)
    host.write(d("data.csv"), "month,visits\n" + "".join(
        f"2026-{m:02d}-01,{v}\n" for m, v in enumerate((120, 180, 150, 210, 260, 240), 1)))
    host.write(d("data-b.csv"), "month,visits\n2026-01-01,90\n2026-02-01,140\n2026-03-01,110\n")
    host.write(d("chart.md"), """# Visits

```vega-lite
{"title": "Visits here", "height": 120,
 "data": {"url": "data.csv"},
 "mark": "line",
 "encoding": {"x": {"field": "month", "type": "temporal"},
              "y": {"field": "visits", "type": "quantitative"}}}
```
""")


# Markdown past the old 1 MiB cap: 1.5 MiB of prose, and 1 MiB of a
# table of one-letter cells, markup too dense to show (#162). The table's
# lines, cut at FILES_LINES (100000), still cost too much.
BIGPARA  = "Some *prose*, with `code` and a [link](notes.md)."
BIGMD    = (3 << 19) // (len(BIGPARA) + 2)
DENSEROW = "|a|b|c|d|"
DENSEMD  = (1 << 20) // (len(DENSEROW) + 1)


def filesfixtures(host):
    """The Files pane's files, in work/files: numbered lines, with a blank
    one each 50 (lines 6, 56, ..., 256 among them, at a chunk's end); a
    400-column line among short ones (long.txt, and wide.txt the same);
    two files of one name; Markdown, guide.md and manual.md with "##
    Middle" at line 203, big.md past the old 1 MiB cap and dense.md
    too dense to show as Markdown; a BOM and CRLF; a binary file; and
    more lines than are kept; an image (CHK_FILEIMAGE's 40 by 30) and a
    PNG cut short; and two the window's file workers stall (FSSTALL), a
    slow one and a dead one."""
    d = lambda *p: host.path("work", "files", *p)
    for sub in ("a", "b"):
        host.mkdir(d(sub))
    imagefixtures(host)
    host.write(d("stallslow.txt"), "slow\n")
    host.write(d("stalldead.txt"), "dead\n")
    host.write(d("corrupt.png"), BADPNG)
    # Open in browser's: a page, and (below, not on Windows) a link named
    # as a page that leads to a program
    host.write(d("page.html"), "<!DOCTYPE html><title>Page</title><p>A page.\n")
    host.write(d("a", "x.c"), "int a(void) { return 1; }\n")
    host.write(d("b", "x.c"), "int b(void) { return 2; }\n")
    host.write(d("notes.md"), "# Notes\n\nSee [the lines](lines.txt).\n\n" +
               "".join(f"Paragraph {n}.\n\n" for n in range(1, 151)))
    host.write(d("blob.bin"), "\x7fELF\x00\x01\x02binary\n")
    middle = ("# Guide\n\n" + "".join(f"Paragraph {n}.\n\n" for n in range(1, 101)) +
              "## Middle\n\n" + "".join(f"More {n}.\n\n" for n in range(1, 101)))
    host.write(d("guide.md"), middle)
    host.write(d("manual.md"), middle)
    host.write(d("wide.txt"), "".join(
        ("long" + " abcdefghi"*40 if n == 100 else f"short {n}") + "\n" for n in range(1, 301)))
    if isinstance(host, Remote):
        host.h.sh(
            f"awk 'BEGIN {{ for (n = 1; n <= 3000; n++) print n%50==6 ? \"\" : \"line \" n }}'"
            f" > {d('lines.txt')}\n"
            f"awk 'BEGIN {{ for (n = 1; n <= 300; n++) {{ s = \"short \" n; if (n == 100) "
            f"{{ s = \"long\"; for (i = 0; i < 40; i++) s = s \" abcdefghi\" }} print s }} }}'"
            f" > {d('long.txt')}\n"
            f"awk 'BEGIN {{ for (n = 1; n <= 100100; n++) print \"huge \" n }}'"
            f" > {d('huge.txt')}\n"
            f"printf '\\357\\273\\277first\\r\\nsecond\\r\\nthird\\r\\n' > {d('crlf.txt')}\n"
            f"awk 'BEGIN {{ print \"# Big\\n\"; for (n = 0; n < {BIGMD}; n++) "
            f"print \"{BIGPARA}\\n\" }}' > {d('big.md')}\n"
            f"awk 'BEGIN {{ print \"|h|i|j|k|\\n|-|-|-|-|\"; for (n = 0; n < {DENSEMD}; n++) "
            f"print \"{DENSEROW}\" }}' > {d('dense.md')}\n")
        return
    host.write(d("lines.txt"), "".join("\n" if n%50 == 6 else f"line {n}\n"
                                       for n in range(1, 3001)))
    host.write(d("long.txt"), "".join(
        ("long" + " abcdefghi"*40 if n == 100 else f"short {n}") + "\n" for n in range(1, 301)))
    host.write(d("huge.txt"), "".join(f"huge {n}\n" for n in range(1, 100101)))
    host.write(d("big.md"), "# Big\n\n" + f"{BIGPARA}\n\n"*BIGMD)
    host.write(d("dense.md"), "|h|i|j|k|\n|-|-|-|-|\n" + f"{DENSEROW}\n"*DENSEMD)
    with open(d("crlf.txt"), "wb") as f:
        f.write(b"\xef\xbb\xbffirst\r\nsecond\r\nthird\r\n")
    if os.name != "nt":
        # Links inside the folder that inline code names, never followed
        # by its unasked check: out of it to /dev and to a FIFO, and one
        # staying inside
        fifo = host.path("outside.fifo")
        os.mkfifo(fifo)
        os.symlink("/dev", d("out"))
        os.symlink(fifo, d("pipe"))
        os.symlink("a/x.c", d("in.c"))
        host.write(d("run.sh"), "#!/bin/sh\necho ran\n")
        os.chmod(d("run.sh"), 0o755)
        os.symlink("run.sh", d("fake.html"))


def alive(pid):
    return P.alive(pid)


def readpid(path):
    found = P.read(path)
    return found[-1] if found else None


def strays(marker):
    """Processes whose command line names the run's directory."""
    try:
        out = subprocess.run(["ps", "-eo", "pid=,args="], capture_output=True,
                             text=True).stdout
    except OSError:
        return []
    found = []
    for line in out.splitlines():
        pid, _, args = line.strip().partition(" ")
        if marker in args and int(pid) != os.getpid():
            found.append(line.strip())
    return found


def ours(pid, marker):
    """Whether pid, a plain integer above 1, is a process of this user's
    whose command line names marker (the run's own directory), checked
    right before it is signaled."""
    try:
        P.checked(pid)
    except P.Refused:
        return False
    out = subprocess.run(["ps", "-ww", "-o", "uid=,args=", "-p", str(pid)],
                         capture_output=True, text=True).stdout.strip()
    uid, _, args = out.partition(" ")
    return uid == str(os.getuid()) and marker in args


def docktype(pid):
    """macOS: how the Dock takes a process, as lsappinfo says: Foreground
    (in the Dock and the app switcher), UIElement (not), or None."""
    asn = subprocess.run(["lsappinfo", "find", f"pid={pid}"], capture_output=True,
                         text=True).stdout.strip()
    if not asn:
        return None
    info = subprocess.run(["lsappinfo", "info", asn], capture_output=True,
                          text=True).stdout
    m = re.search(r'type="(\w+)"', info)
    return m.group(1) if m else None


def guipid(prospero, state):
    """The GUI process: the harness, not the engine."""
    try:
        out = subprocess.run(["ps", "-eo", "pid=,args="], capture_output=True,
                             text=True).stdout
    except OSError:
        return None
    for line in out.splitlines():
        pid, _, args = line.strip().partition(" ")
        if args.startswith(prospero + " gui ") and state in args:
            return int(pid)
    return None


def cputime(pid, tid=None):
    """Seconds of CPU the process (or on Linux one of its threads) has
    used, or None."""
    try:
        path = f"/proc/{pid}/task/{tid}/stat" if tid else f"/proc/{pid}/stat"
        with open(path) as f:
            fields = f.read().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")
    except OSError:
        pass
    try:
        t = subprocess.run(["ps", "-o", "time=", "-p", str(pid)],
                           capture_output=True, text=True).stdout.strip()
        secs = 0.0
        for part in t.split(":"):
            secs = secs * 60 + float(part)
        return secs
    except (OSError, ValueError):
        return None


def mainthread(pid):
    """Seconds of CPU the main (GUI) thread has used, or None: Linux
    from /proc, macOS from ps -M, whose first thread is the main one."""
    if sys.platform.startswith("linux"):
        return cputime(pid, pid)
    if sys.platform != "darwin":
        return None
    try:
        out = subprocess.run(["ps", "-M", "-p", str(pid)], capture_output=True,
                             text=True).stdout.splitlines()
        f = out[1].split()
        secs = 0.0
        for t in (f[6], f[7]):  # STIME, UTIME as m:ss.cc
            m, s = t.split(":")
            secs += int(m) * 60 + float(s)
        return secs
    except (OSError, IndexError, ValueError):
        return None


def switches(pid):
    """Voluntary context switches of every thread (Linux), or None."""
    total = 0
    try:
        for tid in os.listdir(f"/proc/{pid}/task"):
            with open(f"/proc/{pid}/task/{tid}/status") as f:
                for line in f:
                    if line.startswith("voluntary_ctxt_switches"):
                        total += int(line.split()[1])
    except OSError:
        return None
    return total


class Meter:
    """The operating system's view of a measured interval."""

    def __init__(self, pid, what):
        self.pid = pid
        self.what = what
        self.t0 = time.monotonic()
        self.cpu0 = cputime(pid)
        self.gui0 = mainthread(pid)
        self.sw0 = switches(pid)
        self.top = None
        if sys.platform == "darwin" and what == "idle":
            # Idle wakeups, sampled across the minute
            self.top = subprocess.Popen(
                ["top", "-l", "2", "-s", "55", "-pid", str(pid),
                 "-stats", "pid,idlew,cpu"],
                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)

    def report(self):
        dt = time.monotonic() - self.t0
        out = [f"{self.what}: {dt:.1f} s"]
        cpu1 = cputime(self.pid)
        if self.cpu0 is not None and cpu1 is not None:
            out.append(f"CPU {100 * (cpu1 - self.cpu0) / dt:.1f}% of a core")
        gui1 = mainthread(self.pid) if self.gui0 is not None else None
        if gui1 is not None:
            out.append(f"GUI thread {100 * (gui1 - self.gui0) / dt:.1f}%")
        sw1 = switches(self.pid)
        if self.sw0 is not None and sw1 is not None:
            out.append(f"{sw1 - self.sw0} voluntary context switches")
        if self.top:
            try:
                text = self.top.communicate(timeout=10)[0]
                rows = [l.split() for l in text.splitlines()
                        if l.strip().startswith(str(self.pid))]
                if rows:
                    out.append(f"top IDLEW {rows[-1][1]}")
            except subprocess.TimeoutExpired:
                self.top.kill()
        return ", ".join(out)


# Skill directories under ~ that the engine reads as the user's own
# (skills.cpp), which would otherwise join every session of the run.
HOMESKILLS = {".claude", ".agents", ".cursor", ".codex"}


def standinhome(home):
    """HOME as the real one, a link to each of its entries, but without
    the user's own skills: else they join the run's sessions, longer
    prompts and longer lists in Info, and the checklist fails on a
    desktop whose user has skills (drive did on the Mac). Without their
    ~/.config/prospero too, which may have skills and plugins. The cache
    stays the real one's (uv; the desktop lock is already taken)."""
    real = os.path.expanduser("~")
    os.makedirs(home)
    for name in os.listdir(real):
        if name not in HOMESKILLS and name != ".config":
            os.symlink(os.path.join(real, name), os.path.join(home, name))
    config = os.path.join(real, ".config")
    os.makedirs(os.path.join(home, ".config"))
    for name in os.listdir(config) if os.path.isdir(config) else []:
        if name != "prospero":
            os.symlink(os.path.join(config, name), os.path.join(home, ".config", name))
    os.environ.setdefault("XDG_CACHE_HOME", os.path.join(real, ".cache"))
    os.environ["HOME"] = home


class PhonePart(threading.Thread):
    """The phones of --mode phones, each with somebody who holds it. A line
    of the window's log says what is to be done now (OP_SAY): "pair NAME",
    with the code that the window logged last; then, with the phone that
    was paired first, "open", "prompt TEXT", until that is answered, "ask
    TEXT", until its agent asks, "deny", until that turn ends, and
    "unshare". "kid TEXT" has the agent leave a subagent at work, which
    asks, and "go" has that ask again. "askkid TEXT" prompts it, until it
    asks, and "denykid" denies that. "lan SETTING" adds that to listen in
    the configuration, and "lan" takes both away. "save" has the configuration change."""

    def __init__(self, port, host, ini):
        super().__init__(daemon=True)
        self.port, self.via = port, host.args.host
        self.host, self.ini = host, ini
        self.lines = queue.Queue()
        self.code = self.sid = self.kid = self.phone = self.stream = None
        self.did, self.problems = [], []
        self.start()

    def hear(self, line):
        self.lines.put(line.strip())

    def run(self):
        while (line := self.lines.get()) is not None:
            code = re.fullmatch(r"prospero: phone: https://phone\.example/#(\S+)", line)
            told = re.fullmatch(r"prospero: drive: say: (\w+) ?(.*)", line)
            if code:
                self.code = code[1]
            elif told and not self.problems:  # what follows would only fail too
                try:
                    getattr(self, "do_" + told[1])(told[2])
                    self.did.append(told[1])
                except Exception as e:  # noqa: BLE001: each is the checklist's failure
                    self.problems.append(f"the phone, told to {told[1]}: {type(e).__name__}: {e}")

    def do_pair(self, name):
        r = fake_phone.Phone(self.port, self.code, via=self.via).post("/pair", {"name": name})
        if r["status"] != 200 or r["name"] != name:
            raise RuntimeError(f"{r}")
        self.phone = self.phone or fake_phone.Phone(self.port, r["key"], name, via=self.via)

    def do_lan(self, extra):
        """The settings that the window made for the network: with more,
        each after a ";", or gone."""
        with_it = "listen = *\n" + extra.replace("; ", "\n") + "\n" if extra else ""
        text, n = re.subn(r"(?m)^listen *=.*\n((pairing|steer) *=.*\n)*", with_it,
                          self.host.read(self.ini))
        if n != 1:
            raise RuntimeError(f"{n} times listen")
        self.host.write(self.ini, text)

    def do_open(self, _):
        st = self.phone.stream()
        self.sid = st.wait(lambda x: "sessions" in x)["sessions"][0]["sid"]
        st.close()
        self.stream = self.phone.stream(self.sid)
        self.stream.shared()

    def do(self, what, ev=None, **kw):
        """A command, until one more record of a kind comes of it."""
        n = len(self.stream.all(ev, self.sid)) if ev else 0
        r = self.phone.do(what, self.sid, **kw)
        if r["status"] != 200:
            raise RuntimeError(f"{r}")
        if ev:
            self.stream.wait(lambda x: len(self.stream.all(ev, self.sid)) > n)

    def do_prompt(self, text):
        self.do("prompt", "turn.end", text=text)

    def do_ask(self, text):
        self.do("prompt", "ask", text=text)

    def do_deny(self, _):
        req = self.stream.all("ask", self.sid)[-1]["req"]
        self.do("answer", "turn.end", req=req, decision="deny")

    def asking(self):
        """The subagent that asks, once one does."""
        def asks(x):
            return [y["sid"] for y in x.get("sessions", ())
                    if y.get("parent") == self.sid and y["state"] == "ask"]
        st = self.phone.stream()
        kid = asks(st.wait(asks))[0]
        st.close()
        return kid

    def do_kid(self, text):
        self.do("prompt", text=text)
        self.kid = self.asking()
        self.do("background", "turn.end")

    def do_go(self, _):
        fake_provider.STATE.told.set()
        self.asking()

    def do_askkid(self, text):
        r = self.phone.do("prompt", self.kid, text=text)
        if r["status"] != 200:
            raise RuntimeError(f"{r}")
        self.asking()

    def do_denykid(self, _):
        st = self.phone.stream(self.kid)
        st.shared()
        req = st.all("ask", self.kid)[-1]["req"]
        r = self.phone.do("answer", self.kid, req=req, decision="deny")
        if r["status"] != 200:
            raise RuntimeError(f"{r}")
        st.wait(lambda x: x.get("ev") == "answer" and x["req"] == req)
        st.close()

    def do_save(self, _):
        """The configuration changes, which the engine looks for once a
        second at most, as commands come, and then says anew what is so
        of what is shared."""
        n = len(self.stream.all("share", self.sid))
        self.host.write(self.ini, self.host.read(self.ini) + "# Saved again\n")
        time.sleep(1.2)
        self.phone.do("call.stop", self.sid, call="none")
        self.stream.wait(lambda x: len(self.stream.all("share", self.sid)) > n)

    def do_unshare(self, _):
        self.do("unshare")
        self.stream.ends("unshared")

    def finish(self):
        """What went wrong, once the window is gone."""
        self.lines.put(None)
        self.join(60)
        want = ["lan", "lan", "pair", "open", "prompt", "pair", "ask", "deny", "prompt", "ask", "deny",
                "kid", "denykid", "go", "denykid", "ask", "save", "deny",
                "askkid", "prompt", "denykid", "unshare"]
        if not self.problems and self.did != want:
            self.problems.append(f"the phones did {self.did}, not {want}")
        return self.problems


class Local:
    """The GUI here, its directories in a temporary one."""

    hear = None  # told each line of its log, if set

    def __init__(self, args):
        self.args = args
        # Resolved, as macOS's /var is a link to /private/var: the session's
        # folder is the real path, so the paths dropped and attached must
        # be too, as a user's are, or a check comparing them passes by
        # missing (a mention's attachments once dropped every attachment)
        self.root = os.path.realpath(tempfile.mkdtemp(prefix="prospero-gui-"))
        self.prospero = os.path.abspath(args.prospero)
        # The system's temporary directory for what this starts, as the
        # sessions' scratch directories go there
        tmp = os.path.join(self.root, "tmp")
        os.makedirs(tmp)
        os.environ.update({"TMP": tmp, "TEMP": tmp} if os.name == "nt" else {"TMPDIR": tmp})
        if os.name != "nt" and not args.ssh:
            standinhome(self.path("home"))

    def path(self, *parts):
        return os.path.join(self.root, *parts)

    def mkdir(self, path):
        os.makedirs(path, exist_ok=True)

    def write(self, path, text):
        # The bytes given, as Remote writes them, without Windows' text
        # mode, which would make each newline CRLF
        with open(path, "wb") as f:
            f.write(text.encode() if isinstance(text, str) else text)

    def read(self, path):
        try:
            with open(path) as f:
                return f.read()
        except OSError:
            return None

    def alive(self, pid):
        return alive(pid)

    def run(self, guiargs, timeout, cwd=None, tag="", env=None, sub="gui"):
        """Run the GUI, echoing its log (each line after tag, if any), in
        cwd (default the working directory). Returns (status, lines)."""
        cmd = [self.prospero] + ([sub] if sub else []) + guiargs
        print(" ".join(cmd), flush=True)
        p = subprocess.Popen(cmd, cwd=cwd or self.path("work"), stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, start_new_session=True,
                             env=dict(os.environ, **(env or {})))
        self.pid = p.pid  # the GUI running, for a watcher (Windows has no ps)
        lines = []
        meter = None
        deadline = time.monotonic() + timeout
        # A GUI that hangs prints nothing more: end it at the deadline. Its
        # group is the new session started for it here, signaled only
        # while p is not reaped, as the wait below may have done already
        # (signal_group checks)
        killed = threading.Event()

        def kill():
            if P.signal_group(p, P.KILL):
                killed.set()
        killer = threading.Timer(timeout + 5, kill)
        killer.start()
        try:
            for line in p.stdout:
                lines.append(line)
                sys.stdout.write(tag + line)
                sys.stdout.flush()
                if self.hear:
                    self.hear(line)
                if "drive: mark: " in line:
                    pid = guipid(self.prospero, self.path("state"))
                    if pid:
                        meter = Meter(pid, line.split("drive: mark: ")[1].strip())
                elif line.startswith("prospero: rates: ") and meter:
                    print("measured: " + meter.report(), flush=True)
                    meter = None
                if time.monotonic() > deadline:
                    break
            p.wait(timeout=max(1, deadline - time.monotonic()))
        except subprocess.TimeoutExpired:
            pass
        finally:
            killer.cancel()
        if p.poll() is None:
            # Still running past the deadline: its group, unreaped
            try:
                P.signal_group(p, P.KILL)
            except OSError:
                pass
            p.wait()
            return None, lines
        if killed.is_set():
            return None, lines  # the timer's, which killed the whole group
        return p.returncode, lines

    def popen(self, args, stdin=False):
        return subprocess.Popen(
            [self.prospero] + args, cwd=self.path("work"),
            stdin=subprocess.PIPE if stdin else subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)

    def listdir(self, path):
        try:
            return os.listdir(path)
        except OSError:
            return []

    def sessions(self, ini, state, work):
        return makesessions(self, ini, state, work)

    def strays(self):
        left = strays(self.root)
        for line in left:
            found = P.parse(line.split()[0])
            if found:
                try:
                    P.signal_ours(found[0], P.KILL, lambda q: ours(q, self.root))
                except (OSError, P.Refused):
                    pass
        return left

    def close(self, keep):
        if keep:
            print(f"kept {self.root}")
        else:
            # The stand-in home's links first, by themselves: they lead
            # into the user's real home
            home = self.path("home")
            for name in os.listdir(home) if os.path.isdir(home) else []:
                if os.path.islink(os.path.join(home, name)):
                    os.unlink(os.path.join(home, name))
            shutil.rmtree(self.root, ignore_errors=True)


class Remote:
    """The GUI on a Windows host, in its logged-in console session: a
    scheduled task, since DXGI refuses session 0 (OpenSSH). The provider
    stays here, reached through a reverse tunnel."""

    hear = None  # as Local's

    def __init__(self, args, port):
        import scenarios
        self.args = args
        rport = 20000 + random.randrange(20000)
        self.h = scenarios.SshHost(args.host, args.prospero, port, rport)
        self.root = self.h.root
        self.url = self.h.url
        self.task = f"prospero-gui-{random.randrange(1 << 32):08x}"
        self.tasks = []

    def path(self, *parts):
        return "/".join((self.root,) + parts)

    def mkdir(self, path):
        self.h.mkdir(path)

    def write(self, path, text):
        self.h.write(path, text)

    def read(self, path):
        return self.h.read(path)

    def alive(self, pid):
        return self.h.alive(pid)

    def run(self, guiargs, timeout, cwd=None, tag="", env=None, sub="gui"):
        win = lambda p: p.replace("/", "\\")
        q = lambda a: '"' + win(a) + '"' if "/" in a or " " in a else a
        name = "run" + tag.strip(" :[]")
        task = self.task + tag.strip(" :[]")
        import scenarios
        env = scenarios.pathenv(self.h.binpath, env)  # a newer w64devkit's sh
        sets = "".join(f"set {k}={win(v)}\r\n" for k, v in (env or {}).items())
        bat = ("@echo off\r\ncd /d \"%~dp0\"\r\n" + sets +
               q(self.h.exe) + (f" {sub} " if sub else " ") + " ".join(q(a) for a in guiargs) +
               f" > {name}.log 2>&1\r\necho done %errorlevel% >> {name}.log\r\n")
        self.h.write(self.path(name + ".bat"), bat)
        self.tasks.append(task)
        r = self.h.ssh(f'schtasks /create /tn {task} /tr "{win(self.path(name + ".bat"))}" '
                       f'/sc once /st 23:59 /it /f')
        if r.returncode:
            raise RuntimeError("schtasks /create: " + r.stdout + r.stderr)
        self.h.ssh(f"schtasks /run /tn {task}")
        print(f"{self.args.host}: {bat.splitlines()[-3]}", flush=True)
        seen = 0
        deadline = time.monotonic() + timeout
        status = None
        lines = []
        mark = None  # (pid, seconds of CPU, when) at a measurement's start
        while time.monotonic() < deadline:
            time.sleep(1 if self.args.mode in ("idle", "streamtest") else 3)
            text = self.h.read(self.path(name + ".log")) or ""
            lines = text.splitlines(keepends=True)
            for line in lines[seen:]:
                sys.stdout.write(tag + line)
                if self.hear:
                    self.hear(line)
                if "drive: mark: " in line:
                    pid = self.guipid()
                    mark = (pid, self.cputime(pid), time.monotonic()) if pid else None
                elif line.startswith("prospero: rates: ") and mark:
                    cpu1 = self.cputime(mark[0])
                    if mark[1] is not None and cpu1 is not None:
                        dt = time.monotonic() - mark[2]
                        print(f"measured: CPU {100 * (cpu1 - mark[1]) / dt:.1f}% of a "
                              f"core over {dt:.0f} s (polled: approximate)")
                    mark = None
            sys.stdout.flush()
            seen = len(lines)
            done = [l for l in lines if l.startswith("done ")]
            if done:
                status = int(done[-1].split()[1])
                break
        return status, [l for l in lines if not l.startswith("done ")]

    def popen(self, args, stdin=False, env=None):
        return self.h.popen(args, self.path("work"), stdin=stdin, env=env)

    def listdir(self, path):
        out = self.h.sh(f"ls {path} 2>/dev/null || true", check=False)
        return out.split()

    def sessions(self, ini, state, work):
        return makesessions(self, ini, state, work)

    def guipid(self):
        ps = ("Get-CimInstance Win32_Process -Filter \\\"Name='prospero.exe'\\\" | Where-Object "
              f"{{ $_.CommandLine -like '*{win_root(self.root)}*' -and $_.CommandLine -like '* gui *' }} | "
              "ForEach-Object { $_.ProcessId }")
        r = self.h.ssh(f'powershell -NoProfile -Command "{ps}"')
        pids = [int(x) for x in r.stdout.split() if x.isdigit()]
        if not pids:
            print(f"(no GUI process found: {r.stdout.strip()} {r.stderr.strip()})")
        return pids[0] if pids else None

    def cputime(self, pid):
        # Through CIM, which reaches into the console session
        ps = (f"Get-CimInstance Win32_Process -Filter \\\"ProcessId={pid}\\\" | "
              "ForEach-Object { $_.KernelModeTime + $_.UserModeTime }")
        r = self.h.ssh(f'powershell -NoProfile -Command "{ps}"')
        try:
            return int(r.stdout.strip()) / 1e7
        except ValueError:
            print(f"(no CPU time for {pid}: {r.stdout.strip()} {r.stderr.strip()})")
            return None

    def strays(self):
        ps = ("Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -like "
              f"'*{win_root(self.root)}*' }} | ForEach-Object {{ \"$($_.ProcessId) $($_.CommandLine)\" }}")
        r = self.h.ssh(f'powershell -NoProfile -Command "{ps}"')
        left = [l.strip() for l in r.stdout.splitlines() if l.strip()]
        for line in left:
            for pid in P.parse(line.split()[0]):
                self.h.killpid(pid)  # if still a process of the run's
        return left

    def close(self, keep):
        for task in self.tasks:
            self.h.ssh(f"schtasks /delete /tn {task} /f")
        if keep:
            print(f"kept {self.args.host}:{self.root}")
        else:
            self.h.close()


def makesessions(host, ini, state, work):
    """Two sessions for the GUI to find: "Say hello." run and closed, and
    "Hold me" held open by a headless engine, which is returned, its
    turn waiting on an ask with no deadline until the holder quits, so
    that its log, which the GUI follows, stays as it is meanwhile. Its
    record of 5 MiB is too big for any mailbox, the holder's own too, so
    the ask may show only in its log."""
    p = host.popen(["run", "-C", work, "-c", ini, "--state", state, "Say hello."])
    p.communicate(timeout=60)
    if isinstance(host, Local):
        # Screenshots for the transcript's thumbnails, from the fake
        # desktop helper (Python, so on this machine only)
        desk = host.path("desk.ini")
        host.write(desk, (host.read(ini) or "") +
                   "\n# The fake desktop's screenshots\n[desktop]\noffer = all\nask = false\n")
        env = dict(os.environ, PROSPERO_TEST_DESKTOP=json.dumps(
            [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                          "fake_desktop.py")]))
        r = subprocess.run([host.prospero, "run", "-C", work, "-c", desk, "--state", state,
                            "Look at the desktop."], cwd=work, env=env,
                           stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
        shots = r.stdout.count('"image":"out/')
        print(f"the desktop session: exit {r.returncode}, {shots} screenshots", flush=True)
    hold = host.path("hold.ini")
    host.write(hold, (host.read(ini) or "") +
               "\n# The holder's ask waits for good\n[guard]\nask_timeout = 0\n")
    holder = host.popen(["--headless", "--state", state, "-c", hold], stdin=True)
    cmd = {"cmd": "new", "id": 1, "cwd": work, "prompt": "Hold me: say hello.",
           "attended": 1}
    holder.stdin.write(json.dumps(cmd) + "\n")
    holder.stdin.flush()
    sid = None
    for line in holder.stdout:
        if sid is None and '"ev":"reply"' in line:
            sid = json.loads(line).get("sid")
        if '"ev":"ask"' in line:
            break
        if '"ev":"overflow"' in line and sid:
            log = host.path("state", "sessions", sid, "events.jsonl")
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline and '"ev":"ask"' not in (host.read(log) or ""):
                time.sleep(0.5)
            break
    # Its output must keep flowing, or it would block writing it
    threading.Thread(target=lambda: [None for _ in holder.stdout], daemon=True).start()
    return holder


def win_root(path):
    """The last part of a path, which names the run either way."""
    return path.replace("\\", "/").rsplit("/", 1)[-1]


def signals(args):
    """An idle GUI, with no deadline left to wake it, quits at once on
    SIGTERM and on SIGINT (Ctrl+C in its terminal). POSIX only."""
    problems = []
    prospero = os.path.abspath(args.prospero)
    for sig in (signal.SIGTERM, signal.SIGINT):
        root = tempfile.mkdtemp(prefix="prospero-sig-")
        state = os.path.join(root, "state")
        cmd = [prospero, "gui", "--fake", "--statedir", state]
        env = dict(os.environ, SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0")
        p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, env=env, start_new_session=True)
        time.sleep(8)  # past the probe and the layout's save: idle
        pid = guipid(prospero, state)
        if not pid:
            problems.append(f"{sig.name}: no GUI process")
            P.signal_group(p, signal.SIGKILL)
            p.wait()
            continue
        t0 = time.monotonic()
        P.signal_ours(pid, sig, lambda q: ours(q, state), "GUI")
        try:
            p.wait(timeout=5)
            print(f"{sig.name}: the idle GUI quit in {time.monotonic() - t0:.1f} s")
        except subprocess.TimeoutExpired:
            problems.append(f"{sig.name}: still running 5 s after the signal")
            P.signal_group(p, signal.SIGKILL)
            p.wait()
        shutil.rmtree(root, ignore_errors=True)
    for msg in problems:
        print("FAIL: " + msg)
    return 1 if problems else 0


def summaryproblems(status, lines, who):
    """What is wrong with a checklist's run: its exit, its summary, stale
    frames."""
    problems = []
    if status is None:
        problems.append(f"{who}: the harness did not exit in time")
    elif status != 0:
        problems.append(f"{who}: exit status {status}")
    summary = [l for l in lines if "drive:" in l and " checks, " in l]
    if not summary:
        problems.append(f"{who}: no checklist summary")
    elif " 0 failed" not in summary[-1] or " 0 stale" not in summary[-1]:
        problems.append(f"{who}: checklist: " + summary[-1].strip())
    if "STALE" in "".join(lines):
        problems.append(f"{who}: stale frames reported")
    return problems


def waitfor(pred, timeout, step=0.5):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        r = pred()
        if r:
            return r
        time.sleep(step)
    return None


def sessionlog(host, state, needle):
    """The text of the session log in state that holds needle, if any."""
    for sid in host.listdir(host.path("state", "sessions")):
        text = host.read(host.path("state", "sessions", sid, "events.jsonl")) or ""
        if needle in text:
            return text
    return None


def handoffproblems(status, lines, who):
    """What is wrong with a launch that should have handed off to the
    window holding its state directory, and exited."""
    if status is None:
        return [f"{who}: did not exit in time"]
    if status != 0:
        return [f"{who}: exit status {status}"]
    if not any("brought it forward" in l for l in lines):
        return [f"{who}: did not say it handed off"]
    return []



A11Y_ALLOW = os.path.join(os.path.dirname(os.path.abspath(__file__)), "a11y_allow.txt")


def a11ylint(lines):
    """With --a11y-lint: the controls the GUI logged as having no name
    ("a11y-lint: unnamed ROLE in WINDOW: LABEL") that no pattern in
    tests/a11y_allow.txt matches, as problems."""
    allow = []
    with open(A11Y_ALLOW, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                allow.append(line)
    seen = []
    for l in lines:
        i = l.find("a11y-lint: unnamed ")
        if i >= 0:
            what = l[i + len("a11y-lint: unnamed "):].rstrip()
            if what not in seen and not any(fnmatch.fnmatchcase(what, p) for p in allow):
                seen.append(what)
    return ["no accessible name: " + w for w in seen]

def launch(args, host, guiargs, guicwd):
    """--mode launch: the first window, started as "prospero gui --launch
    DIR", has a session in DIR after hello; a second launch, "prospero
    WORK" as from a terminal, hands off to it, which shows a new session
    in WORK and comes forward, and the launch exits saying so; the
    checklist goes on to an open event and a session with no folder,
    and quits. Then, here on POSIX with a display, two launches at once
    from a terminal with no window detach and return once a window is
    up, one window going on with both sessions, and a launch with no
    arguments at all detaches too. Returns problems and the logs."""
    problems = []
    first = {}
    t = threading.Thread(target=lambda: first.update(r=host.run(
        guiargs, args.timeout, guicwd, tag="[1] ")), daemon=True)
    t.start()
    more = []
    plain = ["-c", host.path("prospero.ini"), "--statedir", host.path("state")]
    if not waitfor(lambda: host.read(host.path("work", "launch-ready")), 120, 1):
        problems.append("the first window never showed its launch's session")
    else:
        status, lines = host.run([host.path("work")] + plain, 60, guicwd, tag="[2] ",
                                 sub=None)
        problems += handoffproblems(status, lines, "the second launch")
        if not any("with a new session in" in l for l in lines):
            problems.append("the second launch did not say the window starts its session")
        more += lines
    t.join(args.timeout + 60)
    status1, lines1 = first.get("r", (None, []))
    problems += summaryproblems(status1, lines1, "the first window")
    if status1 is not None and isinstance(host, Local) and os.name == "posix":
        p, lines = detaching(host, plain)
        problems += p
        more += lines
    return problems, lines1 + more


def detached(host):
    """The pids of the windows that "prospero DIR" left running detached
    in the run's directory (--detached on their command lines), each a
    process of this user's naming the run's directory."""
    out = subprocess.run(["ps", "-eo", "pid=,args="], capture_output=True,
                         text=True).stdout
    found = []
    for line in out.splitlines():
        pid, _, rest = line.strip().partition(" ")
        if rest.startswith(host.prospero + " ") and " --detached" in rest and \
                host.root in rest:
            found += [p for p in P.parse(pid) if ours(p, host.root)]
    return found


def detaching(host, plain):
    """Two "prospero DIR" launches at once from a terminal (a pty for
    their output, which is what they detach for) with no window on the
    state directory: each detaches and exits once a window answers,
    giving the terminal back; one window goes on, the other having
    handed off to it, with a session in either directory. The window is
    then asked to quit (SIGTERM), by the pid found from its command line,
    checked as ours."""
    if sys.platform.startswith("linux") and not os.environ.get("DISPLAY") \
            and not os.environ.get("WAYLAND_DISPLAY"):
        print("detaching: skipped, with no display for a window to go on in", flush=True)
        return [], []
    problems, lines = [], []
    dirs = [host.path("work", "two"), host.path("work", "three")]
    for d in dirs:
        host.mkdir(d)
    t0 = time.monotonic()
    master, slave = os.openpty()
    procs = [subprocess.Popen([host.prospero, d] + plain, cwd=host.path("work"),
                              stdin=subprocess.DEVNULL, stdout=slave, stderr=slave,
                              start_new_session=True)
             for d in dirs]
    os.close(slave)
    out = b""
    for i, p in enumerate(procs):
        try:
            p.wait(timeout=20)
        except subprocess.TimeoutExpired:
            P.signal_group(p, P.KILL)
            p.wait()
            problems.append(f"detaching launch {i} did not return")
        if p.returncode != 0:
            problems.append(f"detaching launch {i}: exit status {p.returncode}")
    dt = time.monotonic() - t0
    while select.select([master], [], [], 0.5)[0]:
        try:
            got = os.read(master, 1 << 16)
        except OSError:  # EIO: no process holds the terminal any more
            break
        if not got:
            break
        out += got
    os.close(master)
    for line in out.decode(errors="replace").splitlines():
        lines.append(f"[d] {line.rstrip()}\n")
        print(lines[-1], end="", flush=True)
    print(f"the detaching launches returned in {dt:.1f} s", flush=True)
    if dt > 10:
        problems.append(f"the detaching launches took {dt:.1f} s to return")

    def made():
        cwds = []
        for sid in host.listdir(host.path("state", "sessions")):
            text = host.read(host.path("state", "sessions", sid, "events.jsonl")) or ""
            first = text.split("\n", 1)[0]
            try:
                cwds.append(json.loads(first).get("cwd"))
            except ValueError:
                pass
        real = [os.path.realpath(d) for d in dirs]
        return all(r in cwds for r in real)
    if not waitfor(made, 30, 0.5):
        problems.append("the detached window has not both launches' sessions")
    else:
        print("the detached window has both launches' sessions", flush=True)
    time.sleep(2)  # the other window, had it gone on, would show by now
    pids = detached(host)
    print(f"detached windows: {pids}", flush=True)
    if len(pids) != 1:
        problems.append(f"{len(pids)} detached windows, not one")
    log = (host.read(host.path("state", "gui.log")) or "") + "".join(lines)
    if "brought it forward, with a new session in" not in log:
        problems.append("the later detached launch did not hand off to the first (gui.log)")
    for pid in pids:
        try:
            P.signal_ours(pid, signal.SIGTERM, lambda q: ours(q, host.root))
        except (OSError, P.Refused) as e:
            problems.append(f"cannot ask the detached window to quit: {e}")
            continue
        if not waitfor(lambda: not alive(pid), 20, 0.5):
            problems.append(f"the detached window {pid} did not quit")
            try:
                P.signal_ours(pid, P.KILL, lambda q: ours(q, host.root))
            except (OSError, P.Refused):
                pass
    p, more = barelaunch(host)
    problems, lines = problems + p, lines + more
    if sys.platform == "darwin" and isinstance(host, Local):
        return problems, lines  # macOS would put up a crash dialog
    p, more = crashlaunch(host)
    return problems + p, lines + more


def barelaunch(host):
    """A launch from a terminal with no arguments at all: it detaches as
    "prospero DIR" does, and a window goes on. With no -c or --statedir,
    XDG_CONFIG_HOME and XDG_STATE_HOME keep it to the run's directory,
    and it runs as a copy of the program there, so that the window's
    command line names that directory for detached() and ours()."""
    problems, lines = [], []
    exe   = host.path("work", "bare", "prospero")
    cwd   = host.path("work", "four")
    xdg   = host.path("xdg")
    state = os.path.join(xdg, "state", "prospero")
    for d in (os.path.dirname(exe), cwd, os.path.join(xdg, "config", "prospero"), state):
        host.mkdir(d)
    shutil.copy2(host.prospero, exe)
    shutil.copy(host.path("prospero.ini"), os.path.join(xdg, "config", "prospero"))
    # A text size other than the default's, as at another display scale:
    # the window opens at it, before any frame (#74)
    with open(os.path.join(xdg, "config", "prospero", "prospero.ini"), "a") as f:
        f.write("\n[ui]\nfont_size = 19\n")
    env = dict(os.environ, XDG_CONFIG_HOME=os.path.join(xdg, "config"),
               XDG_STATE_HOME=os.path.join(xdg, "state"))
    master, slave = os.openpty()
    p = subprocess.Popen([exe], cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                         stdout=slave, stderr=slave, start_new_session=True)
    os.close(slave)
    try:
        p.wait(timeout=20)
    except subprocess.TimeoutExpired:
        P.signal_group(p, P.KILL)
        p.wait()
        problems.append("the bare launch did not return")
    out = b""
    while select.select([master], [], [], 0.5)[0]:
        try:
            got = os.read(master, 1 << 16)
        except OSError:
            break
        if not got:
            break
        out += got
    os.close(master)
    for line in out.decode(errors="replace").splitlines():
        lines.append(f"[b] {line.rstrip()}\n")
        print(lines[-1], end="", flush=True)
    if p.returncode != 0:
        problems.append(f"the bare launch: exit status {p.returncode}")
    if any("usage:" in l.lower() for l in lines):
        problems.append("the bare launch printed its usage, not a window")

    def found():
        out = subprocess.run(["ps", "-eo", "pid=,args="], capture_output=True,
                             text=True).stdout
        pids = []
        for line in out.splitlines():
            pid, _, rest = line.strip().partition(" ")
            if rest.startswith(exe + " ") and " --detached" in rest:
                pids += [q for q in P.parse(pid) if ours(q, host.root)]
        return pids
    pids = []
    if not waitfor(lambda: pids.extend(found()) or pids, 10, 0.5):
        problems.append("no detached window went on from the bare launch")
    if os.stat(state).st_mode & 0o77:
        problems.append("the bare launch left its state directory open to other accounts")
    print(f"the bare launch's windows: {pids}", flush=True)
    for pid in pids:
        try:
            P.signal_ours(pid, signal.SIGTERM, lambda q: ours(q, host.root))
        except (OSError, P.Refused) as e:
            problems.append(f"cannot ask the bare launch's window to quit: {e}")
            continue
        if not waitfor(lambda: not alive(pid), 20, 0.5):
            problems.append(f"the bare launch's window {pid} did not quit")
            try:
                P.signal_ours(pid, P.KILL, lambda q: ours(q, host.root))
            except (OSError, P.Refused):
                pass
    return problems, lines


def crashlaunch(host):
    """barelaunch's launch again, with its window crashing before it
    opens (PROSPERO_TEST_CRASH=detached): the launch says what the crash
    was, from the window's own line in gui.log, rather than pointing at
    a log with nothing in it (#74). A sanitizer keeps out of SIGSEGV, so
    that the line is the program's."""
    problems, lines = [], []
    exe = host.path("work", "bare", "prospero")
    xdg = host.path("xdg")
    env = dict(os.environ, XDG_CONFIG_HOME=os.path.join(xdg, "config"),
               XDG_STATE_HOME=os.path.join(xdg, "state"),
               PROSPERO_TEST_CRASH="detached",
               ASAN_OPTIONS="handle_segv=0:handle_abort=0")
    master, slave = os.openpty()
    p = subprocess.Popen([exe], cwd=host.path("work", "four"), env=env,
                         stdin=subprocess.DEVNULL, stdout=slave, stderr=slave,
                         start_new_session=True)
    os.close(slave)
    # Read while it runs: macOS drops what a pty holds once its last
    # writer is gone, where Linux keeps it to be read
    out, deadline = b"", time.monotonic() + 30
    while time.monotonic() < deadline:
        if select.select([master], [], [], 0.2)[0]:
            try:
                got = os.read(master, 1 << 16)
            except OSError:
                got = b""
            if got:
                out += got
                continue
        if p.poll() is not None:
            break
        time.sleep(0.05)  # at EOF, select says readable at once
    if p.poll() is None:
        P.signal_group(p, P.KILL)
        p.wait()
        problems.append("the crashing launch did not return")
    os.close(master)
    for line in out.decode(errors="replace").splitlines():
        lines.append(f"[c] {line.rstrip()}\n")
        print(lines[-1], end="", flush=True)
    said = [l for l in lines if "prospero: crashed with SIGSEGV" in l]
    if p.returncode != 1:
        problems.append(f"the crashing launch: exit status {p.returncode}, not 1")
    if not said:
        problems.append("the crashing launch did not say the window crashed with SIGSEGV")
    elif "0x44" not in said[0]:
        problems.append(f"the crashing launch did not name the address: {said[0].strip()}")
    if any("gui.log" in l for l in lines):
        problems.append("the crashing launch pointed at gui.log, not at the crash")
    return problems, lines


def hungupfile(host, trapfile, pidfile):
    """Whether a terminal's shell was hung up: its HUP trap's file, or on
    Windows, where busybox's sh runs no trap for it, its pid gone."""
    if os.name != "nt":
        return bool(host.read(host.path("work", trapfile)))
    found = P.parse(host.read(host.path("work", pidfile)) or "")
    return bool(found) and not alive(found[0])


AXAPP_TEXT = "pressed from another process"  # the a11y checklist's


def uiaprobewatch(args, host, done, problems):
    """--mode a11y on Windows: once the checklist is ready
    (uiaprobe-ready), tests/uiaprobe.ps1 checks the window from another
    process through UI Automation, as Voice Access would, and invokes
    Send; then uiaprobe-done, which the checklist waits for. Its
    failures are problems."""
    ready = host.path("work", "uiaprobe-ready")
    if not waitfor(lambda: done.is_set() or os.path.exists(ready), args.timeout, 0.2) \
            or done.is_set():
        return
    pid = getattr(host, "pid", None) or guipid(host.prospero, host.path("state"))
    status, msg = "fail", "the GUI's pid was not found"
    if pid:
        probe = os.path.join(os.path.dirname(os.path.abspath(__file__)), "uiaprobe.ps1")
        try:
            r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
                                "-File", probe, str(pid)], capture_output=True,
                               text=True, timeout=90)
            out = r.stdout.splitlines()
            for line in out:
                print("uiaprobe: " + line, flush=True)
            for line in r.stderr.splitlines():
                print("uiaprobe: stderr: " + line, flush=True)
            last = [x for x in out if x.startswith("status: ")]
            msg = last[-1][len("status: "):] if last else f"exit {r.returncode}, no status"
            status = "pass" if r.returncode == 0 and last and msg.startswith("pass") else "fail"
        except (OSError, subprocess.TimeoutExpired) as e:
            msg = f"could not run: {e}"
    print(f"uiaprobe: {status}: {msg}", flush=True)
    if status == "fail":
        problems.append(f"uiaprobe: {msg}")
    host.write(host.path("work", "uiaprobe-done"), status + "\n")


def axappwatch(args, host, done, problems):
    """--mode a11y on macOS: once the checklist is ready (axapp-ready),
    tests/axapp.py checks the window from another process, as Voice
    Control would, and presses Send; then axapp-done, which the checklist
    waits for. Skipped, with the reason said, without Prospero.app or its
    Accessibility grant; its failures are problems."""
    ready = host.path("work", "axapp-ready")
    if not waitfor(lambda: done.is_set() or os.path.exists(ready), args.timeout, 0.2) \
            or done.is_set():
        return
    import axapp
    pid = guipid(host.prospero, host.path("state"))
    if not pid:
        status, msg, p = "fail", "the GUI's pid was not found", None
    else:
        status, msg, p = axapp.run(os.path.realpath(args.axapp), pid, AXAPP_TEXT,
                                   say=lambda m: print("axapp: " + m, flush=True))
    for ok, what, detail in (p or {}).get("checks", []):
        print(("axapp: ok    " if ok else "axapp: FAIL  ") + what +
              ("" if ok else f": {detail!r}"), flush=True)
    if p and p.get("tree"):
        print(f"axapp: the tree, {len(p['tree'])} elements; the app's focused element: "
              f"{p.get('app_focused')}", flush=True)
        for d, r, sr, n in p["tree"]:
            print(f"axapp:   {'  ' * d}{r}{'/' + sr if sr else ''} {n!r}", flush=True)
    print(f"axapp: {status}: {msg}", flush=True)
    if status == "fail":
        problems.append(f"axapp: {msg}")
    host.write(host.path("work", "axapp-done"), status + "\n")


def background(args, host, guiargs, guicwd):
    """--mode background: the first window keeps its turn running in the
    background and goes, its process keeping the state directory's
    window lock, its GUI thread idle (here, where that can be measured);
    the turn ends with no window; a second launch on that
    state directory hands off to the first, which comes back, and exits;
    a third, the window up, raises it and exits; the first starts another
    turn, goes again, stops it from the tray, and its process ends after
    its idle time. Then "prospero serve" hosts the state directory, and
    a window attaching to it (passing over a stale registration) shows
    the session and prompts it, and quits. Here on POSIX, a window's
    process killed with SIGKILL leaves the lock free. Returns problems
    and the logs."""
    problems = []
    first = {}
    # Long enough to go on between the launches and the first's return,
    # short enough to end it all soon after
    t = threading.Thread(target=lambda: first.update(r=host.run(
        ["--background", "--host-idle", "20"] + guiargs, args.timeout, guicwd,
        tag="[1] ")), daemon=True)
    t.start()
    more = []
    if not waitfor(lambda: host.read(host.path("work", "bg-ready")), 120, 1):
        problems.append("the first window never went to the background")
    else:
        if sys.platform == "darwin" and isinstance(host, Local):
            # Its window gone, the process leaves the Dock: the menu bar's
            # icon is the way back
            pid = guipid(host.prospero, host.path("state"))
            kind = None
            for _ in range(15):
                kind = docktype(pid) if pid else "no process"
                if kind == "UIElement":
                    break
                time.sleep(0.2)
            print(f"the first window's process, in the background: {kind}", flush=True)
            if kind != "UIElement":
                problems.append(f"the first window's process is still in the Dock ({kind})")
        if isinstance(host, Local):
            # With no window, its GUI thread neither draws nor polls (SDL
            # polls every millisecond with no window to wait on)
            pid = guipid(host.prospero, host.path("state"))
            time.sleep(1)  # the window's going settles
            gui0 = mainthread(pid) if pid else None
            time.sleep(4)
            gui1 = mainthread(pid) if gui0 is not None else None
            if gui1 is not None:
                pct = 100 * (gui1 - gui0) / 4
                print(f"the shed window's GUI thread: {pct:.1f}% of a core", flush=True)
                if pct > 1:
                    problems.append(f"the GUI thread works with no window ({pct:.1f}%)")
        regs = host.listdir(host.path("state", "hosts"))
        print(f"registered hosts: {regs}", flush=True)
        if not regs:
            problems.append("no host registered")
        # The turn goes on, and ends, with no window
        done = waitfor(lambda: '"ev":"turn.end"' in (sessionlog(
            host, "state", "Stream in the background") or ""), 60, 1)
        if not done:
            problems.append("the turn did not end in the background")
        else:
            print("the turn ended in the background", flush=True)
        # The window's terminal tab went with it, its shell hung up
        if not waitfor(lambda: hungupfile(host, "hup-bg.txt", "bg.pid"), 5, 0.1):
            problems.append("going to the background did not hang up the terminal's shell")
        else:
            print("going to the background hung up the terminal's shell", flush=True)
        # Launched again: the shed window comes back, and this one goes
        status, lines = host.run(guiargs, 60, guicwd, tag="[2] ")
        problems += handoffproblems(status, lines, "the second launch")
        more += lines
        if not waitfor(lambda: host.read(host.path("work", "bg-back")), 60, 1):
            problems.append("the first window did not come back")
        else:
            # And again, the window up: raised
            status, lines = host.run(guiargs, 60, guicwd, tag="[3] ")
            problems += handoffproblems(status, lines, "the third launch")
            more += lines
    t.join(args.timeout + 60)
    status1, lines1 = first.get("r", (None, []))
    problems += summaryproblems(status1, lines1, "the first window")
    if status1 is not None and host.listdir(host.path("state", "hosts")):
        problems.append("a host is still registered after the first window quit")
    if status1 is not None:
        p, lines = serveattach(args, host, guiargs, guicwd)
        problems += p
        more += lines
    text = sessionlog(host, "state", "Stream in the background") or ""
    if '"via":"prompt"' not in text or text.count('"ev":"turn.end"') != 2:
        problems.append("the log lacks the turn or the attached window's prompt")
    later = sessionlog(host, "state", "Stream slowly for a while") or ""
    if '"why":"cancel"' not in later:
        problems.append("the tray's Stop all did not stop the later turn")
    if isinstance(host, Local) and os.name == "posix":
        problems += crashed(args)
    return problems, lines1 + more


def serveattach(args, host, guiargs, guicwd):
    """"prospero serve" hosting the state directory the first window had,
    and a window attaching to it (attachops), which must pass over a
    stale registration. Returns problems and the window's log."""
    problems = []
    state = host.path("state")
    serve = host.popen(["serve", "--state", state, "-c", host.path("prospero.ini"),
                        "--idle", "30"])
    # Its output must keep flowing, or it would block writing it
    threading.Thread(target=lambda: [None for _ in serve.stdout], daemon=True).start()
    lines = []
    regs = waitfor(lambda: host.listdir(host.path("state", "hosts")), 30, 0.5)
    print(f"prospero serve registered: {regs}", flush=True)
    sid = next((s for s in host.listdir(host.path("state", "sessions"))
                if "Stream in the background" in (host.read(host.path(
                    "state", "sessions", s, "events.jsonl")) or "")), None)
    if not regs:
        problems.append("prospero serve never registered")
    elif not sid:
        problems.append("no session of the first window's")
    elif not serveopen(host, state, sid):
        problems.append("the host would not open the session")
    else:
        # A registration whose host is long gone, which must hold up nothing
        stale = host.path("state", "hosts", "99999999.ini")
        dead = host.path("state", "run", "dead.sock") if not isinstance(host, Remote) \
            else "\\\\.\\pipe\\prospero-test-dead-host"
        host.write(stale, f"pid = 99999999\nendpoint = {dead}\nversion = 0.0.0\n"
                          f"proto = 0\nstarted = 1\n")
        # Probing every second while idle, so that a clock drawn with no
        # deadline (a host's age, say) is caught for sure
        status, lines = host.run(["--attach", "--aggressive"] + guiargs, args.timeout,
                                 guicwd, tag="[4] ")
        problems += summaryproblems(status, lines, "the attached window")
        if host.read(stale) is not None:
            problems.append("the stale registration is still there")
    # Its idle time, with nobody left
    try:
        serve.wait(timeout=90)
    except subprocess.TimeoutExpired:
        problems.append("prospero serve did not exit after its idle time")
        serve.kill()  # the test's own child
        serve.wait()
    return problems, lines


def serveopen(host, state, sid):
    """Have the host of state open sid, through a client that then goes,
    so that the host holds it, as a host whose window went holds what it
    ran. Returns whether the open was answered."""
    c = host.popen(["connect", "--local", "--state", state, "-c",
                    host.path("prospero.ini")], stdin=True)
    c.stdin.write(json.dumps({"cmd": "open", "id": 1, "sid": sid, "from": 0}) + "\n")
    c.stdin.flush()
    ok = [False]

    def read():
        for line in c.stdout:
            if '"ev":"reply"' in line and json.loads(line).get("id") == 1:
                ok[0] = json.loads(line).get("ok") == 1
                break
    r = threading.Thread(target=read, daemon=True)
    r.start()
    r.join(30)
    c.stdin.close()  # the link ends, and the host runs on
    try:
        c.communicate(timeout=30)
    except subprocess.TimeoutExpired:
        c.kill()  # the test's own child
        c.wait()
    print(f"the host opened {sid}: {ok[0]}", flush=True)
    return ok[0]


def crashed(args):
    """A window's process killed with SIGKILL leaves its state
    directory's window lock free: another window then takes it, and
    keeps it. POSIX only, here."""
    import fcntl
    problems = []
    prospero = os.path.abspath(args.prospero)
    root = tempfile.mkdtemp(prefix="prospero-crash-")
    state = os.path.join(root, "state")
    lock = os.path.join(state, "run", "gui.lock")

    def held():
        try:
            fd = os.open(lock, os.O_RDONLY)
        except OSError:
            return False
        try:
            fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
            return False
        except BlockingIOError:
            return True
        finally:
            os.close(fd)  # and with it the shared lock, if taken

    def start():
        cmd = [prospero, "gui", "--fake", "--statedir", state]
        env = dict(os.environ, SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0")
        return subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL, env=env, start_new_session=True)

    def stop(p, sig):
        pid = guipid(prospero, state)
        if pid:
            P.signal_ours(pid, sig, lambda q: ours(q, state), "GUI")
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            problems.append(f"still running 10 s after {sig.name}")
            P.signal_group(p, signal.SIGKILL)
            p.wait()

    p = start()
    if not waitfor(held, 30, 0.2):
        problems.append("crash: the window never took the lock")
    stop(p, signal.SIGKILL)
    if held():
        problems.append("crash: the lock is still held after SIGKILL")
    else:
        print("crash: the lock is free after SIGKILL", flush=True)
    p = start()
    if not waitfor(held, 30, 0.2) or p.poll() is not None:
        problems.append("crash: a new window did not take the lock")
    else:
        time.sleep(2)
        if p.poll() is not None:
            problems.append(f"crash: the new window exited ({p.returncode})")
        else:
            print("crash: a new window took the lock", flush=True)
    stop(p, signal.SIGTERM)
    shutil.rmtree(root, ignore_errors=True)
    return problems


def lanaddress(host):
    """This machine's address on the way to host."""
    import socket
    addr = socket.getaddrinfo(host, 22, socket.AF_INET)[0][4][0]
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((addr, 9))
        return s.getsockname()[0]
    finally:
        s.close()


def fakessh(home):
    """ssh, as far as the harness uses it: the command, here, in a home
    directory of the test's own, where deploying puts an engine."""
    return ("#!/bin/sh\n"
            "while [ $# -gt 1 ]; do\n"
            "  case \"$1\" in -o) shift 2;; -*) shift;; *) shift; break;; esac\n"
            "done\n"
            f"HOME='{home}'; export HOME; cd \"$HOME\" || exit 255\n"
            "exec sh -c \"$1\"\n")


def fakescp(home):
    """scp, as deploying uses it: the last two words, a file here and
    DEST:PATH, that path from the same home directory as fakessh's."""
    return ("#!/bin/sh\n"
            "for a; do src=$dst; dst=$a; done\n"
            f"exec cp \"$src\" '{home}'/\"${{dst#*:}}\"\n")

# The same for Windows, built there with w64devkit: the remote command
# is a command line of its own, run as is with standard I/O inherited,
# from fakessh.exe's own directory, its "home", where nothing else is:
# CreateProcess looks for a program in its parent's directory and the
# current one first, which as the run's root holds a prospero.exe. One
# not found exits 127, as sh's does, and the remote is missing.
FAKESSH_C = r"""
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>
int main(void)
{
    int       argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int       i    = 1;
    for (; i < argc-1; i++) {
        if (!wcscmp(argv[i], L"-o")) {
            i++;
        } else if (argv[i][0] != L'-') {
            break;  // the destination
        }
    }
    if (i+1 >= argc) {
        return 255;
    }
    wchar_t home[MAX_PATH];
    DWORD   len = GetModuleFileNameW(0, home, MAX_PATH);
    while (len && home[len-1] != L'\\') {
        len--;
    }
    home[len] = 0;
    if (!len || !SetCurrentDirectoryW(home)) {
        return 255;
    }
    STARTUPINFOW        si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessW(0, argv[i+1], 0, 0, TRUE, 0, 0, 0, &si, &pi)) {
        DWORD err = GetLastError();
        return err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND ? 127 : 255;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 255;
    GetExitCodeProcess(pi.hProcess, &code);
    return (int)code;
}
"""

# wsl.exe, as far as the harness uses it: two distros, Deb and Docker
# Desktop's, listed in UTF-16, and a command in Deb run here, where it
# finds no prospero, as in a new distro; also Far, unlisted, which a
# section names, its command run here too
def fakewsl(home):
    return ("#!/bin/sh\n"
            "if [ \"$1\" = -l ]; then printf '"
            + "".join(f"\\{b:03o}" for b in "Deb\r\ndocker-desktop\r\n".encode("utf-16-le"))
            + "'; exit 0; fi\n"
            "if [ \"$2\" != Deb ] && [ \"$2\" != Far ]; then\n"
            "  printf 'There is no distribution with the supplied name.\\r\\n'\n"
            "  printf 'Error code: Wsl/Service/WSL_E_DISTRO_NOT_FOUND\\r\\n'\n"
            "  exit 255\n"
            "fi\n"
            "shift 7\n"
            f"HOME='{home}'; export HOME; cd \"$HOME\" || exit 255\n"
            "PATH=/usr/bin:/bin exec sh -c \"$1\"\n")


# --mode hosttask: the parent, this window's session, starts a subagent
# on the remote far, as the prompt asks, and says what it heard; the
# subagent there writes outside its directory, which asks, or sleeps
def sc_hosttask(model, n, req):
    F = fake_provider
    msgs = req.get("messages", [])
    if msgs and msgs[-1].get("role") == "tool":
        yield from F.answer(model, "Heard: " + F.tool_results(req)[0][:200])
        return
    slow = "slow" in str(F.last_user(req))
    yield from F.tool(model, n, "task", {
        "description": "Sleep there" if slow else "Write there",
        "prompt": "Sleep." if slow else "Write outside.",
        "host": "far", "cwd": os.environ["HOSTTASK_WORK"], "model": F.second(model)})


def sc_hosttask_b(model, n, req):
    F = fake_provider
    slow = F.task_prompt(req).startswith("Sleep")
    if F.step(req) == 0 and slow:
        yield from F.tool(model, n, "shell", {"command": "sleep 12", "timeout": 60})
    elif F.step(req) == 0:
        yield from F.tool(model, n, "write", {"path": "../hosttask-outside.txt",
                                              "content": "from far\n"})
    elif slow:
        yield from F.answer(model, "Slept.")
    else:
        said = F.tool_results(req)
        yield from F.answer(model, "Wrote: " + (said[0][:80] if said else "?"))


# --mode chat: Miranda writes for three seconds, or says a word, runs a
# command, and sends a photo
def sc_chat_gui(model, n, req):
    F = fake_provider
    if req["messages"][-1].get("role") == "tool":
        yield from F.answer(model, "here you go\n\n![me, just now](photo.png)")
    elif "photo" in F.last_user_text(req):
        yield from F.calls(model, n, [("shell", {"command": "sleep 2; echo click"})],
                           say="hang on, let me find my camera")
    else:
        yield F.S.head()
        yield from F.think(model, "They want it slow.")
        for word in ["hey", " you.", " I", " was", " just", " thinking", " of",
                     " you,", " funny", " how", " that", " works"]:
            yield from F.text(model, word)
            yield F.S.sleep(0.3)
        yield from F.finish(model)


fake_provider.SCENARIOS["chat_gui"] = sc_chat_gui
fake_provider.SCENARIOS["hosttask"] = sc_hosttask
fake_provider.SCENARIOS["hosttask_b"] = sc_hosttask_b


# The remote mode's stalled paths there, when far is this machine (or
# the Windows host's own): a slow one, and one that never answers; and
# the drive mode's, files/stall*.txt, in the window's own file workers
FSSTALL = {"PROSPERO_TEST_FSSTALL": "stallslow=2500;stalldead=600000",
           "PROSPERO_TEST_FSSTUCK_MS": "5000"}


class Far:
    """The remote host of --mode remote: over real ssh (--ssh), with the
    harness built there, or this machine itself through a fake ssh, its
    host started here for the test. Either way, in directories of its own
    that go at the end."""

    def __init__(self, args, host, url, model, nonce, ask=3, thin=False, extra=""):
        self.args = args
        self.host = host
        self.local = not args.ssh
        self.windows = isinstance(host, Remote)
        # Far runs on Windows: driven over --host, or this machine itself
        self.winfar = self.windows or os.name == "nt"
        self.server = None
        self.gvim = None  # the fake gvim's folder, here only
        if self.local:
            self.root = host.path("far")
            self.prospero = host.h.exe if self.windows else host.prospero
        else:
            self.root = f"{args.remote_root}/gui-{nonce}"
            self.prospero = args.remote_prospero
        self.state = self.root + "/state"
        self.work = self.root + "/work"
        self.config = self.root + "/prospero.ini"
        cfg = config(url, model, ask) + "\n# Its host goes soon after its last client\n" \
                                   "[host]\nidle_exit = 5\n" \
                                   "\n# A model only it has, for its sessions' picker\n" \
                                   f"[model fake:far:{nonce}]\ncontext = 100000\n"
        if thin:
            cfg = "# No endpoint: a thin host\n[host]\nidle_exit = 5\n"
        cfg += extra
        if self.local:
            host.mkdir(self.work)
            host.mkdir(self.state)
            host.write(self.config, cfg)
            host.write(self.work + "/hello.txt", "hello world\n")
            host.write(self.work + "/pixels.png", pngfixture(40, 30))
            host.write(self.work + "/stallslow.txt", "slow\n")
            host.write(self.work + "/page.html", "<!DOCTYPE html><p>A far page.\n")
            host.write(self.work + "/stalldead.txt", "dead\n")
            host.mkdir(self.work + "/nested")  # for the directory's completion
            if self.winfar:
                # No scp stand-in: the steps that need one are skipped
                fakehome = host.path("fakehome")
                self.ssh = fakehome + "/fakessh.exe"
                self.scp = None
                host.mkdir(fakehome)
                host.write(host.path("fakessh.c"), FAKESSH_C)
                if self.windows:
                    host.h.sh(f"cd {host.root} && gcc -O2 -o {self.ssh} fakessh.c -lshell32")
                else:
                    subprocess.run(["gcc", "-O2", "-o", self.ssh, host.path("fakessh.c"),
                                    "-lshell32"], check=True)
            else:
                # Its home directory, not this user's: deploying there
                # writes .prospero
                home = os.path.join(host.root, "fakehome")
                host.mkdir(home)
                self.ssh = os.path.join(host.root, "fakessh")
                host.write(self.ssh, fakessh(home))
                os.chmod(self.ssh, 0o755)
                self.scp = os.path.join(host.root, "fakescp")
                host.write(self.scp, fakescp(home))
                os.chmod(self.scp, 0o755)
                self.wsl = os.path.join(host.root, "fakewsl")
                host.write(self.wsl, fakewsl(home))
                os.chmod(self.wsl, 0o755)
            # The remote mode's Open in editor on a file there runs the
            # editor far's login shell names: the fake mg, as $VISUAL. On
            # POSIX its own home's .profile sets it for plain sh, which
            # no profile of the user's touches; on Windows, with no login
            # shell, its environment does, mg.cmd calling w64devkit's sh by
            # its full path: far's server, started over ssh through
            # cmd.exe, may have no w64devkit on PATH (biron's does not)
            env = None
            if args.mode == "remote":
                mg = self.root + "/mg"
                host.write(mg, MG_EDITOR)
                if self.windows or os.name == "nt":
                    if self.windows:
                        # w64devkit's own sh.exe: a newer w64devkit's
                        # busybox.exe, the one copied to the root, has
                        # no shell applet
                        bin_ = host.h.sh('cd "$HOME/w64devkit/bin" && pwd -W').strip()
                        sh = '"' + bin_.replace("/", "\\") + '\\sh.exe"'
                    else:
                        sh = '"' + shutil.which("sh").replace("\\", "/") + '"'
                    host.write(self.root + "/mg.cmd",
                               f'@{sh} "%~dp0mg" %*\r\n@exit /b %errorlevel%\r\n')
                    visual = (self.root + "/mg.cmd").replace("/", "\\")
                    env = dict(FSSTALL, VISUAL=visual) if self.windows else \
                          dict(os.environ, VISUAL=visual)
                else:
                    os.chmod(mg, 0o755)
                    host.write(os.path.join(home, ".profile"),
                               f"VISUAL={shword(mg)}; export VISUAL\n")
                    host.mkdir(self.root + "/bin")
                    host.write(self.root + "/bin/gvim", FAR_GVIM)
                    os.chmod(self.root + "/bin/gvim", 0o755)
                    self.gvim = self.root + "/bin"
                    env = dict(os.environ, HOME=home, SHELL="/bin/sh")
            # The host first, here: started through the fake ssh, it would
            # descend from the GUI's reaper (Linux: a subreaper), or stay
            # in its job (Windows), and go with the stream dropped
            serve = ["serve", "--state", self.state, "-c", self.config, "--idle", "600"]
            if args.mode == "thin":
                # No sandbox there: the window's [sandbox] mode = auto,
                # which it takes, runs its commands unsandboxed
                base = env or ({} if self.windows else os.environ)
                env = dict(base, PROSPERO_TEST_SANDBOX="none")
            if self.windows:
                self.server = host.popen(serve, env=env)
            else:
                self.server = subprocess.Popen(
                    [self.prospero] + serve, stdin=subprocess.DEVNULL,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                    start_new_session=True, env=env)
        else:
            png = base64.b64encode(pngfixture(40, 30)).decode()
            self.sh(f"mkdir -p {self.work}/nested {self.state} && "
                    f"echo 'hello world' > {self.work}/hello.txt && "
                    f"echo slow > {self.work}/stallslow.txt && "
                    f"echo '<p>A far page.' > {self.work}/page.html && "
                    f"echo dead > {self.work}/stalldead.txt && "
                    f"echo {png} | base64 -d > {self.work}/pixels.png")
            b = cfg.replace("'", "")
            self.sh(f"cat > {self.config} <<'EOF'\n{b}EOF\n")

    def sh(self, script):
        """A script there: its login shell's, else (--ssh-windows, whose
        login shell is cmd.exe) w64devkit's sh, reading it."""
        if self.args.ssh_windows:
            script = 'export PATH="$HOME/w64devkit/bin:$PATH"\n' + script + "\n"
            return subprocess.run(["ssh", "-o", "BatchMode=yes", self.args.ssh,
                                   "w64devkit\\bin\\sh.exe -l -s"], input=script,
                                  capture_output=True, text=True, timeout=120).stdout
        return subprocess.run(["ssh", "-o", "BatchMode=yes", self.args.ssh, script],
                              capture_output=True, text=True, timeout=120).stdout

    def section(self):
        dest = "here" if self.local else self.args.ssh
        gvim = (f"\n# The fake gvim, which reaches r's files by scp://\n"
                f"[tools]\npath_prepend = {self.gvim}\n" if self.gvim else "")
        return gvim + (f"\n# The checklist's remote host\n[remote r]\nssh = {dest}\n"
                f"path = {self.prospero}\nstate = {self.state}\nconfig = {self.config}\n"
                f"\n# One that fails: ssh would take its destination for an option\n"
                f"[remote bad]\nssh = -oProxyCommand=false\n"
                + (f"\n# One with no engine there (no path, and none on PATH\n"
                   f"# here), which offers to deploy one, as asked\n"
                   f"[remote missing]\nssh = {dest}\nstate = {self.state}-missing\n"
                   f"config = {self.config}\ndeploy = ask\n" if self.local else "")
                + (f"\n# The same host, through the stand-in for wsl.exe\n"
                   f"[remote rw]\nwsl = Far\npath = {self.prospero}\n"
                   f"state = {self.state}\nconfig = {self.config}\n"
                   if self.local and not self.winfar else ""))

    def hostsection(self):
        """--mode hosttask's: the remote far, this machine through the
        fake ssh, which the engine's subagents reach too."""
        return (f"\n# Subagents' remote host\n[remote far]\nssh = here\n"
                f"path = {self.prospero}\nstate = {self.state}\nconfig = {self.config}\n")

    def env(self):
        if not self.local:
            return {}
        elif self.args.mode in ("hosttask", "thin", "terminal", "builtin"):
            env = {"PROSPERO_TEST_SSH": self.ssh}
            if self.scp:
                env["PROSPERO_TEST_SCP"] = self.scp
            if self.args.mode == "builtin":
                # [remote r], which the checklist adds as Settings would
                # (OP_CFGSET): a remote in the file from the start would
                # hide the first-run card
                env.update(PROSPERO_TEST_R_SSH="here", PROSPERO_TEST_R_PATH=self.prospero,
                           PROSPERO_TEST_R_STATE=self.state,
                           PROSPERO_TEST_R_CONFIG=self.config)
            return env
        elif self.winfar:
            return dict(FSSTALL, PROSPERO_TEST_SSH=self.ssh, PROSPERO_TEST_FARMG="1")
        # Engines started through the fake ssh leave out a cap, as an
        # older one would; this one's host, started here, does not. Its
        # login shell has the fake mg as $VISUAL
        return {"PROSPERO_TEST_SSH": self.ssh, "PROSPERO_TEST_WSL": self.wsl,
                "PROSPERO_TEST_SCP": self.scp, "PROSPERO_TEST_DROPCAP": "bypass",
                "PROSPERO_TEST_FARMG": "1", "PROSPERO_TEST_FARGVIM": "1"}

    def hosts(self):
        """The hosts running for its state directory, as JSONL lines."""
        if self.local:
            r = subprocess.run([self.prospero, "hosts", "--state", self.state],
                               capture_output=True, text=True)
            return [l for l in r.stdout.splitlines() if l.strip()]
        out = self.sh(f"'{self.prospero}' hosts --state '{self.state}'")
        return [l for l in out.splitlines() if l.strip()]

    def close(self, keep):
        """Over ssh, its host, left by the GUI, runs on until its idle
        exit: wait for that, and say if it did not. Here, the host started
        for the test stops with it."""
        problems = []
        if not self.local and waitfor(lambda: not self.hosts(), 40, 2) is None:
            problems.append(f"the remote host still runs: {self.hosts()}")
        if self.server and self.windows:
            # Told to quit, through a client of its own
            c = self.host.popen(["connect", "--local", "--state", self.state,
                                 "-c", self.config], stdin=True)
            c.stdin.write('{"cmd":"quit","id":1}\n')
            c.stdin.flush()
            try:
                c.communicate(timeout=30)
            except subprocess.TimeoutExpired:
                c.kill()
            try:
                self.server.communicate(timeout=30)
            except subprocess.TimeoutExpired:
                problems.append("the host started for the test did not quit")
                self.server.kill()
        elif self.server and self.server.poll() is None:
            self.server.terminate()  # ours: started above
            self.server.wait(timeout=10)
        if not keep and not self.windows:
            if self.local:
                shutil.rmtree(self.root, ignore_errors=True)
            else:
                self.sh(f"rm -rf {self.root}")
        return problems


def ctrready(args):
    """Why --mode containers cannot run here, else None. With --runtime
    auto, args.rt becomes the one the window should pick: the first of
    docker and podman that answers."""
    names = ["docker", "podman"] if args.runtime == "auto" else [args.runtime]
    args.rt = None
    for name in names:
        if not shutil.which(name):
            continue
        r = subprocess.run([name, "version", "--format", "{{.Server.Version}}"],
                           capture_output=True, text=True, timeout=30)
        if not r.returncode:
            args.rt = name
            break
    if not args.rt:
        return f"no {' or '.join(names)} that answers"
    r = subprocess.run([args.rt, "image", "inspect", "--format", "{{.Os}}", args.image],
                       capture_output=True, text=True, timeout=30)
    if r.returncode or r.stdout.strip() != "linux":
        return f"no {args.image} here (pull it, or pass --image)"
    return None


class CtrWatch:
    """--mode containers: the runtime's containers made during the run,
    as it lists them, each inspected once when first seen: those there
    before are never touched. Any left at the end is removed, by name."""

    def __init__(self, args):
        self.rt = args.rt
        self.before = set(self.names())
        self.seen = {}
        self.done = threading.Event()
        self.thread = threading.Thread(target=self.watch, daemon=True)
        self.thread.start()

    def names(self):
        r = subprocess.run([self.rt, "ps", "-a", "--filter", "label=com.nullprogram.prospero",
                            "--format", "{{.Names}}"], capture_output=True, text=True,
                           timeout=30)
        return [n for n in r.stdout.split() if n.startswith("prospero-")]

    def watch(self):
        while not self.done.wait(0.5):
            for n in self.names():
                if n in self.before or n in self.seen:
                    continue
                r = subprocess.run([self.rt, "inspect", n], capture_output=True, text=True,
                                   timeout=30)
                try:
                    self.seen[n] = json.loads(r.stdout)[0]
                except (ValueError, IndexError):
                    pass

    def close(self, state):
        self.done.set()
        self.thread.join(timeout=60)
        problems = []
        # The session's container (p-), and its subagent's (t-), which
        # binds /out too
        kinds = sorted(n[len("prospero-"):][:2] for n in self.seen)
        if kinds != ["p-", "t-"]:
            problems.append(f"containers made: {sorted(self.seen)}, not a p- and a t-")
        for n, j in self.seen.items():
            task = n.startswith("prospero-t-")
            hc = j.get("HostConfig", {})
            labels = j.get("Config", {}).get("Labels") or {}
            binds = {m.get("Destination"): m for m in j.get("Mounts", [])
                     if m.get("Type") == "bind"}
            if hc.get("NetworkMode") != "none":
                problems.append(f"{n}: network {hc.get('NetworkMode')}, not none")
            if labels.get("com.nullprogram.prospero") != "1" or \
                    not labels.get("com.nullprogram.prospero.owner") or \
                    (labels.get("com.nullprogram.prospero.task") == "1") != task:
                problems.append(f"{n}: labels {labels}")
            want = ["/out", "/prospero/state"] if task else ["/prospero/state"]
            if sorted(binds) != want or not os.path.realpath(
                    binds["/prospero/state"].get("Source", "")).startswith(
                        os.path.realpath(state)):
                problems.append(f"{n}: binds {list(binds.values())}, not {want}")
            if not hc.get("Init"):
                problems.append(f"{n}: no --init")
            vols = [m.get("Name") for m in j.get("Mounts", [])
                    if m.get("Type") == "volume" and m.get("Destination") == "/work"]
            if len(vols) != 1:
                problems.append(f"{n}: /work is not a volume of its own")
            elif subprocess.run([self.rt, "volume", "inspect", vols[0]],
                                capture_output=True, timeout=30).returncode == 0:
                subprocess.run([self.rt, "volume", "rm", vols[0]], capture_output=True,
                               timeout=30)
                problems.append(f"{n}: its /work volume was left")
            print(f"container {n}: network none, labelled, {', '.join(want)} bound, "
                  f"--init, /work a volume")
        left = set(self.names()) - self.before
        for n in sorted(left):
            # Made during the run, so the window's: removed by name
            subprocess.run([self.rt, "rm", "-f", n], capture_output=True, timeout=60)
            problems.append(f"container {n} left after its Delete")
        return problems


# Each mode: its timeout (seconds), whether tests/vm.py runs it by default,
# and whether it takes the whole machine, as it measures (idle,
# streamtest, bench) or adopts the daemon's new containers (CtrWatch).
MODES = {
    "drive":      dict(timeout=1200, default=True,  whole=False),
    "idle":       dict(timeout=600,  default=False, whole=True),
    "streamtest": dict(timeout=600,  default=False, whole=True),
    "e2e":        dict(timeout=600,  default=False, whole=False),
    "signals":    dict(timeout=600,  default=True,  whole=False),
    "settings":   dict(timeout=600,  default=True,  whole=False),
    "enginestop": dict(timeout=600,  default=True,  whole=False),
    "bench":      dict(timeout=600,  default=False, whole=True),
    "memsoak":    dict(timeout=3600, default=False, whole=True),
    "background": dict(timeout=600,  default=True,  whole=False),
    "remote":     dict(timeout=600,  default=True,  whole=False),
    "compose":    dict(timeout=600,  default=True,  whole=False),
    "sessions":   dict(timeout=600,  default=True,  whole=False),
    "plan":       dict(timeout=600,  default=True,  whole=False),
    "launch":     dict(timeout=600,  default=True,  whole=False),
    "firstrun":   dict(timeout=600,  default=True,  whole=False),
    "mcp":        dict(timeout=600,  default=True,  whole=False),
    "hosttask":   dict(timeout=600,  default=True,  whole=False),
    "changes":    dict(timeout=600,  default=True,  whole=False),
    "thin":       dict(timeout=600,  default=True,  whole=False),
    "containers": dict(timeout=600,  default=False, whole=True),
    "terminal":   dict(timeout=600,  default=True,  whole=False),
    "a11y":       dict(timeout=600,  default=True,  whole=False),
    "builtin":    dict(timeout=600,  default=True,  whole=False),
    "plugins":    dict(timeout=600,  default=True,  whole=False),
    "debug":      dict(timeout=600,  default=True,  whole=False),
    "chat":       dict(timeout=600,  default=True,  whole=False),
    "phones":     dict(timeout=600,  default=True,  whole=False),
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--prospero",
                    help="the binary, or with --host the .exe on that host")
    ap.add_argument("--subprocess", action="store_true",
                    help="the engine as prospero --headless")
    ap.add_argument("--inbox-cap", type=int,
                    help="the GUI's inbox, small to force lost records (default "
                         "256 KiB, but the GUI's own for --mode bench, which "
                         "measures how fast a history arrives)")
    ap.add_argument("--mode", default="drive", choices=list(MODES))
    ap.add_argument("--rounds", type=int,
                    help="--mode memsoak's rounds (default the checklist's, 40)")
    ap.add_argument("--minute-ms", type=int, default=6000,
                    help="--mode memsoak's engine minute (PROSPERO_TEST_MINUTE_MS), "
                         "short so that idle sessions park within the run, after "
                         "7 of them (default 6000; 0: a real minute)")
    ap.add_argument("--ssh", help="with --mode remote: the remote host, over real ssh "
                                  "(default: this machine, through a fake ssh)")
    ap.add_argument("--remote-prospero", help="with --ssh: the harness built there")
    ap.add_argument("--remote-root", default="/tmp",
                    help="with --ssh: where its directories go there")
    ap.add_argument("--ssh-windows", action="store_true",
                    help="with --ssh: a Windows host whose login shell is cmd.exe, "
                         "with w64devkit for the test's scripts")
    ap.add_argument("--model", help="with --mode e2e: the model (required)")
    ap.add_argument("--builtin", metavar="FILE",
                    help="with --mode e2e: the window's own model, from this GGUF "
                         "(no --model or --url; with --host, a path there)")
    ap.add_argument("--image", default="alpine:latest",
                    help="with --mode containers: the image, already pulled")
    ap.add_argument("--runtime", default="auto",
                    help="with --mode containers: docker, podman, or auto (the "
                         "first that answers, as the window picks)")
    ap.add_argument("--timeout", type=float,
                    help="seconds for the GUI (default: the mode's, in MODES)")
    ap.add_argument("--keep", action="store_true", help="keep the directories")
    ap.add_argument("--url", help="with --mode e2e: the endpoint (default http://localhost/)")
    ap.add_argument("--shots", help="save the checklist's screenshots here")
    ap.add_argument("--a11y-lint", action="store_true",
                    help="accessibility on, failing on visible controls with no "
                         "name that tests/a11y_allow.txt doesn't allow")
    ap.add_argument("--axapp", default=os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                    "..", "build-signed", "Prospero.app"),
                    help="with --mode a11y on macOS: the Prospero.app whose reaper, and "
                         "Accessibility grant, run tests/axapp.py against the window")
    ap.add_argument("--host", help="run the GUI on this Windows host's console")
    ap.add_argument("--trace", action="store_true", help="log where presses land")
    ap.add_argument("--screen", default="1920x1080",
                    help="headless on Linux: the private display's size")
    ap.add_argument("--wm", default="openbox",
                    help="headless on Linux: openbox, none, or a window manager's command")
    ap.add_argument("--fake", action="store_true",
                    help="the fake agent, no engine: M1's checklist and measurements")
    ap.add_argument("--modes-json", action="store_true",
                    help="print the modes' table (MODES) as JSON and exit")
    args = ap.parse_args()
    if args.modes_json:
        print(json.dumps(MODES))
        return 0
    if not args.prospero:
        ap.error("--prospero is required")
    if args.timeout is None:
        args.timeout = MODES[args.mode]["timeout"]
    lock = None if args.host else slots.take(  # noqa: F841, held to exit
        f"gui.py --mode {args.mode}", MODES[args.mode]["whole"])
    # Ended by a signal, it still cleans up (atexit): the display, and
    # the GUI and engine it started, which have sessions of their own
    for sig in ("SIGTERM", "SIGHUP"):
        if hasattr(signal, sig):
            signal.signal(getattr(signal, sig), lambda n, _: sys.exit(128 + n))
    if not args.host and slots.headless():
        # A display, window manager and bus of its own, before any thread
        desk = headless.Desktop(args.screen, args.wm, slots.count(),
                                keepruntime=args.mode == "containers")
        atexit.register(desk.stop)
        desk.start()
    elif sys.platform == "darwin":
        # Nothing it starts takes the focus from the user's work, and the
        # GUI keeps its hands off the user's clipboard and input
        for k in ("SDL_WINDOW_ACTIVATE_WHEN_SHOWN", "SDL_WINDOW_ACTIVATE_WHEN_RAISED"):
            os.environ.setdefault(k, "0")
        os.environ.setdefault("PROSPERO_TEST_HANDSOFF", "1")
    if args.mode == "signals":
        return signals(args)
    # The window's editor comes from its configuration alone
    for k in ("VISUAL", "EDITOR"):
        os.environ.pop(k, None)

    if args.mode in ("hosttask", "thin") and (args.host or args.ssh):
        ap.error(f"--mode {args.mode} runs only here, through the fake ssh")
    if args.mode == "changes" and args.host:
        ap.error("--mode changes runs only here, its repository made by git here")
    if args.mode == "changes" and not shutil.which("git"):
        print("changes: skipped, no git")
        return 0
    ctrwatch = None
    if args.mode == "containers":
        if args.host or args.ssh:
            ap.error("--mode containers runs only here, with a runtime here")
        why = ctrready(args)
        if why:
            print(f"containers: skipped, {why}")
            return 0
    if args.mode == "remote" and args.ssh and not args.remote_prospero:
        ap.error("--ssh needs --remote-prospero")
    if args.builtin:
        if args.mode != "e2e" or args.model or args.url:
            ap.error("--builtin goes with --mode e2e, and no --model or --url")
        if not args.host and not os.path.isfile(args.builtin):
            ap.error(f"--builtin: no file {args.builtin}")
        args.model = "gemma-4-e2b"
        if not args.host:  # with --host, a path there, given in run's env
            os.environ["PROSPERO_BUILTIN_MODEL"] = os.path.abspath(args.builtin)
    if args.mode == "e2e" and not args.model:
        ap.error("--mode e2e needs --model")
    # A remote host over ssh reaches the provider on this machine's address
    bind = lanaddress(args.ssh) if args.mode == "remote" and args.ssh else "127.0.0.1"
    srv, url = fake_provider.start(bind)
    nonce = f"{random.randrange(1 << 32):08x}"
    model = f"fake:gui:{nonce}"
    fake_provider.STATE.register(model)
    for name, listing in M4MODELS.items():
        fake_provider.STATE.register(f"fake:{name}:{nonce}", **listing)
    host = Remote(args, srv.server_address[1]) if args.host else Local(args)
    closed = []

    def leftovers():
        # Exited early, by an error or a signal: what it started goes
        if not closed:
            host.strays()
            srv.shutdown()
            host.close(args.keep)
    atexit.register(leftovers)
    work = host.path("work")
    state = host.path("state")
    ini = host.path("prospero.ini")
    host.mkdir(work)
    host.mkdir(state)
    host.write(host.path("work", "hello.txt"), "hello world\n")
    if args.mode == "a11y":
        # A Dictation trace for "ns replay": its stand-in, made by hand
        trace = os.path.join(os.path.dirname(os.path.abspath(__file__)), "a11y_dictation.trace")
        with open(trace, encoding="utf-8") as f:
            host.write(host.path("work", "dictation.trace"), f.read())
    if args.mode == "enginestop":
        args.subprocess = True  # the GUI's --enginestop implies it
    curl = host.url if args.host else url
    if args.mode == "e2e":
        before = e2econfig(args.url or "http://localhost/", args.model, bool(args.builtin))
    elif args.mode == "settings":
        # Asks wait out the screenshots; a role holds the long value; an
        # included model, which cannot be deleted here, an endpoint to
        # delete, and a remote, never connected; and the shipped Gruvbox,
        # included, for [ui] theme to pick by name
        host.write(host.path("team.ini"), "# Shared\n[model shared]\ntemperature = 0.1\n")
        gruvbox = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                               "assets", "themes", "gruvbox.ini")
        with open(gruvbox) as f:
            host.write(host.path("gruvbox.ini"), f.read())
        before = config(curl, model, 120, SETTINGS_EXTRA)
        head, _, rest = before.partition("\n")
        before = f"{head}\ninclude = team.ini\ninclude = gruvbox.ini\n{rest}"
    elif args.mode == "enginestop":
        before = config(curl, model, 60)
    elif args.mode == "compose":
        if args.host:
            ap.error("--mode compose runs only here: its test editor is a sh script")
        host.mkdir(host.path("bin"))
        editor = host.path("bin", f"prospero-test-editor-{nonce}")
        host.write(editor, COMPOSE_EDITOR)
        os.chmod(editor, 0o755)
        # A skill of the workspace's, for /name's completion
        host.mkdir(host.path("work", ".claude", "skills", "zzcheck"))
        host.write(host.path("work", ".claude", "skills", "zzcheck", "SKILL.md"),
                   "---\ndescription: A skill of the checklist's\n---\nCheck.\n")
        # A binary file for a mention whose contents cannot come
        host.write(host.path("work", "zbinary.dat"), "\x7fELF\x00\x01binary\n")
        filesfixtures(host)  # for the Files tabs kept across the restart
        before = config(curl, model, extra=composeconfig(editor, nonce))
    elif args.mode == "plan":
        # The agent plans (fake_provider's sc_plan); a model to switch to
        # while the plan waits
        # A skill of the workspace's, sent while the plan waits
        host.mkdir(host.path("work", ".claude", "skills", "zzplan"))
        host.write(host.path("work", ".claude", "skills", "zzplan", "SKILL.md"),
                   "---\ndescription: A skill of the checklist's\n---\nPlan so.\n")
        model = f"fake:plan_gui:{nonce}"
        fake_provider.STATE.register(model)
        extra = f"\n[model fake:plan_gui_b:{nonce}]\ntemperature = 0.5\n"
        # The session plans in a role that names plan mode's tools, the
        # default role, which the New session dialog starts at
        extra += "\n[role planner]\ntools = default enter_plan_mode exit_plan_mode\n"
        if not args.host:
            # Edit plan's editor, a sh script (the checklist skips it
            # without one)
            editor = host.path("plan-edit.sh")
            host.write(editor, PLAN_EDITOR)
            extra += f"\n# Edit plan's editor, a test script\n[ui]\neditor = sh {shword(editor)}\n"
            # And a terminal editor for Edit plan's Terminal tab, the fake
            # mg by its full path, which the checklist sets as [ui] editor
            # (OP_TERMEDITOR); the login shell its tab starts through,
            # plain sh
            mg = host.path("mg")
            host.write(mg, MG_EDITOR)
            if os.name == "nt":
                sh = shutil.which("sh").replace("\\", "/")
                host.write(host.path("mg.cmd"),
                           f'@"{sh}" "%~dp0mg" %*\r\n@exit /b %errorlevel%\r\n')
                mg = host.path("mg.cmd")
            else:
                os.chmod(mg, 0o755)
                os.environ["SHELL"] = "/bin/sh"
            os.environ["PROSPERO_TEST_MG"] = shword(mg)
        before = config(curl, model, 60, extra, top="role = planner\n")
    elif args.mode == "mcp":
        # A fake MCP server over HTTP that wants a sign-in (OAuth), here,
        # where the window's stand-in browser fetches from
        if args.host:
            ap.error("--mode mcp runs only here: its fake server listens on this machine")
        mcpsrv = subprocess.Popen(
            [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                          "fake_mcp.py"), "--http", "--oauth"],
            stdout=subprocess.PIPE, text=True,
            env={**os.environ, "FAKE_MCP_LOG": host.path("mcp.log")})
        mcpport = int(mcpsrv.stdout.readline())
        # Its url from a web include, trusted by the user's own file, so
        # that it waits for Approve first
        with fake_provider.STATE.lock:
            fake_provider.STATE.served[f"{nonce}-team.ini"] = (
                f"[mcp web]\nurl = http://127.0.0.1:{mcpport}/mcp\n")
        # And an endpoint of kind chatgpt, signed in to at the fake's
        # issuer, which the window's stand-in browser visits too
        os.environ["PROSPERO_TEST_CHATGPT_AUTH"] = f"{curl}/chatgpt"
        # And one of kind copilot, signed in to at the fake's GitHub
        os.environ["PROSPERO_TEST_COPILOT_AUTH"] = f"{curl}/copilot-gh"
        before = (f"include = {curl}/fake/serve/{nonce}-team.ini\n" +
                  config(curl, model, 60, "\n[mcp web]\ntrust = yes\n"
                         f"\n[endpoint gpt]\nkind = chatgpt\n"
                         f"url = {curl}/chatgpt/backend-api/codex/responses\n"
                         f"\n[endpoint cop]\nkind = copilot\nurl = {curl}/copilot\n"))
    elif args.mode == "sessions":
        # A model and a shell to switch to; a remote listed always,
        # never reached, and one listed only while connected; [sandbox]
        # mode = auto with no sandbox (PROSPERO_TEST_SANDBOX=none below),
        # so that the shell list's label is amber
        before = config(curl, model, 60,
                        f"\n[model fake:gui_b:{nonce}]\ntemperature = 0.5\n"
                        "\n[shell other]\nprogram = sh\ndescription = A second shell\n"
                        "\n[sandbox]\nmode = auto\n"
                        "\n[remote far]\nssh = far.invalid\n"
                        "\n[remote hidden]\nssh = hidden.invalid\nlist = connected\n")
        if isinstance(host, Local):
            # A role with the desktop tool, its helper the fake (which
            # every process of the run inherits), for a subagent's ask
            # allowed always; the checklist skips it without the role.
            # Not in drive mode: there the configuration would outgrow
            # its small inbox.
            os.environ["PROSPERO_TEST_DESKTOP"] = json.dumps(
                [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                              "fake_desktop.py")])
            before += DESKROLE
    elif args.mode == "hosttask":
        # The parent's model, and its subagent's, which far has too
        model = f"fake:hosttask:{nonce}"
        fake_provider.STATE.register(model)
        fake_provider.STATE.register(fake_provider.second(model))
        before = config(curl, model)
    elif args.mode == "firstrun":
        before = firstconfig(curl)
    elif args.mode == "builtin":
        # Nothing set up: the first-run card offers the built-in model.
        # Then r, with no endpoint, runs a session on it
        before = firstconfig(curl)
        os.environ.update(builtinenv(curl))
    elif args.mode == "changes":
        gitrepo(work)
        before = config(curl, model)
    elif args.mode == "phones":
        # No address yet: the window asks for it. A page to hand out, or
        # it would say that this build has none. A second for phones is
        # shorter, so that a code runs out in 18
        phoneport = fake_phone.freeport(args.host)
        before = config(curl, model, 60, f"\n[mobile]\nport = {phoneport}\n")
        page = io.BytesIO()
        with zipfile.ZipFile(page, "w") as z:
            z.writestr("page/index.html", "<!doctype html><title>A page</title>\n")
        host.write(host.path("page.zip"), page.getvalue())
        phones = PhonePart(phoneport, host, ini)
        host.hear = phones.hear
    elif args.mode == "plugins":
        # Seven plugins (tests/plugins): asker asks about every call, bad
        # imports what Prospero doesn't provide (an older WASI's fd_write),
        # so it fails to load, brave offers the search kind [web] search
        # names, tools offers the agent tools, agent tools that act for the
        # agent, serve does work of its own, once an hour, and skills skills
        # that bring tools
        plugdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plugins")
        extra = "\n[web]\nsearch = brave\n"
        for name, module, settings in (("asker", "testplug", "setting.mode = ask\n"),
                                       ("bad", "refused-unstable", ""),
                                       ("brave", "brave", ""),
                                       ("tools", "testtool", "setting.server = https://example.com/x\n"),
                                       ("agent", "testagent", ""),
                                       ("serve", "testserve", ""),
                                       ("skills", "testskill", "")):
            with open(os.path.join(plugdir, f"{module}.wasm"), "rb") as f:
                path = host.path(f"{name}.wasm")
                host.write(path, f.read())
            extra += f"\n[plugin {name}]\npath = {path}\n{settings}"
        # And spare, in the plugins folder beside the file, which no
        # section names: Settings lists it, to be set up
        host.mkdir(host.path("plugins"))
        with open(os.path.join(plugdir, "testplug.wasm"), "rb") as f:
            host.write(host.path("plugins", "spare.wasm"), f.read())
        os.environ["PROSPERO_TEST_YES"] = "yes"
        os.environ["PROSPERO_TEST_NO"] = "no"
        before = config(curl, model, 60, extra)
    elif args.mode == "debug":
        # The debugger's fixture (tests/plugins/stops.c), its module in the
        # working directory and its two sources below it, by the trailing
        # parts of the paths that its line info has. bare has none, and
        # stuck, off until the checklist turns it on, traps as it starts
        plugdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plugins")
        host.mkdir(host.path("work", "tests"))
        host.mkdir(host.path("work", "tests", "plugins"))
        for name, to in (("stops.c", ("tests", "plugins", "stops.c")),
                         ("stops.c", ("tests", "plugins", "other.c")),
                         ("stops.wasm", ("stops.wasm",)), ("testplug.wasm", ("bare.wasm",))):
            with open(os.path.join(plugdir, name), "rb") as f:
                host.write(host.path("work", *to), f.read())
        os.environ["PROSPERO_TEST_YES"] = "yes"
        before = config(curl, model, 60, f"""
[plugin stops]
path = {host.path("work", "stops.wasm")}

[plugin bare]
path = {host.path("work", "bare.wasm")}

[plugin stuck]
path = {host.path("work", "stops.wasm")}
enabled = no
setting.mode = trap
""")
    elif args.mode == "chat":
        # A role that chats, its agent sc_chat_gui
        model = f"fake:chat_gui:{nonce}"
        fake_provider.STATE.register(model)
        host.write(host.path("work", "photo.png"), pngfixture(240, 180))
        before = config(curl, model, 60, "\n[role miranda]\nname = Miranda\nkind = chat\n"
                                         "prompt = You are Miranda.\n")
    elif args.mode in ("terminal", "background"):
        # bash without the user's rc files, for its line editing (Ubuntu's
        # /bin/sh, dash, has none), with a known prompt; else a plain sh
        shell = "/bin/bash --norc --noprofile" if os.path.exists("/bin/bash") else "/bin/sh"
        if args.mode == "terminal" and os.name != "nt" and not args.host and \
                os.path.exists("/bin/bash"):
            # A plain /bin/bash, which the engine hooks for its prompt's
            # marks (Run in Terminal), its rc file a home of its own's,
            # here and on r (through the fake ssh), for the same prompt
            os.environ.setdefault("XDG_CACHE_HOME", os.path.expanduser("~/.cache"))
            termhome = host.path("termhome")
            for home in (termhome, os.path.join(host.root, "fakehome")):
                host.mkdir(home)
                host.write(os.path.join(home, ".bashrc"),
                           "PS1='tty$ '\nPS2='tty> '\nHISTFILE=\n")
            os.environ["HOME"] = termhome
            shell = "/bin/bash"
        if os.name == "nt":
            # busybox's sh from w64devkit, with its vim, less, seq and tr
            shell = shword(shutil.which("sh").replace("\\", "/"))
        termcfg = f"\n[terminal]\nshell = {shell}\nscrollback = 100\n"
        before = config(curl, model) + termcfg
        os.environ["PS1"] = "tty$ "
        os.environ["HISTFILE"] = ""  # not the user's history
        if args.mode == "terminal":
            # Open in editor's terminal editor, the fake mg, by its full
            # path, which no profile's PATH shadows, on a file of
            # numbered lines; the login shell an editor's tab starts
            # through, plain sh
            mg = host.path("mg")
            host.write(mg, MG_EDITOR)
            if os.name == "nt" or args.host:  # a Windows host's
                sh = shutil.which("sh").replace("\\", "/") if not args.host else "sh"
                host.write(host.path("mg.cmd"),
                           f'@"{sh}" "%~dp0mg" %*\r\n@exit /b %errorlevel%\r\n')
                mg = host.path("mg.cmd")
            else:
                os.chmod(mg, 0o755)
                os.environ["SHELL"] = "/bin/sh"
            host.write(host.path("work", "edit.txt"),
                       "".join(f"line {i}\n" for i in range(1, 31)))
            before += f"\n# Open in editor's, a fake terminal editor\n[ui]\neditor = {shword(mg)}\n"
    elif args.mode == "drive" and not args.fake:
        before = config(curl, model, extra=m4config(curl, nonce))
        if not args.host:
            # The window's file workers stall files/stall*.txt, and give
            # up on a worker after 5 s (fswork.cpp); a --host gets these
            # through host.run's env
            os.environ.update(FSSTALL)
        if not args.host:
            # Open in editor's editor, a sh script (the checklist skips it
            # without one)
            editor = host.path("config-edit.sh")
            host.write(editor, CONFIG_EDITOR)
            before += (f"\n# Open in editor's editor, a test script, and Files' "
                       f"Open in editor's command\n[ui]\neditor = sh {shword(editor)}\n"
                       f"editor_line = sh {shword(editor)} +{{line}} {{file}}\n")
        # Command tools (Run a long command tool, ...), and a file
        # outside the workspace for one to ask to read. On Windows
        # w64devkit's busybox.exe by its full path, its applet a hidden
        # word: commands run only a .exe or .com
        if os.name != "nt" and not isinstance(host, Remote):
            before += ("\n# Command tools, run with no shell\n"
                       "[command nap]\nprogram = sleep\nusage = nap <secs:int>\n"
                       "\n[command lister]\nprogram = ls\n"
                       "usage = lister [-l] [<path:read>...]\n")
        else:
            if isinstance(host, Remote):
                bb = host.h.sh('cd "$HOME/w64devkit/bin" && pwd -W').strip() + "/busybox.exe"
            else:
                bb = (shutil.which("busybox") or "busybox.exe").replace("\\", "/")
            before += ("\n# Command tools, run with no shell\n"
                       f"[command nap]\nprogram = {bb}\nusage = nap {{sleep}} <secs:int>\n"
                       f"\n[command lister]\nprogram = {bb}\n"
                       "usage = lister {ls} [-l] [<path:read>...]\n")
        host.mkdir(host.path("gui-cmdread"))
        host.write(host.path("gui-cmdread", "listed.txt"), "listed\n")
        # A directory for the ask allowed always
        host.mkdir(host.path("gui-always"))
        host.mkdir(host.path("gui-perms"))  # and one the Permissions pane grants
        # Instruction files for the info popup, and files to compact over
        host.write(host.path("work", "AGENTS.md"), "# Checklist rules\n\nKeep it short.\n")
        # A skill of the project's, a link in the info popup to its SKILL.md
        host.mkdir(host.path("work", ".claude", "skills", "zzinfo"))
        host.write(host.path("work", ".claude", "skills", "zzinfo", "SKILL.md"),
                   "---\ndescription: A skill for the info popup\n---\nInfo.\n")
        bigfiles(host, "small-", 8, 160)
        bigfiles(host, "big-", 10, 512)
        filesfixtures(host)
    elif args.mode == "memsoak":
        # Memory over rounds (#124): big reads in the prune role's big
        # window, long answers compacted in the default model's
        before = config(curl, model, extra=m4config(curl, nonce))
        bigfiles(host, "big-", 10, 512)
    elif args.mode == "a11y":
        # A remote listed always, never reached: a second host, so the
        # sidebar has host headings to check whatever this machine has
        # (a container runtime makes one, but not everywhere)
        before = config(curl, model, extra="\n[remote far]\nssh = far.invalid\n")
        imagefixtures(host)  # an inline image, named by its alt text
    else:
        before = config(curl, model)
    far = None
    if args.mode == "remote":
        if not args.ssh:
            # Far's engine, started here, stalls these paths' fs commands
            # (fswork.cpp), and gives up on a worker after 5 s; the GUI
            # runs the checklist's steps for them only when it has these
            os.environ.update(FSSTALL)
        far = Far(args, host, curl, model, nonce)
        # An include by URL, to fetch again from the settings window
        head, _, rest = before.partition("\n")
        before = f"{head}\ninclude = {curl}/fake/include.ini\n{rest}" + far.section()
    elif args.mode == "hosttask":
        # Its subagent's ask waits for the checklist to answer it
        far = Far(args, host, curl, model, nonce, ask=60)
        before += far.hostsection()
        os.environ["HOSTTASK_WORK"] = far.work
    elif args.mode == "terminal":
        # r, a host here through the fake ssh, started with this
        # environment (PS1), runs the same shell for its sessions' tabs
        far = Far(args, host, curl, model, nonce, extra=termcfg)
        before += far.hostsection().replace("[remote far]", "[remote r]")
    elif args.mode == "builtin" and not (args.host or args.ssh):
        # r, with no endpoint, added later (OP_CFGSET), runs on the
        # window's built-in model: here only, through the fake ssh
        far = Far(args, host, curl, model, nonce, thin=True)
    elif args.mode == "thin":
        # r has no endpoint: it runs on this window's models, and has the
        # user's skills here, one of them theirs alone
        far = Far(args, host, curl, model, nonce, thin=True)
        skills = host.path("skills")
        host.mkdir(skills + "/gnotes")
        host.write(skills + "/gnotes/SKILL.md",
                   "---\nname: gnotes\ndescription: Take notes, for the user alone\n"
                   "disable-model-invocation: true\n---\nTake notes in notes.md.\n")
        before += f"\n# The user's own skills, which r may use\n[skills]\npaths = {skills}\n"
        before += ("\n# Taken by r, which sets none: its shell picker in amber, with no\n"
                   "# sandbox (PROSPERO_TEST_SANDBOX=none below, here too)\n"
                   "[sandbox]\nmode = auto\n")
        # A plugin of the user's here, delivered to r, which runs it there
        plugdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plugins")
        with open(os.path.join(plugdir, "testtool.wasm"), "rb") as f:
            tt = host.path("tt.wasm")
            host.write(tt, f.read())
        before += f"\n# Delivered to r\n[plugin tt]\npath = {tt}\n"
        if not (args.host or args.ssh):
            # An MCP server of this window's, trusted, which r's session
            # calls through this computer: here only, where the fake runs
            fake = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fake_mcp.py")
            before += (f"\n# Served to r, trusted there too\n[mcp web]\n"
                       f"command = '{sys.executable}' '{fake}'\ntrust = yes\n")
            os.environ["PROSPERO_TEST_THIN_MCP"] = "1"
        before += far.hostsection().replace("[remote far]", "[remote r]")
    elif args.mode == "containers":
        # The image first in New session's list; its container copies work
        before = config(curl, model, 60) + (f"\n# The checklist's container\n[container]\n"
                                            f"runtime = {args.runtime}\n"
                                            f"images = {args.image}\n")
        print(f"containers: {args.rt}, as {args.runtime} picks")
        fake_provider.GUI_CTRIMAGE = args.image  # its subagent's
        ctrwatch = CtrWatch(args)
    host.write(ini, before)

    holder = None
    if args.mode == "drive" and not args.fake:
        holder = host.sessions(ini, state, work)
    if args.mode == "sessions":
        # A folder to fork a session into
        host.mkdir(host.path("work", "moved"))
        # A subagent whose parent is gone, as a container's transcript
        # kept after its parent was deleted: a root, to trash as one. A
        # session run here, its first record then naming a parent
        p = host.popen(["run", "-C", work, "-c", ini, "--state", state, "Orphaned subagent"])
        p.communicate(timeout=60)
        sid = host.listdir(host.path("state", "sessions"))[0]
        log = host.path("state", "sessions", sid, "events.jsonl")
        first, rest = (host.read(log) or "").split("\n", 1)
        rec = dict(json.loads(first), parent="20261101-000000-9one", call="c1", depth=1)
        host.write(log, json.dumps(rec, separators=(",", ":")) + "\n" + rest)

    paths = [ini, state, work]
    guicwd = None
    if args.mode == "drive" and not args.host:
        # Relative to the GUI's directory, which the engine process (in
        # the state directory) does not share
        guicwd = host.root
        paths = [os.path.relpath(p, guicwd) for p in paths]
    guiargs = ["-c", paths[0], "--statedir", paths[1], "--cwd", paths[2]]
    if args.mode != "background":
        guiargs.insert(0, f"--{args.mode}")  # it runs two checklists
    if args.mode == "launch":
        # prospero gui --launch DIR: a session in DIR after hello
        host.mkdir(host.path("work", "one"))
        guiargs.insert(1, host.path("work", "one"))
        # A tree for the directory's completion: folders "al" picks and
        # those it must not (a dot folder, a file), and folders in one
        for d in ("alpha/one", "alpha/two/deep", "alpha/three", "alpine", "beta", ".alhidden"):
            host.mkdir(host.path("work", "pick", *d.split("/")))
        host.write(host.path("work", "pick", "alfile"), "a file\n")
    if args.a11y_lint:
        guiargs += ["--a11y-lint"]
    if args.inbox_cap or args.mode not in ("bench", "background", "memsoak"):
        # Small, to lose records, yet over the largest single message:
        # a config.get reply carries the whole schema, near 64 KiB alone
        guiargs += ["--inbox-cap", str(args.inbox_cap or 1 << 18)]
    if far:
        guiargs += ["--rcwd", far.work]
    if args.mode == "containers":
        # Typed with a leading ~, which must be this computer's home
        rcwd = work
        if not args.host and not args.ssh and os.name != "nt":
            rcwd = "~/" + os.path.relpath(work, os.path.expanduser("~"))
        guiargs += ["--rcwd", rcwd]
    if args.mode == "firstrun":
        guiargs += ["--display", "1280x720"]  # too small: maximized
    if args.subprocess:
        guiargs.append("--engine=subprocess")
    if args.trace:
        guiargs.append("--trace-drive")
    if args.fake:
        guiargs.append("--fake")
    if args.shots and not args.host:
        os.makedirs(args.shots, exist_ok=True)
        guiargs += ["--shots", os.path.abspath(args.shots)]

    t0 = time.monotonic()
    problems = []
    if args.mode == "background":
        problems, lines = background(args, host, guiargs, guicwd)
        status = 0
    elif args.mode == "launch":
        problems, lines = launch(args, host, guiargs, guicwd)
        status = 0
    elif args.mode == "compose":
        # Twice: the second finds the drafts the first left
        status, lines = host.run(guiargs, args.timeout, guicwd)
        problems += summaryproblems(status, lines, "the window")
        status = 0
        if not problems:
            # Files records the second run must deal with: a session of
            # this state directory gone (dropped once listed), a remote's
            # (kept, its host unknown), and the window's own again (the
            # first, the first run's, wins), in a second section; and an
            # older version, as after an upgrade, for What's New
            ms = int(time.time()*1000)
            with open(host.path("state", "imgui.ini"), "ab") as f:
                f.write((f"\n[Prospero][Files]\n"
                         f"Root=here,u{ms},s20200101-000000-dead\n"
                         f"Tab=*,o0,p/nowhere/gone.txt\n"
                         f"Root=remote,u{ms},s20200101-000000-beef,hnowhere\n"
                         f"Tab=*,r,o0,p/nowhere/far.txt\n"
                         f"Root=none,u{ms}\n"
                         f"Tab=*,o0,p/nowhere/dup.txt\n\n"
                         f"[Prospero][Help]\nVersion=0.1.0\n\n").encode())
            again = ["--compose-again" if a == "--compose" else a for a in guiargs]
            st, more = host.run(again, args.timeout, guicwd, tag="again: ")
            problems += summaryproblems(st, more, "the window again")
            lines += more
        left = host.listdir(host.path("state", "edit"))
        if left:
            problems.append("the editor's files are left: " + ", ".join(left))
        if args.shots:
            for name in ("history", "menu", "editing", "editfailed", "slash", "models",
                         "drafts", "attached", "images", "compacted", "paused", "continue",
                         "restored", "dragrefused", "files"):
                if not os.path.exists(os.path.join(args.shots, f"compose-{name}.png")):
                    problems.append(f"no compose-{name}.png")
    elif args.mode == "remote":
        # Twice: the second finds the Files tabs the first left on r
        status, lines = host.run(guiargs, args.timeout, guicwd, env=far.env())
        problems += summaryproblems(status, lines, "the window")
        with fake_provider.STATE.lock:
            fetched = fake_provider.STATE.includes  # the first run's alone
        status = 0
        if not problems:
            again = ["--remote-again" if a == "--remote" else a for a in guiargs]
            st, more = host.run(again, args.timeout, guicwd, env=far.env(), tag="again: ")
            problems += summaryproblems(st, more, "the window again")
            lines += more
    else:
        env = far.env() if far else None
        if args.mode == "drive" and args.host and not args.fake:
            env = FSSTALL
        if args.builtin and args.host:
            env = {"PROSPERO_BUILTIN_MODEL": args.builtin}
        if args.mode in ("sessions", "thin"):
            env = dict(env or {}, PROSPERO_TEST_SANDBOX="none")  # see its config
        if args.mode == "phones":
            env = {"PROSPERO_TEST_PHONE_PAGE": host.path("page.zip"),
                   "PROSPERO_TEST_PHONE_SEC_MS": "150"}
        if args.mode == "a11y":
            # The accessibility log, which the "logged" checks read, is
            # kept only in a developer build (Debug) or with a trace: a
            # trace, so any build passes, and a failure leaves its calls
            env = dict(env or {}, PROSPERO_AXTRACE=host.path("axtrace.log"))
        memlog = None
        if args.mode in ("memsoak", "bench"):
            memlog = os.environ.get("PROSPERO_MEMLOG") or host.path("memlog.jsonl")
            env = dict(env or {}, PROSPERO_MEMLOG=memlog)
        if args.mode == "memsoak":
            if args.minute_ms:
                env["PROSPERO_TEST_MINUTE_MS"] = str(args.minute_ms)
            if args.rounds:
                guiargs += ["--rounds", str(args.rounds)]
        axdone = threading.Event()
        axthread = None
        if args.mode == "a11y" and sys.platform == "darwin" and isinstance(host, Local):
            axthread = threading.Thread(target=axappwatch,
                                        args=(args, host, axdone, problems))
            axthread.start()
        elif args.mode == "a11y" and os.name == "nt" and isinstance(host, Local):
            axthread = threading.Thread(target=uiaprobewatch,
                                        args=(args, host, axdone, problems))
            axthread.start()
        try:
            status, lines = host.run(guiargs, args.timeout, guicwd, env=env)
        finally:
            axdone.set()
            if axthread:
                axthread.join()
        if args.mode == "a11y" and status == 0:
            # Again with [ui] accessibility = off, without the lint, which
            # turns it on: nothing installed for the OS's tools
            host.write(ini, before + "\n[ui]\naccessibility = off\n")
            off = ["--a11y-off" if a == "--a11y" else a for a in guiargs
                   if a != "--a11y-lint"]
            st, more = host.run(off, args.timeout, guicwd, tag="off: ")
            problems += summaryproblems(st, more, "the window with accessibility off")
            host.write(ini, before)
    dt = time.monotonic() - t0

    if status is None:
        problems.append("the harness did not exit in time")
    elif status != 0:
        problems.append(f"exit status {status}")
    out = "".join(lines)
    if args.mode in ("hosttask", "thin") or (args.mode == "builtin" and far):
        problems += far.close(args.keep)
    if args.mode == "phones":
        problems += phones.finish()
    if ctrwatch:
        problems += ctrwatch.close(state)
    if args.mode == "remote":
        with fake_provider.STATE.lock:
            total = fake_provider.STATE.includes
        if fetched < 2:
            problems.append(f"the URL include was fetched {fetched} times, not again")
        else:
            print(f"the URL include was fetched {fetched} times ({total} in both runs)")
        problems += far.close(args.keep)
    if args.mode in ("memsoak", "bench"):
        path = os.environ.get("PROSPERO_MEMLOG") or host.path("memlog.jsonl")
        print(f"memsoak: the memory log is {path}")
        memsummary(host.read(path) or "")
    if args.mode == "mcp":
        mcpsrv.terminate()
        mcpsrv.wait(5)
        log = [json.loads(l) for l in (host.read(host.path("mcp.log")) or "").splitlines()]
        grants = [m.get("grant_type") for m in log if m.get("_oauth") == "/as/token"]
        if grants != ["authorization_code"]:
            problems.append(f"the token requests: {grants}")
        calls = [m for m in log if m.get("method") == "tools/call"]
        if len(calls) != 1 or not (calls[0]["_http"].get("Authorization") or "").startswith(
                "Bearer at-"):
            problems.append(f"the call, with its token: {calls}")
        else:
            print("mcp: signed in through the stand-in browser, the call sent its token")
        with fake_provider.STATE.lock:
            cg = [e.get("grant_type") for e in fake_provider.STATE.cg["log"]
                  if e.get("_oauth") == "/chatgpt/oauth/token"]
        if cg != ["authorization_code"]:
            problems.append(f"ChatGPT's token requests: {cg}")
        else:
            print("chatgpt: signed in through the stand-in browser")
        with fake_provider.STATE.lock:
            cp = [e.get("_poll") or e.get("_device") for e in fake_provider.STATE.cp["log"]
                  if "_poll" in e or "_device" in e]
            approved = len(fake_provider.STATE.cp["approved"])
        if not cp or cp[0] != "/copilot-gh/login/device/code" or approved != 1:
            problems.append(f"Copilot's device flow: {cp}, {approved} approved")
        else:
            print(f"copilot: signed in by the device flow, polled {len(cp) - 1} times")
    if args.mode in ("drive", "e2e", "settings", "enginestop", "sessions", "plan",
                     "firstrun", "mcp", "hosttask", "changes", "thin", "containers",
                     "terminal", "a11y", "builtin", "plugins", "debug", "chat", "phones"):
        summary = [l for l in lines if "drive:" in l and " checks, " in l]
        if not summary:
            problems.append("no checklist summary")
        else:
            s = summary[-1]
            if " 0 failed" not in s or " 0 stale" not in s:
                problems.append("checklist: " + s.strip())
        if "STALE" in out:
            problems.append("stale frames reported")
    if args.a11y_lint:
        problems += a11ylint(lines)
    if "imgui assertion failed" in out:
        problems.append("an ImGui assertion failed: " +
                        [l for l in lines if "imgui assertion failed" in l][0].strip())
    if args.mode == "plugins":
        got = host.read(host.path("gui-agent.txt"))
        if got != "from the plugin\n":
            problems.append(f"the plugin tool's write for the agent: {got!r}")
    if args.mode == "settings":
        after = host.read(ini) or ""
        # Enter saved "!", and leaving by Tab the rest; what was typed in the
        # field Tab went to, endpoint, was let go by Escape
        if f"prompt = {LONG_PROMPT}! Left by Tab, then.\n" not in after:
            problems.append("the long value was not saved whole with its edit")
        if "[ui]\ntheme = light\n" not in after:
            problems.append("the theme was not saved as light under [ui]")
        # The edits, in order: the long value, the theme, notify, the roots, the
        # deleted endpoint with its comment, the new model, theme, command,
        # remote and endpoints
        want = before.replace(f"prompt = {LONG_PROMPT}\n", f"prompt = {LONG_PROMPT}! Left by Tab, then.\n")
        want = want.replace("temp = ask\n", "temp = ask\nroots = ~/a; ~/b\n")
        want = want.replace(SETTINGS_GONE + "\n", "")
        want += ("\n[ui]\ntheme = light\nnotify = allow\n"
                 "\n[theme gruvbox]\npanel =\n"
                 "\n[model fresh]\nreasoning = reasoning_content\n"
                 "\n[theme mine]\nbase = dark\n"
                 "\n[command rg]\nprogram = rg\n"
                 "\n[remote box]\nssh = me@box.example\npath = ~/bin/prospero\n"
                 "\n[endpoint gpt]\nkind = anthropic\nurl = http://gpt.example/v1\n"
                 "\n[endpoint oa]\nkind = copilot\n"
                 "url = https://api.githubcopilot.com\n")
        if after != want:
            diff = difflib.unified_diff(want.splitlines(), after.splitlines(),
                                        "expected", "saved", lineterm="", n=1)
            problems.append("the configuration is not the edits alone:\n" + "\n".join(diff))
        else:
            print("configuration: the long value, the theme and a color of one cleared, notify, "
                  "the roots, a section deleted and six added, nothing else")
        if host.read(host.path("team.ini")) != "# Shared\n[model shared]\ntemperature = 0.1\n":
            problems.append("the included file changed")
        if args.shots and not args.host:
            for name in ("dark", "gruvbox", "settings-theme", "light", "settings-narrow",
                         "settings-wide", "delete",
                         "settings-narrowest"):
                if not os.path.exists(os.path.join(args.shots, name + ".png")):
                    problems.append(f"no {name}.png")
    if args.mode == "terminal":
        # The shell's HUP trap, as quitting (or the Trash) hung it up, or
        # on Windows, where busybox's sh runs no trap for it, the shell gone
        def hungup(where, trapfile, pidfile):
            if os.name != "nt":
                return os.path.exists(os.path.join(where, trapfile))
            try:
                pid = int(open(os.path.join(where, pidfile)).read())
            except (OSError, ValueError):
                return False
            return not alive(pid)
        # The remote host's shell, through its host, which quitting left
        for where, trapfile, pidfile, what in (
                (work, "hup-trash.txt", "trash.pid", "the Trash"),
                (work, "hup.txt", "shell.pid", "quitting"),
                (far.work, "hup-remote.txt", "remote.pid", "quitting, on the remote,")):
            deadline = time.monotonic() + 5
            while not hungup(where, trapfile, pidfile) and time.monotonic() < deadline:
                time.sleep(0.1)
            if not hungup(where, trapfile, pidfile):
                problems.append(f"{what} did not hang up the terminal's shell")
            else:
                print(f"terminal: {what} hung up the shell")
        # A tab's Kill ended the stray that ignored SIGHUP; its Close
        # left one, ended here, by a pid checked as ours
        def stray(pidfile):
            try:
                found = P.parse(open(os.path.join(work, pidfile)).read())
            except OSError:
                return None
            return found[0] if found else None
        pid = stray("kill.pid")
        deadline = time.monotonic() + 5
        while pid and alive(pid) and time.monotonic() < deadline:
            time.sleep(0.1)
        if not pid:
            problems.append("no kill.pid")
        elif alive(pid):
            problems.append("a tab's Kill left its shell's child running")
        else:
            print("terminal: a tab's Kill ended its shell's child")
        # On Windows closing the pseudoconsole ends its console programs,
        # as closing a console window does: there is no SIGHUP to ignore
        pid = stray("close.pid")
        if not pid:
            problems.append("no close.pid")
        elif os.name == "nt":
            deadline = time.monotonic() + 5
            while alive(pid) and time.monotonic() < deadline:
                time.sleep(0.1)
            if alive(pid) and ours(pid, host.root):
                problems.append("a tab's Close left its console's program running")
                P.signal_ours(pid, P.KILL, lambda q: ours(q, host.root), "stray")
            else:
                print("terminal: a tab's Close ended its console's program")
        elif not alive(pid) or not ours(pid, host.root):
            problems.append("a tab's Close ended a child ignoring SIGHUP")
        else:
            print("terminal: a child ignoring SIGHUP outlived a tab's Close")
            # Its loop's sleep, orphaned by this, ends within its second:
            # waited for, unsignaled, so that nothing of the run is left
            kids = subprocess.run(["pgrep", "-P", str(pid)], capture_output=True,
                                  text=True).stdout.split()
            P.signal_ours(pid, P.KILL, lambda q: ours(q, host.root), "stray")
            deadline = time.monotonic() + 3
            while any(alive(int(k)) for k in kids) and time.monotonic() < deadline:
                time.sleep(0.1)
        problems += far.close(args.keep)
    if args.mode == "terminal" and args.shots and os.name != "nt":  # SDL's alone
        for name in ("terminal", "terminal-small", "terminal-vim", "terminal-big",
                     "terminal-reconnecting",
                     "terminal-ended", "terminal-tabs", "terminal-quit",
                     "terminal-selected", "terminal-paste"):
            if not os.path.exists(os.path.join(args.shots, name + ".png")):
                problems.append(f"no {name}.png")
    if args.mode == "changes" and args.shots:
        for name in ("changes-branch", "changes"):
            if not os.path.exists(os.path.join(args.shots, name + ".png")):
                problems.append(f"no {name}.png")
    if args.mode == "sessions" and args.shots and not args.host:
        for name in ("sessions-tree", "sessions-folded", "sessions-menu", "sessions-group",
                     "sessions-archived", "sessions-picker", "sessions-export",
                     "sessions-forkhere", "sessions-forked", "sessions-delete",
                     "sessions-trashdrag", "sessions-trash", "sessions-trashopen",
                     "sessions-import", "sessions-imported", "sessions-picked",
                     "sessions-newingroup"):
            if not os.path.exists(os.path.join(args.shots, name + ".png")):
                problems.append(f"no {name}.png")
    if args.mode == "enginestop":
        time.sleep(0.5)
        found = P.parse(host.read(host.path("work", "close.pid")))
        pid = found[-1] if found else None
        if pid is None:
            problems.append("no close.pid")
        elif host.alive(pid):
            problems.append(f"the command (pid {pid}) outlived its engine")
        else:
            print(f"close: pid {pid} gone with the engine")
    if args.mode in ("drive", "e2e") and not args.fake:
        after = host.read(ini) or ""
        if args.mode == "drive" and not args.host:
            # What Open in editor's editor added, at the end
            if CONFIG_EDITED not in after:
                problems.append("the editor's model is not in the configuration")
            after = after.replace(CONFIG_EDITED, "", 1)
        diff = list(difflib.unified_diff(before.splitlines(), after.splitlines(),
                                         lineterm="", n=0))
        body = [l for l in diff if l[:1] in "+-" and l[:3] not in ("+++", "---")]
        added = [l for l in body if l.startswith("+")]
        if len(added) != 1 or len(body) > 2:
            problems.append(f"the configuration diff is not one line: {body}")
        else:
            print("configuration diff: " + " | ".join(body))
        # Gone: the cancelled command, the one quitting stopped, and the
        # job killed from its panel
        time.sleep(0.5)
        names = ("cancel", "close") + (("job",) if args.mode == "drive" else ())
        for name in names:
            found = P.parse(host.read(host.path("work", f"{name}.pid")))
            pid = found[-1] if found else None
            if pid is None:
                problems.append(f"no {name}.pid")
            elif host.alive(pid):
                problems.append(f"the {name} command (pid {pid}) is still running")
            else:
                print(f"{name}: pid {pid} gone")
    if holder:
        # Its input ends, so it stops
        holder.stdin.close()
        try:
            holder.wait(timeout=10)
        except subprocess.TimeoutExpired:
            holder.kill()
    if isinstance(host, Local):
        # A desktop helper's reaper (the sessions mode's subagent) goes
        # a few seconds after the engine that started it
        deadline = time.monotonic() + 5
        while strays(host.root) and time.monotonic() < deadline:
            time.sleep(0.25)
    left = host.strays()
    if left:
        problems.append("processes left: " + "; ".join(left))

    srv.shutdown()
    host.close(args.keep)
    closed.append(True)
    if problems:
        for msg in problems:
            print("FAIL: " + msg)
        return 1
    where = f" on {args.host}" if args.host else ""
    print(f"ok: {args.mode}{' (subprocess)' if args.subprocess else ''}{where} in {dt:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
