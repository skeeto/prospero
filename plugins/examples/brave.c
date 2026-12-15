// brave: a web_search kind for Brave's Search API, as a codec
//
// Prospero makes the request this encodes, puts the API key in for
// {{key}} on the way out, and hands the response back to decode, so the
// plugin needs no network access and never sees the key. Settings:
//
//     [web]
//     search = brave
//     key    = env:BRAVE_API_KEY
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o brave.wasm brave.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef long long           i64;
typedef int                 b32;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define new(a, n, t)    (t *)alloc(a, n, sizeof(t), _Alignof(t))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("brave.json");

enum {
    BRAVE_MAX = 20,       // the API's limit on results
    REPLY_MAX = 64 << 10, // a reply's bytes
    TEXT_MAX  = 1000,     // a hit's url, title or excerpt, past which it's cut
};


// Memory and strings

typedef struct {
    byte *beg;
    byte *end;
} Arena;

static void *alloc(Arena *a, iz count, iz size, iz align)
{
    iz pad = -(uz)a->beg & (align - 1);
    if (count >= (a->end - a->beg - pad)/size) {
        __builtin_trap();  // out of memory: the call fails
    }
    byte *r = a->beg + pad;
    a->beg += pad + count*size;
    return __builtin_memset(r, 0, (uz)(count*size));
}

typedef struct {
    u8 *data;
    iz  len;
} Str;

static Str trimslash(Str s)
{
    for (; s.len>1 && s.data[s.len-1]=='/'; s.len--) {}
    return s;
}

// Text without its HTML tags, as Brave marks matches with <strong>.
static Str striptags(Arena *a, Str s)
{
    Str r = {};
    r.data = new(a, s.len, u8);
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i] == '<') {
            for (; i<s.len && s.data[i]!='>'; i++) {}
        } else {
            r.data[r.len++] = s.data[i];
        }
    }
    return r;
}

// A decimal integer, or dflt if s is not one.
static i64 parseint(Str s, i64 dflt)
{
    i64 r = 0;
    if (!s.len || s.len>18) {
        return dflt;
    }
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]<'0' || s.data[i]>'9') {
            return dflt;
        }
        r = r*10 + (s.data[i] - '0');
    }
    return r;
}


// Output

typedef struct {
    u8 *buf;
    iz  len;
    iz  cap;
    b32 err;  // ran out of room
} Out;

static Out newout(Arena *a, iz cap)
{
    Out o = {};
    o.buf = new(a, cap, u8);
    o.cap = cap;
    return o;
}

static Str outstr(Out *o)
{
    Str r = {o->buf, o->len};
    return r;
}

static void print(Out *o, Str s)
{
    if (o->err || s.len>o->cap-o->len) {
        o->err = 1;
        return;
    }
    if (s.len) __builtin_memcpy(o->buf+o->len, s.data, (uz)s.len);
    o->len += s.len;
}

static void printbyte(Out *o, u8 c)
{
    Str s = {&c, 1};
    print(o, s);
}

static void printi64(Out *o, i64 x)
{
    u8  tmp[24];
    u8 *end = tmp + sizeof(tmp);
    u8 *beg = end;
    i64 t   = x<0 ? x : -x;  // negative, to reach the minimum
    do {
        *--beg = (u8)('0' - t%10);
    } while (t /= 10);
    if (x < 0) {
        *--beg = '-';
    }
    Str s = {beg, end-beg};
    print(o, s);
}

// s as a JSON string, quoted and escaped.
static void printjson(Out *o, Str s)
{
    static u8 hex[] = "0123456789abcdef";
    printbyte(o, '"');
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (c=='"' || c=='\\') {
            printbyte(o, '\\');
            printbyte(o, c);
        } else if (c < 0x20) {
            print(o, S("\\u00"));
            printbyte(o, hex[c>>4]);
            printbyte(o, hex[c&15]);
        } else {
            printbyte(o, c);
        }
    }
    printbyte(o, '"');
}

// s percent-encoded for a URL's query.
static void printquery(Out *o, Str s)
{
    static u8 hex[] = "0123456789ABCDEF";
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
            c=='-' || c=='.' || c=='_' || c=='~') {
            printbyte(o, c);
        } else {
            printbyte(o, '%');
            printbyte(o, hex[c>>4]);
            printbyte(o, hex[c&15]);
        }
    }
}


// Prospero

static Str input(Arena *a, i32 len)
{
    Str r = {};
    r.data = new(a, len, u8);
    r.len  = prospero_input(r.data, len);
    return r;
}

static Str body(Arena *a)
{
    Str r   = {};
    i32 len = prospero_body(0, 0);
    r.data = new(a, len, u8);
    r.len  = prospero_body(r.data, len);
    return r;
}

// The string at JSON Pointer ptr in doc, null if there is none.
static Str jsontext(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                 (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = new(a, len, u8);
    r.len  = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, r.data, len);
    return r;
}

// The JSON text of the value at JSON Pointer ptr in doc, null if none.
static Str jsonraw(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = new(a, len, u8);
    r.len  = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                               (i32)ptr.len, r.data, len);
    return r;
}

static i32 fail(Str why)
{
    prospero_reply(why.data, (i32)why.len);
    return -1;
}


// Codec

static byte heap[1<<22];  // each call's scratch, from empty

static Arena newscratch(void)
{
    Arena a = {heap, heap+sizeof(heap)};
    return a;
}

int prospero_search_encode(int len)
{
    Arena scratch = newscratch();
    Str   in      = input(&scratch, len);
    Str   url     = trimslash(jsontext(&scratch, in, S("/url")));
    Str   query   = jsontext(&scratch, in, S("/query"));
    i64   max     = parseint(jsonraw(&scratch, in, S("/max")), BRAVE_MAX);
    max = max<1 ? 1 : max>BRAVE_MAX ? BRAVE_MAX : max;
    if (!query.len) {
        return fail(S("the query is empty"));
    }

    Out u = newout(&scratch, 1<<14);
    print(&u, url);
    print(&u, S("/res/v1/web/search?q="));
    printquery(&u, query);
    print(&u, S("&count="));
    printi64(&u, max);

    Out r = newout(&scratch, 1<<15);
    print(&r, S("{\"method\": \"GET\", \"url\": "));
    printjson(&r, outstr(&u));
    print(&r, S(", \"headers\": {\"accept\": \"application/json\", "
                "\"x-subscription-token\": \"{{key}}\"}}"));
    if (u.err || r.err) {
        return fail(S("the query is too long"));
    }
    prospero_reply(r.buf, (i32)r.len);
    return 0;
}

// "/web/results/I", a JSON Pointer to a result.
static Str resultptr(Arena *a, i32 i)
{
    Out o = newout(a, 32);
    print(&o, S("/web/results/"));
    printi64(&o, i);
    return outstr(&o);
}

// s cut to at most max bytes, at a UTF-8 boundary.
static Str cututf8(Str s, iz max)
{
    if (s.len > max) {
        s.len = max;
        for (; s.len && (s.data[s.len]&0xc0)==0x80; s.len--) {}
    }
    return s;
}

// Each result is taken from the response once, and its fields from that
// alone, since a lookup costs fuel by the size of the document it looks
// in; and texts are cut before their tags are stripped. Up to max hits
// are kept, as many as fit in a reply, which is 64 KiB at most.
int prospero_search_decode(int len)
{
    Arena scratch = newscratch();
    Str   in      = input(&scratch, len);  // the status Prospero checked, and max
    i64   max     = parseint(jsonraw(&scratch, in, S("/max")), BRAVE_MAX);
    max = max<1 ? 1 : max>BRAVE_MAX ? BRAVE_MAX : max;
    Str doc = body(&scratch);
    Out r   = newout(&scratch, REPLY_MAX);

    print(&r, S("{\"hits\": ["));
    i32 n = 0;
    for (i32 i = 0; i<BRAVE_MAX && n<max; i++) {
        Arena tmp = scratch;  // after r: freed each round
        Str   res = jsonraw(&tmp, doc, resultptr(&tmp, i));
        Str   url = jsontext(&tmp, res, S("/url"));
        if (!res.data) {
            break;
        } else if (!url.data) {
            continue;
        }
        Str title   = jsontext(&tmp, res, S("/title"));
        Str excerpt = jsontext(&tmp, res, S("/description"));
        Str date    = jsontext(&tmp, res, S("/page_age"));
        if (!date.data) {
            date = jsontext(&tmp, res, S("/age"));
        }

        Out h = newout(&tmp, 1<<13);
        print(&h, n ? S(", {\"url\": ") : S("{\"url\": "));
        printjson(&h, cututf8(url, TEXT_MAX));
        if (title.len) {
            print(&h, S(", \"title\": "));
            printjson(&h, cututf8(striptags(&tmp, cututf8(title, 2*TEXT_MAX)), TEXT_MAX));
        }
        if (date.len) {
            print(&h, S(", \"date\": "));
            printjson(&h, cututf8(date, 64));
        }
        if (excerpt.len) {
            print(&h, S(", \"excerpt\": "));
            printjson(&h, cututf8(striptags(&tmp, cututf8(excerpt, 2*TEXT_MAX)), TEXT_MAX));
        }
        printbyte(&h, '}');
        if (h.err || h.len>r.cap-r.len-2) {
            break;  // no room for it and the end
        }
        print(&r, outstr(&h));
        n++;
    }
    print(&r, S("]}"));
    prospero_reply(r.buf, (i32)r.len);
    return 0;
}
