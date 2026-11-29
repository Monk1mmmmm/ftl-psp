# Where saves live: PSP savedata

Saves go through the PSP's system savedata utility (`plat::saveStart`, `platform_psp.cpp`), so
they appear in the XMB under Game ▸ Saved Data with the EBOOT's icon (ICON0) and background
(PIC1), read from `EBOOT.PBP` itself. Folder `ms0:/PSP/SAVEDATA/FTLP00001<slot>/`, data file
`DATA.BIN`, firmware encryption without a game key (`secureVersion` 1).

| Slot | Contents | Written | Read |
|---|---|---|---|
| `RUN` | the run autosave ("Autosave: <ship> - Sector n") | every checkpoint (below), silently | boot (CONTINUE) |
| `SLOT1`..`SLOT8` | the player's own saves | Menu ▸ Save game (system save list) | main menu LOAD (system load list, also lists `RUN`) |
| `PROFILE` | unlocks and achievements | at most every 3 s while something changed, silently | boot |

- One operation at a time, spread over frames (the utility needs a call per frame,
  `endFrame` makes it); the game keeps drawing. Silent writes do not pause the game; while a
  list dialog is up the game is paused and gets no input.
- The run is over (destroyed / flagship beaten): `RUN` is deleted (silent AUTODELETE). Manual
  slots stay until deleted in the XMB.
- A save taken with Save game is the last checkpoint, not the current moment (like CONTINUE).
- Loading a slot makes it the current run: it is written to `RUN` straight away.
- Description shown in the lists: ship and layout, sector; sector name, difficulty, hull,
  scrap, fuel, crew, jumps.
- Old files from before savedata (`run.sav` / `profile.sav` next to the EBOOT) are imported at
  boot when the slot is empty, and removed once the slot is written. If a savedata write fails,
  the game writes the old file instead so progress is not lost.
- The heap leaves 3 MB outside newlib for the utility (`PSP_HEAP_THRESHOLD_SIZE_KB`; its real
  need is undocumented).
- Desktop: `out/SAVEDATA/FTLP00001<slot>/DATA.BIN` (+ `PARAM.TXT` with the description),
  `FTLPSP_SAVEDIR=<dir>` to move it. List dialogs choose by themselves: `FTLPSP_PICKSLOT=<slot>`
  or `cancel`, else the newest save (load) / the first free slot (save). Tests can still use
  plain files with `FTLPSP_SAVE=<path>` / `FTLPSP_PROFILE=<path>`.

# Run save (`RUN` slot, formerly `run.sav`)

Our own format (not compatible with FTL's `continue.sav`).

## When it is written (checkpoints)

| Moment | Pending action stored | On continue |
|---|---|---|
| Run start / new sector (after the map is generated) | `SectorStart` | the sector's start event plays |
| Jump to a beacon (fuel paid, before the event) | `Arrive` | the beacon's event plays again, identically (RNG state is saved) |
| Back on the map (after an event, fight or store) | none | map at the current beacon |
| Ship screen changes (upgrade, equip, rename) on the map | none | same |

Quitting during a fight or dialog and continuing replays that beacon from its arrival: same
event text and enemy, but the fight starts over. The original FTL saves mid-fight; we don't
keep projectile / charge state. Game over deletes the file.

## Format

Text, one record per line: `<key> <values...>`. Strings are %-escaped (`%20` space, `%25` %,
`%0A` newline; `%-` = empty). Readers skip unknown keys, so new fields can be appended.

```
ftlpsp_save 1                    version
data <eventCount>                event pool size: beacons store event indices, so a save from a
                                 different data build is rejected
ship_bp <name>                   player ship blueprint
run <seed> <scrap> <fuel> <sector> <jumps> <beacon> <fleetX> <pending 0/1/2>
rng <state> <inc>                run RNG (PCG32)
sector_name <name>
used_sector <name>*  used_unique <event>*  cargo <item>*
pending_quest <eventIndex>       0..n: quest events waiting for room in a later sector
map_revealed                     only if <reveal_map/> revealed the current sector
stats <14 flags> <nebulaJumps> <blueChoices> <crewKilledShips> <rockShipsDestroyed>
                                 achievement progress (game::RunStats, field order as in run.h)
final <flagship> <flagNext> <flagTimer> <baseTurns> <bossPhase> <bossCrew> <won>
                                 Last Stand only (docs/mechanics/flagship.md); flagship -1 = gone
beacon <x> <y> <event> <visited> <exit> <store> <nebula> <distress> <quest> <env> <envTarget> [<base> <rebel> <warn>]
                                 last three: Last Stand; older saves without them still load
links <beacon>*                  for the preceding beacon
stock <kind> <name> <label> <price> <soldOut>   store items of the preceding beacon
ship_begin
ship <hull> <missiles> <droneParts> <reactor> <autofire> <superShield> <superShieldMax> <nextUid>
aug <name>*
sys <system> <capacity> <damage> <wantedPower> <limit>
                                 several of a kind (artillery): n-th record = n-th system
wpn <name> <powered>             drn <name> <powered> <deployed>
crew <race> <owner> <hp> <tileX> <tileY> <stationRoom> <uid> <name> <female>
tile <x> <y> <fire> <breach>     o2 <roomId> <percent>
clone <race> <name> <female> <stationX> <stationY>   clone bay queue (dead crew waiting; finished by the jump)
ship_end
end                              missing => file is truncated => ignored (new run)
```

# Profile (`PROFILE` slot, formerly `profile.sav`)

Unlocks, achievements and lifetime counters (docs/mechanics/unlocks.md) (not written with
`FTLPSP_NOSAVE=1`). Written at most every 3 s while something changed. Same line format:

```
ftlpsp_profile 1
layout <blueprint>*              unlocked layouts (Kestrel A is implicit)
ach <id>*                        achievements earned
win <blueprint>*                 Flagship victories per layout
scrap <total>  ships <defeated>  lifetime counters
end
```
