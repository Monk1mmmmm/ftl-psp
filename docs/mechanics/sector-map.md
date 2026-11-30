# Sector map (whole-run sector tree)

Code: `src/game/sector_tree.{h,cpp}` (generation, save), `Run::openSectorSelect / pickSector / nodeLabel`
(`src/game/run.cpp`), `RunUi::drawSectorMap` (`src/ui/run_ui.cpp`). Tests: `tests/test_sector_tree.cpp`.

## Rules

| Rule | Value | Source / confidence |
|---|---|---|
| Columns | 8, left to right; column = sector number - 1 | observed (original sector map) |
| Column 1 | one node, `CIVILIAN_SECTOR` | data (previous code), observed |
| Column 8 | one node, the Last Stand (`FINAL`) | wiki "Sectors" (The Last Stand is sector 8) |
| Columns 2 and 7 | 2-3 nodes | **UNVERIFIED** (chosen so no node has more than 3 links) |
| Columns 3-6 | 2-4 nodes | **UNVERIFIED** (observed range, exact distribution unknown) |
| Links | each node to 1-3 nodes of the next column, every node has an incoming link, lines never cross | observed look; generation method is our own (monotone "staircase" walk between neighbouring columns) **UNVERIFIED** |
| Type shares | 48 % Civilian (green), 32 % Hostile (red), 20 % Nebula (purple), per node | FTL wiki "Sectors" |
| Sector per node | random from the type's `sectorType` list (`CIVILIAN`, `OVERRIDE_HOSTILE` (AE; `HOSTILE` fallback), `NEBULA`) with `minSector` <= column (0-based); `unique` sectors at most once per map; no duplicates within a column; if the drawn type has nothing eligible, the next type; last resort `STANDARD_SPACE` | data `sector_data.xml`; selection rule **UNVERIFIED** |
| Names shown | visited sectors and the next choices by name; others "Unidentified Civilian/Hostile/Nebula Sector" (game text `sector_civilian` etc.); the Last Stand always | text_misc.xml has these strings ("Names for unidentified sectors"); when exactly they show is **UNVERIFIED** |
| Generated | once at run start, deterministic from the run seed (own RNG stream, the run RNG is untouched) | ours |
| Hidden Crystal sector (`<secretSector/>`) | not on the map; the tree's current node stays in the column before it; the next choice is the column after the Crystal sector, through any node linked from the current one | **UNVERIFIED** |
| Developer "Last Stand" skip | moves the current node to the Last Stand node | ours |

## Save

Run save blob records (version unchanged, readers skip unknown keys):
`stree_cur <node>`, per node `stree_node <col> <y> <kind> <visited> <name>` + `stree_next <node>...`.
Saves without them (older builds) or with a broken tree: the tree is regenerated from the run seed and the
current node is placed in column `sector - 1` (a node with the save's sector name if the column has one,
else the first reachable node is renamed to it).

## Screen

`SECTOR MAP` (game text `sector_title`), column numbers, nodes coloured by type (dim once visited), the
flown path solid white, links to the choices yellow, yellow bracket corners (`map_targetbox_sector_y`;
selected: `_g`) on the choices with "1. <name>" boxes, the ship icon (`map_icon_ship`) left of the current
node, legend "Civilian / Hostile / Nebula" (game text `sector_legend_*`). Drawn with rects; the PAK
textures are optional (fallback: rect brackets / a small triangle). Sector select: D-pad picks, X jumps.
From the star map R shows the same map read-only (O / R closes).
