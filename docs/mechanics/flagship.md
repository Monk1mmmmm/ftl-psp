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
| Ship | `bosses.xml` `BOSS_1/2/3_NORMAL_DLC` (AE, normal difficulty; layouts `boss_N_easy`), fallback `BOSS_N_NORMAL` (also with AE content off, docs/mechanics/advanced-edition.md) |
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
- If it spends **3 turns in a row** at the base, the base falls and the run is lost (wiki "The Rebel
  Flagship"; game text `pc_boss`: "if it spends three consecutive turns there"). The turn it arrives on
  does not count: the map box switches to `boss_jumps` ("Turns until the base is destroyed") showing 3,
  then 2, 1, and the base falls at the end of the third turn after its arrival. Jumping to the base
  when 1 is shown still uses up that last turn (wiki: "Do not jump away if you only have 1 turn
  remaining").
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
- What follows a destroyed stage (the `BOSS_ESCAPED` dialog, the credits) waits until the wreck has
  drifted apart and faded out: 4.5 s after the hull reaches 0 (`kWreckTime` + 0.5 s; other ships 2.8 s).
  Timing chosen by the user, not measured in the original.
- Stage 3: the victory track starts the moment its hull reaches 0. After the wreck is gone the credits roll, then the
  **VICTORY** screen. The `BOSS_DESTROYED` event of the game data (whose follow-up still calls the game a beta) is not
  shown (user decision). No jumping away while a stage explodes. The profile records the win for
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

- Gun levels: the blueprints give the laser and missile guns power 4 in every stage, but the wiki lists
  every gun at level 3 in stages 1–2 (its charge table: laser 15 s, missiles 17.25 s) and 4 in stage 3.
  `Ship::capArtillery(3)` lowers them in stages 1–2.

## Power surge (`Battle::setPowerSurge`, `tickSurge`)

Fired by the flagship every 20–30 s (random each time), whatever state its systems are in (like a
hazard). `surgeForShip`: `BOSS_2*` → drones, `BOSS_3*` → lasers. 5 s before it the enemy panel
flashes "POWER SURGE n" (or "SHIELD SURGE n") and the `surgeWarning` sound plays.

- Stage 2: 6 extra drones (Normal; Easy 4, Hard 7), split between `COMBAT_1` and `COMBAT_BEAM` at
  random once per fight (UNVERIFIED how the split is rolled). Each flies in, fires 2 shots at the
  combat-drone rate, then leaves. If the player is cloaked a drone still uses up the shot. They cost
  no drone parts, and hacking or destroying the drone system doesn't stop them; anti-drone defense
  drones don't hit them either (UNVERIFIED).
- Stage 3: 7 `LASER_HEAVY_1` shots at once, with damage set to 1 (hard-coded in the original, per the
  wiki); for visibility they leave from random rooms of the flagship. Every 4th surge restores the
  Zoltan shield to 12 instead.

Sandbox (Menu ▸ Developer ▸ Combat sandbox) loads a `BOSS_*` blueprint unscaled, with the stage's
AI takeover, gun levels, Zoltan shield and power surge, but no crew. `FTLPSP_GODMODE=1` (desktop
tests) keeps the player's hull full.

- Crew placement: stations first, then one crewman in each artillery room (enemy ships only; wiki:
  the gun rooms "contain crew" though they can't be manned), then one per room.
- Crew loss between stages (wiki): the gunner in the ion gun room (`ARTILLERY_BOSS_4`) leaves with
  stage 1's lost section, the one in the beam room (`ARTILLERY_BOSS_3`) with stage 2's, if alive.
  So a fight with no kills goes 11 → 10 → 9.

## Not done yet
- Easy / hard variants; the hard layout's extra rooms.
- Stage 3 uses mind control (level 3) through the normal system (docs/mechanics/combat.md).
