# Combat (M5)

Implementation: `src/game/battle.cpp` (projectiles, drones in space, hacking, teleporter, AI),
`src/game/ship_state.cpp` (shields, evasion, ion, weapon/drone power and charge, crew fights, intruders,
internal drones, cloak, battery), `src/game/enemy_gen.cpp` (enemy loadouts).
Sources: weapon/drone/ship XML (stats), public FTL wiki / modding docs (rules), observation.
**Everything not read from XML is UNVERIFIED** and tuned by feel; constants sit at the top of each file.

## Weapons (XML-driven)

| Rule | Source / confidence |
|---|---|
| Charge: `cooldown` s while powered; manned weapons system +10 % (UNVERIFIED) | XML + wiki |
| Unpowered weapons lose charge at 2× speed | UNVERIFIED |
| Volley: `shots` projectiles 0.25 s apart; launched 0.5 s out of own ship, 0.6 s approach | UNVERIFIED timing |
| Player without autofire: target clears after each volley; autofire keeps it | wiki |
| Hull damage = `damage`; system damage = `damage + sysDamage`; crew damage = 15 hp × (`damage + persDamage`). Negative values heal (heal bombs) | wiki (modding docs) |
| `hullBust`: double hull damage on rooms without a system | wiki |
| `fireChance` / `breachChance` / `stunChance`: ×10 % per hit; `stun` = forced stun seconds (default 3 s) | XML + UNVERIFIED default |
| Evasion: every projectile except bombs and beams rolls against target evasion | wiki |
| Shields: a projectile hitting ≥1 layer pops exactly one layer and does nothing else (regardless of damage) | wiki |
| Shield piercing (`pierces()`): only bombs always bypass. Every other shot, missiles included, passes only when `sp` ≥ shield layers (all real missile blueprints: sp 5; Crystal shards: sp 1 = one layer only) | XML + wiki |
| Ion: each `ion` point locks one bar of the hit system for 5 s (timer refreshes on each hit). Ion hitting shields pops a layer **and** ionizes the shield system | wiki, timing UNVERIFIED |
| System power bars (HUD): ionized and event-limited (`limit`) bars are cyan with the original crossed-out bar art (`img/systemUI/manning_bar_ion.png`); Zoltan bars yellow; powered bars of a hacked system (pulse active) purple, see docs/mechanics/hacking.md | user-reported original look; hacked colour UNVERIFIED |
| Beams (Zoltan shield: see Defenses): no flight time, the beam appears and sweeps on the tick it fires (with its launch sound and fire frames; FTL beams are instant); never miss (60 % blocked while target cloaked, UNVERIFIED); `sp` cancels layers: layers = max(0, layers at first contact − `sp`); damage per room = `damage − layers`; each room hit once; don't pop layers; zero-damage beams (fire/bio) blocked by any remaining layer. Federation artillery: sp 5 | wiki + XML |
| Beam geometry: starts at the aimed point (exact cursor position inside a room; AI: room center), sweeps `length` original px toward the aimed direction over 1 s; the aim UI previews the same segment and the rooms it crosses (`Ship::beamRooms`) | UNVERIFIED (observed original UI) |
| Flak (`BURST`): each real `<projectile>` (fake="false") picks its own point uniformly over the disc of `radius` px (ship grid px, = tile 35 px) around the aimed room's centre; it hits the room containing that point (neighbour or target), or misses automatically if the point is in no room (no evasion roll, no shield hit); each shard rolls evasion/shields separately and flies to its own point (outside-room shards fly past). Aiming UI: red circle of `radius` around the target room. Radii: Adv. Flak 40, Flak I 42, Flak II 55, Flak Artillery 35, Swarm (MISSILE_CHARGEGUN) 31 (only BURST blueprints in the data carry `<radius>`). Check: wiki lists 89.59 % in-room for Adv. Flak on a 2x2 room; area-uniform sampling gives 89.6 % (radius-uniform would give 94.5 %). Sources: ftl.fandom.com "Flak (Weapons)" ("Understanding flak accuracy"), vigaroe.com/Analyses/FTL/Flak, subsetgames forum weapons spreadsheet. Fake pieces (`<projectile fake="true">`, 3/3/6/7 per volley): drawn with the real ones (`Battle::fakeShots`, own list, own counter-hash RNG), same radius disc, stop at an up shield bubble, fly on when outside rooms; purely cosmetic, never roll evasion, hit, damage or make sounds/text. UNVERIFIED deviation: the wiki says fake flak can be evaded (extra MISS notices) and distracts / collides with defense drones; deliberately not simulated. UNVERIFIED: Flak Artillery reportedly picks a random room per shard first (Reddit observation), not implemented. |
| Chain (`<boost>` cooldown): cooldown −`amount` per volley, up to `count` volleys; reset when depowered | XML |
| Chain (`<boost>` damage): each consecutive volley adds `amount` × boost (up to `count`) to ion for ion weapons (Chain Ion), else to damage; applies to shield ionization and the Zoltan shield too | XML + wiki |
| Charge (`chargeLevels` > 1): stores up to N volleys. Aimed with ≥ 1 stored: fires the stored volleys now. Aimed while empty: waits for a full charge | XML; partial charge can be fired early: wiki "Laser (Weapons)". Aimed-while-empty wait UNVERIFIED |
| Bombs: teleport (0.8 s), no evasion roll, ignore normal shields, blocked by Zoltan shield (shown caught on the bubble where the line from its centre through the room meets it, flash there; drawing UNVERIFIED) | wiki (GOG forum "Do all bombs bypass shields", vigaroe "FTL Weapon Analysis: Bombs") |
| Lockdown (`<lockdown>`, `BOMB_LOCK`): a hit seals the room for 12 s (wiki "Bomb (Weapons)", ftl.fandom.com (web.archive.org copy); same as the Crystal power) (docs/mechanics/crew.md); can also be aimed at the own ship (docs/controls.md); a hacking drone attached to a system seals its room too | XML + game tooltip, time from wiki |
| Heal / repair bombs (bomb with `damage` ≤ 0, `ion` ≤ 0 and negative `persDamage` or `sysDamage`): aimed at a room on the own ship (green marker), land after 0.8 s, no flight | XML + wiki |

Weapons depowered by system damage or ion (`WeaponState::autoOff`) re-power by themselves in slot order
once the system's usable power and the reactor allow (a weapon that doesn't fit holds back the later
ones). Weapons the player turned off stay off. UNVERIFIED.

## Defenses

| Rule | Value |
|---|---|
| Shield layers | `power / 2`; recharge 2 s per layer, ×(1 + 0.166 per layer above 2) for 3+ layer systems (wiki "Shields": 2 / 1.72 / 1.5 / 1.33 s; formula from the Multiverse wiki), manned ×1.1. Power goes on and off in pairs (no 1 or 3 bars); an odd usable bar after damage or ion stays unpowered and only buffers damage | user-reported original behaviour
| Evasion | engines power → 0,5,10,15,20,25,28,31,35 %; +5 manned pilot, +5 manned engines; unmanned pilot: level 1 = 0, level 2 = 50 %, level 3 = 80 % (autopilot); 0 if engines/pilot unpowered or hacked; cloak +60 |
| Crewless (AUTO) ships count all stations as manned |
| Zoltan shield (`ENERGY_SHIELD` aug) | 5 points (flagship stage 3: 12), absorbs weapon and hazard damage; fully recharged by a jump (augment gained since the last jump: full from the next fight); enemy ships are rebuilt full when met again (wiki "Zoltan Shield", ftl.fandom.com (web.archive.org copy)) |
| Zoltan shield vs boarding | blocks teleporting, mind control and hacking; boarding and hacking drones are destroyed on contact, shield unharmed. `ZOLTAN_BYPASS`: crew / bomb teleport and mind control go through. Event boarding parties start aboard (wiki "Zoltan Shield"). Teleport recall is not blocked (UNVERIFIED) |
| Zoltan shield hit (`superShieldHit`; wiki "Zoltan Shield") | damage + chain boost; ion weapons (ion, no damage) 2 × (ion + boost); bombs with no hull damage (Small, Breach, Fire, Lockdown, Healing Burst, Repair Burst) are stopped and take nothing from it, like boarding drones (user decision 2026-12-18; the wiki only lists the last four as having no effect); the Ion Bomb counts as ion (8); any other hit at least 1 (healing non-bombs 0) |
| Zoltan shield vs beams (wiki "Zoltan Shield", "Drone Control") | 2 × damage once per swipe, whatever the rooms; Anti-Bio / Fire / Artillery 2. Drone beams not doubled: Beam I and Fire Drone 1, Beam II 2 (by blueprint name `DRONE_BEAM2`, its damage is 1). If the shield breaks, that room is spared and the swipe goes on against regular shields / hull. Both beam ticks at first room contact: UNVERIFIED |
| Zoltan shield vs ion resist (wiki "Zoltan Shield") | Reverse Ion Field: 50 % per copy (2 = always) that an ion hit / pulse does nothing to the super shield. Game bug reproduced: a resisted ion shot (not bomb) with no regular layer up goes through and hits the room |
| Shield Overcharger (`SHIELD`) | +1 Zoltan point after 8 / 10 / 13 / 16 / 20 s at 0..4 points, up to 5; timer resets when unpowered; points beyond the augment are lost on a jump (wiki "Drone Control", "Zoltan Shield"). Blueprint `cooldown` unused |

## Projectile paths

Observed in the original (screen recording): a shot leaves the gun along the barrel and flies off its
own view; it then re-enters the target's view from some direction, flies straight at the aim point and
is stopped by shields where that line meets the shield bubble (a white crescent flash there). Following
shots of a volley can come from other directions.

| Rule | Value |
|---|---|
| Out leg | `outTime` along the mount's barrel (rotated mount: right, else up) to the edge of the shooter's view |
| In leg | from `inAngle` (uniform 0..2π, counter hash, not the sim RNG) at `inDist` = 2·max(a,b)+120 grid px, straight to the aim point in `inTime` (UNVERIFIED angle range / speed) |
| Shield ellipse | ELLIPSE semi-axes (a,b); centre = room-bounds centre + ELLIPSE (x, y) + (0, VERTICAL) (UNVERIFIED fit: enemy layouts have ELLIPSE y ≈ −VERTICAL) |
| Shield check | at the ellipse crossing (`shieldF` of `inTime`): blocked there if shields would stop it (evasion rolled first, as before); otherwise resolved at the aim point. Aim points outside the bubble: checked at arrival. A shot that crossed while the bubble was down is stopped where it is as soon as a layer (or a Zoltan shield) comes up before it lands (UNVERIFIED: the original may only test at the crossing) |
| Sprites | rotated to the flight direction (free-angle sprites); missed shots fly on along the same line |
| Not changed | drone shots (from the drone), beams (sweep), bombs (teleport) |

## Drones

Deploying costs one drone part; a deployed drone survives depower/repower until destroyed or until a jump.
A jump retracts every deployed drone and switches all drones off (`Ship::onJump`; the Drone Recovery Arm
refunds the parts of deployed ones). Nothing relaunches by itself and no part is spent on a jump: the
player powers a drone on again (1 part) when wanted. (Requested behaviour; the previous rule was an
automatic relaunch at the next fight for a part each.) UNVERIFIED against the original.
Drone power comes from the drones system like weapons.
`BOSS_DEFENSE_2` (no `<target>`, `<level>2</level>`) is parsed as a Defense Mk II that also shoots lasers
(`parseDrone`, UNVERIFIED).
A drone shot down while still powered is rebuilt and relaunched after 10 s for 1 drone part (boarding
drones excluded; 10 s and 1 part: wiki "Drone Control", ftl.fandom.com web.archive.org copy; the boarding-drone
exclusion is UNVERIFIED).

| Type | Behaviour (UNVERIFIED rates) |
|---|---|
| COMBAT | orbits enemy, fires its `weaponBlueprint` every `30 / speed` s (speed 15 → 2 s) at AI-picked rooms |
| DEFENSE | shoots one incoming projectile per `cooldown`: target MISSILES = missiles, `drone_targetable` weapons, hacking & boarding drones; LASERS also lasers/flak (50 % hit); DRONES (anti-drone) destroys enemy Combat, Defense and Shield drones, one per shot. A shot is engaged once it is 0.75·`shieldF` into its approach leg (on screen, short of the shield bubble), not at the off-screen start of the leg; the kill shows an explosion where the shot was (UNVERIFIED timing). One kill per cooldown per drone: with shots flying ~1.1 s, a Mk II (0.88 s) can take 2 of a 3-shot burst, never all 3 |
| SHIP_REPAIR | +1 hull per 3 s, 5 hull then used up |
| REPAIR (internal) | walks to a damaged system's room, then repairs it at 2× crew rate |
| BATTLE (internal, anti-personnel) | walks to a room with intruders, then 9 hp/s to them |
| BOARDER | launched (2 s) at a random system room, breaches it, then acts as a 150 hp fire-immune intruder (1.2× melee); lost when killed or depowered |
| BOARDER (`BOARDER_ION`) | lands as race `drone_boarder_ion`: 150 hp, never fights crew (defenders can kill it). Adds 1 ion bar every 3 s (`kIonIntruder`) to the system in its room, defenders or not. Once that system is fully ionized it walks to the nearest system that isn't; with nowhere to go it stays and refreshes the ion. Rate matches the wiki "Drone Control" average (3 ion per 8.2–10 s pulse); the original pulses in bursts, stuns enemy crew 6 s and then moves (not modelled). Walking rules UNVERIFIED |

Repair and anti-personnel drones walk at crew walking speed from the drone bay (or their last room), distance
measured room centre to room centre along x + y (no path through doors); Drone Reactor Booster +25 %
(`Ship::droneArrive`; speed UNVERIFIED).

## Hacking (AE)

Launch: needs a powered hacking system and one drone part; the drone flies 2.5 s and attaches to the
chosen system room (defense drones can shoot it, Zoltan shield bounces it). Pulse: when the hacking system
is charged (20 s, wiki "Hacking", ftl.fandom.com (web.archive.org copy)) the attached system is hacked for 4 / 7 / 10 s by hacking level.
Effects while hacked: shields drain 1 layer per 2 s (wiki "Hacking") and don't recharge; engines/pilot → 0 evasion; weapons lose
charge; oxygen drains; medbay hurts (13 hp/s, wiki "Medbay"); drones idle; cloak/teleporter/hacking can't activate (cloak ends).
Fight over (a ship destroyed, a crew dead, jump away / `Battle::stop`): both ships' hacking drones are
gone at once, hack pulses end, the hacked room and hacked doors unlock (`Battle::clearHacks` →
`Ship::clearHacks`). UNVERIFIED (observed expectation: the hacker's destruction ends its hack).

## Boarding (teleporter)

Send: crew standing in the teleporter room (not walking) are moved into the enemy ship's crew list at the
chosen room. Requires a charged teleporter (20 / 15 / 10 s by level) and no enemy Zoltan shield.
Recall: brings every own crew member back (needs a charge), also when the teleporter room is occupied
(observed in the original: retrieving works while charged, whoever stands in the room). Returning crew take the teleporter room's free
tiles, the rest the nearest room (by centre distance) with space (placement UNVERIFIED: the original stacks them in
the room and lets them walk out). Crew left aboard a destroyed ship die.
Intruders: fight any hostile in the same room; with no defenders they sabotage the room's system
(0.12 bars/s) then walk to the nearest intact system room. Melee 6 hp/s × race (mantis 1.5, engi 0.5).
Medbay heals only own crew.

## Cloak / battery (UNVERIFIED)

Cloak: 5 s per cloaking level, +60 evasion, enemy weapons stop charging, recharge 20 s. Hacking/ion ends it.
Firing a non-beam weapon while cloaked: each weapon fired costs 1 s per cloak power level = 20 % of a full
cloak (wiki "Cloaking", ftl.fandom.com (web.archive.org copy)); Stealth Weapons (`CLOAK_FIRE`) removes it.
Battery: +2 reactor per battery level for 30 s, recharge 20 s; when it ends, systems drop power from the end.

## Enemy AI

Every 0.5 s: power shields, weapons (borrowing medbay/oxygen power when safe), engines, drones, other
systems; retarget weapons whose target system is destroyed (lasers prefer shields, missiles prefer weapons,
ion always shields); aim heal / repair bombs at the own room with the highest score (crew HP missing +
40 per system damage point) if ≥ 30, else hold; cloak (see below); hack a uniformly random system of the player ship (wiki "Hacking": completely random per drone; not while a Zoltan shield is up or the target is cloaked) and pulse when
ready; mind control only if not automated (wiki: fails for automated ships); board with 2 crew when ≥3 crew and the teleporter is charged. Crew: everyone but the pilot rushes
intruders; hurt crew (<35 %) go to the medbay; idle crew repair unattended damaged systems then return.
The same AI can drive the player ship (Developer menu / `FTLPSP_AUTOPLAY=1`) for automated tests.

## Enemy generation

From the blueprint: systems with `start="false"` may install from sector 3; ~2 extra system levels per
sector (shields capped at 2 + sector); weapons/drones drawn from `load=` blueprint lists to fill the
weapons/drones system power (max 4 weapons / 2 drones or `count`); reactor sized to power everything;
crew `amount` + up to sector/2 extra (≤ `max`). Real FTL scaling also depends on difficulty and events (M6).

### Enemy cloak (wiki "Cloaking"; timings UNVERIFIED)

- The enemy cloak starts charged and fires at once at fight start ("enemies will use their cloak
  immediately"). Later uses: when ready and a player weapon is >90 % charged with a target, or a
  non-beam player shot is in flight (evasion is rolled on impact). Checked every tick, not on the 0.5 s AI
  beat (a charged, aimed weapon fires in the same tick, so the old beat check usually missed it).
- Per fight the enemy randomly either fires freely while cloaked or holds fire (wiki); fixed for the fight.
- Firing while cloaked shortens it (existing rule).
- So against a cloak-equipped enemy the player's powered weapons sit at 0 for the first 5/10/15 s
  (cloak level 1/2/3) of the fight. That is the original rule ("Weapons and artillery systems stop
  charging and cannot target a cloaked ship"), not a bug; a PSP player read it as "weapons don't start
  loading for a few seconds" because nothing showed the cloak. Cue: the cloak art (see "Cloak visuals").
  The earlier placeholder cues (blue weapon bars while paused, a "Enemy cloaked" toast) were removed:
  the game data has no such text (only the tooltip `tooltip_cloaking_enemy`) and a reference screenshot
  of the original with a cloaked enemy shows ordinary weapon bars. Test: `tests/test_combat.cpp` "fight start".

### Cloak visuals (reference screenshots of the original; timings UNVERIFIED)

- Art: `img/ship/<cloakImage>_cloak.png` (blueprint `<cloakImage>`, else the hull `img` name; all ships,
  enemies included, have one in `img/ship/`), placed at hull image origin + layout `<offsets><cloak x y>`.
  Packed by the converter at 0.375 like other world art (T8, 15-40 KB each).
- Player cloaked: the hull fades out completely, the outline art (grey/white lines, faint teal fill) is
  drawn tinted cyan; rooms, crew and the shield bubble stay visible.
- Enemy cloaked: the hull stays ~55 % visible under the untinted outline art; rooms, walls, doors and
  system icons stay drawn (user-reported original look), but the rooms are dark (no crew, fires etc.)
  unless our crew is aboard (wiki "Cloaking": no view of a cloaked ship's interior; sensors don't help) -
  then those rooms show as usual.
- Fade in / out over 0.5 s (UNVERIFIED). Weapon art fades with the hull.

### Floating text (img/numbers)

- MISS (`text_miss.png`): every `Battle::Event::Miss` - a dodge (evasion roll) or a flak shard landing
  outside every room - at the aim point over the target ship, both ships. The missed shot flies on.
  UNVERIFIED for stray flak (the wiki says fake flak pieces can also show MISS; we don't simulate that).
- Hull damage: the hull damage of each hit (`Event::amount`, after Hull Laser doubling) as
  `Text_<d>_L.png` digits at the impact point, both ships; nothing for 0-hull-damage hits (ion, bombs).
  Colour: the art as stored (white, black outline), no tint (UNVERIFIED). `Text_plus` / `Text_minus`
  unused (no known use).
- RESIST (`text_resist.png`): a hit whose hull damage Rock Plating (`ROCK_ARMOR`, 15 %) negated.
- Motion: rises ~14 px (screen, unzoomed) over 1.2 s, full opacity for the first half, then fades
  (UNVERIFIED). Drawn at the converted 0.5 size (x2 when zoomed).

### Evasion check (sector-1 scouts)

- Measured (sandbox autoplay, 24 seeds each, `FTLPSP_SEED` now also varies the sandbox fight seed):
  FED_SCOUT shows 15 % (engines 1 = 5 + manned pilot 5 + manned engines 5), dodged 20/166 = 12 %;
  MANTIS_SCOUT 15 %, 21/167 = 12.6 %; ROCK_SCOUT 20 %, 28/216 = 13 %; REBEL_FAT 25 %, 50/213 = 23.5 %
  (lower than shown because hits on pilot / engines lower evasion mid-fight). The roll uses the target's
  evasion; beams, bombs and Crystal Vengeance shards never roll. Autoplay logs `dodged N/M` per ship.
  Earlier "they never dodge" reports: misses had no visual cue (sound only); now MISS text shows.
- Test: `tests/test_combat.cpp` "dodges about its evasion" (20 % ship, 384 shots, 19.8 % dodged).

### Weapon charge at fight start

- `Ship::resetForCombat` zeroes every weapon's charge; powered weapons then charge from the first tick
  of the fight (no warm-up, no dependence on a target). The sim is paused while the event dialog is
  open, so nothing charges before the fight starts. Weapons do not keep their charge across the jump:
  the Weapon Pre-Igniter ("Weapons are made immediately available after an FTL jump", wiki
  "Augmentations") would be pointless otherwise. Whether the original zeroes at the jump or at the
  fight start makes no difference in practice (UNVERIFIED).
- The enemy-cloak pause is applied one tick late (Battle::tick sets it before the AI cloaks): one
  1/60 s tick of charge, negligible.
- A Hacking system needs a drone part: generated ships with hacking get >= 2, bosses (not generated) get 2
  at battle start (UNVERIFIED count). Battle start logs `enemy specials (id:power/level)`.

## Mind control (AE)

`Battle::mindControl(side, ship, room)`; rules from the FTL wiki "Mind Control":

- Needs the system charged (20 s). Picks a random valid crewman in the room on either ship: an enemy
  of the user (not a Slug, not a drone, not already controlled by the user), or, for the player only,
  one of its own crew under enemy control, who is freed (any level frees). The enemy can't free its
  crew from the player's control.
- Lasts 14 / 20 / 28 s at system level 1 / 2 / 3 (the system holds no charge meanwhile, then
  recharges). Level 2: +15 hp, +25 % fight damage; level 3: +30 hp, +100 %. Ends early when the
  controller's system loses power, and at the end of the fight.
- Blocked by the target ship's Zoltan shield unless the user has `ZOLTAN_BYPASS`. The player needs to
  see the room (sensors 2+, or own crew in it); the enemy doesn't.
- Implementation: the crewman's `owner` becomes the controller's side (`Crew::mind`, `mindOwner`), so
  the existing intruder / boarder AI drives it: on its own ship it fights its old crewmates and
  sabotages systems. It can't be given orders. Crew counts (crew-dead results, achievements, saves)
  use the real side (`Crew::trueOwner()`). Only the player can teleport mind-controlled crew.
- Drawn tinted purple. Controls: L+R+→, then a room on either ship (X).
- AI (enemy, autoplay): uses it as soon as it's ready on the room with the most enemy crew; autoplay
  frees its own crew first.

## Not implemented yet

Drone pathing through doors, defense-drone
accuracy vs fast lasers beyond a flat roll, crew skills.

## Placed weapon targets

Each aimed weapon's target room shows the game's crosshair art (`img/**/…crosshair…placed…`, found by
name at start, logged as `targetart:`; fallback `img/mouse/mouse_crosshairs_valid.png`), greyed while
the weapon is unpowered, green (own art or tinted) for heal / repair bombs on our ship, with the
weapon's number beside it. Art names UNVERIFIED (picked without the data at hand).
