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
// one is there or not (attending): an ask waits, for longer than it
// would else (askwaits), and closing the session leaves it running (closesession).
//
// Commands from a phone carry its name (phone), which the log keeps with
// the messages and answers they make. The name only takes away: whoever
// speaks for a phone adds it, and phonegate then lets through what a
// phone may do. That is as far as the session's sandbox reaches, and
// what the user allowed the session for good, so a session in Bypass
// mode, or whose commands run unsandboxed, a phone only watches, stops
// and denies (phonesteer). With [mobile] steer = any none of that holds:
// a phone may do there what the user may, but for the answers that allow
// for good. A plain allow of credentials holds for good all the same, and
// one of a project's servers for the session, as at the computer.
//
// Two things that no sandbox holds ask first
// where a phone may steer (phoned), whatever was allowed: the desktop,
// from which the agent could click in Prospero's own window, and
// subagents on other hosts. A phone allows neither (phoneallow), and the
// asks of those on other hosts don't wait for one, as it doesn't see
// them (farattend). As a phone may end the sharing too, with its own
// message still at work, both go on asking until the user sends the
// session one at the computer (phoneword).
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    SHARE_DAY  = (i64)24*60*60*SEC,  // without a phone, sharing ends
    SHARE_KEEP = (i64)10*60*SEC,     // a phone's use is kept this often
};

enum : i32 {
    PHONE_NAMEMAX = 64,  // bytes
    PHONE_QUEUE   = 32,  // messages waiting in a session, for one more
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

// Whether phones may come to a session here, as it is shared, or one
// that it works for is. None come to a process that doesn't serve them,
// such as a run's, which has nobody wait for them.
static b32 shared(Session *s)
{
    Engine *e = s->e;
    Share  *h = e->shares.len && e->stays ? shareof(e, sharetop(s)) : 0;
    return h && !h->away;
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

static void phonesshares(Engine *, Str sid);  // phoneserve.cpp

// Whether another process has it open, as was just seen.
static void shareaway(Engine *e, Share *h, b32 away)
{
    if (h->away != away) {
        h->away = away;
        phonesshares(e, away ? h->sid : Str{});
    }
}

static void shareset(Engine *e, Str sid, i64 at)
{
    Share *h = shareof(e, sid);
    if (h) {
        h->used = at;
        shareaway(e, h, 0);
    } else {
        e->shares = push(&e->perm, e->shares, Share{clone(&e->perm, sid), at, 0});
        phonesshares(e, {});
    }
}

static void sharedrop(Engine *e, Share *h)
{
    Str sid = h->sid;
    *h = e->shares[e->shares.len-1];
    e->shares.len--;
    phonesshares(e, sid);  // the phones that have it open hear of it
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

static Str shareend(Engine *, Arena, Str sid);

// How many shared sessions this process answers for (status): a host
// doesn't exit as idle while there is one. Those not open here are
// looked at again: another process may have one open, which is that
// one's to share until it closes it, and may have ended its sharing, or
// deleted it.
static i64 sharecount(Engine *e, Arena scratch)
{
    i64 n = 0;
    for (iz i = 0; i < e->shares.len;) {
        Share *h = &e->shares[i];
        if (heldlock(e, h->sid)<0 && shareours(e, scratch, h->sid) &&
                !shareget(e, scratch, h->sid)) {
            shareend(e, scratch, h->sid);  // the last takes its place
            continue;
        }
        shareaway(e, h, !shareours(e, scratch, h->sid));
        n += !h->away;
        i++;
    }
    return n;
}

// Take up what the sidecar of a session's tree says as the session comes
// into memory: another process may have changed it. A tree that another
// process has open is that one's to share.
static void shareread(Session *s, Arena scratch)
{
    Engine *e    = s->e;
    Str     sid  = sharetop(s);
    b32     ours = sid.len && shareours(e, scratch, sid);
    i64     at   = ours ? shareget(e, scratch, sid) : 0;
    Share  *h    = shareof(e, sid);
    if (at) {
        shareset(e, sid, at);
    } else if (h && ours) {
        sharedrop(e, h);
    } else if (h) {
        shareaway(e, h, 1);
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
            askclock(t, scratch, 1);  // it has longer (askwaits)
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
        Share k = {clone(&e->perm, sid), sharetime(e, scratch, sid), 0};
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
            askclock(t, scratch, 1);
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

// Whether phones may do in a shared session what the user may, whatever
// holds its commands, for one who has a sandbox around Prospero, say.
static b32 phonesany(Engine *e)
{
    return e->cfg && trim(cfgget(e->cfg, "mobile", {}, "steer", 0))=="any";
}

// Why no sandbox holds a session, or null, in words to follow "a phone
// can't ...: ". The session's own mode and shells decide, and those of
// the sessions it works for: any shell the agent may name (shellcall),
// as each command picks one.
static Str phonefree(Session *s)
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

// Why a phone may not steer a session, nor allow its asks, or null, as
// for one that isn't in memory (s null).
static Str phonesteer(Session *s)
{
    return !s || phonesany(s->e) ? Str{} : phonefree(s);
}

// The phone that what a session does goes back to, by its name: the
// latest message or answer there is from it, or in a session that this
// one works for. Null if it is the user's at the computer, or nobody's.
static Str phoneword(Session *s)
{
    Str r = {};
    for (i32 n = 0; s && !r.len && n<=TASK_DEPTH+8; s = s->parent, n++) {
        r = s->byphone;
    }
    return r;
}

// Whether a phone may steer the session now, or did last, shared still
// or not. What no sandbox holds is then the user's to allow, each time,
// whatever was allowed for good (deskcall, taskneedsask). Not where
// phones may do all that the user may.
static b32 phoned(Session *s)
{
    return !phonesany(s->e) && (shared(s) || phoneword(s).len) && !phonesteer(s).len;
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
// agent's questions, and what a plugin wants the user to decide, or with
// [mobile] steer = any whatever it is.
static Str phoneallow(Session *s, Arena scratch)
{
    if (phonesany(s->e)) {
        return {};
    }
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
    Share  *h = shared(s) ? shareof(e, sharetop(s)) : 0;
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
        if (phonesany(e)) {
            putintkey(&w.json, "any", 1);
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

static u64 phonesentname(Str phone, Str once)
{
    u64 v[] = {hash(phone), hash(once)};
    return hash({(u8 *)v, (iz)sizeof(v)});
}

// The phone that a session takes a message from, by the command, or by
// the message's record in the log: with the name it gave the message, it
// is remembered, in the log too, so that the same message isn't taken
// again as the phone sends it again, not knowing whether it came through.
static FromPhone phonesends(Session *s, Json *j, Str text)
{
    FromPhone r = {phoneof(j), {}};
    if (r.name.len) {
        r.name = clone(&s->perm, r.name);
        r.once = clone(&s->perm, jsonstr(jsonget(j, "once")));
    }
    if (r.once.len) {
        PhoneSent m = {phonesentname(r.name, r.once), hash(text)};
        s->phonesent = push(&s->perm, s->phonesent, m);
    }
    return r;
}

// Whether a phone's message was taken before: 1, or -1 if another by the
// same name was.
static i32 phonetwice(Session *s, Json *j)
{
    Str once = jsonstr(jsonget(j, "once"));
    u64 name = phonesentname(phoneof(j), once);
    u64 text = hash(jsonstr(jsonget(j, "text")));
    for (iz i = 0; once.len && i < s->phonesent.len; i++) {
        PhoneSent m = s->phonesent[i];
        if (m.name == name) {
            return m.text==text ? 1 : -1;
        }
    }
    return 0;
}

// Whether a session not in memory is shared, or one that it works for, by
// their logs. Of one that works for a session on another host it isn't
// known: that one's host shares them.
static b32 sharedlog(Engine *e, Arena scratch, Str sid)
{
    for (i32 n = 0; validsid(sid) && n<=TASK_DEPTH+8; n++) {
        Str   log = sidecarpath(&scratch, e, sid, "events.jsonl");
        EvRec rec = evparse(&scratch, loghead(e->os, &scratch, log).head);
        if (rec.ev!=EV_SESSION || jsonint(jsonget(rec.root, "remote"), 0)==1) {
            return 0;
        }
        Str up = jsonstr(jsonget(rec.root, "parent"));
        if (!up.len) {
            return shareof(e, sid) != 0;
        }
        sid = up;
    }
    return 0;
}

// Why a phone's command is refused, in *a, else null. A session that
// isn't in memory comes into it, if it is shared, and the sessions above
// it do, as their modes and shells count too (phonesteer). One that a
// window has open read-only is opened for real once it can be. A message
// that was taken before is neither refused nor to be taken: *twice.
static Str phonerefuse(Engine *e, Arena *a, i32 cmd, Json *j, b32 *twice)
{
    Str      no  = "this session isn't shared with mobile devices";
    Str      sid = jsonstr(jsonget(j, "sid"));
    Session *s   = findsession(e, sid);
    if (!phoneof(j).len) {
        return "phone must name the phone, in a line of at most 64 bytes";
    } else if ((!s || s->readonly) && !sharedlog(e, *a, sid)) {
        return no;
    }
    if ((!s || s->readonly) && !e->quitting) {
        s = bgparent(e, *a, sid);
    }
    Session *top = s;
    for (i32 n = 0; top && top->psid.len && n<=TASK_DEPTH+8; n++) {
        b32 here = top->parent && !top->parent->readonly;
        if (!here && !e->quitting && (top->parent || sharedlog(e, *a, top->psid))) {
            bgparent(e, *a, top->psid);  // which links the two
        }
        if (!top->parent && !shareof(e, sharetop(top))) {
            return no;
        }
        top = top->parent;
    }
    b32 away = top && (s->readonly || top->readonly);
    if (!top || top->psid.len || away) {
        Str which = !top ? sid : top->psid.len ? top->psid : top->sid;
        return e->quitting ? Str("Prospero is closing") :
               away || !shareours(e, *a, which)
               ? Str("another Prospero on this computer has this session open")
               : Str("this session can't be opened");
    }
    Share *h   = shareof(e, top->sid);
    i64    now = os_time(e->os);
    if (!h || now-h->used>=sharelasts(e)) {
        return no;
    }
    if (now<h->used || now-h->used>=scaled(e, SHARE_KEEP)/MS) {
        h->used = now;
        shareput(e, *a, top->sid, now);
    }

    upfresh(s, *a);
    Str steer = phonesteer(s);
    no = steer.len ? concat(a, "a mobile device can't steer this session: ", steer) : Str{};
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
        if (jsonstr(jsonget(j, "once")).len > PHONE_NAMEMAX) {
            return "once must name the message, in at most 64 bytes";
        }
        i32 was = phonetwice(s, j);
        if (was) {
            *twice = was > 0;
            return *twice ? Str{} : Str("once named another message before");
        }
        if (!no.len && s->queued.len+s->steers.len>=PHONE_QUEUE) {
            return "too many messages wait in this session";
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
    case CMD_ASKTOUCH:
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
// or was done before, and answered here.
static b32 phonegate(Engine *e, Arena scratch, i64 id, i32 cmd, Json *j)
{
    b32 twice = 0;
    Str why   = phonerefuse(e, &scratch, cmd, j, &twice);
    if (why.len || twice) {
        reply(e, scratch, id, twice, why, jsonstr(jsonget(j, "sid")));
    }
    return !why.len && !twice;
}

// What the user may want to know before sharing a session

// Whether a session has no limits (phonefree). One that isn't in memory
// is as its log leaves it, but for its role's tools, and runs its commands
// as the settings are now.
static b32 sharefree(Engine *e, Arena scratch, Str sid)
{
    Session *s     = findsession(e, sid);
    Session *ghost = s ? 0 : ghostsession(e, scratch, sid, {});
    s = s ? s : ghost;
    b32 r = s && phonefree(s).len;
    if (ghost) {
        dropsession(e, ghost);
    }
    return r;
}

// How many other sessions, which the agent of session sid may message
// (toolmessage), have no limits. Their subagents aren't counted.
static i64 sharefrees(Engine *e, Arena scratch, Str sid)
{
    i64      n  = 0;
    SessScan sc = scansessions(e, &scratch);
    for (iz i = 0; i < sc.list.len; i++) {
        ListEntry *en = &sc.list[i];
        if (en->sid==sid || en->parent.len || en->archived || en->trashed || en->locked) {
            continue;
        }
        n += sharefree(e, scratch, en->sid);
    }
    return n;
}

// Something that a session's agent has with no ask, beside its folder and
// its commands' network, as the user allowed for good, or set up so: a
// path it may write to ("write"), an MCP server or a tool of one ("mcp"),
// a site, "search", or "*" for every site ("web"), a container image
// ("image"), a [command] ("command"), a plugin with tools ("plugin"), one
// that judges calls, whose allowing takes the place of the user's
// ("judge"), or one of [sandbox] services ("service"). Not the desktop,
// nor another host, which ask all the same (phoned).
struct ShareMore {
    Str kind;
    Str name;
};

static Slice<ShareMore> sharemoreadd(Arena *a, Slice<ShareMore> r, Str kind, Str name)
{
    for (iz i = 0; i < r.len; i++) {
        if (r[i].kind==kind && r[i].name==name) {
            return r;
        }
    }
    return push(a, r, ShareMore{kind, name});
}

static Slice<ShareMore> sharemore(Session *s, Arena *a, Arena scratch)
{
    Engine *e    = s->e;
    Config *c    = e->cfg;
    b32     net  = shellnet(e, s, &s->te.shell) == SBNET_FULL;
    b32     free = c && !net && !cfgbool(trim(cfgget(c, "web", "", "ask", 0)));
    b32     site = free && tooloffered(&s->te, TOOL_WEBFETCH);
    Slice<ShareMore> r = {};
    for (iz i = 0; i < s->grants.len; i++) {
        Grant g = s->grants[i];
        if (g.image.len) {
            r = sharemoreadd(a, r, "image", g.image);
        } else if (g.web.len) {
            b32 one = g.host.len > 0;
            r = net || (one && site) ? r : sharemoreadd(a, r, "web", one ? g.host : g.web);
        } else if (g.mcp.len) {
            r = sharemoreadd(a, r, "mcp", startswith(g.mcp, "mcp__") ? cuthead(g.mcp, 5) : g.mcp);
        } else if (grantispath(g) && g.write) {
            r = sharemoreadd(a, r, "write", g.path);
        }
    }
    if (!c) {
        return r;
    }

    // Its own more folders, and the settings', but for those in its folder
    Slice<WsRoot> ws    = wsroots(s, &scratch);
    Slice<Str>    paths = {};
    for (iz i = 0; i < ws.len; i++) {
        if (ws[i].why=="session" || ws[i].why=="config") {
            paths = push(&scratch, paths, ws[i].path);
        }
    }
    Slice<Str> boxed = {};
    if (tooloffered(&s->te, TOOL_SHELL)) {
        boxed = cfgpaths(c, &scratch, "sandbox", "", "writable", e->home);
    }
    for (iz i = 0; i < boxed.len; i++) {
        paths = push(&scratch, paths, boxed[i]);
    }
    Str here = sbreal(e, &scratch, s->cwd);
    for (iz i = 0; i < paths.len; i++) {
        Str path = normpath(a, s->cwd, paths[i], HOST_WINDOWS);
        b32 in   = within(here, sbreal(e, &scratch, path), HOST_WINDOWS);
        r = in ? r : sharemoreadd(a, r, "write", path);
    }
    if (free && tooloffered(&s->te, TOOL_WEBSEARCH)) {
        r = sharemoreadd(a, r, "web", "search");
    }
    if (site) {
        r = sharemoreadd(a, r, "web", "*");
    }
    if (tooloffered(&s->te, TOOL_TASK) &&
            cfgbool(trim(cfgget(c, "container", "", "subagents", 0)))) {
        Slice<Str> list = ctrimagelist(&scratch, cfgget(c, "container", "", "images", 0));
        for (iz i = 0; i < list.len; i++) {
            r = sharemoreadd(a, r, "image", list[i]);
        }
    }

    Slice<Str> names = mcpnames(e, &scratch);
    for (iz i = 0; i < names.len; i++) {
        if (cfgtrusts(c, names[i]) && mcpanyallowed(s->mcpfilter, names[i])) {
            r = sharemoreadd(a, r, "mcp", names[i]);
        }
    }
    for (iz i = 0; i < s->mcpsrvs.len; i++) {
        if (mcptrusts(e, scratch, s->mcpsrvs[i])) {  // another computer's too
            r = sharemoreadd(a, r, "mcp", s->mcpsrvs[i]->name);
        }
    }
    for (iz i = 0; i < s->mcpdefs.len; i++) {
        Arena t = scratch;
        Str key = mcpprojkey(&t, &s->mcpdefs[i]);
        if (mcpprojknown(e, t, key) == 2) {
            r = sharemoreadd(a, r, "mcp", s->mcpdefs[i].name);
        }
    }

    names = cfgcommands(&scratch, c->user);
    Str filter = cmdsmall(s) ? Str("") : s->mcpfilter;
    for (iz i = 0; i < names.len; i++) {
        if (toolgiven(c, scratch, filter, names[i])) {
            r = sharemoreadd(a, r, "command", names[i]);
        }
    }
    for (iz i = 0; i < c->plugs.len; i++) {
        CfgPlug *p = &c->plugs[i];
        for (iz k = 0; !p->found && k < p->tools.len; k++) {
            if (plugtoolfor(s, scratch, p, p->tools[k].name)) {
                r = sharemoreadd(a, r, "plugin", p->name);
            }
        }
    }
    for (Plugin *p = e->plugins; p; p = p->next) {
        if (p->hasjudge && (p->state==PLUGIN_ON || p->state==PLUGIN_FETCHING)) {
            r = sharemoreadd(a, r, "judge", p->name);
        }
    }
    if (tooloffered(&s->te, TOOL_SHELL)) {
        for (Str rest = cfgget(c, "sandbox", "", "services", 0); rest.len;) {
            Str w = cfgnextword(&rest);
            r = w.len ? sharemoreadd(a, r, "service", w) : r;
        }
    }
    return r;
}

// share {sid, ask}: nothing changes, but the reply says what sharing the
// session means, for the user to decide: whether a phone could steer it,
// or why not, whether it could do all that the user can (any) and why no
// sandbox holds that (unboxed), the network of its commands, if it has
// any, what its agent
// has beyond the sandbox with no ask (more), and how many other sessions
// it may message that have no limits (free).
static void shareask(Engine *e, Arena scratch, i64 id, Str sid)
{
    b32      brief = 0;
    Str      err   = sharelone(e, scratch, sid);
    Session *s     = err.len ? 0 : borrow(e, scratch, sid, &brief);
    if (!s) {
        reply(e, scratch, id, 0, err.len ? err : Str("this session can't be opened"), sid);
        return;
    }
    upfresh(s, scratch);
    Slice<ShareMore> more = {};
    {
        Arena tmp = carve(&scratch, 1<<24);  // the approvals read, up to 4 MiB
        more = sharemore(s, &scratch, tmp);
    }
    i64   free = sharefrees(e, scratch, sid);
    Str   why  = phonesteer(s);
    Str   box  = phonefree(s);
    Buf   b(&scratch, 1<<14);
    EvOut w = evbegin(&b, sid, 0, os_time(e->os), EV_REPLY);
    putintkey(&w.json, "id", id);
    putintkey(&w.json, "ok", 1);
    putintkey(&w.json, "steer", !why.len);
    if (why.len) {
        putstrkey(&w.json, "why", why);
    }
    if (phonesany(e)) {
        putintkey(&w.json, "any", 1);
        if (box.len) {
            putstrkey(&w.json, "unboxed", box);
        }
    }
    if (tooloffered(&s->te, TOOL_SHELL)) {
        putstrkey(&w.json, "network", sbnetnames[shellnet(e, s, &s->te.shell)]);
    }
    putkey(&w.json, "more");
    putarray(&w.json);
    for (iz i = 0; i < more.len; i++) {
        putobject(&w.json);
        putstrkey(&w.json, "kind", more[i].kind);
        putstrkey(&w.json, "name", more[i].name);
        putend(&w.json);
    }
    putend(&w.json);
    putintkey(&w.json, "free", free);
    emit(e, evend(&w));
    if (brief) {
        forget(e, s);
    }
}

static b32  phonescmd(Engine *, i64 id);  // phoneserve.cpp
static void phonesopen(Session *, Arena, i64 id);

// share {sid, on}: a session shared with phones, or with on 0 no longer,
// open here or not. With ask, neither, but what it would mean (shareask).
// With seen, a phone (phone) says that it has it open now, which
// phonegate noted, and with state its server asks for the rest of what a
// frontend learns as it opens a session.
static void cmdshare(Engine *e, Arena scratch, i64 id, Json *j)
{
    Str sid = jsonstr(jsonget(j, "sid"));
    Str err = {};
    if (!validsid(sid)) {
        err = "invalid session id";
        sid = {};
    } else if (jsonflag(jsonget(j, "seen"), 0)) {
        Session *s = findsession(e, sid);
        err = phoneof(j).len ? Str{} : Str("seen is a mobile device's to say");
        if (!err.len && s && phonescmd(e, id) && jsonflag(jsonget(j, "state"), 0)) {
            phonesopen(s, scratch, id);
            return;
        }
    } else if (jsonflag(jsonget(j, "ask"), 0)) {
        shareask(e, scratch, id, sid);
        return;
    } else if (jsonflag(jsonget(j, "on"), 1)) {
        err = sharebegin(e, scratch, sid);
    } else {
        err = shareend(e, scratch, sid);
    }
    reply(e, scratch, id, !err.len, err, sid);
}
