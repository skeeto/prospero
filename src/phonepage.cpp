// A session as a phone's browser shows it
//
// The page for phones (assets/phone) is HTML: its list of sessions, its
// text box, its sheets. A session's messages in it are drawn by this
// program's own code, the Transcript's (drawmessages), into a canvas, as
// WebAssembly with a platform layer of its own (main_web.cpp). Here is
// what stands in for the window around them: what it sets up, a finger's
// taps and scrolling, the buttons of an ask, and the words it has with
// the page's script.
//
// One of these shows one session, from its first record on. For another
// session, or for one whose memory a browser in the background wants
// back, the script ends it and starts another, so nothing here is ever
// taken down, or read again from the start.
//
// Every build with a window compiles this, though only the page's runs
// it (PHONEPAGE), so that a change elsewhere that breaks it is noticed.
//
// What it says to the script, each a JSON object with one member:
//
//   {"cmd":{"cmd","id","sid",...}}  a command, for the server's /do
//   {"state":{...}}                 what the page around it shows
//   {"place":{"seq","nth","off","dy"}}  where the user is, to come back
//                                   to: seq 0 is the end
//   {"image":{"name","w","h"}}      wants it, no larger (pageimagedone)
//   {"picture":{"id","seq","src",   wants one that message seq links, no
//               "root","w","h"}}      larger (pagepicturedone)
//   {"zoom":{"name"}}               the user would see an image whole, or
//   {"zoom":{"seq","src","root"}}   a picture
//   {"link":{"url"}}                a link was tapped
//   {"hint":{"text"}}               why nothing came of a tap
//   {"press":{...}}                 a long press: what is there to copy
//   {"side":{"rows":[y0,y1,...]}}   where on the canvas, from the top, code
//                                   lies that scrolls back to the left
//   {"field":{"key","hint","text","max"}} text to be typed in the page's
//                                   box, for the question that key names
//   {"note":{"req","plan"}}         likewise, to deny an ask with it
//
// And what the script says to it (pagemessage):
//
//   {"all":1}                       the records so far are all there are
//   {"latest":1}                    go to the end
//   {"place":{...}}                 go to where the user was
//   {"field":{"key","text"}}        what was typed
//   {"answer":{"req","decision","note"?}}
//   {"done":{"id","err"?}}          how a command went
//   {"source":{"msg","block","on"}} a chart as its source, or drawn again
//   {"look":{"dark","text","wrap"}} the theme, the text's size, and
//                                   whether code wraps
//   {"brief":0|1}                   messages only, or all there is
//
// This is free and unencumbered software released into the public domain.

// What the platform layer gives it at its start.
struct PageHost {
    void *ctx;
    void (*post)(void *ctx, Str json);
    // A picture, as large as its DisplaySize, over clear, called name
    void (*draw)(void *ctx, ImDrawData *, u32 clear, Str name);
};

struct PageSize {
    f32 w, h;   // the canvas, in its own pixels
    f32 scale;  // of which a CSS pixel has as many
};

enum : i32 {
    PAN_IDLE,
    PAN_PRESS,   // down, not moved yet: a tap, or a long press to come
    PAN_HELD,    // the long press was told
    PAN_DRAG,    // scrolling under the finger
    PAN_FLING,   // and after it
    PAN_SPRING,  // back from past an edge
    PAN_SIDE,    // a code block, sideways under the finger
    PAN_SLIDE,   // and after it
};

// Scrolling as iOS does it, whose numbers these are, for CSS pixels and
// milliseconds.
static f64 const PAN_FRICTION  = 0.002002;  // UIScrollView's normal rate, 0.998/ms
static f64 const PAN_OMEGA     = 0.01414;   // rad/ms: the way back from past an edge
static f64 const PAN_SLOP      = 8;         // px before a touch scrolls
static f64 const PAN_LONGPRESS = 450;       // ms
static f64 const PAGE_ASKREST  = 600;       // ms an ask lies still before a tap answers it
static iz  const PAGE_JOBNAME  = 200;       // bytes of a background job's name

// What a diagram shown large may take: pixels in all, and along a side.
static f32 const PAGE_PICTURE = 6e6f;
static f32 const PAGE_SIDE    = 4096;

struct PanPoint {
    f64 t, y;
};

// The finger, in the canvas's pixels and os_ticks' milliseconds.
struct Pan {
    i32      state;
    i32      finger;
    f64      x0, y0, t0;  // where and when it went down
    f64      y;           // where it was last (x, in PAN_SIDE)
    i32      wide;        // the code block under it as it went down, or -1
    f64      owed;        // scroll to apply, + toward the end
    f64      frac;        // of a pixel, left over
    f64      raw;         // past an edge, + past the end, before the band
    f64      over;        // as shown
    f64      vel;         // px/ms, likewise
    f64      carry;       // speed of the fling this touch stopped
    f64      at;          // the last step's time
    PanPoint hist[16];
    i32      nhist;
    i32      row;         // flicks one after another
};

// A code block wider than its box, as last drawn, and how far it is
// scrolled, by its place in the view, as its layout comes and goes.
struct PageWide {
    View  *v;
    i32    msg;
    i32    block;
    f64    x;     // of at most over
    f64    over;
    ImVec2 a, z;  // where it is
    i64    seen;  // in that frame
};

struct Page {
    PageHost host;
    PageSize size;
    Pan      pan;
    PageWide wide[64];
    b32      all;      // the records are all there: it may be drawn
    i64      last;     // the last frame's ticks

    b32      held;     // a long press, for the next frame, which knows
    ImVec2   heldat;   //   what lies there

    // The waiting ask's buttons as last drawn: whose they are and which
    // (askkey), where, and since when they lie still. A tap that meets
    // them only because they came, or moved, under the finger answers
    // nothing.
    u64      askkey;
    f32      asky;
    f64      askat;
    u64      downkey;  // and as they were when the finger went down
    f32      downy;

    i32      askmsg;   // the message of the ask that waits, or -1
    Str      topreq;   //   its ask,
    b32      topseen;  //   whose first line has been on the screen,
    b32      totop;    //   or is to be, before the view goes to the end
    b32      asktop;   // the view went there for that: until the user moves
                       //   it, or the ask has its answer

    Str      sentreq;  // the ask whose answer is on its way
    i64      sentid;   //   as this command
    Str      errreq;   // one whose answer didn't get there
    Str      err;      //   and why

    u32      field;    // the field (by pagefield's key) that has text to
    Str      typed;    //   take from the page's box, which is this
    b32      typedset;

    u64      statesum; // what was told last, so that only a change is
    u64      placesum;
    u64      sidesum;
};


// Words with the script

// A message begun, {"name":{, for its members and then pagesend.
static void pagemsg(JsonOut *w, Str name)
{
    putobject(w);
    putkey(w, name);
    putobject(w);
}

static void pagesend(Gui *g, JsonOut *w)
{
    putend(w);
    putend(w);
    g->page->host.post(g->page->host.ctx, finish(w->b));
}

static void pagecommand(Gui *g, Arena scratch, Str line)
{
    Buf b(&scratch, line.len + 64);
    print(&b, "{\"cmd\":");
    print(&b, line);
    putbyte(&b, '}');
    g->page->host.post(g->page->host.ctx, finish(&b));
}

// A message with one text.
static void pagetell(Gui *g, Str what, Str key, Str text)
{
    Arena   a = newarena(g->cmdr);
    Buf     b(&a, 256 + text.len);
    JsonOut w = {&b};
    pagemsg(&w, what);
    putkey(&w, key);
    putstr(&w, text);
    pagesend(g, &w);
}

// A diagram that was tapped, whole, as its source has it: drawn once, as
// a picture that the page shows by itself, where two fingers make it
// larger still. A chart among them is drawn wider than the page has it.
static void pagediagram(Gui *g, Arena scratch, DocBlock *b)
{
    PageHost   *h = &g->page->host;
    ViewCache  *c = g->vcache;
    ChartMemo  *n = chartmemofind(c, chartkey(b));
    f32         m = (f32)(i32)(16*g->scale);
    if (!h->draw || !n || (!n->diagram && !n->prep)) {
        return;
    }
    ChartScene *s = chartfit(g, c, n, n->prep ? 720*g->scale : 0, 0);
    f32 side = s->w>s->h ? s->w : s->h;
    f32 k    = 1;
    k = s->w*s->h>PAGE_PICTURE ? sqrtf(PAGE_PICTURE/(s->w*s->h)) : k;
    k = side*k>PAGE_SIDE-2*m   ? (PAGE_SIDE-2*m)/side            : k;
    if (s->len && k<1) {
        s = chartfit(g, c, n, (f32)(i32)(s->w*k), (f32)(i32)(s->h*k));
    }
    if (!s->len) {
        return;
    }
    ImDrawList dl(ImGui::GetDrawListSharedData());
    ImVec2     size = v2((f32)(i32)(s->w + 2*m), (f32)(i32)(s->h + 2*m));
    dl._ResetForNewFrame();
    dl._SetPixelDensity(1);
    dl.PushTexture(ImGui::GetIO().Fonts->TexRef);
    dl.PushClipRect(v2(0, 0), size);
    drawscene(g, scratch, &dl, s, v2(m, m), chartfb(), 1);
    ImDrawData dd;
    dd.Valid            = true;
    dd.DisplaySize      = size;
    dd.FramebufferScale = v2(1, 1);
    dd.Textures         = &ImGui::GetPlatformIO().Textures;
    dd.AddDrawList(&dl);
    h->draw(h->ctx, &dd, g->pal->panel, diagramname(n));
}

// An image for its thumbnail: the script gets it, and has the browser's
// decoder, so it shrinks it too, to within w by h.
static void pageimage(Gui *g, Str name)
{
    Arena   a = newarena(g->cmdr);
    Buf     b(&a, 256 + name.len);
    JsonOut w = {&b};
    pagemsg(&w, "image");
    putkey(&w, "name");
    putstr(&w, name);
    putintkey(&w, "w", (i64)((f32)IMG_THUMBW * g->scale));
    putintkey(&w, "h", (i64)((f32)IMG_THUMBH * g->scale));
    pagesend(g, &w);
}

// The words by which the server finds a picture (srvlinked).
static void pagelinked(Gui *g, JsonOut *w, InlineImg *e)
{
    putintkey(w, "seq", e->seq);
    putkey(w, "src");
    putstr(w, e->code);
    putkey(w, "root");
    putstr(w, e->base);
}

// A picture that a message links, for its box, likewise (inline.cpp).
static void pagepicture(Gui *g, InlineImg *e)
{
    Arena   a = newarena(g->cmdr);
    Buf     b(&a, 512 + 6*(e->code.len + e->base.len));
    JsonOut w = {&b};
    pagemsg(&w, "picture");
    putintkey(&w, "id", e->id);
    pagelinked(g, &w, e);
    putintkey(&w, "w", (i64)e->room.maxw);
    putintkey(&w, "h", (i64)e->room.maxh);
    pagesend(g, &w);
}

static void pagepicturewhole(Gui *g, InlineImg *e)
{
    Arena   a = newarena(g->cmdr);
    Buf     b(&a, 512 + 6*(e->code.len + e->base.len));
    JsonOut w = {&b};
    pagemsg(&w, "zoom");
    pagelinked(g, &w, e);
    pagesend(g, &w);
}

// It came: its pixels, no larger than asked for, or why it didn't.
static void pageimagedone(Gui *g, u8 *rgba, i32 w, i32 h, Str err)
{
    Image im = {};
    im.rgba   = rgba;
    im.width  = w;
    im.height = h;
    if (g->img.fetch.s) {
        b32 ok = rgba && w>0 && h>0 && !err.len;
        imgdone(g, ok ? &im : 0, ok ? Str{} : err.len ? err : Str("it can't be shown"));
    }
}

// What the page shows around the messages, whenever it changes: what the
// session does, whether the user is at the end, and what a phone may do.
static void pagestate(Gui *g)
{
    View    *v    = g->view;
    Arena    a    = g->frame;
    b32      work = v->busy && v->state!=LIVE_ERROR;
    // Left by a Stop, and by a turn since that started by itself: only
    // the user sends them on, and the transcript offers no Continue
    b32      left = v->stopped && !v->busy && !v->paused && !v->contmsg;
    Buf      b(&a, 1<<10);
    JsonOut  w = {&b};
    pagemsg(&w, "state");
    putkey(&w, "title");
    putstr(&w, v->title);
    putkey(&w, "label");
    putstr(&w, livelabel(v, v->state));
    putkey(&w, "tone");
    putstr(&w, v->asks                  ? Str("ask") :
               v->state==LIVE_ERROR     ? Str("bad") :
               v->paused && !v->busy    ? Str("wait") :
               work                     ? Str("work") : Str("rest"));
    putintkey(&w, "busy", v->busy);
    putintkey(&w, "since", v->busy ? v->turnts : 0);
    putintkey(&w, "paused", v->paused);
    putintkey(&w, "left", left ? v->queue.len : 0);
    putintkey(&w, "asks", v->asks);
    putkey(&w, "mode");
    putstr(&w, v->bypass ? Str("Bypass") : v->plan ? Str("Plan") : Str("Build"));
    putintkey(&w, "shared", v->share.on);
    putintkey(&w, "until", v->share.until);
    putintkey(&w, "steer", v->share.on && v->share.steer);
    putkey(&w, "why");
    putstr(&w, v->share.why);
    putintkey(&w, "end", g->sess->stick);
    putintkey(&w, "empty", !v->msgs.len);
    putintkey(&w, "brief", v->brief);
    putkey(&w, "jobs");
    putarray(&w);
    for (iz i = 0; i < v->jobs.len; i++) {
        ViewJob *j = &v->jobs[i];
        if (j->status == VJOB_RUNNING) {
            putobject(&w);
            putintkey(&w, "n", j->n);
            putkey(&w, "name");
            putstr(&w, utf8head(j->desc.len ? j->desc : j->summary, PAGE_JOBNAME));
            putend(&w);
        }
    }
    putend(&w);
    u64 sum = hash(finish(&b));
    if (sum != g->page->statesum) {
        g->page->statesum = sum;
        pagesend(g, &w);
    }
}

// Where the user is, once nothing moves: by the record at the top edge,
// which another of these finds again.
static void pageplace(Gui *g)
{
    View        *v   = g->view;
    ImGuiWindow *win = g->sess->win;
    i64          seq = 0;
    i32          nth = 0;
    Anchor       an  = {};
    if (g->page->pan.state!=PAN_IDLE || !win || v->lastw<=0) {
        return;
    } else if (!g->sess->stick) {
        an = viewanchor(v, &g->measure, v->lastw, g->scale, v->head, win->Scroll.y);
        i32 i = an.msg;
        for (; i>=0 && !v->msgs[i].seq; i--) {
            an.off = 0;  // not in the log yet: the last that is
            an.dy  = 0;
        }
        for (i32 k = i-1; i>=0 && k>=0 && v->msgs[k].seq==v->msgs[i].seq; k--) {
            nth++;
        }
        seq = i>=0 ? v->msgs[i].seq : 0;
    }
    Arena   a = g->frame;
    Buf     b(&a, 256);
    JsonOut w = {&b};
    pagemsg(&w, "place");
    putintkey(&w, "seq", seq);
    putintkey(&w, "nth", nth);
    putintkey(&w, "off", seq ? an.off : 0);
    putkey(&w, "dy");
    putfloat(&w, seq ? (f64)(i64)(an.dy/g->scale) : 0);
    u64 sum = hash(finish(&b));
    if (sum != g->page->placesum) {
        g->page->placesum = sum;
        pagesend(g, &w);
    }
}


// Asks

static void pageanswer(Gui *, Str req, Str decision, Str note);

// A button for a finger: main is the one that lets something happen.
static b32 pagebutton(Gui *g, char const *label, f32 w, b32 main)
{
    f32 sc = g->scale;
    if (main) {
        // The accent, dark enough for white text on it
        ImVec4 c = ImGui::ColorConvertU32ToFloat4(g->pal->accent);
        c = ImVec4(c.x*0.74f, c.y*0.74f, c.z*0.74f, 1);
        ImGui::PushStyleColor(ImGuiCol_Button,        c);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,  c);
        ImGui::PushStyleColor(ImGuiCol_Text,          IM_COL32_WHITE);
    }
    b32 go = ImGui::Button(label, v2(w, 46*sc));
    ImGui::PopStyleColor(main ? 4 : 0);
    return go;
}

// A waiting ask's answers, below its text: big buttons, or the form of
// the agent's questions. What only the computer may allow says why. As
// drawmessages does, it is measured first (without draw), then drawn at
// the cursor: the height it returns.
static f32 pageask(Gui *g, GuiSession *s, ViewMsg *m, f32 width, b32 draw)
{
    Page     *p     = g->page;
    ViewTool *t     = m->tool;
    ViewShare *h    = &g->view->share;
    f32       sc    = g->scale;
    f32       gap   = 8*sc;
    f32       bh    = 46*sc;
    f32       size  = smallsize(&g->fonts);
    ImFont   *font  = stylefont(&g->fonts, 0);
    ImVec2    o     = draw ? ImGui::GetCursorScreenPos() : v2(0, 0);
    ImDrawList *dl  = draw ? ImGui::GetWindowDrawList() : 0;
    b32       known = h->on && h->req==t->req;  // else its record is still to come
    b32       allow = known && h->allow;
    b32       sent  = p->sentreq.len && p->sentreq==t->req;
    b32       plan  = t->kind == "plan";
    b32       enter = t->kind == "plan.enter";
    f32       y     = 0;

    Str why = known && !allow ? concat(&g->frame, "Only at the computer: ",
                                       h->no.len ? h->no : h->why) : Str{};
    if (why.len) {
        ImVec2 ws = textsize(font, size, why, width);
        if (draw) {
            dl->AddText(font, size, v2(o.x, o.y+y), g->pal->amber,
                        why.cdata, why.cdata+why.len, width);
        }
        y += ws.y + gap;
    }
    // What one Allow holds for beyond this once, which the window says in
    // its tooltip
    Str holds = !allow                 ? Str{} :
                t->scope=="approve"     ? Str("Allow holds from now on, for every session, until a "
                                              "web include changes a url.") :
                t->scope=="mcp.project" ? Str("Allow holds for this session and its subagents.") :
                                          Str{};
    if (holds.len) {
        ImVec2 ws = textsize(font, size, holds, width);
        if (draw) {
            dl->AddText(font, size, v2(o.x, o.y+y), g->pal->amber,
                        holds.cdata, holds.cdata+holds.len, width);
        }
        y += ws.y + gap;
    }

    // Only where they lie still under the finger (Page.askkey)
    if (draw) {
        u64 v[]  = {hash(t->req), (u64)allow, (u64)known};
        u64 key  = hash({(u8 *)v, (iz)sizeof(v)});
        f32 at   = o.y + y;
        f64 now  = (f64)g->sched.now/1000;
        b32 pans = p->pan.state==PAN_DRAG || p->pan.state==PAN_FLING ||
                   p->pan.state==PAN_SPRING;
        if (p->askkey!=key || (p->asky!=at && !pans)) {
            p->askat = now;
        }
        p->askkey = key;
        p->asky   = at;
        b32 sure  = p->downkey==key && p->downy==at && now-p->askat>=PAGE_ASKREST;
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, !sure);
    }

    if (t->qs.len) {
        if (draw) {
            ImGui::SetCursorScreenPos(v2(o.x, o.y+y));
        }
        y += questionform(g, s, m, width, draw, 0);
    } else {
        char const *yes = plan ? "Approve plan" : enter ? "Plan first" : "Allow";
        char const *no  = plan ? "Keep planning" : enter ? "Go ahead without" : "Deny";
        b32 two = !plan && !enter && allow;
        f32 bw  = two ? (f32)(i32)((width - gap)/2) : width;
        if (draw) {
            ImGui::BeginDisabled(!known || sent);
        }
        Str how = {};
        if (allow || !known) {
            if (draw) {
                ImGui::SetCursorScreenPos(v2(o.x, o.y+y));
                how = pagebutton(g, yes, bw, 1) ? Str("allow") : how;
            }
            y += two ? 0 : bh + gap;
        }
        if (!plan || !h->steer) {
            if (draw) {
                ImGui::SetCursorScreenPos(v2(o.x + (two ? bw+gap : 0), o.y+y));
                how = pagebutton(g, no, bw, 0) ? Str("deny") : how;
            }
            y += bh + gap;
        }
        if (h->steer && !enter) {
            // Words to the agent, which the page's box takes
            if (draw) {
                ImGui::SetCursorScreenPos(v2(o.x, o.y+y));
                if (pagebutton(g, plan ? "Keep planning\xe2\x80\xa6" : "Deny with a note\xe2\x80\xa6",
                               width, 0)) {
                    Arena   a = newarena(g->cmdr);
                    Buf     b(&a, 256 + t->req.len);
                    JsonOut w = {&b};
                    pagemsg(&w, "note");
                    putkey(&w, "req");
                    putstr(&w, t->req);
                    putintkey(&w, "plan", plan);
                    pagesend(g, &w);
                }
            }
            y += bh + gap;
        }
        if (draw) {
            ImGui::EndDisabled();
        }
        if (how=="allow" && !p->topseen && p->topreq==t->req) {
            s->stick = p->totop = 1;
            scheddirty(&g->sched);
        } else if (how.len) {
            pageanswer(g, t->req, how, {});
        }
    }
    if (draw) {
        ImGui::PopItemFlag();
    }

    // How it goes, below the buttons, which it doesn't move
    Str says = sent ? Str("Sending your answer\xe2\x80\xa6") :
               p->errreq.len && p->errreq==t->req ? concat(&g->frame, "Not sent: ", p->err)
                                                  : Str{};
    if (says.len) {
        y += t->qs.len ? gap : 0;
        ImVec2 ss = textsize(font, size, says, width);
        if (draw) {
            dl->AddText(font, size, v2(o.x, o.y+y), sent ? g->pal->dim : g->pal->bad,
                        says.cdata, says.cdata+says.len, width);
        }
        y += ss.y + gap;
    }
    return y + gap/2;
}

// An ask is read before it is answered. So a view that is at the end as
// one comes, or is sent there while it waits, stops at its first line if
// it is taller than the page (pageend), and nobody can allow it who hasn't
// had that on the screen (pageask).

// Before the messages are placed: which of them is the ask that waits. It
// is laid out, as pageend needs its height. Whether the view goes to the
// end now, as one that stopped it has its answer.
static b32 pageasked(Gui *g, GuiSession *s, View *v, f32 width)
{
    Page *p = g->page;
    i32   i = v->asks ? (i32)v->msgs.len-1 : -1;
    for (; i >= 0; i--) {
        ViewMsg *m = &v->msgs[i];
        if (m->role==VIEW_ASK && m->tool->answer==VASK_PENDING) {
            break;
        }
    }
    p->askmsg = i;
    if (i < 0) {
        b32 end = p->asktop;
        p->asktop = 0;
        p->topreq = {};
        return end;
    }
    ViewMsg *m = &v->msgs[i];
    if (!(p->topreq == m->tool->req)) {
        p->topreq  = clone(&g->perm, m->tool->req);
        p->topseen = 0;
        p->totop   = s->stick;
    }
    if (!p->topseen) {
        msglayout(v, i, &g->measure, width, g->scale);
    }
    return 0;
}

// Where a view goes that is to go to the end.
static f64 pageend(Gui *g, GuiSession *s, View *v, f64 end)
{
    Page *p   = g->page;
    f64   top = p->askmsg>=0 && !p->topseen && p->totop ? v->msgs[p->askmsg].top : end;
    if (top >= end) {
        return end;
    }
    p->asktop = 1;
    s->stick  = 0;
    return top;
}

// The view is drawn from y on.
static void pageseen(Gui *g, View *v, f64 y, f32 winh)
{
    Page *p = g->page;
    if (p->askmsg>=0 && !p->topseen) {
        f64 top = v->msgs[p->askmsg].top;
        p->topseen = top>=y-1 && top+v->head<=y+winh;
    }
    p->totop = 0;
}

// A question's field: the page's own box takes the text, as it has the
// phone's keyboard with all it can do. It may be long in coming, and the
// ask be another by then, or this program be another's successor, so the
// field goes by its ask's name too. Whether buf changed.
static b32 pagefield(Gui *g, char const *id, Str hint, char *buf, f32 width)
{
    Page  *p   = g->page;
    QForm *f   = g->sess->qform;
    f32    sc  = g->scale;
    u32    key = (u32)(hash(f ? f->req : Str{})>>32) ^ ImGui::GetID(id);
    b32    set = p->typedset && p->field==key;
    if (set) {
        Str s = utf8head(p->typed, FIELD_MAX-1);
        copybytes(buf, s.data, s.len);
        buf[s.len]  = 0;
        p->typedset = 0;
    }
    Str    text = {(u8 *)buf, (iz)__builtin_strlen(buf)};
    f32    h    = ImGui::GetFrameHeight();
    ImVec2 at   = ImGui::GetCursorScreenPos();
    b32    go   = ImGui::InvisibleButton(id, v2(width, h));
    axname(g, hint);
    ImDrawList *dl  = ImGui::GetWindowDrawList();
    ImVec2      pad = ImGui::GetStyle().FramePadding;
    dl->AddRectFilled(at, v2(at.x+width, at.y+h), ImGui::GetColorU32(ImGuiCol_FrameBg), 6*sc);
    dl->PushClipRect(at, v2(at.x+width-pad.x/2, at.y+h), true);
    Str show = text.len ? text : hint;
    dl->AddText(v2(at.x+pad.x, at.y+pad.y),
                text.len ? ImGui::GetColorU32(ImGuiCol_Text) : g->pal->dim,
                show.cdata, show.cdata+show.len);
    dl->PopClipRect();
    if (go) {
        Arena   a = newarena(g->cmdr);
        Buf     b(&a, 256 + 2*FIELD_MAX);
        JsonOut w = {&b};
        pagemsg(&w, "field");
        putintkey(&w, "key", key);
        putkey(&w, "req");
        putstr(&w, f ? f->req : Str{});
        putkey(&w, "hint");
        putstr(&w, hint);
        putkey(&w, "text");
        putstr(&w, text);
        putintkey(&w, "max", FIELD_MAX-1);
        pagesend(g, &w);
    }
    return set;
}


// A finger

static f64 panabs(f64 x) { return x<0 ? -x : x; }

// UIScrollView's rubber band: x past the edge shows as less and less, of
// a window d tall.
static f64 panband(f64 x, f64 d)
{
    f64 a = panabs(x);
    f64 r = (1 - 1/(a*0.55/d + 1)) * d;
    return x<0 ? -r : r;
}

static f64 panunband(f64 r, f64 d)
{
    f64 a = panabs(r);
    a = a<0.99*d ? a : 0.99*d;
    f64 x = d*a / (0.55*(d - a));
    return r<0 ? -x : x;
}

// Scroll by d pixels, relative to wherever the window is now, as the
// messages move their own scroll when heights above it settle. What the
// edges refuse goes past them.
static void panscroll(Gui *g, f64 d)
{
    Pan         *p = &g->page->pan;
    ImGuiWindow *w = g->sess->win;
    if (!w) {
        return;
    }
    g->page->asktop = 0;
    if (p->raw>0 && d<0) {
        f64 k = -d<p->raw ? -d : p->raw;
        p->raw -= k;
        d      += k;
    } else if (p->raw<0 && d>0) {
        f64 k = d<-p->raw ? d : -p->raw;
        p->raw += k;
        d      -= k;
    }
    if (d != 0) {
        f64 cur  = w->ScrollTarget.y<FLT_MAX ? w->ScrollTarget.y : w->Scroll.y;
        f64 want = cur + p->frac + d;
        f64 max  = w->ScrollMax.y;
        f64 at   = want<0 ? 0 : want>max ? max : want;
        f64 px   = (f64)(i64)(at + 0.5);
        p->raw += want - at;
        p->frac = want==at ? at - px : 0;
        ImGui::SetScrollY(w, (f32)px);
    }
    p->over = panband(p->raw, g->page->size.h);
}

// A wide code block is about to be drawn: scrolled as it was.
static void pagewide(Gui *g, View *v, i32 msg, Placed *pl, ImVec2 origin)
{
    PageWide *ws = g->page->wide;
    PageWide *w  = 0;
    for (i32 i = 0; !w && i < countof(g->page->wide); i++) {
        w = ws[i].v==v && ws[i].msg==msg && ws[i].block==pl->block ? &ws[i] : 0;
    }
    if (!w) {
        w = &ws[0];
        for (i32 i = 1; i < countof(g->page->wide); i++) {
            w = ws[i].seen<w->seen ? &ws[i] : w;
        }
        *w = {};
        w->v     = v;
        w->msg   = msg;
        w->block = pl->block;
    }
    w->over = pl->bl->over;
    w->x    = w->x<w->over ? w->x : w->over;
    w->a    = v2(origin.x, origin.y + pl->y);
    w->z    = v2(origin.x + pl->bl->width, w->a.y + pl->bl->h);
    w->seen = g->total.frames;
    pl->x   = (f32)(i64)(w->x + 0.5);
}

// The one at a point of the last frame, or -1.
static i32 pagewideat(Gui *g, f64 x, f64 y)
{
    for (i32 i = 0; i < countof(g->page->wide); i++) {
        PageWide *w = &g->page->wide[i];
        if (w->v==g->view && w->seen==g->total.frames-1 && x>=w->a.x && x<w->z.x &&
                y>=w->a.y && y<w->z.y) {
            return i;
        }
    }
    return -1;
}

// Where those lie that a finger moving right scrolls back, as drawn just
// now: the script has to know before one goes down, as it pulls out the
// sessions by itself.
static void pagesides(Gui *g)
{
    Arena   a = g->frame;
    Buf     b(&a, 128 + 32*countof(g->page->wide));
    JsonOut w = {&b};
    pagemsg(&w, "side");
    putkey(&w, "rows");
    putarray(&w);
    for (i32 i = 0; i < countof(g->page->wide); i++) {
        PageWide *e = &g->page->wide[i];
        if (e->v==g->view && e->seen==g->total.frames-1 && e->x>0) {
            putint(&w, (i64)e->a.y);
            putint(&w, (i64)e->z.y);
        }
    }
    putend(&w);
    u64 sum = hash(finish(&b));
    if (sum != g->page->sidesum) {
        g->page->sidesum = sum;
        pagesend(g, &w);
    }
}

// Scroll the one under the finger. Whether it went all the way.
static b32 panside(Gui *g, f64 d)
{
    PageWide *w  = &g->page->wide[g->page->pan.wide];
    f64       to = w->x + d;
    w->x = to<0 ? 0 : to>w->over ? w->over : to;
    return w->x == to;
}

static void pagetap(Gui *g, f64 x, f64 y)
{
    ImGuiIO &io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent((f32)x, (f32)y);
    io.AddMouseButtonEvent(0, 1);
    io.AddMouseButtonEvent(0, 0);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);  // no finger, no hover
    gui_input(g, INPUT_BUTTON);
}

// One step of what moves by itself, or by the finger since the last:
// whether anything did.
static b32 panstep(Gui *g, f64 now)
{
    Pan *p     = &g->page->pan;
    f64  still = 0.02*g->scale;
    f64  dt    = now - p->at;
    dt    = dt<0 ? 0 : dt>64 ? 64 : dt;
    p->at = now;
    switch (p->state) {
    case PAN_PRESS:
        if (now-p->t0 < PAN_LONGPRESS) {
            return 0;
        }
        p->state        = PAN_HELD;
        g->page->held   = 1;
        g->page->heldat = v2((f32)p->x0, (f32)p->y0);
        return 1;
    case PAN_DRAG: {
        f64 d = p->owed;
        p->owed = 0;
        if (d != 0) {
            panscroll(g, d);
        }
        return d != 0;
    }
    case PAN_SIDE: {
        f64 d = p->owed;
        p->owed = 0;
        if (d != 0) {
            panside(g, d);
        }
        return d != 0;
    }
    case PAN_SLIDE: {
        f64 r = __builtin_exp(-PAN_FRICTION*dt);
        f64 d = p->vel*(1 - r)/PAN_FRICTION;
        p->vel *= r;
        if (!panside(g, d) || panabs(p->vel)<still) {
            p->state = PAN_IDLE;
            p->vel   = 0;
        }
        return 1;
    }
    case PAN_FLING: {
        f64 r = __builtin_exp(-PAN_FRICTION*dt);
        f64 d = p->vel*(1 - r)/PAN_FRICTION;
        p->vel *= r;
        panscroll(g, d);
        if (p->raw != 0) {
            p->over  = p->raw;  // the speed left carries past the edge
            p->state = PAN_SPRING;
        } else if (panabs(p->vel) < still) {
            p->state = PAN_IDLE;
            p->vel   = 0;
        }
        return 1;
    }
    case PAN_SPRING: {
        f64 e = __builtin_exp(-PAN_OMEGA*dt);
        f64 c = p->vel + PAN_OMEGA*p->over;
        f64 x = (p->over + c*dt)*e;
        p->vel  = (p->vel - PAN_OMEGA*c*dt)*e;
        p->over = x;
        if (panabs(x)<0.5 && panabs(p->vel)<still) {
            p->over  = p->raw = p->vel = 0;
            p->state = PAN_IDLE;
        }
        return 1;
    }
    }
    return 0;
}

// When the next step is due, in ms from now, or -1.
static f64 pandue(Pan *p, f64 now)
{
    f64 left = p->t0 + PAN_LONGPRESS - now;
    switch (p->state) {
    case PAN_PRESS:  return left>0 ? left : 0;
    case PAN_DRAG:
    case PAN_SIDE:   return p->owed!=0 ? 0 : -1;
    case PAN_FLING:
    case PAN_SLIDE:
    case PAN_SPRING: return 0;
    }
    return -1;
}

static void pandown(Gui *g, i32 id, f64 x, f64 y, f64 t)
{
    Page *page   = g->page;
    Pan  *p      = &page->pan;
    b32   moving = p->state==PAN_FLING || p->state==PAN_SPRING;
    if (p->state!=PAN_IDLE && p->state!=PAN_SLIDE && !moving) {
        return;  // a second finger
    }
    page->downkey = page->askkey;
    page->downy   = page->asky;
    p->finger = id;
    p->x0     = x;
    p->y0     = p->y = y;
    p->t0     = t;
    p->at     = t;
    p->owed   = 0;
    p->nhist  = 0;
    p->carry  = moving ? p->vel : 0;
    p->vel    = 0;
    p->hist[p->nhist++] = {t, y};
    p->wide = moving ? -1 : pagewideat(g, x, y);
    if (moving) {
        p->raw   = p->over!=0 ? panunband(p->over, page->size.h) : 0;
        p->state = PAN_DRAG;  // it stops what moves, and is no tap
    } else {
        p->raw   = p->over = p->frac = 0;
        p->state = PAN_PRESS;
    }
}

static void panmove(Gui *g, i32 id, f64 x, f64 y, f64 t)
{
    Pan *p = &g->page->pan;
    if (id != p->finger) {
        return;
    }
    if (p->state == PAN_PRESS) {
        f64 slop = PAN_SLOP*g->scale;
        if (panabs(y-p->y0)<slop && panabs(x-p->x0)<slop) {
            return;
        }
        // Sideways where there is code that way, for as long as it is down
        f64       dx = x - p->x0;
        PageWide *w  = p->wide>=0 ? &g->page->wide[p->wide] : 0;
        b32 side = w && panabs(dx)>panabs(y-p->y0) && (dx<0 ? w->x<w->over : w->x>0);
        p->state = side ? PAN_SIDE : PAN_DRAG;
        p->y     = side ? x : y;  // from here on, with no jump
        p->nhist = side ? 0 : p->nhist;
    } else if (p->state!=PAN_DRAG && p->state!=PAN_SIDE) {
        return;
    }
    y        = p->state==PAN_SIDE ? x : y;
    p->owed += p->y - y;
    p->y     = y;
    if (p->nhist == countof(p->hist)) {
        for (i32 i = 1; i < p->nhist; i++) {
            p->hist[i-1] = p->hist[i];
        }
        p->nhist--;
    }
    p->hist[p->nhist++] = {t, y};
}

static void panup(Gui *g, i32 id, f64 t, b32 cancel)
{
    Pan *p = &g->page->pan;
    if (id != p->finger) {
        return;
    }
    scheddirty(&g->sched);  // it may be at rest now, to be told (pageplace)
    if (p->state==PAN_PRESS && !cancel) {
        p->state = PAN_IDLE;
        pagetap(g, p->x0, p->y0);
        return;
    } else if (p->state!=PAN_DRAG && p->state!=PAN_SIDE) {
        p->state = p->state==PAN_PRESS || p->state==PAN_HELD ? PAN_IDLE : p->state;
        return;
    }
    b32 side = p->state == PAN_SIDE;
    if (p->owed != 0) {
        if (side) {
            panside(g, p->owed);
        } else {
            panscroll(g, p->owed);
        }
        p->owed = 0;
    }
    // Its speed over the last 80 ms, none if it had come to rest
    f64      v = 0;
    PanPoint b = p->hist[p->nhist-1];
    for (i32 i = 0; i < p->nhist; i++) {
        PanPoint a = p->hist[i];
        if (b.t-a.t <= 80) {
            v = b.t-a.t>=8 ? (a.y - b.y)/(b.t - a.t) : 0;
            break;
        }
    }
    v = t-b.t>50 || cancel ? 0 : v;
    p->at = t;
    if (p->raw != 0) {
        p->vel   = 0;
        p->state = PAN_SPRING;
        return;
    } else if (panabs(v) < 0.1*g->scale) {
        p->state = PAN_IDLE;
        return;
    } else if (side) {
        p->vel   = v;
        p->state = PAN_SLIDE;
        return;
    }
    // Flicks in a row go faster from the fourth on, as Safari's do
    static f64 const fast[] = {1, 1, 1, 1, 1.8, 3.2, 5, 7, 9.5, 13};
    p->row   = p->carry*v>0 ? p->row+1 : 1;
    p->vel   = v*fast[p->row<countof(fast) ? p->row : countof(fast)-1];
    p->state = PAN_FLING;
}

enum : i32 { PAGE_DOWN, PAGE_MOVE, PAGE_UP, PAGE_CANCEL, PAGE_WHEEL };

// The finger did what (PAGE_*), at x, y in the canvas's pixels. A wheel,
// of a mouse, turned by y.
static void pagetouch(Gui *g, i32 what, i32 id, f64 x, f64 y, f64 t)
{
    Pan *p = &g->page->pan;
    switch (what) {
    case PAGE_DOWN:   pandown(g, id, x, y, t); break;
    case PAGE_MOVE:   panmove(g, id, x, y, t); break;
    case PAGE_UP:     panup(g, id, t, 0);      break;
    case PAGE_CANCEL: panup(g, id, t, 1);      break;
    case PAGE_WHEEL:
        if (p->state == PAN_IDLE) {
            panscroll(g, y);
            p->raw = p->over = 0;
            gui_input(g, INPUT_WHEEL);
        }
        break;
    }
}

// A long press: what lies there, for the page to offer: the message, the
// block of it, the link.
static void pagepress(Gui *g, TextArea *ta)
{
    Page *p = g->page;
    if (!p->held) {
        return;
    }
    p->held = 0;
    View   *v   = ta->v;
    TextHit hit = texthit(g, ta, p->heldat);
    if (!hit.hit) {
        return;
    }
    i32      i     = hit.at.msg;
    ViewMsg *m     = &v->msgs[i];
    Doc     *d     = msgdoc(v, i);
    i32      k     = hit.body && !m->lines ? blockat(d, hit.at.off) : -1;
    Arena    a     = g->frame;
    Str      block = k>=0 ? copyblock(v, &a, i, k) : Str{};
    selbegin(v, {i, 0}, SEL_CHAR);
    selextend(v, {i, (i32)m->text.len});
    Str whole = copysel(v, &a, COPY_TEXT);
    v->sel = {};
    if (!trim(whole).len && m->tool && m->tool->qs.len) {
        // Questions that wait are in their form alone
        Buf q(&a, 1<<14);
        for (iz n = 0; n < m->tool->qs.len; n++) {
            ViewQuestion *e = &m->tool->qs[n];
            print(&q, n ? Str("\n\n") : Str{});
            print(&q, e->text);
            for (iz o = 0; o < e->opts.len; o++) {
                print(&q, "\n- ");
                print(&q, e->opts[o].label);
                print(&q, e->opts[o].desc.len ? Str(": ") : Str{});
                print(&q, e->opts[o].desc);
            }
        }
        whole = finish(&q);
    }
    if (!trim(whole).len) {
        return;
    }

    Buf     b(&a, 1<<12);
    JsonOut w = {&b};
    pagemsg(&w, "press");
    putintkey(&w, "x", (i64)(p->heldat.x/g->scale));
    putintkey(&w, "y", (i64)(p->heldat.y/g->scale));
    putkey(&w, "text");
    putstr(&w, whole);
    if (m->md) {
        putkey(&w, "markdown");
        putstr(&w, m->text);
    }
    if (k >= 0) {
        DocBlock *e = &d->blocks[k];
        putkey(&w, "block");
        putstr(&w, block);
        putintkey(&w, "code", e->type==DOC_CODE);
        if (e->type==DOC_CODE && e->chart && e->closed) {
            putkey(&w, "chart");
            putobject(&w);
            putintkey(&w, "msg", i);
            putintkey(&w, "block", k);
            putintkey(&w, "diagram", e->chart==CHL_MERMAID);
            putintkey(&w, "source", chartsrcon(v, i, e));
            putend(&w);
        }
        Str link = doclinkat(d, hit.at.off);
        if (link.len) {
            putkey(&w, "link");
            putstr(&w, link);
        }
    }
    pagesend(g, &w);
}


// The page

// The style's sizes for fingers, over the program's own, which gui_scale
// sets afresh.
static void pagestyle(Gui *g)
{
    f32         sc = g->scale;
    ImGuiStyle &st = ImGui::GetStyle();
    st.ScrollbarSize     = (f32)(i32)(4*sc);
    st.TouchExtraPadding = v2(6*sc, 6*sc);
    st.WindowBorderSize  = 0;
    st.FrameRounding     = (f32)(i32)(8*sc);
    st.FramePadding      = v2((f32)(i32)(11*sc), (f32)(i32)(9*sc));
    st.ItemSpacing       = v2((f32)(i32)(8*sc), (f32)(i32)(9*sc));
}

// The canvas has another size: the keyboard came, or the phone was
// turned. As the keyboard comes and goes the messages' lower edge stays,
// as what was read last lies there.
static void pagesize(Gui *g, PageSize to)
{
    Page        *p   = g->page;
    PageSize     was = p->size;
    ImGuiWindow *w   = g->sess->win;
    p->size = to;
    if (to.scale != was.scale) {
        gui_scale(g, to.scale);
        pagestyle(g);
    } else if (to.w==was.w && to.h!=was.h && w && !g->sess->stick) {
        f32 y = w->ScrollTarget.y<FLT_MAX ? w->ScrollTarget.y : w->Scroll.y;
        y += was.h - to.h;
        ImGui::SetScrollY(w, y>0 ? y : 0);
    }
    gui_force(g);
}

// Sets one up for the session sid, whose log has as many bytes as about
// to come. Null if there isn't the memory. Regions are as large here as
// they will be used, since a browser gives a page all that it asks for at
// once. Those of the session have room for a log of many small steps, and
// for what comes while it is open. If one was too small all the same, the
// script starts anew with all of them twice as large, and says how often
// it had to (more). It counts their sizes too (core.js).
static Gui *pageopen(Os *os, PageHost host, PageSize size, Str sid, iz bytes, i32 more)
{
    static_assert(sizeof(Gui) < 1<<20);
    iz      mb = (iz)1 << 20;
    more = more<0 ? 0 : more>4 ? 4 : more;
    Region *r[] = {
        os_reserve(os, 10*mb),               // what stays
        os_reserve(os, 8*mb),                // a frame's
        os_reserve(os, 32*mb),               // the layouts, and past 6 MiB of
                                             // them what a formula takes
        os_reserve(os, mb),                  // a command
        os_reserve(os, (4*mb + bytes*3/2) << more),  // the session: its texts,
        os_reserve(os, (3*mb + bytes) << more),      // its rows
        os_reserve(os, (4*mb + bytes) << more),      // and the rest
    };
    for (iz i = 0; i < countof(r); i++) {
        if (!r[i]) {
            return 0;
        }
    }
    Arena perm = newarena(r[0]);
    Gui  *g    = alloc<Gui>(&perm);
    g->perm      = perm;
    g->os        = os;
    g->started   = os_ticks(os);
    g->logfd     = -1;
    g->memlogfd  = -1;
    g->guilock   = -1;
    g->scrollto  = -1;
    g->reveal    = -1;
    g->second    = g->started;
    g->zoom      = 1;
    g->fontbase  = FONT_BASE;
    g->frame     = newarena(r[1]);
    g->framebase = g->frame.beg;
    g->vcache    = newviewcache(&g->perm, r[2], 6*mb);
    g->cmdr      = r[3];
    g->sched     = newsched(g->started, 2000);  // the display sets the pace
    Page *p = g->page = alloc<Page>(&g->perm);
    p->host = host;
    p->size = size;

    static Str const caps[] = {"queue", "call.stop", "background", "pause"};
    GuiHost *h = alloc<GuiHost>(&g->perm);
    h->kind  = GH_ENGINE;
    h->caps  = {(Str *)caps, countof(caps), countof(caps)};
    g->hosts = g->main = h;

    GuiSession *s = addsess(g, h, sid);
    View       *v = newview(&g->perm, g->vcache, r[4], r[5], r[6]);
    v->loose    = 1;  // live records skip numbers, as some aren't for a phone
    v->norewind = 1;
    s->view = g->nosession.view = g->view = v;
    g->sess = s;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.UserData    = g;
    io.IniFilename = 0;
    io.LogFilename = 0;
    io.ConfigErrorRecoveryEnableAssert = 0;
    g->ime       = alloc<Preedit>(&g->perm);
    g->basestyle = ImGui::GetStyle();
    applytheme(g);
    loadfonts(g);
    gui_scale(g, size.scale);
    pagestyle(g);
    return g;
}

// Records of the session, whole lines, in the order they came. What the
// log has is drawn at once, and what streams a few times a second, as in
// the window.
static void pagerecords(Gui *g, Arena scratch, Str lines)
{
    View *v     = g->view;
    b32   shows = 0;
    i64   seq   = v->lastseq;
    while (lines.len) {
        Cut c = cut(lines, '\n');
        shows |= c.head.len && viewapply(v, scratch, c.head);
        lines  = c.tail;
    }
    i64 now = os_ticks(g->os);
    i64 due = g->lastcontent + STREAM_PERIOD;
    if (shows && (v->lastseq!=seq || due<=now)) {
        g->lastcontent = now;
        scheddirty(&g->sched);
    } else if (shows) {
        schedat(&g->sched, due, DUE_STREAM);
    }
}

// The last command is the user's answer to the ask req.
static void pageanswered(Gui *g, Str req)
{
    Page *p = g->page;
    p->sentreq = clone(&g->perm, req);
    p->sentid  = g->nextid;
    p->errreq  = {};
    p->topseen = 1;
    g->sess->stick = 1;  // to what comes of it
    scheddirty(&g->sched);
}

// The user's answer to an ask, to be sent.
static void pageanswer(Gui *g, Str req, Str decision, Str note)
{
    if (!(g->page->sentreq == req)) {
        guianswer(g, g->sess, req, decision, note);
        pageanswered(g, req);
    }
}

// The place the user was at, once its records are there.
static void pagegoto(Gui *g, Json *j)
{
    View *v   = g->view;
    i64   seq = jsonint(jsonget(j, "seq"), 0);
    iz    nth = (iz)jsonint(jsonget(j, "nth"), 0);
    for (iz i = 0; seq && i < v->msgs.len; i++) {
        if (v->msgs[i].seq != seq) {
            continue;
        }
        i += nth>=0 && i+nth<v->msgs.len && v->msgs[i+nth].seq==seq ? nth : 0;
        i64 off = jsonint(jsonget(j, "off"), 0);
        NavTo *to = &g->navto;
        to->sess   = g->sess;
        to->view   = v;
        to->an.msg = (i32)i;
        to->an.off = off<0 || off>v->msgs[i].text.len ? 0 : (i32)off;
        to->an.dy  = jsonfloat(jsonget(j, "dy"), 0) * g->scale;
        g->sess->stick = 0;
        break;
    }
}

// The script's words (above), one object at a time.
static void pagemessage(Gui *g, Arena scratch, Str json)
{
    Page *p = g->page;
    Json *j = jsonparse(&scratch, json).root;
    if (jsonint(jsonget(j, "all"), 0)) {
        p->all = 1;
    }
    if (jsonint(jsonget(j, "latest"), 0)) {
        g->sess->stick = p->totop = 1;
        p->pan.state   = PAN_IDLE;
        p->pan.over    = p->pan.raw = 0;
    }
    Json *brief = jsonget(j, "brief");
    if (brief->type == JSON_NUMBER) {
        setsessionbrief(g, 0, jsonint(brief, 0) != 0);
    }
    Json *place = jsonget(j, "place");
    if (place->type == JSON_OBJECT) {
        pagegoto(g, place);
    }
    Json *field = jsonget(j, "field");
    if (field->type == JSON_OBJECT) {
        p->field    = (u32)jsonint(jsonget(field, "key"), 0);
        p->typed    = clone(&g->perm, jsonstr(jsonget(field, "text")));
        p->typedset = 1;
    }
    Json *answer = jsonget(j, "answer");
    if (answer->type == JSON_OBJECT) {
        pageanswer(g, jsonstr(jsonget(answer, "req")), jsonstr(jsonget(answer, "decision")),
                   trim(jsonstr(jsonget(answer, "note"))));
    }
    Json *done = jsonget(j, "done");
    if (done->type == JSON_OBJECT) {
        i64 id  = jsonint(jsonget(done, "id"), 0);
        Str err = jsonstr(jsonget(done, "err"));
        if (err.len && id==p->sentid) {
            p->errreq  = p->sentreq;
            p->err     = clone(&g->perm, err);
            p->sentreq = {};
        }
        if (err.len && g->sess->qform) {
            g->sess->qform->sent = 0;
        }
        View *v = g->view;
        for (iz i = err.len ? v->msgs.len-1 : -1; i>=0 && i>=v->msgs.len-256; i--) {
            if (v->msgs[i].role==VIEW_TOOL && v->msgs[i].tool->status==VTOOL_RUNNING) {
                v->msgs[i].tool->stopasked = 0;  // its Stop, once more
            }
        }
        g->sess->unqueue = 0;
    }
    Json *source = jsonget(j, "source");
    if (source->type == JSON_OBJECT) {
        View *v = g->view;
        iz    i = (iz)jsonint(jsonget(source, "msg"), -1);
        iz    k = (iz)jsonint(jsonget(source, "block"), -1);
        Doc  *d = i>=0 && i<v->msgs.len ? msgdoc(v, (i32)i) : 0;
        if (d && k>=0 && k<d->blocks.len && d->blocks[k].chart) {
            chartsrcset(v, (i32)i, &d->blocks[k], jsonint(jsonget(source, "on"), 0) != 0);
        }
    }
    Json *look = jsonget(j, "look");
    if (look->type == JSON_OBJECT) {
        f64 text = jsonfloat(jsonget(look, "text"), 1);
        text = text>=0.5 && text<=3 ? text : 1;
        gui_systheme(g, jsonint(jsonget(look, "dark"), 1) != 0);
        g->fontdirty |= g->zoom != (f32)text;
        g->zoom       = (f32)text;
        b32 nowrap = !jsonint(jsonget(look, "wrap"), 0);
        for (iz i = 0; nowrap!=g->measure.nowrap && i < g->view->msgs.len; i++) {
            g->view->msgs[i].layoutw = -1;
        }
        g->measure.nowrap = nowrap;
    }
    gui_force(g);
}

static void pagewindow(Gui *g)
{
    f32             sc = g->scale;
    ImGuiViewportP *vp = (ImGuiViewportP *)ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(2*sc, 4*sc));
    ImGui::Begin("Transcript", 0,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    drawmessages(g);
    ImGui::End();
}

// One frame, as gui_frame draws the window's.
static void pageframe(Gui *g)
{
    Page  *p = g->page;
    Sched *s = &g->sched;
    if (!schedbegin(s)) {
        return;
    }
    g->frame.beg = g->framebase;
    g->cause     = 0;
    g->fonts.gen++;
    if (g->fontdirty) {
        fontsize(g);
        pagestyle(g);
    }
    cachereset(g->vcache, 0);
    imgreap(g);  // before this frame lists the textures
    os_guinewframe(g->os);
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize             = v2(p->size.w, p->size.h);
    io.DisplayFramebufferScale = v2(1, 1);
    io.DeltaTime = p->last && s->now>p->last ? (f32)(s->now - p->last)/1e6f : 1/60.f;
    p->last = s->now;
    ImGui::NewFrame();
    pagewindow(g);
    inlinepump(g);
    ImGui::Render();

    u32 busy = uiscan();
    g->layoutstreak = busy&BUSY_LAYOUT ? g->layoutstreak+1 : 0;
    if (g->layoutstreak > 4) {
        busy &= ~(u32)BUSY_LAYOUT;  // as in gui_frame
    }
    busy |= g->img.dying ? (u32)BUSY_TEX : 0;
    u64   sum = drawhash(ImGui::GetDrawData(), g->lists, &g->nlists, countof(g->lists),
                         &g->header);
    Frame f   = schedend(s, sum, busy);
    os_guipresent(g->os, f.present, g->pal->clear);
    g->total.frames++;
    pagestate(g);
    pageplace(g);
    pagesides(g);
}

// One turn of the page's loop, at each of the display's frames that it
// asked for: how many ms until the next, 0 for the display's next one, or
// -1 for none until something happens.
static f64 pagetick(Gui *g)
{
    Page  *p   = g->page;
    Sched *s   = &g->sched;
    f64    now = (f64)os_ticks(g->os)/1000;
    if (!p->all) {
        return -1;
    }
    if (panstep(g, now)) {
        scheddirty(s);
    }
    g->overscroll = (f32)p->pan.over;
    s->now    = os_ticks(g->os);
    g->cause |= g->woke;
    g->woke   = 0;
    if (scheddue(s)) {
        pageframe(g);
        // A tap is a press and a release, which ImGui takes in a frame
        // each: both now
        for (i32 i = 0; i<4 && GImGui->InputEventsQueue.Size; i++) {
            s->now = os_ticks(g->os);
            pageframe(g);
        }
    }
    s->now = os_ticks(g->os);
    i64 us   = schedtimeout(s);
    f64 wait = us<0 ? -1 : (f64)us/1000;
    f64 due  = pandue(&p->pan, (f64)s->now/1000);
    return due<0 ? wait : wait<0 || due<wait ? due : wait;
}
