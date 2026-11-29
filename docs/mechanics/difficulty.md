# Difficulty (Easy / Normal / Hard) and balance

Chosen in the hangar (first row of NEW GAME), remembered in `settings.ini`, saved with the run
(`difficulty` key; older saves load as Normal). Sources: FTL wiki pages "Score", "Rewards",
"Scrap", "Enemy Ships", race ship pages, "The Rebel Flagship", "Piloting", "Door System", and
the "Calculated FTL" Steam guide the wiki cites. Anything reconstructed is marked UNVERIFIED.

## Implemented

| Rule | Easy | Normal | Hard | Code |
|---|---|---|---|---|
| Starting scrap | 30 | 10 | 0 | `Run::start` |
| Scrap sector (SS) for rewards | sector | sector − 1 | sector − 2 (min 0) | `Run::scrapReward` |
| Enemy progression sector (Sp) | sector − 1 | sector | sector | `progressionSector` |
| Enemy upgrade budget cap by Sp 0..8 | 0 4 6 8 11 13 15 18 20 | same | +1 | `upgradeBudgetMax` |
| Enemy system level cap | 9 | 10 | 10 | `enemy_gen.cpp` |
| Enemy aim: random room / random system / priority system | 4/5, 1/5, – | 2/3, 1/3, – | 1/2, 1/4, 1/4 | `Battle::pickTarget` |
| Flagship stage 2 surge drones | 4 | 6 | 7 | `Battle::surgeDroneCount` |
| Flagship blueprint | BOSS_n_EASY_DLC | BOSS_n_NORMAL_DLC | BOSS_n_HARD_DLC (weapon rooms joined to the hull) | `Run::startBoss` |
| Flagship crew (stage 1) | 11 | 11 | 13 | `Run::genSector` |
| Easy, sector 1 | no Zoltan shield on enemies; Auto-Scouts 5 hull | | | `generateEnemy` |
| Victory achievement | Easy | Easy + Normal | Easy + Normal (UNVERIFIED) | `main.cpp` |

Scrap rewards (min–max, uniform) by scrap sector and tier:

| SS | Low | Medium | High |
|---|---|---|---|
| 0 | 7–10 | 12–19 | 19–23 |
| 1 | 10–14 | 16–27 | 27–32 |
| 2 | 13–18 | 21–35 | 35–41 |
| 3 | 16–23 | 26–42 | 42–51 |
| 4 | 19–27 | 31–50 | 50–60 |
| 5 | 22–31 | 36–58 | 58–69 |
| 6 | 25–35 | 40–66 | 66–79 |
| 7 | 28–39 | 45–74 | 74–88 |
| 8 | 31–44 | 50–81 | 81–97 |

Resources by tier (all difficulties): fuel 1–3 / 2–4 / 3–6, missiles 1–2 / 2–4 / 4–8, drone parts
1 / 1 / 1–2. Auto-reward types: `standard` = T scrap + low amounts of 2 of the 3 resources + 3 %
bonus item; `stuff` = T amounts of 2 resources + low scrap (T scrap if the 6 % bonus item rolls);
`fuel` / `missiles` / `droneparts` = that resource at T + T scrap; `scrap_only`, `fuel_only`;
`weapon` / `drone` / `augment` = the item + T scrap.

Enemy generation (`enemy_gen.cpp`):
- hull = blueprint hull − 1 + Sp;
- each system's window at Sp: c = round(base + (max − base) · Sp / 8), window [c − 1, c − 1 + B]
  clamped to [base, max], B = 1 at Sp 1–2, 2 from Sp 3 (Easy: 0 at Sp 0, else 1). Reconstructed
  from the guide's worked example (Rebel Fighter, Sp 4: shields 4–6, engines 3–5, piloting 1–3)
  and the sector-1 rule (at most 1 shield layer, 3 weapon power): UNVERIFIED in general;
- systems start at the window minimum; a random budget (half the cap to the cap, lower end
  UNVERIFIED) raises levels inside the windows and installs optional systems;
- crew = round(count + (max − count) · Sp / 8) − 1, at least the blueprint count (the listed max
  is never reached);
- weapons / drones fill the system's power from the ship's lists (rarity ignored); drone parts at
  least 4 and at least twice the drones.

Hard priority systems (enemy aims at these 1/4 of the time): powered shields, weapons, drones;
piloting / engines when the player's evasion is over 25 %; oxygen when the ship's average O2 is
under 50 %; teleporter while the player has boarders on the enemy; cloaking when charged; hacking
while the player's drone is attached; doors while there are intruders. (Not modelled: clone bay
queue, artillery about to fire, doors because of fires.)

## Not implemented / unknown
- Door strength by difficulty (breakable doors: docs/mechanics/crew.md, same on all difficulties).
- Easy: no anti-ship battery at the exit beacon (anti-ship batteries at overtaken beacons are not
  implemented).
- Score (×1 / ×1.25 / ×1.5) — there is no score screen yet.
- Rebel Fleet speed, store prices, events: the wiki documents no difference by difficulty.
