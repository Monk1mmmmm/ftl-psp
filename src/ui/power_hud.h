// Reactor + system power bars (bottom-left), PSP-native layout. Systems are powered through
// their rooms (hover room + Triangle/Square) or Select-held shortcuts; the hovered room's
// column is highlighted. Optional setting: columns are also targets (kind System).
#pragma once
#include "game/ship_state.h"
#include "gfx/debug_text.h"
#include "gfx/texture_cache.h"
#include "ui/hybrid_input.h"

namespace ui {

class PowerHud {
public:
    void layout(const game::Ship& ship);  // recompute columns (call after ship change)
    void addTargets(TargetSet& ts) const;
    void draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, int hoverSys) const;
    int top() const { return top_; }  // highest y used (for layout of other HUD parts)

private:
    struct Col {
        data::SystemId id;
        int x;
    };
    Col cols_[data::SYS_COUNT];
    int count_ = 0;
    int top_ = 0;
};

}  // namespace ui
