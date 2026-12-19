// Hybrid control scheme: nub = free cursor, D-pad = snap between targets,
// face buttons act on the hovered target, shoulder+face = shortcuts.
// Mapping is documented in docs/controls.md.
#pragma once
#include <stdint.h>

#include "platform/platform.h"
#include "ui/commands.h"

namespace ui {

enum class TargetKind : uint8_t { None, Room, Crew, Door, Button, Weapon, System, EnemyRoom };
constexpr int kButtonJump = 0;  // TargetKind::Button id of the HUD's FTL jump button (X = Cmd::Jump)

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
    void setCursor(float x, float y) { cx_ = x; cy_ = y; lockKind_ = TargetKind::None; lockId_ = -1; }
    void setCursorSpeed(float pxPerFrame) { speed_ = pxPerFrame; }
    // What the D-pad jumps between. L tap (press+release alone) toggles Rooms <-> Doors and puts the cursor on the nearest target of the new kind (always on the own ship).
    // L means own ship: releasing L after any use without R brings the cursor back to the own ship
    // (also while aiming, where R then returns the D-pad to the enemy).
    enum class DpadMode : uint8_t { Rooms, Doors };
    // Weapon targeting: D-pad jumps between enemy rooms, X on an enemy room = TargetRoom.
    void setTargeting(bool on) {
        if ((on && !targeting_) || (!on && ownFocus_)) {
            lockKind_ = TargetKind::None;
            lockId_ = -1;
        }
        if (!on) ownFocus_ = false;
        targeting_ = on;
    }
    bool targeting() const { return targeting_; }
    // Beam direction pick: X confirms anywhere (TargetRoom with a = -1 off the enemy rooms).
    // (px, py) = the beam start on screen. The nub then points the beam instead of moving the cursor:
    // pushed past kBeamPush it puts the cursor on the beam line, kBeamRadius px from the start in the
    // stick's direction (snapped to the nearest 45 degrees when within kBeamSnapDeg). The stick must
    // come back to centre once first, so the push that moved the cursor to the start doesn't count.
    // Letting go keeps the direction; the D-pad still jumps to enemy rooms (beam points at that room).
    void setBeamAim(bool on, float px = 0, float py = 0) {
        if (on && !beamAim_) {
            beamNeutral_ = beamStick_ = false;
        }
        beamAim_ = on;
        beamPx_ = px;
        beamPy_ = py;
    }
    bool beamStick() const { return beamAim_ && beamStick_; }
    // Option (Settings: "Nub aims beams"); off = the nub moves the cursor freely here too, as elsewhere.
    void setBeamStickEnabled(bool on) { beamStickOn_ = on; }  // direction set by the nub
    static constexpr float kBeamPush = 0.6f;     // fraction of full deflection that aims
    static constexpr float kBeamNeutral = 0.3f;  // below this the stick counts as centred
    static constexpr float kBeamRadius = 44.0f;
    static constexpr float kBeamSnapDeg = 6.0f;
    // Teleporter "teleport from" picked: X confirms anywhere (Cmd::TeleportRecall), no aiming.
    void setRecallArmed(bool on) { recallArmed_ = on; }
    // While aiming: L moved the D-pad to own rooms (R moves it back to enemy rooms).
    bool ownFocus() const { return ownFocus_; }
    DpadMode dpadMode() const { return dpadMode_; }
    // Our crew aboard the enemy (not drones, not mind controlled): room of the first one, -1 none.
    // R tap alone then controls them: D-pad on enemy rooms, X on a room selects / moves them,
    // L brings the D-pad home.
    void setBoarderRoom(int room) { boarderRoom_ = room; }
    bool enemyFocus() const { return enemyFocus_; }
    static const char* dpadModeName(DpadMode m) {
        return m == DpadMode::Rooms ? "Rooms" : "Doors";
    }

private:
    int snap(const TargetSet& t, int dx, int dy) const;
    TargetKind dpadKind() const;
    int current(const TargetSet& t) const;          // target the cursor is on now, -1 none
    void focus(const TargetSet& t, TargetKind want);  // cursor to the nearest target of a kind
    void focusId(const TargetSet& t, TargetKind want, int id);  // that target, else the nearest of the kind

    float cx_ = plat::kScreenW / 2, cy_ = plat::kScreenH / 2;
    int hover_ = -1;
    int repeatFrames_ = 0;
    bool selectDown_ = false;   // saw the Select press (ignore releases of presses made elsewhere)
    bool selectChord_ = false;  // Select was used as a modifier during this hold
    TargetKind lockKind_ = TargetKind::None;  // D-pad focus stays on this target until the nub moves
    int lockId_ = -1;
    DpadMode dpadMode_ = DpadMode::Rooms;
    bool lDown_ = false, lChord_ = false, lWithR_ = false;
    bool rDown_ = false, rWithL_ = false, rOpened_ = false, rChord_ = false;
    int boarderRoom_ = -1;
    bool enemyFocus_ = false;  // D-pad on enemy rooms to order our boarders (R tap)  // rOpened_: R+Start opened the ship screen
    bool targeting_ = false;
    bool beamAim_ = false;
    bool beamStickOn_ = true;
    bool beamNeutral_ = false;  // stick seen centred since the direction pick started
    bool beamStick_ = false;    // the cursor sits on the stick-aimed beam line
    float beamPx_ = 0, beamPy_ = 0, beamDx_ = 1, beamDy_ = 0;  // start (screen px), smoothed direction
    bool beamStickAim(float ax, float ay);  // nub -> beam direction; true = handled the nub
    bool recallArmed_ = false;
    bool ownFocus_ = false;
    float speed_ = 1.5f;
    bool triArmed_ = false;  // L+R+Triangle pressed: tap = return to stations, hold = save stations
    int triHold_ = 0;
    static constexpr int kSaveHoldFrames = 45;
};

}  // namespace ui
