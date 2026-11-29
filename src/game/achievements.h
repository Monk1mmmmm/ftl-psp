// Achievement detection (M7): watches the run, both ships and the battle and awards achievements
// to the Profile. Which ones are detected and how: docs/mechanics/unlocks.md.
#pragma once
#include <string>
#include <vector>

#include "game/battle.h"

namespace data { class AchievementDb; }

namespace game {

class Profile;
class Run;
class Ship;
struct Crew;

class AchTracker {
public:
    void bind(Profile* p, const data::AchievementDb* db) {
        prof_ = p;
        db_ = db;
    }
    // New run or a continued run: forget the transient per-run / per-fight state.
    void reset();
    // Every frame while a run is active, before the battle's events are cleared. `enemy` /
    // `battle` are null when no enemy ship is loaded; enemyBp is the enemy blueprint name.
    void tick(float dt, Run& run, const Ship& player, const Ship* enemy, Battle* battle, const std::string& enemyBp);
    // After tick(): the player currently sees every enemy room with no working sensors (main.cpp owns vision).
    void seesWholeEnemyBlind() { give("ACH_SLUG_VISION"); }

private:
    void give(const char* id);
    void onSector(Run& run, int sector);
    void poll(Run& run, const Ship& player, const Ship* enemy);
    void fightStart(const Ship& player, const Ship& enemy);
    void fightTick(float dt, Run& run, const Ship& player, const Ship& enemy, Battle& battle);
    void crewDeaths(const Ship& enemy);
    void lockdowns(const Ship& ship);
    void beamRooms(float dt, const Ship& enemy, Battle& battle);
    void fightEnd(Run& run, Battle::Result r, const Ship& player, const Ship& enemy, const Battle& battle,
                  const std::string& enemyBp);

    Profile* prof_ = nullptr;
    const data::AchievementDb* db_ = nullptr;
    std::string family_;  // base blueprint of the run's ship
    int lastScrap_ = -1, lastSector_ = 0, lastCrew_ = -1;
    float pollT_ = 0;
    // current fight
    bool inFight_ = false;
    bool zoltan_ = false, zoltanBroken_ = false, tookHull_ = false, crewLostFight_ = false, enemyDefDrone_ = false;
    bool usedDroneFight_ = false;
    bool preignite_ = false;  // Weapon Pre-Igniter fitted when the fight started
    int lastHull_ = 0, enemyCrew_ = 0, enemyKilled_ = 0;
    bool cloaked_ = false, cloakFullHp_ = false;
    int avoided_ = 0;
    // Enemy ship's living crew last frame (to see who just died, and whether they were walking).
    struct Seen {
        int uid, owner;
        bool moving;
    };
    std::vector<Seen> seen_;
    const Seen* wasAlive(const Crew& c) const;
    bool attacking(const Ship& s, const Crew& attacker, int victim) const;
    // Boarding drone kills by drone slot (the count belongs to one deployed drone: uid).
    static constexpr int kDroneSlots = 8;
    int boarderUid_[kDroneSlots] = {}, boarderKills_[kDroneSlots] = {};
    // Slice and Dice: fight time each enemy room (layout index) was last hit by our beam.
    float fightT_ = 0;
    float beamHit_[64] = {};
};

}  // namespace game
