// AFL++ fuzz layer: the JSON reader and writer, or with -DFUZZ_EVENTS the
// session log's open, recovery, and replay over a one-file stub platform,
// or with -DFUZZ_PROVIDER the engine's parsers of untrusted text, or with
// -DFUZZ_FRAMES the framing of remote links (frame.cpp), or with
// -DFUZZ_IMAGE an image's intake: its kind, its decode through Wuffs
// (image.cpp, wuffs.c), shrinking and PNG encoding, or with -DFUZZ_WEB
// the web tools' text work (web.cpp), or with -DFUZZ_PDF the PDF reader
// (pdf.cpp), or with -DFUZZ_PDFENC its text encodings (pdfenc.cpp), or
// with -DFUZZ_PDFIMG its image decoding (pdfimage.cpp): CCITT fax,
// samples to RGBA, and showing one as a PNG or a JPEG, or with
// -DFUZZ_TERMSECRET the typed lines and masking of terminal secrets
// (termsecret.cpp), or with -DFUZZ_CHART a chart's spec and its data
// (chart.cpp), or with -DFUZZ_DIAGRAM a diagram's source (diagram.cpp),
// or with -DFUZZ_LINEINFO a plugin's debug info (lineinfo.cpp,
// dwarfvars.cpp, wasmvars.cpp, plugdebug.cpp), or with -DFUZZ_HTTPREQ a
// request to the phones' server (httpreq.cpp, phoneserve.cpp). Every
// target links Wuffs and Swashm, from the release files CMake fetched,
// and ariel:
//   $ afl-clang-fast -O2 -g3 -fsanitize=address,undefined \
//         -fsanitize-trap=undefined -I build/_deps/wuffs-src \
//         -c -o wuffs.o src/wuffs.c
//   $ afl-clang-fast -std=c11 -O2 -g3 -fsanitize=address,undefined \
//         -fsanitize-trap=undefined -c -o ariel.o \
//         build/_deps/ariel-src/ariel.c
//   $ clang++ -std=c++20 -O2 -fno-exceptions -fno-rtti \
//         -fno-threadsafe-statics -fno-stack-protector -ffp-contract=off \
//         -fno-math-errno -c -o swashm.o build/_deps/swashm-src/src/swashm.cpp
//   $ afl-clang-fast++ -std=c++20 -fno-exceptions -fno-rtti -g3 \
//         -fsanitize=address,undefined -fsanitize-trap=undefined \
//         -I build/_deps/swashm-src -I build/_deps/ariel-src \
//         -o fuzzjson src/main_fuzz.cpp \
//         wuffs.o ariel.o swashm.o
//   $ mkdir i && printf '{"a":[1,"\\u00e9",null]}' >i/doc
//   $ afl-fuzz -i i -o o ./fuzzjson
//
// Likewise with -DFUZZ_EVENTS, -DFUZZ_PROVIDER, -DFUZZ_FRAMES,
// -DFUZZ_IMAGE, -DFUZZ_WEB, -DFUZZ_PDF, -DFUZZ_PDFENC, -DFUZZ_PDFIMG,
// -DFUZZ_TERMSECRET, -DFUZZ_CHART, -DFUZZ_DIAGRAM, -DFUZZ_MATH,
// -DFUZZ_LINEINFO or -DFUZZ_HTTPREQ for the other targets. FUZZ_PDFIMG
// takes its parameters from the first 16 bytes; seeds are
// test/pdfimage_test.cpp's fax fixtures after 16 bytes that pick their
// kind (byte 0: K+1, then the align and BlackIs1 bits; bytes 1 and 2: the
// columns, little endian; byte 3: twice the rows, odd to count). The PDF
// target has a dictionary, used with AFL++'s own:
//   $ afl-fuzz -i i -o o -x tests/pdffuzz.dict \
//         -x /opt/homebrew/share/afl/dictionaries/pdf.dict ./fuzzpdf
// With -DPROSPERO_ARENACHECK=1 the arena is checked for aliasing, and
// under ASan memory an arena gave back is poisoned.
//
// JSON: an input either fails at an offset inside it, or parses to a root
// spanning the input less surrounding whitespace, and writes canonical
// UTF-8 that parses again and writes back to identical bytes. Written
// inside a record it parses again too, and comes back the same unless
// it nests too deeply to fit, when only its innermost containers change.
//
// Events: opening leaves only complete lines (the original ones followed
// by recovery records), replay agrees with open, and a second open finds
// nothing to repair or recover. All of this holds as well when the log
// refuses truncation, and when writes fail partway through recovery, a
// later open leaves the same file as an undisturbed one would have.
//
// Provider: a stream, chunked at points the input picks, accumulates as
// chat chunks and as Anthropic events into blocks whose request
// encodings, of both kinds, always parse; repaired arguments
// sent back are always an object; cleaned output holds no escape or
// carriage return; normalized paths are rooted, free of "." and ".."
// and stable under renormalizing; edit matches are ordered spans inside
// the text; and URL, discovery, error and cycle parsing never fault.
//
// Image: a decode fails with a reason and no pixels, leaving the arena
// as it was, or gives pixels within the limit, of the size the header
// alone gives, which shrink to a quarter, and which encode as a PNG
// that decodes back to the same pixels.
//
// Web: a page, read as HTML in its charset, becomes clean text and a
// clean title, and when the input holds no ']' or '&' to forge one, each
// "](" in the text opens a link target that is a canonical URL. URLs
// taken from text, bare or not, are canonical; refusals and redirects
// never fault, and a redirect that passes leads to a canonical URL that
// is not refused. The search services' replies parse without fault into
// canonical hit URLs and clean, cut texts, merged as well, and a window
// of a page's text is valid UTF-8.
//
// PDF: the old scan (pdfinfo) never faults. Every token consumes input,
// and tokens tile it, with only whitespace and comments between them.
// The objects parsed from the input print canonically, the same whether
// the input is taken as stable or copied from, and the print parses
// back and prints to identical bytes. In a scratch too small, a parse
// stops for want of memory, never trapping, or prints the same. Every
// decoder (Flate, LZW in both EarlyChange modes, ASCIIHex, ASCII85,
// RunLength, TIFF and PNG predictors), with parameters and a cap the
// input picks, stays within its cap and its budget, and all but Flate
// decode a prefix of their input to a prefix of their whole output.
// A document loads, as not a PDF with nothing found, or with pages
// that are dicts, no more than PDF_PAGEMAX, and every object in its
// xref and its scan resolves and every stream decodes, within budgets
// that never go negative. A second read, at another offset, finds the
// same; in a scratch too small, it finds the same or runs out of memory,
// never trapping. Its text (pdfread) is valid UTF-8 with no controls
// but newline and tab, at most PDF_TEXTMAX, its page markers 1..n at
// the lines pageline names, every placement on a page read and a line
// of it (pdfoutbad); a refusal leaves perm unchanged; two reads at
// different offsets are byte-identical, and in a scratch too small the
// read is the same or cut short for memory. Up to four of its images,
// shown (pdfimage) within limits the input picks, fail with a reason
// leaving their arena as it was, or give a PNG or a JPEG within those
// limits that decodes to the size it states, the same at another
// offset. A window of lines the input picks gets a pick (pdfpick) of at
// most PDF_IMAGES distinct images inside it, in line order, none small
// or undecodable, their shares within PDF_SHOWPIXELS and PDF_SHOWBYTES;
// the window is cut only past PDF_IMAGES, and every image left in it is
// one picked. Inputs over 64 KiB are
// skipped, so the budgets that grow with the input are only fuzzed at
// their minimums.
//
// PDF encodings: a text string decodes to clean text (below) costing
// exactly its untrimmed length, all of it spaces outside the result, or
// to nothing in an arena too small for it; the emitter writes only clean
// text from any value; glyph names give at most PDF_UNIMAX scalars; the
// Cork fallback gives 0 or the code's table entry; UTF-16 decoding
// always advances; and standard widths and tables come from the tables.
// Clean text is valid UTF-8 without NUL, controls, DEL, C1, NBSP, soft
// hyphen, ligature forms or noncharacters.
//
// PDF images: CCITT fax data, with the parameters the input picks,
// decodes to exactly its rows of bits, or fails with a reason leaving
// the arena as it was, and any prefix of the data decodes the same rows
// as far as both decoded cleanly. Samples of any space, depth, Decode,
// colour key and soft mask the input picks, the fax rows among them,
// convert at a size the input picks to opaque pixels of that size and
// nothing more, or fail leaving the arena as it was; shown as a PNG they
// decode back to the size reported, and a JPEG shown passes through or
// converts the same way, in scratch of a size the input picks (byte 15's
// top bit: tight), failing for want of it without touching the result
// arena.
//
// Charts: a spec, then after the first NUL byte a byte that picks the
// data file's format (its low two bits: CSV, TSV, JSON, or as the spec
// says) and a width (the rest), then the bytes of its data file
// (tests/chartfuzz/ has seeds, tests/chartfuzz.dict a dictionary).
// A spec parses, or fails with a reason that is short, valid UTF-8
// without controls, and leaves perm as it was but for the reason; its
// data file likewise loads into tables of at most CHART_ROWMAX rows, a
// column per field the spec reads, or fails the same way. Cells and
// formats (the spec's own, and the default labels) print without
// fault. It prepares into at most CHART_MARKMAX marks, or fails the
// same way, and lays out at three widths, and once for a height too, into
// scenes whose numbers are all finite, whose items lie inside the chart
// (but for half a stroke) unless clipped to the plot, whose arcs and texts
// are well formed, whose text is valid UTF-8, whose hits name items and
// have tips, and whose picks name hits.
// Doing it all again at another offset gives the same tables, text and
// scenes, and in a scratch too small the same or "too much data",
// never a trap.
//
// Diagrams: Mermaid source (tests/diagramfuzz/ has seeds,
// tests/diagramfuzz.dict a dictionary). It parses into a diagram within
// its limits, whose events name participants and blocks it has, whose
// boxes, groups and links name groups and boxes, whose flows name nodes, or
// whose commits name branches and commits before them, or fails as a spec
// does. The spec of one that is a chart is run as above.
// The others lay out at three widths into scenes no wider than asked, whose
// items keep a chart's rules, and a small one's those of
// test/diagramcheck.cpp, test/graphcheck.cpp and test/sankeycheck.cpp, or is
// "too large to draw"; one said to be the same at any greater width is. At
// another offset it is all the same, and in a scratch too small the same or
// too large.
//
// Math: TeX, its first byte picking display (odd) or inline (tests/
// mathfuzz/ has seeds, tests/mathfuzz.dict a dictionary). It parses, or
// fails with a reason that is short, valid UTF-8 without controls; laid
// out at two measures of unknown characters, its scene's numbers are all
// finite, its boxes not negative, its items within MATH_ITEMMAX, each
// with a size, a known font and a kind, its segments in order and
// tiling the items before the tag. Again at another offset, the same.
//
// Line info: a module, a source map, or a module's sections apart
// (fuzzlineinfo; tests/linefuzz/ has seeds, tests/linefuzz.dict a
// dictionary). It has rows, in order, inside the code, of files in the
// list, a line table's up to an end; or it has a reason, and perm is as
// it was. Each file is there once, and what the lookups say of an offset
// is what a search of every row does. Read again it is the same, and in
// little memory the same or "too large", never an exit. The debugger's
// places in a module (plugdebug.cpp) are sites of its functions, each
// once and in order, on lines of its own files, and a line's breakpoint
// goes to one of them at that line or a later one.
//
// HTTP requests: the address in the settings, a NUL byte, and what came
// (tests/httpfuzz/ has seeds, tests/httpfuzz.dict a dictionary). However
// little of it has come, it is read as all of it is, or more is wanted.
// The parts of one taken are well formed and within its head, and a
// reader that is less strict finds the same Host, Origin, key and length
// there, once each, and no Transfer-Encoding. An address that is taken
// names itself, and what passes as its own names it or this computer, as
// does the page it comes from. The body, whatever is in it, makes a
// command of a phone's that says what it said and nothing but what a
// phone may, or fails with a reason, and as a line of a log with one sid
// and one seq, it has the seq that the log's reader finds, or none.
//
// Without AFL++ it runs one input from standard input.
//
// This is free and unencumbered software released into the public domain.
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "prospero.cpp"

#ifndef __AFL_FUZZ_TESTCASE_LEN
static ssize_t fuzzlen;
static i32     fuzzruns;
static u8      fuzzbuf[1<<16];
#  define __AFL_FUZZ_INIT()
#  define __AFL_INIT()
#  define __AFL_FUZZ_TESTCASE_BUF fuzzbuf
#  define __AFL_FUZZ_TESTCASE_LEN fuzzlen
#  define __AFL_LOOP(n) \
       (!fuzzruns++ && (fuzzlen = read(0, fuzzbuf, sizeof(fuzzbuf))) >= 0)
#endif

// One file, standing in for any path, with failures on request.
struct Os {
    u8 *data;
    iz  len;
    iz  cap;
    b32 exists;
    b32 failtrunc;   // os_logtrunc fails
    b32 failwrites;  // os_logwrite fails once writes runs out
    i32 writes;
};

[[noreturn]] static void os_oom() { __builtin_trap(); }  // a bug at these sizes

#if PROSPERO_ARENACHECK
static void os_arenafault(Str msg)
{
    write(2, msg.data, (uz)msg.len);
}
#endif
static b32 os_commit(Region *, iz) { return 0; }
static b32 os_committop(Region *, iz) { return 0; }
static void os_decommit(Region *, iz) {}
static Region *os_reserve(Os *, iz, char const *, i32) { return 0; }
static void os_release(Os *, Region *) {}
static MemStat os_memstat(Os *, Arena) { return {-1, -1}; }
static i64  os_ticks(Os *) { return 0; }
static i64  os_time(Os *) { return 0; }
static i64  os_utcoffset(Os *, i64) { return 0; }
static u64  os_random(Os *) { return 0; }
static b32  os_randbytes(Os *, u8 *, iz) { return 0; }

static Read os_read(Os *os, Arena *a, Str, iz max)
{
    Read r = {};
    if (!os->exists) {
        r.err = READ_NOTFOUND;
        return r;
    }
    r.size = os->len;
    if (os->len > max) {
        r.err = READ_TOOBIG;
        return r;
    }
    r.data = clone(a, {os->data, os->len});
    return r;
}

static b32     os_write(Os *, Arena, Str, Str) { return 0; }
static b32     os_writemode(Os *, Arena, Str, Str, i32) { return 0; }
static i32     os_writenew(Os *, Arena, Str, Str) { return -1; }
static b32     os_mkdirs(Os *, Arena, Str) { return 0; }
static b32     os_mkprivate(Os *, Arena, Str) { return 0; }
static Dirent *os_list(Os *, Arena *, Str, i32, b32 *) { return 0; }
static Listing os_listall(Os *, Arena *, Str, b32, iz, void (*)(void *), void *) { return {}; }
static Stat    os_stat(Os *, Arena, Str) { return {}; }
static b32     os_rename(Os *, Arena, Str, Str) { return 0; }
static b32     os_remove(Os *, Arena, Str) { return 0; }
static b32     os_print(Os *, i32, Str) { return 1; }
static Str     os_getenv(Os *, Arena *, Str) { return {}; }
static Str     os_exepath(Os *, Arena *) { return "prospero"; }
static Str     os_self(Os *, Arena *) { return {}; }
static b32     os_canenter(Os *, Arena, Str) { return 0; }
static b32     os_thread(Os *, void (*)(void *), void *) { return 0; }
static void    os_lockinit(Lock *) {}
static void    os_lock(Lock *) {}
static void    os_unlock(Lock *) {}
static b32     os_eventinit(Event *) { return 1; }
static void    os_signal(Event *) {}
static b32     os_wait(Event *, i32) { return 0; }

static iz os_logopen(Os *os, Arena, Str)
{
    os->exists = 1;
    return 0;
}

static b32 os_logwrite(Os *os, iz, Str s)
{
    if (os->failwrites) {
        if (!os->writes) {
            return 0;
        }
        os->writes--;
    }
    if (s.len > os->cap-os->len) {
        return 0;
    }
    copybytes(os->data+os->len, s.data, s.len);
    os->len += s.len;
    return 1;
}

static b32 os_logsync(Os *, iz) { return 1; }

static b32 os_logtrunc(Os *os, iz, i64 len)
{
    if (os->failtrunc || len<0 || len>os->len) {
        return 0;
    }
    os->len = (iz)len;
    return 1;
}

static void os_logclose(Os *, iz) {}

static void    os_oldreal(Os *, b32) {}
static Read    os_read(Os *os, Arena *a, Real path, iz max) { return os_read(os, a, path.path, max); }
static b32     os_write(Os *, Arena, Real, Str) { return 0; }
static i32     os_writenew(Os *, Arena, Real, Str) { return -1; }
static b32     os_mkdirs(Os *, Arena, Real) { return 0; }
static Dirent *os_list(Os *, Arena *, Real) { return 0; }
static Listing os_listall(Os *, Arena *, Real, b32, iz, void (*)(void *), void *) { return {}; }
static Stat    os_stat(Os *, Arena, Real) { return {}; }
static b32     os_remove(Os *, Arena, Real) { return 0; }
static iz      os_logopen(Os *, Arena, Real) { return -1; }
static Read    os_readat(Os *, Arena *, Real, i64, iz) { return {{}, 0, READ_NOTFOUND}; }
static iz      os_lockfile(Os *, Arena, Real) { return -1; }
static FileOpen os_fileopen(Os *, Arena, Real, i32) { return {-1, FILE_ENOTFOUND}; }
static iz      os_fileread(Os *, iz, i64, u8 *, iz) { return -1; }
static b32     os_filewrite(Os *, iz, i64, Str) { return 0; }
static Stat    os_filestat(Os *, iz) { return {}; }
static b32     os_filesize(Os *, iz, i64) { return 0; }
static b32     os_filesync(Os *, iz) { return 0; }
static void    os_fileclose(Os *, iz) {}
static Stat    os_lstat(Os *, Arena, Real) { return {}; }
static Str     os_readlink(Os *, Arena *, Real) { return {}; }
static i32     os_unlink(Os *, Arena, Real) { return FILE_ENOTFOUND; }
static i32     os_rmdir(Os *, Arena, Real) { return FILE_ENOTFOUND; }
static i32     os_rename(Os *, Arena, Real, Real) { return FILE_ENOTFOUND; }
static Listing os_listlinks(Os *, Arena *, Real, iz, void (*)(void *), void *) { return {}; }

static Read os_readat(Os *, Arena *, Str, i64, iz) { return {{}, 0, READ_NOTFOUND}; }
static Slice<Str> os_environ(Os *, Arena *) { return {}; }
static Slice<Str> os_launchenv(Os *, Arena *) { return {}; }
static iz    os_stdin(Os *, u8 *, iz) { return 0; }
static Str   os_realpath(Os *, Arena *, Str) { return {}; }
static b32   os_haslink(Os *, Arena, Str, iz) { return 0; }
static Str   os_farmount(Os *, Arena *, Str) { return {}; }
static Str   os_hostids(Os *, Arena *) { return {}; }
static Proc *os_spawn(Os *, Spawn *, Arena) { return 0; }
static Proc *os_spawnio(Os *, Spawn *, Arena) { return 0; }
static b32 os_launch(Os *, Arena, Slice<Str>, Str, Slice<Str>, Str, b32) { return 0; }
static b32   os_procwrite(Os *, Proc *, Str) { return 0; }
static void  os_kill(Os *, Proc *, b32) {}
static void  os_letgo(Os *, Proc *) {}
static void  os_procfree(Os *, Proc *) {}
static Proc *os_ptyspawn(Os *, Spawn *, PtySize, iz, Arena) { return 0; }
static Str   os_ptypeek(Os *, Proc *, iz) { return {}; }
static void  os_ptytake(Os *, Proc *, iz) {}
static b32   os_ptyresize(Os *, Proc *, PtySize) { return 0; }
static b32   os_ptybusy(Os *, Proc *) { return 0; }
static b32   os_ptyable(Os *) { return 0; }
static i32   os_ptymode(Os *, Proc *) { return PTY_UNKNOWN; }
static iz    os_lockfile(Os *, Arena, Str) { return -1; }
static void  os_unlockfile(Os *, iz) {}
static b32   os_lockheld(Os *, Arena, Str) { return 0; }
static Http *os_http(Os *, HttpReq *, Arena) { return 0; }
static void  os_httpcancel(Os *, Http *) {}
static void  os_httpfree(Os *, Http *) {}
static Net    *os_net(Os *, NetReq *, Arena) { return 0; }
static void    os_nettls(Os *, Net *) {}
static void    os_netsend(Os *, Net *, Str) {}
static void    os_netshut(Os *, Net *) {}
static void    os_netroom(Os *, Net *, i64) {}
static void    os_netclose(Os *, Net *) {}
static Str   os_lasterr(Os *, Arena *) { return {}; }
static Str   os_endpoint(Os *, Arena *, Str, Str) { return {}; }
static Listener *os_listen(Os *, Arena, Str, Mailbox *) { return 0; }
static Listener *os_listenport(Os *, i32, iz, Mailbox *, u64, i32, b32 *, u32) { return 0; }
static b32 os_loopback(Os *, Mailbox *, u32, u64, i32, Str, i32 *) { return 0; }
static b32   os_listenused(Os *, Listener *) { return 0; }
static void  os_unlisten(Os *, Listener *) {}
static Conn *os_connect(Os *, Arena, Str, Mailbox *, u64) { return 0; }
static b32   os_listening(Os *, Arena, Str) { return 0; }
static b32   os_connwrite(Os *, Conn *, Str) { return 0; }
static iz    os_connqueued(Os *, Conn *) { return 0; }
static u32   os_connfar(Os *, Conn *) { return 0; }
static u32   os_lanaddr(Os *) { return 0; }
static b32   os_addrours(Os *, u32) { return 0; }
static void  os_connclose(Os *, Conn *) {}
static Detached os_detach(Os *, Arena, Slice<Str>, Str, Str) { return {}; }
static i32   os_pid(Os *) { return 1; }
static b32   os_pidalive(Os *, i32) { return 0; }
static b32   os_fromterminal(Os *) { return 0; }
static Str   os_hostname(Os *, Arena *) { return {}; }
static i32   os_responsible(Os *, i32) { return 0; }
static b32   os_removetree(Os *, Arena, Str) { return 0; }
static b32   os_copyfile(Os *, Arena, Str, Str) { return 0; }
static Str   os_scratchdir(Os *, Arena *) { return {}; }
static Slice<Str> os_tempdirs(Os *, Arena *) { return {}; }
static SandboxProbe os_sandboxprobe(Os *, Arena *, Str) { return {}; }
static b32   os_linkfar(Os *, Arena, Str) { return 0; }
static b32   os_onquit(Os *, Mailbox *, u32) { return 1; }


// Valid UTF-8 without surrogates or raw control characters.
static b32 cleanjson(Str s)
{
    for (iz i = 0; i < s.len;) {
        if (s[i] < 0x20) {
            return 0;
        }
        i32 c = utf8strict(s, &i);
        if (c<0 || (c>=0xd800 && c<=0xdfff)) {
            return 0;
        }
    }
    return 1;
}

// Exercise the accessors and the number printer over a parsed tree,
// returning its depth in arrays and objects.
static i32 walk(Json *j, Arena scratch)
{
    if (j->type == JSON_NUMBER) {
        jsonint(j, 0);
        f64 v = jsonfloat(j, 0);
        Buf     b(&scratch, 64);
        JsonOut w = {&b};
        putfloat(&w, v);
        Str   s = finish(&b);
        Float f = parsefloat(s);
        if (v-v != 0) {
            assert(s == "null");
        } else {
            f64 m = v<0 ? -v : v;
            f64 d = f.val>v ? f.val-v : v-f.val;
            assert(f.ok);
            assert(m<1e-300 || m>1e300 || d<=m*1e-13);
        }
    }

    iz  i     = 0;
    i32 depth = 0;
    for (Json *e = j->child; e; e = e->next, i++) {
        if (i < 16) {
            assert(jsonat(j, i) == e);
            if (j->type == JSON_OBJECT) {
                assert(jsonget(j, e->key)->key == e->key);
            }
        }
        i32 d = walk(e, scratch);
        depth = d>depth ? d : depth;
    }
    assert(i == jsonlen(j));
    assert(jsonat(j, i)->type == JSON_MISSING);
    return depth + (j->type==JSON_ARRAY || j->type==JSON_OBJECT);
}

static Str canon(Arena *a, Json *j)
{
    Buf     b(a, 1<<12);
    JsonOut w = {&b};
    putjson(&w, j);
    return finish(&b);
}

static void fuzzjson(Arena a, Str src)
{
    JsonDoc d = jsonparse(&a, src);
    if (!d.ok) {
        assert(d.root->type == JSON_MISSING);
        assert(d.off>=0 && d.off<=src.len && d.err.len);
        return;
    }
    assert(d.root->raw == trim(src));
    i32 depth = walk(d.root, a);

    Str one = canon(&a, d.root);
    assert(cleanjson(one));
    JsonDoc d2 = jsonparse(&a, one);
    assert(d2.ok);
    assert(canon(&a, d2.root) == one);

    // One level down, as in a request or a record
    Buf   b(&a, 1<<12);
    EvOut w = evbegin(&b, "s", 1, 0, EV_NOTE);
    putkey(&w.json, "v");
    putjson(&w.json, d.root);
    JsonDoc d3 = jsonparse(&a, evend(&w));
    assert(d3.ok);
    Json *v = jsonget(d3.root, "v");
    if (depth < JSON_MAXDEPTH) {
        assert(canon(&a, v) == one);
    } else {
        assert(walk(v, a) == JSON_MAXDEPTH-1);
    }
}

static Os *newos(Arena *a, Str src)
{
    Os *os = alloc<Os>(a);
    os->cap    = 4*src.len + 4096;
    os->data   = allocbytes(a, os->cap);
    os->len    = src.len;
    os->exists = 1;
    copybytes(os->data, src.data, src.len);
    return os;
}

// Check a log just opened: complete lines, a replay that agrees, and
// nothing left for another open to do. Returns the file.
static Str checklog(Os *os, EventLog *log, Arena perm, Arena scratch)
{
    assert(log->ok);
    Str file = {os->data, os->len};
    assert(!file.len || file[file.len-1]=='\n');

    Replay r = logreplay(os, &perm, scratch, "events.jsonl", "s", 0, os->cap);
    assert(r.ok && r.last==log->seq);
    i64 last = 0;
    for (iz i = 0; i < r.lines.len; i++) {
        Arena tmp = scratch;
        EvRec rec = evparse(&tmp, r.lines[i]);
        assert(evvalid(&rec, "s", last));
        last = rec.seq;
    }
    logclose(log);

    EventLog again = logopen(os, &perm, scratch, "events.jsonl", "s", os->cap);
    assert(again.ok && !again.torn && !again.synth);
    assert(again.seq==log->seq && again.bad==log->bad);
    logclose(&again);
    return file;
}

static void fuzzevents(Arena a, Str src)
{
    Arena perm    = a;
    perm.end      = perm.beg + (perm.end - perm.beg)/2;
    Arena scratch = a;
    scratch.beg   = perm.end;
    Str   path    = "events.jsonl";

    Os      *os   = newos(&perm, src);
    EventLog log  = logopen(os, &perm, scratch, path, "s", os->cap);
    Str      want = checklog(os, &log, perm, scratch);
    assert(startswith(want, takehead(src, src.len-log.torn)));

    // Truncation refused: the torn tail is ended instead, and kept
    Os *nt = newos(&perm, src);
    nt->failtrunc = 1;
    EventLog keep = logopen(nt, &perm, scratch, path, "s", nt->cap);
    Str      kept = checklog(nt, &keep, perm, scratch);
    assert(!keep.torn && startswith(kept, src));

    // A write fails partway through recovery: the open fails, and the
    // next one finishes the job as if nothing had happened
    if (log.synth) {
        Os *pw = newos(&perm, src);
        pw->failwrites = 1;
        pw->writes     = (i32)(src.len % log.synth);
        EventLog fail = logopen(pw, &perm, scratch, path, "s", pw->cap);
        assert(!fail.ok && fail.fd<0);
        pw->failwrites = 0;
        EventLog redo = logopen(pw, &perm, scratch, path, "s", pw->cap);
        assert(redo.seq == log.seq);
        assert(checklog(pw, &redo, perm, scratch) == want);
    }
}

// Provider

static void fuzzpaths(Arena a, Str src, b32 win)
{
    Str cwd = win ? Str("C:/w") : Str("/w");
    Str p   = normpath(&a, cwd, src, win);
    iz  r   = pathroot(p, win);
    assert(r > 0);
    for (Str rest = cuthead(p, r); rest.len;) {
        Cut c = cut(rest, '/');
        assert(c.head.len && c.head!="." && c.head!="..");
        rest = c.tail;
    }
    assert(normpath(&a, cwd, p, win) == p);
}

static void fuzzspans(Str hay, Slice<EditSpan> m)
{
    iz last = 0;
    for (iz i = 0; i < m.len; i++) {
        assert(m[i].beg>=last && m[i].beg<=m[i].end && m[i].end<=hay.len);
        last = m[i].end;
    }
}

static void fuzzprovider(Arena a, Str src)
{
    // The stream, cut where the input's own bytes say. The tokenizer and
    // the partial response grow in their own half of the arena, while
    // each chunk's events and parses use the other, reset per chunk.
    Arena own = a;
    own.end   = own.beg + (a.end - a.beg)/2;
    Arena scr = a;
    scr.beg   = own.end;
    Partial *p   = newpartial(&own);
    Partial *q   = newpartial(&own);  // the same events as Anthropic's
    Sse      sse = newsse(&own, 1<<12);
    for (Str rest = src; rest.len;) {
        iz  n   = 1 + rest[0]%23;
        Str got = takehead(rest, n<rest.len ? n : rest.len);
        rest = cuthead(rest, got.len);
        Arena t = scr;
        Slice<SseEvent> evs = ssefeed(&sse, got, &t);
        for (iz i = 0; i < evs.len; i++) {
            JsonDoc d = jsonparse(&t, evs[i].data);
            if (d.ok) {
                Chunk c = applychunk(p, d.root, &t);
                for (iz k = 0; k < c.deltas.len; k++) {
                    assert(c.deltas[k].block>=0 && c.deltas[k].block<p->nblocks);
                }
                c = anchunk(q, d.root, &t);
                for (iz k = 0; k < c.deltas.len; k++) {
                    assert(c.deltas[k].block>=0 && c.deltas[k].block<q->nblocks);
                }
            }
        }
    }
    a = scr;
    for (i32 run = 0; run < 4; run++) {
        b32      complete = run & 1;
        Partial *r        = run<2 ? p : q;
        if (r == q) {
            q->text.len = q->text.len/(1 + run%2);  // a cycle cut away
        }
        Finished f = finishpartial(&a, r, complete, 1, 1);
        assert(f.blocks.len <= r->nblocks);
        for (iz i = 0; i < f.blocks.len; i++) {
            Block *b = &f.blocks[i];
            if (b->type != BLOCK_CALL) continue;
            assert(b->id.len);
            for (iz k = 0; k < b->id.len; k++) {
                assert(alnum(b->id[k]) || b->id[k]=='_' || b->id[k]=='-');
            }
            for (iz k = 0; k < i; k++) {
                assert(f.blocks[k].type!=BLOCK_CALL || f.blocks[k].id!=b->id);
            }
        }
        ModelConf mc = {};
        mc.name      = "m";
        mc.reasoning = "reasoning_content";
        Msg m[3] = {};
        m[0].role   = ROLE_USER;
        m[0].text   = src;
        m[1].role   = ROLE_ASSISTANT;
        m[1].blocks = f.blocks;
        m[2].role   = ROLE_TOOL;
        m[2].callid = "c";
        m[2].text   = src;
        ChatReq req = {};
        req.mc      = &mc;
        req.history = {m+1, 1, 1};
        Arena tmp = a;
        tmp.beg  += (tmp.end - tmp.beg)/2;
        Str body  = encodechat(&a, tmp, &req);
        assert(jsonparse(&a, body).ok);
        req.history   = {m, 3, 3};
        req.thinkfrom = run;
        body = anencode(&a, tmp, &req);
        assert(jsonparse(&a, body).ok);

        // Tools that joined among them, the input as their array, which
        // goes inline or in the tools, either way as JSON
        m[0].seq = 1;
        m[1].seq = 3;
        m[2].seq = 5;
        ToolAdd adds[3] = {{0, src}, {2+run%4, src}, {6, src}};
        req.tools    = "[{\"type\":\"function\",\"function\":{\"name\":\"x\"}}]";
        req.base     = req.tools;
        req.adds     = {adds, 3, 3};
        req.inlineok = 1;
        body = anencode(&a, tmp, &req);
        assert(jsonparse(&a, body).ok);
    }

    // Arguments sent back
    Str     wire = wireargs(&a, src);
    JsonDoc d    = jsonparse(&a, wire);
    assert(d.ok && d.root->type==JSON_OBJECT);

    // Output
    Str clean = cleanoutput(&a, src);
    assert(clean.len <= src.len);
    for (iz i = 0; i < clean.len; i++) {
        assert(clean[i]!=0x1b && clean[i]!='\r');
    }

    // Paths, without NULs (which name nothing)
    if (!cut(src, 0).ok) {
        fuzzpaths(a, src, 0);
        fuzzpaths(a, src, 1);
    }

    // Edits: the haystack before the first newline-pair, the rest needle
    iz  sep    = find(src, "\n\n");
    Str hay    = sep<0 ? src : takehead(src, sep);
    Str needle = sep<0 ? Str("a") : cuthead(src, sep+2);
    if (needle.len) {
        fuzzspans(hay, matchexact(&a, hay, needle));
        fuzzspans(hay, matchnorm(&a, hay, needle));
        // Every rule of the ladder ends in a change or a reason
        EditOut o = editreplace(&a, hay, "f", needle, "x\n", 0);
        assert(o.data.data || o.text.len);
        o = editreplace(&a, hay, "f", needle, needle, 1);
        assert(o.data.data || o.text.len);
    }

    // Patches: parsed or refused, and applied or refused, to the text
    Patch pt = parsepatch(&a, src);
    assert(pt.err.data || pt.files.len);
    for (iz i = 0; i<pt.files.len && !pt.err.data; i++) {
        if (pt.files[i].op == PATCH_UPDATE) {
            EditOut o = patchupdate(&a, hay, "f", &pt.files[i]);
            assert(o.data.data || o.text.len);
        }
    }
    Str tag = filetag(&a, src);
    assert(tag.len == 4);

    Url u = parseurl(src);
    assert(!u.ok || (u.host.len && u.port>0 && u.port<65536 && u.path.len && u.path[0]=='/'));
    parsemodels(a, src, "m", 0);
    classify(500, src);
    retryafter(src, 0);
    errormessage(&a, src);
    Cycle *c = alloc<Cycle>(&a);
    cyclefeed(c, src);
}

// Frames, two ways. First the input as a stream from a peer, cut where
// its bytes say, into a decoder and a link up and running: whatever it
// holds, the decoder takes only whole, valid frames, nothing after it
// breaks, and what the link writes back decodes cleanly. Then the
// input's lines sent over a link whose streams break where its bytes
// say, losing what was in flight: the other side gets every line once,
// in order.
static void fuzzframes(Arena a, Str src)
{
    // A hostile peer
    {
        Arena    t = a;
        FrameDec d = newframedec(&t, 1<<10);
        Link     l = newlink(&t, 1, 1<<12, 16);
        linkconnect(&l, 0);
        FrameIn  hello = {};
        u8       tok[FRAME_TOKEN] = {0, 0, 0, 0, 0, 0, 0, 2};
        hello.type    = FRAME_REPLAY;
        hello.id      = 1;
        hello.payload = {tok, FRAME_TOKEN};
        assert(linkframe(&l, &hello, 0) == LINK_READY);
        linksend(&l, "x");
        i64 now = 0;
        b32 bad = 0;
        for (Str rest = src; rest.len;) {
            iz  n  = 1 + rest[0]%31;
            Str in = takehead(rest, n<rest.len ? n : rest.len);
            rest = cuthead(rest, in.len);
            for (FrameIn f; (f = framenext(&d, &in)).ok;) {
                assert(!bad);
                assert(f.type==FRAME_REGULAR || f.type==FRAME_ACK ||
                       f.type==FRAME_KEEPALIVE || f.type==FRAME_REPLAY ||
                       f.type==FRAME_DISCONNECT);
                assert(f.payload.len <= 1<<10);
                i32 ev = linkframe(&l, &f, now += 1000000);
                assert(ev>=LINK_NONE && ev<=LINK_BROKEN);
                linksend(&l, f.payload);
                linktick(&l, now);
            }
            bad |= d.bad;
            assert(!d.bad || !in.len || framenext(&d, &in).ok==0);

            // What it writes back is well formed
            Arena    u   = t;
            Str      out = linkout(&l, &u, now);
            FrameDec e   = newframedec(&u, 1<<12);
            while (framenext(&e, &out).ok) {}
            assert(!e.bad && !out.len && !e.len);
        }
    }

    // Lines over breaking streams
    {
        Arena t = a;
        Link  x = newlink(&t, 0x11, 1<<14, 1<<10);
        Link  y = newlink(&t, 0x22, 1<<14, 1<<10);
        Slice<Str> lines = {};
        for (Str rest = src; rest.len;) {
            Cut c = cut(rest, '\n');
            lines = push(&t, lines, c.head);
            rest  = c.tail;
        }
        Buf got(&t, src.len + 64);
        iz  sent = 0, cutat = 0;
        i64 now  = 0;
        b32 done = 0;  // nothing left to say on either side
        for (i32 stream = 0; stream < 64; stream++) {
            FrameDec dx = newframedec(&t, 1<<14);  // what the links take
            FrameDec dy = newframedec(&t, 1<<14);
            linkconnect(&x, now);
            linkconnect(&y, now);
            for (; sent<lines.len && linksend(&x, lines[sent]); sent++) {}
            // Run until the stream breaks after so many bytes
            iz budget = src.len ? 1 + src[cutat++ % src.len]*7 : 1<<20;
            b32 quiet = 0;
            for (i32 round = 0; round < 100 && budget>0 && !quiet; round++) {
                now += 3000000;
                linktick(&x, now);
                linktick(&y, now);
                Arena u   = t;
                Str   ox  = linkout(&x, &u, now);
                Str   oy  = linkout(&y, &u, now);
                quiet = !ox.len && !oy.len && sent==lines.len;
                ox = takehead(ox, ox.len<budget ? ox.len : budget);
                budget -= ox.len;
                for (FrameIn f; (f = framenext(&dy, &ox)).ok;) {
                    if (linkframe(&y, &f, now) == LINK_DATA) {
                        print(&got, f.payload);
                        putbyte(&got, '\n');
                    }
                }
                for (FrameIn f; (f = framenext(&dx, &oy)).ok;) {
                    linkframe(&x, &f, now);
                }
                assert(!dx.bad && !dy.bad);
                for (; sent<lines.len && linksend(&x, lines[sent]); sent++) {}
            }
            if (quiet) {
                done = 1;
                break;
            }
        }
        // Everything sent arrived once, in order
        Buf want(&t, src.len + 64);
        for (iz i = 0; i < sent; i++) {
            print(&want, lines[i]);
            putbyte(&want, '\n');
        }
        Str g = finish(&got);
        Str w = finish(&want);
        assert(g.len <= w.len && takehead(w, g.len)==g);
        assert(!done || g==w);
    }
}

static b32 fuzzutf8(Str s)  // whether s is valid UTF-8
{
    for (iz i = 0; i < s.len;) {
        i32 c = utf8strict(s, &i);
        if (c<0 || (c>=0xd800 && c<=0xdfff)) {
            return 0;
        }
    }
    return 1;
}

static void fuzzhits(Arena *a, WebHits *h, i32 max)
{
    assert(h->hits.len <= max);
    for (iz i = 0; i < h->hits.len; i++) {
        WebHit *x = &h->hits[i];
        assert(weburl(a, x->url) == x->url);
        assert(webclean(a, x->title) == x->title);
        assert(webclean(a, x->excerpt) == x->excerpt);
        assert(x->title.len<=WEB_TITLEMAX && x->excerpt.len<=WEB_EXCERPTMAX);
    }
    assert(webclean(a, h->summary) == h->summary);
}

static void fuzzweb(Arena a, Str src)
{
    // A page: clean text, its links' targets canonical
    {
        Arena   t    = a;
        Str     html = webutf8(&t, "text/html", src, 1);
        WebPage p    = webhtml(&t, html, "https://example.com/a/b");
        assert(fuzzutf8(html));
        assert(webclean(&t, p.text) == p.text);
        assert(webclean(&t, p.title) == p.title);
        assert(p.title.len <= WEB_TITLEMAX);
        // Without these in the input, every "](" opens a link's target,
        // which runs to some ')' before any whitespace
        b32 own = find(src, "]")<0 && find(src, "&")<0;
        for (Str rest = p.text; own;) {
            iz k = find(rest, "](");
            if (k < 0) {
                break;
            }
            rest = cuthead(rest, k+2);
            b32 ok = 0;
            for (iz e = 0; e<rest.len && !whitespace(rest[e]) && !ok; e++) {
                Str url = takehead(rest, e);
                ok = rest[e]==')' && weburl(&t, url)==url;
            }
            assert(ok);
        }
        Str latin = webutf8(&t, "text/plain; charset=latin1", src, 0);
        assert(fuzzutf8(latin));
    }

    // URLs from text, refusals and redirects
    for (i32 bare = 0; bare < 2; bare++) {
        Arena      t    = a;
        Slice<Str> urls = weburls(&t, src, bare);
        for (iz i = 0; i < urls.len; i++) {
            assert(weburl(&t, urls[i]) == urls[i]);
            assert(iniurlclean(&t, urls[i]) == urls[i]);
            webrefuse(urls[i]);
        }
    }
    {
        Arena t   = a;
        Str   url = weburl(&t, src);
        if (url.data) {
            assert(weburl(&t, url) == url);
            assert(iniurlclean(&t, url) == url);
            webrefuse(url);
        }
        WebRedirect r = webredirect(&t, "https://example.com/a", src);
        if (r.kind == WEBR_BAD) {
            assert(r.why.len);
        } else {
            assert(weburl(&t, r.url) == r.url);
            assert(!webrefuse(r.url).data);
        }
        webkind(src, src);
    }

    // Search replies
    {
        Arena   t      = a;
        WebHits hits[] = {
            websearxng(&t, src, 5),
            webexa(&t, src, 5),
            webkeenable(&t, src, 5),
            webanthropic(&t, src, 5),
        };
        WebHits acc = {};
        for (iz i = 0; i < countof(hits); i++) {
            fuzzhits(&t, hits+i, 5);
            webmerge(&t, &acc, hits[i], 8);
        }
        fuzzhits(&t, &acc, 8);
        websearchtext(&t, src, "S", "D", &acc, webnonce(&t, 1));
    }

    // A window of a page's text
    {
        Arena t    = a;
        Str   text = webclean(&t, src);
        iz    off  = src.len<2 ? 0 : (src[0] | src[1]<<8) % (text.len ? text.len : 1);
        iz    max  = src.len<3 ? 64 : 1 + src[2]*5;
        Str   out  = webfetchtext(&t, "https://example.com/", "T", "text/plain",
                                  text, off, max, "nonce123");
        assert(fuzzutf8(out));
    }
}

#if FUZZ_PDFENC
static b32 fuzzpdfclean(Str s)
{
    for (iz i = 0; i < s.len;) {
        i32 c = utf8strict(s, &i);
        if (c<0x20 || (c>=0x7f && c<=0xa0) || c==0xad ||
            (c>=0xd800 && c<=0xdfff) || (c>=0xfb00 && c<=0xfb06) ||
            (c&0xfffe)==0xfffe) {
            return 0;
        }
    }
    return 1;
}

static void fuzzpdfenc(Arena a, Str src)
{
    {
        Arena t    = a;
        u8   *beg  = (u8 *)t.beg;
        Str   r    = pdftextstr(&t, src);
        u8   *end  = (u8 *)t.beg;
        iz    cost = end - beg;
        assert(fuzzpdfclean(r));
        assert(cost <= 3*src.len);
        if (r.len) {
            assert(r.data>=beg && r.data+r.len<=end);
            assert(r[0]!=' ' && r[r.len-1]!=' ');
        }
        for (u8 *p = beg; p < end; p++) {
            assert((p>=r.data && p<r.data+r.len) || *p==' ');
        }

        // Too small an arena: nothing, and never a trap
        Arena small = carve(&t, cost/2);
        Str   z     = pdftextstr(&small, src);
        assert(!cost || !z.len);
    }

    {
        u32 cp[PDF_UNIMAX];
        i32 n = pdfglyphname(src, cp);
        assert(n>=0 && n<=PDF_UNIMAX);
        for (i32 i = 0; i < n; i++) {
            assert(cp[i]<=0x10ffff && (cp[i]<0xd800 || cp[i]>0xdfff));
        }
        i32 code = src.len ? src[0] : 0;
        u32 k    = pdfcork(src, code);
        assert(!k || k==PDF_CORK[code]);
    }

    for (b32 le = 0; le < 2; le++) {
        for (iz i = 0; i < src.len;) {
            iz  was = i;
            i32 c   = pdfutf16(src, &i, le);
            assert(i>was && i<=src.len);
            assert(c>=0 && c<=0x10ffff && (c<0xd800 || c>0xdfff));
        }
    }

    {
        Arena t = a;
        Buf   b(&t, 64);
        for (iz i = 0; i+8 <= src.len; i += 8) {
            i64 v;
            memcpy(&v, src.data+i, 8);
            pdfputcp(&b, v);
            pdfputcp(&b, (i32)v);
            pdfputcp(&b, (u16)v);
            pdfputcp(&b, (u8)v);
        }
        assert(fuzzpdfclean(finish(&b)));
    }

    u16 const *ws[] = {PDF_HELVW, PDF_HELVBW, PDF_TIMESW,
                       PDF_TIMESBW, PDF_TIMESIW, PDF_TIMESBIW};
    for (i32 c = -1; c <= 256; c++) {
        i32 w  = pdfstdwidth(src, c);
        b32 ok = !w || w==600;
        for (iz i = 0; !ok && c>=32 && c<=126 && i<countof(ws); i++) {
            ok = w == ws[i][c-32];
        }
        assert(ok);
    }
    u16 const *e = pdfbuiltin(src);
    assert(!e || e==PDF_SYMBOL || e==PDF_ZAPF);
    e = pdfencoding(src);
    assert(!e || e==PDF_STDENC || e==PDF_WINANSI ||
           e==PDF_MACROMAN || e==PDF_PDFDOC);
}
#endif

#if FUZZ_IMAGE
static void fuzzimage(Arena a, Str src)
{
    ImageKind k   = imagekind(a, src);
    byte     *beg = a.beg;
    Image     p   = imgdecode(&a, src, 1<<20);
    assert(!p.err.data == !!p.rgba);
    if (!p.rgba) {
        assert(a.beg == beg);
        return;
    }
    i32 w = p.width;
    i32 h = p.height;
    assert(w>0 && h>0 && (i64)w*h<=1<<20);
    assert(k.mime.data && k.w==w && k.h==h);
    shrink(&a, p.rgba, w, h, (w+1)/2, (h+1)/2);

    Str   png = pngencodez(&a, p.rgba, w, h, 0);
    Image q   = imgdecode(&a, png, 1<<20);
    assert(q.rgba && q.width==w && q.height==h);
    assert(!__builtin_memcmp(p.rgba, q.rgba, (uz)w*h*4));
}
#endif

#if FUZZ_PDF
// The objects parsed from src, in a reader over scratch, printed
// canonically, space-separated, with null data if the parse stopped.
static Str fuzzpdfprint(Arena *perm, Arena scratch, Str src, b32 stable)
{
    Pdf    p = pdfstart(scratch, src, {});
    PdfLex x = {&p, &p.keep, src, 0, stable, 0};
    Buf    b(perm, 256);
    for (i32 n = 0; !p.why.data && pdfpeek(&x)>=0; n++) {
        if (n) putbyte(&b, ' ');
        pdfprintobj(&b, pdfparse(&x));
    }
    return p.why.data ? Str{} : finish(&b);
}

// One filter over in, in a reader over a copy of scratch whose budgets
// are in's, so that every run gets the same caps: its output in perm.
static PdfData fuzzpdffilter(Arena *perm, Arena scratch, i32 id, Str parms,
                             Str in, iz cap)
{
    Pdf     p = pdfstart(scratch, in, {});
    PdfLex  x = {&p, &p.keep, parms, 0, 1, 0};
    PdfObj  d = pdfparse(&x);
    i64     b = p.decoded;
    PdfData r = pdffilter(&p, &p.page, id, d, in, cap);
    assert(r.data.len<=cap && p.decoded>=0);
    assert(id==PDFF_CRYPT || r.data.len<=b-p.decoded);  // charged
    if (id!=PDFF_FLATE && id!=PDFF_LZW) {               // no predictor
        assert(!r.cut || r.data.len==cap || p.why.data);
    }
    r.data = p.why.data ? Str{} : clone(perm, r.data);
    return r;
}

// The decoders over the input past its first six bytes, which pick a
// cap, a point to cut the input, and the predictor's parameters.
static void fuzzpdfdecode(Arena *perm, Arena scratch, Str src)
{
    if (src.len < 6) {
        return;
    }
    u8 *h      = src.data;
    Str in     = cuthead(src, 6);
    iz  cap    = 1 + (h[1]<<8 | h[2]) * (h[0]&1 ? 64 : 1);
    iz  cut    = in.len * h[3] / 255;
    i32 preds[] = {1, 2, 10, 11, 12, 13, 14, 15};
    i32 bpcs[]  = {1, 2, 4, 8, 16, 8, 3, 8};
    Buf parms(perm, 128);
    print(&parms, "<</Predictor ");
    print(&parms, (i64)preds[h[0]>>1 & 7]);
    print(&parms, " /Colors ");
    print(&parms, (i64)(h[4]&3) + 1);
    print(&parms, " /BitsPerComponent ");
    print(&parms, (i64)bpcs[h[4]>>2 & 7]);
    print(&parms, " /Columns ");
    print(&parms, (i64)h[5] + (h[4]&0x80 ? 0 : 1));
    print(&parms, " /EarlyChange ");
    print(&parms, (i64)(h[0]>>4 & 1));
    print(&parms, ">>");
    Str pd = finish(&parms);

    // Each within its cap, and a prefix decoding to a prefix. Outputs,
    // up to two caps' worth, are given back each round.
    i32 ids[] = {PDFF_FLATE, PDFF_LZW, PDFF_AHX, PDFF_A85, PDFF_RL, PDFF_CRYPT};
    for (i32 i = 0; i < countof(ids); i++) {
        Arena   t    = *perm;
        PdfData full = fuzzpdffilter(&t, scratch, ids[i], pd, in, cap);
        if (ids[i]==PDFF_FLATE || !full.data.data) {
            continue;
        }
        PdfData part = fuzzpdffilter(&t, scratch, ids[i], pd, takehead(in, cut), cap);
        assert(startswith(full.data, part.data));
    }

    // A chain the bytes pick, with the parameters for each
    {
        static Str const names[] = {
            "/FlateDecode", "/LZW", "/AHx", "/A85", "/RL", "/DCT", "/Crypt", "/Foo",
        };
        Buf d(perm, 256);
        print(&d, "<</Filter[");
        for (i32 i = 0; i < (h[3]&3)+1; i++) {
            print(&d, names[h[5-i]&7]);
        }
        print(&d, "]/DecodeParms ");
        print(&d, pd);
        print(&d, ">>");
        Str     text = finish(&d);
        Pdf     p    = pdfstart(scratch, in, {});
        PdfLex  x    = {&p, &p.keep, text, 0, 1, 0};
        PdfData r    = pdfdecode(&p, &p.page, pdfparse(&x), in, cap);
        assert(r.data.len<=PDF_STREAMMAX && p.decoded>=0);
        assert(r.image || r.data.len<=cap);
    }
}

static u64 fuzzhash(u64 h, Str s)
{
    for (iz i = 0; i < s.len; i++) {
        h = (h ^ s.data[i]) * 1111111111111111111u;
    }
    return h;
}

// An object, digested without allocating: its kind and contents, a
// stream's dict and raw data.
static u64 fuzzpdfhash(u64 h, PdfObj o)
{
    h = (h ^ (u64)o.kind) * 1111111111111111111u;
    switch (o.kind) {
    case PDFO_BOOL:
    case PDFO_INT:
    case PDFO_REAL:
    case PDFO_REF:
        h = (h ^ (u64)o.i) * 1111111111111111111u;
        break;
    case PDFO_STR:
    case PDFO_NAME:
        h = fuzzhash(h, o.s);
        break;
    case PDFO_ARRAY:
        for (i32 i = 0; i < o.len; i++) h = fuzzpdfhash(h, o.items[i]);
        break;
    case PDFO_DICT:
        for (i32 i = 0; i < 2*o.len; i++) h = fuzzpdfhash(h, o.items[i]);
        break;
    case PDFO_STREAM:
        h = fuzzhash(fuzzpdfhash(h, o.st->dict), o.st->raw);
        break;
    }
    return h;
}

// Every object in a trie of slots resolved, each stream decoded too.
static u64 fuzzpdfslots(Pdf *p, PdfSlot *s, u64 h)
{
    if (!s) {
        return h;
    }
    for (i32 i = 0; i < 4; i++) {
        h = fuzzpdfslots(p, s->child[i], h);
    }
    PdfObj o = pdfresolve(p, s);
    h = fuzzpdfhash(h ^ (u64)s->num, o);
    if (o.kind == PDFO_STREAM) {
        Arena   save = p->page;  // given back after
        PdfData d    = pdfstream(p, &p->page, o, 0);
        assert(p->decoded>=0 && (d.image || d.data.len<=PDF_STREAMMAX));
        h = fuzzhash(h ^ (u64)(d.image<<1 | d.cut), d.data);
        p->page = save;
    }
    return h;
}

// The document read whole, from a reader over scratch: loaded, its
// pages walked, every object the xref and the scan know resolved and
// every stream decoded, within budgets. What it gave, digested.
struct FuzzPdfDoc {
    u64 digest;
    i32 status;
    iz  pages;
    i32 damage;
    b32 recovered;
    Str why;
};

static FuzzPdfDoc fuzzpdfdoc(Arena scratch, Str src)
{
    FuzzPdfDoc r = {};
    Pdf        p = pdfstart(scratch, src, {});
    r.status = pdfload(&p);
    if (r.status == PDFR_NOTPDF) {
        assert(!p.xref && !p.index && !p.why.data);
        return r;
    }
    PdfPages g = pdfpages(&p);
    assert(g.pages.len <= PDF_PAGEMAX);
    u64 h = 0;
    for (iz i = 0; i < g.pages.len; i++) {
        PdfPage pg = g.pages.data[i];
        assert(pg.page.kind == PDFO_DICT);
        assert(pg.rotate>=0 && pg.rotate<360 && pg.rotate%90==0);
        h = fuzzpdfhash(h, pg.page);
    }
    h = fuzzpdfslots(&p, p.xref, h);
    h = p.index ? fuzzpdfslots(&p, p.index->objs, h) : h;
    assert(p.work>=0 && p.decoded>=0 && p.scanned>=0 && p.hops==0);
    r.digest    = h;
    r.pages     = g.pages.len;
    r.damage    = p.damage;
    r.recovered = p.recovered;
    r.why       = p.why;
    return r;
}

static b32 fuzzpdfsame(FuzzPdfDoc a, FuzzPdfDoc b)
{
    return a.digest==b.digest && a.status==b.status && a.pages==b.pages &&
           a.damage==b.damage && a.recovered==b.recovered && a.why==b.why;
}

// Whether two reads gave the same results, byte for byte.
static b32 fuzzpdfsameout(PdfOut *a, PdfOut *b)
{
    if (a->status!=b->status || !(a->why==b->why) || a->pages!=b->pages ||
        !(a->text==b->text) || a->recovered!=b->recovered ||
        a->pageline.len!=b->pageline.len || a->places.len!=b->places.len) {
        return 0;
    }
    for (iz i = 0; i < a->pageline.len; i++) {
        if (a->pageline.data[i] != b->pageline.data[i]) return 0;
    }
    for (iz i = 0; i < a->places.len; i++) {
        PdfPlace x = a->places.data[i];
        PdfPlace y = b->places.data[i];
        if (!(x.label==y.label)) return 0;
        x.label = y.label = {};
        if (__builtin_memcmp(&x, &y, sizeof(x))) return 0;
    }
    return 1;
}

static void fuzzpdfimages(Arena, Str, PdfOut *);

static void fuzzpdf(Arena a, Str src)
{
    pdfinfo(a, src);

    // Tokens tile the input
    {
        Pdf    p    = pdfstart(a, src, {});
        PdfLex x    = {&p, &p.keep, src, 0, 1, 0};
        iz     prev = 0;
        for (;;) {
            PdfTok k = pdflex(&x);
            assert(k.beg>=prev && k.end>=k.beg && k.end<=src.len);
            PdfLex gap = {&p, &p.op, {src.data+prev, k.beg-prev}, 0, 1, 0};
            assert(pdfpeek(&gap) < 0);
            if (!k.kind) {
                assert(k.end==src.len && !p.why.data);
                break;
            }
            assert(k.end > k.beg);
            prev = k.end;
        }
    }

    // Parse, print, parse again and print the same
    Arena perm  = carve(&a, 16<<20);
    Str   once  = fuzzpdfprint(&perm, a, src, 1);
    assert(once.data);
    Str   copy  = fuzzpdfprint(&perm, a, src, 0);
    assert(copy == once);
    Str   twice = fuzzpdfprint(&perm, a, once, 1);
    assert(twice == once);

    // In a small scratch, the same or out of memory
    Arena tiny  = carve(&a, 256 + (src.len ? src[0]*64 : 0));
    Str   small = fuzzpdfprint(&perm, tiny, src, 1);
    assert(!small.data || small==once);

    fuzzpdfdecode(&perm, a, src);

    // The document, read the same at another offset, and in a scratch
    // too small the same or out of memory
    FuzzPdfDoc d1 = fuzzpdfdoc(a, src);
    Arena      at = a;
    allocbytes(&at, 24 + (src.len ? src[0] : 0));
    FuzzPdfDoc d2 = fuzzpdfdoc(at, src);
    assert(fuzzpdfsame(d1, d2));
    Arena      lean = a;
    lean.end = lean.beg + (1<<14) + (src.len>1 ? src[1]<<12 : 0);
    FuzzPdfDoc d3 = fuzzpdfdoc(lean, src);
    assert(fuzzpdfsame(d1, d3) || d3.why=="out of memory");

    // The text, read twice at different offsets in scratches of one size,
    // the same and valid, perm as it was after a refusal; and in a
    // scratch too small, the same or cut short for memory
    Arena   rest = a;
    Arena   p1 = carve(&rest, 8<<20);
    byte   *b1 = p1.beg;
    Arena   s1 = rest;
    s1.end = s1.beg + (24<<20);
    PdfOut  r1 = pdfread(&p1, s1, src, 0);
    assert(!pdfoutbad(&r1, &s1).data);
    assert(r1.status<=PDFR_PARTIAL || p1.beg==b1);
    Arena   s2 = rest;  // past r1's output
    allocbytes(&s2, 40 + (src.len ? src[0] : 0));
    Arena   p2 = carve(&s2, 8<<20);
    s2.end = s2.beg + (24<<20);
    PdfOut  r2 = pdfread(&p2, s2, src, 0);
    assert(fuzzpdfsameout(&r1, &r2));
    Arena   s3 = rest;
    Arena   p3 = carve(&s3, 8<<20);
    s3.end = s3.beg + (1<<15) + (src.len>2 ? src[2]<<14 : 0);
    PdfOut  r3 = pdfread(&p3, s3, src, 0);
    Arena   c3 = s3;  // past r3's output, for the check's scratch
    c3.end = rest.end;
    assert(!pdfoutbad(&r3, &c3).data);
    assert(fuzzpdfsameout(&r1, &r3) || r3.why=="out of memory" ||
           find(r3.text, "out of memory]")>=0 ||
           (r3.status==PDFR_NOPAGES && r1.status!=PDFR_NOPAGES));

    fuzzpdfimages(rest, src, &r1);
}

// Up to 4 of a read's placements shown (pdfimage), within limits the
// input picks, the first twice at different offsets; then a window of
// lines the input picks, and its pick (pdfpick).
static void fuzzpdfimages(Arena rest, Str src, PdfOut *r)
{
    u64 h      = fuzzhash(0x9e3779b97f4a7c15u, src);
    i64 edge   = 8 + (i64)(h % 700);
    i64 pixels = 64 + (i64)(h>>10 & 0x3ffff);
    iz  maxb64 = 256 + (iz)(h>>30 & 0xfffff);
    iz  n      = r->places.len;
    Str first  = {};
    for (iz i = 0; i<4 && i<n; i++) {
        PdfPlace *pl   = r->places.data + (i*n/4 + (iz)(h>>50)%(n/4 + 1)) % n;
        Arena     t    = rest;  // 19 MiB of 40, twice with the offset below
        Arena     perm = carve(&t, 2<<20);
        byte     *beg  = perm.beg;
        t.end = t.beg + (17<<20);
        PdfShown  s    = pdfimage(&perm, t, src, pl, edge, pixels, maxb64);
        assert(!s.data.data == !!s.err.len);
        if (!s.data.data) {
            assert(perm.beg == beg);
            continue;
        }
        assert(s.mime=="image/png" || s.mime=="image/jpeg");
        assert(s.w>=1 && s.h>=1 && s.w<=edge && s.h<=edge && (i64)s.w*s.h<=pixels);
        assert(base64len(s.data.len) <= maxb64);
        Image p = imgdecode(&t, s.data, pixels);
        assert(p.rgba && p.width==s.w && p.height==s.h);
        if (i == 0) {
            first = s.data;
            Arena u = rest;  // past the first: another offset, room for
            allocbytes(&u, (19<<20) + 8 + (src.len ? src[src.len-1] : 0));
            Arena    perm2 = carve(&u, (2<<20) + 64);  // ...its alignments
            u.end = u.beg + (17<<20) + 64;
            PdfShown s2    = pdfimage(&perm2, u, src, pl, edge, pixels, maxb64);
            assert(s2.data == first && s2.mime == s.mime);
        }
    }

    // A window and its pick
    iz lines = 0;
    for (iz i = 0; i < r->text.len; i++) {
        lines += r->text[i] == '\n';
    }
    iz wfirst = 1 + (iz)(h>>8 & 0xffff) % (lines + 1);
    iz wlast  = wfirst + (iz)(h>>24 & 0xffff) % (lines + 1);
    // Limits wider than PDF_SHOWPIXELS and PDF_SHOWBYTES, to be shared
    pixels  = 64 + (i64)(h>>10 & 0x7fffff);
    maxb64  = 256 + (iz)(h>>33 & 0xffffff);
    PdfPick k = pdfpick(rest, r->places, wfirst, wlast, edge, pixels, maxb64);
    assert(k.n>=0 && k.n<=PDF_IMAGES);
    assert(k.last<=wlast && (!k.n || k.last>=wfirst) && (k.cut ? k.n==PDF_IMAGES : k.last==wlast));
    assert(k.edge==edge && k.pixels<=pixels && k.maxb64<=maxb64);
    assert(k.pixels*(k.n ? k.n : 1) <= PDF_SHOWPIXELS);
    assert(k.maxb64*(k.n ? k.n : 1) <= PDF_SHOWBYTES);
    for (i32 i = 0; i < k.n; i++) {
        assert(k.at[i]>=0 && k.at[i]<n);
        PdfPlace *pl = r->places.data + k.at[i];
        assert(pl->line>=wfirst && pl->line<=k.last);
        assert(pl->w>=PDF_PICKMIN && pl->h>=PDF_PICKMIN);
        assert(pl->image!=PDFI_JPX && pl->image!=PDFI_JBIG2);
        assert(!i || r->places.data[k.at[i-1]].line<=pl->line);
        for (i32 j = 0; j < i; j++) {
            PdfPlace *q = r->places.data + k.at[j];
            assert(q->id!=pl->id || (pl->mask && __builtin_memcmp(q->fill, pl->fill, 3)));
        }
    }
    // Every image the window shows is a pick, or one of a pick's, but
    // those past the most on the last pick's line
    iz full = k.n==PDF_IMAGES ? r->places.data[k.at[k.n-1]].line : -1;
    for (iz i = 0; i<n; i++) {
        PdfPlace *pl = r->places.data + i;
        if (pl->line==full || pl->line<wfirst || pl->line>k.last ||
            pl->w<PDF_PICKMIN || pl->h<PDF_PICKMIN ||
            pl->image==PDFI_JPX || pl->image==PDFI_JBIG2) {
            continue;
        }
        b32 found = 0;
        for (i32 j = 0; j<k.n && !found; j++) {
            PdfPlace *q = r->places.data + k.at[j];
            found = q->id==pl->id && (!pl->mask || !__builtin_memcmp(q->fill, pl->fill, 3));
        }
        assert(found);
    }
}
#endif

#if FUZZ_TERMSECRET
// Typed input in chunks, each led by a byte: its length less one (low 6
// bits) and the kind of a line begun in it (high 2). Lines committed are
// learned as secrets, then the rest of the input is masked: no secret of
// TERMSECRET_SUB bytes or more may remain in it, but one of brackets or
// within "[hidden]", which the mask itself writes.
static void fuzztermsecret(Arena a, Str in)
{
    TermLine    l  = {};
    TermSecrets ss = {};
    while (in.len) {
        u8  lead = in[0];
        iz  n    = (lead & 63) + 1;
        i32 kind = lead>>6;
        in = cuthead(in, 1);
        n  = n<in.len ? n : in.len;
        Arena s = a;
        Slice<TermCommit> m = termlinefeed(&s, &l, takehead(in, n), kind);
        for (iz i = 0; i < m.len; i++) {
            assert(m[i].kind==TL_CAND || m[i].kind==TL_SECRET);
            assert(m[i].text.len>0 && m[i].text.len<=TERMLINE_CAP);
            termsecretadd(&ss, m[i].text, m[i].kind==TL_SECRET ? 2 : 1);
        }
        in = cuthead(in, n);
        if (n == 64) {
            break;  // the rest is the text to mask
        }
    }
    iz  hidden = 0;
    Str out    = termmask(&a, in, &ss, &hidden);
    assert(hidden || out.data==in.data);
    for (i32 k = 0; k < TERMSECRETS; k++) {
        Str v = {ss.s[k].buf, ss.s[k].len};
        if (v.len<TERMSECRET_SUB || find(v, "[")>=0 || find(v, "]")>=0 ||
            find("[hidden]", v)>=0) {
            continue;
        }
        assert(find(out, v) < 0);
    }
}
#endif

#if FUZZ_CHART || FUZZ_DIAGRAM
#include "chart.cpp"

static u64 fuzzmix(u64 h, Str s)
{
    return (h ^ hash(s)) * 1111111111111111111u;
}

static u64 fuzzmixf(u64 h, f64 v)
{
    return fuzzmix(h, {(u8 *)&v, sizeof(v)});
}

static void fuzzwhy(Str why)
{
    assert(why.len>0 && why.len<=CHART_WHYMAX);
    for (iz i = 0; i < why.len;) {
        i32 c = utf8strict(why, &i);
        assert(c>=0x20 && c!=0x7f && !(c>=0xd800 && c<=0xdfff));
    }
}

static f32 fuzzmeasure(void *, i32 font, f32 scale, Str s)
{
    i32 w = (i32)((f32)(6 + font)*scale + 0.5f);  // whole pixels, as hinted
    return (f32)(w>1 ? w : 1) * (f32)chartcount(s);
}

static b32 fuzzfinite(f32 v)
{
    return v>=-1e7f && v<=1e7f;
}

// A point of an item not clipped to the plot lies inside the chart, but
// for its half of a stroke or a line of text.
static void fuzzinside(ChartScene *s, f32 x, f32 y, f32 slack)
{
    assert(fuzzfinite(x) && fuzzfinite(y));
    assert(x>=-slack && x<=s->w+slack && y>=-slack && y<=s->h+slack);
}

static ChartMeasure fuzzmeasures()
{
    ChartMeasure m = {};
    m.width    = fuzzmeasure;
    m.lineh[0] = 12;
    m.lineh[1] = 14;
    m.lineh[2] = 15;
    m.lineh[3] = 12;
    return m;
}

// A scene drawn: every number finite, each item well formed and, unless
// clipped to the plot, inside the chart but for slack.
static void fuzzitems(ChartScene *s, f32 slack)
{
    assert(s->name.len > 0);
    assert(fuzzutf8(s->name));
    assert(fuzzfinite(s->w) && fuzzfinite(s->h) && s->w>=0 && s->h>=0);
    assert(s->px0<=s->px1 && s->py0<=s->py1);
    fuzzinside(s, s->px0, s->py0, 0);
    fuzzinside(s, s->px1, s->py1, 0);
    for (iz i = 0; i < s->len; i++) {
        ChartItem *it = s->items + i;
        assert(it->kind>=CI_RECT && it->kind<=CI_BAND);
        assert(it->paint.kind>=CP_TEXT && it->paint.kind<=CP_HUE);
        assert(it->paint.opacity>=0 && it->paint.opacity<=1);
        assert(it->paint.t>=0 && it->paint.t<=1 && it->paint.index>=0);
        assert(fuzzfinite(it->r0) && fuzzfinite(it->r1));
        assert(fuzzfinite(it->a0) && fuzzfinite(it->a1));
        assert(it->stroke>=0 && fuzzfinite(it->stroke));
        assert(it->dash>=0 && fuzzfinite(it->dash));
        f32 sl = it->clip ? 1e7f : slack + it->stroke + it->r1;
        fuzzinside(s, it->x0, it->y0, sl);
        switch (it->kind) {
        case CI_RECT:
            if (it->stroke > 0) {
                ChartFrame f = chartframe(it->x0, it->y0, it->x1, it->y1, it->stroke, 2);
                assert(f.n==1 || f.n==4);
                for (i32 k = 0; k < f.n; k++) {
                    assert(f.x0[k]<=f.x1[k] && f.y0[k]<=f.y1[k]);
                }
            }
            // fallthrough
        case CI_SEGMENT:
            fuzzinside(s, it->x1, it->y1, sl);
            break;
        case CI_FILL:
            assert(it->npts>=4 && it->npts%2==0);
            // fallthrough
        case CI_PATH:
        case CI_POLY:
            assert(it->npts>=(it->kind==CI_POLY ? 3 : 2) && it->pts);
            for (i32 k = 0; k < it->npts; k++) {
                fuzzinside(s, it->pts[k].x, it->pts[k].y, sl);
            }
            break;
        case CI_BAND:
            assert(it->npts>=2 && it->pts && it->r1>=0);
            assert(it->last.kind>=CP_TEXT && it->last.kind<=CP_HUE && it->last.index>=0);
            assert(it->last.opacity>=0 && it->last.opacity<=1);
            for (i32 k = 0; k < it->npts; k++) {
                assert(!k || it->pts[k].x>it->pts[k-1].x);
                fuzzinside(s, it->pts[k].x, it->pts[k].y, slack);
                fuzzinside(s, it->pts[k].x, it->pts[k].y + it->r1, slack);
            }
            break;
        case CI_ARC:
            assert(it->r0>=0 && it->r0<=it->r1 && it->a0<=it->a1);
            assert(it->a0>=0 && it->a1<=6.3f);
            break;
        case CI_TEXT:
            assert(fuzzutf8(it->text));
            assert(it->font>=0 && it->font<CHART_FONTS);
            assert(it->scale==0 || (it->scale>0 && it->scale<=20));
            assert(it->align>=CA_LEFT && it->align<=CA_RIGHT);
            assert(it->baseline>=CB_TOP && it->baseline<=CB_BOTTOM);
            if (!it->clip) {
                f32 w = fuzzmeasure(0, it->font, it->scale>0 ? it->scale : 1, it->text);
                f32 x = it->align==CA_LEFT ? it->x0 : it->align==CA_CENTER ? it->x0-w/2 : it->x0-w;
                fuzzinside(s, x, it->y0, slack);
                fuzzinside(s, x+w, it->y0, slack);
            }
            break;
        }
    }
}

// Format v every way a definition asks, into the digest.
static u64 fuzzformat(Arena a, u64 h, ChartDef *d, f64 v)
{
    Str fmts[] = {d->format, d->guide.format};
    for (i32 i = 0; i < countof(fmts); i++) {
        Buf b(&a, 64);
        ChartNumFmt f = chartnumfmt(fmts[i]);
        if (f.ok) {
            chartfmtnum(&b, &f, v);
        }
        if (charttimebad(fmts[i]) < 0) {
            chartfmttime(&b, fmts[i], v);
        }
        h = fuzzmix(h, finish(&b));
    }
    Buf b(&a, 64);
    chartnumlabel(&b, v, 0, 0);
    chartnumlabel(&b, v, v/7, v*3);
    chartfmttime(&b, "%c %j %L %f %Q", chartunit(v, d->timeunit));
    return fuzzmix(h, finish(&b));
}

static u64 fuzztable(u64 h, ChartSpec *s, ChartTable *t)
{
    assert(t->ncols==s->nfields && t->nrows>=0 && t->nrows<=CHART_ROWMAX);
    h = fuzzmixf(h, (f64)t->nrows);
    for (i32 k = 0; k < t->ncols; k++) {
        ChartCol *c = t->cols + k;
        assert(c->found || (!c->num && !c->str));
        assert(!c->found || c->num);
        assert(c->type>=CT_NONE && c->type<=CT_NOMINAL);
        h = fuzzmixf(h, c->type*2 + c->found);
        for (iz r = 0; r < t->nrows; r++) {
            f64 v = chartcellnum(c, r);
            Str x = chartcellstr(c, r);
            assert(v!=v || chartfinite(v));
            h = fuzzmixf(fuzzmix(h, x), v);
        }
    }
    return h;
}

// A scene's hits, which name items, and picks, which name hits.
static void fuzzhits(ChartScene *s, f32 unit)
{
    for (iz i = 0; i < s->nhits; i++) {
        ChartHit *t = s->hits + i;
        assert(t->kind>=CH_BOX && t->kind<=CH_BAND);
        assert(t->item>=-1 && t->item<s->len);
        assert(t->kind!=CH_BAND || (t->item>=0 && s->items[t->item].kind==CI_BAND));
        assert(fuzzfinite(t->x0) && fuzzfinite(t->y0));
        assert(fuzzfinite(t->x1) && fuzzfinite(t->y1));
        assert(t->tip.len > 0);
        assert(fuzzutf8(t->tip));
    }
    for (i32 i = 0; i < 16; i++) {
        f32 x = s->w * (f32)(i%4) / 3;
        f32 y = s->h * (f32)(i/4) / 3;
        iz  k = chartpick(s, x, y, unit);
        assert(k>=-1 && k<s->nhits);
        if (s->nhits) {
            // A point of the hit itself picks one: a box's corner, a line's
            // end, the point, a place in a band, or an arc's middle (a sliver
            // may round to nothing)
            ChartHit *t = s->hits + i%s->nhits;
            f32       x = t->x0;
            f32       y = t->y0;
            if (t->kind == CH_ARC) {
                ChartSinCos sc = chartsincos(((f64)t->a0 + t->a1)/2);
                x = (f32)(t->x0 + sc.sin*((f64)t->r0 + t->r1)/2);
                y = (f32)(t->y0 - sc.cos*((f64)t->r0 + t->r1)/2);
            }
            k = chartpick(s, x, y, unit);
            b32 thin = t->kind==CH_ARC && (t->a1-t->a0<1e-3f || t->r1-t->r0<1e-2f);
            assert((k>=0 && k<s->nhits) || thin);
        }
    }
}

// The scene at a width, or for a window as high as that: its items as
// fuzzitems has them, its hits as fuzzhits does, and a digest of its text.
static u64 fuzzscene(Arena perm, Arena scratch, u64 h, ChartSpec *spec, ChartPrep *p, f32 width,
                     f32 height, f32 unit, b32 *short_)
{
    ChartMeasure m  = fuzzmeasures();
    f32          ch = chartheight(spec, width, unit, &m);
    assert(ch>=0 && fuzzfinite(ch));

    ChartScene s = chartscene(&perm, scratch, p, width, unit, &m, height);
    if (s.why.data) {
        assert(!s.len && !s.nhits);
        *short_ |= s.why == "too much data";
        return fuzzmix(h, s.why);
    }
    fuzzitems(&s, 16*unit);
    fuzzhits(&s, unit);
    Buf b(&perm, 1<<12);
    printscene(&b, &s);
    return fuzzmix(h, finish(&b));
}

// Parse, load, format, prepare and lay out: a digest of all of it, or
// of the reason.
static u64 fuzzchartrun(Arena perm, Arena scratch, Str spec, Str data, u8 pick, b32 *short_)
{
    byte      *save = perm.beg;
    Str        why  = {};
    ChartSpec *s    = chartparse(&perm, scratch, spec, 1, &why);
    if (!s) {
        fuzzwhy(why);
        assert(perm.beg-save <= CHART_WHYMAX);
        *short_ = why == "too much data";
        return hash(why);
    }

    u64 h = 0;
    h = fuzzmix(h, s->title);
    h = fuzzmix(h, s->subtitle);
    h = fuzzmix(h, s->description);
    for (i32 i = 0; i < s->nfields; i++) {
        h = fuzzmix(h, s->fields[i].name);
        h = fuzzmixf(h, s->fields[i].want*4 + s->fields[i].needstr*2 + s->fields[i].derived);
    }
    if (s->url.url.data && (pick&3)!=3) {
        s->url.format = pick & 3;  // CF_CSV, CF_TSV, CF_JSON
    }
    ChartUrl    u    = charturl(s);
    ChartTable *file = 0;
    if (u.url.data) {
        assert(u.format>=CF_CSV && u.format<=CF_JSON);
        byte *mark = perm.beg;
        file = chartload(&perm, scratch, s, data, &why);
        if (!file) {
            fuzzwhy(why);
            assert(perm.beg-mark <= CHART_WHYMAX);
            *short_ = why == "too much data";
            h = fuzzmix(h, why);
        }
    }
    for (i32 i = 0; i < s->nlayers; i++) {
        ChartLayer *l = s->layers + i;
        assert(l->mark.type>=0 && l->mark.type<CM_N);
        ChartTable *t = l->values ? l->values : file;
        if (t) {
            h = fuzztable(h, s, t);
        }
        for (i32 c = 0; c < CC_N; c++) {
            ChartDef *d = l->enc + c;
            assert(d->field>=-1 && d->field<s->nfields);
            h = fuzzmix(h, d->title);
            h = fuzzformat(perm, h, d, d->lit.num);
            h = fuzzformat(perm, h, d, d->lit.time);
            for (iz r = 0; t && d->field>=0 && r<t->nrows && r<64; r++) {
                h = fuzzformat(perm, h, d, chartcellnum(t->cols + d->field, r));
            }
        }
    }
    if (u.url.data && !file) {
        return h;
    }

    byte      *mark = perm.beg;
    ChartPrep *p    = chartprepare(&perm, scratch, s, file, &why);
    if (!p) {
        fuzzwhy(why);
        assert(perm.beg-mark <= CHART_WHYMAX);
        *short_ |= why == "too much data";
        return fuzzmix(h, why);
    }
    assert(p->nmarks>0 && p->nmarks<=CHART_MARKMAX);
    f32 const widths[] = {40, (f32)(20 + 25*(pick>>2)), 1600};
    for (i32 i = 0; i < countof(widths); i++) {
        h = fuzzscene(perm, scratch, h, s, p, widths[i], 0, i ? 1.0f : 1.5f, short_);
    }
    return fuzzscene(perm, scratch, h, s, p, 700, 400, 1, short_);
}

#endif

#if FUZZ_CHART
static void fuzzchart(Arena a, Str src)
{
    Cut c    = cut(src, 0);
    Str spec = c.head;
    Str data = c.tail;
    u8  pick = data.len ? data[0] : 3;
    data = cuthead(data, data.len>0);

    Arena s1 = carve(&a, 1<<24);
    b32   short1 = 0;
    u64   h1 = fuzzchartrun(a, s1, spec, data, pick, &short1);

    // Again, at another offset, then in a scratch the input sizes
    Arena p2 = a;
    alloc<byte>(&p2, 4099);
    Arena s2 = carve(&p2, 1<<24);
    alloc<byte>(&s2, 333);
    b32   short2 = 0;
    u64   h2 = fuzzchartrun(p2, s2, spec, data, pick, &short2);
    assert(h1==h2 && short1==short2);

    Arena s3     = carve(&a, (iz)1 << (8 + src.len%16));
    b32   short3 = 0;
    u64   h3     = fuzzchartrun(a, s3, spec, data, pick, &short3);
    assert(h3==h1 || short3);
}
#endif

#if FUZZ_DIAGRAM
#include "graph.cpp"
#include "sankey.cpp"
#include "diagram.cpp"
#include "test/graphcheck.cpp"
#include "test/sankeycheck.cpp"
#include "test/diagramcheck.cpp"

// The scene at a width, or fit in it by a height, and a digest of its
// text.
static u64 fuzzdiagramscene(Arena perm, Arena scratch, u64 h, Diagram *d, f32 width, f32 height,
                            f32 unit, b32 *short_)
{
    enum { SMALL = 300 };  // items: diagramcheck.cpp compares every two texts
    ChartMeasure m = fuzzmeasures();
    ChartScene   s = diagramscene(&perm, scratch, d, width, unit, &m, height);
    if (s.why.data) {
        assert(!s.len && s.why=="too large to draw");
        *short_ = 1;
        return fuzzmix(h, s.why);
    }
    assert(s.len>0 && s.len<=DG_ITEMMAX && s.w<=width+0.1f);
    assert(s.nhits == (d->sankey ? d->sankey->nnodes + d->sankey->nflows :
                       d->git    ? d->git->ncommits + (d->git->names ? d->git->nbranches : 0) : 0));
    assert(height<=0 || s.h<=height+0.1f);
    fuzzitems(&s, 0.5f*unit);
    fuzzhits(&s, unit);
    if (s.len <= SMALL) {
        Arena t   = perm;
        Str   bad = dgcheck(&t, &s, &m, d->nnodes || d->nmind || d->sankey);
        assert(!bad.len);
        f32 room = height>0 ? 0 : width;
        bad = d->nnodes ? dgcboxes(perm, d, &m, room) :
              d->nmind  ? dgcmindmap(perm, d, &m, room) :
              d->sankey ? dgcsankey(&t, d, &s, &m, unit) :
              d->git    ? dgcgit(&t, d, &s, &m, room, unit) : dgcblocks(perm, d, &m, width);
        assert(!bad.len);
        bad = d->sankey ? dgcflowing(perm, d, &m, width, height) : bad;
        assert(!bad.len);
    }
    Buf b(&perm, 1<<12);
    printscene(&b, &s);
    Str text = finish(&b);
    if (s.any) {
        f32        tall = height>0 ? height + 777 : 0;
        ChartScene more = diagramscene(&perm, scratch, d, width + 777, unit, &m, tall);
        Buf c(&perm, 1<<12);
        printscene(&c, &more);
        assert(more.why.data || finish(&c)==text);
        *short_ |= !!more.why.data;
    }
    return fuzzmix(h, text);
}

static void fuzzsequence(Diagram *d)
{
    assert(d->nparts>0 && d->nparts<=DG_PARTMAX && d->nboxes>=0 && d->nboxes<=DG_PARTMAX);
    assert(d->nevents>=0 && d->nevents<=2*DG_ROWMAX && !d->nnodes && !d->ngroups && !d->nlinks);
    assert(!d->sankey && !d->git);
    for (i32 i = 0; i < d->nboxes; i++) {
        SeqBox *b = d->boxes + i;
        assert(b->first>=0 && b->first<=b->last && b->last<d->nparts);
        assert(!i || b[-1].last<b->first);
    }
    for (i32 i = 0; i < d->nevents; i++) {
        SeqEvent *e = d->events + i;
        assert(e->kind>=SQ_MSG && e->kind<=SQ_OFF);
        assert(e->a>=0 && e->a<d->nparts && e->b>=0 && e->b<d->nparts);
        assert(e->kind!=SQ_NOTE || e->a<=e->b);
        assert(e->kind!=SQ_OPEN || (e->block>=SQB_RECT && e->block<=SQB_BREAK));
        assert((e->kind!=SQ_ELSE && e->kind!=SQ_END) ||
               (e->open>=0 && e->open<i && d->events[e->open].kind==SQ_OPEN));
    }
}

static void fuzzboxes(Arena scratch, Diagram *d)
{
    assert(d->nnodes>0 && d->nnodes<=DG_BOXMAX && d->ngroups>=0 && d->ngroups<=DG_GRPMAX);
    assert(d->nlinks>=0 && d->nlinks<=DG_LINKMAX && !d->nparts && !d->nboxes && !d->nevents);
    assert(d->dir>=GD_TB && d->dir<=GD_RL);
    assert(d->nnotes>=0 && d->nnotes<=DG_BOXMAX);
    b32 *full = alloc<b32>(&scratch, d->ngroups);
    iz   rows = 0;
    for (i32 i = 0; i < d->ngroups; i++) {
        BoxGroup *g = d->groups + i;
        assert(g->parent>=-1 && g->parent<i && g->dir>=GD_SAME && g->dir<=GD_RL && fuzzutf8(g->label));
        if (g->parent >= 0) {
            full[g->parent] = 1;
        }
    }
    for (i32 i = 0; i < d->nnodes; i++) {
        BoxNode *n = d->nodes + i;
        assert(n->group>=-1 && n->group<d->ngroups && n->shape>=BXS_RECT && n->shape<=BXS_STOP);
        assert(fuzzutf8(n->label) && fuzzutf8(n->above));
        assert(n->nrows>=0 && (n->shape==BXS_TABLE || (!n->nrows && !n->above.len)));
        for (i32 k = 0; k < n->nrows; k++) {
            for (i32 c = 0; c < BX_CELLS; c++) {
                assert(fuzzutf8(n->rows[k].cell[c]));
            }
        }
        rows += n->nrows;
        if (n->group >= 0) {
            full[n->group] = 1;
        }
    }
    assert(rows <= DG_ROWSMAX);
    for (i32 i = 0; i < d->nnotes; i++) {
        BoxNote *n = d->notes + i;
        assert(n->on>=-d->ngroups && n->on<d->nnodes && fuzzutf8(n->label));
    }
    for (i32 i = 0; i < d->ngroups; i++) {
        assert(full[i]);  // the layout asks for that
    }
    for (i32 i = 0; i < d->nlinks; i++) {
        BoxLink *l = d->links + i;
        assert(l->from>=-d->ngroups && l->from<d->nnodes && l->to>=-d->ngroups && l->to<d->nnodes);
        assert(l->line>=BXL_SOLID && l->line<=BXL_HIDDEN && l->minlen>=1 && l->minlen<DG_SRCMAX);
        assert(l->head0>=BXH_NONE && l->head0<BXH_KINDS && l->head1>=BXH_NONE && l->head1<BXH_KINDS);
        assert(l->from>=0 || !boxinside(d->nodes, d->groups, l->to, ~l->from));
        assert(l->to>=0 || !boxinside(d->nodes, d->groups, l->from, ~l->to));
        assert(fuzzutf8(l->label) && fuzzutf8(l->text0) && fuzzutf8(l->text1));
    }
}

static void fuzzmind(Diagram *d)
{
    assert(d->nmind>0 && d->nmind<=DG_BOXMAX && !d->nnodes && !d->nparts && !d->spec.len);
    for (i32 i = 0; i < d->nmind; i++) {
        MindNode *n  = d->mind + i;
        MindNode *up = n->parent<0 ? 0 : d->mind + n->parent;
        assert(n->parent>=-1 && n->parent<i && n->shape>=BXS_RECT && n->shape<=BXS_BARE);
        assert(n->depth==(up ? up->depth + 1 : 0) && (!up || up->inner) && fuzzutf8(n->label));
        assert(up && up->depth ? n->branch==up->branch : up ? n->branch>=0 : n->branch==-1);
    }
}

static void fuzzsankey(Diagram *d)
{
    Sankey *s = d->sankey;
    assert(s->nnodes>1 && s->nnodes<=DG_BOXMAX && s->nflows>0 && s->nflows<=DG_LINKMAX);
    assert(!d->nnodes && !d->nparts && !d->nmind && !d->spec.len);
    assert(s->ncols>1 && s->ncols<=s->nnodes && s->color>=SKC_BLEND && s->color<=SKC_ALL);
    for (i32 i = 0; i < s->nnodes; i++) {
        SankeyNode *n = s->nodes + i;
        assert(n->label.len>0 && fuzzutf8(n->label) && fuzzutf8(n->value) && fuzzutf8(n->tip));
        assert(n->col>=0 && n->col<s->ncols && n->in>=0 && n->out>=0 && n->tip.len>0);
        assert(chartfinite(n->in) && chartfinite(n->out));
        for (i32 k = 0; k < i; k++) {
            assert(s->nodes[k].label != n->label);
        }
    }
    f64 most = 0;
    for (i32 i = 0; i < s->nflows; i++) {
        SankeyFlow *f = s->flows + i;
        assert(f->from>=0 && f->from<s->nnodes && f->to>=0 && f->to<s->nnodes);
        assert(s->nodes[f->from].col<s->nodes[f->to].col && f->v>=0 && chartfinite(f->v));
        assert(f->tip.len>0 && fuzzutf8(f->tip));
        most = f->v>most ? f->v : most;
    }
    assert(most > 0);
}

static void fuzzgit(Arena scratch, Diagram *d)
{
    GitGraph *g    = d->git;
    i32       rows = g->ncommits + g->nbranches;
    i32       tags = 0;
    b32      *row  = alloc<b32>(&scratch, rows);  // taken by one
    assert(g->ncommits>0 && g->ncommits<=GG_COMMITMAX && g->nbranches>0 && g->nbranches<=GG_BRANCHMAX);
    assert(!d->nnodes && !d->nparts && !d->nmind && !d->sankey && !d->spec.len);
    assert(g->dir==GD_LR || g->dir==GD_TB || g->dir==GD_BT);
    for (i32 i = 0; i < g->ncommits; i++) {
        GgCommit *c = g->commits + i;
        assert(c->kind>=GGC_COMMIT && c->kind<=GGC_PICK && c->type>=GGL_NORMAL && c->type<=GGL_HIGHLIGHT);
        assert(c->branch>=0 && c->branch<g->nbranches && c->parent>=-1 && c->parent<i);
        assert(c->other>=-1 && c->other<i && (c->other<0)==(c->kind==GGC_COMMIT));
        assert(c->merged>=-1 && c->merged<g->nbranches && c->merged!=c->branch);
        assert((c->merged<0) == (c->kind!=GGC_MERGE));
        assert(c->row>=0 && c->row<rows && !row[c->row] && (!i || c->row>c[-1].row));
        assert(c->tag==tags && c->ntags>=0 && c->tip.len>0 && fuzzutf8(c->tip));
        assert(fuzzutf8(c->id) && fuzzutf8(c->label) && fuzzutf8(c->says));
        row[c->row] = 1;
        tags += c->ntags;
    }
    assert(tags==g->ntags && tags<=GG_TAGMAX);
    for (i32 i = 0; i < g->ntags; i++) {
        assert(g->tags[i].len>0 && fuzzutf8(g->tags[i]));
    }
    for (i32 i = 0; i < g->nbranches; i++) {
        GgBranch *b = g->branches + i;
        assert(b->row>=0 && b->row<rows && !row[b->row] && (!i || b->row>b[-1].row));
        assert(b->end>=b->row && b->end<rows && b->from>=-1 && b->from<i);
        assert(b->base>=-1 && b->base<g->ncommits && (b->base<0 || g->commits[b->base].row<b->row));
        assert((b->first<0)==(b->last<0) && b->first<=b->last && b->last<g->ncommits);
        assert(b->first<0 || (g->commits[b->first].branch==i && g->commits[b->last].branch==i));
        assert(b->merge>=-1 && (b->merge<0 || g->commits[b->merge].merged==i));
        assert(b->color>=0 && b->color<10 && chartfinite(b->order));
        assert(b->name.len>0 && fuzzutf8(b->name) && b->tip.len>0 && fuzzutf8(b->tip));
        row[b->row] = 1;
    }
}

// A diagram that is a chart: its spec is one, all of it, as any other.
static u64 fuzzplot(Arena perm, Arena scratch, Diagram *d, b32 *short_)
{
    assert(!d->nnodes && !d->nmind && !d->nparts && !d->sankey && !d->git && d->spec.len<=CHART_SPECMAX);
    Arena      a   = perm;
    Str        why = {};
    ChartSpec *s   = chartparse(&a, scratch, d->spec, CHL_VEGALITE, &why);
    ChartPrep *p   = s ? chartprepare(&a, scratch, s, 0, &why) : 0;
    assert(p || why=="too much data");
    assert(!s || s->description==d->name);
    return fuzzchartrun(perm, scratch, d->spec, {}, 80, short_);
}

// Parse and lay out: a digest of all of it, or of the reason.
static u64 fuzzdiagramrun(Arena perm, Arena scratch, Str src, b32 *short_)
{
    byte    *save = perm.beg;
    Str      why  = {};
    Diagram *d    = diagramparse(&perm, scratch, src, &why);
    if (!d) {
        fuzzwhy(why);
        assert(perm.beg-save <= CHART_WHYMAX);
        *short_ = why == "too large to draw";
        return hash(why);
    }
    assert(d->name.len>0 && d->name.len<=DG_NAMEMAX+3 && fuzzutf8(d->name) && fuzzutf8(d->title));
    assert(d->textlen >= 0);
    if (d->spec.len) {
        return fuzzplot(perm, scratch, d, short_);
    } else if (d->nnodes) {
        Arena t = perm;
        fuzzboxes(t, d);
    } else if (d->nmind) {
        fuzzmind(d);
    } else if (d->sankey) {
        fuzzsankey(d);
    } else if (d->git) {
        Arena t = perm;
        fuzzgit(t, d);
    } else {
        fuzzsequence(d);
    }
    f32 const widths[] = {50, (f32)(100 + 25*(src.len%64)), 4000};
    u64       h        = 0;
    for (i32 i = 0; i < countof(widths); i++) {
        h = fuzzdiagramscene(perm, scratch, h, d, widths[i], 0, i ? 1.0f : 1.5f, short_);
    }
    return fuzzdiagramscene(perm, scratch, h, d, 300, 200, 1, short_);
}

static void fuzzdiagram(Arena a, Str src)
{
    Arena s1     = carve(&a, 1<<24);
    b32   short1 = 0;
    u64   h1     = fuzzdiagramrun(a, s1, src, &short1);

    // Again, at another offset, then in a scratch the input sizes
    Arena p2 = a;
    alloc<byte>(&p2, 4099);
    Arena s2 = carve(&p2, 1<<24);
    alloc<byte>(&s2, 333);
    b32   short2 = 0;
    u64   h2     = fuzzdiagramrun(p2, s2, src, &short2);
    assert(h1==h2 && short1==short2);

    Arena s3     = carve(&a, (iz)1 << (8 + src.len%16));
    b32   short3 = 0;
    u64   h3     = fuzzdiagramrun(a, s3, src, &short3);
    assert(h3==h1 || short3);
}
#endif

#if FUZZ_MATH
#include "chart.cpp"  // chartrgb, for \color
#include "math.cpp"

static u64 fuzzmathmix(u64 h, f32 v)
{
    assert(v==v && v-v==0);
    return (h ^ hash({(u8 *)&v, sizeof(v)})) * 1111111111111111111u;
}

static f32 fuzzadvance(void *ctx, i32 cp, i32)
{
    return *(f32 *)ctx * (f32)(1 + cp%3);
}

static u64 fuzzmathrun(Arena perm, Str tex, b32 display)
{
    MathTree t = mathparse(&perm, tex, display);
    if (t.why.len) {
        assert(t.why.len <= MATH_WHYMAX);
        for (iz i = 0; i < t.why.len;) {
            i32 c = utf8strict(t.why, &i);
            assert(c>=0x20 && c!=0x7f);
        }
        return hash(t.why);
    }
    u64 h = 0;
    for (i32 m = 0; m < 2; m++) {
        f32         adv   = m ? 1.5f : 0;
        MathMeasure mm    = {fuzzadvance, &adv};
        Arena       a     = perm;
        Arena       sc    = carve(&a, MATH_LAYOUTROOM);
        MathScene   s     = mathlayout(&a, t, &mm, sc);
        if (s.why.len) {
            assert(s.why.len <= MATH_WHYMAX);
            h = (h ^ hash(s.why)) * 3;
            continue;
        }
        assert(s.len>=0 && s.len<=MATH_ITEMMAX);
        assert(s.w>=0 && s.h+s.d>=0);
        h = fuzzmathmix(h, s.w);
        h = fuzzmathmix(h, s.h);
        h = fuzzmathmix(h, s.d);
        h = fuzzmathmix(h, s.tagw + s.tagh + s.tagd);
        for (iz i = 0; i < s.len; i++) {
            MathItem *it = s.items + i;
            assert(it->kind>=MI_GLYPH && it->kind<=MI_LINE);
            assert(it->size > 0);
            assert(it->kind==MI_TEXT || (it->font>=0 && it->font<MF_N) ||
                   it->kind==MI_RULE || it->kind==MI_LINE);
            h = fuzzmathmix(h, it->x);
            h = fuzzmathmix(h, it->y);
            h = fuzzmathmix(h, it->w + it->h + it->size + it->f);
        }
        iz end = s.tagend>s.tagbeg ? s.tagbeg : s.len;
        assert(s.nsegs>=1 && (display ? s.nsegs==1 : 1));
        iz last = 0;
        for (iz i = 0; i < s.nsegs; i++) {
            MathSeg *g = s.segs + i;
            assert(g->beg==last && g->end>=g->beg && g->end<=end);
            last = g->end;
            h = fuzzmathmix(h, g->x + g->w + g->gap);
        }
        assert(last == end);
    }
    return h;
}

static void fuzzmath(Arena a, Str src)
{
    b32 display = src.len && src[0]&1;
    Str tex     = cuthead(src, src.len>0);
    u64 h1      = fuzzmathrun(a, tex, display);
    Arena p2 = a;
    alloc<byte>(&p2, 4099);
    u64 h2 = fuzzmathrun(p2, tex, display);
    assert(h1 == h2);
}
#endif

#if FUZZ_PDFIMG
// Pixels converted, checked opaque and of the size asked for, else the
// arena as it was.
static void fuzzpixels(Arena *a, PdfSamples *s, i32 tw, i32 th, i64 *work)
{
    byte *beg = a->beg;
    Image p   = pdfpixels(a, s, tw, th, work);
    assert(!p.err.data == !!p.rgba);
    if (!p.rgba) {
        assert(a->beg == beg);
        return;
    }
    assert(p.width==tw && p.height==th && a->beg-beg==(iz)tw*th*4);
    for (iz i = 0; i < (iz)tw*th; i++) {
        assert(p.rgba[4*i+3] == 255);
    }
}

static void fuzzshown(Arena a, byte *beg, PdfShown r)
{
    assert(!r.data.data == !!r.err.data);
    assert(r.data.data || a.beg==beg);
    if (r.data.data) {
        ImageKind k = imagekind(a, r.data);
        assert(k.mime == r.mime && k.w==r.w && k.h==r.h);
    }
}

static void fuzzpdfimg(Arena a, Str src)
{
    if (src.len < 16) {
        return;
    }
    u8 *p    = src.data;
    Str body = cuthead(src, 16);

    // CCITT
    CcittParams cp = {};
    cp.k        = (p[0]&3) - 1;
    cp.align    = p[0]>>2 & 1;
    cp.blackis1 = p[0]>>3 & 1;
    cp.columns  = (p[1] | p[2]<<8) & 0x3fff;
    cp.rows     = p[3]&1 ? 0 : p[3]>>1;
    {
        Arena t    = a;
        byte *beg  = t.beg;
        i64   work = (i64)1<<24;
        Ccitt c    = pdfccitt(&t, body, cp, 1<<22, &work);
        if (!c.bits.data) {
            assert(c.err.data && t.beg==beg);
        } else {
            iz stride = ((iz)c.cols + 7)/8;
            assert(c.rows>=1 && c.good>=0 && c.good<=c.rows);
            assert(c.bits.len==c.rows*stride && t.beg-beg==c.bits.len);
            assert(!cp.rows || c.rows==cp.rows);

            iz   n    = body.len * p[4] / 256;
            u8  *cpy  = allocbytes(&t, n);  // so that nothing reads past it
            copybytes(cpy, body.data, n);
            i64  w2   = (i64)1<<24;
            Arena u   = t;
            Ccitt d   = pdfccitt(&u, {cpy, n}, cp, 1<<22, &w2);
            if (d.bits.data) {
                iz good = d.good<c.good ? d.good : c.good;
                assert(d.cols == c.cols);
                assert(!__builtin_memcmp(d.bits.data, c.bits.data, (uz)(good*stride)));
            }

            PdfSamples s = {};
            s.data = c.bits;
            s.w    = c.cols;
            s.h    = c.rows;
            s.bpc  = 1;
            if (p[5] & 1) {
                s.ndecode   = 2;
                s.decode[0] = 1;
            }
            i32 tw = 1 + (i32)((p[6] | p[7]<<8) % s.w);
            i32 th = 1 + (i32)((p[8] | p[9]<<8) % s.h);
            fuzzpixels(&t, &s, tw, th, &work);
        }
    }

    // Samples of every kind
    static i32 const depths[] = {1, 2, 4, 8, 16};
    static f32 const odd[]    = {0, 1, -1, 0.5f, 1e30f, -1e30f, 1.0f/0.0f, 0.0f/0.0f};
    PdfSamples s = {};
    PdfSamples m = {};
    s.data    = body;
    s.w       = 1 + (p[9] | (p[10]&7)<<8);
    s.h       = 1 + p[11];
    s.bpc     = depths[p[12]%5];
    s.cs      = p[12]/5 % 7;  // one past the last
    s.ncomp   = 1 + p[13]%5;
    s.base    = (p[13]>>3) % 5;
    s.hival   = p[14] - 8;
    s.palette = body;
    s.mask    = p[15]>>2 & 1;
    s.fill[0] = p[14];
    switch (p[15] & 3) {
    case 1:
        s.ndecode = 2*PDFIMG_COMPS;
        for (i32 i = 0; i < s.ndecode; i++) {
            s.decode[i] = (f32)(~i & 1);
        }
        break;
    case 2:
    case 3:
        s.ndecode = 2*PDFIMG_COMPS;
        for (i32 i = 0; i < s.ndecode; i++) {
            s.decode[i] = odd[(p[i%16] >> (i%3)) & 7];
        }
        break;
    }
    if (p[15]>>3 & 1) {
        s.nkey = 2*PDFIMG_COMPS;
        for (i32 i = 0; i < s.nkey; i++) {
            s.key[i] = p[i%16] * (i&1 ? 300 : 1);
        }
    }
    if (p[15]>>4 & 1) {
        m.data  = cuthead(body, body.len/2);
        m.w     = 1 + p[1]%40;
        m.h     = 1 + p[2]%40;
        m.bpc   = depths[p[3]%5];
        m.cs    = p[15]>>5 & 1 ? PDFCS_TINT : PDFCS_GRAY;
        m.ncomp = 1;
        s.smask = &m;
    }
    i32 tw = 1 + p[3] % s.w;
    i32 th = 1 + p[4] % s.h;
    i64 work = (i64)1<<24;
    fuzzpixels(&a, &s, tw, th, &work);

    // Tight scratch reaches every out-of-memory branch, pngfit's too
    iz    cap = p[15]>>7 ? (32<<10) + ((p[7] | p[8]<<8) & 0x3ff)*1024 + p[1] : 32<<20;
    Arena t   = a;
    Arena mem = carve(&t, cap);
    byte *beg = t.beg;
    work = (i64)1<<24;
    PdfShown r = pdfshowsamples(&t, mem, &s, 1 + p[5]%600, 1 + p[6]*256, 1<<20, &work);
    fuzzshown(t, beg, r);

    pdfjpeg(body);
    if (imagesniff(body) == IMAGE_JPEG) {
        t   = a;
        mem = carve(&t, cap);
        beg = t.beg;
        r   = pdfshowjpeg(&t, mem, &s, 1 + p[5]%600, 1 + p[6]*256, 1<<20);
        fuzzshown(t, beg, r);
    }
}
#endif

#if FUZZ_HTTPREQ
static b32 sameask(HttpAsk a, HttpAsk b)
{
    Str x[] = {a.method, a.target, a.host, a.origin, a.proto, a.key};
    Str y[] = {b.method, b.target, b.host, b.origin, b.proto, b.key};
    for (iz i = 0; i < countof(x); i++) {
        if (x[i]!=y[i] || !x[i].data!=!y[i].data) {
            return 0;
        }
    }
    return a.state==b.state && a.status==b.status && a.length==b.length &&
           a.expect==b.expect && a.head==b.head;
}

// How many headers of a name there are for a reader that takes a bare
// LF for a line's end, and blanks around a name: the last one's value to
// *v.
static i32 loosecount(Str head, Str name, Str *v)
{
    i32 n = 0;
    for (Cut line = cut(head, '\n'); line.ok; line = cut(line.tail, '\n')) {
        Cut kv = cut(line.head, ':');
        if (kv.ok && equalfold(trim(kv.head), name)) {
            *v = trim(kv.tail);
            n++;
        }
    }
    return n;
}

static void fuzzaddress(HttpAsk *r, Url *url)
{
    HostPort h    = hostport(r->host);
    b32      here = hostlocal(h.host);
    i32      no   = httpnotours(r, url);
    assert(!no || no==421 || no==403);
    if (no) {
        return;
    }
    assert(h.host.len && (here || equalfold(h.host, url->host)));
    if (r->origin.data) {
        Url o = parseurl(r->origin);
        assert(o.ok && (equalfold(o.host, url->host) || (here && equalfold(o.host, h.host))));
        assert(hostlocal(o.host) || (o.scheme==url->scheme && o.port==url->port));
    }
}

static void fuzzdo(Arena a, Str body)
{
    PhoneDo d = phonedo(&a, body, "Pixel", 7);
    assert(!d.line.data == !!d.err.len);
    if (d.err.len) {
        return;
    }
    assert(endswith(d.line, "\n") && find(d.line, "\n")==d.line.len-1);
    JsonDoc j = jsonparse(&a, d.line);
    assert(j.ok && j.root->type==JSON_OBJECT);
    Str  verb  = jsonstr(jsonget(j.root, "cmd"));
    b32  known = 0;
    for (iz i = 0; i < countof(phoneverbs); i++) {
        known |= verb == cmdnames[phoneverbs[i].cmd];
    }
    assert(known && validsid(jsonstr(jsonget(j.root, "sid"))));
    assert(jsonstr(jsonget(j.root, "phone"))=="Pixel" && jsonint(jsonget(j.root, "id"), 0)==7);
    assert(verb!="share" || jsonint(jsonget(j.root, "on"), 1)==0);
    Str once = jsonstr(jsonget(j.root, "once"));
    assert(once.len<=64 && !!once.len==(verb=="prompt" || verb=="steer"));
    static Str const may[] = {
        "cmd", "id", "sid", "phone", "text", "once", "item", "job", "call", "req",
        "decision", "note", "answers", "on",
    };
    for (Json *k = j.root->child; k; k = k->next) {
        b32 ok = 0;
        for (iz i = 0; i < countof(may); i++) {
            ok |= k->key == may[i];
        }
        assert(ok);
    }

    // It says what the phone said
    Json *was = phonebody(&a, body);
    static Str const strs[] = {"sid", "text", "once", "req", "decision", "note", "call"};
    for (iz i = 0; i < countof(strs); i++) {
        Json *is = jsonget(j.root, strs[i]);
        assert(is->type==JSON_MISSING || jsonstr(is)==jsonstr(jsonget(was, strs[i])));
    }
    static Str const ints[] = {"item", "job"};
    for (iz i = 0; i < countof(ints); i++) {
        Json *is = jsonget(j.root, ints[i]);
        assert(is->type==JSON_MISSING || jsonint(is, -1)==jsonint(jsonget(was, ints[i]), 0));
    }
    Json *answers = jsonget(j.root, "answers");
    assert(answers->type==JSON_MISSING || answers->len==jsonget(was, "answers")->len);
}

static void fuzzhttpreq(Arena a, Str in)
{
    Cut c    = cut(in, 0);
    Str addr = c.ok ? c.head : Str("https://mac.ts.net");
    Str req  = c.ok ? c.tail : in;
    Url url  = phoneurl(addr);
    if (url.ok) {
        addr = endswith(addr, "/") ? cuttail(addr, 1) : addr;
        Str auth = cuthead(addr, find(addr, "://")+3);
        assert(hostnamed(auth, &url) && originours(addr, auth, &url));
        assert(equalfold(url.host, "evil.example") || !hostnamed("evil.example", &url));
        assert(!originours("https://evil.example", auth, &url) ||
               equalfold(url.host, "evil.example"));
    } else {
        url = phoneurl("https://mac.ts.net");
    }

    HttpAsk r = httpreq(req);
    for (iz i = 0; i <= 64; i++) {
        iz      n = i<16 ? r.head-8+i : req.len*(i-16)/48;
        HttpAsk p = httpreq(takehead(req, n<0 ? 0 : n<req.len ? n : req.len));
        assert(p.state==HTTPREQ_MORE || sameask(p, r));
    }
    Str body = req;
    if (r.state == HTTPREQ_OK) {
        Str head = takehead(req, r.head);
        body = cuthead(req, r.head);
        assert(r.head<=HTTPREQ_HEAD && find(head, "\r\n\r\n")==r.head-4);
        assert(startswith(req, r.method) && r.method.len>0 && r.method.len<=16);
        assert(r.target.len<=HTTPREQ_TARGET && startswith(r.target, "/"));
        assert(r.length>=-1 && r.length<1000000000000000);
        for (iz i = 0; i < r.target.len; i++) {
            assert(r.target[i]>' ' && r.target[i]<0x7f);
        }
        struct {
            Str name;
            Str v;
        } once[] = {
            {"Host", r.host}, {"Origin", r.origin}, {"X-Prospero-Key", r.key},
        };
        for (iz i = 0; i < countof(once); i++) {
            Str v = {};
            i32 n = loosecount(head, once[i].name, &v);
            assert(n==!!once[i].v.data && v==once[i].v);
            for (iz k = 0; k < v.len; k++) {
                assert((v[k]>=' ' && v[k]!=0x7f) || v[k]=='\t');
            }
        }
        Str v = {};
        i32 n = loosecount(head, "Content-Length", &v);
        assert(n==(r.length>=0) && (!n || parseint(v).val==r.length));
        assert(!loosecount(head, "Transfer-Encoding", &v));
        fuzzaddress(&r, &url);
    } else if (r.state == HTTPREQ_BAD) {
        assert(httpreason(r.status) != "Error");
    } else {
        assert(req.len < HTTPREQ_HEAD);
    }

    fuzzdo(a, body);
    Str sid = "20261227-222558-5e86";
    i64 seq = lineseq(body, sid);
    if (seq >= 0) {
        EvRec rec = evparse(&a, body);
        i32   n   = 0;
        for (Json *k = rec.root->child; k; k = k->next) {
            n += k->key=="sid" || k->key=="seq";
        }
        assert(!rec.ok || n>2 || (rec.sid==sid && rec.seq==seq));
    }
}
#endif

#if FUZZ_LINEINFO
// What the lookups say of an offset, against a search of every function
// and row.
static void fuzzlineat(LineInfo *li, iz off)
{
    iz f = -1;
    for (iz i = 0; i < li->funcs.len; i++) {
        f = li->funcs[i].beg<=off && off<li->funcs[i].end ? i : f;
    }
    LineRow *want = 0;
    for (iz i = 0; f>=0 && i<li->rows.len && li->rows[i].at<=off; i++) {
        LineRow *r = &li->rows[i];
        want = r->at>=li->funcs[f].beg && !(r->flags & LINE_END) ? r : 0;
    }
    assert(linefunc(li, off) == f);
    assert(linerowat(li, off) == want);
}

static void fuzzlinecheck(LineInfo *li, LineInput *in)
{
    assert(!li->err.len == !!li->rows.len);
    assert(!li->err.len || !li->files.len);
    for (iz i = 0; i < li->files.len; i++) {
        Str path = li->files[i].path;
        assert(path.len>0 && path.len<=LINE_PATHMAX+8);
        assert(!li->files[i].own || lineown(path));
        assert(i>=1000 || linesource(li, path)==i);
    }
    for (iz i = 0; i < li->rows.len; i++) {
        LineRow *r = &li->rows[i];
        assert(r->at>=in->code && r->at<=in->code+in->codelen);
        assert(!i || r[-1].at<=r->at);
        assert(r->line>=0 && r->file>=-1 && r->file<li->files.len);
        assert(!(r->flags & LINE_END) || r->flags==LINE_END);
    }
    if (li->rows.len && !li->map) {
        assert(li->rows[li->rows.len-1].flags == LINE_END);
    }
    for (i32 i = 0; i < 16; i++) {
        fuzzlineat(li, in->code + in->codelen*i/15);
        if (li->rows.len) {
            fuzzlineat(li, li->rows[(li->rows.len-1)*i/15].at);
        }
        if (li->funcs.len) {
            iz  f  = (li->funcs.len-1)*i/15;
            iz  at = lineprologue(li, f);
            b32 is = at == -1;
            for (iz k = is ? 0 : linefirst(li, at);
                    !is && k<li->rows.len && li->rows[k].at==at; k++) {
                is = !(li->rows[k].flags & LINE_END);
            }
            assert(is && (at==-1 || (at>=li->funcs[f].beg && at<li->funcs[f].end)));
        }
    }
}

// Read twice, the same each time, then in memory too small or not.
static void fuzzlines(Arena a, LineInput *in, u64 seed)
{
    LineSize need  = linesize(in->line.len, in->map.len);
    Arena    roomy = carve(&a, need.scratch);
    Arena    tight = carve(&a, (iz)(seed % (1<<18)));
    LineInfo r[3]  = {};
    for (i32 i = 0; i < countof(r); i++) {
        Arena p   = carve(&a, i<2 ? need.perm : (iz)(seed>>32 & 0xffff));
        byte *was = p.beg;
        r[i] = lineinfo(&p, i<2 ? roomy : tight, in);
        assert(!r[i].err.len || p.beg==was);
        fuzzlinecheck(&r[i], in);
        if (i==2 && endswith(r[i].err, " is too large")) {
            break;
        }
        assert(r[i].err==r[0].err && r[i].rows.len==r[0].rows.len);
        assert(r[i].files.len==r[0].files.len && r[i].map==r[0].map);
        iz size = r[0].rows.len*(iz)sizeof(LineRow);
        assert(!size || !memcmp(r[i].rows.data, r[0].rows.data, (uz)size));
        for (iz k = 0; k < r[0].files.len; k++) {
            assert(r[i].files[k].path == r[0].files[k].path);
        }
    }
}

// A frame made up: any word, most of them small enough for addresses.
struct FuzzFrame {
    u64 seed;
    iz  mem;
};

static DwWord fuzzword(void *ctx, i32 kind, u64 i)
{
    FuzzFrame *f = (FuzzFrame *)ctx;
    u64        h = (f->seed ^ (i*4 + (u64)kind)) * 0x9e3779b97f4a7c15;
    DwWord     r = {};
    r.ok   = (h>>60) != 0;
    r.size = h>>59&1 ? 8 : 4;
    r.u    = h>>56&7 ? (h>>16) % (u64)(f->mem+1) : h;
    r.u    = r.size==4 ? (u32)r.u : r.u;
    return r;
}

static Str fuzznamed(void *, u64 i)
{
    return i&1 ? Str("f") : Str{};
}

static void fuzzrows(Slice<DwRow> rows)
{
    for (iz i = 0; i < rows.len; i++) {
        DwRow *r = &rows[i];
        assert(r->depth>=0 && r->depth<=DW_DEEP && (!i || r->depth<=r[-1].depth+1));
        assert(!i || r->depth<=r[-1].depth || r[-1].open);
        assert(!r->value.len || !r->why.len);
        assert(!r->open || r->kids);
        assert(r->name.len<=DW_VALUE && r->value.len<=4*DW_VALUE);
    }
    assert(rows.len <= DW_ROWS+DW_DEEP);
}

// The variables of a call at some places, opened two levels deep. Each
// value is the same by its path, as long as there is work left for it,
// but for members', two of which may have one name here.
static void fuzzvars(Arena a, DwInfo *d, LineInfo *li, LineInput *in, Str mem, u64 seed)
{
    FuzzFrame f    = {seed, mem.len};
    Arena     rows = carve(&a, 1<<20);
    Arena     tmp  = carve(&a, 2<<20);
    for (i32 i = 0; i < 4; i++) {
        iz     n   = (iz)(seed>>(8*i) & 0xffff);
        DwSpan *s  = d->spans.len ? &d->spans[n % d->spans.len] : 0;
        iz     at  = s && i%2 ? s->at : li->rows[n % li->rows.len].at;
        Arena  perm = rows;
        Arena  x    = tmp;
        DwView v    = {};
        v.d     = d;
        v.mem   = mem;
        v.read  = fuzzword;
        v.namer = fuzznamed;
        v.ctx   = &f;
        v.pc    = (u64)(at - in->code);
        v.call  = dwcallat(d, at);
        v.early = seed>>(40+i) & 1;
        dwview(&v, &x);
        d->work = DW_LOOK/8;
        Slice<DwRow>  all  = dwlistvars(&v, &perm, x, {});
        Slice<DwOpen> open = {};
        fuzzrows(all);
        b32 spent = 0;  // the rows' own work, so that some may not tell
        for (i32 level = 0; level < 2; level++) {
            for (iz k = 0; k<all.len && open.len<8; k++) {
                if (all[k].kids && !all[k].open) {
                    DwOpen o = {};
                    o.path = all[k].path;
                    o.most = (i32)(seed>>(k%60) & 7);
                    open = push(&perm, open, o);
                }
            }
            d->work = DW_LOOK/8;
            all = dwlistvars(&v, &perm, x, open);
            spent = d->work <= 0;
            fuzzrows(all);
        }
        // A global's path, where it has one, is to it
        Arena part = perm;
        d->work = DW_LOOK/8;
        Slice<DwRow> globals = dwlistglobals(&v, &part, x, open);
        fuzzrows(globals);
        for (iz k = 0; k<globals.len && k<16; k++) {
            if (!globals[k].depth && globals[k].path.len && d->work>0) {
                Slice<DwRow> is = dwlistpath(&v, &part, x, globals[k].path, {});
                fuzzrows(is);
                assert(d->work<=0 || !is.len || is[0].more || is[0].value==globals[k].value);
            }
        }
        d->work = DW_LOOK/8;
        for (iz k = 0; k<all.len && k<24; k++) {
            if (all[k].more || !all[k].path.len || all[k].path.len>1000 || d->work<=0) {
                continue;
            }
            Arena t   = x;
            DwObj o   = dwfind(&v, &t, all[k].path);
            Str   why = dwunread(&v, &o);
            Arena out = perm;  // apart from t, which dwvalue has a copy of
            Buf   b(&out, 256);
            if (!why.len) {
                dwvalue(&v, t, &b, &o);
            }
            b32 same = why==all[k].why && finish(&b)==all[k].value;
            assert(same || spent || d->work<=0 || find(all[k].path, ".")>=0 || find(all[k].path, "->")>=0);
            static Str tails[] = {"->x", "[3]", ".a.b", "[-1]", "[99999999999999999999]", "#2"};
            Str path = concat(&t, all[k].path, tails[(seed+(u64)k) % countof(tails)]);
            fuzzrows(dwlistpath(&v, &perm, t, path, open));
        }
    }
}

// The locals of some functions of a module that Swashm takes, by its
// name section, and names as MoonBit makes them.
static void fuzzlocals(Arena a, swashm_Module *m, Str wasm, u64 seed)
{
    for (Str rest = wasm; rest.len;) {  // names wherever they are
        iz  at = find(rest, "_M0");
        Str s  = at<0 ? Str{} : cuthead(rest, at);
        rest = cuthead(s, s.len<3 ? s.len : 3);
        Arena t  = a;
        Str   is = mbtname(&t, takehead(s, s.len<300 ? s.len : 300));
        assert(!s.len || is.len);
        assert(is.len <= 4*300+64);
    }
    Arena          mem   = carve(&a, 1<<20);
    swashm_Arena   sa    = {(char *)mem.beg, (char *)mem.end};
    swashm_Config  sc    = {};
    swashm_Store  *store = swashm_newstore(&sa, &sc);
    LineCode       code  = linewalk(wasm);
    for (i32 i = 0; i<3 && store && code.count; i++) {
        Arena            t = a;
        iz               n = (iz)(seed>>(16*i) & 0xffff) % (code.count+8);
        swashm_DebugFunc f = swashm_debugfunc(m, (i32)n);
        if (f.funcidx<0 || f.nlocals>5000) {
            continue;
        }
        Arena    rows = carve(&t, 1<<20);
        WasmView v    = {};
        v.store  = store;
        v.module = m;
        v.wasm   = wasm;
        v.func   = f.funcidx;
        v.pc     = (i64)f.body + (i64)(seed>>20 & 63);
        v.nvals  = (iz)f.nlocals;
        v.vals   = alloc<swashm_Val>(&t, v.nvals);
        for (iz k = 0; k < v.nvals; k++) {
            static swashm_Type types[] = {SWASHM_I32, SWASHM_I64, SWASHM_F32, SWASHM_F64};
            i32 which = (i32)(seed>>(k%60) & 7);
            v.vals[k].type = which<4 ? types[which] : (swashm_Type)SWASHM_ANYREF;
            v.vals[k].as.i64 = which<4 ? (i64)seed : 0;
        }
        wasmview(&v, &t, carve(&t, 16<<20));
        Slice<DwRow> all = wasmlistvars(&v, &rows, t, {});
        fuzzrows(all);
        fuzzrows(wasmlistglobals(&v, &rows, t, {}));
        for (iz k = 0; k<all.len && k<16; k++) {
            if (all[k].path.len) {
                fuzzrows(wasmlistpath(&v, &rows, t, all[k].path, {}));
            }
        }
    }
}

// The debugger's places in a module that Swashm takes: sites of its
// functions, in order, on lines of its own files, as are those that
// breakpoints go to.
static void fuzzplaces(Arena a, Str wasm, LineInput *in, u64 seed)
{
    Arena perm = carve(&a, wasm.len*SWASHM_LOAD_PERM_PER_BYTE_DEBUG + SWASHM_LOAD_PERM_FIXED);
    Arena work = carve(&a, wasm.len*SWASHM_LOAD_SCRATCH_PER_BYTE_DEBUG +
                           SWASHM_LOAD_SCRATCH_FIXED + (1<<18));
    swashm_Arena      pa = {(char *)perm.beg, (char *)perm.end};
    swashm_Arena      wa = {(char *)work.beg, (char *)work.end};
    swashm_LoadConfig lc = {0, SWASHM_LOAD_DEBUG};
    swashm_Module    *m  = swashm_load(&pa, wa, {wasm.data, wasm.len}, &lc).module;
    LineInfo          li = {};
    if (m) {
        Arena t = carve(&a, linesize(in->line.len, in->map.len).scratch);
        li = lineinfo(&a, t, in);
    }
    DwInfo d = {};
    if (li.rows.len) {
        DwSize need = dwsize(in);
        Arena  p    = carve(&a, need.perm);
        d = dwindex(&p, carve(&a, need.scratch), in, &li);
    }
    if (m) {
        assert(dbgbytes(m) == wasm);
        fuzzlocals(a, m, wasm, seed);
    }
    if (!li.rows.len) {
        return;
    }
    fuzzvars(a, &d, &li, in, wasm, seed);

    iz      most = dbgmost(&li, &d, wasm);
    DbgSize size = dbgsize(most, &li, &d);
    Arena   p    = carve(&a, size.perm);
    Arena   s    = carve(&a, size.scratch);
    Slice<DbgPlace> all    = dbgplaces(&p, s, &li, &d, m, most);
    Slice<DbgScope> scopes = dbgscopes(&p, s, &li, &d, all);
    for (iz i = 0; i < all.len; i++) {
        DbgPlace *e    = &all[i];
        b32       same = i && e[-1].at==e->at;
        assert(!i || same || e[-1].at<e->at);
        assert(!same || (dwinlined(&d, e->call) && e[-1].call!=e->call &&
                         dwwithin(&d, e->call, e[-1].call)));
        assert(e->call>=-1 && e->call<d.calls.len && e->scope>=0 && e->scope<scopes.len);
        assert((iz)swashm_debugsite(m, e->at)==e->at && linefunc(&li, e->at)>=0);
        assert(e->line>0 && e->file>=0 && li.files[e->file].own);
        assert((same || dbgplaceat(all, e->at)==e) && dbgmine(&li, &d, all, e->at));
    }
    static Str texts[] = {"", "} else {", "for (;;) {", "int f(void)", "x = y;"};
    for (i32 i = 0; i < 16; i++) {
        LineRow *r  = &li.rows[(li.rows.len-1)*i/15];
        i32      at = r->line + (i32)(seed>>(2*i) & 3) - 1;
        i32      to = dbgsettle(scopes, all, r->file, at, texts[i % countof(texts)]);
        b32      is = !to;
        for (iz k = 0; k<all.len && !is; k++) {
            is = all[k].file==r->file && all[k].line==to && all[k].flags&PLACE_BREAK;
        }
        assert(is && (!to || to>=at));
        LineRow *w = dbgwhere(&li, r->at);
        assert(!w || (w->line && w->at<=r->at));
    }
}

// A module; or a source map, which begins with a '{'; or else a module's
// sections apart, after seven lengths of two bytes each: of its code,
// which is only made up, then .debug_line, _info, _abbrev, _line_str,
// _str and _str_offsets.
static void fuzzlineinfo(Arena a, Str in)
{
    LineInput li   = {};
    u64       seed = hash(in);
    li.mapdir = seed&1 ? Str("/maps") : Str("maps");
    if (startswith(in, Str{(u8 *)"\0asm", 4})) {
        LineCode code = linewalk(in);
        assert(code.off>=0 && code.len>=0 && code.off+code.len<=in.len);
        assert(code.count>=0 && code.count<=code.len && code.largest<=code.len);
        li.code    = code.off;
        li.codelen = code.len;
        li.funcs   = linefuncs(&a, in, code);
        for (DwCur c = {in, 8}; !c.bad && c.at<in.len;) {
            u64 id   = dwint(&c, 1);
            Str body = dwbytes(&c, dwuleb(&c));
            if (!id) {
                DwCur s    = {body};
                Str   name = dwbytes(&s, dwuleb(&s));
                linesection(&li, name, cuthead(body, s.at));
            }
        }
        Arena t    = a;
        Str   data = linemapdata(&t, li.url);
        Str   name = linemapname(li.url);
        assert(!data.len || !name.len);
        assert(find(name, "/")<0 && find(name, "\\")<0 && name!="..");
        li.map = data;
        fuzzlines(t, &li, seed);
        fuzzplaces(t, in, &li, seed);
        return;
    }

    li.code    = 1000;
    li.codelen = 4000;
    if (startswith(in, "{")) {
        li.map = in;
    } else if (in.len >= 14) {
        Str *to[] = {&li.line, &li.info, &li.abbrev, &li.linestr, &li.str, &li.stroff};
        li.codelen = in[0] | in[1]<<8;
        Str rest   = cuthead(in, 14);
        for (iz i = 0; i < countof(to); i++) {
            iz n = in[2*i+2] | in[2*i+3]<<8;
            n = n<rest.len ? n : rest.len;
            *to[i] = takehead(rest, n);
            rest   = cuthead(rest, n);
        }
    }
    li.funcs.cap  = li.codelen/16;
    li.funcs.data = alloc<LineFunc>(&a, li.funcs.cap);
    for (iz at = 1; li.funcs.len<li.funcs.cap && at+3<=li.codelen;) {
        iz       len = 3 + (iz)(seed>>(li.funcs.len%50) & 255);
        LineFunc f   = {};
        f.beg = (u32)(li.code + at);
        f.end = (u32)(li.code + (at+len<li.codelen ? at+len : li.codelen));
        li.funcs.data[li.funcs.len++] = f;
        at += len;
    }
    fuzzlines(a, &li, seed);
}
#endif

__AFL_FUZZ_INIT();

int main()
{
    __AFL_INIT();
    iz    cap = (iz)1<<26;
    byte *mem = (byte *)malloc((uz)cap);
    u8   *buf = __AFL_FUZZ_TESTCASE_BUF;
    #if PROSPERO_ARENACHECK
    arenablank(mem, mem+cap);  // poisoned until allocated, and checked
    #endif
    while (__AFL_LOOP(10000)) {
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"  // inside AFL's macro
        iz len = __AFL_FUZZ_TESTCASE_LEN;
        #pragma GCC diagnostic pop
        if (len > 1<<16) {
            continue;  // bounds memory use
        }
        // An exact-size copy, so ASan sees overreads
        u8 *src = (u8 *)malloc((uz)len + !len);
        memcpy(src, buf, (uz)len);
        Arena a = {mem, mem+cap};
        #if FUZZ_EVENTS
        fuzzevents(a, {src, len});
        #elif FUZZ_PROVIDER
        fuzzprovider(a, {src, len});
        #elif FUZZ_FRAMES
        fuzzframes(a, {src, len});
        #elif FUZZ_IMAGE
        fuzzimage(a, {src, len});
        #elif FUZZ_WEB
        fuzzweb(a, {src, len});
        #elif FUZZ_PDF
        fuzzpdf(a, {src, len});
        #elif FUZZ_PDFENC
        fuzzpdfenc(a, {src, len});
        #elif FUZZ_PDFIMG
        fuzzpdfimg(a, {src, len});
        #elif FUZZ_TERMSECRET
        fuzztermsecret(a, {src, len});
        #elif FUZZ_CHART
        fuzzchart(a, {src, len});
        #elif FUZZ_DIAGRAM
        fuzzdiagram(a, {src, len});
        #elif FUZZ_MATH
        fuzzmath(a, {src, len});
        #elif FUZZ_LINEINFO
        fuzzlineinfo(a, {src, len});
        #elif FUZZ_HTTPREQ
        fuzzhttpreq(a, {src, len});
        #else
        fuzzjson(a, {src, len});
        #endif
        free(src);
    }
    return 0;
}
