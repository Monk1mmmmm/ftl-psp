# Controls (hybrid scheme)

Every common PC action has a button. Modifiers form layers; the nub cursor works in all layers.
Implementation: `src/ui/hybrid_input.cpp` → `ui::Cmd` commands (game logic never reads buttons).

## Base
| Button | Action |
|---|---|
| Nub | Free cursor |
| D-pad | Snap cursor to nearest target in that direction (rooms, crew, doors, HUD buttons) |
| ✕ | Click hovered: select crew / send selected crew to room / toggle door / press button; nothing hovered = deselect |
| ○ | Cancel / deselect |
| △ / □ | Power + / − on hovered system (room or power bar) |
| Start | Pause |
| Select (tap) | Ship menu (upgrades, crew, cargo) |

## L held — crew
| Button | Action |
|---|---|
| L + ✕ ○ □ △ | Select crew 1–4 |
| L + ↑ → ↓ ← | Select crew 5–8 |
| L + Start | Select all crew |

## R held — weapons & drones
| Button | Action |
|---|---|
| R + ✕ ○ □ △ | Weapon 1–4 (power on/off; then ✕ on an enemy room to target) |
| R + ↑ → ↓ | Drone 1–3 |
| R + ← | Autofire toggle |
| R + Start | Zoom toggle |

## L + R held — ship actions
| Button | Action |
|---|---|
| ✕ | FTL jump / star map |
| □ / ○ | Open all doors / close all doors |
| △ | Return crew to stations |
| ↑ ↓ ← → | Cloak / teleport send / hack / mind control |
| Start | Battery |

## Select held — system power
| Button | Action |
|---|---|
| △ / ✕ | Shields + / − |
| □ / ○ | Engines + / − |
| ↑ / ↓ | Oxygen + / − |
| → / ← | Medbay (clonebay) + / − |

Start + Select = quit (dev builds).
