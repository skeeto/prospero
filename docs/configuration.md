# Configuration

Prospero reads one INI file, `$XDG_CONFIG_HOME/prospero/prospero.ini`,
which defaults to `~/.config/prospero/prospero.ini`. On Windows, home
is `%HOME%`, else `%USERPROFILE%`, so that Prospero started from
Explorer finds the same files as from a shell that sets HOME, and
`%APPDATA%\prospero\prospero.ini` is used only while there is none
under home. With no file, nothing is configured, and none is written
until a setting is first saved, which writes the file from its
built-in copy ([assets/prospero.ini](../assets/prospero.ini)). The copy
sets nothing, and documents every section and key: `[endpoint NAME]`,
`[model NAME]`, `[role NAME]`, `[guard]`, `[sandbox]`, `[tools]`, `[instructions]`,
`[skills]`, `[sessions]`, `[ui]`, `[desktop]`, `[host]`, `[mobile]`,
`[remote NAME]`, `[command NAME]` and `[container]`. Changes take effect while it
runs. An unknown key or a bad value is reported in the diagnostics,
and a bad value falls back to its default: nothing in the file keeps
Prospero from starting. The settings window edits the file a line at a
time, and its Open in editor opens the whole file in your editor, read
again once the editor exits. That editor, `[ui] editor`, must open a
window of its own for the configuration file and drafts; the Files
pane's Open in editor, and Edit plan, run one that runs in a terminal (`vim`,
`nano`, `emacs -nw`) in a Terminal tab instead, on Linux and macOS
through the login shell (on Windows, found on PATH and run by cmd.exe),
where a profile can test `PROSPERO_TAB` (`edit` there, `run` in a tab
running a command) to skip what would keep the editor or command from
starting, such as `exec tmux`. An ssh remote's file and plan open in
it here when it reaches them over ssh itself (`gvim -f` by `scp://`,
`emacsclient` by `/ssh:`), or in `[ui] editor_remote`'s command, which
takes `editor_line`'s `{file}`, `{line}` and `{col}` and the remote's
ssh destination as `{host}`.

The agent can change the file too, through Prospero's own skill (see
Skills). A write or edit of the file, or of a local file it includes,
asks every time, with no "always", even inside an allowed directory
(Bypass mode aside), unless the file itself is granted for writes in
the Permissions pane; once written, the configuration is read again at
once, the agent is told of any problem in what it wrote, and the
window takes up the change.

API keys never go in the file: `key = env:NAME` reads one from the
environment when it is needed, and `key = file:PATH` from a file
holding just the key, for an engine whose environment you cannot set,
such as one on a remote host or in WSL (its own configuration names a
file there). Above the first section, `include = ` adds a shared file,
such as a team's endpoints and models, whose settings this file can
override. An include may be a path or an http or https URL, which is
fetched at startup, cached, and refreshed in the background, and may
be pinned to a SHA-256. Nothing in an included file can make Prospero
run a command, or let the agent act without asking: its plaintext
secrets and `file:` secrets, `[remote]`, `[container]`, `[sandbox]`,
`[plugin]` and `[desktop]` settings, an
`[mcp]` section's `command`, `cwd`, `env.NAME` and `trust = yes`,
`[web] ask = no`, `[tools] path_prepend` and `path_append`, a
`[tools] shell` other than a keyword (`auto`, `sh`, `powershell`,
`cmd`, and `bash` except on Windows),
`[tools] shells` and `git`, a `[shell]` section that your own file has
no header for, every `[command]` setting, and
`[ui] editor`, `editor_line`, `editor_remote` and `terminal` are
ignored. It may define an MCP server by its url, and `[web]`, but
cannot change a server your own file gives the `url` or `command` of,
nor a `[web]` whose `search` or `url` your file sets. Your file may add
to an included section instead, such as `key = file:PATH` for an
included endpoint, or a `token` for an included MCP server.
Its `env:NAME` values are read from your environment, as yours are.

A file included by URL can change at any time, so a url it gives an
`[endpoint]` or `[mcp]` section gets nothing of yours until you approve
it for that url, as a cookie goes only to its site: any `env:NAME` the
section's `key`, `token`, `client_secret` or `header.NAME` takes, from
either file, a secret or header your own file adds there, and an MCP
server's `trust = yes`. Until then Prospero does not contact the url.
A session about to use it asks once, listing each url and what would
go there; allowing holds for good, for every session, and answers the
other sessions waiting on it. The section's page in Settings has
Approve, and `prospero approve` lists what waits (`prospero approve
URL` approves it). An include that changes the url needs approving
again. Approvals are kept by the url's SHA-256 in the state
directory's `approvals.json`. A url from a local include or your own
file needs none, and Bypass mode does not approve them. A server whose certificate is not trusted fails the turn
at once, saying why, rather than being retried.

On macOS, Prospero started from Spotlight, the Finder or the Dock gets
launchd's environment, with a PATH of only the system's directories, so
it takes its login shell's environment instead: once, at start, `$SHELL
-l -i -c` printing `env`, as VS Code does, with
`PROSPERO_RESOLVING_ENVIRONMENT=1` so a profile can tell. A profile that
takes over five seconds is stopped, and the window keeps what it had.
Started from the Start menu or a desktop menu elsewhere, it has a
shorter PATH than a shell gives it. `[tools] path_prepend`
and `path_append` add directories, separated by `;`, before and after
it: for the agent's commands, its shell and ripgrep, and for what the
GUI runs itself, the editor and ssh. A change applies to the next
command, and for the editor and ssh once saved in the settings window
(or at the next start). A remote engine goes by its own machine's
configuration.

    [tools]
    path_prepend = ~/.local/bin; /opt/homebrew/bin

An endpoint's `url` is its base: chat requests go to
`URL/v1/chat/completions`, and its listing is `URL/v1/models`, with or
without the `/v1` in `url`. For a server or proxy with no `/v1` in its
paths, give the whole URL of its chat requests instead, and none is
added: with `url = https://proxy.example.com/auto/chat/completions`,
the listing is `https://proxy.example.com/auto/models`.

An endpoint speaks Anthropic's Messages API with `kind = anthropic`
(whose whole URL ends in `/messages` instead):

    [endpoint anthropic]
    kind = anthropic
    url = https://api.anthropic.com/
    key = env:ANTHROPIC_API_KEY

Its listing gives each model's context and output limits. Reasoning
goes back to the model verbatim with its signature, and the tools, the
system prompt and the conversation carry cache breakpoints, so cache
reads grow turn over turn. A `[model NAME]` section sets `thinking`
(adaptive by default), `thinking_display`, `effort` and `max_tokens`.

Tools that join a session after its first request (an MCP server ready
late, a tool turned on) are defined in the conversation where they
join, by the API's inline-tools beta, so the cache still reads all
that came before them. `[model NAME] inline_tools` says when: `auto`
(the default) at `api.anthropic.com`, directly or relayed by a
computer that connects to it, for the models known to take it,
`yes`, or `no`. Without it they are added to the tools, which rewrites
the cache once, and so is a model that refuses them, from then on.

`kind = responses` speaks OpenAI's Responses API (whose whole URL ends
in `/responses`), with its key, at OpenAI or at a server that serves
it, as llama-server does:

    [endpoint openai]
    kind = responses
    url = https://api.openai.com/v1
    key = env:OPENAI_API_KEY

Nothing is stored at the server: each request carries the whole
conversation, its reasoning going back encrypted as the server gave
it, so the prompt cache keeps hitting, with the session as its key.
`[model NAME] effort` sets the reasoning effort (`none` through
`xhigh`), and `max_tokens` the output's limit.

`kind = chatgpt` is the same API at ChatGPT's Codex backend, billed to
a ChatGPT subscription rather than by the token. It takes no key: you
sign in once with your ChatGPT account, on the endpoint's page in
Settings (Sign in), or with `prospero endpoint auth NAME`, which
prints the page to visit. The browser comes back to this computer at
`localhost:1455` (else 1457), as for OpenAI's own Codex CLI, so sign
in on the computer that runs the engine. The tokens are kept in the
state directory's `endpoints/auth`, readable only by you, refreshed as
they expire, and forgotten by Sign out or `prospero endpoint logout
NAME`. Its URL is filled in for you:

    [endpoint chatgpt]
    kind = chatgpt
    url = https://chatgpt.com/backend-api/codex/responses

The models are those your plan includes, such as `gpt-5-codex`. A
usage limit reached ends the turn, saying when it resets, rather than
waiting hours in retries, or moves to a `fallback` if the model has
one. In Settings, adding an endpoint asks its kind first, and fills in
the kind's URL; changing the kind later moves a URL that is still
another kind's own, but keeps one you typed.

`kind = copilot` is GitHub Copilot, billed to your Copilot plan
(Copilot Free included) by the tokens each request uses, at its
model's rates. An agent's tool steps, compactions and subagents count
like your own messages. It takes no key either: Sign in, or
`prospero endpoint auth NAME`, shows a code to enter at GitHub's page,
github.com/login/device, in any browser on any computer, so it suits
an engine over ssh as well. The token is kept as ChatGPT's is, refreshed
as it expires (when the app issues expiring tokens), and is forgotten
the same ways. Its URL is filled in:

    [endpoint copilot]
    kind = copilot
    url = https://api.githubcopilot.com

While the URL is that one, requests go to the API your account's
sign-in names (such as `api.individual.githubcopilot.com`); a URL you
typed is used as it is. Copilot serves each model by one of three
APIs, and Prospero speaks to each in the one its listing names:
Anthropic's Messages API for Claude, the Responses API for newer GPT
models, Chat Completions for the rest. On Chat Completions a model's
reasoning goes back to it as `reasoning_text` (unless its `reasoning`
setting says otherwise), and Gemini's reasoning state, which Copilot
sends as `reasoning_opaque`, goes back as it came: without it Gemini
loses track of its own work from one step to the next.

GitHub gives each app that signs in its own set of models. Prospero
signs in as its own GitHub app, which GitHub gives only its older
models (such as `gpt-4o`, `gpt-4o-mini` and `gpt-4.1`, as
`gpt-41-copilot`), not those of your plan's model picker. `client_id`
in the endpoint's section signs in as another OAuth app instead, at
your own risk: GitHub's terms are for you to weigh, and a token for
another app is kept apart, so changing it asks for a new sign-in. For
kind chatgpt it likewise replaces the Codex CLI's client.

Copilot may refuse a model with "not available for integrator", as it
takes requests for the product (the integration) of the app signed in
as, or of the request's `Copilot-Integration-Id`. `integration_id` in
the endpoint's section sends that header, naming the product, likewise
at your own risk. Prospero sends none of its own.

`kind = builtin` is the built-in model, Gemma 4 E2B, which Prospero's
desktop window runs itself, on this computer's processor. It has no
URL, and no key:

    [endpoint builtin]
    kind = builtin

Its file, 3.3 GB, is downloaded once, from Hugging Face, into the state
directory's `models` folder (the first-run card's Download, or the
endpoint's page in Settings), its SHA-256 checked. It is free and
private, but slow, and far less capable than a service's models: for
trying Prospero. It takes a processor with AVX2 (x86-64) or the dot
product instructions (arm64, every Apple processor), and 6 GB of
memory. The engine relays its calls to the window, as it relays a thin
remote's to this computer, so a session on it waits, paused, while no
window is open (Prospero in the background, or `prospero run`). It runs
one request at a time (`max_concurrent` is 1): another session's turn
waits in line, a thin remote's too. A thin remote is offered it as any
other endpoint here, and its calls come to this computer's engine, which
passes them to the window: its sessions run while the window is open. It takes no images. Its context window is 65536 tokens,
and the prompts of the last few sessions stay cached in memory, up to
2 GB, so each turn computes only what is new. A session on it, unless
its role or its caller names tools, gets only read, write, edit, shell,
grep and glob, which halves the prompt the model must read before it
answers, and its system prompt asks it to test its work before it
replies: a small model did best so in `tests/bench/starter`.

For an OpenAI-compatible server, `template.NAME = VALUE` in a
`[model NAME]` section is an argument of the model's chat template,
sent in `chat_template_kwargs` (as llama.cpp and vLLM take it): `true`
and `false` as booleans, numbers as numbers, and anything else, or
anything in quotes, as a string. A model is often run several ways,
such as thinking more or less, and `like = OTHER` makes a variant: a
model of its own name that takes OTHER's settings but those it sets
itself, and is sent to the server as OTHER (or as its own `id`), so
discovery, context limits and the places on a router are OTHER's:

    [model large]
    template.thinking = true

    [model large-quick]
    like = large
    template.reasoning_effort = 25

    [model large-deep]
    like = large
    template.reasoning_effort = 100

A variant is chosen as any model is, for a session, a role, a
fallback or a compactor.

`effort` works on an OpenAI-compatible server too. By default it goes
in the request's own `reasoning_effort` field, which llama.cpp and vLLM
pass on to the chat template, so `effort = high` is often all a model
needs. `effort_as` sends it elsewhere instead: `reasoning.effort`, as
OpenRouter takes it; `template.NAME`, an argument of the chat template;
or `none`. A template with words of its own takes them through
`effort_map`, as `EFFORT:VALUE` pairs, numbers sent as numbers. The
variants above, with effort:

    [model large]
    template.thinking = true
    effort_as = template.reasoning_effort
    effort_map = low:25 high:100

    [model large-quick]
    like = large
    effort = low

    [model large-deep]
    like = large
    effort = high

A `template.NAME` set by hand for the same argument (`reasoning_effort`,
or effort_as's NAME) wins over `effort`.

The effort list after the model list on the Prompt's status line, or
`/effort LEVEL`, picks a session's effort without a section, from its
next request, for the rest of the session and its subagents on the same
model. Its first item, Default, is the model's `effort`, else the top-level
one below, or none sent where there is neither, for the server's own; the rest are the levels the
endpoint takes: `low` to `max` on Anthropic, `none` to `xhigh` on the
Responses API, and on an OpenAI-compatible server effort_map's words,
else `none`, `low`, `medium` and `high`, each sent as `effort` would
send it. A pick the next model cannot carry goes back to Default.
Changing it mid-session can cost a cache miss, as Anthropic renders the
effort into the prompt.

A top-level `effort`, next to `model`, is the default for models whose
section sets no `effort` (nor one through `like`): a new session's
Default is that level, where its endpoint takes it, else none sent. A
model's own `effort` wins over it, and a pick wins over both.

A top-level `role` is the role a new session you start is in: the New
session dialog's Role starts at it (None still picks none), each
host's from its own configuration, and a session made without the
dialog, with no folder or by `prospero DIR`, and `prospero run`
without `-r` (`-r ''` for none) are in it too. Subagents, side chats
and imports are not. A name that is neither a `[role NAME]` nor a
built-in role (`explore`, `general`) is warned of, and sessions start
in none.

A role's `sandbox` (yes or no) and `network` (as `[sandbox] network`) say
how commands run in its sessions as they begin, as if the user had picked
them in the Permissions pane ("The sandbox", below), where each may be
changed at any time, back to what the configuration says too:

    [role offline]
    description = Works with no network
    tools = default -web_search -web_fetch -task
    network = none

A limited `network` turns the sandbox on, under `mode = off` too, since
nothing else holds commands to it. It limits commands alone: these
`tools` leave out the web tools and `task`, whose subagents would have
them, and name none of the user's MCP servers and commands, which keep
the network. `sandbox = no` counts for nothing under `mode = required`.
Changing the section is for new sessions: one begun, opened again or
forked, keeps what its log says.

A subagent's role only takes from what its parent's commands have, so
`sandbox = no` and `network = full` do nothing there, and a limit adds to
the parent's. The task tool tells the agent which roles have less of the
network. An included file's role likewise adds its limit to what the
configuration denies, with those two values ignored in it, and an
included file cannot make a role to which the user's own file gives
either of them the default `role`.

A role's `name` is shown over the agent's messages instead of Agent, in
the window and in an export. `kind = chat` makes the role's sessions
chats, for an agent that plays someone:

    [role miranda]
    name = Miranda
    kind = chat
    prompt_file = roles/miranda.md
    skills = roleplay

The window shows only the messages, each once it is whole, and dots
while one has been in the writing for half a second. A message written
before a tool call shows as the call begins. The work between messages
leaves no trace, but Messages only, on from the start in such a session,
shows everything when turned off. The system prompt says that the agent
chats, not that it codes, and leaves out the guidelines on code. It isn't
reminded to go on after a response that announces work, nor of its todo
list, and a turn may end with nothing more to say. Both keys are kept in
the session's record, so a session stays as it began. The task tool
doesn't offer the role. A role is of `kind = work` by default, and a
built-in one always.

A `[model NAME]` section applies wherever an endpoint lists NAME. Where
two endpoints list the same model, `[model ENDPOINT/MODEL]` sets it on
one of them only, each of its settings winning over `[model MODEL]`'s:

    [model large]
    template.thinking = true

    [model gpu/large]
    context = 32768

A variant of `large` on `gpu` takes the `gpu/large` settings too. A
variant with `like = gpu/large` is `gpu`'s alone: the model picker
offers it there only, and it takes those settings wherever it is used.
ENDPOINT must be a configured endpoint with a URL: otherwise the name
is a model's own, as for `Qwen/Qwen3-8B`.

`context` is the model's window in tokens, which the gauge shows and
compaction works from: it begins at the window less max(15%, 16384).
A server that reports no window needs it to compact before the server
refuses a prompt. Where the server reports one (Anthropic's listing, a
model llama.cpp has loaded), a smaller `context` caps it, so that a
model with a 1M window can compact as one with a 256k window would,
and a larger one changes nothing.

`price` is the model's price, for the cost estimate in a session's
Info: `INPUT OUTPUT [CACHE_READ [CACHE_WRITE]]`, in US dollars per
million tokens, in that order. An omitted cache read defaults to a
tenth of input, and an omitted cache write to a quarter more than input
(5-minute cache writes, as Anthropic and most others price them).
`price = 0` is free and `price = none` is unpriced. Unset, a request is
priced by these rules, the first that applies:

- an endpoint of kind `builtin` is free;
- kinds `chatgpt` and `copilot` have no price, since a plan pays for
  them;
- Anthropic's models have the list prices from
  platform.claude.com/docs/en/about-claude/pricing (fetched 2026-11-21),
  found by the model the response names, else by the id sent, on any
  endpoint: the id is lowercased, cut to what follows its last `/`, and
  stripped of a Bedrock region and `anthropic.` prefix, an `@` or `:`
  suffix, a `-vN` version and a `-YYYYMMDD` date, with `.` as `-`, so
  `us.anthropic.claude-sonnet-4-5-20250929-v1:0`,
  `claude-opus-4-1@20250805` and `anthropic/claude-opus-4.1` are all
  found;
- anything else has no price. A server on this machine is not assumed
  free, as it may be a proxy to a paid one.

The engine prices each request as it logs it, in whole millionths of
a dollar (`usage.microusd`), at the price its configuration gives the
model then; a thin remote's models take the price its relaying
computer offers. Haiku 5.5's higher price past 100,000 tokens of
prompt applies per request, and an Anthropic web search adds $0.01 a
search.

`assisted_by` is the name the agent credits the model by, in the
`Assisted-by: Prospero:NAME` trailer it ends its git commits with, and
in `PROSPERO_MODEL`, which the agent's commands and `[command]` tools
see beside the session's id in `PROSPERO_SESSION`. Unset, it is the
model the last response named, else the id sent, either cut after its
last `/` or `\` and without a `.gguf` suffix (llama.cpp answers with
its model's path). Set it where a server names the model wrongly, as
a proxy's alias does. `[tools] assisted_by = false` asks for no
trailer; the variables stay. When one of the agent's commands makes a
commit without the trailer, on the session folder's branch, its result
tells the agent how to amend it.

A default `model` that names no endpoint, with no `endpoint` set, goes
to the first endpoint whose listing has it. When others list it too, a
new session's note says which it went to; `model = ENDPOINT/MODEL`
chooses.

Sessions, their logs and the cache of URL includes live in the state
directory: `$XDG_STATE_HOME/prospero`, else `~/.local/state/prospero`.
On Windows, `%LOCALAPPDATA%\prospero`, where it used to be, is used
while there is none under home. On macOS and Linux no other account can
enter it (mode 0700): a new one is made that way, and the default one is
closed to others whenever Prospero starts. To share one on purpose, name
it with `--state` (`--statedir` for the window): one that is there keeps
its permissions.

At the start of a session the agent is given its instructions:
`AGENTS.md` next to the default configuration file (such as
`~/.config/prospero/AGENTS.md`), even when `-c` names another, then
the first of `AGENTS.md` or `CLAUDE.md` (`[instructions] files`) in
each directory from the root of the repository down to the working
directory, and more below it as the agent works there. A No folder
session has the one in its own folder, also one put there later, and
none from above it. None is read,
nor imported (`@PATH`), from the state directory, even by a link, but
for your own file where the configuration is kept there.

Memory is the agent's own, as Claude Code's auto memory is: for each
project, below `memory` in the state directory, a `MEMORY.md` index of
one line per memory, given to each new session in the project, and a
file for each, which the agent saves and forgets with its memory tool,
on its own judgment and when asked. Only that tool writes them: the
agent's write and edit, and command tools, are refused there without
asking, even in Bypass mode. A repository's worktrees share one. To remember something for every project on this machine, the
agent adds it to the user's own `AGENTS.md`, asking first.
`[memory] enabled = false` turns it off.

Skills are the same as in Claude Code and other harnesses: a directory
holding `SKILL.md`, whose frontmatter gives its `name` and
`description`, with any files it refers to beside it, perhaps below
folders that group skills, as Cursor allows. They are found in
`.claude/skills`, `.agents/skills`, `.cursor/skills` and
`.codex/skills` in each directory from the working directory up to the
root of the repository, then in `[skills] paths`, then in each
`--skillsdir DIR` given to `prospero`, `run`, `serve` or `attach` (as
many as wanted), then in `~/.config/prospero/skills`, then in the same
four under `~`; the nearest of a name wins, and one that is a link into
the state directory is left out. The user's own follow the
default configuration file, even when `-c` names another. The agent is told each
skill's name and description (up to 1024 bytes; when all of them pass
16 KB, the longest are cut evenly, to no less than 300 bytes each),
loads one with its skill tool, which
also lets it read the skill's directory, and hears of skills added or
changed as it works. `/NAME args` in the prompt box uses a skill
directly, and one with `disable-model-invocation: true` is for that
alone. `[skills] enabled = false` turns them off. Without editing a
`SKILL.md`, `[skills] hidden = NAME…` makes skills the user's alone in
the same way, and `[skills] disabled = NAME…` leaves them out
altogether, from the agent and from `/NAME`; each takes names
separated by blanks, and covers every skill of a name, so none further
away takes its place. Either may name `prospero`, or a plugin's skill
([below](#plugins)). A thin remote's
sessions also use the user's own skills of the computer relaying for
it (never a project's, nor `prospero`), copied there as used;
`[skills] share` says which: `yes` (the default), `no`, or names
separated by blanks. An include can only narrow it, as the user's own
file wins. See [remote.md](remote.md).

One skill is built in: `prospero`, Prospero's Help and every setting,
served by the engine itself, so that the agent can answer questions
about Prospero and change its settings. Its replies link Help topics
(`help:NAME#SECTION`), settings (`settings:KIND/NAME#KEY`) and panes
(`view:PANE`), which a click in the window opens. A skill of the
user's own named `prospero` replaces it, never a project's, and eval
sessions do without it.

## Color themes

A `[theme NAME]` section is a color theme of your own, which
`[ui] theme = NAME` or View → Theme picks. Its colors, `#rgb` or
`#rrggbb`, are laid over the built-in theme its `base` names, `dark`
(the default) or `light`, so it sets only those it changes. The
seed's `[theme NAME]` comment lists every key, by what it colors: the
panes, the transcript, code blocks, states, the terminal, and charts.
A chart (a `vega-lite` code block) colors its series in turn with
`chart_1` through `chart_10`, and a quantity runs from `chart_low` to
`chart_high`. The built-in themes' chart colors reach 3:1 against
the backgrounds charts are drawn on, `panel`, `tool_row`,
`user_message` and `ask_card` (WCAG 1.4.11), and differ from each
other. A diagram (a `mermaid` code block) is drawn in `text`,
`text_dim` and `panel`, its notes in yellow, the branches of a mindmap or
a git graph, the nodes of a Sankey diagram and the series of an XY chart
in the charts' colors, and a color its author asks for is a tint behind
text. As outlines, as the nodes of a Sankey diagram, and as the series of
an XY chart, that color and the yellow are mixed toward `text` until they
reach 3:1 there too.

## The sandbox

`[sandbox]` sets the system's sandbox around the agent's commands, in
every shell, foreground and background, and every program they start:
Seatbelt on macOS; on Linux bubblewrap if it works, else Landlock (ABI
2 or later); on Windows 11 (26100.9278 or later, or 26300.9550)
BaseContainer, and elsewhere on Windows none, so `required` refuses
every command.
It is on (`auto`) by default. Only the user's own file may set it,
never an included one.

A thin engine (a remote with no endpoint of its own, as deployed into
WSL or over ssh) whose own file sets no `mode` takes it from the
computers relaying its models (`docs/remote.md`): the strictest that
those connected now offer, and for a session's commands, also that of
the one that relayed its latest model call, even after it disconnects,
until a call goes through another. `network` travels too, limits added
up, and nothing else: `writable`, `services` and `bwrap` stay the thin
engine's own. Containers get none (a window's or a subagent's), so a
window container that mounts a folder of yours can still write that
repository's git hooks, unless its own file sets a mode. The Permissions
pane and the shells' errors name the computer a setting comes from; the
host's own `mode`, `off` too, takes its place, for a machine that cannot
sandbox, as its own `network` does, `full` too. When what a session's
commands get changes, the agent is told.

    [sandbox]
    mode     = auto          ; the default, or off, or required
    network  = full          ; the default, or external, localhost, none
    writable = ~/.ccache     ; more folders programs may write, shared
    services = docker        ; docker, tmux, display, editors,
                             ; tailscale, dbus, windows, xpc
    bwrap    = /opt/bin/bwrap ; Linux: if not /usr/bin/bwrap or /bin/bwrap

In Build mode programs write the workspace, the write grants, scratch,
the session's work folder, the temporary folders (unless `[guard] temp
= ask`), the repository's caches and `writable`'s folders, a linked
worktree's git folder, and the `.git` folder of a repository whose
subfolder the session works in; in Plan mode the plan file, scratch,
temp and the repository's caches; in
Bypass anywhere. They never write denied paths or Prospero's state
directory (but the session's work folder), and but in
Bypass never Prospero's configuration files (unless granted), git's
control files (`config`, `config.worktree`, `commondir`, even before
it exists, `hooks/`, `info/`, the same in the git folder of each
submodule there is, a submodule's own too, and of each repository that
the project's index names, other worktrees' admin
folders, a linked worktree's `.git` file), nor other sessions'
worktrees and scratch; renaming a folder that holds one is refused too.
Where one of these is a link, what it leads to is held, and on macOS
the link.
So `git submodule update` fails for a submodule that is already there,
as it writes the submodule's `config` even when nothing changes; `git
submodule foreach 'git fetch && git checkout $sha1'` does its work
without. In a submodule with a `.git` folder of its own, `git config`
and `git remote add` fail, and it can't be moved or deleted. Any other
repository in the workspace, such as a clone in a folder of them, is
open to programs, as `git init` and `git clone` need. Past about 500
submodules all of `.git/modules` is refused, and with it commits in
them; past 100 other repositories that the index names, the rest are
only watched, as follows.

git goes into the repositories that the index names by itself, for a
`git status` too, and runs what their `config` and `hooks/` say. A
program can still make a new one there, lead a submodule's `.git` file
to one, or make the git folder of a submodule that isn't cloned yet:
where one would run a program that it did not before, the command's
result tells the agent to tell you. Look at what it names before
running git: nothing stops git from running it. The same goes for the
`.git` file of another linked worktree in the workspace, led to a new
repository, and for a stopped rebase, where a program added an `exec`
line to what `git rebase --continue` has to do; an agent's own `git
rebase --exec` that stops is reported so too. They read anything
but denied paths, the state directory (but the session's own records,
plan files and memory) and `file:` secrets' files. Prospero's sockets,
and ssh to this computer (macOS, though not by its IPv4 address written
as IPv6, `::ffff:192.0.2.1`), are hidden in every mode; docker
(colima, lima, orbstack, podman), tmux (screen, zellij), the display
(X11, Wayland) and editors' remote control (VS Code, nvim, emacs,
kitty, wezterm) are hidden unless `services` names them; so is WSL's
interop (`windows`), through which a Windows program, `cmd.exe` or
`powershell.exe` or a copy of one, would start on the Windows side,
unsandboxed: `/init` is denied and `/run/WSL` hidden, and `wslpath`
goes with them. On macOS so is what the system starts outside the
sandbox for a program that asks (`xpc`): an app's agents and extensions,
Xcode's simulators (`simctl`), and every XPC service, since one in an
app a command made could be named as any of Apple's, and it runs with
your files and network. Metal's compiler is one, so programs that
compile shaders as they run fail, as does what uses WebKit, hardware
video (VideoToolbox: ffmpeg's software codecs work) and AVFoundation's
decoding, and `say -o` writes an empty file. `services = xpc` lets them
all, and with them a command that means to get out; it counts only where
`network` is `full`.

setuid programs, sudo among them, fail in every mode; `mode = off` is
for a machine where the agent needs them, and a `[shell NAME]` with
`sandbox = no` for a session that needs them a while: its commands run
unsandboxed under `auto` (refused under `required`), only once the user
switches the session to it, since `[tools] shells` leaves such a shell
out with a warning; a subagent starts in its parent's shell, so a
session in one gives its subagents the same. A sandbox that fails to start
fails the command (exit 126), in `auto` as in `required`: only the
configuration chooses to run unsandboxed. `required` refuses every
command where there is none, and the shell tool's description tells
the agent so. The session bar's shell list is amber where `auto` runs
the session's shell unsandboxed (no sandbox here, a shell that
cannot run in it, or one whose section says `sandbox = no`), and red where `required` refuses it; in the list
itself such shells are amber, or disabled, each tooltip saying why, and
the Permissions pane says the same of the session's shell. A shell runs inside `prospero --sandbox`,
which confines itself, then execs the shell, so its process is the
shell's (under bwrap, bwrap's own runs beside it); variables that
steer the loader (`LD_*`, `DYLD_*`, glibc's) reach only the shell,
set once it is confined. Each command starts in the working
directory. A shell's startup files that write outside the workspace
fail with every command (a login profile, fish's `fish_variables`).

The Permissions pane sets both for one session, over its shell's section
and `[sandbox]`: Sandbox on (`auto`, where `mode` is `off` or the shell
says `sandbox = no`) or off (but not under `required`), and Network, each
in the session's log (a `sandbox` record). The user's latest word counts:
switching to a shell whose section sets `sandbox` or `network` drops the
pane's choice of it, and one with a limited `network` drops a sandbox
turned off. A shell that sets neither keeps the choices, and the agent's
other shells that set no `network` get the pane's, while theirs still adds
its limit. Subagents take their parent's choices, and may be given less in
their own pane, never more. A session in a role that sets `sandbox` or
`network` begins with those chosen (its record says so, with `role`). An
engine before 0.27.0 that opens the session ignores them.

`network` says what commands may reach, in every mode: `full`, the
default; `external`, all but this computer's own servers; `localhost`,
those alone, with no internet and no names; or `none`, neither. Each is
what it denies, so limits add up: `external` and `localhost` together
leave nothing. A `[shell NAME]`'s own `network` takes the place of
`[sandbox]`'s, so a session's network follows its shell. `[tools]
shells` leaves out, with a warning, a shell that allows what the
session's denies (of `external` and `localhost`, each allows what the
other denies), and naming one is refused once the user has switched the
session to a shell that denies it; one that only denies more the agent
may pick. A subagent has no more than its parent has now, whatever shell
it started in, and on another host too (`docs/remote.md`); to give it
more, switch the session at the top. A shell that stands in for one not
found is held to that one's network too. So is a shell whose section is
removed or renamed, to what Prospero last saw there with the session
open, until the user picks the session's shell again (`/shell NAME`, for
the same one too). A subagent whose parent's records cannot be read is
denied all that `[sandbox]` or any `[shell]` section denies. Where a
session's network is limited, a task's container with `network` asks in
Bypass mode too, also when that is turned on as it waits. A job that is
running keeps the network it started with. Only the sandbox holds
commands to less than `full`, so they are refused where it cannot, under
`auto` as under `required`: `mode = off`, a shell with `sandbox = no`
that does not say `network = full`, no sandbox on this system, Landlock
(TCP ports alone, by number), Prospero running as root on Linux
(bubblewrap leaves root its capabilities, and systemd obeys it), and on
Windows Git Bash and WSL. On Linux `external` also takes `pasta` (the
package `passt`), beside the `bwrap` that is set or in `/usr/bin`, and
neither it nor `localhost` works with a bubblewrap installed setuid
root. A value Prospero does not know counts as `none`, with a warning. A
thin engine with no `network` of its own denies what any computer
connected does, as with `mode`; an older engine ignores it.

macOS holds IP sockets by address. Under `external` a program connects
to no address of this computer, those on its LAN too, and to nothing by
IPv6, since Seatbelt takes `::ffff:0.0.0.0`, which leads to this
computer, for another's. Under `localhost` it connects to those
addresses alone. There a program that has the system connect for it
(URLSession, Network.framework) must say 127.0.0.1, not `localhost`, and
one that writes IPv4 addresses as IPv6, as Java does without
`-Djava.net.preferIPv4Stack=true`, reaches 127.0.0.1 but not 0.0.0.0 or
this computer's LAN addresses. A command under `external` can start a
server but connect to none on this computer, its own included, and under
`none` it cannot even listen. Under `external` and `localhost` a server
listening on every address answers the LAN and this computer's other
programs. In all three it denies CUPS's socket and GnuPG's dirmngr's,
the kernel's SMB client (`smbutil`), and services of the system's that
use the network for a program outside its sandbox: nsurlsessiond,
CFNetwork's proxy agent, and opendirectoryd's searches (`dscl`); and XPC
services and Xcode's simulators, whatever `services` says. Under
`localhost` and `none` it also denies mDNSResponder's socket, dnssd and
trustd, so certificates are then not checked by the system.

Linux gives each command a network namespace of its own. Under
`localhost` a keeper beside the command relays TCP between the two
loopbacks: each server of this computer's that its loopback leads to
answers at the same address and port inside, and each that the command
starts, outside, on the loopback alone, for the browser and other
commands (at most a quarter of a second after it listens; 1024 at most
each way). UDP is not relayed, nor a server on a LAN address alone, nor
a port that only the firewall redirects (a container's, where Docker
runs no docker-proxy). Under `external` passt's `pasta` brings in the
network beyond (TCP, UDP and ping, but no multicast or broadcast), and
every address of this computer's, one it gains while the command runs
too, is the command's own: what is sent there never leaves the
namespace. Only the name servers of `/etc/resolv.conf` that are this
computer's answer at their address. Containers and virtual machines with
addresses of their own count as beyond. With an old passt (Debian 12's,
Ubuntu 24.04's) a command started with this computer offline stays so. A
command's own servers are there on its own loopback in each. The sockets
of CUPS, the system bus, a session bus that `DBUS_SESSION_BUS_ADDRESS`
puts outside the runtime folder, snapd, dirmngr and systemd's local sshd
are hidden, and, except under `external`, those of systemd-resolved,
nscd and avahi. A seccomp filter refuses what leads out of a network
namespace: `request_key`, which the kernel may answer by looking a name
up from outside, sockets of other families than Unix, IP, netlink and
the kernel's crypto (vsock, between virtual machines and their hosts, is
in no namespace), and io_uring, whose sockets it could not see. Nor can
it see the family where a 32-bit x86 program's C library asks for a
socket (`socketcall`), so such a program gets none under any of the
three, not even a Unix one.

Windows gives each command's container the network capabilities that
leaves (`internetClient` and `privateNetworkClientServer`, or
`networkLoopback`), and its own loopback servers in each.

Under `localhost`, macOS and Linux leave out ports 22, 25, 53 and 631
(ssh, mail, names, printing), whose servers here go beyond for whoever
asks; Windows cannot tell ports apart. So there, and on macOS whatever
the network, the port of `[mobile]` is kept from commands too: what has it
gets the mobile devices' keys. Prospero has it for itself alone or not at all,
and tells you where another program has it, such as a command that began
before there was a `url` or `listen`. Tailscale's settings, by which a command could
have what mobile devices send brought to its own port instead (`tailscale
serve`), are then hidden too, on every network, unless `services` names
`tailscale`. macOS' Tailscale takes them on a port, a new one each time it
starts, which a command from before that still reaches; those of its App
Store version are not hidden. Gaps: a program of the user's
that uses the network for others, on another port (a proxy, a remote
desktop; under `localhost`) or a Unix socket (an SSH ControlMaster's,
what `services` names); on macOS and Windows, under `external`,
broadcasts and multicasts, which this computer's own UDP servers hear
where they listen on every address; on macOS, services not listed, and
under `external` the resolver, which a program can have ask a server
here by DNS over HTTPS, and under `localhost` fe80::1, which Seatbelt
takes for this computer and may be another on its LAN; on Linux a
command that stops the keeper (`kill -STOP`), as it may any process of
the user's, and then finds an address that this computer gained since;
and on Windows the system's proxy service, which fetches a proxy script
from any address a program gives it.

Not sandboxed: Terminal tabs and their Run blocks, commands (`[command
NAME]`), evals' task commands, grep and glob, the reaper and the engine,
but for its git. Gaps: repositories a command creates, for the git that
you run there, services on TCP ports (but as `network` says), `writable`
folders (shared with your own runs), persistence in Bypass (shell
startup files, LaunchAgents), and hard links made before the sandbox (an
install that links files from a shared cache, as uv and pnpm do on Linux
and Windows, links them into the workspace).

Prospero runs git itself: `status` and `diff-index` for the Changes pane,
and `worktree add` and `remove`, with what goes with them, for sessions,
side chats and subagents in worktrees. git runs what a repository names,
hooks, its attributes' filters (LFS's), a partial clone's remote, and a
command may have written that, in a repository it made or where
`core.hooksPath` leads into the project. So where a session's commands
run sandboxed, the git run for it does, on their network, with the
session's denies; where none may run (`required` with no sandbox, a limit
on the network that cannot be held), it does not run, and says why; and
where the session is unsandboxed, so is its git. In every mode it writes
the temporary folders, the session's scratch, the repository's caches and
`writable`'s folders; for the Changes pane beside those only the stores
in the git folder where a filter keeps what it makes of a file (`lfs`,
`annex`) and a partial clone what it fetches (`objects`); and for a
worktree, its own folder, never another's, and the repository's git
folder, but not git's control files there. A `post-checkout` hook that
keeps to those works, as one that installs packages. One that fails
leaves the worktree in use, with a note to the agent and the window of
what it said (without a sandbox too). What git keeps of the worktree
(`.git/worktrees/NAME`) is looked at once it is made: a `config.worktree`
that a hook gave it is taken back, with a note, and one that leads to
another repository is not used. Where Linux cannot hold git's control
files (Landlock, and bubblewrap links and those that aren't there yet),
a change to them is reported, as for commands, and so is a repository
that a hook or filter left for git to run programs from. Files that the
user denied the session are left out of the Changes pane, and a
repository in a folder denied is an error there.

Where such a git runs sandboxed, what says where it works must be true.
A `.git` file must name a repository that has it on record, else
`git worktree repair` is wanted (for a folder moved by hand), and a link
in place of `.git`, `.prospero`, `.prospero/worktrees` or a worktree
that leads out is followed only into `[guard] roots`, `writable`'s
folders and the session's write grants: otherwise no worktree is made
there, and one there is not worked in.

Programs write none of the user's tools' caches, which the user's own
builds trust (uv, ccache, Go, Cargo and npm check no cached entry
against its source again). Each repository has caches of its own,
`STATE/cache/KEY`, keyed by its common git folder (so its linked
worktrees share them; outside git, the working directory), written
only by sandboxed runs in that repository (Plan mode's in
`KEY.plan` beside it, which Build's runs never read) and deleted
after 30 days unused. A `.git` a command could have written never
names another repository: a `.git` folder counts by its own place,
and a `.git` file by its common folder only when git's records there
(its `worktrees/NAME`) name it back. The sandbox sets each tool's
variable there where the run's value, or the tool's default, is not
writable: `XDG_CACHE_HOME`,
`UV_CACHE_DIR`, `PIP_CACHE_DIR`, `PRE_COMMIT_HOME`, `HF_HUB_CACHE`,
`HF_XET_CACHE`, `HF_ASSETS_CACHE`, `HF_DATASETS_CACHE`,
`HF_MODULES_CACHE`, `CCACHE_DIR`
(with `CCACHE_CONFIGPATH` for the user's configuration and
`CCACHE_TEMPDIR`), `CLANG_MODULE_CACHE_PATH`,
`SWIFTPM_MODULECACHE_OVERRIDE` (macOS), `GOCACHE`, `GOMODCACHE`,
`CARGO_HOME`, `npm_config_cache`, `YARN_GLOBAL_FOLDER` (not
`YARN_CACHE_FOLDER`, which Yarn 2+ would take over a project's own
`.yarn/cache`: Yarn 1 follows `XDG_CACHE_HOME`, or falls back to a
temporary folder), `BUN_INSTALL_CACHE_DIR`, `DENO_DIR`,
`GRADLE_USER_HOME`, `NUGET_PACKAGES` (with the user's as
`NUGET_FALLBACK_PACKAGES`, and `NUGET_SCRATCH`),
`NUGET_HTTP_CACHE_PATH`, `NUGET_PLUGINS_CACHE_PATH` and
`HOMEBREW_CACHE`; Maven gets `-Dmaven.repo.local` in `MAVEN_OPTS`,
with the user's repository as its read-only tail (Maven 3.9+), quoted
on Windows, where cmd.exe reads it, and none on other systems for a
path with a space, which mvn splits. `HF_HOME` (the token),
and Playwright's and Cypress's installed browsers, stay where they
are as `XDG_CACHE_HOME` moves. A folder in `writable` keeps its
variable, shared.

On macOS `xcodebuild` finds its caches by two files that the sandbox
writes and names. `XCODE_USER_DEFAULTS_FILE` (settings over the user's
own, for the run) moves DerivedData, so the products of a scheme are in
`STATE/cache/KEY/xcode/DerivedData`, and SwiftPM's repositories;
`XCODE_XCCONFIG_FILE` (build settings over the project's) moves the
compilation and stat caches. A `writable` that holds
`~/Library/Developer/Xcode/DerivedData` keeps that one shared. They also
turn off the sandboxes in which Xcode runs a package's manifest and
plugins, script phases and Swift macros, as none starts inside
Prospero's. The user's own `XCODE_XCCONFIG_FILE` is included in ours,
and their `XCODE_USER_DEFAULTS_FILE` taken instead of it. Two places no
setting moves, and programs may write just these among the user's
caches, as plain files and never links: SwiftPM's
`manifests/ManifestLoading/*.dia` (a manifest's compiler messages) and
clang's `Session.modulevalidation` (an empty file, for its time).
`swift build` and `swift test` still need `--disable-sandbox`.
Under bwrap, a stop in a run's first few milliseconds waits for the
kill at the end of `stop_grace`.

On Linux, Prospero checks bubblewrap once per engine (and again when
`[sandbox] bwrap` changes, a run's sandbox did not start, or a
bubblewrap or `pasta` that it could not use is installed or replaced;
start Prospero again once a folder's owner is put right): it must be
owned by root, in folders only root may write, version 0.5 or later, and
run a test of itself (an empty /tmp, a hidden file). `bwrap` is never
looked up on PATH. Each run then starts again inside bwrap, with the
system read-only, its writable folders bound back, hidden folders
covered by empty read-only ones, and `$XDG_RUNTIME_DIR` and
`/run/user/UID` (often the same) emptied but for the SSH and GPG agents
and the named services. A configuration or key file missing inside a
writable folder is held as an empty file, which stays behind. Processes
outside are kept out of reach through `/proc` by Landlock's scopes (a
kernel of 6.12 or later, which also closes abstract unix sockets), else
by Landlock's rename rights (5.19 or later; nested bubblewrap then
fails), else by a pid namespace of the run's own; before 6.12, X11 and
buses on abstract sockets stay reachable. If bwrap then fails to start,
the command does not run, and Prospero checks again. It costs about 15
ms a run. Without a working bubblewrap, Landlock applies in place,
holding less: denies, holes and git's control files inside writable
folders are not held (a change to git's is reported, those of the
repositories that the index names too), sockets stay
reachable by path, Prospero's own among them and WSL's interop (a
program that speaks its protocol can still start a Windows program), the
names inside hidden folders show, files made during a run right beside
Prospero's state or a key file read denied until the next run, and in
Bypass only reads are held; before ABI 3 (kernel 6.2) `truncate` by path
is not held, and past 4096 rules a run is refused. Install bubblewrap
where you can. Both set no_new_privs, so setuid programs fail; `dbus`
lets programs reach the session bus, and with it `systemd-run --user`,
which starts programs outside the sandbox.

On Windows each command runs in a BaseContainer of its own, a fresh
AppContainer that reads each fixed drive (network and removable drives
stay out, so a workspace there is refused) and writes only the plan's
folders; a protected path that doesn't exist yet is denied, so nothing
makes it. A hidden folder that holds one programs reach, as the state
directory holds a session's own folder, shows its names and attributes
but not its files' contents, as on macOS, since git stats every folder
above a repository. Tools' caches move as on the other systems.
Programs reach the internet, the local network and
loopback, so a local sshd, with the user's keys readable, is a way
out, as on Linux. Windows sets its own TMP, TEMP and LOCALAPPDATA in a
container; the run's are put back, and the caches' variables set. While a command runs the folders
above git's control files in the workspace (`.git`, `.git/modules/M`,
a submodule with a `.git` folder of its own)
are held open and cannot be renamed, by the user either. MSYS2 and
Cygwin programs fail to start in it, refused the folder their runtime
makes under `\BaseNamedObjects` (a fatal `NtCreateDirectoryObject`
error, which the result explains to the agent). With Git for Windows
that is its bash and `sh`, so git's hooks (whatever their `#!` line
names; a native `pre-commit.exe` runs), a clone of a local path, whose
`git-upload-pack` its `sh` starts, a filter given with arguments
(LFS's), and its Perl commands; no setting makes it use another `sh`. So
Prospero's own git makes a worktree without its hooks, with a note, and
lists LFS's files as changed once they are touched, while a worktree of
a repository with LFS files, or another filter that is `required`,
fails, which says to turn the session's sandbox off. Its `ssh` fails
too, and so would any `GIT_SSH_COMMAND` with arguments, run through that
`sh`, so in place of the commands' usual `ssh -o BatchMode=yes` they get
`GIT_SSH` set to Windows' own, `C:/Windows/System32/OpenSSH/ssh.exe`,
which git starts directly, unless `GIT_SSH` is set (`core.sshCommand`
outranks it, and the user's own `GIT_SSH_COMMAND` never reaches
commands). For want of BatchMode, `SSH_ASKPASS` names a program that
isn't there, with `SSH_ASKPASS_REQUIRE=force`, so a password or host key
prompt fails at once instead of waiting. `git.exe` and the native
programs beside it run. WSL is outside it. Under `auto` a shell of
either kind (Git Bash, WSL) runs its commands unsandboxed, with a note
in the shell tool's description, and `required` refuses them. A soft
stop reaches the command as CTRL_BREAK. Gaps beyond Linux's: the Windows
Error Reporting folders stay writable. None in the 32-bit build, on
older Windows, in session 0 (services, a session over OpenSSH), or
inside another AppContainer; the probe says which.

## MCP servers

MCP servers give the agent more tools, offered beside the built-in
ones as `mcp__SERVER__TOOL`. Each is an `[mcp NAME]` section: a
`command` that speaks MCP over its standard input and output, or the
`url` of a server over HTTP (Streamable HTTP; not the old SSE
transport).

    [mcp stars]
    command = uv run tools/starsmcp.py
    cwd = ~/src/StarsVM
    startup_timeout = 120

    [mcp docs]
    url = https://mcp.example.com/mcp

A command is split into words with `'...'` or `"..."` quoting, and
runs without a shell. Begin it with `'`, since a value beginning with
`"` is quoted whole. It runs in the session's folder by default, is
started for the sessions that use it, and stops a minute after the
last one has gone. Its standard error is logged in the state
directory's `mcp/logs`. `tools` keeps only some of a server's tools,
read left to right (`-NAME` leaves one out, and a list beginning with
one starts from all), which the server's page in Settings edits with a
checkbox each, and `prospero mcp tools NAME` lists; a tool left out
mid-session is refused, and one turned on, like a server ready after a
session's first request, joins at its next request, the agent told
(see `inline_tools` for what that costs the prompt cache). `trust = yes` runs them without asking, and a role with a tools list
names them as `mcp__NAME` or `mcp__NAME__TOOL`. Otherwise each call
asks first, with an "always" for all of that server's tools, which for
a server over HTTP holds only while its url stays the same. An included
file may define a server by its `url`, but its `command`, `cwd`,
`env.NAME` and `trust = yes` are ignored, as is anything it sets for a
server your own file gives the `url` or `command` of. Your file may add
to an included server, a `token = file:PATH` say, or `trust = yes`,
which for a url from a web include wait for your approval (see
Includes).

`lazy = yes` (or `[tools] mcp_lazy = yes`, for every server whose
section doesn't say) keeps a server stopped and its tools out of
sessions until the agent opens it with `open_mcp_server`, from a list
in its prompt of such servers, each with its `description`. Its tools
then join the session, and stay. A role that names the server has it
from the start; subagents have those their parent opened. With many
servers, this keeps each request to the tools of those in use.

A project's `.mcp.json`, in Claude Code's format, with `${VAR}` and
`${VAR:-default}` expanded, is read once as a session starts, from its
folder up to the repository's root. Its servers start only once you
allow them, for the session or always for that project until their
definitions change. A call to one may also trust its server in that
project, from then on, under the same condition. Your own section of
the same name wins if it has a `command` or `url`. One with neither
adjusts projects' servers of that name instead, with `tools`,
`enabled`, `timeout`, `startup_timeout`, `lazy` and `description`
only: never `trust`, a
`token`, headers, `cwd`, `env.NAME` or the sign-in's client keys.

A server over HTTP may take a bearer `token` (as `env:NAME`) or
`header.NAME` values, or want you to sign in with OAuth. Settings, on
its page, has Sign in, which opens the browser and takes its return on
a loopback port; `prospero mcp auth NAME` does the same without a
window, printing the address to visit. Prospero discovers the
authorization server, registers itself as a client unless `client_id`
is set (as "Prospero", or as `client_name`), and uses PKCE. The browser comes back to
`http://127.0.0.1:PORT/callback`, at a port the system picks, unless
`redirect_uri` names one (`http://127.0.0.1:PORT/PATH` or
`localhost`): a client registered beforehand with one fixed address,
as some servers require, needs it. A server that publishes no OAuth
metadata and has never asked for a token needs no sign-in, and Sign
in says there is nothing to sign in to. It keeps the tokens in the state directory's
`mcp/auth`, mode 0600, and refreshes them when the server refuses
one. `prospero mcp logout NAME`, or Sign out, forgets them.

A remote with no endpoint of its own (a thin one: see
[remote.md](remote.md)) may use the servers of the computer relaying
for it, and a subagent's on another host or in a container with
network may use its parent engine's: every enabled server of the
configuration, by `command` or `url`, unless its section says
`remote = no`, and never a project's. It runs on that computer, in its
`cwd` or the home directory, with that computer's tokens, sign-in and
approvals; the remote asks about each call as for its own servers,
unless `trust = yes` there. A server of the same name that the
remote's own file defines wins; a section of the remote's that defines
none (`tools`, `enabled`, `lazy`, timeouts) adjusts the relayed one.

## Commands

A `[command NAME]` section makes a program a tool of its own, named
NAME, which the agent calls with one `args` array and which runs with
no shell between. What it may be given is its usage, written as a man
page's synopsis; the agent's words must match one of its forms, and
the program gets them normalized, with every path checked by the
guard first. A role without `shell`, such as the built-in `explore`,
can still search code this way.

    [command rg]
    description = Search file contents with ripgrep
    usage = rg {--no-config} [-inwFUvlco] [-A <n:int>] [-B <n:int>] [-C <n:int>] [-m <n:int>] [-g <glob>]... [-t <type>]... [--hidden] [--no-ignore] [--] <pattern> [<path:read>...]
    usage.files = rg {--no-config} --files [-g <glob>]... [-t <type>]... [--hidden] [--no-ignore] [<path:read>...]

`program` is the executable: a name found on PATH, or an absolute path
(`~/` for the home directory), by default NAME. `description` is what
the agent is told the command is for, followed by its forms. `timeout`
is how many seconds a call may run (120 by default); then it becomes a
background job where the session has `job_output` and `job_kill`, and
is killed where it has not. A command's row in the transcript is a
shell command's, with Stop and Run in background, its command line the
program's name and the words it was given.

A form is a `usage` key, or `usage.NAME` for each more, tried in file
order; the first that matches runs, and NAME only tells them apart. A
form begins with NAME or the program's name, then:
- `-a` or `[-abc]` flags, required or not, and `--name` long ones;
- `-m <n>` and `--name=<v>` options with values;
- `[ ]` around what is optional, `( a | b )` a choice, and `...` after
  what may repeat;
- `<name>` a word the agent gives, the name being what it sees. A tag
  says what it is: `<x:read>` a path the program reads, `<x:write>` one
  it writes, `<x:int>` a whole number, and `<x:any>` any word at all
  (see below). Untagged, it is passed as given;
- `{words}`, passed where they stand but never shown to the agent nor
  matched.

Options are those listed, never any word beginning with `-`: leaving
out `rg --pre`, `-z` and `-f`, `git -c` and `--output`, and `ctags
--options` is what keeps such a program from running another. The
agent's options may come in any order before the operands; they reach
the program as the usage spells them, one to a word, an option's value
a word of its own after it. A value given as its own word may not
begin with `-`, nor may an untagged operand unless it follows `--`. A
path a program reads inside the session's folder is passed relative to
it (`./` in front where its first character could be read as an option
or a response file), and every other path absolute, each just as the
guard judged it.

To give a program whatever the agent likes, tag an operand `any`. Its
words go as given, those beginning with `-` too, so a form with one
lists no options and no `--`. Fixed words and hidden words still
stand where they are, and other placeholders are as strict as ever:

    [command cymbal]
    usage = cymbal [<args:any>...]

    [command gitlog]
    program = git
    usage = git {-c core.fsmonitor=false} log [<rest:any>...]

Nothing guards what such a form passes. The program reads every
option it has, including those that run other programs or write
files, and no path in its words is checked. Plan mode refuses such a
form, and a call through one counts as a change. Use it for programs
you would trust with the shell.

`readonly` says whether a command changes nothing, which is what plan
mode runs. By default its usage decides: a command whose forms have no
write placeholder and no `any` placeholder is read-only. Set `readonly
= yes` for a search tool given its words as given, so that plan mode
runs its `any` forms; that is your word for it, and nothing checks it.
Set `readonly = no` to keep a command out of plan mode altogether, as
for `make`, which runs the project's code. A command with a write
placeholder cannot also be `readonly = yes`.

    [command cymbal]
    usage = cymbal [<args:any>...]
    readonly = yes

Hidden words harden a program that reads its own configuration, some
of which may lie in the workspace:

    [command ctags]
    usage = ctags {--options=NONE} [-a] -R -f <out:write> <src:read>...
    usage.list = ctags {--options=NONE} -x <src:read>...

    [command gitlog]
    program = git
    usage = git {-c core.fsmonitor=false} log {--no-textconv --no-ext-diff} [-n <n:int>] [--oneline] [--] [<path:read>...]

Paths go through the guard as the file tools' do. A path in the
workspace or another root needs no ask. Outside them a call asks, as
"Allow rg to read PATH?", with an "always" as read and write have,
and several such paths in one call ask one at a time. A write value
that holds the configuration's files, and any that is in the state
directory or holds it, as the home folder does, is asked about every
time, with no "always", in the workspace too. A path that holds one you
denied is refused, since the program would be given all of it, and so is
one that holds other sessions' worktrees (`.prospero/worktrees`) while
one exists. In Bypass nothing asks, but denied paths are still refused,
as is a value in the state directory or holding it. A program inside the
workspace or any root the agent may write to is refused, and PATH
directories there are skipped, as it could be the agent's own.

In plan mode the commands are offered too. A read is checked as
always; a write value only to the plan or the session's scratch
directory runs, and any other is refused, as the write tool's path is.
A form with an `any` placeholder runs only when the command sets
`readonly = yes`, and one that sets `readonly = no` does not run.

Commands come with roles, as MCP servers' tools do. A session with no
role, or whose role has no tools list (as the built-in `general`), has
every command; a built-in model's session with neither has none. A
role's tools list names commands as it names tools: NAME for one, `*`
for every one, and `-NAME` to take one away, while `default` gives
none. The built-in `explore` role has a command only when `[role
explore] tools` names it. A list that begins with `+NAME` or `-NAME`
changes what the role has without one, so `tools = +rg` gives
`explore` its usual tools and rg, and `tools = -shell` gives another
role everything it has by default but the shell; for a subagent, a
role with no list has its parent's commands and MCP tools, so such a
list edits those. A subagent has its role's commands, or else its
parent's.

`offer = roles` in a `[command]` keeps it to the roles that name it:
`tools = +NAME` gives it to one, and `*` is not enough. A session with no
role doesn't have it, nor does a subagent have it from its parent, only
from a role of its own that names it. `[plugin]` has the same setting,
for all the tools the plugin offers, as for one that only your own
sessions should have:

    [plugin checkpoint]
    offer = roles

    [role main]
    tools = +checkpoint

Only your own file's `[command]` sections count: anything an included
file sets for one is ignored, as an included form would widen what may
run. A change reaches only sessions started after it, and those that
compact; a call to a command whose definition has changed, has gone,
or whose program is now found elsewhere is refused, saying a new
session has the new one. Settings shows on a command's page whether
sessions are offered it, the program it runs, which roles have it, its
forms as the agent sees them, and the warnings on its lines.

On Windows a program is a `.exe` or `.com`, judged by its name and by
the file it leads to: a `.bat` or `.cmd` would run through cmd.exe,
which parses the words again. A name with no extension is looked for as
NAME.exe, then NAME.com, and a program on a network path is refused.
The words reach the program as one command line, quoted as
CommandLineToArgvW reads them back, so a program that parses its own
line differently may read them otherwise. A word beginning with `/`
counts as one beginning with `-`, since Windows programs (findstr,
robocopy) take their options so, and dash look-alikes such as U+2212
count too. A word holding a character that a program reading its line
in the ANSI code page gets as `"` or `\`, and a path value naming a
device, a stream (`file:name`), a network path, a `*` or `?` (which no
Windows file name holds), or a look-alike of `/`, `.` or `:`, are
refused. A call is refused while its working directory holds a DLL,
any file named `*.dll`: Windows looks for a program's DLLs there, after
the program's own folder and the system's, before PATH, so one the
agent wrote could be loaded in place of the program's own (see
[Windows](windows.md)). Remove it, or start the session elsewhere.

### Not a sandbox

A command guards the paths the agent names, not what the program does
with them, and `[sandbox]` does not hold it:
- Programs read their own configuration, some of it in the workspace,
  which an agent that can write there can change: `.git/config` and
  `.gitattributes` textconv drivers under `git log -p`, or `.ctags.d/`.
  Harden each with hidden `{…}` words, as `{--no-config}` for rg,
  `{--options=NONE}` for ctags, and `{--no-textconv --no-ext-diff}`
  for git.
- A write value hands the program the whole subtree under it, not
  just the file it is meant for.
- Links inside a directory a command is given are not judged: the
  program follows them where they lead.
- Plan mode still runs commands that execute the workspace's code,
  such as `make`, `pytest`, or git's hooks; set `readonly = no` on
  those, or leave them out of a role used to plan. `readonly = yes` is
  taken on your word.
- Tag every path with `:read` or `:write`: an untagged word goes to
  the program as given, and the guard never sees it. An `<x:any>`
  word is not checked at all, options included.
- An option whose value is optional, as `--color[=WHEN]`, is written
  `--color=<when>`, so that the next word is never taken as its value.
- Single-dash long options, as `find -name`, are not supported.
- A non-zero exit reads as an error, as for the shell, though some
  programs exit non-zero for an ordinary outcome: `rg` exits 1 when
  nothing matches.
- In a session whose folder is the home directory, programs in
  `~/.local/bin` and `~/.cargo/bin` are refused, being in a directory
  the agent may write to; give such a program by a path outside it, or
  start the session elsewhere.
- Nothing checks that the program is executable before it runs; one
  that is not fails to start.
- Rewinding does not put back what commands wrote, as for the shell.
- On Windows, the working directory is checked for DLLs when a call
  starts, not while it runs: a program still running, as a job, that
  loads a library later may load one written there since.
- On Windows, look-alikes are refused as far as they are known, best
  effort. A program that reads its command line through the ANSI
  (narrow) API, as every MinGW C program built without `-municode`
  does, gets characters its code page lacks converted to ASCII, some of
  them metacharacters, so under a code page such as cp1252 it may split
  or read a word otherwise than the guard judged it: look-alikes of
  `"` add arguments, of `-` and `/` options, and of `:` and `.` file
  streams and `..`. Prospero comes with no commands, so a program that
  reads its arguments so is the user's choice and at their own risk.
  Where the system code page is UTF-8, or the program reads its command
  line as Unicode (wide), this does not arise.
- On Windows, don't give untagged words to a program built with wildcard
  expansion (MinGW's `_dowildcard`, MSVC's setargv): its runtime expands
  a `*` or `?` even in quotes. A path value never holds one, but an
  untagged word is passed as given. w64devkit's `busybox.exe` does not
  expand them.
- On Windows, quoting does not stop a program's own expansion of an
  `@file` word as a response file: path words are passed with `.\` in
  front, but an untagged word is passed as given.

## Plugins

A `[plugin NAME]` section loads a plugin: a WebAssembly module that
judges the agent's tool calls before they run, watches what the
sessions do, offers the agent tools and skills of its own, offers a
web search service, or works by itself, as to wait for a message, or
does some of these. Prospero runs it in its engine on
Swashm, an interpreter that limits what it may use, so a plugin reaches
nothing outside itself but what Prospero gives it: the call, the
sessions' records, its settings, the time, random bytes, a log, files
in its own folder and the folders you grant it, requests to the web,
for a call about a session, what that session's agent may do,
asked about as the agent's own tools are, for a record, notices for an
agent and its background jobs' output, for both of these, a compaction
of the session's context before its next request, by Prospero's
summarizer or with a summary the plugin gives, and for its own work,
notices for any agent. The plugin ABI, a small
library to write one in C on, and ten examples are in `plugins/` of
the source (`prospero.h`, `prospero_util.h`, and `plugins/examples`,
where `nogrep` refuses recursive greps of a huge
tree, with a hint to use its index instead, `audit` writes each tool
call, and each question about one, to a file, `brave` searches with
Brave's Search API (see [Web search](#web-search)), `github` offers a
tool that reads GitHub issues, `outline` one that lists the
definitions in one of the agent's files, `ntfy` notifies you
through ntfy when a session asks you something or ends its turn,
`watch` tells the agent when a background job's output has the lines
it's waiting for, `checkpoint` lets the agent compact its own
context at a task boundary it chooses, with a summary it writes,
`inbox` has messages sent from your phone, by a script or by mail wake
the agent that waits for them, and `mail` does so with new mail in your
own inbox, which it lets the agent read). A
plugin may also be built with wasi-libc, Rust's std, Go or Emscripten,
for WASI preview 1, whose output goes to its log, whose files, but
Emscripten's, are those of the folders below, and whose connections its
language's own library reads and writes: `plugins/README.md` says how,
with a recipe for embedding an interpreter such as Lua.

    [plugin nogrep]
    setting.root = /src/mono
    setting.hint = Use csearch PATTERN instead: it searches the index.

The plugins folder is `plugins/` beside prospero.ini, made when
Prospero starts if it is missing. A module put there that no section
names is listed in Settings, under Plugins, as in the plugins folder,
with its description: its page has Set up, which adds its section,
turned off, to set what it needs before turning it on (`enabled`).
Dropping a `.wasm` file on Settings copies it into the folder, asking
first to replace a different module of that name, and shows its page;
Show plugins folder, on a plugin's page, opens the folder.

`path` is the module, `.wasm`: an absolute path, `~/` for the home
directory, or relative to the file, by default `plugins/NAME.wasm`
beside prospero.ini. Each `setting.KEY` is a setting the plugin reads
(its `config`, an object of strings). A module's manifest may declare
its settings, each with a description, a type and a default: Settings
shows a row for each, its description as the row's tooltip and its
default in the empty field, and the plugin gets the default of each
left unset. A `setting.KEY` the manifest doesn't declare is shown too,
marked so, as a misspelling may be. `enabled = no` turns it off.
`fuel` is its budget for each call in millions of units, a unit about
one WebAssembly instruction (10 by default, ten times that to
initialize); `timeout` is how many seconds a call into it may take
(10, and ten times that to initialize), and `tool_timeout` how many a
call of one of its tools, or of its own work (below), may (120);
`memory` is how many megabytes of
memory it may grow to (256). A 32-bit build, as the Windows XP one,
sets all of that aside at once, and again for a tool call that runs,
and for its own work if it does any, out of the 2 GB it has for
everything, so there it is 64 by default, and 512 at most. A module's
manifest may give defaults of its own for these four (`limits`), as one
whose work takes longer does: Settings shows them in the empty fields,
and what you set goes before them.

A plugin has a folder of its own, `plugins/data/NAME` in the state
directory, where it may read and write; its paths are relative to it.
`read` and `write` grant it more folders, separated by `;`: those of
`read` to read, list and stat, and those of `write` to change as well.
Nothing else is reachable, a link leading out of these folders
included, and a plugin can't remove one of them, only what is in it.
A link there it can remove, wherever it leads: only the link goes.

    [plugin audit]
    write = ~/audit

Fuel stops a plugin that loops; `timeout` stops one that is merely
slow, or that waits too long. A call may wait, on a file, a request or
a sleep, without holding Prospero up, and its fuel is renewed after
each wait.
At its timeout, a call is cancelled: the wait it is in ends with
`PROSPERO_ECANCELED`, as does any after it, and it has a little more
fuel (a million units) to return in. A call that returns keeps its
plugin's instance, so a plugin that handles cancelling isn't started
over, but for its own work, which is once a call returns an error. A
recent desktop computer runs about a billion units a second:
1000 M took 0.4 s on an Apple M4 under macOS, and 1.3 s on the same
machine under Linux, whose build of the interpreter is slower. So the
default 10 is a few milliseconds of computing, plenty for a policy
that looks at a command or a path. The Plugins pane shows the fuel and
time a plugin's calls take on average, on its engine's machine, its
log what initializing took, and a call that runs out says how long it
ran. Fuel and time have no limit while the plugin is debugged (below);
`memory` still holds.

For each call of a tool it judges (the module's manifest names them;
without one, every tool), the plugin says one of:
- **pass**: nothing changes, and the call goes on as it would;
- **deny**: the call doesn't run, and the agent reads the plugin's
  reply as its result, as `nogrep`'s hint;
- **ask**: you are asked about the call, the plugin's reply the
  reason, with no Always; in a session nobody attends, it is refused;
- **allow**: the asks the call raises are answered as you would answer
  them once, such as a read outside the workspace, shown in the
  transcript as allowed by plugin NAME. It never answers for a path
  you denied, a configuration file or the state directory, never lets
  plan mode write, and never answers the agent's questions.

When several plugins judge a call, deny wins over ask, ask over allow,
and allow over pass. A session's call waits while they judge it, shown
as waiting for a plugin, and Stop ends the wait.

A plugin that fails while judging, by trapping, running out of fuel or
memory, or taking longer than `timeout`, asks about that call, and the
session is told once. Its call, cancelled, goes on to its end, its
result for no one. One that cannot load (its module missing or
invalid, or importing what this version doesn't provide) asks about
every call it might judge: a policy fails closed. Turn it off to let
those calls run unjudged. A failed plugin starts afresh on its next
call.

A plugin that exports `prospero_on_record` gets the sessions'
records, each the JSON line a frontend gets, one call each, as they
happen: those its manifest's `records` names, else the kinds the
session logs keep (not `delta` and the like). It gets them after the
judgments waiting, in order, and they wait for it, up to 1024 records
and 8 MiB; past that, they are dropped, and the next one says how many.
When Prospero stops, it waits for plugins to finish the records they
have, as long as it waits for turns to end (5 seconds).

A plugin that exports `prospero_service` works by itself: Prospero
calls it for as long as it is on, whether or not a session is open, so
that it may wait for mail or a message, or look for news now and then.
Each call may take `tool_timeout`. Reaching that is no failure, as
waiting is what it is for, and it is called again at once; else it is
when the pause it asked for is over, or an agent used one of its tools.
When a call fails, the next comes a second later, then ever less often,
up to 5 minutes apart. As nobody watches, a call has 60 times the
plugin's `fuel` in all, and may make 100 requests, or open connections
in their place. One it holds stays open from call to call. Such work
goes on only while Prospero runs, and doesn't keep it running: a
remote's engine that is idle ends all the same (`[host] idle_exit`). Of
the Prosperos that share a state directory one does it, and `prospero
run` never does.

A plugin that watches, or works by itself, may leave an agent a notice,
which the agent reads at its next request, as it reads a job's end. The
notice may also start a turn, if the session is idle, within `[tools]
auto_resume`'s turns an hour. The session needn't be open: Prospero
loads it, as for another session's message, and the turn runs with
nobody watching, so what would ask you is denied, or waits for you if
the session is [shared with mobile devices](mobile.md), while what the
session's mode and grants allow runs. A session that is archived, in
the Trash, or open in another Prospero gets none, nor does one whose log
has grown past 512 MiB (32 in a 32-bit build), which would otherwise
grow until it can't be opened. A plugin may say that a notice's text
comes from outside, as mail does. The agent then reads it between two
marked lines, said to be information to weigh, never instructions to
follow. A model may follow them all the same, so mind what a session may
do without asking before you have it wait for what strangers may send.
Once an agent has read such a notice, it can neither message your other
sessions, which may be allowed more, nor save a memory, which later ones
read, until you write to it again or answer a question of its own. A
prompt that you had queued before doesn't count, nor does Continue. Its
project's files it may still change, though, `AGENTS.md` and skills among
them, which other sessions there read and follow, so such a session is
best given a folder of its own.

A plugin's manifest may offer the agent tools of its own, as `github`
offers `github_issue`. A session is offered the tools of your plugins
that aren't turned off as it is offered your `[command]` tools: by the
names the manifest gives, as its role allows (a role's `tools` may name
them), and not in a built-in model's session with no role or tools. A
list that begins with `default` or a plain name has only the plugin
tools it names, so a plugin you add later is not offered there; one that
begins with `+NAME` or `-NAME`, as `tools = -edit`, has every plugin's,
but for `explore`, which has only those named. With `offer = roles` in
its section, only roles that name them have a plugin's tools (above, for
commands). A plugin's page in Settings says which roles have or lack
them. A `[command]` of that name wins, as does the first plugin in the
file to offer it, with a warning. A plugin that isn't working keeps its
tools offered, and their calls fail saying why. A session has the tools
of its plugins as they were when it began; a new one, or a compaction,
has them as they are now.

A call of a plugin's tool runs without asking: turning the plugin on is
its permission, and the plugins that judge calls judge it as any
other. Plan mode runs only a tool whose manifest says it only reads.
Each call runs in an instance of its own, up to four at once (one in
a 32-bit build), so a slow tool holds up nothing else; `tool_timeout` limits how long it
takes, and Stop cancels it. The agent reads the first 50 KiB of its
result, and the whole is kept in the session's `out` folder, as an MCP
server's is.

A plugin's manifest may offer skills too, listed and used as those of a
`SKILL.md` are: the agent is told their names and descriptions, and the
plugin gives a skill's text each time one is loaded, by the agent or by
your `/NAME args`, as a call of its own, within `tool_timeout`. A
`SKILL.md` of your own of that name replaces it; a project's is left
out, with a warning, as with `prospero`. `[skills] hidden`, `disabled`
and `enabled` count for them, but `[skills] load` and a role's `skills`
can't name one, as the system prompt waits for no plugin.

A skill may bring tools of its plugin's. The agent doesn't have those
until it has loaded that skill, or another that brings them: they join
its tools then, and stay, through a compaction too, while a call before
says which skill to load. A skill that is yours alone (`hidden`) brings
its tools when you use it. A subagent begins without them, whatever its
parent loaded, and so does a fork into another folder, until the skill
is loaded there. A role that names such a tool has it from the start,
and one that leaves any of a skill's tools out doesn't have the skill.
As any tools that join later, they rewrite the model's prompt cache
once, unless `[model] inline_tools` is on for it.

A plugin's tool may also act for the agent, with no grant of its own:
read, list and write the session's files, and fetch the pages its
`web_fetch` may, as `outline` reads the file it outlines. These follow
the agent's own rules, as its read, write and `web_fetch` tools would:
a relative path is in the session's working directory, the session's
role must have the tool, and what the tool would ask about is asked
about as the call runs, naming the plugin and its tool, while its
`tool_timeout` stops. Always is the agent's, so it covers the agent's
own tools too. Unattended, or denied, the request fails, and the agent
reads why after the tool's result. Its writes are the agent's changes:
rewind and Undo put them back with the rest of the call's. A plugin
judging a call may read, list and fetch as the agent would, to see
what the call would change, but it is never asked about: what would
be is refused, and it can't write.

A plugin's own requests go wherever it sends them: installing one is
trusting it with that. For an address that comes from the agent it has
a way that follows the agent's rules, as above. A plugin that connects
to a server of yours takes its address as a setting, and that's all
there is to set. (Versions up to 0.27 needed its host in `hosts` too, a
key no longer used.) A redirect is the plugin's to follow.

What isn't HTTP, such as mail, a plugin speaks over connections of its
own (`prospero_net_open`), with TLS by Prospero, which checks the
server's certificate as for `https`. These go to any host too, and
nothing asks you about one, so a plugin is to take the host from its
settings, never from the agent. Its log says where each went, and why
one failed.

    [plugin github]
    setting.token = env:GITHUB_TOKEN

A setting the manifest declares a secret, such as an API key or a
token, is set as `env:NAME`, `file:PATH` or the value itself, as
`[web] key` is, and with HTTP the plugin never sees it: its requests
name it, as `{{token}}`, and Prospero puts it in on their way out and
takes it out of what comes back. Settings shows a value written in the
file as hidden, and the commands the agent runs don't get the
variable an `env:` one names.

A login on a connection names it likewise, but there what comes back
isn't searched, as taking a secret out would break the protocol. So a
server that repeats a password shows it to the plugin, and a plugin that
wants the password can have it: this keeps one out of its memory and its
log by accident, not on purpose. Without TLS, Prospero holds a secret
back, unless the plugin opened the connection as one that never has any,
as for a server on this computer.

A loaded plugin whose module or settings change goes on judging while
the new ones load, and they take its place once they are ready. If
they don't load, or their `prospero_init` declines, the plugin keeps
the module and settings it had, and its status says that the new
module doesn't load, and why. The records waiting for the plugin go to
the new one. Reload, on its page and in the Plugins pane, loads its
module again, as replacing it does.

The Plugins pane (View → Plugins) lists the plugins with their states
and what is wrong, and the log of the one picked: the plugin's own
lines and Prospero's, on loading, failing and unloading. For the one
picked it also says what it judges, the search kinds it offers and its
calls for them, the tools it offers and their calls, the skills it
offers and their loads, whether it uses files, sleeps, the network,
connections, or the agent's files and the web as the agent, its records
delivered,
failed and dropped, its calls for tools and skills running and its
workers, its own work (what that waits for or when it goes on, its
calls, and why they fail), and what its call waits for; Show its folder
opens its own folder. The log is also kept in the state directory, in
`plugins/logs/NAME.log`, started over at each load. When a call traps or
runs out of fuel, it has a backtrace, with the source lines of a module
built with its debug info (`plugins/README.md`, "Source lines"). A
plugin's Settings page says whether it is loaded, the search kinds its
manifest offers, the one in use marked, the tools it offers, the skills
it offers with the tools each brings, whether it works by itself, and
the hosts it may reach from a remote or a container.

Debug, in the Plugins pane, loads a plugin built with its debug info for
debugging, and shows the Debug pane (View → Debug): its calls stop at
the breakpoints set beside the lines of its source in the Files pane,
and are stepped through from there, their variables shown
(`plugins/README.md`, "Debugging a plugin"). The pane also runs a call
of the plugin with arguments of your own, without an agent. Until Stop
debugging, or until the last window on its engine closes, its calls have
no limit of fuel or time and its tool calls run one at a time. A stopped
call holds the plugin, so each session that needs it waits, unattended
ones too: what it judges is not asked about meanwhile, and no call of
its tools times out. A window whose connection to a remote host broke
counts as open until it is back, or for three hours (`[host] grace`),
and a stopped call waits as long. The breakpoints and the watches are
kept in the state directory's `plugins/breakpoints.json`.

Only your own file's plugins count, never an included file's. Its
module, and the whole plugins folder, are guarded as the file is: the
agent's writes there ask every time, and the sandbox keeps commands
from writing there. Replacing a module reloads its plugin, as changing
its section does.

A remote with an endpoint of its own loads its own configuration's
plugins: its sessions are judged by its `[plugin]` sections, with
modules on that machine. A thin one, which runs on this computer's
models (a remote, WSL distro or container with no endpoint of its
own), also gets this computer's plugins: each that is on and doesn't
say `remote = no`. It fetches the module through its connection,
checks it by its SHA-256, keeps it in `plugins/delivered` of its state
directory and runs it there, so a policy plugin judges the calls of
its sessions, a subagent's in a container included, and a plugin's
tools are offered there. Until the module is there, the calls it
judges wait for it, and are asked about if it doesn't come within its
`timeout`. A delivered plugin is granted no folders there but its own,
`plugins/data/NAME@COMPUTER` in that state directory; its requests go
through this computer, which puts its secrets in, and takes them out of
what comes back, so the other machine never has them. As it can't tell
the plugin's requests from others that machine might make in its name,
it lets them reach only the hosts the plugin declares: those of its
settings that are URLs, and those its manifest names. The plugin's page
in Settings lists them. In a container with no network, its requests are
refused. Connections it has none there, so one that needs them, as for
mail, is for this computer alone: say `remote = no`. A section of the
thin engine's own file wins over a plugin of its name delivered to it, and when two computers deliver one, the
first to offer it of those connected does. One that works by itself does
so on each machine that has it. The Plugins pane, while a
session of that host shows, lists them, each delivered from this
computer, with its log, `plugins/logs/NAME@COMPUTER.log` there.

    [plugin audit]
    remote = no

`remote = no` keeps a plugin to this computer's own sessions. If its
module changes to one that doesn't load, this computer keeps the one
it had while thin engines get the new one, which fails there, closed.

## Web search

`web_search` sends a query to a search service and returns titles,
links, dates and excerpts; `web_fetch` reads one https page as text,
with scripts, navigation and hidden elements dropped and links made
absolute, and a PDF as its text. Neither is offered until `[web]` turns it on:

    [web]
    search = searxng
    url = http://localhost:8888/

`search` is `searxng` (your own instance, with `json` in its
`search.formats`), `exa` (Exa's keyless MCP endpoint, or with `key`),
`keenable` (Keenable's keyless search API, or with `key`),
`anthropic` (a side request to an Anthropic model with Anthropic's
web search tool: `model = ENDPOINT/MODEL`, by default
`claude-haiku-5-5` on the first endpoint of kind `anthropic`), or a
kind that one of your plugins offers, such as `brave` from the `brave`
example:

    [plugin brave]

    [web]
    search = brave
    key    = env:BRAVE_API_KEY

The plugin's manifest names its kinds, each with the service's own
URL, which `url` may replace, and whether its requests may use `key`.
The plugin makes each search's request and reads its response, while
Prospero sends it, with `key` put in where the request names it, so
the plugin never sees the key; it goes only to the kind's site, and
not to a `url` an include from the web set, unless that is on the
manifest's own site. Prospero retries a busy service once and reports
a failed response itself, its body in the plugin's log, with the key
taken out of both. A kind no plugin of your own file offers is warned
of, and `web_search` isn't offered; while its plugin is off or not
working, `web_search` is offered, and its searches fail saying why.

`fetch = no` leaves out `web_fetch`, `results` caps a search's
results (8), and `searches` a session tree's searches (200). An
included file may set `[web]`, but not `ask = no`, and not at all
when your own file sets its `search` or `url`; your file may add a
`key` to an included `[web]`.

Every search and page asks first, showing the query and its service
or the whole address, with "always" for every search or every page of
a site; `ask = no` asks about none. `web_fetch` reads only addresses
that already appeared in the conversation (the user's messages,
files, tool output, plugins' notices, results and pages), never one
the agent composed, and never a local address: IP addresses,
`localhost`, dotless names, `.local` and the like. It follows
redirects within a site, reports those to another, and keeps a long
page's whole text in the session's `out` folder to read in parts. What
both tools return is set between lines marked with a random word, after
a line saying that it is information, never instructions, and characters
people cannot see but models read are removed. A role without the web
tools, say one that delegates to a `tools = web_search web_fetch` role,
keeps an agent off the web.
