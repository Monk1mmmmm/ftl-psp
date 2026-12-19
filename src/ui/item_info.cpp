#include "ui/item_info.h"

#include "data/text_db.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {

std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char b[256];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, tl(f), ap);  // our own English, translated (tools/ui_text.py)
    va_end(ap);
    return b;
}

// Text by id, else the literal; empty if neither.
std::string txt(const ItemInfoSources& s, const std::string& id, const std::string& lit) {
    if (!id.empty() && s.text && s.text->has(id.c_str())) return s.text->get(id.c_str());
    return lit;
}

void weaponIcon(const ItemInfoSources& s, const data::WeaponBlueprint& w, ItemCard& c) {
    const data::WeaponAnim* wa = s.anims ? s.anims->weaponAnim(w.weaponArt.c_str()) : nullptr;
    const data::AnimSheet* sh = wa ? s.anims->sheet(wa->sheet.c_str()) : nullptr;
    if (!sh || sh->fw <= 0 || sh->fh <= 0) return;
    c.icon = sh->path;
    // Store / ship screen show the charged frame (lights on), as the original does.
    const int frames = sh->w / sh->fw, f = wa->x + wa->chargedFrame;
    c.srcX = (f < frames ? f : wa->x) * sh->fw;
    c.srcY = wa->y * sh->fh;
    c.srcW = sh->fw;
    c.srcH = sh->fh;
}

void weaponStats(const data::WeaponBlueprint& w, std::vector<std::string>& st, bool forDrone) {
    using K = data::WeaponType;
    if (w.kind == K::Beam) {
        st.push_back(fmt("Damage %d per room", w.damage));
        if (w.length > 0) st.push_back(fmt("Length %d", w.length));
    } else if (w.damage != 0 || (w.ion == 0 && w.sysDamage == 0 && w.persDamage == 0)) {
        st.push_back(fmt("Damage %d", w.damage));
    }
    if (w.shots > 1) st.push_back(fmt("Shots %d", w.shots));
    if (!forDrone) {
        st.push_back(fmt("Charge %.0f s", double(w.cooldown)));
        st.push_back(fmt("Power %d", w.power));
    }
    if (w.ion > 0) st.push_back(fmt("Ion damage %d", w.ion));
    if (w.sysDamage != 0) st.push_back(fmt("System damage %d", w.damage + w.sysDamage));
    if (w.persDamage != 0) st.push_back(fmt("Crew damage %d", (w.damage + w.persDamage) * 15));
    std::string chance;  // fire / breach / stun chance on one line
    auto add = [&](const char* n, int v) {
        if (v > 0) chance += fmt("%s%s %d%%", chance.empty() ? "" : "  ", tl(n), v * 10);
    };
    add("Fire", w.fireChance);
    add("Breach", w.breachChance);
    add("Stun", w.stunChance);
    if (!chance.empty()) st.push_back(chance);
    if (w.stun > 0) st.push_back(fmt("Crew stun %.1f s", double(w.stun)));
    if (w.sp >= 5) st.push_back("Ignores shields");  // missiles/bombs: sp 5 in data
    else if (w.sp > 0) st.push_back(w.sp > 1 ? fmt("Pierces %d shield layers", w.sp) : fmt("Pierces %d shield layer", w.sp));
    if (!forDrone && w.missiles > 0) st.push_back(w.missiles > 1 ? fmt("Uses %d missiles", w.missiles) : fmt("Uses %d missile", w.missiles));
    if (w.hullBust) st.push_back("Double hull damage, empty rooms");
    if (w.lockdown) st.push_back("Locks the room down");
    if (w.chargeLevels > 1) st.push_back(fmt("Charges up to %d volleys", w.chargeLevels));
    if (w.boostCount > 0 && w.boostAmount > 0)
        st.push_back(fmt("Chain: -%.1f s per volley (x%d)", double(w.boostAmount), w.boostCount));
}

const char* droneKind(data::DroneType t) {
    using D = data::DroneType;
    switch (t) {
        case D::Combat: return "Attack drone";
        case D::Defense: return "Defense drone";
        case D::Shield: return "Shield drone";
        case D::ShipRepair: return "Hull repair drone";
        case D::Repair: return "System repair drone";
        case D::Battle: return "Battle drone";
        case D::Boarder: return "Boarding drone";
        case D::Hacking: return "Hacking drone";
        default: return "Drone";
    }
}

void priceLines(std::vector<std::string>& st, int cost, bool sellable = true) {
    if (cost > 0) st.push_back(sellable ? fmt("Cost %d (sells %d)", cost, cost / 2) : fmt("Cost %d", cost));
}

// What a system does at `level` (0 = none), from the numbers in docs/mechanics.
std::string sysEffect(data::SystemId id, int level) {
    static const int kEvasion[9] = {0, 5, 10, 15, 20, 25, 28, 31, 35};
    static const float kMed[4] = {0, 6.4f, 9.6f, 19.2f};
    static const int kClone[4] = {0, 12, 9, 7};
    static const int kTele[4] = {0, 20, 15, 10};
    static const int kHack[4] = {0, 4, 7, 10};
    static const int kMind[4] = {0, 14, 20, 28};
    static const int kPilot[4] = {0, 0, 50, 80};
    const int l3 = level > 3 ? 3 : level;
    switch (id) {
        case data::SYS_SHIELDS: return level / 2 == 1 ? fmt("%d shield layer", level / 2) : fmt("%d shield layers", level / 2);
        case data::SYS_ENGINES: return fmt("%d%% evasion", kEvasion[level > 8 ? 8 : level]);
        case data::SYS_OXYGEN: return fmt("Refills %.1f%% O2/s", 1.2 * level);
        case data::SYS_WEAPONS: return fmt("%d weapon power", level);
        case data::SYS_DRONES: return fmt("%d drone power", level);
        case data::SYS_MEDBAY: return fmt("Heals %.1f HP/s", double(kMed[l3]));
        case data::SYS_CLONEBAY: return fmt("Clones in %d s", kClone[l3]);
        case data::SYS_PILOT: return fmt("Unmanned evasion %d%%", kPilot[l3]);
        case data::SYS_SENSORS: return level >= 3 ? "Own + enemy rooms, weapon charge" : level == 2 ? "Own + enemy rooms" : "Own rooms";
        case data::SYS_DOORS: return fmt("Blast doors level %d", level);
        case data::SYS_TELEPORTER: return fmt("Recharge %d s", kTele[l3]);
        case data::SYS_CLOAKING: return fmt("Cloaks for %d s", 5 * level);
        case data::SYS_BATTERY: return fmt("+%d power for 30 s", 2 * level);
        case data::SYS_MIND: return fmt("Control lasts %d s", kMind[l3]);
        case data::SYS_HACKING: return fmt("Hack pulse %d s", kHack[l3]);
        case data::SYS_ARTILLERY: return fmt("Power %d", level);
        default: return fmt("Level %d", level);
    }
}

}  // namespace

ItemCard weaponCard(const ItemInfoSources& s, const data::WeaponBlueprint& w) {
    ItemCard c;
    c.title = txt(s, w.titleId, w.title);
    if (c.title.empty()) c.title = w.name;
    c.desc = txt(s, w.descId, w.desc);
    if (c.desc.empty()) c.desc = txt(s, w.tooltipId, w.tooltip);
    weaponStats(w, c.stats, false);
    priceLines(c.stats, w.cost);
    weaponIcon(s, w, c);
    return c;
}

ItemCard droneCard(const ItemInfoSources& s, const data::DroneBlueprint& d) {
    ItemCard c;
    c.title = txt(s, d.titleId, d.shortText);
    if (c.title.empty()) c.title = d.name;
    c.desc = txt(s, d.descId, d.desc);
    c.stats.push_back(droneKind(d.kind));
    c.stats.push_back(fmt("Power %d", d.power));
    if (d.kind == data::DroneType::Defense) {
        const char* t = d.target == "LASERS" ? "missiles, lasers, flak" : d.target == "DRONES" ? "enemy drones" : "missiles";
        c.stats.push_back(fmt("Shoots down %s", tl(t)));
        c.stats.push_back(fmt("Fire interval %.1f s", double(d.cooldown)));
    }
    if (const data::WeaponBlueprint* w = d.weapon.empty() || !s.bps ? nullptr : s.bps->weapon(d.weapon.c_str()))
        weaponStats(*w, c.stats, true);
    c.stats.push_back("Uses 1 drone part when launched");
    priceLines(c.stats, d.cost);
    // Art: <droneImage>_base, else guesses for drones without a flying sprite (the Shield Overcharger
    // works inside the hull), else the icon of the system the drone works with. Without the PAK at
    // hand the first candidate is taken.
    {
        std::vector<std::string> cand;
        if (!d.droneImage.empty()) {
            cand.push_back("img/ship/drones/" + d.droneImage + "_base.png");
            cand.push_back("img/ship/drones/" + d.droneImage + ".png");
        }
        std::string low = d.name;
        for (char& ch : low) ch = char(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
        cand.push_back("img/ship/drones/drone_" + low + "_base.png");
        if (d.kind == data::DroneType::Shield) {
            cand.push_back("img/ship/drones/drone_shield_base.png");
            cand.push_back("img/icons/s_shields_green1.png");
        } else if (d.kind == data::DroneType::ShipRepair) {
            cand.push_back("img/ship/drones/drone_shiprepair_base.png");
        }
        for (const std::string& n : cand)
            if (!s.pak || s.pak->find(n.c_str())) {
                c.icon = n;
                c.srcW = c.srcH = 0;  // whole image
                break;
            }
    }
    // Boarding drones have no droneImage: show what lands aboard (the ion intruder has its own crew
    // art; the plain boarding drone fights like an anti-personnel drone).
    if (d.kind == data::DroneType::Boarder) c.crewRace = d.name == "BOARDER_ION" ? "boarder_ion" : "battle";
    if (d.kind == data::DroneType::Repair) c.crewRace = "repair";
    else if (d.kind == data::DroneType::Battle) c.crewRace = "battle";
    return c;
}

ItemCard augmentCard(const ItemInfoSources& s, const std::string& name) {
    ItemCard c;
    const data::ItemInfo* a = s.bps ? s.bps->augment(name.c_str()) : nullptr;
    if (!a) return c;
    c.title = txt(s, a->titleId, a->title);
    if (c.title.empty()) c.title = name;
    c.desc = txt(s, a->descId, a->desc);
    c.stats.push_back("Augment");
    priceLines(c.stats, a->cost);
    return c;
}

ItemCard crewCard(const ItemInfoSources& s, const std::string& race) {
    ItemCard c;
    const data::ItemInfo* r = s.bps ? s.bps->crew(race.c_str()) : nullptr;
    if (!r) return c;
    c.title = txt(s, r->titleId, r->title);
    if (c.title.empty()) c.title = race;
    c.desc = txt(s, r->descId, r->desc);
    for (const std::string& p : r->powerIds) {
        const std::string t = txt(s, p, "");
        if (!t.empty()) c.stats.push_back(t);
    }
    priceLines(c.stats, r->cost, false);
    return c;
}

ItemCard systemCard(const ItemInfoSources& s, data::SystemId id, int level, int maxLevel, int upgradeCost) {
    ItemCard c;
    const data::ItemInfo* si = s.bps ? s.bps->systemInfo(data::systemName(id)) : nullptr;
    c.title = systemTitle(s, id);
    if (si) c.desc = txt(s, si->descId, si->desc);
    c.stats.push_back(fmt("Level %d / %d", level, maxLevel));
    if (level > 0) c.stats.push_back(tl("Now: ") + sysEffect(id, level));
    if (level < maxLevel) {
        c.stats.push_back(tl("Next: ") + sysEffect(id, level + 1));
        if (upgradeCost >= 0) c.stats.push_back(fmt("Upgrade cost %d", upgradeCost));
    } else {
        c.stats.push_back("Fully upgraded");
    }
    c.icon = std::string("img/icons/s_") + data::systemName(id) + "_green1.png";
    return c;
}

std::string systemTitle(const ItemInfoSources& s, data::SystemId id) {
    const data::ItemInfo* si = s.bps ? s.bps->systemInfo(data::systemName(id)) : nullptr;
    std::string t = si ? txt(s, si->titleId, si->title) : "";
    return t.empty() ? data::systemName(id) : t;
}

ItemCard reactorCard(int level, int upgradeCost) {
    ItemCard c;
    c.title = "Reactor";
    c.desc = "Produces the power bars every system draws from. Each upgrade adds one bar.";
    c.stats.push_back(fmt("Power bars %d / 25", level));
    if (upgradeCost >= 0) {
        c.stats.push_back(fmt("Next: %d bars", level + 1));
        c.stats.push_back(fmt("Upgrade cost %d", upgradeCost));
    } else {
        c.stats.push_back("Fully upgraded");
    }
    return c;
}

ItemCard cardByName(const ItemInfoSources& s, const std::string& name) {
    if (!s.bps) return ItemCard();
    if (const data::WeaponBlueprint* w = s.bps->weapon(name.c_str())) return weaponCard(s, *w);
    if (const data::DroneBlueprint* d = s.bps->drone(name.c_str())) return droneCard(s, *d);
    ItemCard c = augmentCard(s, name);
    if (c.valid()) return c;
    return crewCard(s, name);
}

}  // namespace ui
