// Reactor + system power bars (bottom-left), PSP-native layout. Systems are powered through
// their rooms (hover room + Triangle/Square) or Select-held shortcuts; the hovered room's
// column is highlighted. Optional setting: columns are also targets (kind System).
#pragma once
#include "game/ship_state.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture_cache.h"
#include "ui/hybrid_input.h"

namespace ui {

constexpr float kIonBarTime = 5.0f;  // s per ion bar; mirrors kIonTime in ship_state.cpp

// Ion timer from the original art (img/icons/locking): the segmented ring drains clockwise from
// 12 o'clock with `frac` (0..1 left on the current ion bar). `lock` adds the padlock on a dark
// disc; without it the ring can go around a system icon and leave it readable.
void drawIonBadge(gfx::TextureCache& tc, gfx::QuadBatch& qb, int cx, int cy, float frac, bool lock);

class PowerHud {
public:
    void layout(const game::Ship& ship);  // recompute columns (call after ship change)
    void addTargets(TargetSet& ts) const;
    void draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, const gfx::Font* font,
              int hoverSys) const;
    int top() const { return top_; }  // highest y used (for layout of other HUD parts)
    // FTL jump button slot (img/buttons/FTL/FTL_base.png at 0.5 = 49x28), set by layout(): between
    // the power columns and the weapon bar, or above the weapon bar if the columns need the room.
    // The pilot / engines pull-out (FTL_pullout.png at 0.5, flipped) sits above the button: kFtlPullH px.
    static constexpr int kFtlW = 49, kFtlH = 28, kFtlPullH = 24;
    int ftlX() const { return ftlX_; }
    int ftlY() const { return ftlY_; }
    bool ftlBeside() const { return ftlBeside_; }

private:
    struct Col {
        data::SystemId id;
        int x;
    };
    Col cols_[data::SYS_COUNT];
    int count_ = 0;
    int top_ = 0;
    int ftlX_ = 214, ftlY_ = 226;
    bool ftlBeside_ = true;
};

}  // namespace ui
