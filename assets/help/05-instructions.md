# Instructions and skills

## Instruction files

When a session starts, the agent is given instructions from these
files, in order:

1. `AGENTS.md` next to the default configuration file, such as
   `~/.config/prospero/AGENTS.md`: your own, for every session, even
   when `-c` names another configuration file.
2. In each directory from the root of the repository (the nearest one
   holding `.git`) down to the working directory, the first of
   `AGENTS.md` or `CLAUDE.md` found there.
3. Later, the same for directories below the working directory, as the
   agent works there.

`[instructions] files` changes the names looked for:

    [instructions]
    files = AGENTS.md

A No folder session has no project: it gets your own file, then the one
in its own folder (Session → Open work folder), also when you or the
agent put it there later.

A running session is told when an instruction file changes, and of
the files for a directory below as it starts working there. A
compaction's summary may leave that out, so after one the agent is
given again, whole, each file that changed since the session started
and each loaded later, along with its memory index and the skills
where they changed.

The session bar's Info button (the circled i), or View → Session info,
lists the instruction files the agent was given, each a link that shows
it in the Files pane, and its copy icon, Copy what the agent was
given, copies their text.

## Memory

Instruction files are yours; memory is the agent's. Each project has
a directory of memory in the state directory, local to this machine:
`memory/KEY`, where KEY is the project's root (the main checkout, for
a worktree) with each character but letters, digits, `.`, `_` and `-`
made `-`. It holds `MEMORY.md`, an index of one line per memory, and a
file for each memory, in Claude Code's format.

The agent saves what a later session in the project would need, such
as how to build and test it or what you have told it you prefer, on
its own judgment and when you ask it to remember something. It
forgets a memory that proves wrong, or when you ask. It writes them
with its memory tool, which never asks. A new session in the project
is given the index, and reads a memory's file when its line bears on
the task. A running session is told when another session, or you,
changes the index, and after a compaction is given it again, whole,
if it changed since the session started.

To have the agent remember something for every project on this
machine, ask it to remember it "on this machine": it adds it to your
own `AGENTS.md`, asking you first, as for any file outside the
project.

The Info button lists the session's memories, each a link that shows its
file in the Files pane, as the index's path is, with Reveal to show the
index in the file manager. You may edit or delete the files yourself. Only top-level
sessions in a folder have memory, not subagents or No folder
sessions.

    [memory]
    path = ~/notes/prospero-memory

`path` keeps the projects' directories elsewhere, and
`enabled = false` turns memory off.

## Skills

A skill is a directory holding `SKILL.md`, whose frontmatter gives its
`name` and `description`, with any files it refers to beside it, as in
Claude Code and other harnesses. The agent is told each skill's name
and description, and reads one through its skill tool when a task
calls for it. The skill it read shows folded in the transcript, even
with tool output shown: click it to read it.

Skills are looked for in:

1. `.claude/skills`, `.agents/skills`, `.cursor/skills` and
   `.codex/skills` in each directory from the working directory up to
   the root of the repository;
2. `[skills] paths`, separated by `;`;
3. each `--skillsdir DIR` given when starting Prospero, in order;
4. `skills` next to the default configuration file, such as
   `~/.config/prospero/skills`, even when `-c` names another file;
5. `~/.claude/skills`, `~/.agents/skills`, `~/.cursor/skills`, then
   `~/.codex/skills`.

The first skill of a name wins. A skill may sit below folders that
group skills, as in `.cursor/skills/frontend/lint/SKILL.md`, as Cursor
allows.

Prospero has a skill of its own, `prospero`, in every session but an
eval's: this Help and every setting, for the agent to answer questions
about Prospero and change its settings
([Configuration](help:config#the-agent-changes-it)). It is served from
Prospero itself, and always matches the engine running the session.
Only a skill of your own named `prospero` (2 to 5 above) replaces it; a
project's is left out, with a warning, since a repository must not
pass its instructions off as Prospero's.

A plugin of yours may offer skills too ([Plugins](help:config#plugins)),
used as any other, though it is the plugin that gives a skill's text,
each time. One may bring tools with it, which the agent has only once it
has loaded the skill, and so has read how to use them. A skill of your
own with that name replaces it, never a project's.

Type `/NAME args` in the prompt box to use a skill yourself: its
`SKILL.md` goes to the agent with the args. A skill with
`disable-model-invocation: true` in its frontmatter is for that alone,
and is not offered to the agent. The Info button lists the session's
skills. `[skills] enabled = false` turns skills off.

To change a skill without editing its `SKILL.md`, which may be another
repository's, name it in your configuration. `[skills] hidden` makes
skills yours alone, as `disable-model-invocation` would, and
`[skills] disabled` leaves them out altogether, `prospero` too. Each
takes names separated by blanks, and covers every skill of a name, so
that a disabled skill's name does not fall to one further away:

```ini
[skills]
hidden = deploy release
disabled = frontend-design
```

A change applies to running sessions from their next request, and the
agent is told of the skills it lost.

`[skills] load` names skills the agent always has: each one's
`SKILL.md` goes in the system prompt of every new session, so the
agent follows it without having to call for it, and the skill stays
usable as any other. A role's `skills` add to the list, and `-NAME`
there takes one away (see [Subagents](help:jobs#subagents)). A skill
hidden from the agent loads too; a disabled one does not, nor one from
another computer or a plugin. A name with no skill is left out, and the
session says so when it starts. The list is read as each session starts.

A remote with no models of its own uses your skills here too, copied
there as they are used: see
[A remote with no models of its own](help:hosts#a-remote-with-no-models-of-its-own).
`[skills] share` says which: `yes` (all, the default), `no`, or their
names, separated by blanks.
