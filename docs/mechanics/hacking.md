# Hacking visuals (AE)

Rules (launch, pulse, effects, AI) are in docs/mechanics/combat.md "Hacking (AE)". This note covers
what is drawn. Source: the game's own art and `data/dlcAnimations.xml`; placement, timings and colours
of the overlays are from memory of the original's look, so everything not taken straight from the data is
**UNVERIFIED** unless noted.

Implementation: `Battle::launchHack` / `Battle::Hack` (`src/game/battle.*`, attach point + timer),
`drawHackSprite` / `drawHackDrones` / `drawProjectiles` (`src/main.cpp`), hacked-room overlay in
`ShipView::draw` (`src/game/ship_view.cpp`), power column in `PowerHud::draw` (`src/ui/power_hud.cpp`),
shield squares in the status HUD (`src/main.cpp`). Same code for both sides (player hacking the enemy,
enemy hacking the player).

## Art (all in the PAK already: `img/ship/drones/*` world art at 0.375, `img/statusUI/*` UI at 0.5)

| Art | Size (orig px) | Use |
| --- | --- | --- |
| `drone_hack_land.png` | 155x49, 5 frames 31x49 | anim `drone_hack_fly` = frame 0 (legs folded), anim `drone_hack_land` = 5 frames / 0.3 s (data) |
| `drone_hack_extend.png` | 155x49, 5 frames | anim `drone_hack_extend` = 5 frames / 1.0 s (data): legs reaching into the hull |
| `drone_hack_base.png` | 31x49 | drone at rest (legs out) |
| `drone_hack_on.png` | 31x49 | same with purple lights: shown during a hack pulse |
| `drone_hack_light1.png` | 31x49 | two small purple lights at the leg tips: blinking while attached, no pulse |
| `drone_hack_light2.png` | 31x49 | big purple glow + yellow eyes: pulsing during a hack pulse |
| `img/statusUI/top_shieldsquare1_hacked(_charged).png` | 30x30 | player shield squares while the shield system is hacked (charged = layer still up) |

All drone frames share one 31x49 frame; legs point **down** (+y) in the art; the body without legs ends
at art y 33 (8.5 px below the frame centre), the extended legs at y 39.

Not used (no clear place yet): `img/icons/s_hacked*.png` (purple monitor icons, likely the hacking
system's own HUD button states), `img/misc/hack_placed.png` (red), `img/combatUI/box_hostiles_shield2_hacked*.png`
(enemy shield boxes: this port draws the enemy shields as plain rects), `img/systemUI/button_hack*`
(hacking button art, the PSP UI has no such button), `img/effects/stun_computer.png` (anim `hacked_console`, UNKNOWN use).

## Drone

- In flight: anim `drone_hack_fly`, turned so the legs lead along the flight path, linear filtering,
  world scale of the view it is in. Path = the normal two-leg projectile path (combat.md "Projectile paths").
- Attach point (UNVERIFIED): the approach ray from the room centre (direction the drone comes in from)
  is cut with the room rect; the drone lands on that wall (kept a third of a tile off the corners), legs
  perpendicular to the wall, pointing into the room. The flight aims at that point, not the room centre.
  The angle is a quarter turn, so the sprite is drawn with `Sprite::rot`, pixel-snapped, nearest filtering
  (free-angle linear filtering blurred the dark art into the hull at 0.375).
- Sprite centre = wall point + outward normal x 8.5 px x view scale (body sits on the wall, legs ~6 px in).
- After attaching (`Battle::Hack::t`): `drone_hack_land` 0.3 s, then `drone_hack_extend` 1.0 s (held on the
  last frame), then `drone_hack_base` + `drone_hack_light1` blinking (sin, ~0.6 Hz). While the hacker's
  hacking system is active (pulse): `drone_hack_on` + `drone_hack_light2` pulsing alpha 85..255 (~1.4 Hz).
  Sequence and blink rates UNVERIFIED.
- The drone disappears when the link breaks (`Hack` reset: hacking system destroyed, fight over).

## Hacked room

- Drone attached: 1 px (2 px zoomed) purple rim inside the room walls, colour (207,70,253) = the purple of
  the game's own hacked art (`s_hacked*.png`, `top_shieldsquare1_hacked.png`), alpha 150.
- Hack pulse active (`SystemState::hacked > 0`): plus a purple veil over the room, alpha 50..110 pulsing
  (~1 Hz), rim alpha 200..255; the system icon in the room is tinted the same purple (damage / ion tints win).
- Look UNVERIFIED (from memory of the original: hacked rooms glow purple); the original may use an
  animated or textured overlay.

## HUD

- Bottom power HUD (own ship): while a pulse is active the system's powered bars are purple (not the ion
  crossed-out cyan used before), the icon is the `grey1` art tinted purple (there is no purple icon variant
  in the data), and the column has a translucent purple backing (alpha 80; 45 while only the drone is
  attached). UNVERIFIED shades.
- Top-left shield squares: `top_shieldsquare1_hacked_charged.png` for layers still up,
  `top_shieldsquare1_hacked.png` for down layers while the shields are hacked (art names from the data;
  when exactly the original switches is UNVERIFIED).

## Cost

Per attached drone: 1-2 sprites per frame; per hacked room: up to 5 quads in the existing room batch.
Anim / texture lookups by name per frame, like the other projectile and drone draw code: the
`unordered_map<std::string>` finds build a temporary key string (heap for paths > 15 chars). Caching the
pointers would remove that; not done here (same as the existing draw paths).
