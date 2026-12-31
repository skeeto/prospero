// Protocol v0 records and session event logs
//
// A record is one JSON object on one line ending in \n, with keys in a
// fixed order: sid, seq (durable records only), ts, ev, then the payload.
// Commands from the GUI start with cmd and id instead. A session's log,
// events.jsonl, holds exactly its durable records, byte for byte as they
// are sent to the GUI, so replaying a session means streaming its file.
// The protocol only grows: an engine's hello names its commands (cmds)
// and features (caps), so that a frontend offers only what it has.
//
// Logs are appended one write per record, so a software crash loses
// nothing and a power loss at worst tears the final line. Opening a log
// repairs that tail and then closes out whatever the crash left open:
// tools that started but never ended, and the turn they ran in. Records
// of events this version does not know (from a newer one) still hold
// their seq and replay as they are, so no number is ever used twice.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    EV_NONE,  // unknown or absent
    // Durable: logged and replayed
    EV_SESSION,
    EV_TITLE,
    EV_USER,
    EV_TURN,
    EV_ATTEMPT,
    EV_ASSISTANT,
    EV_TOOLSTART,
    EV_TOOLEND,
    EV_ASK,
    EV_ANSWER,
    EV_RETRY,
    EV_NUDGE,
    EV_TURNEND,
    EV_NOTE,
    EV_COMPACT,
    EV_JOBSTART,
    EV_JOBEND,
    EV_TODO,
    EV_SNAP,
    EV_REWIND,
    EV_INSTRUCTIONS,
    EV_NOTICE,
    EV_PREFIX,
    EV_MODEL,   // (M8) the session's model from here on
    EV_GRANT,   // (M8) an "always allow" from the user
    EV_MODE,    // plan mode, Bypass mode, or neither, from here on
    EV_TASKHOST,    // a task's subagent, on another host, named there
    EV_TASKREPORT,  // a subagent's report to its parent on another host
    EV_MEMORY,      // the project's memory, as the agent knows it
    EV_SHELL,       // the agent's shell from here on, by the user
    EV_ASKDEADLINE, // a waiting ask's deadline, changed
    EV_CUT,         // the conversation ends before a turn (rewound)
    EV_UNCUT,       // that cut undone
    EV_PAUSE,       // the user paused its model requests, or resumed them
    EV_REVOKE,      // a grant, or a deny, taken back (the Permissions pane)
    EV_DENY,        // a path the user keeps the file tools out of
    EV_EFFORT,      // the session's effort from here on, and its choices
    EV_USAGE,       // a billed request's usage, which no other record carries
    EV_TOOLS,       // tools that joined mid-conversation, after the prefix's
    EV_SHELLNET,    // what the sections that hold its shell's network say now
    EV_SANDBOX,     // its sandbox and network, picked in the Permissions pane
    EV_NUDGES,      // whether its agent is told to go on with work left, by the user
    // Transient: sent, never logged
    EV_DELTA,
    EV_PROGRESS,
    EV_TOOLOUT,
    EV_LIVE,
    EV_SNAPSHOT,
    EV_SESSIONS,
    EV_OVERFLOW,
    EV_HELLO,
    EV_REPLY,
    EV_JOBOUT,
    EV_REMOTE,  // (M5) a client library's connection to its host
    EV_DEPLOY,  // (M5) progress deploying an engine to a remote machine
    EV_QUEUE,   // what the user sent that waits to be taken in
    EV_CONFIG,  // the configuration was loaded again (rev)
    EV_WORKTREE,  // a worktree made, failed, removed or kept
    EV_RELAY,     // a thin engine's model call, for a client to make
    EV_RELAYDATA, // the response to a relay.call, part by part
    EV_OFFER,     // what this engine's models are, for a thin engine
    EV_RELIST,    // the sessions changed by no command, or one open in no
                  // frontend began or ended a turn, or was left at work:
                  // list them again
    EV_TERM,      // a terminal's output (ptyhost.cpp)
    EV_TERMEND,   // a terminal's shell exited, its output all sent
    EV_TERMBUSY,  // a job of the shell's has the terminal, or no longer
    EV_RELEASED,  // a session open read-only: its holder let go of it, and
                  // here, that it is this engine's now: open it again
    EV_TASKLIVE,  // a task call's subagent: how far it has come (#156)
    EV_DEBUG,     // plugins being debugged have news: ask for it (debug)
    EV_SHARE,     // a session shared with phones, and what one may do in it
    EV_PHONES,    // news of the phones, or their server: ask for it (phones)
    EV_COUNT,
};

struct EvInfo {
    Str name;
    b32 durable;
    b32 sync;  // fsync after appending
};

static EvInfo evinfo[] = {
    {"",           0, 0},
    {"session",    1, 0},
    {"title",      1, 0},
    {"user",       1, 0},
    {"turn",       1, 0},
    {"attempt",    1, 0},
    {"assistant",  1, 0},
    {"tool.start", 1, 1},  // before the tool runs
    {"tool.end",   1, 0},
    {"ask",        1, 1},
    {"answer",     1, 1},
    {"retry",      1, 0},
    {"nudge",      1, 0},
    {"turn.end",   1, 1},
    {"note",       1, 0},
    {"compact",    1, 0},
    {"job.start",  1, 0},
    {"job.end",    1, 0},
    {"todo",       1, 0},
    {"snap",       1, 0},
    {"rewind",     1, 1},  // files were changed back
    {"instructions", 1, 0},
    {"notice",     1, 0},
    {"prefix",     1, 0},  // what every request of the session begins with
    {"model",      1, 0},
    {"grant",      1, 0},  // lost to a power cut, it is asked again
    {"mode",       1, 0},
    {"task.host",  1, 0},
    {"task.report", 1, 1},  // the parent's call ends by it
    {"memory",     1, 0},
    {"shell",      1, 0},
    {"ask.deadline", 1, 0},
    {"cut",        1, 1},
    {"uncut",      1, 1},
    {"pause",      1, 1},  // a restart keeps it paused
    {"revoke",     1, 1},  // lost, it would leave the access open
    {"deny",       1, 1},  // likewise
    {"effort",     1, 0},
    {"usage",      1, 0},
    {"tools",      1, 0},
    {"shell.net",  1, 1},  // lost, it would leave the network open
    {"sandbox",    1, 1},  // likewise
    {"nudges",     1, 0},
    {"delta",      0, 0},
    {"progress",   0, 0},
    {"tool.out",   0, 0},
    {"live",       0, 0},
    {"snapshot",   0, 0},
    {"sessions",   0, 0},
    {"overflow",   0, 0},
    {"hello",      0, 0},
    {"reply",      0, 0},
    {"job.out",    0, 0},
    {"remote",     0, 0},
    {"deploy",     0, 0},
    {"queue",      0, 0},
    {"config",     0, 0},
    {"worktree",   0, 0},
    {"relay",      0, 0},
    {"relay.data", 0, 0},
    {"offer",      0, 0},
    {"relist",     0, 0},
    {"term",       0, 0},
    {"term.end",   0, 0},
    {"term.busy",  0, 0},
    {"released",   0, 0},
    {"task.live",  0, 0},
    {"debug",      0, 0},
    {"share",      0, 0},
    {"phones",     0, 0},
};
static_assert(countof(evinfo) == EV_COUNT);

enum : i32 {
    CMD_NONE,  // unknown or absent
    CMD_HELLO,
    CMD_LIST,
    CMD_NEW,
    CMD_OPEN,
    CMD_CLOSE,
    CMD_PROMPT,
    CMD_STEER,
    CMD_CANCEL,
    CMD_ANSWER,
    CMD_CONFIGGET,
    CMD_CONFIGSET,
    CMD_QUIT,
    CMD_REWIND,
    CMD_JOBKILL,
    CMD_STATUS,  // (M5) whether anything runs: for a host's idle exit
    CMD_STOP,    // (M5) stop every turn and job, running on
    CMD_FILE,    // (M5) part of a file in a session's directory
    CMD_RENAME,  // (M8) a title from the user
    CMD_DELETE,  // (M8) a session and its subagents, for good
    CMD_ARCHIVE, // (M8) out of the way, or back
    CMD_GROUP,   // (M8) into a named group, or out of one
    CMD_FORK,    // (M8) a new session from a copy of the log
    CMD_COMPACT, // (M8) compact now
    CMD_MODEL,   // (M8) another model from here on
    CMD_DRAFT,   // (M8) the frontend's unsent prompt, kept
    CMD_UPLOAD,  // (M9) part of a file staged for import
    CMD_IMPORT,  // (M9) a new session from a log staged by upload
    CMD_SKILLS,  // a session's skills, for /name
    CMD_MODE,    // plan mode, Bypass mode, or neither
    CMD_UNQUEUE, // withdraw a queued message not yet taken in
    CMD_DIR,     // a directory's entries, for completing a path typed
    CMD_BACKGROUND,  // the running command or subagents, to the background
    CMD_MODELS,  // the models each endpoint lists, and the defaults
    CMD_MCP,     // the MCP servers, as they are now
    CMD_MCPAUTH, // sign in to an MCP server: the browser's URL, late
    CMD_MCPCODE, // what the browser brought back, for tokens, late
    CMD_MCPLOGOUT,   // an MCP server's tokens forgotten
    CMD_MCPRESTART,  // an MCP server started again
    CMD_SHELL,   // another shell for the agent's commands from here on
    CMD_SHELLS,  // the shells there are to switch to, and the default
    CMD_GIT,     // a session's git branch, and with status its changes, late
    CMD_TRASH,   // a session to the Trash, or back
    CMD_TRASHEMPTY,  // every session in the Trash, for good
    CMD_RELAYOFFER,  // a client's models, which a thin engine relays to it
    CMD_RELAYDATA,   // part of the response to a thin engine's call
    CMD_RELAYMORE,   // the host has room for a call's next part
    CMD_RELAYPEER,   // the host's news of a client: away, back or gone
    CMD_RELAYCALL,   // a thin engine's call, for this engine to make
    CMD_OFFER,       // this engine's models as relay.offer gives them
    CMD_ASKTOUCH,    // the user works on a waiting ask's answer
    CMD_ASKHOLD,     // the user chose to keep a waiting ask waiting, no deadline
    CMD_SHELLENV,    // a session's shell's environment, to open it by hand
    CMD_CALLSTOP,    // the running command stopped, while the turn goes on
    CMD_CUT,         // the conversation rewound to before a turn
    CMD_UNCUT,       // the latest such rewind undone
    CMD_APPROVE,     // credentials for urls of web includes: listed, approved
    CMD_EPAUTH,      // sign in to ChatGPT for an endpoint: the browser's URL, late
    CMD_EPLOGOUT,    // an endpoint's ChatGPT tokens forgotten
    CMD_TERMOPEN,    // a terminal: a shell on a pseudo-terminal (ptyhost.cpp)
    CMD_TERMINPUT,   // bytes typed into it
    CMD_TERMRESIZE,  // its new size
    CMD_TERMACK,     // its output taken, up to an offset
    CMD_TERMCLOSE,   // hung up, or killed
    CMD_FSREAD,      // part of any file on the engine's machine, in base64
    CMD_FSSTAT,      // the types, sizes and times of paths there
    CMD_PAUSE,       // hold the session's model requests, its tools running on
    CMD_CONTINUE,    // resume them, or a turn without a message, as if not stopped
    CMD_SKILLFETCH,  // a relayed skill's copy made current, or a plugin's text, late
    CMD_GRANTS,      // a session's permissions: workspace, grants, denies
    CMD_GRANT,       // one of them given, changed or taken back (the pane)
    CMD_EFFORT,      // the session's effort from here on, or its model's own
    CMD_PLUGINS,     // the plugins, their states, and their logs' latest lines
    CMD_DEBUG,       // debugging them: begun, stopped, stepped (debughost.cpp), late
    CMD_TASKNET,     // what a subagent's parent on another host has of the network
    CMD_SHARE,       // a session shared with phones, or no longer (share.cpp)
    CMD_PHONES,      // the phones paired, and how their server is (phoneserve.cpp)
    CMD_PHONEPAIR,   // a code to pair one more, late, or none any longer
    CMD_PHONERENAME, // another name for one
    CMD_PHONEREVOKE, // one unpaired: its key opens nothing any more
    CMD_NUDGES,      // whether the session's agent is told to go on with work left
    CMD_COUNT,
};

static Str cmdnames[] = {
    "", "hello", "list", "new", "open", "close", "prompt", "steer",
    "cancel", "answer", "config.get", "config.set", "quit", "rewind",
    "job.kill", "status", "stop", "file", "rename", "delete", "archive",
    "group", "fork", "compact", "model", "draft", "upload", "import",
    "skills", "mode",
    "unqueue", "dir", "background", "models", "mcp", "mcp.auth", "mcp.code",
    "mcp.logout", "mcp.restart", "shell", "shells", "git", "trash",
    "trash.empty", "relay.offer", "relay.data", "relay.more", "relay.peer",
    "relay.call", "offer", "ask.touch", "ask.hold", "shell.env", "call.stop", "cut",
    "uncut", "approve", "endpoint.auth", "endpoint.logout", "term.open",
    "term.input", "term.resize", "term.ack", "term.close", "fs.read", "fs.stat",
    "pause", "continue",
    "skill.fetch", "grants", "grant", "effort", "plugins", "debug", "task.network",
    "share", "phones", "phone.pair", "phone.rename", "phone.revoke", "nudges",
};
static_assert(countof(cmdnames) == CMD_COUNT);

// What hello's caps name: features of the engine that its commands
// alone do not show, which a frontend checks for before it relies on
// one, since an older engine lacks it. Names are only ever added.
static Str capnames[] = {
    "close.forget",    // close {forget}: out of memory once idle
    "config.refresh",  // config.get {refresh}: URL includes fetched anew
    "file.base64",     // file {encoding:"base64"}, for binary files
    "desktop",         // the desktop tool, with screenshots in tool.end
    "subagents",       // the task tool: sessions listed under a parent
    // Commands named in cmds since the protocol froze, as each works
    "rename",          // rename
    "title.by",        // title {by}: "user" (rename) or "auto"
    "archive",         // archive, and list's archived
    "group",           // group, and list's group
    "draft",           // draft, and open's draft
    "compact",         // compact, a turn of its own (via "compact")
    "model",           // model, and the durable model record
    "gauge",           // ctx, compact_at and tokens on attempt, turn.end, live
    "answer.always",   // answer {decision:"always"} for an ask's always
    "scratch",         // a scratch directory per session, and [guard] temp
    "delete",          // delete, a session with its subagents
    "fork",            // fork, a new session from a turn of another
    "config.delete",   // config.set {delete}: a section of the user's file
    "import",          // upload and import, a session from a raw log
    "answer.always.desktop",  // a desktop ask's always, by action class
    "skills",          // skills, the skill tool, and prompt {skill}
    "plan",            // plan mode: mode, new {plan}, the mode record, asks
                       // of kind plan and plan.enter, model while asked
    "queue",           // queue records, and unqueue to withdraw from one
    "message",         // sessions and send_message, notices of kind message
    "images",          // upload {kind:"image"}, prompt and steer {images}
    "home",            // hello {home}, and new and import take a cwd
                       // beginning with ~, in that home directory
    "bypass",          // mode {mode:"bypass"}, the mode record's bypass,
                       // and answers by "bypass"
    "nofolder",        // new and import {nofolder}: a folder of the session's
                       // own, and nofolder in its session record and list
    "dir",             // dir, a directory's entries on the engine's machine
    "config.create",   // config.set {create}: the user's file, made if missing
    "side",            // fork {side:1}, a side chat also of a busy session,
                       // and side_of in its session record and list
    "background",      // background: the user moves a running command to a
                       // job, or subagents on, their reports as notices
                       // of kind task (turn via "task")
    "mcp",             // MCP servers' tools, asks of kind mcp whose always
                       // is the tool, grants by mcp, and the state "mcp"
    "models",          // models, each endpoint's listing and the defaults;
                       // new and import split ENDPOINT/MODEL, and default
                       // to the first endpoint and model there are
    "mcp.auth",        // mcp, mcp.auth, mcp.code, mcp.logout, mcp.restart:
                       // MCP servers listed, signed in to, started again
    "task.remote",     // new {task}: a subagent of a session on another
                       // host, which reads its durable task.report
    "task.host",       // the task tool's host: subagents on other hosts,
                       // task.host records, and host on tool.end and notices
    "memory",          // the memory tool, memory records, and notices of
                       // kind memory
    "shell",           // shell and shells: the user switches a session's
                       // shell, the shell record, shell_name on prefix
                       // records, and notices of kind shell
    "git",             // git: a session's branch (head) and, with status,
                       // its changes
    "answer.trust",    // an MCP ask's always is its server's (mcp__SERVER),
                       // and a project server's ask offers trust, which
                       // answer {decision:"trust"} keeps for good
    "web",             // web_search and web_fetch: asks of kind web, with
                       // query and service or url and host, and grants by
                       // web ("search", or "fetch" with a host)
    "question",        // the ask_user tool: asks of kind question with
                       // questions, answer {answers}, answers on the answer
                       // record, questions on the session record; model
                       // and shell while asked
    "files",           // upload {kind:"file", name}, prompt and steer
                       // {files}, and files on the user record: text files
                       // attached, which take no vision
    "worktree",        // new {worktree}, git {cwd}: a worktree session, the
                       // state "worktree", worktree on the session record,
                       // and transient worktree records
    "worktree.side",   // new {worktree, side_of}: a fresh worktree session
                       // started from another, side_of in its record
    "trash",           // trash {sid, on} and trash.empty: a session to the
                       // Trash and back, or out of it for good; list
                       // {trash}, its trashed (epoch ms) and trash_days
    "relay",           // thin engines: relay.offer from a client, relay
                       // records for it to make, relay.data back; and
                       // offer and relay.call for the client's own engine
    "question.deadline",  // outside plan mode, questions have a deadline,
                       // which ask.touch {sid, req} starts again as the
                       // user answers, and ask.deadline {req, deadline}
                       // records change (0 for none)
    "ask.deadline",    // ask.touch {sid, req} starts any waiting ask's
                       // deadline again, as the user writes a denial's note
    "ask.hold",        // ask.hold {sid, req}: a waiting ask keeps waiting
                       // until answered, its deadline dropped (ask.deadline
                       // 0), touches arming none again
    "shell.env",       // shell.env {sid}: the environment, and distro, to
                       // open the session's shell in by hand
    "call.stop",       // call.stop {sid, call}: the running command killed,
                       // its tool.end status "stopped", the turn going on
    "cut",             // cut {sid, turn, files?} and uncut {sid}: the
                       // conversation rewound to before a turn, and back;
                       // cut and uncut records, snap and rewind {cut}
    "approve",         // approve {url?}: what an endpoint or MCP server would
                       // send to a url of a web include (env:NAME, the user's
                       // secrets, trust) goes once approved; asks of kind
                       // approve, answers by "shared" for every session
                       // waiting, mcp's approve and the server state
                       // "approve"
    "files.path",      // upload {kind:"file", path}: a file in the session's
                       // working directory attached where it is, read by
                       // the engine, with kind on the reply (an '@' mention
                       // from a frontend on another machine)
    "sessions.mention", // prompt and steer {sessions: [sid]}: sessions the
                       // message mentions, each a line before its text in
                       // requests, and the user record's sessions: [{sid,
                       // title}]
    "fork.cwd",        // fork {cwd}: a fork that works in another folder,
                       // moved_from on its session record, notices of
                       // kind "moved"
    "endpoint.auth",   // endpoint kinds responses and chatgpt; endpoint.auth
                       // and endpoint.logout, a chatgpt endpoint signed in
                       // to (finished by mcp.code {endpoint:1}) and out,
                       // and models' signedin, email and plan; the session
                       // state "auth"
    "endpoint.copilot", // endpoint kind copilot: endpoint.auth with no
                       // redirect replies with a GitHub code (url, code),
                       // and mcp.code {endpoint:1} with none waits for it
                       // to be entered; models' login
    "term",            // term.open, term.input, term.resize, term.ack and
                       // term.close: a shell on a pseudo-terminal, its
                       // output in term records, acked, then term.end;
                       // term.busy; hello's pty, whether the system can
                       // run one at all
    "term.host",       // a host relays term commands and records to and
                       // from its clients by peer, and term.close {all}
                       // hangs up all of a client's terminals; a client's
                       // terminals wait while its link is down, and keep
                       // the host from exiting idle
    "pdf",            // upload {kind:"file"} of a PDF: kept as
                       // files/N-NAME.pdf, its text extracted beside it as
                       // files/N-NAME.pdf.txt, which the reply names; a
                       // model with vision gets its images too, as the
                       // message's own (img/N, with a label)
    "fs",              // fs.read {path, off?, max?} and fs.stat {paths}: any
                       // file on the engine's machine, by absolute path or
                       // ~, read in parts in base64, and paths' types, for
                       // a frontend showing files there (no session needed)
    "pause",           // pause {sid} and continue {sid}: a turn's model
                       // requests held (live state "paused"), its tools
                       // running on, and its subagents' with it; a pause
                       // record says so, and a turn left paused by a quit
                       // or crash ends why "paused"; continue resumes, or
                       // when idle begins a turn via "continue" with no
                       // message, which a prompt also ends the pause of
    "skill.fetch",     // skill.fetch {sid, name, args}: a thin engine's copy
                       // of a skill that the computer it relays to shares,
                       // made current, or a plugin's text for args, replied
                       // to late, before a prompt {skill} that invokes it;
                       // skills' from, that computer, or plugin
    "term.edit",       // term.open {edit: {path, line?, col?, editor? |
                       // template?}}: an editor on the file in place of
                       // the shell, which this host picks and starts
                       // (the window's, else its own $VISUAL, $EDITOR or
                       // vi), the reply's editor its name on Windows,
                       // and on POSIX an OSC 1 naming it (ptyhost.cpp)
    "term.run",        // term.open {run: {text, lang, from?}}: a code block
                       // of the agent's run in place of the shell, in the
                       // block's shell, its screen kept after it ends,
                       // and the agent told of its end by a notice
                       // "terminal" to from at its next request
    "term.marks",      // term.open {shell: LANG}, a tab of that shell's
                       // family; its reply's kind, and nonce where the
                       // shell's hooks mark its prompts (OSC 133);
                       // term.input {run: {from, key, first, lines}}, a
                       // block typed at a prompt, whose end the agent
                       // hears by a notice "terminal" (ptyhost.cpp)
    "grants",          // grants {sid} and grant {sid, ...}: the Permissions
                       // pane's, with the revoke and deny records, a
                       // grant's pane, and notices "grants" telling the
                       // agent of the changes
    "effort",          // effort {sid, effort}: the session's effort from
                       // here on, "" for its model's own; the effort
                       // record says it, with the model's default, the
                       // levels to pick from, and off, why there are none
    "plan.clear",      // answer {decision:"clear"} to a plan's ask: approved,
                       // the history then gives way to a checkpoint with the
                       // plan (compact {why:"plan"}), and answer {clear:1}
    "command",         // [command NAME] tools: tool.start's argv (as run,
                       // the program first) and paths [{path, use}], asks
                       // of kind path with use (read or write), prefix
                       // records' commands, and config.get's
                       // roles[].commands
    "new.group",       // new {group}: a session that begins in a group
    "plugins",         // [plugin NAME]s judging tool calls: plugins {since, reload}
                       // lists them with their logs' latest lines, asks of
                       // kind plugin (no always), the state "plugin",
                       // answers by "plugin", and tool.end's fail "plugin"
    "plugin.notify",   // notices of kind plugin {plugin} that plugins leave
                       // (prospero_notify), and turn.begin's via "plugin"
    "plugin.compact",  // compact {why: "plugin", plugin, focus?}: a
                       // compaction a plugin asked for (prospero_compact),
                       // or, without a model, whose summary it gave, with
                       // kept the user's messages before cutseq that stay
    "grants.sandbox",  // grant {sid, sandbox} or {sid, network}: how the
                       // session's commands run, picked in the Permissions
                       // pane, "" for the configuration's; the sandbox
                       // record and a shell record's picked say it, and
                       // grants' picks, with what each choice left would do
    "debug",           // debug {op, ...} and the debug record: plugins
                       // debugged by their source lines (debughost.cpp)
    "task.network",    // new {task: {network}} and task.network {sid,
                       // network}: a subagent of a session on another
                       // host has no more of the network than its parent's
                       // commands do; the sandbox record's picked has it
                       // as parent
    "close.keep",      // close {keep}: a subagent under the session that
                       // stays open and attended (host.cpp)
    "share",           // share {sid, on}: phones may see a session and its
                       // subagents, and steer them as far as its sandbox
                       // reaches, until on 0, or once none had it open for
                       // a day; its asks then wait for [mobile]
                       // ask_timeout at least, and close leaves it
                       // running. A phone's commands name
                       // it (phone), as do the user and answer records and
                       // the queue's items they make, and are held to what
                       // phonegate allows. A message has a name of its own
                       // there as well (once), by which it is taken once,
                       // though sent again. share {sid, seen: 1, phone}
                       // says that one has it open. share {sid, ask: 1}
                       // only tells what it would mean: steer or why not,
                       // any, if a phone may do all that the user may, and
                       // why no sandbox holds that (unboxed),
                       // the commands' network, what the agent has beyond
                       // the sandbox with no ask (more [{kind, name}]), and
                       // how many other sessions, which it may message,
                       // have no limits (free). Records share {on,
                       // until, steer, why?, any?, ask: {req, allow,
                       // why?}} say
                       // what a phone may do now, also to a frontend that
                       // opens the session (none comes if it isn't shared);
                       // list has shared (until), and status counts them
                       // (shared). Where one may steer, but not do all
                       // that the user may, the desktop asks
                       // each time, and so do subagents on other hosts
                       // (asks of kind host)
    "phones",          // phones: those paired [{id, name, paired, seen?,
                       // on}], [mobile] url and port, whether the engine
                       // listens there now or why not, and until when one
                       // may be paired (pairing). phone.pair {on}: a code
                       // for one, and the url with it, until a time, or
                       // why there is none: another program has the port;
                       // phone.rename {which, name}, phone.revoke {which}.
                       // The record phones says there is news, with paired,
                       // the name of one that just was
    "nudges",          // nudges {sid, on}: whether the agent is told to go
                       // on when it ends a turn with todo items open, or
                       // work announced and not done, from here on,
                       // whatever [tools] nudge says; the record nudges
                       // {on} says it
};

static Str evname(i32 ev)
{
    assert(ev>=0 && ev<EV_COUNT);
    return evinfo[ev].name;
}

static i32 evfind(Str name)  // EV_NONE if unknown
{
    for (i32 ev = 1; ev < EV_COUNT; ev++) {
        if (evinfo[ev].name == name) {
            return ev;
        }
    }
    return EV_NONE;
}

static b32 evdurable(i32 ev)
{
    assert(ev>=0 && ev<EV_COUNT);
    return evinfo[ev].durable;
}

// Whether a record is the session's activity, which orders the sidebar
// by default: a message sent, a turn begun, a turn ended. Not the
// turn.end of a crash, which opening the session writes later
// ("interrupted"), nor anything else: opening, renaming, moving or
// archiving a session never counts, nor do the steps of a turn.
static b32 evactivity(i32 ev, Str why)
{
    return ev==EV_USER || ev==EV_TURN ||
           (ev==EV_TURNEND && why!="interrupted" && why!="paused");
}

static Str cmdname(i32 cmd)
{
    assert(cmd>=0 && cmd<CMD_COUNT);
    return cmdnames[cmd];
}

static i32 cmdfind(Str name)  // CMD_NONE if unknown
{
    for (i32 cmd = 1; cmd < CMD_COUNT; cmd++) {
        if (cmdnames[cmd] == name) {
            return cmd;
        }
    }
    return CMD_NONE;
}

// A session id as a command names it: one directory under sessions/,
// never a path, a dot file, nor a drive or stream (':') on Windows.
static b32 validsid(Str sid)
{
    b32 ok = sid.len && sid.len<=64 && sid[0]!='.';
    for (iz i = 0; ok && i < sid.len; i++) {
        u8 c = sid[i];
        ok = c>=0x20 && c!=0x7f && c!='/' && c!='\\' && c!=':';
    }
    return ok;
}

// When a session was made, as its id says (YYYYMMDD-HHMMSS-..., in UTC),
// in epoch milliseconds to the second, or 0 if the id holds no time.
static i64 sidms(Str sid)
{
    static i32 const at[]  = {0, 4, 6, 9, 11, 13};
    static i32 const len[] = {4, 2, 2, 2, 2, 2};
    if (sid.len<15 || sid[8]!='-') {
        return 0;
    }
    i64 f[6] = {};
    for (i32 i = 0; i < 6; i++) {
        for (i32 k = 0; k < len[i]; k++) {
            u8 c = sid[at[i] + k];
            if (!digit(c)) {
                return 0;
            }
            f[i] = f[i]*10 + (c - '0');
        }
    }
    if (f[1]<1 || f[1]>12 || f[2]<1 || f[2]>31 || f[3]>23 || f[4]>59 || f[5]>60) {
        return 0;
    }
    i64 days = epochdays(f[0], f[1], f[2]);
    return ((days*24 + f[3])*60 + f[4])*60000 + f[5]*1000;
}


// Records

// A record being written: add payload fields through json, then evend.
struct EvOut {
    JsonOut json;
    iz      start;  // offset of the record in the buffer
    i32     ev;     // EV_NONE for commands
    i64     ts;     // as the record has it
};

// Begin an event record. The seq is written only for durable events, and
// a null sid is omitted (for replies outside any session).
static EvOut evbegin(Buf *b, Str sid, i64 seq, i64 ts, i32 ev)
{
    assert(ev>EV_NONE && ev<EV_COUNT);
    EvOut r = {};
    r.json.b = b;
    r.start  = b->len;
    r.ev     = ev;
    r.ts     = ts;
    putobject(&r.json);
    if (sid.data) {
        putkey(&r.json, "sid");
        putstr(&r.json, sid);
    }
    if (evinfo[ev].durable) {
        putkey(&r.json, "seq");
        putint(&r.json, seq);
    }
    putkey(&r.json, "ts");
    putint(&r.json, ts);
    putkey(&r.json, "ev");
    putstr(&r.json, evinfo[ev].name);
    return r;
}

// Begin a command record (GUI to engine): cmd, id, then the payload.
static EvOut cmdbegin(Buf *b, i32 cmd, i64 id)
{
    assert(cmd>CMD_NONE && cmd<CMD_COUNT);
    EvOut r = {};
    r.json.b = b;
    r.start  = b->len;
    putobject(&r.json);
    putkey(&r.json, "cmd");
    putstr(&r.json, cmdnames[cmd]);
    putkey(&r.json, "id");
    putint(&r.json, id);
    return r;
}

// Close the record and end its line, returning the whole record.
static Str evend(EvOut *r)
{
    assert(r->json.depth == 1);
    putend(&r->json);
    putbyte(r->json.b, '\n');
    return cuthead(finish(r->json.b), r->start);
}

// What hello says the engine speaks: cmds, every command it takes, and
// caps (capnames), with "host" from an engine behind a host (host.cpp),
// but drop, which a test names to stand in for an older engine's.
static void putcaps(JsonOut *w, b32 host, Str drop = {})
{
    putkey(w, "cmds");
    putarray(w);
    for (i32 cmd = 1; cmd < CMD_COUNT; cmd++) {
        putstr(w, cmdnames[cmd]);
    }
    putend(w);
    putkey(w, "caps");
    putarray(w);
    for (iz i = 0; i < countof(capnames); i++) {
        if (!drop.len || !(capnames[i] == drop)) {
            putstr(w, capnames[i]);
        }
    }
    if (host) {
        putstr(w, "host");
    }
    putend(w);
}

// Whether version a is before b, each as numbers between dots, compared
// in turn (missing ones are 0), anything after the numbers ignored.
static b32 versionless(Str a, Str b)
{
    for (i32 part = 0; part < 8; part++) {
        i64 x = 0, y = 0;
        for (; a.len && digit(a[0]); a = cuthead(a, 1)) x = x*10 + (a[0]-'0');
        for (; b.len && digit(b[0]); b = cuthead(b, 1)) y = y*10 + (b[0]-'0');
        if (x != y) {
            return x < y;
        }
        a = a.len && a[0]=='.' ? cuthead(a, 1) : Str{};
        b = b.len && b[0]=='.' ? cuthead(b, 1) : Str{};
        if (!a.len && !b.len) {
            break;
        }
    }
    return 0;
}

// Whether an engine whose hello said version and caps is older than
// this program's: an earlier version, or of this one (as every build
// from source is "0.0.0") without a feature this one has.
static b32 engineolder(Str version, Slice<Str> caps)
{
    if (versionless(version, PROSPERO_VERSION)) {
        return 1;
    } else if (versionless(PROSPERO_VERSION, version)) {
        return 0;
    }
    for (iz i = 0; i < countof(capnames); i++) {
        b32 has = 0;
        for (iz k = 0; k < caps.len && !has; k++) {
            has = caps[k] == capnames[i];
        }
        if (!has) {
            return 1;
        }
    }
    return 0;
}

// A record read back.
struct EvRec {
    Json *root;
    Str   sid;  // null if absent
    i64   seq;  // 0 if absent
    i64   ts;
    i32   ev;   // EV_NONE if absent or unknown
    b32   ok;   // a JSON object
};

static EvRec evparse(Arena *perm, Str line)
{
    EvRec   r = {};
    JsonDoc d = jsonparse(perm, line);
    r.root = d.root;
    r.sid  = jsonstr(jsonget(d.root, "sid"));
    r.seq  = jsonint(jsonget(d.root, "seq"), 0);
    r.ts   = jsonint(jsonget(d.root, "ts"), 0);
    r.ev   = evfind(jsonstr(jsonget(d.root, "ev")));
    r.ok   = d.root->type == JSON_OBJECT;
    return r;
}

// A line belongs in the log of session sid after seq last: an object
// with that sid and a later seq, whatever its event, since judging by
// known events would let the next record reuse an unknown one's seq.
// Gaps (left by invalid lines) are limited, so garbage cannot push seq
// to overflow.
static b32 evvalid(EvRec *r, Str sid, i64 last)
{
    i64 maxgap = (i64)1 << 32;
    return r->ok && r->sid==sid && r->seq>last && r->seq-last<=maxgap;
}


// Session logs

struct EventLog {
    Os  *os;
    Str  sid;
    iz   fd;     // os_logopen handle, -1 when closed
    i64  seq;    // last sequence number, so the next is seq+1
    i64  turn;   // last turn number found at open
    iz   torn;   // bytes of torn tail dropped at open
    i32  bad;    // invalid lines skipped at open
    i32  synth;  // crash-recovery records appended at open
    b32  ok;
};

// Begin a durable record numbered after the last one in the log. Finish
// it with logappend before beginning another.
static EvOut logbegin(EventLog *log, Buf *b, i32 ev)
{
    assert(evdurable(ev));
    return evbegin(b, log->sid, log->seq+1, os_time(log->os), ev);
}

// Finish a record from logbegin and append it with a single write,
// syncing after the events that must survive a power loss. Returns the
// line (to send on to the GUI), or a null string on failure, after
// which the session should stop writing.
static Str logappend(EventLog *log, EvOut *r)
{
    Str line = evend(r);
    if (log->fd<0 || !os_logwrite(log->os, log->fd, line)) {
        return {};
    }
    log->seq++;
    if (evinfo[r->ev].sync && !os_logsync(log->os, log->fd)) {
        return {};
    }
    return line;
}

enum : iz {
    LOG_HEADFIRST = (iz)4 << 10,  // read at first: most session records fit
    LOG_HEADMAX   = (iz)2 << 20,  // a session record read back at most
};

// A log's first line, its session record, read without the rest of the
// log: a little at first, then more while the line runs on, so that a
// long record (a role's prompt is kept in it) reads whole. ok if the
// line is complete; not if it is longer than LOG_HEADMAX, or if a lacks
// the room to hold it and to parse it, which takes as much again.
static Cut loghead(Os *os, Arena *a, Str path)
{
    Arena mark = *a;
    for (iz max = LOG_HEADFIRST;; max *= 8) {
        max = max<LOG_HEADMAX ? max : LOG_HEADMAX;
        Read rd = os_readat(os, a, path, 0, max);
        Cut  c  = cut(rd.data, '\n');
        if (c.ok || rd.data.len<max || max==LOG_HEADMAX) {
            return c;  // whole, or the log ends, or it runs on too long
        }
        *a = mark;
        iz next = max*8<LOG_HEADMAX ? max*8 : LOG_HEADMAX;
        if (!fits(a, 3*next)) {
            return {};
        }
    }
}

static void logclose(EventLog *log)
{
    if (log->fd >= 0) {
        os_logclose(log->os, log->fd);
        log->fd = -1;
    }
}

// An ask without an answer yet, while reading a log.
struct LogAsk {
    Str req;   // raw JSON text, as in the log
    Str call;
};

// The asks of call left open, answered as the harness stopping answers
// them. Returns 0 if the log could not be written.
static b32 logrepairasks(EventLog *r, Buf *b, Slice<LogAsk> asks, Str call)
{
    for (iz n = 0; n < asks.len; n++) {
        if (!(asks[n].call == call)) {
            continue;
        }
        b->len = 0;
        EvOut w = logbegin(r, b, EV_ANSWER);
        putkey(&w.json, "req");
        putraw(&w.json, asks[n].req);
        putkey(&w.json, "decision");
        putstr(&w.json, "deny");
        putkey(&w.json, "by");
        putstr(&w.json, "cancel");
        putkey(&w.json, "note");
        putstr(&w.json, "the harness stopped while asking");
        if (!logappend(r, &w).data) {
            return 0;
        }
        r->synth++;
    }
    return 1;
}

// Remove a raw call id from a list, if there.
static void logforget(Slice<Str> *list, Str call)
{
    for (iz i = 0; i < list->len; i++) {
        if ((*list)[i] == call) {
            for (iz j = i+1; j < list->len; j++) {
                (*list)[j-1] = (*list)[j];
            }
            list->len--;
            return;
        }
    }
}

// Open a session log for appending, creating it if missing. A torn final
// line is truncated away, or ended with a newline if the log cannot be
// truncated. Lines that are not records of this session in increasing
// seq order are skipped (and counted). Then whatever a crash left open
// is closed, in the order a running session would have logged it:
// every tool.start without a tool.end gets tool.end{status:"unknown"};
// each call of the last assistant record that never started gets the
// answer to its ask if one was pending (denied, by "cancel"), then
// tool.start and tool.end{status:"cancelled"}; every job.start without
// a job.end gets job.end{status:"unknown"}; and last, an open turn gets
// turn.end{why:"interrupted"}, or "paused" if a pause record left it
// so (a restart keeps the pause, not its tools). Reading needs max bytes
// of scratch at most (a larger log fails), plus parsing space for one
// line.
static EventLog logopen(Os *os, Arena *perm, Arena scratch, Str path,
                        Str sid, iz max)
{
    EventLog r = {};
    r.os  = os;
    r.sid = clone(perm, sid);
    r.fd  = -1;

    Read rd = os_read(os, &scratch, path, max);
    if (rd.err!=READ_OK && rd.err!=READ_NOTFOUND) {
        return r;
    }
    r.fd = os_logopen(os, scratch, path);
    if (r.fd < 0) {
        return r;
    }

    Str data = rd.data;
    iz  end  = data.len;
    for (; end>0 && data[end-1]!='\n'; end--) {}
    if (end < data.len) {
        // Cut the torn tail away, or where that is not allowed (an
        // append-only file), end it so that it stands as the last line,
        // judged below as any later open will judge it.
        if (os_logtrunc(os, r.fd, end)) {
            r.torn = data.len - end;
            data   = takehead(data, end);
        } else if (!os_logwrite(os, r.fd, "\n")) {
            logclose(&r);
            return r;
        }
    }

    // Track open tools, asks and results by the raw text of their ids
    // (the writer's escaping is canonical), and the last assistant record
    // by its line, all of which point into data and so outlive the parse
    // of each line. Each push follows the last use of that line's parse.
    Slice<Str>    tools    = {};  // started, not ended
    Slice<Str>    ended    = {};  // since the last assistant record
    Slice<LogAsk> asks     = {};  // not answered
    Slice<LogAsk> jobs     = {};  // started, not ended: {job, call}
    Slice<LogAsk> kids     = {};  // subagents on other hosts: {line, call}
    Str           asst     = {};  // the last assistant record
    Str           cwd      = {};  // raw, from the session record
    b32           turnopen = 0;
    b32           paused   = 0;  // by the last pause record
    for (Str rest = data; rest.len;) {
        Cut c = cut(rest, '\n');
        rest = c.tail;

        Arena tmp = scratch;
        EvRec rec = evparse(&tmp, c.head);
        if (!evvalid(&rec, r.sid, r.seq)) {
            r.bad++;
            continue;
        }
        r.seq = rec.seq;

        Json *id   = jsonget(rec.root, "call");
        Str   call = id->type==JSON_STRING ? id->raw : Str{};
        Json *rq   = jsonget(rec.root, "req");
        Str   req  = rq->type==JSON_STRING ? rq->raw : Str{};
        switch (rec.ev) {
        case EV_SESSION: {
            Json *dir = jsonget(rec.root, "cwd");
            cwd = dir->type==JSON_STRING ? dir->raw : Str{};
        } break;
        case EV_TURN:
            r.turn   = jsonint(jsonget(rec.root, "n"), r.turn);
            turnopen = 1;
            break;
        case EV_TURNEND:
            turnopen = 0;
            break;
        case EV_PAUSE:
            paused = jsonint(jsonget(rec.root, "on"), 0) != 0;
            break;
        case EV_ASSISTANT:
            asst      = c.head;
            ended.len = 0;
            break;
        case EV_TOOLSTART:
            if (call.data) {
                tools = push(&scratch, tools, call);  // tmp is dead now
            }
            break;
        case EV_TOOLEND:
            logforget(&tools, call);
            if (call.data) {
                ended = push(&scratch, ended, call);
            }
            break;
        case EV_ASK:
            if (req.data && call.data) {
                LogAsk k = {req, call};
                asks = push(&scratch, asks, k);
            }
            break;
        case EV_ANSWER:
            for (iz i = 0; i < asks.len; i++) {
                if (asks[i].req == req) {
                    asks[i] = asks[asks.len-1];
                    asks.len--;
                    break;
                }
            }
            break;
        case EV_JOBSTART: {
            Json *n = jsonget(rec.root, "job");
            if (n->type==JSON_NUMBER && call.data) {
                LogAsk k = {n->raw, call};
                jobs = push(&scratch, jobs, k);
            }
        } break;
        case EV_TASKHOST:
            if (call.data) {
                LogAsk k = {c.head, call};
                kids = push(&scratch, kids, k);
            }
            break;
        case EV_JOBEND: {
            Str n = jsonget(rec.root, "job")->raw;
            for (iz i = 0; i < jobs.len; i++) {
                if (jobs[i].req == n) {
                    for (iz k = i+1; k < jobs.len; k++) {
                        jobs[k-1] = jobs[k];
                    }
                    jobs.len--;
                    break;
                }
            }
        } break;
        }
    }

    // The calls of the last assistant record that never started
    Slice<Json *> unstarted = {};
    if (asst.data) {
        EvRec rec = evparse(&scratch, asst);
        for (Json *k = jsonget(rec.root, "blocks")->child; k; k = k->next) {
            Json *cid  = jsonget(k, "id");
            Str   call = cid->type==JSON_STRING ? cid->raw : Str{};
            if (jsonstr(jsonget(k, "t"))!="call" || !call.data) {
                continue;
            }
            b32 seen = 0;
            for (iz i = 0; i<tools.len && !seen; i++) {
                seen = tools[i] == call;
            }
            for (iz i = 0; i<ended.len && !seen; i++) {
                seen = ended[i] == call;
            }
            if (!seen) {
                unstarted = push(&scratch, unstarted, k);
            }
        }
    }

    Buf b(&scratch, 1<<10);
    for (iz i = 0; i < tools.len; i++) {
        // A call that runs may ask too, as a plugin's tool acting for
        // the agent does: its asks are answered before it ends
        if (!logrepairasks(&r, &b, asks, tools[i])) {
            logclose(&r);
            return r;
        }

        // A subagent on another host, named there, may have finished
        Str host  = {};
        Str child = {};
        for (iz n = kids.len-1; n>=0 && !child.len; n--) {
            if (kids[n].call == tools[i]) {
                Json *k = evparse(&scratch, kids[n].req).root;
                host  = jsonstr(jsonget(k, "host"));
                child = jsonstr(jsonget(k, "child"));
            }
        }
        b.len = 0;
        EvOut w = logbegin(&r, &b, EV_TOOLEND);
        putkey(&w.json, "call");
        putraw(&w.json, tools[i]);
        putkey(&w.json, "status");
        putstr(&w.json, "unknown");
        putkey(&w.json, "text");
        if (child.len) {
            Buf t(&scratch, 256 + host.len + child.len);
            print(&t, "outcome unknown: the harness stopped while this subagent "
                      "ran on ");
            print(&t, host);
            print(&t, " (session ");
            print(&t, child);
            print(&t, " there), so its report never came here; it may have "
                      "finished there");
            putstr(&w.json, finish(&t));
            putstrkey(&w.json, "child", child);
            putstrkey(&w.json, "host", host);
        } else {
            putstr(&w.json, "outcome unknown: the harness stopped while this ran");
        }
        if (!logappend(&r, &w).data) {
            logclose(&r);
            return r;
        }
        r.synth++;
    }

    for (iz i = 0; i < unstarted.len; i++) {
        Json *k    = unstarted[i];
        Str   call = jsonget(k, "id")->raw;
        if (!logrepairasks(&r, &b, asks, call)) {
            logclose(&r);
            return r;
        }

        b.len = 0;
        EvOut w = logbegin(&r, &b, EV_TOOLSTART);
        putkey(&w.json, "call");
        putraw(&w.json, call);
        putkey(&w.json, "name");
        putstr(&w.json, jsonstr(jsonget(k, "name")));
        putkey(&w.json, "args");
        putstr(&w.json, jsonstr(jsonget(k, "args")));
        putkey(&w.json, "cwd");
        if (cwd.data) {
            putraw(&w.json, cwd);
        } else {
            putstr(&w.json, "");
        }
        if (!logappend(&r, &w).data) {
            logclose(&r);
            return r;
        }
        r.synth++;

        b.len = 0;
        w = logbegin(&r, &b, EV_TOOLEND);
        putkey(&w.json, "call");
        putraw(&w.json, call);
        putkey(&w.json, "status");
        putstr(&w.json, "cancelled");
        putkey(&w.json, "text");
        putstr(&w.json, "Not run: the harness stopped before this call started.");
        if (!logappend(&r, &w).data) {
            logclose(&r);
            return r;
        }
        r.synth++;
    }

    // Background jobs died with the harness, by the same means as its
    // tools: their reapers' lifeline, or their job objects closing
    for (iz i = 0; i < jobs.len; i++) {
        b.len = 0;
        EvOut w = logbegin(&r, &b, EV_JOBEND);
        putkey(&w.json, "job");
        putraw(&w.json, jobs[i].req);
        putkey(&w.json, "call");
        putraw(&w.json, jobs[i].call);
        putkey(&w.json, "status");
        putstr(&w.json, "unknown");
        putkey(&w.json, "text");
        putstr(&w.json, "the harness stopped while this job ran, which "
                        "stopped the job too");
        if (!logappend(&r, &w).data) {
            logclose(&r);
            return r;
        }
        r.synth++;
    }

    if (turnopen) {
        b.len = 0;
        EvOut w = logbegin(&r, &b, EV_TURNEND);
        putkey(&w.json, "turn");
        putint(&w.json, r.turn);
        putkey(&w.json, "why");
        putstr(&w.json, paused ? Str("paused") : Str("interrupted"));
        if (!logappend(&r, &w).data) {
            logclose(&r);
            return r;
        }
        r.synth++;
    } else if (r.synth && !os_logsync(os, r.fd)) {
        logclose(&r);
        return r;
    }

    r.ok = 1;
    return r;
}

struct Replay {
    Slice<Str> lines;  // each a complete record with its newline
    i64        last;   // seq of the last valid record, 0 if none
    i64        end;    // file offset past the last complete line
    b32        ok;
};

// Read the durable records with seq > from, as logopen would accept
// them, without modifying the log: a torn tail and invalid lines are
// skipped, while unknown events pass through for the GUI to ignore. A
// missing log replays nothing. Reading starts at byte off, which must
// begin a line (a previous replay's end): the log only grows, so a
// reader that keeps up reads only what is new. Lines point into a copy
// of what was read in perm; scratch parses one line at a time.
static Replay logreplayat(Os *os, Arena *perm, Arena scratch, Str path,
                          Str sid, i64 from, i64 off, iz max)
{
    Replay r  = {};
    Read   rd = off ? os_readat(os, perm, path, off, max)
                    : os_read(os, perm, path, max);
    r.end = off;
    if (rd.err == READ_NOTFOUND) {
        r.ok = 1;
        return r;
    } else if (rd.err != READ_OK) {
        return r;
    }

    for (Str rest = rd.data;;) {
        Cut c = cut(rest, '\n');
        if (!c.ok) {
            break;  // end, or a torn tail
        }
        rest   = c.tail;
        r.end += c.head.len + 1;

        Arena tmp = scratch;
        EvRec rec = evparse(&tmp, c.head);
        if (!evvalid(&rec, sid, r.last)) {
            continue;
        }
        r.last = rec.seq;
        if (rec.seq > from) {
            Str line = {c.head.data, c.head.len+1};
            r.lines = push(perm, r.lines, line);
        }
    }
    r.ok = 1;
    return r;
}

static Replay logreplay(Os *os, Arena *perm, Arena scratch, Str path,
                        Str sid, i64 from, iz max)
{
    return logreplayat(os, perm, scratch, path, sid, from, 0, max);
}


// Conversation cuts
//
// A conversation rewound to before a turn is a cut record {turn, last,
// from}: the records from seq from, the first of turn turn, up to the
// cut itself drop out of the conversation (cutdrops), though they stay
// in the log, and turns turn through last are gone from it. Turn
// numbers are never used again. An uncut record {cut} undoes the cut
// whose seq it names. The cuts in force are those not undone, and the
// latest of them may be undone until a turn begins after it.

struct CutRange {
    i64 from;  // the first record cut
    i64 seq;   // the cut record's, which ends the range
    i64 turn;  // the first turn cut
    i64 last;  // and the last
};

struct LogCuts {
    Slice<CutRange> ranges;  // in force, oldest first
    i64             undo;    // the cut that may be undone, by seq, else 0
    i64             turnseq; // the latest turn record's seq
};

// A line's event name, as its fixed key order has it early on, without
// parsing it: a log's lines are mostly not cuts.
static Str lineev(Str line)
{
    iz at = find(line, ",\"ev\":\"");
    if (at < 0) {
        return {};
    }
    Str rest = cuthead(line, at + 7);
    return cut(rest, '"').head;
}

// Whether a cut record or its undo, or anything else, is in a line.
static b32 linecuts(Str line)
{
    Str ev = lineev(line);
    return ev=="cut" || ev=="uncut";
}

// The cut record's range, from its parse.
static CutRange cutrange(EvRec *rec)
{
    CutRange c = {};
    c.from = jsonint(jsonget(rec->root, "from"), 0);
    c.seq  = rec->seq;
    c.turn = jsonint(jsonget(rec->root, "turn"), 0);
    c.last = jsonint(jsonget(rec->root, "last"), c.turn);
    return c;
}

// Take in one record, in log order, of a cut, an uncut or a turn.
static void cutsadd(LogCuts *c, Arena *a, EvRec *rec)
{
    switch (rec->ev) {
    case EV_CUT: {
        CutRange r = cutrange(rec);
        if (r.from>0 && r.from<r.seq) {
            c->ranges = push(a, c->ranges, r);
            c->undo   = r.seq;
        }
    } break;
    case EV_UNCUT: {
        i64 seq = jsonint(jsonget(rec->root, "cut"), 0);
        for (iz i = 0; i < c->ranges.len; i++) {
            if (c->ranges[i].seq == seq) {
                for (iz k = i+1; k < c->ranges.len; k++) {
                    c->ranges[k-1] = c->ranges[k];
                }
                c->ranges.len--;
                break;
            }
        }
        // The one before it, unless a turn began after that one
        i64 prev = c->ranges.len ? c->ranges[c->ranges.len-1].seq : 0;
        c->undo  = c->undo==seq && prev>c->turnseq ? prev : 0;
    } break;
    case EV_TURN:
        c->undo    = 0;
        c->turnseq = rec->seq;
        break;
    }
}

// The cuts in force in a log's lines.
static LogCuts logcuts(Arena *a, Arena scratch, Slice<Str> lines)
{
    LogCuts c = {};
    for (iz i = 0; i < lines.len; i++) {
        Str ev = lineev(lines[i]);
        if (ev=="cut" || ev=="uncut" || ev=="turn") {
            Arena t   = scratch;
            EvRec rec = evparse(&t, lines[i]);
            cutsadd(&c, a, &rec);
        }
    }
    return c;
}

// Whether a record, by its seq, is in a cut in force.
static b32 incut(LogCuts *c, i64 seq)
{
    for (iz i = 0; i < c->ranges.len; i++) {
        if (seq>=c->ranges[i].from && seq<c->ranges[i].seq) {
            return 1;
        }
    }
    return 0;
}

// Whether a turn, by its number, is gone in a cut in force.
static b32 turncut(LogCuts *c, i64 turn)
{
    for (iz i = 0; i < c->ranges.len; i++) {
        if (turn>=c->ranges[i].turn && turn<=c->ranges[i].last) {
            return 1;
        }
    }
    return 0;
}

// Whether a cut drops a record of its range from the conversation: what
// was said and done, but not the state that holds after it, as the
// session's title, model, mode, shell, grants (revokes and denies too),
// prefix and jobs, the files changed (snap, rewind), nor the turns'
// numbers. Instruction files and memory as the agent first had them
// stay, and later news of them goes, to be told again. Tools that joined
// the conversation go with it, to join again, told anew, and so does an
// MCP server's opening.
static b32 cutdrops(i32 ev, Json *root)
{
    switch (ev) {
    case EV_USER:
    case EV_ATTEMPT:
    case EV_ASSISTANT:
    case EV_TOOLSTART:
    case EV_TOOLEND:
    case EV_ASK:
    case EV_ANSWER:
    case EV_ASKDEADLINE:
    case EV_RETRY:
    case EV_NUDGE:
    case EV_TURNEND:
    case EV_NOTE:
    case EV_COMPACT:
    case EV_TODO:
    case EV_NOTICE:
    case EV_TASKHOST:
    case EV_TOOLS:
        return 1;
    case EV_INSTRUCTIONS:
    case EV_MEMORY:
        return jsonstr(jsonget(root, "why")) != "start";
    }
    return 0;
}

// Copies of logs
//
// A fork is a new session made from another's log (logcopy): its records
// up to a cut, under the new sid, with their seq numbers, to which
// compaction records refer. The cut follows the end of a turn,
// turn.end{turn:N}, and keeps what came between turns after it (a job's
// end, a rewind, a model switch, notes) up to the next turn's first
// record, user or turn. Turn 0 keeps the settings with no history, and
// no turn the whole log. Every line kept names the new session: its sid,
// and its directory wherever a path named the old one, as a tool result
// names a spill file, in each spelling as JSON escapes it (a Windows
// path's backslashes doubled), so that the copy never depends on the
// original. The session record says where it came from (forked_from,
// fork_turn) right after ev, where the sessions list, which reads only a
// log's first 4 KiB, finds it, and a title record "TITLE (fork)" ends the
// log, after a mode record back to Build (by "fork") if the cut left it
// in Bypass mode. Background jobs still running at the cut go on in the
// original alone: the copy ends each with a job.end of status "forked"
// and no notice (notice:0), so that the fork's agent never hears of
// their end. What the settings that hold its shell's network said since
// the cut holds the fork too (shell.net), but not one into another folder
// of a session in its default shell, which starts in the default of now
// (movedrops). What was picked of its sandbox and network in the
// Permissions pane since the cut holds the fork too (copypicks). It is
// pure, so that an import can make use of it too: an import (logimport)
// is a copy of the whole log, whose session record says imported_from
// instead, and whose title is "TITLE (imported)".
//
// A side chat (COPY_SIDE) is a fork of the whole log while the original
// may be at work: its session record says side_of too, and the copy
// closes the turn it cuts into, as a running engine would have: a
// result for every call without one, still running there (tool.end) or
// not yet run (an answer to its pending ask, tool.start and tool.end),
// each of status "cancelled" and saying so, then turn.end{why:"side"}.
// A todo list there is the main agent's: the copy empties it (todo
// with no items), so that its open items draw no nudge here.
// Records not yet committed there (a reply still streaming) are not in
// the log, and so not in the copy. A notice of kind "side" tells its
// agent what it is, just before the title "TITLE (side chat)", whose
// record says side:1, in copies of this log as well: what the user asked
// before it is the main session's to do (Msg.copied).

enum : i32 {
    COPY_FORK,
    COPY_IMPORT,
    COPY_SIDE,
    COPY_MOVE,
};

// A user record's prompt as the user typed it, to edit again: a skill
// invoked (skill, args) as /NAME ARGS, not the instructions its text
// holds (skillprompt).
static Str typedprompt(Arena *a, Json *rec)
{
    Str skill = jsonstr(jsonget(rec, "skill"));
    if (!skill.len) {
        return clone(a, jsonstr(jsonget(rec, "text")));
    }
    Str args = jsonstr(jsonget(rec, "args"));
    Str name = concat(a, "/", skill);
    return args.len ? concat(a, concat(a, name, " "), args) : name;
}

struct LogCopy {
    Str        log;    // the new events.jsonl, null on failure
    Str        err;    // why not
    Str        next;   // the prompt that began the turn after the cut
    Str        nextrec;  // its user record, whole, for its attachments
    Str        title;  // the copy's own
    Str        model;  // as a model record left it at the cut, else null
    i64        turn;   // the last turn kept
    b32        open;   // the lines kept end inside a turn
    Slice<Str> files;  // the out/, snap/ and img/ files they name, as "out/NAME"
};

// A string as JSON escapes it, without its quotes.
static Str jsonescaped(Arena *a, Str s)
{
    Buf b(a, s.len + 16);
    printjsonstr(&b, s);
    return cuttail(cuthead(finish(&b), 1), 1);
}

// Print s with each whole occurrence of olds[k], one not followed by more
// of a name, replaced by news[k].
static void printreplaced(Buf *b, Str s, Slice<Str> olds, Slice<Str> news)
{
    iz last = 0;
    for (iz i = 0; i < s.len;) {
        iz k = 0;
        for (; k < olds.len; k++) {
            Str o   = olds[k];
            iz  end = i + o.len;
            if (o.len && o.len<=s.len-i && s[i]==o[0] &&
                    !__builtin_memcmp(s.data+i, o.data, (uz)o.len) &&
                    (end==s.len || !(alnum(s[end]) || s[end]=='-' || s[end]=='_'))) {
                break;
            }
        }
        if (k == olds.len) {
            i++;
            continue;
        }
        print(b, span(s.data+last, s.data+i));
        print(b, news[k]);
        i   += olds[k].len;
        last = i;
    }
    print(b, cuthead(s, last));
}

// Whether a byte ends a file name written in a log.
static b32 nameend(u8 c)
{
    return c<0x20 || c=='"' || c=='\\' || c=='/' || c==' ' || c==',' || c==';' ||
           c==':' || c=='\'' || c=='`' || c=='(' || c==')' || c=='<' || c=='>' ||
           c=='[' || c==']' || c=='{' || c=='}' || c=='|' || c=='*' || c=='?';
}

// The out/, snap/, img/ and files/ files a log names, as "out/NAME": in a relative
// path or after the session directory, with either separator, and also
// without the dots that may end a sentence. Some may name nothing.
static Slice<Str> lognames(Arena *a, Str log)
{
    static Str const dirs[] = {"out/", "snap/", "img/", "files/", "out\\\\", "snap\\\\"};
    Slice<Str> r    = {};
    Map<b32>  *seen = 0;
    for (iz i = 0; i < log.len; i++) {
        if (log[i]!='o' && log[i]!='s' && log[i]!='i' && log[i]!='f') {
            continue;
        }
        for (iz k = 0; k < countof(dirs); k++) {
            Str d = dirs[k];
            if (d.len>log.len-i || __builtin_memcmp(log.data+i, d.data, (uz)d.len)) {
                continue;
            }
            iz beg = i + d.len;
            iz end = beg;
            for (; end<log.len && !nameend(log[end]); end++) {}
            Str name = span(log.data+beg, log.data+end);
            Str dir  = d[0]=='o' ? Str("out/") : d[0]=='i' ? Str("img/") :
                       d[0]=='f' ? Str("files/") : Str("snap/");
            for (i32 pass = 0; pass<2 && name.len; pass++) {
                Str  rel = concat(a, dir, name);
                b32 *got = upsert(&seen, rel, a);
                if (!*got) {
                    *got = 1;
                    r    = push(a, r, rel);
                }
                for (; name.len && name[name.len-1]=='.'; name.len--) {}
            }
            // A PDF's text names the PDF beside it, which read and the
            // prompt's page images need
            if (d[0]=='f' && endswith(name, ".pdf.txt")) {
                Str  rel = concat(a, dir, cuttail(name, 4));
                b32 *got = upsert(&seen, rel, a);
                if (!*got) {
                    *got = 1;
                    r    = push(a, r, rel);
                }
            }
            break;
        }
    }
    return r;
}

// The notice that begins a side chat of session from, titled title.
static Str sidenotice(Arena *a, Str from, Str title)
{
    Buf b(a, 256 + title.len);
    print(&b, "This is a side chat with the user, forked from the session ");
    if (title.len) {
        putbyte(&b, '"');
        print(&b, title);
        print(&b, "\" (");
        print(&b, from);
        putbyte(&b, ')');
    } else {
        print(&b, from);
    }
    print(&b, ", where the main agent may still be working. Do not change "
              "files unless the user asks you to.");
    return finish(&b);
}

// The notice that begins a fork into another folder (COPY_MOVE), from
// the folder from to the folder to, and again after each compaction,
// which may have left it out.
static Str movenotice(Arena *a, Str from, Str to)
{
    Buf b(a, 512 + 4*from.len + to.len);
    print(&b, "This conversation has moved to another folder: until now you "
              "worked in ");
    print(&b, from);
    print(&b, ", and from here on you work in ");
    print(&b, to);
    print(&b, ". Paths earlier in this conversation, relative ones too, named "
              "files under ");
    print(&b, from);
    print(&b, ", which may not exist here, or may differ: read a file again "
              "before you rely on it. The instructions for ");
    print(&b, to);
    print(&b, " apply now, in place of those for ");
    print(&b, from);
    print(&b, ". This session is a fork of one that goes on working in ");
    print(&b, from);
    print(&b, ": do not change files there unless the user asks you to.");
    return finish(&b);
}

// A side chat in a worktree of its own (worktree.cpp): its working
// directory and worktree for its session record, the original's
// checkout, whose paths in snapshot, grant and instruction records name
// the same files in the worktree, path, and what it is told. For a fork
// into another folder (COPY_MOVE), cwd is the new folder, src the old as
// its session record has it, alt the old for real, and record and path
// are null.
struct CopyWt {
    Str cwd;
    Str record;  // the worktree object, as JSON
    Str src;     // the original's checkout
    Str alt;
    Str path;    // the worktree
    Str notice;
};

// A path below src as the same below to, in its own separators, else
// null. With win, either separator, and in any case.
static Str copyremap(Arena *a, Str p, Str src, Str to, b32 win)
{
    if (p.len < src.len) {
        return {};
    }
    for (iz i = 0; i < src.len; i++) {
        u8  x  = p[i];
        u8  y  = src[i];
        b32 eq = x==y || (win && (x=='/' || x=='\\') && (y=='/' || y=='\\')) ||
                 (win && x>='A' && x<='Z' && x+32==y) || (win && y>='A' && y<='Z' && y+32==x);
        if (!eq) {
            return {};
        }
    }
    Str rest = cuthead(p, src.len);
    if (rest.len && rest[0]!='/' && !(win && rest[0]=='\\')) {
        return {};
    }
    Str r = concat(a, to, rest);
    u8  c = find(p, "\\")>=0 && find(p, "/")<0 ? '\\' : '/';
    for (iz i = 0; win && i<r.len; i++) {
        r.data[i] = r[i]=='/' || r[i]=='\\' ? c : r[i];
    }
    return r;
}

// A record whose paths below wt->src are remapped, anew, else null if it
// names none: a snapshot's, a grant's, a revoke's or a deny's path, an
// instruction record's files' paths.
static Str copyremapped(Arena *a, Arena scratch, EvRec *rec, CopyWt *wt, Str to,
                        b32 win)
{
    b32 snap  = rec->ev==EV_SNAP || rec->ev==EV_GRANT || rec->ev==EV_REVOKE ||
                rec->ev==EV_DENY;
    b32 instr = rec->ev == EV_INSTRUCTIONS;
    if (!wt || (!snap && !instr)) {
        return {};
    }
    b32 any = 0;
    Buf     b(a, 1024);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "sid", to);
    for (Json *m = rec->root->child; m; m = m->next) {
        if (m->key == "sid") {
            continue;
        }
        putkey(&w, m->key);
        if (snap && m->key=="path" && m->type==JSON_STRING) {
            Str to = copyremap(&scratch, m->str, wt->src, wt->path, win);
            any |= to.len > 0;
            putstr(&w, to.len ? to : m->str);
        } else if (instr && m->key=="files" && m->type==JSON_ARRAY) {
            putarray(&w);
            for (Json *f = m->child; f; f = f->next) {
                putobject(&w);
                for (Json *k = f->child; k; k = k->next) {
                    putkey(&w, k->key);
                    Str to = k->key=="path" && k->type==JSON_STRING
                             ? copyremap(&scratch, k->str, wt->src, wt->path, win) : Str{};
                    any |= to.len > 0;
                    if (to.len) {
                        putstr(&w, to);
                    } else {
                        putjson(&w, k);
                    }
                }
                putend(&w);
            }
            putend(&w);
        } else {
            putjson(&w, m);
        }
    }
    putend(&w);
    putbyte(&b, '\n');
    return any ? finish(&b) : Str{};
}

// Whether a fork into another folder leaves out a record: its prefix and
// the tools that joined it, instructions, memory and snapshots, and
// grants, revokes and denies of paths in the old folder (wt->src, or
// wt->alt).
static b32 movedrops(Arena scratch, EvRec *rec, CopyWt *wt, b32 win)
{
    switch (rec->ev) {
    case EV_PREFIX:
    case EV_TOOLS:
    case EV_INSTRUCTIONS:
    case EV_MEMORY:
    case EV_SNAP:
        return 1;
    case EV_GRANT:
    case EV_REVOKE:
    case EV_DENY: {
        Str p = jsonstr(jsonget(rec->root, "path"));
        return p.len && (copyremap(&scratch, p, wt->src, wt->src, win).len ||
                         (wt->alt.len && copyremap(&scratch, p, wt->alt, wt->alt, win).len));
    }
    }
    return 0;
}

// What the sections that hold its shells' network said last in a log's
// lines from beg on, for a copy cut there to be held to as well, as the
// original is: a shell.net's nets, else null.
static Str copynets(Arena *a, Slice<Str> lines, iz beg)
{
    Slice<Str> names = {};
    Slice<Str> was   = {};
    for (iz i = beg; i < lines.len; i++) {
        Str ev = lineev(lines[i]);
        if (ev!="shell" && ev!="shell.net") {
            continue;
        }
        Json *nets = jsonget(evparse(a, lines[i]).root, "nets");
        for (Json *x = nets->child; x; x = x->next) {
            Str name = jsonstr(jsonget(x, "shell"));
            iz  n    = 0;
            for (; n<names.len && names[n]!=name; n++) {}
            if (n == names.len) {
                names = push(a, names, name);
                was   = push(a, was, Str{});
            }
            was[n] = jsonstr(jsonget(x, "was"));
        }
    }
    if (!names.len) {
        return {};
    }
    Buf     b(a, 256);
    JsonOut w = {&b};
    putarray(&w);
    for (iz i = 0; i < names.len; i++) {
        putobject(&w);
        putstrkey(&w, "shell", names[i]);
        putstrkey(&w, "was", was[i]);
        putend(&w);
    }
    putend(&w);
    return finish(&b);
}

// A session's sandbox and network as last picked in the Permissions pane
// in a log's lines from beg on, for a copy cut there: a sandbox record's
// picked, else null. One not picked then stays as it was at the cut, so
// that a limit is not lost with the shell that took its place since. What
// the session's role picked as it began stays marked so (role).
static Str copypicks(Arena *a, Slice<Str> lines, iz beg)
{
    Str box[2]  = {};  // as it was at the cut, then as last picked since
    Str net[2]  = {};
    Str role[2] = {};
    for (iz i = 0; i < lines.len; i++) {
        Str ev = lineev(lines[i]);
        if (ev!="shell" && ev!="sandbox") {
            continue;
        }
        Json *p = jsonget(evparse(a, lines[i]).root, "picked");
        if (p->type == JSON_OBJECT) {
            box[i>=beg]  = jsonstr(jsonget(p, "sandbox"));
            net[i>=beg]  = jsonstr(jsonget(p, "network"));
            role[i>=beg] = jsonstr(jsonget(p, "role"));
        }
    }
    if (!box[1].len && !net[1].len) {
        return {};
    }
    i32 ib   = box[1].len > 0;
    i32 in   = net[1].len > 0;
    b32 rbox = box[ib].len && find(role[ib], "sandbox")>=0;
    b32 rnet = net[in].len && find(role[in], "network")>=0;
    Buf     b(a, 128);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "sandbox", box[ib]);
    putstrkey(&w, "network", net[in]);
    if (rbox || rnet) {
        putstrkey(&w, "role", !rnet ? Str("sandbox") : !rbox ? Str("network")
                                                             : Str("sandbox network"));
    }
    putend(&w);
    return finish(&b);
}

// An id and the call it goes with, as raw JSON text, while copying.
struct CopyRef {
    Str id;
    Str call;
};

// Copy a log, its replayed lines, for session to, cut after turn (all of
// it if negative), with the session directory spelled olds[k] replaced
// by news[k] in every line, and a title record at now. With win, each in
// either separator too. An import's copy (COPY_IMPORT) says so instead,
// and a side chat's (COPY_SIDE) is whole and closes its open turn.
//
// A fork into another folder (COPY_MOVE, wt) works in wt->cwd: its
// session record says so, with moved_from, and keeps only the roots
// outside the old folder, and memory:1 if memory was on, to be decided
// anew. Of the records that describe or act on the old folder, none
// come along: its prefix and the tools that joined it, instructions and
// memory, which the new folder's replace when it opens, its snapshots,
// which a rewind would write back there, and its grants of paths there.
// A notice of kind "moved" tells its agent, last.
static LogCopy logcopy(Arena *a, Arena scratch, Slice<Str> lines, Str from,
                       Str to, Slice<Str> olds, Slice<Str> news, i64 turn,
                       i64 now, b32 win, i32 kind = COPY_FORK, CopyWt *wt = 0)
{
    b32 imported = kind == COPY_IMPORT;
    b32 side     = kind == COPY_SIDE;
    b32 moved    = kind==COPY_MOVE && wt;
    turn = side ? -1 : turn;
    LogCopy r = {};
    if (!lines.len || evparse(&scratch, lines[0]).ev!=EV_SESSION) {
        r.err = "the session's log does not begin with its session record";
        return r;
    } else if (jsonget(evparse(&scratch, lines[0]).root, "parent")->type == JSON_STRING) {
        r.err = "a subagent cannot be forked, only the session it worked for";
        return r;
    }

    // A turn a rewind took out of the conversation (cut) is gone
    LogCuts cuts = logcuts(a, scratch, lines);
    if (turn>0 && turncut(&cuts, turn)) {
        Buf b(&scratch, 64);
        print(&b, "turn ");
        print(&b, turn);
        print(&b, " was rewound out of the conversation");
        r.err = clone(a, finish(&b));
        return r;
    }

    // The cut: after turn.end{turn}, then on to the next turn's start
    // (end -2 while looking for it)
    iz  end   = turn<0 ? lines.len : -1;
    i64 most  = 0;
    Str title = {};
    for (iz i = 0; i < lines.len; i++) {
        Arena t     = scratch;
        EvRec rec   = evparse(&t, lines[i]);
        b32   begin = i>0 && (rec.ev==EV_USER || rec.ev==EV_TURN);
        if (rec.ev == EV_TITLE) {
            title = clone(a, jsonstr(jsonget(rec.root, "text")));
        } else if (rec.ev == EV_TURN) {
            i64 n = jsonint(jsonget(rec.root, "n"), 0);
            most  = n>most ? n : most;
        }
        if (end==-1 && turn==0 && begin) {
            end = i;
        } else if (end==-1 && turn>0 && rec.ev==EV_TURNEND &&
                   jsonint(jsonget(rec.root, "turn"), -1)==turn) {
            end = -2;
        } else if (end==-2 && begin) {
            end = i;
        }
    }
    end = end==-2 || (end==-1 && turn==0) ? lines.len : end;
    if (end < 0) {
        Buf b(&scratch, 64);
        print(&b, turn>most ? Str("no turn ") : Str("turn "));
        print(&b, turn);
        print(&b, turn>most ? Str(" in this session") : Str(" has not ended"));
        r.err = clone(a, finish(&b));
        return r;
    }

    // What the cut leaves, with its open calls, asks and jobs by the raw
    // text of their ids, which point into lines: each push follows the
    // last use of that line's parse, as in logopen
    b32            bypass   = 0;
    b32            paused   = 0;  // by the last pause record
    b32            todos    = 0;  // by the last todo record: a list
    b32            memory   = 0;
    Str            planfile = {};
    Str            cwd      = {};  // raw, from the session record
    Slice<Str>     tools    = {};  // started, not ended
    Slice<Str>     ended    = {};  // since the last assistant record
    Slice<CopyRef> asks     = {};  // not answered: {req, call}
    Slice<CopyRef> jobs     = {};  // started, not ended: {job, call}
    iz             asst     = -1;  // the last assistant record
    for (iz i = 0; i < end; i++) {
        Arena t    = scratch;
        EvRec rec  = evparse(&t, lines[i]);
        Json *id   = jsonget(rec.root, "call");
        Str   call = id->type==JSON_STRING ? id->raw : Str{};
        Json *rq   = jsonget(rec.root, "req");
        Str   req  = rq->type==JSON_STRING ? rq->raw : Str{};
        switch (rec.ev) {
        case EV_SESSION: {
            Json *dir = jsonget(rec.root, "cwd");
            cwd = dir->type==JSON_STRING ? dir->raw : Str{};
        } break;
        case EV_ASSISTANT:
            asst      = i;
            ended.len = 0;
            break;
        case EV_TOOLSTART:
            if (call.data) {
                tools = push(&scratch, tools, call);
            }
            break;
        case EV_TOOLEND:
            logforget(&tools, call);
            if (call.data) {
                ended = push(&scratch, ended, call);
            }
            break;
        case EV_ASK:
            if (req.data && call.data) {
                asks = push(&scratch, asks, CopyRef{req, call});
            }
            break;
        case EV_ANSWER:
            for (iz k = 0; k < asks.len; k++) {
                if (asks[k].id == req) {
                    asks[k] = asks[asks.len-1];
                    asks.len--;
                    break;
                }
            }
            break;
        case EV_JOBSTART: {
            Json *n = jsonget(rec.root, "job");
            if (n->type==JSON_NUMBER && call.data) {
                jobs = push(&scratch, jobs, CopyRef{n->raw, call});
            }
        } break;
        case EV_JOBEND: {
            Str n = jsonget(rec.root, "job")->raw;
            for (iz k = 0; k < jobs.len; k++) {
                if (jobs[k].id == n) {
                    for (iz m = k+1; m < jobs.len; m++) {
                        jobs[m-1] = jobs[m];
                    }
                    jobs.len--;
                    break;
                }
            }
        } break;
        case EV_TURN:
            r.turn = jsonint(jsonget(rec.root, "n"), r.turn);
            r.open = 1;
            break;
        case EV_TURNEND:
            r.open = 0;
            break;
        case EV_MODEL:
            r.model = clone(a, jsonstr(jsonget(rec.root, "model")));
            break;
        case EV_MEMORY:
            memory |= jsonstr(jsonget(rec.root, "dir")).len > 0;
            break;
        case EV_MODE:
            bypass   = jsonstr(jsonget(rec.root, "mode")) == "bypass";
            planfile = clone(a, jsonstr(jsonget(rec.root, "path")));
            break;
        case EV_PAUSE:
            paused = jsonint(jsonget(rec.root, "on"), 0) != 0;
            break;
        case EV_TODO:
            todos = jsonget(rec.root, "items")->child != 0;
            break;
        }
    }

    // In a side chat's open turn, the calls of its last assistant record
    // that never started
    Slice<Json *> unstarted = {};
    if (side && r.open && asst>=0) {
        EvRec rec = evparse(&scratch, lines[asst]);
        for (Json *k = jsonget(rec.root, "blocks")->child; k; k = k->next) {
            Json *cid  = jsonget(k, "id");
            Str   call = cid->type==JSON_STRING ? cid->raw : Str{};
            if (jsonstr(jsonget(k, "t"))!="call" || !call.data) {
                continue;
            }
            b32 seen = 0;
            for (iz i = 0; i<tools.len && !seen; i++) {
                seen = tools[i] == call;
            }
            for (iz i = 0; i<ended.len && !seen; i++) {
                seen = ended[i] == call;
            }
            if (!seen) {
                unstarted = push(&scratch, unstarted, k);
            }
        }
    }
    // The next turn's prompt, past turns rewound out (cut)
    for (iz i = end; i < lines.len; i++) {
        EvRec rec = evparse(&scratch, lines[i]);
        if ((rec.ev!=EV_USER && rec.ev!=EV_TURN) || incut(&cuts, rec.seq)) {
            continue;
        } else if (rec.ev == EV_USER) {
            r.next    = typedprompt(a, rec.root);
            r.nextrec = clone(a, lines[i]);
        }
        break;
    }
    Str suffix = imported ? Str(" (imported)") :
                 side     ? Str(" (side chat)") : Str(" (fork)");
    r.title = concat(a, title.len ? title : Str("Untitled"), suffix);
    r.turn  = turn<0 ? r.turn : turn;

    // Every spelling of the directory, escaped as in a line
    Slice<Str> o = {};
    Slice<Str> n = {};
    for (iz k = 0; k<olds.len && k<news.len; k++) {
        for (i32 form = 0; form < (win ? 3 : 1); form++) {
            Str x = clone(&scratch, olds[k]);
            Str y = clone(&scratch, news[k]);
            u8  c = form==1 ? '/' : '\\';
            for (iz i = 0; form && i<x.len; i++) {
                x[i] = x[i]=='/' || x[i]=='\\' ? c : x[i];
            }
            for (iz i = 0; form && i<y.len; i++) {
                y[i] = y[i]=='/' || y[i]=='\\' ? c : y[i];
            }
            x = jsonescaped(&scratch, x);
            b32 dup = !x.len;
            for (iz i = 0; i<o.len && !dup; i++) {
                dup = o[i] == x;
            }
            if (!dup) {
                o = push(&scratch, o, x);
                n = push(&scratch, n, jsonescaped(&scratch, y));
            }
        }
    }

    Str head    = concat(&scratch, "{\"sid\":\"", jsonescaped(&scratch, from));
    head        = concat(&scratch, head, "\",");
    Str newhead = concat(&scratch, "{\"sid\":\"", jsonescaped(&scratch, to));
    newhead     = concat(&scratch, newhead, "\",");
    i64 last    = 0;
    Buf out(a, 4096);
    for (iz i = 0; i < end; i++) {
        Arena t    = scratch;
        Str   line = lines[i];
        EvRec rec  = evparse(&t, line);
        Str   re   = {};
        last = rec.seq;
        if (i == 0) {
            // Where it came from, early in the session record
            Buf   b(&t, line.len + 256);
            EvOut w = evbegin(&b, to, rec.seq, rec.ts, EV_SESSION);
            if (imported) {
                putstrkey(&w.json, "imported_from", from);
            } else {
                putstrkey(&w.json, "forked_from", from);
                putintkey(&w.json, "fork_turn", r.turn);
                if (side) {
                    putstrkey(&w.json, "side_of", from);
                }
            }
            if (moved) {
                putstrkey(&w.json, "cwd", wt->cwd);
                putstrkey(&w.json, "moved_from", wt->src);
                if (memory) {
                    putintkey(&w.json, "memory", 1);
                }
            } else if (wt) {
                putstrkey(&w.json, "cwd", wt->cwd);
                putkey(&w.json, "worktree");
                putraw(&w.json, wt->record);
            }
            for (Json *m = rec.root->child; m; m = m->next) {
                if (m->key=="sid" || m->key=="seq" || m->key=="ts" || m->key=="ev" ||
                        m->key=="forked_from" || m->key=="fork_turn" ||
                        m->key=="side_of" ||
                        (wt && (m->key=="cwd" || m->key=="worktree")) ||
                        (moved && (m->key=="moved_from" || m->key=="memory" ||
                                   m->key=="nofolder"))) {
                    continue;
                } else if (moved && m->key=="roots") {
                    // Those outside the old folder mean the same places still
                    Slice<Str> keep = {};
                    for (Json *k = m->child; k; k = k->next) {
                        Str p = jsonstr(k);
                        if (p.len && !copyremap(&t, p, wt->src, wt->src, win).len &&
                                !(wt->alt.len && copyremap(&t, p, wt->alt, wt->alt, win).len)) {
                            keep = push(&t, keep, p);
                        }
                    }
                    if (keep.len) {
                        putkey(&w.json, "roots");
                        putarray(&w.json);
                        for (iz k = 0; k < keep.len; k++) {
                            putstr(&w.json, keep[k]);
                        }
                        putend(&w.json);
                    }
                    continue;
                }
                putkey(&w.json, m->key);
                putjson(&w.json, m);
            }
            line = evend(&w);
        } else if (moved && movedrops(t, &rec, wt, win)) {
            continue;  // of the old folder
        } else if (wt && !moved &&
                   (re = copyremapped(&t, carve(&t, 1<<16), &rec, wt, to, win)).len) {
            line = re;  // its paths in the original's checkout, in the worktree's
        } else if (startswith(line, head)) {
            line = concat(&t, newhead, cuthead(line, head.len));
        } else {
            // Written some other way: the record anew, with the new sid
            Buf     b(&t, line.len + 256);
            JsonOut w = {&b};
            putobject(&w);
            putstrkey(&w, "sid", to);
            for (Json *m = rec.root->child; m; m = m->next) {
                if (!(m->key == "sid")) {
                    putkey(&w, m->key);
                    putjson(&w, m);
                }
            }
            putend(&w);
            putbyte(&b, '\n');
            line = finish(&b);
        }
        printreplaced(&out, line, o, n);
    }

    // A side chat closes the turn it cut into
    for (iz i = 0; side && r.open && i<tools.len; i++) {
        Buf   b(&scratch, 256);
        EvOut w = evbegin(&b, to, ++last, now, EV_TOOLEND);
        putkey(&w.json, "call");
        putraw(&w.json, tools[i]);
        putstrkey(&w.json, "status", "cancelled");
        putstrkey(&w.json, "text", "[still running in the main session when "
                                   "this side chat began]");
        printreplaced(&out, evend(&w), o, n);
    }
    for (iz i = 0; side && r.open && i<unstarted.len; i++) {
        Json *k    = unstarted[i];
        Str   call = jsonget(k, "id")->raw;
        for (iz q = 0; q < asks.len; q++) {
            if (!(asks[q].call == call)) {
                continue;
            }
            Buf   b(&scratch, 256);
            EvOut w = evbegin(&b, to, ++last, now, EV_ANSWER);
            putkey(&w.json, "req");
            putraw(&w.json, asks[q].id);
            putstrkey(&w.json, "decision", "deny");
            putstrkey(&w.json, "by", "cancel");
            putstrkey(&w.json, "note", "asked in the main session when this "
                                       "side chat began");
            printreplaced(&out, evend(&w), o, n);
        }
        Str   args = jsonstr(jsonget(k, "args"));
        Buf   b(&scratch, 256 + args.len + args.len/8 + cwd.len);
        EvOut w = evbegin(&b, to, ++last, now, EV_TOOLSTART);
        putkey(&w.json, "call");
        putraw(&w.json, call);
        putstrkey(&w.json, "name", jsonstr(jsonget(k, "name")));
        putstrkey(&w.json, "args", args);
        putkey(&w.json, "cwd");
        if (cwd.data) {
            putraw(&w.json, cwd);
        } else {
            putstr(&w.json, "");
        }
        printreplaced(&out, evend(&w), o, n);

        b.len = 0;
        w = evbegin(&b, to, ++last, now, EV_TOOLEND);
        putkey(&w.json, "call");
        putraw(&w.json, call);
        putstrkey(&w.json, "status", "cancelled");
        putstrkey(&w.json, "text", "[not yet run in the main session when "
                                   "this side chat began]");
        printreplaced(&out, evend(&w), o, n);
    }
    for (iz i = 0; !imported && i<jobs.len; i++) {
        // It goes on in the original alone, with nothing to tell here
        Buf   b(&scratch, 256);
        EvOut w = evbegin(&b, to, ++last, now, EV_JOBEND);
        putkey(&w.json, "job");
        putraw(&w.json, jobs[i].id);
        putkey(&w.json, "call");
        putraw(&w.json, jobs[i].call);
        putstrkey(&w.json, "status", "forked");
        putstrkey(&w.json, "text", side ? Str("still running in the main session "
                                              "when this side chat began")
                                        : Str("still running in the original "
                                              "session when this fork was made"));
        putintkey(&w.json, "notice", 0);
        printreplaced(&out, evend(&w), o, n);
    }
    if (side && r.open) {
        Buf   b(&scratch, 128);
        EvOut w = evbegin(&b, to, ++last, now, EV_TURNEND);
        putintkey(&w.json, "turn", r.turn);
        putstrkey(&w.json, "why", "side");
        printreplaced(&out, evend(&w), o, n);
        r.open = 0;
    }
    if (paused) {
        // So was a pause: the copy goes when asked
        Buf   b(&scratch, 128);
        EvOut w = evbegin(&b, to, ++last, now, EV_PAUSE);
        putintkey(&w.json, "on", 0);
        printreplaced(&out, evend(&w), o, n);
    }
    Str nets = copynets(&scratch, lines, end);
    if (nets.len) {
        Buf   b(&scratch, 256 + nets.len);
        EvOut w = evbegin(&b, to, ++last, now, EV_SHELLNET);
        putkey(&w.json, "nets");
        putraw(&w.json, nets);
        print(&out, evend(&w));
    }
    Str picks = copypicks(&scratch, lines, end);
    if (picks.len) {
        Buf   b(&scratch, 256 + picks.len);
        EvOut w = evbegin(&b, to, ++last, now, EV_SANDBOX);
        putkey(&w.json, "picked");
        putraw(&w.json, picks);
        putstrkey(&w.json, "by", "fork");
        print(&out, evend(&w));
    }
    if (bypass && !imported) {
        // Bypass was the user's pick for that session alone
        Buf   b(&scratch, 256 + planfile.len);
        EvOut w = evbegin(&b, to, ++last, now, EV_MODE);
        putstrkey(&w.json, "mode", "default");
        putstrkey(&w.json, "by", "fork");
        putstrkey(&w.json, "path", planfile);
        printreplaced(&out, evend(&w), o, n);
    }
    if (side && todos) {
        // The list is the main agent's, whose work a side chat does not
        // carry on: left, its open items drew the end-of-turn nudge to
        // go on with them (#151)
        Buf   b(&scratch, 128);
        EvOut w = evbegin(&b, to, ++last, now, EV_TODO);
        putkey(&w.json, "items");
        putarray(&w.json);
        putend(&w.json);
        print(&out, evend(&w));
    }
    if (side || moved) {
        // What it is, durable, so that its first request has it
        Str   text = wt ? wt->notice : sidenotice(&scratch, from, title);
        Buf   b(&scratch, 256 + text.len + text.len/8);
        EvOut w = evbegin(&b, to, ++last, now, EV_NOTICE);
        putstrkey(&w.json, "kind", moved ? Str("moved") : wt ? Str("worktree") : Str("side"));
        putstrkey(&w.json, "text", text);
        print(&out, evend(&w));
    }
    {
        // A worktree's, untitled, is titled by its first prompt
        r.title = wt && !moved ? Str{} : r.title;
        Buf   b(&scratch, 256 + r.title.len);
        EvOut w = evbegin(&b, to, last+1, now, EV_TITLE);
        putstrkey(&w.json, "text", r.title);
        putstrkey(&w.json, "by", "auto");
        // The copy ends here: the records before it are from, whose
        // cost its own view counts, not this one's (copyusd)
        putstrkey(&w.json, "copy_of", from);
        if (side) {
            putintkey(&w.json, "side", 1);
        }
        print(&out, evend(&w));
    }
    r.log   = finish(&out);
    r.files = lognames(a, r.log);
    return r;
}


// Imports
//
// An import is a new session from a raw log written elsewhere, perhaps
// on another machine, and so not trusted: its records may name any
// path, and some would have the engine read or write there (a snap's
// path, which rewind writes; a tool result's image, read into requests)
// or widen the guard (roots, temp, grants). Only the conversation is
// kept, by an allowlist of events, and of those records the fields
// that name files of the old session's directory are dropped, since
// those files never come along. The session record is made anew for
// where the session now works (cwd, model, endpoint, scratch), keeping
// the role, its prompt and tools, the edit format and the step limit.
// With the prefix and instruction records gone, opening the session
// builds its prefix afresh, for its new place. Foreign paths in the
// text of old calls and results stay, as history. A torn final line is
// left out, and a log whose lines are mostly not records of its session
// is refused. The copy is then logcopy's, imported, whole.

struct LogImport {
    Str log;      // the new events.jsonl, null on failure
    Str err;      // why not
    Str from;     // the session it was
    Str title;    // the import's own
    i32 kept;     // records kept
    i32 dropped;  // records of events not kept
    i32 bad;      // lines that were no record of the session
};

// Whether an import keeps records of an event: the conversation's.
static b32 importkeeps(i32 ev)
{
    switch (ev) {
    case EV_TITLE:
    case EV_USER:
    case EV_TURN:
    case EV_ATTEMPT:
    case EV_ASSISTANT:
    case EV_TOOLSTART:
    case EV_TOOLEND:
    case EV_RETRY:
    case EV_NUDGE:
    case EV_TURNEND:
    case EV_NOTE:
    case EV_COMPACT:
    case EV_TODO:
    case EV_NOTICE:
        return 1;
    }
    return 0;
}

// Whether an import drops a field: of a tool result, one naming a file
// or a session of the old state directory (spill, image, images, pdf,
// child, a message's target), or describing one; of a message's notice,
// its sender, whose title and text stay; of a user record, its images,
// files and the sessions it mentioned. The URLs one session vouched for
// to another (urls) go too, as grants do, and a plugin display's folder
// (display_dir), not there: its display stays, its images alt text.
static b32 importdrops(i32 ev, Str key)
{
    if (key == "urls") {
        return 1;
    }
    if (ev == EV_NOTICE) {
        return key == "from";
    } else if (ev == EV_USER) {
        return key=="images" || key=="files" || key=="sessions";
    }
    return key=="spill" || key=="bytes" || key=="image" || key=="images" ||
           key=="width" || key=="height" || key=="shot" || key=="pdf" ||
           key=="pages" || key=="child" || key=="host" || key=="job" ||
           key=="to" || key=="shell_cwd" || key=="shell_pwd" || key=="shell_env" ||
         key=="display_dir";
}

// A tool result, notice or user record without the fields an import
// drops, or the line itself if it has none.
static Str importstrip(Arena *a, EvRec *rec, Str line)
{
    b32 any = 0;
    for (Json *m = rec->root->child; m; m = m->next) {
        any |= importdrops(rec->ev, m->key);
    }
    if (!any) {
        return line;
    }
    Buf     b(a, line.len);
    JsonOut w = {&b};
    putobject(&w);
    for (Json *m = rec->root->child; m; m = m->next) {
        if (!importdrops(rec->ev, m->key)) {
            putkey(&w, m->key);
            putjson(&w, m);
        }
    }
    putend(&w);
    putbyte(&b, '\n');
    return finish(&b);
}

// Whether a session record is a chat's ([role] kind). It was "chat":1
// for a day, before any release.
static b32 chatrecord(Json *j)
{
    return jsonstr(jsonget(j, "kind"))=="chat" || jsonint(jsonget(j, "chat"), 0)==1;
}

// The session record made anew for where the session now works: in a
// folder of its own with nofolder (new {nofolder}), its work folder.
static Str importsession(Arena *a, EvRec *rec, Str cwd, Str model,
                         Str endpoint, Str scratch, Str work, b32 nofolder)
{
    static Str const kept[] = {"role", "name", "kind", "chat", "prompt", "tools",
                               "edit_format", "steps", "questions"};
    Json *j = rec->root;
    Buf   b(a, 1024 + cwd.len + model.len + endpoint.len + scratch.len + work.len);
    EvOut w = evbegin(&b, rec->sid, rec->seq, rec->ts, EV_SESSION);
    putintkey(&w.json, "proto", 0);
    Json *v = jsonget(j, "version");
    if (v->type == JSON_STRING) {
        putstrkey(&w.json, "version", jsonstr(v));
    }
    putstrkey(&w.json, "cwd", cwd);
    putstrkey(&w.json, "model", model);
    putstrkey(&w.json, "endpoint", endpoint);
    if (scratch.len) {
        putstrkey(&w.json, "scratch", scratch);
    }
    if (work.len) {
        putstrkey(&w.json, "work", work);
    }
    for (iz k = 0; k < countof(kept); k++) {
        Json *m = jsonget(j, kept[k]);
        if (m->type != JSON_MISSING) {
            putkey(&w.json, kept[k]);
            putjson(&w.json, m);
        }
    }
    if (nofolder) {
        putintkey(&w.json, "nofolder", 1);
    }
    return evend(&w);
}

// An import of a raw log, data, as session to, working in cwd with the
// model at the endpoint (a URL), with its scratch directory there and
// its work folder, and titled at now, in a folder of its own with
// nofolder (cwd, its work folder too). A session
// is listed only by a first line under 4 KiB.
static LogImport logimport(Arena *a, Arena scratch, Str data, Str to, Str cwd,
                           Str model, Str endpoint, Str dir, Str work, i64 now,
                           b32 nofolder = 0)
{
    LogImport r = {};

    // Its complete lines, a torn tail left out
    Slice<Str> lines = {};
    for (Str rest = data;;) {
        Cut c = cut(rest, '\n');
        if (!c.ok) {
            break;
        }
        rest  = c.tail;
        lines = push(&scratch, lines, Str{c.head.data, c.head.len+1});
    }

    {
        Arena t   = scratch;
        EvRec rec = lines.len ? evparse(&t, lines[0]) : EvRec{};
        if (!rec.ok || rec.ev!=EV_SESSION || rec.seq!=1 || !validsid(rec.sid)) {
            r.err = "not a session's raw log: it must begin with its session record";
            return r;
        } else if (jsonget(rec.root, "parent")->type == JSON_STRING) {
            r.err = "a subagent's log cannot be imported, only its parent's";
            return r;
        }
        r.from = clone(a, rec.sid);
    }

    // The conversation as it stands, without turns rewound out of it
    LogCuts    cuts = logcuts(a, scratch, lines);
    Slice<Str> kept = {};
    i64        last = 0;
    for (iz i = 0; i < lines.len; i++) {
        Arena t    = scratch;
        Str   line = lines[i];
        EvRec rec  = evparse(&t, line);
        if (!evvalid(&rec, r.from, last)) {
            r.bad++;
            continue;
        }
        last = rec.seq;
        if (i == 0) {
            line = importsession(a, &rec, cwd, model, endpoint, dir, work, nofolder);
        } else if (!importkeeps(rec.ev) || incut(&cuts, rec.seq)) {
            r.dropped++;
            continue;
        } else if (rec.ev==EV_TOOLEND || rec.ev==EV_NOTICE || rec.ev==EV_USER) {
            line = importstrip(a, &rec, line);
        }
        kept = push(&scratch, kept, line);  // t is dead now
        r.kept++;
    }
    if (r.bad > lines.len/2) {
        r.err = "most of its lines are not records of its session";
        return r;
    }

    LogCopy c = logcopy(a, scratch, kept, r.from, to, {}, {}, -1, now, 0, COPY_IMPORT);
    if (c.err.len) {
        r.err = c.err;
        return r;
    } else if (cut(c.log, '\n').head.len >= 4096) {
        r.err = "its session record is too long to be listed: over 4 KiB";
        return r;
    }
    r.log   = c.log;
    r.title = c.title;
    return r;
}
