# Sensors and vision

Rendering-only rules (the sim and the AI always know everything). Implemented in
`ShipViewer::updateVision` (src/main.cpp) and `ShipView::setHiddenRooms`.

| Sensors (powered bars) | Own ship | Enemy ship |
|---|---|---|
| none installed / 0 (damaged, ionized, unpowered) | only rooms with own crew are visible | only rooms with our boarders |
| 1 | all rooms | only rooms with our boarders |
| 2+ | all rooms | whole interior |

- Hidden rooms are drawn dark; crew, fires, breaches, low-O2 tint and internal drones inside
  them are not drawn. Walls, doors and system icons (with their damage tint) stay visible.
  UNVERIFIED: exactly which details the original still shows in a dark room.
- Nebula beacons: sensors count as 0 for the player (both ships). UNVERIFIED that the own ship
  goes dark in a nebula in the original; it is the usual description ("sensors don't work").
- Not implemented: level 3 (enemy weapon charge) and level 4 (enemy power) displays — we
  currently show enemy weapon charge never and power never. Manning bonus (UNVERIFIED whether
  manned sensors add anything). Slug telepathy (crew visible through walls), hacked sensors.
- Event `<status target="enemy">` limits (e.g. enemy engines limit 0) are applied when the
  enemy ship loads (`Run::applyEnemyStatus`).
