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
