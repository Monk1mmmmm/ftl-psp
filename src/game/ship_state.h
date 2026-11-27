// Ship simulation state (M4): crew movement/pathing, doors, power.
// Positions in ship-grid pixels (35 px tiles, origin = layout grid origin).
// Rules and their sources: docs/mechanics/*.md (UNVERIFIED values marked there).
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "data/blueprints.h"
#include "data/ship_layout.h"

namespace game {

constexpr int kMaxPath = 64;

enum class Facing : uint8_t { Down, Up, Left, Right };

struct Crew {
    std::string race;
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
    int stationSlot = -1;    // tile index in room for manning, -1 none
    Facing stationDir = Facing::Down;
    int usable() const { return capacity - damage; }
};

struct DoorState {
    bool forcedOpen = false;  // player toggled open
    float passTimer = 0;      // >0 while crew walk through (auto-open)
    bool open() const { return forcedOpen || passTimer > 0; }
};

class Ship {
public:
    bool init(const data::ShipBlueprint& bp, const data::ShipLayout& layout);
    void tick(float dt);

    // Commands
    // Sends crew to room; returns false if room full. Picks the station slot first if free.
    bool moveCrew(int crew, int roomId);
    bool powerUp(data::SystemId id);
    bool powerDown(data::SystemId id);
    void toggleDoor(int door);
    void setAllDoors(bool open);

    // Queries
    const data::ShipLayout& layout() const { return layout_; }
    int crewCount() const { return int(crew_.size()); }
    const Crew& crew(int i) const { return crew_[i]; }
    const std::vector<SystemState>& systems() const { return systems_; }
    const SystemState* system(data::SystemId id) const;
    const SystemState* systemInRoom(int roomId) const;
    bool doorOpen(int door) const { return door >= 0 && door < int(doors_.size()) && doors_[door].open(); }
    int reactorMax() const { return reactorMax_; }
    int reactorFree() const;

private:
    int roomAt(int tx, int ty) const;
    bool findPath(int sx, int sy, int dx, int dy, Crew& c) const;
    bool tileReserved(int tx, int ty, int exceptCrew) const;
    int doorBetween(int ax, int ay, int bx, int by) const;  // door index or -1
    void updateManning(Crew& c);

    data::ShipLayout layout_;
    std::vector<Crew> crew_;
    std::vector<SystemState> systems_;
    std::vector<DoorState> doors_;
    int reactorMax_ = 0;
    // tile -> room lookup over room bounds
    int gx0_ = 0, gy0_ = 0, gw_ = 0, gh_ = 0;
    std::vector<int16_t> grid_;
};

const char* facingName(Facing f);  // "down","up","left","right"

}  // namespace game
