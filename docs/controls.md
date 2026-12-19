# Controls (hybrid scheme)

Every common PC action has a button. Modifiers form layers; the nub cursor works in all layers.
Implementation: `src/ui/hybrid_input.cpp` → `ui::Cmd` commands (game logic never reads buttons).

## Base
| Button | Action |
|---|---|
| Nub | Free cursor |
| D-pad | Jump cursor to the next target of the current D-pad mode (Rooms / Doors / Crew) in that direction |
| L (tap alone) | Toggle D-pad mode: Rooms ↔ Doors. The cursor jumps to the nearest target of the new kind on your own ship (also from the enemy panel). While aiming, it goes to your own rooms instead and the mode does not change (see below). Current mode is always shown in a badge top-right; on change a toast appears and every target of the new kind flashes for ~1 s |
| ✕ | On a room: move selected crew there, or (nothing selected) select crew in that room, repeated ✕ cycles. On crew: select. On door: open/close. On the FTL / JUMP button (bottom, between the power bars and the weapons): star map / jump, same as L + R + ✕. Nothing hovered: deselect |
| ○ | Cancel / deselect |
| R (tap alone) | With our crew aboard the enemy (not drones, not mind controlled): select them all and put the cursor and D-pad on enemy rooms. ✕ on an enemy room moves the selected boarders there, or (none selected) selects ours in that room (repeated ✕ cycles); ○ deselects; L brings the D-pad back to your ship. ✕ on an enemy room with the nub (no aim) does the same |
| △ / □ | Power + / − on the hovered room's system (its power-bar column is highlighted) |
| Start | Pause |
| Select (tap) | Pause menu (CONTINUE, STORE, MAIN MENU, HANGAR, RESTART, OPTIONS, CONTROLS, SAVE GAME, DEVELOPER); → on it moves into the current ship's achievements (tooltip), ← back |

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
| R + ✕ ○ □ △ | Weapon 1–4: unpowered → power + aim; powered → aim; **double click (same key twice within 0.4 s) → power off** (the aim hint says "{R}+same key twice: power off"). Aiming a weapon and then selecting crew / systems or sending L to your own ship deselects the weapon. ✕ on an enemy room sets the target. Beams: ✕ sets the beam start at the exact cursor point inside an enemy room; then point the beam: push the nub past ~60 % in the direction the beam should go (the stick must be let go once first; the cursor jumps onto the line, directions within 6° of the 8 compass points snap to them, letting go keeps the direction, the nub no longer moves the cursor freely here) or use the D-pad to point it at an enemy room's centre; a yellow line of the weapon's length from the start shows the sweep and every room it crosses is outlined yellow; ✕ confirms, ○ goes back to picking the start. The planned line stays faintly visible while the weapon charges. No enemy ship: powered ↔ unpowered (a toast says which). No missiles: "NO MISSILES" warning, weapon slot name and bar red |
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
| △ (hold ~0.75 s) | Save where the crew stand now as their stations (hold only) |
| ↑ | Cloak (when charged) |
| ↓ | Teleporter: picks "teleport to" (crew in the teleporter room: aim, ✕ on an enemy room sends them) or "teleport from" (crew aboard the enemy: ✕ anywhere retrieves them, whoever stands in the teleporter room); press again to switch when both work. The HUD button's top (to) / bottom (from) half lights for the picked one, or for each usable one when none is picked |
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
| Ship screen (R+Start) | Three tabs like the original; **L / R** switch tabs, **D-pad** moves the yellow selection spatially, ○ closes. See "Ship screen" below |
| Game over | ✕ new run |

The game is paused while any of these is open. Menu ▸ RESTART restarts with the current ship; HANGAR chooses another.

## Hangar (main menu NEW GAME, pause menu HANGAR, game over HANGAR)
`src/ui/hangar.cpp`. The original's customize screen at 480x272: ship with rooms and crew in the middle, SHIP / LAYOUT /
achievements on the left, difficulty / START / Advanced Edition (DISABLED / ENABLED) / ship description on the right,
systems under the ship, CREW / WEAPONS / DRONES / AUGMENTATIONS at the bottom. Every new run starts here
(RESTART keeps the current ship and skips it).

| Button | Action |
|---|---|
| D-pad | Move the yellow selection (spatially). Achievements, trophy, locked layouts, weapons, drones, augments and crew show a tooltip |
| ✕ | Press the selected button: RENAME (ship name), ◀ / ▶ (previous / next ship), LIST, RANDOM SHIP, A / B / C layout, HIDE / SHOW ROOMS, EASY / NORMAL / HARD, START; on a crew card: rename that crewman (CUSTOMIZE) |
| L / R | Previous / next ship |
| △ | CHOOSE YOUR SHIP grid: D-pad ship, L / R TYPE A / B / C, ✕ choose, ○ close |
| □ | Hide / show rooms |
| Start | Start the run (refused for a locked ship: the unlock hint is shown over it) |
| ○ | Back (main menu / pause menu) |

Rename: PSP system keyboard; desktop: built-in keyboard (D-pad key, ✕ type, □ delete, Start done, ○ cancel). The ship
name is saved with the run and goes on the score lists; the crew names shown become the run's crew names.

## Ship screen (R + Start)
`src/ui/ship_screen.cpp`. Window = the original's upgrade / crew / equipment art (0.5, 1:1); info card on the right;
button hints (or the last message) bottom-right. The game is paused.

| Tab | Controls |
|---|---|
| UPGRADES | ✕ on a system / subsystem / the reactor: buy one level (**pending**: yellow pips, scrap total shown next to the ship name; scrap is only spent on ACCEPT). □ takes back one pending level of that column. UNDO button (✕): drop all pending levels. ACCEPT button (✕): buy them. **○ closes and accepts** (nothing is lost by closing). Locked during a fight (message). The card shows the system's description and a level table (cost of each level, the game's level text; level 1 at the bottom, green = have, yellow = pending) |
| CREW | ✕ rename (PSP system keyboard; desktop: built-in keyboard), □ dismiss (confirm: ✕ dismiss, ○ keep). Not the last crew member, not during a fight. The card shows race, abilities, health and the six skills (icon, effect at the current level, XP bar: green to level 1, yellow to mastery) |
| EQUIPMENT | ✕ on a weapon / drone / cargo item picks it up (yellow frame); move with the D-pad, ✕ on another slot drops it there: same row = swap (reorder; R + face buttons follow the new order), slot ↔ cargo = swap / equip / unequip. Weapons only in weapon slots, drones only in drone slots (cargo holds both). ○ / L / R put it back. Augmentations: info only (sell them at a store). The card shows the item's stats and the game's tip text |

## Help
- Context hint bar at the bottom shows the actions available right now with button icons; holding a modifier
  shows that layer. Toggle in Menu → Hint bar.
- Menu → CONTROLS lists every mapping with icons.
- Menu → OPTIONS: CONTROLS panel (cursor speed, select power bars, button layout), INTERFACE (hint bar, debug
  info), AUDIO sliders (←→ change), CLOSE. ↑↓ choose, ←→ change, ✕ select / step, ○ back.
- Menu → Options → Controls → Nub aims beams: On (default) = the nub points the beam in the beam direction pick (above); Off = the nub moves the cursor there as everywhere else and the beam points at the cursor. Saved to `settings.ini` (`nub_beam_aim`).
- Menu → Cursor speed: slow / normal / fast (0.9 / 1.5 / 2.4 px per frame at full tilt; normal is the
  default and was 2.5 before 0.2, the old slow; slow and fast keep the old 0.6x / 1.6x ratios to it). Saved to `settings.ini`.
- Button icons are original pixel art generated in code (`src/gfx/button_icons.cpp`).

## FTL button / jump

While the drive charges the button shows its bars without a label and a yellow outlined CHARGING (HL2 font)
above it; "JUMP" once charged. The original pull-out (pilot lamp left, engines lamp right, red and blinking) appears above the button,
under CHARGING, only while the pilot is off his seat or the engines are down. A jump (map or fleeing) needs the pilot on his seat (or pilot level 2+ autopilot); without
one X on the button shows red "WARNING! NO PILOT" and plays `warning`; destroyed engines show "ENGINES CRITICAL"
(not a jump block). Ship-screen upgrades (reactor / systems) are locked during a battle.
