// Two-ship combat: weapon volleys, projectiles in flight, hit resolution, simple enemy AI.
// Tuning and assumptions: docs/mechanics/combat.md.
#pragma once
#include <vector>

#include "core/rng.h"
#include "game/ship_state.h"

namespace game {

struct Projectile {
    const data::WeaponBlueprint* bp = nullptr;
    int fromSide = 0;   // 0 player, 1 enemy (shooter)
    int weaponSlot = 0;
    int targetRoom = -1;
    float t = 0;        // seconds since launch
    float outTime = 0.5f, inTime = 0.6f;  // leave own ship, approach target
    bool resolved = false, hit = false;
    float missOffset = 0;  // grid px past the target when missed
};

class Battle {
public:
    void start(Ship* player, Ship* enemy, uint64_t seed);
    void stop() { active_ = false; }
    bool active() const { return active_; }
    void tick(float dt);

    Ship* side(int i) const { return i == 0 ? player_ : enemy_; }
    const std::vector<Projectile>& projectiles() const { return proj_; }

    // Events since the last call (for HUD flashes / sounds later).
    struct Event {
        enum Kind { ShieldHit, HullHit, Miss } kind;
        int side;  // ship that was targeted
        int room;
    };
    std::vector<Event>& events() { return events_; }

private:
    void fireReady(int side);
    void resolve(Projectile& p);
    void enemyAi(float dt);

    Ship* player_ = nullptr;
    Ship* enemy_ = nullptr;
    bool active_ = false;
    core::Rng rng_;
    std::vector<Projectile> proj_;
    std::vector<Event> events_;
    float aiTimer_ = 0;
};

}  // namespace game
