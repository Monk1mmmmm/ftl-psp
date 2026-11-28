// Bitmap fonts converted from the game's .font files (1:1 pixel size).
// Format: docs/formats/font.md.
#pragma once
#include <stdint.h>

#include "core/pak.h"
#include "gfx/texture.h"

namespace gfx {

struct Glyph {
    uint32_t cp;
    uint16_t x, y;
    uint8_t w, h;
    int8_t bearingY, bearingX, advance;
    uint8_t page;
};
static_assert(sizeof(Glyph) == 16, "glyph layout");

class Font {
public:
    ~Font() { unload(); }
    bool load(const core::Pak& pak, const char* name);  // e.g. "fonts/JustinFont8.font"
    void unload();
    bool valid() const { return glyphs_ != nullptr; }

    int lineHeight() const { return lineH_; }
    int baseline() const { return baseline_; }
    const Glyph* glyph(uint32_t cp) const;

    // Pixel width of UTF-8 text (single line, up to '\n').
    int measure(const char* s) const;
    // Line-box y that puts the visible ink of `s` (single line) centred on cy. The line box
    // has empty space above the glyphs, so centring by lineHeight() draws text too high.
    float inkCenterY(const char* s, float cy) const;
    // Draws UTF-8 text; (x,y) = top-left of the line box. Color premultiplied. Returns end x.
    // '\n' moves down one line.
    int draw(float x, float y, const char* s, uint32_t abgr) const;
    // Word-wrapped draw within maxW; returns the total number of lines. Only lines
    // [skipLines, skipLines+maxLines) are drawn (scrolling); measureOnly draws nothing.
    int drawWrapped(float x, float y, int maxW, const char* s, uint32_t abgr, int skipLines = 0, int maxLines = 1 << 20,
                    bool measureOnly = false) const;

private:
    Glyph* glyphs_ = nullptr;
    int count_ = 0;
    int16_t ascii_[128];
    int lineH_ = 0, baseline_ = 0;
    static constexpr int kMaxPages = 4;
    Texture pages_[kMaxPages];
    int pageCount_ = 0;
};

uint32_t utf8Next(const char*& s);

}  // namespace gfx
