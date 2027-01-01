// Providers: URLs, the canonical transcript, OpenAI Chat Completions,
// error classification, and llama.cpp router discovery
//
// A tool result may carry an image, the desktop tool's screenshot or an
// image file read, which goes back to the model as one: Chat Completions
// takes images only in user messages, so a run of tool results is
// followed by one with their images, and Anthropic's tool results hold
// them as image blocks. An image left out has a short text in its
// place, so that the request keeps its shape.
//
// A user message may follow another, or a tool's result, as after a Stop,
// with steering, or after a nudge. Some servers refuse that, Mistral's and
// those that use the chat templates of its models: once one did, a short
// message of the assistant's goes between (rolesrefused, putturn).
//
// The transcript is append-only: an assistant message keeps the blocks
// the model produced (reasoning with any signature, text, tool calls
// with their raw argument strings), and requests are encoded from it
// deterministically, so that each request's prefix is byte-identical to
// the previous one and the server's prompt cache keeps hitting.
// Anthropic's Messages API, the other request format, is anthropic.cpp.
//
// Everything here is pure: the engine does the I/O.
//
// This is free and unencumbered software released into the public domain.


// URLs: scheme://host[:port][/path], as much as HTTP clients need

struct Url {
    Str scheme;  // lowercase
    Str host;    // brackets kept for IPv6
    Str path;    // "/" at least, with any query
    i32 port;
    b32 ok;
};

static Url parseurl(Str s)
{
    Url r   = {};
    iz  sep = find(s, "://");
    if (sep <= 0) {
        return r;
    }
    Str scheme = takehead(s, sep);
    if (equalfold(scheme, "http")) {
        r.scheme = "http";
        r.port   = 80;
    } else if (equalfold(scheme, "https")) {
        r.scheme = "https";
        r.port   = 443;
    } else {
        return r;
    }

    Str rest = cuthead(s, sep+3);
    iz  end  = 0;
    for (; end<rest.len && rest[end]!='/' && rest[end]!='?'; end++) {}
    Str auth = takehead(rest, end);
    r.path   = cuthead(rest, end);
    if (!r.path.len) {
        r.path = "/";
    } else if (r.path[0] == '?') {
        return r;  // would need a "/" inserted
    }

    // host, [v6], host:port, or [v6]:port
    iz colon = -1;
    if (auth.len && auth[0]=='[') {
        Cut c = cut(auth, ']');
        if (!c.ok) {
            return r;
        }
        r.host = takehead(auth, c.head.len+1);
        if (c.tail.len) {
            if (c.tail[0] != ':') {
                return r;
            }
            colon = r.host.len;
        }
    } else {
        Cut c = cut(auth, ':');
        r.host = c.head;
        colon  = c.ok ? c.head.len : -1;
    }
    if (!r.host.len || cut(auth, '@').ok) {
        return r;  // no credentials in URLs
    }
    if (colon >= 0) {
        Int port = parseint(cuthead(auth, colon+1));
        if (!port.ok || port.val<1 || port.val>65535) {
            return r;
        }
        r.port = (i32)port.val;
    }
    for (iz i = 0; i < r.host.len; i++) {
        u8 c = r.host[i];
        if (c<=' ' || c==0x7f || c=='/' || c=='\\') {
            return r;
        }
    }

    r.ok = 1;
    return r;
}

// The request format an endpoint takes ([endpoint] kind).
enum : i32 {
    EP_OPENAI,     // Chat Completions
    EP_ANTHROPIC,  // Messages (anthropic.cpp)
    EP_RESPONSES,  // Responses (responses.cpp)
    EP_CHATGPT,    // Responses at ChatGPT's Codex backend, signed in
    EP_COPILOT,    // GitHub Copilot, signed in: each model's own format
    EP_BUILTIN,    // the built-in model, which the desktop window runs
};

static Str const epkinds[] = {
    "openai", "anthropic", "responses", "chatgpt", "copilot", "builtin",
};

// A kind by its name, openai if unknown.
static i32 epkindof(Str name)
{
    for (i32 i = 0; i < (i32)countof(epkinds); i++) {
        if (epkinds[i] == name) {
            return i;
        }
    }
    return EP_OPENAI;
}

static Str epkindname(i32 kind)
{
    return kind>=0 && kind<(i32)countof(epkinds) ? epkinds[kind] : epkinds[0];
}

// Whether a kind speaks the Responses API.
static b32 epresponses(i32 kind)
{
    return kind==EP_RESPONSES || kind==EP_CHATGPT;
}

// Whether a kind's endpoint is signed in to, with no key.
static b32 epsigned(i32 kind)
{
    return kind==EP_CHATGPT || kind==EP_COPILOT;
}

// The service a signed-in kind signs in to, for messages.
static Str epservice(i32 kind)
{
    return kind==EP_COPILOT ? Str("GitHub Copilot") : Str("ChatGPT");
}

// A model call's path under the API root.
static Str eppath(i32 kind)
{
    return kind==EP_ANTHROPIC ? Str("messages") :
           epresponses(kind)  ? Str("responses") : Str("chat/completions");
}

// Its model listing's path: Anthropic's comes in pages, of at most 1000
// models, and the Codex backend's lists what a client of that version
// may use.
static Str eplistpath(i32 kind)
{
    return kind==EP_ANTHROPIC ? Str("models?limit=1000") :
           kind==EP_CHATGPT   ? Str("models?client_version=1.0.0") : Str("models");
}

// The URL of a kind's own service, which Settings fills in, or null for
// a kind any server may speak.
static Str epkindurl(i32 kind)
{
    switch (kind) {
    case EP_ANTHROPIC: return "https://api.anthropic.com";
    case EP_RESPONSES: return "https://api.openai.com/v1";
    case EP_CHATGPT:   return "https://chatgpt.com/backend-api/codex/responses";
    case EP_COPILOT:   return "https://api.githubcopilot.com";
    }
    return {};
}

// Whether two URLs are the same but for trailing slashes.
static b32 sameurl(Str a, Str b)
{
    for (; a.len && a[a.len-1]=='/'; a.len--) {}
    for (; b.len && b[b.len-1]=='/'; b.len--) {}
    return a == b;
}

// The URL of name under Copilot's API root, which has no /v1/: given
// "https://api.githubcopilot.com/", "https://api.githubcopilot.com/NAME".
static Str copiloturl(Arena *a, Str base, Str name)
{
    for (; base.len && base[base.len-1]=='/'; base.len--) {}
    Buf b(a, base.len + name.len + 2);
    print(&b, base);
    putbyte(&b, '/');
    print(&b, name);
    return finish(&b);
}

// Kind copilot signs in with GitHub's device flow, as Prospero's own
// GitHub app unless [endpoint] client_id names another (engine.cpp,
// "Signing in"). An app GitHub has not endorsed is given only its older
// models, which take Chat Completions.
static Str const copilotclient = "Ov23lion1hTLsXGBOJAZ";
static Str const copilotgithub = "https://github.com";
static Str const copilotghapi  = "https://api.github.com";
static Str const copilotapiver = "2026-08-01";

// A Copilot model call's path under its root, for a model of format
// wire: its Messages are at v1/messages, beside the others' paths.
static Str copilotpath(i32 wire)
{
    return wire==EP_ANTHROPIC ? Str("v1/messages") : eppath(wire);
}

// A thin engine's endpoint, whose model calls a connected computer makes
// (relay.cpp): relay://NAME for kind openai, relay+KIND://NAME for the
// others (relay+anthropic://NAME), NAME being the [endpoint] section it
// offered. The URL is the endpoint's identity, the kind included. An
// endpoint of kind builtin is relay+builtin://NAME, its own section,
// which the desktop window offers to its own engine.
struct RelayUrl {
    Str name;
    i32 kind;
    b32 ok;
};

static b32 relayname(Str name)
{
    b32 ok = name.len && name.len<=64;
    for (iz i = 0; ok && i < name.len; i++) {
        u8 c = name[i];
        ok = (c>='a' && c<='z') || (c>='A' && c<='Z') || digit(c) ||
             c=='.' || c=='_' || c=='-';
    }
    return ok;
}

static RelayUrl relayurl(Str s)
{
    RelayUrl r = {};
    if (startswith(s, "relay://")) {
        r.name = cuthead(s, 8);
    } else if (startswith(s, "relay+")) {
        Cut c = cut(cuthead(s, 6), ':');
        r.kind = epkindof(c.head);
        if (r.kind!=EP_OPENAI && startswith(c.tail, "//")) {
            r.name = cuthead(c.tail, 2);
        }
    }
    r.ok = relayname(r.name);
    return r;
}

// A relayed endpoint's URL, of its kind.
static Str relayurlof(Arena *a, i32 kind, Str name)
{
    Str scheme = kind==EP_OPENAI ? Str("relay://")
                                 : concat(a, concat(a, "relay+", epkindname(kind)), "://");
    return concat(a, scheme, name);
}

// An endpoint's URL, real or relayed.
static b32 endpointurl(Str s)
{
    return parseurl(s).ok || relayurl(s).ok;
}

// The origin with the port always explicit: scheme://host:port.
static Str urlorigin(Arena *a, Url u)
{
    Buf b(a, 32 + u.host.len);
    print(&b, u.scheme);
    print(&b, "://");
    print(&b, u.host);
    putbyte(&b, ':');
    print(&b, (i64)u.port);
    return finish(&b);
}

static b32 ipv4(Str host, u8 out[4])
{
    i32 part = 0;
    for (Str rest = host;;) {
        Cut c = cut(rest, '.');
        Int v = parseint(c.head);
        if (!v.ok || v.val<0 || v.val>255 || !c.head.len || c.head[0]=='-' ||
                part==4) {
            return 0;
        }
        out[part++] = (u8)v.val;
        if (!c.ok) break;
        rest = c.tail;
    }
    return part == 4;
}

// Loopback, link-local, private (RFC 1918), and .local hosts: generous
// first-byte deadlines, and never through a proxy.
static b32 localhost(Str host)
{
    u8 ip[4];
    if (equalfold(host, "localhost") || equalfold(host, "[::1]") ||
            (host.len>6 && equalfold(taketail(host, 6), ".local")) ||
            (host.len>10 && equalfold(taketail(host, 10), ".localhost"))) {
        return 1;
    } else if (ipv4(host, ip)) {
        return ip[0]==127 || ip[0]==10 ||
               (ip[0]==172 && ip[1]>=16 && ip[1]<32) ||
               (ip[0]==192 && ip[1]==168) ||
               (ip[0]==169 && ip[1]==254);
    }
    return 0;
}

// An endpoint URL less trailing slashes and any request path it names in
// full. Given "http://h/x/chat/completions" (or "/messages", or
// "/responses"), the root is "http://h/x" and full is set: that API
// takes requests as named, with no /v1 added, for proxies and providers
// with no /v1 in their paths.
static Str apiroot(Str base, b32 *full)
{
    for (; base.len && base[base.len-1]=='/'; base.len--) {}
    *full = 1;
    if (endswith(base, "/chat/completions")) {
        base.len -= 17;
    } else if (endswith(base, "/messages")) {
        base.len -= 9;
    } else if (endswith(base, "/responses")) {
        base.len -= 10;
    } else {
        *full = 0;
    }
    return base;
}

// The API root of an endpoint URL: given "http://h/" or "http://h/v1",
// returns the URL of name under /v1/, e.g. "http://h/v1/models". Given
// "http://h/x/chat/completions", "http://h/x/models".
static Str apiurl(Arena *a, Str base, Str name)
{
    b32 full = 0;
    base = apiroot(base, &full);
    if (!full && endswith(base, "/v1")) {
        base.len -= 3;
    }
    Buf b(a, base.len + name.len + 8);
    print(&b, base);
    print(&b, full ? Str("/") : Str("/v1/"));
    print(&b, name);
    return finish(&b);
}

// The URL of name at the server's root, beside /v1/: given "http://h/"
// or "http://h/v1", "http://h/props".
static Str rooturl(Arena *a, Str base, Str name)
{
    b32 full = 0;
    base = apiroot(base, &full);
    if (endswith(base, "/v1")) {
        base.len -= 3;
    }
    Buf b(a, base.len + name.len + 8);
    print(&b, base);
    putbyte(&b, '/');
    print(&b, name);
    return finish(&b);
}


// The canonical transcript

enum : i32 {
    ROLE_USER,
    ROLE_ASSISTANT,
    ROLE_TOOL,
};

enum : i32 {
    BLOCK_THINK,
    BLOCK_TEXT,
    BLOCK_CALL,
    BLOCK_REDACTED,  // reasoning the server keeps opaque (Anthropic)
};

struct Block {
    i32 type;
    Str text;  // think and text blocks; a redacted block's data
    Str sig;   // think blocks: the server's signature, empty if none
    Str id;    // call blocks
    Str name;
    Str args;  // the raw argument string, as the model produced it
};

// An image the user attached to a message, or one of the images of a
// tool result (a PDF's, read shows several at once).
struct MsgImage {
    Str name;   // relative to the session's directory: img/N.png, or
                // a tool result's out/NAME.png or out/NAME.jpg
    Str mime;   // image/png or image/jpeg
    i32 w;
    i32 h;
    Str label;  // a tool result's: what its caption names, such as
                // "image 3 (page 2)", empty if none
    Str b64;    // in a request's history: the image as base64, or null
    Str alt;    // with this text in its place (its file is lost)
};

// A text file the user attached to a message, kept in the session's
// directory: a request has it, as read shows it, before the message's
// own text.
struct MsgFile {
    Str name;   // relative to the session's directory: files/N-NAME
    i64 bytes;
    i64 lines;
};

// A session the user mentioned in a message (an '@' token): a request has
// a line for each, before the message's own text, so that the agent has
// its id for send_message.
struct MsgSess {
    Str sid;
    Str title;  // as it was when the message was sent
};

struct Msg {
    i32          role;
    Str          text;    // user and tool messages
    b32          user;    // a user message the user wrote (adduser), not
                          // a nudge or notice
    b32          ended;   // the latest when a turn ended that was not cut
                          // short (turnended): its answer, as a rule, or
                          // what a summary left of that turn (summarize)
    b32          copied;  // the end of what a side chat copied: what the
                          // user asked before is not its to do, unless
                          // continued there (turnvia)
    Slice<Block> blocks;  // assistant messages
    Str          callid;  // tool messages
    Str          spill;   // tool messages: the full output, relative to
                          // the session's directory, if one was kept
    b32          error;   // tool messages: the call failed or was refused
    i64          seq;     // of the record it came from, 0 if none
    Str          image;   // tool messages: a screenshot or an image
    i32          imgw;    // read (PNG), relative to the session's
    i32          imgh;    // directory, and its size
    b32          imgread;  // an image read, not a screenshot
    i32          pages;   // an image read that is a PDF, of this many
                          // pages: Anthropic's document, else imgalt
    Str          pdfbad;  // why the API refused that PDF, which is
                          // then not sent (this run only)
    Str          imgbad;  // why the endpoint refused this message's
                          // images (refuseimage): not sent (this run only)
    Str          imgb64;  // in a request's history: the screenshot as
                          // base64, or null where it is left out,
    Str          imgalt;  // with this text in its place
    Str          imgmime;  // and imgb64's type as its bytes say (image/png
                           // if null)
    i32          floor;   // FLOOR_*: a cache breakpoint just before it
    Slice<MsgImage> images;  // user messages: those attached; tool
                             // messages: a result's several images
    Slice<MsgFile>  files;   // and the text files
    Slice<MsgSess>  sessions;  // and the sessions mentioned
};

// Where a request's prefix stops matching the one before, at a step of
// screenshots dropped (deskdropped), so that Anthropic's cache can be
// read up to there and written up to where the next step changes it.
enum : i32 {
    FLOOR_NONE,
    FLOOR_WRITE,  // the oldest screenshot shown: the next step's change
    FLOOR_READ,   // the oldest dropped at this step, or PDF or set of
                  // images crowded out since the last: its change
};

struct Usage {
    i64 in;       // prompt tokens, cached ones included
    i64 out;      // completion tokens
    i64 cached;   // prompt tokens served from the cache
    i64 written;  // prompt tokens written to the cache (Anthropic)
};

// What a model's tokens cost ([model] price, else price.cpp's table).
enum : i32 {
    PRICE_UNSET,  // left to the endpoint's kind and the table
    PRICE_NONE,   // no price: its requests go unpriced
    PRICE_SET,
};

struct Price {
    i32 how;      // PRICE_*
    f64 in;       // dollars per million tokens: prompt tokens the cache
                  // neither read nor wrote
    f64 out;      // output
    f64 cached;   // read from the cache
    f64 written;  // written to the cache
    i64 above;    // past this many prompt tokens (all of in), every
    f64 times;    // token costs this many times as much; 0: no limit
};

static Str blockname(i32 type)
{
    switch (type) {
    case BLOCK_THINK:    return "think";
    case BLOCK_TEXT:     return "text";
    case BLOCK_REDACTED: return "redacted";
    }
    return "call";
}

static i32 blocktype(Str name)
{
    return name=="think"    ? BLOCK_THINK :
           name=="text"     ? BLOCK_TEXT  :
           name=="redacted" ? BLOCK_REDACTED : BLOCK_CALL;
}

// Whether a tool result's status (tool.end) tells the model it failed.
static b32 toolfailed(Str status)
{
    return status!="ok" && status!="background";
}


// Arguments: repairing what the model wrote

// Escape raw control characters inside strings, which some models emit
// as literal newlines and tabs.
static Str escapecontrols(Arena *a, Str s)
{
    Buf b(a, s.len + 16);
    b32 instr = 0;
    for (iz i = 0; i < s.len; i++) {
        u8 c = s[i];
        if (instr && c=='\\' && i+1<s.len) {
            putbyte(&b, c);
            putbyte(&b, s[++i]);
            continue;
        } else if (c == '"') {
            instr = !instr;
        } else if (instr && c<0x20) {
            switch (c) {
            case '\n': print(&b, "\\n"); continue;
            case '\r': print(&b, "\\r"); continue;
            case '\t': print(&b, "\\t"); continue;
            }
            print(&b, "\\u00");
            printhex(&b, c, 2);
            continue;
        }
        putbyte(&b, c);
    }
    return finish(&b);
}

struct Repair {
    Json *root;  // an object, or JSON_MISSING
    Str   how;   // what was repaired, empty if nothing
};

// Parse tool arguments, repairing the syntax only where the intent is
// unambiguous: empty means {}, a string holding an object is unwrapped,
// raw control characters are escaped, and one missing or extra closing
// bracket at the end is fixed. Strings are never closed: a truncated
// value must not be acted on.
static Repair repairargs(Arena *a, Str raw)
{
    Repair r = {};
    r.root = (Json *)&jsonmissing;
    Str s  = trim(raw);
    if (!s.len) {
        r.root = jsonparse(a, "{}").root;
        r.how  = "empty arguments taken as {}";
        return r;
    }

    JsonDoc d = jsonparse(a, s);
    if (d.ok && d.root->type==JSON_OBJECT) {
        r.root = d.root;
        return r;
    }
    if (d.ok && d.root->type==JSON_STRING) {
        JsonDoc in = jsonparse(a, trim(d.root->str));
        if (in.ok && in.root->type==JSON_OBJECT) {
            r.root = in.root;
            r.how  = "arguments were a JSON string holding the object";
        }
        return r;
    }

    Str esc = escapecontrols(a, s);
    d = jsonparse(a, esc);
    if (d.ok && d.root->type==JSON_OBJECT) {
        r.root = d.root;
        r.how  = "raw control characters escaped";
        return r;
    }

    Str body = esc.len && esc[esc.len-1]=='}' ? cuttail(esc, 1) : esc;
    Str tries[] = {
        concat(a, esc, "}"),
        concat(a, esc, "]}"),
        concat(a, esc, "}}"),
        concat(a, body, "]}"),
        cuttail(esc, 1),
    };
    for (iz i = 0; i < countof(tries); i++) {
        d = jsonparse(a, tries[i]);
        if (d.ok && d.root->type==JSON_OBJECT) {
            r.root = d.root;
            r.how  = "a bracket at the end was fixed";
            return r;
        }
    }
    return r;
}

// The arguments as sent back in later requests: the raw string when it
// is a valid object, keeping the bytes the model produced, else the
// repaired object, else {}. Servers render arguments as objects, and
// llama.cpp rejects the whole request if one fails to parse.
static Str wireargs(Arena *a, Str raw)
{
    Arena   tmp = *a;  // dead before anything else is allocated in a
    JsonDoc d   = jsonparse(&tmp, raw);
    if (d.ok && d.root->type==JSON_OBJECT) {
        return raw;
    }
    Repair r = repairargs(a, raw);
    if (r.root->type != JSON_OBJECT) {
        return "{}";
    }
    Buf     b(a, raw.len + 16);
    JsonOut w = {&b};
    putjson(&w, r.root);
    return finish(&b);
}


// OpenAI Chat Completions requests

// A sampling parameter or other extra, with its value as JSON text.
struct Extra {
    Str key;
    Str json;
};

// How an Anthropic model is asked to think ([model] thinking).
enum : i32 {
    THINK_ADAPTIVE,  // the model decides how much
    THINK_BUDGET,    // a fixed budget of tokens, for older models
    THINK_OFF,       // sent as disabled
    THINK_BETWEEN,   // between_tools: Sonnet 5.5's off
    THINK_DEFAULT,   // not sent: the model's own default
};

// [model] inline_tools: whether tools that join mid-conversation go
// inline on Anthropic's Messages API (anthropic.cpp)
enum : i32 {
    INLINE_AUTO,  // where known to work (inlineok)
    INLINE_YES,
    INLINE_NO,
};

struct ModelConf {
    Str          name;       // as sent in requests, the model's id
    Str          reasoning;  // field to send reasoning back in, empty: never
    Slice<Extra> extras;     // sampling parameters, only if configured
    Str          kwargs;     // chat_template_kwargs, a JSON object, empty:
                             // not sent (OpenAI-compatible only)
    Str          effkey;     // effort on OpenAI chat (effort_as): a field,
    Str          effjson;    // and its value, or null (cfgeffort)
    Str          chatkw;     // kwargs for OpenAI chat, effort in them where
                             // effort_as is template.NAME
    Str          effas;      // [model] effort_as and effort_map, for an
    Str          effmap;     // effort picked later (effortapply)
    b32          llamacpp;   // llama.cpp extras (return_progress,
                             // reasoning_control)
    i64          ctx;        // context limit in tokens, 0 if unknown
    i64          cfgctx;     // [model] context, 0 if unset: caps ctx
    i64          thinkmax;   // reasoning budget in tokens, 0 for none
    i32          edit;       // the edit tool's format, EDIT_* (edit.cpp)
    // Anthropic
    i64          maxtokens;  // [model] max_tokens, 0 if unset
    i64          maxout;     // the server's limit on output, 0 if unknown
    i32          think;      // THINK_*
    b32          hidethink;  // thinking_display omitted, else summarized
    Str          effort;     // output_config.effort, empty: not sent
    Str          efftop;     // the top-level effort: used where effort is empty
                             // and the wire takes it (effortdefault)
    i32          inlinetools;  // INLINE_*: [model] inline_tools
    // The desktop tool's screenshots (desktop.cpp)
    i32          coords;     // COORDS_*: how the model gives points
    b32          novision;   // the model takes no images
    i64          imgedge;    // [model] image_edge, 0 if unset
    i64          imgpixels;  // [model] image_pixels, 0 if unset
    b32          nopdf;      // [model] pdf off: read sends no PDFs
    b32          conf;       // from a [model NAME] section of its name
    Price        price;      // [model] price, PRICE_UNSET if not set
    Str          credit;     // [model] assisted_by, empty if not set
};

// Tools that joined a session mid-conversation, after its prefix's: the
// array of functions, as the prefix's tools are encoded, and the seq of
// their record, which orders them among the history's messages.
struct ToolAdd {
    i64 seq;
    Str tools;
};

struct ChatReq {
    ModelConf *mc;
    Str        system;
    Str        tools;    // the tools array, already encoded
    Slice<Msg> history;
    // Anthropic: the tools of the prefix (tools is these and adds) and
    // those that joined after it, each defined in the conversation where
    // it joined if inlineok, which sets inlined if any went there
    Str            base;
    Slice<ToolAdd> adds;
    b32            inlineok;
    b32            inlined;
    i64        thinkfrom;  // reasoning of messages older than this seq
                           // is not sent back (Anthropic: compaction
                           // changed what it was bound to)
    Str        cachekey;   // the Responses API's prompt_cache_key, if any
    b32        oneoff;     // OpenAI chat: cache_prompt false, as llama.cpp
                           // says it, for the built-in model to keep no
                           // cache of it
    i64        maxtokens;  // OpenAI chat: max_tokens, over [model]'s, or 0
    b32        alternate;  // OpenAI chat: the server wants the user's and
                           // the assistant's messages to take turns
                           // (rolesrefused)
    b32        warm;       // OpenAI chat: the built-in model only prefills
                           // the prompt, up to its last (empty) user
                           // message, for the next request (REQ_WARM)
};

// Base64 data as a JSON string, put raw (base64 needs no escapes): as
// a data URL of the mime type, if given.
static void putb64(JsonOut *w, Arena scratch, Str mime, Str b64)
{
    Buf b(&scratch, 32 + mime.len + b64.len);
    putbyte(&b, '"');
    if (mime.len) {
        print(&b, "data:");
        print(&b, mime);
        print(&b, ";base64,");
    }
    print(&b, b64);
    putbyte(&b, '"');
    putraw(w, finish(&b));
}

// What stands in a request for an attached image not sent.
static Str imagealt(MsgImage *g)
{
    return g->alt.len ? g->alt : Str("[image]");
}

// An image's label as a caption begins, capitalized.
static void putlabel(Buf *b, Str label)
{
    u8 c = label[0];
    putbyte(b, c>='a' && c<='z' ? (u8)(c - 'a' + 'A') : c);
    print(b, cuthead(label, 1));
}

// The caption before an image the user attached that has a label, an
// attached PDF's (pdfattachimages), in a: "Image 3 (page 2) of x.pdf:".
// Null if it has none, or is not sent.
static Str userimagecaption(Arena *a, MsgImage *g)
{
    if (!g->label.len || !g->b64.len) {
        return {};
    }
    Buf b(a, 8 + g->label.len);
    putlabel(&b, g->label);
    putbyte(&b, ':');
    return finish(&b);
}

// The caption before the image at index i of a tool result's several,
// in a: "Image 3 (page 2) from tool call X:", from its label, else
// numbered by its place.
static Str toolimagecaption(Arena *a, Msg *m, iz i)
{
    MsgImage *g = &m->images[i];
    Buf b(a, 64 + g->label.len + m->callid.len);
    if (g->label.len) {
        putlabel(&b, g->label);
    } else {
        print(&b, "Image ");
        print(&b, (i64)i+1);
    }
    print(&b, " from tool call ");
    print(&b, m->callid);
    putbyte(&b, ':');
    return finish(&b);
}

// Whether a tool result has images for a request to carry: its
// screenshot or image, or the text in its place, or several.
static b32 toolimages(Msg *m)
{
    return m->role==ROLE_TOOL &&
           (m->imgb64.len || m->imgalt.len || m->images.len);
}

// A message of the history, as Chat Completions takes it. An assistant's
// reasoning goes back in the field the model's reasoning setting names,
// and its state (a think block's sig: Copilot's reasoning_opaque, which
// Gemini needs to go on) as it came, unless old, from before thinkfrom,
// when it is bound to a model or a conversation no longer there.
static void encodemsg(JsonOut *w, ModelConf *mc, Msg *m, Arena *a, b32 old)
{
    putobject(w);
    switch (m->role) {
    case ROLE_USER:
        putkey(w, "role");
        putstr(w, "user");
        putkey(w, "content");
        if (!m->images.len) {
            putstr(w, m->text);
            break;
        }
        // Its text, then its images as parts
        putarray(w);
        if (m->text.len) {
            putobject(w);
            putstrkey(w, "type", "text");
            putstrkey(w, "text", m->text);
            putend(w);
        }
        for (iz i = 0; i < m->images.len; i++) {
            MsgImage *g   = &m->images[i];
            Arena     t   = *a;
            Str       cap = userimagecaption(&t, g);
            if (cap.len) {
                putobject(w);
                putstrkey(w, "type", "text");
                putstrkey(w, "text", cap);
                putend(w);
            }
            putobject(w);
            if (g->b64.len) {
                putstrkey(w, "type", "image_url");
                putkey(w, "image_url");
                putobject(w);
                putkey(w, "url");
                putb64(w, *a, g->mime, g->b64);
                putend(w);
            } else {
                putstrkey(w, "type", "text");
                putstrkey(w, "text", imagealt(g));
            }
            putend(w);
        }
        putend(w);
        break;

    case ROLE_TOOL:
        putkey(w, "role");
        putstr(w, "tool");
        putkey(w, "tool_call_id");
        putstr(w, m->callid);
        putkey(w, "content");
        putstr(w, m->text);
        break;

    case ROLE_ASSISTANT: {
        Buf  think(a, 256);
        Buf  text(a, 256);
        Str  opaque = {};
        iz   ncalls = 0;
        for (iz i = 0; i < m->blocks.len; i++) {
            Block *b = &m->blocks[i];
            switch (b->type) {
            case BLOCK_THINK:
                print(&think, b->text);
                opaque = b->sig.len && !old ? b->sig : opaque;
                break;
            case BLOCK_TEXT:  print(&text, b->text);  break;
            case BLOCK_CALL:  ncalls++;               break;
            }
        }
        putkey(w, "role");
        putstr(w, "assistant");
        putkey(w, "content");
        putstr(w, finish(&text));
        if (think.len && mc->reasoning.len) {
            putkey(w, mc->reasoning);
            putstr(w, finish(&think));
        }
        if (opaque.len) {
            putstrkey(w, "reasoning_opaque", opaque);
        }
        if (ncalls) {
            putkey(w, "tool_calls");
            putarray(w);
            for (iz i = 0; i < m->blocks.len; i++) {
                Block *b = &m->blocks[i];
                if (b->type != BLOCK_CALL) continue;
                putobject(w);
                putkey(w, "id");
                putstr(w, b->id);
                putkey(w, "type");
                putstr(w, "function");
                putkey(w, "function");
                putobject(w);
                putkey(w, "name");
                putstr(w, b->name);
                putkey(w, "arguments");
                putstr(w, wireargs(a, b->args));
                putend(w);
                putend(w);
            }
            putend(w);
        }
    } break;
    }
    putend(w);
}

// Whether an assistant's message calls any tools.
static b32 hascalls(Msg *m)
{
    b32 any = 0;
    for (iz i = 0; i < m->blocks.len; i++) {
        any |= m->blocks[i].type == BLOCK_CALL;
    }
    return any;
}

// Before a message of the user's, for a server that wants the user's and
// the assistant's to take turns, calls and their results aside: a word of
// the assistant's, if the last of either was the user's. That is *asked,
// null where any order will do.
static void putturn(JsonOut *w, b32 *asked)
{
    if (asked && *asked) {
        putobject(w);
        putstrkey(w, "role", "assistant");
        putstrkey(w, "content", "Ok.");
        putend(w);
    }
    if (asked) {
        *asked = 1;
    }
}

// The screenshots of a run of tool results, h[beg, end), as a user
// message after them: Chat Completions takes images only from the user.
static void encodeimages(JsonOut *w, Arena tmp, Slice<Msg> h, iz beg, iz end,
                         b32 *asked)
{
    b32 any = 0;
    for (iz i = beg; i < end; i++) {
        any |= toolimages(&h[i]);
    }
    if (!any) {
        return;
    }
    putturn(w, asked);
    putobject(w);
    putstrkey(w, "role", "user");
    putkey(w, "content");
    putarray(w);
    for (iz i = beg; i < end; i++) {
        Msg  *m = &h[i];
        Arena t = tmp;
        if (m->imgb64.len) {
            putobject(w);
            putstrkey(w, "type", "text");
            Str what = m->imgread ? Str("The image read by tool call ")
                                  : Str("The screenshot of tool call ");
            putstrkey(w, "text", concat(&t, concat(&t, what, m->callid), ":"));
            putend(w);
            putobject(w);
            putstrkey(w, "type", "image_url");
            putkey(w, "image_url");
            putobject(w);
            putkey(w, "url");
            putb64(w, t, m->imgmime.len ? m->imgmime : Str("image/png"), m->imgb64);
            putend(w);
            putend(w);
        } else if (m->imgalt.len) {
            putobject(w);
            putstrkey(w, "type", "text");
            putstrkey(w, "text", m->imgalt);
            putend(w);
        }
        for (iz k = 0; m->role==ROLE_TOOL && k<m->images.len; k++) {
            // Each of several, after a caption naming it
            MsgImage *g  = &m->images[k];
            Arena     tk = t;
            putobject(w);
            putstrkey(w, "type", "text");
            putstrkey(w, "text", g->b64.len ? toolimagecaption(&tk, m, k) : imagealt(g));
            putend(w);
            if (g->b64.len) {
                putobject(w);
                putstrkey(w, "type", "image_url");
                putkey(w, "image_url");
                putobject(w);
                putkey(w, "url");
                putb64(w, tk, g->mime, g->b64);
                putend(w);
                putend(w);
            }
        }
    }
    putend(w);
    putend(w);
}

// Encode a streaming request into a, using tmp for temporaries. Keys
// come in a fixed order, so equal histories give equal bytes.
static Str encodechat(Arena *a, Arena tmp, ChatReq *r)
{
    Buf     b(a, 1<<16);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "model");
    putstr(&w, r->mc->name);
    putkey(&w, "messages");
    putarray(&w);
    if (r->system.len) {
        putobject(&w);
        putkey(&w, "role");
        putstr(&w, "system");
        putkey(&w, "content");
        putstr(&w, r->system);
        putend(&w);
    }
    iz   results = -1;  // where the run of tool results began
    b32  last    = 0;
    b32 *asked   = r->alternate ? &last : 0;
    for (iz i = 0; i < r->history.len; i++) {
        Arena t    = tmp;
        Msg  *m    = &r->history[i];
        b32   tool = m->role == ROLE_TOOL;
        if (!tool && results>=0) {
            encodeimages(&w, tmp, r->history, results, i, asked);
            results = -1;
        }
        results = tool && results<0 ? i : results;
        if (m->role == ROLE_USER) {
            putturn(&w, asked);
        } else if (m->role==ROLE_ASSISTANT && !hascalls(m)) {
            last = 0;
        }
        encodemsg(&w, r->mc, m, &t, m->seq<r->thinkfrom);
    }
    if (results >= 0) {
        encodeimages(&w, tmp, r->history, results, r->history.len, asked);
    }
    putend(&w);
    if (r->tools.len) {
        putkey(&w, "tools");
        putraw(&w, r->tools);
    }
    putkey(&w, "stream");
    putbool(&w, 1);
    putkey(&w, "stream_options");
    putobject(&w);
    putkey(&w, "include_usage");
    putbool(&w, 1);
    putend(&w);
    if (r->oneoff) {
        putkey(&w, "cache_prompt");
        putbool(&w, 0);
    }
    if (r->warm) {
        putkey(&w, "warm");
        putbool(&w, 1);
    }
    if (r->mc->llamacpp) {
        // Prefill progress, and the means to end reasoning early
        putkey(&w, "return_progress");
        putbool(&w, 1);
        putkey(&w, "reasoning_control");
        putbool(&w, 1);
    }
    for (iz i = 0; i < r->mc->extras.len; i++) {
        if (r->maxtokens && r->mc->extras[i].key=="max_tokens") {
            continue;  // the request's own, below
        }
        putkey(&w, r->mc->extras[i].key);
        putraw(&w, r->mc->extras[i].json);
    }
    if (r->maxtokens) {
        putintkey(&w, "max_tokens", r->maxtokens);
    }
    if (r->mc->effkey.len) {
        putkey(&w, r->mc->effkey);
        putraw(&w, r->mc->effjson);
    }
    if (r->mc->chatkw.len) {
        putkey(&w, "chat_template_kwargs");
        putraw(&w, r->mc->chatkw);
    }
    putend(&w);
    return finish(&b);
}


// Streamed responses
//
// The partial response accumulates blocks in order of first appearance:
// at most one reasoning block and one text block (OpenAI chat has one
// field for each), then the calls in index order as they start. Block
// numbers in deltas match the blocks of the committed message. A server
// that numbers its blocks itself (Anthropic) may send any number of each
// kind, which go to parts instead, while think and text still gather
// all of their kind, in order, for the checks that read them whole.

struct PartCall {
    i64 index;    // the server's tool call (or content block) index
    i32 block;
    Buf id;
    Buf name;
    Buf args;
    b32 stopped;  // the server said the block is complete (Anthropic)
};

struct PartBlock {
    i64 index;    // the server's content block index
    i32 block;
    i32 type;     // BLOCK_THINK, BLOCK_TEXT or BLOCK_REDACTED
    Buf text;     // a redacted block's data
    Buf sig;
};

struct Partial {
    Arena           *a;
    Buf              think;
    Str              opaque;      // OpenAI chat: the reasoning's state, the
                                  // latest reasoning_opaque (Copilot's)
    Buf              text;
    i32              thinkblock;  // -1 until it starts
    i32              textblock;
    i32              nblocks;
    Slice<PartCall>  calls;
    Slice<PartBlock> parts;       // blocks numbered by the server
    Slice<Str>       items;       // the Responses API's item keys, whose
                                  // positions number its blocks
    Slice<Str>       itemids;     // ids of items keyed by output_index,
    Slice<i64>       itemidat;    // and those items' numbers
    b32              indexed;     // so numbered: parts, not think and text
    Str              finish;      // finish_reason, null until one arrives
    Str              id;          // the completion's, null until one arrives
    Str              model;       // the model that answered, as it says
    Str              refusal;     // why the model declined, if it did
    Usage            usage;
    b32              hasusage;
    b32              done;        // [DONE]
};

static Partial *newpartial(Arena *a)
{
    Partial *p = alloc<Partial>(a);
    p->a          = a;
    p->think      = Buf(a, 1<<10);
    p->text       = Buf(a, 1<<10);
    p->thinkblock = -1;
    p->textblock  = -1;
    return p;
}

// The model a response says answered it (a JSON string), the first named:
// what its tokens are priced as (pricefor).
static void partmodel(Partial *p, Json *model)
{
    Str m = jsonstr(model);
    if (m.len && !p->model.data) {
        p->model = clone(p->a, m);
    }
}

enum : i32 {
    DELTA_TEXT,
    DELTA_THINK,
    DELTA_ARGS,
};

struct Delta {
    i32 block;
    i32 kind;
    Str text;
    Str id;    // the first delta of a call
    Str name;
};

struct Chunk {
    Slice<Delta> deltas;
    b32          content;   // text, reasoning, or arguments arrived
    b32          prefill;   // prompt_progress arrived
    b32          hidden;    // reasoning goes on unseen (anchunk)
    i64          ptotal;
    i64          pdone;
    i64          pcached;
    i64          pms;       // the server's time for the request, -1 if none
    Str          error;     // a mid-stream error, null if none
    i32          errcode;   // its code, if numeric
    b32          bad;       // not a chunk at all
};

static Str firststr(Json *j, Str a, Str b, Str c)
{
    Str v = jsonstr(jsonget(j, a));
    if (!v.len) v = jsonstr(jsonget(j, b));
    if (!v.len) v = jsonstr(jsonget(j, c));
    return v;
}

static PartCall *partcall(Partial *p, i64 index)
{
    for (iz i = 0; i < p->calls.len; i++) {
        if (p->calls[i].index == index) {
            return &p->calls[i];
        }
    }
    PartCall c = {};
    c.index = index;
    c.block = p->nblocks++;
    c.id    = Buf(p->a, 64);
    c.name  = Buf(p->a, 64);
    c.args  = Buf(p->a, 1<<10);
    p->calls = push(p->a, p->calls, c);
    return &p->calls[p->calls.len-1];
}

// The text of an error object, or of a string.
static Str errortext(Json *e)
{
    if (e->type == JSON_STRING) {
        return e->str;
    }
    Str msg = jsonstr(jsonget(e, "message"));
    return msg.data ? msg : e->raw;
}

// Apply one data event of the stream (already parsed JSON) to the
// partial response. Deltas are allocated in scratch.
static Chunk applychunk(Partial *p, Json *j, Arena *scratch)
{
    Chunk r = {};
    if (j->type != JSON_OBJECT) {
        r.bad = 1;
        return r;
    }

    Json *err = jsonget(j, "error");
    if (err->type != JSON_MISSING) {
        r.error   = errortext(err);
        r.errcode = (i32)jsonint(jsonget(err, "code"), 0);
        if (!r.error.len) r.error = "error event without a message";
        return r;
    }

    // llama.cpp ends reasoning early given this id (reasoning_end)
    Str id = jsonstr(jsonget(j, "id"));
    if (id.len && !p->id.data) {
        p->id = clone(p->a, id);
    }
    partmodel(p, jsonget(j, "model"));

    Json *pp = jsonget(j, "prompt_progress");
    if (pp->type == JSON_OBJECT) {
        r.prefill = 1;
        r.ptotal  = jsonint(jsonget(pp, "total"), 0);
        r.pdone   = jsonint(jsonget(pp, "processed"), 0);
        r.pcached = jsonint(jsonget(pp, "cache"), 0);
        r.pms     = jsonint(jsonget(pp, "time_ms"), -1);
    }

    Json *u = jsonget(j, "usage");
    if (u->type == JSON_OBJECT) {
        p->hasusage   = 1;
        p->usage.in   = jsonint(jsonget(u, "prompt_tokens"), 0);
        p->usage.out  = jsonint(jsonget(u, "completion_tokens"), 0);
        Json *details = jsonget(u, "prompt_tokens_details");
        Json *hit     = jsonget(u, "prompt_cache_hit_tokens");  // DeepSeek
        p->usage.cached = jsonint(jsonget(details, "cached_tokens"), jsonint(hit, 0));
    }
    Json *t = jsonget(j, "timings");
    if (t->type == JSON_OBJECT) {
        // llama.cpp: exact cache hits, the proof of a byte-stable prefix
        p->usage.cached = jsonint(jsonget(t, "cache_n"), p->usage.cached);
    }

    Json *choice = jsonat(jsonget(j, "choices"), 0);
    Json *delta  = jsonget(choice, "delta");
    if (delta->type == JSON_MISSING) {
        delta = jsonget(choice, "message");  // a non-streamed shape
    }

    Str think = firststr(delta, "reasoning_content", "reasoning", "reasoning_text");
    if (think.len) {
        if (p->thinkblock < 0) {
            p->thinkblock = p->nblocks++;
        }
        print(&p->think, think);
        Delta d = {p->thinkblock, DELTA_THINK, think, {}, {}};
        r.deltas  = push(scratch, r.deltas, d);
        r.content = 1;
    }
    // Copilot's Gemini: its reasoning's state (thought signature), whole,
    // with the calls or at the end, and with no reasoning text at all at
    // times, which the model needs back to go on from where it was. Its
    // block, if it opens one, comes after those already numbered.
    Str opaque = jsonstr(jsonget(delta, "reasoning_opaque"));
    if (opaque.len) {
        if (p->thinkblock < 0) {
            p->thinkblock = p->nblocks++;
        }
        p->opaque = clone(p->a, opaque);
    }

    Str text = jsonstr(jsonget(delta, "content"));
    if (text.len) {
        if (p->textblock < 0) {
            p->textblock = p->nblocks++;
        }
        print(&p->text, text);
        Delta d = {p->textblock, DELTA_TEXT, text, {}, {}};
        r.deltas  = push(scratch, r.deltas, d);
        r.content = 1;
    }

    Json *calls = jsonget(delta, "tool_calls");
    i64   n     = 0;
    for (Json *c = calls->child; c; c = c->next, n++) {
        i64       index = jsonint(jsonget(c, "index"), n);
        b32       fresh = 1;
        for (iz i = 0; i < p->calls.len; i++) {
            fresh &= p->calls[i].index != index;
        }
        PartCall *pc   = partcall(p, index);
        Json     *fn   = jsonget(c, "function");
        Str       id   = jsonstr(jsonget(c, "id"));
        Str       name = jsonstr(jsonget(fn, "name"));
        Str       args = jsonstr(jsonget(fn, "arguments"));
        if (id.len && !pc->id.len) {
            print(&pc->id, id);
        }
        // Some servers repeat the name in every delta
        if (name.len && finish(&pc->name)!=name) {
            print(&pc->name, name);
        }
        print(&pc->args, args);
        if (fresh || args.len) {
            Delta d = {pc->block, DELTA_ARGS, args, {}, {}};
            if (fresh) {
                d.id   = finish(&pc->id);
                d.name = finish(&pc->name);
            }
            r.deltas  = push(scratch, r.deltas, d);
            r.content = 1;
        }
    }

    Str fr = jsonstr(jsonget(choice, "finish_reason"));
    if (fr.len) {
        p->finish = clone(p->a, fr);
    }
    return r;
}

// Whether committing the partial response is required rather than
// retrying it: it shows visible text or holds a tool call. Reasoning
// alone can be discarded.
static b32 committed(Partial *p)
{
    return trim(finish(&p->text)).len || p->calls.len;
}

// Call ids are kept as the server sent them, but must exist, be safe as
// file names ([A-Za-z0-9_-]{1,64}), and be unique in the session, unlike
// an earlier call's of the message (prior) or of the session (used),
// since rewinds, spill files and frontends go by them.
static Str callid(Arena *a, Str id, i64 turn, i64 step, iz n, Slice<Block> prior,
                  Slice<Str> used)
{
    Buf b(a, 72);
    for (iz i = 0; i<id.len && b.len<64; i++) {
        u8 c = id[i];
        putbyte(&b, alnum(c) || c=='_' || c=='-' ? c : '_');
    }
    if (!b.len) {
        print(&b, "call_");
        print(&b, turn);
        putbyte(&b, '_');
        print(&b, step);
        putbyte(&b, '_');
        print(&b, (i64)n);
    }
    Str base = finish(&b);
    Str r    = base;
    for (i32 dup = 2;; dup++) {
        b32 taken = 0;
        for (iz i = 0; i < prior.len; i++) {
            taken |= prior[i].type==BLOCK_CALL && prior[i].id==r;
        }
        for (iz i = 0; i<used.len && !taken; i++) {
            taken = used[i] == r;
        }
        if (!taken) {
            return r;
        }
        Buf d(a, base.len + 16);
        print(&d, base);
        print(&d, "_dup");
        print(&d, (i64)dup);
        r = finish(&d);
    }
}

struct Finished {
    Slice<Block> blocks;     // the message to commit
    iz           ncalls;     // complete calls among them
    iz           dropped;    // incomplete calls left out
};

// Turn the partial response into message blocks in perm. With complete
// set, every call is complete; otherwise only those followed by another
// call are known to be, or that the server said were (indexed), and the
// rest are dropped as incomplete. Text cut short (a cycle cut away)
// leaves out what follows the cut. Call ids differ from those used
// before in the session.
static Finished finishpartial(Arena *perm, Partial *p, b32 complete,
                              i64 turn, i64 step, Slice<Str> used = {})
{
    Finished r = {};
    iz       nblocks = p->nblocks;
    Block   *order   = alloc<Block>(perm, nblocks);
    b32     *keep    = alloc<b32>(perm, nblocks);
    if (p->thinkblock >= 0) {
        order[p->thinkblock].type = BLOCK_THINK;
        order[p->thinkblock].text = clone(perm, finish(&p->think));
        order[p->thinkblock].sig  = clone(perm, p->opaque);
        keep[p->thinkblock] = 1;
    }
    if (p->textblock >= 0) {
        order[p->textblock].type = BLOCK_TEXT;
        order[p->textblock].text = clone(perm, finish(&p->text));
        keep[p->textblock] = 1;
    }
    iz left = p->text.len;
    for (iz i = 0; i < p->parts.len; i++) {
        PartBlock *k = &p->parts[i];
        Str        t = finish(&k->text);
        if (k->type == BLOCK_TEXT) {
            t     = takehead(t, t.len<left ? t.len : left);
            left -= t.len;
            if (!t.len) {
                continue;
            }
        }
        Block *b = &order[k->block];
        b->type = k->type;
        b->text = clone(perm, t);
        b->sig  = clone(perm, finish(&k->sig));
        keep[k->block] = 1;
    }
    i64 lastindex = I64MIN;
    for (iz i = 0; i < p->calls.len; i++) {
        lastindex = p->calls[i].index>lastindex ? p->calls[i].index : lastindex;
    }
    for (iz i = 0; i < p->calls.len; i++) {
        PartCall *c = &p->calls[i];
        b32 incomplete = p->indexed ? !c->stopped : c->index==lastindex;
        if (!complete && incomplete) {
            r.dropped++;
            continue;
        }
        Block *b = &order[c->block];
        b->type = BLOCK_CALL;
        b->name = clone(perm, finish(&c->name));
        b->args = clone(perm, finish(&c->args));
        keep[c->block] = 1;
    }
    for (iz i = 0; i < nblocks; i++) {
        if (!keep[i]) continue;
        Block b = order[i];
        if (b.type == BLOCK_CALL) {
            PartCall *c = 0;
            for (iz k = 0; k < p->calls.len; k++) {
                c = p->calls[k].block==i ? &p->calls[k] : c;
            }
            b.id = callid(perm, finish(&c->id), turn, step, r.ncalls, r.blocks,
                          used);
            r.ncalls++;
        }
        r.blocks = push(perm, r.blocks, b);
    }
    return r;
}


// Errors

enum : i32 {
    CLASS_TRANSIENT,      // retry with backoff, or continue
    CLASS_DETERMINISTIC,  // the same request fails the same way
    CLASS_OVERFLOW,       // the context is full
    CLASS_FATAL,          // credentials, permissions
    CLASS_LOOP,           // the model is repeating itself
    CLASS_CANCEL,         // the user stopped it
    CLASS_LIMIT,          // a usage limit: spending, quota
    CLASS_RELAY,          // the computer relaying it lost it (relay.cpp)
};

static Str classname(i32 c)
{
    switch (c) {
    case CLASS_TRANSIENT:     return "transient";
    case CLASS_DETERMINISTIC: return "deterministic";
    case CLASS_OVERFLOW:      return "overflow";
    case CLASS_FATAL:         return "fatal";
    case CLASS_LOOP:          return "loop";
    case CLASS_LIMIT:         return "limit";
    case CLASS_RELAY:         return "relay";
    }
    return "cancel";
}

// Where a case-insensitive ASCII substring begins, or -1.
static iz findfold(Str s, Str needle)
{
    for (iz i = 0; i+needle.len <= s.len; i++) {
        if (equalfold(Str{s.data+i, needle.len}, needle)) {
            return i;
        }
    }
    return -1;
}

static b32 contains(Str s, Str needle)
{
    return findfold(s, needle) >= 0;
}

// The message of an error response body: {"error":{"message":..}},
// {"error":".."}, {"message":..}, or the text itself. Anthropic's,
// {"type":"error","error":{"type":..,"message":..}}, is "TYPE: MESSAGE",
// since its type says what kind of error it is.
static Str errormessage(Arena *a, Str body)
{
    JsonDoc d = jsonparse(a, body);
    if (d.ok) {
        Json *e    = jsonget(d.root, "error");
        Str   type = jsonstr(jsonget(e, "type"));
        if (jsonstr(jsonget(d.root, "type"))=="error" && type.len) {
            return concat(a, concat(a, type, ": "), errortext(e));
        } else if (e->type != JSON_MISSING) {
            return errortext(e);
        }
        Str msg = jsonstr(jsonget(d.root, "message"));
        if (msg.len) {
            return msg;
        }
    }
    return trim(body);
}

// Whether an error says that the user's and the assistant's messages are to
// take turns, as chat templates word it (Mistral's among them), or that no
// user message may follow a tool's result, as Mistral's own servers do.
static b32 rolesrefused(Str text)
{
    return contains(text, "roles must alternate") ||
           contains(text, "Unexpected role 'user' after role");
}

// Classify an HTTP status and error text (a body or a stream error).
// Status 0 means the error came mid-stream, already past the headers.
// Anthropic's error types say as much as statuses do, so a stream's
// error event is classified by its type too.
static i32 classify(i32 status, Str text)
{
    static Str const overflow[] = {
        "exceed_context_size_error",
        "exceeds the available context size",
        "maximum context length",
        "context length exceeded",
        "context_length_exceeded",
        "prompt is too long",
        "greater than the context length",
        "too many tokens",
        "input is too long",
        "reduce the length of the messages",
        "request_too_large",          // Anthropic: the body, 413
        "exceed context limit",       // Anthropic: input plus max_tokens
        "range of input length",      // DashScope: "should be [1, N]"
    };
    if (contains(text, "failed to parse tool call arguments") ||
            contains(text, "raise_exception") ||
            contains(text, "template") || rolesrefused(text)) {
        return CLASS_DETERMINISTIC;  // llama.cpp: rendering or parsing
    }
    if (contains(text, "Context size has been exceeded")) {
        return CLASS_TRANSIENT;  // llama.cpp: the shared KV pool is full
    }
    for (iz i = 0; i < countof(overflow); i++) {
        if (contains(text, overflow[i])) {
            return CLASS_OVERFLOW;
        }
    }
    static Str const limits[] = {
        "enforced_spend_limit",
        "insufficient_quota",
        "exceeded your current quota",
        "quota exceeded",
        "usage limit",
        "billing_error",              // Anthropic
        "credit balance is too low",  // Anthropic, as a 400
    };
    for (iz i = 0; i < countof(limits); i++) {
        if (contains(text, limits[i])) {
            return CLASS_LIMIT;
        }
    }
    if (contains(text, "authentication_error") ||
            contains(text, "permission_error")) {
        return CLASS_FATAL;  // Anthropic, mid-stream too
    } else if (!status && contains(text, "invalid_request_error")) {
        return CLASS_DETERMINISTIC;
    }
    switch (status) {
    case 0:  // mid-stream
    case 408: case 409: case 425: case 429:
    case 500: case 502: case 503: case 504: case 529:
        return CLASS_TRANSIENT;
    case 402:
        return CLASS_LIMIT;
    case 401: case 403:
        return CLASS_FATAL;
    case 413:
        return CLASS_OVERFLOW;
    }
    if (status>=500 && status<600) {
        return CLASS_TRANSIENT;
    }
    return CLASS_DETERMINISTIC;
}

// The whole number just after a phrase in text, or 0.
static i64 numberafter(Str text, Str phrase)
{
    iz at = findfold(text, phrase);
    if (at < 0) {
        return 0;
    }
    iz i = at + phrase.len;
    for (; i<text.len && text[i]==' '; i++) {}
    iz j = i;
    for (; j<text.len && j-i<12 && digit(text[j]); j++) {}
    Int n = parseint(span(text.data+i, text.data+j));
    return n.ok && n.val>0 ? n.val : 0;
}

struct Overflow {
    i64 prompt;  // tokens in the rejected request, 0 if not said
    i64 ctx;     // the context limit, 0 if not said
};

// The sizes an overflow error reports: llama.cpp's n_prompt_tokens and
// n_ctx, OpenAI's and vLLM's "maximum context length is N tokens" with
// "(N in the messages", Anthropic's "prompt is too long: N tokens >
// M maximum", or DashScope's "Range of input length should be [1, M]".
static Overflow overflowsizes(Arena scratch, Str body)
{
    Overflow r = {};
    JsonDoc  d = jsonparse(&scratch, body);
    Json    *e = jsonget(d.root, "error");
    e = e->type==JSON_OBJECT ? e : d.root;
    r.prompt = jsonint(jsonget(e, "n_prompt_tokens"), 0);
    r.ctx    = jsonint(jsonget(e, "n_ctx"), 0);
    if (!r.ctx) {
        r.ctx = numberafter(body, "maximum context length is");
    }
    if (!r.ctx) {
        r.ctx = numberafter(body, "range of input length should be [1,");
    }
    if (!r.prompt && findfold(body, "prompt is too long:")>=0) {
        r.prompt = numberafter(body, "prompt is too long:");
        r.ctx    = r.ctx ? r.ctx : numberafter(body, "tokens >");
    }
    if (!r.prompt) {
        Str m  = errormessage(&scratch, body);
        iz  at = findfold(m, " in the messages");
        iz  i  = at;
        for (; i>0 && digit(m[i-1]); i--) {}
        if (at>0 && i<at && i>0 && m[i-1]=='(') {
            Int n = parseint(span(m.data+i, m.data+at));
            r.prompt = n.ok ? n.val : 0;
        }
    }
    r.prompt = r.prompt>0 ? r.prompt : 0;
    r.ctx    = r.ctx>0 ? r.ctx : 0;
    return r;
}

static Str headervalue(Str headers, Str name)
{
    for (Str rest = headers; rest.len;) {
        Cut line = cut(rest, '\n');
        rest = line.tail;
        Cut kv = cut(trim(line.head), ':');
        if (kv.ok && equalfold(trim(kv.head), name)) {
            return trim(kv.tail);
        }
    }
    return {};
}

// "Sun, 06 Nov 1994 08:49:37 GMT" as epoch milliseconds, or -1.
static i64 httpdate(Str s)
{
    static Str const months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    Cut c = cut(s, ',');
    if (!c.ok) {
        return -1;
    }
    Str f[4] = {};
    Str rest = trim(c.tail);
    for (i32 i = 0; i < 4; i++) {
        Cut w = cut(rest, ' ');
        f[i] = w.head;
        rest = trim(w.tail);
    }
    Int day  = parseint(f[0]);
    Int year = parseint(f[2]);
    i32 mon  = 0;
    for (; mon<12 && !equalfold(months[mon], f[1]); mon++) {}
    Str hms = f[3];
    if (!day.ok || !year.ok || mon==12 || hms.len!=8 ||
            day.val<1 || day.val>31 || year.val<1970 || year.val>9999) {
        return -1;  // nor one whose arithmetic would overflow
    }
    Int hh = parseint(takehead(hms, 2));
    Int mm = parseint(Str{hms.data+3, 2});
    Int ss = parseint(Str{hms.data+6, 2});
    if (!hh.ok || !mm.ok || !ss.ok || hh.val>23 || mm.val>59 || ss.val>60) {
        return -1;
    }
    i64 days = epochdays(year.val, mon+1, day.val);
    return ((days*24 + hh.val)*60 + mm.val)*60000 + ss.val*1000;
}

// The wait a response asks for, in milliseconds, or -1 if none: from
// retry-after-ms, then retry-after (seconds or an HTTP date).
static i64 retryafter(Str headers, i64 nowms)
{
    Str ms = headervalue(headers, "retry-after-ms");
    if (ms.len) {
        Float f = parsefloat(ms);
        if (f.ok && f.val>=0 && f.val<1e12) {
            return (i64)f.val;
        }
    }
    Str ra = headervalue(headers, "retry-after");
    if (!ra.len) {
        return -1;
    }
    Float f = parsefloat(ra);
    if (f.ok) {
        return f.val<0 ? -1 : f.val>1e9 ? (i64)1e12 : (i64)(f.val*1000);
    }
    i64 at = httpdate(ra);
    return at<0 ? -1 : at>nowms ? at-nowms : 0;
}

// Backoff before retry n (from 1): min(500 ms * 2^(n-1), 8 s), scaled by
// a factor in [0.75, 1] from rnd.
static i64 backoffms(i32 n, u64 rnd)
{
    i64 base = n>=5 ? 8000 : (i64)500<<(n-1);
    base = base<8000 ? base : 8000;
    f64 u = 0.75 + 0.25*(f64)(rnd>>11)*0x1p-53;
    return (i64)((f64)base * u);
}


// llama.cpp router discovery: GET /v1/models only
//
// Never probe /props, /slots or /metrics without autoload=false: they
// load the model, and the router keeps one model loaded at a time. The
// per-conversation context limit is min(n_ctx_train, n_ctx). n_ctx_train
// (scaled when YaRN or rope scaling is configured) is known only while
// the model is loaded; until then the limit comes from --ctx-size, which
// under --kv-unified is the shared pool and each sequence may use all of
// it, and otherwise is divided among --parallel slots.
//
// Anthropic's listing gives each model's limits outright: the context
// (max_input_tokens) and the output (max_tokens).

struct ModelInfo {
    b32 found;     // the endpoint lists the model
    b32 llamacpp;  // served by llama.cpp (the router or llama-server)
    b32 loaded;
    b32 learned;   // ctx came from a loaded model's metadata
    i64 ctx;       // context limit, 0 if unknown
    i64 trained;   // n_ctx_train, scaled, 0 if unknown
    i32 slots;     // --parallel, the server's total_slots, 0 if unknown
    i64 maxout;    // most output tokens in a response, 0 if unknown
    i32 wire;      // the format it takes, EP_*: Copilot's say (cplisting)
};

static Str argvalue(Json *args, Str name)
{
    for (Json *a = args->child; a; a = a->next) {
        if (jsonstr(a)==name && a->next) {
            return jsonstr(a->next);
        }
    }
    return {};
}

static b32 hasarg(Json *args, Str name)
{
    for (Json *a = args->child; a; a = a->next) {
        if (jsonstr(a) == name) {
            return 1;
        }
    }
    return 0;
}

// Read one model's entry of a /v1/models listing. trained is a cached
// n_ctx_train from an earlier listing, 0 if never seen.
static ModelInfo modelinfo(Json *m, i64 trained)
{
    ModelInfo r = {};
    if (m->type != JSON_OBJECT) {
        return r;
    }
    r.found = 1;
    r.wire  = epkindof(jsonstr(jsonget(m, "wire")));

    i64 maxin  = jsonint(jsonget(m, "max_input_tokens"), 0);
    i64 maxout = jsonint(jsonget(m, "max_tokens"), 0);
    if (maxin > 0) {
        r.ctx     = maxin;  // Anthropic: the server's own word
        r.learned = 1;
        r.maxout  = maxout>0 ? maxout : 0;
        return r;
    }

    Json *status = jsonget(m, "status");
    Json *args   = jsonget(status, "args");
    Str   owner  = jsonstr(jsonget(m, "owned_by"));
    r.llamacpp = owner=="llamacpp" || args->type==JSON_ARRAY;
    r.loaded   = jsonstr(jsonget(status, "value")) == "loaded";
    Int np = parseint(argvalue(args, "--parallel"));
    if (!np.ok) np = parseint(argvalue(args, "-np"));
    r.slots = np.ok && np.val>0 ? (i32)(np.val<1024 ? np.val : 1024) : 0;

    // Rope scaling stretches the trained context
    f64 scale = 1;
    Str kind  = argvalue(args, "--rope-scaling");
    Float rs  = parsefloat(argvalue(args, "--rope-scale"));
    if ((kind=="yarn" || kind=="linear") && rs.ok && rs.val>1) {
        scale = rs.val;
    }

    Json *meta = jsonget(m, "meta");
    i64   nctx = jsonint(jsonget(meta, "n_ctx"), 0);
    i64   ntr  = jsonint(jsonget(meta, "n_ctx_train"), 0);
    if (ntr > 0) {
        trained = (i64)((f64)ntr * scale);
    }
    r.trained = trained;

    if (nctx > 0) {
        r.ctx     = trained>0 && trained<nctx ? trained : nctx;
        r.learned = 1;
        return r;
    }

    Int size = parseint(argvalue(args, "--ctx-size"));
    if (!size.ok) size = parseint(argvalue(args, "-c"));
    if (size.ok && size.val>0) {
        i64 per = size.val;
        if (!hasarg(args, "--kv-unified") && !hasarg(args, "-kvu") &&
                np.ok && np.val>1) {
            per = size.val / np.val;
        }
        r.ctx = trained>0 && trained<per ? trained : per;
    }
    return r;
}

// Read a /v1/models listing for one model, as modelinfo.
static ModelInfo parsemodels(Arena scratch, Str body, Str model, i64 trained)
{
    JsonDoc d = jsonparse(&scratch, body);
    Json   *m = (Json *)&jsonmissing;
    for (Json *e = jsonget(d.root, "data")->child; e; e = e->next) {
        if (jsonstr(jsonget(e, "id")) == model) {
            m = e;
        }
    }
    return modelinfo(m, trained);
}

// The format Copilot serves a model in, by its name, for a listing that
// does not say (as an app GitHub grants only its older models gets):
// Responses for GPT-5 on (but gpt-5-mini), Grok and MAI-Code, else Chat
// Completions, as OpenCode guesses.
static i32 copilotguess(Str id)
{
    if (startswith(id, "gpt-") && !startswith(id, "gpt-5-mini")) {
        Str n = cuthead(id, 4);
        iz  i = 0;
        for (; i<n.len && digit(n[i]); i++) {}
        // Copilot writes gpt-4.1 as gpt-41: a 4x is a gpt-4
        Int v = parseint(takehead(n, i));
        if (v.ok && v.val>=5 && !(i==2 && n[0]=='4')) {
            return EP_RESPONSES;
        }
    }
    return startswith(id, "grok-") || startswith(id, "mai-code-") ? EP_RESPONSES
                                                                    : EP_OPENAI;
}

// Copilot's model listing as parsemodels reads one: each model's prompt
// and output limits (max_input_tokens, max_tokens), and the format it
// takes (wire): Messages if it lists /v1/messages, else Responses if
// /responses, else Chat Completions, or by its name (copilotguess) if
// it lists none. Models its policy turned off are left out. The result
// is in a, temporaries in tmp; the body as it was if it is no listing.
static Str cplisting(Arena *a, Arena tmp, Str body)
{
    Json *d = jsonget(jsonparse(&tmp, body).root, "data");
    if (d->type != JSON_ARRAY) {
        return body;
    }
    Buf     b(a, 256 + body.len/4);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "object", "list");
    putkey(&w, "data");
    putarray(&w);
    for (Json *m = d->child; m; m = m->next) {
        Str id = jsonstr(jsonget(m, "id"));
        if (!id.len || jsonstr(jsonget(jsonget(m, "policy"), "state"))=="disabled") {
            continue;
        }
        Json *lim  = jsonget(jsonget(m, "capabilities"), "limits");
        i64   in   = jsonint(jsonget(lim, "max_prompt_tokens"), 0);
        in = in>0 ? in : jsonint(jsonget(lim, "max_context_window_tokens"), 0);
        i64   out  = jsonint(jsonget(lim, "max_output_tokens"), 0);
        b32   msgs = 0, rs = 0, chat = 0;
        Json *eps  = jsonget(m, "supported_endpoints");
        for (Json *k = eps->child; k; k = k->next) {
            Str p = jsonstr(k);
            msgs |= p=="/v1/messages";
            rs   |= p=="/responses";
            chat |= p=="/chat/completions";
        }
        i32 wire = msgs ? EP_ANTHROPIC : rs ? EP_RESPONSES : chat ? EP_OPENAI
                                                                  : copilotguess(id);
        putobject(&w);
        putstrkey(&w, "id", id);
        putstrkey(&w, "object", "model");
        if (in > 0) {
            putintkey(&w, "max_input_tokens", in);
        }
        if (out > 0) {
            putintkey(&w, "max_tokens", out);
        }
        putstrkey(&w, "wire", epkindname(wire));
        putend(&w);
    }
    putend(&w);
    putend(&w);
    return finish(&b);
}


// Text cycles
//
// A model stuck in a loop repeats an exact unit of text. Over the last
// 4 KiB of a stream, every 128 bytes, look for a unit of up to 1 KiB at
// the very end repeated back to back: a unit of 60 bytes or less must
// repeat 4 times and cover 180 bytes, a longer one 3 times and 1 KiB.

enum : iz {
    CYCLE_TAIL  = 1<<12,
    CYCLE_UNIT  = 1<<10,
    CYCLE_EVERY = 128,
};

struct Cycle {
    u8 buf[CYCLE_TAIL];
    iz len;
    iz since;  // bytes since the last scan
    iz unit;   // the unit found, 0 if none
    iz reps;
};

static b32 cyclescan(Cycle *c)
{
    u8 *s = c->buf;
    iz  n = c->len;
    for (iz unit = 1; unit<=CYCLE_UNIT && unit*3<=n; unit++) {
        b32 small = unit <= 60;
        iz  need  = small ? 4 : 3;
        iz  cover = small ? 180 : 1024;
        iz  reps  = 1;
        while ((reps+1)*unit <= n &&
               !__builtin_memcmp(s+n-unit, s+n-(reps+1)*unit, (uz)unit)) {
            reps++;
        }
        if (reps>=need && reps*unit>=cover) {
            c->unit = unit;
            c->reps = reps;  // all of them, so a cut can keep just one
            return 1;
        }
    }
    return 0;
}

// Feed streamed text. Once a cycle is found, returns how much of the
// text was consumed when it was, else -1.
static iz cyclefeed(Cycle *c, Str text)
{
    for (iz i = 0; i < text.len; i++) {
        if (c->len == CYCLE_TAIL) {
            iz drop = CYCLE_TAIL/2;
            for (iz k = drop; k < CYCLE_TAIL; k++) {
                c->buf[k-drop] = c->buf[k];
            }
            c->len -= drop;
        }
        c->buf[c->len++] = text[i];
        if (++c->since >= CYCLE_EVERY) {
            c->since = 0;
            if (cyclescan(c)) {
                return i + 1;
            }
        }
    }
    return -1;
}


// Unexpected stops
//
// A model sometimes ends its turn with a promise instead of the work,
// "Let me run the tests now." and no tool call. A final response is
// taken to announce work it never did when its text ends with a colon,
// or when its last sentence holds one of stopphrases, unless it also
// holds one of stopexcepts or is a question. Words match whole, in any
// ASCII case, with a typographic apostrophe taken as a plain one. The
// lists are data: a phrase missing here only lets a turn end early, as
// before, while one too eager costs a needless reminder, so the
// exceptions err toward letting a turn end.

static Str const stopphrases[] = {
    "let me", "let's",
    "i'll now", "i will now", "now i'll", "now i will",
    "next, i'll", "next i'll", "next, i will", "next i will", "i'll next",
    "i'm going to", "i am going to", "i'm about to",
    "i'll start", "i'll begin", "i'll proceed", "i will proceed",
    "i'll go ahead", "i'll continue", "i will continue", "proceeding to",
    "i'll run", "i will run", "i'll check", "i will check",
    "i'll look", "i'll read", "i'll write", "i'll create", "i'll add",
    "i'll update", "i'll fix", "i'll implement", "i'll edit",
    "i'll make", "i'll try", "i'll test", "i'll verify",
};

static Str const stopexcepts[] = {
    "let me know", "if", "unless", "when you", "once you", "would you",
    "want me to", "shall i", "should i", "do you want", "feel free",
};

// Whether a lowercase phrase occurs in s with word boundaries around it.
static b32 hasphrase(Str s, Str phrase)
{
    for (iz i = 0; i+phrase.len <= s.len; i++) {
        if (Str{s.data+i, phrase.len} != phrase) {
            continue;
        }
        iz  e      = i + phrase.len;
        b32 before = i==0 || (!alnum(s[i-1]) && s[i-1]!='\'');
        b32 after  = e==s.len || !alnum(s[e]);
        if (before && after) {
            return 1;
        }
    }
    return 0;
}

static b32 announces(Str text)
{
    Str t = trim(text);
    if (!t.len) {
        return 0;
    } else if (t[t.len-1] == ':') {
        return 1;
    }

    // Back over the closing punctuation and markup of the last sentence,
    // then to the end of the one before: a terminator followed by a
    // blank, so that "main.c" stays whole
    iz end = t.len;
    for (; end > 0; end--) {
        u8 c = t[end-1];
        if (c == '?') {
            return 0;  // a question for the user
        } else if (c!='.' && c!='!' && c!='*' && c!='_' && c!='`' &&
                   c!=')' && c!='"' && c!='\'' && !whitespace(c)) {
            break;
        }
    }
    iz beg = end;
    for (; beg > 0; beg--) {
        u8 c = t[beg-1];
        if (c=='\n' || ((c=='.' || c=='!' || c=='?') && beg<end &&
                        whitespace(t[beg]))) {
            break;
        }
    }

    // Lowercase, with U+2019 as an apostrophe, the last 512 bytes at most
    u8 buf[512];
    iz len = 0;
    iz i   = end-beg>countof(buf) ? end-countof(buf) : beg;
    for (; i<end && len<countof(buf); i++) {
        if (i+2<end && t[i]==0xe2 && t[i+1]==0x80 && t[i+2]==0x99) {
            buf[len++] = '\'';
            i += 2;
        } else {
            buf[len++] = lowercase(t[i]);
        }
    }
    Str last = {buf, len};
    for (iz k = 0; k < countof(stopexcepts); k++) {
        if (hasphrase(last, stopexcepts[k])) {
            return 0;
        }
    }
    for (iz k = 0; k < countof(stopphrases); k++) {
        if (hasphrase(last, stopphrases[k])) {
            return 1;
        }
    }
    return 0;
}
