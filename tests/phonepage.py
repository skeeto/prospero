#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""The page for phones, in a real browser: Chrome, without a window.

  uv run tests/phonepage.py --prospero BIN [--page ZIP] [--chrome PATH]
                            [--shots DIR] [NAME...]

Each case has a headless Prospero of its own, with the tests' model
(fake_provider.py's sc_page), a proxy in front of it that can fail as a
network does, and a page as large as a phone's, with a finger, which it
pairs as a user does. BIN has the page inside (PROSPERO_PHONE), or it is
ZIP. Chrome is spoken to over a pipe, by its DevTools protocol.

An error or a warning on the page's console fails a case, too, unless
the case brings it about, and so does whatever the page's content policy
forbids. With --shots, each case leaves a picture of its end in DIR. Without a Chrome nothing runs, with
exit code 77, and without a page it fails.
"""

import argparse
import base64
import concurrent.futures
import gzip
import json
import os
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
import zipfile
import zlib

import fake_phone
import fake_provider
import scenarios

Failure = scenarios.Failure
WIDE, HIGH = 390, 800
CHROMES = ("/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
           "/Applications/Chromium.app/Contents/MacOS/Chromium",
           "google-chrome", "chromium", "chromium-browser", "chrome")

# Its DevTools pipe is what it has as 3 and 4
START = """import fcntl, os, sys
a, b = (fcntl.fcntl(int(x), fcntl.F_DUPFD, 10) for x in sys.argv[1:3])
os.dup2(a, 3)
os.dup2(b, 4)
os.execv(sys.argv[3], sys.argv[3:])
"""

# What a picture of the page has where the messages are: how many colors,
# the part of it that isn't the commonest, in all and in each quarter, and
# where the color rgb is, a box in the page's pixels
LOOK = """(async (data, [r, g, b]) => {
  const all = await createImageBitmap(new Blob([Uint8Array.from(atob(data), c => c.charCodeAt(0))]));
  const at = document.querySelector('#stage').getBoundingClientRect(), k = all.width/innerWidth;
  const w = Math.floor(at.width*k), h = Math.floor(at.height*k);
  const d = new Canvas(w, h).getContext('2d');
  d.drawImage(all, -at.left*k, -at.top*k);
  const data32 = new Uint32Array(d.getImageData(0, 0, w, h).data.buffer);
  const n = new Map();
  let x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (let y = 0, i = 0; y < h; y++) {
    for (let x = 0; x < w; x++, i++) {
      const v = data32[i];
      n.set(v, (n.get(v) || 0) + 1);
      if (Math.abs((v & 255) - r) + Math.abs((v >> 8 & 255) - g) + Math.abs((v >> 16 & 255) - b) < 6) {
        x0 = Math.min(x0, x); y0 = Math.min(y0, y);
        x1 = Math.max(x1, x); y1 = Math.max(y1, y);
      }
    }
  }
  const back = [...n].reduce((a, b) => b[1] > a[1] ? b : a)[0];
  const quarters = [0, 0, 0, 0];
  for (let i = 0; i < w*h; i++) {
    if (data32[i] !== back) quarters[(i%w >= w/2 ? 1 : 0) + (i >= w*(h >> 1) ? 2 : 0)] += 4/(w*h);
  }
  return {colors: n.size, quarters,
          box: x1 < 0 ? null : {x: at.left + x0/k, y: at.top + y0/k, w: (x1-x0+1)/k, h: (y1-y0+1)/k}};
})"""

# A keyboard that only the visual viewport tells of. Safari's innerHeight
# goes along with that for a moment, as it comes.
KEYBOARD = """
const seenhere = Object.assign(new EventTarget(), {height: innerHeight, offsetTop: 0, scale: 1});
Object.defineProperty(window, 'visualViewport', {value: seenhere});
window.keyboard = high => {
  const whole = Object.getOwnPropertyDescriptor(window, 'innerHeight');
  seenhere.height = document.documentElement.clientHeight - high;
  Object.defineProperty(window, 'innerHeight', {value: seenhere.height, configurable: true});
  for (const what of ['resize', 'scroll']) seenhere.dispatchEvent(new Event(what));
  Object.defineProperty(window, 'innerHeight', whole);
};
"""

# An iPhone's browser, as far as the page asks
IPHONE = """
Object.defineProperty(navigator, 'userAgent', {value: 'Mozilla/5.0 (iPhone; CPU iPhone OS 26_1 like Mac OS X)'});
Object.defineProperty(navigator, 'maxTouchPoints', {value: 5});
"""

ALLOW = (49, 111, 185)   # a main button in the messages (phonepage.cpp): the accent, darker
ASK = (235, 180, 80)     # an ask's frame, in the dark theme,
BAD = (250, 132, 132)    # and what failed
PINK = (255, 0, 200)     # the picture's
STRING = (214, 157, 133)  # a string in code
FILES = ("index.html", "page.css", "page.js", "core.js", "prospero.js", "prospero.wasm",
         "prospero.webmanifest", "icon.png")


def png(w, h, rgb):
    """A picture of one color."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = (b"\0" + bytes(rgb)*w)*h
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class Proxy:
    """In front of Prospero, as Tailscale is, and a network that fails. The
    next requests for a target fare as fails[target] has it, one after the
    other: "drop", closed at once, "hang", never answered, "cut", closed
    once it was heard, or a status to be answered with. While it is down,
    all are dropped."""

    def __init__(self, to):
        self.to = to
        self.fails = {}
        self.down = False
        self.lock = threading.Lock()
        self.open = {}  # the browser's connections, and what they asked for
        self.sock = socket.create_server(("127.0.0.1", 0), backlog=64)
        self.port = self.sock.getsockname()[1]
        threading.Thread(target=self.accepts, daemon=True).start()

    def accepts(self):
        while True:
            try:
                c = self.sock.accept()[0]
            except OSError:
                return
            threading.Thread(target=self.serves, args=(c,), daemon=True).start()

    def serves(self, c):
        s = None
        try:
            head = b""
            while b"\r\n\r\n" not in head:
                more = c.recv(1 << 16)
                if not more:
                    return
                head += more
            target = head.split(b" ", 2)[1].decode()
            with self.lock:
                self.open[c] = target
                left = self.fails.get(target)
                how = "drop" if self.down else left.pop(0) if left else None
            if how == "drop":
                return
            if how == "hang":
                while c.recv(1 << 16):
                    pass
                return
            try:
                s = None if how in range(600) else socket.create_connection(("127.0.0.1", self.to))
            except OSError:
                how = 502
            if not s:  # all of it is read, or the answer may be lost
                size = re.search(rb"(?i)\ncontent-length: (\d+)", head)
                left = int(size[1]) - len(head.partition(b"\r\n\r\n")[2]) if size else 0
                while left > 0 and (more := c.recv(1 << 16)):
                    left -= len(more)
                c.sendall(f"HTTP/1.1 {how} No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
                          .encode())
                c.shutdown(socket.SHUT_WR)
                c.recv(1)
                return
            s.sendall(head)
            threading.Thread(target=self.passes, args=(c, s), daemon=True).start()
            while (more := s.recv(1 << 16)) and how != "cut":
                c.sendall(more)
        except OSError:
            pass
        finally:
            with self.lock:
                self.open.pop(c, None)
            for x in (c, s):
                if x:
                    self.ends(x)
                    x.close()

    def passes(self, c, s):
        try:
            while more := c.recv(1 << 16):
                s.sendall(more)
        except OSError:
            pass
        self.ends(s)

    @staticmethod
    def ends(s):
        try:
            s.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass

    def cut(self, target=None, down=False):
        """End the connections there are, or those for a target."""
        with self.lock:
            self.down = down
            for c, t in self.open.items():
                if target in (None, t):
                    self.ends(c)

    def close(self):
        self.sock.close()
        self.cut()


def findchrome(given):
    for path in [given] if given else CHROMES:
        path = shutil.which(path)
        if path:
            return path


class Chrome:
    def __init__(self, path, where):
        a, put = os.pipe()
        self.get, b = os.pipe()
        self.log = os.path.join(where, "chrome.log")
        with open(self.log, "wb") as log:
            self.p = subprocess.Popen(
                [sys.executable, "-c", START, str(a), str(b), path, "--headless=new",
                 "--remote-debugging-pipe", f"--user-data-dir={os.path.join(where, 'chrome')}",
                 "--no-first-run", "--no-default-browser-check", "--use-mock-keychain",
                 "--password-store=basic", "--disable-background-networking",
                 "--disable-component-update", "--disable-extensions", "--disable-sync",
                 "--enable-unsafe-swiftshader", "about:blank"],
                pass_fds=(a, b), stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                start_new_session=True)
        os.close(a)
        os.close(b)
        self.put = open(put, "wb")
        self.cond = threading.Condition()
        self.n = 0
        self.done = {}
        self.events = {}
        self.over = False
        threading.Thread(target=self.reads, daemon=True).start()

    def reads(self):
        rest = b""
        while more := os.read(self.get, 1 << 16):
            *whole, rest = (rest + more).split(b"\0")
            with self.cond:
                for m in map(json.loads, whole):
                    if "id" in m:
                        self.done[m["id"]] = m
                    else:
                        self.events.setdefault(m.get("sessionId"), []).append(m)
                self.cond.notify_all()
        with self.cond:
            self.over = True
            self.cond.notify_all()

    def send(self, method, page=None, **params):
        with self.cond:
            self.n += 1
            m = {"id": self.n, "method": method, "params": params}
            self.put.write(json.dumps(m | ({"sessionId": page} if page else {})).encode() + b"\0")
            self.put.flush()
            return self.n

    def call(self, method, page=None, **params):
        return self.answer(self.send(method, page, **params), method)

    def answer(self, n, method):
        with self.cond:
            if not self.cond.wait_for(lambda: n in self.done or self.over, 60):
                raise Failure(f"Chrome doesn't answer {method}")
            if n not in self.done:
                with open(self.log, errors="replace") as f:
                    raise Failure(f"Chrome went away: {f.read()[-2000:]}")
            m = self.done.pop(n)
        if "error" in m:
            raise Failure(f"{method}: {m['error']['message']}")
        return m["result"]

    def close(self):
        try:
            self.call("Browser.close")
            self.p.wait(10)
        except (Failure, OSError, subprocess.TimeoutExpired):
            pass
        if self.p.poll() is None:  # it, and what it started: a session of its own
            os.killpg(self.p.pid, signal.SIGKILL)
            self.p.wait()


class Page:
    """A tab, with storage of its own, or another beside the tab by."""

    def __init__(self, chrome, before="", by=None):
        self.chrome = chrome
        self.ctx = by.ctx if by else chrome.call("Target.createBrowserContext")["browserContextId"]
        tab = chrome.call("Target.createTarget", url="about:blank", browserContextId=self.ctx,
                          **({} if by else {"width": WIDE, "height": HIGH}))["targetId"]
        self.id = chrome.call("Target.attachToTarget", targetId=tab, flatten=True)["sessionId"]
        for what in ("Runtime", "Log", "Page"):
            self.call(what + ".enable")
        self.turn(WIDE, HIGH)
        self.call("Emulation.setTouchEmulationEnabled", enabled=True, maxTouchPoints=5)
        self.call("Emulation.setEmulatedMedia",
                  features=[{"name": "prefers-color-scheme", "value": "dark"}])
        self.call("Page.addScriptToEvaluateOnNewDocument",
                  source="const Canvas = OffscreenCanvas;" + before)

    def call(self, method, **params):
        return self.chrome.call(method, self.id, **params)

    def turn(self, w, h):
        self.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=2,
                  mobile=True)

    def front(self):
        self.call("Page.bringToFront")

    def close(self):
        # With all others of its browser. Past 16 of them, Chrome lets
        # touches go unanswered.
        self.chrome.call("Target.disposeBrowserContext", browserContextId=self.ctx)

    def go(self, url):
        self.call("Page.navigate", url=url)

    def js(self, code):
        r = self.call("Runtime.evaluate", expression=code, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r:
            e = r["exceptionDetails"]
            raise Failure(f"{code[:200]}: {e.get('exception', {}).get('description', e['text'])}")
        return r["result"].get("value")

    def until(self, code, what, secs=20):
        """Wait until code gives something, which is returned."""
        end = time.monotonic() + secs
        while True:
            try:
                v = self.js(code)
            except Failure as e:  # the page isn't there yet
                v, what = None, f"{what} ({e})" if time.monotonic() > end else what
            if v not in (None, False, 0, ""):  # an element comes as {}
                return v
            if time.monotonic() > end:
                raise Failure(f"never: {what}; the page says {self.js('document.body.innerText')!r}")
            time.sleep(0.05)

    def touch(self, x, y, held=0.05):
        # Up on time, though the page may be slow to hear of the first
        what = "Input.dispatchTouchEvent"
        down = self.chrome.send(what, self.id, type="touchStart", touchPoints=[{"x": x, "y": y}])
        time.sleep(held)
        up = self.chrome.send(what, self.id, type="touchEnd", touchPoints=[])
        self.chrome.answer(down, what)
        self.chrome.answer(up, what)

    def drag(self, x, y, dy, steps=10, rest=0, dx=0):
        """With a rest before the finger lifts, what it moved stays there."""
        self.call("Input.dispatchTouchEvent", type="touchStart", touchPoints=[{"x": x, "y": y}])
        for i in range(1, steps + 1):
            time.sleep(0.016)
            self.call("Input.dispatchTouchEvent", type="touchMove",
                      touchPoints=[{"x": x + dx*i/steps, "y": y + dy*i/steps}])
        time.sleep(rest)
        self.call("Input.dispatchTouchEvent", type="touchEnd", touchPoints=[])

    def tap(self, what, among="button"):
        """Tap an element: by its selector, or by its text."""
        find = (f"document.querySelector({json.dumps(what)})" if what[0] in "#." else
                f"[...document.querySelectorAll({json.dumps(among)})].find(e => "
                f"e.innerText.trim() === {json.dumps(what)} && e.getClientRects().length)")
        # Where it stays: a sheet slides in
        at = self.until(f"""(async () => {{
          const e = {find};
          if (!e || !e.getClientRects().length || e.disabled) return null;
          const at = () => {{ const r = e.getBoundingClientRect(); return [r.x + r.width/2, r.y + r.height/2]; }};
          const a = at();
          await new Promise(done => setTimeout(done, 60));
          const b = at();
          return a[0] === b[0] && a[1] === b[1] && e.contains(document.elementFromPoint(...b)) ? b : null;
        }})()""", f"{what} to tap")
        self.touch(*at)

    def pinch(self, x, y, by):
        # By two fingers, as Chrome on Linux makes nothing of a pinch of its own
        def fingers(what, far):
            self.call("Input.dispatchTouchEvent", type=what, touchPoints=[
                {"x": x - far/2, "y": y - far, "id": 1}, {"x": x + far/2, "y": y + far, "id": 2}])

        far = 40 if by > 1 else 150
        fingers("touchStart", far)
        for i in range(1, 21):
            time.sleep(0.016)
            fingers("touchMove", far*(1 + (by - 1)*i/20))
        self.call("Input.dispatchTouchEvent", type="touchEnd", touchPoints=[])

    def write(self, text):
        self.call("Input.insertText", text=text)

    def look(self, rgb=(0, 0, 0)):
        shot = self.call("Page.captureScreenshot", format="png")["data"]
        return self.js(f"{LOOK}('{shot}', {list(rgb)})")

    def area(self, rgb, what):
        """Where the messages show a color, once it lies still."""
        end = time.monotonic() + 20
        last = None
        while True:
            now = self.look(rgb)["box"]
            if now and now == last:
                return now
            if time.monotonic() > end:
                raise Failure(f"never seen in the messages: {what}")
            last = now
            time.sleep(0.1)

    def shot(self, path):
        with open(path, "wb") as f:
            f.write(base64.b64decode(self.call("Page.captureScreenshot", format="png")["data"]))

    def problems(self):
        """What the console has of errors. Requests that failed are the
        page's own to tell."""
        with self.chrome.cond:
            events = list(self.chrome.events.get(self.id, []))
        out = []
        for e in events:
            p = e["params"]
            if e["method"] == "Runtime.exceptionThrown":
                d = p["exceptionDetails"]
                out.append(d.get("exception", {}).get("description") or d["text"])
            elif (e["method"] == "Runtime.consoleAPICalled" and
                  p["type"] in ("error", "assert", "warning")):
                out.append(" ".join(str(a.get("value", a.get("description"))) for a in p["args"]))
            elif (e["method"] == "Log.entryAdded" and p["entry"]["level"] == "error" and
                  p["entry"]["source"] != "network"):
                out.append(p["entry"]["text"])
        return out


class Rig:
    """A Prospero that phones reach at this computer, and a page."""

    def __init__(self, host, chrome, page, before=""):
        self.t = t = scenarios.T(host, "page", {})
        port = fake_phone.freeport()
        self.px = Proxy(port)
        self.url = f"http://localhost:{self.px.port}"
        host.write(t.config, host.read(t.config) +
                   f"[mobile]\nurl = {self.url}\nport = {port}\n")
        self.env = {"PROSPERO_TEST_PHONE_PAGE": page} if page else {}
        self.h = t.headless(env=self.env)
        self.p = Page(chrome, before)
        self.tabs = [self.p]
        self.known = []  # what the case has the console say, in part

    def close(self):
        self.h.close()
        self.px.close()
        self.p.close()

    def problems(self):
        return [x for p in self.tabs for x in p.problems() if not any(k in x for k in self.known)]

    def tab(self):
        """Another one of the same browser, in front."""
        self.tabs.append(Page(self.p.chrome, by=self.p))
        return self.tabs[-1]

    def check(self, cond, msg):
        self.t.check(cond, msg)

    def restart(self):
        self.h.close()
        self.h = self.t.headless(env=self.env)

    def fails(self, why="made up"):
        """The program that draws ends, as if by an error of its own."""
        self.known.append(why)
        self.p.js(f"window.was = cur.core; heard(cur.core, {{failed: '{why}'}}); 1")
        self.p.until("cur.core && cur.core !== was && cur.core.drawn", "another takes its place")

    def session(self, text=None):
        """A new session, shared, with a prompt from the computer that is
        answered."""
        r = self.h.call("new", cwd=self.t.work, model=self.t.model, endpoint="fake", attended=1)
        sid = r["sid"]
        r = self.h.call("share", sid=sid, on=1)
        self.check(r.get("ok"), f"shared: {r}")
        if text:
            self.h.call("prompt", sid=sid, text=text)
        return sid

    def pair(self, name="Test phone"):
        r = self.h.call("phone.pair")
        self.check(r.get("ok"), f"a code: {r}")
        self.p.go(r["url"])
        self.p.until("document.querySelector('#pairing form')", "the form that pairs")
        self.p.js(f"document.querySelector('#pairing input').value = {json.dumps(name)}")
        self.p.tap("Pair")
        self.p.until("list && !document.querySelector('#pairing')", "it is paired")

    def drawn(self):
        """All of the messages' place is drawn, in many colors."""
        time.sleep(0.5)
        look = self.p.look()
        self.check(look["colors"] > 50 and all(0.01 < q < 0.7 for q in look["quarters"]),
                   f"drawn: {look}")

    def rests(self, sid, turns=1, p=None):
        """The session is at rest, after so many turns, and the page shows
        all of it."""
        self.logged(sid, "turn.end", lambda e: len(self.log(sid, "turn.end")) >= turns, "its turns")
        last = self.log(sid)[-1]["seq"]
        (p or self.p).until(
            f"cur.sid === '{sid}' && cur.core && cur.core.all && cur.core.seq >= {last} && "
            "cur.state && !cur.state.busy && !cur.state.empty", "the session, at rest")

    def say(self, text):
        self.p.tap("#text")
        self.p.write(text)
        self.p.tap("#send")

    def said(self, sid):
        return [e["text"] for e in self.log(sid, "user")]

    def until(self, cond, what, secs=20):
        end = time.monotonic() + secs
        while not (v := cond()):
            if time.monotonic() > end:
                raise Failure(f"never: {what}")
            time.sleep(0.05)
        return v

    def tries(self, x, cond, what):
        """Tap the messages, from their end up, until cond holds: where a
        button is, only Prospero's own code knows."""
        top, foot = self.p.js("['stage', 'foot'].map(i => $(i).getBoundingClientRect().top)")
        for y in range(int(foot) - 14, int(top), -14):
            self.p.touch(x, y)
            time.sleep(0.15)
            if cond():
                return
        raise Failure(f"no tap brings about: {what}")

    def log(self, sid, ev=None):
        data = self.t.host.read(self.t.host.join(self.t.state, "sessions", sid, "events.jsonl"))
        whole = data[:data.rfind("\n") + 1]
        return [r for r in map(json.loads, whole.splitlines()) if ev in (None, r["ev"])]

    def logged(self, sid, ev, cond, what):
        end = time.monotonic() + 20
        while True:
            for r in self.log(sid, ev):
                if cond(r):
                    return r
            if time.monotonic() > end:
                raise Failure(f"never in the log: {what}; {self.log(sid, ev)}")
            time.sleep(0.05)


CASES = {}


def case(f=None, **how):
    if not f:
        return lambda f: case(f, **how)
    CASES[f.__name__] = (f, how)
    return f


@case
def pair(r):
    """The address with a code pairs a phone, once, and shows what is
    shared."""
    p = r.p
    r.pair("My <b>phone</b>")
    r.check(p.js("location.href") == r.url + "/", "the code is gone from the address")
    p.until("$('empty').innerText.includes('Share one at the computer')", "nothing is shared")
    phones = r.h.call("phones")["phones"]
    r.check([x["name"] for x in phones] == ["My <b>phone</b>"] and phones[0]["on"], f"{phones}")
    sid = r.session("Say hello")
    r.rests(sid)  # the only one opens by itself
    r.check(p.js("$('title').innerText") != "Prospero", "it is named")
    r.check(p.js("document.querySelectorAll('#list button').length") == 1, "the list has it")
    p.go(r.url)  # and again without a code
    r.rests(sid)


@case
def draws(r):
    """Prospero's own code draws the messages: what is there can be
    copied, and a finger scrolls it."""
    p = r.p
    sid = r.session("Show everything")
    r.pair()
    r.rests(sid)
    r.say("Show everything")
    r.rests(sid, turns=2)
    p.until("cur.state.end", "its end")
    r.drawn()
    p.js("window.copied = []; copy = async s => { copied.push(s); }; 1")
    foot = p.js("$('foot').getBoundingClientRect().top")
    for what in ("Copy this paragraph", "Copy it as Markdown"):
        p.touch(60, foot - 36, 0.8)  # the last one
        p.tap(what)
        p.until("$('sheet').hidden && shadow.hidden", "nothing covers the messages")
    got = p.js("copied")
    r.check(got[0] == "The end of it all." and "flowchart LR" in got[1] and "| B |" in got[1],
            f"copied: {got}")
    p.drag(200, 200, 450)
    p.until("!$('latest').hidden && cur.place && cur.place.seq", "it was scrolled")
    time.sleep(0.7)  # a tap right after may be taken for the scroll's end
    p.tap("#latest")
    p.until("$('latest').hidden && cur.state.end", "its end again")


@case
def lan(r):
    """By plain http at an address of the network, which no browser takes
    for a secure place, and with no pairing: the page shows what is shared
    at once, prompts it, and asks for a code once pairing is on again."""
    p, t = r.p, r.t
    addr = scenarios.ownaddr()
    if not addr:
        return
    port = fake_phone.freeport()
    r.h.close()
    conf = t.host.read(t.config)
    base = conf[:conf.index("[mobile]")] + f"[mobile]\nlisten = {addr}\nport = {port}\n"
    t.host.write(t.config, base + "pairing = no\n")
    r.env["PROSPERO_TEST_PHONE_FAR"] = "1"
    r.h = t.headless(env=r.env)
    r.url = f"http://{addr}:{port}"
    r.known.append("Cross-Origin-Opener-Policy")  # which it ignores there
    sid = r.session("Show everything")
    scenarios.until(r.h, lambda x: x["listens"])
    p.go(r.url)
    r.rests(sid)
    r.check(p.js("isSecureContext") is False, "no secure place")
    r.check(p.js("!$('pairing')"), "no code is asked for")
    r.say("Say hello again")
    r.rests(sid, turns=2)
    r.drawn()
    p.js("opendrawer(); 1")
    r.check(p.js("!$('about').innerText.includes('Unpair')"), "nothing to unpair")
    t.host.write(t.config, base)
    scenarios.until(r.h, lambda x: not x.get("open"))
    p.until("document.querySelector('#pairing form')", "it is to be paired now")
    t.host.write(t.config, base + "pairing = no\n")
    scenarios.until(r.h, lambda x: x.get("open"))
    p.js("wake(); 1")
    r.rests(sid, turns=2)


@case
def unboxed(r):
    """A session that no sandbox holds can't be steered from the page, and
    with [mobile] steer = any it can, and a write outside is allowed."""
    p, t = r.p, r.t
    conf = t.host.read(t.config) + "[sandbox]\nmode = off\n"
    r.h.close()
    t.host.write(t.config, conf)
    r.h = t.headless(env=r.env)
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.check(p.js("!cur.state.steer && text.disabled"), "nothing can be typed")
    t.host.write(t.config, conf.replace("[mobile]\n", "[mobile]\nsteer = any\n"))
    r.until(lambda: r.h.call("status") and p.js("!!cur.state.steer && !text.disabled"), "now it can")
    r.say("Write outside")
    p.until("cur.state.asks", "an ask")
    b = p.area(ALLOW, "a button to allow it")
    time.sleep(0.6)  # it answers only once it lies still
    p.touch(b["x"] + b["w"]/2, b["y"] + 8)
    a = r.logged(sid, "answer", lambda e: e["decision"] == "allow", "allowed")
    r.check(a.get("phone") == "Test phone", f"{a}")
    r.rests(sid, turns=2)
    r.check(r.log(sid, "tool.end")[-1]["status"] == "ok", "it was written")

    # Credentials for a web include's url: to allow them holds for good
    scenarios.webinclude(t, "team.ini", f"[endpoint team]\nurl = {t.epurl}\nkey = env:TEAM_KEY\n")
    r.h.close()
    r.h = t.headless(env=dict(r.env, TEAM_KEY="k3y"))
    own = r.h.call("new", cwd=t.work, model=t.model, endpoint="team", attended=1)["sid"]
    r.h.call("share", sid=own, on=1)
    r.h.call("prompt", sid=own, text="Say hello")
    r.h.call("share", sid=sid, on=0)
    p.go(r.url)  # which opens the only one
    p.until(f"cur && cur.sid === '{own}' && cur.state.asks", "asks to send them")
    b = p.area(ALLOW, "a button to allow it")
    time.sleep(0.6)
    p.touch(b["x"] + b["w"]/2, b["y"] + 8)
    r.logged(own, "answer", lambda e: e["decision"] == "allow", "allowed")
    r.rests(own)


@case(before="delete window.OffscreenCanvas;")
def thread(r):
    """Where a worker can't draw, the page's own thread does."""
    p = r.p
    sid = r.session("Show everything")
    r.pair()
    r.rests(sid)
    r.check(p.js("workers") is False, "no worker draws")
    r.drawn()


@case(before=KEYBOARD)
def keyboard(r):
    """One that lies over the page, as on iOS, covers neither the box nor
    the end of the messages."""
    p = r.p
    sid = r.session("Show everything")
    p.go(r.url)
    p.until("document.querySelector('#pairing form')", "the form that pairs")
    p.tap("#pairing label + label input")
    p.js("keyboard(500)")
    low = p.js("document.querySelector('#pairing button').getBoundingClientRect().bottom")
    r.check(low < HIGH - 500, f"its button is above the keyboard: {low}")
    p.js("keyboard(0)")
    r.pair()
    r.rests(sid)
    p.until("cur.state.end", "its end")
    foot = "Math.round($('foot').getBoundingClientRect().bottom)"
    r.check(p.js(foot) == HIGH, "the box is at the bottom")
    p.tap("#text")
    p.js("keyboard(300)")
    r.check(p.js(foot) == HIGH - 300, "the box is above the keyboard")
    p.write("Say\n"*30)
    top = p.js("Math.round($('foot').getBoundingClientRect().top)")
    r.check(200 < top < HIGH - 400, f"a long message leaves room: {top}")
    p.until(f"load('drafts', {{}})['{sid}']", "it is kept")
    p.go(r.url)
    r.rests(sid)
    high = p.js("text.clientHeight")
    r.check(200 < high < HIGH/2, f"it is there again, and seen: {high}")
    p.js("keyboard(300)")
    p.js("text.value = ''; text.dispatchEvent(new Event('input')); 1")
    r.drawn()
    r.check(p.js("cur.state.end"), "the end is still there")
    r.say("Say hello")
    r.rests(sid, turns=2)
    p.js("keyboard(0)")
    r.check(p.js(foot) == HIGH, "the box is at the bottom again")
    r.drawn()


@case
def steer(r):
    """What is typed gets there, as this phone's, and an agent at work is
    steered and stopped. A Stop that is lost is tried again, but not so
    late that it could stop another turn."""
    p = r.p
    sid = r.session("Say hello")
    r.pair("Pixel")
    r.rests(sid)
    r.say("Count to 40")
    p.until("cur.state.busy && $('send').className === 'stop'", "it works")
    r.say("Say this next")
    p.touch(*p.js("(r => [r.x + r.width/2, r.y + r.height/2])($('send').getBoundingClientRect())"))
    for text, via in (("Count to 40", "prompt"), ("Say this next", "queue")):
        said = r.logged(sid, "user", lambda e: e["text"] == text, text)
        r.check(said["via"] == via and said["phone"] == "Pixel", f"{said}")
    r.rests(sid, turns=3)
    r.check(all(e["why"] == "done" for e in r.log(sid, "turn.end")), "a second tap stopped nothing")
    icons = "['sendicon', 'stopicon'].filter(i => $(i).getClientRects().length).join()"
    r.check(p.js(icons) == "sendicon", "the button sends")
    r.say("Count to 4000")
    p.until("cur.state.busy && $('send').className === 'stop'", "it works again")
    r.check(p.js(icons) == "stopicon", "the button stops")
    time.sleep(0.8)  # not at once
    r.px.fails["/do"] = ["drop"]
    p.tap("#send")
    p.until("!cur.state.busy", "it stopped, though that was lost at first")
    r.check(p.js("$('toast').hidden"), "nothing to say")
    for do, late, n in (("cancel", 0, 2), ("cancel", 6000, 1), ("unqueue", 6000, 2)):
        tried = p.js(f"""(async (was, now) => {{
            const tried = [];
            let late = 0;
            performance.now = () => now() + late;
            command = async b => {{ tried.push(b.once); late += {late}; return {{err: 'x', lost: true}}; }};
            await insist({{do: '{do}'}});
            command = was;
            performance.now = now;
            return tried;
        }})(command, performance.now.bind(performance))""")
        r.check(len(tried) == n and tried[0] and set(tried) == {tried[0]},
                f"{do}, lost after {late} ms: {tried}")


@case
def queue(r):
    """Messages that wait for the agent are taken back, one after another,
    though a reply with one is lost, and a turn that was stopped goes on."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.say("Count to 4000")
    p.until("cur.state.busy && $('send').className === 'stop'", "it works")
    r.say("Not this")
    r.say("Nor that")
    p.until("!outbox().length", "both are there")
    r.px.fails["/do"] = ["cut"]
    for n in (1, 2):
        r.tries(WIDE - 50, lambda: len(p.js("text.value.match(/Not this|Nor that/g) || []")) >= n,
                f"{n} withdrawn")
    p.js("text.value = ''; text.dispatchEvent(new Event('input')); 1")
    time.sleep(0.8)
    p.tap("#send")
    p.until("!cur.state.busy", "it stopped")
    r.check(r.said(sid) == ["Say hello", "Count to 4000"], f"neither came: {r.said(sid)}")
    r.tries(70, lambda: len(r.log(sid, "turn")) == 3, "it goes on")
    r.rests(sid, turns=3)


@case
def left(r):
    """A message that a Stop left waiting is sent on from the phone, also
    after a turn that the agent started by itself."""
    p = r.p
    sid = r.session("Wait for it")
    r.pair()
    r.rests(sid)
    r.say("Count to 4000")
    p.until("cur.state.busy && $('send').className === 'stop'", "it works")
    r.say("Later words")
    p.until("!outbox().length", "it is there")
    time.sleep(0.8)
    p.tap("#send")
    p.until("!cur.state.busy", "it stopped")
    r.check(p.js("$('notice').hidden"), "the transcript has a Continue of its own")
    r.t.host.write(r.t.host.join(r.t.work, "go.now"), "")
    r.logged(sid, "turn.end", lambda e: e["turn"] == 3, "the turn of the job's end")
    p.until("!$('notice').hidden && $('noticetext').innerText.startsWith('A message waits')",
            "it waits still")
    r.check("Later words" not in r.said(sid), "a turn by itself takes it along")
    p.tap("Continue")
    r.logged(sid, "user", lambda e: e["text"] == "Later words", "it")
    r.rests(sid, turns=4)
    p.until("$('notice').hidden", "nothing waits")


@case
def questions(r):
    """An answer to the agent's question that is lost says so, and what
    was typed for one that is gone isn't the next one's."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)

    def form(up):
        # A row of it, so far above the frame's end
        b = p.area(ASK, "the question")
        time.sleep(0.6)  # it answers only once it lies still
        p.touch(WIDE/2, b["y"] + b["h"] - up)

    def asked(text):
        r.h.call("prompt", sid=sid, text="Ask me")
        p.until("cur.state.asks", "a question")
        form(180)  # words of one's own
        p.until("!$('sheet').hidden && document.activeElement.closest('#sheet')", "a box for them")
        p.write(text)

    def submit():
        b = p.area(ALLOW, "it can be sent")
        time.sleep(0.6)
        p.touch(b["x"] + b["w"]/2, b["y"] + b["h"]/2)

    asked("Mauve")
    p.tap("Done")
    r.px.fails["/do"] = ["drop", "drop"]
    submit()
    p.area(BAD, "that it wasn't sent")
    submit()
    r.rests(sid, turns=2)
    r.check("Mauve" in json.dumps(r.log(sid, "answer")[0]), f"{r.log(sid, 'answer')}")

    asked("Teal")
    r.h.call("answer", sid=sid, req=r.log(sid, "ask")[-1]["req"], decision="allow",
             answers=[{"pick": [0]}])
    r.logged(sid, "turn.end", lambda e: len(r.log(sid, "turn.end")) == 3, "it was answered elsewhere")
    r.h.call("prompt", sid=sid, text="Ask me")
    p.until("cur.state.asks && cur.state.busy", "the next one")
    p.tap("Done")
    time.sleep(1)
    r.check(not p.look(ALLOW)["box"], "it has no answer yet")
    form(218)  # the last option
    submit()
    r.rests(sid, turns=4)
    a = r.log(sid, "answer")[-1]
    r.check(a["phone"] == "Test phone" and a["answers"] == [{"pick": [1]}], f"{a}")


@case
def asks(r):
    """An ask is answered by its buttons, refused with words, and not
    allowed where only the computer may. An answer that is lost is sent
    again, once, and words that come too late are the user's again."""
    p = r.p
    r.t.host.write(r.t.host.join(r.t.base, "notes.txt"), "Notes from outside.\n")
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)

    def answered(how, turns):
        a = r.logged(sid, "answer", lambda e: e["decision"] == how, how)
        r.check(a.get("phone") == "Test phone", f"{a}")
        r.rests(sid, turns)
        return a

    r.say("Read outside")
    p.until("cur.state.asks", "an ask")
    b = p.area(ALLOW, "a button to allow it")
    r.check(b["w"] > 120 and b["h"] > 40, f"it is large: {b}")
    time.sleep(0.6)  # it answers only once it lies still
    p.touch(b["x"] + b["w"]/2, b["y"] + 8)
    answered("allow", 2)
    r.check("Notes from outside." in json.dumps(r.log(sid, "tool.end")), "it was read")

    r.say("Read outside")
    p.until("cur.state.asks", "another ask")
    b = p.area(ALLOW, "its button")
    time.sleep(0.6)
    p.js("""window.touches = []; const go = fetch; window.fetch = (url, how) => {
           const j = how && typeof how.body === 'string' ? JSON.parse(how.body) : {};
           if (j.do === 'ask.touch') touches.push(j.req);
           return go(url, how); }; 1""")
    p.touch(200, b["y"] + b["h"] + 8 + 23)  # "Deny with a note", below
    p.until("document.activeElement.closest('#sheet')", "a box for the note")
    p.write("Not there, please.")
    req = r.log(sid, "ask")[-1]["req"]
    r.check(p.js("touches") == [req], f"its time starts over, but not at each key: {p.js('touches')}")
    r.fails("graphics")  # as when a browser takes them away
    r.px.fails["/do"] = ["drop", "drop"]
    p.tap("Deny")
    r.until(lambda: not r.px.fails["/do"], "it is sent, twice")
    p.until("!asks.size && !$('sheet').hidden && $('sheet').querySelector('textarea').value === "
            "'Not there, please.'", "it was lost, so the words are there again")
    r.check(len(r.log(sid, "answer")) == 1, "nothing came")
    p.tap("Deny")
    a = answered("deny", 3)
    r.check(a.get("note") == "Not there, please.", f"{a}")

    for how, turns in (("cut", 4), ("drop", 5)):
        r.say("Read outside")
        p.until("cur.state.asks", f"one whose answer meets a {how}")
        b = p.area(ALLOW, "its button")
        time.sleep(0.6)
        r.px.fails["/do"] = [how]
        p.touch(b["x"] + b["w"]/2, b["y"] + 8)
        r.until(lambda: len(r.log(sid, "answer")) == turns-1, "it comes through")
        r.rests(sid, turns)
        p.until("!asks.size", "and so does its reply")
        time.sleep(0.2)
        r.check(p.js("$('toast').hidden && $('sheet').hidden"), "nothing to say")

    r.say("Read outside")
    p.until("cur.state.asks", "one that the computer answers")
    b = p.area(ALLOW, "its button")
    time.sleep(0.6)
    p.touch(200, b["y"] + b["h"] + 8 + 23)
    p.until("document.activeElement.closest('#sheet')", "a box for the note")
    p.write("Too late")
    r.h.call("answer", sid=sid, req=r.log(sid, "ask")[-1]["req"], decision="allow")
    r.rests(sid, turns=6)
    p.tap("Deny")
    p.until("$('sheet').hidden && text.value === 'Too late' && !$('toast').hidden", "the words are kept")
    p.js("text.value = ''; text.dispatchEvent(new Event('input')); 1")

    r.say("Write outside")
    p.until("cur.state.asks", "one more")
    time.sleep(1)
    r.check(not p.look(ALLOW)["box"], "no button allows it")
    p.tap("#send")
    p.until("!cur.state.busy", "it stopped")


@case
def tall(r):
    """An ask taller than the page is seen from its first line before it is
    allowed, wherever the user was as it came."""
    p = r.p
    sid = r.session("Show everything")
    r.pair()
    r.rests(sid)

    def asks(text, turns):
        r.h.call("prompt", sid=sid, text=text)
        r.until(lambda: len(r.log(sid, "ask")) == turns, "an ask")
        p.until("cur.state.asks", "the page has it")

    def top():
        n = r.log(sid, "ask")[-1]["seq"]
        p.until(f"cur.place && cur.place.seq === {n} && cur.place.off < 1 && Math.abs(cur.place.dy) < 3",
                "its first line, at the top")

    def press():
        b = p.area(ALLOW, "the button that allows it")
        time.sleep(0.7)
        p.touch(b["x"] + b["w"]/2, b["y"] + 12)

    # The user is further up as it comes
    p.js("save('text', 2); look(); 1")
    p.drag(200, 200, 450, rest=0.3)
    p.until("!$('latest').hidden && !cur.state.end && cur.place && cur.place.seq", "it was scrolled")
    asks("Read far", 1)
    time.sleep(0.5)
    p.tap("#latest")
    top()
    r.check(not p.look(ALLOW)["box"], "no button yet")
    # The browser drops the page, which comes back in the middle of it
    n = p.js("cur.place.seq")
    p.drag(200, 600, -400, rest=0.3)
    p.until(f"cur.place.seq === {n} && (cur.place.off > 0 || cur.place.dy > 50)", "the middle of it")
    p.js("keep(); 1")
    p.go(r.url)
    p.until("cur.core && cur.core.all && cur.state && cur.state.asks && cur.place", "it is there again")
    for _ in range(6):
        p.drag(200, 600, -500)
    p.until("cur.state.end", "its end")
    press()
    top()
    r.check(not r.log(sid, "answer"), "a tap there allowed nothing")
    p.tap("#latest")
    p.until("cur.state.end", "its end again")
    press()
    r.logged(sid, "answer", lambda e: e["decision"] == "allow", "it is allowed")
    r.rests(sid, turns=2)

    # It would fit, but for what waits below it
    p.js("save('text', 1); look(); 1")
    p.until("cur.state.end", "the end")
    r.h.call("prompt", sid=sid, text="Read far")
    p.until("cur.state.busy", "it works")
    for i in range(6):
        r.h.call("prompt", sid=sid, text=f"And then this, number {i}")
    r.until(lambda: len(r.log(sid, "ask")) == 2, "an ask")
    top()
    p.tap("#latest")
    p.until("cur.state.end", "the end of what waits")


@case
def jobs(r):
    """What an agent left running in the background is stopped, and only
    what works can be paused."""
    p = r.p
    sid = r.session("Serve it")
    r.pair()
    r.rests(sid)
    p.until("$('label').innerText.includes('1 in background')", "it is told")
    p.tap("#more")
    p.until("$('sheet').innerText.includes('Stop sharing')", "the menu")
    r.check(not p.js("$('sheet').innerText.includes('Pause')"), "nothing to pause")
    p.tap("Stop “Serve it”, in the background")
    r.logged(sid, "job.end", lambda e: True, "it ended")
    p.until("!$('label').innerText.includes('background')", "and is gone")
    r.say("Count to 4000")
    p.until("cur.state.busy", "it works")
    p.tap("#more")
    p.tap("Pause before the next request")
    p.until("cur.state.paused && !$('notice').hidden", "it is paused")


@case
def images(r):
    """An image of the session is shown small, and whole when tapped, however
    the phone is turned, till it is closed."""
    p = r.p
    sid = r.session("Say hello")
    pic = scenarios.attached(r.t, r.h, sid, png(300, 200, PINK))
    r.h.call("prompt", sid=sid, text="Look at this", images=[pic])
    r.pair()
    r.rests(sid)
    b = p.area(PINK, "the image")
    r.check(abs(b["w"]/b["h"] - 1.5) < 0.05, f"its shape: {b}")

    def whole():
        p.touch(b["x"] + b["w"]/2, b["y"] + b["h"]/2)
        p.until("!$('viewer').hidden && [...$('viewer').querySelectorAll('img')].some("
                "i => i.complete && i.naturalWidth === 300)", "it is shown whole")

    whole()
    p.turn(HIGH, 180)  # lower than it is
    p.until("(i => i.top >= 0 && i.bottom <= innerHeight && i.height > 100)("
            "document.querySelector('#viewer img').getBoundingClientRect())", "it still is")
    p.turn(WIDE, HIGH)
    p.tap("#unview")
    p.until("$('viewer').hidden", "it is closed")
    p.until(f"$('stage').clientHeight > {HIGH/2}", "the page is upright again")
    whole()
    r.h.call("phone.revoke", which="Test phone")
    p.until("$('pairing') && document.elementFromPoint(195, 400).closest('#pairing')",
            "the form is before it")


@case
def linked(r):
    """A picture that the agent's message links shows in its place, and
    whole when tapped, but none from outside the session's folder. It comes
    again when another draws, and when the connection was lost."""
    p = r.p
    plots = r.t.host.join(r.t.work, "plots")
    r.t.host.mkdir(plots)
    r.t.host.write(r.t.host.join(plots, "a b.png"), png(900, 600, PINK))
    r.t.host.write(r.t.host.join(r.t.base, "far.png"), png(300, 200, ASK))
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.say("Draw it")
    r.rests(sid, turns=2)
    b = p.area(PINK, "the picture")
    r.check(abs(b["w"]/b["h"] - 1.5) < 0.05 and WIDE*0.8 < b["w"] < WIDE, f"as wide as the page: {b}")
    r.check(p.look(ASK)["box"] is None, "none from outside")
    r.check(p.look(BAD)["box"], "it says that one isn't there")
    time.sleep(0.6)
    p.touch(b["x"] + b["w"]/2, b["y"] + b["h"]/2)
    p.until("!$('viewer').hidden && [...$('viewer').querySelectorAll('img')].some("
            "i => i.complete && i.naturalWidth === 900)", "it is shown whole")
    p.tap("#unview")
    p.until("$('viewer').hidden", "it is closed")
    r.fails()
    p.area(PINK, "it, drawn by another")
    r.px.fails["/file"] = ["drop", 502]
    r.fails()
    p.area(PINK, "it, once it comes through")
    r.check(not r.px.fails["/file"], "at the third try")


@case
def wide(r):
    """Wide code scrolls sideways under a finger, in its box: back to the
    left too, where at its left edge that pulls out the sessions. Or it
    wraps, for this phone."""
    p = r.p
    r.t.host.write(r.t.host.join(r.t.work, "p.png"), png(300, 100, PINK))
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.say("Wide code")
    r.rests(sid, turns=2)
    mid = WIDE/2
    pic = p.area(PINK, "the picture under it")
    y = pic["y"] - 40  # the long line's

    def end():
        time.sleep(0.4)
        return p.look(STRING)["box"]

    drawer = "!$('drawer').hidden"
    r.check(end() is None, "its end is out of sight")
    p.drag(mid, y, 0, dx=-150, rest=0.1)
    r.check(end() is None and not p.js(drawer), "nor after some way")
    p.drag(mid, y, 0, dx=60, rest=0.1)
    r.check(not p.js(drawer), "back a little, with no drawer")
    for _ in range(6):
        p.drag(WIDE - 20, y, 0, dx=-(WIDE - 40), steps=5)
    b = end()
    r.check(b and WIDE*0.5 < b["x"] and b["x"] + b["w"] < WIDE, f"its end: {b}")
    r.check(p.area(PINK, "it") == pic, "all else is where it was")
    p.drag(mid, y, 60, rest=0.1)
    r.check(end() is not None, "it stays there as the messages scroll")
    p.go(r.url)
    r.rests(sid, turns=2)
    r.check(end() is None, "at its start again")
    p.tap("#more")
    p.tap("Wrap code")
    p.until("$('sheet').hidden", "it is flipped")
    r.check(end() is not None, "wrapped, it is all there")
    low = p.area(PINK, "the picture")
    p.go(r.url)
    r.rests(sid, turns=2)
    r.check(end() is not None and p.area(PINK, "it") == low, "kept with the page")
    p.tap("#more")
    p.tap("Wrap code")
    p.until("$('sheet').hidden", "it is flipped back")
    r.check(end() is None, "one line again")
    p.area(PINK, "the picture")
    p.drag(mid, p.area(PINK, "it")["y"] - 40, 0, dx=150, rest=0.1)
    p.until(drawer, "at its left edge, the sessions come")


@case
def brief(r):
    """Messages only has each turn's work as a line, which a tap opens. The
    session keeps it on this phone, and no other session has it."""
    p = r.p
    other = r.session("Say hello")
    sid = r.session("Read it")
    r.pair()

    def shows(sid):
        r.rests(sid)
        time.sleep(0.3)
        return p.look(BAD)["box"] is not None  # the read, which failed

    def opens(sid):
        p.js(f"opensession('{sid}'); 1")
        r.rests(sid)

    def flips(on):
        p.tap("#more")
        r.check(p.js("$('sheet').querySelector('[role=switch]').ariaChecked") == str(not on).lower(),
                "as it was")
        p.tap("Messages only")
        p.until(f"cur.state.brief === {int(on)} && $('sheet').hidden", "it is flipped")

    opens(sid)
    r.check(shows(sid), "all of it first")
    flips(True)
    r.check(not shows(sid), "no work now")
    for y in range(int(p.js("$('stage').getBoundingClientRect().top")) + 14, HIGH//2, 14):
        p.touch(120, y)  # its line, wherever that is
        if shows(sid):
            break
    r.check(shows(sid), "the work, in place")
    p.go(r.url)
    r.check(not shows(sid) and p.js("cur.state.brief") == 1, "closed, and kept with the page")
    r.fails()
    r.check(not shows(sid), "and when another draws")
    opens(other)
    r.check(p.js("cur.state.brief") == 0, "that session alone")
    opens(sid)
    r.check(p.js("cur.state.brief") == 1, "it still is there")
    flips(False)
    r.check(shows(sid), "all of it again")


@case
def back(r):
    """The phone's Back closes what is open over the page, one after the
    other, and leaves the page only when nothing is."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    p.tap("#sessions")
    p.tap("Unpair")
    p.until("layers.length === 2", "a question over the list")
    p.js("history.back(); 1")
    p.until("$('sheet').hidden && !$('drawer').hidden && history.state === 'layer'", "the list alone")
    p.js("history.back(); 1")
    p.until("$('drawer').hidden && $('shade').hidden && history.state === null", "neither")
    bad = p.js("""(async () => {
      let n = 1;
      const rnd = k => (n = (n*1103515245 + 12345) & 0x7fffffff) % 1000 * k/1000 | 0;
      const nap = ms => new Promise(done => setTimeout(done, ms));
      const bad = [];
      for (let i = 0; i < 12; i++) {
        const did = [];
        for (let k = 0; k < 14; k++) {
          const what = ['drawer', 'sheet', 'sheet', 'close', 'close', 'back'][rnd(6)];
          if (what === 'drawer') opendrawer();
          if (what === 'sheet') sheet('S', [el('p', {textContent: 'x'})]);
          if (what === 'close' && layers.length) layers[layers.length-1]();
          if (what === 'back' && layers.length && !leaving && history.state === 'layer') {
            const was = layers.length;
            const gone = new Promise(done => addEventListener('popstate', done, {once: true}));
            history.back();
            await gone;
            if (layers.length !== was - 1) did.push('Back closed none');
          }
          const ms = [0, 0, 5, 30, 58, 62, 70, 120][rnd(8)];
          did.push(what + ms);
          if (ms) await nap(ms);
        }
        await nap(200);
        const one = history.state === 'layer' === layers.length > 0;
        while (layers.length) layers[layers.length-1]();
        await nap(500);
        if (!one || did.includes('Back closed none') || history.state !== null || leaving ||
            !['drawer', 'sheet', 'shade'].every(i => $(i).hidden)) bad.push(did.join(' '));
      }
      return bad;
    })()""")
    r.check(bad == [], f"it went wrong: {bad}")


@case
def theme(r):
    """The theme follows the system, or is the one picked on this device,
    in the page and in the transcript, and stays with the page."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)

    def system(name):
        p.call("Emulation.setEmulatedMedia",
               features=[{"name": "prefers-color-scheme", "value": name}])

    def shows(name, why):
        # The bar's color, what a browser paints its own parts with, and
        # the transcript, whose ground is the page's
        bar, ground = {"dark": ("36, 36, 36", (15, 15, 16)),
                       "light": ("219, 219, 219", (240, 240, 240))}[name]
        p.until(f"getComputedStyle(document.body).backgroundColor === 'rgb({bar})'", why)
        r.check(p.js("[...document.querySelectorAll('meta[name=theme-color]')]"
                     ".find(m => matchMedia(m.media).matches).content") ==
                {"dark": "#242424", "light": "#dbdbdb"}[name], f"{why}: around the page")
        if not p.js("$('drawer').hidden"):
            p.js("closedrawer(); 1")
            p.until("$('drawer').hidden", "the drawer is gone")
        r.until(lambda: covers(p.look(ground)["box"]), f"{why}: the transcript")

    def covers(b):
        return b and b["w"] > WIDE*0.9 and b["h"] > HIGH*0.5

    def pick(name):
        p.tap("#sessions")
        p.tap(name)
        p.until("[...document.querySelectorAll('#about [aria-pressed=true]')]"
                f".map(b => b.textContent).join() === '{name}'", f"{name} is marked")

    shows("dark", "the system's")
    pick("Light")
    shows("light", "picked")
    p.go(r.url)
    r.rests(sid)
    shows("light", "kept with the page")
    pick("Dark")
    shows("dark", "the other")
    system("light")
    time.sleep(0.3)
    shows("dark", "whatever the system has")
    pick("System")
    shows("light", "the system's again")
    system("dark")
    shows("dark", "as it changes")


@case
def zoom(r):
    """A page that two fingers made larger is made small again from
    anywhere, the messages too."""
    p = r.p
    sid = r.session("Show everything")
    r.pair()
    r.rests(sid)
    p.js("showtext('Select and copy', 'Some text of the message\\n'.repeat(60), true); 1")
    p.until("!layers.includes(null) && $('sheet').getBoundingClientRect().bottom <= innerHeight + 1", "a sheet")
    p.pinch(200, 500, 2.5)
    p.until("visualViewport.scale > 1.5", "it is large")
    p.js("closesheet(); 1")
    p.until("$('sheet').hidden", "the sheet is gone")
    p.pinch(80, 160, 0.3)
    p.until("visualViewport.scale < 1.01", "it is small")


@case
def long(r):
    """A session of very many small steps, and one with more characters
    than there is room for at once."""
    p = r.p
    one, two = r.session("Read it"), r.session("Say hello")
    for sid in (one, two):
        r.logged(sid, "turn.end", lambda e: True, "its turn")
    r.h.close()

    def grow(sid, first, last, n, change):
        """The session's log with some of its records n times over."""
        log = r.log(sid)
        a = next(i for i, e in enumerate(log) if e["ev"] == first)
        b = next(i for i, e in enumerate(log) if i >= a and e["ev"] == last) + 1
        all = log[:a] + [change(json.loads(json.dumps(e)), i) for i in range(n) for e in log[a:b]] + log[b:]
        r.t.host.write(r.t.host.join(r.t.state, "sessions", sid, "events.jsonl"),
                       "".join(json.dumps({**e, "seq": i + 1}, separators=(",", ":")) + "\n"
                               for i, e in enumerate(all)))

    def call(e, i):
        e.update({"call": f"call_{i}"} if "call" in e else {})
        for x in e.get("blocks", []):
            x.update({"id": f"call_{i}"} if "id" in x else {})
        return e

    def han(e, i):
        for x in e.get("blocks", []):
            x["text"] = "".join(chr(0x4e00 + 150*i + k) for k in range(150))
        return e

    grow(one, "attempt", "tool.end", 4000, call)
    grow(two, "attempt", "assistant", 80, han)
    r.h = r.t.headless(env=r.env)
    for sid in (one, two):
        r.check(r.h.call("open", sid=sid, attended=1, **{"from": -1}).get("ok"), "it opens")
        r.check(r.h.call("share", sid=sid, on=1).get("ok"), "it is shared")
    r.pair()
    p.until("list && list.length === 2", "a list of two")
    for sid in (one, two):
        p.js(f"opensession('{sid}'); 1")
        r.rests(sid)
        p.js("window.was = cur.core; 1")
        r.drawn()
    for e in r.log(two, "assistant"):  # all of them, so that each is drawn
        p.js(f"cur.core.post({{tell: {{place: {{seq: {e['seq']}, nth: 0, off: 0, dy: 0}}}}}}); 1")
        time.sleep(0.05)
    p.js("$('latest').onclick(); 1")
    p.until("cur.state.end", "its end")
    r.drawn()
    r.check(p.js("cur.core === was && !crashes.length"), "one program drew it all")


@case
def files(r):
    """Files of the page that don't come at first, or never end, are asked
    for again, by itself or, without its script, by the user."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.known += ["load", "MIME"]  # "didn't load", "Failed to load"
    for name, how in (("core.js", "drop"), ("prospero.js", 502), ("prospero.wasm", "drop")):
        p.go("about:blank")
        r.px.fails["/" + name] = [how]
        p.go(r.url)
        r.rests(sid)
        r.check(not r.px.fails["/" + name], f"{name} was asked for")
    p.go("about:blank")
    r.px.fails["/page.css"] = ["drop", 503, "drop"]
    p.go(r.url)
    r.rests(sid)
    r.until(lambda: not r.px.fails["/page.css"] and p.js("$('stage').clientHeight") > HIGH/2 and
            p.look()["colors"] > 50, "its style, asked for till it came, and the session drawn")
    for how in ("drop", "hang"):
        p.go("about:blank")
        r.px.fails["/page.js"] = [how]
        p.go(r.url)
        p.until("getComputedStyle(document.getElementById('bare')).animationName === 'late'", "its style")
        p.tap("Load the page again", "#bare a")
        r.rests(sid)
    p.go("about:blank")
    r.px.fails["/prospero.wasm"] = ["hang"]
    p.go(r.url)
    p.until("con.live && cur.core", "the connection")
    p.js("watch(); watch(); 1")  # 10 seconds
    p.until("$('empty').innerText.includes('Still loading')", "the user hears of it")
    p.js("for (let i = 0; i < 11; i++) watch(); 1")  # a minute
    r.rests(sid)
    p.until("$('empty').hidden", "nothing covers it")


@case
def updated(r):
    """Prospero comes back with another page, which takes this one's place,
    or if the browser has the old one still, that one goes on."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    get = urllib.request.build_opener(urllib.request.ProxyHandler({})).open
    mine = {name: get(f"{r.url}/{name if name != 'index.html' else ''}").read() for name in FILES}
    mine = {k: gzip.decompress(v) if v[:2] == b"\x1f\x8b" else v for k, v in mine.items()}
    was = re.search(rb'name="version" content="(\w+)"', mine["index.html"])[1]
    mine["page.js"] = mine["page.js"].replace(b"'use strict';", b"'use strict'; self.other = true;", 1)
    mine["index.html"] = mine["index.html"].replace(was, b"feedfeedfeedfeed")
    for version in ("feedfeedfeedfeed", "beefbeefbeefbeef"):
        path = os.path.join(r.t.base, version + ".zip")
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("version", version)
            for name, data in mine.items():
                z.writestr("page/" + name, data)
        r.env["PROSPERO_TEST_PHONE_PAGE"] = path
        p.js("window.before = true; 1")
        r.restart()
        r.h.call("open", sid=sid, attended=1)
        p.until("!self.before && self.other", "it is loaded again")
        p.js("window.before = true; 1")
        r.rests(sid)
        time.sleep(0.5)
        r.check(p.js("self.before"), "but once")


@case
def lost(r):
    """Requests that are lost, refused, or never answered while the
    connection is there: messages get there once, in order, and so does an
    image."""
    p = r.p
    sid = r.session("Say hello")
    pic = scenarios.attached(r.t, r.h, sid, png(300, 200, PINK))
    r.h.call("prompt", sid=sid, text="Look at this", images=[pic])
    r.px.fails = {"/file": ["drop"], "/do": ["drop", 503, "cut", "hang"]}
    r.pair()
    r.rests(sid, turns=2)
    said = r.said(sid)
    for i in range(1, 5):
        r.say(f"Number {i}")
    p.until("$('outbox').innerText.includes('it is sent again')", "it is told")
    p.area(PINK, "the image")
    for left in (1, 0):
        r.until(lambda: len(r.px.fails["/do"]) == left, "it is tried again, by itself")
        time.sleep(0.2)
        r.px.cut("/stream")
    p.until("con.live && !outbox().length", "nothing waits any more")
    r.rests(sid, turns=3)
    r.check(r.said(sid) == said + [f"Number {i}" for i in range(1, 5)], f"{r.said(sid)}")


@case
def tabs(r):
    """Two tabs of one phone: neither takes from the browser what the
    other put there."""
    p = r.p
    sid = r.session("Say hello")
    r.pair("First")
    r.rests(sid)
    q = r.tab()
    q.go(r.url)
    r.rests(sid, p=q)
    r.px.cut(down=True)
    q.until("con.why", "no connection")
    p.js("text.value = 'From the first'; send(); keep(); 1")
    time.sleep(0.01)  # they go in the order of their times, in ms
    q.js("text.value = 'From the second'; send(); keep(); 1")
    p.go("about:blank")  # one that the browser drops
    q.until("outbox().length === 2", "both are kept")
    r.px.down = False
    q.js("con.tries = 0; connect(); 1")
    r.logged(sid, "user", lambda e: "From the second" in r.said(sid), "the messages")
    r.rests(sid, turns=2, p=q)
    r.check(r.said(sid)[1:] == ["From the first", "From the second"], f"{r.said(sid)}")
    # One is paired anew while the other, which the computer has thrown
    # out, isn't in sight
    p.front()
    r.h.call("phone.revoke", which="First")
    r.pair("Second")
    r.rests(sid, turns=2)
    q.front()
    r.rests(sid, turns=2, p=q)
    r.check(q.js("load('name') === 'Second' && !$('pairing')"), "the other goes on with that")


@case
def away(r):
    """A message typed while Prospero is away waits, gets there once, and
    the page goes on where it was."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.h.close()
    p.until("con.why", "no connection")
    many = [f"Say it once, number {i}, which is as long as two lines of a phone are" for i in range(9)]
    for text in many:
        r.say(text)
    p.until("$('outbox').innerText.includes('Waits for the connection')", "they wait")
    p.until("$('outbox').children.length === 9", "all of them")
    r.check(p.js("$('box').getBoundingClientRect().bottom <= innerHeight && $('stage').clientHeight > 200"),
            "they leave room for the rest")
    r.h = r.t.headless(env=r.env)
    r.h.call("open", sid=sid, attended=1)
    p.until("!con.why && !outbox().length", "nothing waits any more")
    r.logged(sid, "user", lambda e: e["text"] == many[-1], "the last")
    p.until("!cur.state.busy", "the agent is done")
    time.sleep(0.5)
    r.check(r.said(sid)[1:] == many, f"each once, in order: {r.said(sid)}")


@case(before=IPHONE)
def handed(r):
    """A browser on an iPhone that is paired already hands the next code on,
    for the page on the Home Screen, which is paired by itself."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    c = r.h.call("phone.pair")
    for how in ("a page anew", "the same one"):
        if how == "a page anew":
            p.go("about:blank")
            p.go(c["url"])
        else:
            p.js(f"location.hash = '{c['code']}'; 1")
        r.rests(sid)
        p.until("!$('sheet').hidden && $('sheet').innerText.includes('paired already')", how)
        r.check(p.js("location.href") == r.url + "/", "the code is gone from the address")
        p.js("window.copied = []; copy = async s => { copied.push(s); }; 1")
        p.tap("Copy the code, for the Home Screen")
        p.until(f"copied.join() === '{c['code']}'", "the code is copied")
        p.tap("Close")
        p.until("$('sheet').hidden", "it is closed")
    r.check(r.h.call("phones").get("pairing"), "the code is good still")


@case
def revoked(r):
    """A phone unpaired at the computer shows nothing any more, and one
    unpaired itself keeps nothing either."""
    p = r.p
    sid = r.session("Say hello")
    r.pair()
    r.rests(sid)
    r.check(r.h.call("phone.revoke", which="Test phone").get("ok"), "revoked")
    p.until("$('pairing') && $('pairing').innerText.includes('isn\\'t paired')", "it is told")
    r.check(p.js("!list && !cur.sid && !document.querySelector('canvas')"), "nothing is left there")
    r.pair("Another")
    r.rests(sid)
    p.tap("#sessions")
    p.tap("Unpair")
    p.tap("Unpair", "#sheet button")
    p.until("$('pairing')", "the form that pairs")
    r.check(p.js("localStorage.length") == 0, "it keeps nothing")


@case
def unshared(r):
    """One session among two, and what is left when it isn't shared any
    more."""
    p = r.p
    one, two = r.session("Say hello"), r.session("Say hello")
    r.pair()
    p.until("document.querySelectorAll('#list button').length === 2 && !$('drawer').hidden",
            "a list of two")
    p.until("!layers.includes(null) && list.every(s => s.state === 'idle')", "both at rest")
    p.js(f"opensession('{two}'); 1")
    r.rests(two)
    r.h.call("share", sid=two, on=0)
    p.until("cur.sid === ''", "it is put away")
    p.until("document.querySelectorAll('#list button').length === 1", "the list has the other")
    p.js(f"opensession('{one}'); 1")
    r.rests(one)
    # It ends while a message waits, whose words the user has back
    r.px.cut(down=True)
    p.until("con.why", "no connection")
    r.say("Do not lose this")
    p.until("$('outbox').innerText.includes('Waits for the connection')", "it waits")
    r.h.call("share", sid=one, on=0)
    r.px.down = False
    p.js("con.tries = 0; connect(); 1")
    p.until("$('empty').innerText.includes('Share one at the computer')", "none is left")
    p.until("!$('sheet').hidden && $('sheet').innerText.includes('Do not lose this')", "the words")
    r.check(p.js(f"!outbox().length && load('drafts')['{one}']") == "Do not lose this", "kept for later")
    p.tap("Done")
    r.rests(r.session("Say hello"))  # the only one opens by itself


def main():
    os.environ.setdefault("PROSPERO_TEST_DOCKER", os.path.join(os.sep, "nonexistent", "docker"))
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--prospero", required=True)
    ap.add_argument("--page", help="the page's zip, if not the program's own")
    ap.add_argument("--chrome", help="its program")
    ap.add_argument("--shots", help="a directory for pictures")
    ap.add_argument("-j", type=int, default=3, help="cases at once")
    ap.add_argument("names", nargs="*")
    args = ap.parse_args()
    if set(args.names) - set(CASES):
        ap.error(f"the cases are: {' '.join(CASES)}")
    path = findchrome(args.chrome)
    if not path:
        print("skipped: no Chrome")
        return 77
    page = os.path.abspath(args.page) if args.page else ""
    if args.shots:
        os.makedirs(args.shots, exist_ok=True)

    srv, url = fake_provider.start()
    host = scenarios.LocalHost(args.prospero, url)
    where = tempfile.mkdtemp(prefix="prospero-page-")
    chrome = None
    try:
        t = scenarios.T(host, "page", {})
        h = t.headless(env={"PROSPERO_TEST_PHONE_PAGE": page} if page else {})
        has = h.call("phones").get("page")
        h.close()
        if not has:
            print("the program has no page (PROSPERO_PHONE), and none was given")
            return 1
        chrome = Chrome(path, where)

        def run(name):
            f, how = CASES[name]
            start = time.monotonic()
            r, why = None, ""
            try:
                r = Rig(host, chrome, page, **how)
                f(r)
            except Failure as e:
                why = str(e)
            except Exception:
                why = traceback.format_exc()
            if r:
                try:
                    if args.shots:
                        r.p.shot(os.path.join(args.shots, name + ".png"))
                    why = "\n".join(filter(None, [why, *(f"console: {x}" for x in r.problems())]))
                    r.close()
                except Exception as e:
                    why = why or str(e)
            print(f"{'FAIL' if why else 'ok':4} {name:10} {time.monotonic() - start:5.1f} s  {why}",
                  flush=True)
            return not why

        with concurrent.futures.ThreadPoolExecutor(args.j) as ex:
            oks = list(ex.map(run, args.names or CASES))
        print(f"{sum(oks)}/{len(oks)} cases passed")
        return 0 if all(oks) else 1
    finally:
        if chrome:
            chrome.close()
        fake_provider.STATE.stop.set()
        host.close()
        srv.shutdown()
        shutil.rmtree(where, ignore_errors=True)
        scenarios.leftbehind(host)


if __name__ == "__main__":
    sys.exit(main())
