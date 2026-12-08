# Fire

Implementation: `src/game/ship_state.cpp` (`startFire`, `tickFire`, `adjacentFires`, `fightFire`, crew jobs,
`tickCrewHazards`), beams in `src/game/battle.cpp` (`tickBeam`), drawing in `src/game/ship_view.cpp`
(`drawTileAnims`). Tests: `tests/test_sim.cpp` ("Fire rules").

Sources:
- **W** = wiki "Fires" (ftl.fandom.com/wiki/Fires, read via web.archive.org, Jan 2025 copy; direct fandom is 403).
- **X** = the community fire notes the wiki links as "Reverse-engineered data" (gitlab.com/znixian/xftl,
  `doc/fires`). We use only the published rules/numbers, no code; every number below that the wiki
  also states is marked W.
- **O** = observed in the original (user report from play).

## Rules

| Rule | Value | Source |
|---|---|---|
| Placement | one fire per tile; a room can burn on every tile (max fires = tiles) | W |
| New fire | health 100; fire never grows or heals, only fire fighting lowers it | W ("never replenishing"), X |
| Fire O2 use | −0.96 %/s per fire in the room | W |
| System damage | 0.08 bars/s per fire in the room (same as one boarder) | W, X |
| Boarders | sabotage: same 0.08 bars/s; a system sabotaged to nothing also costs 1 hull, like fire (wiki "Boarding"); fire and sabotage progress add up | W |
| Hull damage | none per second; **−1 hull** when fire burns a system down completely. Rock Plating / System Casing don't help | W |
| Crew damage | −2.128 hp/s **per fire in the room**, anywhere in the room. Rock, boarding drones immune; Lanius take damage | W, X |
| Spread | a tile next to fire gets a counter of 10–49; each adjacent fire drains it per second by: 1.6 (same room, open door, hacked doors), 32/35 (closed door level 0–1, no or disabled door system), 0.16 (closed door level 2+); at 0 the tile ignites; no adjacent fire → counter cleared. One fire → neighbour in 6.25–30.6 s (same room) | W (summary), X (numbers) |
| Walls | block spread and don't count as adjacent; only door tiles connect rooms | W, X |
| O2 starvation | the first time a fire meets < 10 % O2 a timer of 5–14 starts, drained (5 − adjacent fires) × 0.48 per second, whatever the O2 does next; once run out, the fire goes out as soon as its room is < 10 %. Lone fire: 2.08–5.83 s; 4 neighbours: up to 29.2 s | W, X |
| Fire fighting | 8 × race repair × race fire multiplier health/s: human 9.6 (≈ 10.4 s), engi 19.2, rock 16 (fire ×2.0), crystal 8 (fire ×1.0), mantis 4.8; everyone else fire ×1.2 | W ("Engi fastest", "Rock +67 %", "Crystal −17 %", "Human 9.6/s, ~10.5 s"), X (formula) |
| Several fires | all crew in a room fight the same fire, one tile at a time | W |
| Where fighters stand | each fighter stands on a tile of their own (next to the fire when one is free, on it only in a room with no other tile), faces it and plays `<race>_fire_<dir>` (the extinguisher art in the crew sheet); rates add up. Positioning is our choice, UNVERIFIED | ours |
| Fire Suppression (`FIRE_EXTINGUISHERS`) | every fire fought at a Crystal's rate (8/s), no crew needed | W |
| System repair drone | goes to rooms on fire first, fights at Engi efficiency (19.2/s), immune | W |
| Start chance | weapon `fireChance` × 10 % per hit (Heavy Laser 30 %, Hermes 30 %, Fire Bomb 100 %...) | W table = XML |
| Fire Beam / fire drone beam | fireChance rolled **per tile** swept (Fire Beam 80 %), only in rooms the beam actually hits (shields block it) | W |
| Fire Bomb | 100 %, 1–2 fires in the room | W |
| Sun (solar flare) | see docs/mechanics/hazards.md | W "Environmental Hazards" |
| Venting | airlocks empty a room (docs/mechanics/hazards.md); its fires then starve as above | W |

## Our choices (UNVERIFIED)

- Skill levels are not modelled: repair-skill multiplier = 1 (base skill; matches the wiki's human 9.6/s).
- Which fire the room's crew pick: the one with the least health, first in scan order. Crew walk onto that tile.
- Door level for spread = blast-door level (`Ship::doorLevel`: door system level, +1 manned, 0 if unpowered).
- No ignition (hit, flare, spread) in a room below 10 % O2 (shared with the airless-ship rule,
  docs/mechanics/crew.md). The wiki only says fires die there.
- Spread and starvation run continuously each tick (the notes give per-second rates).
- A weapon hit ignites a random tile of the room; if that tile already burns nothing new starts. The Fire
  Bomb's second fire picks an unburnt tile. Any bomb with `fireChance` 10 gets the 1–2 rule (only the Fire Bomb
  in the data).
- Starvation timer is saved; spread counters are not (they restart after a load).

## Rendering

- `fire_large` anim (data/animations.xml: sheet `effects/fire_L1_strip8.png`, 8 frames of 32×32, `time` 1.0 s,
  looping) on every burning tile at **full opacity** until the fire's health reaches 0, then it is gone at once.
  O: the original shows no gradual fade while crew put a fire out. (Before this change we faded the sprite by
  fire strength.) `fire_small` (`fire_S1_strip8.png`) exists in the data; when the original uses it is unknown,
  so it is not drawn. Smoke puffs (`effects/fire_smoke.png`) unchanged.
