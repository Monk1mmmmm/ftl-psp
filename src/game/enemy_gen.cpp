#include "game/enemy_gen.h"

namespace game {

namespace {
const char* const kRaces[] = {"human", "engi", "mantis", "rock", "energy", "slug", "crystal", "anaerobic"};

int cap(const data::ShipSystemDef& s) { return s.maxPower > 0 ? s.maxPower : 8; }
}  // namespace

data::ShipBlueprint generateEnemy(const data::ShipBlueprint& src, const data::Blueprints& bps, int sector, core::Rng& rng) {
    data::ShipBlueprint b = src;
    if (sector < 1) sector = 1;
    if (sector > 8) sector = 8;

    // Extra system levels: ~2 per sector beyond the first, random among installed systems,
    // weighted toward shields / weapons / engines. Systems with start="false" may get installed
    // from sector 3 on.
    for (data::ShipSystemDef& s : b.systems)
        if (!s.start && sector >= 3 && rng.below(100) < uint32_t(15 * sector)) s.start = true;
    int extra = (sector - 1) * 2 + int(rng.below(2));
    for (int guard = 0; extra > 0 && guard < 200; ++guard) {
        data::ShipSystemDef& s = b.systems[rng.below(uint32_t(b.systems.size()))];
        if (!s.start || s.power >= cap(s)) continue;
        bool favoured = s.id == data::SYS_SHIELDS || s.id == data::SYS_WEAPONS || s.id == data::SYS_ENGINES;
        if (!favoured && rng.below(3) != 0) continue;
        if (s.id == data::SYS_SHIELDS && s.power >= 2 + sector) continue;  // keep early shields sane
        ++s.power;
        --extra;
    }
    for (data::ShipSystemDef& s : b.systems)
        if (s.start && s.power <= 0) s.power = 1;

    // Weapons from the random list, filling the weapons system's power.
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
    // Drones likewise.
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
        if (b.droneParts < 2 && !b.drones.empty()) b.droneParts = 4;
    }

    // Reactor: enough for everything installed (AI ships are not power-starved).
    int need = 0;
    for (const data::ShipSystemDef& s : b.systems)
        if (s.start && s.id != data::SYS_PILOT && s.id != data::SYS_SENSORS && s.id != data::SYS_DOORS &&
            s.id != data::SYS_BATTERY)
            need += s.power;
    if (b.maxPower < need) b.maxPower = need;

    // Crew: blueprint amount plus a sector-scaled extra up to "max".
    int extraCrew = 0;
    if (b.crewMax > b.crewCount) {
        int room = b.crewMax - b.crewCount;
        int lim = sector / 2;
        extraCrew = int(rng.below(uint32_t((room < lim ? room : lim) + 1)));
    }
    for (int i = 0; i < extraCrew; ++i) b.crewClasses.push_back(b.crewClass.empty() ? "human" : b.crewClass);
    for (std::string& c : b.crewClasses)
        if (c == "random") c = kRaces[rng.below(8)];
    b.crewCount = int(b.crewClasses.size());
    return b;
}

}  // namespace game
