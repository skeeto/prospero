# Remote and background hosts

A host quits as when a client asks it to, closing its endpoint and
removing its registration, on SIGTERM, SIGINT or SIGHUP, or on Windows
Ctrl+C or Ctrl+Break at its console.

A `[remote NAME]` section names a machine reached over ssh, and the
window's Settings adds one (Add remote..., also in the Hosts panel),
and its Hosts panel connects to it. Prospero there runs
as `prospero attach`, started over `ssh -T`, which starts a host that
outlives the ssh session. A link that breaks is taken up again from
where it was, and the host keeps a client's place for three hours. A
window closed with "Keep running in background" makes its own process
such a host, and keeps the state directory, so a later launch brings
that window back. On Windows, a WSL distro is a remote too, reached
through `wsl.exe -d DISTRO --cd ~ --exec /bin/sh -c ...` instead of
ssh: every installed distro is listed (`wsl.exe -l -q`) as a remote of
its own name, Docker Desktop's and Podman's left out, and listed
again as the registry key that WSL lists them in changes. A section
with `wsl = DISTRO` in place of `ssh` names one. A distro that is not
running starts when connected to, silent meanwhile: the link is kept
for up to two minutes while `wsl.exe -l --running -q` does not list
it, polled every two seconds, and its host must answer within the
usual 20 s of silence once it is listed. Deploying into a distro sends the
engine on `cat`'s input, as it has no scp, and records it as
`wsl:DISTRO`. A section with `exec` in place of `ssh` reaches the
machine by a command that runs another inside it, `docker exec -i NAME`
say, split into words as an MCP server's command is (no shell), then
`/bin/sh -c 'cd; ...'`; it deploys over `cat` as into WSL, records it
as `exec:COMMAND`, and fails for good on a container runtime's "No such
container", "is not running" or "executable file not found". A window
on a state directory that `prospero serve` hosts lists the sessions the
host holds and attaches to them.

A remote's `up` record carries its host's hello: `version`, `home`,
`cmds`, `caps`, and `pty: 0` when that host has no pseudoconsoles
(Windows before 10 version 1809), so that the window says why a
Terminal tab there cannot open before it tries. Open in editor on a
remote's file (ssh, WSL or a container) opens a Terminal tab of its
session there, through term.open's `edit` (cap `term.edit`, which an
older engine lacks: the window says to update it). The window sends
only its own settings, never its `$VISUAL` or `$EDITOR`, and only an
editor that runs in a terminal (`editorterm`): to a host of the same OS
family, as `hostwin` tells by its home, `[ui] editor_line`, else `[ui]
editor`, as written; to the other family `[ui] editor` by its known
name alone (`editorbare`: `nvim`, `emacs -nw`). With nothing sent the
engine there picks its own: its login shell's `$VISUAL` or `$EDITOR`,
else `vi` (Windows: `%VISUAL%`, `%EDITOR%`, `vi` on PATH). A window
editor on a file C10 maps here (a container's mount, a WSL distro's
share on Windows) still runs here (`filelocal`, `editorjumpfor`), and
Reveal still says "Its file is on another computer" for the rest.

An ssh remote's file (a GH_REMOTE host whose `[remote NAME] ssh` passes
`linkbad`; not WSL, `exec` or `ctr:`) opens here instead when the
window's editor reaches it over ssh itself (`farhost`, `farjump`):
`[ui] editor_remote` when set, in `editor_line`'s dialect plus `{host}`
(the ssh value as written, quoted like `{file}`), else a preset's own
address built from `sshdest` (`sshedithost`, `editaddr`): `scp://[user@]
host[:port]//abs` for the Vim family, Windows hosts included as
`scp://h//C:/x` but no IPv6; `/ssh:[user@]host[#port]:/abs` for Emacs
(TRAMP), IPv6 bracketed, no Windows hosts. Remote names reach the
editor's own scp or ssh, which hand them to a shell, so only a strict
path charset (letters, digits, blank, `/ . _ - + , = @ ~`, bytes
>= 0x80) and user and host names not starting with `-` are accepted;
anything else falls back to the Terminal tab (with `editor_remote` set,
its why shows). Edit plan on such a session's plan runs the same
command, waited for, from the home directory; once it exits, the plan
file is read again through the engine there (CMD_FILE `plan.md`, as
the Plan pane does; `PlanRead`), Approve held until the text is in,
asked again once the host is back if it drops. Where no editor here
reaches it (WSL, `exec`, a container, no address form) or the editor
runs in a terminal, and `editor_remote` is not set, Edit plan opens it
in a Terminal tab there instead, as Open in editor does (`plantab`,
`fileedittab`); `plantabsweep` reads it again the same way once that
editor is done, however its tab ended. The engine itself is
unchanged: `planresolve` reads `plan.md` from its own disk at approval
and tells the agent it was revised.

The window also makes containers for sessions (src/container.cpp),
with Docker or Podman, found on PATH or where their macOS installers
put them, and asked `version` at start: no configuration is needed.
Each is `prospero-NAME` (NAME `p-` and eight hex digits), labelled
`com.nullprogram.prospero=1` and `...owner=` a hash of the state
directory, so a test's state never sees another's. It is created with
`--init --entrypoint sleep IMAGE 2147483647`, `--network none` unless
asked, `/work` as its directory (a host folder bound there, else a
volume of its own, as Podman won't start in a missing working
directory, a folder copied into it with `cp` before it starts), and its
state directory here,
`STATE/containers/NAME/state`, bound at `/prospero/state` with a tmpfs
over its `run` so that the host's socket never lands on a shared
mount. Where this machine runs SELinux (`/sys/fs/selinux` exists, as on
RHEL, Rocky, AlmaLinux and Fedora), a container may write no bound
folder that isn't labelled for it, so the state and `/out` get `:Z`, a
label of that container's own, and a bound folder `:z`, which the
runtime relabels `container_file_t` once, shared, so that the user's own
programs and other containers still use it. `container.ini` beside it
keeps the image, workspace, network and the sessions last listed, for
the Trash while it is stopped. The window reaches it as the exec
remote `ctr:NAME`, `RUNTIME exec -i prospero-NAME`, deployed as any exec remote is, its model calls
relayed, and starts it first when it is stopped. Its Trash is the
window's: the last session there stops it (`stop -t 5`), restoring one
starts it, and Delete, emptying the Trash or the purge after the main
host's `trash_days` runs `rm -f -v` and removes its directory. Making,
starting and stopping run on threads of their own, their output in
`STATE/containers/run.err` when one fails.

Whatever `USER` the image names, every `exec` gives `-u`. Where root in
the container is the user here (Docker Desktop, rootless Docker, and
Podman unless `info` says it is rootful) that is `-u 0`. A rootful
daemon on Linux, where root there is root on the bound folders here,
gets this user's `UID:GID` instead, with `HOME=/prospero/home`, a tmpfs
of theirs, and the run tmpfs theirs too; a `/work` volume is given to
them (`exec -u 0 ... chown -R`) after it starts. The probe finds this
with `info --format` (`ctruser`) and passes it on as the runtime's
`user`, and `container.ini` keeps it, so a container keeps the user it
was made with.

An agent's subagent may run in a container of its own too: the task
tool's `image` (with `copy`, a folder copied into `/work`, though none
that holds the state directory, and `network`), offered while the
engine's runtime answers and a Linux
engine is here (src/hostlink.cpp). The runtime is found when the first
session that offers task opens, on a thread, and cached in
`STATE/containers/runtime` for the next start. An image not in
`[container] images`, or network access, asks the user first, with an
"always" for that image in the session's tree. Each container is
`prospero-t-XXXXXXXX`, labelled `...task=1` too and not among the
window's own containers, with `-v OUT:/out`, OUT a folder in the
parent's scratch directory, which the report names when the subagent
left files there. The engine makes it on a thread while the link waits
in connecting, reaches it as an exec link, deploying its engine over
`cat`, and removes it (`rm -f -v`) once its subagent ends and the link
closes, or at once when the call is cancelled first. Quitting waits
for that. With no network, its subagent starts in Bypass mode (`new`'s
`task.bypass`). The parent's `task.host` record names the container
(`ctr`), and a window whose parent runs in its engine reaches it as
the host `ctr:t-XXXXXXXX`, by exec from its `container.ini`, while it
is there: listed under the runtime, offered for no new session, let go
once its link goes down. Before the container's directory is removed,
its sessions are copied to `STATE/sessions`, their first record without
`remote`, so that they list as subagents of the parent here, and a
`relist` record tells clients to list them (as one does when a turn
begins or ends, or a job ends, in a session that no client has open, or
that its last client left, and as that one leaves it at work). An
engine's `t-` containers left by a crash are removed when the runtime is
found next (their sessions kept too), as is any container of its owner
named `prospero-t-`. `[container] subagents = no` turns it off.

A remote machine needs an engine built for its platform, which
`prospero deploy` uploads with scp to `~/.prospero` there, as
`engine-PROTO-VERSION-OS-ARCH`, verifies it by its SHA-256, and
records where it went, for connecting. Connecting deploys one by
itself when the machine has none, or one of another protocol (`deploy
= auto`, the default); with `deploy = ask` in its section, a failed
connection offers Deploy engine in the Hosts pane instead. A deploy
that fails says why in a toast, in the Sessions or Hosts pane, where
it began. Engines come
from the `engines` directory next to the executable, or when it has
none for the platform, the one beside the default `prospero.ini`, named
`prospero-engine-VERSION-OS-ARCH`, or are the executable itself when it
is built for that platform. An itch.io build carries every engine
built in, used when neither directory has one: it extracts it into the
state directory's `deploy/engines`, and deploys it from there. `tools/engines.py` builds them: macOS
arm64, Windows x86-64 and i686, and Linux aarch64 and x86-64 (static,
in the Docker image with `--docker`, or else on a Linux host given
with `--linux HOST`, else left out), and 32-bit Arm Linux as `armv6`
(static, only with `--docker`), which every 32-bit Arm kernel from
ARMv6 up (`armv6l`, `armv7l`, `armv8l`) gets: the original Raspberry
Pi and later ones on 32-bit systems. FreeBSD, for which none is built,
gets Linux's engine of its machine, to run under its Linux binary
compatibility (`linux_enable="YES"`), the engine being static; a deploy
there that cannot run it says how to turn that on.
A remote whose engine is older than this program shows the operations
it lacks disabled, and a host's menu has Update engine, which deploys
this version's engine there and reconnects to it once nothing runs.
Its sessions' model picker lists the models of the remote's own
configuration, and its own `[plugin]` sections judge its sessions'
tool calls, with modules on that machine (the Plugins pane shows them
while one of its sessions is shown, and the Debug pane debugs them
there); a thin one also runs the plugins this computer delivers
(below). `list = connected` leaves a remote
out of the sidebar until it is connected.

The agent's task tool may start a subagent on a remote (one reached by
`exec` included, as `via = exec`), or on Windows in a WSL distro, by its
name (`host`), with `cwd` there. The parent's engine links to it as the
window would, with `new {task}`, so this works with no window too: the
subagent is a session there, under that host's configuration, tools and
asks, in Plan mode if its parent plans and else Build, with that host's
role and model (the call's, the role's, the parent's ENDPOINT/MODEL if
it has that endpoint, else its default). Its commands have no more of
the network than its parent's have, whatever limits those (`[sandbox]`,
the shell's section, a role, the Permissions pane), and follow a change
of that as they do here (`docs/configuration.md`, "The sandbox"). Only a
sandbox holds them to it, so there they then run in one even under `mode
= off`, or are refused where that host has none. The parent's engine
says it in `new {task: {network}}` and `task.network`, and starts no
subagent of a session so limited on an engine before 0.27.0, which would
ignore it. The rest of `[sandbox]` is that host's own. In a distro it
starts in the parent's directory as the distro sees it, under `/mnt`;
over ssh in its home. It writes its report in its log (`task.report`),
and the parent's call ends with it. The window reaches the subagent by
the same name, nests it under its parent, and answers its asks; with no
window to show it, they are denied at their deadline. `subagents = no`
leaves a remote out. Deploys to one destination take turns, so the
window and an engine never upload over each other.

A desktop helper there for the platform,
`prospero-desktop-VERSION-OS-ARCH`, goes too, as
`desktop-PROTO-VERSION-OS-ARCH` beside the engine, where the engine
looks for it first; with the executable itself as the engine, its own
`prospero-desktop` goes. An engine that is its own helper, a Windows
one or this executable built from source on Linux, gets none. `tools/engines.py` builds the Linux helpers beside their
engines. The engine works without a helper, so one
that cannot be put there, or does not run there, is only a warning.

An engine whose own configuration has no `[endpoint]` with a real URL
is thin: it uses the models of the clients connected to it. A client
that knows the `relay` cap sends `relay.offer` with its offer, the
settings of its endpoints (kind, timeouts, retry budget, the model ids
it knows) and `[model]` sections (each flattened through `like`, with
the id it sends), its defaults, whether it searches,
its `[sandbox] mode` and `network` (but to a container) and its machine
name, but
never a URL, key or `max_*` setting. The
thin engine keeps up to eight offers, a gone client's too, as layers
of its configuration under the user's file, each endpoint at
`relay://NAME` (`relay+KIND://NAME` for another kind than openai:
`relay+anthropic://`, `relay+responses://`, `relay+chatgpt://`,
`relay+copilot://`). A model
call to one of them goes back as `relay` records, part by part as the
host makes room, to a client that offers that endpoint with that kind:
the session's last, else the newest whose listing has the model, else
the newest (a server may take names it does not list). The client's own
engine makes it (`relay.call`), admitted in line with its own
sessions, at the API's paths alone, with its own key or, for kind
chatgpt or copilot, its own sign-in (so a thin engine uses the
subscription of the computer that relays for it, and needs no sign-in
of its own), and answers with `relay.data`. For kind copilot the thin
engine names the API by the path (`v1/chat/completions`,
`v1/responses`, `v1/messages`), and says in the call's `initiator`
(`user` or `agent`) and `interaction` (`conversation-agent`,
`-subagent` or `-compaction`) who began it, which the relaying engine
passes on to Copilot, with nothing else in those fields. A
turn's body goes as a delta against the session's last one to the
same client, deflated when that is smaller. With no client to relay,
the session waits in state `relay` for at most the endpoint's
`slow_retry_budget`; a lost client's call is sent again if nothing
showed yet, and otherwise the turn goes on from what showed. A
hostlink offers its parent's models only for the subagents it
started, by a token sent in `new {task}`. With `[web] search` unset, a
thin engine's `web_search` goes the same way, as a call to the path
`search`, which the client's engine runs with its own `[web]`. With
no `[sandbox] mode` of its own, a thin engine sandboxes its commands
as strictly as the clients connected now ask, and a session's as its
last relaying client asked too (`docs/configuration.md`, "The
sandbox"), and with no `network` of its own denies them what any of
those does; a change is a `config` record. A thin
engine offers nothing, so relays never chain, and `prospero connect`
does not relay.

The offer also lists the user's own skills that the client's engine
shares (`skills`: name, description, hidden), as `[skills] share`
says: from absolute `[skills] paths` of the user's own file,
`--skillsdir`, the configuration's `skills` and the four under `~`,
filtered by `disabled` and `hidden`, never a project's nor `prospero`;
a hostlink's offer has none of the user's alone, and none for a
container with no network (nor does the window's offer to such a
container). A thin session lists, below its own skills, those of one
offer in its scope: one connected before one away, then the session's
last relaying client, then the newest; the `skills` reply names that
client as `from`. A use fetches `skill/NAME` (GET, no endpoint) from
the client that listed it, retried once if lost. The client's engine
answers with the skill's package, JSON `{name, files: [{path, text |
data}], cut?}`: every file under its folder but dot-names, links and
special files, sorted, `SKILL.md` first, each as text if valid UTF-8
without NUL, else base64 `data`; past 2 MiB as encoded, `SKILL.md`
alone with `cut`. The thin engine checks every path (relative, at most
8 parts and 200 bytes, no empty, `.`-led, `\`, `:` or control
character, none twice ignoring case, nor a file also a folder; on
Windows no device names nor a part ending in a dot or space) and
copies it to `sessions/SID/skills/NAME/HASH16`, the first 16 hex
digits of the SHA-256 of each path, NUL, length, NUL, bytes: a folder
per version, made under a temporary name and renamed, reused if
there, never changed, the two newest kept; files starting `#!` or
ELF are 0700, the rest 0600. The skill tool waits for its fetch.
`skill.fetch {sid, name, args}` (cap `skill.fetch`) replies once the
copy is current, late, so a host waits for it apart from its in-order
replies (as for `config.get {refresh}`); `prompt {skill}` for a relayed
skill uses the session's last copy, and fails without one. A plugin's
skill (`plugin` in the `skills` reply) goes the same way on any engine:
its `skill.fetch` asks the plugin for its text for `args`, what the user
typed after /NAME, and replies once it is there, or says why not; the
prompt that comes next takes the text, once, its own `text` being those
args. In a worktree session whose worktree isn't there yet, the plugin
is asked once it is made. `cancel` ends the fetches of a session that
wait, with the error "stopped", as `stop` does every session's, and a
`cut` is refused while one waits. A skill of the user's alone is served
only when part 0 of its call says `invoked`, which the window adds,
never from the remote's record, while that session's `skill.fetch` of
that skill waits: the window vouches for the user's own /NAME.
`relay.call` carries only the keys of a call, so that a remote can name
neither the command nor anything else.

The offer also delivers the plugins of the user's own file that are on
and don't say `remote = no` (`plugins`, at most 64, 1 MiB of manifests
and settings in all): each with its name, its module's `sha256` and
`size`, its manifest's text, whether it exports a judge (`judge`) and
takes records (`observe`), its non-secret settings as init's `config`,
the names of its secret settings that are set (`secrets`), never their
values, its `fuel`, `timeout`, `tool_timeout` (microseconds) and
`hosts` (those its requests may reach: its `url` settings', then its
manifest's), which of its skills `[skills]` turns off or makes the user's
alone there (`skills_off`, `skills_hidden`), which holds here too, its
`memory` if that is set (else it has its manifest's, or the default of
the engine that runs it), and `net`, 0 for a host with no network (a container without one:
the window's offer says so, and a hostlink's). A module the client's
engine can't read, or one past 8 MiB, goes with `problem` instead of its
hash, and fails closed there. A thin engine takes one plugin of each
name, ignoring case, and none of a name its own file's sections have: of
the clients connected, the first to offer it, else of those gone. It
runs them as
its own but for their grants: no folders but its own,
`plugins/data/NAME@MACHINE`, and requests only through the client. One
with work of its own (`prospero_service`) does that on every engine that
runs it, for the sessions there; its calls that fail while its client is
away come ever less often, and the next at once when that is back. A
module not kept in its `plugins/delivered/SHA.wasm` it fetches with
`plugin/NAME/SHA` (GET, no endpoint) from that client, at most 8 MiB,
retried once if lost and within two minutes, and keeps it once its
size and hash match; meanwhile the plugin is `fetching`, and the
judgments, tool calls and skills' calls it would take wait in its queue,
each until its deadline. A failed fetch fails the plugin closed, tried
again at the client's next offer. The client's engine serves the module
whose hash its offer gave, from its file, checking the hash again ("its
module changed there: a new offer follows"), and nothing for a plugin
it doesn't deliver. A delivered plugin's request goes as
`plugin/NAME/http` (POST, no endpoint) to the client that delivered
it, its body the request's JSON as `{"request": ...}`, a newline, and
the request's body. The client's engine checks it as its own would be, and that it goes to
one of those `hosts`, which its own needn't, since any request may be
the remote's own rather than the plugin's; puts in its secrets, makes it,
and sends the response back as it comes, with the secrets taken out
of the head, the body (holding back the last bytes a secret could
begin with until more comes) and the end's text; a host with no
network gets none, refused by the window and by a hostlink too. A
plugin's `agent_http_open` on a thin engine reads through the client
as its `web_fetch` does (`fetch`), a redirect on the same host
followed the same way.

The offer also lists the client's engine's MCP servers (`mcp`, at most
64): each enabled `[mcp NAME]` of its configuration, by `command` or
`url`, whose section has no `remote = no` and whose name is of
`[A-Za-z0-9._-]`, never a project's, nor any from a thin engine, nor to
a host with no network (the window strips them, as a hostlink offers
none). Each goes with its `description`, `lazy` if it starts lazily
there, `trust` if trusted there, and its `timeout` and
`startup_timeout` in seconds, never its command, URL or secrets. The
thin engine's layer defines each as `[mcp NAME]` at
`url = relay://mcp/NAME`, its timeouts 15 seconds longer, so that the
client's, with its reason, comes first; a section of the thin engine's
own file that defines the name (`command` or `url`) wins whole, and
one that defines neither adjusts it. Its client talks to it as to a
Streamable HTTP server, each JSON-RPC message a call to `mcp/NAME`
(POST, no endpoint) to the client chosen at its start: the one it ran
on last if that still offers it, else the newest offer; none gives
"no computer connected now offers it", and a client gone for good
fails the servers it ran, to start elsewhere at their next use. Its
tools' origin is `relay:MACHINE`, so a tool listed from one computer's
server does not run on another's, and an Always covers that computer's
alone. The thin engine asks about each call as for its own servers,
unless the offer said `trust`, or its own file's section does; Sign in
there says to sign in on the client. The client's engine answers
`initialize` (its instructions first saying where the tools run),
`tools/list` (its kept tools, in pages of a MiB) and `ping` itself,
from its own instance of the server, started as its Settings page
would and kept up ten minutes past each message; passes `tools/call`
of a kept, listed tool on to it, with its own `timeout`; takes
notifications with 202; and refuses other methods (-32601). A cancel
reaches the server as `notifications/cancelled`.
