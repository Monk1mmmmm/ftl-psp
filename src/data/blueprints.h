// Blueprint database (ships for now; weapons/drones/crew/augments later).
#pragma once
#include <stdint.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace core { class Pak; struct XmlNode; }

namespace data {

enum SystemId : int8_t {
    SYS_NONE = -1,
    SYS_SHIELDS, SYS_ENGINES, SYS_OXYGEN, SYS_WEAPONS, SYS_DRONES, SYS_MEDBAY, SYS_PILOT, SYS_SENSORS,
    SYS_DOORS, SYS_TELEPORTER, SYS_CLOAKING, SYS_ARTILLERY, SYS_BATTERY, SYS_CLONEBAY, SYS_MIND,
    SYS_HACKING,
    SYS_COUNT
};
const char* systemName(SystemId s);  // xml tag name, e.g. "shields"
SystemId systemFromName(const char* n);

struct ShipSystemDef {
    SystemId id = SYS_NONE;
    int room = -1;
    int power = 0;        // starting power level
    int maxPower = 0;     // "max" attribute if present
    bool start = false;   // installed at start
    std::string img;      // interior image name, e.g. "room_pilot" (may be empty)
    int slot = -1;        // station tile index in room (row-major), -1 = default
    char slotDir = 0;     // 'u','d','l','r', 0 = default
    std::string weapon;   // artillery: weapon blueprint it fires (one system per gun)
};

enum class WeaponType : uint8_t { Laser, Missile, Bomb, Beam, Burst, Unknown };

struct WeaponBlueprint {
    std::string name, type, weaponArt;
    WeaponType kind = WeaponType::Unknown;
    std::string titleId, shortId, image;  // image = projectile anim name
    std::string title, shortText;         // literal text (NOLOC blueprints)
    std::string descId, tooltipId, desc, tooltip;  // description / tooltip (text id, or literal)
    std::string tipId;  // <tip>: store info-box tip text id ("tip_laser")
    // sysDamage / persDamage are ADDED to damage (negative heals); crew hp = 15 per point.
    int damage = 0, shots = 1, sp = 0, ion = 0, sysDamage = 0, persDamage = 0;
    int fireChance = 0, breachChance = 0, stunChance = 0;  // x10 %
    float stun = 0;            // stun seconds (0 = default)
    float cooldown = 10;
    int power = 1, missiles = 0, length = 0;
    float speed = 0;
    int radius = 0;            // flak spread (original px)
    int burstProjectiles = 0;  // flak: real (non-fake) projectiles per shot
    int fakeProjectiles = 0;   // flak: cosmetic (fake="true") pieces per shot
    std::string fakeImage;     // flak: first fake projectile image
    std::string burstImage;    // flak: first real projectile image
    std::string explosion;     // impact anim (may be "explosion_random")
    int chargeLevels = 0;      // AE charge weapons: volleys stored
    float boostAmount = 0;     // chain weapons: cooldown reduction per volley
    int boostDamage = 0;       // chain damage weapons: damage (ion, for ion weapons) added per volley
    int boostCount = 0;        // max boosts
    bool hullBust = false;     // double hull damage on rooms without systems
    bool lockdown = false;
    bool droneTargetable = false;
    int cost = 0, rarity = 0;
    // Heal / repair bombs (negative crew or system damage): aimed at your own ship.
    bool support() const {
        return kind == WeaponType::Bomb && damage <= 0 && ion <= 0 && (persDamage < 0 || sysDamage < 0);
    }
    // Sound names (data/sounds.xml); one is picked at random per event.
    std::vector<std::string> launchSounds, hitShipSounds, hitShieldSounds, missSounds;
};

// Purchasable things without a richer struct: crew races, augments, systems.
struct ItemInfo {
    std::string name, titleId, title;
    std::string descId, desc;      // description (text id, or literal)
    std::vector<std::string> powerIds;  // crew: <powerList> text ids
    int cost = 0, rarity = 0;
    int maxPower = 0;              // systems: upgrade cap
    float value = 0;               // augments: <value> (chance / multiplier, per augment)
    bool hasValue = false;
    bool stackable = true;         // augments: <stackable> (every augment in the data has it)
    std::vector<int> upgradeCost;  // systems: [0] = cost to reach level 2, ...
};

enum class DroneType : uint8_t { Combat, Defense, Shield, ShipRepair, Repair, Battle, Boarder, Hacking, Unknown };

struct DroneBlueprint {
    std::string name, typeName, shortId, titleId, shortText, droneImage, weapon;
    std::string descId, desc;
    std::string tipId;  // <tip>: store info-box tip text id
    DroneType kind = DroneType::Unknown;
    std::string target;  // DEFENSE: "MISSILES" (default) / "LASERS" / "DRONES"
    int power = 1, level = 0;
    float cooldown = 1;  // seconds (XML is ms)
    float speed = 0;
    int cost = 0, rarity = 0;
};

struct ShipBlueprint {
    std::string name, layout, img;
    std::string cloakImage;  // <cloakImage> override: img/ship/<cloakImage>_cloak.png (default: img)
    std::string classId, nameId, descId;  // text ids (AE files use <name id=.../>)
    std::string classText, nameText;      // literal text if given inline
    std::vector<ShipSystemDef> systems;
    int health = 0, maxPower = 0;
    int weaponSlots = 4, droneSlots = 2;
    int crewCount = 0;
    std::string crewClass;
    std::vector<std::string> crewClasses;  // explicit <crewCount> entries expanded
    std::vector<std::string> weapons, drones, augments;
    int missiles = 0, droneParts = 0;
    // Enemy blueprints: random loadout from a blueprintList (see game/enemy_gen.h).
    std::string weaponLoad, droneLoad;
    int weaponCount = 0, droneCount = 0;  // "count" attribute, 0 = not given
    int crewMax = 0;
    const ShipSystemDef* system(SystemId id) const;
};

class Blueprints {
public:
    // Loads ship blueprints from the standard data files (later files override by name).
    bool load(const core::Pak& pak);
    const ShipBlueprint* ship(const char* name) const;
    const WeaponBlueprint* weapon(const char* name) const;
    const DroneBlueprint* drone(const char* name) const;
    // <blueprintList name=...> entries; nullptr if unknown.
    const std::vector<std::string>* list(const char* name) const;
    const ItemInfo* augment(const char* name) const;
    const ItemInfo* crew(const char* race) const;
    const ItemInfo* systemInfo(const char* name) const;  // system blueprint (install cost, etc.)
    // All weapons / drones / augments that can appear as rewards or in stores (rarity > 0), sorted by name.
    // Without Advanced Edition content: only those of the base game's files.
    const std::vector<const WeaponBlueprint*>& lootWeapons() const { return advanced_ ? lootWeapons_ : baseWeapons_; }
    const std::vector<const DroneBlueprint*>& lootDrones() const { return advanced_ ? lootDrones_ : baseDrones_; }
    const std::vector<const ItemInfo*>& lootAugments() const { return advanced_ ? lootAugs_ : baseAugs_; }

    // Advanced Edition content (docs/mechanics/advanced-edition.md). On (the default): list(X) gives
    // the AE list OVERRIDE_X where there is one. Off: the base lists and loot only. A lookup mode for
    // the run being played, not data: game::Run sets it on start / restore.
    void setAdvanced(bool on) const { advanced_ = on; }
    bool advanced() const { return advanced_; }
    // Defined only by the AE files (dlcBlueprints.xml / dlcBlueprintsOverwrite.xml): the Lanius,
    // the Type C ships, the AE weapons / drones / augments / systems and their lists.
    bool isAdvancedOnly(const char* name) const { return dlcNames_.count(name) != 0; }
    // A system that exists only with AE content: clone bay, hacking, mind control, backup battery.
    static bool advancedSystem(SystemId id);
    // Augment "value" (e.g. ENERGY_SHIELD = 2 layers); 0 if unknown.
    float augValue(const char* name) const;
    // Player ship names in stable order (base game, then AE variants).
    const std::vector<std::string>& playerShips() const { return playerShips_; }
    // Non-player ship blueprints (enemies, bosses), sorted.
    const std::vector<std::string>& enemyShips() const { return enemyShips_; }
    // Unit tests: register a synthetic blueprint (no PAK).
    void addShipForTest(const ShipBlueprint& b) { ships_[b.name] = b; }
    void addWeaponForTest(const WeaponBlueprint& w) { weapons_[w.name] = w; }

private:
    void parseShip(const core::XmlNode* n);
    std::unordered_map<std::string, ShipBlueprint> ships_;
    std::unordered_map<std::string, WeaponBlueprint> weapons_;
    std::unordered_map<std::string, DroneBlueprint> drones_;
    std::unordered_map<std::string, float> augs_;
    std::unordered_map<std::string, std::vector<std::string>> lists_;
    std::unordered_map<std::string, ItemInfo> augInfo_, crewInfo_, sysInfo_;
    std::vector<const WeaponBlueprint*> lootWeapons_;
    std::vector<const DroneBlueprint*> lootDrones_;
    std::vector<const ItemInfo*> lootAugs_;
    std::vector<const WeaponBlueprint*> baseWeapons_;
    std::vector<const DroneBlueprint*> baseDrones_;
    std::vector<const ItemInfo*> baseAugs_;
    std::unordered_set<std::string> dlcNames_;
    mutable bool advanced_ = true;
    void parseWeapon(const core::XmlNode* n);
    void parseDrone(const core::XmlNode* n);
    std::vector<std::string> playerShips_;
    std::vector<std::string> enemyShips_;
};

}  // namespace data
