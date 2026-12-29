// The phones' page: its platform layer, for WebAssembly
// $ emcmake cmake -B build-phone && cmake --build build-phone
//
// A browser's worker has it (assets/phone/core.js), with a canvas of its
// own to draw into, and calls what is exported here: with the session's
// records as they come, the finger's touches, the page's words, and a
// tick for each of the display's frames that the last tick asked for.
//
// There are no threads, files, processes or sockets. Of the platform's
// functions only those are here that the page's core (phonepage.cpp)
// reaches. When a change to what it shares with the window makes it reach
// another, the linker names that one, and mostly it wants a PHONEPAGE
// where the way to it begins, not a definition here.
//
// This is free and unencumbered software released into the public domain.
#include <GLES3/gl3.h>
#include <emscripten/em_js.h>
#include <emscripten/em_macros.h>
#include <stdlib.h>
#include <string.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#include "misc/freetype/imgui_freetype.h"
#include "md4c.h"
#pragma clang diagnostic ignored "-Wc++26-extensions"      // #embed
#pragma clang diagnostic ignored "-Wundefined-internal"    // what it doesn't reach,
#pragma clang diagnostic ignored "-Wshift-count-overflow"  // the window's root above all
#include "prospero.cpp"

// What core.js has for it, as members of the module.
EM_JS_DEPS(prospero_web, "$GL,$UTF8ToString");
EM_JS(i32, web_graphics, (), {
    const how = {majorVersion: 2, minorVersion: 0, enableExtensionsByDefault: 1,
                 alpha: false, depth: false, stencil: false, antialias: false};
    const gl = Module.canvas.getContext('webgl2', how);
    if (!gl || gl.isContextLost()) return 0;
    const id = GL.registerContext(gl, how);
    GL.makeContextCurrent(id);
    return id;
});
EM_JS(f64, web_ticks, (), { return performance.now() * 1000; });
EM_JS(f64, web_time, (), { return Date.now(); });
EM_JS(i32, web_utcoffset, (f64 ms), { return -60 * new Date(ms).getTimezoneOffset(); });
EM_JS(void, web_say, (u8 *json, i32 len), { Module.say(UTF8ToString(json, len)); });
EM_JS(void, web_log, (u8 *text, i32 len), { console.log(UTF8ToString(text, len)); });
EM_JS(void, web_full, (), { Module.full(); });
EM_JS(void, web_picture, (i32 w, i32 h, u8 *name, i32 len), {
    const bytes = new Uint8ClampedArray(w*h*4);
    const gl = GL.currentContext.GLctx;
    gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(bytes.buffer));
    Module.picture(w, h, bytes, UTF8ToString(name, len));
});

// A character as the browser draws it (Module.glyph), in pixels.
struct WebGlyph {
    f32 advance;
    f32 x, y;     // from the pen's place on the baseline to its corner
    f32 w, h;
    f32 colored;
};
EM_JS(i32, web_glyph, (i32 cp, f64 px, i32 how, i32 draw, WebGlyph *r), {
    const g = Module.drawn = Module.glyph(cp, px, how, draw);
    if (g) new Float32Array(HEAPU8.buffer, r, 6).set([g.advance, g.x, g.y, g.w, g.h, g.colored]);
    return g ? 1 : 0;
});
EM_JS(void, web_glyphbits, (u8 *rgba), {
    HEAPU8.set(Module.drawn.bytes, rgba);
    Module.drawn = null;
});

struct Os {
    f64 ahead;  // the computer's clock less the browser's, in ms
};

struct Web {
    Os   os;
    Gui *g;
    i32  w, h;  // the canvas
    u8  *room;  // what the script gives is put here first
    iz   roomlen;
    b32  crowded;   // the atlas had no place for a character
    f64  cleared;   // when it was last emptied, in ms
};
static Web web;


// Memory: a region is as large at once as it may get, there being no
// memory here that is set aside but not yet had.

static Region *os_reserve(Os *, iz cap, char const *file, i32 line)
{
    iz      page = 4096;
    iz      head = 64;
    Region *r    = 0;
    if (cap>=0 && cap<(iz)1<<30) {
        iz size = (cap + page - 1) / page * page;
        r = (Region *)aligned_alloc((uz)page, (uz)size);
        if (r) {
            memset(r, 0, sizeof(*r));
            r->base = (byte *)r + head;
            r->cap  = size - head;
            r->file = file;
            r->line = line;
        }
    }
    return r;
}

static void os_release(Os *, Region *r)
{
    free(r);
}

static b32 os_commit(Region *r, iz upto)
{
    regioncommitted(r, upto);
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    regioncommitted(r, keep);
}

[[noreturn]] static void os_oom()
{
    web_full();
    __builtin_trap();
}

// ImGui's memory. It goes on with null as if that were some, and here
// nothing stops it from writing there.
static void *weballoc(size_t n, void *)
{
    void *p = malloc(n);
    if (!p) {
        os_oom();
    }
    return p;
}

static void webfree(void *p, void *)
{
    free(p);
}


static i64 os_ticks(Os *)               { return (i64)web_ticks(); }
static i64 os_time(Os *os)              { return (i64)(web_time() + os->ahead); }
static i64 os_utcoffset(Os *, i64 ms)   { return web_utcoffset((f64)ms); }
static void os_lock(Lock *)             {}
static void os_unlock(Lock *)           {}
static b32 os_guitheme(Os *, b32)       { return 1; }

static b32 os_print(Os *, i32, Str s)
{
    web_log(s.data, (i32)s.len);
    return 1;
}

static void os_guinewframe(Os *)
{
    ImGui_ImplOpenGL3_NewFrame();
}

static void webclear(i32 w, i32 h, u32 color)
{
    glViewport(0, 0, w, h);
    glClearColor((f32)(color&255)/255, (f32)(color>>8&255)/255, (f32)(color>>16&255)/255, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void os_guipresent(Os *, b32 present, u32 clear)
{
    ImDrawData *dd = ImGui::GetDrawData();
    if (present) {
        webclear(web.w, web.h, clear);
        ImGui_ImplOpenGL3_RenderDrawData(dd);
    } else if (dd->Textures) {
        for (i32 i = 0; i < dd->Textures->Size; i++) {
            ImTextureData *tex = (*dd->Textures)[i];
            if (tex->Status != ImTextureStatus_OK) {
                ImGui_ImplOpenGL3_UpdateTexture(tex);
            }
        }
    }
}

#include "app.cpp"


// The scripts that no font of the program's has, Chinese or Hindi, the
// browser does have, but gives no page the font: it draws a character by
// itself, for the atlas. So each stands alone, as the program has it for
// all text, in its order, which Arabic for one is hardly readable in.

enum : u32 { WEB_BOLD = 1, WEB_ITALIC = 2, WEB_MONO = 4 };  // core.js

static i32 webglyphof(ImFontAtlas *, ImFontConfig *, ImWchar cp)
{
    b32 no = cp<0xa0 || (cp>=0xd800 && cp<0xf900) || cp>=0xe0000 ||  // private ones too
             (cp&0xfffe)==0xfffe || (cp>=0xfe00 && cp<0xfe10);       // selectors
    return no ? 0 : (i32)cp;
}

static bool webhasglyph(ImFontAtlas *atlas, ImFontConfig *src, int glyph)
{
    return webglyphof(atlas, src, (ImWchar)glyph) != 0;
}

static bool webloadglyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *,
                         int cp, ImFontGlyph *glyph, float *advance)
{
    f32      k = src->RasterizerDensity * baked->RasterizerDensity;
    f64      px = baked->Size * k * src->SizePixels / baked->OwnerFont->Sources[0]->SizePixels;
    WebGlyph r = {};
    if (!web_glyph(cp, px, (i32)src->FontLoaderFlags, !advance, &r)) {
        return 0;
    } else if (advance) {
        *advance = r.advance / k;
        return 1;
    }
    glyph->AdvanceX = r.advance / k;
    i32 w = (i32)r.w;
    i32 h = (i32)r.h;
    if (w && h) {
        ImFontAtlasRectId id = ImFontAtlasPackAddRect(atlas, w, h);
        if (id == ImFontAtlasRectId_Invalid) {
            web.crowded = 1;
            return 0;
        }
        atlas->Builder->TempBuffer.resize(w * h * 4);
        u8 *rgba = (u8 *)atlas->Builder->TempBuffer.Data;
        web_glyphbits(rgba);
        glyph->X0      = r.x/k;
        glyph->Y0      = r.y/k + baked->Ascent;
        glyph->X1      = glyph->X0 + r.w/k;
        glyph->Y1      = glyph->Y0 + r.h/k;
        glyph->Visible = 1;
        glyph->Colored = r.colored != 0;
        glyph->PackId  = id;
        ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, glyph, ImFontAtlasPackGetRect(atlas, id),
                                           rgba, ImTextureFormat_RGBA32, w*4);
    }
    return 1;
}

// After all that a face has of its own, as the system's fonts go in the
// window (addsysfonts), and at its first font's em.
static void webfonts(Gui *g)
{
    static ImFontLoader loader;
    loader.Name                              = "browser";
    loader.FontSrcGetGlyphIndexFromCodepoint = webglyphof;
    loader.FontSrcContainsGlyph              = webhasglyph;
    loader.FontBakedLoadGlyph                = webloadglyph;
    ImGui::GetIO().Fonts->TexMaxWidth  = 2048;
    ImGui::GetIO().Fonts->TexMaxHeight = 4096;
    Fonts *f     = &g->fonts;
    f32    prose = fontlineems(fontroboto(), 0);
    f32    mono  = fontlineems(fontmono(), 0);
    struct { ImFont *font; u32 how; f32 ems; } faces[] = {
        {f->prose, 0, prose}, {f->bold, WEB_BOLD, prose}, {f->italic, WEB_ITALIC, prose},
        {f->bolditalic, WEB_BOLD|WEB_ITALIC, prose}, {f->mono, WEB_MONO, mono},
        {f->monobold, WEB_MONO|WEB_BOLD, mono},
    };
    for (auto &face : faces) {
        ImFontConfig cfg;
        cfg.MergeMode       = 1;
        cfg.DstFont         = face.font;
        cfg.SizePixels      = 15 / face.ems;
        cfg.FontLoader      = &loader;
        cfg.FontLoaderFlags = face.how;
        ImGui::GetIO().Fonts->AddFont(&cfg);
    }
    g->fontdirty = 1;
}

// The atlas, at its largest 32 MB, has room for some thousand characters
// on a phone's fine display, fewer than Chinese has. So before it is full,
// or once it was, all it has goes, and what is in sight comes back with
// the next frame. Returns whether that is due.
static b32 webatlas(Gui *g)
{
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    i32          used  = atlas->Builder->RectsPackedSurface - atlas->Builder->RectsDiscardedSurface;
    b32          full  = atlas->TexData->Height>=atlas->TexMaxHeight &&
                         used > atlas->TexMaxWidth*(atlas->TexMaxHeight/4*3);
    if ((!full && !web.crowded) || web_ticks()-web.cleared < 1e6) {
        return 0;
    }
    web.crowded = 0;
    web.cleared = web_ticks();
    ImFontAtlasBuildDiscardBakes(atlas, 0);
    gui_force(g);
    return 1;
}


// What core.js calls. Text, JSON and pixels it writes to web_room's first.

#define EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

// Room for n bytes, or null, and with none what there was is freed.
EXPORT u8 *web_room(i32 n)
{
    if (n > web.roomlen || !n) {
        free(web.room);
        web.room    = n ? (u8 *)malloc((uz)n) : 0;
        web.roomlen = web.room ? n : 0;
    }
    return web.room;
}

static void webpost(void *, Str json)
{
    web_say(json.data, (i32)json.len);
}

// A picture, drawn where nobody sees it, whose pixels the script gets,
// the lowest row first.
static void webdraw(void *, ImDrawData *dd, u32 clear, Str name)
{
    i32    w   = (i32)dd->DisplaySize.x;
    i32    h   = (i32)dd->DisplaySize.y;
    GLuint tex = 0, fb = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        webclear(w, h, clear);
        ImGui_ImplOpenGL3_RenderDrawData(dd);
        web_picture(w, h, name.data, (i32)name.len);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glDeleteTextures(1, &tex);
}

enum : i32 { WEB_OK, WEB_NOGRAPHICS, WEB_NOMEMORY };

// Begin, for the session whose id is in the room, and whose log will
// bring as many bytes as about. more: how often one before had too little
// memory (pageopen).
EXPORT i32 web_start(i32 w, i32 h, f32 scale, f64 ahead, i32 sidlen, f64 bytes, i32 more)
{
    web.w        = w;
    web.h        = h;
    web.os.ahead = ahead;
    if (!web_graphics()) {
        return WEB_NOGRAPHICS;
    }
    ImGui::SetAllocatorFunctions(weballoc, webfree);
    web.g = pageopen(&web.os, {0, webpost, webdraw}, {(f32)w, (f32)h, scale},
                     {web.room, sidlen}, (iz)bytes, more);
    if (!web.g) {
        return WEB_NOMEMORY;
    }
    webfonts(web.g);
    ImGui::GetIO().BackendPlatformName = "web";
    ImGui_ImplOpenGL3_Init("#version 300 es");
    return WEB_OK;
}

EXPORT void web_records(i32 n)
{
    pagerecords(web.g, web.g->frame, {web.room, n});
}

EXPORT void web_message(i32 n)
{
    pagemessage(web.g, web.g->frame, {web.room, n});
}

// An image that was asked for, w by h, its pixels in the room, or with
// neither the n bytes there say why not.
EXPORT void web_image(i32 w, i32 h, i32 n)
{
    b32 ok = w>0 && h>0;
    pageimagedone(web.g, ok ? web.room : 0, w, h, ok ? Str{} : Str{web.room, n});
}

// Likewise a picture, whose id is that, of an image iw by ih.
EXPORT void web_linked(f64 id, i32 w, i32 h, i32 iw, i32 ih, i32 n)
{
    b32 ok = w>0 && h>0;
    pagepicturedone(web.g, (i64)id, ok ? web.room : 0, w, h, iw, ih, ok ? Str{} : Str{web.room, n});
}

EXPORT void web_touch(i32 what, i32 id, f64 x, f64 y, f64 t)
{
    pagetouch(web.g, what, id, x, y, t);
}

EXPORT void web_size(i32 w, i32 h, f32 scale)
{
    web.w = w;
    web.h = h;
    pagesize(web.g, {(f32)w, (f32)h, scale});
}

EXPORT f64 web_tick()
{
    f64 wait = pagetick(web.g);
    return webatlas(web.g) ? 0 : wait;
}
