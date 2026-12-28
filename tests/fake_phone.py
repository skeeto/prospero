"""A phone's side of the phones' server (src/phoneserve.cpp), as
scenarios.py and remote.py play it: a browser with the page open, and the
proxy in front of Prospero that passes its requests on, each a connection
of its own to a port of 127.0.0.1, or of ::1. And another program that has
that port (Taker).

Where the harness runs on a Windows host over ssh (via, the host's name),
so that only programs there reach the port, a connection is busybox's nc
on that host.
"""

import json
import os
import random
import re
import socket
import struct
import subprocess
import threading
import time

SITE = "https://phone.example"  # [mobile] url: where the proxy answers
LOOPS = ("127.0.0.1", "::1")    # where Prospero has the port


class Failure(Exception):
    pass


def family(addr):
    return socket.AF_INET6 if ":" in addr else socket.AF_INET


def ipv6():
    """Whether this computer has ::1."""
    try:
        with socket.socket(socket.AF_INET6) as s:
            s.bind(("::1", 0))
        return True
    except OSError:
        return False


def complete(got):
    """Whether the answer is here whole, by what its head says. Prospero
    doesn't end a connection before the phone does, so as to leave nothing
    at its port."""
    while got.startswith(b"HTTP/1.1 100 "):
        got = got.partition(b"\r\n\r\n")[2]
    head, sep, body = got.partition(b"\r\n\r\n")
    n = re.search(rb"\r\nContent-Length: (\d+)", head)
    if n:
        return bool(sep) and len(body) >= int(n[1])
    return bool(sep) and (got.startswith(b"HTTP/1.1 304 ") or body.endswith(b"\r\n0\r\n\r\n"))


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
            self.sock = socket.socket(family(to))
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

    def floods(self, timeout):
        """Whether it is cut off in time as it sends on and on."""
        end = time.monotonic() + timeout
        self.sock.settimeout(timeout)
        try:
            while time.monotonic() < end:
                self.sock.send(b"x" * (64 << 10))
        except OSError:
            pass
        return time.monotonic() < end

    def wait(self, pred, timeout):
        """Whether what came is as pred has it, or nothing more comes, in
        time."""
        with self.cond:
            return self.cond.wait_for(lambda: pred(self.got) or self.over, timeout)

    def answered(self, timeout):
        """Whether the answer to a request came whole in time, or none."""
        return self.wait(complete, timeout)

    def ends(self, timeout):
        """Whether the connection is over in time."""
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
    r = subprocess.run(["ssh", "-o", "ConnectTimeout=30", via, "netstat -an"],
                       capture_output=True, text=True, timeout=60)
    rows = [x.split() for x in r.stdout.splitlines()]
    if not any(x[:1] == ["TCP"] for x in rows):
        raise RuntimeError(f"netstat on {via}: {r.stdout[:200]} {r.stderr[:200]}")
    return [x[1].rsplit(":", 1)[0].strip("[]") for x in rows
            if x[:1] == ["TCP"] and x[1].endswith(f":{port}") and x[2] in ("0.0.0.0:0", "[::]:0")]


def powershell(via, script, **kw):
    """A script of one line, on a Windows host."""
    return subprocess.Popen(["ssh", "-o", "ConnectTimeout=30", via, 'powershell -NoProfile -Command "' +
                             script.replace("$", "\\$") + '"'],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, **kw)


class Taker:
    """Another program that has something at a port, and what it is sent
    there. How: it listens at an address; it is bound to that alone, for
    later; it has a connection from when it did listen; or it has one that
    is hidden, both ends of it in a message between two sockets that
    nobody took yet, so that no list of the system's shows them."""

    def __init__(self, port, to="127.0.0.1", via=None, how="listens"):
        self.got, self.sock, self.p, self.ends, self.pair = [], None, None, [], ()
        self.at, self.port = to, port
        if via:
            ps = {"listens": f"$l = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Parse('{to}'), {port}); "
                             "$l.Start(); ",
                  "bound": f"$a = [Net.IPAddress]::Parse('{to}'); "
                           "$s = [Net.Sockets.Socket]::new($a.AddressFamily, 'Stream', 'Tcp'); "
                           "$s.SetSocketOption('Socket', 'ReuseAddress', $true); "
                           f"$s.Bind([Net.IPEndPoint]::new($a, {port})); ",
                  "connected": f"$a = [Net.IPAddress]::Parse('{to}'); "
                               f"$l = [Net.Sockets.TcpListener]::new($a, {port}); $l.Start(); "
                               "$c = [Net.Sockets.TcpClient]::new($a.AddressFamily); "
                               f"$c.Connect($a, {port}); $s = $l.AcceptTcpClient(); $l.Stop(); "}[how]
            self.p = powershell(via, ps + "'has it'; [Console]::In.ReadLine()")
            if "has it" not in self.p.stdout.readline():
                raise RuntimeError(f"nothing takes port {port} of {via}")
            return
        self.sock = socket.socket(family(to))
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind((to, port))
        if how == "bound":
            return
        self.sock.listen()
        if how in ("connected", "hidden"):
            self.ends = [socket.create_connection((to, port)), self.sock.accept()[0]]
            self.sock.close()
        if how == "hidden":
            for s in self.ends:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            self.pair = socket.socketpair()
            socket.send_fds(self.pair[0], [b"x"], [s.fileno() for s in self.ends])
            for s in self.ends:
                s.close()
            self.ends = []
        elif how == "connected":
            pass
        else:
            threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                c = self.sock.accept()[0]
                c.settimeout(2)
                self.got.append(c.recv(1 << 16))
                c.close()
            except OSError:
                if self.sock.fileno() < 0:
                    return

    def close(self):
        if self.p:
            self.p.communicate("\n", timeout=30)
            return
        if self.ends:
            self.ends[0].close()
            self.ends[1].recv(1)  # that end first, or this one lingers at the port
            self.ends[1].close()
        for s in self.pair:
            s.close()
        try:
            self.sock.shutdown(socket.SHUT_RDWR)  # or accept goes on (Linux)
        except OSError:
            pass
        self.sock.close()
        # The system lets go of the port a moment later
        deadline = time.monotonic() + 5
        while not self.free() and time.monotonic() < deadline:
            time.sleep(0.001)

    def free(self):
        with socket.socket(family(self.at)) as s:
            if ":" in self.at:
                s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)
            try:
                s.bind((self.at, self.port))
            except OSError:
                return False
        return True


def binds(port, via=None):
    """How else another program can have a port that Prospero has, of all
    the ways at this computer's own addresses and at every address. (One
    of the network's addresses doesn't matter: what comes to 127.0.0.1
    can't come to that, nor can it be answered from there.)"""
    if via:
        ps = ("foreach ($i in '0.0.0.0', '127.0.0.1', '::', '::1') { foreach ($o in '', 'ReuseAddress', "
              "'ExclusiveAddressUse') { $a = [Net.IPAddress]::Parse($i); "
              "$s = [Net.Sockets.Socket]::new($a.AddressFamily, 'Stream', 'Tcp'); "
              "if ($o) { $s.SetSocketOption('Socket', $o, $true) }; "
              f"try {{ $s.Bind([Net.IPEndPoint]::new($a, {port})); $i + ' ' + $o }} catch {{ }}; "
              "$s.Close() } }; 'done'")
        out = powershell(via, ps).communicate(timeout=60)[0].splitlines()
        if out[-1:] != ["done"]:
            raise RuntimeError(f"binds on {via}: {out}")
        return out[:-1]
    got = []
    for to in ("0.0.0.0", "127.0.0.1") + (("::", "::1", "::ffff:0.0.0.0", "::ffff:127.0.0.1") if ipv6() else ()):
        for only in (1, 0) if to in ("::", "::1") else (0,):
            for opts in ((), (socket.SO_REUSEADDR,), (socket.SO_REUSEPORT,),
                         (socket.SO_REUSEADDR, socket.SO_REUSEPORT)):
                with socket.socket(family(to)) as s:
                    if family(to) == socket.AF_INET6:
                        s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, only)
                    for o in opts:
                        s.setsockopt(socket.SOL_SOCKET, o, 1)
                    try:
                        s.bind((to, port))
                        got.append(f"{to} {opts}")
                    except OSError:
                        pass
    return got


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
        with socket.socket() as s, socket.socket(family(LOOPS[ipv6()])) as s6:
            try:
                s.bind(("127.0.0.1", port))
                if ipv6():
                    s6.bind(("::1", port))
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
    def __init__(self, port, key="", name="", via=None, to="127.0.0.1"):
        self.port, self.key, self.name, self.via, self.to = port, key, name, via, to

    def dial(self, **kw):
        return dial(self.port, self.via, to=self.to, **kw)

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

    def raw(self, data, timeout=15, within=10):
        """The answer to these bytes, taken apart."""
        d = self.dial(within=within)
        try:
            d.send(data)
            if not d.answered(timeout):
                raise Failure(f"no whole answer in {timeout} s: {d.got[:300]!r}")
            return parsed(d.got)
        finally:
            d.close()

    def ask(self, method, path, body=b"", timeout=15, within=10, **headers):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        return self.raw(self.head(method, path, len(body), **headers) + body, timeout, within)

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
        self.seen = 0        # bytes that came and were looked at,
        self.line = b""      # what they had of a line that isn't whole,
        self.last = False    # and whether the last chunk is among them

    def take(self):
        with self.d.cond:
            got = self.d.got
        self.seen = len(got)
        if self.at is None:
            end = got.find(b"\r\n\r\n")
            if end < 0:
                return
            self.at = end+4
            if not got.startswith(b"HTTP/1.1 200 ") or b"\r\nTransfer-Encoding: chunked\r\n" not in got[:end+4]:
                raise Failure(f"refused: {got!r}")
        body = [self.line]
        while (end := got.find(b"\r\n", self.at)) >= 0:
            n = int(got[self.at:end], 16)
            if self.last or len(got) < end+2+n+2:
                break
            if got[end+2+n:end+4+n] != b"\r\n":
                raise Failure(f"no chunk: {got[self.at:end+n+4][:200]!r}")
            body.append(got[end+2:end+2+n])
            self.at = end+4+n
            self.last = not n
        *lines, self.line = b"".join(body).split(b"\n")
        for line in lines:
            self.raw.append(line + b"\n")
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
                self.d.cond.wait_for(lambda: self.d.over or len(self.d.got) > self.seen, 0.5)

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
        """The last line says why, and then the answer is over."""
        e = self.wait(lambda x: "end" in x, timeout)
        deadline = time.monotonic() + 5
        while not self.last and not self.d.over and time.monotonic() < deadline:
            time.sleep(0.01)
            self.take()
        if not self.last or self.recs[-1] is not e or self.at != self.seen or e["end"] != why:
            raise Failure(f"ends by {why!r}, and then nothing: {self.recs[-3:]} {self.last}")
        self.d.close()

    def close(self):
        self.d.close()
