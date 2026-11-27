// Static ship rendering: hull, floor, rooms, walls, doors, system rooms, crew.
// All positions in original 1280x720 pixel space; View maps them to screen.
#pragma once
#include <string>
#include <vector>

#include "data/anims.h"
#include "data/blueprints.h"
#include "data/ship_layout.h"
#include "gfx/debug_text.h"
#include "gfx/texture_cache.h"

namespace data { class AnimDb; }

namespace game {

struct View {
    float ox = 0, oy = 0;  // screen position of world (0,0)
    float scale = 0.375f;  // screen px per world px
    float sx(float wx) const { return ox + wx * scale; }
    float sy(float wy) const { return oy + wy * scale; }
};

struct CrewDraw {
    std::string race;
    int room;
    int slot;
};

class ShipView {
public:
    bool load(const core::Pak& pak, const data::AnimDb& anims, const data::Blueprints& bps, const data::ShipBlueprint& bp,
              gfx::TextureCache& tc);

    // Debug/visual state until the sim drives these.
    void setDoorOpen(float t) { doorOpen_ = t; }        // 0 closed .. 1 open (all doors)
    void setShieldAlpha(float a) { shieldAlpha_ = a; }  // 0 hidden

    // Ship-local world origin is the layout grid origin minus offsets (see docs/formats/ship-layout.md).
    void draw(const View& v, gfx::QuadBatch& qb, float timeSec) const;

    // World-space bounding box of hull image (for framing).
    void bounds(float& x0, float& y0, float& x1, float& y1) const;

    const data::ShipLayout& layout() const { return layout_; }
    const data::ShipBlueprint* blueprint() const { return bp_; }

private:
    struct RoomGfx {
        const gfx::Texture* interior = nullptr;
        const gfx::Texture* icon = nullptr;
        data::SystemId sys = data::SYS_NONE;
    };
    struct CrewGfx {
        const gfx::Texture* tex = nullptr;
        int cols = 1, rows = 1;
        int animX = 0, animY = 0, animLen = 1;
        float animTime = 1;
        float wx = 0, wy = 0;  // world center
    };

    struct WeaponGfx {
        const gfx::Texture* tex = nullptr;
        int cols = 1, rows = 1;
        data::WeaponAnim anim;
        data::Mount mount;
    };
    void drawWeapons(const View& v) const;

    float gridX() const { return float(layout_.xOffset * data::kTile); }
    float gridY() const { return float(layout_.yOffset * data::kTile); }
    void drawTex(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint = 0xFFFFFFFF) const;

    const data::ShipBlueprint* bp_ = nullptr;
    data::ShipLayout layout_;
    const gfx::Texture* hull_ = nullptr;
    const gfx::Texture* floor_ = nullptr;
    const gfx::Texture* doorSheet_ = nullptr;
    const gfx::Texture* shields_ = nullptr;
    std::vector<WeaponGfx> weapons_;
    float doorOpen_ = 0.0f, shieldAlpha_ = 0.0f;
    std::vector<RoomGfx> roomGfx_;  // parallel to layout_.rooms
    std::vector<CrewGfx> crew_;
};

}  // namespace game
