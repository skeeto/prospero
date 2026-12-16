// github: a tool that reads GitHub issues and pull requests
//
// It offers the agent github_issue, which reads an issue or a pull
// request through GitHub's REST API: its title, state, author, labels,
// description and first 30 comments, as text. Its requests go to
// api.github.com alone, so grant it that host. A token is optional: it
// reaches private repositories, under a higher rate limit, and Prospero
// puts it into each request for the plugin, which never sees it.
// Settings:
//
//     [plugin github]
//     hosts         = api.github.com
//     setting.token = env:GITHUB_TOKEN
//
// Build, in this directory:
// $ clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -o github.wasm github.c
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

#define S(s)            (Str){(u8 *)s, sizeof(s)-1}

prospero_manifest("github.json");

enum {
    COMMENTS_MAX = 30,        // comments shown, one page of GitHub's
    DOC_MAX      = 4 << 20,   // a response's bytes
    ERROR_MAX    = 1 << 14,   // and an error response's
    HEAD_MAX     = 1 << 14,   // a response head's JSON
    TEXT_MAX     = 8 << 10,   // a description's or comment's bytes shown
    OUT_MAX      = 1 << 20,   // the result's bytes
};


// Memory and strings

typedef struct {
    byte *beg;
    byte *end;
} Arena;

// Room for count bytes, not zeroed: each use fills its own.
static u8 *allocbytes(Arena *a, iz count)
{
    if (count > a->end - a->beg) {
        __builtin_trap();  // out of memory: the call fails
    }
    u8 *r = (u8 *)a->beg;
    a->beg += count;
    return r;
}

typedef struct {
    u8 *data;
    iz  len;
} Str;

static b32 equals(Str a, Str b)
{
    if (a.len != b.len) {
        return 0;
    }
    for (iz i = 0; i < a.len; i++) {
        if (a.data[i] != b.data[i]) {
            return 0;
        }
    }
    return 1;
}

static b32 startswith(Str s, Str prefix)
{
    return s.len>=prefix.len && equals((Str){s.data, prefix.len}, prefix);
}

static Str takehead(Str s, iz len)
{
    s.len = len<s.len ? len : s.len;
    return s;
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

// s cut to at most max bytes, at a UTF-8 boundary.
static Str cututf8(Str s, iz max)
{
    if (s.len > max) {
        s.len = max;
        for (; s.len && (s.data[s.len]&0xc0)==0x80; s.len--) {}
    }
    return s;
}

// Whether s is a repository's owner or name: letters, digits, -, _
// and ., but not . or .. alone.
static b32 repoword(Str s)
{
    if (!s.len || s.len>100 || equals(s, S(".")) || equals(s, S(".."))) {
        return 0;
    }
    for (iz i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
              c=='-' || c=='_' || c=='.')) {
            return 0;
        }
    }
    return 1;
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
    o.buf = allocbytes(a, cap);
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

// A text for the model, at most TEXT_MAX bytes of it, saying so if cut.
static void printtext(Out *o, Str s)
{
    Str head = cututf8(s, TEXT_MAX);
    print(o, head);
    if (head.len < s.len) {
        print(o, S("\n[cut: "));
        printi64(o, s.len - head.len);
        print(o, S(" bytes more]"));
    }
}


// Prospero

static Str input(Arena *a, i32 len)
{
    Str r = {};
    r.data = allocbytes(a, len);
    r.len  = prospero_input(r.data, len);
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
    r.data = allocbytes(a, len);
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
    r.data = allocbytes(a, len);
    r.len  = prospero_json_raw(doc.data, (i32)doc.len, (char *)ptr.data,
                               (i32)ptr.len, r.data, len);
    return r;
}

// "/I" or "/I/FIELD", a JSON Pointer into an array's element.
static Str elemptr(Arena *a, i32 i, Str field)
{
    Out o = newout(a, 16 + field.len);
    printbyte(&o, '/');
    printi64(&o, i);
    if (field.len) {
        printbyte(&o, '/');
        print(&o, field);
    }
    return outstr(&o);
}

static i32 fail(Str why)
{
    prospero_reply(why.data, (i32)why.len);
    return 1;
}


// GitHub

static b32 hastoken;  // setting.token is set, so requests may name it

int prospero_init(int len)
{
    static byte heap[1<<16];
    Arena a       = {heap, heap+sizeof(heap)};
    Str   in      = input(&a, len);
    Str   secrets = jsonraw(&a, in, S("/secrets"));
    for (i32 i = 0;; i++) {
        Arena tmp  = a;
        Str   name = jsontext(&tmp, secrets, elemptr(&tmp, i, S("")));
        if (!name.data) {
            break;
        }
        hastoken |= equals(name, S("token"));
    }
    return 0;
}

typedef struct {
    Str doc;     // the body, read whole
    i32 status;
    Str why;     // why there's none
} Response;

// GET url of GitHub's API, its body read whole: up to max bytes of it
// for a status of 200, ERROR_MAX of an error's. A redirect within the
// API, as for a renamed repository, is followed once.
static Response get(Arena *a, Str url, iz max)
{
    Response r = {};
    for (i32 hop = 0;; hop++) {
        Out q = newout(a, 512 + 6*url.len);
        print(&q, S("{\"url\": "));
        printjson(&q, url);
        print(&q, S(", \"headers\": {\"accept\": \"application/vnd.github+json\", "
                    "\"x-github-api-version\": \"2022-11-28\""));
        if (hastoken) {
            print(&q, S(", \"authorization\": \"Bearer {{token}}\""));
        }
        print(&q, S("}}"));
        i32 h = prospero_http_open(q.buf, (i32)q.len, 0, 0);
        switch (h) {
        case PROSPERO_EDENIED:
            r.why = S("this plugin may not reach api.github.com: add hosts = "
                      "api.github.com to its [plugin] section");
            return r;
        case PROSPERO_ETIMEOUT:
            r.why = S("GitHub didn't answer in time");
            return r;
        }
        if (h < 0) {
            r.why = S("the request to GitHub failed (the plugin's log says why)");
            return r;
        }

        u8 *hbuf = allocbytes(a, HEAD_MAX);
        i32 hlen = prospero_http_head(h, hbuf, HEAD_MAX);
        Str head = {hbuf, hlen>0 && hlen<=HEAD_MAX ? hlen : 0};
        r.status = (i32)parseint(jsonraw(a, head, S("/status")), 0);
        Str to   = jsontext(a, head, S("/headers/location"));
        if (!r.status) {
            prospero_http_close(h);
            r.why = S("GitHub's response didn't come");
            return r;
        } else if (r.status>=300 && r.status<400 && !hop &&
                   startswith(to, S("https://api.github.com/"))) {
            prospero_http_close(h);
            url = to;
            continue;
        }

        iz  cap  = r.status==200 ? max : ERROR_MAX;
        Str body = {allocbytes(a, cap), 0};
        for (;;) {
            i32 n = prospero_http_read(h, body.data+body.len, (i32)(cap - body.len));
            if (n < 0) {
                prospero_http_close(h);
                r.why = S("GitHub's response was cut off");
                return r;
            } else if (!n) {
                break;
            }
            body.len += n;
            if (body.len == cap) {
                u8 more;
                if (r.status==200 && prospero_http_read(h, &more, 1)>0) {
                    prospero_http_close(h);
                    r.why = S("GitHub's response is too long");
                    return r;
                }
                break;  // an error's message is at its start
            }
        }
        prospero_http_close(h);
        r.doc = body;
        return r;
    }
}

// Why a request failed, for the model: GitHub's message, when it has one.
static Str failure(Arena *a, Response *r)
{
    if (r->why.len) {
        return r->why;
    }
    Out o = newout(a, 1024);
    print(&o, S("GitHub answered "));
    printi64(&o, r->status);
    Str msg = cututf8(jsontext(a, r->doc, S("/message")), 512);
    if (msg.len) {
        print(&o, S(": "));
        print(&o, msg);
    }
    return outstr(&o);
}

// The issue or pull request, then its comments, each document taken
// apart from small pieces of it, since a lookup costs fuel by the size
// of the document it looks in.
static i32 issue(Arena scratch, Str in)
{
    Str repo = jsontext(&scratch, in, S("/input/repo"));
    i64 num  = parseint(jsonraw(&scratch, in, S("/input/number")), 0);
    b32 more = !equals(jsonraw(&scratch, in, S("/input/comments")), S("false"));
    iz  cut  = 0;
    for (; cut<repo.len && repo.data[cut]!='/'; cut++) {}
    Str owner = takehead(repo, cut);
    Str name  = {repo.data+cut+1, repo.len-cut-1};
    if (cut==repo.len || !repoword(owner) || !repoword(name)) {
        return fail(S("repo must be a repository as owner/name, such as "
                      "octocat/hello-world"));
    } else if (num<1 || num>1000000000) {
        return fail(S("number must be an issue's or pull request's number"));
    }

    Out o = newout(&scratch, OUT_MAX);  // the result, below the rest
    Out u = newout(&scratch, 512);
    print(&u, S("https://api.github.com/repos/"));
    print(&u, repo);
    print(&u, S("/issues/"));
    printi64(&u, num);
    Str url = outstr(&u);

    Arena    tmp = scratch;  // the issue, let go once shown
    Response r   = get(&tmp, url, DOC_MAX);
    if (r.status != 200) {
        return fail(failure(&tmp, &r));
    }
    Str doc     = r.doc;
    Str title   = jsontext(&tmp, doc, S("/title"));
    Str state   = jsontext(&tmp, doc, S("/state"));
    Str reason  = jsontext(&tmp, doc, S("/state_reason"));
    Str author  = jsontext(&tmp, doc, S("/user/login"));
    Str created = takehead(jsontext(&tmp, doc, S("/created_at")), 10);
    Str link    = jsontext(&tmp, doc, S("/html_url"));
    Str text    = jsontext(&tmp, doc, S("/body"));
    Str labels  = jsonraw(&tmp, doc, S("/labels"));
    Str pull    = jsonraw(&tmp, doc, S("/pull_request"));
    Str merged  = pull.data ? jsontext(&tmp, pull, S("/merged_at")) : pull;
    i64 count   = parseint(jsonraw(&tmp, doc, S("/comments")), 0);

    print(&o, repo);
    printbyte(&o, '#');
    printi64(&o, num);
    print(&o, S(": "));
    print(&o, title);
    print(&o, pull.data ? S("\nA pull request, ") : S("\nAn issue, "));
    if (merged.len) {
        print(&o, S("merged"));
    } else {
        print(&o, state);
        if (equals(state, S("closed")) && reason.len) {
            print(&o, S(" as "));
            print(&o, equals(reason, S("not_planned")) ? S("not planned") : reason);
        }
    }
    if (author.len) {
        print(&o, S(", opened by "));
        print(&o, author);
    }
    if (created.len) {
        print(&o, S(" on "));
        print(&o, created);
    }
    for (i32 i = 0;; i++) {
        Arena t     = tmp;
        Str   label = jsontext(&t, labels, elemptr(&t, i, S("name")));
        if (!label.data) {
            break;
        }
        print(&o, i ? S(", ") : S("\nLabels: "));
        print(&o, label);
    }
    if (link.len) {
        printbyte(&o, '\n');
        print(&o, link);
    }
    print(&o, S("\n\n"));
    printtext(&o, text.len ? text : S("(no description)"));

    if (!count) {
        print(&o, S("\n\nNo comments."));
    } else if (!more) {
        print(&o, S("\n\n"));
        printi64(&o, count);
        print(&o, count==1 ? S(" comment, not shown.") : S(" comments, not shown."));
    } else {
        tmp = scratch;
        Out c = newout(&tmp, 512);
        print(&c, url);
        print(&c, S("/comments?per_page=30"));
        Response k = get(&tmp, outstr(&c), DOC_MAX);
        if (k.status != 200) {
            print(&o, S("\n\nIts comments didn't come: "));
            print(&o, failure(&tmp, &k));
        } else {
            print(&o, S("\n\n--- "));
            printi64(&o, count);
            print(&o, count==1 ? S(" comment") : S(" comments"));
            if (count > COMMENTS_MAX) {
                print(&o, S(", the first "));
                printi64(&o, COMMENTS_MAX);
            }
            print(&o, S(" ---"));
            for (i32 i = 0; i < COMMENTS_MAX; i++) {
                Arena t    = tmp;
                Str   one  = jsonraw(&t, k.doc, elemptr(&t, i, S("")));
                if (!one.data) {
                    break;
                }
                Str   who  = jsontext(&t, one, S("/user/login"));
                Str   when = takehead(jsontext(&t, one, S("/created_at")), 10);
                Str   body = jsontext(&t, one, S("/body"));
                print(&o, S("\n\n"));
                print(&o, who.len ? who : S("(unknown)"));
                if (when.len) {
                    print(&o, S(" on "));
                    print(&o, when);
                }
                print(&o, S(":\n"));
                printtext(&o, body);
            }
        }
    }
    prospero_reply_body(o.buf, (i32)o.len);  // all that fit, if not all
    return 0;
}

int prospero_tool(int len)
{
    static byte heap[OUT_MAX + DOC_MAX + (1<<20)];
    Arena scratch = {heap, heap+sizeof(heap)};
    Str   in      = input(&scratch, len);
    Str   tool    = jsontext(&scratch, in, S("/name"));
    if (!equals(tool, S("github_issue"))) {
        return fail(S("this plugin has no such tool"));
    }
    return issue(scratch, in);
}
