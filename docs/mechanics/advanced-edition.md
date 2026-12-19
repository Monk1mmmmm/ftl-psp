# Advanced Edition content on / off

Chosen in the hangar (Advanced Edition: DISABLED / ENABLED, under START), remembered in `settings.ini`
(`advanced`), saved with the run (`advanced` key; saves from before the choice load as ENABLED). The pause
menu's "AE Content" box shows the run's setting. Test hook: `FTLPSP_ADVANCED=0|1` overrides the setting for
new runs.

Sources: the game's own data files (how the AE files are organised, below); the game's text
(`hangar_advanced_warning` "ENABLE ADVANCED EDITION CONTENT TO ACCESS", shown over AE-only ships, and the
`advanced_on/off_*` button texts); FTL wiki "FTL: Advanced Edition" ("Updates to balance and to preexisting
content are still applied even if Advanced Edition content is disabled"; some events only appear with it on);
Steam discussion "What is restricted other than layout c for advance edition?" (app 212680): Lanius and Type C
ships need it, wins with it off don't unlock Type C, the Crystal Cruiser and the other classic ships work in
both modes.

## How the AE files add content [Data]

- New things: `dlcBlueprints.xml` (Lanius ships and crew `anaerobic`, the systems `clonebay`, `hacking`, `mind`,
  `battery`, 19 weapons, 7 drones, 11 augments), `dlcEvents.xml`, `dlcEvents_anaerobic.xml`, and the Type C
  player ships plus the `_DLC` enemy variants in `dlcBlueprintsOverwrite.xml`.
- Swaps: a list or event `X` has an AE version `OVERRIDE_X` (`dlcBlueprintsOverwrite.xml`: `OVERRIDE_WEAPONS_REBEL`,
  `OVERRIDE_SHIPS_PIRATE`, ...; `dlcEventsOverwrite.xml`: `OVERRIDE_HOSTILE1`, `OVERRIDE_ITEMS`,
  `OVERRIDE_FEDERATION_BASE_ASSIST`, ...; `sector_data.xml`: `OVERRIDE_HOSTILE`, "USE ME FOR EXPANDED CONTENT").
  Every `OVERRIDE_X` is `X` plus / minus AE entries (e.g. `OVERRIDE_HOSTILE1` = `HOSTILE1` without `AUTO_BAIT`,
  with the two pulsar events; `OVERRIDE_SHIPS_REBEL` adds `REBEL_FAT_DLC` / `REBEL_SKINNY_DLC`), and nothing
  refers to `OVERRIDE_` names directly, so the game must pick `OVERRIDE_X` when asked for `X`.
- The flagship: `bosses.xml` `BOSS_n_<EASY|NORMAL|HARD>_DLC` (adds the hacking system) next to `BOSS_n_<...>`.

## Implemented

| Rule | AE on | AE off | Code |
|---|---|---|---|
| Blueprint lists (enemy ships, enemy weapons / drones, event item lists) | `OVERRIDE_X` for `X` where defined | `X` | `Blueprints::list` |
| Events and event lists, also inside lists and choices | `OVERRIDE_X` for `X` where defined | `X` | `EventDb::resolve` |
| Sector types | `OVERRIDE_HOSTILE` (adds the Lanius sector) | `HOSTILE` | `EventDb::sectorType` |
| Random rewards, store weapons / drones / augments | all | only names the base files define | `Blueprints::loot*` |
| Store systems | all | no clone bay, hacking, mind control, backup battery | `Run::canInstall` |
| Random crew (stores, events, boarders, enemy crew) | Lanius included | no Lanius | `kRaces` in `run.cpp`, `enemy_gen.cpp` |
| Flagship | `BOSS_n_<diff>_DLC` | `BOSS_n_<diff>` | `Run::startBoss` |
| Hangar | all unlocked ships | Lanius and Type C: dark silhouette, the AE warning, START refused | `Hangar::aeBlocked` |
| Type C unlock (sector 8 with Type B) | counts | doesn't count | `Profile::reachedSector` |
| Score lists | "Advanced" tag | no tag | `ScoreEntry::advanced` |

"AE-only name" = defined in `dlcBlueprints.xml` / `dlcBlueprintsOverwrite.xml` and in no base file
(`blueprints.xml`, `autoBlueprints.xml`, `bosses.xml`; `dlcPirateBlueprints.xml` holds pirate ships the base
lists use too, so it counts as base). Everything else (base events, balance changes in the shared files, AE
engine rules such as the beam / drone fixes) applies in both modes, as the wiki says.

Real data (`ftl.dat` 1.6.x, a script resolving every sector's events 300 times): AE off meets no AE ship,
weapon, drone, augment, pulsar or PDS and has no Lanius sector; loot 25 weapons / 9 drones / 12 augments
(AE on: 37 / 14 / 23).

## UNVERIFIED

- That `OVERRIDE_X` replaces `X` everywhere (lists, events, sector types) rather than only where the original
  looks it up; inferred from the files (above), not observed one by one.
- Whether the original also leaves out the AE systems from stores / random crew with AE off (follows from the
  blueprints being AE-only; not checked in the original).
- The original may still give AE items named directly in a base event; none of the 1.6 base events does.
- Before this change the port played AE on without the `OVERRIDE_` swaps (only the Lanius sector and the
  `_DLC` flagship), so AE-on runs now also meet the AE enemy variants, weapons and events.
