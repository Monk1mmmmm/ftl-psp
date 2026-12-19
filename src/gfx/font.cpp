#include "gfx/font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"

namespace gfx {

namespace {
struct FntHeader {
    char magic[2];
    uint8_t lineHeight, baseline;
    uint16_t glyphCount, pageCount;
    uint8_t pad[8];
};
static_assert(sizeof(FntHeader) == 16, "fnt header");

// Small per-page sprite buffer so one draw call covers a whole string.
constexpr int kBuf = 256;
}  // namespace

const char* (*Font::translate_)(const char*) = nullptr;

uint32_t utf8Next(const char*& s) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s);
    uint32_t c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) {
        c = ((c & 7) << 18) | ((p[0] & 63) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
        p += 3;
    } else if (c >= 0xE0 && p[0] && p[1]) {
        c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63);
        p += 2;
    } else if (c >= 0xC0 && p[0]) {
        c = ((c & 31) << 6) | (p[0] & 63);
        p += 1;
    }
    s = reinterpret_cast<const char*>(p);
    return c;
}

bool cjkBreakBefore(uint32_t cp) {
    if (cp < 0x2E80) return false;
    // No break before closing punctuation, small kana or the long-vowel mark (kinsoku).
    switch (cp) {
        case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF01: case 0xFF1F:
        case 0x300D: case 0x300F: case 0x3011: case 0xFF09: case 0x3009: case 0x300B: case 0x30FC: case 0x30FB:
        case 0x3063: case 0x30C3: case 0x3083: case 0x3085: case 0x3087: case 0x30E3: case 0x30E5: case 0x30E7:
        case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x30A1: case 0x30A3: case 0x30A5:
        case 0x30A7: case 0x30A9: case 0xFF5E: case 0x301C:
            return false;
        default: return true;
    }
}

bool Font::load(const core::Pak& pak, const char* name) {
    unload();
    const core::PakEntry* e = pak.find(name);
    if (!e || e->rawSize < sizeof(FntHeader)) {
        plat::log("font: missing %s", name);
        return false;
    }
    uint8_t* buf = static_cast<uint8_t*>(malloc(e->rawSize));
    if (!buf || !pak.read(*e, buf)) {
        free(buf);
        return false;
    }
    FntHeader h;
    memcpy(&h, buf, sizeof h);
    if (h.magic[0] != 'F' || h.magic[1] != 'N' || sizeof h + h.glyphCount * sizeof(Glyph) > e->rawSize) {
        free(buf);
        return false;
    }
    count_ = h.glyphCount;
    lineH_ = h.lineHeight;
    baseline_ = h.baseline;
    glyphs_ = static_cast<Glyph*>(malloc(sizeof(Glyph) * count_));
    memcpy(glyphs_, buf + sizeof h, sizeof(Glyph) * count_);
    free(buf);
    for (int i = 0; i < 128; ++i) ascii_[i] = -1;
    for (int i = 0; i < count_; ++i)
        if (glyphs_[i].cp < 128) ascii_[glyphs_[i].cp] = int16_t(i);
    pageCount_ = h.pageCount < kMaxPages ? h.pageCount : kMaxPages;
    for (int i = 0; i < pageCount_; ++i) {
        char tn[128];
        snprintf(tn, sizeof tn, "%s#%d", name, i);
        loadTexture(pak, tn, pages_[i]);
    }
    return true;
}

void Font::unload() {
    free(glyphs_);
    glyphs_ = nullptr;
    count_ = 0;
    for (int i = 0; i < pageCount_; ++i) freeTexture(pages_[i]);
    pageCount_ = 0;
}

const Glyph* Font::glyph(uint32_t cp) const {
    if (cp < 128) return ascii_[cp] >= 0 ? &glyphs_[ascii_[cp]] : nullptr;
    int lo = 0, hi = count_;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (glyphs_[mid].cp < cp) lo = mid + 1;
        else hi = mid;
    }
    return lo < count_ && glyphs_[lo].cp == cp ? &glyphs_[lo] : nullptr;
}

const Glyph* Font::lookup(uint32_t cp, const Font** owner) const {
    if (const Glyph* g = glyph(cp)) {
        *owner = this;
        return g;
    }
    return fallback_ && fallback_ != this && fallback_->valid() ? fallback_->lookup(cp, owner) : nullptr;
}

const Glyph* Font::find(uint32_t cp, const Font** owner) const {
    if (const Glyph* g = lookup(cp, owner)) return g;
    *owner = this;
    return glyph('?');
}

int Font::measure(const char* s) const {
    s = translated(s);
    int w = 0;
    while (*s && *s != '\n') {
        const Font* f;
        if (const Glyph* g = find(utf8Next(s), &f)) w += g->advance;
    }
    return w;
}

float Font::inkCenterY(const char* s, float cy) const {
    s = translated(s);
    int top = 1 << 20, bot = -(1 << 20);
    while (*s && *s != '\n') {
        const Font* f;
        const Glyph* g = find(utf8Next(s), &f);
        if (!g || g->h == 0 || g->w == 0) continue;
        int t = baseline_ - g->bearingY;
        if (t < top) top = t;
        if (t + g->h > bot) bot = t + g->h;
    }
    if (top > bot) return cy - float(lineH_) / 2;
    return floorf(cy - float(top + bot) / 2 + 0.5f);
}

int Font::draw(float x, float y, const char* s, uint32_t abgr) const {
    if (!valid()) return int(x);
    s = translated(s);
    plat::Sprite buf[kBuf];
    int n = 0, page = -1;
    const Font* pf = this;  // font of `page`
    const float x0 = x;
    auto flush = [&]() {
        if (n && page >= 0 && page < pf->pageCount_ && pf->pages_[page].valid())
            plat::drawSprites(pf->pages_[page].handle, buf, n, false);
        n = 0;
    };
    while (*s) {
        if (*s == '\n') {
            ++s;
            x = x0;
            y += lineH_;
            continue;
        }
        const Font* f;
        const Glyph* g = find(utf8Next(s), &f);
        if (!g) continue;
        if (g->w && g->h) {
            if (g->page != page || f != pf || n == kBuf) {
                flush();
                page = g->page;
                pf = f;
            }
            float gx = x + g->bearingX, gy = y + baseline_ - g->bearingY;
            buf[n++] = plat::Sprite{gx, gy, float(g->w), float(g->h), float(g->x), float(g->y),
                                    float(g->x + g->w), float(g->y + g->h), abgr};
        }
        x += g->advance;
    }
    flush();
    return int(x);
}

int Font::drawWrapped(float x, float y, int maxW, const char* s, uint32_t abgr, int skipLines, int maxLines,
                      bool measureOnly) const {
    // Greedy wrap on spaces (and before Chinese / Japanese characters); words longer than maxW are
    // placed on their own line.
    // Lines before skipLines and after skipLines+maxLines are counted but not drawn.
    s = translated(s);
    char line[512];
    int lines = 0;
    while (*s) {
        int len = 0, lastSpace = -1, lastCjk = -1, w = 0;
        const char* p = s;
        while (*p && *p != '\n') {
            const char* q = p;
            uint32_t cp = utf8Next(q);
            const Font* f;
            const Glyph* g = find(cp, &f);
            int adv = g ? g->advance : 0;
            if (len > 0 && cjkBreakBefore(cp)) lastCjk = len, lastSpace = -1;  // may break right here
            if (w + adv > maxW && (lastSpace >= 0 || lastCjk > 0)) break;
            if (cp == ' ') lastSpace = len, lastCjk = -1;
            if (len + (q - p) >= int(sizeof line) - 1) break;
            memcpy(line + len, p, size_t(q - p));
            len += int(q - p);
            w += adv;
            p = q;
        }
        if (*p && *p != '\n' && lastSpace >= 0) {
            len = lastSpace;
            p = s + lastSpace + 1;
        } else if (*p && *p != '\n' && lastCjk > 0) {
            len = lastCjk;  // break before that character, keeping it
            p = s + lastCjk;
        }
        line[len] = 0;
        if (!measureOnly && lines >= skipLines && lines < skipLines + maxLines) {
            draw(x, y, line, abgr);
            y += lineH_;
        }
        ++lines;
        s = (*p == '\n') ? p + 1 : p;
    }
    return lines;
}

}  // namespace gfx
