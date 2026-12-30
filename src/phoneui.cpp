// Phones in the window: the dialog that pairs one and shares a session
// with it, what is shared, shown as such, and the phones' Settings page
//
// The main host's engine serves the phones (phoneserve.cpp), so what
// shows here is its answer to the phones command, asked for as it says
// hello and at each phones record, and only its sessions can be shared
// from here. When a session's sharing ends (GuiSession.shared) comes with
// the list, and with every share record after it.
//
// The dialog (phonedialog) asks for what is missing, a step at a time:
// the address at which phones reach this computer ([mobile] url or listen),
// a phone, unless none has to be paired ([mobile] pairing),
// and then the user's word to share the session, once it said what a
// phone may do there, and what the agent has beyond its sandbox (share
// {ask}). Beside a new phone's code it says the same, so the session is
// shared as that phone is paired: never before there is one, as what its
// agent asks would then wait for nobody.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    PHONES_MEM = (iz)1<<20,  // each of the reservations (phonesmem)
};

enum : i32 {
    PHONES_LIST_MEM,  // the answer to phones
    PHONES_ASK_MEM,   // the dialog's, from its opening on
    PHONES_CODE_MEM,  // its latest code
    PHONES_OPEN_MEM,  // the address without pairing, and its code
    PHONES_MORE = 12, // of what an agent has beyond its sandbox, named
};

// One of the arenas, emptied, as what it held is replaced as a whole.
static Arena *phonesmem(Gui *g, i32 which)
{
    GuiPhones *p = &g->phones;
    if (!p->base[which]) {
        p->mem[which]  = newarena(os_reserve(g->os, PHONES_MEM));
        p->base[which] = p->mem[which].beg;
    }
    p->mem[which].beg = p->base[which];
    return &p->mem[which];
}

// Commands

static i64 guishareask(Gui *, GuiSession *);

// Ask what there is of phones, again after an answer on its way.
static void guiphones(Gui *g)
{
    GuiPhones *p = &g->phones;
    if (g->quitting || !engineup(g) || !hostcap(g->main, "phones")) {
        return;
    } else if (p->id) {
        p->stale = 1;
        return;
    }
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 64);
    EvOut w = cmdopen(g, &b, CMD_PHONES, 0);
    p->id    = g->nextid;
    p->stale = 0;
    cmdsend(g, &w, a);
}

// Share a session, or end that. Returns the command's id.
static i64 guishare(Gui *g, GuiSession *s, b32 on)
{
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 128);
    EvOut w = cmdopen(g, &b, CMD_SHARE, s);
    putintkey(&w.json, "on", on);
    cmdsend(g, &w, a);
    return g->nextid;
}

// Ask what sharing a session means (phonesmeans).
static i64 guishareask(Gui *g, GuiSession *s)
{
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 128);
    EvOut w = cmdopen(g, &b, CMD_SHARE, s);
    putintkey(&w.json, "ask", 1);
    cmdsend(g, &w, a);
    return g->nextid;
}

// The main host is there again: phones may have come and gone since, and
// the answer to what was asked may have gone with the link.
static void phonesagain(Gui *g)
{
    GuiPhones *p = &g->phones;
    p->id = p->urlid = p->pairid = p->shareid = p->askid = 0;
    if (p->up && p->s && !p->asked) {
        p->askid = guishareask(g, p->s);
    }
    guiphones(g);
}

// Ask for a new code, or take back the one there is.
static i64 guiphonepair(Gui *g, b32 on)
{
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 64);
    EvOut w = cmdopen(g, &b, CMD_PHONEPAIR, 0);
    putintkey(&w.json, "on", on);
    cmdsend(g, &w, a);
    return g->nextid;
}

// Name a phone, by its id, or without a name unpair it.
static void guiphonechange(Gui *g, Str id, Str name)
{
    Arena a = newarena(g->cmdr);
    Buf   b(&a, 128 + 2*name.len);
    EvOut w = cmdopen(g, &b, name.len ? CMD_PHONERENAME : CMD_PHONEREVOKE, 0);
    putstrkey(&w.json, "which", id);
    if (name.len) {
        putstrkey(&w.json, "name", name);
    }
    cmdsend(g, &w, a);
}

// What is shared

// When a session's sharing with phones ends unless one opens it before
// then (epoch ms), by the session it works for, if it does, or 0.
static i64 sharedto(Gui *g, GuiSession *s)
{
    GuiSession *r = sessroot(g, s);
    return r->gone ? 0 : r->shared;
}

// How many sessions this process shares, each with its subagents: those
// that another has open are that one's to share, until it lets go, though
// one open here meanwhile stays read-only.
static i32 sharedcount(Gui *g)
{
    i32 n = 0;
    for (GuiSession *s = g->sessions; s; s = s->next) {
        b32 ours = s->readonly ? s->released && !s->locked : s->view || !s->locked;
        n += s->shared && !sessparent(s).len && s->host==g->main && !s->gone && ours;
    }
    return n;
}

// A root is about to be closed for good: it is shared no more, or its
// background jobs would run on, and keep it from going.
static void shareover(Gui *g, GuiSession *s)
{
    if (s->shared && !s->readonly && (s->view || !s->locked)) {
        guishare(g, s, 0);
    }
}

// Of those, the ones that quitting would take from the phones: this
// process's engine's, while it is not a host.
static i32 sharing(Gui *g)
{
    return g->enginegone || g->host ? 0 : sharedcount(g);
}

// Why a session can't be shared here, or its sharing ended, or empty.
static Str sharewhy(Gui *g, GuiSession *s)
{
    if (s->host->kind == GH_REMOTE) {
        return "Mobile devices get sessions of this computer only, and none in a container";
    } else if (s->host!=g->main && !sessparent(s).len) {
        return "Another Prospero runs it in the background";
    }
    Str why = sesswhy(g, s, "share", 0, 1);
    return why.len     ? why :
           s->archived ? Str("Take it out of the archive first") : Str{};
}

// A time as a clock shows it, without seconds: "14:05", with its date
// unless it is today's.
static Str phonetime(Gui *g, Arena *a, i64 ms)
{
    i64 now = os_time(g->os);
    Buf b(a, 48);
    printclock(&b, ms, os_utcoffset(g->os, ms), now, os_utcoffset(g->os, now));
    Str r = finish(&b);
    return r.len>3 ? cuttail(r, 3) : r;
}

// How the phones' server is, as Settings and the dialog say it, and the
// color of that: amber for what the user has to see to.
static Str phonestate(Gui *g, Arena *a, u32 *color)
{
    GuiPhones *p = &g->phones;
    *color = g->pal->dim;
    if (!hostcap(g->main, "phones")) {
        return "The engine is too old for mobile devices";
    } else if (!p->got) {
        return "Asking the engine...";
    } else if (p->fail.len) {
        *color = g->pal->amber;
        return p->fail;
    } else if (!p->page) {
        return "This Prospero was built without the page that mobile devices open";
    } else if (p->why.len) {
        *color = g->pal->amber;
        return concat(a, p->listens ? Str("Take care: ")
                                    : Str("No mobile device can connect: "), p->why);
    } else if (!p->url.len) {
        return "No mobile device can connect yet: pairing one asks for this computer's address";
    }
    *color = p->listens ? g->pal->ok : g->pal->dim;
    Str at = concat(a, p->listens ? Str("Mobile devices connect at ")
                                  : Str("Starting, for mobile devices at "),
                    p->url);
    if (p->open) {
        at = concat(a, concat(a, at, ". Pairing is off: anyone who can reach "), p->lan);
        at = concat(a, at, " can read and steer the sessions you share");
    }
    return at;
}

// The names of the phones, those connected or all of them: "Pixel 8 and
// iPad", or how many, if they are more than three.
static Str phonenames(GuiPhones *p, Arena *a, b32 connected)
{
    i32 n = 0;
    for (iz i = 0; i < p->list.len; i++) {
        n += !connected || p->list[i].on;
    }
    Buf b(a, 256);
    if (n > 3) {
        print(&b, (i64)n);
        print(&b, " mobile devices");
        return finish(&b);
    }
    i32 k = 0;
    for (iz i = 0; i < p->list.len; i++) {
        if (!connected || p->list[i].on) {
            print(&b, !k ? Str("") : k+1==n ? Str(" and ") : Str(", "));
            print(&b, p->list[i].name);
            k++;
        }
    }
    return finish(&b);
}

static void phonedialog(Gui *, GuiSession *);

// The session menu's item: share it, or end that.
static void shareitem(Gui *g, Arena a, GuiSession *s)
{
    if (sharedto(g, s)) {
        if (menutip(g, &a, "Stop sharing with mobile", sesswhy(g, s, "share", 0, 1),
                    s->view || s->locked
                        ? Str("No mobile device shows it then. What its agent asks waits "
                              "as long as in any other session")
                        : Str("No mobile device shows it then. As it isn't open here, it "
                              "closes, and its background jobs stop"))) {
            guishare(g, s, 0);
        }
    } else if (!g->phones.got || g->phones.page) {
        if (menutip(g, &a, "Share with mobile...", sharewhy(g, s),
                    "Read it on a mobile device, prompt it, and answer what its "
                    "agent asks, while Prospero runs here")) {
            phonedialog(g, s);
        }
    }
}

// The session bar's icon while phones have the session, or the one it
// works for: what they may do, and a menu to end it. Another host has
// phones of its own, which nothing is known of here.
static void drawshared(Gui *g, Arena a, GuiSession *s, View *v)
{
    GuiPhones  *p     = &g->phones;
    GuiSession *r     = sessroot(g, s);
    Str         why   = v->share.on ? v->share.why : Str{};
    b32         ours  = r->host == g->main;
    b32         lost  = ours && p->got && (!p->listens || p->why.len);
    b32         click = togglebutton(g, ICON_PHONE "##shared", 1, why.len || lost);
    axname(g, "Shared with mobile devices");
    itemnamed(g, "shared");
    Buf b(&a, 512);
    print(&b, "Shared with mobile devices");
    if (why.len) {
        print(&b, ". One can only read it, stop it, and deny what its agent asks: ");
        print(&b, why);
    } else if (v->share.on && v->share.any) {
        print(&b, ". One can read it, prompt it, stop it, and allow whatever its agent asks "
                  "([mobile] steer = any)");
    } else {
        print(&b, ". One can read it, prompt it, stop it, and answer what its agent asks, "
                  "as far as its sandbox reaches");
    }
    if (lost) {
        u32 color = 0;
        print(&b, "\n\n");
        print(&b, phonestate(g, &a, &color));
    } else if (!ours) {
        b32 far = r->host->kind == GH_REMOTE;
        print(&b, far ? Str("\n\nIt is shared on ") : Str("\n\nAnother Prospero, in the background "
                                                          "here, shares it"));
        print(&b, far ? hostlabel(g, &a, r->host) : Str(""));
        print(&b, far ? Str(", with the devices that are paired there") : Str(""));
    } else {
        Str on = phonenames(p, &a, 1);
        on = on.len && p->guests.len ? concat(&a, concat(&a, on, ", "), p->guests) :
             on.len                  ? on : p->guests;
        print(&b, on.len ? Str("\n\nConnected now: ") : Str("\n\nNo device is connected now"));
        print(&b, on);
    }
    print(&b, "\n\nIt ends ");
    print(&b, phonetime(g, &a, r->shared));
    print(&b, ", unless a mobile device has it open before then");
    itemtip("%s", cstr0(&a, finish(&b)));
    if (click) {
        ImGui::OpenPopup("##sharedmenu");
    }
    if (ImGui::BeginPopup("##sharedmenu")) {
        shareitem(g, a, r);
        if (ours) {
            if (menutip(g, &a, "Pair another mobile device...", {}, "Another one then has the "
                        "sessions that are shared")) {
                phonedialog(g, 0);
            }
            settingsitem(g, a, "Mobile...", "mobile", {});
        }
        ImGui::EndPopup();
    }
}

// Answers

// What an agent has beyond its sandbox with no ask, in words, the first
// few of it: share {ask}'s more.
static Str phonemore(Gui *g, Arena *a, Arena scratch, Json *list)
{
    struct { Str kind; Str words; Str after; } static const kinds[] = {
        {"write",   "writing in ", {}},
        {"web",     "the site ", {}},
        {"mcp",     "the MCP server ", {}},
        {"image",   "containers of ", {}},
        {"command", "your command ", {}},
        {"plugin",  "the plugin ", {}},
        {"judge",   "what the plugin ", " allows"},
        {"service", "the service ", {}},
    };
    i64 n = 0;
    Buf b(a, 1024);
    for (Json *k = list->child; k; k = k->next) {
        if (n++ >= PHONES_MORE) {
            continue;
        }
        Arena t    = scratch;
        Str   kind = jsonstr(jsonget(k, "kind"));
        Str   name = shorten(&t, homeshow(&t, g->main, jsonstr(jsonget(k, "name"))), 60);
        print(&b, n>1 ? Str(", ") : Str(""));
        if (kind=="web" && (name=="search" || name=="*")) {
            print(&b, name=="*" ? Str("every site") : Str("web search"));
            continue;
        }
        Str after = {};
        for (iz i = 0; i < countof(kinds); i++) {
            if (kinds[i].kind == kind) {
                print(&b, kinds[i].words);
                after = kinds[i].after;
            }
        }
        print(&b, name);
        print(&b, after);
    }
    if (n > PHONES_MORE) {
        print(&b, ", and ");
        print(&b, n - PHONES_MORE);
        print(&b, " more");
    }
    return finish(&b);
}

static void onphones(Gui *g, Json *j, b32 ok, Str err)
{
    GuiPhones *p = &g->phones;
    Arena     *m = phonesmem(g, PHONES_LIST_MEM);
    p->got     = 1;
    p->fail    = ok ? Str{} : clone(m, err.len ? err : Str("The engine can't say"));
    p->url     = clone(m, jsonstr(jsonget(j, "url")));
    p->port    = jsonint(jsonget(j, "port"), 0);
    p->listens = jsonint(jsonget(j, "listens"), 0) != 0;
    p->page    = jsonint(jsonget(j, "page"), 0) != 0;
    p->open    = jsonint(jsonget(j, "open"), 0) != 0;
    p->lan     = clone(m, jsonstr(jsonget(j, "lan")));
    p->guests  = {};
    for (Json *k = jsonget(j, "guests")->child; k; k = k->next) {
        p->guests = concat(m, p->guests.len ? concat(m, p->guests, ", ") : Str{}, jsonstr(k));
    }
    p->why     = clone(m, jsonstr(jsonget(j, "why")));
    p->pairing = jsonint(jsonget(j, "pairing"), 0);
    p->list    = {};
    for (Json *k = jsonget(j, "phones")->child; k; k = k->next) {
        GuiPhone r = {};
        r.id     = clone(m, jsonstr(jsonget(k, "id")));
        r.name   = clone(m, jsonstr(jsonget(k, "name")));
        r.paired = jsonint(jsonget(k, "paired"), 0);
        r.seen   = jsonint(jsonget(k, "seen"), 0);
        r.taken  = jsonint(jsonget(k, "taken"), 0);
        r.on     = jsonint(jsonget(k, "on"), 0) != 0;
        p->list  = push(m, p->list, r);
    }
}

// Whether the dialog's code is good no more: its time is over, or by an
// answer that was asked for since, it was taken back, or another made.
static b32 phonecodeover(Gui *g)
{
    GuiPhones *p = &g->phones;
    return os_time(g->os)>=p->until || (p->answered>p->codeid && p->pairing!=p->until);
}

// The dialog shows no code any more: none is to pair a phone unseen.
static void phonecodedrop(Gui *g)
{
    GuiPhones *p = &g->phones;
    if (p->pairid || (p->code.len && !p->came.len && !phonecodeover(g))) {
        guiphonepair(g, 0);
    }
    p->pairid = 0;
    p->code   = {};
    p->qr     = {};
}

// A reply to one of the commands above. Returns whether it is dealt
// with: else a failure is said as any command's.
static b32 onphonecmd(Gui *g, Arena scratch, i64 id, Request q, Json *j, b32 ok, Str err)
{
    GuiPhones *p = &g->phones;
    scheddirty(&g->sched);
    if (q.cmd == CMD_PHONES) {
        if (p->id == id) {
            p->id       = 0;
            p->answered = id;
            onphones(g, j, ok, err);
            if (p->stale) {
                guiphones(g);
            }
        }
        return 1;
    } else if (q.cmd == CMD_PHONEPAIR) {
        if (p->pairid != id) {
            return 1;  // taken back since
        }
        p->pairid = 0;
        p->codeid = g->nextid;
        p->err    = {};
        Arena *m  = phonesmem(g, PHONES_CODE_MEM);
        if (!ok) {
            p->err = clone(m, err);
            return 1;
        }
        p->code  = clone(m, jsonstr(jsonget(j, "url")));
        p->until = jsonint(jsonget(j, "until"), 0);
        p->qr    = qrencode(m, p->code);
        if (g->drive) {
            guilog(g, concat(&scratch, "phone: ", p->code));  // for the checklist's phone
        }
        return 1;
    } else if (q.cmd==CMD_SHARE && id==p->askid) {
        Arena *m = &p->mem[PHONES_ASK_MEM];
        p->askid   = 0;
        p->asked   = ok;
        p->askerr  = ok ? Str{} : clone(m, err);
        p->steer   = jsonint(jsonget(j, "steer"), 0) != 0;
        p->nowhy   = clone(m, jsonstr(jsonget(j, "why")));
        p->any     = jsonint(jsonget(j, "any"), 0) != 0;
        p->unboxed = clone(m, jsonstr(jsonget(j, "unboxed")));
        p->network = clone(m, jsonstr(jsonget(j, "network")));
        p->more    = phonemore(g, m, scratch, jsonget(j, "more"));
        p->free    = jsonint(jsonget(j, "free"), 0);
        return 1;
    } else if (q.cmd==CMD_SHARE && id==p->shareid) {
        p->shareid = 0;
        p->shared  = ok;
        p->err     = ok ? Str{} : clone(&p->mem[PHONES_ASK_MEM], err);
        return 1;
    }
    return ok;
}

// A phones record: one was paired, or something else changed.
static void phonesrecord(Gui *g, Json *j)
{
    GuiPhones *p    = &g->phones;
    Str        name = jsonstr(jsonget(j, "paired"));
    if (name.len && p->up && p->code.len && !phonecodeover(g)) {
        p->came = clone(&p->mem[PHONES_ASK_MEM], name);
        p->err  = {};
        if (p->s && !p->s->gone) {
            p->shareid = guishare(g, p->s, 1);
        }
        phonecodedrop(g);
    }
    guiphones(g);
}

// The reply to setting [mobile] url from the dialog.
static void phonesaved(Gui *g, i64 id, b32 ok, Str err)
{
    GuiPhones *p = &g->phones;
    if (id && id==p->urlid) {
        p->urlid = 0;
        p->err   = ok ? Str{} : clone(&p->mem[PHONES_ASK_MEM], err);
        guiphones(g);
    }
}

// The dialog

// Open it, to share a session, or without one to pair a phone.
static void phonedialog(Gui *g, GuiSession *s)
{
    GuiPhones *p = &g->phones;
    phonesmem(g, PHONES_ASK_MEM);
    p->s        = s;
    p->want     = 1;
    p->another  = !s;
    p->came     = p->err = p->askerr = p->nowhy = p->network = p->more = {};
    p->unboxed  = {};
    p->asked    = p->shared = p->bad = 0;
    p->urlid    = p->shareid = p->copyat = 0;
    p->askid    = s ? guishareask(g, s) : 0;
    p->field[0] = 0;
    p->openat   = {};
    guiphones(g);
    scheddirty(&g->sched);
}

// Text over as many lines as it takes, in a color, or 0 for the text's.
static void phonetext(Str s, u32 color)
{
    if (color) {
        ImGui::PushStyleColor(ImGuiCol_Text, color);
    }
    ImGui::PushTextWrapPos(0);
    text(s);
    ImGui::PopTextWrapPos();
    if (color) {
        ImGui::PopStyleColor();
    }
}

// What sharing the session means, for the user to decide: what a phone
// may do there, what its agent has beyond its sandbox, and until when.
static void phonesmeans(Gui *g, Arena a)
{
    GuiPhones  *p = &g->phones;
    GuiSession *s = p->s;
    Buf         b(&a, 512);
    print(&b, "\xe2\x80\x9c");  // quotation marks
    print(&b, shorten(&a, sesstitle(s), 80));
    print(&b, "\xe2\x80\x9d");
    ImGui::PushFont(stylefont(&g->fonts, STYLE_BOLD), 0);
    phonetext(finish(&b), 0);
    ImGui::PopFont();
    if (!p->asked) {
        b32 failed = p->askerr.len > 0;
        phonetext(failed ? p->askerr : Str("Looking at what a mobile device may do there..."),
                  failed ? g->pal->bad : g->pal->dim);
        if (failed && ImGui::Button("Try again###phoneask", v2(120*g->scale, 0))) {
            p->askerr = {};
            p->askid  = guishareask(g, s);
        }
        return;
    }
    ImGui::Spacing();

    Buf t(&a, 512);
    if (!p->steer) {
        print(&t, "On a mobile device you can only read it, with its subagents, stop it, "
                  "deny what its agent asks, and end the sharing: ");
        print(&t, p->nowhy);
        print(&t, ". The setting [mobile] steer = any lifts that.");
    } else if (p->any) {
        print(&t, "On a mobile device you can read it, with its subagents, prompt it, stop it, "
                  "and allow whatever its agent asks, as you can here.");
    } else {
        Str net = p->network=="full"      ? Str("have the whole network") :
                  p->network=="external"  ? Str("have the internet and your local network") :
                  p->network=="localhost" ? Str("reach servers on this computer alone") :
                                            Str("have no network");
        print(&t, "On a mobile device you can read it, with its subagents, prompt it, stop "
                  "it, and answer what its agent asks, as far as ");
        print(&t, p->network.len
                  ? Str("its commands go without asking: they read most of your files, write in "
                        "its folder, and ")
                  : Str("it goes without asking"));
        print(&t, p->network.len ? net : Str(""));
        print(&t, ". What goes further waits for you here.");
    }
    phonetext(finish(&t), 0);
    itemnamed(g, "phone may");

    if (p->any) {
        Buf m(&a, 512);
        print(&m, p->open ? Str("So with pairing off, anyone who reaches this computer's address can ")
                          : Str("So whoever has the device can "));
        print(&m, "do anything on this computer that you can. ");
        if (p->unboxed.len) {
            print(&m, "No sandbox holds this session: ");
            print(&m, p->unboxed);
            print(&m, ". ");
        }
        print(&m, "To change that, set [mobile] steer to sandboxed.");
        ImGui::Spacing();
        phonetext(finish(&m), g->pal->amber);
        itemnamed(g, "phone any");
    }

    if (p->steer && !p->any && p->more.len) {
        ImGui::Spacing();
        phonetext(concat(&a, concat(&a, "Beyond that, its agent has with no ask: ", p->more), "."),
                  0);
        itemnamed(g, "phone more");
    }
    if (p->steer) {
        Buf m(&a, 256);
        print(&m, "Its agent can also message your other sessions, which then act as far as "
                  "they may themselves.");
        if (p->free) {
            print(&m, p->free==1 ? Str(" One") : Str(" "));
            if (p->free > 1) {
                print(&m, p->free);
            }
            print(&m, p->free==1 ? Str(" of them is in Bypass mode, or runs commands outside "
                                       "the sandbox.")
                                 : Str(" of them are in Bypass mode, or run commands outside "
                                       "the sandbox."));
        }
        ImGui::Spacing();
        phonetext(finish(&m), 0);
        itemnamed(g, "phone messages");
    }
    ImGui::Spacing();
    phonetext("It ends when you say so, here or on the device, or once no mobile device has had "
              "it open for a day. Until then this computer doesn't go to sleep by itself, and "
              "what the agent asks waits longer for you ([mobile] ask_timeout).", g->pal->dim);
}

// A code as the camera wants it, dark on light whatever the theme, with
// the light edge that is part of it, about w wide: its modules are whole
// pixels.
static void drawqr(Gui *g, QrCode *q, f32 w)
{
    i32    n = q->size + 2*QR_QUIET;
    f32    m = (f32)(i32)(w/(f32)n);
    m = m<2 ? 2 : m;
    ImVec2      c  = ImGui::GetCursorScreenPos();
    ImVec2      p  = v2((f32)(i32)c.x, (f32)(i32)c.y);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, v2(p.x + m*(f32)n, p.y + m*(f32)n), IM_COL32_WHITE);
    for (i32 y = 0; y < q->size; y++) {
        u8 *row = q->dark + (iz)y*q->size;
        for (i32 x = 0; x < q->size;) {
            i32 beg = x;
            for (; x<q->size && row[x]; x++) {}
            if (x > beg) {
                dl->AddRectFilled(v2(p.x + m*(f32)(QR_QUIET+beg), p.y + m*(f32)(QR_QUIET+y)),
                                  v2(p.x + m*(f32)(QR_QUIET+x), p.y + m*(f32)(QR_QUIET+y+1)),
                                  IM_COL32_BLACK);
            }
            for (; x<q->size && !row[x]; x++) {}
        }
    }
    ImGui::Dummy(v2(m*(f32)n, m*(f32)n));
    itemnamed(g, "phone code");
}

static b32 phonecancel(Gui *g, char const *label)
{
    f32 sc = g->scale;
    b32 r  = ImGui::Button(label, v2(120*sc, 0));
    itemnamed(g, "phone cancel");
    return r || modalkey(ImGuiKey_Escape);
}

// Its first step: the address, which only the user knows. Each returns
// whether the dialog is done.
static b32 phonestepurl(Gui *g, Arena a, b32 enter, b32 fresh)
{
    GuiPhones *p  = &g->phones;
    f32        sc = g->scale;
    phonetext("Your mobile device opens a page that Prospero serves. How should it get there?", 0);
    ImGui::Spacing();
    ImGui::PushFont(stylefont(&g->fonts, STYLE_BOLD), 0);
    phonetext("On your own network", 0);
    ImGui::PopFont();
    phonetext("Works while the device is on the same network as this computer. It uses plain "
              "HTTP, so anyone who can watch the network's traffic can read what you share and "
              "act as your device. Use it only on networks you trust.", 0);
    b32 busy = p->urlid || p->id;
    ImGui::BeginDisabled(busy);
    b32 lan = ImGui::Button("Use my network");
    ImGui::EndDisabled();
    itemnamed(g, "phone lan");
    itemtip("Sets [mobile] listen to *: Prospero then listens at every address of this computer. "
            "The system's firewall may ask you to allow it");
    if (lan) {
        guiconfigset(g, "mobile", {}, "listen", "*");
        p->urlid = g->nextid;
        p->err   = {};
    }
    ImGui::Spacing();
    ImGui::PushFont(stylefont(&g->fonts, STYLE_BOLD), 0);
    phonetext("From anywhere, encrypted", 0);
    ImGui::PopFont();
    phonetext("Install Tailscale on this computer and on the device, then run this command here. "
              "It prints an address:", 0);
    Buf c(&a, 64);
    print(&c, "tailscale serve --bg ");
    print(&c, p->port);
    Str cmd    = finish(&c);
    b32 copied = p->copyat && g->sched.now<p->copyat+COPIED_US;
    if (copied) {
        schedat(&g->sched, p->copyat + COPIED_US + 1000, DUE_APP);
    }
    ImGui::Indent();
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(g->fonts.mono, 0);
    text(cmd);
    ImGui::PopFont();
    ImGui::SameLine();
    if (iconbutton(copied ? ICON_CHECK "###phonecmd" : ICON_COPY "###phonecmd")) {
        ImGui::SetClipboardText(cstr0(&a, cmd));
        p->copyat = g->sched.now;
    }
    itemnamed(g, "phone command");
    itemtip("Copy the command");
    ImGui::Unindent();
    phonetext("Enter that address, or the one of an HTTPS proxy of your own:", 0);
    ImGui::SetNextItemWidth(-1);
    if (fresh) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::InputTextWithHint("##phoneurl", "https://NAME.TAILNET.ts.net", p->field, FIELD_MAX);
    axname(g, "Address");
    itemnamed(g, "phone url");
    fieldmenu(g, a, p->field);
    Str v    = trim({(u8 *)p->field, (iz)__builtin_strlen(p->field)});
    b32 good = phoneurl(v).ok && v.len<=PHONE_URLMAX;
    p->bad   = !good && (p->bad || enter);
    if (enter && !good) {
        ImGui::SetKeyboardFocusHere(-1);  // Enter took it from the field
    }
    phonetext("It starts with https:// and has nothing after the name, or the port if there is "
              "one. Settings keep it as [mobile] url.", p->bad ? g->pal->amber : g->pal->dim);
    if (p->err.len) {
        phonetext(concat(&a, "Not saved: ", p->err), g->pal->bad);
    }
    ImGui::Spacing();
    b32 can = good && !p->urlid && !p->id;  // not while it is being kept
    ImGui::BeginDisabled(!can);
    b32 go = ImGui::Button("Next", v2(120*sc, 0)) || (enter && can);
    ImGui::EndDisabled();
    itemnamed(g, "phone next");
    if (go) {
        guiconfigset(g, "mobile", {}, "url", v);
        p->urlid = g->nextid;
        p->err   = {};
    }
    ImGui::SameLine();
    return phonecancel(g, "Cancel");
}

// Its second: a code for a new phone.
static b32 phonesteppair(Gui *g, Arena a, b32 enter)
{
    GuiPhones *p  = &g->phones;
    f32        sc = g->scale;
    if (p->s) {
        phonesmeans(g, a);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
    }
    b32 known = !p->s || p->asked;
    b32 over  = p->code.len && phonecodeover(g);
    b32 again = 0;
    if (known && !p->code.len && !p->pairid && !p->err.len) {
        p->pairid = guiphonepair(g, 1);
    }
    if (p->code.len && !over) {
        i64 left = p->until - os_time(g->os);
        schedat(&g->sched, g->sched.now + left%1000*1000 + 1000, DUE_CLOCK);
        drawqr(g, &p->qr, 240*sc);
        ImGui::SameLine(0, 2*ImGui::GetStyle().ItemSpacing.x);
        ImGui::BeginGroup();
        phonetext(p->s ? Str("Scan this with the device's camera and open the page it finds. That "
                             "asks for a name for the device, pairs it, and this session is "
                             "shared.")
                       : Str("Scan this with the device's camera and open the page it finds. That "
                             "asks for a name for the device, and pairs it."), 0);
        ImGui::Spacing();
        Buf b(&a, 128);
        print(&b, "It is good for one mobile device, for ");
        print(&b, left/60000);
        putbyte(&b, ':');
        print2(&b, left/1000%60);
        print(&b, " more.");
        phonetext(finish(&b), g->pal->dim);
        itemnamed(g, "phone left");
        ImGui::Spacing();
        b32 copied = p->copyat && g->sched.now<p->copyat+COPIED_US;
        if (ImGui::Button(copied ? "Copied###phonecopy" : "Copy the address###phonecopy")) {
            ImGui::SetClipboardText(cstr0(&a, p->code));
            p->copyat = g->sched.now;
        }
        itemnamed(g, "phone copy");
        itemtip("The address that the code holds, for a mobile device that can't scan it. "
                "Whoever opens it first is paired: send it only where nobody else reads it");
        ImGui::EndGroup();
    } else if (over) {
        phonetext("The code's time is over.", 0);
        again = ImGui::Button("New code", v2(120*sc, 0)) || enter;
        itemnamed(g, "phone again");
    } else if (known && p->err.len) {
        phonetext(p->err, g->pal->bad);
        again = ImGui::Button("Try again", v2(120*sc, 0)) || enter;
        itemnamed(g, "phone again");
    } else if (known) {
        phonetext("Making a code...", g->pal->dim);
    }
    if (again) {
        phonecodedrop(g);
        p->err    = {};
        p->copyat = 0;
        p->pairid = guiphonepair(g, 1);
    }
    ImGui::Spacing();
    if (p->s && (p->list.len || p->open)) {
        b32 back = ImGui::Button("Back", v2(120*sc, 0));
        itemnamed(g, "phone back");
        if (back) {
            phonecodedrop(g);
            p->another = 0;
            p->err     = {};
        }
        ImGui::SameLine();
    }
    return phonecancel(g, "Cancel");
}

// Its third: the user's word.
static b32 phonestepshare(Gui *g, Arena a, b32 enter)
{
    GuiPhones *p     = &g->phones;
    f32        sc    = g->scale;
    u32        color = 0;
    Str        why   = sharewhy(g, p->s);
    phonesmeans(g, a);
    ImGui::Spacing();
    if (p->why.len || !p->listens) {
        phonetext(phonestate(g, &a, &color), g->pal->amber);
    } else if (p->open) {
        if (p->openat != p->lan) {
            Arena *m  = phonesmem(g, PHONES_OPEN_MEM);
            p->openat = clone(m, p->lan);
            p->openqr = qrencode(m, p->openat);
        }
        phonetext("Pairing is off, so anyone who can reach this computer on your network can do "
                  "that. Scan this with your device's camera, or open the address:",
                  g->pal->amber);
        ImGui::Spacing();
        drawqr(g, &p->openqr, 160*sc);
        phonetext(p->lan, 0);
    } else {
        phonetext(concat(&a, concat(&a, "With ", phonenames(p, &a, 0)),
                         p->list.len==1 ? Str(", the device paired here.")
                                        : Str(", all that are paired here.")), 0);
    }
    itemnamed(g, "phone with");
    if (why.len || p->err.len) {
        phonetext(why.len ? why : p->err, g->pal->bad);
    }
    b32 can = p->asked && p->listens && !why.len && !p->shareid;
    ImGui::Spacing();
    ImGui::BeginDisabled(!can);
    b32 go = ImGui::Button("Share", v2(120*sc, 0)) || (can && enter);
    ImGui::EndDisabled();
    itemnamed(g, "phone share");
    if (go) {
        p->shareid = guishare(g, p->s, 1);
        p->err     = {};
    }
    ImGui::SameLine();
    if (ImGui::Button(p->list.len ? "Pair another mobile device###another"
                                  : "Pair a mobile device###another")) {
        p->another = 1;
        p->err     = {};
    }
    itemnamed(g, "phone another");
    ImGui::SameLine();
    return phonecancel(g, "Cancel") || p->shared;
}

// Its last, after a phone was paired.
static b32 phonestepdone(Gui *g, Arena a, b32 enter)
{
    GuiPhones *p  = &g->phones;
    f32        sc = g->scale;
    Buf b(&a, 256);
    print(&b, p->came);
    print(&b, " is paired.");
    if (p->shared) {
        print(&b, " It shows \xe2\x80\x9c");
        print(&b, shorten(&a, sesstitle(p->s), 60));
        print(&b, "\xe2\x80\x9d now.");
    } else if (!p->s) {
        print(&b, " It shows the sessions that you share: right-click one, then \xe2\x80\x9cShare "
                  "with mobile\xe2\x80\x9d.");
    }
    phonetext(finish(&b), 0);
    itemnamed(g, "phone came");
    if (p->err.len) {
        phonetext(concat(&a, "Not shared: ", p->err), g->pal->bad);
    }
    ImGui::Spacing();
    b32 r = ImGui::Button("Done", v2(120*sc, 0));
    itemnamed(g, "phone done");
    return r || enter || modalkey(ImGuiKey_Escape);
}

// What is missing to share the dialog's session, or for a new phone.
static i32 phonestep(GuiPhones *p)
{
    return p->came.len                                           ? PHONESTEP_DONE :
           (p->s && p->s->gone) || !p->got || p->fail.len || !p->page ? PHONESTEP_WAIT :
           !p->url.len                                           ? PHONESTEP_URL :
           p->another || (!p->list.len && !p->open)              ? PHONESTEP_PAIR :
                                                                   PHONESTEP_SHARE;
}

static void drawphonedialog(Gui *g)
{
    GuiPhones  *p    = &g->phones;
    f32         sc   = g->scale;
    char const *name = p->s ? "Share with mobile###phone" : "Pair a mobile device###phone";
    if (p->want) {
        p->want = 0;
        p->up   = 1;
        ImGui::OpenPopup(name);
    }
    // Centered as it opens, and each time that what it says changes its
    // height, or a small window's edge would have its buttons
    b32 done = 0;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
                            p->center ? ImGuiCond_Always : ImGuiCond_Appearing, v2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(v2(560*sc, 0));
    if (ImGui::BeginPopupModal(name, 0, ImGuiWindowFlags_AlwaysAutoResize)) {
        Arena a      = g->frame;
        b32   enter  = modalenter();
        i32   step   = phonestep(p);
        b32   fresh  = step != p->step;
        f32   height = ImGui::GetWindowHeight();
        if (step==PHONESTEP_SHARE && p->step==PHONESTEP_PAIR && p->another==0) {
            phonecodedrop(g);  // none has to be paired any more, say
            p->err = {};
        }
        p->step   = step;
        p->center = fresh || height!=p->height;
        p->height = height;
        if (p->center) {
            scheddirty(&g->sched);
        }
        switch (step) {
        case PHONESTEP_WAIT: {
            u32 color = 0;
            Str state = phonestate(g, &a, &color);
            phonetext(p->s && p->s->gone ? Str("The session is gone.") : state, color);
            ImGui::Spacing();
            done = phonecancel(g, "Close");
        } break;
        case PHONESTEP_URL:
            done = phonestepurl(g, a, enter, fresh);
            break;
        case PHONESTEP_PAIR:
            done = phonesteppair(g, a, enter);
            break;
        case PHONESTEP_SHARE:
            done = phonestepshare(g, a, enter);
            break;
        case PHONESTEP_DONE:
            done = phonestepdone(g, a, enter);
            break;
        }
        if (done) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else {
        done = p->up;  // closed otherwise, as by another dialog
    }
    if (done) {
        phonecodedrop(g);
        p->up   = 0;
        p->s    = 0;
        p->step = PHONESTEP_CLOSED;
    }
}

// Unpairing a phone, once confirmed, as only the phone in hand undoes it.
static void drawunpair(Gui *g)
{
    GuiPhones  *p    = &g->phones;
    f32         sc   = g->scale;
    char const *name = "Unpair device?";
    if (p->openunpair) {
        p->openunpair = 0;
        ImGui::OpenPopup(name);
    }
    ImGui::SetNextWindowSize(v2(420*sc, 0));
    if (!ImGui::BeginPopupModal(name, 0, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    Arena a     = g->frame;
    b32   enter = modalenter();
    phonetext(concat(&a, concat(&a, "Unpair ", p->unpairname), "?"), 0);
    phonetext(p->open ? Str("Pairing is off, so it still gets here from your network, as any other "
                            "device does. Turn [mobile] pairing on to keep it out.")
                      : Str("It no longer gets here, and shows nothing of this computer's any "
                            "more, until it is paired again."),
              p->open ? g->pal->amber : g->pal->dim);
    ImGui::Spacing();
    b32 go = ImGui::Button("Unpair", v2(120*sc, 0)) || enter;
    itemnamed(g, "unpair ok");
    if (go) {
        guiphonechange(g, p->unpair, {});
    }
    ImGui::SameLine();
    if (phonecancel(g, "Cancel") || go) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void drawphonedialogs(Gui *g)
{
    drawphonedialog(g);
    drawunpair(g);
}

// The phones' Settings page, above their settings: whether they can
// connect, and each with what can be done about it.
static void drawphones(Gui *g, Arena scratch)
{
    GuiPhones  *p     = &g->phones;
    Arena       a     = scratch;
    f32         sc    = g->scale;
    ImGuiStyle &st    = ImGui::GetStyle();
    i64         nowms = os_time(g->os);
    u32         color = 0;
    i32         frame = ImGui::GetFrameCount();
    if (frame-p->pageat > 1) {
        guiphones(g);  // it comes to show: a phone may have been there since
    }
    p->pageat = frame;
    Str         state = phonestate(g, &a, &color);
    ImVec2      c     = ImGui::GetCursorScreenPos();
    f32         lh    = ImGui::GetTextLineHeight();
    drawdot(ImGui::GetWindowDrawList(), v2(c.x + 4*sc, c.y + lh/2), 3.5f*sc, color);
    ImGui::Dummy(v2(10*sc, 0));
    ImGui::SameLine();
    phonetext(state, 0);
    itemnamed(g, "phones state");

    for (iz i = 0; i < p->list.len; i++) {
        GuiPhone *f = &p->list[i];
        ImGui::PushID((i32)i);
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        ImGui::PushFont(stylefont(&g->fonts, STYLE_BOLD), 0);
        text(f->name);
        ImGui::PopFont();
        itemnamed(g, concat(&a, "phone ", f->name));
        samelineif(ImGui::CalcTextSize("Rename...").x + 2*st.FramePadding.x);
        b32 rename = ImGui::SmallButton("Rename...");
        itemnamed(g, concat(&a, "rename ", f->name));
        samelineif(ImGui::CalcTextSize("Unpair...").x + 2*st.FramePadding.x);
        b32 unpair = ImGui::SmallButton("Unpair...");
        itemnamed(g, concat(&a, "unpair ", f->name));
        if (rename) {
            namedialog(g, NAME_PHONE, 0, f->id, f->name);
        } else if (unpair) {
            p->unpair     = clone(&g->perm, f->id);
            p->unpairname = clone(&g->perm, f->name);
            p->openunpair = 1;
        }

        Buf b(&a, 128);
        print(&b, "Paired ");
        print(&b, phonetime(g, &a, f->paired));
        if (f->on) {
            print(&b, ", connected now");
        } else if (f->seen) {
            print(&b, ", last here ");
            printage(g, &b, nowms - f->seen);
            print(&b, " ago");
        } else {
            print(&b, ", not here since");
        }
        phonetext(finish(&b), g->pal->dim);
        itemnamed(g, concat(&a, "seen ", f->name));
        if (f->taken) {
            Str at = phonetime(g, &a, f->taken);
            phonetext(concat(&a, concat(&a, "Another program had the mobile port ", at),
                             ", and may know this device's key: unpair it, and pair it again."),
                      g->pal->amber);
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    Str why = !hostcap(g->main, "phones") || (p->got && !p->page) ? state : Str{};
    ImGui::BeginDisabled(why.len > 0);
    b32 pair = ImGui::Button("Pair a mobile device...");
    ImGui::EndDisabled();
    itemnamed(g, "pair phone");
    if (why.len) {
        whytip(why);
    } else {
        itemtip("Let one more mobile device have the sessions that you share");
    }
    if (pair) {
        phonedialog(g, 0);
    }
}
