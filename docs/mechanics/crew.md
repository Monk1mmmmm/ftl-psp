# Crew movement (M4)

Implementation: `src/game/ship_state.cpp`.

- Pathing: BFS over tiles. Inside a room 8-neighbour (diagonal only if both orthogonal tiles are in the room);
  between rooms only orthogonally through a door. (design choice; FTL pathing details UNVERIFIED)
- Destination slot: the room's station slot first (if the room has a manned system and it's free), else first free
  tile row-major. Tiles are reserved by destination so two crew of the same side never target the same tile
  (sides have separate slots, see "Room slots and melee").
- Walk speed: 60 grid px/s (~1.7 tiles/s). UNVERIFIED — tune against PC.
- Doors auto-open while crew pass (0.6 s), independent of player-forced open state (exceptions: Doors below).
- Manning: crew standing on a station tile faces the station direction and plays `<race>_type_<dir>`.
  Stations: pilot, engines, weapons, shields, sensors, doors. Bonuses (docs/mechanics/combat.md): pilot +5 evasion
  (and full engine evasion), engines +5 evasion, weapons +10 % charge speed, shields ×1.1 recharge. None for
  sensors / doors; no crew skills.
- Initial crew placement: pilot, engines, weapons, shields stations, then one per other room. Placeholder.

## Boarders

- AI-side boarders (and boarding drones, and mind-controlled crew) sabotage the system in their room
  while no defenders are there, then walk to the nearest room with an intact system.
- Boarders of the side a person plays (our crew aboard the enemy; `Ship::setHoldIntruders`, set by
  `Battle::tick` from the side's AI flag) sabotage the system they stand in and fight, but never walk on
  their own: they wait for orders like crew at home (as in FTL). Boarding drones keep walking (no orders).
  Source: observed behaviour of the original (user-reported); confidence high.
- Orders (docs/controls.md): R tap alone selects all our boarders and puts the D-pad on enemy rooms;
  ✕ on an enemy room moves the selected boarders there, or (none selected) selects ours in it; ○ deselects;
  L brings the D-pad home. Boarders are drawn in their normal colours (no red / green owner tint).

## Auto-manning

`Ship::autoMan` (called from `Ship::tickJobs` for idle crew), `Crew::holdTile`.

| Rule | Value / behaviour | Source |
|---|---|---|
| Who | own-side crew (mind-controlled crew count for their controller), not drones, standing idle: not walking, working (fire / breach / repair), fighting, punching, stunned or already manning | observed in the original (user report); exact trigger UNVERIFIED |
| What | walks to the free console tile of a manned system in its room (pilot, engines, weapons, shields, sensors, doors; slot and direction from the layout data) | observed |
| One per console | the console tile is reserved by the first crewman heading there (same per-side reservation as other slots) | |
| Take over | when the console crewman leaves (any order) or dies, the next idle crewman in the room walks over | observed |
| Priorities | hazards / repairs in the room come first; manning follows when the job is done | our order, UNVERIFIED |
| Intruders | never man consoles | observed |
| Return to stations | crew sent to their saved tile keep it even if the console is free (`holdTile`), until their next order, job or fight | our choice so saved stations stay as saved; UNVERIFIED |

Both ships use the same code. Tests: `tests/test_crew.cpp` (`autoManForSide`).

## Repair progress reset

Partial system-repair progress (`SystemState::repairProgress`) is cleared when no crewman and no repair
drone worked on the system since the previous job tick (`Ship::tickJobs`, `repairActive` flag), e.g. the
crew left the room. Confidence: matches the requested behaviour; original timing UNVERIFIED.

## Room slots and melee

`Ship::tileReserved` (per side), `Ship::tickFights`, `Ship::crewDrawX`; render in `ShipView::draw`.

| Rule | Value / behaviour | Source |
|---|---|---|
| Slots | each side (`Crew::owner`) has its own slot per tile: a 4-tile room holds 4 crew AND 4 intruders. Crew walk into a room full of intruders and take free slots of their own side; a 5th of a side is refused / placed elsewhere | observed in the original (user playtest). Wiki "Boarding" only says they fight when in the same room |
| Who fights | standing (not walking), unstunned crew with a hostile in the room; target = hostile on the same tile, else the nearest one | wiki "Boarding" (same room = fight); target choice our own, UNVERIFIED |
| Facing | toward the target's drawn position; a pair on one tile faces each other | observed |
| Shared tile drawing | the ship's own side drawn `kShareOffset` = 8 grid px left of the tile centre, the other side 8 px right; the hostile's health bar 3 px higher | offset matches "slight offset" seen in the original; exact value UNVERIFIED |
| Melee anim | `<race>_shoot_<dir>` (data/animations.xml; 3 frames, 1 s) and a `crewLaser` bolt flying shooter -> target in the second half of each cycle | anim names from the data; bolt timing UNVERIFIED; races without shoot anims (drones) use their type anim |
| Door breaking / sabotage anim | `<race>_punch_up` when facing up, else `_punch_down` (the data has no left/right punch) | which anim the original uses for these is UNVERIFIED |
| Mind-controlled crew | counted on the controller's side (`owner`) for slots and fights | UNVERIFIED |

Both ships use the same code (player ship with enemy boarders, enemy ship with our boarders).
Tests: `tests/test_crew.cpp` (4 + 4 in a 2x2 room, walking into an occupied room, both sides of each ship).

## Doors (FTL wiki "Door System", "Boarding", "Hacking"; ftl.fandom.com (web.archive.org copy))

| Rule | Value / behaviour |
|---|---|
| Blast level | door system usable level, +1 if manned; boarders must break closed doors at level 2+ |
| Break time (one crewman, fight ×1) | level 2 / 3 / 4+: 8 / 12 / 18 s (wiki "Door System": 8 / 12 / 18 hits on Normal, about one attack per second; Hard 6 / 10 / 15, Easy 12 / 16 / 20); rate = fight multiplier, floor 0.5, several crew add up (UNVERIFIED) |
| Broken door | stays open 7 s, then closes at full strength (wiki "Door System") |
| Hacked door system | all doors locked; the ship's own crew must break them as level 3 blast doors; boarders (hacker's side) pass (wiki "Hacking") |
| Door control | needs a usable, unhacked door system (ships without one: always allowed); UI "Door system offline" |

- "Boarders" = any crew hostile to the ship.
- Door strength by difficulty: not modelled (Normal values used).
- Not modelled (wiki): door health reset on each hack pulse / lockdown; enemy ships' broken doors stay open.

## Lockdown

- A room is sealed while a lockdown bomb's timer runs (docs/mechanics/combat.md) or a hacking drone is
  attached to its system (game tooltip "Lockdown a system room...").
- Sealed: no crew (own or boarders) walks in or out; they wait at the wall.
- Locked rooms are drawn with the game's crystal lockdown art (`ShipView::pickLockdownArt`: the best
  match by name among animations.xml anims with "lockdown" / "crystal" + "shard", else an `img/` image
  named "lockdown"; lockdown bomb weapon art skipped; logged `lockdownart:`). Shards encase the room
  (user-observed: an animation of crystals encapsulating the room) along all four walls every ~12 ship px, the anim grows once, holds its last frame and runs back in the last
  0.5 s; art bigger than a tile is stretched over the room. Over a faint light-blue coat. Placement
  UNVERIFIED (observed: crystal clusters along the sealed room's walls); no art → the old drawn rim.
- Zoltan death blast (`explosion_big1_strip10_green`, 10 frames / 0.5 s) is fitted into one tile and is
  hidden in rooms we have no sensor vision of.

## Race abilities

### Crystal lockdown power (wiki "Crystal"; game text `crew_crystal_power_1`, `button_lockdown`)

`Ship::crystalLockdown`, AI in `Battle::aiCrew`.

| Rule | Value |
|---|---|
| Effect | the room the Crystal stands in is sealed (`Ship::lockRoom`) |
| Duration | 12 s (wiki). The lockdown bomb uses the same 12 s |
| Recharge | 50 s from activation (wiki); instant on jump (wiki; crew in the clone bay keep theirs) |
| Not usable | while stunned or recharging; by mind-controlled crew for the player (UNVERIFIED) |
| AI | any AI-side Crystal (home or boarding) with 2+ hostiles in its room, if not already sealed (our choice) |
| Controls | L + Select (docs/controls.md); readiness shown in the hint bar |

Not implemented: breaking the coating, blocked manual door control, door health reset; ordering our
own boarders (they can still use lockdown: L + Select on their room); recharge is not stored in save files.

### Slug telepathy

See docs/mechanics/sensors.md. Mind control immunity: `crew_slug_power_2`.

## Zoltan power

| Rule | Value / behaviour |
|---|---|
| Free bar | each own Zoltan standing (not walking) in a non-subsystem room gives 1 yellow bar, up to the system's usable level; counted in `power`, not in the reactor (`SystemState::zoltan`); drawn on top of the green reactor bars |
| On arrival | the Zoltan bar *replaces* a reactor bar: total `power` stays, reactor cost drops by one (shields at 2 stay 2 = 1 reactor + 1 Zoltan, never jump to 4). `power` is only raised when it is below the Zoltan count (unpowered / ionized system; a lone Zoltan fills the odd shield buffer: wiki "Zoltans"). Weapons / drones: no automatic power (slots); the Zoltan bar pays first when a weapon / drone is powered (a 3-power weapon with one Zoltan and nothing powered costs 2 reactor bars), and an unused Zoltan bar shows lit in the system column (user report, matches the original) |
| Locked room | a Zoltan ordered out of a locked room (hacking drone / lockdown) waits at its doors and keeps powering it until it can leave (UNVERIFIED); the bar returns as soon as the hack ends |
| Ion | Zoltan bars hold against ion: each Zoltan cancels one ion bar of its system (two Zoltans in a shield room at 2 shield layers, fully ionized: one layer stays up). Capped at the undamaged, event-allowed level (`SystemState::working`) (user report) |
| Not modelled (UNVERIFIED) | cooldown-lock "cleaning" of activated systems, slot priority of Zoltan power in weapons/drones |
| On leaving | if the reactor can't cover the bar, that system loses power; a weapon cut this way is flagged `autoOff` (re-powers, docs/mechanics/combat.md) |

## Suffocation by race

Crystal crew take 0.5× suffocation damage (FTL wiki "Crystal", ftl.fandom.com (web.archive.org copy)).

## Clone bay (AE; FTL wiki "Clone Bay", ftl.fandom.com (web.archive.org copy))

`Ship::queueClone` / `tickClones` / `reviveClone` / `onJump`, `Battle::handOverDead`.

| Rule | Value / behaviour |
|---|---|
| Queue | dead own crew (not drones), cloned one at a time, oldest first |
| Clone time | 12 / 9 / 7 s by usable level, while powered and unhacked |
| Revived | full hp, in the clone bay's room (another room if it is full) |
| Off or hacked | the newest queued clone is erased every 3 s (game text "OFF: Dead crew will die forever") |
| Died on the other ship, or went down with it | cloned at home (wiki "wristband"; explosion case UNVERIFIED) |
| Jump | a working bay (powered, usable, unhacked) finishes its queue; otherwise the queue is kept (wiki: loss progress carries over). Living own crew heal 8 / 16 / 25 hp by capacity − damage − ion, no power needed; fully ionized: no heal |
| In combat | no heal |
| No clone bay | death is permanent; losing the system (swap to medbay) drops the queue |
| All crew dead | still game over, whatever is queued |

- No skill loss (no skills modelled). The queue is saved (docs/formats/save.md). HUD: "Cloning n" with a progress bar.

## Oxygen without an oxygen system

Sources: ftl.fandom.com "Boarding" (via web.archive.org): "Boarding Auto-ships requires suitable crew and/or
systems: these ships lack oxygen. Using Lanius is safe, while sending other races can pose a risk to them."
"Oxygen": suffocation at <=5 % O2, 6.4 HP/s; fires die below 10 % O2; pink/red tint = low O2, red lines = <=5 %.
Data: `AUTO_BASIC`, `AUTO_ASSAULT` (+ `_DLC`) in autoBlueprints.xml are the only ship blueprints without an `<oxygen>`
system (checked over blueprints/autoBlueprints/dlcBlueprints[Overwrite]). Lanius ships do have one.

Implemented (`Ship::resetOxygen`, `tickOxygen`, `startFire`):
- No oxygen system: every room is 0 % from the start and stays 0 % (no leak/refill/door flow). Boarders suffocate
  at the normal rate; Lanius and drones are unaffected (needsO2 = false).
- Rooms below 10 % O2 do not ignite (a fire there would starve out within 2–6 s, docs/mechanics/fire.md).
  UNVERIFIED: the original may let a fire start and starve; only the "dies out" part is from the wiki.
- Rendering uses the normal low-O2 tint, so every room shows the full red tint. UNVERIFIED: whether the original
  draws airless auto-ship rooms with the red hazard hatch rather than a flat tint.
- Installing an oxygen system later (event) refills from 0 as usual. Previously these ships started at 100 % and
  leaked 0.4 %/s, so boarders had ~4 minutes of air.

## Skills

Wiki "Crew skills" (ftl.fandom.com, web.archive.org copy, Dec 2025). Code: `skillStep`, `Crew::skillLevel`, `Crew::addXp`,
`Ship::awardManner`. Enemy crew never train (`Crew::addXp` ignores them); drones neither.

| Skill | XP per level (human) | Level 0 / 1 / 2 (mastery) when manning | XP source |
|---|---|---|---|
| Piloting | 15 (13) | evasion +5 / +7 / +10 | +1 per dodged shot while manning the pilot seat (not cloaked) |
| Engines | 15 (13) | evasion +5 / +7 / +10 | same, at the engines console |
| Shields | 55 (50) | recharge x1.1 / 1.2 / 1.3 | +1 per shot the bubble absorbs (ion: none) |
| Weapons | 65 (58) | charge time -10 / -15 / -20 % | +1 per weapon fired (a burst once) |
| Repair | 18 (16) | repair speed x1 / 1.1 / 1.2 (also fires, breaches) | +1 per system level the crewman finishes |
| Combat | 8 (7) | melee / sabotage damage x1 / 1.1 / 1.2 | +1 for a killing blow on a crew member, or per system level sabotaged |

- Level 1 at one step of XP, level 2 at two steps (the wiki gives one XP value per level; cumulative reading is ours, UNVERIFIED).
- A clone loses 20 % XP in each skill (only 1 point of Combat) (wiki).
- Event `<crewMember all_skills="N">`: every skill starts at level N (the wiki does not describe it; ours).
- Save: `crew` lines carry six XP numbers after the station tile (older saves have none).
- UI: ship screen crew card lists the six skills with the game's `img/people/skill_*_white.png` icons (white / green /
  gold by level) and an XP bar; the power HUD marks each mannable system with `img/systemUI/manning_*` (outline: empty,
  white: manned, green head + star: level 1, gold head + two stars: mastery).

## Dismissing crew (ship screen)

Source: the game's UI text (`crewbox_dismiss` "DISMISS", `confirm_dismiss` "The crew will be gone forever. Are you
sure?") and observed behaviour. Code: `Run::dismissCrew`.

- The crewman is removed from the ship for good (`Ship::removeCrew`); the ship view reloads (`shipChanged`).
- The last own crew member cannot be dismissed (it would end the run). UNVERIFIED (ours; the original keeps the
  button but a crewless ship loses).
- Not allowed during a fight (enemy present). UNVERIFIED: the original may allow it; ours avoids shifting crew
  indices that the fight / view selection still use.
- Not a crew loss: `RunStats::crewLost` and score / achievement counters are untouched. UNVERIFIED.

## Hired crew: skills (events, stores)

Code: `Run::rollHire` / `Run::hire` (`src/game/run.cpp`). A crewman an event or a store offers is rolled when the
offer is made (event: when the dialog opens, like the resource amounts), so the preview shows the exact name, race
and skills the hire gets. Event `<crewMember>`: `all_skills="N"` sets every skill to level N; the per-skill
attributes `pilot= engines= shields= weapons= repair= combat=` set single skills (game data). Without them:

| Rule | Value | Confidence |
|---|---|---|
| Untrained or trained in 1–2 skills at level 1 or 2; trained crew more common near the end | wiki "Skills" | wiki |
| Trained chance 8 % x sector; two skills 35 %; each trained skill at level 2 with chance sector/16 | our numbers | UNVERIFIED |

Event previews show the hire as in the original: crew sprite, name, skill icons (green level 1, yellow mastery).

## Jobs

- Crew at work play `<race>_fire_<dir>` (extinguishing, facing the fire) or `<race>_repair` (breaches, systems);
  `Crew::workKind` 1 fire / 2 breach / 3 system. Partial repair progress is lost when nobody worked on the system
  since the previous job tick (crew left, was interrupted) (`SystemState::repairActive`, requested behaviour; the
  wiki says nothing).

## Sabotage progress bar

While boarders sabotage a system (`SystemState::sabotaged`, set each tick they work on it),
`damageAcc` (progress to the next destroyed bar) shows on the system's highest working bar as red
growing from the right end leftwards: the repair fill mirrored. Player HUD bars; enemy power pips turn
red top-down, and the pips of a system our boarders sabotage are shown at any sensor level.
