# Runs, sector map, events, stores (M6)

Implementation: `src/game/run.cpp` (logic), `src/ui/run_ui.cpp` (screens), `src/main.cpp` (combat hookup).
Event semantics follow the XML (docs/formats/events.md); everything else is **UNVERIFIED** and tuned by feel.

| Rule | Value / behaviour |
|---|---|
| Start | 16 fuel, 10 scrap, ship blueprint missiles/drone parts; sector 1 = CIVILIAN_SECTOR |
| Map | 6×4 grid, 3 random cells removed (~21 beacons), jittered; links between beacons closer than 1.65 cells (max 5 links), then joined until connected. Start = leftmost, exit = rightmost |
| Beacon events | sector description counts (`min..max`) shuffled over beacons; rest = `NOTHING`; exit = `FINISH_BEACON` (`_NEBULA` in nebula sectors); `unique` events at most once per run |
| Jump | 1 fuel, only along links (`FTL_JUMPER`: docs/mechanics/augments.md). Revisiting a beacon: empty (store stays) |
| Rebel fleet | starts 3 jumps left of the map (its edge enters the map on the 3rd jump; players report "the fleet appears after your 3rd jump"; UNVERIFIED exactly), advances 1/7.5 of the map width per jump (jumping into a nebula beacon: ½ of that, ⅘ in a nebula sector; FTL wiki, exact numbers UNVERIFIED), `modifyPursuit` ±1 step. Beacons behind the front are overtaken; the front is the arc drawn on the map (apex at the fleet position at mid-height, radius 1.45 × the map view height, bending back toward the top and bottom), the same curve for the drawing and the rule (`Run::frontX`; shape matched to the original's art, UNVERIFIED; it was a straight vertical line before, which disagreed with the drawing by up to ~14 px at the edges): arriving there starts a fight with an elite rebel (`LONG_FLEET`). The map shows the next-jump position as a fainter band up to a dashed "WARNING" line with arrows (for the selected beacon), and rings beacons that will be overtaken. Our own text: the original hardcodes this |
| Out of fuel | Star map □ (△ on a non-exit store beacon): distress call → +1–3 fuel, fleet advances one step |
| Quests | `<quest>` goes on a random beacon that is free (`Run::questBeacon`): not the current beacon, visited, exit, store, quest, Federation base, nor in a nebula, **not overtaken** (behind the fleet arc or captured by the Rebels), and **to the right of the ship** (x > current x). Source: FTL wiki "Beacons", "Quest (marker) beacon": placed in the current sector "usually a couple jumps from your current position"; overwrites the beacon's event unless it is a store, exit or other quest marker; no quest in a nebula area ("only nebula area to the right of the player ship or no suitable beacons" → next sector); none free → "Added a quest marker to the next sector!" (appears whichever sector is chosen); in sector 7 it is cancelled (no quests in sector 8). Pending quests are retried at each sector start with the same filter (fleet is far back then, so only nebula/store/exit/start exclude beacons), dropped in the Last Stand. Confidence: the free-beacon list from the wiki is medium; "not overtaken" and "not visited / Federation base" are not stated by the wiki, they are our reading (a quest on a beacon the Rebels hold would be replaced by the fleet event, per wiki "Rebel Fleet": "overwrites the previous event"), UNVERIFIED. Before: only visited/exit/store/quest/base were excluded, so quests could land on overtaken (and nebula, and left-of-ship) beacons |
| Next sector | at the exit beacon, star map △: choose among 2 sectors from CIVILIAN / OVERRIDE_HOSTILE / NEBULA types (respecting `minSector`, `unique`); sector 8 = FINAL (docs/mechanics/flagship.md). Choosing a sector clears event power limits and enemy status |
| Map knowledge | STORE / DISTRESS tags show only on beacons visited, one link from a visited beacon, or after `<reveal_map/>`; QUEST, EXIT, FED BASE and FLAGSHIP always show. QUEST and DISTRESS go away once the beacon is visited (the quest event plays on arrival; observed in FTL). Wiki "Beacons": distress beacons and stores are marked within 1 jump; a distress tag comes from the beacon event's `<distressBeacon/>` (set at sector generation) |
| `<reveal_map/>` | reveals the rest of the current sector (saved: `map_revealed`). UNVERIFIED |
| `<secretSector/>` | when the dialog ends, jump to the `CRYSTAL_HOME` sector as the next sector (sector +1); power limits and enemy status cleared. Ignored from sector 7 on (UNVERIFIED) |
| Choice preview, upgrades | only the amount that can be applied (system installed and below its cap; reactor cap 25); nothing if 0 |
| Rewards (`autoReward`) | scrap base LOW 10 / MED 20 / HIGH 30 × (1 + 0.2·(sector−1)) × 0.8–1.2; standard adds 1–3 fuel / 1–2 missiles / 1–2 drone parts half the time; see run.cpp for other types |
| Fights from events | encounter ship from `auto_blueprint` (list resolved), loadout from `generateEnemy(sector)`; destroyed / dead crew → the encounter's events (fallback MED / HIGH standard reward) |
| Surrender | if `surrender chance` rolls, offered once when enemy hull ≤ random(min..max); dialog pauses the fight; accepting (`ship hostile="false"`) ends it |
| Escape | `escape chance` → when hull ≤ random(min..max) the enemy charges its FTL (≈40 s at engines 1); `escape timer` → that charge takes this many seconds instead (still needs engines + a manned helm), it is **not** a delay from the start of the fight (Subset forum "Ship Escape & Surrender Chance/Min/Max/Timer Values": a Mantis ship with `timer="5"` escapes quickly once it starts; reading the timer as a start delay made Mantis ships flee from the first seconds); success → `gotaway`. UNVERIFIED |
| Player FTL | charges only in fights: ~40 s at engines 1, +25 % per extra engine bar, needs a pilot (or pilot level ≥ 2); L+R+✕ when ready opens the map to jump away |
| Store | fuel 3, missile 6, drone part 8, hull 2 (+1 per 3 sectors) per point; 3 weapons, 2 drones, 1 augment, 2 crew picked by rarity; prices = blueprint `cost` |
| Store systems | one system the player ship's blueprint has a room for but not installed (`<system start="false">`; room not taken by another system; never artillery), price = systemBlueprint `<cost>`, installed at level 1. How many a store offers is UNVERIFIED |
| Medbay / clone bay | they share a room: buying one replaces the other (game text `confirm_buy_clonebay` / `new_system_medbay`); the store label says "(replaces Medbay)" / "(replaces Clone Bay)". The new system starts at level 1 and the old one is not refunded (UNVERIFIED) |
| Selling | at a store: equipped weapons and drones, augments and cargo items, each for half the blueprint `cost` (rounded down) (public wiki). A sold drone is depowered first; drone parts spent on it are not returned (UNVERIFIED). Selling `ENERGY_SHIELD` removes the Zoltan shield. List order: stock, weapons, drones, augments, cargo |
| Items | weapons/drones go into a free slot, else cargo (max 4, `kCargoMax`). Cargo full: a reward is sold for half its cost ("(cargo full, sold {SCRAP}+N)"), a store purchase is refused ("Cargo is full."), equipped weapons / drones can't be moved to cargo. Cap and handling UNVERIFIED. Augments max 3 (looting a 4th asks which one to leave behind, no scrap; owned non-stackables pay 25: docs/mechanics/augments.md) |
| Event damage | hull ± amount; `system` random/name damages that many bars; `effect` fire/breach in a random room |
| Boarders | intruders spawn in a random system room and fight / sabotage (combat rules) |
| Status | `<status target="player">`: limit = cap power at amount, divide = capacity/amount, loss = capacity−amount, clear = remove; lasts until the next jump or sector change. `target="enemy"`: applied when the enemy ship loads |
| Not yet | event `fleet` art, ship `crew` / `weaponOverride` (docs/formats/events.md) |

Autoplay (`FTLPSP_AUTOPLAY=1` / Developer menu) also drives runs: first choice in every dialog, buys fuel/repairs
when low, jumps toward the exit preferring unvisited beacons, takes the first sector offered.

## Intruders persist; fleeing from the sector exit

- Event `<boarders>` and `class="traitor"` crew are real hostile crew on the player ship. They stay aboard through jumps and
  new fights until killed (only corpses are removed at a fight start). Previously `Ship::resetForCombat` erased living
  hostiles, so boarders from an event that also started a fight (or any next fight) vanished.
- At the sector exit beacon in combat with the FTL drive charged, the map's TRIANGLE ("Next sector") ends the fight and opens
  the sector select (`Run::fleeNextSector`). No fuel is charged, as from the normal exit. UNVERIFIED against the original.
