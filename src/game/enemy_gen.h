// Enemy ship instance generation: turns an enemy blueprint (which may name a random
// weapon/drone blueprintList) into a concrete blueprint with hull, system levels, weapons,
// drones and crew scaled by sector and difficulty (rules: enemy_gen.cpp,
// docs/mechanics/difficulty.md).
#pragma once
#include "core/rng.h"
#include "data/blueprints.h"

namespace game {

// difficulty: 0 Easy, 1 Normal, 2 Hard (game::Run::kEasy...). sector: real sector 1..8.

// Effective sector: the sector, one less on Easy (0..8).
int progressionSector(int sector, int difficulty);

// Power-bar budgets spent on top of the blueprint's starting levels. Defensive bars go only to
// shields / engines / cloaking, offensive bars only to offensive systems (enemySystemOffensive);
// unspent offensive and defensive bars roll into the general budget.
struct EnemyBudget {
    int offensive, defensive, general;
};
EnemyBudget enemyBudget(int sector, int difficulty);

bool enemySystemOffensive(data::SystemId id);  // weapons, drones, teleporter, hacking, mind, artillery
bool enemySystemDefensive(data::SystemId id);  // shields, engines, cloaking

// Base level cap: min + (max - min) * (eff - 1) / 8, rounded down (min at eff <= 1).
int enemyLevelCapBase(int min, int max, int effSector);
// Largest random bonus added to the base cap (the bonus is rolled 0..this).
int enemyLevelBonusMax(int sector, int difficulty);
// Chance in percent that an optional system (start="false") is installed.
int enemyOptionalChance(int sector, int difficulty);
// Crew count: floor(count + (max - count) * (eff - 1) / 8), at least count.
int enemyCrewCount(int count, int max, int effSector);

// Deterministic for a given rng state.
data::ShipBlueprint generateEnemy(const data::ShipBlueprint& bp, const data::Blueprints& bps, int sector, core::Rng& rng,
                                  int difficulty = 1);

}  // namespace game
