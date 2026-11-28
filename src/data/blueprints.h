// Blueprint database (ships for now; weapons/drones/crew/augments later).
#pragma once
#include <stdint.h>

#include <string>
#include <unordered_map>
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
};

enum class WeaponType : uint8_t { Laser, Missile, Bomb, Beam, Burst, Unknown };

struct WeaponBlueprint {
    std::string name, type, weaponArt;
    WeaponType kind = WeaponType::Unknown;
    std::string titleId, shortId, image;  // image = projectile anim name
    int damage = 0, shots = 1, sp = 0, ion = 0, sysDamage = -1, persDamage = -1;
    int fireChance = 0, breachChance = 0, stunChance = 0;  // x10 %
    float cooldown = 10;
    int power = 1, missiles = 0, length = 0;
    float speed = 0;
};

struct ShipBlueprint {
    std::string name, layout, img;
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
    const ShipSystemDef* system(SystemId id) const;
};

class Blueprints {
public:
    // Loads ship blueprints from the standard data files (later files override by name).
    bool load(const core::Pak& pak);
    const ShipBlueprint* ship(const char* name) const;
    const WeaponBlueprint* weapon(const char* name) const;
    // Player ship names in stable order (base game, then AE variants).
    const std::vector<std::string>& playerShips() const { return playerShips_; }
    // Non-player ship blueprints (enemies, bosses), sorted.
    const std::vector<std::string>& enemyShips() const { return enemyShips_; }

private:
    void parseShip(const core::XmlNode* n);
    std::unordered_map<std::string, ShipBlueprint> ships_;
    std::unordered_map<std::string, WeaponBlueprint> weapons_;
    std::vector<std::string> playerShips_;
    std::vector<std::string> enemyShips_;
};

}  // namespace data
