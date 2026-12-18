// Two-ship combat: weapon volleys, projectiles/beams in flight, hit resolution, space drones,
// hacking, boarding (teleporter + boarding drones) and the AI that drives the enemy (and the
// player ship in autoplay tests). Tuning and assumptions: docs/mechanics/combat.md.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "core/rng.h"
#include "game/ship_state.h"

namespace data { class Blueprints; }

namespace game {

enum class ProjKind : uint8_t { Shot, Beam, HackDrone, BoarderDrone };

struct Projectile {
    ProjKind kind = ProjKind::Shot;
    const data::WeaponBlueprint* bp = nullptr;  // null for drone carriers
    int fromSide = 0;    // 0 player, 1 enemy (shooter)
    int weaponSlot = -1; // launching weapon (render origin), -1 = drone
    int artRoom = -1;    // artillery shot: room of the gun on the shooter (render origin)
    int droneSlot = -1;  // launching drone (render origin)
    int targetRoom = -1;
    int boost = 0;         // chain damage weapons (Chain Ion): extra damage / ion of this shot
    float tx = 0, ty = 0;  // aim point in target-ship grid px
    float t = 0;           // seconds since launch
    float outTime = 0.5f, inTime = 0.6f;  // leave own ship, approach target
    bool resolved = false, hit = false, destroyed = false;
    float missOffset = 0;
    // Approach into the target's space (shots): it arrives from direction (cos, sin)(inAngle)
    // in target grid px, starting inDist px from the aim point, and meets the shield ellipse
    // at fraction shieldF of inTime, at (hx, hy). See docs/mechanics/combat.md "Projectile paths".
    float inAngle = 0, inDist = 0, shieldF = 1.0f;
    float hx = 0, hy = 0;
    bool shieldChecked = false;
    // Beams: segment in target grid px, sweep progress 0..1 after arrival.
    float bx1 = 0, by1 = 0;
    float sweep = 0;
    uint64_t roomsHit = 0;  // bit per room index already damaged
    uint64_t roomsBurn = 0;  // beam: rooms actually hit (fire rolls per tile there)
    int lastFireTile = -1;   // beam: last tile rolled for fire
    bool blocked = false;
    bool superHit = false;     // beams: this swipe has already damaged a super shield
    bool superPassed = false;  // resisted ion shot that goes through the super shield (a game bug)
    int bioKills = 0;  // Anti-Bio beam: crew this shot has killed (achievements)
    bool fake = false; // cosmetic flak piece (Battle::fakeShots): never touches the sim
    bool sure = false; // can't be dodged (Crystal Vengeance shard)
    bool bypass = false;  // anti-ship battery shot: ignores every shield (Zoltan too), can't be shot down
    int layersAtContact = -1;  // beam: shield layers when it first touched the hull (fixed for the sweep)
};

class Battle {
public:
    enum class Result : uint8_t { None, EnemyDestroyed, EnemyCrewDead, PlayerDestroyed, PlayerCrewDead };

    void start(Ship* player, Ship* enemy, uint64_t seed, const data::Blueprints* bps = nullptr);
    void stop() {
        releaseMind();
        clearHacks();
        active_ = false;
        solo_ = false;
        result_ = Result::None;
        proj_.clear();
        ownBombs_.clear();
        surge_ = Surge::None;
        surgeDrones_.clear();
        // The beacon's hazard ends with the fight / on the jump: no lock-on warning, battery shots or
        // flak pieces carry over to the next beacon (startHazard / setEnvironment set it again).
        env_.clear();
        envTarget_.clear();
        asbLocked_ = asbFakeDone_ = false;
        fake_.clear();
    }
    bool active() const { return active_; }
    void tick(float dt);
    Result result() const { return result_; }

    Ship* side(int i) const { return i == 0 ? player_ : enemy_; }
    const std::vector<Projectile>& projectiles() const { return proj_; }
    // Cosmetic flak pieces: drawn like shots, but no damage / evasion / shield / drone interaction.
    const std::vector<Projectile>& fakeShots() const { return fake_; }

    // AI per side (enemy always on by default; player side for autoplay / tests).
    void setAi(int side, bool on) { ai_[side] = on; }
    // Difficulty 0 Easy, 1 Normal, 2 Hard: the enemy's weapon targeting (random room / random
    // system / Hard-only priority systems) and the stage-2 flagship surge (4 / 6 / 7 drones).
    void setDifficulty(int d) { difficulty_ = d < 0 ? 0 : d > 2 ? 2 : d; }
    int difficulty() const { return difficulty_; }
    int surgeDroneCount() const { return difficulty_ == 0 ? 4 : difficulty_ == 2 ? 7 : 6; }
    // Beacon hazard: "", nebula, asteroid, sun, pulsar, storm, PDS (target: player/enemy/all).
    void setEnvironment(const std::string& env, const std::string& target);
    // Hazard with no enemy (after a fight, or a beacon without a ship): only the player is hit.
    void startHazard(Ship* player, uint64_t seed, const std::string& env, const std::string& target,
                     const data::Blueprints* bps = nullptr);
    void tickHazard(float dt);
    bool hazardOnly() const { return solo_; }
    const std::string& environment() const { return env_; }
    float hazardTimer() const { return envTimer_; }
    // Anti-ship battery (PDS, docs/mechanics/asb.md): lock-on warning, then the real shot 5-10 s later.
    bool asbLocked() const { return env_ == "PDS" && asbLocked_; }       // lock-on signal showing: a real shot is coming
    int asbTarget() const { return asbTarget_; }        // side the locked shot goes to (0 player, 1 enemy)
    bool asbFriendly() const { return env_ == "PDS" && envTarget_ == "enemy"; }  // fires only at the enemy

    // Rebel flagship power surge (docs/mechanics/flagship.md), fired by the enemy side every 20-30 s
    // regardless of its systems: Drones = 4/6/7 (by difficulty) combat / beam drones that fire 2 shots each
    // (stage 2), Lasers = 7 one-damage heavy laser shots, every 4th surge restores the Zoltan shield
    // instead (stage 3). Call after start().
    enum class Surge : uint8_t { None, Drones, Lasers };
    void setPowerSurge(Surge s);
    static Surge surgeForShip(const std::string& blueprint);  // BOSS_2* -> Drones, BOSS_3* -> Lasers
    Surge powerSurge() const { return surge_; }
    float surgeTimer() const { return surgeTimer_; }          // s until the next surge
    bool surgeWarning() const { return surge_ != Surge::None && surgeTimer_ <= kSurgeWarn; }
    bool surgeRestoresShield() const { return surge_ == Surge::Lasers && surgeCount_ % 4 == 3; }
    static constexpr float kSurgeWarn = 5.0f;
    // Surge drones in space (render): projectiles from them have droneSlot = kSurgeSlot + index.
    static constexpr int kSurgeSlot = 100;
    const std::vector<DroneState>& surgeDrones() const { return surgeDrones_; }

    // Points a hit takes off a Zoltan super shield; drone = fired by a space drone.
    static int superShieldHit(const data::WeaponBlueprint& w, int boost, bool drone);

    // Player (or AI) actions. Return false if not possible right now.
    // Hacking drone of a side. While attached it sits at (x, y) (target-ship grid px) on the wall of
    // `room` it flew in through, legs along (-cos, -sin)(angle) into the room (render only);
    // `t` = seconds since it attached (landing / leg anims). docs/mechanics/hacking.md.
    struct Hack {
        int room = -1;
        bool attached = false, inFlight = false;
        float x = 0, y = 0, angle = 0, t = 0;
    };
    const Hack& hack(int side) const { return hack_[side]; }
    bool launchHack(int side, int roomId);
    bool hackPulse(int side);
    int hackRoom(int side) const { return hack_[side].room; }
    bool hackAttached(int side) const { return hack_[side].attached; }
    bool hackInFlight(int side) const { return hack_[side].inFlight; }
    int teleportSend(int side, int roomId);  // sends crew standing in the teleporter room
    int teleportRecall(int side);
    int crewAway(int side) const;  // own crew aboard the other ship
    // Mind control (AE, docs/mechanics/flagship.md "Mind control"): `side` uses its system on room
    // `roomId` of ship `onShip` (0 player, 1 enemy). Picks a random crewman there that is either an
    // enemy of `side` or one of its own under enemy control (that one is freed). Returns false if
    // not ready / nobody valid / blocked by a Zoltan shield.
    enum class MindResult : uint8_t { Ok, Freed, NotReady, NoTarget, Shielded };
    MindResult mindControl(int side, int onShip, int roomId);
    void releaseMind();  // everyone back to their side (fight over)

    // Counters since start() (achievements): ship weapon shots by kind, teleports.
    struct SideStats {
        int weaponShots = 0, missileShots = 0, artilleryShots = 0, teleports = 0;
        // Shots in a row this side failed to evade with max-level, fully powered engines.
        int hitStreak = 0, maxHitStreak = 0;
        int evadeRolls = 0, evaded = 0;  // shots at this side that rolled evasion / were dodged
        int bioBeamKills = 0;  // most enemy crew killed by one Anti-Bio beam shot of this side
        int crystalShards = 0; // Crystal Vengeance shards fired
        bool shardKill = false;   // a Vengeance shard destroyed the other ship
        uint32_t firedMask = 0;   // weapon slots (bits 0-15) / artillery guns (16-31) that fired
        bool refired = false;     // one of them started a second volley
        int lockTrapped = 0;      // most enemy crew in a room as our lockdown bomb sealed it
        void volley(int slot) {
            const uint32_t bit = 1u << (slot & 31);
            if (firedMask & bit) refired = true;
            firedMask |= bit;
        }
    };
    const SideStats& stats(int side) const { return stats_[side]; }

    // Events since the last clear (HUD flashes / sounds later).
    struct Event {
        // Hazard: an asteroid / anti-ship battery shot leaves (bp = its pseudo weapon, side = target);
        // SolarFlare / Pulsar: the pulse hits both ships (side -1). Sounds only. AsbLock: the battery
        // locked on (side = target), warning sound.
        enum Kind { ShieldHit, HullHit, Miss, ShotDown, Boarded, Fired, PowerSurge, Hazard, SolarFlare, Pulsar, AsbLock } kind;
        int side;  // ship that was targeted (Fired: the shooter)
        int room;
        float gx = 0, gy = 0;  // impact point in the target ship's grid px
        const data::WeaponBlueprint* bp = nullptr;
        int amount = 0;       // HullHit: hull damage dealt (floating number)
        bool resist = false;  // HullHit: hull damage negated (floating RESIST)
    };
    std::vector<Event>& events() { return events_; }

private:
    void pushEvent(Event::Kind k, int side, int room, float gx, float gy, const data::WeaponBlueprint* bp, int amount = 0,
                   bool resist = false);
    void fireReady(int side);
    void spawnVolleyShots(int side, float dt);
    void spawnShot(int side, const data::WeaponBlueprint* bp, int room, int room2, int weaponSlot, int droneSlot,
                   const BeamLine* line = nullptr);
    void resolve(Projectile& p);
    void setApproach(Projectile& p);         // entry direction + shield crossing (no rng_ use)
    void bombRim(Projectile& p) const;      // bombs: where a Zoltan shield catches them
    bool shieldStops(const Projectile& p) const;
    std::vector<Projectile> fake_;
    uint32_t fakeSeq_ = 0;                   // cosmetic RNG for fake flak (never rng_)
    uint32_t shotSeq_ = 0;                   // render-path variety, independent of rng_
    SideStats stats_[2];
    void tickBeam(Projectile& p, float dt);
    void tickDrones(int side, float dt);
    void tickBoarders(int side);
    void ai(int side, float dt);
    void aiCrew(int side);
    int pickTarget(int side, const data::WeaponBlueprint* bp);
    void checkResult();
    // Fight over (result / stop): hacking drones gone, both ships' hack pulses, attached flags and
    // room locks cleared (docs/mechanics/combat.md, Hacking).
    void clearHacks();
    void crystalVengeance(int hitSide);  // CRYSTAL_SHARDS augment
    void handOverDead();

    Ship* player_ = nullptr;
    Ship* enemy_ = nullptr;
    const data::Blueprints* bps_ = nullptr;
    bool active_ = false;
    bool solo_ = false;  // hazard-only mode (no enemy ship)
    void tickProjectiles(float dt);
    bool ai_[2] = {false, true};
    int difficulty_ = 1;
    Result result_ = Result::None;
    core::Rng rng_;
    std::vector<Projectile> proj_;
    // Heal / repair bombs on the firing ship: no flight path, land after kBombTime.
    struct OwnBomb {
        int side = 0, room = -1;
        const data::WeaponBlueprint* bp = nullptr;
        float t = 0;
    };
    std::vector<OwnBomb> ownBombs_;
    std::vector<Event> events_;
    float aiTimer_[2] = {0, 0};
    float aiBoardWait_[2] = {0, 0};
    bool aiCloakHold_[2] = {false, false};  // AI holds fire while cloaked (random per fight)
    bool startCloak_[2] = {false, false};   // AI cloaks as soon as ready at the fight start
    void aiCloak(int side);
    std::string env_, envTarget_;
    float envTimer_ = 0;
    // Anti-ship battery cycle state.
    data::WeaponBlueprint asbBp_;
    bool asbLocked_ = false, asbFakeDone_ = false;
    int asbTarget_ = 0;
    float asbTimer_ = 0;     // s to the lock-on (idle) / to the real shot (locked)
    float asbFakeAt_ = 0;    // locked: the fake shot before the real one leaves when asbTimer_ drops to this
    float asbAmbient_ = 0;   // s to the next cosmetic shot
    core::Rng asbRng_;       // cosmetic timings / rooms; the real shot uses rng_
    void tickAsb(float dt);
    void spawnAsb(int target, bool fake);
    void tickEnvironment(float dt);
    void tickSurge(float dt);
    void tickMind();
    void endMind(Crew& c);
    bool aiMindTarget(int side, int& onShip, int& room);  // what the AI would mind-control
    Hack hack_[2];
    Surge surge_ = Surge::None;
    float surgeTimer_ = 0;
    int surgeCount_ = 0;      // surges so far
    int surgeBeams_ = 0;      // of the 6 drones, how many are beam drones (fixed per fight)
    std::vector<DroneState> surgeDrones_;  // uses = shots fired, timer counts up to the next shot
    data::WeaponBlueprint surgeLaser_;    // heavy laser with 1 damage
};

}  // namespace game
