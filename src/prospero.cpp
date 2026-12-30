// prospero: a desktop coding harness for locally hosted and remote LLMs
//
// The program is the harness; the LLM driving it is the agent.
//
// Unity build: a platform layer (main_posix.cpp, main_win32.cpp,
// main_test.cpp) includes this file and implements the os_* API.
//   $ cmake -B build && cmake --build build && ctest --test-dir build
//
// This is free and unencumbered software released into the public domain.
#include "base.cpp"

#ifndef PROSPERO_VERSION
#  define PROSPERO_VERSION "0.0.0"
#endif

// What the build is of beyond its version, for people (--version,
// About), as " (v0.15.0-9-ga38cb70)", or "" for a release or without
// the build's describe.h (cmake/GitDescribe.cmake). Never compared, as
// PROSPERO_VERSION is, between programs.
#if __has_include("describe.h")
#  include "describe.h"
#endif
#ifndef PROSPERO_DESCRIBE
#  define PROSPERO_DESCRIBE ""
#endif

// The edition (CMakeLists.txt): the itch.io builds are plain Prospero,
// and source builds, as the GitHub releases, the Community Edition
#if PROSPERO_ITCH
#  define PROSPERO_TITLE "Prospero"
#else
#  define PROSPERO_TITLE "Prospero Community Edition"
#endif


// Platform API
//
// The platform does raw OS work only. Arena* parameters receive results;
// Arena by value is scratch the platform may use freely. Functions marked
// (M2) or (M3) are implemented by those milestones and may be undefined
// until then: declaring a static function without defining it is fine as
// long as nothing calls it.
//
// A path or name holding a null byte names nothing: os_stat gives
// STAT_MISSING, os_read READ_NOTFOUND, os_getenv null, os_logopen -1, and
// the rest fail.

struct Os;
struct Mailbox;
struct Proc;
struct Http;
struct Net;

// Mutex storage, initialized in place by os_lockinit and never moved.
struct Lock {
    alignas(8) u8 opaque[64];
};

// Auto-reset event: os_signal from any thread (and from a POSIX signal
// handler), coalescing until os_wait consumes it. One signal wakes at
// most one waiter.
struct Event {
    iz h[2];
};

enum {
    STAT_MISSING,
    STAT_FILE,
    STAT_DIR,
    STAT_OTHER,
    STAT_LINK,  // a link itself, which only os_lstat gives
};

struct Stat {
    i64 size;
    i64 mtime;  // Unix epoch milliseconds
    i32 type;
    b32 exec;   // POSIX: a file any may execute (git runs only those)
    i64 ctime;  // POSIX: as mtime, but also of its owner and mode
    u64 id;     // which file it is, on which disk, or 0 where that isn't known
};

struct Dirent {
    Dirent *next;
    Str     name;
    i64     size;
    i64     mtime;  // Unix epoch milliseconds
    b32     isdir;
    b32     link;   // a link itself, which only LIST_LINKS lists
    b32     other;  // a socket, a FIFO or a device, which only os_listlinks lists
};

// What os_list lists too, any of these.
enum : i32 {
    LIST_SOCKETS = 1 << 0,  // unix sockets
    LIST_LINKS   = 1 << 1,  // symlinks, not followed; Windows: junctions too
};

struct Listing {
    Dirent *head;
    iz      len;
    b32     ok;    // the directory could be read
    b32     more;  // entries past max were left out
};

enum {
    READ_OK,
    READ_NOTFOUND,
    READ_TOOBIG,
    READ_NOTFILE,
    READ_IO,
};

struct Read {
    Str data;  // null unless err is READ_OK
    i64 size;  // reported even when too big
    i32 err;
};

// A path to open as a check found it (guardpath): absolute, normalized,
// and with no link left on it (os_realpath). The calls that take one
// follow no link, whatever became of the path since: where one is met,
// the last part included, it is as if nothing were there. byname: no
// such path is known (one on the network, on Windows), so it is opened as
// any other.
struct Real {
    Str path;
    b32 byname;
};
// For the selftest: open them as where the system has no call that does
// it (Linux before 5.6, Windows before 10 1511), or again as it can.
static void    os_oldreal(Os *, b32 on);

// Reserve address space for a growable arena (newarena), with the Region
// header at its start, linked into the region list (regionlink) under
// the caller's file and line. Returns null on failure.
static Region *os_reserve(Os *, iz cap, char const *file = __builtin_FILE(),
                          i32 line = __builtin_LINE());
// Release a reservation and everything allocated in it.
static void    os_release(Os *, Region *);
// Commit the last n bytes of a reservation, [cap-n, cap), for one that
// grows down from its end (a plugin's GC heap), and count them, with its
// header's page, as its committed bytes. Returns 0 on failure. Such a region is released
// whole, never decommitted, and nothing commits it from its base.
static b32     os_committop(Region *, iz n);
// The process's memory, for the memory report: its commit charge
// (Windows only), and the private bytes it holds in memory (Task
// Manager's Memory, Linux's RssAnon, macOS's footprint). Either is -1
// where the system won't say.
struct MemStat {
    i64 commit;
    i64 resident;
};
static MemStat os_memstat(Os *, Arena scratch);
// Also: os_oom() and os_commit(), declared in base.cpp.

// Monotonic clock in microseconds, only for measuring intervals.
static i64     os_ticks(Os *);
// Current time in Unix epoch milliseconds.
static i64     os_time(Os *);
// Local time's offset from UTC, in seconds east, at an epoch time in
// milliseconds: the time zone's, with daylight saving then.
static i64     os_utcoffset(Os *, i64 ms);
// 64 bits from the operating system's entropy source.
static u64     os_random(Os *);
// A secret of len bytes, at most 256, from there. 0 if there is none to
// be had, when os_random makes do with something weaker.
static b32     os_randbytes(Os *, u8 *buf, iz len);

// Read a regular file of at most max bytes into the arena.
static Read    os_read(Os *, Arena *, Str path, iz max);
static Read    os_read(Os *, Arena *, Real, iz max);
// Replace a file atomically: write a temporary sibling, then rename it
// over the target.
static b32     os_write(Os *, Arena, Str path, Str data);
static b32     os_write(Os *, Arena, Real, Str data);
// The same, the file's permissions mode (POSIX), as 0600 for a private
// file or 0700 for a script; Windows leaves them to its directory.
static b32     os_writemode(Os *, Arena, Str path, Str data, i32 mode);
// A new file with data, never over one that exists: 1 when made, 0 when
// the path exists already, -1 on another failure, which leaves no file.
static i32     os_writenew(Os *, Arena, Str path, Str data);
static i32     os_writenew(Os *, Arena, Real, Str data);
// Create a directory and all its parents.
static b32     os_mkdirs(Os *, Arena, Str path);
static b32     os_mkdirs(Os *, Arena, Real);
// A directory that nobody but this user can enter, in one that is there:
// made, or closed to others if it is open to them. 0 if it can't be, as
// when it is another user's or a link. Windows leaves that to its parent.
static b32     os_mkprivate(Os *, Arena, Str path);
// List a directory, excluding "." and "..", symlinks, and special files.
// Folders and regular files, and what also names (LIST_*), but never
// devices or pipes. *part, if any, is set to whether the list may
// lack some: a folder that is there but could not be read to its end, or
// something in it that could not be looked at.
static Dirent *os_list(Os *, Arena *, Str path, i32 also = 0, b32 *part = 0);
static Dirent *os_list(Os *, Arena *, Real);
// List a directory for a person to pick from (path completion): as
// os_list, but symlinks are what they name, a link to a directory one
// too, only directories with dirs, and at most max entries, in no
// particular order. Broken links are left out. beat, if any, is called
// with ctx for each entry read, a heartbeat for a slow folder (fsbeat).
static Listing os_listall(Os *, Arena *, Str path, b32 dirs, iz max,
                          void (*beat)(void *) = 0, void *ctx = 0);
static Listing os_listall(Os *, Arena *, Real, b32 dirs, iz max,
                          void (*beat)(void *) = 0, void *ctx = 0);
// Type, size, and modification time of a path, following symlinks.
static Stat    os_stat(Os *, Arena, Str path);
static Stat    os_stat(Os *, Arena, Real);
// Rename a file, replacing any existing target.
static b32     os_rename(Os *, Arena, Str from, Str to);
// Delete a file.
static b32     os_remove(Os *, Arena, Str path);
static b32     os_remove(Os *, Arena, Real);
// Write to standard output (1) or standard error (2).
static b32     os_print(Os *, i32 fd, Str);
// Environment variable, or a null string if unset.
static Str     os_getenv(Os *, Arena *, Str name);
// Absolute path of the running executable. On Linux, after the binary
// is replaced, this names the replacement: exec /proc/self/exe to run
// this same binary again.
static Str     os_exepath(Os *, Arena *);
// What a process runs to start this executable again, as the reaper and
// `prospero --sandbox` do (POSIX: /proc/self/exe on Linux, which stays
// this binary even if replaced); empty where commands are never
// sandboxed (Windows).
static Str     os_self(Os *, Arena *);
// Whether a directory can be entered, as a process starting in it would.
static b32     os_canenter(Os *, Arena, Str dir);

// Listen at 127.0.0.1, on *port, or one the system picks (*port) when
// it's 0, on a thread of its own, for an HTTP request for path (at most
// 255 bytes), as a browser makes coming back from a sign-in: its target
// (path and query) is posted to mbox as a record of that type and id,
// and the browser told it may close the tab. After ms with none, the
// record is empty. 0 on failure.
static b32     os_loopback(Os *, Mailbox *, u32 type, u64 id, i32 ms, Str path, i32 *port);
// Start a detached thread running fn(arg). Returns 0 on failure.
static b32     os_thread(Os *, void (*fn)(void *), void *arg);
static void    os_lockinit(Lock *);
static void    os_lock(Lock *);
static void    os_unlock(Lock *);
// Returns 0 on failure.
static b32     os_eventinit(Event *);
static void    os_signal(Event *);
// Wait up to ms milliseconds (forever if negative). 1 if signaled.
static b32     os_wait(Event *, i32 ms);

// Append-only log files. Handles are -1 on failure.
static iz      os_logopen(Os *, Arena, Str path);  // creates if missing
static iz      os_logopen(Os *, Arena, Real);
static b32     os_logwrite(Os *, iz log, Str record);  // one write per record
static b32     os_logsync(Os *, iz log);  // flush to stable storage
static b32     os_logtrunc(Os *, iz log, i64 len);  // drop a torn tail
static void    os_logclose(Os *, iz log);
// Make the log readable by its owner only, as for one that holds what
// the user typed. Windows' per-user ACLs already are: there, nothing.
static b32     os_logprivate(Os *, iz log);

// (M2) Read up to max bytes of a regular file starting at off. The size
// is that of the whole file, and data is short only at its end.
static Read    os_readat(Os *, Arena *, Str path, i64 off, iz max);
static Read    os_readat(Os *, Arena *, Real, i64 off, iz max);
// (M2) The environment as "NAME=value" entries.
static Slice<Str> os_environ(Os *, Arena *);
// The environment this process started with, before a desktop-started
// window took its login shell's (macOS), for a login shell of its own:
// else os_environ's.
static Slice<Str> os_launchenv(Os *, Arena *);
// (M2) Read standard input: bytes read, 0 at its end, -1 on error.
static iz      os_stdin(Os *, u8 *buf, iz len);

// (M2) Records that processes and HTTP requests post to their mailbox,
// with the Spawn or HttpReq id. A payload starts with its integers,
// native-endian and unaligned, then any text.
enum : u32 {
    PROC_TAIL = 1,  // i64 total, then the latest output (4 KiB, <=20 Hz)
    PROC_LIMIT,     // i64 total: maxbytes reached, output no longer kept
    PROC_EXIT,      // i32 code, i32 signal (POSIX, else 0): it exited
    PROC_EOF,       // i64 total: every writer closed the output
    PROC_DATA,      // (M3) os_spawnio: standard output bytes, in order
    HTTP_HEAD,      // i32 status, then raw "Name: value\r\n" header lines
    HTTP_BODY,      // response body bytes, in order
    HTTP_DONE,      // i32 error (HTTP_OK or HTTP_E*), then a description
    CONN_NEW,       // (M5) os_listen: a Conn pointer, a connection made
    CONN_DATA,      // (M5) bytes a connection received, in order
    CONN_EOF,       // (M5) the connection's input ended or broke
    PROC_READY,     // (term) os_ptyspawn: output waits in the ring
    NET_UP,         // os_net: connected, with TLS if asked for; and again
                    // once os_nettls has begun it
    NET_DATA,       // bytes received, in order, within the room given
    NET_SENT,       // what os_netsend took is out
    NET_END,        // always last: i32 error (HTTP_OK or HTTP_E*), then a
                    // description
};

enum : i32 {
    HTTP_OK,
    HTTP_ECANCEL,   // os_httpcancel
    HTTP_ECONNECT,  // could not connect (includes TLS failures)
    HTTP_EIO,       // the connection failed after connecting
    HTTP_ETOOBIG,   // the response passed maxbytes
    HTTP_ETRUST,    // the server's certificate was refused: not trusted,
                    // expired, or for another name
    // A thin engine's relayed calls (relay.cpp), never the platform's
    HTTP_ELOST,     // the computer relaying it went, or a hop overflowed
    HTTP_ENOBASE,   // it has no base for the delta: send the body whole
};

// (M2) Child processes: null stdin, merged stdout and stderr pumped into
// outpath, in a kill-on-close job (Windows) or under a reaper (POSIX).
// Records: PROC_TAIL may be dropped when the mailbox is full; PROC_EXIT
// and PROC_EOF arrive exactly once each, in either order, and PROC_LIMIT
// at most once. A process that escapes and holds the output open delays
// PROC_EOF indefinitely, so callers bound their wait for it.
struct Spawn {
    Slice<Str> argv;
    Str        cmdline;   // Windows: used verbatim instead of quoting argv
    Slice<Str> wrap;      // Windows: what runs it (the sandbox's launcher),
                          // quoted before its line
    Str        cwd;
    Slice<Str> env;       // complete environment, "NAME=value"
    Str        outpath;   // receives merged output
    i64        maxbytes;  // output limit
    Mailbox   *mbox;      // receives process records
    u64        id;
    b32        breakaway; // Windows: its job lets processes leave it, as
                          // the programs the desktop helper starts do
    b32        holdin;    // Windows: input a pipe that sends nothing, held
                          // open until the Proc is freed, not NUL
    b32        stopevent; // Windows: a soft stop sets the named event
                          // Local\prospero-stop-PID, for a process with
                          // no console to send Ctrl+Break to (the
                          // sandbox's launcher, a GUI build's)
};
// Null on failure, explained by os_lasterr. The process is not waited
// for, and its records may arrive before this returns.
static Proc   *os_spawn(Os *, Spawn *, Arena scratch);
// Soft: asks the tree to stop, SIGTERM to the process group (POSIX) or
// CTRL_BREAK to the console process group (Windows), which a process
// may ignore. Hard: kills the whole tree, including on POSIX whatever
// left the group (the reaper's sweep), or terminates the job. Prompt:
// neither waits for the processes.
static void    os_kill(Os *, Proc *, b32 hard);
// Let a child that exited go, and what it left running with it, as a
// shell would (podman start's conmon, which holds its container up): on
// POSIX its reaper ends without a sweep, and the orphans pass to the
// system. Nothing on Windows, where the job closes with os_procfree as
// before. Prompt: it does not wait for the reaper.
static void    os_letgo(Os *, Proc *);
// Drop the caller's reference. Kills nothing by itself on POSIX, where
// the reaper lives on until os_kill or os_letgo, but on Windows closing
// the last reference closes the job, killing the tree.
static void    os_procfree(Os *, Proc *);

// (M2) HTTP requests, each on its own thread, posting records to mbox:
// HTTP_HEAD once if a response arrives, then HTTP_BODY, then always one
// HTTP_DONE. Body records wait for room in the mailbox. Redirects are
// not followed. No retries at this layer.
struct HttpReq {
    Str      method;
    Str      url;
    Str      headers;    // "Name: value\r\n" lines
    Str      body;
    i32      connectms;
    i32      readms;     // longest wait for data, 0 for no limit
    i64      maxbytes;   // response limit
    Mailbox *mbox;
    u64      id;
};
// Null on failure, explained by os_lasterr.
static Http   *os_http(Os *, HttpReq *, Arena scratch);
static void    os_httpcancel(Os *, Http *);  // any thread, prompt
static void    os_httpfree(Os *, Http *);
// Description of the last platform error on this thread.
static Str     os_lasterr(Os *, Arena *);

// A TCP connection, each on its own thread, posting records to mbox:
// NET_UP once it is there, NET_DATA and NET_SENT as they come, then
// always one NET_END. Its TLS is the platform's, which checks the
// server's certificate against host as os_http does. Nothing is retried,
// and no proxy is used. Records wait for room in the mailbox.
//
// NET_END's error is HTTP_OK where the server ended it, with TLS's
// goodbye if it has TLS; HTTP_EIO where it broke, or ended without that;
// HTTP_ECONNECT and HTTP_ETRUST while it connects, and as TLS begins.
struct NetReq {
    Str      host;       // a name, or an IP address, IPv6's without brackets
    i32      port;
    b32      tls;        // from the start
    i32      connectms;  // to connect in, and to begin TLS in, each
    i64      room;       // bytes of NET_DATA it may post before os_netroom
    Mailbox *mbox;
    u64      id;
};
// Null on failure, explained by os_lasterr. The calls below are the one
// owner's, prompt, and never wait for the network.
static Net    *os_net(Os *, NetReq *, Arena scratch);
// Begin TLS on one that is up without it, nothing being sent. Bytes that
// arrived before the handshake begins, whether posted since NET_UP or not
// yet read, end it (HTTP_EIO): those posted between this call and the
// second NET_UP came in the clear, and are the owner's to refuse too.
static void    os_nettls(Os *, Net *);
// Send bytes, which it copies: not again until NET_SENT.
static void    os_netsend(Os *, Net *, Str);
// No more is sent: TLS's goodbye if it has TLS, and TCP's end. It goes on
// receiving.
static void    os_netshut(Os *, Net *);
static void    os_netroom(Os *, Net *, i64 more);  // it may post so much more
// Say goodbye, if that can be done at once, close it and let it go. Its
// records may still arrive after.
static void    os_netclose(Os *, Net *);

// Open files, for plugins' WASI: read and written at offsets, from any
// thread, one call at a time for each. One removed or renamed since is
// still open, on Windows too. A handle is -1 for none.
enum : i32 {              // os_fileopen's how
    OF_READ   = 1 << 0,
    OF_WRITE  = 1 << 1,
    OF_CREATE = 1 << 2, // made if missing
    OF_NEW    = 1 << 3, // with OF_CREATE: made, never one that exists
    OF_TRUNC  = 1 << 4, // with OF_WRITE: emptied
};
enum : i32 {
    FILE_OK,
    FILE_ENOTFOUND,       // it, or its folder, is missing
    FILE_EEXIST,
    FILE_ETYPE,           // a folder, a link, or no regular file
    FILE_EDENIED,         // by the system
    FILE_ENOTEMPTY,       // a folder that is not empty
    FILE_EIO,
};
struct FileOpen {
    iz  fd;
    i32 err;
};
static FileOpen os_fileopen(Os *, Arena, Real, i32 how);
// Bytes read at off, short only at the end, or -1.
static iz      os_fileread(Os *, iz fd, i64 off, u8 *buf, iz len);
// All of it written at off, or at the end as it is then for -1.
static b32     os_filewrite(Os *, iz fd, i64 off, Str);
static Stat    os_filestat(Os *, iz fd);           // STAT_MISSING on failure
static b32     os_filesize(Os *, iz fd, i64 len);  // cut or grown with zeros
static b32     os_filesync(Os *, iz fd);           // flush to stable storage
static void    os_fileclose(Os *, iz fd);

// Links as themselves: of the path, the last part alone may be one, and
// it is what they act on, never what it leads to (Windows: symlinks and
// junctions). The rest return FILE_*.
static Stat    os_lstat(Os *, Arena, Real);
static Str     os_readlink(Os *, Arena *, Real);    // null if it is none
static i32     os_unlink(Os *, Arena, Real);        // a file or a link
static i32     os_rmdir(Os *, Arena, Real);         // an empty folder
// Over an existing file or link, or a folder over an empty one.
static i32     os_rename(Os *, Arena, Real from, Real to);
// As os_listall, but a link is listed as one (Dirent.link), wherever it
// leads and if it leads nowhere, and what is neither file nor folder is
// listed too (Dirent.other; Windows has none).
static Listing os_listlinks(Os *, Arena *, Real, iz max, void (*beat)(void *) = 0,
                            void *ctx = 0);

// (M3) Absolute path with every symlink resolved (Windows: links and
// junctions, where the system can tell; else only made absolute). Null
// if missing, including a link to something missing.
static Str     os_realpath(Os *, Arena *, Str path);
// The target of a symbolic link, as the link holds it (relative to the
// link's folder unless absolute), or null if path is not a link. Windows:
// always null, its links being left to os_realpath.
static Str     os_readlink(Os *, Arena *, Str path);
// (M3) Does a link along an absolute path lead off this computer's
// disks: on Windows to a UNC path, a device or a pipe, through a symlink
// or junction, or past too many links to tell? Told without opening a
// link's target, as os_stat and os_realpath would. Never elsewhere: a
// stat there does not open what it reaches.
static b32     os_linkfar(Os *, Arena, Str path);
// (M3) Is a part of an absolute path from byte from on (each part ending
// at a separator there or at its end) a symlink, or on Windows a
// junction or other link? Told part by part without following any link,
// so nothing a link names is touched; a part missing ends the walk (0).
// For checks nobody asked for (inline code), which take no link at all.
static b32     os_haslink(Os *, Arena, Str path, iz from);
// The mount point of the network or FUSE file system (NFS, SMB, sshfs,
// a mapped drive) that holds an absolute path, else empty: on a local
// disk, or not known. Told from the mount table alone (Linux's
// mountinfo, macOS's getfsstat without waiting, Windows' DOS device
// names), never by touching the share, so it answers while the share
// hangs. autofs is passed over for the mount beneath it. Windows
// answers "X:/" or "//host/share/".
static Str     os_farmount(Os *, Arena *, Str path);

// This user's ids as UID:GID on Linux, for a container whose root would
// be root here (ctruser); null elsewhere.
static Str     os_hostids(Os *, Arena *);

// (M3) A child to talk to (the engine as a subprocess, later ssh), set
// up like os_spawn but with pipes for standard input and output. Its
// output arrives as PROC_DATA records, which wait for room in the
// mailbox and are never dropped, then PROC_EOF; standard error goes to
// outpath, or nowhere if empty; maxbytes is unused. PROC_EXIT arrives
// as with os_spawn.
static Proc   *os_spawnio(Os *, Spawn *, Arena scratch);
// (M3) Queue bytes for the child's standard input, written in order by
// a thread of the platform's, so this never waits on the child. A null
// string closes its input once everything before it is written, as does
// os_procfree. Returns 0 if the input is closed or broken (the child
// stopped reading), or too much is queued already.
static b32     os_procwrite(Os *, Proc *, Str);
// (term) A child on a pseudo-terminal, a shell for a terminal tab. It
// runs under a reaper as with os_spawn, but leads a session of its own,
// the terminal its controlling one and its standard descriptors, every
// signal at its default. Output fills a ring of ring bytes, and a full
// ring stops reading it, holding the child back in time. PROC_READY,
// which waits for room in the mailbox, says output arrived while none
// was waiting to be told of: take it with os_ptypeek and os_ptytake
// until the ring is empty, which alone re-arms PROC_READY. PROC_EOF
// comes once nothing holds the terminal, or once the child exited and
// 200 ms passed with nothing to read, whatever it left holding it
// (bytes may still wait in the ring). PROC_EXIT as with os_spawn.
// os_procwrite types input, and a null string does nothing. Closing is
// a hang-up: os_procfree closes the terminal, dropping input not yet
// written, and the kernel sends the child SIGHUP. Then os_letgo lets
// its reaper end once the child exits, leaving what ignored the hang-up
// (nohup) to the system, or os_kill (hard) sweeps the tree.
struct PtySize {
    i32 cols;
    i32 rows;
    i32 xpx;   // the whole grid in pixels, 0 if unknown
    i32 ypx;
};
// Null on failure, explained by os_lasterr.
static Proc   *os_ptyspawn(Os *, Spawn *, PtySize, iz ring, Arena scratch);
// Output in the ring from off bytes past the oldest, perhaps not all of
// it, valid until os_ptytake; empty when there is none, re-arming
// PROC_READY. So output may be sent ahead and kept until acknowledged.
static Str     os_ptypeek(Os *, Proc *, iz off);
static void    os_ptytake(Os *, Proc *, iz len);  // drop len peeked bytes
// The kernel tells the foreground programs (SIGWINCH). 0 on failure.
static b32     os_ptyresize(Os *, Proc *, PtySize);
// Whether a program other than the child runs in the foreground, as when
// a shell runs a command.
static b32     os_ptybusy(Os *, Proc *);
// Whether os_ptyspawn can work here: on Windows, from 10 version 1809.
static b32     os_ptyable(Os *);
// How the terminal reads typing now, as its foreground program set it:
// a password's way (lines, no echo), a shell's (lines, echoed), raw (a
// line editor, a full-screen program), or unknown (ConPTY hides it).
enum { PTY_UNKNOWN, PTY_RAW, PTY_ECHO, PTY_SECRET };
static i32     os_ptymode(Os *, Proc *);
#if defined(_WIN32)
enum { PTY_MAC = 0, PTY_LINUX = 0 };
#elif defined(__APPLE__)
enum { PTY_MAC = 1, PTY_LINUX = 0 };
#elif defined(__linux__)
enum { PTY_MAC = 0, PTY_LINUX = 1 };
#else
enum { PTY_MAC = 0, PTY_LINUX = 0 };
#endif

// A program started apart from this one, to outlive it, as a terminal
// window is: neither waited for nor killed with it, its output nowhere,
// in its own session (POSIX) or console (Windows). argv[0] is found on
// env's PATH. Returns 0 on failure, explained by os_lasterr. On Windows
// only: cmdline, if not empty, is the command line verbatim, argv[0]
// its program; window 0 runs it with no console (CREATE_NO_WINDOW).
static b32     os_launch(Os *, Arena scratch, Slice<Str> argv, Str cwd, Slice<Str> env,
                         Str cmdline = {}, b32 window = 1);

// (M3) Session locks: an exclusive lock on a file, created if missing,
// held until os_unlockfile or until the process ends, by any means. The
// handle is -1 if another process holds it, or the file cannot be had.
// os_lockheld tests without taking it, and the lock taken in a race with
// such a test is waited for briefly, so that a test never makes a lock
// fail.
static iz      os_lockfile(Os *, Arena, Str path);
static iz      os_lockfile(Os *, Arena, Real);
static void    os_unlockfile(Os *, iz lock);
static b32     os_lockheld(Os *, Arena, Str path);

static void    os_busy(Os *, i32 state);

// (M5) Local endpoints: byte streams between processes of one user on
// one machine, an AF_UNIX socket (POSIX) or a named pipe (Windows) that
// nobody else may reach, nor anyone over the network. A connection works
// as os_spawnio's child does: what it receives arrives as CONN_DATA
// records, which wait for room in the mailbox and are never dropped,
// then one CONN_EOF, and os_connwrite queues bytes that a thread of the
// platform's writes in order, so that the caller never waits.
struct Conn;
struct Listener;
// Where the host of a state directory listens, under the given name,
// with the place made ready: a socket in its run directory, which only
// the owner may enter (through a short link in /tmp where that path is
// too long for a socket), or a pipe name for this user and directory.
// Null on failure, explained by os_lasterr.
static Str       os_endpoint(Os *, Arena *, Str statedir, Str name);
// Listen at an endpoint that no live process holds. Each connection made
// to it is posted as a CONN_NEW record whose payload is the Conn pointer,
// with a fresh id that its CONN_DATA and CONN_EOF records then carry.
// The caller owns a reference to each. Null on failure, explained by
// os_lasterr, as when another process holds the endpoint.
static Listener *os_listen(Os *, Arena scratch, Str endpoint, Mailbox *);
// Stop listening, and free the endpoint for another process.
static void      os_unlisten(Os *, Listener *);
// Connect to an endpoint, with records carrying id. Null if nobody
// listens there, or on failure (os_lasterr).
static Conn     *os_connect(Os *, Arena scratch, Str endpoint, Mailbox *, u64 id);
// Whether a process listens at the endpoint: connect, and hang up.
static b32       os_listening(Os *, Arena scratch, Str endpoint);
// Queue bytes for the connection, as os_procwrite: a null string ends
// the output once the queue is written. Returns 0 if the output is
// closed or broken, or too much is queued already.
static b32       os_connwrite(Os *, Conn *, Str);
// Break the connection at once, dropping whatever is queued, and drop
// the caller's reference. Its CONN_EOF follows, if not posted already.
static void      os_connclose(Os *, Conn *);
// Listen on a port of 127.0.0.1 and of ::1, where there is IPv6, which
// every program on this computer may connect to, but nobody over the
// network. It has all of the port or none, so that no other program gets
// what is sent to "localhost". Nor may another connect from the port to
// one that is just connecting to it, or the two would be connected
// (TCP's simultaneous open). And it isn't had where another program has
// a socket or a connection at it still. On POSIX one that was closed
// counts too for as long as the system keeps it, a minute or more, but
// for those of this function: they leave nothing at the port, whether
// they are closed or their process is killed.
//
// Its connections come as os_listen's do, with ids from first+1 on, and
// may end one way at a time: after CONN_EOF, what is queued is written
// still. The peer may not be told of the end, though (a null string to
// os_connwrite): it has to know by what it reads that this was all, and
// then closes the connection. One that is closed here may be reset, and
// what the peer hasn't read by then lost. At most this many are taken at
// once, counting those closed but not freed yet, and others wait until
// there is room.
//
// The lock (os_lockfile), or -1, is the listener's from then on. It lets
// go of it once neither itself nor a connection of its own is at the port
// any more, a moment after the last was closed. Null on failure, explained
// by os_lasterr, with *used set if that is as another program has the
// port: then the lock is the caller's still.
//
// With addr it listens for other computers too: at that IPv4 address of
// this one, or at each that it has or will have (LISTEN_ANY). It is no
// failure if this one doesn't have the address now: the listener looks
// every few seconds, and takes it up once it does.
enum : u32 { LISTEN_ANY = 0xffffffff };
static Listener *os_listenport(Os *, i32 port, iz lock, Mailbox *, u64 first, i32 most,
                               b32 *used, u32 addr);
// Whether another program turned out to have the port at an address that
// came later. It pokes the mailbox then, and the listener is to be closed.
static b32       os_listenused(Os *, Listener *);
// The IPv4 address of the other computer that a port's connection came
// from, or 0 if it came from this one, by whichever of its addresses.
static u32       os_connfar(Os *, Conn *);
// This computer's IPv4 address on its network, rather than on a VPN, or 0
// without one. And whether an IPv4 address is one of this computer's.
static u32       os_lanaddr(Os *);
static b32       os_addrours(Os *, u32 addr);
// The bytes for a port's connection that its peer's system hasn't taken
// yet, or where that can't be told (Windows), this one's.
static iz        os_connqueued(Os *, Conn *);

// (M5) Start a program detached from this process and from whatever
// would stop it with this one: in a session of its own between two
// forks (POSIX), or with no console, in a process group of its own and
// outside any job (Windows). Its input and output are null, and its
// errors are appended to errpath. Should this process's job forbid
// breaking away (an ssh session's), it starts in the job, attached. The
// pid is 0 on failure, explained by os_lasterr.
struct Detached {
    i32 pid;
    b32 attached;  // still in this process's job, and ending with it
};
static Detached  os_detach(Os *, Arena scratch, Slice<Str> argv, Str cwd, Str errpath);
// Whether the process pid, one os_detach started, still runs.
static b32       os_pidalive(Os *, i32 pid);
// Whether this launch came from a terminal whose prompt may be waiting
// for it: its standard error a terminal (POSIX), or none given, with
// the parent at a console (Windows, where a console's prompt gives a
// GUI program no standard handles: busybox sh waits for it, cmd not),
// attached to that console then, for this launch's messages.
static b32       os_fromterminal(Os *);
// (M5) This process's id.
static i32       os_pid(Os *);
// The computer's name, as the system gives it, or null.
static Str       os_hostname(Os *, Arena *);
// (M7) Post a record of the given type to the mailbox whenever this
// process is asked to quit: SIGTERM, SIGINT or SIGHUP (POSIX), or its
// console's Ctrl+C, Ctrl+Break or closing (Windows). Call it before
// starting any thread, so that every thread leaves those to it. Returns
// 0 on failure.
static b32       os_onquit(Os *, Mailbox *, u32 type);
// macOS: the pid of the process responsible for pid, which TCC charges
// with its privacy access: its own for an app, else what started it, as
// Terminal. 0 elsewhere, or if unknown. (The selftest checks reapers by
// it: see reap.cpp.)
static i32       os_responsible(Os *, i32 pid);

// (M8) Remove a file or a directory tree, never through a link: a
// symlink, or on Windows a junction or any other reparse point, is
// removed itself and never entered, so that nothing outside the tree is
// touched. Read-only files and directories go too. What is gone already,
// or goes meanwhile (another remover's), counts as removed. Returns 0 if
// anything is left.
static b32       os_removetree(Os *, Arena scratch, Str path);
// (M8) Copy a regular file, not through a link, to a new file. Returns
// 0 on failure, the target then gone, or if it existed already.
static b32       os_copyfile(Os *, Arena scratch, Str from, Str to);
// (M8) The directory for sessions' scratch directories, made if missing:
// prospero-EUID in $TMPDIR (if absolute) or /tmp, this user's alone
// (mode 0700) and no link; on Windows, prospero in GetTempPathW's. Null
// on failure, explained by os_lasterr.
static Str       os_scratchdir(Os *, Arena *);
// (M8) The system's temporary directories: $TMPDIR (if absolute), on
// macOS the user's own (DARWIN_USER_TEMP_DIR) if another, and /tmp, or
// GetTempPathW's on Windows, without a trailing separator.
static Slice<Str> os_tempdirs(Os *, Arena *);
// (M8) Whether the agent's commands can be sandboxed here (sandbox.cpp),
// and by what: the backend, a detail for the guard, or why not. macOS
// asks Seatbelt in place. Linux tries bubblewrap (bwrap, its path, else
// the system's), running it on itself, else Landlock; Windows, none.
struct SandboxProbe;
static SandboxProbe os_sandboxprobe(Os *, Arena *, Str bwrap);

// (M1) GUI builds: wake the GUI loop from any thread, coalesced.
static void    os_wake(Os *);
#if PROSPERO_GUI
// The platform owns the window, the renderer and the event loop. The
// core (app.cpp) decides when to draw (sched.cpp) and what (ui.cpp).
// The platform calls back into the core: gui_input after giving an
// input event to ImGui, gui_wake after clearing the wake flag,
// gui_force for resizes and exposes, gui_scale for DPI changes,
// gui_minimized, gui_modal around OS modal loops, gui_frame to draw
// from inside them, gui_systheme with the system's theme preference
// (dark or light) as the window opens and whenever it changes, and
// gui_close when the user asks to close the window or quit, which the
// core may decline: the window stays until os_guiclose. gui_tray tells
// of a pick from the tray icon's menu (TRAY_*), gui_placed of the
// window moved, resized, maximized or restored (WinGeom, below), and
// gui_drop of a file dropped on the window, by its path, at a point in
// ImGui's units if the platform knows it, or opened in the application
// as a whole (macOS: Finder, the Dock, open -a), the files of one drop
// one after another at one point, gui_droptext of text dropped on the
// window where the platform could not refuse it first, gui_dragover of
// a drag over the window and of its leaving, which answers whether a
// drop there would be refused, and
// gui_toasted and gui_toastfail of a desktop notification clicked or
// refused (os_guitoast). gui_preedit tells of an input method's
// composition as it changes (ime.cpp), and gui_composing whether one is
// under way, so its keys are kept from ImGui.
struct Gui;
static void    gui_preedit(Gui *, Str text, i32 start, i32 count);
static b32     gui_composing(Gui *);
// Open the main window with ImGui's platform and renderer backends, or
// open it again after os_guished. Returns 0 on failure.
static b32     os_guiopen(Os *, Gui *, Arena scratch, Str title);
// Wait up to us microseconds (forever if negative) for an event, then
// dispatch every pending one. Returns 0 if the window is gone.
static b32     os_guiwait(Os *, i64 us);
// Begin a frame in the backends, before ImGui::NewFrame.
static void    os_guinewframe(Os *);
// Render the frame's draw data over the clear color (packed as IM_COL32)
// and present it; or, when not presenting, only apply its texture
// updates.
static void    os_guipresent(Os *, b32 present, u32 clear);
// The display's refresh period in microseconds.
static i64     os_guirefresh(Os *);
// The OS's key repeat, as the user set it: seconds from a key's press to
// its first repeat, and between repeats.
static void    os_guikeyrepeat(Os *, f32 *delay, f32 *interval);
// Bring the window back for the user: restored if minimized, and raised
// unless scripted (it would take the user's focus).
static void    os_guiraise(Os *);
// (M9) A launcher's activation token (Wayland's XDG_ACTIVATION_TOKEN),
// for the window that os_guiopen opens next to take the focus with.
// Ignored elsewhere.
static void    os_guitoken(Os *, Str token);
// (M9) Let another process take the foreground: this one, launched in
// front, hands off to that one's window (Windows). A no-op elsewhere.
static void    os_guiletfront(Os *, i64 pid);
// Make the window's frame (its title bar) dark or light to match the
// theme, where the platform can: Windows 10 1809 and later, and macOS.
// Returns 0 where it cannot, and before the window exists.
static b32     os_guitheme(Os *, b32 dark);
// Map a file read-only, whole, its pages read as they are touched: the
// system's fonts, which may be tens of megabytes. Empty on failure.
static Str     os_guimap(Os *, Arena scratch, Str path);
static void    os_guiunmap(Os *, Str);
// For the built-in model's pool of workers (builtin.cpp): this
// computer's physical performance cores, the ones a busy worker each
// should have (Apple's P cores, Intel's P cores), at least 1.
static i32     os_guicores(Os *, Arena scratch);
// Physical memory in bytes, or 0 if unknown.
static i64     os_guiram(Os *);
// Bytes this user may still write on the volume holding path, or -1 if
// unknown.
static i64     os_guidiskfree(Os *, Arena scratch, Str path);
// Called by a worker thread computing for the user, which the system
// must not slow to save power (Windows' EcoQoS). Elsewhere nothing.
static void    os_guithreadfast(Os *);
// While on, the process works for the user even with its window hidden:
// macOS keeps App Nap away, Windows its power throttling. From one
// thread at a time; on and off are not counted.
static void    os_guibusy(Os *, b32 on);
// While on, the system does not sleep for want of input, though the
// display may ([ui] keep_awake): macOS's NSProcessInfo activity,
// Windows' SetThreadExecutionState, a Linux desktop's portal Inhibit
// (logind's idle inhibitor without one). Called from the GUI's thread,
// on and off by turns. Returns why it cannot, else empty; a failure
// found later, on Linux, comes back as gui_awakefail, why a literal.
static Str     os_guiawake(Os *, b32 on);
// Whether an arm64 processor has the dot product instructions (ARMv8.2
// DotProd), which the built-in model's kernels need. Not asked on x86.
static b32     os_guiarmdot(Os *);
// A font file of the system's, and its face: by index, or in a
// collection by PostScript name when psname is set (app.cpp, sysfonts).
struct FontFile {
    Str path;
    Str psname;
    i32 index;
};
// The system's fonts for Chinese, Japanese and Korean, in the order the
// user's languages want them: candidates, which the caller checks by
// their character maps. It may run programs (fc-match), so not on the
// window's thread; statedir is where their errors go.
static Slice<FontFile> os_guifonts(Os *, Arena *, Arena scratch, Str statedir);
// Spell checking, by the system's own checker, its dictionaries and the
// user's own words, which other programs share: NSSpellChecker on macOS,
// ISpellChecker on Windows 8 and later, Enchant (libenchant) on Linux.
// From the GUI's thread only. os_spellopen opens it for langs, tags
// separated by ';' (en_US;fr), each taken as is or by its language
// alone, or for the user's own languages when empty, and returns those
// opened, ';' separated: empty where there is no checker, or none of
// them. A word is spelled right if any of them takes it, and its
// guesses are theirs together, best first. Learning a word adds it to
// the user's own dictionary.
static Str        os_spellopen(Os *, Arena *, Arena scratch, Str langs);
static b32        os_spellok(Os *, Arena scratch, Str word);
static Slice<Str> os_spellguess(Os *, Arena *, Arena scratch, Str word, i32 max);
static void       os_spelllearn(Os *, Arena scratch, Str word);
static void       os_spellclose(Os *);
// Close the window, and everything with it.
static void    os_guiclose(Os *);
// (M5) Shed the window and its renderer, keeping the event loop, which
// os_guiwait goes on running, wakes included, for the tray icon and
// until os_guiopen opens a window again or os_guiclose ends it all.
static void    os_guished(Os *);
// (M5) A tray icon (Windows' notification area, macOS's menu bar, a
// Linux desktop's status notifier) with a menu of the TRAY_* items,
// and the tip shown over it. Returns 0 where there is none to be had.
enum {
    TRAY_OPEN,     // bring the window back
    TRAY_STOPALL,  // stop every session's work
    TRAY_QUIT,     // stop everything, and exit
    TRAY_SETTINGS, // not the tray's: macOS's application menu's Settings...
    TRAY_CLOSEKEY, // nor this: macOS's Window menu's Close (Cmd+W)
};
static b32     os_trayopen(Os *, Str tip);
static void    os_trayclose(Os *);
// Desktop notifications (toasts): macOS's Notification Center (only as
// Prospero.app, asking the user's leave once, in os_guitoastprep),
// Windows' notification area (a balloon, which Windows 10 and later show
// as a toast, from an icon there while one is out), and a Linux
// desktop's org.freedesktop.Notifications. A toast of id, the core's,
// replaces any earlier one of that id, and alerts again; os_guiuntoast
// withdraws it. Returns 0 if none can be shown now. A click on one comes
// back through the event loop as gui_toasted, and a refusal found later,
// as the user's turning them off, as gui_toastfail (id -1 for all).
// The scripted checklist shows none, but with PROSPERO_TEST_TOAST.
// os_guitoastprep, as the window opens, says why none can be, if so.
static Str     os_guitoastprep(Os *, Arena *);
static b32     os_guitoast(Os *, Arena scratch, i32 id, Str title, Str body);
static void    os_guiuntoast(Os *, i32 id);
// Ask for the user's attention without a toast, as a toast refused
// does: the taskbar button flashes, the Dock's icon bounces, or the
// window is marked urgent. FLASH_CANCEL stops it.
enum {
    FLASH_CANCEL,
    FLASH_BRIEFLY,
    FLASH_UNTILFOCUSED,
};
static void    os_guiflash(Os *, i32 how);
// Whether the window has the keyboard focus, and is not minimized.
static b32     os_guifocused(Os *);
// The code point an ImGuiKey's key types under the current keyboard
// layout, with Shift if shift and with AltGr if held, else 0: what a
// terminal's Ctrl and Alt chords send, which bring no text. Asked
// afresh each press, so a layout switch counts at once.
static u32     os_guikeycp(Os *, i32 imguikey, b32 shift);
// Drop any half-typed composition, such as a dead key pressed as part
// of a chord the app took.
static void    os_guiimereset(Os *);
// Whether AltGr is held where the platform tells it apart from Ctrl+Alt
// (ImGui sees neither Ctrl nor Alt from it there).
static b32     os_guialtgr(Os *);

// Synthetic input for the scripted checklist (gui --drive), posted to
// the window's own event queue so that it takes the path real input
// takes. Coordinates are in ImGui's units; GEV_RESIZE resizes the window
// to x by y.
enum {
    GEV_MOVE,
    GEV_BUTTON,  // button 0 left, 1 right, 2 middle, 3 back (X1), 4 forward (X2)
    GEV_WHEEL,   // y notches, positive up
    GEV_KEY,     // key GKEY_*, with ctrl held if set
    GEV_TEXT,
    GEV_RESIZE,
    GEV_MODALSIZE,  // a modal resize: Win32 by keyboard, x steps wider;
                    // SDL as x of the exposes a live resize sends
    GEV_DPI,        // Win32: the window moved to a monitor of x DPI
    GEV_CLOSE,      // the user asks to close the window
    GEV_MINIMIZE,   // the window is minimized
    GEV_SYSTHEME,   // the system's theme turns dark (x 1) or light (x 0),
                    // or back to what it really is (x -1)
    GEV_TRAY,       // the tray icon's menu item x (TRAY_*) is picked,
                    // tray or not, window or not
    GEV_DROP,       // files are dropped on the window together, their
                    // paths the text, each ending in a NUL (len counts
                    // them all), at x, y if down is set, else at no
                    // known point
    GEV_TOAST,      // toast x is clicked (y 0), or was refused (y 1),
                    // shown or not, by the platform's own path
    GEV_FLAGPASTE,  // macOS: Cmd+V as dictation apps post it, Cmd in V's
                    // flags alone, through AppKit; out, SDL's modifiers
                    // (KEY_*) in x after the press and y after the
                    // release, or x -1 where there is no such path
    GEV_CLIPRACE,   // macOS: the window becomes key again and again while
                    // another process changes the pasteboard, a private
                    // one, as fast as it can; out, x the times it became
                    // key and y the pasteboard's changes seen, or x -1
                    // where there is no such path
    GEV_CLIPOWN,    // macOS, hands off: down 0 marks the change counts of
                    // the checklist's own pasteboard and the real one;
                    // down 1 gives in x and y how far each moved since,
                    // or x -1 where there is no own pasteboard
    GEV_DRAG,       // a drag over the window, as the platform's own drags
                    // come: button 0 leaves, 1 is over, 2 drops; key 1
                    // holds the words text, else the paths text as for
                    // GEV_DROP; at x, y if down is set, else over the
                    // title bar. Out, x 1 if the platform was told to
                    // take it, 0 to refuse it, -1 where it says nothing
    GEV_EDITING,    // an input method's composition is the text, its
                    // clause code points [x, x+y) (gui_preedit); empty
                    // ends it; out, x -1 where there is no such path
    GEV_NSTEXT,     // macOS: the text sent to the window's text input as
                    // Dictation sends it (NSTextInputClient): x 0 inserted,
                    // 1 marked, 2 unmarked, 3 each query asked once, 4
                    // text input as it was before the first, 5 the window
                    // and its view asked their role (NSAccessibility); out,
                    // x -1 where there is no such path, -2 if text input
                    // has no responder (5: no view)
};
enum {
    GKEY_TAB,
    GKEY_CTRL,
    GKEY_ESCAPE,
    GKEY_ENTER,
    GKEY_C,
    GKEY_SHIFT,
    GKEY_A,
    GKEY_END,
    GKEY_CMD,    // macOS's Cmd (SDL only: elsewhere the core sends Ctrl)
    GKEY_EQUAL,
    GKEY_MINUS,
    GKEY_0,
    GKEY_F,
    GKEY_G,
    GKEY_T,
    GKEY_R,
    GKEY_UP,
    GKEY_DOWN,
    GKEY_V,
    GKEY_B,
    GKEY_2,
    GKEY_COMMA,
    GKEY_S,
    GKEY_GRAVE,  // ` (the Terminal pane's Ctrl+`)
    GKEY_BACKSPACE,
    GKEY_LEFT,
    GKEY_D,
    GKEY_K,
    GKEY_O,
    GKEY_W,
    GKEY_F3,
    GKEY_F10,    // Shift+F10: the keyboard's item's context menu
    GKEY_Z,
    GKEY_RIGHT,
    GKEY_LBRACKET,
    GKEY_RBRACKET,
    GKEY_L,
    GKEY_F1,     // Help
    GKEY_DELETE, // forward delete (the Sessions pane's picks to the Trash)
    GKEY_F5,     // F5 to F11, but F10: the debugger's
    GKEY_F6,
    GKEY_F9,
    GKEY_F11,
};
struct GuiEvent {
    i32 kind;
    f32 x, y;
    i32 button;
    b32 down;
    i32 key;
    b32 ctrl;   // held with the key
    b32 shift;
    b32 alt;    // Option on macOS
    b32 cmd;    // macOS's Cmd held (SDL only)
    Str text;   // null-terminated, and must outlive the event's dispatch
};
static void    os_guiinject(Os *, GuiEvent *);

// (M8) Window geometry, in the platform's screen coordinates: SDL's
// (points on macOS) for the window's client area, Win32's pixels for
// its frame. The box is the window's when not maximized, which max
// says it is. The core keeps the latest in its settings, as gui_placed
// tells of changes, and os_guiopen opens the window there, fitted to
// the displays as they are then (place.cpp).
struct WinBox {
    i32 x, y, w, h;
};
struct WinGeom {
    WinBox box;
    b32    max;
    b32    ok;   // known: else the platform's own place and size
    b32    full; // full screen (SDL only), over max and box
};
// The displays' usable rectangles (without menu bars, docks and task
// bars), the primary first. Returns how many, at most max.
static i32     os_guidisplays(Os *, WinBox *, i32 max);
// The open window's geometry now.
static WinGeom os_guiwhere(Os *);
// Move the open window to a geometry, fitted as os_guiopen fits it.
static void    os_guiplace(Os *, WinGeom);
// (M8) Ask where to save a file, in the platform's own dialog, which
// never holds up the loop: the window goes on drawing while it is up.
// The path chosen, or an empty one if cancelled, comes to the mailbox
// as a record of the type with id, posted from whatever thread has the
// answer. The dialog has the title, and suggests the file name. Returns
// 0 if no dialog can be shown, when nothing is posted. A dialog that
// turns out not to be shown after all, as on Linux with no desktop
// portal, answers with a lone NUL byte, which no path can be; the open
// dialogs below too.
static b32     os_guisave(Os *, Arena scratch, Str title, Str name, Mailbox *,
                          u32 type, u64 id);
// (M9) Ask which file to open, of a kind (OPEN_*), likewise: the path
// chosen, or an empty one if cancelled, posted to the mailbox as a
// record of the type with id. Returns 0 if no dialog can be shown.
enum : i32 {
    OPEN_LOG,    // a session's raw log (*.jsonl)
    OPEN_ATTACH, // a file to attach: any, or an image (*.png, *.jpg, ...)
};
static b32     os_guiopenfile(Os *, Arena scratch, Str title, i32 kind,
                              Mailbox *, u32 type, u64 id);
// Ask which directory, likewise, the dialog starting in the directory
// at, if not null.
static b32     os_guiopendir(Os *, Arena scratch, Str title, Str at,
                             Mailbox *, u32 type, u64 id);
// Post a record of the type, with no data, whenever the installed WSL
// distros may have changed (Windows): 0 where that can't be watched.
static b32     os_guiwslwatch(Os *, Arena *perm, Mailbox *, u32 type);
// An image the clipboard holds, to attach, as its bytes in a (PNG, JPEG,
// GIF, WebP or BMP), else a file it holds (a file manager's copy) as its
// path; both null if neither.
struct ClipImage {
    Str data;
    Str path;
};
static ClipImage os_guiclipimage(Os *, Arena *);
// Put a PNG on the clipboard, as an image (the checklist's paste).
// Returns 0 on failure.
static b32     os_guiclipput(Os *, Arena scratch, Str png);
// (M8) Show a directory in the platform's file manager: Finder,
// Explorer, or whatever opens directories. Returns 0 on failure.
static b32     os_guireveal(Os *, Arena scratch, Str dir);
// Show a file in the platform's file manager, selected in its directory:
// Finder, Explorer, or what answers org.freedesktop.FileManager1, else
// its directory as os_guireveal shows it. Returns 0 on failure, where
// the platform knows of it before the file manager takes over.
static b32     os_guishow(Os *, Arena scratch, Str file);
// Open a web page in the user's browser. Returns 0 on failure.
static b32     os_guiopenurl(Os *, Arena scratch, Str url);
// Open a file of this computer with the program the system opens it
// with, by its name: a browser for HTML (browse.cpp). Returns 0 on
// failure, where the platform knows of it before that program takes over.
static b32     os_guilaunch(Os *, Arena scratch, Str file);
// (M8) What the window system keeps from the window, as GUI_* flags.
// Wayland's compositor places windows, so a window neither knows nor
// sets its place, and cannot leave being minimized by itself
// (GUI_NOPLACE); it takes a new clipboard selection only with the serial
// of a real input event newer than the last one's, which no synthetic
// event has (GUI_NOSERIAL). What a drag over the window holds may be
// known only once it is dropped (GUI_NODRAGLOAD): Linux's drags never
// say, while macOS reads a drag's pasteboard and Windows its data
// object as it enters. The checklist allows for each.
enum : u32 {
    GUI_NOPLACE    = 1<<0,
    GUI_NOSERIAL   = 1<<1,
    GUI_NODRAGLOAD = 1<<2,
};
static u32     os_guilimits(Os *);
#endif


#include "json.cpp"
#include "memreport.cpp"  // after json.cpp
#include "sse.cpp"
#include "ini.cpp"
#include "web.cpp"
#include "mailbox.cpp"
#include "events.cpp"
#include "frame.cpp"
#include "provider.cpp"
#include "httpreq.cpp"  // after provider.cpp: Url
#include "anthropic.cpp"
#include "responses.cpp"  // after anthropic.cpp: anpartblock, anappend
#include "price.cpp"      // after provider.cpp: Price, Usage, EP_*
#include "edit.cpp"
#include "png.cpp"
#include "image.cpp"
#include "zip.cpp"    // after png.cpp and image.cpp: zcrc32, wuffsinflate
#include "pdf.cpp"    // after image.cpp: wuffsinflateto
#include "pdfenc.cpp" // after json.cpp: utf8strict
#include "pdfimage.cpp"  // after png.cpp and image.cpp: pngfit, imgdecode
#include "pdftext.cpp"   // after pdfimage.cpp
#include "delta.cpp"
#include "desktop.cpp"
#include "tools.cpp"
#include "sandboxargs.cpp"  // after tools.cpp: envset, envdel
#include "guard.cpp"
#include "sandboxguard.cpp"  // after sandboxargs.cpp and guard.cpp
#include "sandbox.cpp"       // after sandboxguard.cpp
#include "gitrepo.cpp"       // after sandboxguard.cpp and image.cpp: loadbe32
#include "fswork.cpp"    // after guard.cpp and mailbox.cpp: normpath, mailpost
#include "editjump.cpp"  // after tools.cpp and guard.cpp: basename, pathroot
#include "search.cpp"
#include "instructions.cpp"
#include "memory.cpp"
#include "skills.cpp"
#include "command.cpp"  // after tools.cpp, guard.cpp, provider.cpp: toolnames, normpath, repairargs
#include "config.cpp"
#include "mcp.cpp"
#include "swashm.h"
#include "lineinfo.cpp"  // after json.cpp, desktop.cpp, guard.cpp and tools.cpp
#include "dwarfvars.cpp"  // after lineinfo.cpp
#include "wasmvars.cpp"  // after dwarfvars.cpp
#include "plugdebug.cpp"  // after lineinfo.cpp
#include "plugin.cpp"  // after json.cpp and plugdebug.cpp
#include "admit.cpp"
#include "compact.cpp"
#include "playback.cpp"  // after events.cpp, provider.cpp, edit.cpp: lineev, findfold, utf8head
#include "fileref.cpp"  // after guard.cpp and mcp.cpp: normpath, hexval
#include "help.cpp"   // after config.cpp and mcp.cpp: cfgkinds, hexval
#include "engine.cpp"
#include "share.cpp"  // after engine.cpp and sandbox.cpp
#include "phones.cpp"      // after share.cpp: PHONE_NAMEMAX
#include "phoneweb.cpp"    // after httpreq.cpp and zip.cpp
#include "phoneserve.cpp"  // after phones.cpp, httpreq.cpp and phoneweb.cpp
#include "relay.cpp"
#include "ariel.h"
#include "termset.cpp"
#include "termsecret.cpp"
#include "termcmd.cpp"   // after edit.cpp and mcp.cpp: utf8head, hexval
#include "ptyhost.cpp"  // after relay.cpp
#include "debughost.cpp"
#include "gitbox.cpp"
#include "git.cpp"
#include "worktree.cpp"
#include "cli.cpp"
#include "host.cpp"
#include "door.cpp"
#include "deploy.cpp"
#include "remote.cpp"
#include "container.cpp"
#include "hostlink.cpp"
#include "selftest.cpp"
#include "selftest_io.cpp"
#include "eval.cpp"  // after selftest.cpp: tempdir, removeall


static Str usage =
"usage: prospero [options]\n"
#if PROSPERO_GUI
"       prospero [gui] [DIR] [options]\n"
#endif
"       prospero run [options] PROMPT\n"
"       prospero --headless [options]\n"
"       prospero serve [options]\n"
"       prospero attach [--reconnect] [options]\n"
"       prospero hosts [--state DIR]\n"
"       prospero connect NAME | --ssh DEST | --local [options]\n"
"       prospero deploy NAME|DEST [--force] [options]\n"
"       prospero eval [options] SUITE...\n"
"       prospero mcp list | auth NAME | logout NAME [options]\n"
"       prospero endpoint auth NAME | logout NAME [options]\n"
"       prospero approve [URL] [options]\n"
"       prospero mobile [revoke NAME] [--state DIR]\n"
#if PROSPERO_DESKTOP
"       prospero desktop COMMAND [ARGS]  (prospero desktop -h)\n"
#endif
"  --version         print the version and exit\n"
"  --selftest [URL]  run the platform integration tests, with HTTP\n"
"                    tests against a fake provider at URL\n"
"  -h                print this message\n"
"Run \"prospero run\" without arguments for its options.\n"
#if defined(_WIN32) && PROSPERO_GUI
// The GUI subsystem: an interactive console does not wait for it, nor
// show what it writes, unless that goes through a pipe or a file
"\n"
"prospero.exe is a GUI program, so at an interactive cmd or PowerShell\n"
"prompt it prints nothing and the prompt returns at once. Pipe or\n"
"redirect its output instead: prospero --version | more, or > out.txt.\n"
"Over ssh and in scripts it works as usual.\n"
#endif
;

// prospero --pdf FILE: the built-in reader's text of a PDF, as read
// extracts it, for checking it against a corpus (tests/pdfcheck.py) and
// for triage of inputs too large for the fuzzer. Lines offset to
// offset+limit-1, or all of them; stats on standard error. With
// --images DIR, the images that window shows (pdfpick, then pdfimage)
// are written there as p<page>-<N>.png or .jpg, N the image's number in
// the text, within --edge and --pixels (the desktop's limits for kinds
// other than anthropic by default), and the window is cut as read cuts
// it, before the image past the most one shows; with --all, every
// window's in turn. Exit 1 when the file is refused, with why, 2 for
// usage.
static i32 pdfmain(Os *os, Arena perm, Str *args, i32 nargs)
{
    Str usage  = "usage: prospero --pdf FILE [--offset N] [--limit N] [--all] "
                 "[--images DIR [--edge N] [--pixels N]]\n";
    Str path   = {};
    Str dir    = {};
    i64 offset = 1;
    i64 limit  = 2000;
    i64 edge   = DESK_EDGE_OAI;
    i64 pixels = DESK_PIXELS_OAI;
    b32 all    = 0;
    for (i32 i = 2; i < nargs; i++) {
        Str a = args[i];
        if ((a=="--offset" || a=="--limit" || a=="--edge" || a=="--pixels") && i+1<nargs) {
            Int n = parseint(args[++i]);
            if (!n.ok || n.val<1) {
                os_print(os, 2, usage);
                return 2;
            }
            *(a=="--offset" ? &offset : a=="--limit" ? &limit :
              a=="--edge" ? &edge : &pixels) = n.val;
        } else if (a == "--all") {
            all = 1;
        } else if (a=="--images" && i+1<nargs) {
            dir = args[++i];
        } else if (!path.data && !startswith(a, "--")) {
            path = a;
        } else {
            os_print(os, 2, usage);
            return 2;
        }
    }
    if (!path.data) {
        os_print(os, 2, usage);
        return 2;
    }

    Arena errs = carve(&perm, 16<<20);  // apart: images come and go in perm
    Buf   err(&errs, 1024);
    Arena region = newarena(os_reserve(os, PDF_REGION));
    if (!region.beg) {
        os_print(os, 2, "prospero --pdf: out of memory\n");
        return 1;
    }
    Read rd = os_read(os, &region, path, PDF_READMAX);
    if (rd.err != READ_OK) {
        print(&err, "prospero --pdf: ");
        print(&err, path);
        print(&err, rd.err==READ_TOOBIG ? Str(": larger than the reader takes\n")
                  : rd.err==READ_NOTFOUND ? Str(": not found\n")
                  : Str(": cannot be read\n"));
        os_print(os, 2, finish(&err));
        return 1;
    }

    i64    t0 = os_ticks(os);
    PdfOut r  = pdfread(&perm, region, rd.data, 0);
    i64    us = os_ticks(os) - t0;
    if (r.status!=PDFR_OK && r.status!=PDFR_PARTIAL) {
        print(&err, "prospero --pdf: ");
        print(&err, path);
        print(&err, ": ");
        print(&err, r.why);
        putbyte(&err, '\n');
        os_print(os, 2, finish(&err));
        return 1;
    }

    // The window, by lines, and its images
    Str text  = r.text;
    iz  lines = 0;
    for (iz i = 0; i < text.len; i++) {
        lines += text[i] == '\n';
    }
    iz  first  = (iz)(offset<lines+1 ? offset : lines+1);
    iz  last   = all || limit>lines-first+1 ? lines : first+(iz)limit-1;
    i64 nimg   = 0;
    i64 bytes  = 0;
    i64 fails  = 0;
    i64 imgus  = 0;
    iz  cutat  = 0;
    if (dir.data && !os_mkdirs(os, region, dir)) {
        print(&err, "prospero --pdf: cannot make ");
        print(&err, dir);
        putbyte(&err, '\n');
        os_print(os, 2, finish(&err));
        return 1;
    }
    for (iz wf = first; dir.data && wf<=last;) {
        PdfPick k = pdfpick(region, r.places, wf, last, edge, pixels, ATTACH_BYTES);
        for (i32 i = 0; i < k.n; i++) {
            PdfPlace *pl = r.places.data + k.at[i];
            Arena     t  = perm;
            i64       t1 = os_ticks(os);
            PdfShown  s  = pdfimage(&t, region, rd.data, pl, k.edge, k.pixels, k.maxb64);
            imgus += os_ticks(os) - t1;
            Buf name(&t, 64);
            putbyte(&name, 'p');
            print(&name, (i64)pl->page);
            putbyte(&name, '-');
            print(&name, (i64)pl->id);
            print(&name, s.mime=="image/jpeg" ? Str(".jpg") : Str(".png"));
            Str file = finish(&name);
            print(&err, "image ");
            print(&err, (i64)pl->id);
            print(&err, " page ");
            print(&err, (i64)pl->page);
            print(&err, " line ");
            print(&err, pl->line);
            print(&err, ": ");
            Str path = join(&t, dir, file);
            if (!s.data.data) {
                fails++;
                print(&err, s.err);
            } else if (!os_write(os, t, path, s.data)) {
                fails++;
                print(&err, "cannot write ");
                print(&err, file);
            } else {
                nimg++;
                bytes += s.data.len;
                print(&err, file);
                putbyte(&err, ' ');
                print(&err, (i64)s.w);
                putbyte(&err, 'x');
                print(&err, (i64)s.h);
                putbyte(&err, ' ');
                print(&err, s.data.len);
                print(&err, " bytes");
            }
            putbyte(&err, '\n');
        }
        if (!all) {
            cutat = k.cut ? k.last : 0;
            last  = k.last;
            break;
        } else if (!k.cut) {
            break;
        }
        wf = k.last + 1;
    }

    iz beg  = 0;
    iz line = 1;
    for (; beg<text.len && line<first; beg++) {
        line += text[beg] == '\n';
    }
    iz end = beg;
    for (; end<text.len && line<=last; end++) {
        line += text[end] == '\n';
    }
    os_print(os, 1, {text.data+beg, end-beg});

    print(&err, "status=");
    print(&err, r.status==PDFR_OK ? Str("ok") : Str("partial"));
    print(&err, " pages=");
    print(&err, (i64)r.pages);
    print(&err, " read=");
    print(&err, r.pageline.len);
    print(&err, " places=");
    print(&err, r.places.len);
    print(&err, " recovered=");
    print(&err, (i64)r.recovered);
    print(&err, " damaged=");
    print(&err, (i64)pdfdamaged(region, rd.data));
    print(&err, " bytes=");
    print(&err, text.len);
    print(&err, " ms=");
    print(&err, us/1000);
    if (dir.data) {
        print(&err, " images=");
        print(&err, nimg);
        print(&err, " failed=");
        print(&err, fails);
        print(&err, " imagebytes=");
        print(&err, bytes);
        print(&err, " imagems=");
        print(&err, imgus/1000);
        if (cutat) {
            print(&err, " cut=");
            print(&err, cutat);
        }
    }
    if (r.why.data) {
        print(&err, " why=\"");
        print(&err, r.why);
        putbyte(&err, '"');
    }
    putbyte(&err, '\n');
    os_print(os, 2, finish(&err));
    return 0;
}

static i32 app_main(Os *os, Arena mem, Str *args, i32 nargs)
{
    Arena perm    = mem;
    iz    cap     = sizeof(void *)==8 ? (iz)1<<30 : (iz)1<<27;  // 32-bit: XP
    Arena scratch = newarena(os_reserve(os, cap));
    if (!scratch.beg) {
        os_print(os, 2, "prospero: out of memory\n");
        return 2;
    }

    if (nargs>1 && args[1]=="run") {
        return climain(os, perm, scratch, args, nargs, 0);
    } else if (nargs>1 && args[1]=="--headless") {
        return climain(os, perm, scratch, args, nargs, 1);
    } else if (nargs>1 && args[1]=="--search") {
        return searchmain(os, perm, scratch, args, nargs);  // grep and glob
    } else if (nargs>1 && args[1]=="--pdf") {
        return pdfmain(os, scratch, args, nargs);  // the reader's text
    } else if (nargs>1 && args[1]=="serve") {
        return servemain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="attach") {
        return attachmain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="hosts") {
        return hostsmain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="connect") {
        return connectmain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="deploy") {
        return deploymain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="eval") {
        return evalmain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && (args[1]=="mcp" || args[1]=="approve" || args[1]=="endpoint")) {
        return mcpmain(os, perm, scratch, args, nargs);
    } else if (nargs>1 && args[1]=="mobile") {
        return phonesmain(os, perm, scratch, args, nargs);
    }

    for (i32 i = 1; i < nargs; i++) {
        Str a = args[i];
        if (a == "--version") {
            os_print(os, 1, "prospero " PROSPERO_VERSION PROSPERO_DESCRIBE "\n");
            return 0;
        } else if (a == "--selftest") {
            Str url = i+1<nargs ? args[i+1] : Str{};
            i32 r   = url.len ? 0 : selftest(os, &perm, scratch);
            return r | selftestio(os, &perm, scratch, url);
        } else if (a == "-h" || a == "--help") {
            os_print(os, 1, usage);
            return 0;
        } else {
            os_print(os, 2, usage);
            return 1;
        }
    }
    os_print(os, 2, usage);
    return 1;
}
