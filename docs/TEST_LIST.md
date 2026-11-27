# Hardware test list

Newest first. Each item: commit, what to check. Copy `build/psp/EBOOT.PBP` (and `out/FTLPSP.PAK` when noted).

## Overnight session (2026-11-27/28)

### 1. Nested settings menu
- Select tap → Menu: Resume / Settings ▸ / Controls help ▸ / Developer ▸.
- Settings ▸ Controls ▸: Cursor speed, Hint bar, Select power bars, Button layout ▸.
- ✕ or → opens a section, ○ / Select goes back one level, Start closes the whole menu.
- Changing values persists across restarts (`settings.ini`).
- Hovering a system room highlights only its power column (no longer a tall box).
