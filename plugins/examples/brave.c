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
#include "../prospero_util.h"

prospero_manifest("brave.json");

enum {
    BRAVE_MAX = 20,       // the API's limit on results
    REPLY_MAX = 64 << 10, // a reply's bytes
    TEXT_MAX  = 1000,     // a hit's url, title or excerpt, past which it's cut
};


// Strings

static Str trimslash(Str s)
{
    for (; s.len>1 && s.data[s.len-1]=='/'; s.len--) {}
    return s;
}

// Text without its HTML tags, as Brave marks matches with <strong>.
static Str striptags(Arena *a, Str s)
{
    Str r = {};
    r.data = allocbytes(a, s.len);
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i] == '<') {
            for (; i<s.len && s.data[i]!='>'; i++) {}
        } else {
            r.data[r.len++] = s.data[i];
        }
    }
    return r;
}

// s percent-encoded for a URL's query.
static void printquery(Out *o, Str s)
{
    static u8 hex[] = "0123456789ABCDEF";
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
            c=='-' || c=='.' || c=='_' || c=='~') {
            printu8(o, c);
        } else {
            printu8(o, '%');
            printu8(o, hex[c>>4]);
            printu8(o, hex[c&15]);
        }
    }
}

// The number of hits wanted, from the input's max.
static i64 maxhits(Arena scratch)
{
    i64 max = jsonint(scratch, INPUT, S("/max"), BRAVE_MAX);
    return max<1 ? 1 : max>BRAVE_MAX ? BRAVE_MAX : max;
}


// Codec

int prospero_search_encode(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = newarena();
    Str   url     = trimslash(jsontext(&scratch, INPUT, S("/url")));
    Str   query   = jsontext(&scratch, INPUT, S("/query"));
    if (!query.len) {
        return reply(S("the query is empty"), -1);
    }

    Out u = newout(&scratch, 1<<14);
    print(&u, url);
    print(&u, S("/res/v1/web/search?q="));
    printquery(&u, query);
    print(&u, S("&count="));
    printi64(&u, maxhits(scratch));

    Out r = newout(&scratch, 1<<15);
    print(&r, S("{\"method\": \"GET\", \"url\": "));
    printjson(&r, outstr(&u));
    print(&r, S(", \"headers\": {\"accept\": \"application/json\", "
                "\"x-subscription-token\": \"{{key}}\"}}"));
    if (u.err || r.err) {
        return reply(S("the query is too long"), -1);
    }
    return reply(outstr(&r), 0);
}

// Each result is taken from the response once, and its fields from that
// alone, since a lookup costs fuel by the size of the document it looks
// in; and texts are cut before their tags are stripped. Up to max hits
// are kept, as many as fit in a reply, which is 64 KiB at most.
int prospero_search_decode(int len)
{
    (void)len;  // the status Prospero checked, and max
    Arena scratch = newarena();
    i64   max     = maxhits(scratch);
    Str   doc     = {};
    doc.len  = prospero_body(0, 0);
    doc.data = allocbytes(&scratch, doc.len);
    prospero_body(doc.data, (i32)doc.len);

    Out r = newout(&scratch, REPLY_MAX);
    print(&r, S("{\"hits\": ["));
    i32 n = 0;
    for (i32 i = 0; i<BRAVE_MAX && n<max; i++) {
        Arena tmp = scratch;  // after r: freed each round
        Str   res = jsonraw(&tmp, doc, jsonelem(&tmp, S("/web/results"), i));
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
        printu8(&h, '}');
        if (h.err || h.len>r.cap-r.len-2) {
            break;  // no room for it and the end
        }
        print(&r, outstr(&h));
        n++;
    }
    print(&r, S("]}"));
    return reply(outstr(&r), 0);
}
