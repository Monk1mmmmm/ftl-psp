# Hardware test list

Newest first. Each item: commit, what to check. Copy `build/psp/EBOOT.PBP` (and `out/FTLPSP.PAK` when noted).

## Advanced Edition content on / off — copy EBOOT.PBP (PAK unchanged; untested on hardware)

- Hangar: under START, "Advanced Edition" DISABLED / ENABLED can be selected (X); the choice survives a restart.
- DISABLED: the Lanius and every Type C ship show a dark hull with "ENABLE ADVANCED EDITION CONTENT TO ACCESS";
  START refuses them; L / R and RANDOM SHIP skip them. Other ships start normally.
- A run with DISABLED: pause menu says "AE Content DISABLED"; no Lanius sector on the sector map; stores sell no
  clone bay / hacking / mind control / backup battery, no Lanius crew, no AE weapons (e.g. Flak, Charge Laser),
  drones or augments; no pulsar / PDS beacons; the flagship has no hacking.
- A run with ENABLED now also meets AE enemy ships (with hacking / clone bay) and AE events in every sector,
  not only in the Lanius sector.
- Save, quit, CONTINUE: the run keeps its setting. Score list: runs without AE have no "Advanced" tag.

## UI fixes: hint bar width, controls scroll, crew skills text, store card, PAUSED, developer menu — copy EBOOT.PBP (untested on hardware)

- Hover a Crystal crew member (or one renamed to a 14-letter name): the bottom hint fits the screen; it drops
  "{SELECT} Menu" / "{L}{R} More" instead of running off the right edge.
- Controls page (pause menu or Options > Button layout): holding DOWN stops when the last line ("POWER" block)
  is above the footer; UP scrolls back at once.
- Ship screen, crew tab: "Increases repair speed" / "Increases crew damage" are shown whole.
- Text that does not fit its box pages through by itself: the first lines, then the next ones every 3.5 s,
  looping (store / ship screen / hangar cards and tooltips, the event item card, the game over text). Store,
  hire crew card: the Rockman description shows its first 2 lines, then the rest; a gap above the skill rows.
- Pause menu: the faint PAUSED sits under the info boxes, not on the weapon bar; hidden while an achievement
  tooltip is open.
- Developer page: the list starts below the "DEVELOPER" heading.

## Lockdown art, target icons, Zoltan death blast, Mantis escapes — copy EBOOT.PBP + reconvert the PAK (untested on hardware, made without game data)

- Crystal lockdown (L + Select with a Crystal, or a lockdown bomb): crystal shards from the game's art
  encase the sealed room along all four walls, grow in, and shrink away at the end. Check the
  `lockdownart:` log line names the crystal lockdown art (not a weapon); if it says `(none: drawn rim)`
  or picks the wrong file, send the line.
- Weapon targets: the game's numbered reticles (`targetart: ... numbered=4`), no black box, sharp
  (the PAK must be reconverted: the reticles are now stored at 0.5 like the UI art).
- A Zoltan dying: the green blast fits its tile; on the enemy ship it is not shown in rooms you can't see.
- Mantis (and other) ships no longer start fights charging their FTL: they try to escape only once
  their hull is down to the escape threshold; an `escape timer` sets how many seconds that charge takes.

## Sabotage bar, HUD order, system buttons, target icons, Overcharger icon — copy EBOOT.PBP (untested on hardware, made without game data)

- Boarders sabotaging a system: its top working bar turns red right to left; on the enemy, the pips too.
- Store: the Shield Overcharger drone has a picture.
- Buy a system: its HUD column takes a fixed place (shields, engines, medbay, oxygen, teleporter,
  cloaking, mind, hacking, drones, weapons | pilot, sensors, doors, battery) in battle and in the hangar.
- Mind control shows in the text readout beside the evade box (MIND n% / READY). System activation
  buttons are TODO (disabled). Check the `targetart:` log line names a sensible file.
- Weapon targets show the crosshair art with the weapon number.

## Zoltan shield rules — copy EBOOT.PBP (untested on hardware)

- A beam that breaks the green shield keeps cutting the ship behind it. Anti-bio / fire beams take 2 points.
- The shield is full again after every jump (not at a second fight without a jump).
- Shield Overcharger: first point after 8 s, later ones slower, up to 5.
- Pulsar takes 3-4 green points at once. Solar flares: 1-2 fires with shields up, 3-6 without.

## Wiki corrections: Zoltan shield, hacking, medbay, internal drones — copy EBOOT.PBP (untested on hardware)

- Enemy Zoltan shield: beams and ion weapons take off twice as much; fire / lockdown / heal bombs
  nothing.
- Hacked shields lose a layer every 2 s; hacking is ready again after 20 s.
- Medbay heals faster at level 3 (about 3× level 1); a hacked medbay hurts quickly.
- Repair and anti-personnel drones take a moment to get to their room before they work (faster with
  the Drone Reactor Booster).

## Combat / ship augments, drones lost on jump — copy EBOOT.PBP (untested on hardware)

- Drones: a jump switches every drone off (power freed, none deployed); the drone part count does not
  change on the jump, and nothing relaunches until you power a drone on (1 part). With the Drone Recovery
  Arm the parts of deployed drones come back on the jump.
- Rock Plating / Titanium System Casing / Reverse Ion Field: some hits do no hull damage / no system
  damage / no ion.
- Automated Reloader, Shield Charge Booster, FTL Booster, Battery Charger: visibly a bit (battery: much)
  faster. FTL Jammer: an escaping enemy takes twice as long.
- Emergency Respirators: suffocation half as fast. Nanobots: crew slowly heal anywhere. Slug Repair Gel /
  Fire Suppression: breaches / fires go away on their own. Crew stims: crew walk faster.
- Explosive Replicator: about every other missile is not used up (you still need one).
- Defense Scrambler: enemy defense drones never fire.
- Hacking Stun: crew in the hacked room freeze during the pulse. Reconstructive Teleport: teleported crew
  arrive at full health. Backup DNA Bank: an unpowered clone bay keeps its waiting crew.
- Weapon Pre-Igniter: powered weapons are ready as the fight starts (charge weapons: 1 stored shot).
- Crystal Vengeance: now and then a shard flies back when your hull is hit.
- Firing while cloaked (not beams) shortens the cloak by 20 % of its full time per weapon; not with
  Stealth Weapons.

## Clone bay, doors, lockdown, Zoltan power — copy EBOOT.PBP (untested on hardware)

- Clone bay ship: a crew member who dies comes back in the clone bay room at full health after
  12 / 9 / 7 s (level 1 / 2 / 3). Also one who dies aboard the enemy or goes down with it.
- Unpower the clone bay (or get it hacked) with dead crew waiting: they are lost one by one, ~3 s each,
  newest first.
- Jump: with a working bay the waiting clones come back; unpowered / hacked, they stay waiting. Hurt
  crew heal 8 / 16 / 25 hp even with the bay unpowered (not when fully ionized). No
  healing in the clone bay during fights. All crew dead is still GAME OVER.
- Boarders with your doors at level 2+ (level 1 manned counts) stop and hack at closed doors; the door
  then stays open 7 s. Higher levels hold longer.
- Door system hacked: your crew have to break doors, boarders walk through; opening / closing says
  "Door system offline" (also with the door system destroyed).
- Lockdown bomb hit, or a hacking drone attached to a system: nobody walks in or out of that room
  (bomb: 12 s). Locked rooms have a light-blue coating.
- Zoltan walking into a system room: +1 power bar without using the reactor (weapons / drones: free
  power only, you power the slot). Walking out with a full reactor drops that bar; the weapon comes
  back when power allows.
- Crystal crew suffocate half as fast.
- Zoltan Shield augment picked up or bought mid-run: green shield pips from the next fight.

## Cargo cap, quest carry-over, ion drone, store soft-lock — copy EBOOT.PBP (untested on hardware)

- Cargo holds 4. A weapon / drone reward with no slot and full cargo says "(cargo full, sold +N)" and
  scrap goes up; buying one in a store says "Cargo is full." and costs nothing.
- Quest with no free beacon: "Quest: will appear in the next sector"; it is marked on the next map, also
  after save / continue in between. Never on the Federation base.
- Store soft-lock: at a store beacon with 0 fuel (not the exit), □ still opens the store and △ is the
  distress call (hint "Distress call"). Last Stand, store beacon with fuel: △ = Wait.
- Weapons knocked out by damage or ion come back by themselves once repaired / ion wears off, in slot
  order. Weapons you turned off stay off.
- Ion boarding drone (`BOARDER_ION`): doesn't fight your crew, ionizes the system it stands in (1 bar
  every 3 s), then walks to another one. Your crew can kill it.
- Flagship's Mk II defense drone (`BOSS_DEFENSE_2`) also shoots at lasers.

## Weapon / drone rules, Crystal sector, map reveal — copy EBOOT.PBP (untested on hardware)

- Crystal weapons (shards): stopped by 2 or more shield layers, pass through 1. Normal missiles still
  go through shields.
- Federation Artillery Beam: full damage through any shields.
- Charge weapons: aim with at least one shot stored and it fires what is stored at once; aim while
  empty and it waits for the full charge.
- Chain Ion on autofire: each volley in a row ionizes more (also the shield system on shield hits).
- Heal / repair bombs: R+key, then a room on your own ship (green marker); it lands there after a
  moment and costs a missile. Aiming at an enemy room says "Aim this bomb at a room on your own ship".
- Anti-drone drone: shoots down enemy combat, defense and shield drones. A shot-down drone that is
  still powered comes back after ~10 s and uses a drone part.
- Event that opens the Crystal sector: after the dialog you are in the hidden sector, sector number +1.
- Star map: STORE / DISTRESS tags only on beacons you visited or next to them; QUEST / EXIT always.
  An event that reveals the map ("Sector map revealed") shows them all, also after save / continue.
- Upgrade offers in choice previews show only what you can actually get (nothing if the system is
  missing or maxed).
- Augment reward with 3 augments already: "Augment: <name> (no free slot)", then a Discard list (new one first); scrap unchanged.

## Event fixes: reactor gifts, unaffordable trades — copy EBOOT.PBP (PAK unchanged)

- Events that "upgrade your reactor" (helping an engineer / miners, the Rock slug, Engi virus,
  trader exchanges) now add a reactor bar; the result line says "Reactor +1". Before, nothing
  happened. At 25 bars nothing more is added.
- Nebula weapons trader: "Purchase an unknown weapon for 45 scrap" is greyed out with "Not
  enough Scrap (need 45)" when you have less. Same for every choice whose random outcome costs
  more than you have (e.g. tavern hire, Lanius crafting).
- Choice previews now show exact amounts ("{SCRAP}-38", not a range), and only on choices the
  original shows them on. Choices that were previewed before but are hidden in the game files
  now show no preview. The amount shown is the amount you get.
- Robberies (e.g. slug tricks, "steal" events) are never greyed out: they take what you have.
- Trader upgrade offers: only one offer per system, at the price for your current level (before,
  several could appear at once). Such offers are listed after the plain choices, as in the game.
- Medium-tier rewards that were spelled "MEDIUM" in the files gave low-tier amounts; fixed.
- Crew deaths in events: with a clone bay, crew lost in events that allow cloning come back
  (the event adds a line about it). "Remove a Lanius/Engi" events take that race.
- "Sick crew" station: a crew member turns hostile and must be fought (before, they vanished).
  Never your last crew member.
- Named crew from events (Charlie, Kazaaak, Virus, the Zoltan Envoy...) keep their name.
- Events that take an item away (the Zoltan stasis pod) now do.
- Event damage with fire / breach now starts it in the damaged system's room (e.g. "engines
  damaged and on fire"), not a random room.
- Events whose follow-up only changes the rebel pursuit or a system status (no text) now apply
  it; before, the dialog just closed.

## PSP saved data + LOAD — copy EBOOT.PBP **and FTLPSP.PAK** (rebuilt: LOAD button art)

Saves now go through the PSP's own save system (they show in the XMB under Saved Data).
Your existing `run.sav` / `profile.sav` are moved over automatically on the first boot.
- First boot: unlocks/achievements and CONTINUE are still there; `run.sav` and `profile.sav`
  disappear from the game folder. XMB ▸ Saved Data now shows "FTL: Faster Than Light" entries
  (Autosave and Profile) with the game's icon and background.
- Jumping between beacons: no pause or stutter when the game autosaves (it now saves in the
  background). Same when an achievement unlocks mid-fight.
- Main menu has a new LOAD button (between CONTINUE and NEW GAME) in the same style as the
  others; the 8 buttons fit above the copyright line.
- LOAD opens the PSP's load list (Autosave + your saves); picking one asks to confirm and
  then resumes that run ("Game loaded"). O backs out to the menu. With no saves at all the
  system says there is no data.
- In a run: Menu ▸ Save game (second row) opens the PSP's save list with 8 slots. The game is
  paused while it is up. "Game saved" afterwards. It saves your last checkpoint (arrival at the
  current beacon), the same point CONTINUE would bring back.
- After loading a save, CONTINUE (after going back to the main menu) resumes that run.
- Dying / winning removes the Autosave; your own saves stay.
- Quitting (main menu QUIT or HOME) right after a jump: the autosave is there on the next boot.
- Please check: no "not enough memory" or blank screen when a save dialog opens (the game
  leaves 3 MB for it; untested on hardware). log.txt has `savedata:` lines with the results.

## Difficulty select + balance from the wiki — copy EBOOT.PBP (PAK unchanged)

- NEW GAME: the first row is "Difficulty: Normal"; Left/Right (or X) switches Easy / Normal / Hard,
  with a one-line explanation below. The choice is remembered for the next run.
- Starting scrap: Easy 30, Normal 10, Hard 0.
- Enemies get tougher with each sector now (hull too: e.g. a Rebel fighter has 10 hull in sector 1,
  about 13 in sector 4). Easy enemies are one sector behind; sector-1 Easy Zoltan ships have no
  Zoltan shield.
- Enemies no longer focus your shields and weapons all the time: on Easy / Normal they mostly hit
  random rooms. On Hard they sometimes go for key systems (shields, weapons, piloting when you
  dodge a lot, oxygen when it's low...).
- Scrap rewards follow the game's tables: Easy gives noticeably more, Hard less (sector 1-2 on Hard
  pay the same).
- Flagship: the Easy / Normal / Hard versions of the ship are used; stage 2 surge sends 4 / 6 / 7
  drones; on Hard the flagship has 2 more crew.
- A saved run continues on the difficulty it was started with.

## XMB hover music — copy EBOOT.PBP (PAK unchanged)

- In the XMB, highlight the game: after a moment the title music plays (28 s, fades out at the
  end; the XMB loops it), over the background art. Moving off the game stops it.

## Main menu, item names, HULL label, D-pad beside rule — copy EBOOT.PBP (PAK unchanged)

- Boot shows the main menu (title art, title music). Up/Down moves the yellow highlight (with a
  beep), X selects. Tutorial and Credits are grey (not implemented yet).
- CONTINUE is lit only when there is a saved run, and is then pre-selected; it resumes the run.
- NEW GAME opens the ship list; picking a ship starts a new run (replaces the saved one).
  Circle backs out to the main menu.
- STATS = achievements, OPTIONS = settings, QUIT exits to the XMB.
- In a run: Select > Menu > "Main menu" (last row) returns to the main menu; Continue resumes from
  the last checkpoint.
- Store "Sell weapon" rows and the ship screen (weapons, drones, cargo, crew race) show the game's
  names (e.g. "Burst Laser Mark II", "Human"), not ids like BURST_LASER_2.
- HULL label (top-left): the whole word is readable; the tab's slanted edge comes after the L.
- D-pad in Rooms mode: with two rooms side by side under one wide room, Left/Right moves between
  the two bottom rooms (not up to the wide one); Up still reaches the wide room.
- L tap toggles Rooms <-> Doors only (Crew and Systems modes removed).
  Each tap puts the cursor on the nearest room / door of your ship, also when the cursor was over
  the enemy panel.

## XMB name and art — copy EBOOT.PBP (PAK unchanged)

- In the XMB (Game ▸ Memory Stick) the game is listed as "FTL: Faster Than Light" with the FTL
  logo tile; highlighting it shows the planet-and-fleet art as the background.
- The game still launches from it.

## Space backgrounds — copy EBOOT.PBP (PAK unchanged)

- Behind the ships there is now a space background (star field / nebula / red star) and usually a
  planet, instead of flat dark blue. Each beacon has its own; it changes when you jump.
- Hazard beacons have their own backdrop: sun, pulsar, asteroid field, ion storm, nebula (pink).
- Continue a saved run: the beacon shows the same backdrop as before quitting.
- FPS doesn't drop (the background is one full-screen image per frame), and the backdrop doesn't
  flicker or go black after many jumps (texture cache eviction).

## Fix: long sounds looping forever — copy EBOOT.PBP (PAK unchanged)

- Jump to a beacon: the jump sound plays once (~5 s) and stops. Before, its first ~3 s looped
  forever on the star map.
- Other long sounds also end: buying something in a store, an achievement / ship unlock toast,
  cloaking, the flagship surge warning.
- Over a long session, sounds don't cut out or turn into noise (stuck voices used to pile up).

## Mind control (new system) — copy EBOOT.PBP (PAK unchanged)

- Sandbox vs the stage-3 flagship (BOSS_3_NORMAL_DLC): after its boarders arrive (~20 s), one of
  your crew turns purple, is no longer selectable, and fights / sabotages for the enemy for 28 s,
  then turns back.
- With a player ship that has mind control (Lanius B and Slug C start with it; others buy it): L+R+→, then
  X on an enemy room where you can see crew (sensors / your own crew there). One crewman there turns
  purple and fights his crewmates (level 1 14 s, 2 = 20 s, 3 = 28 s; stronger at 2-3). Toasts:
  "can't see into that room", "No enemy crew to control there", "Blocked by the enemy's Zoltan
  shield", "Mind control not ready".
- L+R+→ then X on your own room with a purple (controlled) crewman: "Crewman freed".
- The hint bar shows the mind control prompt while aiming; O cancels.
- Sound: the mind control sound plays on use.

## M9: flagship power surges — copy EBOOT.PBP (PAK unchanged)

- Quickest: Menu ▸ Developer ▸ Combat sandbox, then "Next enemy" until the Rebel Flagship stage 2
  or 3 (blueprints BOSS_2_NORMAL_DLC / BOSS_3_NORMAL_DLC; the panel title says "Rebel Flagship") (it loads at full strength now, like in the Last Stand). Or meet the flagship in a run.
- Stage 2: about 20–30 s in, "POWER SURGE 1" flashes top right of the enemy panel for 5 s with a
  warning sound, then 6 extra drones appear around your ship, fire twice each, and vanish. Every
  20–30 s again.
- Stage 3: same warning, then 7 green heavy-laser shots leave the flagship at once (1 damage each).
  The 4th surge says "SHIELD SURGE" and refills its Zoltan shield.
- Stages 1–2 guns fire a bit slower than before (level 3: laser every 15 s, missiles 17 s).
- Check the frame rate during the drone swarm (8 drones + shots on screen).
- With sensors that show the enemy crew: each of the flagship's isolated gun rooms has one crewman
  (stage 1: 4, stage 2: 3, stage 3: 2). The sandbox flagship now has crew (11 / 10 / 9).

## M9 first pass: the Last Stand and the Rebel flagship — copy EBOOT.PBP (PAK unchanged)

- Star map (sectors 1–7): the Rebel fleet is a red striped area from the left up to a curved white front
  with a vertical "WARNING!"; overtaken beacons show a red "!" icon. A faint red band up to a red curved
  line with arrows shows where the fleet will be after your next jump; beacons it will take get a small
  "!" icon. Selecting a nebula beacon moves the line back (the fleet advances less when you jump into a
  nebula).
- To get there fast: Menu ▸ Developer ▸ "Run: skip to the Last Stand (sector 8)". It adds 500 scrap
  (spend it on upgrades first). That run earns no achievements, unlocks or wins; a real win needs a
  normal run.
- Sector 8 opens with the war-room briefing (+10 fuel, +10 hull). Map: "FED BASE" (green frame,
  right of centre) and "FLAGSHIP" (red diamond, right edge) with a red line to its next beacon (dashed =
  it jumps in two moves, solid = after your next move). The line above the map shows the stage
  (1/3..3/3) and "ATTACKING THE BASE (n/3)" when it sits on the base. 2 beacons per turn flash red and
  are taken by the Rebels on the next turn. □ = Wait a turn (hint at the bottom).
- Let the flagship sit on the base 3 turns: GAME OVER "...destroyed the Federation base".
- Fight it: stage 1 has 4 guns in their own rooms (laser, missiles, beam, ion) that fire by themselves;
  shots leave from those rooms. Killing all its crew: "advanced AI system ... taken control", the
  fight goes on. Destroying stage 1 / 2: "it finds a way to make an FTL jump" + scrap; it jumps one
  beacon toward the base. Stage 3 has a 12-point Zoltan shield. Destroying stage 3: the ending texts,
  then **VICTORY**; the ship's win counts for unlocks (Type A of the next ship in the chain).
- Federation cruiser (if unlocked): its Artillery Beam now works (fires by itself every 50 s at power
  1, faster with more power); a small orange charge bar next to its power column.
- Not done yet: easy / hard flagship variants.
- Autoplay ("AI plays my ship"): fights intruders that board outside combat, buys upgrades
  (shields first), keeps oxygen powered in ion storms, unpowers missile weapons with no missiles left.

## Audio (M8) — re-run the converter, copy EBOOT.PBP and the NEW FTLPSP.PAK (~159 MB now)

- The converter now decodes the audio itself (22050 Hz by default; `--audio-rate 44100` for full quality,
  about +150 MB). It needs a C compiler on the PC the first time (builds a small helper, done in WSL).
- Music plays from the start: the sector's track (e.g. Civilian). In a fight the battle version fades in
  (~1.3 s) and fades back out after the enemy is defeated / gone.
- Sounds: lasers / missiles firing, hits on hull and shields, misses, ship explosions, doors, power
  up / down (and the "fail" click), autofire, cloak, teleport, FTL jump, FTL ready bell, store purchases,
  upgrades, achievement / unlock jingles. No decoding on the PSP any more, no `sfxcache/` folder (delete it
  if an earlier build made one).
- Menu ▸ Settings: Music volume, Sound volume (0–10, ◁▷ to change; sound plays a sample).
- Please check: frame rate stays 60 in fights; Menu ▸ Developer ▸ Debug info shows "AUDIO n% CPU" —
  please tell me that number (PPSSPP says ~7 %); any crackling, stutter or gaps in the music; whether
  22 kHz sounds good enough; volume balance music vs. sounds.

## Unlocks + achievements (M7) — copy EBOOT.PBP (PAK unchanged)

- Menu ▸ "New run: choose ship": ships grouped by family in the unlock-chain order (Kestrel, Engi,
  Federation, Zoltan, Mantis, Slug, Rock, Stealth, Lanius, Crystal), Types A/B/C. Locked ones are grey
  with the game's hint text under the list; picking one says it is locked. Only Kestrel A is open at first.
- Menu ▸ "Achievements (n/51)": list, description of the selected one under it.
- During a run: "Achievement Unlocked: …", "Ship Unlocked: …", "Layout Unlocked: … Type B" toasts.
  Easy ones to try: reach sector 5 with the Kestrel (Engi unlock + "Just Getting Started"; also no store
  repair / no upgrades bought / no shots fired ones if you managed that), 3 drones at once (Engi only).
- Unlocks survive power-off: `profile.sav` next to EBOOT.PBP (new file).
- Menu ▸ Developer ▸ "Unlock all ships and layouts" / "Reset unlocks and achievements".
- Fix: if all your crew die outside a fight (intruders from an event, fire, suffocation) the run now ends
  ("Your crew is dead."); before, the game sat there forever.
- Fix: crew still aboard the enemy when a fight ends (enemy crew killed, surrender) come home; before they
  were lost. Crew aboard a ship that explodes still die.

## Projectile paths (from your recording) — copy EBOOT.PBP (PAK unchanged)

- Your shots leave the gun horizontally and fly off to the right; they then come into the enemy window
  from a random direction (any side, diagonals too) and fly straight to the targeted room.
- All shots (yours and the enemy's) are drawn rotated along their flight direction, both legs.
- Enemy shots leave the enemy guns upwards out of the enemy window, then arrive at your ship from
  random directions.
- With shields up, a shot stops where its path meets the shield bubble, with a white crescent flash
  along the bubble at that spot (not at the room any more).
- Enemy shield bubbles have the size of the ship's shield ellipse and sit centred on the hull
  (before: wrong size, and e.g. the Rebel Rigger's bubble sat too high).
- Check: rotated lasers look clean (not jagged / blurry beyond reason), frame rate stays 60 in busy fights.

## Explosion edges — copy EBOOT.PBP (PAK unchanged)

- Cause of the hard vertical edges: the game's `explosion_big3` sheet has late frames wider than their 64 px
  cell (cut flat in the source art); `explosion_big2` and `explosion1` have a few frames touching the cell edge.
  Destruction chains and "random" weapon explosions now use big1/big2 only, and every explosion fades out over
  its last 40 %. Check: ship destruction and laser hits show round explosions without straight sides.

## HW feedback 2: text alignment, names, hints — copy EBOOT.PBP (PAK unchanged)

- Numbers no longer sit high: counters, scrap, reward box, evade/O2, HULL/FTL labels are centred on the
  glyphs' visible ink (the font's line box has empty space on top). Check the map header and the HUD.
- Shield layer squares 1 px higher.
- Evade/O2 box widened (icons and right edge kept, middle stretched) so "100%" fits beside the icons.
- Counter boxes closer together (their art has transparent glow margins, now overlapped).
- Weapon names: UI shorthands that keep the mark number (Burst II, Bst III, Heavy II, Hull L. II, Brch II,
  Stunner, Pegas. …); drone names likewise. No more names running into the next slot.
- Hint bar: holding L+R, L or SELECT shows a 2-line hint (bar grows); R stays 1 line (weapon bar visible).
- Enemy panel title now shows the real enemy class (e.g. "Rebel Rigger"); it showed a dev list entry.
- Menu ▸ Developer ▸ "Destroy enemy ship (explosion test)" (when an enemy is present): blows it up now.
  Please use it to photograph the clipped explosion: I could not reproduce clipping in PPSSPP.

## HW feedback: stations, HUD art, reward box, escape event — copy EBOOT.PBP (PAK unchanged)

- Crew stations: every crew member starts with a station (their starting tile). Move crew around, then
  L+R+△ (tap): everyone walks back to their own tile (crew that swapped tiles swap back). Hold L+R+△ ~0.75 s
  (or Menu ▸ "Save crew stations"): "Crew stations saved"; a tap now returns them to the new spots. Saved
  stations survive save/continue. New crew get their arrival tile as station.
- Top-left HUD redone with the original statusUI art (your reference): HULL tab + box with the 30-segment bar
  (green > 2/3, yellow, red ≤ 1/3 with the red frame), scrap box with FTL charge bar under it, shields box with
  layer squares (charging layer fills from the bottom; Zoltan shield bar under them), fuel / missiles / drone
  parts boxes, evade + O2 box (red variants at 0 % evade / < 25 % O2), CLOAK/TELE/HACK/BATT readiness next to it.
- Counter numbers are centred in the dark window of each box (measured on the art).
- The debug lines at the top (ship id, FPS, memory) are now off by default: Menu ▸ Developer ▸ "Debug info".
- Event dialogs use the original window look (light outline, cut corners, grey fill). Text, then the
  reward/cost box centred under it (black, white outline, green icons + white numbers for gains, red for
  costs; weapon / crew / hull lines inside the box), then the choices.
- Resource icons are the original's 16 px reward icons drawn 1:1 (crisp) in dialogs, previews and the store
  (green = gain, red = cost in choice previews). Store rows are a bit taller for them.
- Enemy starting to flee: the ship's escape event appears as a dialog over the paused fight ("The enemy ship
  appears to be powering up its FTL. It's trying to escape!"), then the fight resumes with the FTL bar on the
  enemy panel. (Not seen in my autoplay runs — it's a 50 % roll on pirate ships at low hull.)
- Check: HUD readable at PSP size, nothing overlapping the ship (Kestrel / wider ships), dialog text never
  overlapping the reward box.

## Sensors vision + enemy event limits — copy EBOOT.PBP

- Sensors now matter (docs/mechanics/sensors.md): with sensors level 1 (Kestrel start) the enemy interior is dark —
  you see rooms, doors and system icons (with damage colours) but not enemy crew, fires or breaches. Upgrade
  sensors to 2 (Menu ▸ Ship) and the enemy interior shows. Rooms with your boarders are always visible.
- Sensors damaged / unpowered (or a ship without sensors): your own rooms without crew go dark too.
- Nebula beacons: sensors don't work (both ships dark except rooms with your crew).
- Events that limit the enemy (e.g. Mantis freighter "weapons -2", engines disabled) now apply to the enemy ship.
- Check: dark rooms readable; aiming at dark enemy rooms still works; no FPS drop.

## Save / continue + crew names — copy EBOOT.PBP (PAK unchanged)

The game now writes `run.sav` next to EBOOT.PBP and resumes it on boot (format and checkpoints:
docs/formats/save.md).
- Play a few jumps, then quit with HOME ▸ Exit (or power off). Restart: "Run continued" appears and you are at the
  same beacon with the same scrap / fuel / missiles / hull / crew / upgrades / cargo / map (visited beacons,
  fleet position).
- Quit while an event dialog or fight is open, then restart: the same beacon event plays again from its start
  (same text and enemy; the fight starts over).
- Stores keep their stock per beacon: buy something, leave, press {SQ} "Store" on the star map at that beacon:
  the item is still sold out. Also after a restart.
- Game over deletes the save (the next boot starts a fresh run). New runs now get different maps each boot
  (seeded from the clock); before every boot was the same map.
- The game boots with the Kestrel (it booted the Kruos before).
- Check: no hitch or crash when saving on a jump (~11 ms in the emulator); `run.sav` is ~2 KB; nothing odd if
  the memory stick is write-protected / full (the run just isn't saved).
- Crew have names from the game's name list (all races; humans can be female and use the female sprite: check
  the sprite looks right in both ships' rooms and while walking / manning).
- Hovering a crew member shows "Select <name> (<race>, hp/max HP)" in the hint line.
- Menu ▸ Ship: crew rows at the bottom; ✕ opens a rename keyboard ({DPAD} key, ✕ type, {SQ} delete, START done,
  ◯ cancel). The name survives a restart.

## Effects + resource icons — copy EBOOT.PBP

- Hits: each weapon's explosion anim at the impact point (lasers small, missiles/bombs bigger, ion blue, weapons with
  `explosion_random` a random big one); shield hits show a blue ripple.
- Burning tiles emit smoke puffs.
- Destroyed ship: a chain of big explosions, then the hull splits into its gib pieces that drift apart and fade.
  In runs the reward / game-over dialog waits ~3 s so you see it.
- Resource counters use the game's art: missiles + drone parts next to EVADE (top-left), scrap/fuel/missiles/drone
  parts on the star map, store and ship screens (red variant when empty / low fuel).
- Choice previews and the green outcome line in dialogs use icons ({scrap cog} -25~-15, {fuel} +2 …);
  store rows for fuel / missiles / drone parts have their icon.
- Check: icons readable at PSP size; FPS during big explosions; the dialog text never overlaps the outcome line.

## Feedback fixes (after HW test of part 2) — copy EBOOT.PBP

- The green/red "ENEMY DESTROYED" / "YOUR SHIP WAS DESTROYED" banner no longer appears in runs (it was the
  sandbox banner and stuck after restarts/jumps). It only shows in Menu ▸ Developer ▸ Combat sandbox.
- Event choices show what they cost/give on a second line: orange = costs (e.g. "[Scrap -25~-15]", "[Fight]"),
  green = gains. Choices you can't afford (worst case) are greyed with a red cost; ✕ shows "Not enough …".
  Outcomes that are random event lists show no preview (like the original).
- Enemy trying to escape: "FTL nn%" with a flashing bar at the bottom-right of the enemy panel.
- System status colours: power-bar icons orange = damaged, red = destroyed, blue = ionized; the icons inside rooms
  (both ships) are tinted the same way (purple = hacked).

## Session 2026-11-28, part 2 (M6 + start of M7) — copy EBOOT.PBP (PAK unchanged)

The game now boots into a **run** (Kestrel by default) instead of the combat sandbox. Sandbox: Menu ▸ Developer ▸
"Combat sandbox". Note the main menu order changed (Resume / Ship / New run: choose ship / New run / Settings / …).

### D. Boot + memory
- Boot time to the first dialog; header line 2 now shows SECTOR / FUEL / SCRAP / FTL / FREE KB / FPS.
- Write down FREE KB at boot (PPSSPP: ~4.4 MB used by all game data incl. ~2200 events). Expect ≥ 40 MB free on E1000.

### E. Event dialogs
- Start dialog ("Welcome to a new sector…") in a framed box; ↑↓ moves the yellow highlight, ✕ confirms.
- Long texts: L/R scrolls (hint "{L}{R} more" appears); multi-line choices wrap with a hanging indent.
- Blue choices only appear when you have the required system/crew/item (e.g. a Mantis crew option).
- Rewards line at the end of the text ("Scrap +23  Fuel +2 …") matches the header totals afterwards.
- Ship and hint bar are paused/hidden while a dialog is open.

### F. Star map + jumping
- L+R+✕ opens the "BEACON MAP" window: galaxy background (one of three per sector), yellow diamonds =
  beacons, blue diamonds = visited, ship icon = you, cyan dashed ring = selection. Every FTL lane is drawn
  (faint dots); lanes from your beacon are yellow dashes, the selected one solid. STORE / DISTRESS / QUEST
  / FED BASE tags are boxes with a pointer, EXIT green, FLAGSHIP red. Nebula beacons sit in pink clouds
  with a blue circle. Yellow triangle = known hazard (Long-Ranged Scanners), orange SHIP = scanned ship.
- Bottom row: SECTOR n + sector name, what the selected beacon holds (STORE, NEBULA, ASTEROIDS, SHIP,
  REBELS ...), fuel. Last Stand: flagship status right of the title tab.
- D-pad moves the selection only between beacons linked to yours; ✕ jumps (fuel −1), ○ closes.
- After each jump the red fleet area on the left grows; jumping into a red beacon starts a fight with an elite rebel.
- At the EXIT beacon: map △ → "CHOOSE SECTOR 2" with two named sectors → ✕ → new map "SECTOR 2: …".
- Out of fuel: map □ (distress) gives 1–3 fuel and advances the fleet.

### G. Fights from events
- Hostile ship events: after the dialog the enemy appears in the right panel and the fight starts.
- Header FTL % climbs during fights (needs a pilot). At 100 % L+R+✕ opens the map: ✕ escapes to a neighbour.
- Winning → reward dialog; some enemies surrender (dialog over the paused fight; accepting ends it) or try to
  escape (toast "…charging its FTL drive"). Losing → GAME OVER screen, ✕ starts a new run.
- Hazard beacons show a label in the enemy panel (ASTEROID FIELD, SOLAR FLARES, PULSAR, ION STORM, ANTI-SHIP BATTERY)
  and their effects (rocks hitting shields, random fires, ion bursts, halved reactor, heavy shots).

### H. Store
- Store beacons open the store after their dialog (and again when you return to that beacon).
- ↑↓ choose, ✕ buy: fuel / missile / drone part / hull repair, weapons, drones, augment, crew; SOLD marks,
  red price = can't afford; the bottom rows sell your weapons for half price. ○ leaves.
- Bought weapons appear on the hull mounts and in the weapon bar (R+face) right away.

### I. Ship screen + hangar (M7 start)
- Menu ▸ "Ship: upgrades & cargo" (only between fights): upgrade reactor/systems with scrap (green pips grow,
  power bars gain a bar), move weapons/drones to cargo and back.
- Menu ▸ "New run: choose ship" lists all 29 player ships (A/B/C layouts); picking one starts a new run with it.

## Session 2026-11-28 (M5 complete, commit a760396) — copy EBOOT.PBP (PAK unchanged)

Verified so far only on desktop (ASan) + PPSSPP headless (60 fps emulated). Nothing below is HW-verified.

### A. Combat basics (any ship; default fight = first player ship vs first enemy)
- Fight starts automatically; the enemy (right panel) powers weapons and shoots within ~10 s.
- R+✕ powers weapon 1 and enters aim mode (crosshair cursor, hint "Fire at room"); D-pad jumps between
  enemy rooms; ✕ sets the target (red bracket on that enemy room). Weapon fires when its bar is full.
- Without autofire the target clears after each volley; R+← toggles autofire (toast "Autofire ON").
- Weapon you can't power: toast "Not enough power for weapon".
- Projectiles fly from your mounts across to the enemy panel; misses fly past; shield hits don't damage hull.
- Hull bar (top-left / enemy panel bottom) drops on hits; shield boxes empty then refill (~2 s each).
- Shield bubble is visible on both ships while they have ≥1 layer.
- Enemy destroyed → "ENEMY DESTROYED" banner; your ship destroyed → red banner. Menu ▸ Developer ▸
  Next enemy / Restart fight starts a new fight.

### B. Special weapons / systems (use Menu ▸ Developer ▸ Next enemy and the ship switcher Select+L/R)
- Beam ship (e.g. Stealth A "PLAYER_SHIP_STEALTH"): R+key → ✕ start room → toast "Beam: pick the room…" → ✕ second
  room. A red line sweeps across the enemy rooms; blue thin line = blocked by shields.
- Ion (Engi / Lanius): enemy shield column shows blue (ionized) bars, shields stay down for a few seconds.
- Flak (Lanius B): several small pieces land around the target room.
- Drones (Engi A): R+↑ deploys drone 1 (drone parts count drops by 1, drone orbits enemy and fires).
  Enemies with defense drones shoot down your missiles (missile vanishes mid-flight).
- Hacking (Lanius A, Fed B…): L+R+← → aim → ✕ on an enemy system room. Purple drone flies over; HUD line shows
  "HACK nn%*"; when it reads READY, L+R+← again = pulse (enemy column turns purple, e.g. shields drop).
- Teleporter (Mantis A): move 1–2 crew into the teleporter room, L+R+↓ → ✕ on an enemy room; crew appear
  in normal colours on the enemy ship and fight / sabotage, then stay put. R tap alone selects them (cursor on
  their room); D-pad between enemy rooms, ✕ moves them, ○ deselects, L back home. Boarding drones can't be selected.
  Retrieve: with crew aboard, L+R+↓ picks "teleport from" when nobody is in the teleporter room (cursor = teleport-in
  art, bottom half of the HUD button lit, top off), ✕ anywhere brings them back. With crew in the teleporter room too,
  L+R+↓ first picks "teleport to" (top half lit), again → "teleport from", again → back; ✕ in "from" retrieves even
  though the room is occupied; returning crew that don't fit appear in the nearest room with space. Not charged: both
  halves show the charging stripes; charged with nobody to send / retrieve: that half is drawn off.
- Enemy boarders on your ship are drawn in normal colours, can't be selected, and your crew in that room fight them.
- Sensors 3 (or hacking drone on enemy weapons): small charge bar beside each enemy weapon; purple and running
  back during a hack pulse. Hacking drone on any enemy system: its power pips show at any sensor level.
- Cloaked enemy: rooms and system icons stay visible (dark interior).
- No Drone Control: a bought drone goes to cargo and sells from the SELL tab's cargo.
- Ship screen (R+Start): screen behind dimmed; reactor price shows one scrap gear (red when unaffordable);
  two-line key hints don't touch.
- Cloak (Stealth A): L+R+↑ when "CLOAK READY" → "CLOAKED" in the status line, evasion +60, enemy weapons pause.
- Zoltan ship: green pips after the shield boxes absorb the first hits.

### C. Dev tools
- Menu ▸ Developer now scrolls (11 entries); "Enemy sector" 1–8 regenerates the enemy loadout;
  "AI plays my ship" makes both ships fight automatically (watch a full fight hands-free).
- Note FPS (header) during big fights: bosses, flak spam, 2 drones out. Report the lowest value seen.
- Note FREE KB in the header after several fights / ship switches (leak check).

## Overnight session (2026-11-27/28)

### 1. Nested settings menu
- Select tap → Menu: Resume / Settings ▸ / Controls help ▸ / Developer ▸.
- Settings ▸ Controls ▸: Cursor speed, Hint bar, Nub aims beams, Button layout ▸.
- ✕ or → opens a section, ○ / Select goes back one level, Start closes the whole menu.
- Changing values persists across restarts (`settings.ini`).
- Hovering a system room highlights only its power column (no longer a tall box).

### 2. Oxygen, fire, breaches, repair, crew health (M4 part 2)
Use Menu ▸ Developer ▸ "Start fire / Breach / Damage system in last room" (last room = last room the cursor was on),
"Reset ship" to restore.
- Fire: animated flames on a tile, grows, can spread to neighbour tiles; crew in that room walk to it and put it out
  (typing animation), then walk back. Crew standing in fire lose health (bar above head).
- Breach: hole animation; room turns red as O2 drops; crew in the room fix it.
- Power the oxygen system down (Select+↓ repeatedly): all rooms slowly turn red; power back up: they recover.
- Open an airlock door (door to outside) next to a room: that room loses O2 fast.
- Damage system: its bars turn red; crew in the room repair one bar every ~5 s.
- Medbay: hurt crew sent to medbay heal.
- Crew dying (e.g. leave them in a breached room with O2 off): they disappear and can't be selected.

### 3. Combat layout with an enemy ship (M5 part 1)
- Player ship on the left, enemy ship in a framed panel on the right (enemy name top-left of the panel).
- Menu ▸ Developer ▸ Next / Previous enemy ship cycles all non-player ships (incl. bosses, shrunk to fit).
- Check enemy hull art and rooms line up for several enemies; FPS with both ships.
- D-pad mode badge moved to bottom-right (above the hint bar).

## Batch: crew / fire / sfx / jump (untested on hardware)

- Several crew in a burning room stand on different tiles and face the fire (extinguisher anim); repairs use the repair anim.
- Repair progress (partial bar) is lost when the crew leaves.
- Boarders destroying a system cost 1 hull. An event that takes hull to 0 shows GAME OVER.
- Weapon: double click R+key powers it off; selecting crew / systems or L (own ship) drops the aimed weapon.
- Jump with nobody on the pilot seat: red pull-out, "WARNING! NO PILOT". Systems bought in stores show up in their room.
- Sounds: fire / extinguish / repair / air leak / brawl loops, boarding alarm, pulsar, flare, asteroid hits, deaths.
- Crew skills: ship screen card, power HUD manning heads (outline / white / green+star / gold+2 stars).
- Ship upgrades locked during battle. Hangar locked ships show achievement progress. Map: "Flagship stage" text and SECTOR label.
