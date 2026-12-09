# Anti-ship battery (ASB, environment `PDS`)

Code: `Battle::tickAsb` / `spawnAsb` (`src/game/battle.cpp`), HUD in `main.cpp drawResultAndToast`.
Source: FTL wiki "Anti-Ship Battery" (pasted by the user) + the game's own data (`PDS_SHOT` in
dlcBlueprints.xml: damage 3, breach 10 = 100 %, art `pds`; texts `warning_pds_locked`, `warning_pds_allies`,
`tooltip_PDS_*`; art `img/warnings/danger_pds(_green)`, `img/weapons/pds.png`).

| Rule | Value | Confidence |
|---|---|---|
| Cycle | idle 15–20 s → lock-on warning (`ASB TARGET LOCKED!`, sound `environWarning`) → real shot 5–10 s later → idle again | wiki; "cycle continues" read as idle restarting after the real shot, UNVERIFIED |
| Real shot | 3 damage (`PDS_SHOT`), random room (not only system rooms), always a hull breach, no fire | wiki + blueprint |
| Shields | ignores layers and a Zoltan shield (it takes no damage); hull and system damage apply | wiki |
| Evasion | can be dodged (normal evasion roll); cannot be shot down (defense drones skip it) | wiki |
| Fake shots | same art / sound / path, cosmetic (`fake_`, no sim effect), one every 1.5–5 s plus always one 0.1–3 s before the real shot (after the lock-on) | wiki; exact rates UNVERIFIED |
| Flight | 1 s from the screen edge, for real and fake alike (so they look alike); shields do not stop fakes visually either | UNVERIFIED |
| Target | event `<environment type="PDS" target=…>`: `player` hostile, `enemy` friendly (only the enemy ship; green icon + `ALLIES!`, no warning), `all` picks player or enemy at each lock-on (the "confused" hacking-drone events) | game data |
| Hazard-only (no enemy) | always aims at you | |

Friendly batteries in the data (`target="enemy"`): dlcEvents.xml (`REBEL_PDS` choices, line ~209 / ~248),
dlcEventsOverwrite.xml (`OVERRIDE_FEDERATION_BASE_ASSIST_3/4`), dlcEvents_anaerobic.xml (`LANIUS_NOBOARDERS_PDS`).
They work through the event parser alone; matching them to the wiki's names (asteroid belt distress, encrypted
federation signal, Engi ship attacked by Mantis, Lanius fight, Rebel ship attacking loyalists) was not checked.

## Rebel fleet

Arriving at a beacon the fleet has overtaken always has a hostile ASB (`Run::arrive`), except at a nebula
beacon (an ion storm beacon counts as nebula: storms only occur in nebulae; the beacon keeps its nebula / storm),
and at the exit beacon on Easy (wiki). UNVERIFIED / not modelled: the out-of-fuel nebula case (nebula
removed, ASB + elite) and the 0-fuel jump into an overtaken nebula (plasma storm / 90 s escape timer).

Untested on hardware. Dev hook: `FTLPSP_SANDBOX=1 FTLPSP_ENV=PDS:enemy` (sandbox fight with a battery).
