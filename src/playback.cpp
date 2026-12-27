// A session's conversation played back from its log, for read_session
//
// The records the transcript makes messages of, one entry each, headed
// by its seq in brackets: the ID the transcript's Copy ID copies, so that
// "message 516" names the same thing to the user and to the agent. Turns
// the user rewound are left out, as the transcript leaves them, but for
// the cut's own record, which says what went. The engine reads the log
// and judges who may read it (engine.cpp); this renders what the tool
// shows, one piece at a time within RS_SHOW: the latest entries, a span
// of IDs, one entry whole with those around it, or the entries that
// hold every word of a query.
//
// This is free and unencumbered software released into the public domain.

struct PbQuery {
    i64 around;     // an entry's seq, -1 if absent, as from and to
    i64 from;
    i64 to;
    Str query;      // null if none
    b32 reasoning;  // the agent's reasoning too
    Str psid;       // the session's parent, a subagent's
};

struct PbOut {
    Str text;
    i64 entries;  // in the conversation
    i64 first;    // their seqs' span, 0 if none
    i64 last;
    i32 outside;  // OUTSIDE_*: the text has some of a stranger's (pboutside)
};

// A record of the log.
struct PbLine {
    i64 seq;
    i32 ev;
    iz  at;     // its line
    iz  start;  // a tool.end's tool.start line, -1 if none
    b32 gone;   // rewound out of the conversation
    b32 shown;  // an entry
    i32 outside;  // OUTSIDE_*: the agent had read a stranger's text by then
};

struct PbIndex {
    Slice<Str>    lines;
    Slice<PbLine> all;    // every record, in log order
    Slice<iz>     shown;  // the entries, indexes into all
    i64           last;   // the log's last seq
};

// A line's seq, as its fixed key order has it early on, or 0.
static i64 lineseq(Str line)
{
    iz at = find(line, ",\"seq\":");
    if (at < 0) {
        return 0;
    }
    i64 v = 0;
    for (iz i = at+7; i<line.len && digit(line[i]) && v<((i64)1<<50); i++) {
        v = v*10 + (line[i] - '0');
    }
    return v;
}

// A tool.start's or tool.end's call id, its first key after ev, else null.
static Str linecall(Str line)
{
    iz at = find(line, ",\"call\":\"");
    if (at < 0) {
        return {};
    }
    Cut c = cut(cuthead(line, at + 9), '"');
    return c.ok ? c.head : Str{};
}

// Turns the session began by itself, which the transcript notes.
static Str pbturnwhy(Str via)
{
    return via=="job"      ? Str("A background job ended.") :
           via=="terminal" ? Str("A command in a terminal that the agent waited for ended.") :
           via=="plugin"   ? Str("A plugin left the agent a notice.") :
           via=="task"     ? Str("A subagent moved to the background finished.") :
           via=="continue" ? Str("The user asked the agent to go on, without a message.") :
           Str{};
}

// Whether a record is an entry, as the transcript shows it as a message
// (view.cpp): turns only those begun by themselves, a turn's end only if
// not done, an agent's record only with something to show, a cut only
// while in force (undone names those undone), an uncut only if it left
// files in conflict, a rewind of files only on its own card, not a cut's.
// A rewound one is not, but for the cuts themselves, the turns they hold
// being gone.
static b32 pbshown(Arena scratch, Str line, i32 ev, i64 seq, b32 gone, Map<b32> *undone)
{
    // scratch is a copy: what it parses goes with it
    if (gone) {
        return 0;
    }
    switch (ev) {
    case EV_USER:
    case EV_TOOLEND:
    case EV_ASK:
    case EV_RETRY:
    case EV_NUDGE:
    case EV_NOTE:
    case EV_NOTICE:
    case EV_COMPACT:
        return 1;
    }
    EvRec r = {};
    switch (ev) {
    case EV_CUT:
    case EV_UNCUT:
    case EV_REWIND:
    case EV_ASSISTANT:
    case EV_TURN:
    case EV_TURNEND:
        r = evparse(&scratch, line);
        break;
    default:
        return 0;
    }
    Json *j = r.root;
    switch (ev) {
    case EV_CUT: {
        i64 from = jsonint(jsonget(j, "from"), 0);
        Buf b(&scratch, 24);
        print(&b, seq);
        return from>0 && from<seq && !upsert(&undone, finish(&b), (Arena *)0);
    }
    case EV_UNCUT:
        for (Json *f = jsonget(j, "files")->child; f; f = f->next) {
            Str res = jsonstr(jsonget(f, "result"));
            if (res=="conflict" || res=="partial") {
                return 1;
            }
        }
        return 0;
    case EV_REWIND:
        return jsonint(jsonget(j, "cut"), 0) <= 0;
    case EV_ASSISTANT:
        for (Json *k = jsonget(j, "blocks")->child; k; k = k->next) {
            Str t = jsonstr(jsonget(k, "t"));
            if (t=="text" || t=="call" || (t=="think" && jsonstr(jsonget(k, "text")).len)) {
                return 1;
            }
        }
        return 0;
    case EV_TURN:
        return pbturnwhy(jsonstr(jsonget(j, "via"))).len > 0;
    case EV_TURNEND:
        return jsonstr(jsonget(j, "why")) != "done";
    }
    return 0;
}

// Whether an agent may have read a stranger's text since its user's last
// input (Session.outside; see "Messages" in engine.cpp).
enum : i32 {
    OUTSIDE_NONE,
    OUTSIDE_PARENT,  // only by what its parent told it, that had
    OUTSIDE_READ,
};

// That once the agent reads a notice or a call's result, was it before: with
// a stranger's text in it, if outside. What a subagent has from its parent
// alone, in its task or a message (told), ends with the parent's next
// message, once the user's input to the parent has ended it there.
static i32 outsideread(i32 was, b32 outside, b32 told)
{
    if (outside) {
        return told && was!=OUTSIDE_READ ? OUTSIDE_PARENT : OUTSIDE_READ;
    }
    return told && was==OUTSIDE_PARENT ? (i32)OUTSIDE_NONE : was;
}

// That after a record of the log, of a session whose parent, if any, is
// psid. The user's message ends it, unless the record says not, and their
// answer does if its record says so.
static i32 outsideafter(i32 was, i32 ev, Json *j, Str psid)
{
    i64 says = jsonint(jsonget(j, "outside"), -1);
    switch (ev) {
    case EV_USER:
        return says<=0 ? OUTSIDE_NONE :
               jsonstr(jsonget(j, "via"))=="task" ? OUTSIDE_PARENT :
               was ? was : (i32)OUTSIDE_READ;
    case EV_ANSWER:
        return says ? was : (i32)OUTSIDE_NONE;
    case EV_NOTICE: {
        b32 told = psid.len && jsonstr(jsonget(j, "kind"))=="message" &&
                   jsonstr(jsonget(j, "from"))==psid;
        return outsideread(was, says>0, told);
    }
    case EV_TOOLEND:
        return outsideread(was, says>0, 0);
    }
    return was;
}

// The same for a line of the log, read whole only if it could matter.
static i32 pboutside(Arena scratch, Str line, i32 ev, i32 was, Str psid)
{
    if (ev!=EV_USER && ev!=EV_ANSWER && ev!=EV_NOTICE && ev!=EV_TOOLEND) {
        return was;
    } else if (find(line, "\"outside\":")<0 && !(ev==EV_NOTICE && was==OUTSIDE_PARENT)) {
        return ev==EV_USER ? (i32)OUTSIDE_NONE : was;
    }
    return outsideafter(was, ev, evparse(&scratch, line).root, psid);
}

// Index a log's lines in a, of a session whose parent, if any, is psid:
// their seqs and events, cheaply, which are rewound, and each tool.end's
// tool.start. Parses go past a's end, in copies of it, and are let go of.
static PbIndex pbindex(Arena *a, Slice<Str> lines, Str psid)
{
    PbIndex x = {};
    x.lines     = lines;
    x.all.data  = alloc<PbLine>(a, lines.len);
    x.all.cap   = lines.len;
    x.shown.data = alloc<iz>(a, lines.len);
    x.shown.cap  = lines.len;
    LogCuts    cuts   = {};
    Map<b32>  *undone = 0;  // cuts an uncut undid, by seq
    for (iz i = 0; i < lines.len; i++) {
        Str ev = lineev(lines[i]);
        if (ev=="cut" || ev=="uncut" || ev=="turn") {
            Arena t   = *a;
            EvRec rec = evparse(&t, lines[i]);
            i64   cut = ev=="uncut" ? jsonint(jsonget(rec.root, "cut"), 0) : 0;
            cutsadd(&cuts, a, &rec);  // done with rec before it allocates
            if (cut > 0) {
                Buf b(a, 24);
                print(&b, cut);
                *upsert(&undone, finish(&b), a) = 1;
            }
        }
    }
    Map<iz> *starts = 0;
    i32 outside = OUTSIDE_NONE;
    for (iz i = 0; i < lines.len; i++) {
        PbLine l = {};
        l.seq   = lineseq(lines[i]);
        l.ev    = evfind(lineev(lines[i]));
        l.at    = i;
        l.start = -1;
        l.gone  = incut(&cuts, l.seq);
        if (l.ev==EV_TOOLSTART || l.ev==EV_TOOLEND) {
            Str call = linecall(lines[i]);
            if (call.len && l.ev==EV_TOOLSTART) {
                *upsert(&starts, call, a) = i;
            } else if (call.len) {
                iz *p   = upsert(&starts, call, (Arena *)0);
                l.start = p ? *p : -1;
            }
        }
        outside   = l.gone ? outside : pboutside(*a, lines[i], l.ev, outside, psid);
        l.outside = outside;
        l.shown   = pbshown(*a, lines[i], l.ev, l.seq, l.gone, undone);
        x.all.data[x.all.len++] = l;
        if (l.shown) {
            x.shown.data[x.shown.len++] = x.all.len - 1;
        }
        x.last = l.seq>x.last ? l.seq : x.last;
    }
    return x;
}

static PbLine *pbentryat(PbIndex *x, iz k)
{
    return &x->all[x->shown[k]];
}

// Text on one line: control characters each a space, runs of them one.
static void pboneline(Buf *b, Str s)
{
    b32 space = 0;
    for (iz i = 0; i < s.len; i++) {
        u8 c = s[i];
        if (c<0x20 || c==0x7f || c==' ') {
            space = 1;
            continue;
        }
        if (space && b->len) {
            putbyte(b, ' ');
        }
        space = 0;
        putbyte(b, c);
    }
}

// What a call was about, from its arguments: a command, a path, a
// query, and so on, on one line, else nothing.
static Str pbwhat(Arena *a, Str args)
{
    Json *j = jsonparse(a, args).root;
    static Str const keys[] = {
        "command", "path", "pattern", "query", "url", "description", "to",
        "session", "name", "server", "action",
    };
    for (i32 k = 0; k < countof(keys); k++) {
        Str v = jsonstr(jsonget(j, keys[k]));
        if (trim(v).len) {
            Buf b(a, 160);
            pboneline(&b, utf8head(v, 150));
            if (v.len > 150) {
                print(&b, "\xe2\x80\xa6");  // ellipsis
            }
            return finish(&b);
        }
    }
    return {};
}

// An entry as parsed: its heading, after the seq, and its body. The
// body is what a query searches, with the heading.
struct PbText {
    Str head;
    Str body;
    b32 talk;  // the user's or the agent's own words, shown longer
};

static PbText pbtext(Arena *a, PbIndex *x, PbLine *l, b32 reasoning)
{
    PbText t = {};
    EvRec  r = evparse(a, x->lines[l->at]);
    Json  *j = r.root;
    Buf    b(a, 256);
    switch (l->ev) {
    case EV_USER: {
        Str via   = jsonstr(jsonget(j, "via"));
        Str skill = jsonstr(jsonget(j, "skill"));
        t.talk = 1;
        t.head = via=="steer" ? Str("user, steering") :
                 via=="queue" ? Str("user, queued") :
                 via=="task"  ? Str("task from the parent agent") : Str("user");
        if (skill.len) {
            Str args = jsonstr(jsonget(j, "args"));
            putbyte(&b, '/');
            print(&b, skill);
            print(&b, args.len ? Str(" ") : Str(""));
            print(&b, args);
            print(&b, "\n(the skill's instructions went with it)");
        } else {
            print(&b, jsonstr(jsonget(j, "text")));
        }
        i64 images = 0;
        for (Json *k = jsonget(j, "images")->child; k; k = k->next) {
            images++;
        }
        if (images) {
            print(&b, "\n(");
            print(&b, images);
            print(&b, images==1 ? Str(" image attached)") : Str(" images attached)"));
        }
        Str sep = "\n(attached: ";
        for (Json *k = jsonget(j, "files")->child; k; k = k->next) {
            print(&b, sep);
            print(&b, jsonstr(jsonget(k, "name")));
            sep = ", ";
        }
        print(&b, sep==", " ? Str(")") : Str(""));
        sep = "\n(mentioned: ";
        for (Json *k = jsonget(j, "sessions")->child; k; k = k->next) {
            Str sid   = jsonstr(jsonget(k, "sid"));
            Str title = jsonstr(jsonget(k, "title"));
            print(&b, sep);
            print(&b, sid);
            if (title.len) {
                print(&b, " \"");
                print(&b, title);
                print(&b, "\"");
            }
            sep = ", ";
        }
        print(&b, sep==", " ? Str(")") : Str(""));
    } break;

    case EV_ASSISTANT: {
        t.talk = 1;
        t.head = "agent";
        Str sep   = "";
        Str calls = "(calls: ";
        for (Json *k = jsonget(j, "blocks")->child; k; k = k->next) {
            Str kind = jsonstr(jsonget(k, "t"));
            Str text = jsonstr(jsonget(k, "text"));
            if (kind=="think" && reasoning && text.len) {
                print(&b, sep);
                print(&b, "(reasoning)\n");
                print(&b, text);
                sep = "\n\n";
            } else if (kind == "text") {
                print(&b, sep);
                print(&b, text);
                sep = "\n\n";
            }
        }
        for (Json *k = jsonget(j, "blocks")->child; k; k = k->next) {
            if (jsonstr(jsonget(k, "t")) == "call") {
                print(&b, b.len && calls!=", " ? Str("\n") : Str(""));
                print(&b, calls);
                print(&b, jsonstr(jsonget(k, "name")));
                calls = ", ";
            }
        }
        print(&b, calls==", " ? Str(")") : Str(""));
        if (!b.len) {
            print(&b, "(only reasoning: reasoning=true shows it)");
        }
    } break;

    case EV_TOOLEND: {
        Str status = jsonstr(jsonget(j, "status"));
        Str name   = {};
        Str what   = {};
        if (l->start >= 0) {
            Json *sj = evparse(a, x->lines[l->start]).root;
            name = jsonstr(jsonget(sj, "name"));
            what = pbwhat(a, jsonstr(jsonget(sj, "args")));
        }
        Buf h(a, 64 + what.len);
        print(&h, name.len ? name : Str("a call"));
        if (what.len) {
            putbyte(&h, ' ');
            print(&h, what);
        }
        print(&h, " \xe2\x86\x92 ");  // arrow
        print(&h, status.len ? status : Str("ended"));
        Json *ex = jsonget(j, "exit");
        if (ex->type == JSON_NUMBER) {
            print(&h, " (exit ");
            print(&h, jsonint(ex, 0));
            print(&h, ")");
        }
        t.head = finish(&h);
        print(&b, jsonstr(jsonget(j, "text")));
        i64 bytes = jsonint(jsonget(j, "bytes"), 0);
        if (jsonstr(jsonget(j, "spill")).len && bytes) {
            print(&b, "\n(its whole output was ");
            print(&b, bytes);
            print(&b, " bytes, kept apart: what the agent saw is above)");
        }
    } break;

    case EV_NOTICE: {
        Str kind  = jsonstr(jsonget(j, "kind"));
        Str from  = jsonstr(jsonget(j, "from"));
        Str title = jsonstr(jsonget(j, "from_title"));
        Str child = jsonstr(jsonget(j, "child"));
        Str ctitle = jsonstr(jsonget(j, "child_title"));
        Buf h(a, 128);
        if (kind=="message" && from.len) {
            print(&h, "message from ");
            print(&h, from);
            if (title.len) {
                print(&h, " \"");
                print(&h, title);
                print(&h, "\"");
            }
        } else if (kind=="task" && child.len) {
            print(&h, "the report of subagent ");
            print(&h, child);
            if (ctitle.len) {
                print(&h, " \"");
                print(&h, ctitle);
                print(&h, "\"");
            }
        } else {
            print(&h, "notice to the agent");
            if (kind.len) {
                print(&h, " (");
                print(&h, kind);
                print(&h, ")");
            }
        }
        t.head = finish(&h);
        print(&b, jsonstr(jsonget(j, "text")));
    } break;

    case EV_NUDGE: {
        Str kind = jsonstr(jsonget(j, "kind"));
        t.head = kind.len ? concat(a, concat(a, "reminder to the agent (", kind), ")")
                          : Str("reminder to the agent");
        print(&b, jsonstr(jsonget(j, "text")));
    } break;

    case EV_NOTE:
        t.head = "note";
        print(&b, jsonstr(jsonget(j, "text")));
        break;

    case EV_RETRY: {
        t.head = "request failed";
        print(&b, "Attempt ");
        print(&b, jsonint(jsonget(j, "attempt"), 0));
        print(&b, " failed (");
        print(&b, jsonstr(jsonget(j, "class")));
        i64 status = jsonint(jsonget(j, "status"), 0);
        if (status) {
            print(&b, ", HTTP ");
            print(&b, status);
        }
        print(&b, "): ");
        print(&b, jsonstr(jsonget(j, "msg")));
    } break;

    case EV_ASK: {
        Str kind   = jsonstr(jsonget(j, "kind"));
        Str detail = jsonstr(jsonget(j, "detail"));
        t.head = kind.len ? concat(a, concat(a, "asked the user (", kind), ")")
                          : Str("asked the user");
        Str sep = "";
        for (Json *k = jsonget(j, "questions")->child; k; k = k->next) {
            Str q = jsonstr(jsonget(k, "question"));
            print(&b, sep);
            print(&b, q.len ? q : jsonstr(jsonget(k, "header")));
            sep = "\n";
        }
        if (!b.len) {
            print(&b, detail.len ? detail : jsonstr(jsonget(j, "path")));
        }
    } break;

    case EV_COMPACT: {
        Str kind = jsonstr(jsonget(j, "kind"));
        if (kind == "summary") {
            t.head = "compaction: the conversation before it, summarized";
            Str focus = trim(jsonstr(jsonget(j, "focus")));
            if (focus.len) {
                print(&b, "Focus: ");
                print(&b, focus);
                print(&b, "\n\n");
            }
            print(&b, jsonstr(jsonget(j, "summary")));
        } else {
            t.head = "compaction: older tool results left the agent's context";
            Str sep = "Their IDs: ";
            for (Json *k = jsonget(j, "elided")->child; k; k = k->next) {
                print(&b, sep);
                print(&b, jsonint(jsonget(k, "seq"), 0));
                sep = ", ";
            }
        }
    } break;

    case EV_REWIND: {
        i64 files = 0;
        for (Json *k = jsonget(j, "files")->child; k; k = k->next) {
            files++;
        }
        t.head = "files rewound";
        print(&b, "Files the agent changed were put back");
        if (files) {
            print(&b, ": ");
            print(&b, files);
            print(&b, files==1 ? Str(" file") : Str(" files"));
        }
        print(&b, ".");
    } break;

    case EV_CUT: {
        i64 turn = jsonint(jsonget(j, "turn"), 0);
        i64 last = jsonint(jsonget(j, "last"), turn);
        t.head = "rewind";
        print(&b, "The user took the conversation back to before turn ");
        print(&b, turn);
        print(&b, ": ");
        if (last > turn) {
            print(&b, "turns ");
            print(&b, turn);
            print(&b, " to ");
            print(&b, last);
            print(&b, " are");
        } else {
            print(&b, "that turn is");
        }
        print(&b, " gone from it, unless undone.");
    } break;

    case EV_UNCUT:
        t.head = "rewind undone";
        print(&b, "The rewind ");
        print(&b, jsonint(jsonget(j, "cut"), 0));
        print(&b, " was undone: its turns are back in the conversation.");
        break;

    case EV_TURN: {
        Buf h(a, 64);
        print(&h, "turn ");
        print(&h, jsonint(jsonget(j, "n"), 0));
        print(&h, " began by itself");
        t.head = finish(&h);
        print(&b, pbturnwhy(jsonstr(jsonget(j, "via"))));
    } break;

    case EV_TURNEND: {
        Str why = jsonstr(jsonget(j, "why"));
        Str err = jsonstr(jsonget(j, "err"));
        Buf h(a, 64);
        print(&h, "turn ");
        print(&h, jsonint(jsonget(j, "turn"), 0));
        print(&h, " ended: ");
        print(&h, why.len ? why : Str("?"));
        t.head = finish(&h);
        print(&b, why=="cancel"      ? Str("The user cancelled it.") :
                  why=="interrupted" ? Str("The harness stopped during it.") :
                  why=="paused"      ? Str("Paused when the harness stopped.") :
                  why=="budget"      ? Str("It reached the step budget.") :
                  why=="side"        ? Str("A side chat began here.") :
                  Str("It ended with an error."));
        if (err.len) {
            putbyte(&b, ' ');
            print(&b, err);
        }
    } break;
    }
    t.body = finish(&b);
    return t;
}

// Print an entry: "[SEQ] HEAD", then its body, cut at cap bytes with a
// note saying how to see it whole, then a blank line.
static void pbprint(Buf *b, i64 seq, PbText *t, iz cap)
{
    putbyte(b, '[');
    print(b, seq);
    print(b, "] ");
    print(b, t->head);
    print(b, ":\n");
    Str body = utf8head(t->body, cap);
    print(b, body);
    if (body.len < t->body.len) {
        print(b, "\n(cut: ");
        print(b, (i64)(t->body.len - body.len));
        print(b, " bytes more");
        if (cap < RS_SHOW/2) {
            print(b, "; around=");
            print(b, seq);
            print(b, t->body.len<=RS_SHOW-RS_TEXT ? Str(" shows it whole")
                                                  : Str(" shows more of it"));
        } else {
            print(b, "; no result shows more of it");
        }
        print(b, ")");
    }
    print(b, "\n\n");
}

// An entry's size as listed, as pbprint would print it.
static iz pbsize(Arena scratch, PbIndex *x, iz k, b32 reasoning)
{
    PbLine *l = pbentryat(x, k);
    PbText  t = pbtext(&scratch, x, l, reasoning);
    Buf     b(&scratch, 256);
    pbprint(&b, l->seq, &t, t.talk ? RS_TEXT : RS_OUTPUT);
    return b.len;
}

static void pblisted(Buf *b, Arena scratch, PbIndex *x, iz k, b32 reasoning)
{
    PbLine *l = pbentryat(x, k);
    PbText  t = pbtext(&scratch, x, l, reasoning);
    pbprint(b, l->seq, &t, t.talk ? RS_TEXT : RS_OUTPUT);
}

// The first entry at or after seq, else shown.len.
static iz pbfrom(PbIndex *x, i64 seq)
{
    iz lo = 0, hi = x->shown.len;
    while (lo < hi) {
        iz mid = lo + (hi-lo)/2;
        if (pbentryat(x, mid)->seq < seq) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// Whether every word of the query is in s, ASCII letters in any case.
static b32 pbmatches(Str s, Str query)
{
    for (Str rest = query; rest.len;) {
        iz i = 0;
        for (; i<rest.len && whitespace(rest[i]); i++) {}
        rest = cuthead(rest, i);
        for (i = 0; i<rest.len && !whitespace(rest[i]); i++) {}
        Str word = takehead(rest, i);
        rest = cuthead(rest, i);
        if (word.len && findfold(s, word)<0) {
            return 0;
        }
    }
    return 1;
}

// The query's first word, where its snippet centers.
static Str pbfirstword(Str query)
{
    iz i = 0;
    for (; i<query.len && whitespace(query[i]); i++) {}
    Str rest = cuthead(query, i);
    for (i = 0; i<rest.len && !whitespace(rest[i]); i++) {}
    return takehead(rest, i);
}

// A match: "[SEQ] HEAD: ...snippet...", one line.
static void pbhit(Buf *b, i64 seq, PbText *t, Str query)
{
    Str word = pbfirstword(query);
    iz  at   = findfold(t->body, word);
    putbyte(b, '[');
    print(b, seq);
    print(b, "] ");
    print(b, t->head);
    print(b, ": ");
    if (at < 0) {
        pboneline(b, utf8head(t->body, RS_SNIP));
        print(b, t->body.len>RS_SNIP ? Str("\xe2\x80\xa6") : Str(""));
    } else {
        iz beg = at>RS_SNIP/3 ? at - RS_SNIP/3 : 0;
        for (; beg>0 && (t->body[beg]&0xc0)==0x80; beg--) {}
        Str snip = utf8head(cuthead(t->body, beg), RS_SNIP);
        print(b, beg ? Str("\xe2\x80\xa6") : Str(""));
        pboneline(b, snip);
        print(b, beg+snip.len<t->body.len ? Str("\xe2\x80\xa6") : Str(""));
    }
    putbyte(b, '\n');
}

// Why around names no entry: past the log's end, rewound, a record of
// another kind, or none.
static void pbmissing(Buf *b, PbIndex *x, i64 seq)
{
    if (seq > x->last) {
        print(b, "There is no ID ");
        print(b, seq);
        print(b, " yet: the log ends at ");
        print(b, x->last);
        print(b, ".\n\n");
        return;
    }
    for (iz i = 0; i < x->all.len; i++) {
        PbLine *l = &x->all[i];
        if (l->seq != seq) {
            continue;
        } else if (l->gone) {
            print(b, "ID ");
            print(b, seq);
            print(b, " was rewound: the user took its turn back, so it is no "
                     "longer in the conversation.");
        } else {
            print(b, "ID ");
            print(b, seq);
            print(b, " is a record of the session's state (");
            print(b, evname(l->ev));
            print(b, "), not a message.");
        }
        print(b, " What is around it:\n\n");
        return;
    }
    print(b, "No record has ID ");
    print(b, seq);
    print(b, ". What is around it:\n\n");
}

// What read_session shows of a log's lines for q: the entries, or the
// matches, and where to go on. The header is the caller's.
static PbOut pbrender(Arena *a, Arena scratch, Slice<Str> lines, PbQuery *q)
{
    PbOut   r = {};
    PbIndex x = pbindex(&scratch, lines, q->psid);
    r.entries = x.shown.len;
    r.first   = x.shown.len ? pbentryat(&x, 0)->seq : 0;
    r.last    = x.shown.len ? pbentryat(&x, x.shown.len-1)->seq : 0;
    Buf b(a, 4096);
    if (!x.shown.len) {
        print(&b, "No conversation yet.");
        r.text = finish(&b);
        return r;
    }

    i64 lo = q->from>0 ? q->from : 0;
    i64 hi = q->to>0   ? q->to   : I64MAX;
    if (q->query.len) {
        // Matches, in log order, the newest RS_HITS if more
        Slice<iz> hits = {};
        hits.data = alloc<iz>(&scratch, x.shown.len);
        hits.cap  = x.shown.len;
        Arena hitarena = scratch;
        for (iz k = pbfrom(&x, lo); k<x.shown.len && pbentryat(&x, k)->seq<=hi; k++) {
            Arena  t = hitarena;
            PbText e = pbtext(&t, &x, pbentryat(&x, k), q->reasoning);
            if (pbmatches(concat(&t, concat(&t, e.head, "\n"), e.body), q->query)) {
                hits.data[hits.len++] = k;
            }
        }
        if (!hits.len) {
            print(&b, "No entry has every word of the query.");
            r.text = finish(&b);
            return r;
        }
        iz skip = hits.len>RS_HITS ? hits.len-RS_HITS : 0;
        print(&b, (i64)hits.len);
        print(&b, hits.len==1 ? Str(" entry matches") : Str(" entries match"));
        if (skip) {
            print(&b, ", the newest ");
            print(&b, (i64)RS_HITS);
            print(&b, " shown; to=");
            print(&b, pbentryat(&x, hits[skip])->seq - 1);
            print(&b, " finds older ones");
        }
        print(&b, ". around=ID shows one whole.\n\n");
        for (iz i = skip; i < hits.len; i++) {
            Arena   t = scratch;
            PbLine *l = pbentryat(&x, hits[i]);
            PbText  e = pbtext(&t, &x, l, q->reasoning);
            pbhit(&b, l->seq, &e, q->query);
            r.outside = l->outside>r.outside ? l->outside : r.outside;
        }
        r.text = trimright(finish(&b));
        return r;
    }

    iz beg = 0, end = 0;  // the entries listed, [beg, end)
    iz whole = -1;        // the one shown whole
    if (q->around > 0) {
        iz at = pbfrom(&x, q->around);
        if (at<x.shown.len && pbentryat(&x, at)->seq==q->around) {
            whole = at;
        } else {
            pbmissing(&b, &x, q->around);
        }
        iz lim0 = at>RS_AROUND ? at-RS_AROUND : 0;  // as far as neighbors go
        iz lim1 = at + (iz)RS_AROUND + (whole>=0);
        lim1 = lim1<x.shown.len ? lim1 : x.shown.len;
        // Neighbors as room allows, nearest first, around the one whole
        iz room = RS_SHOW - b.len;
        if (whole >= 0) {
            Arena  t = scratch;
            PbText e = pbtext(&t, &x, pbentryat(&x, whole), q->reasoning);
            room -= e.body.len<RS_SHOW-RS_TEXT ? e.body.len : RS_SHOW-RS_TEXT;
        }
        beg = at;
        end = whole>=0 ? at+1 : at;
        for (b32 more = 1; more;) {
            more = 0;
            if (beg > lim0) {
                iz n = pbsize(scratch, &x, beg-1, q->reasoning);
                if (n <= room) {
                    room -= n;
                    beg--;
                    more = 1;
                }
            }
            if (end < lim1) {
                iz n = pbsize(scratch, &x, end, q->reasoning);
                if (n <= room) {
                    room -= n;
                    end++;
                    more = 1;
                }
            }
        }
    } else if (q->from > 0) {
        beg = pbfrom(&x, lo);
        end = beg;
        for (iz room = RS_SHOW; end<x.shown.len && pbentryat(&x, end)->seq<=hi; end++) {
            iz n = pbsize(scratch, &x, end, q->reasoning);
            if (n>room && end>beg) {
                break;
            }
            room -= n;
        }
    } else {
        // The latest, or those ending at to
        end = pbfrom(&x, hi==I64MAX ? hi : hi+1);
        beg = end;
        for (iz room = RS_SHOW; beg > 0; beg--) {
            iz n = pbsize(scratch, &x, beg-1, q->reasoning);
            if (n>room && beg<end) {
                break;
            }
            room -= n;
        }
    }

    if (beg == end) {
        print(&b, "No entries there.");
    }
    for (iz k = beg; k < end; k++) {
        i32 o = pbentryat(&x, k)->outside;
        r.outside = o>r.outside ? o : r.outside;
        if (k == whole) {
            Arena   t = scratch;
            PbLine *l = pbentryat(&x, k);
            PbText  e = pbtext(&t, &x, l, q->reasoning);
            pbprint(&b, l->seq, &e, RS_SHOW - RS_TEXT);
        } else {
            pblisted(&b, scratch, &x, k, q->reasoning);
        }
    }
    b32 earlier = beg > 0;
    b32 later   = end < x.shown.len;
    if (earlier || later) {
        print(&b, "(");
        if (earlier) {
            print(&b, "earlier: to=");
            print(&b, pbentryat(&x, beg-1)->seq);
        }
        if (later) {
            print(&b, earlier ? Str("; later: from=") : Str("later: from="));
            print(&b, pbentryat(&x, end)->seq);
        }
        print(&b, ")");
    }
    r.text = trimright(finish(&b));
    return r;
}
