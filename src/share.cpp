// Sharing: the sessions that phones may see, and steer within limits
//
// The user shares a session at the computer (share {sid, on}), and with
// it the subagents it has and will have, but never a fork or a side chat
// of it. That is kept as a sidecar of its log, shared, holding when a
// phone last had it open (epoch ms), so that it outlives the engine. It
// ends as the user says so, on a phone too, as the session is archived,
// deleted or goes to the Trash, and by itself once no phone has had it
// open for a day (SHARE_DAY).
//
// Until then a phone counts as one more window on the session, whether
// one is there or not (attending): an ask waits, with no deadline
// (askclock), and closing the session leaves it running (closesession).
//
// Commands from a phone carry its name (phone), which the log keeps with
// the messages and answers they make. The name only takes away: whoever
// speaks for a phone adds it, and phonegate then lets through what a
// phone may do. That is as far as the session's sandbox reaches, and
// what the user allowed the session for good, so a session in Bypass
// mode, or whose commands run unsandboxed, a phone only watches, stops
// and denies (phonesteer). Two things that no sandbox holds ask first
// where a phone may steer (phoned), whatever was allowed: the desktop,
// from which the agent could click in Prospero's own window, and
// subagents on other hosts. A phone allows neither (phoneallow), and the
// asks of those on other hosts don't wait for one, as it doesn't see
// them (farattend).
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    SHARE_DAY  = (i64)24*60*60*SEC,  // without a phone, sharing ends
    SHARE_KEEP = (i64)10*60*SEC,     // a phone's use is kept this often
};

enum : i32 {
    PHONE_NAMEMAX = 64,  // bytes
};

// How long sharing lasts without a phone, in milliseconds.
static i64 sharelasts(Engine *e)
{
    return scaled(e, SHARE_DAY) / MS;
}

// The top of a session's tree, which the tree is shared by: the session
// itself, or its topmost ancestor, in memory or not (upfresh). Null if
// an ancestor's log can't be read.
static Str sharetop(Session *s)
{
    iz n = s->ups.len;
    if (!n) {
        return s->psid.len ? Str{} : s->sid;
    }
    return s->ups[n-1].psid.len ? Str{} : s->ups[n-1].sid;
}

static Share *shareof(Engine *e, Str sid)
{
    for (iz i = 0; i < e->shares.len; i++) {
        if (e->shares[i].sid == sid) {
            return &e->shares[i];
        }
    }
    return 0;
}

// Whether a session is shared with phones, or one that it works for is.
static b32 shared(Session *s)
{
    return s->e->shares.len && shareof(s->e, sharetop(s));
}

// The time a session's sidecar holds, or 0.
static i64 sharetime(Engine *e, Arena scratch, Str sid)
{
    Int v = parseint(trim(sidecarget(e, &scratch, sid, "shared", 32)));
    return v.ok && v.val>0 ? v.val : 0;
}

// When a phone last had a session open, by its sidecar, or 0 if it isn't
// shared, or was longer ago. A time ahead of the clock, which was set
// back since, doesn't count: sharing never comes back by itself. Nor
// does one whose sharing ended here, but whose sidecar couldn't go.
static i64 shareget(Engine *e, Arena scratch, Str sid)
{
    i64 at  = sharetime(e, scratch, sid);
    i64 now = os_time(e->os);
    if (!at || now-at>=sharelasts(e) || at-now>scaled(e, SHARE_KEEP)/MS) {
        return 0;
    }
    for (iz i = 0; i < e->shareends.len; i++) {
        if (e->shareends[i].used==at && e->shareends[i].sid==sid) {
            return 0;
        }
    }
    return at<now ? at : now;
}

// When a session's sharing ends unless a phone has it open before then
// (epoch ms), or 0 if it isn't shared: for the sessions list.
static i64 shareuntil(Engine *e, Arena scratch, Str sid)
{
    i64 at = shareget(e, scratch, sid);
    return at ? at+sharelasts(e) : 0;
}

static Str shareput(Engine *e, Arena scratch, Str sid, i64 at)
{
    Buf b(&scratch, 24);
    print(&b, at);
    Str v = finish(&b);
    return sidecarput(e, scratch, sid, "shared", v);
}

static void shareset(Engine *e, Str sid, i64 at)
{
    Share *h = shareof(e, sid);
    if (h) {
        h->used = at;
    } else {
        e->shares = push(&e->perm, e->shares, Share{clone(&e->perm, sid), at});
    }
}

static void sharedrop(Engine *e, Share *h)
{
    *h = e->shares[e->shares.len-1];
    e->shares.len--;
}

// A session is gone for good (deletetree), and its sidecar with it.
static void shareforget(Engine *e, Str sid)
{
    Share *h = shareof(e, sid);
    if (h) {
        sharedrop(e, h);
    }
}

// Whether no other process has a session open: this one may answer for it.
static b32 shareours(Engine *e, Arena scratch, Str sid)
{
    Str lock = sidecarpath(&scratch, e, sid, "lock");
    return heldlock(e, sid)>=0 || !os_lockheld(e->os, scratch, lock);
}

// How many shared sessions this process answers for (status): a host
// doesn't exit as idle while there is one. What another process ended,
// or deleted, meanwhile doesn't count.
static i64 sharecount(Engine *e, Arena scratch)
{
    i64 n = 0;
    for (iz i = 0; i < e->shares.len; i++) {
        Str sid = e->shares[i].sid;
        n += heldlock(e, sid)>=0 ||
             (shareours(e, scratch, sid) && shareget(e, scratch, sid));
    }
    return n;
}

// Take up what the sidecar of a session's tree says as the session comes
// into memory: another process may have changed it. A tree that another
// process has open is that one's to share.
static void shareread(Session *s, Arena scratch)
{
    Engine *e   = s->e;
    Str     sid = sharetop(s);
    i64     at  = sid.len && shareours(e, scratch, sid) ? shareget(e, scratch, sid) : 0;
    Share  *h   = shareof(e, sid);
    if (at) {
        shareset(e, sid, at);
    } else if (h) {
        sharedrop(e, h);
    }
}

// Those shared as the engine starts, and those that another process has
// shared since, which are this one's to share once that one closes them.
// One whose day passed meanwhile is shared no more, and its sidecar goes.
static void sharescan(Engine *e, Arena scratch)
{
    Str dir = join(&scratch, e->statedir, "sessions");
    for (Dirent *d = os_list(e->os, &scratch, dir); d; d = d->next) {
        Arena a = scratch;
        if (!d->isdir || shareof(e, d->name) ||
                !sidecarget(e, &a, d->name, "shared", 32).data) {
            continue;
        }
        i64 at = shareget(e, a, d->name);
        if (at) {
            shareset(e, d->name, at);
        } else {
            sidecarput(e, a, d->name, "shared", {});
        }
    }
}

// A session shared while its frontends have it closed goes on as one
// they have open, and closes once sharing ends (shareend), or, if it was
// parked as another process ended that, as it comes back.
static void shareheed(Session *s)
{
    b32 on = shared(s);
    if (on && s->closed) {
        s->left   = s->forget ? LEFT_FORGET : LEFT_CLOSE;
        s->closed = 0;
        s->forget = 0;
    } else if (!on && s->left) {
        s->closed = 1;
        s->forget = s->left == LEFT_FORGET;
        s->left   = 0;
        parkanew(s);
    }
}

// Tell the frontends whether a session is shared of which sharetell
// won't, as it isn't in memory: until 0 if not.
static void sharesay(Engine *e, Arena scratch, Str sid, i64 until)
{
    Buf   b(&scratch, 256);
    EvOut w = evbegin(&b, sid, 0, os_time(e->os), EV_SHARE);
    putintkey(&w.json, "on", until != 0);
    if (until) {
        putintkey(&w.json, "until", until);
    }
    emit(e, evend(&w));
}

// Why a session has no sharing of its own, by its log, or null.
static Str sharelone(Engine *e, Arena scratch, Str sid)
{
    Str   log = sidecarpath(&scratch, e, sid, "events.jsonl");
    EvRec rec = evparse(&scratch, loghead(e->os, &scratch, log).head);
    if (rec.ev != EV_SESSION) {
        return "no such session";
    } else if (jsonstr(jsonget(rec.root, "parent")).len) {
        return "a subagent is shared with the session that started it: name that one";
    }
    return {};
}

// Share a session, or start its day over. Returns why not, else null.
static Str sharebegin(Engine *e, Arena scratch, Str sid)
{
    Str no = sharelone(e, scratch, sid);
    if (no.len) {
        return no;
    } else if (sidecarget(e, &scratch, sid, "trashed", 32).data) {
        return "in the Trash: restore it first";
    } else if (sidecarget(e, &scratch, sid, "archived", 16).data) {
        return "archived: take it out of the archive first";
    }
    i64 now = os_time(e->os);
    Str err = shareput(e, scratch, sid, now);
    if (err.len) {
        return err;
    }
    shareset(e, sid, now);
    for (Session *t = e->sessions; t; t = t->next) {
        if (sharetop(t) == sid) {
            shareheed(t);
            mcpaskagain(t);
            askclock(t, scratch, 0);  // it waits as long as it takes
        }
    }
    if (!findsession(e, sid)) {
        sharesay(e, scratch, sid, now+sharelasts(e));
    }
    return {};
}

// End a session's sharing, if it is shared. Its asks have their
// deadlines again, from now, or are denied where no window has it open,
// and what its windows closed meanwhile closes now: if it is parked, it
// lets go of its lock, as a closed one does. Returns why its sidecar
// can't go, which shares it again at the next start (shareget), or,
// where another process has it open, leaves it shared, or why it has no
// sharing to end (sharelone), else null.
static Str shareend(Engine *e, Arena scratch, Str sid)
{
    Share *h = shareof(e, sid);
    if (!h && !sidecarget(e, &scratch, sid, "shared", 32).data) {
        return sharelone(e, scratch, sid);
    }
    Str err = sidecarput(e, scratch, sid, "shared", {});
    if (err.len && !(h && shareours(e, scratch, sid))) {
        return err;  // another process's to end
    } else if (err.len) {
        Share k = {clone(&e->perm, sid), sharetime(e, scratch, sid)};
        e->shareends = push(&e->perm, e->shareends, k);
    }
    if (h) {
        sharedrop(e, h);
    }
    Session *s = findsession(e, sid);
    if (!s || !s->sharesig) {  // sharetell hasn't told of its sharing yet
        sharesay(e, scratch, sid, 0);
    }
    for (Session *t = e->sessions; h && t; t = t->next) {
        if (sharetop(t) == sid) {
            askclock(t, scratch, 0);
            if (t->left && !t->alone) {
                closesession(t, scratch, t->left==LEFT_FORGET);
            }
            shareheed(t);  // one woken since goes on by itself
        }
    }
    for (iz i = e->parked.len-1; h && i >= 0; i--) {
        if (e->parked[i].left && e->parked[i].top==sid) {
            parkforget(e, scratch, i);
        }
    }
    unattend(e, scratch);
    return err;
}

// When sharing next ends by itself, in ticks. By the wall clock, which
// goes on while the computer sleeps.
static i64 sharenext(Engine *e)
{
    i64 r = I64MAX;
    if (e->quitting) {
        return r;
    } else if (!e->sharesread) {
        return os_ticks(e->os);
    }
    for (iz i = 0; i < e->shares.len; i++) {
        i64 left = e->shares[i].used + sharelasts(e) - os_time(e->os);
        i64 at   = os_ticks(e->os) + (left>0 ? left*MS : 0);
        r = at<r ? at : r;
    }
    return r;
}

// What a phone may do

// Why a phone may not steer a session, nor allow its asks, or null, in
// words to follow "a phone can't ...: ". The session's own mode and
// shells decide, and those of the sessions it works for: any shell the
// agent may name (shellcall), as each command picks one.
static Str phonesteer(Session *s)
{
    for (i32 n = 0; s && n<=TASK_DEPTH+8; s = s->parent, n++) {
        Engine *e = s->e;
        if (s->mode == MODE_BYPASS) {
            return "Bypass mode is on";
        } else if (!tooloffered(&s->te, TOOL_SHELL) || sandboxmode(e, s)==SBMODE_REQUIRED) {
            continue;  // no commands, or none outside the sandbox
        }
        b32 boxed = sandboxes(s, &s->te.shell);
        for (iz i = 0; boxed && i < s->te.shells.len; i++) {
            Shell *sh    = &s->te.shells[i];
            b32    other = !(sh->name == s->te.shell.name);
            boxed = (other && shellsaysoff(e, sh)) || sandboxes(s, sh);
        }
        if (!boxed) {
            return "the session's commands run outside the sandbox";
        }
    }
    return {};
}

// Whether a phone may steer the session now. What no sandbox holds is
// then the user's to allow, each time, whatever was allowed for good
// (deskcall, taskneedsask).
static b32 phoned(Session *s)
{
    return shared(s) && !phonesteer(s).len;
}

// Whether the sandbox hides from the session's commands what an ask is
// about, or anything in it, if a folder: the state directory, what the
// user denied, and the files of file: secrets (sandboxplan's reads). It
// goes by where the path led as the agent asked, for that is what an
// answer opens (guardreal), wherever a link there leads since. What was
// not looked up then, or leads nowhere known, counts as hidden. So does a
// Windows device or network path: commands can't open the latter, and a
// mere look at one may send the user's credentials to the host it names,
// before the user allowed it (askmissing).
static b32 phonehides(Session *s, Arena scratch, GuardPath *gp)
{
    Engine *e    = s->e;
    b32     win  = s->guard.win;
    Str     at[] = {gp->path, gp->real};
    for (iz i = 0; i < countof(at); i++) {
        if (!at[i].len || devicepath(at[i], win) || netpath(at[i], win)) {
            return 1;
        }
    }
    SbGuard bg  = {};
    bg.g         = s->guard;
    bg.mode      = planning(s) ? GUARD_PLAN : GUARD_BUILD;
    bg.statereal = e->statedir.len ? sbreal(e, &scratch, e->statedir) : Str{};
    for (iz i = 0; e->cfg && i < e->cfg->keys.len; i++) {
        bg.keys = push(&scratch, bg.keys, sbreal(e, &scratch, e->cfg->keys[i]));
    }
    SandboxPlan p = sandboxplan(&scratch, &bg, 0);
    for (iz i = 0; i < p.reads.len; i++) {
        if (p.reads[i].act==SBR_DENY && sbwithin(gp->real, p.reads[i].path, win)) {
            return 1;
        }
    }
    return !sandboxallows(&p, gp->real, 0);
}

// Why a phone may not allow the ask that waits in a session it may
// steer, or null, in words to follow "a phone can't allow this: ". It
// allows what the session's commands could do without asking, plans, the
// agent's questions, and what a plugin wants the user to decide.
static Str phoneallow(Session *s, Arena scratch)
{
    Ask *k   = &s->ask;
    Str  net = shellnet(s->e, s, &s->te.shell)==SBNET_FULL
               ? Str{} : Str("the session's commands don't have the whole network");
    if (k->plugin) {
        return {};  // the call's own ask, if it needs one, comes next
    } else if (k->mcp || k->project) {
        return "MCP servers run outside the sandbox";
    } else if (k->approve) {
        return "it gives away credentials for good";
    } else if (k->far) {
        return "this computer's sandbox doesn't hold what runs on another host";
    }
    switch (k->tool) {
    case TOOL_PLANENTER:
    case TOOL_PLANEXIT:
    case TOOL_ASKUSER:
        return {};
    case TOOL_DESKTOP:
        return "the sandbox doesn't hold what is done on the desktop";
    case TOOL_WEBSEARCH:
    case TOOL_WEBFETCH:
        return net;
    case TOOL_TASK:
        // A container, even one without the network: its image may have to
        // be fetched, from where the agent says. A copy is made only after
        // that, of what then has the folder's name.
        return k->gp.path.len ? Str("the sandbox doesn't hold what a container copies") : net;
    }
    if (!k->gp.path.len) {
        return "it needs the computer";
    } else if (k->gwrite) {
        return "the session's commands can't write there";
    } else if (k->cmd.len && !k->agent) {
        return "the program runs outside the sandbox";  // a [command]'s, by name
    } else if (k->gp.deny.data || k->gp.state.data || phonehides(s, scratch, &k->gp)) {
        return "the session's commands can't read all of that";
    }
    return {};
}

// Tell the frontends how a session in memory stands, as that changes:
// whether it is shared, whether a phone may steer it, and allow the ask
// that waits, or why not.
static void sharetell(Session *s, Arena scratch)
{
    Engine *e = s->e;
    Share  *h = e->shares.len ? shareof(e, sharetop(s)) : 0;
    if (!h && !s->sharesig) {
        s->shareask = 0;
        return;
    }
    // By what decides it, as the engine's every turn of its loop comes here
    Str why = h ? phonesteer(s) : Str{};
    b32 ask = h && s->state==S_ASK;
    u64 v[] = {
        h ? (u64)h->used : 0, hash(why), ask ? hash(s->ask.req) : 0,
        ask ? (u64)shellnet(e, s, &s->te.shell) : 0, (u64)s->denies.len,
        e->cfg ? (u64)e->cfg->rev : 0,
    };
    u64 sig = h ? hash(Str{(u8 *)v, (iz)sizeof(v)}) | 1 : 0;
    if (sig == s->sharesig) {
        return;
    }
    s->sharesig = sig;
    if (ask != s->shareask) {
        s->shareask = ask;
        listagain(s, scratch);
    }
    Str   no = !ask ? Str{} : why.len ? why : phoneallow(s, scratch);
    Buf   b(&scratch, 512 + s->ask.req.len);
    EvOut w = sbegin(s, &b, EV_SHARE);
    putintkey(&w.json, "on", h != 0);
    if (s->psid.len) {
        putstrkey(&w.json, "top", sharetop(s));
    }
    if (h) {
        putintkey(&w.json, "until", h->used+sharelasts(e));
        putintkey(&w.json, "steer", !why.len);
        if (why.len) {
            putstrkey(&w.json, "why", why);
        }
    }
    if (ask) {
        putkey(&w.json, "ask");
        putobject(&w.json);
        putstrkey(&w.json, "req", s->ask.req);
        putintkey(&w.json, "allow", !no.len);
        if (no.len) {
            putstrkey(&w.json, "why", no);
        }
        putend(&w.json);
    }
    ssend(s, &w);
}

// End what is due, and tell the frontends what changed.
static void sharetick(Engine *e, Arena scratch)
{
    if (e->quitting) {
        return;  // kept for the next start
    } else if (!e->sharesread) {
        e->sharesread = 1;
        sharescan(e, scratch);
    }
    i64 now = os_time(e->os);
    for (iz i = 0; i < e->shares.len;) {
        Share *h = &e->shares[i];
        h->used  = h->used<now ? h->used : now;  // the clock was set back
        if (now-h->used < sharelasts(e)) {
            i++;
            continue;
        }
        // A phone may have used it since in another process
        i64 at = heldlock(e, h->sid)<0 ? shareget(e, scratch, h->sid) : 0;
        if (at) {
            h->used = at;
            i++;
        } else if (shareours(e, scratch, h->sid)) {
            shareend(e, scratch, h->sid);  // the last takes its place
        } else {
            sharedrop(e, h);  // the process that has it open ends it
        }
    }
    for (Session *s = e->sessions; s; s = s->next) {
        sharetell(s, scratch);
    }
}

// The name of the phone a command comes from: one line of text, or null.
static Str phoneof(Json *j)
{
    Str name = trim(jsonstr(jsonget(j, "phone")));
    b32 ok   = name.len <= PHONE_NAMEMAX;
    for (iz i = 0; ok && i < name.len; i++) {
        ok = name[i]>=0x20 && name[i]!=0x7f;
    }
    return ok ? name : Str{};
}

// Why a phone's command is refused, in *a, else null. The sessions above
// the one it is for are brought into memory with it, as their modes and
// shells count too (phonesteer).
static Str phonerefuse(Engine *e, Arena *a, i32 cmd, Json *j)
{
    Str      sid   = jsonstr(jsonget(j, "sid"));
    Session *s     = findsession(e, sid);
    i64      first = 0;
    if (!phoneof(j).len) {
        return "phone must name the phone, in a line of at most 64 bytes";
    }
    if (!s && !e->quitting) {
        s = revive(e, *a, sid, {}, {}, &first);
    }
    if (!s) {
        return "no such open session";
    }
    Session *top = s;
    for (i32 n = 0; top->psid.len && n<=TASK_DEPTH+8; n++) {
        if (!top->parent && !e->quitting) {
            revive(e, *a, top->psid, {}, {}, &first);  // which links the two
        }
        if (!top->parent) {
            break;
        }
        top = top->parent;
    }
    if (top->psid.len) {
        return "the session that this one works for isn't open";
    }
    Share *h   = top->readonly ? 0 : shareof(e, top->sid);
    i64    now = os_time(e->os);
    if (!h || now-h->used>=sharelasts(e)) {
        return "this session isn't shared with mobile devices";
    }
    if (now<h->used || now-h->used>=scaled(e, SHARE_KEEP)/MS) {
        h->used = now;
        shareput(e, *a, top->sid, now);
    }

    upfresh(s, *a);
    Str steer = phonesteer(s);
    Str no    = steer.len ? concat(a, "a mobile device can't steer this session: ", steer) : Str{};
    switch (cmd) {
    case CMD_CANCEL:
    case CMD_CALLSTOP:
    case CMD_JOBKILL:
        return {};
    case CMD_SHARE:
        if (jsonflag(jsonget(j, "seen"), 0) || !jsonflag(jsonget(j, "on"), 1)) {
            return {};
        }
        return "a session is shared at the computer";
    case CMD_PROMPT:
    case CMD_STEER: {
        Str const more[] = {"images", "files", "sessions", "skill"};
        for (iz i = 0; !no.len && i < countof(more); i++) {
            if (jsonget(j, more[i])->type != JSON_MISSING) {
                return "a mobile device sends text alone";
            }
        }
    } return no;
    case CMD_CONTINUE:
        // Its page may not know yet that what waited is gone, or was sent
        if (!no.len && !busy(s) && !s->paused && !s->queued.len && !s->endcut) {
            return "nothing to continue: the last turn was not cut short";
        }
        return no;
    case CMD_UNQUEUE:
    case CMD_PAUSE:
    case CMD_BACKGROUND:
        return no;
    case CMD_ANSWER: {
        if (s->state!=S_ASK || jsonstr(jsonget(j, "req"))!=s->ask.req) {
            return {};  // refused as anyone's is
        }
        Str how = jsonstr(jsonget(j, "decision"));
        if (how == "deny") {
            // A note is words to the agent, as a prompt is
            return trim(jsonstr(jsonget(j, "note"))).len ? no : Str{};
        } else if (how=="always" || how=="trust") {
            return "a mobile device allows a request once, never for good";
        }
        Str why = steer.len ? steer : phoneallow(s, *a);
        return why.len ? concat(a, "a mobile device can't allow this: ", why) : Str{};
    }
    }
    return "a mobile device can't do this";
}

// Whether a phone's command goes on to its handler: else it is refused,
// and answered here.
static b32 phonegate(Engine *e, Arena scratch, i64 id, i32 cmd, Json *j)
{
    Str why = phonerefuse(e, &scratch, cmd, j);
    if (why.len) {
        reply(e, scratch, id, 0, why, jsonstr(jsonget(j, "sid")));
    }
    return !why.len;
}

// share {sid, on}: a session shared with phones, or with on 0 no longer,
// open here or not. With seen, a phone (phone) says that it has it open
// now, which phonegate noted.
static void cmdshare(Engine *e, Arena scratch, i64 id, Json *j)
{
    Str sid = jsonstr(jsonget(j, "sid"));
    Str err = {};
    if (!validsid(sid)) {
        err = "invalid session id";
        sid = {};
    } else if (jsonflag(jsonget(j, "seen"), 0)) {
        err = phoneof(j).len ? Str{} : Str("seen is a mobile device's to say");
    } else if (jsonflag(jsonget(j, "on"), 1)) {
        err = sharebegin(e, scratch, sid);
    } else {
        err = shareend(e, scratch, sid);
    }
    reply(e, scratch, id, !err.len, err, sid);
}
