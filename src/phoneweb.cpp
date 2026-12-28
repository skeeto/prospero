// The phones' page, as their server hands it out (phoneserve.cpp)
//
// The page is built apart from the program, by Emscripten, into a zip
// (cmake/PhonePage.cmake), and a build that has the zip carries it
// inside (PROSPERO_PHONE_ZIP). Without it there is no page, and the
// window offers no sharing.
//
// Its files go out as the zip has them, deflated, in gzip's frame, which
// every browser takes. A browser asks anew for each of them every time,
// but by what it has already (ETag), so an update of the program is seen
// at once and nothing is loaded twice.
//
// This is free and unencumbered software released into the public domain.

#ifdef PROSPERO_PHONE_ZIP
#  ifdef __clang__
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wc23-extensions"
#  endif
static u8 const phonezipbytes[] = {
    #embed PROSPERO_PHONE_ZIP
};
#  ifdef __clang__
#    pragma clang diagnostic pop
#  endif
static Str phonezip()
{
    return Str((u8 *)phonezipbytes, countof(phonezipbytes));
}
#else
static Str phonezip()
{
    return {};
}
#endif

// What the page may load, and who may load it: its own files and nothing
// else, in no other's frame, and by no other's page. A text that got into
// the page as code would not run.
static Str const pageheads =
    "\r\nContent-Security-Policy: default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; "
    "style-src 'self'; img-src 'self' blob:; connect-src 'self'; worker-src 'self'; "
    "manifest-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"
    "\r\nCross-Origin-Opener-Policy: same-origin"
    "\r\nCross-Origin-Resource-Policy: same-origin";

// Before Prospero had the port, another program may have, and have left
// a service worker in the phone's browser, which answers for this address
// from then on. A browser asks for the worker's script now and then, past
// the worker itself, and says that it does. This one takes the place of
// whatever was there, removes itself, and loads the page again.
static Str const pageworker =
    "self.addEventListener('install', () => self.skipWaiting());\n"
    "self.addEventListener('activate', e => e.waitUntil((async () => {\n"
    "  await self.registration.unregister();\n"
    "  for (const c of await self.clients.matchAll({type: 'window'})) {\n"
    "    c.navigate(c.url);\n"
    "  }\n"
    "})()));\n";

// A file of the page.
struct PageFile {
    Str  type;       // null: there is no such file
    Str  data;       // as the zip has it
    b32  deflated;
    i64  size;       // whole,
    u32  crc;        // and its CRC-32, by which it is known
    i64  length;     // as it goes out
    u8   tag[20];    // its ETag
};

static u8 const gziphead[] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 2, 255};
enum : iz { GZIP_TAIL = 8 };

// The file that a request's target names: one in the zip's page/, by its
// name alone, or its index.html. A query changes nothing.
static PageFile pagefile(Str zip, Str target)
{
    static struct { Str end; Str type; } const types[] = {
        {".html",        "text/html; charset=utf-8"},
        {".css",         "text/css; charset=utf-8"},
        {".js",          "text/javascript; charset=utf-8"},
        {".wasm",        "application/wasm"},
        {".png",         "image/png"},
        {".webmanifest", "application/manifest+json"},
    };
    PageFile r    = {};
    Str      name = cut(target, '?').head;
    name = name=="/" ? Str("/index.html") : name;
    Str type = {};
    for (iz i = 0; i < countof(types); i++) {
        type = endswith(name, types[i].end) ? types[i].type : type;
    }
    u8  path[64] = {'p', 'a', 'g', 'e'};
    b32 ok = type.len && name.len<=countof(path)-4 && name[0]=='/';
    for (iz i = 1; ok && i < name.len; i++) {
        ok = alnum(name[i]) || name[i]=='.' || name[i]=='-';
    }
    if (!ok) {
        return r;
    }
    copybytes(path+4, name.data, name.len);
    ZipMember m = zipfind(zip, {path, 4+name.len});
    if (!m.ok) {
        return r;
    }
    r.type     = type;
    r.data     = m.data;
    r.deflated = m.method == 8;
    r.size     = m.size;
    r.crc      = m.crc;
    r.length   = m.data.len + (r.deflated ? countof(gziphead)+GZIP_TAIL : 0);
    static char const hex[] = "0123456789abcdef";
    r.tag[0] = '"';
    for (iz i = 0; i < 8; i++) {
        r.tag[1+i]  = (u8)hex[m.crc>>(28 - 4*i) & 15];
        r.tag[10+i] = (u8)hex[(u32)m.size>>(28 - 4*i) & 15];
    }
    r.tag[9]  = '-';
    r.tag[18] = '"';
    return r;
}

// The page's version (tools/phonezip.py), which the page itself has too,
// or null if the zip has none.
static Str pageversion(Str zip)
{
    ZipMember m  = zipfind(zip, "version");
    b32       ok = m.ok && !m.method && m.data.len<=32;
    for (iz i = 0; ok && i < m.data.len; i++) {
        ok = alnum(m.data[i]);
    }
    return ok ? m.data : Str{};
}

static Str pagetag(PageFile *f)
{
    return {f->tag, 19};
}

// The head of the reply that hands a file out, and gzip's beginning, or
// all of the reply if the browser has the file already, as match has it
// (If-None-Match). Returns 1 if the file's data follows.
static b32 pagehead(Buf *b, Arena scratch, PageFile *f, Str match)
{
    b32 same = match.len && find(match, pagetag(f))>=0;
    Buf m(&scratch, 1024);
    print(&m, "\r\nETag: ");
    print(&m, pagetag(f));
    print(&m, f->deflated && !same ? Str("\r\nContent-Encoding: gzip") : Str{});
    print(&m, pageheads);
    httpreplyhead(b, same ? 304 : 200, f->type, same ? -1 : f->length, "no-cache", finish(&m));
    if (!same && f->deflated) {
        print(b, {(u8 *)gziphead, countof(gziphead)});
    }
    return !same;
}

// And what ends it, after the data.
static Str pagetail(PageFile *f, u8 *tail)
{
    u32 size = (u32)f->size;
    for (i32 i = 0; i < 4; i++) {
        tail[i]   = (u8)(f->crc >> 8*i);
        tail[4+i] = (u8)(size >> 8*i);
    }
    return {tail, f->deflated ? (iz)GZIP_TAIL : 0};
}
