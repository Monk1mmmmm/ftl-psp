# Rules audit vs public sources (Dec 2026)

Read-only audit of the hard-coded game rules, with targeting first. Each entry gives the rule, what our code
does (file:line), what the source says (quote + URL), a verdict (OK / WRONG / UNVERIFIED-still / RESOLVED),
a suggested fix and a priority (high = a player would see the difference).

Sources used (clean-room: published notes, wiki text and measurements only, no code):

- FTL wiki (fetched through the MediaWiki API, `https://ftl.fandom.com/api.php?action=parse&page=...`).
  Cited as **wiki "Page"** = `https://ftl.fandom.com/wiki/Page`.
- xftl / Project Wormhole research notes, cited as **xftl doc/name** =
  `https://gitlab.com/znixian/xftl/-/blob/master/doc/name` (prose notes only; no code was read or used).
  The wiki links to these notes as its own sources ("Piloting", "Oxygen", "Crew races (comparison)").
- Mike Hopley's measurements: weapon travel `https://mikehopley.github.io/FTL-weapons-travel/` (its data file
  `weaponsData.js` / `travelTimes.js`), crew speed `https://mikehopley.github.io/ftl-crew-speed/`.
- Game data: `extracted/data/*.xml`.

Line numbers are for the working tree at audit time.

---

## 1. Targeting

### T1. Enemy weapons keep one target room across volleys and for every shot of a volley — WRONG, HIGH

- Ours: the AI picks a target only when a weapon has none or its system is destroyed
  (`src/game/battle.cpp:1060-1068`); `fireReady` copies it into `volleyRoom` (`battle.cpp:166`) and every
  shot of the volley goes there (`spawnVolleyShots`, `battle.cpp:345`). Result: an enemy hammers the same
  room volley after volley until that system is broken; a Burst Laser puts all shots into one room.
- Source: xftl doc/combat-ai, `CombatAI::UpdateWeapons`: "If the weapon is fully charged ... the weapon is
  now fired: Pick the number of target rooms - this is one for each projectile that will be fired, properly
  accounting for the variable number that charge weapons fire. For each shot, call PrioritizeSystem to pick
  a system to fire at, or chose a random room if it returns null." and `PrioritizeSystem` "is called once
  for each shot". xftl doc/artillery: "For burst weapons (eg the flak on Fed C), it picks as many targets as
  required."
- Fix: for AI sides, choose the room in `spawnVolleyShots` per projectile with `pickTarget` (per flak piece
  centre too; per volley of a charge weapon), and drop the sticky `targetRoom` / `sysGone` retarget for the
  AI. Beams keep one aim per firing (start at a room centre, see T20).

### T2. Bombs never roll evasion — WRONG, HIGH

- Ours: `const bool rolls = !bomb && !p.sure && !p.superPassed;` (`battle.cpp:420`); combat.md: "Bombs:
  teleport (0.8 s), no evasion roll".
- Source: wiki "Bomb (Weapons)": "Bombs can miss, but not when targeting your own ship." and "Both these
  weapons [bombs and missiles] ... both ignore shields, and both can be dodged." Wiki "Medbay": Healing Burst
  "can miss enemy ship room due to their evasion". Mike Hopley (weapon travel): "All bombs take 1.7 seconds
  to explode: 0.95 to teleport off your ship (that's when the evasion check happens), and 0.75 to finish
  materialising on the enemy ship and explode."
- Fix: let bombs aimed at the other ship roll evasion (at 0.95 s, see T5); own-ship bombs (`ownBombs_`)
  stay sure hits. Update combat.md and the "Evasion check" note (bombs listed as never rolling).

### T3. Enemy cloak use is threat-triggered; fire-hold choice fixed per fight — WRONG, HIGH

- Ours: `aiCloak` cloaks at fight start, then only when a player weapon is >90 % charged with a target or a
  player shot is in flight (`battle.cpp:961-973`); `aiCloakHold_` is rolled once per fight
  (`battle.cpp:108-112`).
- Source: wiki "Cloaking" (Enemy AI and Cloaking): "At the start of a fight, enemies will use their cloak
  immediately. They will randomly decide whether to fire weapons freely while cloaked, or hold fire until
  cloaking ends; this pattern may change throughout the fight. The enemy always immediately cloaks as soon
  as their cloaking is not on cooldown or when it is at least partially repaired." xftl doc/combat-ai
  (`OnLoop`): "it checks if the ship can cloak (a cloaking system is installed, and it's not on cooldown or
  active). If so, it starts a cloak and randomly sets bFiringWhileCloaked to a true/false value."
- Fix: cloak whenever `systemReady(SYS_CLOAKING)`; reroll the hold-fire flag at every cloak. (Against a
  player with no charged weapons, ours never re-cloaks; the original cycles every 20 s + cloak time.)

### T4. Player-side drones, artillery and boarding drones aim with the autoplay "focus" logic — WRONG, HIGH

- Ours: `pickTarget` for side 0 is the autoplay heuristic (50 % shields, 20 % weapons, ion always shields;
  `battle.cpp:872-887`) but it is also used for the player's combat / beam drones (`battle.cpp:621`), the
  player's artillery (`battle.cpp:184`, Federation cruiser) and boarding drones (`battle.cpp:681`). So the
  player's combat drones and artillery strongly favour shields and weapons.
- Source: wiki "Drone Control": "Offensive drones orbit the enemy ship and attack it repeatedly, targeting
  random rooms" and "you cannot choose which rooms they attack". xftl doc/artillery: "For beam weapons, it
  randomly selects one room and then picks a second room that is as far away from the first room as
  possible. For burst weapons ... it picks as many targets as required." (unique rooms for other types).
- Fix: drones and artillery use `randomRoom()` on both sides (artillery beam: second room = farthest room
  centre); keep the focus heuristic only for autoplay weapon aiming. Boarding-drone landing room:
  UNVERIFIED (random room is the safe default).

### T5. Bomb flight time 0.8 s — WRONG, MEDIUM

- Ours: `kBombTime = 0.8f` (`battle.cpp:15`), used for enemy-bound bombs (`battle.cpp:239`) and own-ship
  bombs (`battle.cpp:1692`).
- Source: Mike Hopley, weapon travel: bombs 1.7 s total, "0.95 to teleport off your ship (that's when the
  evasion check happens), and 0.75 to finish materialising" (`weaponsData.js`: `bombs.all initial_delay 0.95,
  shot_duration 0.75`).
- Fix: 1.7 s, evasion roll at 0.95 s (T2), effect at 1.7 s.

### T6. Every projectile takes the same 1.1 s to land — WRONG, MEDIUM

- Ours: `outTime = 0.5f, inTime = 0.6f` for all shots (`src/game/battle.h:30`); only the shield-crossing
  fraction varies.
- Source: wiki "Weapons": "The travel time of projectile weapons is affected by their position on your ship
  ... The travel time is also slightly randomised, as weapons approach the enemy ship from random
  directions. Different weapons also have different travel speeds: for example, an Ion Blast shot moves at
  half the speed of a Burst Laser shot." Mike Hopley (measured, `weaponsData.js`/`travelTimes.js`): time to
  enemy shields = distance / speed + firing delay, distance mean 46.85 (Engi scout, min 37.2, max 55.2) and
  41.1 (flagship); to player shields 71.95 (Engi cruiser) / 67.95 (Crystal cruiser). Speeds: lasers 60
  (Hull Laser 75 / 90), ions 30 (Heavy Ion 40), missiles 35 (Swarm 45), flak 26, crystal 50. Firing delays
  0.10-0.19 s (Vulcan 0.7). E.g. a Basic Laser reaches an enemy scout's shields in ~0.92 s, an Ion Blast in
  ~1.73 s, flak in ~1.9 s; at the player's ship ~1.34 s / ~2.57 s / ~2.9 s.
- Fix: per-weapon speed (blueprint `<speed>` where the XML has one, else the type defaults above) and
  separate distances for each direction; this changes volley sync (ion + laser no longer land together).

### T7. Beams fly for 1.1 s and sweep in a fixed 1.0 s — WRONG, MEDIUM

- Ours: beams are projectiles with the default 0.5 + 0.6 s flight (`battle.h:30`, `battle.cpp:1625-1628`),
  then sweep in `kBeamSweep = 1.0f` (`battle.cpp:14`).
- Source: wiki "Beam (Weapons)": "They hit the first room instantly, then rapidly track along their path."
  Mike Hopley (`weaponsData.js`): firing delay 0.24-0.34 s, beam duration Mini 0.95, Pike 0.84, Hull 1.25,
  Halberd / Glaive 1.0, Anti-Bio 0.68, Fire 1.75 s.
- Fix: beam starts after the weapon's firing delay (~0.25-0.3 s) with no flight; per-beam sweep duration.

### T8. Beams 60 % blocked when the target is cloaked on arrival — WRONG, MEDIUM

- Ours: `if (side(1 - p.fromSide)->cloaked() && rng_.below(100) < 60) p.blocked = true;  // UNVERIFIED`
  (`battle.cpp:1628`).
- Source: wiki "Beam (Weapons)": "Beams are the only weapons that never miss." Wiki "Cloaking": "beams cannot
  be evaded; once a beam has started to fire, it will continue firing even if you cloak". Wiki "Beam
  (Weapons)": "If a beam weapon completes charging the moment an enemy ship enters its cloak, the beam will
  still successfully fire and potentially damage the ship".
- Fix: remove the roll (with T7 a beam fires instantly, so the case mostly disappears).

### T9. Beam crew damage hits the whole room — WRONG, MEDIUM

- Ours: `tickBeam` calls `takeHit(room, ...)` (`battle.cpp:561`), which damages every crew member in the room
  (`ship_state.cpp:1159-1160`). Anti-Bio Beam therefore clears whole rooms.
- Source: wiki "Beam (Weapons)": "The damage done by a beam to the crew works differently: it's applied when
  a beam first enters the ''tile'' that a crewmember occupies." Wiki "Weapons": "beams only damage crew when
  hitting the tile the crew is standing on".
- Fix: in `tickBeam`, apply hull/system damage per room (as now) but crew damage per tile entered (the
  per-tile walk already exists for fire, `tileKeyAt`).

### T10. Defense drones don't shoot asteroids — WRONG, MEDIUM

- Ours: asteroids are `WeaponType::Laser` without `drone_targetable` (`battle.cpp:1208-1219`), so
  `interceptable` (`battle.cpp:37-45`) lets only a Mk II (LASERS) shoot them.
- Source: wiki "Drone Control", Defense Drone Mark I: "Shoots down incoming missiles, hacking and boarding
  drones, individual flak debris, and asteroids with its laser". Wiki "Environmental Hazards": "Defense
  drones can shoot down asteroids, but will often fail to hit them before the asteroid takes down a shield
  layer."
- Fix: mark the asteroid blueprint `droneTargetable = true`. (Flak: OK, its blueprints carry
  `<drone_targetable>1` in dlcBlueprints.xml; Crystal shards: OK, type MISSILES.)

### T11. Defense Mk II hits lasers 50 % of the time — UNVERIFIED-still, MEDIUM

- Ours: `kDefenseLaserHit = 0.5f` (`battle.cpp:18`), flat roll per laser/ion/flak shot.
- Source: wiki "Drone Control": "It is possible for defensive drones to miss their target ... subject to [the]
  drone targeting glitch" and "They also require approximately a second to acquire a target after being
  deployed". xftl doc/defence-drones: target location is reset to invalid "unless the target location X and
  Y values are both in the range (-150, 450). This is what prevents defence drones from defending the front
  of your ship." No source gives a flat hit rate.
- Fix: keep (documented as ours); optionally model the "front not covered" dead zone and the ~1 s
  acquisition delay after deploy. Note the wiki also says a Mk II may "distract it from shooting a missile"
  (ours already spends the cooldown on a laser, OK).

### T12. Anti-Combat Drone destroys enemy drones outright — WRONG, MEDIUM

- Ours: `target == "DRONES"`: the first deployed enemy Combat / Defense / Shield drone is removed
  (`battle.cpp:625-640`); cooldown from XML (7000 ms, OK).
- Source: wiki "Drone Control", Anti-Combat Drone: "Cooldown: 7000 ms. Stuns Combat, Hacking, and Boarding
  drones with 47.8% chance to destroy them during the 5 seconds stun. Starts fully charged when first
  deployed". Also: "External drones hit by an ion shot are stunned for 5 seconds for each ion damage. Each
  second of stun after the first, they have a 15% chance to be destroyed." Defense / Shield drones are not
  listed as targets ("Stuns combat drones attacking your ship").
- Fix: targets = enemy Combat (incl. beam) drones, hacking drone in flight, boarding drone in flight; effect
  = 5 s stun (drone idle), 15 %/s destroy roll after the first second; start charged.

### T13. Combat drone fire interval `30 / speed` s — WRONG (rate likely too high), MEDIUM

- Ours: `kCombatDroneInterval = 30.0f` (`battle.cpp:22`): Mk I (speed 15) every 2.0 s, Mk II (28) every 1.07 s.
- Source: wiki "Drone Control", Combat Drone Mk I: "Continually attacks the enemy ship with a single laser
  blast, usually slower than normal shield recharge" (shield recharge = 2 s). xftl doc/combat-drone: the
  drone flies to a point on the shield ellipse ×1.15 "at least 90° from the last angle", speed = "blueprint
  times the semi-major axis ... divided by 21.875" px/s, then "waits 0.5 seconds ... and then fires".
- Our estimate from those notes (UNVERIFIED arithmetic): chord ≈ 1.4-2.3 × 1.15 × semi-major, so travel ≈
  35-58 / speed s, plus 0.5 s: Mk I ≈ 2.8-4.4 s, Mk II ≈ 1.8-2.6 s.
- Fix: interval = random chord time + 0.5 s as above (or simply 0.5 + U(35, 58) / speed).

### T14. Hard-mode priority list incomplete — WRONG (minor), LOW

- Ours: `battle.cpp:853-866` (shields, weapons, drones if powered; pilot/engines if evasion > 25; oxygen
  avg < 50 %; teleporter if boarders; cloaking if charged; hacking if drone attached; doors if intruders).
- Source: xftl doc/combat-ai: also "Clonebay: if crew is being cloned", "Mind control: if active",
  "Doors: if there are any intruders or fires", "Backup battery: if active", "Artillery: yes if < 4sec of
  total charge", "Weapons, Drones: if any weapon/drone is powered", "Cloaking: if not on cooldown, nor
  active", "Sensors: never". The 50 / 25 / 25 split and the Easy 20 % / Normal 33 % system chance match
  (`battle.cpp:844-845`): OK. Wiki "Piloting" confirms the >25 % evasion rule.
- Fix: add the missing conditions (doors: fires too; cloaking: also not active).

### T15. Easy / Normal "system" shots pick any installed system — UNVERIFIED-still, LOW

- Ours: on the system branch, a uniform pick over the player's installed systems (`battle.cpp:870`).
- Source: xftl doc/combat-ai: "there's a 33%/20% ... to pick a system to target from the system_targets list
  ... If the selected target isn't present in the player ship, this function also returns null, so if
  you're lacking a system in this list it'll decrease the probability that any given shot is targeted at a
  system." The list contents are not published (not in the XML data).
- Fix: none until the list is known; the effective system-hit rate in the original is ≤ ours.

### T16. Enemy charge weapons always fire at full charge — WRONG, LOW

- Ours: AI fires when `w.charged()` (all levels) (`battle.cpp:152-153`).
- Source: xftl doc/combat-ai: "For charge weapons, randomly set goalChargeLevel between 1 and the maximum
  number of shots the weapon can fire"; wiki "Cloaking": AI fires "as soon as they are ready, except for
  occasionally storing up multiple shots for charge weapons".
- Fix: per AI charge weapon, roll a goal 1..chargeLevels after each firing and fire at the goal.

### T17. Only heal / repair / lockdown bombs can be aimed at the own ship — WRONG, LOW

- Ours: `main.cpp:564`, `main.cpp:1491` (support bombs must target own ship), `main.cpp:1618` (only
  support or lockdown bombs accept an own room).
- Source: wiki "Bomb (Weapons)": "Bombs are the only weapons that can be fired at your own ship." Every bomb
  description in the data says "Can target your own ship." (e.g. Small Bomb, Breach Bomb). Wiki "Medbay":
  Healing Burst "can miss enemy ship room due to their evasion" (so it can be fired at the enemy).
  Wiki "Crew skills": weapons XP "also ... when firing bombs at your own ship".
- Fix: any bomb may target either ship; own-ship shots never miss.

### T18. Evasion roll point for shots that pass the shields — WRONG (minor), LOW

- Ours: shots stopped by shields roll at the bubble; others (missiles, crystal, shields down) roll on
  arrival at the room (`battle.cpp:1619-1631`).
- Source: wiki "Cloaking": "The projectile's hit or miss is calculated at the shields outer layer or close to
  the room center, if the shields were down ... If the hit/miss calculation (at the shields point) has
  taken place before your cloak and it is a hit, then even 100%+ cloak evasion cannot help".
- Fix: roll at the bubble crossing for every projectile while the target has shields up (also missiles),
  apply the hit at arrival. Matters for reactive cloaking.

### T19. combat.md says the enemy retargets by weapon type — doc WRONG, LOW

- combat.md "Enemy AI": "retarget weapons whose target system is destroyed (lasers prefer shields, missiles
  prefer weapons, ion always shields)". Code: the enemy branch of `pickTarget` ignores the weapon
  (`battle.cpp:838-871`); the type preference is only in the autoplay branch. The original also ignores the
  weapon type (xftl `PrioritizeSystem`), so the code is right and the doc is wrong.
- Fix: correct the doc (and T1 removes the retarget rule).

### T20. Targeting rules checked and OK

| Rule | Ours | Source |
|---|---|---|
| Difficulty split Easy 80/20, Normal 67/33, Hard 50/25/25 | `battle.cpp:844-845` | xftl doc/combat-ai — OK |
| AI fires each weapon as soon as charged (no volleying) | `fireReady` | wiki "Cloaking": "the AI fires weapons as soon as they are ready" — OK |
| AI doesn't fire at a cloaked player | charge paused `battle.cpp:1664-1665` | xftl: "If the player ship is cloaked, this function also does nothing" — OK (equivalent) |
| AI beam starts at the room centre | `spawnShot` | wiki "Beam (Weapons)": "Enemies target beams inefficiently, starting the beam in the centre of a room." — OK |
| Enemy hacking drone: random system | `battle.cpp:1072-1077` | xftl doc/combat-ai; wiki "Hacking" — OK |
| Beam damage −1 per shield layer, no layer popped, zero-damage beams blocked | `tickBeam` | wiki "Shields", "Beam (Weapons)" — OK |
| Missiles / bombs / Artillery Beam bypass shields; crystal & Heavy Pierce bypass 1 | `pierces` `battle.cpp:31-33` | wiki "Shields" — OK |
| One shot = one layer regardless of damage | `resolve` | wiki "Shields" — OK |
| Ion on shields: full ion to the shield system | `resolve` `battle.cpp:465-469` | wiki "Ion (Weapons)" — OK |
| Ion, lasers: Mk II only; missiles, flak, hacking/boarding drones: Mk I and II; bombs: never | `interceptable` | wiki "Weapons", "Drone Control" — OK (asteroids: T10) |
| Defense drone cooldowns 1000 / 880 ms | XML `<cooldown>` | wiki "Drone Control" — OK |
| Flak area sampling | `spawnShot` | already verified in combat.md (wiki 89.59 %) — OK |
| Volley shot spacing 0.25 s | `kShotSpacing` | Mike Hopley `shot_duration 0.25` for burst/dual/chain — OK |
| Weapons can't charge vs a cloaked ship | `setChargePaused` | wiki "Cloaking" — OK |
| Firing while cloaked: −20 % of full cloak per non-beam weapon | `battle.cpp:171-174` | wiki "Cloaking" — OK (Charge Laser / Ion Charger per-shot exceptions not modelled, LOW) |

---

## 2. Hit / miss, evasion, ion

### E1. Evasion table and bonuses — OK

- Ours: `kEngineEvasion {0,5,10,15,20,25,28,31,35}`, manning +5/+7/+10 by skill for pilot and engines,
  autopilot 0 / 50 % / 80 %, 0 when hacked or unpowered, cloak +60 flat (`ship_state.cpp:70, 163, 975-994`).
- Source: wiki "Engines" (table 5..35 %), "Manning the Engines increases evasion (by +5/+7/+10 %)"; wiki
  "Piloting": "50% of the combined engines evasion for Piloting-2, 80% for Piloting-3", "Active cloaking
  evasion bonus is flat +60% and is not affected by the absence of crew in the Piloting". Wiki "Engines":
  autopilot minimum "2%, with unmanned Engines and Piloting-2" (ours 5/2 = 2) — OK.
- Small gap (LOW): wiki "Piloting": "Crew presence in the Piloting room ... required ... Manning the Piloting
  console is not required". Ours uses `pil->manned`, so a pilot who is in the room but fighting falls to
  autopilot. Fix: "present, not stunned / mind-controlled" for the base evasion.
- The combat.md line "unmanned pilot: level 1 = 0, level 2 = 50 %, level 3 = 80 % (UNVERIFIED)" → RESOLVED.

### E2. Ion stacking — WRONG, MEDIUM

- Ours: `ionize` caps ion at system capacity and resets the running bar's timer to 5 s
  (`ship_state.cpp:1125-1133`); one bar returns every 5 s (`ship_state.cpp:912-918`).
- Source: wiki "Ion (Weapons)": "Each point of ion damage forces 1 power out the system for 5 seconds ...
  The ion timer is limited to 25 seconds, but there is no limit to the amount of ion damage that can be
  applied to a system" and "When an ionised system is hit by more ion damage, the ion damage stacks ... and
  adds to the current ion timer". "Heavy Ion fires every 13 seconds for 2 ion damage (lasting 10 seconds)".
- Fix: keep a remaining-time pool (+5 s per point, cap 25 s); locked bars = ceil(remaining / 5) (or the
  stacked count), not capped at capacity. combat.md "Ion ... timing UNVERIFIED" → RESOLVED (5 s per point).

### E3. One ion point always knocks a weapon offline — UNVERIFIED-still, LOW-MEDIUM

- Ours: ion lowers `usable()`; weapons are dropped only while demand > usable (`ship_state.cpp:1023-1035`),
  so spare unpowered weapon bars absorb ion.
- Source: wiki "Ion (Weapons)": "Even a single point of ion damage will take a weapon offline, forcing all
  that weapon's power out the system (but still only for 5 seconds). Hitting the weapon system with multiple
  ion shots can disable multiple weapons".
- Fix: on an ion hit to weapons, depower one powered weapon per ion point (last first) for the ion time,
  whatever the spare capacity. Same question for other systems ("forces 1 power out") — check in the original.

### E4. Ion vs active cloak ends the cloak — UNVERIFIED-still, LOW

- Ours: any ion on the cloaking room sets `active = 0` (`ship_state.cpp:1131`).
- Source: wiki "Ion (Weapons)": "When ion damage is applied to cooldown systems (such as cloaking), it adds to
  the current cooldown timer." Wiki "Zoltans" has an open to-do: "test if active cloak is interrupted by ion
  damage". No answer published.

### E5. Damage to crew drones halved — WRONG, LOW

- Ours: `damageCrewInRoom` applies full weapon damage to drones (`ship_state.cpp:1114-1121`).
- Source: wiki "Weapons": "On-board drones take half the regular crew damage."; wiki "Bomb (Weapons)":
  "Damage to crew drones is halved".
- Fix: ×0.5 for `traits.drone` on weapon crew damage.

### E6. Fire and breach rolled independently — WRONG, LOW

- Ours: `takeHit` rolls fire, then breach, independently (`ship_state.cpp:1165-1170`).
- Source: wiki "Laser (Weapons)": "the 30% fire chance is rolled first, then (if no fires started) the 30%
  breach chance. That means Heavy Laser shots have a 51% chance of causing either a fire or a breach." Wiki
  "Missile (Weapons)": "A missile can either start 1-2 fires or cause a hull breach: the fire chance is rolled
  first, and if it fails, the hull breach chance is rolled next".
- Fix: breach roll only if no fire started; missiles 1-2 fires.

---

## 3. Other mechanics (hard-coded constants)

### M1. System repair and breach sealing ~2.3× too fast — WRONG, HIGH

- Ours: `kSysRepair = 0.18f` bars/s (5.6 s per bar), `kBreachRepair = 20.0f` (breach 100 → 5 s)
  (`ship_state.cpp:43-44`); hazards.md lists them UNVERIFIED.
- Source: wiki "Crew skills": "It takes 12.5 seconds for an untrained Human to repair one system bar, or to
  repair a breach. Engi repair at double speed, Mantis at half speed." Same text in wiki "Crew races
  (comparison)".
- Fix: 0.08 bars/s, 8 breach points/s (× race × repair skill 1.0/1.1/1.2). RESOLVED as a value.

### M2. Oxygen rates — WRONG, HIGH

- Ours (`ship_state.cpp:23-30`, `1641-1663`): refill 1.2 %/s per powered bar (1.2 / 2.4 / 3.6), leak when
  unpowered 0.4 %/s, hacked oxygen −1.2 %/s, breach −6 %/s per breached tile, Lanius −1 %/s, airlock empties
  the room instantly, open doors equalise at 250 %/s.
- Source: wiki "Oxygen": "If the Oxygen system is unpowered, the ship's O2 level drops by 1.2% every second in
  every room."; levels 1.2 / 4.8 / 8.4 %/s ("Oxygen-2 refills O2 4x faster than Oxygen-1, and Oxygen-3
  refills 7x faster"); "Hacking pulse drains 6% of O2 per second from all rooms"; Lanius "drains the O2 ...
  (at the rate of a breach)". xftl doc/oxygen: "the base air loss ... for airlock doors is 16%/sec per open
  airlock door, and for hull breaches it's 8%/sec per breach", applied to the breach room and connected
  rooms × "0.75 to the power of its distance"; doors: rooms joined by open doors form a chunk and each room
  moves "by 8% of [the difference to the chunk average] per second". Suffocation 6.4 hp/s at ≤ 5 % and fire
  0.96 %/s: OK.
- Fix: refill 1.2 × {1, 4, 7}; leak 1.2; hacked −6; breach/Lanius −8 per breach (room, + 0.75^d to rooms
  connected through open doors); airlock 16 %/s per open airlock door with the same falloff; door mixing
  toward the chunk average at 8 %/s. All RESOLVED as values.

### M3. FTL drive charge ~1.5× too fast, ignores manning — WRONG, HIGH

- Ours: `40 s / ((1 + 0.25 (engines − 1)) × boosters)`, no manning effect (`ship_state.cpp:1059-1064`).
  Kestrel (engines 2): 32 s.
- Source: wiki "Engines", FTL Charge Time (s), unmanned / manned skill 0 / 1 / 2: L1 67.9 / 61.8 / 58.0 / 54.3,
  L2 53.1 / 48.3 / 45.4 / 42.6, L3 43.6 / 39.6 / 37.2 / 34.9, L4 36.9 / 33.6 / 31.6 / 29.5, L5 32.1 / 29.0 /
  27.5 / 25.7, L6 28.3 / 25.7 / 24.2 / 22.6, L7 25.4 / 23.1 / 21.7 / 20.3, L8 23.0 / 20.9 / 19.6 / 18.4.
  "FTL Recharge Booster ... multiplies charge time by 80%, two of them by 67%, and three of them by 57%" (ours
  matches). "If there is a hazard or a boarder, but no enemy ship, the FTL charge time is 23 seconds" (scaled
  the same way).
- Fix: use the table (engine power × manning skill), booster as now; hazard-only base 23 s.

### M4. Crew walk speed ~25 % slow; Lanius speed missing — WRONG, MEDIUM

- Ours: `kWalkSpeed = 60` grid px/s = 1.71 tiles/s (`ship_state.cpp:12`); crew.md "UNVERIFIED — tune
  against PC". Lanius `moveMul` 1.0 (`ship_state.cpp:116`).
- Source: Mike Hopley, crew speed: Human "No doors 2.28 tiles per second", "A maze of doors 2.17"; realistic
  circuit 2.19 tiles/s; relative: Mantis 1.18, Rock 0.51, Crystal 0.81, Lanius 0.85; Mantis Pheromones
  "about a 23% boost". Wiki "Lanius": "Movement speed: 85%".
- Fix: ~78 grid px/s (2.22 tiles/s) plus a small door slow-down if wanted; Lanius ×0.85. RESOLVED.

### M5. Sabotage rate scales with race and skill — WRONG, MEDIUM

- Ours: `kSabotage = 0.12f` × fightMul × combat skill (`ship_state.cpp:59, 1324`) (Mantis 0.18 bars/s).
- Source: wiki "Crew skills": "Combat skill does not affect the speed of sabotaging systems, which is always
  12.5 seconds per crew for one system bar, regardless of the crew type or skills." xftl doc/damage-notes:
  sabotage "does a constant 0.5 damage per time unit (8 damage per second)".
- Fix: flat 0.08 bars/s per intruder.

### M6. Melee damage 6 hp/s — WRONG, MEDIUM

- Ours: `kCrewDps = 6.0f` × race × skill (`ship_state.cpp:58, 1290`).
- Source: wiki "Crew races (comparison)": "the default damage dealt by unmodified crew varies randomly between
  3 and 7 HP per hit, an average of 5 damage per hit". xftl doc/damage-notes: punching "a full cycle is
  1000ms-1300ms"; shooting "damage is done randomly between every 1000ms-1300ms". ≈ 5 / 1.15 ≈ 4.3 hp/s.
- Fix: ~4.35 hp/s (or discrete 3-7 hits every 1.0-1.3 s). Race multipliers (Mantis 1.5, Engi 0.5) and skill
  +10/+20 %: OK.

### M7. Enemy escape uses the engine-based FTL charge — WRONG, MEDIUM

- Ours: timed escapes set the enemy FTL charge to 0.85, damage-triggered ones to 0, then charge with the M3
  formula (`run.cpp:1916-1923`).
- Source: wiki "Enemy Ships": "In most cases their escape timer is 40 seconds ... Enemy escape time is not
  affected by their engines level." "The typical escape timer here [hull threshold] is 15 seconds." "the
  timer is paused while the enemy ship engines or piloting is disabled or destroyed."
- Fix: an escape countdown (event timer, else 15 s after the hull trigger) paused while engines or piloting
  are down, independent of engine level.

### M8. Asteroid field timing — WRONG, MEDIUM

- Ours: one rock every 4-8 s, 65 % at the player (`battle.cpp:1206-1229`); hazards.md UNVERIFIED.
- Source: xftl doc/asteroids: idle / wave states by the player's shield level (0-1 bubbles: idle 5-10 s,
  wave 1 8-16 s at a spawn every 1.8-2.2 s, wave 2 5-8 s at 1.4-1.6 s; up to 4+ bubbles: idle 12-15 s, waves
  at 0.54-1.35 s); "Asteroids are fired in sequence at your ship and the enemy's ship, so with another ship
  present the effective times are halved." Wiki "Environmental Hazards": "asteroids will come more
  frequently if your shields are highly upgraded".
- Fix: implement the wave state machine, alternating targets.

### M9. Solar flare interval / damage — WRONG (minor), LOW

- Ours: every 25-31 s, fires only (`battle.cpp` sun branch; hazards.md).
- Source: xftl doc/solar-flares: "These occur once every 28-34 seconds", fire counts as ours (OK), and "For
  each room a fire is started in, there's a 33%/66% chance to deal a point of damage, depending on whether 1/2
  fires were started in that room."
- Fix: 28-34 s; add the per-room damage roll.

### M10. Anti-personnel / hull repair drones — WRONG (minor), LOW

- Ours: anti-personnel 1.5 × melee (`ship_state.cpp:1435`); hull repair 1 hull / 3 s up to 5.
- Source: wiki "Drone Control": Anti-Personnel "Health: 150 HP. Attacks intruders, dealing the same damage as
  an untrained Human"; Hull Repair "repairing 3-5 hull points and then self-destructs"; System Repair
  "Repairs systems and breaches, and puts out fires, at the same speed as an Engi" (ours repairs at 2× crew
  rate: OK for systems; breaches / fires not checked).
- Fix: AP drone = 1.0 × melee; hull repair 3-5 random.

### M11. Zoltan death explosion missing — WRONG, LOW

- Ours: only the death effect is drawn (`ship_view.cpp:314`); no damage.
- Source: wiki "Zoltans": "Explodes upon dying and deals 15 HP damage to all enemy crew in the room" (drones
  half).
- Fix: on a Zoltan's death, 15 hp to hostile crew in its room.

### M12. Shield recharge for 3+ layer systems — UNVERIFIED-still, LOW

- Ours: all layers recharge at `1 + 0.166 × (maxLayers − 2)` (`ship_state.cpp:1011`): a 4-layer ship
  refills its first layer in 1.5 s.
- Source: wiki "Shields": "Shields base regeneration rate: 1 and 2 layers restore in 2 seconds, 3rd layer -
  in 1.72, 4th - in 1.5, 5th - in 1.33 seconds." Reads as per-layer; ambiguous. Manning 10/20/30 % and
  Shield Charge Booster +15 % additive, multiplied together: OK.
- Fix: if per-layer, use the rate of the layer being restored (layer index + 1).

### M13. Enemy boarding / power AI — differs, LOW

- Ours: sends 2 crew when ≥ 3 aboard; recalls < 35 % hp or enemy hull ≤ 2 (`battle.cpp:1086-1134`); powers
  shields first (`battle.cpp:980`).
- Source: xftl doc/ship-ai: "Sabotage sends half the crew, while invasion [flagship] sends 3/4 of the crew.
  Both round down"; teleporter used at most twice per fight ("once it reaches 2 then no more crew will be
  teleported over"); recall when a boarder is below its minimum health (25 % in sabotage mode), when
  escaping with < 15 s left, or with "three or more completely broken systems". Power loop: one weapon, a
  drone, then shields, cloaking, engines, repeated. Wiki "Crew Teleporter" repeats the 25 % / 15 s rules.
- Fix: optional; match the counts and thresholds.

### M14. Values confirmed — OK / RESOLVED

| Constant | Ours | Source |
|---|---|---|
| Fire: 2.128 hp/s per fire, 0.96 % O2/s, spread counter 10-49 with 1.6 / 32/35 / 0.16, starvation 5-14 × (5 − n) × 0.48, fight 8 × repair × fire mult (1.2 / rock 2.0 / crystal 1.0), system 8 %/s | `ship_state.cpp:35-42` | xftl doc/fires — OK |
| Suffocation 6.4 hp/s below 5 % | `kSuffocateDps` | wiki "Oxygen" — OK |
| Medbay 6.4 / 9.6 / 19.2 hp/s; hacked 13 hp/s | `kMedbayHealPerBar` | wiki "Medbay" — OK |
| Shield recharge 2 s, manning ×1.1/1.2/1.3 | `ship_state.cpp:49, 164` | wiki "Shields" — OK |
| Weapons manning −10/15/20 % charge time | `ship_state.cpp:165` | wiki "Crew skills" — OK |
| Cloak 5 s per level, 20 s cooldown | `kCloakPerLevel` | wiki "Cloaking" — OK |
| Battery +2 / +4 bars, 30 s, 20 s cooldown | `kBatteryTime` | wiki "Backup Battery" — OK |
| Clone time 12 / 9 / 7 s | `kCloneTime` | wiki "Clone Bay" — OK |
| Teleporter cooldown 20 / 15 / 10 s | combat.md | wiki "Crew Teleporter" — OK |
| Hack pulse 4 / 7 / 10 s, cooldown 20 s, shields −1 layer per 2 s, weapons drain at base charge speed | `battle.cpp:26`, `ship_state.cpp:67, 1079-1081` | wiki "Hacking" — OK |
| Race HP / repair / combat: Rock 150, Crystal 125, Zoltan 70; Engi ×2 repair ×0.5 combat; Mantis ×0.5 / ×1.5 / ×1.2 move; Rock ×0.5 move; Crystal ×0.8 move, ×0.5 suffocation | `ship_state.cpp:110-117` | wiki "Crew races (comparison)" — OK (Lanius move: M4) |
| Drone rebuild 10 s for one part | `kDroneRebuild` | wiki "Drone Control" — OK |

---

## 4. Old UNVERIFIED notes resolved by this audit

| Note | Where | Result |
|---|---|---|
| Ion timing (5 s per bar) | combat.md | RESOLVED: 5 s per point, stacks additively, 25 s cap (E2) |
| Autopilot 0 / 50 / 80 % | ship_state.cpp:990 | RESOLVED: OK (wiki "Piloting") |
| O2 refill / leak / breach / Lanius / door flow | hazards.md | RESOLVED: values in M2 |
| Repair speeds | hazards.md | RESOLVED: 12.5 s per bar or breach (M1) |
| Walk speed 60 px/s | crew.md:10 | RESOLVED: ~2.2 tiles/s (M4) |
| FTL drive "~40 s at engines 1" | ship_state.cpp:1058 | RESOLVED: wiki table (M3) |
| Asteroid / flare timings | hazards.md | RESOLVED: M8, M9 |
| Defense drone rates | combat.md "Drones" | RESOLVED: cooldowns from XML are right; hit model still ours (T11) |
| Beams vs cloak 60 % | battle.cpp:1628 | RESOLVED: wrong, remove (T8) |
| Bomb flight 0.8 s | combat.md | RESOLVED: 1.7 s, evasion at 0.95 s (T5, T2) |
| Volley timing "0.5 s out, 0.6 s approach" | combat.md | RESOLVED: per-weapon speed (T6); 0.25 s spacing OK |

Still UNVERIFIED after this audit: unpowered weapons losing charge at 2× (no source found), the Easy/Normal
`system_targets` list (T15), ion on an active cloak (E4), whether ion removes power from systems with spare
bars (E3), defense drone hit model (T11), boarding-drone landing room, per-layer shield recharge (M12).
