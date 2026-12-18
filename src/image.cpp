// Images: what one is, by its first bytes and its header, and its
// pixels, decoded by Wuffs (wuffs.c, a translation unit of its own, in
// C): PNG, interlaced or not, JPEG, baseline or progressive, GIF (its
// first frame), BMP and WebP, lossless or lossy, into RGBA
//
// The input is untrusted: from a session's directory, maybe on another
// machine, or uploaded, or pasted. Wuffs is memory-safe by construction,
// and never allocates: its decoder's state, the pixels and its work
// buffer come from the arena, sized from the header and checked against
// the caller's limit, and the arena's room, before any are allocated,
// so that a hostile header cannot exhaust memory. A bad image fails with
// a reason.
//
// An image shown inline in text is sized as a browser sizes it: each of
// its pixels a unit at 100% (a CSS pixel), unless it says it is denser
// (imagedensity), then fit to its room, never enlarged (imgfit).
//
// This is free and unencumbered software released into the public domain.

struct WuffsHead {
    i32         width;
    i32         height;
    iz          worklen;  // bytes of work buffer the decode needs
    char const *err;      // Wuffs' status message, null if none
};

// The bridge to Wuffs (wuffs.c)
extern "C" {
    // Bytes of zeroed, 16-byte aligned state for a decode of the kind,
    // 0 if unknown.
    iz          wuffsstate(i32 kind);
    // Parse the header of an image, its data kept until the decode.
    WuffsHead   wuffshead(void *state, i32 kind, u8 *data, iz len);
    // Decode the first frame into width*height RGBA pixels, zeroed where
    // it does not cover them. Wuffs' error, or null.
    char const *wuffsdecode(void *state, u8 *rgba, u8 *work, iz worklen);
    // Bytes of zeroed, 16-byte aligned state for an inflate.
    iz          wuffsinflatestate(void);
    // Inflate raw DEFLATE into exactly dstlen bytes of dst, which has room
    // for dstlen+1. Wuffs' error, or null.
    char const *wuffsinflate(void *state, u8 *dst, iz dstlen, u8 *src, iz srclen);
    // Inflate raw DEFLATE into dst, room for cap bytes, as far as the
    // stream goes, storing the bytes written in *len. Wuffs' error, or
    // null.
    char const *wuffsinflateto(void *state, u8 *dst, iz cap, iz *len, u8 *src, iz srclen);
}

enum : i32 {
    IMAGE_NONE,
    IMAGE_PNG,
    IMAGE_JPEG,
    IMAGE_GIF,
    IMAGE_BMP,
    IMAGE_WEBP,

    IMAGE_EDGE = 65535,  // pixels on a side, at most
};

static struct { Str mime; Str ext; Str name; } const imagetypes[] = {
    {},
    {"image/png",  "png",  "PNG"},
    {"image/jpeg", "jpg",  "JPEG"},
    {"image/gif",  "gif",  "GIF"},
    {"image/bmp",  "bmp",  "BMP"},
    {"image/webp", "webp", "WebP"},
};

// The kind of image by its first bytes, IMAGE_NONE if none taken.
static i32 imagesniff(Str d)
{
    if (startswith(d, "\x89PNG\r\n\x1a\n")) {
        return IMAGE_PNG;
    } else if (d.len>=3 && d[0]==0xff && d[1]==0xd8 && d[2]==0xff) {
        return IMAGE_JPEG;
    } else if (startswith(d, "GIF87a") || startswith(d, "GIF89a")) {
        return IMAGE_GIF;
    } else if (d.len>=12 && startswith(d, "RIFF") &&
               cuthead(takehead(d, 12), 8)=="WEBP") {
        return IMAGE_WEBP;
    } else if (startswith(d, "BM")) {
        return IMAGE_BMP;
    }
    return IMAGE_NONE;
}

// A type's short name, PNG or JPEG and so on, by its MIME type.
static Str imagename(Str mime)
{
    for (i32 i = 1; i < countof(imagetypes); i++) {
        if (mime == imagetypes[i].mime) {
            return imagetypes[i].name;
        }
    }
    return "image";
}

// Wuffs' message, less its leading # (error), $ (suspension) or @ (note).
static Str wuffserr(char const *e)
{
    Str s = {(u8 *)e, 0};
    for (; s.len<256 && e[s.len]; s.len++) {}  // bounded: no strlen
    s = cuthead(s, 1);
    if (endswith(s, ": truncated input") || s=="base: short read") {
        return "it ends early";
    }
    return s;
}

struct alignas(16) WuffsBlock {
    u8 b[16];
};

struct ImageHead {
    void *state;  // for the decode to follow
    i32   width;
    i32   height;
    iz    worklen;
    Str   err;
};

// Parse an image's header, its decoder's state allocated in a, once its
// room there is checked.
static ImageHead imagehead(Arena *a, i32 kind, Str data)
{
    ImageHead r = {};
    iz        n = wuffsstate(kind);
    if (!n) {
        r.err = "an unknown kind of image";
        return r;
    } else if (!fits(a, n + 16)) {
        r.err = "out of memory to read it";
        return r;
    }
    r.state = alloc<WuffsBlock>(a, (n + 15)/16);
    WuffsHead h = wuffshead(r.state, kind, data.data, data.len);
    if (h.err) {
        r.err = wuffserr(h.err);
        return r;
    } else if (h.width<1 || h.height<1) {
        r.err = "a bad size";
        return r;
    }
    r.width   = h.width;
    r.height  = h.height;
    r.worklen = h.worklen;
    return r;
}

// What an image to attach is, by its first bytes: one of the kinds
// taken, else none (null mime), with its size from its header, 0 by 0
// if its header is bad, and why.
struct ImageKind {
    Str mime;
    Str ext;   // png, jpg, gif, bmp or webp
    Str name;  // PNG, JPEG, GIF, BMP or WebP
    i32 kind;
    i32 w, h;
    Str err;
};

static ImageKind imagekind(Arena scratch, Str data)
{
    ImageKind r = {};
    r.kind = imagesniff(data);
    if (!r.kind) {
        return r;
    }
    r.mime = imagetypes[r.kind].mime;
    r.ext  = imagetypes[r.kind].ext;
    r.name = imagetypes[r.kind].name;
    ImageHead h = imagehead(&scratch, r.kind, data);
    if (h.err.data) {
        r.err = h.err;
        return r;
    }
    r.w = h.width;
    r.h = h.height;
    return r;
}

struct Image {
    u8  *rgba;    // width*height pixels, top row first, null on error
    i32  width;
    i32  height;
    Str  err;     // why it failed, null if it did not
};

// Decode an image of at most maxpixels pixels into RGBA, not
// premultiplied. The pixels go in a, which is left as it was on
// failure, and the decoder's temporaries after them, for the caller to
// discard with the arena: the work buffer, at most 16 bytes a pixel.
static Image imgdecode(Arena *a, Str data, i64 maxpixels)
{
    Image r    = {};
    i32   kind = imagesniff(data);
    if (!kind) {
        r.err = "not a PNG, JPEG, GIF, WebP or BMP image";
        return r;
    }

    // The header, parsed once in scratch to size the pixels, which go
    // first, and again in the scratch after them for the decode
    Arena     t = *a;
    ImageHead h = imagehead(&t, kind, data);
    if (h.err.data) {
        r.err = h.err;
        return r;
    }
    i64 w = h.width;
    i64 n = w * h.height;
    if (h.width>IMAGE_EDGE || h.height>IMAGE_EDGE || n>maxpixels) {
        r.err = "too many pixels";
        return r;
    } else if (h.worklen > 16*n + ((iz)1<<20)) {
        r.err = "too much memory to decode it";
        return r;
    }
    i64 need = 4*n + wuffsstate(kind) + h.worklen + 64;
    if (need>(i64)((uz)-1 >> 1) || !fits(a, (iz)need)) {
        r.err = "out of memory to decode it";
        return r;
    }

    Arena save = *a;
    u8   *rgba = alloc<u8>(a, (iz)(4*n));  // zero where a frame does not reach
    t = *a;
    h = imagehead(&t, kind, data);
    assert(!h.err.data && h.width==w && h.height*w==n);
    u8         *work = allocbytes(&t, h.worklen);
    char const *err  = wuffsdecode(h.state, rgba, work, h.worklen);
    if (err) {
        *a    = save;
        r.err = wuffserr(err);
        return r;
    }
    r.rgba   = rgba;
    r.width  = h.width;
    r.height = h.height;
    return r;
}


// Inline images' size

// A name's density, as @2x or @3x before its extension says it (Apple's
// and the web's convention), any digit 1 to 8; else 0.
static i32 namedensity(Str name)
{
    iz end = name.len;
    for (iz i = name.len-1; i >= 0; i--) {
        if (name[i]=='/' || name[i]=='\\') {
            break;
        } else if (name[i] == '.') {
            end = i;
            break;
        }
    }
    if (end>=3 && name[end-3]=='@' && name[end-2]>='1' && name[end-2]<='8' &&
            (name[end-1]=='x' || name[end-1]=='X')) {
        return name[end-2] - '0';
    }
    return 0;
}

static u32 loadbe32(u8 *p)
{
    return (u32)p[0]<<24 | (u32)p[1]<<16 | (u32)p[2]<<8 | p[3];
}

// A PNG's density from its pHYs chunk, in quarters (4 for 1), else 0:
// none before the image data, or one of no unit or of unequal axes.
// 144 dpi is a Retina screenshot's (macOS writes 5669 or 5670 a meter),
// so 2; any other is its dpi over 96, to the nearest quarter, 1 below
// 1.25, at most 8. Then 72 dpi is 1, as are matplotlib's dpi=100 and
// Windows' 96; its dpi=200 is 2.
static i32 pngdensity4(Str d)
{
    if (!startswith(d, "\x89PNG\r\n\x1a\n")) {
        return 0;
    }
    for (iz i = 8; d.len-i >= 12;) {
        u32 len  = loadbe32(d.data+i);
        Str type = {d.data+i+4, 4};
        if (len > (u64)(d.len - i - 12)) {
            return 0;  // cut short
        } else if (type=="IDAT" || type=="IEND") {
            return 0;  // pHYs comes before the image data
        } else if (type == "pHYs") {
            u8 *p = d.data + i + 8;
            if (len!=9 || p[8]!=1 || loadbe32(p)!=loadbe32(p+4)) {
                return 0;
            }
            u64 ppm = loadbe32(p);
            if (ppm==5669 || ppm==5670) {
                return 8;
            }
            u64 q = (ppm*127 + 60000) / 120000;  // ppm*0.0254/96*4, rounded
            return q<5 ? 4 : q>32 ? 32 : (i32)q;
        }
        i += 12 + (iz)len;
    }
    return 0;
}

// An image's density: its pixels a unit holds at 100%, from its name
// (namedensity), else a PNG's pHYs (pngdensity4), else 1. The density
// of JPEG, WebP and BMP is not read: cameras write anything from 72 to
// 300 dpi, which says nothing of screens.
static f32 imagedensity(Str name, Str data)
{
    i32 n = namedensity(name);
    if (n) {
        return (f32)n;
    }
    i32 q = pngdensity4(data);
    return q ? (f32)q/4 : 1;
}

// An image's box inline, and the texture to draw it with.
struct ImgFit {
    f32 w, h;    // the box, units
    i32 dw, dh;  // and its device pixels
    i32 tw, th;  // the texture's pixels
};

// An image of w by h pixels at density d, inline: its natural size,
// w/d by h/d units at 100%, times unit (the window's scale and zoom),
// shrunk to fit maxw by maxh with its aspect kept and never enlarged,
// then snapped to whole device pixels, fb of them a unit. Its texture
// is the box's device pixels when they are fewer than the image's, its
// pixels shrunk to them, else the image's own, which the GPU enlarges;
// and in any case at most texmax pixels along an edge.
static ImgFit imgfit(i32 w, i32 h, f32 d, f32 unit, f32 fb, f32 maxw, f32 maxh,
                     i32 texmax)
{
    ImgFit r = {};
    if (w<1 || h<1 || !(d>0) || !(unit>0) || !(fb>0)) {
        return r;
    }
    f32 nw = (f32)w / d * unit;
    f32 nh = (f32)h / d * unit;
    f32 s  = 1;
    if (nw*s > maxw) s = maxw / nw;
    if (nh*s > maxh) s = maxh / nh;
    s = s>0 ? s : 0;

    f32 xw = nw * s * fb;
    f32 xh = nh * s * fb;
    r.dw = (i32)(xw + 0.5f);
    r.dh = (i32)(xh + 0.5f);
    r.dw = (f32)r.dw>maxw*fb ? (i32)(maxw*fb) : r.dw;  // rounded up past its room
    r.dh = (f32)r.dh>maxh*fb ? (i32)(maxh*fb) : r.dh;
    r.dw = r.dw<1 ? 1 : r.dw;
    r.dh = r.dh<1 ? 1 : r.dh;
    r.w  = (f32)r.dw / fb;
    r.h  = (f32)r.dh / fb;

    r.tw = r.dw<w ? r.dw : w;
    r.th = r.dh<h ? r.dh : h;
    if (r.tw>texmax || r.th>texmax) {
        f32 t = r.tw>r.th ? (f32)texmax/(f32)r.tw : (f32)texmax/(f32)r.th;
        r.tw = (i32)((f32)r.tw*t);
        r.th = (i32)((f32)r.th*t);
        r.tw = r.tw<1 ? 1 : r.tw>texmax ? texmax : r.tw;
        r.th = r.th<1 ? 1 : r.th>texmax ? texmax : r.th;
    }
    return r;
}
