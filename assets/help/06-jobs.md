# Jobs, todo and subagents

## The todo list

For a longer task the agent keeps a todo list, which the Todo pane
shows, with how many items are done. If a turn ends with items left
undone, the agent is reminded of them: it goes on, or answers that it
waits for you, and the turn ends. In Plan mode, where a turn may end
with a question or an answer, it is not reminded.

To let the agent stop when it chooses, send `/nudge off`: for the rest
of the session it is reminded neither of items left nor of work it
announced ("Let me run the tests") but did not do. The pane then says
"nudges off" beside the count, and `/nudge` turns the reminders back
on. `[tools] nudge = false` turns them off in every session, but for
those where you sent `/nudge`. Subagents are reminded either way, as
their parent waits for a report, and so, whatever the setting says, is a
session nobody has open, such as a `prospero run`: nobody is there to
tell its agent to go on.

## Background jobs

A shell command still running at its timeout (two minutes, unless the
agent asks for another, up to ten) is not killed: it moves to the
background as a job, and the agent goes on. The agent may also start a
command in the background at once. It reads a job's output while it
runs, and is told when it ends.

You need not wait for the timeout: Run in background, on the running
command's row, or <kbd>Ctrl+B</kbd>, moves it to the background as a job now,
and the agent goes on, so that you can talk to it while the command
runs. The agent is told that you moved it, and is told when it ends,
as for any job. Only you can do this; the agent cannot. With 16 jobs
running already in the session, it is refused. Or Stop, right of it,
kills the command, and the agent goes on with its output so far.

Your own commands (`[command NAME]`) run as shell commands do, with
Run in background and Stop on their rows. Each has its own `timeout`
(two minutes by default), at which it becomes a job where the session
has the job tools, and is killed where it has not.

The Jobs pane lists the session's jobs, newest first. Each is named
by the agent's description of its command, if it gave one, with the
command under it; else the command is its name. Hover for all of the
command and the job's number, which the agent knows it by ("how is job
3 doing?"). Right of it are its output size and run time, and Kill while
it runs (else how it ended). Kill stops a job and what it started, and the
agent is told.

- `[tools] job_timeout`: seconds a job may run, unless the agent asks
  for another limit (1800 by default, at most `job_timeout_max`, 7200).
- `[tools] auto_resume`: when a job ends while the session is idle
  (or a terminal command the agent waits for, see [The agent and your
  terminals](help:sessions#the-agent-and-your-terminals), or a
  [plugin](help:config#plugins) has news for the agent), the session
  starts a turn by itself to report it, at most this many
  times an hour (30 by default; 0 for never, -1 for no limit). Past
  that, the job's end waits for your next message, and a note says so.
  So does the end of a job that came during a turn you stopped: a Stop
  starts nothing.

While it may resume, the agent is told so, and that it may end its turn
to wait for a job rather than check on it. One that reads a running
job's output again with nothing new, or runs only `sleep` while a job
runs, is told plainly to stop and end its turn. A turn that ends saying
it will wait for a job it started isn't pushed to go on, nor one that
waits for news from a plugin it used.

Closing a session stops its jobs, and so does quitting. While it is
[shared with mobile devices](help:mobile), they go on as you close it,
until the sharing ends. Another
session's message or a plugin's news may start a turn in a session that
isn't open. What that leaves running goes on, and its end starts the
next turn, until you open the session and close it.

## Subagents

The agent may hand a task to a subagent, a session of its own with its
own conversation, which reports back when done. Several may run at
once. Each runs in a role:

- `general`, every tool, the default;
- `explore`, which finds and reads code to answer a question, and
  changes nothing;
- any `[role NAME]` in the configuration, but one that chats (below).

A role's `tools` are read left to right: `*` is every tool, `default`
those a role has when it names none (every tool but desktop), and
`-NAME` takes one away. So `tools = default desktop` adds the desktop
tool, and `tools = * -shell` gives every tool but the shell. A list
that begins with `+NAME` or `-NAME` changes what the role has without
one: `[role explore]` with `tools = +rg` keeps explore's tools and
adds the rg command. The New
session dialog's Role starts a session in a role, too.

Plan mode's tools and `ask_user` come only by name, never with `*`
or `default`. With `exit_plan_mode`, a session in the role may use
Plan mode, from the New session dialog's Plan mode box as from
`/plan`. With `enter_plan_mode` as well, its agent may ask to plan
first. With `ask_user`, it may ask you questions, in a session you
started in the role. So
`tools = default exit_plan_mode enter_plan_mode ask_user`. A subagent
never plans or asks you questions on its own, whatever its role says.

A role's `prompt` is added to the system prompt. A longer one can go
in a file, `prompt_file = roles/writer.md`, relative to the
configuration file that sets it (or absolute, or under `~`), added
after `prompt`. It is read as each session starts, so an edit counts
from the next session on. An include by URL cannot set it.

A role may always load skills: `skills = code-review checklist` puts
each one's instructions in the system prompt after the role's
prompt, so the agent has them from the start rather than calling the
skill tool, and other roles can share the same skill. They add to
`[skills] load`, which every session loads, and `-NAME` takes one of
those away, as in `skills = -notes code-review`. A subagent loads its
own role's skills, never its parent's. A skill hidden from the agent
loads too; one disabled under `[skills]` does not, nor one from
another computer or a plugin. A name with no skill is left out, and the
session says so when it starts.

A role's `sandbox` (`yes` or `no`) and `network` (`full`, `external`,
`localhost` or `none`) say how commands run in its sessions as they
begin, as if you had chosen them in
[the Permissions pane](help:permissions#the-permissions-pane), where you
can change them at any time:

    [role offline]
    description = Works with no network
    tools = default -web_search -web_fetch -task
    network = none

A limited network turns the sandbox on. It limits commands only: the web
tools, your MCP servers and your own commands keep the whole network, so
these `tools` leave them out, and `task`, whose subagents would have
them. In a subagent, a role only takes from what its parent's commands
have, and never lets them out of the sandbox. So does a role from an
included file, in any session.

A role's `name` shows over the agent's messages instead of Agent. With
`kind = chat` its sessions are chats, as in a messaging app: the agent
is told so, rather than that it is a coding agent, and its `prompt` or
`skills` say who it is. A message shows once it is whole, and dots
show while one is written for longer than a moment. The work between
messages, tool calls and reasoning, is left out: turn off Messages
only above the transcript to see it. The agent is not reminded to go
on when it stops with something left to do, and no task may take the
role. Tools, skills and the model work as in any role:

    [role miranda]
    name = Miranda
    kind = chat
    prompt_file = roles/miranda.md

A subagent shows under its parent in the sidebar, folded away by its
arrow. A subagent cannot be resumed, so once three or more under one
parent are finished, they gather in a "finished" row of their own
after the rest, folded until you open it. Those still at work, asking
something, or in view stay listed. In the parent's transcript, its task row has Open subagent (or
Answer the subagent, when it asks something). While the subagent works,
a line under the row's header shows how long it has run, the tool calls it has made, how
full its context is, and its todo list's items done, as in
"2 min 5 s, 14 calls, 38% context, todo 2/5", so you can follow it
without opening it. Task calls end in order, so a subagent that
finishes before those started ahead of it says "finished after" and
its time stops there, while its row waits. A subagent moved to the
background keeps the counts while it works. The up arrow above
the subagent's own transcript goes back to its parent. That bar also
shows the subagent's model. A subagent has its parent's mode and
allowed directories, and cancelling the parent cancels it.

After a subagent's report, the parent is told what the task took: how
long it worked, the most of its context window it used, how often it
compacted, and how many requests it made. A parent that hands out a
large job in pieces can size the next piece by it. It is also told the
subagent's session, unless that is on another host, so that it can send
it a message.

### Subagents in the background

The parent waits for its subagents to report. Run in background, on a
task row at work, moves that subagent to the background, and <kbd>Ctrl+B</kbd>
every subagent the turn waits for: the parent's call ends at once,
saying so, and the parent goes on while the subagent works. When the
subagent is done, its report (or how it failed, or that it was
cancelled) comes to the parent as a notice, which starts a turn of the
parent's if it is idle, even if it was closed meanwhile. The task row
says the subagent is still at work, and the subagent's own session
bar that it reports in the background.

A message from the parent to a subagent that has reported, as to have
a reviewer look again, brings another report the same way: what the
subagent says last goes to the parent, whose turn may end meanwhile.
While a subagent works in the background, the parent is not reminded
of todo items left, as its report will bring it back.

Cancelling the parent leaves a subagent in the background at work, as
it does jobs: stop it from its own session. A subagent that is stopped
or fails, though, stops those it messaged for more, as nobody is left
to read their reports. Quitting or restarting Prospero stops one as it
stops any turn, and then its parent is not told.

### Subagents in worktrees

Subagents share their parent's files, so two of them must not change
the same ones. The agent may instead start a subagent in a
[worktree](help:sessions#worktree-sessions) of its own, which is made
for it: a new worktree in `.prospero/worktrees`, on a branch of its
own (`prospero/NAME`, named after its task) cut from its parent's
HEAD. Several such subagents may change the same files, each on its
branch, and the parent reviews and merges their work, as you would
worktree sessions'.

- **Its work**: the subagent is told to commit on its branch before it
  reports, and its parent's uncommitted changes do not go with it.
  After its report, the parent is told what git found there: the
  worktree, the branch, its commits, and any files left uncommitted.
- **Merging**: the parent merges the branch into its own from its own
  checkout (`git merge`). Its file tools ask before they change the
  subagent's worktree; it may build and test there with the shell, or
  send the subagent a message to have it change or rebase its branch.
- **Removal**: a subagent that committed nothing has its worktree and
  branch removed once it reports. Otherwise they stay until a turn of
  the parent's in which the branch got merged, and go when that turn
  ends. Only a merge counts, not a squash or a cherry-pick: such a
  branch stays until its session is archived or moved to the Trash,
  which removes a clean worktree as for any worktree session, and
  keeps a branch not merged. A worktree with uncommitted changes is
  kept.
- **Working again**: a message to a subagent whose worktree was removed
  makes it again, from its branch, for that turn. Opening it only to
  read does not.
- **Grants**: the parent's grants and denies in its checkout hold in
  the subagent's worktree, at the same places.

It needs a git repository with a commit. A session in a folder that
is not in a repository yet may make one first, as a new project's may,
and then start such subagents. It is not offered in plan mode, in a
session of no folder, or on another host. The subagent's terminal tabs
are its own, in its worktree.

### Subagents on other hosts

A task may run on one of your [remote hosts](help:hosts) instead: the
agent's task tool names it as `host`, and on Windows that includes each
WSL distro, as when the agent works in Windows but needs Linux. The
subagent is a session there, under that host's own configuration, tools
and permissions, and only its report comes back. Its role and model are
that host's, and it starts in Plan mode if its parent plans, else in
Build. Its commands get no more of the
[network](help:permissions#network) than its parent's do, also when you
change that while it works; a host whose engine is too old to hold them
to it gets no such subagent until you deploy a new one. In a WSL distro
it works in its parent's folder as the distro sees it (`C:\work` is
`/mnt/c/work`); over ssh, in its home directory, sharing no files with
this machine.

Its parent's engine reaches the host itself, as its shell could run
`ssh` or `wsl.exe`, so this needs no window. The window reaches it
too, by the same name, to show it under its parent, marked "on NAME",
and to answer its asks. After Disconnect, the window leaves that host
alone, and the task row says that the subagent's asks are denied;
Open subagent connects again. `subagents = no` in a `[remote NAME]`
section keeps the agent off that host.

A subagent may start subagents of its own, but theirs cannot. It is
told to wrap up after `[tools] task_budget` model requests (200 by
default), and stopped at half as many again.

## Sessions talking to each other

The agent can list the other sessions on its host and send one a
message, which it reads at its next step, or which starts a turn if it
is idle. Such a message shows as from that session, never as yours,
and never counts as your permission. One that comes during a turn you
stop waits for your next message, and is kept if you quit meanwhile.
