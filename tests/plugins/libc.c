// libc: a plugin for Prospero's tests built with wasi-libc, as a WASI
// reactor, which offers one tool:
//
//     libc {mode, dir, host, port}
//       print    printf's lines, one in two writes, and fprintf's to
//                stderr: replies "printed N", N its constructor's count
//       sleep    poll 20 ms, timed by clock_gettime: "slept MS ms, R"
//                (nanosleep needs compiler-rt's __muloti4, which LLVM's
//                wasm32 builtins have, but Homebrew's LLVM lacks)
//       time     "time T", time(0)
//       malloc   a megabyte malloc'd, filled and summed: "sum S"
//       exit     printf's a line without its newline, then exit(4)
//       files    writes, appends to, reads, renames, lists and removes files
//                in its own folder, by relative paths, and in dir, a folder it
//                was granted, by absolute ones; and opens what it may not
//       links    lists dir/tree, and clears it as rm -r does, with nftw:
//                "tree: a dir/ ..., removed N of M"
//       net      speaks to the server of lines at host and port, those of
//                tests/fake_provider.py, over two connections, by read,
//                write, recv, send, poll, select, shutdown and stdio
//
// Build with tests/plugins/build.py, which needs wasi-libc.
//
// This is free and unencumbered software released into the public domain.
#define _GNU_SOURCE  // nftw's flags
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include "../../plugins/prospero.h"

prospero_manifest("libc.json");

static int count;  // a constructor's: _initialize ran it

__attribute((constructor))
static void init(void)
{
    count = 100;
}

// compiler-rt's, which Homebrew's LLVM lacks: stdio's locks bring in
// nanosleep, which multiplies with it, and neither is ever called
__int128 __muloti4(__int128, __int128, int *);
__int128 __muloti4(__int128 a, __int128 b, int *over)
{
    (void)a;
    (void)b;
    (void)over;
    __builtin_trap();
}

static char out[1024];
static int  outlen;

__attribute((format(printf, 1, 2)))
static void say(char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out+outlen, sizeof(out)-(size_t)outlen, fmt, ap);
    va_end(ap);
    outlen += n<(int)sizeof(out)-outlen ? n : (int)sizeof(out)-outlen-1;
}

// How opening a file goes: "ok", or its errno.
static void tryopen(char *path, char *mode)
{
    errno = 0;
    FILE *f = fopen(path, mode);
    if (f) {
        fclose(f);
        say(" ok");
    } else {
        say(" %d", errno);
    }
}

static int byname(struct dirent const **a, struct dirent const **b)
{
    return strcmp((*a)->d_name, (*b)->d_name);
}

static void list(char *path)
{
    struct dirent **ents = 0;
    int n = scandir(path, &ents, 0, byname);
    for (int i = 0; i < n; i++) {
        char *kind = ents[i]->d_type==DT_DIR ? "/" : ents[i]->d_type==DT_LNK ? "@" : "";
        say(" %s%s", ents[i]->d_name, kind);
    }
    if (n < 0) {
        say(" error %d", errno);
    }
}

static void files(char *dir)
{
    char  path[512], line[64];
    FILE *f = fopen("notes.txt", "w");
    if (!f) {
        say("fopen: %s", strerror(errno));
        return;
    }
    for (int i = 0; i < 5000; i++) {
        fprintf(f, "line %d\n", i);
    }
    say("wrote %d", fclose(f));

    f = fopen("notes.txt", "a");
    fputs("the last\n", f);
    say(", appended %d", fclose(f));

    f = fopen("notes.txt", "r");
    int n = 0;
    for (; fgets(line, sizeof(line), f); n++) {}
    fseek(f, -9, SEEK_END);
    fgets(line, sizeof(line), f);
    line[strcspn(line, "\n")] = 0;
    fclose(f);
    say(", %d lines, \"%s\"", n, line);

    snprintf(path, sizeof(path), "%s/made.txt", dir);
    f = fopen(path, "w+");
    say(", absolute");
    if (f) {
        fputs("by its path", f);
        rewind(f);
        fgets(line, sizeof(line), f);
        fclose(f);
        say(" \"%s\"", line);
    } else {
        say(" %d", errno);
    }

    struct stat st = {0};
    say(", mkdir %d", mkdir("d", 0777));
    say(" rename %d", rename("notes.txt", "d/n.txt"));
    say(" stat %d %lld %d", stat("d/n.txt", &st), (long long)st.st_size, S_ISREG(st.st_mode));
    say(", list");
    list("d");
    list(".");
    say(", rmdir %d", rmdir("d") ? errno : 0);
    say(" unlink %d", unlink("d/n.txt"));
    say(" rmdir %d", rmdir("d"));

    say(", outside");
    tryopen("/etc/hosts", "r");
    tryopen("../x.wasm", "r");
    snprintf(path, sizeof(path), "%s/../elsewhere.txt", dir);
    tryopen(path, "r");
    tryopen(path, "w");
}

static int seen;
static int removed;

static int clear(char const *path, struct stat const *st, int kind, struct FTW *f)
{
    (void)st;
    (void)kind;
    (void)f;
    seen++;
    removed += !remove(path);
    return 0;
}

static void links(char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/tree", dir);
    say("tree:");
    list(path);
    seen = removed = 0;
    int r = nftw(path, clear, 8, FTW_DEPTH|FTW_PHYS);
    say(", removed %d of %d, %d", removed, seen, r);
}

// A line that a connection sends, as it comes, without its "\r\n".
static void sayline(char *what, int n, char *buf)
{
    if (n < 0) {
        say(", %s error %d", what, errno);
    } else {
        say(", %s \"%.*s\"", what, (int)strcspn(buf, "\r\n")<n ? (int)strcspn(buf, "\r\n") : n,
            buf);
    }
}

static int dial(char *host, int port)
{
    static char ask[] = "GET /fake/lines HTTP/1.1\r\n\r\n";
    int fd = prospero_net_open(host, (int)strlen(host), port, 0);
    if (fd >= 0) {
        write(fd, ask, sizeof(ask)-1);
    }
    return fd;
}

static void net(char *host, int port)
{
    static char big[100000];
    char        buf[256] = {0};

    int one = dial(host, port);
    int two = dial(host, port);
    if (one<0 || two<0) {
        say("net_open: %d %d", one, two);
        return;
    }
    struct stat st = {0};
    say("a socket %d %d", fstat(one, &st), S_ISSOCK(st.st_mode));
    say(", a terminal %d", isatty(one));
    say(", seeks %d", (int)lseek(one, 0, SEEK_CUR));
    say(" %d", errno);
    sayline("read", (int)read(one, buf, sizeof(buf)-1), buf);

    // What prospero_net_line leaves is what recv has next
    send(two, "echo a\r\necho b\r\n", 16, 0);
    memset(buf, 0, sizeof(buf));
    sayline("net_line", prospero_net_line(two, buf, sizeof(buf)-1, -1), buf);
    sayline("recv", (int)recv(two, buf, 3, MSG_WAITALL), buf);
    sayline("recv", (int)recv(two, buf, 3, MSG_WAITALL), buf);

    // Several at once, and a time limit
    struct pollfd p[] = {{one, POLLIN, 0}, {two, POLLIN, 0}};
    say(", poll %d", poll(p, 2, 30));
    write(two, "later 30 now\r\n", 14);
    say(" %d", poll(p, 2, 20000));
    say(" %d %d", p[0].revents, p[1].revents == POLLIN);
    sayline("peek", (int)recv(two, buf, 5, MSG_PEEK), buf);
    sayline("recv", (int)recv(two, buf, 5, MSG_WAITALL), buf);
    write(one, "later 30 too\r\n", 14);
    fd_set         set;
    struct timeval tv = {20, 0};
    FD_ZERO(&set);
    FD_SET(one, &set);
    FD_SET(two, &set);
    say(", select %d", select((one>two ? one : two)+1, &set, 0, 0, &tv));
    say(" %d %d", !!FD_ISSET(one, &set), !!FD_ISSET(two, &set));
    sayline("recv", (int)recv(one, buf, 5, MSG_WAITALL), buf);

    // Without waiting
    fcntl(one, F_SETFL, O_NONBLOCK);
    say(", nonblock %d", (int)read(one, buf, sizeof(buf)));
    say(" %d", errno == EAGAIN);
    fcntl(one, F_SETFL, 0);

    // Its end is told, and what came before that is counted
    write(two, "count\r\n", 7);
    say(", sent %d", (int)write(two, big, sizeof(big)));
    say(" shutdown %d", shutdown(two, SHUT_WR));
    say(" %d", (int)write(two, "x", 1));
    say(" %d", errno == EPIPE);
    sayline("recv", (int)recv(two, buf, 14, MSG_WAITALL), buf);
    say(", end %d", (int)read(two, buf, sizeof(buf)));
    say(" %d", poll(p+1, 1, 1000));
    say(" %d", !!(p[1].revents & POLLHUP));
    say(" close %d", close(two));

    // stdio
    FILE *f = fdopen(one, "r+");
    if (!f) {
        say(", fdopen %d", errno);
        return;
    }
    for (int i = 0; i < 3; i++) {
        fprintf(f, "echo line %d\r\n", i);
    }
    fprintf(f, "quit\r\n");
    fflush(f);
    int n = 0;
    for (; fgets(buf, sizeof(buf), f); n++) {}
    say(", stdio %d", n);
    sayline("the last", (int)strlen(buf), buf);
    say(", eof %d %d", !!feof(f), !!ferror(f));
    say(" fclose %d", fclose(f));
    say(" %d", close(one));
}

PROSPERO_EXPORT_(prospero_tool)
int prospero_tool(int len)
{
    char mode[16] = {0};
    char dir[400] = {0};
    char host[64] = {0};
    char port[8] = {0};
    int  n = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/mode"),
                                mode, (int)sizeof(mode) - 1);
    int  d = prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/dir"), dir,
                                (int)sizeof(dir) - 1);
    (void)len;
    prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/host"), host, (int)sizeof(host)-1);
    prospero_json_text(PROSPERO_INPUT, prospero_lit("/input/port"), port, (int)sizeof(port)-1);
    outlen = 0;
    dir[d<0 || d>=(int)sizeof(dir) ? 0 : d] = 0;
    if (n<=0 || n>=(int)sizeof(mode)) {
        mode[0] = 0;
    }

    if (!strcmp(mode, "print")) {
        printf("libc: printf %d\n", count++);
        printf("libc: a line ");
        fflush(stdout);
        printf("in two writes\n");
        fprintf(stderr, "libc: to stderr, %s\n", "unbuffered");
        n = snprintf(out, sizeof(out), "printed %d", count);
    } else if (!strcmp(mode, "sleep")) {
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        int r = poll(0, 0, 20);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        long long ms = (t1.tv_sec - t0.tv_sec)*1000LL + (t1.tv_nsec - t0.tv_nsec)/1000000;
        n = snprintf(out, sizeof(out), "slept %lld ms, %d", ms, r);
    } else if (!strcmp(mode, "time")) {
        n = snprintf(out, sizeof(out), "time %lld", (long long)time(0));
    } else if (!strcmp(mode, "malloc")) {
        int            size = 1 << 20;
        unsigned char *p    = malloc((size_t)size);
        long long      sum  = 0;
        memset(p, 3, (size_t)size);
        for (int i = 0; i < size; i++) {
            sum += p[i];
        }
        free(p);
        n = snprintf(out, sizeof(out), "sum %lld", sum);
    } else if (!strcmp(mode, "files")) {
        files(dir);
        n = outlen;
    } else if (!strcmp(mode, "links")) {
        links(dir);
        n = outlen;
    } else if (!strcmp(mode, "net")) {
        net(host, atoi(port));
        n = outlen;
    } else if (!strcmp(mode, "exit")) {
        printf("libc: exiting, without a newline");
        exit(4);
    } else {
        n = snprintf(out, sizeof(out), "libc has no such mode");
        prospero_reply(out, n);
        return 1;
    }
    prospero_reply(out, n);
    return 0;
}
