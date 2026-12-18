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

## Weapons, shields, doors, crew (M2 part 2)
- Weapon art (`weaponAnim` sheet) is vertical, barrel up. Mount `rotate=true` = 90 deg clockwise (barrel
  forward/right); `mirror=true` flips across the barrel axis. `mountPoint` (art px) is placed on mount (x,y),
  mount coordinates relative to the hull image. Blueprint weaponList index i -> mount i. (UNVERIFIED, looks right)
- Weapons drawn over the hull in deployed state; retract-under-hull along `slide` when unpowered: TODO, distance unknown.
- Artillery guns (`<artillery weapon=...>` systems, systemList order) use the mounts after the weapon slots:
  gun k -> mount `weaponSlots` (default 4) + k. Fits every layout: Federation cruiser 4 + 1 = 5 mounts,
  flagship stages 4 + 4 / 3 / 2 = 8 / 7 / 6 mounts (boss mounts 0-3 slide `up` and stay empty, the flagship
  has no normal weapons: the dark U-shaped cradles on its hull are those empty sockets). Checked against
  `boss_1_cloak.png`, whose outline art includes the four guns: with the cloak at hull + `<cloak>` offset the
  outlines sit on our guns within ~2 px. Enemy mounts / cloak offsets are relative to the `ships_glow`
  hull (the `ships_noglow` copy is ~`glowOffset` smaller per side). `ARTILLERY_FED` art is `blank.png`
  (the cannon is part of the hull). (Confidence: medium, matches the data.)
- Charge look: weaponAnim frames 0..`chargedFrame` show the charge (0 idle, `chargedFrame` ready), the
  frame follows `chargeFrac()`; e.g. the flagship laser's lights go red while charging and green when
  ready (`boss_1_strip12`). On every shot (each shot of a burst, the tick its launch sound plays and its
  projectile leaves: `WeaponState::shotsFired`) the frames `fireFrame`..end play once, 0.06 s each
  (4 frames for the lasers, inside the 0.25 s between shots). `fireFrame` is the launch frame in the
  data, so the flash shows with the sound; frames `chargedFrame`+1..`fireFrame`-1 (wind-up) are skipped
  because shots leave as soon as the volley starts (`fireFrame` out of range: from `chargedFrame`+1).
  (UNVERIFIED frame pacing.)
- Shield image `img/ship/<img>_shields1.png` (player art is exactly 2x ELLIPSE w,h; enemies share
  `enemy_shields.png` 340x410, stretched to 2x ELLIPSE) centred on `ShipLayout::shieldCenter`: room-bounds
  centre + ELLIPSE (x,y) + (0, VERTICAL). (UNVERIFIED; see combat.md "Projectile paths")
- Doors open via door_sheet columns 0..4 over ~0.25 s (timing UNVERIFIED).
- Station crew use blueprint `<slot><number>` (tile index, row-major) and `<direction>`, `*_type_<dir>` anim.
  Other crew idle on frame 0 of `*_walk_down`. Weapon art drawn at native 0.5 size like crew.

## Status HUD (statusUI art, measured on the original images; PAK stores them at 0.5)

- 	op_hull.png 385x65: frame from y≈21 (right part) / y≈30 (left part) to y≈46. 	op_hull_bar_mask.png
  360x65 overlays it at (+9..10, 0): 30 segments on a 12 px pitch (rows 25-40, stepped like the frame).
  We draw the mask dark for empty segments and tinted for filled ones (hull scaled to 30 segments).
  	op_hull_label.png 52x28 is a plain tab (x 4-44, y 8-27); the word HULL is drawn by the game's font.
- Counter boxes (	op_fuel_on / 	op_missiles_on 80x40, 	op_drones_on 75x40): dark window x 38-68,
  y 8-31. 	op_scrap.png 135x55: window x 39-125, y 13-43.
- 	op_shields4_on.png 135x52: four layer slots centred at x 45 + 23 i, y ≈ 20; thin bar y 34-43 below
  (energy / Zoltan shield). 	op_shieldsquare1_on/off.png 30x30 drawn in the slots.
- 	op_evade_oxygen.png 104x56: evade row y 9-26, O2 row y 30-47, text area x 33-96.
- Reward icons: img/ui_icons/icon_{scrap,fuel,missiles,drones}.png 32x32 white (the game tints them).
- FTL button (img/buttons/FTL): FTL_base.png 98x55, frame x 7-91 y 7-48, interior x 10-88 y 10-44;
  FTL_loadingbars(_off).png 74x29 = 10 bars, placed at (15,25) per FTL_loadingbars_mask.png and filling the
  interior; FTL_base_red.png 110x67 is the same box with 6 px more glow. Top_FTL_ready.png 128x128:
  "READY! Click to jump!" ink x 16-112, y 44-84. We draw the box at the bottom between the power bars and
  the weapon bar (power columns squeeze to 16 px pitch for it, else it sits above the weapon bar), bars =
  drive charge, "FTL" / "JUMP" label by the game's font over the bars, red box with no fuel.
- Top row (ours): hull box, then scrap, fuel, missiles, drone parts in one row; shields and evade/O2 boxes
  stacked right under the hull with ~3 px between frames.
- UNVERIFIED: exact screen placement and colours of the original HUD (we lay it out for 480x272).
