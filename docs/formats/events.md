# Event XML (data/events*.xml, newEvents.xml, dlcEvents*.xml, sector_data.xml)

Derived from the data files themselves (structure observed, v1.6.14 + AE). Loader: `src/data/events.cpp`.
Later files override earlier definitions with the same name (`dlcEventsOverwrite.xml` loads last).

Top level (inside `<FTL>`):

| Element | Meaning |
|---|---|
| `<event name=.. unique=true>` | event; `unique` = at most once per run |
| `<eventList name=..>` | list of `<event load=../>` or inline `<event>`; one is picked at random |
| `<textList name=..>` | list of `<text id=..>`; `<text load=LIST>` picks one (`planet=` attr on list entries = backdrop, ignored) |
| `<imageList name=.. ui=..>` | (`events_imageList.xml`) `<img w h>stars/x.png</img>` entries: backdrops (BACKGROUND, BG_NEBULA, BG_DARK, BG_BORING) and planets (PLANET, PLANET_POPULATED[_SMALL], PLANET_UNPOPULATED[_SMALL], PLANET_GAS); `w h` = draw size in 1280x720 space. `ui="ipad"` lists are skipped |
| `<ship name=.. auto_blueprint=..>` | encounter definition: blueprint name or `blueprintList`; children `destroyed`, `deadCrew`, `gotaway` (event refs: `load=` or inline content), `surrender chance min max`, `escape chance min max` or `escape timer`, `crew`, `weaponOverride` (ignored for now) |
| `<sectorDescription name minSector unique>` | `nameList/name id short`, `trackList` (music), `rarityList` (crew races), `startEvent`, `<event name min max>` counts |
| `<sectorType name>` | `<sector>` names that can be offered for that type (CIVILIAN, HOSTILE, OVERRIDE_HOSTILE (AE), NEBULA) |

Event children (all optional):

| Child | Meaning |
|---|---|
| `text` | `id=` (text_events.xml), `load=` (textList), or literal; `planet=LIST` = backdrop planet list |
| `img back=LIST planet=LIST` | beacon backdrop: background / planet image list (`NONE` = no planet) |
| `ship load=X hostile=bool` | spawns encounter X; without `load` it changes the current ship's hostility (`hostile="false"` = surrender accepted) |
| `choice hidden req lvl max_lvl blue` | option: `text` + `event` (`load=` or inline, `<event/>` = nothing). `req` = system name (level ≥ lvl, ≤ max_lvl), crew race (count), weapon/drone/augment blueprint, or blueprintList (any owned), or `reactor` |
| `item_modify/item type min max` | fuel / missiles (also `missile`) / drones (= drone parts) / scrap, negative = loss |
| `autoReward level` text | level LOW/MED/HIGH/RANDOM, type standard / scrap_only / fuel / fuel_only / missiles / droneparts / stuff / weapon / drone / augment |
| `damage amount system effect` | hull damage (negative = repair); `system` random/room/<name>; `effect` fire/breach/random |
| `crewMember amount class` | new crew (class may be empty/random) |
| `removeCrew` | lose a crew member (clone / text children ignored) |
| `weapon/drone/augment name` | item: blueprint name, `RANDOM`, or blueprintList |
| `boarders min max class` | intruders beam aboard |
| `environment type target` | nebula / asteroid / sun / pulsar / storm / PDS |
| `store`, `repair`, `distressBeacon`, `reveal_map`, `secretSector` | flags |
| `modifyPursuit amount` | rebel fleet +N jumps (negative = delay) |
| `status type target system amount` | system limits at this beacon (limit/divide/loss/clear); player side implemented |
| `quest event=` | places that event at a random unvisited beacon |
| `unlockShip id`, `upgrade system amount` | ship unlock (M7), system upgrade |

Backdrop rules (`main.cpp` `pickBackdrop`), picked once per beacon and deterministic from
seed + sector + beacon: hazard beacons use `img/stars/low_<sun|pulsar|asteroid|storm|nebula>.png`
with no planet (UNVERIFIED: the original may layer sun / nebula sprites at higher detail).
Otherwise the beacon event's `img back` / `img planet` (else `text planet`) lists, defaulting to
BACKGROUND and PLANET. The planet is drawn at its list size, centred at a random spot
(15–85 % across, 20–80 % down; UNVERIFIED placement). Sandbox: picked from the enemy index.

Stats in the shipped data: ~2200 events (450 named), 300 lists, 137 ship encounters, 21 sectors.
