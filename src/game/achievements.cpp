#include "game/achievements.h"

#include <string.h>

#include "data/achievements.h"
#include "data/blueprints.h"
#include "game/profile.h"
#include "game/run.h"
#include "game/ship_state.h"

namespace game {

namespace {

// Own (side 0) living, non-drone crew; `aboard` counts those on that ship only.
int ownCrew(const Ship& s) {
    int n = 0;
    for (int i = 0; i < s.crewCount(); ++i) {
        const Crew& c = s.crew(i);
        n += c.alive && c.trueOwner() == 0 && !c.traits.drone;
    }
    return n;
}

bool allTilesBurning(const Ship& s) {
    const data::ShipLayout& L = s.layout();
    int tiles = 0;
    for (int i = 0; i < L.roomCount; ++i) {
        const data::Room& r = L.rooms[i];
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) {
                const TileState* t = s.tile(x, y);
                if (!t || t->fire <= 0) return false;
                ++tiles;
            }
    }
    return tiles > 0;
}

float avgOxygen(const Ship& s) {
    const data::ShipLayout& L = s.layout();
    if (L.roomCount == 0) return 100;
    float sum = 0;
    for (int i = 0; i < L.roomCount; ++i) sum += s.roomOxygen(L.rooms[i].id);
    return sum / float(L.roomCount);
}

}  // namespace

void AchTracker::reset() {
    lastScrap_ = -1;
    lastSector_ = 0;
    lastCrew_ = -1;
    pollT_ = 0;
    inFight_ = false;
    family_.clear();
}

void AchTracker::give(const char* id) {
    if (!prof_ || prof_->hasAchievement(id)) return;
    if (db_) {
        const data::AchievementDef* d = db_->find(id);
        if (!d) return;
        if (!d->ship.empty() && d->ship != family_) return;
    }
    prof_->award(id);
}

void AchTracker::onSector(Run& run, int n) {
    if (prof_) prof_->reachedSector(run.shipName, n, run.advanced);
    const RunStats& s = run.stats;
    if (n == 5) {
        give("ACH_SECTOR_5");
        if (!s.upgradedSystem && !s.upgradedReactor) give("ACH_NO_UPGRADES");
        if (!s.fired && !s.offensiveDrone && !s.teleported) give("ACH_PACIFIST");
        if (!s.storeRepair) give("ACH_NO_REPAIR");
        if (!s.upgradedReactor) give("ACH_ENERGY_MANPOWER");
        if (!s.upgradedWeapons) give("ACH_FED_UPGRADE");
    }
    if (n == 8) {
        give("ACH_SECTOR_8");
        if (!s.usedMissiles) give("ACH_NO_MISSILES");
        if (!s.usedDrones) give("ACH_NO_DRONES");
        if (!s.storeBought) give("ACH_NO_BUYING");
        if (!s.crewLost) give("ACH_NO_DEATH");
        if (!s.hazardJump) give("ACH_STEALTH_TACTICAL");
        if (!s.oxygenHigh) give("ACH_LANIUS_OXYGEN");
    }
}

void AchTracker::poll(Run& run, const Ship& player, const Ship* enemy) {
    RunStats& st = run.stats;
    // Kestrel
    {
        std::string races[16];
        int nr = 0;
        for (int i = 0; i < player.crewCount(); ++i) {
            const Crew& c = player.crew(i);
            if (!c.alive || c.trueOwner() != 0 || c.traits.drone) continue;
            bool seen = false;
            for (int k = 0; k < nr; ++k) seen |= races[k] == c.race;
            if (!seen && nr < 16) races[nr++] = c.race;
        }
        if (nr >= 6) give("ACH_UNITED_FEDERATION");
    }
    if (int(player.systems().size()) >= 11) give("ACH_FULL_ARSENAL");
    if (player.hull() == 1) st.hullAtOne = true;
    if (st.hullAtOne && player.hull() >= player.hullMax()) {
        give("ACH_TOUGH_SHIP");
        st.hullAtOne = false;
    }
    // Zoltan: power in systems (subsystems count their working bars).
    int power = 0;
    for (const SystemState& s : player.systems()) power += s.subsystem ? s.usable() : s.power;
    if (power >= 29) give("ACH_ENERGY_POWER");
    // Engi
    int drones = 0;
    for (const DroneState& d : player.drones()) {
        if (!d.deployed || !d.powered) continue;
        ++drones;
        st.usedDrones = true;
        if (d.bp->kind == data::DroneType::Combat || d.bp->kind == data::DroneType::Boarder) st.offensiveDrone = true;
    }
    if (drones >= 3) give("ACH_ROBOTIC");
    // Lanius
    if (run.scrap >= 600) give("ACH_LANIUS_SCRAP");
    const SystemState* hack = player.system(data::SYS_HACKING);
    const SystemState* mind = player.system(data::SYS_MIND);
    if (hack && hack->active > 0 && mind && mind->active > 0 && player.batteryBonus() > 0) give("ACH_LANIUS_ADVANCED");
    if (run.jumps >= 1 && avgOxygen(player) > 20.0f) st.oxygenHigh = true;
    // Slug / Federation / Mantis / Crystal counters
    if (st.nebulaJumps >= 30 && run.sector < 8) give("ACH_SLUG_NEBULA");
    if (st.blueChoices >= 4 && run.sector <= 5) give("ACH_FED_DIPLOMACY");
    if (st.crewKilledShips >= 20 && run.sector <= 6) give("ACH_MANTIS_CREW_DEAD");
    if (st.rockShipsDestroyed >= 10) give("ACH_CRYSTAL_CLASH");
    if (!enemy) return;
    int ioned = 0;
    for (const SystemState& s : enemy->systems()) ioned += s.ion > 0;
    if (ioned >= 4) give("ACH_IONED");
    if (allTilesBurning(*enemy)) give("ACH_BURNING");
    // Asphyxiation: the enemy must have had air to lose. Ships without an oxygen system (AUTO_*,
    // Lanius ships) sit at 0 % from the start and never count.
    if (!enemy->automated() && !enemy->destroyed() && enemy->system(data::SYS_OXYGEN) && avgOxygen(*enemy) < 5.0f)
        give("ACH_SUFFOCATE");
}

void AchTracker::fightStart(const Ship& player, const Ship& enemy) {
    inFight_ = true;
    zoltan_ = player.superShieldMax() > 0;
    zoltanBroken_ = tookHull_ = crewLostFight_ = enemyDefDrone_ = usedDroneFight_ = false;
    lastHull_ = player.hull();
    enemyCrew_ = enemy.nativeCount();
    enemyKilled_ = 0;
    cloaked_ = cloakFullHp_ = false;
    avoided_ = 0;
    preignite_ = player.hasAugment("WEAPON_PREIGNITE");
    seen_.clear();
    seen_.reserve(32);
    for (int i = 0; i < kDroneSlots; ++i) boarderUid_[i] = boarderKills_[i] = 0;
    fightT_ = 0;
    for (float& t : beamHit_) t = -1e9f;
}

const AchTracker::Seen* AchTracker::wasAlive(const Crew& c) const {
    for (const Seen& s : seen_)
        if (s.uid == c.uid && s.owner == c.trueOwner()) return &s;
    return nullptr;
}

// Whether `attacker` was hitting crew `victim` (who just died) this frame: like Ship::tickFights,
// it hits the first hostile in its room.
bool AchTracker::attacking(const Ship& s, const Crew& attacker, int victim) const {
    if (!attacker.alive || !attacker.fighting) return false;
    for (int i = 0; i < s.crewCount(); ++i) {
        const Crew& o = s.crew(i);
        if (o.owner != attacker.owner && o.room == attacker.room && (o.alive || wasAlive(o))) return i == victim;
    }
    return false;
}

void AchTracker::crewDeaths(const Ship& enemy) {
    for (int v = 0; v < enemy.crewCount(); ++v) {
        const Crew& dead = enemy.crew(v);
        if (dead.alive) continue;
        const Seen* before = wasAlive(dead);
        if (!before) continue;
        if (dead.trueOwner() == 0 && dead.droneSlot >= 0 && dead.droneSlot < kDroneSlots)
            boarderUid_[dead.droneSlot] = 0;  // that boarding drone is gone: its count with it
        if (dead.trueOwner() != 1 || dead.traits.drone) continue;
        const TileState* tile = enemy.tile(dead.tileX, dead.tileY);
        const bool burning = tile && tile->fire > 0 && !before->moving && dead.owner == 1;
        for (int a = 0; a < enemy.crewCount(); ++a) {
            const Crew& c = enemy.crew(a);
            if (c.owner != 0 || !attacking(enemy, c, v)) continue;
            if (!c.traits.drone) {
                if (burning) give("ACH_ROCK_FIRE");
            } else if (c.droneSlot >= 0 && c.droneSlot < kDroneSlots) {
                if (boarderUid_[c.droneSlot] != c.uid) {
                    boarderUid_[c.droneSlot] = c.uid;
                    boarderKills_[c.droneSlot] = 0;
                }
                if (++boarderKills_[c.droneSlot] >= 4) give("ACH_BOARDING_DRONE");
            }
        }
    }
    seen_.clear();
    for (int i = 0; i < enemy.crewCount(); ++i) {
        const Crew& c = enemy.crew(i);
        if (c.alive) seen_.push_back({c.uid, c.trueOwner(), c.moving});
    }
}

// "No Escape": 4 enemy crew (or crew drones; not mind-controlled ones: wiki) shut in a room our
// Crystal sealed. A recharge still within the lockdown time of its start means it sealed this room.
void AchTracker::lockdowns(const Ship& ship) {
    for (int i = 0; i < ship.crewCount(); ++i) {
        const Crew& c = ship.crew(i);
        if (!c.alive || c.owner != 0 || c.race != "crystal" || c.lockdownCd <= kCrystalRecharge - kCrystalLockTime ||
            ship.roomLockdown(c.room) <= 0)
            continue;
        int n = 0;
        for (int k = 0; k < ship.crewCount(); ++k) {
            const Crew& o = ship.crew(k);
            n += o.alive && o.owner == 1 && o.room == c.room;
        }
        if (n >= 4) give("ACH_CRYSTAL_LOCKDOWN");
    }
}

void AchTracker::beamRooms(float dt, const Ship& enemy, Battle& battle) {
    fightT_ += dt;
    const data::ShipLayout& L = enemy.layout();
    const int rooms = L.roomCount < 64 ? L.roomCount : 64;
    bool hit = false;
    for (const Battle::Event& e : battle.events()) {
        if (e.kind != Battle::Event::HullHit || e.side != 1 || !e.bp || e.bp->kind != data::WeaponType::Beam) continue;
        for (int i = 0; i < rooms; ++i)
            if (L.rooms[i].id == e.room) {
                beamHit_[i] = fightT_;
                hit = true;
            }
    }
    if (!hit) return;
    for (int i = 0; i < rooms; ++i)
        if (fightT_ - beamHit_[i] >= 5.0f) return;
    give("ACH_SLICE_DICE");
}

void AchTracker::fightTick(float dt, Run& run, const Ship& player, const Ship& enemy, Battle& battle) {
    const Battle::SideStats& bs = battle.stats(0);
    if (bs.weaponShots > 0) run.stats.fired = true;
    if (bs.missileShots > 0) run.stats.usedMissiles = true;
    if (bs.teleports > 0) run.stats.teleported = true;
    if (bs.maxHitStreak >= 5) give("ACH_BAD_DODGING");
    if (bs.bioBeamKills >= 3) give("ACH_SLUG_BIO");
    if (bs.lockTrapped >= 4) give("ACH_CRYSTAL_LOCKDOWN");
    crewDeaths(enemy);
    beamRooms(dt, enemy, battle);
    if (player.hull() < lastHull_) tookHull_ = true;
    lastHull_ = player.hull();
    if (zoltan_ && player.superShield() <= 0) zoltanBroken_ = true;
    for (const DroneState& d : enemy.drones())
        if (d.deployed && d.powered && d.bp->kind == data::DroneType::Defense) enemyDefDrone_ = true;
    for (const DroneState& d : player.drones())
        if (d.deployed && d.powered && d.bp->kind == data::DroneType::Combat) usedDroneFight_ = true;
    const int ec = enemy.nativeCount();
    if (ec < enemyCrew_) enemyKilled_ += enemyCrew_ - ec;
    enemyCrew_ = ec;
    if (enemyKilled_ >= 5 && !tookHull_ && !crewLostFight_) give("ACH_MANTIS_SLAUGHTER");
    // Stealth: one cloak = from activation until it wears off.
    const bool cl = player.cloaked();
    if (cl && !cloaked_) {
        cloakFullHp_ = enemy.hull() >= enemy.hullMax();
        avoided_ = 0;
    }
    cloaked_ = cl;
    if (cl)
        for (const Battle::Event& e : battle.events())
            if (e.kind == Battle::Event::Miss && e.side == 0 && e.bp) avoided_ += e.bp->damage > 0 ? e.bp->damage : 0;
    if (avoided_ >= 9) give("ACH_STEALTH_AVOID");
}

void AchTracker::fightEnd(Run& run, Battle::Result r, const Ship& player, const Ship& enemy, const Battle& battle,
                          const std::string& enemyBp) {
    using R = Battle::Result;
    inFight_ = false;
    if (r != R::EnemyDestroyed && r != R::EnemyCrewDead) return;
    if (prof_) prof_->shipDefeated();
    if (r == R::EnemyCrewDead) ++run.stats.crewKilledShips;
    if (enemyBp.find("ROCK") != std::string::npos) ++run.stats.rockShipsDestroyed;
    const int home = ownCrew(player), away = ownCrew(enemy);
    if (home == 0 && away > 0) give("ACH_INVADE_SHIP");
    const Battle::SideStats& bs = battle.stats(0);
    if (r == R::EnemyDestroyed) {
        // One volley: we fired, no weapon twice, the enemy's weapons never fired (drones / hazards may help).
        if (preignite_ && bs.weaponShots > 0 && !bs.refired && battle.stats(1).weaponShots == 0) give("ACH_ONE_VOLLEY");
        if (bs.shardKill) give("ACH_CRYSTAL_SHARD");
        if (zoltan_ && !zoltanBroken_) give("ACH_ENERGY_SHIELDS");
        if (cloaked_ && cloakFullHp_) give("ACH_STEALTH_DESTROY");
        if (bs.weaponShots == 0 && usedDroneFight_) give("ACH_ONLY_DRONES");
        if (enemyDefDrone_ && bs.weaponShots > 0 && bs.weaponShots == bs.missileShots) give("ACH_ROCK_MISSILES");
        if (bs.weaponShots > 0 && bs.weaponShots == bs.artilleryShots && !tookHull_) give("ACH_FED_PATIENCE");
    }
    if (r == R::EnemyCrewDead && home == 0 && away == 1) give("ACH_MANTIS_SURVIVOR");
}

void AchTracker::tick(float dt, Run& run, const Ship& player, const Ship* enemy, Battle* battle,
                      const std::string& enemyBp) {
    if (!prof_ || !run.active()) return;
    const int f = Profile::familyOf(run.shipName);
    family_ = f >= 0 ? Profile::family(f).base : "";
    // Lifetime scrap: count gains only.
    if (lastScrap_ >= 0 && run.scrap > lastScrap_) prof_->addScrap(run.scrap - lastScrap_);
    lastScrap_ = run.scrap;
    if (run.sector != lastSector_) {
        lastSector_ = run.sector;
        onSector(run, run.sector);
    }
    if (run.sectorName() == "CRYSTAL_HOME") give("ACH_ROCK_CRYSTAL");  // the secret sector
    for (int id : run.questUnlocks) prof_->questUnlock(id);
    run.questUnlocks.clear();
    // Crew losses (own crew on both ships).
    const int crew = ownCrew(player) + (enemy ? ownCrew(*enemy) : 0);
    if (lastCrew_ >= 0 && crew < lastCrew_) {
        run.stats.crewLost = true;
        crewLostFight_ = true;
    }
    lastCrew_ = crew;
    lockdowns(player);
    if (enemy) lockdowns(*enemy);
    const bool fight = enemy && battle && battle->active();
    if (fight) {
        if (!inFight_ && battle->result() == Battle::Result::None) fightStart(player, *enemy);
        if (inFight_) {
            fightTick(dt, run, player, *enemy, *battle);
            if (battle->result() != Battle::Result::None) fightEnd(run, battle->result(), player, *enemy, *battle, enemyBp);
        }
    } else {
        inFight_ = false;
    }
    pollT_ += dt;
    if (pollT_ >= 0.25f) {
        pollT_ = 0;
        poll(run, player, fight ? enemy : nullptr);
    }
}

}  // namespace game
