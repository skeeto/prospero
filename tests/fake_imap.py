"""A small IMAP server for the mail example, as scenarios.py plays it: one
account, one inbox, with STARTTLS, AUTHENTICATE PLAIN and IDLE. It keeps a
log of all it was sent and of how, so that a test can say what never came,
and may misbehave (modes):

    strip      no STARTTLS: refused, as by someone in between
    slip       a line more in the clear after STARTTLS's OK
    preauth    says that nobody need log in
    noidle     no IDLE
    sasl       refuses the login whatever it is
    nouidnext  doesn't say which UID comes next, as a server needn't

By hand, each line on stdin a new message with that subject:

    $ uv run tests/fake_imap.py [--port N] [--cert FILE] [MODE ...]
"""

import argparse
import base64
import email
import socket
import ssl
import sys
import threading
import time

USER, PASSWORD = "me@test.example", 'pass "word" 7f3a'


def quoted(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"' if s is not None else "NIL"


def structure(m):
    """A message's BODYSTRUCTURE, with its extension data."""
    how = m.get_content_disposition()
    where = f'({quoted(how)} NIL)' if how else "NIL"
    if m.is_multipart():
        return ("(" + "".join(map(structure, m.get_payload())) +
                f' {quoted(m.get_content_subtype())} NIL {where} NIL NIL)')
    params = " ".join(f"{quoted(k)} {quoted(v)}" for k, v in m.get_params()[1:]) \
        if m.get_params() else ""
    body = raw(m).partition(b"\r\n\r\n")[2]
    text = m.get_content_maintype() == "text"
    return (f"({quoted(m.get_content_maintype())} {quoted(m.get_content_subtype())} "
            f"{'(' + params + ')' if params else 'NIL'} NIL NIL "
            f"{quoted(m.get('Content-Transfer-Encoding', '7BIT'))} {len(body)}"
            f"{f' {body.count(10)}' if text else ''} NIL {where} NIL NIL)")


def raw(m):
    return m.as_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def section(data, number):
    """The body of the part called number, 1.2 say."""
    m = email.message_from_bytes(data)
    for i in number.split("."):
        if m.is_multipart():
            m = m.get_payload()[int(i)-1]
    return raw(m).partition(b"\r\n\r\n")[2]


def message(subject="Hello", sender="Ann <ann@test.example>", text="Hi.\r\n",
            date="Tue, 29 Dec 2026 10:00:00 -0500", extra=""):
    def b(s):
        return s if isinstance(s, bytes) else s.encode()
    return (b"Received: from x\r\nFrom: " + b(sender) +
            b"\r\nTo: me@test.example\r\nSubject: " + b(subject) +
            b"\r\nDate: " + b(date) + b"\r\n" + b(extra) + b"\r\n" + b(text))


class FakeImap:
    def __init__(self, addr="127.0.0.1", port=0, cert=None, tls=False, modes=()):
        self.addr, self.port = addr, port
        self.tls = tls
        self.modes = set(modes)
        self.ctx = None
        if cert:
            self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.ctx.load_cert_chain(cert)
        self.cond = threading.Condition()
        self.mails = []       # (uid, bytes)
        self.next = 101
        self.validity = 7
        self.password = PASSWORD
        self.log = []         # (whether by TLS, a line), of all connections
        self.logins = 0
        self.errors = []      # handshakes that failed
        self.answers = {}     # a command's name: what gives the bytes sent for it,
                              # called with the tag and the arguments
        self.greeting = b"* OK test ready\r\n"
        self.conns = []
        self.live = 0         # connections open now
        self.sock = None
        self.start()

    def start(self):
        """Listen, at the port it had if it had one."""
        s = socket.socket()
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind((self.addr, self.port))
        s.listen(16)
        self.port = s.getsockname()[1]
        self.sock = s
        threading.Thread(target=self.accept, args=(s,), daemon=True).start()

    def accept(self, s):
        while True:
            try:
                c, _ = s.accept()
            except OSError:
                return
            with self.cond:
                self.conns.append(c)
                self.live += 1
            threading.Thread(target=self.run, args=(c,), daemon=True).start()

    def drop(self):
        """Every connection cut, without a word."""
        with self.cond:
            conns, self.conns = self.conns, []
        for c in conns:
            try:
                c.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def stop(self):
        try:
            self.sock.shutdown(socket.SHUT_RDWR)  # wakes accept on Linux
        except OSError:
            pass
        self.sock.close()
        self.drop()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.stop()

    def deliver(self, *raws, uids=None, **kw):
        """New messages, or one of message's; the UID of the last."""
        with self.cond:
            for i, data in enumerate(raws or [message(**kw)]):
                self.next = uids[i] if uids else self.next
                self.mails.append((self.next, data))
                self.next += 1
            self.cond.notify_all()
            return self.next - 1

    def said(self, word):
        """The lines sent to it that have the word, in any case."""
        with self.cond:
            return [x for _, x in self.log if word.lower() in x.lower()]

    def run(self, s):
        conn = Conn(self, s)
        try:
            conn.serve()
        except (OSError, ValueError) as e:
            if isinstance(e, ssl.SSLError):
                self.errors.append(str(e))
        finally:
            conn.s.close()
            with self.cond:
                self.live -= 1


class Conn:
    def __init__(self, srv, s):
        self.srv, self.s = srv, s
        self.tls = False
        self.buf = b""
        self.lock = threading.Lock()
        self.count = 0  # messages the client was told of

    def shake(self):
        self.s = self.srv.ctx.wrap_socket(self.s, server_side=True)
        with self.srv.cond:
            self.srv.conns.append(self.s)
        self.tls = True

    def say(self, data):
        with self.lock:
            self.s.sendall(data if isinstance(data, bytes) else data.encode())

    def line(self, timeout=None):
        """The next line, or None once timeout seconds passed."""
        while b"\n" not in self.buf:
            self.s.settimeout(timeout)
            try:
                got = self.s.recv(4096)
            except TimeoutError:
                return None
            finally:
                self.s.settimeout(None)
            if not got:
                raise EOFError("closed") if self.buf else OSError("closed")
            self.buf += got
        line, _, self.buf = self.buf.partition(b"\n")
        line = line.decode(errors="replace").rstrip("\r")
        with self.srv.cond:
            self.srv.log.append((self.tls, line))
        return line

    def news(self):
        """What came or went since the client was told."""
        with self.srv.cond:
            n = len(self.srv.mails)
        if n > self.count:
            self.say(f"* {n} EXISTS\r\n* {n} RECENT\r\n")
        for i in range(self.count, n, -1):
            self.say(f"* {i} EXPUNGE\r\n")
        self.count = n

    def serve(self):
        srv = self.srv
        if srv.tls:
            self.shake()
        self.say(b"* PREAUTH as you like\r\n" if "preauth" in srv.modes else srv.greeting)
        while True:
            line = self.line()
            tag, _, rest = line.partition(" ")
            name, _, arg = rest.partition(" ")
            name = name.upper()
            if name in srv.answers:
                got = srv.answers[name](tag, arg)
                if got is not None:
                    self.say(got)
                    continue
            do = getattr(self, "do_" + name.lower(), None)
            if do:
                do(tag, arg)
            else:
                self.say(f"{tag} BAD not known here\r\n")

    def do_starttls(self, tag, arg):
        if self.tls or not self.srv.ctx or "strip" in self.srv.modes:
            self.say(f"{tag} BAD no TLS here, log in as you are\r\n")
            return
        more = "* 99 EXISTS\r\n" if "slip" in self.srv.modes else ""
        self.say(f"{tag} OK begin now\r\n{more}")
        self.shake()

    def do_authenticate(self, tag, arg):
        if arg.upper() != "PLAIN":
            self.say(f"{tag} NO only PLAIN\r\n")
            return
        self.say("+ \r\n")
        want = f"\0{USER}\0{self.srv.password}".encode()
        ok = base64.b64decode(self.line()) == want and "sasl" not in self.srv.modes
        self.srv.logins += ok
        self.say(f"{tag} {'OK in' if ok else 'NO [AUTHENTICATIONFAILED] who are you?'}\r\n")

    def do_examine(self, tag, arg):
        with self.srv.cond:
            self.count = len(self.srv.mails)
            nxt, validity = self.srv.next, self.srv.validity
        nxt = "" if "nouidnext" in self.srv.modes else f"* OK [UIDNEXT {nxt}] ok {{12}}\r\n"
        self.say(f"* FLAGS (\\Seen)\r\n* {self.count} EXISTS\r\n* 0 RECENT\r\n"
                 f"* OK [UIDVALIDITY {validity}] ok\r\n{nxt}"
                 f"{tag} OK [READ-ONLY] examined\r\n")

    def do_noop(self, tag, arg):
        self.news()
        self.say(f"{tag} OK done\r\n")

    def do_uid(self, tag, arg):
        verb, uids, items = arg.split(" ", 2)
        self.fetch(tag, items, lambda n, uid: uid == int(uids), seen=True)

    def do_fetch(self, tag, arg):
        seqs, items = arg.split(" ", 1)
        first = self.count if seqs == "*" else int(seqs.partition(":")[0])
        self.fetch(tag, items, lambda n, uid: n >= first)

    def fetch(self, tag, items, wanted, seen=False):
        """The UID last, as a server may have it, and flags that nobody
        asked for before, and with seen after it too, as when the user
        opens the message meanwhile."""
        with self.srv.cond:
            mails = list(self.srv.mails)[:self.count]
        for n, (uid, data) in enumerate(mails, 1):
            if not wanted(n, uid):
                continue
            out = f"* {n} FETCH (FLAGS (\\Seen))\r\n* {n} FETCH (".encode()
            if "BODYSTRUCTURE" in items:
                tree = structure(email.message_from_bytes(data))
                out += b"BODYSTRUCTURE " + tree.encode() + b" "
            if "BODY.PEEK[" in items:
                what = items[items.index("BODY.PEEK[")+10:].partition("]")[0]
                most = int(items.rpartition("<0.")[2].partition(">")[0])
                if what.startswith("HEADER.FIELDS ("):
                    got = self.fields(data, what[15:-1].lower().encode().split())
                else:
                    got = section(data, what)
                got = got[:most]
                out += f"BODY[{what}]<0> {{{len(got)}}}\r\n".encode() + got
            out += f" UID {uid})\r\n".encode()
            if seen:
                out += f"* {n} FETCH (UID {uid} FLAGS (\\Seen))\r\n".encode()
            self.say(out)
        self.news()  # as others come meanwhile
        self.say(f"{tag} OK fetched\r\n")

    @staticmethod
    def fields(data, names):
        out, on = b"", False
        for line in data.partition(b"\r\n\r\n")[0].split(b"\r\n"):
            on = on if line[:1] in (b" ", b"\t") else line.partition(b":")[0].lower() in names
            out += line + b"\r\n" if on else b""
        return out + b"\r\n"

    def do_idle(self, tag, arg):
        if "noidle" in self.srv.modes:
            self.say(f"{tag} BAD not known here\r\n")
            return
        self.say("+ idling\r\n")
        while True:
            self.news()
            line = self.line(0.02)
            if line is not None:
                self.say(f"{tag} {'OK' if line.upper() == 'DONE' else 'BAD'} idled\r\n")
                return


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--addr", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--cert", help="a certificate and its key, for STARTTLS and --tls")
    ap.add_argument("--tls", action="store_true", help="from the start")
    ap.add_argument("modes", nargs="*")
    a = ap.parse_args()
    srv = FakeImap(a.addr, a.port, a.cert, a.tls, a.modes)
    print(f"{srv.addr}:{srv.port}, user {USER}, password {PASSWORD}", flush=True)
    for line in sys.stdin:
        print("UID", srv.deliver(subject=line.strip()), flush=True)
    while True:
        time.sleep(60)


if __name__ == "__main__":
    main()
