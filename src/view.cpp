// Session view model: one session's transcript and state, built only
// from protocol v0 records
//
// The GUI never reads engine memory. It applies event records, the same
// lines the session log holds, to its own model of each session, and
// draws from that. Streamed deltas grow provisional messages, which the
// committed assistant record later replaces. Tool calls become rows that
// tool.start, tool.out and tool.end fill in, and asks become cards that
// answer resolves. Transient records keep the liveness state: what the
// session is doing, how fast, and how long since the model sent data.
//
// Durable records are applied once each, in seq order: a record already
// applied is ignored, and one that skips ahead means records were lost
// (a full mailbox), so the view asks for a resync from the log (gap),
// which applies the rest in order. Replays may skip numbers, as logs do
// around damaged lines, so while one runs (loose) any later seq goes.
// A view that went missing records says so (lost) until resynced.
// Deltas of an attempt already committed are stale and ignored, which
// covers deltas that arrive after a resync read their commit.
//
// Memory, by lifetime:
//   text   message sources, appended forever; the streaming message is
//          the last allocation, so its deltas extend it in place
//   msgs   the message array, alone in its arena so it grows in place
//   aux    tool rows and asks, their details and output tails
//   cache  parsed documents and layouts, shared by every view and reset
//          wholesale when full: a generation number marks everything
//          made before as stale
//
// Messages have heights, measured once laid out or else estimated from
// their size, and each knows its top: the prefix sum of the heights
// above it, recomputed lazily at most once per frame, which a binary
// search turns into the range of messages on screen.
//
// A selection is a pair of positions (message, source offset), ordered
// lexicographically, so it spans messages and survives relayout and
// streaming. Copying turns it back into text or markdown.
//
// Reasoning shows as the [ui] thinking setting says (viewthink): folded
// to its header, even while it streams (fold, the default), folded with
// its last lines showing under the header while it streams (tail), open,
// or not at all (hide), when it takes no space and draws nothing. A row
// the user opened or closed keeps that (chosen) through setting
// changes, and through its commit: a commit, or a snapshot, carries the
// state of the provisional reasoning it replaces over to its own, by
// their place among the response's reasoning.
//
// Tool rows fold as [ui] tools says (viewtools): auto, the default, folds
// reads, writes and todo lists, and once a call ends opens a failure and
// folds a background job's start and a long shell output; fold and open
// apply to every row; tail folds as auto does, but for a command's row
// while it runs, which shows its last lines. A row the user opened or
// closed keeps that, through its end too. A session's own toggles (viewshowtools, viewshowthink)
// open every row of their kind, hidden reasoning included, and another
// (viewfoldshell) folds every shell and grep row, over the tools toggle too,
// each until turned off, leaving the configuration alone.
//
// A row showing its tail (peek) is folded, as find, selection and the
// anchor see it, but takes the height of its last lines, at most a
// window's (peekh), which the frontend draws there. Only a row that
// streams shows its tail: reasoning while it is the stream, a command's
// row while it runs. Once it ends the tail goes and the row is folded,
// as it would be under fold. A row the user chose to tail, by Ctrl+click
// (viewpeek), does the same, folded once it ends.
//
// A fold the view makes by itself, of a row that shows something, waits
// a moment (FOLD_HOLD, from the record's time) and the row is drawn as it
// was meanwhile: a tail that ends, a command's output that auto folds as
// it ends, long or moved to the background. It is folded already, but
// shows a tail as tall as it was drawn (holdto, holdh) until the
// frontend's clock passes the moment (viewsettle). A click, a setting or
// a toggle folds or opens at once, cancelling it. Old records, a replay's,
// are past their moment, and records with no time fold at once.
//
// A search (ViewSearch) finds text in what the messages show, as copied
// text has it, not in their markdown, so that text copied from the
// transcript finds itself: ASCII case ignored, and any run of whitespace
// matching any other. Hits are kept as the source ranges they cover.
// Only rows that show are searched, not folded ones nor hidden
// reasoning. It keeps up with the view a budget of bytes at a time,
// searching again only from the first message that changed, which while
// streaming is at the end.
//
// A change of width keeps what is at the top edge there (viewanchor,
// anchory): the message, the source offset its line there begins at, and
// how far into that line the edge is, found in the old layout and put
// back in the new one.
//
// The context gauge's numbers come from records that carry them: the
// tokens the context holds, where it compacts and the model's window
// (ctx, compact_at, tokens on attempt, turn.end and live), and a response's
// usage, its tokens and how many of them the server had cached.
//
// Besides its transcript a view keeps what the panels beside it show:
// the agent's todo list, the session's background jobs with the latest
// of their output, the files write and edit changed (snapshots), which
// a rewind puts back, and the instruction files loaded. Compactions and
// rewinds are cards in the transcript, and notices the agent read are
// folded notes, so that the user sees what the agent was told.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    VIEW_USER,
    VIEW_ASSISTANT,
    VIEW_THINK,
    VIEW_TOOL,
    VIEW_NOTE,
    VIEW_ASK,
    VIEW_COMPACT,  // a compaction's card
    VIEW_REWIND,   // a rewind's card
    VIEW_MARK,     // a change to the session, one line: its label, then text
};

// The longest folder a view's images are from (viewimages), as the
// image cache's paths are at most INLINE_PATHMAX; the chart blocks a
// view keeps shown as their source (chartsrcset)
enum : i32 { VIEW_IMGBASE = 1024, VIEW_CHARTSRC = 16 };

// A chart block shown as its source: its key (chartsrckey), 0 for a free
// slot, its message, to lay out again when it's let go, and when it was
// set, the oldest let go first.
struct ChartSrc {
    u64 key;
    i32 msg;
    i64 seq;
};

// How tool rows fold ([ui] tools)
enum : i32 {
    TOOLS_AUTO,  // by kind and outcome
    TOOLS_FOLD,
    TOOLS_OPEN,
    TOOLS_TAIL,  // as auto, but a running command's last lines show
    TOOLS_COUNT,
};

static Str toolsnames[] = {"auto", "fold", "open", "tail"};
static_assert(countof(toolsnames) == TOOLS_COUNT);

// The setting's value from its name, or -1 if it names none.
static i32 toolsparse(Str s)
{
    for (i32 i = 0; i < TOOLS_COUNT; i++) {
        if (toolsnames[i] == s) {
            return i;
        }
    }
    return -1;
}

// Tool rows
enum : i32 {
    VTOOL_CALLED,     // committed, not yet started
    VTOOL_STREAMING,  // provisional: its arguments are arriving
    VTOOL_ASKING,     // waiting for the user's answer
    VTOOL_RUNNING,
    VTOOL_OK,
    VTOOL_ERROR,
    VTOOL_DENIED,
    VTOOL_TIMEOUT,
    VTOOL_CANCELLED,
    VTOOL_UNKNOWN,
    VTOOL_BACKGROUND,  // a command moved to the background, as a job
    VTOOL_STOPPED,     // a command the user stopped, the turn going on
    VTOOL_COUNT,
};

static Str vtoolnames[] = {
    "called", "streaming", "asking", "running", "ok", "error", "denied",
    "timeout", "cancelled", "unknown", "background", "stopped",
};
static_assert(countof(vtoolnames) == VTOOL_COUNT);

// Background jobs, as job.end has them
enum : i32 {
    VJOB_RUNNING,
    VJOB_EXITED,
    VJOB_TIMEOUT,
    VJOB_KILLED,
    VJOB_CLOSED,
    VJOB_LIMIT,
    VJOB_UNKNOWN,
    VJOB_FORKED,  // it ran on in the session this one is a fork of
    VJOB_COUNT,
};

static Str vjobnames[] = {
    "running", "exited", "timeout", "killed", "closed", "limit", "unknown",
    "forked",
};
static_assert(countof(vjobnames) == VJOB_COUNT);

// Todo items
enum : i32 {
    VTODO_PENDING,
    VTODO_ACTIVE,
    VTODO_DONE,
};

// Asks
enum : i32 {
    VASK_PENDING,
    VASK_ALLOWED,
    VASK_DENIED,
};

// How a turn ended, as a desktop notification tells of it (endwhy):
// the ends the session came to by itself, and the rest
enum : i32 {
    END_OTHER,   // cancelled by the user, a side chat's start, a crash
    END_DONE,
    END_ERROR,
    END_BUDGET,
};

// What a session is doing, from live records ("closed": not loaded)
enum : i32 {
    LIVE_IDLE,
    LIVE_DISCOVER,
    LIVE_WAITING,
    LIVE_STREAMING,
    LIVE_ERROR,      // reading an error response
    LIVE_BACKOFF,
    LIVE_TOOL,
    LIVE_ASK,
    LIVE_QUEUED,      // waiting for its turn at the endpoint
    LIVE_TASK,        // waiting for its subagents
    LIVE_MCP,         // waiting for its MCP servers to start
    LIVE_WORKTREE,    // waiting for git to make its worktree
    LIVE_COMPACTING,  // a summary request runs
    LIVE_RELAY,       // paused: no connected computer relays its calls
    LIVE_AUTH,        // its endpoint's ChatGPT sign-in is refreshed
    LIVE_PAUSED,      // the user paused it before its next request
    LIVE_PLUGIN,      // waiting for plugins to judge a tool call
    LIVE_CLOSED,
    LIVE_COUNT,
};

static Str livenames[] = {
    "idle", "discover", "waiting", "streaming", "error", "backoff", "tool",
    "ask", "queued", "task", "mcp", "worktree", "compacting", "relay", "auth",
    "paused", "plugin", "closed",
};
static_assert(countof(livenames) == LIVE_COUNT);

// How reasoning shows ([ui] thinking)
enum : i32 {
    THINK_FOLD,  // its header only, until opened
    THINK_OPEN,
    THINK_HIDE,  // not at all
    THINK_TAIL,  // folded, its last lines showing while it streams
    THINK_COUNT,
};

static Str thinknames[] = {"fold", "open", "hide", "tail"};
static_assert(countof(thinknames) == THINK_COUNT);

// What folded reasoning counts as it streams ([ui] count)
enum : i32 {
    COUNT_WORDS,
    COUNT_CHARS,
    COUNT_COUNT,
};

static Str countnames[] = {"words", "characters"};
static_assert(countof(countnames) == COUNT_COUNT);

// The setting's value from its name, or -1 if it names none.
static i32 thinkparse(Str s)
{
    for (i32 i = 0; i < THINK_COUNT; i++) {
        if (thinknames[i] == s) {
            return i;
        }
    }
    return -1;
}

// The setting's value from its name, or -1 if it names none.
static i32 countparse(Str s)
{
    for (i32 i = 0; i < COUNT_COUNT; i++) {
        if (countnames[i] == s) {
            return i;
        }
    }
    return -1;
}

enum : iz {
    VIEW_DIFFMAX = 64 << 10,  // bytes of a write's content shown as a diff
    VIEW_SUMMARY = 160,       // bytes of a tool row's summary
};

enum : i64 {
    FOLD_HOLD  = 1000,  // ms a fold the view makes by itself waits
    BRIEF_HOLD = 500,   // ms an agent's message waits, messages only,
                        //   to show whether work follows it
};

// A tool call's row, or an ask's card.
// One of the agent's questions (ask_user), and the user's answer to it.
struct ViewOption {
    Str label;
    Str desc;   // may be empty
    b32 rec;    // recommended
};

struct ViewQuestion {
    Str               text;
    Str               header;
    b32               multi;   // the user may pick several
    Slice<ViewOption> opts;
    Slice<i32>        picked;  // as answered: option indices
    Str               own;     // and words of the user's own
};

struct ViewTool {
    Str  call;      // call id
    Str  name;      // tool name
    Str  args;      // raw arguments (JSON)
    Str  summary;   // one line: the command, the path
    FileRef file;   // the file a file tool's call is about (toolfileref),
                    // relative or not: kind FREF_BAD for none
    Str  cmd;       // a shell call's command, on the first lines of its
                    // row's text, which shows it as a code block; a
                    // command tool's (direct) what it runs
    b32  direct;    // a [command] tool's call: a program run with no
                    // shell, its row a shell row (tool.start's argv)
    i32  block;     // provisional: the response block its arguments are
    i32  status;    // VTOOL_*
    i32  exit;
    b32  hasexit;
    i64  start;     // epoch ms of tool.start
    i64  startseq;  // tool.start's record, which a rewind to it follows
    i64  ms;        // its duration, once ended
    Str  spill;     // the full output, relative to the session directory
    i64  bytes;
    Str  display;   // a plugin tool's: Markdown the row shows, in place of
    Str  displaydir;  // result, the agent's, and the folder its links are
    Str  result;      // from (the plugin's own directory)
    b32  ended;     // tool.end came
    i64  outbytes;  // output so far, while running
    u8  *tail;      // the live output, a buffer reused for each tool.out
    iz   tailcap;
    i64  job;       // the background job it started, 0 if none
    i64  found;     // a search's: grep's matching lines or glob's files,
                    // once it ended well (searchcount), else -1
    b32  foundmore; // and there were more than it listed
    Str  child;     // a task's subagent, once it reported, or a
                    // message's target
    Str  host;      // the host a task's subagent runs on, if not this one
    Str  ctr;       // and its container, if one made for it (t-NAME)
    b32  opened;    // the window reached that subagent (kidsweep), once
    b32  stopasked; // the user pressed its Stop, which goes meanwhile
    b32  want;      // the user asked to see it: shown once reached
    // A task's subagent at work, as its latest task.live said (#156)
    b32  kidlive;   // one came
    b32  kidbusy;   // and the subagent was at work
    i64  kidcalls;  // the calls it made
    i64  kidtokens; // its context, against its window (0 if unknown)
    i64  kidctx;
    i64  kidtodos;  // its todo list's items, and those done
    i64  kiddone;
    i64  kidend;    // epoch ms it was first no longer at work, else 0:
                    // reported, its call waiting on those before it
    i32  snap;      // the file it changed: index+1 in the view's snaps
    b32  elided;    // pruned: the agent sees only where its output is
    Str  image;     // a screenshot, relative to the session directory
    i32  imgw;      // its size in pixels
    i32  imgh;
    // Asks
    Str  req;
    Str  kind;      // path, desktop, plan (detail the plan), plan.enter
    Str  tool;      // the tool that asked
    Str  use;       // a command's ask: what it would do with path, read
                    // or write; else empty
    Str  path;
    Str  detail;
    Str  hint;
    i64  deadline;  // epoch ms, 0 for none (a plan's)
    i32  answer;    // VASK_*
    Str  grant;     // what always would allow: a directory or a file,
                    // or a desktop class (scope "desktop"), or an MCP
                    // server's tools (mcp__SERVER) or one tool's
    Str  access;    // and for what: read or write
    Str  scope;     // "desktop" for a class, else a path
    b32  always;    // allowed for good (a grant)
    Str  trust;     // an MCP project server that may be trusted for good
    b32  trusted;   // and it was
    Str  by;
    Str  note;
    Slice<ViewQuestion> qs;  // kind question's, empty if unreadable
    b32  dflt;      // answered with the recommended options
    f32  formh;     // their form's height, measured (ui.cpp), else 0
    Str  phone;     // answered from the phone of that name
};

// A compaction (kind "summary" or "prune") or a rewind, as a card, of
// files (kind "rewind") or of the conversation (kind "cut").
struct ViewCard {
    Str  kind;       // summary, prune, rewind, cut
    Str  why;        // threshold, overflow, manual, plan or plugin
    i64  before;     // tokens, estimated
    i64  after;
    Str  model;      // the summary's
    Str  focus;      // what a /compact or a plugin asked it to keep, one line
    Str  plugin;     // the plugin that asked for it (why plugin)
    b32  given;      //   or that gave the summary itself: no model
    b32  rebuilt;    // a summary's: the system prompt built again
    Str  changed;    // and what it has new, "instructions, memory"
    i64  ms;
    i32  count;      // messages summarized, outputs elided, files rewound
    i32  conflicts;  // files a rewind left alone
    Str  to;         // a rewind's point: a call id, or else
    i32  turn;       // the start of this turn
    b32  force;
    b32  latest;     // the latest rewind, which may be forced
    i64  cut;        // a cut's record, whose undo (uncut) names it
    i32  lo;         // and the messages it hides, lo up to the card
};

// A cut in force: the conversation rewound to before a turn, turns turn
// through last gone from it, the records from seq from up to the cut's
// own (seq) hidden (see "Conversation cuts" in events.cpp).
struct ViewCut {
    i64 from;
    i64 seq;
    i32 turn;
    i32 last;
};

// Plugins' tools that joined after the prefix's, as a skill brought them,
// by the record of theirs, which a cut may hide.
struct ViewTools {
    i64 seq;
    Str names;
};


// A background job (shell with background, or moved there at its timeout).
struct ViewJob {
    i64  n;
    Str  call;
    Str  command;
    Str  summary;   // its first line
    Str  desc;      // the agent's name for it, one line, or null
    Str  spill;     // the full output, relative to the session directory
    i64  start;     // epoch ms
    i64  deadline;  // epoch ms: the job limit stops it then
    i32  status;    // VJOB_*
    i32  exit;
    b32  hasexit;
    i32  signal;
    i64  bytes;
    i64  ms;        // how long it ran, once ended
    u8  *tail;      // the latest output, a buffer reused for each job.out
    iz   taillen;
    iz   tailcap;
    u8  *held;      // with holdjobs, a newer job.out's, until viewjobsshow:
    iz   heldlen;   // the two buffers trade places then
    iz   heldcap;
    i64  heldbytes;
    b32  hasheld;
    b32  killing;   // a kill was asked for
};

struct ViewTodo {
    Str content;
    i32 status;     // VTODO_*
};

// A todo list as a record had it, kept so that the latest a cut leaves
// shows again.
struct ViewTodos {
    i64             seq;
    Slice<ViewTodo> items;
};

// A message sent to the turn at work, waiting to be taken in (queue).
struct ViewQueued {
    Str text;       // cut to its start if long: unqueue gives it whole
    i64 id;
    b32 steer;      // for the next step, else a prompt for a turn of its own
    b32 cut;        // text is only its start
    i32 images;     // attached
};

// How a session is shared with phones, by its latest share record.
struct ViewShare {
    b32 on;
    i64 until;      // epoch ms: it ends then, if no phone has it open before
    b32 steer;      // a phone may steer it,
    Str why;        //   or why not,
    b32 any;        //   and do all that the user may
    Str req;        // the ask that waits, which a phone may allow,
    b32 allow;
    Str no;         //   or why not
};

// A file that write or edit changed, whose original a rewind restores.
struct ViewSnap {
    Str  call;
    Str  path;      // absolute
    Str  name;      // "snap/N", as a rewind's undone list names it
    i64  seq;
    i32  turn;
    b32  existed;   // else a rewind removes it
    b32  undone;
};

// An instruction file the agent was given.
struct ViewInstr {
    Str why;        // start, nested, changed
    Str path;
    i64 bytes;
    Str importer;   // the file that imported it, if any
};

// A memory in the project's index, MEMORY.md: its line's link and words.
struct ViewMem {
    Str name;
    Str desc;
};

// An image the user attached to a message, in the session directory.
struct ViewImage {
    Str name;  // img/N.png or img/N.jpg
    Str mime;
    i32 w;
    i32 h;
    b32 page;  // a PDF's page (labelled): its file brings it again
};

// A text file attached to a user's message, as the session kept it.
struct ViewFile {
    Str name;  // files/N-NAME, a PDF's text files/N-NAME.pdf.txt
    i64 bytes;
    i64 lines;
};

// What a session spent working, as its records' own times say: in
// requests that answered, in tool calls, and compacting. Waits on the
// user, for the endpoint's line, and backing off between attempts are
// left out, as no record's time holds them: a call's clock starts once
// it is allowed. Calls that ran at once (subagents) count once.
struct ViewWork {
    i64 model;     // ms in requests that answered
    i64 first;     //   of which before their first token, where known
    i64 genms;     // and after it, where known,
    i64 genout;    //   and those requests' output tokens
    i64 tools;     // ms in tool calls
    i64 tasks;     //   of which in subagents' (task)
    i64 compact;   // ms compacting
    i64 in;        // tokens: every prompt's,
    i64 out;       //   every reply's,
    i64 cached;    //   the prompts' read from the cache,
    i64 written;   //   and written to it (Anthropic)
    i32 requests;
    // Cost (price.cpp), from the records' usage: microusd and the
    // requests with no price, the session's own and, for a fork, a side
    // chat or an import, those of the history it copied
    i64 usd;
    i64 unpriced;
    i64 priced;    // requests with a price, $0 if free
    i64 copyusd;
    i64 copyunpriced;
};

// A subagent's spend as the parent's log reports it, by its sid, the
// last report winning (a rewind delivers a notice again). Until it
// reports, or for more than it reported, its own view says (viewcost).
struct ViewKid {
    Str  sid;
    Str  host;      // the host it runs on, if not this one
    Str  call;      // the task call that started it
    i64  usd;       // its report's: it and its own subagents
    i64  unpriced;
    b32  reported;  // with a spend (a report from before costs: not)
    b32  copied;    // in the copied history: not this session's spend
};

// A tool call's span, epoch ms
struct ViewSpan {
    i64 beg;
    i64 end;
    b32 task;
};

struct ViewMsg {
    Str       text;       // source, in the text arena
    i32       role;
    i32       turn;
    i32       attempt;    // the response it came from, 0 if none
    i64       seq;        // durable record, or 0 while provisional
    i32       ver;        // bumped when text or shape changes
    i64       nl;         // newlines in text, for estimates
    b32       prov;       // provisional: streamed, not yet committed
    b32       faded;      // provisional text of a failed attempt
    b32       whole;      // provisional, but all of its text has come
    b32       collapsed;  // only the header shows
    b32       chosen;     // the user opened or closed it: settings keep off
    b32       peek;       // folded, its tail showing while it streams
    b32       tline;      // a task row's foot of progress (taskfoot), as laid out
    i64       holdto;     //   or until then, epoch ms, as a fold waits
    i64       briefto;    // messages only: hidden until then, epoch ms,
                          //   as it streams, unless it joins a run
    f32       holdh;      //   meanwhile as tall as when it began
    b32       fold;       // its header shows and hides the rest
    i32       cuts;       // cuts in force that hide it: rewound away
    b32       md;         // markdown, not plain text
    b32       incontext;  // the user's, left as it is by a summary (kept)
    b32       front;      // a file's Markdown: its frontmatter a table
    b32       lines;      // a chunk of a file's lines (addlines)
    i32       line0;      //   and its first line's number
    i64       estper;     //   its rows when wrapped at estper bytes a
    i64       estrows;    //   row, as estimate last counted them
    i32       startsturn; // the turn this message began, 0 if none
    b32       steers;     // the user's, to a turn at work
    i64       chars;      // reasoning: code points in its text
    i64       words;      //   and words, both kept as it streams
    b32       inword;     //   whether its text so far ends in a word
    i64       ts0;        // reasoning: its first and last deltas, epoch
    i64       ts1;        //   ms, or 0 where it did not stream
    i64       ts;         // the user's taken in, the agent's finished
                          //   (streaming: its last delta): epoch ms,
                          //   0 if not known
    i64       worked;     // the agent's last of a turn: the turn's work, ms
    i32       run;        // messages only: the first row of the run of
                          //   work it is in, plus one, 0 if none (briefruns)
    b32       runopen;    //   and on that first row: the run shown
    b32       reminds;    // a note: a nudge after which what the agent wrote
                          //   before may stand as its report (briefruns)
    Str       label;      // the header, if not the role's name
    Str       from;       // a message's sender, a session's id, or the
                          // endpoint's URL of a mark of a model, or the
    b32       fromkid;    // subagent whose report it is (kind task)
    Str       fromhost;   // and the host it ran on, if not this one
    ViewTool *tool;       // tool rows and asks
    ViewCard *card;       // compactions and rewinds
    Slice<ViewImage> images;  // the user's, attached
    Slice<ViewFile>  files;   // and their text files, for history's recall
    f64       top;        // prefix sum of heights above, with gaps
    f32       h;          // content height: measured, or estimated
    b32       measured;   // h is from a layout at the current width
    // Cached in the shared cache, valid while gen matches
    Doc      *doc;
    i32       docver;
    i32       docgen;
    MsgLayout layout;
    i32       layoutver;
    i32       layoutgen;
    f32       layoutw;
    u32       layoutimg;  // the image boxes' count (Measure.imggen) then
};

struct Pos {
    i32 msg;
    i32 off;
};

enum : i32 {
    SEL_CHAR,
    SEL_WORD,
    SEL_BLOCK,
};

struct Sel {
    Pos anchor;   // where the selection began
    Pos anchor1;  // with word or block units: the end of the first unit
    Pos focus;    // where it extends to
    i32 unit;     // SEL_*
    b32 active;
};

// Documents and layouts of every view, reset together when full.
struct ChartMemo;  // chartui.cpp's
struct ViewCache {
    Arena        arena;
    byte        *base;
    iz           max;    // reset past this many bytes
    i32          gen;
    HlMemo      *memo;
    LayoutCache *lcache;
    ChartMemo   *charts;  // charts and diagrams, by their code (chartkey)
};

struct View {
    Arena           text;
    Arena           meta;
    Arena           aux;
    ViewCache      *c;
    Str             dir;        // the session's directory, for spill paths
    Slice<ViewMsg>  msgs;
    i32             stream;     // the provisional message, -1 if none
    i32             streamkind; // its delta kind: VIEW_ASSISTANT or VIEW_THINK
    i32             prov;       // first provisional message, -1 if none
    byte           *provtext;   // text arena position when it began
    b32             provmixed;  // others were added after it began
    b32             topsdirty;
    f32             gap;        // between messages
    f32             extra;      // header and padding around each message
    f32             foot;       // an open ask's buttons
    f32             thumbw;     // the box a screenshot's thumbnail fits
    f32             thumbh;
    f32             thumbpad;   // and the space around it
    f32             thumbrow;   // the width a user's thumbnails wrap at
    Sel             sel;
    i64             deltas;     // delta records applied, for rates
    i64             deltabytes;
    i64             laidout;    // messages laid out, for benchmarks
    b32             overflow;   // fake agent: events were dropped
    i32             thinking;   // THINK_*: how reasoning shows
    i32             toolmode;   // TOOLS_*: how tool rows fold
    b32             foldshell;  // the session's toggles: every shell row
                                //   folded, every tool row or reasoning
    b32             showtools;  //   open, whatever the mode
    b32             showthink;
    b32             brief;      //   and messages only: each turn's work one
    f32             runh;       //   line, this tall with its gap (briefruns),
    f32             runind;     //   its rows, opened, in by this for its rail
    f32             peekh;      // a tail's window, as tall as [ui] tail_lines
    i64             holdnext;   // the first waiting fold's moment, 0 if none
    i64             evts;       // the record being applied's time, epoch ms
    f32             lastw;      // the width laid out last
    f32             head;       // a message's header line, as drawn
    b32             foldkeep;   // a fold since last drawn: keep the place,
    f64             slack;      //   with this much room past the end, which
                                //   the place's coming back up uses up
    i32             keepmsg;    // the place as last drawn, for a fold to
    f64             keepdy;     //   keep: the message at the top edge, how
    f64             keepy;      //   far into it, and the scroll it was at
    Str             body;       // a lines view: the text its chunks slice
    Slice<HlTok>    toks;       //   and its tokens, over the whole of it

    // Ordering
    i64             lastseq;    // the last durable record applied
    i64             logoff;     // where the last resync's reading ended
    b32             lost;       // records went missing: resync from the log
    b32             loose;      // a replay, or a host's: seq may skip numbers
    i32             doneturn;   // the last committed response:
    i32             doneattempt;  // deltas up to it are stale

    // The session
    Str             title;
    Str             cwd;
    b32             nofolder;   // cwd is a folder of the session's own
    // Where its images are (viewimages): on imghost, its paths Windows'
    // (imgwin) or not, relative ones from imgbase, or with imgbaselen -1
    // from each message's folder; with imgson 0 nowhere, their alt text
    // shown. Kept here, as some views have no arena (filedocview).
    b32             imgson;
    b32             imgwin;
    u64             imghost;
    i32             imgbaselen;
    u8              imgbase[VIEW_IMGBASE];
    // Charts shown as their source (Source), by message and code
    // (chartsrckey), the oldest let go past VIEW_CHARTSRC
    ChartSrc        chartsrc[VIEW_CHARTSRC];
    i64             nchartsrc;  // those set so far, for ChartSrc.seq
    Str             model;
    Str             endpoint;
    Str             shell;      // the shell commands run in, by name
    Str             shellpath;  // and its program
    Str             shellkind;  // and its kind (tools.cpp shellkinds)
    b32             shellset;   // by a shell record, not the prefix
    // Effort, as the latest effort record has it (none: no picker)
    b32             effset;     // there is one
    Str             effort;     // picked, else empty: the model's own
    Str             effdflt;    // the model's own, empty: none sent
    Str             efflevels;  // space-separated, to pick from
    Str             effoff;     // why there are none
    Str             role;
    Str             persona;    // the name its role gives the agent, else empty
    b32             chat;       // a chat ([role] kind): messages only shows no
                                //   lines for the work, and messages once whole
    Str             parent;     // a subagent's parent session, else empty
    Str             pcall;      // and the parent's task call
    b32             remote;     // that parent is on another host
    i32             depth;
    i32             hostcalls;  // task calls with a host, for kidsweep
    Str             tools;      // those offered, if restricted: blank separated
    b32             readsess;   // its agent has read_session (#164)
    Str             cmds;       // its [command] tools, by the last prefix: blank separated
    Str             plugtools;  // its plugins' tools, likewise: A B (PLUGIN), C (PLUGIN)
    Slice<ViewTools> plugadds;  // and those that joined since (viewplugtools)
    Str             roleprompt;
    Str             scratch;    // its scratch directory, if any
    Str             workdir;    // its work folder, if any
    Str             forkedfrom; // the session it was forked from, if any
    i64             forkturn;   // and the turn it was cut after
    Str             movedfrom;  // a fork into another folder: the folder
                                // its original worked in, else empty
    i32             movedat;    // and its "moved" notice's message, plus
                                // one, 0 if none
    u64             movedsum;   // and that notice's text's hash: the same
                                // notice again (after a compaction) is
                                // the same move, still at movedat
    Str             sideof;     // a side chat's original session, else empty
    Str             importedfrom; // an import's original session, else empty
    b32             copying;    // the records are a copy's (copy_of ends it)
    Slice<ViewKid>  kids;       // subagents' spend (ViewKid)
    i32             turn;
    i32             attempt;
    b32             busy;       // a turn is running
    b32             novision;   // its model takes no images (live)
    b32             readonly;   // open elsewhere: answering is not possible
    b32             norewind;   // a rewind's card has no buttons: a phone's
    i64             turnts;     // epoch ms the running turn began
    i32             asks;       // pending asks
    b32             plan;       // plan mode
    i32             nudges;     // the user's pick (nudges records): 1 on,
                                //   -1 off, 0 none
    b32             bypass;     // Bypass mode: nothing asked but plans
    Str             planpath;   // the plan file, once in plan mode
    i32             planver;    // bumped as the plan file may change
    i32             planwrites; // the agent's writes to it, as far as
                                //   its tool calls tell (planver's guess)

    // Liveness, from live and progress records (epoch ms)
    i32             state;      // LIVE_*
    i64             lastdata;   // the model last sent anything
    f64             tps;
    i64             retryat;    // backing off until then
    i64             watchat;    // the nearest watchdog fires then, 0 if none
    i64             watchms;    // and waits this long in all
    i64             pdone;      // prompt processing, tokens of total
    i64             ptotal;
    f64             ptps;       // and its rate, tokens per second
    i64             petaat;     //   and when it ends, as estimated, 0 if not
    i64             ctx;        // the context gauge: the model's window,
    i64             compactat;  //   where compaction begins,
    i64             tokens;     //   the tokens it holds now,
    i64             cached;     //   and of the last prompt, those cached
    i64             outts;      // the last tool.out
    i32             queuepos;   // queued: the place in line, of
    i32             queuelen;
    i32             tasks;      // subagents still at work
    u8              relay[64];  // the computer relaying its calls, if any
    i32             relaylen;
    i64             relayuntil; // paused for a relay: epoch ms it gives up
    b32             relaywin;   // for the window, which runs the built-in model
    Str             retrymodel; // the next attempt's model, from a retry
    b32             retryslow;  // minutes-long waits
    i32             fallback;   // switched to this fallback (1-based)

    // Beside the transcript
    Slice<ViewTodo>  todos;     // the latest list, of those not cut
    Slice<ViewTodos> todolog;   // every list, in order
    Slice<ViewCut>   cuts;      // in force, oldest first
    i64              turnseq;   // the latest turn record
    i64              compactseq; // the latest compaction's record
    Slice<ViewQueued> queue;    // the latest queue record's
    ViewShare        share;
    Slice<ViewJob>   jobs;      // by number
    i32              jobsrun;   // running
    b32              holdjobs;  // job.out waits in held, for viewjobsshow
    Slice<ViewSnap>  snaps;     // in order
    Slice<ViewInstr> instr;     // instruction files, by path
    Slice<Str>       skipped;   // instruction files not loaded
    Str              instrtext; // what went into the system prompt
    Str              memdir;    // the project's memory, empty if none
    Slice<ViewMem>   mems;      // its index, as the agent knows it
    i64              cutseq;    // records before it are summarized

    // What a desktop notification may be about (app.cpp, toastpass): the
    // latest ask and turn end, by their records, which a replay writes
    // again the same
    i64             askseq;      // the last ask's record
    i64             askts;
    i32             askmsg;      // and its message
    i64             endseq;      // the last turn.end's record
    i64             endts;
    i32             endwhy;      // END_*
    Str             enderr;
    b32             endresume;   // another turn follows at once
    i32             endtasks;    // subagents' reports that start one later
    b32             endcompact;  // a compaction's turn (compact) ended
    b32             stopped;     // the user stopped it, and has started no
                                 // turn since: its queue waits for that
    b32             paused;      // the user paused it (pause records)
    u32             permrev;     // counts its grant, revoke and deny
                                 // records, and prefix records (MCP
                                 // servers): the Permissions pane's
                                 // cue to list them again
    Str             boxpick;     // its sandbox and network as picked in
    Str             netpick;     // the Permissions pane, else empty
    i32             contmsg;     // 1 + the note of a turn cut short, which
                                 // offers Continue while idle; 0 if none
    b32             turncompact; // the running turn is one

    // Its work (viewwork), the session's and the running turn's
    ViewWork        work;
    i64             turnwork;    // ms in the running turn
    iz              turnmsg;     // its first message's index
    ViewSpan        spans[32];   // the step's tool calls, not yet merged
    i32             nspans;
};

static ViewCache *newviewcache(Arena *perm, Region *r, iz max)
{
    ViewCache *c = alloc<ViewCache>(perm);
    c->arena = newarena(r);
    c->base  = c->arena.beg;
    c->max   = max;
    return c;
}

static View *newview(Arena *perm, ViewCache *c, Region *text, Region *meta,
                     Region *aux)
{
    View *v = alloc<View>(perm);
    v->c         = c;
    v->text      = newarena(text);
    v->meta      = newarena(meta);
    v->aux       = newarena(aux);
    v->stream    = -1;
    v->prov      = -1;
    v->topsdirty = 1;
    v->state     = LIVE_CLOSED;
    return v;
}

// At frame start: drop every cached document and layout if the cache
// has grown past its budget. Nothing from the cache may be held across
// this call. Measured heights stay right: layouts are only made again.
// Start the cache over once past its budget, or when forced. Returns
// whether it did: everything in it is then stale by gen.
static b32 cachereset(ViewCache *c, b32 force)
{
    if (force || c->arena.beg-c->base > c->max) {
        c->arena.beg = c->base;
        c->gen++;
        c->memo   = 0;
        c->lcache = 0;
        c->charts = 0;
        return 1;
    }
    return 0;
}

// Newlines in s, eight bytes at a time: a history's texts are megabytes,
// and debug builds are slow at them a byte at a time. Under the xor a
// newline is a zero byte, and exactly the zero bytes keep a high bit.
static i64 countnl(Str s)
{
    u64 lo = 0x7f7f7f7f7f7f7f7fu;
    i64 n  = 0;
    iz  i  = 0;
    for (; s.len-i >= 8; i += 8) {
        u64 w = 0;
        __builtin_memcpy(&w, s.data+i, 8);
        w ^= 0x0a0a0a0a0a0a0a0au;
        n += __builtin_popcountll(~(((w & lo) + lo) | w | lo));
    }
    for (; i < s.len; i++) {
        n += s.data[i] == '\n';
    }
    return n;
}

// Code points in s, which is UTF-8: its bytes but continuation bytes.
static i64 countchars(Str s)
{
    i64 n = s.len;
    for (iz i = 0; i < s.len; i++) {
        n -= (s[i] & 0xc0) == 0x80;
    }
    return n;
}

// Words in s, which continues text that ended in a word if *inword: the
// starts of runs of non-whitespace, so a word split across deltas counts
// once. Whitespace is ASCII's; UTF-8's other bytes are all word bytes.
static i64 countwords(Str s, b32 *inword)
{
    i64 n  = 0;
    b32 in = *inword;
    for (iz i = 0; i < s.len; i++) {
        u8  c     = s[i];
        b32 space = c==' ' || (c>='\t' && c<='\r');
        n  += !space && !in;
        in  = !space;
    }
    *inword = in;
    return n;
}

// Whether reasoning not chosen open or closed starts folded.
static b32 thinkfolded(View *v)
{
    return v->thinking!=THINK_OPEN && !v->showthink;
}

// Whether reasoning not chosen shows its tail while it streams.
static b32 thinkpeek(View *v)
{
    return v->thinking==THINK_TAIL && !v->showthink;
}

// Whether a tool row's output is a command's that streams as it runs: a
// shell command's or a command tool's.
static b32 toolcmd(ViewTool *t)
{
    return t->name=="shell" || t->direct;
}

// Whether a message streams, so that it may show its tail: reasoning
// that is the stream, a command's row that has not ended.
static b32 msglive(View *v, ViewMsg *m)
{
    if (m->role == VIEW_THINK) {
        return v->stream>=0 && m==&v->msgs[v->stream];
    } else if (m->role == VIEW_TOOL) {
        ViewTool *t = m->tool;
        return toolcmd(t) && !t->ended && t->status!=VTOOL_STREAMING;
    }
    return 0;
}

// A fold the view makes by itself, of a row that shows something: it
// waits a moment, from the record's time, folded but drawn meanwhile as
// tall as it was, as a tail (its last lines). Returns 0 where it cannot
// wait, a record with no time or a row that takes no room, for the
// caller to fold it at once.
static b32 holdfold(View *v, ViewMsg *m)
{
    if (!v->evts || m->h<=0) {
        return 0;
    }
    if (!m->collapsed || !m->peek) {
        m->measured = 0;  // open: a tail now (a tail stays as laid out)
        m->ver++;
    }
    m->holdh     = m->h;
    m->holdto    = v->evts + FOLD_HOLD;
    m->collapsed = 1;
    m->peek      = 1;
    v->topsdirty = 1;
    v->holdnext  = v->holdnext && v->holdnext<m->holdto ? v->holdnext : m->holdto;
    return 1;
}

// A waiting fold no longer waits: folded at its moment, or taken over
// by a click, a setting or a toggle.
static void unhold(ViewMsg *m)
{
    m->holdto = 0;
    m->holdh  = 0;
}

// The height of a row's tail: as tall as it was while a fold waits, else
// a window's.
static f32 peekwin(View *v, ViewMsg *m)
{
    return m->holdto ? m->holdh : v->peekh;
}

// Another block follows the one streaming, whose text is then whole.
static void wholestream(View *v)
{
    if (v->stream >= 0) {
        v->msgs[v->stream].whole = 1;
        v->topsdirty = 1;
    }
}

// The stream ends: later deltas start a new message. Its tail, if it
// showed one, goes after a moment, leaving it folded.
static void endstream(View *v)
{
    if (v->stream>=0 && v->msgs[v->stream].peek) {
        ViewMsg *m = &v->msgs[v->stream];
        if (!holdfold(v, m)) {
            unhold(m);
            m->peek     = 0;
            m->measured = 0;
            m->ver++;
            v->topsdirty = 1;
        }
    }
    v->stream = -1;
}

// What the agent is called over its messages.
static Str agentname(View *v)
{
    return v->persona.len ? v->persona : Str("Agent");
}

static b32 briefkeeps(ViewMsg *);

// Whether a chat, messages only, leaves a row out: an agent's message
// until it is whole, when it would be sent, and one with no words, and
// the work between messages, without a line for it.
static b32 chathides(ViewMsg *m)
{
    if (m->role != VIEW_ASSISTANT) {
        return !briefkeeps(m);
    }
    return (m->prov && (m->faded || !m->whole)) || !trim(m->text).len;
}

// Whether a message takes no space and draws nothing.
static b32 msghidden(View *v, ViewMsg *m)
{
    return m->cuts>0 ||
           (m->role==VIEW_THINK && v->thinking==THINK_HIDE && !v->showthink) ||
           (v->brief && v->chat && chathides(m)) ||
           (v->brief && !v->chat && m->briefto && m->run<=0) ||
           (v->brief && m->run>0 && m->run<=v->msgs.len && !v->msgs[m->run-1].runopen);
}

// Whether the agent is writing a message that a chat holds back until it
// is whole, so that dots show in its place: not at once (briefto), as a
// short one that a call follows is soon whole.
static b32 viewtyping(View *v)
{
    if (!v->chat || !v->brief || !v->busy || v->stream<0) {
        return 0;
    }
    ViewMsg *m = &v->msgs[v->stream];
    return m->role==VIEW_ASSISTANT && !m->briefto && trim(m->text).len;
}

// Messages only (the session's toggle, #142): what shows is the
// conversation, the user's messages and the agent's answers, and each
// turn's work between them, as claude.ai shows it, is a run drawn as one
// line that opens in place: its tool calls, reasoning, the agent's
// messages along the way, notes, compactions, asks once answered, and
// plans turned down. A question, a plan accepted or answered in words, an
// ask still waiting, a turn's error, marks and rewinds show. An agent's
// message that begins to stream waits BRIEF_HOLD before it shows, as
// most that a call follows are short, and would flash as an answer.
// A chat ([role] kind) has no runs: its work leaves no trace, and every
// message of the agent's shows, those along the way too (chathides).

// Whether a row that is no message of the conversation shows anyway.
static b32 briefkeeps(ViewMsg *m)
{
    switch (m->role) {
    case VIEW_TOOL:
    case VIEW_THINK:
        return 0;
    case VIEW_ASK: {
        // A plan shows once accepted, or turned down in the user's own
        // words; one turned down without them was a step in the work
        ViewTool *t = m->tool;
        if (startswith(t->kind, "plan")) {
            return t->answer!=VASK_DENIED || (t->by=="user" && t->note.len);
        }
        return t->answer==VASK_PENDING || t->qs.len || t->kind=="question";
    }
    case VIEW_COMPACT:
        return 0;  // a note in its run's line (runsummary)
    case VIEW_NOTE:
        // How a turn ended, when not by itself, with Continue below it
        return m->label=="Error" || m->label=="Turn ended" || m->label=="Side chat";
    }
    return 1;
}

// Whether a call only tidies up after a report, once the agent was nudged
// about that: its todo list, files read for it, a job stopped.
static b32 brieftidies(Str name)
{
    i32 tool = toolfind(name);
    return tooltidies(tool) || tool==TOOL_JOBKILL;
}

// Find the runs anew (msg.run): an agent's message is a turn's answer,
// shown, when no more work follows it before the user's next message (a
// call or more reasoning after it makes it one along the way, and while
// it streams it is the answer so far). Nor does what follows a nudge
// about its todo list or its jobs count, if it only tidies up, though the
// agent may add a last word: the report before the nudge is an answer
// still. Rows rewound away belong to none and part none.
static void briefruns(View *v)
{
    if (v->chat) {
        for (iz i = 0; i < v->msgs.len; i++) {
            v->msgs[i].run = 0;
        }
        return;
    }
    b32 after = 0;  // work follows, before the user's next message
    b32 more  = 0;  //   and some of it does more than tidy up
    for (iz i = v->msgs.len-1; i >= 0; i--) {
        ViewMsg *m = &v->msgs[i];
        if (m->cuts > 0) {
            m->run = -2;
            continue;
        }
        switch (m->role) {
        case VIEW_USER:
            m->run = -1;
            after  = 0;
            more   = 0;
            break;
        case VIEW_ASSISTANT:
            m->run = after ? 1 : -1;
            after  = 1;
            break;
        case VIEW_TOOL:
            more = more || !brieftidies(m->tool->name);
            [[fallthrough]];
        case VIEW_THINK:
        case VIEW_ASK:
            m->run = briefkeeps(m) ? -1 : 1;
            after  = 1;
            break;
        default:
            m->run = briefkeeps(m) ? -1 : 1;
            after  = after && !(m->reminds && !more);
        }
    }
    i32 cur = 0;
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->run == -2) {
            m->run = 0;
        } else if (m->run == 1) {
            cur    = cur ? cur : (i32)i + 1;
            m->run = cur;
        } else {
            m->run = cur = 0;
        }
    }
}

// Whether message i begins a run, which draws its line above it.
static b32 runhead(View *v, iz i)
{
    return v->brief && v->msgs[i].run==i+1;
}

// How far in a row is laid out: a run's rows, opened, nest inside its
// rail (ui.cpp drawrunrails).
static f32 msgindent(View *v, ViewMsg *m)
{
    return v->brief && m->run>0 ? v->runind : 0;
}

// Before what shows changes: a row laid out while hidden, as one
// between two that show is, was laid out empty, and is to be again.
static void unlayhidden(View *v)
{
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m  = &v->msgs[i];
        m->measured = m->measured && !msghidden(v, m);
    }
}

// Messages only, or everything, for the session: the place stays.
// Returns whether anything changed.
static b32 viewbrief(View *v, b32 on)
{
    if (v->brief == on) {
        return 0;
    }
    unlayhidden(v);
    v->brief     = on;
    v->topsdirty = 1;
    v->foldkeep  = 1;
    return 1;
}

// Open or close the run that message i begins.
static void togglerun(View *v, i32 i)
{
    unlayhidden(v);
    v->msgs[i].runopen ^= 1;
    v->topsdirty = 1;
    v->foldkeep  = 1;
}

static void printsecs(Buf *, i64);

// A run's line: what its work came to, in counts, the files it edited,
// how long it took, and while it is the work going on, what runs now.
static Str runsummary(Arena *a, View *v, i32 head)
{
    i32  calls = 0, failed = 0, says = 0, thinks = 0, compacts = 0;
    i64  beg = 0, end = 0;
    Str  names[3] = {};
    i32  nnames = 0, more = 0;
    Str  now = {};
    iz   i = head;
    for (; i<v->msgs.len && (v->msgs[i].run==head+1 || v->msgs[i].cuts); i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->cuts) {
            continue;
        }
        i64 t0 = m->ts, t1 = m->ts;
        switch (m->role) {
        case VIEW_TOOL: {
            ViewTool *t = m->tool;
            calls++;
            failed += t->status==VTOOL_ERROR || t->status==VTOOL_TIMEOUT;
            t0 = t->start;
            t1 = t->ended ? t->start + t->ms : t->start;
            if (!t->ended && t->status!=VTOOL_BACKGROUND) {
                now = t->summary.len ? concat(a, concat(a, t->name, ": "), utf8head(t->summary, 60))
                                     : t->name;
            }
            if ((t->name=="edit" || t->name=="write") && t->status==VTOOL_OK &&
                    t->file.path.len) {
                Str p = t->file.path;
                iz  k = p.len;
                for (; k>0 && p[k-1]!='/' && p[k-1]!='\\'; k--) {}
                Str base = cuthead(p, k);
                b32 seen = 0;
                for (i32 n = 0; n < nnames; n++) {
                    seen |= names[n] == base;
                }
                if (!seen && nnames<countof(names)) {
                    names[nnames++] = base;
                } else if (!seen) {
                    more++;  // perhaps one already counted: a guess
                }
            }
        } break;
        case VIEW_THINK:
            thinks++;
            t0 = m->ts0;
            t1 = m->ts1;
            now = m->prov ? Str("thinking\xe2\x80\xa6") : now;
            break;
        case VIEW_ASSISTANT:
            says++;
            now = m->prov ? Str("writing\xe2\x80\xa6") : now;
            break;
        case VIEW_COMPACT:
            compacts++;
            break;
        }
        beg = t0 && (!beg || t0<beg) ? t0 : beg;
        end = t1>end ? t1 : end;
    }
    b32 live = v->busy && i==v->msgs.len;  // the work going on
    Buf b(a, 256);
    if (calls) {
        print(&b, (i64)calls);
        print(&b, calls==1 ? Str(" tool call") : Str(" tool calls"));
        if (failed) {
            print(&b, ", ");
            print(&b, (i64)failed);
            print(&b, " failed");
        }
    }
    if (says) {
        print(&b, b.len ? Str(", ") : Str(""));
        print(&b, (i64)says);
        print(&b, says==1 ? Str(" message") : Str(" messages"));
    }
    if (!calls && !says && thinks) {
        print(&b, "Reasoning");
    }
    if (compacts) {
        // What follows works from a summary, so it is told even folded
        print(&b, b.len ? Str(" \xc2\xb7 compacted") : Str("Compacted"));
        if (compacts > 1) {
            print(&b, " \xc3\x97");
            print(&b, (i64)compacts);
        }
    } else if (!b.len) {
        print(&b, "Notes");
    }
    if (nnames) {
        print(&b, " \xc2\xb7 edited ");
        for (i32 n = 0; n < nnames; n++) {
            print(&b, n ? Str(", ") : Str(""));
            print(&b, names[n]);
        }
        if (more) {
            print(&b, " +");
            print(&b, (i64)more);
        }
    }
    if (live && now.len) {
        print(&b, " \xc2\xb7 now ");
        print(&b, now);
    } else if (!live && beg && end-beg>=1000) {
        print(&b, " \xc2\xb7 ");
        printsecs(&b, (end - beg + 500)/1000);
    }
    return finish(&b);
}

// Whether a tool row folds by its kind and outcome (tools = auto): reads,
// writes, searches (grep and glob, which say on their line how many they
// found), todo lists and the web tools fold; once it ends, a failure
// opens, the start of a background job folds, as the Jobs panel has it,
// and so does a shell command's output past 24 lines.
static b32 toolauto(ViewMsg *m)
{
    ViewTool *t = m->tool;
    if (t->ended) {
        if (t->status != VTOOL_OK) {
            return 0;
        } else if (t->job) {
            return 1;
        } else if (t->name=="shell" || t->direct) {
            i64 cmdnl = t->cmd.len ? countnl(t->cmd)+1 : 0;
            return m->nl-cmdnl > 24;
        }
    }
    return t->name=="read" || t->name=="write" || t->name=="todo_write" ||
           t->name=="grep" || t->name=="glob" || t->name=="read_session" ||
           t->name=="web_search" || t->name=="web_fetch" || t->name=="read_terminal";
}

// Whether a tool row's output is a command's, which the session's Shell
// output toggle folds: a shell command's, a command tool's, and the
// searches', grep's matches and glob's files as they would print.
static b32 toolshellish(ViewTool *t)
{
    return t->name=="shell" || t->direct || t->name=="grep" || t->name=="glob";
}

// How many a search's result lists, from its text as search.cpp writes
// it: its lines (grep's matching lines, glob's files) before its tags,
// and not its notes, one line each in brackets; or none, as it says.
// Whether there were more: a note that it listed only some, cut the
// list or stopped. Returns -1 for a text that is not a search's listing.
struct SearchCount {
    i64 n;
    b32 more;
};

static SearchCount searchcount(Str text)
{
    SearchCount r = {};
    if (startswith(text, "No lines match ") || startswith(text, "No files match")) {
        return r;  // "No files matching" too, the newest only
    }
    for (Str rest = text; rest.len;) {
        Cut c    = cut(rest, '\n');
        Str line = c.head;
        rest = c.tail;
        if (startswith(line, "Tags for edit:")) {
            break;
        } else if (startswith(line, "[") && endswith(line, "]") && find(line, " ")>=0) {
            r.more |= startswith(line, "[the first ") || startswith(line, "[the newest ") ||
                      startswith(line, "[so many files") ||
                      startswith(line, "[the search was stopped");
        } else if (line.len) {
            r.n++;
        }
    }
    r.n = r.n || r.more ? r.n : -1;  // nothing listed, nothing said
    return r;
}

// Whether a tool row folds: as the user chose, else as the session's
// toggle or [ui] tools says. Arguments still arriving have no body yet,
// and a skill's instructions, pages the agent reads, stay folded but
// for a failure, as does an opened MCP server's list of tools.
static b32 toolfolded(View *v, ViewMsg *m)
{
    ViewTool *t = m->tool;
    if (m->chosen) {
        return m->collapsed;
    } else if (t->status == VTOOL_STREAMING) {
        return 1;
    } else if ((t->name=="skill" || t->name=="open_mcp_server") &&
               !(t->ended && t->status!=VTOOL_OK)) {
        return 1;
    } else if (v->foldshell && toolshellish(t)) {
        return 1;
    } else if (v->showtools) {
        return 0;
    }
    switch (v->toolmode) {
    case TOOLS_FOLD: return 1;
    case TOOLS_OPEN: return 0;
    case TOOLS_TAIL: return toolcmd(t) && !t->ended ? 1 : toolauto(m);
    }
    return toolauto(m);
}

// Whether a tool row shows its tail: a command's while it runs, as the
// user chose, else under tools = tail but for the session's toggles.
static b32 toolpeek(View *v, ViewMsg *m)
{
    if (!msglive(v, m)) {
        return 0;
    } else if (m->chosen) {
        return m->peek;
    }
    return v->toolmode==TOOLS_TAIL && !v->foldshell && !v->showtools;
}

// Fold a tool row as toolfolded says, its tail showing as toolpeek says.
// With hold, as the call ends, a fold that takes away what shows, its
// output or its tail, waits a moment (holdfold). Returns whether that
// changed it.
static b32 foldtool(View *v, ViewMsg *m, b32 hold)
{
    b32 c = toolfolded(v, m);
    b32 p = c && toolpeek(v, m);
    if (hold && c && !p && (!m->collapsed || m->peek) && holdfold(v, m)) {
        return 1;
    } else if (c==m->collapsed && p==m->peek && !m->holdto) {
        return 0;
    }
    unhold(m);
    m->collapsed = c;
    m->peek      = p;
    m->measured  = 0;
    m->ver++;
    v->topsdirty = 1;
    return 1;
}

// A copy in the text arena, which provisional messages must know about.
static Str viewclone(View *v, Str s)
{
    v->provmixed |= v->prov >= 0;
    Str r = clone(&v->text, s);
    if (!r.data) r.data = (u8 *)"";
    return r;
}

static i32 addmsg(View *v, i32 role, Str text)
{
    ViewMsg m = {};
    m.role = role;
    m.turn = v->turn;
    m.text = viewclone(v, text);
    m.nl   = countnl(text);
    m.md   = role == VIEW_ASSISTANT;
    if (role == VIEW_THINK) {
        m.chars     = countchars(text);
        m.words     = countwords(text, &m.inword);
        m.collapsed = thinkfolded(v);
    }
    v->msgs = push(&v->meta, v->msgs, m);
    v->topsdirty = 1;
    if (v->prov<0 || v->stream<0) {
        v->provmixed |= v->prov >= 0;
        endstream(v);  // later deltas start a new message after it
        return (i32)v->msgs.len - 1;
    }

    // While a stream is live it goes ahead of the provisional run, where
    // it stays once the response is committed, so the stream goes on in
    // its blocks rather than splitting around it. (After a failed
    // attempt, faded, it follows.) Its text lies past the run's, which is
    // then not reclaimed (provmixed).
    for (iz k = v->msgs.len-1; k > v->prov; k--) {
        v->msgs[k] = v->msgs[k-1];
    }
    v->msgs[v->prov] = m;
    Pos *ps[] = {&v->sel.anchor, &v->sel.anchor1, &v->sel.focus};
    for (iz k = 0; v->sel.active && k < countof(ps); k++) {
        ps[k]->msg += ps[k]->msg >= v->prov;
    }
    v->provmixed = 1;
    v->stream   += v->stream >= 0;
    return v->prov++;
}

// A chunk of a lines view, a file's: text is a slice of v->body, not a
// copy, ending at a line's end with its '\n' kept (but for the file's
// last line), and its first line is numbered line0.
static i32 addlines(View *v, Str text, i32 line0)
{
    assert(text.data>=v->body.data && text.data+text.len<=v->body.data+v->body.len);
    ViewMsg m = {};
    m.role   = VIEW_NOTE;
    m.text   = text;
    m.nl     = countnl(text);
    m.lines  = 1;
    m.line0  = line0;
    m.estper = -1;
    v->msgs = push(&v->meta, v->msgs, m);
    v->topsdirty = 1;
    return (i32)v->msgs.len - 1;
}

// A change to the session, as a line of the transcript that the agent
// does not see: what changed (label) and to what (text).
static i32 addmark(View *v, i64 seq, Str label, Str text)
{
    i32 i = addmsg(v, VIEW_MARK, text);
    v->msgs[i].seq       = seq;
    v->msgs[i].label     = label;
    v->msgs[i].collapsed = 1;  // the header alone
    return i;
}

// Replace a message's text.
static void settext(View *v, ViewMsg *m, Str text, b32 md)
{
    m->text = viewclone(v, text);
    m->nl   = countnl(text);
    m->md   = md;
    m->ver++;
    v->topsdirty = 1;
}

// A switch's mark, of the model, the shell or the mode, in place of the
// last message if that is a mark of the same switch: the agent hears of
// switches with what comes next, the user's message or a tool's result,
// so of the last of a run of them alone.
static i32 switchmark(View *v, i64 seq, Str label, Str text)
{
    iz       n    = v->msgs.len;
    ViewMsg *m    = n ? &v->msgs[n-1] : 0;
    Str      mode = " mode";
    b32      same = m && m->role==VIEW_MARK && (m->label==label ||
                    (endswith(m->label, mode) && endswith(label, mode)));
    if (!same || v->prov>=0) {
        return addmark(v, seq, label, text);
    }
    m->seq   = seq;
    m->label = label;
    m->from  = {};
    settext(v, m, text, 0);
    return (i32)n - 1;
}

// The sandbox and network picked in the Permissions pane, as a record has
// them, marked where the user picked them.
static void viewpicks(View *v, i64 seq, Json *j, b32 mark)
{
    Json *p = jsonget(j, "picked");
    if (p->type != JSON_OBJECT) {
        return;
    }
    Str box = jsonstr(jsonget(p, "sandbox"));
    Str net = jsonstr(jsonget(p, "network"));
    if (mark && box!=v->boxpick) {
        switchmark(v, seq, "Sandbox", box.len ? box : Str("as configured"));
    }
    if (mark && net!=v->netpick) {
        switchmark(v, seq, "Sandbox network", net.len ? net : Str("as configured"));
    }
    v->boxpick = clone(&v->aux, box);
    v->netpick = clone(&v->aux, net);
}

// Begin a provisional message, the first of a run if none is open.
static i32 addprov(View *v, i32 role)
{
    if (v->prov < 0) {
        v->prov      = (i32)v->msgs.len;
        v->provtext  = v->text.beg;
        v->provmixed = 0;
    }
    ViewMsg m = {};
    m.role    = role;
    m.turn    = v->turn;
    m.attempt = v->attempt;
    m.prov    = 1;
    m.md      = role == VIEW_ASSISTANT;
    m.collapsed = role==VIEW_THINK && thinkfolded(v);
    m.peek      = role==VIEW_THINK && thinkpeek(v);  // the stream it begins
    v->msgs = push(&v->meta, v->msgs, m);
    v->topsdirty = 1;
    return (i32)v->msgs.len - 1;
}

// Append to the provisional message for this kind of delta, starting
// one if needed. Its text is the text arena's last allocation, so this
// extends it in place. Reasoning keeps when it arrived (ts, epoch ms).
static void viewdelta(View *v, i32 role, Str text, i64 ts)
{
    if (v->stream<0 || v->streamkind!=role) {
        wholestream(v);
        endstream(v);
        v->stream     = addprov(v, role);
        v->streamkind = role;
        if (role==VIEW_ASSISTANT && ts) {
            // Messages only: a call that follows soon makes it a step
            // along the way, in the turn's run, never drawn as an answer
            ViewMsg *m  = &v->msgs[v->stream];
            m->briefto  = ts + BRIEF_HOLD;
            v->holdnext = v->holdnext && v->holdnext<m->briefto ? v->holdnext : m->briefto;
        }
    }
    ViewMsg *m = &v->msgs[v->stream];
    m->text = concat(&v->text, m->text, text);
    m->nl  += countnl(text);
    if (role == VIEW_THINK) {
        m->chars += countchars(text);
        m->words += countwords(text, &m->inword);
        m->ts0    = m->ts0 ? m->ts0 : ts;
        m->ts1    = ts;
    } else {
        // Until its record commits, which may be long after, while a
        // call's arguments stream: when its text last grew
        m->ts = ts;
    }
    m->ver++;
    v->deltas++;
    v->deltabytes += text.len;
    v->topsdirty   = 1;
}

// Arguments of a call streaming in: a provisional tool row per block.
static void viewargs(View *v, i32 block, Str id, Str name, Str text)
{
    ViewTool *t = 0;
    for (iz i = v->prov<0 ? v->msgs.len : v->prov; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->prov && m->role==VIEW_TOOL && m->tool->block==block) {
            t = m->tool;
        }
    }
    if (!t) {
        i32 i = addprov(v, VIEW_TOOL);
        t = alloc<ViewTool>(&v->aux);
        t->block  = block;
        t->status = VTOOL_STREAMING;
        v->msgs[i].tool      = t;
        v->msgs[i].collapsed = toolfolded(v, &v->msgs[i]);
        wholestream(v);
        endstream(v);  // text after it is a new message
    }
    if (id.len)   t->call = clone(&v->aux, id);
    if (name.len) t->name = clone(&v->aux, name);
    t->args = concat(&v->aux, t->args, text);
    v->deltas++;
    v->deltabytes += text.len;
}

// Drop the provisional messages, which a committed record replaces.
// Their text is reclaimed unless other messages came in between. A
// selection's positions in messages that stay move with them. Those in
// provisional messages stay put for the commit to come, whose messages
// take their places, unless other messages came between: then nothing
// will, and the selection goes. Either way a position may now lie past
// the end, so callers clamp the selection once done (clampsel).
static void dropprov(View *v)
{
    if (v->prov >= 0) {
        Sel *s     = &v->sel;
        Pos *ps[]  = {&s->anchor, &s->anchor1, &s->focus};
        b32  mixed = 0;
        b32  inprov = 0;
        for (iz i = v->prov; i < v->msgs.len; i++) {
            mixed |= !v->msgs[i].prov;
            for (iz k = 0; k < countof(ps); k++) {
                inprov |= v->msgs[i].prov && ps[k]->msg==i;
            }
        }
        if (s->active && mixed && inprov) {
            *s = {};
        }
        iz n = v->prov;
        for (iz i = v->prov; i < v->msgs.len; i++) {
            if (v->msgs[i].prov) {
                continue;
            }
            for (iz k = 0; s->active && k < countof(ps); k++) {
                ps[k]->msg = ps[k]->msg==i ? (i32)n : ps[k]->msg;
            }
            v->movedat   = v->movedat==i+1 ? (i32)n+1 : v->movedat;
            v->contmsg   = v->contmsg==i+1 ? (i32)n+1 : v->contmsg;
            v->msgs[n++] = v->msgs[i];
        }
        v->msgs.len = n;
        if (!v->provmixed) {
            v->text.beg = v->provtext;
        }
        v->prov      = -1;
        v->topsdirty = 1;
    }
    v->stream = -1;  // dropped with the rest, its tail too
}

// A failed attempt's provisional messages stay faded until the next one
// begins.
static void fadeprov(View *v)
{
    for (iz i = v->prov<0 ? v->msgs.len : v->prov; i < v->msgs.len; i++) {
        v->msgs[i].faded |= v->msgs[i].prov;
    }
    endstream(v);
}

// The provisional reasoning, in order, whose state the messages that
// replace it take over (takethink).
static Slice<ViewMsg> provthinks(View *v, Arena *a)
{
    Slice<ViewMsg> r = {};
    for (iz i = v->prov<0 ? v->msgs.len : v->prov; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->prov && !m->faded && m->role==VIEW_THINK) {
            r = push(a, r, *m);
        }
    }
    return r;
}

// The nth reasoning of a response takes over its provisional one's
// times, whether the user opened or closed it, and a fold of its tail
// still waiting.
static void takethink(View *v, ViewMsg *m, Slice<ViewMsg> was, iz n)
{
    if (n >= was.len) {
        return;
    }
    ViewMsg *w = &was[n];
    if (w->ts0) {
        m->ts0 = w->ts0;
        m->ts1 = w->ts1;
    }
    if (w->chosen) {
        m->chosen    = 1;
        m->collapsed = w->collapsed;
        m->peek      = w->peek && msglive(v, m);
    }
    if (w->holdto && !msglive(v, m)) {
        m->collapsed = 1;
        m->peek      = 1;
        m->holdto    = w->holdto;
        m->holdh     = w->holdh;
    }
}

// The provisional tool rows the user opened or closed, whose state the
// committed rows of the same calls take over.
static Slice<ViewMsg> provchosen(View *v, Arena *a)
{
    Slice<ViewMsg> r = {};
    for (iz i = v->prov<0 ? v->msgs.len : v->prov; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->prov && m->chosen && m->role==VIEW_TOOL && m->tool->call.len) {
            r = push(a, r, *m);
        }
    }
    return r;
}

// Fold or open all reasoning as the setting and the session's toggle
// say, but what the user opened or closed, and hide it or show it.
static void rethink(View *v)
{
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->role == VIEW_THINK) {
            unhold(m);
            m->collapsed = m->chosen ? m->collapsed : thinkfolded(v);
            m->peek      = (m->chosen ? m->peek : thinkpeek(v)) && msglive(v, m);
            m->measured  = 0;
            m->ver++;
        }
    }
    v->topsdirty = 1;
    v->foldkeep  = 1;
}

// Show reasoning as [ui] thinking says (THINK_*), all of it at once but
// what the user opened or closed. Returns whether anything changed.
static b32 viewthink(View *v, i32 mode)
{
    if (v->thinking == mode) {
        return 0;
    }
    v->thinking = mode;
    rethink(v);
    return 1;
}

// The session's toggle: all reasoning open, hidden or not, or else as
// the setting says. Returns whether anything changed.
static b32 viewshowthink(View *v, b32 on)
{
    if (v->showthink == on) {
        return 0;
    }
    v->showthink = on;
    rethink(v);
    return 1;
}

// Fold or open every tool row the user did not choose, as the setting
// and the session's toggle now say.
static void retool(View *v)
{
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->role != VIEW_TOOL) {
            continue;
        }
        if (foldtool(v, m, 0)) {
            v->foldkeep = 1;
        }
    }
}

// Fold tool rows as [ui] tools says (TOOLS_*), all at once but what the
// user opened or closed. Returns whether anything changed.
static b32 viewtools(View *v, i32 mode)
{
    if (v->toolmode == mode) {
        return 0;
    }
    v->toolmode = mode;
    retool(v);
    return 1;
}

// The session's toggle: every tool row open, or else as the setting
// says. Returns whether anything changed.
static b32 viewshowtools(View *v, b32 on)
{
    if (v->showtools == on) {
        return 0;
    }
    v->showtools = on;
    retool(v);
    return 1;
}

// The session's toggle: every shell and grep row folded, or else as the setting
// and the tools toggle say. Returns whether anything changed.
static b32 viewfoldshell(View *v, b32 on)
{
    if (v->foldshell == on) {
        return 0;
    }
    v->foldshell = on;
    retool(v);
    return 1;
}

// Keep a selection inside the messages that exist.
static void clampsel(View *v)
{
    Sel *s = &v->sel;
    if (!s->active) {
        return;
    }
    i32 n = (i32)v->msgs.len;
    Pos *ps[] = {&s->anchor, &s->anchor1, &s->focus};
    for (iz i = 0; i < countof(ps); i++) {
        Pos *p = ps[i];
        if (p->msg >= n) {
            if (!n) {
                s->active = 0;
                return;
            }
            p->msg = n - 1;
            p->off = (i32)v->msgs[n-1].text.len;
        }
        if (p->off > v->msgs[p->msg].text.len) {
            p->off = (i32)v->msgs[p->msg].text.len;
        }
    }
}


// Tool rows

static i32 vtoolstatus(Str s)
{
    for (i32 i = 0; i < VTOOL_COUNT; i++) {
        if (vtoolnames[i] == s) {
            return i;
        }
    }
    return VTOOL_UNKNOWN;
}

// One line of at most VIEW_SUMMARY bytes, cut on a UTF-8 boundary, with
// an ellipsis when cut or when more lines follow.
static Str oneline(Arena *a, Str s)
{
    s = trim(s);
    Cut c    = cut(s, '\n');
    Str r    = trimright(c.head);
    b32 more = c.ok;
    if (r.len > VIEW_SUMMARY) {
        iz n = VIEW_SUMMARY;
        for (; n>0 && (r[n]&0xc0)==0x80; n--) {}
        r    = takehead(r, n);
        more = 1;
    }
    return more ? concat(a, clone(a, r), "\xe2\x80\xa6") : clone(a, r);
}

// What a call is about, from its arguments: the command or the path, a
// path inside the working directory relative to it.
// The memories of an index: each line linking NAME.md, its words after
// the link. Lines the user wrote otherwise are not memories.
static Slice<ViewMem> viewmems(Arena *a, Str index)
{
    Slice<ViewMem> r = {};
    for (Str rest = index; rest.len;) {
        Cut c = cut(rest, '\n');
        rest = c.tail;
        Str line = trim(c.head);
        iz  beg  = find(line, "[");
        iz  mid  = find(line, "](");
        if (beg<0 || mid<beg) {
            continue;
        }
        Str link = cuthead(line, mid+2);
        iz  end  = find(link, ".md)");
        if (end < 0) {
            continue;
        }
        ViewMem m = {};
        m.name = clone(a, takehead(link, end));
        Str desc = trim(cuthead(link, end+4));
        if (startswith(desc, "\xe2\x80\x94") || startswith(desc, "-") || startswith(desc, ":")) {
            desc = trim(cuthead(desc, startswith(desc, "\xe2") ? 3 : 1));
        }
        m.desc = clone(a, desc);
        r = push(a, r, m);
    }
    return r;
}

// A command tool's call (argv, from its tool.start) is what it runs.
static Str toolsummary(Arena *perm, Arena scratch, Str name, Str args, Str cwd,
                       Slice<Str> argv = {})
{
    if (argv.len) {
        return oneline(perm, cmdshowline(&scratch, argv));
    }
    Json *j     = jsonparse(&scratch, args).root;
    Str   cmd   = jsonstr(jsonget(j, "command"));
    Str   p     = jsonstr(jsonget(j, "path"));
    Str   desc  = jsonstr(jsonget(j, "description"));
    Json *patch = jsonget(j, "patch");
    Str   shell = jsonstr(jsonget(j, "shell"));
    if (name=="shell" && cmd.data && shell.len) {
        // A call that named a shell of [tools] shells says which
        return concat(perm, concat(&scratch, "in ", shell), concat(&scratch, ": ", oneline(&scratch, cmd)));
    } else if (name=="shell" && cmd.data) {
        return oneline(perm, cmd);
    } else if (name=="todo_write" && jsonget(j, "todos")->type==JSON_MISSING) {
        // Changes to the list: "done write it; start test it; add 2",
        // a rename by its new text
        Buf b(&scratch, 256);
        static Str const keys[] = {"done", "start", "add", "remove", "rename"};
        for (i32 k = 0; k < countof(keys); k++) {
            Json *v = jsonget(j, keys[k]);
            if (v->type==JSON_STRING && v->str.len && (v->str[0]=='[' || v->str[0]=='{')) {
                v = jsonparse(&scratch, v->str).root;
            }
            b32 rename = k == countof(keys)-1;
            i64 n = 0;
            Str one = v->type==JSON_STRING ? v->str :
                      v->type==JSON_OBJECT ? jsonstr(jsonget(v, rename ? Str("to") : Str("content"))) :
                      Str{};
            for (Json *e = v->type==JSON_ARRAY ? v->child : 0; e; e = e->next, n++) {
                one = e->type==JSON_STRING ? e->str :
                      e->type==JSON_ARRAY && e->child && e->child->next ? jsonstr(e->child->next) :
                      jsonstr(jsonget(e, rename ? Str("to") : Str("content")));
            }
            n = v->type==JSON_STRING || v->type==JSON_OBJECT ? 1 : n;
            if (!n) {
                continue;
            }
            print(&b, b.len ? Str("; ") : Str{});
            print(&b, keys[k]);
            putbyte(&b, ' ');
            if (n == 1) {
                print(&b, oneline(&scratch, one));
            } else {
                print(&b, n);
                print(&b, " items");
            }
        }
        return clone(perm, finish(&b));
    } else if (name == "todo_write") {
        // The list may come as a string holding JSON
        Json *t = jsonget(j, "todos");
        if (t->type == JSON_STRING) {
            t = jsonparse(&scratch, t->str).root;
        }
        i64 n = 0, done = 0, active = 0;
        for (Json *e = t->child; e; e = e->next, n++) {
            Str st = jsonstr(jsonget(e, "status"));
            done   += st == "done";
            active += st == "in_progress";
        }
        Buf b(perm, 64);
        print(&b, n);
        print(&b, n==1 ? Str(" item, ") : Str(" items, "));
        print(&b, done);
        print(&b, " done");
        if (active) {
            print(&b, ", ");
            print(&b, active);
            print(&b, " in progress");
        }
        return finish(&b);
    } else if (name == "ask_user") {
        // "2 questions: Database, Features", which may come as a string
        Json *q = jsonget(j, "questions");
        if (q->type == JSON_STRING) {
            q = jsonparse(&scratch, q->str).root;
        }
        q = q->type==JSON_OBJECT ? j : q;
        Buf b(&scratch, 256);
        i64 n = 0;
        for (Json *e = q->type==JSON_ARRAY ? q->child : 0; e; e = e->next, n++) {}
        print(&b, n);
        print(&b, n==1 ? Str(" question") : Str(" questions"));
        Str sep = ": ";
        for (Json *e = q->type==JSON_ARRAY ? q->child : 0; e; e = e->next) {
            Str h = jsonstr(jsonget(e, "header"));
            if (h.len) {
                print(&b, sep);
                print(&b, h);
                sep = ", ";
            }
        }
        return oneline(perm, finish(&b));
    } else if (name=="task" && desc.len) {
        return oneline(perm, desc);
    } else if (name == "skill") {
        // With what it was given, as the built-in skill's topics
        Str skill = jsonstr(jsonget(j, "name"));
        Str given = trim(jsonstr(jsonget(j, "args")));
        if (skill.len && given.len) {
            skill = concat(&scratch, concat(&scratch, skill, ": "), given);
        }
        return oneline(perm, skill.len ? skill : args);
    } else if (name == "open_mcp_server") {
        Str server = jsonstr(jsonget(j, "server"));
        return oneline(perm, server.len ? concat(&scratch, "Open MCP server ", server) : args);
    } else if (name == "send_message") {
        // The target as given, until the result names its title
        Str to = jsonstr(jsonget(j, "to"));
        return oneline(perm, concat(&scratch, "Message \xe2\x86\x92 ", to));
    } else if (name == "read_session") {
        // Which, and what of it: "A, around 516", "\"stack\" in A"
        Str  sess   = jsonstr(jsonget(j, "session"));
        Str  query  = jsonstr(jsonget(j, "query"));
        i64  around = jsonint(jsonget(j, "around"), 0);
        i64  from   = jsonint(jsonget(j, "from"), 0);
        i64  to     = jsonint(jsonget(j, "to"), 0);
        Buf  b(&scratch, 256 + sess.len + query.len);
        print(&b, "Read ");
        if (query.len) {
            print(&b, "\"");
            print(&b, query);
            print(&b, "\" in ");
        }
        print(&b, sess.len ? sess : Str("this session"));
        if (around > 0) {
            print(&b, ", around ");
            print(&b, around);
        } else if (from>0 || to>0) {
            print(&b, ", ");
            if (from > 0) print(&b, from);
            print(&b, "\xe2\x80\x93");  // en dash
            if (to > 0) print(&b, to);
        }
        return oneline(perm, finish(&b));
    } else if (name == "memory") {
        Str act = jsonstr(jsonget(j, "action"));
        Str mem = jsonstr(jsonget(j, "name"));
        return oneline(perm, concat(&scratch, act=="forget" ? Str("Forget ") : Str("Save "), mem));
    } else if (name == "web_search") {
        Str q = jsonstr(jsonget(j, "query"));
        return oneline(perm, concat(&scratch, concat(&scratch, "\"", q), "\""));
    } else if (name == "web_fetch") {
        Str url = jsonstr(jsonget(j, "url"));
        return oneline(perm, url.len ? url : args);
    } else if (name == "read_terminal") {
        // "Terminal 7", else the one used last
        i64 tab = jsonint(jsonget(j, "tab"), 0);
        Buf b(perm, 32);
        print(&b, tab>0 ? Str("Terminal ") : Str("Terminals"));
        if (tab > 0) {
            print(&b, tab);
        }
        return finish(&b);
    } else if (name=="edit" && patch->type==JSON_STRING) {
        // The files the patch names, as it names them
        Slice<Str> paths = patchpaths(&scratch, patch->str);
        Buf        b(&scratch, 256);
        for (iz i = 0; i < paths.len; i++) {
            print(&b, i ? Str(", ") : Str(""));
            print(&b, paths[i]);
        }
        return oneline(perm, paths.len ? finish(&b) : Str("patch"));
    } else if (p.data) {
        return oneline(perm, belowdir(cwd, p));
    }
    return oneline(perm, args);
}

// The longest run of backticks in s, so a fence can be longer.
static iz backticks(Str s)
{
    iz best = 0, run = 0;
    for (iz i = 0; i < s.len; i++) {
        run  = s[i]=='`' ? run+1 : 0;
        best = run>best ? run : best;
    }
    return best;
}

static void difflines(Buf *b, u8 sign, Str s)
{
    if (!s.len) {
        return;
    }
    if (s[s.len-1] == '\n') {
        s = cuttail(s, 1);
    }
    for (Str rest = s;;) {
        Cut c = cut(rest, '\n');
        putbyte(b, sign);
        print(b, c.head);
        putbyte(b, '\n');
        if (!c.ok) break;
        rest = c.tail;
    }
}

static i64 linecount(Str s)
{
    if (!s.len) return 0;
    return countnl(s) + (s[s.len-1] != '\n');
}

// The number in result just after mark, as in "line 12." or "line 12
// (...)": the digits only. Not ok if mark is missing.
static Int numafter(Str result, Str mark)
{
    iz at = find(result, mark);
    if (at < 0) {
        return {};
    }
    iz b = at + mark.len;
    iz e = b;
    for (; e<result.len && result[e]>='0' && result[e]<='9'; e++) {}
    return parseint(span(result.data+b, result.data+e));
}

// A finished edit or write as a fenced unified diff (markdown), from its
// arguments and what its result says; null if not one. A replace_all
// edit shows its first place, and how many more there were. Its
// temporaries are left in the arena too.
static Str tooldiff(Arena *a, Str name, Str args, Str result)
{
    Json *j     = jsonparse(a, args).root;
    Str   path  = jsonstr(jsonget(j, "path"));
    Json *patch = jsonget(j, "patch");
    Json *edits = jsonget(j, "edits");
    Buf   d(a, 1<<12);
    if (name=="edit" && patch->type==JSON_STRING) {
        // An apply_patch envelope (edit_format patch): its file headers
        // as a unified diff's, its hunks as they are
        for (Str rest = patch->str; rest.len;) {
            Cut c  = cut(rest, '\n');
            Str l  = c.head.len && c.head[c.head.len-1]=='\r' ? cuttail(c.head, 1) : c.head;
            Str hd = trim(l);
            rest = c.tail;
            if (hd=="*** Begin Patch" || hd=="*** End Patch" || hd=="*** End of File") {
                continue;
            } else if (startswith(hd, "*** Update File:")) {
                Str p = trim(cuthead(hd, 16));
                print(&d, "--- ");
                print(&d, p);
                print(&d, "\n+++ ");
                print(&d, p);
            } else if (startswith(hd, "*** Add File:")) {
                print(&d, "--- /dev/null\n+++ ");
                print(&d, trim(cuthead(hd, 13)));
            } else if (startswith(hd, "*** Delete File:")) {
                print(&d, "--- ");
                print(&d, trim(cuthead(hd, 16)));
                print(&d, "\n+++ /dev/null");
            } else if (startswith(hd, "*** Move to:")) {
                print(&d, "rename to ");
                print(&d, trim(cuthead(hd, 12)));
            } else {
                print(&d, l);
            }
            putbyte(&d, '\n');
        }
    } else if (name=="edit" && edits->type==JSON_ARRAY) {
        // Line edits (edit_format hashline): what each puts where
        print(&d, "--- ");
        print(&d, path);
        print(&d, "\n+++ ");
        print(&d, path);
        putbyte(&d, '\n');
        for (Json *e = edits->child; e; e = e->next) {
            Str op   = jsonstr(jsonget(e, "op"));
            i64 line = jsonint(jsonget(e, "line"), 0);
            i64 end  = jsonint(jsonget(e, "end"), line);
            print(&d, "@@ ");
            print(&d, op);
            print(&d, op=="insert" ? Str(" after line ") : Str(" lines "));
            print(&d, line);
            if (op!="insert" && end!=line) {
                putbyte(&d, '-');
                print(&d, end);
            }
            print(&d, " @@\n");
            difflines(&d, '+', jsonstr(jsonget(e, "text")));
        }
    } else if (name == "edit") {
        Str olds  = jsonstr(jsonget(j, "old_string"));
        Str news  = jsonstr(jsonget(j, "new_string"));
        Int line  = numafter(result, "line ");
        Int count = numafter(result, ": replaced ");
        i64 n     = line.ok ? line.val : 1;
        print(&d, "--- ");
        print(&d, path);
        print(&d, "\n+++ ");
        print(&d, path);
        print(&d, "\n@@ -");
        print(&d, n);
        putbyte(&d, ',');
        print(&d, linecount(olds));
        print(&d, " +");
        print(&d, n);
        putbyte(&d, ',');
        print(&d, linecount(news));
        print(&d, " @@\n");
        difflines(&d, '-', olds);
        difflines(&d, '+', news);
        if (count.ok && count.val>1) {
            // replace_all made the same change elsewhere too
            i64 more = count.val - 1;
            print(&d, "\\ the same change in ");
            print(&d, more);
            print(&d, more==1 ? Str(" more place\n") : Str(" more places\n"));
        }
    } else if (name == "write") {
        Str content = jsonstr(jsonget(j, "content"));
        i64 lines   = linecount(content);
        b32 more    = content.len > VIEW_DIFFMAX;
        if (more) {
            iz n = VIEW_DIFFMAX;
            for (; n>0 && content[n-1]!='\n'; n--) {}
            content = takehead(content, n);
        }
        print(&d, "--- /dev/null\n+++ ");
        print(&d, path);
        print(&d, "\n@@ -0,0 +1,");
        print(&d, lines);
        print(&d, " @@\n");
        difflines(&d, '+', content);
        if (more) {
            print(&d, "\\ ");
            print(&d, lines - linecount(content));
            print(&d, " more lines\n");
        }
    } else {
        return {};
    }
    Str diff  = finish(&d);
    iz  ticks = backticks(diff) + 1;
    ticks = ticks<3 ? 3 : ticks;
    Buf b(a, diff.len + 2*ticks + 8);
    for (iz i = 0; i < ticks; i++) putbyte(&b, '`');
    print(&b, "diff\n");
    print(&b, diff);
    for (iz i = 0; i < ticks; i++) putbyte(&b, '`');
    putbyte(&b, '\n');
    return finish(&b);
}

// An integer argument as tools.cpp's argint takes one, a number or a
// string of one, else dflt.
static i64 toolint(Json *v, i64 dflt)
{
    if (v->type == JSON_STRING) {
        Int n = parseint(trim(v->str));
        return n.ok ? n.val : dflt;
    }
    return jsonint(v, dflt);
}

// Lines line0 through line0+n-1 of a FileRef (one if n is less), if
// line0 is a line at all. Checked before any sum, since a model may
// give any number.
static void toollines(FileRef *r, i64 line0, i64 n)
{
    if (line0>=1 && line0<=FREF_MAXLINE) {
        n = n<1 ? 1 : n>FREF_MAXLINE ? (i64)FREF_MAXLINE : n;
        i64 line1 = line0 + n - 1;
        r->line0 = (i32)line0;
        r->line1 = (i32)(line1>FREF_MAXLINE ? (i64)FREF_MAXLINE : line1);
    }
}

// The file a call of a file tool is about, as its arguments name it
// (relative or not), parsed as the engine repairs them, and the lines
// it read or changed. Result is what it said (null unless it worked):
// it gives an edit of old_string its line, and shows a read was of a
// folder, which names no file. A read is of offset through
// offset+limit-1, at most READ_LINES as read reads (no line without an
// offset); a line edit (hashline) is where its topmost edit's new text
// went, which the others don't move; a write has no line; a patch names
// its one file, where it ends up, unless that is deleted, and several
// files name none. A command tool's call, given its tool.start's paths
// and cwd, is about the first path it writes, else the first it reads
// other than the cwd itself, a folder. Its path and temporaries are in
// the arena; kind is FREF_BAD for no file.
static FileRef toolfileref(Arena *a, Str name, Str args, Str result,
                           Json *paths = 0, Str cwd = {})
{
    FileRef r = {};
    r.kind = FREF_BAD;
    if (paths && paths->type==JSON_ARRAY) {
        Str read = {};
        for (Json *e = paths->child; e && !r.path.len; e = e->next) {
            Str p   = jsonstr(jsonget(e, "path"));
            Str use = jsonstr(jsonget(e, "use"));
            if (use == "write") {
                r.path = p;
            } else if (!read.len && p.len && p!=cwd) {
                read = p;
            }
        }
        r.path = r.path.len ? r.path : read;
        r.kind = r.path.len ? FREF_PATH : FREF_BAD;
        return r;
    } else if (name!="read" && name!="write" && name!="edit") {
        return r;
    }
    Json *j     = repairargs(a, args).root;
    Json *patch = jsonget(j, "patch");
    patch = patch->type==JSON_STRING ? patch : jsonget(j, "input");
    patch = patch->type==JSON_STRING ? patch : jsonget(j, "patchText");
    Json *edits = jsonget(j, "edits");
    if (edits->type == JSON_STRING) {
        edits = jsonparse(a, trim(edits->str)).root;
    }
    r.path = jsonstr(jsonget(j, "path"));
    if (name=="edit" && patch->type==JSON_STRING) {
        // An apply_patch envelope, which the engine takes over any path,
        // as the row's summary and diff do
        Patch p = parsepatch(a, patch->str);
        if (p.err.data || p.files.len!=1 || p.files[0].op==PATCH_DELETE) {
            return r;
        }
        r.path = p.files[0].to.len ? p.files[0].to : p.files[0].path;
    } else if (name == "read") {
        // A folder lists its entries (listdir)
        if (startswith(result, "Directory ") && find(result, " entries):\n")>=0) {
            return r;
        }
        i64 offset = toolint(jsonget(j, "offset"), 0);
        i64 limit  = toolint(jsonget(j, "limit"), 0);
        toollines(&r, offset, limit>READ_LINES ? READ_LINES : limit);
    } else if (name=="edit" && (edits->type==JSON_ARRAY || edits->type==JSON_OBJECT)) {
        // Line edits: the topmost, an insert after line L counting as
        // between L and L+1, as hashop names their ops
        Json *top  = 0;
        i64   line = 0;
        i64   best = 0;
        i32   op   = -1;
        for (Json *e = edits->type==JSON_OBJECT ? edits : edits->child; e;
                 e = edits->type==JSON_OBJECT ? 0 : e->next) {
            i64 at  = toolint(jsonget(e, "line"), -1);
            i32 eop = hashop(jsonstr(jsonget(e, "op")));
            if (eop<0 || at<0 || at>FREF_MAXLINE) {
                continue;
            }
            i64 key = 2*at + (eop==HASH_INSERT);
            if (!top || key<best) {
                top  = e;
                line = at;
                best = key;
                op   = eop;
            }
        }
        if (top) {
            Str text = jsonstr(jsonget(top, "text"));
            text = text.data ? text : jsonstr(jsonget(top, "content"));
            toollines(&r, op==HASH_INSERT ? line+1 : line,
                      op==HASH_DELETE ? 1 : linecount(text));
        }
    } else if (name == "edit") {
        // "replaced 1 match at line N", or "..., the first at line N"
        iz  at   = find(result, ": replaced ");
        Int line = at<0 ? Int{} : numafter(cuthead(result, at), "at line ");
        if (line.ok) {
            Str news = jsonstr(jsonget(j, "new_string"));
            toollines(&r, line.val, linecount(news));
        }
    }
    r.kind = r.path.len ? FREF_PATH : FREF_BAD;
    return r;
}

// The row of a call, most recent first; -1 if none.
static b32 taskfoot(ViewMsg *);

static i32 findcall(View *v, Str call)
{
    for (iz i = v->msgs.len-1; i >= 0; i--) {
        ViewMsg *m = &v->msgs[i];
        if (m->role==VIEW_TOOL && !m->prov && m->tool->call==call) {
            return (i32)i;
        }
    }
    return -1;
}

// A question ask's questions, as the engine normalized them, or none
// if they are not as it writes them: then the ask shows its detail.
static Slice<ViewQuestion> viewquestions(Arena *a, Json *qs)
{
    Slice<ViewQuestion> r = {};
    if (qs->type!=JSON_ARRAY || qs->len<1 || qs->len>4) {
        return {};
    }
    for (Json *e = qs->child; e; e = e->next) {
        ViewQuestion q = {};
        q.text   = clone(a, jsonstr(jsonget(e, "question")));
        q.header = clone(a, jsonstr(jsonget(e, "header")));
        q.multi  = jsonflag(jsonget(e, "multi_select"), 0);
        Json *os = jsonget(e, "options");
        if (!q.text.len || !q.header.len || os->type!=JSON_ARRAY ||
                os->len<2 || os->len>4) {
            return {};
        }
        for (Json *o = os->child; o; o = o->next) {
            ViewOption opt = {};
            opt.label = clone(a, jsonstr(jsonget(o, "label")));
            opt.desc  = clone(a, jsonstr(jsonget(o, "description")));
            opt.rec   = jsonflag(jsonget(o, "recommended"), 0);
            if (!opt.label.len) {
                return {};
            }
            q.opts = push(a, q.opts, opt);
        }
        r = push(a, r, q);
    }
    return r;
}

// An answer record's answers, onto the questions they answer.
static void viewanswers(Arena *a, ViewTool *t, Json *answers)
{
    iz i = 0;
    for (Json *e = answers->child; e && i<t->qs.len; e = e->next, i++) {
        ViewQuestion *q = &t->qs[i];
        q->picked = {};
        for (Json *k = jsonget(e, "pick")->child; k; k = k->next) {
            i64 at = jsonint(k, -1);
            if (at>=0 && at<q->opts.len) {
                q->picked = push(a, q->picked, (i32)at);
            }
        }
        q->own = clone(a, jsonstr(jsonget(e, "text")));
    }
}

// A question ask's text once it is over: each question, and the answer
// to it, if any; a skip's note follows them.
static Str questionsummary(Arena *a, ViewTool *t)
{
    iz cap = 64 + t->note.len;
    for (iz i = 0; i < t->qs.len; i++) {
        ViewQuestion *q = &t->qs[i];
        cap += 16 + q->header.len + q->text.len + q->own.len;
        for (iz k = 0; k < q->opts.len; k++) {
            cap += 4 + q->opts[k].label.len;
        }
    }
    Buf b(a, cap);
    b32 allowed = t->answer == VASK_ALLOWED;
    for (iz i = 0; i < t->qs.len; i++) {
        ViewQuestion *q = &t->qs[i];
        if (i) {
            print(&b, "\n");
        }
        print(&b, q->header);
        print(&b, ": ");
        print(&b, q->text);
        if (!allowed) {
            continue;
        }
        print(&b, "\n  \xe2\x86\x92 ");
        Str sep = "";
        for (iz k = 0; k < q->picked.len; k++) {
            print(&b, sep);
            print(&b, q->opts[q->picked[k]].label);
            sep = ", ";
        }
        if (q->own.len) {
            print(&b, sep);
            print(&b, "\xe2\x80\x9c");
            print(&b, q->own);
            print(&b, "\xe2\x80\x9d");
        } else if (!q->picked.len) {
            print(&b, "(no answer)");
        }
    }
    if (t->note.len && t->by=="user") {
        print(&b, allowed ? Str("\n\nNote: ") : Str("\n\nInstead: "));
        print(&b, t->note);
    }
    return finish(&b);
}

// A permission ask's text: what it would do, and the nearest path for
// one outside the workspace; once the user answers with a note, the
// note, which the agent reads with the outcome (#121). Other answerers'
// notes are reasons, which the ask's line says.
static Str asktext(Arena *a, ViewTool *t)
{
    b32 note = t->note.len && t->by=="user";
    Buf b(a, 64 + t->detail.len + t->hint.len + (note ? t->note.len : 0));
    print(&b, t->detail);
    if (t->hint.len) {
        print(&b, "\nNearest path inside the workspace: ");
        print(&b, t->hint);
    }
    if (note) {
        print(&b, t->detail.len||t->hint.len ? Str("\n\n") : Str(""));
        print(&b, t->answer==VASK_ALLOWED ? Str("Note: ") : Str("Instead: "));
        print(&b, t->note);
    }
    return finish(&b);
}

static i32 findask(View *v, Str req)
{
    for (iz i = v->msgs.len-1; i >= 0; i--) {
        ViewMsg *m = &v->msgs[i];
        if (m->role==VIEW_ASK && m->tool->req==req) {
            return (i32)i;
        }
    }
    return -1;
}

static ViewJob *findjob(View *v, i64 n)
{
    for (iz i = v->jobs.len-1; i >= 0; i--) {
        if (v->jobs[i].n == n) {
            return &v->jobs[i];
        }
    }
    return 0;
}

// A job's output's end, in a buffer of its own kept for the updates.
static void tailput(View *v, u8 **buf, iz *len, iz *cap, Str tail)
{
    if (tail.len > *cap) {
        *cap = tail.len>4096 ? tail.len : 4096;
        *buf = allocbytes(&v->aux, *cap);
    }
    copybytes(*buf, tail.data, tail.len);
    *len = tail.len;
}

static void jobtailput(View *v, ViewJob *jb, Str tail)
{
    tailput(v, &jb->tail, &jb->taillen, &jb->tailcap, tail);
}

// The held output in place of the shown, the buffers traded.
static void jobshow(ViewJob *jb)
{
    if (jb->hasheld) {
        u8 *buf = jb->tail;
        iz  cap = jb->tailcap;
        jb->tail    = jb->held;
        jb->taillen = jb->heldlen;
        jb->tailcap = jb->heldcap;
        jb->bytes   = jb->heldbytes;
        jb->held    = buf;
        jb->heldcap = cap;
        jb->hasheld = 0;
    }
}

// Show the output held back since the last call (holdjobs): a GUI draws
// it a few times a second at most, and frames between show the same.
static void viewjobsshow(View *v)
{
    for (iz i = 0; i < v->jobs.len; i++) {
        jobshow(&v->jobs[i]);
    }
}

// A job's latest output, shown or held.
static Str jobnewest(ViewJob *jb)
{
    return jb->hasheld ? Str{jb->held, jb->heldlen} : Str{jb->tail, jb->taillen};
}

static i32 vjobstatus(Str s)
{
    for (i32 i = 0; i < VJOB_COUNT; i++) {
        if (vjobnames[i] == s) {
            return i;
        }
    }
    return VJOB_UNKNOWN;
}

// A path as the user thinks of it: relative to the working directory
// when inside it.
static Str showpath(View *v, Str p)
{
    return belowdir(v->cwd, p);
}

// The folder message i's relative paths are from: where the session
// worked when it was written. A fork into another folder worked, before
// its "moved" notice, in the folder it moved from (moved_from); lacking
// the notice, through the turn it was cut after.
static Str msgcwd(View *v, i32 i)
{
    ViewTool *t = i>=0 && i<v->msgs.len ? v->msgs[i].tool : 0;
    if (t && t->display.len && v->msgs[i].role==VIEW_TOOL) {
        return t->displaydir;  // a plugin's display: its own directory,
    }                          // empty (no images, links) once imported
    b32 before = 0;
    if (!v->movedfrom.len || i<0 || i>=v->msgs.len) {
        before = 0;
    } else if (v->movedat) {
        before = i < v->movedat-1;
    } else {
        before = v->msgs[i].turn <= v->forkturn;
    }
    return before ? v->movedfrom : v->cwd;
}

// Where view v's images are (ImgWhere): on host, its paths Windows'
// (win) or not, relative ones from base, else (null) from each
// message's folder (msgcwd); with on 0, or a base past VIEW_IMGBASE,
// nowhere, their alt text shown. Its owner keeps it current, each
// frame. A change lays out every message again.
static void viewimages(View *v, b32 on, u64 host, b32 win, Str base)
{
    on = on && base.len<=VIEW_IMGBASE;
    i32 n   = !on ? 0 : base.data ? (i32)base.len : -1;
    Str was = {v->imgbase, v->imgbaselen>0 ? v->imgbaselen : 0};
    if (v->imgson==on && (!on || (v->imghost==host && v->imgwin==win &&
            v->imgbaselen==n && was==base))) {
        return;
    }
    v->imgson     = on;
    v->imghost    = on ? host : 0;
    v->imgwin     = on && win;
    v->imgbaselen = n;
    if (n > 0) {
        __builtin_memcpy(v->imgbase, base.data, (uz)n);
    }
    for (iz i = 0; i < v->msgs.len; i++) {
        v->msgs[i].layoutw = -1;
    }
}

// Where message i's images are, for its layout, else null for nowhere.
static ImgWhere *msgimages(View *v, i32 i, ImgWhere *w)
{
    if (!v->imgson) {
        return 0;
    }
    w->host = v->imghost;
    w->win  = v->imgwin;
    w->base = v->imgbaselen<0 ? msgcwd(v, i) : Str{v->imgbase, v->imgbaselen};
    // Phones get those of these alone (reclinks)
    i32 role = v->msgs[i].role;
    b32 has  = role==VIEW_USER || role==VIEW_ASSISTANT || role==VIEW_NOTE || role==VIEW_ASK ||
               role==VIEW_COMPACT;
    w->seq   = has && !v->msgs[i].prov ? v->msgs[i].seq : 0;
    // No folder, or none on its host, as a container's /work on Windows
    return w->base.len && pathroot(w->base, w->win)>0 ? w : 0;
}

// The measure message i is laid out with: where its images are (in at),
// and for its charts, its view, its index, and whether it streams.
static Measure msgmeasure(View *v, i32 i, Measure *ms, ImgWhere *at)
{
    Measure mm = *ms;
    mm.at        = msgimages(v, i, at);
    mm.chartctx  = v;
    mm.chartmsg  = i;
    mm.streaming = v->msgs[i].prov;
    return mm;
}

// A chart block's key among a view's shown as source: its message, its
// code (DocBlock.codekey), so that a changed spec is a chart again, and
// which block of that code it is in the message (codenth), which the
// blocks after it don't change as the message streams.
static u64 chartsrckey(i32 msg, DocBlock *b)
{
    Hash64 h = {b->codekey};
    hashword(&h, (u64)(u32)msg);
    hashword(&h, (u64)(u32)b->codenth);
    return hashfinal(&h) | 1;
}

static b32 chartsrcon(View *v, i32 msg, DocBlock *b)
{
    u64 key = chartsrckey(msg, b);
    for (i32 i = 0; i < VIEW_CHARTSRC; i++) {
        if (v->chartsrc[i].key == key) {
            return 1;
        }
    }
    return 0;
}

static void chartsrcrelayout(View *v, i32 msg)
{
    if (msg>=0 && msg<v->msgs.len) {
        v->msgs[msg].layoutw = -1;
    }
}

// Show a chart block as its source (on) or as the chart: its message
// laid out again. It takes a free slot, else the oldest's, whose chart
// is drawn again.
static void chartsrcset(View *v, i32 msg, DocBlock *b, b32 on)
{
    u64 key = chartsrckey(msg, b);
    i32 pick = 0;
    for (i32 i = 0; i < VIEW_CHARTSRC; i++) {
        ChartSrc *c = v->chartsrc + i;
        if (c->key == key) {
            *c = {};
        }
        ChartSrc *p = v->chartsrc + pick;
        if (p->key && (!c->key || c->seq<p->seq)) {
            pick = i;
        }
    }
    if (on) {
        ChartSrc *c = v->chartsrc + pick;
        if (c->key) {
            chartsrcrelayout(v, c->msg);
        }
        *c = {key, msg, ++v->nchartsrc};
    }
    chartsrcrelayout(v, msg);
}

// A markdown code span holding s, whatever backticks it has.
static void codespan(Buf *b, Str s)
{
    iz ticks = backticks(s) + 1;
    b32 pad  = ticks > 1;
    for (iz i = 0; i < ticks; i++) putbyte(b, '`');
    if (pad) putbyte(b, ' ');
    for (iz i = 0; i < s.len; i++) {
        putbyte(b, s[i]=='\n' ? ' ' : s[i]);
    }
    if (pad) putbyte(b, ' ');
    for (iz i = 0; i < ticks; i++) putbyte(b, '`');
}

// The card of a cut (its record's seq) in force, or -1.
static i32 cutcard(View *v, i64 seq)
{
    for (i32 k = (i32)v->msgs.len-1; k >= 0; k--) {
        ViewMsg *m = &v->msgs[k];
        if (m->role==VIEW_REWIND && m->card->kind=="cut" && m->card->cut==seq) {
            return k;
        }
    }
    return -1;
}

// Whether a record, by seq, is hidden by a cut in force.
static b32 viewincut(View *v, i64 seq)
{
    for (iz k = 0; k < v->cuts.len; k++) {
        if (seq>=v->cuts[k].from && seq<v->cuts[k].seq) {
            return 1;
        }
    }
    return 0;
}

// The todo list to show: the latest no cut hides.
static void todoshow(View *v)
{
    v->todos = {};
    for (iz k = v->todolog.len-1; k >= 0; k--) {
        if (!viewincut(v, v->todolog[k].seq)) {
            v->todos = v->todolog[k].items;
            break;
        }
    }
}

// The plugins' tools the session offers now, as its info has them: its
// prefix's, and those that joined since but for what a cut hides.
static Str viewplugtools(Arena *a, View *v)
{
    Buf b(a, 256);
    print(&b, v->plugtools);
    for (iz k = 0; k < v->plugadds.len; k++) {
        if (!viewincut(v, v->plugadds[k].seq)) {
            print(&b, b.len ? Str(", ") : Str(""));
            print(&b, v->plugadds[k].names);
        }
    }
    return finish(&b);
}

// Whether a card is of the cut that its undo (uncut) may take back now:
// the latest in force, with no turn begun after it.
static b32 cutundoable(View *v, ViewCard *c)
{
    ViewCut *last = v->cuts.len ? &v->cuts[v->cuts.len-1] : 0;
    return c->kind=="cut" && last && last->seq==c->cut && c->cut>v->turnseq;
}

// A rewind's files, one line each, as a card lists them, counted on c.
static void rewoundlines(Buf *b, View *v, Json *files, ViewCard *c)
{
    for (Json *f = files->child; f; f = f->next) {
        Str res = jsonstr(jsonget(f, "result"));
        print(b, "- ");
        codespan(b, showpath(v, jsonstr(jsonget(f, "path"))));
        print(b, res=="restored"  ? Str(": put back as it was") :
                 res=="removed"   ? Str(": removed, as it did not exist then") :
                 res=="unchanged" ? Str(": already as it was") :
                 res=="conflict"  ? Str(": **conflict**, left as it is: something "
                                        "else changed it after the harness did") :
                 res=="partial"   ? Str(": put back **in part**, to before the later "
                                        "changes: something else changed it in "
                                        "between, so the earlier ones stay") :
                 Str(": **failed**, could not be put back"));
        putbyte(b, '\n');
        c->conflicts += res=="conflict" || res=="partial";
        c->count++;
    }
}

// The snapshots a rewind would put back, newest first, one per file:
// those after a call's start (to a call), or from a turn on (else),
// that no rewind undid yet. Each path's oldest snapshot in range says
// whether the file is restored or removed.
static Slice<ViewSnap> rewindset(View *v, Arena *a, Str call, i32 turn)
{
    i64 seq0 = -1;
    if (call.len) {
        i32 i = findcall(v, call);
        if (i < 0) {
            return {};
        }
        seq0 = v->msgs[i].tool->startseq;
    }
    Slice<ViewSnap> r = {};
    for (iz i = v->snaps.len-1; i >= 0; i--) {
        ViewSnap *s = &v->snaps[i];
        if (s->undone || (call.len ? s->seq<=seq0 : s->turn<turn)) {
            continue;
        }
        b32 dup = 0;
        for (iz k = 0; k < r.len; k++) {
            if (r[k].path == s->path) {
                r[k] = *s;  // an older change of the same file decides
                dup  = 1;
            }
        }
        if (!dup) {
            r = push(a, r, *s);
        }
    }
    return r;
}

// The turn a fork at a message is cut after (fork's turn), or -1 if
// none: the turn before the one a prompt began (before), else the
// message's own. Both are the engine's numbers, from its turn records'
// n, so that turns it began by itself (via job or compact) count too.
// Turns a cut took out of the conversation are passed over.
static i64 viewforkat(View *v, ViewMsg *m, b32 *before)
{
    *before = m->role==VIEW_USER && m->startsturn>0;
    if (!*before) {
        return m->turn>0 ? m->turn : -1;
    }
    i64 turn = m->startsturn - 1;
    for (b32 moved = 1; moved;) {
        moved = 0;
        for (iz k = 0; k < v->cuts.len; k++) {
            if (turn>=v->cuts[k].turn && turn<=v->cuts[k].last) {
                turn  = v->cuts[k].turn - 1;
                moved = 1;
            }
        }
    }
    return turn;
}

// Whether a rewind from a turn on would change any file.
static b32 turnrewinds(View *v, i32 turn)
{
    for (iz i = v->snaps.len-1; i >= 0; i--) {
        if (!v->snaps[i].undone && v->snaps[i].turn>=turn) {
            return 1;
        }
    }
    return 0;
}

// The snapshot of the file a tool row changed, or null.
static ViewSnap *rowsnap(View *v, ViewTool *t)
{
    if (!t || t->snap<=0 || t->snap>v->snaps.len) {
        return 0;
    }
    return &v->snaps[t->snap-1];
}

// A row's text: a shell call's command, then its output.
static Str withcmd(Arena *a, ViewTool *t, Str out)
{
    if (!t->cmd.len) {
        return out;
    }
    Buf b(a, t->cmd.len + 1 + out.len);
    print(&b, t->cmd);
    putbyte(&b, '\n');
    print(&b, out);
    return finish(&b);
}

// A committed call's row.
static i32 addcall(View *v, Arena scratch, Str id, Str name, Str args)
{
    i32       i = addmsg(v, VIEW_TOOL, "");
    ViewTool *t = alloc<ViewTool>(&v->aux);
    t->call    = clone(&v->aux, id);
    t->name    = clone(&v->aux, name);
    t->args    = clone(&v->aux, args);
    t->summary = toolsummary(&v->aux, scratch, name, args, v->cwd);
    t->file    = toolfileref(&scratch, name, args, {});
    t->status  = VTOOL_CALLED;
    t->file.path = clone(&v->aux, t->file.path);
    if (name == "shell") {
        Json *j = jsonparse(&scratch, args).root;
        t->cmd = clone(&v->aux, jsonstr(jsonget(j, "command")));
    }
    v->msgs[i].tool      = t;
    if (t->cmd.len) {
        settext(v, &v->msgs[i], withcmd(&scratch, t, {}), 0);
    }
    foldtool(v, &v->msgs[i], 0);
    return i;
}

// The host a task call's subagent runs on, once known.
static void taskhost(View *v, ViewTool *t, Str host)
{
    if (host.len && !t->host.len) {
        t->host = clone(&v->aux, host);
        v->hostcalls++;
    }
}

// The body of a finished call: a diff for edits and writes that worked,
// otherwise the result the agent read. Where the whole output is, which
// the agent's text names in a last line, the row's Output action has.
static void toolbody(View *v, Arena scratch, ViewMsg *m, Str text)
{
    ViewTool *t = m->tool;
    if (t->status == VTOOL_OK) {
        Str diff = tooldiff(&scratch, t->name, t->args, text);
        if (diff.data) {
            settext(v, m, diff, 1);
            return;
        }
    }
    if (t->name=="task" && t->status==VTOOL_OK && !t->spill.len) {
        settext(v, m, text, 1);
        return;
    } else if (t->display.len) {
        settext(v, m, t->display, 1);  // the row's Output has text
        return;
    }
    settext(v, m, withcmd(&scratch, t, text), 0);
}

// Seconds as "45 s", "4 min 5 s" or "1 h 2 min", leaving out a unit
// that is zero.
static void printsecs(Buf *b, i64 secs)
{
    i64 h = secs/3600, m = secs/60%60, s = secs%60;
    if (h) {
        print(b, h);
        print(b, " h");
    }
    if (m) {
        print(b, h ? Str(" ") : Str(""));
        print(b, m);
        print(b, " min");
    }
    if (s || (!h && !m)) {
        print(b, h||m ? Str(" ") : Str(""));
        print(b, s);
        print(b, " s");
    }
}

static void print2(Buf *b, i64 n)
{
    putbyte(b, (u8)('0' + n/10));
    putbyte(b, (u8)('0' + n%10));
}

// The date of a day counted from 1970-01-01, proleptic Gregorian
// (Howard Hinnant's days_from_civil, inverted).
static void civildate(i64 days, i64 *year, i32 *month, i32 *day)
{
    days += 719468;
    i64 era = (days>=0 ? days : days-146096) / 146097;
    i64 doe = days - era*146097;
    i64 yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    i64 doy = doe - (365*yoe + yoe/4 - yoe/100);
    i64 mp  = (5*doy + 2) / 153;
    *day   = (i32)(doy - (153*mp + 2)/5 + 1);
    *month = (i32)(mp<10 ? mp+3 : mp-9);
    *year  = yoe + era*400 + (*month<=2);
}

static i64 floordiv(i64 a, i64 b)
{
    return a/b - (a%b && (a<0)!=(b<0));
}

// An epoch time in milliseconds as a clock shows it, local by off, the
// zone's offset east in seconds then: "14:05:32", with the date if not
// today's, "Oct 30 14:05:32", and the year if not this year's, "Oct 30
// 2025 14:05:32", where now and nowoff say what today is.
static void printclock(Buf *b, i64 ms, i64 off, i64 now, i64 nowoff)
{
    static char const months[][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    i64 t = floordiv(ms, 1000) + off;
    i64 d = floordiv(t, 86400);
    i64 n = floordiv(floordiv(now, 1000) + nowoff, 86400);
    if (d != n) {
        i64 y, ny;
        i32 m, md, nm, nd;
        civildate(d, &y, &m, &md);
        civildate(n, &ny, &nm, &nd);
        print(b, Str(months[m-1]));
        putbyte(b, ' ');
        print(b, (i64)md);
        if (y != ny) {
            putbyte(b, ' ');
            print(b, y);
        }
        putbyte(b, ' ');
    }
    i64 s = t - d*86400;
    print2(b, s/3600);
    putbyte(b, ':');
    print2(b, s/60%60);
    putbyte(b, ':');
    print2(b, s%60);
}


// Records

// The context gauge's numbers a record has. Returns whether any changed.
static b32 viewgauge(View *v, Json *j)
{
    Json *ctx = jsonget(j, "ctx");
    Json *at  = jsonget(j, "compact_at");
    Json *tok = jsonget(j, "tokens");
    i64   was[] = {v->ctx, v->compactat, v->tokens};
    v->ctx       = ctx->type==JSON_NUMBER ? jsonint(ctx, 0) : v->ctx;
    v->compactat = at->type==JSON_NUMBER  ? jsonint(at, 0)  : v->compactat;
    v->tokens    = tok->type==JSON_NUMBER ? jsonint(tok, 0) : v->tokens;
    return was[0]!=v->ctx || was[1]!=v->compactat || was[2]!=v->tokens;
}

static i32 livestate(Str s)
{
    for (i32 i = 0; i < LIVE_COUNT; i++) {
        if (livenames[i] == s) {
            return i;
        }
    }
    return LIVE_IDLE;
}

// The step's tool calls, merged, into the work: a call's span ends at
// its record, and calls that overlap (subagents at once) count once.
static void workflush(View *v)
{
    ViewSpan *sp = v->spans;
    i32       n  = v->nspans;
    for (i32 i = 1; i < n; i++) {  // by start, a few at most
        for (i32 k = i; k>0 && sp[k].beg<sp[k-1].beg; k--) {
            ViewSpan t = sp[k];
            sp[k]   = sp[k-1];
            sp[k-1] = t;
        }
    }
    for (i32 pass = 0; pass < 2; pass++) {
        i64 sum = 0, beg = 0, end = 0;
        b32 any = 0;
        for (i32 i = 0; i < n; i++) {
            if (pass && !sp[i].task) {
                continue;
            }
            if (any && sp[i].beg<=end) {
                end = sp[i].end>end ? sp[i].end : end;
                continue;
            }
            sum += any ? end-beg : 0;
            beg  = sp[i].beg;
            end  = sp[i].end;
            any  = 1;
        }
        sum += any ? end-beg : 0;
        if (pass) {
            v->work.tasks += sum;
        } else {
            v->work.tools += sum;
            v->turnwork   += sum;
        }
    }
    v->nspans = 0;
}

static void workspan(View *v, i64 end, i64 ms, b32 task)
{
    if (ms <= 0) {
        return;
    }
    if (v->nspans == countof(v->spans)) {
        workflush(v);
    }
    v->spans[v->nspans++] = {end - ms, end, task};
}

// A request that answered, from its assistant record.
static void workrequest(View *v, Json *j)
{
    workflush(v);
    i64   ms    = jsonint(jsonget(j, "ms"), 0);
    Json *first = jsonget(j, "first_ms");
    Json *u     = jsonget(j, "usage");
    i64   out   = jsonint(jsonget(u, "out"), 0);
    ms = ms<0 ? 0 : ms;
    v->work.model += ms;
    v->turnwork   += ms;
    v->work.requests++;
    if (first->type == JSON_NUMBER) {
        i64 f = jsonint(first, 0);
        f = f<0 ? 0 : f>ms ? ms : f;
        v->work.first += f;
        Str  fin = jsonstr(jsonget(j, "finish"));
        b32  cut = fin=="interrupted" || fin=="error" || fin=="cancelled" ||
                   fin=="paused";
        if (out>0 && !cut) {  // a cut one's count is a guess (attemptcost)
            v->work.genms  += ms - f;
            v->work.genout += out;
        }
    }
}

// A subagent's entry, by sid, made at its first report.
static ViewKid *viewkid(View *v, Str sid)
{
    for (iz i = 0; i < v->kids.len; i++) {
        if (v->kids[i].sid == sid) {
            return &v->kids[i];
        }
    }
    ViewKid k = {};
    k.sid   = clone(&v->aux, sid);
    v->kids = push(&v->aux, v->kids, k);
    return &v->kids[v->kids.len-1];
}

// A subagent's report, on its task's tool.end or a notice: its sid, its
// host, its call, and its spend if the report has one.
static void viewkidreport(View *v, Json *j)
{
    Str kid = jsonstr(jsonget(j, "child"));
    if (!kid.len) {
        return;
    }
    ViewKid *k    = viewkid(v, kid);
    Str      host = jsonstr(jsonget(j, "host"));
    Str      call = jsonstr(jsonget(j, "call"));
    Json    *usd  = jsonget(j, "child_microusd");
    k->host   = host.len ? clone(&v->aux, host) : k->host;
    k->call   = call.len ? clone(&v->aux, call) : k->call;
    k->copied = v->copying;
    if (usd->type == JSON_NUMBER) {
        k->usd      = jsonint(usd, 0);
        k->unpriced = jsonint(jsonget(j, "child_unpriced"), 0);
        k->reported = 1;
    }
}

// What any record says was spent: its usage, any record's that has one
// (a request's, a retry's, a compaction's, a title's, a search's), and a
// subagent's report on a task's tool.end or a notice.
static void viewspend(View *v, EvRec *r)
{
    Json *j = r->root;
    if (r->ev==EV_TURN && v->copying && v->forkedfrom.len && v->forkturn>0 &&
            jsonint(jsonget(j, "n"), 0)>v->forkturn) {
        v->copying = 0;  // a copy from before copy_of: its turns are past
    }
    Json *u = jsonget(j, "usage");
    if (u->type==JSON_OBJECT && r->ev!=EV_TASKREPORT) {
        v->work.in      += jsonint(jsonget(u, "in"), 0);
        v->work.out     += jsonint(jsonget(u, "out"), 0);
        v->work.cached  += jsonint(jsonget(u, "cached"), 0);
        v->work.written += jsonint(jsonget(u, "written"), 0);
        Json *usd = jsonget(u, "microusd");
        b32   has = usd->type == JSON_NUMBER;
        i64   c   = has ? jsonint(usd, 0) : 0;
        if (v->copying) {
            v->work.copyusd      += c;
            v->work.copyunpriced += !has;
        } else {
            v->work.usd      += c;
            v->work.unpriced += !has;
            v->work.priced   += has;
        }
    }
    if (r->ev==EV_NOTICE && jsonstr(jsonget(j, "kind"))=="task") {
        viewkidreport(v, j);
    }
    if (r->ev==EV_TITLE && jsonget(j, "copy_of")->type==JSON_STRING) {
        // The copy's end: what follows is this session's. A fork of a
        // fork has the earlier copy's marker too, before its own.
        Str of = jsonstr(jsonget(j, "copy_of"));
        if (of==v->forkedfrom || of==v->sideof || of==v->importedfrom) {
            v->copying = 0;
        }
    }
}

// A record's plugins' tools (plugin_tools) as the session's info has
// them: A B (PLUGIN), C (PLUGIN).
static Str plugtoolnames(Arena *a, Json *rows)
{
    Buf b(a, 256);
    Str plugin = {};
    for (Json *t = rows->child; t; t = t->next) {
        Str from = jsonstr(jsonget(t, "plugin"));
        if (b.len && from!=plugin) {
            print(&b, " (");
            print(&b, plugin);
            print(&b, "),");
        }
        if (b.len) putbyte(&b, ' ');
        print(&b, jsonstr(jsonget(t, "name")));
        plugin = from;
    }
    if (b.len) {
        print(&b, " (");
        print(&b, plugin);
        putbyte(&b, ')');
    }
    return finish(&b);
}

// A message's header, by its label, if any, and the phone it was sent
// from: "You (queued, from Galaxy S22)".
static Str fromphone(Arena *a, Str label, Str phone)
{
    b32 more = endswith(label, ")");
    Str r    = more ? cuttail(label, 1) : label.len ? label : Str("You");
    return concat(a, concat(a, concat(a, r, more ? Str(", from ") : Str(" (from ")), phone), ")");
}

// Apply one parsed record. Returns 1 if what the view shows changed.
static b32 viewrecord(View *v, Arena scratch, EvRec *r)
{
    if (!r->ok) {
        return 0;
    }
    if (r->seq) {
        if (r->seq <= v->lastseq) {
            return 0;  // applied already, before a resync
        } else if (r->seq!=v->lastseq+1 && !v->loose) {
            v->lost = 1;  // records were lost: the resync brings them
            return 0;
        }
        v->lastseq = r->seq;
    }
    v->evts = r->ts;
    viewspend(v, r);

    Json *j = r->root;
    switch (r->ev) {
    case EV_SESSION:
        v->cwd      = clone(&v->aux, jsonstr(jsonget(j, "cwd")));
        v->nofolder = jsonint(jsonget(j, "nofolder"), 0) == 1;
        v->model    = clone(&v->aux, jsonstr(jsonget(j, "model")));
        v->endpoint = clone(&v->aux, jsonstr(jsonget(j, "endpoint")));
        v->role     = clone(&v->aux, jsonstr(jsonget(j, "role")));
        v->persona  = clone(&v->aux, jsonstr(jsonget(j, "name")));
        if (chatrecord(j) && !v->chat) {
            // As a chat from the start, until the user asks for the rest
            v->chat      = 1;
            v->brief     = 1;
            v->topsdirty = 1;
        }
        v->parent   = clone(&v->aux, jsonstr(jsonget(j, "parent")));
        v->pcall    = clone(&v->aux, jsonstr(jsonget(j, "call")));
        v->remote   = jsonint(jsonget(j, "remote"), 0) == 1;
        v->depth    = (i32)jsonint(jsonget(j, "depth"), 0);
        v->roleprompt = clone(&v->aux, jsonstr(jsonget(j, "prompt")));
        v->scratch    = clone(&v->aux, jsonstr(jsonget(j, "scratch")));
        v->workdir    = clone(&v->aux, jsonstr(jsonget(j, "work")));
        v->forkedfrom = clone(&v->aux, jsonstr(jsonget(j, "forked_from")));
        v->forkturn   = jsonint(jsonget(j, "fork_turn"), 0);
        v->movedfrom  = clone(&v->aux, jsonstr(jsonget(j, "moved_from")));
        v->sideof     = clone(&v->aux, jsonstr(jsonget(j, "side_of")));
        v->importedfrom = clone(&v->aux, jsonstr(jsonget(j, "imported_from")));
        v->copying    = !v->movedfrom.len && (v->forkedfrom.len || v->sideof.len ||
                                              v->importedfrom.len);
        {
            Buf b(&scratch, 256);
            for (Json *t = jsonget(j, "tools")->child; t; t = t->next) {
                if (b.len) putbyte(&b, ' ');
                print(&b, jsonstr(t));
            }
            v->tools = clone(&v->aux, finish(&b));
        }
        v->readsess = jsonflag(jsonget(j, "read_session"), 0);
        if (v->state == LIVE_CLOSED) {
            v->state = LIVE_IDLE;
        }
        return 1;

    case EV_TITLE:
        v->title = clone(&v->aux, jsonstr(jsonget(j, "text")));
        if (jsonstr(jsonget(j, "by")) == "user") {
            addmark(v, r->seq, "Renamed", v->title);
        }
        return 1;

    case EV_MODEL: {
        // Switched for the rest of the session (model)
        v->model    = clone(&v->aux, jsonstr(jsonget(j, "model")));
        v->endpoint = clone(&v->aux, jsonstr(jsonget(j, "endpoint")));
        i32 i = switchmark(v, r->seq, "Model", v->model);
        v->msgs[i].from = v->endpoint;
    } return 1;

    case EV_GRANT:
    case EV_REVOKE:
    case EV_DENY:
        v->permrev++;  // nothing shows in the transcript
        return 0;

    case EV_TOOLS:
        // Tools that joined since the prefix: MCP servers', which the
        // session offers, or a plugin's that a skill brought. Nothing
        // shows in the transcript
        v->permrev++;
        if (jsonget(j, "plugin_tools")->child) {
            Str       more = plugtoolnames(&scratch, jsonget(j, "plugin_tools"));
            ViewTools add  = {r->seq, clone(&v->aux, more)};
            v->plugadds = push(&v->aux, v->plugadds, add);
        }
        return 0;

    case EV_PREFIX:
        // The shell it began in, until a shell record: a prefix record
        // written again later (MCP tools) names that one still. Its
        // commands and plugins' tools, as the last prefix has them
        // (compaction resolves them again).
        v->permrev++;
        {
            Buf b(&scratch, 256);
            for (Json *c = jsonget(j, "commands")->child; c; c = c->next) {
                if (b.len) putbyte(&b, ' ');
                print(&b, jsonstr(jsonget(c, "name")));
            }
            v->cmds = clone(&v->aux, finish(&b));
        }
        v->plugtools = clone(&v->aux, plugtoolnames(&scratch, jsonget(j, "plugin_tools")));
        v->plugadds  = {};
        if (!v->shellset) {
            Str path = jsonstr(jsonget(j, "shell"));
            Str name = jsonstr(jsonget(j, "shell_name"));
            v->shellpath = clone(&v->aux, path);
            v->shell     = clone(&v->aux, name.len ? name : basename(path));
            v->shellkind = clone(&v->aux, jsonstr(jsonget(j, "shell_kind")));
        }
        return 1;

    case EV_EFFORT: {
        // The effort from here on, marked where the user picked it
        v->effset    = 1;
        v->effort    = clone(&v->aux, jsonstr(jsonget(j, "effort")));
        v->effdflt   = clone(&v->aux, jsonstr(jsonget(j, "default")));
        v->efflevels = clone(&v->aux, jsonstr(jsonget(j, "levels")));
        v->effoff    = clone(&v->aux, jsonstr(jsonget(j, "off")));
        if (jsonstr(jsonget(j, "by")) != "user") {
            return 0;
        }
        Str shown = v->effort.len ? v->effort
                  : v->effdflt.len ? concat(&v->aux, "the model's own, ", v->effdflt)
                                   : Str("the model's own");
        switchmark(v, r->seq, "Effort", shown);
    } return 1;

    case EV_SHELL: {
        // Switched for the rest of the session (shell)
        v->shell     = clone(&v->aux, jsonstr(jsonget(j, "name")));
        v->shellpath = clone(&v->aux, jsonstr(jsonget(j, "path")));
        v->shellkind = clone(&v->aux, jsonstr(jsonget(j, "kind")));
        v->shellset  = 1;
        i32 i = switchmark(v, r->seq, "Shell", v->shell);
        v->msgs[i].from = v->shellpath;
        v->permrev++;
        viewpicks(v, r->seq, j, 0);  // its section's in place of the picks
    } return 1;

    case EV_SANDBOX:
        // Picked in the Permissions pane
        v->permrev++;
        viewpicks(v, r->seq, j, jsonstr(jsonget(j, "by"))=="user");
        return 1;

    case EV_MODE: {
        Str path   = jsonstr(jsonget(j, "path"));
        b32 plan   = jsonstr(jsonget(j, "mode")) == "plan";
        b32 bypass = jsonstr(jsonget(j, "mode")) == "bypass";
        if (plan!=v->plan || bypass!=v->bypass) {
            switchmark(v, r->seq, plan   ? Str("Plan mode")   :
                                  bypass ? Str("Bypass mode") : Str("Build mode"),
                       plan   ? Str("the agent changes nothing but its plan") :
                       bypass ? Str("the agent asks nothing, inside or outside its directory") :
                                Str("plan mode and Bypass are off"));
        }
        v->plan     = plan;
        v->bypass   = bypass;
        v->planpath = path==v->planpath ? v->planpath : clone(&v->aux, path);
        v->planver++;
    } return 1;

    case EV_USER: {
        // A skill the user invoked shows as typed, /name and what
        // followed it, and the instructions it sent fold below
        dropprov(v);
        v->stopped = 0;
        Str via   = jsonstr(jsonget(j, "via"));
        Str text  = jsonstr(jsonget(j, "text"));
        Str skill = jsonstr(jsonget(j, "skill"));
        Str args  = jsonstr(jsonget(j, "args"));
        Str typed = text;
        if (skill.len) {
            Buf b(&scratch, 64 + args.len);
            putbyte(&b, '/');
            print(&b, skill);
            print(&b, args.len ? Str(" ") : Str(""));
            print(&b, args);
            typed = finish(&b);
        }
        i32 i = addmsg(v, VIEW_USER, typed);
        v->msgs[i].seq   = r->seq;
        v->msgs[i].ts    = r->ts;
        for (Json *k = jsonget(j, "images")->child; k; k = k->next) {
            ViewImage im = {};
            im.name = clone(&v->aux, jsonstr(jsonget(k, "name")));
            im.mime = clone(&v->aux, jsonstr(jsonget(k, "mime")));
            im.w    = (i32)jsonint(jsonget(k, "w"), 0);
            im.h    = (i32)jsonint(jsonget(k, "h"), 0);
            im.page = jsonstr(jsonget(k, "label")).len > 0;
            v->msgs[i].images = push(&v->aux, v->msgs[i].images, im);
        }
        v->msgs[i].label  = via=="steer" ? Str("You (steering)") :
                            via=="queue" ? Str("You (queued)") :
                            via=="task"  ? Str("Task from the parent agent") : Str{};
        v->msgs[i].steers = via == "steer";
        Str phone = jsonstr(jsonget(j, "phone"));
        if (phone.len) {
            v->msgs[i].label = fromphone(&v->aux, v->msgs[i].label, phone);
        }
        // Its text files, as a folded note: their names, and where each is
        // kept, as the agent was told
        Json *files = jsonget(j, "files");
        if (files->child) {
            Buf names(&scratch, 256);
            Buf body(&scratch, 512);
            for (Json *k = files->child; k; k = k->next) {
                Str name = jsonstr(jsonget(k, "name"));
                Str own  = cut(cuthead(name, name.len<6 ? name.len : 6), '-').tail;
                i64 n    = jsonint(jsonget(k, "lines"), 0);
                ViewFile vf = {clone(&v->aux, name), jsonint(jsonget(k, "bytes"), 0), n};
                v->msgs[i].files = push(&v->aux, v->msgs[i].files, vf);
                print(&names, names.len ? Str(", ") : Str(""));
                print(&names, endswith(own, ".pdf.txt") ? cuttail(own, 4) : own);  // a PDF's text
                print(&body, "- `");
                print(&body, name);
                print(&body, "`: ");
                print(&body, n);
                print(&body, n==1 ? Str(" line, ") : Str(" lines, "));
                print(&body, jsonint(jsonget(k, "bytes"), 0));
                print(&body, " bytes\n");
            }
            print(&body, "\nThe agent has each as its read tool shows it, before the "
                         "message, and reads on from the session's folder.");
            i32 k = addmsg(v, VIEW_NOTE, finish(&body));
            v->msgs[k].seq       = r->seq;
            v->msgs[k].fold      = 1;
            v->msgs[k].collapsed = 1;
            v->msgs[k].label     = concat(&v->aux, "Attached: ", finish(&names));
        }
        // The sessions it mentioned, as a folded note: their titles, and
        // the ids the agent was given for them
        Json *refs = jsonget(j, "sessions");
        if (refs->child) {
            Buf names(&scratch, 256);
            Buf body(&scratch, 512);
            for (Json *k = refs->child; k; k = k->next) {
                Str sid   = jsonstr(jsonget(k, "sid"));
                Str title = jsonstr(jsonget(k, "title"));
                print(&names, names.len ? Str(", ") : Str(""));
                print(&names, title.len ? title : sid);
                print(&body, "- `");
                print(&body, sid);
                print(&body, "`");
                if (title.len) {
                    print(&body, ": ");
                    print(&body, title);
                }
                print(&body, "\n");
            }
            print(&body, v->readsess
                         ? Str("\nThe agent has each one's id, which send_message "
                               "takes, and may read their conversations.")
                         : Str("\nThe agent has each one's id, which send_message takes."));
            i32 k = addmsg(v, VIEW_NOTE, finish(&body));
            v->msgs[k].seq       = r->seq;
            v->msgs[k].fold      = 1;
            v->msgs[k].collapsed = 1;
            v->msgs[k].label     = concat(&v->aux, "Mentioned: ", finish(&names));
        }
        if (skill.len) {
            iz  end  = find(text, "\n</skill>");
            Str body = end<0 ? text : takehead(text, end + 9);
            i32 k    = addmsg(v, VIEW_NOTE, body);
            v->msgs[k].seq       = r->seq;
            v->msgs[k].fold      = 1;
            v->msgs[k].collapsed = 1;
            v->msgs[k].label     = concat(&v->aux, "To the agent: skill ", clone(&v->aux, skill));
        }
        clampsel(v);
    } return 1;

    case EV_TURN: {
        v->turnseq   = r->seq;
        v->topsdirty |= v->cuts.len > 0;  // a cut's Undo goes
        v->turn    = (i32)jsonint(jsonget(j, "n"), v->turn+1);
        v->attempt = 0;
        v->busy    = 1;
        v->turnts  = r->ts;
        workflush(v);
        v->turnwork = 0;
        v->turnmsg  = v->msgs.len;
        v->pdone   = v->ptotal = 0;
        v->turncompact = jsonstr(jsonget(j, "via")) == "compact";
        v->topsdirty  |= v->contmsg > 0;  // its Continue goes
        v->contmsg     = 0;
        // The message that began it: a prompt just before, or, for a
        // turn the session began by itself, a note saying why
        Str via = jsonstr(jsonget(j, "via"));
        v->stopped = via=="continue" ? 0 : v->stopped;
        if (via == "job") {
            i32 i = addmsg(v, VIEW_NOTE, "A background job ended, so the "
                           "agent went on without a prompt.");
            v->msgs[i].seq        = r->seq;
            v->msgs[i].label      = "Resumed by itself";
            v->msgs[i].startsturn = v->turn;
        } else if (via == "terminal") {
            i32 i = addmsg(v, VIEW_NOTE, "A command in a terminal that the agent "
                           "waited for ended, so the agent went on without a prompt.");
            v->msgs[i].seq        = r->seq;
            v->msgs[i].label      = "Resumed by itself";
            v->msgs[i].startsturn = v->turn;
        } else if (via == "plugin") {
            i32 i = addmsg(v, VIEW_NOTE, "A plugin left the agent a notice, so "
                           "the agent went on without a prompt.");
            v->msgs[i].seq        = r->seq;
            v->msgs[i].label      = "Resumed by itself";
            v->msgs[i].startsturn = v->turn;
        } else if (via == "task") {
            i32 i = addmsg(v, VIEW_NOTE, "A subagent in the background "
                           "finished, so the agent went on without a prompt.");
            v->msgs[i].seq        = r->seq;
            v->msgs[i].label      = "Resumed by itself";
            v->msgs[i].startsturn = v->turn;
        } else if (via == "continue") {
            i32 i = addmsg(v, VIEW_NOTE, "You asked the agent to go on, "
                           "without a message.");
            v->msgs[i].seq        = r->seq;
            v->msgs[i].label      = "Continued";
            v->msgs[i].startsturn = v->turn;
        } else if (via == "compact") {
            // Asked for by the user (compact), with no message of its
            // own: its card (EV_COMPACT) says what it did
        } else if (v->msgs.len) {
            // The prompt, past the folded notes it brought (its files,
            // the sessions it mentioned, a skill's instructions), which
            // came in its own record, so share its seq
            iz k = v->msgs.len - 1;
            while (k>0 && v->msgs[k].role==VIEW_NOTE && v->msgs[k].seq==v->msgs[k-1].seq) {
                k--;
            }
            ViewMsg *m = &v->msgs[k];
            if (m->role==VIEW_USER && !m->startsturn && !m->steers) {
                m->startsturn = v->turn;
            }
        }
    } return 1;

    case EV_ATTEMPT:
        dropprov(v);  // a failed attempt's, shown faded until now
        clampsel(v);
        v->attempt = (i32)jsonint(jsonget(j, "n"), v->attempt+1);
        v->pdone   = v->ptotal = 0;
        viewgauge(v, j);
        return 1;

    case EV_DELTA: {
        i32 turn    = (i32)jsonint(jsonget(j, "turn"), 0);
        i32 attempt = (i32)jsonint(jsonget(j, "attempt"), 0);
        if (turn<v->doneturn || (turn==v->doneturn && attempt<=v->doneattempt)) {
            return 0;  // committed already
        }
        v->lastdata = r->ts;
        Str kind = jsonstr(jsonget(j, "kind"));
        Str text = jsonstr(jsonget(j, "text"));
        if (kind == "args") {
            viewargs(v, (i32)jsonint(jsonget(j, "block"), 0),
                     jsonstr(jsonget(j, "id")), jsonstr(jsonget(j, "name")), text);
        } else {
            viewdelta(v, kind=="think" ? VIEW_THINK : VIEW_ASSISTANT, text, r->ts);
        }
    } return 1;

    case EV_SNAPSHOT: {
        // What streamed before this view listened (an open mid-stream):
        // it replaces whatever is provisional, and later deltas extend it
        i32 turn    = (i32)jsonint(jsonget(j, "turn"), 0);
        i32 attempt = (i32)jsonint(jsonget(j, "attempt"), 0);
        if (turn<v->doneturn || (turn==v->doneturn && attempt<=v->doneattempt)) {
            return 0;  // committed already
        }
        Slice<ViewMsg> was = provthinks(v, &scratch);
        dropprov(v);
        v->lastdata = r->ts;
        for (Json *b = jsonget(j, "blocks")->child; b; b = b->next) {
            Str kind = jsonstr(jsonget(b, "kind"));
            Str text = jsonstr(jsonget(b, "text"));
            if (jsonint(jsonget(b, "cut"), 0)) {
                text = concat(&scratch, "\xe2\x80\xa6", text);  // ellipsis
            }
            if (kind == "args") {
                viewargs(v, (i32)jsonint(jsonget(b, "block"), 0),
                         jsonstr(jsonget(b, "id")), jsonstr(jsonget(b, "name")), text);
            } else {
                viewdelta(v, kind=="think" ? VIEW_THINK : VIEW_ASSISTANT, text, r->ts);
            }
        }
        iz n = 0;
        for (iz i = v->prov<0 ? v->msgs.len : v->prov; i < v->msgs.len; i++) {
            if (v->msgs[i].prov && v->msgs[i].role==VIEW_THINK) {
                takethink(v, &v->msgs[i], was, n++);
            }
        }
        clampsel(v);
    } return 1;

    case EV_ASSISTANT: {
        Slice<ViewMsg> was    = provthinks(v, &scratch);
        Slice<ViewMsg> chosen = provchosen(v, &scratch);
        iz             n      = 0;  // reasoning so far
        dropprov(v);
        // Its usage: what the context holds after it, the prompt and the
        // reply, and how much of the prompt the server had cached
        workrequest(v, j);
        Json *u = jsonget(j, "usage");
        if (u->type == JSON_OBJECT) {
            i64 in  = jsonint(jsonget(u, "in"), 0);
            i64 out = jsonint(jsonget(u, "out"), 0);
            v->tokens = in>0 ? in+out : v->tokens;
            v->cached = jsonint(jsonget(u, "cached"), 0);
        }
        v->doneturn    = (i32)jsonint(jsonget(j, "turn"), v->turn);
        v->doneattempt = (i32)jsonint(jsonget(j, "attempt"), v->attempt);
        Json *blocks = jsonget(j, "blocks");
        for (Json *b = blocks->child; b; b = b->next) {
            Str t = jsonstr(jsonget(b, "t"));
            i32 i = -1;
            if (t=="think" && !jsonstr(jsonget(b, "text")).len) {
                continue;  // reasoning a server kept to itself (Anthropic)
            } else if (t == "think") {
                i = addmsg(v, VIEW_THINK, jsonstr(jsonget(b, "text")));
                takethink(v, &v->msgs[i], was, n++);
            } else if (t == "text") {
                i = addmsg(v, VIEW_ASSISTANT, jsonstr(jsonget(b, "text")));
                v->msgs[i].ts = r->ts;
            } else if (t == "call") {
                Str id = jsonstr(jsonget(b, "id"));
                i = addcall(v, scratch, id, jsonstr(jsonget(b, "name")),
                            jsonstr(jsonget(b, "args")));
                for (iz k = 0; k < chosen.len; k++) {
                    if (chosen[k].tool->call == id) {
                        v->msgs[i].chosen    = 1;
                        v->msgs[i].collapsed = chosen[k].collapsed;
                        v->msgs[i].peek      = 0;
                    }
                }
            } else {
                continue;
            }
            v->msgs[i].seq     = r->seq;
            v->msgs[i].attempt = v->doneattempt;
        }
        clampsel(v);
    } return 1;

    case EV_TOOLSTART: {
        Str call = jsonstr(jsonget(j, "call"));
        i32 i    = findcall(v, call);
        if (i < 0) {
            i = addcall(v, scratch, call, jsonstr(jsonget(j, "name")),
                        jsonstr(jsonget(j, "args")));
            v->msgs[i].seq = r->seq;
        }
        ViewMsg *m = &v->msgs[i];
        m->tool->status   = VTOOL_RUNNING;
        m->tool->start    = r->ts;
        m->tool->startseq = r->seq;
        Json *argv = jsonget(j, "argv");
        if (argv->type==JSON_ARRAY && argv->child) {
            // A command tool's: what it runs, as a shell row has its
            // command, and the file it is about
            ViewTool  *t     = m->tool;
            Slice<Str> words = {};
            for (Json *e = argv->child; e; e = e->next) {
                words = push(&scratch, words, jsonstr(e));
            }
            Str     cwd = jsonstr(jsonget(j, "cwd"));
            FileRef f   = toolfileref(&scratch, t->name, t->args, {},
                                      jsonget(j, "paths"), cwd);
            t->direct  = 1;
            t->cmd     = clone(&v->aux, cmdshowline(&scratch, words));
            t->summary = toolsummary(&v->aux, scratch, t->name, t->args, cwd, words);
            t->file    = f;
            t->file.path = clone(&v->aux, f.path);
            settext(v, m, withcmd(&scratch, t, {}), 0);
            foldtool(v, m, 0);  // unless the user chose
        }
        if (m->tool->name == "task") {
            Json *args = jsonparse(&scratch, m->tool->args).root;
            taskhost(v, m->tool, jsonstr(jsonget(args, "host")));
        }
        m->ver++;
    } return 1;

    case EV_TASKHOST: {
        // A task's subagent named by the host it runs on
        i32 i = findcall(v, jsonstr(jsonget(j, "call")));
        if (i < 0) {
            return 0;
        }
        ViewMsg  *m   = &v->msgs[i];
        ViewTool *t   = m->tool;
        Str       kid = jsonstr(jsonget(j, "child"));
        Str       ctr = jsonstr(jsonget(j, "ctr"));
        taskhost(v, t, jsonstr(jsonget(j, "host")));
        if (kid.len) {
            t->child = clone(&v->aux, kid);
        }
        if (ctr.len && !t->ctr.len) {
            t->ctr = clone(&v->aux, ctr);
        }
        m->ver++;
    } return 1;

    case EV_TOOLOUT: {
        i32 i = findcall(v, jsonstr(jsonget(j, "call")));
        if (i<0 || v->msgs[i].tool->status!=VTOOL_RUNNING) {
            return 0;  // ended already
        }
        ViewMsg  *m    = &v->msgs[i];
        ViewTool *t    = m->tool;
        Str       tail = jsonstr(jsonget(j, "tail"));
        iz        head = t->cmd.len ? t->cmd.len+1 : 0;
        if (head+tail.len > t->tailcap) {
            t->tailcap = head+tail.len>4096 ? head+tail.len : 4096;
            t->tail    = allocbytes(&v->aux, t->tailcap);
        }
        copybytes(t->tail, t->cmd.data, t->cmd.len);
        if (head) {
            t->tail[t->cmd.len] = '\n';
        }
        copybytes(t->tail+head, tail.data, tail.len);
        t->outbytes = jsonint(jsonget(j, "bytes"), t->outbytes);
        m->text = {t->tail, head+tail.len};
        m->nl   = countnl(m->text);
        m->ver++;
        v->outts     = r->ts;
        v->topsdirty = 1;
    } return 1;

    case EV_TOOLEND: {
        Str call = jsonstr(jsonget(j, "call"));
        i32 i    = findcall(v, call);
        if (i < 0) {
            i = addcall(v, scratch, call, "", "");
        }
        ViewMsg  *m  = &v->msgs[i];
        ViewTool *t  = m->tool;
        Json     *ex = jsonget(j, "exit");
        t->status  = vtoolstatus(jsonstr(jsonget(j, "status")));
        t->hasexit = ex->type == JSON_NUMBER;
        t->exit    = (i32)jsonint(ex, 0);
        t->ms      = jsonint(jsonget(j, "ms"), 0);
        workspan(v, r->ts, t->ms, t->name=="task");
        t->spill   = clone(&v->aux, jsonstr(jsonget(j, "spill")));
        t->bytes   = jsonint(jsonget(j, "bytes"), 0);
        t->job     = jsonint(jsonget(j, "job"), t->job);
        Str kid    = jsonstr(jsonget(j, "child"));
        t->child   = kid.len ? clone(&v->aux, kid) : t->child;  // task.host's
        taskhost(v, t, jsonstr(jsonget(j, "host")));
        if (t->name == "task") {
            viewkidreport(v, j);  // its spend (viewcost)
        }
        Str to     = jsonstr(jsonget(j, "to"));
        Str title  = jsonstr(jsonget(j, "to_title"));
        if (t->name=="send_message" && (to.len || title.len)) {
            Str name   = title.len ? title : to;
            t->summary = oneline(&v->aux, concat(&scratch, "Message \xe2\x86\x92 ", name));
            t->child   = clone(&v->aux, to);
        }
        t->image   = clone(&v->aux, jsonstr(jsonget(j, "image")));
        t->imgw    = (i32)jsonint(jsonget(j, "width"), 0);
        t->imgh    = (i32)jsonint(jsonget(j, "height"), 0);
        Str shown  = jsonstr(jsonget(j, "display"));
        t->display    = clone(&v->aux, shown);
        t->displaydir = shown.len ? clone(&v->aux, jsonstr(jsonget(j, "display_dir"))) : Str{};
        t->result     = shown.len ? clone(&v->aux, jsonstr(jsonget(j, "text"))) : Str{};
        m->seq     = r->seq;
        toolbody(v, scratch, m, jsonstr(jsonget(j, "text")));
        t->found     = -1;
        t->foundmore = 0;
        if ((t->name=="grep" || t->name=="glob") && t->status==VTOOL_OK) {
            SearchCount c = searchcount(jsonstr(jsonget(j, "text")));
            t->found     = c.n;
            t->foundmore = c.more;
        }
        if ((t->name=="edit" || t->name=="read") && t->file.path.len &&
                t->status==VTOOL_OK) {
            // An edit's lines, which its result says, or a read that was
            // of a folder
            Str     text = jsonstr(jsonget(j, "text"));
            FileRef f    = toolfileref(&scratch, t->name, t->args, text);
            t->file.kind  = f.kind;
            t->file.line0 = f.line0;
            t->file.line1 = f.line1;
        }
        if (v->planpath.len && (t->name=="write" || t->name=="edit") &&
                find(t->args, "plan.md")>=0) {
            v->planver++;  // perhaps the plan file
            v->planwrites++;
        }
        // A call ends its ask, which after a crash has no answer
        for (iz i = v->msgs.len-1; i >= 0; i--) {
            ViewMsg *k = &v->msgs[i];
            if (k->role==VIEW_ASK && k->tool->call==call && k->tool->answer==VASK_PENDING) {
                k->tool->answer = VASK_DENIED;
                k->tool->by     = "interrupted";
                v->topsdirty = 1;  // shown no longer, with messages only
                if (k->tool->qs.len) {
                    settext(v, k, questionsummary(&scratch, k->tool), 0);
                }
                k->ver++;
                v->asks--;
                v->topsdirty = 1;
            }
        }
        t->ended = 1;
        foldtool(v, m, 1);  // unless the user chose; what shows goes in a moment
    } return 1;

    case EV_ASK: {
        dropprov(v);
        Str detail = jsonstr(jsonget(j, "detail"));
        Str hint   = jsonstr(jsonget(j, "hint"));
        ViewTool *t = alloc<ViewTool>(&v->aux);
        t->detail   = clone(&v->aux, detail);
        t->hint     = clone(&v->aux, hint);
        i32       i = addmsg(v, VIEW_ASK, asktext(&scratch, t));
        t->req      = clone(&v->aux, jsonstr(jsonget(j, "req")));
        t->kind     = clone(&v->aux, jsonstr(jsonget(j, "kind")));
        t->call     = clone(&v->aux, jsonstr(jsonget(j, "call")));
        t->tool     = clone(&v->aux, jsonstr(jsonget(j, "tool")));
        t->use      = clone(&v->aux, jsonstr(jsonget(j, "use")));
        t->path     = clone(&v->aux, jsonstr(jsonget(j, "path")));
        t->deadline = jsonint(jsonget(j, "deadline"), r->ts);
        t->grant    = clone(&v->aux, jsonstr(jsonget(j, "always")));
        t->access   = clone(&v->aux, jsonstr(jsonget(j, "access")));
        t->scope    = clone(&v->aux, jsonstr(jsonget(j, "scope")));
        t->trust    = clone(&v->aux, jsonstr(jsonget(j, "trust")));
        if (t->kind == "question") {
            // The card shows the questions; once answered, the text
            // says them with the answers
            t->qs = viewquestions(&v->aux, jsonget(j, "questions"));
            if (t->qs.len) {
                settext(v, &v->msgs[i], {}, 0);
            }
        }
        v->msgs[i].tool = t;
        v->msgs[i].seq  = r->seq;
        v->msgs[i].md   = t->kind == "plan";  // the plan, in Markdown
        v->askseq = r->seq;
        v->askts  = r->ts;
        v->askmsg = i;
        v->planver     += t->kind == "plan";
        v->asks++;
        i32 c = findcall(v, t->call);
        if (c >= 0) {
            v->msgs[c].tool->status = VTOOL_ASKING;
        }
        clampsel(v);
    } return 1;

    case EV_ANSWER: {
        i32 i = findask(v, jsonstr(jsonget(j, "req")));
        if (i < 0) {
            return 0;
        }
        ViewMsg  *m = &v->msgs[i];
        ViewTool *t = m->tool;
        if (t->answer == VASK_PENDING) {
            v->asks--;
        }
        b32 allow = jsonstr(jsonget(j, "decision")) == "allow";
        t->answer = allow ? VASK_ALLOWED : VASK_DENIED;
        t->by     = clone(&v->aux, jsonstr(jsonget(j, "by")));
        t->note   = clone(&v->aux, jsonstr(jsonget(j, "note")));
        t->phone  = clone(&v->aux, jsonstr(jsonget(j, "phone")));
        t->always = allow && jsonflag(jsonget(j, "always"), 0);
        t->trusted = allow && jsonflag(jsonget(j, "trust"), 0);
        if (t->qs.len) {
            viewanswers(&v->aux, t, jsonget(j, "answers"));
            t->dflt = jsonflag(jsonget(j, "recommended"), 0);
            settext(v, m, questionsummary(&scratch, t), 0);
        } else if (t->kind != "question") {
            settext(v, m, asktext(&scratch, t), m->md);  // the user's note (#121)
        }
        m->ver++;
        v->topsdirty = 1;  // no more buttons

        // An ask of a call that started, a plugin tool's request for the
        // agent: answered, either way, the call runs on
        i32 c = findcall(v, t->call);
        if (c>=0 && v->msgs[c].tool->status==VTOOL_ASKING && v->msgs[c].tool->startseq) {
            v->msgs[c].tool->status = VTOOL_RUNNING;
            v->msgs[c].ver++;
        }
    } return 1;

    case EV_ASKDEADLINE: {
        // A question's clock, started over or stopped (questionclock)
        i32 i = findask(v, jsonstr(jsonget(j, "req")));
        if (i<0 || v->msgs[i].tool->answer!=VASK_PENDING) {
            return 0;
        }
        v->msgs[i].tool->deadline = jsonint(jsonget(j, "deadline"), 0);
        v->msgs[i].ver++;
    } return 1;

    case EV_RETRY: {
        // The model named is the next attempt's: a fallback's after a
        // switch, and until the primary is tried again
        fadeprov(v);
        Arena a     = scratch;
        Buf   b(&a, 256);
        i64   delay = jsonint(jsonget(j, "delay_ms"), 0);
        Str   model = jsonstr(jsonget(j, "model"));
        i32   fb    = (i32)jsonint(jsonget(j, "fallback"), 0);
        b32   slow  = jsonint(jsonget(j, "slow"), 0) != 0;
        v->retrymodel = model==v->retrymodel ? v->retrymodel : clone(&v->aux, model);
        v->retryslow  = slow;
        v->fallback   = fb ? fb : model==v->model ? 0 : v->fallback;
        print(&b, "Attempt ");
        print(&b, jsonint(jsonget(j, "attempt"), 0));
        print(&b, " failed (");
        print(&b, jsonstr(jsonget(j, "class")));
        i64 status = jsonint(jsonget(j, "status"), 0);
        if (status) {
            print(&b, ", HTTP ");
            print(&b, status);
        }
        print(&b, "): ");
        print(&b, jsonstr(jsonget(j, "msg")));
        if (fb) {
            print(&b, ". Switching to fallback ");
            print(&b, (i64)fb);
            print(&b, ", ");
            print(&b, model);
            print(&b, ".");
        } else {
            print(&b, slow ? Str(". Waiting ") : Str(". Retrying in "));
            if (delay < 60000) {
                printfloat(&b, (f64)delay/1000, 1);
                print(&b, " s");
            } else {
                printsecs(&b, delay/1000);
            }
            print(&b, slow ? Str(" before trying again (a slow retry)") : Str(""));
            if (model.len && model!=v->model) {
                print(&b, ", with ");
                print(&b, model);
            }
            putbyte(&b, '.');
        }
        i32 i = addmsg(v, VIEW_NOTE, finish(&b));
        v->msgs[i].seq   = r->seq;
        v->msgs[i].label = fb ? Str("Fallback") : Str("Retry");
    } return 1;

    case EV_PAUSE:
        v->paused  = jsonint(jsonget(j, "on"), 0) != 0;
        v->stopped = v->paused ? v->stopped : 0;  // but a Stop's turn.end follows
        return 1;

    case EV_NUDGES:
        // Whether the agent is told to go on with work left (/nudge)
        v->nudges = jsonint(jsonget(j, "on"), 1) ? 1 : -1;
        switchmark(v, r->seq, "Nudges",
                   v->nudges>0 ? Str("on, the agent is told to go on when it stops with work left")
                               : Str("off, the agent may stop with work left"));
        return 1;

    case EV_NUDGE: {
        // A reminder the agent reads, folded like the notices: what it
        // was told, under what it was about (#118)
        fadeprov(v);
        Str      kind = jsonstr(jsonget(j, "kind"));
        i32      i    = addmsg(v, VIEW_NOTE, jsonstr(jsonget(j, "text")));
        ViewMsg *m    = &v->msgs[i];
        m->seq       = r->seq;
        m->fold      = 1;
        m->collapsed = 1;
        m->reminds   = kind=="todo" || kind=="held";
        m->label = kind=="continue" ||
                   kind=="resume"        ? Str("To the agent: continue") :
                   kind=="empty"         ? Str("To the agent: an empty response") :
                   kind=="length"        ? Str("To the agent: the length limit") :
                   kind=="loop"          ? Str("To the agent: repeating itself") :
                   kind=="guard"         ? Str("To the agent: repeated calls") :
                   kind=="stop"          ? Str("To the agent: work not done") :
                   kind=="todo"          ? Str("To the agent: todo items open") :
                   kind=="todo_reminder" ? Str("To the agent: todo reminder") :
                   kind=="held"          ? Str("To the agent: jobs hold its report") :
                   Str("To the agent: a reminder");
    } return 1;

    case EV_NOTE: {
        Str level = jsonstr(jsonget(j, "level"));
        i32 i     = addmsg(v, VIEW_NOTE, jsonstr(jsonget(j, "text")));
        v->msgs[i].seq   = r->seq;
        v->msgs[i].label = level=="warn"  ? Str("Warning") :
                           level=="error" ? Str("Error") : Str{};
    } return 1;

    case EV_NOTICE: {
        // A message the agent reads, folded: what it was told
        Str      kind = jsonstr(jsonget(j, "kind"));
        i64      job  = jsonint(jsonget(j, "job"), 0);
        i32      i    = addmsg(v, VIEW_NOTE, jsonstr(jsonget(j, "text")));
        ViewMsg *m    = &v->msgs[i];
        m->seq       = r->seq;
        m->fold      = 1;
        m->collapsed = 1;
        if (kind == "moved") {
            // A move, unless the same notice again: a compaction's
            u64 sum = hash(m->text);
            v->movedat  = sum==v->movedsum ? v->movedat : i+1;
            v->movedsum = sum;
        }
        if (kind=="job" && job) {
            Buf b(&v->aux, 48);
            print(&b, "To the agent: job ");
            print(&b, job);
            print(&b, " ended");
            m->label = finish(&b);
        } else if (kind == "terminal") {
            Buf b(&v->aux, 48);
            print(&b, "To the agent: terminal ");
            print(&b, jsonint(jsonget(j, "tid"), 0));
            print(&b, " ended");
            m->label = finish(&b);
        } else if (kind == "message") {
            // From another session: open, and named as the sender was
            Str from  = jsonstr(jsonget(j, "from"));
            Str title = jsonstr(jsonget(j, "from_title"));
            Str name  = title.len ? title : from.len ? from : Str("another session");
            m->label     = oneline(&v->aux, concat(&scratch, "Message from ", name));
            m->from      = clone(&v->aux, from);
            m->collapsed = 0;
        } else if (kind == "task") {
            // A subagent's report from the background, linked to it
            Str kid   = jsonstr(jsonget(j, "child"));
            Str title = jsonstr(jsonget(j, "child_title"));
            Str name  = title.len ? title : kid.len ? kid : Str("a subagent");
            m->label   = oneline(&v->aux, concat(&scratch, "To the agent: the report of ", name));
            m->from     = clone(&v->aux, kid);
            m->fromkid  = 1;
            m->fromhost = clone(&v->aux, jsonstr(jsonget(j, "host")));
        } else if (kind == "plugin") {
            Str name = jsonstr(jsonget(j, "plugin"));
            m->label = oneline(&v->aux, concat(&scratch, "To the agent: from the plugin ",
                                               name.len ? name : Str("?")));
        } else if (kind == "mode") {
            // The mode the notice tells, by the names the window gives them
            Str mode = jsonstr(jsonget(j, "mode"));
            m->label = mode=="plan"    ? Str("To the agent: plan mode") :
                       mode=="bypass"  ? Str("To the agent: Bypass mode") :
                       mode=="default" ? Str("To the agent: Build mode") :
                       Str("To the agent: the mode");
        } else {
            m->label = kind=="rewind"       ? Str("To the agent: files rewound") :
                       kind=="instructions" ? Str("To the agent: instruction files") :
                       kind=="skills"       ? Str("To the agent: skills") :
                       kind=="budget"       ? Str("To the agent: wrap up") :
                       kind=="side"         ? Str("To the agent: a side chat") :
                       kind=="moved"        ? Str("To the agent: another folder") :
                       kind=="worktree"     ? Str("To the agent: a worktree") :
                       kind=="hook"         ? Str("To the agent: a worktree's hook") :
                       kind=="memory"       ? Str("To the agent: memory") :
                       kind=="grants"       ? Str("To the agent: permissions") :
                       kind=="compacted"    ? Str("To the agent: summarized") :
                       kind=="cleared"      ? Str("To the agent: context cleared") :
                       kind=="mcp"          ? Str("To the agent: MCP tools") :
                       kind=="mcp.lazy"     ? Str("To the agent: MCP servers") :
                       kind=="shell"        ? Str("To the agent: the shell") :
                       kind=="shell_cwd"    ? Str("To the agent: the shell's folder") :
                       Str("To the agent");
        }
    } return 1;

    case EV_COMPACT: {
        // A card: the summary, or which outputs the agent no longer sees
        Str       kind = jsonstr(jsonget(j, "kind"));
        ViewCard *c    = alloc<ViewCard>(&v->aux);
        v->compactseq = r->seq;
        c->kind   = kind=="summary" ? Str("summary") : Str("prune");
        Str why   = jsonstr(jsonget(j, "why"));
        c->why    = why=="overflow" ? Str("overflow") :
                    why=="manual"   ? Str("manual")   :
                    why=="plan"     ? Str("plan")     :
                    why=="plugin"   ? Str("plugin")   : Str("threshold");
        c->plugin = clone(&v->aux, jsonstr(jsonget(j, "plugin")));
        c->before = jsonint(jsonget(j, "before"), 0);
        c->after  = jsonint(jsonget(j, "after"), 0);
        c->model  = clone(&v->aux, jsonstr(jsonget(j, "model")));
        c->given  = why=="plugin" && jsonget(j, "model")->type!=JSON_STRING;
        c->ms     = jsonint(jsonget(j, "ms"), 0);
        workflush(v);
        v->work.compact += c->ms>0 ? c->ms : 0;
        v->turnwork     += c->ms>0 ? c->ms : 0;
        Str text  = {};
        if (kind == "summary") {
            // It stands for the messages the agent still had, up to its
            // cut, but for the user's it left as they were (kept)
            i64   cut  = jsonint(jsonget(j, "cutseq"), v->cutseq);
            Json *kept = jsonget(j, "kept")->child;
            for (iz i = 0; i < v->msgs.len; i++) {
                ViewMsg *m    = &v->msgs[i];
                b32      talk = m->role==VIEW_USER || m->role==VIEW_ASSISTANT ||
                                m->role==VIEW_THINK || m->role==VIEW_TOOL;
                b32      had  = m->seq>=v->cutseq || m->incontext;
                if (!talk || !m->seq || m->seq>=cut || !had) {
                    continue;
                }
                for (; kept && jsonint(kept, 0)<m->seq; kept = kept->next) {}
                m->incontext = kept && jsonint(kept, 0)==m->seq;
                c->count += !m->incontext;
            }
            v->cutseq = cut>v->cutseq ? cut : v->cutseq;
            c->rebuilt = jsonint(jsonget(j, "rebuilt"), 0) != 0;
            Buf cb(&v->aux, 64);
            for (Json *x = jsonget(j, "changed")->child; x; x = x->next) {
                print(&cb, cb.len ? Str(", ") : Str(""));
                print(&cb, jsonstr(x));
            }
            c->changed = finish(&cb);
            text = jsonstr(jsonget(j, "summary"));
            // A /compact's focus, or a plugin's, heads the card and its
            // body, so what was asked stays visible beside what came of it
            Str focus = trim(jsonstr(jsonget(j, "focus")));
            if (focus.len) {
                c->focus = oneline(&v->aux, focus);
                Buf b(&scratch, focus.len + text.len + 64);
                print(&b, "**Focus:** ");
                print(&b, focus);
                print(&b, "\n\n");
                print(&b, text);
                text = finish(&b);
            }
        } else {
            Buf b(&scratch, 1024);
            for (Json *e = jsonget(j, "elided")->child; e; e = e->next) {
                i64       seq  = jsonint(jsonget(e, "seq"), 0);
                Str       what = jsonstr(jsonget(e, "text"));
                ViewTool *t    = 0;
                for (iz i = v->msgs.len-1; i>=0 && !t; i--) {
                    ViewMsg *m = &v->msgs[i];
                    t = m->role==VIEW_TOOL && m->seq==seq ? m->tool : 0;
                }
                print(&b, "- ");
                if (t) {
                    t->elided = 1;
                    print(&b, "**");
                    print(&b, t->name.len ? t->name : Str("call"));
                    print(&b, "** ");
                    codespan(&b, t->summary);
                    print(&b, ": ");
                }
                codespan(&b, what);
                putbyte(&b, '\n');
                c->count++;
            }
            text = finish(&b);
        }
        i32      i = addmsg(v, VIEW_COMPACT, text);
        ViewMsg *m = &v->msgs[i];
        m->seq       = r->seq;
        m->md        = 1;
        m->card      = c;
        m->fold      = 1;
        m->collapsed = 1;
        v->topsdirty = 1;
    } return 1;

    case EV_TODO: {
        Json     *items = jsonget(j, "items");
        iz        n     = jsonlen(items);
        ViewTodo *t     = alloc<ViewTodo>(&v->aux, n);
        iz        k     = 0;
        for (Json *e = items->child; e && k<n; e = e->next, k++) {
            Str st = jsonstr(jsonget(e, "status"));
            t[k].content = clone(&v->aux, jsonstr(jsonget(e, "content")));
            t[k].status  = st=="done"        ? VTODO_DONE   :
                           st=="in_progress" ? VTODO_ACTIVE : VTODO_PENDING;
        }
        ViewTodos l = {};
        l.seq        = r->seq;
        l.items.data = t;
        l.items.len  = l.items.cap = k;
        v->todolog   = push(&v->aux, v->todolog, l);
        v->todos     = l.items;
    } return 1;

    case EV_JOBSTART: {
        ViewJob jb = {};
        jb.n        = jsonint(jsonget(j, "job"), 0);
        jb.call     = clone(&v->aux, jsonstr(jsonget(j, "call")));
        jb.command  = clone(&v->aux, jsonstr(jsonget(j, "command")));
        jb.summary  = oneline(&v->aux, jb.command);
        Str desc    = jsonstr(jsonget(j, "description"));
        jb.desc     = trim(desc).len ? oneline(&v->aux, desc) : Str{};
        jb.spill    = clone(&v->aux, jsonstr(jsonget(j, "spill")));
        jb.start    = r->ts;
        jb.deadline = jsonint(jsonget(j, "deadline"), 0);
        jb.status   = VJOB_RUNNING;
        v->jobs = push(&v->aux, v->jobs, jb);
        v->jobsrun++;
        i32 i = findcall(v, jb.call);
        if (i >= 0) {
            v->msgs[i].tool->job = jb.n;
        }
    } return 1;

    case EV_JOBOUT: {
        ViewJob *jb = findjob(v, jsonint(jsonget(j, "job"), 0));
        if (!jb || jb->status!=VJOB_RUNNING) {
            return 0;  // ended already
        }
        Str tail  = jsonstr(jsonget(j, "tail"));
        i64 bytes = jsonint(jsonget(j, "bytes"), jb->hasheld ? jb->heldbytes : jb->bytes);
        if (v->holdjobs) {
            tailput(v, &jb->held, &jb->heldlen, &jb->heldcap, tail);
            jb->heldbytes = bytes;
            jb->hasheld   = 1;
        } else {
            jobtailput(v, jb, tail);
            jb->bytes = bytes;
        }
    } return 1;

    case EV_JOBEND: {
        i64      n  = jsonint(jsonget(j, "job"), 0);
        ViewJob *jb = findjob(v, n);
        if (!jb) {
            ViewJob nj = {};  // its start before what this view saw
            nj.n    = n;
            nj.call = clone(&v->aux, jsonstr(jsonget(j, "call")));
            v->jobs = push(&v->aux, v->jobs, nj);
            jb = &v->jobs[v->jobs.len-1];
        } else if (jb->status == VJOB_RUNNING) {
            v->jobsrun--;
        }
        jobshow(jb);  // all of it now, under what the end brings
        Json *ex = jsonget(j, "exit");
        jb->status  = vjobstatus(jsonstr(jsonget(j, "status")));
        jb->hasexit = ex->type == JSON_NUMBER;
        jb->exit    = (i32)jsonint(ex, 0);
        jb->signal  = (i32)jsonint(jsonget(j, "signal"), 0);
        jb->bytes   = jsonint(jsonget(j, "bytes"), jb->bytes);
        jb->ms      = jsonint(jsonget(j, "ms"), 0);
        jb->killing = 0;
        Str spill = jsonstr(jsonget(j, "spill"));
        jb->spill = spill.len ? clone(&v->aux, spill) : jb->spill;
        Str tail = jsonstr(jsonget(j, "tail"));  // none from older engines
        if (tail.len) {
            jobtailput(v, jb, tail);
        }
    } return 1;

    case EV_SNAP: {
        if (jsonint(jsonget(j, "cut"), 0)) {
            return 1;  // a cut's copy of a file, for its undo alone
        }
        ViewSnap sn = {};
        sn.call    = clone(&v->aux, jsonstr(jsonget(j, "call")));
        sn.path    = clone(&v->aux, jsonstr(jsonget(j, "path")));
        sn.name    = clone(&v->aux, jsonstr(jsonget(j, "snap")));
        sn.existed = jsonint(jsonget(j, "existed"), 0) != 0;
        sn.seq     = r->seq;
        sn.turn    = v->turn;
        v->snaps = push(&v->aux, v->snaps, sn);
        i32 i = findcall(v, sn.call);
        if (i >= 0) {
            v->msgs[i].tool->snap = (i32)v->snaps.len;
        }
    } return 1;

    case EV_REWIND: {
        // The files it put back are undone, and a card says how each
        // went, with what it left alone
        for (Json *u = jsonget(j, "undone")->child; u; u = u->next) {
            Str name = jsonstr(u);
            for (iz k = 0; k < v->snaps.len; k++) {
                v->snaps[k].undone |= v->snaps[k].name == name;
            }
        }
        for (iz k = 0; k < v->msgs.len; k++) {
            if (v->msgs[k].role==VIEW_REWIND && v->msgs[k].card->latest) {
                v->msgs[k].card->latest = 0;
                v->topsdirty = 1;  // no more buttons on it
            }
        }
        i64 cut = jsonint(jsonget(j, "cut"), 0);
        i32 at  = cut ? cutcard(v, cut) : -1;
        if (at >= 0) {
            ViewMsg *m = &v->msgs[at];
            Buf      b(&scratch, m->text.len + 1024);
            print(&b, m->text);
            print(&b, "\n\nFiles:\n\n");
            ViewCard f = {};
            rewoundlines(&b, v, jsonget(j, "files"), &f);
            m->card->conflicts += f.conflicts;
            settext(v, m, finish(&b), 1);
            return 1;
        }
        ViewCard *c  = alloc<ViewCard>(&v->aux);
        Json     *to = jsonget(j, "to");
        c->kind  = "rewind";
        c->force = jsonint(jsonget(j, "force"), 0) != 0;
        if (to->type == JSON_STRING) {
            c->to = clone(&v->aux, to->str);
        } else {
            c->turn = (i32)jsonint(to, 0);
        }
        Buf b(&scratch, 1024);
        rewoundlines(&b, v, jsonget(j, "files"), c);
        Str note = trim(jsonstr(jsonget(j, "note")));
        if (note.len) {
            print(&b, "\n*");  // a footnote
            print(&b, note);
            print(&b, "*\n");
        }
        c->latest = 1;
        i32 i = addmsg(v, VIEW_REWIND, finish(&b));
        v->msgs[i].seq  = r->seq;
        v->msgs[i].md   = 1;
        v->msgs[i].card = c;
    } return 1;

    case EV_CUT: {
        // Every message from the turn's first record on hidden, behind
        // a card that says so, while the cut is in force
        ViewCut cu = {};
        cu.from = jsonint(jsonget(j, "from"), 0);
        cu.seq  = r->seq;
        cu.turn = (i32)jsonint(jsonget(j, "turn"), 0);
        cu.last = (i32)jsonint(jsonget(j, "last"), cu.turn);
        if (cu.from<=0 || cu.from>=cu.seq) {
            return 1;
        }
        v->cuts = push(&v->aux, v->cuts, cu);
        i32 lo  = (i32)v->msgs.len;
        for (i32 k = 0; k < v->msgs.len; k++) {
            if (v->msgs[k].seq >= cu.from) {
                lo = k;
                break;
            }
        }
        Str prompt = {};
        for (i32 k = lo; k < v->msgs.len; k++) {
            ViewMsg *m = &v->msgs[k];
            prompt = !prompt.len && m->role==VIEW_USER && !m->cuts ? m->text : prompt;
            m->cuts++;
            m->ver++;  // laid out anew, as hidden
            v->topsdirty = 1;
        }
        Buf b(&scratch, 512);
        print(&b, "The conversation went back to before ");
        prompt = cut(trim(prompt), '\n').head;
        if (prompt.len) {
            print(&b, "the prompt ");
            iz end = prompt.len;
            if (end > 80) {
                for (end = 80; end>0 && (prompt[end]&0xc0)==0x80; end--) {}
            }
            codespan(&b, Str{prompt.data, end});
            print(&b, end<prompt.len ? Str("\xe2\x80\xa6") : Str(""));
        } else {
            print(&b, "turn ");
            print(&b, (i64)cu.turn);
        }
        print(&b, ", which went back to the prompt box. ");
        i32 n = cu.last - cu.turn + 1;
        print(&b, (i64)n);
        print(&b, n==1 ? Str(" turn was taken out of it, though the session's log keeps it.")
                       : Str(" turns were taken out of it, though the session's log keeps them."));
        ViewCard *c = alloc<ViewCard>(&v->aux);
        c->kind  = "cut";
        c->turn  = cu.turn;
        c->count = n;
        c->cut   = r->seq;
        c->lo    = lo;
        i32 i = addmsg(v, VIEW_REWIND, finish(&b));
        v->msgs[i].seq   = r->seq;
        v->msgs[i].md    = 1;
        v->msgs[i].card  = c;
        v->msgs[i].label = "Rewound";
        todoshow(v);
        clampsel(v);
    } return 1;

    case EV_UNCUT: {
        // What the cut hid shows again, and its card goes; the files'
        // snapshots count as they did before it
        i64 seq = jsonint(jsonget(j, "cut"), 0);
        for (iz k = 0; k < v->cuts.len; k++) {
            if (v->cuts[k].seq == seq) {
                for (iz m = k+1; m < v->cuts.len; m++) {
                    v->cuts[m-1] = v->cuts[m];
                }
                v->cuts.len--;
                break;
            }
        }
        i32 at = cutcard(v, seq);
        if (at < 0) {
            return 1;
        }
        for (i32 k = v->msgs[at].card->lo; k < at; k++) {
            v->msgs[k].cuts -= v->msgs[k].cuts > 0;
            v->msgs[k].ver++;
        }
        v->msgs[at].cuts++;
        v->msgs[at].ver++;
        v->topsdirty = 1;
        for (Json *u = jsonget(j, "redone")->child; u; u = u->next) {
            Str name = jsonstr(u);
            for (iz k = 0; k < v->snaps.len; k++) {
                v->snaps[k].undone &= !(v->snaps[k].name == name);
            }
        }
        Buf b(&scratch, 1024);
        ViewCard c = {};
        rewoundlines(&b, v, jsonget(j, "files"), &c);
        if (c.conflicts) {
            Buf t(&scratch, 1024 + b.len);
            print(&t, "Undid the rewind of the conversation, but some files the "
                      "rewind put back were changed since, so they were left "
                      "as they are:\n\n");
            print(&t, finish(&b));
            i32 i = addmsg(v, VIEW_NOTE, finish(&t));
            v->msgs[i].seq   = r->seq;
            v->msgs[i].md    = 1;
            v->msgs[i].label = "Rewind undone";
        }
        todoshow(v);
        clampsel(v);
    } return 1;

    case EV_INSTRUCTIONS: {
        // Each file once, as last told
        Str why = clone(&v->aux, jsonstr(jsonget(j, "why")));
        for (Json *f = jsonget(j, "files")->child; f; f = f->next) {
            Str        path = jsonstr(jsonget(f, "path"));
            ViewInstr *in   = 0;
            for (iz k = 0; k<v->instr.len && !in; k++) {
                in = v->instr[k].path==path ? &v->instr[k] : 0;
            }
            if (!in) {
                ViewInstr n = {};
                n.path  = clone(&v->aux, path);
                v->instr = push(&v->aux, v->instr, n);
                in = &v->instr[v->instr.len-1];
            }
            in->why      = why;
            in->bytes    = jsonint(jsonget(f, "bytes"), 0);
            in->importer = clone(&v->aux, jsonstr(jsonget(f, "importer")));
        }
        for (Json *s = jsonget(j, "skipped")->child; s; s = s->next) {
            v->skipped = push(&v->aux, v->skipped, clone(&v->aux, jsonstr(s)));
        }
        Str text = jsonstr(jsonget(j, "text"));
        if (text.data) {
            v->instrtext = clone(&v->aux, text);
        }
    } return 1;

    case EV_MEMORY:
        v->memdir = clone(&v->aux, jsonstr(jsonget(j, "dir")));
        v->mems   = viewmems(&v->aux, jsonstr(jsonget(j, "text")));
        return 1;

    case EV_QUEUE: {
        Json       *items = jsonget(j, "items");
        iz          n     = jsonlen(items);
        ViewQueued *q     = alloc<ViewQueued>(&v->aux, n);
        iz          k     = 0;
        for (Json *e = items->child; e && k<n; e = e->next, k++) {
            q[k].text   = clone(&v->aux, jsonstr(jsonget(e, "text")));
            q[k].id     = jsonint(jsonget(e, "id"), 0);
            q[k].steer  = jsonstr(jsonget(e, "kind")) == "steer";
            q[k].cut    = jsonint(jsonget(e, "cut"), 0) > 0;
            q[k].images = (i32)jsonint(jsonget(e, "images"), 0);
        }
        v->queue.data = q;
        v->queue.len  = v->queue.cap = k;
    } return 1;

    case EV_SHARE: {
        Json     *k = jsonget(j, "ask");
        ViewShare h = {};
        h.on     = jsonflag(jsonget(j, "on"), 0);
        h.until  = jsonint(jsonget(j, "until"), 0);
        h.steer  = jsonflag(jsonget(j, "steer"), 0);
        h.why    = clone(&v->aux, jsonstr(jsonget(j, "why")));
        h.any    = jsonflag(jsonget(j, "any"), 0);
        h.req    = clone(&v->aux, jsonstr(jsonget(k, "req")));
        h.allow  = jsonflag(jsonget(k, "allow"), 0);
        h.no     = clone(&v->aux, jsonstr(jsonget(k, "why")));
        v->share = h;
    } return 1;

    case EV_TURNEND: {
        // The queue stays as it was: the engine sends what is left, and
        // a steer too late for this turn stays shown, as a prompt now
        dropprov(v);
        v->doneturn    = (i32)jsonint(jsonget(j, "turn"), v->turn);
        v->doneattempt = 0x7fffffff;
        v->busy  = 0;
        v->state = v->state==LIVE_CLOSED ? LIVE_CLOSED : LIVE_IDLE;
        v->pdone = v->ptotal = 0;
        viewgauge(v, j);
        Str why = jsonstr(jsonget(j, "why"));
        Str err = jsonstr(jsonget(j, "err"));
        v->endseq     = r->seq;
        v->endts      = r->ts;
        v->endwhy     = why=="done"   ? END_DONE   :
                        why=="error"  ? END_ERROR  :
                        why=="budget" ? END_BUDGET : END_OTHER;
        v->enderr     = clone(&v->aux, err);
        v->stopped   |= why == "cancel";
        v->endresume  = jsonflag(jsonget(j, "resume"), 0);
        v->endtasks   = (i32)jsonint(jsonget(j, "tasks"), 0);
        v->endcompact = v->turncompact;
        v->turncompact = 0;
        // Its work, on the agent's last message of it
        workflush(v);
        for (iz i = v->msgs.len-1; i>=v->turnmsg && i>=0; i--) {
            if (v->msgs[i].role == VIEW_ASSISTANT) {
                v->msgs[i].worked = v->turnwork;
                v->msgs[i].ver++;
                break;
            }
        }
        v->turnwork = 0;
        if (why != "done") {
            Arena a = scratch;
            Buf   b(&a, 128 + err.len);
            print(&b, why=="cancel"      ? Str("Cancelled.") :
                      why=="interrupted" ? Str("Interrupted: the harness stopped during this turn.") :
                      why=="paused"      ? Str("Paused when the harness stopped: its "
                                               "commands ended, but the pause stays.") :
                      why=="budget"      ? Str("Stopped at the step budget.") :
                      why=="side"        ? Str("This side chat began here, while the "
                                               "main session's turn went on there.") :
                      Str("The turn ended with an error."));
            if (err.len) {
                putbyte(&b, ' ');
                print(&b, err);
            }
            i32 i = addmsg(v, VIEW_NOTE, finish(&b));
            v->msgs[i].seq   = r->seq;
            v->msgs[i].label = why=="error" ? Str("Error") :
                               why=="side"  ? Str("Side chat") : Str("Turn ended");
            if (why!="side" && !v->endcompact) {
                v->contmsg = i + 1;  // Continue, below it
            }
        }
        clampsel(v);
    } return 1;

    case EV_TASKLIVE: {
        // A subagent's progress, for its task call's row: sent with
        // each of its live records, so only a change asks for frames
        i32 i = findcall(v, jsonstr(jsonget(j, "call")));
        if (i < 0) {
            return 0;
        }
        ViewMsg  *m = &v->msgs[i];
        ViewTool *t = m->tool;
        ViewTool  o = *t;
        t->kidlive   = 1;
        t->kidbusy   = jsonflag(jsonget(j, "busy"), 1);
        t->kidcalls  = jsonint(jsonget(j, "calls"), 0);
        t->kidtokens = jsonint(jsonget(j, "tokens"), 0);
        t->kidctx    = jsonint(jsonget(j, "ctx"), 0);
        t->kidtodos  = jsonint(jsonget(j, "todos"), 0);
        t->kiddone   = jsonint(jsonget(j, "todos_done"), 0);
        // Its report, as task calls end in order (taskflush), may come
        // well before its call ends: its clock stops there
        t->kidend    = t->kidbusy ? 0 : o.kidend ? o.kidend : r->ts;
        if (m->tline != taskfoot(m)) {
            m->tline     = !m->tline;
            v->topsdirty = 1;
        }
        // The context as the row shows it: a percentage, else thousands
        i64 was = o.kidctx>0 ? o.kidtokens*100/o.kidctx : o.kidtokens/1000;
        i64 now = t->kidctx>0 ? t->kidtokens*100/t->kidctx : t->kidtokens/1000;
        return !o.kidlive || o.kidbusy!=t->kidbusy || o.kidcalls!=t->kidcalls ||
               o.kidtodos!=t->kidtodos || o.kiddone!=t->kiddone || was!=now;
    }

    case EV_LIVE: {
        // Sent every second while a request runs: only a change worth
        // showing asks for frames, since the clocks have deadlines
        i32  state    = v->state;
        f64  tps      = v->tps;
        i64  retryat  = v->retryat;
        i64  lastdata = v->lastdata;
        i64  watchat  = v->watchat;
        i32  qpos     = v->queuepos;
        i32  qlen     = v->queuelen;
        i32  tasks    = v->tasks;
        b32  novision = v->novision;
        Str  relay    = jsonstr(jsonget(j, "relay"));
        relay         = relay.len<(iz)sizeof(v->relay) ? relay : Str{};
        b32  via      = !(relay == Str(v->relay, v->relaylen));
        i64  until    = v->relayuntil;
        copybytes(v->relay, relay.data, relay.len);
        v->relaylen   = (i32)relay.len;
        v->relayuntil = jsonint(jsonget(j, "relay_until"), 0);
        v->relaywin   = jsonint(jsonget(j, "relay_window"), 0) != 0;
        v->state    = livestate(jsonstr(jsonget(j, "state")));
        v->novision = jsonint(jsonget(j, "novision"), 0) != 0;
        v->queuepos = (i32)jsonint(jsonget(j, "queue_pos"), 0);
        v->queuelen = (i32)jsonint(jsonget(j, "queue_len"), 0);
        v->tasks    = (i32)jsonint(jsonget(j, "tasks"), 0);
        Json *idle = jsonget(j, "idle_ms");
        if (idle->type == JSON_NUMBER) {
            v->lastdata = r->ts - jsonint(idle, 0);
        }
        v->tps     = jsonfloat(jsonget(j, "tps"), 0);
        v->retryat = jsonint(jsonget(j, "retry_at"), 0);
        Json *wd   = jsonget(j, "watchdog_ms");
        v->watchat = wd->type==JSON_NUMBER ? r->ts + jsonint(wd, 0) : 0;
        v->watchms = jsonint(jsonget(j, "watchdog_of"), 0);
        i64 moved  = v->lastdata - lastdata;
        i64 moved2 = v->watchat - watchat;
        b32 gauge  = viewgauge(v, j);
        return gauge || state!=v->state || (i64)(tps*10)!=(i64)(v->tps*10) ||
               retryat!=v->retryat || moved<-50 || moved>50 ||
               moved2<-50 || moved2>50 || qpos!=v->queuepos ||
               qlen!=v->queuelen || tasks!=v->tasks || novision!=v->novision ||
               via || until!=v->relayuntil;
    }

    case EV_PROGRESS: {
        Json *eta   = jsonget(j, "eta_ms");
        v->lastdata = r->ts;
        v->pdone    = jsonint(jsonget(j, "done"), 0);
        v->ptotal   = jsonint(jsonget(j, "total"), 0);
        v->ptps     = jsonfloat(jsonget(j, "tps"), 0);
        v->petaat   = eta->type==JSON_NUMBER ? r->ts + jsonint(eta, 0) : 0;
        return 1;
    }

    case EV_OVERFLOW:
        v->overflow = 1;
        return 1;
    }
    return 0;
}

// Apply one record line.
static b32 viewapply(View *v, Arena scratch, Str line)
{
    EvRec r = evparse(&scratch, line);
    return viewrecord(v, scratch, &r);
}

// The engine stopped (its process died) without ending the session's
// turn, so no record will end it, its calls or its asks: nothing runs
// any more. Calls under way end as unknown, as a log's recovery has
// them, open asks as denied by the stop, and streamed text fades.
static void viewstopped(View *v)
{
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg  *m = &v->msgs[i];
        ViewTool *t = m->tool;
        if (m->role==VIEW_ASK && t->answer==VASK_PENDING) {
            t->answer = VASK_DENIED;
            t->by     = "stopped";
            v->topsdirty = 1;  // shown no longer, with messages only
            m->ver++;
        } else if (m->role==VIEW_TOOL && !m->prov &&
                   (t->status==VTOOL_CALLED || t->status==VTOOL_ASKING ||
                    t->status==VTOOL_RUNNING)) {
            t->status = VTOOL_UNKNOWN;
            m->ver++;
        }
    }
    for (iz i = 0; i < v->jobs.len; i++) {
        if (v->jobs[i].status == VJOB_RUNNING) {
            v->jobs[i].status  = VJOB_UNKNOWN;  // its engine took it along
            v->jobs[i].killing = 0;
        }
    }
    fadeprov(v);
    v->queue     = {};
    v->jobsrun   = 0;
    v->busy      = 0;
    v->asks      = 0;
    v->state     = LIVE_CLOSED;
    v->topsdirty = 1;
}


// Documents and layouts, made on demand in the cache

static Doc *msgdoc(View *v, i32 i)
{
    ViewMsg   *m = &v->msgs[i];
    ViewCache *c = v->c;
    if (m->doc && m->docver==m->ver && m->docgen==c->gen) {
        return m->doc;
    }
    if (m->lines) {
        i32 tokoff = (i32)(m->text.data - v->body.data);
        m->doc    = parsesource(&c->arena, m->text, v->toks, tokoff);
        m->docver = m->ver;
        m->docgen = c->gen;
        return m->doc;
    }
    switch (m->role) {
    case VIEW_USER:
        // What the user typed, or a parent's task: markdown, each line
        // break kept, raw HTML shown as written (MD_FLAG_NOHTML)
        m->doc = parsedoc(&c->arena, m->text, &c->memo, 1);
        break;
    case VIEW_ASK:
        m->doc = m->md ? parsedoc(&c->arena, m->text, &c->memo)  // a plan
                       : parseplain(&c->arena, m->text, 0);
        break;
    case VIEW_THINK:
    case VIEW_NOTE:
        m->doc = parseplain(&c->arena, m->text, STYLE_DIM);
        break;
    case VIEW_TOOL:
        if (m->md) {
            m->doc = parsedoc(&c->arena, m->text, &c->memo);
        } else if (m->tool && m->tool->cmd.len) {
            m->doc = parseshell(&c->arena, m->text, m->tool->cmd.len, &c->memo);
        } else {
            m->doc = parseplain(&c->arena, m->text, STYLE_CODE);
        }
        break;
    default:
        m->doc = parsedoc(&c->arena, m->text, &c->memo, 0, m->front);
    }
    m->docver = m->ver;
    m->docgen = c->gen;
    return m->doc;
}

struct Thumb {
    f32 w;
    f32 h;
};

// A screenshot's thumbnail: its image fit in the view's box, aspect
// kept, an image pixel at most a unit. Zero for a row without one.
static Thumb msgthumb(View *v, ViewMsg *m)
{
    Thumb r = {};
    if (m->role!=VIEW_TOOL || m->collapsed || !m->tool->image.len ||
            m->tool->imgw<1 || m->tool->imgh<1 || v->thumbw<1 || v->thumbh<1) {
        return r;
    }
    f32 iw = (f32)m->tool->imgw;
    f32 ih = (f32)m->tool->imgh;
    f32 s  = v->thumbw/iw < v->thumbh/ih ? v->thumbw/iw : v->thumbh/ih;
    s   = s<1 ? s : 1;
    r.w = (f32)(i32)(iw*s + 0.5f);
    r.h = (f32)(i32)(ih*s + 0.5f);
    r.w = r.w<1 ? 1 : r.w;
    r.h = r.h<1 ? 1 : r.h;
    return r;
}

// A user's attached image's thumbnail: fit in a quarter of the box.
static Thumb userthumb(View *v, ViewImage *im)
{
    Thumb r  = {};
    f32   bw = v->thumbw / 2;
    f32   bh = v->thumbh / 2;
    if (im->w<1 || im->h<1) {
        r.w = bh;
        r.h = bh;
        return r;
    }
    f32 iw = (f32)im->w;
    f32 ih = (f32)im->h;
    f32 s  = bw/iw < bh/ih ? bw/iw : bh/ih;
    s   = s<1 ? s : 1;
    r.w = (f32)(i32)(iw*s + 0.5f);
    r.h = (f32)(i32)(ih*s + 0.5f);
    r.w = r.w<1 ? 1 : r.w;
    r.h = r.h<1 ? 1 : r.h;
    return r;
}

struct ThumbAt {
    f32 x, y, w, h;
};

// Where a user message's kth thumbnail goes below it, from its left, in
// rows wrapping at the view's width. For k past the last, y is the
// height of them all.
static ThumbAt userthumbat(View *v, ViewMsg *m, iz k)
{
    ThumbAt r    = {};
    f32     rowh = 0;
    for (iz i = 0; i<=k && i<m->images.len; i++) {
        Thumb t = userthumb(v, &m->images[i]);
        if (r.x>0 && r.x+t.w>v->thumbrow) {
            r.x  = 0;
            r.y += rowh + v->gap;
            rowh = 0;
        }
        if (i == k) {
            r.w = t.w;
            r.h = t.h;
            return r;
        }
        r.x += t.w + v->gap;
        rowh = rowh>t.h ? rowh : t.h;
    }
    r.y += rowh;
    return r;
}

// Below a message's content: an open ask's buttons, or the latest
// rewind's, when it left files alone, or a rewound conversation's Undo,
// or a screenshot's thumbnail, or
// the user's attached images'.
// Whether a task row has its line of progress below its header (ui.cpp,
// taskstats; issue #156): while its subagent works, in the foreground,
// or in the background as its task.live records say.
static b32 taskline(ViewMsg *m)
{
    ViewTool *t = m->tool;
    return m->role==VIEW_TOOL && t->name=="task" &&
           (t->status==VTOOL_RUNNING ||
            (t->status==VTOOL_BACKGROUND && t->kidlive && t->kidbusy));
}

// And whether that line takes a foot of its own: not while the row is
// open with no text, whose empty body line, the row's room below its
// header, it takes instead.
static b32 taskfoot(ViewMsg *m)
{
    return taskline(m) && (m->collapsed || m->text.len);
}

static f32 msgfoot(View *v, ViewMsg *m)
{
    if (taskfoot(m)) {
        return v->head;  // a line of text, as tall as the header's
    }
    if (m->role==VIEW_USER && m->images.len && !m->collapsed) {
        return userthumbat(v, m, m->images.len).y + v->thumbpad;
    }
    b32 ask   = m->role==VIEW_ASK && m->tool->answer==VASK_PENDING;
    b32 force = m->role==VIEW_REWIND && ((m->card->latest && m->card->conflicts) ||
                                         cutundoable(v, m->card));
    if (ask && m->tool->formh>0) {
        return m->tool->formh;
    } else if (ask && m->tool->qs.len) {
        // The questions' form, shown read-only too: until it is measured,
        // a row for each question, option and field
        f32 rows = 2;
        for (iz i = 0; i < m->tool->qs.len; i++) {
            rows += 2 + (f32)m->tool->qs[i].opts.len;
        }
        return rows*v->foot;
    }
    Thumb th  = msgthumb(v, m);
    if (th.h > 0) {
        return th.h + v->thumbpad;
    }
    b32 cont = v->contmsg && m==&v->msgs[v->contmsg-1] && !v->busy;
    force = force && !v->norewind;
    return (ask || force || cont) && !v->readonly ? v->foot : 0;
}

// Lay out message i at the width, updating its height. A collapsed
// or hidden message has no content, but for one showing its tail, laid
// out whole, its height its window's at most.
static MsgLayout *msglayout(View *v, i32 i, Measure *ms, f32 width, f32 scale)
{
    ViewMsg   *m = &v->msgs[i];
    ViewCache *c = v->c;
    width -= msgindent(v, m);
    if (m->tline != taskfoot(m)) {
        m->tline     = !m->tline;  // the foot it is laid out with (msgfoot)
        v->topsdirty = 1;
    }
    b32 imgs = m->doc && m->docgen==c->gen &&  // as last laid out
               (m->doc->images.len || m->doc->charts);
    if (m->layoutver!=m->ver || m->layoutgen!=c->gen || m->layoutw!=width ||
            !m->measured || (imgs && m->layoutimg!=ms->imggen)) {
        if ((m->collapsed && !m->peek) || msghidden(v, m) ||
                (m->role==VIEW_ASK && !m->text.len)) {
            // An ask with no text (questions, which their form shows)
            m->layout = {};
            m->layout.width = width;
        } else {
            Doc     *d  = msgdoc(v, i);
            ImgWhere at = {};
            Measure  mm = msgmeasure(v, i, ms, &at);
            m->layout = layoutmsg(&c->lcache, &c->arena, &mm, d, width, scale);
            v->laidout++;
        }
        m->layoutver = m->ver;
        m->layoutgen = c->gen;
        m->layoutw   = width;
        m->layoutimg = ms->imggen;
        f32 h   = m->layout.h;
        f32 win = peekwin(v, m);
        h = m->collapsed && h>win ? win : h;
        if (!m->measured || m->h!=h) {
            v->topsdirty = 1;
        }
        m->h        = h;
        m->measured = 1;
    }
    return &m->layout;
}

// Height estimate for a message not yet laid out: its lines, plus its
// bytes wrapped at a typical character width, at most a tail's window
// (peekwin) for one showing its tail.
static f32 estimate(ViewMsg *m, f32 width, f32 charw, f32 lineh, f32 peekh)
{
    if ((m->collapsed && !m->peek) || (m->role==VIEW_ASK && !m->text.len)) {
        return 0;
    }
    charw = charw>=1 ? charw : 1;  // a face whose 'n' has no width
    i64 perline = width>charw ? (i64)(width/charw) : 1;
    if (m->lines) {
        // A file's lines: a row each, a chunk's final '\n' ending its
        // last, and more for each line wider than a row, in columns as
        // layout counts code (a code point each, tabs to stops of 4,
        // trailing spaces hanging past the edge), so that it's exact for
        // lines that fit, as all do unwrapped
        if (m->estper != perline) {
            m->estper  = perline;
            m->estrows = 0;
            for (Str rest = m->text;;) {
                Cut c    = cut(rest, '\n');
                i64 col  = 0;
                i64 used = 0;  // columns up to the last non-space
                for (iz i = 0; i < c.head.len;) {
                    i32 cp = utf8decode(c.head, &i);
                    col  = cp=='\t' ? (col/4 + 1)*4 : col+1;
                    used = cp==' ' ? used : col;
                }
                m->estrows += used>perline ? (used+perline-1)/perline : 1;
                if (!c.ok || !c.tail.len) {
                    break;
                }
                rest = c.tail;
            }
        }
        return (f32)m->estrows * lineh;
    }
    i64 lines   = m->nl + 1 + m->text.len/perline;
    f32 h       = (f32)lines * lineh;
    return m->collapsed && h>peekh ? peekh : h;
}

// Recompute message tops if anything moved. Returns the total height.
static f64 viewtops(View *v, f32 width, f32 charw, f32 lineh)
{
    if (v->topsdirty) {
        if (v->brief) {
            briefruns(v);
        }
        f64 y = 0;
        for (iz i = 0; i < v->msgs.len; i++) {
            ViewMsg *m = &v->msgs[i];
            f32      w = width - msgindent(v, m);
            if (!m->measured || m->layoutw!=w) {
                m->measured = 0;
                m->h = estimate(m, w, charw, lineh, peekwin(v, m));
            }
            y += runhead(v, i) ? v->runh : 0;  // its run's line above it
            m->top = y;
            if (!msghidden(v, m)) {
                y += v->extra + m->h + msgfoot(v, m) + v->gap;
            }
        }
        v->topsdirty = 0;
    }
    iz i = v->msgs.len - 1;
    for (; i>=0 && msghidden(v, &v->msgs[i]); i--) {
        if (runhead(v, i)) {
            return v->msgs[i].top - v->gap;  // a closed run's line, last
        }
    }
    if (i < 0) {
        return 0;
    }
    ViewMsg *last = &v->msgs[i];
    return last->top + v->extra + last->h + msgfoot(v, last);
}

// The message at y: the last whose top is at or above it. A hidden one
// shares its top with the next, so only a run of them at the end could
// be last: then the one shown before them, or after if none, or -1.
// The last message whose top is at or above y, hidden or not, else 0.
static i32 viewfindraw(View *v, f64 y)
{
    iz lo = 0, hi = v->msgs.len;
    while (hi-lo > 1) {
        iz mid = lo + (hi - lo)/2;
        if (v->msgs[mid].top <= y) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (i32)lo;
}

static i32 viewfind(View *v, f64 y)
{
    iz lo = 0, hi = v->msgs.len;
    if (!hi) {
        return -1;
    }
    while (hi-lo > 1) {
        iz mid = lo + (hi - lo)/2;
        if (v->msgs[mid].top <= y) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    iz i = lo;
    for (; i>=0 && msghidden(v, &v->msgs[i]); i--) {}
    for (i = i<0 ? lo : i; i<v->msgs.len && msghidden(v, &v->msgs[i]); i++) {}
    return i<v->msgs.len ? (i32)i : -1;
}

// Show or hide a message's content, as the user chose.
static void togglemsg(View *v, i32 i)
{
    ViewMsg *m = &v->msgs[i];
    unhold(m);  // folded already, but showing: it opens
    m->chosen    = 1;
    m->collapsed = !m->collapsed;
    m->peek      = 0;
    m->ver++;
    v->topsdirty = 1;
    v->foldkeep  = 1;
}

// Show a streaming message's tail, as the user chose (Ctrl+click), or
// fold one that shows it. Returns 0 for a message that does not stream,
// which is left alone.
static b32 viewpeek(View *v, i32 i)
{
    ViewMsg *m = &v->msgs[i];
    if (!msglive(v, m)) {
        return 0;
    }
    m->chosen    = 1;
    m->peek      = !(m->collapsed && m->peek);
    m->collapsed = 1;
    m->measured  = 0;
    m->ver++;
    v->topsdirty = 1;
    v->foldkeep  = 1;
    return 1;
}

// The height of a tail's window: a message showing its tail is laid out
// again at the new one.
static void viewpeekh(View *v, f32 h)
{
    if (v->peekh == h) {
        return;
    }
    v->peekh = h;
    for (iz i = 0; i < v->msgs.len; i++) {
        if (v->msgs[i].peek) {
            v->msgs[i].measured = 0;
            v->topsdirty = 1;
        }
    }
}

// Folds that waited (holdfold) and whose moment is past by the clock
// (now, epoch ms) fold, and agent's messages held back (briefto) show. A moment further off than a hold's whole wait is
// another computer's clock, ahead: it is cut to a wait from now. Returns
// the next one's moment, 0 if none waits: perhaps the moment of one a
// click or a setting took over, which costs a frame.
static i64 viewsettle(View *v, i64 now)
{
    if (!v->holdnext || (now<v->holdnext && v->holdnext-now<=FOLD_HOLD)) {
        return v->holdnext;
    }
    v->holdnext = 0;
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->briefto) {
            m->briefto = m->briefto-now>BRIEF_HOLD ? now+BRIEF_HOLD : m->briefto;
            if (now >= m->briefto) {
                m->briefto   = 0;
                v->topsdirty = 1;
            } else {
                v->holdnext = v->holdnext && v->holdnext<m->briefto ? v->holdnext : m->briefto;
            }
        }
        if (!m->holdto) {
            continue;
        }
        m->holdto = m->holdto-now>FOLD_HOLD ? now+FOLD_HOLD : m->holdto;
        if (now >= m->holdto) {
            unhold(m);
            m->peek     = 0;
            m->measured = 0;
            m->ver++;
            v->topsdirty = 1;
        } else {
            v->holdnext = v->holdnext && v->holdnext<m->holdto ? v->holdnext : m->holdto;
        }
    }
    return v->holdnext;
}

// What is at a height in the transcript, as a place in the source that a
// new width keeps: the message there, -1 if none; the source offset its
// line there begins at, -1 in its header, a folded body or its foot; and
// how far below that line's top, or the message's, the height is.
struct Anchor {
    i32 msg;
    i32 off;
    f64 dy;
};

// The anchor at y, with the tops and layouts at the width given, below
// a header line of head.
static Anchor viewanchor(View *v, Measure *ms, f32 width, f32 scale, f32 head, f64 y)
{
    Anchor r = {viewfind(v, y), -1, 0};
    if (r.msg < 0) {
        return r;
    }
    ViewMsg *m = &v->msgs[r.msg];
    r.dy = y - m->top;
    f32 ly = (f32)(r.dy - head);
    if (ly<0 || m->collapsed) {
        return r;
    }
    MsgLayout *ml = msglayout(v, r.msg, ms, width, scale);
    if (ly >= ml->h) {
        return r;
    }
    Doc *d = msgdoc(v, r.msg);
    r.off = msghit(ms, d, ml, 0, ly);
    r.dy  = ly - msgy(d, ml, r.off);
    return r;
}

// The height of an anchor at the width given, its message laid out
// there, with the tops as they are.
static f64 anchory(View *v, Anchor an, Measure *ms, f32 width, f32 scale, f32 head)
{
    ViewMsg *m = &v->msgs[an.msg];
    if (an.off<0 || m->collapsed) {
        return m->top + an.dy;
    }
    MsgLayout *ml = msglayout(v, an.msg, ms, width, scale);
    return m->top + head + msgy(msgdoc(v, an.msg), ml, an.off) + an.dy;
}


// Selection

static b32 posless(Pos a, Pos b)
{
    return a.msg<b.msg || (a.msg==b.msg && a.off<b.off);
}

static b32 poseq(Pos a, Pos b)
{
    return a.msg==b.msg && a.off==b.off;
}

struct Range {
    Pos beg;
    Pos end;
};

// The selected range, ordered. Empty if inactive.
static Range selrange(Sel *s)
{
    Range r = {};
    if (!s->active) {
        return r;
    }
    Pos a = s->anchor, b = s->focus;
    if (s->unit != SEL_CHAR) {
        // Extend by whole units: keep the first unit selected whichever
        // way the focus goes.
        Pos a1 = s->anchor1;
        if (posless(b, a)) {
            r.beg = b;
            r.end = a1;
        } else {
            r.beg = a;
            r.end = posless(b, a1) ? a1 : b;
        }
        return r;
    }
    r.beg = posless(b, a) ? b : a;
    r.end = posless(b, a) ? a : b;
    return r;
}

static b32 selempty(Sel *s)
{
    Range r = selrange(s);
    return poseq(r.beg, r.end);
}

static b32 wordbyte(u8 c)
{
    return alnum(c) || c=='_' || c>=0x80;
}

// The word around an offset: letters, digits, underscores and non-ASCII;
// otherwise the single character there.
static Piece *mathat(Doc *, i32);

static Range wordat(View *v, Pos p)
{
    Str s = v->msgs[p.msg].text;
    Range r = {{p.msg, p.off}, {p.msg, p.off}};
    Piece *pc = v->msgs[p.msg].lines ? 0 : mathat(msgdoc(v, p.msg), p.off);
    if (pc && pieceatomic(pc)) {
        r.beg.off = pc->off;  // a formula drawn is one word
        r.end.off = pc->off + pc->len;
        return r;
    }
    if (p.off>=s.len || !wordbyte(s[p.off])) {
        if (p.off < s.len) {
            iz i = p.off;
            utf8decode(s, &i);
            r.end.off = (i32)i;
        }
        return r;
    }
    i32 b = p.off, e = p.off;
    for (; b>0 && wordbyte(s[b-1]); b--) {}
    for (; e<s.len && wordbyte(s[e]); e++) {}
    // Keep whole UTF-8 sequences: never start on a continuation byte.
    for (; b<p.off && (s[b]&0xc0)==0x80; b++) {}
    r.beg.off = b;
    r.end.off = e;
    return r;
}

// Index of the block holding a source offset, or the one before it.
static i32 blockat(Doc *d, i32 off)
{
    iz lo = 0, hi = d->blocks.len;
    if (!hi) {
        return -1;
    }
    while (hi-lo > 1) {
        iz mid = lo + (hi - lo)/2;
        if (d->blocks[mid].off0 <= off) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (i32)lo;
}

// The formula at source offset off of a document, or null: its piece.
// A hit on a formula's right half is its end (runhit), so one ending at
// off counts too, after one beginning there.
static Piece *mathat(Doc *d, i32 off)
{
    i32 b = d->maths ? blockat(d, off) : -1;
    if (b < 0) {
        return 0;
    }
    DocBlock *k    = &d->blocks[b];
    Piece    *ends = 0;
    for (i32 i = 0; i < k->npiece; i++) {
        Piece *pc = &d->pieces[k->piece0+i];
        if (!(pc->flags & PIECE_MATH)) {
            continue;
        } else if (off>=pc->off && off<pc->off+pc->len) {
            return pc;
        } else if (off == pc->off+pc->len) {
            ends = pc;
        }
    }
    return ends;
}

static Range blockrange(View *v, Pos p)
{
    Range r = {{p.msg, 0}, {p.msg, (i32)v->msgs[p.msg].text.len}};
    Doc  *d = msgdoc(v, p.msg);
    i32   b = blockat(d, p.off);
    if (b >= 0) {
        r.beg.off = d->blocks[b].off0;
        r.end.off = d->blocks[b].off1;
    }
    return r;
}

// Begin a selection at p with the given unit (click, double, triple).
static void selbegin(View *v, Pos p, i32 unit)
{
    Sel *s = &v->sel;
    s->active = 1;
    s->unit   = unit;
    Range r = unit==SEL_WORD  ? wordat(v, p) :
              unit==SEL_BLOCK ? blockrange(v, p) :
              Range{p, p};
    s->anchor  = r.beg;
    s->anchor1 = r.end;
    s->focus   = r.end;
}

// Extend the selection to p, by the selection's unit.
static void selextend(View *v, Pos p)
{
    Sel *s = &v->sel;
    if (!s->active) {
        selbegin(v, p, SEL_CHAR);
        return;
    }
    if (s->unit == SEL_CHAR) {
        s->focus = p;
        return;
    }
    Range r = s->unit==SEL_WORD ? wordat(v, p) : blockrange(v, p);
    s->focus = posless(p, s->anchor) ? r.beg : r.end;
}

static void selall(View *v)
{
    if (!v->msgs.len) {
        return;
    }
    i32 last = (i32)v->msgs.len - 1;
    v->sel.active  = 1;
    v->sel.unit    = SEL_CHAR;
    v->sel.anchor  = {0, 0};
    v->sel.anchor1 = {0, 0};
    v->sel.focus   = {last, (i32)v->msgs[last].text.len};
}


// Copying

// Text a piece contributes to the source range [s, e).
static Str piececlip(Piece *p, i32 s, i32 e)
{
    if (p->flags & PIECE_SYNTH) {
        return p->off>=s && p->off<e ? p->text : Str{};
    } else if (pieceatomic(p)) {
        return p->off<e && p->off+p->len>s ? p->text : Str{};
    }
    i32 b = p->off>s ? p->off : s;
    i32 x = p->off+p->len<e ? p->off+p->len : e;
    if (b >= x) {
        return {};
    }
    return {p->text.data + (b - p->off), x - b};
}

// What goes between two blocks in copied text.
static Str blocksep(DocBlock *prev, DocBlock *b)
{
    if (prev->type==DOC_CELL && b->type==DOC_CELL && prev->table==b->table) {
        return prev->row==b->row ? Str("\t") : Str("\n");
    } else if (b->cont) {
        return "\n";  // past an image, in the text it split
    } else if (b->type==DOC_PLAIN && (prev->type==DOC_PLAIN || prev->type==DOC_CODE)) {
        return "\n";  // lines of output, the first under its command
    } else if (b->type==DOC_ITEM && (prev->type==DOC_ITEM || prev->depth)) {
        return "\n";
    }
    return "\n\n";
}

// What copied text has for a block's own marker, if it has one: a list
// item's, indented by its depth, or a rule.
static void blockmarker(Buf *b, DocBlock *k)
{
    if (k->item) {
        for (i32 n = 1; n < k->depth; n++) print(b, "  ");
        if (k->task) {
            print(b, k->task==2 ? Str("- [x] ") : Str("- [ ] "));
        } else if (k->number < 0) {
            print(b, "- ");
        } else {
            print(b, (i64)k->number);
            print(b, ". ");
        }
    } else if (k->type == DOC_HR) {
        print(b, "---");
    }
}

// The selected part [s, e) of a message as plain text: piece texts, code
// byte-exact, with list markers and block separators restored. A list
// item's marker, which is never drawn selected, goes with more than the
// item (more blocks, or more messages if lone is false): a double click
// on an item's first word copies just the word.
static void copytext(Buf *b, Doc *d, i32 s, i32 e, b32 lone)
{
    DocBlock *prev  = 0;
    iz        mark0 = -1;  // the first block's item marker, if copied
    iz        mark1 = -1;
    i32       nblk  = 0;
    for (iz i = 0; i < d->blocks.len; i++) {
        DocBlock *k = &d->blocks[i];
        if (k->off1<s || k->off0>e) {
            continue;
        }
        iz  before = b->len;
        b32 starts = s<=k->off0 && k->off0<e;  // markers belong to starts
        if (prev) {
            Str sep = blocksep(prev, k);
            if (b->len && b->data[b->len-1]=='\n' && sep.len && sep[0]=='\n') {
                sep = cuthead(sep, 1);  // code already ended its line
            }
            print(b, sep);
        }
        b32 any = 0;
        if ((k->item || k->type==DOC_HR) && starts) {
            iz m = b->len;
            blockmarker(b, k);
            if (!prev && k->item) {
                mark0 = m;
                mark1 = b->len;
            }
            any = 1;
        }
        if (!k->npiece && starts) {
            any = 1;  // an empty line or item
        }
        for (i32 j = 0; j < k->npiece; j++) {
            Str t = piececlip(&d->pieces[k->piece0+j], s, e);
            print(b, t);
            any |= t.len > 0;
        }
        if (!any) {
            b->len = before;  // nothing of this block was selected
            continue;
        }
        prev = k;
        nblk++;
    }
    if (lone && nblk==1 && mark0>=0) {
        iz cut = mark1 - mark0;
        for (iz i = mark1; i < b->len; i++) {
            b->data[i-cut] = b->data[i];
        }
        b->len -= cut;
    }
}

struct Range32 {
    i32 beg;
    i32 end;
};

static i32 linestart(Str s, i32 off)
{
    for (; off>0 && s[off-1]!='\n'; off--) {}
    return off;
}

// The source lines of block i, with a code block's fences.
static Range32 blocklines(Doc *d, iz i)
{
    Str       src = d->src;
    DocBlock *k   = &d->blocks[i];
    Range32   r   = {linestart(src, k->off0), lineend(src, k->off1)};
    if (k->type==DOC_CODE && k->fence) {
        if (k->npiece && r.beg>0) {
            r.beg = linestart(src, r.beg-1);  // the opening fence
        }
        if (k->closed) {
            r.end = k->fence1;  // the closing fence, past blank lines
        }
    }
    return r;
}

// The selected part [s, e) of a message as markdown: the source itself
// within one block, else whole blocks' source lines.
static void copymarkdown(Buf *b, Doc *d, i32 s, i32 e)
{
    Str src = d->src;
    i32 bs  = blockat(d, s);
    i32 be  = blockat(d, e>s ? e-1 : e);
    if (bs<0 || bs==be) {
        print(b, span(src.data+s, src.data+e));
        return;
    }
    Range32 first = blocklines(d, bs);
    Range32 last  = blocklines(d, be);
    i32 beg = first.beg<s ? first.beg : s;
    i32 end = last.end>e ? last.end : e;
    print(b, span(src.data+beg, src.data+end));
}

enum : i32 {
    COPY_TEXT,
    COPY_MARKDOWN,
};

// The selection as text or markdown; messages are separated by a blank
// line.
static Str copysel(View *v, Arena *perm, i32 how)
{
    Range r = selrange(&v->sel);
    if (!v->sel.active || poseq(r.beg, r.end)) {
        return {};
    }
    // What shows: none of a hidden row (rewound away, hidden reasoning,
    // a closed run's work with messages only)
    Buf b(perm, 1<<12);
    b32 any = 0;
    for (i32 i = r.beg.msg; i<=r.end.msg && i<v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (msghidden(v, m)) {
            continue;
        }
        i32  s = i==r.beg.msg ? r.beg.off : 0;
        i32  e = i==r.end.msg ? r.end.off : (i32)m->text.len;
        if (m->lines) {
            // A file's lines: the source bytes exactly, blank lines and
            // all, with chunks, each ending in its '\n', joined as is
            s = s<0 ? 0 : s>m->text.len ? (i32)m->text.len : s;
            e = e<s ? s : e>m->text.len ? (i32)m->text.len : e;
            print(&b, span(m->text.data+s, m->text.data+e));
            continue;
        }
        if (any) {
            print(&b, "\n\n");
        }
        any = 1;
        Doc *d = msgdoc(v, i);
        // Within its text now: a running command's output, or a plan
        // read again, may have replaced it with a shorter one
        i32 n = (i32)d->src.len;
        s = s<0 ? 0 : s>n ? n : s;
        e = e<s ? s : e>n ? n : e;
        if (how == COPY_MARKDOWN) {
            copymarkdown(&b, d, s, e);
        } else {
            copytext(&b, d, s, e, r.beg.msg==r.end.msg);
        }
    }
    return finish(&b);
}


// A code block's code, as selecting the block whole (a triple click)
// copies it: byte for byte, but for its last newline, so that a command
// pasted into a terminal waits for Enter.
static Str copyblock(View *v, Arena *perm, i32 msg, i32 block)
{
    Doc      *d = msgdoc(v, msg);
    DocBlock *k = &d->blocks[block];
    Buf       b(perm, k->off1 - k->off0 + 64);
    copytext(&b, d, k->off0, k->off1, 1);
    return finish(&b);
}


// Searching

enum : i32 {
    FIND_PARSECOST = 4,  // parsing a document, per byte, as bytes searched
};

struct FindHit {
    i32 msg;
    i32 off;
    i32 len;
};

// A message's find hits, in order, and which of them is current, -1
// if none.
struct Marks {
    FindHit *h;
    iz       n;
    iz       cur;
};

// A message as a search last saw it.
struct FindSeen {
    u8 *data;
    iz  len;
    i32 ver;
    b32 hidden;
    b32 folded;
};

struct ViewSearch {
    View            *v;
    Str              q;         // findnorm'd: lowercase ASCII, spaces one
    iz               qmax;
    Arena            hitmem;    // each alone in its arena, to grow in place
    byte            *hitbase;
    Arena            seenmem;
    byte            *seenbase;
    Slice<FindHit>   hits;      // in order
    Slice<FindSeen>  seen;      // the messages searched, in order
    i32              cur;       // the current hit, -1 if none
    iz               hitmax;    // hits kept at most, 0 for no limit
    b32              full;      // hitmax kept, and more found
};

static ViewSearch *newsearch(Arena *perm, Region *hits, Region *seen, iz qmax)
{
    ViewSearch *s = alloc<ViewSearch>(perm);
    s->hitmem   = newarena(hits);
    s->hitbase  = s->hitmem.beg;
    s->seenmem  = newarena(seen);
    s->seenbase = s->seenmem.beg;
    s->q.data   = alloc<u8>(perm, qmax);
    s->qmax     = qmax;
    s->cur      = -1;
    return s;
}

// Text as a search compares it: ASCII lowercase, every run of whitespace
// a single space. A byte at a time, after prev, the byte last kept (0 if
// none): it is normalized in place, and returns whether to keep it.
static b32 findnorm(u8 *c, u8 prev)
{
    if (whitespace(*c)) {
        *c = ' ';
        return prev != ' ';
    }
    *c = lowercase(*c);
    return 1;
}

// A query as a search compares it, findnorm'd into dst, cut at qmax
// bytes of q. Returns its length.
static iz findq(u8 *dst, Str q, iz qmax)
{
    q = q.len>qmax ? takehead(q, qmax) : q;
    iz n = 0;
    for (iz i = 0; i < q.len; i++) {
        u8 c = q[i];
        if (findnorm(&c, n ? dst[n-1] : 0)) {
            dst[n++] = c;
        }
    }
    return n;
}

// Search a view for q from the start, as searchstep goes on to.
static void searchreset(ViewSearch *s, View *v, Str q)
{
    s->q.len      = findq(s->q.data, q, s->qmax);
    s->v          = v;
    s->hitmem.beg = s->hitbase;
    s->seenmem.beg = s->seenbase;
    s->hits       = {};
    s->seen       = {};
    s->cur        = -1;
    s->full       = 0;
}

static FindSeen seenof(View *v, ViewMsg *m)
{
    return {m->text.data, m->text.len, m->ver, msghidden(v, m), m->collapsed};
}

static b32 seeneq(FindSeen a, FindSeen b)
{
    return a.data==b.data && a.len==b.len && a.ver==b.ver &&
           a.hidden==b.hidden && a.folded==b.folded;
}

// A message's text as a search sees it: what it shows, as copied text
// has it (piece texts, list markers, blocks apart), findnorm'd, so that
// text copied from the transcript finds itself however its markdown
// was written. Each byte keeps the source range it came from: one byte
// of source, an entity's whole, or none (at a place) for text made up.
struct FindText {
    u8  *text;
    i32 *beg;
    i32 *end;
    iz   len;
};

static void findput(FindText *f, u8 c, i32 beg, i32 end)
{
    if (findnorm(&c, f->len ? f->text[f->len-1] : 0)) {
        f->text[f->len] = c;
        f->beg[f->len]  = beg;
        f->end[f->len]  = end;
        f->len++;
    }
}

static FindText findtext(Arena *a, Doc *d)
{
    iz cap = 0;
    for (iz i = 0; i < d->blocks.len; i++) {
        cap += 1 + 2*DOC_MAXDEPTH + 16;  // separator and marker, at most
    }
    for (iz i = 0; i < d->pieces.len; i++) {
        cap += d->pieces[i].text.len;
    }
    FindText f = {};
    f.text = alloc<u8>(a, cap);
    f.beg  = alloc<i32>(a, cap);
    f.end  = alloc<i32>(a, cap);
    for (iz i = 0; i < d->blocks.len; i++) {
        DocBlock *k = &d->blocks[i];
        if (i) {
            findput(&f, ' ', k->off0, k->off0);
        }
        u8  mem[2*DOC_MAXDEPTH + 16];
        Buf mb = {};
        mb.data = mem;
        mb.cap  = countof(mem);
        blockmarker(&mb, k);
        for (iz j = 0; j < mb.len; j++) {
            findput(&f, mb.data[j], k->off0, k->off0);
        }
        for (i32 j = 0; j < k->npiece; j++) {
            Piece *p = &d->pieces[k->piece0+j];
            for (iz c = 0; c < p->text.len; c++) {
                if (p->flags & PIECE_SYNTH) {
                    findput(&f, p->text[c], p->off, p->off);
                } else if (pieceatomic(p)) {
                    findput(&f, p->text[c], p->off, p->off+p->len);
                } else {
                    findput(&f, p->text[c], p->off+(i32)c, p->off+(i32)c+1);
                }
            }
        }
    }
    return f;
}

// Bring the hits up to date with the view: searched again from the first
// message that changed, at most about budget bytes of text at a time.
// Only what shows is searched: not hidden reasoning, nor a folded row,
// whose text (reasoning above all) would bury the matches wanted.
// A message is searched in what it shows (findtext), from its document,
// which stays in the cache for the next search, a text typed further,
// and for showing it; one not made yet costs its parse too.
// Past hitmax hits (if not 0) it stops, full, until a message changes.
// Returns whether they are, else it goes on from there next call.
static b32 searchstep(ViewSearch *s, Arena scratch, iz budget)
{
    View *v = s->v;
    iz    n = s->seen.len<v->msgs.len ? s->seen.len : v->msgs.len;
    iz    first = n;
    for (iz i = 0; i < n; i++) {
        if (!seeneq(s->seen[i], seenof(v, &v->msgs[i]))) {
            first = i;
            break;
        }
    }
    if (first < s->seen.len) {
        iz k = s->hits.len;
        for (; k>0 && s->hits[k-1].msg>=first; k--) {}
        s->hits.len = k;
        s->seen.len = first;
        s->cur      = s->cur<k ? s->cur : (i32)k-1;
        s->full     = 0;
    }

    Str q = s->q;
    for (iz i = s->seen.len; i<v->msgs.len && !s->full; i++) {
        if (budget <= 0) {
            return 0;
        }
        ViewMsg *m = &v->msgs[i];
        s->seen = push(&s->seenmem, s->seen, seenof(v, m));
        if (!q.len || msghidden(v, m) || m->collapsed) {
            continue;
        }
        b32 cached = m->doc && m->docver==m->ver && m->docgen==v->c->gen;
        budget -= (cached ? 1 : FIND_PARSECOST)*m->text.len + 1;
        Arena    a = scratch;
        FindText t = findtext(&a, msgdoc(v, (i32)i));
        u8       q0 = q[0];
        for (iz at = 0; at+q.len<=t.len && !s->full; at++) {
            if (t.text[at] != q0) {
                continue;
            }
            iz k = 1;
            for (; k<q.len && t.text[at+k]==q[k]; k++) {}
            if (k==q.len && s->hitmax && s->hits.len==s->hitmax) {
                s->full = 1;
            } else if (k == q.len) {
                i32 beg = t.beg[at];
                i32 end = t.end[at+q.len-1];
                FindHit h = {(i32)i, beg, end>beg ? end-beg : 0};
                s->hits = push(&s->hitmem, s->hits, h);
                at += q.len - 1;
            }
        }
    }
    return 1;
}

// The first of hits in a message at or after an offset, or holding it,
// else the next message's, else hits.len.
static iz hitfrom(Slice<FindHit> hits, i32 msg, i32 off)
{
    iz lo = 0, hi = hits.len;
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        FindHit *h = &hits[mid];
        if (h->msg<msg || (h->msg==msg && h->off+h->len<=off)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// A message's hits, and which of them is current, cur being an index
// into hits, -1 for none.
static Marks hitmarks(Slice<FindHit> hits, iz cur, i32 msg)
{
    iz    lo = hitfrom(hits, msg, 0);
    iz    hi = hitfrom(hits, msg+1, 0);
    Marks r  = {};
    r.h   = hits.data + lo;
    r.n   = hi - lo;
    r.cur = cur>=lo && cur<hi ? cur-lo : -1;
    return r;
}

// The first hit in a message at or after an offset, else the next
// message's, else hits.len.
static iz searchfrom(ViewSearch *s, i32 msg, i32 off)
{
    return hitfrom(s->hits, msg, off);
}


// Comparing views: what two views show as text, for the resync check.

static void viewdump(Buf *b, View *v)
{
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m = &v->msgs[i];
        if (m->prov) {
            continue;
        }
        print(b, (i64)m->role);
        putbyte(b, ' ');
        print(b, m->seq);
        putbyte(b, ' ');
        print(b, m->label);
        if (m->tool) {
            ViewTool *t = m->tool;
            putbyte(b, ' ');
            print(b, t->name);
            putbyte(b, ' ');
            print(b, (i64)t->status);
            putbyte(b, ' ');
            print(b, (i64)t->answer);
            putbyte(b, ' ');
            print(b, t->by);
        }
        putbyte(b, ':');
        print(b, m->text);
        putbyte(b, '\n');
    }
    print(b, "busy ");
    print(b, (i64)v->busy);
    print(b, " lastseq ");
    print(b, v->lastseq);
    print(b, " title ");
    print(b, v->title);
    putbyte(b, '\n');
    for (iz i = 0; i < v->todos.len; i++) {
        print(b, "todo ");
        print(b, (i64)v->todos[i].status);
        putbyte(b, ' ');
        print(b, v->todos[i].content);
        putbyte(b, '\n');
    }
    for (iz i = 0; i < v->jobs.len; i++) {
        print(b, "job ");
        print(b, v->jobs[i].n);
        putbyte(b, ' ');
        print(b, vjobnames[v->jobs[i].status]);
        putbyte(b, '\n');
    }
    for (iz i = 0; i < v->snaps.len; i++) {
        print(b, "snap ");
        print(b, v->snaps[i].name);
        print(b, v->snaps[i].undone ? Str(" undone\n") : Str("\n"));
    }
    for (iz i = 0; i < v->instr.len; i++) {
        print(b, "instructions ");
        print(b, v->instr[i].path);
        putbyte(b, '\n');
    }
}


// Exports

// A fence of backticks longer than any run in s, at least three.
static void exportfence(Buf *b, Str s)
{
    iz n = backticks(s) + 1;
    for (iz i = 0; i < (n>3 ? n : 3); i++) {
        putbyte(b, '`');
    }
}

// The first line of s, trimmed and cut to a summary's length, and
// whether anything was left out.
static Str exportline(Str s, b32 *more)
{
    s = trim(s);
    Cut c = cut(s, '\n');
    Str r = trimright(c.head);
    *more = c.ok;
    if (r.len > VIEW_SUMMARY) {
        iz n = VIEW_SUMMARY;
        for (; n>0 && (r[n]&0xc0)==0x80; n--) {}
        r     = takehead(r, n);
        *more = 1;
    }
    return r;
}

// The transcript as a Markdown document, for an export: the title and
// what the session is, then each message under a heading of who wrote
// it. Reasoning (think), tool calls and asks as a line of their name
// and summary (tools), and under each call its output (output) are left
// out unless asked for. Notes and cards are a line each, in italics.
static void viewexport(Buf *b, View *v, Str sid, b32 think, b32 tools, b32 output)
{
    print(b, "# ");
    print(b, v->title.len ? v->title : Str("Untitled session"));
    print(b, "\n\nSession ");
    print(b, sid);
    if (v->model.len) {
        print(b, ", ");
        print(b, v->model);
    }
    if (v->nofolder) {
        print(b, ", with no folder");
    } else if (v->cwd.len) {
        print(b, ", in ");
        codespan(b, v->cwd);
    }
    putbyte(b, '\n');
    i32 last = -1;
    for (iz i = 0; i < v->msgs.len; i++) {
        ViewMsg *m    = &v->msgs[i];
        b32      more = 0;
        if (m->prov || m->cuts) {
            continue;  // streaming, or rewound out of the conversation
        }
        switch (m->role) {
        case VIEW_USER:
        case VIEW_ASSISTANT:
            if (m->role==VIEW_USER || last!=VIEW_THINK) {
                print(b, "\n## ");
                print(b, m->label.len ? m->label :
                         m->role==VIEW_USER ? Str("You") : agentname(v));
                putbyte(b, '\n');
            }
            putbyte(b, '\n');
            print(b, m->text);
            print(b, m->text.len && m->text[m->text.len-1]=='\n' ? Str("") : Str("\n"));
            for (iz k = 0; k < m->images.len; k++) {
                print(b, k ? Str(" [image]") : Str("\n[image]"));
            }
            print(b, m->images.len ? Str("\n") : Str(""));
            break;
        case VIEW_THINK:
            if (!think || !m->text.len) {
                continue;
            }
            if (last != VIEW_THINK) {
                print(b, "\n## ");
                print(b, agentname(v));
                putbyte(b, '\n');
            }
            print(b, "\n> **Reasoning**\n>\n");
            for (Str rest = m->text; rest.len;) {
                Cut c = cut(rest, '\n');
                print(b, c.head.len ? Str("> ") : Str(">"));
                print(b, c.head);
                putbyte(b, '\n');
                rest = c.tail;
            }
            break;
        case VIEW_TOOL:
        case VIEW_ASK: {
            ViewTool *t = m->tool;
            if (!tools || !t) {
                continue;
            }
            b32 ask = m->role == VIEW_ASK;
            print(b, ask ? Str("\n**Asked: ") : Str("\n**Tool: "));
            print(b, ask ? t->tool : t->name);
            print(b, "**");
            Str what = exportline(ask ? (t->path.len ? t->path : t->detail) : t->summary, &more);
            if (what.len) {
                putbyte(b, ' ');
                codespan(b, what);
                print(b, more ? Str("\xe2\x80\xa6") : Str(""));
            }
            if (ask) {
                print(b, t->trusted                ? Str(" (trusted)") :
                         t->always                 ? Str(" (allowed always)") :
                         t->answer==VASK_ALLOWED ? Str(" (allowed)") :
                         t->answer==VASK_DENIED  ? Str(" (denied)")  : Str(""));
                if (t->note.len && t->by=="user" && !t->qs.len) {
                    print(b, t->answer==VASK_ALLOWED ? Str(", note: ") : Str(", instead: "));
                    Str note = trim(t->note);  // whole, on this line
                    for (iz i = 0; i < note.len; i++) {
                        putbyte(b, note[i]=='\n' ? ' ' : note[i]);
                    }
                }
            } else if (t->status != VTOOL_OK) {
                print(b, " (");
                print(b, vtoolnames[t->status]);
                putbyte(b, ')');
            }
            putbyte(b, '\n');
            Str out = ask ? m->text : cuthead(m->text, t->cmd.len ? t->cmd.len+1 : 0);
            if (output && !ask && t->display.len) {
                putbyte(b, '\n');  // a plugin's display, as Markdown
                print(b, t->display);
                print(b, t->display[t->display.len-1]=='\n' ? Str("") : Str("\n"));
            } else if (output && !ask && out.len) {
                putbyte(b, '\n');
                exportfence(b, out);
                putbyte(b, '\n');
                print(b, out);
                print(b, out[out.len-1]=='\n' ? Str("") : Str("\n"));
                exportfence(b, out);
                putbyte(b, '\n');
            }
        } break;
        default: {
            // Notes, compactions, rewinds: their first line
            Str line = exportline(m->text, &more);
            if (!line.len) {
                continue;
            }
            print(b, "\n_");
            b32 clr = m->role==VIEW_COMPACT && m->card && m->card->why=="plan";
            print(b, m->label.len ? m->label : clr ? Str("Context cleared")
                                             : m->role==VIEW_COMPACT ? Str("Compacted")
                                             : m->role==VIEW_REWIND  ? Str("Rewound")
                                                                     : Str("Note"));
            print(b, ":_ ");
            print(b, line);
            print(b, more ? Str("\xe2\x80\xa6\n") : Str("\n"));
        }
        }
        last = m->role;
    }
}

// Desktop notifications ([ui] notify): the events a list of words names,
// as NOTIFY_* bits, read left to right, each word adding its event and,
// with a leading "-", taking it away again. "none" names nothing, and is
// there so that a list may say so (an empty one means the default).
// Unknown words are left out (config.cpp warns).
enum : u32 {
    NOTIFY_ALLOW = 1<<0,  // an ask waits for an answer
    NOTIFY_DONE  = 1<<1,  // a session stopped by itself
};

static u32 notifyparse(Str words)
{
    u32 r = 0;
    for (Str rest = words; rest.len;) {
        Str w    = cfgnextword(&rest);
        b32 less = w.len>1 && w[0]=='-';
        w = cfglistword(w);
        u32 bit = w=="allow" ? (u32)NOTIFY_ALLOW : w=="done" ? (u32)NOTIFY_DONE : 0;
        r = less ? r&~bit : r|bit;
    }
    return r;
}

// How well a setting matches a Settings search, best first: 1 its key
// is the word, 2 the key starts with it, 3 a part of the key after "_",
// "." or "-" starts with it, 4 the key has it anywhere, 5 its page's
// label (kind, section name or General's heading) has it, 6 its
// description does. Case doesn't count. Every word of the query must
// match, and the weakest match is the rank. 0 is no match, as is an
// empty query.
static i32 cfgfindrank(Str key, Str desc, Str page, Str query)
{
    i32 rank = 0;
    for (Str rest = query; rest.len;) {
        Str w = cfgnextword(&rest);
        if (!w.len) {
            continue;
        }
        i32 r   = 0;
        iz  at  = findfold(key, w);
        if (at < 0) {
            r = findfold(page, w)>=0 ? 5 : findfold(desc, w)>=0 ? 6 : 0;
        } else if (w.len == key.len) {
            r = 1;
        } else if (at == 0) {
            r = 2;
        } else {
            r = 4;
            for (iz i = 1; i+w.len <= key.len; i++) {
                u8 c = key[i-1];
                if ((c=='_' || c=='.' || c=='-') &&
                    equalfold(Str{key.data+i, w.len}, w)) {
                    r = 3;
                    break;
                }
            }
        }
        if (!r) {
            return 0;
        }
        rank = r>rank ? r : rank;
    }
    return rank;
}

// A notification's title for a session: its title, else the one listed
// for it, else its folder's name, else the application's.
static Str toasttitle(Arena *a, View *v, Str listed)
{
    Str dir = v->cwd;
    for (; dir.len>1 && (dir[dir.len-1]=='/' || dir[dir.len-1]=='\\'); dir.len--) {}
    Str t = v->title.len  ? v->title :
            listed.len    ? listed   :
            !v->nofolder  ? basename(dir) : Str{};
    return t.len ? oneline(a, t) : Str("Prospero");
}

// What an ask wants, as its card's header says it (ui.cpp).
static Str askheadline(Arena *a, ViewTool *t)
{
    if (t->kind == "plan") {
        return "Approve the plan?";
    } else if (t->kind == "plan.enter") {
        return "Plan first, changing nothing until you approve?";
    } else if (t->qs.len == 1) {
        return oneline(a, t->qs[0].text);
    } else if (t->qs.len) {
        Buf b(a, 256);
        print(&b, "Questions for you: ");
        for (iz i = 0; i < t->qs.len; i++) {
            print(&b, i ? Str(", ") : Str(""));
            print(&b, t->qs[i].header);
        }
        return oneline(a, finish(&b));
    }
    Buf b(a, 64 + t->tool.len + t->path.len);
    if (t->kind == "mcp.project") {
        print(&b, "Start the MCP servers of ");
        print(&b, t->path);
    } else if (t->kind == "approve") {
        print(&b, "Send credentials to ");
        print(&b, t->path);
    } else {
        print(&b, "Allow ");
        print(&b, t->tool);
        if (t->path.len) {
            print(&b, " ");
            print(&b, t->path);
        }
    }
    print(&b, "?");
    return oneline(a, finish(&b));
}

static Str toastasksbody(Arena *a, i32 pending)
{
    Buf b(a, 64);
    print(&b, (i64)pending);
    print(&b, " requests wait for your answer");
    return finish(&b);
}

// A notification's text for asks that wait where no view shows them, in
// a session shared with phones: how many, or for one, whether a phone may
// allow it too, or why not.
static Str toastwaitbody(Arena *a, i32 pending, b32 allow, Str why)
{
    if (pending > 1) {
        return toastasksbody(a, pending);
    } else if (allow || !why.len) {
        return "Its agent asks for something\nWaiting for you, here or on a mobile device";
    }
    return concat(a, concat(a, "Its agent asks for what a mobile device can't allow: ",
                            oneline(a, why)),
                  "\nWaiting for you");
}

// A notification's text for the asks waiting in a session's tree: one,
// t, from the session named who (a subagent's, else empty), at epoch ms
// now; or how many.
static Str toastaskbody(Arena *a, ViewTool *t, Str who, i32 pending, i64 now)
{
    if (pending > 1) {
        return toastasksbody(a, pending);
    }
    Buf b(a, 512);
    if (who.len) {
        print(&b, who);
        print(&b, ": ");
    }
    print(&b, askheadline(a, t));
    if (!t->deadline) {
        print(&b, "\nWaiting for you");
    } else {
        i64 secs = (t->deadline - now + 999) / 1000;
        b32 q    = t->kind == "question";
        print(&b, q ? Str("\nSkipped in ") : Str("\nDenied in "));
        print(&b, secs>0 ? secs : 0);
        print(&b, q ? Str(" s unless answered") : Str(" s unless allowed"));
    }
    return finish(&b);
}

// A notification's text for a session that stopped by itself (endwhy):
// the first line of its last reply, or why it stopped.
static Str toastdonebody(Arena *a, View *v)
{
    switch (v->endwhy) {
    case END_ERROR:
        return v->enderr.len ? concat(a, "Stopped: ", oneline(a, v->enderr))
                             : Str("Stopped by an error");
    case END_BUDGET:
        return "Stopped at the step budget";
    }
    for (iz i = v->msgs.len-1; i >= 0; i--) {
        ViewMsg *m = &v->msgs[i];
        if (m->role == VIEW_USER) {
            break;  // nothing said since the prompt
        } else if (m->role==VIEW_ASSISTANT && trim(m->text).len) {
            return oneline(a, m->text);
        }
    }
    return "Finished";
}

// s cut in its middle to fit in width, measured in style: whole if it
// fits, else "…" between as much of its head and its tail as fits,
// taken a code point at a time from each end in turn, tail first, as
// what tells a branch or a path from another is as often at its end.
// Empty if not even a code point of each fits around the "…".
static Str midcut(Arena *a, Str s, f32 width, Measure *m, i32 style)
{
    f32 w = 0;
    for (iz i = 0; i < s.len;) {
        w += m->advance(m->ctx, style, utf8decode(s, &i));
    }
    if (w <= width) {
        return s;
    }
    f32 room = width - m->advance(m->ctx, style, 0x2026);
    iz  head = 0;     // s[0, head) kept
    iz  tail = s.len; // and s[tail, len)
    for (b32 back = 1; head < tail; back = !back) {
        iz  at = head;
        i32 cp = back ? utf8prev(s, tail, &at) : utf8decode(s, &at);
        f32 cw = m->advance(m->ctx, style, cp);
        if (cw>room || (back ? at<head : at>tail)) {
            break;
        }
        room -= cw;
        if (back) {
            tail = at;
        } else {
            head = at;
        }
    }
    if (!head || tail==s.len) {
        return {};
    }
    Buf b(a, head + 3 + s.len - tail);
    print(&b, takehead(s, head));
    print(&b, "\xe2\x80\xa6");
    print(&b, cuthead(s, tail));
    return finish(&b);
}

// A session's branch as its engine last read it (git.cpp githead), and
// the GUI's asking for it and for its changes (gitnext).
enum : i32 {
    GITW_UNKNOWN,  // not yet asked
    GITW_NONE,     // not in a repository
    GITW_REPO,
};

struct GitWatch {
    i32 state;     // GITW_*
    Str root;
    Str branch;    // else the whole ref, unless reftable or detached
    Str oid;       // detached at
    Str op;        // in progress: "rebase", "merge", "am", ...
    i64 step;      // its step of steps, if it counts them
    i64 steps;
    b32 detached;
    b32 reftable;  // HEAD names no branch git's files can tell
    b32 stale;     // it may have changed since last asked
    i64 id;        // the request in flight, else 0
    i64 sent;      // when the last went, epoch ms
    i64 statusat;  // no status sooner (gitstatusat)
};

enum : i32 {
    GITASK_NONE,
    GITASK_HEAD,    // the branch
    GITASK_STATUS,  // and the changes
};

enum : i64 {
    GITW_LOST   = 30*1000,  // a request unanswered this long was lost
    GITW_GAP    = 1000,     // the least time between a session's requests
    GITW_MAXGAP = 60*1000,  // the most between its status requests
};

struct GitNext {
    i32 ask;   // GITASK_*
    i64 wake;  // else when to look again, epoch ms, or 0 for no sooner
               // than the next change
};

// What to ask a session's engine as of now (epoch ms): its branch, or
// its changes too (status) while the Changes pane shows it. Only once
// they may have changed (stale), with its own last request answered or
// lost, once a second at most, and with no status in flight for
// another session (busy: when that one went, else 0). A status waits
// out the gap its last one asked for (statusat) only if the pane has
// that one to show meanwhile (have).
static GitNext gitnext(GitWatch *w, b32 status, b32 have, i64 busy, i64 now)
{
    GitNext r = {};
    if (!w->stale) {
        return r;
    }
    i64 at = w->sent + GITW_GAP;
    if (w->id) {
        at = at>w->sent+GITW_LOST ? at : w->sent+GITW_LOST;
    }
    if (status && have) {
        at = at>w->statusat ? at : w->statusat;
    }
    if (status && busy) {
        at = at>busy+GITW_LOST ? at : busy+GITW_LOST;
    }
    if (now < at) {
        r.wake = at;
    } else {
        r.ask = status ? GITASK_STATUS : GITASK_HEAD;
    }
    return r;
}

// When a session may ask for its changes again after a reply to the
// request sent at sent: five times what git took (ms) later, from 1 s
// to 60 s, or 60 s after a failure, which asking again soon won't fix.
static i64 gitstatusat(i64 sent, i64 ms, b32 ok)
{
    i64 gap = ok ? 5*ms : GITW_MAXGAP;
    gap = gap<GITW_GAP ? GITW_GAP : gap>GITW_MAXGAP ? GITW_MAXGAP : gap;
    return sent + gap;
}
