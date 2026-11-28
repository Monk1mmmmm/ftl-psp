#include "data/blueprints.h"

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
// UNVERIFIED: exact AE override semantics (see docs/mechanics/blueprints.md).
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
        b.crewCount += amount;
        if (b.crewClass.empty()) b.crewClass = cls;
        for (int i = 0; i < amount; ++i) b.crewClasses.push_back(cls);
    }
    if (const core::XmlNode* wl = n->first("weaponList")) {
        b.missiles = wl->attrInt("missiles");
        for (const core::XmlNode* w = wl->first("weapon"); w; w = w->nextNamed("weapon")) b.weapons.push_back(str(w->attr("name")));
    }
    if (const core::XmlNode* dl = n->first("droneList")) {
        b.droneParts = dl->attrInt("drones");
        for (const core::XmlNode* d = dl->first("drone"); d; d = d->nextNamed("drone")) b.drones.push_back(str(d->attr("name")));
    }
    for (const core::XmlNode* a = n->first("aug"); a; a = a->nextNamed("aug")) b.augments.push_back(str(a->attr("name")));

    bool isPlayer = b.name.compare(0, 12, "PLAYER_SHIP_") == 0 && b.name != "PLAYER_SHIP_TUTORIAL";
    if (isPlayer && !ships_.count(b.name)) playerShips_.push_back(b.name);
    ships_[b.name] = std::move(b);
}

bool Blueprints::load(const core::Pak& pak) {
    for (const char* f : kFiles) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        const core::XmlNode* r = doc.ftl();
        for (const core::XmlNode* n = r->first("shipBlueprint"); n; n = n->nextNamed("shipBlueprint")) parseShip(n);
        for (const core::XmlNode* n = r->first("weaponBlueprint"); n; n = n->nextNamed("weaponBlueprint")) {
            WeaponBlueprint w;
            w.name = str(n->attr("name"));
            w.type = str(n->childText("type"));
            w.weaponArt = str(n->childText("weaponArt"));
            w.kind = w.type == "LASER" ? WeaponType::Laser : w.type == "MISSILES" ? WeaponType::Missile
                   : w.type == "BOMB" ? WeaponType::Bomb : w.type == "BEAM" ? WeaponType::Beam
                   : w.type == "BURST" ? WeaponType::Burst : WeaponType::Unknown;
            if (const core::XmlNode* t = n->first("title")) w.titleId = str(t->attr("id"));
            if (const core::XmlNode* t = n->first("short")) w.shortId = str(t->attr("id"));
            w.image = str(n->childText("image"));
            w.damage = n->childInt("damage");
            w.shots = n->childInt("shots", 1);
            w.sp = n->childInt("sp");
            w.ion = n->childInt("ion");
            w.sysDamage = n->childInt("sysDamage", -1);
            w.persDamage = n->childInt("persDamage", -1);
            w.fireChance = n->childInt("fireChance");
            w.breachChance = n->childInt("breachChance");
            w.stunChance = n->childInt("stunChance");
            if (const char* cd = n->childText("cooldown")) w.cooldown = float(atof(cd));
            w.power = n->childInt("power", 1);
            w.missiles = n->childInt("missiles");
            w.length = n->childInt("length");
            if (const char* sp = n->childText("speed")) w.speed = float(atof(sp));
            if (!w.name.empty()) weapons_[w.name] = w;
        }
    }
    std::sort(playerShips_.begin(), playerShips_.end());
    for (const auto& kv : ships_)
        if (kv.first.compare(0, 12, "PLAYER_SHIP_") != 0 && !kv.second.layout.empty()) enemyShips_.push_back(kv.first);
    std::sort(enemyShips_.begin(), enemyShips_.end());
    plat::log("blueprints: %u ships (%u player), %u weapons", unsigned(ships_.size()), unsigned(playerShips_.size()),
              unsigned(weapons_.size()));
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
