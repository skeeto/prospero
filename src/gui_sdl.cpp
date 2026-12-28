// GUI platform for macOS and Linux: SDL3 and OpenGL 3
// Included by main_posix.cpp after the core when PROSPERO_GUI is set, so
// it implements the GUI's os_* functions directly.
//
// Wakes from other threads are coalesced with an atomic flag: a producer
// pushes a wake event only when the flag was clear, and the loop clears
// it before draining, so every record posted after a drain began gets a
// wake of its own.
//
// macOS resizes a window in a modal loop that SDL_WaitEvent does not
// return from. SDL reports it through an event watch with expose events
// (data1 1) at 60 Hz, and the watch draws frames from there, and drains
// the mailbox, so streaming continues during the drag. GL functions are
// looked up through SDL rather than linked, so that one Linux binary
// still starts without display libraries.
//
// SIGINT and SIGTERM (Ctrl+C in a terminal, a logout) ask to close the
// window, as quitting from the Dock does. main blocks them before any
// thread starts, and one thread takes them with sigwait and pushes a
// quit event, which wakes the loop: SDL's own handlers only set a flag
// for the next event pump, which an idle loop never runs.
//
// The window may go while the program runs on (os_guished), keeping
// SDL and its event loop for wakes and a tray icon (macOS: the menu
// bar; Linux: a status notifier, through appindicator loaded at run
// time, or none), whose menu picks arrive as events of our own; a window
// comes back through os_guiopen. While only the icon is left, the app
// has no Dock icon on macOS (an accessory app). AppKit's reopen (the
// Dock's icon clicked, or the app launched again through Launch
// Services) comes as the tray's Open, by a method added at run time to
// SDL's app delegate, so that it brings a shed window back too. SDL
// waits for events on a window, and with none it polls instead, every
// millisecond (3-4% of a core): a hidden window stands in while shed.
//
// Desktop notifications: on macOS UserNotifications, through the
// Objective-C runtime, which serves only the app bundle; on Linux the
// desktop's org.freedesktop.Notifications, from a thread with a D-Bus
// connection of its own (libdbus, through dbusload's table). Their
// clicks and refusals come back as events of our own (toastevent).
//
// SDL reports the system's theme (macOS: the app's effective appearance;
// Linux: the desktop portal's color-scheme, unknown without one, taken
// as dark) and its changes as events. On macOS the window's frame takes
// the theme in effect through its NSWindow's appearance, set through
// the Objective-C runtime; elsewhere the window manager draws it. On
// Linux, SDL reads the portal's signal only when its event loop runs,
// and an idle loop waits on the display connection alone, so a thread
// of ours watches for the signal on a D-Bus connection of its own
// (libdbus, loaded as SDL loads it: dbusload) and brings the change in
// at once. Ours also reads the scheme before the window opens, as SDL
// takes the portal's "no preference" as unknown, which is GNOME's
// default style, a light one (portaltheme).
//
// The window opens where it was last, its client area's place and size
// fitted to the displays as they are (place.cpp), the title bar counted
// above it where SDL knows its height; under Wayland, where a window
// never knows its place, only its size. Moves, resizes, maximizing,
// restoring and full screen go to the core (gui_placed), which saves
// them. On macOS a window can fill its display without being zoomed
// (Fill, tiling), which counts as maximized; and zooming toggles, so a
// window opened maximized from a box that fills its display already
// starts from a smaller one, else AppKit would take it as zoomed and
// shrink it.
//
// Scrolling: macOS trackpads' momentum (the scroll that goes on after a
// flick), which SDL turns off unless asked, comes as more wheel events,
// each input like any other, so frames end as they stop. Neither X11
// nor Wayland has momentum: libinput leaves kinetic scrolling to the
// toolkit, and SDL ignores Wayland's axis source and stop events, which
// would tell a finger's lift, so none is made here.
//
// This is free and unencumbered software released into the public domain.

#include <dlfcn.h>
#include <sys/statvfs.h>
#include <unistd.h>
#if defined(__linux__) && defined(__aarch64__)
#  include <sys/auxv.h>
#endif
#ifdef __APPLE__
#  include <sys/sysctl.h>
#endif

#ifdef __APPLE__
// The Objective-C runtime and AppKit's appearance names, declared by
// hand: enough to set a window's appearance (macOS 10.14+) from C++.
extern "C" void *objc_getClass(char const *);
extern "C" void *sel_registerName(char const *);
extern "C" void  objc_msgSend();
extern "C" void *NSAppearanceNameAqua;      // NSString *
extern "C" void *NSAppearanceNameDarkAqua;

// Whether the window's view takes the click that activates it, as the
// click-through hint makes SDL answer AppKit.
static b32 firstmouse(SDL_Window *w)
{
    SDL_PropertiesID props = SDL_GetWindowProperties(w);
    void *win = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    if (!win) {
        return 0;
    }
    using Get  = void *(*)(void *, void *);
    using Test = bool (*)(void *, void *, void *);
    void *view = ((Get)(void *)objc_msgSend)(win, sel_registerName("contentView"));
    return view && ((Test)(void *)objc_msgSend)(view, sel_registerName("acceptsFirstMouse:"), 0);
}

extern "C" void *objc_autoreleasePoolPush();
extern "C" void  objc_autoreleasePoolPop(void *);

// No window restoration, which the window's own saved place makes moot:
// after a crash AppKit would otherwise hold the launch at a modal "reopen
// its windows?" alert, before any window shows. Registered defaults, so
// the user's own settings are untouched. Before SDL_Init, which finishes
// the launch.
static void nopersist()
{
    using Get  = void *(*)(void *, void *);
    using Cstr = void *(*)(void *, void *, char const *);
    using Bool = void *(*)(void *, void *, bool);
    using Two  = void *(*)(void *, void *, void *, void *);
    using Set  = void  (*)(void *, void *, void *);
    void *pool = objc_autoreleasePoolPush();
    Cstr  str  = (Cstr)(void *)objc_msgSend;
    void *nstr = objc_getClass("NSString");
    void *no   = ((Bool)(void *)objc_msgSend)(objc_getClass("NSNumber"),
                                              sel_registerName("numberWithBool:"), false);
    void *yes  = ((Bool)(void *)objc_msgSend)(objc_getClass("NSNumber"),
                                              sel_registerName("numberWithBool:"), true);
    void *keys[] = {
        str(nstr, sel_registerName("stringWithUTF8String:"), "ApplePersistenceIgnoreState"),
        str(nstr, sel_registerName("stringWithUTF8String:"), "NSQuitAlwaysKeepsWindows"),
    };
    void *ka   = ((Two)(void *)objc_msgSend)(objc_getClass("NSArray"),
                                             sel_registerName("arrayWithObjects:count:"),
                                             keys, (void *)(uz)2);
    void *vals[] = {yes, no};
    void *va   = ((Two)(void *)objc_msgSend)(objc_getClass("NSArray"),
                                             sel_registerName("arrayWithObjects:count:"),
                                             vals, (void *)(uz)2);
    void *dict = ((Two)(void *)objc_msgSend)(objc_getClass("NSDictionary"),
                                             sel_registerName("dictionaryWithObjects:forKeys:"),
                                             va, ka);
    void *defs = ((Get)(void *)objc_msgSend)(objc_getClass("NSUserDefaults"),
                                             sel_registerName("standardUserDefaults"));
    if (yes && no && keys[0] && keys[1] && dict && defs) {
        ((Set)(void *)objc_msgSend)(defs, sel_registerName("registerDefaults:"), dict);
    }
    objc_autoreleasePoolPop(pool);
}
#endif

using GlViewport   = void (*)(i32, i32, i32, i32);
using GlClearColor = void (*)(f32, f32, f32, f32);
using GlClear      = void (*)(u32);
using GlReadPixels = void (*)(i32, i32, i32, i32, u32, u32, void *);

struct GuiSdl;

enum : i32 {
    FILL_SLACK = 16,  // points between a filling window's edge and its display's
};

// imgui_impl_sdl3.cpp's, which it leaves out of its header
ImGuiKey ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_Keycode, SDL_Scancode);

struct TrayItem {
    GuiSdl *p;
    i32     item;  // TRAY_*
};

struct GuiSdl {
    Gui          *gui;
    SDL_Window   *window;      // null while shed (os_guished)
    SDL_Window   *waiter;      // hidden, while shed: SDL waits on it
    SDL_GLContext gl;
    b32           gles;        // gl is OpenGL ES 3.0, not 3.2 core
    i32           keysc[ImGuiKey_NamedKey_COUNT];  // each key's scancode,
                                                   // as last pressed
    f32           repdelay;    // the OS's key repeat (keyrepeat): seconds
    f32           repgap;      // to the first repeat, and between repeats
    i32           repsc;       // Linux: the key last pressed, by scancode,
    i32           repn;        // its repeats so far, and its latest
    u64           replast;     // event's timestamp (ns)
    SDL_Tray     *tray;
    TrayItem      items[3];
    u32           wakeevent;
    u32           trayevent;   // a tray menu pick: code is the TRAY_* item
    u32           toastevent;  // a toast's click, code its id, or its
                               // refusal, data1 why (a literal)
    u32           awakeevent;  // the system could not be held awake,
                               // data1 why (a literal)
    i32           wakeflag;    // atomic: a wake event is queued
    b32           inwatch;     // drawing from the event watch
    i32           framedark;   // the frame's theme: -1 unset, 0 light, 1 dark
    i32           drivetheme;  // the checklist's system theme: 1 light,
                               // 2 dark, 0 the real one
    i32           portal;      // atomic: the portal's latest, as drivetheme,
                               // 0 if it said nothing yet (Linux)
    WinBox        normal;      // the window when last neither maximized,
                               // minimized nor full screen
    b32           max;         // maximized when last not full screen
    DropLoad      dragload;    // what a drag over the window holds, as
                               // far as known: macOS reads its pasteboard
                               // as it enters (macdragload); Linux's
                               // drags never say (DRAGLOAD_UNKNOWN)
    GlViewport    glviewport;
    GlClearColor  glclearcolor;
    GlClear       glclear;
    GlReadPixels  glreadpixels;
};

static void os_wake(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (p && !__atomic_exchange_n(&p->wakeflag, 1, __ATOMIC_ACQ_REL)) {
        SDL_Event e = {};
        e.type = p->wakeevent;
        SDL_PushEvent(&e);
    }
}

static void sigthread(void *)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    for (;;) {
        int sig = 0;
        if (!sigwait(&set, &sig)) {
            SDL_Event e = {};
            e.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&e);
        }
    }
}

// Whether the system prefers dark, or the checklist pretends it does.
static b32 sysdark(GuiSdl *p)
{
    i32 portal = __atomic_load_n(&p->portal, __ATOMIC_ACQUIRE);
    if (p->drivetheme) {
        return p->drivetheme == 2;
    } else if (portal) {
        return portal == 2;
    }
    return SDL_GetSystemTheme() != SDL_SYSTEM_THEME_LIGHT;
}

#ifdef __linux__
// libdbus, loaded as SDL loads it (dlopen: NEEDED and the glibc floor
// stay as they are), as much as our own D-Bus clients need: the portal
// watch, ShowItems, notifications and keep_awake, each a thread with a
// private connection of its own. Loaded once, on the GUI's thread, by
// whichever of them starts first, before it starts its thread, which
// is how the table reaches the others' threads. Null if libdbus or any
// of these is missing, dbuswhy saying which.
struct Dbus {
    void *(*get)(i32 bus, void *err);  // dbus_bus_get_private
    void  (*exitondisc)(void *conn, u32 exit);
    void  (*shut)(void *conn);         // dbus_connection_close
    void  (*connunref)(void *conn);
    void  (*match)(void *conn, char const *rule, void *err);
    u32   (*read)(void *conn, i32 ms);  // dbus_connection_read_write
    void *(*pop)(void *conn);
    void  (*flush)(void *conn);
    u32   (*fd)(void *conn, i32 *fd);
    u32   (*send)(void *conn, void *msg, u32 *serial);
    void *(*callw)(void *conn, void *msg, i32 ms, void *err);
    void *(*newcall)(char const *dest, char const *path, char const *iface,
                     char const *method);
    u32   (*issignal)(void *msg, char const *iface, char const *name);
    void  (*unref)(void *msg);         // dbus_message_unref
    u32   (*iterinit)(void *msg, void *it);
    u32   (*iternext)(void *it);
    i32   (*itertype)(void *it);
    void  (*itersub)(void *it, void *sub);
    void  (*iterget)(void *it, void *value);
    void  (*args)(void *msg, void *it);  // dbus_message_iter_init_append
    u32   (*nest)(void *it, i32 type, char const *sig, void *sub);
    u32   (*unnest)(void *it, void *sub);
    u32   (*put)(void *it, i32 type, void const *value);
};
static Dbus *dbus;
static Str   dbuswhy;
static b32   dbustried;

struct DbusIter {
    void *opaque[16];  // a DBusMessageIter, 72 bytes on 64-bit hosts
};

static Dbus *dbusload(Arena *perm)
{
    if (dbustried) {
        return dbus;
    }
    dbustried = 1;
    void *h = dlopen("libdbus-1.so.3", RTLD_NOW|RTLD_LOCAL);
    if (!h) {
        dbuswhy = "libdbus is not installed";
        return 0;
    }
    Dbus *d = alloc<Dbus>(perm);
    u32 (*threadsinit)() = 0;
    struct {
        void       *slot;
        char const *name;
    } syms[] = {
        {&threadsinit,   "dbus_threads_init_default"},
        {&d->get,        "dbus_bus_get_private"},
        {&d->exitondisc, "dbus_connection_set_exit_on_disconnect"},
        {&d->shut,       "dbus_connection_close"},
        {&d->connunref,  "dbus_connection_unref"},
        {&d->match,      "dbus_bus_add_match"},
        {&d->read,       "dbus_connection_read_write"},
        {&d->pop,        "dbus_connection_pop_message"},
        {&d->flush,      "dbus_connection_flush"},
        {&d->fd,         "dbus_connection_get_unix_fd"},
        {&d->send,       "dbus_connection_send"},
        {&d->callw,      "dbus_connection_send_with_reply_and_block"},
        {&d->newcall,    "dbus_message_new_method_call"},
        {&d->issignal,   "dbus_message_is_signal"},
        {&d->unref,      "dbus_message_unref"},
        {&d->iterinit,   "dbus_message_iter_init"},
        {&d->iternext,   "dbus_message_iter_next"},
        {&d->itertype,   "dbus_message_iter_get_arg_type"},
        {&d->itersub,    "dbus_message_iter_recurse"},
        {&d->iterget,    "dbus_message_iter_get_basic"},
        {&d->args,       "dbus_message_iter_init_append"},
        {&d->nest,       "dbus_message_iter_open_container"},
        {&d->unnest,     "dbus_message_iter_close_container"},
        {&d->put,        "dbus_message_iter_append_basic"},
    };
    for (i32 i = 0; i < countof(syms); i++) {
        void *f = dlsym(h, syms[i].name);
        if (!f) {
            dbuswhy = concat(perm, "libdbus lacks ", inistr(syms[i].name));
            return 0;
        }
        __builtin_memcpy(syms[i].slot, &f, sizeof(f));  // into a function pointer
    }
    if (!threadsinit()) {
        dbuswhy = "libdbus cannot be used from threads";
        return 0;
    }
    dbus = d;
    return d;
}

// A private connection to the session bus (0) or the system bus (1),
// whose going away is no reason to exit, else null.
static void *dbusconn(i32 bus)
{
    void *conn = dbus->get(bus, 0);
    if (conn) {
        dbus->exitondisc(conn, 0);
    }
    return conn;
}

static void dbusshut(void *conn)
{
    if (conn) {
        dbus->shut(conn);
        dbus->connunref(conn);
    }
}

// The color-scheme of a SettingChanged signal: 1 dark, 2 light, 0 no
// preference, or -1 if it is not that setting.
static i32 portalscheme(void *msg)
{
    static char const *const want[] = {"org.freedesktop.appearance", "color-scheme"};
    DbusIter it = {};
    if (!dbus->iterinit(msg, &it)) {
        return -1;
    }
    for (i32 i = 0; i < 2; i++) {
        char const *s = 0;
        if (dbus->itertype(&it) != 's') {
            return -1;
        }
        dbus->iterget(&it, &s);
        if (!s || __builtin_strcmp(s, want[i]) || !dbus->iternext(&it)) {
            return -1;
        }
    }
    DbusIter v = {};
    if (dbus->itertype(&it) != 'v') {
        return -1;
    }
    dbus->itersub(&it, &v);
    u32 scheme = 0;
    if (dbus->itertype(&v) != 'u') {
        return -1;
    }
    dbus->iterget(&v, &scheme);
    return (i32)scheme;
}

// The color-scheme the portal holds now, as portalscheme gives it: Read,
// as SDL reads it at its start (ReadOne is newer), which wraps the value
// in two variants, where ReadOne wraps it in one.
static i32 portalread(void *conn)
{
    void *m = dbus->newcall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                            "org.freedesktop.portal.Settings", "Read");
    if (!m) {
        return -1;
    }
    char const *ns  = "org.freedesktop.appearance";
    char const *key = "color-scheme";
    DbusIter    it  = {};
    dbus->args(m, &it);
    b32   ok = dbus->put(&it, 's', &ns) && dbus->put(&it, 's', &key);
    void *r  = ok ? dbus->callw(conn, m, 300, 0) : 0;  // SDL's own wait
    dbus->unref(m);
    if (!r) {
        return -1;  // no portal, or none that answers
    }
    i32      scheme = -1;
    DbusIter v[3]   = {};
    i32      depth  = 0;
    if (dbus->iterinit(r, &v[0])) {
        for (; depth<2 && dbus->itertype(&v[depth])=='v'; depth++) {
            dbus->itersub(&v[depth], &v[depth+1]);
        }
        if (dbus->itertype(&v[depth]) == 'u') {
            u32 u = 0;
            dbus->iterget(&v[depth], &u);
            scheme = (i32)u;
        }
    }
    dbus->unref(r);
    return scheme;
}

// GuiSdl's portal from the portal's color-scheme: 1 (prefers dark) is
// dark, and 2 (prefers light) and 0 (no preference) are light, as
// GNOME's default style is light and is 0 to the portal. Else 0, as if
// it said nothing, which leaves it to SDL (unknown, taken as dark).
static i32 portaltheme(i32 scheme)
{
    switch (scheme) {
    case 0:
    case 2:  return 1;
    case 1:  return 2;
    default: return 0;
    }
}

struct PortalWatch {
    GuiSdl *p;
    void   *conn;
};

static void portalthread(void *arg)
{
    // What came in with portalwatch's Read is queued already, and read
    // blocks on the socket alone: pop first, then wait for more.
    PortalWatch *w = (PortalWatch *)arg;
    do {
        for (void *m; (m = dbus->pop(w->conn));) {
            i32 theme = 0;
            if (dbus->issignal(m, "org.freedesktop.portal.Settings", "SettingChanged")) {
                theme = portaltheme(portalscheme(m));
            }
            dbus->unref(m);
            if (theme) {
                __atomic_store_n(&w->p->portal, theme, __ATOMIC_RELEASE);
                SDL_Event e = {};
                e.type = SDL_EVENT_SYSTEM_THEME_CHANGED;
                e.common.timestamp = SDL_GetTicksNS();
                SDL_PushEvent(&e);
            }
        }
    } while (dbus->read(w->conn, -1));
}

// Start the portal watch, if libdbus is there to watch with: on the GUI's
// thread, before the window opens, so that the scheme read here is the
// one it opens in (SDL's own read takes no preference as unknown). The
// match goes first, so a change from here on reaches the thread.
static void portalwatch(Os *os, Arena *perm, GuiSdl *p)
{
    void *conn = dbusload(perm) ? dbusconn(0) : 0;
    if (!conn) {
        return;  // no session bus: no portal to follow
    }
    dbus->match(conn, "type='signal',interface='org.freedesktop.portal.Settings',"
                      "member='SettingChanged',arg0='org.freedesktop.appearance',"
                      "arg1='color-scheme'", 0);
    dbus->flush(conn);
    p->portal = portaltheme(portalread(conn));  // no thread yet
    PortalWatch *w = alloc<PortalWatch>(perm);
    w->p    = p;
    w->conn = conn;
    os_thread(os, portalthread, w);
}
#endif

static f32 contentscale(SDL_Window *w)
{
    f32 s = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(w));
    return s>0 ? s : 1;
}

static void takewake(GuiSdl *p)
{
    if (__atomic_exchange_n(&p->wakeflag, 0, __ATOMIC_ACQ_REL)) {
        gui_wake(p->gui);
    }
}

// Runs on whatever thread pushed an event: only exposes, which SDL
// sends from the main thread, are handled here.
static bool SDLCALL sdlwatch(void *ud, SDL_Event *e)
{
    GuiSdl *p = (GuiSdl *)ud;
    if (e->type==SDL_EVENT_WINDOW_EXPOSED && e->window.data1==1 && !p->inwatch) {
        p->inwatch = 1;
        gui_modal(p->gui, 1);
        takewake(p);
        gui_force(p->gui);
        gui_frame(p->gui);
        gui_modal(p->gui, 0);
        p->inwatch = 0;
    }
    return 1;
}

static b32 sdlwindow(Os *, Gui *, GuiSdl *, Arena, Str title);
static void keyrepeat(GuiSdl *, SDL_KeyboardEvent *);

// Whether windows are Wayland's, whose compositor places them, so that
// a window knows neither where it is nor how to move.
static b32 wayland()
{
    char const *d = SDL_GetCurrentVideoDriver();
    return d && !__builtin_strcmp(d, "wayland");
}

static u32 os_guilimits(Os *)
{
    u32 r = wayland() ? GUI_NOPLACE|GUI_NOSERIAL : 0;
    #ifndef __APPLE__
    r |= GUI_NODRAGLOAD;  // Linux's drags never say what they hold
    #endif
    return r;
}

static i32 os_guidisplays(Os *, WinBox *out, i32 max)
{
    i32            n       = 0;
    i32            count   = 0;
    SDL_DisplayID  primary = SDL_GetPrimaryDisplay();
    SDL_DisplayID *ids     = SDL_GetDisplays(&count);
    for (i32 pass = 0; pass < 2; pass++) {
        for (i32 i = 0; ids && i<count && n<max; i++) {
            SDL_Rect r = {};
            if ((ids[i]==primary) == (pass==0) && SDL_GetDisplayUsableBounds(ids[i], &r)) {
                out[n++] = {r.x, r.y, r.w, r.h};
            }
        }
    }
    SDL_free(ids);
    return n;
}

// A geometry fitted to the displays as they are now (place.cpp), the
// title bar above the client area title high. Under Wayland only the
// size counts, fitted to the primary display.
static WinGeom fitgeom(Os *os, WinGeom geom, i32 title)
{
    WinBox disp[16];
    i32    n     = os_guidisplays(os, disp, countof(disp));
    WinBox frame = geom.box;
    frame.y -= title;
    frame.h += title;
    if (wayland() && n) {
        frame.x = disp[0].x;
        frame.y = disp[0].y;
        n = 1;
    }
    frame    = placewindow(frame, disp, n);
    geom.box = {frame.x, frame.y + title, frame.w, frame.h - title};
    return geom;
}

// The title bar's height, from the window's borders where SDL knows
// them (macOS; an X11 window manager's only once the window shows),
// else none, the client area's top standing for it.
static i32 titleheight(SDL_Window *w)
{
    i32 top = 0;
    return SDL_GetWindowBordersSize(w, &top, 0, 0, 0) && top>0 ? top : 0;
}

// Whether a client box, the title bar title high above it (roughly, if
// not yet known), fills one of the displays, near enough each edge: as
// macOS's Fill (tiling, or a title bar's double-click) leaves a window,
// never flagged maximized, and as zooming does. Never under Wayland,
// where boxes have no place.
static b32 filling(Os *os, WinBox box, i32 title)
{
    WinBox disp[16];
    i32    n = wayland() ? 0 : os_guidisplays(os, disp, countof(disp));
    title = title>0 ? title : PLACE_TITLE;
    box.y -= title;
    box.h += title;
    for (i32 i = 0; i < n; i++) {
        WinBox d       = disp[i];
        i32    edges[] = {box.x - d.x, box.y - d.y, d.x+d.w - (box.x+box.w),
                          d.y+d.h - (box.y+box.h)};
        b32    near    = 1;
        for (i32 e = 0; e < countof(edges); e++) {
            near &= edges[e]>=-FILL_SLACK && edges[e]<=FILL_SLACK;
        }
        if (near) {
            return 1;
        }
    }
    return 0;
}

// Put the window at a geometry, fitted to the displays. Maximizing on
// macOS toggles (NSWindow zoom:), and a box that fills its display
// already counts as zoomed, so it would go smaller instead: such a box,
// to be maximized, first shrinks by a quarter about its center.
static void sdlplace(Os *os, GuiSdl *p, WinGeom geom)
{
    i32 title = titleheight(p->window);
    geom = fitgeom(os, geom, title);
    if (geom.max && filling(os, geom.box, title)) {
        geom.box.x += geom.box.w/8;
        geom.box.y += geom.box.h/8;
        geom.box.w -= geom.box.w/4;
        geom.box.h -= geom.box.h/4;
    }
    p->normal = geom.box;
    SDL_SetWindowSize(p->window, geom.box.w, geom.box.h);
    if (!wayland()) {
        SDL_SetWindowPosition(p->window, geom.box.x, geom.box.y);
    }
}

// The window moved, resized, was maximized or restored, or went full
// screen or back: the core keeps the latest, which the window opens at
// next time. Filling its display unflagged counts as maximized, the
// normal box the one before.
static void sdlplaced(Os *os, GuiSdl *p)
{
    SDL_WindowFlags f = SDL_GetWindowFlags(p->window);
    if (f & (SDL_WINDOW_MINIMIZED|SDL_WINDOW_HIDDEN)) {
        return;
    }
    if (!(f & SDL_WINDOW_FULLSCREEN)) {
        WinBox b = {};
        SDL_GetWindowPosition(p->window, &b.x, &b.y);
        SDL_GetWindowSize(p->window, &b.w, &b.h);
        p->max = (f & SDL_WINDOW_MAXIMIZED) || filling(os, b, titleheight(p->window));
        if (!p->max) {
            p->normal = b;
        }
    }
    WinGeom geom = {p->normal, p->max, 1, (f & SDL_WINDOW_FULLSCREEN)!=0};
    gui_placed(p->gui, geom);
}

static WinGeom os_guiwhere(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    WinGeom r = {};
    if (p && p->window) {
        SDL_WindowFlags f = SDL_GetWindowFlags(p->window);
        SDL_GetWindowPosition(p->window, &r.box.x, &r.box.y);
        SDL_GetWindowSize(p->window, &r.box.w, &r.box.h);
        r.max  = (f & SDL_WINDOW_MAXIMIZED) != 0;
        r.ok   = 1;
        r.full = (f & SDL_WINDOW_FULLSCREEN) != 0;
    }
    return r;
}

static void os_guiplace(Os *os, WinGeom geom)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window || !geom.ok) {
        return;
    }
    if (SDL_GetWindowFlags(p->window) & SDL_WINDOW_MAXIMIZED) {
        SDL_RestoreWindow(p->window);
    }
    sdlplace(os, p, geom);
    if (geom.max) {
        SDL_MaximizeWindow(p->window);
    }
}

#ifdef __APPLE__
// Whether the app shows in the Dock and the app switcher: not while
// only its menu bar icon is left (an accessory app).
static void dockicon(b32 show)
{
    using Get = void *(*)(void *, void *);
    using Set = void  (*)(void *, void *, i64);
    void *cls = objc_getClass("NSApplication");
    void *app = cls ? ((Get)(void *)objc_msgSend)(cls, sel_registerName("sharedApplication")) : 0;
    if (app) {
        ((Set)(void *)objc_msgSend)(app, sel_registerName("setActivationPolicy:"), show ? 0 : 1);
    }
}

// AppKit asks the app delegate to reopen when the Dock's icon is clicked
// or the app is launched again (Launch Services) while it runs, and SDL
// leaves it unanswered, which would leave a shed window shed. It goes
// as the tray's Open, through the queue: the type of SDL's event for
// that, for the method, which has nowhere else to find it.
static u32 reopenevent;

#if __arm64__
using ObjcBool = bool;
static char const reopentypes[] = "B@:@B";
#else
using ObjcBool = signed char;
static char const reopentypes[] = "c@:@c";
#endif

static b32 macinert;  // checklist windows ignore real input (machandsoff)

static ObjcBool shouldreopen(void *, void *, void *, ObjcBool)
{
    if (macinert) {
        return 0;  // a real click on the Dock's icon, dropped
    }
    SDL_Event e = {};
    e.type      = reopenevent;
    e.user.code = TRAY_OPEN;
    SDL_PushEvent(&e);
    return 0;  // handled: AppKit does nothing more
}

extern "C" void *object_getClass(void *);
extern "C" bool  class_addMethod(void *, void *, void *, char const *);

static void handlereopen(u32 trayevent)
{
    using Get = void *(*)(void *, void *);
    Get   get = (Get)(void *)objc_msgSend;
    void *cls = objc_getClass("NSApplication");
    void *app = cls ? get(cls, sel_registerName("sharedApplication")) : 0;
    void *dlg = app ? get(app, sel_registerName("delegate")) : 0;
    if (dlg) {
        reopenevent = trayevent;
        class_addMethod(object_getClass(dlg),
                        sel_registerName("applicationShouldHandleReopen:hasVisibleWindows:"),
                        (void *)shouldreopen, reopentypes);
    }
}

// Toasts through UserNotifications (macOS 10.14+), which serves only an
// application bundle: a bare binary has none. The center's delegate, a
// class made at run time, shows them while Prospero is in front too,
// which the core decides, and takes their clicks, by their identifier,
// "PID.ID", since every process of the bundle shares the center. As a
// click and a refusal come on threads of their own, so do their events.
//
// Once they are refused the center still takes requests, without error,
// and shows nothing, so a toast is refused here while the latest word of
// the center (mactoastok) is no: the core asks for attention instead.
// Each toast asks again, for the next, so that one turned on in System
// Settings works without a restart.
static u32   mactoastevent;
static void *mactoastcenter;
static i32   mactoastok = 1;  // atomic: the center's latest word

template<typename R, typename... A>
static R objcsend(void *o, char const *sel, A... a)
{
    using F = R (*)(void *, void *, A...);
    return ((F)(void *)objc_msgSend)(o, sel_registerName(sel), a...);
}

extern "C" void *objc_allocateClassPair(void *, char const *, uz);
extern "C" void  objc_registerClassPair(void *);
extern "C" void *objc_getProtocol(char const *);
extern "C" bool  class_addProtocol(void *, void *);

static void mactoastpush(i32 id, char const *why)
{
    SDL_Event e = {};
    e.type       = mactoastevent;
    e.user.code  = id;
    e.user.data1 = (void *)why;
    e.common.timestamp = SDL_GetTicksNS();
    SDL_PushEvent(&e);
}

static void *nsstring(char const *s)
{
    return objcsend<void *>(objc_getClass("NSString"), "stringWithUTF8String:", s);
}

static char const *cstring(void *ns)
{
    return ns ? objcsend<char const *>(ns, "UTF8String") : 0;
}

// An NSString of s by its length, which may hold a NUL, or nil if it
// isn't UTF-8.
static void *nsstringn(Str s)
{
    void *o = objcsend<void *>(objc_getClass("NSString"), "alloc");
    o = objcsend<void *>(o, "initWithBytes:length:encoding:", (void *)s.data, (uz)s.len,
                         (uz)4);  // NSUTF8StringEncoding
    return o ? objcsend<void *>(o, "autorelease") : 0;
}

// The application menu's Settings... (Cmd+,), where macOS users look
// for an app's settings. SDL adds it as "Preferences...", with no action
// and so disabled: here it is renamed as macOS 13 names it, and made to
// post a tray event (TRAY_SETTINGS) through the application's delegate,
// which takes the action as a method added to its class.
static u32 settingsevent;

static void settingsaction(void *, void *, void *)
{
    SDL_Event e = {};
    e.type      = settingsevent;
    e.user.code = TRAY_SETTINGS;
    SDL_PushEvent(&e);
}

static void handlesettings(u32 trayevent)
{
    void *pool = objc_autoreleasePoolPush();
    void *app  = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    void *bar  = app ? objcsend<void *>(app, "mainMenu") : 0;
    void *top  = bar && objcsend<iz>(bar, "numberOfItems")>0
                 ? objcsend<void *>(bar, "itemAtIndex:", (iz)0) : 0;
    void *menu = top ? objcsend<void *>(top, "submenu") : 0;
    void *item = 0;
    for (iz i = 0, n = menu ? objcsend<iz>(menu, "numberOfItems") : 0; !item && i < n; i++) {
        void       *it  = objcsend<void *>(menu, "itemAtIndex:", i);
        char const *key = cstring(objcsend<void *>(it, "keyEquivalent"));
        item = key && !__builtin_strcmp(key, ",") ? it : 0;
    }
    void *dlg = app ? objcsend<void *>(app, "delegate") : 0;
    if (item && dlg) {
        settingsevent = trayevent;
        class_addMethod(object_getClass(dlg), sel_registerName("prosperoSettings:"),
                        (void *)settingsaction, "v@:@");
        objcsend<void>(item, "setTitle:", nsstring("Settings\xe2\x80\xa6"));
        objcsend<void>(item, "setTarget:", dlg);
        objcsend<void>(item, "setAction:", sel_registerName("prosperoSettings:"));
    }
    objc_autoreleasePoolPop(pool);
}

// The Window menu's Close (Cmd+W), as SDL makes it, would close the
// window before the app saw the key. It keeps the key, its action taken
// through the application's delegate, as Settings... is: for the app's
// own window it posts a tray event (TRAY_CLOSEKEY), and the app closes
// the front file tab while Files has the focus, else the window
// (menukeys); any other window, such as the About panel, closes as
// Close closed it.
static u32 closeevent;

static void closeaction(void *, void *, void *sender)
{
    void *app = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    void *key = app ? objcsend<void *>(app, "keyWindow") : 0;
    void *cls = objc_getClass("SDL3Window");
    if (key && cls && objcsend<bool>(key, "isKindOfClass:", cls)) {
        SDL_Event e = {};
        e.type      = closeevent;
        e.user.code = TRAY_CLOSEKEY;
        SDL_PushEvent(&e);
    } else if (key) {
        objcsend<void>(key, "performClose:", sender);
    }
}

static void handleclose(u32 trayevent)
{
    void *pool = objc_autoreleasePoolPush();
    void *app  = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    void *bar  = app ? objcsend<void *>(app, "mainMenu") : 0;
    void *dlg  = app ? objcsend<void *>(app, "delegate") : 0;
    void *sel  = sel_registerName("performClose:");
    for (iz t = 0, nt = bar && dlg ? objcsend<iz>(bar, "numberOfItems") : 0; t < nt; t++) {
        void *top  = objcsend<void *>(bar, "itemAtIndex:", t);
        void *menu = top ? objcsend<void *>(top, "submenu") : 0;
        for (iz i = 0, n = menu ? objcsend<iz>(menu, "numberOfItems") : 0; i < n; i++) {
            void       *it  = objcsend<void *>(menu, "itemAtIndex:", i);
            char const *key = cstring(objcsend<void *>(it, "keyEquivalent"));
            if (key && !__builtin_strcmp(key, "w") && objcsend<void *>(it, "action") == sel) {
                closeevent = trayevent;
                class_addMethod(object_getClass(dlg), sel_registerName("prosperoClose:"),
                                (void *)closeaction, "v@:@");
                objcsend<void>(it, "setTarget:", dlg);
                objcsend<void>(it, "setAction:", sel_registerName("prosperoClose:"));
            }
        }
    }
    objc_autoreleasePoolPop(pool);
}

// Dictation apps (Wispr Flow, superwhisper) put their text on the
// clipboard and post Cmd+V, as a V whose flags alone hold Cmd, with no
// Cmd key event before it. SDL learns of modifiers from flagsChanged
// events only, so it passed on a bare V and the paste never came. SDL's
// application class gets a sendEvent: that, ahead of a key event whose
// modifiers SDL has wrong, sends it a flagsChanged with the event's own,
// which SDL presses as for real keys, and after that key's release one
// with the keyboard's actual state, which lets them go again.
enum : uz {
    NSKEYDOWN      = 10,
    NSKEYUP        = 11,
    NSFLAGSCHANGED = 12,
    NSMODMASK      = 0xf << 17,  // Shift, Control, Option, Command
};

struct NsPoint { double x, y; };
struct NsRange { uz loc, len; };
struct NsRect  { double x, y, w, h; };
enum : uz { NSNOTFOUND = (uz)I64MAX };
static void (*macsendevent)(void *, void *, void *);
static b32    macmodsent;  // a key's modifiers were sent, to let go
static b32    macsynth;    // macflagpaste's own events are being sent
static i32    mackeydepth; // key downs being dispatched (a11y_macos.cpp)
static void  *macdropsoon; // a text input whose input method to tell, after the key
static void   mackeydone();

static uz sdlmodflags()
{
    SDL_Keymod m = SDL_GetModState();
    return (m&SDL_KMOD_SHIFT ? (uz)1<<17 : 0) | (m&SDL_KMOD_CTRL ? (uz)1<<18 : 0) |
           (m&SDL_KMOD_ALT   ? (uz)1<<19 : 0) | (m&SDL_KMOD_GUI  ? (uz)1<<20 : 0);
}

static void *nskeyevent(uz type, uz flags, iz win, char const *chars, unsigned short code)
{
    void *s = nsstring(chars);
    return objcsend<void *>(objc_getClass("NSEvent"),
        "keyEventWithType:location:modifierFlags:timestamp:windowNumber:context:"
        "characters:charactersIgnoringModifiers:isARepeat:keyCode:",
        type, NsPoint{}, flags, 0.0, win, (void *)0, s, s, (ObjcBool)0, code);
}

static void macsend(void *self, void *sel, void *ev)
{
    uz   type = objcsend<uz>(ev, "type");
    b32  key  = type==NSKEYDOWN || type==NSKEYUP;
    if (macinert && !macsynth && (key || type==NSFLAGSCHANGED)) {
        return;  // a real key, which a checklist's window ignores
    }
    uz   mods = key ? objcsend<uz>(ev, "modifierFlags") : 0;
    iz   win  = key ? objcsend<iz>(ev, "windowNumber") : 0;
    if (key && (mods&NSMODMASK)!=sdlmodflags()) {
        macsendevent(self, sel, nskeyevent(NSFLAGSCHANGED, mods, win, "", 0));
        macmodsent = 1;
    }
    mackeydepth += type==NSKEYDOWN;
    macsendevent(self, sel, ev);
    mackeydepth -= type==NSKEYDOWN;
    mackeydone();
    if (type==NSKEYUP && macmodsent) {
        macmodsent = 0;
        uz now = objcsend<uz>(objc_getClass("NSEvent"), "modifierFlags");
        macsendevent(self, sel, nskeyevent(NSFLAGSCHANGED, now, win, "", 0));
    }
}

extern "C" void *class_getInstanceMethod(void *, void *);
extern "C" void *method_setImplementation(void *, void *);

static void axmacinit(Gui *);  // a11y_macos.cpp
static void macimedropped();   // a11y_macos.cpp

static void handlemodflags()
{
    void *app = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    void *cls = objc_getClass("SDL3Application");
    // NSApp may be of a subclass that AppKit made of SDL's at run time
    void *m   = cls && app && objcsend<ObjcBool>(app, "isKindOfClass:", cls)
                ? class_getInstanceMethod(cls, sel_registerName("sendEvent:")) : 0;
    if (m && !macsendevent) {
        macsendevent = (void (*)(void *, void *, void *))method_setImplementation(m, (void *)macsend);
    }
}

// What a drag holds, before its drop. AppKit lets the window read the
// drag's pasteboard as it enters, which SDL never does, so SDL's window
// class gets its own draggingEntered: and draggingUpdated:. Each lets
// SDL's run (which sends the drag's positions), then answers no
// (NSDragOperationNone) where the core would refuse a drop at that point
// (gui_dragrefuse), so Finder shows no badge and the drag snaps back,
// and else SDL's own answer (Generic or Copy). A draggingEnded: is added
// that calls SDL's draggingExited:, which ends SDL's drag and sends its
// DROP_COMPLETE, as SDL's drops that fail (no type it wants, no data)
// never do; after a real drop it is a second end, which changes
// nothing. Installed once, before any window exists, as handlemodflags
// is: a second time would save its own methods as SDL's.
enum : uz {
    NSDRAGNONE    = 0,
    NSDRAGCOPY    = 1,
    NSDRAGGENERIC = 4,
    NSDRAGMOVE    = 16,
};
using MacDragOp = uz (*)(void *, void *, void *);
static GuiSdl   *macdragp;
static MacDragOp macdragentered;  // SDL's own
static MacDragOp macdragupdated;
static void    (*macdragended)(void *, void *, void *);  // NSWindow's, or null

extern "C" void *method_getImplementation(void *);

// What the drag info's pasteboard holds: an item with a file URL is a
// file, a folder if the URL ends in '/', which NSURL writes for a
// directory, a file reference URL (Finder's) too. Only the first
// DROPLOAD_SCAN items are read (dropload). Nothing resolves or stats
// a URL, so a folder on a share never holds up the drag. No file URL:
// text if an item holds text, else something else.
static DropLoad macdragload(void *info)
{
    void    *pool  = objc_autoreleasePoolPush();
    void    *pb    = objcsend<void *>(info, "draggingPasteboard");
    void    *items = pb ? objcsend<void *>(pb, "pasteboardItems") : 0;
    uz       n     = items ? objcsend<uz>(items, "count") : 0;
    uz       scan  = n<(uz)DROPLOAD_SCAN ? n : (uz)DROPLOAD_SCAN;
    void    *furl  = nsstring("public.file-url");
    void    *text  = nsstring("public.utf8-plain-text");
    i32      files = 0;
    i32      dirs  = 0;
    b32      words = 0;
    for (uz i = 0; i < scan; i++) {
        void       *it  = objcsend<void *>(items, "objectAtIndex:", i);
        char const *url = cstring(objcsend<void *>(it, "stringForType:", furl));
        if (url) {
            uz len = __builtin_strlen(url);
            files++;
            dirs += len && url[len-1]=='/';
        } else {
            void *types = objcsend<void *>(it, "types");
            words |= types && objcsend<ObjcBool>(types, "containsObject:", text);
        }
    }
    objc_autoreleasePoolPop(pool);
    return dropload(n>(uz)I64MAX ? I64MAX : (i64)n, (i32)scan, files, dirs, words);
}

// The answer to a drag at the info's point, SDL's own (r) unless the
// core would refuse a drop there. The point is in the window's own
// coordinates, its origin at the bottom left, as SDL turns it.
static uz macdragverdict(void *self, void *info, uz r)
{
    GuiSdl *p   = macdragp;
    void   *win = p && p->window
                  ? SDL_GetPointerProperty(SDL_GetWindowProperties(p->window),
                                           SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0)
                  : 0;
    if (r==NSDRAGNONE || !win || win!=self) {
        return r;  // nothing taken, or not the app's window
    }
    i32     h  = 0;
    SDL_GetWindowSize(p->window, 0, &h);
    NsPoint at = objcsend<NsPoint>(info, "draggingLocation");
    f32     x  = (f32)at.x;
    f32     y  = (f32)(h - at.y);
    b32     in = x>=0 && y>=0;  // else over the title bar
    return gui_dragrefuse(p->gui, x, y, in, p->dragload) ? NSDRAGNONE : r;
}

static uz macdragenter(void *self, void *sel, void *info)
{
    if (macdragp) {
        macdragp->dragload = macdragload(info);
    }
    uz r = macdragentered(self, sel, info);
    // SDL sends nothing as a drag enters: its first position, now, so
    // the place shows from the start
    macdragupdated(self, sel_registerName("draggingUpdated:"), info);
    return macdragverdict(self, info, r);
}

static uz macdragupdate(void *self, void *sel, void *info)
{
    return macdragverdict(self, info, macdragupdated(self, sel, info));
}

static void macdragend(void *self, void *sel, void *info)
{
    objcsend<void>(self, "draggingExited:", info);
    if (macdragended) {
        macdragended(self, sel, info);
    }
}

static void handledrags(GuiSdl *p)
{
    void *cls = objc_getClass("SDL3Window");
    void *in  = sel_registerName("draggingEntered:");
    void *up  = sel_registerName("draggingUpdated:");
    void *end = sel_registerName("draggingEnded:");
    void *mi  = cls ? class_getInstanceMethod(cls, in) : 0;
    void *mu  = cls ? class_getInstanceMethod(cls, up) : 0;
    if (!mi || !mu || macdragentered || macdragupdated) {
        return;
    }
    macdragp       = p;
    macdragentered = (MacDragOp)method_setImplementation(mi, (void *)macdragenter);
    macdragupdated = (MacDragOp)method_setImplementation(mu, (void *)macdragupdate);
    // NSWindow's own, inherited, is chained to; should SDL ever define
    // one, it is replaced, and chained to likewise
    void *me = class_getInstanceMethod(cls, end);
    macdragended = me ? (void (*)(void *, void *, void *))method_getImplementation(me) : 0;
    if (!class_addMethod(cls, end, (void *)macdragend, "v@:@")) {
        method_setImplementation(me, (void *)macdragend);
    }
}

// The checklist's drag (GEV_DRAG), as Finder's or an editor's comes: a
// drag info of a class made here (ProsperoDragInfo), over a pasteboard of
// its own holding a file URL per path or the words, handed to the
// window's own dragging methods, SDL's and those above. It lasts from
// its first move over the window to its leaving or drop, or until one
// holding something else comes. A drop goes through SDL's own
// performDragOperation:, as AppKit calls it only where the drag was
// taken, which reads the pasteboard and sends its files.
static void  *macdraginfo;  // the drag info, made once
static void  *macdragpb;    // the drag's pasteboard, retained, or null
static u64    macdraghash;  // what it holds
static f32    macdragx;     // where, in the window's coordinates
static f32    macdragy;

static void *macinfopb(void *, void *)
{
    return macdragpb;
}

static NsPoint macinfoloc(void *, void *)
{
    i32 h = 0;
    if (macdragp && macdragp->window) {
        SDL_GetWindowSize(macdragp->window, 0, &h);
    }
    return {macdragx, h - (f64)macdragy};
}

static uz macinfomask(void *, void *)
{
    return NSDRAGCOPY|NSDRAGGENERIC|NSDRAGMOVE;  // as Finder allows
}

// Ends the checklist's drag, if any: left, or dropped where taken.
static void macdragstop(void *win, b32 drop)
{
    if (!macdragpb) {
        return;
    }
    if (drop) {
        objcsend<ObjcBool>(win, "performDragOperation:", macdraginfo);
    } else {
        objcsend<void>(win, "draggingExited:", macdraginfo);
    }
    objcsend<void>(win, "draggingEnded:", macdraginfo);
    objcsend<void>(macdragpb, "releaseGlobally");
    objcsend<void>(macdragpb, "release");
    macdragpb = 0;
}

static void macdrag(GuiSdl *p, GuiEvent *ge)
{
    void *pool = objc_autoreleasePoolPush();
    void *win  = SDL_GetPointerProperty(SDL_GetWindowProperties(p->window),
                                        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    if (!macdraginfo) {
        void *cls = objc_allocateClassPair(objc_getClass("NSObject"), "ProsperoDragInfo", 0);
        if (cls) {
            class_addMethod(cls, sel_registerName("draggingPasteboard"), (void *)macinfopb,
                            "@@:");
            class_addMethod(cls, sel_registerName("draggingLocation"), (void *)macinfoloc,
                            "{CGPoint=dd}@:");
            class_addMethod(cls, sel_registerName("draggingSourceOperationMask"),
                            (void *)macinfomask, "Q@:");
            objc_registerClassPair(cls);
            macdraginfo = objcsend<void *>(objcsend<void *>(cls, "alloc"), "init");
        }
    }
    if (!win || !macdraginfo || !macdragentered) {
        ge->x = -1;  // no word of the drag to give
        objc_autoreleasePoolPop(pool);
        return;
    }

    u64 held = hash(ge->text) ^ (u64)ge->key;
    if (macdragpb && (ge->button==0 || held!=macdraghash)) {
        macdragstop(win, 0);
    }
    if (ge->button == 0) {
        ge->x = 0;
        objc_autoreleasePoolPop(pool);
        return;
    }

    // The window's coordinates are ImGui's; the title bar's point is
    // above them, as the platform has it
    macdragx = ge->x;
    macdragy = ge->y;
    uz answer = NSDRAGNONE;
    if (!macdragpb) {
        void *list = objcsend<void *>(objc_getClass("NSMutableArray"), "array");
        char const *item = ge->text.cdata;  // NUL-separated
        char const *end  = item + ge->text.len;
        for (; item && item<end; item += __builtin_strlen(item) + 1) {
            void *ns = nsstring(item);
            objcsend<void>(list, "addObject:", ge->key ? ns
                : objcsend<void *>(objc_getClass("NSURL"), "fileURLWithPath:", ns));
        }
        void *pb = objcsend<void *>(objc_getClass("NSPasteboard"), "pasteboardWithUniqueName");
        if (!pb) {
            ge->x = -1;
            objc_autoreleasePoolPop(pool);
            return;
        }
        macdragpb   = objcsend<void *>(pb, "retain");
        macdraghash = held;
        objcsend<iz>(macdragpb, "clearContents");
        objcsend<ObjcBool>(macdragpb, "writeObjects:", list);
        answer = objcsend<uz>(win, "draggingEntered:", macdraginfo);
        if (ge->button == 2) {
            answer = objcsend<uz>(win, "draggingUpdated:", macdraginfo);
        }
    } else {
        answer = objcsend<uz>(win, "draggingUpdated:", macdraginfo);
    }
    if (ge->button == 2) {
        macdragstop(win, answer != NSDRAGNONE);
    }
    ge->x = answer != NSDRAGNONE;
    objc_autoreleasePoolPop(pool);
}

// Tell the input method serving the window's text input to drop what it
// composes, before SDL replaces that view (os_guiimereset): Cocoa has no
// other way to say so, and a view taken away may get the text committed
// to it instead. Dictation, too, keeps its marked text until told.
// Meanwhile, and while SDL then takes the view away, a commit from it,
// an unmarkText or text from no key, commits nothing (a11y_macos.cpp).
static b32 macdiscarding;

static void macdiscardof(void *resp)
{
    void *ctx = objcsend<void *>(resp, "inputContext");
    if (ctx) {
        b32 was = macdiscarding;
        macdiscarding = 1;
        objcsend<void>(ctx, "discardMarkedText");
        macdiscarding = was;
    }
}

static void macdiscard(SDL_Window *w)
{
    void *pool = objc_autoreleasePoolPush();
    void *win  = SDL_GetPointerProperty(SDL_GetWindowProperties(w),
                                        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    void *resp = win ? objcsend<void *>(win, "firstResponder") : 0;
    void *cls  = objc_getClass("SDL3TranslatorResponder");
    if (resp && cls && objcsend<ObjcBool>(resp, "isKindOfClass:", cls)) {
        macdiscardof(resp);
    }
    objc_autoreleasePoolPop(pool);
}

// A key's dispatch is over: an input method whose marked text the key
// ended (a11y_macos.cpp, Dictation's) is told now, not from inside its
// own handling of the key.
static void mackeydone()
{
    if (!mackeydepth && macdropsoon) {
        void *resp = macdropsoon;
        macdropsoon = 0;
        void *pool = objc_autoreleasePoolPush();
        macdiscardof(resp);
        objc_autoreleasePoolPop(pool);
    }
}

// The checklist's Dictation (GEV_NSTEXT): calls to the window's text
// input as Dictation makes them, through AppKit's NSTextInputClient, so
// the text input's methods (a11y_macos.cpp, over SDL's) run as they
// would for it. The checklist's window is never key, so text input is
// started here, until kind 4: SDL would drop the text, but the text
// model takes it.
// Kind 5 asks NSAccessibility instead, as Voice Control would: of the
// window and its content view, through the wrappers to AppKit's own.
static b32 macnststarted;

static void macnstext(SDL_Window *w, GuiEvent *ge)
{
    if ((i32)ge->x == 4) {
        if (macnststarted) {
            SDL_StopTextInput(w);
        }
        macnststarted = 0;
        return;
    } else if ((i32)ge->x == 5) {
        void *pool = objc_autoreleasePoolPush();
        void *win  = SDL_GetPointerProperty(SDL_GetWindowProperties(w),
                                            SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
        void *view = win ? objcsend<void *>(win, "contentView") : 0;
        void *role = nsstring("AXRole");
        if (!view) {
            ge->x = -2;
        } else {
            objcsend<void *>(win, "accessibilityAttributeValue:", role);
            objcsend<void *>(view, "accessibilityAttributeValue:", role);
            objcsend<void *>(win, "accessibilityAttributeNames");
        }
        objc_autoreleasePoolPop(pool);
        return;
    } else if (!SDL_TextInputActive(w)) {
        macnststarted = SDL_StartTextInput(w);
    }
    void *pool = objc_autoreleasePoolPush();
    void *win  = SDL_GetPointerProperty(SDL_GetWindowProperties(w),
                                        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    void *resp = win ? objcsend<void *>(win, "firstResponder") : 0;
    void *cls  = objc_getClass("SDL3TranslatorResponder");
    void *s    = nsstringn(ge->text);
    if (!resp || !cls || !s || !objcsend<ObjcBool>(resp, "isKindOfClass:", cls)) {
        ge->x = -2;
        objc_autoreleasePoolPop(pool);
        return;
    }
    NsRange none = {NSNOTFOUND, 0};
    NsRange got  = {};
    switch ((i32)ge->x) {
    case 0:
        objcsend<void>(resp, "insertText:replacementRange:", s, none);
        break;
    case 1:
        objcsend<void>(resp, "setMarkedText:selectedRange:replacementRange:", s,
                       NsRange{objcsend<uz>(s, "length"), 0}, none);
        break;
    case 2:
        objcsend<void>(resp, "unmarkText");
        break;
    case 3:
        objcsend<NsRange>(resp, "selectedRange");
        objcsend<NsRange>(resp, "markedRange");
        objcsend<ObjcBool>(resp, "hasMarkedText");
        objcsend<void *>(resp, "attributedSubstringForProposedRange:actualRange:",
                         NsRange{0, 1}, &got);
        #if __arm64__  // elsewhere a struct this size comes by objc_msgSend_stret
        objcsend<NsRect>(resp, "firstRectForCharacterRange:actualRange:", NsRange{0, 0}, &got);
        #endif
        objcsend<uz>(resp, "characterIndexForPoint:", NsPoint{});
        objcsend<void *>(resp, "validAttributesForMarkedText");
        objcsend<void>(resp, "doCommandBySelector:", sel_registerName("noop:"));
        break;
    }
    objc_autoreleasePoolPop(pool);
}

// The checklist's paste as dictation apps post it (GEV_FLAGPASTE), sent
// to the application as AppKit would: Cmd only in V's flags.
static void macflagpaste(GuiEvent *ge)
{
    void *pool = objc_autoreleasePoolPush();
    void *app  = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    auto  mods = [] {
        SDL_Keymod m = SDL_GetModState();
        return (m&SDL_KMOD_GUI ? KEY_CMD : 0) | (m&SDL_KMOD_CTRL ? KEY_CTRL : 0) |
               (m&SDL_KMOD_SHIFT ? KEY_SHIFT : 0) | (m&SDL_KMOD_ALT ? KEY_ALT : 0);
    };
    macsynth = 1;
    objcsend<void>(app, "sendEvent:", nskeyevent(NSKEYDOWN, (uz)1<<20, 0, "v", (unsigned short)9));
    ge->x = (f32)mods();
    objcsend<void>(app, "sendEvent:", nskeyevent(NSKEYUP, (uz)1<<20, 0, "v", (unsigned short)9));
    ge->y = (f32)mods();
    macsynth = 0;
    objc_autoreleasePoolPop(pool);
}

// The checklist's clipboard race (GEV_CLIPRACE). As the window becomes
// key, SDL reads the pasteboard's types, which 3.4.18 did twice, and a
// pasteboard changed between the two crashed it (cmake/patches/
// sdl3-clipboard.cmake): as when a dictation app pastes and puts the
// clipboard back. Here osascript changes a pasteboard of this process's
// own as fast as it can, which the general one stands for meanwhile, so
// that the user's clipboard is untouched, and the window's becoming key
// is posted, as AppKit posts it, many times over. Unpatched, this
// crashed within a few hundred.
static void *macracepb;
static void *macracegeneral(void *, void *)
{
    return macracepb;
}

extern "C" void *class_getClassMethod(void *, void *);

static void macliprace(SDL_Window *w, GuiEvent *ge)
{
    enum { TIMES = 3000 };
    void *pool  = objc_autoreleasePoolPush();
    void *win   = SDL_GetPointerProperty(SDL_GetWindowProperties(w),
                                         SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    char  name[64];
    snprintf(name, sizeof(name), "com.nullprogram.prospero.cliprace.%d", (int)getpid());
    macracepb = objcsend<void *>(objc_getClass("NSPasteboard"), "pasteboardWithName:",
                                 nsstring(name));
    char js[1024];
    snprintf(js, sizeof(js),
        "ObjC.import('AppKit');"
        "var pb = $.NSPasteboard.pasteboardWithName('%s');"
        "for (var i = 0; i < 200000; i++) {"
        "  pb.clearContents;"
        "  pb.setStringForType('a', $.NSPasteboardTypeString);"
        "  if (i & 1) {"
        "    pb.setStringForType('<b>a</b>', $.NSPasteboardTypeHTML);"
        "    pb.setStringForType('{\\rtf1 a}', $.NSPasteboardTypeRTF);"
        "  }"
        "}", name);
    char const *argv[] = {"/usr/bin/osascript", "-l", "JavaScript", "-e", js, 0};
    pid_t pid = 0;
    if (!win || !macracepb ||
            posix_spawn(&pid, argv[0], 0, 0, (char *const *)argv, environ)) {
        ge->x = 0;
        objc_autoreleasePoolPop(pool);
        return;
    }

    void *m   = class_getClassMethod(objc_getClass("NSPasteboard"),
                                     sel_registerName("generalPasteboard"));
    void *was = method_setImplementation(m, (void *)macracegeneral);
    i64 first = objcsend<i64>(macracepb, "changeCount");
    for (i32 i = 0; i<300 && objcsend<i64>(macracepb, "changeCount")==first; i++) {
        SDL_Delay(10);  // osascript starting
    }
    void *center = objcsend<void *>(objc_getClass("NSNotificationCenter"), "defaultCenter");
    void *key    = nsstring("NSWindowDidBecomeKeyNotification");
    i32   n      = 0;
    for (; n < TIMES; n++) {
        void *p = objc_autoreleasePoolPush();
        objcsend<void>(center, "postNotificationName:object:", key, win);
        objc_autoreleasePoolPop(p);
    }
    if (macinert) {
        // It never really became key, and SDL's keyboard focus, which
        // has ImGui read the real mouse, goes as it came
        objcsend<void>(center, "postNotificationName:object:",
                       nsstring("NSWindowDidResignKeyNotification"), win);
    }
    i64 last = objcsend<i64>(macracepb, "changeCount");
    method_setImplementation(m, was);
    kill(pid, SIGTERM);
    waitpid(pid, 0, 0);
    objcsend<void>(macracepb, "releaseGlobally");
    macracepb = 0;
    ge->x = (f32)n;
    ge->y = (f32)(last - first);
    objc_autoreleasePoolPop(pool);
}

// A checklist on the Mac, hands off (PROSPERO_TEST_HANDSOFF=1, which
// tests/gui.py sets): it shares the desktop with its user, so it keeps
// to a pasteboard of its own, and its windows ignore real input.
//
// The pasteboard: SDL's Cocoa clipboard asks +[NSPasteboard
// generalPasteboard] each time, so that method answers a named
// pasteboard of this process's, from before SDL_Init until after
// SDL_Quit. Text, images, clears, and SDL's read of the types as the
// window becomes key all land there, through SDL's real code. The
// clipboard race (macliprace) swaps the method again within, and puts
// this back. PROSPERO_TEST_CLIPBOARD=1 keeps the real one.
//
// The windows (unless PROSPERO_TEST_INPUT=1): never key, transparent to
// the mouse, so that clicks and scrolls go to what is underneath; real
// keys dropped as the application receives them (macsend); never the
// active app (macnofront); an empty menu bar; the Dock's icon and the
// tray's menu do nothing. Synthetic input, which the checklist pushes
// into SDL's queue, is unaffected.
extern "C" void *NSPasteboardNameGeneral;  // NSString *
static void *macownpb;    // the private pasteboard, retained, or null
static void *macownwas;   // generalPasteboard's own implementation
static i64   macownmark[2];  // change counts at GEV_CLIPOWN's mark

static void *macowngeneral(void *, void *)
{
    return macownpb;
}

static void machandsoff(Os *os, Arena scratch)
{
    if (!os_getenv(os, &scratch, "PROSPERO_TEST_HANDSOFF").len) {
        return;
    }
    macinert = !os_getenv(os, &scratch, "PROSPERO_TEST_INPUT").len;
    if (os_getenv(os, &scratch, "PROSPERO_TEST_CLIPBOARD").len) {
        return;
    }
    void *pool = objc_autoreleasePoolPush();
    char  name[64];
    snprintf(name, sizeof(name), "com.nullprogram.prospero.checklist.%d", (int)getpid());
    void *pb = objcsend<void *>(objc_getClass("NSPasteboard"), "pasteboardWithName:",
                                nsstring(name));
    void *m  = class_getClassMethod(objc_getClass("NSPasteboard"),
                                    sel_registerName("generalPasteboard"));
    if (pb && m) {
        macownpb = objcsend<void *>(pb, "retain");
        objcsend<iz>(macownpb, "clearContents");
        macownwas = method_setImplementation(m, (void *)macowngeneral);
    }
    objc_autoreleasePoolPop(pool);
}

// After SDL_Quit, or a failed SDL_Init: the general pasteboard as it was.
static void machandsoffend()
{
    if (!macownpb) {
        return;
    }
    void *m = class_getClassMethod(objc_getClass("NSPasteboard"),
                                   sel_registerName("generalPasteboard"));
    method_setImplementation(m, macownwas);
    objcsend<void>(macownpb, "releaseGlobally");
    objcsend<void>(macownpb, "release");
    macownpb  = 0;
    macownwas = 0;
}

// The real general pasteboard's change count, by its name, past the
// swapped method.
static i64 macrealcount()
{
    void *pool = objc_autoreleasePoolPush();
    void *pb   = objcsend<void *>(objc_getClass("NSPasteboard"), "pasteboardWithName:",
                                  NSPasteboardNameGeneral);
    i64   n    = pb && pb!=macownpb ? objcsend<i64>(pb, "changeCount") : -1;
    objc_autoreleasePoolPop(pool);
    return n;
}

// GEV_CLIPOWN: down 0 marks both change counts, down 1 gives how far
// each moved since.
static void macclipown(GuiEvent *ge)
{
    i64 real = macrealcount();
    if (!macownpb || real<0) {
        ge->x = -1;
        return;
    }
    i64 own = objcsend<i64>(macownpb, "changeCount");
    if (!ge->down) {
        macownmark[0] = own;
        macownmark[1] = real;
    } else {
        ge->x = (f32)(own - macownmark[0]);
        ge->y = (f32)(real - macownmark[1]);
    }
}

// Never in front: macOS activates a new process launched while the app
// that launched it, in the end, is in front (a terminal, or the agent's
// app), and the hand-off may too, so activation goes straight back to
// the app in front before, as it changes. Real keys that come meanwhile
// are dropped (macsend).
static void *macfront;  // the latest other app in front, retained

static void macfrontset(void *app)
{
    if (app && objcsend<i32>(app, "processIdentifier")!=(i32)getpid() && app!=macfront) {
        objcsend<void *>(app, "retain");
        if (macfront) {
            objcsend<void>(macfront, "release");
        }
        macfront = app;
    }
}

static void macnofront()
{
    void *pool = objc_autoreleasePoolPush();
    void *ws   = objcsend<void *>(objc_getClass("NSWorkspace"), "sharedWorkspace");
    macfrontset(objcsend<void *>(ws, "frontmostApplication"));
    objcsend<void *>(objcsend<void *>(ws, "notificationCenter"),
        "addObserverForName:object:queue:usingBlock:",
        nsstring("NSWorkspaceDidActivateApplicationNotification"), (void *)0, (void *)0,
        ^(void *note) {
            void *info = objcsend<void *>(note, "userInfo");
            macfrontset(objcsend<void *>(info, "objectForKey:",
                                         nsstring("NSWorkspaceApplicationKey")));
        });
    objcsend<void *>(objcsend<void *>(objc_getClass("NSNotificationCenter"), "defaultCenter"),
        "addObserverForName:object:queue:usingBlock:",
        nsstring("NSApplicationDidBecomeActiveNotification"), (void *)0, (void *)0,
        ^(void *) {
            if (macfront && !objcsend<ObjcBool>(macfront, "isTerminated")) {
                objcsend<ObjcBool>(macfront, "activateWithOptions:", (uz)0);
            } else {
                objcsend<void>(objcsend<void *>(objc_getClass("NSApplication"),
                                                "sharedApplication"), "deactivate");
            }
        });
    objc_autoreleasePoolPop(pool);
}

// An empty menu bar, which offers nothing after a Cmd+Tab.
static void macnomenu()
{
    void *app  = objcsend<void *>(objc_getClass("NSApplication"), "sharedApplication");
    void *menu = objcsend<void *>(objcsend<void *>(objc_getClass("NSMenu"), "alloc"), "init");
    if (app && menu) {
        objcsend<void>(app, "setMainMenu:", menu);
    }
    if (menu) {
        objcsend<void>(menu, "release");
    }
}

static void macwillpresent(void *, void *, void *, void *, void (^done)(uz))
{
    done(2|8|16);  // sound, list, banner
}

static void macdidreceive(void *, void *, void *, void *resp, void (^done)())
{
    char const *act = cstring(objcsend<void *>(resp, "actionIdentifier"));
    void       *req = objcsend<void *>(objcsend<void *>(resp, "notification"), "request");
    char const *ids = cstring(objcsend<void *>(req, "identifier"));
    Str         id  = {(u8 *)ids, ids ? (iz)__builtin_strlen(ids) : 0};
    Cut         c   = cut(id, '.');
    Int         pid = parseint(c.head);
    Int         n   = parseint(c.tail);
    if (act && !__builtin_strcmp(act, "com.apple.UNNotificationDefaultActionIdentifier") &&
            c.ok && pid.ok && pid.val==getpid() && n.ok) {
        mactoastpush((i32)n.val, 0);
    }
    done();
}

// A toast's identifier: "PID.ID"
static void macident(char (&buf)[32], i32 id)
{
    Arena a = {};
    a.beg = (byte *)buf;
    a.end = (byte *)buf + countof(buf);
    Buf b(&a, countof(buf));
    print(&b, (i64)getpid());
    print(&b, ".");
    print(&b, (i64)id);
    putbyte(&b, 0);
    finish(&b);
}

// Ask the center whether toasts are allowed, for the next one, and with
// tell, say why not: refused in System Settings, or never asked because
// macOS asks only for an app it started itself (Finder, the Dock, open).
static void macaskstatus(b32 tell)
{
    void (^got)(void *) = ^(void *settings) {
        iz  status = objcsend<iz>(settings, "authorizationStatus");
        b32 ok     = status>=2;  // authorized, provisional, ephemeral
        __atomic_store_n(&mactoastok, ok, __ATOMIC_RELAXED);
        if (tell && status==1) {
            mactoastpush(-1, "they are off for Prospero in System Settings, "
                             "Notifications");
        } else if (tell && !ok) {
            mactoastpush(-1, "macOS asks to allow them only of Prospero.app "
                             "started as an app (Finder, the Dock, open)");
        }
    };
    objcsend<void>(mactoastcenter, "getNotificationSettingsWithCompletionHandler:",
                   (void *)got);
}

static Str mactoastprep()
{
    void *pool   = objc_autoreleasePoolPush();
    void *bundle = objcsend<void *>(objc_getClass("NSBundle"), "mainBundle");
    char const *path = cstring(bundle ? objcsend<void *>(bundle, "bundlePath") : 0);
    Str   why    = {};
    if (!bundle || !objcsend<void *>(bundle, "bundleIdentifier") || !path ||
            !endswith({(u8 *)path, (iz)__builtin_strlen(path)}, ".app")) {
        why = "macOS shows them for Prospero.app, not for a bare binary";
    } else if (!dlopen("/System/Library/Frameworks/UserNotifications.framework/"
                       "UserNotifications", RTLD_NOW)) {
        why = "the UserNotifications framework would not load";
    } else if (!(mactoastcenter = objcsend<void *>(objc_getClass("UNUserNotificationCenter"),
                                                   "currentNotificationCenter"))) {
        why = "macOS has no notification center for Prospero";
    } else {
        void *cls = objc_allocateClassPair(objc_getClass("NSObject"), "ProsperoToasts", 0);
        class_addMethod(cls, sel_registerName("userNotificationCenter:"
                        "willPresentNotification:withCompletionHandler:"),
                        (void *)macwillpresent, "v@:@@@?");
        class_addMethod(cls, sel_registerName("userNotificationCenter:"
                        "didReceiveNotificationResponse:withCompletionHandler:"),
                        (void *)macdidreceive, "v@:@@@?");
        void *proto = objc_getProtocol("UNUserNotificationCenterDelegate");
        if (proto) {
            class_addProtocol(cls, proto);
        }
        objc_registerClassPair(cls);
        void *dlg = objcsend<void *>(objcsend<void *>(cls, "alloc"), "init");  // kept
        objcsend<void>(mactoastcenter, "setDelegate:", dlg);
        void (^asked)(ObjcBool, void *) = ^(ObjcBool ok, void *) {
            if (!ok) {
                __atomic_store_n(&mactoastok, 0, __ATOMIC_RELAXED);
                macaskstatus(1);
            }
        };
        objcsend<void>(mactoastcenter, "requestAuthorizationWithOptions:completionHandler:",
                       (uz)(2|4), (void *)asked);  // sound, alert
    }
    objc_autoreleasePoolPop(pool);
    return why;
}

// The center tells of a failure later, if at all, with the toast shown.
static b32 mactoast(i32 id, char const *title, char const *body)
{
    if (!mactoastcenter) {
        return 0;
    }
    b32 allowed = __atomic_load_n(&mactoastok, __ATOMIC_RELAXED);
    macaskstatus(0);
    if (!allowed) {
        return 0;
    }
    void *pool = objc_autoreleasePoolPush();
    char ident[32];
    macident(ident, id);
    void *content = objcsend<void *>(objcsend<void *>(objc_getClass("UNMutableNotificationContent"),
                                                      "alloc"), "init");
    objcsend<void>(content, "setTitle:", nsstring(title));
    objcsend<void>(content, "setBody:", nsstring(body));
    objcsend<void>(content, "setSound:",
                   objcsend<void *>(objc_getClass("UNNotificationSound"), "defaultSound"));
    void *req = objcsend<void *>(objc_getClass("UNNotificationRequest"),
                                 "requestWithIdentifier:content:trigger:",
                                 nsstring(ident), content, (void *)0);
    objcsend<void>(content, "release");
    void (^added)(void *) = ^(void *err) {
        if (err) {
            mactoastpush(id, "macOS refused it");
        }
    };
    b32 ok = req != 0;
    if (ok) {
        objcsend<void>(mactoastcenter, "addNotificationRequest:withCompletionHandler:",
                       req, (void *)added);
    }
    objc_autoreleasePoolPop(pool);
    return ok;
}

static void macuntoast(i32 id)
{
    if (!mactoastcenter) {
        return;
    }
    void *pool = objc_autoreleasePoolPush();
    char ident[32];
    macident(ident, id);
    void *one = nsstring(ident);
    void *ids = objcsend<void *>(objc_getClass("NSArray"), "arrayWithObject:", one);
    objcsend<void>(mactoastcenter, "removeDeliveredNotificationsWithIdentifiers:", ids);
    objcsend<void>(mactoastcenter, "removePendingNotificationRequestsWithIdentifiers:", ids);
    objc_autoreleasePoolPop(pool);
}
#endif

// The program's icon, 256 pixels (tools/icons.py)
#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wc23-extensions"
#endif
static u8 const iconpng[] = {
    #embed "../assets/prospero.png"
};
#ifdef __clang__
#  pragma clang diagnostic pop
#endif

// The program's icon, halved until at most n pixels, as an SDL surface
// of its own, which the window and the tray copy; null if it fails.
static SDL_Surface *appicon(Arena scratch, i32 n)
{
    Image im = imgdecode(&scratch, {(u8 *)iconpng, countof(iconpng)}, 256*256);
    if (!im.rgba) {
        return 0;
    }
    SDL_Surface *view = SDL_CreateSurfaceFrom(im.width, im.height,
                                              SDL_PIXELFORMAT_RGBA32,
                                              im.rgba, 4*im.width);
    SDL_Surface *s    = view ? SDL_DuplicateSurface(view) : 0;
    SDL_DestroySurface(view);
    while (s && s->w>n) {
        // Halving with linear filtering averages each 2x2 block
        SDL_Surface *h = SDL_ScaleSurface(s, s->w/2, s->h/2, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(s);
        s = h;
    }
    return s;
}

// SDL's last error, kept: the next call may replace it.
static Str sdlerror(Arena *a)
{
    char const *why = SDL_GetError();
    return clone(a, Str{(u8 *)why, (iz)__builtin_strlen(why)});
}

// Why the window could not open, as SDL says, before the caller's
// "could not open a window": which step failed, and its reason.
static b32 sdlfailed(Os *os, Arena t, Str what, Str why = {})
{
    why   = why.len ? why : sdlerror(&t);
    Str s = concat(&t, "prospero: ", what);
    if (why.len) {
        s = concat(&t, concat(&t, s, ": "), why);
    }
    os_print(os, 2, concat(&t, s, "\n"));
    return 0;
}

// arenalint: frame ok, as title is a literal
static b32 os_guiopen(Os *os, Gui *g, Arena scratch, Str title)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (p) {
        #ifdef __APPLE__
        dockicon(1);
        #endif
        p->framedark = -1;
        if (!sdlwindow(os, g, p, scratch, title)) {
            return 0;
        }
        SDL_DestroyWindow(p->waiter);
        p->waiter = 0;
        return 1;
    }
    p = alloc<GuiSdl>(&g->perm);
    p->gui = g;
    keyrepeat(p, 0);
    SDL_SetHint(SDL_HINT_POLL_SENTINEL, "0");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");  // sigthread's job
    // A click that activates the window also reaches what it lands on,
    // as on Windows, rather than being swallowed by the activation.
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    // The window may go while a tray icon keeps the program running
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    // The display may sleep and the screen saver start: SDL otherwise
    // holds them off for as long as it runs, as a game would want
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    // A trackpad's flick goes on scrolling after the fingers lift, as
    // elsewhere on macOS: SDL turns that off unless asked, as it reads
    // the hint once, in SDL_Init
    SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "1");
    // No press and hold: a held key repeats, as terminals have it (vi's
    // motions), rather than bringing up the accent picker. SDL registers
    // ApplePressAndHoldEnabled by this hint in SDL_Init, over any default
    // registered before it; the user's own setting for the app still
    // wins. AppKit reads it once, at the first held key, so it can't
    // follow the terminal's focus: the text fields lose the picker too,
    // keeping dead keys.
    SDL_SetHint(SDL_HINT_MAC_PRESS_AND_HOLD, "0");
    if (g->drive) {
        // Synthetic input must not compete with the real mouse, which
        // the backend reads directly while the window has focus.
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    }
    #ifdef __APPLE__
    nopersist();
    machandsoff(os, scratch);
    #endif
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        #ifdef __APPLE__
        machandsoffend();
        #endif
        return sdlfailed(os, scratch, "no display (Wayland or X11)");
    }
    p->wakeevent  = SDL_RegisterEvents(4);
    p->trayevent  = p->wakeevent + 1;
    p->toastevent = p->wakeevent + 2;
    p->awakeevent = p->wakeevent + 3;
    p->framedark = -1;
    #ifdef __APPLE__
    handlereopen(p->trayevent);
    handlesettings(p->trayevent);
    handleclose(p->trayevent);
    handlemodflags();
    handledrags(p);
    if (macinert) {
        macnomenu();
        macnofront();
    }
    axmacinit(g);
    #endif
    #ifdef __linux__
    portalwatch(os, &g->perm, p);  // before the window takes its theme
    #endif
    if (!sdlwindow(os, g, p, scratch, title)) {
        return 0;
    }
    os_thread(os, sigthread, 0);
    return 1;
}

// The context a window is made for: OpenGL 3.2 core, which every GPU of
// the last fifteen years has, or OpenGL ES 3.0, which some virtual GPUs
// give alone (UTM's accelerated one: desktop OpenGL only to 2.1).
static void glattrs(b32 es)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, es ? 0 : SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 2);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
}

// The window, its GL context, and ImGui's backends for them, which
// os_guished takes down again.
// arenalint: frame ok, as title is os_guiopen's
static b32 sdlwindow(Os *os, Gui *g, GuiSdl *p, Arena scratch, Str title)
{
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                            SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    #ifdef __APPLE__
    flags |= macinert ? SDL_WINDOW_NOT_FOCUSABLE : 0;  // never key (machandsoff)
    #endif
    // Where it was last, if anywhere, fitted to the displays once it
    // exists and its borders are known, before it shows. Else its first
    // size, at the primary display's scale: X11's windows are in pixels,
    // whose scale is the desktop's, while macOS's points and Wayland's
    // logical units are at scale 1 already.
    WinGeom geom = g->geom;
    if (!geom.ok) {
        WinBox d = g->firstdisp;
        if (!d.w) {
            os_guidisplays(os, &d, 1);
        }
        f32 scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
        geom = firstgeom(d, scale);
    }
    i32 w = geom.box.w;
    i32 h = geom.box.h;
    flags |= geom.max ? SDL_WINDOW_MAXIMIZED : 0;
    Arena t = scratch;
    glattrs(0);
    p->gles   = 0;
    p->window = SDL_CreateWindow(cstr0(&t, title), w, h, flags);
    if (!p->window) {
        return sdlfailed(os, t, "no OpenGL window");
    }
    p->gl = SDL_GL_CreateContext(p->window);
    if (!p->gl) {
        Str core = sdlerror(&t);
        SDL_DestroyWindow(p->window);
        p->window = 0;
        #ifndef __APPLE__
        // Made again for ES: the window's framebuffer is chosen for the
        // kind of context it will have
        glattrs(1);
        p->window = SDL_CreateWindow(cstr0(&t, title), w, h, flags);
        p->gl     = p->window ? SDL_GL_CreateContext(p->window) : 0;
        if (p->gl) {
            p->gles = 1;
            guilog(g, concat(&t, "OpenGL ES 3.0, as OpenGL 3.2 core is not here: ", core));
        } else {
            Str es = sdlerror(&t);
            if (p->window) {
                SDL_DestroyWindow(p->window);
                p->window = 0;
            }
            sdlfailed(os, t, "no OpenGL 3.2 core context", core);
            return sdlfailed(os, t, "nor OpenGL ES 3.0", es);
        }
        #else
        return sdlfailed(os, t, "no OpenGL 3.2 core context", core);
        #endif
    }
    #ifndef __APPLE__
    // On macOS the window's icon would replace the Dock's, which is the
    // bundle's (assets/prospero.icns), on a tile
    SDL_Surface *icon = appicon(t, 256);
    if (icon) {
        SDL_SetWindowIcon(p->window, icon);
        SDL_DestroySurface(icon);
    }
    #endif
    if (geom.ok) {
        sdlplace(os, p, geom);
    } else {
        // The system's place, the normal box should it be maximized
        // before it ever moves
        WinBox *b = &p->normal;
        SDL_GetWindowPosition(p->window, &b->x, &b->y);
        SDL_GetWindowSize(p->window, &b->w, &b->h);
    }
    p->max = geom.max;
    if (geom.ok && geom.full) {
        SDL_SetWindowFullscreen(p->window, 1);  // as it shows
    }
    SDL_GL_MakeCurrent(p->window, p->gl);
    // The scheduler paces frames to the display. SDL's own vsync on macOS
    // waits in each swap for a display link tick, which never comes while
    // the display is off (a locked screen): the GUI would hang there, and
    // not even quit on SIGTERM.
    SDL_GL_SetSwapInterval(0);
    p->glviewport   = (GlViewport)SDL_GL_GetProcAddress("glViewport");
    p->glclearcolor = (GlClearColor)SDL_GL_GetProcAddress("glClearColor");
    p->glclear      = (GlClear)SDL_GL_GetProcAddress("glClear");
    p->glreadpixels = (GlReadPixels)SDL_GL_GetProcAddress("glReadPixels");
    if (!p->glviewport || !p->glclearcolor || !p->glclear) {
        SDL_ClearError();
        sdlfailed(os, t, "OpenGL lacks glViewport, glClearColor or glClear");
        SDL_GL_DestroyContext(p->gl);
        SDL_DestroyWindow(p->window);
        p->window = 0;
        return 0;
    }
    #ifdef __APPLE__
    g->clickthrough = firstmouse(p->window);
    if (macinert) {
        // Clicks and scrolls go to what is underneath (machandsoff)
        void *win = SDL_GetPointerProperty(SDL_GetWindowProperties(p->window),
                                           SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
        if (win) {
            objcsend<void>(win, "setIgnoresMouseEvents:", (ObjcBool)1);
        }
    }
    #else
    g->clickthrough = SDL_GetHintBoolean(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, 0);
    #endif

    ImGui_ImplSDL3_InitForOpenGL(p->window, p->gl);
    ImGui_ImplOpenGL3_Init(p->gles ? "#version 300 es" : "#version 150");
    gui_scale(g, contentscale(p->window));

    os->gui = p;  // before any thread can wake it
    gui_systheme(g, sysdark(p));  // the frame takes it before it shows
    SDL_AddEventWatch(sdlwatch, p);
    SDL_ShowWindow(p->window);
    return 1;
}

static i32 inputkind(SDL_Event *e)
{
    switch (e->type) {
    case SDL_EVENT_MOUSE_MOTION:      return INPUT_MOVE;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:   return INPUT_BUTTON;
    case SDL_EVENT_MOUSE_WHEEL:       return INPUT_WHEEL;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:            return INPUT_KEY;
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:      return INPUT_TEXT;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: return INPUT_FOCUS;
    }
    return e->type>=SDL_EVENT_WINDOW_FIRST && e->type<=SDL_EVENT_WINDOW_LAST
         ? INPUT_WINDOW : INPUT_OTHER;
}

// The OS's key repeat, which ImGui's own repeat follows (os_guikeyrepeat).
// macOS says what System Settings has, asked again at each press so a
// change counts at once. Linux, through SDL, has no way to ask (Wayland
// sends it to SDL alone, X11 would need Xlib), so it is learned from the
// repeats SDL delivers, by their timestamps: the first after a press is
// the delay, each one after it the interval. Until a key has repeated it
// is GNOME's default.
static void keyrepeat(GuiSdl *p, SDL_KeyboardEvent *k)
{
    if (!k) {
        p->repdelay = 0.5f;
        p->repgap   = 0.03f;
    }
    #ifdef __APPLE__
    if (!k || !k->repeat) {
        void *ev = objc_getClass("NSEvent");
        f64   d  = objcsend<f64>(ev, "keyRepeatDelay");
        f64   r  = objcsend<f64>(ev, "keyRepeatInterval");
        p->repdelay = d>0 ? (f32)d : p->repdelay;
        p->repgap   = r>0 ? (f32)r : p->repgap;
    }
    #else
    if (!k) {
        return;
    }
    if (!k->repeat || (i32)k->scancode!=p->repsc) {
        p->repsc   = (i32)k->scancode;
        p->replast = k->timestamp;
        p->repn    = 0;
        return;
    }
    f32 dt = (f32)(i64)(k->timestamp - p->replast) / 1e9f;
    p->replast = k->timestamp;
    if (!p->repn++) {
        p->repdelay = dt>=0.05f && dt<=5 ? dt : p->repdelay;
    } else {
        p->repgap   = dt>=0.005f && dt<=2 ? dt : p->repgap;
    }
    #endif
}

static void os_guikeyrepeat(Os *os, f32 *delay, f32 *interval)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    *delay    = p->repdelay;
    *interval = p->repgap;
}

// Closing and quitting are requests the core may decline.
// An editing key, unmodified, which an input method takes while it
// composes.
static b32 composekey(SDL_Event *e)
{
    if (e->key.mod & (SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI)) {
        return 0;
    }
    switch (e->key.key) {
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_BACKSPACE: case SDLK_DELETE:
    case SDLK_TAB:    case SDLK_ESCAPE:   case SDLK_LEFT:      case SDLK_RIGHT:
    case SDLK_UP:     case SDLK_DOWN:     case SDLK_HOME:      case SDLK_END:
    case SDLK_PAGEUP: case SDLK_PAGEDOWN: case SDLK_SPACE:
        return 1;
    }
    return 0;
}

static void dispatch(Os *os, GuiSdl *p, SDL_Event *e)
{
    Gui *g = p->gui;
    if (e->type == p->wakeevent) {
        takewake(p);
        return;
    } else if (e->type == p->trayevent) {
        gui_tray(g, g->frame, e->user.code);
        return;
    } else if (e->type == p->toastevent) {
        if (e->user.data1) {
            gui_toastfail(g, e->user.code, inistr((char const *)e->user.data1));
        } else {
            gui_toasted(g, e->user.code);
        }
        return;
    } else if (e->type == p->awakeevent) {
        gui_awakefail(g, inistr((char const *)e->user.data1));
        return;
    } else if (!p->window) {
        // Shed: what is left is quitting (a signal, a logout)
        if (e->type == SDL_EVENT_QUIT) {
            gui_close(g, g->frame);
        }
        return;
    }
    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (g->drive) {
            guilog(g, e->type==SDL_EVENT_QUIT ? Str("drive: SDL quit event")
                                              : Str("drive: SDL close event"));
        }
        gui_close(g, g->frame);
        return;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        gui_systheme(g, sysdark(p));
        return;
    case SDL_EVENT_DROP_FILE:
        if (e->drop.data) {
            // No window: opened in the application (macOS's open events).
            // A window's drop is at a point in its coordinates, as the
            // backend's MousePos is; the checklist's has none (-1, -1)
            b32 app = !e->drop.windowID;
            b32 at  = !app && e->drop.x>=0 && e->drop.y>=0;
            gui_drop(g, {(u8 *)e->drop.data, (iz)SDL_strlen(e->drop.data)},
                     app, e->drop.x, e->drop.y, at);
        }
        return;
    case SDL_EVENT_DROP_POSITION:
        // A drag over the window, at a point in its coordinates, as the
        // backend's MousePos is; the checklist's over the title bar at
        // a point above it. No window: not a drag
        if (e->drop.windowID) {
            b32 at = e->drop.x>=0 && e->drop.y>=0;
            gui_dragover(g, DRAG_OVER, e->drop.x, e->drop.y, at, p->dragload.kind,
                         p->dragload.n, p->dragload.dirs);
        }
        return;
    case SDL_EVENT_DROP_COMPLETE:
        // Dropped, or gone: it left the window, or was cancelled
        if (e->drop.windowID) {
            gui_dragover(g, DRAG_LEAVE, 0, 0, 0, 0, 0, 0);
        }
        return;
    #ifndef __APPLE__
    case SDL_EVENT_DROP_TEXT:
        // Linux's drags say nothing of what they hold, so the drop of
        // text, a line an event, could not be refused first
        if (e->drop.windowID) {
            gui_droptext(g);
        }
        return;
    #endif
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        gui_minimized(g, 0);
        gui_force(g);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        gui_scale(g, contentscale(p->window));
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_HIDDEN:
        gui_minimized(g, 1);
        break;
    case SDL_EVENT_WINDOW_OCCLUDED:
        // Nothing visible to draw, though the checklist draws anyway: it
        // runs behind other windows so as not to take the user's focus.
        if (!g->drive) {
            gui_minimized(g, 1);
        }
        break;
    }
    if (e->type==SDL_EVENT_WINDOW_MOVED || e->type==SDL_EVENT_WINDOW_RESIZED ||
            e->type==SDL_EVENT_WINDOW_MAXIMIZED || e->type==SDL_EVENT_WINDOW_RESTORED ||
            e->type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN ||
            e->type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
        sdlplaced(os, p);
    }
    // An input method's composition, which ImGui's backend ignores: the
    // core draws it (ime.cpp). It ends with typed text, which commits
    // it, or the window's focus lost, though SDL may not say so.
    if (e->type == SDL_EVENT_TEXT_EDITING) {
        gui_preedit(g, inistr(e->edit.text), e->edit.start, e->edit.length);
        return;
    } else if (e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_WINDOW_FOCUS_LOST) {
        gui_preedit(g, {}, 0, 0);
    } else if (e->type==SDL_EVENT_KEY_DOWN && composekey(e) && gui_composing(g)) {
        g->woke |= WOKE_OTHER;  // the input method's: Wayland's D-Bus path
        return;                 // passes them on (Cocoa and X11 don't)
    }
    if (e->type == SDL_EVENT_KEY_DOWN) {
        ImGuiKey k = ImGui_ImplSDL3_KeyEventToImGuiKey(e->key.key, e->key.scancode);
        if (ImGui::IsNamedKey(k)) {
            p->keysc[k - ImGuiKey_NamedKey_BEGIN] = (i32)e->key.scancode;
        }
        keyrepeat(p, &e->key);
    }
    if (ImGui_ImplSDL3_ProcessEvent(e)) {
        gui_input(g, inputkind(e));
    } else {
        g->woke |= WOKE_OTHER;
    }
}

static b32 os_guiwait(Os *os, i64 us)
{
    GuiSdl   *p = (GuiSdl *)os->gui;
    SDL_Event e;
    if (!SDL_WaitEventTimeout(&e, timeoutms(us))) {
        return 1;  // timed out
    }
    do {
        dispatch(os, p, &e);
    } while (SDL_PollEvent(&e));
    return 1;
}

static void os_guinewframe(Os *)
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
}

static void os_guipresent(Os *os, b32 present, u32 clear)
{
    GuiSdl     *p  = (GuiSdl *)os->gui;
    ImDrawData *dd = ImGui::GetDrawData();
    if (present) {
        i32 w = 0, h = 0;
        SDL_GetWindowSizeInPixels(p->window, &w, &h);
        p->glviewport(0, 0, w, h);
        p->glclearcolor((f32)(clear&255)/255, (f32)(clear>>8&255)/255,
                        (f32)(clear>>16&255)/255, 1);
        p->glclear(0x4000);  // GL_COLOR_BUFFER_BIT
        ImGui_ImplOpenGL3_RenderDrawData(dd);
        Gui *g = p->gui;
        if (g->shotpath.len && p->glreadpixels) {
            // The checklist's screenshot, bottom row first from GL
            Arena a   = g->frame;
            u8   *px  = allocbytes(&a, (iz)w*h*4);
            u8   *top = allocbytes(&a, (iz)w*h*4);
            p->glreadpixels(0, 0, w, h, 0x1908, 0x1401, px);  // RGBA, UNSIGNED_BYTE
            for (i32 y = 0; y < h; y++) {
                copybytes(top + (iz)y*w*4, px + (iz)(h-1-y)*w*4, (iz)w*4);
            }
            Str png = pngencode(&a, top, w, h);
            if (!os_write(g->os, a, g->shotpath, png)) {
                guilog(g, "could not write a screenshot");
            }
            g->shotpath = {};
        }
        SDL_GL_SwapWindow(p->window);
    } else if (dd->Textures) {
        // Glyphs may have been added to the atlas even though the
        // picture is unchanged, and must be uploaded all the same.
        for (i32 i = 0; i < dd->Textures->Size; i++) {
            ImTextureData *tex = (*dd->Textures)[i];
            if (tex->Status != ImTextureStatus_OK) {
                ImGui_ImplOpenGL3_UpdateTexture(tex);
            }
        }
    }
}

static void os_guiraise(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window) {
        return;
    }
    SDL_WindowFlags f = SDL_GetWindowFlags(p->window);
    if (f & SDL_WINDOW_HIDDEN) {
        SDL_ShowWindow(p->window);
    }
    if (f & SDL_WINDOW_MINIMIZED) {
        SDL_RestoreWindow(p->window);
    }
    if (!p->gui->drive) {
        SDL_RaiseWindow(p->window);
    }
}

// SDL's Wayland backend activates a window it shows with the token in
// the environment, then removes it from there. Elsewhere it would only
// linger, for the engine's commands to inherit.
// arenalint: frame ok, as token is kept in g
static void os_guitoken(Os *os, Str token)
{
    if (os->gui && wayland() && token.len) {
        Arena a = ((GuiSdl *)os->gui)->gui->frame;
        SDL_setenv_unsafe("XDG_ACTIVATION_TOKEN", cstr0(&a, token), 1);
    }
}

static void os_guiletfront(Os *, i64) {}

static void os_guiflash(Os *os, i32 how)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window || (how==FLASH_CANCEL && wayland())) {
        return;  // Wayland's cancel would itself ask for attention
    }
    SDL_FlashWindow(p->window, how==FLASH_CANCEL  ? SDL_FLASH_CANCEL :
                               how==FLASH_BRIEFLY ? SDL_FLASH_BRIEFLY :
                                                    SDL_FLASH_UNTIL_FOCUSED);
}

// A text key's scancode before it is first pressed (keysc): letters and
// digits by the layout, which the backend names them by, and the rest by
// the position its fallback names them by. Menukeys asks of zoom keys a
// frame before their first press, since a route holds from the next.
static SDL_Scancode sdlkeyscan(i32 key)
{
    if (key>=ImGuiKey_A && key<=ImGuiKey_Z) {
        return SDL_GetScancodeFromKey((SDL_Keycode)(SDLK_A + (key - ImGuiKey_A)), 0);
    } else if (key>=ImGuiKey_0 && key<=ImGuiKey_9) {
        return SDL_GetScancodeFromKey((SDL_Keycode)(SDLK_0 + (key - ImGuiKey_0)), 0);
    }
    switch (key) {
    case ImGuiKey_GraveAccent:  return SDL_SCANCODE_GRAVE;
    case ImGuiKey_Minus:        return SDL_SCANCODE_MINUS;
    case ImGuiKey_Equal:        return SDL_SCANCODE_EQUALS;
    case ImGuiKey_LeftBracket:  return SDL_SCANCODE_LEFTBRACKET;
    case ImGuiKey_RightBracket: return SDL_SCANCODE_RIGHTBRACKET;
    case ImGuiKey_Oem102:       return SDL_SCANCODE_NONUSBACKSLASH;
    case ImGuiKey_Backslash:    return SDL_SCANCODE_BACKSLASH;
    case ImGuiKey_Semicolon:    return SDL_SCANCODE_SEMICOLON;
    case ImGuiKey_Apostrophe:   return SDL_SCANCODE_APOSTROPHE;
    case ImGuiKey_Comma:        return SDL_SCANCODE_COMMA;
    case ImGuiKey_Period:       return SDL_SCANCODE_PERIOD;
    case ImGuiKey_Slash:        return SDL_SCANCODE_SLASH;
    case ImGuiKey_Space:        return SDL_SCANCODE_SPACE;
    default:                    return SDL_SCANCODE_UNKNOWN;
    }
}

static u32 os_guikeycp(Os *os, i32 key, b32 shift)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || key<ImGuiKey_NamedKey_BEGIN || key>=ImGuiKey_NamedKey_END) {
        return 0;
    }
    SDL_Scancode sc = (SDL_Scancode)p->keysc[key - ImGuiKey_NamedKey_BEGIN];
    sc = sc ? sc : sdlkeyscan(key);
    if (!sc) {
        return 0;
    }
    SDL_Keymod  mod = (shift ? SDL_KMOD_SHIFT : 0) | (SDL_GetModState() & SDL_KMOD_MODE);
    SDL_Keycode cp  = SDL_GetKeyFromScancode(sc, mod, 0);  // 1 drops mod
    return cp>=0x20 && cp!=0x7f && cp<0x110000 ? cp : 0;
}

// Wayland has no SDL_ClearComposition, and its xkb compose state takes
// a dead key even with Ctrl held, but restarting text input resets it,
// along with the input method's own state.
static void os_guiimereset(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window || !SDL_TextInputActive(p->window)) {
        return;
    }
    #ifdef __APPLE__
    macdiscarding = 1;
    macdiscard(p->window);
    #endif
    SDL_ClearComposition(p->window);
    SDL_StopTextInput(p->window);
    SDL_StartTextInput(p->window);
    #ifdef __APPLE__
    macdiscarding = 0;
    macimedropped();
    #endif
}

static b32 os_guialtgr(Os *)
{
    return (SDL_GetModState() & SDL_KMOD_MODE) != 0;
}

static b32 os_guifocused(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window) {
        return 0;
    }
    SDL_WindowFlags f = SDL_GetWindowFlags(p->window);
    return (f & SDL_WINDOW_INPUT_FOCUS) && !(f & SDL_WINDOW_MINIMIZED);
}

// A toast's text as the platforms take it: valid UTF-8 without NULs,
// what is not replaced (U+FFFD), at most max bytes, cut on a code point,
// null-terminated.
static char const *toastclean(Arena *a, Str s, iz max)
{
    Buf b(a, max+1);
    for (iz i = 0; i < s.len;) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        Str ch = c>0 && (c<0xd800 || c>0xdfff) ? Str{s.data+at, i-at}
                                               : Str("\xef\xbf\xbd");
        if (b.len+ch.len > max) {
            break;
        }
        print(&b, ch);
    }
    putbyte(&b, 0);
    return finish(&b).cdata;
}

static i64 os_guirefresh(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    SDL_DisplayMode const *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(p->window));
    f32 hz = m && m->refresh_rate>1 ? m->refresh_rate : 60;
    return (i64)(1e6f / hz);
}

static void os_guiinject(Os *os, GuiEvent *ge)
{
    GuiSdl   *p  = (GuiSdl *)os->gui;
    SDL_Event e  = {};
    if (ge->kind == GEV_TRAY) {
        // As a pick from its menu sends it, tray or not
        e.type      = p->trayevent;
        e.user.code = (i32)ge->x;
        SDL_PushEvent(&e);
        return;
    } else if (ge->kind == GEV_FLAGPASTE) {
        #ifdef __APPLE__
        macflagpaste(ge);
        #else
        ge->x = -1;
        #endif
        return;
    } else if (ge->kind == GEV_CLIPRACE) {
        #ifdef __APPLE__
        macliprace(p->window, ge);
        #else
        ge->x = -1;
        #endif
        return;
    } else if (ge->kind == GEV_CLIPOWN) {
        #ifdef __APPLE__
        macclipown(ge);
        #else
        ge->x = -1;
        #endif
        return;
    } else if (ge->kind == GEV_NSTEXT) {
        #ifdef __APPLE__
        if (p->window) {
            macnstext(p->window, ge);
        } else {
            ge->x = -2;
        }
        #else
        ge->x = -1;
        #endif
        return;
    } else if (ge->kind == GEV_TOAST) {
        // As the platform's click or refusal sends it
        e.type       = p->toastevent;
        e.user.code  = (i32)ge->x;
        e.user.data1 = ge->y!=0 ? (void *)(ge->text.len ? ge->text.cdata : "refused") : 0;
        SDL_PushEvent(&e);
        return;
    } else if (!p->window) {
        return;
    }
    u32 id = SDL_GetWindowID(p->window);
    switch (ge->kind) {
    case GEV_MOVE:
        e.type            = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = id;
        e.motion.which    = 1;
        e.motion.x        = ge->x;
        e.motion.y        = ge->y;
        break;
    case GEV_BUTTON:
        e.type            = ge->down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = id;
        e.button.which    = 1;
        e.button.button   = ge->button==4 ? SDL_BUTTON_X2
                          : ge->button==3 ? SDL_BUTTON_X1
                          : ge->button==2 ? SDL_BUTTON_MIDDLE
                          : ge->button ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        e.button.down     = ge->down;
        e.button.clicks   = 1;
        e.button.x        = ge->x;
        e.button.y        = ge->y;
        break;
    case GEV_WHEEL:
        e.type           = SDL_EVENT_MOUSE_WHEEL;
        e.wheel.windowID = id;
        e.wheel.which    = 1;
        e.wheel.y        = ge->y;
        e.wheel.mouse_x  = ge->x;
        break;
    case GEV_KEY: {
        static struct { SDL_Keycode key; SDL_Scancode scan; } keys[] = {
            {SDLK_TAB,    SDL_SCANCODE_TAB},
            {SDLK_LCTRL,  SDL_SCANCODE_LCTRL},
            {SDLK_ESCAPE, SDL_SCANCODE_ESCAPE},
            {SDLK_RETURN, SDL_SCANCODE_RETURN},
            {SDLK_C,      SDL_SCANCODE_C},
            {SDLK_LSHIFT, SDL_SCANCODE_LSHIFT},
            {SDLK_A,      SDL_SCANCODE_A},
            {SDLK_END,    SDL_SCANCODE_END},
            {SDLK_LGUI,   SDL_SCANCODE_LGUI},
            {SDLK_EQUALS, SDL_SCANCODE_EQUALS},
            {SDLK_MINUS,  SDL_SCANCODE_MINUS},
            {SDLK_0,      SDL_SCANCODE_0},
            {SDLK_F,      SDL_SCANCODE_F},
            {SDLK_G,      SDL_SCANCODE_G},
            {SDLK_T,      SDL_SCANCODE_T},
            {SDLK_R,      SDL_SCANCODE_R},
            {SDLK_UP,     SDL_SCANCODE_UP},
            {SDLK_DOWN,   SDL_SCANCODE_DOWN},
            {SDLK_V,      SDL_SCANCODE_V},
            {SDLK_B,      SDL_SCANCODE_B},
            {SDLK_2,      SDL_SCANCODE_2},
            {SDLK_COMMA,  SDL_SCANCODE_COMMA},
            {SDLK_S,      SDL_SCANCODE_S},
            {SDLK_GRAVE,  SDL_SCANCODE_GRAVE},
            {SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE},
            {SDLK_LEFT,   SDL_SCANCODE_LEFT},
            {SDLK_D,      SDL_SCANCODE_D},
            {SDLK_K,      SDL_SCANCODE_K},
            {SDLK_O,      SDL_SCANCODE_O},
            {SDLK_W,      SDL_SCANCODE_W},
            {SDLK_F3,     SDL_SCANCODE_F3},
            {SDLK_F10,    SDL_SCANCODE_F10},
            {SDLK_Z,      SDL_SCANCODE_Z},
            {SDLK_RIGHT,  SDL_SCANCODE_RIGHT},
            {SDLK_LEFTBRACKET,  SDL_SCANCODE_LEFTBRACKET},
            {SDLK_RIGHTBRACKET, SDL_SCANCODE_RIGHTBRACKET},
            {SDLK_L,      SDL_SCANCODE_L},
            {SDLK_F1,     SDL_SCANCODE_F1},
            {SDLK_DELETE, SDL_SCANCODE_DELETE},
            {SDLK_F5,     SDL_SCANCODE_F5},
            {SDLK_F6,     SDL_SCANCODE_F6},
            {SDLK_F9,     SDL_SCANCODE_F9},
            {SDLK_F11,    SDL_SCANCODE_F11},
        };
        e.type         = ge->down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = id;
        e.key.key      = keys[ge->key].key;
        e.key.scancode = keys[ge->key].scan;
        e.key.mod      = (SDL_Keymod)((ge->ctrl ? SDL_KMOD_LCTRL : 0) |
                                      (ge->shift ? SDL_KMOD_LSHIFT : 0) |
                                      (ge->alt ? SDL_KMOD_LALT : 0) |
                                      (ge->cmd ? SDL_KMOD_LGUI : 0));
        e.key.down     = ge->down;
    } break;
    case GEV_TEXT:
        e.type          = SDL_EVENT_TEXT_INPUT;
        e.text.windowID = id;
        e.text.text     = ge->text.cdata;  // a literal: outlives dispatch
        break;
    case GEV_EDITING:
        e.type          = SDL_EVENT_TEXT_EDITING;
        e.edit.windowID = id;
        e.edit.text     = ge->text.cdata;  // a literal: outlives dispatch
        e.edit.start    = (i32)ge->x;
        e.edit.length   = (i32)ge->y;
        break;
    case GEV_RESIZE:
        SDL_SetWindowSize(p->window, (i32)ge->x, (i32)ge->y);
        return;
    case GEV_MODALSIZE:
        // What SDL sends from macOS's live-resize loop, 60 times a second
        // while the user drags: the watch draws from these. Paced, and the
        // main loop kept waiting, as in the real loop: no frame of its own
        // comes between them, only after, for the exposes left queued.
        for (i32 i = 0; i < (i32)ge->x; i++) {
            if (i) {
                SDL_Delay(16);
            }
            SDL_Event x = {};
            x.type            = SDL_EVENT_WINDOW_EXPOSED;
            x.window.windowID = id;
            x.window.data1    = 1;
            SDL_PushEvent(&x);
        }
        return;
    case GEV_DPI:
        return;  // a new scale needs another monitor
    case GEV_CLOSE:
        e.type            = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        e.window.windowID = id;
        break;
    case GEV_MINIMIZE:
        SDL_MinimizeWindow(p->window);
        return;
    case GEV_SYSTHEME:
        // As SDL reports a change, which the pretense then answers
        p->drivetheme = ge->x<0 ? 0 : ge->x>0 ? 2 : 1;
        e.type = SDL_EVENT_SYSTEM_THEME_CHANGED;
        break;
    case GEV_DROP: {
        // An event a path, as SDL sends a drop of several files, each
        // path ending in a NUL, outliving dispatch
        char const *path = ge->text.cdata;
        char const *end  = path + ge->text.len;
        e.type             = SDL_EVENT_DROP_FILE;
        e.drop.windowID    = id;
        e.drop.x           = ge->down ? ge->x : -1;  // else at no point
        e.drop.y           = ge->down ? ge->y : -1;
        e.common.timestamp = SDL_GetTicksNS();
        for (; path < end; path += SDL_strlen(path) + 1) {
            e.drop.data = path;
            SDL_PushEvent(&e);
        }
    } return;
    case GEV_DRAG: {
        #ifdef __APPLE__
        // Through the window's own dragging methods, which read what it
        // holds and may refuse it
        macdrag(p, ge);
        #else
        // As SDL sends a drag, every event at its point (the title bar's
        // above the window): positions as it moves, then as it drops,
        // its files (or text) and its end, or its end alone as it
        // leaves. What it holds is never said before the drop, so the
        // platform is never told to refuse it.
        e.drop.windowID    = id;
        e.drop.x           = ge->x;
        e.drop.y           = ge->y;
        e.common.timestamp = SDL_GetTicksNS();
        if (ge->button == 1) {
            e.type = SDL_EVENT_DROP_POSITION;
            SDL_PushEvent(&e);
        } else if (ge->button == 2) {
            char const *item = ge->text.cdata;  // NUL-separated, outliving dispatch
            char const *end  = item + ge->text.len;
            e.type = ge->key ? SDL_EVENT_DROP_TEXT : SDL_EVENT_DROP_FILE;
            for (; item && item<end; item += SDL_strlen(item) + 1) {
                e.drop.data = item;
                SDL_PushEvent(&e);
            }
        }
        if (ge->button != 1) {
            e.type      = SDL_EVENT_DROP_COMPLETE;
            e.drop.data = 0;
            SDL_PushEvent(&e);
        }
        ge->x = -1;
        #endif
    } return;
    }
    e.common.timestamp = SDL_GetTicksNS();
    SDL_PushEvent(&e);
}

static b32 os_guitheme(Os *os, b32 dark)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window) {
        return 0;
    }
    #ifdef __APPLE__
    if (p->framedark == dark) {
        return 1;
    }
    SDL_PropertiesID props = SDL_GetWindowProperties(p->window);
    void *win = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, 0);
    void *cls = objc_getClass("NSAppearance");
    if (!win || !cls) {
        return 0;
    }
    using Send = void *(*)(void *, void *, void *);
    Send  send = (Send)(void *)objc_msgSend;
    void *name = dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
    void *look = send(cls, sel_registerName("appearanceNamed:"), name);
    if (!look) {
        return 0;
    }
    send(win, sel_registerName("setAppearance:"), look);
    p->framedark = dark;
    return 1;
    #else
    return 0;  // the window manager's
    #endif
}

static void os_guished(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || !p->window) {
        return;
    }
    sdlplaced(os, p);  // where it opens again
    SDL_RemoveEventWatch(sdlwatch, p);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    SDL_GL_DestroyContext(p->gl);
    SDL_DestroyWindow(p->window);
    p->window = 0;
    p->gl     = 0;
    p->waiter = SDL_CreateWindow("", 1, 1, SDL_WINDOW_HIDDEN);
    #ifdef __APPLE__
    if (p->tray) {
        dockicon(0);  // the menu bar icon is the way back
    }
    #endif
}

// A pick from the tray icon's menu, through the queue: it may come from
// inside the system's menu loop.
static void SDLCALL traypick(void *ud, SDL_TrayEntry *)
{
    #ifdef __APPLE__
    if (macinert) {
        return;  // a real pick, which a checklist ignores (machandsoff)
    }
    #endif
    TrayItem *t = (TrayItem *)ud;
    SDL_Event e = {};
    e.type      = t->p->trayevent;
    e.user.code = t->item;
    SDL_PushEvent(&e);
}

// arenalint: frame ok, as tip is a literal
static b32 os_trayopen(Os *os, Str tip)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p || p->tray) {
        return p && p->tray;
    }
    Arena        a    = p->gui->frame;
    SDL_Surface *icon = appicon(a, 32);
    p->tray = SDL_CreateTray(icon, cstr0(&a, tip));
    SDL_DestroySurface(icon);
    SDL_TrayMenu *menu = p->tray ? SDL_CreateTrayMenu(p->tray) : 0;
    if (!menu) {
        char const *why = SDL_GetError();
        guilog(p->gui, concat(&a, "no tray icon: ", {(u8 *)why, (iz)__builtin_strlen(why)}));
        if (p->tray) {
            SDL_DestroyTray(p->tray);
            p->tray = 0;
        }
        return 0;
    }
    static char const *labels[] = {"Open Prospero", "Stop all sessions", "Quit Prospero"};
    for (i32 i = 0; i < countof(labels); i++) {
        p->items[i].p    = p;
        p->items[i].item = i;
        SDL_TrayEntry *e = SDL_InsertTrayEntryAt(menu, -1, labels[i], SDL_TRAYENTRY_BUTTON);
        if (e) {
            SDL_SetTrayEntryCallback(e, traypick, &p->items[i]);
        }
    }
    return 1;
}

static void os_trayclose(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (p && p->tray) {
        SDL_DestroyTray(p->tray);
        p->tray = 0;
    }
}

// The save dialog's answer, from whichever thread SDL gives it on.
struct SdlSave {
    Mailbox *mb;
    u32      type;
    u64      id;
};

static void SDLCALL savedone(void *ud, char const * const *files, int)
{
    SdlSave *s    = (SdlSave *)ud;
    Str      path = {};
    if (!files) {
        path = Str("\0");  // no dialog after all: no desktop portal, nor zenity
    } else if (files[0]) {
        path = {(u8 *)files[0], (iz)SDL_strlen(files[0])};
    }
    mailpost(s->mb, s->type, s->id, path, 1);  // empty: cancelled
    SDL_free(s);
}

// A sheet over the window on macOS, the desktop portal's dialog (or
// zenity's) on Linux: each answers later, the loop running meanwhile.
// It starts in the Documents folder, the file named.
static b32 os_guisave(Os *os, Arena scratch, Str title, Str name, Mailbox *mb,
                      u32 type, u64 id)
{
    GuiSdl  *p = (GuiSdl *)os->gui;
    SdlSave *s = (SdlSave *)SDL_malloc(sizeof(SdlSave));
    if (!p || !p->window || !s) {
        SDL_free(s);
        return 0;
    }
    s->mb   = mb;
    s->type = type;
    s->id   = id;
    char const *docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    Str         dir  = docs ? Str{(u8 *)docs, (iz)SDL_strlen(docs)} : Str{};
    Str         at   = dir.len ? join(&scratch, dir, name) : name;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, p->window);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, cstr(&scratch, title));
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, cstr(&scratch, at));
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_SAVEFILE, savedone, s, props);
    SDL_DestroyProperties(props);
    return 1;
}

// The same for a file to open, a raw log or a file to attach, answered as
// savedone does.
static b32 os_guiopenfile(Os *os, Arena scratch, Str title, i32 kind, Mailbox *mb,
                          u32 type, u64 id)
{
    static SDL_DialogFileFilter const logs[] = {
        {"Session logs (*.jsonl)", "jsonl"},
        {"All files", "*"},
    };
    static SDL_DialogFileFilter const attach[] = {
        {"All files", "*"},
        {"Images (*.png, *.jpg, *.gif, *.webp, *.bmp)", "png;jpg;jpeg;gif;webp;bmp"},
    };
    SDL_DialogFileFilter const *filters = kind==OPEN_ATTACH ? attach : logs;
    GuiSdl  *p = (GuiSdl *)os->gui;
    SdlSave *s = (SdlSave *)SDL_malloc(sizeof(SdlSave));
    if (!p || !p->window || !s) {
        SDL_free(s);
        return 0;
    }
    s->mb   = mb;
    s->type = type;
    s->id   = id;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, (void *)filters);
    #ifdef __APPLE__
    // Cocoa's panel has no list of filters, and a "*" among them turns
    // filtering off: logs or images only
    i64 nfilters = 1;
    #else
    i64 nfilters = 2;
    #endif
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, nfilters);
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, p->window);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, cstr(&scratch, title));
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, savedone, s, props);
    SDL_DestroyProperties(props);
    return 1;
}

// No watch of WSL's distros but on Windows.
static b32 os_guiwslwatch(Os *, Arena *, Mailbox *, u32)
{
    return 0;
}

static Str os_guimap(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return {};
    }
    i32 fd = open(cstr(&scratch, path), O_RDONLY|O_CLOEXEC);
    if (fd < 0) {
        return {};
    }
    struct stat st;
    void       *p = MAP_FAILED;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size>0) {
        p = mmap(0, (uz)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    }
    close(fd);
    return p==MAP_FAILED ? Str{} : Str{(u8 *)p, (iz)st.st_size};
}

static void os_guiunmap(Os *, Str data)
{
    if (data.len) {
        munmap(data.data, (uz)data.len);
    }
}


// The built-in model's needs: cores, memory, disk, and no throttling

#ifdef __APPLE__
static i64 sysctlint(char const *name)
{
    i64 v   = 0;
    uz  len = sizeof(v);
    if (sysctlbyname(name, &v, &len, 0, 0) || !len || len>sizeof(v)) {
        return 0;
    }
    if (len == 4) {
        i32 w = 0;
        copybytes(&w, &v, 4);
        return w;
    }
    return v;
}

static i32 os_guicores(Os *, Arena)
{
    i64 n = sysctlint("hw.perflevel0.physicalcpu");  // Apple silicon's P cores
    n = n>0 ? n : sysctlint("hw.physicalcpu");
    return n>0 && n<4096 ? (i32)n : 1;
}

static i64 os_guiram(Os *)
{
    return sysctlint("hw.memsize");
}
#else
// A small sysfs file's text, or a null string.
static Str sysfsread(Arena *a, char const *path)
{
    i32 fd = open(path, O_RDONLY|O_CLOEXEC);
    if (fd < 0) {
        return {};
    }
    u8 *buf = alloc<u8>(a, 4096);
    iz  n   = read(fd, buf, 4096);
    close(fd);
    return n>0 ? Str(buf, n) : Str{};
}

// Whether cpu is in a list such as "0-7,16-23", the kernel's cpulist.
static b32 incpulist(Str list, i64 cpu)
{
    while (list.len) {
        Cut c  = cut(list, ',');
        list   = c.tail;
        Cut r  = cut(trim(c.head), '-');
        i64 lo = parseint(trim(r.head)).val;
        i64 hi = r.ok ? parseint(trim(r.tail)).val : lo;
        if (cpu>=lo && cpu<=hi) {
            return 1;
        }
    }
    return 0;
}

// Physical cores: the logical processors that come first among their
// core's siblings, and on a hybrid Intel processor only the P cores'
// (cpu_core's), else 1.
static i32 os_guicores(Os *, Arena scratch)
{
    i64 cpus = sysconf(_SC_NPROCESSORS_ONLN);
    Str pcore = sysfsread(&scratch, "/sys/devices/cpu_core/cpus");
    i32 n = 0;
    for (i64 i = 0; i < cpus && i < 4096; i++) {
        Arena a = scratch;
        Buf   b(&a, 96);
        print(&b, "/sys/devices/system/cpu/cpu");
        print(&b, i);
        print(&b, "/topology/thread_siblings_list");
        putbyte(&b, 0);
        Str sib = sysfsread(&a, (char const *)finish(&b).data);
        if (!sib.len) {
            continue;  // offline, or not there to say
        }
        Cut first = cut(cut(trim(sib), ',').head, '-');
        if (parseint(trim(first.head)).val==i && (!pcore.len || incpulist(trim(pcore), i))) {
            n++;
        }
    }
    if (!n && cpus>0) {
        n = (i32)(cpus<4096 ? cpus : 4096);
    }
    return n>0 ? n : 1;
}

static i64 os_guiram(Os *)
{
    i64 pages = sysconf(_SC_PHYS_PAGES);
    i64 size  = sysconf(_SC_PAGESIZE);
    return pages>0 && size>0 ? pages*size : 0;
}
#endif

static i64 os_guidiskfree(Os *, Arena scratch, Str path)
{
    struct statvfs v;
    if (hasnul(path) || statvfs(cstr(&scratch, path), &v)) {
        return -1;
    }
    return (i64)v.f_bavail * (i64)v.f_frsize;
}

#ifdef __APPLE__
// Interactive QoS, which the scheduler keeps on the performance cores:
// a worker left on an efficiency core holds up every barrier.
static void os_guithreadfast(Os *)
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
}
#else
static void os_guithreadfast(Os *) {}
#endif

#ifdef __APPLE__
// NSProcessInfo's activity for work the user asked for, which keeps
// App Nap from slowing the process while its window is hidden, but lets
// the system sleep when idle (NSActivityUserInitiatedAllowingIdleSystemSleep).
static void *busytoken;

static void os_guibusy(Os *, b32 on)
{
    using Get   = void *(*)(void *, void *);
    using Cstr  = void *(*)(void *, void *, char const *);
    using Begin = void *(*)(void *, void *, u64, void *);
    using End   = void  (*)(void *, void *, void *);
    if (on == (busytoken != 0)) {
        return;
    }
    void *pool = objc_autoreleasePoolPush();
    void *info = ((Get)(void *)objc_msgSend)(objc_getClass("NSProcessInfo"),
                                             sel_registerName("processInfo"));
    if (on) {
        void *why = ((Cstr)(void *)objc_msgSend)(objc_getClass("NSString"),
                                                 sel_registerName("stringWithUTF8String:"),
                                                 "Running the built-in model");
        void *t = ((Begin)(void *)objc_msgSend)(info,
                                                sel_registerName("beginActivityWithOptions:reason:"),
                                                0x00EFFFFFull, why);
        busytoken = t ? ((Get)(void *)objc_msgSend)(t, sel_registerName("retain")) : 0;
    } else {
        ((End)(void *)objc_msgSend)(info, sel_registerName("endActivity:"), busytoken);
        ((Get)(void *)objc_msgSend)(busytoken, sel_registerName("release"));
        busytoken = 0;
    }
    objc_autoreleasePoolPop(pool);
}
#else
static void os_guibusy(Os *, b32) {}
#endif

#if defined(__linux__) && defined(__aarch64__)
static b32 os_guiarmdot(Os *)
{
    return !!(getauxval(AT_HWCAP) & (1ul<<20));  // HWCAP_ASIMDDP
}
#else
static b32 os_guiarmdot(Os *)
{
    return 1;  // Apple's processors all have it, and x86 doesn't ask
}
#endif

#ifdef __APPLE__
// CoreText's cascade list from Helvetica, the fonts it falls back on, in
// the order of the user's preferred languages (System Settings, Language
// & Region): each named by its file, and its face in a collection by its
// PostScript name. CoreText and CoreFoundation are loaded at run time,
// as http_httplib.cpp loads Security.
static Slice<FontFile> os_guifonts(Os *, Arena *a, Arena, Str)
{
    using Ref = void const *;
    i32   flags = RTLD_LAZY|RTLD_LOCAL;
    void *cf    = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", flags);
    void *ct    = dlopen("/System/Library/Frameworks/CoreText.framework/CoreText", flags);
    if (!cf || !ct) {
        return {};
    }
    auto strnew  = (Ref (*)(Ref, char const *, u32))dlsym(cf, "CFStringCreateWithCString");
    auto strget  = (bool (*)(Ref, char *, long, u32))dlsym(cf, "CFStringGetCString");
    auto langs   = (Ref (*)())dlsym(cf, "CFLocaleCopyPreferredLanguages");
    auto count   = (long (*)(Ref))dlsym(cf, "CFArrayGetCount");
    auto at      = (Ref (*)(Ref, long))dlsym(cf, "CFArrayGetValueAtIndex");
    auto urlpath = (bool (*)(Ref, bool, u8 *, long))dlsym(cf, "CFURLGetFileSystemRepresentation");
    auto release = (void (*)(Ref))dlsym(cf, "CFRelease");
    auto fontnew = (Ref (*)(Ref, f64, Ref))dlsym(ct, "CTFontCreateWithName");
    auto cascade = (Ref (*)(Ref, Ref))dlsym(ct, "CTFontCopyDefaultCascadeListForLanguages");
    auto attr    = (Ref (*)(Ref, Ref))dlsym(ct, "CTFontDescriptorCopyAttribute");
    Ref *urlkey  = (Ref *)dlsym(ct, "kCTFontURLAttribute");
    Ref *namekey = (Ref *)dlsym(ct, "kCTFontNameAttribute");
    if (!strnew || !strget || !langs || !count || !at || !urlpath || !release ||
        !fontnew || !cascade || !attr || !urlkey || !namekey) {
        return {};
    }
    u32 const utf8 = 0x08000100;  // kCFStringEncodingUTF8
    Slice<FontFile> r = {};
    Ref name = strnew(0, "Helvetica", utf8);
    Ref font = name ? fontnew(name, 12, 0) : 0;
    Ref pref = langs();
    Ref list = font ? cascade(font, pref) : 0;
    for (long i = 0; list && i < count(list); i++) {
        Ref desc = at(list, i);
        Ref url  = attr(desc, *urlkey);
        Ref ps   = attr(desc, *namekey);
        u8   path[4096];
        char psname[256];
        if (url && urlpath(url, true, path, sizeof(path)) &&
            ps && strget(ps, psname, sizeof(psname), utf8)) {
            FontFile ff = {};
            ff.path   = clone(a, Str{path, (iz)__builtin_strlen((char *)path)});
            ff.psname = clone(a, Str{(u8 *)psname, (iz)__builtin_strlen(psname)});
            r = push(a, r, ff);
        }
        if (url) release(url);
        if (ps) release(ps);
    }
    if (list) release(list);
    if (pref) release(pref);
    if (font) release(font);
    if (name) release(name);
    return r;
}
#else
// fontconfig's choice for each language, the locale's first ($LANGUAGE,
// else $LC_ALL, $LC_CTYPE or $LANG): fc-match, which follows the user's
// own fontconfig settings, and gives the face in a collection.
static Slice<FontFile> os_guifonts(Os *os, Arena *a, Arena scratch, Str statedir)
{
    Str loc     = {};
    Str names[] = {"LANGUAGE", "LC_ALL", "LC_CTYPE", "LANG"};
    for (Str v : names) {
        loc = os_getenv(os, &scratch, v);
        if (loc.len) {
            break;
        }
    }
    // Often unset, or C: no language
    Str lang = loc.len>=2 ? takehead(loc, 2) : Str{};
    Str first = lang=="ja" ? Str("ja") : lang=="ko" ? Str("ko") :
                lang!="zh" ? Str{} :
                find(loc, "TW")>=0 || find(loc, "HK")>=0 || find(loc, "MO")>=0 ||
                find(loc, "Hant")>=0 ? Str("zh-tw") : Str("zh-cn");
    Str langs[] = {first, "zh-cn", "ja", "ko", "zh-tw"};

    // The mailbox in a region of its own: an fc-match given up on (stuck
    // past its kill, as on a dead network font directory) may still post
    // to it from its reader and waiter threads, so then it is never
    // released, unlike this thread's scratch
    Region *mr = os_reserve(os, 1<<20);
    if (!mr) {
        return {};
    }
    Arena      ma = newarena(mr);
    DeployConf c  = {};
    c.localstate = statedir;
    Deploy d = {};
    d.os   = os;
    d.conf = &c;
    d.mb   = newmailbox(&ma, 1<<16, 0, 0);
    d.env  = os_environ(os, &scratch);
    if (!d.mb) {
        os_release(os, mr);
        return {};
    }
    b32             stuck = 0;
    Slice<FontFile> r     = {};
    for (iz i = 0; i < countof(langs); i++) {
        if (!langs[i].len || (i && langs[i]==first)) {
            continue;
        }
        Slice<Str> argv = {};
        argv = push(&scratch, argv, Str("fc-match"));
        argv = push(&scratch, argv, Str("-f"));
        argv = push(&scratch, argv, Str("%{file}\n%{index}\n"));
        argv = push(&scratch, argv, concat(&scratch, ":lang=", langs[i]));
        DeployRun run = deployrun(&d, &scratch, argv, 5*SEC);
        Cut       l   = cut(run.out, '\n');
        stuck |= run.timeout;
        if (run.code || !l.head.len) {
            continue;
        }
        FontFile ff = {};
        ff.path  = clone(a, l.head);
        ff.index = (i32)parseint(trim(cut(l.tail, '\n').head)).val;
        r = push(a, r, ff);
    }
    if (!stuck) {
        os_release(os, mr);
    }
    return r;
}
#endif


// Spell checking

#ifdef __APPLE__
// NSSpellChecker, asked of each language in turn, explicitly: with none
// it would guess the language of the one word it is given. Only names
// from its availableLanguages are passed, since an exception it might
// raise for another can't unwind through C++ (a11y_macos.cpp).
enum { MACSPELL_LANGS = 8 };
static struct {
    void *checker;
    iz    doctag;
    void *langs[MACSPELL_LANGS];  // NSString, retained
    i32   nlangs;
} macspell;

// The NSString in avail of tag as given, else of its language alone, or
// null if neither is there.
static void *macspellfind(void *avail, Str tag)
{
    iz    n    = objcsend<iz>(avail, "count");
    Str   lang = spelllang(tag);
    void *alt  = 0;
    for (iz i = 0; i < n; i++) {
        void       *s = objcsend<void *>(avail, "objectAtIndex:", (uz)i);
        char const *c = cstring(s);
        Str         name = c ? Str{(u8 *)c, (iz)__builtin_strlen(c)} : Str{};
        if (name == tag) {
            return s;
        } else if (!alt && name==lang) {
            alt = s;
        }
    }
    return alt;
}

static void macspelladd(void *s)
{
    for (i32 i = 0; i < macspell.nlangs; i++) {
        if (objcsend<ObjcBool>(macspell.langs[i], "isEqualToString:", s)) {
            return;
        }
    }
    if (s && macspell.nlangs<MACSPELL_LANGS) {
        macspell.langs[macspell.nlangs++] = objcsend<void *>(s, "retain");
    }
}

static void os_spellclose(Os *)
{
    for (i32 i = 0; i < macspell.nlangs; i++) {
        objcsend<void>(macspell.langs[i], "release");
    }
    macspell = {};
}

static Str os_spellopen(Os *os, Arena *a, Arena scratch, Str langs)
{
    os_spellclose(os);
    void *pool  = objc_autoreleasePoolPush();
    void *cls   = objc_getClass("NSSpellChecker");
    void *sc    = cls ? objcsend<void *>(cls, "sharedSpellChecker") : 0;
    void *avail = sc ? objcsend<void *>(sc, "availableLanguages") : 0;
    if (avail) {
        Slice<Str> tags = spelltags(&scratch, langs);
        if (tags.len) {
            for (iz i = 0; i < tags.len; i++) {
                Str t = spelltag(&scratch, tags[i], '_');
                macspelladd(t.len ? macspellfind(avail, t) : 0);
            }
        } else if (objcsend<ObjcBool>(sc, "automaticallyIdentifiesLanguages")) {
            // "Automatic by Language": the user's preferred languages
            // (Language & Region), since the checker's own
            // userPreferredLanguages is then every dictionary it has,
            // and some dictionary takes nearly any word
            void *loc  = objc_getClass("NSLocale");
            void *pref = loc ? objcsend<void *>(loc, "preferredLanguages") : 0;
            iz    n    = pref ? objcsend<iz>(pref, "count") : 0;
            for (iz i = 0; i < n; i++) {
                void       *s = objcsend<void *>(pref, "objectAtIndex:", (uz)i);
                char const *c = cstring(s);
                Str         t = c ? Str{(u8 *)c, (iz)__builtin_strlen(c)} : Str{};
                t = spelltag(&scratch, t, '_');
                macspelladd(t.len ? macspellfind(avail, t) : 0);
            }
        } else {
            char const *c = cstring(objcsend<void *>(sc, "language"));
            Str         t = c ? Str{(u8 *)c, (iz)__builtin_strlen(c)} : Str{};
            macspelladd(t.len ? macspellfind(avail, t) : 0);
        }
    }
    Str r = {};
    if (macspell.nlangs) {
        macspell.checker = sc;
        macspell.doctag  = objcsend<iz>(cls, "uniqueSpellDocumentTag");  // a class method
        for (i32 i = 0; i < macspell.nlangs; i++) {
            char const *c = cstring(macspell.langs[i]);
            Str         t = c ? Str{(u8 *)c, (iz)__builtin_strlen(c)} : Str{};
            r = i ? concat(a, concat(a, r, ";"), t) : clone(a, t);
        }
    }
    objc_autoreleasePoolPop(pool);
    return r;
}

static b32 os_spellok(Os *, Arena, Str word)
{
    if (!macspell.checker) {
        return 1;
    }
    b32   ok   = 0;
    void *pool = objc_autoreleasePoolPush();
    void *s    = nsstringn(word);
    if (!s) {
        ok = 1;  // not UTF-8: no word to judge
    }
    for (i32 i = 0; !ok && i<macspell.nlangs; i++) {
        NsRange r = objcsend<NsRange>(
            macspell.checker,
            "checkSpellingOfString:startingAt:language:wrap:inSpellDocumentWithTag:wordCount:",
            s, (iz)0, macspell.langs[i], (ObjcBool)0, macspell.doctag, (iz *)0
        );
        ok = r.loc==NSNOTFOUND || !r.len;
    }
    objc_autoreleasePoolPop(pool);
    return ok;
}

static Slice<Str> os_spellguess(Os *, Arena *a, Arena, Str word, i32 max)
{
    Slice<Str> r = {};
    if (!macspell.checker) {
        return r;
    }
    void *pool = objc_autoreleasePoolPush();
    void *s    = nsstringn(word);
    NsRange all = {0, s ? objcsend<uz>(s, "length") : 0};
    for (i32 i = 0; s && i<macspell.nlangs; i++) {
        void *g = objcsend<void *>(
            macspell.checker, "guessesForWordRange:inString:language:inSpellDocumentWithTag:",
            all, s, macspell.langs[i], macspell.doctag
        );
        iz n = g ? objcsend<iz>(g, "count") : 0;
        for (iz j = 0; j<n && r.len<max; j++) {
            char const *c = cstring(objcsend<void *>(g, "objectAtIndex:", (uz)j));
            Str         t = c ? Str{(u8 *)c, (iz)__builtin_strlen(c)} : Str{};
            b32         dup = !t.len;
            for (iz k = 0; !dup && k<r.len; k++) {
                dup = r[k] == t;
            }
            if (!dup) {
                r = push(a, r, clone(a, t));
            }
        }
    }
    objc_autoreleasePoolPop(pool);
    return r;
}

static void os_spelllearn(Os *, Arena, Str word)
{
    if (!macspell.checker) {
        return;
    }
    void *pool = objc_autoreleasePoolPush();
    void *s    = nsstringn(word);
    if (s) {
        objcsend<void>(macspell.checker, "learnWord:", s);
    }
    objc_autoreleasePoolPop(pool);
}
#elif defined(__linux__)
// Enchant, loaded as libdbus is (dlopen), which picks a backend for each
// language (Hunspell's dictionaries, usually) and keeps the user's own
// word list, shared with the other programs that use it. The table and
// broker are loaded on first use, on the GUI's thread; Enchant itself
// isn't thread-safe.
enum { LNXSPELL_LANGS = 8 };
static struct {
    b32   tried;
    void *(*init)();                                       // broker_init
    void  (*brokerfree)(void *);
    i32   (*exists)(void *broker, char const *tag);        // broker_dict_exists
    void *(*request)(void *broker, char const *tag);       // broker_request_dict
    void  (*dictfree)(void *broker, void *dict);           // broker_free_dict
    i32   (*check)(void *dict, char const *, iz);          // 0 for right
    char **(*suggest)(void *dict, char const *, iz, uz *);
    void  (*freelist)(void *dict, char **);
    void  (*add)(void *dict, char const *, iz);            // the user's list
    void *broker;
    void *dicts[LNXSPELL_LANGS];
    i32   ndicts;
} lnxspell;

static b32 lnxspellload()
{
    if (lnxspell.tried) {
        return !!lnxspell.init;
    }
    lnxspell.tried = 1;
    void *h = dlopen("libenchant-2.so.2", RTLD_NOW|RTLD_LOCAL);
    h = h ? h : dlopen("libenchant.so.1", RTLD_NOW|RTLD_LOCAL);
    if (!h) {
        return 0;
    }
    void *init = 0;
    struct {
        void       *slot;
        char const *name;
    } syms[] = {
        {&init,                "enchant_broker_init"},
        {&lnxspell.brokerfree, "enchant_broker_free"},
        {&lnxspell.exists,     "enchant_broker_dict_exists"},
        {&lnxspell.request,    "enchant_broker_request_dict"},
        {&lnxspell.dictfree,   "enchant_broker_free_dict"},
        {&lnxspell.check,      "enchant_dict_check"},
        {&lnxspell.suggest,    "enchant_dict_suggest"},
        {&lnxspell.freelist,   "enchant_dict_free_string_list"},
        {&lnxspell.add,        "enchant_dict_add"},
    };
    for (i32 i = 0; i < countof(syms); i++) {
        void *f = dlsym(h, syms[i].name);
        if (!f) {
            return 0;  // too old an Enchant
        }
        __builtin_memcpy(syms[i].slot, &f, sizeof(f));  // into a function pointer
    }
    __builtin_memcpy(&lnxspell.init, &init, sizeof(init));
    return 1;
}

static void os_spellclose(Os *)
{
    for (i32 i = 0; i < lnxspell.ndicts; i++) {
        lnxspell.dictfree(lnxspell.broker, lnxspell.dicts[i]);
    }
    if (lnxspell.broker) {
        lnxspell.brokerfree(lnxspell.broker);
    }
    lnxspell.broker = 0;
    lnxspell.ndicts = 0;
}

// A dictionary for tag, or for its language alone, opened and kept,
// unless one of that name already is, or for auto, one of its language.
// The name opened goes on names.
static void lnxspelladd(Arena *a, Str tag, Slice<Str> *names, b32 autolang)
{
    for (iz i = 0; autolang && i<names->len; i++) {
        if (spelllang((*names)[i]) == spelllang(tag)) {
            return;
        }
    }
    Str try_[2] = {tag, spelllang(tag)};
    for (i32 k = 0; k<2 && lnxspell.ndicts<LNXSPELL_LANGS; k++) {
        Str t = try_[k];
        if (!t.len || (k && t==tag)) {
            continue;
        }
        for (iz i = 0; i < names->len; i++) {
            if ((*names)[i] == t) {
                return;
            }
        }
        char *z = cstr0(a, t);
        if (!lnxspell.exists(lnxspell.broker, z)) {
            continue;
        }
        void *d = lnxspell.request(lnxspell.broker, z);
        if (d) {
            lnxspell.dicts[lnxspell.ndicts++] = d;
            *names = push(a, *names, clone(a, t));
            return;
        }
    }
}

static Str os_spellopen(Os *os, Arena *a, Arena scratch, Str langs)
{
    os_spellclose(os);
    if (!lnxspellload() || !(lnxspell.broker = lnxspell.init())) {
        return {};
    }
    Slice<Str> names = {};
    if (langs.len) {
        Slice<Str> tags = spelltags(&scratch, langs);
        for (iz i = 0; i < tags.len; i++) {
            lnxspelladd(&scratch, spelltag(&scratch, tags[i], '_'), &names, 0);
        }
    } else {
        // The user's languages as gettext takes them: $LANGUAGE, unless
        // the locale is C, else the locale's
        Str loc = os_getenv(os, &scratch, "LC_ALL");
        loc = loc.len ? loc : os_getenv(os, &scratch, "LC_MESSAGES");
        loc = loc.len ? loc : os_getenv(os, &scratch, "LANG");
        Str base = spelltag(&scratch, loc, '_');
        if (base.len) {
            Str list = os_getenv(os, &scratch, "LANGUAGE");
            for (Cut c = {{}, list, list.len>0}; c.ok;) {
                c = cut(c.tail, ':');
                Str t = spelltag(&scratch, trim(c.head), '_');
                if (t.len) {
                    lnxspelladd(&scratch, t, &names, 1);
                }
            }
            lnxspelladd(&scratch, base, &names, 1);
        }
    }
    if (!names.len) {
        os_spellclose(os);
        return {};
    }
    Buf b(a, 64);
    for (iz i = 0; i < names.len; i++) {
        print(&b, i ? Str(";") : Str(""));
        print(&b, names[i]);
    }
    return finish(&b);
}

static b32 os_spellok(Os *, Arena, Str word)
{
    if (!lnxspell.ndicts) {
        return 1;
    }
    for (i32 i = 0; i < lnxspell.ndicts; i++) {
        if (!lnxspell.check(lnxspell.dicts[i], (char const *)word.data, word.len)) {
            return 1;
        }
    }
    return 0;
}

static Slice<Str> os_spellguess(Os *, Arena *a, Arena, Str word, i32 max)
{
    Slice<Str> r = {};
    for (i32 i = 0; i < lnxspell.ndicts; i++) {
        uz     n    = 0;
        char **list = lnxspell.suggest(lnxspell.dicts[i], (char const *)word.data,
                                       word.len, &n);
        for (uz k = 0; list && k<n && r.len<max; k++) {
            Str g = {(u8 *)list[k], (iz)__builtin_strlen(list[k])};
            b32 dup = 0;
            for (iz j = 0; j < r.len; j++) {
                dup |= r[j] == g;
            }
            if (!dup) {
                r = push(a, r, clone(a, g));
            }
        }
        if (list) {
            lnxspell.freelist(lnxspell.dicts[i], list);
        }
    }
    return r;
}

static void os_spelllearn(Os *, Arena, Str word)
{
    if (lnxspell.ndicts) {
        lnxspell.add(lnxspell.dicts[0], (char const *)word.data, word.len);
    }
}
#else
static Str        os_spellopen(Os *, Arena *, Arena, Str) { return {}; }
static b32        os_spellok(Os *, Arena, Str) { return 1; }
static Slice<Str> os_spellguess(Os *, Arena *, Arena, Str, i32) { return {}; }
static void       os_spelllearn(Os *, Arena, Str) {}
static void       os_spellclose(Os *) {}
#endif

// And for a directory, starting in at.
static b32 os_guiopendir(Os *os, Arena scratch, Str title, Str at, Mailbox *mb,
                         u32 type, u64 id)
{
    GuiSdl  *p = (GuiSdl *)os->gui;
    SdlSave *s = (SdlSave *)SDL_malloc(sizeof(SdlSave));
    if (!p || !p->window || !s) {
        SDL_free(s);
        return 0;
    }
    s->mb   = mb;
    s->type = type;
    s->id   = id;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, p->window);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, cstr(&scratch, title));
    if (at.len) {
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, cstr(&scratch, at));
    }
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, savedone, s, props);
    SDL_DestroyProperties(props);
    return 1;
}

static i32 urlhex(u8 c)
{
    return c>='0' && c<='9' ? c-'0' : c>='a' && c<='f' ? c-'a'+10 :
           c>='A' && c<='F' ? c-'A'+10 : -1;
}

// A file URL's path, its %XX escapes decoded, else null.
static Str fileurlpath(Arena *a, Str url)
{
    Str r = {};
    if (!startswith(url, "file://")) {
        return r;
    }
    url = cuthead(url, 7);
    iz i = 0;
    for (; i<url.len && url[i]!='/'; i++) {}  // a host, usually none
    url = cuthead(url, i);
    r.data = alloc<u8>(a, url.len);
    for (iz k = 0; k < url.len; k++) {
        u8  c = url[k];
        i32 hi = k+2<url.len ? urlhex(url[k+1]) : -1;
        i32 lo = k+2<url.len ? urlhex(url[k+2]) : -1;
        if (c=='%' && hi>=0 && lo>=0) {
            c  = (u8)(hi<<4 | lo);
            k += 2;
        }
        r.data[r.len++] = c;
    }
    return r;
}

// The clipboard's image, as PNG (or JPEG, GIF, WebP or BMP) from SDL's
// MIME types, else
// the first file it holds, as Finder (public.file-url) or a Linux file
// manager (text/uri-list) puts it there.
static ClipImage os_guiclipimage(Os *, Arena *a)
{
    ClipImage r = {};
    static char const *mimes[] = {
        "image/png", "image/jpeg", "image/gif", "image/webp", "image/bmp",
    };
    for (i32 i = 0; i < countof(mimes); i++) {
        if (!SDL_HasClipboardData(mimes[i])) {
            continue;
        }
        size_t len  = 0;
        void  *data = SDL_GetClipboardData(mimes[i], &len);
        if (data && len>0 && len<=(size_t)ATTACH_UPLOAD) {
            r.data = clone(a, Str{(u8 *)data, (iz)len});
        }
        SDL_free(data);
        if (r.data.len) {
            return r;
        }
    }
    #ifdef __APPLE__
    char const *urls = "public.file-url";
    #else
    char const *urls = "text/uri-list";
    #endif
    if (SDL_HasClipboardData(urls)) {
        size_t len  = 0;
        void  *data = SDL_GetClipboardData(urls, &len);
        if (data && len>0 && len<4096) {
            Str list = {(u8 *)data, (iz)len};
            for (Str rest = list; rest.len && !r.path.data;) {
                Cut c = cut(rest, '\n');
                rest  = c.tail;
                Str l = trim(c.head);
                if (l.len && l[0]!='#') {
                    r.path = fileurlpath(a, l);
                }
            }
        }
        SDL_free(data);
    }
    return r;
}

// SDL asks for the PNG when something pastes it.
static void const *SDLCALL clipsend(void *ud, char const *mime, size_t *size)
{
    Str *png = (Str *)ud;
    if (mime && !SDL_strcmp(mime, "image/png")) {
        *size = (size_t)png->len;
        return png->data;
    }
    *size = 0;
    return 0;
}

static void SDLCALL clipfree(void *ud)
{
    Str *png = (Str *)ud;
    SDL_free(png);
}

static b32 os_guiclipput(Os *, Arena, Str png)
{
    // A copy that lives until the clipboard changes again
    Str *keep = (Str *)SDL_malloc(sizeof(Str) + (size_t)png.len);
    if (!keep) {
        return 0;
    }
    keep->data = (u8 *)(keep + 1);
    keep->len  = png.len;
    SDL_memcpy(keep->data, png.data, (size_t)png.len);
    static char const *mimes[] = {"image/png"};
    return SDL_SetClipboardData(clipsend, clipfree, keep, mimes, 1);
}

// An absolute path as a file URL, null-terminated.
static char *fileurl(Arena *a, Str path)
{
    Buf b(a, 16 + 3*path.len);
    print(&b, "file://");
    for (iz i = 0; i < path.len; i++) {
        u8 c = path[i];
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                c=='/' || c=='-' || c=='_' || c=='.' || c=='~') {
            putbyte(&b, c);
        } else {
            putbyte(&b, '%');
            putbyte(&b, "0123456789ABCDEF"[c>>4]);
            putbyte(&b, "0123456789ABCDEF"[c&15]);
        }
    }
    return cstr(a, finish(&b));
}

// As a file URL, which the system opens with its file manager.
static b32 os_guireveal(Os *, Arena scratch, Str dir)
{
    return SDL_OpenURL(fileurl(&scratch, dir));
}

static b32 os_guiopenurl(Os *, Arena scratch, Str url)
{
    return SDL_OpenURL(cstr(&scratch, url));
}

// As a file URL: LaunchServices on macOS, the portal's OpenURI, else
// xdg-open, on Linux.
static b32 os_guilaunch(Os *, Arena scratch, Str file)
{
    return SDL_OpenURL(fileurl(&scratch, file));
}

#if defined(__APPLE__)
extern "C" void *objc_autoreleasePoolPush();
extern "C" void  objc_autoreleasePoolPop(void *);

// NSWorkspace selects it in a Finder window, which it brings forward.
static b32 os_guishow(Os *, Arena scratch, Str file)
{
    using Get  = void *(*)(void *, void *);
    using Cstr = void *(*)(void *, void *, char const *);
    using Obj  = void *(*)(void *, void *, void *);
    using Show = void  (*)(void *, void *, void *);
    void *pool = objc_autoreleasePoolPush();
    void *path = ((Cstr)(void *)objc_msgSend)(objc_getClass("NSString"),
                                              sel_registerName("stringWithUTF8String:"),
                                              cstr(&scratch, file));
    void *url  = !path ? 0 : ((Obj)(void *)objc_msgSend)(objc_getClass("NSURL"),
                                                         sel_registerName("fileURLWithPath:"),
                                                         path);
    void *urls = !url ? 0 : ((Obj)(void *)objc_msgSend)(objc_getClass("NSArray"),
                                                        sel_registerName("arrayWithObject:"),
                                                        url);
    void *ws   = ((Get)(void *)objc_msgSend)(objc_getClass("NSWorkspace"),
                                             sel_registerName("sharedWorkspace"));
    if (urls && ws) {
        ((Show)(void *)objc_msgSend)(ws, sel_registerName("activateFileViewerSelectingURLs:"),
                                     urls);
    }
    objc_autoreleasePoolPop(pool);
    return urls && ws;
}

#elif defined(__linux__)
// A file to show, its URL and its directory's, which a thread shows,
// then frees: in one allocation of SDL's.
struct ShowFile {
    char *url;
    char *dir;
};

// The file manager's ShowItems ({file URL}, no startup ID) on the
// session bus, waiting for its answer, since one may be started for
// it; with no answer, its directory opened instead.
static void showthread(void *arg)
{
    ShowFile *sf   = (ShowFile *)arg;
    b32       ok   = 0;
    void     *conn = dbus ? dbusconn(0) : 0;
    void     *m    = conn ? dbus->newcall("org.freedesktop.FileManager1",
                                          "/org/freedesktop/FileManager1",
                                          "org.freedesktop.FileManager1", "ShowItems") : 0;
    if (m) {
        DbusIter    it  = {};
        DbusIter    arr = {};
        char const *url = sf->url;
        char const *id  = "";
        dbus->args(m, &it);
        ok = dbus->nest(&it, 'a', "s", &arr) && dbus->put(&arr, 's', &url) &&
             dbus->unnest(&it, &arr) && dbus->put(&it, 's', &id);
        void *r = ok ? dbus->callw(conn, m, 10000, 0) : 0;
        ok = r != 0;
        if (r) {
            dbus->unref(r);
        }
        dbus->unref(m);
    }
    dbusshut(conn);
    if (!ok) {
        SDL_OpenURL(sf->dir);
    }
    SDL_free(sf);
}

// Toasts through the desktop's notification server (Notify, on the
// session bus), from a thread of their own with its own connection: the
// GUI thread queues what to show and withdraw, waking it through a
// pipe, and it waits on that and the bus at once. A notification
// replaces the toast's last, by its number there; a click on it comes as
// the server's ActionInvoked, "default", and its closing unmaps it.
enum : i32 {
    TOASTQ    = 16,  // requests queued, at most
    TOASTLIVE = 32,  // toasts the thread knows the server's numbers of
};

struct ToastReq {
    i32   id;
    char *title;  // SDL_malloc'd, the body after it; null to withdraw
    char *body;
};

struct Toaster {
    GuiSdl      *p;
    Lock         lock;
    Event        wake;
    ToastReq     q[TOASTQ];
    i32          head;
    i32          len;
    i32          failed;  // atomic: the server is not there
    i32          ids[TOASTLIVE];
    u32          nids[TOASTLIVE];
    b32          markup;  // the server reads the body as markup
};
static Toaster *toaster;

static void toasterpush(Toaster *t, i32 id, char const *why)
{
    SDL_Event e = {};
    e.type       = t->p->toastevent;
    e.user.code  = id;
    e.user.data1 = (void *)why;
    e.common.timestamp = SDL_GetTicksNS();
    SDL_PushEvent(&e);
}

static i32 toasterslot(Toaster *t, i32 id, u32 nid)
{
    for (i32 i = 0; i < TOASTLIVE; i++) {
        if ((id && t->ids[i]==id) || (!id && t->nids[i]==nid)) {
            return i;
        }
    }
    return -1;
}

// The server's capabilities: whether it is there, and reads markup.
static b32 toastercaps(Toaster *t, void *conn)
{
    void *m = dbus->newcall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                         "org.freedesktop.Notifications", "GetCapabilities");
    void *r = m ? dbus->callw(conn, m, 5000, 0) : 0;
    if (m) {
        dbus->unref(m);
    }
    if (!r) {
        return 0;
    }
    DbusIter it  = {};
    DbusIter arr = {};
    if (dbus->iterinit(r, &it) && dbus->itertype(&it)=='a') {
        dbus->itersub(&it, &arr);
        for (b32 more = 1; more && dbus->itertype(&arr)=='s'; more = dbus->iternext(&arr)) {
            char const *cap = 0;
            dbus->iterget(&arr, &cap);
            t->markup |= cap && !__builtin_strcmp(cap, "body-markup");
        }
    }
    dbus->unref(r);
    return 1;
}

// Notify, replacing the server's notification nid, if any: the new one's
// number, 0 if refused.
static u32 toasternotify(Toaster *t, void *conn, u32 nid, char const *title, char const *body)
{
    char esc[5*1024 + 1];
    if (t->markup) {
        iz n = 0;
        for (char const *c = body; *c && n<(iz)sizeof(esc)-6; c++) {
            char const *e = *c=='&' ? "&amp;" : *c=='<' ? "&lt;" : *c=='>' ? "&gt;" : 0;
            if (!e) {
                esc[n++] = *c;
            }
            for (; e && *e; e++) {
                esc[n++] = *e;
            }
        }
        esc[n] = 0;
        body = esc;
    }
    void *m = dbus->newcall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                         "org.freedesktop.Notifications", "Notify");
    if (!m) {
        return 0;
    }
    char const *app     = "Prospero";
    char const *icon    = "";
    char const *acts[]  = {"default", "Open"};
    i32         expire  = -1;
    DbusIter    it = {}, arr = {}, dict = {};
    dbus->args(m, &it);
    b32 ok = dbus->put(&it, 's', &app) && dbus->put(&it, 'u', &nid) && dbus->put(&it, 's', &icon) &&
             dbus->put(&it, 's', &title) && dbus->put(&it, 's', &body) &&
             dbus->nest(&it, 'a', "s", &arr) && dbus->put(&arr, 's', &acts[0]) &&
             dbus->put(&arr, 's', &acts[1]) && dbus->unnest(&it, &arr) &&
             dbus->nest(&it, 'a', "{sv}", &dict) && dbus->unnest(&it, &dict) &&
             dbus->put(&it, 'i', &expire);
    void *r = ok ? dbus->callw(conn, m, 5000, 0) : 0;
    dbus->unref(m);
    u32 got = 0;
    if (r) {
        DbusIter ri = {};
        if (dbus->iterinit(r, &ri) && dbus->itertype(&ri)=='u') {
            dbus->iterget(&ri, &got);
        }
        dbus->unref(r);
    }
    return got;
}

static void toasterclose(Toaster *t, void *conn, u32 nid)
{
    void *m = dbus->newcall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                         "org.freedesktop.Notifications", "CloseNotification");
    if (m) {
        DbusIter it = {};
        dbus->args(m, &it);
        if (dbus->put(&it, 'u', &nid)) {
            dbus->send(conn, m, 0);
        }
        dbus->unref(m);
    }
}

// The first two arguments of a signal: a number, and a string if any.
static u32 toasterargs(Toaster *t, void *m, char const **s)
{
    DbusIter it  = {};
    u32      nid = 0;
    *s = 0;
    if (dbus->iterinit(m, &it) && dbus->itertype(&it)=='u') {
        dbus->iterget(&it, &nid);
        if (dbus->iternext(&it) && dbus->itertype(&it)=='s') {
            dbus->iterget(&it, s);
        }
    }
    return nid;
}

static void toasterthread(void *arg)
{
    Toaster *t    = (Toaster *)arg;
    void    *conn = dbusconn(0);
    if (!conn || !toastercaps(t, conn)) {
        __atomic_store_n(&t->failed, 1, __ATOMIC_RELEASE);
        toasterpush(t, -1, conn ? "no notification server answers"
                                : "there is no session bus");
        return;
    }
    dbus->match(conn, "type='signal',sender='org.freedesktop.Notifications',"
                   "path='/org/freedesktop/Notifications'", 0);
    dbus->flush(conn);
    i32 busfd = -1;
    dbus->fd(conn, &busfd);
    for (;;) {
        ToastReq reqs[TOASTQ];
        os_lock(&t->lock);
        i32 n = t->len;
        for (i32 i = 0; i < n; i++) {
            reqs[i] = t->q[(t->head + i) % TOASTQ];
        }
        t->head = (t->head + n) % TOASTQ;
        t->len  = 0;
        os_unlock(&t->lock);

        for (i32 i = 0; i < n; i++) {
            ToastReq *r    = &reqs[i];
            i32       slot = toasterslot(t, r->id, 0);
            if (r->title) {
                u32 nid = toasternotify(t, conn, slot<0 ? 0 : t->nids[slot],
                                        r->title, r->body);
                slot = slot<0 ? toasterslot(t, 0, 0) : slot;  // a free one
                if (!nid) {
                    toasterpush(t, r->id, "the notification server refused it");
                } else if (slot >= 0) {
                    t->ids[slot]  = r->id;
                    t->nids[slot] = nid;
                }
                SDL_free(r->title);
            } else if (slot >= 0) {
                toasterclose(t, conn, t->nids[slot]);
                t->ids[slot]  = 0;
                t->nids[slot] = 0;
            }
        }
        dbus->flush(conn);

        if (!dbus->read(conn, 0)) {
            return;  // the bus went away
        }
        for (void *m; (m = dbus->pop(conn));) {
            char const *s = 0;
            if (dbus->issignal(m, "org.freedesktop.Notifications", "ActionInvoked")) {
                i32 slot = toasterslot(t, 0, toasterargs(t, m, &s));
                if (slot>=0 && t->nids[slot] && s && !__builtin_strcmp(s, "default")) {
                    toasterpush(t, t->ids[slot], 0);
                }
            } else if (dbus->issignal(m, "org.freedesktop.Notifications", "NotificationClosed")) {
                i32 slot = toasterslot(t, 0, toasterargs(t, m, &s));
                if (slot>=0 && t->nids[slot]) {
                    t->ids[slot]  = 0;
                    t->nids[slot] = 0;
                }
            }
            dbus->unref(m);
        }

        struct pollfd fds[2] = {};
        fds[0].fd     = busfd;
        fds[0].events = POLLIN;
        fds[1].fd     = (i32)t->wake.h[0];
        fds[1].events = POLLIN;
        if (poll(fds, busfd<0 ? 1 : 2, -1)<0 && errno!=EINTR) {
            return;
        }
        os_wait(&t->wake, 0);  // drain the pipe
    }
}

static Str linuxtoastprep(Os *os, GuiSdl *p)
{
    if (toaster) {
        return {};
    }
    if (!dbusload(&p->gui->perm)) {
        return dbuswhy;
    }
    Toaster *t = alloc<Toaster>(&p->gui->perm);
    t->p       = p;
    os_lockinit(&t->lock);
    if (!os_eventinit(&t->wake) || !os_thread(os, toasterthread, t)) {
        return "notifications could not start";
    }
    toaster = t;
    return {};
}

// Queue a request for the thread: 0 if the queue is full, or there is
// no server.
static b32 linuxtoastreq(i32 id, char const *title, char const *body)
{
    Toaster *t = toaster;
    if (!t || __atomic_load_n(&t->failed, __ATOMIC_ACQUIRE)) {
        return 0;
    }
    ToastReq r = {id, 0, 0};
    if (title) {
        size_t tl = SDL_strlen(title) + 1;
        size_t bl = SDL_strlen(body) + 1;
        r.title = (char *)SDL_malloc(tl + bl);
        if (!r.title) {
            return 0;
        }
        r.body = r.title + tl;
        SDL_memcpy(r.title, title, tl);
        SDL_memcpy(r.body, body, bl);
    }
    os_lock(&t->lock);
    b32 ok = t->len < TOASTQ;
    if (ok) {
        t->q[(t->head + t->len++) % TOASTQ] = r;
    }
    os_unlock(&t->lock);
    if (!ok) {
        SDL_free(r.title);
        return 0;
    }
    os_signal(&t->wake);
    return 1;
}

static b32 os_guishow(Os *os, Arena scratch, Str file)
{
    iz i = file.len;
    for (; i>1 && file[i-1]!='/'; i--) {}
    Str   dir = takehead(file, i>1 ? i-1 : i);
    char *url = fileurl(&scratch, file);
    char *du  = fileurl(&scratch, dir);
    iz    ul  = (iz)__builtin_strlen(url) + 1;
    iz    dl  = (iz)__builtin_strlen(du) + 1;
    ShowFile *sf = (ShowFile *)SDL_malloc(sizeof(ShowFile) + (size_t)(ul + dl));
    if (!sf) {
        return 0;
    }
    sf->url = (char *)(sf + 1);
    sf->dir = sf->url + ul;
    SDL_memcpy(sf->url, url, (size_t)ul);
    SDL_memcpy(sf->dir, du, (size_t)dl);
    dbusload(&((GuiSdl *)os->gui)->gui->perm);  // else the directory, as it would
    if (!os_thread(os, showthread, sf)) {
        SDL_free(sf);
        return os_guireveal(os, scratch, dir);
    }
    return 1;
}

#else
static b32 os_guishow(Os *os, Arena scratch, Str file)
{
    iz i = file.len;
    for (; i>1 && file[i-1]!='/'; i--) {}
    return os_guireveal(os, scratch, takehead(file, i>1 ? i-1 : i));
}
#endif

// Holding the system awake while a session works ([ui] keep_awake), or is
// shared with phones: on macOS an NSProcessInfo activity, on Linux the
// desktop portal's Inhibit from a thread of its own (below).
[[maybe_unused]]
static char const awakereason[] = "An agent is working, or a session is shared with a mobile "
                                  "device";

#ifdef __APPLE__
// NSActivityUserInitiated, which keeps the system from idle sleep
// (NSActivityIdleSystemSleepDisabled) and leaves the display to its own.
static void *awaketoken;

static Str os_guiawake(Os *, b32 on)
{
    void *pool = objc_autoreleasePoolPush();
    void *info = objcsend<void *>(objc_getClass("NSProcessInfo"), "processInfo");
    if (on) {
        void *t = objcsend<void *>(info, "beginActivityWithOptions:reason:",
                                   (u64)0x00FFFFFF, nsstring(awakereason));
        awaketoken = t ? objcsend<void *>(t, "retain") : 0;
    } else if (awaketoken) {
        objcsend<void>(info, "endActivity:", awaketoken);
        objcsend<void>(awaketoken, "release");
        awaketoken = 0;
    }
    objc_autoreleasePoolPop(pool);
    return on && !awaketoken ? Str("NSProcessInfo began no activity") : Str{};
}

#elif defined(__linux__)
// The desktop portal's Inhibit of suspending, which GNOME and KDE honor
// for their own idle suspend, lasts while its request is open and the
// connection that asked is there: so a thread of its own holds one for
// as long as it holds, and closes the request to let go. Where there is
// no portal, or no Inhibit (wlroots' has none), logind's idle inhibitor
// instead, a descriptor that holds until closed, which logind's
// IdleAction honors, though GNOME's idle suspend does not. Not both:
// KDE's PowerDevil takes a logind idle inhibitor as keeping the display
// on too. So a portal whose backend fails after answering with its
// request (a signal tells of it), or inhibits only the screensaver
// (xdg-desktop-portal-gtk without GNOME's session manager), holds
// nothing, unknown here. The GUI's thread only says what it wants and
// wakes the thread, so a slow bus never holds up the window; a failure
// of both comes back as awakeevent.
struct Awaker {
    Event        wake;
    i32          want;   // atomic: hold, or let go
    u32          event;  // the window's awakeevent
};
static Awaker *awaker;

// Call m, then let it go: the reply's first argument, if of type, into
// out (a string's copied, at most len bytes with its NUL); 0 on failure.
static b32 awakecall(void *conn, void *m, i32 type, void *out, iz len)
{
    void *r = dbus->callw(conn, m, 5000, 0);
    dbus->unref(m);
    if (!r) {
        return 0;
    }
    DbusIter it = {};
    b32      ok = !type;
    if (type && dbus->iterinit(r, &it) && dbus->itertype(&it)==type) {
        if (type == 'o') {
            char const *s = 0;
            dbus->iterget(&it, &s);
            iz n = s ? (iz)__builtin_strlen(s) : 0;
            ok = n>0 && n<len;
            if (ok) {
                SDL_memcpy(out, s, (size_t)n+1);
            }
        } else {
            dbus->iterget(&it, out);  // a descriptor: a duplicate, ours to close
            ok = 1;
        }
    }
    dbus->unref(r);
    return ok;
}

// The portal's Inhibit of suspending, its request's path into req.
static b32 awakeportal(void *conn, char *req, iz len)
{
    void *m = dbus->newcall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                         "org.freedesktop.portal.Inhibit", "Inhibit");
    if (!m) {
        return 0;
    }
    char const *window = "";
    u32         flags  = 4;  // suspend
    char const *key    = "reason";
    char const *why    = awakereason;
    DbusIter it = {}, dict = {}, entry = {}, var = {};
    dbus->args(m, &it);
    b32 ok = dbus->put(&it, 's', &window) && dbus->put(&it, 'u', &flags) &&
             dbus->nest(&it, 'a', "{sv}", &dict) && dbus->nest(&dict, 'e', 0, &entry) &&
             dbus->put(&entry, 's', &key) && dbus->nest(&entry, 'v', "s", &var) &&
             dbus->put(&var, 's', &why) && dbus->unnest(&entry, &var) &&
             dbus->unnest(&dict, &entry) && dbus->unnest(&it, &dict);
    if (!ok) {
        dbus->unref(m);
        return 0;
    }
    return awakecall(conn, m, 'o', req, len);
}

static void awakeunportal(void *conn, char const *req)
{
    void *m = dbus->newcall("org.freedesktop.portal.Desktop", req,
                         "org.freedesktop.portal.Request", "Close");
    if (m) {
        awakecall(conn, m, 0, 0, 0);
    }
}

// logind's idle inhibitor, a descriptor, else -1.
static i32 awakelogind()
{
    void *conn = dbusconn(1);
    void *m    = conn ? dbus->newcall("org.freedesktop.login1", "/org/freedesktop/login1",
                                   "org.freedesktop.login1.Manager", "Inhibit") : 0;
    i32   fd   = -1;
    if (m) {
        char const *what = "idle";
        char const *who  = "Prospero";
        char const *why  = awakereason;
        char const *mode = "block";
        DbusIter it = {};
        dbus->args(m, &it);
        if (dbus->put(&it, 's', &what) && dbus->put(&it, 's', &who) &&
                dbus->put(&it, 's', &why) && dbus->put(&it, 's', &mode)) {
            if (!awakecall(conn, m, 'h', &fd, 0)) {
                fd = -1;
            }
        } else {
            dbus->unref(m);
        }
    }
    dbusshut(conn);
    return fd;
}

static void awakethread(void *arg)
{
    Awaker *w    = (Awaker *)arg;
    b32     on   = 0;
    void   *conn = 0;   // the portal's caller, while it holds
    char    req[256];   //   and its request
    i32     fd   = -1;  // else logind's inhibitor
    for (;;) {
        b32 want = __atomic_load_n(&w->want, __ATOMIC_ACQUIRE);
        if (want && !on) {
            conn = dbusconn(0);
            if (conn && !awakeportal(conn, req, countof(req))) {
                dbusshut(conn);
                conn = 0;
            }
            fd = conn ? -1 : awakelogind();
            if (!conn && fd<0) {
                SDL_Event e = {};
                e.type       = w->event;
                e.user.data1 = (void *)"neither the desktop portal nor logind "
                                       "would inhibit sleep";
                e.common.timestamp = SDL_GetTicksNS();
                SDL_PushEvent(&e);
            }
        } else if (!want && on) {
            if (conn) {
                awakeunportal(conn, req);
            }
            dbusshut(conn);
            conn = 0;
            if (fd >= 0) {
                close(fd);
                fd = -1;
            }
        }
        on = want;
        os_wait(&w->wake, -1);
    }
}

static Str awakestart(Os *os)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    if (!p) {
        return "there is no window";
    } else if (!dbusload(&p->gui->perm)) {
        return dbuswhy;
    }
    Awaker *w = alloc<Awaker>(&p->gui->perm);
    w->event  = p->awakeevent;
    if (!os_eventinit(&w->wake) || !os_thread(os, awakethread, w)) {
        return "its thread could not start";
    }
    awaker = w;
    return {};
}

static Str os_guiawake(Os *os, b32 on)
{
    if (!awaker) {
        Str why = on ? awakestart(os) : Str{};
        if (!awaker) {
            return why;
        }
    }
    __atomic_store_n(&awaker->want, on, __ATOMIC_RELEASE);
    os_signal(&awaker->wake);
    return {};
}

#else
static Str os_guiawake(Os *, b32 on)
{
    return on ? Str("not supported here") : Str{};
}
#endif

static Str os_guitoastprep(Os *os, Arena *)
{
    GuiSdl *p = (GuiSdl *)os->gui;
    #ifdef __APPLE__
    mactoastevent = p->toastevent;
    return mactoastprep();
    #elif defined(__linux__)
    return linuxtoastprep(os, p);
    #else
    (void)p;
    return "this platform has no toasts here";
    #endif
}

static b32 os_guitoast(Os *, Arena scratch, i32 id, Str title, Str body)
{
    char const *t = toastclean(&scratch, title, 256);
    char const *m = toastclean(&scratch, body, 1024);
    #ifdef __APPLE__
    return mactoast(id, t, m);
    #elif defined(__linux__)
    return linuxtoastreq(id, t, m);
    #else
    (void)id, (void)t, (void)m;
    return 0;
    #endif
}

static void os_guiuntoast(Os *, i32 id)
{
    #ifdef __APPLE__
    macuntoast(id);
    #elif defined(__linux__)
    linuxtoastreq(id, 0, 0);
    #else
    (void)id;
    #endif
}

static void os_guiclose(Os *os)
{
    os_guished(os);
    os_trayclose(os);
    os->gui = 0;
    SDL_Quit();
    #ifdef __APPLE__
    machandsoffend();
    #endif
}
