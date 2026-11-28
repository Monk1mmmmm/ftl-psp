#include "game/ship_state.h"

#include <math.h>
#include <string.h>

namespace game {

namespace {
// UNVERIFIED (docs/mechanics/crew.md): walking speed in grid px per second.
constexpr float kWalkSpeed = 60.0f;
// Door stays open this long after a crew member steps through (auto-open).
constexpr float kDoorPassTime = 0.6f;

// ---- Hazard tuning. ALL UNVERIFIED approximations (docs/mechanics/hazards.md). ----
constexpr float kO2RefillPerBar = 1.2f;    // %/s per powered oxygen bar, every room
constexpr float kO2Leak = 0.4f;            // %/s every room when oxygen system unpowered
constexpr float kO2BreachDrain = 6.0f;     // %/s per breached tile
constexpr float kO2AirlockDrain = 12.0f;   // %/s for a room with an open door to space
constexpr float kO2DoorFlow = 0.8f;        // fraction of difference equalized per second through open doors
constexpr float kO2FireUse = 1.5f;         // %/s per burning tile
constexpr float kO2LaniusDrain = 1.0f;     // %/s per lanius in room
constexpr float kSuffocateBelow = 5.0f;    // % O2
constexpr float kSuffocateDps = 6.4f;      // crew hp/s
constexpr float kFireDps = 5.0f;           // crew hp/s while standing in fire
constexpr float kFireNeedsO2 = 10.0f;      // fire dies below this O2 %
constexpr float kFireGrow = 8.0f;          // fire strength/s while it has oxygen
constexpr float kFireStarve = 25.0f;       // strength/s lost without oxygen
constexpr float kFireSpreadChance = 0.10f; // per burning tile per second to each neighbour
constexpr float kFireSysDamage = 0.08f;    // system bars/s per burning tile in the room
constexpr float kFightRate = 30.0f;        // fire strength/s removed per crew
constexpr float kBreachRepair = 20.0f;     // breach points/s per crew
constexpr float kSysRepair = 0.18f;        // bars/s per crew (one bar ~5.5 s)
constexpr float kMedbayHealPerBar = 6.4f;  // hp/s per powered medbay bar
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

RaceTraits raceTraits(const std::string& r) {
    RaceTraits t;
    if (r == "engi") t.repairMul = 2.0f;
    else if (r == "mantis") { t.repairMul = 0.5f; t.moveMul = 1.2f; }
    else if (r == "rock") { t.maxHp = 150; t.fireImmune = true; t.moveMul = 0.5f; }
    else if (r == "crystal") { t.maxHp = 125; t.moveMul = 0.8f; }
    else if (r == "energy") { t.maxHp = 70; }  // zoltan
    else if (r == "slug") { t.maxHp = 100; }
    else if (r == "anaerobic") { t.needsO2 = false; t.drainsO2 = true; }  // lanius
    return t;
}

const char* facingName(Facing f) {
    static const char* n[] = {"down", "up", "left", "right"};
    return n[int(f)];
}

bool Ship::init(const data::ShipBlueprint& bp, const data::ShipLayout& layout, const data::Blueprints* bps) {
    layout_ = layout;
    hull_ = hullMax_ = bp.health > 0 ? bp.health : 30;
    missiles_ = bp.missiles;
    shieldLayers_ = 0;
    shieldCharge_ = 0;
    autofire_ = false;
    weapons_.clear();
    if (bps)
        for (const std::string& wn : bp.weapons)
            if (const data::WeaponBlueprint* w = bps->weapon(wn.c_str())) {
                WeaponState ws;
                ws.bp = w;
                weapons_.push_back(ws);
            }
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
    tiles_.assign(grid_.size(), TileState{});
    rooms_.assign(size_t(layout_.roomCount), RoomState{});
    fireSpreadAcc_ = 0;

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
        c.traits = raceTraits(c.race);
        c.hp = c.traits.maxHp;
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
    if (!c.alive) return false;
    c.working = false;
    c.workX = c.workY = -1;
    if (c.room == roomId && !c.moving && c.tileX == c.destX && c.tileY == c.destY) return true;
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
    tickOxygen(dt);
    tickFire(dt);
    tickJobs(dt);
    tickCrewHazards(dt);
    tickCombatSystems(dt);

    for (Crew& c : crew_) {
        if (!c.alive) continue;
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
        float step = kWalkSpeed * c.traits.moveMul * dt;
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

// ---------------------------------------------------------------------------
// Combat systems. UNVERIFIED tuning (docs/mechanics/combat.md).

namespace {
constexpr float kShieldRechargeTime = 2.0f;   // s per layer
constexpr float kMannedChargeBonus = 0.10f;   // weapons charge faster when manned
constexpr float kCrewDamagePerHit = 15.0f;    // hp per point of personnel damage
}  // namespace

int Ship::shieldMax() const {
    const SystemState* s = system(data::SYS_SHIELDS);
    return s ? s->power / 2 : 0;
}

int Ship::evasion() const {
    const SystemState* eng = system(data::SYS_ENGINES);
    const SystemState* pil = system(data::SYS_PILOT);
    if (!eng || !pil || eng->power <= 0 || pil->power <= 0) return 0;
    if (!pil->manned) return 0;  // no pilot: no evasion (autopilot later)
    int e = 5 * eng->power;
    if (pil->manned) e += 5;
    if (eng->manned) e += 5;
    return e;
}

bool Ship::setWeaponPowered(int i, bool on) {
    if (i < 0 || i >= int(weapons_.size())) return false;
    WeaponState& w = weapons_[size_t(i)];
    if (w.powered == on) return true;
    SystemState* sys = nullptr;
    for (SystemState& s : systems_)
        if (s.id == data::SYS_WEAPONS) sys = &s;
    if (!sys) return false;
    int need = w.bp->power;
    if (on) {
        if (sys->power + need > sys->usable() || reactorFree() < need) return false;
        sys->power += need;
    } else {
        sys->power -= need;
        if (sys->power < 0) sys->power = 0;
    }
    w.powered = on;
    return true;
}

void Ship::tickCombatSystems(float dt) {
    // Shields: recharge one layer at a time up to power/2.
    int smax = shieldMax();
    if (shieldLayers_ > smax) shieldLayers_ = smax;
    if (shieldLayers_ < smax) {
        shieldCharge_ += dt / kShieldRechargeTime;
        if (shieldCharge_ >= 1.0f) {
            shieldCharge_ = 0;
            ++shieldLayers_;
        }
    } else {
        shieldCharge_ = 0;
    }
    // Weapons: depower from the last slot if damage reduced the system below demand.
    SystemState* sys = nullptr;
    for (SystemState& s : systems_)
        if (s.id == data::SYS_WEAPONS) sys = &s;
    if (sys) {
        int demand = 0;
        for (const WeaponState& w : weapons_) demand += w.powered ? w.bp->power : 0;
        for (int i = int(weapons_.size()) - 1; i >= 0 && demand > sys->usable(); --i)
            if (weapons_[size_t(i)].powered) {
                demand -= weapons_[size_t(i)].bp->power;
                weapons_[size_t(i)].powered = false;
            }
        sys->power = demand;
    }
    float rate = 1.0f + (sys && sys->manned ? kMannedChargeBonus : 0.0f);
    for (WeaponState& w : weapons_) {
        if (w.powered) w.charge = fminf(w.bp->cooldown, w.charge + dt * rate);
        else w.charge = fmaxf(0.0f, w.charge - dt * 2.0f);
    }
}

void Ship::damageCrewInRoom(int roomId, float hp) {
    for (Crew& c : crew_)
        if (c.alive && c.room == roomId) c.hp -= hp;
}

void Ship::takeHit(int roomId, const data::WeaponBlueprint& w) {
    hull_ -= w.damage;
    if (hull_ < 0) hull_ = 0;
    int sysDmg = w.sysDamage >= 0 ? w.sysDamage : w.damage;
    if (sysDmg > 0) damageSystemInRoom(roomId, sysDmg);
    int pers = w.persDamage >= 0 ? w.persDamage : w.damage;
    if (pers > 0) damageCrewInRoom(roomId, kCrewDamagePerHit * float(pers));
    if (w.fireChance > 0 && rng_.below(10) < uint32_t(w.fireChance)) startFire(roomId);
    if (w.breachChance > 0 && rng_.below(10) < uint32_t(w.breachChance)) breachRoom(roomId);
}

int Ship::randomSystemRoom() {
    std::vector<int> rooms;
    for (const SystemState& s : systems_) rooms.push_back(s.room);
    if (rooms.empty()) return layout_.roomCount ? layout_.rooms[0].id : -1;
    return rooms[rng_.below(uint32_t(rooms.size()))];
}

// ---------------------------------------------------------------------------
// Hazards

int Ship::roomIndex(int roomId) const {
    for (int i = 0; i < layout_.roomCount; ++i)
        if (layout_.rooms[i].id == roomId) return i;
    return -1;
}

TileState* Ship::tileMut(int tx, int ty) {
    int x = tx - gx0_, y = ty - gy0_;
    if (x < 0 || y < 0 || x >= gw_ || y >= gh_ || grid_[size_t(y * gw_ + x)] < 0) return nullptr;
    return &tiles_[size_t(y * gw_ + x)];
}

const TileState* Ship::tile(int tx, int ty) const { return const_cast<Ship*>(this)->tileMut(tx, ty); }

float Ship::roomOxygen(int roomId) const {
    int i = roomIndex(roomId);
    return i >= 0 ? rooms_[size_t(i)].oxygen : 0.0f;
}

int Ship::livingCrew() const {
    int n = 0;
    for (const Crew& c : crew_) n += c.alive;
    return n;
}

void Ship::startFire(int roomId) {
    const data::Room* r = layout_.room(roomId);
    if (!r) return;
    int slot = int(rng_.below(uint32_t(r->w * r->h)));
    if (TileState* t = tileMut(r->x + slot % r->w, r->y + slot / r->w))
        if (t->fire <= 0) t->fire = 30;
}

void Ship::breachRoom(int roomId) {
    const data::Room* r = layout_.room(roomId);
    if (!r) return;
    int slot = int(rng_.below(uint32_t(r->w * r->h)));
    if (TileState* t = tileMut(r->x + slot % r->w, r->y + slot / r->w)) t->breach = 100;
}

void Ship::damageSystemInRoom(int roomId, int bars) {
    for (SystemState& s : systems_) {
        if (s.room != roomId) continue;
        s.damage = s.damage + bars > s.capacity ? s.capacity : s.damage + bars;
        if (s.power > s.usable()) s.power = s.usable();  // damage removes power first
    }
}

void Ship::tickOxygen(float dt) {
    const SystemState* o2 = system(data::SYS_OXYGEN);
    float refill = o2 && o2->power > 0 ? kO2RefillPerBar * float(o2->power) : -kO2Leak;
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        float d = refill;
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) {
                const TileState* t = tileMut(x, y);
                if (t->breach > 0) d -= kO2BreachDrain;
                if (t->fire > 0) d -= kO2FireUse;
            }
        for (const Crew& c : crew_)
            if (c.alive && c.traits.drainsO2 && c.room == r.id) d -= kO2LaniusDrain;
        rooms_[size_t(i)].oxygen += d * dt;
    }
    // Doors: equalize between rooms, vent rooms open to space.
    for (int i = 0; i < layout_.doorCount; ++i) {
        if (!doors_[size_t(i)].open()) continue;
        const data::Door& d = layout_.doors[i];
        int a = roomIndex(d.roomA), b = roomIndex(d.roomB);
        if (a >= 0 && b >= 0) {
            float diff = rooms_[size_t(a)].oxygen - rooms_[size_t(b)].oxygen;
            float flow = diff * fminf(1.0f, kO2DoorFlow * dt) * 0.5f;
            rooms_[size_t(a)].oxygen -= flow;
            rooms_[size_t(b)].oxygen += flow;
        } else if (a >= 0 || b >= 0) {
            rooms_[size_t(a >= 0 ? a : b)].oxygen -= kO2AirlockDrain * dt;
        }
    }
    for (RoomState& r : rooms_) r.oxygen = fminf(100.0f, fmaxf(0.0f, r.oxygen));
}

void Ship::tickFire(float dt) {
    // Growth / starvation and system damage.
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        float o2 = rooms_[size_t(i)].oxygen;
        int burning = 0;
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) {
                TileState* t = tileMut(x, y);
                if (t->fire <= 0) continue;
                t->fire += (o2 >= kFireNeedsO2 ? kFireGrow : -kFireStarve) * dt;
                t->fire = fminf(100.0f, t->fire);
                if (t->fire <= 0) t->fire = 0;
                else ++burning;
            }
        if (burning)
            for (SystemState& s : systems_)
                if (s.room == r.id && s.damage < s.capacity) {
                    s.damageAcc += kFireSysDamage * float(burning) * dt;
                    while (s.damageAcc >= 1.0f && s.damage < s.capacity) {
                        s.damageAcc -= 1.0f;
                        damageSystemInRoom(r.id, 1);
                    }
                }
    }
    // Spread, evaluated once per second for determinism and cheapness.
    fireSpreadAcc_ += dt;
    if (fireSpreadAcc_ < 1.0f) return;
    fireSpreadAcc_ -= 1.0f;
    std::vector<int> ignite;
    for (int ty = gy0_; ty < gy0_ + gh_; ++ty)
        for (int tx = gx0_; tx < gx0_ + gw_; ++tx) {
            const TileState* t = tileMut(tx, ty);
            if (!t || t->fire <= 0) continue;
            static const int kN[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto& n : kN) {
                int nx = tx + n[0], ny = ty + n[1];
                int nr = roomAt(nx, ny);
                if (nr < 0) continue;
                if (nr != roomAt(tx, ty)) {  // other room: only through an open door
                    int d = doorBetween(tx, ty, nx, ny);
                    if (d < 0 || !doors_[size_t(d)].open()) continue;
                }
                if (roomOxygen(nr) < kFireNeedsO2) continue;
                if (rng_.below(1000) < uint32_t(kFireSpreadChance * 1000)) ignite.push_back((ny - gy0_) * gw_ + (nx - gx0_));
            }
        }
    for (int idx : ignite)
        if (tiles_[size_t(idx)].fire <= 0) tiles_[size_t(idx)].fire = 20;
}

bool Ship::walkTo(Crew& c, int tx, int ty) {
    int sx = int(floorf(c.x / T)), sy = int(floorf(c.y / T));
    if (roomAt(sx, sy) < 0) {
        sx = c.tileX;
        sy = c.tileY;
    }
    if (!findPath(sx, sy, tx, ty, c)) return false;
    if (c.pathLen == 0) {
        c.pathX[0] = int16_t(tx);
        c.pathY[0] = int16_t(ty);
        c.pathLen = 1;
    }
    c.moving = true;
    c.manning = false;
    return true;
}

void Ship::tickJobs(float dt) {
    // Idle crew handle hazards in their own room: fire first, then breaches, then system
    // repair; afterwards they walk back to their assigned tile. (FTL-like priority, UNVERIFIED)
    for (Crew& c : crew_) {
        if (!c.alive) continue;
        if (c.moving && !c.working) continue;  // player-ordered walk: don't interrupt
        const data::Room* r = layout_.room(c.room);
        if (!r) continue;
        // Pick job tile in room.
        int jx = -1, jy = -1, kind = 0;  // 1 fire, 2 breach, 3 repair
        float best = 1e9f;
        for (int y = r->y; y < r->y + r->h; ++y)
            for (int x = r->x; x < r->x + r->w; ++x) {
                const TileState* t = tileMut(x, y);
                int k = t->fire > 0 ? 1 : t->breach > 0 ? 2 : 0;
                if (!k || (kind && k > kind)) continue;
                float d = fabsf(float(x - c.tileX)) + fabsf(float(y - c.tileY));
                if (!kind || k < kind || d < best) {
                    kind = k;
                    best = d;
                    jx = x;
                    jy = y;
                }
            }
        SystemState* sys = nullptr;
        for (SystemState& s : systems_)
            if (s.room == c.room && s.damage > 0) sys = &s;
        if (!kind && sys) {
            kind = 3;
            jx = c.destX;  // repair where standing (own tile in room)
            jy = c.destY;
            if (roomAt(jx, jy) != c.room) {
                jx = c.tileX;
                jy = c.tileY;
            }
        }
        if (!kind) {
            if (c.working) {  // job done: return to assigned tile
                c.working = false;
                c.workX = c.workY = -1;
                if (c.tileX != c.destX || c.tileY != c.destY) walkTo(c, c.destX, c.destY);
                else updateManning(c);
            }
            continue;
        }
        if (c.workX != jx || c.workY != jy) {
            c.workX = jx;
            c.workY = jy;
            c.working = true;
            if (c.tileX != jx || c.tileY != jy) walkTo(c, jx, jy);
            continue;
        }
        if (c.moving) continue;
        c.manning = false;
        TileState* t = tileMut(jx, jy);
        if (kind == 1) t->fire = fmaxf(0.0f, t->fire - kFightRate * c.traits.fireMul * dt);
        else if (kind == 2) t->breach = fmaxf(0.0f, t->breach - kBreachRepair * c.traits.repairMul * dt);
        else if (sys) {
            sys->repairProgress += kSysRepair * c.traits.repairMul * dt;
            if (sys->repairProgress >= 1.0f) {
                sys->repairProgress = 0;
                --sys->damage;
            }
        }
    }
}

void Ship::tickCrewHazards(float dt) {
    const SystemState* med = system(data::SYS_MEDBAY);
    for (Crew& c : crew_) {
        if (!c.alive) continue;
        float o2 = roomOxygen(c.room);
        if (c.traits.needsO2 && o2 < kSuffocateBelow) c.hp -= kSuffocateDps * dt;
        const TileState* t = tileMut(c.tileX, c.tileY);
        if (t && t->fire > 0 && !c.traits.fireImmune) c.hp -= kFireDps * dt;
        if (med && med->power > 0 && c.room == med->room) c.hp += kMedbayHealPerBar * float(med->power) * dt;
        if (c.hp > c.traits.maxHp) c.hp = c.traits.maxHp;
        if (c.hp <= 0) {
            c.hp = 0;
            c.alive = false;
            c.moving = c.working = c.manning = false;
            c.destX = c.destY = -9999;  // free reservation
        }
    }
    for (SystemState& s : systems_) {
        s.manned = false;
        for (const Crew& c : crew_)
            if (c.alive && c.manning && c.room == s.room) s.manned = true;
    }
}

void Ship::toggleDoor(int door) {
    if (door >= 0 && door < int(doors_.size())) doors_[door].forcedOpen = !doors_[door].forcedOpen;
}

void Ship::setAllDoors(bool open) {
    for (DoorState& d : doors_) d.forcedOpen = open;
}

}  // namespace game
