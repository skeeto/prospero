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
#include "../prospero_util.h"

prospero_manifest("github.json");

enum {
    COMMENTS_MAX = 30,        // comments shown, one page of GitHub's
    DOC_MAX      = 4 << 20,   // a response's bytes
    ERROR_MAX    = 1 << 14,   // and an error response's
    TEXT_MAX     = 8 << 10,   // a description's or comment's bytes shown
    OUT_MAX      = 1 << 20,   // the result's bytes
};


// Strings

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

// "/I/FIELD", a JSON Pointer to a field of an array's element.
static Str elemfield(Arena *a, i64 i, Str field)
{
    Out o = newout(a, 32 + field.len);
    printu8(&o, '/');
    printi64(&o, i);
    printu8(&o, '/');
    print(&o, field);
    return outstr(&o);
}


// GitHub

static Arena perm;      // for the life of the instance
static b32   hastoken;  // setting.token is set, so requests may name it

int prospero_init(int len)
{
    (void)len;
    perm     = newarena();
    hastoken = hassecret(perm, S("token"));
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
        i32 h = prospero_http_open(q.data, (i32)q.len, 0, 0);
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

        Str head = httphead(a, h);
        r.status = (i32)jsonint(*a, head, S("/status"), 0);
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
        Str body = httpread(a, h, cap+1);
        prospero_http_close(h);
        if (!body.data) {
            r.why = S("GitHub's response was cut off");
        } else if (body.len>cap && r.status==200) {
            r.why = S("GitHub's response is too long");
        } else {
            r.doc = takehead(body, cap);  // an error's message is at its start
        }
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
static i32 issue(Arena scratch)
{
    Str repo = jsontext(&scratch, INPUT, S("/input/repo"));
    i64 num  = jsonint(scratch, INPUT, S("/input/number"), 0);
    b32 more = jsonbool(scratch, INPUT, S("/input/comments"), 1);
    Cut c    = cut(repo, '/');
    if (!c.ok || !repoword(c.head) || !repoword(c.tail)) {
        return reply(S("repo must be a repository as owner/name, such as "
                       "octocat/hello-world"), 1);
    } else if (num<1 || num>1000000000) {
        return reply(S("number must be an issue's or pull request's number"), 1);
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
        return reply(failure(&tmp, &r), 1);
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
    i64 count   = jsonint(tmp, doc, S("/comments"), 0);

    print(&o, repo);
    printu8(&o, '#');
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
        Str   label = jsontext(&t, labels, elemfield(&t, i, S("name")));
        if (!label.data) {
            break;
        }
        print(&o, i ? S(", ") : S("\nLabels: "));
        print(&o, label);
    }
    if (link.len) {
        printu8(&o, '\n');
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
                Str   one  = jsonraw(&t, k.doc, jsonelem(&t, S(""), i));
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
    return replybody(outstr(&o), 0);  // all that fit, if not all
}

int prospero_tool(int len)
{
    (void)len;  // read in place (INPUT)
    Arena scratch = perm;
    Str   tool    = jsontext(&scratch, INPUT, S("/name"));
    if (!equals(tool, S("github_issue"))) {
        return reply(S("this plugin has no such tool"), 1);
    }
    return issue(scratch);
}
