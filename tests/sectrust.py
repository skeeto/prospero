#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Which https servers are trusted (src/http_httplib.cpp), and many
requests of them at once.

On macOS the system (Security.framework) decides whether to trust a
server's chain, and the host name check stands; elsewhere mbedTLS
decides. With certificates that openssl makes here, in a temporary
directory, and that are never installed anywhere (no keychain, no trust
setting), through prospero_edgetest (src/main_edgetest.cpp):

- on macOS, the evaluation alone: a chain is trusted when its root is an
  anchor, which a test-only call puts in place of the system's anchors,
  and not otherwise: without it (the system's own, which know nothing of
  it), under another root, with its intermediate missing, or for another
  name;
- the same through TLS handshakes with servers here, by name and by
  address.

And what the libraries under the edge once got wrong over TLS:

- many requests at once, each on a thread of its own, as the harness
  makes them, all get their response;
- a response that comes before the whole request is out is read;
- one that says no length ends as the server closes, but not as it just
  hangs up, nor does one that is shorter than it says;
- a head without a body, for a HEAD or with a 204, is reported once;
- a request goes out once, even if the server hangs up on it;
- a server that falls silent is waited for as long as the read timeout
  says, and a cancel ends the wait wherever it lands, while connecting
  too, and on the right connection where a host has two addresses.

With --net, real servers too: good ones answer (api.anthropic.com's
401 needs no key), and badssl.com's bad chains fail, saying why.

  uv run tests/sectrust.py --edgetest build/prospero_edgetest [--net]
"""

import argparse
import base64
import concurrent.futures
import contextlib
import http.server
import os
import random
import select
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

MAC = sys.platform == "darwin"

CONFIG = """\
[req]
distinguished_name = dn
prompt = no
[dn]
CN = unused
[root]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[inter]
basicConstraints = critical, CA:TRUE, pathlen:0
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
[leaf]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = serverAuth
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = @names
[unfit]
basicConstraints = critical, CA:FALSE
keyUsage = critical, keyAgreement
extendedKeyUsage = serverAuth
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = @names
[names]
"""


class Failure(Exception):
    pass


class Certs:
    """A root, an intermediate under it, and leaves under that, made by
    openssl in dir; another root stands for a stranger."""

    def __init__(self, dir):
        self.dir = dir
        self.openssl = shutil.which("openssl")
        if not self.openssl:
            raise Failure("no openssl to make certificates with")
        self.tag = f"{random.randrange(1 << 32):08x}"
        self.root = self.ca("root", None)
        self.other = self.ca("other", None)
        self.inter = self.ca("inter", "root")

    def path(self, name):
        return os.path.join(self.dir, name)

    def run(self, *args):
        r = subprocess.run([self.openssl, *args], capture_output=True, text=True)
        if r.returncode:
            raise Failure(f"openssl {args[0]}: {r.stderr.strip()[:400]}")

    def key(self, name):
        self.run("ecparam", "-name", "prime256v1", "-genkey", "-noout",
                 "-out", self.path(f"{name}.key"))

    def config(self, names=()):
        alt = "".join(f"{'IP' if n[0].isdigit() else 'DNS'}.{i} = {n}\n"
                      for i, n in enumerate(names, 1))
        path = self.path("openssl.cnf")
        with open(path, "w") as f:
            f.write(CONFIG + (alt or "DNS.1 = unused.invalid\n"))
        return path

    def sign(self, name, issuer, ext, names=()):
        """A certificate for name's key, issued by issuer, valid 30 days."""
        cnf = self.config(names)
        subj = f"/CN=Prospero test {name} {self.tag}"
        csr = self.path(f"{name}.csr")
        self.run("req", "-new", "-key", self.path(f"{name}.key"), "-subj", subj,
                 "-config", cnf, "-out", csr)
        serial = str(random.randrange(1, 1 << 62))
        self.run("x509", "-req", "-in", csr, "-CA", self.path(f"{issuer}.pem"),
                 "-CAkey", self.path(f"{issuer}.key"), "-set_serial", serial,
                 "-days", "30", "-sha256", "-extfile", cnf, "-extensions", ext,
                 "-out", self.path(f"{name}.pem"))

    def ca(self, name, issuer):
        self.key(name)
        if issuer:
            self.sign(name, issuer, "inter")
        else:
            subj = f"/CN=Prospero test {name} {self.tag}"
            self.run("req", "-new", "-x509", "-key", self.path(f"{name}.key"),
                     "-subj", subj, "-days", "30", "-sha256", "-config", self.config(),
                     "-extensions", "root", "-out", self.path(f"{name}.pem"))
        return self.path(f"{name}.pem")

    def leaf(self, name, names, ext="leaf"):
        """A leaf for names under the intermediate: its key, and its chain
        as a server sends it (leaf, intermediate) and without the latter."""
        self.key(name)
        self.sign(name, "inter", ext, names)
        chain = self.path(f"{name}-chain.pem")
        with open(chain, "w") as f:
            for p in (self.path(f"{name}.pem"), self.inter):
                with open(p) as g:
                    f.write(g.read())
        return self.path(f"{name}.key"), chain, self.path(f"{name}.pem")

    def forged(self, name, names, good):
        """An impostor's leaf for names, self-signed with a key of its own,
        and three chains of it ahead of a good chain for the same names:
        the leaf as made (DER, which the system reads), with a length in
        BER on its outer SEQUENCE, and with one on its TBSCertificate,
        signed again. mbedTLS reads both BER forms, and the system
        neither. Returns the key and the three chains' paths."""
        self.key(name)
        subj = f"/CN=Prospero test {name} {self.tag}"
        self.run("req", "-new", "-x509", "-key", self.path(f"{name}.key"), "-subj", subj,
                 "-days", "30", "-sha256", "-config", self.config(names),
                 "-extensions", "leaf", "-outform", "DER", "-out", self.path(f"{name}.der"))
        with open(self.path(f"{name}.der"), "rb") as f:
            der = f.read()
        with open(good) as f:
            rest = f.read()
        tag, beg, end = tlv(der, 0)
        outer = bytes([tag]) + berlen(end - beg) + der[beg:end]
        ttag, tbeg, tend = tlv(der, beg)
        tbs = bytes([ttag]) + berlen(tend - tbeg) + der[tbeg:tend]
        _, _, aend = tlv(der, tend)
        unsigned = self.path(f"{name}.tbs")
        with open(unsigned, "wb") as f:
            f.write(tbs)
        sig = subprocess.run([self.openssl, "dgst", "-sha256", "-sign",
                              self.path(f"{name}.key"), unsigned],
                             capture_output=True, check=True).stdout
        bits = b"\x03" + derlen(len(sig) + 1) + b"\0" + sig
        body = tbs + der[tend:aend] + bits
        resigned = b"\x30" + derlen(len(body)) + body
        chains = []
        for kind, cert in (("der", der), ("outer", outer), ("tbs", resigned)):
            path = self.path(f"{name}-{kind}-chain.pem")
            with open(path, "w") as f:
                f.write(pem(cert) + rest)
            chains.append(path)
        return self.path(f"{name}.key"), chains


def tlv(d, i):
    """A DER element at i: its tag, and where its contents begin and end."""
    tag, n = d[i], d[i+1]
    i += 2
    if n & 0x80:
        size = int.from_bytes(d[i:i + (n & 0x7f)], "big")
        i += n & 0x7f
    else:
        size = n
    return tag, i, i + size


def derlen(n):
    if n < 0x80:
        return bytes([n])
    b = n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([0x80 | len(b)]) + b


def berlen(n):
    """A length in four bytes, whatever it is: BER, never DER."""
    return b"\x84" + n.to_bytes(4, "big")


def pem(der):
    b = base64.b64encode(der).decode()
    lines = "".join(b[i:i+64] + "\n" for i in range(0, len(b), 64))
    return f"-----BEGIN CERTIFICATE-----\n{lines}-----END CERTIFICATE-----\n"


class Quiet(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        """Most bodies here say no length, so they end as the connection
        does, after a silence of as many seconds as follow a "?"."""
        path, _, silence = self.path.partition("?")
        if path == "/mute":
            self.hold()
        elif path == "/none":
            self.send_response(204)
            self.end_headers()
        elif path in ("/closed", "/gone", "/short", "/more", "/held"):
            self.send_response(200)
            if path == "/short":
                self.send_header("Content-Length", "100")
            self.end_headers()
            self.wfile.write(b"to the end")
            if path == "/held":
                self.hold()
                return
            time.sleep(float(silence or 0))
            if path == "/more":
                self.wfile.write(b", and on")
            if path == "/gone":
                socket.socket.shutdown(self.connection, socket.SHUT_RDWR)
            else:
                self.connection.unwrap()  # tells so first, as TLS has it
        else:
            self.send_response(200)
            self.send_header("Content-Length", "2")
            self.end_headers()
            self.wfile.write(b"ok")

    def hold(self):
        """Not a word more, until the client is gone (or a minute on)."""
        self.connection.settimeout(60)
        with contextlib.suppress(OSError):
            self.connection.recv(1)

    def do_HEAD(self):
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()

    def do_POST(self):
        """Refused at once, by the head alone, as proxies do."""
        self.send_response(413)
        self.send_header("Content-Length", "7")
        self.end_headers()
        self.wfile.write(b"too big")
        left = int(self.headers["Content-Length"])
        while left > 0 and (got := self.rfile.read(min(left, 1 << 16))):
            left -= len(got)

    def log_message(self, *args):
        pass


class Server(http.server.ThreadingHTTPServer):
    request_queue_size = 128  # for many at once


def serve(key, chain, listener=None):
    """An https server on a port of 127.0.0.1, or on this listener, with
    this chain, which shakes hands on each connection's own thread."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(chain, key)
    srv = Server(("127.0.0.1", 0), Quiet, bind_and_activate=not listener)
    if listener:
        srv.socket.close()
        srv.socket = listener
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True, do_handshake_on_connect=False)
    srv.handle_error = lambda *args: None  # handshakes that clients refuse
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def hasty(key, chain):
    """A server that hangs up after the handshake, but reads on, and the
    list of its connections. Its listener is to be closed after."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(chain, key)
    listener = socket.create_server(("127.0.0.1", 0))
    conns = []

    def serve(sock):
        with contextlib.suppress(OSError), ctx.wrap_socket(sock, server_side=True) as s:
            conns.append(s)
            s.settimeout(10)
            socket.socket.shutdown(s, socket.SHUT_WR)
            while socket.socket.recv(s, 1 << 16):
                pass

    def run():
        with contextlib.suppress(OSError):
            while True:
                threading.Thread(target=serve, args=(listener.accept()[0],),
                                 daemon=True).start()

    threading.Thread(target=run, daemon=True).start()
    return listener, conns


def stuck():
    """An address where a connection is neither made nor refused, and what
    to close after: macOS drops what comes for a loopback address that it
    doesn't have, and Linux, which has them all, what comes for a listener
    whose queue is full."""
    if MAC:
        return ("127.9.9.9", 9), []
    socks = [socket.create_server(("127.0.0.1", 0), backlog=1)]
    addr = socks[0].getsockname()
    for _ in range(64):
        s = socket.socket()
        socks.append(s)
        s.setblocking(False)
        s.connect_ex(addr)
        if not select.select([], [s], [], 0.3)[1]:
            return addr, socks
    raise Failure("a listener's queue doesn't fill")


def raced(key, chain):
    """A server on the first of localhost's two addresses, and a socket
    that keeps its port on the second, where connections are refused. A
    client tries the second too when the first is slow to answer (RFC
    8305), and prospero_edgetest always does, so the connection it goes on
    with isn't the last one it began. None if localhost has one address."""
    found = socket.getaddrinfo("localhost", None, type=socket.SOCK_STREAM)
    addrs = list(dict.fromkeys((a[0], a[4][0]) for a in found))
    if len(addrs) < 2:
        return None
    (family, addr), (family2, addr2) = addrs[:2]
    for _ in range(10):
        listener = socket.create_server((addr, 0), family=family)
        second = socket.socket(family2)
        try:
            second.bind((addr2, listener.getsockname()[1]))
            return serve(key, chain, listener), second
        except OSError:  # taken there
            listener.close()
            second.close()
    raise Failure("no port is free on both of localhost's addresses")


class T:
    def __init__(self, edgetest):
        self.edgetest = edgetest
        self.failed = 0
        self.checks = 0

    def edge(self, *args, within=120):
        try:
            r = subprocess.run([self.edgetest, *args], capture_output=True, text=True,
                               timeout=within)
        except subprocess.TimeoutExpired:
            return f"still running after {within} s"
        if r.returncode not in (0, 1):
            raise Failure(f"prospero_edgetest {' '.join(args)}: "
                          f"exit {r.returncode}: {r.stderr.strip()}")
        return r.stdout.strip()

    def expect(self, what, out, ok, says=()):
        """out begins as success does (ok) or not, and says each of says."""
        self.checks += 1
        good = out.startswith(("trusted", "status")) == ok and \
            all(s in out for s in says)
        if not good:
            self.failed += 1
        print(f"{'ok' if good else 'FAIL':4} {what}: {out}", flush=True)


def alone(t, root, other, chain, leaf, forged):
    """The system's evaluation, without a server."""
    t.expect("anchored root", t.edge("trust", "prospero.test", chain, root), True)
    t.expect("the system's anchors", t.edge("trust", "prospero.test", chain), False,
             ["not trusted"])
    t.expect("another root", t.edge("trust", "prospero.test", chain, other), False)
    t.expect("no intermediate", t.edge("trust", "prospero.test", leaf, root), False)
    t.expect("another name", t.edge("trust", "other.test", chain, root), False)
    t.expect("an address", t.edge("trust", "127.0.0.1", chain, root), True)

    # An impostor's leaf ahead of the good chain, for the same names: as
    # made, the system refuses it; in BER, which the system cannot read,
    # it must not be passed over for the good chain behind it
    fder, fouter, ftbs = forged
    t.expect("an impostor's leaf", t.edge("trust", "prospero.test", fder, root), False,
             ["not trusted"])
    t.expect("an impostor's leaf in BER", t.edge("trust", "prospero.test", fouter, root),
             False, ["could not be read"])
    t.expect("an impostor's leaf, its TBSCertificate in BER",
             t.edge("trust", "prospero.test", ftbs, root), False, ["could not be read"])


def silent(t, root, url, key, chain):
    """Servers that fall silent, all at once, as each takes a while."""
    deaf = socket.create_server(("127.0.0.1", 0))  # connects, and that's all
    (saddr, sport), socks = stuck()
    race = raced(key, chain)
    cases = [
        ("a silence shorter than the read timeout",
         ("wait", "10000", url + "more?1.5"), True, ["200, 18 bytes"]),
        ("a silence longer than the read timeout",
         ("wait", "1000", url + "held"), False, ["timeout"]),
        ("no response within the read timeout",
         ("wait", "1000", url + "mute"), False, ["timeout"]),
        ("a response that ends as the server closes, after a silence",
         ("wait", "0", url + "closed?1.5"), True, ["200, 10 bytes"]),
        ("a response as the server hangs up, after a silence",
         ("wait", "0", url + "gone?1.5"), False, ["Failed to read"]),
        ("a cancel in a silence",
         ("cancel", "1500", url + "held"), False, ["cancelled at status 200, 10 bytes"]),
        ("a cancel before the response",
         ("cancel", "1500", url + "mute"), False, ["cancelled at status 0"]),
        ("a cancel during the handshake",
         ("cancel", "1500", f"https://127.0.0.1:{deaf.getsockname()[1]}/"),
         False, ["cancelled at status 0"]),
        ("a cancel while connecting",
         ("cancel", "1500", f"https://{saddr}:{sport}/"), False, ["cancelled at status 0"]),
    ]
    what = "a cancel after the first of two addresses won"
    if race:
        rurl = f"https://localhost:{race[0].socket.getsockname()[1]}/held"
        cases.append((what, ("cancel", "1500", rurl), False,
                      ["cancelled at status 200, 10 bytes"]))
    else:
        print(f"skip {what}: localhost has one address here")
    try:
        with concurrent.futures.ThreadPoolExecutor(len(cases)) as pool:
            runs = [pool.submit(t.edge, *args, root, within=30) for _, args, _, _ in cases]
            for (what, _, ok, says), run in zip(cases, runs):
                t.expect(what, run.result(), ok, says)
    finally:
        for s in [deaf, *socks]:
            s.close()
        if race:
            race[0].shutdown()
            race[1].close()


def local(t, dir):
    c = Certs(dir)
    key, chain, leaf = c.leaf("leaf", ["prospero.test", "localhost", "127.0.0.1"])
    wkey, wchain, _ = c.leaf("wrong", ["elsewhere.test"])
    ukey, uchain, _ = c.leaf("unfit", ["localhost"], "unfit")
    fkey, forged = c.forged("forged", ["prospero.test", "localhost"], chain)
    fder, _, ftbs = forged
    root, other = c.root, c.other
    if MAC:
        alone(t, root, other, chain, leaf, forged)

    # Through handshakes, by name and by address
    srv = serve(key, chain)
    wsrv = serve(wkey, wchain)
    fsrv = serve(fkey, ftbs)
    dsrv = serve(fkey, fder)
    usrv = serve(ukey, uchain)
    try:
        port = srv.server_address[1]
        url = f"https://localhost:{port}/x"
        t.expect("handshake, anchored root", t.edge("get", url, root), True, ["200"])
        t.expect("handshake, address", t.edge("get", f"https://127.0.0.1:{port}/", root),
                 True, ["200"])
        t.expect("handshake, the system's anchors", t.edge("get", url), False,
                 ["certificate is not trusted"])
        t.expect("handshake, another root", t.edge("get", url, other), False,
                 ["not trusted"])
        # mbedTLS makes TLS 1.3's keys in a store that all threads share:
        # not locked (cmake/FetchNet.cmake), it is soon corrupt. By address,
        # as "localhost" is tried as ::1 first, where nothing listens and a
        # client that is given the same port connects to itself
        aurl = f"https://127.0.0.1:{port}/"
        t.expect("many requests at once", t.edge("many", "32", "50", aurl, root), True,
                 ["200, 1600 times"])
        t.expect("a response before the request is out",
                 t.edge("post", str(16 << 20), aurl, root), True, ["413"])
        t.expect("a response that ends as the server closes",
                 t.edge("get", aurl + "closed", root), True, ["200"])
        t.expect("a response as the server hangs up", t.edge("get", aurl + "gone", root),
                 False, ["Failed to read"])
        t.expect("a response shorter than it says", t.edge("get", aurl + "short", root),
                 False, ["Failed to read"])
        t.expect("a response to a HEAD", t.edge("head", aurl, root), True, ["200"])
        t.expect("a response without a body", t.edge("get", aurl + "none", root), True,
                 ["204"])
        listener, conns = hasty(key, chain)
        hurl = f"https://127.0.0.1:{listener.getsockname()[1]}/"
        out = t.edge("post", str(2 << 20), hurl, root)
        t.expect("a request that the server hangs up on",
                 f"{out}, over {len(conns)} connection(s)", False,
                 ["hung up", "over 1 connection"])
        listener.close()
        silent(t, root, aurl, key, chain)
        wurl = f"https://localhost:{wsrv.server_address[1]}/"
        t.expect("handshake, another name", t.edge("get", wurl, root), False,
                 ["not for localhost" if MAC else "does not match"])
        # The impostor holds its own key alone, and sends the good chain
        # after its leaf
        furl = f"https://localhost:{fsrv.server_address[1]}/"
        t.expect("handshake, an impostor's leaf in BER", t.edge("get", furl, root), False,
                 ["could not be read" if MAC else "not trusted"])
        durl = f"https://localhost:{dsrv.server_address[1]}/"
        t.expect("handshake, an impostor's leaf", t.edge("get", durl, root), False,
                 ["not trusted"])
        uurl = f"https://localhost:{usrv.server_address[1]}/"
        t.expect("handshake, a key that may not sign", t.edge("get", uurl, root), False)
    finally:
        srv.shutdown()
        wsrv.shutdown()
        fsrv.shutdown()
        dsrv.shutdown()
        usrv.shutdown()


NET = [
    ("https://api.anthropic.com/v1/models", True, ["401"]),
    ("https://example.com/", True, ["200"]),
    ("https://badssl.com/", True, ["200"]),
    ("https://expired.badssl.com/", False, ["expired"]),
    ("https://self-signed.badssl.com/", False, ["not trusted"]),
    ("https://wrong.host.badssl.com/", False,
     ["not for wrong.host.badssl.com" if MAC else "does not match"]),
    ("https://untrusted-root.badssl.com/", False, ["not trusted"]),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--edgetest", required=True, help="prospero_edgetest")
    ap.add_argument("--net", action="store_true", help="real servers too")
    args = ap.parse_args()

    t = T(os.path.abspath(args.edgetest))
    dir = tempfile.mkdtemp(prefix="prospero-sectrust-")
    try:
        local(t, dir)
        if args.net:
            for url, ok, says in NET:
                t.expect(url, t.edge("get", url), ok, says)
    except Failure as e:
        print(f"FAIL {e}")
        return 1
    finally:
        shutil.rmtree(dir, ignore_errors=True)
    print(f"{t.checks - t.failed}/{t.checks} trust checks passed")
    return 1 if t.failed else 0


if __name__ == "__main__":
    sys.exit(main())
