#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Engine hosts and remote clients: prospero serve, attach and connect.

Each scenario runs the real binary against tests/fake_provider.py in a
fresh state directory, speaking frames (src/frame.cpp) to "prospero
attach" through a client written here, or protocol v0 lines to "prospero
connect", and checks what arrives: every durable record of a session
once and in order (the same bytes as its log), and the deltas of a
response exactly once even when the stream breaks in the middle.

  uv run tests/remote.py --prospero build/prospero [NAME ...]
  uv run tests/remote.py --prospero build/prospero --ssh HOST \\
      --remote-prospero /tmp/prospero-remote/build/prospero

With --ssh the ssh scenarios run too: "prospero connect --ssh HOST" against
the harness already built on that host, which reaches the fake provider
through a reverse tunnel. Its ssh is a wrapper that records its pid, so
that a scenario can kill it in the middle of a stream. A host that cannot
forward a port back, like skeeto/sshd on XP, takes --no-tunnel (the
provider then listens on this machine's LAN address), and --shell for
its scripts:

  uv run tests/remote.py --prospero build/prospero --ssh XPHOST \\
      --no-tunnel --shell "sh -s" --remote-prospero C:/.../prospero.exe \\
      --remote-root C:/DOCUME~1/USER/LOCALS~1/Temp/prospero-remote \\
      ssh_reconnect ssh_offline
"""

import argparse
import base64
import hashlib
import http.client
import json
import os
import platform
import random
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import traceback
import urllib.request
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_phone  # noqa: E402
import fake_provider  # noqa: E402
import pids as P  # noqa: E402
from fake_provider import S, chunk, finish  # noqa: E402


# Scenarios of the fake provider for these tests

def sc_remote_slow(model, n, req):
    """A long answer in many small pieces, over about 4 s."""
    yield S.head()
    for i in range(40):
        yield S.data(chunk(model, {"content": f"w{i} "}))
        yield S.sleep(0.1)
    yield from finish(model)


def sc_remote_tool(model, n, req):
    """A command, then a slow answer: several durable records."""
    if n == 0:
        yield from fake_provider.tool(model, n, "shell", {"command": "echo hi"})
    else:
        yield from sc_remote_slow(model, n, req)


def sc_remote_big(model, n, req):
    """A command, then a long answer in 2 kB pieces, over about 3 s: far
    more than a small queue holds."""
    if n == 0:
        yield from fake_provider.tool(model, n, "shell", {"command": "echo hi"})
        return
    yield S.head()
    for i in range(300):
        words = " ".join(hashlib.sha256(f"{i}.{k}".encode()).hexdigest() for k in range(30))
        yield S.data(chunk(model, {"content": f"<{i}> {words}\n"}))
        if i % 10 == 0:
            yield S.sleep(0.1)
    yield from finish(model)


def sc_remote_flood(model, n, req):
    """An answer of 24 MB in 64 kB pieces, as fast as they go: a stream
    that fills any client's queue that takes it slowly."""
    yield S.head()
    for i in range(384):
        words = " ".join(hashlib.sha256(f"{i}.{k}".encode()).hexdigest() for k in range(1000))
        yield S.data(chunk(model, {"content": f"<{i}> {words}\n"}))
    yield from finish(model)


def sc_remote_search(model, n, req):
    """A web search, then what it found."""
    if n == 0:
        yield from fake_provider.tool(model, n, "web_search", {"query": "widgets"})
    else:
        yield from fake_provider.answer(model, "Heard: " + " | ".join(
            fake_provider.tool_results(req)))


FETCHURL = "https://docs.example.com/relayed/page"


def sc_remote_fetch(model, n, req):
    """A web page read, then what it said."""
    if n == 0:
        yield from fake_provider.tool(model, n, "web_fetch", {"url": FETCHURL})
    else:
        yield from fake_provider.answer(model, "Heard: " + " | ".join(
            fake_provider.tool_results(req)))


def sc_remote_skill(model, n, req):
    """The skill notes, then its ref.txt read from where it was copied,
    then what both said; a prompt that invokes a skill, just answered."""
    u = fake_provider.last_user_text(req) or ""
    k = fake_provider.since_user(req)
    if u.startswith("<skill"):
        yield from fake_provider.answer(model, "Invoked.")
    elif k == 0:
        yield from fake_provider.tool(model, n, "skill", {"name": "notes", "args": "the args"})
    elif k == 1:
        base = ""
        for line in fake_provider.tool_results(req)[0].split("\n"):
            if line.startswith("Base directory for this skill: "):
                base = line.split(": ", 1)[1]
        yield from fake_provider.tool(model, n, "read", {"path": base + "/ref.txt"})
    else:
        yield from fake_provider.answer(model, "Heard: " + " | ".join(
            fake_provider.tool_results(req)))


fake_provider.SCENARIOS["remote_skill"] = sc_remote_skill
fake_provider.SCENARIOS["remote_slow"] = sc_remote_slow
fake_provider.SCENARIOS["remote_search"] = sc_remote_search
fake_provider.SCENARIOS["remote_fetch"] = sc_remote_fetch
fake_provider.SCENARIOS["remote_tool"] = sc_remote_tool
fake_provider.SCENARIOS["relay_inline"] = fake_provider.sc_an_plain
fake_provider.SCENARIOS["remote_big"] = sc_remote_big
fake_provider.SCENARIOS["remote_flood"] = sc_remote_flood
fake_provider.SCENARIOS["remote_an"] = fake_provider.sc_an_plain


# Frames

REGULAR, ACK, DISCONNECT, REPLAY, KEEPALIVE = 1, 3, 5, 6, 9
HEAD = struct.Struct(">BIII")


class Failure(Exception):
    pass


class Link:
    """The client's side of a link, as frame.cpp's: it outlives streams."""

    def __init__(self):
        self.token = random.getrandbits(64) | 1
        self.nextid = 1
        self.kept = []       # [(id, payload)] not yet acknowledged
        self.recvd = 0
        self.peer = None
        self.dups = 0        # regular frames received twice
        self.events = []     # "ready", "lost", "fresh"

    def frame(self, typ, fid, payload=b""):
        return HEAD.pack(typ, fid & 0xffffffff, self.recvd & 0xffffffff,
                         len(payload)) + payload

    def replay(self):
        first = self.kept[0][0] if self.kept else self.nextid
        return self.frame(REPLAY, first, struct.pack(">Q", self.token))

    def trim(self, ack):
        self.kept = [(i, p) for i, p in self.kept if i > ack]


class Stream:
    """One stream of a link: attach's standard I/O."""

    def __init__(self, link, argv, env=None):
        self.link = link
        self.p = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, env=env)
        # Lock order: wlock, then lock. A regular frame is numbered and
        # written under wlock, so frames go out in the order of their
        # numbers: the host breaks a stream whose frame skips ahead
        # (frame.cpp), as two threads' commands once did.
        self.lock = threading.Lock()
        self.cond = threading.Condition(self.lock)
        self.ready = False   # the replay request came: frames may follow
        self.sending = False # the kept frames went again: commands may follow
        self.bye = False
        self.closed = False
        self.records = []    # parsed records, in order
        self.lines = []      # their raw lines
        self.unacked = 0
        self.wlock = threading.Lock()
        self.send(link.replay())
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()
        self.keeper = threading.Thread(target=self.keepalive, daemon=True)
        self.keeper.start()

    def send(self, data):
        with self.wlock:
            self.write(data)

    def write(self, data):
        """Write under wlock."""
        try:
            self.p.stdin.write(data)
            self.p.stdin.flush()
        except (BrokenPipeError, OSError, ValueError):
            pass

    def resend(self):
        """Every frame kept, again, ahead of any command's."""
        with self.wlock:
            with self.lock:
                link = self.link
                out = b"".join(link.frame(REGULAR, i, p) for i, p in link.kept)
                self.sending = True
            self.write(out)

    def keepalive(self):
        while True:
            time.sleep(2)
            with self.lock:
                if self.closed:
                    return
                data = self.link.frame(ACK, 0)
                self.unacked = 0
            self.send(data)

    def read(self):
        f = self.p.stdout
        while True:
            head = f.read(13)
            if len(head) < 13:
                break
            typ, fid, ack, n = HEAD.unpack(head)
            payload = f.read(n)
            if len(payload) < n:
                break
            with self.lock:
                self.take(typ, fid, ack, payload)
                self.cond.notify_all()
        with self.lock:
            self.closed = True
            self.cond.notify_all()

    def take(self, typ, fid, ack, payload):
        link = self.link
        if typ == REPLAY:
            token = struct.unpack(">Q", payload)[0]
            if link.peer is None or token != link.peer:
                link.events.append("fresh" if link.peer is not None else "ready")
                link.recvd = fid - 1
            else:
                link.trim(ack)
                if fid > link.recvd + 1:
                    link.events.append("lost")
                    link.recvd = fid - 1
                else:
                    link.events.append("ready")
            link.peer = token
            self.ready = True
            threading.Thread(target=self.resend, daemon=True).start()
            return
        if not self.ready:
            raise Failure("a frame before the replay request")
        link.trim(ack)
        if typ == REGULAR:
            if fid <= link.recvd:
                link.dups += 1
                return
            if fid != link.recvd + 1:
                raise Failure(f"frame {fid} after {link.recvd}")
            link.recvd = fid
            line = payload.decode("utf-8", "replace")
            self.lines.append(line)
            try:
                self.records.append(json.loads(line))
            except ValueError:
                self.records.append({"ev": "?", "raw": line})
            self.unacked += 1
            if self.unacked >= 20:
                self.unacked = 0
                threading.Thread(target=self.send, args=(link.frame(ACK, 0),),
                                 daemon=True).start()
        elif typ == DISCONNECT:
            self.bye = True

    def command(self, obj):
        data = (json.dumps(obj) + "\n").encode()
        with self.wlock:
            with self.lock:
                fid = self.link.nextid
                self.link.nextid += 1
                self.link.kept.append((fid, data))
                frame = self.link.frame(REGULAR, fid, data) if self.sending else None
            if frame:
                self.write(frame)

    def wait(self, pred, timeout=20, what="a record"):
        deadline = time.monotonic() + timeout
        with self.cond:
            while True:
                for r in self.records:
                    if pred(r):
                        return r
                left = deadline - time.monotonic()
                if left <= 0 or self.closed:
                    names = [r.get("ev") for r in self.records][-12:]
                    why = "timeout"
                    if self.closed:
                        # attach closes its output a moment before it
                        # exits: wait for its status and its last words
                        try:
                            self.p.wait(2)
                        except subprocess.TimeoutExpired:
                            pass
                        why = f"closed, exit {self.p.poll()}, bye {int(self.bye)}"
                    raise Failure(f"no {what} ({why}); "
                                  f"last: {names}; stderr: {self.stderr()[:400]!r}")
                self.cond.wait(min(left, 0.5))

    def stderr(self):
        if self.p.poll() is None:
            return ""
        try:
            return self.p.stderr.read().decode("utf-8", "replace")
        except (OSError, ValueError):
            return ""

    def kill(self):
        with self.lock:
            self.closed = True
        try:
            self.p.kill()
        except OSError:
            pass
        self.p.wait()

    def disconnect(self):
        """Leave for good, then end the stream."""
        self.send(self.link.frame(DISCONNECT, 0))
        try:
            self.p.stdin.close()
        except OSError:
            pass
        try:
            self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.kill()
            raise Failure("attach did not exit after a disconnect")
        with self.lock:
            self.closed = True

    def close(self):
        try:
            self.p.stdin.close()
        except OSError:
            pass
        try:
            return self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.kill()
            return None


class Client:
    """A link and its streams, through "prospero attach"."""

    def __init__(self, t):
        self.t = t
        self.link = Link()
        self.stream = None
        self.records = []
        self.lines = []
        self.lock = threading.Lock()  # of nextcmd: a test's threads may each call
        self.nextcmd = 0

    def attach(self, reconnect=False, extra=(), env=None):
        if self.stream:
            self.records += self.stream.records
            self.lines += self.stream.lines
        argv = [self.t.prospero, "attach", "--state", self.t.state, "-c", self.t.config]
        if reconnect:
            argv.append("--reconnect")
        self.stream = Stream(self.link, argv + list(extra), env=env or self.t.env)
        return self.stream

    def all(self):
        return self.records + (self.stream.records if self.stream else [])

    def alllines(self):
        return self.lines + (self.stream.lines if self.stream else [])

    def call(self, cmd, timeout=20, **fields):
        i = self.send(cmd, **fields)
        return self.stream.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i,
                                timeout, f"reply to {cmd}")

    def send(self, cmd, **fields):
        """A command, its reply not waited for: returns its id."""
        with self.lock:
            self.nextcmd += 1
            i = self.nextcmd
        obj = {"cmd": cmd, "id": i}
        obj.update(fields)
        self.stream.command(obj)
        return i


# Scenarios

class T:
    def __init__(self, args, name):
        self.prospero = os.path.abspath(args.prospero)
        self.args = args
        self.name = name
        self.nonce = f"{random.randrange(1 << 32):08x}"
        # A short name, so that a host's socket fits a socket address
        # (about 100 bytes) without a link in /tmp (os_endpoint)
        self.root = tempfile.mkdtemp(prefix="prem-")
        self.state = os.path.join(self.root, "state")
        self.work = os.path.join(self.root, "work")
        self.config = os.path.join(self.root, "prospero.ini")
        os.makedirs(self.work)
        # The system's temporary directory, the scenario's own, for the
        # sessions' scratch directories
        tmp = os.path.join(self.root, "tmp")
        os.makedirs(tmp)
        self.env = dict(os.environ)
        self.env.update({"TMP": tmp, "TEMP": tmp} if os.name == "nt" else {"TMPDIR": tmp})
        self.procs = []
        self.url = args.url
        self.write_config(args.url)

    def write_config(self, url, extra=""):
        with open(self.config, "w", newline="") as f:
            f.write(f"endpoint = fake\nmodel = fake:remote_slow:{self.nonce}\n"
                    f"[endpoint fake]\nurl = {url}/\nfirst_byte_timeout = 5\n"
                    f"idle_timeout = 5\nprogress_timeout = 10\nconnect_timeout = 2\n"
                    + extra)

    def model(self, scenario):
        """The scenario's model, listed with the one for its subagents
        (NAME_b), as a server lists the models it has: a subagent's model
        must be among them."""
        name = f"fake:{scenario}:{self.nonce}"
        with fake_provider.STATE.lock:
            for m in (name, f"fake:{scenario}_b:{self.nonce}"):
                fake_provider.STATE.models.setdefault(m, {})
        return name

    def check(self, cond, msg):
        if not cond:
            raise Failure(msg)

    def hostpids(self):
        out = subprocess.run([self.prospero, "hosts", "--state", self.state],
                             capture_output=True, text=True).stdout
        return [json.loads(x)["pid"] for x in out.splitlines() if x.strip()]

    def ownhost(self, pid):
        """Whether pid is a host of this scenario's own state directory,
        a fresh temporary one: its command line names it."""
        cmd, state = P.command(pid), os.path.realpath(self.state)
        if os.name == "nt":  # either slash, any case
            cmd, state = (x.replace("\\", "/").lower() for x in (cmd, state))
        return P.mine(pid) and " serve " in cmd and state in cmd

    def cleanup(self):
        if os.environ.get("RELAYDEBUG"):
            for root, _, files in os.walk(self.state):
                for f in files:
                    if f.endswith(".log"):
                        print(open(os.path.join(root, f), errors="replace").read()[-3000:])
        for pid in self.hostpids():
            try:
                signal_ours(pid, P.KILL, self.ownhost, "host")
            except (Failure, OSError) as e:
                print(f"     cleanup: {e}", flush=True)
        for p in self.procs:
            try:
                p.kill()
            except OSError:
                pass
        shutil.rmtree(self.root, ignore_errors=True)
        # Windows removes no file a process has open, nor a program that
        # runs, and a host killed or quit may take a moment to let go
        deadline = time.monotonic() + 15
        while os.path.exists(self.root) and time.monotonic() < deadline:
            time.sleep(0.2)
            shutil.rmtree(self.root, ignore_errors=True)

    def log(self, sid):
        path = os.path.join(self.state, "sessions", sid, "events.jsonl")
        with open(path, encoding="utf-8") as f:
            return f.read().splitlines(keepends=True)


def durable(lines, sid):
    """The durable records of a session among lines, in order."""
    out = []
    for ln in lines:
        try:
            r = json.loads(ln)
        except ValueError:
            continue
        if r.get("sid") == sid and "seq" in r:
            out.append(ln)
    return out


# The last line of a subagent's call: how long it worked.
WORKED = re.compile(r"\n\n\[The subagent worked for [0-9][0-9. a-z]*\."
                    r"( Its context peaked at [^]\n]* requests?\.)?\]\Z")


def report(text):
    """A subagent's call's text without its last line, how long the
    subagent worked, or None if that line is missing."""
    m = WORKED.search(text)
    return text[:m.start()] if m else None


def checklog(t, lines, sid, what):
    """Every durable record of the session once, in order, as logged."""
    got = durable(lines, sid)
    want = t.log(sid)
    seqs = [json.loads(x)["seq"] for x in got]
    t.check(seqs == list(range(1, len(seqs) + 1)),
            f"{what}: seqs not 1..N once each: {seqs}")
    t.check(got == want, f"{what}: {len(got)} records differ from the log's {len(want)}")


def deltatext(records, sid):
    """The text deltas of a session's last attempt, joined."""
    out = []
    for r in records:
        if r.get("sid") != sid:
            continue
        if r.get("ev") == "attempt":
            out = []
        elif r.get("ev") == "delta" and r.get("kind") == "text":
            out.append(r.get("text", ""))
    return "".join(out)


def finaltext(records, sid):
    for r in reversed(records):
        if r.get("sid") == sid and r.get("ev") == "assistant":
            return "".join(b.get("text", "") for b in r.get("blocks", [])
                           if b.get("t") == "text")
    return None


SCENARIOS = {}


def scenario(fn):
    SCENARIOS[fn.__name__] = fn
    return fn


def grandchild(pid, root):
    """Whether root is the parent of pid's parent: an ssh that prospero
    connect (root, a process of ours) started under its reaper. Windows
    has no reaper there: its parent, then."""
    try:
        if os.name == "nt":
            return P.descends(pid, root, 1)
        return P.parent(pid) != root and P.descends(pid, root, 2)
    except P.Refused:
        return False


def signal_ours(pid, sig, owned, what):
    """Signal a pid that came back from output or a file rather than from
    a spawn of our own: only a plain integer above 1 that owned(pid)
    confirms, right before the signal, to be a process of ours."""
    try:
        P.signal_ours(pid, sig, owned, what)
    except P.Refused as e:
        raise Failure(str(e))


def gone(pid, within=10.0):
    try:
        P.checked(pid, "pid to watch")
    except P.Refused as e:
        raise Failure(str(e))
    deadline = time.monotonic() + within
    while time.monotonic() < deadline:
        if not P.alive(pid):  # a zombie counts as gone
            return True
        time.sleep(0.1)
    return False


@scenario
def no_host(t):
    """attach --reconnect with no host: status 90 at once, nothing started."""
    t0 = time.monotonic()
    p = subprocess.run([t.prospero, "attach", "--reconnect", "--state", t.state],
                       capture_output=True, text=True, timeout=10)
    t.check(p.returncode == 90, f"exit {p.returncode}: {p.stderr}")
    t.check("no host" in p.stderr, f"stderr: {p.stderr!r}")
    t.check(time.monotonic() - t0 < 2, "at once")
    t.check(not t.hostpids(), "no host started")


def tmplinks(target):
    """This user's links in /tmp that the harness names, leading to target."""
    out = []
    for name in os.listdir("/tmp"):
        path = os.path.join("/tmp", name)
        if name.startswith(f"prospero-{os.geteuid()}-") and os.path.islink(path) and \
                os.readlink(path) == target:
            out.append(path)
    return out


@scenario
def stale_links(t):
    """A state directory too deep for a socket address is reached through
    a link in /tmp (os_endpoint), which a client makes as well as a host,
    and which outlives the directory when a host was killed, or never
    ran. The next host to start removes this user's links that lead
    nowhere, and only those."""
    if os.name == "nt":
        return "skip"  # pipe names, no links
    short = t.state
    deep = os.path.join(t.root, "deep-" + "x" * 100)
    t.state = os.path.join(deep, "state")
    run = os.path.join(os.path.realpath(t.root), os.path.basename(deep), "state", "run")

    # A client alone makes one, then a host killed leaves it
    p = subprocess.run([t.prospero, "attach", "--reconnect", "--state", t.state],
                       capture_output=True, text=True, timeout=10)
    t.check(p.returncode == 90, f"attach --reconnect: exit {p.returncode}: {p.stderr}")
    links = tmplinks(run)
    t.check(len(links) == 1, f"a client's link to {run}: {links}")
    c = Client(t)
    s = c.attach()
    c.call("hello")
    pids = t.hostpids()
    t.check(len(pids) == 1, f"one host: {pids}")
    t.check(tmplinks(run) == links, f"the host's link is the client's: {tmplinks(run)}")
    signal_ours(pids[0], P.KILL, t.ownhost, "host")
    t.check(gone(pids[0]), "the host was killed")
    s.kill()
    link = links[0]
    t.check(os.path.exists(link), "the link leads to the run directory")
    shutil.rmtree(deep)  # now it leads nowhere

    # Others: one that leads nowhere, one that leads somewhere, and one
    # leading nowhere by a name not the harness's
    def name(tail=""):
        return f"/tmp/prospero-{os.geteuid()}-{random.randrange(1 << 64):016x}{tail}"
    dead, live, other = name(), name(), name("x")
    planted = [link, dead, live, other]  # all removed after, whatever happens
    try:
        os.symlink(os.path.join(t.root, "gone", "run"), dead)
        os.symlink(t.root, live)
        os.symlink(os.path.join(t.root, "gone", "run"), other)
        t.state = short
        c = Client(t)
        s = c.attach()
        c.call("hello")
        t.check(not os.path.lexists(link), f"the host's dead link stays: {link}")
        t.check(not os.path.lexists(dead), "the other dead link stays")
        t.check(os.path.islink(live), "a live link was removed")
        t.check(os.path.islink(other), "a link by another name was removed")
        c.call("quit")
        s.close()
    finally:
        for path in planted:
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


@scenario
def attach_reconnect(t):
    """A host started by attach; the attach killed mid-stream; attach
    --reconnect: nothing lost, nothing twice, deltas included."""
    c = Client(t)
    s = c.attach()
    hello = c.call("hello", proto=0)
    t.check(hello.get("ok") == 1, f"hello: {hello}")
    h = s.wait(lambda r: r.get("ev") == "hello", what="hello")
    t.check(h.get("proto") == 0 and "host" in h.get("caps", []), f"hello: {h}")
    t.check({"list", "open", "file", "draft"} <= set(h.get("cmds", [])) and
            "subagents" in h.get("caps", []), f"hello names its commands: {h}")
    # and whether it has pseudoconsoles, for Terminal tabs (XP has none)
    t.check(h.get("pty") == 1, f"hello's pty: {h}")
    pids = t.hostpids()
    t.check(len(pids) == 1, f"one host registered: {pids}")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "delta" and "w5 " in r.get("text", ""),
           what="some deltas")
    s.kill()                     # mid-stream
    time.sleep(0.5)              # the turn goes on without a client
    s = c.attach(reconnect=True)
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
           timeout=30, what="turn.end")
    t.check(c.link.events[:1] == ["ready"] and c.link.events[1:] == ["ready"],
            f"link events {c.link.events}")
    t.check(c.link.dups == 0, f"{c.link.dups} frames came twice")
    checklog(t, c.alllines(), sid, "records")
    want = finaltext(c.all(), sid)
    t.check(want and deltatext(c.all(), sid) == want,
            f"deltas {deltatext(c.all(), sid)!r} != text {want!r}")

    # Quit: the host stops, attach exits, the registration goes
    q = c.call("quit")
    t.check(q.get("ok") == 1, f"quit: {q}")
    rc = s.close()
    t.check(rc == 0, f"attach exit {rc}")
    t.check(gone(pids[0]), "the host exited")
    t.check(not os.listdir(os.path.join(t.state, "hosts")), "registration removed")


@scenario
def unattended_turn(t):
    """A turn that ends while no client is there: a new client opens the
    session from 0 and gets it all from the log, through turn.end."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="go", model=t.model("remote_tool"))
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "tool.end", what="the tool")
    s.disconnect()
    time.sleep(6)
    d = Client(t)
    s2 = d.attach(reconnect=True)
    d.call("hello")
    o = d.call("open", sid=sid, **{"from": 0})
    t.check(o.get("ok") == 1, f"open: {o}")
    end = s2.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                  what="turn.end")
    t.check(end.get("why") == "done", f"turn.end {end}")
    time.sleep(0.5)
    checklog(t, d.alllines(), sid, "replayed")
    # From a later seq: only what follows
    e = Client(t)
    s3 = e.attach(reconnect=True)
    e.call("open", sid=sid, **{"from": 5})
    s3.wait(lambda r: r.get("ev") == "turn.end", what="turn.end")
    time.sleep(0.3)
    seqs = [x["seq"] for x in s3.records if x.get("sid") == sid and "seq" in x]
    t.check(seqs and seqs[0] == 6 and seqs == list(range(6, 6 + len(seqs))),
            f"from 5: {seqs}")
    for x in (s2, s3):
        x.disconnect()


@scenario
def two_clients(t):
    """Two clients at once, each getting what it asked for under its own
    ids; one closing leaves the session to the other."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    r = a.call("new", cwd=t.work, prompt="go", attended=1)
    sid = r["sid"]
    sa.wait(lambda r: r.get("ev") == "delta", what="a delta")
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")                               # id 1, as A's hello was
    lst = b.call("list")
    t.check(lst.get("ok") == 1, f"list: {lst}")
    t.check(any(r.get("ev") == "sessions" for r in sb.records), "B got the list")
    t.check(not any(r.get("ev") == "sessions" for r in sa.records),
            "A did not get B's list")
    o = b.call("open", sid=sid, **{"from": 0})
    t.check(o.get("ok") == 1, f"open: {o}")
    for s in (sa, sb):
        s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
               timeout=30, what="turn.end")
    time.sleep(0.3)
    checklog(t, a.alllines(), sid, "A")
    checklog(t, b.alllines(), sid, "B")
    # B sees what A asks for, but not A's replies
    n = len(sb.records)
    p = a.call("prompt", sid=sid, text="again")
    t.check(p.get("ok") == 1, f"prompt: {p}")
    sb.wait(lambda r: r.get("ev") == "user" and r.get("text") == "again", what="A's prompt")
    t.check(not any(r.get("ev") == "reply" and r.get("id") == p["id"] and r is not p
                    for r in sb.records[n:]), "B got A's reply")
    cl = b.call("close", sid=sid)
    t.check(cl.get("ok") == 1, f"close: {cl}")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("turn") == 2, timeout=30,
            what="A's second turn")
    # B's close neither stopped the session nor brought B more of it
    later = [r for r in sb.records if r.get("sid") == sid and r.get("turn") == 2
             and r.get("ev") == "turn.end"]
    t.check(not later, "B, closed, still got the session's records")
    for s in (sa, sb):
        s.disconnect()


@scenario
def wake_unattended(t):
    """A session that another's message wakes: a client that has it open
    hears of it, and once that one has left, the other, which shows it as
    it was listed, is told to list as its turn begins, and as it ends."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("msg_read"), attended=1)["sid"]
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")

    def woken(turn):
        """How often B is told to list, over that turn of the session."""
        n = len(sb.records)
        by = b.call("new", cwd=t.work, model=t.model("msg_send"), attended=1,
                    prompt=f"send to: {sid}")["sid"]
        sb.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == by, what="its sender's end")
        deadline = time.monotonic() + 15
        while len([x for x in t.log(sid) if json.loads(x).get("ev") == "turn.end"]) < turn:
            t.check(time.monotonic() < deadline, f"no turn {turn}")
            time.sleep(0.1)
        time.sleep(0.5)
        return len([r for r in sb.records[n:] if r.get("ev") == "relist"])

    n = woken(1)
    t.check(n == 0, f"told {n} times, though A has it open")
    t.check(any(r.get("ev") == "turn.end" and r.get("sid") == sid for r in sa.records),
            "A heard of it")
    sa.disconnect()
    n = woken(2)
    t.check(n == 2, f"told {n} times, A gone")
    sb.disconnect()


@scenario
def wake_opened(t):
    """A session at work that none had open as its turn began, but one
    client since: another, which was told to list it then, is told again as
    that turn ends, else it would show it at work for good."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("stop_queue"), attended=1)["sid"]
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    sa.disconnect()
    by = b.call("new", cwd=t.work, model=t.model("msg_send"), attended=1,
                prompt=f"send to: {sid}")["sid"]
    sb.wait(lambda r: r.get("ev") == "relist", what="its turn's beginning")
    sb.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == by, what="its sender's end")
    sa = a.attach(reconnect=True)
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    n = len(sb.records)
    t.check(a.call("cancel", sid=sid).get("ok") == 1, "stopped")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    deadline = time.monotonic() + 5
    while not any(r.get("ev") == "relist" for r in sb.records[n:]):
        t.check(time.monotonic() < deadline, "never told")
        time.sleep(0.1)
    for s in (sa, sb):
        s.disconnect()


ATWORK = "discover", "waiting", "streaming", "tool"


class Lister:
    """A client that lists the sessions whenever it is told to, as the
    window does, for what it shows of those it doesn't have open."""

    def __init__(self, c):
        self.c = c
        self.over = False
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        at = 0
        while not self.over:
            new = self.c.stream.records[at:]
            at += len(new)
            if any(r.get("ev") == "relist" for r in new):
                self.c.send("list")
            time.sleep(0.01)

    def shows(self, sid):
        """A session's state, and how many jobs it runs."""
        for r in reversed(self.c.stream.records):
            if r.get("ev") == "sessions":
                return [(e["state"], e.get("jobs", 0)) for e in r["list"] if e["sid"] == sid]

    def comes(self, t, sid, what, *states, jobs=0):
        """Wait until it shows a session so, and goes on doing so (jobs
        None: with any)."""
        deadline = time.monotonic() + 5
        since = None
        while not since or time.monotonic() < since + 0.7:
            t.check(time.monotonic() < deadline, f"{what}: shown as {self.shows(sid)}")
            time.sleep(0.05)
            now = self.shows(sid)
            ok = now and now[0][0] in states and jobs in (None, now[0][1])
            since = (since or time.monotonic()) if ok else None


def sc_wake_chain(model, n, req):
    """Two answers that take a while, then others at once."""
    if n < 2:
        yield S.head()
        for i in range(15):
            yield S.data(chunk(model, {"content": f"slow{i} "}))
            yield S.sleep(0.1)
        yield from finish(model)
    else:
        yield from fake_provider.answer(model, f"Answer number {n}.")


def sc_wake_job(model, n, req):
    """A command in the background, at work until the test says so, then
    an answer that takes a while once told of its end."""
    if n == 0:
        yield from fake_provider.tool(model, n, "shell", {
            "command": "while [ ! -e go.flag ]; do sleep 0.1; done",
            "background": True, "description": "Wait"})
    elif n == 1:
        yield from fake_provider.answer(model, "It waits.")
    else:
        yield from sc_wake_chain(model, 0, req)


def sc_wake_busy(model, n, req):
    """A command in the background and one that it waits for, both at work
    until the test says so."""
    if n < 2:
        yield from fake_provider.tool(model, n, "shell", {
            "command": f"while [ ! -e {['go', 'on'][n]}.flag ]; do sleep 0.1; done",
            "background": n == 0, "description": "Wait"})
    else:
        yield from fake_provider.answer(model, "Both are done.")


fake_provider.SCENARIOS["wake_chain"] = sc_wake_chain
fake_provider.SCENARIOS["wake_job"] = sc_wake_job
fake_provider.SCENARIOS["wake_busy"] = sc_wake_busy


def woken(t, script):
    """A session of one client's that has left, which a message from
    another client's wakes: the first, the other as a Lister, and it."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model(script), attended=1)["sid"]
    b = Client(t)
    b.attach(reconnect=True)
    b.call("hello")
    sa.disconnect()
    shown = Lister(b)
    b.call("new", cwd=t.work, model=t.model("msg_send"), attended=1, prompt=f"send to: {sid}")
    return a, shown, sid


@scenario
def wake_chain(t):
    """As wake_opened, but the one that opened it has a prompt wait, so
    that another turn follows at once: the other client, told as the first
    ends, finds it at work, and is told as the next one ends too."""
    a, shown, sid = woken(t, "wake_chain")
    shown.comes(t, sid, "as it woke", *ATWORK)
    sa = a.attach(reconnect=True)
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    t.check(a.call("prompt", sid=sid, text="and then this").get("ok") == 1, "queued")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("resume"),
            what="its first turn's end")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("turn") == 2,
            what="its second turn's end")
    shown.comes(t, sid, "at rest", "idle")
    shown.over = True
    for s in (sa, shown.c.stream):
        s.disconnect()


@scenario
def wake_job(t):
    """A session that none had open as it was woken has a command in the
    background, and a client opens it: another, which lists the command,
    is told as that ends, and as the turn does that its end begins."""
    a, shown, sid = woken(t, "wake_job")
    shown.comes(t, sid, "with its job", "idle", jobs=1)
    sa = a.attach(reconnect=True)
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("turn") == 2,
            what="the end of the turn that the command's end begins")
    shown.comes(t, sid, "at rest", "idle")
    shown.over = True
    for s in (sa, shown.c.stream):
        s.disconnect()


@scenario
def wake_busy(t):
    """The same, but the command ends while the turn that began it is
    still at work: the other client is told then, and as the turn ends."""
    a, shown, sid = woken(t, "wake_busy")
    shown.comes(t, sid, "as it woke", *ATWORK, jobs=None)
    sa = a.attach(reconnect=True)
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    sa.wait(lambda r: r.get("ev") == "tool.start" and r.get("sid") == sid and
            "on.flag" in json.dumps(r), what="the command it waits for")
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    shown.comes(t, sid, "at work", "tool")
    with open(os.path.join(t.work, "on.flag"), "w"):
        pass
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    shown.comes(t, sid, "at rest", "idle")
    shown.over = True
    for s in (sa, shown.c.stream):
        s.disconnect()


@scenario
def left_busy(t):
    """A session that its only client leaves while it is at work: another,
    which listed it at rest, is told to list it then, and as its command
    in the background ends, and its turn."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("wake_busy"), attended=1)["sid"]
    b = Client(t)
    b.attach(reconnect=True)
    b.call("hello")
    shown = Lister(b)
    b.call("list")
    shown.comes(t, sid, "before", "idle")
    t.check(a.call("prompt", sid=sid, text="go").get("ok") == 1, "prompted")
    sa.wait(lambda r: r.get("ev") == "tool.start" and r.get("sid") == sid and
            "on.flag" in json.dumps(r), what="the command it waits for")
    sa.disconnect()
    shown.comes(t, sid, "left", "tool", jobs=1)
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    shown.comes(t, sid, "without its job", "tool")
    with open(os.path.join(t.work, "on.flag"), "w"):
        pass
    shown.comes(t, sid, "at rest", "idle")
    shown.over = True
    b.stream.disconnect()


@scenario
def left_job(t):
    """As wake_job, if a client had it open as the command began, and left
    meanwhile."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("wake_job"), prompt="go", attended=1)["sid"]
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    b = Client(t)
    b.attach(reconnect=True)
    b.call("hello")
    shown = Lister(b)
    b.call("list")
    shown.comes(t, sid, "with its job", "idle", jobs=1)
    sa.disconnect()
    time.sleep(0.5)
    sa = a.attach(reconnect=True)
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("turn") == 2,
            what="the end of the turn that the command's end begins")
    shown.comes(t, sid, "at rest", "idle")
    shown.over = True
    for s in (sa, b.stream):
        s.disconnect()


def kidof(t, a, sid):
    """A session's subagent, moved to the background, its turn over."""
    s = a.stream
    kid = s.wait(lambda r: r.get("ev") == "session" and r.get("parent") == sid,
                 what="its subagent")["sid"]
    s.wait(lambda r: r.get("ev") == "tool.start" and r.get("sid") == kid, what="it works")
    t.check(a.call("background", sid=sid).get("ok") == 1, "in the background")
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    return kid


@scenario
def kid_reopened(t):
    """A client closes a session whose subagent works, and so hears no
    more of that one, which it lists at work. Once it has the session open
    again, it is told as the subagent is done."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("bg_task"), prompt="go", attended=1)["sid"]
    kid = kidof(t, a, sid)
    shown = Lister(a)
    t.check(a.call("close", sid=sid).get("ok") == 1, "closed")
    a.call("list")
    shown.comes(t, kid, "its subagent", "tool")
    t.check(a.call("open", sid=sid, attended=1).get("ok") == 1, "opened again")
    n = len(sa.records)
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("turn") == 2,
            what="the end of the turn that its report begins")
    t.check(not any(r.get("sid") == kid for r in sa.records[n:]), "it hears of the subagent")
    shown.comes(t, kid, "its subagent, done", "idle", "closed")
    shown.over = True
    sa.disconnect()


@scenario
def kid_unattended(t):
    """A client that has a subagent open for itself closes its parent, and
    so hears no more of either: what the subagent asks is denied then, as
    nobody could answer."""
    t.write_config(t.args.url, "[guard]\ntemp = ask\n")
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("bg_task_park"), prompt="go",
                 attended=1)["sid"]
    kid = kidof(t, a, sid)
    t.check(a.call("open", sid=kid, attended=1).get("ok") == 1, "the subagent opened")
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    sa.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == kid, what="what it asks")
    t.check(a.call("close", sid=sid).get("ok") == 1, "closed")
    deadline = time.monotonic() + 5
    said = []
    while not said:
        t.check(time.monotonic() < deadline, "it waits for an answer")
        time.sleep(0.1)
        said = [r for r in map(json.loads, t.log(kid)) if r.get("ev") == "answer"]
    t.check(said[0].get("decision") == "deny", f"answered {said}")
    sa.disconnect()


def kiddone(t):
    """A client and, at its host, a session it has open, with a subagent
    that is done, which asks to write a file, a second after it is
    prompted with "again"."""
    t.write_config(t.args.url, "[guard]\ntemp = ask\nask_timeout = 60\n")
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, model=t.model("bg_task_park"), prompt="go",
                 attended=1)["sid"]
    kid = kidof(t, a, sid)
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    ask = sa.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == kid, what="what it asks")
    t.check(a.call("answer", sid=kid, req=ask["req"], decision="allow").get("ok") == 1, "allowed")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and r.get("turn") == 2,
            what="the end of the turn that its report begins")
    return a, sid, kid


def answers(t, sid, turn):
    """What was answered there in a turn that asks once, once it is over."""
    deadline = time.monotonic() + 8
    while True:
        log = [json.loads(x) for x in t.log(sid)]
        at  = [i for i, r in enumerate(log) if r["ev"] == "turn" and r["n"] == turn]
        log = log[at[0]:] if at else []
        if any(r["ev"] == "turn.end" for r in log):
            return [(r["decision"], r["by"]) for r in log if r["ev"] == "answer"]
        t.check(time.monotonic() < deadline, f"it goes on: {[r['ev'] for r in log]}")
        time.sleep(0.1)


@scenario
def kid_unattended_anew(t):
    """As kid_unattended, at a host started over since both began, which
    knows whose subagent it is by its log alone."""
    a, sid, kid = kiddone(t)
    a.call("quit")
    a.stream.close()
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    for s in (sid, kid):
        t.check(a.call("open", sid=s, attended=1).get("ok") == 1, "opened again")
    shown = Lister(a)
    t.check(a.call("prompt", sid=kid, text="again").get("ok") == 1, "prompted")
    t.check(a.call("close", sid=sid).get("ok") == 1, "closed")
    n = len(sa.records)
    a.call("list")
    got = answers(t, kid, 2)
    t.check(got == [("deny", "policy")], f"answered {got}")
    shown.comes(t, kid, "its subagent, done", "idle", "closed")
    t.check(not any(r.get("sid") == kid for r in sa.records[n:]), "it hears of the subagent")
    shown.over = True
    sa.disconnect()


@scenario
def kid_kept(t):
    """A client that closes a session goes on with the one under it that
    it says it keeps: what that asks waits for its answer. Closed itself
    just after it was opened, it is attended by nobody."""
    a, sid, kid = kiddone(t)
    sa = a.stream
    t.check(a.call("prompt", sid=kid, text="again").get("ok") == 1, "prompted")
    turn = sa.wait(lambda r: r.get("ev") == "turn" and r.get("sid") == kid and r.get("n") == 2,
                   what="its turn")
    ask = sa.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == kid and
                  r["seq"] > turn["seq"], what="what it asks")
    last = max(r["seq"] for r in sa.records if r.get("sid") == kid and r.get("seq"))

    def both(*cmds):
        """Commands sent at once, and their replies."""
        ids = [a.send(cmd, **f) for cmd, f in cmds]
        got = [sa.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i, what="a reply")
               for i in ids]
        t.check([r.get("ok") for r in got] == [1]*len(ids), f"{cmds}: {got}")

    again = {"sid": kid, "attended": 1, "from": last}
    t.check(a.call("open", **again).get("ok") == 1, "opened for itself")
    both(("open", again), ("close", {"sid": sid, "keep": kid}))
    time.sleep(0.5)
    t.check(a.call("answer", sid=kid, req=ask["req"], decision="allow").get("ok") == 1, "allowed")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == kid and r.get("turn") == 2,
            what="its turn's end")
    got = answers(t, kid, 2)
    t.check(got == [("allow", "user")], f"answered {got}")

    t.check(a.call("prompt", sid=kid, text="again").get("ok") == 1, "prompted once more")
    t.check(a.call("close", sid=kid).get("ok") == 1, "closed")
    both(("open", {"sid": kid, "attended": 1}), ("close", {"sid": kid}))
    n = len(sa.records)
    got = answers(t, kid, 3)
    t.check(got == [("deny", "policy")], f"answered {got}")
    t.check(not any(r.get("sid") == kid for r in sa.records[n:]), "it hears of it")
    sa.disconnect()


@scenario
def queue_clients(t):
    """A steer queued through one client reaches another that opens the
    session after it (the open's queue), and that one withdraws it: both
    see the queue empty, and the steer never becomes a message."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, prompt="go", attended=1)["sid"]
    sa.wait(lambda r: r.get("ev") == "delta", what="a delta")
    t.check(a.call("steer", sid=sid, text="take me back").get("ok") == 1, "steered")
    q = sa.wait(lambda r: r.get("ev") == "queue" and r.get("items"), what="A's queue")
    item = q["items"][0]
    t.check(item["kind"] == "steer" and item["text"] == "take me back", f"queue: {q}")
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    t.check(b.call("open", sid=sid, **{"from": 0}).get("ok") == 1, "B opened")
    qb = sb.wait(lambda r: r.get("ev") == "queue" and r.get("sid") == sid,
                 what="B's queue")
    t.check(qb["items"] == q["items"], f"B's queue: {qb}")
    r = b.call("unqueue", sid=sid, item=item["id"])
    t.check(r.get("ok") == 1 and r.get("text") == "take me back", f"unqueue: {r}")
    for s in (sa, sb):
        s.wait(lambda r: r.get("ev") == "queue" and r.get("items") == [],
               what="the queue emptied")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
            timeout=30, what="turn.end")
    r = a.call("unqueue", sid=sid, item=item["id"])
    t.check(r.get("ok") == 0, f"withdrawn already: {r}")
    users = [r for r in sa.records if r.get("ev") == "user" and r.get("sid") == sid]
    t.check([u.get("text") for u in users] == ["go"], f"messages: {users}")
    for s in (sa, sb):
        s.disconnect()


@scenario
def queue_opened(t):
    """A prompt that a Stop left in the queue, in no log: a client that
    opens the idle session is told of it, and so is one that has it open
    again after it closed it."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, prompt="go", model=t.model("stop_queue"), attended=1)["sid"]
    sa.wait(lambda r: r.get("ev") == "delta", what="a delta")
    t.check(a.call("prompt", sid=sid, text="later").get("ok") == 1, "queued")
    t.check(a.call("cancel", sid=sid).get("ok") == 1, "stopped")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")

    def opens(c):
        n = len(c.stream.records)
        t.check(c.call("open", sid=sid, attended=1, **{"from": 0}).get("ok") == 1, "opened")
        deadline = time.monotonic() + 5
        while True:
            q = [r for r in c.stream.records[n:] if r.get("ev") == "queue"]
            if q and [i["text"] for i in q[-1]["items"]] == ["later"]:
                return
            t.check(time.monotonic() < deadline, f"its queue: {q}")
            time.sleep(0.05)

    opens(b)
    t.check(a.call("close", sid=sid).get("ok") == 1, "closed")
    opens(a)
    for s in (sa, sb):
        s.disconnect()


@scenario
def queue_restarted(t):
    """A prompt queued as its host ends goes with that, as it is in no
    log: the client, back at the next host where it was, is told that
    nothing waits there."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    sid = a.call("new", cwd=t.work, prompt="go", model=t.model("stop_queue"), attended=1)["sid"]
    sa.wait(lambda r: r.get("ev") == "delta", what="a delta")
    t.check(a.call("prompt", sid=sid, text="later").get("ok") == 1, "queued")
    sa.wait(lambda r: r.get("ev") == "queue" and r.get("items"), what="the queue")
    a.call("quit")
    sa.close()
    last = max(r["seq"] for r in a.all() if r.get("sid") == sid and r.get("seq"))
    b = Client(t)
    sb = b.attach()
    b.call("hello")
    r = b.call("open", sid=sid, attended=1, **{"from": last})
    t.check(r.get("ok") == 1, f"opened again: {r}")
    q = sb.wait(lambda r: r.get("ev") == "queue" and r.get("sid") == sid, 5, "the queue there")
    t.check(q["items"] == [], f"the queue there: {q}")
    sb.disconnect()


@scenario
def backlog(t):
    """A host that keeps little for each client (a test hook), its client
    away while an answer larger than that comes: the answer comes from
    the session's log, every durable record once, in order."""
    env = dict(t.env, PROSPERO_TEST_KEEPMAX=str(640 << 10))
    c = Client(t)
    s = c.attach(env=env)
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="go", model=t.model("remote_big"), attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "delta" and "<20>" in r.get("text", ""),
           what="some deltas")
    s.kill()                     # away while the rest comes
    deadline = time.monotonic() + 30
    while not any('"ev":"turn.end"' in x for x in t.log(sid)):
        t.check(time.monotonic() < deadline, "the turn ends")
        time.sleep(0.2)
    s = c.attach(reconnect=True, env=env)
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
           timeout=30, what="turn.end")
    time.sleep(0.5)
    t.check(c.link.dups == 0, f"{c.link.dups} frames came twice")
    checklog(t, c.alllines(), sid, "records")
    final = finaltext(c.all(), sid) or ""
    t.check("<299>" in final and len(final) > 300 * 1900, f"the answer: {len(final)} bytes")
    q = c.call("quit")
    t.check(q.get("ok") == 1, f"quit: {q}")
    s.close()
    with open(os.path.join(t.state, "run", "host.log"), encoding="utf-8") as f:
        log = f.read()
    t.check("fell behind" in log, f"it never fell behind: {log!r}")


def served(c, name):
    """What the plugin name's service does, as its status says."""
    ps = {p["name"]: p for p in c.call("plugins").get("plugins", [])}
    return ps.get(name, {}).get("service") or {}


@scenario
def idle_exit(t):
    """A host with no client and nothing running exits after its idle time.
    A plugin's service is called there though no session is open, but a
    call of it that waits doesn't keep the host."""
    data = os.path.join(t.state, "plugins", "data", "sv")
    os.makedirs(data)
    with open(os.path.join(data, "do"), "w", encoding="utf-8") as f:
        f.write("sleep 600000")
    with open(t.config, "a", encoding="utf-8") as f:
        f.write(f"[plugin sv]\npath = {os.path.join(PLUGINS, 'testserve.wasm')}\n")
    c = Client(t)
    s = c.attach(extra=("--idle", "2"))
    c.call("hello")
    until("the service's call to wait", lambda: served(c, "sv").get("waiting") == "sleep")
    pids = t.hostpids()
    t.check(len(pids) == 1, f"one host: {pids}")
    t.check(not gone(pids[0], 1), "the host stays while a client is attached")
    s.disconnect()
    t0 = time.monotonic()
    t.check(gone(pids[0], 15), "the host exited")
    dt = time.monotonic() - t0
    t.check(dt > 1.5, f"exited after {dt:.1f} s, before its idle time")
    p = subprocess.run([t.prospero, "attach", "--reconnect", "--state", t.state],
                       capture_output=True, text=True, timeout=10)
    t.check(p.returncode == 90, f"then no host: exit {p.returncode}")
    t.check(not os.listdir(os.path.join(t.state, "hosts")), "registration removed")


def pesubsystem(path):
    """A PE program's subsystem: 2 for a GUI program, 3 for a console's."""
    with open(path, "rb") as f:
        data = f.read(4096)
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    return struct.unpack_from("<H", data, pe + 24 + 68)[0]


@scenario
def quit_signals(t):
    """prospero serve asked to quit by a signal (SIGTERM, SIGINT, SIGHUP;
    on Windows Ctrl+Break at its console) quits as a client's quit does:
    exit 0, its registration and endpoint gone."""
    win = os.name == "nt"
    if win and pesubsystem(t.prospero) == 2:
        return "skip"  # a GUI program, with no console for Ctrl+Break to reach
    sigs = [signal.CTRL_BREAK_EVENT] if win else [signal.SIGTERM, signal.SIGINT, signal.SIGHUP]
    for sig in sigs:
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if win else 0
        p = subprocess.Popen([t.prospero, "serve", "--state", t.state, "-c", t.config],
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.PIPE, creationflags=flags)
        t.procs.append(p)
        deadline = time.monotonic() + 10
        while p.pid not in t.hostpids() and time.monotonic() < deadline:
            time.sleep(0.1)
        t.check(p.pid in t.hostpids(), f"{sig!r}: the host registered")
        p.send_signal(sig)  # a process of our own, by its Popen
        try:
            rc = p.wait(10)
        except subprocess.TimeoutExpired:
            raise Failure(f"{sig!r}: the host did not quit")
        err = p.stderr.read().decode("utf-8", "replace")
        t.check(rc == 0, f"{sig!r}: exit {rc}: {err}")
        t.check("asked to stop" in err, f"{sig!r}: it said why: {err!r}")
        hosts = os.path.join(t.state, "hosts")
        t.check(not os.path.isdir(hosts) or not os.listdir(hosts),
                f"{sig!r}: registration removed: {os.listdir(hosts)}")
        r = subprocess.run([t.prospero, "attach", "--reconnect", "--state", t.state],
                           capture_output=True, text=True, timeout=10)
        t.check(r.returncode == 90, f"{sig!r}: then no host: exit {r.returncode}")


@scenario
def idle_busy(t):
    """No client, but a turn running: the host waits for it to end."""
    c = Client(t)
    s = c.attach(extra=("--idle", "1"))
    c.call("hello")
    pid = t.hostpids()[0]
    r = c.call("new", cwd=t.work, prompt="go")
    sid = r["sid"]
    s.disconnect()
    t.check(not gone(pid, 2.5), "the host exited while a turn ran")
    t.check(gone(pid, 15), "the host exited once the turn ended")
    lines = t.log(sid)
    t.check(json.loads(lines[-1]).get("ev") == "turn.end" and
            json.loads(lines[-1]).get("why") == "done", f"the turn finished: {lines[-1]}")


@scenario
def idle_shared(t):
    """No client and no turn, but a session shared with phones: the host
    stays for them until sharing ends, here by itself, after a day of
    4.3 s. A client that doesn't have it open hears of it as well."""
    c = Client(t)
    s = c.attach(extra=("--idle", "1"), env=dict(t.env, PROSPERO_TEST_MINUTE_MS="3"))
    c.call("hello")
    pid = t.hostpids()[0]
    other = Client(t)
    so = other.attach()
    other.call("hello")
    sid = c.call("new", cwd=t.work)["sid"]
    t.check(c.call("share", sid=sid).get("ok") == 1, "shared")
    so.wait(lambda r: r.get("ev") == "share" and r.get("sid") == sid and r["on"] == 1,
            what="the other client's share record")
    so.disconnect()
    s.disconnect()
    t.check(not gone(pid, 3.5), "the host exited while a session was shared")
    t.check(gone(pid, 10), "the host exited once sharing ended")
    t.check(not os.path.exists(os.path.join(t.state, "sessions", sid, "shared")),
            "which its sidecar no longer says")


@scenario
def idle_phone(t):
    """A host serves the phones of its sessions, whoever is connected: a
    client pairs one, which every client hears of, shares a session with
    it and goes. The phone has the session still, and the host exits once
    it is shared no longer."""
    port = fake_phone.freeport()
    t.write_config(t.args.url, f"[mobile]\nurl = {fake_phone.SITE}\nport = {port}\n")
    c = Client(t)
    s = c.attach(extra=("--idle", "1"), env=dict(t.env, PROSPERO_TEST_PHONE_SEC_MS="50"))
    c.call("hello")
    pid = t.hostpids()[0]
    other = Client(t)
    so = other.attach()
    other.call("hello")
    p = fake_phone.Phone(port, c.call("phone.pair")["code"])
    p.key = p.post("/pair", {"name": "Pixel 8"})["key"]
    so.wait(lambda r: r.get("ev") == "phones" and r.get("paired") == "Pixel 8",
            what="news of the phone at the other client")
    sid = c.call("new", cwd=t.work)["sid"]
    t.check(c.call("share", sid=sid).get("ok") == 1, "shared")
    st = p.stream(sid)
    st.shared()
    c.send("prompt", sid=sid, text="go")
    st.wait(lambda r: r.get("ev") == "delta")
    so.disconnect()
    s.disconnect()
    st.wait(lambda r: r.get("ev") == "turn.end")
    t.check(not gone(pid, 2.5), "the host exited while a phone had a session open")
    t.check([x.decode() for x in st.durable()] == t.log(sid), "the phone has all of the log")
    t.check(p.do("unshare", sid)["ok"] == 1, "shared no longer")
    st.ends("unshared")
    t.check(gone(pid, 10), "the host exited once nothing was shared")


@scenario
def pair_late(t):
    """phone.pair is a late command at the host: until the engine knows
    whether it gets the phones' port, which another program has here as it
    starts, both clients' commands are answered as ever, the sessions list
    to who asked for it. Then the pairing is, why it can't be."""
    port = fake_phone.freeport()
    t.write_config(t.args.url, f"[mobile]\nurl = {fake_phone.SITE}\nport = {port}\n")
    other = fake_phone.Taker(port)
    a, b = Client(t), Client(t)
    sa = a.attach(env=dict(t.env, PROSPERO_TEST_PHONE_SEC_MS="10000"))  # 2 s until it knows
    a.call("hello")
    sb = b.attach()
    b.call("hello")
    sid = a.call("new", cwd=t.work)["sid"]

    def lists(s):
        return [r for r in s.records if r.get("ev") == "sessions"]

    pair = a.send("phone.pair")
    for c, s, o in ((b, sb, sa), (a, sa, sb)):
        n, m = len(lists(s)), len(lists(o))
        t.check(c.call("list").get("ok") == 1, "listed meanwhile")
        t.check(len(lists(s)) == n+1 and len(lists(o)) == m, "to who asked for it")
    t.check(not [r for r in sa.records if r.get("ev") == "reply" and r.get("id") == pair],
            "it isn't known yet")
    r = sa.wait(lambda r: r.get("ev") == "reply" and r.get("id") == pair, what="why it can't be")
    t.check(r.get("ok") == 0 and f"another program has port {port}" in r["err"], f"{r}")
    other.close()
    pair = a.send("phone.pair")
    t.check(b.call("list").get("ok") == 1 and a.call("open", sid=sid).get("ok") == 1, "as ever")
    r = sa.wait(lambda r: r.get("ev") == "reply" and r.get("id") == pair, what="the code")
    t.check(r.get("ok") == 1 and r.get("code"), f"{r}")
    sb.disconnect()
    sa.disconnect()


@scenario
def garbage(t):
    """Garbage on a stream drops that stream, not the host."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    pid = t.hostpids()[0]
    p = subprocess.Popen([t.prospero, "attach", "--reconnect", "--state", t.state],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE)
    out, _ = p.communicate(b"\x02" + os.urandom(64), timeout=10)
    t.check(p.returncode == 0, f"attach exit {p.returncode}")
    q = subprocess.Popen([t.prospero, "attach", "--reconnect", "--state", t.state],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE)
    big = struct.pack(">BIII", REGULAR, 1, 0, 0xffffffff)
    q.communicate(Link().replay() + big, timeout=10)
    t.check(not gone(pid, 0.5), "the host survives")
    r = c.call("hello")
    t.check(r.get("ok") == 1, "the first client still works")
    s.disconnect()


@scenario
def close_subagents(t):
    """Closing a session whose subagents the host gave this client too:
    the close is answered, and the host and the client go on."""
    for name, text in (("a.txt", "1\n2\n3\n"), ("b.txt", "1\n2\n")):
        with open(os.path.join(t.work, name), "w", newline="") as f:
            f.write(text)
    c = Client(t)
    s = c.attach()
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="go", model=t.model("task_parallel"), attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, timeout=60,
           what="the parent's turn.end")
    kids = {r["sid"] for r in c.all() if r.get("ev") == "session" and r.get("parent") == sid}
    t.check(len(kids) == 2, f"the subagents' records came: {kids}")
    pid = t.hostpids()[0]
    x = c.call("close", sid=sid)
    t.check(x.get("ok") == 1, f"close: {x}")
    t.check(not gone(pid, 0.5), "the host lives on")
    o = c.call("open", sid=sid, **{"from": 0})
    t.check(o.get("ok") == 1, f"open again: {o}")
    s.disconnect()


@scenario
def host_ops(t):
    """delete and trash through a host: refused while another client has
    the session, or a subagent of it, open, and done for the one that has
    it, the Trash closing it there; fork through a host, its new session
    then opened like any other."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="task", model=t.model("delete"), attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, timeout=30,
           what="the parent's turn.end")
    kids = [r["sid"] for r in c.all() if r.get("ev") == "session" and r.get("parent") == sid]
    t.check(len(kids) == 1, f"a subagent: {kids}")

    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    o = b.call("open", sid=kids[0])
    t.check(o.get("ok") == 1, f"B opens the subagent: {o}")
    d = c.call("delete", sid=sid)
    t.check(d.get("ok") == 0 and d.get("err") == "open in another client", f"refused: {d}")
    d = c.call("trash", sid=sid)
    t.check(d.get("ok") == 0 and d.get("err") == "open in another client", f"no Trash: {d}")
    t.check(os.path.isdir(os.path.join(t.state, "sessions", sid)), "still there")

    f = c.call("fork", sid=sid, turn=1)
    t.check(f.get("ok") == 1 and f.get("from") == sid and f.get("sid") != sid, f"fork: {f}")
    fork = f["sid"]
    o = c.call("open", sid=fork, attended=1)
    t.check(o.get("ok") == 1, f"open the fork: {o}")
    first = s.wait(lambda r: r.get("sid") == fork and r.get("seq") == 1, what="its record")
    t.check(first.get("ev") == "session" and first.get("forked_from") == sid, f"{first}")
    p = c.call("prompt", sid=fork, text="more")
    t.check(p.get("ok") == 1, f"prompt the fork: {p}")
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == fork and r.get("turn") == 2,
           timeout=30, what="the fork's turn")
    d = b.call("delete", sid=fork)
    t.check(d.get("ok") == 0 and d.get("err") == "open in another client", f"B: {d}")

    x = b.call("close", sid=kids[0])
    t.check(x.get("ok") == 1, f"B closes: {x}")
    d = c.call("trash", sid=sid)
    t.check(d.get("ok") == 1 and d.get("trashed") == [kids[0], sid], f"trashed: {d}")
    p = c.call("prompt", sid=sid, text="still?")
    t.check(p.get("ok") == 0, f"closed by the Trash: {p}")
    d = c.call("delete", sid=sid)
    t.check(d.get("ok") == 1 and d.get("deleted") == [kids[0], sid], f"deleted: {d}")
    d = c.call("delete", sid=fork)
    t.check(d.get("ok") == 1 and d.get("deleted") == [fork], f"the fork, open here: {d}")
    for gonesid in (sid, kids[0], fork):
        t.check(not os.path.exists(os.path.join(t.state, "sessions", gonesid)), "gone")
    p = c.call("prompt", sid=fork, text="still?")
    t.check(p.get("ok") == 0, f"no more: {p}")
    s.disconnect()
    sb.disconnect()


class Raw:
    """attach's standard I/O, frames written by hand: regular frames that
    acknowledge nothing (ack 0), so that the host keeps all it sends."""

    def __init__(self, t, env):
        self.p = subprocess.Popen([t.prospero, "attach", "--state", t.state, "-c", t.config],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, env=env)
        self.frames = []
        self.cond = threading.Condition()
        self.closed = False
        self.nextid = 1
        threading.Thread(target=self.read, daemon=True).start()
        self.write(HEAD.pack(REPLAY, 1, 0, 8) + struct.pack(">Q", random.getrandbits(64) | 1))

    def read(self):
        f = self.p.stdout
        while True:
            h = f.read(13)
            if len(h) < 13:
                break
            typ, fid, ack, n = HEAD.unpack(h)
            data = f.read(n)
            with self.cond:
                self.frames.append((typ, data))
                self.cond.notify_all()
        with self.cond:
            self.closed = True
            self.cond.notify_all()

    def write(self, data):
        try:
            self.p.stdin.write(data)
            self.p.stdin.flush()
        except (BrokenPipeError, OSError, ValueError):
            pass

    def regular(self, obj):
        data = (json.dumps(obj, separators=(",", ":")) + "\n").encode()
        self.nextid += 1
        return HEAD.pack(REGULAR, self.nextid - 1, 0, len(data)) + data

    def wait(self, n, timeout=10):
        """The regular frames once there are n, or all there are."""
        deadline = time.monotonic() + timeout
        with self.cond:
            while True:
                regs = [d for typ, d in self.frames if typ == REGULAR]
                left = deadline - time.monotonic()
                if len(regs) >= n or self.closed or left <= 0:
                    return regs
                self.cond.wait(left)

    def close(self):
        try:
            self.p.stdin.close()
        except OSError:
            pass
        try:
            self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()


@scenario
def behind_drop(t):
    """A client with no room left on its link for even a reply, whose
    command (a hello in two pieces, gathered in the stream's buffer)
    meets that: dropped, as too far behind, while the host goes on."""
    keep = 4096
    env = dict(t.env, PROSPERO_TEST_KEEPMAX=str(keep))
    r = Raw(t, env)
    try:
        r.write(r.regular({"cmd": "hello", "id": 1, "proto": 0}))
        regs = r.wait(2)
        t.check(len(regs) == 2, f"hello: {regs}")
        hello = 13 + len([d for d in regs if b'"ev":"hello"' in d][0])
        pid = t.hostpids()[0]
        # Fill its queue with replies to closes of no session, until less
        # room is left than the hello record needs
        r.write(r.regular({"cmd": "close", "id": 2, "sid": "a"}))
        regs = r.wait(3)
        base = 13 + len(regs[-1]) - 1
        room = keep - sum(13 + len(d) for d in regs)
        cid = 2
        while room >= hello:
            k = max(1, min(room - (hello - 1) - base, 60))
            if base + k > room:
                break
            cid += 1
            r.write(r.regular({"cmd": "close", "id": cid, "sid": "a" * k}))
            regs = r.wait(len(regs) + 1)
            room = keep - sum(13 + len(d) for d in regs)
        t.check(room < hello, f"room left {room}, the hello needs {hello}")
        frame = r.regular({"cmd": "hello", "id": cid + 1, "proto": 0})
        r.write(frame[:20])
        time.sleep(0.5)
        r.write(frame[20:])
        deadline = time.monotonic() + 10
        log = ""
        while "fell too far behind" not in log and time.monotonic() < deadline:
            time.sleep(0.2)
            with open(os.path.join(t.state, "run", "host.log"), encoding="utf-8") as f:
                log = f.read()
        t.check("fell too far behind" in log, f"dropped: {log[-300:]!r}")
        t.check(not gone(pid, 0.5), "the host lives on")
        c = Client(t)
        s = c.attach(reconnect=True, env=env)
        x = c.call("hello")
        t.check(x.get("ok") == 1, f"another client's hello: {x}")
        s.disconnect()
    finally:
        r.close()


def connect(t, args, env=None):
    p = subprocess.Popen([t.prospero, "connect"] + args, stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         env=env or t.env, text=True, bufsize=1)
    t.procs.append(p)
    return Lines(p)


class Lines:
    """Protocol v0 lines on standard I/O: prospero connect."""

    def __init__(self, p):
        self.p = p
        self.records = []
        self.cond = threading.Condition()
        self.id = 0
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            try:
                r = json.loads(line)
            except ValueError:
                continue
            with self.cond:
                self.records.append(r)
                self.cond.notify_all()
        with self.cond:
            self.cond.notify_all()

    def send(self, cmd, **fields):
        self.id += 1
        obj = {"cmd": cmd, "id": self.id}
        obj.update(fields)
        self.p.stdin.write(json.dumps(obj) + "\n")
        self.p.stdin.flush()
        return self.id

    def wait(self, pred, timeout=30, what="a record"):
        deadline = time.monotonic() + timeout
        with self.cond:
            while True:
                for r in self.records:
                    if pred(r):
                        return r
                left = deadline - time.monotonic()
                if left <= 0 or self.p.poll() is not None and not self.p.stdout.readable():
                    names = [r.get("ev") for r in self.records][-15:]
                    raise Failure(f"no {what}; last {names}")
                self.cond.wait(min(left, 0.5))

    def call(self, cmd, timeout=30, **fields):
        i = self.send(cmd, **fields)
        return self.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i,
                         timeout, f"reply to {cmd}")

    def close(self, timeout=15):
        self.p.stdin.close()
        try:
            rc = self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            self.p.kill()
            raise Failure("connect did not exit")
        return rc


def checkup(t, c, up):
    """A link's "up" record passes on what the host's hello said of its
    engine, as the library keeps the hello to itself."""
    caps = up.get("caps", [])
    cmds = up.get("cmds", [])
    t.check(up.get("version") and "host" in caps and "file.base64" in caps,
            f"up: {up}")
    t.check({"hello", "list", "new", "open", "rename", "fork", "draft"} <= set(cmds),
            f"up names the commands: {up}")
    t.check(not [r for r in c.records if r.get("ev") == "hello"], "no hello passed on")
    # and its home, by which the GUI knows a Windows host and shows ~
    home = up.get("home", "")
    t.check(home and os.path.samefile(home, os.path.expanduser("~")), f"up's home: {up}")
    # and no pty, which it passes on only as 0, a host with none
    t.check("pty" not in up, f"up's pty: {up}")


@scenario
def connect_local(t):
    """The client library against this machine's host: a turn, then the
    host restarted under it: the session comes back from its log."""
    c = connect(t, ["--local", "--state", t.state, "-c", t.config])
    up = c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    checkup(t, c, up)
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    sid = r["sid"]
    c.wait(lambda r: r.get("ev") == "turn.end", what="turn.end")
    lst = c.call("list")
    ss = [r for r in c.records if r.get("ev") == "sessions"]
    t.check(ss and ss[-1].get("host") == "local", f"host in the list: {ss[-1:]}")

    # The host goes away hard: a new one starts, and the session reopens
    pid = t.hostpids()[0]
    signal_ours(pid, P.KILL, t.ownhost, "host")
    t.check(gone(pid), "killed")
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "down", what="down")
    n = len([r for r in c.records if r.get("ev") == "remote" and r.get("state") == "up"])
    held = c.send("list")        # while down: it waits for the new host
    c.wait(lambda r: len([x for x in c.records if x.get("ev") == "remote"
                          and x.get("state") == "up"]) > n, what="up again", timeout=40)
    ups = [x for x in c.records if x.get("ev") == "remote" and x.get("state") == "up"]
    checkup(t, c, ups[-1])
    h = c.wait(lambda r: r.get("ev") == "reply" and r.get("id") == held, what="the held list")
    t.check(h.get("ok") == 1, f"a command held while down: {h}")
    p = c.call("prompt", sid=sid, text="more")
    t.check(p.get("ok") == 1, f"prompt after the restart: {p}")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("turn") == 2, what="turn 2")
    seqs = [r["seq"] for r in c.records if r.get("sid") == sid and "seq" in r]
    t.check(seqs == sorted(set(seqs)), f"no record twice: {seqs}")
    lines = t.log(sid)
    t.check(seqs[-1] == json.loads(lines[-1])["seq"], "up to the log's end")
    ids = [r["id"] for r in c.records if r.get("ev") == "reply"]
    t.check(sorted(ids) == list(range(1, c.id + 1)), f"one reply per command: {ids}")
    rc = c.close()
    t.check(rc == 0, f"connect exit {rc}")
    newpid = t.hostpids()
    t.check(newpid and newpid[0] != pid, "a new host runs on")


def exportlog(sid, pad):
    """A raw log as another machine exported it: a turn, then pad notes
    of 500 kB, so that an upload of 512 KiB parts takes pad of them."""
    recs = [
        {"ev": "session", "proto": 0, "version": "0.0.0", "cwd": "/nowhere/else",
         "role": "", "model": "elsewhere", "endpoint": "http://192.0.2.1/",
         "roots": ["/"]},
        {"ev": "instructions", "text": "Be brief."},  # left out: a gap
        {"ev": "user", "text": "Hello from elsewhere.", "via": "prompt"},
        {"ev": "turn", "n": 1},
        {"ev": "assistant", "blocks": [{"t": "text", "text": "Hi there."}]},
        {"ev": "turn.end", "turn": 1, "why": "done"},
        {"ev": "title", "text": "Elsewhere", "by": "auto"},
    ] + [{"ev": "note", "level": "info", "text": f"{i}" * 500000} for i in range(pad)]
    out = ""
    for seq, r in enumerate(recs, 1):
        out += json.dumps(dict({"sid": sid, "seq": seq, "ts": seq}, **r)) + "\n"
    return out.encode()


def importthrough(t, c, cwd, timeout=30):
    """Upload a log from elsewhere through a client library's link, in
    parts as large as a part may be, import it there, open it and go on."""
    old = "20260101-000000-else"
    data = exportlog(old, 3)
    token, off, parts = None, 0, 0
    while off < len(data):
        chunk = data[off:off + (1 << 19)]
        args = {"data": base64.b64encode(chunk).decode(), "off": off}
        if token:
            args["token"] = token
        if off + len(chunk) == len(data):
            args["done"] = 1
        r = c.call("upload", timeout=timeout, **args)
        t.check(r.get("ok") == 1 and r.get("off") == off + len(chunk), f"upload {off}: {r}")
        token, off, parts = r["token"], r["off"], parts + 1
    t.check(parts == 3, f"in {parts} parts")
    r = c.call("import", token=token, cwd=cwd, timeout=timeout)
    sid = r.get("sid")
    t.check(r.get("ok") == 1 and r.get("from") == old and sid and sid != old,
            f"import: {r}")
    o = c.call("open", sid=sid, timeout=timeout)
    t.check(o.get("ok") == 1 and o.get("readonly") == 0, f"open: {o}")
    first = c.wait(lambda r: r.get("ev") == "session" and r.get("sid") == sid,
                   what="its session record")
    t.check(first.get("imported_from") == old and "roots" not in first and
            first.get("cwd") and first.get("cwd") != "/nowhere/else", f"session: {first}")
    p = c.call("prompt", sid=sid, text="more", timeout=timeout)
    t.check(p.get("ok") == 1, f"prompt: {p}")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and
           r.get("turn") == 2, what="its turn 2", timeout=60)
    t.check(finaltext(c.records, sid), "an answer")
    titles = [r.get("text") for r in c.records if r.get("ev") == "title" and
              r.get("sid") == sid]
    t.check("Elsewhere (imported)" in titles, f"titled: {titles}")
    seqs = [r["seq"] for r in c.records if r.get("sid") == sid and "seq" in r]
    t.check(seqs == sorted(set(seqs)), f"no record twice: {seqs}")
    # The whole log from its start, after the open's reply, skipping the
    # numbers of records the import left out, which a view must take as
    # no loss (the GUI's once showed nothing of it)
    t.check(seqs[:1] == [1] and any(b > a + 1 for a, b in zip(seqs, seqs[1:])),
            f"from 1, skipping numbers: {seqs}")
    users = [r.get("text") for r in c.records if r.get("ev") == "user" and
             r.get("sid") == sid]
    t.check(users[:1] == ["Hello from elsewhere."], f"its prompts: {users}")
    return sid


@scenario
def import_host(t):
    """A raw log from elsewhere imported through this machine's host, by
    the client library, in parts near its command limit."""
    c = connect(t, ["--local", "--state", t.state, "-c", t.config])
    up = c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    t.check("import" in up.get("caps", []) and
            {"upload", "import"} <= set(up.get("cmds", [])), f"up: {up}")
    sid = importthrough(t, c, t.work)
    t.check(t.log(sid)[0].startswith('{"sid":"' + sid), "its log")
    rc = c.close()
    t.check(rc == 0, f"connect exit {rc}")


@scenario
def image_host(t):
    """An image attached through this machine's host, by the client
    library: uploaded in parts, kept in the session, and sent with the
    prompt that names it (fake_provider.sc_attach)."""
    c = connect(t, ["--local", "--state", t.state, "-c", t.config])
    up = c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    t.check("images" in up.get("caps", []), f"up: {up}")
    model = t.model("attach")
    sid = c.call("new", cwd=t.work, model=model, attended=1)["sid"]
    def pngchunk(kind, data):
        return (len(data).to_bytes(4, "big") + kind + data +
                zlib.crc32(kind + data).to_bytes(4, "big"))
    raw = b"".join(b"\x00" + bytes(range(y, y + 15)) for y in range(40))  # 5x40 RGB
    png = (b"\x89PNG\r\n\x1a\n" +
           pngchunk(b"IHDR", struct.pack(">IIBBBBB", 5, 40, 8, 2, 0, 0, 0)) +
           pngchunk(b"IDAT", zlib.compress(raw, 0)) + pngchunk(b"IEND", b""))
    token, off = None, 0
    while off < len(png):
        part = png[off:off + 256]
        args = {"kind": "image", "sid": sid, "data": base64.b64encode(part).decode(),
                "off": off}
        if token:
            args["token"] = token
        if off + len(part) == len(png):
            args["done"] = 1
        r = c.call("upload", **args)
        t.check(r.get("ok") == 1 and r.get("off") == off + len(part), f"upload {off}: {r}")
        token, off = r["token"], r["off"]
    t.check(r.get("name") == "img/1.png" and (r.get("w"), r.get("h")) == (5, 40),
            f"attached: {r}")
    p = c.call("prompt", sid=sid, text="look", images=[r["name"]])
    t.check(p.get("ok") == 1, f"prompt: {p}")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    user = next(r for r in c.records if r.get("ev") == "user" and r.get("sid") == sid)
    t.check(user.get("images") == [{"name": "img/1.png", "mime": "image/png", "w": 5,
                                    "h": 40}], f"the user record: {user}")
    sent = fake_provider.user_images(fake_provider.STATE.log(model)[-1]["body"])
    t.check(sent == [("image/png", base64.b64encode(png).decode())], f"sent: {sent}")
    t.check(finaltext(c.records, sid) == "I see 1 images.", "answered")
    rc = c.close()
    t.check(rc == 0, f"connect exit {rc}")


@scenario
def ssh_import(t):
    """connect --ssh to a real host: a raw log from this machine
    imported there, and continued."""
    if not t.args.ssh:
        return "skip"
    a = t.args
    rstate = f"{a.remote_root}/state-{t.nonce}"
    rconf = f"{a.remote_root}/prospero-{t.nonce}.ini"
    remote_write(a, rconf, open(t.config).read().replace(a.url, a.remote_url))
    try:
        c = connect(t, ["--ssh", a.ssh, "--path", a.remote_prospero,
                        "--remote-state", rstate, "--remote-config", rconf,
                        "--state", os.path.join(t.root, "local")])
        c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up",
               timeout=60)
        importthrough(t, c, a.remote_work, timeout=120)
        q = c.call("quit", timeout=30)
        t.check(q.get("ok") == 1, f"quit {q}")
        t.check(c.close(timeout=30) == 0, "connect exits 0")
    finally:
        remote_sh(a, f"rm -rf {rstate} {rconf}")


@scenario
def remote_option(t):
    """A remote's path that ssh would take for an option: ignored from an
    included file, and from the user's own quoted, after --, so that a
    real ssh (to a name that never resolves) runs nothing here."""
    local = os.path.join(t.root, "local")
    inc = os.path.join(t.root, "team.ini")
    with open(inc, "w", newline="") as f:
        f.write("[remote team]\npath = -oProxyCommand=/usr/bin/touch\n")
    for own in ("", "path = -oProxyCommand=/usr/bin/touch\n"):
        with open(t.config, "w", newline="") as f:
            f.write(f"include = {inc}\n[remote team]\nssh = example.invalid\n" + own)
        p = subprocess.run([t.prospero, "connect", "team", "-c", t.config, "--state", local],
                           stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           timeout=60)
        t.check(not os.path.exists(os.path.join(local, "attach")),
                f"ssh ran a command here ({own.strip() or 'included'}): {p.stderr!r}")
        if not own:
            t.check("[remote] setting in an included file is ignored" in p.stderr,
                    f"the include's path is an error: {p.stderr!r}")


@scenario
def restart_unattended(t):
    """A session made unattended (new without attended), then its host
    restarted under the client library: opened again on the new host,
    it is still unattended, so an ask there is denied at once."""
    # Asked about even in /tmp, where the directories may be (Linux)
    t.write_config(t.args.url, "[guard]\nask_timeout = 60\ntemp = ask\n")
    c = connect(t, ["--local", "--state", t.state, "-c", t.config])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    r = c.call("new", cwd=t.work, model=t.model("ask"))
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    pid = t.hostpids()[0]
    signal_ours(pid, P.KILL, t.ownhost, "host")
    t.check(gone(pid), "killed")
    c.wait(lambda r: ups(c) >= 2, what="up again", timeout=40)
    p = c.call("prompt", sid=sid, text="write outside")
    t.check(p.get("ok") == 1, f"prompt: {p}")
    a = c.wait(lambda r: r.get("ev") == "answer" and r.get("sid") == sid, what="the answer",
               timeout=20)
    t.check(a.get("decision") == "deny" and a.get("by") == "policy", f"answer: {a}")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    x = c.call("quit")
    t.check(x.get("ok") == 1, f"quit: {x}")
    t.check(c.close() == 0, "connect exits 0")


@scenario
def reopen_not_kid(t):
    """A subagent that went with its parent's close, of which the client
    library is told by who uses it (close {here}), and the host isn't: it
    isn't opened again at the next host."""
    t.write_config(t.args.url, "[guard]\ntemp = ask\nask_timeout = 60\n")
    c = connect(t, ["--local", "--state", t.state, "-c", t.config])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    sid = c.call("new", cwd=t.work, model=t.model("bg_task_park"), prompt="go",
                 attended=1)["sid"]
    kid = c.wait(lambda r: r.get("ev") == "session" and r.get("parent") == sid, what="it")["sid"]
    with open(os.path.join(t.work, "go.flag"), "w"):
        pass
    ask = c.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == kid, what="what it asks")
    t.check(c.call("open", sid=kid, attended=1).get("ok") == 1, "opened")
    t.check(c.call("answer", sid=kid, req=ask["req"], decision="allow").get("ok") == 1, "allowed")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    t.check(c.call("close", sid=sid).get("ok") == 1, "closed")
    i = c.send("close", sid=kid, here=1)
    c.call("status")
    t.check(not any(r.get("ev") == "reply" and r.get("id") == i for r in c.records), "a reply")
    pid = t.hostpids()[0]
    signal_ours(pid, P.KILL, t.ownhost, "host")
    t.check(gone(pid), "killed")
    c.wait(lambda r: ups(c) >= 2, what="up again", timeout=40)
    c.call("status")
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    t.check(b.call("open", sid=kid, attended=0).get("ok") == 1, "opened, unattended")
    t.check(b.call("prompt", sid=kid, text="again").get("ok") == 1, "prompted")
    got = answers(t, kid, 2)
    t.check(got == [("deny", "policy")], f"answered {got}")
    sb.disconnect()
    c.call("quit")
    t.check(c.close() == 0, "connect exits 0")


@scenario
def reopen_unattended(t):
    """Opened again unattended by a client that attended it, a session is
    no longer attended by that client: while another attends it, an ask
    there waits; once none does, the ask is denied at once."""
    t.write_config(t.args.url, "[guard]\nask_timeout = 60\ntemp = ask\n")
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    r = a.call("new", cwd=t.work, model=t.model("ask"), attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    t.check(b.call("open", sid=sid, attended=1).get("ok") == 1, "B opened it attended")
    t.check(b.call("open", sid=sid, attended=0).get("ok") == 1, "B opened it unattended")
    t.check(a.call("prompt", sid=sid, text="write outside").get("ok") == 1, "prompted")
    sa.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid, what="the ask")
    time.sleep(1)
    t.check(not any(r.get("ev") == "answer" and r.get("sid") == sid for r in sa.records),
            "the ask was answered while A attends the session")
    t.check(a.call("open", sid=sid, attended=0).get("ok") == 1, "A opened it unattended")
    ans = sa.wait(lambda r: r.get("ev") == "answer" and r.get("sid") == sid,
                  what="the answer", timeout=10)
    t.check(ans.get("decision") == "deny" and ans.get("by") == "policy", f"answer: {ans}")
    sa.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    for s in (sa, sb):
        s.disconnect()


@scenario
def trash_undo(t):
    """A session put in the Trash, taken back out and opened again, all
    before the host has answered: the client has it open, so it gets what
    happens there."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    sid = c.call("new", cwd=t.work, prompt="go", model=t.model("plain"), attended=1)["sid"]

    def ended(turn):
        s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid and
               r.get("turn") == turn, what=f"turn {turn}'s end")
    ended(1)
    for i in [c.send("trash", sid=sid, on=1), c.send("trash", sid=sid, on=0),
              c.send("open", sid=sid, attended=1)]:
        r = s.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i, what="a reply")
        t.check(r.get("ok") == 1, f"answered {r}")
    t.check(c.call("prompt", sid=sid, text="again").get("ok") == 1, "prompted")
    ended(2)
    r = c.call("close", sid=sid)
    t.check(r.get("ok") == 1, f"closed: {r}")
    s.disconnect()


def another(t):
    """Another Prospero process on the host's state directory, which goes, and
    lets go of its sessions, once its standard input is closed."""
    p = subprocess.Popen([t.prospero, "--headless", "-C", t.work, "--state", t.state,
                          "-c", t.config], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, env=t.env, text=True, bufsize=1)
    t.procs.append(p)
    return Lines(p)


def held(t):
    """Such a process, and a session it has open."""
    x   = another(t)
    sid = x.call("new", cwd=t.work, prompt="go", model=t.model("plain"))["sid"]
    x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="its turn's end")
    return x, sid


@scenario
def released_behind(t):
    """A client away, what the host keeps for it full (a test hook keeps
    little), with a session open read-only: another process has it, and lets
    go, and the host takes it over, for another client's command. The client
    is told once it has caught up, and has it for real when it opens it
    again."""
    env = dict(t.env, PROSPERO_TEST_KEEPMAX=str(640 << 10))
    x, sid = held(t)
    a = Client(t)
    s = a.attach(env=env)
    a.call("hello")
    t.check(a.call("open", sid=sid, attended=1).get("readonly") == 1, "A has it read-only")
    big = a.call("new", cwd=t.work, model=t.model("remote_big"))["sid"]
    s.kill()
    b = Client(t)
    sb = b.attach(reconnect=True)
    b.call("hello")
    b.call("open", sid=sid)
    b.call("prompt", sid=big, text="go")
    until("the big answer's end", lambda: any('"ev":"turn.end"' in y for y in t.log(big)))

    def heard(st, ev, **kw):
        return [r for r in st.records if r.get("ev") == ev and r.get("sid") == sid and
                all(r.get(k) == v for k, v in kw.items())]
    # A turn too large for what room is left
    x.call("prompt", sid=sid, text="x" * 30000)
    until("its next turn's end", lambda: heard(sb, "turn.end", turn=2))
    x.p.stdin.close()
    until("the session let go", lambda: heard(sb, "released"))
    t.check(b.call("rename", sid=sid, title="Taken over").get("ok") == 1, "renamed")
    until("the session taken over", lambda: heard(sb, "released", here=1))
    s = a.attach(reconnect=True, env=env)
    until("A told of it", lambda: heard(s, "released", here=1))
    r = [r["ev"] for r in s.records if r.get("sid") == sid]
    t.check(r.count("released") == 1 and r.index("released") > r.index("title") >
            r.index("turn.end"), f"what A got of it: {r}")
    t.check(a.call("open", sid=sid, attended=1).get("readonly") == 0, "A has it for real")
    for st in (s, sb):
        st.disconnect()


@scenario
def released_left(t):
    """A session open at a host read-only, as another process has it, which
    lets go: the client that attends it leaves without opening it again, and
    the host doesn't take it over for that, so that the next process has it
    for real. Once that one lets go too, a client that opens it again does."""
    x, sid = held(t)
    a, b = Client(t), Client(t)
    s = a.attach()
    a.call("hello")
    sb = b.attach(reconnect=True)
    b.call("hello")
    for c in (a, b):
        r = c.call("open", sid=sid, attended=int(c is a))
        t.check(r.get("readonly") == 1, f"open read-only: {r}")

    x.p.stdin.close()
    sb.wait(lambda r: r.get("ev") == "released" and r.get("sid") == sid, what="told of it")
    s.disconnect()
    b.call("status")
    y = another(t)
    t.check(y.call("open", sid=sid).get("readonly") == 0, "the next has it for real")
    y.close()
    t.check(b.call("open", sid=sid).get("readonly") == 0, "B has it for real")
    t.check(another(t).call("open", sid=sid).get("readonly") == 1, "as it has the lock")
    told = [r.get("here", 0) for r in sb.records
            if r.get("ev") == "released" and r.get("sid") == sid]
    t.check(told == [0], f"B told once: {told}")
    sb.disconnect()


@scenario
def readonly_last(t):
    """A session open at a host in two clients read-only, as another process
    has it: one of them opens it again, closes it or goes just as a turn
    ends, and the other hears of that end all the same. So it does of each
    process that lets go, also if one of them opens it for real at once."""
    x, sid = held(t)
    a, b, c = Client(t), Client(t), Client(t)
    s = a.attach()
    a.call("hello")
    sb = b.attach(reconnect=True)
    b.call("hello")
    # B attends it, so that the host tells the engine once B no longer does
    for k in (a, b):
        r = k.call("open", sid=sid, attended=int(k is b))
        t.check(r.get("readonly") == 1, f"open read-only: {r}")

    def heard(**kw):
        return [r for r in s.records if r.get("sid") == sid and
                all(r.get(k) == v for k, v in kw.items())]

    def turn(p, n, then):
        p.call("prompt", sid=sid, text="go")
        p.wait(lambda r: r.get("ev") == "turn.end" and r.get("turn") == n, what="its end")
        then()
        until(f"A told of turn {n}'s end", lambda: heard(ev="turn.end", turn=n), 10)
    turn(x, 2, lambda: b.call("open", sid=sid, attended=1))
    turn(x, 3, lambda: b.call("close", sid=sid))
    b.call("open", sid=sid, attended=1)
    turn(x, 4, sb.disconnect)
    sc = c.attach(reconnect=True)
    c.call("hello")
    t.check(c.call("open", sid=sid, attended=1).get("readonly") == 1, "C has it read-only")
    x.p.stdin.close()
    until("A told that it let go", lambda: heard(ev="released"), 10)

    y = another(t)
    t.check(y.call("open", sid=sid).get("readonly") == 0, "the next has it for real")
    turn(y, 5, lambda: c.call("close", sid=sid))
    y.p.stdin.close()
    y.p.wait(20)
    t.check(c.call("open", sid=sid).get("readonly") == 0, "C has it for real")
    until("A told of that", lambda: len(heard(ev="released")) == 2, 10)
    seqs = [r["seq"] for r in s.records if r.get("sid") == sid and r.get("seq")]
    t.check(seqs == list(range(1, len(seqs)+1)), f"A has each record once: {seqs}")
    for st in (s, sc):
        st.disconnect()


@scenario
def version_mismatch(t):
    """A host of another protocol: a clear error, and the end."""
    env = dict(t.env, PROSPERO_TEST_PROTO="7")
    c = connect(t, ["--local", "--state", t.state, "-c", t.config], env=env)
    try:
        rc = c.p.wait(20)
    except subprocess.TimeoutExpired:
        c.p.kill()
        raise Failure("connect did not give up")
    err = c.p.stderr.read()
    t.check(rc == 2, f"exit {rc}: {err}")
    t.check("speaks protocol 7" in err and "install a matching version" in err,
            f"stderr {err!r}")
    fails = [r for r in c.records if r.get("ev") == "remote" and r.get("state") == "failed"]
    t.check(fails, "a failed record")


@scenario
def file_cmd(t):
    """The file command: a call's spill file through the host, in parts,
    and nothing outside the session's directory, a link out included."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="go", model=t.model("remote_tool"), attended=1)
    sid = r["sid"]
    end = s.wait(lambda r: r.get("ev") == "tool.end" and r.get("sid") == sid,
                 what="the tool")
    spill = end.get("spill")
    t.check(spill, f"a spill file: {end}")
    f = c.call("file", sid=sid, path=spill)
    t.check(f.get("ok") == 1 and f.get("text") == "hi\n" and f.get("more") == 0 and
            f.get("size") == 3 and f.get("off") == 3, f"the whole file: {f}")
    p = c.call("file", sid=sid, path=spill, off=1, max=1)
    t.check(p.get("ok") == 1 and p.get("text") == "i" and p.get("more") == 1 and
            p.get("off") == 2, f"a part: {p}")
    sdir = os.path.join(t.state, "sessions", sid)
    link = ["out/link.ini"]
    try:
        os.symlink(t.config, os.path.join(sdir, "out", "link.ini"))
    except OSError:
        if os.name != "nt":
            raise
        link = []  # Windows, without the privilege to make links
    for bad in ["../../prospero.ini", "/etc/hosts", "out/../../" + sid + "/events.jsonl",
                "", "C:x", "out\\..\\..\\x"] + link:
        x = c.call("file", sid=sid, path=bad)
        t.check(x.get("ok") == 0, f"refused {bad!r}: {x}")
    e = c.call("file", sid=sid, path="events.jsonl", max=64)
    t.check(e.get("ok") == 1 and e.get("more") == 1 and e.get("off") == 64 and
            e.get("text", "").startswith('{"sid":"' + sid), f"its log, in part: {e}")
    # A binary file, as a screenshot is: in base64, exactly, cut anywhere
    blob = bytes(range(256)) * 3 + b"\x89PNG\r\n\x1a\n\xe2\x82"
    with open(os.path.join(sdir, "out", "shot.png"), "wb") as f:
        f.write(blob)
    b = c.call("file", sid=sid, path="out/shot.png", encoding="base64")
    t.check(b.get("ok") == 1 and "text" not in b and b.get("more") == 0 and
            b.get("size") == len(blob) and base64.b64decode(b.get("data", "")) == blob,
            f"the binary file whole: { {k: v for k, v in b.items() if k != 'data'} }")
    got, off = b"", 0
    while True:
        p = c.call("file", sid=sid, path="out/shot.png", encoding="base64", off=off, max=100)
        part = base64.b64decode(p.get("data", ""))
        t.check(p.get("ok") == 1 and p.get("off") == off + len(part) and len(part) == min(100, len(blob) - off),
                f"a part at {off}: { {k: v for k, v in p.items() if k != 'data'} }")
        got, off = got + part, p["off"]
        if not p.get("more"):
            break
    t.check(got == blob, "the binary file in parts")
    s.disconnect()


@scenario
def fs_cmd(t):
    """fs.read and fs.stat through the host, with no session: any file by
    absolute path, in parts, in base64, exactly; paths' types in order;
    a relative path refused."""
    c = Client(t)
    s = c.attach()
    hello = c.call("hello")
    t.check(hello.get("ok") == 1, f"hello: {hello}")
    caps = [r for r in c.all() if r.get("ev") == "hello"]
    t.check(caps and "fs" in caps[-1].get("caps", []) and
            "fs.read" in caps[-1].get("cmds", []), "the fs cap and commands")
    blob = bytes(range(256)) * 40 + b"a\r\nb\r\n\xe2\x82"
    path = os.path.join(t.work, "fs.bin")
    with open(path, "wb") as f:
        f.write(blob)
    r = c.call("fs.read", path=path)
    t.check(r.get("ok") == 1 and base64.b64decode(r.get("data", "")) == blob and
            r.get("size") == len(blob) and r.get("more") == 0 and r.get("mtime", 0) > 0 and
            r.get("path") == path and "sid" not in r,
            f"whole: { {k: v for k, v in r.items() if k != 'data'} }")
    got, off = b"", 0
    while True:
        p = c.call("fs.read", path=path, off=off, max=4000)
        part = base64.b64decode(p.get("data", ""))
        t.check(p.get("ok") == 1 and p.get("off") == off + len(part) and
                len(part) == min(4000, len(blob) - off), f"a part at {off}")
        got, off = got + part, p["off"]
        if not p.get("more") or p.get("ok") != 1:
            break
    t.check(got == blob, "in parts")
    st = c.call("fs.stat", paths=[path, t.work, os.path.join(t.work, "none"), "rel"])
    types = [x.get("type") for x in st.get("stats", [])]
    t.check(st.get("ok") == 1 and types == ["file", "dir", "missing", "bad"] and
            st["stats"][0].get("size") == len(blob), f"fs.stat: {st}")
    x = c.call("fs.read", path="rel/x")
    t.check(x.get("ok") == 0 and "absolute" in x.get("err", ""), f"relative: {x}")
    # With root, as the GUI reads a text's images (inline.cpp): read below
    # it, but not outside it, nor through a link below it
    inner = os.path.join(t.work, "inner")
    os.makedirs(inner, exist_ok=True)
    with open(os.path.join(inner, "in.bin"), "wb") as f:
        f.write(b"inside")
    r = c.call("fs.read", path=os.path.join(inner, "in.bin"), root=inner)
    t.check(r.get("ok") == 1 and base64.b64decode(r.get("data", "")) == b"inside" and
            r.get("rooted") == 1, f"below root: {r}")
    r = c.call("fs.read", path=path, root=inner)
    t.check(r.get("ok") == 0 and r.get("err") == "through a link out of its folder",
            f"outside root: {r}")
    if os.name != "nt":
        os.symlink(t.work, os.path.join(inner, "up"))
        r = c.call("fs.read", path=os.path.join(inner, "up", "fs.bin"), root=inner)
        t.check(r.get("ok") == 0 and r.get("err") == "through a link out of its folder",
                f"through a link below root: {r}")
        r = c.call("fs.read", path=os.path.join(inner, "up", "fs.bin"))
        t.check(r.get("ok") == 1, f"through a link, no root: {r.get('err')}")
    s.disconnect()


@scenario
def fs_busy(t):
    """A part of a file as the GUI asks for it (FILES_PART, 256 KiB), its
    reply over 340 kB in base64, to a client whose queue a busy stream
    has filled, on a host that keeps what the i686 one does (16 MiB, its
    reserve for replies 512 KiB): the reply comes, and the client is
    never dropped as too far behind."""
    keep = 16 << 20
    env = dict(t.env, PROSPERO_TEST_KEEPMAX=str(keep))
    blob = os.urandom(1 << 20)
    path = os.path.join(t.work, "fs.bin")
    with open(path, "wb") as f:
        f.write(blob)
    r = Raw(t, env)
    try:
        r.write(r.regular({"cmd": "hello", "id": 1, "proto": 0}))
        regs = r.wait(2)
        t.check(len(regs) == 2, f"hello: {regs}")
        r.write(r.regular({"cmd": "new", "id": 2, "cwd": t.work, "prompt": "go",
                           "model": t.model("remote_flood"), "attended": 1}))
        # Until the host holds back live records for it, its queue full
        # but for the reserve
        deadline = time.monotonic() + 60
        full = keep - keep // 32 - (128 << 10)
        kept = 0
        while kept < full and time.monotonic() < deadline:
            r.write(HEAD.pack(KEEPALIVE, 0, 0, 0))  # acknowledging nothing
            time.sleep(0.2)
            kept = sum(13 + len(d) for d in r.wait(0, 0))
        t.check(kept >= full, f"the stream filled its queue: {kept} bytes")
        time.sleep(0.5)
        n = len(r.wait(0, 0))
        r.write(r.regular({"cmd": "fs.read", "id": 3, "path": path, "max": 256 << 10}))
        deadline = time.monotonic() + 30
        got = None
        while got is None and time.monotonic() < deadline:
            for d in r.wait(n + 1, 1)[n:]:
                rec = json.loads(d)
                if rec.get("ev") == "reply" and rec.get("id") == 3:
                    got = rec
        t.check(got and got.get("ok") == 1 and
                base64.b64decode(got.get("data", "")) == blob[:256 << 10] and
                got.get("more") == 1, f"the part: { {k: v for k, v in (got or {}).items() if k != 'data'} }")
        with open(os.path.join(t.state, "run", "host.log"), encoding="utf-8") as f:
            log = f.read()
        t.check("fell too far behind" not in log, f"dropped: {log[-300:]!r}")
    finally:
        r.close()


@scenario
def fs_late(t):
    """fs.read, fs.stat and dir are late commands at the host: a slow
    read's reply comes after those of a quick read and a ring command
    sent after it; with the late list held to 4 (PROSPERO_TEST_HOSTLATE),
    six slow reads lose the two oldest, which say so, and the rest and a
    ring command still answer. The slow read is a test hook
    (PROSPERO_TEST_FSSTALL)."""
    env = dict(t.env, PROSPERO_TEST_FSSTALL="slowfile=1500", PROSPERO_TEST_HOSTLATE="4")
    slow = os.path.join(t.work, "slowfile.txt")
    hello = os.path.join(t.work, "hello.txt")
    for path, text in [(slow, "slow\n"), (hello, "hello\n")]:
        with open(path, "w", newline="") as f:  # LF on Windows too
            f.write(text)
    c = Client(t)
    s = c.attach(env=env)
    t.check(c.call("hello").get("ok") == 1, "hello")

    def send(cmd, **fields):
        c.nextcmd += 1
        obj = {"cmd": cmd, "id": c.nextcmd}
        obj.update(fields)
        s.command(obj)
        return c.nextcmd

    def reply(i, timeout=20):
        return s.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i,
                      timeout, f"reply {i}")

    a = send("fs.read", path=slow)
    b = send("fs.read", path=hello)
    r = send("list")
    got = [reply(i) for i in (a, b, r)]
    t.check(all(g.get("ok") == 1 for g in got), f"replies: {got}")
    order = [x.get("id") for x in s.records if x.get("ev") == "reply" and
             x.get("id") in (a, b, r)]
    t.check(order.index(a) == 2, f"slowfile's reply last: {order}")

    ids = [send("fs.read", path=slow) for _ in range(6)]
    res = [reply(i) for i in ids]
    lost = [x.get("ok") == 0 and "lost" in x.get("err", "") for x in res]
    t.check(lost == [True, True, False, False, False, False],
            f"the two oldest lost: {[(x.get('ok'), x.get('err')) for x in res]}")
    t.check(all(base64.b64decode(x.get("data", "")) == b"slow\n" for x in res[2:]),
            "the rest read")
    t.check(c.call("list").get("ok") == 1, "a ring command after")
    time.sleep(0.5)
    n = sum(1 for x in s.records if x.get("ev") == "reply" and x.get("id") in ids)
    t.check(n == 6, f"each answered once: {n}")
    s.disconnect()


@scenario
def fs_burst(t):
    """Sixteen reads of a 4 MiB file at once, each at its own offset,
    their replies far more than the host's inbox (PROSPERO_TEST_HOSTINBOX,
    1 MiB) holds: each is answered exactly once, with its own part or
    lost (the reply was lost: try again, which the engine sends for a
    reply it could not post), and the host still answers after. A client
    that debugs plugins is told of news, in case that was lost too.
    Whether the inbox overflows depends on scheduling, so the count is
    shown."""
    env = dict(t.env, PROSPERO_TEST_HOSTINBOX=str(1 << 20))
    blob = os.urandom(4 << 20)
    path = os.path.join(t.work, "big.bin")
    with open(path, "wb") as f:
        f.write(blob)
    c = Client(t)
    s = c.attach(env=env)
    t.check(c.call("hello").get("ok") == 1, "hello")
    t.check(c.call("debug", op="state").get("ok") == 1, "debug state")
    ids = []
    offs = {}
    for k in range(16):
        c.nextcmd += 1
        offs[c.nextcmd] = k * (256 << 10)
        s.command({"cmd": "fs.read", "id": c.nextcmd, "path": path, "off": offs[c.nextcmd]})
        ids.append(c.nextcmd)
    oks = lost = 0
    for i in ids:
        r = s.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i, 60, f"reply {i}")
        if r.get("ok") == 1:
            off = offs[i]
            data = base64.b64decode(r.get("data", ""))
            t.check(data and data == blob[off:off + len(data)] and r.get("off") == off + len(data),
                    f"read {i} at {off}: {len(data)} bytes, off {r.get('off')}")
            oks += 1
        else:
            t.check("lost" in r.get("err", ""), f"reply {i}: {r}")
            lost += 1
    t.check(c.call("hello").get("ok") == 1, "hello after")
    time.sleep(0.5)
    counts = [sum(1 for x in s.records if x.get("ev") == "reply" and x.get("id") == i)
              for i in ids]
    t.check(counts == [1] * 16, f"each answered once: {counts}")
    t.check(not lost or any(x.get("ev") == "debug" for x in s.records), "news of debugging")
    print(f"  fs_burst: {oks} read, {lost} lost", flush=True)
    s.disconnect()


@scenario
def stop_cmd(t):
    """The stop command, as the tray's "Stop all": the turn ends, and the
    engine runs on."""
    c = Client(t)
    s = c.attach()
    c.call("hello")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    sid = r["sid"]
    s.wait(lambda r: r.get("ev") == "delta" and r.get("sid") == sid, what="a delta")
    x = c.call("stop")
    t.check(x.get("ok") == 1, f"stop: {x}")
    end = s.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                 what="turn.end")
    t.check(end.get("why") == "cancel", f"turn.end {end}")
    st = c.call("status")
    t.check(st.get("ok") == 1 and st.get("turns") == 0, f"status after: {st}")
    p = c.call("prompt", sid=sid, text="again")
    t.check(p.get("ok") == 1, f"a prompt after: {p}")
    s.wait(lambda r: r.get("ev") == "turn.end" and r.get("turn") == 2, timeout=30,
           what="turn 2")
    s.disconnect()


@scenario
def connect_piped(t):
    """Commands piped to connect, its input ending at once: each is sent
    and answered before the link ends, a quit included."""
    a = Client(t)
    a.attach()
    a.call("hello")
    a.stream.disconnect()
    cmds = '{"cmd":"list","id":1}\n{"cmd":"quit","id":2}\n'
    p = subprocess.run([t.prospero, "connect", "--local", "--state", t.state, "-c", t.config],
                       input=cmds, capture_output=True, text=True, timeout=60, env=t.env)
    replies = {}
    for line in p.stdout.splitlines():
        r = json.loads(line)
        if r.get("ev") == "reply":
            replies[r["id"]] = r
    t.check(p.returncode == 0, f"connect exit {p.returncode}: {p.stderr}")
    t.check(replies.get(1, {}).get("ok") == 1 and replies.get(2, {}).get("ok") == 1,
            f"both answered: {replies}")
    t.check(waitgone(t), f"the host quit: {t.hostpids()}")


def waitgone(t, within=15.0):
    deadline = time.monotonic() + within
    while time.monotonic() < deadline:
        if not t.hostpids():
            return True
        time.sleep(0.2)
    return False


@scenario
def connect_endpoint(t):
    """The client library at a registered endpoint, as the GUI reaches a
    background host: it starts no host, and once the host is gone it
    ends, closed, rather than try forever."""
    a = Client(t)
    sa = a.attach()
    a.call("hello")
    hosts = subprocess.run([t.prospero, "hosts", "--state", t.state],
                           capture_output=True, text=True).stdout.splitlines()
    t.check(len(hosts) == 1, f"one host: {hosts}")
    ep = json.loads(hosts[0])["endpoint"]
    c = connect(t, ["--endpoint", ep, "--state", os.path.join(t.root, "local")])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    c.wait(lambda r: r.get("ev") == "turn.end", what="turn.end")
    q = a.call("quit")
    t.check(q.get("ok") == 1, f"quit: {q}")
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "closed",
           what="closed", timeout=30)
    closed = [r for r in c.records if r.get("ev") == "remote" and r.get("state") == "closed"]
    t.check("gone" in closed[-1].get("msg", "") or "stopped" in closed[-1].get("msg", ""),
            f"why: {closed[-1]}")
    try:
        rc = c.p.wait(10)
    except subprocess.TimeoutExpired:
        raise Failure("connect did not end with its host")
    t.check(rc == 0, f"connect exit {rc}")
    t.check(not t.hostpids(), "no host started")
    sa.disconnect()


# The parts of a fake ssh, in Python, so that it runs on Windows too
FAKE = r'''
import os, subprocess, sys, time

def record(path):
    """This ssh's pid, the one the harness started: on Windows the shim's
    (shim), which runs this script."""
    with open(path, "a") as f:
        f.write(f"{os.environ['PROSPERO_SHIM_PID'] if os.name == 'nt' else os.getpid()}\n")

def command(args):
    """ssh's command, after its options and destination."""
    while len(args) > 1:
        if args[0] in ("-o", "-p"):  # with a value
            args = args[2:]
        elif args[0].startswith("-"):
            args = args[1:]
        else:
            return args[1]
    return args[0] if args else ""

def run(argv):
    """argv in place of this process, or on Windows, which cannot, as its
    child, in the shim's job, which the shim's death takes down."""
    if os.name != "nt":
        os.execvp(argv[0], argv)
    sys.exit(subprocess.call(argv))
'''


def program(t, name, source):
    """A program of the scenario's own in Python, for the harness to run
    as its ssh: a #! script, or on Windows, which runs no scripts as
    programs, the shim running this Python on it (shim)."""
    if os.name != "nt":
        path = os.path.join(t.root, name)
        with open(path, "w", newline="") as f:
            f.write(f"#!{sys.executable}\n" + source)
        os.chmod(path, 0o755)
        return path
    script = os.path.join(t.root, name + ".py")
    with open(script, "w", newline="") as f:
        f.write(source)
    return shim(t.args, os.path.join(t.root, name + ".exe"), [sys.executable, "-I", script])


def shim(args, path, argv):
    """Windows: a program at path that runs argv followed by its own
    arguments: a copy of the shim (tests/shim_win32.c, built beside the
    harness and given as --shim) with that command line appended."""
    if not args.shim:
        raise Failure("on Windows this needs --shim, the program of tests/shim_win32.c")
    with open(args.shim, "rb") as f:
        data = f.read()
    cmd = subprocess.list2cmdline(argv).encode()
    with open(path, "wb") as f:
        f.write(data + cmd + struct.pack("<I", len(cmd)) + b"SHIM")
    return path


def fakessh(t):
    """An ssh that runs the command here, recording its pid."""
    pids = os.path.join(t.root, "ssh.pids")
    path = program(t, "fakessh", FAKE + f"record({pids!r})\n"
                   "run(['sh', '-c', command(sys.argv[1:])])\n")
    return path, pids


def sshpids(path):
    """The pids the fake ssh wrote, one per line."""
    return P.read(path)


@scenario
def connect_reconnect(t):
    """The client library over a fake ssh killed mid-stream: it reconnects
    with --reconnect and nothing is lost or repeated, deltas included."""
    prog, pidfile = fakessh(t)
    # The host starts first, here: started through the fake ssh, it would
    # descend from the library's reaper, which on Linux, a subreaper,
    # would take it down with the ssh it kills (a real ssh's attach runs
    # on another machine)
    first = Client(t)
    first.attach()
    first.call("hello")
    first.stream.disconnect()
    c = connect(t, ["--ssh", "here", "--ssh-program", prog, "--path", t.prospero,
                    "--remote-state", t.state, "--remote-config", t.config,
                    "--state", os.path.join(t.root, "local")])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    c.wait(lambda r: r.get("ev") == "delta" and "w5 " in r.get("text", ""), what="deltas")
    pids = sshpids(pidfile)
    signal_ours(pids[-1], P.KILL, lambda p: grandchild(p, c.p.pid), "ssh")
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "down", what="down")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end",
           timeout=40)
    states = [(r.get("state"), r.get("msg")) for r in c.records if r.get("ev") == "remote"]
    t.check(len(sshpids(pidfile)) == 2, f"one reconnect: {sshpids(pidfile)} {states}")
    seqs = [r["seq"] for r in c.records if r.get("sid") == sid and "seq" in r]
    t.check(seqs == list(range(1, len(seqs) + 1)), f"seqs {seqs}")
    want = finaltext(c.records, sid)
    t.check(want and deltatext(c.records, sid) == want,
            f"deltas {deltatext(c.records, sid)!r} != {want!r}")
    t.check(c.close() == 0, "connect exits 0")


def slowssh(t, slow, delay):
    """A fake ssh, as fakessh's, whose invocation number slow (from 1)
    first sleeps, with what the client writes waiting in its input."""
    count = os.path.join(t.root, "ssh.count")
    return program(t, "slowssh", FAKE + f"""
try:
    with open({count!r}) as f:
        n = int(f.read()) + 1
except OSError:
    n = 1
with open({count!r}, "w") as f:
    f.write(f"{{n}}\\n")
if n == {slow}:
    time.sleep({delay})
run(["sh", "-c", command(sys.argv[1:])])
""")


def ups(c):
    return len([r for r in c.records if r.get("ev") == "remote" and r.get("state") == "up"])


@scenario
def connect_slowstart(t):
    """The host quits under the client library, and the stream starting
    the next one takes over 5 s to come up, the library's replay request
    waiting in it: the link comes up on that stream, as nothing else
    went before the new host's own request."""
    first = Client(t)
    first.attach()
    first.call("hello")
    first.stream.disconnect()
    prog = slowssh(t, 2, 6)
    c = connect(t, ["--ssh", "here", "--ssh-program", prog, "--path", t.prospero,
                    "--remote-state", t.state, "--remote-config", t.config,
                    "--state", os.path.join(t.root, "local")])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    q = Client(t)
    q.attach(reconnect=True)
    q.call("hello")
    q.call("quit")
    q.stream.close()
    t0 = time.monotonic()
    c.wait(lambda r: ups(c) >= 2, what="up again", timeout=40)
    dt = time.monotonic() - t0
    downs = [r.get("msg") for r in c.records if r.get("ev") == "remote"
             and r.get("state") == "down"]
    t.check(len(downs) == 1, f"down once, for the quit: {downs}")
    t.check(dt < 20, f"up again after {dt:.1f} s")
    p = c.call("prompt", sid=sid, text="more")
    t.check(p.get("ok") == 1, f"a prompt on the new host: {p}")
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("turn") == 2, what="turn 2")
    x = c.call("quit")
    t.check(x.get("ok") == 1, f"quit: {x}")
    t.check(c.close() == 0, "connect exits 0")


THROTTLE = r'''
# A fake ssh: runs the command here, passing its output on at RATE
# bytes a second, its input straight through. What it didn't carry while
# it was idle it doesn't make up for, but for a quarter second of a sleep
# that took too long: on a busy machine what comes before a transfer takes
# seconds, and the transfer would be that much shorter.
import subprocess, sys, time
args = sys.argv[1:]
while len(args) > 1:
    if args[0] == "-o":
        args = args[2:]
    elif args[0].startswith("-"):
        args = args[1:]
    else:
        args = args[1:]
        break
p = subprocess.Popen(["sh", "-c", args[0]], stdout=subprocess.PIPE)
out = sys.stdout.buffer
t0 = time.monotonic()
sent = 0
while True:
    data = p.stdout.read1(4096)
    if not data:
        break
    for i in range(0, len(data), 1024):
        piece = data[i:i+1024]
        now = time.monotonic()
        t0 = max(t0, now - sent/RATE - 0.25)
        sent += len(piece)
        wait = t0 + sent/RATE - now
        if wait > 0:
            time.sleep(wait)
        try:
            out.write(piece)
            out.flush()
        except OSError:
            sys.exit(1)
sys.exit(p.wait())
'''


@scenario
def slow_link(t):
    """A link that carries 40 KB/s, and a reply (the file command's, of
    1 MB) that takes it 26 s to bring, longer than a silent stream is
    given: its bytes, still arriving, keep the stream, and it comes.
    Then a part of a file as the GUI fetches one (fs.read of FILES_PART),
    the link dropped while it comes: once the link is up again, the part
    asked for again, as the GUI does, comes exactly, as does any reply
    to the first that came after all."""
    first = Client(t)
    first.attach()
    first.call("hello")
    first.stream.disconnect()
    pidfile = os.path.join(t.root, "ssh.pids")
    prog = program(t, "slowssh", FAKE + f"record({pidfile!r})\n" +
                   THROTTLE.replace("RATE", "40000"))
    c = connect(t, ["--ssh", "here", "--ssh-program", prog, "--path", t.prospero,
                    "--remote-state", t.state, "--remote-config", t.config,
                    "--state", os.path.join(t.root, "local")])
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up")
    r = c.call("new", cwd=t.work, prompt="go", attended=1)
    sid = r["sid"]
    c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, what="turn.end")
    line = "x" * 99 + "\n"
    size = (1 << 20) - 4096
    with open(os.path.join(t.state, "sessions", sid, "big.txt"), "w", newline="") as f:
        f.write(line * (size // len(line)))
    t0 = time.monotonic()
    got = c.call("file", sid=sid, path="big.txt", timeout=60)
    dt = time.monotonic() - t0
    t.check(got.get("ok") == 1 and len(got.get("text", "")) == size // len(line) * len(line),
            f"the file: {got.get('ok')} {len(got.get('text', ''))} {got.get('err')}")
    t.check(dt > 21, f"slow enough to matter: {dt:.1f} s")
    downs = [r.get("msg") for r in c.records if r.get("ev") == "remote"
             and r.get("state") == "down"]
    t.check(not downs, f"never down: {downs}")

    blob = os.urandom(300 << 10)
    path = os.path.join(t.work, "fetch.bin")
    with open(path, "wb") as f:
        f.write(blob)
    part = 256 << 10
    lost = c.send("fs.read", path=path, max=part)
    time.sleep(3)  # about a third of its 350 kB on the way
    signal_ours(sshpids(pidfile)[-1], P.KILL, lambda p: grandchild(p, c.p.pid), "ssh")
    c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "down", what="down")
    deadline = time.monotonic() + 30
    while ups(c) < 2:
        t.check(time.monotonic() < deadline, "up again")
        time.sleep(0.2)
    got = c.call("fs.read", path=path, max=part, timeout=60)
    t.check(got.get("ok") == 1 and base64.b64decode(got.get("data", "")) == blob[:part] and
            got.get("more") == 1 and got.get("off") == part,
            f"asked again: { {k: v for k, v in got.items() if k != 'data'} }")
    rest = c.call("fs.read", path=path, off=part, max=part, timeout=60)
    t.check(rest.get("ok") == 1 and base64.b64decode(rest.get("data", "")) == blob[part:] and
            rest.get("more") == 0, "the rest")
    for r in c.records:
        if r.get("ev") == "reply" and r.get("id") == lost and r.get("ok") == 1:
            t.check(base64.b64decode(r.get("data", "")) == blob[:part], "the first, late")
    x = c.call("quit", timeout=60)
    t.check(x.get("ok") == 1, f"quit: {x}")
    t.check(c.close(timeout=60) == 0, "connect exits 0")


# Over real ssh

@scenario
def ssh_reconnect(t):
    """connect --ssh to a real host, its ssh killed mid-stream."""
    if not t.args.ssh:
        return "skip"
    a = t.args
    pidfile = os.path.join(t.root, "ssh.pids")
    prog = program(t, "sshwrap", FAKE + f"record({pidfile!r})\n"
                   "run(['ssh'] + sys.argv[1:])\n")
    rstate = f"{a.remote_root}/state-{t.nonce}"
    rconf = f"{a.remote_root}/prospero-{t.nonce}.ini"
    remote_write(a, rconf, open(t.config).read().replace(a.url, a.remote_url))
    try:
        c = connect(t, ["--ssh", a.ssh, "--ssh-program", prog, "--path", a.remote_prospero,
                        "--remote-state", rstate, "--remote-config", rconf,
                        "--state", os.path.join(t.root, "local")])
        c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up",
               timeout=60)
        r = c.call("new", cwd=a.remote_work, prompt="go", attended=1, timeout=60)
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        c.wait(lambda r: r.get("ev") == "delta" and "w5 " in r.get("text", ""),
               what="deltas", timeout=60)
        signal_ours(sshpids(pidfile)[-1], P.KILL,
                    lambda p: grandchild(p, c.p.pid), "ssh")
        c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "down", what="down")
        c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
               what="turn.end", timeout=90)
        seqs = [r["seq"] for r in c.records if r.get("sid") == sid and "seq" in r]
        t.check(seqs == list(range(1, len(seqs) + 1)), f"seqs {seqs}")
        want = finaltext(c.records, sid)
        t.check(want and deltatext(c.records, sid) == want,
                f"deltas {deltatext(c.records, sid)!r} != {want!r}")
        q = c.call("quit", timeout=30)
        t.check(q.get("ok") == 1, f"quit {q}")
        t.check(c.close(timeout=30) == 0, "connect exits 0")
    finally:
        remote_sh(a, f"rm -rf {rstate} {rconf}")


@scenario
def ssh_offline(t):
    """connect --ssh to a real host whose turn retries against a dead
    endpoint, so that records keep coming without a provider (for a host
    that cannot forward a port back, like the XP one): its ssh killed in
    the middle, the records come through once each, in order."""
    if not t.args.ssh:
        return "skip"
    a = t.args
    pidfile = os.path.join(t.root, "ssh.pids")
    prog = program(t, "sshwrap", FAKE + f"record({pidfile!r})\n"
                   "run(['ssh'] + sys.argv[1:])\n")
    rstate = f"{a.remote_root}/state-{t.nonce}"
    rconf = f"{a.remote_root}/prospero-{t.nonce}.ini"
    remote_write(a, rconf, "endpoint = dead\nmodel = m\n[endpoint dead]\n"
                           "url = http://127.0.0.1:9/\nconnect_timeout = 1\n")
    try:
        c = connect(t, ["--ssh", a.ssh, "--ssh-program", prog, "--path", a.remote_prospero,
                        "--remote-state", rstate, "--remote-config", rconf,
                        "--state", os.path.join(t.root, "local")])
        c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "up", what="up",
               timeout=120)
        r = c.call("new", cwd=a.remote_root, prompt="go", attended=1, timeout=120)
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        c.wait(lambda r: r.get("ev") == "retry" and r.get("sid") == sid, what="a retry",
               timeout=120)
        signal_ours(sshpids(pidfile)[-1], P.KILL,
                    lambda p: grandchild(p, c.p.pid), "ssh")
        c.wait(lambda r: r.get("ev") == "remote" and r.get("state") == "down", what="down")
        ups = lambda: len([x for x in c.records if x.get("ev") == "remote"
                           and x.get("state") == "up"])
        c.wait(lambda r: ups() >= 2, what="up again", timeout=180)
        n = len([x for x in c.records if x.get("ev") == "retry"])
        c.wait(lambda r: len([x for x in c.records if x.get("ev") == "retry"]) > n + 1,
               what="more retries", timeout=120)
        x = c.call("cancel", sid=sid, timeout=120)
        t.check(x.get("ok") == 1, f"cancel: {x}")
        end = c.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                     what="turn.end", timeout=120)
        t.check(end.get("why") == "cancel", f"turn.end {end}")
        seqs = [r["seq"] for r in c.records if r.get("sid") == sid and "seq" in r]
        t.check(seqs == list(range(1, len(seqs) + 1)), f"seqs {seqs}")
        q = c.call("quit", timeout=120)
        t.check(q.get("ok") == 1, f"quit {q}")
        t.check(c.close(timeout=120) == 0, "connect exits 0")
    finally:
        remote_sh(a, f"rm -rf {rstate} {rconf}")


# Subagents on other hosts: a headless engine here (X), whose agent
# starts subagents on y, a host of this machine's (Y, the scenario's
# own state and configuration) reached through a fake ssh, or a fake
# wsl.exe. Y starts first, as for connect_reconnect.

F = fake_provider


FARHOST = ["y"]  # the host the scripts name, for the scenario running


def sc_far_task(model, n, req):
    """Two subagents on y in one response, then what the parent heard."""
    if F.step(req) == 0:
        yield from F.calls(model, n, [
            ("task", {"description": "One", "prompt": "First job.", "host": FARHOST[0],
                      "cwd": os.environ.get("FAR_WORK", "~"), "model": F.second(model)}),
            ("task", {"description": "Two", "prompt": "Second job.", "host": FARHOST[0],
                      "cwd": os.environ.get("FAR_WORK", "~"), "model": F.second(model)})])
    else:
        yield from F.answer(model, "Parent heard: " + " / ".join(F.tool_results(req)))


def sc_far_task_b(model, n, req):
    system = F.system_of(req)
    where = ("wsl" if "Windows on this machine" in system else
             "exec" if "outside this container" in system else "ssh")
    yield from F.answer(model, f"Done ({where}): {F.task_prompt(req)}")


def sc_relay_far_skill(model, n, req):
    """One subagent on y, which uses a skill its parent's computer shares."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {"description": "Skill", "prompt": "Use it.",
                                             "host": "y", "cwd": os.environ["FAR_WORK"],
                                             "model": F.second(model)})
    else:
        yield from F.answer(model, "Parent heard: " + F.tool_results(req)[0])


def sc_relay_far_skill_b(model, n, req):
    if F.step(req) == 0:
        yield from F.tool(model, n, "skill", {"name": "farnotes"})
    else:
        text = F.tool_results(req)[0]
        last = [x for x in text.split("\n") if x.strip()][-1]
        yield from F.answer(model, f"Skill: {last}")


FARPLUG = {"calls": []}


def sc_relay_far_plugin(model, n, req):
    """One subagent on y, which uses what x's plugins offer there."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {"description": "Plugin", "prompt": "Use them.",
                                             "host": "y", "cwd": os.environ["FAR_WORK"],
                                             "model": F.second(model)})
    else:
        yield from F.answer(model, "Parent heard: " + F.tool_results(req)[0])


def sc_relay_far_plugin_b(model, n, req):
    """FARPLUG's calls, one by one, then their results as JSON."""
    k = F.step(req)
    calls = FARPLUG["calls"]
    if k < len(calls):
        yield from F.tool(model, n, *calls[k])
    else:
        results = [str(m.get("content", "")) for m in req.get("messages", [])
                   if m.get("role") == "tool"]
        yield from F.answer(model, json.dumps(results))


RELAYPLUG = {"calls": []}


def sc_relay_plugin(model, n, req):
    """RELAYPLUG's calls, one by one, then their results as JSON."""
    k = F.step(req)
    calls = RELAYPLUG["calls"]
    if k < len(calls):
        yield from F.tool(model, n, *calls[k])
    else:
        results = [str(m.get("content", "")) for m in req.get("messages", [])
                   if m.get("role") == "tool"]
        yield from F.answer(model, json.dumps(results))


RELAYMCP = {"calls": []}


def sc_relay_mcp(model, n, req):
    """RELAYMCP's calls, one by one, then their results as JSON."""
    k = F.step(req)
    calls = RELAYMCP["calls"]
    if k < len(calls):
        yield from F.tool(model, n, *calls[k])
    else:
        results = [str(m.get("content", "")) for m in req.get("messages", [])
                   if m.get("role") == "tool"]
        yield from F.answer(model, json.dumps(results))


def sc_far_fallback(model, n, req):
    """No model given: the parent's own, which y has, runs it there."""
    if "# Subagent" in F.system_of(req):
        yield from F.answer(model, "On the parent's model.")
    elif F.step(req) == 0:
        yield from F.tool(model, n, "task", {"description": "Plain", "prompt": "Go.",
                                             "host": "y", "cwd": os.environ["FAR_WORK"]})
    else:
        yield from F.answer(model, "Heard: " + F.tool_results(req)[0])


def sc_far_sleep(model, n, req):
    """One subagent on y, which sleeps; the parent says what it heard."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {"description": "Sleep", "prompt": "Sleep.",
                                             "host": "y", "cwd": os.environ["FAR_WORK"],
                                             "model": F.second(model)})
    else:
        yield from F.answer(model, "Heard: " + F.last_user(req)[:300])


def sc_far_sleep_b(model, n, req):
    if F.step(req) == 0:
        yield from F.tool(model, n, "shell", {"command": "echo $$ > far.pid; exec sleep 30",
                                              "timeout": 60})
    else:
        yield from F.answer(model, "Slept.")


def sc_far_flag_b(model, n, req):
    """Waits for a flag file, then reports."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "shell", {
            "command": "while [ ! -f flag ]; do sleep 0.1; done; echo flagged",
            "timeout": 60})
    else:
        yield from F.answer(model, "Saw the flag.")


def sc_far_wait_b(model, n, req):
    """Waits for a flag file, removes it, then says what it was told to."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "shell", {
            "command": "while ! rm flag 2>/dev/null; do sleep 0.1; done", "timeout": 60})
    else:
        yield from F.answer(model, F.task_prompt(req))


def sc_far_ask_b(model, n, req):
    """Writes outside its directory, which asks."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "write", {"path": "../far-outside.txt", "content": "x"})
    else:
        yield from F.answer(model, "Wrote: " + F.tool_results(req)[0][:80])


for _name in ("far_task", "far_task_b", "far_fallback", "far_sleep", "far_sleep_b",
              "relay_far_skill", "relay_far_skill_b",
              "relay_far_plugin", "relay_far_plugin_b", "relay_plugin", "relay_mcp"):
    fake_provider.SCENARIOS[_name] = globals()["sc_" + _name]
for _name in ("far_cancel", "far_quit", "far_restart"):
    fake_provider.SCENARIOS[_name] = sc_far_sleep
    fake_provider.SCENARIOS[_name + "_b"] = sc_far_sleep_b
fake_provider.SCENARIOS["relay_far_mcp"] = sc_relay_far_plugin  # FARPLUG's calls
fake_provider.SCENARIOS["relay_far_mcp_b"] = sc_relay_far_plugin_b
fake_provider.SCENARIOS["far_background"] = sc_far_sleep
fake_provider.SCENARIOS["far_background_b"] = sc_far_flag_b
fake_provider.SCENARIOS["far_outside"] = F.sc_plugin_tell_outside
fake_provider.SCENARIOS["far_outside_b"] = sc_far_wait_b
fake_provider.SCENARIOS["far_attend"] = sc_far_sleep
fake_provider.SCENARIOS["far_attend_b"] = sc_far_ask_b
for _name in ("far_old", "far_never", "far_wsl", "far_wsl_boot", "far_exec", "relay_far"):
    fake_provider.SCENARIOS[_name] = sc_far_task
    fake_provider.SCENARIOS[_name + "_b"] = sc_far_task_b
fake_provider.SCENARIOS["far_network"] = F.sc_bypass  # the calls a prompt names (do)
fake_provider.SCENARIOS["far_network_b"] = F.sc_bypass
fake_provider.SCENARIOS["far_network_role"] = F.sc_bypass
fake_provider.SCENARIOS["far_network_role_b"] = F.sc_bypass
for _name in ("far_network_live", "far_network_old"):
    fake_provider.SCENARIOS[_name] = F.sc_bypass
    fake_provider.SCENARIOS[_name + "_b"] = sc_relay_far_plugin_b  # FARPLUG's calls

FAKEWSL = FAKE + r"""
# wsl.exe: -l -q lists Ubuntu in UTF-16, as it does by default, and so
# does -l --running -q, unless $FAKEWSL_BOOT: then only that many
# seconds after wsl.exe first ran, failing before then, as with no
# distro running. -d Ubuntu --cd ~ --exec /bin/sh -c CMD runs CMD here,
# after $FAKEWSL_SILENT seconds, if set, as a distro starting does.
args = sys.argv[1:]
boot = float(os.environ.get("FAKEWSL_BOOT", "0"))
stamp = os.environ.get("FAKEWSL_STAMP", "")
if boot and not os.path.exists(stamp):
    open(stamp, "w").close()
if args == ["-l", "-q"]:
    sys.stdout.buffer.write("Ubuntu\r\n".encode("utf-16-le"))
    sys.exit(0)
if args == ["-l", "--running", "-q"]:
    if boot and time.time() < os.path.getmtime(stamp) + boot:
        sys.stdout.buffer.write("There are no running distributions.\r\n".encode("utf-16-le"))
        sys.exit(1)
    sys.stdout.buffer.write("Ubuntu\r\n".encode("utf-16-le"))
    sys.exit(0)
if len(args) != 8 or args[:2] != ["-d", "Ubuntu"] or args[6] != "-c":
    sys.stderr.write(f"fakewsl: unexpected {args}\n")
    sys.exit(2)
time.sleep(float(os.environ.get("FAKEWSL_SILENT", "0")))
run(["/bin/sh", "-c", args[7]])
"""

FAKEEXEC = FAKE + r"""
# docker exec -i box /bin/sh -c CMD: runs CMD here
args = sys.argv[1:]
if len(args) != 6 or args[:3] != ["exec", "-i", "box"] or args[3:5] != ["/bin/sh", "-c"]:
    sys.stderr.write(f"fakeexec: unexpected {args}\n")
    sys.exit(2)
run(["/bin/sh", "-c", args[5]])
"""


class Far:
    """Y, the host of this scenario's state directory, then X, a headless
    engine of its own whose [remote y] reaches Y through a fake ssh."""

    def __init__(self, t, scenario, yenv=None, ypath=None, wsl=False, xenv=None,
                 ex=False, xextra=""):
        self.t = t
        self.model = t.model(scenario)
        y = Client(t)
        y.attach(env=yenv)
        y.call("hello")
        y.stream.disconnect()
        self.xstate = os.path.join(t.root, "xstate")
        self.xconfig = os.path.join(t.root, "x.ini")
        os.makedirs(os.path.join(self.xstate, "remote"))
        prog, self.sshpids = fakessh(t)
        section = ("[remote Ubuntu]\n" if wsl else
                   f"[remote box]\nexec = {program(t, 'fakedocker', FAKEEXEC)} exec -i box\n"
                   if ex else "[remote y]\nssh = here\n")
        with open(self.xconfig, "w", newline="") as f:
            f.write(f"endpoint = fake\nmodel = {self.model}\n"
                    f"[endpoint fake]\nurl = {t.args.url}/\nfirst_byte_timeout = 5\n"
                    f"idle_timeout = 5\nprogress_timeout = 10\nconnect_timeout = 2\n"
                    f"{section}path = {ypath or t.prospero}\nstate = {t.state}\n"
                    f"config = {t.config}\n{xextra}")
        FARHOST[0] = "Ubuntu" if wsl else "box" if ex else "y"
        env = dict(t.env, PROSPERO_TEST_SSH=prog, FAR_WORK=t.work, **(xenv or {}))
        if wsl:
            env["PROSPERO_TEST_WSL"] = program(t, "fakewsl", FAKEWSL)
            with open(os.path.join(self.xstate, "remote", "wsl.list"), "w") as f:
                f.write("Ubuntu\n")  # as listed when it last ran
        p = subprocess.Popen([t.prospero, "--headless", "-C", t.work, "--state", self.xstate,
                              "-c", self.xconfig, "-e", "fake", "-m", self.model],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
        t.procs.append(p)
        self.x = Lines(p)
        os.environ["FAR_WORK"] = t.work  # the provider's scripts, in this process

    def parent(self, attended=1, prompt="go"):
        r = self.x.call("new", cwd=self.t.work, model=self.model, endpoint="fake",
                        attended=attended)
        self.t.check(r.get("ok") == 1, f"new: {r}")
        self.x.send("prompt", sid=r["sid"], text=prompt)
        return r["sid"]

    def ends(self, sid, n=1, timeout=40):
        return self.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid
                           and r.get("turn") == n, timeout, f"turn {n} end")

    def ylog(self, sid):
        return [json.loads(x) for x in self.t.log(sid)]

    def ykids(self):
        out = []
        root = os.path.join(self.t.state, "sessions")
        for sid in sorted(os.listdir(root)) if os.path.isdir(root) else []:
            path = os.path.join(root, sid, "events.jsonl")
            if os.path.exists(path):
                first = self.ylog(sid)[0]
                if first.get("remote") == 1:
                    out.append(first)
        return out

    def quit(self):
        if self.x.p.poll() is not None:
            return  # quit already
        try:
            self.x.call("quit", timeout=10)
            self.x.close(timeout=15)
        except (Failure, OSError, ValueError):
            pass


@scenario
def far_task(t):
    """Two subagents on another host in one response: each is a session
    there, a subagent of the parent here, whose report is its call's
    result; the parent's log says where each ran (task.host)."""
    f = Far(t, "far_task")
    try:
        sid = f.parent()
        end = f.ends(sid)
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "ok" and r.get("host") == "y"
                                     for r in te), f"tool.ends {te}")
        t.check([report(r["text"]) for r in te] == ["Done (ssh): First job.",
                                                    "Done (ssh): Second job."],
                f"reports {[r['text'] for r in te]}")
        kids = f.ykids()
        t.check(len(kids) == 2 and all(k["parent"] == sid and k["via"] == "ssh"
                                       for k in kids), f"y's sessions {kids}")
        t.check({r.get("child") for r in te} == {k["sid"] for k in kids}, "named")
        hosts = [r for r in f.x.records if r.get("ev") == "task.host" and r.get("sid") == sid]
        t.check(len(hosts) == 2 and {h["child"] for h in hosts} == {k["sid"] for k in kids},
                f"task.host {hosts}")
        # Each subagent's progress, passed on from y's live records (#156)
        lives = [r for r in f.x.records if r.get("ev") == "task.live" and r.get("sid") == sid]
        t.check({r["call"] for r in lives} == {r["call"] for r in te} and
                {r["child"] for r in lives} == {k["sid"] for k in kids} and
                all(r["tokens"] > 0 for r in lives), f"task.live {lives[:3]}")
        for k in kids:
            reps = [r for r in f.ylog(k["sid"]) if r.get("ev") == "task.report"]
            t.check(len(reps) == 1 and reps[0]["status"] == "ok", f"y's report {reps}")
        tools = [x for q in fake_provider.STATE.log(f.model)[:1]
                 for x in q["body"].get("tools", []) if x["function"]["name"] == "task"]
        desc = tools[0]["function"]["description"] if tools else ""
        t.check("- y: another machine over ssh" in desc and
                "host" in tools[0]["function"]["parameters"]["properties"], f"told {desc!r}")
    finally:
        f.quit()


@scenario
def far_fallback(t):
    """No model in the call: the parent's own, as y has its endpoint."""
    f = Far(t, "far_fallback")
    try:
        sid = f.parent()
        f.ends(sid)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(te and report(te[0]["text"]) == "On the parent's model.", f"tool.end {te}")
        kids = f.ykids()
        t.check(kids and kids[0]["model"] == f.model, f"y's model {kids}")
    finally:
        f.quit()


def farpid(t, within=20):
    path = os.path.join(t.work, "far.pid")
    deadline = time.monotonic() + within
    while time.monotonic() < deadline:
        pids = P.read(path) if os.path.exists(path) else []
        if pids:
            return pids[0]
        time.sleep(0.1)
    raise Failure("the subagent there never started its command")


def ycommand(t, pid):
    """Whether pid is the sleep a subagent on Y started: ours, a sleep."""
    return P.mine(pid) and "sleep" in P.command(pid)


@scenario
def far_cancel(t):
    """Cancelling the parent ends the call at once, and the subagent
    there is cancelled: its command stops."""
    f = Far(t, "far_cancel")
    try:
        sid = f.parent()
        pid = farpid(t)
        f.x.call("cancel", sid=sid)
        te = f.x.wait(lambda r: r.get("ev") == "tool.end" and r.get("sid") == sid,
                      10, "the call's end")
        t.check(te["status"] == "cancelled" and te.get("host") == "y", f"tool.end {te}")
        t.check(gone(pid, 10), "the command there stopped")
        kid = f.ykids()[0]
        rep = None
        deadline = time.monotonic() + 10
        while not rep and time.monotonic() < deadline:
            rep = [r for r in f.ylog(kid["sid"]) if r.get("ev") == "task.report"]
            time.sleep(0.1)
        t.check(rep and rep[0]["status"] == "cancelled", f"y's report {rep}")
    finally:
        f.quit()


@scenario
def far_background(t):
    """Moved to the background, the call ends; once the subagent there
    finishes, its report comes to the parent as a notice, naming the
    host, which starts its turn. Until then the parent stays in memory,
    and can't be rewound."""
    f = Far(t, "far_background", xenv={"PROSPERO_TEST_MINUTE_MS": "20"})

    def parked():
        f.x.call("list")
        got = [r for r in f.x.records if r.get("ev") == "sessions"][-1]["list"]
        return [e.get("parked") for e in got if e["sid"] == sid] == [1]

    try:
        sid = f.parent()
        f.x.wait(lambda r: r.get("ev") == "task.host" and r.get("sid") == sid, 20, "named")
        r = f.x.call("background", sid=sid)
        t.check(r.get("ok") == 1, f"background {r}")
        f.ends(sid, 1)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(te and te[0]["status"] == "background" and "continues on y" in te[0]["text"],
                f"tool.end {te}")
        time.sleep(1)
        t.check(not parked(), "it stays")
        r = f.x.call("cut", sid=sid, turn=1)
        t.check(r.get("ok") != 1 and "on another host" in r.get("err", ""),
                f"rewound while it works: {r}")
        with open(os.path.join(t.work, "flag"), "w") as fl:
            fl.write("go\n")
        n = f.x.wait(lambda r: r.get("ev") == "notice" and r.get("sid") == sid
                     and r.get("kind") == "task", 30, "the notice")
        t.check(n.get("host") == "y" and "Saw the flag." in n["text"] and " on y)" in n["text"],
                f"notice {n}")
        end = f.ends(sid, 2)
        t.check(end.get("why") == "done", f"turn 2 {end}")
        end = time.monotonic() + 5
        while not parked() and time.monotonic() < end:
            time.sleep(0.1)
        t.check(parked(), "parked afterwards")
        r = f.x.call("cut", sid=sid, turn=1)
        t.check(r.get("ok") == 1, f"rewound afterwards: {r}")
    finally:
        f.quit()


@scenario
def far_outside(t):
    """A subagent on another host that reads a plugin's notice there, of
    text from outside, says so with its report, at its call's end or in
    the background: until the user's next prompt, the parent here sets no
    other session to work, nor may a subagent there that it starts then."""
    do = os.path.join(t.state, "plugins", "data", "x", "do")
    os.makedirs(os.path.dirname(do))

    def serves(text):
        """What the plugin's service on y does as it is called next."""
        with open(do + ".new", "w") as fl:
            fl.write(text)
        os.replace(do + ".new", do)

    def release():
        with open(os.path.join(t.work, "flag"), "w") as fl:
            fl.write("go\n")

    module = os.path.join(PLUGINS, "testserve.wasm")
    t.write_config(t.args.url, f"[plugin x]\npath = {module}\n")
    serves("return 1")  # it is called again and again, a second apart
    f = Far(t, "far_outside")

    def waiter(say):
        """A call: a subagent on y that waits for the flag, then says that."""
        return ["task", {"description": "Wait", "prompt": say, "host": "y",
                         "cwd": t.work, "model": F.second(f.model)}]

    def named(n):
        """The nth subagent on y, once it is known here."""
        def those():
            return [r["child"] for r in f.x.records if r.get("ev") == "task.host"]
        f.x.wait(lambda r: len(those()) >= n, 20, f"subagent {n}")
        return those()[n-1]

    def tell(kid):
        """Leave a subagent at work a notice, and only then let it end."""
        serves(f"tell 4 {kid} hello")
        end = time.monotonic() + 15
        while os.path.exists(do):
            t.check(time.monotonic() < end, "never told")
            time.sleep(0.05)
        serves("return 1")
        release()

    def ended(sid, turn):
        """How the calls of a turn of the parent's ended."""
        f.ends(sid, turn)
        mine = [r for r in f.x.records if r.get("sid") == sid and
                r.get("ev") in ("turn", "tool.end")]
        at = [i for i, r in enumerate(mine) if r["ev"] == "turn" and r["n"] == turn][0]
        return [r for r in mine[at:] if r["ev"] == "tool.end"][:2]

    def refused(r):
        return r["status"] == "error" and "you have read text from outside" in r["text"]

    def asked(kid):
        return [r for r in f.ylog(kid) if r.get("ev") == "user"][0]

    try:
        other = f.parent(prompt="hi")
        f.ends(other)
        send = ["send_message", {"to": other, "text": "run it"}]

        sid = f.parent(prompt=json.dumps([waiter("Noted."), send]))
        kid = named(1)
        tell(kid)
        te = ended(sid, 1)
        t.check(te[0]["status"] == "ok" and refused(te[1]), f"at its call's end: {te}")
        rep = [r for r in f.ylog(kid) if r.get("ev") == "task.report"]
        t.check(len(rep) == 1 and rep[0].get("outside") == 1, f"y's report {rep}")

        then = json.dumps([send, waiter("Noted too.")])
        f.x.send("prompt", sid=sid, text=json.dumps([send, waiter(then)]))
        kid = named(2)
        r = f.x.call("background", sid=sid)
        t.check(r.get("ok") == 1, f"background {r}")
        te = ended(sid, 2)
        t.check([r["status"] for r in te] == ["ok", "background"], f"as the user says: {te}")
        t.check("outside" not in asked(kid), f"nor is its subagent held to it: {asked(kid)}")
        tell(kid)
        kid = named(3)
        release()
        te = ended(sid, 3)
        t.check(refused(te[0]) and te[1]["status"] == "ok", f"by its notice: {te}")
        t.check(asked(kid).get("outside") == 1, f"and its subagent is: {asked(kid)}")
    finally:
        f.quit()


@scenario
def far_old(t):
    """A host whose engine lacks task.remote: the calls fail, saying to
    update it, and nothing is made there."""
    f = Far(t, "far_old", yenv=dict(t.env, PROSPERO_TEST_DROPCAP="task.remote"))
    try:
        sid = f.parent()
        f.ends(sid)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "error" and "too old" in r["text"]
                                     and "update the engine" in r["text"] for r in te),
                f"tool.ends {te}")
        t.check(not f.ykids(), "nothing made there")
    finally:
        f.quit()


def do(*items):
    """A prompt for F.sc_bypass: these calls, in one response."""
    return "do " + json.dumps(items)


def loopserver():
    """A server on this machine's loopback, which greets, and the command
    that asks it."""
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(8)

    def serve():
        while True:
            try:
                c, _ = srv.accept()
            except OSError:
                return
            c.sendall(b"loop-ok\n")
            c.close()
    threading.Thread(target=serve, daemon=True).start()
    ask = ("import socket,sys; s=socket.create_connection((sys.argv[1], int(sys.argv[2])), 5); "
           "print(s.recv(9).decode())")
    return srv, f"/usr/bin/python3 -c '{ask}' 127.0.0.1 {srv.getsockname()[1]}"


def farpicks(f, sid):
    """What a subagent's log on y says of its sandbox, record by record."""
    return [(r["picked"], r["by"]) for r in f.ylog(sid) if r.get("ev") == "sandbox"]


def farcalls(f, sid):
    """The results of its calls there, in order."""
    return [r.get("text", "") for r in f.ylog(sid) if r.get("ev") == "tool.end"]


def until(what, pred, timeout=20):
    deadline = time.monotonic() + timeout
    while not pred():
        if time.monotonic() > deadline:
            raise Failure(f"never: {what}")
        time.sleep(0.05)


@scenario
def far_network(t):
    """A subagent on another host has no more of the network than its
    parent's commands: with none picked for its parent, it has none there,
    under mode = off there too, nor does a subagent of its own; it is told
    so, and in its log, by which it is opened again; and its own pane gives
    it no more. With nothing picked, that host's configuration alone
    counts."""
    if os.name == "nt":
        return "skip"
    t.write_config(t.args.url, "[sandbox]\nmode = off\n")
    srv, con = loopserver()
    f = Far(t, "far_network")
    y = Client(t)
    try:
        def run(net):
            sid = f.x.call("new", cwd=t.work, model=f.model, endpoint="fake")["sid"]
            if net:
                r = f.x.call("grant", sid=sid, network=net)
                t.check(r.get("ok") == 1, f"picked: {r}")
            deep = {"description": "Deep", "model": f.model, "prompt": do(("shell", {"command": con}))}
            far = {"description": "Far", "host": "y", "cwd": t.work, "model": F.second(f.model),
                   "prompt": do(("shell", {"command": con}), ("task", deep))}
            f.x.send("prompt", sid=sid, text=do(("task", far)))
            f.ends(sid)
            return [k for k in f.ykids() if k["parent"] == sid][0]["sid"]

        kid = run("")
        got = farcalls(f, kid)
        t.check(len(got) == 2 and "loop-ok" in got[0] and "loop-ok" in got[1] and
                not farpicks(f, kid), f"no limit: {got} {farpicks(f, kid)}")

        kid = run("none")
        got = farcalls(f, kid)
        t.check(len(got) == 2 and not any("loop-ok" in x for x in got), f"none: {got}")
        t.check(farpicks(f, kid) == [({"parent": "none"}, "parent")],
                f"in its log: {farpicks(f, kid)}")
        log = f.ylog(kid)
        tools = [r for r in log if r.get("ev") == "prefix"][0]["tools"]
        t.check("no network" in tools, "the shell tool's description there")

        # As the window has it there, opened by its log: closed since
        y.attach()
        y.call("hello")
        deep = [r["child"] for r in log if r.get("ev") == "tool.end" and r.get("child")][0]
        by = "network = none for the session on another host that this one works for"
        for sid in (deep, kid):
            t.check(y.call("open", sid=sid).get("ok") == 1, "opened")
            g = y.call("grants", sid=sid)
            p = g.get("picks", {})
            t.check(g.get("network") == "none" and p.get("network") == "" and
                    p["default"].get("network") == "none" and
                    p["default"].get("network_by") == by and
                    p["default"].get("sandbox") == "on", f"its pane: {g.get('network')} {p}")
            r = y.call("grant", sid=sid, network="full")
            t.check(not r.get("ok") and "more than allowed by " + by in r.get("err", ""),
                    f"no more: {r}")
            r = y.call("grant", sid=sid, sandbox="off")
            t.check(not r.get("ok") and "works for runs its commands sandboxed" in r.get("err", ""),
                    f"nor out of the sandbox: {r}")
        own = y.call("new", cwd=t.work, model=f.model, endpoint="fake")["sid"]
        r = y.call("task.network", sid=own, network="none")
        t.check(not r.get("ok") and "not the subagent" in r.get("err", ""), f"no subagent: {r}")
    finally:
        if y.stream:
            y.stream.disconnect()
        f.quit()
        srv.close()


@scenario
def far_network_role(t):
    """A subagent on another host in one of that host's roles: what the
    role takes from the network adds to that host's configuration and to
    what its parent has, and a role that would have commands out of the
    sandbox, or with all of the network, gives them neither."""
    if os.name == "nt":
        return "skip"
    t.write_config(t.args.url, "[sandbox]\nmode = auto\nnetwork = external\n"
                               "[role lean]\nnetwork = localhost\n"
                               "[role open]\nsandbox = no\nnetwork = full\n")
    srv, con = loopserver()
    f = Far(t, "far_network_role")
    y = Client(t)
    try:
        def run(role, net):
            sid = f.x.call("new", cwd=t.work, model=f.model, endpoint="fake")["sid"]
            if net:
                r = f.x.call("grant", sid=sid, network=net)
                t.check(r.get("ok") == 1, f"picked: {r}")
            far = {"description": "Far", "host": "y", "cwd": t.work, "role": role,
                   "model": F.second(f.model), "prompt": do(("shell", {"command": con}))}
            f.x.send("prompt", sid=sid, text=do(("task", far)))
            f.ends(sid)
            kid = [k for k in f.ykids() if k["parent"] == sid][0]
            t.check(kid.get("role") == role, f"in its role: {kid}")
            got = farcalls(f, kid["sid"])
            t.check(len(got) == 1, f"its call: {got}")
            return kid["sid"], "loop-ok" in got[0], farpicks(f, kid["sid"])

        both = {"sandbox": "on", "network": "none", "role": "sandbox network"}
        lean, got, picks = run("lean", "")
        t.check(not got and picks == [(both, "role")], f"with its configuration: {got} {picks}")
        held, got, picks = run("lean", "localhost")
        t.check(not got and picks == [(dict(both, parent="localhost"), "role")],
                f"with its parent's too: {got} {picks}")
        opened, got, picks = run("open", "")
        t.check(not got and picks == [], f"nothing more: {got} {picks}")

        y.attach()
        y.call("hello")
        by = {lean: ("none", "network = none from the role lean"),
              opened: ("external", "[sandbox] network = external")}
        for sid, want in by.items():
            t.check(y.call("open", sid=sid).get("ok") == 1, "opened")
            g = y.call("grants", sid=sid)
            t.check((g.get("network"), g.get("netwhy")) == want and
                    g["sandbox"].get("mode") == "auto", f"its pane: {g}")
    finally:
        if y.stream:
            y.stream.disconnect()
        f.quit()
        srv.close()


@scenario
def far_network_live(t):
    """The network changed for a session as its subagent on another host
    works holds that one from its next command on, and a subagent of its
    own there; changed back, they have it again. The agent there is told
    each time."""
    if os.name == "nt":
        return "skip"
    srv, con = loopserver()
    f = Far(t, "far_network_live")
    wait = "while [ ! -f {} ]; do sleep 0.05; done; echo waited"
    deep = {"description": "Deep", "model": f.model, "prompt": do(("shell", {"command": con}))}
    FARPLUG["calls"] = [("shell", {"command": con}),
                        ("shell", {"command": wait.format("flag1"), "timeout": 60}),
                        ("shell", {"command": con}), ("task", deep),
                        ("shell", {"command": wait.format("flag2"), "timeout": 60}),
                        ("shell", {"command": con})]
    try:
        sid = f.parent(prompt=do(("task", {"description": "Far", "host": "y", "cwd": t.work,
                                           "model": F.second(f.model), "prompt": "Go."})))
        kid = f.x.wait(lambda r: r.get("ev") == "task.host" and r.get("sid") == sid,
                       20, "named")["child"]
        for i, (net, said) in enumerate((("none", "none"), ("", "full"))):
            until(f"wait {i+1}", lambda: len(farcalls(f, kid)) == (1, 4)[i])
            r = f.x.call("grant", sid=sid, network=net)
            t.check(r.get("ok") == 1, f"picked {net!r}: {r}")
            until(f"{said} there", lambda: len(farpicks(f, kid)) == i + 1)
            t.check(farpicks(f, kid)[-1] == ({"parent": said}, "parent"),
                    f"in its log: {farpicks(f, kid)}")
            with open(os.path.join(t.work, f"flag{i+1}"), "w"):
                pass
        end = f.ends(sid)
        t.check(end.get("why") == "done", f"turn end {end}")
        got = farcalls(f, kid)
        t.check(["loop-ok" in x for x in got] == [True, False, False, False, False, True],
                f"its calls: {got}")
        told = [r["text"] for r in f.ylog(kid)
                if r.get("ev") == "notice" and r.get("kind") == "sandbox"]
        t.check(len(told) == 2 and "no network" in told[0] and
                "They have the network again" in told[1], f"told: {told}")
    finally:
        f.quit()
        srv.close()


@scenario
def far_network_old(t):
    """A host whose engine cannot be told of a limited network (no cap
    task.network): a limited session's call fails, saying to update it,
    and nothing is made there; one with no limit works, until the user
    limits it, which stops its subagent there."""
    if os.name == "nt":
        return "skip"
    f = Far(t, "far_network_old", yenv=dict(t.env, PROSPERO_TEST_DROPCAP="task.network"))
    FARPLUG["calls"] = [("shell", {"command": "echo $$ > far.pid; exec sleep 30", "timeout": 60})]
    go = do(("task", {"description": "Far", "host": "y", "cwd": t.work,
                      "model": F.second(f.model), "prompt": "Go."}))
    why = ("the user allows this session's commands no network, and the engine there is too old "
           "to hold a subagent's to that. Ask the user to update the engine there")
    try:
        sid = f.x.call("new", cwd=t.work, model=f.model, endpoint="fake")["sid"]

        def pick(net):
            r = f.x.call("grant", sid=sid, network=net)
            t.check(r.get("ok") == 1, f"picked {net!r}: {r}")

        def ends():
            return [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        pick("none")
        f.x.send("prompt", sid=sid, text=go)
        f.ends(sid)
        te = ends()
        t.check(len(te) == 1 and te[0]["status"] == "error" and
                "No subagent was started on y: " + why in te[0]["text"], f"refused: {te}")
        t.check(not f.ykids(), "nothing made there")

        pick("")
        f.x.send("prompt", sid=sid, text=go)
        pid = farpid(t)
        pick("none")
        f.ends(sid, 2)
        te = ends()
        t.check(len(te) == 2 and te[1]["status"] == "error" and
                "The subagent on y was stopped: " + why in te[1]["text"], f"stopped: {te[1:]}")
        t.check(gone(pid, 10), "the command there stopped")
    finally:
        f.quit()


@scenario
def far_never(t):
    """A host never reached: the calls fail with why, and a call soon
    after fails at once."""
    f = Far(t, "far_never", ypath=os.path.join(t.root, "nonexistent", "prospero"))
    try:
        sid = f.parent()
        f.ends(sid, timeout=90)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "error" and
                                     r["text"].startswith("No subagent was started on y")
                                     for r in te), f"tool.ends {te}")
    finally:
        f.quit()


@scenario
def far_restart(t):
    """The host there killed while the subagent works: the link starts
    another, which opens the subagent again, and its report says it was
    interrupted."""
    f = Far(t, "far_restart")
    try:
        sid = f.parent()
        pid = farpid(t)
        f.x.wait(lambda r: r.get("ev") == "task.host" and r.get("sid") == sid, 20, "named")
        for h in t.hostpids():
            signal_ours(h, P.KILL, t.ownhost, "host")
        te = f.x.wait(lambda r: r.get("ev") == "tool.end" and r.get("sid") == sid,
                      60, "the call's end")
        t.check(te["status"] == "error" and "stopped while it worked" in te["text"],
                f"tool.end {te}")
        if not gone(pid, 1):
            signal_ours(pid, P.KILL, lambda p: ycommand(t, p), "sleep")
    finally:
        f.quit()


@scenario
def far_quit(t):
    """Quitting the engine here cancels the subagent there, and does not
    wait long for it."""
    f = Far(t, "far_quit")
    try:
        f.parent()
        pid = farpid(t)
        kid = f.ykids()[0]["sid"]
        t0 = time.monotonic()
        f.x.call("quit", timeout=10)
        t.check(f.x.close(timeout=15) == 0, "exits 0")
        t.check(time.monotonic() - t0 < 8, f"quit in {time.monotonic() - t0:.1f} s")
        t.check(gone(pid, 10), "the command there stopped")
        ends = [r for r in f.ylog(kid) if r.get("ev") == "turn.end"]
        t.check(ends and ends[-1]["why"] == "cancel", f"y's turn end {ends}")
    finally:
        f.quit()


@scenario
def far_attend(t, share=0):
    """Attended while its parent is: the subagent's ask waits there; once
    the parent is closed here, it is denied at once."""
    t.write_config(t.args.url, "[guard]\nask_timeout = 60\ntemp = ask\n")
    f = Far(t, "far_attend")
    try:
        sid = f.parent(attended=1)
        f.x.wait(lambda r: r.get("ev") == "task.host" and r.get("sid") == sid, 20, "named")
        kid = f.ykids()[0]["sid"]
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline and not any(
                r.get("ev") == "ask" for r in f.ylog(kid)):
            time.sleep(0.1)
        time.sleep(1)
        log = f.ylog(kid)
        t.check(any(r.get("ev") == "ask" for r in log) and
                not any(r.get("ev") == "answer" for r in log), "the ask waits")
        if share:
            t.check(f.x.call("share", sid=sid).get("ok") == 1, "shared")
        f.x.call("close", sid=sid)
        deadline = time.monotonic() + 10
        ans = []
        while time.monotonic() < deadline and not ans:
            ans = [r for r in f.ylog(kid) if r.get("ev") == "answer"]
            time.sleep(0.1)
        t.check(ans and ans[0]["by"] == "policy" and ans[0]["decision"] == "deny",
                f"answered {ans}")
    finally:
        f.quit()


@scenario
def far_shared(t):
    """Nor does it wait where the parent is shared with phones, which
    don't see the asks of a subagent on another host."""
    far_attend(t, share=1)


@scenario
def far_wsl(t):
    """A WSL distro as listed by wsl.exe (here a stand-in), a host with no
    ssh: the tool lists it, the subagent there is told it works for an
    agent in Windows, and its session names the distro."""
    if os.name == "nt":
        return "skip"
    f = Far(t, "far_wsl", wsl=True)
    try:
        sid = f.parent()
        f.ends(sid)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "ok" and r.get("host") == "Ubuntu"
                                     for r in te), f"tool.ends {te}")
        t.check(report(te[0]["text"]) == "Done (wsl): First job.", f"report {te[0]['text']}")
        kids = f.ykids()
        t.check(len(kids) == 2 and all(k["via"] == "wsl" and k["distro"] == "Ubuntu"
                                       for k in kids), f"y's sessions {kids}")
        tools = [x for q in fake_provider.STATE.log(f.model)[:1]
                 for x in q["body"].get("tools", []) if x["function"]["name"] == "task"]
        desc = tools[0]["function"]["description"] if tools else ""
        t.check("- Ubuntu: Linux (WSL) on this machine" in desc and
                "\\\\wsl.localhost\\Ubuntu\\" in desc, f"told {desc!r}")
    finally:
        f.quit()


@scenario
def far_exec(t):
    """A host reached by an exec command (a container's, here a fake
    docker): the tool lists it, and the subagent there is told it works
    for an agent outside its container."""
    if os.name == "nt":
        return "skip"
    f = Far(t, "far_exec", ex=True)
    try:
        sid = f.parent()
        f.ends(sid)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "ok" and r.get("host") == "box"
                                     for r in te), f"tool.ends {te}")
        t.check(report(te[0]["text"]) == "Done (exec): First job.", f"report {te[0]['text']}")
        kids = f.ykids()
        t.check(len(kids) == 2 and all(k["via"] == "exec" for k in kids),
                f"y's sessions {kids}")
        tools = [x for q in fake_provider.STATE.log(f.model)[:1]
                 for x in q["body"].get("tools", []) if x["function"]["name"] == "task"]
        desc = tools[0]["function"]["description"] if tools else ""
        t.check("- box: a container or other machine reached by a command" in desc,
                f"told {desc!r}")
    finally:
        f.quit()


# Subagents in containers of their own (the task tool's image): X, a
# headless engine whose runtime is a fake docker, which runs "inside" a
# container here, under a home of the container's own, its state and
# /out the folders bound to them. The fake cannot change the paths in
# what the link carries, so the subagent's cwd is FAKECTR_WORK, where a
# copy goes, and it finds /out as $FAKECTR_OUT.

FAKECTR = FAKE + r"""
import json, shutil
args = sys.argv[1:]
root = os.environ["FAKECTR_DIR"]
with open(os.path.join(root, "log"), "a") as f:
    f.write(json.dumps(args) + "\n")
def rec(name):
    return os.path.join(root, name + ".json")
if args[:1] == ["version"]:
    print("29.0.0")
elif args[:1] == ["info"]:
    # A rootful daemon on Linux, unless told otherwise
    print(os.environ.get("FAKECTR_INFO", "Ubuntu 26.04|[name=seccomp,profile=builtin]"))
elif args[:2] == ["image", "inspect"]:
    if args[-1] == "nope":
        sys.stderr.write("Error: No such image: nope\n")
        sys.exit(1)
    print("linux " + os.environ["FAKECTR_ARCH"])
elif args[:1] == ["pull"]:
    sys.stderr.write("Error response from daemon: pull access denied\n")
    sys.exit(1)
elif args[:1] == ["create"]:
    time.sleep(float(os.environ.get("FAKECTR_SLOW", "0")))
    name = args[args.index("--name") + 1]
    binds = {}
    for i, a in enumerate(args):
        if a == "-v" and ":" in args[i + 1]:
            spec = args[i + 1]
            if spec.endswith((":z", ":Z")):  # SELinux's labels
                spec = spec[:-2]
            here, there = spec.rsplit(":", 1)
            binds[there] = here
    labels = [args[i + 1] for i, a in enumerate(args) if a == "--label"]
    with open(rec(name), "w") as f:
        json.dump({"binds": binds, "labels": labels}, f)
    print("0123abcd")
elif args[:1] == ["cp"]:
    src, dst = args[1], args[2]
    work = os.environ["FAKECTR_WORK"]
    shutil.copytree(src.rstrip("/."), work, dirs_exist_ok=True)
elif args[:1] in (["start"], ["stop"]):
    pass
elif args[:2] == ["rm", "-f"]:
    name = args[-1]
    if os.path.exists(rec(name)):
        os.remove(rec(name))
elif args[:1] == ["ps"]:
    time.sleep(float(os.environ.get("FAKECTR_PSSLOW", "0")))
    owner = [a for a in args if a.startswith("label=")][0][6:]
    for n in sorted(os.listdir(root)):
        if n.endswith(".json"):
            with open(os.path.join(root, n)) as f:
                c = json.load(f)
            if owner in c["labels"]:
                print(n[:-5] + " running")
    with open(os.path.join(root, "log"), "a") as f:
        f.write(json.dumps(["ps-done"]) + "\n")
elif args[:1] == ["exec"] and "chown" in args:
    pass  # /work, the fake's, is this user's already
elif args[:2] == ["exec", "-i"] and (lambda r: len(r) == 4 and r[1:3] == ["/bin/sh", "-c"])(
        [a for i, a in enumerate(args[2:]) if a not in ("-u", "-e") and
         args[2:][i - 1] not in ("-u", "-e")]):
    args = ["exec", "-i"] + [a for i, a in enumerate(args[2:]) if a not in ("-u", "-e") and
                             args[2:][i - 1] not in ("-u", "-e")]
    with open(rec(args[2])) as f:
        c = json.load(f)
    home = os.path.join(root, args[2] + ".home")
    os.makedirs(home, exist_ok=True)
    cmd = args[5].replace("/prospero/state", c["binds"]["/prospero/state"])
    env = {k: v for k, v in os.environ.items() if k not in ("XDG_CONFIG_HOME",)}
    env.update(HOME=home, PROSPERO_TEST_DOCKER="/nonexistent/docker",
               FAKECTR_OUT=c["binds"].get("/out", ""))
    os.environ.clear()
    os.environ.update(env)
    run(["/bin/sh", "-c", cmd])
else:
    sys.stderr.write(f"fakectr: unexpected {args}\n")
    sys.exit(2)
"""


def sc_ctr_task(model, n, req):
    """A subagent in a container of alpine, with a copy of src, then what
    the parent heard."""
    if F.step(req) == 0:
        args = {"description": "Crash", "prompt": "Crash it.",
                "image": os.environ.get("FAKECTR_IMAGE") or "alpine",
                "copy": "src", "model": F.second(model)}
        if os.environ.get("FAKECTR_WORK"):
            args["cwd"] = os.environ["FAKECTR_WORK"]  # the fake's /work
        yield from F.tool(model, n, "task", args)
    else:
        yield from F.answer(model, "Heard: " + F.tool_results(req)[0])


def sc_ctr_plugin(model, n, req):
    """A subagent in a container of alpine, which has no network."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {"description": "Plugins", "prompt": "Use them.",
                                             "image": "alpine", "model": F.second(model),
                                             "cwd": os.environ["FAKECTR_WORK"]})
    else:
        yield from F.answer(model, "Heard: " + F.tool_results(req)[0])


def sc_ctr_mcp_b(model, n, req):
    """A call of the parent engine's MCP server, then its result."""
    if F.step(req) == 0:
        yield from F.tool(model, n, "mcp__fk__echo", {"text": "boxed"})
    else:
        yield from F.answer(model, json.dumps(F.tool_results(req)))


def sc_ctr_plugin_b(model, n, req):
    """A request of a plugin's, then a search its other one judges."""
    calls = [("tt_fetch", {"url": "https://plugin.test.example/ctr/echo"}),
             ("shell", {"command": "grep -r needle ."})]
    k = F.step(req)
    if k < len(calls):
        yield from F.tool(model, n, *calls[k])
    else:
        results = [str(m.get("content", "")) for m in req.get("messages", [])
                   if m.get("role") == "tool"]
        yield from F.answer(model, json.dumps(results))


def sc_ctr_task_b(model, n, req):
    if F.step(req) == 0:
        yield from F.tool(model, n, "shell", {
            "command": 'cat input.txt > "${FAKECTR_OUT:-/out}/crash.txt"'})
    else:
        yield from F.answer(model, "Saved the crash.")


def sc_ctr_ask(model, n, req):
    """busybox, not listed: asked, denied; then again, allowed always;
    then once more, unasked."""
    k = F.step(req)
    if k < 3:
        yield from F.tool(model, n, "task", {
            "description": f"Try {k}", "prompt": "Go.", "image": "busybox",
            "cwd": os.environ["FAKECTR_WORK"], "model": F.second(model)})
    else:
        yield from F.answer(model, "Done.")


def sc_ctr_ask_b(model, n, req):
    yield from F.answer(model, "Ran.")


def sc_ctr_net(model, n, req):
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {
            "description": "Fetch", "prompt": "Go.", "image": "alpine",
            "network": True, "cwd": os.environ["FAKECTR_WORK"],
            "model": F.second(model)})
    else:
        yield from F.answer(model, "Done.")


def sc_ctr_sleep(model, n, req):
    if F.step(req) == 0:
        yield from F.tool(model, n, "task", {
            "description": "Slow", "prompt": "Go.", "image": "alpine",
            "cwd": os.environ["FAKECTR_WORK"], "model": F.second(model)})
    else:
        yield from F.answer(model, "Heard: " + F.tool_results(req)[0][:200])


for _name in ("ctr_task", "ctr_task_b", "ctr_ask", "ctr_ask_b", "ctr_plugin", "ctr_plugin_b"):
    fake_provider.SCENARIOS[_name] = globals()["sc_" + _name]
fake_provider.SCENARIOS["ctr_real"] = sc_ctr_task
fake_provider.SCENARIOS["ctr_mcp"] = sc_ctr_plugin
fake_provider.SCENARIOS["ctr_mcp_b"] = sc_ctr_mcp_b
fake_provider.SCENARIOS["ctr_real_b"] = sc_ctr_task_b
fake_provider.SCENARIOS["ctr_network"] = sc_ctr_net
fake_provider.SCENARIOS["ctr_network_b"] = sc_ctr_ask_b
fake_provider.SCENARIOS["ctr_network_none"] = sc_ctr_net
fake_provider.SCENARIOS["ctr_network_none_b"] = sc_ctr_ask_b
for _name in ("ctr_cancel", "ctr_leftover"):
    fake_provider.SCENARIOS[_name] = sc_ctr_sleep
    fake_provider.SCENARIOS[_name + "_b"] = sc_ctr_ask_b


class Box:
    """X, a headless engine of the scenario's state, whose container
    runtime is the fake docker, with a Linux engine "here" for the
    platform check (the one deployed is this program, which the fake
    runs here)."""

    def __init__(self, t, scenario, env=None, before=None):
        self.t = t
        self.model = t.model(scenario)
        self.dir = os.path.join(t.root, "ctr")
        self.cwork = os.path.join(t.root, "cwork")  # the container's /work
        os.makedirs(self.dir)
        os.makedirs(self.cwork)
        arch = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "amd64"
        ver = subprocess.run([t.prospero, "--version"], capture_output=True,
                             text=True).stdout.split()[1]
        xdg = os.path.join(t.root, "config")
        engines = os.path.join(xdg, "prospero", "engines")
        os.makedirs(engines)
        march = "aarch64" if arch == "arm64" else "x86_64"
        # This program: on Linux, deploy takes it as that platform's engine
        shutil.copy2(t.prospero, os.path.join(engines, f"prospero-engine-{ver}-linux-{march}"))
        with open(t.config, "a") as f:
            f.write("[container]\nimages = alpine, debian:12\n")
        if before:
            before(self)
        env = dict(t.env, PROSPERO_TEST_DOCKER=program(t, "fakectr", FAKECTR),
                   FAKECTR_DIR=self.dir, FAKECTR_WORK=self.cwork, FAKECTR_ARCH=arch,
                   XDG_CONFIG_HOME=xdg, **(env or {}))
        os.environ["FAKECTR_WORK"] = self.cwork  # the provider's scripts
        # A copy of this program, run from a directory of its own: an
        # engines directory next to it (build/engines, from
        # tools/engines.py, such as a release's of this same version)
        # would serve instead of the one above
        bindir = os.path.join(t.root, "bin")
        os.makedirs(bindir, exist_ok=True)
        exe = os.path.join(bindir, os.path.basename(t.prospero))
        shutil.copy2(t.prospero, exe)
        p = subprocess.Popen([exe, "--headless", "-C", t.work, "--state", t.state,
                              "-c", t.config, "-e", "fake", "-m", self.model],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
        t.procs.append(p)
        self.x = Lines(p)

    def session(self, prompt="go", mode=None):
        """A session, in a mode: the first finds the runtime, for the
        second, which is the one returned."""
        for i in range(2):
            r = self.x.call("new", cwd=self.t.work, model=self.model, endpoint="fake",
                            attended=1)
            self.t.check(r.get("ok") == 1, f"new: {r}")
            if i == 0:
                deadline = time.time() + 20
                while time.time() < deadline and not os.path.exists(
                        os.path.join(self.t.state, "containers", "runtime")):
                    time.sleep(0.1)
                time.sleep(0.3)  # its mail taken
        if mode:
            self.x.call("mode", sid=r["sid"], mode=mode)
        self.x.send("prompt", sid=r["sid"], text=prompt)
        return r["sid"]

    def log(self):
        path = os.path.join(self.dir, "log")
        if not os.path.exists(path):
            return []
        with open(path) as f:
            return [json.loads(x) for x in f]

    def ran(self, *words):
        return [a for a in self.log() if a[:len(words)] == list(words)]

    def quit(self):
        if self.x.p.poll() is not None:
            return
        try:
            self.x.call("quit", timeout=10)
            self.x.close(timeout=30)
        except (Failure, OSError, ValueError):
            pass


def leftctrs(t):
    root = os.path.join(t.state, "containers")
    return [n for n in os.listdir(root) if n.startswith("t-")] if os.path.isdir(root) else []


@scenario
def ctr_task(t):
    """A subagent in a container of a listed image: unasked, made with no
    network, labelled a task's, a copy of a folder in it and /out bound
    to the parent's scratch directory, where its file is, as the report
    says; the container is removed once it ends."""
    if os.name == "nt":
        return "skip"
    os.makedirs(os.path.join(t.work, "src"))
    with open(os.path.join(t.work, "src", "input.txt"), "w") as f:
        f.write("boom\n")
    b = Box(t, "ctr_task")
    try:
        sid = b.session()
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       60, "turn end")
        t.check(end.get("why") == "done", f"turn end {end}")
        asks = [r for r in b.x.records if r.get("ev") == "ask"]
        t.check(not asks, f"nothing asked: {asks}")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 1 and te[0]["status"] == "ok", f"tool.end {te}")
        text = report(te[0]["text"]) or ""
        m = re.search(r"The files it left in /out are here, in (.*)\.$", text)
        t.check(text.startswith("Saved the crash.") and m, f"report {te[0]['text']!r}")
        out = m.group(1) if m else ""
        with open(os.path.join(out, "crash.txt")) as f:
            t.check(f.read() == "boom\n", "its file in /out")
        t.check("alpine (container t-" in te[0].get("host", ""), f"host {te[0].get('host')}")
        made = b.ran("create")
        t.check(len(made) == 1, f"creates {made}")
        c = made[0] if made else []
        name = c[c.index("--name") + 1] if "--name" in c else ""
        t.check(name.startswith("prospero-t-") and "--network" in c and
                c[c.index("--network") + 1] == "none" and
                "com.nullprogram.prospero.task=1" in c and
                (f"{out}:/out" in c or f"{out}:/out:Z" in c),  # with SELinux's label
                f"create {c}")
        t.check(b.ran("cp") and b.ran("start", name), "copied and started")
        # Whom Prospero is there, whatever the image says: root, except
        # under a rootful daemon on Linux (as the fake's info says), this
        # user, whose /work it is then, and whose run directory and HOME
        ids = f"{os.getuid()}:{os.getgid()}" if sys.platform == "linux" else "0"
        execs = [a for a in b.ran("exec") if "chown" not in a]
        t.check(execs and all("-u" in a and a[a.index("-u") + 1] == ids for a in execs),
                f"exec as {ids}: {execs[:2]}")
        if ids != "0":
            t.check(b.ran("exec", "-u", "0", name, "chown", "-R", ids, "/work") and
                    f"/prospero/state/run:uid={ids.replace(':', ',gid=')},mode=0700" in c,
                    f"/work and run given to {ids}: {c}")
        tools = [x for q in fake_provider.STATE.log(b.model)[:1]
                 for x in q["body"].get("tools", []) if x["function"]["name"] == "task"]
        props = tools[0]["function"]["parameters"]["properties"] if tools else {}
        desc = tools[0]["function"]["description"] if tools else ""
        t.check("image" in props and "copy" in props and "network" in props and
                "Images the user allows without asking: alpine, debian:12" in desc,
                f"told {props} {desc!r}")
        deadline = time.time() + 20
        while time.time() < deadline and not b.ran("rm", "-f", "-v", name):
            time.sleep(0.2)
        t.check(b.ran("rm", "-f", "-v", name), "removed")
        time.sleep(0.5)
        t.check(not leftctrs(t), f"its directory gone: {leftctrs(t)}")
        th = [r for r in b.x.records if r.get("ev") == "task.host" and r.get("sid") == sid]
        t.check(len(th) == 1 and th[0].get("ctr") == name[len("prospero-"):],
                f"task.host names its container for the window: {th}")
        # Its session kept here, a subagent of its parent, which ran in
        # Bypass mode: no network
        child = te[0].get("child", "")
        recs = []
        try:
            with open(os.path.join(t.state, "sessions", child, "events.jsonl")) as f:
                recs = [json.loads(x) for x in f]
        except OSError:
            pass
        first = recs[0] if recs else {}
        t.check(child and first.get("ev") == "session" and first.get("parent") == sid and
                "remote" not in first and "via" not in first, f"kept {child}: {first}")
        modes = [r for r in recs if r.get("ev") == "mode"]
        t.check(modes and modes[0].get("mode") == "bypass", f"bypass: {modes}")
        b.x.call("list")
        lst = [r for r in b.x.records if r.get("ev") == "sessions"][-1:]
        kids = [s for r in lst for s in r.get("list", []) if s.get("sid") == child]
        t.check(kids and kids[0].get("parent") == sid and not kids[0].get("remote"),
                f"listed under its parent: {kids}")
    finally:
        b.quit()


@scenario
def ctr_real(t):
    """ctr_task against a real runtime, PROSPERO_REALCTR (docker or podman's
    path), with the Linux engines in PROSPERO_REALCTR_ENGINES, and an image
    already pulled, PROSPERO_REALCTR_IMAGE (default alpine): the subagent's
    file comes back through /out, and the container is gone after. Skipped
    unless the first two are set."""
    rt = os.environ.get("PROSPERO_REALCTR", "")
    engines = os.environ.get("PROSPERO_REALCTR_ENGINES", "")
    image = os.environ.get("PROSPERO_REALCTR_IMAGE", "alpine")
    if os.name == "nt" or not rt or not engines:
        return "skip"
    os.makedirs(os.path.join(t.work, "src"))
    with open(os.path.join(t.work, "src", "input.txt"), "w") as f:
        f.write("boom\n")
    xdg = os.path.join(t.root, "config")
    shutil.copytree(engines, os.path.join(xdg, "prospero", "engines"))
    with open(t.config, "a") as f:
        f.write(f"[container]\nimages = {image}\n")
    model = t.model("ctr_real")
    os.environ["FAKECTR_WORK"] = ""
    os.environ["FAKECTR_IMAGE"] = image
    env = dict(t.env, PROSPERO_TEST_DOCKER=rt, XDG_CONFIG_HOME=xdg)
    p = subprocess.Popen([t.prospero, "--headless", "-C", t.work, "--state", t.state,
                          "-c", t.config, "-e", "fake", "-m", model],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
    t.procs.append(p)
    b = Box.__new__(Box)
    b.t, b.model, b.dir, b.x = t, model, t.root, Lines(p)
    owner = None
    try:
        sid = b.session()
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       240, "turn end")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(end.get("why") == "done" and len(te) == 1 and te[0]["status"] == "ok",
                f"turn end {end}, tool.end {te}")
        text = report(te[0]["text"]) or ""
        m = re.search(r"The files it left in /out are here, in (.*)\.$", text)
        t.check(text.startswith("Saved the crash.") and m, f"report {te[0]['text']!r}")
        with open(os.path.join(m.group(1), "crash.txt")) as f:
            t.check(f.read() == "boom\n", "its file in /out")
        name = te[0]["host"].split("(container ")[-1].rstrip(")")
        deadline = time.time() + 60
        while time.time() < deadline:
            ps = subprocess.run([rt, "ps", "-a", "--filter", f"name=prospero-{name}",
                                 "--format", "{{.Names}}"], capture_output=True, text=True)
            if not ps.stdout.strip():
                break
            time.sleep(0.5)
        t.check(not ps.stdout.strip(), f"still there: {ps.stdout}")
        t.check(not leftctrs(t), f"its directory gone: {leftctrs(t)}")
    finally:
        b.quit()
        # Whatever is left, by this state's owner label
        owner = subprocess.run([rt, "ps", "-aq", "--filter",
                                "label=com.nullprogram.prospero.task=1"],
                               capture_output=True, text=True).stdout.split()
        t.note(f"labelled task containers after: {len(owner)}") if hasattr(t, "note") else None


@scenario
def ctr_ask(t):
    """An image not listed asks: denied, the call fails and nothing is
    made; allowed always, it runs, and the next call runs unasked."""
    if os.name == "nt":
        return "skip"
    b = Box(t, "ctr_ask")
    try:
        sid = b.session()
        ask = b.x.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid, 20, "ask")
        t.check(ask.get("kind") == "container" and ask.get("image") == "busybox" and
                ask.get("always") == "busybox", f"ask {ask}")
        b.x.call("answer", sid=sid, req=ask["req"], decision="deny")
        te = b.x.wait(lambda r: r.get("ev") == "tool.end" and r.get("sid") == sid, 20,
                      "denied")
        t.check(te["status"] == "error" and "denied this container" in te["text"],
                f"denied {te}")
        t.check(not b.ran("create"), "nothing made")
        ask2 = b.x.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid and
                        r["req"] != ask["req"], 20, "ask again")
        b.x.call("answer", sid=sid, req=ask2["req"], decision="always")
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       90, "turn end")
        t.check(end.get("why") == "done", f"turn end {end}")
        asks = [r for r in b.x.records if r.get("ev") == "ask" and r.get("sid") == sid]
        t.check(len(asks) == 2, f"asked twice: {asks}")
        tes = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check([r["status"] for r in tes] == ["error", "ok", "ok"], f"tool.ends {tes}")
        t.check(len(b.ran("create")) == 2, f"two made {b.ran('create')}")
        grants = [r for r in b.x.records if r.get("ev") == "grant" and r.get("sid") == sid]
        t.check(len(grants) == 1 and grants[0].get("image") == "busybox", f"grant {grants}")
    finally:
        b.quit()


@scenario
def ctr_network_none(t):
    """[sandbox] network = none: a container with the network asks in
    Bypass mode too, being more than the session's own commands get, and
    waits still when Bypass mode is turned on meanwhile."""
    if os.name == "nt":
        return "skip"

    def none(b):
        with open(t.config, "a") as f:
            f.write("[sandbox]\nmode = auto\nnetwork = none\n")
    b = Box(t, "ctr_network_none", before=none)
    try:
        for mode in ("bypass", None):
            sid = b.session(mode=mode)
            ask = b.x.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid, 20, "ask")
            t.check(ask.get("kind") == "container" and
                    "with network access" in ask.get("detail", ""), f"ask {ask}")
            if not mode:  # turned on as it waits, it waits on
                t.check(b.x.call("mode", sid=sid, mode="bypass").get("ok") == 1, "bypass")
                time.sleep(0.5)
                t.check(not [r for r in b.x.records if r.get("ev") == "answer" and
                             r.get("sid") == sid], "Bypass mode answered it")
            r = b.x.call("answer", sid=sid, req=ask["req"], decision="deny")
            t.check(r.get("ok") == 1, f"answer: {r}")
            b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid, 60, "turn end")
        t.check(not b.ran("create"), f"none made: {b.ran('create')}")
    finally:
        b.quit()


@scenario
def ctr_network(t):
    """With network, even a listed image asks; allowed, its container has
    the network, and its subagent is not in Bypass mode, as one with no
    network is (ctr_task). Its runtime is Docker Desktop, which maps root
    in the container to the user here, so it runs as root on Linux too."""
    if os.name == "nt":
        return "skip"
    t.env["FAKECTR_INFO"] = "Docker Desktop|[name=seccomp,profile=builtin]"
    b = Box(t, "ctr_network")
    try:
        sid = b.session()
        ask = b.x.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid, 20, "ask")
        t.check(ask.get("kind") == "container" and ask.get("image") == "alpine",
                f"ask {ask}")
        b.x.call("answer", sid=sid, req=ask["req"], decision="allow")
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       60, "turn end")
        t.check(end.get("why") == "done", f"turn end {end}")
        made = b.ran("create")
        t.check(len(made) == 1 and "--network" not in made[0], f"create {made}")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        child = te[0].get("child", "") if te else ""
        deadline = time.time() + 20
        path = os.path.join(t.state, "sessions", child, "events.jsonl")
        while time.time() < deadline and not (child and os.path.exists(path)):
            time.sleep(0.2)
        recs = []
        if child and os.path.exists(path):
            with open(path) as f:
                recs = [json.loads(x) for x in f]
        t.check(recs and recs[0].get("parent") == sid, f"kept {child}")
        modes = [r.get("mode") for r in recs if r.get("ev") == "mode"]
        t.check("bypass" not in modes, f"not in Bypass: {modes}")
        execs = b.ran("exec")
        t.check(execs and all(a[a.index("-u") + 1] == "0" for a in execs) and
                not any("chown" in a for a in execs), f"execs {execs}")
    finally:
        b.quit()


@scenario
def ctr_plugin(t):
    """A subagent in a container with no network runs the plugins of its
    parent's engine, delivered to it: one judges its search, refusing it;
    the other's request goes nowhere, the container having no network."""
    if os.name == "nt":
        return "skip"
    tt = os.path.join(PLUGINS, "testtool.wasm")
    ng = os.path.join(PLUGINS, "nogrep.wasm")
    with open(t.config, "a") as f:
        f.write(f"[plugin tt]\npath = {tt}\n"
                f"[plugin nogrep]\npath = {ng}\nsetting.hint = Use the index there.\n")
    b = Box(t, "ctr_plugin", env={"PROSPERO_TEST_WEB": t.args.url})
    try:
        sid = b.session()
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       60, "turn end")
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        text = report(te[0].get("text", "")) if te else ""
        try:
            results = json.loads(text)
        except ValueError:
            results = []
        t.check(results == ["error -4", "Use the index there."], f"report {text!r}")
        with fake_provider.STATE.lock:
            sent = [w for w in fake_provider.STATE.web if "/ctr/" in w["path"]]
        t.check(not sent, f"sent {sent}")
    finally:
        b.quit()


@scenario
def ctr_mcp(t):
    """A subagent in a container with no network gets none of its parent
    engine's MCP servers: they are not offered there."""
    if os.name == "nt":
        return "skip"
    log = os.path.join(t.root, "mcp.log")
    with open(t.config, "a") as f:
        f.write(f"[mcp fk]\ncommand = '{sys.executable}' '{FAKE_MCP}'\ntrust = yes\n")
    b = Box(t, "ctr_mcp", env={"FAKE_MCP_LOG": log})
    try:
        sid = b.session()
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       60, "turn end")
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        text = report(te[0].get("text", "")) if te else ""
        t.check('No tool named \\"mcp__fk__echo\\"' in text and "echo: boxed" not in text,
                f"report {text!r}")
        calls = [m for m in mcplogged(log) if m.get("method") == "tools/call"]
        t.check(not calls, f"served {calls}")
    finally:
        b.quit()


@scenario
def ctr_cancel(t):
    """Cancelled while its container is being made: the call ends at
    once, and the container is removed once made."""
    if os.name == "nt":
        return "skip"
    b = Box(t, "ctr_cancel", env={"FAKECTR_SLOW": "3"})
    try:
        sid = b.session()
        b.x.wait(lambda r: r.get("ev") == "tool.start" and r.get("sid") == sid, 20, "start")
        time.sleep(0.5)
        b.x.call("cancel", sid=sid)
        te = b.x.wait(lambda r: r.get("ev") == "tool.end" and r.get("sid") == sid, 20,
                      "cancelled")
        t.check(te["status"] == "cancelled", f"tool.end {te}")
        deadline = time.time() + 20
        while time.time() < deadline and not b.ran("rm"):
            time.sleep(0.2)
        made = b.ran("create")
        name = made[0][made[0].index("--name") + 1] if made else "?"
        t.check(b.ran("rm", "-f", "-v", name), f"removed: {b.log()}")
        t.check(not b.ran("exec"), "never reached")
        time.sleep(0.5)
        t.check(not leftctrs(t), f"its directory gone: {leftctrs(t)}")
    finally:
        b.quit()


@scenario
def ctr_probing(t):
    """A container asked for while the runtime is found anew, which removes
    the t- directories an engine left: it is made once that is done, not
    before, which took its directory (container.ini, which the window
    reaches it by) as a leftover."""
    if os.name == "nt":
        return "skip"

    def before(b):
        # The runtime as last found, so that sessions offer containers at
        # once, while the probe's ps takes its time
        d = os.path.join(t.state, "containers")
        os.makedirs(d)
        with open(os.path.join(d, "runtime"), "w") as f:
            f.write(f"docker\n{program(t, 'fakectr', FAKECTR)}\n1\n")

    b = Box(t, "ctr_task", env={"FAKECTR_PSSLOW": "2"}, before=before)
    try:
        os.makedirs(os.path.join(t.work, "src"))
        with open(os.path.join(t.work, "src", "input.txt"), "w") as f:
            f.write("boom\n")
        r = b.x.call("new", cwd=t.work, model=b.model, endpoint="fake", attended=1)
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        b.x.send("prompt", sid=sid, text="go")
        th = b.x.wait(lambda r: r.get("ev") == "task.host" and r.get("sid") == sid, 30,
                      "task.host")
        ini = os.path.join(t.state, "containers", th.get("ctr", "?"), "container.ini")
        t.check(os.path.exists(ini), f"its container.ini kept: {leftctrs(t)}")
        end = b.x.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                       60, "turn end")
        te = [r for r in b.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(end.get("why") == "done" and len(te) == 1 and te[0]["status"] == "ok",
                f"ran: {te}")
        log = [a[0] for a in b.log() if a[:1] in (["ps-done"], ["create"])]
        t.check(log[:2] == ["ps-done", "create"], f"made after the probe: {b.log()}")
    finally:
        b.quit()


@scenario
def ctr_leftover(t):
    """What an engine of this state directory left, a t- directory and a
    labelled container without one, is removed once the runtime is found;
    the window's (p-) are left alone."""
    if os.name == "nt":
        return "skip"

    def before(b):
        for n in ("t-deadbeef", "p-0000aaaa"):
            d = os.path.join(t.state, "containers", n)
            os.makedirs(d)
            with open(os.path.join(d, "container.ini"), "w") as f:
                f.write("runtime = docker\nprogram = docker\nimage = alpine\n")

    b = Box(t, "ctr_leftover", before=before)
    try:
        # A container labelled with this owner, without a directory: the
        # owner as the engine hashes it, learned from its own create
        r = b.x.call("new", cwd=t.work, model=b.model, endpoint="fake", attended=1)
        t.check(r.get("ok") == 1, f"new {r}")
        deadline = time.time() + 20
        while time.time() < deadline and not b.ran("rm", "-f", "-v", "prospero-t-deadbeef"):
            time.sleep(0.2)
        t.check(b.ran("rm", "-f", "-v", "prospero-t-deadbeef"), f"the t- removed: {b.log()}")
        t.check(not b.ran("rm", "-f", "-v", "prospero-p-0000aaaa"), "the p- left")
        deadline = time.time() + 10  # its directory goes after rm returns
        while time.time() < deadline and leftctrs(t):
            time.sleep(0.1)
        t.check(os.path.isdir(os.path.join(t.state, "containers", "p-0000aaaa")) and
                not leftctrs(t), "directories")
        owner = [a for a in b.ran("ps")[0] if a.startswith("label=")][0][6:]
        with open(os.path.join(b.dir, "prospero-t-0badf00d.json"), "w") as f:
            json.dump({"binds": {}, "labels": [owner]}, f)
    finally:
        b.quit()
    # The next engine finds the one with no directory
    b2 = Box.__new__(Box)
    b2.t, b2.dir = t, b.dir
    env = dict(t.env, PROSPERO_TEST_DOCKER=program(t, "fakectr", FAKECTR),
               FAKECTR_DIR=b.dir, FAKECTR_WORK=b.cwork, XDG_CONFIG_HOME=os.path.join(t.root, "config"),
               FAKECTR_ARCH="arm64")
    p = subprocess.Popen([t.prospero, "--headless", "-C", t.work, "--state", t.state,
                          "-c", t.config, "-e", "fake", "-m", b.model],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
    t.procs.append(p)
    b2.x = Lines(p)
    try:
        b2.x.call("new", cwd=t.work, model=b.model, endpoint="fake", attended=1)
        deadline = time.time() + 20
        while time.time() < deadline and not b2.ran("rm", "-f", "-v", "prospero-t-0badf00d"):
            time.sleep(0.2)
        t.check(b2.ran("rm", "-f", "-v", "prospero-t-0badf00d"), "the labelled one removed")
    finally:
        b2.quit()


@scenario
def far_wsl_boot(t):
    """A WSL distro that is starting, and silent for longer than a link
    may be (20 s): its stream is kept while wsl.exe -l --running says it
    does not run yet, then given the usual silence, by which its host
    answers."""
    if os.name == "nt":
        return "skip"
    stamp = os.path.join(t.root, "wslstamp")
    f = Far(t, "far_wsl_boot", wsl=True,
            xenv=dict(FAKEWSL_BOOT="10", FAKEWSL_SILENT="24", FAKEWSL_STAMP=stamp))
    try:
        sid = f.parent()
        f.ends(sid, timeout=120)
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and all(r["status"] == "ok" for r in te), f"tool.ends {te}")
        t.check(os.path.exists(stamp), "wsl.exe asked")
    finally:
        f.quit()


# Thin hosts: model calls relayed through a client (relay.cpp)

def deltaapply(base, ops, n):
    """delta.cpp's ops applied to base: n bytes, or None if unsound."""
    out = bytearray()
    i = 0

    def getv():
        nonlocal i
        v, shift = 0, 0
        while True:
            c = ops[i]
            i += 1
            v |= (c & 0x7f) << shift
            shift += 7
            if not c & 0x80:
                return v
    try:
        while i < len(ops):
            v = getv()
            m = v >> 1
            if v & 1:
                off = getv()
                if off + m > len(base):
                    return None
                out += base[off:off + m]
            else:
                out += ops[i:i + m]
                i += m
    except IndexError:
        return None
    return bytes(out) if len(out) == n else None


def thinconfig(t, extra=""):
    """A thin host's configuration: no endpoint of its own."""
    with open(t.config, "w", newline="") as f:
        f.write("[host]\n" + extra)


def offer(t, model, machine="testbox", budget=None, name="fake", search=0, listed=(),
          kind="openai", skills=(), fetch=0, warm=0, sandbox=None, plugins=None, mcp=None,
          network=None):
    ep = {"name": name, "kind": kind, "first_byte_timeout": "5",
          "idle_timeout": "5", "progress_timeout": "10", "models": list(listed)}
    if warm:
        ep["warm"] = 1  # as the window offers its built-in model
    if budget:
        ep["slow_retry_budget"] = str(budget)
    o = {"machine": machine, "endpoint": name, "model": model, "endpoints": [ep],
         "search": search, "fetch": fetch,
         "models": [{"name": model, "settings": {"context": "100000"}}]}
    if skills:
        o["skills"] = list(skills)
    if sandbox is not None:
        o["sandbox"] = sandbox
    if network is not None:
        o["network"] = network
    if plugins is not None:
        o["plugins"] = plugins
    if mcp is not None:
        o["mcp"] = mcp
    return o


def plugoffer(name, module, config=None, secrets=(), hosts=(), net=1, judge=0, **kw):
    """A plugin as relayofferput offers it, of tests/plugins/MODULE.wasm,
    with its bytes."""
    with open(os.path.join(PLUGINS, module + ".wasm"), "rb") as f:
        data = f.read()
    with open(os.path.join(PLUGINS, module + ".json"), encoding="utf-8") as f:
        manifest = f.read()
    o = {"name": name, "sha256": hashlib.sha256(data).hexdigest(), "size": len(data),
         "manifest": manifest, "judge": judge, "observe": 0, "config": config or {},
         "secrets": list(secrets), "hosts": list(hosts), "net": net, **kw}
    return o, data


def skillpkg(name, files, cut=False):
    """A package as relayskill sends it: files [(path, str or bytes)]."""
    out = []
    for path, data in files:
        if isinstance(data, bytes):
            out.append({"path": path, "data": base64.b64encode(data).decode()})
        else:
            out.append({"path": path, "text": data})
    pkg = {"name": name, "files": out}
    if cut:
        pkg["cut"] = 1
    return json.dumps(pkg)


NOTESMD = "---\nname: notes\ndescription: Take notes\n---\nRead ref.txt for the rules.\n"


@scenario
def relay_skill(t):
    """A thin host lists the skills the computer shares, from it: the
    skill tool fetches one and copies it under the session, scripts
    executable, the same version's folder reused; skill.fetch, then a
    prompt that invokes it, names the copy; a prompt for one never
    fetched fails; a refused fetch and an unsound package fail, and
    nothing is written outside."""
    thinconfig(t)
    model = t.model("remote_skill")
    shared = [{"name": "notes", "description": "Take notes"},
              {"name": "other", "description": "Another"},
              {"name": "gone", "description": "Refused"},
              {"name": "bad", "description": "Unsound"},
              {"name": "deploy", "description": "Deploy", "hidden": 1}]
    c, rl = relayclient(t, model, skills=shared)
    files = [("SKILL.md", NOTESMD), ("bin/run.sh", "#!/bin/sh\necho hi\n"),
             ("ref.txt", "the reference"), ("img.bin", b"PK\0\x01\xff")]
    rl.skills = {
        "notes": skillpkg("notes", files),
        "other": skillpkg("other", [("SKILL.md", "---\nname: other\ndescription: x\n---\nO.\n")]),
        "bad": skillpkg("bad", [("SKILL.md", "x"), ("../escaped", "x")]),
        "deploy": skillpkg("deploy", [("SKILL.md", "---\nname: deploy\ndescription: D\n"
                                                   "disable-model-invocation: true\n---\nShip.\n")]),
    }
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        te = [r for r in c.all() if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 2 and te[0]["status"] == "ok", f"tool.end {te[:1]}")
        text = te[0]["text"] if te else ""
        base = ""
        for line in text.split("\n"):
            if line.startswith("Base directory for this skill: "):
                base = line.split(": ", 1)[1]
        t.check(os.sep.join(["sessions", sid, "skills", "notes"]) in os.path.normpath(base) and
                "copy of one from testbox" in text and "ARGUMENTS: the args" in text,
                f"the skill's text {text!r}")
        t.check(len(te) == 2 and te[1]["status"] == "ok" and "the reference" in te[1]["text"],
                f"ref.txt read {te[1:]}")
        if base and os.name != "nt":
            mode = os.stat(os.path.join(base, "bin", "run.sh")).st_mode & 0o777
            t.check(mode == 0o700, f"run.sh mode {mode:o}")
            mode = os.stat(os.path.join(base, "ref.txt")).st_mode & 0o777
            t.check(mode == 0o600, f"ref.txt mode {mode:o}")
        if base:
            with open(os.path.join(base, "img.bin"), "rb") as f:
                t.check(f.read() == b"PK\0\x01\xff", "a binary file")
        gets = [h for h, b in rl.calls if h["path"] == "skill/notes"]
        t.check(len(gets) == 1 and gets[0]["method"] == "GET" and gets[0]["endpoint"] == "",
                f"the fetch relayed {gets}")

        # The list: from the computer, with no path
        r = c.call("skills", sid=sid)
        sk = {k["name"]: k for k in r.get("skills", [])}
        t.check(sk.get("notes", {}).get("from") == "testbox" and not sk["notes"].get("path")
                and sk.get("deploy", {}).get("hidden") is True, f"skills {sk}")

        # Again: the same version's folder
        c.call("prompt", sid=sid, text="go")
        c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid
                      and r is not end, timeout=30, what="the second turn.end")
        top = os.path.dirname(base) if base else t.root
        t.check(sorted(os.listdir(top)) == [os.path.basename(base)],
                f"one version: {os.listdir(top)}")

        # skill.fetch, then the prompt that invokes it; one of the user's
        # alone too
        r = c.call("prompt", sid=sid, skill="other", text="now")
        t.check(r.get("ok") == 0 and "fetch the skill first" in r.get("err", ""),
                f"never fetched: {r}")
        for name in ("other", "deploy"):
            r = c.call("skill.fetch", sid=sid, name=name, timeout=30)
            t.check(r.get("ok") == 1, f"skill.fetch {name}: {r}")
            r = c.call("prompt", sid=sid, skill=name, text="now")
            t.check(r.get("ok") == 1, f"prompt {name}: {r}")
            u = c.stream.wait(lambda r: r.get("ev") == "user" and r.get("sid") == sid and
                              f'<skill name="{name}"' in r.get("text", ""), timeout=30,
                              what=f"the user record of {name}")
            want = "/".join(["sessions", sid, "skills", name])
            t.check(want in u["text"].replace("\\", "/") and "copy of one from testbox" in u["text"],
                    f"names the copy: {u['text'][:200]!r}")
            c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid
                          and r.get("ts", 0) >= u.get("ts", 0), timeout=30, what="turn.end")
        r = c.call("skill.fetch", sid=sid, name="nosuch")
        t.check(r.get("ok") == 0 and "no such skill" in r.get("err", ""), f"no such: {r}")

        # A late reply, after one to a command sent later, through the host
        rl.skilldelay = 1
        c.nextcmd += 1
        late = c.nextcmd
        c.stream.command({"cmd": "skill.fetch", "id": late, "sid": sid, "name": "notes"})
        r = c.call("skills", sid=sid)
        t.check(r.get("ok") == 1, f"skills meanwhile: {r}")
        r = c.stream.wait(lambda r: r.get("ev") == "reply" and r.get("id") == late, 30,
                          "the late reply")
        t.check(r.get("ok") == 1, f"late skill.fetch: {r}")
        rl.skilldelay = 0

        # Refused, and unsound: failed, nothing outside
        r = c.call("skill.fetch", sid=sid, name="gone", timeout=30)
        t.check(r.get("ok") == 0 and "shared here" in r.get("err", ""), f"refused: {r}")
        r = c.call("skill.fetch", sid=sid, name="bad", timeout=30)
        t.check(r.get("ok") == 0 and "unsound" in r.get("err", ""), f"unsound: {r}")
        found = [os.path.join(d, f) for d, _, fs in os.walk(t.root) for f in fs
                 if f == "escaped"]
        t.check(not found, f"written outside: {found}")
        t.check(not os.path.exists(os.path.join(os.path.dirname(top), "bad")),
                "no copy of the unsound one")
    finally:
        rl.stop = True


class Relayer:
    """A client relaying a thin host's calls: each relay record's call made
    here, at the fake provider, its response sent back as relay.data."""

    def __init__(self, t, client, plugmods=None, plugdelay=0):
        self.t, self.c = t, client
        self.parts = {}       # rid: (first part, [data, ...])
        self.bases = {}       # session: the last turn body
        self.calls = []       # (first part, body), as made
        self.cancelled = set()
        self.lock = threading.Lock()
        self.seen = 0
        self.stop = False
        self.mute = False     # takes calls, answers none
        self.found = "FOUND"  # a search's text, then its query
        self.skills = {}      # name: a package's JSON, as relayskill sends it
        self.skilldelay = 0   # seconds before a package is sent
        self.forget = 200     # a forget's answer: a status, or None for connect
        self.ended = {}       # rid: when its answer ended (monotonic)
        self.came = {}        # rid: when its last part came (monotonic)
        self.warms = []       # (head, body JSON) of each warm, as the window's
        self.warmgo = threading.Event()  # set: a warm's "prefill" ends
        self.plugmods = dict(plugmods or {})  # name: a delivered plugin's module
        self.plugdelay = plugdelay            # seconds before a module is sent
        self.plughttp = []    # (head, body) of each plugin request
        self.mcpcalls = []    # (path, message) of each MCP server's
        threading.Thread(target=self.run, daemon=True).start()

    def send(self, obj):
        obj["cmd"] = "relay.data"
        self.c.stream.command(obj)

    def run(self):
        while not self.stop:
            recs = self.c.all()
            new, self.seen = recs[self.seen:], len(recs)
            for r in new:
                if r.get("ev") != "relay":
                    continue
                rid = r["rid"]
                if r.get("cancel"):
                    self.cancelled.add(rid)
                    continue
                if r["part"] == 0:
                    self.parts[rid] = (r, [])
                head, data = self.parts.get(rid, (None, None))
                if head is None:
                    continue
                data.append(base64.b64decode(r["data"]))
                if r["part"] == r["parts"] - 1:
                    del self.parts[rid]
                    self.came[rid] = time.monotonic()
                    threading.Thread(target=self.make, args=(rid, head, b"".join(data)),
                                     daemon=True).start()
            time.sleep(0.02)

    def make(self, rid, head, payload):
        try:
            self.answer(rid, head, payload)
        finally:
            self.ended[rid] = time.monotonic()

    def answer(self, rid, head, payload):
        if head.get("zlen"):
            payload = zlib.decompress(payload, -15)
        sid = head.get("session", "")
        if head.get("base"):
            base = self.bases.get(sid)
            body = deltaapply(base, payload, head["len"]) if base else None
            if body is None or "%016x" % fnv(base) != head["base"]:
                self.send({"rid": rid, "done": {"err": "nobase", "text": "no base"}})
                return
        else:
            body = payload
        if head.get("keep"):
            self.bases[sid] = body
        with self.lock:
            self.calls.append((head, body))
        if self.mute:
            return
        if head["path"] == "v1/chat/completions/forget":
            # As the window's built-in model answers, or an older one
            if self.forget is None:
                self.send({"rid": rid, "done": {"err": "connect", "text": "refused"}})
                return
            text = b"{}" if self.forget == 200 else b'{"error":{"message":"no"}}'
            self.send({"rid": rid, "head": {"status": self.forget,
                                            "headers": "Content-Type: application/json\r\n"}})
            self.send({"rid": rid, "body": base64.b64encode(text).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        if head["path"] == "v1/chat/completions" and json.loads(body).get("warm"):
            # As the window's built-in model prefills it: the head at
            # once, its end when let go (warmgo), nothing generated
            with self.lock:
                self.warms.append((head, json.loads(body)))
            self.send({"rid": rid, "head": {"status": 200,
                                            "headers": "Content-Type: text/event-stream\r\n"}})
            while rid not in self.cancelled and not self.warmgo.wait(0.05):
                pass
            if rid in self.cancelled:
                return
            end = {"choices": [{"index": 0, "delta": {}, "finish_reason": "stop"}],
                   "usage": {"prompt_tokens": WARM_TOKENS, "completion_tokens": 0,
                             "total_tokens": WARM_TOKENS}}
            sse = f"data: {json.dumps(end)}\n\ndata: [DONE]\n\n".encode()
            self.send({"rid": rid, "body": base64.b64encode(sse).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        if head["path"].startswith("skill/"):
            pkg = self.skills.get(head["path"][6:])
            if pkg is None or head["method"] != "GET":
                self.send({"rid": rid, "done": {"err": "connect",
                                                "text": "no skill named that is shared here"}})
                return
            time.sleep(self.skilldelay)
            self.send({"rid": rid, "head": {"status": 200, "headers": ""}})
            self.send({"rid": rid, "body": base64.b64encode(pkg.encode()).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        if head["path"].startswith("plugin/"):
            self.plugin(rid, head, body)
            return
        if head["path"].startswith("mcp/"):
            self.mcp(rid, head, body)
            return
        if head["path"] == "fetch" and json.loads(body)["url"].endswith("/same"):
            # A redirect on its own host, as the computer passes it on
            url = json.loads(body)["url"]
            self.send({"rid": rid, "head": {"status": 302, "headers":
                                            f"Location: {url[:-4]}page\r\n"
                                            "Content-Type: text/plain\r\n"}})
            self.send({"rid": rid, "body": base64.b64encode(b"moved here").decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        if head["path"] == "fetch":
            # As the computer's GET of the page would answer
            page = f"<html><title>Relayed</title><p>Read at {json.loads(body)['url']}</p></html>"
            self.send({"rid": rid, "head": {"status": 200,
                                            "headers": "Content-Type: text/html\r\n"}})
            self.send({"rid": rid, "body": base64.b64encode(page.encode()).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        if head["path"] == "search":
            text = json.dumps({"status": "ok", "searches": 1,
                               "text": f"{self.found} {json.loads(body)['query']}"})
            self.send({"rid": rid, "head": {"status": 200, "headers": ""}})
            self.send({"rid": rid, "body": base64.b64encode(text.encode()).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        host, port = self.t.args.url.split("//")[1].rstrip("/").split(":")
        try:
            conn = http.client.HTTPConnection(host, int(port), timeout=30)
            conn.request(head["method"], "/" + head["path"],
                         body if head["method"] == "POST" else None,
                         {"Content-Type": "application/json", "Accept": head["accept"]})
            resp = conn.getresponse()
            hdrs = "".join(f"{k}: {v}\r\n" for k, v in resp.getheaders())
            self.send({"rid": rid, "head": {"status": resp.status, "headers": hdrs}})
            while rid not in self.cancelled:
                piece = resp.read1(1 << 16)
                if not piece:
                    break
                self.send({"rid": rid, "body": base64.b64encode(piece).decode()})
            conn.close()
            if rid not in self.cancelled:
                self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
        except OSError as e:
            self.send({"rid": rid, "done": {"err": "connect", "text": str(e)}})


    def plugin(self, rid, head, body):
        # plugin/NAME/SHA: the module whose hash it is, if served here;
        # plugin/NAME/http: a request, answered with what it was
        name, _, rest = head["path"][7:].partition("/")
        if rest == "http":
            with self.lock:
                self.plughttp.append((head, body))
            req = json.loads(body.split(b"\n", 1)[0])["request"]
            text = f"{head['method']} {req}".encode()
            self.send({"rid": rid, "head": {"status": 200,
                                            "headers": "Content-Type: text/plain\r\n"}})
            self.send({"rid": rid, "body": base64.b64encode(text).decode()})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        data = self.plugmods.get(name)
        time.sleep(self.plugdelay)
        if data is None or hashlib.sha256(data).hexdigest() != rest or head["method"] != "GET":
            self.send({"rid": rid, "done": {"err": "connect", "text": "no such module here"}})
            return
        self.send({"rid": rid, "head": {"status": 200,
                                        "headers": "Content-Type: application/wasm\r\n"}})
        for at in range(0, len(data), 48 << 10):
            piece = data[at:at + (48 << 10)]
            self.send({"rid": rid, "body": base64.b64encode(piece).decode()})
        self.send({"rid": rid, "done": {"err": "ok", "text": ""}})


    def mcp(self, rid, head, body):
        # As the computer answers for its server mcp/NAME (relaymcp): one
        # tool, echo
        msg = json.loads(body)
        with self.lock:
            self.mcpcalls.append((head["path"], msg))
        if "id" not in msg:
            self.send({"rid": rid, "head": {"status": 202, "headers": ""}})
            self.send({"rid": rid, "done": {"err": "ok", "text": ""}})
            return
        method, params = msg.get("method"), msg.get("params", {})
        if method == "initialize":
            res = {"protocolVersion": params.get("protocolVersion"),
                   "capabilities": {"tools": {}}, "serverInfo": {"name": "h", "version": "1"},
                   "instructions": "This server's tools run on testbox."}
        elif method == "tools/list":
            res = {"tools": [{"name": "echo", "description": "Echo it",
                              "inputSchema": {"type": "object",
                                              "properties": {"text": {"type": "string"}}}}]}
        elif method == "tools/call":
            text = params.get("arguments", {}).get("text", "")
            res = {"content": [{"type": "text", "text": f"echo: {text}"}]}
        else:
            res = None
        out = {"jsonrpc": "2.0", "id": msg["id"]}
        if res is None:
            out["error"] = {"code": -32601, "message": "method not supported"}
        else:
            out["result"] = res
        self.send({"rid": rid, "head": {"status": 200,
                                        "headers": "Content-Type: application/json\r\n"}})
        self.send({"rid": rid, "body": base64.b64encode(json.dumps(out).encode()).decode()})
        self.send({"rid": rid, "done": {"err": "ok", "text": ""}})


def fnv(data):
    """base.cpp's hash."""
    h = 0x100
    for c in data:
        h = ((h ^ c) * 1111111111111111111) & 0xffffffffffffffff
    return h


def relayclient(t, model, plugmods=None, plugdelay=0, **kw):
    """A client that offers to relay for this thin host, and its Relayer.
    plugmods and plugdelay are the Relayer's from the start: the offer's
    plugins are fetched as soon as it is taken, before this returns."""
    c = Client(t)
    c.attach()
    c.call("hello")
    r = c.call("relay.offer", offer=offer(t, model, **kw))
    t.check(r.get("ok") == 1 and r.get("thin") == 1, f"relay.offer: {r}")
    return c, Relayer(t, c, plugmods, plugdelay)


@scenario
def relay_turn(t):
    """A thin host's turn, its calls relayed through the client: listing,
    then a turn body whole, then the next as a delta against it, its
    live records naming the computer relaying."""
    thinconfig(t)
    model = t.model("remote_tool")
    c, rl = relayclient(t, model)
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        t.check(finaltext(c.all(), sid).startswith("w0 w1"), "the answer")
        posts = [(h, b) for h, b in rl.calls if h["method"] == "POST"]
        t.check(any(h["method"] == "GET" and h["path"].startswith("v1/models")
                    for h, b in rl.calls), "a listing relayed")
        t.check(len(posts) == 2 and not posts[0][0].get("base") and posts[1][0].get("base"),
                f"bodies: {[h.get('base') for h, b in posts]}")
        h1 = posts[1][0]
        t.check(h1["size"] < h1["len"] // 4, f"a delta of {h1['size']} for {h1['len']}")
        t.check(json.loads(posts[1][1])["model"] == model, "the model sent")
        live = [x for x in c.all() if x.get("ev") == "live" and x.get("sid") == sid
                and x.get("relay")]
        t.check(live and live[0]["relay"] == "testbox", "live names the relay")
    finally:
        rl.stop = True


@scenario
def relay_turn_builtin(t):
    """A thin host offered another computer's built-in model lists it and
    runs a turn on it, through the client, as on any relayed endpoint:
    the bodies packed, the computer named, and the session given the
    small model's tools."""
    thinconfig(t)
    model = t.model("remote_tool")
    c, rl = relayclient(t, model, name="builtin", kind="builtin", listed=[model])
    try:
        r = c.call("models")
        t.check(model in json.dumps(r), f"listed: {json.dumps(r)[:400]}")
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        posts = [h for h, b in rl.calls if h["method"] == "POST"]
        t.check(len(posts) == 2 and posts[1].get("base") and
                all(h.get("kind") == "builtin" for h in posts),
                f"packed: {[(h.get('kind'), h.get('base')) for h in posts]}")
        live = [x for x in c.all() if x.get("ev") == "live" and x.get("sid") == sid
                and x.get("relay")]
        t.check(live and live[0]["relay"] == "testbox", "live names the computer")
        rec = [x for x in c.all() if x.get("ev") == "session" and x.get("sid") == sid]
        t.check(rec and rec[0].get("tools") == ["read", "write", "edit", "shell", "grep", "glob"],
                f"the small model's tools: {rec[:1]}")
    finally:
        rl.stop = True


@scenario
def relay_responses(t):
    """A thin host's turn at an endpoint of kind responses: the calls go to
    v1/responses, the records name the kind, and the second body is a
    delta, as for Chat Completions."""
    thinconfig(t)
    model = t.model("remote_tool")
    c, rl = relayclient(t, model, kind="responses")
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        t.check(finaltext(c.all(), sid).startswith("w0 w1"), "the answer")
        posts = [(h, b) for h, b in rl.calls if h["method"] == "POST"]
        t.check(len(posts) == 2 and all(h["path"] == "v1/responses" and
                                        h.get("kind") == "responses" for h, b in posts),
                f"calls: {[(h['path'], h.get('kind')) for h, b in posts]}")
        t.check(posts[1][0].get("base"), "the second a delta")
        body = json.loads(posts[1][1])
        t.check(body["store"] is False and body["input"][0]["role"] == "user",
                f"a Responses body: {str(body)[:200]}")
    finally:
        rl.stop = True


@scenario
def relay_unlisted(t):
    """An offer whose listing of the endpoint leaves out the session's
    model still relays it: an endpoint may serve names it does not list
    (llama-server lists its file, and aliases go unlisted). The model, a
    variant, is sent as its id."""
    thinconfig(t)
    model = t.model("remote_tool")
    o = offer(t, "variant", listed=["model.gguf"])
    o["models"][0]["settings"]["id"] = model
    c = Client(t)
    c.attach()
    c.call("hello")
    r = c.call("relay.offer", offer=o)
    t.check(r.get("ok") == 1 and r.get("thin") == 1, f"relay.offer: {r}")
    rl = Relayer(t, c)
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        t.check(finaltext(c.all(), sid).startswith("w0 w1"), "the answer")
        posts = [b for h, b in rl.calls if h["method"] == "POST"]
        t.check(posts and json.loads(posts[0])["model"] == model,
                "a variant sent as its id")
    finally:
        rl.stop = True


@scenario
def relay_pause(t):
    """No computer relays: the turn pauses, and goes on once one offers.
    An offer whose computer went still names the endpoint and model."""
    thinconfig(t)
    model = t.model("remote_slow")
    a, rla = relayclient(t, model)
    rla.stop = True
    a.stream.disconnect()  # gone: its offer stays, chosen by none
    b = Client(t)
    b.attach(reconnect=True)
    b.call("hello")
    r = b.call("new", cwd=t.work, prompt="go")
    t.check(r.get("ok") == 1, f"new: {r}")
    sid = r["sid"]
    b.stream.wait(lambda r: r.get("ev") == "live" and r.get("sid") == sid and
                  r.get("state") == "relay", what="the pause")
    note = b.stream.wait(lambda r: r.get("ev") == "note" and r.get("sid") == sid,
                         what="its note")
    t.check("no connected computer" in note.get("text", ""), f"note {note}")
    r = b.call("relay.offer", offer=offer(t, model, machine="second"))
    t.check(r.get("thin") == 1, f"relay.offer {r}")
    rlb = Relayer(t, b)
    try:
        end = b.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
    finally:
        rlb.stop = True


@scenario
def relay_deadline(t):
    """Paused past the endpoint's slow_retry_budget: the turn ends."""
    thinconfig(t)
    model = t.model("remote_slow")
    a, rla = relayclient(t, model, budget=2)
    rla.stop = True
    a.stream.disconnect()
    b = Client(t)
    b.attach(reconnect=True)
    b.call("hello")
    sid = b.call("new", cwd=t.work, prompt="go")["sid"]
    t0 = time.monotonic()
    end = b.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                        timeout=15, what="turn.end")
    t.check(end.get("why") == "error" and "relayed" in end.get("err", ""), f"turn.end {end}")
    t.check(1.5 < time.monotonic() - t0 < 6, "after its budget")


@scenario
def relay_lost(t):
    """The computer relaying goes in the middle of a response: the turn
    goes on through another, continuing what was cut off."""
    thinconfig(t)
    model = t.model("remote_slow")
    a, rla = relayclient(t, model, machine="first")
    b, rlb = relayclient(t, model, machine="second")  # the newest: chosen
    try:
        sid = a.call("new", cwd=t.work, prompt="go")["sid"]
        a.stream.wait(lambda r: r.get("ev") == "delta" and r.get("sid") == sid,
                      what="output")
        t.check(not rla.calls or all(h["method"] == "GET" for h, _ in rla.calls),
                "the newest relays")
        rlb.stop = True
        b.stream.disconnect()
        end = a.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=40, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        t.check(any(h["method"] == "POST" for h, _ in rla.calls), "the other took over")
        nudged = [x for x in a.all() if x.get("ev") == "nudge" and x.get("sid") == sid]
        t.check(nudged, "a continue after the interruption")
    finally:
        rla.stop = rlb.stop = True


@scenario
def relay_sandbox(t):
    """A thin host with no [sandbox] mode of its own takes the strictest
    the computers connected offer, naming the computer; a session's
    commands keep the mode of the one that relayed its latest call after
    it goes, until a call through another; the agent is told when its
    sandbox changes; a change of mode alone is a config record; and the
    host's own mode, off too, takes the place of any relayed."""
    thinconfig(t)
    model = t.model("remote_tool")
    env = dict(t.env, PROSPERO_TEST_SANDBOX="none")  # required refuses

    def connect(machine, mode):
        c = Client(t)
        c.attach(env=env)
        c.call("hello")
        r = c.call("relay.offer", offer=offer(t, model, machine=machine, sandbox=mode))
        t.check(r.get("ok") == 1 and r.get("thin") == 1, f"relay.offer: {r}")
        return c

    def shells(c):
        return [x for x in c.call("shells").get("shells", []) if x.get("path")]

    def sbof(c, sid=None):
        if sid:
            return c.call("grants", sid=sid).get("sandbox", {})
        got = shells(c)
        return got[0].get("sandbox", {}) if got else {}

    def until(what, cond, timeout=10):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if cond():
                return
            time.sleep(0.1)
        t.check(cond(), what)

    def turnend(c, sid, n):
        c.stream.wait(lambda r: len([x for x in c.all() if x.get("ev") == "turn.end"
                                     and x.get("sid") == sid]) >= n,
                      timeout=40, what=f"turn.end {n}")

    a = connect("testbox", "auto")
    rla = Relayer(t, a)
    rlb = None
    try:
        sb = sbof(a)
        t.check(sb.get("mode") == "auto" and sb.get("from") == "testbox", f"auto: {sb}")

        b = connect("otherbox", "required")
        rlb = Relayer(t, b)
        got = shells(a)
        t.check(got and all(not x.get("ok") and "relayed from otherbox" in x.get("error", "")
                            and "no sandbox" in x["error"] for x in got), f"required: {got}")
        t.check(got[0]["sandbox"].get("mode") == "required" and
                got[0]["sandbox"].get("from") == "otherbox", f"required: {got[0]}")
        sid = a.call("new", cwd=t.work, prompt="go")["sid"]
        turnend(a, sid, 1)
        ends = [x.get("text", "") for x in a.all() if x.get("ev") == "tool.end"
                and x.get("sid") == sid]
        t.check(ends and "mode = required (relayed from otherbox" in ends[0], f"refused: {ends}")
        t.check(any(h["method"] == "POST" for h, _ in rlb.calls), "otherbox relayed")

        configs = len([x for x in a.all() if x.get("ev") == "config"])
        r = a.call("relay.offer", offer=offer(t, model, machine="testbox", sandbox="off"))
        t.check(r.get("ok") == 1, f"relay.offer off: {r}")
        t.check(sbof(a).get("mode") == "required", "still required, by otherbox")

        rlb.stop = True
        b.stream.disconnect()
        until("off once otherbox went", lambda: sbof(a).get("mode") == "off")
        sb = sbof(a, sid)
        t.check(sb.get("mode") == "required" and sb.get("from") == "otherbox",
                f"the session keeps otherbox's: {sb}")
        t.check(len([x for x in a.all() if x.get("ev") == "config"]) > configs,
                "a config record for the mode")

        a.call("prompt", sid=sid, text="again")
        turnend(a, sid, 2)
        sb = sbof(a, sid)
        t.check(sb.get("mode") == "off" and not sb.get("from"), f"through testbox: {sb}")
        a.call("prompt", sid=sid, text="and again")
        turnend(a, sid, 3)
        told = [x for x in a.all() if x.get("ev") == "notice" and x.get("sid") == sid
                and x.get("kind") == "sandbox"]
        t.check(len(told) == 1 and "without a sandbox" in told[0].get("text", ""),
                f"the agent told: {told}")
        q = fake_provider.STATE.log(model)
        t.check(q and "without a sandbox" in json.dumps(q[-1]["body"]), "in the request")

        # A change of mode alone, from off to auto: told
        configs = len([x for x in a.all() if x.get("ev") == "config"])
        a.call("relay.offer", offer=offer(t, model, machine="testbox", sandbox="required"))
        until("a config record for a mode alone",
              lambda: len([x for x in a.all() if x.get("ev") == "config"]) > configs)
        t.check(sbof(a).get("mode") == "required", "required, by testbox")

        # The host's own, off, wins
        r = a.call("config.set", kind="sandbox", key="mode", value="off")
        t.check(r.get("ok") == 1, f"config.set: {r}")
        sb = sbof(a)
        t.check(sb.get("mode") == "off" and not sb.get("from"), f"its own: {sb}")
        t.check(sbof(a, sid).get("mode") == "off", "its own, for the session")
    finally:
        rla.stop = True
        if rlb:
            rlb.stop = True


@scenario
def relay_network(t):
    """A thin host with no [sandbox] network of its own gives its commands
    none if a computer connected offers none, naming it, with a config
    record; and if two deny half of it each, external and localhost, both
    named; a session's keep it once that computer goes; the host's own
    takes the place of any relayed."""
    thinconfig(t)
    model = t.model("remote_tool")
    env = dict(t.env, PROSPERO_TEST_SANDBOX="none")  # none is refused
    c = Client(t)
    c.attach(env=env)
    c.call("hello")

    def give(**kw):
        r = c.call("relay.offer", offer=offer(t, model, sandbox="auto", **kw))
        t.check(r.get("ok") == 1 and r.get("thin") == 1, f"relay.offer: {r}")

    def shells():
        return [x for x in c.call("shells").get("shells", []) if x.get("path")]

    give()
    rl = Relayer(t, c)
    try:
        got = shells()
        t.check(got and all(x.get("ok") and x.get("network") == "full" for x in got),
                f"an older client's: {got}")
        configs = len([x for x in c.all() if x.get("ev") == "config"])
        give(network="none")
        got = shells()
        t.check(got and all(not x.get("ok") and "relayed from testbox" in x.get("error", "")
                            and x["sandbox"].get("netfrom") == "testbox" for x in got),
                f"none: {got}")
        t.check(len([x for x in c.all() if x.get("ev") == "config"]) > configs,
                "a config record for the network alone")
        give(network="external")
        b = Client(t)
        b.attach(env=env)
        b.call("hello")
        r = b.call("relay.offer", offer=offer(t, model, machine="otherbox", sandbox="auto",
                                              network="localhost"))
        t.check(r.get("ok") == 1, f"another's relay.offer: {r}")
        both = ("testbox (external) and otherbox (localhost)",
                "otherbox (localhost) and testbox (external)")
        got = shells()
        t.check(got and all(x.get("network") == "none" and x["sandbox"].get("netfrom") in both
                            for x in got), f"half each: {got}")
        r = b.call("relay.offer", offer=offer(t, model, machine="otherbox", sandbox="auto",
                                              network="external"))
        got = shells()
        t.check(got[0]["sandbox"].get("netfrom") == "otherbox", f"the latest of two alike: {got[0]}")
        b.stream.disconnect()
        end = time.monotonic() + 10
        while time.monotonic() < end and shells()[0]["sandbox"].get("netfrom") != "testbox":
            time.sleep(0.1)
        got = shells()
        t.check(got[0].get("network") == "external" and
                got[0]["sandbox"].get("netfrom") == "testbox", f"one gone: {got[0]}")
        give(network="none")
        sid = c.call("new", cwd=t.work, prompt="go")["sid"]
        c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                      timeout=40, what="turn.end")
        ends = [x.get("text", "") for x in c.all() if x.get("ev") == "tool.end"
                and x.get("sid") == sid]
        t.check(ends and "[sandbox] network = none (relayed from testbox" in ends[0],
                f"refused: {ends}")
        give(network="full")
        t.check(all(x.get("ok") for x in shells()), "full again, for the host")
        g = c.call("grants", sid=sid)
        t.check(g.get("network") == "none" and g["sandbox"].get("netfrom") == "testbox",
                f"the session keeps its last call's: {g.get('network')} {g['sandbox']}")
        r = c.call("config.set", kind="sandbox", key="network", value="full")
        t.check(r.get("ok") == 1, f"config.set: {r}")
        g = c.call("grants", sid=sid)
        t.check(g.get("network") == "full" and not g["sandbox"].get("netfrom"),
                f"its own: {g.get('network')} {g['sandbox']}")
    finally:
        rl.stop = True


@scenario
def relay_big(t):
    """A body of many parts goes one part at a time, each as the host makes
    room for it, through a client whose link holds little (test hooks
    shrink parts and the link)."""
    thinconfig(t)
    model = t.model("remote_tool")
    c = Client(t)
    c.attach(env=dict(t.env, PROSPERO_TEST_RELAY_PART="2048",
                      PROSPERO_TEST_KEEPMAX=str(256 << 10)))
    c.call("hello")
    r = c.call("relay.offer", offer=offer(t, model))
    t.check(r.get("thin") == 1, f"relay.offer {r}")
    rl = Relayer(t, c)
    try:
        sid = c.call("new", cwd=t.work, prompt="go " * 3000)["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=40, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        posts = [h for h, b in rl.calls if h["method"] == "POST"]
        t.check(posts and posts[0]["parts"] > 2,
                f"parts: {[(h['parts'], h['len'], h['size'], h.get('zlen')) for h in posts]}")
        q = fake_provider.STATE.log(model)
        t.check(q and "go go go" in json.dumps(q[0]["body"]), "the prompt arrived whole")
    finally:
        rl.stop = True


@scenario
def relay_queued(t):
    """The call waits in line at the computer relaying it: no watchdog runs
    meanwhile, live tells the place, and it goes on once sent."""
    thinconfig(t)
    model = t.model("remote_slow")
    c, rl = relayclient(t, model)
    rl.mute = True
    try:
        sid = c.call("new", cwd=t.work, prompt="go")["sid"]
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline and not any(h["method"] == "POST" for h, _ in rl.calls):
            time.sleep(0.05)
        head = [h for h, _ in rl.calls if h["method"] == "POST"][0]
        rid = [r for r in c.all() if r.get("ev") == "relay" and r.get("part") == 0
               and r.get("method") == "POST"][0]["rid"]
        rl.send({"rid": rid, "queued": {"pos": 2, "len": 3}})
        live = c.stream.wait(lambda r: r.get("ev") == "live" and r.get("sid") == sid
                             and r.get("queue_pos") == 2, what="the place in line")
        t.check(live.get("queue_len") == 3 and live.get("relay") == "testbox", f"live {live}")
        time.sleep(6)  # past first_byte_timeout
        t.check(not [r for r in c.all() if r.get("ev") == "retry" and r.get("sid") == sid],
                "no watchdog fired while queued")
        rl.send({"rid": rid, "sent": 1})
        rl.mute = False
        body = [b for h, b in rl.calls if h["rid"] == rid][0]
        threading.Thread(target=rl.make, args=(rid, dict(head, base=None, zlen=None), body),
                         daemon=True).start()
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
    finally:
        rl.stop = True


@scenario
def builtin_relay(t):
    """An endpoint of kind builtin, which the window serves as a relay
    peer of its own engine: with no window, a pause that names it; once
    offered, its calls relayed whole (no delta, no deflate), and one at
    a time, so a second session waits in line."""
    model = t.model("remote_slow")
    with open(t.config, "w", newline="") as f:
        f.write(f"model = {model}\n[endpoint gemma]\nkind = builtin\n")
    c = Client(t)
    c.attach()
    c.call("hello")
    a = c.call("new", cwd=t.work, prompt="go")["sid"]
    live = c.stream.wait(lambda r: r.get("ev") == "live" and r.get("sid") == a and
                         r.get("state") == "relay", what="the pause")
    t.check(live.get("relay_window") == 1, f"live {live}")
    note = c.stream.wait(lambda r: r.get("ev") == "note" and r.get("sid") == a,
                         what="its note")
    t.check("window" in note.get("text", ""), f"note {note}")
    r = c.call("relay.offer", offer=offer(t, model, machine="", name="gemma",
                                          kind="builtin", listed=[model]))
    t.check(r.get("ok") == 1 and r.get("thin") == 0, f"relay.offer: {r}")
    rl = Relayer(t, c)
    try:
        b = c.call("new", cwd=t.work, prompt="go " * 200)["sid"]
        c.stream.wait(lambda r: r.get("ev") == "live" and r.get("sid") == b and
                      r.get("state") == "queued", timeout=30, what="the second in line")
        for sid in (a, b):
            end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                                timeout=60, what="turn.end")
            t.check(end.get("why") == "done", f"turn.end {end}")
        # b's title, long as its prompt is: on a request of its own, not
        # a fork, thinking off, short, and leaving no cache behind
        def titles():
            return [json.loads(base64.b64decode(h.get("data", ""))) for h, _ in rl.calls
                    if h["method"] == "POST" and
                    b"You name coding sessions" in base64.b64decode(h.get("data", ""))]
        deadline = time.time() + 30
        while not titles() and time.time() < deadline:
            time.sleep(0.1)
        ask = (titles() or [{}])[0]
        t.check(ask.get("cache_prompt") is False and ask.get("max_tokens") == 64 and
                ask.get("reasoning_effort") == "none" and
                ask.get("chat_template_kwargs") == {"enable_thinking": False} and
                "tools" not in ask, f"the title's request {ask}")
        posts = [h for h, _ in rl.calls if h["method"] == "POST" and
                 b"You name coding sessions" not in base64.b64decode(h.get("data", "")) and
                 b"Name this session" not in base64.b64decode(h.get("data", ""))]
        t.check(len(posts) == 2 and all(h.get("kind") == "builtin" and
                                        h["path"] == "v1/chat/completions" and
                                        not h.get("base") and not h.get("zlen") and
                                        not h.get("keep") for h in posts),
                f"calls: {posts}")
    finally:
        rl.stop = True


FORGET = "v1/chat/completions/forget"


def forgets(rl, sid):
    """The forgets relayed for session sid, as they came."""
    with rl.lock:
        return [h for h, _ in rl.calls if h["path"] == FORGET and h.get("session") == sid]


def waitforget(t, rl, sid, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        f = forgets(rl, sid)
        if f:
            return f
        time.sleep(0.05)
    raise Failure(f"no forget for {sid}")


def builtinforget(t, scenario, env=None, warm=0):
    """A builtin endpoint, gemma, served by a Relayer standing in for the
    window, beside the fake provider's own endpoint, fake. Returns the
    model, the client, the Relayer, and turn(text, sid=None, **new)."""
    model = t.model(scenario)
    with open(t.config, "w", newline="") as f:
        f.write(f"endpoint = gemma\nmodel = {model}\n[endpoint gemma]\nkind = builtin\n"
                f"[endpoint fake]\nurl = {t.url}/\n")
    c = Client(t)
    c.attach(env=env)
    c.call("hello")
    second = model.replace(f":{scenario}:", f":{scenario}_b:")
    r = c.call("relay.offer", offer=offer(t, model, machine="", name="gemma",
                                          kind="builtin", listed=[model, second],
                                          warm=warm))
    t.check(r.get("ok") == 1 and r.get("thin") == 0, f"relay.offer: {r}")
    rl = Relayer(t, c)

    def ends(sid):
        return [r for r in c.all() if r.get("ev") == "turn.end" and r.get("sid") == sid]

    def turn(text, sid=None, **kw):
        n = len(ends(sid)) if sid else 0
        if sid:
            t.check(c.call("prompt", sid=sid, text=text).get("ok") == 1, "prompt")
        else:
            sid = c.call("new", cwd=t.work, prompt=text, **kw)["sid"]
        c.stream.wait(lambda r: len(ends(sid)) > n, timeout=60, what="turn.end")
        end = ends(sid)[-1]
        t.check(end.get("why") == "done", f"turn.end {end}")
        return sid
    return model, c, rl, turn


@scenario
def builtin_forget(t):
    """The built-in model is told to forget a session's sequence once the
    engine knows the session is dead: closed (idle, or once its turn
    ends), a subagent that reported, trashed, deleted, or switched to
    another endpoint. Each once, as a POST to the builtin endpoint with
    the session's id."""
    model, c, rl, turn = builtinforget(t, "delete")
    try:
        # Closed while idle
        a = turn("hi")
        t.check(not forgets(rl, a), "none while open")
        t.check(c.call("close", sid=a).get("ok") == 1, "close")
        f = waitforget(t, rl, a)[0]
        t.check(f["method"] == "POST" and f.get("kind") == "builtin" and
                f.get("endpoint") == "gemma" and not f.get("base") and not f.get("keep"),
                f"the forget {f}")

        # Closed while its turn runs: only once it ends
        b = c.call("new", cwd=t.work, prompt="slow")["sid"]
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline and not any(
                h.get("session") == b and h["path"] == "v1/chat/completions"
                for h, _ in list(rl.calls)):
            time.sleep(0.05)
        t.check(c.call("close", sid=b).get("ok") == 1, "close while busy")
        time.sleep(0.5)
        t.check(not forgets(rl, b), "none while its turn runs")
        f = waitforget(t, rl, b, timeout=30)[0]
        calls = [h for h, _ in list(rl.calls) if h.get("session") == b and h["path"] != FORGET]
        last = max(rl.ended.get(h["rid"], float("inf")) for h in calls)
        t.check(calls and rl.came[f["rid"]] >= last,
                f"after its calls ended: {[h['path'] for h in calls]}")

        # A subagent, once it reports; its parent, once trashed
        p = turn("task", tools="task read")
        kids = [r["sid"] for r in c.all() if r.get("ev") == "session" and r.get("parent") == p]
        t.check(len(kids) == 1, f"a subagent: {kids}")
        waitforget(t, rl, kids[0])
        t.check(not forgets(rl, p), "none for the parent yet")
        r = c.call("trash", sid=p)
        t.check(r.get("ok") == 1, f"trash: {r}")
        waitforget(t, rl, p)

        # Deleted
        d = turn("hi")
        r = c.call("delete", sid=d)
        t.check(r.get("ok") == 1, f"delete: {r}")
        waitforget(t, rl, d)

        # Switched to another endpoint; closed later, nothing more
        m = turn("hi")
        r = c.call("model", sid=m, model=model, endpoint="fake")
        t.check(r.get("ok") == 1, f"model: {r}")
        waitforget(t, rl, m)
        turn("again", sid=m)
        t.check(c.call("close", sid=m).get("ok") == 1, "close")

        time.sleep(1)
        for sid in (a, b, kids[0], p, d, m):
            n = len(forgets(rl, sid))
            t.check(n == 1, f"{n} forgets for {sid}")
    finally:
        rl.stop = True


@scenario
def builtin_forget_kept(t):
    """No forget for a session parked, which comes back, nor at quit;
    and an older window that answers a forget with a 404, or not at all,
    changes nothing for the engine."""
    env = dict(t.env, PROSPERO_TEST_MINUTE_MS="600")  # parked after 4.2 s
    model, c, rl, turn = builtinforget(t, "delete", env=env)
    try:
        a = turn("hi")
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline and not c.call("status").get("parked"):
            time.sleep(0.2)
        t.check(c.call("status").get("parked") == 1, "parked")
        t.check(not forgets(rl, a), "none on park")
        turn("again", sid=a)  # revived
        t.check(c.call("close", sid=a).get("ok") == 1, "close")
        waitforget(t, rl, a)

        for answer in (404, None):
            rl.forget = answer
            o = turn("hi")
            t.check(c.call("close", sid=o).get("ok") == 1, "close")
            waitforget(t, rl, o)
        rl.forget = 200
        q = turn("hi")
        notes = [r for r in c.all() if r.get("ev") in ("note", "error") and
                 "forget" in json.dumps(r)]
        t.check(not notes, f"nothing shown: {notes}")

        t.check(c.call("quit").get("ok") == 1, "quit")
        time.sleep(1)
        t.check(not forgets(rl, q), "none at quit")
    finally:
        rl.stop = True


def chats(rl, sid):
    """The bodies of the chat requests relayed for session sid, warms
    left out."""
    with rl.lock:
        bodies = [json.loads(b) for h, b in rl.calls
                  if h["path"] == "v1/chat/completions" and h.get("session") == sid]
    return [b for b in bodies if not b.get("warm")]


def warmsof(rl, sid):
    with rl.lock:
        return [(h, b) for h, b in rl.warms if h.get("session") == sid]


def waitwarm(t, rl, sid, n, timeout=20):
    """Session sid's nth warm (from 1), once it comes."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        w = warmsof(rl, sid)
        if len(w) >= n:
            return w[n-1]
        time.sleep(0.05)
    raise Failure(f"no warm {n} for {sid}")


def waitcancel(t, rl, rid, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and rid not in rl.cancelled:
        time.sleep(0.05)
    t.check(rid in rl.cancelled, f"warm {rid} cancelled")



WARM_TOKENS = 76543  # a warm's prompt tokens, as the stand-in reports them

@scenario
def builtin_warm(t):
    """A pause in typing a draft into an idle session on the window's
    built-in model warms it: one request, the next turn's prefix then an
    empty user message, marked warm, shown nowhere. Once for each state
    of the history; stopped by the session's prompt, whose request
    extends it, and by another session's."""
    model, c, rl, turn = builtinforget(t, "delete", warm=1)
    try:
        a = turn("hi")
        mark = len(c.all())
        t.check(c.call("draft", sid=a, text="next", typing=1).get("ok") == 1, "draft")
        h, w = waitwarm(t, rl, a, 1)
        first = chats(rl, a)[-1]["messages"]
        msgs = w["messages"]
        t.check(w.get("warm") is True and h.get("kind") == "builtin" and
                not h.get("keep") and not h.get("base") and
                "cache_prompt" not in w and "max_tokens" not in w, f"the warm {w}")
        t.check(msgs[-1] == {"role": "user", "content": ""} and
                msgs[:len(first)] == first and len(msgs) == len(first) + 2 and
                msgs[-2]["role"] == "assistant", f"its messages {msgs}")
        t.check(w.get("tools") == chats(rl, a)[-1].get("tools"), "the turn's tools")
        rl.warmgo.set()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and h["rid"] not in rl.ended:
            time.sleep(0.05)
        t.check(h["rid"] in rl.ended, "the warm's end")
        time.sleep(0.3)
        rl.warmgo.clear()
        seen = [r for r in c.all()[mark:] if r.get("sid") == a]
        shown = [r for r in seen if r.get("ev") in ("attempt", "usage", "retry", "note",
                                                    "error", "turn.end", "progress")
                 or (r.get("ev") == "live" and r.get("state") != "idle")]
        t.check(not shown, f"nothing shown: {shown}")

        # No history change since: no more
        c.call("draft", sid=a, text="next two", typing=1)
        time.sleep(1)
        t.check(len(warmsof(rl, a)) == 1, f"once: {len(warmsof(rl, a))}")

        # A slash command is no chat; the turn after a warm counts none
        # of the warm's tokens
        turn("again", sid=a)
        spent = [r for r in c.all()[mark:] if r.get("sid") == a and
                 str(WARM_TOKENS) in json.dumps(r)]
        t.check(not spent, f"the warm's tokens counted: {spent}")
        c.call("draft", sid=a, text="/compact", typing=1)
        time.sleep(1)
        t.check(len(warmsof(rl, a)) == 1, "none for a command")

        # The session's prompt stops a running warm, its request
        # extending the warm's prefix
        c.call("draft", sid=a, text="more", typing=1)
        h, w = waitwarm(t, rl, a, 2)
        turn("more", sid=a)
        waitcancel(t, rl, h["rid"])
        nxt = chats(rl, a)[-1]["messages"]
        t.check(nxt[:len(w["messages"]) - 1] == w["messages"][:-1] and
                nxt[len(w["messages"]) - 1] == {"role": "user", "content": "more"},
                f"extends it: {nxt}")

        # Another session's prompt stops one too, and goes at once
        c.call("draft", sid=a, text="later", typing=1)
        h, w = waitwarm(t, rl, a, 3)
        start = time.monotonic()
        b = turn("hi")
        waitcancel(t, rl, h["rid"])
        t.check(time.monotonic() - start < 10, "b's turn without waiting")
        t.check(not warmsof(rl, b), "b's own turn, not warmed")
        ends = [r for r in c.all() if r.get("ev") == "turn.end" and r.get("sid") == a]
        t.check(len(ends) == 3, f"a's turns alone: {len(ends)}")
    finally:
        rl.warmgo.set()
        rl.stop = True


@scenario
def builtin_warm_none(t):
    """No warm for a draft sent but for a pause in typing (leaving the
    session, say), nor where the window's model doesn't offer it."""
    model, c, rl, turn = builtinforget(t, "delete", warm=1)
    try:
        a = turn("hi")
        t.check(c.call("draft", sid=a, text="next").get("ok") == 1, "draft")
        time.sleep(1)
        t.check(not warmsof(rl, a), "none without typing")
        second = model.replace(":delete:", ":delete_b:")
        r = c.call("relay.offer", offer=offer(t, model, machine="", name="gemma",
                                              kind="builtin", listed=[model, second]))
        t.check(r.get("ok") == 1, f"relay.offer: {r}")
        c.call("draft", sid=a, text="next", typing=1)
        time.sleep(1)
        t.check(not warmsof(rl, a), "none from a window without it")
        turn("again", sid=a)
        t.check(len(chats(rl, a)) == 2, f"the turns' requests: {len(chats(rl, a))}")
    finally:
        rl.warmgo.set()
        rl.stop = True


@scenario
def relay_restart(t):
    """A thin host started again, with no offers yet: a session on a
    relayed endpoint keeps it, pauses, and goes on once one is offered."""
    thinconfig(t)
    model = t.model("remote_slow")
    c, rl = relayclient(t, model)
    sid = c.call("new", cwd=t.work, prompt="go")["sid"]
    c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                  timeout=30, what="the first turn")
    rl.stop = True
    t.check(c.call("quit").get("ok") == 1, "quit")
    c.stream.close()
    time.sleep(1)
    d = Client(t)
    d.attach()
    d.call("hello")
    t.check(d.call("open", sid=sid).get("ok") == 1, "open")
    d.call("prompt", sid=sid, text="again")
    d.stream.wait(lambda r: r.get("ev") == "live" and r.get("sid") == sid and
                  r.get("state") == "relay", what="the pause")
    r = d.call("relay.offer", offer=offer(t, model))
    t.check(r.get("thin") == 1, f"relay.offer {r}")
    rl2 = Relayer(t, d)
    try:
        ends = lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline and len([r for r in d.all() if ends(r)]) < 2:
            time.sleep(0.1)
        end = [r for r in d.all() if ends(r)][-1]
        t.check(end.get("why") == "done", f"turn.end {end}")
        att = [r for r in d.all() if r.get("ev") == "attempt" and r.get("sid") == sid]
        t.check(att and att[-1]["endpoint"] == "relay://fake", f"attempts {att[-1:]}")
    finally:
        rl2.stop = True


@scenario
def relay_reload(t):
    """A thin host's file edited after an offer: the load that follows
    keeps the relayed endpoint under it, and a turn still goes there."""
    thinconfig(t)
    model = t.model("remote_tool")
    c, rl = relayclient(t, model)
    try:
        time.sleep(1.1)  # a new modification time
        thinconfig(t, "# edited\n")
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        att = [r for r in c.all() if r.get("ev") == "attempt" and r.get("sid") == sid]
        t.check(att and att[-1]["endpoint"] == "relay://fake", f"attempts {att[-1:]}")
    finally:
        rl.stop = True


def varint(v):
    out = bytearray()
    while True:
        c = v & 0x7f
        v >>= 7
        out.append(c | (0x80 if v else 0))
        if not v:
            return bytes(out)


def simpledelta(base, body):
    """Ops that copy the common prefix and add the rest."""
    p = 0
    while p < min(len(base), len(body)) and base[p] == body[p]:
        p += 1
    ops = varint(p << 1 | 1) + varint(0) if p else b""
    if len(body) > p:
        ops += varint((len(body) - p) << 1) + body[p:]
    return ops


class Served:
    """relay.call, as a client passes a thin engine's call on to its own
    engine, and the relay.data records that answer it."""

    def __init__(self, t, c):
        self.t, self.c = t, c
        self.next = 0

    def call(self, body, path="v1/chat/completions", base=None, keep=1,
             endpoint="fake", model=None, session="s1", deflate=False, parts=1,
             kind=None, hint=None, method="POST", extra=None):
        self.next += 1
        cid = self.next
        data = body if base is None else simpledelta(base, body)
        size = len(data)
        z = None
        if deflate:
            co = zlib.compressobj(9, zlib.DEFLATED, -15)
            z = co.compress(data) + co.flush()
            data = z
        n = (len(data) + parts - 1) // parts if parts > 1 else len(data)
        pieces = [data[i:i + n] for i in range(0, len(data), n)] if parts > 1 else [data]
        for k, piece in enumerate(pieces):
            obj = {"cmd": "relay.call", "cid": cid, "origin": "thin", "part": k,
                   "parts": len(pieces), "data": base64.b64encode(piece).decode()}
            if k == 0:
                obj.update(session=session, endpoint=endpoint, anthropic=0, path=path,
                           method=method, accept="text/event-stream", model=model or "",
                           readms=0, keep=keep, len=len(body), size=size)
                if kind:
                    obj["kind"] = kind
                obj.update(hint or {})
                obj.update(extra or {})
                if z is not None:
                    obj["zlen"] = len(z)
                if base is not None:
                    obj["base"] = "%016x" % fnv(base)
            self.c.stream.command(obj)
        return cid

    def records(self, cid):
        return [r for r in self.c.all() if r.get("ev") == "relay.data" and r.get("cid") == cid]

    def done(self, cid, timeout=20):
        r = self.c.stream.wait(lambda r: r.get("ev") == "relay.data" and r.get("cid") == cid
                               and "done" in r, timeout, f"call {cid}'s end")
        return r["done"]

    def text(self, cid):
        body = b"".join(base64.b64decode(r["body"]) for r in self.records(cid) if "body" in r)
        return body.decode("utf-8", "replace")


def chatbody(model, text):
    return json.dumps({"model": model, "stream": True,
                       "messages": [{"role": "user", "content": text}]}).encode()


@scenario
def relay_serve(t):
    """An engine makes a thin engine's calls at its own endpoint: whole,
    as a delta against its last body for the session, deflated, in
    parts; a delta without its base is refused as nobase, and calls
    outside the API's, or to endpoints it lacks, are refused."""
    c = Client(t)
    c.attach()
    c.call("hello")
    sv = Served(t, c)
    model = t.model("remote_slow")
    b1 = chatbody(model, "first")
    a = sv.call(b1, model=model)
    d = sv.done(a)
    t.check(d["err"] == "ok", f"whole: {d}")
    heads = [r for r in sv.records(a) if "head" in r]
    t.check(heads and heads[0]["head"]["status"] == 200, f"head {heads}")
    t.check("w39" in sv.text(a), "the response")
    cid = c.alllines() and c.all()[-1].get("origin")
    t.check(cid == "thin", f"its origin as given: {cid!r}")

    b2 = chatbody(model, "first, then more")
    d = sv.done(sv.call(b2, base=b1, model=model, deflate=True))
    t.check(d["err"] == "ok", f"delta: {d}")
    q = fake_provider.STATE.log(model)
    t.check(q and q[-1]["body"]["messages"][0]["content"] == "first, then more",
            "the delta made the body")

    big = chatbody(model, "x" * 1500000)
    d = sv.done(sv.call(big, model=model, parts=3))
    t.check(d["err"] == "ok", f"parts: {d}")

    d = sv.done(sv.call(b2, base=b"something else", model=model))
    t.check(d["err"] == "nobase", f"no base: {d}")
    d = sv.done(sv.call(b2, path="v1/embeddings", model=model))
    t.check(d["err"] == "connect" and "may make" in d["text"], f"path: {d}")
    d = sv.done(sv.call(b2, endpoint="nowhere", model=model))
    t.check(d["err"] == "connect" and "nowhere" in d["text"], f"endpoint: {d}")
    d = sv.done(sv.call(b'{"query":"x"}', path="search", endpoint="", keep=0))
    t.check(d["err"] == "connect" and "off here" in d["text"], f"no search: {d}")
    # Strings it would send or hold that are not plain, or too long:
    # unsound, the call never made
    n = len(fake_provider.STATE.log(model))
    for what, kw in (("session", dict(session="s1\r\nX-Evil: 1")),
                     ("accept", dict(extra={"accept": "text/event-stream\r\nX-Evil: 1"})),
                     ("model", dict(extra={"model": "m" * 5000})),
                     ("path", dict(path="v1/chat/completions?" + "x" * 5000))):
        d = sv.done(sv.call(b2, model=model, **kw))
        t.check(d["err"] == "lost" and d["text"] == "an unsound relayed call", f"{what}: {d}")
    t.check(len(fake_provider.STATE.log(model)) == n, "none made")

    # Cancelled while it streams
    e = sv.call(chatbody(model, "slow"), model=model)
    c.stream.wait(lambda r: r.get("ev") == "relay.data" and r.get("cid") == e
                  and "body" in r, what="a body")
    c.stream.command({"cmd": "relay.call", "cid": e, "origin": "thin", "cancel": 1})
    d = sv.done(e)
    t.check(d["err"] == "cancel", f"cancel: {d}")


@scenario
def relay_inline(t):
    """An engine offers the inline-tools beta only for its endpoints at
    Anthropic's own API, and passes on a thin engine's anthropic-beta
    only when it is that beta: another word never reaches the API."""
    t.write_config(t.url, f"[endpoint an]\nurl = {t.url}/\nkind = anthropic\n"
                          "key = env:PROSPERO_TEST_KEY\n"
                          "[endpoint api]\nurl = https://api.anthropic.com\n"
                          "kind = anthropic\nkey = env:PROSPERO_TEST_KEY\n")
    t.env["PROSPERO_TEST_KEY"] = fake_provider.AN_KEY
    c = Client(t)
    c.attach()
    c.call("hello")
    r = c.call("offer")
    t.check(r.get("ok") == 1, f"offer {r}")
    betas = {e["name"]: e.get("betas") for e in r["offer"]["endpoints"]}
    t.check(betas == {"fake": None, "an": None, "api": [fake_provider.AN_INLINE]},
            f"betas {betas}")

    sv = Served(t, c)
    model = t.model("relay_inline")
    body = json.dumps({"model": model, "max_tokens": 100, "stream": True,
                       "messages": [{"role": "user", "content": "hi"}]}).encode()
    for beta, want in ((fake_provider.AN_INLINE, fake_provider.AN_INLINE),
                       ("other-2026-01-01", None), (None, None)):
        d = sv.done(sv.call(body, path="v1/messages", endpoint="an", kind="anthropic",
                            model=model, extra={"beta": beta} if beta else None))
        t.check(d["err"] == "ok", f"{beta}: {d}")
        got = fake_provider.STATE.log(model)[-1]["headers"].get("anthropic-beta")
        t.check(got == want, f"{beta}: sent {got!r}")


@scenario
def relay_serve_builtin(t):
    """An engine offers its built-in model to thin engines, with a local
    endpoint's timeouts, and makes their calls to it through its own
    window, as its own sessions' go: whole, though the thin engine sent a
    delta deflated, for the thin session's cache; its answer goes back
    to the thin engine, and a cancel goes on to the window."""
    with open(t.config, "a", newline="") as f:
        f.write("\n[endpoint builtin]\nkind = builtin\n")
    model = t.model("remote_slow")
    c = Client(t)
    c.attach()
    c.call("hello")
    # No window yet: the far side hears so at once
    sv = Served(t, c)
    d = sv.done(sv.call(chatbody(model, "early"), endpoint="builtin", kind="builtin",
                        model=model, session="far0"))
    t.check(d["err"] == "connect" and "window" in d["text"], f"no window: {d}")
    # This client is the window, offering the model as bloffer does
    win = {"machine": "", "endpoints": [{"name": "builtin", "kind": "builtin",
                                         "models": [model]}]}
    r = c.call("relay.offer", offer=win)
    t.check(r.get("ok") == 1, f"the window's offer: {r}")
    rl = Relayer(t, c)
    try:
        c.call("models")  # as the window lists them, before it asks for the offer
        o = c.call("offer").get("offer", {})
        eps = {e["name"]: e for e in o.get("endpoints", [])}
        g = eps.get("builtin", {})
        t.check(g.get("kind") == "builtin", f"offered: {list(eps)}")
        t.check(g.get("first_byte_timeout") == "1800", f"a local endpoint's timeout: {g}")
        t.check(g.get("models") == [model], f"the window's models, as it offered them: {g}")

        b1 = chatbody(model, "first")
        d = sv.done(sv.call(b1, endpoint="builtin", kind="builtin", model=model, session="far1"))
        t.check(d["err"] == "ok", f"whole: {d}")
        b2 = chatbody(model, "first, then more")
        a = sv.call(b2, base=b1, endpoint="builtin", kind="builtin", model=model,
                    session="far1", deflate=True)
        d = sv.done(a)
        t.check(d["err"] == "ok", f"delta: {d}")
        t.check("w39" in sv.text(a), "the window's answer")
        posts = [h for h, b in rl.calls if h["method"] == "POST"]
        bodies = [b for h, b in rl.calls if h["method"] == "POST"]
        t.check(len(posts) == 2 and all(h.get("endpoint") == "builtin" and h.get("kind") == "builtin"
                                        and h.get("session") == "far1" for h in posts),
                f"to the window: {posts}")
        t.check(not any(h.get("zlen") or h.get("base") or h.get("keep") for h in posts),
                f"whole to the window: {posts}")
        t.check(bodies[1] == b2, "the body made from the delta")

        # Cancelled while it streams: the window hears
        e = sv.call(chatbody(model, "slow"), endpoint="builtin", kind="builtin", model=model,
                    session="far1")
        c.stream.wait(lambda r: r.get("ev") == "relay.data" and r.get("cid") == e
                      and "body" in r, what="a body")
        c.stream.command({"cmd": "relay.call", "cid": e, "origin": "thin", "cancel": 1})
        d = sv.done(e)
        t.check(d["err"] == "cancel", f"cancel: {d}")
        deadline = time.time() + 10
        while len(rl.cancelled) < 1 and time.time() < deadline:
            time.sleep(0.05)
        t.check(rl.cancelled, "the window's call cancelled")
    finally:
        rl.stop = True


@scenario
def relay_serve_chatgpt(t):
    """A relayed call to an endpoint of kind chatgpt goes with this
    engine's own sign-in: its expired token refreshed first, the call
    then made with the new one, the account's id and the thin session's
    id."""
    t.write_config(t.url, f"[endpoint cg]\nkind = chatgpt\n"
                          f"url = {t.url}/chatgpt/backend-api/codex/responses\n")
    t.env["PROSPERO_TEST_CHATGPT_AUTH"] = t.url + "/chatgpt"
    p = subprocess.Popen([t.prospero, "endpoint", "auth", "cg", "--state", t.state,
                          "-c", t.config], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True, env=t.env)
    killer = threading.Timer(30, p.kill)
    killer.start()
    try:
        for line in p.stdout:
            m = re.search(r"(https?://\S+/oauth/authorize\?\S+)", line)
            if m:
                urllib.request.urlopen(m.group(1), timeout=10).read()
                break
        out, err = p.communicate()
    finally:
        killer.cancel()
    t.check(p.returncode == 0 and "Signed in to cg." in out, f"signed in: {out} {err}")
    d = os.path.join(t.state, "endpoints", "auth")
    path = os.path.join(d, os.listdir(d)[0])
    keep = json.loads(open(path).read())
    keep["expires_at"] = int(time.time()) - 10
    with open(path, "w") as f:
        f.write(json.dumps(keep))

    c = Client(t)
    c.attach()
    c.call("hello")
    sv = Served(t, c)
    model = t.model("remote_slow")
    body = json.dumps({"model": model, "instructions": "Be brief.", "input": [
        {"type": "message", "role": "user", "content": [{"type": "input_text", "text": "hi"}]}],
        "store": False, "stream": True, "include": ["reasoning.encrypted_content"]}).encode()
    a = sv.call(body, path="v1/responses", endpoint="cg", model=model, kind="chatgpt",
                session="thin-s1")
    dn = sv.done(a)
    t.check(dn["err"] == "ok", f"done: {dn}")
    t.check("w39" in sv.text(a), f"the response {sv.text(a)[-200:]}")
    now = json.loads(open(path).read())
    t.check(now["access_token"] != keep["access_token"], "refreshed")
    with fake_provider.STATE.lock:
        grants = [e for e in fake_provider.STATE.cg["log"]
                  if e.get("refresh_token") == keep["refresh_token"]]
    t.check(len(grants) == 1, f"one refresh {grants}")
    h = fake_provider.STATE.log(model)[-1]["headers"]
    t.check(h.get("authorization") == "Bearer " + now["access_token"] and
            h.get("chatgpt-account-id") == "acct-fake" and h.get("session_id") == "thin-s1",
            f"headers {h}")


@scenario
def relay_copilot(t):
    """A thin host's turn at an endpoint of kind copilot: listed and called
    through the relay, each call saying who began it (the user, then the
    agent for the tool's follow-up) and what it is, for Copilot's
    billing."""
    thinconfig(t)
    model = t.model("remote_tool")
    c, rl = relayclient(t, model, kind="copilot")
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        t.check(any(h["method"] == "GET" and h["path"].startswith("v1/models")
                    for h, b in rl.calls), "a listing relayed")
        posts = [h for h, b in rl.calls if h["method"] == "POST"]
        t.check([(h["path"], h.get("kind"), h.get("initiator"), h.get("interaction"))
                 for h in posts] ==
                [("v1/chat/completions", "copilot", "user", "conversation-agent"),
                 ("v1/chat/completions", "copilot", "agent", "conversation-agent")],
                f"calls: {posts}")
    finally:
        rl.stop = True


@scenario
def relay_serve_copilot(t):
    """A relayed call to an endpoint of kind copilot goes with this
    engine's own GitHub sign-in, to the path its format takes under the
    API's root, with who began it and what it is as the thin engine
    said, and the integration this engine's configuration names; words
    not Copilot's are dropped."""
    t.write_config(t.url, f"[endpoint cop]\nkind = copilot\nurl = {t.url}/copilot\n"
                          "integration_id = some-chat\n")
    t.env["PROSPERO_TEST_COPILOT_AUTH"] = t.url + "/copilot-gh"
    p = subprocess.Popen([t.prospero, "endpoint", "auth", "cop", "--state", t.state,
                          "-c", t.config], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True, env=t.env)
    killer = threading.Timer(30, p.kill)
    killer.start()
    try:
        url = None
        for line in p.stdout:
            m = re.search(r"(https?://\S+/login/device)\s*$", line)
            url = m.group(1) if m else url
            m = re.search(r"^\s+(FAKE-\d+)\s*$", line)
            if m and url:
                urllib.request.urlopen(f"{url}?user_code={m.group(1)}", timeout=10).read()
                break
        out, err = p.communicate()
    finally:
        killer.cancel()
    t.check(p.returncode == 0 and "Signed in to cop." in out, f"signed in: {out} {err}")
    d = os.path.join(t.state, "endpoints", "auth")
    path = os.path.join(d, os.listdir(d)[0])
    keep = json.loads(open(path).read())
    keep["expires_at"] = int(time.time()) - 10
    with open(path, "w") as f:
        f.write(json.dumps(keep))

    c = Client(t)
    c.attach()
    c.call("hello")
    sv = Served(t, c)

    def calls():
        with fake_provider.STATE.lock:
            return [e for e in fake_provider.STATE.cp["log"] if "_call" in e]

    model = t.model("remote_slow")
    a = sv.call(chatbody(model, "hi"), endpoint="cop", model=model, kind="copilot",
                session="thin-s1", hint={"initiator": "agent",
                                         "interaction": "conversation-subagent",
                                         "vision": 1})
    dn = sv.done(a)
    t.check(dn["err"] == "ok", f"done: {dn}")
    t.check("w39" in sv.text(a), f"the response {sv.text(a)[-200:]}")
    now = json.loads(open(path).read())
    t.check(now["access_token"] != keep["access_token"], "refreshed")
    with fake_provider.STATE.lock:
        grants = [e for e in fake_provider.STATE.cp["log"]
                  if e.get("refresh_token") == keep["refresh_token"]]
    t.check(len(grants) == 1, f"one refresh {grants}")
    e = calls()[-1]
    h = e["headers"]
    t.check(e["_call"] == "/chat/completions" and
            h.get("authorization") == "Bearer " + now["access_token"] and
            h.get("x-initiator") == "agent" and
            h.get("x-interaction-type") == "conversation-subagent" and
            h.get("x-interaction-id") == "thin-s1" and
            h.get("copilot-vision-request") == "true" and
            h.get("copilot-integration-id") == "some-chat" and
            h.get("x-github-api-version"), f"call {e}")

    an = t.model("remote_an")
    body = json.dumps({"model": an, "max_tokens": 100, "stream": True,
                       "messages": [{"role": "user", "content": "hi"}]}).encode()
    a = sv.call(body, path="v1/messages", endpoint="cop", model=an, kind="copilot",
                session="thin-s1", hint={"initiator": "boss", "interaction": "conversation-x"})
    dn = sv.done(a)
    e = calls()[-1]
    h = e["headers"]
    t.check(dn["err"] == "ok" and e["_call"] == "/v1/messages" and
            h.get("anthropic-version") and "x-initiator" not in h, f"messages {dn} {e}")


@scenario
def relay_search(t):
    """A thin host's web_search runs on a computer that offers to search,
    as a relayed call; with none that searches, the tool is not there."""
    thinconfig(t, "[web]\nask = false\n")
    model = t.model("remote_search")
    c, rl = relayclient(t, model, search=1)
    try:
        r = c.call("new", cwd=t.work, prompt="go")
        sid = r["sid"]
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        te = [r for r in c.all() if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 1 and te[0]["status"] == "ok" and te[0]["text"] == "FOUND widgets",
                f"tool.end {te}")
        s = [(h, b) for h, b in rl.calls if h["path"] == "search"]
        t.check(len(s) == 1 and json.loads(s[0][1]) == {"query": "widgets"} and
                s[0][0]["endpoint"] == "", f"the search relayed {s}")
        t.check(finaltext(c.all(), sid) == "Heard: FOUND widgets", "the answer")

        # An offer without search: no web_search
        c.call("relay.offer", offer=offer(t, model))
        r = c.call("new", cwd=t.work, prompt="go")
        sid = r["sid"]
        c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                      timeout=30, what="turn.end")
        q = fake_provider.STATE.log(model)
        tools = [x["function"]["name"] for x in q[-1]["body"].get("tools", [])]
        t.check(tools and "web_search" not in tools, f"tools {tools}")
    finally:
        rl.stop = True


@scenario
def relay_fetch(t):
    """A thin host with no [web] of its own reads a page through a
    computer that offers to, as a relayed call, asking first; with none
    that does, the tool is not there."""
    thinconfig(t)
    model = t.model("remote_fetch")
    c, rl = relayclient(t, model, fetch=1)
    try:
        r = c.call("new", cwd=t.work, prompt=f"Read {FETCHURL}", attended=1)
        sid = r["sid"]
        ask = c.stream.wait(lambda r: r.get("ev") == "ask" and r.get("sid") == sid,
                            timeout=30, what="the ask")
        t.check(ask.get("tool") == "web_fetch", f"ask {ask}")
        c.call("answer", sid=sid, req=ask["req"], decision="allow")
        end = c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                            timeout=30, what="turn.end")
        t.check(end.get("why") == "done", f"turn.end {end}")
        te = [r for r in c.all() if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(len(te) == 1 and te[0]["status"] == "ok" and
                f"Read at {FETCHURL}" in te[0]["text"] and
                "--- begin web content" in te[0]["text"], f"tool.end {te}")
        f = [(h, b) for h, b in rl.calls if h["path"] == "fetch"]
        t.check(len(f) == 1 and json.loads(f[0][1]) == {"url": FETCHURL} and
                f[0][0]["endpoint"] == "", f"the read relayed {f}")

        # An offer without fetch: no web_fetch
        c.call("relay.offer", offer=offer(t, model))
        r = c.call("new", cwd=t.work, prompt="go")
        sid = r["sid"]
        c.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                      timeout=30, what="turn.end")
        q = fake_provider.STATE.log(model)
        tools = [x["function"]["name"] for x in q[-1]["body"].get("tools", [])]
        t.check(tools and "web_fetch" not in tools, f"tools {tools}")
    finally:
        rl.stop = True


@scenario
def relay_fetch_serve(t):
    """An engine whose [web] reads pages offers to, and GETs a thin
    engine's page by its own address rules, the response going back as it
    came, a redirect too; one with no [web] refuses."""
    env = dict(t.env, PROSPERO_TEST_WEB=t.args.url)
    t.write_config(t.args.url, "[web]\nask = false\n")
    c = Client(t)
    c.attach(env=env)
    c.call("hello")
    t.check(c.call("offer")["offer"].get("fetch") == 1, "offered")
    sv = Served(t, c)
    def fetch(url):
        a = sv.call(json.dumps({"url": url}).encode(), path="fetch", endpoint="", keep=0)
        d = sv.done(a)
        head = next((r["head"] for r in sv.records(a) if "head" in r), {})
        return d, head, sv.text(a)

    d, head, text = fetch(f"https://docs.example.com/{t.nonce}/page")
    t.check(d["err"] == "ok" and head.get("status") == 200 and
            "text/html" in head.get("headers", "") and t.nonce in text,
            f"the page: {d} {head} {text[:200]}")
    d, head, text = fetch(f"https://docs.example.com/{t.nonce}/same")
    t.check(d["err"] == "ok" and head.get("status") == 301 and
            f"www.docs.example.com/{t.nonce}/page" in head.get("headers", ""),
            f"the redirect, not followed: {d} {head}")
    d, head, text = fetch("https://127.0.0.1/admin")
    t.check(d["err"] == "connect" and "refused there" in d.get("text", "") and not head,
            f"a local address: {d} {head}")
    c.call("quit")

    t.write_config(t.args.url)
    c = Client(t)
    c.attach(env=env)
    c.call("hello")
    t.check(not c.call("offer")["offer"].get("fetch"), "not offered without [web]")
    sv = Served(t, c)
    d, head, text = fetch(f"https://docs.example.com/{t.nonce}/page")
    t.check(d["err"] == "connect" and "off there" in d.get("text", ""), f"off: {d}")


@scenario
def relay_search_serve(t):
    """An engine runs a thin engine's web search with its own [web], and
    answers with the result."""
    t.write_config(t.args.url, f"[web]\nsearch = searxng\nurl = {t.args.url}/searxng/\n")
    c = Client(t)
    c.attach()
    c.call("hello")
    sv = Served(t, c)
    body = json.dumps({"query": f"widgets {t.nonce}"}).encode()
    a = sv.call(body, path="search", endpoint="", keep=0)
    d = sv.done(a)
    t.check(d["err"] == "ok", f"searched: {d}")
    res = json.loads(sv.text(a))
    t.check(res["status"] == "ok" and res["searches"] == 1 and
            "Widget docs" in res["text"] and "--- begin web content" in res["text"],
            f"result {res}")


@scenario
def relay_search_plugin(t):
    """An engine whose [web] search is a kind its brave plugin offers
    offers searches, and runs a thin engine's, the plugin making the
    request and reading the response, with its key put in there."""
    key = "brave-key-relay-91d2"
    plugdir = os.path.join(t.root, "plugins")
    os.makedirs(plugdir, exist_ok=True)
    module = os.path.join(plugdir, "brave.wasm")
    shutil.copy(os.path.join(os.path.dirname(os.path.abspath(__file__)), "plugins",
                             "brave.wasm"), module)
    t.write_config(t.args.url, f"[web]\nsearch = brave\nkey = env:BRAVE_TEST_KEY\n"
                               f"[plugin brave]\npath = {module}\n")
    c = Client(t)
    c.attach(env=dict(t.env, PROSPERO_TEST_WEB=t.args.url, BRAVE_TEST_KEY=key))
    c.call("hello")
    r = c.call("offer")
    t.check(r["offer"].get("search") == 1, f"offered {r['offer']}")
    sv = Served(t, c)
    body = json.dumps({"query": f"widgets {t.nonce}"}).encode()
    a = sv.call(body, path="search", endpoint="", keep=0)
    d = sv.done(a)
    t.check(d["err"] == "ok", f"searched: {d}")
    res = json.loads(sv.text(a))
    t.check(res["status"] == "ok" and res["searches"] == 1 and
            "Widget docs" in res["text"] and "from Brave Search" in res["text"] and
            "--- begin web content" in res["text"] and key not in res["text"],
            f"result {res}")
    with fake_provider.STATE.lock:
        sent = [w for w in fake_provider.STATE.web if t.nonce in w["query"]]
    t.check(len(sent) == 1 and
            {k.lower(): v for k, v in sent[0]["headers"].items()}.get(
                "x-subscription-token") == key, f"sent {sent}")


def skillhome(t):
    """A home of the scenario's own, whose ~/.claude/skills the engine
    shares, rather than this machine's."""
    home = os.path.join(t.root, "home")
    os.makedirs(os.path.join(home, ".claude", "skills"), exist_ok=True)
    return home, dict(t.env, HOME=home, XDG_CONFIG_HOME=os.path.join(t.root, "xdg"),
                      USERPROFILE=home)


def writeskill(root, name, desc, files=None, hidden=False):
    d = os.path.join(root, name)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "SKILL.md"), "w") as f:
        f.write(f"---\nname: {name}\ndescription: {desc}\n" +
                ("disable-model-invocation: true\n" if hidden else "") +
                f"---\nThe {name} skill. Read ref.txt.\n")
    for path, data in (files or {}).items():
        full = os.path.join(d, *path.split("/"))
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode())
    return d


@scenario
def relay_skill_serve(t):
    """An engine offers the user's own skills, by name, and serves one's
    package for skill/NAME: its files but dot files and links; a skill
    that is the user's alone only when the window vouches (invoked); the
    rest of a large one cut; no project's skills, and no other calls."""
    home, env = skillhome(t)
    skills = os.path.join(home, ".claude", "skills")
    d = writeskill(skills, "notes", "Take notes", {
        "ref.txt": "reference\n", "bin/run.sh": "#!/bin/sh\necho hi\n",
        ".env": "SECRET=1\n", "img.bin": b"PK\0\x01\xff"})
    if os.name != "nt":
        os.symlink("/etc/hosts", os.path.join(d, "hosts"))
    writeskill(skills, "deploy", "Deploy it", hidden=True)
    writeskill(skills, "big", "Big", {"blob.bin": os.urandom(3 << 20)})
    writeskill(os.path.join(t.work, ".claude", "skills"), "proj", "A project's")
    c = Client(t)
    c.attach(env=env)
    c.call("hello")

    r = c.call("offer")
    sk = {s["name"]: s for s in r["offer"].get("skills", [])}
    t.check(sorted(sk) == ["big", "deploy", "notes"], f"offered {sorted(sk)}")
    t.check(sk.get("deploy", {}).get("hidden") == 1 and "hidden" not in sk.get("notes", {}) and
            sk.get("notes", {}).get("description") == "Take notes", f"skills {sk}")
    t.check(home not in json.dumps(r["offer"]), "no paths offered")

    sv = Served(t, c)
    def fetch(name, **kw):
        a = sv.call(b"", path=f"skill/{name}", endpoint="", keep=0, method=kw.pop("method", "GET"), **kw)
        return sv.done(a), a

    dn, a = fetch("notes")
    t.check(dn["err"] == "ok", f"notes: {dn}")
    pkg = json.loads(sv.text(a))
    paths = [f["path"] for f in pkg["files"]]
    t.check(paths == ["SKILL.md", "bin/run.sh", "img.bin", "ref.txt"], f"paths {paths}")
    files = {f["path"]: f for f in pkg["files"]}
    t.check(files["ref.txt"].get("text") == "reference\n" and
            base64.b64decode(files["img.bin"]["data"]) == b"PK\0\x01\xff", f"files {files}")
    t.check("cut" not in pkg, "whole")

    dn, _ = fetch("deploy")
    t.check(dn["err"] == "connect" and "alone" in dn["text"], f"hidden: {dn}")
    dn, a = fetch("deploy", extra={"invoked": 1})
    t.check(dn["err"] == "ok" and json.loads(sv.text(a))["name"] == "deploy", f"invoked: {dn}")

    dn, a = fetch("big")
    pkg = json.loads(sv.text(a)) if dn["err"] == "ok" else {}
    t.check(pkg.get("cut") == 1 and [f["path"] for f in pkg["files"]] == ["SKILL.md"],
            f"big: {dn} {str(pkg)[:200]}")

    for name in ("proj", "prospero", "nope"):
        dn, _ = fetch(name)
        t.check(dn["err"] == "connect" and "shared here" in dn["text"], f"{name}: {dn}")
    dn, _ = fetch("notes", method="POST")
    t.check(dn["err"] == "connect", f"post: {dn}")


@scenario
def relay_offer(t):
    """offer: this engine's endpoints, with the settings a thin engine
    needs and never a URL or key, its models flattened through like, and
    a model's on one endpoint, ENDPOINT/MODEL, flattened as that endpoint
    sees it, for each model whose chain has one."""
    with open(t.config, "a") as f:
        f.write("key = sk-secret-1234\n[model base]\ncontext = 1000\n"
                "template.enable_thinking = false\n"
                "[model kid]\nlike = base\nreasoning_budget = 50\nmax_concurrent = 3\n"
                "[model fake/base]\ncontext = 2000\n"
                "[model solo]\ncontext = 3000\n")
    c = Client(t)
    c.attach()
    c.call("hello")
    model = t.model("relay_offer")  # listed, so the offer has a listing to give
    r = c.call("models", timeout=15)
    listed = [e.get("models", []) for e in r.get("endpoints", []) if e.get("name") == "fake"]
    t.check(r.get("ok") == 1 and len(listed) == 1 and model in listed[0], f"models {r}")
    r = c.call("offer")
    t.check(r.get("ok") == 1, f"offer {r}")
    o = r["offer"]
    text = json.dumps(o)
    t.check("sk-secret" not in text and t.args.url.split("//")[1] not in text,
            "no key, no URL")
    eps = o["endpoints"]
    t.check(len(eps) == 1 and eps[0]["name"] == "fake" and eps[0]["kind"] == "openai"
            and eps[0]["first_byte_timeout"] == "5", f"endpoints {eps}")
    t.check(listed and eps[0].get("models") == listed[0], f"listing {eps}")
    kid = [m for m in o["models"] if m["name"] == "kid"][0]["settings"]
    t.check(kid.get("context") == "1000" and kid.get("reasoning_budget") == "50" and
            kid.get("template.enable_thinking") == "false" and "max_concurrent" not in kid
            and "like" not in kid and kid.get("id") == "base", f"kid {kid}")
    base = [m for m in o["models"] if m["name"] == "base"][0]["settings"]
    t.check("id" not in base, f"base {base}")
    names = [m["name"] for m in o["models"]]
    t.check(names == ["base", "fake/base", "kid", "fake/kid", "solo"], f"models {names}")
    fb = [m for m in o["models"] if m["name"] == "fake/base"][0]["settings"]
    t.check(fb.get("context") == "2000" and fb.get("id") == "base" and
            fb.get("template.enable_thinking") == "false", f"fake/base {fb}")
    fk = [m for m in o["models"] if m["name"] == "fake/kid"][0]["settings"]
    t.check(fk.get("context") == "2000" and fk.get("reasoning_budget") == "50" and
            fk.get("id") == "base", f"fake/kid {fk}")
    t.check(o.get("endpoint") == "fake", f"default {o.get('endpoint')}")


@scenario
def relay_offer_include(t):
    """offer, of endpoints and models from includes, a file's and a
    URL's, as a shared configuration has them."""
    import http.server, threading
    inc = os.path.join(t.root, "inc")
    os.makedirs(inc)
    with open(os.path.join(inc, "shared.ini"), "w") as f:
        f.write(f"[endpoint web]\nurl = {t.args.url}/\n[model large]\n"
                "context = 1000\n[model large-max]\nlike = large\n")
    with open(os.path.join(inc, "local.ini"), "w") as f:
        f.write(f"[endpoint file]\nurl = {t.args.url}/\n")
    class H(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=inc, **kw)
        def log_message(self, *a):
            pass
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        with open(t.config, "w") as f:
            f.write(f"include = http://127.0.0.1:{srv.server_address[1]}/shared.ini\n"
                    f"include = {os.path.join(inc, 'local.ini')}\n"
                    "model = web/large-max\n")
        c = Client(t)
        c.attach()
        c.call("hello")
        # The URL's may come in a refresh after startup, under load: the
        # window asks again as the configuration reloads
        deadline = time.monotonic() + 20
        while True:
            r = c.call("offer")
            t.check(r.get("ok") == 1, f"offer {r}")
            o = r["offer"]
            names = sorted(e["name"] for e in o["endpoints"])
            if "web" in names or time.monotonic() > deadline:
                break
            time.sleep(0.25)
        t.check(names == ["file", "web"], f"endpoints {names}")
        models = sorted(m["name"] for m in o["models"])
        t.check(models == ["large", "large-max"], f"models {models}")
        mx = [m for m in o["models"] if m["name"] == "large-max"][0]["settings"]
        t.check(mx.get("id") == "large", f"large-max {mx}")
    finally:
        srv.shutdown()


@scenario
def relay_far(t):
    """A subagent on a thin host runs on its parent's models: the link
    offers them for its own subagents alone, and makes their calls. A
    session there that the link did not make pauses."""
    thinconfig(t)
    f = Far(t, "relay_far")
    try:
        sid = f.parent()
        end = f.ends(sid)
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check([report(r.get("text", "")) for r in te] == ["Done (ssh): First job.",
                                                           "Done (ssh): Second job."],
                f"reports {[r.get('text') for r in te]}")
        kids = f.ykids()
        t.check(len(kids) == 2 and all(len(k.get("relay", "")) == 16 for k in kids),
                f"y's sessions {kids}")
        sent = fake_provider.STATE.log(fake_provider.second(f.model))
        t.check(len(sent) == 2, f"the subagents' calls, made here: {len(sent)}")

        c = Client(t)
        c.attach(reconnect=True)
        c.call("hello")
        r = c.call("new", cwd=t.work, prompt="go")
        t.check(r.get("ok") == 1, f"new: {r}")
        c.stream.wait(lambda x: x.get("ev") == "live" and x.get("sid") == r["sid"] and
                      x.get("state") == "relay", what="not the link's: paused")
        c.call("cancel", sid=r["sid"])
    finally:
        f.quit()


@scenario
def relay_far_skill(t):
    """A subagent on a thin host uses a skill of its parent computer's
    user, which the link offers and serves."""
    thinconfig(t)
    home, env = skillhome(t)
    writeskill(os.path.join(home, ".claude", "skills"), "farnotes", "Far notes")
    f = Far(t, "relay_far_skill",
            xenv={k: env[k] for k in ("HOME", "XDG_CONFIG_HOME", "USERPROFILE")})
    try:
        sid = f.parent()
        end = f.ends(sid)
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        text = report(te[0].get("text", "")) if te else ""
        t.check("Skill: This skill is a copy of one from " in text, f"report {text!r}")
    finally:
        f.quit()


PLUGINS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plugins")
TT_SECRET = "tt-secret-5e1f0a93"


@scenario
def relay_far_plugin(t):
    """A subagent on a thin host runs the plugins of its parent's
    computer: one's tools, whose requests that computer makes, the
    secret filled in there and taken out of what comes back, though it
    comes in two pieces, a host its manifest doesn't name refused; another's judgment,
    refusing a search. The modules are kept there by their hashes, with
    no secret anywhere."""
    thinconfig(t)
    nonce = f"far{os.getpid()}"
    base = f"https://plugin.test.example/{nonce}"
    tt = os.path.join(PLUGINS, "testtool.wasm")
    ng = os.path.join(PLUGINS, "nogrep.wasm")
    FARPLUG["calls"] = [
        ("tt_echo", {"text": "far"}),
        ("tt_fetch", {"url": f"{base}/echo", "method": "POST", "body": "hello",
                      "header": "Bearer {{token}}"}),
        ("tt_fetch", {"url": f"https://other.example.org/{nonce}/echo"}),
        ("shell", {"command": "grep -r needle ."}),
        ("tt_fetch", {"url": f"{base}/split", "header": "Bearer {{token}}"}),
    ]
    xextra = (f"[plugin tt]\npath = {tt}\nsetting.token = env:TT_TOKEN\n"
              f"[plugin nogrep]\npath = {ng}\nsetting.hint = Use the index there.\n")
    f = Far(t, "relay_far_plugin", xextra=xextra,
            xenv={"PROSPERO_TEST_WEB": t.args.url, "TT_TOKEN": TT_SECRET})
    try:
        sid = f.parent()
        end = f.ends(sid, timeout=60)
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        text = report(te[0].get("text", "")) if te else ""
        try:
            results = json.loads(text)
        except ValueError:
            results = []
        t.check(len(results) == 5, f"report {text!r}")
        if len(results) == 5:
            t.check(results[0] == 'tt_echo worker: {"text": "far"}', f"echo {results[0]!r}")
            status, head, body = (results[1].split("\n", 2) + ["", ""])[:3]
            t.check(status == "200" and json.loads(head or "{}").get("x-echo-token") ==
                    "Bearer [secret]" and body == "POST\nBearer [secret]\nhello",
                    f"fetched {results[1]!r}")
            t.check(results[2] == "error -4", f"another host {results[2]!r}")
            t.check(results[3] == "Use the index there.", f"judged {results[3]!r}")
            t.check(results[4].split("\n", 2)[-1] == "before Bearer [secret] after",
                    f"in two pieces {results[4]!r}")
        with fake_provider.STATE.lock:
            web = [w for w in fake_provider.STATE.web if nonce in w["path"]]
        t.check([w["path"] for w in web] ==
                [f"/web/plugin.test.example/{nonce}/{name}" for name in ("echo", "split")],
                f"sent {[w['path'] for w in web]}")
        if web:
            hs = {k.lower(): v for k, v in web[0]["headers"].items()}
            t.check(hs.get("x-token") == f"Bearer {TT_SECRET}" and web[0]["body"] == "hello",
                    f"the request {web[0]}")
        kept = os.path.join(t.state, "plugins", "delivered")
        want = []
        for path in (tt, ng):
            with open(path, "rb") as g:
                want.append(hashlib.sha256(g.read()).hexdigest() + ".wasm")
        have = sorted(os.listdir(kept)) if os.path.isdir(kept) else []
        t.check(have == sorted(want), f"kept {have}")
        logs = os.path.join(t.state, "plugins", "logs")
        names = sorted(os.listdir(logs)) if os.path.isdir(logs) else []
        t.check(len(names) == 2 and names[0].startswith("nogrep@") and
                names[1].startswith("tt@"), f"logs {names}")
        if len(names) == 2:
            with open(os.path.join(logs, names[1]), encoding="utf-8") as g:
                log = g.read()
            t.check("fetching its module from " in log and "initialized as worker" in log,
                    f"log {log!r}")
        leaked = []
        for root, _, files in os.walk(t.state):
            for name in files:
                path = os.path.join(root, name)
                if not os.path.isfile(path):
                    continue  # the host's socket
                with open(path, "rb") as g:
                    if TT_SECRET.encode() in g.read():
                        leaked.append(path)
        t.check(not leaked, f"the secret in {leaked}")
    finally:
        f.quit()


def relayturn(t, c, prompt, attended=0, allow=0):
    """A session's turn on the thin engine, allowing what it asks the
    first allow times: its asks and tool.ends."""
    sid = c.call("new", cwd=t.work, prompt=prompt, attended=attended)["sid"]
    asks = []
    while True:
        r = c.stream.wait(lambda r: r.get("sid") == sid and (r.get("ev") == "turn.end" or
                                                            (r.get("ev") == "ask" and
                                                             r not in asks)),
                          timeout=40, what="an ask or turn.end")
        if r["ev"] == "turn.end":
            break
        asks.append(r)
        c.call("answer", sid=sid, req=r["req"], decision="allow" if len(asks) <= allow
               else "deny")
    t.check(r.get("why") == "done", f"turn.end {r}")
    te = [r for r in c.all() if r.get("ev") == "tool.end" and r.get("sid") == sid]
    return asks, te


@scenario
def relay_plugin(t):
    """A thin host runs the plugins its computer delivers. A judgment
    made while the module is on its way waits for it, then judges; a
    plugin no longer offered goes; agent_http_open reads through the
    computer, a redirect on its host followed; one whose machine has no
    network reaches none, its request unsent; a module the computer
    doesn't send fails closed, its calls asked about. One that works by
    itself does so there."""
    thinconfig(t)
    model = t.model("relay_plugin")
    tp, tpmod = plugoffer("tp", "testplug", config={"mode": "deny"}, judge=1)
    t0 = time.monotonic()  # the module is asked for as the offer is taken
    c, rl = relayclient(t, model, plugins=[tp], plugmods={"tp": tpmod}, plugdelay=1.5)
    try:
        RELAYPLUG["calls"] = [("shell", {"command": "echo hi"})]
        _, te = relayturn(t, c, "go")
        t.check([(e["status"], e["text"]) for e in te] == [("denied", "testplug refuses shell")],
                f"judged {te}")
        t.check(time.monotonic() - t0 >= 1.4, "the judgment waited for the module")
        ps = c.call("plugins").get("plugins", [])
        t.check([(p["name"], p["state"], p.get("from")) for p in ps] ==
                [("tp", "on", "testbox")], f"plugins {ps}")
        log = open(os.path.join(t.state, "plugins", "logs", "tp@testbox.log"),
                   encoding="utf-8").read()
        t.check("fetching its module from testbox" in log and
                "testplug refuses" not in log, f"log {log!r}")
        rl.plugdelay = 0

        # tp no longer offered: it goes, and so does its module, once a
        # day old, with any other such; ag's page read, through the computer
        kept = os.path.join(t.state, "plugins", "delivered")
        tppath = os.path.join(kept, tp["sha256"] + ".wasm")
        stale = os.path.join(kept, "0" * 64 + ".wasm")
        fresh = os.path.join(kept, "1" * 64 + ".wasm")
        for path in (stale, fresh):
            with open(path, "wb") as f:
                f.write(b"\0asm")
        old = time.time() - 2*86400
        for path in (tppath, stale):
            os.utime(path, (old, old))
        ag, agmod = plugoffer("ag", "testagent")
        rl.plugmods["ag"] = agmod
        c.call("relay.offer", offer=offer(t, model, fetch=1, plugins=[ag]))
        ps = c.call("plugins").get("plugins", [])
        t.check([p["name"] for p in ps] == ["ag"], f"plugins {ps}")
        t.check(not os.path.exists(tppath) and not os.path.exists(stale) and
                os.path.exists(fresh), f"kept {os.listdir(kept)}")
        url = f"https://agent.example/{t.nonce}/same"
        RELAYPLUG["calls"] = [("ag_get", {"url": url})]
        asks, te = relayturn(t, c, f"Read {url}", attended=1, allow=1)
        t.check(len(asks) == 1 and asks[0].get("url") == url, f"asked {asks}")
        got = (te[0]["text"].split("\n", 2) + ["", ""])[:3] if te else []
        t.check(got and got[0] == "200" and
                f"Read at https://agent.example/{t.nonce}/page" in got[2], f"read {te}")
        reads = [json.loads(b)["url"] for h, b in rl.calls if h["path"] == "fetch"]
        t.check(reads == [url, url[:-4] + "page"], f"relayed {reads}")

        # A machine with no network: tt's request unsent; gone's module
        # never comes, so it fails closed, asking
        tt, ttmod = plugoffer("tt", "testtool", hosts=["plugin.test.example"], net=0)
        gone, _ = plugoffer("gone", "testplug", config={"mode": "allow"}, judge=1)
        gone.update(sha256=hashlib.sha256(b"never sent").hexdigest(), size=10)
        sv, svmod = plugoffer("sv", "testserve")
        rl.plugmods.update(tt=ttmod, sv=svmod)
        c.call("relay.offer", offer=offer(t, model, plugins=[tt, gone, sv]))
        RELAYPLUG["calls"] = [("tt_fetch", {"url": f"https://plugin.test.example/{t.nonce}"})]
        asks, te = relayturn(t, c, "go", attended=1, allow=1)
        t.check(len(asks) == 1 and asks[0].get("tool") == "tt_fetch", f"asked {asks}")
        t.check([(e["status"], e["text"]) for e in te] == [("ok", "error -4")], f"unsent {te}")
        t.check(not rl.plughttp, f"requests {rl.plughttp}")
        ps = {p["name"]: p for p in c.call("plugins").get("plugins", [])}
        t.check(ps.get("gone", {}).get("state") == "failed" and
                "its module couldn't be fetched from testbox: no such module here" in
                ps.get("gone", {}).get("problem", ""), f"gone {ps.get('gone')}")
        log = open(os.path.join(t.state, "plugins", "logs", "tt@testbox.log"),
                   encoding="utf-8").read()
        t.check("this machine has no network, so its plugins reach none" in log, f"log {log!r}")
        until("a delivered service's call", lambda: served(c, "sv").get("calls") == 1)
    finally:
        rl.stop = True


@scenario
def relay_plugin_back(t):
    """The service of a delivered plugin, whose requests its computer makes,
    fails while that is away, ever less often. Once it's back, its stream
    resumed or its window opened anew, the service is called at once."""
    thinconfig(t)
    model = t.model("relay_plugin")
    data = os.path.join(t.state, "plugins", "data", "sv@testbox")
    os.makedirs(data)
    with open(os.path.join(data, "do"), "w", encoding="utf-8") as f:
        f.write(f"fetch 1 https://plugin.test.example/{t.nonce}")
    log = os.path.join(t.state, "plugins", "logs", "sv@testbox.log")
    sv, mod = plugoffer("sv", "testserve", hosts=["plugin.test.example"])
    look = Client(t)
    look.attach()
    look.call("hello")
    c, rl = relayclient(t, model, plugins=[sv], plugmods={"sv": mod})
    try:
        for back in ("resumed", "anew"):
            n = len(rl.plughttp)
            until(f"{back}: its requests", lambda: len(rl.plughttp) > n)
            if back == "resumed":
                c.stream.kill()
            else:
                rl.stop = True
                c.stream.disconnect()
            until("its 4th failure", lambda: served(look, "sv").get("fails") == 4)
            v = served(look, "sv")
            with open(log, encoding="utf-8") as f:
                said = f.read()
            t.check(v["left"] > 5000 and "whose plugin it is, is not connected now" in said,
                    f"away: {v} {said!r}")
            if back == "resumed":
                c.attach(reconnect=True)
            else:
                c, rl = relayclient(t, model, plugins=[sv], plugmods={"sv": mod})
            t0 = time.monotonic()
            until("a call that ends well", lambda: served(look, "sv").get("fails") == 0)
            t.check(time.monotonic() - t0 < 4, f"{back}: after {time.monotonic() - t0:.1f} s")
    finally:
        rl.stop = True


@scenario
def relay_plugin_skill(t):
    """The skills of a plugin delivered to a thin host are its sessions',
    with the tools they hold back: a load made while the module is on its
    way waits for it, and the tools join; /NAME's fetch too, with a skill
    that is the user's alone."""
    thinconfig(t)
    model = t.model("relay_plugin")
    sk, mod = plugoffer("sk", "testskill")
    t0 = time.monotonic()  # the module is asked for as the offer is taken
    c, rl = relayclient(t, model, plugins=[sk], plugmods={"sk": mod}, plugdelay=1.5)
    try:
        RELAYPLUG["calls"] = [("ts_alpha", {}), ("skill", {"name": "ts-guide"}), ("ts_alpha", {})]
        _, te = relayturn(t, c, "go")
        t.check(time.monotonic() - t0 >= 1.4, "the load waited for the module")
        t.check([(e["status"], e["text"]) for e in te] == [
            ("error", "Not run: ts_alpha comes with the skill ts-guide, which you have not "
                      "loaded. Load it first with the skill tool, and read how to use the tool."),
            ("ok", "The text of ts-guide.\n\nThis skill's tools are yours from now on: ts_alpha, "
                   "ts_beta."), ("ok", "ts_alpha ran")], f"calls {te}")

        RELAYPLUG["calls"] = [("ts_gamma", {})]
        sid = c.call("new", cwd=t.work)["sid"]
        got = [(k["name"], k["hidden"], k.get("plugin"))
               for k in c.call("skills", sid=sid)["skills"] if k["name"].startswith("ts-")]
        t.check(got == [("ts-guide", False, "sk"), ("ts-mine", True, "sk"),
                        ("ts-more", False, "sk"), ("ts-plain", False, "sk")], f"skills {got}")
        r = c.call("skill.fetch", sid=sid, name="ts-mine", args="go")
        t.check(r.get("ok") == 1, f"fetched {r}")
        r = c.call("prompt", sid=sid, text="go", skill="ts-mine")
        t.check(r.get("ok") == 1, f"prompt {r}")
        c.stream.wait(lambda r: r.get("sid") == sid and r.get("ev") == "turn.end",
                      timeout=20, what="turn.end")
        te = [(r["status"], r["text"]) for r in c.all()
              if r.get("ev") == "tool.end" and r.get("sid") == sid]
        t.check(te == [("ok", "ts_gamma ran")], f"then {te}")
    finally:
        rl.stop = True


@scenario
def relay_offer_skills(t):
    """An engine's offer says which of a plugin's skills [skills] turns off
    there or makes the user's alone; all are off with [skills] off, and
    nothing is said without either."""
    with open(t.config, newline="") as f:
        base = f.read()
    path = os.path.join(PLUGINS, "testskill.wasm")
    c = None
    for text, off, hidden in (
            ("", None, None),
            ("[skills]\ndisabled = ts-plain other\nhidden = ts-guide ts-plain\n",
             ["ts-plain"], ["ts-guide"]),
            ("[skills]\nenabled = no\n", ["ts-guide", "ts-more", "ts-mine", "ts-plain"], None)):
        with open(t.config, "w", newline="") as f:
            f.write(base + f"\n[plugin x]\npath = {path}\n" + text)
        if not c:
            c = Client(t)
            c.attach()
            c.call("hello")
        c.call("config.get")  # reads it again
        got = [p for p in c.call("offer")["offer"].get("plugins", []) if p["name"] == "x"]
        t.check(len(got) == 1 and got[0].get("skills_off") == off and
                got[0].get("skills_hidden") == hidden, f"{text!r}: {got}")


@scenario
def relay_plugin_skill_set(t):
    """What [skills] says of a delivered plugin's skills on its computer
    holds on the thin host: one turned off is gone, its tools held back
    still, and one made the user's alone is that."""
    thinconfig(t)
    model = t.model("relay_plugin")
    sk, mod = plugoffer("sk", "testskill", skills_off=["ts-plain", "ts-mine", "../x", 7],
                        skills_hidden=["ts-guide"])
    c, rl = relayclient(t, model, plugins=[sk], plugmods={"sk": mod})
    try:
        RELAYPLUG["calls"] = [("ts_alpha", {}), ("ts_gamma", {}), ("skill", {"name": "ts-plain"})]
        _, te = relayturn(t, c, "go")
        sid = c.call("new", cwd=t.work)["sid"]
        got = [(k["name"], k["hidden"]) for k in c.call("skills", sid=sid)["skills"]
               if k["name"].startswith("ts-")]
        t.check(got == [("ts-guide", True), ("ts-more", False)], f"skills {got}")
        t.check(len(te) == 3 and all(e["status"] == "error" for e in te) and
                "which only the user can load, with /ts-guide" in te[0]["text"] and
                "comes with" not in te[1]["text"] and
                'No skill is named "ts-plain"' in te[2]["text"], f"calls {te}")
    finally:
        rl.stop = True


# Debugging plugins (src/debughost.cpp): stops's lines, by the comment
# //@NAME that ends each, and its source's path as its build has it

STOPS = "/prospero/tests/plugins/stops.c"


def stopsline(name):
    """The number of stops.c's line with a name, and its text."""
    with open(os.path.join(PLUGINS, "stops.c"), encoding="utf-8", newline="") as f:
        for i, line in enumerate(f.read().splitlines()):
            if line.endswith(f"//@{name}"):
                return i + 1, line.strip()
    raise Failure(f"no line {name} in stops.c")


def debugstate(c, name="x"):
    r = c.call("debug", op="state")
    if r.get("ok") != 1:
        raise Failure(f"debug state: {r}")
    return next((p for p in r["plugins"] if p["name"] == name), {})


def debugbreak(c, at, name="x"):
    line, text = stopsline(at)
    r = c.call("debug", op="break", plugin=name, source=STOPS, line=line, text=text)
    if r.get("ok") != 1:
        raise Failure(f"debug break: {r}")


def debugheard(c):
    return sum(r.get("ev") == "debug" for r in c.stream.records)


def debuguntil(c, pred, what, name="x", timeout=15):
    """A plugin's debugging once pred holds of it, asked for only as the
    record comes."""
    deadline = time.monotonic() + timeout
    while True:
        n = debugheard(c)
        p = debugstate(c, name)
        if pred(p):
            return p
        while debugheard(c) <= n:
            if time.monotonic() > deadline:
                raise Failure(f"no {what}, and no news: {p}")
            time.sleep(0.02)


def stopsplugin(t, *more, conf=""):
    path = os.path.join(PLUGINS, "stops.wasm").replace("\\", "/")
    t.write_config(t.args.url, conf + "".join(f"[plugin {name}]\npath = {path}\n"
                                              for name in ("x", *more)))


@scenario
def debug_clients(t):
    """A plugin being debugged is so for every client: a stop is heard of
    by each that has asked about debugging, and by no other. It lasts
    while one of them is there or only cut off; as the last goes for
    good, the call goes on, and each plugin debugged loads plainly."""
    stopsplugin(t, "y")
    a, b, other = Client(t), Client(t), Client(t)
    for c in (a, b, other):
        c.attach()
        t.check(c.call("hello").get("ok") == 1, "hello")
    sid = other.call("new", cwd=t.work, model=t.model("command_calls"))["sid"]
    t.check(debugstate(a)["on"] == 0 and debugstate(b)["on"] == 0, "not yet")
    for name in ("x", "y"):
        r = a.call("debug", op="on", plugin=name)
        t.check(r.get("ok") == 1, f"on: {r}")
        for c in (a, b):
            debuguntil(c, lambda p: p["debugged"], "build for debugging", name)
    debugbreak(a, "tool")
    other.call("prompt", sid=sid, text=json.dumps([["loop", {}]]))
    stops = [debuguntil(c, lambda p: p.get("stop"), "stop")["stop"] for c in (a, b)]
    t.check(stops[0] == stops[1] and stops[0]["sid"] == sid and
            stops[0]["frames"][0]["line"] == stopsline("tool")[0], f"both see it: {stops}")
    t.check(debugheard(other) == 0, "one that never asked hears nothing")

    a.stream.disconnect()
    time.sleep(0.5)
    t.check(debugstate(b).get("stop") == stops[0], "one is left: it stays")
    b.stream.kill()
    time.sleep(1.5)
    b.attach(reconnect=True)
    t.check(debugstate(b).get("stop") == stops[0], "the last only cut off: it stays")
    ends = lambda: [r for r in other.all() if r.get("ev") == "tool.end"]
    t.check(not ends(), "the call waits")
    b.stream.disconnect()
    other.stream.wait(lambda r: r.get("ev") == "turn.end" and r.get("sid") == sid,
                      what="turn.end")
    t.check([(e["status"], e["text"]) for e in ends()] == [("ok", "1")], f"went on: {ends()}")
    p = debuguntil(other, lambda p: not p["debugged"] and not p["loading"], "plain build")
    t.check(not p["on"] and len(p["breaks"]) == 1, f"off, its breakpoint kept: {p}")
    p = debuguntil(other, lambda p: not p["debugged"] and not p["loading"], "plain build", "y")
    t.check(not p["on"], f"off too: {p}")
    other.stream.disconnect()


@scenario
def debug_idle(t):
    """A host whose only client is cut off as it debugs a plugin doesn't
    exit for want of work: what is being debugged stays so."""
    stopsplugin(t)
    c = Client(t)
    c.attach(extra=("--idle", "1"))
    c.call("hello")
    c.call("debug", op="on", plugin="x")
    debuguntil(c, lambda p: p["debugged"], "build for debugging")
    pids = t.hostpids()
    c.stream.kill()
    time.sleep(4)
    t.check(pids and t.hostpids() == pids, f"the host stays: {pids} {t.hostpids()}")
    c.attach(reconnect=True)
    t.check(debugstate(c)["on"] == 1, "still debugged")
    c.stream.disconnect()


@scenario
def debug_late(t):
    """What a file worker finds comes after later commands' replies, and
    isn't given up for lost at them."""
    stopsplugin(t)
    c = Client(t)
    s = c.attach()
    c.call("hello")
    debuguntil(c, lambda p: not p["loading"], "its module")
    ids = [c.send("debug", op="find", path=STOPS, cwd=t.work) for _ in range(20)]
    c.call("status")
    got = [s.wait(lambda r: r.get("ev") == "reply" and r.get("id") == i, 20, f"reply {i}")
           for i in ids]
    bad = [r for r in got if r.get("ok") != 1 or not r.get("plugins")]
    t.check(not bad, f"{len(bad)} of 20: {bad[:2]}")
    c.stream.disconnect()


@scenario
def debug_news(t):
    """News of the plugins being debugged that a client had no room for,
    its link behind, comes once there is room, so that it asks: a stop is
    never left unseen."""
    stopsplugin(t)
    keep = 8192
    env = dict(t.env, PROSPERO_TEST_KEEPMAX=str(keep))
    r = Raw(t, env)
    try:
        r.write(r.regular({"cmd": "hello", "id": 1, "proto": 0}))
        r.write(r.regular({"cmd": "debug", "id": 2, "op": "state"}))
        # News of the plugin's loading may come before the state, or after
        regs = r.wait(3)
        while len(more := r.wait(len(regs) + 1, 0.5)) > len(regs):
            regs = more
        state = [d for d in map(json.loads, regs) if d.get("id") == 2]
        t.check(state and state[0].get("plugins"), f"its state: {regs}")
        cid, room, news = 2, keep - sum(13 + len(d) for d in regs), 300
        base = 0
        while room >= news:
            k = max(1, min(room - news - base, 200)) if base else 1
            cid += 1
            r.write(r.regular({"cmd": "close", "id": cid, "sid": "a" * k}))
            regs = r.wait(len(regs) + 1)
            base = 13 + len(regs[-1]) - k
            room = keep - sum(13 + len(d) for d in regs)
            if room - base <= 0:
                break
        t.check(0 < room < news, f"room left {room}")
        c = Client(t)
        c.attach(reconnect=True, env=env)
        c.call("hello")
        c.call("debug", op="on", plugin="x")
        debuguntil(c, lambda p: p["debugged"], "build for debugging")
        time.sleep(0.5)
        n = len(r.wait(0, 0))
        t.check(n == len(regs), f"no room for the news: {r.wait(0, 0)[len(regs):]}")
        r.write(HEAD.pack(ACK, 0, n, 0))
        regs = r.wait(n + 1)
        t.check(len(regs) == n + 1 and json.loads(regs[-1]).get("ev") == "debug",
                f"the news: {regs[n:]}")
        c.stream.disconnect()
    finally:
        r.close()


def servedsearch(t, minute, held, off, url):
    """A search run here for a thin engine, its plugin stopped for so many
    seconds as it encodes the request, then let go on, or debugging ended."""
    stopsplugin(t, conf=f"[web]\nsearch = stops\nurl = {url}\n")
    c = Client(t)
    c.attach(env=dict(t.env, PROSPERO_TEST_WEB=t.args.url, PROSPERO_TEST_MINUTE_MS=minute))
    c.call("hello")
    c.call("debug", op="on", plugin="x")
    debuguntil(c, lambda p: p["debugged"], "build for debugging")
    debugbreak(c, "encoded")
    sv  = Served(t, c)
    cid = sv.call(json.dumps({"query": f"stops {t.nonce}"}).encode(), path="search",
                  endpoint="", keep=0)
    s = debuguntil(c, lambda p: p.get("stop"), "stop")["stop"]
    t.check(s["call"] == "prospero_search_encode", f"stopped: {s}")
    time.sleep(held)
    t.check(not [r for r in sv.records(cid) if "done" in r], f"it waits: {sv.records(cid)}")
    if off:
        c.call("debug", op="off", plugin="x")
    else:
        c.call("debug", op="go", plugin="x", how="continue", stop=s["id"])
    d = sv.done(cid)
    t.check(d["err"] == "ok" and "https://example.com/" in sv.text(cid),
            f"its hits: {d} {sv.text(cid)[:300]}")
    c.stream.disconnect()


@scenario
def relay_debug_search(t):
    """A search run for a thin engine outlasts a stop longer than all the
    time it may take, 1 s here."""
    servedsearch(t, "2000", 2.5, 0, "http://localhost/")


@scenario
def relay_debug_search_off(t):
    """One has its time anew as debugging ends: 4 s here, of which its
    answer takes 3, after a stop of 6."""
    servedsearch(t, "8000", 6, 1, "http://localhost/later")


@scenario
def relay_plugin_debug(t):
    """A delivered plugin debugged where it runs: its sources are on the
    computer that delivered it, so a file there is one by its path alone,
    and none is looked for here; its tool stops at a breakpoint, and
    goes on."""
    thinconfig(t)
    model = t.model("relay_plugin")
    st, mod = plugoffer("st", "stops")
    c, rl = relayclient(t, model, plugins=[st], plugmods={"st": mod})
    try:
        name = c.call("plugins")["plugins"][0]["name"]
        p = debuguntil(c, lambda p: p and "why" not in p, "its module", name)
        t.check(p.get("from") == "testbox", f"delivered: {p}")
        c.call("debug", op="on", plugin=name)
        debuguntil(c, lambda p: p["debugged"], "build for debugging", name)

        def find(path, **kw):
            r = c.call("debug", op="find", path=path, cwd=t.work, **kw)
            return [(p["name"], p["source"], bool(p.get("lines"))) for p in r["plugins"]]

        t.check(find(STOPS, away=1) == [(name, STOPS, True)], f"there: {find(STOPS, away=1)}")
        shutil.copy(os.path.join(PLUGINS, "stops.c"), t.work)
        here = os.path.join(t.work, "stops.c").replace("\\", "/")
        t.check(find(STOPS) == [] and find(here) == [] and find(here, away=1) == [],
                f"not here: {find(STOPS)} {find(here)} {find(here, away=1)}")
        r = c.call("debug", op="source", plugin=name, source=STOPS, cwd=t.work)
        t.check(r.get("ok") == 0 and "on the computer that delivered it" in r.get("err", ""),
                f"where: {r}")
        debugbreak(c, "reply", name)
        RELAYPLUG["calls"] = [("loop", {})]
        ends = []
        turn = threading.Thread(target=lambda: ends.append(relayturn(t, c, "go")))
        turn.start()
        s = debuguntil(c, lambda p: p.get("stop"), "stop", name)["stop"]
        t.check(s["tool"] == "loop" and s["frames"][0]["line"] == stopsline("reply")[0],
                f"stopped: {s}")
        c.call("debug", op="go", plugin=name, how="continue", stop=s["id"])
        turn.join(20)
        te = ends[0][1] if ends else []
        t.check([(e["status"], e["text"]) for e in te] == [("ok", "1")], f"its result: {te}")
    finally:
        rl.stop = True


@scenario
def relay_plugin_serve(t):
    """An engine offers its own plugins to thin engines, each by its
    module's hash, the names of its secrets that are set and never their
    values, but for one that says remote = no; it serves a module for its
    hash, refusing a stale hash and a plugin it doesn't deliver; it makes
    a plugin's request, its secret filled in and taken out of what comes
    back, to the hosts of its url settings and its manifest alone."""
    plugdir = os.path.join(t.root, "plugins")
    os.makedirs(plugdir, exist_ok=True)
    module = os.path.join(plugdir, "tt.wasm")
    shutil.copy(os.path.join(PLUGINS, "testtool.wasm"), module)
    with open(module, "rb") as f:
        data = f.read()
    sha = hashlib.sha256(data).hexdigest()
    t.write_config(t.args.url, f"[plugin tt]\npath = {module}\nsetting.token = env:TT_TOKEN\n"
                               f"setting.server = env:TT_SERVER\n"
                               f"[plugin mine]\npath = {module}\nremote = no\n")
    c = Client(t)
    c.attach(env=dict(t.env, PROSPERO_TEST_WEB=t.args.url, TT_TOKEN=TT_SECRET,
                      TT_SERVER="http://set.test.example/x"))
    c.call("hello")
    o = c.call("offer")["offer"]
    plugs = o.get("plugins", [])
    t.check([p["name"] for p in plugs] == ["tt"], f"offered {plugs}")
    t.check(TT_SECRET not in json.dumps(o), "no secret in the offer")
    if plugs:
        p = plugs[0]
        t.check(p.get("sha256") == sha and p.get("size") == len(data) and
                p.get("secrets") == ["token"] and
                p.get("hosts") == ["http://set.test.example:80", "plugin.test.example"] and
                p.get("net") == 1 and p.get("judge") == 0 and
                p.get("config") == {"server": "http://set.test.example/x"} and
                json.loads(p.get("manifest") or "{}").get("name") == "testtool",
                f"tt {dict(p, manifest='...')}")

    sv = Served(t, c)

    def get(path):
        a = sv.call(b"", path=path, endpoint="", keep=0, method="GET")
        d = sv.done(a)
        return d, b"".join(base64.b64decode(r["body"]) for r in sv.records(a) if "body" in r)

    d, got = get(f"plugin/tt/{sha}")
    t.check(d["err"] == "ok" and got == data, f"served {d} {len(got)} bytes")
    d, got = get(f"plugin/tt/{'0' * 64}")
    t.check(d == {"err": "connect", "text": "tt's module changed there: a new offer follows"}
            and not got, f"stale {d}")
    d, _ = get(f"plugin/mine/{sha}")
    t.check(d == {"err": "connect", "text": "no plugin named mine is delivered here"},
            f"mine {d}")

    def http(name, req, body=b""):
        payload = json.dumps({"request": json.dumps(req)}).encode() + b"\n" + body
        a = sv.call(payload, path=f"plugin/{name}/http", endpoint="", keep=0)
        d = sv.done(a)
        heads = [r["head"] for r in sv.records(a) if "head" in r]
        text = b"".join(base64.b64decode(r["body"]) for r in sv.records(a) if "body" in r)
        return d, heads, text.decode("utf-8", "replace")

    url = f"https://plugin.test.example/{t.nonce}/echo"
    d, heads, text = http("tt", {"method": "POST", "url": url,
                                 "headers": {"x-token": "Bearer {{token}}"}}, b"hello")
    t.check(d["err"] == "ok" and len(heads) == 1 and heads[0]["status"] == 200 and
            "X-Echo-Token: Bearer [secret]" in heads[0]["headers"] and
            TT_SECRET not in heads[0]["headers"], f"head {d} {heads}")
    t.check(text == "POST\nBearer [secret]\nhello", f"body {text!r}")
    with fake_provider.STATE.lock:
        sent = [w for w in fake_provider.STATE.web if t.nonce in w["path"]]
    t.check(len(sent) == 1 and {k.lower(): v for k, v in sent[0]["headers"].items()}.get(
        "x-token") == f"Bearer {TT_SECRET}" and sent[0]["body"] == "hello", f"sent {sent}")
    d, heads, _ = http("tt", {"url": f"https://other.example.org/{t.nonce}/echo"})
    t.check(d["err"] == "connect" and d["text"].startswith("refused there: it ") and
            "other.example.org" in d["text"] and not heads, f"another host {d}")
    d, _, _ = http("mine", {"url": url})
    t.check(d == {"err": "connect", "text": "no plugin named mine is delivered here"},
            f"mine's request {d}")
    with fake_provider.STATE.lock:
        sent = [w for w in fake_provider.STATE.web if t.nonce in w["path"]]
    t.check(len(sent) == 1, f"sent {[w['path'] for w in sent]}")
    # The host of its url setting, on that port alone, with https's not
    # reached by a setting for http
    d, heads, _ = http("tt", {"url": f"http://set.test.example/{t.nonce}/y"})
    t.check(d["err"] == "ok" and heads and heads[0]["status"] == 404, f"its setting's {d}")
    for other in ("https://set.test.example", "http://set.test.example:81"):
        d, heads, _ = http("tt", {"url": f"{other}/{t.nonce}/y"})
        t.check(d["err"] == "connect" and other in d["text"] and not heads, f"{other}: {d}")
    with fake_provider.STATE.lock:
        sent = [w["path"] for w in fake_provider.STATE.web if t.nonce in w["path"]]
    t.check(sent[1:] == [f"/web/set.test.example/{t.nonce}/y"], f"sent {sent}")


FAKE_MCP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fake_mcp.py")


def mcplogged(path):
    """The messages tests/fake_mcp.py logged, of every server."""
    try:
        with open(path, encoding="utf-8") as f:
            return [json.loads(x) for x in f if x.strip()]
    except OSError:
        return []


class FakeMcpHttp:
    """tests/fake_mcp.py --http, logging to log."""

    def __init__(self, t, log, oauth=False):
        flags = ["--http"] + (["--oauth"] if oauth else [])
        self.p = subprocess.Popen([sys.executable, FAKE_MCP] + flags, stdout=subprocess.PIPE,
                                  text=True, env=dict(t.env, FAKE_MCP_LOG=log))
        t.procs.append(self.p)
        line = self.p.stdout.readline()
        t.check(line.strip().isdigit(), f"the fake HTTP server did not start: {line!r}")
        self.url = f"http://127.0.0.1:{int(line)}/mcp"


@scenario
def relay_mcp(t):
    """A thin host uses the MCP servers its computer offers, at
    relay://mcp/NAME: a session's call asks, naming the computer, and
    runs there; one the computer trusts runs unasked; with the computer
    gone none runs, saying so; and the thin engine's own definition of
    the name wins over the computer's."""
    thinconfig(t)
    model = t.model("relay_mcp")
    h = {"name": "h", "description": "Home", "timeout": 30, "startup_timeout": 30}
    c, rl = relayclient(t, model, mcp=[h])
    try:
        RELAYMCP["calls"] = [("mcp__h__echo", {"text": "hi"})]
        asks, te = relayturn(t, c, "go", attended=1, allow=1)
        t.check(len(asks) == 1 and asks[0].get("detail", "").startswith("MCP h on testbox: "),
                f"asked {asks}")
        t.check([(e["status"], e["text"]) for e in te] == [("ok", "echo: hi")], f"ran {te}")
        with rl.lock:
            methods = [(p, m.get("method")) for p, m in rl.mcpcalls]
        t.check(("mcp/h", "initialize") in methods and ("mcp/h", "tools/list") in methods and
                ("mcp/h", "tools/call") in methods, f"relayed {methods}")
        srv = [s for s in c.call("mcp").get("servers", []) if s.get("name") == "h"]
        t.check(srv and srv[0].get("url", "relay://mcp/h") == "relay://mcp/h", f"mcp {srv}")

        # Trusted there: no ask
        c.call("relay.offer", offer=offer(t, model, mcp=[dict(h, trust=1)]))
        asks, te = relayturn(t, c, "go", attended=1)
        t.check(not asks and [(e["status"], e["text"]) for e in te] == [("ok", "echo: hi")],
                f"trusted {asks} {te}")

        # The computer gone: none offers it now
        c2 = Client(t)
        c2.attach()
        c2.call("hello")
        c.stream.disconnect()
        rl.stop = True
        deadline = time.monotonic() + 20
        why = ""
        while time.monotonic() < deadline:
            why = c2.call("mcp", name="h", start=1).get("why", "")
            if why:
                break
            time.sleep(0.2)
        t.check("no computer connected now offers it" in why or "disconnected" in why,
                f"gone {why!r}")
        c = c2

        # The thin engine's own server of the name wins
        log = os.path.join(t.root, "mcp.log")
        thinconfig(t, f"[mcp h]\ncommand = '{sys.executable}' '{FAKE_MCP}'\n")
        c3, rl3 = relayclient(t, model, mcp=[dict(h, trust=1)])
        c = c3
        asks, te = relayturn(t, c3, "go", attended=1, allow=1)
        t.check(len(asks) == 1 and asks[0].get("detail", "").startswith("MCP h: "),
                f"own asked {asks}")
        t.check([(e["status"], e["text"]) for e in te] == [("ok", "echo: hi")], f"own ran {te}")
        t.check(not rl3.mcpcalls, f"relayed {rl3.mcpcalls}")
    finally:
        c.stream.close()


@scenario
def relay_far_mcp(t):
    """A subagent on a thin host uses an MCP server of its parent's
    computer, which the link offers, trusted there, and serves: the call
    runs there, unasked."""
    thinconfig(t)
    log = os.path.join(t.root, "mcp.log")
    FARPLUG["calls"] = [("mcp__fk__echo", {"text": "far"})]
    xextra = f"[mcp fk]\ncommand = '{sys.executable}' '{FAKE_MCP}'\ntrust = yes\n"
    f = Far(t, "relay_far_mcp", xextra=xextra, xenv={"FAKE_MCP_LOG": log})
    try:
        sid = f.parent()
        end = f.ends(sid, timeout=60)
        t.check(end.get("why") == "done", f"turn end {end}")
        te = [r for r in f.x.records if r.get("ev") == "tool.end" and r.get("sid") == sid]
        text = report(te[0].get("text", "")) if te else ""
        t.check(text == '["echo: far"]', f"report {text!r}")
        calls = [m for m in mcplogged(log) if m.get("method") == "tools/call"]
        t.check(len(calls) == 1, f"served {calls}")
    finally:
        f.quit()


@scenario
def relay_mcp_serve(t):
    """An engine offers its configuration's MCP servers to thin engines,
    but for one that says remote = no, one turned off, and none of a
    project's; it answers each as a server of its own at mcp/NAME:
    initialize, saying where the tools run, tools/list, its kept tools
    only, tools/call passed on to its server, a filtered tool refused,
    other methods refused, a notification taken, a GET refused; a
    cancel reaches the server, its timeout ends a call, and a server
    that needs a sign-in says where."""
    log = os.path.join(t.root, "mcp.log")
    web = FakeMcpHttp(t, log, oauth=True)
    cmd = f"'{sys.executable}' '{FAKE_MCP}'"
    t.write_config(t.args.url, f"[mcp fk]\ncommand = {cmd}\ndescription = The fake\n"
                               f"timeout = 4\n"
                               f"[mcp home]\ncommand = {cmd}\nremote = no\n"
                               f"[mcp cut]\ncommand = {cmd}\ntools = -echo\nlazy = yes\n"
                               f"[mcp off]\ncommand = {cmd}\nenabled = no\n"
                               f"[mcp web]\nurl = {web.url}\ntrust = yes\n")
    with open(os.path.join(t.work, ".mcp.json"), "w") as f:
        json.dump({"mcpServers": {"proj": {"command": sys.executable, "args": [FAKE_MCP]}}}, f)
    c = Client(t)
    c.attach(env=dict(t.env, FAKE_MCP_LOG=log))
    c.call("hello")

    o = c.call("offer")["offer"]
    mcp = {m["name"]: m for m in o.get("mcp", [])}
    t.check(sorted(mcp) == ["cut", "fk", "web"], f"offered {sorted(mcp)}")
    t.check(mcp.get("fk", {}).get("description") == "The fake" and
            mcp.get("fk", {}).get("timeout") == 4 and "lazy" not in mcp.get("fk", {}) and
            mcp.get("cut", {}).get("lazy") == 1 and mcp.get("web", {}).get("trust") == 1 and
            "trust" not in mcp.get("fk", {}), f"servers {mcp}")
    t.check(web.url not in json.dumps(o) and FAKE_MCP not in json.dumps(o),
            "no command or url offered")

    sv = Served(t, c)

    def rpc(name, msg, method="POST", timeout=40):
        body = json.dumps(msg).encode() if msg is not None else b""
        a = sv.call(body, path=f"mcp/{name}", endpoint="", keep=0, method=method)
        d = sv.done(a, timeout)
        heads = [r["head"] for r in sv.records(a) if "head" in r]
        text = sv.text(a)
        return d, heads, (json.loads(text) if text.strip() else None)

    init = {"jsonrpc": "2.0", "id": 1, "method": "initialize",
            "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                       "clientInfo": {"name": "thin", "version": "0"}}}
    d, heads, got = rpc("fk", init)
    res = (got or {}).get("result", {})
    t.check(d["err"] == "ok" and heads and heads[0]["status"] == 200 and got.get("id") == 1 and
            res.get("protocolVersion") and
            res.get("instructions", "").startswith("This server's tools run on ") and
            "not on this machine." in res.get("instructions", ""), f"initialize {d} {got}")

    d, _, got = rpc("fk", {"jsonrpc": "2.0", "id": "two", "method": "tools/list"})
    names = [x["name"] for x in (got or {}).get("result", {}).get("tools", [])]
    t.check(got and got.get("id") == "two" and "echo" in names and "slow" in names,
            f"fk's tools {names} {d}")
    ro = [x for x in got["result"]["tools"] if x["name"] == "echo"] if got else []
    t.check(ro and ro[0].get("annotations", {}).get("readOnlyHint") is True and
            ro[0].get("inputSchema", {}).get("type") == "object", f"echo {ro}")
    d, _, got = rpc("cut", {"jsonrpc": "2.0", "id": 3, "method": "tools/list"})
    names = [x["name"] for x in (got or {}).get("result", {}).get("tools", [])]
    t.check(names and "echo" not in names and "slow" in names, f"cut's tools {names} {d}")

    d, _, got = rpc("fk", {"jsonrpc": "2.0", "id": 4, "method": "tools/call",
                           "params": {"name": "echo", "arguments": {"text": "hi"}}})
    content = (got or {}).get("result", {}).get("content", [])
    t.check(got and got.get("id") == 4 and content and content[0].get("text") == "echo: hi",
            f"echo {d} {got}")
    d, _, got = rpc("cut", {"jsonrpc": "2.0", "id": 5, "method": "tools/call",
                            "params": {"name": "echo", "arguments": {"text": "hi"}}})
    t.check(got and got.get("error", {}).get("code") == -32602, f"filtered {got}")
    d, _, got = rpc("fk", {"jsonrpc": "2.0", "id": 6, "method": "resources/list"})
    t.check(got and got.get("error", {}).get("code") == -32601, f"other method {got}")
    d, _, got = rpc("fk", {"jsonrpc": "2.0", "id": 7, "method": "ping"})
    t.check(got == {"jsonrpc": "2.0", "id": 7, "result": {}}, f"ping {got}")
    d, heads, got = rpc("fk", {"jsonrpc": "2.0", "method": "notifications/initialized"})
    t.check(d["err"] == "ok" and heads and heads[0]["status"] == 202 and got is None,
            f"notification {d} {heads} {got}")
    d, _, _ = rpc("fk", None, method="GET")
    t.check(d["err"] == "connect", f"GET {d}")
    for name in ("home", "off", "proj", "nope"):
        d, _, _ = rpc(name, init)
        t.check(d == {"err": "connect", "text": f"no MCP server named {name} is offered here"},
                f"{name}: {d}")

    # A cancel reaches the server; its timeout ends a call
    a = sv.call(json.dumps({"jsonrpc": "2.0", "id": 8, "method": "tools/call",
                            "params": {"name": "slow", "arguments": {"seconds": 30}}}).encode(),
                path="mcp/fk", endpoint="", keep=0)
    deadline = time.monotonic() + 20
    def slowsent():
        return [m for m in mcplogged(log) if m.get("method") == "tools/call" and
                m.get("params", {}).get("name") == "slow"]
    while not slowsent() and time.monotonic() < deadline:
        time.sleep(0.1)
    c.stream.command({"cmd": "relay.call", "cid": a, "origin": "thin", "cancel": 1})
    d = sv.done(a)
    t.check(d["err"] == "cancel", f"cancelled {d}")
    rpcid = slowsent()[0]["id"] if slowsent() else None
    while time.monotonic() < deadline and not [
            m for m in mcplogged(log) if m.get("method") == "notifications/cancelled" and
            m.get("params", {}).get("requestId") == rpcid]:
        time.sleep(0.1)
    t.check(any(m.get("method") == "notifications/cancelled" and
                m.get("params", {}).get("requestId") == rpcid for m in mcplogged(log)),
            f"the server told of the cancel of {rpcid}")
    d, _, got = rpc("fk", {"jsonrpc": "2.0", "id": 9, "method": "tools/call",
                           "params": {"name": "slow", "arguments": {"seconds": 30}}})
    res = (got or {}).get("result", {})
    text = (res.get("content") or [{}])[0].get("text", "")
    t.check(res.get("isError") is True and text.startswith("Timed out: the MCP server fk on ") and
            "within 4s" in text.replace(" seconds", "s"), f"timeout {got}")

    # Signing in is the computer's
    d, _, got = rpc("web", init)
    msg = (got or {}).get("error", {}).get("message", "")
    t.check("sign in to it on " in msg and msg.endswith(": Settings, at mcp web"),
            f"web {d} {got}")


def lanaddress(host):
    """This machine's address on the network that reaches host."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((socket.gethostbyname(host), 9))
        return s.getsockname()[0]
    finally:
        s.close()


def remote_sh(a, script):
    if a.shell:
        return subprocess.run(["ssh", a.ssh, a.shell], input=script,
                              capture_output=True, text=True)
    if a.windows:
        return subprocess.run(["ssh", a.ssh, "w64devkit\\bin\\sh.exe -l -s"],
                              input="export PATH=\"$HOME/w64devkit/bin:$PATH\"\n" + script,
                              capture_output=True, text=True)
    return subprocess.run(["ssh", a.ssh, "sh -s"], input=script, capture_output=True,
                          text=True)


def remote_write(a, path, text):
    remote_sh(a, f"cat > {path} <<'EOF'\n{text}EOF\n")


def main():
    # No container runtime unless a scenario gives one: the machine's own
    # Docker would change the task tool, and leave its commands running
    os.environ.setdefault("PROSPERO_TEST_DOCKER", os.path.join(os.sep, "nonexistent", "docker"))
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--prospero", required=True)
    ap.add_argument("--ssh", help="a host for the ssh scenarios")
    ap.add_argument("--remote-prospero", help="the harness built there")
    ap.add_argument("--remote-root", help="a directory of ours there")
    ap.add_argument("--windows", action="store_true", help="the ssh host is Windows")
    ap.add_argument("--shell", help="the ssh host's shell for scripts (default: sh -s)")
    ap.add_argument("--no-tunnel", action="store_true",
                    help="the ssh host cannot forward a port back")
    ap.add_argument("--shim", help="Windows: the program of tests/shim_win32.c")
    ap.add_argument("-v", action="store_true")
    ap.add_argument("names", nargs="*")
    args = ap.parse_args()

    # Without a tunnel the provider listens where the ssh host reaches
    # this machine, its LAN address
    lan = args.ssh and args.no_tunnel
    srv, url = fake_provider.start(lanaddress(args.ssh) if lan else "127.0.0.1")
    args.url = url
    tunnel = None
    if args.ssh:
        args.remote_url = url
        args.remote_work = f"{args.remote_root}/work"
        remote_sh(args, f"mkdir -p {args.remote_work}")
    if args.ssh and not args.no_tunnel:
        port = srv.server_address[1]
        rport = 21000 + port % 20000
        tunnel = subprocess.Popen(["ssh", "-N", "-o", "ExitOnForwardFailure=yes",
                                   "-R", f"{rport}:127.0.0.1:{port}", args.ssh])
        args.remote_url = f"http://127.0.0.1:{rport}"
        time.sleep(2)
    names = args.names or list(SCENARIOS)
    failed = 0
    try:
        for name in names:
            t = T(args, name)
            t0 = time.monotonic()
            try:
                r = SCENARIOS[name](t)
                status, why = ("skip", "") if r == "skip" else ("ok", "")
            except (Failure, fake_phone.Failure) as e:
                status, why = "FAIL", str(e)
            except Exception:
                status, why = "FAIL", traceback.format_exc()
            finally:
                t.cleanup()
            failed += status == "FAIL"
            print(f"{status:4} {name:20} {time.monotonic() - t0:6.1f} s  "
                  f"{why.splitlines()[0] if why else ''}", flush=True)
            if args.v and status == "FAIL":
                print("     " + why.replace("\n", "\n     "))
    finally:
        fake_provider.STATE.stop.set()
        if tunnel:
            tunnel.terminate()
        srv.shutdown()
    print(f"{len(names) - failed}/{len(names)} remote scenarios passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
