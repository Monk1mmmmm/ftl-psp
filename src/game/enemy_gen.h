// Enemy ship instance generation: turns an enemy blueprint (which may name a random
// weapon/drone blueprintList) into a concrete blueprint with system levels, weapons, drones
// and crew scaled by sector. Rules are UNVERIFIED approximations (docs/mechanics/combat.md).
#pragma once
#include "core/rng.h"
#include "data/blueprints.h"

namespace game {

// sector: 1..8. Deterministic for a given rng state.
data::ShipBlueprint generateEnemy(const data::ShipBlueprint& bp, const data::Blueprints& bps, int sector, core::Rng& rng);

}  // namespace game
