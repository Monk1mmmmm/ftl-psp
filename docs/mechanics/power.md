# Power (M4)

Implementation: `src/game/ship_state.cpp`, HUD `src/ui/power_hud.cpp`.

- Reactor = blueprint `<maxPower amount>`.
- Subsystems (pilot, sensors, doors, battery) are powered by their own capacity, not the reactor.
- Main systems: power 0..(capacity - damage), each bar costs 1 reactor bar.
- Shields: one layer per 2 bars (bubble shown at >= 2 bars).
- Start: subsystems full; main systems filled in blueprint order while reactor allows; weapons/drones start at 0
  (to be powered per weapon/drone). UNVERIFIED.
- HUD (PSP layout): reactor column far left (lit = free), then main systems, gap, subsystems (blue bars).
  Damaged bars red. Icons `img/icons/s_<sys>_{green1,grey1,red1}.png` drawn 1:1 (32 px stored, ~20 px visible
  content); columns spaced by visible content (21 px), bars 16 px wide to match.

## Reactor upgrades (ship screen, `Run::reactorCost`)

Scrap per bar by the reactor level reached, cap 25 [Wiki, FTL wiki "Reactor" via the community
progression summary]: 1–5 → 30, 6–10 → 20, 11–15 → 25, 16–20 → 30, 21–25 → 35 (8 → 25 bars costs
490, matching the wiki's total). Which side of a band boundary a bar falls on ("level reached" =
current + 1) is read from that table: UNVERIFIED for the boundary bars only (the 8 → 25 total is
the same either way). System upgrade costs and max levels come from `blueprints.xml`
(`upgradeCost`, `maxPower`) and match the wiki (shields 100/20/30/40/60/80/100, engines
10/15/30/40/60/80/…, medbay / clone bay / oxygen / teleporter max 3).

Ship screen upgrades are pending until ACCEPT (as in the original's UNDO / ACCEPT buttons; closing the
screen accepts too, our choice). Several pending levels cost the sum of each level's price
(`Run::upgradeCostAt`, `Run::pendingUpgradeCost`); `Run::applyUpgrades` buys them all or nothing and only
then sets the upgrade stats (achievements). Upgrades stay locked while an enemy is present.

## HUD system order and activation buttons (`src/ui/power_hud.cpp`)

Bought systems go into the room the ship blueprint names for them (`<systemList>` entry with
`start="false"`, `room=`), as before. Base FTL does the same: FTL wiki "Stores and resources":
systems are installed "in a predetermined location"; a full ship still sees systems in stores but can't
buy them, except a medical system, which replaces the one installed (medbay and clone bay share a room).
Modding notes: `room` is the room id of the layout `.txt`, `start` whether it is installed at start.
Main-system cap 8, subsystems not counted (TV Tropes, Steam guide "systems and subsystems"). All
matched by `Run::systemBlocked` / `canInstall` (docs/mechanics/store.md). Not covered by these
sources, so UNVERIFIED: a system whose blueprint room is taken by another installed system (other
than the medbay / clone bay pair) is treated as "no room". The power HUD columns no longer follow the blueprint's list
order with purchases appended (that made a bought system land in an arbitrary column): they use one
fixed order, `ui::hudSystemOrder`: shields, engines, medbay, clone bay, oxygen, teleporter, cloaking,
artillery, mind control, hacking, drones, weapons (next to the weapon bar), then the subsystems pilot,
sensors, doors, battery. The hangar's system row uses the same order. Exact original order UNVERIFIED.

Activated systems (cloaking, teleporter, hacking, mind control, battery) get an activation button
above their power bars and a charge bar right of them (like the artillery gun charge). The button art
is the game's own `img/systemUI/` images, found by name at start (`PowerHud::scanArt`: the system
keyword plus `_on` / `_off` / `charg` / `bar`; the teleporter's return button skipped) and logged as
`sysart: <system> on=… off=… charging=… bar=…`. Dimmed while charging with the ready art revealed left
to right by the charge, full when ready, pulsing while running. Systems without art found keep the
text readout beside the evade box (now including MIND). Keys are unchanged. The chosen file names are
UNVERIFIED (picked without the data at hand): check the `sysart:` log lines against the PAK.
