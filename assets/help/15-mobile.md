# Mobile

A mobile device can show sessions of this computer and steer them while
you are away from it: read the transcript as it grows, send prompts, stop
a turn, and answer what the agent asks. Its browser opens a page that
Prospero itself serves, so there is no app to install and no account to
make. No session is on a mobile device until you share it, and each is
shared by itself.

## Setting it up

Right-click a session in the sidebar and pick Share with mobile. The
first time, Prospero asks how your device gets to this computer. There
are two ways.

### On your own network

Your device and this computer are on the same Wi-Fi or local network, and
you trust it. Click Use my network, then scan the QR code with your
device's camera, open the page and give the device a name.

To set it up in the settings file instead:

```ini
[mobile]
listen = *
```

With `*`, Prospero listens at every address of this computer. To choose
one, put it there instead, such as `listen = 192.168.1.20`
([`listen`](settings:mobile#listen)). If the page doesn't open, see
whether this computer's firewall blocks Prospero.

This uses plain HTTP, without encryption. Anyone who can watch the
network's traffic can read what you share, and act as your device. That's
fine at home, but not on public Wi-Fi.

**To skip the QR code**, turn pairing off
([`pairing`](settings:mobile#pairing)):

```ini
[mobile]
listen = *
pairing = no
```

Any device on your network then only has to open
`http://192.168.1.20:8731`, with this computer's address in it. The
dialog shows that address, and Settings → Mobile does too. There is no
password: anyone who can reach that address can read the sessions you
share and tell their agents what to do. Never make it reachable from the
internet.

- With `*`, everyone on a VPN that this computer is on gets in too. Give
  one address in `listen` to avoid that.
- Commands of the agent's run on this computer, and those still need a
  paired key, so that an agent can't approve what it asks itself. But one
  that runs in a container or a virtual machine, or goes through a proxy
  or another computer, looks like any other device.

### From anywhere, with Tailscale

This is encrypted, and works away from home too. Tailscale is a private
network between your own devices, free for personal use.

1. Install Tailscale on this computer and on your device, and sign in to
   the same account on both.
2. Run this on this computer:

   ```sh
   tailscale serve --bg 8731
   ```

   It prints an address such as `https://mac.tailnet-name.ts.net`. The
   first time, it may print a link instead, where you turn HTTPS on. If
   that page offers Funnel too, leave it off: it would put the address on
   the open internet.
3. Pick Share with mobile and enter that address. Prospero keeps it as
   [`[mobile] url`](settings:mobile#url). If you set up your own network
   before, the dialog doesn't ask for it: enter it in the settings.
4. Scan the QR code with your device's camera, open the page and give the
   device a name.

The address stays, over restarts too, until you run `tailscale serve
reset`. On a Mac, take the app from Tailscale's own site, not the App
Store: Prospero can't keep the agent's commands away from the settings of
the App Store's ([Network](help:permissions#network)). The `tailscale`
command comes from its Settings, under CLI integration.

### Good to know

- Each device is paired once. After that, sharing a session takes one
  click.
- A code works for one device and for two minutes. If your device can't
  scan it, Copy the address gives you a link to open there. Whoever opens
  it first is paired, so don't send it where others can read it.
- **On an iPhone**, Safari forgets a page you haven't opened for a week,
  its pairing included. To keep it, add the page to the Home Screen from
  Safari's Share menu, perhaps under More. That counts as another device:
  scan a new code, tap Copy the code in Safari, and paste it in the page
  on the Home Screen.
- The page needs iOS 16 or later, or an up-to-date browser on Android.

### Other ways

An HTTPS proxy of your own works too, in front of
`http://127.0.0.1:8731`: enter its address as the `url`.

So does ssh, from an Android device with a terminal such as Termux. Run
this on the device, with your user name and this computer's address, and
use `http://localhost:8731` as the `url`:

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
the device says so. Nothing is allowed for good from a mobile device
under these limits.

**Without the sandbox** a mobile device can't steer. In Bypass mode, or
where a session's commands run outside the sandbox, it can only read, stop
the agent, deny what it asks, and end the sharing. Turn Bypass off at the
computer, and the device can steer again.

**To lift these limits**, set [`steer`](settings:mobile#steer):

```ini
[mobile]
steer = any
```

A mobile device can then steer every session you share, in Bypass mode
too, and allow whatever you could allow at the computer, each time it is
asked. Two answers hold longer, and the page says so: sending
credentials to a web include's address is allowed for good, and starting
a project's MCP servers for the session.

This is for when you run all of Prospero in a sandbox or a virtual
machine of your own. Without one, whoever has the device can do anything
on this computer that you can, and with pairing off, so can anyone who
reaches the address in `listen`. What a subagent on another host asks
can still be answered only at the computer.

**Messages only**, in the page's menu at the top right (⋮), makes each
turn's work one line, which a tap opens, as the button of that name does
in the window. The device keeps it for each session, and the window
doesn't follow.

Code wider than the screen scrolls sideways under a finger, and fades out
where there is more. **Wrap code**, in the same menu, wraps it instead,
in all sessions on that device.

**The theme** is the device's own, light or dark, and changes with it.
**Light** and **Dark**, below the list of sessions (☰), keep to one on that
device, and **System** follows it again. The text's size is there too.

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
  if you had allowed them for good, unless `steer` is `any`.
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
nothing more from here, unless pairing is off: then it still gets in from
your network, as any device does. If you have lost one and aren't at the computer,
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
- **The device finds nothing at an http:// address.** This computer's
  address may have changed: Settings → Mobile shows the one it has now.
  At a new address a device has to be paired again, so if this happens
  often, have your router always give this computer the same one. Also
  check that the device is on the same network, that this computer is
  awake, and that its firewall lets Prospero in. With one address in
  `listen`, check that it is still this computer's.
- **An http:// address with a name is refused.** Use the one with numbers
  that Settings → Mobile shows, or put the one with the name in `url`.
- **The device finds nothing at Tailscale's address.** Check that it is on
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
