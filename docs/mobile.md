# Mobile

A session can be shared with a mobile device, whose browser then shows its
transcript as it grows, and sends it prompts and answers. Prospero
serves the page itself: there is no app, no account, and no server of
anybody else's. Help has a page on setting it up and using it (Mobile).
This one is on how it works, and what keeps it yours.

On a network that you trust, two lines are enough:

    [mobile]
    listen = *

Right-click a session, pick Share with mobile, and scan the QR code with
the device. That is plain HTTP: anyone who can watch the network's traffic
can read what you share and act as your device. To go without the QR code
as well, add `pairing = no`. Then anyone who can reach the address can
read and steer the sessions you share, with no check at all.

From anywhere, and encrypted, it takes something in front that speaks
HTTPS. With Tailscale on both the computer and the device, run

    $ tailscale serve --bg 8731

and give the address it prints as `[mobile] url`, or enter it when Share
with mobile asks (it doesn't once `listen` is set). An HTTPS proxy of your own works too, and so does `ssh
-L 8731:127.0.0.1:8731` from a device with a terminal, with `url =
http://localhost:8731`. On an iPhone, Safari and the page
it added to the Home Screen share nothing, so each is paired for itself,
with a code of its own, which Safari offers to copy for the other.
`prospero mobile` lists the paired mobile devices, and `prospero mobile
revoke NAME` unpairs one, with no window or engine running, so also over
ssh when the device is lost.

The page is built with Emscripten, which a build needs only for this
([Building](building.md#the-page-for-mobile-devices)). A program without
it offers no sharing.

## Who gets in

The server (`src/phoneserve.cpp`) listens on 127.0.0.1 and ::1, and on
other addresses only if `[mobile] listen` names one, or all with `*`. It
speaks HTTP/1.1 (`src/httpreq.cpp`): what isn't plainly a request is
refused rather than guessed at. A request must name the host of `[mobile]
url`, or this computer, and where the browser says which page sent it
(`Origin`), that must be the server's own. With `listen` a request may
name an IPv4 address too. It may not name any other host, so no web site
can point a name of its own at this computer and have your browser ask
things here.

A mobile device is paired once. The dialog shows a code of 16 random
bytes, in the fragment of an address (`https://.../#CODE`), which a
browser keeps to itself. It is good for one mobile device, for two
minutes, and for no longer than the dialog shows it. For it the device
gets a key of 32 random bytes, which its browser stores and sends with
each request in a header of its own, never as a cookie, so that no other
page can have it sent. The computer keeps only the key's SHA-256, in a
file for each device (`phones/` in the state directory). Without the file
the key opens nothing, and a stream that is open ends. (With `pairing =
no` the device still gets in from your network, as any other does.) The page then shows
nothing of a session any more. It keeps the key, though, and what was
typed and not sent, as it may have met another Prospero at that port,
until it is paired again, or unpaired on the device itself.

`pairing = no` lets in whoever comes to the address in `listen` from
another computer, known by its address. It doesn't apply to requests from
this computer itself, whichever address they go to, nor to what arrives at
127.0.0.1, which includes Tailscale's and a proxy's: those still need a
key. Otherwise a command of the agent's could approve what its own agent
asks. A container or virtual machine on this computer has an address of its
own, though, and counts as another computer. So does a machine that passes
a request on: a proxy, an ssh host, a router that forwards a port. And with
`*`, so does everyone on a VPN that this computer is on.

What passes the requests on sees them as they are. `tailscale serve`
does so on this computer itself, so nobody between it and the device can
read them. Its `funnel` puts the address on the open internet, where the
key is all that keeps others out: use `serve`.

## What a mobile device may do

Nothing is shared until you share it, at the computer. A mobile device
then gets that session's log and what comes after, with images and the
output of tools, and those of its subagents, but no fork and no side
chat of it. It lists the subagents that Prospero has in memory: those at
work, and for some minutes after. It gets no other files, no settings
and no terminal, and can't change the session's mode, model or shell.

A mobile device counts as you, as far as the session's sandbox reaches
(`src/share.cpp`). It may prompt the session, stop, pause and resume it,
stop its background jobs, end the sharing, answer the agent's questions,
approve a plan, and deny anything. The page lets nobody allow what they
can't have read: an ask taller than the screen is shown from its first
line. A mobile device may allow what the session's own commands could do
with no ask: read a file outside the folder, say, or reach the web where
they have the whole network. What the sandbox doesn't hold waits for you
at the computer: a write elsewhere, an MCP server, the desktop, a subagent
on another host, a `[command]`, a container with a copy of a folder. A
mobile device allows nothing for good. What you have allowed for good at
the computer stays allowed, but for the desktop and subagents on other
hosts, which ask again while a mobile device may steer the session.

Of your files it gets none but the pictures that the session's messages
link, `![The plot](plot.png)`. The server looks into the log for the
message, so the link must be there, and the file must be a PNG, JPEG,
GIF, WebP or BMP image of at most 32 MiB in the session's folder, with no
symbolic link on the way there from it. One outside shows only at the
computer.

Where there is no sandbox, in Bypass mode or with commands outside it, a
mobile device only reads, stops, denies, and ends the sharing.

`[mobile] steer = any` lifts all of that, for a Prospero that runs in a
sandbox of your own: a mobile device then steers every shared session,
in Bypass mode too, and may allow whatever you may at the computer, but
without the answers that allow for good. Two plain ones hold longer than
once, there as at the computer: credentials for a url from a web
include, for good, and a project's MCP servers, for the session. Nor do
the desktop and subagents on other hosts ask again. So it can do on this
computer all that you can, and with `pairing = no` so can anyone who
reaches the address in `listen`. Only your own settings file can set it,
not one that it includes.

The session's agent can still message your other sessions, as any agent
can, and what those do is held by their own sandboxes. Share with mobile
says so before you share, with how many of them run without one, and
what the shared session's agent may do beyond its sandbox with no ask.

While it is shared, a session counts as attended: what its agent asks
waits, open in a window or not, and a notification at the computer tells
of it there too. It has longer than elsewhere, `[mobile] ask_timeout`
(600 s) at least, as you may have to get to the device first, and again
as much as you write an answer. Then it is denied, or a question skipped,
and the agent goes on: one that waited for good would do nothing all
night. `0` has it wait for good, as does a `0` for its own timeout in
`[guard]` or `[desktop]`, and Plan mode's questions and plans always do.
Closing the session leaves it at work, its background jobs too, and
closing the window can leave Prospero running in the background for it.
The computer is kept from going to sleep by itself. Sharing ends when you
say so, here or on a mobile device, when the session is archived or
deleted, and once no mobile device has had it open for a day.

## The port

Whatever has the port gets the devices' keys, so Prospero has it from the
moment there is a `[mobile] url` or `listen`, or a mobile device is paired, for as
long as it runs, whether anything is shared or not. It has the port for
itself alone or not at all: finding another program there, it serves no
mobile device, says so, and marks the devices paired until then, whose
keys that program may have heard, to be paired again. Another Prospero of
yours, with another state directory, can't be told from such a program,
and brings the same alarm: give each a `port` of its own.

The agent's commands are kept off the port where the sandbox can keep
them off one ([Configuration](configuration.md#the-sandbox)), and from
Tailscale's settings, by which they could send your mobile device
elsewhere. On a Mac that takes the app from Tailscale's own site: the
settings of the App Store's can't be hidden. While no Prospero runs, any
program on this computer can take the port, another account's too, and
hear what a mobile device sends as its page is opened. Where others use
the computer, turn `tailscale serve` off, or unpair the devices, before
you quit.

## The page

Its files are in `assets/phone`, with nothing from anywhere else, and
its content policy lets it load and reach nothing but its own address.
The list of sessions, the prompt box and the sheets are HTML. The
transcript is drawn by the window's own code, compiled to WebAssembly
(`src/phonepage.cpp`, `src/main_web.cpp`), so Markdown, diagrams, math,
code and tool rows look as they do in the window. It runs in a worker
that draws by WebGL 2 where the browser has that, else on the page's own
thread. It takes iOS 16, Chrome 97, Firefox 102, or later.

The server never makes the engine wait for a mobile device. A mobile
device that comes back, or falls behind, is sent what it lacks from the
session's log, and a prompt sent while the connection broke goes again by
a name of its own, so that it arrives once.

The page shows what waits for you while it is open, and sends no
notifications. The example plugin `ntfy` does, for every session
([Plugins](../plugins/README.md)). It is built from source, and sends
the beginning of what the agent asks, up to 400 bytes, through a server
that you name: on ntfy.sh, whoever knows the topic can read it.
