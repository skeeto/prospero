// Platform integration tests for processes and HTTP
// $ prospero --selftest            (processes, after the M0 tests)
// $ prospero --selftest URL        (processes and HTTP, against
//                                  tests/fake_provider.py at URL)
// $ prospero --selftest "net|..."  (one connection: selftestnet)
// $ prospero --selftest tls://HOST:PORT
//                                 (processes, and a TLS server there with a
//                                  certificate that is to be refused, such
//                                  as openssl s_server with one of its own)
//
// Processes run through the agent's shell (findshell): /bin/sh, or
// busybox sh on Windows. Without a POSIX shell, the shell-specific checks
// are skipped.
//
// This is free and unencumbered software released into the public domain.

struct ProcWatch {
    i32 code;
    i32 signal;
    i64 total;
    i64 exitat;  // ticks, 0 until it happens
    i64 eofat;
    b32 limit;
    i32 tails;
    i64 sofar;   // output bytes, as the last PROC_TAIL counted them
    i64 tailat;  // and when it came, ticks
    i64 data;    // PROC_DATA bytes, and their hash in order
    u64 hash;
    Buf keep;    // PROC_DATA bytes, if given room
};

static u64 hashmore(u64 h, Str s)
{
    for (iz i = 0; i < s.len; i++) {
        h = (h ^ s[i]) * 1111111111111111111u;
    }
    return h;
}

// Collect records for one process until it exited and its output closed,
// or until ms pass. Returns 1 if both happened.
static b32 procwatch(Os *os, Mailbox *mb, u64 id, ProcWatch *w, i32 ms)
{
    i64 deadline = os_ticks(os) + (i64)ms*1000;
    while (!w->exitat || !w->eofat) {
        i64 left = deadline - os_ticks(os);
        if (left <= 0) {
            return 0;
        }
        mailwait(mb, (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id != id) continue;
            i64 now = os_ticks(os);
            switch (r.type) {
            case PROC_TAIL:  w->tails++;
                             w->sofar  = get64(r.data);
                             w->tailat = now;                                break;
            case PROC_LIMIT: w->limit = 1;                                   break;
            case PROC_EXIT:  w->exitat = now;
                             w->code   = get32(r.data);
                             w->signal = get32(cuthead(r.data, 4));          break;
            case PROC_EOF:   w->eofat = now;
                             w->total = get64(r.data);                       break;
            case PROC_DATA:  w->data += r.data.len;
                             w->hash  = hashmore(w->hash, r.data);
                             if (w->keep.a && w->keep.len+r.data.len<=w->keep.cap) {
                                 print(&w->keep, r.data);
                             }                                               break;
            }
        }
    }
    return 1;
}

struct ProcTest {
    Selftest *t;
    Os       *os;
    Mailbox  *mb;
    ToolEnv   te;
    Slice<Str> env;
    Str       dir;
    u64       id;
};

static Proc *spawnsh(ProcTest *p, Arena scratch, Str command, Str out, i64 max)
{
    ShellCmd sc = shellcmd(&scratch, &p->te.shell, p->te.windows, command);
    Spawn    sp = {};
    sp.argv     = sc.argv;
    sp.cmdline  = sc.cmdline;
    sp.cwd      = p->dir;
    sp.env      = p->env;
    sp.outpath  = out;
    sp.maxbytes = max;
    sp.mbox     = p->mb;
    sp.id       = ++p->id;
    return os_spawn(p->os, &sp, scratch);
}

static void testspawn(ProcTest *p, Arena scratch)
{
    Selftest *t   = p->t;
    Os       *os  = p->os;
    Str       out = join(&scratch, p->dir, "echo.log");
    Proc     *pr  = spawnsh(p, scratch, "echo hello; echo oops 1>&2; exit 3", out, 1<<20);
    if (!check(t, pr!=0, "os_spawn of the shell")) {
        say(os, os_lasterr(os, &scratch));
        return;
    }
    ProcWatch w = {};
    check(t, procwatch(os, p->mb, p->id, &w, 5000), "echo exits and closes its output");
    check(t, w.code==3 && !w.signal, "the exit code arrives");
    os_kill(os, pr, 1);
    os_procfree(os, pr);
    Read rd = os_read(os, &scratch, out, 1<<20);
    Str  got = cleanoutput(&scratch, rd.data);
    check(t, got=="hello\noops\n", "stdout and stderr merge into the file");
    check(t, w.total == rd.size, "PROC_EOF counts every byte");

    // A missing program is reported, not hung on
    Spawn sp = {};
    Str argv[] = {"prospero-no-such-program-x9"};
    sp.argv     = {argv, 1, 1};
    sp.cwd      = p->dir;
    sp.env      = p->env;
    sp.outpath  = join(&scratch, p->dir, "missing.log");
    sp.maxbytes = 1<<20;
    sp.mbox     = p->mb;
    sp.id       = ++p->id;
    pr = os_spawn(os, &sp, scratch);
    if (pr) {
        ProcWatch m = {};
        check(t, procwatch(os, p->mb, p->id, &m, 5000), "a missing program ends");
        check(t, m.code==127 || m.code==9009 || m.code==1, "a missing program fails");
        os_kill(os, pr, 1);
        os_procfree(os, pr);
    } else {
        check(t, 1, "a missing program fails at once");
    }
    say(os, "spawn done");
}

// Output that came just after a tail, then nothing for a second: a tail
// still comes with all of it, soon, not only once the command ends. (The
// reader passes tails on at most every PROC_TAILUS, so the second line,
// read within that of the first, is owed until it is up.)
static void testquiet(ProcTest *p, Arena scratch)
{
    Selftest *t   = p->t;
    Os       *os  = p->os;
    Str       out = join(&scratch, p->dir, "quiet.log");
    i64       t0  = os_ticks(os);
    Proc     *pr  = spawnsh(p, scratch, "echo one; sleep 0.01; echo two; sleep 1", out, 1<<20);
    if (!check(t, pr!=0, "os_spawn for output, then quiet")) return;
    ProcWatch w = {};
    if (check(t, procwatch(os, p->mb, p->id, &w, 10000), "output, then quiet, ends")) {
        check(t, w.sofar==w.total && w.total>=8, "the last tail counts every byte");
        check(t, w.tailat && w.exitat-w.tailat>500000,
              "the last tail comes while it is quiet, not as it ends");
        report(os, scratch, "the last tail of output, then quiet, after",
               millis(w.tailat - t0), 0, " ms");
    }
    os_kill(os, pr, 1);
    os_procfree(os, pr);
    os_remove(os, scratch, out);
}

// The time the shell takes to pipe 100 MiB into a file itself, with no
// harness in the way, or -1 if it failed.
static i64 bulkbaseline(ProcTest *p, Arena scratch)
{
    Os   *os   = p->os;
    Str   base = join(&scratch, p->dir, "baseline.log");
    Str   out  = join(&scratch, p->dir, "baseline.out");
    i64   t0   = os_ticks(os);
    Proc *pr   = spawnsh(p, scratch, "head -c 104857600 /dev/zero | cat >baseline.log",
                         out, 1<<10);
    if (!pr) {
        return -1;
    }
    ProcWatch w  = {};
    b32       ok = procwatch(os, p->mb, p->id, &w, 600000);
    i64       dt = os_ticks(os) - t0;
    ok = ok && w.code==0 && os_stat(os, scratch, base).size==(i64)100<<20;
    os_kill(os, pr, 1);
    procwatch(os, p->mb, p->id, &w, 10000);
    os_procfree(os, pr);
    os_remove(os, scratch, base);  // unwritten pages go with it
    os_remove(os, scratch, out);
    return ok ? dt : -1;
}

// Bulk output drains about as fast as the shell pipes it into a file
// by itself: within 3 times that, plus a second, which bounds the cost
// of the harness's reader on a fast machine and a slow one alike, as
// XP's disk is, which no fixed time does. Output that stops for 15 s
// fails at once. A failure ends the checks that depend on it, after the
// process, so that the next test starts clean, with a file of its own.
static void testbulk(ProcTest *p, Arena scratch)
{
    Selftest *t     = p->t;
    Os       *os    = p->os;
    i64       base  = bulkbaseline(p, scratch);
    i64       limit = 3*base + 1000000;
    if (!check(t, base>=0, "the shell pipes 100 MiB into a file")) return;
    Str       out   = join(&scratch, p->dir, "bulk.log");
    i64       n     = (i64)100 << 20;
    i64       t0    = os_ticks(os);
    Proc     *pr    = spawnsh(p, scratch, "head -c 104857600 /dev/zero", out, (i64)1<<30);
    if (!check(t, pr!=0, "os_spawn for bulk output")) return;
    ProcWatch w     = {};
    b32       done  = 0;
    i64       since = -1;
    while (!done && w.sofar>since && os_ticks(os)-t0<600000000) {
        since = w.sofar;
        done  = procwatch(os, p->mb, p->id, &w, 15000);
    }
    i64 dt = os_ticks(os) - t0;
    if (check(t, done, "100 MiB of output drains, without stalling")) {
        check(t, w.code==0 && w.total==n, "100 MiB counted");
        check(t, os_stat(os, scratch, out).size == n, "100 MiB written to the file");
        check(t, dt < limit, "100 MiB drains within 3 times the shell's own time, plus 1 s");
        report(os, scratch, "100 MiB of output in", millis(dt), 0, " ms");
    } else {
        report(os, scratch, "bulk output stalled at", (f64)w.sofar/(1<<20), 1, " MiB");
    }
    report(os, scratch, "100 MiB piped into a file by the shell itself in",
           millis(base), 0, " ms");
    os_kill(os, pr, 1);
    procwatch(os, p->mb, p->id, &w, 10000);
    os_procfree(os, pr);
    os_remove(os, scratch, out);

    // Past maxbytes the file stops growing, but the pipe keeps draining
    out = join(&scratch, p->dir, "limited.log");
    pr  = spawnsh(p, scratch, "head -c 3000000 /dev/zero", out, 1000000);
    if (!check(t, pr!=0, "os_spawn for limited output")) return;
    ProcWatch l = {};
    if (check(t, procwatch(os, p->mb, p->id, &l, 30000), "limited output drains")) {
        check(t, l.limit, "PROC_LIMIT arrives");
        check(t, l.total==3000000 && os_stat(os, scratch, out).size==1000000,
              "the file stops at maxbytes");
    }
    os_kill(os, pr, 1);
    procwatch(os, p->mb, p->id, &l, 10000);
    os_procfree(os, pr);
    say(os, "bulk output done");
}

// A program launched apart, as a terminal is: it runs in the folder
// given, with the environment given, and no one waits for it.
static void testlaunch(ProcTest *p, Arena scratch)
{
    Selftest *t = p->t;
    Os       *os = p->os;
    if (p->te.shell.kind != SHELL_SH && p->te.shell.kind != SHELL_BUSYBOX) {
        return;
    }
    Slice<Str> argv = {};
    argv = push(&scratch, argv, p->te.shell.path);
    if (p->te.shell.kind == SHELL_BUSYBOX) {
        argv = push(&scratch, argv, Str("sh"));
    }
    argv = push(&scratch, argv, Str("-c"));
    argv = push(&scratch, argv, Str("echo launched >launch.tmp && mv launch.tmp launch.txt"));
    Str out = join(&scratch, p->dir, "launch.txt");
    if (!check(t, os_launch(os, scratch, argv, p->dir, p->env), "os_launch of the shell")) {
        say(os, os_lasterr(os, &scratch));
        return;
    }
    Read rd = {};
    for (i32 i = 0; i < 100; i++) {
        rd = os_read(os, &scratch, out, 1<<10);
        if (rd.err == READ_OK) {
            break;
        }
        mailwait(p->mb, 50);
    }
    check(t, rd.err==READ_OK && trim(rd.data)=="launched",
          "a launched program runs in its folder");
}

static void testholder(ProcTest *p, Arena scratch)
{
    Selftest *t   = p->t;
    Os       *os  = p->os;
    Str       out = join(&scratch, p->dir, "holder.log");
    i64       t0  = os_ticks(os);
    Proc     *pr  = spawnsh(p, scratch, "sleep 100 & echo started", out, 1<<20);
    if (!check(t, pr!=0, "os_spawn with a background child")) return;

    // The shell exits; the child holds the output open
    ProcWatch w = {};
    procwatch(os, p->mb, p->id, &w, 2000);
    check(t, w.exitat && !w.eofat, "the shell exits while its child holds the output");

    // The engine's bounded drain, then the kill
    while (os_ticks(os)-t0 < 2000000) {
        procwatch(os, p->mb, p->id, &w, 50);
    }
    os_kill(os, pr, 1);
    b32 done = procwatch(os, p->mb, p->id, &w, 1000);
    i64 dt   = os_ticks(os) - t0;
    check(t, done, "killing the tree closes the output");
    check(t, dt < 2500000, "the call returns within 2.5 s");
    os_procfree(os, pr);
    report(os, scratch, "background child: returned after", millis(dt), 0, " ms");
}

// POSIX: a tool's reaper outlives it until let go, then ends, and what
// the tool left running goes on (deployrun's conmon). Nothing is
// signaled here; the sleep left behind ends by itself.
static void testletgo(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;
    if (HOST_WINDOWS) {
        return;  // the job closes with os_procfree
    }
    Str   out = join(&scratch, p->dir, "letgo.log");
    Proc *pr  = spawnsh(p, scratch, "sleep 10 </dev/null >/dev/null 2>&1 & echo $! $PPID",
                        out, 1<<10);
    if (!check(t, pr!=0, "os_spawn leaving a child running")) return;
    ProcWatch w = {};
    check(t, procwatch(os, p->mb, p->id, &w, 5000), "the shell exits, its output closed");
    Cut line   = cut(os_read(os, &scratch, out, 1<<10).data, '\n');
    Cut pids   = cut(line.head, ' ');
    Int child  = parseint(pids.head);
    Int reaper = parseint(pids.tail);
    if (!check(t, line.ok && child.ok && reaper.ok && child.val>1 && reaper.val>1,
               "the shell tells its child's pid and its reaper's")) {
        os_kill(os, pr, 1);
        os_procfree(os, pr);
        return;
    }
    check(t, os_pidalive(os, (i32)reaper.val), "the reaper outlives its tool");
    os_letgo(os, pr);
    b32 gone = 0;
    for (i64 deadline = os_ticks(os)+2000000; !gone && os_ticks(os)<deadline;) {
        gone = !os_pidalive(os, (i32)reaper.val);
        mailwait(p->mb, 10);
        mailtake(p->mb);  // else the wait returns at once
    }
    check(t, gone, "os_letgo ends the reaper");
    check(t, os_pidalive(os, (i32)child.val), "what the tool left runs on");
    os_procfree(os, pr);
}

static void testladder(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;
    Str       out = join(&scratch, p->dir, "ladder.log");

    // A plain process dies of TERM
    Proc *pr = spawnsh(p, scratch, "exec sleep 100", out, 1<<20);
    if (!check(t, pr!=0, "os_spawn sleep")) return;
    ProcWatch w = {};
    procwatch(os, p->mb, p->id, &w, 300);
    i64 t0 = os_ticks(os);
    os_kill(os, pr, 0);
    check(t, procwatch(os, p->mb, p->id, &w, 2000), "a soft kill ends sleep");
    check(t, os_ticks(os)-t0 < 500000, "a soft kill acts at once");
    os_kill(os, pr, 1);
    os_procfree(os, pr);

    if (HOST_WINDOWS) {
        say(os, "kill ladder done (soft is CTRL_BREAK on Windows)");
        return;
    }

    // One that ignores TERM needs KILL
    pr = spawnsh(p, scratch, "trap '' TERM; sleep 100; echo survived", out, 1<<20);
    if (!check(t, pr!=0, "os_spawn TERM-proof")) return;
    ProcWatch v = {};
    procwatch(os, p->mb, p->id, &v, 300);
    os_kill(os, pr, 0);
    procwatch(os, p->mb, p->id, &v, 500);
    check(t, !v.exitat, "TERM is ignored");
    t0 = os_ticks(os);
    os_kill(os, pr, 1);
    check(t, procwatch(os, p->mb, p->id, &v, 2000), "KILL ends it");
    check(t, v.signal==9 || v.code==-1, "it died of KILL");
    check(t, os_ticks(os)-t0 < 500000, "KILL acts at once");
    os_procfree(os, pr);
    say(os, "kill ladder done");
}

static b32 i64less(i64 *a, i64 *b)
{
    return *a < *b;
}

struct Timing {
    i64 best;
    i64 median;
    i64 mean;
};

// Spawn n times and time each until exit, in ticks. The median shrugs
// off the outliers of a machine that is busy with other work.
static Timing timespawn(ProcTest *p, Arena scratch, Slice<Str> argv,
                        Str cmdline, i32 n)
{
    Os     *os  = p->os;
    i64     sum = 0;
    Timing  r   = {};
    i64    *dts = alloc<i64>(&scratch, n);
    for (i32 i = 0; i < n; i++) {
        Spawn sp = {};
        sp.argv     = argv;
        sp.cmdline  = cmdline;
        sp.cwd      = p->dir;
        sp.env      = p->env;
        // A fresh file each time, as tool calls get: truncating one just
        // written makes ext4 flush it, which costs milliseconds on an SD card
        Buf name(&scratch, 32);
        print(&name, "spawn");
        print(&name, (i64)i);
        print(&name, ".log");
        sp.outpath  = join(&scratch, p->dir, finish(&name));
        sp.maxbytes = 1<<20;
        sp.mbox     = p->mb;
        sp.id       = ++p->id;
        i64   t0 = os_ticks(os);
        Proc *pr = os_spawn(os, &sp, scratch);
        if (!pr) {
            return {};
        }
        ProcWatch w = {};
        procwatch(os, p->mb, p->id, &w, 5000);
        dts[i] = w.exitat - t0;
        sum   += dts[i];
        os_kill(os, pr, 1);
        os_procfree(os, pr);
    }
    sort(dts, n, i64less, scratch);
    r.best   = dts[0];
    r.median = dts[n/2];
    r.mean   = sum / n;
    return r;
}

static void reporttiming(Os *os, Arena scratch, Str what, Timing t)
{
    Buf b(&scratch, 128);
    print(&b, what);
    print(&b, ": best ");
    printfloat(&b, millis(t.best), 2);
    print(&b, " ms, median ");
    printfloat(&b, millis(t.median), 2);
    print(&b, " ms, mean ");
    printfloat(&b, millis(t.mean), 2);
    print(&b, " ms");
    say(os, finish(&b));
}

// The cost of spawning through the platform: a program that exits at
// once, and on POSIX a missing one, which times the reaper alone (its
// start, the failed exec, the status report) without any tool.
static void testoverhead(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;

    ShellCmd   sc   = shellcmd(&scratch, &p->te.shell, p->te.windows, "exit 0");
    Str        tr[] = {"true"};
    Slice<Str> argv = HOST_WINDOWS ? sc.argv : Slice<Str>{tr, 1, 1};
    Timing     tt   = timespawn(p, scratch, argv, sc.cmdline, 21);
    reporttiming(os, scratch, "spawn to exit of true", tt);
    if (HOST_WINDOWS) {
        return;
    }

    Str    none[] = {"/prospero-selftest/no-such-program"};
    Timing rt     = timespawn(p, scratch, {none, 1, 1}, {}, 21);
    reporttiming(os, scratch, "reaper overhead", rt);
    // The target, 5 ms, is for the executables people run: optimized,
    // without sanitizers, which slow the reaper's start several times
    // over, so not Debug builds (no NDEBUG), whose -Og is optimized too.
    // It is a benchmark, reported, since a Raspberry Pi is within a
    // millisecond of it idle, and past it while anything else runs. The
    // check is at twice that, on the best of the runs, which load slows
    // the least, and a regression in the reaper's start as much as any.
    // Under emulation (another architecture's build, through Rosetta or
    // QEMU) it measures the emulator: PROSPERO_SELFTEST_NOBENCH there.
    #if !defined(__OPTIMIZE__) || !defined(NDEBUG) || \
            defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
    b32 measured = 0;
    #elif defined(__has_feature)
    b32 measured = !__has_feature(thread_sanitizer) && !__has_feature(address_sanitizer);
    #else
    b32 measured = 1;
    #endif
    measured &= !os_getenv(os, &scratch, "PROSPERO_SELFTEST_NOBENCH").len;
    if (measured) {
        say(os, rt.median>0 && rt.median<5000 ?
                Str("reaper overhead: within the 5 ms target") :
                Str("reaper overhead: past the 5 ms target"));
        check(t, rt.best>0 && rt.best<10000, "spawn overhead under 10 ms, at best");
    }
}

// macOS: a tool answers to its reaper, which then sweeps whatever does,
// only if the harness answers for itself, as an app (and its executable
// was not replaced since it started, which cleanup.py tests); otherwise
// to what the harness answers to, Terminal or sshd, whose privacy
// grants it then keeps (reap.cpp). Elsewhere there is no such thing.
static void testresponsible(ProcTest *p, Arena scratch)
{
    Selftest *t    = p->t;
    Os       *os   = p->os;
    i32       self = os_pid(os);
    i32       resp = os_responsible(os, self);
    if (!resp) {
        return;
    }
    Str   out = join(&scratch, p->dir, "responsible.log");
    Proc *pr  = spawnsh(p, scratch, "echo $$ $PPID; exec sleep 10", out, 1<<10);
    if (!check(t, pr!=0, "os_spawn to ask of responsibility")) return;

    // The tool's pid and its reaper's, while it lives
    ProcWatch w        = {};
    Cut       line     = {};
    i64       deadline = os_ticks(os) + 5000000;
    while (!line.ok && !w.exitat && os_ticks(os)<deadline) {
        procwatch(os, p->mb, p->id, &w, 20);
        line = cut(os_read(os, &scratch, out, 1<<10).data, '\n');
    }
    Cut pids   = cut(line.head, ' ');
    Int tool   = parseint(pids.head);
    Int reaper = parseint(pids.tail);
    if (check(t, line.ok && tool.ok && reaper.ok, "a tool tells its pid and its reaper's")) {
        i32 rt = os_responsible(os, (i32)tool.val);
        i32 rr = os_responsible(os, (i32)reaper.val);
        if (resp == self) {
            check(t, rr==reaper.val && rt==reaper.val,
                  "a reaper answers for itself and its tool, the harness for itself");
            say(os, "responsibility: each reaper answers for its tool");
        } else {
            check(t, rr==resp && rt==resp,
                  "a reaper and its tool answer to what the harness answers to");
            say(os, "responsibility: tools answer to what the harness answers to");
        }
    }
    os_kill(os, pr, 1);
    check(t, procwatch(os, p->mb, p->id, &w, 5000), "the tool is killed");
    os_procfree(os, pr);
}

static Proc *spawnio(ProcTest *p, Arena scratch, Slice<Str> argv, Str cmdline,
                     Str errpath)
{
    Spawn sp = {};
    sp.argv    = argv;
    sp.cmdline = cmdline;
    sp.cwd     = p->dir;
    sp.env     = p->env;
    sp.outpath = errpath;
    sp.mbox    = p->mb;
    sp.id      = ++p->id;
    return os_spawnio(p->os, &sp, scratch);
}

// Bidirectional children: input through the writer thread, which never
// holds up the caller, output as records, errors in their own file.
static void testspawnio(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;

    // cat: everything written comes back, in order, once input closes
    Str      errs = join(&scratch, p->dir, "io.err");
    ShellCmd sc   = shellcmd(&scratch, &p->te.shell, p->te.windows, "cat; echo done 1>&2");
    Proc    *pr   = spawnio(p, scratch, sc.argv, sc.cmdline, errs);
    if (!check(t, pr!=0, "os_spawnio of cat")) {
        say(os, os_lasterr(os, &scratch));
        return;
    }
    iz  block = 1<<16;
    u8 *buf   = allocbytes(&scratch, block);
    u64 want  = 0;
    i64 t0    = os_ticks(os);
    b32 ok    = 1;
    for (i32 n = 0; n < 128; n++) {
        for (iz i = 0; i < block; i++) {
            buf[i] = (u8)(n*7 + i*13 + (i>>8));
        }
        want = hashmore(want, {buf, block});
        ok &= os_procwrite(os, pr, {buf, block});
    }
    i64 dt = os_ticks(os) - t0;
    ok &= os_procwrite(os, pr, {});
    check(t, ok, "os_procwrite queues 8 MiB, then the close");
    check(t, dt < 1000000, "os_procwrite never waits on the child");
    check(t, !os_procwrite(os, pr, "late"), "os_procwrite after the close fails");
    ProcWatch w = {};
    check(t, procwatch(os, p->mb, p->id, &w, 30000), "cat sees EOF and exits");
    check(t, w.code==0 && w.data==(i64)128*block && w.total==w.data,
          "8 MiB come back as PROC_DATA");
    check(t, w.hash == want, "in order and intact");
    os_kill(os, pr, 1);
    os_procfree(os, pr);
    Read rd = os_read(os, &scratch, errs, 1<<10);
    check(t, cleanoutput(&scratch, rd.data)=="done\n", "errors go to their file");
    report(os, scratch, "8 MiB through cat in", millis(os_ticks(os)-t0), 0, " ms");

    // A child that does not read: input breaks once it exits
    sc = shellcmd(&scratch, &p->te.shell, p->te.windows, "exit 0");
    pr = spawnio(p, scratch, sc.argv, sc.cmdline, {});
    if (!check(t, pr!=0, "os_spawnio of a child that does not read")) return;
    ProcWatch x = {};
    check(t, procwatch(os, p->mb, p->id, &x, 5000), "it exits");
    b32 broke = 0;
    for (i32 n = 0; n<200 && !broke; n++) {
        broke = !os_procwrite(os, pr, {buf, block});
        mailwait(p->mb, 10);
    }
    check(t, broke, "writing to a child gone fails soon");
    os_kill(os, pr, 1);
    os_procfree(os, pr);

    // The engine itself, headless, as the GUI's --engine=subprocess runs
    // it, with a configuration file of its own: by default it would read
    // the user's, and seed it on first run
    Str exe = os_exepath(os, &scratch);
    Str st  = join(&scratch, p->dir, "engine-state");
    Str ini = join(&scratch, p->dir, "engine.ini");
    os_write(os, scratch, ini, "# selftest: defaults only\n");
    Str argv[] = {exe, "--headless", "--state", st, "-c", ini};
    pr = spawnio(p, scratch, {argv, countof(argv), countof(argv)}, {}, {});
    if (!check(t, pr!=0, "os_spawnio of prospero --headless")) return;
    os_procwrite(os, pr, "{\"cmd\":\"hello\",\"proto\":0,\"id\":1}\n");
    os_procwrite(os, pr, "{\"cmd\":\"quit\",\"mode\":\"stop\",\"id\":2}\n");
    ProcWatch e = {};
    e.keep = Buf(&scratch, 1<<16);
    check(t, procwatch(os, p->mb, p->id, &e, 10000), "the engine answers and quits");
    Str got = finish(&e.keep);
    check(t, e.code==0, "the engine exits cleanly");
    check(t, find(got, "\"ev\":\"hello\"")>0, "the engine says hello");
    check(t, find(got, "\"ev\":\"reply\",\"id\":2,\"ok\":1")>0, "the engine replies to quit");
    os_kill(os, pr, 1);
    os_procfree(os, pr);
    say(os, "spawnio done");
}

// How the calls that take a Real go, on links the shell made: ws/link,
// ws/deep/link, ws/drop0 and ws/drop1 lead to the folder outside, ws/file,
// ws/over0 and ws/over1 to a file in it (not on Windows, where that takes a
// privilege), and ws/nowhere to ws/gone, which isn't there.
struct RealTest {
    ProcTest *p;
    Str       ws;       // real paths
    Str       outside;
    Str       how;      // which way they are opened, for the messages
    b32       files;    // links to files are there too
};

static b32 realcheck(RealTest *r, Arena scratch, b32 ok, Str what)
{
    return check(r->p->t, ok, ok ? what : concat(&scratch, what, r->how));
}

static Str reallist(RealTest *r, Arena *a, Real dir)
{
    return listshow(a, os_list(r->p->os, a, dir));
}

static void testreal(RealTest *r, Arena scratch, b32 old)
{
    Os   *os    = r->p->os;
    b32   win   = HOST_WINDOWS;
    Arena names = carve(&scratch, 1<<18);

    // Where no link is, as by name
    Str  dir = join(&names, r->ws, "deep");
    Real sub = {dir, 0};
    Real txt = {join(&names, dir, "f.txt"), 0};
    Real non = {join(&names, dir, "none/f.txt"), 0};
    realcheck(r, scratch, os_write(os, scratch, txt, "one"), "os_write of a Real");
    realcheck(r, scratch, os_write(os, scratch, txt, "two!"), "os_write over a Real");
    realcheck(r, scratch, os_read(os, &scratch, txt, 64).data=="two!", "os_read of a Real");
    realcheck(r, scratch, os_readat(os, &scratch, txt, 1, 2).data=="wo", "os_readat of a Real");
    realcheck(r, scratch, os_read(os, &scratch, txt, 3).err==READ_TOOBIG, "a Real too big");
    realcheck(r, scratch, os_read(os, &scratch, non, 64).err==READ_NOTFOUND, "a Real missing");
    realcheck(r, scratch, os_read(os, &scratch, sub, 64).err==READ_NOTFILE, "a Real folder read");
    realcheck(r, scratch, os_read(os, &scratch, Real{join(&names, txt.path, "x"), 0}, 64).err ==
              READ_NOTFOUND, "a Real under a file");
    Stat byname = os_stat(os, scratch, txt.path);
    Stat st     = os_stat(os, scratch, txt);
    realcheck(r, scratch, st.type==STAT_FILE && st.size==4 && st.mtime==byname.mtime &&
              st.ctime==byname.ctime && st.exec==byname.exec, "os_stat of a Real");
    realcheck(r, scratch, os_stat(os, scratch, sub).type==STAT_DIR, "os_stat of a Real folder");
    realcheck(r, scratch, os_stat(os, scratch, non).type==STAT_MISSING, "os_stat of no Real");
    realcheck(r, scratch, reallist(r, &scratch, sub)=="f.txt:4", "os_list of a Real");
    Listing all = os_listall(os, &scratch, sub, 0, 100);
    realcheck(r, scratch, all.ok && all.len==2, "os_listall of a Real, its link too");
    realcheck(r, scratch, os_listall(os, &scratch, sub, 1, 100).len==1 &&
              os_listall(os, &scratch, sub, 0, 1).more, "os_listall of a Real, less");
    realcheck(r, scratch, !os_list(os, &scratch, txt) && !os_list(os, &scratch, non),
              "os_list of a Real that is no folder");

    Real newer = {join(&names, dir, "new.txt"), 0};
    realcheck(r, scratch, os_writenew(os, scratch, newer, "n")==1, "os_writenew of a Real");
    realcheck(r, scratch, os_writenew(os, scratch, newer, "m")==0 &&
              os_read(os, &scratch, newer, 9).data=="n", "os_writenew never over a Real");
    realcheck(r, scratch, os_writenew(os, scratch, non, "m")==-1, "os_writenew in no folder");
    realcheck(r, scratch, os_writenew(os, scratch, sub, "m") ==
              os_writenew(os, scratch, dir, "m"), "os_writenew where a folder is");
    realcheck(r, scratch, !os_write(os, scratch, non, "m"), "os_write in no folder");
    realcheck(r, scratch, os_remove(os, scratch, newer) && !os_remove(os, scratch, newer),
              "os_remove of a Real");

    Real tree = {join(&names, dir, "a/na\xc3\xafve/c"), 0};
    realcheck(r, scratch, os_mkdirs(os, scratch, tree) && os_mkdirs(os, scratch, tree) &&
              os_stat(os, scratch, tree.path).type==STAT_DIR, "os_mkdirs of a Real");
    realcheck(r, scratch, !os_mkdirs(os, scratch, txt) &&
              !os_mkdirs(os, scratch, Real{join(&names, txt.path, "x/y"), 0}),
              "os_mkdirs over a file");
    realcheck(r, scratch, !os_remove(os, scratch, Real{join(&names, dir, "a"), 0}),
              "os_remove of a folder not empty");
    realcheck(r, scratch, os_remove(os, scratch, tree) &&
              os_stat(os, scratch, tree).type==STAT_MISSING, "os_remove of an empty folder");
    os_removetree(os, scratch, join(&names, dir, "a"));

    Real app = {join(&names, dir, "log"), 0};
    for (i32 i = 0; i < 2; i++) {
        iz log = os_logopen(os, scratch, app);
        realcheck(r, scratch, log>=0 && os_logwrite(os, log, "x"), "os_logopen of a Real");
        if (log >= 0) {
            os_logclose(os, log);
        }
    }
    realcheck(r, scratch, os_read(os, &scratch, app, 9).data=="xx", "what os_logopen appends");
    os_remove(os, scratch, app);
    iz lock = os_lockfile(os, scratch, app);
    realcheck(r, scratch, lock!=-1 && os_lockheld(os, scratch, app.path) &&
              os_lockfile(os, scratch, app)==-1, "os_lockfile of a Real");
    if (lock != -1) {
        os_unlockfile(os, lock);
    }
    os_remove(os, scratch, app);

    // Deeper than MAX_PATH
    Str far = dir;
    for (i32 i = 0; i < 10; i++) {
        far = join(&names, far, "a-folder-of-thirty-five-characters.");
        far = concat(&names, far, "d");
    }
    Real deep = {join(&names, far, "f"), 0};
    realcheck(r, scratch, os_mkdirs(os, scratch, Real{far, 0}) && os_write(os, scratch, deep, "d") &&
              os_read(os, &scratch, deep, 9).data=="d" &&
              reallist(r, &scratch, Real{far, 0})=="f:1", "a Real's long path");
    os_removetree(os, scratch, join(&names, dir, "a-folder-of-thirty-five-characters.d"));

    // The root, a name that is none, and one opened by its name
    Real root = {win ? takehead(dir, 3) : Str("/"), 0};
    realcheck(r, scratch, os_stat(os, scratch, root).type==STAT_DIR &&
              os_list(os, &scratch, root) && os_mkdirs(os, scratch, root), "a root as a Real");
    Real nul = {concat(&names, txt.path, Str("\0x")), 0};
    realcheck(r, scratch, os_read(os, &scratch, nul, 64).err==READ_NOTFOUND &&
              os_stat(os, scratch, nul).type==STAT_MISSING && !os_write(os, scratch, nul, "x") &&
              !os_mkdirs(os, scratch, nul) && !os_list(os, &scratch, nul) &&
              os_logopen(os, scratch, nul)==-1 && !os_remove(os, scratch, nul),
              "a Real with a null byte");
    realcheck(r, scratch, os_read(os, &scratch, Real{join(&names, r->ws, "link/secret"), 1}, 9)
              .data=="x", "a Real by its name goes through a link");

    // A link at the last part is itself removed or replaced
    Real drop = {join(&names, r->ws, old ? "drop1" : "drop0"), 0};
    realcheck(r, scratch, os_stat(os, scratch, drop.path).type==STAT_DIR &&
              os_remove(os, scratch, drop) &&
              os_stat(os, scratch, drop.path).type==STAT_MISSING, "a link removed");
    Real over = {join(&names, r->ws, old ? "over1" : "over0"), 0};
    realcheck(r, scratch, !r->files || (os_stat(os, scratch, over.path).size==1 &&
              os_write(os, scratch, over, "mine") &&
              os_read(os, &scratch, over, 9).data=="mine"), "a link replaced");
    realcheck(r, scratch, !r->files || os_remove(os, scratch, over),
              "what replaced a link removed");

    // Through a link, in the middle or last: as if nothing were there
    Str links[] = {"link", "deep/link", r->files ? Str("file") : Str(), "nowhere"};
    for (iz i = 0; i < countof(links); i++) {
        if (!links[i].len) {
            continue;
        }
        Str  at   = join(&names, r->ws, links[i]);
        Real self = {at, 0};
        Real in   = {join(&names, at, "secret"), 0};
        Real made = {join(&names, at, "made/deeper"), 0};
        i32  err  = os_read(os, &scratch, self, 9).err;
        realcheck(r, scratch, err==READ_NOTFOUND || (win && err==READ_NOTFILE), "a link itself read");
        realcheck(r, scratch, os_read(os, &scratch, in, 9).err==READ_NOTFOUND &&
                  os_readat(os, &scratch, in, 0, 9).err==READ_NOTFOUND, "a link read");
        realcheck(r, scratch, os_stat(os, scratch, self).type==STAT_MISSING &&
                  os_stat(os, scratch, in).type==STAT_MISSING, "a link's os_stat");
        realcheck(r, scratch, !os_list(os, &scratch, self) &&
                  !os_listall(os, &scratch, self, 0, 9).ok, "a link listed");
        realcheck(r, scratch, !os_write(os, scratch, in, "bad") && !os_remove(os, scratch, in),
                  "a file through a link");
        realcheck(r, scratch, os_writenew(os, scratch, made, "bad")==-1,
                  "a new file through a link");
        realcheck(r, scratch, os_writenew(os, scratch, self, "bad")!=1, "a new file at a link");
        realcheck(r, scratch, !os_mkdirs(os, scratch, self) && !os_mkdirs(os, scratch, made),
                  "a folder through a link");
        realcheck(r, scratch, os_logopen(os, scratch, in)==-1 &&
                  os_logopen(os, scratch, self)==-1, "a log through a link");
        realcheck(r, scratch, os_lockfile(os, scratch, in)==-1 &&
                  os_lockfile(os, scratch, self)==-1, "a lock through a link");
    }
    realcheck(r, scratch, os_stat(os, scratch, join(&names, r->ws, "gone")).type==STAT_MISSING,
              "nothing made where a link leads");
    realcheck(r, scratch, os_read(os, &scratch, join(&names, r->outside, "secret"), 9).data=="x" &&
              reallist(r, &scratch, Real{r->outside, 0})=="secret:1", "nothing changed outside");
}

// Real paths, and the guard on the real file system: a link inside the
// workspace that leads out is caught. The shell makes the links: ln -s,
// or on Windows junctions through cmd, and symlinks to files where it may
// (those need a privilege, or developer mode).
static void testrealpaths(ProcTest *p, Arena scratch)
{
    Selftest *t   = p->t;
    Os       *os  = p->os;
    b32       win = HOST_WINDOWS;
    Str       ws  = join(&scratch, p->dir, "ws");
    Str       sub = join(&scratch, ws, "sub");
    Str       out = join(&scratch, p->dir, "outside");
    Str       sec = join(&scratch, out, "secret");
    os_mkdirs(os, scratch, sub);
    os_mkdirs(os, scratch, out);
    os_write(os, scratch, sec, "x");
    Str cmd = win ?
        Str("cd ws && mkdir deep gone && cmd /c mklink /J link '..\\outside' && "
            "cmd /c mklink /J inner sub && cmd /c mklink /J 'deep\\link' '..\\outside' && "
            "cmd /c mklink /J nowhere gone && rmdir gone && "
            "cmd /c mklink /J drop0 '..\\outside' && cmd /c mklink /J drop1 '..\\outside' && "
            "for x in file over0 over1; do cmd /c mklink $x '..\\outside\\secret'; done; true") :
        Str("cd ws && mkdir deep && ln -s ../outside link && ln -s sub inner && "
            "ln -s nowhere dangling && ln -s ../../outside deep/link && "
            "ln -s ../outside/secret file && ln -s gone nowhere && "
            "ln -s ../outside drop0 && ln -s ../outside drop1 && "
            "ln -s ../outside/secret over0 && ln -s ../outside/secret over1");
    Str   log = join(&scratch, p->dir, "links.log");
    Proc *pr  = spawnsh(p, scratch, cmd, log, 1<<16);
    ProcWatch w = {};
    b32 made = pr && procwatch(os, p->mb, p->id, &w, 10000) && !w.code;
    if (!made && win && find(os_read(os, &scratch, log, 1<<12).data, "'mklink'")>=0) {
        // Windows XP: no mklink, and no way to resolve a junction either
        say(os, "no mklink (Windows XP): real paths skipped");
        if (pr) os_procfree(os, pr);
        return;
    } else if (!check(t, made, "links made by the shell")) {
        say(os, os_read(os, &scratch, log, 1<<12).data);
        if (pr) os_procfree(os, pr);
        return;
    }
    os_kill(os, pr, 1);
    os_procfree(os, pr);

    Str wsreal  = os_realpath(os, &scratch, ws);
    Str outreal = os_realpath(os, &scratch, out);
    Str secret  = os_realpath(os, &scratch, join(&scratch, ws, "link/secret"));
    check(t, wsreal.len && outreal.len, "os_realpath of directories");
    check(t, secret.data && normpath(&scratch, outreal, secret, win)==
                            normpath(&scratch, outreal, "secret", win),
          "os_realpath follows a link");
    Str inner = os_realpath(os, &scratch, join(&scratch, ws, "inner"));
    check(t, inner.data && normpath(&scratch, wsreal, inner, win)==
                           normpath(&scratch, wsreal, "sub", win),
          "os_realpath follows a link within");
    check(t, !os_realpath(os, &scratch, join(&scratch, ws, "missing")).data,
          "os_realpath of a missing path is null");
    if (!win) {
        check(t, !os_realpath(os, &scratch, join(&scratch, ws, "dangling")).data,
              "os_realpath of a dangling link is null");
    }

    Guard     g  = newguard(os, &scratch, wsreal, {}, {}, {}, win);
    GuardPath gp = guardpath(os, &scratch, &g, "link/secret", 1);
    check(t, !gp.inside && gp.diverged, "the guard catches a link leading out");
    gp = guardpath(os, &scratch, &g, "link/new.txt", 0);
    check(t, !gp.inside && gp.diverged, "the guard catches a new file through it");
    gp = guardpath(os, &scratch, &g, "inner/new.txt", 0);
    check(t, gp.inside, "the guard allows a link within");
    gp = guardpath(os, &scratch, &g, "../outside/secret", 1);
    check(t, !gp.inside && !gp.diverged, "the guard denies a path outside");
    GuardHint h = guardhint(os, &scratch, &g, gp.path, 1, 0);
    check(t, !h.path.data, "no hint where nothing matches");

    RealTest r = {};
    r.p       = p;
    r.ws      = normpath(&scratch, wsreal, ".", win);
    r.outside = normpath(&scratch, outreal, ".", win);
    Str link  = join(&scratch, ws, "over1");
    r.files   = os_stat(os, scratch, link).type == STAT_FILE;
    if (!r.files) {
        say(os, "no symlinks here (Windows' developer mode is off): junctions alone");
    }
    for (i32 old = 0; old < 2; old++) {
        os_oldreal(os, old);
        r.how = old ? Str(", the old way") : Str();
        testreal(&r, scratch, old);
    }
    os_oldreal(os, 0);

    // The directory listing skips links, so they go first
    Str links[] = {"link", "inner", "dangling", "nowhere", "deep/link", "file",
                   "drop0", "drop1", "over0", "over1"};
    for (iz i = 0; i < countof(links); i++) {
        Str link = join(&scratch, ws, links[i]);
        os_remove(os, scratch, link);
    }
    say(os, "real paths done");
}

// Trees and copies (delete, fork): os_removetree never follows a link,
// to a file or a directory (on Windows a junction, which needs no
// privilege, unlike a symlink), and removes read-only files and
// directories; os_copyfile copies a file, never through a link nor over
// another file. The shell makes the links and the read-only bits.
static void testtrees(ProcTest *p, Arena scratch)
{
    Selftest *t    = p->t;
    Os       *os   = p->os;
    b32       win  = HOST_WINDOWS;
    Str       tree = join(&scratch, p->dir, "tree");
    Str       keep = join(&scratch, p->dir, "keep");
    Str       kept[] = {join(&scratch, keep, "f.txt"), join(&scratch, keep, "sub/g.txt")};
    Str       dirs[] = {join(&scratch, tree, "a/b/c"), join(&scratch, keep, "sub")};
    Str       made[] = {join(&scratch, tree, "a/b/c/x.txt"), join(&scratch, tree, "a/ro.txt"),
                        join(&scratch, tree, "f.txt")};
    for (iz i = 0; i < countof(dirs); i++) {
        os_mkdirs(os, scratch, dirs[i]);
    }
    for (iz i = 0; i < countof(made); i++) {
        os_write(os, scratch, made[i], "x");
    }
    for (iz i = 0; i < countof(kept); i++) {
        os_write(os, scratch, kept[i], "keep");
    }
    Str cmd = win ?
        Str("cd tree && mkdir rodir && echo y >rodir/y && cmd /c attrib +r rodir\\y && "
            "cmd /c attrib +r a\\ro.txt && cmd /c mklink /J dirlink '..\\keep' && "
            "cmd /c mklink /J a\\b\\deep '..\\..\\keep'") :
        Str("cd tree && mkdir rodir && echo y >rodir/y && chmod 400 rodir/y a/ro.txt && "
            "chmod 500 rodir && ln -s ../keep dirlink && ln -s ../keep/f.txt filelink && "
            "ln -s ../../../keep a/b/deep && ln -s nowhere dangling && chmod 500 a/b");
    Str   log = join(&scratch, p->dir, "trees.log");
    Proc *pr  = spawnsh(p, scratch, cmd, log, 1<<16);
    ProcWatch w = {};
    b32 shell = pr && procwatch(os, p->mb, p->id, &w, 10000) && !w.code;
    if (pr) {
        os_procfree(os, pr);
    }
    b32 nolinks = !shell && win && find(os_read(os, &scratch, log, 1<<12).data, "'mklink'")>=0;
    if (nolinks) {
        say(os, "no mklink (Windows XP): trees without junctions");
    } else if (!check(t, shell, "trees made by the shell")) {
        say(os, os_read(os, &scratch, log, 1<<12).data);
    }

    check(t, os_removetree(os, scratch, tree), "os_removetree");
    check(t, os_stat(os, scratch, tree).type==STAT_MISSING, "the tree is gone");
    b32 intact = 1;
    for (iz i = 0; i < countof(kept); i++) {
        intact &= os_read(os, &scratch, kept[i], 64).data == "keep";
    }
    check(t, intact, "what its links led to is left alone");
    check(t, os_removetree(os, scratch, tree), "a tree that is gone counts as removed");
    Str file = join(&scratch, p->dir, "lone.txt");
    os_write(os, scratch, file, "lone");
    check(t, os_removetree(os, scratch, file) &&
             os_stat(os, scratch, file).type==STAT_MISSING, "os_removetree of a file");

    Str copy = join(&scratch, p->dir, "copy.txt");
    Str none = join(&scratch, p->dir, "none");
    Str to   = join(&scratch, p->dir, "none.txt");
    check(t, os_copyfile(os, scratch, kept[0], copy) &&
             os_read(os, &scratch, copy, 64).data=="keep", "os_copyfile");
    check(t, !os_copyfile(os, scratch, kept[1], copy) &&
             os_read(os, &scratch, copy, 64).data=="keep", "os_copyfile never over a file");
    check(t, !os_copyfile(os, scratch, keep, to) && os_stat(os, scratch, to).type==STAT_MISSING,
          "os_copyfile of a directory fails");
    check(t, !os_copyfile(os, scratch, none, to) && os_stat(os, scratch, to).type==STAT_MISSING,
          "os_copyfile of nothing fails");
    os_remove(os, scratch, copy);
    if (!win) {
        Str link = join(&scratch, p->dir, "flink");
        Proc *lp = spawnsh(p, scratch, "ln -s keep/f.txt flink", log, 1<<16);
        ProcWatch lw = {};
        b32 ok = lp && procwatch(os, p->mb, p->id, &lw, 10000) && !lw.code;
        if (lp) {
            os_procfree(os, lp);
        }
        check(t, ok && !os_copyfile(os, scratch, link, copy), "os_copyfile never through a link");
        os_remove(os, scratch, link);
    }
    removeall(os, scratch, keep);

    Slice<Str> temps = os_tempdirs(os, &scratch);
    b32        ok    = temps.len > 0;
    for (iz i = 0; i < temps.len; i++) {
        ok &= os_stat(os, scratch, temps[i]).type==STAT_DIR &&
              pathroot(temps[i], win) && (temps[i].len==1 || !issep(temps[i][temps[i].len-1], win));
    }
    check(t, ok, "os_tempdirs: directories, absolute, with no trailing separator");
    say(os, "trees done");
}

// Open files and links as themselves, in a folder of real path ws, by a
// platform or the unit tests' fake. Where there are links, ws/link and
// ws/deep/link lead to the folder outside, ws/deep/up to ws, ws/nowhere to
// none, and ws/file to a file in outside, if links to files are there too.
struct FileTest {
    Selftest *t;
    Os       *os;
    Str       ws;
    Str       outside;  // holds secret, "x", and sub, a folder
    Str       how;      // which way they are opened, for the messages
    b32       files;
};

static b32 filecheck(FileTest *f, b32 ok, Str what)
{
    if (!check(f->t, ok, what) && f->how.len) {
        say(f->os, f->how);
    }
    return ok;
}

static Real filein(Arena *a, Str dir, Str name)
{
    return {join(a, dir, name), 0};
}

// Why a file does not open, or FILE_OK, closed again.
static i32 filetry(FileTest *f, Arena scratch, Real path, i32 how)
{
    FileOpen r = os_fileopen(f->os, scratch, path, how);
    if (r.fd != -1) {
        os_fileclose(f->os, r.fd);
    }
    return r.fd==-1 ? r.err : (i32)FILE_OK;
}

static Str fileall(FileTest *f, Arena *a, iz fd)
{
    u8 *buf = allocbytes(a, 64);
    iz  n   = os_fileread(f->os, fd, 0, buf, 64);
    return n<0 ? Str{} : Str{buf, n};
}

// A folder's entries in byte order, "name/", "name@" for a link, "name?"
// for what is none of these nor a file, or "name:size", and " more" where
// some were left out.
static Str linkshow(FileTest *f, Arena *a, Real dir, iz max)
{
    Listing l = os_listlinks(f->os, a, dir, max);
    if (!l.ok) {
        return "(none)";
    }
    Dirent **ents = alloc<Dirent *>(a, l.len+1);
    iz       n    = 0;
    for (Dirent *d = l.head; d; d = d->next) {
        ents[n++] = d;
    }
    sort(ents, n, dirless, *a);
    Buf b(a, 1<<10);
    for (iz i = 0; i < n; i++) {
        print(&b, i ? Str(" ") : Str());
        print(&b, ents[i]->name);
        if (ents[i]->link) {
            print(&b, ents[i]->isdir ? Str("@/") : Str("@"));
        } else if (ents[i]->isdir || ents[i]->other) {
            putbyte(&b, ents[i]->isdir ? '/' : '?');
        } else {
            putbyte(&b, ':');
            print(&b, ents[i]->size);
        }
    }
    print(&b, l.more ? Str(" more") : Str());
    return finish(&b);
}

static void countbeat(void *n)
{
    ++*(i32 *)n;
}

static void testopenfiles(FileTest *f, Arena scratch)
{
    i32   rw    = OF_READ|OF_WRITE;
    i32   make  = OF_CREATE|rw;
    i32   fresh = OF_NEW|make;
    Os   *os    = f->os;
    Arena names = carve(&scratch, 1<<18);
    Str   dir   = join(&names, f->ws, "open");
    Real  self  = {dir, 0};
    Real  one   = filein(&names, dir, "one");
    Real  two   = filein(&names, dir, "two");
    Real  sub   = filein(&names, dir, "sub");
    Real  in    = filein(&names, dir, "sub/in");
    Real  gone  = filein(&names, dir, "gone");
    Real  under = filein(&names, dir, "gone/in");
    Real  wrong = filein(&names, dir, "one/in");
    os_mkdirs(os, scratch, self);
    os_mkdirs(os, scratch, sub);

    // What opens
    filecheck(f, filetry(f, scratch, one, OF_READ)==FILE_ENOTFOUND &&
              filetry(f, scratch, one, rw|OF_TRUNC)==FILE_ENOTFOUND, "a missing file opened");
    filecheck(f, filetry(f, scratch, under, make)==FILE_ENOTFOUND &&
              filetry(f, scratch, under, fresh)==FILE_ENOTFOUND, "a file made in no folder");
    FileOpen a = os_fileopen(os, scratch, one, fresh);
    if (!filecheck(f, a.fd!=-1, "a new file opened")) {
        return;
    }
    filecheck(f, filetry(f, scratch, one, fresh)==FILE_EEXIST &&
              filetry(f, scratch, sub, fresh)==FILE_EEXIST, "OF_NEW where something is");
    filecheck(f, filetry(f, scratch, sub, OF_READ)==FILE_ETYPE &&
              filetry(f, scratch, sub, make)==FILE_ETYPE &&
              filetry(f, scratch, sub, rw|OF_TRUNC)==FILE_ETYPE, "a folder opened");
    filecheck(f, filetry(f, scratch, wrong, OF_READ)==FILE_ENOTFOUND &&
              filetry(f, scratch, wrong, make)==FILE_ENOTFOUND, "a file under a file");

    // Read and written at offsets
    u8 buf[16] = {};
    filecheck(f, os_filewrite(os, a.fd, 0, "hello") &&
              os_filewrite(os, a.fd, 7, "you") && fileall(f, &scratch, a.fd)=="hello\0\0you",
              "os_filewrite at an offset, and past the end");
    filecheck(f, os_fileread(os, a.fd, 7, buf, 2)==2 && Str(buf, 2)=="yo" &&
              os_fileread(os, a.fd, 8, buf, 16)==2 && Str(buf, 2)=="ou",
              "os_fileread at an offset, short at the end");
    filecheck(f, !os_fileread(os, a.fd, 10, buf, 16) &&
              !os_fileread(os, a.fd, (i64)1<<62, buf, 16) &&
              !os_fileread(os, a.fd, I64MAX, buf, 16), "os_fileread past the end");
    filecheck(f, os_fileread(os, a.fd, -1, buf, 1)==-1 &&
              os_fileread(os, a.fd, -2, buf, 1)==-1 && !os_filewrite(os, a.fd, -2, "bad") &&
              !os_filewrite(os, a.fd, I64MAX, "bad"), "an offset that is none");
    Stat st = os_filestat(os, a.fd);
    Stat by = os_lstat(os, scratch, one);
    filecheck(f, st.type==STAT_FILE && st.size==10 && by.type==STAT_FILE &&
              by.size==10 && st.mtime==by.mtime && st.exec==by.exec, "os_filestat");
    filecheck(f, os_filesize(os, a.fd, 5) && fileall(f, &scratch, a.fd)=="hello" &&
              os_filesize(os, a.fd, 7) && fileall(f, &scratch, a.fd)=="hello\0\0" &&
              os_filesize(os, a.fd, 5) && !os_filesize(os, a.fd, -1), "os_filesize");
    filecheck(f, os_filesync(os, a.fd), "os_filesync");

    // At the end as it is then, whoever moved it, and not from then on
    FileOpen b = os_fileopen(os, scratch, one, OF_WRITE|OF_CREATE);
    filecheck(f, b.fd!=-1 && os_filewrite(os, a.fd, -1, "1") &&
              os_filewrite(os, b.fd, -1, "22") && os_filewrite(os, a.fd, -1, "3") &&
              os_filewrite(os, b.fd, 0, "J") && fileall(f, &scratch, a.fd)=="Jello1223",
              "appended from two handles");
    filecheck(f, os_fileread(os, b.fd, 0, buf, 1)==-1, "one open to write read");
    os_fileclose(os, b.fd);
    b = os_fileopen(os, scratch, one, OF_READ);
    filecheck(f, b.fd!=-1 && !os_filewrite(os, b.fd, 0, "bad") &&
              !os_filewrite(os, b.fd, -1, "bad") && !os_filesize(os, b.fd, 0) &&
              os_filesync(os, b.fd) && fileall(f, &scratch, b.fd)=="Jello1223",
              "one open to read written");
    os_fileclose(os, b.fd);
    filecheck(f, filetry(f, scratch, one, rw)==FILE_OK &&
              filetry(f, scratch, one, make)==FILE_OK &&
              filetry(f, scratch, one, OF_READ|OF_TRUNC)==FILE_OK &&
              os_filestat(os, a.fd).size==9 &&
              filetry(f, scratch, one, rw|OF_TRUNC)==FILE_OK && !os_filestat(os, a.fd).size,
              "OF_TRUNC alone empties, and only to write");

    // To read, and made if it is missing
    filecheck(f, filetry(f, scratch, two, OF_READ|OF_CREATE)==FILE_OK &&
              os_lstat(os, scratch, two).type==STAT_FILE &&
              os_filewrite(os, a.fd, 0, "kept") &&
              filetry(f, scratch, one, OF_READ|OF_CREATE|OF_NEW)==FILE_EEXIST,
              "a new file opened to read");
    b = os_fileopen(os, scratch, one, OF_READ|OF_CREATE);
    filecheck(f, b.fd!=-1 && fileall(f, &scratch, b.fd)=="kept" &&
              !os_filewrite(os, b.fd, 0, "bad") && os_filesize(os, a.fd, 0) &&
              os_unlink(os, scratch, two)==FILE_OK, "one that is there opened to read");
    os_fileclose(os, b.fd);

    // Open while its name goes to another file, or away
    os_filewrite(os, a.fd, 0, "first");
    filecheck(f, os_rename(os, scratch, one, two)==FILE_OK &&
              os_lstat(os, scratch, one).type==STAT_MISSING &&
              os_filewrite(os, a.fd, -1, "!") &&
              os_read(os, &scratch, two, 64).data=="first!", "renamed while open");
    os_write(os, scratch, one, "second");
    filecheck(f, os_rename(os, scratch, one, two)==FILE_OK &&
              os_read(os, &scratch, two, 64).data=="second" &&
              fileall(f, &scratch, a.fd)=="first!", "another renamed over it while open");
    os_fileclose(os, a.fd);
    a = os_fileopen(os, scratch, two, rw);
    b = os_fileopen(os, scratch, two, make);
    filecheck(f, a.fd!=-1 && b.fd!=-1 && os_unlink(os, scratch, two)==FILE_OK &&
              os_filewrite(os, b.fd, -1, "!") && fileall(f, &scratch, a.fd)=="second!",
              "removed while open");
    os_fileclose(os, b.fd);
    b32 left = os_fileopen(os, scratch, two, OF_READ).err != FILE_ENOTFOUND;
    b32 win  = HOST_WINDOWS;
    if (left && win) {
        say(os, "a removed file keeps its name until it is closed (before Windows 10 1709)");
    } else {
        filecheck(f, !left && filetry(f, scratch, two, fresh)==FILE_OK &&
                  fileall(f, &scratch, a.fd)=="second!" &&
                  os_unlink(os, scratch, two)==FILE_OK, "a new file in a removed one's place");
    }
    os_fileclose(os, a.fd);
    filecheck(f, os_lstat(os, scratch, two).type==STAT_MISSING, "gone once closed");

    // Removing and renaming, files and folders
    Real other = filein(&names, dir, "other");
    os_write(os, scratch, one, "1");
    os_write(os, scratch, in, "in");
    filecheck(f, os_unlink(os, scratch, sub)==FILE_ETYPE &&
              os_unlink(os, scratch, gone)==FILE_ENOTFOUND &&
              os_unlink(os, scratch, under)==FILE_ENOTFOUND &&
              os_unlink(os, scratch, wrong)==FILE_ENOTFOUND, "os_unlink of no file");
    filecheck(f, os_rmdir(os, scratch, sub)==FILE_ENOTEMPTY &&
              os_rmdir(os, scratch, one)==FILE_ETYPE &&
              os_rmdir(os, scratch, gone)==FILE_ENOTFOUND &&
              os_rmdir(os, scratch, under)==FILE_ENOTFOUND, "os_rmdir of no empty folder");
    filecheck(f, os_rename(os, scratch, gone, two)==FILE_ENOTFOUND &&
              os_rename(os, scratch, one, under)==FILE_ENOTFOUND &&
              os_rename(os, scratch, one, wrong)==FILE_ENOTFOUND,
              "os_rename from or to nowhere");
    filecheck(f, os_rename(os, scratch, one, sub)==FILE_ETYPE &&
              os_rename(os, scratch, sub, one)==FILE_ETYPE, "a file and a folder swapped");
    filecheck(f, os_rename(os, scratch, sub, filein(&names, sub.path, "x")) ==
              FILE_EDENIED, "a folder moved into itself");
    filecheck(f, os_rename(os, scratch, one, one)==FILE_OK &&
              os_rename(os, scratch, sub, sub)==FILE_OK, "a name taken again");
    filecheck(f, linkshow(f, &scratch, self, 9)=="one:1 sub/" &&
              os_read(os, &scratch, in, 9).data=="in", "nothing lost by those");
    os_mkdirs(os, scratch, other);
    filecheck(f, os_rename(os, scratch, sub, other)==FILE_OK &&
              linkshow(f, &scratch, other, 9)=="in:2" &&
              os_lstat(os, scratch, sub).type==STAT_MISSING, "a folder over an empty one");
    os_mkdirs(os, scratch, sub);
    filecheck(f, os_rename(os, scratch, sub, other)==FILE_ENOTEMPTY &&
              os_lstat(os, scratch, sub).type==STAT_DIR &&
              linkshow(f, &scratch, other, 9)=="in:2",
              "a folder over one not empty");
    filecheck(f, os_rename(os, scratch, one, in)==FILE_OK &&
              os_read(os, &scratch, in, 9).data=="1", "a file moved to another folder");
    Real upper = filein(&names, dir, "SUB");
    filecheck(f, os_rename(os, scratch, sub, upper)==FILE_OK &&
              linkshow(f, &scratch, self, 9)=="SUB/ other/", "a name in another case");
    filecheck(f, os_unlink(os, scratch, filein(&names, upper.path, "in"))==FILE_OK &&
              os_rmdir(os, scratch, upper)==FILE_OK &&
              os_unlink(os, scratch, filein(&names, other.path, "in"))==FILE_OK &&
              os_rmdir(os, scratch, other)==FILE_OK && linkshow(f, &scratch, self, 9)=="",
              "os_unlink and os_rmdir");

    Real nul = {concat(&names, one.path, Str("\0x")), 0};
    os_write(os, scratch, one, "1");
    filecheck(f, filetry(f, scratch, nul, OF_READ)==FILE_ENOTFOUND &&
              filetry(f, scratch, nul, make)==FILE_ENOTFOUND &&
              os_lstat(os, scratch, nul).type==STAT_MISSING &&
              os_unlink(os, scratch, nul)==FILE_ENOTFOUND &&
              os_rmdir(os, scratch, nul)==FILE_ENOTFOUND &&
              os_rename(os, scratch, nul, two)==FILE_ENOTFOUND &&
              os_rename(os, scratch, one, nul)==FILE_ENOTFOUND &&
              !os_readlink(os, &scratch, nul).data && !os_listlinks(os, &scratch, nul, 9).ok &&
              os_unlink(os, scratch, one)==FILE_OK, "a path with a null byte");
    os_rmdir(os, scratch, self);
}

// With the links: each acted on itself, and nothing beyond one reached.
static void testselflinks(FileTest *f, Arena scratch)
{
    i32   make  = OF_CREATE|OF_WRITE;
    Os   *os    = f->os;
    b32   win   = HOST_WINDOWS;
    Arena names = carve(&scratch, 1<<18);
    Real  ws    = {f->ws, 0};
    Real  plain = filein(&names, f->ws, "plain");
    os_write(os, scratch, plain, "p");

    Str want = f->files ? Str("deep/ file@ link@ nowhere@ plain:1") :
                          Str("deep/ link@ nowhere@ plain:1");
    i32 beats = 0;
    filecheck(f, linkshow(f, &scratch, ws, 9)==want &&
              os_listlinks(os, &scratch, ws, 9, countbeat, &beats).ok && beats>=4,
              "os_listlinks");
    filecheck(f, os_listlinks(os, &scratch, ws, 2).more &&
              os_listlinks(os, &scratch, ws, 2).len==2 &&
              !os_listlinks(os, &scratch, plain, 9).ok, "os_listlinks, less");

    Str  tofile    = f->files ? Str("file") : Str();
    Str  links[]   = {"link", "deep/link", "deep/up", tofile, "nowhere"};
    Str  through[] = {"secret", "sub", "sub/deeper", "link", "new"};
    for (iz i = 0; i < countof(links); i++) {
        if (!links[i].len) {
            continue;
        }
        Real self = filein(&names, f->ws, links[i]);
        filecheck(f, os_lstat(os, scratch, self).type==STAT_LINK, "a link's os_lstat");
        filecheck(f, filetry(f, scratch, self, OF_READ)==FILE_ETYPE &&
                  filetry(f, scratch, self, make)==FILE_ETYPE &&
                  filetry(f, scratch, self, make|OF_TRUNC)==FILE_ETYPE &&
                  filetry(f, scratch, self, make|OF_NEW)==FILE_EEXIST, "a link opened");
        filecheck(f, os_rmdir(os, scratch, self)==FILE_ETYPE &&
                  os_lstat(os, scratch, self).type==STAT_LINK, "os_rmdir of a link");
        filecheck(f, !os_listlinks(os, &scratch, self, 9).ok, "a link's os_listlinks");
        for (iz k = 0; k < countof(through); k++) {
            Real in = filein(&names, self.path, through[k]);
            filecheck(f, filetry(f, scratch, in, OF_READ)==FILE_ENOTFOUND &&
                      filetry(f, scratch, in, make)==FILE_ENOTFOUND &&
                      filetry(f, scratch, in, make|OF_NEW)==FILE_ENOTFOUND &&
                      filetry(f, scratch, in, OF_WRITE|OF_TRUNC)==FILE_ENOTFOUND,
                      "a file opened through a link");
            filecheck(f, os_lstat(os, scratch, in).type==STAT_MISSING &&
                      !os_readlink(os, &scratch, in).data &&
                      !os_listlinks(os, &scratch, in, 9).ok, "a file seen through a link");
            filecheck(f, os_unlink(os, scratch, in)==FILE_ENOTFOUND &&
                      os_rmdir(os, scratch, in)==FILE_ENOTFOUND, "removed through a link");
            filecheck(f, os_rename(os, scratch, in, filein(&names, f->ws, "got")) ==
                      FILE_ENOTFOUND && os_rename(os, scratch, plain, in)==FILE_ENOTFOUND,
                      "renamed through a link");
        }
    }

    // What each holds, null for what is no link
    Real link = filein(&names, f->ws, "link");
    Real file = filein(&names, f->ws, "file");
    Str  to   = os_readlink(os, &scratch, link);
    filecheck(f, to.data && normpath(&scratch, f->ws, to, win) ==
              normpath(&scratch, f->outside, ".", win), "os_readlink of a link");
    filecheck(f, !f->files || normpath(&scratch, f->ws, os_readlink(os, &scratch, file),
              win)==join(&scratch, normpath(&scratch, f->outside, ".", win), "secret"),
              "os_readlink of a link to a file");
    filecheck(f, !os_readlink(os, &scratch, plain).data &&
              !os_readlink(os, &scratch, ws).data &&
              !os_readlink(os, &scratch, filein(&names, f->ws, "gone")).data,
              "os_readlink of no link");

    // Renamed, and renamed over, as itself
    Real moved = filein(&names, f->ws, "deep/moved");
    Real dir   = filein(&names, f->ws, "dir");
    filecheck(f, os_rename(os, scratch, link, moved)==FILE_OK &&
              os_lstat(os, scratch, moved).type==STAT_LINK &&
              os_lstat(os, scratch, link).type==STAT_MISSING, "a link renamed");
    os_mkdirs(os, scratch, dir);
    filecheck(f, os_rename(os, scratch, dir, moved)==FILE_ETYPE &&
              os_rename(os, scratch, moved, dir)==FILE_ETYPE &&
              os_rmdir(os, scratch, dir)==FILE_OK, "a link and a folder swapped");
    filecheck(f, os_rename(os, scratch, moved, plain)==FILE_OK &&
              os_lstat(os, scratch, plain).type==STAT_LINK, "a link renamed over a file");
    filecheck(f, os_rename(os, scratch, plain, filein(&names, f->ws, "deep/link")) ==
              FILE_OK && linkshow(f, &scratch, filein(&names, f->ws, "deep"), 9)=="link@ up@",
              "a link renamed over a link");
    os_write(os, scratch, plain, "p");
    filecheck(f, os_rename(os, scratch, plain, filein(&names, f->ws, "deep/link")) ==
              FILE_OK && linkshow(f, &scratch, filein(&names, f->ws, "deep"), 9)=="link:1 up@",
              "a file renamed over a link");
    os_unlink(os, scratch, filein(&names, f->ws, "deep/link"));
    os_unlink(os, scratch, filein(&names, f->ws, "deep/up"));

    // Removed, also one that leads nowhere
    Real none = filein(&names, f->ws, "nowhere");
    filecheck(f, os_unlink(os, scratch, none)==FILE_OK &&
              os_unlink(os, scratch, none)==FILE_ENOTFOUND, "os_unlink of a link to nowhere");
    filecheck(f, !f->files || (os_unlink(os, scratch, file)==FILE_OK &&
              os_lstat(os, scratch, file).type==STAT_MISSING), "os_unlink of a link to a file");
    filecheck(f, linkshow(f, &scratch, ws, 9)=="deep/" &&
              linkshow(f, &scratch, {f->outside, 0}, 9)=="secret:1 sub/" &&
              os_read(os, &scratch, filein(&names, f->outside, "secret"), 9).data=="x",
              "nothing changed where links lead");
}

// Two things taking turns at one name, while it is opened.
struct FileSwap {
    Os   *os;
    Str   at;     // the name both take
    Str   mine;   // one's otherwise
    Str   other;  // and the other's
    i32   stop;   // atomic
    i32   turns;
    Group group;
    Arena mem;    // the thread's
};

static void fileswap(void *arg)
{
    FileSwap *w = (FileSwap *)arg;
    Arena     a = w->mem;
    while (!__atomic_load_n(&w->stop, __ATOMIC_RELAXED)) {
        // At uneven times, not in step with what the other thread does
        for (i64 t0 = os_ticks(w->os); os_ticks(w->os)-t0 < w->turns%32;) {}
        // On Windows a folder with a file open in it is not renamed
        if (os_rename(w->os, a, w->at, w->mine)) {
            b32 put = os_rename(w->os, a, w->other, w->at);
            w->turns += put;
            while (put && !os_rename(w->os, a, w->at, w->other)) {}
            while (!os_rename(w->os, a, w->mine, w->at)) {}
        }
    }
    leave(&w->group);
}

// The file at path, which holds "mine" where it is the test's own, opened
// while its folder, or itself, at, takes turns with other: a link to
// outside or what is in it, or a FIFO. Only its own is ever read, written
// or made.
static void testfileswap(FileTest *f, Arena *perm, Arena scratch, Str name, Str other, Str file)
{
    Os       *os = f->os;
    FileSwap *w  = alloc<FileSwap>(perm);
    w->os         = os;
    w->at         = join(perm, f->ws, name);
    w->mine       = concat(perm, w->at, "mine");
    w->other      = join(perm, f->ws, other);
    w->mem        = carve(perm, 1<<16);
    w->group.left = 1;
    b32  in     = file.len > 0;  // a folder's
    Real secret = {in ? join(&scratch, w->at, file) : w->at, 0};
    Real fresh  = filein(&scratch, w->at, "new");
    if (in) {
        os_mkdirs(os, scratch, w->at);
    }
    os_write(os, scratch, secret.path, "mine");
    if (!check(f->t, os_eventinit(&w->group.done) && os_thread(os, fileswap, w), "a swapper")) {
        return;
    }
    i32 opened = 0;
    i32 missed = 0;
    b32 ok     = 1;
    i64 end    = os_ticks(os) + 250000;
    while (os_ticks(os) < end) {
        Arena    t = scratch;
        FileOpen r = os_fileopen(os, t, secret, OF_READ);
        if (r.fd != -1) {
            ok &= fileall(f, &t, r.fd)=="mine";
            os_fileclose(os, r.fd);
        }
        opened += r.fd != -1;
        missed += r.fd == -1;
        Stat st = os_lstat(os, t, secret);
        ok &= st.type!=STAT_FILE || st.size==4;
        r = os_fileopen(os, t, secret, OF_WRITE);
        if (r.fd != -1) {
            os_filewrite(os, r.fd, 0, "mine");
            os_fileclose(os, r.fd);
        }
        if (in) {
            r = os_fileopen(os, t, fresh, OF_CREATE|OF_WRITE);
            if (r.fd != -1) {
                os_fileclose(os, r.fd);
            }
            os_unlink(os, t, fresh);
        }
    }
    __atomic_store_n(&w->stop, 1, __ATOMIC_RELAXED);
    check(f->t, waitgroup(os, &w->group, 5000), "the swapper ends");
    Buf b(&scratch, 128);
    print(&b, name);
    print(&b, " swapped ");
    print(&b, (i64)w->turns);
    print(&b, " times, the file opened ");
    print(&b, (i64)opened);
    print(&b, " times and missed ");
    print(&b, (i64)missed);
    print(&b, f->how);
    say(os, finish(&b));
    filecheck(f, w->turns && opened, "names swapped as they are opened");
    filecheck(f, ok, "only its own file read, whatever is swapped for it");
    filecheck(f, linkshow(f, &scratch, {f->outside, 0}, 9)=="secret:1 sub/" &&
              os_read(os, &scratch, filein(&scratch, f->outside, "secret"), 9).data=="x",
              "nothing written or made beyond a link swapped in");
    os_unlink(os, scratch, {w->other, 0});
    os_removetree(os, scratch, w->at);
}

// The same on the file system, both ways a platform has to open one, and
// what the fake has none of: devices, FIFOs, long paths.
static void testfilecalls(ProcTest *p, Arena *perm, Arena scratch)
{
    Os *os  = p->os;
    b32 win = HOST_WINDOWS;
    for (i32 old = 0; old < 2; old++) {
        Arena    a     = scratch;
        Arena    names = carve(&a, 1<<18);
        Str      top   = join(&names, p->dir, old ? Str("files1") : Str("files0"));
        FileTest f     = {};
        f.t       = p->t;
        f.os      = os;
        f.how     = old ? Str(" (the old way)") : Str();
        os_mkdirs(os, a, join(&names, top, "ws/deep"));
        os_mkdirs(os, a, join(&names, top, "out/sub"));
        os_write(os, a, join(&names, top, "out/secret"), "x");
        Str real  = os_realpath(os, &a, top);
        f.ws      = join(&names, normpath(&names, real, ".", win), "ws");
        f.outside = join(&names, normpath(&names, real, ".", win), "out");
        os_oldreal(os, old);
        testopenfiles(&f, a);

        // Deeper than MAX_PATH
        Str far = f.ws;
        for (i32 i = 0; i < 10; i++) {
            far = join(&names, far, "a-folder-of-thirty-five-characters.d");
        }
        Real deep = filein(&names, far, "one");
        Real to   = filein(&names, far, "two");
        filecheck(&f, os_mkdirs(os, a, Real{far, 0}) &&
                  filetry(&f, a, deep, OF_CREATE|OF_NEW|OF_WRITE)==FILE_OK &&
                  filetry(&f, a, deep, OF_READ)==FILE_OK &&
                  os_lstat(os, a, deep).type==STAT_FILE && os_rename(os, a, deep, to)==FILE_OK &&
                  linkshow(&f, &a, Real{far, 0}, 9)=="two:0" && os_unlink(os, a, to)==FILE_OK &&
                  os_rmdir(os, a, Real{far, 0})==FILE_OK, "a long path");
        os_removetree(os, a, join(&names, f.ws, "a-folder-of-thirty-five-characters.d"));

        // The root, and what is no file: a device, and a FIFO, which
        // nobody has the other end of
        Real root = {win ? takehead(f.ws, 3) : Str("/"), 0};
        filecheck(&f, os_lstat(os, a, root).type==STAT_DIR && os_listlinks(os, &a, root, 999).ok &&
                  !os_readlink(os, &a, root).data && filetry(&f, a, root, OF_READ)==FILE_ETYPE &&
                  os_unlink(os, a, root)==FILE_ETYPE, "a root");
        Real dev = {win ? Str("NUL") : Str("/dev/null"), win};
        filecheck(&f, filetry(&f, a, dev, OF_READ)==FILE_ETYPE &&
                  filetry(&f, a, dev, OF_WRITE|OF_CREATE)==FILE_ETYPE, "a device opened");

        Str cmd = win ?
            Str("cmd /c mklink /J link '..\\out' && cmd /c mklink /J swaplink '..\\out' && "
                "cmd /c mklink /J 'deep\\link' '..\\out' && cmd /c mklink /J 'deep\\up' . && "
                "mkdir gone && "
                "cmd /c mklink /J nowhere gone && rmdir gone && "
                "{ for x in file swapfilelink; do cmd /c mklink $x '..\\out\\secret'; done; "
                "true; }") :
            Str("ln -s ../out link && ln -s ../../out deep/link && ln -s .. deep/up && "
                "ln -s ../out swaplink && "
                "ln -s ../out/secret file && ln -s ../out/secret swapfilelink && "
                "ln -s gone nowhere && mkdir ../pipes && mkfifo ../pipes/fifo swapfifoother");
        cmd = concat(&names, old ? Str("cd files1/ws && ") : Str("cd files0/ws && "), cmd);
        Str       log = join(&names, top, "links.log");
        ProcWatch w   = {};
        Proc     *pr  = spawnsh(p, a, cmd, log, 1<<16);
        b32       ok  = pr && procwatch(os, p->mb, p->id, &w, 10000) && !w.code;
        if (pr) {
            os_procfree(os, pr);
        }
        if (!ok && win && find(os_read(os, &a, log, 1<<12).data, "'mklink'")>=0) {
            say(os, "no mklink (Windows XP): files without links");
        } else if (!check(p->t, ok, "links made by the shell")) {
            say(os, os_read(os, &a, log, 1<<12).data);
        } else {
            Real pipes = filein(&names, normpath(&names, real, ".", win), "pipes");
            Real fifo  = filein(&names, pipes.path, "fifo");
            i64  t0    = os_ticks(os);
            filecheck(&f, win || (filetry(&f, a, fifo, OF_READ)==FILE_ETYPE &&
                      filetry(&f, a, fifo, OF_WRITE)==FILE_ETYPE &&
                      filetry(&f, a, fifo, OF_READ|OF_WRITE)==FILE_ETYPE &&
                      os_ticks(os)-t0<1000000), "a FIFO opened");
            filecheck(&f, win || (linkshow(&f, &a, pipes, 9)=="fifo?" &&
                      os_listall(os, &a, pipes, 0, 9).ok && !os_listall(os, &a, pipes, 0, 9).len &&
                      os_lstat(os, a, fifo).type==STAT_OTHER &&
                      os_rmdir(os, a, pipes)==FILE_ENOTEMPTY &&
                      os_unlink(os, a, fifo)==FILE_OK && os_rmdir(os, a, pipes)==FILE_OK),
                      "a FIFO listed by os_listlinks alone, and its folder cleared");
            f.files = os_stat(os, a, join(&names, f.ws, "file")).type == STAT_FILE;
            testfileswap(&f, perm, a, "swap", "swaplink", "secret");
            if (f.files) {
                testfileswap(&f, perm, a, "swapfile", "swapfilelink", {});
            }
            if (!win) {
                testfileswap(&f, perm, a, "swapfifo", "swapfifoother", {});
            }

            // By its name: links on the way are followed, the last is not,
            // but to open it
            Real by = {join(&names, f.ws, "link/secret"), 1};
            filecheck(&f, filetry(&f, a, by, OF_READ)==FILE_OK &&
                      os_lstat(os, a, by).type==STAT_FILE &&
                      os_lstat(os, a, Real{join(&names, f.ws, "link"), 1}).type==STAT_LINK &&
                      linkshow(&f, &a, Real{join(&names, f.ws, "link"), 1}, 9)=="secret:1 sub/",
                      "a Real by its name");
            testselflinks(&f, a);
        }
        os_oldreal(os, 0);
        os_removetree(os, a, top);
    }
    say(os, "open files done");
}

// Terminals (os_ptyspawn): records as procwatch, with
// the ring drained as it fills, at most take bytes every 5 ms when take
// is set, as a slow consumer. Stops early once keep holds until.
struct PtyWatch {
    i32 code;
    i32 signal;
    i64 total;    // PROC_EOF's count
    i64 exitat;
    i64 eofat;
    i32 readies;  // PROC_READY records
    i64 got;      // bytes taken from the ring, and their hash in order
    u64 hash;
    iz  most;     // the longest peek
    iz  take;
    Buf keep;     // output, as long as it fits
};

static b32 ptywatch(Os *os, Mailbox *mb, Proc *pr, u64 id, PtyWatch *w, i32 ms, Str until)
{
    i64 deadline = os_ticks(os) + (i64)ms*1000;
    b32 more     = 1;  // the ring may hold output
    for (;;) {
        if (until.len && find({w->keep.data, w->keep.len}, until)>=0) {
            return 1;
        } else if (!until.len && w->exitat && w->eofat && !more) {
            return 1;
        }
        i64 left = deadline - os_ticks(os);
        if (left <= 0) {
            return 0;
        }
        mailwait(mb, more ? 5 : (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id != id) continue;
            i64 now = os_ticks(os);
            switch (r.type) {
            case PROC_READY: w->readies++;
                             more = 1;                                       break;
            case PROC_EXIT:  w->exitat = now;
                             w->code   = get32(r.data);
                             w->signal = get32(cuthead(r.data, 4));          break;
            case PROC_EOF:   w->eofat = now;
                             w->total = get64(r.data);
                             more     = 1;                                   break;
            }
        }
        iz budget = w->take ? w->take : (iz)((uz)-1 >> 1);
        for (;;) {
            Str s = os_ptypeek(os, pr, 0);
            if (!s.len) {
                more = 0;
                break;
            } else if (!budget) {
                break;
            }
            s = s.len<budget ? s : takehead(s, budget);
            budget -= s.len;
            w->most = s.len>w->most ? s.len : w->most;
            w->got += s.len;
            w->hash = hashmore(w->hash, s);
            if (w->keep.a && w->keep.len+s.len<=w->keep.cap) {
                print(&w->keep, s);
            }
            os_ptytake(os, pr, s.len);
        }
    }
}

static Proc *ptysh(ProcTest *p, Arena scratch, Str command, PtySize z, iz ring)
{
    ShellCmd sc = shellcmd(&scratch, &p->te.shell, p->te.windows, command);
    Spawn    sp = {};
    sp.argv     = sc.argv;
    sp.cmdline  = sc.cmdline;
    sp.cwd      = p->dir;
    sp.env      = p->env;
    sp.mbox     = p->mb;
    sp.id       = ++p->id;
    return os_ptyspawn(p->os, &sp, z, ring, scratch);
}

// The first two numbers in s after a marker, as "N M"
static Int ptynum(Str s, Str marker, i32 which)
{
    iz at = find(s, marker);
    if (at < 0) {
        return {};
    }
    Cut c = cut(trimleft(cuthead(s, at+marker.len)), ' ');
    c = which ? cut(c.tail, '\r') : c;
    return parseint(trim(which ? cut(c.head, '\n').head : c.head));
}

// ConPTY renders what its client writes anew, as escapes over a screen,
// so output compares as text: s without escape sequences or CR.
static Str vtplain(Arena *a, Str s)
{
    Buf b(a, s.len);
    for (iz i = 0; i < s.len;) {
        u8 c = s[i++];
        if (c == '\r') {
            continue;
        } else if (c != 0x1b) {
            print(&b, Str{&c, 1});
        } else if (i<s.len && s[i]=='[') {  // CSI: to its final byte
            for (i++; i<s.len && (s[i]<0x40 || s[i]>0x7e); i++) {}
            i += i < s.len;
        } else if (i<s.len && s[i]==']') {  // OSC: to BEL or ST
            for (i++; i<s.len && s[i]!=7 && s[i]!=0x1b; i++) {}
            i += i<s.len && s[i]==7;
            i += 2*(i<s.len && s[i]==0x1b);
        } else {
            i += i < s.len;
        }
    }
    return finish(&b);
}

// A copy of this program in dir that runs as a console program, which
// ConPTY attaches, as a GUI program it never does: the same image with
// its PE header's subsystem changed from GUI (2) to console (3).
static Str consolecopy(Os *os, Arena *perm, Str dir)
{
    Str   path    = join(perm, dir, "probe.exe");
    Arena scratch = *perm;  // after the result, so as not to overlap it
    Str   exe     = os_exepath(os, &scratch);
    Str   img     = os_read(os, &scratch, exe, (iz)1<<30).data;
    u32   pe      = img.len>=64 ? (u32)get32(cuthead(img, 0x3c)) : 0;
    iz    at      = (iz)pe + 24 + 68;  // the optional header's Subsystem
    if (!pe || pe>(u32)img.len || at+2>img.len || img[pe]!='P' || img[pe+1]!='E' || img[pe+2] || img[pe+3]) {
        return {};
    } else if (img[at]==2 && !img[at+1]) {
        img.data[at] = 3;
    }
    return os_write(os, scratch, path, img) ? path : Str{};
}

static Proc *ptyprobe(ProcTest *p, Arena scratch, Str probe, PtySize z, iz ring)
{
    Slice<Str> argv = {};
    argv = push(&scratch, argv, probe);
    argv = push(&scratch, argv, Str("--tty-probe"));
    Spawn sp = {};
    sp.argv  = argv;
    sp.cwd   = p->dir;
    sp.env   = p->env;
    sp.mbox  = p->mb;
    sp.id    = ++p->id;
    return os_ptyspawn(p->os, &sp, z, ring, scratch);
}

// Whether the text of w's output so far has until, waiting for it.
static b32 ptysees(ProcTest *p, Proc *pr, PtyWatch *w, Arena scratch, Str until, i32 ms)
{
    i64 deadline = os_ticks(p->os) + (i64)ms*1000;
    for (;;) {
        Str raw = {w->keep.data, w->keep.len};
        if (find(raw, until) >= 0) {
            return 1;
        } else if (raw.len<=256<<10 && find(vtplain(&scratch, raw), until)>=0) {
            return 1;
        } else if (os_ticks(p->os) >= deadline) {
            return 0;
        }
        ptywatch(p->os, p->mb, pr, p->id, w, 20, "\x01");  // never found
    }
}

// Terminals on Windows, through ConPTY and --tty-probe, which reads key
// events and so sees a resize, and stands in for a shell's jobs.
static void testconpty(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;
    if (!os_ptyable(os)) {
        say(os, "terminals skipped: no ConPTY before Windows 10 1809");
        Proc *pr = ptysh(p, scratch, "exit 0", {80, 24, 0, 0}, 1<<16);
        check(t, !pr, "os_ptyspawn refuses without ConPTY");
        return;
    }
    PtySize z     = {80, 24, 640, 384};
    iz      kb    = 1<<10;
    Str     probe = consolecopy(os, &scratch, p->dir);
    if (!check(t, probe.len>0, "a console copy of this program, for --tty-probe")) {
        return;
    }

    // Its size, input, output, and exit status, all intact at the end
    Proc *pr = ptyprobe(p, scratch, probe, z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of the probe")) {
        say(os, os_lasterr(os, &scratch));
        return;
    }
    PtyWatch w = {};
    w.keep = Buf(&scratch, 64*kb);
    check(t, ptysees(p, pr, &w, scratch, "probe ready\n", 5000), "the probe starts");
    check(t, os_procwrite(os, pr, "size\r"), "os_procwrite types");
    check(t, ptysees(p, pr, &w, scratch, "size 80x24 ", 5000), "the size given");
    os_procwrite(os, pr, "echo done\rexit 3\r");
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "it exits, and the terminal reads EOF");
    Str got = vtplain(&scratch, {w.keep.data, w.keep.len});
    check(t, find(got, "\ndone\n")>=0, "output written just before exit");
    check(t, w.code==3 && !w.signal, "its exit status arrives");
    check(t, w.total==w.got && w.readies>0, "PROC_EOF counts the bytes the ring held");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // The shell's last output arrives every time
    i32 lost = 0;
    for (i32 i = 0; i < 10; i++) {
        pr = ptysh(p, scratch, "echo 0123456789abcdef", z, 64*kb);
        if (!pr) {
            lost++;
            continue;
        }
        PtyWatch x = {};
        x.keep = Buf(&scratch, 4*kb);
        b32 ok = ptywatch(os, p->mb, pr, p->id, &x, 5000, {});
        lost += !ok || find(vtplain(&scratch, {x.keep.data, x.keep.len}), "0123456789abcdef")<0;
        os_letgo(os, pr);
        os_procfree(os, pr);
    }
    check(t, !lost, "the shell's last output arrives, 10 times in 10");

    // cmd, interactive, found on the PATH (as C:/.../cmd.exe, which it
    // must not read as "/c md.exe"), and typed into
    {
        Spawn sp = {};
        sp.argv  = push(&scratch, sp.argv, Str("cmd.exe"));
        sp.argv  = push(&scratch, sp.argv, Str("/d"));
        sp.cwd   = p->dir;
        sp.env   = p->env;
        sp.mbox  = p->mb;
        sp.id    = ++p->id;
        pr = os_ptyspawn(os, &sp, z, 64*kb, scratch);
        PtyWatch x = {};
        x.keep = Buf(&scratch, 16*kb);
        b32 ok = pr && ptysees(p, pr, &x, scratch, ">", 5000);
        ok = ok && os_procwrite(os, pr, "echo from %OS%& exit 4\r");
        ok = ok && ptywatch(os, p->mb, pr, p->id, &x, 5000, {});
        got = vtplain(&scratch, {x.keep.data, x.keep.len});
        check(t, ok && find(got, "\nfrom Windows_NT")>=0 && x.code==4, "cmd.exe at its prompt, typed into");
        if (pr) {
            os_letgo(os, pr);
            os_procfree(os, pr);
        }
    }

    // A resize reaches the console as an event, busy while a child of
    // its own runs, idle at the probe's own read
    pr = ptyprobe(p, scratch, probe, z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of the probe again")) return;
    w = {};
    w.keep = Buf(&scratch, 64*kb);
    b32 ready = ptysees(p, pr, &w, scratch, "probe ready\n", 5000);
    PtySize big = {100, 30, 1000, 480};
    check(t, ready && os_ptyresize(os, pr, big), "os_ptyresize");
    check(t, ptysees(p, pr, &w, scratch, "winch 100x30\n", 5000), "the program sees the new size");
    check(t, !os_ptybusy(os, pr), "not busy at the probe's first read");
    // Windows takes what starts within 200 ms as part of the shell (a
    // launcher's), which nothing typed at a prompt is
    ptywatch(os, p->mb, pr, p->id, &w, 300, "\x01");
    os_procwrite(os, pr, "busy 1500\r");
    b32 busy = 0;
    for (i64 end = os_ticks(os)+1200000; !busy && os_ticks(os)<end;) {
        busy = os_ptybusy(os, pr);
        ptywatch(os, p->mb, pr, p->id, &w, 10, "\x01");
    }
    check(t, busy, "os_ptybusy while a child runs");
    check(t, ptysees(p, pr, &w, scratch, "busy done\n", 5000), "the child ends");
    b32 idle = 0;
    for (i64 end = os_ticks(os)+1000000; !idle && os_ticks(os)<end;) {
        idle = !os_ptybusy(os, pr);
        ptywatch(os, p->mb, pr, p->id, &w, 10, "\x01");
    }
    check(t, idle, "not busy at the probe's own read");

    // A flood through a small ring, taken slowly: every line arrives
    iz n = 1<<20;
    os_procwrite(os, pr, "flood 1048576\r");
    PtyWatch f = {};
    f.take = 16*kb;
    f.keep = Buf(&scratch, 4*n);
    i64 t0 = os_ticks(os);
    b32 end = ptysees(p, pr, &f, scratch, "flood end", 60000);
    check(t, end, "the flood ends");
    got = vtplain(&scratch, {f.keep.data, f.keep.len});
    iz at = find(got, "abcdefghijklmnopqrstuvwxyzabcdef");
    u8 *want = alloc<u8>(&scratch, n);
    for (iz i = 0; i < n; i++) {
        want[i] = (u8)(i%64==63 ? '\n' : 'a' + (i/64 + i%64)%26);
    }
    b32 same = at>=0 && got.len-at>=n && Str{got.data+at, n}==Str{want, n};
    check(t, same, "every line arrives, in order");
    report(os, scratch, "terminal flood taken slowly in", millis(os_ticks(os)-t0), 0, " ms");
    os_procwrite(os, pr, "exit 0\r");
    check(t, ptywatch(os, p->mb, pr, p->id, &f, 5000, {}) && f.code==0, "the probe exits");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // Closing hangs up: CTRL_CLOSE_EVENT to the console's clients, while
    // a detached child goes on
    Str hup = join(&scratch, p->dir, "hup.log");
    pr = ptyprobe(p, scratch, probe, z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of a probe to hang up")) return;
    w = {};
    w.keep = Buf(&scratch, 64*kb);
    os_procwrite(os, pr, concat(&scratch, concat(&scratch, "hup ", hup), "\rnohup 3\r"));
    ready = ptysees(p, pr, &w, scratch, "hup set\n", 5000) &&
            ptysees(p, pr, &w, scratch, "nohup ", 5000) &&
            ptysees(p, pr, &w, scratch, "\n", 5000);
    Int child = ptynum(vtplain(&scratch, {w.keep.data, w.keep.len}), "nohup ", 0);
    if (!check(t, ready && child.ok && child.val>0, "the probe tells its child's pid")) {
        os_kill(os, pr, 1);
        os_procfree(os, pr);
        return;
    }
    u64 hupid = p->id;
    os_letgo(os, pr);
    os_procfree(os, pr);
    i32 code  = -1;
    b32 ended = 0;
    for (i64 stop = os_ticks(os)+5000000; !ended && os_ticks(os)<stop;) {
        mailwait(p->mb, 10);
        Mail m = mailtake(p->mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id==hupid && r.type==PROC_EXIT) {
                code  = get32(r.data);
                ended = 1;
            }
        }
    }
    check(t, ended && code==129, "the probe hears the hang-up and exits");
    check(t, trim(os_read(os, &scratch, hup, 1<<10).data)=="hup", "its handler ran");
    check(t, os_pidalive(os, (i32)child.val), "a detached child goes on");
    // It runs from probe.exe in the test's folder, which can't be removed
    // while it lives: let it finish its nap.
    for (i64 stop = os_ticks(os)+6000000;
         os_pidalive(os, (i32)child.val) && os_ticks(os)<stop;) {
        mailwait(p->mb, 50);
    }
    check(t, !os_pidalive(os, (i32)child.val), "the detached child ends its nap");

    // A hard kill ends the job, its children with it
    pr = ptyprobe(p, scratch, probe, z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of a probe to kill")) return;
    w = {};
    w.keep = Buf(&scratch, 64*kb);
    os_procwrite(os, pr, "nohup 30\r");
    ready = ptysees(p, pr, &w, scratch, "nohup ", 5000) &&
            ptysees(p, pr, &w, scratch, "\n", 5000);
    child = ptynum(vtplain(&scratch, {w.keep.data, w.keep.len}), "nohup ", 0);
    check(t, ready && child.ok && child.val>0, "the probe tells its child's pid");
    os_kill(os, pr, 1);
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "a hard kill ends it");
    check(t, w.code == 1, "it was terminated");
    b32 gone = 0;
    for (i64 stop = os_ticks(os)+2000000; child.ok && !gone && os_ticks(os)<stop;) {
        gone = !os_pidalive(os, (i32)child.val);
        mailwait(p->mb, 10);
        mailtake(p->mb);
    }
    check(t, gone, "its child is swept too");
    os_procfree(os, pr);
}

static void testpty(ProcTest *p, Arena scratch)
{
    Selftest *t  = p->t;
    Os       *os = p->os;
    if (HOST_WINDOWS) {
        testconpty(p, scratch);
        return;
    }
    PtySize z  = {80, 24, 640, 384};
    iz      kb = 1<<10;

    // Its size, its output, its exit status, all intact at the end
    Proc *pr = ptysh(p, scratch, "stty size; printf done; exit 3", z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of the shell")) {
        say(os, os_lasterr(os, &scratch));
        return;
    }
    PtyWatch w = {};
    w.keep = Buf(&scratch, 4*kb);
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "it exits, and the terminal reads EOF");
    Str got = {w.keep.data, w.keep.len};
    check(t, got=="24 80\r\ndone", "the size given, and output written just before exit");
    check(t, w.code==3 && !w.signal, "its exit status arrives");
    check(t, w.total==w.got && w.readies>0, "PROC_EOF counts the bytes the ring held");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // Output written just before the last close of the terminal arrives
    // every time (macOS may drop it)
    i32 lost = 0;
    for (i32 i = 0; i < 20; i++) {
        pr = ptysh(p, scratch, "printf 0123456789abcdef", z, 64*kb);
        if (!pr) {
            lost++;
            continue;
        }
        PtyWatch x = {};
        x.keep = Buf(&scratch, kb);
        b32 ok = ptywatch(os, p->mb, pr, p->id, &x, 5000, {});
        lost += !ok || Str{x.keep.data, x.keep.len}!="0123456789abcdef";
        os_letgo(os, pr);
        os_procfree(os, pr);
    }
    check(t, !lost, "the last output arrives intact, 20 times in 20");

    // A resize tells the foreground (SIGWINCH), and input reaches it
    pr = ptysh(p, scratch,
               "trap 'stty size; exit 0' WINCH; echo ready; "
               "while :; do sleep 0.05; done", z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn waiting for SIGWINCH")) return;
    w = {};
    w.keep = Buf(&scratch, 4*kb);
    b32 ready = ptywatch(os, p->mb, pr, p->id, &w, 5000, "ready\r\n");
    PtySize big = {100, 30, 1000, 480};
    check(t, ready && os_ptyresize(os, pr, big), "os_ptyresize");
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "SIGWINCH ends it");
    got = {w.keep.data, w.keep.len};
    check(t, find(got, "30 100\r\n")>=0 && w.code==0, "the program sees the new size");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // Busy while a job of its own has the foreground, idle reading input
    pr = ptysh(p, scratch,
               "set -m; echo ready; sleep 1; echo back; read x; echo \"[$x]\"",
               z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn with job control")) return;
    w = {};
    w.keep = Buf(&scratch, 4*kb);
    ready = ptywatch(os, p->mb, pr, p->id, &w, 5000, "ready\r\n");
    b32 busy = 0;
    for (i64 end = os_ticks(os)+800000; ready && !busy && os_ticks(os)<end;) {
        busy = os_ptybusy(os, pr);
        mailwait(p->mb, 10);
    }
    check(t, busy, "os_ptybusy while a job runs");
    ready = ptywatch(os, p->mb, pr, p->id, &w, 5000, "back\r\n");
    b32 idle = 0;
    for (i64 end = os_ticks(os)+1000000; ready && !idle && os_ticks(os)<end;) {
        idle = !os_ptybusy(os, pr);
        mailwait(p->mb, 10);
    }
    check(t, idle, "not busy at the shell's own read");
    check(t, os_procwrite(os, pr, "typed\r"), "os_procwrite types");
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "the shell reads it and exits");
    got = {w.keep.data, w.keep.len};
    check(t, find(got, "typed\r\n[typed]\r\n")>=0, "input echoes, and arrives");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // A flood through a small ring, taken slowly: the reader stops while
    // the ring is full, the child with it, and every byte arrives
    i32 lines = 100000;
    u64 want  = 0;
    i64 bytes = 0;
    for (i32 i = 0; i < lines; i++) {
        u8  num[16];
        Buf b = {};
        b.data = num;
        b.cap  = countof(num);
        print(&b, (i64)i);
        print(&b, "\n");
        want   = hashmore(want, {b.data, b.len});
        bytes += b.len;
    }
    Buf cmd(&scratch, 256);
    print(&cmd, "stty -opost; i=0; awk 'BEGIN { for (i = 0; i < ");
    print(&cmd, (i64)lines);
    print(&cmd, "; i++) print i }'");
    pr = ptysh(p, scratch, finish(&cmd), z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn of a flood")) return;
    w = {};
    w.take = 16*kb;
    i64 t0 = os_ticks(os);
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 60000, {}), "the flood ends");
    check(t, w.got==bytes && w.hash==want, "every byte arrives, in order");
    check(t, w.code == 0, "the flood exits cleanly");
    report(os, scratch, "terminal flood taken slowly in", millis(os_ticks(os)-t0), 0, " ms");
    os_letgo(os, pr);
    os_procfree(os, pr);

    // Closing hangs up: SIGHUP to the shell, which a trap sees, while
    // what ignores it (nohup) goes on, and the reaper, let go, ends. The
    // shell is ready only once nohup's child has started, its SIGHUP
    // ignored: under load the hang-up could otherwise beat nohup to it.
    // The nap outlasts the waits below and is left to finish, as no pid
    // the shell reports is ever signaled.
    Str hup = join(&scratch, p->dir, "hup.log");
    Str noh = join(&scratch, p->dir, "nohup.ready");
    Buf hc(&scratch, 1024);
    print(&hc, "trap 'echo hup >\"");
    print(&hc, hup);
    print(&hc, "\"; exit 7' HUP; nohup sh -c ': >\"$0\"; exec sleep 30' \"");
    print(&hc, noh);
    print(&hc, "\" >/dev/null 2>&1 & while [ ! -e \"");
    print(&hc, noh);
    print(&hc, "\" ]; do sleep 0.01; done; "
               "echo ready $! $PPID; while :; do sleep 0.05; done");
    pr = ptysh(p, scratch, finish(&hc), z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn trapping SIGHUP")) return;
    w = {};
    w.keep = Buf(&scratch, 4*kb);
    ready = ptywatch(os, p->mb, pr, p->id, &w, 5000, "\r\n");
    got = {w.keep.data, w.keep.len};
    Int child  = ptynum(got, "ready ", 0);
    Int reaper = ptynum(got, "ready ", 1);
    if (!check(t, ready && child.ok && reaper.ok && child.val>1 && reaper.val>1,
               "the shell tells its child's pid and its reaper's")) {
        os_kill(os, pr, 1);
        os_procfree(os, pr);
        return;
    }
    u64 hupid = p->id;
    os_letgo(os, pr);
    os_procfree(os, pr);
    PtyWatch h = {};
    b32 ended = 0;
    for (i64 end = os_ticks(os)+5000000; !ended && os_ticks(os)<end;) {
        mailwait(p->mb, 10);
        Mail m = mailtake(p->mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id==hupid && r.type==PROC_EXIT) {
                h.code = get32(r.data);
                ended  = 1;
            }
        }
    }
    check(t, ended && h.code==7, "the shell traps SIGHUP and exits");
    check(t, trim(os_read(os, &scratch, hup, 1<<10).data)=="hup", "its trap ran");
    b32 gone = 0;
    for (i64 end = os_ticks(os)+2000000; !gone && os_ticks(os)<end;) {
        gone = !os_pidalive(os, (i32)reaper.val);
        mailwait(p->mb, 10);
        mailtake(p->mb);
    }
    check(t, gone, "its reaper, let go, ends");
    check(t, os_pidalive(os, (i32)child.val), "what nohup started goes on");

    // A hard kill sweeps the shell's session, its jobs with it
    pr = ptysh(p, scratch, "sleep 30 & echo ready $!; wait", z, 64*kb);
    if (!check(t, pr!=0, "os_ptyspawn with a job")) return;
    w = {};
    w.keep = Buf(&scratch, 4*kb);
    ready = ptywatch(os, p->mb, pr, p->id, &w, 5000, "\r\n");
    child = ptynum({w.keep.data, w.keep.len}, "ready ", 0);
    check(t, ready && child.ok && child.val>1, "the shell tells its job's pid");
    os_kill(os, pr, 1);
    check(t, ptywatch(os, p->mb, pr, p->id, &w, 5000, {}), "a hard kill ends it");
    check(t, w.signal==9 || w.code==-1, "it died of KILL");
    gone = 0;
    for (i64 end = os_ticks(os)+2000000; child.ok && !gone && os_ticks(os)<end;) {
        gone = !os_pidalive(os, (i32)child.val);
        mailwait(p->mb, 10);
        mailtake(p->mb);
    }
    check(t, gone, "its job is swept too");
    os_procfree(os, pr);
}

static void testprocs(Selftest *t, Arena *perm, Arena scratch, Str dir)
{
    Os       *os = t->os;
    ProcTest *p  = alloc<ProcTest>(perm);
    p->t   = t;
    p->os  = os;
    p->mb  = newmailbox(perm, 1<<20, 0, 0);
    p->dir = dir;
    Str exe = os_exepath(os, perm);
    Str path = os_getenv(os, perm, "PATH");
    p->te.windows = HOST_WINDOWS;
    p->te.shell   = findshell(os, perm, scratch, parentdir(exe), path, HOST_WINDOWS, {});
    p->env = shellenv(perm, os_environ(os, perm), HOST_WINDOWS, {});
    if (!check(t, p->mb!=0, "newmailbox")) return;
    {
        Buf b(&scratch, 256);
        print(&b, "shell ");
        print(&b, p->te.shell.path);
        say(os, finish(&b));
    }
    if (p->te.shell.kind!=SHELL_SH && p->te.shell.kind!=SHELL_BUSYBOX) {
        say(os, "no POSIX shell: process tests skipped");
        return;
    }
    testspawn(p, scratch);
    testquiet(p, scratch);
    testbulk(p, scratch);
    testholder(p, scratch);
    testletgo(p, scratch);
    testlaunch(p, scratch);
    testladder(p, scratch);
    testoverhead(p, scratch);
    testresponsible(p, scratch);
    testspawnio(p, scratch);
    testrealpaths(p, scratch);
    testtrees(p, scratch);
    testfilecalls(p, perm, scratch);
    testpty(p, scratch);
}


// HTTP

struct HttpWatch {
    i32 status;
    i32 err;
    Str errtext;
    i64 bytes;
    i64 headat;
    i64 doneat;
};

static b32 httpwatch(Os *os, Mailbox *mb, u64 id, HttpWatch *w, i32 ms, Arena *a)
{
    i64 deadline = os_ticks(os) + (i64)ms*1000;
    while (!w->doneat) {
        i64 left = deadline - os_ticks(os);
        if (left <= 0) {
            return 0;
        }
        mailwait(mb, (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id != id) continue;
            switch (r.type) {
            case HTTP_HEAD: w->status = get32(r.data);
                            w->headat = os_ticks(os);       break;
            case HTTP_BODY: w->bytes += r.data.len;         break;
            case HTTP_DONE: w->err     = get32(r.data);
                            w->errtext = clone(a, cuthead(r.data, 4));
                            w->doneat  = os_ticks(os);      break;
            }
        }
    }
    return 1;
}

static void testhttp(Selftest *t, Arena *perm, Arena scratch, Str base)
{
    Os      *os = t->os;
    Mailbox *mb = newmailbox(perm, 1<<20, 0, 0);
    u64      id = 1000;
    if (!check(t, mb!=0, "newmailbox")) return;

    // Throughput: 100 MiB of body over loopback, else 8 MiB, since the
    // provider may be across a slow network (Windows XP: no listening)
    {
        Url u = parseurl(base);
        u8  ip[4];
        b32 loop = equalfold(u.host, "localhost") || u.host=="[::1]" ||
                   (ipv4(u.host, ip) && ip[0]==127);
        i64 mib  = loop ? 100 : 8;
        Buf url(&scratch, base.len + 64);
        print(&url, base);
        print(&url, "/fake/bytes?n=");
        print(&url, mib<<20);
        Buf what(&scratch, 64);
        print(&what, mib);
        print(&what, " MiB");
        Str size = finish(&what);

        HttpReq r = {};
        r.method    = "GET";
        r.url       = finish(&url);
        r.connectms = 5000;
        r.maxbytes  = (i64)200 << 20;
        r.mbox      = mb;
        r.id        = ++id;
        i64   t0 = os_ticks(os);
        Http *h  = os_http(os, &r, scratch);
        if (check(t, h!=0, "os_http")) {
            HttpWatch w = {};
            check(t, httpwatch(os, mb, id, &w, 60000, &scratch),
                  concat(&scratch, size, " arrives"));
            i64 dt = os_ticks(os) - t0;
            check(t, w.status==200 && !w.err && w.bytes==mib<<20,
                  concat(&scratch, size, " body intact"));
            os_httpfree(os, h);
            Str label = concat(&scratch, size, " over HTTP in");
            report(os, scratch, label, millis(dt), 0, " ms");
        }
    }

    // Cancel while the server stalls: before the head, after a POST body
    // (the content provider path), and in the middle of a body
    Str stalls[] = {"/fake/stall", "/fake/stallbody"};
    for (iz k = 0; k < countof(stalls); k++) {
        for (i32 post = 0; post < 2; post++) {
            HttpReq r = {};
            r.method    = post ? Str("POST") : Str("GET");
            r.url       = concat(&scratch, base, stalls[k]);
            r.body      = post ? Str("{\"x\":1}") : Str{};
            r.headers   = "Content-Type: application/json\r\n";
            r.connectms = 5000;
            r.maxbytes  = 1<<20;
            r.mbox      = mb;
            r.id        = ++id;
            Http *h = os_http(os, &r, scratch);
            if (!check(t, h!=0, "os_http")) continue;
            HttpWatch w = {};
            httpwatch(os, mb, id, &w, 300, &scratch);
            b32 early = w.doneat != 0;
            i64 t0 = os_ticks(os);
            os_httpcancel(os, h);
            i64 ret = os_ticks(os) - t0;
            b32 ok = httpwatch(os, mb, id, &w, 2000, &scratch);
            i64 dt = w.doneat - t0;
            Buf what(&scratch, 128);
            print(&what, "cancel during ");
            print(&what, stalls[k]);
            print(&what, post ? Str(" (POST)") : Str(" (GET)"));
            Str label = finish(&what);
            check(t, !early, concat(&scratch, label, ": the stall holds"));
            check(t, ret < 20000, concat(&scratch, label, ": os_httpcancel returns at once"));
            check(t, ok && w.err==HTTP_ECANCEL, concat(&scratch, label, ": reports a cancel"));
            check(t, ok && dt<100000, concat(&scratch, label, ": done within 100 ms"));
            Str done = concat(&scratch, label, ": done after");
            report(os, scratch, done, millis(dt), 2, " ms");
            os_httpfree(os, h);
        }
    }

    // A refused connection fails fast
    {
        HttpReq r = {};
        r.method    = "GET";
        r.url       = "http://127.0.0.1:9/";
        r.connectms = 2000;
        r.maxbytes  = 1<<20;
        r.mbox      = mb;
        r.id        = ++id;
        Http *h = os_http(os, &r, scratch);
        if (check(t, h!=0, "os_http")) {
            HttpWatch w = {};
            check(t, httpwatch(os, mb, id, &w, 5000, &scratch) && w.err==HTTP_ECONNECT,
                  "a refused connection reports HTTP_ECONNECT");
            os_httpfree(os, h);
        }
    }
    say(os, "http done");
}

// Session locks exclude even within one process, since each lock is its
// own open file (flock) or handle (sharing).
static void testlocks(Selftest *t, Arena scratch, Str dir)
{
    Os *os   = t->os;
    Str path = join(&scratch, dir, "lock");
    check(t, !os_lockheld(os, scratch, path), "a missing lock file is not held");
    iz lock = os_lockfile(os, scratch, path);
    check(t, lock >= 0, "os_lockfile takes a lock");
    check(t, os_lockheld(os, scratch, path), "os_lockheld sees it");
    i64 t0 = os_ticks(os);
    check(t, os_lockfile(os, scratch, path) < 0, "a second lock fails");
    check(t, os_ticks(os)-t0 < 100000, "and fails at once");
    if (lock >= 0) {
        os_unlockfile(os, lock);
    }
    check(t, !os_lockheld(os, scratch, path), "os_unlockfile releases it");
    lock = os_lockfile(os, scratch, path);
    check(t, lock >= 0, "the lock is taken again");
    if (lock >= 0) {
        os_unlockfile(os, lock);
    }
    say(os, "locks done");
}

// Local endpoints: a listener, connections both ways, ends and breaks.

struct ConnWatch {
    Conn *c;       // a connection accepted, from CONN_NEW
    u64   id;
    Buf   got;     // its data, in order
    b32   eof;
};

// Collect records for one connection until the condition holds or ms
// pass. Returns 1 if it held. Another connection's records are dropped.
static b32 connwatch(Os *os, Mailbox *mb, ConnWatch *w, i32 ms, b32 (*done)(ConnWatch *))
{
    i64 deadline = os_ticks(os) + (i64)ms*1000;
    while (!done(w)) {
        i64 left = deadline - os_ticks(os);
        if (left <= 0) {
            return 0;
        }
        mailwait(mb, (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.type==CONN_NEW && !w->c) {
                copybytes(&w->c, r.data.data, sizeof(w->c));
                w->id = r.id;
            } else if (r.type==CONN_DATA && r.id==w->id) {
                print(&w->got, r.data);
            } else if (r.type==CONN_EOF && r.id==w->id) {
                w->eof = 1;
            }
        }
    }
    return 1;
}

static b32 hasconn(ConnWatch *w) { return w->c != 0; }
static b32 has10(ConnWatch *w)   { return w->got.len >= 10; }
static b32 haseof(ConnWatch *w)  { return w->eof; }
static b32 hasbody(ConnWatch *w)  // of 10 bytes
{
    iz end = find(finish(&w->got), "\r\n\r\n");
    return w->c && end>=0 && w->got.len>=end+4+10;
}

static void testendpoints(Selftest *t, Arena *perm, Arena scratch, Str dir)
{
    Os *os    = t->os;
    Str state = join(&scratch, dir, "state-with-a-long-name-to-go-through-a-link");
    os_mkdirs(os, scratch, state);
    Str ep = os_endpoint(os, &scratch, state, "selftest");
    if (!check(t, ep.len>0, "os_endpoint")) {
        return;
    }
    Str again = os_endpoint(os, &scratch, state, "selftest");
    check(t, ep==again, "os_endpoint is stable");
    check(t, !os_listening(os, scratch, ep), "nobody listens yet");

    Mailbox  *sm = newmailbox(perm, 1<<16, 0, 0);   // the server's
    Mailbox  *cm = newmailbox(perm, 1<<16, 0, 0);   // the client's
    check(t, !os_connect(os, scratch, ep, cm, 1), "os_connect fails with nobody there");
    Listener *l  = os_listen(os, scratch, ep, sm);
    if (!check(t, l!=0, "os_listen")) {
        return;
    }
    ConnWatch *sw = alloc<ConnWatch>(perm, 2);
    ConnWatch *cw = alloc<ConnWatch>(perm);
    for (i32 i = 0; i < 2; i++) {
        sw[i].got = Buf(perm, 1<<21);
    }
    cw->got = Buf(perm, 1<<21);

    // Data both ways, a megabyte from the server, then its end
    Conn *c = os_connect(os, scratch, ep, cm, 7);
    cw->c  = c;
    cw->id = 7;
    if (!check(t, c!=0, "os_connect")) {
        os_unlisten(os, l);
        return;
    }
    check(t, connwatch(os, sm, sw, 5000, hasconn), "the server accepts it");
    os_connwrite(os, c, "0123456789");
    check(t, connwatch(os, sm, sw, 5000, has10), "the server reads it");
    check(t, sw[0].got.len==10 && Str{sw[0].got.data, 10}=="0123456789",
          "in order and whole");
    Str mega = {allocbytes(&scratch, 1<<20), 1<<20};
    for (iz i = 0; i < mega.len; i++) {
        mega[i] = (u8)(i * 7);
    }
    os_connwrite(os, sw[0].c, takehead(mega, 1000));
    os_connwrite(os, sw[0].c, cuthead(mega, 1000));
    os_connwrite(os, sw[0].c, {});  // the end, after the queue
    check(t, connwatch(os, cm, cw, 10000, haseof), "the client reads to the end");
    check(t, finish(&cw->got)==mega, "a megabyte, intact");
    check(t, !os_connwrite(os, sw[0].c, "x"), "nothing more after the end");
    os_connclose(os, c);
    os_connclose(os, sw[0].c);

    // A client breaking its connection ends the server's
    c = os_connect(os, scratch, ep, cm, 8);
    check(t, connwatch(os, sm, sw+1, 5000, hasconn), "another is accepted");
    if (c) {
        os_connclose(os, c);
    }
    check(t, connwatch(os, sm, sw+1, 5000, haseof), "its break is seen");
    if (sw[1].c) {
        os_connclose(os, sw[1].c);
    }

    // Probes, which the listener may or may not see, then the end
    check(t, os_listening(os, scratch, ep), "os_listening sees the listener");
    check(t, !os_listen(os, scratch, ep, sm), "a second listener is refused");
    os_unlisten(os, l);
    i64 t0 = os_ticks(os);
    b32 gone = 0;
    while (!(gone = !os_listening(os, scratch, ep)) && os_ticks(os)-t0<2000000) {
        mailwait(sm, 10);
    }
    check(t, gone, "os_unlisten frees the endpoint");
    ep = os_endpoint(os, &scratch, state, "selftest");  // its link went too
    Mail m = mailtake(sm);
    for (Record r; (r = mailnext(&m)).ok;) {
        if (r.type == CONN_NEW) {
            Conn *p = 0;
            copybytes(&p, r.data.data, sizeof(p));
            os_connclose(os, p);
        }
    }
    l = os_listen(os, scratch, ep, sm);
    check(t, l!=0, "which another may take");
    if (l) {
        os_unlisten(os, l);
    }
    say(os, "endpoints done");
}

// Connections as they come, beyond the n in cs, until there are as many
// as wanted or ms pass. Returns how many there are.
static i32 morecons(Os *os, Mailbox *mb, Conn **cs, i32 n, i32 want, i32 ms)
{
    i64 by = os_ticks(os) + (i64)ms*1000;
    while (n<want && os_ticks(os)<by) {
        mailwait(mb, 20);
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            Conn *c = 0;
            if (r.type != CONN_NEW) {
                continue;
            }
            copybytes(&c, r.data.data, sizeof(c));
            if (n < want) {
                cs[n++] = c;
            } else {
                os_connclose(os, c);
            }
        }
    }
    return n;
}

// The port had again, as whoever may have been there is gone.
static Listener *portagain(Os *os, i32 port, Mailbox *m, iz lock = -1)
{
    b32       used = 0;
    Listener *l    = 0;
    for (i64 t0 = os_ticks(os); !l && os_ticks(os)-t0<5*SEC;) {
        l = os_listenport(os, port, lock, m, 0, 2, &used, 0);
        if (!l) {
            mailwait(m, 20);
        }
    }
    return l;
}

// What the replies below consist of, from any multiple of 256 on.
static u8 megabyte(iz i)
{
    return (u8)(i * 7);
}

struct PortReply {
    i32 code;  // its status, 0 if it failed
    iz  len;
    b32 good;  // what came is what was sent (megabyte)
};

// The reply that a client has, once it is over. The server's connection
// is closed as soon as nothing is left to be sent there, if it is given.
static PortReply portreply(Os *os, Mailbox *m, Conn *c)
{
    PortReply p = {0, 0, 1};
    b32 done = 0;
    for (i64 t0 = os_ticks(os); (c || !done) && os_ticks(os)-t0<10*SEC;) {
        if (c && !os_connqueued(os, c)) {
            os_connclose(os, c);
            c = 0;
        }
        mailwait(m, c ? 1 : 100);
        Mail mail = mailtake(m);
        for (Record r; (r = mailnext(&mail)).ok;) {
            if (r.type == HTTP_HEAD) {
                p.code = get32(r.data);
            } else if (r.type == HTTP_BODY) {
                for (iz i = 0; i < r.data.len; i++) {
                    p.good &= r.data[i] == megabyte(p.len + i);
                }
                p.len += r.data.len;
            } else if (r.type == HTTP_DONE) {
                p.code = get32(r.data)==HTTP_OK ? p.code : 0;
                done   = 1;
            }
        }
    }
    if (c) {
        os_connclose(os, c);
    }
    return p;
}

// A port of this computer's own (os_listenport): an HTTP request to it,
// and a reply a megabyte long. No more connections at once than it was
// told, at 127.0.0.1 and ::1 together. Nothing of them is left there,
// whoever ended them. (Whether it has both, or neither,
// tests/scenarios.py knows, phone_port.) Its lock is held for as long as
// a listener or a connection is there.
static void testports(Selftest *t, Arena *perm, Arena scratch, Str dir)
{
    Os       *os   = t->os;
    Mailbox  *sm   = newmailbox(perm, 1<<16, 0, 0);   // the server's
    Mailbox  *cm   = newmailbox(perm, 1<<21, 0, 0);   // the client's
    Listener *l    = 0;
    i32       port = 0;
    b32       used = 0;
    for (i32 i = 0; !l && i < 20; i++) {
        port = 20000 + (i32)(os_random(os)%20000);
        l    = os_listenport(os, port, -1, sm, 1000, 2, &used, 0);
    }
    if (!check(t, l!=0, "os_listenport")) {
        return;
    }
    check(t, !os_listenport(os, port, -1, sm, 0, 2, &used, 0) && used,
          "a second listener on the port is refused, as it is in use");

    Buf url(&scratch, 64);
    print(&url, "http://127.0.0.1:");
    print(&url, (i64)port);
    print(&url, "/x");
    HttpReq r = {};
    r.method    = "POST";
    r.url       = finish(&url);
    r.headers   = "X-Prospero-Key: k\r\n";
    r.body      = "0123456789";
    r.connectms = 5000;
    r.readms    = 10000;
    r.maxbytes  = 1<<22;
    r.mbox      = cm;
    r.id        = 9;
    Http *h = os_http(os, &r, scratch);
    ConnWatch *w = alloc<ConnWatch>(perm);
    w->got = Buf(perm, 1<<16);
    check(t, h && connwatch(os, sm, w, 5000, hasbody), "it takes a request, to its end");
    check(t, w->id == 1001, "whose id is the next");
    HttpAsk ask = httpreq(finish(&w->got));
    check(t, ask.state==HTTPREQ_OK && ask.method=="POST" && ask.target=="/x" &&
             ask.key=="k" && ask.length==10, "read as a request");
    if (h && w->c) {
        Str mega = {allocbytes(&scratch, 1<<20), 1<<20};
        for (iz i = 0; i < mega.len; i++) {
            mega[i] = megabyte(i);
        }
        Buf head(&scratch, 512);
        httpreplyhead(&head, 200, "application/octet-stream", mega.len);
        Str headed = finish(&head);
        os_connwrite(os, w->c, headed);
        os_connwrite(os, w->c, mega);
        check(t, os_connqueued(os, w->c)<=headed.len+mega.len, "what waits to be sent is known");
        os_connwrite(os, w->c, {});
        PortReply p = portreply(os, cm, 0);
        check(t, p.code==200 && p.good && p.len==mega.len, "and its reply comes whole");
        check(t, connwatch(os, sm, w, 5000, haseof), "then the client ends the connection");
        check(t, !os_connqueued(os, w->c), "with nothing left to send");
        os_connclose(os, w->c);
        os_httpfree(os, h);

        // More than the systems' buffers hold, for a client that doesn't
        // read meanwhile: closed as soon as nothing waits to be sent, it
        // comes whole, though that is a reset. Closed at once, all comes
        // that was not said to wait.
        for (i32 cut = 0; cut < 2; cut++) {
            Mailbox *slow = newmailbox(perm, 1<<16, 0, 0);
            r.mbox     = slow;
            w->c       = 0;
            w->got.len = 0;
            h = os_http(os, &r, scratch);
            if (!check(t, h && connwatch(os, sm, w, 5000, hasbody), "it takes another")) {
                break;
            }
            head = Buf(&scratch, 512);
            httpreplyhead(&head, 200, "application/octet-stream",
                          cut ? 1<<30 : (i64)HTTPREPLY_OPEN);
            headed = finish(&head);
            os_connwrite(os, w->c, headed);
            iz sent = 0, left = 0;
            do {
                os_connwrite(os, w->c, takehead(mega, 1<<14));
                sent += 1<<14;
                i64 t0 = os_ticks(os);
                while ((left = os_connqueued(os, w->c)) && os_ticks(os)-t0<SEC/10) {
                    mailwait(sm, 1);
                }
            } while (!left && sent < 64<<20);
            if (cut) {
                os_connclose(os, w->c);
                w->c = 0;
            }
            p = portreply(os, slow, w->c);
            check(t, p.good && p.len>=sent-(cut ? left : 0),
                  cut ? Str("closed before, all but what waits comes")
                      : Str("closed once it was sent, a long one comes whole"));
            os_httpfree(os, h);
            h = 0;
        }
        r.mbox = cm;
    }
    if (h) {
        os_httpfree(os, h);
    }

    os_unlisten(os, l);
    l = portagain(os, port, sm);
    check(t, l!=0, "os_unlisten frees the port");
    if (l) {
        os_unlisten(os, l);
    }
    Str path = join(&scratch, dir, "port.lock");
    iz  lock = os_lockfile(os, scratch, path);
    l = portagain(os, port, sm, lock);
    if (check(t, l && lock>=0, "it has the port, with a lock")) {
        Conn *c = 0;
        h = os_http(os, &r, scratch);
        b32 came = morecons(os, sm, &c, 0, 1, 5000) == 1;
        check(t, came && os_lockheld(os, scratch, path), "which is held as one connects");
        os_unlisten(os, l);
        for (i64 t0 = os_ticks(os); os_ticks(os)-t0 < SEC/5;) {
            mailwait(sm, 20);
            mailtake(sm);
        }
        check(t, os_lockheld(os, scratch, path), "and after the listener, for the connection");
        if (came) {
            os_connclose(os, c);
        }
        i64 t0 = os_ticks(os);
        while (os_lockheld(os, scratch, path) && os_ticks(os)-t0<5*SEC) {
            mailwait(sm, 1);
        }
        lock = os_lockfile(os, scratch, path);
        l    = os_listenport(os, port, lock, sm, 0, 2, &used, 0);
        check(t, lock>=0 && l, "once the lock is free, so is the port");
        if (h) {
            os_httpfree(os, h);
        }
        if (l) {
            os_unlisten(os, l);
        }
    }

    l = portagain(os, port, sm);
    if (l) {
        // One over IPv6, where there is that, and which then comes first
        Http *hs[3] = {};
        Conn *cs[3] = {};
        Buf   url6(&scratch, 64);
        print(&url6, "http://[::1]:");
        print(&url6, (i64)port);
        print(&url6, "/x");
        HttpReq r6 = r;
        r6.url = finish(&url6);
        r6.id  = 20;
        hs[0] = os_http(os, &r6, scratch);
        b32 six = morecons(os, sm, cs, 0, 1, 1000) == 1;
        say(os, six ? Str("a request over IPv6 came") : Str("no request over IPv6 came"));
        for (i32 i = six; i < countof(hs); i++) {
            if (hs[i]) {
                os_httpfree(os, hs[i]);
            }
            r.id  = (u64)(20 + i);
            hs[i] = os_http(os, &r, scratch);
        }
        i32 n = morecons(os, sm, cs, six, 2, 5000);
        check(t, n==2 && morecons(os, sm, cs, n, 3, 200)==2, "it takes two at once, as told");
        if (n == 2) {
            os_connclose(os, cs[0]);
            n = morecons(os, sm, cs, n, 3, 5000);
            check(t, n==3, "and another once one is freed");
        }
        for (i32 i = n==3; i < n; i++) {
            os_connclose(os, cs[i]);
        }
        for (i32 i = 0; i < countof(hs); i++) {
            if (hs[i]) {
                os_httpfree(os, hs[i]);
            }
        }
        os_unlisten(os, l);
        i64 t0 = os_ticks(os);
        l = portagain(os, port, sm);
        if (check(t, l && os_ticks(os)-t0<SEC, "nothing is left of those that ended here")) {
            os_unlisten(os, l);
        }
    }
    say(os, "ports done");
}

// Connections (os_net), to a port of this computer's own: what NET_*
// records say, in their order. Such a port ends its connections by a
// reset, but on Windows in order, and has no TLS. Servers that end them as others do, and TLS,
// are for tests/sectrust.py.

struct NetWatch {
    u64 id;
    i32 ups;
    i32 sents;
    i32 ends;
    i32 err;    // of NET_END, and its description
    Str why;
    i64 endat;  // ticks
    Buf got;    // NET_DATA
    b32 after;  // something came after its end
};

static void netrecord(NetWatch *w, Record r, Os *os, Arena *a)
{
    if (r.id != w->id) {
        return;
    }
    w->after |= w->ends > 0;
    switch (r.type) {
    case NET_UP:   w->ups++;                              break;
    case NET_SENT: w->sents++;                            break;
    case NET_DATA: print(&w->got, r.data);                break;
    case NET_END:  w->ends++;
                   w->err   = get32(r.data);
                   w->why   = clone(a, cuthead(r.data, 4));
                   w->endat = os_ticks(os);               break;
    }
}

// Collect a connection's records for ms, or until it has as many of each
// as wanted: so often up and sent, so many bytes, and its end, after which
// it won't. The server's records, if there is one, go on to sw. Returns 1
// if it had.
static b32 netwatch(Selftest *t, Mailbox *mb, NetWatch *w, i32 ms, i32 ups, i32 sents, iz len,
                    b32 end, Arena *a, Mailbox *sm = 0, ConnWatch *sw = 0)
{
    i64 until = os_ticks(t->os) + (i64)ms*1000;
    while (w->ups<ups || w->sents<sents || w->got.len<len || w->ends<end) {
        i64 left = until - os_ticks(t->os);
        if (left<=0 || w->ends) {
            return 0;
        }
        mailwait(mb, sm ? 1 : (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            netrecord(w, r, t->os, a);
        }
        if (sm) {
            connwatch(t->os, sm, sw, 1, haseof);
        }
    }
    return 1;
}

static b32 hasfour(ConnWatch *w) { return w->c && w->got.len>=(iz)4<<20; }

struct NetTest {
    Selftest *t;
    Mailbox  *mb;     // the client's
    Mailbox  *sm;     // the server's
    i32       port;
    u64       id;
};

// A connection to the port, up, and the server's side of it.
static Net *nettest(NetTest *n, Arena *a, i64 room, NetWatch *w, ConnWatch *s)
{
    *w = {};
    *s = {};
    w->id  = ++n->id;
    w->got = Buf(a, 1<<12);
    s->got = Buf(a, 1<<12);
    NetReq r = {};
    r.host      = "127.0.0.1";
    r.port      = n->port;
    r.connectms = 5000;
    r.room      = room;
    r.mbox      = n->mb;
    r.id        = w->id;
    Net *c = os_net(n->t->os, &r, *a);
    b32  ok = c && netwatch(n->t, n->mb, w, 5000, 1, 0, 0, 0, a) &&
              connwatch(n->t->os, n->sm, s, 5000, hasconn);
    check(n->t, ok, "os_net connects");
    if (c && !ok) {
        os_netclose(n->t->os, c);
        c = 0;
    }
    return c;
}

static void testnet(Selftest *t, Arena *perm, Arena scratch)
{
    Os      *os = t->os;
    NetTest  n  = {};
    n.t  = t;
    n.mb = newmailbox(perm, 1<<20, 0, 0);
    n.sm = newmailbox(perm, 1<<20, 0, 0);
    n.id = 5000;
    Listener *l    = 0;
    b32       used = 0;
    for (i32 i = 0; !l && i < 20; i++) {
        n.port = 20000 + (i32)(os_random(os)%10000);
        l      = os_listenport(os, n.port, -1, n.sm, 7000, 8, &used, 0);
    }
    if (!check(t, l!=0, "a port for os_net")) {
        return;
    }
    NetWatch  *w = alloc<NetWatch>(perm);
    ConnWatch *s = alloc<ConnWatch>(perm);
    Arena      a = scratch;

    // Both ways, no more than there is room for, then the server breaks it
    Net *c = nettest(&n, &a, 1000, w, s);
    if (c) {
        os_netsend(os, c, "0123456789");
        check(t, netwatch(t, n.mb, w, 5000, 1, 1, 0, 0, &a), "what it sends is sent");
        check(t, connwatch(os, n.sm, s, 5000, has10) && finish(&s->got)=="0123456789",
              "and arrives");
        Str mega = {allocbytes(&a, 1<<20), 1<<20};
        for (iz i = 0; i < mega.len; i++) {
            mega[i] = (u8)(i * 7 + i/256);
        }
        os_connwrite(os, s->c, mega);
        check(t, netwatch(t, n.mb, w, 5000, 1, 1, 1000, 0, &a), "as much comes as has room");
        netwatch(t, n.mb, w, 200, 1, 1, 1001, 0, &a);
        check(t, w->got.len==1000, "and no more");
        os_netroom(os, c, 1<<20);
        check(t, netwatch(t, n.mb, w, 5000, 1, 1, mega.len, 0, &a), "the rest once there is");
        check(t, finish(&w->got)==mega, "in order and whole");
        os_connclose(os, s->c);
        check(t, netwatch(t, n.mb, w, 5000, 1, 1, 0, 1, &a) &&
                 (HOST_WINDOWS ? w->err==HTTP_OK : w->err==HTTP_EIO && w->why.len),
              "a server that breaks it off is an error, where a port's does");
        os_netclose(os, c);
        mailwait(n.mb, 100);
        Mail m = mailtake(n.mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            netrecord(w, r, os, &a);
        }
        check(t, !w->after && w->ups==1 && w->sents==1, "and the last record");
    }

    // Four megabytes to a server that takes them, nothing sent after, but
    // still received
    a = scratch;
    c = nettest(&n, &a, 1<<16, w, s);
    if (c) {
        s->got = Buf(&a, 4<<20);
        Str four = {allocbytes(&a, 4<<20), 4<<20};
        for (iz i = 0; i < four.len; i++) {
            four[i] = (u8)(i * 11 + i/256);
        }
        os_netsend(os, c, four);
        check(t, netwatch(t, n.mb, w, 10000, 1, 1, 0, 0, &a, n.sm, s), "4 MiB are sent");
        os_netshut(os, c);
        check(t, connwatch(os, n.sm, s, 5000, hasfour) && finish(&s->got)==four,
              "and arrive whole");
        check(t, connwatch(os, n.sm, s, 5000, haseof), "the server sees os_netshut");
        os_connwrite(os, s->c, "bye");
        check(t, netwatch(t, n.mb, w, 5000, 1, 1, 3, 0, &a) && finish(&w->got)=="bye",
              "whose answer still comes");
        os_netclose(os, c);
        os_connclose(os, s->c);
    }

    // Closed in the middle of sending, which the server doesn't take
    a = scratch;
    c = nettest(&n, &a, 1<<16, w, s);
    if (c) {
        Str big = {allocbytes(&a, 16<<20), 16<<20};
        __builtin_memset(big.data, 'x', (uz)big.len);
        os_netsend(os, c, big);
        mailwait(n.mb, 200);
        i64 t0 = os_ticks(os);
        os_netclose(os, c);
        i64 took = os_ticks(os) - t0;
        check(t, took<20000, "os_netclose returns at once");
        check(t, netwatch(t, n.mb, w, 2000, 1, 0, 0, 1, &a, n.sm, s) && !w->sents &&
                 w->endat-t0<SEC, "and ends it, whatever is being sent");
        os_connclose(os, s->c);
    }

    // TLS refused, as something came that the owner hasn't had
    a = scratch;
    c = nettest(&n, &a, 4, w, s);
    if (c) {
        os_connwrite(os, s->c, "OK\r\nslipped in\r\n");
        netwatch(t, n.mb, w, 5000, 1, 0, 4, 0, &a);
        os_nettls(os, c);
        check(t, netwatch(t, n.mb, w, 5000, 1, 0, 4, 1, &a) && w->err==HTTP_EIO && w->ups==1 &&
                 w->got.len==4 && w->why.len, "no TLS after bytes that nobody asked for");
        os_netclose(os, c);
        os_connclose(os, s->c);
    }

    // TLS with a server that has none, unless this system has none itself
    a = scratch;
    c = nettest(&n, &a, 1<<16, w, s);
    b32 old = 0;  // Windows XP
    if (c) {
        os_nettls(os, c);
        netwatch(t, n.mb, w, 200, 1, 0, 0, 1, &a);
        old = w->ends && w->err==HTTP_ECONNECT && find(w->why, "Windows 7")>=0;
    }
    if (old) {
        os_netclose(os, c);
        os_connclose(os, s->c);
    } else if (c) {
        connwatch(os, n.sm, s, 5000, has10);
        check(t, s->got.len>=10 && s->got.data[0]==22, "TLS begins with a handshake");
        os_connwrite(os, s->c, "* BAD what is that?\r\n");
        check(t, netwatch(t, n.mb, w, 5000, 1, 0, 0, 1, &a) && w->err==HTTP_ECONNECT &&
                 !w->got.len && w->why.len, "and ends at an answer that is none");
        os_netclose(os, c);
        os_connclose(os, s->c);
    }

    // One that doesn't answer: given up in time, or closed before that
    for (i32 closed = 0; closed < 2 && !old; closed++) {
        a  = scratch;
        *w = {};
        w->id  = ++n.id;
        w->got = Buf(&a, 1<<12);
        NetReq r = {};
        r.host      = "localhost";
        r.port      = n.port;
        r.tls       = 1;
        r.connectms = closed ? 30000 : 400;
        r.room      = 1<<16;
        r.mbox      = n.mb;
        r.id        = w->id;
        i64 t0 = os_ticks(os);
        c = os_net(os, &r, a);
        if (!check(t, c!=0, "os_net with TLS")) {
            break;
        }
        if (closed) {
            netwatch(t, n.mb, w, 200, 0, 0, 0, 1, &a);
            check(t, !w->ends, "it waits for TLS");
            t0 = os_ticks(os);
            os_netclose(os, c);
        }
        check(t, netwatch(t, n.mb, w, 5000, 0, 0, 0, 1, &a) && !w->ups, "without TLS it ends");
        i64 took = w->endat - t0;
        check(t, closed ? took<SEC : took>=SEC*38/100 && took<2*SEC && w->err==HTTP_ECONNECT,
              closed ? Str("as soon as it is closed") : Str("in the time it was given"));
        if (!closed) {
            os_netclose(os, c);
        }
    }
    os_unlisten(os, l);

    // Nobody there, and nowhere to go
    Str hosts[] = {"127.0.0.1", "nobody.invalid"};
    for (iz i = 0; i < countof(hosts); i++) {
        a  = scratch;
        *w = {};
        w->id  = ++n.id;
        NetReq r = {};
        r.host      = hosts[i];
        r.port      = 9;
        r.connectms = 3000;
        r.mbox      = n.mb;
        r.id        = w->id;
        c = os_net(os, &r, a);
        check(t, c && netwatch(t, n.mb, w, 6000, 0, 0, 0, 1, &a) && w->err==HTTP_ECONNECT &&
                 !w->ups && w->why.len, i ? Str("a host that isn't") : Str("a port refused"));
        if (c) {
            os_netclose(os, c);
        }
        r.port = 0;
        check(t, !os_net(os, &r, a), "port 0 is none");
    }
    say(os, "connections done");
}

// Connections as told, for tests/sectrust.py, which has servers for them,
// or by hand: --selftest "net|HOST|PORT|STEP|...". Words before the
// steps:
//
//   tls        TLS from the start
//   room=N     room for so many bytes, not 64 KiB
//   many=N     so many at once, on a thread each
//   times=N    so many one after another, on each thread
//   close=MS   closed so long after it began, wherever it is by then, and
//              without steps; one that isn't over at once isn't done
//
// Steps, each to be done within ten seconds:
//
//   begintls   TLS begins now
//   line       a line comes, which is printed
//   >TEXT      TEXT and CRLF are sent
//   send=N     so many bytes are sent
//   read=N     so many bytes come
//   more=N     there is room for so many more
//   shut       nothing more is sent
//   end        it ends, by itself
//   sleep=MS   or until it ends
//
// Prints what each step came to, up to one that isn't done, and how the
// connection ended. Of several connections, prints each outcome once and
// how many had it. Succeeds if every step was done.

struct NetScript {
    Str        host;
    i32        port;
    b32        tls;
    i64        room;
    i32        many;
    i32        times;
    i32        close;  // ms, or -1
    Slice<Str> steps;
};

static Str netplay(Selftest *t, NetScript *s, Mailbox *mb, u64 id, b32 *done, Arena *a)
{
    Os *os = t->os;
    Buf b(a, 1<<12);
    NetWatch w = {};
    w.id  = id;
    w.got = Buf(a, 1<<20);
    NetReq r = {};
    r.host      = s->host;
    r.port      = s->port;
    r.tls       = s->tls;
    r.connectms = 10000;
    r.room      = s->room;
    r.mbox      = mb;
    r.id        = id;
    Net *c   = os_net(os, &r, *a);
    iz   off = 0;  // read so far
    b32  ok  = c != 0;
    i64  t0  = 0;
    if (c && s->close>=0) {
        netwatch(t, mb, &w, s->close, 0, 0, 0, 1, a);
        t0 = os_ticks(os);
    } else if (c) {
        ok = netwatch(t, mb, &w, 20000, 1, 0, 0, 0, a);
        print(&b, ok ? Str("up\n") : Str(""));
    }
    for (iz i = 0; ok && i < s->steps.len; i++) {
        Str step = s->steps[i];
        Cut eq   = cut(step, '=');
        i64 num  = eq.ok ? parseint(eq.tail).val : 0;
        if (step == "begintls") {
            i32 ups = w.ups;
            ok = w.got.len == off;
            if (ok) {
                os_nettls(os, c);
                ok = netwatch(t, mb, &w, 20000, ups+1, 0, 0, 0, a);
            }
            if (w.got.len != off) {  // and the owner refuses that
                print(&b, w.ups>ups ? Str("TLS after more came in the clear\n")
                                    : Str("more came in the clear\n"));
                ok = 0;
            } else if (ok) {
                print(&b, "up with TLS\n");
            }
        } else if (step == "line") {
            i64 until = os_ticks(os) + 10*SEC;
            Cut line  = {};
            while (ok && !(line = cut(cuthead(finish(&w.got), off), '\n')).ok) {
                iz have = w.got.len;
                ok = netwatch(t, mb, &w, (i32)((until-os_ticks(os))/1000), 0, 0, have+1, 0, a);
            }
            if (ok) {
                off += line.head.len + 1;
                print(&b, "< ");
                print(&b, trim(line.head));
                print(&b, "\n");
            }
        } else if (startswith(step, ">") || eq.head=="send") {
            Str text = {};
            if (eq.head == "send") {
                text = {allocbytes(a, (iz)num), (iz)num};
                for (iz k = 0; k < text.len; k++) {
                    text[k] = (u8)(k%64==63 ? '\n' : 'x');
                }
            } else {
                text = concat(a, cuthead(step, 1), "\r\n");
            }
            i32 sents = w.sents;
            os_netsend(os, c, text);
            ok = netwatch(t, mb, &w, 10000, 0, sents+1, 0, 0, a);
            if (ok) {
                print(&b, "sent ");
                print(&b, (i64)text.len);
                print(&b, "\n");
            }
        } else if (eq.head == "read") {
            ok   = netwatch(t, mb, &w, 10000, 0, 0, off+(iz)num, 0, a);
            off += ok ? (iz)num : 0;
            if (ok) {
                print(&b, "read ");
                print(&b, num);
                print(&b, "\n");
            }
        } else if (eq.head == "more") {
            os_netroom(os, c, num);
        } else if (step == "shut") {
            os_netshut(os, c);
        } else if (step == "end") {
            ok = netwatch(t, mb, &w, 10000, 0, 0, 0, 1, a);
        } else if (eq.head == "sleep") {
            netwatch(t, mb, &w, (i32)num, 0, 0, 0, 1, a);
        } else {
            ok = 0;
        }
        if (!ok) {
            print(&b, "not done: ");
            print(&b, step);
            print(&b, "\n");
        }
    }
    if (c) {
        // What came unasked for, before its end or before it is closed
        b32 ended = netwatch(t, mb, &w, 0, 0, 0, 0, 1, a);
        os_netclose(os, c);
        if (!ended && !netwatch(t, mb, &w, 5000, 0, 0, 0, 1, a)) {
            print(&b, "it does not end\n");
            ok = 0;
        } else if (t0 && w.endat-t0>SEC) {
            print(&b, "it takes its time\n");
            ok = 0;
        }
        if (w.got.len > off) {
            print(&b, "left ");
            print(&b, (i64)(w.got.len - off));
            print(&b, "\n");
        }
        if (w.ends) {
            Str how[] = {"ok", "closed", "connect", "io", "too big", "trust"};
            print(&b, "end ");
            print(&b, w.err>=0 && w.err<countof(how) ? how[w.err] : Str("?"));
            print(&b, w.why.len ? Str(": ") : Str(""));
            print(&b, w.why);
            print(&b, "\n");
        }
    }
    *done = ok;
    return finish(&b);
}

struct NetOutcome {
    Str text;
    i32 count;
};

struct NetPlayers {
    Selftest         *t;
    NetScript         script;
    Group             group;
    Lock              lock;      // for what follows
    i32               started;
    b32               failed;
    Slice<NetOutcome> outcomes;
    Arena             perm;
};

static void netplayer(void *arg)
{
    NetPlayers *p  = (NetPlayers *)arg;
    Os         *os = p->t->os;
    Region     *r  = os_reserve(os, (iz)1<<27);
    os_lock(&p->lock);
    u64 id = (u64)++p->started << 32;
    os_unlock(&p->lock);
    Arena    perm = newarena(r);
    Mailbox *mb   = newmailbox(&perm, 1<<17, 0, 0);
    for (i32 i = 0; i < p->script.times; i++) {
        Arena a    = perm;
        b32   done = 0;
        Str   text = netplay(p->t, &p->script, mb, ++id, &done, &a);
        os_lock(&p->lock);
        p->failed |= !done;
        iz k = 0;
        for (; k<p->outcomes.len && !(p->outcomes[k].text==text); k++) {}
        if (k == p->outcomes.len) {
            NetOutcome o = {clone(&p->perm, text), 0};
            p->outcomes = push(&p->perm, p->outcomes, o);
        }
        p->outcomes[k].count++;
        os_unlock(&p->lock);
    }
    leave(&p->group);
}

static i32 selftestnet(Os *os, Arena *perm, Str line)
{
    Selftest t = {};
    t.os = os;
    NetPlayers *p = alloc<NetPlayers>(perm);
    NetScript  *s = &p->script;
    p->t     = &t;
    s->room  = 1<<16;
    s->many  = 1;
    s->times = 1;
    s->close = -1;
    for (i32 i = 0; line.data; i++) {
        Cut word = cut(line, '|');
        Cut eq   = cut(word.head, '=');
        i64 num  = eq.ok ? parseint(eq.tail).val : 0;
        line = word.ok ? word.tail : Str{};
        if      (i == 0)               {}
        else if (i == 1)               s->host  = word.head;
        else if (i == 2)               s->port  = (i32)parseint(word.head).val;
        else if (word.head == "tls")   s->tls   = 1;
        else if (eq.head == "room")    s->room  = num;
        else if (eq.head == "many")    s->many  = (i32)num;
        else if (eq.head == "times")   s->times = (i32)num;
        else if (eq.head == "close")   s->close = (i32)num;
        else                           s->steps = push(perm, s->steps, word.head);
    }

    os_lockinit(&p->lock);
    if (!os_eventinit(&p->group.done)) {
        return 2;
    }
    p->perm       = newarena(os_reserve(os, (iz)1<<27));
    p->group.left = s->many;
    for (i32 i = 0; i < s->many; i++) {
        if (!os_thread(os, netplayer, p)) {
            os_print(os, 2, "selftest: no thread\n");
            return 2;
        }
    }
    b32 over = waitgroup(os, &p->group, 120000);
    Buf b(perm, 1<<12);
    os_lock(&p->lock);
    for (iz i = 0; i < p->outcomes.len; i++) {
        if (s->many>1 || s->times>1) {
            print(&b, (i64)p->outcomes[i].count);
            print(&b, " times:\n");
        }
        print(&b, p->outcomes[i].text);
    }
    os_unlock(&p->lock);
    print(&b, over ? Str("") : Str("not over yet\n"));
    os_print(os, 1, finish(&b));
    return !over || p->failed;
}



// Connections that plugins have (os_net), with an os_listenport's as the
// server.

struct NetSeen {
    u64 id;
    i32 ups;
    i32 sents;
    i32 ends;
    i32 err;
    b32 after;  // a record came after the end
    Buf got;
    Buf text;   // what the end says
};

static b32 nwup(NetSeen *w)     { return w->ups > 0; }
static b32 nwtls(NetSeen *w)    { return w->ups > 1; }
static b32 nwsent(NetSeen *w)   { return w->sents > 0; }
static b32 nw100k(NetSeen *w)   { return w->got.len >= 100000; }
static b32 nw1000(NetSeen *w)   { return w->got.len >= 1000; }
static b32 nwlast(NetSeen *w)   { return w->got.len >= 100004; }
static b32 nw4(NetSeen *w)      { return w->got.len >= 4; }
static b32 nwover(NetSeen *w)   { return w->ends > 0; }
static b32 nwnever(NetSeen *)   { return 0; }
static b32 has1m(ConnWatch *w)   { return w->got.len >= 1<<20; }
static b32 hassome(ConnWatch *w) { return w->got.len > 0; }
static b32 hasnothing(ConnWatch *) { return 0; }

// Collect records of one connection until the condition holds, or it is
// over (but for nwnever), or ms pass. Returns 1 if it held.
static b32 netsee(Os *os, Mailbox *mb, NetSeen *w, i32 ms, b32 (*done)(NetSeen *))
{
    i64 deadline = os_ticks(os) + (i64)ms*1000;
    while (!done(w)) {
        i64 left = deadline - os_ticks(os);
        if (left<=0 || (w->ends && done!=nwnever)) {
            return 0;
        }
        mailwait(mb, (i32)(left/1000 + 1));
        Mail m = mailtake(mb);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.id != w->id) {
                continue;
            }
            w->after |= w->ends > 0;
            switch (r.type) {
            case NET_UP:   w->ups++;                break;
            case NET_SENT: w->sents++;              break;
            case NET_DATA: print(&w->got, r.data);  break;
            case NET_END:  w->ends++;
                           w->err = get32(r.data);
                           print(&w->text, cuthead(r.data, 4));
                           break;
            }
        }
    }
    return 1;
}

static NetSeen newnetseen(Arena *a, u64 id)
{
    NetSeen w = {};
    w.id   = id;
    w.got  = Buf(a, 1<<17);
    w.text = Buf(a, 1<<10);
    return w;
}

// The next connection the server takes, in w, and whether it came.
static b32 nettaken(Os *os, Mailbox *sm, ConnWatch *w)
{
    w->c       = 0;
    w->eof     = 0;
    w->got.len = 0;
    return connwatch(os, sm, w, 5000, hasconn);
}

static void testnets(Selftest *t, Arena *perm, Arena scratch)
{
    Os       *os   = t->os;
    Mailbox  *sm   = newmailbox(perm, 1<<16, 0, 0);   // the server's
    Mailbox  *cm   = newmailbox(perm, 1<<16, 0, 0);   // the client's
    Listener *l    = 0;
    i32       port = 0;
    b32       used = 0;
    for (i32 i = 0; !l && i < 20; i++) {
        port = 20000 + (i32)(os_random(os)%20000);
        l    = os_listenport(os, port, -1, sm, 1, 8, &used, 0);
    }
    if (!check(t, l!=0, "a server for connections")) {
        return;
    }
    Str mega = {allocbytes(&scratch, 1<<20), 1<<20};
    for (iz i = 0; i < mega.len; i++) {
        mega[i] = megabyte(i);
    }
    ConnWatch *s = alloc<ConnWatch>(perm);
    s->got = Buf(perm, 9<<20);
    NetReq r = {};
    r.host      = "127.0.0.1";
    r.port      = port;
    r.connectms = 10000;
    r.room      = 1000;
    r.mbox      = cm;

    // Both ways, within the room, then this side's end and the server's
    {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = 1);
        Net     *n = os_net(os, &r, a);
        if (!check(t, n && netsee(os, cm, &w, 5000, nwup), "os_net connects")) {
            os_unlisten(os, l);
            return;
        }
        check(t, nettaken(os, sm, s), "which the server sees");
        os_connwrite(os, s->c, takehead(mega, 100000));
        check(t, netsee(os, cm, &w, 5000, nw1000), "what it sends comes");
        netsee(os, cm, &w, 200, nwnever);
        check(t, w.got.len==1000, "as much as there is room for");
        os_netroom(os, n, 1<<20);
        check(t, netsee(os, cm, &w, 5000, nw100k) && finish(&w.got)==takehead(mega, 100000),
              "and the rest once there is more, in order and whole");
        check(t, !w.sents, "nothing was sent yet");
        os_netsend(os, n, mega);
        check(t, connwatch(os, sm, s, 10000, has1m) && finish(&s->got)==mega,
              "a megabyte goes the other way");
        check(t, netsee(os, cm, &w, 5000, nwsent) && w.sents==1, "and is told once");
        os_netshut(os, n);
        check(t, connwatch(os, sm, s, 5000, haseof), "os_netshut ends what the server reads");
        os_connwrite(os, s->c, "last");
        os_connwrite(os, s->c, {});
        if (!HOST_WINDOWS) {
            netsee(os, cm, &w, 5000, nwlast);
            os_connclose(os, s->c);  // where a null string doesn't end a port's
        }
        check(t, netsee(os, cm, &w, 5000, nwover) && w.err==(HOST_WINDOWS ? HTTP_OK : HTTP_EIO) &&
                 w.got.len==100004 && w.ups==1, "but not what it sends, up to its own end");
        os_netclose(os, n);
        netsee(os, cm, &w, 100, nwnever);
        check(t, w.ends==1 && !w.after, "which is told once, and last");
        if (HOST_WINDOWS) {
            os_connclose(os, s->c);
        }
    }

    // Closed by its owner, by name this time
    {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = 2);
        r.host = "localhost";
        Net *n = os_net(os, &r, a);
        check(t, n && netsee(os, cm, &w, 5000, nwup) && nettaken(os, sm, s),
              "a connection to localhost");
        if (n) {
            i64 t0 = os_ticks(os);
            os_netclose(os, n);
            check(t, os_ticks(os)-t0 < SEC/10, "os_netclose is prompt");
            check(t, netsee(os, cm, &w, 2000, nwover) && w.err==HTTP_ECANCEL,
                  "and its end comes");
        }
        check(t, s->c && connwatch(os, sm, s, 5000, haseof), "to the server too");
        if (s->c) {
            os_connclose(os, s->c);
        }
        r.host = "127.0.0.1";
    }

    // Closed by the server as it is sent more than it reads: a reset, or an
    // end, by how far it came
    {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = 3);
        Net     *n = os_net(os, &r, a);
        check(t, n && netsee(os, cm, &w, 5000, nwup) && nettaken(os, sm, s),
              "a connection to be cut");
        if (n && s->c) {
            Str much = {allocbytes(&a, 16<<20), 16<<20};
            __builtin_memset(much.data, 'x', (uz)much.len);
            os_netsend(os, n, much);
            netsee(os, cm, &w, 200, nwnever);
            os_connclose(os, s->c);
            connwatch(os, sm, s, 200, hasnothing);
            check(t, netsee(os, cm, &w, 5000, nwover) &&
                     (w.err==HTTP_OK || (w.err==HTTP_EIO && w.text.len)),
                  "is over, and says why");
        }
        if (n) {
            os_netclose(os, n);
        }
    }

    // TLS that begins late: with a server that has none, then with more in
    // the clear than what there was room for, which came with that or after
    // it. That is refused before anything of TLS goes out.
    b32 old = 0;  // the system's TLS is too old to begin (Windows XP)
    for (i32 i = 0; i < 3; i++) {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = (u64)(4+i));
        r.room = 4;
        Net *n = os_net(os, &r, a);
        check(t, n && netsee(os, cm, &w, 5000, nwup) && nettaken(os, sm, s),
              "a connection for TLS");
        if (n && s->c) {
            os_connwrite(os, s->c, i==1 ? Str("ok\r\nmore\r\n") : Str("ok\r\n"));
            check(t, netsee(os, cm, &w, 5000, nw4), "the server says to go ahead");
            if (i == 2) {
                os_connwrite(os, s->c, "more\r\n");
            }
            netsee(os, cm, &w, 100, nwnever);  // and the rest is there
            os_nettls(os, n);
            if (i) {
                check(t, !netsee(os, cm, &w, 5000, nwtls) &&
                         (w.err==HTTP_EIO || (old && w.err==HTTP_ECONNECT)),
                      i==1 ? Str("bytes that wait as TLS begins end it")
                           : Str("as do those that came later"));
                connwatch(os, sm, s, 5000, haseof);
                check(t, !s->got.len, "and no TLS goes out");
            } else if (connwatch(os, sm, s, 5000, hassome)) {
                check(t, s->got.data[0]==22, "TLS begins with a handshake");
                os_connwrite(os, s->c, "what is this?\r\n");
                check(t, !netsee(os, cm, &w, 5000, nwtls) && w.err==HTTP_ECONNECT &&
                         w.text.len, "an answer that isn't TLS ends it");
            } else {
                netsee(os, cm, &w, 5000, nwover);
                old = find(finish(&w.text), "Windows 7") >= 0;
                check(t, old && w.err==HTTP_ECONNECT, "TLS begins, or the system has none");
                say(os, "this system has no TLS for connections");
            }
            check(t, w.got.len==4, "with nothing posted that there was no room for");
            os_connclose(os, s->c);
        }
        if (n) {
            os_netclose(os, n);
        }
        r.room = 1000;
    }

    // Nobody there, and what can't be
    os_unlisten(os, l);
    l = portagain(os, port, sm);
    if (l) {
        os_unlisten(os, l);
    }
    for (i32 i = 0; i < 50; i++) {  // until the port is let go
        mailwait(sm, 10);
        mailtake(sm);
    }
    for (i32 i = 0; i < 2; i++) {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = (u64)(7+i));
        r.connectms = i ? 100 : 10000;
        i64  t0 = os_ticks(os);
        Net *n  = os_net(os, &r, a);
        check(t, n && netsee(os, cm, &w, 9000, nwover) && !w.ups &&
                 w.err==HTTP_ECONNECT && w.text.len,
              "with nobody at the port it fails, and says why");
        check(t, !i || os_ticks(os)-t0<SEC, "within the time it is given");
        if (n) {
            os_netclose(os, n);
        }
    }
    for (i32 i = 0; i < 2; i++) {  // Windows takes two seconds to give up
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = (u64)(9+i));
        r.connectms = 10000;
        Net *n = os_net(os, &r, a);
        netsee(os, cm, &w, i ? 200 : 0, nwover);
        if (n) {
            os_netclose(os, n);
        }
        check(t, n && netsee(os, cm, &w, 1000, nwover) && !w.ups &&
                 (w.err==HTTP_ECANCEL || w.err==HTTP_ECONNECT),
              "closed while it connects, it ends at once");
    }
    r.host = "";
    check(t, !os_net(os, &r, scratch), "no host is refused");
    r.host = {(u8 *)"127.0.0.1\0.example", 18};
    check(t, !os_net(os, &r, scratch), "as is a null byte in one");
    say(os, "connections done");
}

// A server whose certificate is refused, at tls://HOST:PORT.
static void testuntrusted(Selftest *t, Arena *perm, Arena scratch, Str where)
{
    Os *os = t->os;
    Cut c  = cut(cuthead(where, 6), ':');
    NetReq r = {};
    r.host      = c.head;
    r.port      = (i32)parseint(c.tail).val;
    r.connectms = 10000;
    r.room      = 1000;
    r.mbox      = newmailbox(perm, 1<<16, 0, 0);
    for (i32 late = 0; late < 2; late++) {
        Arena    a = scratch;
        NetSeen w = newnetseen(&a, r.id = (u64)(1+late));
        r.tls = !late;
        Net *n = os_net(os, &r, a);
        if (!check(t, n!=0, "os_net for TLS")) {
            return;
        } else if (late) {
            check(t, netsee(os, r.mbox, &w, 9000, nwup), "it is up without");
            os_nettls(os, n);
        }
        netsee(os, r.mbox, &w, 20000, nwover);
        check(t, w.ends && w.err==HTTP_ETRUST && w.ups==late,
              late ? Str("the certificate is refused as TLS begins late")
                   : Str("the certificate is refused"));
        say(os, finish(&w.text));
        os_netclose(os, n);
    }
}

// One window per state directory (door.cpp): the window lock, which
// another state directory does not share, and a launch knocking at the
// window's door. The door stays open until the process ends.
static void testdoor(Selftest *t, Arena *perm, Arena scratch, Str dir)
{
    Os *os = t->os;
    Str a  = join(&scratch, dir, "door-a");
    Str b  = join(&scratch, dir, "door-b");
    Str pa = guilockpath(&scratch, a);
    iz  la = guilock(os, scratch, a);
    check(t, la >= 0, "guilock takes a state directory's window lock");
    check(t, os_lockheld(os, scratch, pa), "os_lockheld sees it");
    check(t, guilock(os, scratch, a) < 0, "a second window lock fails");
    iz lb = guilock(os, scratch, b);
    check(t, lb >= 0, "another state directory's is its own");

    Knock k = knock(os, perm, scratch, a, "tok", {}, 200, 0);
    check(t, !k.ok, "a knock with nobody at the door fails");
    Mailbox *mb  = newmailbox(perm, 1<<12, 0, 0);
    Str      err = opendoor(os, perm, scratch, a, mb, 77);
    if (!check(t, !err.len, "opendoor")) {
        say(os, err);
        return;
    }
    k = knock(os, perm, scratch, a, "tok-1.2_X", {}, 2000, 0);
    check(t, k.ok && k.pid==os_pid(os), "a knock is answered, with the pid");
    Mail m = mailtake(mb);
    Record r = mailnext(&m);
    check(t, r.ok && r.type==77 && r.data=="tok-1.2_X", "and the raise posted, with the token");
    check(t, !mailnext(&m).ok, "once");

    // A request out of order, or garbage, is hung up on, raising nothing
    Str      ep = doorendpoint(os, &scratch, a);
    Mailbox *cm = newmailbox(perm, 1<<12, 0, 0);
    Conn    *c  = os_connect(os, scratch, ep, cm, 1);
    check(t, c!=0, "the door takes a connection");
    if (c) {
        os_connwrite(os, c, "{\"go\":1}\n");
        ConnWatch w = {};
        w.c   = c;
        w.id  = 1;
        w.got = Buf(&scratch, 1<<10);
        check(t, connwatch(os, cm, &w, 5000, haseof) && !w.got.len,
              "a go before a raise is hung up on");
        os_connclose(os, c);
    }
    k = knock(os, perm, scratch, a, "bad token\n", {}, 2000, 0);
    check(t, k.ok, "a knock with a token not to pass on");
    m = mailtake(mb);
    r = mailnext(&m);
    check(t, r.ok && r.type==77 && !r.data.len, "raises without it");
    check(t, !mailnext(&m).ok, "once");

    // prospero DIR: the directory goes along, after the token
    k = knock(os, perm, scratch, a, "tok", "/some dir/\xc3\xa9", 2000, 0);
    check(t, k.ok && k.opens, "a knock with a directory is answered as taking it");
    m = mailtake(mb);
    r = mailnext(&m);
    DoorRaise dr = doorraised(r.data);
    check(t, r.ok && r.type==77 && dr.token=="tok" && dr.cwd=="/some dir/\xc3\xa9",
          "and the raise posted, with the token and the directory");
    check(t, !mailnext(&m).ok, "once");
    k = knock(os, perm, scratch, a, {}, "/a", 2000, 0);
    m = mailtake(mb);
    r = mailnext(&m);
    dr = doorraised(r.data);
    check(t, k.ok && k.opens && r.ok && !dr.token.len && dr.cwd=="/a",
          "a directory without a token");
    k = knock(os, perm, scratch, a, "tok", Str{(u8 *)"/a\0b", 4}, 2000, 0);
    m = mailtake(mb);
    r = mailnext(&m);
    dr = doorraised(r.data);
    check(t, k.ok && !k.opens && r.ok && dr.token=="tok" && !dr.cwd.len,
          "a directory with a null byte is dropped, the raise not");
    check(t, !mailnext(&m).ok, "once");

    os_unlockfile(os, la);
    os_unlockfile(os, lb);
    check(t, !os_lockheld(os, scratch, pa), "the lock goes");
    say(os, "door done");
}

static i32 selftestio(Os *os, Arena *perm, Arena scratch, Str url)
{
    if (startswith(url, "net|")) {
        return selftestnet(os, perm, url);
    }
    Selftest t = {};
    t.os = os;
    i64 t0 = os_ticks(os);

    Arena a = scratch;
    Buf   name(&a, 64);
    print(&name, "prospero-selftest-io-");
    printhex(&name, os_random(os), 16);
    Str dir = join(&a, tempdir(os, &a), finish(&name));
    check(&t, os_mkdirs(os, a, dir), "os_mkdirs for the process tests");
    Str real = os_realpath(os, &a, dir);
    check(&t, real.len>0, "os_realpath of a directory");
    if (real.len) dir = real;

    testlocks(&t, a, dir);
    testendpoints(&t, perm, a, dir);
    testports(&t, perm, a, dir);
    testnet(&t, perm, a);
    testnets(&t, perm, a);
    testdoor(&t, perm, a, dir);
    testprocs(&t, perm, a, dir);
    if (startswith(url, "tls://")) {
        testuntrusted(&t, perm, a, url);
    } else if (url.len) {
        testhttp(&t, perm, a, url);
    }
    removeall(os, a, dir);

    Buf b(&scratch, 128);
    print(&b, (i64)t.checks);
    print(&b, " io checks, ");
    print(&b, (i64)t.failed);
    print(&b, " failed, ");
    printfloat(&b, millis(os_ticks(os) - t0), 0);
    print(&b, " ms");
    say(os, finish(&b));
    return t.failed ? 1 : 0;
}
