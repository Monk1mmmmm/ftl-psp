// Ship simulation state: crew movement/pathing, doors, power (M4) and the per-ship half of
// combat (M5): weapons/drones power and charge, shields, evasion, ion, hacking effects,
// cloak, battery, intruders and crew fights.
// Positions in ship-grid pixels (35 px tiles, origin = layout grid origin).
// Rules and their sources: docs/mechanics/*.md (UNVERIFIED values marked there).
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "data/blueprints.h"
#include "core/rng.h"
#include "core/serial.h"
#include "data/ship_layout.h"

namespace game {

constexpr int kMaxPath = 64;
// Crystal lockdown power (FTL wiki "Crystal": coating lasts 12 s, 50 s to recharge, recharged by a jump).
constexpr float kCrystalLockTime = 12.0f;
constexpr float kCrystalRecharge = 50.0f;
// A destroyed ship: s from hull 0 until its drifting wreck has faded out completely (ShipView::drawGibs).
constexpr float kWreckTime = 4.0f;
// Crew and intruders sharing a tile are drawn this many grid px apart (own side left, hostile right).
constexpr float kShareOffset = 8.0f;

enum class Facing : uint8_t { Down, Up, Left, Right };

// Per-race traits. UNVERIFIED values (docs/mechanics/crew.md).
struct RaceTraits {
    float maxHp = 100;
    float repairMul = 1;   // repair / breach-fixing speed
    float fireMul = 1.2f;  // fire fighting multiplier on top of repairMul (wiki "Fires": rock 2.0, crystal 1.0)
    float moveMul = 1;
    float fightMul = 1;    // melee damage
    float suffocateMul = 1;  // crystal: reduced suffocation damage
    bool powers = false;     // zoltan: +1 free power to the system in its room
    bool fireImmune = false;
    bool needsO2 = true;
    bool drainsO2 = false;  // lanius
    bool drone = false;     // boarding / internal drone: no O2, no healing
    bool ionizer = false;   // ion intruder drone: ionizes systems, never fights crew
};
RaceTraits raceTraits(const std::string& race);

// Crew skills (wiki "Crew skills"): XP is earned by doing the job; level 1 at one step, level 2
// (mastery) at two steps. docs/mechanics/crew.md "Skills".
enum Skill : int { SK_PILOT, SK_ENGINES, SK_SHIELDS, SK_WEAPONS, SK_REPAIR, SK_COMBAT, SK_COUNT };
int skillStep(const std::string& race, int skill);  // XP per skill level (humans need 10 % less)
const char* skillName(int skill);                   // "Piloting", ...

struct Crew {
    std::string race;
    std::string name;     // player crew: from data/names.xml ("" if none loaded)
    bool female = false;  // humans: female sprite set
    RaceTraits traits;
    int uid = 0;            // unique per battle; survives moving between ships
    int owner = 0;          // 0 = player side, 1 = enemy side (hostile if != ship side)
    float hp = 100;
    bool alive = true;
    bool working = false;  // fighting fire / fixing breach / repairing (plays type anim)
    bool fighting = false; // melee with a hostile in the same room (plays <race>_shoot_<dir>)
    int fightUid = 0;      // uid of the crewman being fought (render: crewLaser bolt), 0 none
    bool punching = false; // breaking a door / sabotaging a system (plays <race>_punch_up/down)
    // Sent to its saved station by "return to stations": stays on that tile even if the room's console
    // is free (no auto-manning) until it gets another order, a job or a fight.
    bool holdTile = false;
    int workX = -1, workY = -1;  // tile the crewman stands on for the current job
    int workKind = 0;            // 1 fire (extinguisher anim), 2 breach, 3 system repair (repair anim)
    float x = 0, y = 0;  // grid px, tile center when standing
    int room = -1;
    int tileX = 0, tileY = 0;  // current/last tile
    int destX = 0, destY = 0;  // reserved destination tile
    int stationRoom = -1;      // AI: room to return to (also the last ordered room)
    int stationX = -1, stationY = -1;  // player's saved station tile ("return to stations"), -1 none
    int16_t pathX[kMaxPath], pathY[kMaxPath];
    int pathLen = 0, pathPos = 0;
    Facing facing = Facing::Down;
    bool moving = false;
    bool manning = false;  // standing at a station of a powered-or-not system
    float stun = 0;        // seconds stunned (no move/work/fight)
    float lockdownCd = 0;  // Crystal lockdown power: seconds until ready again
    float ionAcc = 0;      // ion intruder drone: time toward its next ion bar
    bool cloneSeen = false;  // death already handed to the owner's clone bay (or lost)
    float animTime = 0;
    int droneSlot = -1;    // boarding drone: owner's drone slot
    // Mind control (AE): while `mind`, `owner` is the controlling side and the crewman acts for it
    // (AI only, no orders); released by Battle when the controller's system time runs out.
    bool mind = false;
    int mindOwner = 0;                 // real side while controlled
    float mindHp = 0, mindFight = 1;  // level 2-3 boosts, undone on release
    int trueOwner() const { return mind ? mindOwner : owner; }
    int skillXp[SK_COUNT] = {0, 0, 0, 0, 0, 0};
    int skillLevel(int skill) const;  // 0..2
    void addXp(int skill, int n = 1) {  // enemy crew never train
        if (trueOwner() != 0 || traits.drone) return;
        const int before = skillLevel(skill);
        skillXp[skill] += n;
        if (before < 2 && skillLevel(skill) == 2) ++masteries;
    }
    // Score-screen crew records (docs/mechanics/score.md), player crew only; saved with the crew.
    int repairs = 0;    // system damage bars this crewman finished repairing
    int kills = 0;      // hostile crew killed by this crewman's blow in melee
    int evasions = 0;   // enemy shots dodged while this crewman sat at the piloting console
    int jumps = 0;      // FTL jumps survived aboard (beacon jumps and sector jumps)
    int masteries = 0;  // skills that reached level 2 (mastery) through training
    // Multiplier of repair speed / melee damage by skill (wiki: +10 % per level).
    float repairSkillMul() const { return 1.0f + 0.1f * float(skillLevel(SK_REPAIR)); }
    float combatSkillMul() const { return 1.0f + 0.1f * float(skillLevel(SK_COMBAT)); }
};

struct SystemState {
    data::SystemId id = data::SYS_NONE;
    int room = -1;
    int capacity = 0;  // installed bars (upgrade level)
    int power = 0;     // allocated bars
    int want = 0;      // power the player/AI asked for (restored after damage/ion if possible)
    int damage = 0;    // damaged bars
    int ion = 0;       // ionized bars (locked, unpowerable)
    float ionTimer = 0;
    int limit = -1;    // event status cap on power (-1 none)
    bool subsystem = false;  // pilot/sensors/doors/battery: powered by own capacity, not reactor
    float damageAcc = 0;     // fractional damage from fire/sabotage, converts to whole bars
    float repairProgress = 0;  // 0..1 toward fixing one damaged bar
    bool repairActive = false; // crew / repair drone worked on it since the last job tick
    bool sabotaged = false;    // boarders sabotaged it this tick (damageAcc = progress to the next bar)
    bool manned = false;       // a crew member is at the station
    int stationSlot = -1;    // tile index in room for manning, -1 none
    Facing stationDir = Facing::Down;
    float hacked = 0;        // >0: hack pulse active on this system (seconds left)
    bool hackAttached = false;  // enemy hacking drone sits on this room
    // Activated systems (cloak, teleporter, hacking, battery): readiness 0..1 and active time.
    float charge = 0;
    float active = 0;
    int zoltan = 0;  // free bars from Zoltan crew in the room (part of `power`, not reactor)
    // Ion bars that cut power: Zoltan bars in the room hold against ion (user report).
    int ionLost() const { return ion > zoltan ? ion - zoltan : 0; }
    // Bars that can take power, ion aside (damage, event limit): the cap for Zoltan bars.
    int working() const {
        int u = capacity - damage;
        if (limit >= 0 && u > limit) u = limit;
        return u > 0 ? u : 0;
    }
    int usable() const {
        int u = capacity - damage - ionLost();
        if (limit >= 0 && u > limit) u = limit;
        return u > 0 ? u : 0;
    }
};

struct DoorState {
    bool forcedOpen = false;  // player toggled open
    float passTimer = 0;      // >0 while crew walk through (auto-open)
    bool locked = false;      // door system hacked: shut for the ship's own crew too
    float broken = 0;         // s left stuck open after being broken down
    float hp = 0;             // damage taken from crew breaking it (resets when it closes again)
    bool open() const { return broken > 0 || (!locked && (forcedOpen || passTimer > 0)); }
};

struct TileState {
    float fire = 0;        // fire health 0..100 (0 = none); only fire fighting lowers it, never regrows
    float breach = 0;      // breach integrity left to repair 0..100 (0 = none)
    float fireStarve = 0;  // burning tile: O2-starvation timer (0 not started, <0 run out; docs/mechanics/fire.md)
    float fireSpread = 0;  // unburnt tile next to fire: spread counter (0 none)
};

struct RoomState {
    float oxygen = 100;  // percent
    float lockdown = 0;  // s left sealed by crystal (lockdown bomb / Crystal power)
};

// A beam aimed along an exact segment on the target ship (target grid px). set = false: the beam
// uses targetRoom / targetRoom2 (AI, tests).
struct BeamLine {
    bool set = false;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

struct WeaponState {
    const data::WeaponBlueprint* bp = nullptr;
    BeamLine beam, volleyBeam;  // beams: aimed segment (targetRoom = room of its start)
    bool powered = false;
    float charge = 0;       // seconds charged toward cooldown()
    int targetRoom = -1;    // room id on the opposing ship
    int targetRoom2 = -1;   // beams: room the beam sweeps toward
    int shotsLeft = 0;      // volley in progress
    float shotTimer = 0;
    int boost = 0;          // chain weapons: volleys fired in a row
    int chargedLevels = 0;  // AE charge weapons: stored volleys
    int volleyRoom = -1, volleyRoom2 = -1;  // target of the volley in progress
    int volleyBoost = 0;    // chain damage weapons: boost of the volley in progress
    bool early = false;     // charge weapons: targeted with >= 1 stored volley -> fire what is stored
    bool targetOwn = false, volleyOwn = false;  // support bombs: target room is on the firing ship
    bool autoOff = false;   // depowered by damage / ion (not by the player): re-powered when it can
    int sys = -1;           // artillery gun: index of its system in Ship::systems(), -1 = normal weapon
    uint32_t shotsFired = 0;  // render only (not saved): shots launched, so the art plays its fire frames per shot
    float cooldown() const {
        if (!bp) return 1;
        float c = bp->cooldown - bp->boostAmount * float(boost);
        return c > 0.5f ? c : 0.5f;
    }
    bool charged() const {
        if (!bp) return false;
        if (bp->chargeLevels > 1) return chargedLevels >= bp->chargeLevels;
        return charge >= cooldown();
    }
    // 0..1 for the HUD
    float chargeFrac() const;
};

struct DroneState {
    const data::DroneBlueprint* bp = nullptr;
    bool powered = false;
    bool deployed = false;  // alive in space / inside (costs a drone part to deploy)
    float timer = 0;        // shot / repair / recharge timer
    float angle = 0;        // orbit angle (space drones), render only
    int room = -1;          // internal drones: current room
    int at = -1;            // internal drones: room it has reached (-1 = drone bay)
    float travel = 0;       // internal drones: s left walking to `room`
    int uses = 0;           // hull repair drone: hull repaired so far
    float flash = 0;        // render: recent shot
    bool launched = false;  // boarder: launched toward the enemy this deployment
    int crewUid = 0;        // boarder: uid of the landed drone "crew"
};

class Ship {
public:
    bool init(const data::ShipBlueprint& bp, const data::ShipLayout& layout,
              const data::Blueprints* bps = nullptr);  // bps needed for weapons/drones/augments
    void seedNames(uint64_t seed) { nameRng_ = core::Rng(seed, 77); }  // before init(): per-run crew names
    void tick(float dt);

    // Commands
    // Sends crew to room; returns false if room full. Picks the station slot first if free.
    bool moveCrew(int crew, int roomId);
    bool powerUp(data::SystemId id);
    bool powerDown(data::SystemId id);
    // Need a working, unhacked door system (if the ship has one). False = not allowed.
    bool toggleDoor(int door);
    bool setAllDoors(bool open);
    bool doorsControllable() const;
    int doorLevel() const;  // blast door level: door system level (+1 manned), 0 = none
    // Saved stations: every crew member starts with its starting tile; saveStations() stores where
    // each one stands (or is walking to); returnToStations() sends everyone back to those tiles.
    void returnToStations();
    void saveStations();
    bool moveCrewToTile(int crew, int tx, int ty);  // false if the tile is taken / unreachable
    // Weapons (power is drawn from the weapons system, which draws from the reactor).
    bool setWeaponPowered(int i, bool on);
    // own: room on this ship (heal / repair bombs, WeaponBlueprint::support()).
    void setWeaponTarget(int i, int roomId, int room2 = -1, bool own = false) {
        if (i >= 0 && i < int(weapons_.size())) {
            WeaponState& w = weapons_[i];
            w.targetRoom = roomId;
            w.targetRoom2 = room2;
            w.targetOwn = own;
            w.beam.set = false;
            // Charge weapons fire the stored volleys if aimed while partly charged, else wait for
            // a full charge (UNVERIFIED, docs/mechanics/combat.md).
            w.early = roomId >= 0 && w.bp && w.bp->chargeLevels > 1 && w.chargedLevels > 0;
        }
    }
    // Beam weapon: sweep the segment (x0,y0)-(x1,y1) in enemy grid px. The start must be inside a room.
    void setBeamTarget(int i, float x0, float y0, float x1, float y1, int startRoom) {
        setWeaponTarget(i, startRoom);
        if (i >= 0 && i < int(weapons_.size())) weapons_[i].beam = BeamLine{true, x0, y0, x1, y1};
    }
    // End point of a beam of `length` px from (x0,y0) toward (tx,ty) (direction kept if the two coincide).
    static void beamEnd(float x0, float y0, float tx, float ty, float length, float& x1, float& y1);
    // Room ids the segment crosses, in order along it (at most `max`); returns the count.
    int beamRooms(float x0, float y0, float x1, float y1, int* out, int max) const;
    void setAutofire(bool on) { autofire_ = on; }
    bool autofire() const { return autofire_; }
    std::vector<WeaponState>& weaponsMut() { return weapons_; }
    const std::vector<WeaponState>& weapons() const { return weapons_; }
    // Artillery (Federation cruiser, Rebel flagship): one gun per <artillery> system, not in a weapon
    // slot. "Powered" while its system has power; charges faster with more power; fires on its own
    // at a random room (docs/mechanics/combat.md "Artillery").
    std::vector<WeaponState>& artilleryMut() { return artillery_; }
    const std::vector<WeaponState>& artillery() const { return artillery_; }
    void capArtillery(int max);  // lower every artillery system's level to `max` (flagship stages 1-2)
    // Drones (power from the drones system). Deploying needs a drone part unless already deployed.
    bool setDronePowered(int i, bool on);
    std::vector<DroneState>& dronesMut() { return drones_; }
    const std::vector<DroneState>& drones() const { return drones_; }
    int droneParts() const { return droneParts_; }
    bool useDronePart() {
        if (droneParts_ <= 0) return false;
        --droneParts_;
        return true;
    }
    // Activated systems. Return false if not installed / not ready.
    bool activateCloak();
    bool activateBattery();
    bool cloaked() const;
    bool systemReady(data::SystemId id) const;  // charge full and powered
    void consumeCharge(data::SystemId id);
    // Combat stats
    int hull() const { return hull_; }
    int hullMax() const { return hullMax_; }
    void repairHull(int n) { hull_ = hull_ + n > hullMax_ ? hullMax_ : hull_ + n; }
    void damageHull(int n) { hull_ = hull_ - n < 0 ? 0 : hull_ - n > hullMax_ ? hullMax_ : hull_ - n; }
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
        shieldCharge_ = 0;
        return true;
    }
    // Zoltan super shield (wiki "Zoltan Shield"): the augment's 5 points; the flagship's stage 3 has 12.
    static constexpr int kSuperShield = 5;
    // Reverse Ion Field against an ion hit on the super shield: <value> (0.5) per copy.
    bool superShieldResistsIon();
    int superShield() const { return superShield_; }
    int superShieldMax() const { return superShieldMax_; }
    void setSuperShield(int v, int max) {
        superShieldMax_ = max;
        superShield_ = v < 0 ? 0 : v > max ? max : v;
    }
    int evasion() const;  // percent
    bool destroyed() const { return hull_ <= 0; }
    // Applies a projectile hit to a room (hull, system, crew, ion, stun, fire/breach rolls).
    // hullDamage: false for beams after the first point of a room etc. Returns hull damage done.
    // boost: chain damage weapons, added to ion (ion weapons) or damage.
    // rollFire: false for beams, which roll fireChance per tile instead (igniteAt).
    int takeHit(int roomId, const data::WeaponBlueprint& w, int damageOverride = -1, int boost = 0,
                bool rollFire = true);
    void damageCrewInRoom(int roomId, float hp, bool hostileOnly = false);
    void ionize(int roomId, int bars);
    void stunRoom(int roomId, float seconds);
    int randomSystemRoom();  // for AI targeting
    int randomRoom();
    core::Rng& rng() { return rng_; }

    // Hazards (combat / events / dev menu).
    void startFire(int roomId, bool unburnt = false);  // ignites a random (unburnt) tile of the room
    // Tile under grid point (gx, gy) as a key (-1 outside rooms) / ignite it. Beams: fire per tile.
    int tileKeyAt(float gx, float gy) const;
    void igniteAt(float gx, float gy);
    int roomFires(int roomId) const;  // burning tiles in the room
    int fireCount() const;            // burning tiles on the whole ship
    int breachCount() const;          // hull breaches on the whole ship
    void breachRoom(int roomId);   // breaches a random tile of the room
    void damageSystemInRoom(int roomId, int bars = 1);  // negative = repair

    // Run inventory (events / store / rewards).
    bool addWeapon(const data::WeaponBlueprint* w);  // false if all weapon slots are used
    bool addDrone(const data::DroneBlueprint* d);
    bool removeWeapon(int i);
    bool removeDrone(int i);
    int addCrewMember(const std::string& race);       // native crew on a free tile, -1 if none
    void killRandomCrew() { killCrew(""); }
    // Kills one of this side's living crew of `race` ("" = any). False if there is none.
    bool killCrew(const std::string& race);
    // One of this side's crew turns hostile where they stand (event "traitor"). False if none.
    bool turnTraitor();
    void addMissiles(int n) { missiles_ = missiles_ + n < 0 ? 0 : missiles_ + n; }
    void addDroneParts(int n) { droneParts_ = droneParts_ + n < 0 ? 0 : droneParts_ + n; }
    int weaponSlots() const { return weaponSlots_; }
    int droneSlots() const { return droneSlots_; }
    std::vector<std::string>& augments() { return augments_; }
    bool hasAugment(const char* n) const;
    // Augment <value> if owned (fallback when the data has none), else 0.
    float augValue(const char* n, float fallback) const;
    bool augRoll(const char* n, float fallback);  // owned and its <value> chance comes up
    // Upgrades: +1 capacity (false at max); install a not-yet-installed blueprint system.
    bool upgradeSystem(data::SystemId id);
    bool installSystem(const data::ShipSystemDef& def, int level);
    bool removeSystem(data::SystemId id);  // medbay <-> clone bay swap (they share a room)
    // Clone bay (AE): dead crew of this side wait here and come back in its room.
    // docs/mechanics/crew.md (UNVERIFIED timings).
    void queueClone(const Crew& dead);  // no-op without a clone bay (death is permanent)
    int cloneCount() const { return int(clones_.size()); }
    float cloneFrac() const;            // progress of the next clone 0..1 (HUD)
    void onJump();                      // super shield refill, drones lost, clone bay jump heal
    void setFtlJam(float f) { ftlJam_ = f > 1.0f ? f : 1.0f; }
    const data::ShipBlueprint* blueprint() const { return bp_; }
    void upgradeReactor(int n = 1) { reactorMax_ += n; }
    int reactorBase() const { return reactorMax_; }
    // FTL drive: charges during combat with engines powered and a pilot (or autopilot).
    float ftlCharge() const { return ftlCharge_; }
    void setFtlCharge(float f) { ftlCharge_ = f; }
    // Fixed FTL charge time in seconds (an escaping ship's <escape timer>); 0 = engine-based.
    void setFtlChargeTime(float s) { ftlChargeTime_ = s; }
    bool ftlReady() const { return ftlCharge_ >= 1.0f; }
    bool pilotReady() const;  // pilot on his seat (or autopilot): required to charge the drive and to jump
    // The crewman standing at the console of a system (nullptr: nobody). XP for manning skills goes there.
    const Crew* manner(data::SystemId id) const;
    Crew* mannerMut(data::SystemId id) { return const_cast<Crew*>(manner(id)); }
    void awardManner(data::SystemId id, int skill);  // +1 XP to whoever mans `id` (player crew only)
    void repairAll();  // hull to max, systems, fires, breaches, O2 (between sectors / repair events)
    void resetForCombat();  // clear shields charge, weapon charge, intruders gone etc.
    void clearHacks();      // hack pulses, attached hacking drones and hacked-door locks gone (fight over)
    int systemMax(data::SystemId id) const;  // upgrade cap from blueprint "max" (default 8)

    // Save files (between fights): hull, resources, systems, power, weapons, drones, augments,
    // crew, fires/breaches, oxygen. loadState expects init() with the same blueprint first and
    // reads records until "ship_end". In-flight combat state (charges, projectiles) is not kept.
    void saveState(core::SaveWriter& w) const;
    bool loadState(core::SaveReader& r, const data::Blueprints& bps);

    // Boarding. side_ = which side this ship belongs to (0 player, 1 enemy).
    void setSide(int s) { side_ = s; }
    int side() const { return side_; }
    // Set by the battle each tick: opponent is cloaked -> our weapons don't charge.
    void setChargePaused(bool p) { chargePaused_ = p; }
    bool chargePaused() const { return chargePaused_; }
    bool lastHitResisted() const { return lastHitResisted_; }  // last takeHit's hull damage negated (Rock Plating)  // the other side is cloaked (Battle::tick)
    bool automated() const { return automated_; }  // crewless AI ship: pilot/stations count as manned
    void setAutomated(bool on) { automated_ = on; }
    // Boarders (hostile crew, not drones, not mind controlled) whose side is played by a person: they
    // sabotage the system in their room but never walk on their own (they wait for orders, as in FTL).
    void setHoldIntruders(bool on) { holdIntruders_ = on; }
    // Flagship: losing all crew doesn't end the fight; the ship turns automated (Battle).
    bool aiTakeover() const { return aiTakeover_; }
    void setAiTakeover(bool on) { aiTakeover_ = on; }
    // Removes crew i and returns it (indices of later crew shift down).
    Crew removeCrew(int i);
    // Places crew (usually an intruder) on a free tile of roomId (or any room). Returns index or -1.
    int addCrew(Crew c, int roomId);
    int intruderCount() const;   // living crew hostile to this ship
    int nativeCount() const;     // living non-drone crew of this ship's side aboard
    bool hostile(const Crew& c) const { return c.owner != side_; }
    // Crew of `owner` currently in the teleporter room.
    int teleporterRoom() const;
    // A hostile-to-each-other pair stands on this crewman's tile (both standing).
    bool sharesTile(int crewIndex) const;
    // Render/fight x (grid px): crew sharing a tile with the other side are pushed apart by kShareOffset.
    float crewDrawX(int crewIndex) const;
    int crewIndexByUid(int uid) const;  // -1 if not aboard

    // Geometry helpers (grid px).
    int roomAtPoint(float gx, float gy) const;
    bool roomCenterPx(int roomId, float& gx, float& gy) const;

    // Queries
    const data::ShipLayout& layout() const { return layout_; }
    int crewCount() const { return int(crew_.size()); }
    const Crew& crew(int i) const { return crew_[i]; }
    Crew& crewMut(int i) { return crew_[i]; }
    const std::vector<SystemState>& systems() const { return systems_; }
    const SystemState* system(data::SystemId id) const;
    SystemState* systemMut(data::SystemId id);
    const SystemState* systemInRoom(int roomId) const;
    bool doorOpen(int door) const { return door >= 0 && door < int(doors_.size()) && doors_[door].open(); }
    int reactorMax() const { return (ionStorm_ ? reactorMax_ / 2 : reactorMax_) + batteryBonus(); }
    void setIonStorm(bool on) { ionStorm_ = on; }  // hazard: reactor output halved
    // Event <status>: cap a system's power at this beacon (-1 = no cap). clearPowerLimits() on jump.
    void setPowerLimit(data::SystemId id, int cap);
    void clearPowerLimits();
    int powerLimit(data::SystemId id) const;
    float roomOxygen(int roomId) const;
    // Lockdown: nobody walks in or out (crystal wall, or a hacking drone on the room's system).
    void lockRoom(int roomId, float seconds);
    bool roomLocked(int roomId) const;
    float roomLockdown(int roomId) const;  // crystal lockdown time left (render)
    // Crystal crew power: seal the room they are in. False if not a Crystal, stunned or recharging.
    bool crystalLockdown(int crewIndex);
    const TileState* tile(int tx, int ty) const;  // nullptr outside rooms
    int livingCrew() const;
    int reactorFree() const;
    int batteryBonus() const;

private:
    int roomAt(int tx, int ty) const;
    bool findPath(int sx, int sy, int dx, int dy, Crew& c) const;
    bool tileReserved(int tx, int ty, int exceptCrew, int owner) const;  // owner's slots only
    int doorBetween(int ax, int ay, int bx, int by) const;  // door index or -1
    void updateManning(Crew& c);
    void autoMan(int ci);  // idle own crew walk to their room's free console (docs/mechanics/crew.md)
    void tickOxygen(float dt);
    void resetOxygen();  // 100 % with an oxygen system, 0 % without
    void tickFire(float dt);
    void tickCrewHazards(float dt);
    void tickJobs(float dt);
    void tickFights(float dt);
    void tickIntruders(float dt);
    void tickSystemsState(float dt);
    void tickInternalDrones(float dt);
    void enforcePower();
    int roomIndex(int roomId) const;
    TileState* tileMut(int tx, int ty);
    bool walkTo(Crew& c, int tx, int ty);  // path within ship; no reservation change
    bool hostileInRoom(int roomId, int side) const;

    data::ShipLayout layout_;
    std::vector<Crew> crew_;
    std::vector<Crew> clones_;  // clone bay queue, front = next
    float crewStims_ = 0;      // CREW_STIMS move bonus, refreshed each tick
    float ftlJam_ = 1.0f;      // FTL Jammer on the other ship: FTL charges this many times slower
    float cloneT_ = 0, cloneLoss_ = 0;
    void tickClones(float dt);
    void updateZoltanPower();
    bool droneArrive(DroneState& d, float dt);
    void reviveClone();
    std::vector<SystemState> systems_;
    std::vector<DoorState> doors_;
    int reactorMax_ = 0;
    // tile -> room lookup over room bounds
    int gx0_ = 0, gy0_ = 0, gw_ = 0, gh_ = 0;
    std::vector<int16_t> grid_;
    std::vector<TileState> tiles_;  // same indexing as grid_
    std::vector<RoomState> rooms_;  // parallel to layout_.rooms
    core::Rng rng_{0x5eed};
    core::Rng nameRng_{0x6e616d65};  // crew names only (keeps the sim RNG sequence unchanged)
    void nameCrew(Crew& c);
    int adjacentFires(int tx, int ty, float* spreadRate) const;  // fire neighbours (no walls between)
    void fightFire(int roomId, float rate);  // lowers the room's weakest fire (all fighters share one)
    std::vector<WeaponState> weapons_;
    std::vector<WeaponState> artillery_;
    std::vector<DroneState> drones_;
    bool autofire_ = false;
    int hull_ = 0, hullMax_ = 0, missiles_ = 0, droneParts_ = 0;
    int shieldLayers_ = 0;
    float shieldCharge_ = 0;
    int superShield_ = 0, superShieldMax_ = 0;
    int side_ = 0;
    int nextUid_ = 1;
    bool chargePaused_ = false;
    bool lastHitResisted_ = false;
    bool automated_ = false;
    bool holdIntruders_ = false;
    bool aiTakeover_ = false;
    int weaponSlots_ = 4, droneSlots_ = 2;
    float ftlCharge_ = 1.0f;
    float ftlChargeTime_ = 0.0f;
    bool ionStorm_ = false;
    std::vector<std::string> augments_;
    const data::ShipBlueprint* bp_ = nullptr;
    const data::Blueprints* bps_ = nullptr;
    float shieldDrain_ = 0;
    void tickCombatSystems(float dt);
    bool setSlotPowered(data::SystemId sys, int need, bool& flag, bool on);
};

const char* facingName(Facing f);  // "down","up","left","right"

}  // namespace game
