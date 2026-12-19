# Sector map (whole-run sector tree)

Code: `src/game/sector_tree.{h,cpp}` (generation, save), `Run::openSectorSelect / pickSector / nodeLabel`
(`src/game/run.cpp`), `RunUi::drawSectorMap` (`src/ui/run_ui.cpp`). Tests: `tests/test_sector_tree.cpp`.

## Rules

| Rule | Value | Source / confidence |
|---|---|---|
| Columns | 8, left to right; column = sector number - 1 | observed (original sector map) |
| Column 1 | one node, `CIVILIAN_SECTOR` | data (previous code), observed |
| Column 8 | one node, the Last Stand (`FINAL`) | wiki "Sectors" (The Last Stand is sector 8) |
| Column sizes | column 2: 2; columns 3-7: 2, with one or two columns of 3 (15 %: one of them 4) | user observation ("on average 2 high, one or two columns 3") + reference screenshots of the original (2-4 seen); distribution **UNVERIFIED** |
| Layout | nodes on a half-row lattice, positions -3..+3 half rows around the middle; nodes of a column one row (2 half rows) apart; columns 1 and 8 centred | reference screenshots; **UNVERIFIED** |
| Links | to the next column: half a row up / down when it is shifted by half a row (zigzag, preferred 6:1), else straight across plus, for a node left out, one row outward; 1-2 links per node, every node reached, no crossings; all of column 7 links to the Last Stand | reference screenshots (zigzag, straight runs that split outward, e.g. 2 -> 4); generation method and weights ours, **UNVERIFIED** |
| Placement | a column's vertical offset is drawn among the valid ones, weighted towards the middle (keeps the map compact); a draw that doesn't fit is redrawn | ours |
| Type shares | 48 % Civilian (green), 32 % Hostile (red), 20 % Nebula (purple), per node | FTL wiki "Sectors" |
| Sector per node | random from the type's `sectorType` list (`CIVILIAN`, `HOSTILE` (AE content on: `OVERRIDE_HOSTILE`, which adds the Lanius sector), `NEBULA`) with `minSector` <= column (0-based); `unique` sectors at most once per map; no duplicates within a column; if the drawn type has nothing eligible, the next type; last resort `STANDARD_SPACE` | data `sector_data.xml`; selection rule **UNVERIFIED** |
| Names shown | visited sectors and the next choices by name; others "Unidentified Civilian/Hostile/Nebula Sector" (game text `sector_civilian` etc.); the Last Stand always | text_misc.xml has these strings ("Names for unidentified sectors"); when exactly they show is **UNVERIFIED** |
| Generated | once at run start, deterministic from the run seed (own RNG stream, the run RNG is untouched) | ours |
| Hidden Crystal sector (`<secretSector/>`) | not on the map; the tree's current node stays in the column before it; the next choice is the column after the Crystal sector, through any node linked from the current one | **UNVERIFIED** |
| Developer "Last Stand" skip | moves the current node to the Last Stand node | ours |

## Save

Run save blob records (version unchanged, readers skip unknown keys):
`stree_cur <node>`, per node `stree_node <col> <y> <kind> <visited> <name>` + `stree_next <node>...`.
Saves without them (older builds) or with a broken tree: the tree is regenerated from the run seed and the
current node is placed in column `sector - 1` (a node with the save's sector name if the column has one,
else the first reachable node is renamed to it). The lattice layout kept the format: saves holding a tree
from the earlier (non-lattice) generator load unchanged and keep that shape until the next run.

## Screen

`SECTOR MAP` (game text `sector_title`), solid links, nodes coloured by type with a light rim; the flown
path yellow, the way ahead white, everything out of reach (behind, or not reachable from here) dimmed as in
the original; yellow bracket corners (selected: green) on the choices with compact "1. <name>" boxes above /
below them, Long-Ranged Scanners marks (ship: `map_icon_triangle_yellow` up-right of the beacon; hazard: `map_icon_hazard`, a hatched circle, up-left; drawn fallbacks if missing), the ship icon (`map_icon_ship`, fallback a small triangle) left of the current node, legend
"Civilian / Hostile / Nebula" (game text `sector_legend_*`). No column numbers or Last Stand label (the
original has neither). Sector select: D-pad picks, X jumps.
From the star map R shows the same map read-only (O / R closes).
