// Info cards for the ship screen and the store: title, the game's own description text, stats computed
// from the blueprint data (never copied wiki prose) and an icon reference.
#pragma once
#include <string>
#include <vector>

#include "core/pak.h"
#include "data/anims.h"
#include "data/blueprints.h"
#include "data/text_db.h"

namespace ui {

struct ItemCard {
    std::string title, desc;
    std::vector<std::string> stats;  // one "Label value" line each
    // Crew skills: icon (img/people/skill_*_white.png, tinted by level), name, level 0-2, XP toward the next level.
    struct SkillRow {
        std::string icon, name;
        int level = 0, xp = 0, step = 0;  // xp 0..2*step: green bar first step, yellow second
    };
    std::vector<SkillRow> skills;
    // Icon: a texture (PAK name) and the source frame in original art pixels (w/h 0 = whole texture).
    std::string icon;
    int srcX = 0, srcY = 0, srcW = 0, srcH = 0;
    std::string crewRace;  // crew-like drones (repair / anti-personnel): drawn as that crew sprite instead
    bool valid() const { return !title.empty(); }
};

struct ItemInfoSources {
    const data::Blueprints* bps = nullptr;
    const data::TextDb* text = nullptr;
    const data::AnimDb* anims = nullptr;
    const core::Pak* pak = nullptr;  // optional: picks the first existing art of a fallback list
};

ItemCard weaponCard(const ItemInfoSources& s, const data::WeaponBlueprint& w);
ItemCard droneCard(const ItemInfoSources& s, const data::DroneBlueprint& d);
// Augment or crew race by blueprint name; invalid card if unknown.
ItemCard augmentCard(const ItemInfoSources& s, const std::string& name);
ItemCard crewCard(const ItemInfoSources& s, const std::string& race);
// System at `level` (installed level; 0 = not installed) of `maxLevel`; upgradeCost < 0 = none.
ItemCard systemCard(const ItemInfoSources& s, data::SystemId id, int level, int maxLevel, int upgradeCost);
// Display name of a system (game text).
std::string systemTitle(const ItemInfoSources& s, data::SystemId id);
ItemCard reactorCard(int level, int upgradeCost);
// Any blueprint name (weapon, drone, augment, crew), e.g. cargo or a store entry.
ItemCard cardByName(const ItemInfoSources& s, const std::string& name);

}  // namespace ui
