// Command line: prospero run, and prospero --headless
//
//   prospero run [options] PROMPT        one turn, printing protocol records
//   prospero run [options] --resume SID [PROMPT]
//   prospero --headless [options]        protocol v0 on standard I/O
//
// Both drive the engine thread exactly as the GUI will: commands in,
// records out. "run" prints each record as a JSONL line, or readable
// text with --pretty, and exits when the turn ends: 0 when done, 1 on
// error, 3 at the step budget, 130 when cancelled, 2 for usage errors
// (including a session open read-only, in use by another process).
// While background jobs run after a turn that is done, it waits for
// them, through the turns the engine starts by itself to report them,
// and exits with the last turn's code once no job runs and no turn
// follows; quitting kills any job left. It waits likewise for subagents
// in the background, whose reports start a turn.
// Nobody answers asks in a run, so they are denied by policy. Over
// --headless, a frontend that answers them opens sessions attended
// (attended:1 on new and open), as the GUI's --engine=subprocess will;
// when its input ends, the engine stops as for quit. A run prints the
// records of its subagents' sessions too, as JSONL, but --pretty shows
// only its own session's.
//
// This is free and unencumbered software released into the public domain.

static Str cliusage =
"usage: prospero run [options] PROMPT\n"
"       prospero run [options] --resume SID [PROMPT]\n"
"       prospero --headless [options]\n"
"options:\n"
"  -C DIR        working directory (default: the current one)\n"
"  -e ENDPOINT   endpoint URL or configured name\n"
"  -m MODEL      model name\n"
"  -r ROLE       role, a [role] in the configuration, '' for none (run only;\n"
"                default: the configuration's role)\n"
"  -c FILE       configuration file\n"
"  --state DIR   session storage directory\n"
"  --skillsdir DIR  more skills, in DIR (repeatable)\n"
"  --pretty      readable output instead of JSONL (run only)\n";

struct Cli {
    Os      *os;
    Engine  *e;
    Mailbox *out;
    Str      statedir;
    Str      sid;
    Str      model;     // the session's own, for --pretty
    b32      pretty;
    b32      headless;
    b32      quitting;
    i64      lastseq;   // the last durable record printed
    i32      exitcode;
    i32      jobs;      // background jobs running
    b32      turning;   // a turn runs, or one follows
    i64      openid;
    Str      prompt;    // for --resume
    i32      block;     // the delta block printed last, -1 if none
    b32      midline;   // pretty output does not end in a newline
    Arena    keep;      // for the session id and model
    Region  *spare;     // log copies for resyncs
};

static void clicmd(Cli *c, Arena scratch, i32 cmd, i64 id, Str sid, Str key, Str val)
{
    Buf   b(&scratch, 512 + val.len);
    EvOut w = cmdbegin(&b, cmd, id);
    if (sid.len) {
        putkey(&w.json, "sid");
        putstr(&w.json, sid);
    }
    if (key.len) {
        putkey(&w.json, key);
        putstr(&w.json, val);
    }
    enginecmd(c->e, cuttail(evend(&w), 1));
}

static void cliquit(Cli *c, Arena scratch)
{
    if (!c->quitting) {
        c->quitting = 1;
        clicmd(c, scratch, CMD_QUIT, 99, {}, {}, {});
    }
}

static void prettyline(Cli *c)
{
    if (c->midline) {
        os_print(c->os, 1, "\n");
        c->midline = 0;
    }
}

// Indented excerpt of a tool result.
static void prettyexcerpt(Cli *c, Arena scratch, Str text)
{
    Buf b(&scratch, 1024);
    iz  n = 0;
    for (Str rest = text; rest.len; n++) {
        Cut l = cut(rest, '\n');
        rest = l.tail;
        if (n < 12) {
            print(&b, "  ");
            print(&b, l.head.len>200 ? utf8head(l.head, 200) : l.head);
            putbyte(&b, '\n');
        }
    }
    if (n > 12) {
        print(&b, "  ... (");
        print(&b, n - 12);
        print(&b, " more lines)\n");
    }
    os_print(c->os, 1, finish(&b));
}

// A wait for people: "750 ms", "45 s", "15 min".
static void prettywait(Buf *b, i64 ms)
{
    if (ms < 10000) {
        print(b, ms);
        print(b, " ms");
    } else if (ms < 120000) {
        print(b, (ms + 500)/1000);
        print(b, " s");
    } else {
        print(b, (ms + 30000)/60000);
        print(b, " min");
    }
}

static void prettyrecord(Cli *c, Arena scratch, EvRec *r)
{
    Os   *os = c->os;
    Json *j  = r->root;
    Buf   b(&scratch, 1024);
    switch (r->ev) {
    case EV_SESSION:
        c->model = clone(&c->keep, jsonstr(jsonget(j, "model")));
        return;
    case EV_USER: {
        // A skill invoked shows as typed, its instructions left out
        prettyline(c);
        Str skill = jsonstr(jsonget(j, "skill"));
        Str args  = jsonstr(jsonget(j, "args"));
        print(&b, "> ");
        if (skill.len) {
            putbyte(&b, '/');
            print(&b, skill);
            print(&b, args.len ? Str(" ") : Str(""));
            print(&b, args);
        } else {
            print(&b, jsonstr(jsonget(j, "text")));
        }
        print(&b, "\n");
    } break;
    case EV_DELTA: {
        Str kind  = jsonstr(jsonget(j, "kind"));
        i32 block = (i32)jsonint(jsonget(j, "block"), 0);
        if (kind == "args") {
            return;
        }
        if (block != c->block) {
            prettyline(c);
            if (kind == "think") print(&b, "[thinking] ");
            c->block = block;
        }
        print(&b, jsonstr(jsonget(j, "text")));
        c->midline = 1;
    } break;
    case EV_ASSISTANT:
        c->block = -1;
        return;
    case EV_TOOLSTART: {
        prettyline(c);
        Str     name = jsonstr(jsonget(j, "name"));
        Repair  rp   = repairargs(&scratch, jsonstr(jsonget(j, "args")));
        Str     what = name=="shell" ? jsonstr(jsonget(rp.root, "command")) :
                       name=="task"  ? jsonstr(jsonget(rp.root, "description")) :
                       name=="skill" ? jsonstr(jsonget(rp.root, "name")) :
                       name=="open_mcp_server" ? jsonstr(jsonget(rp.root, "server")) :
                       name=="send_message" ? jsonstr(jsonget(rp.root, "to")) :
                       name=="read_session" ? (jsonstr(jsonget(rp.root, "session")).len
                                               ? jsonstr(jsonget(rp.root, "session"))
                                               : Str("this session")) :
                       name=="web_search" ? jsonstr(jsonget(rp.root, "query")) :
                       name=="web_fetch" ? jsonstr(jsonget(rp.root, "url")) :
                       name=="read_terminal" ? jsonget(rp.root, "tab")->raw :
                       jsonstr(jsonget(rp.root, "path"));
        Json   *pt   = jsonget(rp.root, "patch");
        if (name=="edit" && pt->type==JSON_STRING) {
            // A patch names its files inside
            Slice<Str> paths = patchpaths(&scratch, pt->str);
            Buf        p(&scratch, 256);
            for (iz i = 0; i < paths.len; i++) {
                print(&p, i ? Str(", ") : Str(""));
                print(&p, paths[i]);
            }
            what = finish(&p);
        }
        print(&b, "$ ");
        print(&b, name);
        print(&b, ": ");
        print(&b, what.len ? what : jsonstr(jsonget(j, "args")));
        print(&b, "\n");
    } break;
    case EV_TOOLEND:
        prettyline(c);
        os_print(os, 1, concat(&scratch, concat(&scratch, "  [",
                 jsonstr(jsonget(j, "status"))), "]\n"));
        prettyexcerpt(c, scratch, jsonstr(jsonget(j, "text")));
        return;
    case EV_RETRY: {
        // A retry names its target, the next attempt's: a switch to a
        // fallback, or a wait for the same model or the primary
        prettyline(c);
        Str model = jsonstr(jsonget(j, "model"));
        i64 fall  = jsonint(jsonget(j, "fallback"), 0);
        b32 slow  = jsonflag(jsonget(j, "slow"), 0);
        print(&b, jsonflag(jsonget(j, "compact"), 0) ? Str("[compaction: ")
                                                      : Str("["));
        if (fall) {
            print(&b, "switching to fallback ");
            print(&b, fall);
            print(&b, ", ");
            print(&b, model);
        } else {
            print(&b, slow ? Str("slow retry in ") : Str("retry in "));
            prettywait(&b, jsonint(jsonget(j, "delay_ms"), 0));
            if (model.len && (slow || model!=c->model)) {
                print(&b, " on ");
                print(&b, model);
            }
        }
        print(&b, ": ");
        print(&b, jsonstr(jsonget(j, "msg")));
        print(&b, "]\n");
    } break;
    case EV_COMPACT: {
        // With no model, the plugin gave the summary itself
        b32 gave = jsonstr(jsonget(j, "why"))=="plugin" &&
                   jsonget(j, "model")->type!=JSON_STRING;
        prettyline(c);
        print(&b, "[compacted: ");
        if (jsonstr(jsonget(j, "why")) == "plan") {
            print(&b, "context cleared for the approved plan");
        } else if (jsonstr(jsonget(j, "kind")) == "summary") {
            print(&b, gave ? Str("a summary given by the plugin ")
                           : Str("older messages summarized by "));
            print(&b, jsonstr(jsonget(j, gave ? Str("plugin") : Str("model"))));
        } else {
            i64 n = jsonlen(jsonget(j, "elided"));
            print(&b, n);
            print(&b, n==1 ? Str(" old tool output elided")
                           : Str(" old tool outputs elided"));
        }
        print(&b, ", about ");
        print(&b, jsonint(jsonget(j, "before"), 0));
        print(&b, " -> ");
        print(&b, jsonint(jsonget(j, "after"), 0));
        print(&b, " tokens");
        if (jsonstr(jsonget(j, "why")) == "overflow") {
            print(&b, ", since the server found the prompt too long");
        } else if (jsonstr(jsonget(j, "why"))=="plugin" && !gave) {
            print(&b, ", as the plugin ");
            print(&b, jsonstr(jsonget(j, "plugin")));
            print(&b, " asked");
        }
        if (jsonint(jsonget(j, "rebuilt"), 0)) {
            print(&b, "; system prompt rebuilt");
            Str sep = Str(", new ");
            for (Json *x = jsonget(j, "changed")->child; x; x = x->next) {
                print(&b, sep);
                print(&b, jsonstr(x));
                sep = Str(", ");
            }
        }
        print(&b, "]\n");
    } break;
    case EV_NUDGE:
        prettyline(c);
        print(&b, "[nudge: ");
        print(&b, jsonstr(jsonget(j, "kind")));
        print(&b, "]\n");
        break;
    case EV_NOTE:
        prettyline(c);
        print(&b, "[note: ");
        print(&b, jsonstr(jsonget(j, "text")));
        print(&b, "]\n");
        break;
    case EV_ASK:
        prettyline(c);
        if (jsonstr(jsonget(j, "kind")) == "plan") {
            os_print(os, 1, "[asking to approve the plan:]\n");
            prettyexcerpt(c, scratch, jsonstr(jsonget(j, "detail")));
            return;
        } else if (jsonstr(jsonget(j, "kind")) == "question") {
            os_print(os, 1, "[asking you:]\n");
            prettyexcerpt(c, scratch, jsonstr(jsonget(j, "detail")));
            return;
        }
        print(&b, "[asking: ");
        print(&b, jsonstr(jsonget(j, "detail")));
        print(&b, "]\n");
        break;
    case EV_MODE: {
        Str mode = jsonstr(jsonget(j, "mode"));
        prettyline(c);
        print(&b, mode=="plan"   ? Str("[plan mode on, by ") :
                  mode=="bypass" ? Str("[bypass mode on, nothing asked, by ") :
                                   Str("[build mode, by "));
        print(&b, jsonstr(jsonget(j, "by")));
        print(&b, "]\n");
    } break;
    case EV_ANSWER: {
        prettyline(c);
        Str note = jsonstr(jsonget(j, "note"));
        if (jsonget(j, "answers")->type == JSON_ARRAY) {
            // The tool's result says the rest
            print(&b, jsonflag(jsonget(j, "recommended"), 0)
                      ? Str("[answered as recommended, by ")
                      : Str("[answered by "));
        } else {
            print(&b, jsonstr(jsonget(j, "decision"))=="allow" ? Str("[allowed by ")
                                                               : Str("[denied by "));
        }
        print(&b, jsonstr(jsonget(j, "by")));
        if (note.len) {
            print(&b, ": ");
            print(&b, note);
        }
        print(&b, "]\n");
    } break;
    case EV_TURNEND: {
        prettyline(c);
        Str err = jsonstr(jsonget(j, "err"));
        print(&b, "[turn ");
        print(&b, jsonint(jsonget(j, "turn"), 0));
        print(&b, " ended: ");
        print(&b, jsonstr(jsonget(j, "why")));
        if (err.len) {
            print(&b, ": ");
            print(&b, err);
        }
        print(&b, "]\n");
    } break;
    case EV_JOBSTART:
        prettyline(c);
        print(&b, "[job ");
        print(&b, jsonint(jsonget(j, "job"), 0));
        print(&b, " started: ");
        print(&b, jsonstr(jsonget(j, "command")));
        print(&b, "]\n");
        break;
    case EV_JOBEND: {
        prettyline(c);
        Json *code = jsonget(j, "exit");
        print(&b, "[job ");
        print(&b, jsonint(jsonget(j, "job"), 0));
        print(&b, " ended: ");
        print(&b, jsonstr(jsonget(j, "status")));
        if (code->type == JSON_NUMBER) {
            print(&b, ", exit code ");
            print(&b, jsonint(code, 0));
        }
        print(&b, "]\n");
    } break;
    case EV_TODO: {
        prettyline(c);
        i64 n = 0, done = 0;
        for (Json *k = jsonget(j, "items")->child; k; k = k->next, n++) {
            done += jsonstr(jsonget(k, "status")) == "done";
        }
        print(&b, "[todo: ");
        print(&b, done);
        print(&b, " of ");
        print(&b, n);
        print(&b, " done]\n");
    } break;
    case EV_NOTICE: {
        // A message from another session names its sender
        prettyline(c);
        Str kind  = jsonstr(jsonget(j, "kind"));
        Str title = jsonstr(jsonget(j, "from_title"));
        Str from  = title.len ? title : jsonstr(jsonget(j, "from"));
        if (kind=="message" && from.len) {
            print(&b, "[message from ");
            print(&b, from);
        } else {
            print(&b, "[notice: ");
            print(&b, kind);
        }
        print(&b, "]\n");
        os_print(os, 1, finish(&b));
        prettyexcerpt(c, scratch, jsonstr(jsonget(j, "text")));
    } return;
    case EV_REWIND:
        prettyline(c);
        print(&b, "[rewound ");
        print(&b, jsonlen(jsonget(j, "files")));
        print(&b, " files]\n");
        break;
    case EV_INSTRUCTIONS:
        if (!jsonlen(jsonget(j, "files"))) {
            return;  // none were found
        }
        prettyline(c);
        print(&b, "[instructions:");
        for (Json *k = jsonget(j, "files")->child; k; k = k->next) {
            putbyte(&b, ' ');
            print(&b, jsonstr(jsonget(k, "path")));
        }
        print(&b, "]\n");
        break;
    case EV_MEMORY:
        if (jsonstr(jsonget(j, "why")) != "start") {
            return;  // the tool's call shows it
        }
        prettyline(c);
        print(&b, "[memory: ");
        print(&b, jsonstr(jsonget(j, "dir")));
        print(&b, "]\n");
        break;
    default:
        return;
    }
    os_print(os, 1, finish(&b));
}

static i32 exitcodefor(Str why)
{
    if (why == "done")   return 0;
    if (why == "cancel") return 130;
    if (why == "budget") return 3;
    return 1;
}

// Print one record and follow the run.
static void clirecord(Cli *c, Arena scratch, Str line)
{
    Arena t = scratch;
    EvRec r = evparse(&t, line);
    if (!c->headless && r.seq && r.sid==c->sid) {
        if (r.seq <= c->lastseq) {
            return;  // already printed during a resync
        }
        c->lastseq = r.seq;
    }
    if (!c->pretty) {
        os_print(c->os, 1, line);
    } else if (c->headless || !r.sid.len || !c->sid.len || r.sid==c->sid) {
        prettyrecord(c, t, &r);  // not a subagent's
    }
    if (c->headless) {
        return;
    }

    Json *j = r.root;
    if (r.ev == EV_REPLY) {
        i64 id = jsonint(jsonget(j, "id"), 0);
        if (!jsonint(jsonget(j, "ok"), 0) && id!=99) {
            prettyline(c);
            os_print(c->os, 2, concat(&t, concat(&t, "prospero: ",
                     jsonstr(jsonget(j, "err"))), "\n"));
            c->exitcode = 2;
            cliquit(c, t);
            return;
        }
        if ((id==1 || id==c->openid) && !c->sid.len) {
            c->sid = clone(&c->keep, r.sid);
        }
        if (id == c->openid) {
            if (c->prompt.len) {
                clicmd(c, t, CMD_PROMPT, 3, r.sid, "text", c->prompt);
            } else {
                cliquit(c, t);
            }
        }
    } else if (r.sid != c->sid) {
        return;
    } else if (r.ev == EV_TURN) {
        c->turning = 1;
    } else if (r.ev == EV_JOBSTART) {
        c->jobs++;
    } else if (r.ev == EV_JOBEND) {
        c->jobs    = c->jobs>0 ? c->jobs-1 : 0;
        c->turning = c->turning || jsonflag(jsonget(j, "resume"), 0);
        if (!c->jobs && !c->turning) {
            cliquit(c, t);
        }
    } else if (r.ev == EV_TURNEND) {
        // After a turn that went well, a turn the engine starts next to
        // report jobs is waited for, as are jobs still running, and
        // the turn that a subagent's report will start
        Str why = jsonstr(jsonget(j, "why"));
        c->exitcode = exitcodefor(why);
        c->turning  = jsonflag(jsonget(j, "resume"), 0) ||
                      jsonint(jsonget(j, "tasks"), 0)>0;
        if (why!="done" || (!c->jobs && !c->turning)) {
            cliquit(c, t);
        }
    }
}

// Durable records lost to a full mailbox come back from the log.
static void cliresync(Cli *c, Arena scratch)
{
    if (c->headless) {
        Buf   b(&scratch, 128);
        EvOut w = evbegin(&b, {}, 0, os_time(c->os), EV_OVERFLOW);
        os_print(c->os, 1, evend(&w));
        return;
    }
    if (!c->sid.len) {
        return;
    }
    Str path = join(&scratch, join(&scratch, join(&scratch, c->statedir,
                    "sessions"), c->sid), "events.jsonl");
    Arena  lines = newarena(c->spare);
    Replay rp    = logreplay(c->os, &lines, scratch, path, c->sid, c->lastseq, LOG_MAX);
    for (iz i = 0; i < rp.lines.len; i++) {
        clirecord(c, scratch, rp.lines[i]);
    }
}

struct StdinReader {
    Os     *os;
    Engine *e;
    Arena   a;
};

// Commands from standard input, one per line. A line longer than the
// buffer is refused by the id at its start, since every command must
// get a reply, and the rest of it skipped.
static void stdinthread(void *arg)
{
    StdinReader *r   = (StdinReader *)arg;
    iz           cap = 1 << 20;
    u8          *buf = allocbytes(&r->a, cap);
    iz           len = 0;
    b32          skip = 0;  // inside an overlong line
    for (;;) {
        iz n = os_stdin(r->os, buf+len, cap-len);
        if (n <= 0) {
            break;
        }
        len += n;
        iz start = 0;
        for (iz i = len-n; i < len; i++) {
            if (buf[i] != '\n') continue;
            Str line = trim(span(buf+start, buf+i));
            if (!skip && line.len) {
                enginecmd(r->e, line);
            }
            skip  = 0;
            start = i + 1;
        }
        for (iz i = start; i < len; i++) {
            buf[i-start] = buf[i];  // the partial line to the front
        }
        len -= start;
        if (len == cap) {
            if (!skip) {
                enginetoolong(r->e, cmdlineid({buf, len}));
            }
            len  = 0;
            skip = 1;
        }
    }
    enginecmd(r->e, "{\"cmd\":\"quit\",\"id\":0}");
}

// $XDG_STATE_HOME/prospero, else ~/.local/state/prospero (userhome),
// in the order cfgdefault looks for the configuration. On Windows,
// %LOCALAPPDATA%\prospero is used while ~/.local/state has none, as
// state went there before, or with no home at all.
static Str defaultstate(Os *os, Arena *a)
{
    Str base = os_getenv(os, a, "XDG_STATE_HOME");
    if (base.len) {
        return join(a, base, "prospero");
    }
    return homeorold(os, a, userhome(os, a), ".local/state/prospero",
                     "LOCALAPPDATA", "prospero", STAT_DIR);
}

// The state directory: the one given (--state), or else the default one.
// Its logs hold prompts, files and what commands wrote, so a new one is
// made for this user alone, before anything else is put there, and a
// default one that others can enter is closed to them. One given that is
// there stays as it is: it may be shared on purpose. Best effort, as a
// file system may have no permissions; whoever needs it finds out if it
// can't be made.
static Str openstate(Os *os, Arena *perm, Arena scratch, Str given)
{
    Str dir = given.len ? given : defaultstate(os, perm);
    if (dir.len && (!given.len || os_stat(os, scratch, dir).type==STAT_MISSING)) {
        os_mkdirs(os, scratch, parentdir(dir));
        Str real = os_realpath(os, &scratch, dir);  // where it leads, if it's a link
        os_mkprivate(os, scratch, real.len ? real : dir);
    }
    return dir;
}

// The configuration, its diagnostics reported on standard error: an
// explicit file must exist, while the default one need not, none being
// empty.
// URL includes as net says (newconfig): with CFG_NETWAIT, those with no
// cached copy are fetched first, which takes 30 s at most. Null on
// failure, reported.
static Config *cliconfig(Os *os, Arena *perm, Arena scratch, Str config,
                         Str statedir, i32 net)
{
    Str     path = config.len ? config : cfgdefault(os, perm);
    Config *cfg  = newconfig(os, perm, scratch, path, !config.len, statedir, net);
    if (!cfg) {
        os_print(os, 2, "prospero: out of memory\n");
        return 0;
    } else if (config.len && !cfg->user) {
        os_print(os, 2, "prospero: cannot read the configuration file\n");
        return 0;
    }
    for (iz i = 0; i < cfg->ini->diags.len; i++) {
        Buf b(&scratch, 256);
        print(&b, "prospero: ");
        print(&b, cfg->ini->diags[i]);
        putbyte(&b, '\n');
        os_print(os, 2, finish(&b));
    }
    return cfg;
}

static i32 climain(Os *os, Arena perm, Arena scratch, Str *args, i32 nargs, b32 headless)
{
    Cli c = {};
    c.os       = os;
    c.headless = headless;
    c.block    = -1;

    Str dir = {}, endpoint = {}, model = {}, config = {}, state = {}, resume = {};
    Str prompt = {}, role = {};
    Slice<Str> skills = {};
    for (i32 i = 2; i < nargs; i++) {
        Str a = args[i];
        b32 more = i+1 < nargs;
        if (a=="-C" && more) {
            dir = args[++i];
        } else if (a=="-e" && more) {
            endpoint = args[++i];
        } else if (a=="-m" && more) {
            model = args[++i];
        } else if (a=="-r" && more && !headless) {
            role = args[++i];
        } else if (a=="-c" && more) {
            config = args[++i];
        } else if (a=="--state" && more) {
            state = args[++i];
        } else if (a=="--skillsdir" && more) {
            skills = skillsdirarg(os, &perm, skills, args[++i]);
        } else if (a=="--resume" && more && !headless) {
            resume = args[++i];
        } else if (a=="--pretty" && !headless) {
            c.pretty = 1;
        } else if (!headless && !prompt.data && (!a.len || a[0]!='-')) {
            prompt = a;
        } else {
            os_print(os, 2, cliusage);
            return 2;
        }
    }
    if (!headless && !resume.len && !prompt.len) {
        os_print(os, 2, cliusage);
        return 2;
    }

    // URL includes not yet cached are fetched now, briefly
    c.statedir  = openstate(os, &perm, scratch, state);
    Config *cfg = cliconfig(os, &perm, scratch, config, c.statedir, CFG_NETWAIT);
    if (!cfg) {
        return 2;
    }

    Str sessions = join(&perm, c.statedir, "sessions");
    if (!os_mkdirs(os, scratch, sessions)) {
        os_print(os, 2, "prospero: cannot create the state directory\n");
        return 2;
    }

    // The run's own log, for a resync: 64 MiB in a 32-bit build, where
    // the address space is for sessions (newsession)
    c.spare = os_reserve(os, sizeof(void *)==8 ? (iz)1<<32 : (iz)1<<26);
    c.out   = c.spare ? newmailbox(&perm, 4<<20, 0, 0) : 0;
    c.e   = c.out ? newengine(os, &perm, cfg, c.statedir, c.out, skills) : 0;
    if (c.e) {
        c.e->stays = headless;
    }
    if (!c.e || !enginestart(c.e)) {
        os_print(os, 2, "prospero: cannot start the engine\n");
        return 2;
    }

    if (headless) {
        StdinReader *r = alloc<StdinReader>(&perm);
        r->os = os;
        r->e  = c.e;
        r->a  = newarena(os_reserve(os, (iz)1<<24));
        if (!r->a.beg || !os_thread(os, stdinthread, r)) {
            os_print(os, 2, "prospero: cannot read standard input\n");
            return 2;
        }
    } else if (resume.len) {
        c.openid = 2;
        c.prompt = prompt;
        Arena a = scratch;
        Buf   b(&a, 512);
        EvOut w = cmdbegin(&b, CMD_OPEN, c.openid);
        putkey(&w.json, "sid");
        putstr(&w.json, resume);
        putkey(&w.json, "from");
        putint(&w.json, -1);
        if (model.len) {
            putkey(&w.json, "model");
            putstr(&w.json, model);
        }
        if (endpoint.len) {
            putkey(&w.json, "endpoint");
            putstr(&w.json, endpoint);
        }
        enginecmd(c.e, cuttail(evend(&w), 1));
    } else {
        Arena a   = scratch;
        Str   cwd = os_realpath(os, &a, dir.len ? dir : Str("."));
        Buf   b(&a, 512 + prompt.len);
        EvOut w = cmdbegin(&b, CMD_NEW, 1);
        putkey(&w.json, "cwd");
        putstr(&w.json, cwd.len ? cwd : dir);
        putkey(&w.json, "model");
        putstr(&w.json, model);
        putkey(&w.json, "endpoint");
        putstr(&w.json, endpoint);
        // Without -r, the configuration's default role, and -r '' none
        role = role.data ? role : cfgdefaultrole(cfg);
        if (role.len) {
            putkey(&w.json, "role");
            putstr(&w.json, role);
        }
        putkey(&w.json, "prompt");
        putstr(&w.json, prompt);
        enginecmd(c.e, cuttail(evend(&w), 1));
    }

    c.keep = perm;
    for (;;) {
        mailwait(c.out, -1);
        Mail m = mailtake(c.out);
        if (m.overflow) {
            cliresync(&c, scratch);
        }
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.type == MAIL_QUIT) {
                prettyline(&c);
                return c.exitcode;
            }
            clirecord(&c, scratch, r.data);
        }
    }
}


// prospero mcp: the MCP servers, and signing in to those over HTTP
//
//   prospero mcp list            the servers the configuration names
//   prospero mcp auth NAME       sign in, through a browser
//   prospero mcp logout NAME     forget its tokens
//   prospero endpoint auth NAME  sign in to ChatGPT for an endpoint of
//                                kind chatgpt, through a browser, or to
//                                GitHub Copilot for one of kind copilot,
//                                with a code entered in any browser
//   prospero endpoint logout NAME  forget its tokens
//   prospero approve             what waits for approval: credentials for
//                                urls of web includes (see "Approvals")
//   prospero approve URL         approve what waits for that url
//
// These drive an engine of their own, as run does, with the commands
// the window sends (mcp, mcp.auth, mcp.code, mcp.logout, approve).
// Approving takes the url typed back, so that it is one the user saw,
// and only while the configuration still gives it. The sign-in
// prints the URL to visit and takes the browser's return at a loopback
// listener of its own, waiting 10 minutes at most; Copilot's prints
// GitHub's page and a code, and waits for GitHub to say it was entered.

static Str mcpusage =
"usage: prospero mcp list [options]\n"
"       prospero mcp tools NAME [options]\n"
"       prospero mcp auth NAME [options]\n"
"       prospero mcp logout NAME [options]\n"
"       prospero endpoint auth NAME [options]\n"
"       prospero endpoint logout NAME [options]\n"
"       prospero approve [URL] [options]\n"
"options:\n"
"  -c FILE       configuration file\n"
"  --state DIR   state directory\n";

enum : u32 { MCPCLI_LOOP = 200 };

// Send a command and wait for its reply, or for the loopback's record
// when loop is given: the reply's object, or null with *target set.
static Json *mcpcliwait(Cli *c, Arena *a, Str line, i64 id, Str *target, i32 ms = -1)
{
    if (line.len) {
        enginecmd(c->e, line);
    }
    i64 end = ms<0 ? 0 : os_ticks(c->os) + ms*MS;
    for (;;) {
        i32 left = -1;
        if (ms >= 0) {
            i64 l = (end - os_ticks(c->os)) / MS;
            if (l <= 0) {
                return 0;  // timed out
            }
            left = (i32)l;
        }
        if (!mailwait(c->out, left)) {
            continue;
        }
        Mail m = mailtake(c->out);
        for (Record r; (r = mailnext(&m)).ok;) {
            if (r.type == MCPCLI_LOOP && target) {
                *target = clone(a, r.data);
                return 0;
            } else if (r.type == MAIL_QUIT) {
                return 0;
            } else if (r.type != MAIL_OUT) {
                continue;
            }
            EvRec e = evparse(a, r.data);
            if (e.ev==EV_REPLY && jsonint(jsonget(e.root, "id"), 0)==id) {
                return e.root;
            }
        }
    }
}

static Str mcpcmdline(Arena *a, i32 cmd, i64 id, Str name, Json *more = 0)
{
    Buf   b(a, 512);
    EvOut w = cmdbegin(&b, cmd, id);
    if (name.len) {
        putstrkey(&w.json, "name", name);
    }
    for (Json *k = more ? more->child : 0; k; k = k->next) {
        putkey(&w.json, k->key);
        putjson(&w.json, k);
    }
    return cuttail(evend(&w), 1);
}

// A server's text, for a terminal: its first line, no control
// characters (a server may send escapes), cut.
static Str mcpcliline(Arena *a, Str s, iz max)
{
    Buf b(a, max + 4);
    for (iz i = 0; i<s.len && s[i]!='\n' && b.len<max; i++) {
        u8 c = s[i];
        if (c<0x20 || c==0x7f) {
            putbyte(&b, ' ');
        } else if (c==0xc2 && i+1<s.len && s[i+1]>=0x80 && s[i+1]<0xa0) {
            i++;  // C1, as UTF-8
            putbyte(&b, ' ');
        } else {
            putbyte(&b, c);
        }
    }
    Str r = trim(finish(&b));
    return utf8head(r, max);
}

// prospero mcp tools NAME: a server of the configuration, started to
// list its tools, waiting as long as it may take to start, then each
// tool and whether sessions get it.
static i32 mcpclitools(Cli *c, Arena scratch, Config *cfg, Str name)
{
    i32  wait  = (i32)(cfgms(cfg, "mcp", name, "startup_timeout", 0) + 5000);
    i64  until = os_ticks(c->os) + wait*(i64)MS;
    Json *srv  = 0;
    Str   why  = {};
    for (i64 id = 1;; id++) {
        Arena a = scratch;
        Buf   b(&a, 256);
        EvOut w = cmdbegin(&b, CMD_MCP, id);
        putstrkey(&w.json, "name", name);
        putintkey(&w.json, "tools", 1);
        putintkey(&w.json, "start", id==1);
        Json *r = mcpcliwait(c, &a, cuttail(evend(&w), 1), id, 0, wait);
        why = jsonstr(jsonget(r, "why"));
        srv = 0;
        for (Json *x = jsonget(r, "servers")->child; x; x = x->next) {
            srv = srv ? srv : x;
        }
        Str st = jsonstr(jsonget(srv, "state"));
        if (!r || why.len || !srv || st!="starting" || os_ticks(c->os)>=until) {
            // Its reply stays in this arena from here
            scratch = a;
            if (!r) {
                srv = 0;
                why = "it did not answer";
            } else if (st=="starting" && !jsonget(srv, "toollist")->child) {
                Buf t(&scratch, 64);
                print(&t, "it did not list its tools in ");
                print(&t, (i64)(wait/1000));
                print(&t, " seconds");
                why = finish(&t);
            }
            break;
        }
        mailwait(c->out, 200);
    }

    Buf  out(&scratch, 1<<12);
    Str  src = jsonstr(jsonget(srv, "source"));
    Json *ts = jsonget(srv, "toollist");
    if (src == "overlay") {
        print(&out, name);
        print(&out, ": settings for projects' servers of that name, whose tools "
                    "show in Settings while a session runs one\n");
        os_print(c->os, 1, finish(&out));
        return 0;
    } else if (!srv) {
        print(&out, "prospero: no MCP server is named ");
        print(&out, name);
        print(&out, why.len ? Str(": ") : Str(""));
        print(&out, why);
        putbyte(&out, '\n');
        os_print(c->os, 2, finish(&out));
        return 1;
    } else if (!ts->child) {
        Str err = jsonstr(jsonget(srv, "err"));
        print(&out, "prospero: ");
        print(&out, name);
        print(&out, ": ");
        print(&out, why.len ? why : err.len ? err : Str("it lists no tools"));
        putbyte(&out, '\n');
        os_print(c->os, 2, finish(&out));
        return why.len || err.len ? 1 : 0;
    }

    iz width = 0;
    for (Json *t = ts->child; t; t = t->next) {
        iz n = mcpcliline(&scratch, jsonstr(jsonget(t, "tool")), 32).len;
        width = n>width ? n : width;
    }
    print(&out, name);
    print(&out, ": ");
    print(&out, jsonint(jsonget(srv, "kept"), 0));
    print(&out, " of ");
    print(&out, jsonint(jsonget(srv, "listed"), 0));
    print(&out, " tools offered");
    print(&out, jsonint(jsonget(srv, "aslisted"), 0) ? Str(", as last listed") : Str(""));
    print(&out, jsonint(jsonget(srv, "truncated"), 0) ? Str(", the list cut short") : Str(""));
    print(&out, jsonint(jsonget(srv, "enabled"), 1) ? Str("") : Str(", turned off"));
    putbyte(&out, '\n');
    for (Json *t = ts->child; t; t = t->next) {
        Str tool = mcpcliline(&scratch, jsonstr(jsonget(t, "tool")), 32);
        b32 kept = jsonint(jsonget(t, "kept"), 0) != 0;
        b32 off  = kept && !jsonint(jsonget(t, "offered"), 0);
        print(&out, !kept ? Str("  [ ] ") : off ? Str("  [!] ") : Str("  [x] "));
        print(&out, tool);
        for (iz i = tool.len; i < width; i++) {
            putbyte(&out, ' ');
        }
        print(&out, jsonint(jsonget(t, "ro"), 0) ? Str("  read-only  ") : Str("             "));
        Str desc = off ? jsonstr(jsonget(t, "why")) : jsonstr(jsonget(t, "desc"));
        print(&out, mcpcliline(&scratch, desc, 100));
        putbyte(&out, '\n');
    }
    i64 more = jsonint(jsonget(srv, "toolsmore"), 0);
    if (more) {
        print(&out, "  and ");
        print(&out, more);
        print(&out, " more\n");
    }
    os_print(c->os, 1, finish(&out));
    return 0;
}

static i32 mcpmain(Os *os, Arena perm, Arena scratch, Str *args, i32 nargs)
{
    Cli c = {};
    c.os = os;
    b32 top  = args[1] == "approve";  // prospero approve, not under mcp
    b32 ep   = args[1] == "endpoint";  // an endpoint's ChatGPT sign-in
    Str verb = top ? Str("approve") : nargs>2 ? args[2] : Str{};
    Str name = {}, url = {}, config = {}, state = {};
    for (i32 i = top ? 2 : 3; i < nargs; i++) {
        Str a = args[i];
        if (a=="-c" && i+1<nargs) {
            config = args[++i];
        } else if (a=="--state" && i+1<nargs) {
            state = args[++i];
        } else if (!url.data && top && a.len && a[0]!='-') {
            url = a;
        } else if (!name.data && !top && verb!="list" && (!a.len || a[0]!='-')) {
            name = a;
        } else {
            os_print(os, 2, mcpusage);
            return 2;
        }
    }
    if ((verb!="list" && verb!="tools" && verb!="auth" && verb!="logout" &&
         verb!="approve") ||
            ((verb=="auth" || verb=="logout" || verb=="tools") && !name.len) ||
            (ep && (verb=="list" || verb=="tools"))) {
        os_print(os, 2, mcpusage);
        return 2;
    }

    c.statedir  = openstate(os, &perm, scratch, state);
    Config *cfg = cliconfig(os, &perm, scratch, config, c.statedir, CFG_NETWAIT);
    if (!cfg) {
        return 2;
    }
    c.out = newmailbox(&perm, 4<<20, 0, 0);
    c.e   = c.out ? newengine(os, &perm, cfg, c.statedir, c.out, {}) : 0;
    if (!c.e || !enginestart(c.e)) {
        os_print(os, 2, "prospero: cannot start the engine\n");
        return 2;
    }

    // The output in a carve of its own: each verb reads a reply into the
    // scratch after it while out grows, which would otherwise grow in
    // place over that reply
    i32   code = 0;
    Arena outa = carve(&scratch, 1<<24);
    Buf   out(&outa, 1<<12);
    if (verb == "list") {
        Arena a = scratch;
        Json *r = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_MCP, 1, {}), 1, 0);
        for (Json *s = jsonget(r, "servers")->child; s; s = s->next) {
            Str url = jsonstr(jsonget(s, "url"));
            if (jsonstr(jsonget(s, "source")) == "overlay") {
                print(&out, jsonstr(jsonget(s, "name")));
                print(&out, ": settings for projects' servers of that name");
                print(&out, jsonint(jsonget(s, "enabled"), 1) ? Str("") : Str(", turned off"));
                print(&out, jsonint(jsonget(s, "lazy"), 0) ? Str(", lazy") : Str(""));
                putbyte(&out, '\n');
                continue;
            }
            print(&out, jsonstr(jsonget(s, "name")));
            print(&out, url.len ? Str(": ") : Str(": a program"));
            print(&out, url);
            if (url.len) {
                print(&out, jsonint(jsonget(s, "signedin"), 0) ? Str(", signed in")
                                                               : Str(", not signed in"));
                print(&out, jsonget(s, "approve")->child ? Str(", waits for approval") : Str(""));
            }
            print(&out, jsonstr(jsonget(s, "source"))=="project" ? Str(" (a project's)") : Str(""));
            print(&out, jsonint(jsonget(s, "lazy"), 0) ? Str(" (lazy)") : Str(""));
            putbyte(&out, '\n');
        }
        os_print(os, 1, finish(&out));
    } else if (verb == "tools") {
        code = mcpclitools(&c, scratch, cfg, name);
    } else if (verb=="approve" && !url.len) {
        Arena a = scratch;
        Json *r = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_APPROVE, 1, {}), 1, 0);
        Json *p = jsonget(r, "pending");
        if (!jsonint(jsonget(r, "ok"), 0)) {
            print(&out, "prospero: ");
            print(&out, jsonstr(jsonget(r, "err")));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            code = 1;
        } else if (!p->child) {
            os_print(os, 1, "Nothing waits for approval.\n");
        } else {
            // By url, each with what would go there, from which section
            print(&out, "Web includes give these urls, which your configuration "
                        "would send what follows:\n");
            for (Json *x = p->child; x; x = x->next) {
                Str  u    = jsonstr(jsonget(x, "url"));
                b32  seen = 0;
                for (Json *y = p->child; y != x; y = y->next) {
                    seen |= jsonstr(jsonget(y, "url")) == u;
                }
                if (seen) {
                    continue;
                }
                print(&out, "\n  ");
                print(&out, u);
                putbyte(&out, '\n');
                for (Json *y = x; y; y = y->next) {
                    Str what = jsonstr(jsonget(y, "what"));
                    if (jsonstr(jsonget(y, "url")) != u) {
                        continue;
                    }
                    // An env:NAME, then the section that sends it
                    print(&out, "    ");
                    print(&out, what);
                    if (!startswith(what, "[")) {
                        print(&out, " for [");
                        print(&out, jsonstr(jsonget(y, "kind")));
                        putbyte(&out, ' ');
                        print(&out, jsonstr(jsonget(y, "name")));
                        putbyte(&out, ']');
                    }
                    putbyte(&out, '\n');
                }
            }
            print(&out, "\nTo approve all of it for a url, run: prospero approve URL\n");
            os_print(os, 1, finish(&out));
        }
    } else if (verb == "approve") {
        Arena   a = scratch;
        Buf     mb(&a, 128 + url.len);
        JsonOut w = {&mb};
        putobject(&w);
        putstrkey(&w, "url", url);
        putend(&w);
        Json *more = jsonparse(&a, finish(&mb)).root;
        Json *r    = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_APPROVE, 1, {}, more), 1, 0);
        if (!jsonint(jsonget(r, "ok"), 0)) {
            print(&out, "prospero: ");
            print(&out, jsonstr(jsonget(r, "err")));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            code = 1;
        } else {
            print(&out, "Approved what waited for ");
            print(&out, url);
            print(&out, ".\n");
            os_print(os, 1, finish(&out));
        }
    } else if (verb == "logout") {
        Arena a = scratch;
        Json *r = mcpcliwait(&c, &a, mcpcmdline(&a, ep ? CMD_EPLOGOUT : CMD_MCPLOGOUT,
                                                1, name), 1, 0);
        if (!jsonint(jsonget(r, "ok"), 0)) {
            print(&out, "prospero: ");
            print(&out, jsonstr(jsonget(r, "err")));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            code = 1;
        } else {
            print(&out, "Signed out of ");
            print(&out, name);
            print(&out, ".\n");
            os_print(os, 1, finish(&out));
        }
    } else if (ep && trim(cfgget(cfg, "endpoint", name, "kind", 0))=="copilot") {
        // GitHub's device flow: a code to enter at its page, from any
        // browser, while the engine waits for it to be
        Arena a = scratch;
        Json *r = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_EPAUTH, 1, name), 1, 0);
        Str   url  = jsonstr(jsonget(r, "url"));
        Str   uc   = jsonstr(jsonget(r, "code"));
        if (!jsonint(jsonget(r, "ok"), 0) || !url.len || !uc.len) {
            print(&out, "prospero: ");
            print(&out, jsonstr(jsonget(r, "err")));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            code = 1;
        } else {
            print(&out, "To sign in to GitHub Copilot for endpoint ");
            print(&out, name);
            print(&out, ", visit this in any browser:\n\n  ");
            print(&out, url);
            print(&out, "\n\nand enter the code:\n\n  ");
            print(&out, uc);
            print(&out, "\n\n");
            os_print(os, 1, finish(&out));
            out.len = 0;
            Buf     cb(&a, 64);
            JsonOut cw = {&cb};
            putobject(&cw);
            putintkey(&cw, "endpoint", 1);
            putend(&cw);
            Json *more = jsonparse(&a, finish(&cb)).root;
            r = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_MCPCODE, 2, name, more), 2, 0);
            if (!jsonint(jsonget(r, "ok"), 0)) {
                print(&out, "prospero: ");
                print(&out, jsonstr(jsonget(r, "err")));
                putbyte(&out, '\n');
                os_print(os, 2, finish(&out));
                code = 1;
            } else {
                print(&out, "Signed in to ");
                print(&out, name);
                print(&out, ".\n");
                os_print(os, 1, finish(&out));
            }
        }
    } else {
        Arena a    = scratch;
        // A section's redirect_uri only for a server it defines by url,
        // not a project's of the same name
        b32   own  = trim(cfgget(cfg, "mcp", name, "url", 0)).len > 0;
        Str   uri  = ep || !own ? Str{} : trim(cfgget(cfg, "mcp", name, "redirect_uri", 0));
        Url   at   = loopbackuri(uri);
        i32   port = at.ok ? at.port : 0;
        Str   back = ep ? chatgptloopback(os, &a, c.out, MCPCLI_LOOP, 0) : Str{};
        if (ep && !back.len) {
            os_print(os, 2, "prospero: cannot listen on the loopback at port 1455 or 1457, "
                            "where ChatGPT's sign-in comes back: is another sign-in "
                            "waiting there?\n");
            return 1;
        } else if (ep) {
            // Listening already
        } else if (uri.len && !at.ok) {
            os_print(os, 2, "prospero: its redirect_uri is not http://127.0.0.1:PORT/PATH "
                            "or http://localhost:PORT/PATH\n");
            return 1;
        } else if (!os_loopback(os, c.out, MCPCLI_LOOP, 0, 10*60*1000,
                                at.ok ? at.path : Str("/callback"), &port)) {
            print(&out, "prospero: cannot listen on the loopback for the browser");
            print(&out, at.ok ? concat(&a, Str(": "), uri) : Str(""));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            return 1;
        }
        Buf rb(&a, 64 + uri.len + back.len);
        if (ep) {
            print(&rb, back);
        } else if (at.ok) {
            print(&rb, uri);
        } else {
            print(&rb, "http://127.0.0.1:");
            print(&rb, (i64)port);
            print(&rb, "/callback");
        }
        Buf     mb(&a, 128);
        JsonOut w = {&mb};
        putobject(&w);
        putstrkey(&w, "redirect", finish(&rb));
        putend(&w);
        Json *more = jsonparse(&a, finish(&mb)).root;
        Json *r    = mcpcliwait(&c, &a, mcpcmdline(&a, ep ? CMD_EPAUTH : CMD_MCPAUTH,
                                                   1, name, more), 1, 0);
        Str   url  = jsonstr(jsonget(r, "url"));
        if (!jsonint(jsonget(r, "ok"), 0) || !url.len) {
            print(&out, "prospero: ");
            print(&out, jsonstr(jsonget(r, "err")));
            putbyte(&out, '\n');
            os_print(os, 2, finish(&out));
            code = 1;
        } else {
            print(&out, ep ? Str("To sign in to ChatGPT for endpoint ") : Str("To sign in to "));
            print(&out, name);
            print(&out, ", visit this in a browser on this machine:\n\n  ");
            print(&out, url);
            print(&out, "\n\n");
            os_print(os, 1, finish(&out));
            out.len = 0;
            Str target = {};
            mcpcliwait(&c, &a, {}, 0, &target);
            Str q = cut(target, '?').tail;
            Buf cb(&a, 256 + q.len);
            JsonOut cw = {&cb};
            putobject(&cw);
            if (ep) {
                putintkey(&cw, "endpoint", 1);
            }
            Str keys[] = {"code", "state", "error", "error_description"};
            for (iz i = 0; i < countof(keys); i++) {
                Str v = mcpquery(&a, q, keys[i]);
                if (v.data) {
                    putstrkey(&cw, keys[i], v);
                }
            }
            putend(&cw);
            if (!target.len) {
                os_print(os, 2, "prospero: nobody signed in within 10 minutes\n");
                code = 1;
            } else {
                more = jsonparse(&a, finish(&cb)).root;
                r    = mcpcliwait(&c, &a, mcpcmdline(&a, CMD_MCPCODE, 2, name, more), 2, 0);
                if (!jsonint(jsonget(r, "ok"), 0)) {
                    print(&out, "prospero: ");
                    print(&out, jsonstr(jsonget(r, "err")));
                    putbyte(&out, '\n');
                    os_print(os, 2, finish(&out));
                    code = 1;
                } else {
                    print(&out, "Signed in to ");
                    print(&out, name);
                    print(&out, ".\n");
                    os_print(os, 1, finish(&out));
                }
            }
        }
    }

    Arena a = scratch;
    mcpcliwait(&c, &a, mcpcmdline(&a, CMD_QUIT, 99, {}), -1, 0);
    return code;
}
