# Oxygen, fire, breaches, repair, crew health (M4 part 2)

Implementation: `src/game/ship_state.cpp` (constants at top). ALL rates are UNVERIFIED approximations of
community-documented behaviour; tune against the PC game.

| Rule | Value |
|---|---|
| O2 refill (oxygen system powered) | +1.2 %/s per powered bar, every room |
| O2 leak (oxygen system unpowered) | −0.4 %/s every room |
| Breach | −6 %/s per breached tile |
| Door open to space (airlock) | the room it opens into is emptied **instantly** (held at 0 % while open); wiki "Oxygen": "an airlock instantly drains the O2 in the room it is opened in, and quickly drains the O2 from the connected rooms with opened doors" (ftl.fandom.com, web.archive.org copy) |
| Open door between rooms | equalize, 250 % of difference per second (split both ways), UNVERIFIED rate; "quickly drains connected rooms" (wiki "Oxygen") |
| Fire O2 use | −1.5 %/s per burning tile |
| Lanius in room | −1 %/s each |
| Suffocation | below 5 % O2: −6.4 hp/s (races that need O2) |
| Fire | grows +8 strength/s with O2 ≥ 10 %, dies −25/s below; new fires start at 20–30 |
| Fire spread | once per second, 10 % per burning tile to each orthogonal neighbour (other rooms only through open doors, target needs O2 ≥ 10 %) |
| Fire → system | 0.08 damage bars/s per burning tile in the room |
| Fire → crew | −5 hp/s on a burning tile (rock immune) |
| Crew jobs (auto, own room) | fire first (−30 strength/s × fireMul), breach (−20/s × repairMul, breach = 100), system repair (0.18 bars/s × repairMul) |
| After a job | crew walks back to its assigned tile |
| Medbay | 6.4 / 9.6 / 19.2 hp/s at power 1 / 2 / 3 for crew in the room; hacked: 13 hp/s damage (wiki "Medbay", ftl.fandom.com (web.archive.org copy)) |
| Damage | removes power above (capacity − damage) |

Races (UNVERIFIED): engi repair ×2; mantis repair ×0.5, move ×1.2; rock 150 hp, fire immune, move ×0.5;
crystal 125 hp, move ×0.8, suffocation damage ×0.5 (verified: wiki "Crystal"); zoltan ("energy") 70 hp, powers its room (docs/mechanics/crew.md); lanius ("anaerobic") no O2 needed, drains room O2.

## Beacon hazards in fights (M6, `Battle::tickEnvironment`, ALL UNVERIFIED)

| Hazard | Effect |
|---|---|
| asteroid | every 4–8 s a 1-damage rock at a random room (65 % the player); shields/evasion apply |
| sun | every 25–31 s fires break out on both ships: 1–2 fires with a shield up (regular layer or Zoltan, no extra for both), 3–6 without (wiki "Environmental Hazards", "Zoltan Shield"; count not UNVERIFIED). The wiki's flare hull / system damage is not modelled |
| pulsar | every 18–22 s (both ships): a Zoltan shield with ≥ 1 point takes the whole pulse, −3 or −4 points (Reverse Ion Field may resist), except on ships without a Shields system (game bug) (wiki "Zoltan Shield"); else one shield layer popped + shield ion, else 2 ion on a random system |
| storm | ion storm: reactor output halved for both ships during the fight |
| PDS | anti-ship battery: every 9–12 s a 2-damage shot (fire/breach 20 %) at `target` (default player) |
| nebula | no periodic effect; sensors blind (docs/mechanics/sensors.md), jumping into one slows the Rebel fleet (docs/mechanics/events.md) |

Rendering: rooms tint red as O2 drops; fire `fire_large` and breach `breach` anims per tile; crew health bar above
the head when hurt; dead crew disappear (death anim TODO).
Dev menu: Developer ▸ Start fire / Breach / Damage system in the last hovered room, Reset ship.

## Hazards outlast the fight

Wiki "Environmental Hazards" (ftl.fandom.com, web.archive.org copy): hazards "have certain effects on the ships staying at the beacon" (permanent IN DANGER status while you stay); "the asteroids keep coming after the battle".

- Fires and breaches stay after the enemy is defeated or you flee: `Ship::resetForCombat` does not touch
  tiles, and the ship simulation (fire, O2, crew jobs) ticks whenever no overlay is open, fight or not.
- The beacon's environment (asteroid, sun, pulsar, storm, PDS) lasts while you stay at the beacon, enemy or
  not. `Battle::startHazard` / `tickHazard` run it in hazard-only mode (`main.cpp syncHazard`): after the
  fight ends, and at beacons with a hazard but no ship. Only your ship exists: rocks and the battery hit
  you (PDS aimed at "enemy" shoots you instead), flares and pulsar pulses affect only you, the ion storm
  keeps halving reactor output. The hazard stops when you jump (per `run.jumps`) and nebula has no periodic
  effect. Timers restart (6 s) when the hazard-only mode starts. UNVERIFIED: exact timings are the same
  approximations as in fights; whether the star map pauses the hazard (here it does, like all overlays).
