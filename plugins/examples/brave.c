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
    BRAVE_COUNT = 20,       // the most results the API gives at once
    REPLY_LIMIT = 64 << 10, // Prospero's limit on a codec's reply
    TEXT_CUT    = 1000,     // a hit's url, title or excerpt, past which it's cut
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
    i64 max = jsonint(scratch, INPUT, S("/max"), BRAVE_COUNT);
    return max<1 ? 1 : max>BRAVE_COUNT ? BRAVE_COUNT : max;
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

    Out u = newout(&scratch);
    print(&u, url);
    print(&u, S("/res/v1/web/search?q="));
    printquery(&u, query);
    print(&u, S("&count="));
    printi64(&u, maxhits(scratch));

    Out r = newout(&scratch);
    print(&r, S("{\"method\": \"GET\", \"url\": "));
    printjson(&r, outstr(&u));
    print(&r, S(", \"headers\": {\"accept\": \"application/json\", "
                "\"x-subscription-token\": \"{{key}}\"}}"));
    return reply(outstr(&r), 0);
}

// Each result is taken from the response once, and its fields from that
// alone, since a lookup costs fuel by the size of the document it looks
// in; and texts are cut before their tags are stripped. Up to max hits
// are kept, as many as fit in a reply. Everything goes in scratch, with
// no copy of it to free each round's, as r grows there.
int prospero_search_decode(int len)
{
    (void)len;  // the status Prospero checked, and max
    Arena scratch = newarena();
    i64   max     = maxhits(scratch);
    Str   doc     = {};
    doc.len  = prospero_body(0, 0);
    doc.data = allocbytes(&scratch, doc.len);
    prospero_body(doc.data, (i32)doc.len);

    Out r = newout(&scratch);
    print(&r, S("{\"hits\": ["));
    i32 n = 0;
    for (i32 i = 0; i<BRAVE_COUNT && n<max; i++) {
        Str res = jsonraw(&scratch, doc, jsonelem(&scratch, S("/web/results"), i));
        Str url = jsontext(&scratch, res, S("/url"));
        if (!res.data) {
            break;
        } else if (!url.data) {
            continue;
        }
        Str title   = jsontext(&scratch, res, S("/title"));
        Str excerpt = jsontext(&scratch, res, S("/description"));
        Str date    = jsontext(&scratch, res, S("/page_age"));
        if (!date.data) {
            date = jsontext(&scratch, res, S("/age"));
        }

        iz mark = r.len;
        print(&r, n ? S(", {\"url\": ") : S("{\"url\": "));
        printjson(&r, cututf8(url, TEXT_CUT));
        if (title.len) {
            print(&r, S(", \"title\": "));
            printjson(&r, cututf8(striptags(&scratch, cututf8(title, 2*TEXT_CUT)), TEXT_CUT));
        }
        if (date.len) {
            print(&r, S(", \"date\": "));
            printjson(&r, cututf8(date, 64));
        }
        if (excerpt.len) {
            print(&r, S(", \"excerpt\": "));
            printjson(&r, cututf8(striptags(&scratch, cututf8(excerpt, 2*TEXT_CUT)), TEXT_CUT));
        }
        printu8(&r, '}');
        if (r.len > REPLY_LIMIT-2) {
            r.len = mark;  // no room for it and the end
            break;
        }
        n++;
    }
    print(&r, S("]}"));
    return reply(outstr(&r), 0);
}
