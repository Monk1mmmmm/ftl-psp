# Sensors and vision

Rendering-only rules (the sim and the AI always know everything). Implemented in
`ShipViewer::updateVision` (src/main.cpp) and `ShipView::setHiddenRooms`.

Source: public FTL wiki, "Sensors" page.

| Effective sensor level | Own ship | Enemy ship |
|---|---|---|
| 0 (none, damaged, ionized, hacked, nebula) | only rooms with own crew are visible | only rooms with our boarders |
| 1 | all rooms | only rooms with our boarders |
| 2 | all rooms | whole interior |
| 3 | all rooms | + weapon charge bars (beside each weapon on the hull) |
| 4 | all rooms | + system power (pips under each system icon) |

- Effective level = powered bars, +1 if the sensors station is manned (and the system works).
  The system upgrades to 3 at most (`<maxPower>3` in blueprints.xml), so 4 needs a manned level 3.
- Hacked sensors (hack pulse active) count as 0. An attached hacking drone without a pulse only
  removes the manning bonus (UNVERIFIED: from community guides, not the wiki Sensors page).
- Rebel flagship (`BOSS_*`): sensors are limited to 2.
- Charge bars: a small bar beside each enemy weapon's art, on the side away from the hull centre
  (vertical, filling upwards, for barrels pointing up; horizontal for barrels pointing right). Grey =
  unpowered, yellow = charging, green = ready, purple = enemy weapons hacked (pulse active; the charge
  drains while it lasts, so the bar runs back). Enemy artillery is not shown (UNVERIFIED whether the
  original shows it). Placement and size UNVERIFIED (user-reported original look: small, beside the weapons).
- Hacking (our drone attached to an enemy system) shows that system at any sensor level: its power
  pips (as at level 4), and for the weapons system the charge bars. Powered pips are purple during a
  hack pulse. UNVERIFIED (user-reported).
- Power pips: one per installed bar; green powered, grey unpowered, blue ionized, red damaged.
  Layout and colours are our own (UNVERIFIED against the original).
- Hidden rooms are drawn dark; crew, fires, breaches, low-O2 tint and internal drones inside
  them are not drawn. Walls, doors and system icons (with their damage tint) stay visible.
  UNVERIFIED: exactly which details the original still shows in a dark room.
- Nebula beacons: sensors count as 0 for the player (both ships). UNVERIFIED that the own ship
  goes dark in a nebula in the original; it is the usual description ("sensors don't work").
- Mind control sight uses the same effective level (2+, or own crew in the room, or Slug / Lifeform Scanner detection).
- Slug telepathy (wiki "Slugs"), independent of sensors, nebulas and hacking:
  - A living Slug of ours reveals its room and every room sharing a tile edge with it, door or not,
    on whichever ship it is on. (An older wiki revision says only rooms connected by a door.)
  - While we have a living Slug on either ship, enemy lifeforms show in dark rooms on both ships.
    Drones are not detected. Drawn as normal crew sprites (UNVERIFIED: the original's look).
- Lifeform Scanner (`LIFE_SCANNER`; wiki "Augmentations": "functions exactly like the slugs' ability
  to sense live crew"): the lifeform part only, no room interiors. Works in nebulas and with sensors
  down or hacked. Neither it nor a Slug sees into a cloaked enemy unless we have crew aboard (wiki
  "Systems", Cloaking).
- Not implemented: level 4 ion cooldown timers and repair/sabotage progress on the enemy; enemy crew name/HP tooltips; the "jammed sensors" event.
- Event `<status target="enemy">` limits (e.g. enemy engines limit 0) are applied when the
  enemy ship loads (`Run::applyEnemyStatus`).
