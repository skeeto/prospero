// audit: log every tool call, and every question about one, to a file
//
// An observer: each record the manifest names goes as one JSON line to
// audit.jsonl in the plugin's own directory. Appending waits on the file
// system, which Prospero does on its own time while this call waits.
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o audit.wasm audit.c
//
// This is free and unencumbered software released into the public domain.
#include "../prospero.h"

typedef unsigned char       u8;
typedef int                 i32;
typedef char                byte;
typedef __PTRDIFF_TYPE__    iz;
typedef __SIZE_TYPE__       uz;

#define new(a, n, t)    (t *)alloc(a, n, sizeof(t), _Alignof(t))
#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("audit.json");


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

static Str clone(Arena *a, Str s)
{
    Str r = s;
    r.data = new(a, s.len, u8);
    if (r.len) __builtin_memcpy(r.data, s.data, (uz)r.len);
    return r;
}

// Extends head in place when it sits at the front of the arena.
static Str concat(Arena *a, Str head, Str tail)
{
    if (!head.data || (byte *)(head.data+head.len) != a->beg) {
        head = clone(a, head);
    }
    head.len += clone(a, tail).len;
    return head;
}


// Prospero

static Str input(Arena *a, i32 len)
{
    Str r = {};
    r.data = new(a, len, u8);
    r.len  = prospero_input(r.data, len);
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

static void logstr(i32 level, Str s)
{
    prospero_log(level, s.data, (i32)s.len);
}


// Audit

static byte heap[1<<22];  // each call's scratch, from empty

int prospero_on_record(int len)
{
    Arena scratch = {heap, heap+sizeof(heap)};
    Str   in      = input(&scratch, len);

    Str dropped = jsonraw(&scratch, in, S("/dropped"));
    if (dropped.len && !(dropped.len==1 && dropped.data[0]=='0')) {
        Str msg = concat(&scratch, S("records dropped: "), dropped);
        logstr(PROSPERO_WARN, msg);
    }

    Str line = jsonraw(&scratch, in, S("/record"));
    if (!line.data) {
        return 0;
    }
    line = concat(&scratch, line, S("\n"));  // in place: line is last
    i32 err = prospero_fs_write(prospero_lit("audit.jsonl"), line.data,
                                (i32)line.len, PROSPERO_APPEND);
    if (err) {
        logstr(PROSPERO_ERROR, S("could not append to audit.jsonl"));
    }
    return 0;
}
