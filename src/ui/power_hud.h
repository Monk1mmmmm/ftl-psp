// Reactor + system power bars (bottom-left), PSP-native layout. Systems are powered through
// their rooms (hover room + Triangle/Square) or Select-held shortcuts; the hovered room's
// column is highlighted. Optional setting: columns are also targets (kind System).
#pragma once
#include <string>

#include "core/pak.h"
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

// Installed systems in the fixed HUD order: main systems (shields, engines, medbay, clone bay,
// oxygen, teleporter, cloaking, artillery, mind control, hacking, drones, weapons: the weapon
// column ends next to the weapon bar), then subsystems (pilot, sensors, doors, battery). The order
// doesn't depend on the blueprint's system list or on when a system was bought (UNVERIFIED as the
// original's exact order, docs/mechanics/power.md). Returns the count; `nMain` = main systems.
int hudSystemOrder(const game::Ship& ship, data::SystemId* out, int* nMain = nullptr);

class PowerHud {
public:
    void layout(const game::Ship& ship);  // recompute columns (call after ship change)
    void draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, const gfx::Font* font,
              int hoverSys) const;
    int top() const { return top_; }  // highest y used (for layout of other HUD parts)
    // Activation button art of cloaking / teleporter / hacking / mind control / battery (img/systemUI,
    // fixed names, generic button_default / button_charging for mind, battery and hacking's stripes);
    // checked against the PAK and logged as "sysart:". Missing art keeps the text readout.
    void scanArt(const core::Pak& pak);
    bool hasButtonArt(data::SystemId id) const;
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
    struct ButtonArt {
        std::string frame, iconOff, iconOn, stripesOff, stripesOn, iconOff2, iconOn2;  // PAK names, frame empty = no art
        int stripeTop = 0, stripeBot = 0, stripeDy = 0;
    };
    void drawButton(const game::SystemState& s, int x, int top, gfx::TextureCache& tc, gfx::QuadBatch& qb) const;
    ButtonArt art_[data::SYS_COUNT];
    int colW_ = 21;
    Col cols_[data::SYS_COUNT];
    int count_ = 0;
    int top_ = 0;
    int ftlX_ = 214, ftlY_ = 226;
    bool ftlBeside_ = true;
};

}  // namespace ui
