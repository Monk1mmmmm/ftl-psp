// Game commands produced by the input layer. Game logic consumes these and never
// looks at buttons, so the control scheme stays swappable.
#pragma once
#include <stdint.h>

namespace ui {

enum class Cmd : uint8_t {
    None,
    TogglePause,
    OpenMenu,         // ship menu (upgrades / crew / cargo)
    OpenShip,         // R + Start: ship screen (upgrades, equipment, cargo, crew)
    SelectCrew,       // b=0: a = k-th own crew (0-7); b=1: same, add to selection; b=2: a = crew list index
    SelectAllCrew,
    Deselect,
    MoveCrew,         // a = room id (selected crew)
    PowerUp,          // a = system id (data::SystemId)
    PowerDown,        // a = system id
    ToggleWeapon,     // a = weapon slot 0-3
    ToggleDrone,      // a = drone slot 0-2
    ToggleAutofire,
    TargetRoom,       // a = room id on enemy ship
    ToggleDoor,       // a = door index
    OpenAllDoors,
    CloseAllDoors,
    ReturnToStations,
    Jump,             // FTL jump / open star map
    Cloak,
    TeleportSend,
    Hack,
    MindControl,
    Battery,
    RoomAction,       // a = room id: move selected crew there, or select (cycle) crew in it
    SaveStations,     // current crew positions become their stations
    CrewPower,        // Crystal lockdown: selected crew, else a = crew index / b = room id (-1 none);
                      // a = -2: b = enemy room id (our boarders there)
    BoardFocus,       // R tap with our crew aboard the enemy: select them (D-pad on enemy rooms)
};

struct Command {
    Cmd type = Cmd::None;
    int a = 0, b = 0;
};

const char* cmdName(Cmd c);

// What ToggleWeapon (R + face) does. With no enemy ship there is nothing to aim at, so it
// switches the weapon's power; with one: unpowered -> power + aim, powered -> aim, and a quick
// second press of the same key (double click) -> power off.
enum class WeaponPress : uint8_t { PowerOn, Aim, PowerOff };
inline WeaponPress weaponPress(bool powered, bool doubleClick, bool enemy) {
    if (!powered) return WeaponPress::PowerOn;
    return doubleClick || !enemy ? WeaponPress::PowerOff : WeaponPress::Aim;
}
constexpr uint64_t kDoubleClickUs = 400000;  // two presses of one weapon key closer than this = double click

// Fixed-size per-frame queue.
struct CommandQueue {
    static constexpr int kMax = 16;
    Command items[kMax];
    int count = 0;
    void push(Cmd t, int a = 0, int b = 0) {
        if (count < kMax) items[count++] = Command{t, a, b};
    }
    void clear() { count = 0; }
};

}  // namespace ui
