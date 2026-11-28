# Unlocks and achievements (M7)

Code: `game/profile.{h,cpp}` (rules, persistence), `game/achievements.{h,cpp}` (detection),
`data/achievements.{h,cpp}` (achievements.xml + texts). Stored in `profile.sav` (docs/formats/save.md).

## Ship unlocks

Sources: the game's hint texts (`ship_PLAYER_SHIP_*_unlock`, `text_misc.xml`) and the rules confirmed by
the user from the wiki.

| Layout | Rule |
|---|---|
| Kestrel A | always |
| Engi A | reach sector 5 with any Kestrel layout |
| Type A (others) | quest event `<unlockShip id>`: 1 Stealth, 2 Mantis, 4 Federation, 5 Slug, 6 Rock, 7 Zoltan, 8 Crystal; or beat the Flagship with any layout of the previous ship of the chain Kestrel > Engi > Federation > Zoltan > Mantis > Slug > Rock > Stealth |
| Lanius A | 4 ships unlocked besides the Kestrel (game text: "Unlock 4 ships in addition to the Kestrel Cruiser") |
| Crystal A | quest (secret sector, not implemented yet), or Flagship wins with A and B of every other ship except the Lanius |
| Type B | 2 of the ship's 3 achievements |
| Type C | reach sector 8 with Type B (Advanced Edition content is always on). Lanius and Crystal have no C |
| "Your Own Fleet" | all Type A unlocked |

Flagship wins are recorded per layout (`win` lines) once the final battle exists (M9); until then the
chain / Crystal rules only run in tests. Difficulty is not modelled: `multiDifficulty` is ignored.

## Achievement detection

Detected (checks every frame or every 0.25 s; "fight" = from enemy load to its result):

| Achievement | How |
|---|---|
| Sector 5 / 8 | on reaching the sector |
| No upgrades, Pacifist, No store repair (sector 5) | run flags: system/reactor bought with scrap; any own weapon shot, combat/boarding drone deployed, teleport; store repair |
| No missiles, No drones, No buying, No deaths (sector 8) | run flags: missile/bomb weapon shot; any drone deployed; any store purchase except repair; own crew count dropped |
| 10,000 scrap, 1000 ships | lifetime counters (scrap gains only; enemy destroyed or crew killed) |
| Burning | every tile of the enemy on fire at once |
| Asphyxiation | crewed enemy's average room oxygen < 5 % |
| Trustworthy Auto-Pilot | enemy defeated while all own crew are aboard it |
| Kestrel: 6 races, 11 systems (incl. subsystems), 1 HP → full hull | polled |
| Zoltan: shield never broken in a won fight; 29 power in systems (subsystems: working bars); sector 5 without reactor upgrade | |
| Stealth: kill a full-hull ship during one cloak; avoid 9 damage (missed shots' damage) during one cloak; sector 8 without jumping to a nebula / hazard beacon | |
| Engi: 3 drones at once; win with no weapon shots and a combat drone out; 4 enemy systems ioned | |
| Rock: win vs a defence drone with only missile shots | |
| Mantis: kill the crew of 20 ships by sector 6; 5 enemy crew killed in a fight without hull damage / crew loss; last enemy killed by the last own crew member on their ship | |
| Slug: 30 nebula jumps before sector 8 | |
| Federation: 4 blue choices by sector 5; sector 5 without weapons upgrade; win using only Artillery shots without hull damage | |
| Crystal: destroy 10 Rock ships | enemy blueprint name contains ROCK |
| Lanius: 600 scrap; sector 8 with average O2 never above 20 % after the first jump | |

Not detected yet (need systems or data we don't have): Federation Victory (Flagship, M9), Astronomically
Low Odds, They never saw it coming (Pre-Igniter), Boarding drone kills, Slice and Dice, Rock: kill a burning
enemy / secret sector, Slug: vision without sensors / Anti-Bio triple kill, Crystal: Vengeance shard /
lockdown, Lanius: Hacking + Mind Control + Battery (mind control missing).

Ship-specific achievements only count with that ship family (any layout).
