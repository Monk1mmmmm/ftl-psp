// Hybrid control scheme: nub = free cursor, D-pad = snap between targets,
// face buttons act on the hovered target, shoulder+face = shortcuts.
// Mapping is documented in docs/controls.md.
#pragma once
#include <stdint.h>

#include "platform/platform.h"
#include "ui/commands.h"

namespace ui {

enum class TargetKind : uint8_t { None, Room, Crew, Door, Button, Weapon, System, EnemyRoom };

struct Target {
    TargetKind kind = TargetKind::None;
    int id = 0;               // room id / crew index / button id ...
    int sysId = -1;           // system in room, if any (for power shortcuts)
    float x, y, w, h;         // screen rect
    int priority = 0;         // higher wins when rects overlap (crew > door > room)
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// Targets registered by the screen each frame (cleared by the screen).
struct TargetSet {
    static constexpr int kMax = 160;
    Target items[kMax];
    int count = 0;
    void clear() { count = 0; }
    void add(const Target& t) {
        if (count < kMax) items[count++] = t;
    }
    // Highest-priority target under point, or -1.
    int hit(float px, float py) const;
};

class HybridInput {
public:
    // Translate input into commands; moves the cursor. `targets` = this frame's targets.
    void update(const plat::InputState& in, const TargetSet& targets, CommandQueue& out);

    float cursorX() const { return cx_; }
    float cursorY() const { return cy_; }
    int hovered() const { return hover_; }  // index into targets, -1 none
    void setCursor(float x, float y) { cx_ = x; cy_ = y; }
    void setCursorSpeed(float pxPerFrame) { speed_ = pxPerFrame; }
    // What the D-pad jumps between. L tap (press+release alone) cycles Rooms -> Doors (-> Systems if
    // enabled) and puts the cursor on the nearest target of the new kind (always on the own ship).
    enum class DpadMode : uint8_t { Rooms, Doors, Systems };
    // Systems mode (power-bar columns) is only in the cycle when enabled in settings.
    // Weapon targeting: D-pad jumps between enemy rooms, X on an enemy room = TargetRoom.
    void setTargeting(bool on) {
        if (on && !targeting_) {
            lockKind_ = TargetKind::None;
            lockId_ = -1;
        }
        targeting_ = on;
    }
    bool targeting() const { return targeting_; }
    // Aiming a weapon that also works on our own ship (lockdown bomb): an L tap moves the D-pad
    // between enemy rooms (default) and own rooms.
    void setOwnToggle(bool allowed) {
        if (!allowed && ownFocus_) {
            ownFocus_ = false;
            lockKind_ = TargetKind::None;
            lockId_ = -1;
        }
        ownToggle_ = allowed;
    }
    bool ownFocus() const { return ownFocus_; }
    void setSystemsMode(bool on) {
        systemsMode_ = on;
        if (!on && dpadMode_ == DpadMode::Systems) dpadMode_ = DpadMode::Rooms;
    }
    DpadMode dpadMode() const { return dpadMode_; }
    static const char* dpadModeName(DpadMode m) {
        return m == DpadMode::Rooms ? "Rooms" : m == DpadMode::Doors ? "Doors" : "Systems";
    }

private:
    int snap(const TargetSet& t, int dx, int dy) const;
    TargetKind dpadKind() const;

    float cx_ = plat::kScreenW / 2, cy_ = plat::kScreenH / 2;
    int hover_ = -1;
    int repeatFrames_ = 0;
    bool selectDown_ = false;   // saw the Select press (ignore releases of presses made elsewhere)
    bool selectChord_ = false;  // Select was used as a modifier during this hold
    TargetKind lockKind_ = TargetKind::None;  // D-pad focus stays on this target until the nub moves
    int lockId_ = -1;
    DpadMode dpadMode_ = DpadMode::Rooms;
    bool lDown_ = false, lChord_ = false;
    bool systemsMode_ = false;
    bool targeting_ = false;
    bool ownToggle_ = false, ownFocus_ = false;
    float speed_ = 2.5f;
    bool triArmed_ = false;  // L+R+Triangle pressed: tap = return to stations, hold = save stations
    int triHold_ = 0;
    static constexpr int kSaveHoldFrames = 45;
};

}  // namespace ui
