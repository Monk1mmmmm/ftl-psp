#include "game/ship_state.h"

#include <math.h>
#include <string.h>

#include "data/names.h"

namespace game {

namespace {
// UNVERIFIED (docs/mechanics/crew.md): walking speed in grid px per second.
constexpr float kWalkSpeed = 60.0f;
// Door stays open this long after a crew member steps through (auto-open).
constexpr float kDoorPassTime = 0.6f;
// Breaking doors (FTL wiki "Boarding" / "Hacking"): boarders must break closed doors of a level 2+
// door system; a broken door stays open 7 s. Hacked doors = level 3 blast doors against the
// ship's own crew. Seconds for one crewman (fight x1) by blast level: wiki "Door System" hits on
// Normal difficulty (8 / 12 / 18) at about one hit per second.
constexpr float kDoorBreak[5] = {0, 0, 8, 12, 18};
constexpr float kDoorBrokenTime = 7.0f;

// ---- Hazard tuning. ALL UNVERIFIED approximations (docs/mechanics/hazards.md). ----
constexpr float kO2RefillPerBar = 1.2f;    // %/s per powered oxygen bar, every room
constexpr float kO2Leak = 0.4f;            // %/s every room when oxygen system unpowered
constexpr float kO2BreachDrain = 6.0f;     // %/s per breached tile
// Open door to space empties the room instantly (wiki "Oxygen": "an airlock instantly drains the O2 in the room it is
// opened in, and quickly drains the O2 from the connected rooms with opened doors").
constexpr float kO2DoorFlow = 2.5f;        // UNVERIFIED: fraction of difference equalized per second through open doors
constexpr float kO2FireUse = 0.96f;        // %/s per burning tile (wiki "Fires")
constexpr float kO2LaniusDrain = 1.0f;     // %/s per lanius in room
constexpr float kSuffocateBelow = 5.0f;    // % O2
constexpr float kSuffocateDps = 6.4f;      // crew hp/s
// Fire: wiki "Fires" (ftl.fandom.com, web.archive.org copy) and the community fire notes it links
// (xftl doc/fires). Details and confidence: docs/mechanics/fire.md.
constexpr float kFireDps = 2.128f;         // crew hp/s per burning tile in the crew's room
constexpr float kFireNeedsO2 = 10.0f;      // below this O2 % a fire starts to starve
constexpr float kFireStarveRate = 0.48f;   // starvation timer drain/s = (5 - adjacent fires) x this
constexpr float kFireSpreadOpen = 1.6f;    // spread counter drain/s per adjacent fire: same room / open / hacked door
constexpr float kFireSpreadDoor = 32.0f / 35.0f;  // closed level-1 door (or no / disabled door system)
constexpr float kFireSpreadBlast = 0.16f;  // closed door of level 2+
constexpr float kFireSysDamage = 0.08f;    // system bars/s per burning tile in the room
constexpr float kFireFight = 8.0f;         // fire hp/s x repairMul x fireMul (human 9.6/s)
constexpr float kBreachRepair = 20.0f;     // breach points/s per crew
constexpr float kSysRepair = 0.18f;        // bars/s per crew (one bar ~5.5 s)
constexpr float kMedbayHealPerBar = 6.4f;  // hp/s, a level-1 medbay (nano medbay base)
constexpr float kMedbayHacked = 13.0f;     // hp/s a hacked medbay drains

// ---- Combat tuning. ALL UNVERIFIED (docs/mechanics/combat.md). ----
constexpr float kShieldRechargeTime = 2.0f;   // s per layer
constexpr float kCrewDamagePerPoint = 15.0f;  // hp per point of personnel damage
constexpr float kIonTime = 5.0f;              // s per ion bar
constexpr float kIonIntruder = 3.0f;          // s per ion bar added by an ion intruder drone
// Clone bay by level (wiki): clone time, hp healed per jump. A clone bay without power (or
// hacked) erases the last queued clone every kCloneLoss s. Wiki "Clone Bay".
constexpr float kCloneTime[4] = {12, 12, 9, 7};
constexpr float kCloneJumpHeal[4] = {0, 8, 16, 25};
constexpr float kCloneLoss = 3.0f;
constexpr float kCrewDps = 6.0f;              // melee hp/s
constexpr float kSabotage = 0.12f;            // system bars/s per intruder with no defenders
constexpr float kDefaultStun = 3.0f;
constexpr float kCloakPerLevel = 5.0f;        // s of cloak per cloaking level
constexpr float kBatteryTime = 30.0f;
// Shields take power in pairs (one layer = 2 bars); an odd bar can't be powered.
inline int powerStep(const SystemState& s) { return s.id == data::SYS_SHIELDS ? 2 : 1; }
inline int evenFloor(const SystemState& s, int p) { return powerStep(s) == 2 ? p & ~1 : p; }

constexpr float kShieldDrainHacked = 2.0f;    // s per layer lost while shields are hacked (wiki "Hacking")
constexpr float kHullRepairInterval = 3.0f;   // hull repair drone
constexpr int kHullRepairMax = 5;
constexpr int kEngineEvasion[9] = {0, 5, 10, 15, 20, 25, 28, 31, 35};
constexpr int T = data::kTile;

bool isSubsystem(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_SENSORS || id == data::SYS_DOORS || id == data::SYS_BATTERY;
}
bool hasStation(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_ENGINES || id == data::SYS_WEAPONS || id == data::SYS_SHIELDS ||
           id == data::SYS_SENSORS || id == data::SYS_DOORS;
}
bool isActivated(data::SystemId id) {
    return id == data::SYS_CLOAKING || id == data::SYS_TELEPORTER || id == data::SYS_HACKING ||
           id == data::SYS_BATTERY || id == data::SYS_MIND;
}
// Seconds to charge an activated system at a given level. UNVERIFIED.
float chargeTime(data::SystemId id, int level) {
    if (level < 1) level = 1;
    switch (id) {
        case data::SYS_TELEPORTER: return level >= 3 ? 10.0f : level == 2 ? 15.0f : 20.0f;
        case data::SYS_CLOAKING: return 20.0f;
        case data::SYS_HACKING: return 20.0f;  // wiki "Hacking": 20 s between pulses
        case data::SYS_BATTERY: return 20.0f;
        case data::SYS_MIND: return 20.0f;
        default: return 10.0f;
    }
}
Facing facingFromChar(char c) {
    return c == 'u' ? Facing::Up : c == 'l' ? Facing::Left : c == 'r' ? Facing::Right : Facing::Down;
}
}  // namespace

float WeaponState::chargeFrac() const {
    if (!bp) return 0;
    float cd = cooldown();
    if (bp->chargeLevels > 1)
        return fminf(1.0f, (float(chargedLevels) + (cd > 0 ? charge / cd : 0)) / float(bp->chargeLevels));
    return cd > 0 ? fminf(1.0f, charge / cd) : 0;
}

RaceTraits raceTraits(const std::string& r) {
    RaceTraits t;
    if (r == "engi") { t.repairMul = 2.0f; t.fightMul = 0.5f; }
    else if (r == "mantis") { t.repairMul = 0.5f; t.moveMul = 1.2f; t.fightMul = 1.5f; }
    else if (r == "rock") { t.maxHp = 150; t.fireImmune = true; t.moveMul = 0.5f; t.fireMul = 2.0f; }
    else if (r == "crystal") { t.maxHp = 125; t.moveMul = 0.8f; t.suffocateMul = 0.5f; t.fireMul = 1.0f; }  // wiki "Crystal"
    else if (r == "energy") { t.maxHp = 70; t.powers = true; }  // zoltan
    else if (r == "slug") { t.maxHp = 100; }
    else if (r == "anaerobic") { t.needsO2 = false; t.drainsO2 = true; }  // lanius
    else if (r == "drone_boarder") { t.maxHp = 150; t.needsO2 = false; t.drone = true; t.fireImmune = true; t.fightMul = 1.2f; }
    else if (r == "drone_boarder_ion") {  // BOARDER_ION. UNVERIFIED stats
        t.maxHp = 150; t.needsO2 = false; t.drone = true; t.fireImmune = true; t.fightMul = 0; t.ionizer = true;
    }
    return t;
}

// XP per level (wiki "Crew skills"; level 1 at one step, mastery at two). Humans need 10 % less.
int skillStep(const std::string& race, int skill) {
    static const int kStep[SK_COUNT] = {15, 15, 55, 65, 18, 8};
    static const int kHuman[SK_COUNT] = {13, 13, 50, 58, 16, 7};
    if (skill < 0 || skill >= SK_COUNT) return 1;
    return race == "human" ? kHuman[skill] : kStep[skill];
}

const char* skillName(int skill) {
    static const char* n[SK_COUNT] = {"Piloting", "Engines", "Shields", "Weapons", "Repair", "Combat"};
    return skill >= 0 && skill < SK_COUNT ? n[skill] : "";
}

int Crew::skillLevel(int skill) const {
    const int st = skillStep(race, skill), x = skillXp[skill];
    return x >= 2 * st ? 2 : x >= st ? 1 : 0;
}

const Crew* Ship::manner(data::SystemId id) const {
    const SystemState* s = system(id);
    if (!s) return nullptr;
    for (const Crew& c : crew_)
        if (c.alive && c.manning && c.room == s->room && !hostile(c)) return &c;
    return nullptr;
}

void Ship::awardManner(data::SystemId id, int skill) {
    const SystemState* s = system(id);
    if (!s) return;
    for (Crew& c : crew_)
        if (c.alive && c.manning && c.room == s->room && !hostile(c)) {
            c.addXp(skill, 1);
            return;
        }
}

namespace {
// Skill level 0 / 1 / 2 bonuses while manning (wiki "Crew skills").
constexpr int kMannedEvasion[3] = {5, 7, 10};                  // Piloting / Engines: evasion points
constexpr float kMannedShield[3] = {1.10f, 1.20f, 1.30f};       // Shields: recharge speed
constexpr float kMannedWeapons[3] = {0.10f, 0.15f, 0.20f};      // Weapons: cut in charge time
}  // namespace

const char* facingName(Facing f) {
    static const char* n[] = {"down", "up", "left", "right"};
    return n[int(f)];
}

bool Ship::init(const data::ShipBlueprint& bp, const data::ShipLayout& layout, const data::Blueprints* bps) {
    layout_ = layout;
    bp_ = &bp;
    bps_ = bps;
    weaponSlots_ = bp.weaponSlots > 0 ? bp.weaponSlots : 4;
    droneSlots_ = bp.droneSlots > 0 ? bp.droneSlots : 2;
    augments_ = bp.augments;
    hull_ = hullMax_ = bp.health > 0 ? bp.health : 30;
    missiles_ = bp.missiles;
    droneParts_ = bp.droneParts;
    shieldLayers_ = 0;
    shieldCharge_ = 0;
    shieldDrain_ = 0;
    superShield_ = superShieldMax_ = 0;
    ftlCharge_ = 1.0f;  // the enemy Ship is reused: a previous enemy's escape charge must not carry over
    ftlChargeTime_ = 0.0f;
    autofire_ = false;
    chargePaused_ = false;
    nextUid_ = side_ * 1000 + 1;
    weapons_.clear();
    artillery_.clear();
    drones_.clear();
    if (bps) {
        for (const std::string& wn : bp.weapons)
            if (const data::WeaponBlueprint* w = bps->weapon(wn.c_str())) {
                WeaponState ws;
                ws.bp = w;
                weapons_.push_back(ws);
            }
        for (const std::string& dn : bp.drones)
            if (const data::DroneBlueprint* d = bps->drone(dn.c_str())) {
                DroneState ds;
                ds.bp = d;
                drones_.push_back(ds);
            }
    }
    if (hasAugment("ENERGY_SHIELD")) superShield_ = superShieldMax_ = kSuperShield;
    crew_.clear();
    clones_.clear();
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
        if (d.id == data::SYS_ARTILLERY && bps)
            if (const data::WeaponBlueprint* w = bps->weapon(d.weapon.c_str())) {
                WeaponState a;
                a.bp = w;
                a.sys = int(systems_.size());
                artillery_.push_back(a);
            }
        systems_.push_back(s);
    }
    // Initial power: subsystems full; main systems filled in blueprint order while the
    // reactor allows; weapons/drones start unpowered (powered per slot later). UNVERIFIED.
    int free = reactorMax_;
    for (SystemState& s : systems_) {
        if (s.subsystem) {
            s.power = s.want = s.capacity;
            continue;
        }
        if (s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES) continue;
        int p = evenFloor(s, s.capacity < free ? s.capacity : free);
        s.power = s.want = p;
        free -= p;
    }

    resetOxygen();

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
        c.uid = nextUid_++;
        c.owner = side_;
        c.tileX = c.destX = r->x + slot % r->w;
        c.tileY = c.destY = r->y + slot / r->w;
        c.x = (c.tileX + 0.5f) * T;
        c.y = (c.tileY + 0.5f) * T;
        c.room = c.stationRoom = roomId;
        c.stationX = c.tileX;  // default stations = starting positions
        c.stationY = c.tileY;
        nameCrew(c);
        crew_.push_back(c);
        updateManning(crew_.back());
    };
    for (data::SystemId id : kOrder)
        if (const SystemState* s = system(id))
            if (s->stationSlot >= 0) place(s->room, s->stationSlot);
    // Enemy artillery rooms (Rebel flagship) each hold one crewman, though the gun can't be manned.
    if (side_ != 0)
        for (const SystemState& s : systems_)
            if (s.id == data::SYS_ARTILLERY) place(s.room, 0);
    for (int i = 0; i < layout_.roomCount && next < bp.crewClasses.size(); ++i) {
        const data::Room& r = layout_.rooms[i];
        for (int slot = 0; slot < r.w * r.h && next < bp.crewClasses.size(); ++slot) {
            int tx = r.x + slot % r.w, ty = r.y + slot / r.w;
            if (!tileReserved(tx, ty, -1, side_)) place(r.id, slot);
            break;  // one per room while filling
        }
    }
    automated_ = crew_.empty() && side_ != 0;
    aiTakeover_ = false;
    return true;
}

int Ship::roomAt(int tx, int ty) const {
    int x = tx - gx0_, y = ty - gy0_;
    if (x < 0 || y < 0 || x >= gw_ || y >= gh_) return -1;
    return grid_[size_t(y * gw_ + x)];
}

int Ship::roomAtPoint(float gx, float gy) const { return roomAt(int(floorf(gx / T)), int(floorf(gy / T))); }

bool Ship::roomCenterPx(int roomId, float& gx, float& gy) const {
    const data::Room* r = layout_.room(roomId);
    if (!r) return false;
    gx = (r->x + r->w * 0.5f) * T;
    gy = (r->y + r->h * 0.5f) * T;
    return true;
}

void Ship::beamEnd(float x0, float y0, float tx, float ty, float length, float& x1, float& y1) {
    float dx = tx - x0, dy = ty - y0;
    const float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.001f) {
        dx = 1;
        dy = 0;
    } else {
        dx /= len;
        dy /= len;
    }
    x1 = x0 + dx * length;
    y1 = y0 + dy * length;
}

int Ship::beamRooms(float x0, float y0, float x1, float y1, int* out, int max) const {
    const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    const int steps = int(len / 2.0f) + 1;
    int n = 0;
    for (int k = 0; k <= steps && n < max; ++k) {
        const float f = float(k) / float(steps);
        const int room = roomAtPoint(x0 + dx * f, y0 + dy * f);
        if (room < 0) continue;
        bool seen = false;
        for (int i = 0; i < n; ++i) seen |= out[i] == room;
        if (!seen) out[n++] = room;
    }
    return n;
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

bool Ship::tileReserved(int tx, int ty, int exceptCrew, int owner) const {
    // Each side has its own slots: crew and intruders reserve tiles independently, so a 4-tile room
    // holds 4 of each (observed in the original; docs/mechanics/crew.md "Room slots").
    for (int i = 0; i < int(crew_.size()); ++i) {
        const Crew& o = crew_[size_t(i)];
        if (i != exceptCrew && o.alive && o.owner == owner && o.destX == tx && o.destY == ty) return true;
    }
    return false;
}

bool Ship::sharesTile(int ci) const {
    const Crew& c = crew_[size_t(ci)];
    if (!c.alive || c.moving) return false;
    for (const Crew& o : crew_)
        if (o.alive && !o.moving && o.owner != c.owner && o.tileX == c.tileX && o.tileY == c.tileY) return true;
    return false;
}

float Ship::crewDrawX(int ci) const {
    const Crew& c = crew_[size_t(ci)];
    if (!sharesTile(ci)) return c.x;
    return c.x + (hostile(c) ? kShareOffset : -kShareOffset);
}

const SystemState* Ship::system(data::SystemId id) const {
    for (const SystemState& s : systems_)
        if (s.id == id) return &s;
    return nullptr;
}

SystemState* Ship::systemMut(data::SystemId id) {
    for (SystemState& s : systems_)
        if (s.id == id) return &s;
    return nullptr;
}

const SystemState* Ship::systemInRoom(int roomId) const {
    for (const SystemState& s : systems_)
        if (s.room == roomId) return &s;
    return nullptr;
}

void Ship::capArtillery(int max) {
    for (SystemState& s : systems_) {
        if (s.id != data::SYS_ARTILLERY || s.capacity <= max) continue;
        s.capacity = max;
        if (s.power > max) s.power = max;
        if (s.want > max) s.want = max;
        if (s.damage > max) s.damage = max;
    }
}

int Ship::reactorFree() const {
    int used = 0;
    for (const SystemState& s : systems_)
        if (!s.subsystem) used += s.power > s.zoltan ? s.power - s.zoltan : 0;
    return reactorMax() - used;
}

int Ship::batteryBonus() const {
    const SystemState* b = system(data::SYS_BATTERY);
    return b && b->active > 0 ? 2 * b->usable() : 0;
}

bool Ship::findPath(int sx, int sy, int dx, int dy, Crew& c) const {
    // BFS over tiles. Moves: 8-neighbour inside a room, 4-neighbour through doors.
    const int n = gw_ * gh_;
    if (roomAt(sx, sy) < 0 || roomAt(dx, dy) < 0) return false;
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
    c.holdTile = false;
    if (!hostile(c)) c.stationRoom = roomId;
    if (c.room == roomId && !c.moving && c.tileX == c.destX && c.tileY == c.destY) return true;
    // Candidate slots: station slot first, then row-major.
    int slots[64], n = 0;
    const SystemState* sys = systemInRoom(roomId);
    if (sys && sys->stationSlot >= 0 && !hostile(c)) slots[n++] = sys->stationSlot;
    for (int i = 0; i < r->w * r->h && n < 64; ++i)
        if (!sys || i != sys->stationSlot || hostile(c)) slots[n++] = i;
    for (int k = 0; k < n; ++k) {
        int tx = r->x + slots[k] % r->w, ty = r->y + slots[k] / r->w;
        if (tileReserved(tx, ty, ci, c.owner)) continue;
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

bool Ship::moveCrewToTile(int ci, int tx, int ty) {
    if (ci < 0 || ci >= int(crew_.size())) return false;
    Crew& c = crew_[size_t(ci)];
    int room = roomAt(tx, ty);
    if (!c.alive || room < 0 || tileReserved(tx, ty, ci, c.owner)) return false;
    if (c.destX == tx && c.destY == ty) {
        c.stationRoom = room;
        return true;
    }
    int sx = int(floorf(c.x / T)), sy = int(floorf(c.y / T));
    if (roomAt(sx, sy) < 0) {
        sx = c.tileX;
        sy = c.tileY;
    }
    if (!findPath(sx, sy, tx, ty, c)) return false;
    c.working = false;
    c.workX = c.workY = -1;
    c.stationRoom = room;
    c.destX = tx;
    c.destY = ty;
    c.moving = c.pathLen > 0 || fabsf(c.x - (tx + 0.5f) * T) > 0.5f || fabsf(c.y - (ty + 0.5f) * T) > 0.5f;
    c.manning = false;
    if (c.pathLen == 0) {
        c.pathX[0] = int16_t(tx);
        c.pathY[0] = int16_t(ty);
        c.pathLen = 1;
    }
    return true;
}

void Ship::returnToStations() {
    // Several passes: a station tile may be reserved by a crew member that is about to leave it.
    std::vector<char> done(crew_.size(), 0);
    for (int pass = 0; pass < 4; ++pass) {
        bool progress = false;
        for (int i = 0; i < int(crew_.size()); ++i) {
            const Crew& c = crew_[size_t(i)];
            if (done[size_t(i)] || !c.alive || hostile(c) || c.traits.drone || c.stationX < 0) {
                done[size_t(i)] = 1;
                continue;
            }
            if (c.destX == c.stationX && c.destY == c.stationY) {
                done[size_t(i)] = 1;
                continue;
            }
            if (moveCrewToTile(i, c.stationX, c.stationY)) {
                done[size_t(i)] = 1;
                progress = true;
                continue;
            }
            // Swap: the tile is held by j whose station is where we stand. Release j's tile, take
            // it, then send j to ours.
            for (int j = 0; j < int(crew_.size()); ++j) {
                Crew& o = crew_[size_t(j)];
                if (j == i || done[size_t(j)] || !o.alive || o.owner != c.owner || o.destX != c.stationX ||
                    o.destY != c.stationY)
                    continue;
                if (o.stationX != c.destX || o.stationY != c.destY) break;
                const int ox = o.destX, oy = o.destY;
                o.destX = o.destY = -9999;
                if (moveCrewToTile(i, c.stationX, c.stationY)) {
                    if (!moveCrewToTile(j, o.stationX, o.stationY)) moveCrew(j, roomAt(o.stationX, o.stationY));
                    done[size_t(i)] = done[size_t(j)] = 1;
                    progress = true;
                } else {
                    o.destX = ox;
                    o.destY = oy;
                }
                break;
            }
        }
        if (!progress) break;
    }
    // Still blocked (station taken by someone who stays): go to the station's room instead.
    for (int i = 0; i < int(crew_.size()); ++i)
        if (!done[size_t(i)]) {
            const Crew& c = crew_[size_t(i)];
            int room = roomAt(c.stationX, c.stationY);
            if (room >= 0 && c.room != room) moveCrew(i, room);
        }
    // Crew headed to their exact saved tile keep it (no auto-manning of a free console there).
    for (Crew& c : crew_)
        if (c.alive && !hostile(c) && !c.traits.drone)
            c.holdTile = c.stationX >= 0 && c.destX == c.stationX && c.destY == c.stationY;
}

void Ship::saveStations() {
    for (Crew& c : crew_)
        if (c.alive && !hostile(c) && !c.traits.drone) {
            c.stationX = c.destX;
            c.stationY = c.destY;
        }
}

void Ship::updateManning(Crew& c) {
    c.manning = false;
    if (hostile(c) || c.traits.drone) return;
    const SystemState* s = systemInRoom(c.room);
    if (!s || s->stationSlot < 0) return;
    const data::Room* r = layout_.room(c.room);
    int tx = r->x + s->stationSlot % r->w, ty = r->y + s->stationSlot / r->w;
    if (c.tileX == tx && c.tileY == ty) {
        c.manning = true;
        c.facing = s->stationDir;
    }
}

void Ship::autoMan(int ci) {
    // Idle crew of the ship's current side (mind-controlled crew follow their controller) walk to a free
    // console of a manned system in their room; one per console (tile reservation by destination).
    // Observed in the original; trigger details UNVERIFIED (docs/mechanics/crew.md "Auto-manning").
    Crew& c = crew_[size_t(ci)];
    if (!c.alive || hostile(c) || c.traits.drone || c.moving || c.working || c.fighting || c.punching ||
        c.manning || c.stun > 0 || c.holdTile)
        return;
    const data::Room* r = layout_.room(c.room);
    if (!r || roomAt(c.tileX, c.tileY) != c.room) return;
    for (const SystemState& s : systems_) {
        if (s.room != c.room || s.stationSlot < 0) continue;
        const int tx = r->x + s.stationSlot % r->w, ty = r->y + s.stationSlot / r->w;
        if (c.tileX == tx && c.tileY == ty) return;
        if (tileReserved(tx, ty, ci, c.owner)) continue;
        moveCrewToTile(ci, tx, ty);
        return;
    }
}

void Ship::tick(float dt) {
    crewStims_ = augValue("CREW_STIMS", 0.25f);
    for (RoomState& r : rooms_)
        if (r.lockdown > 0) r.lockdown -= dt;
    const SystemState* dsys = system(data::SYS_DOORS);
    const bool doorsHacked = dsys && dsys->hacked > 0;
    for (DoorState& d : doors_) {
        if (d.passTimer > 0) d.passTimer -= dt;
        d.locked = doorsHacked;
        if (d.broken > 0) {
            d.broken -= dt;
            if (d.broken <= 0) d.hp = 0;  // closes again, back to full strength
        }
    }
    tickSystemsState(dt);
    tickOxygen(dt);
    tickFire(dt);
    tickFights(dt);
    tickIntruders(dt);
    tickJobs(dt);
    tickInternalDrones(dt);
    tickCrewHazards(dt);
    tickCombatSystems(dt);

    for (Crew& c : crew_) {
        if (!c.alive) continue;
        c.animTime += dt;
        if (c.lockdownCd > 0) c.lockdownCd = fmaxf(0.0f, c.lockdownCd - dt);
        if (c.stun > 0) {
            c.stun -= dt;
            continue;
        }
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
        // auto-open the door being crossed; blast doors stop boarders (and, hacked, our own crew)
        if (nx != c.tileX || ny != c.tileY) {
            int d = doorBetween(c.tileX, c.tileY, nx, ny);
            if (d >= 0 && (roomLocked(c.room) || roomLocked(roomAt(nx, ny)))) continue;  // waits at the wall
            if (d >= 0) {
                DoorState& door = doors_[size_t(d)];
                const int lvl = !hostile(c) ? (door.locked ? 3 : 0) : door.locked ? 0 : doorLevel();
                if (lvl >= 2 && !door.open()) {
                    door.hp += fmaxf(c.traits.fightMul, 0.5f) * dt;
                    c.punching = true;  // attack animation (punch up/down)
                    if (door.hp >= kDoorBreak[lvl > 4 ? 4 : lvl]) door.broken = kDoorBrokenTime;
                    continue;
                }
                if (!door.locked) door.passTimer = kDoorPassTime;
            }
        }
        float step = kWalkSpeed * c.traits.moveMul * (hostile(c) ? 1.0f : 1.0f + crewStims_) * dt;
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

// ---------------------------------------------------------------------------
// Power

bool Ship::powerUp(data::SystemId id) {
    if (id == data::SYS_WEAPONS) {
        for (int i = 0; i < int(weapons_.size()); ++i)
            if (!weapons_[size_t(i)].powered) return setWeaponPowered(i, true);
        return false;
    }
    if (id == data::SYS_DRONES) {
        for (int i = 0; i < int(drones_.size()); ++i)
            if (!drones_[size_t(i)].powered) return setDronePowered(i, true);
        return false;
    }
    for (SystemState& s : systems_) {
        if (s.id != id || s.subsystem) continue;
        if (reactorFree() <= 0) return false;
        const int step = powerStep(s);
        if (s.power + step > s.usable()) continue;  // full: next system of the same kind (artillery)
        s.power += step;
        if (reactorFree() < 0) {
            s.power -= step;
            return false;
        }
        s.want = s.power;
        return true;
    }
    return false;
}

bool Ship::powerDown(data::SystemId id) {
    if (id == data::SYS_WEAPONS) {
        for (int i = int(weapons_.size()) - 1; i >= 0; --i)
            if (weapons_[size_t(i)].powered) return setWeaponPowered(i, false);
        return false;
    }
    if (id == data::SYS_DRONES) {
        for (int i = int(drones_.size()) - 1; i >= 0; --i)
            if (drones_[size_t(i)].powered) return setDronePowered(i, false);
        return false;
    }
    for (SystemState& s : systems_) {
        if (s.id != id || s.subsystem || s.power <= 0) continue;
        s.power = evenFloor(s, s.power - powerStep(s) < 0 ? 0 : s.power - powerStep(s));
        s.want = s.power;
        return true;
    }
    return false;
}

// Reactor bars it takes to add `need` bars to a system: its Zoltan bars pay first, so a 3-power
// weapon in a weapons room with one Zoltan and nothing powered takes 2 (FTL wiki "Zoltan").
static int reactorCost(const SystemState& s, int need) {
    auto fromReactor = [&](int p) { return p > s.zoltan ? p - s.zoltan : 0; };
    return fromReactor(s.power + need) - fromReactor(s.power);
}

bool Ship::setSlotPowered(data::SystemId sysId, int need, bool& flag, bool on) {
    if (flag == on) return true;
    SystemState* sys = systemMut(sysId);
    if (!sys) return false;
    if (on) {
        if (sys->power + need > sys->usable() || reactorFree() < reactorCost(*sys, need)) return false;
        sys->power += need;
    } else {
        sys->power -= need;
        if (sys->power < 0) sys->power = 0;
    }
    sys->want = sys->power;
    flag = on;
    return true;
}

bool Ship::setWeaponPowered(int i, bool on) {
    if (i < 0 || i >= int(weapons_.size())) return false;
    WeaponState& w = weapons_[size_t(i)];
    if (!setSlotPowered(data::SYS_WEAPONS, w.bp->power, w.powered, on)) return false;
    w.autoOff = false;  // the player's choice from now on
    if (!on) {
        w.boost = 0;
        w.chargedLevels = 0;
    }
    return true;
}

bool Ship::setDronePowered(int i, bool on) {
    if (i < 0 || i >= int(drones_.size())) return false;
    DroneState& d = drones_[size_t(i)];
    if (on && !d.powered && !d.deployed && droneParts_ <= 0) return false;
    if (!setSlotPowered(data::SYS_DRONES, d.bp->power, d.powered, on)) return false;
    if (on && !d.deployed) {
        --droneParts_;
        d.deployed = true;
        d.launched = false;
        d.timer = 0;
        d.uses = 0;
        d.room = -1;
        d.at = -1;
        d.travel = 0;
        d.angle = float(i) * 2.1f;
        if (d.bp->kind == data::DroneType::Shield && superShieldMax_ < kSuperShield) superShieldMax_ = kSuperShield;
    }
    return true;
}

void Ship::enforcePower() {
    // Battery ended or reactor shrank: drop power from the end until the reactor balances.
    for (int i = int(drones_.size()) - 1; i >= 0 && reactorFree() < 0; --i)
        if (drones_[size_t(i)].powered) setDronePowered(i, false);
    for (int i = int(weapons_.size()) - 1; i >= 0 && reactorFree() < 0; --i)
        if (weapons_[size_t(i)].powered) setWeaponPowered(i, false);
    for (int i = int(systems_.size()) - 1; i >= 0 && reactorFree() < 0; --i) {
        SystemState& s = systems_[size_t(i)];
        while (!s.subsystem && s.power > 0 && reactorFree() < 0 && s.id != data::SYS_WEAPONS && s.id != data::SYS_DRONES)
            --s.power;  // keeps `want`, restored when power returns
    }
}

// ---------------------------------------------------------------------------
// Activated systems

bool Ship::systemReady(data::SystemId id) const {
    const SystemState* s = system(id);
    return s && s->power > 0 && s->charge >= 1.0f && s->hacked <= 0 && s->active <= 0;
}

void Ship::consumeCharge(data::SystemId id) {
    if (SystemState* s = systemMut(id)) s->charge = 0;
}

bool Ship::activateCloak() {
    if (!systemReady(data::SYS_CLOAKING)) return false;
    SystemState* s = systemMut(data::SYS_CLOAKING);
    s->active = kCloakPerLevel * float(s->power);
    s->charge = 0;
    return true;
}

bool Ship::cloaked() const {
    const SystemState* s = system(data::SYS_CLOAKING);
    return s && s->active > 0;
}

bool Ship::activateBattery() {
    SystemState* s = systemMut(data::SYS_BATTERY);
    if (!s || s->usable() <= 0 || s->charge < 1.0f || s->active > 0 || s->hacked > 0) return false;
    s->active = kBatteryTime;
    s->charge = 0;
    return true;
}

// Zoltan crew standing in a system room give it one free bar each, up to its working (undamaged)
// level; ion doesn't remove them (SystemState::ionLost) (FTL wiki "Zoltan"; own crew only). Leaving takes the bar back from that system if the
// reactor can't cover it.
void Ship::updateZoltanPower() {
    for (SystemState& s : systems_) {
        if (s.subsystem) {
            s.zoltan = 0;
            continue;
        }
        // A Zoltan held at the doors of a locked room (hacking drone / lockdown) still stands in it.
        const bool locked = roomLocked(s.room);
        int n = 0;
        for (const Crew& c : crew_)
            if (c.alive && c.traits.powers && !hostile(c) && (!c.moving || locked) && c.room == s.room) ++n;
        if (n > s.working()) n = s.working();  // ion does not take Zoltan bars
        const int was = s.zoltan;
        s.zoltan = n;
        if (n > 0 && s.id != data::SYS_WEAPONS && s.id != data::SYS_DRONES) {
            // A Zoltan bar replaces a reactor bar of the system (total power unchanged, the reactor
            // is relieved); it only adds power where the system has fewer bars than Zoltans.
            if (s.power < n) s.power = n;
        }
        if (n < was) {
            while (reactorFree() < 0 && s.power > 0) {
                if (s.id == data::SYS_WEAPONS) {
                    int k = int(weapons_.size()) - 1;
                    while (k >= 0 && !weapons_[size_t(k)].powered) --k;
                    if (k < 0 || !setWeaponPowered(k, false)) break;
                    weapons_[size_t(k)].autoOff = true;  // comes back with the Zoltan / spare power
                } else if (s.id == data::SYS_DRONES) {
                    int k = int(drones_.size()) - 1;
                    while (k >= 0 && !drones_[size_t(k)].powered) --k;
                    if (k < 0 || !setDronePowered(k, false)) break;
                } else {
                    --s.power;  // keeps `want`
                }
            }
        }
    }
}

void Ship::tickSystemsState(float dt) {
    updateZoltanPower();
    bool batteryWasOn = batteryBonus() > 0;
    for (SystemState& s : systems_) {
        if (s.ion > 0) {
            s.ionTimer -= dt;
            if (s.ionTimer <= 0) {
                --s.ion;
                s.ionTimer = s.ion > 0 ? kIonTime : 0;
            }
        }
        if (s.hacked > 0) s.hacked -= dt;
        if (s.active > 0) {
            s.active -= dt;
            if (s.hacked > 0 && s.id == data::SYS_CLOAKING) s.active = 0;  // hacking breaks cloak
            if (s.power <= 0 && s.id != data::SYS_BATTERY) s.active = 0;
        }
        if (isActivated(s.id)) {
            int level = s.subsystem ? s.usable() : s.power;
            // BATTERY_BOOSTER: the battery's lock (recharge) time is halved.
            const float ct = chargeTime(s.id, level) * (s.id == data::SYS_BATTERY && hasAugment("BATTERY_BOOSTER") ? 0.5f : 1.0f);
            if (level > 0 && s.active <= 0 && s.hacked <= 0) s.charge = fminf(1.0f, s.charge + dt / ct);
            else if (level <= 0) s.charge = 0;
        }
        if (s.subsystem) {
            s.power = s.usable();
            continue;
        }
        if (s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES) continue;  // slot-driven
        if (s.power > s.usable()) s.power = s.usable();
    }
    if (batteryWasOn && batteryBonus() == 0) enforcePower();
    if (reactorFree() < 0) enforcePower();
    // Restore requested power after damage / ion if the reactor allows.
    for (SystemState& s : systems_) {
        if (s.subsystem || s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES) continue;
        // damage / ion / limits can leave shields odd; a lone Zoltan bar may fill the buffer
        if (s.power != s.zoltan) s.power = evenFloor(s, s.power);
        const int step = powerStep(s);
        while (s.power + step <= s.want && s.power + step <= s.usable()) {
            s.power += step;
            if (reactorFree() < 0) {  // Zoltan bars count, so test the real cost
                s.power -= step;
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Combat systems. UNVERIFIED tuning (docs/mechanics/combat.md).

int Ship::shieldMax() const {
    const SystemState* s = system(data::SYS_SHIELDS);
    return s ? s->power / 2 : 0;
}

// A jump (and the FTL drive's charging) needs the pilot at the console: a powered, unhacked piloting
// system with a crewman on its seat (autopilot, pilot level 2+, flies without one: the same rule the
// drive already used for charging).
bool Ship::pilotReady() const {
    const SystemState* pil = system(data::SYS_PILOT);
    if (!pil) return true;  // no piloting system at all (only bare test hulls): nothing to wait for
    return pil->power > 0 && pil->hacked <= 0 && (pil->manned || automated_ || pil->usable() >= 2);
}

int Ship::evasion() const {
    const SystemState* eng = system(data::SYS_ENGINES);
    const SystemState* pil = system(data::SYS_PILOT);
    int cloak = cloaked() ? 60 : 0;
    if (!eng || !pil || eng->power <= 0 || pil->power <= 0 || eng->hacked > 0 || pil->hacked > 0) return cloak;
    int e = kEngineEvasion[eng->power > 8 ? 8 : eng->power];
    bool pilotManned = pil->manned || automated_;
    if (eng->manned || automated_) {
        const Crew* c = manner(data::SYS_ENGINES);
        e += kMannedEvasion[c ? c->skillLevel(SK_ENGINES) : 0];
    }
    if (pilotManned) {
        const Crew* c = manner(data::SYS_PILOT);
        e += kMannedEvasion[c ? c->skillLevel(SK_PILOT) : 0];
    } else {
        int lvl = pil->usable();  // autopilot by pilot level (UNVERIFIED: 0 / 50 % / 80 %)
        e = lvl >= 3 ? e * 8 / 10 : lvl == 2 ? e / 2 : 0;
    }
    return e + cloak;
}

void Ship::tickCombatSystems(float dt) {
    // Shields: recharge one layer at a time up to power/2; hacked shields drain.
    const SystemState* sh = system(data::SYS_SHIELDS);
    int smax = shieldMax();
    if (shieldLayers_ > smax) shieldLayers_ = smax;
    if (sh && sh->hacked > 0) {
        shieldCharge_ = 0;
        shieldDrain_ += dt;
        if (shieldDrain_ >= kShieldDrainHacked && shieldLayers_ > 0) {
            shieldDrain_ = 0;
            --shieldLayers_;
        }
    } else if (shieldLayers_ < smax) {
        // 3+ layer systems recharge faster: +0.166 per layer above 2 (wiki "Shields": 2 / 1.72 /
        // 1.5 / 1.33 s). The odd spare bar is only a damage buffer.
        const float layerBoost = 1.0f + 0.166f * float(smax > 2 ? smax - 2 : 0);
        const Crew* shm = sh && sh->manned ? manner(data::SYS_SHIELDS) : nullptr;
        const float manned = !(sh && sh->manned) ? 1.0f : kMannedShield[shm ? shm->skillLevel(SK_SHIELDS) : 0];
        float rate = manned * layerBoost * (1.0f + augValue("SHIELD_RECHARGE", 0.15f));
        shieldCharge_ += dt * rate / kShieldRechargeTime;
        if (shieldCharge_ >= 1.0f) {
            shieldCharge_ = 0;
            ++shieldLayers_;
        }
    } else {
        shieldCharge_ = 0;
    }
    // Weapons / drones: depower from the last slot if damage/ion reduced the system below demand.
    SystemState* ws = systemMut(data::SYS_WEAPONS);
    if (ws) {
        int demand = 0;
        for (const WeaponState& w : weapons_) demand += w.powered ? w.bp->power : 0;
        for (int i = int(weapons_.size()) - 1; i >= 0 && demand > ws->usable(); --i)
            if (weapons_[size_t(i)].powered) {
                demand -= weapons_[size_t(i)].bp->power;
                weapons_[size_t(i)].powered = false;
                weapons_[size_t(i)].autoOff = true;
                weapons_[size_t(i)].boost = 0;
                weapons_[size_t(i)].chargedLevels = 0;
            }
        ws->power = demand;
        // Repaired / ion worn off: weapons the system cut come back in slot order. UNVERIFIED.
        for (size_t i = 0; i < weapons_.size(); ++i) {
            WeaponState& w = weapons_[i];
            if (!w.autoOff || w.powered) continue;
            if (ws->power + w.bp->power > ws->usable() || reactorFree() < reactorCost(*ws, w.bp->power)) break;
            ws->power += w.bp->power;
            w.powered = true;
            w.autoOff = false;
        }
    }
    if (SystemState* ds = systemMut(data::SYS_DRONES)) {
        int demand = 0;
        for (const DroneState& d : drones_) demand += d.powered ? d.bp->power : 0;
        for (int i = int(drones_.size()) - 1; i >= 0 && demand > ds->usable(); --i)
            if (drones_[size_t(i)].powered) {
                demand -= drones_[size_t(i)].bp->power;
                drones_[size_t(i)].powered = false;
            }
        ds->power = demand;
    }
    // FTL drive (UNVERIFIED): ~40 s at engines 1, faster with more engine power; needs a pilot
    // (or autopilot level 2+) and unhacked engines/pilot.
    if (ftlCharge_ < 1.0f) {
        const SystemState* eng = system(data::SYS_ENGINES);
        if (eng && eng->power > 0 && eng->hacked <= 0 && system(data::SYS_PILOT) && pilotReady())
            ftlCharge_ = fminf(1.0f, ftlCharge_ + (ftlChargeTime_ > 0.0f
                                                       ? dt / (ftlChargeTime_ * ftlJam_)
                                                       : dt * (1.0f + 0.25f * float(eng->power - 1)) *
                                                             (1.0f + augValue("FTL_BOOSTER", 0.25f)) / (40.0f * ftlJam_)));
    }
    bool hacked = ws && ws->hacked > 0;
    // Manned: charge time cut by 10 / 15 / 20 % with the Weapons skill level (wiki "Crew skills").
    float mannedRate = 1.0f;
    if (ws && (ws->manned || automated_)) {
        const Crew* wm = manner(data::SYS_WEAPONS);
        mannedRate = 1.0f / (1.0f - kMannedWeapons[wm ? wm->skillLevel(SK_WEAPONS) : 0]);
    }
    float rate = mannedRate * (1.0f + augValue("AUTO_COOLDOWN", 0.10f));  // Automated Re-loader
    for (WeaponState& w : weapons_) {
        if (!w.powered) {
            w.charge = fmaxf(0.0f, w.charge - dt * 2.0f);
            w.chargedLevels = 0;
            continue;
        }
        if (hacked) {
            w.charge = fmaxf(0.0f, w.charge - dt);
            continue;
        }
        if (chargePaused_ || w.shotsLeft > 0) continue;
        float cd = w.cooldown();
        if (w.bp->chargeLevels > 1) {
            if (w.chargedLevels >= w.bp->chargeLevels) continue;
            w.charge += dt * rate;
            if (w.charge >= cd) {
                w.charge = 0;
                ++w.chargedLevels;
            }
        } else {
            w.charge = fminf(cd, w.charge + dt * rate);
        }
    }
    // Artillery: charge time = cooldown x (1.5 - 0.25 x system power), e.g. 50/40/30/20 s for the
    // Federation cruiser's beam (cooldown 40), 25/20/15/10 s for the flagship laser (cooldown 20)
    // (FTL wiki tables). No console, no manning bonus; unpowered drains fast; hacked drains.
    for (WeaponState& a : artillery_) {
        const SystemState& s = systems_[size_t(a.sys)];
        a.powered = s.power > 0;
        if (!a.powered) {
            a.charge = fmaxf(0.0f, a.charge - dt * 2.0f);
            continue;
        }
        if (s.hacked > 0) {
            a.charge = fmaxf(0.0f, a.charge - dt);
            continue;
        }
        if (chargePaused_ || a.shotsLeft > 0) continue;
        const float f = fmaxf(0.25f, 1.5f - 0.25f * float(s.power));
        a.charge = fminf(a.cooldown(), a.charge + dt / f);
    }
}

void Ship::damageCrewInRoom(int roomId, float hp, bool hostileOnly) {
    for (Crew& c : crew_)
        if (c.alive && c.room == roomId && (!hostileOnly || hostile(c))) {
            if (hp < 0 && c.traits.drone) continue;  // heal bombs don't repair drones
            c.hp -= hp;
            if (c.hp > c.traits.maxHp) c.hp = c.traits.maxHp;
        }
}

void Ship::ionize(int roomId, int bars) {
    if (bars <= 0) return;
    for (SystemState& s : systems_) {
        if (s.room != roomId) continue;
        s.ion = s.ion + bars > s.capacity ? s.capacity : s.ion + bars;
        s.ionTimer = kIonTime;
        if (s.id == data::SYS_CLOAKING) s.active = 0;
    }
}

void Ship::stunRoom(int roomId, float seconds) {
    for (Crew& c : crew_)
        if (c.alive && c.room == roomId && !c.traits.drone) {
            c.stun = fmaxf(c.stun, seconds);
            c.fighting = c.punching = c.working = false;
        }
}

int Ship::takeHit(int roomId, const data::WeaponBlueprint& w, int damageOverride, int boost, bool rollFire) {
    int dmg = damageOverride >= 0 ? damageOverride : w.damage;
    int ion = w.ion;
    if (boost > 0) {
        if (ion > 0) ion += boost;
        else dmg += boost;
    }
    int hullDmg = dmg;
    if (w.hullBust && !systemInRoom(roomId)) hullDmg *= 2;
    lastHitResisted_ = hullDmg > 0 && augRoll("ROCK_ARMOR", 0.15f);
    if (lastHitResisted_) hullDmg = 0;  // systems still take the hit
    hull_ -= hullDmg;
    if (hull_ < 0) hull_ = 0;
    int sysDmg = dmg + w.sysDamage;
    if (sysDmg > 0 && systemInRoom(roomId) && augRoll("SYSTEM_CASING", 0.15f)) sysDmg = 0;
    if (sysDmg != 0) damageSystemInRoom(roomId, sysDmg);
    int pers = dmg + w.persDamage;
    if (pers != 0) damageCrewInRoom(roomId, kCrewDamagePerPoint * float(pers));
    if (ion > 0 && augRoll("ION_ARMOR", 0.5f)) ion = 0;
    ionize(roomId, ion);
    if (w.stun > 0) stunRoom(roomId, w.stun);
    else if (w.stunChance > 0 && rng_.below(10) < uint32_t(w.stunChance)) stunRoom(roomId, kDefaultStun);
    if (rollFire && w.fireChance > 0 && rng_.below(10) < uint32_t(w.fireChance)) {
        startFire(roomId);
        // wiki "Fires": the Fire Bomb (100 %) starts 1-2 fires in its room. Applied to any sure-fire bomb.
        if (w.kind == data::WeaponType::Bomb && w.fireChance >= 10 && rng_.below(2)) startFire(roomId, true);
    }
    if (w.breachChance > 0 && rng_.below(10) < uint32_t(w.breachChance)) breachRoom(roomId);
    return hullDmg;
}

int Ship::randomSystemRoom() {
    int rooms[data::SYS_COUNT], n = 0;
    for (const SystemState& s : systems_)
        if (n < data::SYS_COUNT) rooms[n++] = s.room;
    if (n == 0) return layout_.roomCount ? layout_.rooms[0].id : -1;
    return rooms[rng_.below(uint32_t(n))];
}

int Ship::randomRoom() {
    if (!layout_.roomCount) return -1;
    return layout_.rooms[rng_.below(uint32_t(layout_.roomCount))].id;
}

// ---------------------------------------------------------------------------
// Boarding / crew fights

Crew Ship::removeCrew(int i) {
    Crew c = crew_[size_t(i)];
    crew_.erase(crew_.begin() + i);
    return c;
}

int Ship::addCrew(Crew c, int roomId) {
    const data::Room* r = layout_.room(roomId);
    // Room full (e.g. crew teleported back into an occupied teleporter room): the nearest room with
    // a free tile instead, by centre distance (stable: ties keep layout order).
    int order[data::kMaxRooms];
    const int nRooms = layout_.roomCount < data::kMaxRooms ? layout_.roomCount : data::kMaxRooms;
    for (int i = 0; i < nRooms; ++i) order[i] = i;
    if (r) {
        auto d2 = [&](int i) {
            const data::Room& q = layout_.rooms[i];
            const int dx = (2 * q.x + q.w) - (2 * r->x + r->w), dy = (2 * q.y + q.h) - (2 * r->y + r->h);
            return dx * dx + dy * dy;
        };
        for (int i = 1; i < nRooms; ++i)  // insertion sort, at most kMaxRooms
            for (int j = i; j > 0 && d2(order[j]) < d2(order[j - 1]); --j) {
                const int t = order[j];
                order[j] = order[j - 1];
                order[j - 1] = t;
            }
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (int ri = 0; ri < nRooms; ++ri) {
            const data::Room& rr = pass == 0 && r ? *r : layout_.rooms[order[ri]];
            for (int slot = 0; slot < rr.w * rr.h; ++slot) {
                int tx = rr.x + slot % rr.w, ty = rr.y + slot / rr.w;
                if (tileReserved(tx, ty, -1, c.owner)) continue;
                c.tileX = c.destX = tx;
                c.tileY = c.destY = ty;
                c.x = (tx + 0.5f) * T;
                c.y = (ty + 0.5f) * T;
                c.room = rr.id;
                c.moving = c.working = c.manning = c.fighting = c.punching = false;
                c.pathLen = c.pathPos = 0;
                c.workX = c.workY = -1;
                if (!hostile(c)) {
                    c.stationRoom = rr.id;
                    if (c.stationX < 0) {  // new crew: station where they appear
                        c.stationX = tx;
                        c.stationY = ty;
                    }
                }
                crew_.push_back(c);
                updateManning(crew_.back());
                return int(crew_.size()) - 1;
            }
            if (pass == 0) break;
        }
    }
    return -1;
}

int Ship::intruderCount() const {
    int n = 0;
    for (const Crew& c : crew_) n += c.alive && hostile(c);
    return n;
}

int Ship::nativeCount() const {
    int n = 0;
    for (const Crew& c : crew_) n += c.alive && c.trueOwner() == side_ && !c.traits.drone;  // incl. mind controlled
    return n;
}

int Ship::crewIndexByUid(int uid) const {
    for (int i = 0; i < int(crew_.size()); ++i)
        if (crew_[size_t(i)].uid == uid) return i;
    return -1;
}

int Ship::teleporterRoom() const {
    const SystemState* s = system(data::SYS_TELEPORTER);
    return s ? s->room : -1;
}

bool Ship::hostileInRoom(int roomId, int owner) const {
    for (const Crew& c : crew_)
        if (c.alive && c.room == roomId && c.owner != owner) return true;
    return false;
}

void Ship::tickFights(float dt) {
    // Crew standing in a room with hostile crew fight the first hostile there. UNVERIFIED rates.
    // Target: the hostile on the same tile if any, else the nearest one in the room (our choice).
    // Facing uses the drawn positions (crewDrawX), so two crew sharing a tile face each other.
    for (Crew& c : crew_) c.punching = false;
    for (size_t i = 0; i < crew_.size(); ++i) {
        Crew& c = crew_[i];
        c.fighting = false;
        c.fightUid = 0;
        if (!c.alive || c.stun > 0 || c.moving || c.traits.ionizer) continue;
        int target = -1;
        float best = 1e9f;
        for (size_t j = 0; j < crew_.size(); ++j) {
            const Crew& o = crew_[j];
            if (!o.alive || o.owner == c.owner || o.room != c.room) continue;
            float d = fabsf(o.x - c.x) + fabsf(o.y - c.y);
            if (d < best) {
                best = d;
                target = int(j);
            }
        }
        if (target < 0) continue;
        Crew& t = crew_[size_t(target)];
        c.fighting = true;
        c.holdTile = false;
        c.fightUid = t.uid;
        c.working = false;
        c.manning = false;
        const float dx = crewDrawX(target) - crewDrawX(int(i)), dy = t.y - c.y;
        if (fabsf(dx) >= fabsf(dy) && fabsf(dx) > 0.01f) c.facing = dx > 0 ? Facing::Right : Facing::Left;
        else if (fabsf(dy) > 0.01f) c.facing = dy > 0 ? Facing::Down : Facing::Up;
        const bool wasUp = t.hp > 0;
        t.hp -= kCrewDps * c.traits.fightMul * c.combatSkillMul() * dt;
        if (wasUp && t.hp <= 0 && !t.traits.drone) {
            c.addXp(SK_COMBAT);  // wiki: the killing blow
            if (c.trueOwner() == 0) ++c.kills;  // score screen crew record
        }
    }
}

void Ship::tickIntruders(float dt) {
    for (SystemState& s : systems_) s.sabotaged = false;
    for (int i = 0; i < int(crew_.size()); ++i) {
        Crew& c = crew_[size_t(i)];
        if (!c.alive || !hostile(c) || c.stun > 0 || c.moving || c.fighting) continue;
        // Ion intruder: keeps the system it stands in ionized (defenders or not), then moves on
        // once it is fully ionized. Rate: wiki 3 ion per 8.2-10 s pulse, averaged.
        auto target = [&](const SystemState& s) {
            return c.traits.ionizer ? s.ion < s.capacity - s.damage : s.damage < s.capacity;
        };
        SystemState* here = nullptr;
        for (SystemState& s : systems_)
            if (s.room == c.room && target(s)) here = &s;
        if (c.traits.ionizer) {
            c.ionAcc += dt;
            if (c.ionAcc >= kIonIntruder) {
                c.ionAcc = 0;
                if (here) ionize(c.room, 1);
                else  // keep an already fully ionized system from wearing off
                    for (SystemState& s : systems_)
                        if (s.room == c.room && s.ion > 0) s.ionTimer = kIonTime;
            }
            if (here) continue;
        }
        // Sabotage the system in this room while no defenders are present.
        if (here && !c.traits.ionizer) {
            c.punching = true;  // punch anim while sabotaging (UNVERIFIED which anim the original uses)
            here->sabotaged = true;
            here->damageAcc += kSabotage * c.traits.fightMul * c.combatSkillMul() * dt;
            while (here->damageAcc >= 1.0f && here->damage < here->capacity) {
                here->damageAcc -= 1.0f;
                damageSystemInRoom(c.room, 1);
                c.addXp(SK_COMBAT);  // wiki: damaging a system level by sabotage
                // wiki "Boarding": sabotage that destroys a system completely also costs 1 hull (as fire).
                if (here->damage >= here->capacity && hull_ > 0) --hull_;
            }
            continue;
        }
        if (holdIntruders_ && !c.traits.drone && !c.mind) continue;  // player's boarders: orders only
        // Walk to the nearest room with an intact system (by room-center distance).
        float cx = c.x, cy = c.y, best = 1e9f;
        int bestRoom = -1;
        for (const SystemState& s : systems_) {
            if (!target(s)) continue;
            float rx, ry;
            if (!roomCenterPx(s.room, rx, ry)) continue;
            float d = fabsf(rx - cx) + fabsf(ry - cy);
            if (d < best) {
                best = d;
                bestRoom = s.room;
            }
        }
        if (bestRoom >= 0 && bestRoom != c.room) moveCrew(i, bestRoom);
    }
}

// Internal drones walk to their target room at crew walking speed (no <speed> in their
// blueprints; UNVERIFIED), Drone Reactor Booster (DRONE_SPEED) +25 %. True once there.
bool Ship::droneArrive(DroneState& d, float dt) {
    if (d.room < 0) return false;
    if (d.at == d.room) return true;
    if (d.travel <= 0) {  // start the walk
        float x0, y0, x1, y1;
        const SystemState* bay = system(data::SYS_DRONES);
        const int from = d.at >= 0 ? d.at : bay ? bay->room : d.room;
        if (!roomCenterPx(from, x0, y0) || !roomCenterPx(d.room, x1, y1)) {
            d.at = d.room;
            return true;
        }
        d.travel = (fabsf(x1 - x0) + fabsf(y1 - y0)) / (kWalkSpeed * (1.0f + augValue("DRONE_SPEED", 0.25f)));
        if (d.travel <= 0) {
            d.at = d.room;
            return true;
        }
    }
    d.travel -= dt;
    if (d.travel > 0) return false;
    d.travel = 0;
    d.at = d.room;
    return true;
}

void Ship::tickInternalDrones(float dt) {
    for (DroneState& d : drones_) {
        if (d.bp->kind == data::DroneType::Shield && !d.powered) d.timer = 0;  // wiki: depowering resets it
        if (!d.deployed || !d.powered) continue;
        const SystemState* ds = system(data::SYS_DRONES);
        if (ds && ds->hacked > 0) continue;
        switch (d.bp->kind) {
            case data::DroneType::ShipRepair:
                if (hull_ >= hullMax_) break;
                d.timer += dt;
                if (d.timer >= kHullRepairInterval) {
                    d.timer = 0;
                    repairHull(1);
                    if (++d.uses >= kHullRepairMax) {  // used up
                        d.deployed = false;
                        bool f = d.powered;
                        setSlotPowered(data::SYS_DRONES, d.bp->power, f, false);
                        d.powered = f;
                    }
                }
                break;
            case data::DroneType::Repair: {
                // Puts out fires first (wiki "Fires": repair drones head to rooms on fire), then
                // fixes the first damaged system found; works like one engi.
                if (d.room >= 0) {
                    const SystemState* s = systemInRoom(d.room);
                    if (roomFires(d.room) <= 0 && (!s || s->damage <= 0)) d.room = -1;
                }
                if (d.room < 0) {
                    for (int i = 0; i < layout_.roomCount && d.room < 0; ++i)
                        if (roomFires(layout_.rooms[i].id) > 0) d.room = layout_.rooms[i].id;
                    for (const SystemState& s : systems_)
                        if (d.room < 0 && s.damage > 0) { d.room = s.room; break; }
                    d.travel = 0;  // new target: walk there
                }
                if (d.room < 0 || !droneArrive(d, dt)) break;
                if (roomFires(d.room) > 0) {  // engi: repair x2, fire x1.2
                    fightFire(d.room, kFireFight * 2.0f * 1.2f * dt);
                    break;
                }
                for (SystemState& s : systems_)
                    if (s.room == d.room && s.damage > 0) {
                        s.repairActive = true;
                        s.repairProgress += kSysRepair * 2.0f * dt;
                        if (s.repairProgress >= 1.0f) {
                            s.repairProgress = 0;
                            --s.damage;
                        }
                    }
                break;
            }
            case data::DroneType::Battle: {
                if (d.room < 0 || !hostileInRoom(d.room, side_)) {
                    d.room = -1;
                    for (const Crew& c : crew_)
                        if (c.alive && hostile(c)) { d.room = c.room; break; }
                    if (d.room != d.at) d.travel = 0;  // new target: walk there
                }
                if (d.room >= 0 && droneArrive(d, dt)) damageCrewInRoom(d.room, kCrewDps * 1.5f * dt, true);
                break;
            }
            case data::DroneType::Shield: {
                // Shield Overcharger: +1 super shield point, slower the more are up (wiki "Drone
                // Control": 8/10/13/16/20 s at 0..4 points; the blueprint's cooldown is not used).
                static constexpr float kOvercharge[5] = {8, 10, 13, 16, 20};
                if (superShieldMax_ < kSuperShield) superShieldMax_ = kSuperShield;
                if (superShield_ >= superShieldMax_) {
                    d.timer = 0;
                    break;
                }
                d.timer += dt;
                if (d.timer >= kOvercharge[superShield_ < 4 ? superShield_ : 4]) {
                    d.timer = 0;
                    ++superShield_;
                }
                break;
            }
            default: break;  // space drones: Battle
        }
    }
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

bool Ship::crystalLockdown(int i) {
    if (i < 0 || i >= int(crew_.size())) return false;
    Crew& c = crew_[size_t(i)];
    if (!c.alive || c.race != "crystal" || c.stun > 0 || c.lockdownCd > 0 || roomIndex(c.room) < 0) return false;
    lockRoom(c.room, kCrystalLockTime);
    c.lockdownCd = kCrystalRecharge;
    return true;
}

void Ship::lockRoom(int roomId, float seconds) {
    const int i = roomIndex(roomId);
    if (i >= 0 && rooms_[size_t(i)].lockdown < seconds) rooms_[size_t(i)].lockdown = seconds;
}

float Ship::roomLockdown(int roomId) const {
    const int i = roomIndex(roomId);
    return i >= 0 ? rooms_[size_t(i)].lockdown : 0.0f;
}

bool Ship::roomLocked(int roomId) const {
    if (roomLockdown(roomId) > 0) return true;
    for (const SystemState& s : systems_)
        if (s.room == roomId && s.hackAttached) return true;  // "Lockdown a system room" (hacking tooltip)
    return false;
}

float Ship::roomOxygen(int roomId) const {
    int i = roomIndex(roomId);
    return i >= 0 ? rooms_[size_t(i)].oxygen : 0.0f;
}

int Ship::livingCrew() const {
    int n = 0;
    for (const Crew& c : crew_) n += c.alive;
    return n;
}

void Ship::startFire(int roomId, bool unburnt) {
    const data::Room* r = layout_.room(roomId);
    if (!r) return;
    const int n = r->w * r->h;
    if (n <= 0) return;
    int slot = int(rng_.below(uint32_t(n)));
    if (unburnt) {  // the slot-th unburnt tile, wrapping; nothing if the room is all ablaze
        int free = n - roomFires(roomId);
        if (free <= 0) return;
        slot %= free;
        for (int i = 0; i < n; ++i) {
            const TileState* t = tileMut(r->x + i % r->w, r->y + i / r->w);
            if (t && t->fire <= 0 && slot-- == 0) {
                slot = i;
                break;
            }
        }
    }
    // One fire per tile; a new fire has full health (wiki "Fires"). Hitting a burning tile adds nothing.
    if (TileState* t = tileMut(r->x + slot % r->w, r->y + slot / r->w))
        if (t->fire <= 0 && roomOxygen(roomId) >= kFireNeedsO2) {  // no air, no fire (UNVERIFIED start rule)
            t->fire = 100;
            t->fireStarve = t->fireSpread = 0;
        }
}

int Ship::tileKeyAt(float gx, float gy) const {
    int tx = int(floorf(gx / T)), ty = int(floorf(gy / T));
    if (roomAt(tx, ty) < 0) return -1;
    return (ty - gy0_) * gw_ + (tx - gx0_);
}

void Ship::igniteAt(float gx, float gy) {
    const int tx = int(floorf(gx / T)), ty = int(floorf(gy / T)), room = roomAt(tx, ty);
    TileState* t = tileMut(tx, ty);
    if (t && room >= 0 && t->fire <= 0 && roomOxygen(room) >= kFireNeedsO2) {  // as startFire
        t->fire = 100;
        t->fireStarve = t->fireSpread = 0;
    }
}

int Ship::roomFires(int roomId) const {
    const data::Room* r = layout_.room(roomId);
    if (!r) return 0;
    int n = 0;
    for (int y = r->y; y < r->y + r->h; ++y)
        for (int x = r->x; x < r->x + r->w; ++x) {
            const TileState* t = tile(x, y);
            n += t && t->fire > 0;
        }
    return n;
}

int Ship::fireCount() const {
    int n = 0;
    for (const TileState& t : tiles_) n += t.fire > 0;
    return n;
}

int Ship::breachCount() const {
    int n = 0;
    for (const TileState& t : tiles_) n += t.breach > 0;
    return n;
}

int Ship::adjacentFires(int tx, int ty, float* spreadRate) const {
    static const int kN[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const int room = roomAt(tx, ty);
    int n = 0;
    float rate = 0;
    for (const auto& d : kN) {
        int nx = tx + d[0], ny = ty + d[1];
        int nr = roomAt(nx, ny);
        if (nr < 0) continue;
        const TileState* t = tile(nx, ny);
        if (!t || t->fire <= 0) continue;
        float r = kFireSpreadOpen;
        if (nr != room) {  // other room: only through a door (any kind); walls block
            int di = doorBetween(tx, ty, nx, ny);
            if (di < 0) continue;
            const DoorState& ds = doors_[size_t(di)];
            const SystemState* ds2 = system(data::SYS_DOORS);
            if (!ds.open() && !ds.locked && !(ds2 && ds2->hacked > 0))
                r = doorLevel() >= 2 ? kFireSpreadBlast : kFireSpreadDoor;
        }
        ++n;
        rate += r;
    }
    if (spreadRate) *spreadRate = rate;
    return n;
}

void Ship::fightFire(int roomId, float rate) {
    // All fighters in a room work the same fire (wiki "Fires"): the weakest, first in scan order.
    const data::Room* r = layout_.room(roomId);
    if (!r) return;
    TileState* best = nullptr;
    for (int y = r->y; y < r->y + r->h; ++y)
        for (int x = r->x; x < r->x + r->w; ++x) {
            TileState* t = tileMut(x, y);
            if (t && t->fire > 0 && (!best || t->fire < best->fire)) best = t;
        }
    if (best && (best->fire -= rate) <= 0) best->fire = best->fireStarve = 0;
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
        int d = s.damage + bars;
        s.damage = d > s.capacity ? s.capacity : d < 0 ? 0 : d;
        if (s.power > s.usable()) s.power = s.usable();  // damage removes power first
        if (s.damage >= s.capacity && s.id == data::SYS_CLOAKING) s.active = 0;
    }
}

void Ship::tickOxygen(float dt) {
    const SystemState* o2 = system(data::SYS_OXYGEN);
    if (!o2) {  // no oxygen system (auto-ships, Lanius ships): airless, always 0 %
        for (RoomState& r : rooms_) r.oxygen = 0.0f;
        return;
    }
    float refill = o2 && o2->power > 0 ? kO2RefillPerBar * float(o2->power) : -kO2Leak;
    if (o2 && o2->hacked > 0) refill = -kO2Leak * 3.0f;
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
            rooms_[size_t(a >= 0 ? a : b)].oxygen = 0.0f;  // vent instantly
        }
    }
    // Rooms with an open airlock stay at 0 even after the equalizing above refilled them.
    for (int i = 0; i < layout_.doorCount; ++i) {
        if (!doors_[size_t(i)].open()) continue;
        const data::Door& d = layout_.doors[i];
        int a = roomIndex(d.roomA), b = roomIndex(d.roomB);
        if ((a >= 0) != (b >= 0)) rooms_[size_t(a >= 0 ? a : b)].oxygen = 0.0f;
    }
    for (RoomState& r : rooms_) r.oxygen = fminf(100.0f, fmaxf(0.0f, r.oxygen));
}

void Ship::tickFire(float dt) {
    // Per burning tile: system damage, O2 starvation. Per unburnt tile next to fire: spread.
    // Fires never grow or heal; only crew / drones / Fire Suppression lower their health.
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        const float o2 = rooms_[size_t(i)].oxygen;
        int burning = 0;
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) {
                TileState* t = tileMut(x, y);
                if (t->fire <= 0) continue;
                // Starvation: the first time a fire meets < 10 % O2 a 5-14 s timer starts. It runs
                // down at (5 - adjacent fires) x 0.48 per second, whatever the O2 does afterwards; once
                // run out the fire goes out as soon as its room is below 10 %.
                if (t->fireStarve == 0 && o2 < kFireNeedsO2) t->fireStarve = 5.0f + float(rng_.below(10));
                if (t->fireStarve > 0) {
                    t->fireStarve -= float(5 - adjacentFires(x, y, nullptr)) * kFireStarveRate * dt;
                    if (t->fireStarve <= 0) t->fireStarve = -1;
                }
                if (t->fireStarve < 0 && o2 < kFireNeedsO2) {
                    t->fire = t->fireStarve = 0;
                    continue;
                }
                ++burning;
            }
        if (burning)
            for (SystemState& s : systems_)
                if (s.room == r.id && s.damage < s.capacity) {
                    s.damageAcc += kFireSysDamage * float(burning) * dt;
                    while (s.damageAcc >= 1.0f && s.damage < s.capacity) {
                        s.damageAcc -= 1.0f;
                        damageSystemInRoom(r.id, 1);
                        // wiki "Fires": burning a system down completely also costs 1 hull.
                        if (s.damage >= s.capacity && hull_ > 0) --hull_;
                    }
                }
    }
    // Spread: a tile next to fire gets a counter of 10-49; each adjacent fire drains it per second
    // by the door between them (1.6 same room / open / hacked, 32/35 closed level 0-1, 0.16 level
    // 2+). At 0 the tile ignites; with no fire next to it the counter clears. UNVERIFIED: no spread
    // into a room below 10 % O2 (same rule as startFire).
    for (int ty = gy0_; ty < gy0_ + gh_; ++ty)
        for (int tx = gx0_; tx < gx0_ + gw_; ++tx) {
            const int room = roomAt(tx, ty);
            if (room < 0) continue;
            TileState* t = tileMut(tx, ty);
            if (t->fire > 0) continue;
            float rate = 0;
            if (adjacentFires(tx, ty, &rate) == 0 || roomOxygen(room) < kFireNeedsO2) {
                t->fireSpread = 0;
                continue;
            }
            if (t->fireSpread <= 0) t->fireSpread = 10.0f + float(rng_.below(40));
            t->fireSpread -= rate * dt;
            if (t->fireSpread <= 0) t->fireSpread = -1;  // ignites below, after the scan
        }
    for (TileState& t : tiles_)
        if (t.fireSpread < 0) {
            t.fire = 100;
            t.fireSpread = t.fireStarve = 0;
        }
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
    // Partial bar progress is lost when nobody (crew or repair drone) worked on the system
    // since the last job tick, e.g. the crew left the room.
    for (SystemState& s : systems_) {
        if (!s.repairActive) s.repairProgress = 0;
        s.repairActive = false;
    }
    for (Crew& c : crew_) {
        if (!c.alive || hostile(c) || c.traits.drone || c.stun > 0 || c.fighting) continue;
        if (c.moving && !c.working) continue;  // player-ordered walk: don't interrupt
        const data::Room* r = layout_.room(c.room);
        if (!r) continue;
        // Pick job tile in room.
        int jx = -1, jy = -1, kind = 0;  // 1 fire, 2 breach, 3 repair
        int fx = -1, fy = -1;            // the fire being fought (kind 1)
        // Tiles another friendly crewman already works from: each fighter / fixer gets its own tile.
        auto claimed = [&](int x, int y) {
            for (const Crew& o : crew_)
                if (&o != &c && o.alive && o.owner == c.owner && o.working && o.workX == x && o.workY == y)
                    return true;
            return false;
        };
        // Someone else standing idle there (console, assigned tile): worse than a free tile.
        auto occupied = [&](int x, int y) {
            for (const Crew& o : crew_)
                if (&o != &c && o.alive && o.owner == c.owner && !o.working && o.tileX == x && o.tileY == y &&
                    o.room == c.room)
                    return true;
            return false;
        };
        // Fire: everyone in the room fights the same one, the weakest, first in scan order (wiki
        // "Fires", same pick as fightFire), but each from a tile of their own, next to it if possible.
        float weakest = 1e9f;
        for (int y = r->y; y < r->y + r->h; ++y)
            for (int x = r->x; x < r->x + r->w; ++x) {
                const TileState* t = tileMut(x, y);
                if (t->fire > 0 && t->fire < weakest) {
                    weakest = t->fire;
                    fx = x;
                    fy = y;
                }
            }
        if (fx >= 0) {
            kind = 1;
            auto cost = [&](int x, int y) {
                const int dx = abs(x - fx), dy = abs(y - fy), d = dx > dy ? dx : dy;
                float k2 = d == 0 ? 100.0f : float(d - 1) * 4.0f + (dx && dy ? 0.5f : 0.0f);  // beside it is best
                if (occupied(x, y)) k2 += 20.0f;
                return k2 + 0.01f * float(abs(x - c.tileX) + abs(y - c.tileY));
            };
            if (c.working && c.workKind == 1 && c.workX >= 0 && roomAt(c.workX, c.workY) == c.room &&
                !claimed(c.workX, c.workY) && abs(c.workX - fx) <= 1 && abs(c.workY - fy) <= 1 &&
                (c.workX != fx || c.workY != fy)) {
                jx = c.workX;  // already in position beside the fire: stay
                jy = c.workY;
            } else {
                float bestCost = 1e9f;
                for (int y = r->y; y < r->y + r->h; ++y)
                    for (int x = r->x; x < r->x + r->w; ++x) {
                        if (claimed(x, y)) continue;
                        const float k2 = cost(x, y);
                        if (k2 < bestCost) {
                            bestCost = k2;
                            jx = x;
                            jy = y;
                        }
                    }
                if (jx < 0) {  // nowhere else to stand (tiny room): share the burning tile
                    jx = fx;
                    jy = fy;
                }
            }
        } else {
            float best = 1e9f;
            for (int pass = 0; pass < 2 && jx < 0; ++pass)  // breaches: nearest unclaimed, else nearest
                for (int y = r->y; y < r->y + r->h; ++y)
                    for (int x = r->x; x < r->x + r->w; ++x) {
                        if (tileMut(x, y)->breach <= 0 || (!pass && claimed(x, y))) continue;
                        const float d = fabsf(float(x - c.tileX)) + fabsf(float(y - c.tileY));
                        if (d < best) {
                            best = d;
                            jx = x;
                            jy = y;
                        }
                    }
            if (jx >= 0) kind = 2;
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
            } else if (!c.moving && !c.manning) {
                updateManning(c);  // e.g. after a fight ended
                autoMan(int(&c - crew_.data()));
            }
            continue;
        }
        c.workKind = kind;
        if (c.workX != jx || c.workY != jy) {
            c.workX = jx;
            c.workY = jy;
            c.working = true;
            c.holdTile = false;
            if (c.tileX != jx || c.tileY != jy) walkTo(c, jx, jy);
            continue;
        }
        if (c.moving) continue;
        c.manning = false;
        TileState* t = tileMut(kind == 1 ? fx : jx, kind == 1 ? fy : jy);
        if (kind == 1) {  // wiki "Fires": 8 x repair x fire multiplier per second; a fire has 100 health
            // Face the fire for the extinguisher anim (<race>_fire_<dir>).
            const int dx = fx - c.tileX, dy = fy - c.tileY;
            if (abs(dx) >= abs(dy) && dx) c.facing = dx > 0 ? Facing::Right : Facing::Left;
            else if (dy) c.facing = dy > 0 ? Facing::Down : Facing::Up;
            t->fire -= kFireFight * c.traits.repairMul * c.repairSkillMul() * c.traits.fireMul * dt;
            if (t->fire <= 0) t->fire = t->fireStarve = 0;
        }
        else if (kind == 2) t->breach = fmaxf(0.0f, t->breach - kBreachRepair * c.traits.repairMul * c.repairSkillMul() * dt);
        else if (sys) {
            sys->repairActive = true;
            sys->repairProgress += kSysRepair * c.traits.repairMul * c.repairSkillMul() * dt;
            if (sys->repairProgress >= 1.0f) {
                sys->repairProgress = 0;
                --sys->damage;
                c.addXp(SK_REPAIR);  // wiki: the crewman who finishes a system level
                if (c.trueOwner() == 0) ++c.repairs;  // score screen crew record
            }
        }
    }
}

void Ship::tickCrewHazards(float dt) {
    const SystemState* med = system(data::SYS_MEDBAY);  // the clone bay heals on jumps only
    const float o2Masks = 1.0f - augValue("O2_MASKS", 0.5f);       // half damage from low oxygen
    const float nano = augValue("NANO_MEDBAY", 0.25f);             // heal outside the medbay
    // Slug Repair Gel / Fire Suppression: breaches / fires fix themselves (wiki "Augmentations":
    // gel = 75 % of a crewman (1 - value); suppression = a Crystal crewman per burning tile, wiki
    // "Fires": 8 x repair 1 x fire 1.0 = 8 fire health/s).
    const float gel = hasAugment("SLUG_GEL") ? 1.0f - augValue("SLUG_GEL", 0.25f) : 0.0f;
    const float ext = hasAugment("FIRE_EXTINGUISHERS") ? kFireFight * 1.0f : 0.0f;
    if (gel > 0 || ext > 0)
        for (TileState& t : tiles_) {
            if (gel > 0 && t.breach > 0) t.breach = fmaxf(0.0f, t.breach - kBreachRepair * gel * dt);
            if (ext > 0 && t.fire > 0 && (t.fire -= ext * dt) <= 0) t.fire = t.fireStarve = 0;
        }
    for (Crew& c : crew_) {
        if (!c.alive) continue;
        float o2 = roomOxygen(c.room);
        if (c.traits.needsO2 && o2 < kSuffocateBelow)
            c.hp -= kSuffocateDps * c.traits.suffocateMul * (hostile(c) ? 1.0f : o2Masks) * dt;
        // wiki "Fires": 2.128 hp/s for each fire in the room, wherever in the room (rock / drones immune).
        if (!c.traits.fireImmune) {
            const int fires = roomFires(c.room);
            if (fires > 0) c.hp -= kFireDps * float(fires) * dt;
        }
        if (med && med->power > 0 && c.room == med->room && !c.traits.drone) {
            // wiki "Medbay": 6.4 / 9.6 / 19.2 hp/s by power; hacked: 13 hp/s damage
            static const float kMedRate[4] = {0, 6.4f, 9.6f, 19.2f};
            float heal = kMedRate[med->power > 3 ? 3 : med->power] * dt;
            if (med->hacked > 0) c.hp -= kMedbayHacked * dt;
            else if (!hostile(c)) c.hp += heal;
        } else if (nano > 0 && !hostile(c) && !c.traits.drone) {
            c.hp += kMedbayHealPerBar * nano * dt;  // wiki: 1.6 hp/s = level-1 medbay x value
        }
        if (c.hp > c.traits.maxHp) c.hp = c.traits.maxHp;
        if (c.hp <= 0) {
            c.hp = 0;
            c.alive = false;
            c.moving = c.working = c.manning = c.fighting = c.punching = false;
            c.destX = c.destY = -9999;  // free reservation
            if (c.trueOwner() == side_) {  // ours: to our clone bay (others: Battle hands them over)
                c.cloneSeen = true;
                queueClone(c);
            }
        }
    }
    tickClones(dt);
    for (SystemState& s : systems_) {
        s.manned = false;
        for (const Crew& c : crew_)
            if (c.alive && c.manning && c.room == s.room) s.manned = true;
    }
}

// ---------------------------------------------------------------------------
// Run inventory / upgrades

bool Ship::addWeapon(const data::WeaponBlueprint* w) {
    if (!w || int(weapons_.size()) >= weaponSlots_) return false;
    WeaponState ws;
    ws.bp = w;
    weapons_.push_back(ws);
    return true;
}

bool Ship::addDrone(const data::DroneBlueprint* d) {
    // No Drone Control: no drone slots in use (the caller stows the drone in the cargo).
    if (!d || !system(data::SYS_DRONES) || int(drones_.size()) >= droneSlots_) return false;
    DroneState ds;
    ds.bp = d;
    drones_.push_back(ds);
    return true;
}

bool Ship::removeWeapon(int i) {
    if (i < 0 || i >= int(weapons_.size())) return false;
    setWeaponPowered(i, false);
    weapons_.erase(weapons_.begin() + i);
    return true;
}

bool Ship::removeDrone(int i) {
    if (i < 0 || i >= int(drones_.size())) return false;
    setDronePowered(i, false);
    drones_.erase(drones_.begin() + i);
    return true;
}

int Ship::addCrewMember(const std::string& race) {
    if (nativeCount() >= 8) return -1;
    Crew c;
    c.race = race;
    c.traits = raceTraits(race);
    c.hp = c.traits.maxHp;
    c.uid = nextUid_++;
    c.owner = side_;
    nameCrew(c);
    // Prefer an empty room without a station (crew quarters), else any free tile.
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        if (systemInRoom(r.id)) continue;
        int idx = addCrew(c, r.id);
        if (idx >= 0) return idx;
    }
    return addCrew(c, layout_.roomCount ? layout_.rooms[0].id : -1);
}

bool Ship::killCrew(const std::string& race) {
    int alive[64], n = 0;
    for (int i = 0; i < int(crew_.size()) && n < 64; ++i) {
        const Crew& c = crew_[size_t(i)];
        if (c.alive && !hostile(c) && !c.traits.drone && (race.empty() || c.race == race)) alive[n++] = i;
    }
    if (!n) return false;
    Crew& c = crew_[size_t(alive[rng_.below(uint32_t(n))])];
    c.hp = 0;
    c.alive = false;
    c.moving = c.working = c.manning = c.fighting = c.punching = false;
    c.destX = c.destY = -9999;
    return true;
}

bool Ship::turnTraitor() {
    int own[64], n = 0;
    for (int i = 0; i < int(crew_.size()) && n < 64; ++i) {
        const Crew& c = crew_[size_t(i)];
        if (c.alive && !hostile(c) && !c.traits.drone && !c.mind) own[n++] = i;
    }
    if (n < 2) return false;  // never the last crew member (that would end the run on the spot)
    Crew& c = crew_[size_t(own[rng_.below(uint32_t(n))])];
    c.owner = 1 - side_;
    c.working = c.manning = false;
    c.stationRoom = c.stationX = c.stationY = -1;
    return true;
}

bool Ship::hasAugment(const char* n) const {
    for (const std::string& a : augments_)
        if (a == n) return true;
    return false;
}

bool Ship::augRoll(const char* n, float fallback) {
    const float p = augValue(n, fallback);
    return p > 0 && rng_.below(1000) < uint32_t(p * 1000.0f);
}

bool Ship::superShieldResistsIon() {
    int copies = 0;
    for (const std::string& a : augments_) copies += a == "ION_ARMOR";
    const float p = float(copies) * augValue("ION_ARMOR", 0.5f);
    return p > 0 && rng_.below(1000) < uint32_t(p * 1000.0f);
}

float Ship::augValue(const char* n, float fallback) const {
    if (!hasAugment(n)) return 0;
    const data::ItemInfo* a = bps_ ? bps_->augment(n) : nullptr;
    return a && a->hasValue ? a->value : fallback;
}

int Ship::systemMax(data::SystemId id) const {
    if (bp_)
        if (const data::ShipSystemDef* d = bp_->system(id))
            if (d->maxPower > 0) return d->maxPower;
    switch (id) {  // UNVERIFIED defaults
        case data::SYS_PILOT: case data::SYS_SENSORS: case data::SYS_DOORS: case data::SYS_TELEPORTER:
        case data::SYS_CLOAKING: case data::SYS_MEDBAY: case data::SYS_CLONEBAY: case data::SYS_OXYGEN:
        case data::SYS_HACKING: case data::SYS_MIND: return 3;
        case data::SYS_BATTERY: return 2;
        default: return 8;
    }
}

bool Ship::upgradeSystem(data::SystemId id) {
    SystemState* s = systemMut(id);
    if (!s || s->capacity >= systemMax(id)) return false;
    ++s->capacity;
    if (s->subsystem) s->power = s->want = s->usable();
    return true;
}

bool Ship::removeSystem(data::SystemId id) {
    for (size_t i = 0; i < systems_.size(); ++i)
        if (systems_[i].id == id) {
            systems_.erase(systems_.begin() + long(i));
            if (reactorFree() < 0) enforcePower();
            return true;
        }
    return false;
}

void Ship::queueClone(const Crew& dead) {
    if (dead.traits.drone || !system(data::SYS_CLONEBAY)) return;
    Crew c = dead;
    if (c.mind) {  // died while mind controlled: back to its own side
        c.owner = c.mindOwner;
        c.mind = false;
        c.traits.maxHp -= c.mindHp;
        c.traits.fightMul = c.mindFight > 0 ? c.traits.fightMul / c.mindFight : c.traits.fightMul;
    }
    clones_.push_back(c);
}

float Ship::cloneFrac() const {
    const SystemState* s = system(data::SYS_CLONEBAY);
    if (clones_.empty() || !s) return 0;
    const int lvl = s->usable() < 1 ? 1 : s->usable() > 3 ? 3 : s->usable();
    return fminf(1.0f, cloneT_ / kCloneTime[lvl]);
}

void Ship::reviveClone() {
    const SystemState* s = system(data::SYS_CLONEBAY);
    if (clones_.empty() || !s) return;
    Crew c = clones_.front();
    clones_.erase(clones_.begin());
    c.alive = true;
    c.hp = c.traits.maxHp;
    c.moving = c.working = c.manning = c.fighting = c.punching = false;
    c.stun = 0;
    c.pathLen = c.pathPos = 0;
    c.cloneSeen = false;
    c.owner = side_;
    // Cloning costs 20 % of every skill's XP (only 1 point of Combat), wiki "Crew skills".
    for (int k = 0; k < SK_COUNT; ++k)
        c.skillXp[k] = k == SK_COMBAT ? (c.skillXp[k] > 0 ? c.skillXp[k] - 1 : 0) : c.skillXp[k] * 8 / 10;
    // A fresh uid: the dead body may still be listed (until the fight ends) under the old one.
    c.uid = nextUid_++;
    addCrew(c, s->room);
}

void Ship::tickClones(float dt) {
    const SystemState* s = system(data::SYS_CLONEBAY);
    if (!s) {
        clones_.clear();
        cloneT_ = cloneLoss_ = 0;
        return;
    }
    if (clones_.empty()) {
        cloneT_ = cloneLoss_ = 0;
        return;
    }
    if (s->power > 0 && s->usable() > 0 && s->hacked <= 0) {
        cloneLoss_ = 0;
        const int lvl = s->usable() > 3 ? 3 : s->usable();
        cloneT_ += dt;
        if (cloneT_ >= kCloneTime[lvl]) {
            cloneT_ = 0;
            reviveClone();
        }
    } else if (!hasAugment("BACKUP_DNA")) {  // off / hacked: the newest clone is erased every kCloneLoss s
        cloneLoss_ += dt;
        if (cloneLoss_ >= kCloneLoss) {
            cloneLoss_ = 0;
            clones_.pop_back();
            if (clones_.empty()) cloneT_ = 0;
        }
    }
}

void Ship::onJump() {
    for (Crew& c : crew_) c.lockdownCd = 0;  // wiki: recharged by a jump (not for crew in the clone bay)
    // Zoltan Shield: fully recharged by a jump; overcharger points without the augment are lost.
    superShield_ = superShieldMax_ = hasAugment("ENERGY_SHIELD") ? kSuperShield : 0;
    // Drones are retracted and switched off by a jump: nothing relaunches (or spends a part) until
    // the player powers a drone on again. Drone Recovery Arm: the parts of retrieved drones come back.
    const bool recover = hasAugment("DRONE_RECOVERY");
    for (size_t i = 0; i < drones_.size(); ++i) {
        DroneState& d = drones_[i];
        if (d.deployed && recover) ++droneParts_;
        d.deployed = false;
        d.launched = false;
        d.timer = 0;
        if (d.powered) setDronePowered(int(i), false);
    }
    const SystemState* s = system(data::SYS_CLONEBAY);
    if (!s) return;
    // A working bay finishes its queue; an offline one keeps it (loss progress carries over, wiki).
    if (s->power > 0 && s->usable() > 0 && s->hacked <= 0) {
        while (!clones_.empty()) reviveClone();
        cloneT_ = cloneLoss_ = 0;
    }
    const int left = s->capacity - s->damage - s->ion;  // no power needed; fully ionized: no heal
    const int lvl = left > 3 ? 3 : left;
    if (lvl <= 0) return;
    for (Crew& c : crew_)
        if (c.alive && !hostile(c) && !c.traits.drone) c.hp = fminf(c.traits.maxHp, c.hp + kCloneJumpHeal[lvl]);
}

bool Ship::installSystem(const data::ShipSystemDef& d, int level) {
    if (system(d.id) || !layout_.room(d.room)) return false;
    SystemState s;
    s.id = d.id;
    s.room = d.room;
    s.capacity = level > 0 ? level : 1;
    s.subsystem = isSubsystem(d.id);
    if (hasStation(d.id)) {
        const data::Room* r = layout_.room(d.room);
        int n = r->w * r->h;
        s.stationSlot = d.slot >= 0 && d.slot < n ? d.slot : 0;
        s.stationDir = facingFromChar(d.slotDir ? d.slotDir : 'd');
    }
    if (s.subsystem) s.power = s.want = s.capacity;
    systems_.push_back(s);
    return true;
}

void Ship::setPowerLimit(data::SystemId id, int cap) {
    if (SystemState* s = systemMut(id)) {
        s->limit = cap;
        if (s->power > s->usable()) s->power = s->usable();
    }
}

void Ship::clearPowerLimits() {
    for (SystemState& s : systems_) s.limit = -1;
}

int Ship::powerLimit(data::SystemId id) const {
    const SystemState* s = system(id);
    return s ? s->limit : -1;
}

void Ship::repairAll() {
    hull_ = hullMax_;
    for (SystemState& s : systems_) {
        s.damage = 0;
        s.ion = 0;
        s.damageAcc = s.repairProgress = 0;
        s.hacked = 0;
    }
    for (TileState& t : tiles_) t = TileState{};
    resetOxygen();
}

void Ship::clearHacks() {
    for (SystemState& s : systems_) {
        s.hacked = 0;
        s.hackAttached = false;
    }
    // Door locks follow the door system's hack state; drop them now, not on the next tick.
    for (DoorState& d : doors_) d.locked = false;
}

void Ship::resetOxygen() {
    const float v = system(data::SYS_OXYGEN) ? 100.0f : 0.0f;
    for (RoomState& r : rooms_) r.oxygen = v;
}

void Ship::resetForCombat() {
    shieldDrain_ = 0;
    chargePaused_ = false;
    for (WeaponState& w : weapons_) {
        w.charge = 0;
        w.shotsLeft = 0;
        w.boost = 0;
        w.chargedLevels = 0;
        w.targetRoom = w.targetRoom2 = -1;
        w.beam.set = false;
    }
    for (WeaponState& a : artillery_) {
        a.charge = 0;
        a.shotsLeft = 0;
        a.targetRoom = a.targetRoom2 = -1;
    }
    for (DroneState& d : drones_) {
        d.launched = false;
        d.crewUid = 0;
        d.timer = 0;
        if (d.bp->kind == data::DroneType::Boarder) d.deployed = false;
    }
    for (SystemState& s : systems_) {
        s.hacked = 0;
        s.hackAttached = false;
        s.active = 0;
        s.charge = 0;
    }
    // Dead bodies go; living intruders stay aboard until killed (they survive jumps and new fights).
    for (int i = int(crew_.size()) - 1; i >= 0; --i)
        if (!crew_[size_t(i)].alive) crew_.erase(crew_.begin() + i);
    // Augment gained since the last jump: full from this fight on (jumps recharge it, onJump).
    if (hasAugment("ENERGY_SHIELD") && superShieldMax_ < kSuperShield) superShield_ = superShieldMax_ = kSuperShield;
    if (hasAugment("WEAPON_PREIGNITE"))  // Weapon Pre-Igniter: powered weapons start the fight charged
        for (WeaponState& w : weapons_) {
            if (!w.powered) continue;
            if (w.bp->chargeLevels > 1) w.chargedLevels = 1;  // wiki: charge weapons get one shot
            else w.charge = w.cooldown();
        }
}

void Ship::nameCrew(Crew& c) {
    if (side_ != 0 || c.traits.drone) return;
    bool fem = nameRng_.below(2) != 0;
    c.female = fem && c.race == "human";
    if (const data::NameDb* n = data::NameDb::global()) c.name = n->pick(nameRng_, fem);
}

// ---------------------------------------------------------------------------
// Save / load

void Ship::saveState(core::SaveWriter& w) const {
    w.key("ship").i(hull_).i(missiles_).i(droneParts_).i(reactorMax_).i(autofire_ ? 1 : 0).i(superShield_).i(superShieldMax_)
        .i(nextUid_);
    for (const std::string& a : augments_) w.key("aug").s(a);
    for (const SystemState& s : systems_)
        w.key("sys").s(data::systemName(s.id)).i(s.capacity).i(s.damage).i(s.want).i(s.limit);
    for (const WeaponState& ws : weapons_) w.key("wpn").s(ws.bp->name).i(ws.powered ? 1 : 0);
    for (const DroneState& d : drones_) w.key("drn").s(d.bp->name).i(d.powered ? 1 : 0).i(d.deployed ? 1 : 0);
    for (const Crew& c : crew_) {
        if (!c.alive || c.traits.drone) continue;  // boarding drones are re-launched, bodies dropped
        w.key("crew").s(c.race).i(c.trueOwner()).f(c.hp).i(c.destX).i(c.destY).i(c.stationRoom).i(c.uid).s(c.name)
            .i(c.female ? 1 : 0).i(c.stationX).i(c.stationY)
            .i(c.skillXp[0]).i(c.skillXp[1]).i(c.skillXp[2]).i(c.skillXp[3]).i(c.skillXp[4]).i(c.skillXp[5])
            .i(c.repairs).i(c.kills).i(c.evasions).i(c.jumps).i(c.masteries);
    }
    for (int y = 0; y < gh_; ++y)
        for (int x = 0; x < gw_; ++x) {
            const TileState& t = tiles_[size_t(y * gw_ + x)];
            if (t.fire > 0 || t.breach > 0) w.key("tile").i(x + gx0_).i(y + gy0_).f(t.fire).f(t.breach).f(t.fireStarve);
        }
    for (size_t i = 0; i < rooms_.size(); ++i)
        if (rooms_[i].oxygen < 100) w.key("o2").i(layout_.rooms[i].id).f(rooms_[i].oxygen);
    // Clone bay queue (saves are taken at jumps, where onJump() then finishes it).
    for (const Crew& c : clones_)
        w.key("clone").s(c.race).s(c.name).i(c.female ? 1 : 0).i(c.stationX).i(c.stationY)
            .i(c.repairs).i(c.kills).i(c.evasions).i(c.jumps).i(c.masteries);
    w.key("ship_end");
}

bool Ship::loadState(core::SaveReader& r, const data::Blueprints& bps) {
    bps_ = &bps;
    weapons_.clear();
    drones_.clear();
    crew_.clear();
    clones_.clear();
    cloneT_ = cloneLoss_ = 0;
    augments_.clear();
    for (TileState& t : tiles_) t = TileState{};
    resetOxygen();
    struct Pw { bool powered, deployed; };
    std::vector<Pw> wpw, dpw;
    std::vector<int> sysSeen;
    bool sawShip = false;
    while (r.next()) {
        if (r.is("ship_end")) break;
        if (r.is("ship")) {
            sawShip = true;
            hull_ = int(r.i(0));
            if (hull_ > hullMax_) hull_ = hullMax_;
            missiles_ = int(r.i(1));
            droneParts_ = int(r.i(2));
            reactorMax_ = int(r.i(3));
            autofire_ = r.i(4) != 0;
            superShield_ = int(r.i(5));
            superShieldMax_ = int(r.i(6));
            if (r.count() > 7) nextUid_ = int(r.i(7));
        } else if (r.is("aug")) {
            augments_.push_back(r.s(0));
        } else if (r.is("sys")) {
            data::SystemId id = data::systemFromName(r.s(0).c_str());
            if (id == data::SYS_NONE) continue;
            // n-th record of a kind = n-th system of that kind (several artillery systems)
            int nth = 0;
            for (int k : sysSeen) nth += k == int(id);
            sysSeen.push_back(int(id));
            SystemState* s = nullptr;
            for (SystemState& x : systems_)
                if (x.id == id && nth-- == 0) { s = &x; break; }
            if (!s && systemMut(id)) continue;  // more records than systems: ignore
            if (!s && bp_)  // installed during the run (event / store)
                if (const data::ShipSystemDef* d = bp_->system(id)) {
                    if (id == data::SYS_CLONEBAY) removeSystem(data::SYS_MEDBAY);  // replaced in a store
                    if (id == data::SYS_MEDBAY) removeSystem(data::SYS_CLONEBAY);
                    if (installSystem(*d, 1)) s = systemMut(id);
                }
            if (!s) continue;
            s->capacity = int(r.i(1));
            s->damage = int(r.i(2));
            if (s->damage > s->capacity) s->damage = s->capacity;
            s->want = int(r.i(3));
            s->limit = int(r.i(4));
            s->ion = 0;
            s->power = 0;
        } else if (r.is("wpn")) {
            if (const data::WeaponBlueprint* wb = bps.weapon(r.s(0).c_str())) {
                WeaponState ws;
                ws.bp = wb;
                weapons_.push_back(ws);
                wpw.push_back({r.i(1) != 0, false});
            }
        } else if (r.is("drn")) {
            if (const data::DroneBlueprint* db = bps.drone(r.s(0).c_str())) {
                DroneState ds;
                ds.bp = db;
                drones_.push_back(ds);
                dpw.push_back({r.i(1) != 0, r.i(2) != 0});
            }
        } else if (r.is("clone")) {
            Crew c;
            c.race = r.s(0);
            c.traits = raceTraits(c.race);
            c.owner = side_;
            c.name = r.s(1);
            c.female = r.i(2) != 0;
            c.stationX = int(r.i(3));
            c.stationY = int(r.i(4));
            if (r.count() > 9) {  // crew record counters
                c.repairs = int(r.i(5));
                c.kills = int(r.i(6));
                c.evasions = int(r.i(7));
                c.jumps = int(r.i(8));
                c.masteries = int(r.i(9));
            }
            c.alive = false;
            c.hp = 0;
            c.cloneSeen = true;
            clones_.push_back(c);
        } else if (r.is("crew")) {
            Crew c;
            c.race = r.s(0);
            c.traits = raceTraits(c.race);
            c.owner = int(r.i(1));
            c.hp = r.f(2);
            if (c.hp > c.traits.maxHp) c.hp = c.traits.maxHp;
            int tx = int(r.i(3)), ty = int(r.i(4));
            c.uid = int(r.i(6));
            c.name = r.s(7);
            c.female = r.i(8) != 0;
            if (r.count() > 10 && roomAt(int(r.i(9)), int(r.i(10))) >= 0) {
                c.stationX = int(r.i(9));
                c.stationY = int(r.i(10));
            }
            if (r.count() > 16)  // skill XP (saves before crew skills have none)
                for (int k = 0; k < SK_COUNT; ++k) c.skillXp[k] = int(r.i(11 + k));
            if (r.count() > 21) {  // crew record counters (older saves: 0)
                c.repairs = int(r.i(17));
                c.kills = int(r.i(18));
                c.evasions = int(r.i(19));
                c.jumps = int(r.i(20));
                c.masteries = int(r.i(21));
            }
            int room = roomAt(tx, ty);
            if (room >= 0 && !tileReserved(tx, ty, -1, c.owner)) {
                c.tileX = c.destX = tx;
                c.tileY = c.destY = ty;
                c.x = (tx + 0.5f) * T;
                c.y = (ty + 0.5f) * T;
                c.room = room;
                c.stationRoom = int(r.i(5));
                if (c.stationX < 0) {
                    c.stationX = tx;
                    c.stationY = ty;
                }
                crew_.push_back(c);
                updateManning(crew_.back());
            } else {
                int st = int(r.i(5));
                int idx = addCrew(c, st >= 0 ? st : room);
                if (idx >= 0) crew_[size_t(idx)].stationRoom = st;
            }
        } else if (r.is("tile")) {
            if (TileState* t = tileMut(int(r.i(0)), int(r.i(1)))) {
                t->fire = r.f(2);
                t->breach = r.f(3);
                t->fireStarve = r.f(4);  // older saves: 0 = timer not started
            }
        } else if (r.is("o2")) {
            int ri = roomIndex(int(r.i(0)));
            if (ri >= 0) rooms_[size_t(ri)].oxygen = r.f(1);
        }
    }
    if (!sawShip) return false;
    superShield_ = superShield_ > superShieldMax_ ? superShieldMax_ : superShield_;
    // Power: subsystems full, main systems up to what was asked for (reactor permitting),
    // then weapons / drones in slot order.
    for (SystemState& s : systems_) {
        if (s.subsystem) {
            s.power = s.want = s.usable();
            continue;
        }
        if (s.id == data::SYS_WEAPONS || s.id == data::SYS_DRONES) {
            s.power = 0;
            continue;
        }
        int want = s.want < s.usable() ? s.want : s.usable();
        int p = evenFloor(s, want < reactorFree() ? want : reactorFree());
        s.power = p > 0 ? p : 0;
    }
    for (size_t i = 0; i < weapons_.size(); ++i)
        if (wpw[i].powered) setWeaponPowered(int(i), true);
    for (size_t i = 0; i < drones_.size(); ++i) {
        drones_[i].deployed = dpw[i].deployed && drones_[i].bp->kind != data::DroneType::Boarder;
        if (dpw[i].powered) setDronePowered(int(i), true);
    }
    for (const Crew& c : crew_)
        if (c.uid >= nextUid_ && c.owner == side_) nextUid_ = c.uid + 1;
    return true;
}

bool Ship::doorsControllable() const {
    const SystemState* s = system(data::SYS_DOORS);
    return !s || (s->usable() > 0 && s->hacked <= 0);
}

int Ship::doorLevel() const {
    const SystemState* s = system(data::SYS_DOORS);
    if (!s || s->usable() <= 0) return 0;
    return s->usable() + (s->manned ? 1 : 0);
}

bool Ship::toggleDoor(int door) {
    if (door < 0 || door >= int(doors_.size()) || !doorsControllable()) return false;
    doors_[size_t(door)].forcedOpen = !doors_[size_t(door)].forcedOpen;
    return true;
}

bool Ship::setAllDoors(bool open) {
    if (!doorsControllable()) return false;
    for (DoorState& d : doors_) d.forcedOpen = open;
    return true;
}

}  // namespace game
