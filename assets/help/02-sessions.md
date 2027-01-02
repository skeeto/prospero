# Sessions and modes

## New sessions

Session → New session... (<kbd>Ctrl+N</kbd>, <kbd>Cmd+N</kbd> on macOS), or New session
here... in a host's menu in the sidebar, opens the New session dialog:

- **Host**, when more than one is ready: where the session runs.
  With Docker or Podman running, "Docker: a new container" makes a
  container for the session, and the dialog asks for its image,
  workspace and network in place of the directory (see
  [Hosts](help:hosts)).
- **Working directory**: the agent's project. Type it, pick one from
  Recent, or use Browse… for the system's folder dialog (on this
  computer only). A leading `~` is the home directory of the host the
  session runs on; `~user` is not supported. The directory must exist.
- **No folder**: no project. The session gets a folder of its own in
  the state directory, deleted with it, and shows as "No folder" in
  the sidebar. It has your own instructions and skills, none of a
  project's, and those of an `AGENTS.md` put in its folder.
- **New worktree**: the session works in a new git worktree of the
  folder's repository, on a branch of its own (see Worktree sessions,
  below). Its name is suggested, and may be changed. The line below it
  says what the branch starts from, and how many uncommitted changes
  stay behind in the folder.
- **Model**: the models the endpoints list: the default first, then
  **Recent**, the models you used last on that host, then each
  endpoint's under its name, its `[model]` sections first, and last
  the `[model]` sections no endpoint lists. An endpoint that cannot be
  reached shows why, greyed out. Type in the field at the top to filter
  the list by `ENDPOINT/MODEL` (`openrouter/` keeps one endpoint's), or
  type a model it lacks, `MODEL` or `ENDPOINT/MODEL`, and press
  <kbd>Enter</kbd>. The pick holds for later sessions while the endpoint
  still lists it. The model list beside the prompt is the same.
- **Role**, when the configuration has roles: start in one, with its
  instructions, model, tools and how its commands run (see
  [Subagents](help:jobs)). A session with a role may use Plan mode only
  if the role's tools name `exit_plan_mode`.
- **Plan mode**: start in Plan mode (below). Greyed out for a role
  whose tools do not name `exit_plan_mode`, and for the built-in model
  without a role: its sessions get a small set of tools (read, write,
  edit, shell, grep and glob), without Plan mode's.

Once the session is made, the prompt box has the keyboard, so its first
message may be typed at once.

Session → New session, no folder (<kbd>Ctrl+Shift+N</kbd>, <kbd>Cmd+Shift+N</kbd> on macOS)
skips the dialog: a No folder session on this computer, with the
default model, its prompt box ready. Type `/plan` there for Plan mode.

A folder dropped on the window, anywhere on it, opens the dialog with
that folder filled in. `prospero DIR` in a terminal starts a session in DIR at
once.

## The sidebar's order

The sidebar lists sessions by recent activity: the one with the latest
message sent, turn begun or turn ended comes first, a session's
subagents counting as its own. Opening, renaming, moving or archiving a
session doesn't count, so reading an old session leaves it where it
is. Groups keep their own order, and subagents stay oldest first under
their parents. The sort button at the top of the sidebar switches to
Date created, newest first, and back, and the window remembers the
choice. A session's tooltip says when it was last active.

While the pointer is over the sidebar, rows hold still: a session that
ends its turn meanwhile moves once the pointer leaves, never from under
a click. A session from before Prospero kept this time starts at when
it was made, until its next turn.

Every heading folds by a click, and so does a session with subagents,
by its dot. A folded one's dot has a ring around it; an open one has a
thin rail down from its dot, beside what it holds: click anywhere along
the rail to fold it, which brings its heading back into view if it had
scrolled away.

The pointer on a session's row shows its actions at the right:
**Archive** (Unarchive under Archived) and **Move to Trash**, or in the
Trash, **Restore** and **Delete Permanently**. The grip at the far right
says the row drags: drag it, or the row anywhere, as below. The row
lifts out as a card that follows the pointer and says where it would
go.

## By folder

The view button, beside the sort button, switches the sidebar from
your groups to Folders: a heading for each project, the git repository
a session works in (for a worktree, the repository it was made from),
else its folder, and one for sessions with no folder. Each host has its
own. A folder comes where its newest session would, by the sort you
chose, so the project you work in now is at the top. A session's row
then shows only where it works within its folder, if not at its top,
and the + on a folder's heading starts a new session there. Archived
and the Trash are as before. Your groups are kept, just not shown, and
a session can't be dragged into or out of one in this view. The window
remembers the choice.

## Going to a session

Session → Go to... (<kbd>Ctrl+K</kbd>, <kbd>Cmd+K</kbd> on macOS) opens a palette over the
window, in any layout, Focus too, where the sidebar is hidden. Type
words from a session's title, group, folder or host, or a piece of its
id: every word must match, and title matches rank first. <kbd>Up</kbd> and <kbd>Down</kbd>
move the pick, <kbd>Enter</kbd> shows it with its prompt box ready, and <kbd>Esc</kbd>, a
click outside, or <kbd>Ctrl+K</kbd> again closes the palette.

What you type finds more than sessions, each kind under its own
heading after the sessions: layouts and panes ("focus layout", "show
jobs"), settings, as the Settings pane's search finds them, and Help's
sections. <kbd>Enter</kbd> applies the layout, shows the pane, opens Settings at
the setting, or Help at the section.

With nothing typed, it lists the sessions viewed in this window, the
latest first, then the rest by recent activity, leaving out the one
shown: <kbd>Ctrl+K</kbd> then <kbd>Enter</kbd> goes back to the previous session. Subagents
and archived sessions are listed only when typed words match them, and
sessions in the Trash never are.

## Talking to the agent

<kbd>Enter</kbd> sends the prompt. The transcript shows your messages as
Markdown, as it does the agent's: code fences, `inline code`, lists and
emphasis render, while each line break stays as you typed it and HTML
tags show as text. The agent gets exactly what you typed. With the
mouse over a message, its header shows when it was sent, or when the
agent finished it, in local time, with the date if not today. The
buttons beside the prompt box are icons in two columns, named in their
tooltips: Send (a paper plane), Stop (a square) and Pause (two bars)
on the left; Attach (a paper clip), Open working folder (a folder) and
Terminal on the right, which shows the Terminal pane with the
session's shell in its folder, as <kbd>Ctrl+\`</kbd> does, on whatever host the
session runs ([Hosts](help:hosts)). Each is always there, dimmed when
it can do nothing, so none moves as a turn begins or ends. While the
agent works, Send becomes Steer (a curved arrow). The status line
above the box begins with the session's mode, model, effort and shell,
each a list to switch it. Effort is how much the model thinks: Default
is its own, as its settings say, and a level picked holds from the next
request (changing it can cost a cache miss). What you send while it works waits at the end of
the transcript, dimmed and marked "Next step", until the agent reads
it at its next step (or marked "Queued", for a turn of its own, as it
is when sent too late for this turn), and its Withdraw button takes it
back into the box. While a plan waits for approval, a message sent
keeps planning instead, as what to change in the plan
([Plan mode](help:plan#approving)). Stop cancels the turn and kills any command it
runs, and so does <kbd>Esc</kbd>, once nothing is left for it to close: from the
prompt box, the first <kbd>Esc</kbd> leaves the box, and the second stops the
turn.

Pause holds the agent before its next model request, without ending
the turn: a response under way stops at once (its text so far is kept,
its reasoning is not), while a running command, a question waiting for
you or a subagent's work goes on, and the subagents pause too. The
status line says "paused", or "pausing" until what runs ends, and Pause
becomes Resume (a play arrow with a bar), which goes on from there. A
steer you send meanwhile waits for it. The pause outlasts quitting and
a restart, though the commands do not: opened again, the session is
still paused, and Resume goes on in a turn of its own. Stop ends a
pause along with the turn, and a message you send to a paused session
that is not working ends the pause too.

After a turn is cut short, by Stop, an error or the harness stopping,
the transcript offers Continue below the note that says so: the agent
goes on from where it was, with no message of yours, told only that its
last response was cut off. It shows there, not beside the prompt box,
so that a turn ending as you click never turns one button into another.

The line above the prompt box says what the session is doing, and
for how long. While a llama.cpp server reads a long prompt, a bar
shows how far it has got, with about how long the rest will take once
the first batch gives its pace. Tokens cost more the further into the
context they are, and the estimate allows for that as more batches
come. After one long prompt, the next on the same model, in any
session, has an estimate from the start. New sessions on a model begin
with the same text whatever their folders, unless their instructions,
memory, skills or tools differ, so a server that still has one's prompt
in its cache reads little of the next one's.

Once a turn ends, the agent's last message of it says how long the turn
worked: the time in requests the model answered, in tool calls and
compacting. Waiting for you (an ask, a question, a plan to approve), for
the endpoint's line, and between attempts is left out, and subagents
that ran at once count once. The Info button (the circled i) adds up
the session's work: the time, how much of the model's was before its
first tokens (reading the prompt), the tools' and the subagents', the
tokens sent, read from the cache and received, the requests, and the
output's rate after the first token. Once a session was opened, its
tooltip in the sidebar gives its time too.

Info's Cost row estimates what the session spent, at list prices: each
request's tokens, as the endpoint counted them, times the model's price
per million tokens (`[model] price` in Configuration, by default
Anthropic's own prices for its models), and Anthropic's price for each
web search. Every request counts, whether it answered, failed,
retried, was stopped, compacted or titled the session. Subagents' spend
is added to their parent's and shown apart. A fork, a side chat or an
import counts only its own requests: what the copied history cost is
shown apart, as before the fork. It is an estimate, not a bill:
discounts, plans and taxes are not known here, and a model with no price
known (a ChatGPT or Copilot sign-in, which a plan pays for, or a model
of another provider with no `price`) is counted as unpriced. The
built-in model costs nothing. Sessions from before Prospero priced
requests have no cost. The sidebar's tooltip gives the total too.

The session bar's gauge is how much of the model's context the
conversation takes, a tick where compaction begins, amber as it nears;
its tooltip has the numbers. A server that does not report the window
shows a count of tokens instead, and the session compacts only once
the server refuses a prompt as too long. If that refusal states the
window, the session keeps it from then on, reopened too, and compacts
ahead of it. Set the model's `context` in Settings to compact ahead
from the start. Set below the window a server reports, it caps that
window, and the session compacts as it would in the smaller one.

Attach adds files to the message: drop them on the window (but not on
the Files pane, which opens them, or while Open file asks for a path,
which takes the first), paste them, or pick them with the paper clip.
Files dropped together are attached together or not at all: when the
message has no room for them all, none are, and the note says why: how
many more fit, or that ten is the most. While files are dragged over
the window, the place they would go is outlined, with a card saying
what a drop there does ([Dropping files](help:keys#dropping-files)).
Images go to a model that takes them, as pictures. Any other file goes as text, as `read` shows it:
numbered lines, the first 2000 or so, then a note to read on. The
session keeps a copy in its own folder, so the agent can read the rest
without asking. A PDF goes as its text, extracted, a `--- page N ---`
line starting each page; the session keeps the PDF beside it, and a
model that takes images also gets the pictures on the pages it is shown,
as the message's own (at most ten images to a message). An encrypted
PDF is refused, and so is any other binary file (one with a NUL byte).
The transcript shows a folded "Attached:" line under the message.

On an Anthropic endpoint the agent's `read` shows it a PDF whole, its
text and an image of each page. Other models, and a PDF too long to
send whole, get its text, extracted, a `--- page N ---` line starting
each page, read on 2000 lines at a time; a model that takes images
also sees the pictures on the pages it reads, a scan's pages included.
An encrypted PDF is refused.

`@` in the prompt mentions a file or folder instead: a picked file's text is
attached too, and the path stays in the message, so the agent can read the
file or list the folder itself (see [Keyboard and mouse](help:keys)). A
word after `@` lists other sessions too, by title: picked, the agent is
given that session's id, to message it with `send_message`.

A long command or subagent keeps the agent from reading what you
send until it ends. Run in background, on its row, or <kbd>Ctrl+B</kbd> (also in
the Session menu and as `/background`) lets it go on by itself while
the agent goes on with you; the agent is told when it ends. See
[Jobs, todo and subagents](help:jobs).

A command's row shows the command in full, with a Copy button, above
its output. Stop, at the right of a running command's row, kills that
command alone: the agent gets what it printed so far, is told you
stopped it, and goes on. The row says "stopped".

A message starting with a command runs it instead of going to the
agent (<kbd>Tab</kbd> completes the name):

- `/compact [focus]` summarizes older messages now, keeping what the
  focus names;
- `/model [NAME]` switches the model, or picks one from a list;
- `/effort [LEVEL]` sets the model's effort (`default`: its own), or
  picks one from a list; a top-level `effort` in the configuration is
  the default for models that set no `effort` of their own;
- `/shell [NAME]` switches the shell, or picks one from a list;
- `/rename TITLE` sets the title;
- `/fork [TURN]` forks the session, or only its first turns;
- `/side` starts a side chat (below);
- `/worktree [NAME]` starts a worktree session (below), named NAME,
  else through its dialog;
- `/export [raw]` saves the transcript as Markdown, or its raw log;
- `/plan` and `/plan off` turn Plan mode on and off;
- `/nudge off` lets the agent stop with work left, with no reminder to
  go on, and `/nudge` turns those back on (see
  [The todo list](help:jobs#the-todo-list));
- `/background` moves the running command or subagents to the
  background, as <kbd>Ctrl+B</kbd> does;
- `/pause` pauses the agent, as Pause does, and `/continue` resumes it,
  or goes on after a turn cut short, as Continue does, or, with none to
  go on with (you have rewound it, say), sends what Stop left queued;
- `/NAME [args]` uses the skill NAME (see
  [Instructions and skills](help:instructions)).

A change to the session, a model switched, a mode, a new title, shows
in the transcript as a line between messages, kept with the session;
the agent does not see it. What a command or an editor came to shows
over the foot of the transcript: an error until you type or close it,
anything else for a few seconds.

## Modes

The mode list on the Prompt's status line, beside the model and the
shell, has three modes:

- **Build**: the agent works on the task, changing files as it goes.
- **Plan**: the agent explores and writes a plan for you to approve
  before it changes anything, shown amber; the list then also shows
  the plan. See [Plan mode](help:plan).
- **Bypass**, in red: the agent reads, writes and acts anywhere
  without asking. See [Permissions and asks](help:permissions) before
  using it.

Only you turn on Bypass, from this list. A subagent has its parent's
mode. Plan mode turns on or off only while the session is idle or
waiting on an ask.

## Permissions

The shield at the session bar's right end shows the Permissions pane,
and hides it again: what the agent may read, write, or never touch
without asking, granted ahead or taken back, in this session and its
subagents. The Session menu's **Permissions...** shows it too. See
[Permissions and asks](help:permissions#the-permissions-pane).

## The branch and its changes

In a git repository, the session bar shows the branch the session's
folder is on, cut in the middle if it is long (the commit, if
detached), and in amber anything under way, such as a rebase or a
merge, with its step. It is read from the repository's files: nothing
runs for it.

Click the branch for the Changes pane, and again to hide it. It lists
what `git status` does, conflicts first: each file changed, staged or
not, with the lines added and deleted, then new files not yet added.
Above them are the branch, its upstream, and the commits ahead (↑)
and behind (↓) it.

git runs only while the pane shows: as the agent's tools finish, as
the window takes the focus back, and on Refresh (the circular arrow), less often for a slow
repository, without taking git's locks or changing its index. It is
`[tools] git`, else the git on PATH (see
[Configuration](help:config)), and runs in the sandbox where the
session's commands do ([Prospero's own
git](help:permissions#prosperos-own-git)), so files you denied the session
are not listed. A session on another host has its host's git run there.

### Commits credit the model

The agent ends the commits it makes with a trailer naming the model,
as Linux's do: `Assisted-by: Prospero:qwen4-35b-a3b`. The name is the
one the model's responses give, else the id sent, either without its
folders or a `.gguf` suffix, so a llama.cpp server that answers with
its file's path still gives a short name. Where that is wrong, such as
a proxy's alias, `[model] assisted_by` names it, as written. `[tools]
assisted_by = false` asks for no trailer.

A model may forget, as small ones do. When a command of the agent's
makes a commit without the trailer, its result says so and how to add
it with `git commit --amend`. Only a new commit on the folder's branch
counts, not a checkout, pull or reset, and one already packed by git
is not read.

The agent's commands, and your `[command]` tools, see that name in
`PROSPERO_MODEL` and the session's id in `PROSPERO_SESSION`, for
scripts and git hooks of your own, whether trailers are on or not.

## Files

The Files pane shows files, each in a tab of the session shown (a
subagent's are its session's), up to eight, the one opened least
recently closing for a ninth. It stays hidden until a file opens:
Session → Open file... (<kbd>Ctrl+O</kbd>) asks for a path on the session's
host, this computer or [another](help:hosts), starting from the
session's folder, which <kbd>Tab</kbd> completes. After the
path, `:N` goes to line N and `:A-B` to lines A to B, marked with a
band until text is selected; opening it again goes there again. A file
dropped on the pane opens in a tab too, rather than being attached,
and one dropped anywhere while Open file asks fills in its path; as
files are dragged, the pane or the field is outlined where they would
go.

A file shows as text, its lines numbered and highlighted, wrapped at
the pane's width unless Wrap is off (then scrolled sideways), or a
Markdown file rendered, the Markdown box switching between the two at
the same line. A file shown is read again when it changes, as far as
anything here knows: checked as a tool, a job or a turn ends on its
host, as a turn is rewound, as the window or the pane takes the focus
and as its tab is picked or a link to it clicked, never by polling, at
most once a second; the text stays at the same line. Reload (the
circular arrow) reads it again at once, and a tab's menu closes tabs or
copies the path. <kbd>Ctrl+W</kbd> (<kbd>Cmd+W</kbd>) closes the front tab while the pane
has the focus, and <kbd>Ctrl+F</kbd> (<kbd>Cmd+F</kbd>) there finds in the file shown, its
text or its Markdown as rendered (Edit → Find in file... too). <kbd>Ctrl+G</kbd>
(<kbd>Ctrl</kbd> on macOS too) goes to a line (`N`, `N:C` or `A-B`), banded like
a link's lines (Edit → Go to line... too). Reveal (the folder) shows
the file in the file manager, and Open in editor opens it in your
editor (`[ui] editor`, or
[`[ui] editor_line`](settings:ui#editor_line) for one Prospero doesn't
know) at the line last gone to (a link's first, Go to line's, or the
current find match's, with its column), else the band's first line,
else the line at the top, without waiting for it. Reveal works for a
file on this computer, in a container's folder mounted here, or, on
Windows, in a WSL distro; for another host's it says why not. Open in
editor opens another host's file in a Terminal tab there, in that
host's editor, unless your editor reaches an ssh remote's file itself
(`gvim`'s `scp://`, Emacs's `/ssh:`, or `[ui] editor_remote`), which
then opens here ([Hosts](help:hosts#sessions-on-a-remote)); a file in a
container's folder mounted here, or in a WSL distro, still opens here
when the editor has a window of its own. A binary file says
so, with Show as text anyway; past 4 MiB or 100,000 lines only the
start shows.

The tabs last across a restart, kept with the window's layout: each
session's, in their order, with the one in front (another host's, once
it is connected: [Hosts](help:hosts#sessions-on-a-remote)), and the
window's own, shown when no session is. Each keeps its place in the
file and its band, Markdown or text, Wrap, Fit and Show as text anyway,
and Wrap's last choice holds for new tabs. A tab is read again only
once shown, so a restart reads just the file in front. A session deleted or put in the
Trash takes its tabs with it.

A file on this computer is read off to the side, as one on another
host is, so the window carries on meanwhile: "Reading..." shows if
that takes more than a moment, and Open file says "Checking..." while
it looks for the path. A file on a share or mount that stops answering
says "The file system is not responding" after ten seconds; other
files still open, and that file, or the rest of its network share, is
refused at once until it answers again, when Retry reads it. Folders
are listed off to the side as well, for Open file's <kbd>Tab</kbd>, the new
session's folder field and the folders of an '@' mention: "Listing..."
shows if that takes more than a moment, and a <kbd>Tab</kbd> pressed meanwhile
completes once the listing comes.

An editor that runs in a terminal (`vim`, `nvim`, `nano`, `hx`,
`emacs -nw`), as `[ui] editor`, `$VISUAL` or `$EDITOR` names it, opens
a file of this computer in a Terminal tab of its session instead, at
the same line and column, with the keyboard. On Linux and macOS your
login shell starts it, so your profile's `$PATH` applies
([Settings](help:config)); on Windows it is found on PATH and runs
through cmd.exe. On
Linux with no editor set at all, the tab runs the login shell's
`$VISUAL` or `$EDITOR`, else `vi`. The tab is named for the editor and
the file, as `vim notes.txt`. When the editor exits with status 0, as
after `:wq`, its tab closes and Files shows the file again, read
again, with the focus. Any other exit (`:cq`) leaves the tab with a
banner saying how it ended, and its Restart (or <kbd>Enter</kbd>) runs the editor
on the file again. Open in editor on a file already open in a tab
shows that tab. Drafts, plans and the configuration file still need an
editor with a window of its own.

An image file (`.png`, `.jpg`, `.jpeg`, `.gif`, `.webp` or `.bmp`)
shows as the image, up to 32 MiB and 16 million pixels, its size in
pixels above it. Fit, on in each new tab, scales it to the pane, larger
or smaller; off, it shows at its own size, scrolled. Reload, Reveal and
Open in editor work as for text, and a line in a link to it is passed
over. One that cannot be decoded says why.

A link to a file in the transcript, in the plan or in a Markdown file
shown here opens it too, as the agent writes them:
`[engine.cpp:42](src/engine.cpp:42)`, a range as `:40-45` or
`#L40-L45`, a heading as `notes.md#install`, or a `file:///` URL. Its
tooltip says which file. A session started here asks its agent, in
its system prompt, to link the files it mentions this way; one started
by an older version, or by `prospero run`, does not. A relative path is from the folder the
session worked in when the link was written (a fork into another
folder keeps its older links pointing where they were), and in a
Markdown file from the file's own folder, where `#install` alone goes
to that heading. A line opens the text, even of a Markdown file; a
click again goes there again. Right-click a link for Open in Files,
Open in editor (at its line and column) or Copy path. The path on a read, write or edit tool row is a link to
its file as well, a read's at the lines it read and an edit's at the
lines it changed; a click elsewhere on the row's header still folds
it.

Inline code that names a file, such as `src/engine.cpp:42`, becomes a
link too, but only once Prospero finds that file: on its host, within
the folder its relative links are from, and never by a network path,
since nobody asked for that file to be looked at. It looks only at
what is on screen, and a file not found then is looked for again only
when shown 15 seconds later or more, and one on a share that stops
answering just stays plain text. Code inside a link stays part of
that link.

An image linked as `![alt](path)`, a PNG, JPEG, GIF, WebP or BMP file,
shows in place of its alt text, sized as a browser sizes it: a pixel
of the image to a point of text at 100%, larger as you zoom in. An
image that says it is denser draws pixel for pixel on a high-density
display: one named `@2x` or `@3x`, or a PNG whose resolution says so,
as matplotlib's `dpi=200` and a Retina screenshot do. One wider than
the column shrinks to fit it, none is taller than 600 points, and none
is enlarged past its own size. A session started here tells its agent
that images show this way. An image loads by itself only from the
folder its text is from, as for links, and never through a link out of
that folder; any other says "Image outside the working folder", and
its Show loads it, and the same file anywhere, until Prospero quits. A
URL never loads, so its alt text shows, and an SVG says it is not
drawn, beside its Open in browser. A click opens the image in Files; right-click it for Open in
Files, Copy image or Copy path. When a tool, job or turn ends, each
image shown is checked, and drawn again if its file changed, so a plot
the agent writes again shows anew.

A code block of JSON marked `vega-lite` or `vegalite` (or `vega`, with
a Vega-Lite `$schema`) shows as the chart its spec describes, drawn
here, in the theme's colors, from a subset of Vega-Lite: bar, line,
area, point, rule, text, tick, rect (heatmaps) and arc (pie and donut)
marks, layers, aggregates, bins, time units, stacking, and filter,
fold and calculate transforms, whose expressions (`datum.price > 100`)
are a small subset of Vega's: fields, literals, arithmetic, comparisons,
`&&`, `||`, `?:` and a few functions such as `isValid`, `round` and
`year`. Selections, tooltips and other interaction in a spec are left
out. It shows as code until its closing fence comes, then as
the chart, though its message still streams. Point at a mark for its
values. Over a chart, Copy copies its spec, and Source shows the spec
as code, with Chart (or Show chart when right-clicking the code) to go
back; right-click it for Show source, Copy source or Open data in
Files. A chart that isn't drawn shows its code under a dim line saying
why, such as "Chart not drawn: not JSON (unexpected character at
120)", "the mark boxplot isn't drawn here", or "its fence isn't
closed". A spec's data is in it, or in a CSV, TSV or JSON file its
`data.url` names, read as an image is: by itself only from the folder
its text is from, so one outside says
"its data is outside the working folder" with a Show button, and never
from the web. A data file is at most 8 MiB of CSV or TSV, 2 MiB of
JSON, or 100,000 rows; past that it says "too much data". When a tool,
job or turn ends, a chart's data file is checked like an image, and
the chart drawn again if it changed, so a CSV the agent rewrites shows
anew.

A code block marked `mermaid` shows as the diagram it describes, drawn
here in the theme's colors. That means eleven kinds:

- Flowcharts (`flowchart` or `graph`): boxes of every shape in brackets
  and the usual ones by name, subgraphs, each running its own way if it
  likes, every link and its text, and styles.
- Sequence diagrams (`sequenceDiagram`): participants and actors, those
  created or destroyed on the way, every arrow, activations, notes,
  blocks such as `loop` and `alt`, boxes around participants, and
  message numbers.
- State diagrams (`stateDiagram-v2`): states and what they say, starts
  and ends, states within states and parts of one side by side, forks,
  joins, choices and notes.
- Class diagrams (`classDiagram`): attributes and methods, abstract ones
  slanted and static ones underlined, what a class is (`<<interface>>`),
  every relation and how many it joins, namespaces and notes.
- Entity relationship diagrams (`erDiagram`): entities, their attributes
  with types, keys and comments, and how many of each a relation joins,
  in signs or in words.
- Gantt charts (`gantt`): tasks in rows, each section in a color, at
  dates, clock times, after others or until them. Those done are paler,
  critical ones outlined, milestones dots, a `vert` is a line through all,
  and days off (`excludes`) are shaded and make a task longer.
- Pies (`pie`): each slice's share beside it and, with `showData`, its
  value in the legend.
- XY charts (`xychart-beta` or `xychart`): bars and lines over
  categories or numbers, upright or, with `horizontal`, on their side.
  Bars of several series stand side by side, and a series' name is in the
  legend. Values may have a unit, such as `$1200` or `45%`, the same for
  all of an axis, and `null` leaves a gap.
- Mindmaps (`mindmap`): topics from left to right, each branch in a color
  of its own.
- Sankey diagrams (`sankey-beta` or `sankey`): what flows from one node
  to another, each flow a ribbon as thick as its amount, with what goes
  through a node under its name. Amounts may have a unit, such as
  `$1,200` or `45 TWh`, the same for all.
- Git graphs (`gitGraph`): commits, merges, cherry-picks and tags, each
  branch a row in a color of its own, from left to right. With `TB:` or
  `BT:` it is a log down or up the page, a row per commit.

A diagram wider than the column is laid out again to fit: with its text
wrapped sooner and, but for a sequence, a mindmap or a Sankey diagram,
in more rows or turned to run down the page. One that still doesn't fit
is drawn smaller. Click one, or right-click it for Open larger, and the
Diagram window shows it as its source has it and at full size, or, with
Fit, no larger than the window has room for, which a Sankey diagram
fills; Esc closes it. Point at a ribbon of a Sankey diagram for its
amount and its share of both its nodes, or at a node for what goes in
and out of it, and in a git graph at a commit or a branch's name for all
that is known of it. A pie, a Gantt chart or an XY chart is a chart: it
takes the width there is, in the window too, and says what a slice, a
task or a bar is when you point at it. A color that the source gives a
box, a Sankey diagram's nodes or flows, or an XY chart's series keeps
its hue, made to suit the theme; the colors of text and of links
(`linkStyle`), fonts, themes, icons and `click` are left out. Copy,
Source and Diagram (or Show diagram) work as a chart's do. Any other
kind shows its code under a dim line saying so, "Diagram not drawn:
timeline isn't drawn here", and source that can't be read says where,
"Diagram not drawn: line 4: can't read ...".

Math written as TeX draws as a typeset formula, as KaTeX draws it and
in its fonts: inline between `$` and `$`, or `\(` and `\)`, and on
lines of its own between `$$` and `$$`, or `\[` and `\]`. A `$` opens
a formula only after a space or punctuation, with no space just
inside, and closes one only before a space or punctuation, so prices
such as "$5 and $10" stay text; `\$` is a plain dollar sign. A formula
is a single unit: a double click selects it, Copy gives its TeX with
its delimiters, and right-clicking one offers Copy LaTeX. Most of what
models write draws: fractions, roots, scripts, sums and integrals,
`\left` and `\right`, accents, matrices, cases, aligned equations,
`\text`, `\color` and `\tag`. One that doesn't, such as one with a
`\newcommand` or a command it doesn't know, shows as code, with why in
its tooltip or, for one on its own lines, a dim line above it, such as
"Math not drawn: unknown command \foo". A formula still streaming is
text until its closing delimiter comes.

An HTML or SVG file (`.html`, `.htm`, `.xhtml`, `.svg`) has Open in
browser: in a link's menu, in its Files tab's menu and toolbar, and
beside an SVG image. HTML opens in your browser; an SVG opens in what
your system opens SVG files with, a browser on Windows, an image
viewer on some Linux desktops. It opens only on your click, and only
a regular file that is still HTML or SVG once its links are followed,
so a page named `x.html` that links to a program opens nothing. What
opens is a copy, at most 32 MiB, in Prospero's state folder, where
copies a day old are deleted as it starts, so a file changed after
that check opens no program either; open it again to see the page as
it is now. A page's copy still loads its images, styles and scripts
from its own folder. A file in a container or WSL is copied from where
this computer sees it, and a file on an ssh host from there, without
the files it links to.

## The session's menu

Right-click a session in the sidebar, or open the Session menu, for:

- **Rename...**. A session is titled from its first prompt at once,
  and after its first turn by its model, which names what the session
  turned out to be about (a first prompt of six words or fewer stays
  the title). Your own title replaces either, and nothing replaces
  yours. See [Session titles](help:config#session-titles).
- **Move to group**: an existing group, New group..., or Remove from
  group. Groups head the sidebar; a group's own menu renames,
  archives, ungroups, reorders or moves it to the Trash. Or drag the
  session, with its subagents, onto a group's heading, onto Archived,
  onto another session to join it there, or below the list to take it
  out of its group. While you drag, a strip at the foot of the sidebar
  offers Archive, New group... (named as you drop it) and Move to Trash,
  however long the list. Hold the drag just above it, or just under the
  pane's top, to scroll the list; an arrow over the strip says there is
  more below. <kbd>Esc</kbd> cancels a drag. A session never moves
  to another host, and dropping it never changes the sidebar's order.
- **Fork**: a new session with a copy of this conversation, titled
  "(fork)", which starts in Build mode. It shares the session's work
  folder (see [Temporary directories](help:permissions#temporary-directories)),
  but a No folder session's fork gets a copy of the folder it works in.
- **Fork into another folder...**: a fork that works in a folder you
  pick, on the same host, while this session stays where it was. Its
  agent is told of the move, and that paths earlier in the conversation
  meant the old folder. The new folder's instruction files, memory and
  skills apply. Edits made before the fork can't be rewound from the
  fork, and "always allow" answers for paths in the old folder are
  dropped. Unless you switched the session's shell, the fork starts in
  the default shell as it is now, with that shell's network. It shares
  the work folder, but for a No folder session's, the old folder itself.
  Only between turns.
- **Start a side chat**: a fork you can make while the agent works
  (below).
- **Start a worktree session...**: a fresh session, nested under this
  one, working in a worktree of its own (below).
- **Switch model**: a configured model, or another typed in.
- **Switch shell**: a `[shell]` section of your configuration, or
  `bash` or `zsh` (not on Windows), `sh`, `powershell` or `cmd` where found, as the picker beside the model's
  offers. Commands run there from then on; the agent is
  told at its next request, once, and again after a compaction. A
  subagent starts in its parent's shell. If the shell's program is
  gone when the session opens again, commands run in the default
  shell, and the agent is told. Each command starts in the session's
  folder; neither a `cd` nor an export carries to the next. A session
  whose shell was bash (builtin), removed in 0.25.0, resumes in the
  default shell, and the agent is told that `cd` no longer carries.
- **Permissions...**: what the agent may reach without asking
  ([Permissions and asks](help:permissions#the-permissions-pane)).
- **Share with mobile...**: read the session on your mobile device, prompt
  it and answer its asks from there ([Mobile](help:mobile)).
- **Export**: Markdown..., with or without reasoning and tool calls, to
  a file or the clipboard; or Raw log..., the session's log as it is.
- **Archive**: move it under Archived, at the end of the sidebar.
  Unarchive brings it back.
- **Move to Trash**: it goes, with its subagents, under the Trash
  heading at the end of the sidebar (below). A toast's Undo brings it
  back at once.
- **Delete Permanently...**: remove it, with its subagents, for good,
  once you confirm, without the Trash. Where the Trash is off, this is
  **Delete...**.
- **Copy session ID**.
- **Open working folder**: the folder the session works in, in Finder
  or Explorer, as the folder button beside the prompt box opens it (in
  a container, only a folder here mounted at `/work`). **Open session
  folder**: its folder in the state directory, with its log, plan and
  command output. **Open scratch folder** and **Open work folder**: the
  folders for its scratch files and the files the agent keeps, known
  once the session is opened (see
  [Temporary directories](help:permissions#temporary-directories)).
- **Open in external terminal**: a terminal window in the folder the
  session works in, apart from the Terminal pane, running the
  session's shell (a POSIX sh as a login shell), or where that is
  `/bin/sh` or bash on Linux and macOS, the terminal's own. Its
  `[shell]` section's `env.NAME`, `path_prepend` and `path_append`
  apply, as to the agent's commands, and a WSL shell opens in its
  `distro` (but not on macOS, where Terminal keeps its own
  environment). On a remote it is a shell there, over
  ssh (`ssh -t`, so it may ask for a password) or WSL, and in a
  container a shell inside it by its runtime (`docker exec -it`), as
  the agent's user there. The terminal is
  `[ui] terminal`, else Terminal on macOS, Windows Terminal (or a
  console) on Windows, and elsewhere `$TERMINAL` or the first of the
  usual ones found.
- **New terminal tab** (<kbd>Ctrl+Shift+\`</kbd>): another shell in its folder, in
  a tab of the Terminal pane. From another session's row in the
  sidebar, that session is shown first, with its tabs. A session has at most 8 tabs, and a host
  16 open, an editor's tab from Files' Open in editor among them. An
  editor's tab has a file open: quitting asks first, as for a tab
  running a program, and says that its unsaved changes would be lost;
  its menu's Close and Kill hang the editor up, and Restart runs it on
  the file again.
- **Close**: stop its background jobs, deny what it asks from then on,
  and let it go from memory in this window. Its subagents in the
  background go on, but what they ask is denied as well. Opening it
  again reads it back. One that is [shared with mobile
  devices](help:mobile) only leaves the window: its jobs go on, and what
  it asks waits, until the sharing ends.

Most of these wait until the turn ends.

Right-click in the transcript to Copy Message, or to fork there: Fork
before this prompt puts that prompt in the fork's box to edit and
send, with the files and images it carried, and Fork after this turn
keeps the conversation up to that point.

## The agent and your terminals

The agent can read the session's Terminal pane tabs with its
`read_terminal` tool: a list of them, newest first, each with its
number (the tab's tooltip shows it, as "Terminal 7"), and a tab's last
lines as its screen and history show them, up to as many as the tab
keeps, at most 2000. It reads the tab you used last unless it names
one. A tab whose shell ended stays readable until you close it.

Where the tab's shell marks its commands (see [Shell
integration](help:sessions#shell-integration)), the agent can read its last
commands instead, up to 32, oldest first: each one's command line,
folder, exit code or that it still runs, how long it took, and its
output, a long one cut to its first 20 and last 80 lines. This is how
it sees how something you ran went, such as a build or the tests,
without reading past it; the list of tabs says what each one is
running. In a shell that marks none, it gets the tab's lines.

Ask it to tell you when something running in a tab is done ("when the
tests in terminal 2 finish, tell me if they failed"), and it waits for
that command as for a background job: it ends its turn, and the
command's end starts a new one, with its exit code and output, so it
can answer without you prompting again. This counts toward `[tools]
auto_resume`, as a job's end does; past it, the agent hears at your
next prompt. Where the shell marks no commands, it waits until no
program but the shell has the terminal. A subagent cannot wait.

To ask about something in a tab yourself, use Ask about this
(<kbd>Ctrl+Shift+L</kbd>, or on the tab's right-click menu). It
attaches a text file to the session's prompt, which takes the
keyboard: the text selected in the tab, if any; else a command with
its folder, exit code (or that it still runs), how long it took, and
its output, its first 50 and last 200 lines if longer. The menu takes
the command whose lines you right-clicked, the key the last one run.
In a shell that marks no commands, it attaches the tab's last 200
lines. It
cannot type, and runs nothing. A subagent reads its session's
tabs, and a side chat in the same folder its original's. The tool is
offered to sessions you open while `[terminal] agent` is on (the
default), and refuses once you turn it off.

What you type at a password prompt is hidden from it as `[hidden]`,
wherever it shows: a prompt with echo off, or a line that asks for a
password, passphrase, PIN, secret or token, and a line typed just
ahead of such a prompt. So are the values of secret settings, such as
an endpoint's `key`. A secret of six bytes or more is hidden anywhere,
a shorter one only as a whole word. Not hidden: a password you type
into a shell before you ever type it at a prompt, and what a program
prints of secrets Prospero does not know (`env`, `cat .env`). In a
shell without a line editor, such as dash, a command typed just
before a password prompt may be hidden too.

### Running the agent's commands

A code block in the agent's reply tagged with a shell (`sh`, `bash`,
`zsh`, `ksh`, `powershell`, `pwsh`, or on Windows `cmd`) has a Run
button beside Copy while the mouse is over it, and Run in Terminal on
the right-click menu. It types the block at the prompt of one of the
session's Terminal tabs, as a paste and <kbd>Enter</kbd>, so that it runs in your
shell, and stays in its history: a tab whose shell is of the block's
family (a POSIX shell for `sh`, `bash`, `zsh` and `ksh`, PowerShell for
`powershell` and `pwsh`, cmd.exe for `cmd`) waiting at its prompt with
nothing running, in the session's folder, the tab shown if it is one,
else the right-most, which comes to the front. With none, a new tab
opens, in the session's folder, with your shell if it is of that
family, else one that is, and the block goes in at its first prompt. A
tab whose shell has gone to another folder (`cd`) is passed over, since
the agent wrote the block for the session's folder; only when no more
tabs can open does Run take it, and its tooltip says where it is. A
shell without [shell integration](help:sessions#shell-integration)
doesn't say its folder, and its tab is taken wherever it is. A block whose lines are prompts
and output, or that holds characters that would not show, has none.

While the block runs, Run shows its tab and types nothing again; once
it is over, Run types it again. A tab waits at its prompt when its
shell has said so: zsh, bash and PowerShell, with `[terminal]
integration` on, mark each prompt and each command they run. Another
shell waits at its prompt when the last thing typed in it was <kbd>Enter</kbd>
and nothing runs; a line half typed, or a quote left open (`quote>`),
keeps a tab from taking a block. Where its shell marks its commands,
the agent hears how the block ended, its exit code and its last lines
(secrets hidden), with its next request; it is not woken for it. The
agent is asked to put commands that only you can run, such as one that
asks for your password, in such blocks.

### Opening files from a tab

<kbd>Ctrl</kbd>+click (<kbd>Cmd</kbd>+click on macOS) on a path a
program printed, such as a compiler's `src/main.c:120:5: error`, shows
that file at that line; the pointer is a hand over one it can open.
A relative path is from the folder of the command that printed it,
even once the shell has moved on, else the tab's folder. A web
address opens in your browser. A link a program makes with OSC 8,
as `ls --hyperlink` and some compilers do, opens what it links to: a
`file://` link in Files, its host taken as the tab's, which in a
remote session is that host.

### Shell integration

With `[terminal] integration` on (the default), a tab's zsh, bash or
PowerShell runs Prospero's hooks around your own startup files. At each
prompt they say which folder the shell is in, and they mark where the
prompt begins and ends, each command line it runs, and that command's
exit code. Each mark carries a secret of the tab's, so a program's
output can't fake one. From the marks a tab keeps a record of its last
32 commands: the line as you typed it, its folder, when it ran, its
exit code, and where its output is in the tab's screen and history.
Output scrolled out of the history, or cleared with it (`clear`), is
gone from its record too. A tab whose shell ended starts again, with
Restart, in the folder its shell was last in.

The hooks go only into a shell started as itself: zsh or bash alone or
with `-l`, PowerShell alone or with `-NoLogo`. Another shell (fish, sh,
cmd.exe), or one given other arguments, runs as it would anywhere, and
a tab of it knows only the folder it opened in. A shell started inside
a tab (`bash` typed at its prompt, or `ssh`) has no hooks either: until
it exits, the tab knows the outer shell's folder and command.

## Side chats

A side chat asks about a session without disturbing it, even while its
agent works: Start a side chat in the transcript's right-click menu,
in the Session menu, or `/side`. It is a fork of the whole
conversation so far, titled "(side chat)", shown under its session in
the sidebar, and the up arrow on its bar goes back to it. From the transcript, the text
selected is quoted (`> `) in its box, ready for your question below
it. It waits for you: nothing is sent until you send it.

The side chat's agent is told that it is a side chat, and that the
main agent may still be working, so that it changes no files unless
you ask. It has every tool all the same. Calls the main agent had
under way are closed in the copy as still running there, and its
background jobs run on there alone.

## Worktree sessions

A worktree session works in a git worktree that Prospero makes for it,
on a branch of its own, so that it can change and commit files while
other sessions work in the folder. Start one from a folder with New
worktree in the New session dialog, or from a session with Start a
worktree session... in the transcript's right-click menu or the Session
menu, or `/worktree [NAME]`. The second starts fresh, with none of
the session's conversation, on the session's model, nested under it,
made even while its agent works; the selection, if any, is quoted in
its box, and its first prompt gives its title. Its agent knows which
session it came from: once its work is done, ask it to report to that
session, which can then review and merge its branch.

- **Where**: `.prospero/worktrees/NAME` in the repository's main
  checkout, on branch `prospero/NAME` (`[worktree] branch_prefix`),
  at the same subdirectory as the folder. A `.gitignore` there keeps
  the worktrees out of git status and searches.
- **From**: the folder's HEAD, or the session's, as the session is
  made. Uncommitted changes stay behind.
- **Making it**: git checks it out in the background; the session is
  there at once, and its first turn waits, "making the worktree". The
  repository's `post-checkout` hook runs then, in the sandbox where the
  session's commands do ([Prospero's own
  git](help:permissions#prosperos-own-git)). If it fails, the worktree is
  used anyway, and a note shows what the hook said.
- **The agent** is told where it works and on which branch, to commit
  there, and to leave the main checkout alone. One started from a
  session is told that session's id, and to report its branch and
  commits there with `send_message` when done or asked. Sessions in the main
  checkout ask before changing files in a worktree.
- **Archived, in the Trash or deleted**: once every session working in
  a worktree is,
  it is removed if git calls it clean, and its branch deleted only if
  merged into the branch it was cut from. A worktree with uncommitted
  changes is kept, and a note says so. On Windows, files in use (as by
  a program still running there) stay behind in its folder, which must
  be deleted before the worktree can be made there again. Unarchiving
  or restoring the session, or starting a turn in it, checks the branch
  out again at the same place.
- **Subagents** may get worktrees of their own too, from the agent's
  task tool (see [Subagents in worktrees](help:jobs#subagents-in-worktrees)).
  Those go once their branches are merged, or at once if they committed
  nothing, as well as with their session's archive.

## The Trash

A session moved to the Trash, by its menu, its group's, its row's
trash icon, or a drag onto the strip at the foot of the sidebar, is kept under the Trash heading
for `[sessions] trash_days` (30 by default), then removed for good.
Each row says how long it has left. It does not open there: its menu's
**Restore** puts it back where it was, as does dragging it out onto a
group, Archived or the list. **Delete Permanently...** removes it now,
and **Empty Trash...**, on the Trash heading's menu or the Session
menu, removes all of it, once you confirm. A host's engine keeps its
own Trash, by its own configuration, and empties what is due when it
starts and every hour. `trash_days = 0` turns the Trash off: deleting
is then at once, once confirmed, and what was in the Trash goes.

A container made for sessions keeps its Trash here instead: its last
session moved there stops it, restoring one starts it again, and its
sessions removed for good remove the container too.

Removed, a session's log and files are deleted from the state
directory, which is not a secure erasure: the disk, backups, and the
model's provider may still hold copies, and a worktree's unmerged
branch is kept. Delete Permanently only skips the wait in the Trash.

Bring the work back as with any branch, such as with `git merge` in
the main checkout.

## Undo and rewind

A tool row that changed a file has an Undo button (a curved arrow) at
its right, which puts back the file as it was before that call, and
every file changed after it. Files that commands changed are not
tracked, and cannot be put back this way.

Each of your prompts has Rewind to here (a clock). It takes the
conversation back to just before that prompt, in the same session,
and puts the prompt back in the box to edit and send again, with the
files and images it carried, as the session kept them, so sending it
again sends them again. The turns
from there on leave the conversation, so the agent no longer sees
them, though the session's log keeps them. The confirmation also
offers to put back the files the agent's file tools wrote or edited
from that turn on; a file changed since by something else is left
alone, and the card says so, with Put back anyway... to overwrite it.

A card marks the rewind, with Undo rewind, which brings the turns back
and the files as they were before the rewind, and takes the prompt,
and what it brought, out of the box again. It is offered until the
next message is sent, also after a restart. Rewinding works only while
the session is idle (no turn, subagent or job running), and not to a
prompt before the latest compaction, which summarized it: there the
clock puts back files alone, where any changed. Subagents started in
the turns taken out stay in the sidebar.

## Import

Session → Import session... makes a new session from a raw log exported
here or on another machine, on the host, in the directory and with the
model you pick. It keeps the conversation, and drops what refers to
the old machine: allowed directories, snapshots, output files, images,
subagents and jobs. It is titled "(imported)" and starts in Build
mode.
