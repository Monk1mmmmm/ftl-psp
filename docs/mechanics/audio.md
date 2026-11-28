# Audio (M8)

Code: `src/audio/audio.{h,cpp}` (mixer, loader, music), platform output in `src/platform/*`
(`plat::audioStart`), decoder `src/third_party/stb_vorbis.c` (public domain, v1.25).

## Data

- `data/sounds.xml` + `data/dlcSounds.xml`: `<name volume="0..10">file</name>` sound effects
  (`audio/waves/…`, Ogg Vorbis or PCM WAV) and `<music><track><name/><explore/><combat/></track>` pairs.
- Sector `<trackList><track>name</track>…` picks the music (one random track per sector).
- Weapon blueprints: `<launchSounds>`, `<hitShipSounds>`, `<hitShieldSounds>`, `<missSounds>` lists of
  sound names; one is picked at random per event.
- The converter stores sounds as they are (`PAK_SOUND`; WAV zlib-packed) and music uncompressed
  (`PAK_MUSIC`, streamed from the PAK file). `--no-music` leaves the music out (~130 MB).

## Playback

| Part | How |
|---|---|
| Output | 44100 Hz stereo int16, 1024-frame blocks; PSP: one sceAudio channel on a thread at priority 0x12 |
| Music | both layers (explore + battle) of the sector track decode in lockstep and loop; the battle layer fades in (~1.3 s) while an enemy is present and undefeated. Tracks without a battle layer keep the explore layer |
| Sounds | 24 voices, nearest-sample resampling, pan (player side left, enemy right), voice stealing when full |
| Volume | sounds.xml volume / 10 × Settings ▸ Sound volume; music × Settings ▸ Music volume (0–10, defaults 6 / 8). Soft knee above 75 % full scale, then clamp |
| Loading | a low-priority loader thread decodes sounds (stb_vorbis setup ~0.2–0.9 s per file in PPSSPP) and opens music streams. A sound requested before it is decoded plays if it arrives within 0.35 s, else is skipped once |
| Sound cache | decoded mono PCM in `<dataDir>/sfxcache/<fnv1a(name)>.pcm` (header FPCM, version, source size, rate, frames): only the first boot decodes; the loader fills the cache while idle (~130 files, 27 MB) |
| Memory | decoded sounds kept up to 4 MB in RAM (LRU, never evicts one that may still be playing) |

Triggers: weapon launch / hull hit / shield hit / miss, ship explosion, doors, power up / down / fail,
autofire, cloak, battery, teleport, FTL jump, FTL ready (in a fight), store buy / sell / repair,
upgrades, achievement / unlock. Not yet: fire / breach loops, crew deaths, alarms, alien sounds,
nebula ambience, hacking / mind control.

UNVERIFIED: the original's mixing levels and crossfade time; music volume default.
CPU: PPSSPP reports ~21 % on the audio thread with both music layers decoding (emulator timing is
not exact). Debug overlay line "AUDIO n% CPU" shows the real number on hardware.
