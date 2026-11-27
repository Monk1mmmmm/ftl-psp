# Ship rendering (static)

Source: observation + data files. Confidence noted per item.

- Draw order: hull, floor image, room floors, interior system art, walls, doors, system icons, crew. (observed, medium)
- Room floor color ~ (230,226,219), tile lines ~ (198,194,187), walls black. (approximation, UNVERIFIED exact values)
- Door sheet `img/effects/door_sheet.png`: 5x5 frames of 35 px; columns = opening animation (0 = closed),
  rows = door variants (row 0 orange used for closed player doors — UNVERIFIED mapping of other rows).
  Art is vertical; horizontal doors are rotated 90 degrees.
- System icon in room center: `img/icons/s_<system>_overlay.png`. (UNVERIFIED which color variant is used when)
- Crew blueprint placement here is a placeholder (stations first), not the game's rule.

## PSP deviations (deliberate)
- UI art, icons, crew, effects, weapons are converted at 0.5 (crisp 2:1 pixel-art reduction) and drawn at stored
  pixel size instead of world scale (0.375). Crew and icons therefore appear ~1.33x larger relative to the ship.
