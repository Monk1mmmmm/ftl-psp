# Run save file (`run.sav`)

Our own format (not compatible with FTL's `continue.sav`). Stored next to `EBOOT.PBP`
(`ms0:/PSP/GAME/FTLPSP/run.sav`; desktop: `out/run.sav`, or `FTLPSP_SAVE=<path>`).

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
ship_end
end                              missing => file is truncated => ignored (new run)
```

# Profile file (`profile.sav`)

Unlocks, achievements and lifetime counters (docs/mechanics/unlocks.md), next to `EBOOT.PBP`
(desktop: `FTLPSP_PROFILE=<path>`; not written with `FTLPSP_NOSAVE=1`). Written at most every 3 s while
something changed. Same line format:

```
ftlpsp_profile 1
layout <blueprint>*              unlocked layouts (Kestrel A is implicit)
ach <id>*                        achievements earned
win <blueprint>*                 Flagship victories per layout
scrap <total>  ships <defeated>  lifetime counters
end
```
