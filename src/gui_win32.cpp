// GUI platform for Windows: Win32 and Direct3D 11
//
// This file has two halves. Compiled on its own with PROSPERO_GUIEDGE,
// it is the edge translation unit: windows.h, D3D11, ImGui's Win32 and
// DX11 backends, the window procedure, and the embedded manifest, all
// behind extern "C" functions. Included by main_win32.cpp, it is the
// other side: the GUI's os_* functions, calling those. So main_win32.cpp
// stays free of headers, and the headless build stays free of the CRT.
//
// The window procedure renders from inside Windows' modal loops: a
// resize renders at once from WM_SIZE, and a timer armed while a move,
// resize or menu loop runs keeps owed frames and deadlines going.
// Wakes arrive as a posted message, which those loops dispatch too, so
// streaming continues during a drag. They go to a hidden window of
// their own, which outlives the main window when it goes (w32gui_shed)
// as the program runs on in the background, and which takes the tray
// icon's notifications (Shell_NotifyIconW): a click opens the window
// again, and its menu stops all or quits.
//
// The system's theme is the registry's AppsUseLightTheme, read again
// when WM_SETTINGCHANGE names "ImmersiveColorSet". The title bar takes
// the theme in effect through DWM (DWMWA_USE_IMMERSIVE_DARK_MODE, 20,
// or 19 before Windows 10 20H1); Windows 10 repaints it only when the
// window's activation changes, so that is restated.
//
// The window opens where it was last, its frame fitted to the monitors'
// work areas as they are (place.cpp, in the core's half), maximized if
// it was, else at its first size (place.cpp, the core's half too).
// WM_MOVE and WM_SIZE tell the core its geometry: the frame, or
// when maximized, the frame it restores to (GetWindowPlacement). A
// precision touchpad's scrolling comes as WM_MOUSEWHEEL with deltas
// smaller than a notch, inertia included, which ImGui takes as they are.
//
// This is free and unencumbered software released into the public domain.

// A drag's phases, as app.cpp numbers them (DRAG_*), and the paths
// read of one, at most (DROPLOAD_SCAN)
enum { W32DRAG_OVER, W32DRAG_LEAVE };
enum { W32DRAG_SCAN = 16 };

// What a drag holds, as read when it enters, for dropload: of items in
// all, the first scanned held files, dirs of them folders, unprobed of
// them left unstatted (a share's, a disc's), which could be folders
// too; or, with no files, whether it holds text
struct W32DragLoad {
    long long items;
    int       scanned;
    int       files;
    int       dirs;
    int       unprobed;
    int       text;
};

// Accessibility's (a11y_win32.cpp): the core's answers to the edge's
// adapter, on the GUI thread, between frames or inside them.
enum {
    W32AXLOG_ON   = 1,  // log the adapter's calls
    W32AXLOG_TEXT = 2,  // and text, as a field the core knows, not a password, holds
};
// A node of the published tree, as a11y.cpp has it: its role (AX_*),
// state (AXS_*) and actions (AXA_*), as numbered there, and where it
// is, in the client area's pixels
struct W32AxNode {
    int      role;
    unsigned state;
    unsigned actions;
    float    x0, y0, x1, y1;
};
enum { W32AX_ROOT = 1 };  // the root's key (AXKEY_ROOT)
enum { W32AXSTR_NAME, W32AXSTR_HELP, W32AXSTR_VALUE };
enum { W32AXACT_PRESS, W32AXACT_FOCUS, W32AXACT_MENU };  // AXACT_*
// What changed at a publish: AxEventKind's
enum {
    W32AXE_DESTROYED, W32AXE_CREATED, W32AXE_CHILDREN, W32AXE_NAME,
    W32AXE_VALUE, W32AXE_STATE, W32AXE_FOCUS, W32AXE_LAYOUT,
    // The focused field's, after the tree's own: its text was edited,
    // or only its selection moved
    W32AXE_TEXTEDIT = 64, W32AXE_TEXTSEL,
};
// A text field's text, as the Text pattern sees it: offsets in UTF-16
// units. live: the focused field, with a selection and geometry; else
// its value alone.
struct W32AxText {
    int live, readonly;
    int anchor, caret;
};
struct W32AxEvent {
    unsigned key;
    int      kind;
};
struct W32AxHooks {
    int  (*logging)(void *gui);  // W32AXLOG_*
    // A line for the adapter's log, UTF-8, as the core's text model
    // stands
    void (*note)(void *gui, char const *line, int len);
    // A tool asks for the tree: built from the next frame, with events
    // told through w32gui_axevents. 0 if accessibility is off.
    int  (*start)(void *gui);
    // The node with key: 0 if there is none
    int  (*node)(void *gui, unsigned key, W32AxNode *out);
    // Its parent as tools see it, past nodes hidden from them: the
    // root's key at the top, 0 for the root or a node that is gone
    unsigned (*parent)(void *gui, unsigned key);
    // Its children as tools see them, those of hidden ones in their
    // place: how many, of which the first cap are copied to out
    int  (*kids)(void *gui, unsigned key, unsigned *out, int cap);
    // Its name, help or value (W32AXSTR_*), as UTF-16: its length, of
    // which the first cap units are copied to buf
    int  (*text)(void *gui, unsigned key, int which, unsigned short *buf, int cap);
    unsigned (*focus)(void *gui);                  // 0 for none
    unsigned (*hit)(void *gui, float x, float y);  // the root's for none
    // Act on it (W32AXACT_*), for the next frame: 0 if it can't
    int  (*act)(void *gui, unsigned key, int kind);
    // Replace the text of field key, UTF-16, which must be the focused
    // editable field: 0 if it isn't
    int  (*setvalue)(void *gui, unsigned key, unsigned short const *s, int n);
    // The Text pattern's: field key's text, its length, of which the
    // first cap units are copied to buf;
    int  (*textget)(void *gui, unsigned key, W32AxText *info, unsigned short *buf, int cap);
    // the live field's line starts, how many (0 if not live: lines are
    // then its newlines'), the first cap copied;
    int  (*textlines)(void *gui, unsigned key, int *starts, int cap);
    // where its units [lo, hi) are, on one line, in client pixels (0 if
    // not live or unknown);
    int  (*textrect)(void *gui, unsigned key, int lo, int hi, float *rect);
    // the unit at a client point, -1 if not live;
    int  (*textat)(void *gui, unsigned key, float x, float y);
    // and select from anchor to caret in it, 0 if not live.
    int  (*textselect)(void *gui, unsigned key, int anchor, int caret);
    // A text service's write (TSF): replace units [lo, hi) of the live
    // field key with s, the caret after it; 0 if refused
    int  (*textedit)(void *gui, unsigned key, int lo, int hi, unsigned short const *s, int n);
};

// Shared by both halves: the core's callbacks, called on the GUI thread.
struct W32Hooks {
    W32AxHooks ax;
    void  *gui;
    void (*input)(void *gui, int kind);   // an input message went to ImGui
    void (*wake)(void *gui);              // the wake flag was cleared
    void (*force)(void *gui);             // must present: resize, expose
    void (*tick)(void *gui);              // draw a frame if one is due
    void (*frame)(void *gui);             // draw a frame now
    void (*scale)(void *gui, float);      // the DPI scale changed
    void (*minimized)(void *gui, int);
    void (*modal)(void *gui, int);        // a modal loop began or ended
    void (*close)(void *gui);             // the user asks to close it
    void (*systheme)(void *gui, int dark);// the system's theme changed
    void (*tray)(void *gui, int item);    // a pick from the tray's menu
    void (*placed)(void *gui, int const *geom);  // moved, resized: GEOM_*
    // A file dropped, at x, y in the client area's pixels if at
    void (*drop)(void *gui, unsigned short const *path, int x, int y, int at);
    // A drag over the window (W32DRAG_*) at x, y in the client area's
    // pixels if at, else over its frame, holding load, null if not
    // known: 1 if a drop there is refused
    int  (*dragover)(void *gui, int how, int x, int y, int at, W32DragLoad const *load);
    // 1 if a dragged path may be statted, on a fixed, removable or RAM
    // disk, by main_win32.cpp's drive classifier, which never waits on a
    // share; 0 to take it as a file, untouched
    int  (*dragprobe)(void *gui, unsigned short const *path);
    void (*toasted)(void *gui, int id, int refused);      // a toast clicked
    int    drive;                         // scripted: never take focus
};

// Window geometry, in pixels of the virtual screen: the frame when not
// maximized, as an array of these
enum {
    GEOM_X, GEOM_Y, GEOM_W, GEOM_H,
    GEOM_MAX,    // maximized
    GEOM_OK,     // known: else centered on the primary display, W and H
                 // the client area's first size, maximized if MAX
    GEOM_COUNT,
};

// Input kinds, as app.cpp numbers them (INPUT_*)
enum {
    W32IN_MOVE, W32IN_BUTTON, W32IN_WHEEL, W32IN_KEY, W32IN_TEXT,
    W32IN_FOCUS, W32IN_WINDOW, W32IN_OTHER,
};

extern "C" void     *w32gui_open(W32Hooks *, unsigned short const *title,
                                  int const *geom);
extern "C" void      w32gui_show(void *);
extern "C" int       w32gui_wait(void *, long long us);
extern "C" void      w32gui_wake(void *);
extern "C" void      w32gui_newframe(void *);
extern "C" void      w32gui_present(void *, int present, unsigned clear);
extern "C" long long w32gui_refresh(void *);
extern "C" void      w32gui_keyrepeat(void *, float *delay, float *interval);
extern "C" void      w32gui_raise(void *);
extern "C" void      w32gui_flash(void *, int how);  // FLASH_*
extern "C" int       w32gui_focused(void *);
// A key's character under the window's keyboard layout, from its virtual
// key or scan code (the other 0), with Shift, AltGr, both or neither;
// a dead key's own character; 0 for none
extern "C" unsigned  w32gui_keycp(void *, int vk, int scan, int shift, int altgr);
extern "C" int       w32gui_altgr(void);       // AltGr held: Right Alt with Ctrl
extern "C" void      w32gui_imereset(void *);  // drops a dead key or composition
// A notification, as the tray icon's balloon (a toast since Windows 10),
// replacing any other; 0 if none can show. Its click comes as toasted.
extern "C" int       w32gui_toast(void *, int id, unsigned short const *title,
                                  unsigned short const *body);
extern "C" void      w32gui_untoast(void *, int id);
extern "C" void      w32gui_inject(void *, int kind, float x, float y,
                                   int button, int down, int key, int ctrl,
                                   int shift, int alt, unsigned short const *text);
// The checklist's drag, through the window's drop target as Explorer's
// comes: phase 1 over x, y in the client area (else over the frame
// unless at), 2 dropped there, 0 gone; holding text, else the paths,
// each ending in '\n'. 1 if the target takes it, 0 if it refuses it,
// -1 with no target (the window shed, or no OLE).
extern "C" int       w32gui_drag(void *, int phase, int x, int y, int at, int text,
                                 unsigned short const *paths);
extern "C" int       w32gui_systheme(void *);  // 1 if apps should be dark
extern "C" int       w32gui_theme(void *, int dark);  // the title bar's
extern "C" void      w32gui_close(void *);
extern "C" void      w32gui_shed(void *);      // the window goes, the loop stays
extern "C" int       w32gui_reopen(void *, unsigned short const *title,
                                    int const *geom);
extern "C" int       w32gui_displays(int *xywh, int max);  // work areas
extern "C" float     w32gui_scale0(void);  // the primary display's DPI scale
extern "C" int       w32gui_where(void *, int *geom);
extern "C" void      w32gui_place(void *, int const *geom);
extern "C" int       w32gui_trayopen(void *, unsigned short const *tip);
extern "C" void      w32gui_trayclose(void *);
// The save dialog, on a thread of its own, over the window, which calls
// done with the path chosen, empty if cancelled, and a copy of ctx (at
// most 32 bytes)
// Spell checking (ISpellChecker, Windows 8 and later), on the GUI's
// thread: open the languages in langs, ';'-separated tags (en-US;fr), or
// the user's own if empty, putting those opened, ';'-separated, in out;
// returns how many. A word is right if any of them knows it. Guesses go
// in out separated by '\n'; returns how many.
extern "C" int       w32gui_spellopen(unsigned short const *langs, unsigned short *out,
                                      int cap);
extern "C" int       w32gui_spellok(unsigned short const *word);
extern "C" int       w32gui_spellguess(unsigned short const *word, int max,
                                       unsigned short *out, int cap);
extern "C" void      w32gui_spelllearn(unsigned short const *word);
extern "C" void      w32gui_spellclose(void);
extern "C" int       w32gui_save(void *, unsigned short const *title,
                                 unsigned short const *name,
                                 void (*done)(void *ctx, unsigned short const *path),
                                 void const *ctx, int ctxlen);
// The open dialog likewise, for a session's raw log (*.jsonl), or for
// a file to attach, any or an image (images)
extern "C" int       w32gui_openfile(void *, unsigned short const *title, int images,
                                     void (*done)(void *ctx, unsigned short const *path),
                                     void const *ctx, int ctxlen);
// And for a directory, starting in at (empty for the dialog's own)
extern "C" int       w32gui_opendir(void *, unsigned short const *title,
                                    unsigned short const *at,
                                    void (*done)(void *ctx, unsigned short const *path),
                                    void const *ctx, int ctxlen);
// On a thread of its own, call changed(ctx) whenever the installed WSL
// distros may have changed, as the registry key that lists them does,
// a second after the change, to let more of it land
extern "C" int       w32gui_wslwatch(void (*changed)(void *ctx), void *ctx);
// The clipboard's data in a format (W32CLIP_*), copied to buf if it has
// room: its size in bytes, or -1 if it holds none. A file is its path,
// the first of those copied, null-terminated UTF-16.
enum { W32CLIP_PNG, W32CLIP_DIBV5, W32CLIP_DIB, W32CLIP_FILE };
extern "C" long long w32gui_clip(void *, int format, void *buf, long long cap);
// Put a PNG on the clipboard, as the "PNG" format, and the same image
// as a CF_DIBV5 if dib isn't null, for programs that take no PNG (from
// which Windows makes CF_DIB and CF_BITMAP). Returns 0 on failure.
extern "C" int       w32gui_clipput(void *, void const *png, long long len,
                                    void const *dib, long long diblen);
extern "C" int       w32gui_reveal(unsigned short const *dir);
// Show a file selected in Explorer: a path with backslashes
extern "C" int       w32gui_select(unsigned short const *file);
extern "C" void      w32gui_letfront(unsigned long pid);  // AllowSetForegroundWindow
// Accessibility (a11y_win32.cpp): what a publish changed, told to UI
// Automation's clients, if any listen
extern "C" void      w32gui_axevents(void *, W32AxEvent const *, int n);
// The checklist's "ns" checks, through the providers' own methods as a
// client's calls reach them: the result's text, "ok" if it passed,
// into out (UTF-8, cap bytes with its NUL)
extern "C" void      w32gui_axdrive(void *, char const *cmd, int len, char *out, int cap);


#if PROSPERO_GUIEDGE

#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>  // DROPFILES
#include <shobjidl.h>  // IFileOpenDialog
#define MIN_SPELLING_NTDDI 0  // the GUI's floor is Windows 7: none there
#include <spellcheck.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// Resources: the icon (assets/prospero.ico, by tools/icons.py: BMPs to
// 64, then a 256 PNG) and its group, the version information, for the
// name that notifications and Task Manager show (FileDescription) and
// the version Explorer's Details show (PROSPERO_VERSION_FIXED, the
// fixed numbers, and PROSPERO_VERSION_UTF16, its text, set by CMake), and
// the manifest (per-monitor DPI awareness v2, common controls v6, the
// Windows versions it targets, and the version, from
// assets/prospero.manifest.in, configured into the build directory), by
// the assembler's include path (-Wa,-I, set by CMake). The pattern is
// platform/gui_windows.c in skeeto/tugz, https://github.com/skeeto/tugz.
// Each .incbin of the icon is a slice at its offset in the file, which
// tools/icons.py --offsets prints, and must follow it. Strings are
// UTF-16, as numbers.
__asm__(
    "    .section .rsrc,\"dr\"\n"
    "    .p2align 2\n"
    ".Lroot: .long 0, 0\n"
    "    .short 0, 0, 0, 4\n"
    "    .long 3, 0x80000000 + (.Licons - .Lroot)\n"    // RT_ICON
    "    .long 14, 0x80000000 + (.Lgroups - .Lroot)\n"  // RT_GROUP_ICON
    "    .long 16, 0x80000000 + (.Lvers - .Lroot)\n"    // RT_VERSION
    "    .long 24, 0x80000000 + (.Lmans - .Lroot)\n"    // RT_MANIFEST
    ".Licons: .long 0, 0\n"
    "    .short 0, 0, 0, 8\n"
    "    .irp i, 1, 2, 3, 4, 5, 6, 7, 8\n"
    "    .long \\i, 0x80000000 + (.Licon\\i - .Lroot)\n"
    "    .endr\n"
    "    .irp i, 1, 2, 3, 4, 5, 6, 7, 8\n"
    ".Licon\\i: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 0, .Licondata\\i - .Lroot\n"            // language neutral
    "    .endr\n"
    ".Lgroups: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 1, 0x80000000 + (.Lgroup - .Lroot)\n"
    ".Lgroup: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 0, .Lgroupdata - .Lroot\n"
    "    .irp i, 1, 2, 3, 4, 5, 6, 7, 8\n"
    ".Licondata\\i:\n"
    "    .rva .Lico\\i\n"
    "    .long .Lico\\i\\()end - .Lico\\i, 0, 0\n"
    "    .endr\n"
    ".Lgroupdata:\n"
    "    .rva .Lgrp\n"
    "    .long .Lgrpend - .Lgrp, 0, 0\n"
    ".Lvers: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 1, 0x80000000 + (.Lverid - .Lroot)\n"
    ".Lverid: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 0x409, .Lverdata - .Lroot\n"
    ".Lverdata:\n"
    "    .rva .Lvi\n"
    "    .long .Lviend - .Lvi, 0, 0\n"
    ".Lmans: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 1, 0x80000000 + (.Lmanid - .Lroot)\n"
    ".Lmanid: .long 0, 0\n"
    "    .short 0, 0, 0, 1\n"
    "    .long 0x409, .Lmandata - .Lroot\n"
    ".Lmandata:\n"
    "    .rva .Lman\n"
    "    .long .Lmanend - .Lman, 0, 0\n"
    // The group: each icon's entry in the file but for its offset, then
    // its ID; then the icons, at their offsets in the file, the PNG last
    "    .p2align 2\n"
    ".Lgrp: .short 0, 1, 8\n"
    "    .incbin \"assets/prospero.ico\", 6, 12\n"
    "    .short 1\n"
    "    .incbin \"assets/prospero.ico\", 22, 12\n"
    "    .short 2\n"
    "    .incbin \"assets/prospero.ico\", 38, 12\n"
    "    .short 3\n"
    "    .incbin \"assets/prospero.ico\", 54, 12\n"
    "    .short 4\n"
    "    .incbin \"assets/prospero.ico\", 70, 12\n"
    "    .short 5\n"
    "    .incbin \"assets/prospero.ico\", 86, 12\n"
    "    .short 6\n"
    "    .incbin \"assets/prospero.ico\", 102, 12\n"
    "    .short 7\n"
    "    .incbin \"assets/prospero.ico\", 118, 12\n"
    "    .short 8\n"
    ".Lgrpend:\n"
    "    .p2align 3\n"
    ".Lico1: .incbin \"assets/prospero.ico\", 134, 1128\n"    // 16x16
    ".Lico1end:\n"
    "    .p2align 3\n"
    ".Lico2: .incbin \"assets/prospero.ico\", 1262, 1720\n"   // 20x20
    ".Lico2end:\n"
    "    .p2align 3\n"
    ".Lico3: .incbin \"assets/prospero.ico\", 2982, 2440\n"   // 24x24
    ".Lico3end:\n"
    "    .p2align 3\n"
    ".Lico4: .incbin \"assets/prospero.ico\", 5422, 4264\n"   // 32x32
    ".Lico4end:\n"
    "    .p2align 3\n"
    ".Lico5: .incbin \"assets/prospero.ico\", 9686, 6760\n"   // 40x40
    ".Lico5end:\n"
    "    .p2align 3\n"
    ".Lico6: .incbin \"assets/prospero.ico\", 16446, 9640\n"  // 48x48
    ".Lico6end:\n"
    "    .p2align 3\n"
    ".Lico7: .incbin \"assets/prospero.ico\", 26086, 16936\n" // 64x64
    ".Lico7end:\n"
    "    .p2align 3\n"
    ".Lico8: .incbin \"assets/prospero.ico\", 43022\n"        // 256x256, PNG
    ".Lico8end:\n"
    "    .p2align 3\n"
    ".Lman: .incbin \"prospero.manifest\"\n"
    ".Lmanend:\n"
    "    .p2align 2\n"
    ".Lvi: .short .Lviend - .Lvi, 52, 0\n"
    "    .short 86, 83, 95, 86, 69, 82, 83, 73, 79, 78, 95, 73, 78, 70, 79, 0\n"
    "    .p2align 2\n"
    "    .long 0xfeef04bd, 0x10000, " PROSPERO_VERSION_FIXED ", "
             PROSPERO_VERSION_FIXED ", 0x3f, 0, 0x40004, 1, 0, 0, 0\n"
    ".Lsfi: .short .Lsfiend - .Lsfi, 0, 1\n"
    "    .short 83, 116, 114, 105, 110, 103, 70, 105, 108, 101, 73, 110, 102, 111, 0\n"
    "    .p2align 2\n"
    ".Lst: .short .Lstend - .Lst, 0, 1\n"
    "    .short 48, 52, 48, 57, 48, 52, 66, 48, 0\n"
    "    .p2align 2\n"
    ".Ls0: .short .Ls0end - .Ls0, 9, 1\n"
    "    .short 70, 105, 108, 101, 68, 101, 115, 99, 114, 105, 112, 116, 105, 111, 110, 0\n"
    "    .p2align 2\n"
    "    .short 80, 114, 111, 115, 112, 101, 114, 111, 0\n"
    ".Ls0end:\n"
    "    .p2align 2\n"
    ".Ls1: .short .Ls1end - .Ls1, 9, 1\n"
    "    .short 80, 114, 111, 100, 117, 99, 116, 78, 97, 109, 101, 0\n"
    "    .p2align 2\n"
    "    .short 80, 114, 111, 115, 112, 101, 114, 111, 0\n"
    ".Ls1end:\n"
    "    .p2align 2\n"
    ".Ls2: .short .Ls2end - .Ls2, (.Ls2end - .Ls2v)/2, 1\n"
    "    .short 70, 105, 108, 101, 86, 101, 114, 115, 105, 111, 110, 0\n"
    "    .p2align 2\n"
    ".Ls2v: .short " PROSPERO_VERSION_UTF16 ", 0\n"
    ".Ls2end:\n"
    "    .p2align 2\n"
    ".Ls3: .short .Ls3end - .Ls3, (.Ls3end - .Ls3v)/2, 1\n"
    "    .short 80, 114, 111, 100, 117, 99, 116, 86, 101, 114, 115, 105, 111, 110, 0\n"
    "    .p2align 2\n"
    ".Ls3v: .short " PROSPERO_VERSION_UTF16 ", 0\n"
    ".Ls3end:\n"
    "    .p2align 2\n"
    ".Ls4: .short .Ls4end - .Ls4, 13, 1\n"
    "    .short 79, 114, 105, 103, 105, 110, 97, 108, 70, 105, 108, 101, 110, 97, 109, 101, 0\n"
    "    .p2align 2\n"
    "    .short 112, 114, 111, 115, 112, 101, 114, 111, 46, 101, 120, 101, 0\n"
    ".Ls4end:\n"
    "    .p2align 2\n"
    ".Lstend:\n"
    ".Lsfiend:\n"
    ".Lvfi: .short .Lvfiend - .Lvfi, 0, 1\n"
    "    .short 86, 97, 114, 70, 105, 108, 101, 73, 110, 102, 111, 0\n"
    "    .p2align 2\n"
    ".Lvar: .short .Lvarend - .Lvar, 4, 0\n"
    "    .short 84, 114, 97, 110, 115, 108, 97, 116, 105, 111, 110, 0\n"
    "    .p2align 2\n"
    "    .short 0x409, 1200\n"
    ".Lvarend:\n"
    ".Lvfiend:\n"
    ".Lviend:\n"
    "    .text\n"
);

// mingw declares these only for newer NTDDI_VERSIONs
enum {
    NIN_BALLOONUSERCLICK_     = WM_USER + 5,
    NIIF_LARGE_ICON_          = 0x20,
    NIIF_RESPECT_QUIET_TIME_  = 0x80,
};

enum {
    WM_APP_WAKE = WM_APP + 1,
    WM_APP_TRAY,              // the tray icon's notifications
    WM_APP_FRONT,             // the save dialog (wp) to bring forward
    WM_APP_TOAST,             // toast wp clicked, or refused (lp 1)
    TIMER_MODAL = 1,
    TRAY_ID     = 1,
    TRAY_CMD    = 100,        // + the TRAY_* item, as a menu command
};

struct W32Gui {
    W32Hooks                hooks;
    HWND                    hwnd;        // null while shed
    HWND                    msgwin;      // hidden, for wakes and the tray
    NOTIFYICONDATAW         nid;
    int                     trayon;      // the icon is there
    int                     trayheld;    // as w32gui_trayopen asked
    int                     toastid;     // the balloon's, while one is out
    UINT                    taskbarmsg;  // Explorer started (again): add the icon
    HANDLE                  timer;       // high-resolution waitable timer
    ID3D11Device           *device;
    ID3D11DeviceContext    *context;
    IDXGISwapChain         *swapchain;
    ID3D11RenderTargetView *rtv;
    int                     warp;        // the hardware device failed: WARP
    int                     presented;   // this device has shown a frame
    LONG                    wakeflag;    // a wake message is queued
    int                     occluded;
    int                     inmodal;     // inside a move, size or menu loop
    int                     width, height;
    int                     framedark;   // the title bar: -1 unset, 0, 1
    int                     showmax;     // show it maximized
    int                     drivetheme;  // the checklist's system theme:
                                         // 1 light, 2 dark, 0 the real one
    float                   repdelay;    // the key repeat (keyrepeat): seconds
    float                   repgap;      // to the first repeat, and between
    int                     ole;         // OleInitialize succeeded: an STA
    int                     dropon;      // the window's drop target is registered
    int                     dragin;      // a drag is over it, entered and not gone
    int                     dragknown;   // what it holds was read (dragload)
    W32DragLoad             dragload;
    wchar_t                *dragpath;    // DragEnter's path, 32768 units, while
                                         // the drop target is registered
    IDropTargetHelper      *draghelp;    // shows Explorer's drag image, or null
    IDataObject            *dragobj;     // the checklist's drag, while it lasts
};

// The Keyboard control panel's repeat delay, 0 to 3 for a quarter second
// to a second, and repeat rate, 0 to 31 for about 2.5 to 30 a second.
// Asked again at each press, so a change counts at once.
static void keyrepeat(W32Gui *w)
{
    UINT delay = 1, speed = 31;  // the defaults
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delay, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &speed, 0);
    delay = delay>3  ? 3  : delay;
    speed = speed>31 ? 31 : speed;
    w->repdelay = 0.25f * (float)(delay + 1);
    w->repgap   = 1 / (2.5f + 27.5f*(float)speed/31);
}

extern "C" void w32gui_keyrepeat(void *p, float *delay, float *interval)
{
    W32Gui *w = (W32Gui *)p;
    *delay    = w->repdelay;
    *interval = w->repgap;
}

// The program's icon (resources, above) at a system metric's size,
// shared: loaded once, never destroyed.
static HICON appicon(int metric)
{
    int n = GetSystemMetrics(metric);
    return (HICON)LoadImageW(GetModuleHandleW(0), MAKEINTRESOURCEW(1),
                             IMAGE_ICON, n, n, LR_SHARED);
}

// Whether apps should be dark, as Settings > Personalization > Colors
// says, or as the checklist pretends. Light where unset, as before
// Windows 10 1809.
static int systemdark(W32Gui *w)
{
    if (w->drivetheme) {
        return w->drivetheme == 2;
    }
    DWORD v = 1, n = sizeof(v);
    LSTATUS r = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, 0, &v, &n
    );
    return r==ERROR_SUCCESS && v==0;
}

static int makertv(W32Gui *w)
{
    ID3D11Texture2D *back = 0;
    if (FAILED(w->swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        return 0;
    }
    HRESULT r = w->device->CreateRenderTargetView(back, 0, &w->rtv);
    back->Release();
    return SUCCEEDED(r);
}

static void resetdevice(W32Gui *w);

static void resize(W32Gui *w, int width, int height)
{
    if (!w->swapchain || width<=0 || height<=0) {
        return;
    }
    if (width==w->width && height==w->height) {
        return;
    }
    if (w->rtv) {
        w->rtv->Release();
        w->rtv = 0;
    }
    w->width  = width;
    w->height = height;
    HRESULT r = w->swapchain->ResizeBuffers(0, (UINT)width, (UINT)height,
                                            DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(r) || !makertv(w)) {
        resetdevice(w);
    }
}

static int inputkind(UINT msg)
{
    switch (msg) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
        return W32IN_MOVE;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
        return W32IN_BUTTON;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return W32IN_WHEEL;
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        return W32IN_KEY;
    case WM_CHAR:
        return W32IN_TEXT;
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
        return W32IN_FOCUS;
    case WM_INPUTLANGCHANGE: case WM_DEVICECHANGE: case WM_SETTINGCHANGE:
        return W32IN_OTHER;
    }
    return -1;
}

// The window's geometry (GEOM_*), unless minimized: its frame, or when
// maximized, the frame it is restored to, whose workspace coordinates
// are offset by the primary display's task bar, if at its top or left.
static int geomnow(W32Gui *w, int *geom)
{
    if (!w->hwnd || IsIconic(w->hwnd) || !IsWindowVisible(w->hwnd)) {
        return 0;
    }
    int  max = IsZoomed(w->hwnd) != 0;
    RECT r;
    if (max) {
        WINDOWPLACEMENT wp = {};
        wp.length = sizeof(wp);
        GetWindowPlacement(w->hwnd, &wp);
        r = wp.rcNormalPosition;
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
    } else {
        GetWindowRect(w->hwnd, &r);
    }
    geom[GEOM_X]   = r.left;
    geom[GEOM_Y]   = r.top;
    geom[GEOM_W]   = r.right - r.left;
    geom[GEOM_H]   = r.bottom - r.top;
    geom[GEOM_MAX] = max;
    geom[GEOM_OK]  = 1;
    return 1;
}

static void placed(W32Gui *w)
{
    int geom[GEOM_COUNT];
    if (geomnow(w, geom)) {
        w->hooks.placed(w->hooks.gui, geom);
    }
}

#include "a11y_win32.cpp"

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    W32Gui *w = (W32Gui *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!w) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    W32Hooks *h = &w->hooks;
    w32axtrace(w, msg, wp, lp);

    // Scripted input must not be undone by the real pointer, which is
    // somewhere else entirely.
    if (h->drive && (msg==WM_MOUSELEAVE || msg==WM_NCMOUSELEAVE)) {
        return 0;
    }
    if (w32axspeechkey(w, hwnd, msg, wp, lp)) {
        return 0;
    }
    LRESULT imr;
    if (w32aximerequest(w, msg, wp, lp, &imr)) {
        return imr;
    }
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) {
        return 1;
    }
    if ((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && !(lp & (1<<30))) {
        keyrepeat(w);  // a press, not a repeat
    }
    int kind = inputkind(msg);
    if (kind >= 0) {
        h->input(h->gui, kind);
    }

    switch (msg) {
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
        // Handled (ImGui has them as buttons 3 and 4, back and forward):
        // no WM_APPCOMMAND from DefWindowProc as well
        return TRUE;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            h->minimized(h->gui, 1);
            return 0;
        }
        resize(w, LOWORD(lp), HIWORD(lp));
        h->minimized(h->gui, 0);
        h->force(h->gui);
        h->frame(h->gui);  // at once, even inside a modal resize
        placed(w);
        return 0;

    case WM_MOVE:
        placed(w);
        return 0;

    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
        w->inmodal = 1;
        h->modal(h->gui, 1);
        SetTimer(hwnd, TIMER_MODAL, 10, 0);
        return 0;
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
        w->inmodal = 0;
        h->modal(h->gui, 0);
        KillTimer(hwnd, TIMER_MODAL);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_MODAL) {
            h->tick(h->gui);
            return 0;
        }
        break;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        w->occluded = 0;
        h->minimized(h->gui, 0);
        h->force(h->gui);
        if (w->inmodal) {
            h->frame(h->gui);
        }
    } return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && w->occluded) {
            w->occluded = 0;
            h->minimized(h->gui, 0);
            h->force(h->gui);
        }
        break;

    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        SetWindowPos(hwnd, 0, r->left, r->top, r->right-r->left,
                     r->bottom-r->top, SWP_NOZORDER|SWP_NOACTIVATE);
        h->scale(h->gui, (float)HIWORD(wp) / 96.0f);
        h->force(h->gui);
    } return 0;

    case WM_SETTINGCHANGE:
        if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
            h->systheme(h->gui, systemdark(w));
        }
        break;

    case WM_SYSKEYDOWN:
        // No menu loop for F10 or Alt, but Alt+F4 still closes.
        if (wp != VK_F4) {
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) {
            return 0;
        }
        break;

    case WM_CLOSE:
        // A request the core may decline: it closes the window itself
        h->close(h->gui);
        return 0;

    case WM_DROPFILES: {
        HDROP    d  = (HDROP)wp;
        UINT     n  = DragQueryFileW(d, 0xffffffff, 0, 0);
        // Where, in client coordinates; FALSE outside the client area
        POINT    pt = {};
        int      at = DragQueryPoint(d, &pt) != FALSE;
        wchar_t *p  = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, 32768*sizeof(wchar_t));
        for (UINT i = 0; p && i < n; i++) {
            if (DragQueryFileW(d, i, p, 32768)) {
                h->drop(h->gui, (unsigned short const *)p, (int)pt.x, (int)pt.y, at);
            }
        }
        if (p) HeapFree(GetProcessHeap(), 0, p);
        DragFinish(d);
    } return 0;

    case WM_GETOBJECT: {
        LRESULT r;
        if (w32axroot(w, wp, lp, &r)) {
            return r;
        }
    } break;

    case WM_DESTROY:
        w32axgone(w);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// The hidden window's: wakes, which come here whether or not the main
// window exists, and the tray icon's clicks and menu.
static LRESULT CALLBACK msgproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    W32Gui *w = (W32Gui *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!w) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    W32Hooks *h = &w->hooks;
    if (msg && msg==w->taskbarmsg) {
        // Explorer started over, and lost every icon: this one again
        if (w->trayon) {
            w->nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
            Shell_NotifyIconW(NIM_ADD, &w->nid);
        }
        return 0;
    }
    switch (msg) {
    case WM_APP_WAKE:
        // Cleared before draining: a post during the drain wakes again.
        InterlockedExchange(&w->wakeflag, 0);
        h->wake(h->gui);
        return 0;
    case WM_APP_FRONT: {
        // From this thread, which has the foreground while the user
        // works in the window, where the dialog's own thread may not
        HWND d = (HWND)wp;
        if (IsWindow(d) && IsWindowVisible(d) && GetForegroundWindow()!=d) {
            SetForegroundWindow(d);
        }
    } return 0;
    case WM_APP_TRAY:
        switch (LOWORD(lp)) {
        case NIN_BALLOONUSERCLICK_:
            if (w->toastid) {
                h->toasted(h->gui, w->toastid, 0);
            }
            return 0;
        case WM_LBUTTONUP:
            h->tray(h->gui, 0);  // TRAY_OPEN
            return 0;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU: {
            if (!w->trayheld) {
                return 0;  // there for a balloon alone
            }
            HMENU m = CreatePopupMenu();
            AppendMenuW(m, MF_STRING, TRAY_CMD+0, L"Open Prospero");
            AppendMenuW(m, MF_STRING, TRAY_CMD+1, L"Stop all sessions");
            AppendMenuW(m, MF_SEPARATOR, 0, 0);
            AppendMenuW(m, MF_STRING, TRAY_CMD+2, L"Quit Prospero");
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);  // so that the menu goes away
            TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, 0);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            DestroyMenu(m);
        } return 0;
        }
        return 0;
    case WM_APP_TOAST:
        h->toasted(h->gui, (int)wp, (int)lp);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp)>=TRAY_CMD && LOWORD(wp)<TRAY_CMD+3) {
            h->tray(h->gui, LOWORD(wp) - TRAY_CMD);
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int makedevice(W32Gui *w, D3D_DRIVER_TYPE type)
{
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount       = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow      = w->hwnd;
    sd.SampleDesc.Count  = 1;
    sd.Windowed          = TRUE;
    sd.SwapEffect        = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT r = D3D11CreateDeviceAndSwapChain(
        0, type, 0, 0, levels, 2, D3D11_SDK_VERSION, &sd, &w->swapchain,
        &w->device, &got, &w->context
    );
    if (r == DXGI_ERROR_INVALID_CALL) {
        // Before Windows 10: no flip discard, so the classic model.
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        r = D3D11CreateDeviceAndSwapChain(
            0, type, 0, 0, levels, 2, D3D11_SDK_VERSION, &sd, &w->swapchain,
            &w->device, &got, &w->context
        );
    }
    return r == S_OK;
}

static void dropdevice(W32Gui *w)
{
    if (w->rtv)       w->rtv->Release();
    if (w->swapchain) w->swapchain->Release();
    if (w->context)   w->context->Release();
    if (w->device)    w->device->Release();
    w->rtv       = 0;
    w->swapchain = 0;
    w->context   = 0;
    w->device    = 0;
}

// The device, swap chain and render target: hardware, else WARP, as a
// VM or a remote session may have no GPU.
static int makedevices(W32Gui *w)
{
    int ok = 0;
    if (!w->warp) {
        ok = makedevice(w, D3D_DRIVER_TYPE_HARDWARE) && makertv(w);
        if (!ok) {
            dropdevice(w);
            w->warp = 1;
        }
    }
    if (!ok) {
        ok = makedevice(w, D3D_DRIVER_TYPE_WARP) && makertv(w);
        if (!ok) {
            dropdevice(w);
            return 0;
        }
    }
    IDXGIFactory *factory = 0;
    if (SUCCEEDED(w->swapchain->GetParent(IID_PPV_ARGS(&factory)))) {
        factory->MakeWindowAssociation(w->hwnd, DXGI_MWA_NO_ALT_ENTER);
        factory->Release();
    }
    w->presented = 0;
    return 1;
}

// A new device for one removed or reset. Some drivers (VirtualBox's on
// Windows 7) make a hardware device whose first Present already fails,
// so one lost before it ever showed a frame gives way to WARP for good.
// The DX11 backend's shutdown destroys every viewport's platform data,
// the main window's too, so both backends go round.
static void resetdevice(W32Gui *w)
{
    if (!w->presented) {
        w->warp = 1;
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    dropdevice(w);
    if (!makedevices(w)) {
        MessageBoxW(w->hwnd, L"Could not create a Direct3D 11 device.",
                    L"Prospero", MB_ICONERROR);
        ExitProcess(2);
    }
    ImGui_ImplWin32_Init(w->hwnd);
    ImGui_ImplDX11_Init(w->device, w->context);
    w->hooks.force(w->hooks.gui);
}

// The window's OLE drop target, through which drags and drops arrive
// (DragAcceptFiles stays for sources that only post WM_DROPFILES). It
// reads what a drag holds as it enters, and tells the core that and
// where the drag is, answering COPY, or NONE where the core would
// refuse a drop, never MOVE. Explorer's drag image goes on showing over
// the window, with that answer's badge, through the shell's drag image
// manager (IDropTargetHelper), told each step after the answer. A
// drop's files are handed on as a copy of their HDROP, posted as
// WM_DROPFILES, so that its walker stays the one way paths arrive, the
// source let go before any is touched. Static, its count a constant,
// as the window holds it, never the source.
struct W32Drop : IDropTarget {
    W32Gui *w = 0;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override
    {
        if (IsEqualIID(id, __uuidof(IUnknown)) || IsEqualIID(id, __uuidof(IDropTarget))) {
            *out = this;
            return S_OK;
        }
        *out = 0;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override  { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    // What o holds, into w->dragload, 0 if not known. Files: their
    // count, and of the first W32DRAG_SCAN, the folders among those the
    // core's drive classifier lets be statted, a fixed, removable or RAM
    // disk's, never a share's, an optical drive's, or a UNC path's,
    // which are counted as unprobed. The format is asked first, which renders
    // nothing; only a drag that has files is asked for them. Else text,
    // or neither: a zip's contents, a browser's image.
    int read(IDataObject *o)
    {
        W32DragLoad *l  = &w->dragload;
        FORMATETC    fe = {CF_HDROP, 0, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        *l = {};
        if (o->QueryGetData(&fe) != S_OK) {
            FORMATETC te = fe;
            te.cfFormat  = CF_UNICODETEXT;
            l->text      = o->QueryGetData(&te) == S_OK;
            te.cfFormat  = CF_TEXT;
            l->text      = l->text || o->QueryGetData(&te)==S_OK;
            return 1;
        }
        STGMEDIUM sm = {};
        if (!w->dragpath || o->GetData(&fe, &sm)!=S_OK) {
            return 0;
        } else if (sm.tymed != TYMED_HGLOBAL) {
            ReleaseStgMedium(&sm);
            return 0;
        }
        HDROP h    = (HDROP)sm.hGlobal;
        UINT  n    = DragQueryFileW(h, 0xffffffff, 0, 0);
        l->items   = n;
        l->scanned = n<W32DRAG_SCAN ? (int)n : W32DRAG_SCAN;
        l->files   = l->scanned;
        for (int i = 0; i < l->scanned; i++) {
            wchar_t *p = w->dragpath;
            if (DragQueryFileW(h, (UINT)i, p, 32768) &&
                    w->hooks.dragprobe(w->hooks.gui, (unsigned short const *)p)) {
                DWORD attr = GetFileAttributesW(p);
                l->dirs += attr!=INVALID_FILE_ATTRIBUTES && attr&FILE_ATTRIBUTE_DIRECTORY;
            } else {
                l->unprobed++;
            }
        }
        ReleaseStgMedium(&sm);
        return 1;
    }

    // At pt, on the screen: the hook's verdict, as an effect
    DWORD over(POINTL pt, DWORD allowed)
    {
        if (!w->dragin || !w->hwnd) {
            return DROPEFFECT_NONE;
        }
        POINT p  = {pt.x, pt.y};
        RECT  cr = {};
        ScreenToClient(w->hwnd, &p);
        GetClientRect(w->hwnd, &cr);
        int at      = PtInRect(&cr, p) != FALSE;
        int refused = w->hooks.dragover(w->hooks.gui, W32DRAG_OVER, (int)p.x, (int)p.y, at,
                                        w->dragknown ? &w->dragload : 0);
        return allowed&DROPEFFECT_COPY && !refused ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    }

    void leave()
    {
        w->dragin    = 0;
        w->dragknown = 0;
        w->hooks.dragover(w->hooks.gui, W32DRAG_LEAVE, 0, 0, 0, 0);
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *o, DWORD, POINTL pt, DWORD *effect) override
    {
        w->dragin    = o != 0;
        w->dragknown = o && read(o);
        *effect      = over(pt, *effect);
        if (w->draghelp && w->hwnd) {
            POINT p = {pt.x, pt.y};
            w->draghelp->DragEnter(w->hwnd, o, &p, *effect);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD *effect) override
    {
        *effect = over(pt, *effect);
        if (w->draghelp) {
            POINT p = {pt.x, pt.y};
            w->draghelp->DragOver(&p, *effect);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        leave();
        if (w->draghelp) {
            w->draghelp->DragLeave();
        }
        return S_OK;
    }

    // Asked once more at the drop's point: refused there, it is as if
    // the drag had left
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *o, DWORD, POINTL pt, DWORD *effect) override
    {
        FORMATETC fe   = {CF_HDROP, 0, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM sm   = {};
        HGLOBAL   copy = 0;
        if (o && over(pt, *effect)!=DROPEFFECT_NONE && o->GetData(&fe, &sm)==S_OK) {
            SIZE_T size = sm.tymed==TYMED_HGLOBAL ? GlobalSize(sm.hGlobal) : 0;
            copy        = size>=sizeof(DROPFILES) ? GlobalAlloc(GMEM_MOVEABLE, size) : 0;
            void *src   = copy ? GlobalLock(sm.hGlobal) : 0;
            void *dst   = src  ? GlobalLock(copy) : 0;
            if (dst) {
                // Where, in client coordinates, or off the client area
                memcpy(dst, src, size);
                POINT p  = {pt.x, pt.y};
                RECT  cr = {};
                ScreenToClient(w->hwnd, &p);
                GetClientRect(w->hwnd, &cr);
                DROPFILES *df = (DROPFILES *)dst;
                df->pt  = p;
                df->fNC = !PtInRect(&cr, p);
                GlobalUnlock(copy);
            }
            if (src) GlobalUnlock(sm.hGlobal);
            if (!dst && copy) {
                GlobalFree(copy);
                copy = 0;
            }
            ReleaseStgMedium(&sm);
        }
        if (copy && !PostMessageW(w->hwnd, WM_DROPFILES, (WPARAM)copy, 0)) {
            GlobalFree(copy);
            copy = 0;
        }
        *effect = copy ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        leave();
        if (w->draghelp && copy) {
            POINT p = {pt.x, pt.y};
            w->draghelp->Drop(o, &p, *effect);
        } else if (w->draghelp) {
            w->draghelp->DragLeave();
        }
        return S_OK;
    }
};
static constinit W32Drop w32drop;

static int makewindow(W32Gui *w, unsigned short const *title, int const *geom);

extern "C" void *w32gui_open(W32Hooks *hooks, unsigned short const *title,
                             int const *geom)
{
    W32Gui *w = (W32Gui *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(W32Gui));
    if (!w) {
        return 0;
    }
    w->hooks      = *hooks;
    w->framedark  = -1;
    keyrepeat(w);
    w->taskbarmsg = RegisterWindowMessageW(L"TaskbarCreated");
    // A high-resolution timer waits precisely without raising the
    // system timer rate (Windows 10 1803+); otherwise a plain one.
    w->timer = CreateWaitableTimerExW(0, 0, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!w->timer) {
        w->timer = CreateWaitableTimerW(0, 0, 0);
    }

    HINSTANCE   inst = GetModuleHandleW(0);
    WNDCLASSEXW wc   = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_CLASSDC;
    wc.lpfnWndProc   = wndproc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hIcon         = appicon(SM_CXICON);
    wc.hIconSm       = appicon(SM_CXSMICON);
    wc.lpszClassName = L"prospero";
    RegisterClassExW(&wc);

    // A top-level window never shown, rather than a message-only one,
    // since a tray icon's menu needs a window that can be in front
    WNDCLASSEXW mc   = {};
    mc.cbSize        = sizeof(mc);
    mc.lpfnWndProc   = msgproc;
    mc.hInstance     = inst;
    mc.lpszClassName = L"prospero-msg";
    RegisterClassExW(&mc);
    w->msgwin = CreateWindowExW(0, L"prospero-msg", L"Prospero", WS_OVERLAPPED,
                                0, 0, 0, 0, 0, 0, inst, 0);
    if (!w->msgwin) {
        return 0;
    }
    SetWindowLongPtrW(w->msgwin, GWLP_USERDATA, (LONG_PTR)w);
    // OLE, not COM alone, for the window's drop target: this thread is
    // a single-threaded apartment from here on
    w->ole = SUCCEEDED(OleInitialize(0));
    return makewindow(w, title, geom) ? w : 0;
}

// The main window, its device, and ImGui's backends for them, which
// w32gui_shed takes down again. It goes where geom says (fitted to the
// displays already), else centered on the primary display, its client
// area geom's first size (the core's, at that display's scale).
static int makewindow(W32Gui *w, unsigned short const *title, int const *geom)
{
    W32Hooks *hooks = &w->hooks;
    HINSTANCE inst  = GetModuleHandleW(0);
    int       at    = geom[GEOM_OK];
    w->framedark = -1;
    w->width     = 0;
    w->height    = 0;
    w->showmax   = geom[GEOM_MAX];
    // Maximized from creation, for a show that does not activate (the
    // checklist's), as no show command maximizes without activating.
    // Its normal box is still the one given.
    DWORD style = WS_OVERLAPPEDWINDOW | (w->showmax ? WS_MAXIMIZE : 0);
    // A first window centered on the primary display's work area, as
    // the system's cascade would leave a big one hanging off it
    RECT  r     = {0, 0, geom[GEOM_W], geom[GEOM_H]};
    int   x     = geom[GEOM_X];
    int   y     = geom[GEOM_Y];
    if (!at) {
        AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, 0, 0);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT wa = mi.rcWork;
        x = wa.left + ((wa.right-wa.left) - (r.right-r.left))/2;
        y = wa.top  + ((wa.bottom-wa.top) - (r.bottom-r.top))/2;
        x = x<wa.left ? wa.left : x;
        y = y<wa.top  ? wa.top  : y;
    }
    w->hwnd = CreateWindowExW(
        0, L"prospero", (LPCWSTR)title, style, x, y,
        r.right-r.left, r.bottom-r.top, 0, 0, inst, 0
    );
    if (!w->hwnd) {
        return 0;
    }
    DragAcceptFiles(w->hwnd, TRUE);
    float scale = ImGui_ImplWin32_GetDpiScaleForHwnd(w->hwnd);

    if (!makedevices(w)) {
        DestroyWindow(w->hwnd);
        w->hwnd = 0;
        return 0;
    }
    RECT cr;
    GetClientRect(w->hwnd, &cr);
    w->width  = cr.right;
    w->height = cr.bottom;

    ImGui_ImplWin32_Init(w->hwnd);
    ImGui_ImplDX11_Init(w->device, w->context);
    hooks->scale(hooks->gui, scale);

    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, (LONG_PTR)w);
    w32drop.w = w;
    w->dropon = w->ole && SUCCEEDED(RegisterDragDrop(w->hwnd, &w32drop));
    if (w->dropon) {
        w->dragpath = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, 32768*sizeof(wchar_t));
        // The shell's drag image manager (CLSID_DragDropHelper), by its
        // own value: mingw defines that only with DEFINE_GUID's INITGUID
        static CLSID const helper = {0x4657278a, 0x411b, 0x11d2,
                                     {0x83, 0x9a, 0x00, 0xc0, 0x4f, 0xd9, 0x18, 0xd0}};
        if (FAILED(CoCreateInstance(helper, 0, CLSCTX_INPROC_SERVER,
                                    __uuidof(IDropTargetHelper), (void **)&w->draghelp))) {
            w->draghelp = 0;
        }
    }
    return 1;
}

// The main window goes, with its device and backends, and without the
// quit message its destruction would post: wakes and the tray go on
// through the hidden window.
extern "C" void w32gui_shed(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd) {
        return;
    }
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
    if (w->dropon) {
        RevokeDragDrop(w->hwnd);
        w->dropon = 0;
    }
    if (w->dragobj) {
        w->dragobj->Release();
        w->dragobj = 0;
    }
    if (w->draghelp) {
        w->draghelp->Release();
        w->draghelp = 0;
    }
    if (w->dragpath) {
        HeapFree(GetProcessHeap(), 0, w->dragpath);
        w->dragpath = 0;
    }
    w->dragin    = 0;
    w->dragknown = 0;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    dropdevice(w);
    DestroyWindow(w->hwnd);
    w->hwnd     = 0;
    w->occluded = 0;
    w->inmodal  = 0;
}

extern "C" int w32gui_reopen(void *p, unsigned short const *title, int const *geom)
{
    W32Gui *w = (W32Gui *)p;
    return w->hwnd || makewindow(w, title, geom);
}

struct Displays {
    int *xywh;
    int  max;
    int  n;
};

static BOOL CALLBACK adddisplay(HMONITOR m, HDC, LPRECT, LPARAM arg)
{
    Displays   *d  = (Displays *)arg;
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (d->n<d->max && GetMonitorInfoW(m, &mi)) {
        int i = d->n++;
        if (mi.dwFlags & MONITORINFOF_PRIMARY) {
            for (; i > 0; i--) {  // the primary first
                for (int k = 0; k < 4; k++) {
                    d->xywh[4*i+k] = d->xywh[4*(i-1)+k];
                }
            }
        }
        RECT r = mi.rcWork;
        d->xywh[4*i+0] = r.left;
        d->xywh[4*i+1] = r.top;
        d->xywh[4*i+2] = r.right - r.left;
        d->xywh[4*i+3] = r.bottom - r.top;
    }
    return TRUE;
}

extern "C" int w32gui_displays(int *xywh, int max)
{
    Displays d = {xywh, max, 0};
    EnumDisplayMonitors(0, 0, adddisplay, (LPARAM)&d);
    return d.n;
}

extern "C" float w32gui_scale0(void)
{
    return ImGui_ImplWin32_GetDpiScaleForMonitor(
        MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)
    );
}

extern "C" int w32gui_where(void *p, int *geom)
{
    return geomnow((W32Gui *)p, geom);
}

extern "C" void w32gui_place(void *p, int const *geom)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd || !geom[GEOM_OK]) {
        return;
    }
    if (IsZoomed(w->hwnd)) {
        ShowWindow(w->hwnd, SW_RESTORE);
    }
    SetWindowPos(w->hwnd, 0, geom[GEOM_X], geom[GEOM_Y], geom[GEOM_W],
                 geom[GEOM_H], SWP_NOZORDER|SWP_NOACTIVATE);
    if (geom[GEOM_MAX]) {
        ShowWindow(w->hwnd, SW_MAXIMIZE);
    }
}

// The tray icon, there while held (w32gui_trayopen) or while a balloon
// is out, its tip as given, else the program's name.
static int trayup(W32Gui *w, unsigned short const *tip)
{
    NOTIFYICONDATAW *n = &w->nid;
    if (!w->trayon) {
        *n = {};
        n->cbSize           = sizeof(*n);
        n->hWnd             = w->msgwin;
        n->uID              = TRAY_ID;
        n->uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        n->uCallbackMessage = WM_APP_TRAY;
        n->hIcon            = appicon(SM_CXSMICON);
    }
    if (tip || !w->trayon) {
        tip = tip ? tip : (unsigned short const *)L"Prospero";
        int i = 0;
        for (; tip[i] && i<(int)(sizeof(n->szTip)/2)-1; i++) {
            n->szTip[i] = tip[i];
        }
        n->szTip[i] = 0;
    }
    n->uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    if (!w->trayon) {
        w->trayon = Shell_NotifyIconW(NIM_ADD, n) != 0;
    } else {
        Shell_NotifyIconW(NIM_MODIFY, n);
    }
    return w->trayon;
}

static void traydown(W32Gui *w)
{
    if (w->trayon) {
        Shell_NotifyIconW(NIM_DELETE, &w->nid);
        w->trayon = 0;
    }
}

extern "C" int w32gui_trayopen(void *p, unsigned short const *tip)
{
    W32Gui *w = (W32Gui *)p;
    w->trayheld = trayup(w, tip);
    return w->trayheld;
}

extern "C" void w32gui_trayclose(void *p)
{
    W32Gui *w = (W32Gui *)p;
    w->trayheld = 0;
    if (!w->toastid) {
        traydown(w);
    }
}

// Copy UTF-16 into a field of cap units, never splitting a surrogate pair.
static void wcopy(WCHAR *dst, int cap, unsigned short const *src)
{
    int i = 0;
    for (; src && src[i] && i<cap-1; i++) {
        dst[i] = src[i];
    }
    if (i && dst[i-1]>=0xd800 && dst[i-1]<=0xdbff) {
        i--;  // the pair's first half alone
    }
    dst[i] = 0;
}

extern "C" int w32gui_toast(void *p, int id, unsigned short const *title,
                            unsigned short const *body)
{
    W32Gui *w  = (W32Gui *)p;
    DWORD   on = 1, size = sizeof(on);
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                 L"EnableBalloonTips", RRF_RT_REG_DWORD, 0, &on, &size);
    if (!on) {
        return 0;  // turned off by policy
    }
    if (w->toastid && w->toastid!=id && !w->trayheld) {
        traydown(w);  // a new icon: no late click to take for this one
    }
    w->toastid = id;
    if (!trayup(w, 0)) {
        w->toastid = 0;
        return 0;
    }
    NOTIFYICONDATAW *n = &w->nid;
    n->uFlags      = NIF_INFO;
    n->dwInfoFlags = NIIF_INFO | NIIF_LARGE_ICON_ | NIIF_RESPECT_QUIET_TIME_;
    wcopy(n->szInfoTitle, sizeof(n->szInfoTitle)/2, title);
    wcopy(n->szInfo, sizeof(n->szInfo)/2, body && body[0] ? body : (unsigned short const *)L" ");
    int ok = Shell_NotifyIconW(NIM_MODIFY, n) != 0;
    if (!ok) {
        w32gui_untoast(w, id);
    }
    return ok;
}

extern "C" void w32gui_untoast(void *p, int id)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->toastid || w->toastid!=id) {
        return;
    }
    w->toastid = 0;
    if (!w->trayheld) {
        traydown(w);
    } else if (w->trayon) {
        NOTIFYICONDATAW *n = &w->nid;
        n->uFlags    = NIF_INFO;
        n->szInfo[0] = 0;  // the balloon goes
        Shell_NotifyIconW(NIM_MODIFY, n);
    }
}

// Separate from opening, since showing sends WM_SIZE, which draws, which
// needs the core to know this window. The checklist's shows as created,
// maximized or not (SW_SHOWNOACTIVATE would restore it), without the
// focus.
extern "C" void w32gui_show(void *p)
{
    W32Gui *w = (W32Gui *)p;
    ShowWindow(w->hwnd, w->hooks.drive ? SW_SHOWNA :
                        w->showmax     ? SW_SHOWMAXIMIZED  : SW_SHOWDEFAULT);
}

extern "C" int w32gui_wait(void *p, long long us)
{
    W32Gui *w = (W32Gui *)p;
    if (us < 0) {
        MsgWaitForMultipleObjectsEx(0, 0, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } else if (us > 0) {
        LARGE_INTEGER due;
        due.QuadPart = -us * 10;  // relative, in 100 ns units
        SetWaitableTimer(w->timer, &due, 0, 0, 0, 0);
        MsgWaitForMultipleObjectsEx(1, &w->timer, INFINITE, QS_ALLINPUT,
                                    MWMO_INPUTAVAILABLE);
    }
    MSG m;
    while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) {
            return 0;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 1;
}

extern "C" void w32gui_wake(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!InterlockedExchange(&w->wakeflag, 1)) {
        PostMessageW(w->msgwin, WM_APP_WAKE, 0, 0);
    }
}

extern "C" void w32gui_newframe(void *)
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
}

extern "C" void w32gui_present(void *p, int present, unsigned clear)
{
    W32Gui     *w  = (W32Gui *)p;
    ImDrawData *dd = ImGui::GetDrawData();
    if (!present) {
        // Atlas growth must reach the GPU even when the picture holds.
        for (int i = 0; dd->Textures && i < dd->Textures->Size; i++) {
            ImTextureData *tex = (*dd->Textures)[i];
            if (tex->Status != ImTextureStatus_OK) {
                ImGui_ImplDX11_UpdateTexture(tex);
            }
        }
        return;
    }
    float rgba[4] = {
        (float)(clear&255)/255, (float)(clear>>8&255)/255,
        (float)(clear>>16&255)/255, 1,
    };
    w->context->OMSetRenderTargets(1, &w->rtv, 0);
    w->context->ClearRenderTargetView(w->rtv, rgba);
    ImGui_ImplDX11_RenderDrawData(dd);
    HRESULT r = w->swapchain->Present(1, 0);
    if (r == DXGI_STATUS_OCCLUDED) {
        // Nothing shows: rest until painted or activated again.
        w->occluded = 1;
        w->hooks.minimized(w->hooks.gui, 1);
    } else if (FAILED(r)) {
        resetdevice(w);
    } else {
        w->presented = 1;
    }
}

extern "C" long long w32gui_refresh(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd) {
        return 1000000 / 60;
    }
    HDC dc = GetDC(w->hwnd);
    int hz = GetDeviceCaps(dc, VREFRESH);
    ReleaseDC(w->hwnd, dc);
    return 1000000 / (hz>1 ? hz : 60);
}

// Arrow keys for a modal size loop, paced like a hand on the keyboard,
// so the loop runs long enough for its timer and wakes to matter.
struct ModalSteer {
    HWND hwnd;
    int  steps;
};

static DWORD WINAPI steermodal(void *arg)
{
    ModalSteer *s = (ModalSteer *)arg;
    Sleep(100);
    PostMessageW(s->hwnd, WM_KEYDOWN, VK_RIGHT, 1);  // picks the right edge
    for (int i = 0; i < s->steps; i++) {
        Sleep(60);
        PostMessageW(s->hwnd, WM_KEYDOWN, VK_RIGHT, 1);
    }
    Sleep(60);
    PostMessageW(s->hwnd, WM_KEYDOWN, VK_RETURN, 1);
    return 0;
}

static DWORD WINAPI announcetheme(void *hwnd)
{
    SendMessageW((HWND)hwnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    return 0;
}

// An HDROP of paths, each ending in a '\n' (the last perhaps not), as
// Explorer's drop gives one, at pt in client coordinates, or outside the
// client area (fnc): for WM_DROPFILES, which frees it, else freed here.
static HGLOBAL makehdrop(wchar_t const *paths, POINT pt, BOOL fnc)
{
    int n = 0;
    for (; paths[n]; n++) {}
    SIZE_T     size = sizeof(DROPFILES) + (SIZE_T)(n + 2)*sizeof(wchar_t);
    HGLOBAL    mem  = GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT, size);
    DROPFILES *df   = mem ? (DROPFILES *)GlobalLock(mem) : 0;
    if (!df) {
        if (mem) GlobalFree(mem);
        return 0;
    }
    df->pFiles = sizeof(DROPFILES);
    df->pt     = pt;
    df->fNC    = fnc;
    df->fWide  = TRUE;
    // Each path ends in a NUL, the list in another (zeroed)
    wchar_t *out = (wchar_t *)(df + 1);
    for (int i = 0; i < n; i++) {
        out[i] = paths[i]==L'\n' ? 0 : paths[i];
    }
    GlobalUnlock(mem);
    return mem;
}

// The checklist's drag, as Explorer's or an editor's comes: an object of
// the shell's own holding its files (CF_HDROP) or text
// (CF_UNICODETEXT), kept from its first move over the window to its
// leaving or drop, handed to the window's drop target at points on the
// screen.
extern "C" int w32gui_drag(void *p, int phase, int x, int y, int, int text,
                           unsigned short const *paths)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd || !w->dropon) {
        return -1;
    }
    POINT pt = {x, y};
    ClientToScreen(w->hwnd, &pt);
    POINTL at     = {pt.x, pt.y};
    DWORD  effect = DROPEFFECT_COPY|DROPEFFECT_MOVE|DROPEFFECT_LINK;  // as Explorer allows
    if (!w->dragobj && phase) {
        IDataObject *o = 0;
        if (FAILED(SHCreateDataObject(0, 0, 0, 0, __uuidof(IDataObject), (void **)&o))) {
            return -1;
        }
        HGLOBAL mem = 0;
        if (text) {
            int n = 0;
            for (; paths && paths[n]; n++) {}
            n -= n && paths[n-1]=='\n';  // the end of its one item
            mem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)(n + 1)*sizeof(wchar_t));
            wchar_t *t = mem ? (wchar_t *)GlobalLock(mem) : 0;
            if (t) {
                for (int i = 0; i < n; i++) t[i] = paths[i];
                t[n] = 0;
                GlobalUnlock(mem);
            }
        } else {
            mem = makehdrop(paths ? (wchar_t const *)paths : L"", {}, FALSE);
        }
        FORMATETC fe = {(CLIPFORMAT)(text ? CF_UNICODETEXT : CF_HDROP), 0, DVASPECT_CONTENT, -1,
                        TYMED_HGLOBAL};
        STGMEDIUM sm = {};
        sm.tymed   = TYMED_HGLOBAL;
        sm.hGlobal = mem;
        if (!mem || FAILED(o->SetData(&fe, &sm, TRUE))) {
            if (mem) GlobalFree(mem);
            o->Release();
            return -1;
        }
        w->dragobj = o;
        w32drop.DragEnter(o, 0, at, &effect);
        if (phase == 1) {
            return effect != DROPEFFECT_NONE;
        }
        effect = DROPEFFECT_COPY|DROPEFFECT_MOVE|DROPEFFECT_LINK;
    }
    if (phase == 1) {
        w32drop.DragOver(0, at, &effect);
        return effect != DROPEFFECT_NONE;
    } else if (phase == 2) {
        w32drop.DragOver(0, at, &effect);
        if (effect != DROPEFFECT_NONE) {
            // As OLE drops only where the target said it would take it
            effect = DROPEFFECT_COPY|DROPEFFECT_MOVE|DROPEFFECT_LINK;
            w32drop.Drop(w->dragobj, 0, at, &effect);
        } else {
            w32drop.DragLeave();
        }
    } else {
        w32drop.DragLeave();
    }
    if (w->dragobj) {
        w->dragobj->Release();
        w->dragobj = 0;
    }
    return phase==2 && effect!=DROPEFFECT_NONE;
}

extern "C" void w32gui_inject(void *p, int kind, float x, float y,
                              int button, int down, int key, int ctrl,
                              int shift, int alt, unsigned short const *text)
{
    W32Gui *w  = (W32Gui *)p;
    LPARAM  xy = MAKELPARAM((int)x, (int)y);
    if (kind == 11) {  // a tray menu pick, tray or not, window or not
        PostMessageW(w->msgwin, WM_COMMAND, TRAY_CMD + (int)x, 0);
        return;
    } else if (kind == 13) {  // a toast clicked or refused
        PostMessageW(w->msgwin, WM_APP_TOAST, (WPARAM)(int)x, (LPARAM)(int)y);
        return;
    } else if (!w->hwnd) {
        return;
    }
    switch (kind) {
    case 0:  // move
        PostMessageW(w->hwnd, WM_MOUSEMOVE, 0, xy);
        break;
    case 1: {  // button
        if (button >= 3) {  // back (X1) or forward (X2)
            WORD   xb = button==3 ? XBUTTON1 : XBUTTON2;
            WORD   mk = button==3 ? MK_XBUTTON1 : MK_XBUTTON2;
            PostMessageW(w->hwnd, down ? WM_XBUTTONDOWN : WM_XBUTTONUP,
                         MAKEWPARAM(down ? mk : 0, xb), xy);
            break;
        }
        UINT m = button==2 ? (down ? WM_MBUTTONDOWN : WM_MBUTTONUP)
               : button    ? (down ? WM_RBUTTONDOWN : WM_RBUTTONUP)
               :             (down ? WM_LBUTTONDOWN : WM_LBUTTONUP);
        WPARAM mk = button==2 ? MK_MBUTTON : button ? MK_RBUTTON : MK_LBUTTON;
        PostMessageW(w->hwnd, m, down ? mk : 0, xy);
    } break;
    case 2: {  // wheel
        POINT pt = {(LONG)x, 0};
        ClientToScreen(w->hwnd, &pt);
        PostMessageW(w->hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, (short)(y*WHEEL_DELTA)),
                     MAKELPARAM(pt.x, pt.y));
    } break;
    case 3: {  // key: the backend reads modifiers from the key state
        static WORD const vks[] = {
            VK_TAB, VK_CONTROL, VK_ESCAPE, VK_RETURN, 'C', VK_SHIFT, 'A',
            VK_END, VK_CONTROL, VK_OEM_PLUS, VK_OEM_MINUS, '0', 'F', 'G', 'T',
            'R', VK_UP, VK_DOWN, 'V', 'B', '2', VK_OEM_COMMA, 'S', VK_OEM_3,
            VK_BACK, VK_LEFT, 'D', 'K', 'O', 'W', VK_F3, VK_F10, 'Z',
            VK_RIGHT, VK_OEM_4, VK_OEM_6, 'L', VK_F1, VK_DELETE,
            VK_F5, VK_F6, VK_F9, VK_F11,
        };
        BYTE state[256];
        GetKeyboardState(state);
        state[VK_CONTROL] = state[VK_LCONTROL] = ctrl ? 0x80 : 0;
        state[VK_SHIFT]   = state[VK_LSHIFT]   = shift ? 0x80 : 0;
        state[VK_MENU]    = state[VK_LMENU]    = alt ? 0x80 : 0;
        if (vks[key]!=VK_CONTROL && vks[key]!=VK_SHIFT) {
            state[vks[key]] = down ? 0x80 : 0;
        }
        SetKeyboardState(state);
        WORD   vk   = vks[key]==VK_CONTROL ? VK_LCONTROL :
                      vks[key]==VK_SHIFT   ? VK_LSHIFT   : vks[key];
        UINT   scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        LPARAM l    = 1 | (LPARAM)scan<<16 | (down ? 0 : (LPARAM)3<<30);
        // With Alt held, a system key, as Windows sends it
        UINT   m    = alt ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP)
                          : (down ? WM_KEYDOWN : WM_KEYUP);
        PostMessageW(w->hwnd, m, vks[key], l | (alt ? (LPARAM)1<<29 : 0));
    } break;
    case 4:  // text
        for (int i = 0; text && text[i]; i++) {
            PostMessageW(w->hwnd, WM_CHAR, text[i], 1);
        }
        break;
    case 5: {  // resize the client area
        RECT r = {0, 0, (LONG)x, (LONG)y};
        AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, 0, 0);
        SetWindowPos(w->hwnd, 0, 0, 0, r.right-r.left, r.bottom-r.top,
                     SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    } break;
    case 6: {  // the system's modal size loop, steered by arrow keys
        PostMessageW(w->hwnd, WM_SYSCOMMAND, SC_SIZE, 0);
        static ModalSteer steer;
        steer.hwnd  = w->hwnd;
        steer.steps = (int)x;
        HANDLE t = CreateThread(0, 0, steermodal, &steer, 0, 0);
        if (t) CloseHandle(t);
    } break;
    case 7: {  // as if moved to a monitor of x DPI, keeping the window size
        RECT r;
        GetWindowRect(w->hwnd, &r);
        WPARAM dpi = (WPARAM)x;
        SendMessageW(w->hwnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&r);
    } break;
    case 8:  // close, as from the title bar
        PostMessageW(w->hwnd, WM_CLOSE, 0, 0);
        break;
    case 9:  // minimize, as from the title bar or the taskbar
        ShowWindow(w->hwnd, SW_SHOWMINNOACTIVE);
        break;
    case 10: {  // the system's theme changes, as Settings announces it
        // Sent from another thread, as the broadcast is: a pointer in a
        // system message cannot be posted
        w->drivetheme = x<0 ? 0 : x>0 ? 2 : 1;
        HANDLE t = CreateThread(0, 0, announcetheme, w->hwnd, 0, 0);
        if (t) CloseHandle(t);
    } break;
    case 12: {  // files dropped, as Explorer drops them, at x, y if down,
                // else outside the client area
        POINT   pt  = {(LONG)x, (LONG)y};
        HGLOBAL mem = text ? makehdrop((wchar_t const *)text, pt, down ? FALSE : TRUE) : 0;
        if (mem && !PostMessageW(w->hwnd, WM_DROPFILES, (WPARAM)mem, 0)) {
            GlobalFree(mem);
        }
    } break;
    }
}

extern "C" void w32gui_raise(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd) {
        return;
    }
    if (IsIconic(w->hwnd) || !IsWindowVisible(w->hwnd)) {
        ShowWindow(w->hwnd, w->hooks.drive ? SW_SHOWNOACTIVATE : SW_RESTORE);
    }
    if (!w->hooks.drive) {
        SetForegroundWindow(w->hwnd);
    }
}

extern "C" void w32gui_flash(void *p, int how)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd) {
        return;
    }
    FLASHWINFO f = {};
    f.cbSize  = sizeof(f);
    f.hwnd    = w->hwnd;
    f.dwFlags = how==0 ? FLASHW_STOP :
                how==1 ? FLASHW_ALL : FLASHW_ALL|FLASHW_TIMERNOFG;
    f.uCount  = how==1 ? 3 : 0;
    FlashWindowEx(&f);
}

// The foreground window is ours, and not minimized.
extern "C" unsigned w32gui_keycp(void *p, int vk, int scan, int shift, int altgr)
{
    W32Gui *w  = (W32Gui *)p;
    HKL     kl = GetKeyboardLayout(w && w->hwnd ? GetWindowThreadProcessId(w->hwnd, 0) : 0);
    vk   = vk   ? vk   : (int)MapVirtualKeyExW((UINT)scan, MAPVK_VSC_TO_VK, kl);
    scan = scan ? scan : (int)MapVirtualKeyExW((UINT)vk, MAPVK_VK_TO_VSC, kl);
    if (!vk || !scan) {
        return 0;
    }
    BYTE state[256] = {};
    if (shift) {
        state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
    }
    if (altgr) {
        state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
        state[VK_MENU]    = state[VK_RMENU]    = 0x80;
    }
    // Flag 4 leaves the keyboard's state, a pending dead key, untouched
    // (Windows 10 1607 and later)
    WCHAR    buf[8] = {};
    int      n      = ToUnicodeEx((UINT)vk, (UINT)scan, state, buf, 8, 4, kl);
    unsigned c      = buf[0];
    if (n==2 && c>=0xd800 && c<=0xdbff && buf[1]>=0xdc00 && buf[1]<=0xdfff) {
        c = 0x10000 + ((c - 0xd800)<<10) + (buf[1] - 0xdc00u);
    } else if (n == 2) {
        // A dead key left pending, as the chord's own translation leaves
        // a dead key's: it comes out first, the key's character last.
        c = buf[1];
    }
    if ((n!=1 && n!=-1 && n!=2) || (c>=0xd800 && c<=0xdfff)) {
        return 0;
    }
    return c>=0x20 && c!=0x7f ? c : 0;
}

extern "C" int w32gui_altgr(void)
{
    return GetKeyState(VK_RMENU)<0 && GetKeyState(VK_LCONTROL)<0;
}

// A pending dead key goes with a key it can't combine with, the decimal
// point, typed into the state until nothing is left pending; then any
// input method composition is cancelled.
extern "C" void w32gui_imereset(void *p)
{
    W32Gui *w = (W32Gui *)p;
    if (!w || !w->hwnd) {
        return;
    }
    HKL   kl    = GetKeyboardLayout(GetWindowThreadProcessId(w->hwnd, 0));
    UINT  scan  = MapVirtualKeyExW(VK_DECIMAL, MAPVK_VK_TO_VSC, kl);
    BYTE  state[256] = {};
    WCHAR buf[8];
    for (int i = 0; i<4 && ToUnicodeEx(VK_DECIMAL, scan, state, buf, 8, 0, kl)<0; i++) {}
    HIMC imc = ImmGetContext(w->hwnd);
    if (imc) {
        ImmNotifyIME(imc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmReleaseContext(w->hwnd, imc);
    }
}

extern "C" int w32gui_focused(void *p)
{
    W32Gui *w  = (W32Gui *)p;
    HWND    fg = GetForegroundWindow();
    DWORD   pid = 0;
    if (!w->hwnd || !fg || IsIconic(w->hwnd)) {
        return 0;
    }
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

extern "C" void w32gui_letfront(unsigned long pid)
{
    AllowSetForegroundWindow(pid);
}

extern "C" int w32gui_systheme(void *p)
{
    return systemdark((W32Gui *)p);
}

extern "C" int w32gui_theme(void *p, int dark)
{
    W32Gui *w = (W32Gui *)p;
    if (!w->hwnd) {
        return 0;
    } else if (w->framedark == dark) {
        return 1;
    }
    BOOL    v = dark;
    HRESULT r = DwmSetWindowAttribute(w->hwnd, 20, &v, sizeof(v));
    if (FAILED(r)) {
        r = DwmSetWindowAttribute(w->hwnd, 19, &v, sizeof(v));
    }
    if (FAILED(r)) {
        return 0;
    }
    if (w->framedark>=0 && IsWindowVisible(w->hwnd)) {
        BOOL active = GetActiveWindow() == w->hwnd;
        SendMessageW(w->hwnd, WM_NCACTIVATE, !active, 0);
        SendMessageW(w->hwnd, WM_NCACTIVATE, active, 0);
    }
    w->framedark = dark;
    return 1;
}

extern "C" void w32gui_close(void *p)
{
    W32Gui *w = (W32Gui *)p;
    w32gui_shed(w);
    w->toastid = 0;
    w32gui_trayclose(w);
    SetWindowLongPtrW(w->msgwin, GWLP_USERDATA, 0);
    DestroyWindow(w->msgwin);
    UnregisterClassW(L"prospero", GetModuleHandleW(0));
    UnregisterClassW(L"prospero-msg", GetModuleHandleW(0));
    if (w->ole) {
        OleUninitialize();
        w->ole = 0;
    }
}

// The save dialog runs on a thread of its own, so that the window's
// loop never waits on it: GetSaveFileNameW (GetOpenFileNameW for the
// open dialog, and IFileOpenDialog for a directory, which work the same
// way) is modal to the thread that calls it, and an owner on another
// thread would tie the two threads' input together. Its owner is a
// hidden window of that thread over the
// main window, which places it there. To be in front, a CBT hook on
// that thread names the dialog as it activates to the GUI thread
// (WM_APP_FRONT), which has the foreground to give it while the user
// works in the window.
struct W32Save {
    wchar_t title[256];
    wchar_t path[32768];
    void  (*done)(void *, unsigned short const *);
    char    ctx[32];
    HWND    main;    // the window, for its place at the call
    HWND    msgwin;  // the GUI thread's hidden window
    int     open;    // an open dialog, not a save dialog
    int     images;  // and for a file to attach, any or an image
    int     dir;     // or for a directory, starting in path
};

static thread_local HWND savemsgwin;  // the dialog's thread's W32Save's
static thread_local int  savefront;   // the dialog was named

static LRESULT CALLBACK savecbt(int code, WPARAM wp, LPARAM lp)
{
    if (code==HCBT_ACTIVATE && !savefront) {
        wchar_t cls[16];
        if (GetClassNameW((HWND)wp, cls, 16) && !lstrcmpW(cls, L"#32770")) {
            savefront = 1;
            PostMessageW(savemsgwin, WM_APP_FRONT, wp, 0);
        }
    }
    return CallNextHookEx(0, code, wp, lp);
}

// The folder dialog, which GetOpenFileNameW cannot be: the shell's
// IFileOpenDialog picking folders (Vista and later), starting in the
// directory in s->path, where it puts the answer. Returns 0 if
// cancelled, or if no dialog could be shown.
static int pickdir(W32Save *s, HWND owner)
{
    IFileOpenDialog *d = 0;
    if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), 0, CLSCTX_INPROC_SERVER,
                                __uuidof(IFileOpenDialog), (void **)&d))) {
        return 0;
    }
    FILEOPENDIALOGOPTIONS o = 0;
    d->GetOptions(&o);
    d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                  FOS_NOCHANGEDIR);
    d->SetTitle(s->title);
    for (wchar_t *c = s->path; *c; c++) {
        *c = *c=='/' ? '\\' : *c;  // the shell parses only backslashes
    }
    IShellItem *at = 0;
    if (s->path[0] && SUCCEEDED(SHCreateItemFromParsingName(s->path, 0, __uuidof(IShellItem),
                                                            (void **)&at))) {
        d->SetFolder(at);
        at->Release();
    }
    int         ok = 0;
    IShellItem *r  = 0;
    if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&r))) {
        wchar_t *path = 0;
        if (SUCCEEDED(r->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            lstrcpynW(s->path, path, sizeof(s->path)/sizeof(s->path[0]));
            CoTaskMemFree(path);
            ok = 1;
        }
        r->Release();
    }
    d->Release();
    return ok;
}

static DWORD WINAPI savethread(void *arg)
{
    W32Save *s  = (W32Save *)arg;
    HRESULT  co = CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    RECT     r  = {};
    HWND     ow = 0;
    if (s->main && GetWindowRect(s->main, &r)) {
        ow = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                             r.left, r.top, r.right-r.left, r.bottom-r.top,
                             0, 0, GetModuleHandleW(0), 0);
    }
    savemsgwin = s->msgwin;
    savefront  = 0;
    HHOOK hook = s->msgwin ? SetWindowsHookExW(WH_CBT, savecbt, 0, GetCurrentThreadId()) : 0;
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = ow;
    ofn.lpstrFilter = L"All files\0*.*\0";
    ofn.lpstrFile   = s->path;
    ofn.nMaxFile    = sizeof(s->path)/sizeof(s->path[0]);
    ofn.lpstrTitle  = s->title;
    ofn.Flags       = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST |
                      OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (s->open) {
        ofn.lpstrFilter = s->images
                        ? L"All files\0*.*\0Images (*.png, *.jpg, *.gif, *.webp, *.bmp)\0"
                          L"*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp\0"
                        : L"Session logs (*.jsonl)\0*.jsonl\0All files\0*.*\0";
        ofn.Flags       = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                          OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    }
    if (s->dir ? !pickdir(s, ow) :
                 !(s->open ? GetOpenFileNameW(&ofn) : GetSaveFileNameW(&ofn))) {
        s->path[0] = 0;
    }
    if (hook) {
        UnhookWindowsHookEx(hook);
    }
    if (ow) {
        DestroyWindow(ow);
    }
    s->done(s->ctx, (unsigned short const *)s->path);
    if (SUCCEEDED(co)) {
        CoUninitialize();
    }
    HeapFree(GetProcessHeap(), 0, s);
    return 0;
}

static int w32dialog(void *p, unsigned short const *title,
                     unsigned short const *name,
                     void (*done)(void *, unsigned short const *),
                     void const *ctx, int ctxlen, int open, int images, int dir = 0)
{
    W32Gui  *w = (W32Gui *)p;
    W32Save *s = (W32Save *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(W32Save));
    if (!s || ctxlen>(int)sizeof(s->ctx)) {
        if (s) HeapFree(GetProcessHeap(), 0, s);
        return 0;
    }
    s->main   = w ? w->hwnd : 0;
    s->msgwin = w ? w->msgwin : 0;
    lstrcpynW(s->title, (wchar_t const *)title, sizeof(s->title)/sizeof(s->title[0]));
    lstrcpynW(s->path, (wchar_t const *)name, sizeof(s->path)/sizeof(s->path[0]));
    memcpy(s->ctx, ctx, (size_t)ctxlen);
    s->done   = done;
    s->open   = open;
    s->images = images;
    s->dir    = dir;
    HANDLE t = CreateThread(0, 0, savethread, s, 0, 0);
    if (!t) {
        HeapFree(GetProcessHeap(), 0, s);
        return 0;
    }
    CloseHandle(t);
    return 1;
}

extern "C" int w32gui_save(void *p, unsigned short const *title,
                           unsigned short const *name,
                           void (*done)(void *, unsigned short const *),
                           void const *ctx, int ctxlen)
{
    return w32dialog(p, title, name, done, ctx, ctxlen, 0, 0);
}

extern "C" int w32gui_openfile(void *p, unsigned short const *title, int images,
                               void (*done)(void *, unsigned short const *),
                               void const *ctx, int ctxlen)
{
    return w32dialog(p, title, (unsigned short const *)L"", done, ctx, ctxlen, 1, images);
}

extern "C" int w32gui_opendir(void *p, unsigned short const *title,
                              unsigned short const *at,
                              void (*done)(void *, unsigned short const *),
                              void const *ctx, int ctxlen)
{
    return w32dialog(p, title, at, done, ctx, ctxlen, 1, 0, 1);
}

struct W32WslWatch {
    void (*changed)(void *);
    void  *ctx;
};

// WSL lists its distros under Lxss, which exists once WSL has had one:
// until then the key above it, for Lxss's coming. The watch is armed
// again before each call, so that a change after the listing it begins
// is seen. Gives up only where the registry cannot be watched, or not
// thrice in a row.
static DWORD WINAPI wslwatchthread(void *arg)
{
    W32WslWatch   *w    = (W32WslWatch *)arg;
    wchar_t const *up   = L"Software\\Microsoft\\Windows\\CurrentVersion";
    wchar_t const *key  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Lxss";
    HANDLE         ev   = CreateEventW(0, FALSE, FALSE, 0);
    HKEY           k    = 0;
    BOOL           lxss = 0;
    for (int fired = 0, fails = 0; ev && fails<3;) {
        if (!k) {
            lxss = !RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_NOTIFY, &k);
            if (!lxss && RegOpenKeyExW(HKEY_CURRENT_USER, up, 0, KEY_NOTIFY, &k)) {
                break;
            }
        }
        DWORD filter = REG_NOTIFY_CHANGE_NAME | (lxss ? REG_NOTIFY_CHANGE_LAST_SET : 0);
        if (RegNotifyChangeKeyValue(k, lxss, filter, ev, TRUE)) {
            RegCloseKey(k);  // Lxss deleted, say: open it, or the key above
            k = 0;
            fails++;
            continue;
        }
        fails = 0;
        if (fired) {
            w->changed(w->ctx);
        }
        WaitForSingleObject(ev, INFINITE);
        Sleep(1000);
        fired = 1;
        if (!lxss) {
            RegCloseKey(k);  // perhaps Lxss now: look again
            k = 0;
        }
    }
    if (k) RegCloseKey(k);
    if (ev) CloseHandle(ev);
    HeapFree(GetProcessHeap(), 0, w);
    return 0;
}

extern "C" int w32gui_wslwatch(void (*changed)(void *), void *ctx)
{
    W32WslWatch *w = (W32WslWatch *)HeapAlloc(GetProcessHeap(), 0, sizeof(W32WslWatch));
    if (!w) {
        return 0;
    }
    w->changed = changed;
    w->ctx     = ctx;
    HANDLE t = CreateThread(0, 0, wslwatchthread, w, 0, 0);
    if (!t) {
        HeapFree(GetProcessHeap(), 0, w);
        return 0;
    }
    CloseHandle(t);
    return 1;
}

extern "C" long long w32gui_clip(void *p, int format, void *buf, long long cap)
{
    W32Gui *w  = (W32Gui *)p;
    UINT    cf = format==W32CLIP_PNG   ? RegisterClipboardFormatW(L"PNG") :
                 format==W32CLIP_DIBV5 ? CF_DIBV5 :
                 format==W32CLIP_DIB   ? CF_DIB : CF_HDROP;
    if (!cf || !IsClipboardFormatAvailable(cf) || !OpenClipboard(w ? w->hwnd : 0)) {
        return -1;
    }
    long long n = -1;
    HANDLE    h = GetClipboardData(cf);
    if (h && cf==CF_HDROP) {
        UINT len = DragQueryFileW((HDROP)h, 0, 0, 0);
        if (len) {
            n = (long long)(len + 1) * (long long)sizeof(wchar_t);
            if (buf && cap>=n) {
                DragQueryFileW((HDROP)h, 0, (wchar_t *)buf, len + 1);
            }
        }
    } else if (h) {
        void  *d  = GlobalLock(h);
        SIZE_T sz = GlobalSize(h);
        if (d) {
            n = (long long)sz;
            if (buf && cap>=n) {
                memcpy(buf, d, sz);
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return n;
}

// Bytes in a movable global block, as the clipboard takes them, or null.
static HGLOBAL w32global(void const *data, long long len)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)len);
    void   *d = h ? GlobalLock(h) : 0;
    if (!d) {
        if (h) GlobalFree(h);
        return 0;
    }
    memcpy(d, data, (size_t)len);
    GlobalUnlock(h);
    return h;
}

extern "C" int w32gui_clipput(void *p, void const *png, long long len,
                              void const *dib, long long diblen)
{
    W32Gui *w  = (W32Gui *)p;
    UINT    cf = RegisterClipboardFormatW(L"PNG");
    HGLOBAL h  = cf ? w32global(png, len) : 0;
    HGLOBAL hd = dib ? w32global(dib, diblen) : 0;
    if (!h || !OpenClipboard(w ? w->hwnd : 0)) {
        if (h)  GlobalFree(h);
        if (hd) GlobalFree(hd);
        return 0;
    }
    EmptyClipboard();
    int ok = SetClipboardData(cf, h) != 0;
    if (!ok) {
        GlobalFree(h);
    }
    // The bitmap is a courtesy: the PNG alone is still a copy
    if (hd && (!ok || !SetClipboardData(CF_DIBV5, hd))) {
        GlobalFree(hd);
    }
    CloseClipboard();
    return ok;
}

extern "C" int w32gui_reveal(unsigned short const *dir)
{
    HINSTANCE r = ShellExecuteW(0, L"open", (wchar_t const *)dir, 0, 0, SW_SHOWNORMAL);
    return (INT_PTR)r > 32;
}

// The shell opens its folder, or finds a window that has it open, with
// the file selected. It wants COM on the calling thread.
extern "C" int w32gui_select(unsigned short const *file)
{
    HRESULT          co = CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE id = ILCreateFromPathW((wchar_t const *)file);
    HRESULT          r  = id ? SHOpenFolderAndSelectItems(id, 0, 0, 0) : E_FAIL;
    if (id) {
        ILFree(id);
    }
    if (SUCCEEDED(co)) {
        CoUninitialize();
    }
    return SUCCEEDED(r);
}

// Spell checking: a checker per language from the system's factory,
// which is absent before Windows 8, and so nothing is checked there.
enum { SPELL_LANGS = 8 };
static ISpellCheckerFactory *spellfactory;
static ISpellChecker        *spellers[SPELL_LANGS];
static wchar_t               spellnames[SPELL_LANGS][LOCALE_NAME_MAX_LENGTH];
static int                   nspellers;

static int spellhas(wchar_t const *tag)
{
    for (int i = 0; i < nspellers; i++) {
        if (!lstrcmpiW(spellnames[i], tag)) {
            return 1;
        }
    }
    return 0;
}

static void spelladd1(wchar_t const *tag)
{
    BOOL ok = FALSE;
    if (nspellers>=SPELL_LANGS || spellhas(tag) ||
            FAILED(spellfactory->IsSupported(tag, &ok)) || !ok) {
        return;
    }
    ISpellChecker *c = 0;
    if (SUCCEEDED(spellfactory->CreateSpellChecker(tag, &c)) && c) {
        lstrcpynW(spellnames[nspellers], tag, LOCALE_NAME_MAX_LENGTH);
        spellers[nspellers++] = c;
    }
}

// Whether a and b, n units of tag, name the same language.
static int spellsame(wchar_t const *a, wchar_t const *b, int n)
{
    int m = 0;
    for (; b[m] && b[m]!='-'; m++) {}
    int same = m == n;
    for (int i = 0; same && i<n; i++) {
        same = (a[i]|0x20) == (b[i]|0x20);
    }
    return same;
}

// A language as tagged, else the first supported one of its language
// (fr-FR for fr-BE, where only fr-FR has a dictionary), unless one of
// that language is open already.
static void spelladd(wchar_t const *tag)
{
    int before = nspellers;
    spelladd1(tag);
    int n = 0;
    for (; tag[n] && tag[n]!='-'; n++) {}
    for (int i = 0; i < nspellers; i++) {
        if (spellsame(tag, spellnames[i], n)) {
            return;
        }
    }
    if (nspellers>before || !n) {
        return;
    }
    IEnumString *e = 0;
    if (FAILED(spellfactory->get_SupportedLanguages(&e)) || !e) {
        return;
    }
    LPOLESTR l = 0;
    while (e->Next(1, &l, 0) == S_OK) {
        if (spellsame(tag, l, n)) {
            spelladd1(l);
        }
        CoTaskMemFree(l);
        if (nspellers > before) {
            break;
        }
    }
    e->Release();
}

extern "C" void w32gui_spellclose(void)
{
    for (int i = 0; i < nspellers; i++) {
        spellers[i]->Release();
    }
    nspellers = 0;
}

extern "C" int w32gui_spellopen(unsigned short const *langs, unsigned short *out, int cap)
{
    w32gui_spellclose();
    for (int tries = 0; !spellfactory && tries<2; tries++) {
        HRESULT r = CoCreateInstance(__uuidof(SpellCheckerFactory), 0, CLSCTX_INPROC_SERVER,
                                     __uuidof(ISpellCheckerFactory), (void **)&spellfactory);
        if (r == CO_E_NOTINITIALIZED) {
            CoInitializeEx(0, COINIT_APARTMENTTHREADED);  // --spell-probe, before the window
        } else if (FAILED(r)) {
            spellfactory = 0;
            return 0;
        }
    }
    if (!spellfactory) {
        return 0;
    }
    wchar_t tag[LOCALE_NAME_MAX_LENGTH];
    if (langs[0]) {
        for (unsigned short const *p = langs; *p;) {
            int n = 0;
            for (; *p && *p!=';'; p++) {
                if (n < LOCALE_NAME_MAX_LENGTH-1) tag[n++] = (wchar_t)*p;
            }
            tag[n] = 0;
            spelladd(tag);
            p += *p == ';';
        }
    } else {
        // The user's languages: the keyboard layouts', the real sign of
        // what one writes in, then the display languages and the locale
        HKL hkls[16];
        int nhkl = GetKeyboardLayoutList(16, hkls);
        for (int i = 0; i < nhkl; i++) {
            LCID id = MAKELCID(LOWORD((UINT_PTR)hkls[i]), SORT_DEFAULT);
            if (LCIDToLocaleName(id, tag, LOCALE_NAME_MAX_LENGTH, 0)) {
                spelladd(tag);
            }
        }
        wchar_t ui[256];
        ULONG   nui = 0, len = 256;
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &nui, ui, &len)) {
            for (wchar_t *p = ui; *p; p += lstrlenW(p) + 1) {
                spelladd(p);
            }
        }
        if (GetUserDefaultLocaleName(tag, LOCALE_NAME_MAX_LENGTH)) {
            spelladd(tag);
        }
    }
    int k = 0;
    for (int i = 0; i < nspellers; i++) {
        for (wchar_t *c = i ? (wchar_t *)L";" : (wchar_t *)L""; *c && k<cap-1; c++) {
            out[k++] = *c;
        }
        for (wchar_t *c = spellnames[i]; *c && k<cap-1; c++) {
            out[k++] = *c;
        }
    }
    out[k] = 0;
    return nspellers;
}

extern "C" int w32gui_spellok(unsigned short const *word)
{
    for (int i = 0; i < nspellers; i++) {
        IEnumSpellingError *e = 0;
        if (FAILED(spellers[i]->Check((wchar_t const *)word, &e)) || !e) {
            continue;
        }
        ISpellingError *err = 0;
        HRESULT         r   = e->Next(&err);
        if (err) {
            err->Release();
        }
        e->Release();
        if (r == S_FALSE) {
            return 1;  // no errors
        }
    }
    return !nspellers;
}

extern "C" int w32gui_spellguess(unsigned short const *word, int max,
                                 unsigned short *out, int cap)
{
    int n = 0, k = 0;
    for (int i = 0; i<nspellers && n<max; i++) {
        IEnumString *e = 0;
        if (FAILED(spellers[i]->Suggest((wchar_t const *)word, &e)) || !e) {
            continue;
        }
        LPOLESTR s = 0;
        while (n<max && e->Next(1, &s, 0)==S_OK) {
            int len = lstrlenW(s);
            if (k+len+1 < cap) {
                for (int j = 0; j < len; j++) {
                    out[k++] = s[j];
                }
                out[k++] = '\n';
                n++;
            }
            CoTaskMemFree(s);
        }
        e->Release();
    }
    out[k] = 0;
    return n;
}

extern "C" void w32gui_spelllearn(unsigned short const *word)
{
    if (nspellers) {
        spellers[0]->Add((wchar_t const *)word);
    }
}

// CRT startup lands here (-municode), and the core takes over.
extern "C" void prospero_main();

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    prospero_main();
    return 0;
}


#else  // the core's side, included by main_win32.cpp


static_assert((i32)W32IN_MOVE==(i32)INPUT_MOVE && (i32)W32IN_OTHER==(i32)INPUT_OTHER);
static_assert(GEV_MOVE==0 && GEV_RESIZE==5 && GEV_MODALSIZE==6 && GEV_DPI==7 &&
              GEV_CLOSE==8 && GEV_MINIMIZE==9 && GEV_SYSTHEME==10 && GEV_TRAY==11 &&
              GEV_DROP==12 && GEV_TOAST==13);
static_assert(TRAY_OPEN==0 && TRAY_STOPALL==1 && TRAY_QUIT==2);
static_assert((i32)W32DRAG_OVER==DRAG_OVER && (i32)W32DRAG_LEAVE==DRAG_LEAVE);
static_assert((i32)W32DRAG_SCAN == DROPLOAD_SCAN);
static_assert(FLASH_CANCEL==0 && FLASH_BRIEFLY==1 && FLASH_UNTILFOCUSED==2);

W32(i32, GetCurrentThreadId());

#include "a11y_win32.cpp"

static void hookinput(void *g, int kind) { gui_input((Gui *)g, kind); }
// A wake, a tray pick, a toast's answer or a drop inside a frame (a COM
// call's reentry) is held for after it (guilater).
static void hookwake(void *p)
{
    Gui *g = (Gui *)p;
    if (g->sched.inframe) {
        g->wakelater = 1;
        scheddirty(&g->sched);
        return;
    }
    gui_wake(g);
}
static void hookforce(void *g)           { gui_force((Gui *)g); }
static void hookframe(void *g)           { gui_frame((Gui *)g); }
static void hookscale(void *g, float s)  { gui_scale((Gui *)g, s); }
static void hookminimized(void *g, int m){ gui_minimized((Gui *)g, m); }
static void hookmodal(void *g, int m)    { gui_modal((Gui *)g, m); }
static void hookclose(void *g)           { gui_close((Gui *)g, ((Gui *)g)->frame); }
static void hooksystheme(void *g, int d) { gui_systheme((Gui *)g, d); }
static void hooktray(void *p, int item)
{
    Gui *g = (Gui *)p;
    if (g->sched.inframe) {
        GuiLater l = {};
        l.kind = LATER_TRAY;
        l.item = item;
        guihold(g, l);
        return;
    }
    gui_tray(g, g->frame, item);
}

static void hooktoasted(void *p, int id, int refused)
{
    Gui *g = (Gui *)p;
    if (g->sched.inframe) {
        GuiLater l = {};
        l.kind = refused ? LATER_TOASTFAIL : LATER_TOAST;
        l.item = id;
        guihold(g, l);
    } else if (refused) {
        gui_toastfail(g, id, "refused");
    } else {
        gui_toasted(g, id);
    }
}

static WinGeom fromgeom(int const *geom)
{
    WinGeom r = {};
    r.box = {geom[GEOM_X], geom[GEOM_Y], geom[GEOM_W], geom[GEOM_H]};
    r.max = geom[GEOM_MAX];
    r.ok  = geom[GEOM_OK];
    return r;
}

static void hookplaced(void *g, int const *geom)
{
    gui_placed((Gui *)g, fromgeom(geom));
}

// Client pixels are ImGui's units here, as the backend's MousePos is.
static void hookdrop(void *p, unsigned short const *path, int x, int y, int at)
{
    Gui *g = (Gui *)p;
    iz   n = 0;
    for (; path[n]; n++) {}
    if (g->sched.inframe) {
        GuiLater l = {};
        l.kind = LATER_DROP;
        l.path = fromwide(&g->perm, (c16 *)path, n);
        l.x    = (f32)x;
        l.y    = (f32)y;
        l.at   = at;
        guihold(g, l);
        return;
    }
    Str  s = fromwide(&g->frame, (c16 *)path, n);  // until the next frame
    gui_drop(g, s, 0, (f32)x, (f32)y, at);
}

// Client pixels are ImGui's units, as for hookdrop. What the drag
// holds is dropload's to say, from what the edge read. A path left
// unstatted could be a folder, which a drop would take for New
// session, so such a drag is not known: the place only, never refused.
static int hookdragover(void *g, int how, int x, int y, int at, W32DragLoad const *load)
{
    DropLoad l = {DRAGLOAD_UNKNOWN, 0, 0};
    if (load && !load->unprobed) {
        l = dropload(load->items, load->scanned, load->files, load->dirs, load->text);
    }
    return gui_dragover((Gui *)g, how, (f32)x, (f32)y, at, l.kind, l.n, l.dirs);
}

// Whether a dragged path may be statted, by the drive classifier
// (w32drive). Only the path's start counts, its drive or UNC host, so
// a stack buffer takes it, as the hook may come inside a frame, whose
// scratch is in use.
static int hookdragprobe(void *, unsigned short const *path)
{
    u8 buf[3*512];
    iz len = 0;
    for (iz i = 0; i<512 && path[i]; i++) {
        len += utf8encode(buf+len, path[i]);
    }
    return w32drive({buf, len}) == DRIVEAT_LOCAL;
}

static i32 os_guidisplays(Os *, WinBox *out, i32 max)
{
    int xywh[4*16];
    int n = w32gui_displays(xywh, max<16 ? max : 16);
    for (int i = 0; i < n; i++) {
        out[i] = {xywh[4*i], xywh[4*i+1], xywh[4*i+2], xywh[4*i+3]};
    }
    return n;
}

// A geometry fitted to the displays as they are now (place.cpp), as
// GEOM_* for the edge.
static void fitgeom(Os *os, WinGeom g, int *geom)
{
    WinBox disp[16];
    i32    n = os_guidisplays(os, disp, countof(disp));
    WinBox b = g.ok ? placewindow(g.box, disp, n) : g.box;
    geom[GEOM_X]   = b.x;
    geom[GEOM_Y]   = b.y;
    geom[GEOM_W]   = b.w;
    geom[GEOM_H]   = b.h;
    geom[GEOM_MAX] = g.max;
    geom[GEOM_OK]  = g.ok;
}

static WinGeom os_guiwhere(Os *os)
{
    int geom[GEOM_COUNT] = {};
    return os->gui && w32gui_where(os->gui, geom) ? fromgeom(geom) : WinGeom{};
}

static void os_guiplace(Os *os, WinGeom g)
{
    int geom[GEOM_COUNT];
    fitgeom(os, g, geom);
    if (os->gui) {
        w32gui_place(os->gui, geom);
    }
}

static void hooktick(void *p)
{
    Gui *g = (Gui *)p;
    g->sched.now = os_ticks(g->os);
    if (scheddue(&g->sched)) {
        gui_frame(g);
    }
}

static void os_wake(Os *os)
{
    if (os->gui) {
        w32gui_wake(os->gui);
    }
}

// Opening the window draws frames at once (WM_SIZE), which start over
// the frame arena that callers pass as scratch: nothing from it may be
// held across w32gui_open, w32gui_reopen or w32gui_show. So the title
// is widened onto the stack.
// arenalint: frame ok, as scratch is copied only after the window's frames
static b32 os_guiopen(Os *os, Gui *g, Arena scratch, Str title)
{
    alignas(16) byte mem[1<<10];
    Arena t = {mem, mem+countof(mem)};
    unsigned short *wtitle = (unsigned short *)towide(&t, title).data;
    // Where it was last, if anywhere, else its first size: the work
    // area's pixels hold it at the primary display's scale, or not
    WinGeom at = g->geom;
    if (!at.ok) {
        WinBox d = g->firstdisp;
        if (!d.w) {
            os_guidisplays(os, &d, 1);
        }
        at = firstgeom(d, w32gui_scale0());
    }
    int geom[GEOM_COUNT];
    fitgeom(os, at, geom);
    if (os->gui) {
        // Again, after os_guished
        if (!w32gui_reopen(os->gui, wtitle, geom)) {
            return 0;
        }
        gui_systheme(g, w32gui_systheme(os->gui));
        w32gui_show(os->gui);
        return 1;
    }
    W32Hooks h = {};
    w32axhooks(&h.ax);
    w32axinit(g);
    h.gui       = g;
    h.input     = hookinput;
    h.wake      = hookwake;
    h.force     = hookforce;
    h.tick      = hooktick;
    h.frame     = hookframe;
    h.scale     = hookscale;
    h.minimized = hookminimized;
    h.modal     = hookmodal;
    h.close     = hookclose;
    h.systheme  = hooksystheme;
    h.tray      = hooktray;
    h.toasted   = hooktoasted;
    h.placed    = hookplaced;
    h.drop      = hookdrop;
    h.dragover  = hookdragover;
    h.dragprobe = hookdragprobe;
    h.drive     = g->drive;
    os->gui = w32gui_open(&h, wtitle, geom);
    if (!os->gui) {
        return 0;
    }
    gui_systheme(g, w32gui_systheme(os->gui));  // the title bar before it shows
    w32gui_show(os->gui);
    if (g->drive) {
        Arena a = scratch;  // the window's frames are done
        Buf   b(&a, 64);
        print(&b, "drive: GUI thread ");
        print(&b, (i64)GetCurrentThreadId());
        guilog(g, finish(&b));
    }
    return 1;
}

static b32 os_guiwait(Os *os, i64 us)
{
    return w32gui_wait(os->gui, us);
}

static void os_guinewframe(Os *os)
{
    w32gui_newframe(os->gui);
}

static void os_guipresent(Os *os, b32 present, u32 clear)
{
    w32gui_present(os->gui, present, clear);
}

static i64 os_guirefresh(Os *os)
{
    return w32gui_refresh(os->gui);
}

static void os_guikeyrepeat(Os *os, f32 *delay, f32 *interval)
{
    w32gui_keyrepeat(os->gui, delay, interval);
}

static void os_guiinject(Os *os, GuiEvent *e)
{
    Arena a = {};
    u8    buf[4096];
    a.beg = (byte *)buf;
    a.end = (byte *)buf + countof(buf);
    unsigned short *text = 0;
    if (e->kind==GEV_FLAGPASTE || e->kind==GEV_CLIPRACE || e->kind==GEV_CLIPOWN ||
        e->kind==GEV_EDITING || e->kind==GEV_NSTEXT) {
        e->x = -1;  // macOS only; Windows' input methods draw their own
        return;
    } else if (e->kind==GEV_DROP || e->kind==GEV_DRAG) {
        // Its paths each end in a NUL: the edge's end in '\n' instead
        Str16 paths = towide(&a, e->text);
        for (iz i = 0; i < paths.len; i++) {
            paths.data[i] = paths.data[i] ? paths.data[i] : '\n';
        }
        text = (unsigned short *)paths.data;
        if (e->kind == GEV_DRAG) {
            // Through the drop target, not as a message (no GEV number
            // crosses the edge for it)
            e->x = (f32)w32gui_drag(os->gui, e->button, (int)e->x, (int)e->y, e->down,
                                    e->key, text);
            return;
        }
    } else if (e->text.len) {
        text = (unsigned short *)towide(&a, e->text).data;
    }
    w32gui_inject(os->gui, e->kind, e->x, e->y, e->button, e->down, e->key,
                  e->ctrl, e->shift, e->alt, text);
}

static void os_guiraise(Os *os)
{
    w32gui_raise(os->gui);
}

static void os_guitoken(Os *, Str) {}

static void os_guiflash(Os *os, i32 how)
{
    if (os->gui) {
        w32gui_flash(os->gui, how);
    }
}

static b32 os_guifocused(Os *os)
{
    return os->gui && w32gui_focused(os->gui);
}

// A text key's character under the layout. ImGui's backend names letter
// and digit keys, Space, Comma and Period by their virtual keys, which
// follow the layout, and the others by position (scan code), so these do
// too: on AZERTY, VK_OEM_COMMA is the , key at scan 0x32.
static u32 os_guikeycp(Os *os, i32 key, b32 shift)
{
    i32 vk   = 0;
    i32 scan = 0;
    if (key>=ImGuiKey_A && key<=ImGuiKey_Z) {
        vk = 'A' + (key - ImGuiKey_A);
    } else if (key>=ImGuiKey_0 && key<=ImGuiKey_9) {
        vk = '0' + (key - ImGuiKey_0);
    } else {
        switch (key) {
        case ImGuiKey_Minus:        scan = 0x0c; break;
        case ImGuiKey_Equal:        scan = 0x0d; break;
        case ImGuiKey_LeftBracket:  scan = 0x1a; break;
        case ImGuiKey_RightBracket: scan = 0x1b; break;
        case ImGuiKey_Semicolon:    scan = 0x27; break;
        case ImGuiKey_Apostrophe:   scan = 0x28; break;
        case ImGuiKey_GraveAccent:  scan = 0x29; break;
        case ImGuiKey_Backslash:    scan = 0x2b; break;
        case ImGuiKey_Comma:        vk   = 0xbc; break;  // VK_OEM_COMMA
        case ImGuiKey_Period:       vk   = 0xbe; break;  // VK_OEM_PERIOD
        case ImGuiKey_Slash:        scan = 0x35; break;
        case ImGuiKey_Space:        vk   = 0x20; break;  // VK_SPACE
        case ImGuiKey_Oem102:       scan = 0x56; break;
        default:                    return 0;
        }
    }
    return os->gui ? w32gui_keycp(os->gui, vk, scan, shift, w32gui_altgr()) : 0;
}

static void os_guiimereset(Os *os)
{
    if (os->gui) {
        w32gui_imereset(os->gui);
    }
}

// AltGr is Right Alt with a Ctrl that Windows adds, so ImGui sees Ctrl+Alt
static b32 os_guialtgr(Os *)
{
    return w32gui_altgr();
}

static Str os_guitoastprep(Os *, Arena *)
{
    return {};
}

static b32 os_guitoast(Os *os, Arena scratch, i32 id, Str title, Str body)
{
    if (!os->gui) {
        return 0;
    }
    unsigned short *t = (unsigned short *)towide(&scratch, title).data;
    unsigned short *b = (unsigned short *)towide(&scratch, body).data;
    return w32gui_toast(os->gui, id, t, b);
}

static void os_guiuntoast(Os *os, i32 id)
{
    if (os->gui) {
        w32gui_untoast(os->gui, id);
    }
}

static void os_guiletfront(Os *, i64 pid)
{
    w32gui_letfront((unsigned long)pid);
}

static b32 os_guitheme(Os *os, b32 dark)
{
    return os->gui ? w32gui_theme(os->gui, dark) : 0;
}

static void os_guiclose(Os *os)
{
    w32gui_close(os->gui);
    os->gui = 0;
}

static void os_guished(Os *os)
{
    w32gui_shed(os->gui);
}

static b32 os_trayopen(Os *os, Str tip)
{
    u8    buf[512];
    Arena a = {};
    a.beg = (byte *)buf;
    a.end = (byte *)buf + countof(buf);
    return w32gui_trayopen(os->gui, (unsigned short *)towide(&a, tip).data);
}

static void os_trayclose(Os *os)
{
    w32gui_trayclose(os->gui);
}

struct W32SaveCtx {
    Mailbox *mb;
    u32      type;
    u64      id;
};

// On the dialog's thread: the path, in UTF-8, to the mailbox.
static void savedone(void *ctx, unsigned short const *path)
{
    W32SaveCtx *c = (W32SaveCtx *)ctx;
    static_assert(sizeof(W32SaveCtx) <= 32);
    byte  mem[1<<17];
    Arena a = {mem, mem+countof(mem)};
    iz    n = 0;
    for (; path[n]; n++) {}
    Str   p = fromwide(&a, (c16 *)path, n);
    mailpost(c->mb, c->type, c->id, p, 1);
}

static b32 os_guisave(Os *os, Arena scratch, Str title, Str name, Mailbox *mb,
                      u32 type, u64 id)
{
    W32SaveCtx c = {mb, type, id};
    return w32gui_save(os->gui, (unsigned short *)towide(&scratch, title).data,
                       (unsigned short *)towide(&scratch, name).data,
                       savedone, &c, (int)sizeof(c));
}

static b32 os_guiopenfile(Os *os, Arena scratch, Str title, i32 kind, Mailbox *mb,
                          u32 type, u64 id)
{
    W32SaveCtx c = {mb, type, id};
    return w32gui_openfile(os->gui, (unsigned short *)towide(&scratch, title).data,
                           kind==OPEN_ATTACH, savedone, &c, (int)sizeof(c));
}

static b32 os_guiopendir(Os *os, Arena scratch, Str title, Str at, Mailbox *mb,
                         u32 type, u64 id)
{
    W32SaveCtx c = {mb, type, id};
    return w32gui_opendir(os->gui, (unsigned short *)towide(&scratch, title).data,
                          (unsigned short *)towide(&scratch, at).data,
                          savedone, &c, (int)sizeof(c));
}

struct W32WslCtx {
    Mailbox *mb;
    u32      type;
};

static void wslchanged(void *ctx)
{
    W32WslCtx *c = (W32WslCtx *)ctx;
    mailpost(c->mb, c->type, 0, {}, 1);
}

static b32 os_guiwslwatch(Os *os, Arena *perm, Mailbox *mb, u32 type)
{
    (void)os;
    W32WslCtx *c = alloc<W32WslCtx>(perm);
    c->mb   = mb;
    c->type = type;
    return w32gui_wslwatch(wslchanged, c);
}

// The system's fonts: a file mapped whole, and the display language
W32(uz,     CreateFileMappingW(uz, uz, i32, i32, i32, c16 *));
W32(void *, MapViewOfFile(uz, i32, i32, i32, iz));
W32(b32,    UnmapViewOfFile(void *));
W32(c16,    GetUserDefaultUILanguage());  // a LANGID

static Str os_guimap(Os *, Arena scratch, Str path)
{
    if (hasnul(path)) {
        return {};
    }
    uz f = CreateFileW(widepath(&scratch, path).data, GENERIC_READ, FILE_SHARE_ALL, 0,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) {
        return {};
    }
    i64   size = 0;
    void *p    = 0;
    if (GetFileSizeEx(f, &size) && size>0 && size<=(i64)(((uz)-1)>>1)) {
        uz m = CreateFileMappingW(f, 0, 2, 0, 0, 0);  // PAGE_READONLY
        if (m) {
            p = MapViewOfFile(m, 4, 0, 0, 0);  // FILE_MAP_READ
            CloseHandle(m);  // the view holds it
        }
    }
    CloseHandle(f);
    return p ? Str{(u8 *)p, (iz)size} : Str{};
}

static void os_guiunmap(Os *, Str data)
{
    if (data.len) {
        UnmapViewOfFile(data.data);
    }
}


// The built-in model's needs: cores, memory, disk, and no throttling

W32(b32, GetLogicalProcessorInformationEx(i32, void *, u32 *));
W32(b32, GlobalMemoryStatusEx(void *));
W32(b32, GetDiskFreeSpaceExW(c16 *, u64 *, u64 *, u64 *));
W32(uz,  GetCurrentThread());
W32(b32, IsProcessorFeaturePresent(u32));

// Cores of the most efficient class, which on a hybrid processor is the
// performance cores' (EfficiencyClass counts up with performance).
static i32 os_guicores(Os *, Arena scratch)
{
    u32 len = 0;
    GetLogicalProcessorInformationEx(0, 0, &len);  // RelationProcessorCore
    if (!len || len > (1u<<24)) {
        return 1;
    }
    u8 *buf = alloc<u8>(&scratch, len);
    if (!GetLogicalProcessorInformationEx(0, buf, &len)) {
        return 1;
    }
    i32 best = -1;
    i32 n    = 0;
    for (u32 off = 0; off+10 <= len;) {
        u32 size = 0;
        copybytes(&size, buf+off+4, 4);
        i32 eff = buf[off+9];  // PROCESSOR_RELATIONSHIP.EfficiencyClass
        if (eff > best) {
            best = eff;
            n    = 0;
        }
        n += eff == best;
        if (size < 10) {
            break;
        }
        off += size;
    }
    return n>0 ? n : 1;
}

static i64 os_guiram(Os *)
{
    struct {
        u32 len;
        u32 load;
        u64 total;  // ullTotalPhys
        u64 rest[6];
    } m = {};
    m.len = sizeof(m);
    return GlobalMemoryStatusEx(&m) ? (i64)m.total : 0;
}

static i64 os_guidiskfree(Os *, Arena scratch, Str path)
{
    u64 avail = 0;
    u64 total = 0;
    u64 free  = 0;
    if (hasnul(path) || !GetDiskFreeSpaceExW(widepath(&scratch, path).data, &avail, &total, &free)) {
        return -1;
    }
    return (i64)avail;
}

// THREAD_/PROCESS_POWER_THROTTLING_STATE: version 1, the execution
// speed bit in the control mask, its state bit clear: never throttled.
// The calls are looked up at startup (Windows 8 and later), and the
// throttling itself is Windows 10 1709's: before, nothing to do.
struct W32Throttle {
    u32 version;
    u32 control;
    u32 state;
};

static void os_guithreadfast(Os *os)
{
    if (os->setthreadinfo) {
        W32Throttle t = {1, 1, 0};
        os->setthreadinfo(GetCurrentThread(), 3, &t, sizeof(t));  // ThreadPowerThrottling
    }
}

static void os_guibusy(Os *os, b32 on)
{
    if (os->setprocinfo) {
        W32Throttle t = {1, on ? 1u : 0u, 0};  // off: the system decides again
        os->setprocinfo(GetCurrentProcess(), 4, &t, sizeof(t));  // ProcessPowerThrottling
    }
}

W32(u32, SetThreadExecutionState(u32));

// The GUI's thread asks that the system stay up (ES_SYSTEM_REQUIRED),
// continuously until it asks otherwise, the display left to its timeout.
static Str os_guiawake(Os *, b32 on)
{
    u32 continuous = 0x80000000;  // ES_CONTINUOUS
    u32 system     = 0x00000001;  // ES_SYSTEM_REQUIRED
    b32 ok = SetThreadExecutionState(continuous | (on ? system : 0)) != 0;
    return ok ? Str{} : Str("SetThreadExecutionState failed");
}

static b32 os_guiarmdot(Os *)
{
    return IsProcessorFeaturePresent(43);  // PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE
}

// Spell checking, by the edge's ISpellChecker (w32gui_spell*): tags
// spelled as Windows does, en-US
static Str os_spellopen(Os *, Arena *a, Arena scratch, Str langs)
{
    Buf        b(&scratch, 256);
    Slice<Str> tags = spelltags(&scratch, langs);
    for (iz i = 0; i < tags.len; i++) {
        print(&b, i ? Str(";") : Str(""));
        print(&b, spelltag(&scratch, tags[i], '-'));
    }
    Str   list = finish(&b);
    c16  *out  = alloc<c16>(&scratch, 1024);
    if (!w32gui_spellopen((unsigned short *)towide(&scratch, list).data,
                          (unsigned short *)out, 1024)) {
        return {};
    }
    iz n = 0;
    for (; out[n]; n++) {}
    return fromwide(a, out, n);
}

static b32 os_spellok(Os *, Arena scratch, Str word)
{
    return w32gui_spellok((unsigned short *)towide(&scratch, word).data);
}

static Slice<Str> os_spellguess(Os *, Arena *a, Arena scratch, Str word, i32 max)
{
    Slice<Str> r   = {};
    c16       *out = alloc<c16>(&scratch, 1024);
    w32gui_spellguess((unsigned short *)towide(&scratch, word).data, max,
                      (unsigned short *)out, 1024);
    for (iz i = 0, beg = 0; out[i]; i++) {
        if (out[i] == '\n') {
            Str g = fromwide(a, out+beg, i-beg);
            b32 dup = 0;
            for (iz j = 0; j < r.len; j++) {
                dup |= r[j] == g;
            }
            if (!dup) {
                r = push(a, r, g);
            }
            beg = i + 1;
        }
    }
    return r;
}

static void os_spelllearn(Os *, Arena scratch, Str word)
{
    w32gui_spelllearn((unsigned short *)towide(&scratch, word).data);
}

static void os_spellclose(Os *)
{
    w32gui_spellclose();
}

static Slice<Str> fontnames(Arena *a, Slice<Str> names, Str *list, iz n)
{
    for (iz i = 0; i < n; i++) {
        names = push(a, names, list[i]);
    }
    return names;
}

// The fonts Windows installs, those for the user's display language
// first: Microsoft YaHei (simplified Chinese), JhengHei (traditional),
// Yu Gothic (Japanese), Malgun Gothic (Korean), then the older ones
// that Windows 7 had (SimSun, MingLiU, Meiryo, MS Gothic, Gulim).
static Slice<FontFile> os_guifonts(Os *os, Arena *a, Arena scratch, Str)
{
    i32 lang = GetUserDefaultUILanguage();
    i32 prim = lang & 0x3ff;
    b32 trad = lang==0x0404 || lang==0x0c04 || lang==0x1404;
    Str sc[] = {"msyh.ttc", "simsun.ttc"};
    Str tc[] = {"msjh.ttc", "mingliu.ttc"};
    Str ja[] = {"YuGothM.ttc", "meiryo.ttc", "msgothic.ttc"};
    Str ko[] = {"malgun.ttf", "gulim.ttc"};
    Slice<Str> names = {};
    if (prim == 0x11) {
        names = fontnames(&scratch, names, ja, countof(ja));
    } else if (prim == 0x12) {
        names = fontnames(&scratch, names, ko, countof(ko));
    } else if (prim==0x04 && trad) {
        names = fontnames(&scratch, names, tc, countof(tc));
    }
    names = fontnames(&scratch, names, sc, countof(sc));
    names = fontnames(&scratch, names, ja, countof(ja));
    names = fontnames(&scratch, names, ko, countof(ko));
    names = fontnames(&scratch, names, tc, countof(tc));

    Str dir = os_getenv(os, &scratch, "SystemRoot");
    dir = dir.len ? dir : Str("C:/Windows");
    Slice<FontFile> r = {};
    for (iz i = 0; i < names.len; i++) {
        b32 seen = 0;
        for (iz k = 0; k < r.len; k++) {
            seen |= endswith(r[k].path, names[i]);
        }
        if (!seen) {
            FontFile ff = {};
            ff.path = concat(a, concat(&scratch, dir, "/Fonts/"), names[i]);
            r = push(a, r, ff);
        }
    }
    return r;
}

static i32 dibint(u8 *p)
{
    return (i32)((u32)p[0] | (u32)p[1]<<8 | (u32)p[2]<<16 | (u32)p[3]<<24);
}

// A device-independent bitmap, 24-bit, or 32-bit as BGRA (its alpha
// kept unless all of it is zero, as most writers leave it), as a PNG in
// a. Null if it is another kind.
static Str dibpng(Os *os, Arena *a, Str dib)
{
    Str r = {};
    if (dib.len < 40) {
        return r;
    }
    u8 *p    = dib.data;
    i32 hdr  = dibint(p);
    i32 w    = dibint(p+4);
    i32 h    = dibint(p+8);
    i32 bpp  = p[14] | p[15]<<8;
    i32 comp = dibint(p+16);
    b32 down = h < 0;  // top-down
    h = down ? -h : h;
    if (hdr<40 || hdr>dib.len || w<1 || h<1 || (bpp!=24 && bpp!=32) ||
            (comp!=0 && comp!=3) || (iz)w*h>(iz)ATTACH_PIXELS) {
        return r;
    }
    // BI_BITFIELDS: its masks follow a short header, or are in a long
    // one, and only the usual BGRA is taken
    iz off = hdr + (comp==3 && hdr==40 ? 12 : 0);
    if (comp==3 && (off>dib.len || dib.len<52 || dibint(p+40)!=0xff0000 ||
                    dibint(p+44)!=0xff00 || dibint(p+48)!=0xff)) {
        return r;
    }
    iz stride = ((iz)w*bpp/8 + 3) & ~(iz)3;
    if (off>dib.len || stride*h>dib.len-off) {
        return r;
    }
    // A long header's masks repeated after it, as in the CF_DIBV5 that
    // Windows makes from a CF_BITMAP (a screenshot): the pixels follow
    // them (#137)
    if (comp==3 && hdr>40 && stride*h<=dib.len-off-12 &&
            dibint(p+off)==0xff0000 && dibint(p+off+4)==0xff00 &&
            dibint(p+off+8)==0xff) {
        off += 12;
    }
    iz      pixels = (iz)w * h;
    Region *reg    = os_reserve(os, 14*pixels + ((iz)4<<20));
    if (!reg) {
        return r;
    }
    Arena t     = newarena(reg);
    u8   *rgba  = allocbytes(&t, 4*pixels);
    b32   alpha = 0;
    for (i32 y = 0; y < h; y++) {
        u8 *src = p + off + stride*(down ? y : h-1-y);
        u8 *dst = rgba + (iz)y*w*4;
        for (i32 x = 0; x < w; x++) {
            u8 *s = src + x*(bpp/8);
            dst[x*4+0] = s[2];
            dst[x*4+1] = s[1];
            dst[x*4+2] = s[0];
            dst[x*4+3] = bpp==32 ? s[3] : 255;
            alpha |= bpp==32 && s[3];
        }
    }
    for (iz i = 0; !alpha && i < pixels; i++) {
        rgba[i*4+3] = 255;
    }
    Str png = pngencodez(&t, rgba, w, h, 0);
    if (png.len<=(iz)ATTACH_UPLOAD && fits(a, png.len)) {  // a holds the DIB too
        r = clone(a, png);
    }
    os_release(os, reg);
    return r;
}

// The clipboard's image: a PNG as it is, else a bitmap made one, else
// the first file copied, by its path.
static ClipImage os_guiclipimage(Os *os, Arena *a)
{
    ClipImage r = {};
    for (i32 f = W32CLIP_PNG; f <= W32CLIP_FILE; f++) {
        long long n = w32gui_clip(os->gui, f, 0, 0);
        if (n<1 || n>ATTACH_UPLOAD) {
            continue;
        }
        Arena t   = *a;
        u8   *buf = allocbytes(&t, (iz)n);
        if (w32gui_clip(os->gui, f, buf, n) != n) {
            continue;
        }
        if (f == W32CLIP_PNG) {
            *a     = t;
            r.data = {buf, (iz)n};
            return r;
        } else if (f == W32CLIP_FILE) {
            iz len = 0;
            for (c16 *w = (c16 *)buf; len<n/2 && w[len]; len++) {}
            *a     = t;
            r.path = fromwide(a, (c16 *)buf, len);
            return r;
        }
        Str png = dibpng(os, &t, {buf, (iz)n});
        if (png.len) {
            *a     = t;
            r.data = png;
            return r;
        }
    }
    return r;
}

// A little-endian 32-bit integer at p.
static void dibput(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

// An image as a CF_DIBV5: a BITMAPV5HEADER, 32-bit BGRA bitfields in
// sRGB, then its rows bottom-up, as the most programs read. Null if it
// does not fit a.
static Str pngdib(Arena *a, Image *p)
{
    iz hdr = 124;
    iz n   = (iz)p->width * p->height * 4;
    if (!fits(a, hdr + n + 64)) {
        return {};
    }
    u8 *d = allocbytes(a, hdr + n);
    dibput(d+0,   (u32)hdr);
    dibput(d+4,   (u32)p->width);
    dibput(d+8,   (u32)p->height);  // positive: bottom-up
    d[12] = 1;                      // planes
    d[14] = 32;                     // bits a pixel
    dibput(d+16,  3);               // BI_BITFIELDS
    dibput(d+20,  (u32)n);
    dibput(d+40,  0x00ff0000);      // red, green, blue, alpha masks
    dibput(d+44,  0x0000ff00);
    dibput(d+48,  0x000000ff);
    dibput(d+52,  0xff000000);
    dibput(d+56,  0x73524742);      // LCS_sRGB
    dibput(d+108, 4);               // LCS_GM_IMAGES
    for (i32 y = 0; y < p->height; y++) {
        u8 *src = p->rgba + (iz)(p->height-1-y)*p->width*4;
        u8 *dst = d + hdr + (iz)y*p->width*4;
        for (i32 x = 0; x < p->width; x++) {
            dst[x*4+0] = src[x*4+2];
            dst[x*4+1] = src[x*4+1];
            dst[x*4+2] = src[x*4+0];
            dst[x*4+3] = src[x*4+3];
        }
    }
    return {d, hdr + n};
}

static b32 os_guiclipput(Os *os, Arena scratch, Str png)
{
    // A bitmap too, if scratch has the room to decode it
    Image p   = imgdecode(&scratch, png, (iz)1<<26);
    Str   dib = p.err.data ? Str{} : pngdib(&scratch, &p);
    return w32gui_clipput(os->gui, png.data, png.len, dib.data, dib.len);
}

static u32 os_guilimits(Os *)
{
    return 0;
}

static b32 os_guireveal(Os *, Arena scratch, Str dir)
{
    return w32gui_reveal((unsigned short *)towide(&scratch, dir).data);
}

// ShellExecuteW's "open", as for a directory, gives a URL to the browser
static b32 os_guiopenurl(Os *, Arena scratch, Str url)
{
    return w32gui_reveal((unsigned short *)towide(&scratch, url).data);
}

static b32 os_guishow(Os *, Arena scratch, Str file)
{
    Str16 w = towide(&scratch, file);
    for (iz i = 0; i < w.len; i++) {
        w.data[i] = w.data[i]=='/' ? '\\' : w.data[i];  // as the shell parses
    }
    return w32gui_select((unsigned short *)w.data);
}
// ShellExecuteW's "open" on the file, with the shell's separators
static b32 os_guilaunch(Os *, Arena scratch, Str file)
{
    Str16 w = towide(&scratch, file);
    for (iz i = 0; i < w.len; i++) {
        w.data[i] = w.data[i]=='/' ? '\\' : w.data[i];
    }
    return w32gui_reveal((unsigned short *)w.data);
}

#endif
