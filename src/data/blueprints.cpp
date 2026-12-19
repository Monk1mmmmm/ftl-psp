#include "data/blueprints.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

namespace data {

namespace {
const char* const kSystemNames[SYS_COUNT] = {
    "shields", "engines", "oxygen", "weapons", "drones", "medbay", "pilot", "sensors",
    "doors", "teleporter", "cloaking", "artillery", "battery", "clonebay", "mind", "hacking",
};

// Load order. Later files override earlier blueprints with the same name.
// AE lists OVERRIDE_<name> replace <name> in list() when AE content is on (docs/mechanics/advanced-edition.md).
const char* const kFiles[] = {
    "data/blueprints.xml",
    "data/autoBlueprints.xml",
    "data/dlcBlueprints.xml",
    "data/dlcBlueprintsOverwrite.xml",
    "data/dlcPirateBlueprints.xml",
    "data/bosses.xml",
};

std::string str(const char* s) { return s ? std::string(s) : std::string(); }
}  // namespace

const char* systemName(SystemId s) { return (s >= 0 && s < SYS_COUNT) ? kSystemNames[s] : "none"; }

SystemId systemFromName(const char* n) {
    for (int i = 0; i < SYS_COUNT; ++i)
        if (strcmp(kSystemNames[i], n) == 0) return SystemId(i);
    return SYS_NONE;
}

const ShipSystemDef* ShipBlueprint::system(SystemId id) const {
    for (const ShipSystemDef& s : systems)
        if (s.id == id) return &s;
    return nullptr;
}

void Blueprints::parseShip(const core::XmlNode* n) {
    ShipBlueprint b;
    b.name = str(n->attr("name"));
    b.layout = str(n->attr("layout"));
    b.img = str(n->attr("img"));
    if (b.name.empty()) return;
    if (const core::XmlNode* c = n->first("class")) {
        b.classId = str(c->attr("id"));
        b.classText = str(c->text);
    }
    if (const core::XmlNode* c = n->first("name")) {
        b.nameId = str(c->attr("id"));
        b.nameText = str(c->text);
    }
    if (const core::XmlNode* c = n->first("desc")) b.descId = str(c->attr("id"));
    if (const core::XmlNode* c = n->first("cloakImage")) {
        b.cloakImage = str(c->text);
        const size_t a = b.cloakImage.find_first_not_of(" \t\r\n"), e = b.cloakImage.find_last_not_of(" \t\r\n");
        b.cloakImage = a == std::string::npos ? std::string() : b.cloakImage.substr(a, e - a + 1);
    }
    if (const core::XmlNode* sl = n->first("systemList")) {
        for (const core::XmlNode* s = sl->first(); s; s = s->next) {
            SystemId id = systemFromName(s->name);
            if (id == SYS_NONE) continue;
            ShipSystemDef d;
            d.id = id;
            d.room = s->attrInt("room", -1);
            d.power = s->attrInt("power");
            d.maxPower = s->attrInt("max");
            d.start = s->attrBool("start", true);
            d.img = str(s->attr("img"));
            d.weapon = str(s->attr("weapon"));
            if (const core::XmlNode* sl2 = s->first("slot")) {
                d.slot = sl2->childInt("number", -1);
                const char* dir = sl2->childText("direction");
                if (dir && *dir) d.slotDir = dir[0];
            }
            b.systems.push_back(d);
        }
    }
    if (const core::XmlNode* x = n->first("health")) b.health = x->attrInt("amount");
    if (const core::XmlNode* x = n->first("maxPower")) b.maxPower = x->attrInt("amount");
    b.weaponSlots = n->childInt("weaponSlots", 4);
    b.droneSlots = n->childInt("droneSlots", 2);
    for (const core::XmlNode* c = n->first("crewCount"); c; c = c->nextNamed("crewCount")) {
        int amount = c->attrInt("amount");
        const char* cls = c->attr("class", "human");
        b.crewMax += c->attrInt("max", amount);
        b.crewCount += amount;
        if (b.crewClass.empty()) b.crewClass = cls;
        for (int i = 0; i < amount; ++i) b.crewClasses.push_back(cls);
    }
    if (const core::XmlNode* wl = n->first("weaponList")) {
        b.missiles = wl->attrInt("missiles");
        b.weaponLoad = str(wl->attr("load"));
        b.weaponCount = wl->attrInt("count");
        for (const core::XmlNode* w = wl->first("weapon"); w; w = w->nextNamed("weapon")) b.weapons.push_back(str(w->attr("name")));
    }
    if (const core::XmlNode* dl = n->first("droneList")) {
        b.droneParts = dl->attrInt("drones");
        b.droneLoad = str(dl->attr("load"));
        b.droneCount = dl->attrInt("count");
        for (const core::XmlNode* d = dl->first("drone"); d; d = d->nextNamed("drone")) b.drones.push_back(str(d->attr("name")));
    }
    for (const core::XmlNode* a = n->first("aug"); a; a = a->nextNamed("aug")) b.augments.push_back(str(a->attr("name")));

    bool isPlayer = b.name.compare(0, 12, "PLAYER_SHIP_") == 0 && b.name != "PLAYER_SHIP_TUTORIAL";
    if (isPlayer && !ships_.count(b.name)) playerShips_.push_back(b.name);
    ships_[b.name] = std::move(b);
}

void Blueprints::parseWeapon(const core::XmlNode* n) {
    WeaponBlueprint w;
    w.name = str(n->attr("name"));
    if (w.name.empty()) return;
    w.type = str(n->childText("type"));
    w.weaponArt = str(n->childText("weaponArt"));
    w.kind = w.type == "LASER" ? WeaponType::Laser : w.type == "MISSILES" ? WeaponType::Missile
           : w.type == "BOMB" ? WeaponType::Bomb : w.type == "BEAM" ? WeaponType::Beam
           : w.type == "BURST" ? WeaponType::Burst : WeaponType::Unknown;
    if (const core::XmlNode* t = n->first("title")) {
        w.titleId = str(t->attr("id"));
        w.title = str(t->text);
    }
    if (const core::XmlNode* t = n->first("short")) {
        w.shortId = str(t->attr("id"));
        w.shortText = str(t->text);
    }
    if (const core::XmlNode* t = n->first("desc")) {
        w.descId = str(t->attr("id"));
        w.desc = str(t->text);
    }
    if (const core::XmlNode* t = n->first("tooltip")) {
        w.tooltipId = str(t->attr("id"));
        w.tooltip = str(t->text);
    }
    w.tipId = str(n->childText("tip"));
    w.image = str(n->childText("image"));
    w.explosion = str(n->childText("explosion"));
    w.damage = n->childInt("damage");
    w.shots = n->childInt("shots", 1);
    w.sp = n->childInt("sp");
    w.ion = n->childInt("ion");
    w.sysDamage = n->childInt("sysDamage");
    w.persDamage = n->childInt("persDamage");
    w.fireChance = n->childInt("fireChance");
    w.breachChance = n->childInt("breachChance");
    w.stunChance = n->childInt("stunChance");
    if (const char* s = n->childText("stun")) w.stun = float(atof(s));
    if (const char* cd = n->childText("cooldown")) w.cooldown = float(atof(cd));
    w.power = n->childInt("power", 1);
    w.missiles = n->childInt("missiles");
    w.length = n->childInt("length");
    if (const char* sp = n->childText("speed")) w.speed = float(atof(sp));
    w.radius = n->childInt("radius");
    if (const core::XmlNode* pl = n->first("projectiles"))
        for (const core::XmlNode* p = pl->first("projectile"); p; p = p->nextNamed("projectile")) {
            const char* fake = p->attr("fake", "false");
            if (strcmp(fake, "true") == 0) {
                w.fakeProjectiles += p->attrInt("count", 1);
                if (w.fakeImage.empty()) w.fakeImage = str(p->text);
                continue;
            }
            w.burstProjectiles += p->attrInt("count", 1);
            if (w.burstImage.empty()) w.burstImage = str(p->text);
        }
    w.chargeLevels = n->childInt("chargeLevels");
    if (const core::XmlNode* b = n->first("boost")) {
        const char* t = b->childText("type");
        if (t && strcmp(t, "cooldown") == 0) {
            if (const char* a = b->childText("amount")) w.boostAmount = float(atof(a));
            w.boostCount = b->childInt("count");
        } else if (t && strcmp(t, "damage") == 0) {  // Chain Ion: +amount damage (ion for ion weapons) per volley
            w.boostDamage = b->childInt("amount");
            w.boostCount = b->childInt("count");
        }
    }
    w.cost = n->childInt("cost");
    w.rarity = n->childInt("rarity");
    w.hullBust = n->childInt("hullBust") != 0;
    w.lockdown = n->childInt("lockdown") != 0;
    w.droneTargetable = n->childInt("drone_targetable") != 0;
    auto sounds = [&](const char* tag, std::vector<std::string>& out) {
        if (const core::XmlNode* l = n->first(tag))
            for (const core::XmlNode* s = l->first("sound"); s; s = s->nextNamed("sound"))
                if (s->text && *s->text) out.push_back(s->text);
    };
    sounds("launchSounds", w.launchSounds);
    sounds("hitShipSounds", w.hitShipSounds);
    sounds("hitShieldSounds", w.hitShieldSounds);
    sounds("missSounds", w.missSounds);
    if (w.image.empty() && !w.burstImage.empty()) w.image = w.burstImage;
    weapons_[w.name] = w;
}

void Blueprints::parseDrone(const core::XmlNode* n) {
    DroneBlueprint d;
    d.name = str(n->attr("name"));
    if (d.name.empty()) return;
    d.typeName = str(n->childText("type"));
    const std::string& t = d.typeName;
    d.kind = t == "COMBAT" ? DroneType::Combat : t == "DEFENSE" ? DroneType::Defense : t == "SHIELD" ? DroneType::Shield
           : t == "SHIP_REPAIR" ? DroneType::ShipRepair : t == "REPAIR" ? DroneType::Repair
           : t == "BATTLE" ? DroneType::Battle : t == "BOARDER" ? DroneType::Boarder
           : t == "HACKING" ? DroneType::Hacking : DroneType::Unknown;
    if (const core::XmlNode* x = n->first("title")) {
        d.titleId = str(x->attr("id"));
        if (d.titleId.empty()) d.shortText = str(x->text);
    }
    if (const core::XmlNode* x = n->first("short")) {
        d.shortId = str(x->attr("id"));
        if (x->text && *x->text) d.shortText = str(x->text);
    }
    if (const core::XmlNode* x = n->first("desc")) {
        d.descId = str(x->attr("id"));
        d.desc = str(x->text);
    }
    d.tipId = str(n->childText("tip"));
    d.droneImage = str(n->childText("droneImage"));
    d.weapon = str(n->childText("weaponBlueprint"));
    d.target = str(n->childText("target", "MISSILES"));
    d.power = n->childInt("power", 1);
    d.level = n->childInt("level");
    // BOSS_DEFENSE_2 has no <target>; its <level>2</level> and desc ("can also shoot down incoming
    // lasers") make it a Mark II. UNVERIFIED.
    if (d.kind == DroneType::Defense && d.level >= 2 && !n->childText("target")) d.target = "LASERS";
    if (const char* c = n->childText("cooldown")) d.cooldown = float(atof(c)) / 1000.0f;
    if (const char* s = n->childText("speed")) d.speed = float(atof(s));
    d.cost = n->childInt("cost");
    d.rarity = n->childInt("rarity");
    drones_[d.name] = d;
}

const std::vector<std::string>* Blueprints::list(const char* name) const {
    if (advanced_ && strncmp(name, "OVERRIDE_", 9) != 0) {  // AE: OVERRIDE_<name> replaces <name>
        char o[96];
        snprintf(o, sizeof o, "OVERRIDE_%s", name);
        auto it = lists_.find(o);
        if (it != lists_.end()) return &it->second;
    }
    auto it = lists_.find(name);
    return it == lists_.end() ? nullptr : &it->second;
}

bool Blueprints::advancedSystem(SystemId id) {
    return id == SYS_CLONEBAY || id == SYS_HACKING || id == SYS_MIND || id == SYS_BATTERY;
}

const ItemInfo* Blueprints::augment(const char* name) const {
    auto it = augInfo_.find(name);
    return it == augInfo_.end() ? nullptr : &it->second;
}
const ItemInfo* Blueprints::crew(const char* race) const {
    auto it = crewInfo_.find(race);
    return it == crewInfo_.end() ? nullptr : &it->second;
}
const ItemInfo* Blueprints::systemInfo(const char* name) const {
    auto it = sysInfo_.find(name);
    return it == sysInfo_.end() ? nullptr : &it->second;
}

const DroneBlueprint* Blueprints::drone(const char* name) const {
    auto it = drones_.find(name);
    return it == drones_.end() ? nullptr : &it->second;
}

float Blueprints::augValue(const char* name) const {
    auto it = augs_.find(name);
    return it == augs_.end() ? 0.0f : it->second;
}

bool Blueprints::load(const core::Pak& pak) {
    std::unordered_set<std::string> base;  // names the base game's files define
    for (const char* f : kFiles) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        const core::XmlNode* r = doc.ftl();
        // AE-only names: defined by dlcBlueprints / dlcBlueprintsOverwrite and not by a base file.
        // (dlcPirateBlueprints holds the pirate ships the base lists use too.)
        const bool dlc = strstr(f, "/dlcBlueprints") != nullptr;
        for (const core::XmlNode* n = r->first(); n; n = n->next)
            if (const char* nm = n->attr("name")) (dlc ? dlcNames_ : base).insert(nm);
        for (const core::XmlNode* n = r->first("shipBlueprint"); n; n = n->nextNamed("shipBlueprint")) parseShip(n);
        for (const core::XmlNode* n = r->first("weaponBlueprint"); n; n = n->nextNamed("weaponBlueprint")) parseWeapon(n);
        for (const core::XmlNode* n = r->first("droneBlueprint"); n; n = n->nextNamed("droneBlueprint")) parseDrone(n);
        for (const core::XmlNode* n = r->first("blueprintList"); n; n = n->nextNamed("blueprintList")) {
            const char* nm = n->attr("name");
            if (!nm) continue;
            std::vector<std::string>& l = lists_[nm];
            l.clear();  // later files override
            for (const core::XmlNode* e = n->first("name"); e; e = e->nextNamed("name"))
                if (e->text && *e->text) l.push_back(e->text);
        }
        auto info = [&](const core::XmlNode* n, std::unordered_map<std::string, ItemInfo>& m) {
            const char* nm = n->attr("name");
            if (!nm) return;
            ItemInfo it;
            it.name = nm;
            if (const core::XmlNode* t = n->first("title")) {
                it.titleId = str(t->attr("id"));
                it.title = str(t->text);
            }
            if (const core::XmlNode* t = n->first("desc")) {
                it.descId = str(t->attr("id"));
                it.desc = str(t->text);
            }
            if (const core::XmlNode* pl = n->first("powerList"))
                for (const core::XmlNode* p = pl->first("power"); p; p = p->nextNamed("power"))
                    if (const char* id = p->attr("id")) it.powerIds.push_back(id);
            it.cost = n->childInt("cost");
            it.rarity = n->childInt("rarity");
            it.maxPower = n->childInt("maxPower");
            if (const char* v = n->childText("value")) {
                it.value = float(atof(v));
                it.hasValue = true;
            }
            if (const core::XmlNode* uc = n->first("upgradeCost"))
                for (const core::XmlNode* l = uc->first("level"); l; l = l->nextNamed("level")) it.upgradeCost.push_back(atoi(l->text));
            m[nm] = it;
        };
        for (const core::XmlNode* n = r->first("augBlueprint"); n; n = n->nextNamed("augBlueprint")) {
            const char* nm = n->attr("name");
            const char* v = n->childText("value");
            if (nm) augs_[nm] = v ? float(atof(v)) : 0.0f;
            info(n, augInfo_);
            const char* st = n->childText("stackable");
            if (nm && st) augInfo_[nm].stackable = !strstr(st, "false");
        }
        for (const core::XmlNode* n = r->first("crewBlueprint"); n; n = n->nextNamed("crewBlueprint")) info(n, crewInfo_);
        for (const core::XmlNode* n = r->first("systemBlueprint"); n; n = n->nextNamed("systemBlueprint")) info(n, sysInfo_);
    }
    for (const std::string& n : base) dlcNames_.erase(n);
    std::sort(playerShips_.begin(), playerShips_.end());
    for (const auto& kv : ships_)
        if (kv.first.compare(0, 12, "PLAYER_SHIP_") != 0 && !kv.second.layout.empty()) enemyShips_.push_back(kv.first);
    std::sort(enemyShips_.begin(), enemyShips_.end());
    // Loot tables (rarity 0 = never random), sorted for determinism.
    for (const auto& kv : weapons_)
        if (kv.second.rarity > 0 && kv.second.cost > 0) lootWeapons_.push_back(&kv.second);
    for (const auto& kv : drones_)
        if (kv.second.rarity > 0 && kv.second.cost > 0) lootDrones_.push_back(&kv.second);
    for (const auto& kv : augInfo_)
        if (kv.second.rarity > 0 && kv.second.cost > 0) lootAugs_.push_back(&kv.second);
    std::sort(lootWeapons_.begin(), lootWeapons_.end(), [](auto a, auto b) { return a->name < b->name; });
    std::sort(lootDrones_.begin(), lootDrones_.end(), [](auto a, auto b) { return a->name < b->name; });
    std::sort(lootAugs_.begin(), lootAugs_.end(), [](auto a, auto b) { return a->name < b->name; });
    for (const WeaponBlueprint* w : lootWeapons_) if (!isAdvancedOnly(w->name.c_str())) baseWeapons_.push_back(w);
    for (const DroneBlueprint* d : lootDrones_) if (!isAdvancedOnly(d->name.c_str())) baseDrones_.push_back(d);
    for (const ItemInfo* a : lootAugs_) if (!isAdvancedOnly(a->name.c_str())) baseAugs_.push_back(a);
    plat::log("blueprints: %u ships (%u player), %u weapons, %u drones, %u AE-only names", unsigned(ships_.size()),
              unsigned(playerShips_.size()), unsigned(weapons_.size()), unsigned(drones_.size()), unsigned(dlcNames_.size()));
    return !ships_.empty();
}

const WeaponBlueprint* Blueprints::weapon(const char* name) const {
    auto it = weapons_.find(name);
    return it == weapons_.end() ? nullptr : &it->second;
}

const ShipBlueprint* Blueprints::ship(const char* name) const {
    auto it = ships_.find(name);
    return it == ships_.end() ? nullptr : &it->second;
}

}  // namespace data
