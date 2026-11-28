# Runs, sector map, events, stores (M6)

Implementation: `src/game/run.cpp` (logic), `src/ui/run_ui.cpp` (screens), `src/main.cpp` (combat hookup).
Event semantics follow the XML (docs/formats/events.md); everything else is **UNVERIFIED** and tuned by feel.

| Rule | Value / behaviour |
|---|---|
| Start | 16 fuel, 10 scrap, ship blueprint missiles/drone parts; sector 1 = CIVILIAN_SECTOR |
| Map | 6×4 grid, 3 random cells removed (~21 beacons), jittered; links between beacons closer than 1.65 cells (max 5 links), then joined until connected. Start = leftmost, exit = rightmost |
| Beacon events | sector description counts (`min..max`) shuffled over beacons; rest = `NOTHING`; exit = `FINISH_BEACON` (`_NEBULA` in nebula sectors); `unique` events at most once per run |
| Jump | 1 fuel, only along links. Revisiting a beacon: empty (store stays) |
| Rebel fleet | starts left of the map, advances 1/7.5 of the map width per jump (jumping into a nebula beacon: ½ of that, ⅘ in a nebula sector; FTL wiki, exact numbers UNVERIFIED), `modifyPursuit` ±1 step. Beacons left of the line are overtaken: arriving there starts a fight with an elite rebel (`LONG_FLEET`). The map shows the next-jump position as a fainter band up to a dashed "WARNING" line with arrows (for the selected beacon), and rings beacons that will be overtaken. Our own text: the original hardcodes this |
| Out of fuel | Star map □: distress call → +1–3 fuel, fleet advances one step |
| Next sector | at the exit beacon, star map △: choose among 2 sectors from CIVILIAN / OVERRIDE_HOSTILE / NEBULA types (respecting `minSector`, `unique`); sector 8 = FINAL (boss: M9) |
| Rewards (`autoReward`) | scrap base LOW 10 / MED 20 / HIGH 30 × (1 + 0.2·(sector−1)) × 0.8–1.2; standard adds 1–3 fuel / 1–2 missiles / 1–2 drone parts half the time; see run.cpp for other types |
| Fights from events | encounter ship from `auto_blueprint` (list resolved), loadout from `generateEnemy(sector)`; destroyed / dead crew → the encounter's events (fallback MED / HIGH standard reward) |
| Surrender | if `surrender chance` rolls, offered once when enemy hull ≤ random(min..max); dialog pauses the fight; accepting (`ship hostile="false"`) ends it |
| Escape | `escape chance` → when hull ≤ random(min..max) the enemy charges its FTL (≈40 s at engines 1); `escape timer` → after that many seconds; success → `gotaway` |
| Player FTL | charges only in fights: ~40 s at engines 1, +25 % per extra engine bar, needs a pilot (or pilot level ≥ 2); L+R+✕ when ready opens the map to jump away |
| Store | fuel 3, missile 6, drone part 8, hull 2 (+1 per 3 sectors) per point; 3 weapons, 2 drones, 1 augment, 2 crew picked by rarity; prices = blueprint `cost`; sell weapons for half |
| Items | weapons/drones go into a free slot, else cargo (cargo UI: M7); augments max 3 (extra sold for half) |
| Event damage | hull ± amount; `system` random/name damages that many bars; `effect` fire/breach in a random room |
| Boarders | intruders spawn in a random system room and fight / sabotage (combat rules) |
| Status | `<status target="player">`: limit = cap power at amount, divide = capacity/amount, loss = capacity−amount, clear = remove; lasts until the next jump. Enemy-side statuses ignored (TODO) |
| Not yet | enemy-side `status`, nebula/sensor effects, `reveal_map`/sensors (map always fully visible), unlocks (M7), cargo UI (M7), upgrades menu (M7), save/continue (M7), boss (M9) |

Autoplay (`FTLPSP_AUTOPLAY=1` / Developer menu) also drives runs: first choice in every dialog, buys fuel/repairs
when low, jumps toward the exit preferring unvisited beacons, takes the first sector offered.
