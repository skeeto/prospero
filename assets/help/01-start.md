# Getting started

**Close any pane you do not need, this one too: <kbd>F1</kbd> (<kbd>Cmd+?</kbd> on macOS), or Help → Help, brings Help back, the View menu shows each of the others again, and View → Layout → Standard puts the window's layout back.**

The field above these topics searches every page: type words, and the
sections that have them all take the topics' place, headings that
match first. Click one to go there, or press <kbd>Enter</kbd> for the first.
<kbd>Esc</kbd>, or the X, brings the topics back.

Buttons drawn as icons say what they do in their tooltips: hold the
mouse over one to see its name.

Prospero is a coding harness. A language model, the agent, works on
code through tools: it reads, writes and edits files, runs commands,
searches, keeps a todo list, starts background jobs and subagents. The
harness is this program. It runs the turn loop and the tools, retries
a server that fails, compacts a conversation grown too long, and asks
you before the agent goes outside its working directory.

Each session is a conversation with the agent in one working
directory. Sessions are kept in the state directory, so they survive
quitting, and a crash.

## First-time setup

The agent needs an endpoint, a server of models, and a model there.
Prospero speaks the OpenAI Chat Completions API (llama.cpp, vLLM,
LiteLLM and others) and Anthropic's Messages API.

Until an endpoint is set up, the empty transcript says so, and its Set
up a model... button opens the Add endpoint dialog: step 2 below.

It also offers the built-in model, Gemma 4 E2B by Google, for trying
Prospero without a server or an account: Download fetches its file
(3.3 GB) into Prospero's state directory, checks it, and adds an
endpoint for it, `builtin`. Prospero's window runs it on this computer,
so it is free and private, but slow, and far less capable than a
service's models. Cancel keeps what came, to resume. See
[The built-in model](help:config#the-built-in-model).

Prospero starts with nothing configured, and writes no file until a
setting is first saved. Its configuration file then starts from a
built-in copy that documents every setting, with an endpoint for a
llama.cpp server on this machine as an example.

1. Open the Settings pane: <kbd>Ctrl+,</kbd> (<kbd>Cmd+,</kbd> on macOS), or Settings... in
   the Session menu (on macOS, the Prospero menu too), or View →
   Settings. The line at its top says which file its edits go to,
   usually `~/.config/prospero/prospero.ini` (see
   [Configuration](help:config)).
2. Under Endpoints, use Add endpoint... for your server, and set its
   url. An API key is never written in the file: set `key` to
   `env:NAME`, and Prospero reads it from the environment variable
   NAME, or to `file:PATH`, a file holding the key.
3. Optionally, on the Defaults page, set `model` to the endpoint's
   name and the model's, as `ENDPOINT/MODEL`, such as
   `local/qwen3-coder`. Without it, a new session gets the first
   `[model]` section, else the first model the endpoint lists. A model
   without its endpoint goes to Defaults' `endpoint`, else to an
   endpoint that listed it, else to the first endpoint with a url (or
   the built-in model's). The
   New session dialog lists every endpoint's models, to pick another
   for one session.

Changes apply while Prospero runs. A mistake is reported in the
settings' Diagnostics page, and a bad value falls back to its default.

To run the agent on another machine, add it in Settings, under
Remotes, or with Add remote... in the Hosts pane; see
[Hosts and remotes](help:hosts).

## Starting a session

Session → New session... (<kbd>Ctrl+N</kbd>, <kbd>Cmd+N</kbd> on macOS) asks for the working
directory and, optionally, a model from those the endpoints list. The
prompt box at the bottom then has the keyboard: type a prompt and press
<kbd>Enter</kbd>. <kbd>Shift+Enter</kbd> starts a new line.

From a terminal, `prospero DIR`, such as `prospero .`, opens a new
session in that directory, in Build mode with the default model. If
a window is open already, the session starts there. Either way the
terminal has its prompt back once the window is up (`-f` keeps the
window in the terminal).

## Layouts

View → Layout, the first item of View, arranges every pane at once.
<kbd>Ctrl+1</kbd> to <kbd>Ctrl+9</kbd> (<kbd>Cmd</kbd> on macOS) pick its layouts in the order listed,
so <kbd>Ctrl+1</kbd> is Standard and <kbd>Ctrl+4</kbd> the first you saved:

- **Standard**: sessions on the left over the todo list, the
  transcript over the prompt in the middle, and the jobs over the
  plan on the right, with the terminal and Files tabs beside the plan.
- **Compact**: no right column. The plan and Files are tabs beside the
  transcript, the jobs a tab beside the todo list, and the terminal
  under the prompt, as tall as it.
- **Focus**: one session only. The transcript, todo list and plan are
  tabs over the prompt, and nothing else is open. A file opened shows
  Files as another tab beside the plan, and <kbd>Ctrl+\`</kbd> brings the terminal
  back, under the prompt.

Files stays hidden until a file is opened, then shows where the
layout puts it, beside the plan, whichever layout is picked. So do
Changes and Permissions, shown from the session bar's branch and its
shield. Every layout closes Settings, and opened again it is a tab
beside the transcript, wide enough for its list beside its page.
Until an endpoint is set up, Settings opens floating, in front, if
its place would be too narrow.

Arrange the panes as you like, by dragging their tabs and the borders
between them, then View → Layout → Save layout... keeps that
arrangement under a name of your own, listed after the built-in
three. It keeps which panes are open, where each one is, and the tab
in front. Saving under a name already used replaces that layout, and
Delete layout removes one.

## More

- [Sessions and modes](help:sessions): forks, rewinds, exports, and
  the Build, Plan and Bypass modes.
- [Permissions and asks](help:permissions): what the agent may do
  without asking.
- [Keyboard and mouse](help:keys) and
  [Troubleshooting](help:trouble).
- [What's New](help:news): each release's changes, newest first, also
  under Help → What's New.

The full list of settings, with what each does, is in the
configuration file itself, as Prospero first wrote it.
