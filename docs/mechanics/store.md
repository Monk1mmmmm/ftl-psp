# Stores

Code: `game::Run::genStore` / `buy` / `sell*` (src/game/run.cpp), UI `src/ui/store_ui.cpp`.
Tests: `testStore`, `testStoreGen` (tests/test_run_fixes.cpp).

Sources:
- **W** = FTL wiki, "Stores" (and "Systems" for the system limit).
- **M** = Mike Hopley, store statistics (https://mikehopley.github.io/ftl-stores/), counts from many stores.
- **D** = the game's data files (blueprint `<cost>`, `<rarity>`, `<tip>`; store texts in text_misc.xml).
- The xftl "doc/stores" notes (listed in docs/CREDITS.md) were not read for this version: the fetch
  was blocked in the session that wrote this. Check them before tuning the UNVERIFIED rules below.

## Contents

| Rule | Value | Source | Confidence |
|---|---|---|---|
| Fuel | stock 3-7, 3 scrap each | W, M | medium (range from M) |
| Missiles | stock 2-6, 6 scrap each | W, M | medium |
| Drone parts | stock 2-4, 8 scrap each | W, M | medium |
| Stock | one unit per purchase; the box shows "x N" left, empty = sold out | W | high |
| Uniform pick inside the stock range | | | UNVERIFIED |
| Hull repair | unlimited; 2 scrap per point in sectors 1-3, 3 in 4-6, 4 in 7-8 | W | high |
| FIX 1 / FIX ALL | FIX ALL price = per point x missing hull | W, D (`repair_all_*` texts) | high |
| FIX ALL short of scrap | repairs as many points as you can pay for | | UNVERIFIED (our choice) |
| Sections | 2 (35 %), 3 (28 %), 4 (37 %); a 2-section store has one page | M | high (observed rates) |
| Section content | 3 items of one category: Systems, Weapons, Drones, Augmentations, Crew; no category twice | W, M | high |
| First section | Systems with 50 % when the ship has fewer than 11 systems + subsystems | W | medium |
| Other sections | drawn uniformly from the remaining categories | model | UNVERIFIED; reproduces M's rates: systems ~80 % (M 80), others ~55 % (M: weapons 60, crew 57, augments 51, drones 48) |
| A category with no data (no loot weapons etc.) | skipped, takes no section | | ours |
| Duplicates | none for weapons / drones / augments / systems in one store; crew races may repeat | W | high |
| Item pick | weighted by blueprint `<rarity>` like rewards (rarity 1 always, 5 one time in two, 0 never) | D | UNVERIFIED weights |
| Item prices | blueprint `<cost>` (weapons, drones, augments, crew) | D, W | high |
| Crew race | uniform over human, engi, mantis, rock, zoltan, slug, lanius (no crystal) | | UNVERIFIED odds |
| Crew offers | rolled when the store is made: name, sex and skills (`Run::rollHire`, docs/mechanics/crew.md); the hire gets exactly what the card shows | W | medium |
| Systems | up to 3 systems the ship has a room for and has not installed, at systemBlueprint `<cost>` | W, D | high |
| Guaranteed systems | Shields if missing; a medical system (medbay or clone bay, 50/50) if the ship has neither; Drone Control when the store also sells drones | W | medium |
| Rest of the systems section | uniform among the remaining candidates | | UNVERIFIED |
| Medbay / clone bay | share a room: buying one replaces the other | W | high |
| Drone Control | comes with a free drone (game text `free_drone`): System Repair, Combat I or Defense I; the drone goes to a drone slot, else cargo, else it is lost | W, D | high (that it does) |
| Drone Control price | 60 + half the drone's cost (= 75 with the repair drone, 85 with Combat I / Defense I, the wiki's prices) | W | formula UNVERIFIED, values match W |
| Which drone | uniform among the three | | UNVERIFIED |
| System limit | 8 main systems (pilot, sensors, doors, battery don't count); a system over the limit is shown dimmed with the game's `sys_full` text | W ("Systems") | UNVERIFIED |
| Systems the ship has no room for | not offered (the generator only offers installable ones); one that loses its room after the store was made is shown dimmed "no room" | | UNVERIFIED |
| Augments you can't buy | owned non-stackable or 3 slots full: shown dimmed with `have_augment` / `max_augments` | W, D | high |
| Weapon / drone with no slot | goes to cargo; refused when cargo is full (`max_weapons` / `max_drones`) | D | high |
| Drone without Drone Control | no drone slot is usable: bought / found drones go to cargo (sold from there); drones already held without the system stay listed in the SELL tab | user-reported | high (user) |

## Selling

Half the blueprint cost (weapons, drones, augments, cargo), at a store only (W). Sold with a single X, as the
original sells on drop with no confirmation.

## Persistence

The stock is generated on the first visit and kept per beacon (`Beacon::stock`), including the sections,
the stock counts, the Drone Control drone and the rolled crew. Saved per item as
`stock kind name label price soldOut slot count bonus hireName female skill x6`. Saves from before this
format (5 fields) load, but that stock is dropped and the store is generated again on the next visit.

## UI (PSP pad)

BUY page 1, BUY page 2 (only with 3-4 sections) and SELL, switched with L / R (wrapping). D-pad moves the
selection spatially between the boxes (items, repair, section items, CLOSE); X buys / sells / closes,
O closes. The info card right of the window shows the hovered item; the box below it shows the
blueprint's `<tip>` text, warnings (red: no Drone System, can't buy) or SELL VALUE.
