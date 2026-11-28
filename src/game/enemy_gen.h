// Enemy ship instance generation: turns an enemy blueprint (which may name a random
// weapon/drone blueprintList) into a concrete blueprint with hull, system levels, weapons,
// drones and crew scaled by sector and difficulty (rules: enemy_gen.cpp,
// docs/mechanics/difficulty.md).
#pragma once
#include "core/rng.h"
#include "data/blueprints.h"

namespace game {

// difficulty: 0 Easy, 1 Normal, 2 Hard (game::Run::kEasy...).
int progressionSector(int sector, int difficulty);  // Sp: sector, one less on Easy (0..8)
int upgradeBudgetMax(int sp, int difficulty);        // enemy system-level budget cap

// sector: 1..8. Deterministic for a given rng state.
data::ShipBlueprint generateEnemy(const data::ShipBlueprint& bp, const data::Blueprints& bps, int sector, core::Rng& rng,
                                  int difficulty = 1);

}  // namespace game
