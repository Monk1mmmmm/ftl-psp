#include "game/battle.h"

#include <math.h>
#include <stdio.h>

#include "data/blueprints.h"
#include "platform/platform.h"

namespace game {

namespace {
// ALL UNVERIFIED approximations (docs/mechanics/combat.md).
constexpr float kShotSpacing = 0.25f;    // s between shots of one volley
constexpr float kBeamSweep = 1.0f;       // s for a beam to sweep its full length
constexpr float kBombTime = 0.8f;
constexpr float kHackFlight = 2.5f;
constexpr float kBoarderFlight = 2.0f;
constexpr float kDefenseLaserHit = 0.5f; // DEFENSE_2 chance to shoot down a laser
// Defense drones engage a shot this far (fraction of shieldF) into its approach leg, so the kill
// happens on screen near the ship instead of at the off-screen start of the leg.
constexpr float kDefenseEngage = 0.75f;
constexpr float kCombatDroneInterval = 30.0f;  // s = this / drone speed (speed 15 -> 2 s)
constexpr float kCloakFirePenalty = 1.0f;  // s per cloak level lost per weapon fired while cloaked (wiki "Cloaking": 20 %)
constexpr float kLockdownTime = 12.0f;  // s a lockdown bomb seals the room (wiki: same as the Crystal power)
constexpr float kDroneRebuild = 10.0f;  // s before a shot-down (still powered) drone relaunches
constexpr float kHackDuration[4] = {0, 4, 7, 10};
constexpr int T = data::kTile;

// Shield piercing: bombs teleport past shields; everything else (missiles too: their blueprints
// have sp 5, Crystal shards sp 1) passes when its sp covers every layer.
bool pierces(const data::WeaponBlueprint& w, int layers) {
    return w.kind == data::WeaponType::Bomb || w.sp >= layers;
}

bool ionOnly(const data::WeaponBlueprint& w) { return w.ion > 0 && w.damage <= 0; }

bool interceptable(const Projectile& p, const std::string& target) {
    if (p.kind == ProjKind::HackDrone || p.kind == ProjKind::BoarderDrone) return true;
    if (p.kind != ProjKind::Shot || !p.bp || p.bypass) return false;  // ASB shots can't be shot down
    if (target == "DRONES") return false;
    if (p.bp->kind == data::WeaponType::Bomb) return false;
    if (p.bp->kind == data::WeaponType::Missile || p.bp->droneTargetable) return true;
    return target == "LASERS" && (p.bp->kind == data::WeaponType::Laser || p.bp->kind == data::WeaponType::Burst);
}
}  // namespace

// Points a hit takes off a Zoltan super shield (wiki "Zoltan Shield"): its damage; ion weapons
// deal double. Beams deal double once per swipe (2 even without hull damage: anti-bio, fire,
// artillery). Drone beams are not doubled: 1, Beam Drone II 2. Bombs with no hull damage (Small,
// Breach, Fire, Lockdown, heal / repair) are stopped but take nothing, like boarding drones (user
// decision); the Ion Bomb counts as ion. Other weapons at least 1. Chain boost adds before doubling.
int Battle::superShieldHit(const data::WeaponBlueprint& w, int boost, bool drone) {
    if (w.kind == data::WeaponType::Beam) {
        const int d = w.damage + boost > 0 ? w.damage + boost : 1;
        // DRONE_BEAM2 has damage 1 like DRONE_BEAM in the data, so it is told apart by name.
        return drone ? d * (w.name == "DRONE_BEAM2" ? 2 : 1) : d * 2;
    }
    const int d = ionOnly(w) ? 2 * (w.ion + boost) : w.damage + boost;
    if (d > 0) return d;
    if (w.kind == data::WeaponType::Bomb) return 0;
    return w.persDamage < 0 || w.sysDamage < 0 ? 0 : 1;
}

void Battle::start(Ship* player, Ship* enemy, uint64_t seed, const data::Blueprints* bps) {
    player_ = player;
    enemy_ = enemy;
    bps_ = bps;
    if (player && enemy) releaseMind();  // left over from an earlier fight
    if (player && enemy) {  // FTL Jammer: the enemy's FTL charges value (2) times slower
        enemy->setFtlJam(player->augValue("FTL_JAMMER", 2.0f));
        player->setFtlJam(enemy->augValue("FTL_JAMMER", 2.0f));
    }
    active_ = player && enemy;
    solo_ = false;
    result_ = Result::None;
    rng_ = core::Rng(seed, 77);
    proj_.clear();
    fake_.clear();
    fakeSeq_ = 0;
    ownBombs_.clear();
    events_.clear();
    shotSeq_ = 0;
    // Drones still powered from the last fight launch now, each for a drone part (else off).
    if (active_)
        for (int s = 0; s < 2; ++s) {
            Ship* sh = side(s);
            auto& ds = sh->dronesMut();
            for (int i = 0; i < int(ds.size()); ++i) {
                DroneState& d = ds[size_t(i)];
                if (!d.powered || d.deployed || d.bp->kind == data::DroneType::Boarder) continue;
                if (sh->useDronePart()) {
                    d.deployed = true;
                    d.timer = 0;
                    d.uses = 0;
                    d.room = d.at = -1;
                    d.travel = 0;
                    d.angle = float(i) * 2.1f;
                } else {
                    sh->setDronePowered(i, false);
                }
            }
        }
    stats_[0] = stats_[1] = SideStats{};
    aiTimer_[0] = aiTimer_[1] = 0;
    aiBoardWait_[0] = aiBoardWait_[1] = 0;
    hack_[0] = hack_[1] = Hack{};
    // Enemy cloak: ready at the start of the fight, "enemies will use their cloak immediately"; they
    // randomly fire freely while cloaked or hold fire, fixed for the fight (wiki "Cloaking").
    aiCloakHold_[0] = aiCloakHold_[1] = false;
    startCloak_[0] = startCloak_[1] = false;
    if (active_) {
        aiCloakHold_[1] = rng_.below(2) != 0;
        startCloak_[1] = true;
        if (SystemState* cl = enemy->systemMut(data::SYS_CLOAKING)) cl->charge = 1.0f;
        // Hacking needs a drone part per drone; bosses skip enemy generation and list none (UNVERIFIED: 2).
        if (enemy->system(data::SYS_HACKING) && enemy->droneParts() < 2) enemy->addDroneParts(2 - enemy->droneParts());
        std::string info;
        for (const SystemState& st : enemy->systems())
            if (st.id == data::SYS_CLOAKING || st.id == data::SYS_HACKING || st.id == data::SYS_MIND ||
                st.id == data::SYS_TELEPORTER || st.id == data::SYS_BATTERY || st.id == data::SYS_DRONES) {
                char b[32];
                snprintf(b, sizeof b, " %d:%d/%d", int(st.id), st.power, st.capacity);
                info += b;
            }
        plat::log("battle: enemy specials (id:power/level)%s, drone parts %d", info.c_str(), enemy->droneParts());
    }
    env_.clear();
    envTarget_.clear();
    surge_ = Surge::None;
    surgeDrones_.clear();
    surgeCount_ = 0;
    if (player) player->setIonStorm(false);
    if (enemy) enemy->setIonStorm(false);
    // Ship sides must be set before Ship::init (crew ownership); see Ship::setSide.
}

int Battle::crewAway(int s) const {
    const Ship* other = side(1 - s);
    int n = 0;
    for (int i = 0; i < other->crewCount(); ++i)
        n += other->crew(i).alive && other->crew(i).trueOwner() == s && !other->crew(i).traits.drone;
    return n;
}

// ---------------------------------------------------------------------------
// Firing

void Battle::fireReady(int s) {
    Ship* sh = side(s);
    auto& ws = sh->weaponsMut();
    for (int i = 0; i < int(ws.size()); ++i) {
        WeaponState& w = ws[size_t(i)];
        if (w.shotsLeft > 0) continue;
        const bool ready = w.charged() || (w.early && w.chargedLevels > 0);
        if (!w.powered || !ready || w.targetRoom < 0) continue;
        if (ai_[s] && aiCloakHold_[s] && sh->cloaked()) continue;  // AI holds fire while cloaked
        if (w.bp->missiles > 0) {  // Explosive Replicator: a chance to keep the missile
            if (sh->missiles() < w.bp->missiles) continue;
            if (!sh->augRoll("EXPLOSIVE_REPLICATOR", 0.5f)) sh->useMissiles(w.bp->missiles);
        }
        int volleys = w.bp->chargeLevels > 1 ? (w.chargedLevels > 0 ? w.chargedLevels : 1) : 1;
        w.shotsLeft = (w.bp->kind == data::WeaponType::Beam ? 1 : (w.bp->shots > 0 ? w.bp->shots : 1)) * volleys;
        w.shotTimer = 0;
        w.charge = 0;
        w.chargedLevels = 0;
        w.early = false;
        w.volleyRoom = w.targetRoom;
        w.volleyRoom2 = w.targetRoom2;
        w.volleyBeam = w.beam;
        w.volleyOwn = w.targetOwn;
        stats_[s].volley(i);
        // Firing a non-beam weapon while cloaked takes 20 % of the full cloak time off it
        // (1 / 2 / 3 s by level, wiki "Cloaking"); Stealth Weapons (CLOAK_FIRE) removes the penalty.
        if (sh->cloaked() && w.bp->kind != data::WeaponType::Beam && !sh->hasAugment("CLOAK_FIRE"))
            if (SystemState* cl = sh->systemMut(data::SYS_CLOAKING))  // 20 % of a full cloak (5 s / level)
                cl->active = fmaxf(0.0f, cl->active - kCloakFirePenalty * float(cl->power > 0 ? cl->power : 1));
        w.volleyBoost = w.bp->boostDamage * w.boost;
        if (w.bp->boostCount > 0 && w.boost < w.bp->boostCount) ++w.boost;
        if (!ai_[s] && !sh->autofire()) w.targetRoom = w.targetRoom2 = -1;  // manual: one volley per target
        if (!ai_[s] && !sh->autofire()) w.beam.set = false;
    }
    // Artillery fires by itself when charged, at a room of its own choosing (can't be aimed).
    for (WeaponState& a : sh->artilleryMut()) {
        if (a.shotsLeft > 0 || !a.powered || !a.charged()) continue;
        const int room = pickTarget(s, a.bp);
        if (room < 0) continue;
        stats_[s].volley(16 + int(&a - sh->artilleryMut().data()));
        a.volleyRoom = room;
        a.volleyRoom2 = a.bp->kind == data::WeaponType::Beam ? side(1 - s)->randomRoom() : -1;
        a.shotsLeft = a.bp->kind == data::WeaponType::Beam ? 1 : (a.bp->shots > 0 ? a.bp->shots : 1);
        a.shotTimer = 0;
        a.charge = 0;
    }
}

void Battle::spawnShot(int s, const data::WeaponBlueprint* bp, int room, int room2, int weaponSlot, int droneSlot,
                       const BeamLine* line) {
    Ship* target = side(1 - s);
    Projectile p;
    p.bp = bp;
    p.fromSide = s;
    p.weaponSlot = weaponSlot;
    p.droneSlot = droneSlot;
    p.targetRoom = room;
    if (!target->roomCenterPx(room, p.tx, p.ty)) return;
    if (droneSlot >= 0) {  // drone shots start next to the target ship
        p.outTime = 0;
        p.inTime = 0.4f;
    }
    if (bp->kind == data::WeaponType::Beam) {
        p.kind = ProjKind::Beam;
        // Beams have no flight: the beam appears and starts its sweep the tick the gun fires, with its
        // launch sound and fire frames (FTL beams are instant; a 1.1 s flight left the sound early).
        p.outTime = 0;
        p.inTime = 0;
        if (line && line->set) {  // aimed segment: exactly where the player drew it
            p.tx = line->x0;
            p.ty = line->y0;
            p.bx1 = line->x1;
            p.by1 = line->y1;
            proj_.push_back(p);
            return;
        }
        float ex, ey;
        if (room2 < 0 || room2 == room || !target->roomCenterPx(room2, ex, ey)) {
            float a = float(rng_.below(628)) / 100.0f;
            ex = p.tx + cosf(a);
            ey = p.ty + sinf(a);
        }
        float dx = ex - p.tx, dy = ey - p.ty, len = sqrtf(dx * dx + dy * dy);
        float L = float(bp->length > 0 ? bp->length : 45);
        if (len < 0.001f) {
            dx = 1;
            dy = 0;
            len = 1;
        }
        p.bx1 = p.tx + dx / len * L;
        p.by1 = p.ty + dy / len * L;
        proj_.push_back(p);
        return;
    }
    if (bp->kind == data::WeaponType::Bomb) {
        p.outTime = 0;
        p.inTime = kBombTime;
    }
    if (bp->kind == data::WeaponType::Burst && bp->burstProjectiles > 0) {
        // Flak: each real piece lands somewhere within `radius` of the aim point.
        float r = float(bp->radius > 0 ? bp->radius : 35);
        for (int k = 0; k < bp->burstProjectiles; ++k) {
            Projectile q = p;
            float a = float(rng_.below(628)) / 100.0f, d = r * sqrtf(float(rng_.below(10001)) / 10000.0f);  // uniform over the disc area
            q.tx = p.tx + cosf(a) * d;
            q.ty = p.ty + sinf(a) * d;
            q.targetRoom = target->roomAtPoint(q.tx, q.ty);
            q.inTime += 0.04f * float(k);
            setApproach(q);
            proj_.push_back(q);
        }
        // Fake pieces: same spread, own counter-hash RNG (rng_ and shotSeq_ stay untouched).
        const uint32_t keepSeq = shotSeq_;
        for (int k = 0; k < bp->fakeProjectiles; ++k) {
            Projectile q = p;
            q.fake = true;
            auto rnd = [&]() {
                uint32_t h = (++fakeSeq_ + uint32_t(s) * 40503u) * 2654435761u;
                h ^= h >> 15;
                h *= 2246822519u;
                h ^= h >> 13;
                return float(h % 10001u) / 10000.0f;
            };
            const float a = rnd() * 6.2831853f, d = r * sqrtf(rnd());
            q.tx = p.tx + cosf(a) * d;
            q.ty = p.ty + sinf(a) * d;
            q.targetRoom = target->roomAtPoint(q.tx, q.ty);
            q.inTime += 0.04f * float(k);
            setApproach(q);
            fake_.push_back(q);
        }
        shotSeq_ = keepSeq;
        return;
    }
    if (bp->kind != data::WeaponType::Bomb) setApproach(p);
    else bombRim(p);
    proj_.push_back(p);
}

// Shots re-enter the target's view from a random direction (render path) and are stopped by
// shields where that path crosses the shield ellipse (ShipLayout ELLIPSE: semi-axes + offset
// from the room-bounds centre). The angle comes from a counter hash and does not consume rng_.
// UNVERIFIED: the original's angle range and approach speed.
void Battle::setApproach(Projectile& p) {
    p.hx = p.tx;
    p.hy = p.ty;
    if (p.droneSlot >= 0 && p.kind == ProjKind::Shot) return;  // drone shots start next to the target (own render path)
    uint32_t h = (++shotSeq_ + uint32_t(p.fromSide) * 7919u) * 2654435761u;
    h ^= h >> 15;
    p.inAngle = float(h % 6283u) / 1000.0f;
    const data::ShipLayout& L = side(1 - p.fromSide)->layout();
    const float ux = cosf(p.inAngle), uy = sinf(p.inAngle);
    float a = float(L.ellipseW), b = float(L.ellipseH);
    p.inDist = 2.0f * (a > b ? a : b) + 120.0f;
    if (a <= 0 || b <= 0) {
        p.inDist = 600.0f;
        return;
    }
    // Bubble is centred on the hull image (same as ShipView::hullCenter).
    const float cx = float(L.imgX) + float(L.imgW) * 0.5f, cy = float(L.imgY) + float(L.imgH) * 0.5f;
    // Ray T + s*u against ((x-cx)/a)^2 + ((y-cy)/b)^2 = 1, positive root.
    const float px = (p.tx - cx) / a, py = (p.ty - cy) / b, vx = ux / a, vy = uy / b;
    const float A = vx * vx + vy * vy, B = 2 * (px * vx + py * vy), C = px * px + py * py - 1;
    const float disc = B * B - 4 * A * C;
    if (A <= 0 || disc < 0) return;
    const float s = (-B + sqrtf(disc)) / (2 * A);
    if (s <= 0 || s >= p.inDist) return;  // aim point outside the bubble: no crossing on the way in
    p.shieldF = 1.0f - s / p.inDist;
    p.hx = p.tx + ux * s;
    p.hy = p.ty + uy * s;
}

// Bombs teleport straight into the room, but a Zoltan shield catches them at the bubble (wiki
// "Zoltan Shield", Shield Bypass aside): (hx, hy) = where the line from the bubble centre through
// the target room meets the ellipse. The bomb is shown there while the shield is up (main.cpp) and
// the shield flash happens there. No ellipse: the room itself.
void Battle::bombRim(Projectile& p) const {
    p.hx = p.tx;
    p.hy = p.ty;
    const data::ShipLayout& L = side(1 - p.fromSide)->layout();
    const float a = float(L.ellipseW), b = float(L.ellipseH);
    if (a <= 0 || b <= 0) return;
    const float cx = float(L.imgX) + float(L.imgW) * 0.5f, cy = float(L.imgY) + float(L.imgH) * 0.5f;
    float ux = p.tx - cx, uy = p.ty - cy;
    float q = (ux / a) * (ux / a) + (uy / b) * (uy / b);
    if (q < 1e-6f) {
        ux = 0;
        uy = -b;
        q = 1;
    }
    const float s = 1.0f / sqrtf(q);
    p.hx = cx + ux * s;
    p.hy = cy + uy * s;
}

bool Battle::shieldStops(const Projectile& p) const {
    if (p.kind != ProjKind::Shot || !p.bp || p.targetRoom < 0 || p.bypass) return false;
    const Ship* target = side(1 - p.fromSide);
    if (target->superShield() > 0 && !p.superPassed) return true;
    return target->shieldLayers() > 0 && !pierces(*p.bp, target->shieldLayers());
}

void Battle::spawnVolleyShots(int s, float dt) {
    auto& ws = side(s)->weaponsMut();
    for (int i = 0; i < int(ws.size()); ++i) {
        WeaponState& w = ws[size_t(i)];
        if (w.shotsLeft <= 0) continue;
        w.shotTimer -= dt;
        if (w.shotTimer > 0) continue;
        w.shotTimer = kShotSpacing;
        --w.shotsLeft;
        ++w.shotsFired;
        SideStats& st = stats_[s];
        ++st.weaponShots;
        if (w.bp->missiles > 0 || w.bp->kind == data::WeaponType::Missile || w.bp->kind == data::WeaponType::Bomb)
            ++st.missileShots;
        if (w.bp->name.compare(0, 9, "ARTILLERY") == 0) ++st.artilleryShots;
        pushEvent(Event::Fired, s, -1, 0, 0, w.bp);
        if (w.shotsLeft == 0) side(s)->awardManner(data::SYS_WEAPONS, SK_WEAPONS);  // wiki: +1 per weapon fired (a burst counts once)
        if (w.volleyOwn) {
            OwnBomb b;
            b.side = s;
            b.room = w.volleyRoom;
            b.bp = w.bp;
            ownBombs_.push_back(b);
            continue;
        }
        const size_t n0 = proj_.size();
        spawnShot(s, w.bp, w.volleyRoom, w.volleyRoom2, i, -1, &w.volleyBeam);
        for (size_t k = n0; k < proj_.size(); ++k) proj_[k].boost = w.volleyBoost;
    }
    Ship* sh = side(s);
    for (WeaponState& a : sh->artilleryMut()) {
        if (a.shotsLeft <= 0) continue;
        a.shotTimer -= dt;
        if (a.shotTimer > 0) continue;
        a.shotTimer = kShotSpacing;
        --a.shotsLeft;
        ++a.shotsFired;
        ++stats_[s].weaponShots;
        ++stats_[s].artilleryShots;
        if (a.bp->kind == data::WeaponType::Missile) ++stats_[s].missileShots;
        pushEvent(Event::Fired, s, -1, 0, 0, a.bp);
        if (a.shotsLeft == 0) sh->awardManner(data::SYS_WEAPONS, SK_WEAPONS);
        const size_t n0 = proj_.size(), f0 = fake_.size();
        spawnShot(s, a.bp, a.volleyRoom, a.volleyRoom2, -1, -1);
        for (size_t k = n0; k < proj_.size(); ++k) proj_[k].artRoom = sh->systems()[size_t(a.sys)].room;
        for (size_t k = f0; k < fake_.size(); ++k) fake_[k].artRoom = sh->systems()[size_t(a.sys)].room;
    }
}

// ---------------------------------------------------------------------------
// Hit resolution

void Battle::resolve(Projectile& p) {
    Ship* target = side(1 - p.fromSide);
    const int ts = 1 - p.fromSide;
    p.resolved = true;
    if (p.destroyed) return;
    if (p.kind == ProjKind::HackDrone) {
        Hack& h = hack_[p.fromSide];
        h.inFlight = false;
        if (target->superShield() > 0) {  // bounces off Zoltan shield
            p.destroyed = true;
            h.room = -1;
            return;
        }
        h.attached = true;
        p.hit = true;
        return;
    }
    if (p.kind == ProjKind::BoarderDrone) {
        Ship* own = side(p.fromSide);
        if (p.droneSlot < 0 || p.droneSlot >= int(own->drones().size())) return;
        DroneState& d = own->dronesMut()[size_t(p.droneSlot)];
        if (target->superShield() > 0) {
            p.destroyed = true;
            d.deployed = false;
            own->setDronePowered(p.droneSlot, false);
            return;
        }
        target->breachRoom(p.targetRoom);
        Crew c;
        c.race = d.bp->name == "BOARDER_ION" ? "drone_boarder_ion" : "drone_boarder";
        c.traits = raceTraits(c.race);
        c.hp = c.traits.maxHp;
        c.owner = p.fromSide;
        c.uid = 900000 + p.fromSide * 1000 + p.droneSlot * 10 + int(rng_.below(10));
        c.droneSlot = p.droneSlot;
        if (target->addCrew(c, p.targetRoom) >= 0) d.crewUid = c.uid;
        p.hit = true;
        pushEvent(Event::Boarded, ts, p.targetRoom, p.tx, p.ty, nullptr);
        plat::log("battle: side %d boarding drone lands in room %d", p.fromSide, p.targetRoom);
        return;
    }
    const data::WeaponBlueprint& w = *p.bp;
    const bool bomb = w.kind == data::WeaponType::Bomb;
    if (p.targetRoom < 0) {  // flak piece outside any room
        p.hit = false;
        p.missOffset = 60.0f;
        pushEvent(Event::Miss, ts, -1, p.tx, p.ty, p.bp);
        return;
    }
    const bool rolls = !bomb && !p.sure && !p.superPassed;
    const bool dodged = rolls && int(rng_.below(100)) < target->evasion();
    if (rolls) {
        ++stats_[ts].evadeRolls;
        if (dodged) ++stats_[ts].evaded;
    }
    if (!bomb && !p.superPassed) {  // achievements: failed evasions in a row with max engines
        const SystemState* eng = target->system(data::SYS_ENGINES);
        const bool maxed = eng && eng->power >= target->systemMax(data::SYS_ENGINES);
        SideStats& st = stats_[ts];
        st.hitStreak = maxed && !dodged ? st.hitStreak + 1 : 0;
        if (st.hitStreak > st.maxHitStreak) st.maxHitStreak = st.hitStreak;
    }
    if (dodged) {
        if (!target->cloaked()) {  // wiki: +1 Piloting / Engines XP per dodged shot, not while cloaked
            target->awardManner(data::SYS_PILOT, SK_PILOT);
            target->awardManner(data::SYS_ENGINES, SK_ENGINES);
        }
        // Score screen "Piloted Evasions": the pilot at the console when a shot is dodged (UNVERIFIED).
        if (Crew* pc = target->mannerMut(data::SYS_PILOT))
            if (pc->trueOwner() == 0 && !pc->traits.drone) ++pc->evasions;
        p.hit = false;
        p.missOffset = 120.0f;
        pushEvent(Event::Miss, ts, p.targetRoom, p.tx, p.ty, &w);
        return;
    }
    if (target->superShield() > 0 && !p.superPassed && !p.bypass && !(bomb && side(p.fromSide)->hasAugment("ZOLTAN_BYPASS"))) {
        const bool resisted = ionOnly(w) && target->superShieldResistsIon();
        // Game bug (wiki "Zoltan Shield"): a resisted ion shot with no regular shield bubble up
        // goes through the super shield and hits the room.
        if (resisted && !bomb && target->shieldLayers() == 0) {
            p.superPassed = true;
            if (p.t < p.outTime + p.inTime) {  // met at the bubble: fly on, land on arrival
                p.resolved = false;
                return;
            }
        } else {
            if (!resisted)
                target->setSuperShield(target->superShield() - superShieldHit(w, p.boost, p.droneSlot >= 0),
                                       target->superShieldMax());
            p.hit = false;
            pushEvent(Event::ShieldHit, ts, p.targetRoom, p.hx, p.hy, &w);
            return;
        }
    }
    if (target->shieldLayers() > 0 && !p.bypass && !pierces(w, target->shieldLayers())) {
        target->popShield();
        if (w.ion <= 0) target->awardManner(data::SYS_SHIELDS, SK_SHIELDS);  // wiki: +1 per shot the shield takes (ion: none)
        if (w.ion > 0)
            if (const SystemState* sh = target->system(data::SYS_SHIELDS))
                if (!target->augRoll("ION_ARMOR", 0.5f)) target->ionize(sh->room, w.ion + p.boost);
        p.hit = false;
        pushEvent(Event::ShieldHit, ts, p.targetRoom, p.hx, p.hy, &w);
        return;
    }
    p.hit = true;
    const bool wasIntact = !target->destroyed();
    const int hullDmg = target->takeHit(p.targetRoom, w, -1, p.boost);
    const bool resisted = target->lastHitResisted();
    if (hullDmg > 0) crystalVengeance(ts);
    if (wasIntact && target->destroyed() && w.name == "CRYSTAL_SHARD_AUG") stats_[p.fromSide].shardKill = true;
    if (w.lockdown) {
        target->lockRoom(p.targetRoom, kLockdownTime);
        int n = 0;  // achievements: enemy crew (and crew drones) shut in
        for (int i = 0; i < target->crewCount(); ++i) {
            const Crew& c = target->crew(i);
            n += c.alive && c.hp > 0 && c.room == p.targetRoom && c.owner != p.fromSide;
        }
        if (n > stats_[p.fromSide].lockTrapped) stats_[p.fromSide].lockTrapped = n;
    }
    pushEvent(Event::HullHit, ts, p.targetRoom, p.tx, p.ty, &w, hullDmg, resisted);
}

void Battle::pushEvent(Event::Kind k, int side, int room, float gx, float gy, const data::WeaponBlueprint* bp, int amount,
                       bool resist) {
    Event e;
    e.kind = k;
    e.side = side;
    e.room = room;
    e.gx = gx;
    e.gy = gy;
    e.bp = bp;
    e.amount = amount;
    e.resist = resist;
    if (events_.size() < 64) events_.push_back(e);
}

void Battle::tickBeam(Projectile& p, float dt) {
    Ship* target = side(1 - p.fromSide);
    const data::WeaponBlueprint& w = *p.bp;
    float s0 = p.sweep;
    p.sweep = fminf(1.0f, p.sweep + dt / kBeamSweep);
    if (p.blocked) return;
    float len = sqrtf((p.bx1 - p.tx) * (p.bx1 - p.tx) + (p.by1 - p.ty) * (p.by1 - p.ty));
    int steps = int(len * (p.sweep - s0) / 3.0f) + 1;
    for (int k = 0; k <= steps; ++k) {
        float f = s0 + (p.sweep - s0) * float(k) / float(steps);
        float x = p.tx + (p.bx1 - p.tx) * f, y = p.ty + (p.by1 - p.ty) * f;
        int room = target->roomAtPoint(x, y);
        if (room < 0) continue;
        int idx = -1;
        for (int i = 0; i < target->layout().roomCount; ++i)
            if (target->layout().rooms[i].id == room) idx = i;
        if (idx < 0 || idx >= 64) continue;
        if ((p.roomsHit >> idx) & 1u) {
            // wiki "Fires": beams roll fireChance per tile they sweep (Fire Beam 80 % per tile).
            if (((p.roomsBurn >> idx) & 1u) && w.fireChance > 0) {
                int tk = target->tileKeyAt(x, y);
                if (tk >= 0 && tk != p.lastFireTile) {
                    p.lastFireTile = tk;
                    if (target->rng().below(10) < uint32_t(w.fireChance)) target->igniteAt(x, y);
                }
            }
            continue;
        }
        p.roomsHit |= uint64_t(1) << idx;
        // Zoltan shield: takes the swipe's damage once. If that breaks it, this room is spared and
        // the rest of the swipe goes on against the regular shields / hull.
        if (target->superShield() > 0) {
            if (!p.superHit) {
                p.superHit = true;
                target->setSuperShield(target->superShield() - superShieldHit(w, 0, p.droneSlot >= 0),
                                       target->superShieldMax());
                pushEvent(Event::ShieldHit, 1 - p.fromSide, room, x, y, &w);
                if (target->superShield() <= 0) continue;
            }
            p.blocked = true;
            return;
        }
        if (p.layersAtContact < 0) p.layersAtContact = target->shieldLayers();
        // sp cancels layers (Federation artillery beam: sp 5 = full damage through any shield).
        int layers = p.layersAtContact - w.sp;
        if (layers < 0) layers = 0;
        int eff = w.damage - layers;
        if (layers > 0 && eff <= 0) {  // fully blocked by shields
            p.blocked = true;
            pushEvent(Event::ShieldHit, 1 - p.fromSide, room, x, y, &w);
            return;
        }
        p.hit = true;
        // Achievements: crew of the other side this Anti-Bio shot takes from alive to dead.
        const bool bio = w.name == "BEAM_BIO";
        auto living = [&]() {
            int n = 0;
            for (int i = 0; i < target->crewCount(); ++i) {
                const Crew& c = target->crew(i);
                n += c.alive && c.hp > 0 && c.room == room && !c.traits.drone && c.trueOwner() != p.fromSide;
            }
            return n;
        };
        const int before = bio ? living() : 0;
        const int hullDmg = target->takeHit(room, w, eff > 0 ? eff : 0, 0, false);
        const bool resisted = target->lastHitResisted();
        if (hullDmg > 0) crystalVengeance(1 - p.fromSide);
        p.roomsBurn |= uint64_t(1) << idx;
        if (w.fireChance > 0) {  // first tile of this room
            p.lastFireTile = target->tileKeyAt(x, y);
            if (p.lastFireTile >= 0 && target->rng().below(10) < uint32_t(w.fireChance)) target->igniteAt(x, y);
        }
        if (bio) {
            p.bioKills += before - living();
            SideStats& st = stats_[p.fromSide];
            if (p.bioKills > st.bioBeamKills) st.bioBeamKills = p.bioKills;
        }
        pushEvent(Event::HullHit, 1 - p.fromSide, room, x, y, &w, hullDmg, resisted);
    }
}

// ---------------------------------------------------------------------------
// Drones

void Battle::tickDrones(int s, float dt) {
    Ship* own = side(s);
    Ship* other = side(1 - s);
    const SystemState* sys = own->system(data::SYS_DRONES);
    bool disabled = !sys || sys->hacked > 0;
    auto& ds = own->dronesMut();
    for (int i = 0; i < int(ds.size()); ++i) {
        DroneState& d = ds[size_t(i)];
        if (d.flash > 0) d.flash -= dt;
        if (d.powered && !d.deployed && !disabled && d.bp->kind != data::DroneType::Boarder) {
            // Shot down while powered: rebuilt and relaunched after kDroneRebuild s for a drone part.
            d.timer += dt;
            if (d.timer >= kDroneRebuild && own->useDronePart()) {
                d.deployed = true;
                d.timer = 0;
                d.angle = float(i) * 2.1f;
            }
            continue;
        }
        if (!d.deployed || !d.powered || disabled) continue;
        d.angle += dt * 0.6f;
        switch (d.bp->kind) {
            case data::DroneType::Combat: {
                if (other->cloaked()) break;
                d.timer += dt;
                float interval = d.bp->speed > 0 ? kCombatDroneInterval / d.bp->speed : 2.5f;
                if (d.timer < interval) break;
                d.timer = 0;
                const data::WeaponBlueprint* wb = bps_ ? bps_->weapon(d.bp->weapon.c_str()) : nullptr;
                if (!wb) break;
                int room = pickTarget(s, wb);
                spawnShot(s, wb, room, other->randomRoom(), -1, i);
                d.flash = 0.15f;
                break;
            }
            case data::DroneType::Defense: {
                if (other->hasAugment("DEFENSE_SCRAMBLER")) break;  // can't target anything
                d.timer -= dt;
                if (d.timer > 0) break;
                if (d.bp->target == "DRONES") {  // anti-drone: shoot an enemy space drone
                    for (DroneState& od : other->dronesMut()) {
                        const data::DroneType k = od.bp->kind;
                        if (od.deployed && od.powered &&
                            (k == data::DroneType::Combat || k == data::DroneType::Defense || k == data::DroneType::Shield)) {
                            od.deployed = false;
                            od.timer = 0;  // rebuild countdown
                            d.timer = d.bp->cooldown > 0.5f ? d.bp->cooldown : 0.5f;
                            d.flash = 0.2f;
                            break;
                        }
                    }
                    if (d.timer > 0) break;  // one target per shot
                }
                for (Projectile& p : proj_) {
                    if (p.fromSide == s || p.resolved || p.destroyed) continue;
                    const float engageF = (p.shieldF < 1.0f ? p.shieldF : 1.0f) * kDefenseEngage;
                    if (p.t < p.outTime + p.inTime * engageF) continue;  // not yet close enough
                    if (!interceptable(p, d.bp->target)) continue;
                    d.timer = d.bp->cooldown > 0.5f ? d.bp->cooldown : 0.5f;
                    d.flash = 0.2f;
                    bool laser = p.kind == ProjKind::Shot && p.bp && (p.bp->kind == data::WeaponType::Laser ||
                                                                      p.bp->kind == data::WeaponType::Burst);
                    if (laser && rng_.below(100) >= uint32_t(kDefenseLaserHit * 100)) break;  // missed
                    p.destroyed = true;
                    p.resolved = true;
                    if (p.kind == ProjKind::HackDrone) hack_[p.fromSide] = Hack{};
                    if (p.kind == ProjKind::BoarderDrone) {
                        Ship* shooter = side(p.fromSide);
                        if (p.droneSlot >= 0 && p.droneSlot < int(shooter->drones().size())) {
                            shooter->dronesMut()[size_t(p.droneSlot)].deployed = false;
                            shooter->setDronePowered(p.droneSlot, false);
                        }
                    }
                    // Where it is now on its approach (target grid px): the render shows the kill there.
                    const float f = p.inTime > 0 ? (p.t - p.outTime) / p.inTime : 1.0f;
                    const float dist = p.inDist * (1.0f - (f < 1.0f ? f : 1.0f));
                    pushEvent(Event::ShotDown, s, -1, p.tx + cosf(p.inAngle) * dist, p.ty + sinf(p.inAngle) * dist, p.bp);
                    plat::log("battle: side %d defense drone shoots down a projectile", s);
                    break;
                }
                break;
            }
            case data::DroneType::Boarder: {
                if (d.launched || other->destroyed()) break;
                d.launched = true;
                d.crewUid = 0;
                Projectile p;
                p.kind = ProjKind::BoarderDrone;
                p.fromSide = s;
                p.droneSlot = i;
                p.targetRoom = pickTarget(s, nullptr);
                other->roomCenterPx(p.targetRoom, p.tx, p.ty);
                p.outTime = kBoarderFlight * 0.4f;
                p.inTime = kBoarderFlight * 0.6f;
                setApproach(p);
                proj_.push_back(p);
                break;
            }
            default: break;  // internal drones tick in Ship
        }
    }
}

void Battle::tickBoarders(int s) {
    // Landed boarding drones: lost when their "crew" dies; depowering destroys them.
    Ship* own = side(s);
    Ship* other = side(1 - s);
    auto& ds = own->dronesMut();
    for (int i = 0; i < int(ds.size()); ++i) {
        DroneState& d = ds[size_t(i)];
        if (d.bp->kind != data::DroneType::Boarder || !d.launched || d.crewUid == 0) continue;
        int ci = -1;
        for (int k = 0; k < other->crewCount(); ++k)
            if (other->crew(k).uid == d.crewUid && other->crew(k).alive) ci = k;
        if (ci >= 0 && !d.powered) {
            other->crewMut(ci).hp = 0;
            ci = -1;
        }
        if (ci < 0) {
            d.crewUid = 0;
            d.launched = false;
            d.deployed = false;
            own->setDronePowered(i, false);
        }
    }
}

// ---------------------------------------------------------------------------
// Hacking / teleporter

bool Battle::launchHack(int s, int roomId) {
    Ship* own = side(s);
    Ship* other = side(1 - s);
    const SystemState* h = own->system(data::SYS_HACKING);
    if (!h || h->power <= 0 || hack_[s].inFlight || hack_[s].attached) return false;
    if (!other->systemInRoom(roomId)) return false;
    if (!own->useDronePart()) return false;
    Hack& hk = hack_[s];
    hk.room = roomId;
    hk.inFlight = true;
    Projectile p;
    p.kind = ProjKind::HackDrone;
    p.fromSide = s;
    p.targetRoom = roomId;
    other->roomCenterPx(roomId, p.tx, p.ty);
    p.outTime = kHackFlight * 0.4f;
    p.inTime = kHackFlight * 0.6f;
    setApproach(p);
    // The drone latches onto the room's wall on the side it flies in from (UNVERIFIED placement,
    // docs/mechanics/hacking.md): aim at where the approach ray leaves the room rect (kept a third
    // of a tile off the corners), legs perpendicular to that wall.
    hk.angle = p.inAngle;
    if (const data::Room* r = other->layout().room(roomId)) {
        const float ux = cosf(p.inAngle), uy = sinf(p.inAngle);
        const float hw = r->w * data::kTile * 0.5f, hh = r->h * data::kTile * 0.5f;
        const float sx = fabsf(ux) > 1e-4f ? hw / fabsf(ux) : 1e9f, sy = fabsf(uy) > 1e-4f ? hh / fabsf(uy) : 1e9f;
        const float m = data::kTile / 3.0f;
        auto clampf = [](float v, float lim) { return lim <= 0 ? 0.0f : v < -lim ? -lim : v > lim ? lim : v; };
        if (sx < sy) {  // left / right wall
            p.ty += clampf(uy * sx, hh - m);
            p.tx += ux > 0 ? hw : -hw;
            hk.angle = ux > 0 ? 0.0f : 3.14159265f;
        } else {        // top / bottom wall
            p.tx += clampf(ux * sy, hw - m);
            p.ty += uy > 0 ? hh : -hh;
            hk.angle = uy > 0 ? 1.57079633f : 4.71238898f;
        }
    }
    hk.x = p.tx;
    hk.y = p.ty;
    hk.t = 0;
    proj_.push_back(p);
    plat::log("battle: side %d launches hacking drone at room %d", s, roomId);
    return true;
}

bool Battle::hackPulse(int s) {
    Ship* own = side(s);
    Hack& hk = hack_[s];
    if (!hk.attached || !own->systemReady(data::SYS_HACKING)) return false;
    const SystemState* h = own->system(data::SYS_HACKING);
    Ship* other = side(1 - s);
    for (const SystemState& st : other->systems())
        if (st.room == hk.room) {
            SystemState* m = other->systemMut(st.id);
            int lvl = h->power > 3 ? 3 : h->power;
            m->hacked = kHackDuration[lvl];
            if (m->id == data::SYS_CLOAKING) m->active = 0;
        }
    if (own->hasAugment("HACKING_STUN"))  // everyone in the room stunned for the pulse
        other->stunRoom(hk.room, kHackDuration[h->power > 3 ? 3 : h->power]);
    SystemState* hm = own->systemMut(data::SYS_HACKING);
    hm->charge = 0;
    hm->active = kHackDuration[h->power > 3 ? 3 : h->power];
    plat::log("battle: side %d hack pulse on room %d", s, hk.room);
    return true;
}

int Battle::teleportSend(int s, int roomId) {
    Ship* own = side(s);
    Ship* other = side(1 - s);
    int tr = own->teleporterRoom();
    // Zoltan Shield Bypass: "crew/bomb teleportation ... work through Super Shields".
    if (tr < 0 || !own->systemReady(data::SYS_TELEPORTER)) return 0;
    if (other->superShield() > 0 && !own->hasAugment("ZOLTAN_BYPASS")) return 0;
    if (!other->layout().room(roomId)) return 0;
    int sent = 0;
    for (int i = own->crewCount() - 1; i >= 0; --i) {
        const Crew& c = own->crew(i);
        if (!c.alive || c.owner != s || c.room != tr || c.traits.drone || c.moving) continue;
        if (c.mind && s != 0) continue;  // only the player can teleport mind-controlled crew (wiki)
        Crew moved = own->removeCrew(i);
        if (own->hasAugment("TELEPORT_HEAL")) moved.hp = moved.traits.maxHp;
        if (other->addCrew(moved, roomId) >= 0) ++sent;
    }
    if (sent) {
        ++stats_[s].teleports;
        plat::log("battle: side %d teleports %d crew to room %d", s, sent, roomId);
        own->consumeCharge(data::SYS_TELEPORTER);
        pushEvent(Event::Boarded, 1 - s, roomId, 0, 0, nullptr);
    }
    return sent;
}

int Battle::teleportRecall(int s) {
    Ship* own = side(s);
    Ship* other = side(1 - s);
    int tr = own->teleporterRoom();
    if (tr < 0 || !own->systemReady(data::SYS_TELEPORTER)) return 0;
    int n = 0;
    for (int i = other->crewCount() - 1; i >= 0; --i) {
        const Crew& c = other->crew(i);
        if (!c.alive || c.owner != s || c.traits.drone) continue;
        if (c.mind && s != 0) continue;  // the enemy can't pull over crew it mind-controls (wiki)
        Crew back = other->removeCrew(i);
        if (own->hasAugment("TELEPORT_HEAL")) back.hp = back.traits.maxHp;
        if (own->addCrew(back, tr) >= 0) ++n;
    }
    if (n) own->consumeCharge(data::SYS_TELEPORTER);
    return n;
}

// ---------------------------------------------------------------------------
// AI

int Battle::pickTarget(int s, const data::WeaponBlueprint* bp) {
    Ship* t = side(1 - s);
    if (s == 1) {
        // Enemy ships aim by difficulty (FTL wiki "Piloting" / "Enemy Ships", from the game's AI):
        // Easy 4/5 random room, 1/5 random system; Normal 2/3 room, 1/3 system; Hard 1/2 room,
        // 1/4 system, 1/4 a "priority" system (below). Rolled out of 60.
        const auto& sys = t->systems();
        const uint32_t roll = rng_.below(60);
        const uint32_t roomCut = difficulty_ == 0 ? 48 : difficulty_ == 2 ? 30 : 40;
        const uint32_t sysCut = difficulty_ == 2 ? 45 : 60;
        if (roll < roomCut || sys.empty()) return t->randomRoom();
        if (roll >= sysCut) {
            int pool[data::SYS_COUNT], n = 0;
            float o2 = 0;
            const int rooms = t->layout().roomCount;
            for (int r = 0; r < rooms; ++r) o2 += t->roomOxygen(r);
            o2 = rooms > 0 ? o2 / float(rooms) : 100.0f;
            for (const SystemState& q : sys) {
                bool want = false;
                switch (q.id) {
                    case data::SYS_SHIELDS: case data::SYS_WEAPONS: case data::SYS_DRONES: want = q.power > 0; break;
                    case data::SYS_PILOT: case data::SYS_ENGINES: want = t->evasion() > 25; break;
                    case data::SYS_OXYGEN: want = o2 < 50.0f; break;
                    case data::SYS_TELEPORTER: want = crewAway(1 - s) > 0; break;  // its boarders on us
                    case data::SYS_CLOAKING: want = q.capacity > 0 && q.charge >= 1.0f; break;
                    case data::SYS_HACKING: want = hack_[1 - s].attached; break;
                    case data::SYS_DOORS: want = t->intruderCount() > 0; break;
                    default: break;
                }
                if (want && q.room >= 0 && n < data::SYS_COUNT) pool[n++] = q.room;
            }
            if (n > 0) return pool[rng_.below(uint32_t(n))];
        }
        return sys[rng_.below(uint32_t(sys.size()))].room;
    }
    // Player side (autoplay / tests): focus shields and weapons.
    const SystemState* sh = t->system(data::SYS_SHIELDS);
    const SystemState* wp = t->system(data::SYS_WEAPONS);
    uint32_t roll = rng_.below(100);
    if (bp && bp->ion > 0 && sh) return sh->room;
    bool heavy = bp && (bp->kind == data::WeaponType::Missile || bp->kind == data::WeaponType::Bomb);
    if (heavy) {
        if (roll < 40 && wp) return wp->room;
        if (roll < 70 && sh) return sh->room;
    } else if (bp) {
        if (roll < 50 && sh) return sh->room;
        if (roll < 70 && wp) return wp->room;
    }
    const auto& sys = t->systems();
    if (sys.empty()) return t->randomRoom();
    return sys[rng_.below(uint32_t(sys.size()))].room;
}

void Battle::aiCrew(int s) {
    Ship* sh = side(s);
    // Crystal crew (ours at home or boarding) seal a room they share with 2+ hostiles.
    for (int k = 0; k < 2; ++k) {
        Ship* at = side(k);
        for (int i = 0; i < at->crewCount(); ++i) {
            const Crew& c = at->crew(i);
            if (!c.alive || c.owner != s || c.mind || c.race != "crystal" || at->roomLockdown(c.room) > 0) continue;
            int foes = 0;
            for (int j = 0; j < at->crewCount(); ++j)
                foes += at->crew(j).alive && at->crew(j).owner != s && at->crew(j).room == c.room;
            if (foes >= 2) at->crystalLockdown(i);
        }
    }
    // 1) intruders: everyone not stunned (except one pilot) goes to the first intruder room.
    int intruderRoom = -1;
    for (int i = 0; i < sh->crewCount() && intruderRoom < 0; ++i)
        if (sh->crew(i).alive && sh->hostile(sh->crew(i))) intruderRoom = sh->crew(i).room;
    const SystemState* pilot = sh->system(data::SYS_PILOT);
    const SystemState* med = sh->system(data::SYS_MEDBAY);
    const bool boarding = sh->teleporterRoom() >= 0 && sh->nativeCount() >= 3 && crewAway(s) == 0;
    bool pilotKept = false;
    for (int i = 0; i < sh->crewCount(); ++i) {
        const Crew& c = sh->crew(i);
        if (!c.alive || sh->hostile(c) || c.traits.drone || c.stun > 0 || c.fighting || c.punching) continue;
        if (intruderRoom >= 0) {
            if (!pilotKept && pilot && c.room == pilot->room && c.manning) {
                pilotKept = true;
                continue;
            }
            if (c.room != intruderRoom && !c.moving) {
                int st = c.stationRoom;
                sh->moveCrew(i, intruderRoom);
                sh->crewMut(i).stationRoom = st;  // go back to the station after the fight
            }
            continue;
        }
        if (c.hp < c.traits.maxHp * 0.35f && med && med->power > 0) {
            if (c.room != med->room && !c.moving) {
                int st = c.stationRoom;
                sh->moveCrew(i, med->room);
                sh->crewMut(i).stationRoom = st;  // keep station for later
            }
            continue;
        }
        if (med && c.room == med->room && c.hp < c.traits.maxHp * 0.95f) continue;  // finish healing
        if (boarding && c.room == sh->teleporterRoom()) continue;               // waiting to board
        if (!c.moving && !c.working && c.stationRoom >= 0 && c.room != c.stationRoom) {
            int st = c.stationRoom;
            sh->moveCrew(i, st);
        }
    }
    if (intruderRoom >= 0) return;
    // 2) damaged systems with nobody in the room: send the closest idle non-pilot crew.
    for (const SystemState& st : sh->systems()) {
        if (st.damage <= 0) continue;
        bool someone = false;
        for (int i = 0; i < sh->crewCount(); ++i) someone |= sh->crew(i).alive && !sh->hostile(sh->crew(i)) && sh->crew(i).room == st.room;
        if (someone) continue;
        for (int i = 0; i < sh->crewCount(); ++i) {
            const Crew& c = sh->crew(i);
            if (!c.alive || sh->hostile(c) || c.traits.drone || c.moving || c.working || c.stun > 0) continue;
            if (pilot && c.room == pilot->room) continue;
            int st2 = c.stationRoom;
            if (sh->moveCrew(i, st.room)) sh->crewMut(i).stationRoom = st2;  // return after repairing
            break;
        }
    }
}

// Cloak (wiki "Cloaking": enemies cloak at the start of a fight; later when a volley is about to
// land). Runs every tick, not on the 0.5 s AI beat: a charged player weapon fires in the same tick.
void Battle::aiCloak(int s) {
    Ship* sh = side(s);
    if (!sh->systemReady(data::SYS_CLOAKING)) return;
    const Ship* other = side(1 - s);
    bool threat = startCloak_[s];
    for (const WeaponState& w : other->weapons()) threat |= w.powered && w.targetRoom >= 0 && w.chargeFrac() > 0.9f;
    for (const Projectile& p : proj_)  // shots already in flight at us (evasion is rolled on impact)
        threat |= p.fromSide != s && !p.resolved && p.kind == ProjKind::Shot && p.bp && p.bp->kind != data::WeaponType::Beam;
    if (threat && sh->activateCloak()) {
        startCloak_[s] = false;
        plat::log("battle: side %d cloaks", s);
    }
}

void Battle::ai(int s, float dt) {
    aiTimer_[s] -= dt;
    if (aiTimer_[s] > 0) return;
    aiTimer_[s] = 0.5f;
    Ship* sh = side(s);
    Ship* other = side(1 - s);
    // Power: shields and engines first, then weapons in slot order, then drones.
    while (sh->powerUp(data::SYS_SHIELDS)) {}
    // Repaired shields take their power back from the last weapons if the reactor is full.
    if (const SystemState* shs = sh->system(data::SYS_SHIELDS)) {
        int missing = shs->usable() - shs->power;
        for (int i = int(sh->weapons().size()) - 1; i >= 0 && missing > 0 && sh->reactorFree() < missing; --i)
            if (sh->weapons()[size_t(i)].powered) sh->setWeaponPowered(i, false);
        while (sh->powerUp(data::SYS_SHIELDS)) {}
    }
    for (int i = 0; i < int(sh->weapons().size()); ++i) {
        // Out of missiles: the weapon can't fire, its power is better spent elsewhere.
        if (sh->weapons()[size_t(i)].bp->missiles > sh->missiles()) {
            if (sh->weapons()[size_t(i)].powered) sh->setWeaponPowered(i, false);
            continue;
        }
        if (sh->weapons()[size_t(i)].powered || sh->setWeaponPowered(i, true)) continue;
        // Short on reactor: borrow from medbay (nobody hurt) and oxygen (air is fine), then retry.
        bool hurt = false;
        for (int k = 0; k < sh->crewCount(); ++k)
            hurt |= sh->crew(k).alive && !sh->hostile(sh->crew(k)) && sh->crew(k).hp < sh->crew(k).traits.maxHp * 0.8f;
        float o2 = 100;
        for (int r = 0; r < sh->layout().roomCount; ++r) o2 = fminf(o2, sh->roomOxygen(sh->layout().rooms[r].id));
        int need = sh->weapons()[size_t(i)].bp->power;
        while (sh->reactorFree() < need && !hurt && sh->powerDown(data::SYS_MEDBAY)) {}
        while (sh->reactorFree() < need && o2 > 60 && sh->powerDown(data::SYS_OXYGEN)) {}
        sh->setWeaponPowered(i, true);
    }
    while (sh->powerUp(data::SYS_ENGINES)) {}
    for (int i = 0; i < int(sh->drones().size()); ++i)
        if (!sh->drones()[size_t(i)].powered) sh->setDronePowered(i, true);
    static const data::SystemId kRest[] = {data::SYS_CLOAKING, data::SYS_TELEPORTER, data::SYS_HACKING,
                                           data::SYS_CLONEBAY, data::SYS_MIND};
    for (data::SystemId id : kRest)
        while (sh->powerUp(id)) {}
    // Oxygen / medbay back on when needed (weapons keep their power).
    {
        float o2 = 100;
        for (int r = 0; r < sh->layout().roomCount; ++r) o2 = fminf(o2, sh->roomOxygen(sh->layout().rooms[r].id));
        bool hurt = false;
        for (int k = 0; k < sh->crewCount(); ++k)
            hurt |= sh->crew(k).alive && !sh->hostile(sh->crew(k)) && sh->crew(k).hp < sh->crew(k).traits.maxHp * 0.8f;
        const SystemState* ox = sh->system(data::SYS_OXYGEN);
        if (ox && (ox->power == 0 || o2 < 60)) sh->powerUp(data::SYS_OXYGEN);
        // Air getting dangerous and no power for oxygen (full reactor, ion storm): weapons give way.
        if (ox && ox->power == 0 && ox->usable() > 0 && o2 < 35)
            for (int i = int(sh->weapons().size()) - 1; i >= 0 && ox->power == 0; --i)
                if (sh->weapons()[size_t(i)].powered) {
                    sh->setWeaponPowered(i, false);
                    sh->powerUp(data::SYS_OXYGEN);
                }
        if (ox && ox->power == 0 && ox->usable() > 0 && o2 < 35 && sh->powerDown(data::SYS_ENGINES))
            sh->powerUp(data::SYS_OXYGEN);  // then engines (ion storm: half reactor)
        const SystemState* md = sh->system(data::SYS_MEDBAY);
        if (md && (md->power == 0 || hurt)) sh->powerUp(data::SYS_MEDBAY);
    }
    // Targets.
    auto& ws = sh->weaponsMut();
    for (WeaponState& w : ws) {
        if (!w.powered) continue;
        if (w.bp->support()) {  // heal / repair bomb: own room with the most hurt crew / damage, else hold
            int best = -1;
            float score = 0;
            for (int r = 0; r < sh->layout().roomCount; ++r) {
                const int id = sh->layout().rooms[r].id;
                float v = 0;
                if (w.bp->persDamage < 0)
                    for (int k = 0; k < sh->crewCount(); ++k) {
                        const Crew& c = sh->crew(k);
                        if (c.alive && c.room == id && !sh->hostile(c)) v += c.traits.maxHp - c.hp;
                    }
                if (w.bp->sysDamage < 0)
                    if (const SystemState* q = sh->systemInRoom(id)) v += 40.0f * float(q->damage);
                if (v > score + 0.5f) {
                    score = v;
                    best = id;
                }
            }
            sh->setWeaponTarget(int(&w - ws.data()), score >= 30.0f ? best : -1, -1, true);
            continue;
        }
        bool sysGone = false;
        if (w.targetRoom >= 0)
            if (const SystemState* t = other->systemInRoom(w.targetRoom)) sysGone = t->damage >= t->capacity && w.bp->ion == 0;
        if (w.targetRoom < 0 || sysGone) {
            w.targetRoom = pickTarget(s, w.bp);
            w.targetRoom2 = w.bp->kind == data::WeaponType::Beam ? other->randomRoom() : -1;
            w.beam.set = false;
        }
    }
    // Hacking (wiki "Hacking": the enemy picks a system completely at random for each drone it
    // launches; no launch while a Zoltan shield is up or the target is cloaked), pulse when ready.
    if (sh->system(data::SYS_HACKING)) {
        if (!hack_[s].attached && !hack_[s].inFlight) {
            if (other->superShield() == 0 && !other->cloaked() && sh->droneParts() > 0 && !other->systems().empty()) {
                const auto& osys = other->systems();
                const SystemState& t = osys[rng_.below(uint32_t(osys.size()))];
                launchHack(s, t.room);
            }
        } else if (hack_[s].attached) {
            hackPulse(s);
        }
    }
    // Mind control as soon as it's ready (autoplay frees its own crew first).
    if (sh->systemReady(data::SYS_MIND) && !sh->automated()) {  // wiki: fails completely for automated ships
        int on = 0, room = -1;
        if (aiMindTarget(s, on, room)) mindControl(s, on, room);
    }
    // Boarding: send up to two crew when the teleporter is ready and we have enough crew.
    int tr = sh->teleporterRoom();
    if (tr >= 0 && sh->nativeCount() >= 3 && crewAway(s) == 0 &&
        (other->superShield() == 0 || sh->hasAugment("ZOLTAN_BYPASS"))) {
        int inRoom = 0, coming = 0;
        for (int i = 0; i < sh->crewCount(); ++i) {
            const Crew& c = sh->crew(i);
            if (!c.alive || sh->hostile(c)) continue;
            if (c.room == tr && !c.moving) ++inRoom;
            else if (c.moving && c.destX >= 0 && sh->roomAtPoint((c.destX + 0.5f) * T, (c.destY + 0.5f) * T) == tr) ++coming;
        }
        if (sh->systemReady(data::SYS_TELEPORTER)) {
            if (inRoom >= 2 || (inRoom >= 1 && coming == 0 && aiBoardWait_[s] > 6.0f)) {
                teleportSend(s, pickTarget(s, nullptr));
                aiBoardWait_[s] = 0;
            } else if (inRoom + coming < 2) {
                // Idle crew first, then station crew (never the pilot).
                const SystemState* pil = sh->system(data::SYS_PILOT);
                for (int pass = 0; pass < 2; ++pass)
                    for (int i = sh->crewCount() - 1; i >= 0 && inRoom + coming < 2; --i) {
                        const Crew& c = sh->crew(i);
                        if (!c.alive || sh->hostile(c) || c.traits.drone || c.moving || c.room == tr) continue;
                        if (c.manning != (pass == 1)) continue;
                        if (pil && c.room == pil->room) continue;
                        int st = c.stationRoom;
                        if (sh->moveCrew(i, tr)) {
                            sh->crewMut(i).stationRoom = st;
                            ++coming;
                        }
                    }
            }
            if (inRoom >= 1) aiBoardWait_[s] += 0.5f;
        }
    }
    // Recall boarders that are badly hurt (or when the enemy is about to explode).
    if (tr >= 0 && crewAway(s) > 0 && sh->systemReady(data::SYS_TELEPORTER)) {
        bool recall = other->hull() <= 2;
        for (int i = 0; i < other->crewCount(); ++i) {
            const Crew& c = other->crew(i);
            if (c.alive && c.owner == s && !c.traits.drone && c.hp < c.traits.maxHp * 0.35f) recall = true;
        }
        if (recall) {
            int n = teleportRecall(s);
            if (n) plat::log("battle: side %d recalls %d crew", s, n);
        }
    }
    if (sh->batteryBonus() == 0 && sh->reactorFree() <= 0) sh->activateBattery();
    aiCrew(s);
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Hazards (UNVERIFIED timings, docs/mechanics/hazards.md)

void Battle::setEnvironment(const std::string& env, const std::string& target) {
    env_ = env;
    envTarget_ = target;
    envTimer_ = 6.0f;
    asbLocked_ = asbFakeDone_ = false;
    if (env == "PDS") {
        // The shot is the game's own PDS_SHOT (3 damage, breach 100 %, art `pds`); the fallback keeps
        // hazard-only tests without blueprints working. Its art doubles as the fake pieces.
        const data::WeaponBlueprint* bp = bps_ ? bps_->weapon("PDS_SHOT") : nullptr;
        if (bp) {
            asbBp_ = *bp;
        } else {
            asbBp_ = data::WeaponBlueprint();
            asbBp_.name = "PDS_SHOT";
            asbBp_.kind = data::WeaponType::Laser;
            asbBp_.damage = 3;
            asbBp_.breachChance = 10;
            asbBp_.image = "pds";
            asbBp_.launchSounds = {"heavyLaser1", "heavyLaser2", "heavyLaser3"};
            asbBp_.hitShipSounds = {"hitHull1"};
            asbBp_.hitShieldSounds = {"hitShield1", "hitShield2", "hitShield3"};
            asbBp_.missSounds = {"miss"};
        }
        asbBp_.sp = 99;
        asbBp_.fireChance = 0;
        asbBp_.breachChance = 10;
        asbBp_.fakeImage = asbBp_.image;
        asbRng_ = core::Rng(uint64_t(rng_.below(1u << 30)) + 1, 79);
        asbTimer_ = 15.0f + float(rng_.below(51)) / 10.0f;  // warning 15-20 s after the battle starts (wiki "Anti-Ship Battery")
        asbAmbient_ = 1.0f + float(asbRng_.below(30)) / 10.0f;
    }
    bool storm = env == "storm";
    if (player_) player_->setIonStorm(storm);
    if (enemy_) enemy_->setIonStorm(storm);
}

// Hazard without a fight (wiki "Environmental Hazards": the hazard stays while you stay at the beacon,
// enemy or not). Only the player's ship exists; rocks / ASB shots fly at it.
void Battle::startHazard(Ship* player, uint64_t seed, const std::string& env, const std::string& target,
                         const data::Blueprints* bps) {
    stop();
    if (bps) bps_ = bps;
    player_ = player;
    enemy_ = nullptr;
    rng_ = core::Rng(seed, 78);
    solo_ = player != nullptr;
    setEnvironment(env, target);
}

void Battle::tickHazard(float dt) {
    if (!solo_ || !player_) return;
    tickEnvironment(dt);
    tickProjectiles(dt);
}

void Battle::tickEnvironment(float dt) {
    if (env_.empty() || env_ == "nebula" || env_ == "storm") return;
    if (env_ == "PDS") {
        tickAsb(dt);
        return;
    }
    envTimer_ -= dt;
    if (envTimer_ > 0) return;
    if (env_ == "asteroid") {
        // A rock flies at a random ship: blocked by shields, dodged by evasion.
        static data::WeaponBlueprint rock = [] {
            data::WeaponBlueprint w;
            w.name = "ASTEROID";
            w.kind = data::WeaponType::Laser;
            w.damage = 1;
            w.image = "asteroid_1";
            // No sounds in the game data for rocks: borrow the ordinary hull / shield / miss ones.
            w.hitShipSounds = {"hitHull1", "hitHull2", "hitHull3"};
            w.hitShieldSounds = {"hitShield1", "hitShield2", "hitShield3"};
            w.missSounds = {"miss"};
            return w;
        }();
        int s = solo_ ? 1 : rng_.below(100) < 65 ? 1 : 0;  // shooter side: mostly hits the player (only ship when alone)
        spawnShot(s, &rock, side(1 - s)->randomRoom(), -1, -1, -1);
        pushEvent(Event::Hazard, 1 - s, -1, 0, 0, &rock);
        if (!proj_.empty()) {
            proj_.back().outTime = 0;
            proj_.back().inTime = 1.2f;
        }
        envTimer_ = 4.0f + float(rng_.below(40)) / 10.0f;
    } else if (env_ == "sun") {
        // Solar flare: fires break out on both ships; 1-2 with any shield up (regular or Zoltan,
        // no extra for both), 3-6 without (wiki "Environmental Hazards").
        for (int s = 0; s < 2; ++s) {
            Ship* sh = side(s);
            if (!sh) continue;
            const bool up = sh->shieldLayers() > 0 || sh->superShield() > 0;
            const int n = up ? 1 + int(rng_.below(2)) : 3 + int(rng_.below(4));
            for (int k = 0; k < n; ++k) sh->startFire(sh->randomRoom());
        }
        pushEvent(Event::SolarFlare, -1, -1, 0, 0, nullptr);
        plat::log("battle: solar flare");
        envTimer_ = 25.0f + float(rng_.below(60)) / 10.0f;
    } else if (env_ == "pulsar") {
        // Ion pulse: ionizes a random system on both ships (shields hit like an ion shot).
        for (int s = 0; s < 2; ++s) {
            Ship* sh = side(s);
            if (!sh) continue;
            // A Zoltan shield takes the whole pulse (3-4 points, any 1 point is enough), unless
            // the ship has no Shields system (a game bug; wiki "Zoltan Shield").
            if (sh->superShield() > 0 && sh->system(data::SYS_SHIELDS)) {
                if (!sh->superShieldResistsIon())
                    sh->setSuperShield(sh->superShield() - (3 + int(rng_.below(2))), sh->superShieldMax());
                continue;
            }
            if (sh->shieldLayers() > 0) {
                sh->popShield();
                if (const SystemState* st = sh->system(data::SYS_SHIELDS)) sh->ionize(st->room, 1);
            } else {
                sh->ionize(sh->randomSystemRoom(), 2);
            }
        }
        pushEvent(Event::Pulsar, -1, -1, 0, 0, nullptr);
        plat::log("battle: pulsar pulse");
        envTimer_ = 18.0f + float(rng_.below(40)) / 10.0f;
    } else {
        envTimer_ = 1e9f;
    }
}

// Anti-ship battery (wiki "Anti-Ship Battery", docs/mechanics/asb.md). Cycle: idle 15-20 s, lock-on
// warning, real shot 5-10 s later, repeat. The real shot is 3 damage, always breaches, ignores every
// shield (Zoltan included) and can be evaded but not shot down. Cosmetic shots (the same art, same
// path) fly at the target all the time; one always leaves shortly before the real one.
void Battle::spawnAsb(int target, bool fake) {
    Ship* t = side(target);
    if (!t || t->destroyed()) return;
    const int rc = t->layout().roomCount;
    if (rc <= 0) return;
    constexpr float kFlight = 1.0f;
    if (fake) {
        Projectile p;
        p.bp = &asbBp_;
        p.fromSide = 1 - target;
        p.targetRoom = t->layout().rooms[asbRng_.below(uint32_t(rc))].id;
        if (!t->roomCenterPx(p.targetRoom, p.tx, p.ty)) return;
        p.outTime = 0;
        p.inTime = kFlight;
        p.fake = true;
        p.bypass = true;
        setApproach(p);
        fake_.push_back(p);
    } else {
        spawnShot(1 - target, &asbBp_, t->randomRoom(), -1, -1, -1);
        if (proj_.empty()) return;
        proj_.back().outTime = 0;
        proj_.back().inTime = kFlight;
        proj_.back().bypass = true;
    }
    pushEvent(Event::Hazard, target, -1, 0, 0, &asbBp_);
}

void Battle::tickAsb(float dt) {
    // Who gets shot: the player alone (also when nothing else exists), the enemy, or either.
    auto pick = [&]() { return solo_ || !enemy_ ? 0 : envTarget_ == "enemy" ? 1 : envTarget_ == "all" ? int(rng_.below(2)) : 0; };
    if (!asbLocked_) {
        asbAmbient_ -= dt;
        if (asbAmbient_ <= 0) {
            asbAmbient_ = 1.5f + float(asbRng_.below(35)) / 10.0f;
            spawnAsb(envTarget_ == "all" && enemy_ && !solo_ ? int(asbRng_.below(2)) : pick(), true);
        }
        asbTimer_ -= dt;
        if (asbTimer_ > 0) return;
        asbLocked_ = true;
        asbTarget_ = pick();
        asbTimer_ = 5.0f + float(rng_.below(51)) / 10.0f;
        // The fake that precedes the real shot leaves 0.1-3 s before it (never before the lock-on).
        float gap = 0.1f + float(rng_.below(30)) / 10.0f;
        if (gap > asbTimer_) gap = asbTimer_;
        asbFakeAt_ = asbTimer_ - gap;
        asbFakeDone_ = false;
        pushEvent(Event::AsbLock, asbTarget_, -1, 0, 0, nullptr);
        plat::log("battle: ASB locked on side %d, fires in %.1f s", asbTarget_, double(asbTimer_));
        return;
    }
    asbTimer_ -= dt;
    if (!asbFakeDone_ && asbTimer_ <= asbFakeAt_) {
        asbFakeDone_ = true;
        spawnAsb(asbTarget_, true);
    }
    if (asbTimer_ > 0) return;
    spawnAsb(asbTarget_, false);
    asbLocked_ = false;
    asbTimer_ = 15.0f + float(rng_.below(51)) / 10.0f;
}

// ---------------------------------------------------------------------------
// Mind control (FTL wiki "Mind Control"): 14 / 20 / 28 s by system level; level 2: +15 hp and +25 %
// fight damage, level 3: +30 hp and +100 %. Slugs are immune; a Zoltan shield blocks it unless the
// user has ZOLTAN_BYPASS. Level 1 is enough to free your own crew.

namespace {
constexpr float kMindTime[4] = {0, 14, 20, 28};
constexpr float kMindHp[4] = {0, 0, 15, 30};
constexpr float kMindFight[4] = {1, 1, 1.25f, 2.0f};
}  // namespace

void Battle::endMind(Crew& c) {
    if (!c.mind) return;
    c.owner = c.mindOwner;
    c.mind = false;
    c.traits.maxHp -= c.mindHp;
    if (c.hp > c.traits.maxHp) c.hp = c.traits.maxHp;
    if (c.mindFight > 0) c.traits.fightMul /= c.mindFight;
    c.mindHp = 0;
    c.mindFight = 1;
}

void Battle::releaseMind() {
    for (Ship* sh : {player_, enemy_})
        if (sh)
            for (int i = 0; i < sh->crewCount(); ++i) endMind(sh->crewMut(i));
}

Battle::MindResult Battle::mindControl(int s, int onShip, int roomId) {
    Ship* own = side(s);
    Ship* tgt = side(onShip);
    if (!own || !tgt) return MindResult::NotReady;
    SystemState* sys = own->systemMut(data::SYS_MIND);
    if (!sys || !own->systemReady(data::SYS_MIND)) return MindResult::NotReady;
    if (onShip != s && tgt->superShield() > 0 && !own->hasAugment("ZOLTAN_BYPASS")) return MindResult::Shielded;
    int pick[64], n = 0;
    for (int i = 0; i < tgt->crewCount() && n < 64; ++i) {
        const Crew& c = tgt->crew(i);
        if (!c.alive || c.room != roomId || c.traits.drone) continue;
        const bool freeOwn = s == 0 && c.mind && c.mindOwner == s && c.owner != s;  // enemies can't free (wiki)
        const bool enemy = c.trueOwner() != s && !(c.mind && c.owner == s) && c.race != "slug";
        if (freeOwn || enemy) pick[n++] = i;
    }
    if (n == 0) return MindResult::NoTarget;
    Crew& c = tgt->crewMut(pick[rng_.below(uint32_t(n))]);
    int level = sys->power > 3 ? 3 : sys->power;
    if (level < 1) level = 1;
    sys->charge = 0;
    if (c.mind && c.mindOwner == s) {  // free our own
        endMind(c);
        plat::log("battle: side %d frees its crewman from mind control", s);
        return MindResult::Freed;
    }
    sys->active = kMindTime[level];  // the system stays busy (no recharge) while it holds the target
    c.mindOwner = c.owner;
    c.owner = s;
    c.mind = true;
    c.mindHp = kMindHp[level];
    c.mindFight = kMindFight[level];
    c.traits.maxHp += c.mindHp;
    c.hp += c.mindHp;
    c.traits.fightMul *= c.mindFight;
    c.working = c.manning = false;
    plat::log("battle: side %d mind-controls a crewman on ship %d (level %d, %.0f s)", s, onShip, level, kMindTime[level]);
    return MindResult::Ok;
}

void Battle::tickMind() {
    // Control lasts while the controller's mind system is active (it stops early without power).
    for (Ship* sh : {player_, enemy_})
        for (int i = 0; i < sh->crewCount(); ++i) {
            Crew& c = sh->crewMut(i);
            if (!c.mind) continue;
            const SystemState* m = side(c.owner) ? side(c.owner)->system(data::SYS_MIND) : nullptr;
            if (!c.alive || !m || m->active <= 0) endMind(c);
        }
}

bool Battle::aiMindTarget(int s, int& onShip, int& room) {
    // Player autoplay frees its own controlled crew first (the enemy can't free, per the wiki).
    if (s == 0)
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < side(k)->crewCount(); ++i) {
                const Crew& c = side(k)->crew(i);
                if (c.alive && c.mind && c.mindOwner == s && c.owner != s) {
                    onShip = k;
                    room = c.room;
                    return true;
                }
            }
    // Else the other ship's room with the most enemy crew (the AI needs no vision).
    const Ship* other = side(1 - s);
    if (other->superShield() > 0 && !side(s)->hasAugment("ZOLTAN_BYPASS")) return false;
    int best = -1, bestN = 0;
    const data::ShipLayout& L = other->layout();
    for (int r = 0; r < L.roomCount; ++r) {
        int k = 0;
        for (int i = 0; i < other->crewCount(); ++i) {
            const Crew& c = other->crew(i);
            k += c.alive && c.room == L.rooms[r].id && !c.traits.drone && !c.mind && c.trueOwner() != s && c.race != "slug";
        }
        if (k > bestN) {
            bestN = k;
            best = L.rooms[r].id;
        }
    }
    onShip = 1 - s;
    room = best;
    return best >= 0;
}

// ---------------------------------------------------------------------------
// Rebel flagship power surge (FTL wiki "The Rebel Flagship"; Normal difficulty numbers)

namespace {
constexpr int kSurgeLasers = 7;  // all difficulties
constexpr int kSurgeDroneShots = 2;  // then the drone leaves
float surgeDelay(core::Rng& r) { return 20.0f + float(r.below(101)) / 10.0f; }  // 20-30 s
}  // namespace

Battle::Surge Battle::surgeForShip(const std::string& n) {
    if (n.compare(0, 6, "BOSS_2") == 0) return Surge::Drones;
    if (n.compare(0, 6, "BOSS_3") == 0) return Surge::Lasers;
    return Surge::None;
}

void Battle::setPowerSurge(Surge s) {
    surge_ = s;
    surgeCount_ = 0;
    surgeDrones_.clear();
    surgeTimer_ = surgeDelay(rng_);
    surgeBeams_ = int(rng_.below(uint32_t(surgeDroneCount() + 1)));  // random split, fixed for the fight (UNVERIFIED how)
    if (s == Surge::Lasers) {
        const data::WeaponBlueprint* h = bps_ ? bps_->weapon("LASER_HEAVY_1") : nullptr;
        if (h) {
            surgeLaser_ = *h;
        } else {
            surgeLaser_ = data::WeaponBlueprint{};
            surgeLaser_.name = "LASER_HEAVY_1";
            surgeLaser_.kind = data::WeaponType::Laser;
            surgeLaser_.image = "laser_heavy1";
        }
        surgeLaser_.damage = 1;  // wiki: heavy laser blueprint, hard-coded to 1 damage
        surgeLaser_.sysDamage = surgeLaser_.persDamage = 0;
    }
}

void Battle::tickSurge(float dt) {
    if (surge_ == Surge::None) return;
    const int s = 1;  // only the flagship surges
    Ship* own = side(s);
    Ship* other = side(1 - s);
    // Surge drones: approach, fire their two shots, leave. They don't need the drone system.
    for (size_t i = 0; i < surgeDrones_.size(); ++i) {
        DroneState& d = surgeDrones_[i];
        if (d.flash > 0) d.flash -= dt;
        if (!d.deployed) continue;
        d.angle += dt * 0.6f;
        d.timer += dt;
        const float interval = d.bp->speed > 0 ? kCombatDroneInterval / d.bp->speed : 2.0f;
        if (d.timer < interval) continue;
        d.timer = 0;
        if (++d.uses >= kSurgeDroneShots) d.deployed = false;
        if (other->cloaked()) continue;  // it lines up a shot anyway: counts as one of the two
        const data::WeaponBlueprint* wb = bps_ ? bps_->weapon(d.bp->weapon.c_str()) : nullptr;
        if (!wb) continue;
        spawnShot(s, wb, pickTarget(s, wb), other->randomRoom(), -1, kSurgeSlot + int(i));
        d.flash = 0.15f;
    }
    if (own->destroyed() || other->destroyed()) return;
    surgeTimer_ -= dt;
    if (surgeTimer_ > 0) return;
    surgeTimer_ = surgeDelay(rng_);
    const bool shield = surgeRestoresShield();
    ++surgeCount_;
    if (surge_ == Surge::Drones) {
        surgeDrones_.clear();
        const data::DroneBlueprint* cb = bps_ ? bps_->drone("COMBAT_1") : nullptr;
        const data::DroneBlueprint* bb = bps_ ? bps_->drone("COMBAT_BEAM") : nullptr;
        const int nDrones = surgeDroneCount();
        for (int k = 0; k < nDrones; ++k) {
            const data::DroneBlueprint* b = k < surgeBeams_ ? bb : cb;
            if (!b) b = cb ? cb : bb;
            if (!b) break;
            DroneState d;
            d.bp = b;
            d.powered = d.deployed = true;
            d.angle = float(k) * (6.2832f / float(nDrones)) + float(rng_.below(60)) / 100.0f;
            d.timer = -(0.6f + float(rng_.below(16)) / 10.0f);  // flying in
            surgeDrones_.push_back(d);
        }
        plat::log("battle: power surge, %d drones (%d beam)", int(surgeDrones_.size()), surgeBeams_);
    } else if (shield) {
        const int m = own->superShieldMax() > 0 ? own->superShieldMax() : 12;
        own->setSuperShield(m, m);
        plat::log("battle: power surge, Zoltan shield restored");
    } else {
        for (int k = 0; k < kSurgeLasers; ++k) {
            const size_t n0 = proj_.size();
            spawnShot(s, &surgeLaser_, pickTarget(s, &surgeLaser_), -1, -1, -1);
            const int from = own->randomRoom();  // render origin: spread over the hull (one volley)
            for (size_t j = n0; j < proj_.size(); ++j) proj_[j].artRoom = from;
        }
        plat::log("battle: power surge, %d lasers", kSurgeLasers);
    }
    pushEvent(Event::PowerSurge, s, -1, 0, 0, nullptr);
}

// Crystal Vengeance: each time the ship takes hull damage, a value (10 %) chance to fire a
// crystal shard back. Shard: 1 damage, pierces any shield, can't be dodged (wiki). Damage 1: wiki "Augmentations".
void Battle::crystalVengeance(int hitSide) {
    Ship* sh = side(hitSide);
    if (!sh->hasAugment("CRYSTAL_SHARDS") || !sh->augRoll("CRYSTAL_SHARDS", 0.1f)) return;
    static data::WeaponBlueprint shard;
    if (shard.name.empty()) {
        if (const data::WeaponBlueprint* base = bps_ ? bps_->weapon("CRYSTAL_BURST_1") : nullptr) shard = *base;
        shard.name = "CRYSTAL_SHARD_AUG";
        shard.kind = data::WeaponType::Missile;  // flies like a crystal; defense drones can shoot it
        shard.damage = 1;
        shard.shots = 1;
        shard.missiles = 0;
        shard.sp = 10;
        shard.boostCount = 0;
        shard.chargeLevels = 0;
    }
    const size_t n0 = proj_.size();
    spawnShot(hitSide, &shard, side(1 - hitSide)->randomRoom(), -1, -1, -1);
    for (size_t k = n0; k < proj_.size(); ++k) proj_[k].sure = true;
    ++stats_[hitSide].crystalShards;
}

// Crew that die aboard the other ship (or go down with it) go to their own clone bay: the
// "wristband" rule from the wiki. UNVERIFIED for the explosion case.
void Battle::handOverDead() {
    for (int s = 0; s < 2; ++s) {
        Ship* sh = side(s);
        const bool gone = sh->destroyed();
        for (int k = 0; k < sh->crewCount(); ++k) {
            Crew& c = sh->crewMut(k);
            if (c.trueOwner() == s || c.traits.drone || c.cloneSeen) continue;
            if (c.alive && !gone) continue;
            c.alive = false;
            c.hp = 0;
            c.cloneSeen = true;
            side(c.trueOwner())->queueClone(c);
        }
    }
}

void Battle::checkResult() {
    if (result_ != Result::None) return;
    handOverDead();
    if (player_->destroyed()) result_ = Result::PlayerDestroyed;
    else if (enemy_->destroyed()) result_ = Result::EnemyDestroyed;
    else if (player_->nativeCount() == 0 && crewAway(0) == 0) result_ = Result::PlayerCrewDead;
    else if (!enemy_->automated() && enemy_->nativeCount() == 0 && crewAway(1) == 0) {
        if (enemy_->aiTakeover()) {
            enemy_->setAutomated(true);
            plat::log("battle: enemy crew dead, its AI takes over");
        } else {
            result_ = Result::EnemyCrewDead;
        }
    }
    if (result_ != Result::None) {
        for (WeaponState& w : player_->weaponsMut()) w.shotsLeft = 0;
        for (WeaponState& w : enemy_->weaponsMut()) w.shotsLeft = 0;
        for (WeaponState& w : player_->artilleryMut()) w.shotsLeft = 0;
        for (WeaponState& w : enemy_->artilleryMut()) w.shotsLeft = 0;
        proj_.clear();
        fake_.clear();
        releaseMind();
        clearHacks();
    }
}

// Battle::tick stops once there is a result, so nothing else would detach the drones: the hacked
// room would stay locked (crew stuck at its doors, a Zoltan there giving no power) until the next fight.
void Battle::clearHacks() {
    hack_[0] = hack_[1] = Hack{};
    for (int s = 0; s < 2; ++s)
        if (Ship* sh = side(s)) sh->clearHacks();
}

void Battle::tickProjectiles(float dt) {
    for (Projectile& p : proj_) {
        p.t += dt;
        // Reaching the shield bubble: blocked there (resolve() rolls evasion first, as at the hull).
        if (!p.resolved && !p.shieldChecked && p.shieldF < 1.0f && p.t >= p.outTime + p.inTime * p.shieldF) {
            p.shieldChecked = true;
            if (shieldStops(p)) resolve(p);
        } else if (!p.resolved && p.shieldChecked && p.t < p.outTime + p.inTime && shieldStops(p)) {
            // Past the bubble while it was down, and a layer (or a Zoltan shield) came up before the
            // shot reached the hull: stopped at once where it is, so a shield that is up never lets a
            // shot land (UNVERIFIED: the original may only test at the bubble).
            const float f = p.inTime > 0 ? (p.t - p.outTime) / p.inTime : 1.0f;
            const float d = p.inDist * (1.0f - f);
            p.hx = p.tx + cosf(p.inAngle) * d;
            p.hy = p.ty + sinf(p.inAngle) * d;
            resolve(p);
        }
        if (!p.resolved && p.t >= p.outTime + p.inTime) {
            if (p.kind == ProjKind::Beam) {
                p.resolved = true;  // arrival; damage happens while sweeping
                if (side(1 - p.fromSide)->cloaked() && rng_.below(100) < 60) p.blocked = true;  // UNVERIFIED
            } else {
                resolve(p);
            }
        }
        if (p.kind == ProjKind::Beam && p.resolved && p.sweep < 1.0f) tickBeam(p, dt);
    }
    // Drop finished projectiles (hits vanish; misses fly on for a moment; beams after the sweep).
    size_t k = 0;
    for (size_t i = 0; i < proj_.size(); ++i) {
        const Projectile& p = proj_[i];
        bool keep;
        if (!p.resolved) keep = true;
        else if (p.kind == ProjKind::Beam) keep = p.sweep < 1.0f;
        else if (p.destroyed) keep = false;
        else keep = !p.hit && p.missOffset > 0 && p.t < p.outTime + p.inTime + 0.5f;
        if (keep) proj_[k++] = p;
    }
    proj_.resize(k);
    // Cosmetic pieces: fly in, stop at an up shield bubble or on arrival; those outside any room fly on.
    k = 0;
    for (size_t i = 0; i < fake_.size(); ++i) {
        Projectile& p = fake_[i];
        p.t += dt;
        const Ship* tg = side(1 - p.fromSide);
        const bool shielded = !p.bypass && (tg->superShield() > 0 || tg->shieldLayers() > 0);
        float end = p.outTime + p.inTime;
        if (shielded && p.shieldF < 1.0f) end = p.outTime + p.inTime * p.shieldF;
        else if (p.targetRoom < 0) end += 0.5f;
        if (p.t < end) fake_[k++] = p;
    }
    fake_.resize(k);
}

void Battle::tick(float dt) {
    if (!active_ || result_ != Result::None) return;
    player_->setChargePaused(enemy_->cloaked());
    enemy_->setChargePaused(player_->cloaked());
    // Boarders of a side a person plays wait for orders (docs/mechanics/crew.md "Boarders").
    enemy_->setHoldIntruders(!ai_[0]);
    player_->setHoldIntruders(!ai_[1]);
    for (int s = 0; s < 2; ++s)
        if (ai_[s]) {
            aiCloak(s);
            ai(s, dt);
        }
    tickEnvironment(dt);
    tickSurge(dt);
    tickMind();
    for (int s = 0; s < 2; ++s) {
        fireReady(s);
        spawnVolleyShots(s, dt);
        tickDrones(s, dt);
    }
    // Hacking drones lose their link if the hacking system is destroyed.
    for (int s = 0; s < 2; ++s) {
        const SystemState* h = side(s)->system(data::SYS_HACKING);
        if (hack_[s].attached && (!h || h->usable() <= 0)) hack_[s] = Hack{};
        if (hack_[s].attached) hack_[s].t += dt;
        for (const SystemState& st : side(1 - s)->systems()) {
            bool on = hack_[s].attached && st.room == hack_[s].room;
            if (st.hackAttached != on) side(1 - s)->systemMut(st.id)->hackAttached = on;
        }
    }
    for (size_t i = 0; i < ownBombs_.size();) {
        OwnBomb& b = ownBombs_[i];
        b.t += dt;
        if (b.t < kBombTime) {
            ++i;
            continue;
        }
        Ship* sh = side(b.side);
        float gx = 0, gy = 0;
        if (sh->roomCenterPx(b.room, gx, gy)) {
            const int hullDmg = sh->takeHit(b.room, *b.bp);
            if (b.bp->lockdown) sh->lockRoom(b.room, kLockdownTime);  // BOMB_LOCK: "Can target your own ship"
            pushEvent(Event::HullHit, b.side, b.room, gx, gy, b.bp, hullDmg, sh->lastHitResisted());
        }
        ownBombs_.erase(ownBombs_.begin() + long(i));
    }
    tickProjectiles(dt);
    for (int s = 0; s < 2; ++s) tickBoarders(s);
    checkResult();
}

}  // namespace game
