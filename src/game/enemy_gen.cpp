#include "game/enemy_gen.h"

#include <math.h>

namespace game {

// Enemy scaling by sector and difficulty (docs/mechanics/difficulty.md; FTL wiki "Enemy Ships"
// and the "Calculated FTL" guide it cites):
// - progression sector Sp = sector on Normal / Hard, sector - 1 on Easy;
// - hull = blueprint hull - 1 + Sp;
// - each system's level window at Sp: centre c = round(base + (max - base) * Sp / 8),
//   window [c - 1, c - 1 + B] clamped to [base, max], B = 1 at Sp 1-2 and 2 from Sp 3
//   (Easy: 0 at Sp 0, else 1). Systems start at the window minimum;
// - an upgrade budget (random, at most 0 4 6 8 11 13 15 18 20 by Sp, +1 on Hard) raises levels
//   inside the windows and installs optional systems (start="false");
// - crew: the same centre formula between the blueprint count and max, minus one (the listed
//   max is never reached);
// - Easy, sector 1: no Zoltan shield; Auto-Scouts have 5 hull.
// The window formula is reconstructed from the guide's worked example (Rebel Fighter, Sp 4):
// UNVERIFIED in general. The lower end of the random budget is UNVERIFIED (half the maximum).

namespace {
const char* const kRaces[] = {"human", "engi", "mantis", "rock", "energy", "slug", "crystal", "anaerobic"};

int sysMax(const data::ShipSystemDef& s, int difficulty) {
    int m = s.maxPower > 0 ? s.maxPower : 8;
    const int cap = difficulty == 0 ? 9 : 10;
    return m > cap ? cap : m;
}

struct Window {
    int lo, hi;
};
Window window(int base, int max, int sp, int difficulty) {
    if (max < base) max = base;
    const int c = int(floorf(float(base) + float(max - base) * float(sp) / 8.0f + 0.5f));
    int b = difficulty == 0 ? (sp <= 0 ? 0 : 1) : (sp <= 0 ? 0 : sp <= 2 ? 1 : 2);
    Window w{c - 1, c - 1 + b};
    if (w.lo < base) w.lo = base;
    if (w.hi < w.lo) w.hi = w.lo;
    if (w.hi > max) w.hi = max;
    if (w.lo > max) w.lo = max;
    return w;
}
}  // namespace

int progressionSector(int sector, int difficulty) {
    const int sp = difficulty == 0 ? sector - 1 : sector;
    return sp < 0 ? 0 : sp > 8 ? 8 : sp;
}

int upgradeBudgetMax(int sp, int difficulty) {
    static const int kBudget[9] = {0, 4, 6, 8, 11, 13, 15, 18, 20};
    sp = sp < 0 ? 0 : sp > 8 ? 8 : sp;
    return kBudget[sp] + (difficulty == 2 ? 1 : 0);
}

data::ShipBlueprint generateEnemy(const data::ShipBlueprint& src, const data::Blueprints& bps, int sector, core::Rng& rng,
                                  int difficulty) {
    data::ShipBlueprint b = src;
    if (sector < 1) sector = 1;
    if (sector > 8) sector = 8;
    const int sp = progressionSector(sector, difficulty);

    // Hull.
    if (b.health > 0) b.health = b.health - 1 + sp;
    if (difficulty == 0 && sector == 1 && b.name.compare(0, 10, "AUTO_BASIC") == 0) b.health = 5;
    if (b.health < 1) b.health = 1;

    // Systems: window minimum, then the budget.
    std::vector<Window> win(b.systems.size());
    for (size_t i = 0; i < b.systems.size(); ++i) {
        data::ShipSystemDef& s = b.systems[i];
        const int base = s.power > 0 ? s.power : 1;
        win[i] = window(base, sysMax(s, difficulty), sp, difficulty);
        if (s.start) s.power = win[i].lo;
    }
    const int bmax = upgradeBudgetMax(sp, difficulty);
    int budget = bmax > 0 ? rng.range(bmax / 2, bmax) : 0;
    for (int guard = 0; budget > 0 && guard < 400; ++guard) {
        const size_t i = rng.below(uint32_t(b.systems.size()));
        data::ShipSystemDef& s = b.systems[i];
        if (!s.start) {  // optional system: install at its window minimum
            const int cost = win[i].lo;
            if (cost > budget || rng.below(3) != 0) continue;
            s.start = true;
            s.power = win[i].lo;
            budget -= cost;
        } else if (s.power < win[i].hi) {
            ++s.power;
            --budget;
        } else {
            bool any = false;  // anything left to spend on?
            for (size_t k = 0; k < b.systems.size() && !any; ++k)
                any = b.systems[k].start ? b.systems[k].power < win[k].hi : win[k].lo <= budget;
            if (!any) break;
        }
    }

    // Easy, sector 1: no Zoltan shield (FTL wiki "Zoltan Ships").
    if (difficulty == 0 && sector == 1)
        for (size_t i = 0; i < b.augments.size(); ++i)
            if (b.augments[i] == "ENERGY_SHIELD") {
                b.augments.erase(b.augments.begin() + long(i));
                break;
            }

    // Weapons from the random list, filling the weapons system's power (rarity ignored).
    const data::ShipSystemDef* ws = b.system(data::SYS_WEAPONS);
    int wpower = ws && ws->start ? ws->power : 0;
    if (!b.weaponLoad.empty()) {
        b.weapons.clear();
        const std::vector<std::string>* l = bps.list(b.weaponLoad.c_str());
        int maxN = b.weaponCount > 0 ? b.weaponCount : (b.weaponSlots < 4 ? b.weaponSlots : 4);
        if (maxN > 4) maxN = 4;
        int left = wpower;
        for (int tries = 0; l && !l->empty() && tries < 40 && int(b.weapons.size()) < maxN && left > 0; ++tries) {
            const std::string& n = (*l)[rng.below(uint32_t(l->size()))];
            const data::WeaponBlueprint* w = bps.weapon(n.c_str());
            if (!w || w->power > left) continue;
            b.weapons.push_back(n);
            left -= w->power;
        }
    }
    // Drones likewise; drone parts at least twice the drone count (FTL wiki "Enemy Ships").
    const data::ShipSystemDef* dsys = b.system(data::SYS_DRONES);
    int dpower = dsys && dsys->start ? dsys->power : 0;
    if (!b.droneLoad.empty()) {
        b.drones.clear();
        const std::vector<std::string>* l = bps.list(b.droneLoad.c_str());
        int maxN = b.droneCount > 0 ? b.droneCount : 2;
        int left = dpower;
        for (int tries = 0; l && !l->empty() && tries < 40 && int(b.drones.size()) < maxN && left > 0; ++tries) {
            const std::string& n = (*l)[rng.below(uint32_t(l->size()))];
            const data::DroneBlueprint* d = bps.drone(n.c_str());
            if (!d || d->power > left) continue;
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

    // Crew: centre formula between the blueprint count and max, minus one, never below the count.
    if (b.crewMax > b.crewCount) {
        const float c = float(b.crewCount) + float(b.crewMax - b.crewCount) * float(sp) / 8.0f;
        int n = int(floorf(c + 0.5f)) - 1;
        if (n < b.crewCount) n = b.crewCount;
        if (n > b.crewMax - 1) n = b.crewMax - 1;
        for (int i = b.crewCount; i < n; ++i)
            b.crewClasses.push_back(b.crewClass.empty() ? "human" : b.crewClass);
    }
    for (std::string& c : b.crewClasses)
        if (c == "random") c = kRaces[rng.below(8)];
    b.crewCount = int(b.crewClasses.size());
    return b;
}

}  // namespace game
