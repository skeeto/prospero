// Math drawn: math.cpp's scenes, as layout.cpp places their runs
//
// A glyph draws from its KaTeX font (Fonts.math), sized so that its em
// is the scene's (an ImFont's size is its line height, fontlineems); a
// character no KaTeX font has, from the prose font as layout measured
// it. A rule snaps to device pixels and is one at least, so that a
// fraction's bar never vanishes. A stretched glyph is its baked image
// stretched: the whole ink, its middle row (a tall delimiter's
// extension) or one column (an arrow's shaft), so that there are no
// seams.
//
// This is free and unencumbered software released into the public domain.

static f32 mathsnap(f32 v, f32 fb)
{
    return (f32)(i32)(v*fb + (v>=0 ? 0.5f : -0.5f)) / fb;
}

// An item's color: its own (\color, its alpha kept), else the text's,
// faded
static u32 mathcolor(MathItem *it, u32 col, f32 alpha)
{
    return it->colored ? fade(it->rgb, alpha) : col;
}

// A KaTeX font, baked at the display's density, as stylefont's are: a
// font never pushed stays at 1
static ImFont *mathfont(Fonts *f, i32 mf)
{
    f32 density = ImGui::GetIO().DisplayFramebufferScale.x;
    f->math[mf]->CurrentRasterizerDensity = density>0 ? density : 1;
    return f->math[mf];
}

// Items [beg, end) of a scene at em units an em, its origin (x 0 on the
// baseline) at at, characters no KaTeX font has in style's face. Every
// piece snaps to device pixels the same way (rounded), so that a
// surd's glyph meets its bar and a delimiter's pieces their extension;
// a glyph smaller than a pixel isn't drawn.
static void drawmathitems(Gui *g, ImDrawList *dl, MathScene *sc, iz beg, iz end,
                          ImVec2 at, f32 em, u32 style, u32 col, f32 alpha)
{
    Fonts *f  = &g->fonts;
    f32    fb = ImGui::GetIO().DisplayFramebufferScale.x;
    fb = fb>0 ? fb : 1;
    dl->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
    for (iz i = beg; i < end; i++) {
        MathItem *it = sc->items + i;
        u32       c  = mathcolor(it, col, alpha);
        f32       x  = at.x + it->x*em;
        f32       y  = at.y + it->y*em;
        if (!(c & IM_COL32_A_MASK)) {
            continue;  // transparent
        }
        switch (it->kind) {
        case MI_GLYPH: {
            ImFont *font = mathfont(f, it->font);
            f32     size = em * it->size * f->mathems[it->font];
            if (size < 1) break;
            ImFontBaked *bk = font->GetFontBaked(size);
            f32          k  = size / bk->Size;
            font->RenderChar(dl, size, v2(mathsnap(x, fb), mathsnap(y - bk->Ascent*k, fb)),
                             c, (ImWchar)it->cp);
        } break;
        case MI_TEXT: {
            // In its piece's face (a heading's bold), as layout measured
            u32 st = (style & ~(STYLE_BOLD|STYLE_ITALIC|STYLE_CODE)) |
                     (it->font==MT_BOLD ? STYLE_BOLD : it->font==MT_ITALIC ? STYLE_ITALIC : 0);
            ImFont *font = stylefont(f, (i32)st);
            f32     size = em * it->size * f->proseems;
            if (size < 1) break;
            ImFontBaked *bk = font->GetFontBaked(size);
            f32          k  = size / bk->Size;
            font->RenderChar(dl, size, v2(mathsnap(x, fb), mathsnap(y - bk->Ascent*k, fb)),
                             c, (ImWchar)it->cp);
        } break;
        case MI_RULE: {
            // A device pixel at least
            f32 x0 = mathsnap(x, fb), x1 = mathsnap(x + it->w*em, fb);
            f32 y0 = mathsnap(y, fb), y1 = mathsnap(y + it->h*em, fb);
            x1 = x1>x0 ? x1 : x0 + 1/fb;
            y1 = y1>y0 ? y1 : y0 + 1/fb;
            dl->AddRectFilled(v2(x0, y0), v2(x1, y1), c);
        } break;
        case MI_LINE: {
            f32 t = it->size * em;
            dl->AddLine(v2(x, y), v2(x + it->w*em, y + it->h*em), c, t>1/fb ? t : 1/fb);
        } break;
        case MI_STRETCH: {
            ImFont *font = mathfont(f, it->font);
            f32     size = em * it->size * f->mathems[it->font];
            if (size < 1) break;
            ImFontBaked *bk = font->GetFontBaked(size);
            ImFontGlyph *gl = bk->FindGlyphNoFallback((ImWchar)it->cp);
            if (!gl || !gl->Visible) {
                break;
            }
            f32          k   = size / bk->Size;
            ImTextureRef tex = ImGui::GetIO().Fonts->TexRef;
            f32          top = mathsnap(y - bk->Ascent*k, fb);  // the glyph's pen top
            f32          px  = mathsnap(x, fb);
            switch (it->mode) {
            case MZ_FULL:
                dl->AddImage(tex, v2(px, mathsnap(y, fb)),
                             v2(mathsnap(x + it->w*em, fb), mathsnap(y + it->h*em, fb)),
                             v2(gl->U0, gl->V0), v2(gl->U1, gl->V1), c);
                break;
            case MZ_VMID: {
                f32 v = (gl->V0 + gl->V1) / 2;
                dl->AddImage(tex, v2(px + gl->X0*k, mathsnap(y, fb)),
                             v2(px + gl->X1*k, mathsnap(y + it->h*em, fb)),
                             v2(gl->U0, v), v2(gl->U1, v), c);
            } break;
            case MZ_HCOL: {
                f32 u = gl->U0 + it->f*(gl->U1 - gl->U0);
                dl->AddImage(tex, v2(px, top + gl->Y0*k),
                             v2(mathsnap(x + it->w*em, fb), top + gl->Y1*k),
                             v2(u, gl->V0), v2(u, gl->V1), c);
            } break;
            }
        } break;
        }
    }
    dl->PopDrawFlag();
}

// A formula's segment at its run, its baseline at at, and the scene's
// \tag if this run carries it
static void drawmath(Gui *g, ImDrawList *dl, MathRun *mr, ImVec2 at, u32 col, f32 alpha)
{
    MathScene *sc = mr->scene;
    MathSeg   *sg = sc->segs + mr->seg;
    drawmathitems(g, dl, sc, sg->beg, sg->end, v2(at.x - sg->x*mr->em, at.y), mr->em,
                  mr->style, col, alpha);
    if (mr->tag && sc->tagend>sc->tagbeg) {
        drawmathitems(g, dl, sc, sc->tagbeg, sc->tagend, v2(at.x + mr->tagx, at.y), mr->em,
                      mr->style, col, alpha);
    }
}


// Formulas around the drawing: items, names and the checklist's record

static u64 mathkey(Str tex)
{
    Hash64 h = {};
    hashbytes(&h, tex.data, tex.len);
    return hashfinal(&h);
}

// Formula tex on screen this frame, drawn or not, why (--drive only)
static void mathseen(Gui *g, Str tex, b32 drawn, Str why)
{
    if (!g->drive) {
        return;
    }
    Maths    *k   = &g->math;
    u64       key = mathkey(tex);
    MathSeen *s   = 0;
    for (i32 i = 0; !s && i < MATH_SEEN; i++) {
        s = k->seen[i].tex==key && k->seen[i].frame ? &k->seen[i] : 0;
    }
    if (!s) {
        s = &k->seen[k->nseen];
        k->nseen = (k->nseen + 1) % MATH_SEEN;
    }
    iz n = why.len<countof(s->why) ? why.len : countof(s->why);
    s->tex    = key;
    s->frame  = g->total.frames;
    s->drawn  = drawn;
    s->whylen = (i32)n;
    copybytes(s->why, why.data, n);
}

// Why a formula isn't drawn, as math.cpp says it: its piece's TeX parsed
// again, the reason not kept with it
static Str mathwhy(Arena *a, Piece *pc)
{
    MathTree t = mathparse(a, mathtex(pc), pc->flags&PIECE_DISPLAY);
    return t.why.len ? t.why : Str("too long");
}

// An item over a formula's box that takes no click, so that a drag
// across it selects: named by its TeX for a screen reader, a tooltip
// saying why if it isn't drawn
static void mathitem(Gui *g, Arena a, i32 piece, Str tex, Str why, ImVec2 p0, ImVec2 p1)
{
    ImGuiID id = ImGui::GetID(piece);  // under its message's and block's
    ImGui::ItemSize(ImRect(p0, p1));
    if (!ImGui::ItemAdd(ImRect(p0, p1), id, 0, ImGuiItemFlags_NoNav)) {
        return;
    }
    axrole(g, AX_IMAGE);
    axname(g, tex);
    if (why.len) {
        Str tip = concat(&a, "Math not drawn: ", why);
        axtip(tip);
        if (ImGui::IsMouseHoveringRect(p0, p1) && ImGui::IsWindowHovered() &&
                !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            tipnow("%.*s", (int)tip.len, tip.cdata);
        }
    }
}

// The formulas of a placed block drawn from origin, after drawblock: each
// one's item (unless still, a tail's), its rect named "math TEX" and its
// record for the checklist. A formula broken over lines is named by its
// first segment.
static void mathitems(Gui *g, Arena scratch, Doc *d, Placed *pl, ImVec2 origin, b32 still)
{
    BlockLayout *bl     = pl->bl;
    DocBlock    *b      = &d->blocks[pl->block];
    Piece       *pieces = d->pieces.data + b->piece0;
    f32          oy     = origin.y + pl->y;
    iz           li     = 0;
    i32          last   = -1;  // the last failed formula's piece
    ImGui::PushID(pl->block);
    for (iz ri = 0, mi = 0; ri < bl->runs.len; ri++) {
        Run   *r  = &bl->runs[ri];
        Piece *pc = &pieces[r->piece];
        if (!(pc->flags & PIECE_MATH)) {
            continue;
        }
        for (; li+1<bl->lines.len && bl->lines[li].run0+bl->lines[li].nrun<=ri; li++) {}
        Line  *l  = &bl->lines[li];
        ImVec2 p0 = v2(origin.x + r->x, oy + l->y);
        ImVec2 p1 = v2(origin.x + r->x + r->w, oy + l->y + l->h);
        Arena  a  = scratch;
        if (r->flags & RUN_MATH) {
            for (; mi<bl->maths.len && bl->maths[mi].run<ri; mi++) {}
            if (mi>=bl->maths.len || bl->maths[mi].run!=ri || bl->maths[mi].seg) {
                continue;
            }
            mathseen(g, pc->text, 1, {});
            namedrect(g, concat(&a, "math ", pc->text), p0, p1);
            if (!still) {
                mathitem(g, a, r->piece, pc->text, {}, p0, p1);
            }
        } else if (r->piece != last) {
            // Not drawn: its code, inline or under a note
            last = r->piece;
            Str why = b->why.len ? b->why : mathwhy(&a, pc);
            mathseen(g, pc->text, 0, why);
            namedrect(g, concat(&a, "math ", pc->text), p0, p1);
            if (!still) {
                mathitem(g, a, r->piece, pc->text, why, p0, p1);
            }
        }
    }
    ImGui::PopID();
}
