# Augments

## Run augments

Implemented in `src/game/run.cpp` (map tags and selection in `src/ui/run_ui.cpp`); tests in
`tests/test_run_fixes.cpp`. Sources: game text `aug_*_desc`, augBlueprint `<value>`, public FTL wiki
"Augmentations".

| Augment | Behaviour |
|---|---|
| `SCRAP_COLLECTOR` | +`<value>` (10 %) scrap per copy on every pickup: `autoReward` and positive `item_modify` (surrender, trades). Copies add up; result rounded down (wiki). Store sales don't count (wiki); the automatic half-price sale of a reward with no free slot doesn't either (UNVERIFIED). Event previews show the base amount (wiki: the pop-up does) |
| `REPAIR_ARM` | each pickup repairs 2 hull and takes `<value>` (15 %) less scrap; neither happens at full hull (wiki). Percentages add with Scrap Recovery Arms before rounding down (UNVERIFIED). An event with both `item_modify` scrap and `autoReward` counts as two pickups (UNVERIFIED) |
| `FTL_JUMPER` | also jump (and flee a fight) to any visited beacon, including overtaken ones (wiki). Costs 1 fuel and one fleet step like any jump (UNVERIFIED). The map rings those that are not linked |
| `FLEET_DISTRACTION` | at sector generation the fleet starts `<value>` (1) normal jumps further back; none in the Last Stand (wiki). Gaining it mid-sector acts from the next sector |
| `ADV_SCANNERS` | beacons linked to any visited beacon show `SHIP` and the hazard (`ASTEROIDS`, `SUN`, `PULSAR`, `ION STORM`, `ASB`) above them; works retroactively and is lost with the augment (wiki). `SHIP` = the arrival event loads a ship (hostile or not); ships and hazards from later choices are not shown (wiki). Not on visited (ship) or overtaken beacons; showing `ASB`, and `<reveal_map/>` not adding these tags, are UNVERIFIED |
| `STASIS_POD` | no code: given by `<augment>` (dense asteroid distress call), opens the `req="STASIS_POD"` choice in `ZOLTAN_CREW_STUDY`, which removes it and gives a Crystal crew member |

Duplicates (`<stackable>false</stackable>`; every augment in the data has the tag, a missing one counts as
stackable, UNVERIFIED): looting one you already own gives 25 scrap whatever its cost, with or without a free
slot (FTL wiki "Augmentations"); `SCRAP_COLLECTOR` / `REPAIR_ARM` apply to it like any pickup (UNVERIFIED).
Stores still list it, greyed out, and refuse the purchase; augments are also greyed out with all 3 slots full
(wiki). Random augment rewards can roll an owned one (the wiki describes no re-roll).

Looting with all 3 slots full (wiki: choose one augment to leave behind, no scrap): when the dialog is about
to close, a "Discard ..." dialog offers the new augment (first, the default) and the 3 installed ones; then the
dialog's outcome (store, fight, map) follows. One dialog per augment; a slot freed meanwhile takes it without
asking. The original lets you keep deciding until the next FTL jump; asking at once is our simplification.
No checkpoint is written while it is pending, so quitting there replays the beacon.

## Combat / ship augments

Implemented in `src/game/ship_state.cpp` and `src/game/battle.cpp`. Numbers are the augBlueprint `<value>`,
with the code fallback (`Ship::augValue` / `augRoll`) in brackets; "no value" = on/off in code. Copies don't
stack. **All UNVERIFIED** except where the wiki is cited.

| Augment | Behaviour |
|---|---|
| `ROCK_ARMOR` | 0.15 [0.15] chance a hit does no hull damage; systems still take it |
| `SYSTEM_CASING` | 0.15 [0.15] chance a hit does no system damage |
| `ION_ARMOR` | 0.50 [0.5] chance to negate a hit's ion, also the shield ion of a shield pop. Against a Zoltan shield (hits, pulsar) the chance adds per copy, 2 = immune (wiki "Zoltan Shield"; docs/mechanics/combat.md, Defenses) |
| `AUTO_COOLDOWN` | weapon charge ×(1 + 0.10 [0.10]); not artillery |
| `SHIELD_RECHARGE` | shield recharge ×(1 + 0.15 [0.15]) |
| `FTL_BOOSTER` | FTL charge ×(1 + 0.25 [0.25]) |
| `FTL_JAMMER` | the other ship's FTL charges 2 [2] times slower; set in `Battle::start`, works either way round |
| `BATTERY_BOOSTER` | battery recharge time halved (no value read) |
| `O2_MASKS` | own crew take (1 − 0.5 [0.5]) × suffocation damage |
| `NANO_MEDBAY` | own crew (not drones) outside a powered medbay heal at the level-1 medbay rate × 0.25 [0.25] = 1.6 hp/s (wiki "Augmentations", "Medbay") |
| `SLUG_GEL` | every breach repairs itself at 1 − 0.25 [0.25] = 75 % of one crewman's rate (wiki "Augmentations"; reading the XML value as the slowdown is our inference) |
| `FIRE_EXTINGUISHERS` | every burning tile is fought at a Crystal crewman's rate, 8 fire health/s (wiki "Augmentations", "Fires"; no value read; docs/mechanics/fire.md) |
| `CREW_STIMS` | own crew move speed ×(1 + 0.25 [0.25]) |
| `EXPLOSIVE_REPLICATOR` | 0.5 [0.5] chance a missile weapon's shot costs no missile; still needs the missiles in stock |
| `DEFENSE_SCRAMBLER` | the other side's defense drones (anti-drone too) do nothing (no value) |
| `HACKING_STUN` | a hack pulse stuns everyone in the room (not drones) for the pulse duration (no value) |
| `TELEPORT_HEAL` | teleported crew are fully healed, on send and on recall (no value read) |
| `BACKUP_DNA` | an unpowered or hacked clone bay doesn't erase queued clones (no value) |
| `WEAPON_PREIGNITE` | powered weapons start each fight charged; charge weapons with 1 stored shot (wiki) (no value) |
| `DRONE_RECOVERY` | a jump refunds the drone part of every deployed drone (docs/mechanics/combat.md, Drones) (no value) |
| `CRYSTAL_SHARDS` | per weapon hit or beam room that damages the hull, 0.1 [0.1] chance to fire a shard at a random enemy room: 1 damage, sp 10, can't be dodged (wiki), defense drones can shoot it; damage 1 (wiki "Augmentations", ftl.fandom.com (web.archive.org copy); also 10 % breach) |
| `CLOAK_FIRE` | removes the cloak-fire penalty: 1 s per cloak power level per non-beam weapon fired = 20 % of a full cloak (`kCloakFirePenalty`; wiki "Cloaking"; docs/mechanics/combat.md). `<value>` unused |
| `DRONE_SPEED` | internal repair / anti-personnel drones walk to their target room at crew walking speed (from the drone bay or their last room; UNVERIFIED speed, no `<speed>` in their blueprints) — ×(1 + value 0.25) with the augment |
| `ENERGY_SHIELD` | docs/mechanics/combat.md, Defenses |
| `ZOLTAN_BYPASS` | crew teleport, bombs and mind control work through a Zoltan shield (docs/mechanics/combat.md, Defenses and Mind control) |
| `LIFE_SCANNER` | docs/mechanics/sensors.md |

Commented-out blueprints in `blueprints.xml` (`HULL_ARMOR`, `ADV_HULL_ARMOR`, `FLIGHT_SUITS`, `SHIP_SEALING`,
...) are not loaded.
