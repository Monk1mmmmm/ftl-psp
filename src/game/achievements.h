// Achievement detection (M7): watches the run, both ships and the battle and awards achievements
// to the Profile. Which ones are detected and how: docs/mechanics/unlocks.md.
#pragma once
#include <string>

#include "game/battle.h"

namespace data { class AchievementDb; }

namespace game {

class Profile;
class Run;
class Ship;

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

private:
    void give(const char* id);
    void onSector(Run& run, int sector);
    void poll(Run& run, const Ship& player, const Ship* enemy);
    void fightStart(const Ship& player, const Ship& enemy);
    void fightTick(Run& run, const Ship& player, const Ship& enemy, Battle& battle);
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
    int lastHull_ = 0, enemyCrew_ = 0, enemyKilled_ = 0;
    bool cloaked_ = false, cloakFullHp_ = false;
    int avoided_ = 0;
};

}  // namespace game
