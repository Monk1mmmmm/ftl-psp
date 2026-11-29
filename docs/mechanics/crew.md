# Crew movement (M4)

Implementation: `src/game/ship_state.cpp`.

- Pathing: BFS over tiles. Inside a room 8-neighbour (diagonal only if both orthogonal tiles are in the room);
  between rooms only orthogonally through a door. (design choice; FTL pathing details UNVERIFIED)
- Destination slot: the room's station slot first (if the room has a manned system and it's free), else first free
  tile row-major. Tiles are reserved by destination so two crew never target the same tile.
- Walk speed: 60 grid px/s (~1.7 tiles/s). UNVERIFIED — tune against PC.
- Player doors auto-open while crew pass (0.6 s), independent of player-forced open state.
- Manning: crew standing on a station tile faces the station direction and plays `<race>_type_<dir>`.
  Stations: pilot, engines, weapons, shields, sensors, doors. Bonuses (docs/mechanics/combat.md): pilot +5 evasion
  (and full engine evasion), engines +5 evasion, weapons +10 % charge speed, shields ×1.1 recharge. None for
  sensors / doors; no crew skills.
- Initial crew placement: pilot, engines, weapons, shields stations, then one per other room. Placeholder.
