# Controls (hybrid scheme)

Every common PC action has a button. Modifiers form layers; the nub cursor works in all layers.
Implementation: `src/ui/hybrid_input.cpp` → `ui::Cmd` commands (game logic never reads buttons).

## Base
| Button | Action |
|---|---|
| Nub | Free cursor |
| D-pad | Jump cursor to the next target of the current D-pad mode (Rooms / Doors / Crew) in that direction |
| L (tap alone) | Cycle D-pad mode: Rooms → Doors (→ Systems when Menu → Select power bars is On; Off by default). The cursor jumps to the nearest target of the new kind on your own ship (also from the enemy panel). While aiming, it goes to your own rooms instead and the mode does not change (see below). Current mode is always shown in a badge top-right; on change a toast appears and every target of the new kind flashes for ~1 s |
| ✕ | On a room: move selected crew there, or (nothing selected) select crew in that room, repeated ✕ cycles. On crew: select. On door: open/close. On the FTL / JUMP button (bottom, between the power bars and the weapons): star map / jump, same as L + R + ✕. Nothing hovered: deselect |
| ○ | Cancel / deselect |
| △ / □ | Power + / − on the hovered room's system (its power-bar column is highlighted) |
| Start | Pause |
| Select (tap) | Menu (resume, controls page, settings) |

## L = own ship, R = enemy ship
Releasing L, after a tap or any combo that did not include R, leaves the cursor on your own ship.
A combo acts first, on whatever was under the cursor when its button was pressed; the cursor moves
when L is let go (to the nearest target of the current D-pad mode; it stays put if it is already on
your ship). L + R (ship actions) never moves it, whichever is pressed first.

While aiming (weapon, lockdown bomb, beam, hacking, teleport, mind control) L moves the D-pad to your
own rooms: ✕ there selects / moves crew, and the aim stays pending (lockdown bomb: ✕ locks that room;
mind control: ✕ frees / takes crew there). Let go of R (tap or R combo) to move the D-pad and cursor
back to the enemy rooms. Heal / repair bombs always stay on your own ship.

## L held — crew
| Button | Action |
|---|---|
| L + ✕ ○ □ △ | Select crew 1–4 |
| L + ↑ → ↓ ← | Select crew 5–8 |
| L + Start | Select all crew |
| L + Select | Crystal lockdown: selected Crystals, else the Crystal under the cursor (crew or room). Cursor on an enemy room (nub): your Crystal boarder in that room |

## R held — weapons & drones
| Button | Action |
|---|---|
| R + ✕ ○ □ △ | Weapon 1–4: unpowered → power + aim; powered → aim; **double click (same key twice within 0.4 s) → power off** (the aim hint says "{R}+same key twice: power off"). Aiming a weapon and then selecting crew / systems or sending L to your own ship deselects the weapon. ✕ on an enemy room sets the target. Beams: ✕ sets the beam start at the exact cursor point inside an enemy room; then move the cursor (nub / D-pad): a yellow line of the weapon's length from the start shows the sweep and every room it crosses is outlined yellow; ✕ confirms, ○ goes back to picking the start. The planned line stays faintly visible while the weapon charges. No enemy ship: powered ↔ unpowered (a toast says which). No missiles: "NO MISSILES" warning, weapon slot name and bar red |
| R + ↑ → ↓ | Drone 1–3 power on/off (first deploy costs a drone part) |
| R + ← | Autofire toggle (off: a target is used for one volley) |
| R + Start | Ship screen: upgrades, equipment, cargo, crew (in a run, on the map or in a fight; the game is paused) |

Holding R shows a drone panel above the weapon slots (key, short name, power pips; red "NO DRONES" when out of drone parts). Nothing drone-related is drawn otherwise.

## L + R held — ship actions
| Button | Action |
|---|---|
| ✕ | FTL jump / star map |
| □ / ○ | Open all doors / close all doors |
| △ (tap) | Return crew to their saved stations (default: starting positions) |
| △ (hold ~0.75 s) | Save where the crew stand now as their stations (also Menu ▸ Save crew stations) |
| ↑ | Cloak (when charged) |
| ↓ | Teleporter: crew in the teleporter room → aim, ✕ on enemy room sends them; nobody in the room → recall boarders |
| ← | Hacking: no drone yet → aim, ✕ on an enemy system room launches it; drone attached → hack pulse |
| → | Mind control: then X on a room of either ship (enemy crew there, or your own controlled crew to free) |
| Start | Battery |

Aiming (any of the above) puts the cursor in enemy-room mode: D-pad jumps between enemy rooms, ○ cancels.
A pending aim is dropped when the
fight ends (kill, surrender, either side's escape). Deploying a drone or hacking with no drone parts
shows "NO DRONES".
## Select held — system power
| Button | Action |
|---|---|
| △ / ✕ | Shields + / − |
| □ / ○ | Engines + / − |
| ↑ / ↓ | Oxygen + / − |
| → / ← | Medbay (clonebay) + / − |

Start + Select = quit (dev builds).

## Run screens (M6)
| Screen | Controls |
|---|---|
| Event dialog | ↑↓ choose, ✕ confirm, L/R scroll long text. Blue choices need something you have |
| Star map (L+R+✕) | D-pad picks a connected beacon (with Adv. FTL Navigation also visited ones), ✕ jump (1 fuel), △ next sector at the exit, □ distress call when out of fuel (Last Stand with fuel: □ wait a turn), ○ close, R shows the sector map (○ / R closes it). At a store beacon □ opens the store, and on a non-exit one △ = distress call (0 fuel) or wait. In a fight it opens only when the FTL drive is charged: ✕ escapes |
| Store | ↑↓ choose, ✕ buy (or sell from the bottom of the list), ○ leave. While you stay at the beacon, reopen it from the menu (Select ▸ Store) or the star map (□) The same item card shows the selected stock or owned item |
| Sector select (sector map) | D-pad choose (choices numbered top to bottom), ✕ jump |
| Ship screen (R+Start) | ↑↓ choose, ✕ upgrade / move weapon or drone to cargo / equip cargo / rename crew, ○ close. A card on the right shows the selected item: icon, the game's description, stats computed from its data (weapons: damage, shots, charge, power, ion / fire / breach / stun, shield piercing, missiles, cost; drones: type, power, cost; systems: level now / next and upgrade cost; augments, crew) |
| Game over | ✕ new run |
Menu ▸ Achievements shows the selected achievement's icon on the right (greyed while not earned).

The game is paused while any of these is open. Menu ▸ New run restarts with the current ship (Select+L/R changes ship).

## Help
- Context hint bar at the bottom shows the actions available right now with button icons; holding a modifier
  shows that layer. Toggle in Menu → Hint bar.
- Menu → Controls lists every mapping with icons.
- Menu → Select power bars (default Off): power-bar columns become targets (cursor + D-pad Systems mode).
- Menu → Cursor speed: slow / normal / fast (1.5 / 2.5 / 4 px per frame at full tilt). Saved to `settings.ini`.
- Button icons are original pixel art generated in code (`src/gfx/button_icons.cpp`).

## FTL button / jump

While the drive charges the button shows its bars without a label and a yellow outlined CHARGING (HL2 font)
above it; "JUMP" once charged. The original pull-out (pilot lamp left, engines lamp right, red and blinking) appears above the button,
under CHARGING, only while the pilot is off his seat or the engines are down. A jump (map or fleeing) needs the pilot on his seat (or pilot level 2+ autopilot); without
one X on the button shows red "WARNING! NO PILOT" and plays `warning`; destroyed engines show "ENGINES CRITICAL"
(not a jump block). Ship-screen upgrades (reactor / systems) are locked during a battle.
