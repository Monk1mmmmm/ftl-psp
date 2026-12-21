# Audio (M8)

Code: `src/audio/audio.{h,cpp}` (mixer, loader, music), `src/audio/ima_adpcm.h` (codec shared with
the converter), platform output in `src/platform/*` (`plat::audioStart`). Converter side:
`tools/audio.py` + `tools/native/ftlaudio.c` (built from `src/third_party/stb_vorbis.c`, public domain).

## Data

- `data/sounds.xml` + `data/dlcSounds.xml`: `<name volume="0..10">file</name>` sound effects
  (`audio/waves/…`, Ogg Vorbis or PCM WAV) and `<music><track><name/><explore/><combat/></track>` pairs.
- Sector `<trackList><track>name</track>…` picks the music (one random track per sector).
- Weapon blueprints: `<launchSounds>`, `<hitShipSounds>`, `<hitShieldSounds>`, `<missSounds>` lists of
  sound names; one is picked at random per event.

## Conversion (tools/convert.py)

The converter decodes the game's Ogg / WAV with the native helper (compiled on first use with the
system C compiler, or shipped prebuilt with a packaged converter), resamples with a windowed-sinc
filter and stores:

| Kind | Payload | Rate |
|---|---|---|
| Sound effects (`PAK_SOUND`, zlib) | mono PCM16 (stereo sources downmixed) | `--audio-rate`, default 22050 |
| Music (`PAK_MUSIC`, stored) | stereo IMA ADPCM, 2049-frame blocks (~27 dB SNR vs PCM) | `--audio-rate`, default 22050 |

At 22050 Hz the PAK is ~159 MB (music ~1.9 h ≈ 150 MB); `--audio-rate 44100` roughly doubles the music
part. `--no-music` leaves it out. Format: docs/formats/pak.md "Sound / music payload".

## Playback

| Part | How |
|---|---|
| Output | 44100 Hz stereo int16, 1024-frame blocks; PSP: one sceAudio channel on a thread at priority 0x12 |
| Music | both layers (explore + battle) of the sector track advance together and loop; the battle layer fades in (~1.3 s) while an enemy is present and undefeated; tracks without a battle layer keep the explore layer. ADPCM decoded block by block, linear interpolation to 44.1 kHz |
| Streaming | a low-priority loader thread keeps a 48-block ring (~4.5 s at 22 kHz) per layer filled from the PAK; the mixer never touches the memory stick. Underruns are counted in the log |
| Sounds | 24 voices, linear interpolation, pan (player side left, enemy right), voice stealing when full. Loaded by the loader thread on first use (a sound that isn't in RAM yet plays if it arrives within 0.35 s); fight weapons are preloaded when the enemy loads; 3 MB LRU in RAM |
| Volume | sounds.xml volume / 10 × Settings ▸ Sound volume; music × Settings ▸ Music volume (0–10, defaults 6 / 8). Soft knee above 75 % full scale, then clamp |

Triggers: weapon launch / hull hit / shield hit / miss, ship explosion, doors, power up / down / fail,
autofire, cloak, battery, teleport, FTL jump, FTL ready (in a fight), store buy / sell / repair,
upgrades, achievement / unlock. Not yet: fire / breach loops, crew deaths, alarms, alien sounds,
nebula ambience, hacking / mind control.

UNVERIFIED: the original's mixing levels and crossfade time; music volume default.
CPU: PPSSPP reports ~7 % on the audio thread (was ~21 % with runtime Vorbis decoding; emulator timing
is coarse). Debug overlay line "AUDIO n% CPU" shows the real number on hardware.

## Sounds added with the polling director (`updateSfx`, main.cpp)

Loops (`Audio::sustain`, mixer voices with `loop`, stopped by a `Stop` command): `fire` (any fire on either ship),
`extinguish`, `repair`, `airLeak` (breach on our ship), `brawling` (melee). One-shots: `breach` (new breach),
`shieldsDown` / `shieldsUp` (fight only), crew deaths per race (`death1/2`, `femaleDeath1-3`, `rockDeath`, ...),
`lowCrewHealth`, `droneLaunch`, `teleport` + `warning` + toast on boarders arriving, `solarFlare`, `pulsar`
(Battle events `SolarFlare` / `Pulsar`), asteroid and anti-ship-battery shots (event `Hazard`; the pseudo weapons
borrow `hitHull*` / `hitShield*` / `miss` / `heavyLaser*`), `warning` when a jump is refused without a pilot.
The loops stop in every frame that doesn't run the ship view (event dialogs, menus, credits, title).
`victory` replaces the music after the flagship is destroyed (`Audio::jingle`, docs/mechanics/credits.md).
Still unused: `levelup`, `lightning1-4`, `nebula`, `healing`, `distress`, `engines*`, `jumpArrive`,
`decloak`, `batteryStop`, hacking / mind-control end, clone bay sounds, race melee sounds. Not tested on HW.

## Enemy interior sounds (UNVERIFIED)

Repair / extinguish / brawl loops, fire loop, crew-death and breach sounds from the enemy ship are
only played for rooms we can see (sensors level 2+ and not cloaked, or our own crew / a Slug in the
room); otherwise they are silent. Shield and weapon sounds are exterior and always play. Source: none
found online either way; chosen so sounds never leak what blind sensors hide.
