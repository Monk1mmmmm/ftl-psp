#include "game/battle.h"

#include <math.h>

namespace game {

namespace {
constexpr float kShotSpacing = 0.25f;  // s between shots of one volley (UNVERIFIED)
}

void Battle::start(Ship* player, Ship* enemy, uint64_t seed) {
    player_ = player;
    enemy_ = enemy;
    active_ = player && enemy;
    rng_ = core::Rng(seed, 77);
    proj_.clear();
    events_.clear();
    aiTimer_ = 0;
}

void Battle::fireReady(int side) {
    Ship* s = this->side(side);
    Ship* other = this->side(1 - side);
    if (s->destroyed() || other->destroyed()) return;
    auto& ws = s->weaponsMut();
    for (int i = 0; i < int(ws.size()); ++i) {
        WeaponState& w = ws[size_t(i)];
        if (w.shotsLeft > 0) continue;
        if (!w.powered || !w.charged() || w.targetRoom < 0) continue;
        if (w.bp->kind == data::WeaponType::Beam) continue;  // beams: TODO (M5 part 3)
        if (w.bp->missiles > 0 && !s->useMissiles(w.bp->missiles)) continue;
        w.shotsLeft = w.bp->shots > 0 ? w.bp->shots : 1;
        w.shotTimer = 0;
        w.charge = 0;
    }
}

void Battle::enemyAi(float dt) {
    // Simple AI: keep weapons powered in slot order and aimed at random system rooms.
    aiTimer_ -= dt;
    if (aiTimer_ > 0) return;
    aiTimer_ = 1.0f;
    auto& ws = enemy_->weaponsMut();
    for (int i = 0; i < int(ws.size()); ++i) {
        if (!ws[size_t(i)].powered) enemy_->setWeaponPowered(i, true);
        if (ws[size_t(i)].targetRoom < 0 || ws[size_t(i)].charge < 0.01f) ws[size_t(i)].targetRoom = player_->randomSystemRoom();
    }
}

void Battle::resolve(Projectile& p) {
    Ship* target = side(1 - p.fromSide);
    p.resolved = true;
    const data::WeaponBlueprint& w = *p.bp;
    bool bypassShields = w.kind == data::WeaponType::Missile || w.kind == data::WeaponType::Bomb;
    if (w.kind != data::WeaponType::Bomb && int(rng_.below(100)) < target->evasion()) {
        p.hit = false;
        p.missOffset = 120.0f;
        events_.push_back({Event::Miss, 1 - p.fromSide, p.targetRoom});
        return;
    }
    if (!bypassShields && target->shieldLayers() > 0) {
        target->popShield();
        if (w.ion > 0) target->popShield();  // ion: extra layer (simplified ion lock)
        p.hit = false;
        events_.push_back({Event::ShieldHit, 1 - p.fromSide, p.targetRoom});
        return;
    }
    p.hit = true;
    target->takeHit(p.targetRoom, w);
    events_.push_back({Event::HullHit, 1 - p.fromSide, p.targetRoom});
}

void Battle::tick(float dt) {
    if (!active_) return;
    enemyAi(dt);
    for (int side = 0; side < 2; ++side) {
        fireReady(side);
        auto& ws = this->side(side)->weaponsMut();
        for (int i = 0; i < int(ws.size()); ++i) {
            WeaponState& w = ws[size_t(i)];
            if (w.shotsLeft <= 0) continue;
            w.shotTimer -= dt;
            if (w.shotTimer > 0) continue;
            w.shotTimer = kShotSpacing;
            --w.shotsLeft;
            Projectile p;
            p.bp = w.bp;
            p.fromSide = side;
            p.weaponSlot = i;
            p.targetRoom = w.targetRoom;
            if (w.bp->kind == data::WeaponType::Bomb) {  // teleported straight into the room
                p.outTime = 0.0f;
                p.inTime = 0.3f;
            }
            proj_.push_back(p);
        }
    }
    for (Projectile& p : proj_) {
        p.t += dt;
        if (!p.resolved && p.t >= p.outTime + p.inTime) resolve(p);
    }
    // Drop finished projectiles (hits vanish; misses fly on for a moment).
    size_t k = 0;
    for (size_t i = 0; i < proj_.size(); ++i) {
        const Projectile& p = proj_[i];
        float end = p.outTime + p.inTime + (p.resolved && !p.hit && p.missOffset > 0 ? 0.5f : 0.0f);
        if (p.t < end || !p.resolved) proj_[k++] = p;
    }
    proj_.resize(k);
    if (player_->destroyed() || enemy_->destroyed()) {
        for (WeaponState& w : player_->weaponsMut()) w.shotsLeft = 0;
        for (WeaponState& w : enemy_->weaponsMut()) w.shotsLeft = 0;
    }
}

}  // namespace game
