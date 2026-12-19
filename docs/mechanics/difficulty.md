# Difficulty (Easy / Normal / Hard) and balance

Chosen in the hangar (first row of NEW GAME), remembered in `settings.ini`, saved with the run
(`difficulty` key; older saves load as Normal). Sources: FTL wiki pages "Score", "Rewards",
"Scrap", "Enemy Ships", race ship pages, "The Rebel Flagship", "Piloting", "Door System", the
"Calculated FTL" Steam guide the wiki cites, Mike Hopley's scrap tables
(mikehopley.github.io/ftl-scrap, from Hexagon's formula), and the r/ftlgame write-up "Details on
enemy ship generation" (Nov 2021). Confidence tags: [Data] community tables derived from the
game's data, [Analysis] community reverse-engineering of the generator (not official), [Wiki] FTL
Fandom wiki, [Derived] our arithmetic. Anything reconstructed is marked UNVERIFIED.

## Implemented

| Rule | Easy | Normal | Hard | Code |
|---|---|---|---|---|
| Starting scrap | 30 | 10 | 0 | `Run::start` |
| Scrap sector (SS) for rewards | sector | sector − 1 | sector − 2 (min 0) | `Run::scrapReward` |
| Enemy effective sector (E) [Analysis] | sector − 1 | sector | sector | `progressionSector` |
| Enemy budgets offensive / defensive / general [Analysis] | see table below | | | `enemyBudget` |
| Enemy level-cap bonus, rolled 0..n [Analysis] | S1 0, S2+ 1 | S1–2 1, S3+ 2 | as Normal | `enemyLevelBonusMax` |
| Optional system chance [Analysis] | 20 + 10·E − 10 % (S1 10 %) | 20 + 10·E % | 20 + 10·E + 10 % | `enemyOptionalChance` |
| Enemy system level hard cap | 9 | 10 | 10 | `enemy_gen.cpp` |
| Enemy aim: random room / random system / priority system | 4/5, 1/5, – | 2/3, 1/3, – | 1/2, 1/4, 1/4 | `Battle::pickTarget` |
| Flagship stage 2 surge drones | 4 | 6 | 7 | `Battle::surgeDroneCount` |
| Flagship blueprint (AE content off: without `_DLC`, docs/mechanics/advanced-edition.md) | BOSS_n_EASY_DLC | BOSS_n_NORMAL_DLC | BOSS_n_HARD_DLC (weapon rooms joined to the hull) | `Run::startBoss` |
| Flagship crew (stage 1) | 11 | 11 | 13 | `Run::genSector` |
| Easy, sector 1 | no Zoltan shield on enemies; Auto-Scouts 5 hull | | | `generateEnemy` |
| Victory achievement | Easy | Easy + Normal | Easy + Normal (UNVERIFIED) | `main.cpp` |

Scrap rewards (min–max, uniform) by scrap sector and tier [Data, Mike Hopley's tables]. Each
difficulty is the one above shifted one sector back (Easy S1 = Normal S2; Hard S1 = Hard S2 =
Normal S1), so one table indexed by SS covers all three (checked cell by cell against the Easy /
Normal / Hard tables; unit test `scrap tables`):

| SS | Low | Medium | High |
|---|---|---|---|
| 0 | 7–10 | 12–19 | 19–23 |
| 1 | 10–14 | 16–27 | 27–32 |
| 2 | 13–18 | 21–35 | 35–41 |
| 3 | 16–23 | 26–42 | 42–51 |
| 4 | 19–27 | 31–50 | 50–60 |
| 5 | 22–31 | 36–58 | 58–69 |
| 6 | 25–35 | 40–66 | 66–79 |
| 7 | 28–39 | 45–74 | 74–88 |
| 8 | 31–44 | 50–81 | 81–97 |

The tier is the event's `<autoReward level>`; events always use the current (real) sector. Combat
victories run the encounter's `<destroyed>` / `<deadCrew>` events (their own reward levels, usually
destroyed mostly MED or LOW, crew killed MED or HIGH; `MEDIUM`, used by 4 events, is read as MED by the loader); when a ship event has none, the fallback is `standard` MED
(destroyed) / HIGH (crew killed). Surrender rewards come from the surrender event.

Resources by tier, the same on every difficulty and sector [Data]: fuel 1–3 / 2–4 / 3–6,
missiles 1–2 / 2–4 / 4–8, drone parts 1 / 1 / 1–2. Auto-reward types [Wiki "Rewards"]: `standard`
= T scrap + low amounts of 2 of the 3 resources + 3 % bonus item; `stuff` = T amounts of 2
resources + low scrap (T scrap if the 6 % bonus item rolls); `fuel` / `missiles` / `droneparts` =
that resource at T + T scrap; `scrap_only`, `fuel_only`; `weapon` / `drone` / `augment` = the item
+ T scrap.

## Enemy generation (`enemy_gen.cpp`)

The generator only looks at sector and difficulty, never at the player's ship [Analysis].

- Effective sector E = sector (Normal / Hard), sector − 1 (Easy) [Analysis]. Used for the level-cap
  interpolation, crew, optional-system chance and hull.
- Hull = blueprint hull − 1 + E [Wiki "Enemy Ships" ranges, formula ours]: Rebel Fighter
  (REBEL_SKINNY, 10) 10–17 and Rebel Elite 14–21 over sectors 1–8 on Normal, Easy 1 lower, as the
  wiki lists. Scouts are listed as 7–13 (we give 7–14): UNVERIFIED. Easy sector 1 Auto-Scouts: 5.
- Level cap per system [Analysis]: blueprint min (`power`) → max (`max`) interpolated over
  sectors 1..9 at E, `cap = min + (max − min)·(E − 1)/8` **rounded down** (E ≤ 1 → min), plus a
  random bonus 0..n (Easy: 0 in S1, 0–1 after; Normal / Hard: 0–1 in S1–2, 0–2 from S3), capped at
  the blueprint max; each system rolls its own bonus, all artillery shares one. Rounding
  UNVERIFIED; floor reproduces the Calculated FTL worked example (Rebel Fighter, Normal S4: shields
  4–6, engines 3–5, piloting 1–3) where rounding to nearest does not (piloting would be 2–3).
- Consequence [Derived]: a regular enemy (shields min 2) has at most 3 shield bars = 1 layer in
  sector 1 (and sector 2 on Normal / Hard, since the base cap is still 2), matching the wiki's
  "at most level 1 in Sector 1"; Rebel Elites (shields min 4) start at 2 layers. Easy sector 1:
  every system at its blueprint min.
- Systems start at the blueprint min. Then three budgets of power bars by sector and difficulty
  [Analysis; columns Easy / Normal / Hard, "already adjusted for easy sector delay" per the
  write-up's comments]. Indexed by the **real** sector.

  | Sector | Offensive | Defensive | General | Normal total |
  |---|---|---|---|---|
  | 1 | 1 / 1 / 1 | 1 / 2 / 2 | 1 / 1 / 2 | 4 |
  | 2 | 1 / 2 / 2 | 2 / 3 / 3 | 1 / 1 / 2 | 6 |
  | 3 | 2 / 3 / 3 | 3 / 4 / 4 | 1 / 1 / 2 | 8 |
  | 4 | 3 / 4 / 4 | 4 / 5 / 5 | 1 / 2 / 3 | 11 |
  | 5 | 4 / 5 / 5 | 5 / 6 / 6 | 2 / 2 / 3 | 13 |
  | 6 | 5 / 6 / 6 | 6 / 7 / 7 | 2 / 2 / 3 | 15 |
  | 7 | 6 / 7 / 7 | 7 / 8 / 8 | 2 / 3 / 4 | 18 |
  | 8 | 7 / 8 / 8 | 8 / 9 / 9 | 3 / 3 / 4 | 20 |

  Each bar goes to a random installed system of the budget's kind still below its rolled cap;
  offensive first, then defensive; leftovers of both roll into general (any system). Defensive =
  shields, engines, cloaking [Analysis]. Offensive = weapons, drone control, teleporter,
  artillery [Analysis, write-up comments; drone control makes it not purely offensive]. Hacking,
  mind control and every other system get general bars only. General bars left when every
  system is at its cap are lost.
- Optional systems (`start="false"`) [Analysis]: each installed with 20 % + 10 %·E (Normal), +10 %
  on Hard, −10 % on Easy (with the E delay: Easy S1 10 %), at its blueprint min level, and then
  eligible for budget bars. An optional weapons / drone control / teleporter (not artillery)
  takes 1 from the offensive budget; a shortfall (negative offensive budget) is carried into
  general like unspent bars [Analysis, write-up comments].
- Crew [Analysis] = floor(count + (max − count)·(E − 1)/8), at least the blueprint count; the
  blueprint max is never reached.
- Weapons / drones fill the system's power from the ship's lists (rarity ignored) [ours]. Rules
  [Analysis]: at weapons level 3+ the first weapon costs at least 2 power; if no listed weapon fits
  the system, a weapon override raises it (up to the blueprint max) to the cheapest one (when the
  original applies the override is UNVERIFIED); at drone level 4+ every drone costs less than the
  system's power. Drone parts at least 4 and at least twice the drones [Wiki].
- Replaced (Dec 2026): the earlier "Calculated FTL" window model started every system at
  `round(min + (max − min)·E/8) − 1` and added one random budget of half to all of the total. It
  ran a sector ahead of the write-up (Normal S2 Rebel Fighter up to 2 shield layers; S6 mean 3.9
  layers, now 2.7; S8 every system at its max).

Hard priority systems (enemy aims at these 1/4 of the time): powered shields, weapons, drones;
piloting / engines when the player's evasion is over 25 %; oxygen when the ship's average O2 is
under 50 %; teleporter while the player has boarders on the enemy; cloaking when charged; hacking
while the player's drone is attached; doors while there are intruders. (Not modelled: clone bay
queue, artillery about to fire, doors because of fires.)

## Not implemented / unknown
- Door strength by difficulty (breakable doors: docs/mechanics/crew.md, same on all difficulties).
- Easy: no anti-ship battery at the exit beacon (anti-ship batteries at overtaken beacons are not
  implemented).
- Score (×1 / ×1.25 / ×1.5) — there is no score screen yet.
- Rebel Fleet speed, store prices, events: the wiki documents no difference by difficulty.
