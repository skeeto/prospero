"""A phone's side of the phones' server (src/phoneserve.cpp), as
scenarios.py and remote.py play it: a browser with the page open, and the
proxy in front of Prospero that passes its requests on, each a connection
of its own to a port of 127.0.0.1.

Where the harness runs on a Windows host over ssh (via, the host's name),
so that only programs there reach the port, a connection is busybox's nc
on that host.
"""

import json
import os
import random
import socket
import subprocess
import threading
import time

SITE = "https://phone.example"  # [mobile] url: where the proxy answers


class Failure(Exception):
    pass


class Dial:
    """A connection. With slow, nothing of it is read until reads is set,
    and the system takes little in between."""

    def __init__(self, port, via=None, slow=False, to="127.0.0.1"):
        self.got = b""
        self.over = False
        self.cond = threading.Condition()
        self.sock = self.p = None
        self.reads = threading.Event()
        if not slow:
            self.reads.set()
        if via:
            self.p = subprocess.Popen(["ssh", "-o", "ConnectTimeout=30", via,
                                       f"busybox nc {to} {port}"],
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      stderr=subprocess.DEVNULL, bufsize=0)
        else:
            self.sock = socket.socket()
            if slow:
                self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16 << 10)
            self.sock.settimeout(2)  # macOS may say nothing where nobody listens
            try:
                self.sock.connect((to, port))
            except OSError:
                self.sock.close()
                raise
            self.sock.settimeout(None)
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            self.reads.wait()
            try:
                data = (self.sock.recv(1 << 16) if self.sock else
                        os.read(self.p.stdout.fileno(), 1 << 16))
            except (OSError, ValueError):
                data = b""
            with self.cond:
                self.got += data
                self.over = not data
                self.cond.notify_all()
            if not data:
                return

    def send(self, data):
        try:
            if self.sock:
                self.sock.sendall(data)
            else:
                self.p.stdin.write(data)
        except OSError:
            pass  # it closed, having said why, or not

    def wait(self, pred, timeout):
        """Whether what came is as pred has it, or nothing more comes, in
        time."""
        with self.cond:
            return self.cond.wait_for(lambda: pred(self.got) or self.over, timeout)

    def ends(self, timeout):
        return self.wait(lambda got: False, timeout)

    def close(self):
        if self.sock:
            try:
                self.sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            self.sock.close()
        else:
            self.p.kill()
            self.p.wait()
        self.reads.set()


def bound(port, via):
    """The addresses on which programs of a Windows host listen on a port.
    A connection can't tell: Windows tries a closed port again for two
    seconds, which looks like one that is open."""
    r = subprocess.run(["ssh", "-o", "ConnectTimeout=30", via, "netstat -an -p tcp"],
                       capture_output=True, text=True, timeout=60)
    rows = [x.split() for x in r.stdout.splitlines()]
    if not any(x[:1] == ["TCP"] for x in rows):
        raise RuntimeError(f"netstat on {via}: {r.stdout[:200]} {r.stderr[:200]}")
    return [x[1].rsplit(":", 1)[0] for x in rows
            if x[:1] == ["TCP"] and x[1].endswith(f":{port}") and x[2] == "0.0.0.0:0"]


def dial(port, via=None, within=10, to="127.0.0.1", **kw):
    """A connection, as soon as something listens there."""
    deadline = time.monotonic() + within
    while True:
        try:
            if not via or {to, "0.0.0.0"} & set(bound(port, via)):
                return Dial(port, via, to=to, **kw)
        except OSError:
            pass
        if time.monotonic() > deadline:
            raise Failure(f"nothing listens on port {port}")
        time.sleep(0.05)


def listens(port, want=True, within=8, via=None, to="127.0.0.1"):
    """Whether something comes to listen on a port in time, or with want
    false, whether nothing does any more."""
    deadline = time.monotonic() + within
    while True:
        try:
            if via:
                got = bool({to, "0.0.0.0"} & set(bound(port, via)))
            else:
                dial(port, None, 0, to).close()
                got = True
        except Failure:
            got = False
        if got == want or time.monotonic() > deadline:
            return got == want
        time.sleep(0.05)


def freeport(via=None):
    """A port for a test's server. Not among those the system hands out by
    itself, which a connection of anyone's may have in a moment."""
    while True:
        port = random.randrange(21000, 29000)
        if via:
            return port
        with socket.socket() as s:
            try:
                s.bind(("127.0.0.1", port))
                return port
            except OSError:
                pass


def parsed(got):
    """An HTTP answer taken apart: (status, headers, body), its body whole
    if it says how long that is; or status 0 for none."""
    if not got:
        return 0, {}, b""
    head, _, body = got.partition(b"\r\n\r\n")
    lines = head.decode().split("\r\n")
    headers = {k.lower(): v for k, v in (x.split(": ", 1) for x in lines[1:])}
    n = headers.get("content-length")
    if n is not None and int(n) != len(body):
        raise Failure(f"{len(body)} bytes of a body of {n}: {head!r}")
    return int(lines[0].split()[1]), headers, body


class Phone:
    def __init__(self, port, key="", name="", via=None):
        self.port, self.key, self.name, self.via = port, key, name, via

    def dial(self, **kw):
        return dial(self.port, self.via, **kw)

    def head(self, method, path, length, **headers):
        """A request's head, as tailscale serve passes it on. Headers by
        keyword, None for one left out."""
        h = {"Host": SITE.split("//")[1], "X-Forwarded-For": "100.64.0.7",
             "X-Forwarded-Host": SITE.split("//")[1], "X-Forwarded-Proto": "https",
             "Origin": SITE, "X-Prospero-Key": self.key or None,
             "Content-Length": length, "User-Agent": "Mozilla/5.0 (Linux; Android 13)"}
        h.update({k.replace("_", "-"): v for k, v in headers.items()})
        return (f"{method} {path} HTTP/1.1\r\n" +
                "".join(f"{k}: {v}\r\n" for k, v in h.items() if v is not None) +
                "\r\n").encode()

    def raw(self, data, timeout=15):
        """The answer to these bytes, taken apart."""
        d = self.dial()
        try:
            d.send(data)
            if not d.ends(timeout):
                raise Failure(f"no whole answer in {timeout} s: {d.got[:300]!r}")
            return parsed(d.got)
        finally:
            d.close()

    def ask(self, method, path, body=b"", timeout=15, **headers):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        return self.raw(self.head(method, path, len(body), **headers) + body, timeout)

    def post(self, path, body, **kw):
        """The answer's JSON, with its status."""
        status, _, got = self.ask("POST", path, body, **kw)
        return dict(json.loads(got), status=status)

    def do(self, what, sid, **kw):
        if what in ("prompt", "steer"):
            kw.setdefault("once", f"{random.randrange(1 << 64):016x}")
        return self.post("/do", {"do": what, "sid": sid, **kw})

    def stream(self, sid=None, seq=None, **kw):
        return Stream(self, {k: v for k, v in (("sid", sid), ("seq", seq)) if v is not None}, **kw)


class Stream:
    """A stream that a phone has open: raw, its lines after the head, and
    recs, what is in them."""

    def __init__(self, phone, body, slow=False):
        self.d = phone.dial(slow=slow)
        body = json.dumps(body).encode()
        self.d.send(phone.head("POST", "/stream", len(body)) + body)
        self.raw, self.recs, self.at = [], [], None

    def take(self):
        with self.d.cond:
            got = self.d.got
        if self.at is None:
            end = got.find(b"\r\n\r\n")
            if end < 0:
                return
            self.at = end+4
            if not got.startswith(b"HTTP/1.1 200 "):
                raise Failure(f"refused: {got!r}")
        while (end := got.find(b"\n", self.at)) >= 0:
            line = got[self.at:end+1]
            self.at = end+1
            self.raw.append(line)
            self.recs.append(json.loads(line) if line.strip() else {"beat": 1})

    def wait(self, pred, timeout=15):
        """The first record as pred has it."""
        deadline = time.monotonic() + timeout
        n = 0
        while True:
            over = self.d.over
            self.take()
            for i in range(n, len(self.recs)):
                if pred(self.recs[i]):
                    return self.recs[i]
            n = len(self.recs)
            if over or time.monotonic() > deadline:
                raise Failure(f"{'ended' if over else 'timed out'} without it; saw " +
                              str([x["ev"] if "ev" in x else next(iter(x)) for x in self.recs])[:2000])
            with self.d.cond:
                self.d.cond.wait_for(lambda: self.d.over or
                                     self.d.got.find(b"\n", self.at or 0) >= 0, 0.5)

    def shared(self, **kw):
        """Its session's state is here whole: the share record is its last."""
        return self.wait(lambda x: x.get("ev") == "share", **kw)

    def all(self, ev, sid=None):
        self.take()
        return [x for x in self.recs if x.get("ev") == ev and sid in (None, x.get("sid"))]

    def durable(self):
        """Its lines that are in the log."""
        self.take()
        return [raw for raw, x in zip(self.raw, self.recs) if "ev" in x and "seq" in x]

    def ends(self, why, timeout=15):
        """The last line says why, and the connection is over."""
        e = self.wait(lambda x: "end" in x, timeout)
        if not self.d.ends(5) or self.recs[-1] is not e or e["end"] != why:
            raise Failure(f"ends by {why!r}, and then nothing: {self.recs[-3:]}")
        self.d.close()

    def close(self):
        self.d.close()
