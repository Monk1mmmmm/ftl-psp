#include "ui/skin.h"

#include <math.h>
#include <stdio.h>

#include <string>

#include "data/anims.h"
#include "platform/platform.h"

namespace ui {

using namespace col;

int autoPageSkip(const std::string& s, int total, int room) {
    if (room <= 0 || total <= room) return 0;
    // When each paged text was first seen: a text gone for a moment (another item selected) starts
    // again at page 1 when it comes back. A few slots: only a handful of boxes page at once.
    struct Slot {
        uint32_t key;
        uint64_t start, seen;
    };
    static Slot slots[16] = {};
    uint32_t key = 2166136261u;
    for (unsigned char ch : s) key = (key ^ ch) * 16777619u;
    key ^= uint32_t(room) * 2654435761u;
    const uint64_t now = plat::timeUs();
    Slot* hit = nullptr;
    Slot* oldest = &slots[0];
    for (Slot& sl : slots) {
        if (sl.key == key && sl.seen && now - sl.seen < 250000) hit = &sl;
        if (sl.seen < oldest->seen) oldest = &sl;
    }
    if (!hit) {
        hit = oldest;
        hit->key = key;
        hit->start = now;
    }
    hit->seen = now;
    const int pages = (total + room - 1) / room;
    const int page = int((now - hit->start) / uint64_t(kPageSeconds * 1e6f) % uint64_t(pages));
    return page * room;
}

bool Skin::art(const char* name, float x, float y, float scale, uint32_t tint) const {
    const gfx::Texture* t = tex(name);
    if (!t) return false;
    if (qb) qb->flush();
    plat::Sprite sp{x, y, floorf(float(t->w) * scale), floorf(float(t->h) * scale), 0, 0, float(t->w), float(t->h), tint};
    plat::drawSprites(t->handle, &sp, 1, scale != 1.0f);
    return true;
}

void Skin::artPart(const char* name, float u0, float v0, float u1, float v1, float x, float y, float w, float h,
                   uint32_t tint) const {
    const gfx::Texture* t = tex(name);
    if (!t || w <= 0 || h <= 0) return;
    if (qb) qb->flush();
    plat::Sprite sp{x, y, w, h, u0 * t->sx(), v0 * t->sy(), fminf(float(t->w), u1 * t->sx()),
                    fminf(float(t->h), v1 * t->sy()), tint};
    plat::drawSprites(t->handle, &sp, 1, false);
}

void Skin::art3(const char* name, float cap, float x, float y, float w, uint32_t tint) const {
    const gfx::Texture* t = tex(name);
    if (!t) return;
    const float ow = t->sx() > 0 ? float(t->w) / t->sx() : float(t->w);  // original width
    const float oh = t->sy() > 0 ? float(t->h) / t->sy() : float(t->h);
    const float c = floorf(cap * t->sx()), h = float(t->h);
    artPart(name, 0, 0, cap, oh, x, y, c, h, tint);
    artPart(name, cap, 0, ow - cap, oh, x + c, y, w - 2 * c, h, tint);
    artPart(name, ow - cap, 0, ow, oh, x + w - c, y, c, h, tint);
}

void Skin::artBands(const char* name, float cap, float x, float y, float w, const float* rows, const float* hs, int n,
                    uint32_t tint) const {
    const gfx::Texture* t = tex(name);
    if (!t) return;
    const float ow = t->sx() > 0 ? float(t->w) / t->sx() : float(t->w);
    const float c = floorf(cap * t->sx());
    const float us[4] = {0, cap, ow - cap, ow}, xs[4] = {x, x + c, x + w - c, x + w};
    float yy = y;
    for (int r = 0; r < n; ++r) {
        for (int k = 0; k < 3; ++k)
            artPart(name, us[k], rows[r], us[k + 1], rows[r + 1], xs[k], yy, xs[k + 1] - xs[k], hs[r], tint);
        yy += hs[r];
    }
}

void Skin::art9(const char* name, float cap, float s0, float s1, float x, float y, float w, float h, uint32_t tint) const {
    const gfx::Texture* t = tex(name);
    if (!t) return;
    const float ow = t->sx() > 0 ? float(t->w) / t->sx() : float(t->w);
    const float oh = t->sy() > 0 ? float(t->h) / t->sy() : float(t->h);
    const float c = floorf(cap * t->sx());
    const float top = floorf(s0 * t->sy()), bot = float(t->h) - floorf(s1 * t->sy());
    const float mid = h - top - bot;
    const float us[4] = {0, cap, ow - cap, ow}, xs[4] = {x, x + c, x + w - c, x + w};
    const float vs[4] = {0, s0, s1, oh}, ys[4] = {y, y + top, y + top + mid, y + h};
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 3; ++k)
            artPart(name, us[k], vs[r], us[k + 1], vs[r + 1], xs[k], ys[r], xs[k + 1] - xs[k], ys[r + 1] - ys[r], tint);
}

void Skin::itemIcon(const char* name, int srcX, int srcY, int srcW, int srcH, float x, float y, float w, float h,
                    bool turn, float maxScale, uint32_t tint) const {
    const gfx::Texture* t = name && *name ? tex(name) : nullptr;
    if (!t) return;
    int u0 = 0, v0 = 0, u1 = t->w, v1 = t->h;
    if (srcW > 0 && srcH > 0) {
        u0 = int(float(srcX) * t->sx());
        v0 = int(float(srcY) * t->sy());
        u1 = int(fminf(float(t->w), float(u0) + float(srcW) * t->sx()));
        v1 = int(fminf(float(t->h), float(v0) + float(srcH) * t->sy()));
    }
    int ix0, iy0, ix1, iy1;  // crop transparent margins: frames carry uneven padding (mount side)
    if (gfx::inkRect(*t, u0, v0, u1, v1, ix0, iy0, ix1, iy1)) {
        u0 = ix0;
        v0 = iy0;
        u1 = ix1;
        v1 = iy1;
    }
    const float fw = float(turn ? v1 - v0 : u1 - u0), fh = float(turn ? u1 - u0 : v1 - v0);
    if (fw <= 0 || fh <= 0 || w <= 0 || h <= 0) return;
    float sc = fminf(w / fw, h / fh);
    // Stored art is half the original size, so up to 2x only restores detail: fit freely up to maxScale
    // (1 px steps of the fitted size; nearest sampling above 1x keeps the pixels crisp).
    sc = fminf(sc, maxScale);
    if (sc >= 1.0f) sc = floorf(sc);  // whole-pixel scales only: fractional nearest sampling looks uneven
    const float dw = floorf(fw * sc + 0.5f), dh = floorf(fh * sc + 0.5f);
    if (qb) qb->flush();
    plat::Sprite sp{x + floorf((w - dw) / 2), y + floorf((h - dh) / 2), dw, dh, float(u0), float(v0), float(u1), float(v1), tint};
    if (turn) {  // a quarter turn clockwise (up -> right), mirrored so the mount sits above the barrel
        sp.rot = 1;
        sp.flipX = true;
    }
    plat::drawSprites(t->handle, &sp, 1, sc < 1.0f);
}

void Skin::window(int x, int y, int w, int h, uint32_t fill) const {
    gfx::QuadBatch& q = *qb;
    const int c = 5;
    for (int i = 0; i < c; ++i) {  // rows with the corners cut diagonally
        const int in = c - i;
        q.rect(x + in, y + i, w - 2 * in, 1, fill);
        q.rect(x + in, y + h - 1 - i, w - 2 * in, 1, fill);
        q.rect(x + in - 1, y + i, 2, 1, kRim);
        q.rect(x + w - in - 1, y + i, 2, 1, kRim);
        q.rect(x + in - 1, y + h - 1 - i, 2, 1, kRim);
        q.rect(x + w - in - 1, y + h - 1 - i, 2, 1, kRim);
    }
    q.rect(x, y + c, w, h - 2 * c, fill);
    q.rect(x + c, y, w - 2 * c, 1, kRim);
    q.rect(x + c, y + h - 1, w - 2 * c, 1, kRim);
    q.rect(x, y + c, 1, h - 2 * c, kRim);
    q.rect(x + w - 1, y + c, 1, h - 2 * c, kRim);
    q.flush();
}

void Skin::panel(int x, int y, int w, int h) const {
    gfx::QuadBatch& q = *qb;
    const int c = 4;
    const uint32_t rim = rgba(150, 215, 222);
    for (int i = 0; i < c; ++i) {
        const int in = c - i;
        q.rect(x + in, y + i, w - 2 * in, 1, rim);
        q.rect(x + in, y + h - 1 - i, w - 2 * in, 1, rim);
    }
    q.rect(x, y + c, w, h - 2 * c, rim);
    for (int i = 0; i < c; ++i) {
        const int in = c - i + 1;
        q.rect(x + in, y + 1 + i, w - 2 * in, 1, kDark);
        q.rect(x + in, y + h - 2 - i, w - 2 * in, 1, kDark);
    }
    q.rect(x + 1, y + 1 + c, w - 2, h - 2 - 2 * c, kDark);
    // Faint hex texture: a sparse dot grid (the art's honeycomb at this size).
    for (int yy = y + 4; yy < y + h - 4; yy += 4)
        for (int xx = x + 4 + ((yy - y) / 4 % 2) * 2; xx < x + w - 4; xx += 4) q.rect(xx, yy, 1, 1, rgba(44, 42, 44));
    q.flush();
}

void Skin::box(int x, int y, int w, int h, bool sel, bool dark) const {
    gfx::QuadBatch& q = *qb;
    const uint32_t e = sel ? kSel : kBoxEdge;
    const uint32_t f = dark ? rgba(40, 36, 38) : kBrown;
    q.rect(x + 2, y, w - 4, 1, e);
    q.rect(x + 2, y + h - 1, w - 4, 1, e);
    q.rect(x, y + 2, 1, h - 4, e);
    q.rect(x + w - 1, y + 2, 1, h - 4, e);
    q.rect(x + 1, y + 1, 1, 1, e);
    q.rect(x + w - 2, y + 1, 1, 1, e);
    q.rect(x + 1, y + h - 2, 1, 1, e);
    q.rect(x + w - 2, y + h - 2, 1, 1, e);
    q.rect(x + 2, y + 1, w - 4, h - 2, f);
    q.rect(x + 1, y + 2, 1, h - 4, f);
    q.rect(x + w - 2, y + 2, 1, h - 4, f);
    q.flush();
}

void Skin::button(int x, int y, int w, int h, const char* label, int state) const {
    gfx::QuadBatch& q = *qb;
    const uint32_t rim = state == 1 ? kSel : state == 2 ? rgba(120, 130, 130) : kPale;
    const uint32_t fill = state == 1 ? rgba(250, 236, 160) : state == 2 ? rgba(70, 72, 72) : kPale;
    const int c = 4;
    // Dark outline ring (separates the button from a pale window), then the plate with the label.
    const uint32_t ring = rgba(30, 40, 44);
    for (int i = 0; i < c; ++i) {
        const int in = c - i;
        q.rect(x + in - 1, y + i - 1, w - 2 * in + 2, 1, ring);
        q.rect(x + in - 1, y + h - i, w - 2 * in + 2, 1, ring);
    }
    q.rect(x - 1, y + c - 1, w + 2, h - 2 * c + 2, ring);
    for (int i = 0; i < c; ++i) {
        const int in = c - i;
        q.rect(x + in, y + i, w - 2 * in, 1, rim);
        q.rect(x + in, y + h - 1 - i, w - 2 * in, 1, rim);
    }
    q.rect(x, y + c, w, h - 2 * c, rim);
    const int ix = x + 2, iy = y + 2, iw = w - 4, ih = h - 4, ic = 3;
    for (int i = 0; i < ic; ++i) {
        const int in = ic - i;
        q.rect(ix + in, iy + i, iw - 2 * in, 1, fill);
        q.rect(ix + in, iy + ih - 1 - i, iw - 2 * in, 1, fill);
    }
    q.rect(ix, iy + ic, iw, ih - 2 * ic, fill);
    q.flush();
    // Label: dark outlined letters on the pale plate (original: dark teal HL font).
    const gfx::Font& f = *head;
    const uint32_t tc2 = state == 2 ? rgba(150, 155, 155) : state == 1 ? rgba(70, 50, 10) : kHeadText;
    f.draw(float(x + (w - f.measure(label)) / 2), f.inkCenterY(label, float(y) + float(h) / 2), label, tc2);
}

void Skin::tab(int x, int y, int w, int h, const char* label, bool active, bool selected) const {
    gfx::QuadBatch& q = *qb;
    const uint32_t f = active ? kPale : rgba(150, 160, 155);
    const int s = h;  // right edge slopes out by h over the height
    for (int r = 0; r < h; ++r) {
        const int l = r < 4 ? 4 - r : 0;
        q.rect(x + l, y + r, w - s + r - l, 1, f);
    }
    if (selected) q.rect(x + 4, y, w - s - 4, 1, kSel);
    q.flush();
    const gfx::Font& fn = *head;
    const int tw = w - s / 2;
    fn.draw(float(x + (tw - fn.measure(label)) / 2), fn.inkCenterY(label, float(y) + float(h) / 2 + 1), label,
            selected ? rgba(120, 90, 0) : active ? kHeadText : rgba(70, 80, 80));
}

void Skin::heading(int x, int y, const char* s, uint32_t c) const { head->draw(float(x), float(y), s, c); }

void Skin::centred(const gfx::Font& f, int x, int y, int w, const char* s, uint32_t c) const {
    f.draw(float(x + (w - f.measure(s)) / 2), float(y), s, c);
}

void Skin::tooltip(int x, int y, int w, const char* titleText, const char* text) const {
    const gfx::Font& f = *small;
    const int lh = f.lineHeight();
    const int lines = text && *text ? f.drawWrapped(0, 0, w - 10, text, 0, 0, 1 << 20, true) : 0;
    const int h = 6 + (titleText ? body->lineHeight() : 0) + lines * lh + 4;
    if (x + w > 478) x = 478 - w;
    if (x < 2) x = 2;
    if (y + h > 270) y = 270 - h;
    if (y < 2) y = 2;
    qb->rect(x, y, w, h, kText);
    qb->rect(x + 1, y + 1, w - 2, h - 2, rgba(0, 0, 0, 245));
    qb->flush();
    int ty = y + 3;
    if (titleText) {
        body->draw(float(x + 5), float(ty), titleText, kText);
        ty += body->lineHeight();
    }
    if (lines) f.drawWrapped(float(x + 5), float(ty), w - 10, text, kText);
}

void Skin::slider(int x, int y, int w, int value, int max, bool sel) const {
    gfx::QuadBatch& q = *qb;
    const int h = 9;
    q.rect(x, y, w, h, sel ? kSel : kText);
    q.rect(x + 1, y + 1, w - 2, h - 2, rgba(40, 36, 38));
    const int kx = max > 0 ? x + 1 + (w - 8) * value / max : x + 1;
    q.rect(kx, y - 2, 6, h + 4, sel ? kSel : kText);
    q.flush();
}

int Skin::price(int x, int y, int value, uint32_t c) const {
    int w = 0;
    if (const gfx::Texture* t = tex("img/upgradeUI/details_scrap.png")) {
        if (qb) qb->flush();
        plat::Sprite sp{float(x), float(y), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), c};
        plat::drawSprites(t->handle, &sp, 1, false);
        w = t->w + 2;
    }
    char n[16];
    snprintf(n, sizeof n, "%d", value);
    const int ih = 12;
    return w + body->draw(float(x + w), body->inkCenterY(n, float(y) + float(ih) / 2), n, c) - (x + w);
}

// Crew sheet texture. At scale >= 2 (1x original size or more) the full-resolution menu copy
// (img/people_ui/, converter) is used when the PAK has it; else the 0.5 world copy.
static const gfx::Texture* crewSheet(gfx::TextureCache* tc, std::string p, bool female, float scale) {
    if (female) {
        const size_t k = p.find("human_base");
        if (k != std::string::npos) {
            std::string fp = p;
            fp.replace(k, 5, "female");
            if (const gfx::Texture* t = crewSheet(tc, fp, false, scale)) return t;
        }
    }
    if (scale >= 2.0f && p.compare(0, 11, "img/people/") == 0)
        if (const gfx::Texture* t = tc->get(("img/people_ui/" + p.substr(11)).c_str())) return t;
    return tc->get(p.c_str());
}

int Skin::crew(const char* race, bool female, float x, float y, float scale) const {
    if (!anims || !tc || !race) return 0;
    char an[64];
    snprintf(an, sizeof an, "%s_walk_down", race);
    const data::Anim* a = anims->anim(an);
    if (!a) a = anims->anim("human_walk_down");
    const data::AnimSheet* sh = a ? anims->sheet(a->sheet.c_str()) : nullptr;
    if (!sh || sh->fw <= 0 || sh->fh <= 0) return 0;
    const gfx::Texture* t = crewSheet(tc, sh->path, female, scale);
    if (!t) return 0;
    // Anim rows count from the bottom of the sheet.
    const int rows = t->origH >= sh->fh ? t->origH / sh->fh : 1;
    const int row = rows - 1 - a->y < 0 ? 0 : rows - 1 - a->y;
    const float u0 = float(a->x * sh->fw) * t->sx(), v0 = float(row * sh->fh) * t->sy();
    const float fw = float(sh->fw) * t->sx(), fh = float(sh->fh) * t->sy();
    if (qb) qb->flush();
    // Screen size: original px * 0.5 * scale (scale counts in 0.5-copy pixels, whichever copy is drawn).
    const float dw = floorf(float(sh->fw) * 0.5f * scale), dh = floorf(float(sh->fh) * 0.5f * scale);
    plat::Sprite sp{x, y, dw, dh, u0, v0, u0 + fw, v0 + fh, 0xFFFFFFFF};
    plat::drawSprites(t->handle, &sp, 1, false);
    return int(dh);
}

void Skin::crewIn(const char* race, bool female, float x, float y, float w, float h, float scale) const {
    if (!anims || !tc || !race) return;
    char an[64];
    snprintf(an, sizeof an, "%s_walk_down", race);
    const data::Anim* a = anims->anim(an);
    if (!a) a = anims->anim("human_walk_down");
    const data::AnimSheet* sh = a ? anims->sheet(a->sheet.c_str()) : nullptr;
    if (!sh || sh->fw <= 0 || sh->fh <= 0) return;
    const gfx::Texture* t = crewSheet(tc, sh->path, female, scale);
    if (!t) return;
    const int rows = t->origH >= sh->fh ? t->origH / sh->fh : 1;
    const int row = rows - 1 - a->y < 0 ? 0 : rows - 1 - a->y;
    int u0 = int(float(a->x * sh->fw) * t->sx()), v0 = int(float(row * sh->fh) * t->sy());
    int u1 = u0 + int(float(sh->fw) * t->sx()), v1 = v0 + int(float(sh->fh) * t->sy());
    int ix0, iy0, ix1, iy1;
    if (gfx::inkRect(*t, u0, v0, u1, v1, ix0, iy0, ix1, iy1)) {
        u0 = ix0;
        v0 = iy0;
        u1 = ix1;
        v1 = iy1;
    }
    const float k = t->sx() > 0 ? 0.5f * scale / t->sx() : scale;  // stored px -> screen (see crew())
    const float dw = floorf(float(u1 - u0) * k + 0.5f), dh = floorf(float(v1 - v0) * k + 0.5f);
    if (qb) qb->flush();
    plat::Sprite sp{x + floorf((w - dw) / 2), y + floorf((h - dh) / 2), dw, dh, float(u0), float(v0), float(u1), float(v1), 0xFFFFFFFF};
    plat::drawSprites(t->handle, &sp, 1, false);
}

int Skin::skillIcon(int skill, int level, float x, float y, float scale) const {
    static const char* const kName[6] = {"pilot", "engines", "shields", "weapons", "repair", "combat"};
    if (skill < 0 || skill >= 6) return 0;
    char p[64];
    snprintf(p, sizeof p, "img/people/skill_%s_white.png", kName[skill]);
    const gfx::Texture* t = tex(p);
    if (!t) return 0;
    const uint32_t c = level >= 2 ? rgba(255, 220, 60) : level == 1 ? rgba(110, 240, 90) : rgba(200, 200, 200);
    if (qb) qb->flush();
    const float w = floorf(float(t->w) * scale), h = floorf(float(t->h) * scale);
    plat::Sprite sp{x, y, w, h, 0, 0, float(t->w), float(t->h), c};
    plat::drawSprites(t->handle, &sp, 1, false);
    return int(w);
}

}  // namespace ui
