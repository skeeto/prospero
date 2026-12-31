// Plugins: WebAssembly modules that Swashm runs, as plugins/prospero.h
// describes them to their authors
//
// This file is the host, apart from the engine: loading a module and
// checking it against the ABI, an instance of it in a store of its own,
// the imports it calls, the calls made to it, and its log. The engine
// (engine.cpp, "Plugins") configures plugins, hands them jobs, and runs
// them a slice at a time on its own thread (plugstep), so that a plugin
// computing for long never stops it: a call goes on at the engine's next
// pass until its fuel or its deadline runs out.
//
// Memory. A plugin's own arena holds its settings, its log and its
// module. An instance is a store, in a region sized by Swashm's bounds
// (plugsize), plus its linear memories, each a reservation of its own
// committed as it grows (plugalloc), so that calls never take region:
// a store's region use stays fixed once its instance exists. A failed
// call discards its instance, region and memories with it, and the next
// call gets a new one, initialized again.
//
// Waiting. An import that waits (sleep, the files') sets the plugin's
// wait (PlugWait) and returns SWASHM_YIELDED, which stops the call where
// it is; a file's work goes to the plugins' pool of file workers
// (PlugFs, fswork.cpp), so that a dead mount never stops the engine.
// When the work ends, the call is resumed, and Swashm calls the import
// again, which finds its wait over and returns the result. A call's fuel
// is renewed after each wait. Every call but fini has a deadline, at
// which it is cancelled: its wait ends with PROSPERO_ECANCELED, as every
// import after it does at once, and it has at most PLUG_CANCELFUEL more
// to return, keeping its instance if it does.
//
// Records. The protocol records a plugin takes (prospero_on_record) wait
// in a ring of their own, past which they are dropped and counted; a
// tool call to judge, or a codec call, goes ahead of them.
//
// Codecs. A search kind's encode and decode are jobs as judgments are,
// in the same queue, but they may not wait, and their result has the
// handler's return value and the reply's body (PlugResult).
//
// Skills. The text of a skill is a call of its own (prospero_skill), run
// in a worker as a tool's call is, in the same queue, but it may do for
// the agent only what a judgment may.
//
// The agent's authority. A tool call, a judgment of one, or a skill's
// call may act for the session it is about (agent_*): each such request
// waits for the engine to serve it, as the agent's own tools would
// (PW_AGENT), which may ask the user first for a tool's call, its time
// stopped while it asks. A record's call may also leave a notice for a
// session's agent, and it or a tool's call read a session's background
// job's output, or ask for a compaction of the session's context:
// requests the engine serves the same way, for the session they name.
//
// The service. A plugin's own work (prospero_service) is a call made for
// no one, again and again while the plugin is on, in an instance kept for
// it, so that it may wait on the network and hold up nothing else. It may
// leave any session's agent a notice ("Its service", plugserved).
//
// Debugging. A plugin loaded for debugging (PlugConf.debug) stops at its
// breakpoints, steps and traps (plughook, by plugdebug.cpp's rules): its
// call suspends as it does in an import that waits, and none of its
// instances runs until it goes on (plugheld, plugunhalt). Meanwhile, and
// for as long as it is debugged, no call of its has a limit but those
// cancelled, and its tool calls run one at a time (plugmaygive).
//
// Connections. A plugin's TCP connections (net_*) belong to its instance,
// not to a call: what comes between two calls is kept for the next, and
// they end with the instance (plugdiscard). Each has a number among WASI's
// descriptors, by which a C library's or a runtime's own calls take it.
//
// Every import of prospero.h is provided, and WASI preview 1's
// (plugwasi): a module importing another is refused, its problem naming
// the import.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    PLUG_PASS,      // the verdicts of prospero_on_tool_call
    PLUG_ALLOW,
    PLUG_DENY,
    PLUG_ASK,
};


// Errors the imports return, as prospero.h numbers them.
enum : i32 {
    PLUG_EFAIL     =  -1,
    PLUG_ENOTFOUND =  -2,
    PLUG_EEXIST    =  -3,
    PLUG_EDENIED   =  -4,
    PLUG_ETYPE     =  -5,
    PLUG_EINVAL    =  -6,
    PLUG_ELIMIT    =  -7,
    PLUG_EIO       =  -8,
    PLUG_ETIMEOUT  =  -9,
    PLUG_ECANCELED = -10,
    PLUG_EBADCALL  = -11,
};

enum : i32 {
    PLUGIN_OFF,     // enabled = no
    PLUGIN_ON,      // loaded, or loading: its calls are made
    PLUGIN_FAILED,  // not loaded, or its init failed or declined: problem
    PLUGIN_FETCHING,// a delivered one's module coming: its calls wait
};

static Str plugstates[] = {"off", "on", "failed", "fetching"};

// Log levels, prospero.h's, and Prospero's own lines.
enum : i32 {
    PLOG_DEBUG,
    PLOG_INFO,
    PLOG_WARN,
    PLOG_ERROR,
    PLOG_HOST,
};

static Str ploglevels[] = {"debug", "info", "warn", "error", "prospero"};

enum : i64 {
    PLUG_WASMMAX   = 16 << 20,  // a module's bytes
    PLUG_SLICE     = 1 << 20,   // fuel a call runs on between engine passes
    PLUG_FINIFUEL  = 1 << 20,   // prospero_fini's budget
    PLUG_INITTIMES = 10,        // init's budget, in calls' budgets
    PLUG_STACK     = 256 << 10, // an exec's value stack, in bytes
    PLUG_FRAMES    = 4096,      // and its call frames
    PLUG_HEADROOM  = 256 << 10, // a store's region past Swashm's bound
    PLUG_REPLYMAX  = 64 << 10,  // a reply's bytes
    PLUG_BODYMAX   = 16 << 20,  // a reply body's bytes
    PLUG_LINEMAX   = 1024,      // a log line's bytes, past which it's cut
    PLUG_LINES     = 256,       // log lines kept in memory
    PLUG_LINESPER  = 50,        // lines a plugin may log in a second
    PLUG_LOGMAX    = 8 << 20,   // its log file's bytes
    PLUG_JOBSMAX   = 64,        // calls waiting for a plugin
    PLUG_MEMS      = 8,         // an instance's linear memories
    PLUG_TICKS     = 1000000,   // os_ticks in a second
    PLUG_CANCELFUEL = 1 << 20,  // fuel a cancelled call has left at most
    PLUG_NOLIMIT   = (i64)1 << 62,  // fuel of a call being debugged
    PLUG_FSMAX     = 16 << 20,  // bytes a file import reads or writes a call
    PLUG_LISTMAX   = 16384,     // entries fs_list gives
    PLUG_RECRING   = 8 << 20,   // bytes of records waiting
    PLUG_RECORDS   = 1024,      // and records
    PLUG_WORKERS   = sizeof(void *)==8 ? 4 : 1,  // instances for tool calls,
                                                 // and skills'
    PLUG_SERVICE   = 1 + PLUG_WORKERS,  // the instance for its service, the last
    PLUG_SLOTS     = 1 + PLUG_SERVICE,
    PLUG_TOOLS     = 64,        // plugins' tools one session offers
    PLUG_IDLE      = 60 * 1000000,  // os_ticks a worker idles before it goes
    PLUG_SVFUEL    = 60,        // fuel of a call of its service in all, in budgets
    PLUG_SVREQS    = 100,       // and the HTTP requests it may send, with the
                                // connections it may open
    PLUG_SVLONG    = 60 * 1000000,   // os_ticks after which failing starts over
    PLUG_SVPAUSE   = 300 * 1000000,  // its longest pause while it fails
    PLUG_SVWHY     = 300,       // bytes kept of why it failed
    PLUG_HANDLES   = 8,         // HTTP handles a call may have open
    PLUG_HTTPREQ   = 1 << 20,   // an http_open request's JSON, at most
    PLUG_HTTPHEAD  = 1 << 20,   // a handle's room for its request's line and head
    PLUG_HTTPBUF   = 16 << 20,  // a response's body held unread, at most
    PLUG_CONNECTMS = 15000,     // a request's time to connect
    PLUG_CONNS     = 8,         // connections an instance may have open
    PLUG_FILES     = 64,        // files and folders it may have open (WASI), with these,
    PLUG_FOLDERS   = 128,       // besides those it finds open, these at most
    PLUG_FDS       = 3 + PLUG_FOLDERS + PLUG_FILES,
    PLUG_AHEAD     = 64 << 10,  // bytes read of one at least, kept for the next read
    PLUG_NETBUF    = 64 << 10,  // what one holds unread, past which its server waits
    PLUG_NETNAME   = 512,       // its room for its host and port, as logged
    PLUG_NETOWED   = 4 << 10,   // bytes read before it is told that they are
    PLUG_NETDROP   = 4 << 20,   // bytes dropped of one shut down for reading, past
                                // which its server waits too
    PLUG_NETWRITE  = 16 << 20,  // bytes a write may have
    PLUG_NETLINGER = 5 * 1000000,   // os_ticks one that closes waits for a write
    PLUG_SECRETS   = 32,        // secret settings, at most
    PLUG_GIFTMAX   = 8 << 20,   // a delivered module's bytes, as a relayed
                                // response holds them (RELAY_HOLD)

    // Address space, of which a 32-bit process has little: Windows XP
    // gives it 2 GiB, for its sessions too (96 MiB each) and in pieces.
    // There a plugin takes about 130 MiB, and 115 more while a worker
    // runs, or for good if it works by itself (prospero_service), or each
    // half as much again with a GC heap; one turned off takes PLUG_PERM
    // alone.
    PLUG_PERM      = (sizeof(void *)==8 ? 64 : 16) << 20,    // its own arena
    PLUG_WORK      = (sizeof(void *)==8 ? 1024 : 48) << 20,  // an instance's (work)
    PLUG_MEMORY    = (sizeof(void *)==8 ? 256 : 64) << 20,   // [plugin] memory unset,
    PLUG_MEMORYMAX = (i64)(sizeof(void *)==8 ? 4096 : 512) << 20,  // and at most
};

// Configuration, as the engine reads it from [plugin NAME].
struct PlugConf {
    Str        path;     // the module, absolute
    Str        config;   // init's config, a JSON object of strings
    Str        datadir;  // its own directory, normalized
    Str        logpath;  // its log file, null for none
    Str        lockpath; // its service's lock, null where that isn't called
    i64        lockevery;   // os_ticks between tries for it
    Slice<Str> read;     // directories granted, to read, normalized
    Slice<Str> write;    // and to write
    i64        fuel;     // a call's budget
    i64        timeout;  // a call's, in microseconds (os_ticks)
    i64        tooltimeout;  // a tool call's
    i64        memory;   // bytes of linear memory, at most
    Slice<Str> hosts;    // it declares, all that its requests may reach
                         //   from another machine (cfgplugreach)
    Slice<Str> secretnames;   // its settings of type secret, PLUG_SECRETS at most
    Slice<Str> secretvalues;  // and their values, empty if unset
    u32        secretset;     // which are set, secretnames[i] as bit i
    b32        enabled;
    b32        debug;         // to be loaded for debugging, which is no setting

    // A delivered plugin's, a connected computer's: null sha for one of
    // the user's own. Its secrets' values stay with the computer, which
    // fills its requests and makes them.
    Str        sha;      // its module's SHA-256 in hex, checked as it loads
    Str        from;     // the computer
    Str        manifest; // as offered: what it judges while it's fetched
    b32        judge;    // as offered: it judges calls, and takes records
    b32        observe;
    b32        net;      // its requests may go out
};

struct PlugLine {
    i64 seq;
    i64 ms;         // os_time
    i32 level;
    i32 len;
    u8  text[PLUG_LINEMAX];
};

// A call waiting for the plugin, made by the engine for someone: who
// and serial say whom its result is for (the engine's session and call).
enum : i32 {
    PJ_JUDGE = 1,   // prospero_on_tool_call
    PJ_SEARCHENC,   // prospero_search_encode
    PJ_SEARCHDEC,   // prospero_search_decode
    PJ_TOOL,        // prospero_tool, in a worker
    PJ_SKILL,       // prospero_skill, likewise
};

// Whether a kind of call takes a worker, and a tool call's time.
static b32 plugworks(i32 kind)
{
    return kind==PJ_TOOL || kind==PJ_SKILL;
}

struct PlugJob {
    PlugJob *next;
    i32      kind;
    i64      deadline;  // os_ticks, 0 for none
    Str      input;
    Str      body;      // the submitter's, kept until the job ends or is forgotten
    Str      who;
    i64      serial;
    Region  *region;    // its own, which it lives in
    b32      own;       // the user's own, run from the debugger (debughost.cpp):
                        // no session waits for it, though it acts for who
};

struct PlugResult {
    i32 verdict;    // PJ_JUDGE: PLUG_*, PLUG_ASK when failed
    Str reply;
    Str why;        // failed: why, else null
    b32 late;       // failed at its deadline
    i32 code;       // a codec's, a tool's or a skill's: the handler's return
    Str body;       // and the reply's body, for the done callback only
    Str display;    // a tool's: what the user sees in its row (Markdown)
    i64 fuel;       // what the call spent,
    i64 busy;       // and the µs it ran
};

struct PlugFile;
struct PlugConn;

// An instance, in a store of its own.
struct PlugInst {
    Os              *os;
    Region          *region;  // the store's
    swashm_Store    *store;
    swashm_Exec     *exec;
    swashm_Instance *inst;
    Region          *mems[PLUG_MEMS];
    i32              nmems;
    Region          *cage;    // the GC heap's (plugcage), or null
    i64              noroom;  // a memory's or the cage's bytes, not to be had

    // WASI's descriptors, by number, null where none is open: 0 to 2 are the
    // terminal's meanwhile
    PlugFile        *fds[PLUG_FDS];
    b32              folders; // those it finds open are there (plugpreopen),
    b32              roots;   // and also those in "/", or it has no use of them
};

// What runs in the instance, one at a time.
enum : i32 {
    PH_NONE,
    PH_START,       // the start function, under swashm_instantiate
    PH_INITIALIZE,  // _initialize
    PH_INIT,        // prospero_init
    PH_JOB,         // a judgment or codec call (Plugin.job)
    PH_RECORD,      // a record
    PH_SERVICE,     // its service's
    PH_FINI,        // prospero_fini, which may not wait
};

// What the call running waits for, in an import that waits.
enum : i32 {
    PW_NONE,
    PW_SLEEP,       // until
    PW_FILE,        // the plugins' pool's job, by its id
    PW_HTTP,        // a handle's head (http_open) or more of its body
    PW_NET,         // a connection (PN_*)
    PW_AGENT,       // the engine, acting for the agent: its request (PlugAgent)
};

// What it waits for of a connection.
enum : i32 {
    PN_NONE,
    PN_OPEN,        // to be up, with TLS if asked for
    PN_TLS,         // its TLS, begun later
    PN_READ,        // some bytes
    PN_LINE,        // a line, or as many bytes as it takes (want)
    PN_WRITE,       // what it writes to be out
    PN_DRAIN,       // what an earlier write left to be sent to be out
    PN_POLL,        // any of those with polls to be ready for them
};

struct PlugWait {
    i32     kind;
    b32     done;    // over: result (and out) say how
    i64     until;   // PW_SLEEP: os_ticks; PW_NET: its own limit, 0 for none
    i64     since;   // WASI's poll: when it began, in os_ticks
    i64     job;     // PW_FILE, PW_AGENT: its id; PW_HTTP, PW_NET: the handle
    i32     op;      // PW_NET: PN_*
    i32     want;    // PN_READ: the bytes that end it; PN_LINE: without a newline
    Region *region;  // PW_FILE: the job's, the plugin's to release, if not
                     // null; PW_AGENT: the request's, the PlugAgent first
    i32     result;  // done: the import's result
    Str     out;     // done: bytes for the guest, in region
};

// The plugins' pool of file workers, the engine's, made at its first
// job, and what makes it.
struct PlugFs {
    FsPool  *pool;
    i64      serial;  // the jobs' ids
    Os      *os;
    Arena   *perm;    // the pool's
    Mailbox *done;    // its completions', null for none (tests: inline)
    u32      type;    // and their record type

    i64       writes;   // jobs over that changed a file, and the agent's writes
    PlugFile *closing;  // no one's any more, to be closed by a job (plugfilesclose),
    b32       closer;   // of which one is out
    b32       reclose;  // another job ended meanwhile: those it leaves are due again
};

// A file or folder that an instance has open, by a number of WASI's
// (PlugInst.fds), in a region of its own, which outlives the instance
// while a job is out on it. A folder is but its path, looked up again in
// each call; a file is open on the platform. A connection's is in its
// PlugConn, with nothing here but its flags and rights.
struct PlugFile {
    PlugConn *conn;     // null for a file or a folder
    Region   *region;
    PlugFile *next;     // among those closing
    i32       refs;     // its number, and a job out on it
    b32       busy;     // one is, a worker using fd meanwhile
    b32       dir;
    iz        fd;       // the platform's (os_fileopen), -1 for none
    Str       path;     // normalized, as it was opened
    Str       name;     // for one that was open from the start: its name
    i64       pos;
    i32       flags;    // WASI_APPEND and the rest of its flags
    u64       rights;   // what may be done with it, and with what is opened
    u64       inherit;  // in it (WASI_RIGHT*)

    // A file's bytes read ahead, PLUG_AHEAD at most, as they were with
    // PlugFs.writes and PlugSlot.epoch at these numbers
    u8       *ahead;
    iz        aheadlen;
    i64       aheadat;
    b32       aheadend;  // the file ended there
    i64       writes;
    i64       epoch;

    Region   *names;     // a folder's list as it was last read (PlugNames)
};

// The engine's, for plugins' requests and connections: its mailbox, and
// their ids, each (u64)1<<62 | serial, by which the engine knows their
// records. The agent's requests (PlugAgent) take their ids from the same
// serial.
struct PlugNet {
    Mailbox *mbox;    // null: no network
    u64      serial;
    Str      test;    // PROSPERO_TEST_WEB's server, else null (webtestat)

    // The engine's, for requests through a connected computer instead
    // (relay://): a delivered plugin's, and the agent's reads where its
    // web_fetch reads through one. relay opens one, as os_http would,
    // for the session sid if any, or returns null; stop cancels and
    // frees it, and free frees it once it ended.
    void    *ctx;
    void   *(*relay)(void *ctx, HttpReq *r, Str sid, Arena scratch);
    void    (*stop)(void *ctx, void *h);
    void    (*free)(void *ctx, void *h);
};

// How a plugin's request goes: out from here, through a connected
// computer as web_fetch reads (relay://fetch), or through the computer
// that delivered the plugin, which fills its secrets (relay://plugin).
enum : i32 {
    PH_DIRECT,
    PH_FETCH,
    PH_PLUGIN,
};

// An HTTP request a call made (http_open), and its response as it comes
// (plughttprecord), in a region of its own: the room for the request's
// line and the response's head, then the body held until read.
struct PlugHttp {
    u64     id;        // its request's: 0 for a free handle
    void   *os;        // its request, null once it ended or was stopped:
    i32     via;       //   an Http, or the engine's through a computer (PH_*)
    Str     sid;       // the session its relayed reads are for
    Region *region;
    iz      top;       // bytes kept in the head's room
    Str     show;      // the request as logged: method and URL, secrets as {{NAME}}
    i32     status;    // 0 until the head arrives
    Str     head;      // http_head's JSON
    u8     *buf;       // the body held: [off, len) unread, its last pend held back
    iz      off;
    iz      len;
    iz      pend;
    b32     ended;     // no more comes: err says how it ended
    i32     err;       // 0, or an import's error, once what's held is read
    i64     deadline;  // os_ticks its timeout ends, 0 for none
    b32     agent;     // agent_http_open's, which follows a redirect on its host:
    Str     url;       // its URL now, in the head's room
    Str     headers;   // what each of its requests sends, likewise
    i32     hops;      // redirects followed
};

// prospero_net_open's flags, and prospero_net_write's.
enum : i32 {
    PLUG_TLS    = 1,
    PLUG_PLAIN  = 2,
    PLUG_FILL   = 1,
    PLUG_BASE64 = 2,
};

// A plugin's TCP connection (net_open), in a region of its own: its name,
// then what came and isn't read. Its records come by id (plugnetrecord),
// in a call or between two.
struct PlugConn {
    u64     id;      // its records': 0 for a free one
    i32     fd;      // its handle, a number among the instance's descriptors
    PlugFile file;   // what has that number (PlugInst.fds)
    Net    *os;      // null once it ended
    Region *region;
    Str     show;    // HOST:PORT, as logged
    b32     plain;   // opened as one that never has TLS (PLUG_PLAIN)
    b32     up;      // it is there, with TLS if that was asked for at first
    b32     wants;   // TLS was asked for, at first or later,
    b32     tls;     // and it has it
    b32     sending; // the platform has bytes to send, and takes no others
    b32     cutoff;  // a write was cut off, so it takes no more
    b32     shut;    // it was shut down for writing (WASI's sock_shutdown),
    b32     deaf;    // and for reading: what comes is dropped
    i32     polls;   // PN_POLL: what is waited for of it (POLL_*)
    b32     ended;   // no more comes: err says how it ended
    i32     err;     // 0, or an import's error, once what's held is read
    u8     *buf;     // PLUG_NETBUF bytes: [off, len) came and isn't read
    iz      off;
    iz      len;
    i64     owed;    // bytes read whose room it hasn't been given back
    i64     dropped; // bytes that came once it was deaf
};

// What a connection may be ready for.
enum : i32 {
    POLL_READ  = 1 << 0,
    POLL_WRITE = 1 << 1,
};

// An instance, and the call running in it: the plugin's main instance,
// which takes every call but its tools' and skills', a worker, which
// takes those (plugworks), or its service's. Its imports get it as their
// user pointer.
enum : i32 {
    PR_MAIN,
    PR_WORKER,
    PR_SERVICE,
};

static Str plugroles[] = {"main", "worker", "service"};  // as init has them

struct Plugin;
struct PlugAbi;

struct PlugSlot {
    Plugin        *p;
    i32            role;        // PR_*
    PlugInst      *inst;
    b32            ready;       // initialized
    i32            phase;
    i64            budget;      // fuel until the call's next wait
    i64            spent;       // of it
    i64            callbudget;  // the call's, renewed at each wait
    i64            callfuel;    // what the call spent, every step and wait
    i64            busy;        // os_ticks it computed, the waits between slices left out
    i64            need;        // fuel the stopped step needs
    i64            deadline;    // the call's, in os_ticks; 0 for none (fini)
    b32            paused;      // its time stopped, as the user is asked (plugpause)
    i64            pausedat;    // since then, in os_ticks
    b32            cancel;      // cancelled: its imports return ECANCELED
    b32            late;        // cancelled at its deadline
    PlugWait       wait;        // what it waits for, in an import
    i64            epoch;       // counts its calls, and their waits but for
                                // files, in which others may change those
    PlugJob       *job;         // PH_JOB: whose call, null once no one waits
    i32            jobkind;     // PH_JOB: the call's kind, PJ_*
    swashm_Val     result;
    Region        *workregion;  // a call's input and its imports' work
    Arena          work;
    Str            input;
    Str            body;
    u8            *reply;       // PLUG_REPLYMAX bytes
    iz             replylen;
    u8            *display;     // a tool's display, PLUG_REPLYMAX bytes
    iz             displaylen;  //   (a worker's only)
    u8            *rbody;       // the reply's body, in work
    iz             rbodylen;
    iz             rbodycap;
    i64            initfuel;    // its latest initialization's, all its steps
    i64            initbusy;
    i64            idle;        // a worker's: os_ticks it went idle
    i32            requests;    // the call's to HTTP, sent, and connections
    PlugHttp       http[PLUG_HANDLES];  // the call's, handle i+1 as http[i]
    PlugConn       conns[PLUG_CONNS];   // the instance's
    u8            *stdio;       // WASI's descriptors 1 and 2: the lines they
                                // began, PLUG_LINEMAX bytes each, from perm
    i32            stdiolen[2];
    b32            exited;      // the call ended in WASI's proc_exit
    u32            exitcode;    // with this code

    // Debugged
    i64            limit;       // the call's fuel between waits, were it not
    b32            overlimit;   // it spent more, as its log says once
    DbgStep        step;        // its step under way,
    i64            stepsites[2];  // the sites marked for it, 0 for none
    i32            stephow;       // how it goes on (SWASHM_STEP_*)
    b32            stepleft;      // it is to leave an inlined call, whose
                                  // places aren't marked any more
    DbgPoint       once;        // the line it is to run to
    b32            starting;    // its instance is to be marked at its first site
    b32            ended;       // it trapped: it ends as it goes on, and why
    iz             whylen;
    u8             why[DBG_WHY];
    b32            halted;      // it has stopped before
    b32            toend;       // to be ended, as asked (plugend)
};

// A record waiting, in the ring.
struct PlugRec {
    i64 off;        // where, counting every wrap
    i32 len;
    i32 ev;
    i64 dropped;    // dropped just before it
};

// A plugin's set of record kinds, a bit for each EV_*.
struct RecMask {
    u64 bits[2];
};
static_assert(EV_COUNT <= 128);

static void recadd(RecMask *m, i32 ev)
{
    m->bits[ev>>6] |= (u64)1 << (ev & 63);
}

static b32 rechas(RecMask *m, i32 ev)
{
    return m->bits[ev>>6]>>(ev & 63) & 1;
}

static b32 recany(RecMask *m)
{
    return (m->bits[0] | m->bits[1]) != 0;
}

struct Plugin {
    Plugin        *next;
    Plugin        *succ;        // a new module or settings loading to replace it
    Plugin        *logto;       // a successor's: the plugin it logs to
    Os            *os;
    Region        *region;      // its own arena's
    Arena          perm;
    Str            name;
    PlugConf       conf;
    u64            sum;         // of what it was loaded from (plugsum)
    i32            state;
    Str            problem;     // PLUGIN_FAILED: why, in perm
    i64            loads;       // times loaded, for problems' arenas

    // The module, in its own region
    Region        *modregion;
    swashm_Module *module;
    PlugAbi      **abi;         // each import's, in plugabi or plugwasi
    iz             nimports;
    iz             storebytes;  // an instance's region
    Slice<Str>     tools;       // the manifest's tool_calls, in modperm
    b32            alltools;    // it had none: every tool
    Arena          modperm;     // the rest of its region, as it loads
    Slice<Str>     kinds;       // the manifest's search kinds, in modperm
    Slice<Str>     toolnames;   // the manifest's tools, in modperm
    Slice<Str>     skillnames;  // and its skills
    b32            hasjudge;
    b32            hasrecord;   // it exports prospero_on_record
    b32            hassearch;   // and both search codec handlers
    b32            hastool;     // and prospero_tool
    b32            hasskill;    // and prospero_skill
    b32            hasservice;  // and prospero_service
    RecMask        recmask;     // the records it takes, by EV kind
    b32            usesfiles;   // it imports fs_*
    b32            usessleep;   // and sleep
    b32            usesnet;     // and http_open
    b32            usesconns;   // and net_*
    b32            usesagentfs; // and agent_fs_*
    b32            usesagentweb;  // and agent_http_open
    b32            usesnotify;  // and notify
    b32            usesjobs;    // and job_read
    b32            usescompact; // and compact
    b32            usesdisplay; // and display
    b32            useswasi;    // and WASI
    b32            typed;       // an import's type needs swashm_importtype

    // Its code, and the source lines of it (lineinfo.cpp): read as first
    // asked for after a load (pluglines), in a region of their own
    Stat            file;       // the module's, as it was loaded
    LineCode        code;
    Slice<LineFunc> funcs;      // in modperm
    Region         *lineregion;
    LineInfo        src;
    b32             srcread;
    Str             srcsaid;    // why there are none, as its log last said
    b32             mapped;     // they are a source map's, and which one's:
    Str             mapurl;     // what the module says of it, in modperm
    Stat            mapfile;    // the file read, if any
    b32             srcown;     // some of it are its own code's

    // Loaded for debugging: where its statements begin, in a region of
    // their own, its breakpoints, and its stop. Its debugging's state is
    // the engine's, null if it has never been
    PlugDebug      *dbg;
    Region         *placeregion;
    Slice<DbgPlace> places;
    Slice<DbgScope> scopes;
    Region         *varregion;
    DwInfo          vars;       // its functions and variables (dwarfvars.cpp)
    DbgPoint       *points;     // DBG_BREAKS, and as many to replace them
    i32             npoints;
    i64             pointsat;   // dbg->changes that they heed
    PlugHalt        halt;

    // Its instances: the main one (slots[0]), then the workers, then its
    // service's (PLUG_SERVICE)
    PlugSlot       slots[PLUG_SLOTS];
    PlugFs        *fs;          // the engine's, for the files' imports
    PlugNet       *net;         // and for HTTP's and connections'
    b32            eager;       // make an instance now, not at a job

    // Its service: when it is called next, and how it has gone
    b32            begun;       // the main instance has been ready, and it
                                // isn't being unloaded
    iz             svlock;      // its lock, -1 without it
    i64            svlockat;    // os_ticks to try for that again
    b32            svelse;      // the last try failed: another engine has it,
                                // or it can't be had at all
    b32            svsaid;      // its log says that it is called
    i64            svdue;       // os_ticks its next call is due
    i64            svbegan;     // and its latest one began
    b32            svtool;      // a tool call ended well since then
    i64            svfails;     // calls failed in a row
    iz             svwhylen;    // why, the latest
    u8             svwhy[PLUG_SVWHY];
    i64            svcalls;     // calls ended, those failed, and notices left
    i64            svfailed;
    i64            svtold;

    // The judgments and codec calls waiting
    PlugJob       *head;
    PlugJob       *tail;
    i32            njobs;

    // The tool calls, and skills', waiting for a worker
    PlugJob       *thead;
    PlugJob       *ttail;
    i32            ntjobs;

    // The records waiting: a ring of PLUG_RECRING bytes, PLUG_RECORDS at
    // most, the oldest at recs[rfirst]
    Region        *ringregion;  // the PlugRec, then the bytes
    PlugRec       *recs;
    u8            *ring;
    i32            rfirst;
    i32            rcount;
    i64            rtail;       // where the next record's bytes go, counting every wrap
    i64            rdropped;    // dropped since the latest queued

    // The log: its latest lines, and its file
    PlugLine      *lines;       // a ring of PLUG_LINES
    i64            seq;         // of the latest line
    iz             logfd;       // -1 if none
    i64            logbytes;
    i64            second;      // os_ticks / PLUG_TICKS of the latest
    i32            persecond;   // lines logged in it
    i64            dropped;     // lines dropped since the last kept

    i64            judged;      // judgments answered, and failed
    i64            failed;
    i64            coded;       // codec calls answered, and failed
    i64            codedfailed;
    i64            tooled;      // tool calls answered, and failed
    i64            toolfailed;
    i64            skilled;     // skills' texts given, and failed
    i64            skillfailed;
    i64            ran;         // judgments it computed, and their sums
    i64            ranfuel;
    i64            ranbusy;
    i64            recsgot;     // record calls ended, those failed, and records dropped
    i64            recsfailed;
    i64            recsdropped;
};


// JSON Pointer (RFC 6901) on raw JSON text, without parsing it into a
// tree: a plugin may point into a document of megabytes for one string.

static u8 *jpws(u8 *p, u8 *e)
{
    for (; p<e && (*p==' ' || *p=='\t' || *p=='\n' || *p=='\r'); p++) {}
    return p;
}

static b32 jphex(u8 c)
{
    return digit(c) || (c>='a' && c<='f') || (c>='A' && c<='F');
}

// Past a string, p at its opening quote; 0 if malformed. Escapes and
// control characters are checked, and UTF-8 left to the decoder.
static u8 *jpstring(u8 *p, u8 *e)
{
    for (p++; p < e; p++) {
        if (*p == '"') {
            return p + 1;
        } else if (*p < 0x20) {
            return 0;
        } else if (*p == '\\') {
            if (++p == e) {
                return 0;
            } else if (*p == 'u') {
                if (e-p<5 || !jphex(p[1]) || !jphex(p[2]) || !jphex(p[3]) || !jphex(p[4])) {
                    return 0;
                }
                p += 4;
            } else if (!find("\"\\/bfnrt", Str{p, 1}) && *p!='"') {
                return 0;
            }
        }
    }
    return 0;
}

static u8 *jpdigits(u8 *p, u8 *e)
{
    u8 *beg = p;
    for (; p<e && digit(*p); p++) {}
    return p>beg ? p : 0;
}

static u8 *jpnumber(u8 *p, u8 *e)
{
    p += p<e && *p=='-';
    if (p<e && *p=='0') {
        p++;
    } else if (!(p = jpdigits(p, e))) {
        return 0;
    }
    if (p<e && *p=='.' && !(p = jpdigits(p+1, e))) {
        return 0;
    }
    if (p<e && (*p=='e' || *p=='E')) {
        p++;
        p += p<e && (*p=='+' || *p=='-');
        p = jpdigits(p, e);
    }
    return p;
}

static u8 *jpword(u8 *p, u8 *e, Str w)
{
    return e-p>=w.len && Str{p, w.len}==w ? p+w.len : 0;
}

// Past a value, whitespace before it skipped; 0 if malformed.
static u8 *jpvalue(u8 *p, u8 *e, i32 depth)
{
    p = jpws(p, e);
    if (p == e) {
        return 0;
    }
    switch (*p) {
    case '"': return jpstring(p, e);
    case 't': return jpword(p, e, "true");
    case 'f': return jpword(p, e, "false");
    case 'n': return jpword(p, e, "null");
    case '{':
    case '[':
        break;
    default:  return jpnumber(p, e);
    }
    if (depth == JSON_MAXDEPTH) {
        return 0;
    }
    b32 obj   = *p == '{';
    u8  close = obj ? '}' : ']';
    p = jpws(p+1, e);
    if (p<e && *p==close) {
        return p + 1;
    }
    for (;;) {
        if (obj) {
            p = jpws(p, e);
            if (p==e || *p!='"' || !(p = jpstring(p, e))) {
                return 0;
            }
            p = jpws(p, e);
            if (p==e || *p!=':') {
                return 0;
            }
            p++;
        }
        if (!(p = jpvalue(p, e, depth+1))) {
            return 0;
        }
        p = jpws(p, e);
        if (p == e) {
            return 0;
        } else if (*p == close) {
            return p + 1;
        } else if (*p != ',') {
            return 0;
        }
        p++;
    }
}

// A string token decoded, in the arena; null if it isn't valid.
static Str jpdecode(Arena *a, u8 *beg, u8 *end)
{
    Str s = span(beg, end);
    if (find(s, "\\") < 0) {
        return cut(cuthead(s, 1), '"').head;  // as it is
    }
    JsonDoc d = jsonparse(a, s);
    return d.ok ? d.root->str : Str{};
}

struct JsonPtr {
    Str val;  // the value's text, raw
    i32 err;  // 0, PLUG_ENOTFOUND, or PLUG_EINVAL
};

// Resolve a JSON Pointer in a document, which must be JSON as a whole.
// Members are found by name, the last of a repeated one, as jsonget
// finds them; elements only of arrays, by a decimal index.
static JsonPtr jsonptr(Arena scratch, Str doc, Str ptr)
{
    JsonPtr r = {};
    u8     *e = doc.data + doc.len;
    u8     *v = doc.len ? jpvalue(doc.data, e, 0) : 0;
    if (!v || jpws(v, e)!=e) {
        r.err = PLUG_EINVAL;
        return r;
    }
    u8 *p = jpws(doc.data, e);
    for (Str rest = ptr; rest.len;) {
        if (rest[0] != '/') {
            r.err = PLUG_EINVAL;
            return r;
        }
        Cut c = cut(cuthead(rest, 1), '/');
        rest  = c.ok ? cuthead(rest, 1 + c.head.len) : Str{};
        Arena t = scratch;
        Buf   tok(&t, c.head.len);
        for (iz i = 0; i < c.head.len; i++) {
            u8 ch = c.head[i];
            if (ch == '~') {
                u8 n = i+1<c.head.len ? c.head[++i] : 0;
                if (n!='0' && n!='1') {
                    r.err = PLUG_EINVAL;
                    return r;
                }
                ch = n=='1' ? '/' : '~';
            }
            putbyte(&tok, ch);
        }
        Str key   = finish(&tok);
        u8 *found = 0;
        if (*p == '{') {
            u8 *q = jpws(p+1, e);
            while (*q == '"') {
                u8   *kend = jpstring(q, e);
                Arena kt   = t;
                b32   same = jpdecode(&kt, q, kend) == key;
                q = jpws(jpws(kend, e) + 1, e);  // past the colon
                if (same) {
                    found = q;  // the last one wins
                }
                q = jpws(jpvalue(q, e, 0), e);
                q = *q==',' ? jpws(q+1, e) : q;
            }
        } else if (*p == '[') {
            i64 index = key.len ? 0 : -1;
            for (iz i = 0; i < key.len; i++) {
                b32 ok = digit(key[i]) && index<(1ll<<40) && !(i==1 && key[0]=='0');
                index  = ok && index>=0 ? index*10 + (key[i] - '0') : -1;
            }
            u8 *q = jpws(p+1, e);
            for (i64 n = 0; index>=0 && *q!=']'; n++) {
                if (n == index) {
                    found = q;
                    break;
                }
                q = jpws(jpvalue(q, e, 0), e);
                q = *q==',' ? jpws(q+1, e) : q;
            }
        }
        if (!found) {
            r.err = PLUG_ENOTFOUND;
            return r;
        }
        p = found;
    }
    r.val = span(p, jpvalue(p, e, 0));
    return r;
}


// The log

// A line for the plugin's log, in memory and in its file. Lines past
// PLUG_LINESPER in a second are dropped, counted in the next one kept.
static void pluglog(Plugin *p, i32 level, Str text)
{
    p = p->logto ? p->logto : p;
    i64 sec = os_ticks(p->os) / PLUG_TICKS;
    if (sec != p->second) {
        p->second    = sec;
        p->persecond = 0;
    }
    if (level!=PLOG_HOST && p->persecond>=PLUG_LINESPER) {
        p->dropped++;
        return;
    }
    p->persecond += level != PLOG_HOST;
    if (p->dropped) {
        i64 n = p->dropped;
        p->dropped = 0;
        u8  buf[64];
        Arena a = {(byte *)buf, (byte *)buf + sizeof(buf)};
        Buf   b(&a, 64);
        print(&b, "(");
        print(&b, n);
        print(&b, n==1 ? Str(" line") : Str(" lines"));
        print(&b, " dropped: it logged too much)");
        pluglog(p, PLOG_HOST, finish(&b));
    }

    PlugLine *l = &p->lines[++p->seq % PLUG_LINES];
    l->seq   = p->seq;
    l->ms    = os_time(p->os);
    l->level = level;
    l->len   = (i32)(text.len<(iz)PLUG_LINEMAX ? text.len : (iz)PLUG_LINEMAX);
    copybytes(l->text, text.data, l->len);
    for (i32 i = 0; i < l->len; i++) {
        l->text[i] = l->text[i]=='\n' || l->text[i]=='\r' ? ' ' : l->text[i];
    }

    if (p->logfd<0 || p->logbytes>=PLUG_LOGMAX) {
        return;
    }
    u8    buf[PLUG_LINEMAX + 128];
    Arena a = {(byte *)buf, (byte *)buf + sizeof(buf)};
    Buf   b(&a, sizeof(buf));
    printiso(&b, l->ms);
    putbyte(&b, ' ');
    print(&b, ploglevels[level]);
    print(&b, ": ");
    print(&b, Str{l->text, l->len});
    putbyte(&b, '\n');
    Str line = finish(&b);
    p->logbytes += line.len;
    if (p->logbytes >= PLUG_LOGMAX) {
        line = "(the log file is full: the Plugins pane has the latest lines)\n";
    }
    os_logwrite(p->os, p->logfd, line);
}

static void pluglogf(Plugin *p, i32 level, Str a, Str b = {}, Str c = {}, Str d = {}, Str e = {})
{
    u8    buf[PLUG_LINEMAX];
    Arena m       = {(byte *)buf, (byte *)buf + sizeof(buf)};
    Str   parts[] = {a, b, c, d, e};
    Buf   s(&m, sizeof(buf));
    for (iz i = 0; i < countof(parts); i++) {
        print(&s, utf8head(parts[i], (iz)sizeof(buf)-s.len));
    }
    pluglog(p, level, finish(&s));
}


// Imports

// A guest's pointer into its memory, of 32 or 64 bits (an i32's slot
// has its upper bits zero), and a length of 32 bits, as host memory,
// else a trap. WASI's pointers are always these.
static u8 *plugmem(swashm_Call *c, u64 ptr, u64 len, i32 *trap)
{
    swashm_Memory *m   = c->caller ? swashm_memoryof(c->caller, 0) : 0;
    swashm_Str     mem = m ? swashm_membytes(m) : swashm_Str{};
    u64 size = (u64)mem.len;
    i32 n    = (i32)(u32)len;
    if (n<0 || ptr>size || (u64)n>size-ptr) {
        *trap = swashm_trap(c, swashm_str("prospero: a pointer and length outside memory"));
        return 0;
    }
    return mem.data + ptr;  // a null memory only with n and ptr 0
}

// The bytes an import's pointer argument names, of a length of 32
// bits, else a trap: by the argument's type as the module imports it, a
// pointer into its memory, or the first len bytes of a GC array of
// mutable i8 (plugbytes). A view of an array lasts until Wasm next runs
// in the store, so past the import's return nothing keeps it.
static u8 *plugguest(swashm_Call *c, i32 arg, u64 len, i32 *trap)
{
    PlugSlot        *s   = (PlugSlot *)c->user;
    u64              ptr = c->slots[arg];
    swashm_Signature sig = swashm_signature(c->type);
    if (arg>=sig.nparams || !(sig.params[arg] & SWASHM_CONCRETE)) {
        return plugmem(c, ptr, len, trap);
    }
    i32              n = (i32)(u32)len;
    swashm_ArrayView v = swashm_arrayview(s->inst->store, ptr);
    if (!v.data) {
        *trap = swashm_trap(c, swashm_str("prospero: a null array"));
        return 0;
    } else if (n<0 || v.size!=1 || !v.mut || (u64)n>(u64)v.len) {
        *trap = swashm_trap(c, swashm_str("prospero: a length past its array's end"));
        return 0;
    }
    return (u8 *)v.data;
}

// Copy a result out whole or not at all, to argument dst: its full
// length.
static i32 plugcopyout(swashm_Call *c, i32 dst, u64 cap, Str s, i32 *trap)
{
    u8 *d = plugguest(c, dst, cap, trap);
    if (!d) {
        return 0;
    }
    if (s.len && s.len<=(iz)(u32)cap) {
        __builtin_memmove(d, s.data, (uz)s.len);  // s may be the guest's, too
    }
    return (i32)s.len;
}

#define PLUGARG(c, i)  ((i32)(u32)(c)->slots[i])

static int plug_input(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    i32       t = 0;
    if (swashm_charge(c, 16 + s->input.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 n = plugcopyout(c, 0, c->slots[1], s->input, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_body(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    i32       t = 0;
    if (swashm_charge(c, 16 + s->body.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 n = plugcopyout(c, 0, c->slots[1], s->body, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_reply(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *src = plugguest(c, 0, c->slots[1], &t);
    if (!src) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len > PLUG_REPLYMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    }
    copybytes(s->reply, src, len);
    s->replylen = len;
    c->slots[0] = 0;
    return SWASHM_OK;
}

// A tool's display: Markdown its row shows the user in place of the
// reply, which only the agent reads. Only from prospero_tool.
static int plug_display(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *src = plugguest(c, 0, c->slots[1], &t);
    if (!src) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (s->phase!=PH_JOB || s->jobkind!=PJ_TOOL || !s->display) {
        c->slots[0] = (u32)PLUG_EBADCALL;
        return SWASHM_OK;
    } else if (len > PLUG_REPLYMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    }
    copybytes(s->display, src, len);
    s->displaylen = len;
    c->slots[0] = 0;
    return SWASHM_OK;
}

// A reply's body, in the work arena, its buffer grown only when too
// small for the latest: in place, as the last thing there, since a plugin
// may set its reply again each time it has some more. As in the other
// imports whose arguments size what they allocate, one that doesn't fit
// is refused: running out would end the engine.
static int plug_replybody(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *src = plugguest(c, 0, c->slots[1], &t);
    if (!src) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len > PLUG_BODYMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    }
    if (len > s->rbodycap) {
        if (!fits(&s->work, len - s->rbodycap)) {
            c->slots[0] = (u32)PLUG_ELIMIT;
            return SWASHM_OK;
        }
        u8 *more    = allocbytes(&s->work, len - s->rbodycap);
        s->rbody    = s->rbody ? s->rbody : more;
        s->rbodycap = len;
    }
    copybytes(s->rbody, src, len);
    s->rbodylen = len;
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int plug_log(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *msg = plugguest(c, 1, c->slots[2], &t);
    if (!msg) {
        return t;
    }
    i32 len = PLUGARG(c, 2);
    if (swashm_charge(c, 16 + len)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 level = PLUGARG(c, 0);
    level = level<PLOG_DEBUG ? PLOG_DEBUG : level>PLOG_ERROR ? PLOG_ERROR : level;
    pluglog(s->p, level, Str{msg, len});
    return SWASHM_OK;
}

// The document is in the guest's memory, or is the call's input where
// Prospero holds it, given as doc 0 and len -1 (PROSPERO_INPUT), so that
// a plugin needn't copy out a large input to look at a field of it.
static int plugjson(swashm_Call *c, b32 text)
{
    PlugSlot *s     = (PlugSlot *)c->user;
    i32       t     = 0;
    b32       input = c->slots[0]==0 && PLUGARG(c, 1)==-1;
    u8       *doc   = input ? (u8 *)"" : plugguest(c, 0, c->slots[1], &t);
    u8       *ptr   = doc ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!ptr || !plugguest(c, 4, c->slots[5], &t)) {
        return t;
    }
    Str d = input ? s->input : Str{doc, PLUGARG(c, 1)};
    if (swashm_charge(c, 16 + d.len/4 + PLUGARG(c, 3))) {
        return SWASHM_OUTOFFUEL;
    } else if (!fits(&s->work, (iz)PLUGARG(c, 3) + 4096)) {
        c->slots[0] = (u32)PLUG_ELIMIT;  // the pointer, decoded
        return SWASHM_OK;
    }
    Arena   a = s->work;
    JsonPtr v = jsonptr(a, d, {ptr, PLUGARG(c, 3)});
    Str     out = v.val;
    if (v.err) {
        c->slots[0] = (u32)v.err;
        return SWASHM_OK;
    } else if (text && out[0]!='"') {
        c->slots[0] = (u32)PLUG_ETYPE;
        return SWASHM_OK;
    } else if (text && !fits(&a, out.len + 4096)) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    } else if (text) {
        out = jpdecode(&a, out.data, out.data+out.len);
        if (!out.data) {
            c->slots[0] = (u32)PLUG_EINVAL;  // UTF-8 the parser refuses
            return SWASHM_OK;
        }
    }
    i32 n = plugcopyout(c, 4, c->slots[5], out, &t);
    c->slots[0] = (u32)n;
    return t;
}

static int plug_jsontext(swashm_Call *c) { return plugjson(c, 1); }
static int plug_jsonraw(swashm_Call *c)  { return plugjson(c, 0); }

static int plug_time(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    c->slots[0] = (u64)os_time(s->p->os) * 1000000;
    return SWASHM_OK;
}

static int plug_random(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *dst = plugguest(c, 0, c->slots[1], &t);
    if (!dst) {
        return t;
    }
    i32 len = PLUGARG(c, 1);
    if (swashm_charge(c, 16 + len)) {
        return SWASHM_OUTOFFUEL;
    }
    for (i32 i = 0; i < len; i += 8) {
        u64 r = os_random(s->p->os);
        for (i32 k = 0; k<8 && i+k<len; k++) {
            dst[i+k] = (u8)(r >> (8*k));
        }
    }
    return SWASHM_OK;
}

// Imports that wait
//
// Swashm calls an import again when its call resumes after the import
// returned SWASHM_YIELDED, so each import that waits is in two parts:
// begun, it sets the plugin's wait and yields; called again, it finds
// the wait over and returns its result. A call that may not wait gets
// its error at once: PROSPERO_ECANCELED once cancelled, and
// PROSPERO_EBADCALL in fini and in codec calls.

static i32 plugnowait(PlugSlot *s)
{
    b32 codec = s->phase==PH_JOB && (s->jobkind==PJ_SEARCHENC || s->jobkind==PJ_SEARCHDEC);
    return s->cancel ? PLUG_ECANCELED : s->phase==PH_FINI || codec ? PLUG_EBADCALL : 0;
}

// The wait is over, with the import's result. The call's fuel is
// renewed, a cancelled call's to at most PLUG_CANCELFUEL, and its
// service's to what is left of all that it may spend, as nobody watches
// it: a stream that never stops would else keep it computing for good.
static void plugwaitdone(PlugSlot *s, i32 result)
{
    s->epoch += s->wait.kind != PW_FILE;
    i64 fuel = s->callbudget;
    if (s->phase==PH_SERVICE && !s->limit) {
        i64 left = fuel*PLUG_SVFUEL - s->callfuel;
        fuel = left<0 ? 0 : left<fuel ? left : fuel;
    }
    s->wait.done   = 1;
    s->wait.result = result;
    s->spent       = 0;
    s->budget      = s->cancel && fuel>PLUG_CANCELFUEL ? PLUG_CANCELFUEL : fuel;
}

static int plug_sleep(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    PlugWait *w = &s->wait;
    if (w->kind) {
        c->slots[0] = (u32)w->result;  // called again: its wait is over
        *w = {};
        return SWASHM_OK;
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 ms  = PLUGARG(c, 0);
    i32 err = plugnowait(s);
    if (err || ms<=0) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    w->kind  = PW_SLEEP;
    w->until = os_ticks(s->p->os) + (i64)ms*(PLUG_TICKS/1000);
    return SWASHM_YIELDED;
}


// Files
//
// A file import's path is checked against the plugin's folders here,
// on the engine's thread, as text; its work is a job for a worker of
// the plugins' pool (fswork.cpp), which checks the real path too, so
// that a link can't lead out of those folders, and which a file system
// that stops responding never holds the engine with.

enum : i32 {
    PF_READ = 1,
    PF_WRITE,
    PF_STAT,
    PF_LIST,
    PF_MKDIR,
    PF_REMOVE,
    PF_SOURCE,   // no import's: one of its sources, for its breakpoints (plugfollow)

    // WASI's, whose results are its errors (plugwasido)
    PF_OPEN,
    PF_FREAD,    // of an open file, as the next five
    PF_FWRITE,
    PF_FSTAT,
    PF_FSIZE,
    PF_FGROW,
    PF_FSYNC,
    PF_NAMES,    // of a folder
    PF_LSTAT,
    PF_NEWDIR,
    PF_RMDIR,
    PF_UNLINK,
    PF_RENAME,
    PF_READLINK,
    PF_CLOSE,    // no import's: open files that are no one's any more
};

enum : i32 {
    PF_REPLACE,  // prospero_fs_write's modes
    PF_APPEND,
    PF_CREATE,
};

// A path as a file import takes it: normalized, with root the folder
// it lies in, else err.
struct PlugPath {
    Str path;
    Str root;
    i32 err;
};

static b32 plugsame(Str a, Str b, b32 win)
{
    return win ? equalfold(a, b) : a==b;
}

// The path rules: UTF-8 without NUL, names between '/' (also '\' on
// Windows, win), no ':' past a drive, relative to the plugin's own
// folder. Normalized, it must lie in that folder or a write grant, or
// for a read (not write), a read grant.
// A path's bytes as an import takes them: UTF-8 without NUL, up to
// FS_PATHMAX. Returns 0, else an error.
static i32 plugpathbytes(Str raw)
{
    if (!raw.len) {
        return PLUG_EINVAL;
    } else if (raw.len > FS_PATHMAX) {
        return PLUG_ELIMIT;
    }
    for (iz i = 0; i < raw.len;) {
        i32 c = utf8strict(raw, &i);
        if (c<=0 || (c>=0xd800 && c<=0xdfff)) {
            return PLUG_EINVAL;
        }
    }
    return 0;
}

static PlugPath plugpath(Plugin *p, Arena *a, Str raw, b32 write, b32 win)
{
    PlugPath r = {};
    r.err = plugpathbytes(raw);
    if (r.err) {
        return r;
    }
    r.err = PLUG_EINVAL;
    for (iz i = win && isdrive(raw) ? 2 : 0; win && i<raw.len; i++) {
        if (raw[i] == ':') {
            return r;  // a stream, or a device
        }
    }
    Str full = normpath(a, p->conf.datadir, raw, win);
    if (devicepath(full, win)) {
        return r;
    }
    r.path = full;
    r.err  = 0;
    if (within(p->conf.datadir, full, win)) {
        r.root = p->conf.datadir;
        return r;
    }
    for (iz i = 0; i < p->conf.write.len; i++) {
        if (within(p->conf.write[i], full, win)) {
            r.root = p->conf.write[i];
            return r;
        }
    }
    for (iz i = 0; !write && i<p->conf.read.len; i++) {
        if (within(p->conf.read[i], full, win)) {
            r.root = p->conf.read[i];
            return r;
        }
    }
    r.err = PLUG_EDENIED;
    return r;
}

// Whether a normalized path is one of the plugin's folders itself.
static b32 plugisroot(Plugin *p, Str path, b32 win)
{
    b32 r = plugsame(path, p->conf.datadir, win);
    for (iz i = 0; i < p->conf.write.len; i++) {
        r |= plugsame(path, p->conf.write[i], win);
    }
    for (iz i = 0; i < p->conf.read.len; i++) {
        r |= plugsame(path, p->conf.read[i], win);
    }
    return r;
}

// A file job, at the start of a region of its own with its strings and
// room for its answer. The worker writes the answer there, never in an
// arena of its own. Answered, the region is the plugin's again; given
// up, it is the pool's, which lets it go once the worker is done. Either
// way it goes by plugfsfree.
struct PlugFsJob {
    PlugFs    *fs;
    PlugSlot  *s;      // waiting for it, unless it was given up
    PlugDebug *dbg;    // PF_SOURCE's
    i32       op;
    i32       mode;    // PF_WRITE's
    i64       off;     // PF_READ's, or in an open file: -1 for its end
    iz        cap;     // the room for the answer
    b32       win;     // Windows' paths
    Str       path;    // normalized
    Str       root;    // the folder it may reach, normalized
    Str       data;    // PF_WRITE's
    i32       result;  // the answer: a count, 0, or an error
    Str       out;     // and its bytes, in the room

    // WASI's
    PlugFile *file;    // it is about, or opens, or the first of those to close
    i32       how;     // PF_OPEN's OF_*
    b32       follow;  // a link at the path's end, rather than be about it
    b32       folder;  // the path has to be one
    b32       sync;    // PF_FWRITE: flush it then
    Str       to;      // PF_RENAME's other path, and the folder it may reach
    Str       toroot;
    i64       writes;  // PF_FREAD: PlugFs.writes and PlugSlot.epoch as it was put
    i64       epoch;
    Stat      stat;    // the answer, for those that ask for one
    Region   *names;   // PF_NAMES' answer (PlugNames)
};

static i32 plugreaderr(i32 err)
{
    switch (err) {
    case READ_NOTFOUND: return PLUG_ENOTFOUND;
    case READ_NOTFILE:  return PLUG_ETYPE;
    case READ_TOOBIG:   return PLUG_ELIMIT;
    }
    return PLUG_EIO;
}

// Little-endian, as the guest reads it.
static void plugput64(u8 *d, i64 v)
{
    for (i32 i = 0; i < 8; i++) {
        d[i] = (u8)((u64)v >> (8*i));
    }
}

// A path's type, size and time, as fs_stat gives them: 24 bytes at d.
static void plugputstat(u8 *d, Stat st)
{
    plugput64(d,    st.type==STAT_FILE ? st.size : 0);
    plugput64(d+8,  st.mtime * 1000000);
    plugput64(d+16, st.type==STAT_FILE ? 1 : st.type==STAT_DIR ? 2 : 3);
}

// A path's directory, normalized: the root of one at the root.
static Str plugparent(Str path, b32 win)
{
    iz root = pathroot(path, win);
    iz i    = path.len;
    for (; i>root && path[i-1]!='/'; i--) {}
    return takehead(path, i>root ? i-1 : root);
}

static b32 plugbyname(Dirent **a, Dirent **b)
{
    return compare((*a)->name, (*b)->name) < 0;
}

// A listing as JSON, names in byte order, into the room if it fits, an
// entry at a time: its length, or PROSPERO_ELIMIT past PLUG_FSMAX. A
// link's isdir and size are of what it leads to (pluglinks), its size -1
// where that is no file or folder. What is none of the three is left out.
static i32 pluglistjson(PlugFsJob *j, Listing l, Arena a)
{
    Dirent **ents = alloc<Dirent *>(&a, l.len + 1);
    iz       n    = 0;
    for (Dirent *d = l.head; d; d = d->next) {
        if (!d->other) {
            ents[n++] = d;
        }
    }
    sort(ents, n, plugbyname, a);
    iz len = 0;
    for (iz i = 0; i <= n; i++) {
        Arena t = a;
        Buf   b(&t, 128 + 6*(i<n ? ents[i]->name.len : 0));
        if (i == n) {
            print(&b, n ? Str("]") : Str("[]"));
        } else {
            print(&b, i ? Str(",{\"name\":") : Str("[{\"name\":"));
            printjsonstr(&b, ents[i]->name);
            print(&b, ents[i]->isdir  ? Str(",\"type\":\"dir\",\"size\":") :
                      ents[i]->size<0 ? Str(",\"type\":\"link\",\"size\":") :
                                        Str(",\"type\":\"file\",\"size\":"));
            print(&b, ents[i]->isdir || ents[i]->size<0 ? 0 : ents[i]->size);
            print(&b, ents[i]->link ? Str(",\"link\":true}") : Str("}"));
        }
        Str s = finish(&b);
        if (len+s.len > PLUG_FSMAX) {
            return PLUG_ELIMIT;
        } else if (len+s.len <= j->cap) {
            copybytes(j->out.data+len, s.data, s.len);
        }
        len += s.len;
    }
    j->out.len = len<=j->cap ? len : 0;
    return (i32)len;
}

// Look up what the links in a listing lead to, for pluglistjson.
static void pluglinks(FsCall *c, Str dir, Listing l, Arena scratch)
{
    for (Dirent *d = l.head; d; d = d->next) {
        if (d->link) {
            Arena t  = scratch;
            Str   at = concat(&t, endswith(dir, "/") ? dir : concat(&t, dir, "/"), d->name);
            Stat  st = os_stat(c->os, t, at);
            d->isdir = st.type == STAT_DIR;
            d->size  = st.type==STAT_FILE ? st.size : -1;
            fsbeat(c);
        }
    }
}

// The real path of what PF_REMOVE removes: a link itself has to go, so it
// is the folder it is in that is looked up, and its name is left as it is.
static Str plugrealname(Os *os, Arena *a, Str path, b32 win)
{
    Str dir  = plugparent(path, win);
    Str name = cuthead(path, dir.len);
    name = name.len && name[0]=='/' ? cuthead(name, 1) : name;
    Str real = realpathof(os, a, dir, win);
    return real.data && name.len ? normpath(a, real, name, win) : real;
}

// A file job on its worker: the real path within the real folder, then
// the op on that path, whatever has become of a link since. Returns the
// answer, its bytes in j->out.
static i32 plugfsdo(FsCall *c, PlugFsJob *j, Arena a)
{
    Os *os  = c->os;
    b32 win = j->win;
    if (!fsat(c, j->path, 1)) {
        return PLUG_ETIMEOUT;  // on a file system that stopped responding
    }
    b32 free = j->op == PF_SOURCE;  // the user's, wherever it is
    Str real = j->op==PF_REMOVE ? plugrealname(os, &a, j->path, win)
                                : realpathof(os, &a, j->path, win);
    Str root = free ? real : realpathof(os, &a, j->root, win);
    if (!real.data || !root.data || (!free && !within(root, real, win))) {
        return PLUG_EDENIED;
    } else if (!fsat(c, real)) {
        return PLUG_ETIMEOUT;
    } else if (j->op==PF_REMOVE && real.len==root.len) {
        return PLUG_EDENIED;  // the folder itself, by a link
    }

    Real at = {real, 0};
    if (j->op == PF_REMOVE) {
        i32 err = os_lstat(os, a, at).type==STAT_DIR ? os_rmdir(os, a, at)
                                                     : os_unlink(os, a, at);
        return err==FILE_OK        ? 0 :
               err==FILE_ENOTFOUND ? PLUG_ENOTFOUND :
                                     PLUG_EFAIL;  // a folder not empty
    }
    Stat st = os_stat(os, a, at);
    switch (j->op) {
    case PF_SOURCE:
    case PF_READ: {
        if (st.type != STAT_FILE) {
            return st.type==STAT_MISSING ? PLUG_ENOTFOUND : PLUG_ETYPE;
        }
        iz got = 0;
        while (got < j->cap) {
            Arena t    = a;
            iz    want = j->cap - got;
            want = want<(iz)FS_PIECE ? want : (iz)FS_PIECE;
            Read  rd   = os_readat(os, &t, at, j->off+got, want);
            if (rd.err) {
                return plugreaderr(rd.err);
            }
            copybytes(j->out.data+got, rd.data.data, rd.data.len);
            got += rd.data.len;
            if (rd.data.len<want || fsgone(c)) {
                break;  // its end, or nobody waits
            } else if (!fsat(c, real)) {
                return PLUG_ETIMEOUT;
            }
        }
        j->out.len = got;
        return (i32)got;
    }

    case PF_WRITE:
        if (j->mode == PF_CREATE) {
            if (st.type != STAT_MISSING) {
                return PLUG_EEXIST;
            }
            i32 made = os_writenew(os, a, at, j->data);
            if (made >= 0) {
                return made ? 0 : PLUG_EEXIST;
            }
        } else if (st.type==STAT_DIR || st.type==STAT_OTHER) {
            return PLUG_ETYPE;
        } else if (j->mode == PF_REPLACE) {
            if (os_write(os, a, at, j->data)) {
                return 0;
            }
        } else {
            iz  fd = os_logopen(os, a, at);
            b32 ok = fd>=0 && (!j->data.len || os_logwrite(os, fd, j->data));
            if (fd >= 0) {
                os_logclose(os, fd);
            }
            if (ok) {
                return 0;
            }
        }
        return os_stat(os, a, Real{plugparent(real, win), 0}).type==STAT_DIR ? PLUG_EIO
                                                                             : PLUG_ENOTFOUND;

    case PF_STAT:
        if (st.type == STAT_MISSING) {
            return PLUG_ENOTFOUND;
        }
        plugputstat(j->out.data, st);
        j->out.len = 24;
        return 0;

    case PF_LIST: {
        if (st.type != STAT_DIR) {
            return st.type==STAT_MISSING ? PLUG_ENOTFOUND : PLUG_ETYPE;
        }
        Listing l = os_listlinks(os, &a, at, PLUG_LISTMAX, fsbeat, c);
        if (!l.ok) {
            return PLUG_EIO;
        } else if (l.more) {
            return PLUG_ELIMIT;
        }
        pluglinks(c, real, l, a);
        return pluglistjson(j, l, a);
    }

    case PF_MKDIR:
        if (st.type == STAT_DIR) {
            return 0;
        } else if (st.type != STAT_MISSING) {
            return PLUG_ETYPE;
        }
        return os_mkdirs(os, a, at) ? 0 : PLUG_EIO;
    }
    return PLUG_EINVAL;
}

static i32 plugwasido(FsCall *c, PlugFsJob *j, Arena a);

static void plugfsrun(FsCall *c)
{
    PlugFsJob *j = (PlugFsJob *)c->ctx;
    j->result = j->op<PF_OPEN ? plugfsdo(c, j, *c->mem) : plugwasido(c, j, *c->mem);
}

static void plugfilefree(PlugFs *fs, PlugFile *f);
static void plugfilesclose(PlugFs *fs);

// A file job's region let go, on the engine's thread, with what is left in
// it: no worker has the job any more, or none ever had.
static void plugfsfree(PlugFs *fs, Region *r)
{
    PlugFsJob *j = (PlugFsJob *)r->base;
    PlugFile  *f = j->file;
    fs->writes += j->op==PF_WRITE || j->op==PF_FWRITE || j->op==PF_FSIZE ||
                  j->op==PF_FGROW || (j->op==PF_OPEN && j->how&OF_TRUNC);
    if (j->names) {
        os_release(fs->os, j->names);
    }
    if (f && j->op==PF_CLOSE) {
        for (PlugFile *next = 0; f; f = next) {
            next = f->next;
            plugfilefree(fs, f);  // or it is to be closed again
        }
    } else {
        if (f) {
            f->busy = 0;
            plugfilefree(fs, f);
        }
        fs->reclose = fs->closer;
        plugfilesclose(fs);
    }
    os_release(fs->os, r);
}

static void plugfsdrop(Os *, void *own)
{
    Region *r = (Region *)own;
    plugfsfree(((PlugFsJob *)r->base)->fs, r);
}

// A source read, or not, for the breakpoints to follow (plugfollow).
static void plugfollowed(PlugFs *fs, FsJob *job, b32 back)
{
    if (!back) {
        return;  // with its region, the pool's
    }
    PlugFsJob *j = (PlugFsJob *)job->put.ctx;
    if (j->result>0 && j->result<DBG_SOURCE) {  // else cut, with lines past that
        dbgfollowed(j->dbg, j->path, {j->out.data, j->result});
    }
    plugfsfree(fs, (Region *)job->put.own);
}

// A file job ended (FsPool's finish), on the engine's thread: back from
// its worker, its answer to the plugin waiting, with its region; given
// up (its file system not responding, the pool busy or stopping), the
// region is the pool's, and the answer an error.
static void plugfsdone(void *owner, FsJob *job, Arena)
{
    PlugFs    *fs   = (PlugFs *)owner;
    PlugFsJob *j    = (PlugFsJob *)job->put.ctx;
    PlugDebug *d    = j->dbg;
    b32        back = !fsabandon(fs->pool, job->put.id);
    if (d) {
        d->reads--;
        plugfollowed(fs, job, back);
        return;
    } else if (j->op == PF_CLOSE) {
        b32 more = fs->closing || fs->reclose;  // let go meanwhile, or due again
        fs->closer  = 0;
        fs->reclose = 0;
        if (back) {
            plugfsfree(fs, (Region *)job->put.own);
        }
        // Those it couldn't close are for the next file job's end alone, as
        // while their file system doesn't respond another can't either
        if (more) {
            plugfilesclose(fs);
        }
        return;
    }
    PlugSlot  *s    = j->s;
    PlugWait  *w    = &s->wait;
    if (w->kind!=PW_FILE || w->job!=job->put.id || w->done) {
        if (back) {
            plugfsfree(fs, (Region *)job->put.own);  // nobody waits
        }
        return;
    } else if (!back) {
        w->region = 0;
        plugwaitdone(s, job->err==fsstuck ? PLUG_ETIMEOUT : PLUG_EIO);
        return;
    }
    plugwaitdone(s, j->result);
    w->out = j->out;
}

// Let go of a wait's region, if it has one: a file job's that is back, or
// the agent's request's.
static void plugwaitfree(PlugSlot *s)
{
    PlugWait *w = &s->wait;
    if (w->region && w->kind==PW_FILE) {
        plugfsfree(s->p->fs, w->region);
    } else if (w->region) {
        os_release(s->p->os, w->region);
    }
    w->region = 0;
    w->out    = {};
}

// The wait is given up. A file job still out is abandoned, its region
// then the pool's when fsabandon says so.
static void plugwaitgiveup(PlugSlot *s)
{
    Plugin   *p = s->p;
    PlugWait *w = &s->wait;
    if (w->kind!=PW_FILE && w->kind!=PW_AGENT) {
        return;
    } else if (w->kind==PW_FILE && !w->done && p->fs && p->fs->pool &&
               fsabandon(p->fs->pool, w->job)) {
        w->region = 0;
    }
    plugwaitfree(s);
}

// A file job for the pool, in a region of its own with its strings and
// room for an answer of cap bytes: own is null if there isn't the memory.
// WASI's jobs may have another path and folder (to, toroot), and data
// that is null, to be written there.
static FsPut plugfsput(PlugFs *fs, i32 op, Str path, Str root, Str data, iz cap, Str to = {},
                       Str toroot = {})
{
    FsPut   put  = {};
    iz      head = ((iz)sizeof(PlugFsJob) + 15) & ~(iz)15;
    iz      size = head + path.len + root.len + to.len + toroot.len + data.len + cap;
    Region *r    = os_reserve(fs->os, size + 4096);
    if (!r || !os_commit(r, size)) {
        if (r) os_release(fs->os, r);
        return put;
    }
    PlugFsJob *j  = (PlugFsJob *)r->base;
    u8        *at = (u8 *)r->base + head;
    *j = {};
    j->fs  = fs;
    j->op  = op;
    j->cap = cap;
    j->win = HOST_WINDOWS;
    Str *parts[] = {&j->path, &j->root, &j->to, &j->toroot, &j->data};
    Str  from[]  = {path, root, to, toroot, data};
    for (i32 i = 0; i < countof(parts); i++) {
        copybytes(at, from[i].data, from[i].data ? from[i].len : 0);
        *parts[i] = {at, from[i].len};
        at += from[i].len;
    }
    j->out = {at, 0};

    if (!fs->pool) {
        fs->pool = fsnew(fs->os, fs->perm, fs->done, fs->type, fs, plugfsdone);
    }
    put.id    = ++fs->serial;
    put.kind  = op;
    put.run   = plugfsrun;
    put.ctx   = j;
    put.paths = {&j->path, path.len ? 1 : 0, 1};
    put.exact = op==PF_LIST || op==PF_NAMES;
    put.own   = r;
    put.drop  = plugfsdrop;
    return put;
}

// Put an import's job to the pool, and wait for it. Returns 0, else an
// error, the job let go.
static i32 plugfswait(PlugSlot *s, FsPut *put, Arena scratch)
{
    PlugFs *fs = s->p->fs;
    ((PlugFsJob *)put->ctx)->s = s;

    // The wait first: a job may run inline, answered before fsput returns
    PlugWait *w = &s->wait;
    w->kind   = PW_FILE;
    w->job    = put->id;
    w->region = (Region *)put->own;
    Str why = {};
    if (!fsput(fs->pool, put, &why, scratch)) {
        *w = {};
        plugfsfree(fs, (Region *)put->own);
        return why==fsstuck ? PLUG_ETIMEOUT : PLUG_EIO;
    }
    return 0;
}

// One that held an open file, its number or a job, holds it no more. The
// last one's is put with those to be closed (plugfilesclose), or is gone if
// it has nothing open.
static void plugfilefree(PlugFs *fs, PlugFile *f)
{
    if (--f->refs > 0) {
        return;
    } else if (f->fd >= 0) {
        f->refs     = 1;  // the list's
        f->next     = fs->closing;
        fs->closing = f;
        return;
    }
    if (f->names) {
        os_release(fs->os, f->names);
    }
    os_release(fs->os, f->region);
}

// Have the files that are no one's any more closed, by a job, as that may
// wait for a file system. Those it can't have closed now it keeps until
// the next file job is over, and at the end leaves them to the system.
static void plugfilesclose(PlugFs *fs)
{
    if (!fs->closing || fs->closer) {
        return;
    }
    FsPut put = plugfsput(fs, PF_CLOSE, {}, {}, {}, 0);
    if (!put.own) {
        return;
    }
    ((PlugFsJob *)put.ctx)->file = fs->closing;
    fs->closing = 0;
    fs->closer  = 1;
    Str why = {};
    if (!fsput(fs->pool, &put, &why, *fs->perm)) {
        fs->closer = 0;
        plugfsfree(fs, (Region *)put.own);
    }
}

// Begin a file job for an import: its path checked, then a region made
// for the job, with data and room for an answer of cap bytes, and the
// job put to the pool. Returns what the import returns: SWASHM_YIELDED
// to wait, else SWASHM_OK with an error for its result.
static int plugfsbegin(swashm_Call *c, i32 op, Str raw, Str data, iz cap, i64 off, i32 mode)
{
    PlugSlot *s     = (PlugSlot *)c->user;
    Plugin   *p     = s->p;
    PlugFs   *fs    = p->fs;
    Arena     a     = s->work;
    b32       write = op==PF_WRITE || op==PF_MKDIR || op==PF_REMOVE;
    i32       err   = plugnowait(s);
    PlugPath  pp    = {};
    if (!err) {
        pp  = plugpath(p, &a, raw, write, HOST_WINDOWS);
        err = pp.err;
    }
    if (!err && op==PF_REMOVE && plugisroot(p, pp.path, HOST_WINDOWS)) {
        err = PLUG_EDENIED;
    } else if (!err && !fs) {
        err = PLUG_EFAIL;  // no pool
    }
    FsPut put = {};
    if (!err) {
        put = plugfsput(fs, op, pp.path, pp.root, data, cap);
        err = put.own ? 0 : PLUG_EFAIL;  // no memory for it
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    PlugFsJob *j = (PlugFsJob *)put.ctx;
    j->mode = mode;
    j->off  = off;
    err = plugfswait(s, &put, a);
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    return SWASHM_YIELDED;
}

// A file import called again, its job answered, or an agent_* import,
// its request answered: the answer's bytes copied to dst, which holds
// them, its result returned, and its region let go.
static int plugfsend(swashm_Call *c, u8 *dst)
{
    PlugSlot *s = (PlugSlot *)c->user;
    PlugWait *w = &s->wait;
    if (swashm_charge(c, 16 + w->out.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    if (dst) {
        copybytes(dst, w->out.data, w->out.len);
    }
    c->slots[0] = (u32)w->result;
    plugwaitfree(s);
    *w = {};
    return SWASHM_OK;
}

static Str plugfspath(swashm_Call *c, u8 *path)
{
    return {path, PLUGARG(c, 1)};
}

static int plug_fsread(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *dst  = path ? plugguest(c, 3, c->slots[4], &t) : 0;
    if (!dst) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, dst);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i64 off = (i64)c->slots[2];
    i32 cap = PLUGARG(c, 4);
    if (off<0 || cap>PLUG_FSMAX) {
        c->slots[0] = (u32)(off<0 ? PLUG_EINVAL : PLUG_ELIMIT);
        return SWASHM_OK;
    }
    return plugfsbegin(c, PF_READ, plugfspath(c, path), {}, cap, off, 0);
}

static int plug_fswrite(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *src  = path ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!src) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, 0);
    }
    i32 len  = PLUGARG(c, 3);
    i32 mode = PLUGARG(c, 4);
    if (swashm_charge(c, 64 + (PLUGARG(c, 1) + len)/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len>PLUG_FSMAX || mode<PF_REPLACE || mode>PF_CREATE) {
        c->slots[0] = (u32)(len>PLUG_FSMAX ? PLUG_ELIMIT : PLUG_EINVAL);
        return SWASHM_OK;
    }
    return plugfsbegin(c, PF_WRITE, plugfspath(c, path), {src, len}, 0, 0, mode);
}

static int plug_fsstat(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *st   = path ? plugguest(c, 2, 24, &t) : 0;
    if (!st) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, st);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    return plugfsbegin(c, PF_STAT, plugfspath(c, path), {}, 24, 0, 0);
}

static int plug_fslist(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *dst  = path ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!dst) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, dst);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 cap = PLUGARG(c, 3);
    cap = cap<PLUG_FSMAX ? cap : (i32)PLUG_FSMAX;
    return plugfsbegin(c, PF_LIST, plugfspath(c, path), {}, cap, 0, 0);
}

static int plugfsop(swashm_Call *c, i32 op)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    if (!path) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, 0);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    return plugfsbegin(c, op, plugfspath(c, path), {}, 0, 0, 0);
}

static int plug_fsmkdir(swashm_Call *c)  { return plugfsop(c, PF_MKDIR); }
static int plug_fsremove(swashm_Call *c) { return plugfsop(c, PF_REMOVE); }

// HTTP
//
// A plugin's requests go where it says, but a delivered one's, which its
// computer makes, only to the hosts it declares (plugreqcheck). Each is
// on a thread of the platform's (os_http), whose records come back
// through the engine's mailbox to plughttprecord, by id. The secrets of
// its settings of type secret go into a request where it names them as
// {{NAME}} (webfill), and come out of the response (webredact) before
// the plugin sees it: where a body's last bytes may begin a secret, they
// are held back until more come, so that a secret split between two
// records is still found. A body is held for the plugin to read, up
// to PLUG_HTTPBUF unread, past which its request is stopped, and its
// reads fail (PROSPERO_ELIMIT) once what was held is read. A request's
// handle lasts until the plugin closes it or its call ends.

// The handle a plugin's number names, if open, else null.
static PlugHttp *plughandle(PlugSlot *s, i32 handle)
{
    return handle>=1 && handle<=PLUG_HANDLES && s->http[handle-1].id ? &s->http[handle-1] : 0;
}

// Its request stopped and let go, if it goes on.
static void plughttpstop(Plugin *p, PlugHttp *h)
{
    if (h->os && h->via) {
        p->net->stop(p->net->ctx, h->os);
        h->os = 0;
    } else if (h->os) {
        os_httpcancel(p->os, (Http *)h->os);
        os_httpfree(p->os, (Http *)h->os);
        h->os = 0;
    }
}

static void plughttpclose(Plugin *p, PlugHttp *h)
{
    plughttpstop(p, h);
    if (h->region) {
        os_release(p->os, h->region);
    }
    *h = {};
}

// Every handle of the slot's closed, as its call ends.
static void plughttpend(PlugSlot *s)
{
    for (i32 i = 0; i < PLUG_HANDLES; i++) {
        if (s->http[i].id) {
            plughttpclose(s->p, &s->http[i]);
        }
    }
}

// Bytes kept in the handle's head room, committed as they go: null if
// they don't fit.
static Str plughttpkeep(PlugHttp *h, Str b)
{
    if (b.len>PLUG_HTTPHEAD-h->top || !os_commit(h->region, h->top + b.len)) {
        return {};
    }
    u8 *d = (u8 *)h->region->base + h->top;
    copybytes(d, b.data, b.len);
    h->top += b.len;
    return {d, b.len};
}

// The import that opened a handle, as its log lines name it.
static Str plughttpname(PlugHttp *h)
{
    return h->agent ? Str("agent_http_open: ") : Str("http_open: ");
}

// The response ends early, with err: no more comes, and the bytes held
// back go, as a secret may begin in them.
static void plughttpfail(Plugin *p, PlugHttp *h, i32 err, Str why)
{
    plughttpstop(p, h);
    h->ended = 1;
    h->err   = err;
    h->len  -= h->pend;
    h->pend  = 0;
    pluglogf(p, PLOG_HOST, plughttpname(h), h->show, why);
}

// The body's bytes not yet released, released with the secrets taken
// out, but where one may begin, or all at the end (webrelease).
static void plughttpredact(Plugin *p, PlugHttp *h, Arena scratch, b32 end)
{
    WebHeld r = webrelease(scratch, h->buf, {h->len, h->pend}, p->conf.secretvalues, end);
    h->len  = r.len;
    h->pend = r.pend;
}

// The head's raw "Name: value\r\n" lines as http_head's JSON: names in
// lower case, a repeated header's values joined with ", ", secrets out.
static Str plughttphead(Plugin *p, Arena *a, i32 status, Str lines)
{
    struct Header { Str name; Str value; };
    Slice<Header> hs = {};
    for (Str rest = lines; rest.len;) {
        iz  end  = find(rest, "\r\n");
        Str line = end<0 ? rest : takehead(rest, end);
        rest = end<0 ? Str{} : cuthead(rest, end+2);
        iz  colon = find(line, ":");
        if (colon <= 0) {
            continue;
        }
        Str name = clone(a, trim(takehead(line, colon)));
        for (iz i = 0; i < name.len; i++) {
            name.data[i] = name[i]>='A' && name[i]<='Z' ? (u8)(name[i] + 32) : name[i];
        }
        Str value = webredact(a, trim(cuthead(line, colon+1)), p->conf.secretvalues);
        iz  k     = 0;
        for (; k<hs.len && !(hs[k].name==name); k++) {}
        if (k < hs.len) {
            hs[k].value = concat(a, concat(a, hs[k].value, ", "), value);
        } else {
            hs = push(a, hs, Header{name, value});
        }
    }
    Buf     b(a, 64 + 2*lines.len);
    JsonOut w = {&b};
    putobject(&w);
    putintkey(&w, "status", status);
    putkey(&w, "headers");
    putobject(&w);
    for (iz i = 0; i < hs.len; i++) {
        putstrkey(&w, hs[i].name, hs[i].value);
    }
    putend(&w);
    putend(&w);
    return finish(&b);
}

// A raw head's Location, else null: its "Name: value\r\n" lines.
static Str plughttplocation(Str lines)
{
    for (Str rest = lines; rest.len;) {
        iz  end  = find(rest, "\r\n");
        Str line = end<0 ? rest : takehead(rest, end);
        rest = end<0 ? Str{} : cuthead(rest, end+2);
        iz  colon = find(line, ":");
        if (colon>0 && equalfold(trim(takehead(line, colon)), "location")) {
            return trim(cuthead(line, colon+1));
        }
    }
    return {};
}

// A handle's request sent: its id, and its record's mailbox and limits.
// Returns 0 if it could not be begun.
static b32 plughttpgo(Plugin *p, PlugHttp *h, Arena a, Str method, Str url, Str headers,
                      Str body)
{
    HttpReq hr = {};
    hr.method    = method;
    hr.url       = url;
    hr.headers   = headers;
    hr.body      = body;
    hr.connectms = PLUG_CONNECTMS;
    hr.readms    = 0;  // its deadline governs
    hr.maxbytes  = (i64)1 << 30;
    hr.mbox      = p->net->mbox;
    hr.id        = h->id = (u64)1<<62 | ++p->net->serial;
    if (h->via == PH_FETCH) {
        // A GET as web_fetch's, which the computer makes as it makes
        // its own, its response coming back as it comes
        Buf     b(&a, 64 + url.len);
        JsonOut w = {&b};
        putobject(&w);
        putstrkey(&w, "url", url);
        putend(&w);
        hr.method  = "POST";
        hr.url     = "relay://fetch";
        hr.headers = "Content-Type: application/json\r\n";
        hr.body    = finish(&b);
    }
    if (h->via) {
        h->os = p->net->relay ? p->net->relay(p->net->ctx, &hr, h->sid, a) : 0;
    } else {
        hr.url = webtestat(&a, p->net->test, url);
        h->os  = os_http(p->os, &hr, a);
    }
    return h->os != 0;
}

// A response's record for a plugin's request, by its id: its head kept
// as http_head gives it, its body held for http_read, its end noted, and
// the call that waits for it resumed. Returns 0 if it's no plugin's.
static b32 plughttprecord(Plugin *list, Arena scratch, u32 type, u64 id, Str data)
{
    PlugSlot *s = 0;
    PlugHttp *h = 0;
    i32       k = 0;
    for (Plugin *q = list; !h && q; q = q->next) {
        for (Plugin *p = q; !h && p; p = p->succ) {
            for (i32 i = 0; !h && i<PLUG_SLOTS; i++) {
                for (k = 0; k<PLUG_HANDLES && p->slots[i].http[k].id!=id; k++) {}
                if (k < PLUG_HANDLES) {
                    s = &p->slots[i];
                    h = &s->http[k];
                }
            }
        }
    }
    if (!h) {
        return id>>62 == 1;  // closed since
    } else if (h->ended) {
        return 1;  // stopped: what still comes is dropped
    }
    Plugin   *p = s->p;
    PlugWait *w = &s->wait;
    b32       waits = w->kind==PW_HTTP && w->job==k+1 && !w->done;

    if (type==HTTP_HEAD && data.len>=4 && !h->status && h->agent &&
            get32(data)/100==3 && h->hops<WEB_REDIRECTS) {
        // As web_fetch, a redirect on the same host is followed
        Str         to = plughttplocation(cuthead(data, 4));
        WebRedirect d  = to.data ? webredirect(&scratch, h->url, to) : WebRedirect{};
        if (to.data && d.kind==WEBR_FOLLOW) {
            plughttpstop(p, h);
            h->hops++;
            h->url = plughttpkeep(h, d.url);
            if (!h->url.data || !plughttpgo(p, h, scratch, "GET", h->url, h->headers, {})) {
                plughttpfail(p, h, PLUG_EIO, Str(" failed: its redirect could not be followed"));
                if (waits) {
                    plugwaitdone(s, PLUG_EIO);
                }
            }
            return 1;
        }
    }

    if (type==HTTP_HEAD && data.len>=4 && !h->status) {
        i32 status = get32(data);
        Str head   = plughttphead(p, &scratch, status, cuthead(data, 4));
        h->head    = plughttpkeep(h, head);
        h->status  = status>0 ? status : 1;
        if (!h->head.data) {
            plughttpfail(p, h, PLUG_EIO, Str(" failed: its response's head is too large"));
            h->status = 0;
            if (waits) {
                plugwaitdone(s, PLUG_EIO);
            }
        } else if (waits) {
            plugwaitdone(s, k+1);
        }

    } else if (type==HTTP_BODY && h->status) {
        iz held = h->len - h->off;
        if (held+data.len > PLUG_HTTPBUF) {
            plughttpfail(p, h, PLUG_ELIMIT, Str(" held more than 16 MB unread, so it is stopped"));
        } else {
            if (h->len+data.len > PLUG_HTTPBUF) {
                __builtin_memmove(h->buf, h->buf + h->off, (uz)held);
                h->off = 0;
                h->len = held;
            }
            if (!os_commit(h->region, (iz)(PLUG_HTTPHEAD + h->len + data.len))) {
                plughttpfail(p, h, PLUG_EIO, Str(" failed: there isn't the memory for its body"));
            } else {
                copybytes(h->buf + h->len, data.data, data.len);
                h->len  += data.len;
                h->pend += data.len;
                plughttpredact(p, h, scratch, 0);
            }
        }
        if (waits) {
            plugwaitdone(s, 0);
        }

    } else if (type == HTTP_DONE) {
        i32 err = data.len>=4 ? get32(data) : HTTP_EIO;
        if (h->os && h->via) {
            p->net->free(p->net->ctx, h->os);  // it ended
            h->os = 0;
        } else if (h->os) {
            os_httpfree(p->os, (Http *)h->os);  // it ended
            h->os = 0;
        }
        if (err == HTTP_OK) {
            h->ended = 1;
            plughttpredact(p, h, scratch, 1);
        } else {
            Str why = webredact(&scratch, webline(&scratch, cuthead(data, 4), 300, 0),
                                p->conf.secretvalues);
            why = concat(&scratch, " failed: ", why.len ? why : Str("(no reason given)"));
            plughttpfail(p, h, err==HTTP_ETOOBIG ? PLUG_ELIMIT : PLUG_EIO, why);
        }
        if (waits) {
            plugwaitdone(s, h->status ? 0 : h->err ? h->err : PLUG_EIO);
        }
    }
    return 1;
}

// Open a handle of the slot's call, http[k] free, and send its request,
// url (secrets filled) shown as show (as they are named), its timeout ms
// (0 for none, a day at most), the call's time left if that is sooner.
// Returns the handle, or an error, logged.
static i32 plughttpstart(PlugSlot *s, Arena a, i32 k, Str method, Str url, Str headers,
                         Str body, Str show, i64 ms, b32 agent, i32 via = PH_DIRECT)
{
    Plugin *p = s->p;
    Str     name = agent ? Str("agent_http_open: ") : Str("http_open: ");
    Region *r    = os_reserve(p->os, PLUG_HTTPHEAD + PLUG_HTTPBUF + 4096);
    if (!r) {
        pluglogf(p, PLOG_HOST, name, "there isn't the memory for a request");
        return PLUG_EIO;
    }
    PlugHttp *h = &s->http[k];
    *h = {};
    h->region = r;
    h->buf    = (u8 *)r->base + PLUG_HTTPHEAD;
    h->agent  = agent;
    h->via    = via;
    h->show   = plughttpkeep(h, show);
    h->sid    = via==PH_FETCH && s->job ? plughttpkeep(h, s->job->who) : Str{};
    if (agent) {
        h->url     = plughttpkeep(h, url);
        h->headers = plughttpkeep(h, headers);
    }

    i64 now = os_ticks(p->os);
    ms = ms<86400000 ? ms : 86400000;  // a day at most
    h->deadline = ms ? now + ms*(PLUG_TICKS/1000) : 0;
    if (s->deadline && (!h->deadline || s->deadline<h->deadline)) {
        h->deadline = s->deadline;
    }
    if (!plughttpgo(p, h, a, method, url, headers, body)) {
        Str why = webredact(&a, os_lasterr(p->os, &a), p->conf.secretvalues);
        pluglogf(p, PLOG_HOST, name, h->show, " failed: ", why);
        plughttpclose(p, h);
        return PLUG_EIO;
    }
    return k + 1;
}

// http_open or agent_http_open called again, its wait for its head
// over: the handle, or the error that ended it.
static int plughttpopened(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    PlugWait *w = &s->wait;
    i32       r = w->result;
    PlugHttp *h = plughandle(s, (i32)w->job);
    if (r<0 && h) {
        plughttpclose(s->p, h);
    }
    c->slots[0] = (u32)r;
    *w = {};
    return SWASHM_OK;
}

// A plugin's http_open request, its JSON and body, checked against its
// configuration (its secrets, set or not, and for a delivered plugin's,
// far, the hosts it declares), then as it goes out: its URL and headers
// with its secrets filled, its identity.
// Refused: err (PLUG_EDENIED or PLUG_EINVAL) and why, to log after
// "http_open refused a request that ".
struct PlugReq {
    WebPlugReq q;
    i32        err;
    Str        why;
    Str        show;     // as logged: method and URL, secrets as {{NAME}}
    Str        url;      // filled, by plugreqfill
    Str        headers;
};

// Another machine's word isn't the plugin's: whoever has that machine may
// ask for anything in its name, so there its secrets, and this computer's
// network, are only for the hosts that it declares.
static PlugReq plugreqcheck(Arena *a, Arena x, PlugConf *c, Str req, Str body, b32 far)
{
    PlugReq    r     = {};
    Slice<Str> names = c->secretnames;
    r.q = webplugreq(a, x, req, body, names, {}, 1);
    u32 unset = 0;
    for (iz i = 0; i < names.len; i++) {
        unset |= (u32)!(c->secretset>>i & 1) << i;
    }
    if (r.q.err.data) {
        r.err = PLUG_EINVAL;
        r.why = r.q.err;
        return r;
    } else if (far && !webgranted(c->hosts, r.q.url)) {
        Str to = takehead(r.q.url, weborigin(r.q.url).end);
        r.err = PLUG_EDENIED;
        r.why = concat(a, concat(a, "goes to ", webline(a, to, 300, 0)),
                       Str(", which neither its manifest's hosts nor a url setting names, "
                           "as a delivered plugin's must"));
        return r;
    } else if (r.q.uses & unset) {
        iz i = 0;
        for (; !(r.q.uses & unset & 1u<<i); i++) {}
        r.err = PLUG_EDENIED;
        r.why = concat(a, concat(a, "names {{", names[i]), "}}, a secret that isn't set");
        return r;
    }
    Buf show(a, 512);
    print(&show, r.q.method);
    putbyte(&show, ' ');
    print(&show, webcut(r.q.url, 300));
    r.show = finish(&show);
    return r;
}

static void plugreqfill(PlugReq *r, Arena *a, PlugConf *c)
{
    Slice<Str> names  = c->secretnames;
    Slice<Str> values = c->secretvalues;
    Str filled = webfill(a, r->q.headers, names, values, 0);
    Buf hb(a, filled.len + 128);
    print(&hb, filled);
    print(&hb, "Accept-Encoding: identity\r\n");
    if (!r->q.agent) {
        print(&hb, "User-Agent: prospero/" PROSPERO_VERSION "\r\n");
    }
    r->headers = finish(&hb);
    r->url     = webfill(a, r->q.url, names, values, 1);
}

// What filling a checked request's secrets, and sending it, may take:
// its URL and headers some times over, with the longest secret, percent-
// encoded, wherever they may name one.
static i64 plugfillsize(PlugReq *r, PlugConf *c)
{
    i64 most = 0;
    for (iz i = 0; i < c->secretvalues.len; i++) {
        i64 n = 3*(i64)c->secretvalues[i].len;
        most  = n>most ? n : most;
    }
    i64 n       = 1024;
    Str parts[] = {r->q.url, r->q.headers};
    for (i32 k = 0; k < countof(parts); k++) {
        n += parts[k].len;
        for (iz i = 1; i < parts[k].len; i++) {
            n += parts[k][i-1]=='{' && parts[k][i]=='{' ? most : 0;
        }
    }
    return 6*n;
}

// A delivered plugin's request as its computer takes it (relay.cpp,
// relayplughttp): its JSON as a string on the first line, then its body.
static Str plugrelaybody(Arena *a, Str req, Str body)
{
    Buf     b(a, 2*req.len + body.len + 64);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "request", req);
    putend(&w);
    putbyte(&b, '\n');
    print(&b, body);
    return finish(&b);
}

// Send a request, and wait for its head: called again, the handle, or
// the error that ended it. A delivered plugin's goes through its
// computer, which fills its secrets and checks it again.
static int plug_httpopen(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    Plugin   *p = s->p;
    PlugWait *w = &s->wait;
    if (w->kind) {
        return plughttpopened(c);  // called again: its wait is over
    }
    i32 t    = 0;
    u8 *req  = plugguest(c, 0, c->slots[1], &t);
    u8 *body = req ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!body) {
        return t;
    }
    i32 reqlen  = PLUGARG(c, 1);
    i32 bodylen = PLUGARG(c, 3);
    if (swashm_charge(c, 256 + reqlen/4 + bodylen/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 k = 0;
    for (; k<PLUG_HANDLES && s->http[k].id; k++) {}
    b32 gift = p->conf.sha.len > 0;
    i32 err  = plugnowait(s);
    if (!err && (!p->net || !p->net->mbox)) {
        err = PLUG_EIO;
        pluglog(p, PLOG_HOST, "http_open: this engine has no network for plugins");
    } else if (!err && gift && !p->conf.net) {
        err = PLUG_EDENIED;
        pluglog(p, PLOG_HOST, "http_open: this machine has no network, so its plugins "
                              "reach none");
    } else if (!err && reqlen>PLUG_HTTPREQ) {
        err = PLUG_ELIMIT;
        pluglog(p, PLOG_HOST, "http_open refused a request whose JSON is over 1 MB");
    } else if (!err && bodylen>PLUG_BODYMAX) {
        err = PLUG_ELIMIT;
        pluglog(p, PLOG_HOST, "http_open refused a request whose body is over 16 MB");
    } else if (!err && k==PLUG_HANDLES) {
        err = PLUG_ELIMIT;
        pluglog(p, PLOG_HOST, "http_open refused a request: a call may have 8 open at once");
    } else if (!err && s->phase==PH_SERVICE && s->requests==PLUG_SVREQS) {
        err = PLUG_ELIMIT;
        pluglog(p, PLOG_HOST, "http_open refused a request: a call of its service may send "
                              "100");
    } else if (!err && !fits(&s->work, (iz)(2<<20) + 16*(iz)reqlen + (gift ? 4 : 1)*(iz)bodylen)) {
        err = PLUG_ELIMIT;  // read, checked and copied, more often to be relayed
        pluglog(p, PLOG_HOST, "http_open refused a request: this machine hasn't the memory "
                              "for one so large");
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }

    Arena   a = s->work;
    Arena   x = carve(&a, (iz)(1<<20) + 8*(iz)reqlen);
    PlugReq q = plugreqcheck(&a, x, &p->conf, {req, reqlen}, {body, bodylen}, gift);
    if (q.err) {
        pluglogf(p, PLOG_HOST, "http_open refused a request that ", q.why);
        c->slots[0] = (u32)q.err;
        return SWASHM_OK;
    }
    i32 handle = 0;
    i64 fill   = gift ? 0 : plugfillsize(&q, &p->conf);
    if (gift) {
        Str url = concat(&a, concat(&a, "relay://plugin/", p->name), "/http");
        Str rb  = plugrelaybody(&a, {req, reqlen}, {body, bodylen});
        handle  = plughttpstart(s, a, k, "POST", url, "Content-Type: application/json\r\n",
                                rb, q.show, q.q.timeout, 0, PH_PLUGIN);
    } else if (fill>PLUG_WORK || !fits(&a, (iz)fill)) {
        handle = PLUG_ELIMIT;
        pluglog(p, PLOG_HOST, "http_open refused a request that is too large with its "
                              "secrets");
    } else {
        plugreqfill(&q, &a, &p->conf);
        handle = plughttpstart(s, a, k, q.q.method, q.url, q.headers, q.q.body, q.show,
                               q.q.timeout, 0);
    }
    if (handle < 0) {
        c->slots[0] = (u32)handle;
        return SWASHM_OK;
    }
    s->requests++;
    w->kind = PW_HTTP;
    w->job  = handle;
    return SWASHM_YIELDED;
}

static int plug_httphead(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    PlugHttp *h = plughandle(s, PLUGARG(c, 0));
    i32       t = 0;
    if (swashm_charge(c, 16 + (h ? h->head.len/16 : 0))) {
        return SWASHM_OUTOFFUEL;
    } else if (!h) {
        c->slots[0] = (u32)PLUG_EINVAL;
        return SWASHM_OK;
    }
    i32 n = plugcopyout(c, 1, c->slots[2], h->head, &t);
    c->slots[0] = (u32)n;
    return t;
}

// Read more of a body, waiting until some arrives: called again, the
// wait's over, more arrived or the body ended.
static int plug_httpread(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    PlugWait *w   = &s->wait;
    i32       t   = 0;
    u8       *dst = plugguest(c, 1, c->slots[2], &t);
    if (!dst && t) {
        return t;
    } else if (w->kind) {
        i32 r = w->result;
        *w = {};
        if (r < 0) {
            c->slots[0] = (u32)r;
            return SWASHM_OK;
        }
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugHttp *h   = plughandle(s, PLUGARG(c, 0));
    i32       cap = PLUGARG(c, 2);
    if (!h || cap<=0) {
        c->slots[0] = (u32)PLUG_EINVAL;
        return SWASHM_OK;
    } else if (s->cancel) {
        c->slots[0] = (u32)PLUG_ECANCELED;
        return SWASHM_OK;
    }
    iz ready = h->len - h->pend - h->off;
    if (ready > 0) {
        iz n = ready<cap ? ready : cap;
        if (swashm_charge(c, n/16)) {
            return SWASHM_OUTOFFUEL;
        }
        copybytes(dst, h->buf + h->off, n);
        h->off += n;
        if (h->off == h->len) {
            h->off = h->len = 0;
        }
        c->slots[0] = (u32)n;
        return SWASHM_OK;
    } else if (h->ended) {
        c->slots[0] = (u32)h->err;  // 0 at its end
        return SWASHM_OK;
    }
    i32 err = plugnowait(s);
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    w->kind = PW_HTTP;
    w->job  = PLUGARG(c, 0);
    return SWASHM_YIELDED;
}

static int plug_httpclose(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugHttp *h = plughandle(s, PLUGARG(c, 0));
    if (h) {
        plughttpclose(s->p, h);
    }
    return SWASHM_OK;
}


// Connections
//
// A plugin's connections go where it says, each on a thread of the
// platform's (os_net), which does its TLS and posts its records through
// the engine's mailbox to plugnetrecord, by id. They are its instance's,
// and end with it (plugdiscard). What comes is held until read, up to
// PLUG_NETBUF, whether a call runs or not: past that the platform stops
// receiving, until it is given room again (plugnetroom).
//
// Secrets. One goes out where a write names it as {{NAME}} (PLUG_FILL),
// only under TLS or on a connection opened to have none (PLUG_PLAIN), and
// so does what goes out by PLUG_BASE64, a login. What comes back isn't
// searched for them, as taking one out would break the protocols' lengths,
// but the log is.
//
// TLS begun late (net_tls). What came in the clear and wasn't read could be
// anyone's, put in to pass for the server's under TLS. So it ends the
// connection: what is held as TLS is asked for, what comes from then until
// it is there, and, by the platform, what hadn't been received.
//
// Descriptors. A handle is a number of WASI's, where reading and writing,
// shutting down and polling one are, on the same bytes and by the same
// waits (see "WASI's connections"). Only there may a write end before its
// bytes are out (WASI_NONBLOCK): so what follows it here waits for them
// first (PN_DRAIN).

static i32  plugfdcount(PlugInst *in);
static void plugfdconn(PlugSlot *s, PlugConn *n);

// The connection a plugin's number names, if open, else null.
static PlugConn *plugconn(PlugSlot *s, i32 handle)
{
    PlugFile *f = s->inst && handle>=0 && handle<PLUG_FDS ? s->inst->fds[handle] : 0;
    return f ? f->conn : 0;
}

// Closed and let go by the platform, if it hasn't been.
static void plugconnstop(Plugin *p, PlugConn *n)
{
    if (n->os) {
        os_netclose(p->os, n->os);
        n->os = 0;
    }
}

static void plugconnclose(PlugSlot *s, PlugConn *n)
{
    plugconnstop(s->p, n);
    if (n->region) {
        os_release(s->p->os, n->region);
    }
    s->inst->fds[n->fd] = 0;
    *n = {};
}

// Every connection of the slot's closed, as its instance ends.
static void plugconnsend(PlugSlot *s)
{
    for (i32 i = 0; i < PLUG_CONNS; i++) {
        if (s->conns[i].id) {
            plugconnclose(s, &s->conns[i]);
        }
    }
}

// It ends early, why logged after its name: no more comes.
static void plugconnfail(Plugin *p, PlugConn *n, Str what, Str why)
{
    plugconnstop(p, n);
    n->ended = 1;
    n->err   = PLUG_EIO;
    pluglogf(p, PLOG_HOST, what, n->show, why);
}

// Tell the platform of the bytes read since it was last told, whose room
// it has again.
static void plugnetroom(Plugin *p, PlugConn *n)
{
    if (n->owed && n->os) {
        os_netroom(p->os, n->os, n->owed);
    }
    n->owed = 0;
}

// The first len bytes held have been read.
static void plugnettake(Plugin *p, PlugConn *n, iz len)
{
    n->off  += len;
    n->owed += len;
    if (n->off == n->len) {
        n->off = n->len = 0;
    }
    if (n->owed >= PLUG_NETOWED) {
        plugnetroom(p, n);
    }
}

static void plugnetsend(Plugin *p, PlugConn *n, Str s)
{
    n->sending = 1;
    os_netsend(p->os, n->os, s);
}

// Whether reading or writing (POLL_*) would not wait: also as it fails, or
// is at the end.
static b32 plugnetready(PlugConn *n, i32 polls)
{
    return (polls&POLL_READ  && (n->len>n->off || n->ended || n->deaf)) ||
           (polls&POLL_WRITE && (!n->sending || n->ended || n->cutoff || n->shut));
}

// A host as os_net takes one: a name, or an IP address, IPv6's without
// brackets.
static b32 plugnethost(Str host)
{
    if (host.len > 255) {
        return 0;
    } else if (find(host, ":") < 0) {
        return webhostdots(host) >= 0;
    }
    i32 colons = 0;
    for (iz i = 0; i < host.len; i++) {
        u8 c = host[i];
        if (!jphex(c) && c!=':' && c!='.') {
            return 0;
        }
        colons += c == ':';
    }
    return colons > 1;
}

// A connection's record, by its id: it is up, or has its TLS, its bytes
// held for net_read and net_line, its end noted, and the call that waits
// for it resumed. Returns 0 if it's no plugin's.
static b32 plugnetrecord(Plugin *list, Arena scratch, u32 type, u64 id, Str data)
{
    PlugSlot *s = 0;
    PlugConn *n = 0;
    i32       k = 0;
    for (Plugin *q = list; !n && q; q = q->next) {
        for (Plugin *p = q; !n && p; p = p->succ) {
            for (i32 i = 0; !n && i<PLUG_SLOTS; i++) {
                for (k = 0; k<PLUG_CONNS && p->slots[i].conns[k].id!=id; k++) {}
                if (k < PLUG_CONNS) {
                    s = &p->slots[i];
                    n = &s->conns[k];
                }
            }
        }
    }
    if (!n) {
        return id>>62 == 1;  // closed since
    } else if (n->ended) {
        return 1;  // stopped: what still comes is dropped
    }
    Plugin   *p  = s->p;
    PlugWait *w  = &s->wait;
    b32       in = w->kind==PW_NET && !w->done;
    i32       op = in && w->job==n->fd ? w->op : (i32)PN_NONE;
    // What a wait gets as no more comes: what waits to go on finds it so
    i32       no = op==PN_READ || op==PN_LINE || op==PN_DRAIN ? 0 : PLUG_EIO;

    if (type == NET_UP) {
        n->up  = 1;
        n->tls = n->wants;
        if (op==PN_OPEN || op==PN_TLS) {
            plugwaitdone(s, op==PN_OPEN ? n->fd : 0);
        }

    } else if (type == NET_DATA) {
        iz  held = n->len - n->off;
        b32 slip = n->wants && !n->tls;
        if (slip || data.len>PLUG_NETBUF-held) {
            plugconnfail(p, n, slip ? Str("net_tls: ") : Str{},
                         slip ? Str(" sent more before its TLS began, which could be anyone's, "
                                    "so it is closed")
                              : Str(" gave more than there was room for (a bug)"));
            if (op) {
                plugwaitdone(s, slip ? PLUG_EIO : no);
            }
        } else if (n->deaf) {
            n->dropped += data.len;
            if (n->dropped <= PLUG_NETDROP) {
                n->owed += data.len;
                plugnetroom(p, n);
            }
        } else {
            if (data.len > PLUG_NETBUF-n->len) {
                __builtin_memmove(n->buf, n->buf + n->off, (uz)held);
                n->off = 0;
                n->len = held;
            }
            copybytes(n->buf + n->len, data.data, data.len);
            n->len += data.len;
            held   += data.len;
            // What was held has no newline, or it wouldn't wait for a line
            if (((op==PN_READ || op==PN_LINE) && held>=w->want) ||
                (op==PN_LINE && find(data, "\n")>=0)) {
                plugwaitdone(s, 0);
            }
        }

    } else if (type == NET_SENT) {
        n->sending = 0;
        if (op==PN_WRITE || op==PN_DRAIN) {
            plugwaitdone(s, 0);
        }

    } else if (type == NET_END) {
        i32 err   = data.len>=4 ? get32(data) : HTTP_EIO;
        b32 early = !n->up || (n->wants && !n->tls);
        if (err==HTTP_OK && !early) {
            plugconnstop(p, n);
            n->ended = 1;
            if (op == PN_WRITE) {
                pluglogf(p, PLOG_HOST, "net_write: ", n->show, " ended it before it was sent");
            }
        } else {
            Str why = webredact(&scratch, webline(&scratch, cuthead(data, data.len<4 ? 0 : 4),
                                                  300, 0),
                                p->conf.secretvalues);
            why = concat(&scratch, early ? Str(" failed: ") : Str(" broke: "),
                         why.len ? why : err==HTTP_OK ? Str("the server ended it")
                                                      : Str("(no reason given)"));
            plugconnfail(p, n, !n->up ? Str("net_open: ") : early ? Str("net_tls: ") : Str{},
                         why);
        }
        if (op) {
            plugwaitdone(s, no);
        }
    }
    if (in && !w->done && w->op==PN_POLL && plugnetready(n, n->polls)) {
        plugwaitdone(s, 0);
    }
    return 1;
}

// The call waits for op of handle: what a net_* import returns.
static int plugnetwait(PlugSlot *s, i32 op, i32 handle, i64 until = 0, i32 want = 0)
{
    PlugWait *w = &s->wait;
    w->kind  = PW_NET;
    w->op    = op;
    w->job   = handle;
    w->until = until;
    w->want  = want;
    return SWASHM_YIELDED;
}

// net_open, net_tls or net_write called again, its wait over: its result.
// An opening that failed or was cut off leaves nothing open, nor does a
// TLS, and after a write that was, nobody knows how much of it is out. One
// that was still waiting to begin left it as it is.
static int plugnetended(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    PlugWait *w = &s->wait;
    PlugConn *n = plugconn(s, (i32)w->job);
    if (w->result<0 && n && w->op==PN_WRITE) {
        n->cutoff = 1;
    } else if (w->result<0 && n && w->op!=PN_DRAIN) {
        plugconnclose(s, n);
    }
    c->slots[0] = (u32)w->result;
    *w = {};
    return SWASHM_OK;
}

// Whether an import called again waited for an earlier write alone, and now
// goes on as if called for the first time.
static b32 plugnetdrained(PlugSlot *s)
{
    PlugWait *w = &s->wait;
    b32       r = w->kind==PW_NET && w->op==PN_DRAIN && w->result>=0;
    if (r) {
        *w = {};
    }
    return r;
}

// Whether the call waits, before it closes a connection, for a write that
// has ended but isn't out, as closing would drop it. Not for long, nor where
// it may not. Called again, it doesn't.
static b32 plugnetlinger(PlugSlot *s, PlugConn *n)
{
    if (s->wait.kind) {
        s->wait = {};
        return 0;
    } else if (!n->sending || n->cutoff || n->ended || plugnowait(s)) {
        return 0;
    }
    plugnetwait(s, PN_DRAIN, n->fd, os_ticks(s->p->os) + PLUG_NETLINGER);
    return 1;
}

static int plug_netopen(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    Plugin   *p = s->p;
    if (s->wait.kind) {
        return plugnetended(c);
    }
    i32 t    = 0;
    u8 *name = plugguest(c, 0, c->slots[1], &t);
    if (!name && t) {
        return t;
    }
    Str host  = {name, PLUGARG(c, 1)};
    i32 port  = PLUGARG(c, 2);
    i32 flags = PLUGARG(c, 3);
    if (swashm_charge(c, 256 + host.len/4)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 k = 0;
    for (; k<PLUG_CONNS && s->conns[k].id; k++) {}
    i32 err = plugnowait(s);
    Str why = {};
    if (err) {
        // it may not wait, or no more
    } else if (p->conf.sha.len) {
        err = PLUG_EDENIED;
        why = ": a delivered plugin has none, as its network is that of the computer it "
              "comes from. With remote = no in its section there, it runs on that computer "
              "alone";
    } else if (!p->net || !p->net->mbox) {
        err = PLUG_EIO;
        why = ": this engine has no network for plugins";
    } else if (flags&~(PLUG_TLS|PLUG_PLAIN) || flags==(PLUG_TLS|PLUG_PLAIN)) {
        err = PLUG_EINVAL;
        why = ": its flags are PROSPERO_TLS, PROSPERO_PLAIN or neither";
    } else if (!plugnethost(host)) {
        err = PLUG_EINVAL;
        why = ": its host is neither a name nor an IP address";
    } else if (port<1 || port>65535) {
        err = PLUG_EINVAL;
        why = ": its port isn't from 1 to 65535";
    } else if (k == PLUG_CONNS) {
        err = PLUG_ELIMIT;
        why = ": an instance may have 8 open at once";
    } else if (plugfdcount(s->inst) == PLUG_FILES) {
        err = PLUG_ELIMIT;
        why = ": an instance may have 64 files and connections open at once";
    } else if (s->phase==PH_SERVICE && s->requests==PLUG_SVREQS) {
        err = PLUG_ELIMIT;
        why = ": a call of its service may open 100, its HTTP requests among them";
    }
    if (err) {
        if (why.len) {
            pluglogf(p, PLOG_HOST, "net_open refused a connection", why);
        }
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }

    Region *r = os_reserve(p->os, PLUG_NETNAME + PLUG_NETBUF + 4096);
    if (!r || !os_commit(r, PLUG_NETNAME + PLUG_NETBUF)) {
        if (r) os_release(p->os, r);
        pluglog(p, PLOG_HOST, "net_open: there isn't the memory for a connection");
        c->slots[0] = (u32)PLUG_EIO;
        return SWASHM_OK;
    }
    PlugConn *n = &s->conns[k];
    Arena     m = {r->base, r->base + PLUG_NETNAME};
    b32       v6 = find(host, ":") >= 0;
    Buf       b(&m, PLUG_NETNAME);
    print(&b, v6 ? Str("[") : Str{});
    print(&b, host);
    print(&b, v6 ? Str("]:") : Str(":"));
    print(&b, (i64)port);
    *n = {};
    n->region = r;
    n->show   = finish(&b);
    n->buf    = (u8 *)r->base + PLUG_NETNAME;
    n->plain  = !!(flags & PLUG_PLAIN);
    n->wants  = !!(flags & PLUG_TLS);
    n->id     = (u64)1<<62 | ++p->net->serial;
    plugfdconn(s, n);
    pluglogf(p, PLOG_HOST, "net_open: connecting to ", n->show,
             n->wants ? Str(", with TLS") :
             n->plain ? Str(", never with TLS: secrets go there in the clear")
                      : Str(", without TLS until it asks for it"));

    NetReq q = {};
    q.host      = host;
    q.port      = port;
    q.tls       = n->wants;
    q.connectms = PLUG_CONNECTMS;
    q.room      = PLUG_NETBUF;
    q.mbox      = p->net->mbox;
    q.id        = n->id;
    n->os = os_net(p->os, &q, s->work);
    if (!n->os) {
        Arena a = s->work;
        Str   e = webredact(&a, os_lasterr(p->os, &a), p->conf.secretvalues);
        pluglogf(p, PLOG_HOST, "net_open: ", n->show, " failed: ", e);
        plugconnclose(s, n);
        c->slots[0] = (u32)PLUG_EIO;
        return SWASHM_OK;
    }
    s->requests++;
    return plugnetwait(s, PN_OPEN, n->fd);
}

static int plug_nettls(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    Plugin   *p = s->p;
    if (s->wait.kind && !plugnetdrained(s)) {
        s->wait.op = PN_TLS;  // cut off before it began, it is closed too
        return plugnetended(c);
    } else if (swashm_charge(c, 256)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugConn *n = plugconn(s, PLUGARG(c, 0));
    if (!n) {
        c->slots[0] = (u32)PLUG_ENOTFOUND;
        return SWASHM_OK;
    }
    i32 err = plugnowait(s);
    Str why = {};
    if (err) {
        // it may not wait, or no more
    } else if (n->plain || n->tls) {
        err = PLUG_EINVAL;
        why = n->tls ? Str(" has TLS already, so it is closed")
                     : Str(" was opened as one that never has TLS, so it is closed");
    } else if (n->len > n->off) {
        err = PLUG_EIO;
        why = " sent more before TLS than the plugin read, which could be anyone's, so it "
              "is closed";
    } else if (n->ended || n->cutoff || n->shut || n->deaf) {
        err = PLUG_EIO;
        why = n->ended  ? Str(" had ended") :
              n->cutoff ? Str(" had a write cut off, so it is closed")
                        : Str(" was shut down, so it is closed");
    }
    if (err) {
        if (why.len) {
            pluglogf(p, PLOG_HOST, "net_tls: ", n->show, why);
        }
        plugconnclose(s, n);
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    } else if (n->sending) {
        return plugnetwait(s, PN_DRAIN, n->fd);
    }
    plugnetroom(p, n);
    n->wants = 1;
    os_nettls(p->os, n->os);
    return plugnetwait(s, PN_TLS, PLUGARG(c, 0));
}

// Read what is held, or with line, up to its first newline, waiting for
// that until some came, or the time that the plugin gives is over: called
// again, the wait's over, and what is held is there to take, or the
// connection has ended.
static int plugnetread(swashm_Call *c, b32 line)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    PlugWait *w   = &s->wait;
    i32       t   = 0;
    u8       *dst = plugguest(c, 1, c->slots[2], &t);
    if (!dst && t) {
        return t;
    } else if (w->kind) {
        i32 r = w->result;
        *w = {};
        if (r < 0) {
            c->slots[0] = (u32)r;
            return SWASHM_OK;
        }
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugConn *n   = plugconn(s, PLUGARG(c, 0));
    i32       cap = PLUGARG(c, 2);
    i32       ms  = PLUGARG(c, 3);
    i32       err = plugnowait(s);
    err = err ? err : !n ? PLUG_ENOTFOUND : cap<=0 ? PLUG_EINVAL : 0;
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }

    iz held = n->len - n->off;
    iz most = cap<PLUG_NETBUF ? cap : (iz)PLUG_NETBUF;
    iz got  = held<most ? held : most;
    if (swashm_charge(c, got/16)) {
        return SWASHM_OUTOFFUEL;
    }
    if (line) {
        iz end = find({n->buf + n->off, got}, "\n");
        got = end>=0 ? end+1 : got==most || n->ended ? got : 0;
    }
    if (got) {
        copybytes(dst, n->buf + n->off, got);
        plugnettake(s->p, n, got);
        c->slots[0] = (u32)got;
        return SWASHM_OK;
    }
    plugnetroom(s->p, n);  // all of it, as what it is after may need it
    if (n->ended || n->deaf || !ms) {
        c->slots[0] = (u32)(n->deaf ? 0 : n->ended ? n->err : (i32)PLUG_ETIMEOUT);
        return SWASHM_OK;
    }
    i64 until = ms<0 ? 0 : os_ticks(s->p->os) + (i64)ms*(PLUG_TICKS/1000);
    return plugnetwait(s, line ? PN_LINE : PN_READ, PLUGARG(c, 0), until, line ? (i32)most : 1);
}

static int plug_netread(swashm_Call *c) { return plugnetread(c, 0); }
static int plug_netline(swashm_Call *c) { return plugnetread(c, 1); }

// What a write with flags sends of src: with its secrets filled in, then
// as base64. Refused, err and why, to log after the connection's name.
struct PlugNetOut {
    Str out;
    i32 err;
    Str why;
};

static PlugNetOut plugnetfill(Arena *a, PlugConf *c, Str src, i32 flags)
{
    PlugNetOut r = {};
    r.out = src;
    if (flags & PLUG_FILL) {
        WebNames n = webnames(src, c->secretnames);
        if (n.bad.data) {
            r.err = PLUG_EINVAL;
            r.why = concat(a, concat(a, " isn't sent ", webbadname(a, n.bad)),
                           Str(", which isn't one of the plugin's secrets"));
            return r;
        }
        i64 most = 0;  // bytes of the longest secret
        for (iz i = 0; i < c->secretnames.len; i++) {
            if (n.uses>>i & ~c->secretset>>i & 1) {
                r.err = PLUG_EDENIED;
                r.why = concat(a, concat(a, " isn't sent {{", c->secretnames[i]),
                               Str("}}, a secret that isn't set"));
                return r;
            }
            most = c->secretvalues[i].len>most ? c->secretvalues[i].len : most;
        }
        i64 need = src.len + 64;
        for (iz i = 1; i < src.len; i++) {
            need += src[i-1]=='{' && src[i]=='{' ? most : 0;
        }
        if (need>PLUG_WORK/4 || !fits(a, (iz)(3*need))) {  // as its buffer grows
            r.err = PLUG_ELIMIT;
            r.why = " isn't sent a write that is too large with its secrets";
            return r;
        }
        r.out = webfill(a, src, c->secretnames, c->secretvalues, 0);
    }
    if (flags & PLUG_BASE64) {
        if (!fits(a, r.out.len/3*4 + 64)) {
            r.err = PLUG_ELIMIT;
            r.why = " isn't sent a write that is too large in base64";
            return r;
        }
        r.out = base64(a, r.out);
    }
    return r;
}

static int plug_netwrite(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    Plugin   *p = s->p;
    if (s->wait.kind && !plugnetdrained(s)) {
        return plugnetended(c);
    }
    i32 t   = 0;
    u8 *src = plugguest(c, 1, c->slots[2], &t);
    if (!src && t) {
        return t;
    }
    i32 len   = PLUGARG(c, 2);
    i32 flags = PLUGARG(c, 3);
    if (swashm_charge(c, 64 + len/(flags ? 4 : 16))) {
        return SWASHM_OUTOFFUEL;
    }
    PlugConn  *n = plugconn(s, PLUGARG(c, 0));
    Arena      a = s->work;
    PlugNetOut o = {};
    o.err = plugnowait(s);
    if (o.err) {
        // it may not wait, or no more
    } else if (!n) {
        o.err = PLUG_ENOTFOUND;
    } else if (flags & ~(PLUG_FILL|PLUG_BASE64)) {
        o.err = PLUG_EINVAL;
    } else if (len > PLUG_NETWRITE) {
        o.err = PLUG_ELIMIT;
    } else if (flags && !n->tls && !n->plain) {
        o.err = PLUG_EDENIED;
        o.why = flags & PLUG_FILL
              ? Str(" has no TLS, so a secret is held back from it")
              : Str(" has no TLS, so what PROSPERO_BASE64 encodes is held back from it");
    } else if (n->ended || n->cutoff || n->shut) {
        o.err = PLUG_EIO;
        o.why = n->ended  ? Str(" had ended") :
                n->cutoff ? Str(" had a write cut off, so it takes no more")
                          : Str(" was shut down for writing, so it takes no more");
    } else if (len && n->sending) {
        return plugnetwait(s, PN_DRAIN, n->fd);
    } else {
        o = plugnetfill(&a, &p->conf, {src, len}, flags);
    }
    if (o.why.len) {
        pluglogf(p, PLOG_HOST, "net_write: ", n->show, o.why);
    }
    if (o.err || !o.out.len) {
        c->slots[0] = (u32)o.err;
        return SWASHM_OK;
    }
    plugnetsend(p, n, o.out);
    return plugnetwait(s, PN_WRITE, n->fd);
}

static int plug_netclose(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugConn *n = plugconn(s, PLUGARG(c, 0));
    if (n && plugnetlinger(s, n)) {
        return SWASHM_YIELDED;
    } else if (n) {
        plugconnclose(s, n);
    }
    return SWASHM_OK;
}


// The agent's authority
//
// An agent_* import's request is the engine's to serve, as the agent's
// own tools would serve it, for the session of the call (engine.cpp,
// "Acting for the agent"): in a region of its own, with its strings and
// room for its answer, as a file job's, the call waiting for it
// (PW_AGENT). After each step of the plugins, the engine takes the
// requests not yet taken (plugagentnext) and answers each, at once or
// once the user answers its ask (plugagentdone), the call's time stopped
// while it asks (plugpause). A fetch's answer is a handle of the call's,
// as http_open's, opened by the engine (plugagentfetch): the call then
// waits for its head.

enum : i32 {
    PA_READ = 1,
    PA_WRITE,
    PA_STAT,
    PA_LIST,
    PA_FETCH,
    PA_NOTIFY,     // prospero_notify: a notice for a session's agent
    PA_JOBREAD,    // prospero_job_read: a background job's output
    PA_COMPACT,    // prospero_compact: a compaction of a session's context
};

enum : i32 {
    PLUG_WAKE       = 1,        // prospero_notify's and prospero_compact's flags
    PLUG_SUMMARY    = 2,        // prospero_compact's: its text is the summary
    PLUG_OUTSIDE    = 4,        // prospero_notify's: its text comes from outside
    PLUG_NOTICEMAX  = 16 << 10, // a notice's bytes
    PLUG_FOCUSMAX   = 4 << 10,  // a compaction's focus's, as the user's
    PLUG_SUMMARYMAX = 64 << 10, // and its summary's, given by the plugin
};

struct PlugAgent {
    i32 op;        // PA_*
    i32 mode;      // PA_WRITE's: PF_REPLACE etc.; PA_NOTIFY's, PA_COMPACT's flags
    i64 off;       // PA_READ's, PA_JOBREAD's
    i64 job;       // PA_JOBREAD's
    Str sid;       // PA_NOTIFY's, PA_JOBREAD's and PA_COMPACT's session
    iz  cap;       // the room for the answer
    i64 timeout;   // PA_FETCH's, in milliseconds: 0 for the call's time left
    Str path;      // as the plugin gave it, but for PA_FETCH
    Str data;      // PA_WRITE's, PA_NOTIFY's text, PA_COMPACT's focus or summary
    Str url;       // PA_FETCH's, as the plugin gave it
    b32 taken;     // by the engine, to serve
    b32 allowed;   // by the user: served without asking again
    GuardPath gp;  // and its path as the user saw it (Ask, in the session's perm)
    u8 *room;      // cap bytes, for the answer
};

// Why the call running may not make a request of op for the agent, as
// the import's error, else 0: only a tool's call may, or a judgment's or
// a skill's but for a write, and not once it is cancelled. A notice is a
// record's call's, or its service's; a job's output and a compaction, a
// record's or a tool's.
static i32 plugagentphase(PlugSlot *s, i32 op)
{
    i32 err  = plugnowait(s);
    b32 job  = s->phase==PH_JOB && (plugworks(s->jobkind) || s->jobkind==PJ_JUDGE);
    b32 tool = s->phase==PH_JOB && s->jobkind==PJ_TOOL;
    b32 rec  = s->phase == PH_RECORD;
    if (err) {
        return err;
    } else if (op == PA_NOTIFY ? !rec && s->phase!=PH_SERVICE :
               op==PA_JOBREAD || op==PA_COMPACT ? !rec && !tool :
               !job || (op==PA_WRITE && !tool)) {
        return PLUG_EBADCALL;
    } else if (!s->p->net) {
        return PLUG_EFAIL;  // no engine to serve it
    }
    return 0;
}

// Begin an agent_* import's request q: its call and path checked, then
// q, its strings and room for its answer in a region of its own, and the
// call waits for the engine. Returns what the import returns:
// SWASHM_YIELDED to wait, else SWASHM_OK with an error for its result.
static int plugagentbegin(swashm_Call *c, PlugAgent *q)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    Plugin   *p   = s->p;
    i32       err = plugagentphase(s, q->op);
    if (!err && q->op<=PA_LIST) {
        err = plugpathbytes(q->path);
    }
    iz      head = ((iz)sizeof(PlugAgent) + 15) & ~(iz)15;
    iz      size = head + q->path.len + q->data.len + q->url.len + q->sid.len + q->cap;
    Region *r    = 0;
    if (!err) {
        r = os_reserve(p->os, size + 4096);
        if (!r || !os_commit(r, size)) {
            if (r) os_release(p->os, r);
            err = PLUG_EFAIL;  // no memory for it
        }
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }

    PlugAgent *a  = (PlugAgent *)r->base;
    u8        *at = (u8 *)r->base + head;
    *a = *q;
    Str *parts[] = {&a->path, &a->data, &a->url, &a->sid};
    for (i32 i = 0; i < countof(parts); i++) {
        Str from = *parts[i];
        copybytes(at, from.data, from.len);
        *parts[i] = {at, from.len};
        at += from.len;
    }
    a->room = at;

    PlugWait *w = &s->wait;
    w->kind   = PW_AGENT;
    w->job    = (i64)++p->net->serial;
    w->region = r;
    return SWASHM_YIELDED;
}

static int plug_agentfsread(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *dst  = path ? plugguest(c, 3, c->slots[4], &t) : 0;
    if (!dst) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, dst);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i64 off = (i64)c->slots[2];
    i32 cap = PLUGARG(c, 4);
    if (off<0 || cap>PLUG_FSMAX) {
        c->slots[0] = (u32)(off<0 ? PLUG_EINVAL : PLUG_ELIMIT);
        return SWASHM_OK;
    }
    PlugAgent q = {};
    q.op   = PA_READ;
    q.off  = off;
    q.cap  = cap;
    q.path = plugfspath(c, path);
    return plugagentbegin(c, &q);
}

static int plug_agentfswrite(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *src  = path ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!src) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, 0);
    }
    i32 len  = PLUGARG(c, 3);
    i32 mode = PLUGARG(c, 4);
    if (swashm_charge(c, 64 + (PLUGARG(c, 1) + len)/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len>PLUG_FSMAX || mode<PF_REPLACE || mode>PF_CREATE) {
        c->slots[0] = (u32)(len>PLUG_FSMAX ? PLUG_ELIMIT : PLUG_EINVAL);
        return SWASHM_OK;
    }
    PlugAgent q = {};
    q.op   = PA_WRITE;
    q.mode = mode;
    q.path = plugfspath(c, path);
    q.data = {src, len};
    return plugagentbegin(c, &q);
}

static int plug_agentfsstat(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *st   = path ? plugguest(c, 2, 24, &t) : 0;
    if (!st) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, st);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugAgent q = {};
    q.op   = PA_STAT;
    q.cap  = 24;
    q.path = plugfspath(c, path);
    return plugagentbegin(c, &q);
}

static int plug_agentfslist(swashm_Call *c)
{
    i32 t    = 0;
    u8 *path = plugguest(c, 0, c->slots[1], &t);
    u8 *dst  = path ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!dst) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, dst);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 1)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 cap = PLUGARG(c, 3);
    PlugAgent q = {};
    q.op   = PA_LIST;
    q.cap  = cap<PLUG_FSMAX ? cap : (i32)PLUG_FSMAX;
    q.path = plugfspath(c, path);
    return plugagentbegin(c, &q);
}

// A GET of a URL, as web_fetch would make it: its request is JSON,
// {"url": "https://...", "timeout": 30000}, with only url required.
// Called again: the handle, or the error that ended it.
static int plug_agenthttpopen(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    Plugin   *p = s->p;
    PlugWait *w = &s->wait;
    if (w->kind == PW_AGENT) {
        return plugfsend(c, 0);  // answered without a handle: an error
    } else if (w->kind) {
        return plughttpopened(c);
    }
    i32 t    = 0;
    u8 *req  = plugguest(c, 0, c->slots[1], &t);
    u8 *body = req ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!body) {
        return t;
    }
    i32 reqlen  = PLUGARG(c, 1);
    i32 bodylen = PLUGARG(c, 3);
    if (swashm_charge(c, 256 + reqlen/4)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 k = 0;
    for (; k<PLUG_HANDLES && s->http[k].id; k++) {}
    PlugAgent q   = {};
    i32       err = plugagentphase(s, PA_FETCH);
    Str       why = {};
    q.op = PA_FETCH;
    if (!err && reqlen>PLUG_HTTPREQ) {
        err = PLUG_ELIMIT;
        why = "a request whose JSON is over 1 MB";
    } else if (!err && bodylen) {
        err = PLUG_EINVAL;
        why = "a request with a body: it only GETs, as web_fetch does";
    } else if (!err && k==PLUG_HANDLES) {
        err = PLUG_ELIMIT;
        why = "a request: a call may have 8 open at once";
    } else if (!err) {
        Arena   a = s->work;
        JsonDoc d = jsonparse(&a, {req, reqlen});
        b32     ok = d.root->type == JSON_OBJECT;
        for (Json *m = ok ? d.root->child : 0; m; m = m->next) {
            if (m->key=="url" && m->type==JSON_STRING && m->str.len) {
                q.url = m->str;  // in the work arena, until copied (plugagentbegin)
            } else if (m->key=="timeout" && jsonint(m, 0)>0) {
                q.timeout = jsonint(m, 0);
            } else {
                ok = 0;
            }
        }
        if (!ok || !q.url.len) {
            err = PLUG_EINVAL;
            why = "a request that isn't {\"url\": \"...\", \"timeout\": ms}";
        }
    }
    if (why.len) {
        pluglogf(p, PLOG_HOST, "agent_http_open refused ", why);
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    return plugagentbegin(c, &q);
}

// A notice for the agent of session sid, as JSON names it, which it
// reads at its next request; with PLUG_WAKE, an idle session starts a
// turn for it, and with PLUG_OUTSIDE, its text is a stranger's
// (engine.cpp, "Plugins' notices"). A record's call, or its service's.
static int plug_notify(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    i32 t    = 0;
    u8 *sid  = plugguest(c, 0, c->slots[1], &t);
    u8 *text = sid ? plugguest(c, 2, c->slots[3], &t) : 0;
    if (!text) {
        return t;
    } else if (s->wait.kind) {
        s->p->svtold += s->phase==PH_SERVICE && !s->wait.result;
        return plugfsend(c, 0);
    }
    i32 sidlen = PLUGARG(c, 1);
    i32 len    = PLUGARG(c, 3);
    i32 flags  = PLUGARG(c, 4);
    if (swashm_charge(c, 64 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len > PLUG_NOTICEMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    } else if (!len || !sidlen || sidlen>256 || flags&~(PLUG_WAKE|PLUG_OUTSIDE)) {
        c->slots[0] = (u32)PLUG_EINVAL;
        return SWASHM_OK;
    }
    PlugAgent q = {};
    q.op   = PA_NOTIFY;
    q.mode = flags;
    q.sid  = {sid, sidlen};
    q.data = {text, len};
    return plugagentbegin(c, &q);
}

// A compaction of session sid's context, as JSON names it, before its
// next request, keeping more detail of text, a focus (empty for none);
// with PLUG_SUMMARY, text is the summary itself; with PLUG_WAKE, an idle
// session compacts at once (engine.cpp, plugcompactreq). A record's
// call, or a tool's for its own session.
static int plug_compact(swashm_Call *c)
{
    i32 t    = 0;
    u8 *sid  = plugguest(c, 0, c->slots[1], &t);
    u8 *text = t ? 0 : plugguest(c, 2, c->slots[3], &t);  // null if empty
    if (t) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, 0);
    }
    i32 sidlen = PLUGARG(c, 1);
    i32 len    = PLUGARG(c, 3);
    i32 flags  = PLUGARG(c, 4);
    b32 given  = flags & PLUG_SUMMARY;
    if (swashm_charge(c, 64 + len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (len > (given ? PLUG_SUMMARYMAX : PLUG_FOCUSMAX)) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    } else if (len<0 || !sidlen || sidlen>256 || flags&~(PLUG_WAKE|PLUG_SUMMARY)) {
        c->slots[0] = (u32)PLUG_EINVAL;
        return SWASHM_OK;
    }
    PlugAgent q = {};
    q.op   = PA_COMPACT;
    q.mode = flags;
    q.sid  = {sid, sidlen};
    q.data = {text, len};
    return plugagentbegin(c, &q);
}

// Bytes of a session's background job's output, from an offset: the
// file job_output reads. Returns how many, 0 at its end.
static int plug_jobread(swashm_Call *c)
{
    i32 t   = 0;
    u8 *sid = plugguest(c, 0, c->slots[1], &t);
    u8 *dst = sid ? plugguest(c, 4, c->slots[5], &t) : 0;
    if (!dst) {
        return t;
    } else if (((PlugSlot *)c->user)->wait.kind) {
        return plugfsend(c, dst);
    } else if (swashm_charge(c, 64)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 sidlen = PLUGARG(c, 1);
    i64 job    = (i64)c->slots[2];
    i64 off    = (i64)c->slots[3];
    i32 cap    = PLUGARG(c, 5);
    if (cap > PLUG_FSMAX) {
        c->slots[0] = (u32)PLUG_ELIMIT;
        return SWASHM_OK;
    } else if (!sidlen || sidlen>256 || job<=0 || off<0 || cap<0) {
        c->slots[0] = (u32)PLUG_EINVAL;
        return SWASHM_OK;
    }
    PlugAgent q = {};
    q.op  = PA_JOBREAD;
    q.sid = {sid, sidlen};
    q.job = job;
    q.off = off;
    q.cap = cap;
    return plugagentbegin(c, &q);
}

// For the engine: a request of p's calls for the agent not yet taken,
// now taken, its slot's job saying whose it is, else null.
static PlugSlot *plugagentnext(Plugin *p)
{
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        PlugSlot *s = &p->slots[i];
        PlugWait *w = &s->wait;
        if (s->phase!=PH_NONE && w->kind==PW_AGENT && !w->done) {
            PlugAgent *q = (PlugAgent *)w->region->base;
            if (!q->taken) {
                q->taken = 1;
                return s;
            }
        }
    }
    return 0;
}

// The slot's request for the agent, which its call waits for.
static PlugAgent *plugagentreq(PlugSlot *s)
{
    assert(s->wait.kind==PW_AGENT && !s->wait.done);
    return (PlugAgent *)s->wait.region->base;
}

// The slot whose call waits for the request id for the agent, among the
// plugins of list and those loading to replace them, else null.
static PlugSlot *plugagentfind(Plugin *list, i64 id)
{
    for (Plugin *q = list; q; q = q->next) {
        for (Plugin *p = q; p; p = p->succ) {
            for (i32 i = 0; i < PLUG_SLOTS; i++) {
                PlugWait *w = &p->slots[i].wait;
                if (w->kind==PW_AGENT && w->job==id && !w->done) {
                    return &p->slots[i];
                }
            }
        }
    }
    return 0;
}

// The slot's request for the agent answered: result for the import,
// out the bytes it copies to the guest, as many as its room holds.
static void plugagentdone(PlugSlot *s, i32 result, Str out)
{
    PlugAgent *q = plugagentreq(s);
    iz         n = out.len<q->cap ? out.len : q->cap;
    if (out.len) {
        copybytes(q->room, out.data, n);  // GCC: out.data may be null
    }
    s->wait.out = {q->room, n};
    if (q->op==PA_WRITE && s->p->fs) {
        s->p->fs->writes++;  // a file of its own, perhaps
    }
    plugwaitdone(s, result);
}

// The slot's stat for the agent answered, as fs_stat answers one.
static void plugagentstat(PlugSlot *s, Stat st)
{
    if (st.type == STAT_MISSING) {
        plugagentdone(s, PLUG_ENOTFOUND, {});
        return;
    }
    u8 b[24];
    plugputstat(b, st);
    plugagentdone(s, 0, {b, 24});
}

// The slot's listing for the agent answered, a folder's entries as
// fs_list gives them, its length, though they're copied only if they
// fit; PROSPERO_ELIMIT past PLUG_LISTMAX entries or PLUG_FSMAX bytes.
static void plugagentlist(PlugSlot *s, Dirent *head, Arena a)
{
    PlugAgent *q = plugagentreq(s);
    Listing    l = {};
    l.head = head;
    l.ok   = 1;
    for (Dirent *d = head; d; d = d->next) {
        l.len++;
    }
    if (l.len > PLUG_LISTMAX) {
        plugagentdone(s, PLUG_ELIMIT, {});
        return;
    }
    PlugFsJob j = {};
    j.cap = q->cap;
    j.out = {q->room, 0};
    i32 r = pluglistjson(&j, l, a);
    s->wait.out = r<0 ? Str{q->room, 0} : j.out;
    plugwaitdone(s, r);
}

// The user allowed the slot's request for the agent, its path as the ask
// had it (gp): the engine serves it at the plugins' next step, without
// asking again.
static void plugagentallow(PlugSlot *s, GuardPath gp)
{
    PlugAgent *q = plugagentreq(s);
    q->taken   = 0;
    q->allowed = 1;
    q->gp      = gp;
}

// The slot's request to fetch for the agent answered with a handle: a
// GET of url, which the engine checked as web_fetch checks one, with
// headers, made here or, relayed, by the connected computer that reads
// the web for this engine. Its region goes, and the call waits for its
// head, as http_open's. Returns 0, else an error, with which it is
// answered.
static i32 plugagentfetch(PlugSlot *s, Arena scratch, Str url, Str headers, b32 relayed = 0)
{
    Plugin    *p = s->p;
    PlugWait  *w = &s->wait;
    PlugAgent *q = plugagentreq(s);
    i32        k = 0;
    for (; k<PLUG_HANDLES && s->http[k].id; k++) {}
    i32 handle = PLUG_EIO;
    if (!p->net || !p->net->mbox) {
        pluglog(p, PLOG_HOST, "agent_http_open: this engine has no network for plugins");
    } else if (k == PLUG_HANDLES) {
        handle = PLUG_ELIMIT;
    } else {
        Str show = concat(&scratch, "GET ", webcut(url, 300));
        handle = plughttpstart(s, scratch, k, "GET", url, headers, {}, show, q->timeout, 1,
                               relayed ? PH_FETCH : PH_DIRECT);
    }
    if (handle < 0) {
        plugagentdone(s, handle, {});
        return handle;
    }
    os_release(p->os, w->region);
    w->kind   = PW_HTTP;
    w->job    = handle;
    w->region = 0;
    return 0;
}

// The user is asked about the call's request for the agent: its time
// stops, as do its handles', until the answer (plugunpause), when their
// deadlines move on by the time it was asked.
static PlugHalt *plugheld(Plugin *p);

static void plugpause(PlugSlot *s, i64 now)
{
    if (!s->paused) {
        s->paused   = 1;
        s->pausedat = now;
    }
}

static void plugunpause(PlugSlot *s, i64 now)
{
    if (!s->paused) {
        return;
    }
    PlugHalt *h = plugheld(s->p);
    i64       t = h && h->at<now ? h->at : now;  // the rest is the stop's
    i64       d = t>s->pausedat ? t - s->pausedat : 0;
    s->paused   = 0;
    s->deadline = s->deadline ? s->deadline + d : 0;
    for (i32 k = 0; k < PLUG_HANDLES; k++) {
        PlugHttp *h = &s->http[k];
        h->deadline = h->id && h->deadline ? h->deadline + d : h->deadline;
    }
}

// WASI
//
// Preview 1's functions, which wasi-libc and Rust's std import, so that
// a plugin built with either links and runs. Descriptors 0, 1 and 2 are
// a terminal: 0 is at its end, and the lines written to 1 and 2 are the
// log's, at info and warn. The clocks, random bytes and sleeping (in
// poll_oneoff) work; the arguments and the environment are empty; and
// proc_exit ends the call, as failed. Files are WASI's too, in the
// folders fs_* reaches (see "WASI's files"), and so are net_open's
// connections (see "WASI's connections"). The rest give ENOSYS, or EBADF
// for a descriptor that isn't open. A pointer outside memory traps, as in
// Prospero's own imports.

enum : i32 {
    WASI_EACCES    = 2,
    WASI_EAGAIN    = 6,
    WASI_EBADF     = 8,
    WASI_EBUSY     = 10,
    WASI_ECANCELED = 11,
    WASI_EEXIST    = 20,
    WASI_EFBIG     = 22,
    WASI_EILSEQ    = 25,
    WASI_EINVAL    = 28,
    WASI_EIO       = 29,
    WASI_EISDIR    = 31,
    WASI_ELOOP     = 32,
    WASI_EMFILE    = 33,
    WASI_ENAMETOOLONG = 37,
    WASI_ENOENT    = 44,
    WASI_ENOMEM    = 48,
    WASI_ENOSYS    = 52,
    WASI_ENOTDIR   = 54,
    WASI_ENOTEMPTY = 55,
    WASI_ENOTSOCK  = 57,
    WASI_ENOTSUP   = 58,
    WASI_EOVERFLOW = 61,
    WASI_EPIPE     = 64,
    WASI_ESPIPE    = 70,
    WASI_ETIMEDOUT = 73,
    WASI_ENOTCAPABLE = 76,
};

enum : i32 {
    WASI_REALTIME  = 0,        // clocks
    WASI_MONOTONIC = 1,
    WASI_CHARDEV   = 2,        // a descriptor's type, or a path's
    WASI_DIR       = 3,
    WASI_FILE      = 4,
    WASI_STREAM    = 6,        // a connection
    WASI_LINK      = 7,
    WASI_CLOCK     = 0,        // a subscription's type, and its event's
    WASI_FDREAD    = 1,
    WASI_FDWRITE   = 2,
    WASI_ABSTIME   = 1,        // a clock subscription's flag
    WASI_HANGUP    = 1,        // a descriptor event's
    WASI_SUBSIZE   = 48,       // a subscription's bytes
    WASI_EVSIZE    = 32,       // an event's
    WASI_FILESTAT  = 64,       // a filestat's
    WASI_FDSTAT    = 24,       // an fdstat's
    WASI_PRESTAT   = 8,        // a prestat's
    WASI_DIRENT    = 24,       // a folder's entry's, before its name
    WASI_FOLLOW    = 1,        // path_open's and path_filestat_get's flag
    WASI_CREAT     = 1 << 0,   // path_open's
    WASI_DIRECTORY = 1 << 1,
    WASI_EXCL      = 1 << 2,
    WASI_TRUNC     = 1 << 3,
    WASI_APPEND    = 1 << 0,   // a descriptor's flags
    WASI_DSYNC     = 1 << 1,
    WASI_NONBLOCK  = 1 << 2,
    WASI_RSYNC     = 1 << 3,
    WASI_SYNC      = 1 << 4,
    WASI_FLAGS     = (1<<5) - 1,
    WASI_PEEK      = 1 << 0,   // sock_recv's
    WASI_WAITALL   = 1 << 1,
    WASI_SHUTREAD  = 1 << 0,   // sock_shutdown's
    WASI_SHUTWRITE = 1 << 1,
};

// A descriptor's rights: what each function needs, by WASI's bits.
enum : u64 {
    WASI_RIGHTREAD  = 1 << 1,
    WASI_RIGHTWRITE = 1 << 6,
    WASI_RIGHTPOLL  = 1 << 27,
    WASI_RIGHTSOPEN = 1<<2 | 1<<3 | 1<<4 | 1<<5 | 1<<7 | 1<<21 |  // seek, set_flags, sync,
                      WASI_RIGHTPOLL,                 // tell, advise, filestat_get, poll
    WASI_RIGHTSWRITE = 1<<0 | WASI_RIGHTWRITE | 1<<8 | 1<<22,   // datasync, write,
                                                                // allocate, set_size
    WASI_RIGHTSDIR  = 1<<3 | 1<<13 | 1<<14 | 1<<15 | 1<<18 | 1<<21,  // set_flags,
                                    // open, readdir, readlink, path_filestat_get
    WASI_RIGHTSMAKE = 1<<9 | 1<<10 | 1<<16 | 1<<17 | 1<<25 | 1<<26,  // mkdir, create,
                                    // rename from and to, rmdir, unlink
    WASI_RIGHTSCONN = WASI_RIGHTREAD | WASI_RIGHTWRITE | WASI_RIGHTPOLL | 1<<3 | 1<<21 |
                      1<<28,        // set_flags, filestat_get, shutdown
};

static u32 plugget32(u8 *d)
{
    return (u32)d[0] | (u32)d[1]<<8 | (u32)d[2]<<16 | (u32)d[3]<<24;
}

static u64 plugget64(u8 *d)
{
    return (u64)plugget32(d) | (u64)plugget32(d+4)<<32;
}

static void plugput32(u8 *d, u32 v)
{
    for (i32 i = 0; i < 4; i++) {
        d[i] = (u8)(v >> (8*i));
    }
}

// The guest's n elements of size bytes at ptr: null with a trap if
// they're outside its memory, or for none without a memory.
static u8 *plugguestn(swashm_Call *c, u64 ptr, u64 n, iz size, i32 *trap)
{
    u64 len = (u64)(u32)n * (u64)size;
    return plugmem(c, ptr, len>0x7fffffff ? 0xffffffff : len, trap);
}

static b32 wasistdio(i32 fd)
{
    return fd>=0 && fd<=2;
}

// A function's error, or 0, for its 16 fuel.
static int wasierr(swashm_Call *c, i32 err)
{
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

static int wasi_nosys(swashm_Call *c) { return wasierr(c, WASI_ENOSYS); }

// Emscripten's syscalls return -errno, and its errno values are WASI's.
static int emsc_nosys(swashm_Call *c) { return wasierr(c, -WASI_ENOSYS); }

// Nothing to do, and nothing returned: emscripten_notify_memory_growth.
static int emsc_none(swashm_Call *c)
{
    return swashm_charge(c, 16) ? SWASHM_OUTOFFUEL : SWASHM_OK;
}

// Nothing to do: args_get, environ_get, sched_yield.
static int wasi_none(swashm_Call *c)  { return wasierr(c, 0); }

// No arguments, and no environment: their counts and bytes, 0.
static int wasi_sizes(swashm_Call *c)
{
    i32 t = 0;
    u8 *n = plugmem(c, c->slots[0], 4, &t);
    u8 *b = n ? plugmem(c, c->slots[1], 4, &t) : 0;
    if (!b) {
        return t;
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    plugput32(n, 0);
    plugput32(b, 0);
    c->slots[0] = 0;
    return SWASHM_OK;
}

// The realtime clock is os_time's, in ms, and the monotonic os_ticks';
// the CPU clocks aren't provided.
static int wasi_clockres(swashm_Call *c)
{
    i32 t   = 0;
    u8 *out = plugmem(c, c->slots[1], 8, &t);
    i32 id  = PLUGARG(c, 0);
    if (!out) {
        return t;
    } else if (id!=WASI_REALTIME && id!=WASI_MONOTONIC) {
        return wasierr(c, WASI_EINVAL);
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    plugput64(out, id==WASI_REALTIME ? 1000000 : 1000000000/PLUG_TICKS);
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int wasi_clocktime(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *out = plugmem(c, c->slots[2], 8, &t);
    i32       id  = PLUGARG(c, 0);
    if (!out) {
        return t;
    } else if (id!=WASI_REALTIME && id!=WASI_MONOTONIC) {
        return wasierr(c, WASI_EINVAL);
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    Os *os = s->p->os;
    plugput64(out, id==WASI_REALTIME ? os_time(os)*1000000
                                     : os_ticks(os)*(1000000000/PLUG_TICKS));
    c->slots[0] = 0;
    return SWASHM_OK;
}

// A line written to descriptor 1 or 2, to the log at info or warn.
static void plugstdioline(PlugSlot *s, i32 fd)
{
    u8 *line = s->stdio + (fd-1)*PLUG_LINEMAX;
    i32 len  = s->stdiolen[fd-1];
    len -= len>0 && line[len-1]=='\r';
    s->stdiolen[fd-1] = 0;
    pluglog(s->p, fd==1 ? PLOG_INFO : PLOG_WARN, Str{line, len});
}

// Bytes written to descriptor 1 or 2: each line logged at its newline,
// what follows held for the next write, or the call's end. A line is
// cut at PLUG_LINEMAX bytes.
static void plugstdio(PlugSlot *s, i32 fd, u8 *data, iz len)
{
    if (!s->stdio) {
        s->stdio = allocbytes(&s->p->perm, 2*PLUG_LINEMAX);
    }
    u8  *line = s->stdio + (fd-1)*PLUG_LINEMAX;
    i32 *n    = &s->stdiolen[fd-1];
    for (iz i = 0; i < len; i++) {
        if (data[i] == '\n') {
            plugstdioline(s, fd);
        } else if (*n < PLUG_LINEMAX) {
            line[(*n)++] = data[i];
        }
    }
}

// The call ended: the lines it began are logged.
static void plugstdioflush(PlugSlot *s)
{
    for (i32 fd = 1; fd <= 2; fd++) {
        if (s->stdiolen[fd-1]) {
            plugstdioline(s, fd);
        }
    }
}

// WASI's files
//
// A plugin finds its folders open as it starts, each by a name, and its C
// library or its runtime looks for the one whose name begins a path
// (plugpreopen). The names give no rights: a call's folder and path make a
// full path, which goes through plugpath, and on a worker through the check
// of where it really is, as those of fs_* do (wasiat, wasireal). Only what
// acts on a link itself, as removing and renaming do, is checked by the
// folder that the link is in, not by where it leads.
//
// Each function that opens, reads or changes something waits for a job, as
// the fs_* imports do, so that it gives ENOTSUP in a call that may not wait.
// Those that only look at a number, with fd_close and fd_seek, but to the
// end, don't wait.
//
// An open file is open on the platform until its number is closed or its
// instance goes, or the last job on it is over (PlugFile.refs). A job whose
// call was given up, as when a file system doesn't respond, still has it:
// until that is back, others on the file give EBUSY.
//
// Reading. A read of less than PLUG_AHEAD asks for that much, and what
// follows it is kept for the next, for as long as nothing is known to have
// changed any file since: a job of any plugin's or a write for the agent
// (PlugFs.writes), or anything while the plugin ran no call or waited for
// something else (PlugSlot.epoch).

// A folder's list, at the start of a region of its own, in its names' order.
struct PlugName {
    Str name;
    u64 ino;
    i32 type;  // WASI_DIR, WASI_FILE or WASI_LINK, or 0 for what is none of them
};

struct PlugNames {
    iz        len;
    PlugName *v;
};

// The platform's error as WASI's, wrong for something of the wrong type.
static i32 wasifileerr(i32 err, i32 wrong)
{
    switch (err) {
    case FILE_OK:        return 0;
    case FILE_ENOTFOUND: return WASI_ENOENT;
    case FILE_EEXIST:    return WASI_EEXIST;
    case FILE_ETYPE:     return wrong;
    case FILE_EDENIED:   return WASI_EACCES;
    case FILE_ENOTEMPTY: return WASI_ENOTEMPTY;
    }
    return WASI_EIO;
}

// A wait's result, or an error of the ABI's, as WASI's. A job of WASI's own
// has one of WASI's already.
static i32 wasierrno(i32 r)
{
    switch (r) {
    case PLUG_ENOTFOUND: return WASI_ENOENT;
    case PLUG_EDENIED:   return WASI_EACCES;
    case PLUG_ETIMEOUT:  return WASI_ETIMEDOUT;
    case PLUG_ECANCELED: return WASI_ECANCELED;
    case PLUG_EBADCALL:  return WASI_ENOTSUP;
    }
    return r<0 ? (i32)WASI_EIO : r;
}

// An absolute path as a plugin has it, whose names are between '/' and
// which begins with one: "/x", and on Windows "/C:/x", or "/h/s/x" for a
// share.
static Str wasiname(Arena *a, Str path, b32 win)
{
    Str r = clone(a, path);
    for (iz i = 0; win && i<r.len; i++) {
        r[i] = r[i]=='\\' ? '/' : r[i];
    }
    return !win               ? r :
           startswith(r, "//") ? cuthead(r, 1) :
           isdrive(r)         ? concat(a, "/", r) :
                                r;
}

// Where a job's path really is, within its folder's real path, else null
// with why: the path a link leads to if it is followed, else its own. A
// folder of the plugin's may itself be a link, as the user has it.
static Str wasireal(FsCall *c, Arena *a, PlugFsJob *j, Str path, Str root, i32 *err)
{
    *err = WASI_ETIMEDOUT;
    if (!fsat(c, path, 1)) {
        return {};
    }
    b32 follow = j->follow || plugsame(path, root, j->win);
    Str real   = follow ? realpathof(c->os, a, path, j->win)
                        : plugrealname(c->os, a, path, j->win);
    Str top    = realpathof(c->os, a, root, j->win);
    if (!real.data || !top.data || !within(top, real, j->win)) {
        *err = WASI_EACCES;
        return {};
    } else if (!fsat(c, real)) {
        return {};
    }
    // What is removed or renamed is never a folder that was granted
    b32 goes = j->op==PF_RMDIR || j->op==PF_UNLINK || j->op==PF_RENAME;
    *err = goes && real.len==top.len ? WASI_EACCES : 0;
    return *err ? Str{} : real;
}

static i32 wasidoopen(FsCall *c, PlugFsJob *j, Real at, Arena a)
{
    PlugFile *f     = j->file;
    Stat      st    = os_lstat(c->os, a, at);
    b32       fresh = j->how&OF_CREATE && j->how&OF_NEW;
    if (st.type && fresh) {
        return WASI_EEXIST;
    } else if (st.type == STAT_LINK) {
        return j->follow ? WASI_ENOENT : WASI_ELOOP;  // one to nothing
    } else if (st.type == STAT_OTHER) {
        return j->folder ? WASI_ENOTDIR : WASI_ENOTSUP;
    } else if (st.type == STAT_DIR) {
        f->dir = 1;
        return j->how & (OF_WRITE|OF_CREATE) ? WASI_EISDIR : 0;
    } else if (st.type==STAT_MISSING && !(j->how & OF_CREATE)) {
        return WASI_ENOENT;
    } else if (j->folder) {
        return st.type ? WASI_ENOTDIR : WASI_EISDIR;
    } else if (!(j->how & (OF_READ|OF_WRITE))) {
        return WASI_EACCES;
    }
    FileOpen o = os_fileopen(c->os, a, at, j->how);
    f->fd = o.fd;
    return wasifileerr(o.err, WASI_ELOOP);  // a link has just come
}

static i32 wasidonames(FsCall *c, PlugFsJob *j, Real at, Arena a)
{
    Listing l = os_listlinks(c->os, &a, at, PLUG_LISTMAX, fsbeat, c);
    if (!l.ok) {
        i32 type = os_stat(c->os, a, at).type;
        return type==STAT_MISSING ? WASI_ENOENT : type==STAT_DIR ? WASI_EACCES : WASI_ENOTDIR;
    } else if (l.more) {
        return WASI_EOVERFLOW;
    }
    if (j->how) {
        pluglinks(c, at.path, l, a);
    }
    Dirent **ents = alloc<Dirent *>(&a, l.len + 1);
    iz       n    = 0;
    iz       size = sizeof(PlugNames) + l.len*(iz)sizeof(PlugName);
    for (Dirent *d = l.head; d; d = d->next) {
        ents[n++] = d;
        size += d->name.len;
    }
    sort(ents, n, plugbyname, a);

    Region *r = os_reserve(c->os, size + 4096);
    if (!r || !os_commit(r, size)) {
        if (r) os_release(c->os, r);
        return WASI_ENOMEM;
    }
    PlugNames *names = (PlugNames *)r->base;
    names->len = n;
    names->v   = (PlugName *)(names + 1);
    u8 *to     = (u8 *)(names->v + n);
    u64 folder = hash(at.path);
    for (iz i = 0; i < n; i++) {
        Dirent   *d = ents[i];
        PlugName *v = names->v + i;
        copybytes(to, d->name.data, d->name.len);
        v->name = {to, d->name.len};
        v->ino  = (folder ^ hash(d->name)) | 1;  // 0 has wasi-libc look it up
        v->type = d->isdir ? WASI_DIR : d->link ? WASI_LINK : d->other ? 0 : WASI_FILE;
        to += d->name.len;
    }
    j->names = r;
    return 0;
}

static i32 wasidorename(FsCall *c, PlugFsJob *j, Str real, Arena a)
{
    i32 err  = 0;
    Str to   = wasireal(c, &a, j, j->to, j->toroot, &err);
    i32 type = os_lstat(c->os, a, Real{real, 0}).type;
    if (err) {
        return err;
    } else if (!type) {
        return WASI_ENOENT;
    } else if (type!=STAT_DIR && j->folder) {
        return WASI_ENOTDIR;
    } else if (type==STAT_DIR && to.len>real.len && within(real, to, j->win)) {
        return WASI_EINVAL;  // into itself
    }
    return wasifileerr(os_rename(c->os, a, Real{real, 0}, Real{to, 0}),
                       type==STAT_DIR ? WASI_ENOTDIR : WASI_EISDIR);
}

// A job of WASI's on its worker. Returns 0, or its error.
static i32 plugwasido(FsCall *c, PlugFsJob *j, Arena a)
{
    Os       *os = c->os;
    PlugFile *f  = j->file;
    if (j->op == PF_CLOSE) {
        for (; f; f = f->next) {
            if (fsat(c, f->path, 1)) {
                os_fileclose(os, f->fd);
                f->fd = -1;
            }
        }
        return 0;
    } else if (j->op<=PF_FSYNC && j->op!=PF_OPEN && !fsat(c, j->path, 1)) {
        return WASI_ETIMEDOUT;
    }

    switch (j->op) {  // an open file, wherever it is by now
    case PF_FREAD:
        while (j->out.len < j->cap) {
            iz want = j->cap - j->out.len;
            want = want<(iz)FS_PIECE ? want : (iz)FS_PIECE;
            iz got = os_fileread(os, f->fd, j->off+j->out.len, j->out.data+j->out.len, want);
            if (got < 0) {
                return WASI_EIO;
            }
            j->out.len += got;
            if (got<want || fsgone(c)) {
                break;
            }
            fsbeat(c);
        }
        return 0;
    case PF_FWRITE:
        if (!os_filewrite(os, f->fd, j->off, j->data) || (j->sync && !os_filesync(os, f->fd))) {
            return WASI_EIO;
        }
        j->stat = os_filestat(os, f->fd);
        return j->off<0 && !j->stat.type ? WASI_EIO : 0;
    case PF_FSTAT:
        j->stat = os_filestat(os, f->fd);
        return j->stat.type ? 0 : WASI_EIO;
    case PF_FSIZE:
        return os_filesize(os, f->fd, j->off) ? 0 : WASI_EIO;
    case PF_FGROW:
        j->stat = os_filestat(os, f->fd);
        if (!j->stat.type) {
            return WASI_EIO;
        }
        return j->stat.size>=j->off || os_filesize(os, f->fd, j->off) ? 0 : WASI_EIO;
    case PF_FSYNC:
        return os_filesync(os, f->fd) ? 0 : WASI_EIO;
    }

    i32  err  = 0;
    Str  real = wasireal(c, &a, j, j->path, j->root, &err);
    Real at   = {real, 0};
    if (err) {
        return err;
    }
    switch (j->op) {
    case PF_OPEN:   return wasidoopen(c, j, at, a);
    case PF_NAMES:  return wasidonames(c, j, at, a);
    case PF_RENAME: return wasidorename(c, j, real, a);

    case PF_LSTAT:
        j->stat = j->follow ? os_stat(os, a, at) : os_lstat(os, a, at);
        if (!j->stat.id) {
            j->stat.id = hash(real);
        }
        return !j->stat.type                       ? WASI_ENOENT :
               j->folder && j->stat.type!=STAT_DIR ? WASI_ENOTDIR : 0;

    case PF_NEWDIR:
        if (os_lstat(os, a, at).type) {
            return WASI_EEXIST;
        } else if (os_stat(os, a, Real{plugparent(real, j->win), 0}).type != STAT_DIR) {
            return WASI_ENOENT;
        }
        return os_mkdirs(os, a, at) ? 0 : WASI_EIO;

    case PF_RMDIR:
        return wasifileerr(os_rmdir(os, a, at), WASI_ENOTDIR);

    case PF_UNLINK:
        if (j->folder) {
            i32 type = os_lstat(os, a, at).type;
            return type==STAT_DIR ? WASI_EISDIR : type ? WASI_ENOTDIR : WASI_ENOENT;
        }
        return wasifileerr(os_unlink(os, a, at), WASI_EISDIR);

    case PF_READLINK: {
        Str to = j->folder ? Str{} : os_readlink(os, &a, at);
        if (!to.data) {
            return os_lstat(os, a, at).type ? WASI_EINVAL : WASI_ENOENT;
        }
        to = wasiname(&a, to, j->win);
        j->out.len = to.len<j->cap ? to.len : j->cap;
        copybytes(j->out.data, to.data, j->out.len);
        return 0;
    }
    }
    return WASI_EIO;
}

// One for a path, in a region of its own, or null if there isn't the
// memory.
static PlugFile *plugfilenew(Os *os, Str path, Str name)
{
    iz      head = (iz)sizeof(PlugFile) + path.len + name.len;
    Region *r    = os_reserve(os, head + PLUG_AHEAD + 4096);
    if (!r || !os_commit(r, head)) {
        if (r) os_release(os, r);
        return 0;
    }
    PlugFile *f = (PlugFile *)r->base;
    u8       *b = (u8 *)(f + 1);
    *f = {};
    f->region = r;
    f->refs   = 1;
    f->fd     = -1;
    copybytes(b, path.data, path.len);
    f->path = {b, path.len};
    b += path.len;
    copybytes(b, name.data, name.len);
    f->name  = {b, name.len};
    f->ahead = b + name.len;
    return f;
}

// Give one the lowest number free past the terminal's: it, or -1 if there
// is none.
static i32 plugfdnew(PlugInst *in, PlugFile *f)
{
    for (i32 fd = 3; fd < PLUG_FDS; fd++) {
        if (!in->fds[fd]) {
            in->fds[fd] = f;
            return fd;
        }
    }
    return -1;
}

// How many it has opened, of PLUG_FILES, with its connections.
static i32 plugfdcount(PlugInst *in)
{
    i32 n = 0;
    for (i32 fd = 0; fd < PLUG_FDS; fd++) {
        n += in->fds[fd] && !in->fds[fd]->name.len;
    }
    return n;
}

// A folder's rights: to write if it, or a folder in it, may be written.
static void plugfolderrights(Plugin *p, PlugFile *f)
{
    b32 win   = HOST_WINDOWS;
    b32 write = within(p->conf.datadir, f->path, win) || within(f->path, p->conf.datadir, win);
    for (iz i = 0; i < p->conf.write.len; i++) {
        Str w = p->conf.write[i];
        write |= within(w, f->path, win) || within(f->path, w, win);
    }
    f->dir     = 1;
    f->rights  = WASI_RIGHTSDIR | (write ? (u64)WASI_RIGHTSMAKE : 0);
    f->inherit = f->rights | WASI_RIGHTREAD | WASI_RIGHTSOPEN |
                 (write ? (u64)WASI_RIGHTSWRITE : 0);
}

// Have a folder open by a name, unless one by it is.
static void plugfolderadd(PlugSlot *s, Str path, Str name)
{
    PlugInst *in = s->inst;
    i32       n  = 0;
    for (i32 fd = 3; fd < PLUG_FDS; fd++) {
        PlugFile *f = in->fds[fd];
        if (f && f->name.len) {
            n++;
            if (plugsame(f->name, name, HOST_WINDOWS)) {
                return;
            }
        }
    }
    if (n == PLUG_FOLDERS) {
        pluglogf(s->p, PLOG_HOST, "it has more folders than WASI's files reach: not ", path);
        return;
    }
    PlugFile *f = plugfilenew(s->p->os, path, name);
    if (f) {
        plugfolderrights(s->p, f);
        plugfdnew(in, f);
    }
}

static b32 plugallgranted(Plugin *p)  // whether "/" itself is
{
    b32 r = 0;
    for (iz i = 0; i < p->conf.read.len; i++) {
        r |= p->conf.read[i] == "/";
    }
    for (iz i = 0; i < p->conf.write.len; i++) {
        r |= p->conf.write[i] == "/";
    }
    return r;
}

// The folders an instance finds open, from 3 on: its own as "/", so that
// relative paths are in it, and by its full path, as init has it, and those
// granted by theirs. "/" granted has its name taken, so that each folder in
// it is there by its own instead, once they are listed (wasi_prestat).
static void plugpreopen(PlugSlot *s)
{
    Plugin   *p  = s->p;
    PlugInst *in = s->inst;
    Arena     a  = s->work;
    in->folders = 1;
    in->roots   = !plugallgranted(p);
    if (p->conf.datadir.len) {
        plugfolderadd(s, p->conf.datadir, "/");
        plugfolderadd(s, p->conf.datadir, wasiname(&a, p->conf.datadir, HOST_WINDOWS));
    }
    for (iz i = 0; i < p->conf.write.len+p->conf.read.len; i++) {
        Str path = i<p->conf.write.len ? p->conf.write[i] : p->conf.read[i-p->conf.write.len];
        plugfolderadd(s, path, wasiname(&a, path, HOST_WINDOWS));
    }
}

// What a number has open, or null: nothing, or the terminal.
static PlugFile *plugfd(PlugSlot *s, i32 fd)
{
    PlugInst *in = s->inst;
    if (!in->folders && s->p->fs) {
        plugpreopen(s);
    }
    return fd>=0 && fd<PLUG_FDS ? in->fds[fd] : 0;
}

// Give a connection its number, there being fewer than PLUG_FILES open. The
// folders come first, in a row, as a C library looks for them only once it
// opens a file: past the room for them all while those in "/" may be to come.
static void plugfdconn(PlugSlot *s, PlugConn *n)
{
    PlugInst *in = s->inst;
    if (s->p->useswasi) {
        plugfd(s, 0);
    }
    i32 fd = in->folders && !in->roots ? 3+PLUG_FOLDERS : 3;
    for (; in->fds[fd]; fd++) {}
    n->fd          = fd;
    n->file.conn   = n;
    n->file.fd     = -1;
    n->file.rights = WASI_RIGHTSCONN;
    in->fds[fd]    = &n->file;
}

// A number has nothing open any more, or the terminal again.
static void plugfdclose(PlugSlot *s, i32 fd)
{
    PlugFile *f = s->inst->fds[fd];
    if (f->conn) {
        plugconnclose(s, f->conn);
        return;
    }
    s->inst->fds[fd] = 0;
    plugfilefree(s->p->fs, f);
    plugfilesclose(s->p->fs);
}

// The instance's files go with it.
static void plugfilesend(PlugSlot *s)
{
    PlugInst *in = s->inst;
    if (!in || !in->folders) {
        return;
    }
    for (i32 fd = 0; fd < PLUG_FDS; fd++) {
        if (in->fds[fd]) {
            plugfilefree(s->p->fs, in->fds[fd]);
            in->fds[fd] = 0;
        }
    }
    plugfilesclose(s->p->fs);
}

// Whether a path begins with a drive's root, "C:/x", or is a drive, "C:".
static b32 wasidrive(Str p, b32 win)
{
    return win && isdrive(p) && (p.len==2 || issep(p[2], win));
}

// A path that a function names by a folder's number and one within it, as
// plugpath takes it, else err.
//
// A C library knows no drives, and compares names byte by byte, so on
// Windows a full path but for a folder's own name, exactly, comes as one in
// "/": "C:/x", "c:\x", or "/c:/x" less its '/'. No name there has a colon,
// so it is taken for the full path it is. What isn't granted is then not
// found, as it is elsewhere, "/" being the plugin's own folder: a library
// may look for each folder on the way (SQLite does, by lstat).
struct WasiAt {
    Str path;
    Str root;
    b32 folder;  // its end says that it is one: "x/", "x/." or "x/.."
    i32 err;
};

static WasiAt wasiat(PlugSlot *s, Arena *a, i32 fd, Str rel, b32 write)
{
    b32       win = HOST_WINDOWS;
    WasiAt    r   = {};
    PlugFile *f   = plugfd(s, fd);
    b32 drive = f && f->name=="/" && wasidrive(rel, win);
    r.err = !f && !wasistdio(fd)                             ? WASI_EBADF :
            !f || !f->dir                                    ? WASI_ENOTDIR :
            !rel.len                                         ? WASI_ENOENT :
            rel.len+f->path.len>=FS_PATHMAX                  ? WASI_ENAMETOOLONG :
            issep(rel[0], win)                               ? WASI_ENOTCAPABLE :
            win && isdrive(rel) && !drive                    ? WASI_ENOTCAPABLE :
            cut(rel, 0).ok                                   ? WASI_EINVAL :
            plugpathbytes(rel)                               ? WASI_EILSEQ :
            !fits(a, 8*(rel.len+f->path.len) + 4096)         ? WASI_ENOMEM : 0;
    if (r.err) {
        return r;
    }
    iz last = rel.len;
    for (; last && !issep(rel[last-1], win); last--) {}
    Str name = cuthead(rel, last);
    r.folder = !name.len || name=="." || name=="..";

    Str      full = !drive     ? join(a, f->path, rel) :
                    rel.len==2 ? concat(a, rel, "/") : rel;
    PlugPath pp   = plugpath(s->p, a, full, write, win);
    if (pp.err==PLUG_EDENIED && write && !plugpath(s->p, a, full, 0, win).err) {
        r.err = WASI_EACCES;  // it may be read
    } else if (pp.err) {
        r.err = pp.err==PLUG_EDENIED ? (drive ? WASI_ENOENT : WASI_ENOTCAPABLE) :
                pp.err==PLUG_ELIMIT  ? WASI_ENAMETOOLONG : WASI_EINVAL;
    }
    r.path = pp.path;
    r.root = pp.root;
    return r;
}

// Buffers in the guest's memory: the first n of an array, whose bytes add
// up to len.
struct WasiBufs {
    u8 *v;
    i32 n;
    i64 len;
};

// Those of an array of n at ptr that add up to less than 2 GiB, each in
// memory, else a trap.
static WasiBufs wasibufs(swashm_Call *c, u64 ptr, u64 n, i32 *trap)
{
    WasiBufs r = {};
    r.v = plugguestn(c, ptr, n, 8, trap);
    r.n = *trap ? 0 : (i32)(u32)n;  // under 1<<28, its array in memory
    for (i32 i = 0; i < r.n; i++) {
        u32 len = plugget32(r.v + 8*i + 4);
        plugmem(c, plugget32(r.v + 8*i), len, trap);
        if (*trap || len>0x7fffffff-r.len) {
            r.n = i;  // short: the buffers before
            break;
        }
        r.len += len;
    }
    return r;
}

// Copy len bytes, as many as they hold at most, from data to the buffers,
// or, out set, from them to data. Returns 0, or a trap: copied to, a buffer
// may lie over the array itself, whose pointers are then no longer those
// that wasibufs found in memory.
static i32 wasicopy(swashm_Call *c, WasiBufs b, u8 *data, iz len, b32 out)
{
    i32 t = 0;
    for (i32 i = 0; i<b.n && len; i++) {
        iz  n   = plugget32(b.v + 8*i + 4);
        u8 *mem = plugmem(c, plugget32(b.v + 8*i), (u64)n, &t);
        if (t) {
            return t;
        }
        n = n<len ? n : len;
        copybytes(out ? data : mem, out ? mem : data, n);
        data += n;
        len  -= n;
    }
    return 0;
}

// What a function asks of a worker.
struct WasiAsk {
    i32       op;
    PlugFile *file;    // an open one, or a folder,
    WasiAt    at;      // or a path: a folder's own without an error
    WasiAt    to;
    b32       follow;
    WasiBufs  bufs;    // to be written, their first len bytes
    iz        len;
    iz        cap;     // the room for its answer
    i64       off;
    i32       how;
    b32       sync;
};

// Ask it, and wait. Returns what the import returns: SWASHM_YIELDED, or
// SWASHM_OK with an error for its result.
static int wasiask(swashm_Call *c, WasiAsk *q)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    PlugFs   *fs  = s->p->fs;
    i32       err = wasierrno(plugnowait(s));
    PlugFile *f   = q->file;
    err = err          ? err :
          !fs          ? WASI_EIO :
          f && f->busy ? WASI_EBUSY :  // with a job that was given up
                         0;
    if (!err && q->op==PF_OPEN) {
        f   = plugfilenew(s->p->os, q->at.path, {});
        err = f ? 0 : WASI_ENOMEM;
    }
    FsPut put = {};
    if (!err) {
        put = plugfsput(fs, q->op, q->at.path.len ? q->at.path : f->path, q->at.root,
                        {0, q->len}, q->cap, q->to.path, q->to.root);
        err = put.own ? 0 : WASI_ENOMEM;
        if (err && q->op==PF_OPEN) {
            plugfilefree(fs, f);
        }
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    PlugFsJob *j = (PlugFsJob *)put.ctx;
    wasicopy(c, q->bufs, j->data.data, q->len, 1);  // each just found in memory
    j->off    = q->off;
    j->how    = q->how;
    j->sync   = q->sync;
    j->folder = q->at.folder;
    j->follow = q->follow;
    j->writes = fs->writes;
    j->epoch  = s->epoch;
    j->file   = f;
    if (f) {
        f->busy  = 1;
        f->refs += q->op != PF_OPEN;
    }
    err = wasierrno(plugfswait(s, &put, {}));
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    return SWASHM_YIELDED;  // its arguments stay, to be called with again
}

// An import called again: its error, and its job, null where that was given
// up. wasiend ends its wait.
static i32 wasiback(PlugSlot *s, PlugFsJob **j)
{
    Region *r = s->wait.region;
    *j = r ? (PlugFsJob *)r->base : 0;
    return wasierrno(s->wait.result);
}

static int wasiend(swashm_Call *c, i32 err)
{
    PlugSlot *s = (PlugSlot *)c->user;
    plugwaitfree(s);
    s->wait     = {};
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

// The same, of one whose job has nothing for it but that.
static int wasiover(swashm_Call *c)
{
    PlugFsJob *j = 0;
    if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    return wasiend(c, wasiback((PlugSlot *)c->user, &j));
}

// A function on a number that has no file: the terminal's lack it.
static int wasinofile(swashm_Call *c, i32 fd)
{
    return wasierr(c, wasistdio(fd) ? WASI_ENOSYS : WASI_EBADF);
}

// The folders found open: a number's name's length, and its name. Those of
// "/" are listed once the others have been asked for. A C library asks for
// each from 3 on, until one gives EBADF, and gives up at any other error: so
// that is what one gives where it can't be told.
static int wasi_prestat(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    PlugInst *in  = s->inst;
    i32       t   = 0;
    i32       fd  = PLUGARG(c, 0);
    u8       *out = plugmem(c, c->slots[1], WASI_PRESTAT, &t);
    if (!out) {
        return t;
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    PlugFile *f = plugfd(s, fd);
    if (s->wait.kind) {
        PlugFsJob *j   = 0;
        i32        err = wasiback(s, &j);
        PlugNames *l   = !err && j ? (PlugNames *)j->names->base : 0;
        for (iz i = 0; l && i<l->len; i++) {
            Arena a = s->work;
            if (l->v[i].type == WASI_DIR) {
                Str path = concat(&a, "/", l->v[i].name);
                plugfolderadd(s, path, path);
            }
        }
        in->roots = 1;
        wasiend(c, 0);
        f = plugfd(s, fd);
    } else if (!f && fd>=3 && in->folders && !in->roots) {
        WasiAsk q = {};
        q.op      = PF_NAMES;
        q.at.path = "/";
        q.at.root = "/";
        q.how     = 1;  // links to folders are folders
        if (wasiask(c, &q) == SWASHM_YIELDED) {
            return SWASHM_YIELDED;
        }
    }
    if (!f || !f->name.len) {
        c->slots[0] = WASI_EBADF;
        return SWASHM_OK;
    }
    plugput64(out, 0);  // a folder
    plugput32(out+4, (u32)f->name.len);
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int wasi_prestatname(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *out = plugmem(c, c->slots[1], c->slots[2], &t);
    if (!out) {
        return t;
    }
    PlugFile *f = plugfd(s, PLUGARG(c, 0));
    if (!f || !f->name.len) {
        return wasierr(c, WASI_EBADF);
    } else if (PLUGARG(c, 2) < f->name.len) {
        return wasierr(c, WASI_ENAMETOOLONG);
    } else if (swashm_charge(c, 16 + f->name.len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    copybytes(out, f->name.data, f->name.len);
    c->slots[0] = 0;
    return SWASHM_OK;
}

// Rights to write are as good as a promise here: asked for where nothing may
// be written, the file isn't opened. Nor is one there that is to be neither
// read nor written, which is what wasi-libc makes of O_WRONLY in a folder
// without those rights; elsewhere, such a file is opened to be read. The
// system is asked for no more than that, as the user may not have it: some
// files can be written but not read, and some read but not written.
static int wasi_pathopen(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    u8       *path = plugmem(c, c->slots[2], c->slots[3], &t);
    u8       *out  = path ? plugmem(c, c->slots[8], 4, &t) : 0;
    if (!out) {
        return t;
    } else if (swashm_charge(c, 64 + PLUGARG(c, 3)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 oflags = PLUGARG(c, 4);
    u64 rights = c->slots[5];
    i32 flags  = PLUGARG(c, 7);
    if (s->wait.kind) {
        PlugFsJob *j   = 0;
        i32        err = wasiback(s, &j);
        i32        fd  = err ? -1 : plugfdnew(s->inst, j->file);
        if (fd >= 0) {
            PlugFile *f = j->file;
            f->refs++;
            f->flags  = flags;
            f->rights = rights & (WASI_RIGHTREAD | WASI_RIGHTSOPEN |
                                  (j->how&OF_WRITE ? (u64)WASI_RIGHTSWRITE : 0));
            if (f->dir) {
                plugfolderrights(s->p, f);
            }
            plugput32(out, (u32)fd);
        }
        return wasiend(c, err);
    }

    Arena   a      = s->work;
    WasiAsk q      = {};
    b32     folder = oflags & WASI_DIRECTORY;
    b32     makes  = oflags & (WASI_CREAT|WASI_TRUNC);
    b32     writes = !folder && rights & (WASI_RIGHTSWRITE & ~(u64)1);  // not to sync alone
    Str     rel    = {path, PLUGARG(c, 3)};
    q.op     = PF_OPEN;
    q.at     = wasiat(s, &a, PLUGARG(c, 0), rel, writes||makes);
    q.follow = PLUGARG(c, 1)&WASI_FOLLOW || q.at.folder;
    i32 err  = q.at.err;
    if (!err && (oflags&~15 || flags&~WASI_FLAGS || (folder && makes))) {
        err = WASI_EINVAL;
    } else if (!err && plugfdcount(s->inst)>=PLUG_FILES) {
        err = WASI_EMFILE;
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    b32 reads = !!(rights & WASI_RIGHTREAD);
    writes |= !!(oflags & WASI_TRUNC);
    if (!reads && !writes) {
        reads = !plugpath(s->p, &a, q.at.path, 1, HOST_WINDOWS).err;
    }
    q.at.folder |= folder;
    q.how |= reads                 ? OF_READ : 0;
    q.how |= writes                ? OF_WRITE : 0;
    q.how |= oflags&WASI_CREAT     ? OF_CREATE : 0;
    q.how |= oflags&WASI_EXCL      ? OF_NEW : 0;
    q.how |= oflags&WASI_TRUNC     ? OF_TRUNC : 0;
    return wasiask(c, &q);
}

// Functions that change what a path names, all alike.
static int wasipathop(swashm_Call *c, i32 op)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    u8       *path = plugmem(c, c->slots[1], c->slots[2], &t);
    if (t) {
        return t;
    } else if (s->wait.kind) {
        return wasiover(c);
    } else if (swashm_charge(c, 64 + PLUGARG(c, 2)/16)) {
        return SWASHM_OUTOFFUEL;
    }
    Arena   a = s->work;
    WasiAsk q = {};
    q.op = op;
    q.at = wasiat(s, &a, PLUGARG(c, 0), {path, PLUGARG(c, 2)}, 1);
    if (!q.at.err && op!=PF_NEWDIR && plugisroot(s->p, q.at.path, HOST_WINDOWS)) {
        q.at.err = WASI_EACCES;
    }
    if (q.at.err) {
        c->slots[0] = (u32)q.at.err;
        return SWASHM_OK;
    }
    return wasiask(c, &q);
}

static int wasi_mkdir(swashm_Call *c)  { return wasipathop(c, PF_NEWDIR); }
static int wasi_rmdir(swashm_Call *c)  { return wasipathop(c, PF_RMDIR); }
static int wasi_unlink(swashm_Call *c) { return wasipathop(c, PF_UNLINK); }

static int wasi_rename(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    u8       *from = plugmem(c, c->slots[1], c->slots[2], &t);
    u8       *to   = t ? 0 : plugmem(c, c->slots[4], c->slots[5], &t);
    if (t) {
        return t;
    } else if (s->wait.kind) {
        return wasiover(c);
    } else if (swashm_charge(c, 64 + ((i64)PLUGARG(c, 2) + PLUGARG(c, 5))/16)) {
        return SWASHM_OUTOFFUEL;
    }
    b32     win = HOST_WINDOWS;
    Arena   a   = s->work;
    WasiAsk q   = {};
    q.op = PF_RENAME;
    q.at = wasiat(s, &a, PLUGARG(c, 0), {from, PLUGARG(c, 2)}, 1);
    q.to = wasiat(s, &a, PLUGARG(c, 3), {to, PLUGARG(c, 5)}, 1);
    i32 err = q.at.err ? q.at.err : q.to.err;
    if (!err && (plugisroot(s->p, q.at.path, win) || plugisroot(s->p, q.to.path, win))) {
        err = WASI_EACCES;
    }
    if (err) {
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    q.at.folder |= q.to.folder;
    return wasiask(c, &q);
}

static int wasi_readlink(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    u8       *path = plugmem(c, c->slots[1], c->slots[2], &t);
    u8       *buf  = t ? 0 : plugmem(c, c->slots[3], c->slots[4], &t);
    u8       *used = t ? 0 : plugmem(c, c->slots[5], 4, &t);
    if (t) {
        return t;
    } else if (swashm_charge(c, 64 + PLUGARG(c, 2)/16 + s->wait.out.len/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (s->wait.kind) {
        PlugFsJob *j   = 0;
        i32        err = wasiback(s, &j);
        if (!err) {
            copybytes(buf, j->out.data, j->out.len);
            plugput32(used, (u32)j->out.len);
        }
        return wasiend(c, err);
    }
    Arena   a = s->work;
    WasiAsk q = {};
    q.op  = PF_READLINK;
    q.at  = wasiat(s, &a, PLUGARG(c, 0), {path, PLUGARG(c, 2)}, 0);
    q.cap = PLUGARG(c, 4)<FS_PATHMAX ? PLUGARG(c, 4) : (i32)FS_PATHMAX;
    if (q.at.err) {
        c->slots[0] = (u32)q.at.err;
        return SWASHM_OK;
    }
    return wasiask(c, &q);
}

// What isn't provided, once its number is known to be open: links, and
// times set. A folder's number is at argument 0, but for path_symlink.
static int wasinotsup(swashm_Call *c, i32 fd)
{
    PlugSlot *s = (PlugSlot *)c->user;
    return wasierr(c, plugfd(s, fd) || wasistdio(fd) ? WASI_ENOTSUP : WASI_EBADF);
}

static int wasi_notsup(swashm_Call *c)  { return wasinotsup(c, PLUGARG(c, 0)); }
static int wasi_symlink(swashm_Call *c) { return wasinotsup(c, PLUGARG(c, 2)); }

static int wasi_fdnotsup(swashm_Call *c)
{
    i32 fd = PLUGARG(c, 0);
    return plugfd((PlugSlot *)c->user, fd) ? wasierr(c, WASI_ENOTSUP) : wasinofile(c, fd);
}

// What a file or a path is, as a filestat. A link counts as one name, and
// it was last read when it was last written, as far as is known.
static void wasiputstat(u8 *d, Stat st)
{
    for (i32 i = 0; i < WASI_FILESTAT; i++) {
        d[i] = 0;
    }
    plugput64(d+8, (i64)st.id);
    d[16] = (u8)(st.type==STAT_DIR  ? WASI_DIR :
                 st.type==STAT_FILE ? WASI_FILE :
                 st.type==STAT_LINK ? WASI_LINK : 0);
    plugput64(d+24, 1);
    plugput64(d+32, st.type==STAT_DIR ? 0 : st.size);
    plugput64(d+40, st.mtime * 1000000);
    plugput64(d+48, st.mtime * 1000000);
    plugput64(d+56, (st.ctime ? st.ctime : st.mtime) * 1000000);
}

// A folder that is open, as a path to be looked up.
static WasiAt wasifolder(PlugSlot *s, Arena *a, PlugFile *f)
{
    WasiAt   r  = {};
    PlugPath pp = plugpath(s->p, a, f->path, 0, HOST_WINDOWS);
    r.path   = pp.path;
    r.root   = pp.root;
    r.err    = pp.err ? WASI_EACCES : 0;
    r.folder = 1;
    return r;
}

static int wasiputstats(swashm_Call *c, u8 *out)
{
    PlugFsJob *j   = 0;
    i32        err = wasiback((PlugSlot *)c->user, &j);
    if (!err) {
        wasiputstat(out, j->stat);
    }
    return wasiend(c, err);
}

static int wasi_filestat(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    u8       *out = plugmem(c, c->slots[1], WASI_FILESTAT, &t);
    i32       fd  = PLUGARG(c, 0);
    if (!out) {
        return t;
    }
    PlugFile *f = plugfd(s, fd);
    if (!f && !wasistdio(fd)) {
        return wasierr(c, WASI_EBADF);
    } else if (swashm_charge(c, f && !f->conn ? 64 : 16)) {
        return SWASHM_OUTOFFUEL;
    } else if (!f || f->conn) {
        for (i32 i = 0; i < WASI_FILESTAT; i++) {
            out[i] = 0;
        }
        plugput64(out+8, f ? (i64)(f->conn->id<<2>>2) : 0);
        out[16] = f ? WASI_STREAM : WASI_CHARDEV;
        c->slots[0] = 0;
        return SWASHM_OK;
    } else if (s->wait.kind) {
        return wasiputstats(c, out);
    }
    Arena   a = s->work;
    WasiAsk q = {};
    q.op     = f->dir ? PF_LSTAT : PF_FSTAT;
    q.at     = f->dir ? wasifolder(s, &a, f) : WasiAt{};
    q.file   = f;
    q.follow = 1;
    if (q.at.err) {
        c->slots[0] = (u32)q.at.err;
        return SWASHM_OK;
    }
    return wasiask(c, &q);
}

static int wasi_pathstat(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    u8       *path = plugmem(c, c->slots[2], c->slots[3], &t);
    u8       *out  = t ? 0 : plugmem(c, c->slots[4], WASI_FILESTAT, &t);
    if (t) {
        return t;
    } else if (swashm_charge(c, 64 + PLUGARG(c, 3)/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (s->wait.kind) {
        return wasiputstats(c, out);
    }
    Arena   a = s->work;
    WasiAsk q = {};
    q.op     = PF_LSTAT;
    q.at     = wasiat(s, &a, PLUGARG(c, 0), {path, PLUGARG(c, 3)}, 0);
    q.follow = PLUGARG(c, 1)&WASI_FOLLOW || q.at.folder;
    if (q.at.err) {
        c->slots[0] = (u32)q.at.err;
        return SWASHM_OK;
    }
    return wasiask(c, &q);
}

// Descriptors 0-2 are a terminal's, which can't seek or tell, so that
// wasi-libc's isatty says so, and its printf buffers lines.
static int wasi_fdstat(swashm_Call *c)
{
    i32 t   = 0;
    u8 *out = plugmem(c, c->slots[1], WASI_FDSTAT, &t);
    i32 fd  = PLUGARG(c, 0);
    if (!out) {
        return t;
    }
    PlugFile *f = plugfd((PlugSlot *)c->user, fd);
    if (!f && !wasistdio(fd)) {
        return wasierr(c, WASI_EBADF);
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    for (i32 i = 0; i < WASI_FDSTAT; i++) {
        out[i] = 0;
    }
    if (f) {
        out[0] = f->conn ? WASI_STREAM : f->dir ? WASI_DIR : WASI_FILE;
        out[2] = (u8)f->flags;
        plugput64(out+8, (i64)f->rights);
        plugput64(out+16, (i64)f->inherit);
    } else {
        out[0] = WASI_CHARDEV;
        plugput64(out+8, (fd ? WASI_RIGHTWRITE : WASI_RIGHTREAD) | WASI_RIGHTPOLL);
    }
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int wasi_setflags(swashm_Call *c)
{
    i32       fd    = PLUGARG(c, 0);
    i32       flags = PLUGARG(c, 1);
    PlugFile *f     = plugfd((PlugSlot *)c->user, fd);
    if (!f) {
        return wasinofile(c, fd);
    } else if (flags & ~WASI_FLAGS) {
        return wasierr(c, WASI_EINVAL);
    }
    int r = wasierr(c, 0);
    f->flags = r==SWASHM_OK ? flags : f->flags;
    return r;
}

// The terminal stays open, and what was opened in its place gives it back.
static int wasi_fdclose(swashm_Call *c)
{
    PlugSlot *s  = (PlugSlot *)c->user;
    i32       fd = PLUGARG(c, 0);
    PlugFile *f  = plugfd(s, fd);
    if (f && f->conn && plugnetlinger(s, f->conn)) {
        return SWASHM_YIELDED;
    }
    int r = wasierr(c, f || wasistdio(fd) ? 0 : WASI_EBADF);
    if (f && r==SWASHM_OK) {
        plugfdclose(s, fd);
    }
    return r;
}

// One number's file for another, whose own is closed: as wasi-libc's
// freopen and dup2 have it. The terminal's can't be had by another number.
static int wasi_renumber(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       from = PLUGARG(c, 0);
    i32       to   = PLUGARG(c, 1);
    PlugFile *f    = plugfd(s, from);
    PlugFile *old  = plugfd(s, to);
    i32       err  = (!f && !wasistdio(from)) || (!old && !wasistdio(to)) ? WASI_EBADF :
                     !f                                                  ? WASI_ENOTSUP : 0;
    if (!err && from!=to && old && old->conn && plugnetlinger(s, old->conn)) {
        return SWASHM_YIELDED;
    }
    int r = wasierr(c, err);
    if (!err && from!=to && r==SWASHM_OK) {
        if (old) {
            plugfdclose(s, to);
        }
        s->inst->fds[to]   = f;
        s->inst->fds[from] = 0;
        if (f->conn) {
            f->conn->fd = to;
        }
    }
    return r;
}

// To the end waits, as the file may have grown.
static int wasi_fdseek(swashm_Call *c)
{
    enum { SET, CUR, END };
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    i32       fd  = PLUGARG(c, 0);
    i64       off = (i64)c->slots[1];
    i32       how = PLUGARG(c, 2);
    PlugFile *f   = plugfd(s, fd);
    if (!f || f->conn) {
        return wasierr(c, f || wasistdio(fd) ? WASI_ESPIPE : WASI_EBADF);
    }
    u8 *out = plugmem(c, c->slots[3], 8, &t);
    if (!out) {
        return t;
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    i64 base = how==CUR ? f->pos : 0;
    i32 err  = f->dir ? WASI_EBADF : how<SET || how>END ? WASI_EINVAL : 0;
    if (s->wait.kind) {
        PlugFsJob *j = 0;
        err  = wasiback(s, &j);
        base = err ? 0 : j->stat.size;
        wasiend(c, err);
    } else if (!err && how==END) {
        WasiAsk q = {};
        q.op   = PF_FSTAT;
        q.file = f;
        return wasiask(c, &q);
    }
    i64 most = (i64)((u64)-1 >> 1) - base;  // neither is negative
    err = err          ? err :
          off > most   ? WASI_EOVERFLOW :
          base+off < 0 ? WASI_EINVAL : 0;
    if (!err) {
        f->pos = base + off;
        plugput64(out, f->pos);
    }
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

static int wasi_fdtell(swashm_Call *c)
{
    i32       t  = 0;
    i32       fd = PLUGARG(c, 0);
    PlugFile *f  = plugfd((PlugSlot *)c->user, fd);
    if (!f || f->conn || f->dir) {
        b32 pipe = f ? f->conn!=0 : wasistdio(fd);
        return wasierr(c, pipe ? WASI_ESPIPE : WASI_EBADF);
    }
    u8 *out = plugmem(c, c->slots[1], 8, &t);
    if (!out) {
        return t;
    } else if (swashm_charge(c, 16)) {
        return SWASHM_OUTOFFUEL;
    }
    plugput64(out, f->pos);
    c->slots[0] = 0;
    return SWASHM_OK;
}

// What is kept of a file for want bytes at off: all of them, or those left
// to its end, else null. At its end it is asked again, as it may grow.
static Str wasiahead(PlugSlot *s, PlugFile *f, i64 off, iz want)
{
    i64 at = off - f->aheadat;
    if (f->writes!=s->p->fs->writes || f->epoch!=s->epoch || at<0 || at>=f->aheadlen) {
        return {};
    }
    Str r = {f->ahead + at, f->aheadlen - (iz)at};
    return r.len>=want ? takehead(r, want) : f->aheadend ? r : Str{};
}

static int wasirecv(swashm_Call *c, PlugConn *n, WasiBufs b, u8 *got, i32 flags);
static int wasisend(swashm_Call *c, PlugConn *n, WasiBufs b, u8 *put);

// fd_read, and fd_pread, which has its offset, and leaves the file's alone.
static int wasiread(swashm_Call *c, b32 at)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    i32       fd   = PLUGARG(c, 0);
    PlugFile *f    = plugfd(s, fd);
    u8       *got  = plugmem(c, c->slots[at ? 4 : 3], 4, &t);
    if (!got) {
        return t;
    } else if (!f && at) {
        return wasinofile(c, fd);
    } else if (!f && fd) {
        return wasierr(c, WASI_EBADF);
    } else if (!f) {  // the terminal, which is at its end
        if (swashm_charge(c, 16)) {
            return SWASHM_OUTOFFUEL;
        }
        plugput32(got, 0);
        c->slots[0] = 0;
        return SWASHM_OK;
    }
    WasiBufs b = wasibufs(c, c->slots[1], c->slots[2], &t);
    if (t) {
        return t;
    } else if (f->conn) {
        return at ? wasierr(c, WASI_ESPIPE) : wasirecv(c, f->conn, b, got, 0);
    }
    i64 off  = at ? (i64)c->slots[3] : f->pos;
    iz  want = (iz)(b.len<PLUG_FSMAX ? b.len : (i64)PLUG_FSMAX);
    Str data = {};
    i32 err  = 0;
    if (s->wait.kind) {
        if (swashm_charge(c, 16 + s->wait.out.len/16)) {
            return SWASHM_OUTOFFUEL;
        }
        PlugFsJob *j = 0;
        err = wasiback(s, &j);
        if (!err) {
            data = j->out;
            iz end = (byte *)f->ahead - f->region->base + PLUG_AHEAD;
            if (j->cap<=PLUG_AHEAD && os_commit(f->region, end)) {
                copybytes(f->ahead, data.data, data.len);
                f->aheadlen = data.len;
                f->aheadat  = j->off;
                f->aheadend = data.len < j->cap;
                f->writes   = j->writes;
                f->epoch    = j->epoch;
            }
            data = data.len>want ? takehead(data, want) : data;
            t    = wasicopy(c, b, data.data, data.len, 0);
        }
        wasiend(c, err);
    } else {
        if (swashm_charge(c, 16 + b.n + want/16)) {
            return SWASHM_OUTOFFUEL;
        }
        err  = f->dir                        ? WASI_EISDIR :
               !(f->rights & WASI_RIGHTREAD) ? WASI_EBADF :
               off < 0                       ? WASI_EINVAL : 0;
        data = !err && want ? wasiahead(s, f, off, want) : Str{};
        if (!err && want && !data.len) {
            WasiAsk q = {};
            q.op   = PF_FREAD;
            q.file = f;
            q.off  = off;
            q.cap  = want<PLUG_AHEAD ? (iz)PLUG_AHEAD : want;
            return wasiask(c, &q);
        }
        t = wasicopy(c, b, data.data, data.len, 0);
    }
    if (t) {
        return t;
    } else if (!err) {
        f->pos = at ? f->pos : off+data.len;
        plugput32(got, (u32)data.len);
    }
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

static int wasi_fdread(swashm_Call *c)  { return wasiread(c, 0); }
static int wasi_fdpread(swashm_Call *c) { return wasiread(c, 1); }

// To the terminal: descriptor 1 or 2.
static int wasiwritelog(swashm_Call *c, i32 fd, WasiBufs b, u8 *put)
{
    PlugSlot *s = (PlugSlot *)c->user;
    i32       t = 0;
    if (swashm_charge(c, 16 + b.len)) {
        return SWASHM_OUTOFFUEL;
    }
    for (i32 i = 0; i < b.n; i++) {
        u32 len = plugget32(b.v + 8*i + 4);
        plugstdio(s, fd, plugmem(c, plugget32(b.v + 8*i), len, &t), len);
    }
    plugput32(put, (u32)b.len);
    c->slots[0] = 0;
    return SWASHM_OK;
}

// fd_write, and fd_pwrite, which has its offset, and leaves the file's
// alone. A write is all done or fails, but past PLUG_FSMAX it is short.
static int wasiwrite(swashm_Call *c, b32 at)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       t   = 0;
    i32       fd  = PLUGARG(c, 0);
    PlugFile *f   = plugfd(s, fd);
    if (!f && (at || (fd!=1 && fd!=2))) {
        return at ? wasinofile(c, fd) : wasierr(c, WASI_EBADF);
    }
    u8      *put = plugmem(c, c->slots[at ? 4 : 3], 4, &t);
    WasiBufs b   = put ? wasibufs(c, c->slots[1], c->slots[2], &t) : WasiBufs{};
    if (!put || t) {
        return t;
    } else if (!f) {
        return wasiwritelog(c, fd, b, put);
    } else if (f->conn) {
        return at ? wasierr(c, WASI_ESPIPE) : wasisend(c, f->conn, b, put);
    }
    b32 append = !at && f->flags&WASI_APPEND;
    i64 off    = at ? (i64)c->slots[3] : f->pos;
    iz  len    = (iz)(b.len<PLUG_FSMAX ? b.len : (i64)PLUG_FSMAX);
    if (s->wait.kind) {
        if (swashm_charge(c, 16)) {
            return SWASHM_OUTOFFUEL;
        }
        PlugFsJob *j   = 0;
        i32        err = wasiback(s, &j);
        if (!err) {
            f->pos = at ? f->pos : append ? j->stat.size : off+len;
            plugput32(put, (u32)len);
        }
        return wasiend(c, err);
    } else if (swashm_charge(c, 16 + b.n + len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 err = f->dir || !(f->rights & WASI_RIGHTWRITE)   ? WASI_EBADF :
              off < 0                                    ? WASI_EINVAL :
              off > (i64)((u64)-1 >> 1) - len && !append ? WASI_EFBIG : 0;
    if (err || !len) {
        if (!err) {
            plugput32(put, 0);
        }
        c->slots[0] = (u32)err;
        return SWASHM_OK;
    }
    WasiAsk q = {};
    q.op   = PF_FWRITE;
    q.file = f;
    q.off  = append ? -1 : off;
    q.bufs = b;
    q.len  = len;
    q.sync = !!(f->flags & (WASI_DSYNC|WASI_SYNC));
    return wasiask(c, &q);
}

static int wasi_fdwrite(swashm_Call *c)  { return wasiwrite(c, 0); }
static int wasi_fdpwrite(swashm_Call *c) { return wasiwrite(c, 1); }

// A folder's entries, as they were when it was asked for the first: each
// says where the next is, the last one that fits cut at the buffer's end,
// so that a full buffer says that there are more. "." and ".." aren't
// among them.
static int wasi_readdir(swashm_Call *c)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    i32       t    = 0;
    i32       fd   = PLUGARG(c, 0);
    PlugFile *f    = plugfd(s, fd);
    u8       *buf  = plugmem(c, c->slots[1], c->slots[2], &t);
    u8       *used = t ? 0 : plugmem(c, c->slots[4], 4, &t);
    iz        cap  = PLUGARG(c, 2);
    u64       from = c->slots[3];
    if (t) {
        return t;
    } else if (!f) {
        return wasinofile(c, fd);
    } else if (!f->dir) {
        return wasierr(c, WASI_ENOTDIR);
    } else if (swashm_charge(c, 64 + cap/16)) {
        return SWASHM_OUTOFFUEL;
    } else if (s->wait.kind) {
        PlugFsJob *j   = 0;
        i32        err = wasiback(s, &j);
        if (!err) {
            if (f->names) {
                os_release(s->p->os, f->names);
            }
            f->names = j->names;
            j->names = 0;
        }
        wasiend(c, err);
        if (err) {
            return SWASHM_OK;
        }
    } else if (!from || !f->names) {
        Arena   a = s->work;
        WasiAsk q = {};
        q.op     = PF_NAMES;
        q.at     = wasifolder(s, &a, f);
        q.file   = f;
        q.follow = 1;
        if (q.at.err) {
            c->slots[0] = (u32)q.at.err;
            return SWASHM_OK;
        }
        return wasiask(c, &q);
    }

    PlugNames *l = (PlugNames *)f->names->base;
    iz         n = 0;
    for (iz i = from<(u64)l->len ? (iz)from : l->len; i<l->len && n<cap; i++) {
        PlugName *v = l->v + i;
        u8        head[WASI_DIRENT] = {};
        plugput64(head, i + 1);
        plugput64(head+8, (i64)v->ino);
        plugput32(head+16, (u32)v->name.len);
        head[20] = (u8)v->type;
        Str parts[] = {{head, WASI_DIRENT}, v->name};
        for (i32 k = 0; k < 2; k++) {
            iz len = parts[k].len<cap-n ? parts[k].len : cap-n;
            copybytes(buf+n, parts[k].data, len);
            n += len;
        }
    }
    plugput32(used, (u32)n);
    c->slots[0] = 0;
    return SWASHM_OK;
}

static int wasi_fdsync(swashm_Call *c)
{
    PlugSlot *s  = (PlugSlot *)c->user;
    i32       fd = PLUGARG(c, 0);
    PlugFile *f  = plugfd(s, fd);
    if (!f) {
        return wasinofile(c, fd);
    } else if (f->conn) {
        return wasierr(c, WASI_EINVAL);
    } else if (f->dir) {
        return wasierr(c, 0);  // there is nothing to wait for
    } else if (s->wait.kind) {
        return wasiover(c);
    } else if (swashm_charge(c, 64)) {
        return SWASHM_OUTOFFUEL;
    }
    WasiAsk q = {};
    q.op   = PF_FSYNC;
    q.file = f;
    return wasiask(c, &q);
}

// Cut or grow a file (fd_filestat_set_size), or only grow it, with zeros
// (fd_allocate).
static int wasiresize(swashm_Call *c, b32 grow)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       fd  = PLUGARG(c, 0);
    PlugFile *f   = plugfd(s, fd);
    u64       off = c->slots[1];
    u64       len = grow ? c->slots[2] : 0;
    u64       max = (u64)-1 >> 1;
    if (!f) {
        return wasinofile(c, fd);
    } else if (f->conn) {
        return wasierr(c, WASI_EINVAL);
    } else if (s->wait.kind) {
        return wasiover(c);
    } else if (f->dir || !(f->rights & WASI_RIGHTWRITE)) {
        return wasierr(c, WASI_EBADF);
    } else if (grow && !len) {
        return wasierr(c, WASI_EINVAL);
    } else if (off>max || len>max-off) {
        return wasierr(c, WASI_EFBIG);
    } else if (swashm_charge(c, 64)) {
        return SWASHM_OUTOFFUEL;
    }
    WasiAsk q = {};
    q.op   = grow ? PF_FGROW : PF_FSIZE;
    q.file = f;
    q.off  = (i64)(off + len);
    return wasiask(c, &q);
}

static int wasi_setsize(swashm_Call *c)  { return wasiresize(c, 0); }
static int wasi_allocate(swashm_Call *c) { return wasiresize(c, 1); }

static int wasi_advise(swashm_Call *c)  // which nothing heeds
{
    i32       fd = PLUGARG(c, 0);
    PlugFile *f  = plugfd((PlugSlot *)c->user, fd);
    return !f ? wasinofile(c, fd) :
           wasierr(c, f->conn ? WASI_ESPIPE : (u32)PLUGARG(c, 3)>5 ? WASI_EINVAL : 0);
}

// WASI's connections
//
// Those of net_open, as descriptors: what net_line or net_read left is what
// fd_read reads next, and the other way around. They wait as those do, and
// a call cut off loses nothing by it, but for a write that waits to be out,
// after which the connection takes no more. A write has no flags, so that
// no secret goes out by it.
//
// Without waiting (WASI_NONBLOCK), a read of nothing and a write while an
// earlier one isn't out give EAGAIN. Such a write takes PLUG_NETBUF bytes at
// most, and has ended before they are out: closing waits for them
// (plugnetlinger), and how that went is told by what is done next.

// fd_read, and sock_recv with its flags: at most PLUG_NETBUF bytes, once
// there are some, or with WASI_WAITALL so many.
static int wasirecv(swashm_Call *c, PlugConn *n, WasiBufs b, u8 *got, i32 flags)
{
    PlugSlot *s    = (PlugSlot *)c->user;
    PlugWait *w    = &s->wait;
    iz        held = n->len - n->off;
    iz        most = b.len<PLUG_NETBUF ? (iz)b.len : (iz)PLUG_NETBUF;
    iz        want = !most || flags&WASI_WAITALL ? most : 1;
    iz        len  = held<most ? held : most;
    b32       over = n->ended || n->deaf;
    if (swashm_charge(c, 16 + b.n + len/16)) {
        return SWASHM_OUTOFFUEL;
    }
    i32 err = wasierrno(w->kind && w->result<0 ? w->result : plugnowait(s));
    *w = {};
    if (!err && held<want && !over) {
        if (!(n->file.flags & WASI_NONBLOCK)) {
            plugnetroom(s->p, n);  // all of it, as what it waits for may need it
            return plugnetwait(s, PN_READ, n->fd, 0, (i32)want);
        }
        err = held ? 0 : WASI_EAGAIN;
    } else if (!err && most && !held && !n->deaf) {
        err = wasierrno(n->err);  // its end, or how it broke
    }
    if (!err) {
        i32 t = wasicopy(c, b, n->buf + n->off, len, 0);
        if (t) {
            return t;
        } else if (flags & WASI_PEEK) {
            plugnetroom(s->p, n);  // all of it, as it may be after more than is held
        } else {
            plugnettake(s->p, n, len);
        }
        plugput32(got, (u32)len);
    }
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

// fd_write and sock_send: all of it, but past PLUG_NETWRITE, or PLUG_NETBUF
// without waiting, it is short.
static int wasisend(swashm_Call *c, PlugConn *n, WasiBufs b, u8 *put)
{
    PlugSlot *s     = (PlugSlot *)c->user;
    PlugWait *w     = &s->wait;
    b32       waits = !(n->file.flags & WASI_NONBLOCK);
    i64       most  = waits ? PLUG_NETWRITE : PLUG_NETBUF;
    iz        len   = (iz)(b.len<most ? b.len : most);
    b32       again = w->kind && !plugnetdrained(s);
    if (swashm_charge(c, 16 + (again ? 0 : b.n + len/16))) {
        return SWASHM_OUTOFFUEL;
    }
    Arena a   = s->work;
    i32   err = wasierrno(again ? w->result : plugnowait(s));
    if (again) {
        n->cutoff |= err && w->op==PN_WRITE;
        *w = {};
    } else if (!err && (n->ended || n->shut)) {
        err = WASI_EPIPE;
    } else if (!err && n->cutoff) {
        err = WASI_EIO;
    } else if (!err && len && n->sending) {
        if (waits) {
            return plugnetwait(s, PN_DRAIN, n->fd);
        }
        err = WASI_EAGAIN;
    } else if (!err && !fits(&a, len)) {
        err = WASI_ENOMEM;
    } else if (!err && len) {
        Str out = {allocbytes(&a, len), len};
        i32 t   = wasicopy(c, b, out.data, len, 1);
        if (t) {
            return t;
        }
        plugnetsend(s->p, n, out);
        if (waits) {
            return plugnetwait(s, PN_WRITE, n->fd);
        }
    }
    if (!err) {
        plugput32(put, (u32)len);
    }
    c->slots[0] = (u32)err;
    return SWASHM_OK;
}

// sock_*'s connection, or null with why it has none.
static PlugConn *wasisock(swashm_Call *c, i32 *err)
{
    i32       fd = PLUGARG(c, 0);
    PlugFile *f  = plugfd((PlugSlot *)c->user, fd);
    *err = f || wasistdio(fd) ? WASI_ENOTSOCK : WASI_EBADF;
    return f ? f->conn : 0;
}

static int wasi_sockrecv(swashm_Call *c)
{
    i32       t     = 0;
    i32       err   = 0;
    i32       flags = PLUGARG(c, 3);
    PlugConn *n     = wasisock(c, &err);
    if (!n) {
        return wasierr(c, err);
    }
    u8      *got = plugmem(c, c->slots[4], 4, &t);
    u8      *how = got ? plugmem(c, c->slots[5], 2, &t) : 0;
    WasiBufs b   = how ? wasibufs(c, c->slots[1], c->slots[2], &t) : WasiBufs{};
    if (t) {
        return t;
    } else if (flags & ~(WASI_PEEK|WASI_WAITALL)) {
        return wasierr(c, WASI_EINVAL);
    }
    how[0] = how[1] = 0;  // none was cut short, as a stream has no messages
    return wasirecv(c, n, b, got, flags);
}

static int wasi_socksend(swashm_Call *c)
{
    i32       t   = 0;
    i32       err = 0;
    PlugConn *n   = wasisock(c, &err);
    if (!n) {
        return wasierr(c, err);
    }
    u8      *put = plugmem(c, c->slots[4], 4, &t);
    WasiBufs b   = put ? wasibufs(c, c->slots[1], c->slots[2], &t) : WasiBufs{};
    return t             ? t :
           PLUGARG(c, 3) ? wasierr(c, WASI_EINVAL)  // it has no flags
                         : wasisend(c, n, b, put);
}

// For writing, the server reads its end once what was written is out. For
// reading, what is held is dropped with what still comes, and reads are at
// the end.
static int wasi_sockshut(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    i32       err = 0;
    i32       how = PLUGARG(c, 1);
    PlugConn *n   = wasisock(c, &err);
    err = !n ? err : !how || how&~(WASI_SHUTREAD|WASI_SHUTWRITE) ? WASI_EINVAL : 0;
    int r = wasierr(c, err);
    if (err || r!=SWASHM_OK) {
        return r;
    }
    if (how&WASI_SHUTWRITE && !n->shut) {
        n->shut = 1;
        if (n->os) {
            os_netshut(s->p->os, n->os);
        }
    }
    if (how & WASI_SHUTREAD) {
        n->deaf = 1;
        plugnettake(s->p, n, n->len - n->off);
        plugnetroom(s->p, n);
    }
    return SWASHM_OK;
}

enum : i64 { WASI_NEVER = (i64)1 << 62 };  // a subscription's that only a record ends

// When a subscription is ready, in os_ticks: a clock's time, from since on
// if it is relative; -1 for at once, with its event's error, as a file is,
// and a connection that is ready, or in a call that is cancelled, where what
// is done with it next says so; else WASI_NEVER.
static i64 wasiready(PlugSlot *s, u8 *sub, i64 since, i64 now, i32 *err)
{
    Os       *os = s->p->os;
    u32       fd = plugget32(sub+16);  // or the clock
    PlugFile *f  = sub[8]!=WASI_CLOCK ? plugfd(s, (i32)fd) : 0;
    *err = 0;
    switch (sub[8]) {
    case WASI_FDREAD:
    case WASI_FDWRITE:
        if (f && f->conn && !s->cancel) {
            i32 what = sub[8]==WASI_FDREAD ? POLL_READ : POLL_WRITE;
            return plugnetready(f->conn, what) ? -1 : (i64)WASI_NEVER;
        }
        *err = f || (sub[8]==WASI_FDREAD ? !fd : fd==1 || fd==2) ? 0 : WASI_EBADF;
        return -1;
    case WASI_CLOCK:
        break;
    default:
        *err = WASI_EINVAL;
        return -1;
    }
    u64 ns    = plugget64(sub+24);
    i64 per   = 1000000000 / PLUG_TICKS;
    i64 ticks = (i64)(ns/(u64)per) + (ns%(u64)per != 0);
    b32 abs   = sub[40] & WASI_ABSTIME;
    if (fd == WASI_MONOTONIC) {
        return abs ? ticks : since + ticks;
    } else if (fd == WASI_REALTIME) {
        i64 ms = (i64)(ns/1000000) - os_time(os);  // until then
        return abs ? now + ms*(PLUG_TICKS/1000) : since + ticks;
    }
    *err = WASI_EINVAL;
    return -1;
}

// An event of a subscription that is ready. Of a connection it has the bytes
// that can be read, or how many a write takes, and whether it ended.
static void wasievent(PlugSlot *s, u8 *ev, u8 *sub, i32 err)
{
    for (i32 k = 0; k < WASI_EVSIZE; k++) {
        ev[k] = 0;
    }
    copybytes(ev, sub, 8);  // its userdata
    ev[8]  = (u8)err;
    ev[9]  = (u8)(err >> 8);
    ev[10] = sub[8];
    if (err || sub[8]==WASI_CLOCK) {
        return;
    }
    PlugFile *f    = plugfd(s, (i32)plugget32(sub+16));
    PlugConn *n    = f ? f->conn : 0;
    b32       read = sub[8] == WASI_FDREAD;
    if (n) {
        plugput64(ev+16, read ? n->len-n->off : n->sending ? 0 : (i64)PLUG_NETBUF);
        plugnetroom(s->p, n);  // all of it, as it may be after more than is held
    }
    ev[24] = (u8)((n ? n->ended : !f && read) ? WASI_HANGUP : 0);
}

// Connections are waited for, and clocks, as the sleep import waits, the
// soonest's time; other descriptors that are open are ready at once, and
// those that aren't give EBADF events. The events are those ready at once,
// else those that are when the wait ends, at which it is called again. A
// call cancelled has some at once, its wait cut short: the connections', or
// else the soonest clock's. One that may not wait gets ENOTSUP.
static int wasi_poll(swashm_Call *c)
{
    PlugSlot *s   = (PlugSlot *)c->user;
    PlugWait *w   = &s->wait;
    i32       t   = 0;
    u8       *nev = plugmem(c, c->slots[3], 4, &t);
    u8       *in  = nev ? plugguestn(c, c->slots[0], c->slots[2], WASI_SUBSIZE, &t) : 0;
    u8       *out = in ? plugguestn(c, c->slots[1], c->slots[2], WASI_EVSIZE, &t) : 0;
    i32       n   = PLUGARG(c, 2);
    if (t || !nev) {
        return t;
    } else if (!n) {
        return wasierr(c, WASI_EINVAL);
    } else if (swashm_charge(c, 16 + 16*(i64)n)) {
        return SWASHM_OUTOFFUEL;
    }

    b32 again = !!w->kind;
    i64 now   = os_ticks(s->p->os);
    i64 since = again ? w->since : now;
    i64 soon  = WASI_NEVER;
    *w = {};
    for (i32 i = 0; i < n; i++) {
        i32 err = 0;
        i64 at  = wasiready(s, in + i*WASI_SUBSIZE, since, now, &err);
        soon = at<soon ? at : soon;
    }
    soon = soon<now ? now : soon;

    i32 nowait = soon>now && !again ? plugnowait(s) : 0;
    if (nowait == PLUG_EBADCALL) {
        c->slots[0] = WASI_ENOTSUP;
        return SWASHM_OK;
    } else if (soon>now && !again && !nowait) {
        i32 conns = 0;
        for (i32 i = 0; i < PLUG_CONNS; i++) {
            s->conns[i].polls = 0;
        }
        for (i32 i = 0; i < n; i++) {
            u8       *sub = in + i*WASI_SUBSIZE;
            PlugConn *k   = sub[8]!=WASI_CLOCK ? plugconn(s, (i32)plugget32(sub+16)) : 0;
            if (k) {
                k->polls |= sub[8]==WASI_FDREAD ? POLL_READ : POLL_WRITE;
                conns++;
            }
        }
        w->kind  = conns ? PW_NET : PW_SLEEP;
        w->op    = conns ? PN_POLL : PN_NONE;
        w->job   = -1;  // no one connection's, but any whose polls are set
        w->until = soon==WASI_NEVER ? 0 : soon;
        w->since = now;
        return SWASHM_YIELDED;
    }

    i32 count = 0;
    for (i32 i = 0; i < n; i++) {
        u8  sub[WASI_SUBSIZE];  // a copy, as the events may lie over them
        i32 err = 0;
        copybytes(sub, in + i*WASI_SUBSIZE, WASI_SUBSIZE);
        if (wasiready(s, sub, since, now, &err) <= soon) {
            wasievent(s, out + count*WASI_EVSIZE, sub, err);
            count++;
        }
    }
    plugput32(nev, (u32)count);
    c->slots[0] = 0;
    return SWASHM_OK;
}

// The call fails, the instance with it, as a program that exited.
static int wasi_exit(swashm_Call *c)
{
    PlugSlot *s = (PlugSlot *)c->user;
    s->exited   = 1;
    s->exitcode = (u32)c->slots[0];
    return swashm_trap(c, swashm_str("prospero: it exited (WASI proc_exit)"));
}

static int wasi_random(swashm_Call *c)
{
    int r = plug_random(c);
    if (r == SWASHM_OK) {
        c->slots[0] = 0;
    }
    return r;
}


// The ABI's imports, with their types. Those without a function are
// the ones this version doesn't provide.
struct PlugAbi {
    Str             name;
    swashm_Type     params[9];
    i32             nparams;
    swashm_Type     result;  // 0 for none
    swashm_HostFunc fn;
};

enum : swashm_Type {
    PI = SWASHM_I32,
    PL = SWASHM_I64,
    PP = 1,           // a pointer: i32, or i64 in a 64-bit memory (wasm64)
};

static PlugAbi plugabi[] = {
    {"input",           {PP,PI},          2, PI, plug_input},
    {"body",            {PP,PI},          2, PI, plug_body},
    {"reply",           {PP,PI},          2, PI, plug_reply},
    {"display",         {PP,PI},          2, PI, plug_display},
    {"reply_body",      {PP,PI},          2, PI, plug_replybody},
    {"log",             {PI,PP,PI},       3, 0,  plug_log},
    {"json_text",       {PP,PI,PP,PI,PP,PI}, 6, PI, plug_jsontext},
    {"json_raw",        {PP,PI,PP,PI,PP,PI}, 6, PI, plug_jsonraw},
    {"time",            {},               0, PL, plug_time},
    {"random",          {PP,PI},          2, 0,  plug_random},
    {"sleep",           {PI},             1, PI, plug_sleep},
    {"fs_read",         {PP,PI,PL,PP,PI}, 5, PI, plug_fsread},
    {"fs_write",        {PP,PI,PP,PI,PI}, 5, PI, plug_fswrite},
    {"fs_stat",         {PP,PI,PP},       3, PI, plug_fsstat},
    {"fs_list",         {PP,PI,PP,PI},    4, PI, plug_fslist},
    {"fs_mkdir",        {PP,PI},          2, PI, plug_fsmkdir},
    {"fs_remove",       {PP,PI},          2, PI, plug_fsremove},
    {"http_open",       {PP,PI,PP,PI},    4, PI, plug_httpopen},
    {"http_head",       {PI,PP,PI},       3, PI, plug_httphead},
    {"http_read",       {PI,PP,PI},       3, PI, plug_httpread},
    {"http_close",      {PI},             1, 0,  plug_httpclose},
    {"net_open",        {PP,PI,PI,PI},    4, PI, plug_netopen},
    {"net_tls",         {PI},             1, PI, plug_nettls},
    {"net_read",        {PI,PP,PI,PI},    4, PI, plug_netread},
    {"net_line",        {PI,PP,PI,PI},    4, PI, plug_netline},
    {"net_write",       {PI,PP,PI,PI},    4, PI, plug_netwrite},
    {"net_close",       {PI},             1, 0,  plug_netclose},
    {"agent_fs_read",   {PP,PI,PL,PP,PI}, 5, PI, plug_agentfsread},
    {"agent_fs_write",  {PP,PI,PP,PI,PI}, 5, PI, plug_agentfswrite},
    {"agent_fs_stat",   {PP,PI,PP},       3, PI, plug_agentfsstat},
    {"agent_fs_list",   {PP,PI,PP,PI},    4, PI, plug_agentfslist},
    {"agent_http_open", {PP,PI,PP,PI},    4, PI, plug_agenthttpopen},
    {"notify",          {PP,PI,PP,PI,PI}, 5, PI, plug_notify},
    {"job_read",        {PP,PI,PL,PL,PP,PI}, 6, PI, plug_jobread},
    {"compact",         {PP,PI,PP,PI,PI}, 5, PI, plug_compact},
};

// WASI preview 1's, all of them, as wasi_snapshot_preview1 has them.
static PlugAbi plugwasi[] = {
    {"args_get",                {PI,PI},                      2, PI, wasi_none},
    {"args_sizes_get",          {PI,PI},                      2, PI, wasi_sizes},
    {"environ_get",             {PI,PI},                      2, PI, wasi_none},
    {"environ_sizes_get",       {PI,PI},                      2, PI, wasi_sizes},
    {"clock_res_get",           {PI,PI},                      2, PI, wasi_clockres},
    {"clock_time_get",          {PI,PL,PI},                   3, PI, wasi_clocktime},
    {"fd_advise",               {PI,PL,PL,PI},                4, PI, wasi_advise},
    {"fd_allocate",             {PI,PL,PL},                   3, PI, wasi_allocate},
    {"fd_close",                {PI},                         1, PI, wasi_fdclose},
    {"fd_datasync",             {PI},                         1, PI, wasi_fdsync},
    {"fd_fdstat_get",           {PI,PI},                      2, PI, wasi_fdstat},
    {"fd_fdstat_set_flags",     {PI,PI},                      2, PI, wasi_setflags},
    {"fd_fdstat_set_rights",    {PI,PL,PL},                   3, PI, wasi_fdnotsup},
    {"fd_filestat_get",         {PI,PI},                      2, PI, wasi_filestat},
    {"fd_filestat_set_size",    {PI,PL},                      2, PI, wasi_setsize},
    {"fd_filestat_set_times",   {PI,PL,PL,PI},                4, PI, wasi_fdnotsup},
    {"fd_pread",                {PI,PI,PI,PL,PI},             5, PI, wasi_fdpread},
    {"fd_prestat_get",          {PI,PI},                      2, PI, wasi_prestat},
    {"fd_prestat_dir_name",     {PI,PI,PI},                   3, PI, wasi_prestatname},
    {"fd_pwrite",               {PI,PI,PI,PL,PI},             5, PI, wasi_fdpwrite},
    {"fd_read",                 {PI,PI,PI,PI},                4, PI, wasi_fdread},
    {"fd_readdir",              {PI,PI,PI,PL,PI},             5, PI, wasi_readdir},
    {"fd_renumber",             {PI,PI},                      2, PI, wasi_renumber},
    {"fd_seek",                 {PI,PL,PI,PI},                4, PI, wasi_fdseek},
    {"fd_sync",                 {PI},                         1, PI, wasi_fdsync},
    {"fd_tell",                 {PI,PI},                      2, PI, wasi_fdtell},
    {"fd_write",                {PI,PI,PI,PI},                4, PI, wasi_fdwrite},
    {"path_create_directory",   {PI,PI,PI},                   3, PI, wasi_mkdir},
    {"path_filestat_get",       {PI,PI,PI,PI,PI},             5, PI, wasi_pathstat},
    {"path_filestat_set_times", {PI,PI,PI,PI,PL,PL,PI},       7, PI, wasi_notsup},
    {"path_link",               {PI,PI,PI,PI,PI,PI,PI},       7, PI, wasi_notsup},
    {"path_open",               {PI,PI,PI,PI,PI,PL,PL,PI,PI}, 9, PI, wasi_pathopen},
    {"path_readlink",           {PI,PI,PI,PI,PI,PI},          6, PI, wasi_readlink},
    {"path_remove_directory",   {PI,PI,PI},                   3, PI, wasi_rmdir},
    {"path_rename",             {PI,PI,PI,PI,PI,PI},          6, PI, wasi_rename},
    {"path_symlink",            {PI,PI,PI,PI,PI},             5, PI, wasi_symlink},
    {"path_unlink_file",        {PI,PI,PI},                   3, PI, wasi_unlink},
    {"poll_oneoff",             {PI,PI,PI,PI},                4, PI, wasi_poll},
    {"proc_exit",               {PI},                         1, 0,  wasi_exit},
    {"proc_raise",              {PI},                         1, PI, wasi_nosys},
    {"random_get",              {PI,PI},                      2, PI, wasi_random},
    {"sched_yield",             {},                           0, PI, wasi_none},
    {"sock_accept",             {PI,PI,PI},                   3, PI, wasi_nosys},
    {"sock_recv",               {PI,PI,PI,PI,PI,PI},          6, PI, wasi_sockrecv},
    {"sock_send",               {PI,PI,PI,PI,PI},             5, PI, wasi_socksend},
    {"sock_shutdown",           {PI,PI},                      2, PI, wasi_sockshut},
};

// Emscripten's, from env, which its libc leaves for JavaScript where
// WASI has nothing. Its syscalls, __syscall_*, are linked by plugsyscall.
static PlugAbi plugemsc[] = {
    {"emscripten_notify_memory_growth", {PP}, 1, 0, emsc_none},  // size_t, unused
};

// The import that a module's import names, null for none.
static PlugAbi *plugimport(Str mod, Str name)
{
    PlugAbi *t = mod=="prospero" ? plugabi
               : mod=="wasi_snapshot_preview1" ? plugwasi
               : mod=="env" ? plugemsc
               : 0;
    i32      n = mod=="prospero" ? countof(plugabi)
               : mod=="wasi_snapshot_preview1" ? countof(plugwasi)
               : mod=="env" ? countof(plugemsc)
               : 0;
    for (i32 i = 0; i < n; i++) {
        if (t[i].name == name) {
            return &t[i];
        }
    }
    return 0;
}

// An Emscripten syscall, env.__syscall_NAME of any integer parameters
// returning an i32, as one that fails with ENOSYS, or null if the
// import isn't one. Its type is the module's, in perm.
static PlugAbi *plugsyscall(Arena *perm, swashm_Port port, Str mod, Str name)
{
    if (mod!="env" || !startswith(name, "__syscall_") ||
            port.type.kind!=SWASHM_EXTERN_FUNC) {
        return 0;
    }
    swashm_Signature sig = port.type.sig;
    PlugAbi          *a  = 0;
    if (sig.nresults!=1 || sig.results[0]!=PI || sig.nparams>countof(a->params)) {
        return 0;
    }
    for (i32 i = 0; i < sig.nparams; i++) {
        if (sig.params[i]!=PI && sig.params[i]!=PL) {
            return 0;
        }
    }
    a = alloc<PlugAbi>(perm, 1);
    a->name    = name;
    a->nparams = sig.nparams;
    a->result  = PI;
    a->fn      = emsc_nosys;
    for (i32 i = 0; i < sig.nparams; i++) {
        a->params[i] = sig.params[i];
    }
    return a;
}

// Whether an env import's name is Emscripten's, for JavaScript to
// provide: emscripten_*, _emscripten_*, __syscall_* and *_js.
static b32 plugisemsc(Str name)
{
    return startswith(name, "emscripten_") || startswith(name, "_emscripten_") ||
           startswith(name, "__syscall_") || endswith(name, "_js");
}

// Whether an env import is how Emscripten does setjmp or exceptions in
// JavaScript, without Wasm's exceptions: invoke_* and the like.
static b32 plugisemscjmp(Str name)
{
    return startswith(name, "invoke_") || name=="_emscripten_throw_longjmp" ||
           startswith(name, "__cxa_");
}

// Why an import none provides isn't, by its module: a hint at the build
// that made it.
static Str plugunknown(swashm_Port port, Str mod, Str name)
{
    if (port.type.kind != SWASHM_EXTERN_FUNC) {
        return ", which isn't a function: a plugin defines its own memory, "
               "tables and globals";
    }
    return mod=="wasi_snapshot_preview1" ? Str(", which isn't one of WASI preview 1's")
         : mod=="wasi_unstable" ? Str(", an older WASI's: build for wasm32-wasip1")
         : mod=="env" && plugisemscjmp(name)
           ? Str(", Emscripten's for setjmp or exceptions in JavaScript: build with "
                 "-fwasm-exceptions -sSUPPORT_LONGJMP=wasm -sWASM_LEGACY_EXCEPTIONS=0")
         : mod=="env" && plugisemsc(name)
           ? Str(", Emscripten's, for JavaScript to provide, which Prospero doesn't "
                 "(but for its syscalls): define it in C, or build with clang and "
                 "wasi-libc")
         : mod=="env" ? Str(", which its build left undefined: define it, or "
                            "link what defines it")
         : Str(", which isn't one of Prospero's");
}

static Str plugstr(swashm_Str s)
{
    return {s.data, s.len};
}

// Whether a module's type is a GC array of mutable i8, the one way
// bytes pass as a reference, nullable or not.
static b32 plugbytes(swashm_Module *m, swashm_Type t)
{
    if (!(t & SWASHM_CONCRETE)) {
        return 0;
    }
    swashm_TypeInfo ti = swashm_moduletype(m, (swashm_Size)(t >> 32));
    return ti.kind==SWASHM_DEF_ARRAY && ti.mut && ti.elem==SWASHM_I8;
}

// Whether a module's signature is (params) -> (result), 0 for none. A
// pointer (PP) may be an i32 or i64 into memory, or a GC byte array,
// each argument as it is.
static b32 plugsig(swashm_Module *m, swashm_Signature s, swashm_Type *params, i32 n,
                   swashm_Type result)
{
    if (s.nparams!=n || s.nresults!=(result ? 1 : 0) || (result && s.results[0]!=result)) {
        return 0;
    }
    for (i32 i = 0; i < n; i++) {
        b32 mem = s.params[i]==PI || s.params[i]==PL;
        b32 ptr = params[i]==PP && (mem || plugbytes(m, s.params[i]));
        if (!ptr && s.params[i]!=params[i]) {
            return 0;
        }
    }
    return 1;
}

// Whether a signature takes or gives a reference to one of its module's
// own types.
static b32 plugconcrete(swashm_Signature s)
{
    b32 r = 0;
    for (i32 i = 0; i < s.nparams; i++) {
        r |= (s.params[i] & SWASHM_CONCRETE) != 0;
    }
    for (i32 i = 0; i < s.nresults; i++) {
        r |= (s.results[i] & SWASHM_CONCRETE) != 0;
    }
    return r;
}

// Whether swashm_newfunctype makes an import's type from its signature:
// final, alone in its rec group, with no supertype, and naming none of
// the module's types (a signature's concrete indexes are the module's,
// not the store's). Any other needs swashm_importtype.
static b32 plugplain(swashm_Module *m, swashm_Port port)
{
    swashm_TypeInfo t = swashm_moduletype(m, port.typeidx);
    return t.kind==SWASHM_DEF_FUNC && t.final && t.ngroup==1 && t.super<0 &&
           !plugconcrete(port.type.sig);
}

// Whether a module's memory has 64-bit addresses (wasm64), as its
// exported memory says.
static b32 plugmem64(swashm_Module *m)
{
    for (iz i = 0; i < swashm_exportcount(m); i++) {
        swashm_Port port = swashm_exportinfo(m, i);
        if (port.type.kind == SWASHM_EXTERN_MEMORY) {
            return port.type.flags & SWASHM_ADDR64;
        }
    }
    return 0;
}

// Why an import's type is wrong: from a GC build, bytes pass as arrays
// of mutable i8; from a 64-bit build, pointers may be i64, but sizes
// are i32, and WASI here is wasm32's.
static Str plugwrongtype(Str mod, b32 mem64, b32 refs)
{
    if (refs && mod=="prospero") {
        return " with the wrong type: its bytes may pass as GC arrays, but only of "
               "mutable i8, (array (mut i8)), and its sizes are still i32";
    } else if (!mem64) {
        return " with the wrong type";
    } else if (mod == "prospero") {
        return " with the wrong type: in wasm64 its pointers are i64, but its sizes "
               "are still i32 (int), as prospero.h declares them";
    }
    return " with the wrong type: Prospero's WASI is wasm32's, with 32-bit pointers "
           "and sizes, so build for wasm32-wasip1";
}


// Loading

// The handlers this version calls, with their types, and those it
// knows but doesn't call yet.
static swashm_Type plugi32[] = {SWASHM_I32};

struct PlugExport {
    Str          name;
    swashm_Type *params;
    i32          nparams;
    swashm_Type  result;
    b32          called;
};

static PlugExport plugexports[] = {
    {"_initialize",           0,       0, 0,          1},
    {"prospero_init",         plugi32, 1, SWASHM_I32, 1},
    {"prospero_fini",         0,       0, 0,          1},
    {"prospero_on_tool_call", plugi32, 1, SWASHM_I32, 1},
    {"prospero_on_record",    plugi32, 1, SWASHM_I32, 1},
    {"prospero_tool",         plugi32, 1, SWASHM_I32, 1},
    {"prospero_skill",        plugi32, 1, SWASHM_I32, 1},
    {"prospero_service",      plugi32, 1, SWASHM_I32, 1},
    {"prospero_endpoint_encode", plugi32, 1, SWASHM_I32, 0},
    {"prospero_endpoint_decode", plugi32, 1, SWASHM_I32, 0},
    {"prospero_search_encode",   plugi32, 1, SWASHM_I32, 1},
    {"prospero_search_decode",   plugi32, 1, SWASHM_I32, 1},
};

static swashm_Config plugconfig(Plugin *p, PlugInst *in);

// The store region an instance takes (Swashm's bound with headroom),
// or -1 if the module asks more than its limits allow.
static iz plugsize(Plugin *p)
{
    swashm_Config     sc = plugconfig(p, 0);
    swashm_ExecConfig xc = {PLUG_STACK, PLUG_FRAMES, 0};
    iz n = swashm_storebytes() + swashm_execbytes(&xc, &sc);
    iz in = swashm_instancebytes(p->module, &sc);
    if (in < 0) {
        return -1;
    }
    n += in + (iz)PLUG_HEADROOM;
    for (iz i = 0; i < p->nimports; i++) {
        swashm_Port port = swashm_importinfo(p->module, i);
        n += swashm_externbytes(&port.type, &sc);
    }
    n += p->typed ? in : 0;  // all its swashm_importtype calls, as one
    return n;  // the GC heap apart, in its own reservation (plugcage)
}

// Its build came, went or got ready, which a window debugging shows.
static void plugnews(Plugin *p)
{
    if (p->dbg) {
        p->dbg->loads++;
        p->dbg->serial++;
    }
}

static void plugfail(Plugin *p, Str problem)
{
    p->state   = PLUGIN_FAILED;
    p->problem = clone(&p->perm, problem);
    pluglog(p, PLOG_HOST, problem);
    plugnews(p);
}

// Release the module, and its instance with it.
static void plugdrop(Plugin *p);

// Loaded for debugging: where it may stop, and its breakpoints' sources
// to be read.
static LineInfo *pluglines(Plugin *p, Arena scratch);
static void plugplaces(Plugin *p, Arena scratch);
static void plugvars(Plugin *p);
static void plugfollow(Plugin *p, Arena scratch);

// The manifest's tool_calls: the tools judged, or every one without;
// its records: the kinds of record it takes, or the durable ones
// without; and the kinds of its searches, and its tools' and skills'
// names.
static void plugmanifestin(Plugin *p, Arena *perm, Arena scratch, Str text);

static void plugmanifest(Plugin *p, Arena scratch)
{
    p->alltools  = 1;
    p->tools     = {};
    p->kinds     = {};
    p->toolnames = {};
    p->skillnames = {};
    p->recmask   = {};
    for (i32 k = 1; k < EV_COUNT; k++) {
        if (evinfo[k].durable) recadd(&p->recmask, k);
    }
    iz n = swashm_customcount(p->module);
    for (iz i = 0; i < n; i++) {
        swashm_Custom c = swashm_customat(p->module, i);
        if (plugstr(c.name) == "prospero") {
            plugmanifestin(p, &p->modperm, scratch, plugstr(c.data));
        }
    }
}

// What one manifest's text says, as plugmanifest reads it, into perm.
static void plugmanifestin(Plugin *p, Arena *perm, Arena scratch, Str text)
{
    {
        Arena   a = scratch;
        JsonDoc d = jsonparse(&a, text);
        if (!d.ok) {
            pluglogf(p, PLOG_HOST, "its manifest isn't JSON, so it's ignored: ", d.err);
            return;
        }
        Json *tc = jsonget(d.root, "tool_calls");
        if (tc->type == JSON_ARRAY) {
            p->alltools = 0;
            p->tools    = {};
            for (Json *t = tc->child; t; t = t->next) {
                if (jsonstr(t).len) {
                    p->tools = push(perm, p->tools, clone(perm, jsonstr(t)));
                }
            }
        }
        Json *rs = jsonget(d.root, "records");
        if (rs->type == JSON_ARRAY) {
            p->recmask = {};
            for (Json *r = rs->child; r; r = r->next) {
                Str name = jsonstr(r);
                i32 k    = 1;
                for (; k<EV_COUNT && evinfo[k].name!=name; k++) {}
                if (k < EV_COUNT) {
                    recadd(&p->recmask, k);
                } else {
                    pluglogf(p, PLOG_HOST, "its manifest names a record Prospero doesn't "
                                           "have, which it won't get: ", name);
                }
            }
        }
        Json *ss = jsonget(d.root, "searches");
        for (Json *k = ss->type==JSON_ARRAY ? ss->child : 0; k; k = k->next) {
            Str kind = jsonstr(jsonget(k, "kind"));
            if (kind.len) {
                p->kinds = push(perm, p->kinds, clone(perm, kind));
            }
        }
        Json *ts = jsonget(d.root, "tools");
        for (Json *k = ts->type==JSON_ARRAY ? ts->child : 0; k; k = k->next) {
            Str name = jsonstr(jsonget(k, "name"));
            if (name.len) {
                p->toolnames = push(perm, p->toolnames, clone(perm, name));
            }
        }
        Json *sk = jsonget(d.root, "skills");
        for (Json *k = sk->type==JSON_ARRAY ? sk->child : 0; k; k = k->next) {
            Str name = jsonstr(jsonget(k, "name"));
            if (name.len) {
                p->skillnames = push(perm, p->skillnames, clone(perm, name));
            }
        }
    }
}

// Load the configured module, and check it. Returns 0, with the
// plugin failed and its problem said, if it can't be used. Its instance
// is made at its first step.
static b32 plugload(Plugin *p, Arena scratch)
{
    plugdrop(p);
    p->problem = {};
    p->loads++;
    pluglogf(p, PLOG_HOST, "loading ", p->conf.path);

    p->file = os_stat(p->os, scratch, p->conf.path);
    Read rd = os_read(p->os, &scratch, p->conf.path, PLUG_WASMMAX);
    if (rd.err) {
        Str why = rd.err==READ_NOTFOUND ? Str("its module is missing: ")
                : rd.err==READ_TOOBIG   ? Str("its module is too big (16 MB at most): ")
                : Str("its module can't be read: ");
        plugfail(p, concat(&scratch, why, p->conf.path));
        return 0;
    } else if (cfgcomponent(rd.data).len) {
        plugfail(p, cfgcomponent(rd.data));
        return 0;
    } else if (p->conf.sha.len && !(cfgsha256(&scratch, rd.data) == p->conf.sha)) {
        plugfail(p, concat(&scratch, "its module isn't the one offered: ", p->conf.path));
        return 0;
    }

    // Loading takes at most PERM_PER_BYTE a byte, less for custom
    // sections, as debug info is, and its scratch at most SCRATCH_PER_BYTE
    // a byte of the largest function, or a little more where its stack is
    // very deep, both committed: the scratch goes after, and what is left
    // of the rest
    b32      debug = p->conf.debug;
    LineCode code  = linewalk(rd.data);
    iz rate = debug ? SWASHM_LOAD_PERM_PER_BYTE_DEBUG : SWASHM_LOAD_PERM_PER_BYTE;
    iz each = debug ? SWASHM_LOAD_SCRATCH_PER_BYTE_DEBUG : SWASHM_LOAD_SCRATCH_PER_BYTE;
    iz rest = code.ok ? code.custom : 0;
    iz most = code.ok ? code.largest : rd.data.len;
    iz perm = (rd.data.len - rest)*rate + rest*SWASHM_LOAD_PERM_PER_CUSTOM_BYTE +
              SWASHM_LOAD_PERM_FIXED + (64<<10) + code.count*(iz)sizeof(LineFunc);
    iz work = most*each + SWASHM_LOAD_SCRATCH_FIXED + (256<<10);
    Region *r = os_reserve(p->os, perm + 4096);
    Region *w = os_reserve(p->os, work + 4096);
    if (!r || !w || !os_commit(r, perm) || !os_commit(w, work)) {
        if (r) os_release(p->os, r);
        if (w) os_release(p->os, w);
        plugfail(p, "there isn't the memory to load its module");
        return 0;
    }
    swashm_Arena      pa = {r->base, r->base + perm};
    swashm_Arena      wa = {w->base, w->base + work};
    swashm_LoadConfig lc = {0, SWASHM_LOAD_NAMES | SWASHM_LOAD_CUSTOM};
    lc.flags |= debug ? SWASHM_LOAD_DEBUG : 0;
    swashm_Load       ld = swashm_load(&pa, wa, {rd.data.data, rd.data.len}, &lc);
    os_release(p->os, w);
    if (!ld.module) {
        os_release(p->os, r);
        Buf b(&scratch, 256);
        print(&b, "its module isn't valid WebAssembly: ");
        print(&b, plugstr(ld.message));
        print(&b, ", at byte ");
        print(&b, (i64)ld.offset);
        plugfail(p, finish(&b));
        return 0;
    }
    p->modregion = r;
    p->module    = ld.module;
    p->modperm   = {(byte *)pa.beg, (byte *)pa.end};
    p->code      = code;
    p->funcs     = linefuncs(&p->modperm, rd.data, code);

    // Each import one of the ABI's or WASI's, provided and of its type
    p->nimports = swashm_importcount(p->module);
    p->abi      = alloc<PlugAbi *>(&p->modperm, p->nimports + 1);
    Buf syscalls(&scratch, 256);  // Emscripten's, by name, for the log
    b32 syscut = 0;               // more than fit in its line
    for (iz i = 0; i < p->nimports; i++) {
        swashm_Port port = swashm_importinfo(p->module, i);
        Str      mod  = plugstr(port.module);
        Str      name = plugstr(port.name);
        Str      what = concat(&scratch, concat(&scratch, mod, "."), name);
        PlugAbi *a    = plugimport(mod, name);
        if (!a && (a = plugsyscall(&p->modperm, port, mod, name))) {
            if (!syscut && syscalls.len+name.len<PLUG_LINEMAX/2) {
                print(&syscalls, syscalls.len ? Str(", ") : Str{});
                print(&syscalls, name);
            } else if (!syscut) {
                print(&syscalls, syscalls.len ? Str(", ...") : Str("..."));
                syscut = 1;
            }
        }
        if (!a) {
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what),
                               plugunknown(port, mod, name)));
            plugdrop(p);
            return 0;
        } else if (port.type.kind!=SWASHM_EXTERN_FUNC ||
                !plugsig(p->module, port.type.sig, a->params, a->nparams, a->result)) {
            b32 refs = port.type.kind==SWASHM_EXTERN_FUNC && plugconcrete(port.type.sig);
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what),
                               plugwrongtype(mod, plugmem64(p->module), refs)));
            plugdrop(p);
            return 0;
        } else if (!a->fn) {
            plugfail(p, concat(&scratch, concat(&scratch, "it imports ", what),
                               ", which this version of Prospero doesn't provide yet"));
            plugdrop(p);
            return 0;
        }
        p->typed |= !plugplain(p->module, port);
        p->abi[i] = a;
        p->useswasi     |= mod == "wasi_snapshot_preview1";
        p->usesfiles    |= startswith(name, "fs_") || name=="path_open";
        p->usessleep    |= name == "sleep";
        p->usesnet      |= name == "http_open";
        p->usesconns    |= startswith(name, "net_");
        p->usesagentfs  |= startswith(name, "agent_fs_");
        p->usesagentweb |= name == "agent_http_open";
        p->usesnotify   |= name == "notify";
        p->usesjobs     |= name == "job_read";
        p->usescompact  |= name == "compact";
        p->usesdisplay  |= name == "display";
    }

    if (syscalls.len) {
        pluglogf(p, PLOG_HOST, "Emscripten's syscalls fail with ENOSYS here: ",
                 finish(&syscalls));
    }

    // Its handlers of the right types
    i32 codecs   = 0;  // of the search's two
    i32 handlers = 0;  // prospero_*
    for (i32 j = 0; j < countof(plugexports); j++) {
        PlugExport *x  = &plugexports[j];
        iz          at = swashm_exportindex(p->module, {x->name.data, x->name.len});
        if (at < 0) {
            continue;
        }
        handlers += startswith(x->name, "prospero_");
        swashm_Port port = swashm_exportinfo(p->module, at);
        if (port.type.kind!=SWASHM_EXTERN_FUNC ||
                !plugsig(p->module, port.type.sig, x->params, x->nparams, x->result)) {
            plugfail(p, concat(&scratch, concat(&scratch, "it exports ", x->name),
                               " with the wrong type"));
            plugdrop(p);
            return 0;
        } else if (!x->called) {
            pluglogf(p, PLOG_HOST, "it exports ", x->name,
                     ", which this version of Prospero doesn't call yet");
        }
        p->hasjudge  |= x->name == "prospero_on_tool_call";
        p->hasrecord |= x->name == "prospero_on_record";
        p->hastool   |= x->name == "prospero_tool";
        p->hasskill  |= x->name == "prospero_skill";
        p->hasservice |= x->name == "prospero_service";
        codecs += x->name=="prospero_search_encode" || x->name=="prospero_search_decode";
    }
    p->hassearch = codecs == 2;
    Str start = "_start";
    Str init  = "_initialize";
    if (swashm_exportindex(p->module, {start.data, start.len}) >= 0 &&
            swashm_exportindex(p->module, {init.data, init.len}) < 0) {
        pluglog(p, PLOG_HOST, "it exports _start and no _initialize: a WASI command, "
                              "whose runtime and constructors don't start here; build "
                              "a reactor (C: -mexec-model=reactor, Go: -buildmode=c-shared, "
                              "Rust: --crate-type cdylib)");
    }
    if (!handlers) {
        pluglog(p, PLOG_HOST, "it exports none of Prospero's handlers, such as "
                              "prospero_init, so it does nothing");
    }
    if (codecs == 1) {
        pluglog(p, PLOG_HOST, "it exports only one of prospero_search_encode and "
                              "prospero_search_decode, so its searches don't work");
    }

    plugmanifest(p, scratch);
    p->recmask = p->hasrecord ? p->recmask : RecMask{};
    p->storebytes = plugsize(p);
    if (p->storebytes < 0) {
        plugfail(p, "its memory or tables start larger than its limits allow "
                    "([plugin] memory)");
        plugdrop(p);
        return 0;
    }
    if (!p->hasjudge) {
        pluglog(p, PLOG_HOST, "it exports no prospero_on_tool_call, so it judges no calls");
    }
    regiondecommit(r, p->modperm.beg - r->base);
    p->modperm = {};
    p->state = PLUGIN_ON;
    p->eager = 1;
    if (debug) {
        pluglines(p, scratch);
        plugvars(p);
        plugplaces(p, scratch);
        plugfollow(p, scratch);
    }
    plugnews(p);
    return 1;
}

// Whether its manifest and exports take a tool's calls.
static b32 plugtakes(Plugin *p, Str tool)
{
    if (!p->hasjudge) {
        return 0;
    } else if (p->alltools) {
        return 1;
    }
    for (iz i = 0; i < p->tools.len; i++) {
        if (p->tools[i] == tool) {
            return 1;
        }
    }
    return 0;
}

// Whether it judges a tool's calls now: loaded, as it takes them, or
// delivered and fetched, as its offer says it will.
static b32 plugwants(Plugin *p, Str tool)
{
    return (p->state==PLUGIN_ON || p->state==PLUGIN_FETCHING) && plugtakes(p, tool);
}

// Whether a tool's calls are its to judge, working or not: one that
// failed judges those it would (ASK), and every call if its module never
// loaded, as nobody knows which it would. One turned off judges none.
static b32 plugjudges(Plugin *p, Str tool)
{
    switch (p->state) {
    case PLUGIN_ON:       return plugtakes(p, tool);
    case PLUGIN_FETCHING: return plugtakes(p, tool);
    case PLUGIN_FAILED:   return p->module ? plugtakes(p, tool) : 1;
    }
    return 0;
}

// A delivered plugin whose module is being fetched: its calls wait, as
// its offer says which it takes, until it loads (plugfetched) or their
// deadlines pass. Its log says from where.
static void plugfetching(Plugin *p, Arena scratch)
{
    plugdrop(p);
    p->state    = PLUGIN_FETCHING;
    p->problem  = {};
    p->alltools = 1;
    p->recmask  = {};
    for (i32 k = 1; k < EV_COUNT; k++) {
        if (evinfo[k].durable) recadd(&p->recmask, k);
    }
    if (p->conf.manifest.data) {
        plugmanifestin(p, &p->perm, scratch, p->conf.manifest);
    }
    p->hasjudge  = p->conf.judge;
    p->hasrecord = p->conf.observe;
    p->hastool   = p->toolnames.len > 0;  // as offered, until it loads
    p->hasskill  = p->skillnames.len > 0;
    p->recmask   = p->hasrecord ? p->recmask : RecMask{};
    pluglogf(p, PLOG_HOST, "fetching its module from ", p->conf.from);
}


// Instances

// Linear memory for Swashm (swashm_Alloc): each memory a reservation of
// its own, committed as it grows, never moved.
static void *plugalloc(void *ctx, void *ptr, swashm_Size old, swashm_Size size,
                       swashm_Size max)
{
    PlugInst *in = (PlugInst *)ctx;
    if (!ptr) {
        if (in->nmems == PLUG_MEMS) {
            return 0;
        }
        Region *r = os_reserve(in->os, max + 4096);
        if (!r || !os_commit(r, size)) {
            if (r) os_release(in->os, r);
            in->noroom = max;
            return 0;
        }
        in->mems[in->nmems++] = r;
        return r->base;
    }
    i32 i = 0;
    for (; i<in->nmems && in->mems[i]->base!=ptr; i++) {}
    if (i == in->nmems) {
        return 0;
    } else if (!size) {
        os_release(in->os, in->mems[i]);
        in->mems[i] = in->mems[--in->nmems];
        return 0;
    }
    (void)old;
    return os_commit(in->mems[i], size) ? ptr : 0;
}

// The GC heap's cage for Swashm (swashm_Config.gcalloc): a reservation
// of its own, the block at its end, committed from there down as the
// cage grows. Reserved as a module that defines struct or array types
// instantiates, and never for one without.
static void *plugcage(void *ctx, void *ptr, swashm_Size old, swashm_Size size,
                      swashm_Size max)
{
    PlugInst *in = (PlugInst *)ctx;
    (void)old;
    if (!ptr) {
        Region *r = in->cage ? 0 : os_reserve(in->os, max + 4096);
        if (!r) {
            in->noroom = max;
            return 0;
        }
        byte *block = r->base + r->cap - max;
        if (!os_committop(r, size)) {
            os_release(in->os, r);
            in->noroom = max;
            return 0;
        }
        in->cage = r;
        return block;
    } else if (!in->cage) {
        return 0;
    } else if (!size) {
        os_release(in->os, in->cage);
        in->cage = 0;
        return 0;
    }
    return os_committop(in->cage, size) ? ptr : 0;
}

static swashm_Config plugconfig(Plugin *p, PlugInst *in)
{
    swashm_Config c = {};
    i64 pages = p->conf.memory >> 16;
    i64 heap  = p->conf.memory>0 ? p->conf.memory : 1<<16;
    heap = sizeof(void *)==4 && heap>(1<<30) ? 1<<30 : heap;
    c.mempages   = (unsigned long long)(pages>0 ? pages : 1);
    c.alloc      = plugalloc;
    c.allocctx   = in;
    c.gcmax      = (unsigned long long)heap;  // as one memory may grow
    c.gcalloc    = plugcage;
    c.gcallocctx = in;
    return c;
}

static void plugwaitgiveup(PlugSlot *s);
static void plugunhalt(Plugin *p, i64 now);

// The instance let go, and the call in it with its wait, and the work
// region with it.
static void plugdiscard(PlugSlot *s)
{
    Plugin *p = s->p;
    plugstdioflush(s);
    plugwaitgiveup(s);
    plughttpend(s);
    plugconnsend(s);  // its connections end with it, and not before
    plugfilesend(s);  // as its files do
    s->wait     = {};
    s->paused   = 0;
    s->deadline = 0;
    s->cancel   = 0;
    s->late     = 0;
    if (p->halt.slot == s) {
        plugunhalt(p, os_ticks(p->os));
    }
    s->step     = {};
    s->once     = {};
    s->starting = 0;
    s->ended    = 0;
    s->toend    = 0;
    s->stepsites[0] = s->stepsites[1] = 0;
    PlugInst *in = s->inst;
    if (in) {
        if (in->store) {
            swashm_release(in->store);  // its memories, through plugalloc
        }
        for (i32 i = 0; i < in->nmems; i++) {
            os_release(in->os, in->mems[i]);  // should it not have
        }
        if (in->cage) {
            os_release(in->os, in->cage);
        }
        os_release(p->os, in->region);  // the PlugInst with it
        s->inst  = 0;
        s->ready = 0;
        s->phase = PH_NONE;
    }
    if (s->workregion) {
        os_release(p->os, s->workregion);
        s->workregion = 0;
        s->work     = {};
        s->input    = s->body = {};
        s->rbody    = 0;
        s->rbodylen = s->rbodycap = 0;
    }
}

static void plugdrop(Plugin *p)
{
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        plugdiscard(&p->slots[i]);
    }
    if (p->modregion) {
        os_release(p->os, p->modregion);
    }
    if (p->lineregion) {
        os_release(p->os, p->lineregion);
    }
    if (p->placeregion) {
        os_release(p->os, p->placeregion);
    }
    if (p->varregion) {
        os_release(p->os, p->varregion);
    }
    p->placeregion = 0;
    p->places     = {};
    p->varregion  = 0;
    p->vars       = {};
    p->npoints    = 0;
    p->pointsat   = 0;
    p->modregion  = 0;
    p->modperm    = {};
    p->code       = {};
    p->funcs      = {};
    p->lineregion = 0;
    p->src        = {};
    p->srcread    = 0;
    p->srcsaid    = {};
    p->mapped     = 0;
    p->mapurl     = {};
    p->mapfile    = {};
    p->srcown     = 0;
    p->module     = 0;
    p->abi        = 0;
    p->nimports   = 0;
    p->tools      = {};
    p->alltools   = 0;
    p->kinds      = {};
    p->toolnames  = {};
    p->skillnames = {};
    p->hasjudge   = 0;
    p->hasrecord  = 0;
    p->hassearch  = 0;
    p->hastool    = 0;
    p->hasskill   = 0;
    p->hasservice = 0;
    p->begun      = 0;
    p->svelse     = 0;
    p->svsaid     = 0;
    p->svlockat   = 0;
    p->svdue      = 0;
    p->svbegan    = 0;
    p->svfails    = 0;
    p->svwhylen   = 0;
    p->recmask    = {};
    p->usesfiles  = 0;
    p->usessleep  = 0;
    p->usesnet    = 0;
    p->usesconns  = 0;
    p->usesagentfs  = 0;
    p->usesagentweb = 0;
    p->usesnotify = 0;
    p->usesjobs   = 0;
    p->usescompact  = 0;
    p->usesdisplay  = 0;
    p->useswasi   = 0;
    p->typed      = 0;
    p->storebytes = 0;
}

// A new instance's store, exec and imports. Returns 0, with why, if
// the memory can't be had.
static Str plugnewinst(PlugSlot *s)
{
    Plugin *p    = s->p;
    iz      size = (iz)sizeof(PlugInst) + 64 + p->storebytes;
    Region *r    = os_reserve(p->os, size + 4096);
    if (!r || !os_commit(r, size)) {
        if (r) os_release(p->os, r);
        return "there isn't the memory for an instance";
    }
    PlugInst *in = (PlugInst *)r->base;
    *in = {};
    in->os     = p->os;
    in->region = r;
    s->inst    = in;

    byte         *beg = r->base + ((sizeof(PlugInst) + 63) & ~(uz)63);
    swashm_Arena  sa  = {beg, r->base + size};
    swashm_Config sc  = plugconfig(p, in);
    swashm_ExecConfig xc = {PLUG_STACK, PLUG_FRAMES, 0};
    in->store = swashm_newstore(&sa, &sc);
    in->exec  = in->store ? swashm_newexec(in->store, &xc) : 0;
    if (!in->exec) {
        plugdiscard(s);
        return "its instance's region is too small (a bug)";
    }
    return {};
}

// Fuel in millions ("10 M", "0.25 M"), as [plugin] fuel is set.
static void printmfuel(Buf *b, i64 fuel)
{
    i64 frac = fuel%1000000 / 1000;  // thousandths of a million
    print(b, fuel/1000000);
    if (frac) {
        putbyte(b, '.');
        for (i64 d = 100; frac; d /= 10) {
            putbyte(b, (u8)('0' + frac/d));
            frac %= d;
        }
    } else if (fuel && fuel<1000) {
        print(b, ".001");  // less, but not nothing
    }
    print(b, " M");
}

// A time in os_ticks as milliseconds: "25 ms", "0.4 ms", "1234 ms".
static void printms(Buf *b, i64 ticks)
{
    i64 tenths = (ticks + 50) / 100;
    print(b, tenths/10);
    if (tenths < 100) {
        putbyte(b, '.');
        putbyte(b, (u8)('0' + tenths%10));
    }
    print(b, " ms");
}

// Begin or go on with a call in the instance, on fuel of a slice at a
// time. Returns 1 if it finished (p->result set), 0 if it stopped to go
// on at the next step, and -1 if it failed, with why.
struct PlugRun {
    i32 status;
    Str why;
};

// The file of a module's source map: the one beside it that it names by
// a URL, whatever folder the URL has, else the one with the module's own
// name and ".map".
struct PlugMap {
    Str  path;  // null if there is none
    Stat file;
};

static PlugMap plugmap(Os *os, Arena *a, Str module, Str url)
{
    PlugMap r       = {};
    Str     names[] = {linemapname(url), concat(a, basename(module), ".map")};
    for (iz i = 0; i<countof(names) && !r.path.len; i++) {
        Str path = join(a, parentdir(module), names[i]);
        if (names[i].len && !devicepath(path, HOST_WINDOWS)) {
            Stat st = os_stat(os, *a, path);
            r.path = st.type==STAT_FILE ? path : Str{};
            r.file = st.type==STAT_FILE ? st : Stat{};
        }
    }
    return r;
}

static b32 samefile(Stat a, Stat b)  // as it was, by its stamp
{
    return a.type==b.type && a.size==b.size && a.mtime==b.mtime;
}

// Where its code is, and its debug info's sections.
static LineInput plugsections(Plugin *p)
{
    LineInput in = {};
    in.code    = p->code.off;
    in.codelen = p->code.len;
    in.funcs   = p->funcs;
    in.mapdir  = parentdir(p->conf.path);
    iz n = swashm_customcount(p->module);
    for (iz i = 0; i < n; i++) {
        swashm_Custom c = swashm_customat(p->module, i);
        linesection(&in, plugstr(c.name), plugstr(c.data));
    }
    return in;
}

// The source lines of its code, or why there are none (LineInfo.err), by
// its debug sections, else by a source map. Reading them takes more
// memory than a step has, so it has regions of its own.
static LineInfo *pluglines(Plugin *p, Arena scratch)
{
    if (p->srcread) {
        return &p->src;
    }
    p->srcread = 1;

    LineInput in   = plugsections(p);
    PlugMap   map  = {};
    b32       data = !in.line.len && startswith(in.url, "data:");
    if (data) {
        map.file.size = in.url.len;
    } else if (!in.line.len) {
        map = plugmap(p->os, &scratch, p->conf.path, in.url);
        p->mapped  = 1;
        p->mapurl  = in.url;
        p->mapfile = map.file;
        if (!map.path.len) {
            p->srcread = 0;  // one put there later is found at the next failure
            p->src     = lineinfo(0, {}, &in);
            p->src.err = in.url.len ? Str("its source map isn't beside it") : p->src.err;
            return &p->src;
        }
        if (!samefile(os_stat(p->os, scratch, p->conf.path), p->file)) {
            p->src.err = "its module's file has changed since it was loaded, "
                         "and so may have its source map";
            return &p->src;
        }
    }
    if (map.file.size > LINE_MAPMAX) {
        p->src.err = "its source map is too large";
        return &p->src;
    }

    LineSize need = linesize(in.line.len, (iz)map.file.size);
    Region  *r    = os_reserve(p->os, need.perm);
    Region  *w    = os_reserve(p->os, need.scratch);
    if (!r || !w) {
        p->src.err = "there isn't the memory for its line info";
    } else {
        Arena perm = newarena(r);
        Arena work = newarena(w);
        if (data) {
            in.map = linemapdata(&work, in.url);
        } else if (map.path.len) {
            in.map = os_read(p->os, &work, map.path, (iz)map.file.size).data;
        }
        p->src = lineinfo(&perm, work, &in);
        if (!in.line.len && !in.map.len) {
            p->src.err = "its source map can't be read";
        }
    }
    if (w) {
        os_release(p->os, w);
    }
    if (r && p->src.err.len) {
        os_release(p->os, r);
        r = 0;
    }
    p->lineregion = r;
    for (iz i = 0; i<p->src.rows.len && !p->srcown; i++) {
        p->srcown = dbgown(&p->src, &p->src.rows[i]);
    }
    return &p->src;
}

// The frames of the call that failed, if its own code did, each with its
// line, where known, and why there are none, once for each reason.
static void plugtrace(PlugSlot *s, Arena scratch)
{
    Plugin      *p = s->p;
    swashm_Frame f[16];
    iz           n = swashm_backtrace(s->inst->exec, f, countof(f));
    if (!n) {
        return;
    }
    LineInfo *src = pluglines(p, scratch);
    for (iz i = 0; i<n && i<countof(f); i++) {
        Str name = mbtname(&scratch, plugstr(f[i].name));
        Str head = utf8head(name, PLUG_LINEMAX/2);  // leave room for the rest
        Buf b(&scratch, 256);
        print(&b, "  at ");
        print(&b, name.len ? head
                  : f[i].funcidx<0 ? Str("(a host function)") : Str("(unnamed)"));
        print(&b, head.len<name.len ? Str("...") : Str(""));
        LineRow *row = f[i].offset<0 ? 0 : linerowat(src, f[i].offset);
        if (row && row->line && row->file>=0) {
            print(&b, ", ");
            print(&b, basename(src->files[row->file].path));
            putbyte(&b, ':');
            print(&b, (i64)row->line);
        } else if (!src->err.len && f[i].offset>=0) {
            print(&b, ", no line");
        }
        if (f[i].funcidx >= 0) {
            print(&b, " (function ");
            print(&b, (i64)f[i].funcidx);
            if (f[i].offset >= 0) {
                u64 off = (u64)f[i].offset;
                print(&b, ", byte 0x");
                printhex(&b, off, hexdigits(off));
            }
            putbyte(&b, ')');
        }
        pluglog(p, PLOG_HOST, finish(&b));
    }
    if (n > countof(f)) {
        Buf b(&scratch, 64);
        print(&b, "  and ");
        print(&b, (i64)(n - countof(f)));
        print(&b, " more");
        pluglog(p, PLOG_HOST, finish(&b));
    }
    if (src->err.len && src->err!=p->srcsaid) {
        p->srcsaid = src->err;
        pluglogf(p, PLOG_HOST, "  no source lines: ", src->err);
    }
}


// Debugging
//
// A module loaded for debugging has a site at each of its instructions,
// where a call of its may stop. An instance has its sites marked where
// its own statements begin, for steps, and at its breakpoints
// (plugmark), and its exec calls plughook as it comes to one. Where that
// stops it, the call suspends as at an import that waits, and p->halt
// has the stop until it goes on (pluggo).

// Whether its calls are debugged now: they stop, and have no limits.
static b32 plugdebugged(Plugin *p)
{
    return p->conf.debug && p->dbg && p->dbg->on;
}

// The stop that holds p, or null: its own or, as it may stop too, that of
// the build to replace it, or of the one it is to replace.
static PlugHalt *plugheld(Plugin *p)
{
    Plugin *by = p->halt.slot ? p
               : p->conf.debug && p->succ && p->succ->halt.slot ? p->succ
               : p->conf.debug && p->logto && p->logto->halt.slot ? p->logto : 0;
    return by ? &by->halt : 0;
}

// Whether it waits, to begin, for its breakpoints' sources (plugfollow).
static b32 plugreading(Plugin *p)
{
    return plugdebugged(p) && p->dbg->reads>0;
}

// Whether a tool call waiting may begin: debugged, one at a time, so that
// no other runs amid a step; and none once a build that is to replace it
// is ready, if either is for debugging, as that one waits for them all.
static b32 plugmaygive(Plugin *p)
{
    Plugin *s = p->succ;
    if (s && (s->conf.debug || p->conf.debug) && s->state==PLUGIN_ON && s->slots[0].ready) {
        return 0;
    }
    b32 r = 1;
    for (i32 i = 1; i<PLUG_SERVICE && plugdebugged(p); i++) {
        r &= !p->slots[i].job && p->slots[i].phase==PH_NONE;
    }
    return r;
}

// Where its lines begin, by its lines and calls (plugvars).
static void plugplaces(Plugin *p, Arena scratch)
{
    LineInfo *src = pluglines(p, scratch);
    if (p->dbg) {
        p->dbg->map = p->mapfile;
    }
    if (src->err.len) {
        return;
    }
    DwInfo *d    = &p->vars;
    iz      most = dbgmost(src, d, dbgbytes(p->module));
    DbgSize need = dbgsize(most, src, d);
    Region *r    = os_reserve(p->os, need.perm);
    Region *w    = os_reserve(p->os, need.scratch);
    if (r && w) {
        Arena perm = newarena(r);
        p->places = dbgplaces(&perm, newarena(w), src, d, p->module, most);
        p->scopes = dbgscopes(&perm, newarena(w), src, d, p->places);
    }
    if (w) {
        os_release(p->os, w);
    }
    p->placeregion = r;
}

// Its functions, with the calls put inline in them, and variables.
static void plugvars(Plugin *p)
{
    LineInput in   = plugsections(p);
    DwSize    need = dwsize(&in);
    Region   *r    = os_reserve(p->os, need.perm);
    Region   *w    = os_reserve(p->os, need.scratch);
    p->vars.err = "there isn't the memory for its debug info";
    if (r && w) {
        Arena perm = newarena(r);
        p->vars = dwindex(&perm, newarena(w), &in, &p->src);
    }
    if (w) {
        os_release(p->os, w);
    }
    p->varregion = r;
}

// Look for the lines of a plugin's breakpoints, which an edit may have
// moved. Of one delivered, the files are on the computer that did so,
// whose window looks for them.
static void plugfollow(Plugin *p, Arena scratch)
{
    PlugDebug *d = p->dbg;
    for (iz i = 0; d && p->fs && !p->conf.sha.len && i<d->breaks.len; i++) {
        Str file = d->breaks[i].file;
        b32 seen = !file.len;
        for (iz k = 0; k<i && !seen; k++) {
            seen = d->breaks[k].file == file;
        }
        FsPut put = seen ? FsPut{} : plugfsput(p->fs, PF_SOURCE, file, {}, {}, DBG_SOURCE);
        if (!put.own) {
            continue;
        }
        ((PlugFsJob *)put.ctx)->dbg = d;
        d->reads++;
        d->readby = os_ticks(p->os) + DBG_WAIT;
        Str why = {};
        if (!fsput(p->fs->pool, &put, &why, scratch)) {
            d->reads--;
            plugfsfree(p->fs, (Region *)put.own);
        }
    }
}

// Mark the sites where a step may stop or learn that its frame is gone
// that are no places, or unmark them.
//
// So are the places of the function it is in, but for a step into those
// of the calls inlined there that it is to go over: a hook at each would
// slow them down.
static void plugstepmark(PlugSlot *s, b32 on)
{
    Plugin          *p    = s->p;
    DwInfo          *d    = &p->vars;
    swashm_Instance *inst = s->inst->inst;
    for (i32 i = 0; i<countof(s->stepsites) && inst; i++) {
        i64 at = s->stepsites[i];
        if (at) {
            i32 had = dbgplaceat(p->places, at) ? swashm_debugmark(inst, (iz)at, -1) : 0;
            i32 to  = on ? had | SWASHM_MARK_STMT | MARK_STEP : had & ~MARK_STEP;
            swashm_debugmark(inst, (iz)at, to);
        }
    }
    iz        f   = s->stepsites[0] && inst ? linefunc(&p->src, (iz)s->stepsites[0]) : -1;
    DbgPlace *l   = f<0 ? 0 : dbgplacefrom(p->places, p->src.funcs[f].beg);
    DbgPlace *end = p->places.data + p->places.len;
    for (; l && l<end && l->at<p->src.funcs[f].end;) {
        u32 at   = l->at;
        b32 some = 0;
        for (; l<end && l->at==at; l++) {
            b32 in = dwwithin(d, l->call, s->step.in.call);
            some |= !in || (l->call==s->step.in.call && !s->stepleft);
        }
        i32 had = swashm_debugmark(inst, at, -1);
        i32 to  = on && some ? had | MARK_STEP : had & ~MARK_STEP;
        if (to!=had && at!=s->stepsites[0] && at!=s->stepsites[1]) {
            swashm_debugmark(inst, at, to);
        }
    }
}

// Have the step under way go on (SWASHM_STEP_*) from the site at hand.
static void plugstepgo(PlugSlot *s, i32 how)
{
    b32 few = s->step.how && s->step.how!=SWASHM_STEP_INTO;
    if (few && !s->stepleft && s->step.up.depth && s->step.how==SWASHM_STEP_OUT &&
            s->step.in.at==I64MAX && !s->step.in.was) {
        s->stepleft = 1;  // its line is done, so the rest of the call is nothing to it
        plugstepmark(s, 1);
    }
    s->stephow = how;
    swashm_debugstep(s->inst->exec, how, few ? (i32)MARK_STEP : (i32)SWASHM_MARK_STMT);
}

// Which breakpoints a place is of: MARK_POINT for one of the user's,
// MARK_ONCE for the line that the slot's call is to run to.
static i32 plugbreaks(PlugSlot *s, DbgPlace *l)
{
    Plugin *p = s->p;
    i32     r = 0;
    for (i32 k = 0; k<p->npoints && l->flags&PLACE_BREAK; k++) {
        DbgPoint *b = &p->points[k];
        r |= !b->off && b->line==l->line && b->file==l->file ? (i32)MARK_POINT : 0;
    }
    b32 once = l->flags&PLACE_BREAK && s->once.line==l->line && s->once.file==l->file;
    return r | (once ? (i32)MARK_ONCE : 0);
}

// Mark an instance's sites, for its breakpoints, the line its call is to
// run to, and steps.
static void plugmark(PlugSlot *s)
{
    Plugin *p = s->p;
    if (!s->inst || !s->inst->inst) {
        return;
    }
    for (iz i = 0; i < p->places.len;) {
        u32 at = p->places[i].at;
        i32 m  = SWASHM_MARK_STMT;
        for (; i<p->places.len && p->places[i].at==at; i++) {
            m |= plugbreaks(s, &p->places[i]);
        }
        m |= m & (MARK_POINT|MARK_ONCE) ? (i32)SWASHM_MARK_BREAK : 0;
        swashm_debugmark(s->inst->inst, at, m);
    }
    if (s->step.how) {
        plugstepmark(s, 1);
    }
}

// Its breakpoints as they are now, found in this build's lines. One
// already here stays where it is while another build loads to replace
// this one, whose source it follows.
static void plugpoints(Plugin *p)
{
    PlugDebug *d = p->dbg;
    if (!p->conf.debug || !d || p->pointsat==d->changes) {
        return;
    } else if (!p->points) {
        p->points = alloc<DbgPoint>(&p->perm, 2*(iz)DBG_BREAKS);
    }
    DbgPoint *had = p->points + (iz)DBG_BREAKS;
    i32       n   = p->npoints;
    copybytes(had, p->points, n*(iz)sizeof(DbgPoint));
    p->npoints  = 0;
    p->pointsat = d->changes;
    for (iz i = 0; i<d->breaks.len && i<DBG_BREAKS; i++) {
        DbgBreak *b = &d->breaks[i];
        i32       k = p->succ ? 0 : n;
        for (; k<n && had[k].id!=b->id; k++) {}
        DbgPoint r = k<n ? had[k] : DbgPoint{};
        if (k == n) {
            r.id   = b->id;
            r.file = linesource(&p->src, b->source);
            r.line = r.file<0 ? 0 : dbgsettle(p->scopes, p->places, r.file, b->line, b->text);
        }
        r.off = b->off;
        p->points[p->npoints++] = r;
    }
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        plugmark(&p->slots[i]);
    }
}

// A slot's step is over, and so is its run to a line.
static void plugstepend(PlugSlot *s)
{
    if (s->step.how) {
        plugstepmark(s, 0);
        swashm_debugstep(s->inst->exec, SWASHM_STEP_NONE, 0);
        s->step = {};
        s->stepsites[0] = s->stepsites[1] = 0;
        s->stepleft = 0;
    }
    if (s->once.line) {
        s->once = {};
        plugmark(s);
    }
}

// Read the operands of a frame of the stop's, the first ones up to cap:
// how many. That reads the frame's whole function again, in memory of its
// own, so none if it is of too many bytes for what is left of them.
static iz plugoperands(Plugin *p, swashm_Exec *x, iz frame, swashm_Val *r, iz cap, iz *left)
{
    swashm_DebugFrame *f    = &p->halt.frames[frame];
    iz                 size = f->nlocals<0 ? 0 : swashm_debugfunc(p->module, f->frame.funcidx).size;
    if (!size || size>*left || size>DBG_BODY) {
        return 0;
    }
    cap = cap<DBG_STACK ? cap : (iz)DBG_STACK;
    iz need = size * (SWASHM_LOAD_PERM_PER_BYTE_DEBUG + SWASHM_LOAD_SCRATCH_PER_BYTE)
            + SWASHM_LOAD_SCRATCH_FIXED + (256<<10);
    Region *w = os_reserve(p->os, need + (256<<10));
    iz      n = 0;
    if (w) {
        Arena a = newarena(w);
        Arena s = carve(&a, need);
        n = swashm_debugstack(x, frame, r, cap, {s.beg, s.end});
        os_release(p->os, w);
    }
    *left -= size;
    return n<0 ? 0 : n<cap ? n : cap;
}

// Keep what the frames of a call that fails held, up to DBG_VALUES: they
// end with it. Its memory stays as it is.
static void plugkeepvals(Plugin *p, swashm_Exec *x)
{
    PlugHalt *h = &p->halt;
    iz        n = 0;
    for (iz i = 0; i < h->nframes; i++) {
        n += h->frames[i].nlocals<0 ? 0 : h->frames[i].nlocals+(iz)DBG_STACK;
    }
    n = n<DBG_VALUES ? n : (iz)DBG_VALUES;
    iz need = n*(iz)sizeof(swashm_Val) + (2*h->nframes + 1)*(iz)sizeof(iz) + 4096;
    h->valregion = os_reserve(p->os, need);
    if (!h->valregion) {
        return;
    }
    Arena a    = newarena(h->valregion);
    iz    left = DBG_REPLAY;
    h->valsat = alloc<iz>(&a, 2*h->nframes+1);
    h->vals   = alloc<swashm_Val>(&a, n);
    for (iz i = 0; i < h->nframes; i++) {
        iz at  = h->valsat[2*i];
        iz got = swashm_debuglocals(x, i, h->vals+at, n-at);
        at += got<0 || got>n-at ? 0 : got;
        h->valsat[2*i+1] = at;
        h->valsat[2*i+2] = at + plugoperands(p, x, i, h->vals+at, n-at, &left);
    }
}

// A slot's call stops for the user, its frames kept. The steps under way
// are over, those of calls it holds too.
static void plughalt(PlugSlot *s, i32 kind, i32 call = DBG_INNER)
{
    Plugin    *p = s->p;
    PlugDebug *d = p->dbg;
    PlugHalt  *h = &p->halt;
    if (!h->frames) {
        h->frames = alloc<swashm_DebugFrame>(&p->perm, DBG_FRAMES);
    }
    h->slot    = s;
    h->kind    = kind;
    h->number  = ++d->stops;
    h->at      = os_ticks(p->os);
    h->again   = s->halted;
    s->halted  = 1;
    h->depth   = swashm_debugframes(s->inst->exec, h->frames, DBG_FRAMES);
    h->nframes = h->depth<DBG_FRAMES ? h->depth : (iz)DBG_FRAMES;
    i64 at     = h->nframes ? h->frames[0].frame.offset : -1;
    h->call    = call==DBG_INNER ? at<0 ? -1 : dwcallat(&p->vars, (iz)at) : call;
    if (kind == HALT_TRAP) {
        plugkeepvals(p, s->inst->exec);
    }
    d->stopnext = d->entry = 0;
    d->serial++;
    for (Plugin *q = p->logto ? p->logto : p; q; q = q->succ) {
        for (i32 i = 0; i < PLUG_SLOTS; i++) {
            plugstepend(&q->slots[i]);
        }
    }
}

// The stop is over. The time it took is none of the HTTP requests' of
// the calls it held, nor of their waits for connections, but of one paused
// as the user is asked, which all of it is (plugunpause).
static void plugunhalt(Plugin *p, i64 now)
{
    i64 d = now>p->halt.at ? now - p->halt.at : 0;
    p->halt.slot = 0;
    if (p->halt.valregion) {
        os_release(p->os, p->halt.valregion);
        p->halt.valregion = 0;
        p->halt.vals      = 0;
        p->halt.valsat    = 0;
    }
    p->dbg->serial++;
    for (Plugin *q = p->logto ? p->logto : p; q; q = q->succ) {
        for (i32 i = 0; i<PLUG_SLOTS && (q==p || q->conf.debug); i++) {
            PlugSlot *s = &q->slots[i];
            for (i32 k = 0; k<PLUG_HANDLES && !s->paused; k++) {
                PlugHttp *t = &s->http[k];
                t->deadline = t->id && t->deadline ? t->deadline + d : t->deadline;
            }
            s->wait.until += s->wait.kind==PW_NET && s->wait.until ? d : 0;
            s->wait.since += s->wait.kind==PW_NET ? d : 0;
        }
    }
}

// The call that stopped as it trapped has ended, and why, which it ends
// with as it goes on.
static void plugended(PlugSlot *s, Str why)
{
    why = utf8head(why, DBG_WHY);
    copybytes(s->why, why.data, why.len);
    s->whylen = why.len;
    s->ended  = 1;
}

// The nearest frame, from one out, in code of the plugin's own, or -1.
static iz plugownframe(Plugin *p, swashm_DebugFrame *f, iz n, iz i)
{
    for (; i<n && !dbgmine(&p->src, &p->vars, p->places, f[i].frame.offset); i++) {}
    return i<n ? i : -1;
}

// A frame at a depth, amid the line of an offset in it, for one of the
// calls there (dbgamid).
static DbgLine plugamid(Plugin *p, swashm_DebugFrame *f, iz depth, i64 at, i32 call = DBG_INNER)
{
    DbgLine r = dbgamid(&p->src, &p->vars, p->places, (iz)at, call);
    r.depth = depth;
    r.func  = f->frame.funcidx;
    return r;
}

// A step (SWASHM_STEP_*) from a line of the first of these frames, one of
// the plugin's own. Returns how it goes on (dbgmove).
static i32 plugstepin(PlugSlot *s, i32 how, b32 rest, swashm_DebugFrame *f, iz n, DbgLine in)
{
    Plugin *p = s->p;
    iz      c = plugownframe(p, f, n, 1);
    s->step = {};
    s->step.how  = how;
    s->step.rest = rest;
    s->step.in   = in;
    s->step.in.was = dbgturning(&p->src, p->places, in) ? in.at : 0;
    s->step.up   = dbgcaller(&p->src, &p->vars, in);
    s->step.out  = c<0 ? DbgLine{} : plugamid(p, f+c, in.depth-c, f[c].frame.offset);
    s->stepsites[0] = swashm_debugfunc(p->module, in.func).start;
    s->stepsites[1] = c<0 ? 0 : dbgreturned(&p->src, p->module, p->places, s->step.out.at);
    s->stepleft = 0;
    plugstepmark(s, 1);
    return how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : how;
}

// A step that is back in a caller, at a site in one of the calls there,
// goes on in that, from the line of its call. If that caller has called
// another inline since, the step is in the caller still. Returns how, as
// plugstepin.
static i32 plugstepup(PlugSlot *s, i32 how, iz depth, i64 at, i32 call)
{
    Plugin            *p   = s->p;
    swashm_DebugFrame *f   = p->halt.frames;  // no call's, as none is stopped
    iz                 n   = swashm_debugframes(s->inst->exec, f, DBG_FRAMES);
    DbgStep           *t   = &s->step;
    b32                out = depth==t->out.depth && f->frame.funcidx==t->out.func;
    DbgLine            in  = {};
    if (out) {
        b32 back = dwwithin(&p->vars, t->out.call, call);
        in = plugamid(p, f, depth, t->out.at, back ? call : t->out.call);
    } else {
        b32 up = depth == t->up.depth;
        in = plugamid(p, f, depth, up ? t->up.at : at, up ? call : (i32)DBG_INNER);
    }
    plugstepmark(s, 0);
    return plugstepin(s, how, t->rest, f, n<DBG_FRAMES ? n : (iz)DBG_FRAMES, in);
}

// What a step does as it comes back to a caller where no line begins, as
// dbgmove: it stops in the middle of the call's line, or if the call was
// the last of that goes on from it, to the next.
static i32 plugstepback(PlugSlot *s, iz depth, i64 at, i32 call)
{
    Plugin *p   = s->p;
    DbgLine now = dbgamid(&p->src, &p->vars, p->places, (iz)at, s->step.out.call);
    if (now.line && now.line==s->step.out.line && now.file==s->step.out.file) {
        return SWASHM_STEP_NONE;
    }
    i32 how = s->step.how;
    return plugstepup(s, how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : how, depth, at, call);
}

// A frame of a stop's as its source has it: a call of Wasm's, or one that
// the compiler put inline there, in the frame after it.
struct PlugFrame {
    iz  frame;  // in PlugHalt.frames
    i32 call;   // in DwInfo.calls, -1 if it isn't known
    Str name;
    i32 file;   // where it is, in LineInfo.files, or -1,
    i32 line;   // and 0
    b32 own;    // in the plugin's own code
};

// The frames of p's stop, the innermost first, up to DBG_FRAMES.
static Slice<PlugFrame> plugframes(Plugin *p, Arena *a)
{
    Slice<PlugFrame> r = {};
    PlugHalt        *h = &p->halt;
    DwInfo          *d = &p->vars;
    d->work = DW_LOOK;
    for (iz i = 0; i<h->nframes && r.len<DBG_FRAMES; i++) {
        swashm_Frame *f    = &h->frames[i].frame;
        DbgLine       at   = {};
        if (f->offset >= 0) {
            at = dbgline(&p->src, d, p->places, f->offset);
        }
        i32       call = f->offset<0 ? -1 : at.call;
        PlugFrame t    = {};
        t.frame = i;
        t.file  = f->offset<0 ? -1 : at.file;
        t.line  = at.line;
        t.own   = f->offset>=0 && dbgmine(&p->src, d, p->places, f->offset);
        for (; !i && call!=h->call && dwinlined(d, call); call = d->calls[call].up) {
            t.file = d->calls[call].file;  // not yet begun, for the user
            t.line = d->calls[call].line;
        }
        for (; dwinlined(d, call) && r.len<DBG_FRAMES-1;) {
            DwCall *c = &d->calls[call];
            t.call = call;
            t.name = dwname(d, dwcalldie(d, call));
            t.own  = t.file>=0 && p->src.files[t.file].own;
            r = push(a, r, t);
            t.file = c->file;
            t.line = c->line;
            t.own  = t.file>=0 && p->src.files[t.file].own;
            call   = c->up;
        }
        t.call = call;
        t.name = call<0 ? Str{} : dwname(d, dwcalldie(d, call));
        t.name = t.name.len ? t.name : mbtname(a, plugstr(f->name));  // the linker's
        r = push(a, r, t);
    }
    return r;
}

// What a frame's variables are read from (DwView): all but its operands
// at once, which are only read (plugoperands) as one is asked for.
struct PlugView {
    Plugin          *p;
    iz               frame;   // in PlugHalt.frames
    swashm_Instance *inst;
    swashm_Val      *vals;    // its locals
    iz               nvals;
    b32             *set;     // those that hold something yet
    swashm_Val      *stack;   // DBG_STACK
    iz               nstack;  // -1 until then
};

static DwWord plugword(swashm_Val v)
{
    DwWord r = {};
    switch (v.type) {
    case SWASHM_I32:  r.size =  4; r.u = (u32)v.as.i32; break;
    case SWASHM_F32:  r.size =  4; r.u = v.as.f32;      break;
    case SWASHM_I64:  r.size =  8; r.u = (u64)v.as.i64; break;
    case SWASHM_F64:  r.size =  8; r.u = v.as.f64;      break;
    case SWASHM_V128: r.size = 16;
        copybytes(&r.u,  v.as.v128.bytes,   8);
        copybytes(&r.hi, v.as.v128.bytes+8, 8);
    }
    r.ok = r.size != 0;
    return r;
}

static DwWord plugread(void *ctx, i32 kind, u64 i)
{
    PlugView *v = (PlugView *)ctx;
    if (i > 0x7fffffff) {
        return {};
    } else if (kind == DW_GLOBAL) {
        swashm_Global *g = swashm_globalof(v->inst, (i32)i);
        return g ? plugword(swashm_globalget(g)) : DwWord{};
    } else if (kind == DW_LOCAL) {
        DwWord r = (iz)i<v->nvals ? plugword(v->vals[i]) : DwWord{};
        r.ok = r.ok && v->set[i];
        return r;
    }
    if (v->nstack < 0) {
        iz left = DBG_BODY;
        v->nstack = plugoperands(v->p, v->p->halt.slot->inst->exec, v->frame, v->stack,
                                 DBG_STACK, &left);
    }
    return (iz)i<v->nstack ? plugword(v->stack[i]) : DwWord{};
}

// The function that a C function pointer is to: a place in the instance's
// first table, as that is now.
static Str plugpointed(void *ctx, u64 i)
{
    PlugView     *v  = (PlugView *)ctx;
    swashm_Table *t  = swashm_tableof(v->inst, 0);
    swashm_Val    at = t ? swashm_tableget(t, i) : swashm_Val{};
    return at.type==SWASHM_FUNCREF && at.as.func ? plugstr(swashm_funcinfo(at.as.func).name) :
                                                   Str{};
}

// A frame's parameters and locals, of which a trap left copies.
static Slice<swashm_Val> pluglocals(Plugin *p, Arena *a, iz frame)
{
    PlugHalt          *h = &p->halt;
    Slice<swashm_Val>  r = {};
    if (h->kind != HALT_TRAP) {
        iz n = h->frames[frame].nlocals>0 ? h->frames[frame].nlocals : 0;
        r.data = alloc<swashm_Val>(a, n);
        n      = swashm_debuglocals(h->slot->inst->exec, frame, r.data, n);
        r.len  = n<0 ? 0 : n;
    } else if (h->vals) {
        iz *k = h->valsat + 2*frame;
        r = {h->vals+k[0], k[1]-k[0]};
    }
    return r;
}

// Which of the locals of a frame hold something: its parameters, and what
// the code before its place sets. No compiler has a variable in another,
// but wasm-opt may move what sets one to past where the debug info has it.
static b32 *plugset(Plugin *p, Arena *a, swashm_Frame *at, iz n)
{
    b32             *r    = alloc<b32>(a, n);
    Str              wasm = dbgbytes(p->module);
    swashm_DebugFunc f    = swashm_debugfuncat(p->module, at->offset);
    i32              work = 1 << 20;
    for (iz i = 0; i<n && i<f.nparams; i++) {
        r[i] = 1;
    }
    iz k = f.funcidx<0 ? -1 : (iz)swashm_debugsite(p->module, f.start);
    for (; k>=0 && k<(iz)at->offset && work; work--) {
        DwCur c  = {wasm, k};
        u64   op = dwint(&c, 1);
        u64   i  = op==WASM_LOCALSET || op==WASM_LOCALTEE ? dwuleb(&c) : (u64)n;
        if (i < (u64)n) {
            r[i] = 1;
        }
        k = (iz)swashm_debugsite(p->module, k+1);
    }
    for (iz i = 0; i<n && (k<0 || !work); i++) {
        r[i] = 1;  // it can't be told
    }
    return r;
}

// Look at a frame's variables, whose function has debug info (call). The
// arena is to have 2 MiB.
static DwView plugview(Plugin *p, Arena *a, PlugFrame *f)
{
    PlugHalt          *h    = &p->halt;
    swashm_DebugFrame *at   = &h->frames[f->frame];
    Slice<swashm_Val>  vals = pluglocals(p, a, f->frame);
    PlugView          *v    = alloc<PlugView>(a);
    v->p      = p;
    v->frame  = f->frame;
    v->inst   = at->frame.instance;
    v->vals   = vals.data;
    v->nvals  = vals.len;
    v->set    = plugset(p, a, &at->frame, vals.len);
    v->nstack = h->kind==HALT_TRAP ? 0 : -1;
    if (h->kind==HALT_TRAP && h->vals) {
        iz *k = h->valsat + 2*f->frame;
        v->stack  = h->vals + k[1];
        v->nstack = k[2] - k[1];
    } else {
        v->stack = alloc<swashm_Val>(a, DBG_STACK);
    }
    DwView         r = {};
    iz             k = linefunc(&p->src, at->frame.offset);
    swashm_Memory *m = swashm_memoryof(v->inst, 0);
    r.d     = &p->vars;
    r.mem   = m ? plugstr(swashm_membytes(m)) : Str{};
    r.read  = plugread;
    r.namer = plugpointed;
    r.ctx   = v;
    r.pc    = (u64)(at->frame.offset - p->code.off);
    r.call  = f->call;
    r.early = !f->frame && k>=0 && at->frame.offset<lineprologue(&p->src, k);
    dwview(&r, a);
    return r;
}

// The same of a function without debug info, by Wasm's own names. Each
// arena is to have 2 MiB.
static WasmView plugwasm(Plugin *p, Arena *a, Arena scratch, PlugFrame *f)
{
    PlugHalt          *h    = &p->halt;
    swashm_Frame      *at   = &h->frames[f->frame].frame;
    Slice<swashm_Val>  vals = pluglocals(p, a, f->frame);
    WasmView           r    = {};
    r.store  = h->slot->inst->store;
    r.inst   = at->instance;
    r.module = p->module;
    r.wasm   = dbgbytes(p->module);
    r.func   = at->funcidx;
    r.pc     = at->offset;
    r.vals   = vals.data;
    r.nvals  = vals.len;
    wasmview(&r, a, scratch);
    return r;
}

// What a call does at a site it came to.
struct PlugCome {
    i32 kind;  // HALT_* if it stops, and which of the calls there it is in
    i32 call;
    i32 how;   // else how a step goes on, SWASHM_STEP_*
};

// That, by its marks and the first of its places at hand, null if it is
// none. A line that calls another function inline is come to first, then
// the first of that one's own.
static PlugCome plugcome(PlugSlot *s, iz depth, i32 func, i64 at, i32 marks, DbgPlace *place)
{
    Plugin  *p = s->p;
    DwInfo  *d = &p->vars;
    DbgStep *t = &s->step;
    PlugCome r = {};
    do {
        r.call = place ? place->call : dwcallat(d, (iz)at);
        b32 back = dbgback(t, d, depth, func, r.call);
        b32 amid = depth==t->out.depth && !back;
        if (amid || (t->rest && back)) {
            i32 how = !t->rest && t->how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : t->how;
            plugstepup(s, how, depth, at, r.call);
            t->back = amid && !t->rest;
        }
        b32 more = dbgmore(t, depth, func, place);
        i32 here = more || !place || !(marks & (MARK_POINT|MARK_ONCE)) ? 0 : plugbreaks(s, place);
        r.kind = here&MARK_POINT ? HALT_BREAK : here&MARK_ONCE ? HALT_LINE : HALT_NONE;
        if (!r.kind && t->how) {
            r.how  = dbgmove(t, d, depth, func, r.call, place, more);
            r.how  = r.how || place ? r.how : plugstepback(s, depth, at, r.call);
            r.kind = r.how             ? HALT_NONE
                   : !p->dbg->stopnext ? HALT_STEP
                   : p->dbg->entry     ? HALT_ENTRY : HALT_PAUSE;
        }
        place = place ? dbgdeeper(p->places, place) : 0;
    } while (!r.kind && place);
    return r;
}

// What a slot's exec calls as it comes to a marked site, or as its call
// fails: whether the call stops there for the user.
static int plughook(void *ctx, swashm_DebugEvent *e)
{
    PlugSlot *s = (PlugSlot *)ctx;
    Plugin   *p = s->p;
    if (!plugdebugged(p) || s->cancel || s->phase==PH_FINI) {
        return SWASHM_DEBUG_CONTINUE;
    } else if (e->event==SWASHM_EV_FAULT || (e->event==SWASHM_EV_THROW && !e->caught)) {
        if (!s->exited && p->halt.slot!=s) {
            plughalt(s, HALT_TRAP);  // its frames, as they go now (plugended)
        }  // else a throw that nothing catches had no room for its exception
        return SWASHM_DEBUG_CONTINUE;
    } else if (e->event==SWASHM_EV_THROW && s->step.how) {
        // Any frame may catch it, not only those that the step knows
        swashm_debugstep(e->exec, s->stephow, SWASHM_MARK_STMT);
        return SWASHM_DEBUG_CONTINUE;
    } else if (!e->suspendable) {
        return SWASHM_DEBUG_CONTINUE;  // no site
    }
    swashm_DebugFrame f     = {};
    iz                depth = swashm_debugframes(e->exec, &f, 1);
    iz                at    = f.frame.offset;
    i32               marks = e->marks;
    if (s->starting) {
        s->starting   = 0;
        s->inst->inst = f.frame.instance;
        plugmark(s);
        marks = swashm_debugmark(s->inst->inst, at, -1);
    }
    dbgsited(&s->step, depth, f.frame.funcidx,
             at == swashm_debugfunc(p->module, f.frame.funcidx).start);
    PlugCome r = plugcome(s, depth, f.frame.funcidx, at, marks, dbgplaceat(p->places, at));
    if (s->step.how && !r.kind) {
        plugstepgo(s, r.how);
    } else if (r.kind) {
        plughalt(s, r.kind, r.call);
    }
    return r.kind ? SWASHM_DEBUG_SUSPEND : SWASHM_DEBUG_CONTINUE;
}

// Whether the call about to begin is to stop at its first line.
static void plugstopnext(PlugSlot *s)
{
    if (plugdebugged(s->p) && s->p->dbg->stopnext) {
        s->step.how = SWASHM_STEP_INTO;  // from no frame
        swashm_debugstep(s->inst->exec, SWASHM_STEP_INTO, SWASHM_MARK_STMT);
    }
}

// Begin a step (SWASHM_STEP_*) of the call stopped in a slot: from the
// nearest frame of the plugin's own, else into the first it comes to.
// With rest it only goes on, past what is left of the lines it is amid. If
// it stopped at the line of an inlined call, it may stop at once, at the
// first in that.
static PlugCome plugstepbegin(PlugSlot *s, Arena scratch, i32 how, b32 rest = 0)
{
    Plugin            *p = s->p;
    swashm_Exec       *x = s->inst->exec;
    iz                 n = swashm_debugframes(x, 0, 0);
    swashm_DebugFrame *f = alloc<swashm_DebugFrame>(&scratch, n);
    swashm_debugframes(x, f, n);
    iz       b = plugownframe(p, f, n, 0);
    PlugCome r = {};
    r.how   = rest ? (i32)SWASHM_STEP_NONE : SWASHM_STEP_INTO;
    s->step = {};
    if (b >= 0) {
        i64       at = f[b].frame.offset;
        DbgPlace *l  = b ? 0 : dbgplaceat(p->places, at);
        for (; l && l->call!=p->halt.call; l = dbgdeeper(p->places, l)) {}
        DbgLine in = plugamid(p, f+b, n-b, at, l ? l->call : (i32)DBG_INNER);
        r.how = plugstepin(s, how, rest, f+b, n-b, in);
        l     = l ? dbgdeeper(p->places, l) : 0;
        if (l) {
            i32 marks = swashm_debugmark(s->inst->inst, (iz)at, -1);
            r = plugcome(s, n, f->frame.funcidx, at, marks, l);
        }
    } else {
        s->step.how = r.how;
    }
    if (!r.kind) {
        plugstepgo(s, r.how);
    }
    return r;
}

enum : i32 {   // how a call stopped goes on (pluggo)
    GO_ON,
    GO_OVER,
    GO_INTO,
    GO_OUT,
    GO_LINE,   // to a line
    GO_END,    // to its end, at once
};

// Go on from p's stop. A call that trapped only ends, however it goes on.
static void pluggo(Plugin *p, Arena scratch, i32 how, i32 file = 0, i32 line = 0)
{
    PlugSlot *s    = p->halt.slot;
    b32       rest = how==GO_ON || how==GO_LINE;
    PlugCome  r    = {};
    plugpoints(p);
    if (how == GO_END) {
        s->toend = 1;
    } else if (p->halt.kind != HALT_TRAP) {
        if (how == GO_LINE) {
            s->once.file = file;
            s->once.line = line;
            plugmark(s);
        }
        r = plugstepbegin(s, scratch, how==GO_OVER ? SWASHM_STEP_OVER
                                    : how==GO_INTO ? SWASHM_STEP_INTO : SWASHM_STEP_OUT, rest);
    }
    plugunhalt(p, os_ticks(p->os));
    if (r.kind) {
        plughalt(s, r.kind, r.call);
    }
}

// Stop its call where it is, a tool's first and its service's last, as
// that one runs nearly always, else the next as it begins.
static void plugstop(Plugin *p)
{
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        PlugSlot *s = &p->slots[i<PLUG_SERVICE ? PLUG_SERVICE-1-i : i];
        if (p->conf.debug && s->inst && s->phase!=PH_NONE && !s->cancel && !s->ended) {
            plughalt(s, HALT_PAUSE);
            return;
        }
    }
    p->dbg->stopnext = 1;
    p->dbg->serial++;
}

// A slot's call's time, as its phase has it.
static i64 plugcalltime(PlugSlot *s)
{
    PlugConf *c = &s->p->conf;
    switch (s->phase) {
    case PH_START:
    case PH_INITIALIZE:
    case PH_INIT:       return c->timeout * PLUG_INITTIMES;
    case PH_JOB:        return plugworks(s->jobkind) ? c->tooltimeout : c->timeout;
    case PH_SERVICE:    return c->tooltimeout;
    }
    return c->timeout;
}

// p is to be debugged no more: what stopped goes on, and each call,
// running or waiting, has its limits from now.
static void plugundebug(Plugin *p, i64 now)
{
    p->dbg->on       = 0;
    p->dbg->stopnext = p->dbg->entry = 0;
    p->dbg->serial++;
    for (Plugin *q = p; q; q = q->succ) {
        if (q->halt.slot) {
            plugunhalt(q, now);
        }
        for (i32 i = 0; i<PLUG_SLOTS && q->conf.debug; i++) {
            PlugSlot *s = &q->slots[i];
            plugstepend(s);
            if (s->inst && s->phase!=PH_NONE && s->limit && !s->cancel) {
                s->callbudget = s->budget = s->limit;
                s->spent      = 0;
                s->callfuel   = s->phase==PH_SERVICE ? 0 : s->callfuel;
                s->deadline   = now + plugcalltime(s);
            }
            s->limit = 0;
            if (s->job) {
                b32 tool = plugworks(s->job->kind);  // which may not have begun
                s->job->deadline = now + (tool ? q->conf.tooltimeout : q->conf.timeout);
            }
        }
        for (PlugJob *j = q->head; j && q->conf.debug; j = j->next) {
            j->deadline = now + q->conf.timeout;
        }
        for (PlugJob *j = q->thead; j && q->conf.debug; j = j->next) {
            j->deadline = now + q->conf.tooltimeout;
        }
    }
}

// p is to be debugged again, having not been for a while: its calls that
// got limits meanwhile have none.
static void plugredebug(Plugin *p)
{
    for (i32 i = 0; i<PLUG_SLOTS && p->conf.debug; i++) {
        PlugSlot *s = &p->slots[i];
        if (s->inst && s->phase!=PH_NONE && !s->limit && !s->cancel) {
            s->limit      = s->callbudget;
            s->callbudget = s->budget = PLUG_NOLIMIT;
            s->deadline   = 0;
        }
    }
}

static PlugRun plugafter(PlugSlot *s, Arena *a, swashm_Result r, i64 given)
{
    PlugRun out  = {};
    i64     used = given - swashm_fuel(s->inst->exec);
    s->spent    += used;
    s->callfuel += used;
    s->need      = r.need;
    if (s->limit && s->spent>s->limit && !s->overlimit && !s->cancel) {
        s->overlimit = 1;
        Buf b(a, 128);
        print(&b, "a call spent more than its fuel (");
        printmfuel(&b, s->limit);
        print(&b, "), and goes on, since it is being debugged");
        pluglog(s->p, PLOG_HOST, finish(&b));
    }
    if (r.status == SWASHM_OK) {
        plugstdioflush(s);
        out.status = 1;
        return out;
    } else if (r.status==SWASHM_YIELDED && r.resumable && s->phase!=PH_FINI) {
        return out;  // it waits: resumed when its wait is over
    } else if (r.status==SWASHM_DEBUGSTOP && r.resumable) {
        return out;  // it stopped for the user (plughook)
    } else if (r.status==SWASHM_OUTOFFUEL && r.resumable) {
        i64 left = s->budget - s->spent;
        if (left>0 && left>=r.need) {
            return out;  // more at the next step
        }
        plugstdioflush(s);
        out.status = -1;
        if (s->cancel) {
            out.why = "it didn't return once cancelled";
            return out;
        }
        Buf b(a, 96);
        b32 all = s->phase==PH_SERVICE && s->budget<s->callbudget;  // (plugwaitdone)
        print(&b, "it ran out of fuel (");
        printmfuel(&b, s->callbudget * (all ? (i64)PLUG_SVFUEL : 1));
        print(&b, all ? Str(" in all, in ") : Str(", in "));
        printms(&b, s->busy);
        print(&b, " of computing)");
        out.why = finish(&b);
        return out;
    }
    plugstdioflush(s);
    out.status = -1;
    if (s->exited) {
        Buf b(a, 64);
        print(&b, "it exited, with code ");
        print(&b, (i64)s->exitcode);
        print(&b, " (WASI proc_exit)");
        out.why = finish(&b);
        return out;
    } else if (r.status==SWASHM_OOM && s->inst->noroom) {
        Buf b(a, 160);
        print(&b, "Prospero has no room left for a memory that may grow to ");
        print(&b, (s->inst->noroom + (1<<20)-1) >> 20);
        print(&b, " MB ([plugin] memory)");
        out.why = finish(&b);
        return out;
    }
    Buf b(a, 128 + r.message.len);
    print(&b, r.status==SWASHM_TRAP ? Str("it trapped: ")
              : r.status==SWASHM_OOM ? Str("it ran out of memory: ")
              : Str("it failed: "));
    print(&b, r.message.len ? plugstr(r.message) : plugstr(swashm_statusname(r.status)));
    out.why = finish(&b);
    return out;
}

static i64 plugfuel(PlugSlot *s, i64 need)
{
    i64 left = s->budget - s->spent;
    i64 give = need>PLUG_SLICE ? need : PLUG_SLICE;
    give = give<left ? give : left;
    swashm_setfuel(s->inst->exec, give);
    return give;
}

// Whether its instance exports a function by this name.
static b32 plughas(PlugSlot *s, Str name)
{
    return swashm_export(s->inst->inst, {name.data, name.len}).kind == SWASHM_EXTERN_FUNC;
}

// A call's state as it begins: budget its fuel between waits, and
// deadline its time, 0 for none. Debugged, it has neither limit, but as
// its instance goes.
static void plugbegin(PlugSlot *s, i64 budget, i64 deadline)
{
    s->epoch++;
    plughttpend(s);  // a call's handles end with it
    plugstepend(s);  // and its step
    s->limit     = 0;
    s->overlimit = 0;
    s->halted    = 0;
    if (plugdebugged(s->p) && s->phase!=PH_FINI) {
        s->limit = budget;
        budget   = PLUG_NOLIMIT;
        deadline = 0;
    }
    s->budget     = budget;
    s->callbudget = budget;
    s->spent      = 0;
    s->callfuel   = 0;
    s->busy       = 0;
    s->need       = 0;
    s->deadline   = deadline;
    s->cancel     = 0;
    s->late       = 0;
    s->wait       = {};
    s->result     = {};
    s->exited     = 0;
    s->exitcode   = 0;
    s->requests   = 0;
}

static PlugRun plugcall(PlugSlot *s, Arena *a, Str name, b32 arg, i64 budget, i64 deadline)
{
    swashm_Extern f = swashm_export(s->inst->inst, {name.data, name.len});
    plugbegin(s, budget, deadline);
    plugstopnext(s);
    swashm_Val v = {SWASHM_I32, {}};
    v.as.i32 = (i32)s->input.len;
    i64 given = plugfuel(s, 0);
    i64 began = os_ticks(s->p->os);
    swashm_Result r = swashm_call(s->inst->exec, f.as.func, &v, arg, &s->result,
                                  name=="prospero_fini" || name=="_initialize" ? 0 : 1);
    s->busy += os_ticks(s->p->os) - began;
    return plugafter(s, a, r, given);
}

static PlugRun plugresume(PlugSlot *s, Arena *a, i64 need)
{
    i64 given = plugfuel(s, need);
    i64 began = os_ticks(s->p->os);
    swashm_Result r = swashm_resume(s->inst->exec);
    s->busy += os_ticks(s->p->os) - began;
    return plugafter(s, a, r, given);
}


// Calls

// A call's input and body, copies in the work arena, and an empty reply.
static void plugsetinput(PlugSlot *s, Str input, Str body = {})
{
    s->work     = newarena(s->workregion);
    s->input    = clone(&s->work, input);
    s->body     = clone(&s->work, body);
    s->replylen   = 0;
    s->displaylen = 0;
    s->rbody    = 0;
    s->rbodylen = s->rbodycap = 0;
}

static Str plugreply(PlugSlot *s)
{
    return {s->reply, s->replylen};
}

// Local time's offset from UTC now, in seconds, as the input of a call to
// judge, a tool's and a service's has it: a plugin has no other way to
// know the user's hour.
static void plugputoffset(JsonOut *w, Os *os)
{
    putintkey(w, "utc_offset", os_utcoffset(os, os_time(os)));
}

// The input of prospero_service.
static Str plugservinput(Arena *a, Os *os)
{
    Buf     b(a, 64);
    JsonOut w = {&b};
    putobject(&w);
    plugputoffset(&w, os);
    putend(&w);
    return finish(&b);
}

// init's input, as prospero.h has it.
static Str pluginitinput(PlugSlot *s, Arena *a)
{
    Plugin *p = s->p;
    Buf     b(a, 512 + p->conf.config.len);
    JsonOut w = {&b};
    putobject(&w);
    putintkey(&w, "abi", 1);
    putstrkey(&w, "prospero", PROSPERO_VERSION);
    putstrkey(&w, "plugin", p->name);
    putstrkey(&w, "role", plugroles[s->role]);
#if _WIN32
    putstrkey(&w, "os", "windows");
#elif __APPLE__
    putstrkey(&w, "os", "macos");
#else
    putstrkey(&w, "os", "linux");
#endif
    putstrkey(&w, "data", p->conf.datadir);
    putkey(&w, "secrets");
    putarray(&w);
    for (iz i = 0; i < p->conf.secretnames.len; i++) {
        if (p->conf.secretset>>i & 1) {
            putstr(&w, p->conf.secretnames[i]);
        }
    }
    putend(&w);
    putkey(&w, "config");
    putraw(&w, p->conf.config.len ? p->conf.config : Str("{}"));
    putend(&w);
    return finish(&b);
}

typedef void PlugDone(void *ctx, Plugin *, PlugJob *, PlugResult *);

// A job's result when its call failed or never ran: why, and a
// judgment's verdict asks about its call.
static PlugResult plugfailure(Str why)
{
    PlugResult r = {};
    r.verdict = PLUG_ASK;
    r.why     = why;
    return r;
}

// One of its tool calls ended well, and may have written what its service
// looks for: the next call of that is made at once, unless it waits out a
// failure, also where another engine called it until just now.
static void plugservewake(Plugin *p)
{
    i64 soon = p->svbegan + PLUG_TICKS;
    p->svtool   = 1;
    p->svdue    = p->svfails || p->svdue<soon ? p->svdue : soon;
    p->svlockat = 0;
}

// A job ends: its result to the engine, and the job gone.
static void plugfinish(Plugin *p, PlugJob *j, PlugResult *r, PlugDone *done, void *ctx)
{
    if (j->kind==PJ_TOOL && !r->why.data && !r->code) {
        plugservewake(p);
    }
    if (j->own) {
        // counted as none of the sessions'
    } else if (j->kind == PJ_JUDGE) {
        p->judged++;
        p->failed += r->why.data != 0;
    } else if (j->kind == PJ_TOOL) {
        p->tooled++;
        p->toolfailed += r->why.data || r->code;
    } else if (j->kind == PJ_SKILL) {
        p->skilled++;
        p->skillfailed += r->why.data || r->code;
    } else {
        p->coded++;
        p->codedfailed += r->why.data || r->code;
    }
    done(ctx, p, j, r);
    os_release(p->os, j->region);  // j with it
}

static PlugJob *plugpop(Plugin *p)
{
    PlugJob *j = p->head;
    p->head = j->next;
    p->tail = p->head ? p->tail : 0;
    p->njobs--;
    return j;
}

// The queue's tail found again, after a job left from within it.
static void plugretail(Plugin *p)
{
    p->tail = 0;
    for (PlugJob *t = p->head; t; t = t->next) {
        p->tail = t;
    }
}

static PlugJob *plugtoolpop(Plugin *p)
{
    PlugJob *j = p->thead;
    p->thead = j->next;
    p->ttail = p->thead ? p->ttail : 0;
    p->ntjobs--;
    j->next = 0;
    return j;
}

static void plugtoolpush(Plugin *p, PlugJob *j)
{
    j->next = 0;
    if (p->ttail) {
        p->ttail->next = j;
    } else {
        p->thead = j;
    }
    p->ttail = j;
    p->ntjobs++;
}

// Fail every job waiting, and those running, as when the plugin fails
// or is unloaded. A call running goes on, its result for no one.
static void plugflush(Plugin *p, Str why, PlugDone *done, void *ctx)
{
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        PlugSlot *s = &p->slots[i];
        if (s->job) {
            PlugJob   *j = s->job;
            PlugResult r = plugfailure(why);
            s->job = 0;
            plugfinish(p, j, &r, done, ctx);
        }
    }
    while (p->head) {
        PlugJob   *j = plugpop(p);
        PlugResult r = plugfailure(why);
        plugfinish(p, j, &r, done, ctx);
    }
    while (p->thead) {
        PlugJob   *j = plugtoolpop(p);
        PlugResult r = plugfailure(why);
        plugfinish(p, j, &r, done, ctx);
    }
}

// The instance failed: discarded, with why logged, and its trace.
static void plugcrash(PlugSlot *s, Arena scratch, Str why)
{
    plugstdioflush(s);
    pluglog(s->p, PLOG_HOST, why);
    if (s->inst && !s->exited) {
        plugtrace(s, scratch);
    }
    plugdiscard(s);
}

// Ask a judgment, a codec call, a tool call or a skill's, with a body
// the submitter keeps until the job ends or it forgets the job. Each
// lives in a region of its own, which goes as it ends: a tool call
// lasts, and an arena of them all might never drain. Null if asked, else
// why not, to say after its name.
static Str plugsubmit(Plugin *p, i32 kind, Str input, i64 deadline, Str who, i64 serial,
                      Str body = {}, b32 own = 0)
{
    if ((plugworks(kind) ? p->ntjobs : p->njobs) >= PLUG_JOBSMAX) {
        return "has too many calls waiting";
    } else if (input.len+body.len > PLUG_WORK/2) {
        return "can't take a call with this much input";
    }
    iz      size = (iz)sizeof(PlugJob) + input.len + who.len + 256;
    Region *r    = os_reserve(p->os, size + 4096);
    if (!r) {
        return "has no memory left for another call";
    }
    Arena    a = newarena(r);
    PlugJob *j = alloc<PlugJob>(&a);
    j->region   = r;
    j->kind     = kind;
    j->deadline = deadline;
    j->input    = clone(&a, input);
    j->body     = body;
    j->who      = clone(&a, who);
    j->serial   = serial;
    j->own      = own;
    if (plugworks(kind)) {
        plugtoolpush(p, j);
        return {};
    }
    if (p->tail) {
        p->tail->next = j;
    } else {
        p->head = j;
    }
    p->tail = j;
    p->njobs++;
    return {};
}

// Cancel the call running, why logged, if not null: its imports return
// PROSPERO_ECANCELED from now on, its wait ends with that at once, and
// it has at most PLUG_CANCELFUEL more to return in.
static void plugcancel(PlugSlot *s, Str why)
{
    if (s->phase==PH_NONE || s->cancel) {
        return;
    }
    if (why.len) {
        pluglog(s->p, PLOG_HOST, why);
    }
    s->cancel = 1;
    if (s->p->halt.slot == s) {
        plugunhalt(s->p, os_ticks(s->p->os));
    }
    if (s->wait.kind && !s->wait.done) {
        plugwaitgiveup(s);
        plugwaitdone(s, PLUG_ECANCELED);
    } else {
        i64 most = s->spent + PLUG_CANCELFUEL;
        s->budget = s->budget<most ? s->budget : most;
    }
}

// Drop the jobs for who's serial, as for a cancelled call: one running
// is cancelled, its result for no one. A worker starting for a tool
// call goes on starting.
static void plugforget(Plugin *p, Str who, i64 serial)
{
    for (PlugJob **pp = &p->head; *pp;) {
        PlugJob *j = *pp;
        if (j->who==who && j->serial==serial) {
            *pp = j->next;
            p->njobs--;
            os_release(p->os, j->region);
        } else {
            pp = &j->next;
        }
    }
    plugretail(p);
    for (PlugJob **pp = &p->thead; *pp;) {
        PlugJob *j = *pp;
        if (j->who==who && j->serial==serial) {
            *pp = j->next;
            p->ntjobs--;
            os_release(p->os, j->region);
        } else {
            pp = &j->next;
        }
    }
    p->ttail = 0;
    for (PlugJob *t = p->thead; t; t = t->next) {
        p->ttail = t;
    }
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        PlugSlot *s = &p->slots[i];
        PlugJob  *j = s->job;
        if (!j || !(j->who==who && j->serial==serial)) {
            continue;
        }
        s->job = 0;
        if (s->phase == PH_JOB) {
            plugcancel(s, j->kind==PJ_JUDGE
                ? Str("a call it judged is no longer wanted, so it is cancelled")
                : j->kind==PJ_TOOL
                ? Str("a tool call is no longer wanted, so it is cancelled")
                : j->kind==PJ_SKILL
                ? Str("a skill is no longer wanted, so its call is cancelled")
                : Str("a search it coded for is no longer wanted, so it is cancelled"));
        }
        os_release(p->os, j->region);
    }
}


// Records

// Whether it takes a record of this kind now.
static b32 plugtakesrec(Plugin *p, i32 ev)
{
    b32 on = p->state==PLUGIN_ON || p->state==PLUGIN_FETCHING;
    return on && ev>0 && ev<EV_COUNT && rechas(&p->recmask, ev);
}

// Whether it begins its next record: there is one, and no successor is
// ready to take its place, and its records with it, once it is idle.
static b32 plugrecnext(Plugin *p)
{
    return p->rcount && !(p->succ && p->succ->state==PLUGIN_ON && p->succ->slots[0].ready);
}

// A protocol record for it, queued, without its newline: past
// PLUG_RECORDS waiting or the ring's room, dropped and counted, the
// count going with the next one queued.
static void plugrecord(Plugin *p, i32 ev, Str line)
{
    if (!plugtakesrec(p, ev)) {
        return;
    }
    for (; line.len && (line[line.len-1]=='\n' || line[line.len-1]=='\r'); line.len--) {}
    iz recs = PLUG_RECORDS * (iz)sizeof(PlugRec);
    if (!p->ringregion) {
        p->ringregion = os_reserve(p->os, recs + PLUG_RECRING + 4096);
        if (!p->ringregion || !os_commit(p->ringregion, recs)) {
            if (p->ringregion) os_release(p->os, p->ringregion);
            p->ringregion = 0;
        } else {
            p->recs = (PlugRec *)p->ringregion->base;
            p->ring = (u8 *)p->ringregion->base + recs;
        }
    }
    p->rtail = p->rcount ? p->rtail : 0;  // empty: from the start again
    i64 head = p->rcount ? p->recs[p->rfirst].off : p->rtail;
    i64 n    = line.len;
    i64 at   = p->rtail;
    i64 pos  = at % PLUG_RECRING;
    if (pos+n > PLUG_RECRING) {
        at += PLUG_RECRING - pos;  // never split across its end
    }
    if (!p->ring || p->rcount==PLUG_RECORDS || n>PLUG_RECRING || at+n-head>PLUG_RECRING ||
            !os_commit(p->ringregion, recs + (iz)(at%PLUG_RECRING + n))) {
        p->rdropped++;
        p->recsdropped++;
        return;
    }
    copybytes(p->ring + at%PLUG_RECRING, line.data, (iz)n);
    PlugRec *r = &p->recs[(p->rfirst + p->rcount) % PLUG_RECORDS];
    r->off     = at;
    r->len     = (i32)n;
    r->ev      = ev;
    r->dropped = p->rdropped;
    p->rdropped = 0;
    p->rcount++;
    p->rtail = at + n;
}

// The records waiting dropped, and counted, as when it is unloaded.
static void plugrecdrop(Plugin *p)
{
    p->recsdropped += p->rcount;
    p->rdropped    += p->rcount;
    p->rcount = p->rfirst = 0;
    p->rtail  = 0;
}

// The oldest record taken from the ring, as the main instance's record
// call's input.
static void plugrecinput(PlugSlot *m)
{
    Plugin  *p    = m->p;
    PlugRec *r    = &p->recs[p->rfirst];
    Str      line = {p->ring + r->off%PLUG_RECRING, r->len};
    m->work = newarena(m->workregion);
    Buf b(&m->work, line.len + 64);
    print(&b, "{\"record\":");
    print(&b, line);
    print(&b, ",\"dropped\":");
    print(&b, r->dropped);
    putbyte(&b, '}');
    m->input    = finish(&b);
    m->body     = {};
    m->replylen = 0;
    m->rbody    = 0;
    m->rbodylen = m->rbodycap = 0;
    p->rfirst   = (i32)((p->rfirst + 1) % PLUG_RECORDS);
    p->rcount--;
}


// Its service
//
// prospero_service is called for no one. While the plugin is on, a step
// begins a call when one is due (plugslotstep), in the last instance,
// which is kept from call to call until one fails. A call returns how
// long to pause before the next; after a failure the pause is
// Prospero's, longer each time. A call that takes all its time hasn't
// failed: it is cancelled, and called again, so that a connection that
// died, or a loop that is stuck, lasts no longer than that.
//
// The engines on one state directory share the plugin's folder, so one
// of them calls it, the one that has its lock (PlugConf.lockpath), and
// the others try for that now and then. The log says when it is first
// called, fails and works again, not each call, which would fill it.

// Whether this engine is to call its service: not as a build still to
// take another's place, whose own service ends first (plugsucceed).
static b32 plugserves(Plugin *p)
{
    return p->hasservice && p->begun && !p->logto && p->conf.lockpath.len;
}

// Whether it works by itself here, as far as is known: not where another
// engine calls its service.
static b32 plugserving(Plugin *p)
{
    return plugserves(p) && !p->svelse;
}

// Where its service is called, for its tools' input: "here", which may be
// soon, "elsewhere", by another engine, or "off", not by this one. Null
// without a service, but not for a module on its way, which may have one.
static Str plugservedby(Plugin *p, Arena scratch)
{
    if (!p->hasservice && p->state!=PLUGIN_FETCHING) {
        return {};
    } else if (!p->conf.lockpath.len) {
        return "off";
    }
    b32 other = p->svlock<0 && os_lockheld(p->os, scratch, p->conf.lockpath);
    return other ? Str("elsewhere") : Str("here");
}

// The computer that delivers it is connected again, without which its
// service may have failed: that is called at once, and its failures count
// anew for the pauses.
static void plugserveagain(Plugin *p)
{
    if (p->svfails) {
        p->svfails = 1;
        p->svdue   = p->svbegan + PLUG_TICKS;
    }
}

// When its service needs a step next, with none of its calls running, in
// os_ticks: 0 for at once, -1 for never. Without its lock, to try for it.
static i64 plugservedue(Plugin *p)
{
    return !plugserves(p) ? -1 : p->svlock<0 ? p->svlockat : p->svdue;
}

// Whether to call its service now, its lock taken first.
static b32 plugservenow(Plugin *p, Arena scratch, i64 now)
{
    i64 due = plugservedue(p);
    if (due<0 || now<due) {
        return 0;
    } else if (p->svlock >= 0) {
        return 1;
    }
    p->svlock   = os_lockfile(p->os, scratch, p->conf.lockpath);
    p->svlockat = now + p->conf.lockevery;
    b32 was = p->svelse;
    p->svelse = p->svlock < 0;
    if (p->svelse && !was && os_lockheld(p->os, scratch, p->conf.lockpath)) {
        pluglog(p, PLOG_HOST, "another Prospero calls its service, so this one doesn't, "
                              "unless that one stops");
    } else if (p->svelse && !was) {
        pluglogf(p, PLOG_HOST, "its service isn't called, as its lock can't be had: ",
                 p->conf.lockpath);
    }
    return !p->svelse && now>=p->svdue;
}

// Its service is called here no more: another engine may.
static void plugserveend(Plugin *p)
{
    if (p->svlock >= 0) {
        os_unlockfile(p->os, p->svlock);
        p->svlock = -1;
    }
}

static void plugfini(PlugSlot *s, Arena scratch);

// A call of its service is over, or its instance failed to start: why, if
// it failed, else the ms to pause. When the next is due, and what the log
// says, but nothing of one that fails as the last did. The instance of a
// call that failed goes, broken or not. For one being unloaded, none
// follows.
static void plugserved(PlugSlot *s, Arena scratch, i64 now, Str why, i64 ms, b32 broken)
{
    Plugin *p = s->p;
    if (!p->begun) {
        if (broken) {
            Str text = concat(&scratch, "its service failed as it was stopped: ", why);
            plugcrash(s, scratch, text);
        }
        return;
    }
    why = utf8head(why, PLUG_SVWHY);
    b32 fail  = why.len > 0;
    i64 fails = p->svfails;
    b32 again = fail && fails && Str{p->svwhy, p->svwhylen}==why;
    p->svcalls++;
    p->svfailed += fail;
    p->svfails   = !fail ? 0 : now-p->svbegan<PLUG_SVLONG ? fails+1 : 1;
    p->svwhylen  = why.len;
    copybytes(p->svwhy, why.data, why.len);
    i64 pause    = !fail           ? p->svtool ? 0 : ms*(PLUG_TICKS/1000) :
                   p->svfails < 10 ? (i64)PLUG_TICKS << (p->svfails-1) : (i64)PLUG_SVPAUSE;
    i64 soon     = p->svbegan + PLUG_TICKS;
    p->svdue     = now+pause>soon ? now+pause : soon;

    Buf b(&scratch, 128 + why.len);
    if (fail) {
        print(&b, "its service failed: ");
        print(&b, why);
        print(&b, "; it is called again in ");
        print(&b, pause/PLUG_TICKS);
        print(&b, " s, then ever less often");
    } else if (fails) {
        print(&b, "its service works again, after ");
        print(&b, fails);
        print(&b, fails==1 ? Str(" failed call") : Str(" failed calls"));
    }
    if (broken && !again) {
        plugcrash(s, scratch, finish(&b));  // with its trace
        return;
    } else if (b.len && !again) {
        pluglog(p, PLOG_HOST, finish(&b));
    }
    if (broken) {
        plugdiscard(s);
    } else if (fail) {
        plugfini(s, scratch);
    }
}

// Why a call of its service that returned an error failed: its reply,
// else the error by name.
static Str plugservewhy(PlugSlot *s, Arena *a, i32 err)
{
    static Str names[] = {
        "EFAIL", "ENOTFOUND", "EEXIST", "EDENIED", "ETYPE", "EINVAL", "ELIMIT", "EIO",
        "ETIMEOUT", "ECANCELED", "EBADCALL",
    };
    Str said = webline(a, plugreply(s), PLUG_SVWHY, 0);
    if (said.len) {
        return said;
    }
    Buf b(a, 64);
    print(&b, "it returned ");
    if (err >= -countof(names)) {
        print(&b, "PROSPERO_");
        print(&b, names[-err-1]);
    } else {
        print(&b, (i64)err);
    }
    return finish(&b);
}


// Steps

// The sooner of a time due, -1 for none, and a deadline, 0 for none.
static i64 plugsooner(i64 due, i64 at)
{
    return at>0 && (due<0 || at<due) ? at : due;
}

// When a slot's call next needs a step: 0 while it can go on, else the
// sooner of its wait's end and its deadline, -1 for none, as for a slot
// without a call.
static i64 plugcalldue(PlugSlot *s)
{
    if (s->phase == PH_NONE) {
        return -1;
    } else if (!s->wait.kind || s->wait.done || s->toend) {
        return 0;
    } else if (s->wait.kind==PW_AGENT && !((PlugAgent *)s->wait.region->base)->taken) {
        return 0;  // for the engine to serve (plugagentnext)
    } else if (s->paused) {
        return -1;  // the user is asked: its time stopped
    }
    i64 due = s->wait.kind==PW_SLEEP ? s->wait.until : -1;
    due = s->wait.kind==PW_NET ? plugsooner(due, s->wait.until) : due;
    for (i32 k = 0; k < PLUG_HANDLES; k++) {
        PlugHttp *h = &s->http[k];
        due = h->id && !h->ended ? plugsooner(due, h->deadline) : due;
    }
    return plugsooner(due, s->cancel ? 0 : s->deadline);
}

// When it next needs a step, in os_ticks: 0 while it has work it can do
// (so due at any now, however late a caller read its clock); else the
// soonest of its calls' waits' ends and deadlines, those of the jobs
// queued, an idle worker's time to go, and its service's next call; else
// -1.
static i64 plugdue(Plugin *p)
{
    b32 timed = !plugdebugged(p);  // its jobs' deadlines count
    if (p->state == PLUGIN_FETCHING) {
        i64 due = -1;
        for (PlugJob *j = p->head; j && timed; j = j->next) {
            due = plugsooner(due, j->deadline);
        }
        for (PlugJob *j = p->thead; j && timed; j = j->next) {
            due = plugsooner(due, j->deadline);
        }
        return due;
    } else if (p->state != PLUGIN_ON) {
        b32 any = p->head || p->thead || p->rcount || p->svlock>=0;
        for (i32 i = 0; i < PLUG_SLOTS; i++) {
            any |= p->slots[i].job || (i && p->slots[i].inst);
        }
        return any ? 0 : -1;  // all to end at once
    }
    if (plugheld(p)) {
        return -1;  // until it goes on
    }
    PlugSlot *m   = &p->slots[0];
    i64       due = plugcalldue(m);
    if (!due) {
        return 0;
    } else if (m->phase==PH_NONE && (!m->inst || m->ready) &&
               (p->eager || p->head || plugrecnext(p))) {
        if (m->inst || !plugreading(p)) {
            return 0;
        }
        due = p->dbg->readby;  // the workers need not wait for that
    }
    for (PlugJob *j = p->head; j && timed; j = j->next) {
        due = plugsooner(due, j->deadline);
    }
    b32 give = p->thead && plugmaygive(p);

    for (i32 i = 1; i < PLUG_SERVICE; i++) {
        PlugSlot *w = &p->slots[i];
        i64       d = plugcalldue(w);
        if (!d) {
            return 0;
        } else if (w->phase == PH_NONE) {
            if (w->job || give) {
                return 0;  // a call to begin, or an instance to make for it
            } else if (w->ready) {
                due = plugsooner(due, w->idle + PLUG_IDLE);
            }
        }
        due = plugsooner(due, d);
        if (w->job && w->phase!=PH_JOB && timed) {
            due = plugsooner(due, w->job->deadline);  // as its worker starts
        }
    }
    for (PlugJob *j = p->thead; j && timed; j = j->next) {
        due = plugsooner(due, j->deadline);
    }
    PlugSlot *v = &p->slots[PLUG_SERVICE];
    i64       d = v->phase==PH_NONE ? plugservedue(p) : plugcalldue(v);
    return d ? plugsooner(due, d) : 0;
}

// The main instance failed before it was ready: the plugin fails, until
// reloaded.
static void plugbroke(PlugSlot *s, Arena scratch, Str what, Str why)
{
    plugcrash(s, scratch, why);
    plugfail(s->p, concat(&scratch, concat(&scratch, what, " failed: "), why));
}

// A worker failed as it started: discarded, why logged, and the tool
// call it started for fails, the plugin going on.
static void plugworkerbroke(PlugSlot *s, Arena scratch, Str why, PlugDone *done, void *ctx)
{
    plugcrash(s, scratch, why);
    if (s->job) {
        PlugJob   *j = s->job;
        PlugResult r = plugfailure(why);
        s->job = 0;
        plugfinish(s->p, j, &r, done, ctx);
    }
}

// The call running is past its deadline: a judgment asks about its call
// at once, a tool call fails, and the call is cancelled, its service's
// without a word, as that is how most of its calls end.
static void pluglate(PlugSlot *s, PlugDone *done, void *ctx)
{
    b32 tool  = s->phase==PH_JOB && s->jobkind==PJ_TOOL;
    b32 skill = s->phase==PH_JOB && s->jobkind==PJ_SKILL;
    if (s->phase==PH_JOB && s->job) {
        PlugJob   *j = s->job;
        PlugResult r = plugfailure("it didn't answer in time");
        r.late = 1;
        s->job = 0;
        plugfinish(s->p, j, &r, done, ctx);
    }
    b32 serve = s->role == PR_SERVICE;
    plugcancel(s, serve ? Str{} :
                  tool  ? Str("a tool call took too long, so it is cancelled")  :
                  skill ? Str("a skill's call took too long, so it is cancelled") :
                          Str("a call took too long, so it is cancelled"));
    s->late = 1;
}

// The call is to end, as the user asked where it stopped: its job fails at
// once, whatever it would return, and it is cancelled.
static void plugendcall(PlugSlot *s, PlugDone *done, void *ctx)
{
    s->toend = 0;
    if (s->phase==PH_JOB && s->job) {
        PlugJob   *j = s->job;
        PlugResult r = plugfailure("it was ended in the debugger");
        s->job = 0;
        plugfinish(s->p, j, &r, done, ctx);
    }
    plugcancel(s, "a call is ended, as asked in the debugger");
}

// A new instance, its imports made and its start function begun. Not
// begun, without an instance, its run says why.
static PlugRun plugstart(PlugSlot *s, Arena *scratch, i64 now)
{
    Plugin *p   = s->p;
    PlugRun run = {-1, {}};
    if (!s->workregion) {
        s->workregion = os_reserve(p->os, PLUG_WORK);
        if (!s->workregion) {
            run.why = "there isn't the memory for an instance";
            return run;
        }
        s->work = newarena(s->workregion);
    }
    if (!s->reply) {
        s->reply   = allocbytes(&p->perm, PLUG_REPLYMAX);
        s->display = allocbytes(&p->perm, PLUG_REPLYMAX);
    }
    Str why = plugnewinst(s);
    if (why.len) {
        run.why = why;
        return run;
    }
    Slice<swashm_Extern> imps = {};
    for (iz i = 0; i < p->nimports; i++) {
        // Of the module's own type, which plugsig matched to the ABI's:
        // its pointers i32, i64 or GC arrays as it has them. One in a rec
        // group, with a supertype or naming the module's types only
        // swashm_importtype makes (plugplain).
        PlugAbi          *a    = p->abi[i];
        swashm_Port       port = swashm_importinfo(p->module, i);
        swashm_Signature  sig  = port.type.sig;
        swashm_FuncType  *ft   = !plugplain(p->module, port) ?
                                 swashm_importtype(s->inst->store, p->module, i) :
                                 swashm_newfunctype(s->inst->store, sig.params, sig.nparams,
                                                    sig.results, sig.nresults);
        swashm_Extern    x  = {};
        x.kind    = SWASHM_EXTERN_FUNC;
        x.as.func = ft ? swashm_newfunc(s->inst->store, ft, a->fn, s) : 0;
        if (!x.as.func) {
            plugdiscard(s);
            run.why = "its instance's region is too small (a bug)";
            return run;
        }
        imps = push(scratch, imps, x);
    }
    s->phase    = PH_START;
    s->initfuel = s->initbusy = 0;
    plugbegin(s, p->conf.fuel*PLUG_INITTIMES, now + p->conf.timeout*PLUG_INITTIMES);
    if (p->conf.debug) {
        plugstopnext(s);
        s->starting = 1;  // marked before any of its code runs (plughook)
        swashm_debughook(s->inst->exec, plughook, s);
        swashm_debugstep(s->inst->exec, SWASHM_STEP_INTO, 0);
    }
    i64 given = plugfuel(s, 0);
    i64 began = os_ticks(p->os);
    swashm_Result r = swashm_instantiate(s->inst->exec, p->module, imps.data, imps.len);
    s->busy += os_ticks(p->os) - began;
    s->inst->inst = r.instance;
    if (s->starting && r.instance) {
        s->starting = 0;  // it has no start function, or none of its own
        plugmark(s);
    }
    return plugafter(s, scratch, r, given);
}

// The verdict of a judgment's call that returned.
static PlugResult plugverdict(PlugSlot *s, Arena *a)
{
    PlugResult r = {};
    i32        v = s->result.as.i32;
    r.reply = clone(a, plugreply(s));
    if (v<PLUG_PASS || v>PLUG_ASK) {
        Buf b(a, 64);
        print(&b, "it gave no verdict, but ");
        print(&b, (i64)v);
        r.verdict = PLUG_ASK;
        r.why     = finish(&b);
        pluglog(s->p, PLOG_HOST, r.why);
    } else {
        r.verdict = v;
    }
    return r;
}

// The result of a codec's, a tool's or a skill's call that returned: its
// return value, its reply, and its reply's body, which stays in the work
// arena until the next call begins.
static PlugResult plugcoded(PlugSlot *s, Arena *a)
{
    PlugResult r = {};
    r.code  = s->result.as.i32;
    r.reply = clone(a, plugreply(s));
    r.body  = {s->rbody, s->rbodylen};
    r.display = clone(a, Str{s->display, s->displaylen});
    return r;
}

// The handler a job calls.
static Str plugjobfn(i32 kind)
{
    switch (kind) {
    case PJ_SEARCHENC: return "prospero_search_encode";
    case PJ_SEARCHDEC: return "prospero_search_decode";
    case PJ_TOOL:      return "prospero_tool";
    case PJ_SKILL:     return "prospero_skill";
    }
    return "prospero_on_tool_call";
}

// A step of one instance: what time ended first (the call running past
// its deadline, a sleep), then a slice of the call running, or the next
// call begun, and those after it while each finishes at once, up to one
// job or record a step. The main instance takes judgments before
// records; a worker takes the tool call, or a skill's, that it was given
// (plugstepx); its service's, that alone, when due. Jobs that end go to
// done. With drain, the call running goes on to its end, and none begins.
static void plugslotstep(PlugSlot *s, Arena scratch, i64 now, b32 drain,
                         PlugDone *done, void *ctx)
{
    Plugin *p     = s->p;
    b32     main  = s->role == PR_MAIN;
    b32     serve = s->role == PR_SERVICE;
    if (plugheld(p)) {
        return;  // a call stopped for the user holds it
    }
    plugpoints(p);
    if (s->toend) {
        plugendcall(s, done, ctx);
    }

    // The call running: past its deadline, cancelled; asleep, awoken.
    // None of its time passes while the user is asked (plugpause).
    if (s->phase!=PH_NONE && s->deadline && now>=s->deadline && !s->cancel && !s->paused) {
        pluglate(s, done, ctx);
    }
    if (s->wait.kind==PW_SLEEP && !s->wait.done && now>=s->wait.until) {
        plugwaitdone(s, 0);
    } else if (s->wait.kind==PW_NET && !s->wait.done && s->wait.until &&
               now>=s->wait.until) {
        plugwaitdone(s, PLUG_ETIMEOUT);  // a read's own time is over
    }
    b32 quiet = serve && s->cancel;  // its requests end with it, as unsaid
    for (i32 k = 0; k<PLUG_HANDLES && s->phase!=PH_NONE && !s->paused && !quiet; k++) {
        PlugHttp *h = &s->http[k];
        if (h->id && !h->ended && h->deadline && now>=h->deadline) {
            plughttpfail(p, h, PLUG_ETIMEOUT, Str(" took too long, so it is stopped"));
            if (s->wait.kind==PW_HTTP && s->wait.job==k+1 && !s->wait.done) {
                plugwaitdone(s, PLUG_ETIMEOUT);
            }
        }
    }

    PlugRun run = {};
    if (!s->inst) {
        b32 work = drain ? 0 :
                   main  ? p->eager || p->head || plugrecnext(p) :
                   serve ? plugservenow(p, scratch, now) : s->job!=0;
        if (!work || (main && plugreading(p) && now<p->dbg->readby)) {
            return;  // made when work comes
        }
        p->eager   = main ? 0 : p->eager;
        p->svbegan = serve ? now : p->svbegan;
        run = plugstart(s, &scratch, now);
        if (!s->inst && main) {
            plugfail(p, run.why);
            return;
        } else if (!s->inst && serve) {
            Str why = concat(&scratch, "its instance failed to start: ", run.why);
            plugserved(s, scratch, now, why, 0, 1);
            return;
        } else if (!s->inst) {
            Str why = concat(&scratch, "a worker failed to start: ", run.why);
            plugworkerbroke(s, scratch, why, done, ctx);
            return;
        }
    } else if (s->ended) {
        s->ended = 0;  // the user saw it trap
        run = {-1, clone(&scratch, Str{s->why, s->whylen})};
    } else if (s->phase != PH_NONE) {
        if (s->wait.kind && !s->wait.done) {
            return;  // it waits
        }
        run = plugresume(s, &scratch, s->need);
    } else if (drain) {
        return;
    } else {
        run.status = 1;  // idle: the next call, if any
    }

    for (;;) {
        // A throw that nothing catches stops as it is thrown (plughook),
        // but may have to pay for its exception yet: no code runs until
        // the call ends, so end it now, for the stop to say why
        while (!run.status && p->halt.slot==s && p->halt.kind==HALT_TRAP) {
            run = plugresume(s, &scratch, s->need);
        }
        if (!run.status) {
            return;  // goes on at a later step
        } else if (p->halt.slot == s) {
            plugended(s, run.why);  // it trapped: over once the user goes on
            return;
        }
        switch (s->phase) {
        case PH_START:
        case PH_INITIALIZE:
        case PH_INIT: {
            Str what = s->phase==PH_START      ? Str("its start function")
                     : s->phase==PH_INITIALIZE ? Str("its _initialize")
                     :                           Str("its prospero_init");
            s->initfuel += s->callfuel;
            s->initbusy += s->busy;
            s->callfuel  = s->busy = 0;  // as a step without a call spends
            if (s->cancel || run.status<0) {
                Str why = s->late ? Str("it took too long")
                        : run.status<0 ? run.why : Str("it was cancelled");
                if (main) {
                    plugbroke(s, scratch, what, why);
                } else if (serve) {
                    p->svbegan = now;  // it never ran, however long this took
                    why = concat(&scratch, concat(&scratch, what, " failed: "), why);
                    plugserved(s, scratch, now, why, 0, 1);
                } else {
                    why = concat(&scratch, concat(&scratch, "a worker's ", cuthead(what, 4)),
                                 concat(&scratch, " failed: ", why));
                    plugworkerbroke(s, scratch, why, done, ctx);
                }
                return;
            } else if (s->phase == PH_START) {
                s->phase = PH_INITIALIZE;
                run = plughas(s, "_initialize")
                    ? plugcall(s, &scratch, "_initialize", 0, p->conf.fuel*PLUG_INITTIMES,
                               s->deadline)
                    : PlugRun{1, {}};
                continue;
            } else if (s->phase == PH_INITIALIZE) {
                s->phase  = PH_INIT;
                s->result = {};
                if (plughas(s, "prospero_init")) {
                    Arena a = scratch;
                    plugsetinput(s, pluginitinput(s, &a));
                    run = plugcall(s, &scratch, "prospero_init", 1,
                                   p->conf.fuel*PLUG_INITTIMES, s->deadline);
                } else {
                    run = {1, {}};
                }
                continue;
            } else if (s->result.as.i32) {
                Str why = plugreply(s).len ? plugreply(s) : Str("it gave no reason");
                if (main) {
                    why = concat(&scratch, "its prospero_init declined: ", why);
                    plugdiscard(s);
                    plugfail(p, why);
                } else if (serve) {
                    p->svbegan = now;
                    why = concat(&scratch, "its prospero_init declined as the service: ", why);
                    plugserved(s, scratch, now, why, 0, 1);
                } else {
                    why = concat(&scratch, "its prospero_init declined as a worker: ", why);
                    plugworkerbroke(s, scratch, why, done, ctx);
                }
                return;
            }
            s->phase    = PH_NONE;
            s->deadline = 0;
            plughttpend(s);
            if (!s->ready) {
                s->ready  = 1;
                s->idle   = now;
                p->begun |= main;
                plugnews(p);
                Buf b(&scratch, 96);
                print(&b, main  ? Str("ready: initializing spent ") :
                          serve ? Str("its service's instance is ready: initializing spent ")
                                : Str("a worker is ready: initializing spent "));
                printmfuel(&b, s->initfuel);
                print(&b, " of fuel in ");
                printms(&b, s->initbusy);
                if (!serve || !p->svfails) {  // not at each try of one that fails
                    pluglog(p, PLOG_HOST, finish(&b));
                }
            }
            continue;
        }

        case PH_NONE:
            if (!s->ready || drain) {
                return;
            } else if (serve) {
                if (!plugservenow(p, scratch, now)) {
                    return;
                } else if (!p->svsaid) {
                    p->svsaid = 1;
                    pluglog(p, PLOG_HOST, "its service is called from now on, again and again");
                }
                p->svbegan = now;
                p->svtool  = 0;
                s->phase   = PH_SERVICE;
                plugsetinput(s, plugservinput(&scratch, p->os));
                run = plugcall(s, &scratch, "prospero_service", 1, p->conf.fuel,
                               now + p->conf.tooltimeout);
                continue;
            } else if (!main) {
                PlugJob *j = s->job;
                if (!j) {
                    return;
                }
                Str fn = plugjobfn(j->kind);
                if (!plughas(s, fn)) {
                    PlugResult r = plugfailure(concat(&scratch, "it exports no ", fn));
                    s->job  = 0;
                    s->idle = now;
                    plugfinish(p, j, &r, done, ctx);
                    return;
                }
                i64 by = j->deadline ? j->deadline : now + p->conf.tooltimeout;
                s->jobkind = j->kind;
                s->phase   = PH_JOB;
                plugsetinput(s, j->input, j->body);
                run = plugcall(s, &scratch, fn, 1, p->conf.fuel, by);
                continue;
            } else if (p->head) {
                PlugJob *j  = plugpop(p);
                i64      by = j->deadline ? j->deadline : now + p->conf.timeout;
                Str      fn = plugjobfn(j->kind);
                if (!plughas(s, fn)) {
                    PlugResult r = plugfailure(concat(&scratch, "it exports no ", fn));
                    plugfinish(p, j, &r, done, ctx);
                    return;  // one job a step
                }
                s->job     = j;
                s->jobkind = j->kind;
                s->phase   = PH_JOB;
                plugsetinput(s, j->input, j->body);
                run = plugcall(s, &scratch, fn, 1, p->conf.fuel, by);
                continue;
            } else if (plugrecnext(p)) {
                s->phase = PH_RECORD;
                plugrecinput(s);
                run = plugcall(s, &scratch, "prospero_on_record", 1, p->conf.fuel,
                               now + p->conf.timeout);
                continue;
            }
            return;

        case PH_JOB: {
            PlugJob   *j = s->job;
            PlugResult r = {};
            s->job      = 0;
            s->phase    = PH_NONE;
            s->deadline = 0;
            plughttpend(s);
            if (main && !(j && j->own)) {
                p->ran     += 1;
                p->ranfuel += s->callfuel;
                p->ranbusy += s->busy;
            } else if (!main) {
                s->idle = now;
            }
            i64 fuel = s->callfuel;
            i64 busy = s->busy;
            if (run.status < 0) {
                Str why = concat(&scratch, main                 ? Str("a call failed: ") :
                                           s->jobkind==PJ_SKILL ? Str("a skill's call failed: ")
                                                                : Str("a tool call failed: "),
                                 run.why);
                r.verdict = PLUG_ASK;
                r.why     = run.why;
                plugcrash(s, scratch, why);
            } else if (s->jobkind == PJ_JUDGE) {
                r = plugverdict(s, &scratch);
            } else {
                r = plugcoded(s, &scratch);
            }
            s->cancel = s->late = 0;
            r.fuel = fuel;
            r.busy = busy;
            if (j) {
                plugfinish(p, j, &r, done, ctx);
            }
            return;  // one job a step
        }

        case PH_RECORD:
            s->phase    = PH_NONE;
            s->deadline = 0;
            plughttpend(s);
            p->recsgot++;
            p->recsfailed += run.status<0 || s->cancel;
            s->cancel = s->late = 0;
            if (run.status < 0) {
                Str why = concat(&scratch, "a call failed: ", run.why);
                plugcrash(s, scratch, why);
            }
            return;  // one record a step

        case PH_SERVICE: {
            // Once cancelled, it is called again whatever it returns
            i32 ms  = run.status<0 || s->cancel ? 0 : s->result.as.i32;
            Str why = run.status>=0 ? ms<0 ? plugservewhy(s, &scratch, ms) : Str{} :
                      s->late       ? concat(&scratch, "at its time limit, ", run.why) : run.why;
            s->phase    = PH_NONE;
            s->deadline = 0;
            plughttpend(s);
            s->cancel = s->late = 0;
            plugserved(s, scratch, now, why, ms, run.status<0);
            return;  // one call a step
        }

        case PH_FINI:
            return;  // plugfini's, never stepped
        }
    }
}

// A step of each instance: first the jobs whose time passed as they
// waited, then the main instance's step, and then the workers', each
// given a tool call waiting when it is free (a ready one first, else
// one made for it), and let go when idle long enough, and its service's.
// With drain, the calls running go on to their ends, and none begins.
static void plugstepx(Plugin *p, Arena scratch, i64 now, b32 drain, PlugDone *done, void *ctx)
{
    b32 fetching = p->state == PLUGIN_FETCHING;
    if (p->state!=PLUGIN_ON && !fetching) {
        plugflush(p, p->problem.len ? p->problem : Str("the plugin is off"), done, ctx);
        plugrecdrop(p);
        for (i32 i = 1; i < PLUG_SLOTS; i++) {
            plugdiscard(&p->slots[i]);  // their calls for no one
        }
        plugserveend(p);
        return;
    }

    // Jobs whose time passed while they waited end at once
    if (plugheld(p)) {
        return;
    }
    b32 timed = !plugdebugged(p);
    for (PlugJob **pp = &p->head; *pp;) {
        PlugJob *j = *pp;
        if (!timed || !j->deadline || now<j->deadline) {
            pp = &j->next;
            continue;
        }
        *pp = j->next;
        p->njobs--;
        plugretail(p);
        PlugResult r = plugfailure(fetching
            ? concat(&scratch, "its module didn't come in time from ", p->conf.from)
            : Str("it didn't answer in time: calls before it held it"));
        r.late = 1;
        plugfinish(p, j, &r, done, ctx);
    }
    for (PlugJob **pp = &p->thead; *pp;) {
        PlugJob *j = *pp;
        if (!timed || !j->deadline || now<j->deadline) {
            pp = &j->next;
            continue;
        }
        *pp = j->next;
        p->ntjobs--;
        p->ttail = 0;
        for (PlugJob *t = p->thead; t; t = t->next) {
            p->ttail = t;
        }
        PlugResult r = plugfailure(fetching
            ? concat(&scratch, "its module didn't come in time from ", p->conf.from)
            : Str("it didn't start in time: its other tool calls held its workers"));
        r.late = 1;
        plugfinish(p, j, &r, done, ctx);
    }
    if (fetching) {
        return;  // the rest wait for the module
    }
    for (i32 i = 1; i < PLUG_SERVICE; i++) {
        PlugSlot *w = &p->slots[i];
        PlugJob  *j = w->job;
        if (j && w->phase!=PH_JOB && timed && j->deadline && now>=j->deadline) {
            PlugResult r = plugfailure("it didn't start in time: its worker was "
                                       "still initializing");
            r.late = 1;
            w->job = 0;
            plugfinish(p, j, &r, done, ctx);
        }
    }

    plugslotstep(&p->slots[0], scratch, now, drain, done, ctx);
    if (p->state != PLUGIN_ON) {
        return;  // it failed: everything ends at its next step
    }

    for (i32 pass = 0; !drain && pass<2; pass++) {
        for (i32 i = 1; i<PLUG_SERVICE && p->thead; i++) {
            PlugSlot *w = &p->slots[i];
            if (!w->job && w->phase==PH_NONE && (pass ? !w->inst : w->ready) &&
                    plugmaygive(p)) {
                w->job = plugtoolpop(p);
            }
        }
    }
    for (i32 i = 1; i < PLUG_SERVICE; i++) {
        PlugSlot *w = &p->slots[i];
        plugslotstep(w, scratch, now, drain, done, ctx);
        if (!drain && w->ready && w->phase==PH_NONE && !w->job && now-w->idle>=PLUG_IDLE &&
                !plugheld(p)) {
            pluglog(p, PLOG_HOST, "a worker idle for a minute is let go");
            plugfini(w, scratch);
        }
    }
    plugslotstep(&p->slots[PLUG_SERVICE], scratch, now, drain, done, ctx);
}

static void plugstep(Plugin *p, Arena scratch, i64 now, PlugDone *done, void *ctx)
{
    plugstepx(p, scratch, now, 0, done, ctx);
}

// Whether a call runs in one of its first n instances: in any, or with
// PLUG_SERVICE, one that isn't its service's.
static b32 plugcalling(Plugin *p, i32 n = PLUG_SLOTS)
{
    b32 r = 0;
    for (i32 i = 0; i < n; i++) {
        r |= p->slots[i].inst && p->slots[i].phase!=PH_NONE;
    }
    return r;
}

// The calls running cancelled, and run to their ends at once:
// cancelled, they can't wait, and they have little fuel left. A
// judgment one was making asks about its call, and a tool call fails,
// since what a cancelled call returns goes to no one. Its service is
// called no more.
static void plugdrain(Plugin *p, Arena scratch, PlugDone *done, void *ctx)
{
    p->begun = 0;
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        PlugSlot *s = &p->slots[i];
        if (!s->inst || s->phase==PH_NONE) {
            continue;
        } else if (s->job) {
            PlugJob   *j = s->job;
            PlugResult r = plugfailure("the plugin was unloaded");
            s->job = 0;
            plugfinish(p, j, &r, done, ctx);
        }
        plugcancel(s, i<PLUG_SERVICE ? Str("unloading: the call running is cancelled")
                                     : Str("unloading: its service is stopped"));
    }
    for (i32 i = 0; i<1000 && plugcalling(p); i++) {
        plugstepx(p, scratch, os_ticks(p->os), 1, done, ctx);
    }
}


// Life

// A plugin by name, with nothing loaded, or null if there isn't the
// memory. All it has until it loads is its own arena.
static Plugin *plugnew(Os *os, Str name)
{
    Region *r = os_reserve(os, PLUG_PERM);
    if (!r) {
        return 0;
    }
    Arena   a = newarena(r);
    Plugin *p = alloc<Plugin>(&a);
    p->os         = os;
    p->region     = r;
    p->name       = clone(&a, name);
    p->lines      = alloc<PlugLine>(&a, PLUG_LINES);
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        p->slots[i].p    = p;
        p->slots[i].role = !i ? PR_MAIN : i<PLUG_SERVICE ? PR_WORKER : PR_SERVICE;
    }
    p->slots[0].reply = allocbytes(&a, PLUG_REPLYMAX);
    p->logfd      = -1;
    p->svlock     = -1;
    p->perm       = a;
    return p;
}

// A folder's path as the path rules compare it: normalized, and empty
// unless absolute.
static Str plugdir(Arena *a, Str dir)
{
    return pathroot(dir, HOST_WINDOWS) ? normpath(a, dir, dir, HOST_WINDOWS) : Str{};
}

// Its settings, copied, and its log file started over.
static void plugconfigure(Plugin *p, Arena scratch, PlugConf *c)
{
    p->conf = {};
    p->conf.path    = clone(&p->perm, c->path);
    p->conf.config  = clone(&p->perm, c->config);
    p->conf.datadir = plugdir(&p->perm, c->datadir);
    p->conf.logpath = clone(&p->perm, c->logpath);
    p->conf.lockpath  = clone(&p->perm, c->lockpath);
    p->conf.lockevery = c->lockevery;
    for (iz i = 0; i < c->read.len; i++) {
        Str d = plugdir(&p->perm, c->read[i]);
        p->conf.read = d.len ? push(&p->perm, p->conf.read, d) : p->conf.read;
    }
    for (iz i = 0; i < c->write.len; i++) {
        Str d = plugdir(&p->perm, c->write[i]);
        p->conf.write = d.len ? push(&p->perm, p->conf.write, d) : p->conf.write;
    }
    for (iz i = 0; i < c->hosts.len; i++) {
        p->conf.hosts = push(&p->perm, p->conf.hosts, clone(&p->perm, c->hosts[i]));
    }
    p->conf.secretset = 0;
    for (iz i = 0; i<c->secretnames.len && i<PLUG_SECRETS; i++) {
        Str v = i<c->secretvalues.len ? c->secretvalues[i] : Str{};
        p->conf.secretnames  = push(&p->perm, p->conf.secretnames, clone(&p->perm, c->secretnames[i]));
        p->conf.secretvalues = push(&p->perm, p->conf.secretvalues, clone(&p->perm, v));
        p->conf.secretset   |= (u32)(v.len>0 || (c->secretset>>i & 1)) << i;
    }
    p->conf.sha      = clone(&p->perm, c->sha);
    p->conf.from     = clone(&p->perm, c->from);
    p->conf.manifest = c->manifest.data ? clone(&p->perm, c->manifest) : Str{};
    p->conf.judge    = c->judge;
    p->conf.observe  = c->observe;
    p->conf.net      = c->net;
    p->conf.fuel    = c->fuel>0 ? c->fuel : 1;
    p->conf.timeout = c->timeout>0 ? c->timeout : 1;
    p->conf.tooltimeout = c->tooltimeout>0 ? c->tooltimeout : 120*(i64)PLUG_TICKS;
    p->conf.memory  = c->memory;
    p->conf.enabled = c->enabled;
    p->conf.debug   = c->debug;
    if (p->logfd >= 0) {
        os_logclose(p->os, p->logfd);
        p->logfd = -1;
    }
    p->logbytes = 0;
    if (c->logpath.len) {
        p->logfd = os_logopen(p->os, scratch, c->logpath);
        if (p->logfd >= 0) {
            os_logtrunc(p->os, p->logfd, 0);
        }
    }
}

// prospero_fini, if the instance is ready and idle, on a small budget
// at once, its imports that wait refused (PROSPERO_EBADCALL); then the
// instance goes.
static void plugfini(PlugSlot *s, Arena scratch)
{
    if (s->inst && s->ready && s->phase==PH_NONE &&
            plughas(s, "prospero_fini")) {
        plugsetinput(s, {});
        s->phase = PH_FINI;
        PlugRun run = plugcall(s, &scratch, "prospero_fini", 0, PLUG_FINIFUEL, 0);
        while (!run.status) {
            run = plugresume(s, &scratch, s->need);
        }
        if (run.status < 0) {
            Str why = concat(&scratch, "its prospero_fini failed: ", run.why);
            plugcrash(s, scratch, why);
        }
    }
    plugdiscard(s);
}

static void plugfree(Plugin *p);

// Unload: the calls running cancelled and ended, fini in each instance,
// every job failed and record dropped, the module let go, and before it
// one loading to replace it.
static void plugunload(Plugin *p, Arena scratch, PlugDone *done, void *ctx)
{
    if (p->succ) {
        plugfree(p->succ);  // first, lest its stop hold p
        p->succ = 0;
    }
    if (p->module) {
        plugdrain(p, scratch, done, ctx);
        for (i32 i = 0; i < PLUG_SLOTS; i++) {
            plugfini(&p->slots[i], scratch);
        }
        pluglog(p, PLOG_HOST, "unloaded");
    }
    plugserveend(p);
    plugflush(p, "the plugin was unloaded", done, ctx);
    plugrecdrop(p);
    plugdrop(p);
    p->state = PLUGIN_OFF;
}

// Release everything: unload it first.
static void plugfree(Plugin *p)
{
    if (p->succ) {
        plugdrop(p->succ);
        plugfree(p->succ);
        p->succ = 0;
    }
    plugdrop(p);
    plugserveend(p);
    if (p->logfd >= 0) {
        os_logclose(p->os, p->logfd);
    }
    Os *os = p->os;
    if (p->ringregion) {
        os_release(os, p->ringregion);
    }
    for (i32 i = 0; i < PLUG_SLOTS; i++) {
        if (p->slots[i].job) {
            os_release(os, p->slots[i].job->region);
        }
    }
    while (p->head) {
        os_release(os, plugpop(p)->region);
    }
    while (p->thead) {
        os_release(os, plugtoolpop(p)->region);
    }
    os_release(os, p->region);  // p with it
}

// Load a new module or settings beside the loaded plugin p, which goes
// on judging until the successor is ready (plugsucceed), so that a
// replaced module that doesn't load leaves the last good one working.
// Its lines go to p's log.
static void plugtry(Plugin *p, Arena scratch, PlugConf *c)
{
    if (p->succ) {
        pluglog(p, PLOG_HOST, "the new module loading before is let go");
        plugdrop(p->succ);
        plugfree(p->succ);
        p->succ = 0;
    }
    Plugin *s = plugnew(p->os, p->name);
    if (!s) {
        p->problem = "there isn't the memory to load its new module or settings; still "
                     "running the previous ones";
        pluglog(p, PLOG_HOST, p->problem);
        return;
    }
    PlugConf sc = *c;
    s->fs  = p->fs;
    s->net = p->net;
    s->dbg = p->dbg;
    sc.logpath = {};  // p's
    s->logto   = p;
    p->succ    = s;
    plugconfigure(s, scratch, &sc);
    pluglog(p, PLOG_HOST, "a new module or settings: loading them, while "
                          "the previous ones go on judging");
    plugload(s, scratch);
}

// A delivered plugin's module fetched: loaded in place of the wait, the
// calls waiting kept for it, but judgments it turns out not to make,
// which pass, and records it doesn't take, which go. One that doesn't
// load fails them all at its next step, as its problem says.
static b32 plugfetched(Plugin *p, Arena scratch, PlugDone *done, void *ctx)
{
    if (!plugload(p, scratch)) {
        return 0;
    }
    for (PlugJob **pp = &p->head; *pp;) {
        PlugJob *j = *pp;
        if (j->kind!=PJ_JUDGE || p->hasjudge) {
            pp = &j->next;
            continue;
        }
        *pp = j->next;
        p->njobs--;
        plugretail(p);
        PlugResult r = {};
        r.verdict = PLUG_PASS;
        plugfinish(p, j, &r, done, ctx);
    }
    if (!p->hasrecord) {
        p->rcount = p->rfirst = 0;  // never its: not dropped
        p->rtail  = 0;
    }
    return 1;
}

// Whether p is idle, for its successor to take its place. Debugged, it
// is let finish its tool calls too.
static b32 plugyields(Plugin *p)
{
    b32 r = !p->head && p->slots[0].phase==PH_NONE;
    for (i32 i = 1; i<PLUG_SERVICE && (p->conf.debug || p->succ->conf.debug); i++) {
        r &= p->slots[i].phase != PH_JOB;
    }
    return r;
}

// When p's successor next needs a step: as plugdue, and once it is
// ready, at once when p is idle, to take p's place.
static i64 plugsuccdue(Plugin *p)
{
    Plugin *s = p->succ;
    if (!s) {
        return -1;
    } else if (s->state != PLUGIN_ON) {
        return 0;  // failed: dropped at once
    } else if (plugheld(p) || plugheld(s)) {
        return -1;
    } else if (!s->slots[0].ready || s->slots[0].phase!=PH_NONE) {
        return plugdue(s);
    }
    return plugyields(p) ? 0 : -1;
}

// The records waiting for p, queued for its successor s instead, as s
// takes them, with their dropped counts.
static void plugrecmove(Plugin *s, Plugin *p)
{
    for (; p->rcount; p->rcount--) {
        PlugRec *r = &p->recs[p->rfirst];
        p->rfirst    = (i32)((p->rfirst + 1) % PLUG_RECORDS);
        s->rdropped += r->dropped;
        if (plugtakesrec(s, r->ev)) {
            plugrecord(s, r->ev, {p->ring + r->off%PLUG_RECRING, r->len});
        }
    }
    s->rdropped += p->rdropped;
    p->rdropped  = 0;
}

// A step of p's successor, and its end. Failed, it is dropped, p going
// on with its problem saying so; ready, once p is idle, it takes p's
// place, with p's log, counts and records waiting, and p is unloaded
// and released.
// Returns the plugin now in p's place, in p's place in the list.
static Plugin *plugsucceed(Plugin *p, Arena scratch, i64 now, PlugDone *done, void *ctx)
{
    Plugin *s = p->succ;
    if (s->state==PLUGIN_ON && (!s->slots[0].ready || s->slots[0].phase!=PH_NONE) &&
            plugdue(s)>=0) {
        plugstep(s, scratch, now, done, ctx);  // no jobs: none come to it
    }
    if (s->state != PLUGIN_ON) {
        Str why = concat(&scratch, "the new module doesn't load: ", s->problem);
        if (p->state == PLUGIN_ON) {
            p->problem = clone(&p->perm, concat(&scratch, why, "; still running the previous one"));
            pluglog(p, PLOG_HOST, p->problem);
        } else {
            pluglog(p, PLOG_HOST, why);  // p's own problem stays, as true
        }
        p->succ = 0;
        plugdrop(s);
        plugfree(s);
        plugnews(p);
        return p;
    } else if (!s->slots[0].ready || s->slots[0].phase!=PH_NONE || !plugyields(p) ||
               plugheld(p)) {
        return p;
    }

    // Its tool calls: those waiting go to s, as do those whose workers
    // were starting; those running fail, cancelled as p is unloaded
    while (p->thead) {
        plugtoolpush(s, plugtoolpop(p));
    }
    for (i32 i = 1; i < PLUG_SERVICE; i++) {
        PlugSlot *w = &p->slots[i];
        PlugJob  *j = w->job;
        if (!j) {
            continue;
        }
        w->job = 0;
        if (w->phase != PH_JOB) {
            plugtoolpush(s, j);
        } else {
            PlugResult r = plugfailure("the plugin was reloaded while the call ran");
            plugfinish(p, j, &r, done, ctx);
        }
    }

    copybytes(s->lines, p->lines, (iz)sizeof(PlugLine)*PLUG_LINES);
    s->seq       = p->seq;
    s->second    = p->second;
    s->persecond = p->persecond;
    s->dropped   = p->dropped;
    s->logfd     = p->logfd;
    s->logbytes  = p->logbytes;
    s->judged    = p->judged;
    s->failed    = p->failed;
    s->coded     = p->coded;
    s->codedfailed = p->codedfailed;
    s->tooled    = p->tooled;
    s->toolfailed = p->toolfailed;
    s->skilled   = p->skilled;
    s->skillfailed = p->skillfailed;
    s->ran       = p->ran;
    s->ranfuel   = p->ranfuel;
    s->ranbusy   = p->ranbusy;
    s->recsgot     = p->recsgot;
    s->recsfailed  = p->recsfailed;
    s->recsdropped = p->recsdropped;
    s->svcalls   = p->svcalls;
    s->svfailed  = p->svfailed;
    s->svtold    = p->svtold;
    if (s->hasservice && s->conf.lockpath==p->conf.lockpath) {
        // Its service goes on here: p's is stopped as p is unloaded
        s->svlock   = p->svlock;
        s->svlockat = p->svlockat;
        s->svelse   = p->svelse;
        p->svlock   = -1;
    }
    plugrecmove(s, p);
    s->sum       = p->sum;
    s->conf.logpath = clone(&s->perm, p->conf.logpath);
    s->next  = p->next;
    s->logto = 0;
    p->succ  = 0;
    p->logfd = -1;
    p->logto = s;  // its fini's lines
    pluglog(s, PLOG_HOST, "the new module or settings are ready: they "
                          "replace the previous ones");
    plugunload(p, scratch, done, ctx);
    p->logto = 0;
    plugfree(p);
    plugnews(s);
    return s;
}

// What the call in an instance waits for, or null for nothing.
static Str plugwaits(PlugSlot *s)
{
    if (s->phase==PH_NONE || !s->wait.kind || s->wait.done) {
        return {};
    }
    return s->wait.kind==PW_SLEEP ? Str("sleep")
         : s->wait.kind==PW_HTTP  ? Str("http")
         : s->wait.kind==PW_NET   ? Str("connection")
         : s->wait.kind==PW_AGENT ? Str("agent") : Str("file");
}

// How its service goes: its call running, and what that waits for, else
// when the next is due (epoch ms), or that another engine calls it; its
// counts, and why the latest calls failed, in a row (fails).
static void putservice(JsonOut *w, Plugin *p)
{
    PlugSlot *v  = &p->slots[PLUG_SERVICE];
    b32       on = v->phase != PH_NONE;
    putobject(w);
    putstrkey(w, "state", on                         ? Str("running") :
                          p->state!=PLUGIN_ON        ? Str("off")     :
                          !p->conf.lockpath.len      ? Str("off")     :
                          p->svelse                  ? Str("elsewhere") : Str("pausing"));
    if (on && plugwaits(v).len) {
        putstrkey(w, "waiting", plugwaits(v));
    } else if (!on && p->svlock>=0) {
        i64 left = p->svdue - os_ticks(p->os);
        putintkey(w, "left", (left>0 ? left : 0) / (PLUG_TICKS/1000));  // ms
    }
    putintkey(w, "calls", p->svcalls);
    putintkey(w, "failed", p->svfailed);
    putintkey(w, "fails", p->svfails);
    putstrkey(w, "why", Str{p->svwhy, p->svwhylen});
    putintkey(w, "notices", p->svtold);
    putend(w);
}

static void putpaths(JsonOut *w, Str key, Slice<Str> paths)
{
    putkey(w, key);
    putarray(w);
    for (iz i = 0; i < paths.len; i++) {
        putstr(w, paths[i]);
    }
    putend(w);
}

// Its status, as the plugins command replies: name, path, state,
// problem, the tools it judges (every one: null), counts, the search
// kinds its manifest offers and its codec calls' counts (null without
// both codec handlers), its workers and the calls they run and that
// wait for one (null without either's handler), the tools it offers and
// their calls' counts (null without prospero_tool), the skills it offers
// and theirs (null without prospero_skill), its service (putservice;
// null without prospero_service), its folders, the hosts a delivered
// one's requests may reach (empty for the user's own, which reach any),
// the names of its secrets that are set, the imports it uses that wait, its records (null if it takes none), what its main
// instance's call waits for (null for nothing), its log's path, and its
// lines after since.
static void putplugin(JsonOut *w, Plugin *p, i64 since)
{
    putobject(w);
    putstrkey(w, "name", p->name);
    putstrkey(w, "path", p->conf.path);
    putstrkey(w, "state", plugstates[p->state]);
    putstrkey(w, "problem", p->problem);
    if (p->conf.from.len) {
        putstrkey(w, "from", p->conf.from);  // delivered by that computer
    }
    putintkey(w, "ready", p->slots[0].ready);
    putkey(w, "tool_calls");
    b32 known = p->state==PLUGIN_ON || p->state==PLUGIN_FETCHING;
    if (known && (!p->alltools || !p->hasjudge)) {
        putarray(w);
        for (iz i = 0; p->hasjudge && i<p->tools.len; i++) {
            putstr(w, p->tools[i]);
        }
        putend(w);
    } else {
        putnull(w);
    }
    putintkey(w, "judged", p->judged);
    putintkey(w, "failed", p->failed);
    putintkey(w, "ran", p->ran);          // computed, of judged and coded
    putintkey(w, "fuel", p->ranfuel);     // their fuel, summed
    putintkey(w, "busy", p->ranbusy);     // and os_ticks (us) computing
    putpaths(w, "searches", p->kinds);
    putkey(w, "codec");
    if (p->hassearch) {
        putobject(w);
        putintkey(w, "calls", p->coded);
        putintkey(w, "failed", p->codedfailed);
        putend(w);
    } else {
        putnull(w);
    }
    i32 running = 0;
    i32 workers = 0;
    for (i32 i = 1; i < PLUG_SERVICE; i++) {
        running += p->slots[i].job != 0;
        workers += p->slots[i].inst != 0;
    }
    putkey(w, "work");
    if (p->hastool || p->hasskill) {
        putobject(w);
        putintkey(w, "running", running);
        putintkey(w, "queued", p->ntjobs);
        putintkey(w, "workers", workers);
        putend(w);
    } else {
        putnull(w);
    }
    putkey(w, "tools");
    if (p->hastool) {
        putobject(w);
        putpaths(w, "names", p->toolnames);
        putintkey(w, "calls", p->tooled);
        putintkey(w, "failed", p->toolfailed);
        putintkey(w, "running", running);  // again, for an older window
        putintkey(w, "queued", p->ntjobs);
        putintkey(w, "workers", workers);
        putend(w);
    } else {
        putnull(w);
    }
    putkey(w, "skills");
    if (p->hasskill) {
        putobject(w);
        putpaths(w, "names", p->skillnames);
        putintkey(w, "calls", p->skilled);
        putintkey(w, "failed", p->skillfailed);
        putend(w);
    } else {
        putnull(w);
    }
    putkey(w, "service");
    if (p->hasservice) {
        putservice(w, p);
    } else {
        putnull(w);
    }
    putstrkey(w, "folder", p->conf.datadir);
    putpaths(w, "read", p->conf.read);
    putpaths(w, "write", p->conf.write);
    putpaths(w, "hosts", p->conf.sha.len ? p->conf.hosts : Slice<Str>{});  // else any
    putkey(w, "secrets");
    putarray(w);
    for (iz i = 0; i < p->conf.secretnames.len; i++) {
        if (p->conf.secretset>>i & 1) {
            putstr(w, p->conf.secretnames[i]);
        }
    }
    putend(w);
    putkey(w, "uses");
    putarray(w);
    if (p->usesfiles) {
        putstr(w, "files");
    }
    if (p->usessleep) {
        putstr(w, "sleep");
    }
    if (p->usesnet) {
        putstr(w, "http");
    }
    if (p->usesconns) {
        putstr(w, "net");
    }
    if (p->usesagentfs) {
        putstr(w, "agent_files");
    }
    if (p->usesagentweb) {
        putstr(w, "agent_web");
    }
    if (p->usesnotify) {
        putstr(w, "notify");
    }
    if (p->usesjobs) {
        putstr(w, "jobs");
    }
    if (p->usescompact) {
        putstr(w, "compact");
    }
    if (p->usesdisplay) {
        putstr(w, "display");
    }
    if (p->useswasi) {
        putstr(w, "wasi");
    }
    putend(w);
    putkey(w, "records");
    if (recany(&p->recmask)) {
        putobject(w);
        putintkey(w, "delivered", p->recsgot);
        putintkey(w, "failed", p->recsfailed);
        putintkey(w, "dropped", p->recsdropped);
        putintkey(w, "queued", p->rcount);
        putend(w);
    } else {
        putnull(w);
    }
    putkey(w, "waiting");
    Str waits = plugwaits(&p->slots[0]);
    if (waits.len) {
        putstr(w, waits);
    } else {
        putnull(w);
    }
    putstrkey(w, "log", p->conf.logpath);
    putintkey(w, "seq", p->seq);
    putkey(w, "lines");
    putarray(w);
    i64 first = p->seq - PLUG_LINES + 1;
    first = first>since+1 ? first : since+1;
    first = first>1 ? first : 1;
    for (i64 s = first; s <= p->seq; s++) {
        PlugLine *l = &p->lines[s % PLUG_LINES];
        putobject(w);
        putintkey(w, "seq", l->seq);
        putintkey(w, "ts", l->ms);
        putstrkey(w, "level", ploglevels[l->level]);
        putstrkey(w, "text", Str{l->text, l->len});
        putend(w);
    }
    putend(w);
    putend(w);
}
