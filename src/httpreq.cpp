// HTTP requests, as Prospero reads them where it is the server
//
// For the phones' server (phoneserve.cpp), whose requests come from a
// browser through the user's own proxy or ssh. Whoever reaches the port
// may send anything, so what isn't plainly an HTTP/1.1 or 1.0 request
// is refused, never guessed at: lines end in CR LF, headers aren't
// folded, no control characters, and one of each header that matters. A
// body needs its length, and chunks are refused. A connection carries
// one request, so nothing depends on finding the next.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    HTTPREQ_HEAD   = 8<<10,  // the request line and headers, at most
    HTTPREQ_TARGET = 256,
};

enum : i32 {
    HTTPREQ_MORE,  // not all of its head has come
    HTTPREQ_OK,
    HTTPREQ_BAD,   // refused, with status
};

struct HttpAsk {
    i32 state;
    i32 status;  // what to answer one refused
    Str method;  // capital letters
    Str target;  // from its '/', printable ASCII
    Str host;    // these null if absent, as in HTTP/1.0
    Str origin;
    Str proto;   // X-Forwarded-Proto, the first
    Str key;     // X-Prospero-Key
    Str match;   // If-None-Match: what the client has already
    b32 worker;  // it wants a service worker's script
    b32 chunks;  // the client takes a body in chunks: HTTP/1.1
    i64 length;  // of the body, or -1
    b32 expect;  // the client waits for a 100 Continue before its body
    iz  head;    // where the body begins
};

static HttpAsk httpreqbad(i32 status)
{
    HttpAsk r = {};
    r.state  = HTTPREQ_BAD;
    r.status = status;
    return r;
}

// Whether c may be in a header's name (RFC 9110's tchar).
static b32 httptoken(u8 c)
{
    return alnum(c) || (c && find("!#$%&'*+-.^_`|~", Str{&c, 1})>=0);
}

// A header's value into *v, once.
static b32 httpreqonce(Str *v, Str value)
{
    b32 ok = !v->data;
    *v = value;
    return ok;
}

// Read the head of a request from the bytes that came so far, whose
// parts then point into them.
static HttpAsk httpreq(Str data)
{
    if (data.len && !(data[0]>='A' && data[0]<='Z')) {
        return httpreqbad(400);  // at once: TLS begins with a 0x16, for one
    }
    iz end = find(takehead(data, data.len<HTTPREQ_HEAD ? data.len : (iz)HTTPREQ_HEAD),
                  "\r\n\r\n");
    if (end < 0) {
        HttpAsk more = {};
        return data.len<HTTPREQ_HEAD ? more : httpreqbad(431);
    }
    HttpAsk r = {};
    r.state  = HTTPREQ_OK;
    r.length = -1;
    r.head   = end + 4;
    Str head = takehead(data, end+2);  // each line with its CR LF

    // METHOD TARGET HTTP/1.x
    iz  eol  = find(head, "\r\n");
    Str line = takehead(head, eol);
    Cut verb = cut(line, ' ');
    Cut tgt  = cut(verb.tail, ' ');
    b32 one  = tgt.tail == "HTTP/1.1";
    if (!verb.ok || !tgt.ok || verb.head.len>16) {
        return httpreqbad(400);
    }
    for (iz i = 0; i < verb.head.len; i++) {
        if (!(verb.head[i]>='A' && verb.head[i]<='Z')) {
            return httpreqbad(400);
        }
    }
    if (!tgt.head.len || tgt.head[0]!='/') {
        return httpreqbad(400);  // whole URLs are for proxies
    }
    for (iz i = 0; i < tgt.head.len; i++) {
        if (tgt.head[i]<=' ' || tgt.head[i]>=0x7f) {
            return httpreqbad(400);
        }
    }
    if (tgt.head.len > HTTPREQ_TARGET) {
        return httpreqbad(414);
    } else if (!one && !(tgt.tail == "HTTP/1.0")) {
        return httpreqbad(startswith(tgt.tail, "HTTP/") ? 505 : 400);
    }
    r.method = verb.head;
    r.target = tgt.head;
    r.chunks = one;

    for (head = cuthead(head, eol+2); head.len; head = cuthead(head, eol+2)) {
        eol = find(head, "\r\n");
        Cut kv   = cut(takehead(head, eol), ':');
        b32 name = kv.ok && kv.head.len>0;
        for (iz i = 0; name && i < kv.head.len; i++) {
            name = httptoken(kv.head[i]);  // no blank before it, or the colon
        }
        Str v = kv.tail;
        for (iz i = 0; name && i < v.len; i++) {
            name = (v[i]>=' ' && v[i]!=0x7f) || v[i]=='\t';
        }
        if (!name) {
            return httpreqbad(400);
        }
        v = trim(v);
        v = v.data ? v : Str("");
        if (equalfold(kv.head, "Host")) {
            name = httpreqonce(&r.host, v);
        } else if (equalfold(kv.head, "Origin")) {
            name = httpreqonce(&r.origin, v);
        } else if (equalfold(kv.head, "X-Prospero-Key")) {
            name = httpreqonce(&r.key, v);
        } else if (equalfold(kv.head, "X-Forwarded-Proto")) {
            r.proto = r.proto.data ? r.proto : v;  // each proxy may add its own
        } else if (equalfold(kv.head, "If-None-Match")) {
            r.match = v;
        } else if (equalfold(kv.head, "Service-Worker")) {
            r.worker = 1;
        } else if (equalfold(kv.head, "Content-Length")) {
            name = r.length<0 && v.len>0 && v.len<=15;
            for (iz i = 0; name && i < v.len; i++) {
                name = digit(v[i]);
            }
            r.length = name ? parseint(v).val : -1;
        } else if (equalfold(kv.head, "Transfer-Encoding")) {
            return httpreqbad(501);
        } else if (equalfold(kv.head, "Expect")) {
            r.expect = 1;
            if (!equalfold(v, "100-continue")) {
                return httpreqbad(417);
            }
        }
        if (!name) {
            return httpreqbad(400);
        }
    }
    if (one && !r.host.data) {
        return httpreqbad(400);
    }
    return r;
}

// The words that go with a status.
static Str httpreason(i32 status)
{
    switch (status) {
    case 200: return "OK";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 414: return "URI Too Long";
    case 415: return "Unsupported Media Type";
    case 417: return "Expectation Failed";
    case 421: return "Misdirected Request";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 504: return "Gateway Timeout";
    case 505: return "HTTP Version Not Supported";
    }
    return "Error";
}

enum : i64 {
    HTTPREPLY_CHUNKS = -1,  // a reply's length: its chunks tell its end,
    HTTPREPLY_OPEN   = -2,  // or that of the connection does
};

// The head of a reply, whose body follows, of length bytes or as above.
// Nothing keeps a copy, unless cache says otherwise, and a proxy passes
// each piece on as it comes. More headers begin with a CR LF each.
static void httpreplyhead(Buf *b, i32 status, Str type, i64 length,
                          Str cache = "no-store", Str more = {})
{
    print(b, "HTTP/1.1 ");
    print(b, (i64)status);
    print(b, " ");
    print(b, httpreason(status));
    print(b, "\r\nContent-Type: ");
    print(b, type);
    if (length >= 0) {
        print(b, "\r\nContent-Length: ");
        print(b, length);
    } else if (length == HTTPREPLY_CHUNKS) {
        print(b, "\r\nTransfer-Encoding: chunked");
    }
    if (status == 401) {
        print(b, "\r\nWWW-Authenticate: Prospero-Key");  // no browser asks for it
    } else if (status == 405) {
        print(b, "\r\nAllow: GET, POST");
    }
    print(b, "\r\nCache-Control: ");
    print(b, cache);
    print(b, ", no-transform"
             "\r\nX-Accel-Buffering: no"
             "\r\nX-Content-Type-Options: nosniff"
             "\r\nReferrer-Policy: no-referrer"
             "\r\nConnection: close");
    print(b, more);
    print(b, "\r\n\r\n");
}


// Which addresses are the server's
//
// A page of someone else's can make a browser ask this server for
// things, under a name of its own that leads to 127.0.0.1. So a request
// must name the server as its user does: by the address in the settings
// (url), or as this computer itself, which is how a proxy or ssh may
// pass it on.

// A host and port, as a Host header or a URL has them, apart: the port
// -1 if there is none, the host null if it is neither.
struct HostPort {
    Str host;
    i32 port;
};

static HostPort hostport(Str s)
{
    HostPort r = {};
    r.port = -1;
    iz end = 0;
    if (s.len && s[0]=='[') {
        end = find(s, "]") + 1;
    } else {
        for (; end<s.len && s[end]!=':'; end++) {}
    }
    if (end < s.len) {
        Str digits = cuthead(s, end+1);
        b32 ok     = end && s[end]==':' && digits.len>0 && digits.len<=5;
        i32 port   = 0;
        for (iz i = 0; ok && i < digits.len; i++) {
            ok   = digit(digits[i]);
            port = port*10 + (digits[i] - '0');
        }
        if (!ok || !port || port>65535) {
            return r;
        }
        r.port = port;
    }
    r.host = takehead(s, end);
    r.host = r.host.len ? r.host : Str{};
    return r;
}

static b32 hostlocal(Str host)
{
    return equalfold(host, "localhost") || host=="127.0.0.1" || host=="[::1]";
}

// An IPv4 address, as a number, or 0 if this is none.
static u32 ipv4(Str s)
{
    u32 r = 0;
    for (i32 i = 0; i < 4; i++) {
        Cut c = cut(s, '.');
        i32 v = 0;
        b32 ok = c.ok==(i<3) && c.head.len>0 && c.head.len<=3;
        for (iz k = 0; ok && k < c.head.len; k++) {
            ok = digit(c.head[k]);
            v  = v*10 + (c.head[k] - '0');
        }
        if (!ok || v>255) {
            return 0;
        }
        r = r<<8 | (u32)v;
        s = c.tail;
    }
    return r;
}

static void printipv4(Buf *b, u32 addr)
{
    for (i32 i = 24; i >= 0; i -= 8) {
        print(b, (i64)(addr>>i & 255));
        print(b, i ? Str(".") : Str{});
    }
}

// The address to listen at for other computers ([mobile] listen), or 0 if
// this is none, or one that they can't reach.
static u32 listenaddr(Str v)
{
    u32 r = v=="*" || v=="0.0.0.0" ? (u32)LISTEN_ANY : ipv4(v);
    return r>>24==127 || r>>24==0 ? 0 : r;
}

// Whether a request's Host names the server at url, or this computer.
// Where it listens for other computers (lan), any IPv4 address does too:
// no other site can have its name lead here and still be asked for by that.
static b32 hostnamed(Str host, Url *url, b32 lan = 0)
{
    HostPort h    = hostport(host);
    i32      dflt = url->scheme=="https" ? 443 : 80;
    return h.host.len && (hostlocal(h.host) || (lan && ipv4(h.host)) ||
           (equalfold(h.host, url->host) && (h.port<0 ? dflt : h.port)==url->port));
}

// Whether a page of this origin, as browsers send with a POST, is the
// server's own: at url, or on this computer at the host that its request
// names, as through ssh's forward, or at the address there (lan).
static b32 originours(Str origin, Str host, Url *url, b32 lan = 0)
{
    Url u = parseurl(origin);
    if (!u.ok || !(u.path=="/") || endswith(origin, "/")) {
        return 0;  // "null", as a sandboxed frame's, for one
    }
    Str at = cuthead(origin, find(origin, "://")+3);
    Str to = hostport(at).host;
    return (equalfold(at, host) && (hostlocal(to) || (lan && ipv4(to)))) ||
           (u.scheme==url->scheme && equalfold(u.host, url->host) && u.port==url->port);
}

// Whether a request is one to the server at url: 0, or the status that
// refuses it. What a proxy took in without TLS is refused, if it says
// so, as the key in it was there to read on the way.
static i32 httpnotours(HttpAsk *r, Url *url, b32 lan = 0)
{
    if (!hostnamed(r->host, url, lan)) {
        return 421;
    } else if (r->origin.data && !originours(r->origin, r->host, url, lan)) {
        return 403;
    } else if (url->scheme=="https" && equalfold(trim(cut(r->proto, ',').head), "http")) {
        return 403;
    }
    return 0;
}

// The address in the settings (url), as phones open it: https or http,
// with no path. Not ok otherwise.
static Url phoneurl(Str v)
{
    Url u    = parseurl(v);
    Str auth = u.ok ? cuthead(v, find(v, "://")+3) : Str{};
    auth = endswith(auth, "/") ? cuttail(auth, 1) : auth;
    HostPort h = hostport(auth);
    b32 ok = h.host.len && u.path=="/";
    for (iz i = 0; ok && i < h.host.len; i++) {
        u8 c = h.host[i];
        ok = alnum(c) || c=='.' || c=='-' || c=='_' || (h.host[0]=='[' && find("[:]", Str{&c, 1})>=0);
    }
    u.ok = ok;
    return u;
}
