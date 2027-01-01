// Thin engines: model calls relayed through the computers connected
//
// An engine whose own configuration defines no endpoint (cfgthin) is
// thin: it uses the models of the computers connected to it, which
// offer their settings (relay.offer) but never their URLs or keys. Each
// offer becomes a layer of the configuration under the user's file
// (cfgload), its endpoints at relay://NAME (relay+KIND://NAME for kinds
// other than openai), and a request to one of those goes to a computer
// offering it as a relay record, which that computer makes with its own
// key and answers part by part (relay.data). Records arrive for it just
// as os_http's do, so a session cannot tell, but for its new failures:
// lost, when the computer goes or a hop overflows, and nobase.
//
// A session's turn body goes as a delta against its last one to the same
// computer (delta.cpp), deflated when that is smaller, as do the bodies
// of llama.cpp's control calls and listings, which go whole. Parts of at
// most RELAY_PART go one at a time, as the host makes room for each
// (relay.more), so that a slow link slows a call rather than fails it.
//
// The serving side is any engine: relay.call is a thin engine's call,
// passed on by its client, which this engine makes at one of its own
// endpoints as its own sessions' calls are made, admitted in their line,
// and answers with relay.data records, held back while its client's
// inbox is too full for them (mailroom).
//
// A thin engine whose [web] search is not set searches the same way,
// through a computer that offers to: a call to the path "search" with
// the query, which that computer runs with its own [web] settings and
// answers with the tool's result, as JSON, for the agent to read. One
// with no [web] at all reads web pages through a computer whose [web]
// fetch is on: a call to the path "fetch" with the URL, which that
// computer checks by its own address rules and GETs, its response
// coming back as the thin engine's own GET's would, redirects and all
// for the thin engine to judge.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    RELAY_PART    = 512 << 10,  // decoded bytes per part, either way
    RELAY_PEERS   = 8,          // offers kept
    RELAY_LAYER   = 256 << 10,  // an offer's text as a layer
    RELAY_HOLD    = 8 << 20,    // a served call's output held back
    RELAY_MODELS  = 4096,       // model ids an endpoint offers
    RELAY_RETRY   = 5,          // ms between tries while held back
    RELAY_PLUGS   = 64,         // plugins an offer delivers
    RELAY_PLUGBYTES = 1 << 20,  // and bytes of their manifests and configs
    RELAY_MCPS    = 64,         // MCP servers an offer gives
};

static iz relaybodymax()
{
    return (iz)(sizeof(void *)==8 ? 64 : 32) << 20;
}

static iz relaybasemax()  // bytes of bases kept, each side
{
    return (iz)(sizeof(void *)==8 ? 64 : 16) << 20;
}

struct RelayEp {
    Str        name;
    i32        kind;    // EP_*
    Slice<Str> models;  // as its listing gave them, none for any
    b32        inlines; // it passes on anbeta, for tools defined inline
    b32        warm;    // a builtin endpoint's model prefills ahead (REQ_WARM)
};

// An MCP server a computer offers (relaymcpput), which its layer defines
// at relay://mcp/NAME: whether that computer trusts it, which a layer
// cannot say (cfgownonly), as only the user's own file may.
struct RelayMcp {
    Str name;
    b32 trust;
};

// A connected computer's offer, kept after it goes, so that the sessions
// it relayed for keep their settings until another offers them.
struct RelayPeer {
    RelayPeer     *next;
    Region        *mem;      // its offer's, replaced whole by the next
    i64            peer;     // the host's number for the client
    i64            seq;      // offers before it: the newest wins
    Str            machine;  // at most 63 bytes, of [A-Za-z0-9._-]
    Str            layer;    // its configuration layer, INI
    u8             layername[80];  // "relayed from MACHINE", for cfg->layers
    Slice<RelayEp> eps;
    b32            search;   // it runs web searches ([web] search)
    b32            fetch;    // it reads web pages ([web] fetch)
    Slice<Skill>   skills;   // its user's own that it shares, with no files
    Slice<CfgGift> plugs;    // the plugins it delivers (see "Delivered plugins")
    Slice<RelayMcp> mcp;     // its MCP servers, which it serves (relaymcp)
    u64            plugsum;  // of all they are, to compare offers by
    Str            own;      // relays only sessions made with this token
    i32            sbrank;   // its [sandbox] mode, by strictness (sbmodes)
    i32            sbnet;    // its [sandbox] network (SBNET_*)
    b32            away;     // no stream now: chosen by none
    b32            gone;
};

// A body kept as the base of the next one's delta: the thin side's last
// turn body for a session, with the computer it went to; the serving
// side's last for a session of an origin.
struct RelayBase {
    RelayBase *next;
    Region    *mem;
    Str        key;
    i64        peer;
    u64        hash;
    Str        body;
    i64        used;   // when last used: the least recent goes first
};

// A thin engine's relayed call.
struct RelayCall {
    RelayCall *next;
    Region    *mem;
    u64        id;       // its records', the relay record's rid
    i64        peer;
    Str        sid;      // the session's, null if none
    Str        endpoint;
    Str        path;     // after the endpoint's URL, as "v1/messages"
    Str        method;
    Str        accept;
    Str        beta;     // its anthropic-beta header, if any
    Str        model;
    i32        readms;
    i32        kind;     // its endpoint's, EP_*
    CpHint     hint;     // a copilot endpoint's request, what it is
    b32        keep;     // a turn body, the base of the next
    u64        base;     // the base's hash, with data a delta, else 0
    iz         len;      // of the body
    iz         size;     // of the ops, or the body sent whole
    iz         zlen;     // deflated, 0 if not
    Str        data;     // what the parts carry
    i32        parts;
    i32        sent;     // parts emitted
    i32        room;     // parts the host made room for, the first included
    b32        tell;     // its computer is to hear that it was cancelled
    i32        err;      // with failing, the HTTP_DONE it ends with
    Str        why;      // in whybuf
    u8         whybuf[256];
    b32        failing;
    b32        ended;    // its HTTP_DONE was delivered
    b32        freed;    // and its handle freed: it goes
};

// A call made for a thin engine.
struct RelayServe {
    RelayServe *next;
    Region     *mem;
    Arena       arena;
    i64         cid;      // the client's number for it
    Str         origin;   // the client's name for the thin engine
    HostLink   *far;      // or the link it came by (hostlink.cpp)
    b32         dropped;  // whose end is gone: nothing more is sent
    Str         session;
    Endpoint    ep;
    b32         authwait;  // for a signed-in endpoint's refresh (epauth)
    b32         authtried; // once: then sent as it is
    CpHint      hint;      // a copilot endpoint's request, as the thin
                           // engine says, else empty
    Str         path;
    Str         method;
    Str         accept;
    Str         beta;    // anbeta or none: what the far side's said
    Str         model;
    i32         readms;
    b32         keep;
    u64         base;
    iz          len;
    iz          size;
    iz          zlen;
    i32         parts;
    i32         got;
    Buf         data;     // the parts so far
    Str         body;
    b32         admits;   // waits its turn at the endpoint (admission)
    AdmPoint   *point;
    i32         slot;     // SLOT_*
    Str         slotmodel;
    u64         admid;
    i32         admepoch;
    i32         qpos;     // its place as last told, and the line's length
    i32         qlen;
    b32         go;       // admitted: send at the next pass
    Http       *http;
    RelayCall  *rc;       // instead, to this computer's window (builtin)
    u64         httpid;
    i32         status;
    Buf         errbody;  // an error's first bytes, for the KV-full check
    // What waits to be sent back, in this order
    b32         queued;
    b32         sent;
    b32         head;
    Str         headers;
    u8         *hold;     // body bytes, RELAY_HOLD
    iz          held;
    b32         done;
    Str         err;      // done's, "ok" or another
    Str         text;
    b32         finished; // done was sent: it goes once its request has
    b32         search;   // a web search, run with this engine's [web]
    b32         fetch;    // a page's GET, if this engine's [web] reads them
    WebRun     *web;      // which runs now
    b32         skill;    // skill/NAME: one of the user's own skills
    b32         invoked;  // the window vouches: the user's own /NAME
    i64         webby;    // until this deadline (ticks)
    b32         plugmod;  // plugin/NAME/SHA: a delivered plugin's module
    b32         plughttp; // plugin/NAME/http: a delivered plugin's request,
    Slice<Str>  secrets;  //   its response without these, its secrets,
    iz          pend;     //   hold's last bytes kept where one may begin
    b32         mcp;      // mcp/NAME: a message to an MCP server here
    McpServer  *mcpsrv;   //   which runs it, once known
    b32         mcpwait;  //   until it is ready (relaymcpwake)
    u64         serial;   //   its pending call's (McpPending.serve)
    i64         mcprpc;   //   that call's id at the server
    Str         mcpid;    //   the thin engine's id, raw JSON
    Str         mcpmethod;
    Str         mcpparams;
    i64         mcpby;    //   its deadline (ticks), for a call
};

struct Relay {
    iz          part;     // RELAY_PART, smaller for a test (newengine)
    u64         serial;   // the last RelayServe.serial
    RelayPeer  *peers;
    i64         seq;
    RelayCall  *calls;    // in order of starting
    RelayServe *serves;
    RelayBase  *bases;    // both sides', apart by key
    iz          basebytes;
    i64         baseuse;
    b32         held;     // records wait for room in the out mailbox
    b32         farheld;  // or in a hostlink's
    CfgLayer    layers[RELAY_PEERS];
    CfgGift     gifts[RELAY_PEERS*RELAY_PLUGS];  // for cfg->gifts, one per name
};


// Parts are smaller with PROSPERO_TEST_RELAY_PART, a test hook.
static Relay *newrelay(Os *os, Arena *perm)
{
    Relay *r    = alloc<Relay>(perm);
    Int    part = parseint(os_getenv(os, perm, "PROSPERO_TEST_RELAY_PART"));
    r->part = part.ok && part.val>=64 && part.val<RELAY_PART ? (iz)part.val : (iz)RELAY_PART;
    return r;
}


// Peers and offers

static b32  relaymcpoffered(Engine *, Str name);
static void relaymcpgone(Engine *, Arena, RelayPeer *);

static RelayPeer *relaypeerbynum(Engine *e, i64 peer)
{
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (p->peer == peer) {
            return p;
        }
    }
    return 0;
}

// A machine's name as a thin engine shows it: [A-Za-z0-9._-] kept, at
// most 63 bytes, since live builds within a small fixed buffer.
static Str relaymachine(Arena *a, Str s)
{
    Buf b(a, 64);
    for (iz i = 0; i<s.len && b.len<63; i++) {
        u8 c = s[i];
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || digit(c) ||
                c=='.' || c=='_' || c=='-') {
            putbyte(&b, c);
        }
    }
    return b.len ? finish(&b) : Str("another computer");
}

// A skill's description as an offer gives it, as the agent may read
// it: on one line, of valid UTF-8 without control characters, at most
// SKILL_DESC bytes (skillcut).
static Str relayskilldesc(Arena *a, Str s)
{
    Buf b(a, s.len<SKILL_DESC ? s.len : (iz)SKILL_DESC);
    for (iz i = 0; i < s.len && b.len<4*SKILL_DESC;) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        if (c==-1 || (c>=0xd800 && c<=0xdfff) || c==0x7f) {
            continue;
        } else if (c < 0x20) {
            putbyte(&b, ' ');
        } else {
            print(&b, Str(s.data+at, i-at));
        }
    }
    return skillcut(a, skilloneline(a, finish(&b)), SKILL_DESC);
}

// A value as an offer's layer may carry it: printable, on one line.
static b32 relayvalue(Str v)
{
    if (v.len > 1024) {
        return 0;
    }
    for (iz i = 0; i < v.len; i++) {
        if (v[i]<0x20 && v[i]!='\t') {
            return 0;
        }
    }
    return 1;
}

// A model's name as a section header may hold it.
static b32 relaymodelname(Str name)
{
    b32 ok = name.len && name.len<=200;
    for (iz i = 0; ok && i < name.len; i++) {
        u8 c = name[i];
        ok = c>0x20 && c!=0x7f && c!='[' && c!=']' && c!='"' && c!=';' &&
             c!='#';
    }
    return ok;
}

// A [model] key an offer may set: the schema's, but like (flattened
// already) and max_concurrent (the serving engine's), and template.NAME.
static b32 relaymodelkey(Str key)
{
    if (key=="like" || key=="max_concurrent") {
        return 0;
    } else if (cfgtemplatename(key).len) {
        b32 ok = key.len <= 128;
        for (iz i = 0; ok && i < key.len; i++) {
            u8 c = key[i];
            ok = (c>='a' && c<='z') || (c>='A' && c<='Z') || digit(c) ||
                 c=='.' || c=='_' || c=='-';
        }
        return ok;
    }
    CfgKey *k = cfgkey("model", key);
    return k && !cfgfamily(k);
}

// A hostlink's token (farlink): the sessions it made, which alone its
// offer is for (own), know it from their new {task}.
static b32 relaytoken(Str s)
{
    b32 ok = s.len>0 && s.len<=32;
    for (iz i = 0; ok && i < s.len; i++) {
        ok = digit(s[i]) || (s[i]>='a' && s[i]<='f');
    }
    return ok;
}

static Str const relayepkeys[] = {
    "first_byte_timeout", "idle_timeout", "progress_timeout",
    "slow_retry", "slow_retry_budget",
};

// A time as an offer gives a plugin's, in microseconds: within a day,
// else dflt.
static i64 relayplugtime(Json *v, i64 dflt)
{
    i64 t = jsonint(v, 0);
    return t>0 && t<=(i64)86400*1000000 ? t : dflt;
}

// The names of skills in an offer, those a skill may have.
static Slice<Str> relayskillnames(Arena *a, Json *list)
{
    Slice<Str> r = {};
    for (Json *k = list->child; k && r.len<CFG_PLUGSKILLS; k = k->next) {
        Str name = jsonstr(k);
        if (skillname(name)) {
            r = push(a, r, clone(a, name));
        }
    }
    return r;
}

// The plugins an offer delivers (relayofferput's), into p: each once by
// name in any case, a name a module's file could have, and with what is
// unsound left out, as a configuration would have it, apart from what
// they hold for the user's own (relaywon). A sum of them all, to tell
// whether an offer changed them.
static void relayparseplugs(RelayPeer *p, Arena *a, Json *list)
{
    iz  bytes = 0;
    Buf sum(a, 1024);
    for (Json *x = list->child; x && p->plugs.len<RELAY_PLUGS; x = x->next) {
        Str  name = jsonstr(jsonget(x, "name"));
        Str  sha  = jsonstr(jsonget(x, "sha256"));
        Str  bad  = jsonstr(jsonget(x, "problem"));
        Str  man  = jsonstr(jsonget(x, "manifest"));
        i64  size = jsonint(jsonget(x, "size"), -1);
        Json *cfg = jsonget(x, "config");
        b32  dup  = 0;
        for (iz i = 0; i < p->plugs.len; i++) {
            dup |= equalfold(p->plugs[i].name, name);
        }
        b32 hex = sha.len == 64;
        for (iz i = 0; hex && i < sha.len; i++) {
            hex = digit(sha[i]) || (sha[i]>='a' && sha[i]<='f');
        }
        b32 sound = bad.len ? relayvalue(bad) && bad.len<=512
                            : hex && size>0 && size<=PLUG_GIFTMAX;
        b32 none  = cfg->type==JSON_MISSING || cfg->type==JSON_NULL;
        if (!cfgplugname(name) || dup || !sound || man.len>CFG_MANIFESTMAX ||
                (cfg->type!=JSON_OBJECT && !none)) {
            continue;
        }
        bytes += man.len + cfg->raw.len;
        if (bytes > RELAY_PLUGBYTES) {
            break;
        }

        CfgGift g = {};
        g.name     = clone(a, name);
        g.from     = p->machine;
        g.problem  = bad.len ? clone(a, bad) : Str{};
        g.sha      = bad.len ? Str{} : clone(a, sha);
        g.size     = bad.len ? 0 : size;
        g.manifest = man.len ? clone(a, man) : Str{};
        g.judge    = jsonflag(jsonget(x, "judge"), 0);
        g.observe  = jsonflag(jsonget(x, "observe"), 0);
        g.net      = jsonflag(jsonget(x, "net"), 0);
        g.named    = jsonstr(jsonget(x, "offer")) == "roles";  // none: older
        {
            // Settings as init takes them: strings, by keys an INI file
            // can hold, each once
            Buf     cb(a, 64 + cfg->raw.len);
            JsonOut w = {&cb};
            putobject(&w);
            for (Json *k = cfg->child; k; k = k->next) {
                b32 seen = 0;
                for (Json *q = cfg->child; q!=k; q = q->next) {
                    seen |= q->key == k->key;
                }
                if (!seen && k->type==JSON_STRING && iniword(k->key, 1) && k->key.len<=128) {
                    putstrkey(&w, k->key, k->str);
                }
            }
            putend(&w);
            g.config = finish(&cb);
        }
        for (Json *k = jsonget(x, "secrets")->child; k && g.secrets.len<PLUG_SECRETS; k = k->next) {
            Str key = jsonstr(k);
            if (iniword(key, 1) && key.len<=128) {
                g.secrets = push(a, g.secrets, clone(a, key));
            }
        }
        for (Json *h = jsonget(x, "hosts")->child; h && g.hosts.len<CFG_PLUGHOSTS; h = h->next) {
            Str host = trim(jsonstr(h));
            if (host.len && host.len<=256 && relayvalue(host) && !cut(host, ';').ok) {
                g.hosts = push(a, g.hosts, clone(a, host));
            }
        }
        g.skoff    = relayskillnames(a, jsonget(x, "skills_off"));
        g.skhidden = relayskillnames(a, jsonget(x, "skills_hidden"));
        i64 fuel  = jsonint(jsonget(x, "fuel"), 0);
        i64 mem   = jsonint(jsonget(x, "memory"), 0);
        g.fuel    = fuel>0 && fuel<=(i64)1e15 ? fuel : 10*1000000;
        g.timeout = relayplugtime(jsonget(x, "timeout"), 10*(i64)1000000);
        g.tooltimeout = relayplugtime(jsonget(x, "tool_timeout"), 120*(i64)1000000);
        g.memory  = mem>=(1<<16) && mem<=((i64)4096<<20) ? mem : 0;  // unset
        p->plugs  = push(a, p->plugs, g);

        print(&sum, g.name);
        putbyte(&sum, 0);
        print(&sum, g.sha);
        putbyte(&sum, 0);
        print(&sum, g.size);
        putbyte(&sum, 0);
        print(&sum, g.problem);
        putbyte(&sum, 0);
        print(&sum, (i64)hash(g.manifest));
        print(&sum, (i64)(g.judge | g.observe<<1 | g.net<<2 | g.named<<3));
        putbyte(&sum, 0);
        print(&sum, g.config);
        for (iz i = 0; i < g.secrets.len; i++) {
            putbyte(&sum, 0);  // no name holds one
            putbyte(&sum, 's');
            print(&sum, g.secrets[i]);
        }
        for (iz i = 0; i < g.hosts.len; i++) {
            putbyte(&sum, 0);
            putbyte(&sum, 'h');
            print(&sum, g.hosts[i]);
        }
        for (iz i = 0; i < g.skoff.len; i++) {
            putbyte(&sum, 0);
            putbyte(&sum, 'o');
            print(&sum, g.skoff[i]);
        }
        for (iz i = 0; i < g.skhidden.len; i++) {
            putbyte(&sum, 0);
            putbyte(&sum, 'u');
            print(&sum, g.skhidden[i]);
        }
        putbyte(&sum, 0);
        print(&sum, g.fuel);
        putbyte(&sum, ' ');
        print(&sum, g.timeout);
        putbyte(&sum, ' ');
        print(&sum, g.tooltimeout);
        putbyte(&sum, ' ');
        print(&sum, g.memory);
        putbyte(&sum, '\n');
    }
    p->plugsum = hash(finish(&sum));
}

// An offer (the offer command's) as a configuration layer, with what
// choosing a computer needs, in a. Anything unsound is left out.
static void relayparse(RelayPeer *p, Arena *a, Json *o)
{
    p->machine = relaymachine(a, jsonstr(jsonget(o, "machine")));
    p->search  = jsonflag(jsonget(o, "search"), 0);
    p->fetch   = jsonflag(jsonget(o, "fetch"), 0);
    p->sbrank  = sbrankof(jsonstr(jsonget(o, "sandbox")));
    p->sbnet   = sbnetof(jsonstr(jsonget(o, "network")));  // none: older
    Str own    = jsonstr(jsonget(o, "own"));
    p->own     = relaytoken(own) ? clone(a, own) : Str{};

    Buf b(a, 4096);
    print(&b, "# relayed from ");
    print(&b, p->machine);
    putbyte(&b, '\n');
    Str dep = jsonstr(jsonget(o, "endpoint"));
    Str dmo = jsonstr(jsonget(o, "model"));

    Buf eps(a, 1024);
    for (Json *x = jsonget(o, "endpoints")->child; x; x = x->next) {
        Str  name = jsonstr(jsonget(x, "name"));
        Str  kn   = jsonstr(jsonget(x, "kind"));
        i32  kind = epkindof(kn);
        b32  dup  = 0;
        for (iz i = 0; i < p->eps.len; i++) {
            dup |= p->eps[i].name == name;
        }
        if (!relayname(name) || dup || (kn.len && epkindname(kind)!=kn)) {
            continue;  // a kind not known here is not usable
        }
        RelayEp ep = {};
        ep.name = clone(a, name);
        ep.kind = kind;
        i32 n = 0;
        for (Json *m = jsonget(x, "models")->child; m && n<RELAY_MODELS; m = m->next) {
            Str id = jsonstr(m);
            if (id.len && id.len<=256 && relayvalue(id)) {
                ep.models = push(a, ep.models, clone(a, id));
                n++;
            }
        }
        for (Json *m = jsonget(x, "betas")->child; m; m = m->next) {
            ep.inlines |= jsonstr(m) == anbeta;
        }
        ep.warm = kind==EP_BUILTIN && jsonflag(jsonget(x, "warm"), 0);
        p->eps = push(a, p->eps, ep);

        print(&eps, "[endpoint ");
        print(&eps, name);
        print(&eps, "]\nurl = ");
        print(&eps, relayurlof(a, kind, name));
        print(&eps, "\nkind = ");
        print(&eps, epkindname(kind));
        putbyte(&eps, '\n');
        for (iz i = 0; i < countof(relayepkeys); i++) {
            Str v = trim(jsonstr(jsonget(x, relayepkeys[i])));
            if (v.len && relayvalue(v)) {
                print(&eps, relayepkeys[i]);
                print(&eps, " = ");
                print(&eps, v);
                putbyte(&eps, '\n');
            }
        }
    }

    // The defaults first, as the top level must be
    for (iz i = 0; i < p->eps.len; i++) {
        if (p->eps[i].name == dep) {
            print(&b, "endpoint = ");
            print(&b, dep);
            putbyte(&b, '\n');
        }
    }
    if (dmo.len && relayvalue(dmo) && !cut(dmo, '"').ok) {
        print(&b, "model = ");
        print(&b, dmo);
        putbyte(&b, '\n');
    }
    print(&b, finish(&eps));

    for (Json *x = jsonget(o, "models")->child; x; x = x->next) {
        Str name = jsonstr(jsonget(x, "name"));
        if (!relaymodelname(name) || b.len>RELAY_LAYER) {
            continue;
        }
        print(&b, "[model ");
        print(&b, name);
        print(&b, "]\n");
        for (Json *k = jsonget(x, "settings")->child; k; k = k->next) {
            Str v = jsonstr(k);
            if (relaymodelkey(k->key) && relayvalue(v)) {
                print(&b, k->key);
                print(&b, " = ");
                print(&b, v);
                putbyte(&b, '\n');
            }
        }
    }
    // Its MCP servers, each once, as sections of the layer whose calls go
    // to relay://mcp/NAME, its timeouts 15 s longer, so that the
    // computer's own, with its reason, comes first
    for (Json *x = jsonget(o, "mcp")->child; x && p->mcp.len<RELAY_MCPS; x = x->next) {
        Str name = jsonstr(jsonget(x, "name"));
        b32 dup  = 0;
        for (iz i = 0; i < p->mcp.len; i++) {
            dup |= p->mcp[i].name == name;
        }
        if (!relayname(name) || dup) {
            continue;
        }
        Str desc = relayskilldesc(a, jsonstr(jsonget(x, "description")));
        i64 to   = jsonint(jsonget(x, "timeout"), 0);
        i64 st   = jsonint(jsonget(x, "startup_timeout"), 0);
        Buf one(a, 256 + 2*desc.len);
        print(&one, "[mcp ");
        print(&one, name);
        print(&one, "]\nurl = relay://mcp/");
        print(&one, name);
        putbyte(&one, '\n');
        if (desc.len && relayvalue(desc)) {
            print(&one, "description = ");
            printinivalue(&one, desc);
            putbyte(&one, '\n');
        }
        if (jsonflag(jsonget(x, "lazy"), 0)) {
            print(&one, "lazy = yes\n");
        }
        if (to>0 && to<=(i64)30*86400) {
            print(&one, "timeout = ");
            print(&one, to + 15);
            putbyte(&one, '\n');
        }
        if (st>0 && st<=(i64)86400) {
            print(&one, "startup_timeout = ");
            print(&one, st + 15);
            putbyte(&one, '\n');
        }
        if (jsonflag(jsonget(x, "trust"), 0)) {
            print(&one, "# trusted there\n");  // a change of trust changes the layer
        }
        Str sec = finish(&one);
        if (b.len+sec.len > RELAY_LAYER) {
            break;  // the endpoints and models first
        }
        print(&b, sec);
        RelayMcp m = {};
        m.name  = clone(a, name);
        m.trust = jsonflag(jsonget(x, "trust"), 0);
        p->mcp  = push(a, p->mcp, m);
    }

    p->layer = finish(&b);
    if (p->layer.len > RELAY_LAYER) {
        p->layer = {};  // too much to take: offers nothing
        p->eps   = {};
        p->mcp   = {};
    }

    // Skills by name, each once, never prospero, which this engine has
    for (Json *x = jsonget(o, "skills")->child; x && p->skills.len<SKILL_MAX; x = x->next) {
        Str name = jsonstr(jsonget(x, "name"));
        if (!skillname(name) || name==skillbuiltin || skillbyname(p->skills, name)) {
            continue;
        }
        Skill k = {};
        k.name   = clone(a, name);
        k.desc   = relayskilldesc(a, jsonstr(jsonget(x, "description")));
        k.hidden = jsonflag(jsonget(x, "hidden"), 0);
        p->skills = push(a, p->skills, k);
    }
    relayparseplugs(p, a, jsonget(o, "plugins"));
}

// Point the configuration's layers at the offers as they are now,
// oldest first, so that the newest definitions win, under the user's
// file. The layers stay, for every later load (the file changed, a URL
// fetched), so this runs whenever an offer is replaced or forgotten.
static void relaylayers(Engine *e)
{
    Relay *r = e->relay;
    i32    n = 0;
    for (i64 last = 0;;) {
        RelayPeer *next = 0;
        for (RelayPeer *p = r->peers; p; p = p->next) {
            if (p->seq>last && (!next || p->seq<next->seq)) {
                next = p;
            }
        }
        if (!next) {
            break;
        }
        last = next->seq;
        if (next->layer.len) {
            Str pre  = "relayed from ";
            iz  room = countof(next->layername) - pre.len;
            Str m    = next->machine.len<=room ? next->machine : takehead(next->machine, room);
            copybytes(next->layername, pre.data, pre.len);
            copybytes(next->layername+pre.len, m.data, m.len);
            r->layers[n].name = Str{next->layername, pre.len+m.len};
            r->layers[n].text = next->layer;
            n++;
        }
    }
    e->cfg->layers = {r->layers, n};

    // The plugins they deliver, one per name in any case: of those
    // connected now, the computer that offered it first, else of all,
    // so that offering again changes nothing
    i32 ng = 0;
    for (RelayPeer *p = r->peers; p; p = p->next) {
        for (iz i = 0; i < p->plugs.len; i++) {
            CfgGift *g = &p->plugs[i];
            i32      k = 0;
            for (; k<ng && !equalfold(r->gifts[k].name, g->name); k++) {}
            if (k==ng && ng<(i32)countof(r->gifts)) {
                r->gifts[ng++] = *g;
            } else if (k < ng) {
                RelayPeer *q = relaypeerbynum(e, r->gifts[k].peer);
                b32 better = q->gone!=p->gone ? q->gone : g->since<r->gifts[k].since;
                r->gifts[k] = better ? *g : r->gifts[k];
            }
        }
    }
    e->cfg->gifts = {r->gifts, ng};
}

// Load the configuration again with the offers as they are now.
static void relayload(Engine *e, Arena scratch)
{
    relaylayers(e);
    cfgload(e->cfg, scratch);
    cfgapply(e, scratch);
}

static void relaywake(Engine *e, Arena scratch)
{
    for (Session *s = e->sessions; s; s = s->next) {
        if (s->state == S_RELAY) {
            proceed(s, scratch);
        }
    }
}

static void relayreply(Engine *e, Arena scratch, i64 id, b32 thin)
{
    Buf   b(&scratch, 256);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putintkey(&w.json, "thin", thin);
    emit(e, evend(&w));
}

static void relayfailpeer(Engine *e, RelayPeer *p, Str why);

// The strictest [sandbox] mode, by rank (sbmodes), that the computers
// connected now offer, away or not, the newest of equals, and its
// machine. A thin engine with no mode of its own takes it (sandboxmode).
static i32 relaysbrank(Engine *e, Str *machine)
{
    RelayPeer *best = 0;
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (!p->gone && p->sbrank && (!best || p->sbrank>best->sbrank ||
                                      (p->sbrank==best->sbrank && p->seq>best->seq))) {
            best = p;
        }
    }
    if (machine) {
        *machine = best ? best->machine : Str{};
    }
    return best ? best->sbrank : 0;
}

// The latest of those computers whose own [sandbox] network denies all
// of net, else one that may be gone since (hadby), whose is had, if that
// does. is gets what it has, or full if none does.
static Str relaynetby(Engine *e, i32 had, Str hadby, i32 net, i32 *is)
{
    RelayPeer *best = 0;
    for (RelayPeer *p = e->relay ? e->relay->peers : 0; p; p = p->next) {
        if (!p->gone && (p->sbnet&net)==net && (!best || p->seq>best->seq)) {
            best = p;
        }
    }
    *is = best ? best->sbnet : (had&net)==net ? had : (i32)SBNET_FULL;
    return best ? best->machine : *is ? hadby : Str{};
}

// All that the networks of those computers deny, with that of one gone
// since. who, in a, gets the one it comes from, or if it takes two, both,
// each with its own.
static i32 relaysbnet(Engine *e, i32 had, Str hadby, Arena *a, Str *who)
{
    i32 r = had;
    for (RelayPeer *p = e->relay ? e->relay->peers : 0; p; p = p->next) {
        r |= p->gone ? 0 : p->sbnet;
    }
    if (!who || !r) {
        return r;
    }
    i32 is = 0;
    *who = relaynetby(e, had, hadby, r, &is);
    if (is != r) {
        Buf b(a, 128);
        for (i32 bit = SBNET_EXTERNAL; bit <= SBNET_LOCALHOST; bit++) {
            print(&b, bit==SBNET_EXTERNAL ? Str{} : Str(" and "));
            print(&b, relaynetby(e, had, hadby, bit, &is));
            print(&b, " (");
            print(&b, sbnetnames[is]);
            print(&b, ")");
        }
        *who = finish(&b);
    }
    return r;
}

// What of the relayed sandbox was last told, as sbrelayed keeps it.
static i32 relaysbnow(Engine *e)
{
    return relaysbrank(e, 0) + 4*relaysbnet(e, 0, {}, 0, 0);
}

// Tell the window of a change to the relayed [sandbox] mode, which its
// Permissions pane and shell picker show: a config event, as cfgapply's.
static void relaysbtell(Engine *e, Arena scratch)
{
    Buf   b(&scratch, 128);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_CONFIG);
    putintkey(&w.json, "rev", e->cfg->rev);
    emit(e, evend(&w));
}

// After the computers changed: told if the relayed mode or network did.
static void relaysbcheck(Engine *e, Arena scratch)
{
    i32 r = relaysbnow(e);
    if (r != e->sbrelayed) {
        e->sbrelayed = r;
        relaysbtell(e, scratch);
    }
}

// A computer is connected, perhaps again: the plugins it delivers go on
// with their own work, whose requests failed without it.
static void relayserveagain(Engine *e, i64 peer)
{
    for (Plugin *p = e->plugins; p; p = p->next) {
        CfgPlug *cp = cfgplug(e->cfg, p->name);
        if (cp && cp->gift && cp->gift->peer==peer) {
            plugserveagain(p);
        }
    }
}

// relay.offer {peer, offer}: a client's offer, the host's peer number
// stamped on it, kept in place of its last. The reply's thin says
// whether this engine uses offers at all.
static void relayoffer(Engine *e, Arena scratch, i64 id, Json *j)
{
    Relay *r    = e->relay;
    i64    peer = jsonint(jsonget(j, "peer"), 0);
    Json  *o    = jsonget(j, "offer");
    if (peer<=0 || o->type!=JSON_OBJECT) {
        reply(e, scratch, id, 0, "relay.offer takes a peer and an offer", {});
        return;
    }
    Region *mem = os_reserve(e->os, (iz)8<<20);
    if (!mem) {
        reply(e, scratch, id, 0, "out of memory", {});
        return;
    }
    RelayPeer *p   = relaypeerbynum(e, peer);
    Arena      a   = newarena(mem);
    RelayPeer  got = {};
    relayparse(&got, &a, o);
    for (iz i = 0; i < got.plugs.len; i++) {
        // Each kept by its hash, and first offered when it was, if this
        // computer offered it before
        CfgGift *g = &got.plugs[i];
        g->peer  = peer;
        g->since = r->seq + 1;
        for (iz j = 0; p && j < p->plugs.len; j++) {
            if (equalfold(p->plugs[j].name, g->name)) {
                g->since = p->plugs[j].since;
            }
        }
        if (g->sha.len) {
            g->path = join(&a, plugcache(e, &a), concat(&a, g->sha, ".wasm"));
        }
    }
    b32 changed = !p || !(p->layer == got.layer) || p->plugsum!=got.plugsum;
    b32 back    = !p || p->away;  // also one that went, as it has a new number
    if (!p) {
        // A new computer: the oldest kept goes if there are too many,
        // one that went before one still here
        i32 n = 0;
        for (RelayPeer *q = r->peers; q; q = q->next) {
            n++;
        }
        while (n-- >= RELAY_PEERS) {
            RelayPeer **old = 0;
            for (RelayPeer **q = &r->peers; *q; q = &(*q)->next) {
                b32 older = !old || ((*q)->gone==(*old)->gone ?
                            (*q)->seq<(*old)->seq : (*q)->gone);
                old = older ? q : old;
            }
            RelayPeer *dead = *old;
            *old = dead->next;
            relayfailpeer(e, dead, "it was forgotten");
            os_release(e->os, dead->mem);
        }
        p = alloc<RelayPeer>(&e->perm);  // peers are few, and reused
        p->next  = r->peers;
        r->peers = p;
    } else {
        os_release(e->os, p->mem);
    }
    RelayPeer *next = p->next;
    *p = got;
    p->next = next;
    p->mem  = mem;
    p->peer = peer;
    p->seq  = ++r->seq;
    if (changed) {
        relayload(e, scratch);  // told, with the relayed mode as it is now
        e->sbrelayed = relaysbnow(e);
    } else {
        relaylayers(e);  // the same text, but in the new offer's memory
        relaysbcheck(e, scratch);
        if (e->plugrefetch) {
            e->plugrefetch = 0;
            plugsync(e, scratch);  // a module that couldn't be fetched, again
        }
    }
    if (back) {
        relayserveagain(e, peer);
    }
    // The window's own model is known from its offer: it lists as the
    // default model before discovery, so a new session can take it
    for (iz i = 0; i < p->eps.len; i++) {
        RelayEp *ep = &p->eps[i];
        if (ep->kind!=EP_BUILTIN || !ep->models.len) continue;
        Arena t    = scratch;
        Str   url  = relayurlof(&t, EP_BUILTIN, ep->name);
        Str  *have = upsert(&e->listings, url, (Arena *)0);
        if (have && have->len) continue;
        Buf ids(&t, 256);
        for (iz m = 0; m < ep->models.len; m++) {
            print(&ids, ep->models[m]);
            putbyte(&ids, '\n');
        }
        Str list = finish(&ids);
        have = have ? have : upsert(&e->listings, clone(&e->perm, url), &e->perm);
        *have = clone(&e->perm, list);
    }
    relayreply(e, scratch, id, e->cfg->thin);
    relaywake(e, scratch);
}


// Bases for deltas

static RelayBase *relaybase(Engine *e, Str key)
{
    for (RelayBase *b = e->relay->bases; b; b = b->next) {
        if (b->key == key) {
            b->used = ++e->relay->baseuse;
            return b;
        }
    }
    return 0;
}

static void relaydropbase(Engine *e, Str key)
{
    Relay *r = e->relay;
    for (RelayBase **b = &r->bases; *b; b = &(*b)->next) {
        if ((*b)->key == key) {
            RelayBase *dead = *b;
            *b = dead->next;
            r->basebytes -= dead->body.len;
            os_release(e->os, dead->mem);
            return;
        }
    }
}

// Keep body as key's base, the least recently used going while there
// is too much. A body too large to keep leaves key with none.
static void relaykeep(Engine *e, Str key, i64 peer, Str body)
{
    Relay *r = e->relay;
    relaydropbase(e, key);
    if (body.len > relaybasemax()) {
        return;
    }
    while (r->bases && r->basebytes+body.len>relaybasemax()) {
        RelayBase **old = &r->bases;
        for (RelayBase **b = &r->bases; *b; b = &(*b)->next) {
            old = (*b)->used<(*old)->used ? b : old;
        }
        relaydropbase(e, (*old)->key);
    }
    Region *mem = os_reserve(e->os, body.len + key.len + 4096);
    if (!mem) {
        return;
    }
    Arena      a = newarena(mem);
    RelayBase *b = alloc<RelayBase>(&a);
    b->mem  = mem;
    b->key  = clone(&a, key);
    b->peer = peer;
    b->hash = hash(body);
    b->body = clone(&a, body);
    b->used = ++r->baseuse;
    b->next = r->bases;
    r->bases = b;
    r->basebytes += body.len;
}


// The thin side's calls

// A computer's offer of ep, by name and kind, or null.
static RelayEp *relayepof(RelayPeer *p, Endpoint *ep)
{
    for (iz i = 0; i < p->eps.len; i++) {
        RelayEp *x = &p->eps[i];
        if (x->name==ep->relay && x->kind==ep->kind) {
            return x;
        }
    }
    return 0;
}

// Whether a computer's offer of ep lists the model, or lists none.
static b32 relaylists(RelayPeer *p, Endpoint *ep, Str model)
{
    RelayEp *x   = relayepof(p, ep);
    b32      has = !x->models.len || !model.len;
    for (iz k = 0; !has && k < x->models.len; k++) {
        has = x->models[k] == model;
    }
    return has;
}

// Whether a computer may relay the session's request at ep: here, not
// away, and offering the endpoint by name with its kind. Its list of
// models does not decide it, since an endpoint may serve names it does
// not list (an alias, or llama-server, which lists its file).
static b32 relayeligible(RelayPeer *p, Endpoint *ep, Str own)
{
    return !p->away && !p->gone && (!p->own.len || p->own==own) &&
           relayepof(p, ep);
}

// Whether the computer that relays session s's calls to ep passes on
// anbeta, which it offers only for Anthropic's own API (inlineok).
static b32 relayinline(Session *s, Endpoint *ep)
{
    RelayPeer *p = s->relaypeer ? relaypeerbynum(s->e, s->relaypeer) : 0;
    RelayEp   *x = p ? relayepof(p, ep) : 0;
    return x && x->inlines;
}

// Whether the computer that relays session s's calls to ep, a builtin
// endpoint, prefills a warm's prompt (REQ_WARM) rather than answer it.
static b32 relaywarm(Session *s, Endpoint *ep)
{
    RelayPeer *p = s->relaypeer ? relaypeerbynum(s->e, s->relaypeer) : 0;
    RelayEp   *x = p ? relayepof(p, ep) : 0;
    return x && x->warm;
}

// A listing of the models that computers here offer at ep, as /v1/models
// gives them, into b. Returns 0 if none offers ep.
static b32 relaylisting(Engine *e, Buf *b, Endpoint *ep)
{
    b32 any = 0;
    JsonOut w = {b};
    putobject(&w);
    putkey(&w, "data");
    putarray(&w);
    Slice<Str> seen = {};
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        for (iz i = 0; !p->gone && i < p->eps.len; i++) {
            RelayEp *x = &p->eps[i];
            if (!(x->name==ep->relay) || x->kind!=ep->kind) {
                continue;
            }
            any = 1;
            for (iz k = 0; k < x->models.len; k++) {
                b32 dup = 0;
                for (iz n = 0; !dup && n < seen.len; n++) {
                    dup = seen[n] == x->models[k];
                }
                if (!dup) {
                    seen = push(b->a, seen, x->models[k]);
                    putobject(&w);
                    putstrkey(&w, "id", x->models[k]);
                    putend(&w);
                }
            }
        }
    }
    putend(&w);
    putend(&w);
    return any;
}

// Whether a connected computer offers to search.
static b32 relaysearches(Engine *e)
{
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (p->search && !p->gone) {
            return 1;
        }
    }
    return 0;
}

// Whether a connected computer offers to read web pages.
static b32 relayfetches(Engine *e)
{
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (p->fetch && !p->gone) {
            return 1;
        }
    }
    return 0;
}

// The computer to run a web search, or a page's read (fetch), for
// session s (or none): the one its model calls went to last, if it does
// that and may, else the newest offer that does. 0 if none.
static i64 relaysearcher(Engine *e, Session *s, b32 fetch)
{
    Str        own  = s ? s->rrelay : Str{};
    i64        last = s ? s->relaypeer : 0;
    RelayPeer *best = 0;
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        b32 does = fetch ? p->fetch : p->search;
        b32 may  = does && !p->away && !p->gone && (!p->own.len || p->own==own);
        if (may && (!best || p->peer==last || (best->peer!=last && p->seq>best->seq))) {
            best = p;
        }
    }
    return best ? best->peer : 0;
}

// The computer whose shared skills session s lists: of the offers in
// its scope that are not gone, one connected now before one away, then
// the one its model calls went to last, then the newest. Null if none.
static RelayPeer *skillpeer(Engine *e, Session *s)
{
    RelayPeer *best = 0;
    i32        rank = 0;
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (p->gone || (p->own.len && !(p->own==s->rrelay))) {
            continue;
        }
        i32 k = (!p->away)*2 + (p->peer==s->relaypeer);
        if (!best || k>rank || (k==rank && p->seq>best->seq)) {
            best = p;
            rank = k;
        }
    }
    return best;
}

// The skills session s lists from the computer that shares them with it
// (skillpeer), each with its number and name, in a.
static Slice<Skill> relayskills(Engine *e, Session *s, Arena *a)
{
    RelayPeer   *p = skillpeer(e, s);
    Slice<Skill> r = {};
    for (iz i = 0; p && i < p->skills.len; i++) {
        Skill k = {};
        k.name   = clone(a, p->skills[i].name);
        k.desc   = clone(a, p->skills[i].desc);
        k.hidden = p->skills[i].hidden;
        k.peer   = p->peer;
        k.from   = clone(a, p->machine);
        r = push(a, r, k);
    }
    return r;
}

// Choose the computer for the session's next request at ep: the one it
// used last, if it still may, else the newest offer that may and lists
// the model, else the newest that may. Returns 0 if none may.
static b32 relaychoose(Session *s, Arena scratch, Endpoint *ep)
{
    Engine    *e     = s->e;
    Str        model = reqmc(s)->name;
    RelayPeer *best  = 0;
    i32        rank  = 0;  // 3 the last used, 2 listing the model, else 1
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        if (!relayeligible(p, ep, s->rrelay)) {
            continue;
        }
        i32 k = p->peer==s->relaypeer ? 3 : relaylists(p, ep, model) ? 2 : 1;
        if (k>rank || (k==rank && p->seq>best->seq)) {
            best = p;
            rank = k;
        }
    }
    if (!best) {
        return 0;
    }
    // The session's commands keep the mode of the computer that relayed
    // its latest call, even once it is gone (sandboxmode)
    b32 told = s->relaysb==best->sbrank && s->relaynet==best->sbnet &&
               Str(s->relayby, s->relaybylen)==best->machine;
    s->relaypeer  = best->peer;
    s->relaysb    = best->sbrank;
    s->relaynet   = best->sbnet;
    s->relaybylen = (i32)best->machine.len;
    copybytes(s->relayby, best->machine.data, best->machine.len);
    if (!told) {
        relaysbtell(e, scratch);
    }
    return 1;
}

static void relayend(RelayCall *c, i32 err, Str why)
{
    if (!c->ended && !c->failing) {
        iz n = why.len<(iz)sizeof(c->whybuf) ? why.len : (iz)sizeof(c->whybuf);
        copybytes(c->whybuf, why.data, n);
        c->failing = 1;
        c->err     = err;
        c->why     = Str(c->whybuf, n);
    }
}

static void relayfailpeer(Engine *e, RelayPeer *p, Str why)
{
    for (RelayCall *c = e->relay->calls; c; c = c->next) {
        if (c->peer == p->peer) {
            relayend(c, HTTP_ELOST, why);
        }
    }
}

// Start relaying a request for session s (or none), to the computer its
// gate chose, or with no ep, at relay://PATH: a web search (search), to
// one that searches, a page's read (fetch), to one that reads them, or a
// skill's fetch (skill/NAME), to the one that listed it (to). With ep,
// to picks the computer over the session's last. With no session, sid
// names the one it is for, if any.
// Never fails here: a failure ends it at the next pass.
static RelayCall *relaystart(Engine *e, Endpoint *ep, HttpReq *req,
                             Session *s, b32 keep, Arena scratch, i64 to, Str sid)
{
    Relay *r    = e->relay;
    Str    pre  = ep ? concat(&scratch, ep->url, "/") : Str("relay://");
    Str    path = startswith(req->url, pre) ? cuthead(req->url, pre.len) : Str{};
    b32    skill = !ep && startswith(path, "skill/");
    b32    plug  = !ep && startswith(path, "plugin/");
    b32    mcp   = !ep && startswith(path, "mcp/");
    path = ep || skill || plug || mcp || path=="search" || path=="fetch" ? path : Str{};
    i64    peer = skill || plug || mcp ? to : !ep ? relaysearcher(e, s, path=="fetch") :
                  to && relaypeerbynum(e, to) ? to : s ? s->relaypeer : 0;
    Str    body = req->body;
    sid = s ? s->sid : sid;
    if (!peer && ep) {
        for (RelayPeer *p = r->peers; p; p = p->next) {
            if (relayeligible(p, ep, {}) && (!peer || p->seq>relaypeerbynum(e, peer)->seq)) {
                peer = p->peer;
            }
        }
    }

    // Whole to this computer's window's built-in model, which would only
    // spend time undoing a delta or deflate; packed to another's, whose
    // engine undoes it (relayserve)
    b32 whole = ep && epwindow(e, ep);
    keep &= !whole;

    // A delta against the last body sent there, if smaller, then
    // deflated, if that is smaller
    Str        data = body;
    u64        base = 0;
    RelayBase *b    = keep && sid.len ? relaybase(e, sid) : 0;
    if (b && b->peer==peer && body.len<=relaybodymax()) {
        Arena work = carve(&scratch, 2*b->body.len + 4096);
        Str   ops  = deltamake(&scratch, work, b->body, body);
        if (ops.len < body.len) {
            data = ops;
            base = b->hash;
        }
    }
    iz size = data.len;
    iz zlen = 0;
    if (!whole && data.len>=256 && data.len<=relaybodymax()) {
        iz  cap = data.len*9/8 + 16;
        u8 *z   = alloc<u8>(&scratch, cap);
        iz  n   = zdeflate(scratch, z, cap, data.data, data.len);
        if (n < data.len) {
            data = Str(z, n);
            zlen = n;
        }
    }

    Region *mem = os_reserve(e->os, data.len + req->url.len + sid.len + (1<<16));
    if (!mem) {
        return 0;  // out of memory: ehttp fails
    }
    Arena      a = newarena(mem);
    RelayCall *c = alloc<RelayCall>(&a);
    c->mem       = mem;
    c->id        = req->id;
    c->peer      = peer;
    c->sid       = clone(&a, sid);
    c->endpoint  = ep ? clone(&a, ep->relay) : Str{};
    c->path      = clone(&a, path);
    c->method    = clone(&a, req->method);
    iz at        = find(req->headers, "Accept: ");
    c->accept    = at<0 ? Str{} : clone(&a, cut(cut(cuthead(req->headers, at+8),
                                                    '\r').head, '\n').head);
    at           = find(req->headers, "anthropic-beta: ");
    c->beta      = at<0 ? Str{} : clone(&a, cut(cut(cuthead(req->headers, at+16),
                                                    '\r').head, '\n').head);
    c->model     = s && ep ? clone(&a, reqmc(s)->name) : Str{};
    c->readms    = req->readms;
    c->kind      = ep ? ep->kind : EP_OPENAI;
    if (ep && ep->kind==EP_COPILOT && s) {
        CpHint h = cphint(s);
        c->hint.initiator   = clone(&a, h.initiator);
        c->hint.interaction = clone(&a, h.interaction);
        c->hint.vision      = h.vision;
    }
    c->keep      = keep && sid.len;
    c->base      = base;
    c->len       = body.len;
    c->size      = size;
    c->zlen      = zlen;
    c->data      = clone(&a, data);
    c->parts     = (i32)((data.len + r->part - 1) / r->part);
    c->parts     = c->parts ? c->parts : 1;
    c->room      = 1;
    if (c->keep) {
        relaykeep(e, sid, peer, body);
    }

    RelayPeer *p = relaypeerbynum(e, peer);
    if (!p || p->away || p->gone || !path.len || body.len>relaybodymax()) {
        Str what  = plug ? Str("plugin") : mcp ? Str("MCP server") : Str("skill");
        Str whose = p ? concat(&scratch, concat(&scratch, concat(&scratch, p->machine, ", whose "),
                                                what), " it is, is not connected now")
                      : concat(&scratch, concat(&scratch, "the computer whose ", what),
                               " it is is not connected now");
        relayend(c, HTTP_ELOST, !path.len ? Str("not a relayed URL") :
                 body.len>relaybodymax() ? Str("the request is too large to relay") :
                 skill || plug || mcp ? whose :
                 !ep && path=="fetch" ? Str("no connected computer reads web pages now") :
                 !ep ? Str("no connected computer runs web searches now") :
                 Str("no connected computer relays it"));
    }
    RelayCall **tail = &r->calls;
    for (; *tail; tail = &(*tail)->next) {}
    *tail = c;
    return c;
}

// Its computer is told, if it has the call, even when the call is freed
// at the end the cancel delivered (relayfree, again)
static void relaycancel(Engine *, RelayCall *c)
{
    c->tell |= c->sent>0 && !c->ended && !c->failing;
    relayend(c, HTTP_ECANCEL, "cancelled");
}

static void relayfree(Engine *e, RelayCall *c)
{
    relaycancel(e, c);
    c->freed = 1;
}

static RelayCall *relaycallbyid(Engine *e, u64 id)
{
    for (RelayCall *c = e->relay->calls; id && c; c = c->next) {
        if (c->id == id) {
            return c;
        }
    }
    return 0;
}

static void onrecord(Engine *, Arena, Record);

// Deliver one of a call's records as the platform's would arrive.
static void relaydeliver(Engine *e, Arena scratch, RelayCall *c, u32 type,
                         i32 head, Str data)
{
    Record r = {};
    r.type = type;
    r.id   = c->id;
    r.ok   = 1;
    if (type == HTTP_BODY) {
        r.data = data;
    } else {
        u8 *p = alloc<u8>(&scratch, 4 + data.len);
        copybytes(p, &head, 4);
        copybytes(p+4, data.data, data.len);
        r.data = Str(p, 4 + data.len);
    }
    if (type == HTTP_DONE) {
        c->ended = 1;
    }
    onrecord(e, scratch, r);
}

static i32 relayerrcode(Str err)
{
    return err=="ok"      ? HTTP_OK       :
           err=="cancel"  ? HTTP_ECANCEL  :
           err=="connect" ? HTTP_ECONNECT :
           err=="toobig"  ? HTTP_ETOOBIG  :
           err=="trust"   ? HTTP_ETRUST   :
           err=="nobase"  ? HTTP_ENOBASE  :
           err=="io"      ? HTTP_EIO      : HTTP_ELOST;
}

static Str relayerrname(i32 err)
{
    switch (err) {
    case HTTP_OK:       return "ok";
    case HTTP_ECANCEL:  return "cancel";
    case HTTP_ECONNECT: return "connect";
    case HTTP_ETOOBIG:  return "toobig";
    case HTTP_ETRUST:   return "trust";
    case HTTP_ENOBASE:  return "nobase";
    case HTTP_EIO:      return "io";
    }
    return "lost";
}

// relay.data {rid, peer, head|body|done|queued|sent}: part of the answer
// to a call, from the computer it went to, which the host stamped.
static void relaydata(Engine *e, Arena scratch, Json *j)
{
    RelayCall *c = relaycallbyid(e, (u64)jsonint(jsonget(j, "rid"), 0));
    if (!c || c->ended || c->failing || c->peer!=jsonint(jsonget(j, "peer"), -1)) {
        return;
    }
    Session *s = 0;
    for (Session *t = e->sessions; t; t = t->next) {
        s = t->httpid==c->id ? t : s;
    }
    Json *x = 0;
    if ((x = jsonget(j, "queued"))->type == JSON_OBJECT) {
        if (s && s->state==S_HEAD) {
            // Waiting there, no watchdog runs: none would end the wait
            s->relayq    = 1;
            s->relayqpos = (i32)jsonint(jsonget(x, "pos"), 0);
            s->relayqlen = (i32)jsonint(jsonget(x, "len"), 0);
            disarm(s, T_FIRSTBYTE);
            live(s);
        }
    } else if (jsonget(j, "sent")->type != JSON_MISSING) {
        if (s && s->state==S_HEAD && s->relayq) {
            s->relayq = 0;
            arm(s, T_FIRSTBYTE, reqep(s)->firstbyte);
            live(s);
        }
    } else if ((x = jsonget(j, "head"))->type == JSON_OBJECT) {
        i32 status  = (i32)jsonint(jsonget(x, "status"), 0);
        Str headers = jsonstr(jsonget(x, "headers"));
        if (s) {
            s->relayq = 0;
        }
        relaydeliver(e, scratch, c, HTTP_HEAD, status, headers);
    } else if ((x = jsonget(j, "body"))->type == JSON_STRING) {
        Unbase64 d = unbase64(&scratch, jsonstr(x));
        if (!d.ok) {
            relayend(c, HTTP_ELOST, "the relayed response was unsound");
            return;
        }
        relaydeliver(e, scratch, c, HTTP_BODY, 0, d.data);
    } else if ((x = jsonget(j, "done"))->type == JSON_OBJECT) {
        i32 err  = relayerrcode(jsonstr(jsonget(x, "err")));
        Str text = jsonstr(jsonget(x, "text"));
        if (err==HTTP_ENOBASE && c->sid.len) {
            relaydropbase(e, c->sid);  // the next goes whole
        }
        relaydeliver(e, scratch, c, HTTP_DONE, err, text);
    }
}

// relay.more {rid}: the host has room for the call's next part.
static void relaymore(Engine *e, Json *j)
{
    RelayCall *c = relaycallbyid(e, (u64)jsonint(jsonget(j, "rid"), 0));
    if (c && c->room<c->parts) {
        c->room++;
    }
}

// relay.peer {peer, away|back|gone}: the host's news of a client. Calls
// that went to one that is away or gone are lost at once.
static void relaypeernews(Engine *e, Arena scratch, Json *j)
{
    RelayPeer *p     = relaypeerbynum(e, jsonint(jsonget(j, "peer"), 0));
    Str        state = jsonstr(jsonget(j, "state"));
    if (!p) {
        return;
    } else if (state == "back") {
        p->away = 0;
        relaywake(e, scratch);
        relayserveagain(e, p->peer);
    } else if (state=="away" || state=="gone") {
        p->away  = 1;
        p->gone |= state == "gone";
        Str why = concat(&scratch, p->machine, state=="gone" ?
                         Str(", which relayed it, disconnected") :
                         Str(", which relayed it, lost its connection"));
        relayfailpeer(e, p, why);
        relaysbcheck(e, scratch);
        if (p->gone) {
            relaymcpgone(e, scratch, p);
        }
    }
}


// The serving side

static RelayServe *relayservebyadm(Engine *e, u64 id)
{
    for (RelayServe *v = e->relay->serves; id && v; v = v->next) {
        if (v->admid == id) {
            return v;
        }
    }
    return 0;
}

static void relayfinish(RelayServe *v, Str err, Str text)
{
    if (!v->done) {
        v->done = 1;
        v->err  = clone(&v->arena, err);
        v->text = clone(&v->arena, text);
    }
}

// Give up its place at the endpoint.
static void relayrelease(Engine *e, RelayServe *v)
{
    if (v->slot == SLOT_NONE) {
        return;
    }
    if (v->slot == SLOT_HELD) {
        admdone(v->point, v->slotmodel, os_ticks(e->os), 0,
                scaled(e, ADM_CALM));
    } else {
        admleave(v->point, v->admid);
    }
    v->slot = SLOT_NONE;
    pump(e, v->point);
}

// Admitted at its endpoint (pump): it goes at the next pass.
static void relayadmitted(Engine *e, u64 id)
{
    RelayServe *v = relayservebyadm(e, id);
    assert(v && v->slot==SLOT_WAIT);
    v->slot     = SLOT_HELD;
    v->admepoch = admlane(v->point, 0, v->slotmodel)->epoch;
    v->go       = 1;
    v->queued   = 0;
    v->sent     = v->qlen > 0;  // it was told it waited
}

// Calls waiting at p hear of their places as they change.
static void relayplaces(Engine *e, AdmPoint *p)
{
    for (RelayServe *v = e->relay->serves; v; v = v->next) {
        if (v->point==p && v->slot==SLOT_WAIT &&
                (admpos(p, v->admid)!=v->qpos || admlen(p)!=v->qlen)) {
            v->qpos   = admpos(p, v->admid);
            v->qlen   = admlen(p);
            v->queued = 1;
        }
    }
}

// Its turn at its endpoint, as a session's own request waits for it
// (admit), for the model the call names.
static void relayadmit(Engine *e, Arena scratch, RelayServe *v)
{
    AdmPoint *p  = admpoint(&e->adm, &e->perm, v->ep.url);
    i64      *k  = upsert(&e->kinds, kindkey(&scratch, v->ep.url, v->model), (Arena *)0);
    b32       ll = k && (*k&1);
    i32       sl = k ? (i32)(*k>>1) : 0;
    b32 counted  = 0;
    i32 cap      = admconf(e, scratch, p, &v->ep, v->model, ll, sl, &counted);
    v->admid     = ++e->nextid;
    v->point     = p;
    v->slot      = SLOT_WAIT;
    v->slotmodel = v->model;
    admenqueue(p, &e->perm, v->admid, v->model, cap, counted, os_ticks(e->os));
    pump(e, p);
    if (v->slot == SLOT_WAIT) {
        asideyieldat(e, p, scratch, p->maxreq==1);  // as a local request would (admit)
    }
}

// The configuration changed: each request waiting at an endpoint takes
// the limits as they are now, local and served alike, and any that now
// fit go at once rather than at the next request's end.
static void admreconf(Engine *e, Arena scratch)
{
    for (Session *s = e->sessions; s; s = s->next) {
        AdmWait *w = s->slot==SLOT_WAIT ? admwaiter(s->point, s->admid) : 0;
        if (w && reqep(s)->url==s->point->url) {
            w->cap = sessadmconf(s, scratch, s->point, &w->counted);
        }
    }
    for (RelayServe *v = e->relay ? e->relay->serves : 0; v; v = v->next) {
        AdmWait *w = v->slot==SLOT_WAIT ? admwaiter(v->point, v->admid) : 0;
        if (w) {
            i64 *k  = upsert(&e->kinds, kindkey(&scratch, v->ep.url, v->model), (Arena *)0);
            b32  ll = k && (*k&1);
            i32  sl = k ? (i32)(*k>>1) : 0;
            w->cap  = admconf(e, scratch, v->point, &v->ep, v->model, ll, sl, &w->counted);
        }
    }
    for (AdmPoint *p = e->adm.points; p; p = p->next) {
        pump(e, p);
    }
}

// A signed-in endpoint's refresh ended: its served calls that waited go
// at the next pass, refreshed or not.
static void relayauthwake(Engine *e, Str name)
{
    for (RelayServe *v = e->relay ? e->relay->serves : 0; v; v = v->next) {
        if (v->authwait && v->ep.name==name) {
            v->authwait = 0;
            v->go       = 1;
        }
    }
}

// Its request, to its endpoint, with this engine's key.
static void relaysend(Engine *e, Arena scratch, RelayServe *v)
{
    v->go = 0;
    if (v->done) {
        return;  // cancelled, or failed, since it was let go
    }
    if (epsigned(v->ep.kind) && !v->search && !v->authtried) {
        Str why = {};
        v->authtried = 1;
        if (epauth(e, &scratch, &v->ep, 0, &why) == EPAUTH_WAIT) {
            v->authwait = 1;  // relayauthwake goes on
            return;
        }
    }
    Str path = v->path;
    if (epwindow(e, &v->ep)) {
        // To this computer's window, as its own sessions' calls go, its
        // records coming back as HTTP's would (relaydeliver), if it is
        // open: else the far side hears why at once
        b32 open = 0;
        for (RelayPeer *p = e->relay->peers; !open && p; p = p->next) {
            open = relayeligible(p, &v->ep, {});
        }
        if (!open) {
            relayrelease(e, v);
            relayfinish(v, "connect", "Prospero's window, which runs the built-in "
                                      "model there, is not open");
            return;
        }
        HttpReq r = {};
        r.method  = v->method;
        r.url     = concat(&scratch, concat(&scratch, v->ep.url, "/"), path);
        r.headers = concat(&scratch, concat(&scratch, "Accept: ", v->accept), "\r\n");
        r.body    = v->body;
        r.readms  = v->readms;
        r.id      = v->httpid = ++e->nextid;
        v->rc     = relaystart(e, &v->ep, &r, 0, 0, scratch, 0, v->session);
        if (!v->rc) {
            v->httpid = 0;
            relayrelease(e, v);
            relayfinish(v, "lost", "out of memory");
        }
        return;
    }
    Str url  = startswith(path, "v1/") ? apiurl(&scratch, v->ep.url, cuthead(path, 3))
                                       : rooturl(&scratch, v->ep.url, path);
    if (v->ep.kind == EP_COPILOT) {
        // Copilot's API has no /v1/, but for its Messages
        Str p      = cut(path, '?').head;
        v->ep.wire = p=="v1/messages" ? EP_ANTHROPIC :
                     p=="v1/responses" ? EP_RESPONSES : EP_OPENAI;
        url = epurl(&scratch, &v->ep, p=="v1/messages" ? path : cuthead(path, 3));
    }
    HttpReq r = {};
    r.method    = v->method;
    r.url       = url;
    r.headers   = authheaders(&scratch, &v->ep, v->accept,
                              v->ep.kind==EP_ANTHROPIC ? v->beta : Str{},
                              v->session);
    if (v->ep.kind == EP_CHATGPT) {
        r.headers = concat(&scratch, r.headers,
                           chatgptheaders(e, &scratch, &v->ep, v->session, 0));
    } else if (v->ep.kind == EP_COPILOT) {
        r.headers = concat(&scratch, r.headers,
                           copilotheaders(e, &scratch, &v->ep, v->session, v->hint));
    }
    r.body      = v->body;
    r.connectms = v->ep.connectms;
    r.readms    = v->readms;
    r.maxbytes  = RESPONSE_MAX;
    r.mbox      = e->in;
    r.id        = v->httpid = ++e->nextid;
    v->http     = os_http(e->os, &r, scratch);
    if (!v->http) {
        v->httpid = 0;
        relayrelease(e, v);
        relayfinish(v, "connect", os_lasterr(e->os, &scratch));
    }
}

// A served call's path, as an endpoint's: only the API's calls that
// sessions make, so that the key serves nothing else. A forget is the
// built-in model's alone (relayserve).
static b32 relaypath(Str path, Str method)
{
    Str p = cut(path, '?').head;
    if (method=="POST") {
        return p=="v1/messages" || p=="v1/chat/completions" ||
               p=="v1/chat/completions/control" || p=="v1/responses" ||
               p=="v1/chat/completions/forget";
    } else if (method=="GET") {
        return p=="v1/models" || p=="props";
    }
    return 0;
}

// Its body, once all parts came: inflated, then the delta applied to the
// base kept for its origin's session. Null if that base is not the one
// the delta needs, or anything is unsound.
static Str relaybody(Engine *e, RelayServe *v, Str *why)
{
    Str data = finish(&v->data);
    if (v->zlen) {
        iz    n     = wuffsinflatestate();
        u8   *mem   = alloc<u8>(&v->arena, n+15);
        void *state = (void *)(((uz)mem + 15) & ~(uz)15);
        u8   *out   = alloc<u8>(&v->arena, v->size+1);
        if (wuffsinflate(state, out, v->size, data.data, data.len)) {
            *why = "lost";
            return {};
        }
        data = Str(out, v->size);
    } else if (data.len != v->size) {
        *why = "lost";
        return {};
    }
    Str key = concat(&v->arena, concat(&v->arena, v->origin, " "), v->session);
    if (v->base) {
        RelayBase *b = relaybase(e, key);
        Str body = b && b->hash==v->base ? deltaapply(&v->arena, b->body, data, v->len)
                                         : Str{};
        if (!body.data) {
            relaydropbase(e, key);
            *why = "nobase";
            return {};
        }
        data = body;
    } else if (data.len != v->len) {
        *why = "lost";
        return {};
    }
    if (v->keep && v->session.len) {
        relaykeep(e, key, 0, data);
    }
    return data;
}

static u64 relayhex(Str s)
{
    u64 v = 0;
    for (iz i = 0; i<s.len && i<16; i++) {
        i32 d = hexval(s[i]);
        v = v<<4 | (u64)(d<0 ? 0 : d);
    }
    return v;
}

static RelayServe *relayservebycid(Engine *e, Str origin, i64 cid)
{
    for (RelayServe *v = e->relay->serves; v; v = v->next) {
        if (v->cid==cid && v->origin==origin) {
            return v;
        }
    }
    return 0;
}

static void relaymcpcancel(Engine *, RelayServe *);

static void relayservecancel(Engine *e, RelayServe *v)
{
    if (v->mcp) {
        relaymcpcancel(e, v);
        relayfinish(v, "cancel", "cancelled");
    } else if (v->web) {
        webfree(e, v->web);
        v->web = 0;
        relayfinish(v, "cancel", "cancelled");
    } else if (v->rc) {
        relaycancel(e, v->rc);  // its HTTP_DONE ends it
    } else if (v->http) {
        os_httpcancel(e->os, v->http);  // its HTTP_DONE ends it
    } else {
        relayrelease(e, v);
        relayfinish(v, "cancel", "cancelled");
        v->go       = 0;  // admitted but not yet sent: never sent now
        v->authwait = 0;
    }
}

// The start of a served call's relay.data: a record for the client that
// passed the call on, or, for a hostlink's (far), a command to its host.
static EvOut relaydatabegin(Engine *e, Buf *b, HostLink *far, i64 cid, Str origin)
{
    if (far) {
        EvOut w = cmdbegin(b, CMD_RELAYDATA, 0);
        putintkey(&w.json, "rid", cid);
        return w;
    }
    EvOut w = evbegin(b, {}, 0, os_time(e->os), EV_RELAYDATA);
    putintkey(&w.json, "cid", cid);
    putstrkey(&w.json, "origin", origin);
    return w;
}

static b32 farrelay(HostLink *, Str);
static b32 farskills(HostLink *);
static b32 farctr(HostLink *);

// A thin engine's web search, run as one of a session's is, but with no
// session: its records come by relayrecord, its deadline by relaytick.
static void relaysearch(Engine *e, Arena scratch, RelayServe *v)
{
    JsonDoc d     = jsonparse(&scratch, v->body);
    Str     query = jsonstr(jsonget(d.root, "query"));
    Region *mem   = query.len ? os_reserve(e->os, WEB_REGION) : 0;
    if (!mem) {
        relayfinish(v, "connect", query.len ? Str("out of memory") : Str("no query"));
        return;
    }
    Arena   a = newarena(mem);
    WebRun *w = alloc<WebRun>(&a);
    w->region  = mem;
    w->arena   = a;
    w->v       = v;
    w->tool    = TOOL_WEBSEARCH;
    w->service = websearchservice(e);
    w->query   = clone(&w->arena, query);
    Str why = {};
    if (w->service == WEBS_ANTHROPIC) {
        why = webanthropicep(e, &w->arena, &w->ep, &w->model);
    }
    why = why.len ? why : websearchbegin(e, w, &scratch);
    if (why.len) {
        relayfinish(v, "connect", why);  // before its arena goes
        webfree(e, w);
        return;
    }
    v->web   = w;
    v->webby = os_ticks(e->os) + webtime(e, w);
}

static void relaywebagain(WebRun *w, i64 by)
{
    w->v->webby = by;
}

// A relayed web call's id, which its endpoint may route and cache by.
static Str relaysession(WebRun *w) { return w->v ? w->v->session : Str{}; }

// The search served whose plugin's codec call this is (webbyjob).
static WebRun *relaywebbyjob(Engine *e, i64 job)
{
    for (RelayServe *v = e->relay ? e->relay->serves : 0; v; v = v->next) {
        if (v->web && v->web->job==job) {
            return v->web;
        }
    }
    return 0;
}

// A thin engine's page read: the URL, if web_fetch here would read it,
// as GET as a session's, its response going back as it comes, for the
// thin engine to judge as its own (webpage). A redirect is the thin
// engine's to follow, with another.
static void relayfetch(Engine *e, Arena scratch, RelayServe *v)
{
    JsonDoc d   = jsonparse(&scratch, v->body);
    Str     url = weburl(&scratch, jsonstr(jsonget(d.root, "url")));
    Str     bad = !url.len ? Str("not a URL web_fetch reads") : webrefuse(url);
    if (bad.len) {
        relayfinish(v, "connect", concat(&scratch, "refused there: ", bad));
        return;
    }
    HttpReq r = {};
    r.method    = "GET";
    r.url       = webtesturl(e, &scratch, url);
    r.headers   = webfetchheaders;
    r.connectms = 15000;
    r.maxbytes  = 2*(i64)WEB_PDFMAX;  // the thin engine cuts it sooner
    r.mbox      = e->in;
    r.id        = v->httpid = ++e->nextid;
    v->http     = os_http(e->os, &r, scratch);
    if (!v->http) {
        v->httpid = 0;
        relayfinish(v, "connect", os_lasterr(e->os, &scratch));
    }
}

// A relayed search ended: its result, as the body of a response.
static void relaysearched(Engine *e, Arena scratch, RelayServe *v, Str status,
                          Str text, i32 searches, Usage *u, i64 microusd)
{
    Buf     b(&scratch, 512 + 2*text.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "status", status);
    putstrkey(&w, "text", text);
    putintkey(&w, "searches", searches);
    if (u) {
        // Its cost, priced here where the search model is configured
        putkey(&w, "usage");
        putobject(&w);
        putintkey(&w, "in", u->in);
        putintkey(&w, "out", u->out);
        putintkey(&w, "cached", u->cached);
        if (u->written) {
            putintkey(&w, "written", u->written);
        }
        if (microusd >= 0) {
            putintkey(&w, "microusd", microusd);
        }
        putend(&w);
    }
    putend(&w);
    Str body = finish(&b);
    if (body.len > RELAY_HOLD) {
        body = "{\"status\":\"error\",\"text\":\"Not done: the result was too large.\"}";
    }
    webfree(e, v->web);  // after the text, which may be its
    v->web     = 0;
    v->status  = 200;
    v->headers = "Content-Type: application/json\r\n";
    v->head    = 1;
    copybytes(v->hold, body.data, body.len);
    v->held    = body.len;
    relayfinish(v, "ok", {});
}

// A relayed fetch of skill/NAME: that skill's package (skillpack), if
// it is one of the user's own that this computer shares (ownskills),
// and to a link, if it shares skills with it. A skill that is the
// user's alone (hidden) goes only when the window vouches that the
// user's own /NAME asked for it (invoked), and never over a link.
static void relayskill(Engine *e, Arena scratch, RelayServe *v)
{
    Str          name = cuthead(v->path, 6);
    b32          far  = !!v->far;
    Slice<Skill> list = far && !farskills(v->far) ? Slice<Skill>{}
                                                  : ownskills(e, &scratch, far);
    Skill       *k    = skillbyname(list, name);
    if (!k) {
        relayfinish(v, "connect", concat(&scratch, concat(&scratch, "no skill named ", name),
                                         " is shared here"));
        return;
    } else if (k->hidden && !v->invoked) {
        Str why = concat(&scratch, name, " is the user's alone: only their own /");
        relayfinish(v, "connect", concat(&scratch, concat(&scratch, why, name), " fetches it"));
        return;
    }
    // Packed in its own reservation: a file's text may grow six times
    // as JSON before the package is found too large and cut
    Region *mem = os_reserve(e->os, 64<<20);
    if (!mem) {
        relayfinish(v, "connect", "out of memory");
        return;
    }
    Arena a    = newarena(mem);
    Str   body = skillpack(e->os, &a, k, SKILL_PACK);
    if (body.len > RELAY_HOLD) {
        os_release(e->os, mem);
        relayfinish(v, "connect", concat(&scratch, name, " is too large to send"));
        return;
    }
    v->status  = 200;
    v->headers = "Content-Type: application/json\r\n";
    v->head    = 1;
    copybytes(v->hold, body.data, body.len);
    v->held    = body.len;
    os_release(e->os, mem);
    relayfinish(v, "ok", {});
}

static CfgPlug *relayplugoffered(Engine *, Str);

// A relayed fetch of plugin/NAME/SHA: the module of the user's own
// plugin NAME, if thin engines get it, and if it is still the one
// offered, as its hash says; else, a new offer follows.
static void relayplugmod(Engine *e, Arena scratch, RelayServe *v)
{
    Cut      c    = cut(cuthead(v->path, 7), '/');
    CfgPlug *p    = relayplugoffered(e, c.head);
    Str      gone = concat(&scratch, c.head, "'s module changed there: a new offer follows");
    if (!p) {
        relayfinish(v, "connect", concat(&scratch, concat(&scratch, "no plugin named ", c.head),
                                         " is delivered here"));
        return;
    } else if (!(p->sha == c.tail) || p->size>RELAY_HOLD) {
        relayfinish(v, "connect", gone);
        return;
    }
    Read rd = os_read(e->os, &scratch, p->path, RELAY_HOLD);
    if (rd.err || !(cfgsha256(&scratch, rd.data) == c.tail)) {
        relayfinish(v, "connect", gone);
        return;
    }
    v->status  = 200;
    v->headers = "Content-Type: application/wasm\r\n";
    v->head    = 1;
    copybytes(v->hold, rd.data.data, rd.data.len);
    v->held    = rd.data.len;
    relayfinish(v, "ok", {});
}

// A delivered plugin's request (plugin/NAME/http), as its thin engine
// sent it (plugrelaybody): checked again with the plugin's hosts here,
// its secrets filled, and made from here, its response going back as it
// comes, with them taken out (relayrecord).
static void relayplughttp(Engine *e, Arena scratch, RelayServe *v)
{
    Str      name = cut(cuthead(v->path, 7), '/').head;
    CfgPlug *p    = relayplugoffered(e, name);
    if (!p) {
        relayfinish(v, "connect", concat(&scratch, concat(&scratch, "no plugin named ", name),
                                         " is delivered here"));
        return;
    }
    Cut      c    = cut(v->body, '\n');
    JsonDoc  d    = jsonparse(&scratch, c.head);
    Str      req  = jsonstr(jsonget(d.root, "request"));
    PlugConf conf = plugread(e, &v->arena, name);  // its secrets kept with v
    Arena    x    = carve(&scratch, (iz)(1<<20) + 8*req.len);
    PlugReq  q    = {};
    if (!c.ok || !req.len) {
        relayfinish(v, "connect", "not a plugin's request");
        return;
    } else if ((q = plugreqcheck(&scratch, x, &conf, req, c.tail, 1)).err) {
        relayfinish(v, "connect", concat(&scratch, "refused there: it ", q.why));
        return;
    }
    plugreqfill(&q, &scratch, &conf);
    v->secrets = conf.secretvalues;
    HttpReq r = {};
    r.method    = q.q.method;
    r.url       = webtestat(&scratch, e->plugnet.test, q.url);
    r.headers   = q.headers;
    r.body      = q.q.body;
    r.connectms = PLUG_CONNECTMS;
    r.maxbytes  = (i64)1 << 30;  // the thin engine holds what it may
    r.mbox      = e->in;
    r.id        = v->httpid = ++e->nextid;
    v->http     = (Http *)os_http(e->os, &r, scratch);
    if (!v->http) {
        v->httpid = 0;
        relayfinish(v, "connect", webredact(&scratch, os_lasterr(e->os, &scratch), v->secrets));
    }
}

// The body's bytes not yet sent, ready to go with the secrets taken out,
// but where one may begin, or all at the end (webrelease).
static void relayredact(RelayServe *v, Arena scratch, b32 end)
{
    WebHeld r = webrelease(scratch, v->hold, {v->held, v->pend}, v->secrets, end);
    v->held = r.len;
    v->pend = r.pend;
}

// The keys of a thin engine's relay record (relaypartline) that its
// client passes on in relay.call: all but its number (rid), peer, ts
// and ev. Only these, as the record is the remote's, which must not
// name the command, its id, a session to revive, or whose call it is
// (cid, origin), as the last of keys repeated would.
static Str relaycallkeys[] = {
    "session", "endpoint", "anthropic", "kind", "path", "method", "accept",
    "beta", "model", "readms", "initiator", "interaction", "vision", "keep", "base",
    "len", "size", "zlen", "part", "parts", "data",
};

// The relay.call line for part of a thin engine's call, from its relay
// record (rec), numbered cid by the client, which knows the engine as
// origin: relaycallkeys of the record, and nothing else of it, but the
// client's own word that the user's /NAME asked for a skill (invoked).
static Str relaycallline(Arena *a, Json *rec, i64 cid, Str origin, b32 invoked = 0)
{
    Buf     b(a, 1024 + origin.len + jsonstr(jsonget(rec, "data")).len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "cmd", "relay.call");
    putintkey(&w, "cid", cid);
    putstrkey(&w, "origin", origin);
    for (iz i = 0; i < countof(relaycallkeys); i++) {
        Json *m = jsonget(rec, relaycallkeys[i]);
        if (m->type != JSON_MISSING) {
            putkey(&w, relaycallkeys[i]);
            putjson(&w, m);
        }
    }
    if (invoked) {
        putintkey(&w, "invoked", 1);
    }
    putend(&w);
    return finish(&b);
}

// Whether a relayed call's string is one it may hold and send: short,
// and with no control characters, as it goes into the request's line or
// its headers, made with the user's key.
static b32 relayplain(Str s, iz max)
{
    for (iz i = 0; i < s.len; i++) {
        if (s[i]<0x20 || s[i]==0x7f) {
            return 0;
        }
    }
    return s.len <= max;
}

// Part of a thin engine's call, which its client passed on (relay.call)
// or a hostlink's host sent (far), or a cancel of one, or of every call
// of the origin without a cid.
// MCP servers for thin engines
//
// A thin engine's server of this computer's (relaymcpput) is at
// relay://mcp/NAME, where each call carries one JSON-RPC message, as a
// Streamable HTTP server's POST does, answered with one JSON body: the
// thin engine's own client talks to it as to any server over HTTP.
// This engine answers initialize and tools/list itself, from its own
// instance of the server, which it starts as its page would
// (mcpstartlist), and passes tools/call on to it, as MCPREQ_RELAY, the
// answer going back with the thin engine's id (relaymcpanswer). The
// thin engine asks about each call, as for its own servers; here only
// the server's being offered and the tool's being kept are checked.

// The computer to run a relayed server now (the thin side): of those
// connected that offer it, in scope, the one prefer names, else the
// newest offer.
static Str relaymcpwho(Engine *e, Str name, Str own, Str prefer, i64 *peer)
{
    RelayPeer *best = 0;
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        b32 offers = 0;
        for (iz i = 0; i < p->mcp.len; i++) {
            offers |= p->mcp[i].name == name;
        }
        if (!offers || p->away || p->gone || (p->own.len && !(p->own == own))) {
            continue;
        } else if (prefer.len && p->machine==prefer) {
            best = p;
            break;
        }
        best = !best || p->seq>best->seq ? p : best;
    }
    if (peer) {
        *peer = best ? best->peer : 0;
    }
    return best ? best->machine : Str{};
}

static b32 relaymcptrust(Engine *e, i64 peer, Str name)
{
    RelayPeer *p = relaypeerbynum(e, peer);
    for (iz i = 0; p && i < p->mcp.len; i++) {
        if (p->mcp[i].name == name) {
            return p->mcp[i].trust;
        }
    }
    return 0;
}

// A computer is gone for good: the servers it ran for this engine fail,
// and the next use starts each where another computer offers it.
static void relaymcpgone(Engine *e, Arena scratch, RelayPeer *p)
{
    Str why = concat(&scratch, p->machine, ", which ran it, disconnected");
    for (McpServer *m = e->mcp; m; m = m->next) {
        if (mcprelayed(m->url) && m->relaypeer==p->peer &&
                m->state!=MCP_STOPPED && m->state!=MCP_FAILED) {
            mcpfail(e, scratch, m, why);
            m->retryat = os_ticks(e->os);
        }
    }
}

// This computer's name, as the thin engine shows it.
static Str relayhere(Engine *e, Arena *a)
{
    return relaymachine(a, cut(os_hostname(e->os, a), '.').head);
}

// A served message's answer: a JSON body, or with no body, 202, as for a
// notification. One past what a served call holds is an error.
static void relaymcpbody(RelayServe *v, i32 status, Str body)
{
    if (body.len > RELAY_HOLD) {
        relayfinish(v, "lost", "the MCP server's answer is too large to relay (8 MB at most)");
        return;
    }
    v->status  = status;
    v->headers = body.len ? Str("Content-Type: application/json\r\n") : Str{};
    v->head    = 1;
    copybytes(v->hold, body.data, body.len);
    v->held    = body.len;
    v->mcpby   = 0;
    v->mcpwait = 0;
    relayfinish(v, "ok", {});
}

static void relaymcpreply(RelayServe *v, Arena *scratch, Str result, i32 code, Str msg)
{
    Str id = v->mcpid.len ? v->mcpid : Str("null");
    relaymcpbody(v, 200, mcpresponse(scratch, id, result, code, msg));
}

// A call's end with an error result, as the server's own would be: the
// thin engine's model reads why.
static void relaymcperrresult(RelayServe *v, Arena *scratch, Str why)
{
    Buf     b(scratch, 128 + 2*why.len);
    JsonOut w = {&b};
    putobject(&w);
    putkey(&w, "content");
    putarray(&w);
    putobject(&w);
    putstrkey(&w, "type", "text");
    putstrkey(&w, "text", why);
    putend(&w);
    putend(&w);
    putkey(&w, "isError");
    putbool(&w, 1);
    putend(&w);
    relaymcpreply(v, scratch, finish(&b), 0, {});
}

static RelayServe *relaymcpserve(Engine *e, u64 serial)
{
    for (RelayServe *v = e->relay->serves; serial && v; v = v->next) {
        if (v->mcp && v->serial==serial && !v->done) {
            return v;
        }
    }
    return 0;
}

// Its call no longer waits at the server: dropped from its pending, and
// the server told, as for a session's cancel.
static void relaymcpdrop(Engine *e, Arena scratch, RelayServe *v, Str reason)
{
    McpServer *m = v->mcpsrv;
    if (!m || !v->mcprpc) {
        return;
    }
    b32 had = 0;
    for (iz i = 0; i < m->pending.len; i++) {
        if (m->pending[i].id == v->mcprpc) {
            m->pending.data[i] = m->pending[m->pending.len-1];
            m->pending.len--;
            had = 1;
            break;
        }
    }
    if (had && m->state==MCP_READY) {
        Buf     b(&scratch, 128 + reason.len);
        JsonOut w = {&b};
        putobject(&w);
        putintkey(&w, "requestId", v->mcprpc);
        putstrkey(&w, "reason", reason);
        putend(&w);
        mcpsend(e, scratch, m, 0, "notifications/cancelled", finish(&b));
    }
    v->mcprpc = 0;
}

static void relaymcpcancel(Engine *e, RelayServe *v)
{
    Arena scratch = v->arena;  // reserved past its use: room enough
    relaymcpdrop(e, scratch, v, "cancelled");
    v->mcpwait = 0;
    v->mcpby   = 0;
}

static void relaymcptimeout(Engine *e, Arena scratch, RelayServe *v)
{
    McpServer *m = v->mcpsrv;
    relaymcpdrop(e, scratch, v, "timed out");
    Buf b(&scratch, 256);
    print(&b, "Timed out: the MCP server ");
    print(&b, m ? m->name : cuthead(v->path, 4));
    print(&b, " on ");
    print(&b, relayhere(e, &scratch));
    print(&b, " did not answer within ");
    printduration(&b, m ? m->callms/1000 : 0);
    print(&b, " (its timeout there)");
    relaymcperrresult(v, &scratch, finish(&b));
}

// A served call's answer from the server (mcpline), msg the whole
// response: its result or error, with the thin engine's id.
static void relaymcpanswer(Engine *e, Arena scratch, u64 serial, Json *msg)
{
    RelayServe *v = relaymcpserve(e, serial);
    if (!v) {
        return;  // cancelled, or gone
    }
    v->mcprpc = 0;
    Json *err = jsonget(msg, "error");
    Json *res = jsonget(msg, "result");
    if (err->type != JSON_MISSING) {
        relaymcpreply(v, &scratch, {}, (i32)jsonint(jsonget(err, "code"), -32603),
                      mcperror(&scratch, err));
    } else {
        relaymcpreply(v, &scratch, res->type==JSON_OBJECT ? res->raw : Str("{}"), 0, {});
    }
}

// A served call failed at the server (mcpcallfail): it stopped, or
// failed, while the call waited.
static void relaymcpfail(Engine *e, Arena scratch, u64 serial, Str why)
{
    RelayServe *v = relaymcpserve(e, serial);
    if (v) {
        v->mcprpc = 0;
        relaymcperrresult(v, &scratch, why);
    }
}

// Its message, the server ready, or not to be: answered, or a call sent.
static void relaymcpgo(Engine *e, Arena scratch, RelayServe *v)
{
    Str        name = cuthead(v->path, 4);
    Str        why  = {};
    McpServer *m    = mcpstartlist(e, &scratch, name, &why);
    i64        now  = os_ticks(e->os);
    v->mcpsrv = m;
    if (m) {
        // Kept up ten minutes past each message, as this engine cannot
        // see the thin engine's sessions
        i64 by = now + 10*e->minute;
        m->relayuse = m->relayuse>by ? m->relayuse : by;
    }
    if (!m || m->state==MCP_FAILED) {
        Str here = relayhere(e, &scratch);
        Str msg  = m && m->needauth
                 ? concat(&scratch, concat(&scratch, concat(&scratch, "sign in to it on ", here),
                                           ": Settings, at mcp "), name)
                 : concat(&scratch, concat(&scratch, concat(&scratch, "it can't run on ", here),
                                           ": "), why.len ? why : m->err);
        if (!m && why=="it needs you to sign in") {
            msg = concat(&scratch, concat(&scratch, concat(&scratch, "sign in to it on ", here),
                                          ": Settings, at mcp "), name);
        }
        if (v->mcpmethod == "tools/call") {
            relaymcperrresult(v, &scratch, concat(&scratch, concat(&scratch,
                              concat(&scratch, "The MCP server ", name), " failed: "), msg));
        } else {
            relaymcpreply(v, &scratch, {}, -32603, msg);
        }
        return;
    } else if (m->state != MCP_READY) {
        v->mcpwait = 1;  // relaymcpwake
        return;
    }
    v->mcpwait = 0;

    if (v->mcpmethod == "initialize") {
        Str     here = relayhere(e, &scratch);
        Buf     ib(&scratch, 256 + m->instr.len);
        print(&ib, "This server's tools run on ");
        print(&ib, here);
        print(&ib, ", the computer relaying this session, not on this machine.");
        if (m->instr.len) {
            print(&ib, "\n\n");
            print(&ib, m->instr);
        }
        Buf     b(&scratch, 512 + 2*ib.len);
        JsonOut w = {&b};
        putobject(&w);
        putstrkey(&w, "protocolVersion", m->version);
        putkey(&w, "capabilities");
        putobject(&w);
        putkey(&w, "tools");
        putobject(&w);
        putend(&w);
        putend(&w);
        putkey(&w, "serverInfo");
        putobject(&w);
        putstrkey(&w, "name", name);
        putstrkey(&w, "version", "relayed");
        putend(&w);
        putstrkey(&w, "instructions", finish(&ib));
        putend(&w);
        relaymcpreply(v, &scratch, finish(&b), 0, {});
        return;

    } else if (v->mcpmethod == "tools/list") {
        // Its kept tools, from the cursor's index, in pages of a MiB
        Json *params = jsonparse(&scratch, v->mcpparams).root;
        Int   from   = parseint(jsonstr(jsonget(params, "cursor")));
        iz    at     = from.ok && from.val>0 ? (iz)from.val : 0;
        Buf   b(&scratch, 1<<12);
        JsonOut w = {&b};
        putobject(&w);
        putkey(&w, "tools");
        putarray(&w);
        iz i = at;
        for (; i < m->tools.len; i++) {
            McpTool *t = &m->tools[i];
            if (b.len > (iz)1<<20) {
                break;
            } else if (!mcpkept(e, name, t->tool)) {
                continue;
            }
            putobject(&w);
            putstrkey(&w, "name", t->tool);
            if (t->desc.len) {
                putstrkey(&w, "description", t->desc);
            }
            putkey(&w, "inputSchema");
            putraw(&w, t->schema.len ? t->schema : Str("{\"type\":\"object\"}"));
            if (t->ro) {
                putkey(&w, "annotations");
                putobject(&w);
                putkey(&w, "readOnlyHint");
                putbool(&w, 1);
                putend(&w);
            }
            putend(&w);
        }
        putend(&w);
        if (i < m->tools.len) {
            Buf c(&scratch, 24);
            print(&c, (i64)i);
            putstrkey(&w, "nextCursor", finish(&c));
        }
        putend(&w);
        relaymcpreply(v, &scratch, finish(&b), 0, {});
        return;
    }

    // tools/call: a kept tool it listed, sent on
    Json    *params = jsonparse(&scratch, v->mcpparams).root;
    Str      tool   = jsonstr(jsonget(params, "name"));
    McpTool *t      = 0;
    for (iz i = 0; !t && i < m->tools.len; i++) {
        t = m->tools[i].tool==tool ? &m->tools[i] : 0;
    }
    if (!t || !mcpkept(e, name, tool)) {
        Str why2 = concat(&scratch, concat(&scratch, "no tool named ", tool),
                          concat(&scratch, " is offered here by ", name));
        relaymcpreply(v, &scratch, {}, -32602, why2);
        return;
    }
    Json   *args = jsonget(params, "arguments");
    Buf     b(&scratch, 256 + v->mcpparams.len);
    JsonOut w = {&b};
    putobject(&w);
    putstrkey(&w, "name", tool);
    putkey(&w, "arguments");
    putraw(&w, args->type==JSON_OBJECT ? args->raw : Str("{}"));
    putend(&w);
    i64 id = mcprequest(e, scratch, m, MCPREQ_RELAY, "tools/call", finish(&b));
    if (!id) {
        mcpfail(e, scratch, m, "it stopped taking messages");
        relaymcperrresult(v, &scratch, concat(&scratch, concat(&scratch, "The MCP server ", name),
                                             " failed, so the call was not made"));
        return;
    }
    for (iz i = 0; i < m->pending.len; i++) {
        if (m->pending[i].id == id) {
            m->pending.data[i].serve = v->serial;
        }
    }
    v->mcprpc = id;
    v->mcpby  = now + m->callms*MS;
}

// A server became ready, or failed: the messages waiting on it go on.
static void relaymcpwake(Engine *e, Arena scratch, McpServer *m)
{
    for (RelayServe *v = e->relay->serves; v; v = v->next) {
        if (v->mcp && v->mcpwait && v->mcpsrv==m && !v->done) {
            v->mcpwait = 0;
            relaymcpgo(e, scratch, v);
        }
    }
}

// mcp/NAME: one message, its body, to a server this computer offers.
static void relaymcp(Engine *e, Arena scratch, RelayServe *v)
{
    Str name = cuthead(v->path, 4);
    v->serial = ++e->relay->serial;
    if (!relaymcpoffered(e, name)) {
        relayfinish(v, "connect", concat(&scratch, concat(&scratch, "no MCP server named ", name),
                                         " is offered here"));
        return;
    }
    Json *j      = jsonparse(&scratch, v->body).root;
    Json *method = jsonget(j, "method");
    Json *id     = jsonget(j, "id");
    if (j->type != JSON_OBJECT) {
        relaymcpreply(v, &scratch, {}, -32700, "not a JSON-RPC message");
        return;
    } else if (method->type!=JSON_STRING || id->type==JSON_MISSING || id->type==JSON_NULL) {
        relaymcpbody(v, 202, {});  // a notification, or a response: noted
        return;
    }
    Json *params = jsonget(j, "params");
    v->mcpid     = clone(&v->arena, id->raw);
    v->mcpmethod = clone(&v->arena, jsonstr(method));
    v->mcpparams = clone(&v->arena, params->type==JSON_OBJECT ? params->raw : Str("{}"));
    if (v->mcpmethod == "ping") {
        relaymcpreply(v, &scratch, "{}", 0, {});
    } else if (v->mcpmethod!="initialize" && v->mcpmethod!="tools/list" &&
               v->mcpmethod!="tools/call") {
        relaymcpreply(v, &scratch, {}, -32601, "method not supported");
    } else {
        relaymcpgo(e, scratch, v);
    }
}

static void relayserve(Engine *e, Arena scratch, Json *j, i64 cid, Str origin,
                       HostLink *far)
{
    Relay *r = e->relay;
    if (jsonflag(jsonget(j, "cancel"), 0)) {
        for (RelayServe *v = r->serves; v; v = v->next) {
            b32 mine = cid ? v->cid==cid && (!origin.len || v->origin==origin)
                           : v->origin==origin;
            if (mine && !v->done) {
                relayservecancel(e, v);
            }
        }
        return;
    } else if (cid<=0 || origin.len>256) {
        return;
    }

    i32         part = (i32)jsonint(jsonget(j, "part"), -1);
    RelayServe *v    = relayservebycid(e, origin, cid);
    if (!v && part==0) {
        iz   max   = relaybodymax();
        i64  len   = jsonint(jsonget(j, "len"), -1);
        i64  size  = jsonint(jsonget(j, "size"), -1);
        i64  zlen  = jsonint(jsonget(j, "zlen"), 0);
        i64  parts = jsonint(jsonget(j, "parts"), 0);
        i64  total = zlen ? zlen : size;
        b32  sound = len>=0 && len<=max && size>=0 && size<=max &&
                     zlen>=0 && zlen<=size+size/8+64 &&
                     parts>=1 && parts<=total/RELAY_PART+1 &&
                     relayplain(jsonstr(jsonget(j, "session")), 256) &&
                     relayplain(jsonstr(jsonget(j, "path")), 4096) &&
                     relayplain(jsonstr(jsonget(j, "method")), 16) &&
                     relayplain(jsonstr(jsonget(j, "accept")), 256) &&
                     relayplain(jsonstr(jsonget(j, "model")), 1024);
        Region *mem = sound ? os_reserve(e->os, (iz)(total + size + len) + (1<<20) + RELAY_HOLD) : 0;
        if (!mem) {
            // Unsound, or no memory for it: answered at once, from
            // scratch (a call never made)
            Buf   b(&scratch, 256 + origin.len);
            EvOut w = relaydatabegin(e, &b, far, cid, origin);
            putkey(&w.json, "done");
            putobject(&w.json);
            putstrkey(&w.json, "err", "lost");
            putstrkey(&w.json, "text", sound ? Str("out of memory") : Str("an unsound relayed call"));
            putend(&w.json);
            if (far) {
                farrelay(far, evend(&w));  // or never: the call ends there
            } else {
                emit(e, evend(&w));
            }
            return;
        }
        Arena a = newarena(mem);
        v = alloc<RelayServe>(&a);
        v->arena   = a;
        v->mem     = mem;
        v->cid     = cid;
        v->far     = far;
        v->origin  = clone(&v->arena, origin);
        v->session = clone(&v->arena, jsonstr(jsonget(j, "session")));
        v->path    = clone(&v->arena, jsonstr(jsonget(j, "path")));
        v->method  = clone(&v->arena, jsonstr(jsonget(j, "method")));
        v->accept  = clone(&v->arena, jsonstr(jsonget(j, "accept")));
        v->beta    = jsonstr(jsonget(j, "beta"))==anbeta ? anbeta : Str{};
        v->model   = clone(&v->arena, jsonstr(jsonget(j, "model")));
        i64 readms = jsonint(jsonget(j, "readms"), 0);
        v->readms  = (i32)(readms>0 && readms<3600000 ? readms : 0);
        v->keep    = jsonflag(jsonget(j, "keep"), 0);
        {
            // What a copilot request is, as the thin engine says, but
            // only Copilot's own words
            Str ini = jsonstr(jsonget(j, "initiator"));
            Str act = jsonstr(jsonget(j, "interaction"));
            if ((ini=="user" || ini=="agent") && startswith(act, "conversation-") &&
                    act.len<=40 && relayname(act)) {
                v->hint.initiator   = clone(&v->arena, ini);
                v->hint.interaction = clone(&v->arena, act);
                v->hint.vision      = jsonflag(jsonget(j, "vision"), 0);
            }
        }
        v->base    = relayhex(jsonstr(jsonget(j, "base")));
        v->len     = (iz)len;
        v->size    = (iz)size;
        v->zlen    = (iz)zlen;
        v->parts   = (i32)parts;
        v->data    = Buf(&v->arena, (iz)total + 1);
        v->hold    = alloc<u8>(&v->arena, RELAY_HOLD);
        v->errbody = Buf(&v->arena, 1<<12);
        v->next    = r->serves;
        r->serves  = v;

        // Only its own endpoints, of the kind asked, at their API's paths,
        // or a web search, with its own service
        // An older thin engine names no kind, only whether anthropic
        Str name = jsonstr(jsonget(j, "endpoint"));
        Str kn   = jsonstr(jsonget(j, "kind"));
        i32 kind = kn.len ? epkindof(kn) :
                   jsonflag(jsonget(j, "anthropic"), 0) ? EP_ANTHROPIC : EP_OPENAI;
        b32 known = !kn.len || epkindname(kind)==kn;
        b32 ok   = relayname(name) && endpointconf(e, &v->arena, name, &v->ep) &&
                   v->ep.name==name && (!v->ep.relay.len || epwindow(e, &v->ep));
        i32 svc  = websearchservice(e);
        v->search = v->path=="search";
        v->fetch  = v->path=="fetch";
        v->skill  = startswith(v->path, "skill/");
        v->plughttp = startswith(v->path, "plugin/") && endswith(v->path, "/http");
        v->plugmod  = startswith(v->path, "plugin/") && !v->plughttp;
        v->mcp      = startswith(v->path, "mcp/");
        if (v->mcp) {
            if (v->method != "POST") {
                relayfinish(v, "connect", "not an MCP server's message");
            } else if (far && !farskills(far)) {
                relayfinish(v, "connect", "this container has no network, so it reaches "
                                          "none of this computer's MCP servers");
            }
        } else if (v->plugmod || v->plughttp) {
            if (v->method != (v->plugmod ? Str("GET") : Str("POST"))) {
                relayfinish(v, "connect", "not a plugin's call");
            } else if (v->plughttp && far && !farskills(far)) {
                relayfinish(v, "connect", "this container has no network, so its plugins "
                                          "reach none");
            }
        } else if (v->skill) {
            v->invoked = !far && jsonflag(jsonget(j, "invoked"), 0);
            if (v->method != "GET") {
                relayfinish(v, "connect", "not a skill's fetch");
            }
        } else if (v->search) {
            Str why = svc==WEBS_NONE || svc==WEBS_RELAY ? Str("web search is off here")
                                                        : webunready(e, &scratch);
            if (v->method!="POST" || why.len) {
                relayfinish(v, "connect", why.len ? why : Str("not a search"));
            }
        } else if (v->fetch) {
            Str why = cfgwebfetch(e->cfg) ? Str{} : Str("reading web pages is off there");
            if (v->method!="POST" || why.len) {
                relayfinish(v, "connect", why.len ? why : Str("not a page's read"));
            }
        } else if (!ok) {
            relayfinish(v, "connect", concat(&scratch, "no endpoint here is named ", name));
        } else if (!known || v->ep.kind!=kind) {
            relayfinish(v, "connect", concat(&scratch, name, " is of another kind here"));
        } else if (!relaypath(v->path, v->method)) {
            relayfinish(v, "connect", "not a call relayed calls may make");
        } else if (cut(v->path, '?').head == "v1/chat/completions/forget") {
            if (v->ep.kind != EP_BUILTIN) {
                relayfinish(v, "connect", "not a call relayed calls may make");
            } else {
                // The far session is gone: so is its delta base here
                Str key = concat(&scratch, concat(&scratch, v->origin, " "), v->session);
                relaydropbase(e, key);
            }
        }
    }
    if (!v || v->done || part!=v->got) {
        return;  // a late part of one that failed, or out of order
    }

    Unbase64 d = unbase64(&scratch, jsonstr(jsonget(j, "data")));
    if (!d.ok || d.data.len>RELAY_PART || v->data.len+d.data.len>v->data.cap-1) {
        relayfinish(v, "lost", "an unsound part of a relayed call");
        return;
    }
    print(&v->data, d.data);
    if (++v->got < v->parts) {
        return;
    }
    Str why = {};
    v->body = relaybody(e, v, &why);
    if (!v->body.data) {
        relayfinish(v, why, why=="nobase" ? Str("no base for the delta") :
                                            Str("an unsound relayed call"));
        return;
    }
    if (v->search) {
        relaysearch(e, scratch, v);
        return;
    } else if (v->fetch) {
        relayfetch(e, scratch, v);
        return;
    } else if (v->skill) {
        relayskill(e, scratch, v);
        return;
    } else if (v->plugmod) {
        relayplugmod(e, scratch, v);
        return;
    } else if (v->plughttp) {
        relayplughttp(e, scratch, v);
        return;
    } else if (v->mcp) {
        relaymcp(e, scratch, v);
        return;
    }
    Str p = cut(v->path, '?').head;
    v->admits = p=="v1/messages" || p=="v1/chat/completions" || p=="v1/responses";
    if (v->admits) {
        relayadmit(e, scratch, v);
    } else {
        v->go = 1;
    }
}

// relay.call {cid, origin, ...}: part of a thin engine's call, which
// its client passed on.
static void relaycall(Engine *e, Arena scratch, Json *j)
{
    i64 cid    = jsonint(jsonget(j, "cid"), 0);
    Str origin = jsonstr(jsonget(j, "origin"));
    relayserve(e, scratch, j, cid, origin, 0);
}

// A served call's end is gone: its calls are cancelled, and nothing more
// of them is sent.
static void relaydropfar(Engine *e, HostLink *far)
{
    for (RelayServe *v = e->relay->serves; v; v = v->next) {
        if (v->far == far) {
            v->dropped = 1;
            if (!v->done) {
                relayservecancel(e, v);
            }
        }
    }
}

// A record of a served call's request. Returns 0 if it is not one.
static b32 relayrecord(Engine *e, Arena scratch, Record r)
{
    RelayServe *v = 0;
    for (RelayServe *t = e->relay->serves; r.id && !v && t; t = t->next) {
        v = t->httpid==r.id || (t->web && t->web->hid==r.id) ? t : 0;
    }
    if (!v) {
        return 0;
    } else if (v->web) {
        webrecord(e, v->web, scratch, r);
        return 1;
    }
    switch (r.type) {
    case HTTP_HEAD: {
        Str head = cuthead(r.data, 4);
        head = v->plughttp ? webredact(&scratch, head, v->secrets) : head;
        v->status  = get32(r.data);
        v->headers = clone(&v->arena, head);
        v->head    = 1;
        v->sent    = 0;
    } break;
    case HTTP_BODY:
        if (v->status>=400 && v->errbody.len+r.data.len<=v->errbody.cap) {
            print(&v->errbody, r.data);
        }
        if (v->held+r.data.len > RELAY_HOLD) {
            // Its client takes it too slowly: let it go, as lost
            if (v->rc) {
                relaycancel(e, v->rc);
            } else {
                os_httpcancel(e->os, v->http);
            }
            relayfinish(v, "lost", "the relayed response was taken too slowly");
            break;
        }
        copybytes(v->hold+v->held, r.data.data, r.data.len);
        v->held += r.data.len;
        if (v->plughttp) {
            v->pend += r.data.len;
            relayredact(v, scratch, 0);
        }
        break;
    case HTTP_DONE: {
        if (v->rc) {
            relayfree(e, v->rc);
        } else {
            os_httpfree(e->os, v->http);
        }
        v->http   = 0;
        v->rc     = 0;
        v->httpid = 0;
        if (v->slot==SLOT_HELD && contains(finish(&v->errbody), "Context size has been exceeded")) {
            // As fail does for a session's: llama.cpp's shared pool is full
            admshrink(v->point, v->slotmodel, v->admepoch, os_ticks(e->os),
                      scaled(e, ADM_CALM));
        }
        relayrelease(e, v);
        if (v->status==200 && v->method=="GET" && cut(v->path, '?').head=="v1/models") {
            Arena a = scratch;
            notekinds(e, a, v->ep.url, Str(v->hold, v->held));
        }
        Str text = cuthead(r.data, 4);
        if (v->plughttp) {
            relayredact(v, scratch, 1);
            text = webredact(&scratch, text, v->secrets);
        }
        relayfinish(v, relayerrname(get32(r.data)), text);
    } break;
    }
    return 1;
}


// Records out, held back while the host's inbox is too full for them

// Post a line only if it leaves the mailbox half free (mailroom), or a
// served call's for a hostlink, only if its link has room (farrelay).
static b32 relayemit(Engine *e, Str line, RelayServe *v = 0)
{
    if (v && v->far) {
        b32 ok = farrelay(v->far, line);
        e->relay->farheld |= !ok;
        return ok;
    } else if (!mailroom(e->out, line.len)) {
        e->relay->held = 1;
        return 0;
    }
    emit(e, line);
    return 1;
}

// The relay record of c's next part, of at most part bytes, at time ts:
// the first also says what the call is, in the keys relaycallkeys names.
static Str relaypartline(Arena *a, RelayCall *c, iz part, i64 ts)
{
    iz    off  = (iz)c->sent * part;
    iz    n    = c->data.len-off<part ? c->data.len-off : part;
    Str   data = base64(a, Str(c->data.data+off, n));
    Buf   b(a, 1024 + data.len + c->sid.len + c->path.len + c->model.len);
    EvOut w = evbegin(&b, {}, 0, ts, EV_RELAY);
    putintkey(&w.json, "rid", (i64)c->id);
    putintkey(&w.json, "peer", c->peer);
    if (!c->sent) {
        putstrkey(&w.json, "session", c->sid);
        putstrkey(&w.json, "endpoint", c->endpoint);
        putintkey(&w.json, "anthropic", c->kind==EP_ANTHROPIC);  // older engines'
        putstrkey(&w.json, "kind", epkindname(c->kind));
        putstrkey(&w.json, "path", c->path);
        putstrkey(&w.json, "method", c->method);
        putstrkey(&w.json, "accept", c->accept);
        if (c->beta.len) {
            putstrkey(&w.json, "beta", c->beta);
        }
        putstrkey(&w.json, "model", c->model);
        putintkey(&w.json, "readms", c->readms);
        if (c->hint.initiator.len) {
            putstrkey(&w.json, "initiator", c->hint.initiator);
            putstrkey(&w.json, "interaction", c->hint.interaction);
            if (c->hint.vision) {
                putintkey(&w.json, "vision", 1);
            }
        }
        if (c->keep) {
            putintkey(&w.json, "keep", 1);
        }
        if (c->base) {
            Buf h(a, 16);
            printhex(&h, c->base, 16);
            putstrkey(&w.json, "base", finish(&h));
        }
        putintkey(&w.json, "len", c->len);
        putintkey(&w.json, "size", c->size);
        if (c->zlen) {
            putintkey(&w.json, "zlen", c->zlen);
        }
    }
    putintkey(&w.json, "part", c->sent);
    putintkey(&w.json, "parts", c->parts);
    putstrkey(&w.json, "data", data);
    return evend(&w);
}

static Str relaypart(Engine *e, Arena *a, RelayCall *c)
{
    return relaypartline(a, c, e->relay->part, os_time(e->os));
}

static Str relayout(Engine *e, Arena *a, RelayServe *v, Str key)
{
    Buf   b(a, 1024 + v->origin.len + v->headers.len + v->text.len);
    EvOut w = relaydatabegin(e, &b, v->far, v->cid, v->origin);
    putkey(&w.json, key);
    if (key == "queued") {
        putobject(&w.json);
        putintkey(&w.json, "pos", v->qpos);
        putintkey(&w.json, "len", v->qlen);
        putend(&w.json);
    } else if (key == "sent") {
        putint(&w.json, 1);
    } else if (key == "head") {
        putobject(&w.json);
        putintkey(&w.json, "status", v->status);
        putstrkey(&w.json, "headers", v->headers);
        putend(&w.json);
    } else if (key == "body") {
        iz ready = v->held - v->pend;
        iz n     = ready<RELAY_PART ? ready : (iz)RELAY_PART;
        putstr(&w.json, base64(a, Str(v->hold, n)));
    } else {
        putobject(&w.json);
        putstrkey(&w.json, "err", v->err);
        putstrkey(&w.json, "text", v->text);
        putend(&w.json);
    }
    return evend(&w);
}

// What a served call has to send back, in order, while there is room.
static b32 relayserveout(Engine *e, Arena scratch, RelayServe *v)
{
    if (v->dropped) {
        v->queued   = v->sent = v->head = 0;
        v->held     = v->pend = 0;
        v->finished = v->done;
        return 1;
    }
    if (v->queued) {
        if (!relayemit(e, relayout(e, &scratch, v, "queued"), v)) return 0;
        v->queued = 0;
    }
    if (v->sent) {
        if (!relayemit(e, relayout(e, &scratch, v, "sent"), v)) return 0;
        v->sent = 0;
    }
    if (v->head) {
        if (!relayemit(e, relayout(e, &scratch, v, "head"), v)) return 0;
        v->head = 0;
    }
    while (v->held > v->pend) {
        Arena a = scratch;
        if (!relayemit(e, relayout(e, &a, v, "body"), v)) return 0;
        iz ready = v->held - v->pend;
        iz n     = ready<RELAY_PART ? ready : (iz)RELAY_PART;
        v->held -= n;
        if (v->held) __builtin_memmove(v->hold, v->hold+n, (uz)v->held);  // overlaps
    }
    if (v->done && !v->finished) {
        if (!relayemit(e, relayout(e, &scratch, v, "done"), v)) return 0;
        v->finished = 1;
    }
    return 1;
}

// Each pass: calls fail as they must, parts go as there is room, served
// calls go once admitted and answer, and what has ended goes.
static void relaytick(Engine *e, Arena scratch)
{
    Relay *r = e->relay;
    r->held    = 0;
    r->farheld = 0;
    for (RelayCall *c = r->calls; c; c = c->next) {
        Arena a = scratch;
        if (c->failing && !c->ended) {
            c->failing = 0;
            relaydeliver(e, a, c, HTTP_DONE, c->err, c->why);
        }
        if (c->tell && !r->held) {
            Buf   b(&a, 256);
            EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_RELAY);
            putintkey(&w.json, "rid", (i64)c->id);
            putintkey(&w.json, "peer", c->peer);
            putintkey(&w.json, "cancel", 1);
            c->tell = !relayemit(e, evend(&w));
        }
        while (!c->ended && !r->held && c->sent<c->room && c->sent<c->parts) {
            Arena t = a;
            if (relayemit(e, relaypart(e, &t, c))) {
                c->sent++;
            }
        }
    }
    i64 now = os_ticks(e->os);
    for (RelayServe *v = r->serves; v; v = v->next) {
        if (v->go) {
            relaysend(e, scratch, v);
        }
        if (v->web && now>=v->webby && webdebugged(e, v->web)) {
            webagain(e, v->web);
        } else if (v->web && now>=v->webby) {
            Str text = concat(&scratch, concat(&scratch, "Timed out: ",
                              webwaited(&scratch, v->web)), " did not answer in time.");
            relaysearched(e, scratch, v, "timeout", text, 1);
        }
        if (v->mcp && v->mcpby && !v->done && now>=v->mcpby) {
            relaymcptimeout(e, scratch, v);
        }
        if (!r->held || v->far) {
            relayserveout(e, scratch, v);
        }
    }

    for (RelayCall **p = &r->calls; *p;) {
        RelayCall *c = *p;
        if (c->ended && c->freed && !c->tell) {
            *p = c->next;
            os_release(e->os, c->mem);
        } else {
            p = &c->next;
        }
    }
    for (RelayServe **p = &r->serves; *p;) {
        RelayServe *v = *p;
        if (v->finished && !v->http && !v->rc && !v->web && v->slot==SLOT_NONE) {
            *p = v->next;
            os_release(e->os, v->mem);
        } else {
            p = &v->next;
        }
    }
}

// When relaytick has work: at once, or soon while records are held back.
static i64 relaynext(Engine *e, i64 now)
{
    Relay *r = e->relay;
    b32    work = 0;
    for (RelayCall *c = r->calls; !work && c; c = c->next) {
        work = (c->failing && !c->ended) || c->tell ||
               (!c->ended && c->sent<c->room && c->sent<c->parts) ||
               (c->ended && c->freed);
    }
    i64 next = I64MAX;
    for (RelayServe *v = r->serves; v; v = v->next) {
        work |= v->go || v->queued || v->sent || v->head || v->held ||
                (v->done && !v->finished) || (v->finished && !v->http && !v->rc && !v->web);
        next  = v->web && v->webby<next ? v->webby : next;
        next  = v->mcp && v->mcpby && !v->done && v->mcpby<next ? v->mcpby : next;
    }
    if (!work) {
        return next;
    }
    return r->held || r->farheld ? now + (i64)RELAY_RETRY*MS : now;
}


// The offer: this engine's models, as a thin engine may relay them

// Whether an offer has an endpoint: one with a URL of its own, or the
// built-in model that this computer's window runs.
static b32 relayoffers(Engine *e, Arena scratch, Str name)
{
    Endpoint ep = {};
    return relayname(name) && endpointconf(e, &scratch, name, &ep) &&
           (!ep.relay.len || epwindow(e, &ep));
}

// A model's settings for an offer, into w, flattened through like.
static void relaymodelput(Engine *e, JsonOut *w, Arena scratch, Str name)
{
    Config *cfg = e->cfg;
    putobject(w);
    putstrkey(w, "name", name);
    putkey(w, "settings");
    putobject(w);
    // Its id, which its like gives by default, since like goes
    Str id = cfgmodelid(cfg, name);
    if (!(id == name)) {
        putstrkey(w, "id", id);
    }
    for (iz i = 0; i < countof(cfgschema); i++) {
        CfgKey *k = &cfgschema[i];
        if (!(k->kind=="model") || cfgfamily(k) || !relaymodelkey(k->key) ||
                k->key=="id") {
            continue;
        }
        IniEntry *x = cfgfind(cfg, "model", name, k->key).e;
        if (x && x->line->valbeg<x->line->valend) {
            IniLine *l = x->line;
            putstrkey(w, k->key, Str(l->raw.data+l->valbeg, l->valend-l->valbeg));
        }
    }
    // Template arguments, merged along the chain, as written
    Str chain[CFG_LIKEMAX];
    i32 len = cfglikechain(e->ini, name, chain);
    Slice<IniEntry *> args = {};
    for (i32 i = len-1; i >= 0; i--) {
        IniSection *t = inisection(e->ini, "model", chain[i]);
        for (IniEntry *x = t ? t->keys : 0; x; x = x->next) {
            if (!cfgtemplatename(x->key).len) {
                continue;
            }
            iz k = 0;
            for (; k<args.len && !(args[k]->key==x->key); k++) {}
            if (k == args.len) {
                args = push(&scratch, args, x);
            } else {
                args[k] = x;
            }
        }
    }
    for (iz i = 0; i < args.len; i++) {
        IniLine *l = args[i]->line;
        putstrkey(w, args[i]->key, Str(l->raw.data+l->valbeg, l->valend-l->valbeg));
    }
    putend(w);
    putend(w);
}

// Whether a model offered at ep comes before x's model k, in the order
// relaywindowmodels goes.
static b32 relayseenbefore(Engine *e, Endpoint *ep, RelayEp *x, iz k)
{
    for (RelayPeer *q = e->relay->peers; q; q = q->next) {
        for (iz n = 0; !q->gone && n < q->eps.len; n++) {
            RelayEp *y = &q->eps[n];
            if (!(y->name==ep->relay) || y->kind!=ep->kind) {
                continue;
            }
            for (iz m = 0; m < y->models.len; m++) {
                if (y==x && m==k) {
                    return 0;
                } else if (y->models[m] == x->models[k]) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

// The built-in model's names at ep, as the windows here offered them,
// each once, into w: no listing of it is kept (the window lists it), and
// nothing is allocated, as w may be growing over scratch.
static void relaywindowmodels(Engine *e, JsonOut *w, Endpoint *ep)
{
    for (RelayPeer *p = e->relay->peers; p; p = p->next) {
        for (iz i = 0; !p->gone && i < p->eps.len; i++) {
            RelayEp *x = &p->eps[i];
            if (!(x->name==ep->relay) || x->kind!=ep->kind) {
                continue;
            }
            for (iz k = 0; k < x->models.len; k++) {
                if (!relayseenbefore(e, ep, x, k)) {
                    putstr(w, x->models[k]);
                }
            }
        }
    }
}

// Whether the user's own plugin NAME goes to thin engines: in the file,
// on, and not remote = no, unless this engine is thin itself.
static CfgPlug *relayplugoffered(Engine *e, Str name)
{
    Config  *c = e->cfg;
    CfgPlug *p = c->thin ? 0 : cfgplug(c, name);
    return p && cfgplugown(p) && cfgplugremote(c->ini, c->user, name) ? p : 0;
}

// The skills of a plugin that [skills] turns off here, and those it makes
// the user's alone, by name, if any.
static void relayskillsput(Engine *e, JsonOut *w, Arena scratch, CfgPlug *p)
{
    b32 none = skilldeny(e) != 0;
    Str off  = cfgget(e->cfg, "skills", "", "disabled", 0);
    Str hide = cfgget(e->cfg, "skills", "", "hidden", 0);
    Slice<Str> lists[2] = {};
    for (iz i = 0; i < p->skills.len; i++) {
        Str name = p->skills[i].name;
        if (none || skillnamed(scratch, off, name)) {
            lists[0] = push(&scratch, lists[0], name);
        } else if (skillnamed(scratch, hide, name)) {
            lists[1] = push(&scratch, lists[1], name);
        }
    }
    static Str const keys[] = {"skills_off", "skills_hidden"};
    for (i32 k = 0; k < countof(lists); k++) {
        if (lists[k].len) {
            putkey(w, keys[k]);
            putarray(w);
            for (iz i = 0; i < lists[k].len; i++) {
                putstr(w, lists[k][i]);
            }
            putend(w);
        }
    }
}

// The plugins thin engines get (relayparseplugs), each as plugread has
// it, but for its secrets' values, which stay here: the names of those
// set go, as the engine fills a request's here (relayplughttp). With
// net 0, its host has no network, and gets none through this one. One
// that can't be delivered goes with why, its calls asked about there.
// [skills] here counts for a plugin's skills there too, as it does for
// the user's own that are shared.
static void relayplugsput(Engine *e, JsonOut *w, Arena scratch, b32 net)
{
    Config *c     = e->cfg;
    iz      bytes = 0;
    i32     n     = 0;
    putkey(w, "plugins");
    putarray(w);
    for (iz i = 0; i<c->plugs.len && n<RELAY_PLUGS; i++) {
        CfgPlug *p = &c->plugs[i];
        if (!relayplugoffered(e, p->name)) {
            continue;
        }
        Arena    a    = scratch;
        PlugConf conf = plugread(e, &a, p->name);
        bytes += p->manifest.len + conf.config.len;
        if (bytes > RELAY_PLUGBYTES) {
            break;
        }
        Str bad = p->problem.len ? p->problem
                : !p->sha.len    ? Str("its module can't be read")
                : p->size>PLUG_GIFTMAX ? Str("its module is too big to deliver (8 MB at most)")
                : Str{};
        putobject(w);
        putstrkey(w, "name", p->name);
        if (bad.len) {
            putstrkey(w, "problem", bad);
        } else {
            putstrkey(w, "sha256", p->sha);
            putintkey(w, "size", p->size);
        }
        if (p->manifest.data) {
            putstrkey(w, "manifest", p->manifest);
        }
        putintkey(w, "judge", p->judge);
        putintkey(w, "observe", p->observe);
        putstrkey(w, "offer", trim(cfgget(c, "plugin", p->name, "offer", 0)));
        relayskillsput(e, w, a, p);
        putkey(w, "config");
        putraw(w, conf.config.len ? conf.config : Str("{}"));
        putkey(w, "secrets");
        putarray(w);
        for (iz k = 0; k < conf.secretnames.len; k++) {
            if (conf.secretvalues[k].len) {
                putstr(w, conf.secretnames[k]);
            }
        }
        putend(w);
        putintkey(w, "fuel", conf.fuel);
        putintkey(w, "timeout", conf.timeout);
        putintkey(w, "tool_timeout", conf.tooltimeout);
        IniEntry *mem = cfgfind(c, "plugin", p->name, "memory").e;
        if (mem && trim(mem->value).len) {
            putintkey(w, "memory", conf.memory);  // else the manifest's, or that
                                                  // engine's own default
        }
        putkey(w, "hosts");
        putarray(w);
        for (iz k = 0; k < conf.hosts.len; k++) {
            putstr(w, conf.hosts[k]);
        }
        putend(w);
        putintkey(w, "net", net);
        putend(w);
        n++;
    }
    putend(w);
}


// Whether thin engines may use an MCP server of this engine's own
// configuration (relaymcp): one its section defines here, by a command
// or a url, turned on, and not kept home (remote = no), whose name an
// offer may carry. None of a thin engine, whose are another's.
static b32 relaymcpoffered(Engine *e, Str name)
{
    Config *c   = e->cfg;
    Str     url = trim(cfgget(c, "mcp", name, "url", 0));
    Str     cmd = trim(cfgget(c, "mcp", name, "command", 0));
    return !c->thin && relayname(name) && (cmd.len || (url.len && !startswith(url, "relay:"))) &&
           cfgbool(trim(cfgget(c, "mcp", name, "enabled", 0)))!=0 &&
           cfgbool(trim(cfgget(c, "mcp", name, "remote", 0)))!=0;
}

// The MCP servers thin engines may use, for their layers (relayparse):
// each one's description, whether it starts lazily here, whether it is
// trusted here (at its configured url, approved, as mcptrusts has it),
// and its timeouts, in seconds. Nothing when there are none.
static void relaymcpput(Engine *e, JsonOut *w, Arena scratch)
{
    Config    *c     = e->cfg;
    Slice<Str> names = mcpnames(e, &scratch);
    b32        any   = 0;
    i32        n     = 0;
    for (iz i = 0; i<names.len && n<RELAY_MCPS; i++) {
        Str name = names[i];
        if (!relaymcpoffered(e, name)) {
            continue;
        }
        if (!any) {
            putkey(w, "mcp");
            putarray(w);
            any = 1;
        }
        Str url   = trim(cfgget(c, "mcp", name, "url", 0));
        b32 trust = cfgtrusts(c, name) &&
                    (!url.len || !apprpending(e, &scratch, "mcp", name, url).len);
        Str desc  = trim(cfgget(c, "mcp", name, "description", 0));
        putobject(w);
        putstrkey(w, "name", name);
        if (desc.len) {
            putstrkey(w, "description", desc);
        }
        if (mcplazy(e, name)) {
            putintkey(w, "lazy", 1);
        }
        if (trust) {
            putintkey(w, "trust", 1);
        }
        putintkey(w, "timeout", cfgms(c, "mcp", name, "timeout", 0)/1000);
        putintkey(w, "startup_timeout", cfgms(c, "mcp", name, "startup_timeout", 0)/1000);
        putend(w);
        n++;
    }
    if (any) {
        putend(w);
    }
}


// An offer, for relay.offer, into w: each endpoint that has a URL of its
// own, its settings that a thin engine needs, and the models its last
// listing gave, but never its URL or key; each [model] section flattened
// through like, and for each offered endpoint whose chain differs there,
// its ENDPOINT/MODEL too, as like no longer joins the two; the defaults;
// whether it searches, and reads pages; the user's own skills it shares
// (ownskills), by name and description; and for a hostlink (link), own,
// its token, for the sessions it made alone. Scanning skills takes some
// scratch.
static void relayofferput(Engine *e, JsonOut *w, Arena scratch, Str own, HostLink *link)
{
    Config *cfg = e->cfg;
    putobject(w);
    putstrkey(w, "machine", cut(os_hostname(e->os, &scratch), '.').head);
    if (own.len) {
        putstrkey(w, "own", own);
    }
    Str dep = trim(cfgget(cfg, "", "", "endpoint", 0));
    Str dmo = trim(cfgget(cfg, "", "", "model", 0));
    i32 web = websearchservice(e);
    putintkey(w, "search", web!=WEBS_NONE && web!=WEBS_RELAY);
    putintkey(w, "fetch", cfgwebfetch(cfg));
    // A thin engine with none of its own takes it, but in a container,
    // its own boundary, it does not (the window strips it for its own)
    if (!link || !farctr(link)) {
        Str m = trim(cfgget(cfg, "sandbox", "", "mode", 0));
        putstrkey(w, "sandbox", sbmodenames[sbrankof(m)]);
        putstrkey(w, "network",
                  sbnetnames[sbnetof(cfgget(cfg, "sandbox", "", "network", 0))]);
    }

    // None for a container with no network (farskills), and for any
    // hostlink none of the user's alone: only /NAME invokes those
    if (!link || farskills(link)) {
        Arena        a    = scratch;
        Slice<Skill> list = ownskills(e, &a, link != 0);
        if (list.len) {
            putkey(w, "skills");
            putarray(w);
            for (iz i = 0; i < list.len; i++) {
                putobject(w);
                putstrkey(w, "name", list[i].name);
                putstrkey(w, "description", list[i].desc);
                if (list[i].hidden) {
                    putintkey(w, "hidden", 1);
                }
                putend(w);
            }
            putend(w);
        }
    }

    relayplugsput(e, w, scratch, !link || farskills(link));
    if (!link || farskills(link)) {
        relaymcpput(e, w, scratch);  // none to a container with no network
    }

    b32 named = 0;
    putkey(w, "endpoints");
    putarray(w);
    for (IniSection *s = inifirst(e->ini, "endpoint"); s; s = ininext(s)) {
        Arena    a  = scratch;
        Endpoint ep = {};
        if (!relayoffers(e, a, s->name)) {
            continue;  // relays do not chain
        }
        endpointconf(e, &a, s->name, &ep);
        Url u     = parseurl(ep.url);
        b32 local = (u.ok && localhost(u.host)) || epwindow(e, &ep);
        named |= s->name == dep;
        putobject(w);
        putstrkey(w, "name", s->name);
        putstrkey(w, "kind", epkindname(ep.kind));
        if (ep.kind==EP_ANTHROPIC && !local && u.ok &&
                equalfold(u.host, "api.anthropic.com")) {
            // Its requests may define tools inline (inlineok)
            putkey(w, "betas");
            putarray(w);
            putstr(w, anbeta);
            putend(w);
        }
        for (iz i = 0; i < countof(relayepkeys); i++) {
            // In plain seconds, as an older engine reads them (#59)
            Str v = trim(cfgget(cfg, "endpoint", s->name, relayepkeys[i], local));
            Buf p(&a, v.len+16);
            for (Str rest = v; rest.len;) {
                Str word = cfgnextword(&rest);
                if (word.len) {
                    print(&p, p.len ? Str(" ") : Str(""));
                    print(&p, secsplain(&a, word));
                }
            }
            putstrkey(w, relayepkeys[i], finish(&p));
        }
        putkey(w, "models");
        putarray(w);
        Str *list = upsert(&e->listings, ep.url, (Arena *)0);
        if (epwindow(e, &ep) && !(list && list->len)) {
            relaywindowmodels(e, w, &ep);
        }
        for (Str rest = list ? *list : Str{}; rest.len;) {
            Cut c = cut(rest, '\n');
            if (c.head.len) {
                putstr(w, c.head);
            }
            rest = c.tail;
        }
        putend(w);
        putend(w);
    }
    putend(w);
    if (named) {
        putstrkey(w, "endpoint", dep);
    }
    if (dmo.len) {
        putstrkey(w, "model", dmo);
    }

    putkey(w, "models");
    putarray(w);
    for (IniSection *s = inifirst(e->ini, "model"); s; s = ininext(s)) {
        // Each model once, at its first section, plain or qualified
        Str bare  = cfgbaremodel(e->ini, s->name);
        b32 first = bare.len > 0;
        for (IniSection *t = inifirst(e->ini, "model"); first && t!=s; t = ininext(t)) {
            first = !(cfgbaremodel(e->ini, t->name) == bare);
        }
        if (!first) {
            continue;
        }
        if (inisection(e->ini, "model", bare)) {
            relaymodelput(e, w, scratch, bare);
        }
        for (IniSection *p = inifirst(e->ini, "endpoint"); p; p = ininext(p)) {
            if (!relayoffers(e, scratch, p->name)) {
                continue;
            }
            Str q = concat(&scratch, concat(&scratch, p->name, "/"), bare);
            Str chain[CFG_LIKEMAX];
            i32 len  = cfglikechain(e->ini, q, chain);
            b32 qual = 0;
            for (i32 i = 0; i < len; i++) {
                qual |= cfgsplitmodel(e->ini, chain[i]).ok &&
                        inisection(e->ini, "model", chain[i]);
            }
            if (qual) {
                relaymodelput(e, w, scratch, q);
            }
        }
    }
    putend(w);
    putend(w);
}

// offer: the reply's offer, for a client to pass on as relay.offer.
static void cmdoffer(Engine *e, Arena scratch, i64 id)
{
    Arena work = carve(&scratch, (iz)16<<20);  // skills scanned too
    Buf   b(&scratch, 1<<16);
    EvOut w = evbegin(&b, {}, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putkey(&w.json, "offer");
    relayofferput(e, &w.json, work, {}, 0);
    emit(e, evend(&w));
}
