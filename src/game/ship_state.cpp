#include "game/ship_state.h"

#include <math.h>
#include <string.h>

namespace game {

namespace {
// UNVERIFIED (docs/mechanics/crew.md): walking speed in grid px per second.
constexpr float kWalkSpeed = 60.0f;
// Door stays open this long after a crew member steps through (auto-open).
constexpr float kDoorPassTime = 0.6f;
constexpr int T = data::kTile;

bool isSubsystem(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_SENSORS || id == data::SYS_DOORS || id == data::SYS_BATTERY;
}
bool hasStation(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_ENGINES || id == data::SYS_WEAPONS || id == data::SYS_SHIELDS ||
           id == data::SYS_SENSORS || id == data::SYS_DOORS;
}
Facing facingFromChar(char c) {
    return c == 'u' ? Facing::Up : c == 'l' ? Facing::Left : c == 'r' ? Facing::Right : Facing::Down;
}
}  // namespace

const char* facingName(Facing f) {
    static const char* n[] = {"down", "up", "left", "right"};
    return n[int(f)];
}

bool Ship::init(const data::ShipBlueprint& bp, const data::ShipLayout& layout) {
    layout_ = layout;
    crew_.clear();
    systems_.clear();
    doors_.assign(layout_.doorCount, DoorState{});
    reactorMax_ = bp.maxPower;

    int x0, y0, x1, y1;
    layout_.roomBounds(x0, y0, x1, y1);
    gx0_ = x0;
    gy0_ = y0;
    gw_ = x1 - x0;
    gh_ = y1 - y0;
    grid_.assign(size_t(gw_ * gh_), int16_t(-1));
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) grid_[size_t((y - gy0_) * gw_ + (x - gx0_))] = int16_t(r.id);
    }

    for (const data::ShipSystemDef& d : bp.systems) {
        if (!d.start) continue;
        SystemState s;
        s.id = d.id;
        s.room = d.room;
        s.capacity = d.power;
        s.subsystem = isSubsystem(d.id);
        if (hasStation(d.id)) {
            const data::Room* r = layout_.room(d.room);
            int n = r ? r->w * r->h : 0;
            s.stationSlot = d.slot >= 0 && d.slot < n ? d.slot : (n ? 0 : -1);
            s.stationDir = facingFromChar(d.slotDir ? d.slotDir : 'd');
        }
        systems_.push_back(s);
    }
    // Initial power: subsystems full; main systems filled in blueprint order while the
    // reactor allows; weapons/drones start unpowered (powered per weapon later). UNVERIFIED.
    int free = reactorMax_;
    for (SystemState& s : systems_) {
        if (s.subsystem) {
            s.power = s.capacity;
            continue;
        }
        if (s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES) continue;
        int p = s.capacity < free ? s.capacity : free;
        s.power = p;
        free -= p;
    }

    // Crew: stations first (pilot, engines, weapons, shields), then other rooms. Placeholder.
    static const data::SystemId kOrder[] = {data::SYS_PILOT, data::SYS_ENGINES, data::SYS_WEAPONS, data::SYS_SHIELDS};
    size_t next = 0;
    auto place = [&](int roomId, int slot) {
        const data::Room* r = layout_.room(roomId);
        if (!r || next >= bp.crewClasses.size()) return;
        Crew c;
        c.race = bp.crewClasses[next++];
        c.tileX = c.destX = r->x + slot % r->w;
        c.tileY = c.destY = r->y + slot / r->w;
        c.x = (c.tileX + 0.5f) * T;
        c.y = (c.tileY + 0.5f) * T;
        c.room = roomId;
        crew_.push_back(c);
        updateManning(crew_.back());
    };
    for (data::SystemId id : kOrder)
        if (const SystemState* s = system(id))
            if (s->stationSlot >= 0) place(s->room, s->stationSlot);
    for (int i = 0; i < layout_.roomCount && next < bp.crewClasses.size(); ++i) {
        const data::Room& r = layout_.rooms[i];
        for (int slot = 0; slot < r.w * r.h && next < bp.crewClasses.size(); ++slot) {
            int tx = r.x + slot % r.w, ty = r.y + slot / r.w;
            if (!tileReserved(tx, ty, -1)) place(r.id, slot);
            break;  // one per room while filling
        }
    }
    return true;
}

int Ship::roomAt(int tx, int ty) const {
    int x = tx - gx0_, y = ty - gy0_;
    if (x < 0 || y < 0 || x >= gw_ || y >= gh_) return -1;
    return grid_[size_t(y * gw_ + x)];
}

int Ship::doorBetween(int ax, int ay, int bx, int by) const {
    for (int i = 0; i < layout_.doorCount; ++i) {
        const data::Door& d = layout_.doors[i];
        if (d.vertical) {  // left edge of (d.x,d.y): links (x-1,y) and (x,y)
            if (ay == by && ay == d.y && ((ax == d.x - 1 && bx == d.x) || (bx == d.x - 1 && ax == d.x))) return i;
        } else {  // top edge: links (x,y-1) and (x,y)
            if (ax == bx && ax == d.x && ((ay == d.y - 1 && by == d.y) || (by == d.y - 1 && ay == d.y))) return i;
        }
    }
    return -1;
}

bool Ship::tileReserved(int tx, int ty, int exceptCrew) const {
    for (int i = 0; i < int(crew_.size()); ++i)
        if (i != exceptCrew && crew_[i].destX == tx && crew_[i].destY == ty) return true;
    return false;
}

const SystemState* Ship::system(data::SystemId id) const {
    for (const SystemState& s : systems_)
        if (s.id == id) return &s;
    return nullptr;
}

const SystemState* Ship::systemInRoom(int roomId) const {
    for (const SystemState& s : systems_)
        if (s.room == roomId) return &s;
    return nullptr;
}

int Ship::reactorFree() const {
    int used = 0;
    for (const SystemState& s : systems_)
        if (!s.subsystem) used += s.power;
    return reactorMax_ - used;
}

bool Ship::findPath(int sx, int sy, int dx, int dy, Crew& c) const {
    // BFS over tiles. Moves: 8-neighbour inside a room, 4-neighbour through doors.
    const int n = gw_ * gh_;
    std::vector<int16_t> prev(size_t(n), int16_t(-2));
    std::vector<int16_t> queue;
    queue.reserve(size_t(n));
    auto idx = [&](int x, int y) { return (y - gy0_) * gw_ + (x - gx0_); };
    int s = idx(sx, sy), goal = idx(dx, dy);
    prev[size_t(s)] = -1;
    queue.push_back(int16_t(s));
    for (size_t q = 0; q < queue.size(); ++q) {
        int cur = queue[q];
        if (cur == goal) break;
        int cx = cur % gw_ + gx0_, cy = cur / gw_ + gy0_;
        int cr = roomAt(cx, cy);
        for (int oy = -1; oy <= 1; ++oy)
            for (int ox = -1; ox <= 1; ++ox) {
                if (!ox && !oy) continue;
                int nx = cx + ox, ny = cy + oy;
                int nr = roomAt(nx, ny);
                if (nr < 0) continue;
                if (nr == cr) {
                    // diagonal inside room only if both orthogonal tiles are in the room
                    if (ox && oy && (roomAt(cx + ox, cy) != cr || roomAt(cx, cy + oy) != cr)) continue;
                } else {
                    if (ox && oy) continue;
                    if (doorBetween(cx, cy, nx, ny) < 0) continue;
                }
                int ni = idx(nx, ny);
                if (prev[size_t(ni)] != -2) continue;
                prev[size_t(ni)] = int16_t(cur);
                queue.push_back(int16_t(ni));
            }
    }
    if (prev[size_t(goal)] == -2) return false;
    int16_t tmp[kMaxPath];
    int len = 0;
    for (int cur = goal; cur != s && len < kMaxPath; cur = prev[size_t(cur)]) tmp[len++] = int16_t(cur);
    c.pathLen = len;
    c.pathPos = 0;
    for (int i = 0; i < len; ++i) {
        int t = tmp[len - 1 - i];
        c.pathX[i] = int16_t(t % gw_ + gx0_);
        c.pathY[i] = int16_t(t / gw_ + gy0_);
    }
    return true;
}

bool Ship::moveCrew(int ci, int roomId) {
    if (ci < 0 || ci >= int(crew_.size())) return false;
    const data::Room* r = layout_.room(roomId);
    if (!r) return false;
    Crew& c = crew_[ci];
    if (c.room == roomId && !c.moving) return true;
    // Candidate slots: station slot first, then row-major.
    int slots[64], n = 0;
    const SystemState* sys = systemInRoom(roomId);
    if (sys && sys->stationSlot >= 0) slots[n++] = sys->stationSlot;
    for (int i = 0; i < r->w * r->h && n < 64; ++i)
        if (!sys || i != sys->stationSlot) slots[n++] = i;
    for (int k = 0; k < n; ++k) {
        int tx = r->x + slots[k] % r->w, ty = r->y + slots[k] / r->w;
        if (tileReserved(tx, ty, ci)) continue;
        // path from current tile (crew snaps to its current tile as the start)
        int sx = int(floorf(c.x / T)), sy = int(floorf(c.y / T));
        if (roomAt(sx, sy) < 0) {
            sx = c.tileX;
            sy = c.tileY;
        }
        if (!findPath(sx, sy, tx, ty, c)) return false;
        c.destX = tx;
        c.destY = ty;
        c.moving = c.pathLen > 0 || fabsf(c.x - (tx + 0.5f) * T) > 0.5f || fabsf(c.y - (ty + 0.5f) * T) > 0.5f;
        c.manning = false;
        if (c.pathLen == 0) {  // same tile: walk back to its center
            c.pathX[0] = int16_t(tx);
            c.pathY[0] = int16_t(ty);
            c.pathLen = 1;
        }
        return true;
    }
    return false;  // room full
}

void Ship::updateManning(Crew& c) {
    c.manning = false;
    const SystemState* s = systemInRoom(c.room);
    if (!s || s->stationSlot < 0) return;
    const data::Room* r = layout_.room(c.room);
    int tx = r->x + s->stationSlot % r->w, ty = r->y + s->stationSlot / r->w;
    if (c.tileX == tx && c.tileY == ty) {
        c.manning = true;
        c.facing = s->stationDir;
    }
}

void Ship::tick(float dt) {
    for (DoorState& d : doors_)
        if (d.passTimer > 0) d.passTimer -= dt;

    for (Crew& c : crew_) {
        c.animTime += dt;
        if (!c.moving) continue;
        if (c.pathPos >= c.pathLen) {
            c.moving = false;
            updateManning(c);
            continue;
        }
        int nx = c.pathX[c.pathPos], ny = c.pathY[c.pathPos];
        float tx = (nx + 0.5f) * T, ty = (ny + 0.5f) * T;
        float vx = tx - c.x, vy = ty - c.y;
        float dist = sqrtf(vx * vx + vy * vy);
        if (fabsf(vx) > fabsf(vy)) c.facing = vx > 0 ? Facing::Right : Facing::Left;
        else if (fabsf(vy) > 0.01f) c.facing = vy > 0 ? Facing::Down : Facing::Up;
        // auto-open the door being crossed
        if (nx != c.tileX || ny != c.tileY) {
            int d = doorBetween(c.tileX, c.tileY, nx, ny);
            if (d >= 0) doors_[d].passTimer = kDoorPassTime;
        }
        float step = kWalkSpeed * dt;
        if (dist <= step) {
            c.x = tx;
            c.y = ty;
            c.tileX = nx;
            c.tileY = ny;
            c.room = roomAt(nx, ny);
            ++c.pathPos;
        } else {
            c.x += vx / dist * step;
            c.y += vy / dist * step;
        }
    }
}

bool Ship::powerUp(data::SystemId id) {
    for (SystemState& s : systems_) {
        if (s.id != id || s.subsystem) continue;
        if (s.power >= s.usable() || reactorFree() <= 0) return false;
        ++s.power;
        return true;
    }
    return false;
}

bool Ship::powerDown(data::SystemId id) {
    for (SystemState& s : systems_) {
        if (s.id != id || s.subsystem || s.power <= 0) continue;
        --s.power;
        return true;
    }
    return false;
}

void Ship::toggleDoor(int door) {
    if (door >= 0 && door < int(doors_.size())) doors_[door].forcedOpen = !doors_[door].forcedOpen;
}

void Ship::setAllDoors(bool open) {
    for (DoorState& d : doors_) d.forcedOpen = open;
}

}  // namespace game
