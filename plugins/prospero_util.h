// prospero_util.h: a small standard library for Prospero plugins in C
//
// What a plugin builds on, in the examples' style: short integer types,
// an arena that owns all memory, counted strings, output to a buffer
// that grows in it, and the imports of prospero.h that copy a result out whole or not at
// all, wrapped to take Str and return a Str allocated in an arena.
// Everything is static inline, so a plugin gets what it uses, with no
// warnings about the rest. Include it in place of prospero.h:
//
//     #include "prospero_util.h"
//
// Memory. newarena() hands out the instance's memory past its data and
// stack, from the start, and grows that memory as it's used, up to
// [plugin] memory: an allocation past it traps, which fails the call.
// Size things by what they hold, allocated as they're needed, not by a
// guessed maximum: only a limit that means something, such as one of
// Prospero's or a policy, needs a constant. What lasts goes in perm,
// made at init, and each call's scratch starts past it:
//
//     static Arena perm;  // settings, for the life of the instance
//     static Str   hint;
//
//     int prospero_init(int len)
//     {
//         (void)len;  // read in place (INPUT)
//         perm = newarena();
//         hint = jsontext(&perm, INPUT, S("/config/hint"));
//         return 0;
//     }
//
//     int prospero_tool(int len)
//     {
//         (void)len;
//         Arena scratch = perm;  // freed when the call returns
//         ...
//     }
//
// A function that makes a result takes Arena *perm, and one that needs
// only temporaries takes Arena scratch by value: they're gone when it
// returns. In a loop, Arena tmp = scratch frees each round's. While a
// copy of an arena is in use, allocate nothing in the arena itself:
// they share memory. alloc zeroes, and allocbytes doesn't, for a buffer
// about to be filled: zeroing costs fuel by its length.
//
// State that a call adds to for later calls, such as a table of the
// sessions an observer has seen, is allocated in scratch, then kept:
// perm.beg = scratch.beg makes everything allocated in scratch so far
// last, the call's temporaries before it too, so a call that keeps
// something allocates little before it. What's kept is never freed:
// a thing let go of is unlinked, and its memory stays used.
//
// Strings. Str is a pointer and a length, passed by value, never null-
// terminated. A null data means absent, as for a JSON Pointer with
// nothing there, unlike an empty but present string. S("...") makes one
// of a literal, and STR("...") the same in a static table's initializer.
//
// This is free and unencumbered software released into the public domain.
#ifndef PROSPERO_UTIL_H
#define PROSPERO_UTIL_H
#include "prospero.h"

typedef signed char         i8;
typedef unsigned char       u8;
typedef short               i16;
typedef unsigned short      u16;
typedef int                 b32;
typedef int                 i32;
typedef unsigned            u32;
typedef long long           i64;
typedef unsigned long long  u64;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define countof(a)      (iz)(sizeof(a) / sizeof(*(a)))
#define affirm(c)       while (!(c)) __builtin_unreachable()
#define new(a, n, t)    (t *)alloc(a, n, sizeof(t), _Alignof(t))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}
#define STR(s)          {(u8 *)s, sizeof(s)-1}

// The handler's input as a JSON doc, read in place where Prospero holds
// it, with no copy: prospero.h's PROSPERO_INPUT, as a Str.
#define INPUT           (Str){0, -1}


// Memory

typedef struct {
    byte *beg;
    byte *end;
} Arena;

// Grow the memory to hold every byte below end, or trap.
static inline void growto_(byte *end)
{
    uz have = __builtin_wasm_memory_size(0) << 16;
    if ((uz)end > have) {
        uz pages = ((uz)end - have + 0xffff) >> 16;
        if (__builtin_wasm_memory_grow(0, pages) == (uz)-1) {
            __builtin_trap();  // out of memory: the call fails
        }
    }
}

// The memory past the module's data and stack, from its start: 1 GiB at
// most, if [plugin] memory allows it. Each call to it starts over.
static inline Arena newarena(void)
{
    extern byte __heap_base[];
    Arena a = {};
    a.beg = __heap_base;
    a.end = __heap_base + (1<<30);
    return a;
}

// Room for count bytes, not zeroed: each use fills its own.
static inline u8 *allocbytes(Arena *a, iz count)
{
    if (count<0 || count>a->end-a->beg) {
        __builtin_trap();  // out of memory: the call fails
    }
    u8 *r = (u8 *)a->beg;
    a->beg += count;
    growto_(a->beg);
    return r;
}

// Use new(a, n, T), which zeroes them, for n objects of type T.
static inline void *alloc(Arena *a, iz count, iz size, iz align)
{
    iz pad = -(uz)a->beg & (align - 1);
    if (count >= (a->end - a->beg - pad)/size) {
        __builtin_trap();  // out of memory: the call fails
    }
    byte *r = a->beg + pad;
    a->beg += pad + count*size;
    growto_(a->beg);
    return __builtin_memset(r, 0, (uz)(count*size));
}


// Strings

typedef struct {
    u8 *data;
    iz  len;
} Str;

static inline b32 equals(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {  // no memcmp without a libc
        if (a.data[i] != b.data[i]) {
            return 0;
        }
    }
    return 1;
}

// s past its first n bytes, all of them if it has fewer.
static inline Str cuthead(Str s, iz n)
{
    n = n<s.len ? n : s.len;
    if (n <= 0) return s;  // null+0 is UB in C
    s.data += n;
    s.len  -= n;
    return s;
}

// s's first n bytes, all of it if it has fewer.
static inline Str takehead(Str s, iz n)
{
    s.len = n<s.len ? n : s.len;
    return s;
}

static inline b32 startswith(Str s, Str prefix)
{
    return s.len>=prefix.len && equals(takehead(s, prefix.len), prefix);
}

static inline b32 endswith(Str s, Str suffix)
{
    return s.len>=suffix.len && equals(cuthead(s, s.len-suffix.len), suffix);
}

static inline b32 contains(Str s, Str sub)
{
    for (; s.len >= sub.len; s = cuthead(s, 1)) {
        if (startswith(s, sub)) {
            return 1;
        }
    }
    return 0;
}

static inline u8 lower(u8 c)
{
    return c>='A' && c<='Z' ? (u8)(c + ('a' - 'A')) : c;
}

static inline b32 whitespace(u8 c)
{
    return c==' ' || c=='\t' || c=='\r' || c=='\n';
}

static inline Str trimleft(Str s)
{
    iz i = 0;
    for (; i<s.len && whitespace(s.data[i]); i++) {}
    return cuthead(s, i);
}

static inline Str trimright(Str s)
{
    for (; s.len && whitespace(s.data[s.len-1]); s.len--) {}
    return s;
}

static inline Str trim(Str s)
{
    return trimleft(trimright(s));
}

// For a hash trie: for (u64 h = hash64(key); *m; h <<= 2) {...
// m = &(*m)->child[h>>62]; }, a new node made where it ends.
static inline u64 hash64(Str s)
{
    u64 h = 0x100;
    for (iz i = 0; i < s.len; i++) {
        h ^= s.data[i];
        h *= 1111111111111111111u;
    }
    return h;
}

// s cut to at most max bytes, at a UTF-8 boundary.
static inline Str cututf8(Str s, iz max)
{
    if (s.len > max) {
        s.len = max;
        for (; s.len && (s.data[s.len]&0xc0)==0x80; s.len--) {}
    }
    return s;
}

typedef struct {
    Str head;
    Str tail;
    b32 ok;
} Cut;

// s split at its first c: head before it, tail after; ok if it has one.
static inline Cut cut(Str s, u8 c)
{
    iz i = 0;
    for (; i<s.len && s.data[i]!=c; i++) {}
    Cut r  = {};
    r.ok   = i < s.len;
    r.head = takehead(s, i);
    r.tail = cuthead(s, i+r.ok);
    return r;
}

// A decimal integer, from 0 to 18 digits, or dflt if s isn't one, as
// for JSON text that is absent or some other value.
static inline i64 parseint(Str s, i64 dflt)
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

static inline Str clone(Arena *a, Str s)
{
    Str r = s;
    r.data = allocbytes(a, s.len);
    if (r.len) __builtin_memcpy(r.data, s.data, (uz)r.len);
    return r;
}

// head then tail, extending head in place when it ends at the front of
// the arena, as the last thing allocated there.
static inline Str concat(Arena *a, Str head, Str tail)
{
    if (!head.data || (byte *)(head.data+head.len) != a->beg) {
        head = clone(a, head);
    }
    head.len += clone(a, tail).len;
    return head;
}


// Output: to a buffer that grows in its arena as it's written, in
// place while it's the last thing allocated there, else by moving to
// twice its size. So don't print to it while anything allocated in a
// copy of its arena (Arena tmp = ...) is in use: growing in place would
// write over that. Allocate such things in its arena itself.

typedef struct {
    Arena *a;
    u8    *data;
    iz     len;
    iz     cap;
} Out;

static inline Out newout(Arena *a)
{
    Out o = {};
    o.a = a;
    return o;
}

// Room for need more bytes.
static inline void outgrow_(Out *o, iz need)
{
    Arena *a = o->a;
    if (o->data && (byte *)(o->data+o->cap)==a->beg) {
        iz extend = o->cap>need ? o->cap : need;
        allocbytes(a, extend);  // in place
        o->cap += extend;
    } else {
        iz cap  = o->cap>need ? 2*o->cap : o->cap+need;
        cap     = cap<64 ? 64 : cap;
        u8 *data = allocbytes(a, cap);
        if (o->len) __builtin_memcpy(data, o->data, (uz)o->len);
        o->data = data;
        o->cap  = cap;
    }
}

static inline Str outstr(Out *o)
{
    Str r = {o->data, o->len};
    return r;
}

static inline void print(Out *o, Str s)
{
    if (s.len > o->cap-o->len) {
        outgrow_(o, s.len);
    }
    if (s.len) __builtin_memcpy(o->data+o->len, s.data, (uz)s.len);
    o->len += s.len;
}

static inline void printu8(Out *o, u8 c)
{
    Str s = {&c, 1};
    print(o, s);
}

static inline void printi64(Out *o, i64 x)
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
static inline void printjson(Out *o, Str s)
{
    static u8 hex[] = "0123456789abcdef";
    printu8(o, '"');
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (c=='"' || c=='\\') {
            printu8(o, '\\');
            printu8(o, c);
        } else if (c < 0x20) {
            print(o, S("\\u00"));
            printu8(o, hex[c>>4]);
            printu8(o, hex[c&15]);
        } else {
            printu8(o, c);
        }
    }
    printu8(o, '"');
}


// Prospero: the imports, taking Str and returning Str

// The string at JSON Pointer ptr in doc (or INPUT), decoded: null if
// nothing is there or it isn't a string.
static inline Str jsontext(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                 (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_text(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, r.data, len);
    return r;
}

// The JSON text of the value at JSON Pointer ptr in doc (or INPUT), of
// any type ("12", "true", "{...}", "\"...\""): null if nothing is there.
static inline Str jsonraw(Arena *a, Str doc, Str ptr)
{
    Str r   = {};
    i32 len = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                                (i32)ptr.len, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                               (i32)ptr.len, r.data, len);
    return r;
}

// The integer at JSON Pointer ptr in doc (or INPUT), as parseint has
// it, else dflt.
static inline i64 jsonint(Arena scratch, Str doc, Str ptr, i64 dflt)
{
    return parseint(jsonraw(&scratch, doc, ptr), dflt);
}

// Local time's offset from UTC, in seconds, from the input of a tool's
// call or a service's, below 0 west of Greenwich: 0 if it doesn't say.
static inline i64 utcoffset(Arena scratch)
{
    Str s   = jsonraw(&scratch, INPUT, S("/utc_offset"));
    b32 neg = startswith(s, S("-"));
    i64 r   = parseint(cuthead(s, neg), 0);
    return neg ? -r : r;
}

// The boolean at JSON Pointer ptr in doc (or INPUT), else dflt.
static inline b32 jsonbool(Arena scratch, Str doc, Str ptr, b32 dflt)
{
    Str s = jsonraw(&scratch, doc, ptr);
    return equals(s, S("true")) ? 1 : equals(s, S("false")) ? 0 : dflt;
}

// The JSON Pointer to element i of the array at ptr: "/items" and 3
// make "/items/3", and "" and 3 make "/3".
static inline Str jsonelem(Arena *a, Str ptr, i64 i)
{
    Out o = newout(a);
    print(&o, ptr);
    printu8(&o, '/');
    printi64(&o, i);
    return outstr(&o);
}

// Whether the secret setting name is set, from init's input.
static inline b32 hassecret(Arena scratch, Str name)
{
    for (i64 i = 0;; i++) {
        Arena tmp    = scratch;
        Str   secret = jsontext(&tmp, INPUT, jsonelem(&tmp, S("/secrets"), i));
        if (!secret.data) {
            return 0;
        } else if (equals(secret, name)) {
            return 1;
        }
    }
}

// Set the call's reply to s, and return ret, the handler's result:
// return reply(S("no such tool"), 1).
static inline i32 reply(Str s, i32 ret)
{
    prospero_reply(s.data, (i32)s.len);
    return ret;
}

// Set the reply's body, as reply sets the reply.
static inline i32 replybody(Str s, i32 ret)
{
    prospero_reply_body(s.data, (i32)s.len);
    return ret;
}

static inline void logstr(i32 level, Str s)
{
    prospero_log(level, s.data, (i32)s.len);
}

// The response head of HTTP handle h, as JSON ({"status": 200,
// "headers": {...}}): null if there is none.
static inline Str httphead(Arena *a, i32 h)
{
    Str r   = {};
    i32 len = prospero_http_head(h, 0, 0);
    if (len < 0) {
        return r;
    }
    r.data = allocbytes(a, len);
    r.len  = prospero_http_head(h, r.data, len);
    return r;
}

// The response body of HTTP handle h, read whole: null if reading it
// failed, as past the 16 MiB Prospero holds for it.
static inline Str httpread(Arena *a, i32 h)
{
    Str r = {};
    r.data = allocbytes(a, 0);
    for (;;) {
        iz  want = r.len<(1<<16) ? 1<<16 : r.len;  // doubling the whole
        u8 *dst  = allocbytes(a, want);  // just past what's read so far
        i32 n    = prospero_http_read(h, dst, (i32)want);
        a->beg   = (byte *)dst + (n>0 ? n : 0);  // the rest given back
        if (n < 0) {
            Str none = {};
            return none;
        } else if (!n) {
            break;
        }
        r.len += n;
    }
    return r;
}

// What a file holds, or no text and why it couldn't be read, below 0:
// PROSPERO_ENOTFOUND if there is none.
typedef struct {
    Str text;
    i32 err;
} File;

// The file at path, read whole.
static inline File fsread(Arena *a, Str path)
{
    File r = {};
    r.text.data = allocbytes(a, 0);
    for (;;) {
        iz  len  = r.text.len;
        iz  want = len<(1<<12) ? 1<<12 : len<(1<<24) ? len : 1<<24;
        u8 *dst  = allocbytes(a, want);  // just past what's read so far
        i32 n    = prospero_fs_read((char *)path.data, (i32)path.len, len, dst, (i32)want);
        a->beg   = (byte *)dst + (n>0 ? n : 0);  // the rest given back
        if (n < 0) {
            File none = {};
            none.err = n;
            return none;
        }
        r.text.len += n;
        if (n < want) {
            return r;
        }
    }
}

#endif
