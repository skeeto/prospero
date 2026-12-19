# MCP servers

An MCP server gives the agent more tools: a program that speaks the
Model Context Protocol over its standard input and output, or a
service reached over HTTP. Its tools are offered beside the built-in
ones, each named `mcp__SERVER__TOOL`, and a session's first request
waits for its servers to start ("starting MCP servers"), at most each
one's `startup_timeout`. A lazy server waits instead until the agent
opens it: see [Lazy servers](help:mcp#lazy-servers).

## Configuring one

Each is a section, `[mcp NAME]`, with either a `command` or a `url`:

    [mcp stars]
    command = uv run tools/starsmcp.py
    cwd = ~/src/StarsVM
    startup_timeout = 120

    [mcp docs]
    url = https://mcp.example.com/mcp

A command is split into words at blanks, with `'...'` or `"..."`
quoting, and runs without a shell. Begin it with `'`, never `"`, which
would quote the whole value. It runs in the session's folder unless
`cwd` says otherwise, with `env.NAME` adding to its environment. Its
standard error goes to a log in the state directory, whose last lines
explain a failure. A program starts for the sessions that use it and
stops a minute after the last one has gone; one that crashes starts
again at the next call.

`tools` keeps only some of a server's tools, read left to right: a
name keeps a tool, `-NAME` leaves one out, and a list that begins with
`-NAME` starts from all of them, as `tools = -delete -move` does.
`enabled = no` leaves the server out, and `timeout` limits each call. A role with a tools list gets MCP
tools only by naming them: `mcp__NAME` for all of a server's, or
`mcp__NAME__TOOL`. Subagents get their parent's.

An included file may give a server by its `url`, but not its
`command`, `cwd` or `env.NAME`, which run programs, nor `trust = yes`,
nor change a server your own file gives the `url` or `command` of. Your
file may add to an included server, such as its `token` or
`trust = yes`. When a web include gives the url, what would go there
waits for your approval: see
[Approving web includes' urls](help:config#approving-web-includes-urls).

## Lazy servers

Each server's tools cost a request their whole descriptions, used or
not. With `lazy = yes` in its section, or `[tools] mcp_lazy = yes` for
every server whose section doesn't say, a server stays stopped and its
tools out of sessions. The agent's prompt lists such servers instead,
each by its name and its `description`, one line:

    [mcp tracker]
    url = https://tracker.example.com/mcp
    lazy = yes
    description = The team's issue tracker: issues, comments, milestones

When a task needs one, the agent calls `open_mcp_server` with its
name: the server starts, the call waits for it as a first request
would, and its tools join the session from then on, the result naming
them with the server's instructions. Nothing ever closes it for that
session. A Stop while it starts ends the call, the server not opened. If
the list changes during a session, a server added, described anew or
turned off, the agent hears of it before its next request.

On Anthropic's API, the new tools are defined in the conversation
where they joined, so the cached prompt before them still serves (a
model's `inline_tools` setting says where); elsewhere, the request
after an open rewrites the cache once.

A role that names the server (`mcp__NAME` or `mcp__NAME__TOOL`) has it
from the start, as if not lazy. Subagents have the servers their
parent opened, as far as their role allows. A summary keeps opened
servers open, and a rewind to before an open undoes it. A project's
server is still approved before the session's first request, so an
open never stops to ask about it.

## Asks

A call asks you first, as a write does, showing the server, the tool
and its arguments, unless the section says `trust = yes` or the
session is in Bypass mode. "Always allow SERVER" allows every tool of
that server for the rest of the session and its subagents, or, for a
server over HTTP, until its url changes. A project's server also offers "Trust SERVER in this project", which
allows its tools in later sessions too, until the `.mcp.json` changes
its definition. In Plan mode, only tools
the server marks read-only may run. See
[Permissions and asks](help:permissions).

## A project's servers

A `.mcp.json` in the session's folder, or in a folder above it up to
the repository's root, names servers as Claude Code's does:

    {"mcpServers": {
      "stars": {"command": "uv", "args": ["run", "tools/starsmcp.py"]},
      "web": {"type": "http", "url": "https://example.com/mcp",
              "headers": {"Authorization": "Bearer ${WEB_TOKEN}"}}}}

`${VAR}` and `${VAR:-default}` take values from the environment. A
program runs in the folder of the `.mcp.json` that names it. A
section of your own by the same name, with a `command` or a `url`,
wins.

A section with neither only adjusts projects' servers of its name, in
every project: its `tools`, `enabled`, `timeout`,
`startup_timeout`, `lazy` and `description` apply to them, so
`enabled = no` leaves them out
without asking, and nothing else does. A project chooses where its
servers run and what they are sent, so such a section never gives
them `trust`, a `token`, headers, `cwd`, `env.NAME` or a sign-in's
client, which are warned about in Diagnostics:

    [mcp web]
    tools = -delete

Since such a file comes with the project, a session asks before it
starts any of them: "Start the MCP servers of PATH?", listing each
one's command or URL. Allow covers the session, and "Always for this
project" covers the project until a server's definition changes.
Starting a server is not using it: its calls still ask, as above.
A session nobody is watching (`prospero run`) does not start them, and
says so. A session reads the file once, as it starts.

## Signing in

A server over HTTP may want a token. `token = env:NAME` sends one from
the environment, and `header.NAME` sends other headers. A server that
wants you to sign in fails, saying so, until you do: in Settings, on
the server's page, **Sign in** opens the browser at the server's own
sign-in, which then comes back to Prospero. Without a window,
`prospero mcp auth NAME` prints the address to visit in a browser on
the same machine.

The tokens are kept in the state directory, readable only by you, sent
only to that server's URL, and refreshed as they expire. **Sign out**
(or `prospero mcp logout NAME`) forgets them. A server that does not
register clients itself needs `client_id`, and perhaps
`client_secret`, from its provider; `scope` asks for particular
scopes. Prospero registers under the name "Prospero" unless
`client_name` says otherwise, for a server that admits clients by
name. If that client was registered with one address for the
browser to come back to, set it as `redirect_uri`, such as
`http://127.0.0.1:19876/callback`: Prospero then listens on that port
and path rather than on one the system picks.

The page also shows whether a server is running and with how many
tools, or why it failed; **Restart** starts it again.

## On a remote

A remote with no models of its own, which uses this computer's, can
use the servers here too
([Hosts](help:hosts#a-remote-with-no-models-of-its-own)): every one that is on
and whose section doesn't say `remote = no`, never a project's. Each
runs here, with the sign-in and approvals here, and the remote's
sessions call it through this computer, asking about each call there
("MCP NAME on THIS-COMPUTER"), unless it says `trust = yes` here. To
sign in to one, do it here: Sign in on the remote says so.

## Its tools

A server's page in Settings lists its tools, each with whether it is
read-only and what it says it does, its parameters in the tooltip.
Unticking one writes it to `tools` as `-NAME` in your own file, and
ticking it again takes it out; once all are ticked the key goes. When
`tools` lists the tools to keep instead, ticking adds a name and
unticking takes it away, and the last one stays: to leave the whole
server out, set `enabled = no`. A tool whose name a list can't hold,
with blanks or commas, is always offered.

The list is the server's as it last started: a server that changes
its tools while running shows the change after **Restart**. A server
that is not running shows its last list; one that never started has
**List tools**, which starts it now. A project's servers show under
"In projects" while a session runs one, and their page writes a
section that only adjusts them. Without a window, `prospero mcp tools
NAME` prints a server's tools, starting it if it must.

A tool left out while a session runs is still declared to it, which
keeps its cached prompt, but each call is refused, even under
`trust = yes` or in Bypass mode. One ticked again joins open sessions
at their next request.
