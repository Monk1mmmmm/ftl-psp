# The Last Stand and the Rebel flagship (M9)

Code: `src/game/run.{h,cpp}` ("The Last Stand" section), artillery in `src/game/ship_state.cpp` /
`src/game/battle.cpp`, map drawing in `src/ui/run_ui.cpp`. Most of this is hardcoded in the original;
the rules below come from the data files plus the FTL wiki ("Rebel Flagship", "The Last Stand",
"Artillery Beam"). Anything not stated there is marked UNVERIFIED.

## Data

| What | Where |
|---|---|
| Sector | `sector_data.xml` `FINAL` (minSector 7, unique, track `laststand`): 1 store, 3 `BOSS_REPAIR_STATION`, 6 `BOSS_HOSTILE`, 7–10 `BOSS_NEUTRAL` |
| Events | `events_boss.xml`: `LAST_STAND_START` (+10 fuel, +10 hull), `FEDERATION_BASE`, `BOSS_TEXT_1..3`, `BOSS_ESCAPED` (HIGH reward), `BOSS_AUTOMATED`, `BOSS_DESTROYED` |
| Ship | `bosses.xml` `BOSS_1/2/3_NORMAL_DLC` (AE, normal difficulty; layouts `boss_N_easy`), fallback `BOSS_N_NORMAL` |
| Guns | `<artillery power room weapon>` systems: `ARTILLERY_BOSS_1` laser, `_2` missiles, `_3` beam, `_4` ion |

## Map

- Sector 8 has no exit. The **Federation base** is the beacon closest to (0.6, 0.5) of the map (wiki:
  "slightly to the right of the centre"); it acts like an empty beacon (`FEDERATION_BASE` text) and is
  never taken by the Rebels.
- The **flagship** starts on the rightmost beacon and moves one link along a shortest path toward the
  base every **2 player turns**. A turn is a jump, or **□ Wait** on the star map (Last Stand only; with
  0 fuel the distress call counts as a turn too).
- Its next jump is drawn as a red line from its beacon: dashed = it jumps in two turns, solid = it jumps
  at the end of your next turn. The map header shows the stage and whether it attacks the base.
- If it spends **3 turns in a row** at the base, the base falls and the run is lost (our own text).
- Instead of the sweeping fleet band, the Rebels **warn 2 random beacons per turn** (flashing red ring)
  and take them at the end of the next turn (red; arriving there = elite rebel fight, as elsewhere).
  UNVERIFIED: the number per turn.
- Meeting the flagship (you jump onto it, it jumps onto you, or you wait while it arrives) starts the
  stage's fight after `BOSS_TEXT_n`.

## Fight

| Stage | Hull | Systems / weapons | Extra |
|---|---|---|---|
| 1 | 20 | shields 8, cloak, hacking, doors; laser / missile / beam / ion artillery | 11 human crew |
| 2 | 22 | drones 8 (defense, combat, beam, boarder); laser / missile / beam artillery | crew left from stage 1 |
| 3 | 20 | teleporter, mind control; laser / missile artillery | Zoltan shield 12 points |

- Not scaled by sector (blueprint as is). Crew: 11 humans at the start (the blueprint has none); the
  survivors carry over to the next stage. Running away repairs the ship; in stage 1 the crew is also
  fully replaced (wiki).
- All crew dead does **not** win the fight: `BOSS_AUTOMATED` shows and the ship fights on as an
  automated ship.
- Stages 1 and 2 destroyed: `BOSS_ESCAPED` (HIGH scrap reward, sensors cleared), the flagship jumps one
  beacon toward the base (or, if it was at the base, to a neighbour, coming back after two turns).
- Stage 3 destroyed: `BOSS_DESTROYED`, then the **VICTORY** screen. The profile records the win for
  the ship (unlock chain, Crystal), and awards `ACH_WIN_NORMAL` and `ACH_WIN_EASY` (UNVERIFIED that a
  normal win also gives the easy one).

## Artillery

One gun per `<artillery>` system, outside the weapon slots (`Ship::artillery()`); also used by the
Federation cruisers (`ARTILLERY_FED`, `_FED_C`).

- Charges only while its system has power; charge time = weapon cooldown × (1.5 − 0.25 × system
  power), at least 0.25 × cooldown. That gives the wiki's tables: Federation beam (cooldown 40) 50 / 40 /
  30 / 20 s; flagship laser (cooldown 20) 25 / 20 / 15 / 10 s, ion (28) 35 / 28 / 21 s.
- Unpowered: the charge drains at 2× speed; hacked: drains at 1×. No console, no manning bonus.
- Fires by itself when charged, at a room picked like the AI's weapon targets (`Battle::pickTarget`),
  also on the player's side (it can't be aimed); beams sweep toward a random room. Shots leave from the gun's room on the shooter's view. Flagship missiles use no ammo
  (`missiles 0` in the blueprint).

## Not done yet

- Power surges (stage 2: 6 extra combat / beam drones every 20–30 s; stage 3: 7 laser shots, every
  4th restores the Zoltan shield), with the 5 s warning.
- Stage-specific crew loss (the gunner in the ion / beam room leaving with the lost section).
- Easy / hard variants; the hard layout's extra rooms.
- Mind control (stage 3 has the system, it does nothing yet).
