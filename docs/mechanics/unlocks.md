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
| Type C | reach sector 8 with Type B with Advanced Edition content on (runs with it off don't count; docs/mechanics/advanced-edition.md). Lanius and Crystal have no C |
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
| Asphyxiation | crewed (non-automated) enemy that has an oxygen system: average room oxygen < 5 % during a fight. Source: achievement text ("Empty the oxygen (net level less than 5 percent) of a non-automated, hostile enemy ship"); dev forum post: O2 level only, crew need not die; FTL Multiverse wiki: "the enemy has to have had a Life Support system". Airless ships (no oxygen system: AUTO_*, Lanius) never count. Crew race / cause of death not checked |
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

| Astronomically Low Odds | 5 non-bomb shots in a row not evaded (shield hits count: wiki tip) while engines are powered to the ship's max level; streak restarts each fight (UNVERIFIED) |
| Boarding drone | one deployed boarding drone is attacking 4 enemy crew as they die (wiki: the drone needs the killing hit, a new drone starts over). Attacking at death = killing hit, UNVERIFIED; the wiki's "only the first drone sent" quirk is not copied |
| Slice and Dice | every enemy room damaged by our beams (weapon, artillery, drone) within 5 s; shield-blocked hits don't count (drone beams UNVERIFIED) |
| Rock: Is it warm in here? | an own crew member (or mind-controlled enemy: wiki) is attacking an enemy who dies standing still on a burning tile (wiki; tile, not room: UNVERIFIED) |
| Rock: Ancestry | being in sector `CRYSTAL_HOME` |
| Slug: Disintegration Ray | one `BEAM_BIO` shot kills 3 enemy crew (crew drones excluded and the wiki's own-boarders exploit not copied, UNVERIFIED) |
| Lanius: Advanced Mastery | hacking pulse, mind control and battery active at the same moment (wiki: an attached drone is not enough) |
| They never saw it coming | Pre-Igniter fitted at fight start; enemy destroyed; we fired, no weapon / artillery gun started a second volley (wiki: "no weapon can be fired twice"); no enemy weapon or artillery shot. Drones and asteroids may help (wiki); enemy drone shots not counted as "a shot" (UNVERIFIED) |
| Crystal: Sweet Revenge | a Vengeance shard does the destroying hit (wiki). The wiki's "shard causes an accepted surrender" case is not counted |
| Crystal: No Escape | 4 enemy crew / crew drones, not mind-controlled (wiki), in one room on either ship sealed by our Crystal's power (checked while it holds) or our lockdown bomb (counted as it lands) |
| Slug: We're in Position! | in a fight, player sensor level 0 (none, unpowered, destroyed, hacked, nebula) and every enemy room visible through own crew / Slug adjacency; telepathy's lifeform dots alone don't count (UNVERIFIED) |

Not detected yet:

| Achievement | Blocked by |
|---|---|
| Lanius: They Should Really Have Spacesuits | commented out in `achievements.xml`: cut from the game, never loaded |

Ship-specific achievements only count with that ship family (any layout).
