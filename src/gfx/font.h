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
    // Our own UI text in the player's language: every string drawn or measured is passed through `fn`
    // (an exact-match lookup of English labels, data::TextDb::ui) first. nullptr = as is.
    static void setTranslator(const char* (*fn)(const char*)) { translate_ = fn; }
    // Test hook (FTLPSP_TEXTCHECK=1): log, once per string, text drawn past the screen edges, characters no
    // font has, and (other languages) Latin text the translator left as it was.
    static void setChecks(bool on, bool untranslated) { checks_ = on; checkEnglish_ = untranslated; }
    static const char* translated(const char* s) { return translate_ && s && *s ? translate_(s) : s; }

    ~Font() { unload(); }
    bool load(const core::Pak& pak, const char* name);  // e.g. "fonts/JustinFont8.font"
    void unload();
    bool valid() const { return glyphs_ != nullptr; }

    int lineHeight() const { return lineH_; }
    int baseline() const { return baseline_; }
    const Glyph* glyph(uint32_t cp) const;
    // Glyphs this font lacks (Japanese / Chinese) come from `f`, drawn on the same baseline (language
    // switching: the game's CJK fonts, cut down by the converter). nullptr = none.
    void setFallback(const Font* f) { fallback_ = f; }
    const Font* fallback() const { return fallback_; }

    // Pixel width of UTF-8 text (single line, up to '\n').
    int measure(const char* s) const;
    // Line-box y that puts the visible ink of `s` (single line) centred on cy. The line box
    // has empty space above the glyphs, so centring by lineHeight() draws text too high.
    float inkCenterY(const char* s, float cy) const;
    // Draws UTF-8 text; (x,y) = top-left of the line box. Color premultiplied. Returns end x.
    // '\n' moves down one line. scale: whole-number enlargement (big pixels; measure() stays 1:1).
    int draw(float x, float y, const char* s, uint32_t abgr, int scale = 1) const;
    // Word-wrapped draw within maxW; returns the total number of lines. Only lines
    // [skipLines, skipLines+maxLines) are drawn (scrolling); measureOnly draws nothing.
    int drawWrapped(float x, float y, int maxW, const char* s, uint32_t abgr, int skipLines = 0, int maxLines = 1 << 20,
                    bool measureOnly = false) const;

private:
    // Glyph of cp here or along the fallback chain ('?' if none has it); *owner = the font that has it.
    const Glyph* find(uint32_t cp, const Font** owner) const;
    const Glyph* lookup(uint32_t cp, const Font** owner) const;  // nullptr if no font in the chain has it

    static const char* (*translate_)(const char*);
    static bool checks_, checkEnglish_;
    static void report(const char* what, const char* s, float x, float w);
    const Font* fallback_ = nullptr;
    Glyph* glyphs_ = nullptr;
    int count_ = 0;
    int16_t ascii_[128];
    int lineH_ = 0, baseline_ = 0;
    static constexpr int kMaxPages = 8;
    Texture pages_[kMaxPages];
    int pageCount_ = 0;
};

uint32_t utf8Next(const char*& s);
// Removes the last UTF-8 character (not just its last byte) of s; for "shorten until it fits" loops.
template <class S>
void utf8PopBack(S& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}
// Chinese / Japanese characters: lines may break before one without a space (font wrap, UI wrap).
bool cjkBreakBefore(uint32_t cp);

}  // namespace gfx
