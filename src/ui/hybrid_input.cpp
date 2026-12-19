#include "ui/hybrid_input.h"

#include <math.h>

namespace ui {

const char* cmdName(Cmd c) {
    static const char* const kNames[] = {
        "None", "TogglePause", "OpenMenu", "OpenShip", "SelectCrew", "SelectAllCrew", "Deselect", "MoveCrew",
        "PowerUp", "PowerDown", "ToggleWeapon", "ToggleDrone", "ToggleAutofire", "TargetRoom", "ToggleDoor",
        "OpenAllDoors", "CloseAllDoors", "ReturnToStations", "Jump", "Cloak", "TeleportSend", "Hack",
        "MindControl", "Battery", "RoomAction", "SaveStations", "CrewPower", "BoardFocus", "TeleportRecall",
    };
    unsigned i = unsigned(c);
    return i < sizeof kNames / sizeof kNames[0] ? kNames[i] : "?";
}

int TargetSet::hit(float px, float py) const {
    int best = -1;
    for (int i = 0; i < count; ++i) {
        if (!items[i].contains(px, py)) continue;
        if (best < 0 || items[i].priority > items[best].priority) best = i;
    }
    return best;
}

TargetKind HybridInput::dpadKind() const {
    return targeting_ ? (ownFocus_ ? TargetKind::Room : TargetKind::EnemyRoom)
         : enemyFocus_ ? TargetKind::EnemyRoom
         : dpadMode_ == DpadMode::Rooms ? TargetKind::Room
                                        : TargetKind::Door;
}

int HybridInput::current(const TargetSet& t) const {
    if (lockKind_ != TargetKind::None)
        for (int i = 0; i < t.count; ++i)
            if (t.items[i].kind == lockKind_ && t.items[i].id == lockId_) return i;
    return t.hit(cx_, cy_);
}

void HybridInput::focusId(const TargetSet& t, TargetKind want, int id) {
    for (int i = 0; i < t.count; ++i)
        if (t.items[i].kind == want && t.items[i].id == id) {
            cx_ = t.items[i].cx();
            cy_ = t.items[i].cy();
            lockKind_ = want;
            lockId_ = id;
            return;
        }
    focus(t, want);
}

void HybridInput::focus(const TargetSet& t, TargetKind want) {
    int best = -1;
    float bd = 1e18f;
    for (int i = 0; i < t.count; ++i) {
        const Target& g = t.items[i];
        if (g.kind != want) continue;
        const float vx = g.cx() - cx_, vy = g.cy() - cy_, d = vx * vx + vy * vy;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    lockKind_ = TargetKind::None;
    lockId_ = -1;
    if (best < 0) return;
    cx_ = t.items[best].cx();
    cy_ = t.items[best].cy();
    lockKind_ = want;
    lockId_ = t.items[best].id;
}

int HybridInput::snap(const TargetSet& t, int dx, int dy) const {
    // D-pad moves between targets of ONE kind (current DpadMode) so it's predictable.
    const TargetKind want = dpadKind();
    // 1) Targets directly beside the current one: entirely on the pressed side and overlapping it
    //    across the direction (e.g. left/right between two rooms that share a wide room above:
    //    the wide room is not beside either, so it isn't picked). Nearest edge gap wins.
    float fx = cx_, fy = cy_, fw = 0, fh = 0;  // "from" rect: the locked target, else the cursor
    for (int i = 0; i < t.count; ++i)
        if (t.items[i].kind == lockKind_ && t.items[i].id == lockId_) {
            fx = t.items[i].x;
            fy = t.items[i].y;
            fw = t.items[i].w;
            fh = t.items[i].h;
            break;
        }
    int best = -1;
    float bestScore = 1e9f;
    const float eps = 1.5f;  // adjacent rooms share an edge pixel or two
    for (int i = 0; i < t.count; ++i) {
        const Target& g = t.items[i];
        if (g.kind != want || (g.kind == lockKind_ && g.id == lockId_)) continue;
        float gap;
        bool overlap;
        if (dx) {
            gap = dx > 0 ? g.x - (fx + fw) : fx - (g.x + g.w);
            overlap = g.y < fy + fh - eps && g.y + g.h > fy + eps;
            if (fh == 0) overlap = g.y <= fy && fy < g.y + g.h;
        } else {
            gap = dy > 0 ? g.y - (fy + fh) : fy - (g.y + g.h);
            overlap = g.x < fx + fw - eps && g.x + g.w > fx + eps;
            if (fw == 0) overlap = g.x <= fx && fx < g.x + g.w;
        }
        if (gap < -eps || !overlap) continue;
        // Tie-break: closest to the cursor across the direction.
        const float across = dx ? fabsf(g.cy() - cy_) : fabsf(g.cx() - cx_);
        const float score = gap + 0.01f * across;
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    if (best >= 0) return best;
    // 2) Otherwise the nearest centre in a cone around the direction.
    for (int i = 0; i < t.count; ++i) {
        const Target& g = t.items[i];
        if (g.kind != want || (g.kind == lockKind_ && g.id == lockId_)) continue;
        float vx = g.cx() - cx_, vy = g.cy() - cy_;
        float along = vx * dx + vy * dy;
        float perp = fabsf(vx * dy - vy * dx);
        if (along <= 1.0f || perp > along * 1.8f) continue;
        float score = along + 2.0f * perp;
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

bool HybridInput::beamStickAim(float ax, float ay) {
    if (!beamStickOn_) beamStick_ = false;
    if (!beamAim_ || !targeting_ || ownFocus_ || !beamStickOn_) return false;
    const float r = sqrtf(ax * ax + ay * ay);
    if (r < kBeamNeutral) beamNeutral_ = true;
    if (beamNeutral_ && r >= kBeamPush) {
        const float ux = ax / r, uy = ay / r;
        if (!beamStick_) {
            beamDx_ = ux;
            beamDy_ = uy;
        } else {  // light smoothing against nub jitter (settles in ~5 frames)
            beamDx_ += (ux - beamDx_) * 0.45f;
            beamDy_ += (uy - beamDy_) * 0.45f;
            const float l = sqrtf(beamDx_ * beamDx_ + beamDy_ * beamDy_);
            if (l > 0.001f) {
                beamDx_ /= l;
                beamDy_ /= l;
            } else {
                beamDx_ = ux;
                beamDy_ = uy;
            }
        }
        beamStick_ = true;
        lockKind_ = TargetKind::None;
        lockId_ = -1;
    }
    if (beamStick_) {  // every frame: the start can move with the enemy view
        float dx = beamDx_, dy = beamDy_;
        const float step = 0.78539816f, a = atan2f(dy, dx), n = roundf(a / step) * step;
        if (fabsf(a - n) < kBeamSnapDeg * 0.017453293f) {  // rooms line up on the grid: snap to it
            dx = cosf(n);
            dy = sinf(n);
            if (fabsf(dx) < 1e-4f) dx = 0;
            if (fabsf(dy) < 1e-4f) dy = 0;
        }
        // Stay on screen: shorten the radius to where the line leaves it.
        float t = kBeamRadius;
        if (dx > 0) t = fminf(t, (plat::kScreenW - 1 - beamPx_) / dx);
        if (dx < 0) t = fminf(t, -beamPx_ / dx);
        if (dy > 0) t = fminf(t, (plat::kScreenH - 1 - beamPy_) / dy);
        if (dy < 0) t = fminf(t, -beamPy_ / dy);
        if (t < 4) t = 4;  // the clamp below may bend it, but the start is well inside the screen
        cx_ = beamPx_ + dx * t;
        cy_ = beamPy_ + dy * t;
    }
    return true;  // the nub aims here; it never moves the cursor freely
}

void HybridInput::update(const plat::InputState& in, const TargetSet& targets, CommandQueue& out) {
    using namespace plat;
    const bool L = in.held & BTN_L, R = in.held & BTN_R;

    // L = own ship, R = enemy ship. Both act on release, so L+X combos still see the target that
    // was under the cursor, and L+R (ship actions) moves nothing.
    if (in.pressed & BTN_L) {
        lDown_ = true;
        lChord_ = lWithR_ = false;
    }
    if (in.pressed & BTN_R) {
        rDown_ = true;
        rWithL_ = rChord_ = false;
        rOpened_ = false;
    }
    if (L && R) lWithR_ = rWithL_ = true;
    if (L && (in.pressed & ~BTN_L)) lChord_ = true;
    if (R && (in.pressed & ~BTN_R)) rChord_ = true;
    if (boarderRoom_ < 0) enemyFocus_ = false;  // nobody left aboard the enemy
    if (in.released & BTN_L) {
        if (lDown_ && !lWithR_) {
            const int c = current(targets);
            const TargetKind k = c >= 0 ? targets.items[c].kind : TargetKind::None;
            const bool onOwn = k == TargetKind::Room || k == TargetKind::Crew || k == TargetKind::Door ||
                               k == TargetKind::System;
            if (targeting_) {  // aiming: D-pad over to own rooms
                if (!ownFocus_) {
                    lockKind_ = TargetKind::None;
                    lockId_ = -1;
                }
                ownFocus_ = true;
                if (!onOwn) focus(targets, TargetKind::Room);
            } else if (enemyFocus_) {  // controlling boarders: L brings the D-pad home, same mode
                enemyFocus_ = false;
                if (!onOwn) focus(targets, dpadKind());
            } else if (!lChord_) {  // tap alone: next D-pad mode, nearest target of it
                dpadMode_ = dpadMode_ == DpadMode::Rooms ? DpadMode::Doors : DpadMode::Rooms;
                focus(targets, dpadKind());
            } else if (!onOwn) {  // after an L combo: come home
                focus(targets, dpadKind());
            }
        }
        lDown_ = false;
    }
    if (in.released & BTN_R) {
        if (rDown_ && !rWithL_ && !rOpened_ && ownFocus_) {  // back to the enemy after L
            const int c = current(targets);
            ownFocus_ = false;
            if (c >= 0 && targets.items[c].kind == TargetKind::EnemyRoom) {
                lockKind_ = TargetKind::None;
                lockId_ = -1;
            } else {
                focus(targets, TargetKind::EnemyRoom);
            }
        } else if (rDown_ && !rWithL_ && !rOpened_ && !rChord_ && !targeting_ && boarderRoom_ >= 0) {
            // R tap alone with our crew aboard the enemy: control them (cursor on their room).
            enemyFocus_ = true;
            focusId(targets, TargetKind::EnemyRoom, boarderRoom_);
            out.push(Cmd::BoardFocus);
        }
        rDown_ = false;
    }

    // Free cursor: quadratic response. Beam direction pick: the nub points the beam instead.
    const float ax = in.ax / 127.0f, ay = in.ay / 127.0f;
    if (!beamStickAim(ax, ay)) {
        if (ax != 0 || ay != 0) {
            lockKind_ = TargetKind::None;
            lockId_ = -1;
        }
        cx_ += ax * fabsf(ax) * speed_;
        cy_ += ay * fabsf(ay) * speed_;
    }

    // D-pad snap (with auto-repeat).
    int dx = (in.held & BTN_RIGHT ? 1 : 0) - (in.held & BTN_LEFT ? 1 : 0);
    int dy = (in.held & BTN_DOWN ? 1 : 0) - (in.held & BTN_UP ? 1 : 0);
    bool dirPressed = in.pressed & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT);
    if (dx || dy) ++repeatFrames_;
    else repeatFrames_ = 0;
    if ((dirPressed || (repeatFrames_ > 18 && repeatFrames_ % 6 == 0)) && !L && !R && !(in.held & BTN_SELECT)) {
        int s = (dx && dy) ? -1 : snap(targets, dx, dy);
        if (s >= 0) {
            beamStick_ = false;  // D-pad on a room: the beam points at it until the nub is pushed again
            cx_ = targets.items[s].cx();
            cy_ = targets.items[s].cy();
            lockKind_ = targets.items[s].kind;
            lockId_ = targets.items[s].id;
        }
    }
    if (cx_ < 0) cx_ = 0;
    if (cy_ < 0) cy_ = 0;
    if (cx_ > kScreenW - 1) cx_ = kScreenW - 1;
    if (cy_ > kScreenH - 1) cy_ = kScreenH - 1;
    hover_ = -1;
    if (lockKind_ != TargetKind::None)
        for (int i = 0; i < targets.count; ++i)
            if (targets.items[i].kind == lockKind_ && targets.items[i].id == lockId_) hover_ = i;
    if (hover_ < 0) {
        lockKind_ = TargetKind::None;
        lockId_ = -1;
        hover_ = targets.hit(cx_, cy_);
    }
    const Target* h = hover_ >= 0 ? &targets.items[hover_] : nullptr;

    // ---- Layered shortcuts (docs/controls.md) ----
    static const uint32_t kFace[4] = {BTN_CROSS, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE};
    static const uint32_t kDir[4] = {BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT};
    const bool S = in.held & BTN_SELECT;
    // Select tap (pressed and released with nothing else) opens the menu.
    if (in.pressed & BTN_SELECT) {
        selectDown_ = true;
        selectChord_ = false;
    }
    if (S && (in.pressed & ~BTN_SELECT)) selectChord_ = true;
    if (in.released & BTN_SELECT) {
        if (selectDown_ && !selectChord_) out.push(Cmd::OpenMenu);
        selectDown_ = false;
    }

    // L+R+Triangle: tap = return to stations, hold ~0.75 s = save current positions as stations.
    // Fires on release (or at the hold threshold) so the two never both happen.
    if (triArmed_) {
        if ((in.held & BTN_TRIANGLE) && ++triHold_ == kSaveHoldFrames) {
            out.push(Cmd::SaveStations);
            triArmed_ = false;
        } else if (!(in.held & BTN_TRIANGLE)) {
            out.push(Cmd::ReturnToStations);
            triArmed_ = false;
        }
    }

    if (L && (in.pressed & BTN_SELECT)) {  // L then Select: crew power (no menu on release)
        selectChord_ = true;
        const bool enemyRoom = h && h->kind == TargetKind::EnemyRoom;
        out.push(Cmd::CrewPower, enemyRoom ? -2 : h && h->kind == TargetKind::Crew ? h->id : -1,
                 enemyRoom || (h && h->kind == TargetKind::Room) ? h->id : -1);
    }
    if (S) {  // Select held: system power
        // System ids = data::SystemId: shields 0, engines 1, oxygen 2, medbay 5.
        if (in.pressed & BTN_TRIANGLE) out.push(Cmd::PowerUp, 0);
        if (in.pressed & BTN_CROSS) out.push(Cmd::PowerDown, 0);
        if (in.pressed & BTN_SQUARE) out.push(Cmd::PowerUp, 1);
        if (in.pressed & BTN_CIRCLE) out.push(Cmd::PowerDown, 1);
        if (in.pressed & BTN_UP) out.push(Cmd::PowerUp, 2);
        if (in.pressed & BTN_DOWN) out.push(Cmd::PowerDown, 2);
        if (in.pressed & BTN_RIGHT) out.push(Cmd::PowerUp, 5);
        if (in.pressed & BTN_LEFT) out.push(Cmd::PowerDown, 5);
        return;
    }
    if (L && R) {  // ship actions
        if (in.pressed & BTN_CROSS) out.push(Cmd::Jump);
        if (in.pressed & BTN_SQUARE) out.push(Cmd::OpenAllDoors);
        if (in.pressed & BTN_CIRCLE) out.push(Cmd::CloseAllDoors);
        if (in.pressed & BTN_TRIANGLE) {
            triArmed_ = true;
            triHold_ = 0;
        }
        if (in.pressed & BTN_UP) out.push(Cmd::Cloak);
        if (in.pressed & BTN_DOWN) out.push(Cmd::TeleportSend);
        if (in.pressed & BTN_LEFT) out.push(Cmd::Hack);
        if (in.pressed & BTN_RIGHT) out.push(Cmd::MindControl);
        // A newly started aim begins on enemy rooms.
        if (in.pressed & (BTN_DOWN | BTN_LEFT | BTN_RIGHT)) ownFocus_ = false;
        if (in.pressed & BTN_START) out.push(Cmd::Battery);
        return;
    }
    if (R) {  // weapons / drones
        for (int i = 0; i < 4; ++i)
            if (in.pressed & kFace[i]) out.push(Cmd::ToggleWeapon, i);
        for (int i = 0; i < 3; ++i)
            if (in.pressed & kDir[i]) out.push(Cmd::ToggleDrone, i);
        if (in.pressed & BTN_LEFT) out.push(Cmd::ToggleAutofire);
        if (in.pressed & BTN_START) {  // ship screen; R's release must not also move the focus
            out.push(Cmd::OpenShip);
            rOpened_ = true;
        }
        return;
    }
    if (L) {  // crew
        for (int i = 0; i < 4; ++i)
            if (in.pressed & kFace[i]) out.push(Cmd::SelectCrew, i);
        for (int i = 0; i < 4; ++i)
            if (in.pressed & kDir[i]) out.push(Cmd::SelectCrew, 4 + i);
        if (in.pressed & BTN_START) out.push(Cmd::SelectAllCrew);
        return;
    }

    // ---- Base layer ----
    if (in.pressed & BTN_START) out.push(Cmd::TogglePause);
    if (in.pressed & BTN_CROSS) {
        if (recallArmed_) out.push(Cmd::TeleportRecall);
        else if (beamAim_ && targeting_ && !ownFocus_ && !(h && h->kind == TargetKind::EnemyRoom))
            out.push(Cmd::TargetRoom, -1);
        else if (!h) out.push(Cmd::Deselect);
        else if (h->kind == TargetKind::Crew) out.push(Cmd::SelectCrew, h->id, 2);  // direct index
        else if (h->kind == TargetKind::Room) out.push(Cmd::RoomAction, h->id);  // move selected crew, else select crew in room
        else if (h->kind == TargetKind::Door) out.push(Cmd::ToggleDoor, h->id);
        else if (h->kind == TargetKind::EnemyRoom) out.push(Cmd::TargetRoom, h->id);
        else if (h->kind == TargetKind::Button && h->id == kButtonJump) out.push(Cmd::Jump);
    }
    if (in.pressed & BTN_CIRCLE) out.push(Cmd::Deselect);
    if (h && h->sysId >= 0) {
        if (in.pressed & BTN_TRIANGLE) out.push(Cmd::PowerUp, h->sysId);
        if (in.pressed & BTN_SQUARE) out.push(Cmd::PowerDown, h->sysId);
    }
}

}  // namespace ui
