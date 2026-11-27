# Hardware test list

Newest first. Each item: commit, what to check. Copy `build/psp/EBOOT.PBP` (and `out/FTLPSP.PAK` when noted).

## Overnight session (2026-11-27/28)

### 1. Nested settings menu
- Select tap → Menu: Resume / Settings ▸ / Controls help ▸ / Developer ▸.
- Settings ▸ Controls ▸: Cursor speed, Hint bar, Select power bars, Button layout ▸.
- ✕ or → opens a section, ○ / Select goes back one level, Start closes the whole menu.
- Changing values persists across restarts (`settings.ini`).
- Hovering a system room highlights only its power column (no longer a tall box).

### 2. Oxygen, fire, breaches, repair, crew health (M4 part 2)
Use Menu ▸ Developer ▸ "Start fire / Breach / Damage system in last room" (last room = last room the cursor was on),
"Reset ship" to restore.
- Fire: animated flames on a tile, grows, can spread to neighbour tiles; crew in that room walk to it and put it out
  (typing animation), then walk back. Crew standing in fire lose health (bar above head).
- Breach: hole animation; room turns red as O2 drops; crew in the room fix it.
- Power the oxygen system down (Select+↓ repeatedly): all rooms slowly turn red; power back up: they recover.
- Open an airlock door (door to outside) next to a room: that room loses O2 fast.
- Damage system: its bars turn red; crew in the room repair one bar every ~5 s.
- Medbay: hurt crew sent to medbay heal.
- Crew dying (e.g. leave them in a breached room with O2 off): they disappear and can't be selected.

### 3. Combat layout with an enemy ship (M5 part 1)
- Player ship on the left, enemy ship in a framed panel on the right (enemy name top-left of the panel).
- Menu ▸ Developer ▸ Next / Previous enemy ship cycles all non-player ships (incl. bosses, shrunk to fit).
- Check enemy hull art and rooms line up for several enemies; FPS with both ships.
- D-pad mode badge moved to bottom-right (above the hint bar).
