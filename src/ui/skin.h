// Shared look of the menu / store / ship / score screens: the original's UI art (img/storeUI,
// img/upgradeUI, img/optionsUI, img/scoreUI; converted at 0.5, drawn 1:1) plus procedural
// fallbacks in the same style (pale frame, dark hex panel, brown box, yellow selection).
#pragma once
#include <stdint.h>

#include <string>

#include "gfx/button_icons.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture_cache.h"

namespace data { class AnimDb; }

namespace ui {

// Palette of the original's windows.
namespace col {
constexpr uint32_t rgba(int r, int g, int b, int a = 255) {
    return uint32_t(a) << 24 | uint32_t(b * a / 255) << 16 | uint32_t(g * a / 255) << 8 | uint32_t(r * a / 255);
}
constexpr uint32_t kPale = rgba(230, 240, 228);      // window frame / tab fill
constexpr uint32_t kRim = rgba(196, 238, 240);       // light cyan glow edge
constexpr uint32_t kHeadText = rgba(38, 54, 58);     // dark teal heading text on the pale frame
constexpr uint32_t kDark = rgba(28, 26, 28, 250);    // hex panel fill
constexpr uint32_t kBrown = rgba(110, 94, 94, 245);  // item box fill (store_weapons_on)
constexpr uint32_t kBoxEdge = rgba(235, 240, 235);   // item box outline
constexpr uint32_t kSel = rgba(255, 216, 70);        // selection outline (yellow)
constexpr uint32_t kText = rgba(245, 245, 245);
constexpr uint32_t kDim = rgba(150, 150, 150);
constexpr uint32_t kRed = rgba(255, 110, 100);
constexpr uint32_t kGreen = rgba(120, 255, 120);
}  // namespace col

// Text that wraps to `total` lines but has room for only `room`: shown a page of `room` lines at a
// time, the next page every kPageSeconds, looping. Returns the lines to skip now (0 when it fits).
// The first page shows whenever this text appears (again).
constexpr float kPageSeconds = 3.5f;
int autoPageSkip(const std::string& s, int total, int room);

struct Skin {
    gfx::TextureCache* tc = nullptr;
    gfx::Font* head = nullptr;   // HL2: outlined headings / button labels ("CONTINUE", "ITEMS")
    gfx::Font* title = nullptr;  // JustinFont12Bold
    gfx::Font* body = nullptr;   // JustinFont10
    gfx::Font* small = nullptr;  // JustinFont8
    gfx::ButtonIcons* icons = nullptr;
    gfx::QuadBatch* qb = nullptr;  // flushed before every sprite draw (draw order)
    const data::AnimDb* anims = nullptr;  // crew sprites (set after construction)
    gfx::Font* wide = nullptr;  // c&cnew: wide-spaced caps like the "LOADING" art (store BUY / SELL tabs)

    bool ok() const { return tc && head && title && body && small && qb; }
    const gfx::Texture* tex(const char* name) const { return tc ? tc->get(name) : nullptr; }
    // Whole texture at its stored size (scale 1 = 1:1). Returns false if it is not in the PAK.
    bool art(const char* name, float x, float y, float scale = 1.0f, uint32_t tint = 0xFFFFFFFF) const;
    // Source rect in original-art pixels (1280x720 space of the art) to a screen rect.
    void artPart(const char* name, float u0, float v0, float u1, float v1, float x, float y, float w, float h,
                 uint32_t tint = 0xFFFFFFFF) const;
    // Horizontal 3-slice: caps of `cap` original px kept, the middle stretched to width w (height = art).
    void art3(const char* name, float cap, float x, float y, float w, uint32_t tint = 0xFFFFFFFF) const;
    // Horizontal 3-slice (caps of `cap` original px) over n row bands: band k is original rows
    // [rows[k], rows[k+1]) drawn hs[k] screen px tall (stretched or kept).
    void artBands(const char* name, float cap, float x, float y, float w, const float* rows, const float* hs, int n,
                  uint32_t tint = 0xFFFFFFFF) const;
    // 3x3 slice: caps of `cap` original px left/right kept; rows [s0, s1) (original px) stretched so
    // the art fills height h, the rest of the rows kept.
    void art9(const char* name, float cap, float s0, float s1, float x, float y, float w, float h,
              uint32_t tint = 0xFFFFFFFF) const;
    // Item art (weapon / drone frame; src in original-art px, srcW 0 = whole texture) cropped to its
    // visible pixels and centred in the box. turn: weapons (art points up) are laid flat pointing
    // right, as mounted on the player ship. Scale: largest integer <= maxScale that fits, else shrunk.
    void itemIcon(const char* name, int srcX, int srcY, int srcW, int srcH, float x, float y, float w, float h,
                  bool turn, float maxScale = 2.0f, uint32_t tint = 0xFFFFFFFF) const;

    // Pale window with cut corners and a glowing rim (window_base look); fill = inner colour.
    void window(int x, int y, int w, int h, uint32_t fill = col::kPale) const;
    // Dark hex panel (store_buy_main inner boxes).
    void panel(int x, int y, int w, int h) const;
    // Brown box with a light outline (store item boxes, crew cards); sel = yellow outline.
    void box(int x, int y, int w, int h, bool sel = false, bool dark = false) const;
    // Dark button with a pale rim and a centred HL2 label (escape_main / gameover buttons).
    // state: 0 normal, 1 selected (yellow), 2 disabled (grey).
    void button(int x, int y, int w, int h, const char* label, int state) const;
    // Folder tab (pale when active, grey when not); slant = right edge slopes out downwards.
    void tab(int x, int y, int w, int h, const char* label, bool active, bool selected = false) const;
    // Heading in the outlined font, dark on the pale frame.
    void heading(int x, int y, const char* s, uint32_t c = col::kHeadText) const;
    // Text centred in [x, x+w).
    void centred(const gfx::Font& f, int x, int y, int w, const char* s, uint32_t c) const;
    // Black tooltip with a white rim; first line = title. Placed inside the screen near (x,y).
    void tooltip(int x, int y, int w, const char* titleText, const char* text) const;
    // Horizontal slider (options volume): value 0..max.
    void slider(int x, int y, int w, int value, int max, bool sel) const;
    // Scrap icon (img/upgradeUI/details_scrap) + number; returns width.
    int price(int x, int y, int value, uint32_t c = col::kText) const;
    // Crew sprite (standing, facing down: <race>_walk_down frame 0; female humans use the female
    // sheet) with its top-left at x,y, scaled; returns the drawn size (0 if no art).
    int crew(const char* race, bool female, float x, float y, float scale = 1.0f) const;
    // Crew sprite (walk-down frame 0) cropped to its visible pixels and centred in the box.
    void crewIn(const char* race, bool female, float x, float y, float w, float h, float scale) const;
    // Skill icon (img/people/skill_<name>_white, tinted): level 0 white/dim, 1 green, 2 yellow.
    // skill = game::Skill index (pilot, engines, shields, weapons, repair, combat). Returns width.
    int skillIcon(int skill, int level, float x, float y, float scale = 1.0f) const;
};

}  // namespace ui
