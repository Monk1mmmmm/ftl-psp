// Ship simulation state (M4): crew movement/pathing, doors, power.
// Positions in ship-grid pixels (35 px tiles, origin = layout grid origin).
// Rules and their sources: docs/mechanics/*.md (UNVERIFIED values marked there).
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "data/blueprints.h"
#include "core/rng.h"
#include "data/ship_layout.h"

namespace game {

constexpr int kMaxPath = 64;

enum class Facing : uint8_t { Down, Up, Left, Right };

// Per-race traits. UNVERIFIED values (docs/mechanics/crew.md).
struct RaceTraits {
    float maxHp = 100;
    float repairMul = 1;   // repair / breach-fixing speed
    float fireMul = 1;     // fire fighting speed
    float moveMul = 1;
    bool fireImmune = false;
    bool needsO2 = true;
    bool drainsO2 = false;  // lanius
};
RaceTraits raceTraits(const std::string& race);

struct Crew {
    std::string race;
    RaceTraits traits;
    float hp = 100;
    bool alive = true;
    bool working = false;  // fighting fire / fixing breach / repairing (plays type anim)
    int workX = -1, workY = -1;  // tile of the current job
    float x = 0, y = 0;  // grid px, tile center when standing
    int room = -1;
    int tileX = 0, tileY = 0;  // current/last tile
    int destX = 0, destY = 0;  // reserved destination tile
    int16_t pathX[kMaxPath], pathY[kMaxPath];
    int pathLen = 0, pathPos = 0;
    Facing facing = Facing::Down;
    bool moving = false;
    bool manning = false;  // standing at a station of a powered-or-not system
    float animTime = 0;
};

struct SystemState {
    data::SystemId id = data::SYS_NONE;
    int room = -1;
    int capacity = 0;  // installed bars (upgrade level)
    int power = 0;     // allocated bars
    int damage = 0;    // damaged bars
    bool subsystem = false;  // pilot/sensors/doors/battery: powered by own capacity, not reactor
    float damageAcc = 0;     // fractional damage from fire, converts to whole bars
    float repairProgress = 0;  // 0..1 toward fixing one damaged bar
    bool manned = false;       // a crew member is at the station (bonuses applied in combat, M5)
    int stationSlot = -1;    // tile index in room for manning, -1 none
    Facing stationDir = Facing::Down;
    int usable() const { return capacity - damage; }
};

struct DoorState {
    bool forcedOpen = false;  // player toggled open
    float passTimer = 0;      // >0 while crew walk through (auto-open)
    bool open() const { return forcedOpen || passTimer > 0; }
};

struct TileState {
    float fire = 0;    // fire strength 0..100 (0 = none)
    float breach = 0;  // breach integrity left to repair 0..100 (0 = none)
};

struct RoomState {
    float oxygen = 100;  // percent
};

struct WeaponState {
    const data::WeaponBlueprint* bp = nullptr;
    bool powered = false;
    float charge = 0;       // seconds charged toward bp->cooldown
    int targetRoom = -1;    // room id on the opposing ship
    bool autofire = false;
    int shotsLeft = 0;      // volley in progress
    float shotTimer = 0;
    bool charged() const { return bp && charge >= bp->cooldown; }
};

class Ship {
public:
    bool init(const data::ShipBlueprint& bp, const data::ShipLayout& layout,
              const data::Blueprints* bps = nullptr);  // bps needed for weapons
    void tick(float dt);

    // Commands
    // Sends crew to room; returns false if room full. Picks the station slot first if free.
    bool moveCrew(int crew, int roomId);
    bool powerUp(data::SystemId id);
    bool powerDown(data::SystemId id);
    void toggleDoor(int door);
    void setAllDoors(bool open);
    // Weapons (power is drawn from the weapons system, which draws from the reactor).
    bool setWeaponPowered(int i, bool on);
    void setWeaponTarget(int i, int roomId) {
        if (i >= 0 && i < int(weapons_.size())) weapons_[i].targetRoom = roomId;
    }
    void setAutofire(bool on) { autofire_ = on; }
    bool autofire() const { return autofire_; }
    std::vector<WeaponState>& weaponsMut() { return weapons_; }
    const std::vector<WeaponState>& weapons() const { return weapons_; }
    // Combat stats
    int hull() const { return hull_; }
    int hullMax() const { return hullMax_; }
    int missiles() const { return missiles_; }
    bool useMissiles(int n) {
        if (missiles_ < n) return false;
        missiles_ -= n;
        return true;
    }
    int shieldLayers() const { return shieldLayers_; }
    int shieldMax() const;
    float shieldCharge() const { return shieldCharge_; }  // 0..1 toward next layer
    bool popShield() {
        if (shieldLayers_ <= 0) return false;
        --shieldLayers_;
        return true;
    }
    int evasion() const;  // percent
    bool destroyed() const { return hull_ <= 0; }
    // Applies a hit to a room (hull, system, crew, fire/breach rolls).
    void takeHit(int roomId, const data::WeaponBlueprint& w);
    void damageCrewInRoom(int roomId, float hp);
    int randomSystemRoom();  // for AI targeting

    // Hazards (combat / events / dev menu).
    void startFire(int roomId);    // ignites a random tile of the room
    void breachRoom(int roomId);   // breaches a random tile of the room
    void damageSystemInRoom(int roomId, int bars = 1);

    // Queries
    const data::ShipLayout& layout() const { return layout_; }
    int crewCount() const { return int(crew_.size()); }
    const Crew& crew(int i) const { return crew_[i]; }
    const std::vector<SystemState>& systems() const { return systems_; }
    const SystemState* system(data::SystemId id) const;
    const SystemState* systemInRoom(int roomId) const;
    bool doorOpen(int door) const { return door >= 0 && door < int(doors_.size()) && doors_[door].open(); }
    int reactorMax() const { return reactorMax_; }
    float roomOxygen(int roomId) const;
    const TileState* tile(int tx, int ty) const;  // nullptr outside rooms
    int livingCrew() const;
    int reactorFree() const;

private:
    int roomAt(int tx, int ty) const;
    bool findPath(int sx, int sy, int dx, int dy, Crew& c) const;
    bool tileReserved(int tx, int ty, int exceptCrew) const;
    int doorBetween(int ax, int ay, int bx, int by) const;  // door index or -1
    void updateManning(Crew& c);
    void tickOxygen(float dt);
    void tickFire(float dt);
    void tickCrewHazards(float dt);
    void tickJobs(float dt);
    int roomIndex(int roomId) const;
    TileState* tileMut(int tx, int ty);
    bool walkTo(Crew& c, int tx, int ty);  // path within ship; no reservation change

    data::ShipLayout layout_;
    std::vector<Crew> crew_;
    std::vector<SystemState> systems_;
    std::vector<DoorState> doors_;
    int reactorMax_ = 0;
    // tile -> room lookup over room bounds
    int gx0_ = 0, gy0_ = 0, gw_ = 0, gh_ = 0;
    std::vector<int16_t> grid_;
    std::vector<TileState> tiles_;  // same indexing as grid_
    std::vector<RoomState> rooms_;  // parallel to layout_.rooms
    core::Rng rng_{0x5eed};
    float fireSpreadAcc_ = 0;
    std::vector<WeaponState> weapons_;
    bool autofire_ = false;
    int hull_ = 0, hullMax_ = 0, missiles_ = 0;
    int shieldLayers_ = 0;
    float shieldCharge_ = 0;
    void tickCombatSystems(float dt);
};

const char* facingName(Facing f);  // "down","up","left","right"

}  // namespace game
