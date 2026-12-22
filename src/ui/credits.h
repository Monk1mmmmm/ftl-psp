// End credits: centred text scrolling up over the game's nebula backdrop. Content comes from the
// game's own data (data/text_misc.xml credit strings, data/credits.txt backer list), nothing is
// hardcoded. Layout and pace follow the original's victory/credits sequence (docs/mechanics/credits.md).
#pragma once
#include <string>
#include <vector>

#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture_cache.h"

namespace core { class Pak; }
namespace data { class TextDb; }

namespace ui {

class Credits {
public:
    gfx::Font* label = nullptr;  // small grey captions ("Created by:")
    gfx::Font* name = nullptr;   // bright names
    gfx::Font* big = nullptr;    // ship (enlarged) and crew names on the victory page

    // victory: first a still page, "Thanks to the valiant effort of: <ship> / And her successful crew: ...",
    // fading in and out; otherwise (main menu) only the credits. Rebuilds the layout and restarts.
    void start(const core::Pak& pak, const data::TextDb& text, bool victory, const std::string& shipName,
               const std::vector<std::string>& crew);
    // dt seconds; skip = the player holds the skip button (fast forward). Returns false when finished.
    bool update(float dt, bool fast);
    void draw(gfx::QuadBatch& qb, gfx::TextureCache& tc) const;
    void finish() { running_ = false; }
    bool running() const { return running_; }
    int lineCount() const { return int(lines_.size()); }
    float totalHeight() const { return total_; }

    static constexpr float kSpeed = 15.0f;  // px/s at 480x272: the whole roll takes ~5 min like the original (spacing is tighter here)
    static constexpr float kPageTime = 11.0f, kPageFade = 1.0f;  // s the victory page stays, incl. its fades (UNVERIFIED)
    static constexpr float kFast = 6.0f;    // fast-forward multiplier

private:
    enum Kind : uint8_t { Label, Name, Big, Small, Ship };
    struct Line {
        float y;       // from the start of the scroll
        float x;       // centre x
        Kind kind;
        std::string text;
    };
    void add(Kind k, const std::string& text, float x, float& y);
    void addWrapped(Kind k, const std::string& text, int maxW, float& y, float linePitch = 0);  // 0 = pitch(k)
    const gfx::Font* fontOf(Kind k) const;
    static float pitch(Kind k);
    static uint32_t colorOf(Kind k, float alpha);

    std::vector<Line> lines_;
    std::vector<Line> page_;  // victory page: y = screen position
    float pageT_ = 0;
    float total_ = 0, pos_ = 0;
    bool running_ = false;
};

}  // namespace ui
