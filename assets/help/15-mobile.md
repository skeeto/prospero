# Mobile

A mobile device can show sessions of this computer and steer them while
you are away from it: read the transcript as it grows, send prompts, stop
a turn, and answer what the agent asks. Its browser opens a page that
Prospero itself serves, so there is no app to install and no account to
make. No session is on a mobile device until you share it, and each is
shared by itself.

## Setting it up

The page is served on this computer alone, at port 8731, so something
has to bring the device there, over HTTPS. Tailscale is the simplest.
Install it on this computer and on the device, sign in to the same
account on both, then run this here:

```sh
tailscale serve --bg 8731
```

It prints the address your mobile device will use, such as
`https://mac.tailnet-name.ts.net`. Only devices of your own Tailscale
network reach it, and it stays, over restarts too, until you run
`tailscale serve reset`. The first time, it may print a link instead,
where you turn HTTPS on for your network. If Funnel is offered there as
well, leave it off: that would put the address on the open internet.

On a Mac, take the app from Tailscale's own site, not the App Store's:
commands can be kept from the settings of that one alone
([Network](help:permissions#network)). The `tailscale` command comes
from its Settings, under CLI integration.

Then right-click a session in the sidebar and pick Share with mobile.
The first time, a dialog asks for that address, which it keeps as
[`[mobile] url`](settings:mobile#url), and then shows a QR code. Scan it
with the device's camera and open the page it finds. The page asks for a
name for the device, which pairs it, and the session is there. Later
sessions take a click on Share, with no code.

A code is good for one mobile device, for two minutes. For a mobile device
that can't scan it, Copy the address copies the address that the code
holds. Whoever opens that first is paired, so send it only where nobody
else reads it.

**On an iPhone**, add the page to the Home Screen from Safari's Share
menu, perhaps under More, if you want to keep it: Safari forgets what a
page has kept, pairing included, once you haven't opened it for a week.
To Prospero the page on the Home Screen is another mobile device, which
needs a code of its own: scan one, tap Copy the code in Safari, and paste
it on the Home Screen's page. The page needs iOS 16 or later, and on
Android a browser that is up to date.

**Without Tailscale**, an HTTPS proxy of your own does as well, in front
of `http://127.0.0.1:8731`. So does ssh, with no HTTPS, from an Android
device with a terminal such as Termux, if this computer runs an ssh
server. Leave this running on the device, with your user name and this
computer's address in it, and give Prospero `http://localhost:8731` as
the address:

```
ssh -N -L 8731:127.0.0.1:8731 USER@COMPUTER
```

## What a mobile device may do

It shows the sessions that are shared, with their subagents while those
work and for some minutes after, and all that is in them. It can prompt
them, stop them and what they run in the background, pause them and let
them go on. It can answer the agent's questions, approve a plan, and
allow or deny what the agent asks, but it allows only what the session's
own commands could do without asking: what the sandbox holds
([The sandbox](help:permissions#the-sandbox)). A write outside the
folder, an MCP server or the desktop waits for you at the computer, and
the device says so. Nothing is allowed for good from a mobile device.

**Without the sandbox** a mobile device can't steer. In Bypass mode, or
where a session's commands run outside the sandbox, it can only read, stop
the agent, deny what it asks, and end the sharing. Turn Bypass off at the
computer, and the device can steer again.

**Messages only**, in the page's menu at the top right (⋮), makes each
turn's work one line, which a tap opens, as the button of that name does
in the window. The device keeps it for each session, and the window
doesn't follow.

Code wider than the screen scrolls sideways under a finger, and fades out
where there is more. **Wrap code**, in the same menu, wraps it instead,
in all sessions on that device.

A mobile device can't start sessions or share them, switch modes or
models, change settings, use a terminal, or open your files. The one
exception is a picture that a message of the session links, as in
`![The plot](plot.png)`: it shows, and a tap shows it whole, if it lies
in the session's folder.

**The dialog says what else to think of** before you share: what the
session's agent may do without asking that goes beyond its sandbox, such
as an MCP server you have allowed for good, and that it can message your
other sessions, which act on that as far as they may themselves.

## While it is shared

The session has a phone icon in the sidebar and in its bar, whose
tooltip says what mobile devices may do and which one is connected.

- What the agent asks waits longer for you, 10 minutes unless
  [`[mobile] ask_timeout`](settings:mobile#ask_timeout) says otherwise,
  and as you write an answer its time starts over. Then it is denied, or
  a question skipped, and the agent goes on without it, so that it isn't
  stuck until morning if you fall asleep. At 0 it waits until you answer,
  as it does where its own timeout in `[guard]` or `[desktop]` is 0.
  In Plan mode, questions and the plan itself always do.
- A notification at the computer tells of what waits as well
  ([`[ui] notify`](settings:ui#notify)), whether the session is open
  there or not.
- Closing the session at the computer only takes it from the window: it
  goes on, its background jobs too, until the sharing ends.
- This computer doesn't go to sleep by itself. Its display does, and
  closing a laptop's lid may still put it to sleep.
- Mobile devices reach the session only while Prospero runs. Closing the
  window asks whether to go on in the background, where it still does.
- Controlling the desktop, and subagents on other hosts, ask first even
  if you had allowed them for good.
- The page tells you what waits only while you look at it. The example
  plugin `ntfy`, which you build from Prospero's source, sends your
  mobile device a notification instead, with the beginning of what the
  agent asks. On ntfy.sh, whoever knows the topic's name can read that.

Only sessions that this computer runs itself can be shared, not those of
other hosts or of containers.

## Ending it

Pick Stop sharing with mobile in the session's menu, or end it from the
device. It also ends by itself once no mobile device has had the session
open for a day.

[Settings → Mobile](settings:mobile) lists the devices, each with a button
to rename it and one to unpair it. A mobile device that is unpaired gets
nothing more from here. If you have lost one and aren't at the computer,
this does it from any shell there, over ssh too:

```sh
prospero mobile revoke NAME
```

The device still has what you typed there and didn't send, until it is
paired again, or you tap Unpair in its own list of sessions.

## When a mobile device can't connect

[Settings → Mobile](settings:mobile) says what is wrong at this end.

- **Another program has the mobile port.** What has it gets what your
  mobile devices send, so Prospero serves none until it is gone, and marks
  the devices that may have been heard: unpair them, and pair them again.
  A command that the agent started before you set mobile devices up may be
  the one. Once there is an address, or a mobile device is paired,
  Prospero has that port for as long as it runs, and commands are kept
  from it ([Network](help:permissions#network)).
- **Another Prospero has it.** Of two on one computer, only one can
  serve mobile devices, at one port. Give the other a
  [`port`](settings:mobile#port) of its own. One with another state
  directory looks like any other program from here, so it brings the
  warning above, which a port of its own prevents too.
- **The device finds nothing at the address.** Check that Tailscale is on
  at both ends, that `tailscale serve status` names the port, and that
  this computer is awake.
- **This computer finds names no more, or only your work's**, with
  Tailscale and another VPN on at once: both want to answer for names.
  Run `tailscale set --accept-dns=false` here, which leaves that to the
  other. Mobile devices still find this computer.
- **The page asks to be paired again.** The device was unpaired, or its
  browser forgot the page: pair it anew, and unpair the old entry. Or
  another Prospero had the port for a while: once this one has it again,
  tap Try again.
