# Score, records and the stats screen

Sources: FTL wiki "Score" (formula and counting rules, confidence high), the game's own texts
(`data/text_misc.xml`: `gameover_*`, `stats_*`, `most_*`, `crew_*`, `*_heading`, `scorelist_*`, `new_high`),
the original's art (`img/scoreUI/*`, layout taken from the panel art), observed behaviour. Anything else is
our assumption and marked UNVERIFIED.

## Score (game::Run::score, Run::scoreOf)

`Score = floor((s + 10 b + 20 k) x D)`, D = 1 Easy, 1.25 Normal, 1.5 Hard (computed exactly in quarters).

- **s, scrap collected** (`RunStats::scrapCollected`): every gain that goes through `Run::collectScrap`
  (event rewards, `<item_modify>` scrap, fight rewards, duplicate-augment scrap), counted as the base amount
  before the Scrap Recovery Arm bonus and before the Repair Arm cut. Starting scrap and store sales do not
  count (sales do not go through collectScrap). Scrap losses do not subtract.
- **b, beacons explored** (`RunStats::beaconsExplored`):
  - the run's first beacon counts (start at 1);
  - every jump to a beacon that is not Rebel-controlled / overrun on arrival (`Run::overtaken`) counts,
    revisits included;
  - Last Stand: `Run::waitTurn` counts, except when the flagship is at / jumps to your beacon or you wait
    at the base with the flagship at or heading for it (wiki);
  - the start beacon of every later sector counts (UNVERIFIED: the wiki only names the first sector's);
  - waiting for rescue outside the Last Stand does not count (UNVERIFIED).
- **k, ships defeated** (`RunStats::shipsDefeated`): enemy hull or crew brought to zero in `Run::tickCombat`;
  surrenders and escapes do not count; none of the flagship's three phases count (wiki).
- **crew hired** (`RunStats::crewHired`, not part of the score): every `Run::hire` (events and stores).

All four are saved with the run (`stats` line, appended values; old saves read 0). Counting happens before
the arrival checkpoint, so a continued run does not count a beacon twice.

## Records (game::Profile, profile save)

Recorded once when a run ends (victory or defeat, `ShipViewer::recordRunEnd`), not for runs that used the
developer skip to sector 8.

- **Top scores**: 5 best runs (ship blueprint, ship name, score, sector, difficulty, victory, Advanced
  Edition content on; entries from before that choice read as on). Ties keep the older run ahead (UNVERIFIED).
- **Ship best**: 4 best runs per ship blueprint (each layout A / B / C has its own list).
- **Session records**: most ships defeated / beacons explored / scrap collected / crew hired in one run.
- **Crew records**: the best crewman (name, race, value) for each counter below, over all runs.
- Profile lines `top`, `best`, `records`, `crew_rec` (older profiles load with empty lists; older builds
  skip the new lines).

### Per-crew counters (game::Crew, saved with the crew)

| Record | Counted when | Confidence |
|---|---|---|
| Repairs | the crewman finishes repairing one system damage bar (the same event that gives Repair XP) | UNVERIFIED (breaches / hull / fires not counted) |
| Combat Kills | his blow kills a hostile crewman in melee (same event as the Combat XP; drones excluded) | UNVERIFIED |
| Piloted Evasions | an enemy shot is dodged while he mans the piloting console (also while cloaked) | UNVERIFIED |
| Jumps Survived | each FTL jump (beacon jump, sector jump) while alive aboard | UNVERIFIED (the run's first beacon is not a jump) |
| Skill Masteries Earned | one of his skills reaches level 2 through training (hired skills do not count; a clone that loses the level and earns it again counts again) | UNVERIFIED (may count level 1 too) |

The run keeps the best crewman per counter (`Run::crewBest`, updated at every checkpoint and at the end),
so crew who died earlier in the run still count.

## Game over / victory dialog (RunUi::drawGameOver)

`img/scoreUI/gameover_main` at 0.75 of the original size, centred. Title tab `gameover_title_gameover` /
`gameover_title_victory`; the text is the cause (`gameover_blowup`, `gameover_crew`, `gameover_fedbase`,
`gameover_win`); `gameover_score`; `new_high` when the run took the top place. Buttons STATS (raised),
RESTART (new run, same ship), HANGAR (ship choice), MAIN MENU, QUIT; after a victory there is no QUIT
(UNVERIFIED) and the dialog shows after the end credits. Pad: D-pad moves the yellow selection, X activates.

## Stats screen (ui::ScoreUi)

Left panel TOP SCORES / SHIP BEST, right panel STATS / ACHIEVEMENTS, CLOSE box under the right panel;
the original's art at 0.375 of the original 1280x720 layout. Achievements tab: the 21 general achievements
(no `<ship>`) in data order, 7 per group under `progression_heading`, `distance_heading`, `skill_heading`
(grouping UNVERIFIED but matches the data's order: sector/win/unlock/scrap/ships, the "no ..." runs, feats).
From the main menu (no run) the third block shows "Totals:" (ships defeated, scrap collected from the profile)
instead of "Session Stats:".

Pad: L / R switch the left tab, TRIANGLE the right tab; the last panel switched has the focus (yellow tab),
SQUARE moves the focus back to the left panel. Ship best: LEFT / RIGHT ship, UP / DOWN layout.
Achievements: D-pad moves the selection, a tooltip shows name and description. O / START close.
