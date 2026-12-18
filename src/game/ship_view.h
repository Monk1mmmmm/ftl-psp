// Static ship rendering: hull, floor, rooms, walls, doors, system rooms, crew.
// All positions in original 1280x720 pixel space; View maps them to screen.
#pragma once
#include <string>
#include <vector>

#include "data/anims.h"
#include "data/blueprints.h"
#include "data/ship_layout.h"
#include "game/ship_state.h"
#include "gfx/debug_text.h"
#include "gfx/texture_cache.h"
#include "ui/hybrid_input.h"

namespace data { class AnimDb; }

namespace game {

struct View {
    float ox = 0, oy = 0;  // screen position of world (0,0)
    float scale = 0.375f;  // screen px per world px
    float sx(float wx) const { return ox + wx * scale; }
    float sy(float wy) const { return oy + wy * scale; }
};

class ShipView {
public:
    bool load(const core::Pak& pak, const data::AnimDb& anims, const data::Blueprints& bps, const data::ShipBlueprint& bp,
              gfx::TextureCache& tc);

    // Weapon art follows the sim's weapon list (weapons bought / found during a run).
    void syncWeapons(const Ship& s);  // also the room art of systems bought since load
    void setRoomSystem(const data::ShipSystemDef& s);
    void setWeapons(const std::vector<const data::WeaponBlueprint*>& ws);

    // Debug/visual state until the sim drives these.
    // Bubble opacity (0 hidden); super = Zoltan / energy shield up (green instead of blue).
    void setShieldAlpha(float a, bool super = false) {
        shieldAlpha_ = a;
        shieldSuper_ = super;
    }
    void tick(float dt, const Ship& ship);  // door animation follows ship state

    // UI hooks (selection is view state, not sim state).
    void addTargets(const View& v, const Ship& ship, ui::TargetSet& ts) const;
    // Enemy ship: rooms only, as EnemyRoom targets.
    void addEnemyTargets(const View& v, ui::TargetSet& ts) const;
    void setSelected(int crew, bool sel) {
        if (crew < 0) return;
        if (crew >= int(selected_.size())) selected_.resize(size_t(crew) + 1, false);
        selected_[crew] = sel;
    }
    bool selected(int crew) const { return crew >= 0 && crew < int(selected_.size()) && selected_[crew]; }
    void clearSelection() { selected_.assign(selected_.size(), false); }
    void setHoverRoom(int roomId) { hoverRoom_ = roomId; }
    void setHoverDoor(int door) { hoverDoor_ = door; }


    // Ship-local world origin is the layout grid origin minus offsets (see docs/formats/ship-layout.md).
    void draw(const View& v, gfx::QuadBatch& qb, const Ship& ship) const;

    // World position of weapon mount i (hull-relative mount converted to view space), false if none.
    bool mountWorld(int i, float& wx, float& wy) const;
    // Barrel direction of mount i (unit vector, screen axes): rotated mounts point right, others up.
    bool mountDir(int i, float& dx, float& dy) const;
    // Screen rect of the art of weapon i (sim weapon order) as drawWeapons places it; false if not drawn.
    // rotated: the barrel points right (else up).
    bool weaponRect(const View& v, int i, float& x, float& y, float& w, float& h, bool& rotated) const;
    // Shield ellipse in world px (centre, semi-axes); false if the layout has none.
    void hullCenter(float& cx, float& cy) const;  // hull image centre, grid px
    bool shieldEllipse(float& cx, float& cy, float& a, float& b) const;
    // World center of a room.
    bool roomCenter(int roomId, float& wx, float& wy) const;

    // World-space bounding box of hull image (for framing).
    void bounds(float& x0, float& y0, float& x1, float& y1) const;
    // Ship grid px (sim coordinates) -> world.
    float gridToWorldX(float gx) const { return gridX() + gx; }
    float gridToWorldY(float gy) const { return gridY() + gy; }
    float worldToGridX(float wx) const { return wx - gridX(); }
    float worldToGridY(float wy) const { return wy - gridY(); }
    // Draw a sim-space texture (e.g. drones) centered at world point.
    void drawCentered(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint = 0xFFFFFFFF) const;

    const data::ShipLayout& layout() const { return layout_; }
    // Unpins every texture this view holds (they may be trimmed); load() does this first. The
    // view must be loaded again before it draws.
    void releaseTextures();
    const data::ShipBlueprint* blueprint() const { return bp_; }

private:
    struct RoomGfx {
        const gfx::Texture* interior = nullptr;
        const gfx::Texture* icon = nullptr;
        data::SystemId sys = data::SYS_NONE;
    };
    struct AnimRef {
        const gfx::Texture* tex = nullptr;
        int cols = 1, rows = 1, x = 0, y = 0, len = 1;
        float time = 1;
    };
    struct RaceGfx {
        std::string name;
        // [walk, type, shoot (melee), punch (doors / sabotage), fire (extinguisher), repair][Facing]
        AnimRef anim[6][4];
        AnimRef laser;       // crewLaser: the bolt crew fire at each other in melee
    };
    const RaceGfx* race(const std::string& name) const;

    struct WeaponGfx {
        const gfx::Texture* tex = nullptr;
        int cols = 1, rows = 1;
        data::WeaponAnim anim;
        data::Mount mount;
        int idx = 0;  // weapon index (= mount index); artillery gun k: -1 - k
        bool seen = false;        // render: shotsSeen holds the weapon's counter
        uint32_t shotsSeen = 0;   // render: WeaponState::shotsFired at the last tick
        float fireT = -1.0f;      // render: s since the last shot (fire frames from fireFrame), -1 = idle
    };
    static const WeaponState* weaponState(const WeaponGfx& g, const Ship& ship);
    void addWeaponGfx(const data::WeaponBlueprint* wb, int mount, int idx);
    // Screen sprite of weapon art g (shared by drawWeapons and weaponRect).
    plat::Sprite weaponSprite(const View& v, const WeaponGfx& g, uint32_t tint, int frame = 0) const;
    static int weaponFrame(const WeaponGfx& g, const Ship& ship);
    void tickWeapons(float dt, const Ship& ship);  // fire frames after a shot
    void drawWeapons(const View& v, const Ship& ship, uint32_t tint = 0xFFFFFFFF) const;
    void drawTileAnims(const View& v, const Ship& ship) const;

    float gridX() const { return float(layout_.xOffset * data::kTile); }
    float gridY() const { return float(layout_.yOffset * data::kTile); }
    void drawHull(const View& v, float wx, float wy, uint32_t tint = 0xFFFFFFFF) const;
    void drawTex(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint = 0xFFFFFFFF) const;

    const data::ShipBlueprint* bp_ = nullptr;
    data::ShipLayout layout_;
    const gfx::Texture* hull_ = nullptr;
    const gfx::Texture* floor_ = nullptr;
    const gfx::Texture* doorSheet_ = nullptr;
    const gfx::Texture* o2Stripes_[3] = {};  // low_o2_stripes 2x2, 2x1, 1x2
    const gfx::Texture* shields_ = nullptr;
    const gfx::Texture* cloak_ = nullptr;  // img/ship/<cloakImage|img>_cloak.png
    float cloakT_ = 0.0f;                  // cloak fade 0 (visible) .. 1 (fully cloaked)
    std::vector<WeaponGfx> weapons_;
    std::vector<const data::WeaponBlueprint*> artillery_;  // <artillery> systems' guns, systemList order
    std::vector<float> doorT_;     // per door, 0 closed .. 1 open (animated toward ship state)
    float shieldAlpha_ = 0.0f;
    bool shieldSuper_ = false;
    int hoverRoom_ = -1, hoverDoor_ = -1;
    std::vector<RoomGfx> roomGfx_;  // parallel to layout_.rooms
    mutable std::vector<RaceGfx> races_;  // lazily filled; vector growth is fine, only used during draw
    const data::AnimDb* anims_ = nullptr;
    gfx::TextureCache* tc_ = nullptr;
    // Textures kept across frames, pinned in tc_ (TextureCache::acquire) so trims keep them.
    mutable std::vector<const gfx::Texture*> held_;
    const gfx::Texture* hold(const char* path) const;
    std::vector<bool> selected_;
    float animClock_ = 0;
    const gfx::Texture* gibs_[data::kMaxGibs] = {};
    const gfx::Texture* smoke_ = nullptr;
    float destroyedT_ = 0;  // seconds since the hull reached 0 (gibs drift apart)
    void drawGibs(const View& v) const;
    // Zoltan death blast (animations.xml energy_death: 10 frames / 0.5 s) at the spot the crewman fell.
    struct DeathFx {
        float x, y, t;
        int room;  // hidden with the room when we have no sensor vision there
    };
    std::vector<DeathFx> deathFx_;
    // Crystal lockdown art, picked from the game data by name (pickLockdownArt, logged "lockdownart:"):
    // an animation (crystal shards growing) or a still image; lockT_ = seconds each room has been sealed.
    const data::Anim* lockAnim_ = nullptr;
    const data::AnimSheet* lockSheet_ = nullptr;
    const gfx::Texture* lockTex_ = nullptr;
    std::vector<float> lockT_;
    void pickLockdownArt(const core::Pak& pak);
    void drawLockdown(const View& v, const Ship& ship) const;
    std::vector<int> liveUid_;  // uids alive at the last tick

    std::vector<char> hidden_;  // per layout room index: no sensor vision (dark, crew/fires hidden)
    bool lifeforms_ = false;    // Slug telepathy: enemy crew show even in dark rooms
    bool hiddenRoom(int roomId) const;
    bool hiddenTile(const Ship& ship, int tx, int ty) const;

public:
    float destroyedTime() const { return destroyedT_; }
    float cloakFade() const { return cloakT_; }
    // Sensor vision (main.cpp computes the rule): one flag per layout room index; empty = all visible.
    void setHiddenRooms(const std::vector<char>& h) { hidden_ = h; }
    void setLifeforms(bool on) { lifeforms_ = on; }
};

}  // namespace game
