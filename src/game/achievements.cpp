#include "game/achievements.h"

#include <string.h>

#include "data/achievements.h"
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
    if (prof_) prof_->reachedSector(run.shipName, n);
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
    if (!enemy->automated() && !enemy->destroyed() && avgOxygen(*enemy) < 5.0f) give("ACH_SUFFOCATE");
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
}

void AchTracker::fightTick(Run& run, const Ship& player, const Ship& enemy, Battle& battle) {
    const Battle::SideStats& bs = battle.stats(0);
    if (bs.weaponShots > 0) run.stats.fired = true;
    if (bs.missileShots > 0) run.stats.usedMissiles = true;
    if (bs.teleports > 0) run.stats.teleported = true;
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
    for (int id : run.questUnlocks) prof_->questUnlock(id);
    run.questUnlocks.clear();
    // Crew losses (own crew on both ships).
    const int crew = ownCrew(player) + (enemy ? ownCrew(*enemy) : 0);
    if (lastCrew_ >= 0 && crew < lastCrew_) {
        run.stats.crewLost = true;
        crewLostFight_ = true;
    }
    lastCrew_ = crew;
    const bool fight = enemy && battle && battle->active();
    if (fight) {
        if (!inFight_ && battle->result() == Battle::Result::None) fightStart(player, *enemy);
        if (inFight_) {
            fightTick(run, player, *enemy, *battle);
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
