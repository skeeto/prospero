# Plan mode

In Plan mode the agent explores and writes a plan before it changes
anything, and you approve it first. Turn it on with the New session
dialog's Plan mode box, with Plan in the mode list on the Prompt's
status line, or with
`/plan` (`/plan off` turns it off). The agent may also ask to plan
first: Plan first agrees, and Go ahead without lets it work as before.
In Bypass mode it cannot: the agent is told to go on instead, so it
neither stops to ask nor leaves Bypass once a plan is approved.

The mode may change at any time, mid-turn too ("Oops, I want to be
planning"). The turn goes on: its next tool call is held to the new
mode, so a write after Plan is picked is refused, and the agent is
told of the change at its next step. Subagents running then follow.

## While planning

- The file tools may write only the session's plan file, `plan.md` in
  the session's folder in the state directory, and scratch files in
  the session's own temporary folder (notes, test inputs), both
  without asking. Your project's files and the system's shared
  temporary folders stay unchanged.
- The agent is told to run only commands that change nothing. With
  [the sandbox](help:permissions#the-sandbox) on, the programs they
  run can write only the plan file, scratch, the temporary folders and
  the repository's own caches.
- Your own commands (`[command NAME]`) are offered too. Paths they
  write are held as the file tools' are, to the plan file and the
  scratch folder, but a program that runs your project's code (`make`,
  a test runner, git with its hooks) can still change anything: set
  `readonly = no` on those. One given its words as given (`<x:any>`)
  runs only with `readonly = yes`.
- The desktop tool may only look.
- Subagents plan too.

The mode list shows Plan in amber, and lists Show the plan, which opens
the Plan pane. A subagent's mode is its parent's: its Prompt shows an
amber Plan mode button instead, which opens the Plan pane.

## Approving

When the plan is ready, the agent asks for approval with a card that
shows it:

- **Approve plan** ends Plan mode: the session goes to Build, and the
  agent carries out the plan as the file has it then.
- **Approve, clear context** does the same in a clean context: the
  conversation that planned it gives way to a checkpoint with the plan,
  your own messages and the files read, written by Prospero itself
  rather than summarized by a model. It frees the room planning took,
  at the cost of the agent reading again what it needs; a card in the
  transcript says so. The agent is told to write plans that stand on
  their own for this.
- **With a message:** while the prompt box holds a message, the two
  Approve buttons read **Approve with message** and **Approve with
  message, clear context**: the message is sent first, as Send would
  send it, and the agent reads it right after the approval (after the
  clean context's checkpoint, for the second), so a note on how to
  carry out the plan goes with it in one step. A skill (`/name`) goes
  with it too. A command such as `/plan` in the box stays there, unsent.
- **Keep planning…** puts the keyboard in the prompt box, to write
  what to change in the plan. While a plan waits, anything you send
  from the box keeps planning: Plan mode stays on, and the agent reads
  your message as what to change, with all the box has: several lines,
  attachments, `@` mentions, skills (`/name`), <kbd>Ctrl+G</kbd>.
  Commands such as `/plan` work as usual.
- **Edit plan** opens the plan file in your editor, to revise it by
  hand first. Approve plan waits until the editor is closed, and the
  agent is told you revised the plan. An editor that runs in a
  terminal, such as `vim`, opens in a Terminal tab of the session, as
  Files' Open in editor does, wherever the plan is (on Linux with no
  editor set, the login shell's `$VISUAL` or `$EDITOR`, else `vi`);
  its tab closes back to the session once it exits. An editor with a
  window of its own works for a session on this computer, and for one
  on an ssh remote whose files it reaches itself
  ([Hosts](help:hosts#sessions-on-a-remote)). For a plan on a remote,
  once the editor closes, Approve plan waits a moment more while the
  plan is read again there.

A plan approval has no countdown: it waits for you. The model may be
switched from the Prompt's status line while it waits.

## Your own instructions for Plan mode

[`[plan] prompt`](settings:plan#prompt) and
[`[plan] prompt_file`](settings:plan#prompt_file) add instructions of
your own, such as how you like a plan laid out, to what the agent is
told as Plan mode turns on, and again after a compaction while it is
on. They are not in the system prompt, so they cost nothing outside
Plan mode, and they are for the session's agent only, not its
subagents, which only report what they find. A remote host's engine
uses its own configuration's.

## Questions from the agent

When a decision is yours, such as an approach, the scope or a
trade-off, the agent may ask, most often while planning. A card shows
up to four questions at once, each with a few options and the one the
agent recommends marked **Recommended** and already picked:

- Click an option to pick it; a question marked with checkboxes takes
  several.
- **Other** takes an answer in your own words: typing in it picks it.
- The note below the questions goes to the agent with your answers.
- **Submit answers** sends them, once every question has one.
- **Skip** answers none: the agent goes with its recommendations.
  Once the note has text it reads **Send note instead**, and the agent
  goes by your note instead.

A message you send from the prompt box while they wait does not skip
them: it waits below the card, marked "Next step", and the agent reads
it with your answers. To set the questions aside, say when they rest on
an assumption you want to correct first, write the correction in the
note and click **Send note instead**, or send it from the prompt box
and then click **Skip**: either way the agent reads your words in place
of its recommendations. In Plan mode the questions stay open: the agent
answers a question of yours first, then asks again what is still
undecided, rather than plan on its own choices. A notification tells of the questions while you look elsewhere (`[ui]
notify`). In Plan mode they wait for you with no countdown, as you
mean to review a plan soon. Otherwise they are skipped after `[guard]
question_timeout` (300 seconds, or no limit at 0, and longer while the
session is [shared with mobile devices](help:mobile)), with the agent
going with its recommendations, and the countdown starts over whenever
you pick an option or type in the card. **Keep waiting**, at the card's
top right, drops the countdown for those questions. While they wait, the model, the shell and
the mode may change, and Bypass mode leaves them for you. Only the
sessions you start yourself get questions, in a role only if its tools
name `ask_user` (see [Subagents](help:jobs)): never subagents or runs
from the command line, where the agent decides for itself and says
what it assumed.

## The Plan pane

The Plan pane (View → Plan) shows the plan file, which stays after
approval, rendered as the transcript renders Markdown. Select its
text, and right-click to copy it as text or as Markdown.

- **View in editor** opens the file in your editor at any time. While
  a plan waits, this is the card's Edit plan; otherwise the agent is
  not told.
- **Reveal** shows the file in Finder, File Explorer or the file
  manager.

Reveal is only for a plan on this computer; View in editor also opens
an ssh remote's, as Edit plan does. The editor is `[ui] editor`, else
`$VISUAL` or `$EDITOR`, and one with a window of its own must wait
until you are done, as `gvim -f` does; for an ssh remote's plan,
[`[ui] editor_remote`](settings:ui#editor_remote) instead when it is
set (see [Configuration](help:config)).
