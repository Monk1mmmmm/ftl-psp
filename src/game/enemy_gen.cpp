#include "game/enemy_gen.h"

namespace game {

// Enemy scaling by sector and difficulty (docs/mechanics/difficulty.md). Model from the
// community write-up of the ship generator (r/ftlgame "Details on enemy ship generation",
// Nov 2021) [Analysis], hull from the FTL wiki "Enemy Ships" ranges [Wiki]:
// - effective sector E = sector, sector - 1 on Easy;
// - hull = blueprint hull - 1 + E (Rebel Fighter 10-17, Elite 14-21 on Normal; Easy 1 lower);
// - per system a level cap: blueprint min (power) -> max interpolated over sectors 1..9 at E,
//   rounded down (UNVERIFIED rounding; it reproduces the "Calculated FTL" Rebel Fighter example),
//   plus a random 0..bonus (enemyLevelBonusMax), capped at the blueprint max; all artillery
//   shares one roll;
// - optional systems installed with enemyOptionalChance, at their blueprint min level; an
//   optional weapons / drone control / teleporter (not artillery) takes 1 from the offensive
//   budget (Reddit write-up comments, via the user's FTL_progression.md);
// - systems start at the blueprint min; offensive / defensive / general budgets (enemyBudget)
//   add one bar at a time to a random eligible system below its cap; unspent offensive and
//   defensive bars (or a negative offensive budget after optional systems) roll into general.
//   Offensive = weapons, drone control, teleporter, artillery; defensive = shields, engines,
//   cloaking; hacking, mind control and the rest draw on general only;
// - weapons: at weapons level 3+ the first weapon costs at least 2 power; if no listed weapon
//   fits, a weapon override raises the system (up to the blueprint max) to the cheapest one;
// - drones: at drone level 4+ each drone costs less than the system's power;
// - crew = floor(interpolation count -> max over 1..9 at E) (the max is never reached);
// - Easy, sector 1: no Zoltan shield; Auto-Scouts have 5 hull.

namespace {
const char* const kRaces[] = {"human", "engi", "mantis", "rock", "energy", "slug", "crystal", "anaerobic"};

int clampSector(int s) { return s < 1 ? 1 : s > 8 ? 8 : s; }

int sysMax(const data::ShipSystemDef& s, int difficulty) {
    int m = s.maxPower > 0 ? s.maxPower : 8;
    const int cap = difficulty == 0 ? 9 : 10;
    m = m > cap ? cap : m;
    return m < s.power ? s.power : m;
}
}  // namespace

int progressionSector(int sector, int difficulty) {
    const int sp = difficulty == 0 ? sector - 1 : sector;
    return sp < 0 ? 0 : sp > 8 ? 8 : sp;
}

EnemyBudget enemyBudget(int sector, int difficulty) {
    // [sector-1][difficulty] = {offensive, defensive, general}, columns Easy / Normal / Hard,
    // already adjusted for the Easy sector delay (confirmed in the write-up's comments), so the
    // table is indexed by the real sector.
    static const int8_t kB[8][3][3] = {
        {{1, 1, 1}, {1, 2, 1}, {1, 2, 2}}, {{1, 2, 1}, {2, 3, 1}, {2, 3, 2}}, {{2, 3, 1}, {3, 4, 1}, {3, 4, 2}},
        {{3, 4, 1}, {4, 5, 2}, {4, 5, 3}}, {{4, 5, 2}, {5, 6, 2}, {5, 6, 3}}, {{5, 6, 2}, {6, 7, 2}, {6, 7, 3}},
        {{6, 7, 2}, {7, 8, 3}, {7, 8, 4}}, {{7, 8, 3}, {8, 9, 3}, {8, 9, 4}},
    };
    const int d = difficulty < 0 ? 0 : difficulty > 2 ? 2 : difficulty;
    const int8_t* b = kB[clampSector(sector) - 1][d];
    return EnemyBudget{b[0], b[1], b[2]};
}

bool enemySystemOffensive(data::SystemId id) {
    return id == data::SYS_WEAPONS || id == data::SYS_DRONES || id == data::SYS_TELEPORTER || id == data::SYS_ARTILLERY;
}

bool enemySystemDefensive(data::SystemId id) {
    return id == data::SYS_SHIELDS || id == data::SYS_ENGINES || id == data::SYS_CLOAKING;
}

int enemyLevelCapBase(int min, int max, int effSector) {
    if (max < min) max = min;
    if (effSector <= 1) return min;
    if (effSector > 9) effSector = 9;
    return min + (max - min) * (effSector - 1) / 8;
}

int enemyLevelBonusMax(int sector, int difficulty) {
    sector = clampSector(sector);
    if (difficulty == 0) return sector == 1 ? 0 : 1;
    return sector <= 2 ? 1 : 2;
}

int enemyOptionalChance(int sector, int difficulty) {
    int c = 20 + 10 * progressionSector(clampSector(sector), difficulty);
    if (difficulty == 0) c -= 10;
    if (difficulty == 2) c += 10;
    return c < 0 ? 0 : c > 100 ? 100 : c;
}

int enemyCrewCount(int count, int max, int effSector) {
    if (max <= count || effSector <= 1) return count;
    if (effSector > 9) effSector = 9;
    return count + (max - count) * (effSector - 1) / 8;
}

data::ShipBlueprint generateEnemy(const data::ShipBlueprint& src, const data::Blueprints& bps, int sector, core::Rng& rng,
                                  int difficulty) {
    data::ShipBlueprint b = src;
    sector = clampSector(sector);
    const int eff = progressionSector(sector, difficulty);

    // Hull.
    if (b.health > 0) b.health = b.health - 1 + eff;
    if (difficulty == 0 && sector == 1 && b.name.compare(0, 10, "AUTO_BASIC") == 0) b.health = 5;
    if (b.health < 1) b.health = 1;

    // Level caps (one roll per system, one shared by all artillery) and optional systems.
    const int bonusMax = enemyLevelBonusMax(sector, difficulty);
    const int optChance = enemyOptionalChance(sector, difficulty);
    std::vector<int> cap(b.systems.size());
    int artilleryBonus = -1;
    int optionalOffense = 0;  // optional weapons / drones / teleporter installed: 1 offensive bar each
    for (size_t i = 0; i < b.systems.size(); ++i) {
        data::ShipSystemDef& s = b.systems[i];
        if (s.power < 1) s.power = 1;
        const int mx = sysMax(s, difficulty);
        int bonus;
        if (s.id == data::SYS_ARTILLERY) {
            if (artilleryBonus < 0) artilleryBonus = rng.range(0, bonusMax);
            bonus = artilleryBonus;
        } else {
            bonus = rng.range(0, bonusMax);
        }
        int c = enemyLevelCapBase(s.power, mx, eff) + bonus;
        cap[i] = c > mx ? mx : c;
        if (!s.start && int(rng.below(100)) < optChance) {
            s.start = true;
            if (s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES || s.id == data::SYS_TELEPORTER) ++optionalOffense;
        }
    }

    // Budgets: one bar at a time to a random eligible system below its cap.
    std::vector<size_t> elig;
    elig.reserve(b.systems.size());
    auto spend = [&](int bars, int kind) {  // kind 0 offensive, 1 defensive, 2 general; returns unspent (may be < 0)
        while (bars > 0) {
            elig.clear();
            for (size_t i = 0; i < b.systems.size(); ++i) {
                const data::ShipSystemDef& s = b.systems[i];
                if (!s.start || s.power >= cap[i]) continue;
                if (kind == 0 && !enemySystemOffensive(s.id)) continue;
                if (kind == 1 && !enemySystemDefensive(s.id)) continue;
                elig.push_back(i);
            }
            if (elig.empty()) break;
            ++b.systems[elig[rng.below(uint32_t(elig.size()))]].power;
            --bars;
        }
        return bars;
    };
    const EnemyBudget bud = enemyBudget(sector, difficulty);
    int general = bud.general;
    general += spend(bud.offensive - optionalOffense, 0);
    general += spend(bud.defensive, 1);
    spend(general, 2);

    // Easy, sector 1: no Zoltan shield (FTL wiki "Zoltan Ships").
    if (difficulty == 0 && sector == 1)
        for (size_t i = 0; i < b.augments.size(); ++i)
            if (b.augments[i] == "ENERGY_SHIELD") {
                b.augments.erase(b.augments.begin() + long(i));
                break;
            }

    // Weapons from the random list, filling the weapons system's power (rarity ignored).
    data::ShipSystemDef* ws = nullptr;
    for (data::ShipSystemDef& s : b.systems)
        if (s.id == data::SYS_WEAPONS && s.start) ws = &s;
    if (!b.weaponLoad.empty() && ws) {
        b.weapons.clear();
        const std::vector<std::string>* l = bps.list(b.weaponLoad.c_str());
        // Weapon override: the system must fit at least the cheapest listed weapon.
        int cheapest = 0;
        for (size_t k = 0; l && k < l->size(); ++k)
            if (const data::WeaponBlueprint* w = bps.weapon((*l)[k].c_str()))
                if (cheapest == 0 || w->power < cheapest) cheapest = w->power;
        const int wmax = ws->maxPower > ws->power ? (ws->maxPower > 10 ? 10 : ws->maxPower) : ws->power;
        if (cheapest > ws->power) ws->power = cheapest < wmax ? cheapest : wmax;
        int maxN = b.weaponCount > 0 ? b.weaponCount : (b.weaponSlots < 4 ? b.weaponSlots : 4);
        if (maxN > 4) maxN = 4;
        const int wpower = ws->power;
        int left = wpower;
        for (int tries = 0; l && !l->empty() && tries < 60 && int(b.weapons.size()) < maxN && left > 0; ++tries) {
            const std::string& n = (*l)[rng.below(uint32_t(l->size()))];
            const data::WeaponBlueprint* w = bps.weapon(n.c_str());
            if (!w || w->power > left) continue;
            if (b.weapons.empty() && wpower >= 3 && w->power < 2 && tries < 40) continue;  // first weapon >= 2 power
            b.weapons.push_back(n);
            left -= w->power;
        }
    } else if (!b.weaponLoad.empty()) {
        b.weapons.clear();
    }
    // Drones likewise; drone parts at least twice the drone count (FTL wiki "Enemy Ships").
    const data::ShipSystemDef* dsys = b.system(data::SYS_DRONES);
    const int dpower = dsys && dsys->start ? dsys->power : 0;
    if (!b.droneLoad.empty()) {
        b.drones.clear();
        const std::vector<std::string>* l = bps.list(b.droneLoad.c_str());
        int maxN = b.droneCount > 0 ? b.droneCount : 2;
        int left = dpower;
        for (int tries = 0; l && !l->empty() && tries < 40 && int(b.drones.size()) < maxN && left > 0; ++tries) {
            const std::string& n = (*l)[rng.below(uint32_t(l->size()))];
            const data::DroneBlueprint* d = bps.drone(n.c_str());
            if (!d || d->power > left) continue;
            if (dpower >= 4 && d->power >= dpower) continue;  // drone rule
            b.drones.push_back(n);
            left -= d->power;
        }
        if (b.droneParts < 4) b.droneParts = 4;
        if (b.droneParts < 2 * int(b.drones.size())) b.droneParts = 2 * int(b.drones.size());
    }

    // A hacking drone costs one drone part: ships with a Hacking system carry at least 2 (UNVERIFIED
    // count; the blueprints of e.g. the Flagship list none, which left their hacking unusable).
    if (const data::ShipSystemDef* hs = b.system(data::SYS_HACKING))
        if (hs->start && b.droneParts < 2) b.droneParts = 2;

    // Reactor: enough for everything installed (AI ships are not power-starved).
    int need = 0;
    for (const data::ShipSystemDef& s : b.systems)
        if (s.start && s.id != data::SYS_PILOT && s.id != data::SYS_SENSORS && s.id != data::SYS_DOORS &&
            s.id != data::SYS_BATTERY)
            need += s.power;
    if (b.maxPower < need) b.maxPower = need;

    // Crew.
    const int n = enemyCrewCount(b.crewCount, b.crewMax, eff);
    for (int i = b.crewCount; i < n; ++i) b.crewClasses.push_back(b.crewClass.empty() ? "human" : b.crewClass);
    for (std::string& c : b.crewClasses)
        if (c == "random") c = kRaces[rng.below(bps.advanced() ? 8 : 7)];  // no Lanius without AE content
    b.crewCount = int(b.crewClasses.size());
    return b;
}

}  // namespace game
