# FTL-PSP

Fan reimplementation of the FTL: Faster Than Light (v1.6.x, incl. Advanced Edition) engine for Sony PSP.
Target hardware: PSP-E1000 (Street), ARK CFW, 64 MB RAM (~48 MB heap measured on HW).
PSP-1000 (32 MB, ~18 MB heap) is supported by the same EBOOT with smaller caches (docs/memory.md), untested on HW. Full plan: `docs/PROJECT_OUTLINE.md`.

## Hard rules

- **Never commit or distribute original game assets** (images, audio, XML, text, fonts) or anything
  derived from them (converted PAK, extracted files). Exception (user-approved): the README screenshots in
  `docs/screenshots/` are committed; other screenshots stay local.
  `.gitignore` must cover `build/`, `extracted/`, `*.PAK`, `out/`.
- **Clean-room.** Do not disassemble/decompile `FTLGame.exe` or use code from decompiled/leaked sources.
  Allowed references: the game's own data files, public wiki/modding docs, observed behaviour.
  Research sources (list in `docs/CREDITS.md`): FTL wiki, xftl / Project Wormhole research notes (no code),
  Mike Hopley's measurements (https://mikehopley.github.io/Mikes-FTL-stuff/, e.g. store stats, scrap values).
  If a rule is unknown, document the assumption in `docs/mechanics/` and mark it `UNVERIFIED`.
- Game install (read-only, never write there):
  `/mnt/c/Program Files (x86)/Steam/steamapps/common/FTL Faster Than Light/ftl.dat`
  (Windows: `C:\Program Files (x86)\Steam\steamapps\common\FTL Faster Than Light`).
- Real hardware is the acceptance test. Emulator passing ≠ done. Mention when a change is untested on HW.

## Decisions

All the game's languages (Options > Language, default English; docs/mechanics/language.md). Advanced Edition on. Binary-only release (EBOOT + packaged converter), repo private.

## Environment

- PSPDEV at `~/pspdev` (`psp-gcc` in `~/pspdev/bin`). zlib, libpng, SDL2 already in `~/pspdev/psp/lib`.
- PPSSPP (Windows): `/mnt/c/Program Files/PPSSPP/PPSSPPWindows64.exe`
- Python venv: repo root (`./bin/python`, `./bin/activate`). Run tools as `./bin/python -I tools/<x>.py`.
- PPSSPPHeadless: `/usr/local/bin/PPSSPPHeadless` (needs absolute EBOOT path).
- `PSPDEV` exported in `~/.profile`.

## Layout

```
src/platform/psp   sceGu/sceCtrl/sceAudio/sceMp3/IO backend
src/platform/sdl   desktop backend (SDL2), same 480x272 logical screen
src/core           math, allocators, PAK reader, logging
src/data           loaders for converted blueprints/events/sectors/layouts
src/gfx  src/audio src/game  src/ui
tools/             Python asset converter (ftl.dat -> FTLPSP.PAK)
tests/             desktop unit + replay tests (+ converter tests on synthetic data, tests/make_fake_dat.py)
web/               browser converter (Pyodide), deployed to GitHub Pages
docs/              outline, mechanics notes, format notes (formats/ftl-dat.md, formats/pak.md)
```

## Build

- Desktop: `cmake -S . -B build/desktop -G Ninja && cmake --build build/desktop && ctest --test-dir build/desktop --output-on-failure`
  (ASan+UBSan on by default; `-DFTLPSP_ASAN=OFF` to disable)
- PSP: `cmake -S . -B build/psp -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PSPDEV/psp/share/pspdev.cmake && cmake --build build/psp`
  → `build/psp/EBOOT.PBP`. `-DFTLPSP_FPU_TRAPS=ON|OFF`: FPU traps (default ON, OFF for `-DCMAKE_BUILD_TYPE=Release`
  as in CI; cached, so set it explicitly when switching build types). CPU clock: raised to 333/166 MHz at start
  unless already higher; `env.txt` `clock=keep|222|266|300|333` overrides. Frame time: `frame:` log lines every
  600 frames. Details + measurements: `docs/performance.md`.
- Desktop run: `build/desktop/ftlpsp_desktop` (reads `out/FTLPSP.PAK`; env `FTLPSP_DATA=dir/` overrides)
  keys: arrows, Z=X, X=O, A=□, S=△, Q=L, W=R, Enter=Start, Backspace=Select, IJKL=nub
  automation env: `FTLPSP_FRAMES=N FTLPSP_SCREENSHOT=x.bmp FTLPSP_PRESS="frame:mask,..."` (mask = plat::Button bits),
  `FTLPSP_NUB="frame:x:y,..."` (nub held at x, y in -127..127 from that frame on)
  headless: `SDL_VIDEODRIVER=dummy` (software renderer; backend falls back to straight alpha, screenshots match)
  combat test hooks: `FTLPSP_AUTOPLAY=1` (AI plays the player ship, logs ship state every 5 s),
  `FTLPSP_SHIP=PLAYER_SHIP_HARD FTLPSP_ENEMY=REBEL_FAT FTLPSP_SECTOR=1..8`,
  `FTLPSP_FIRE=room[:count]` (start fires in a player room on the first sim tick),
  `FTLPSP_BOARD=room[:count]` (put our first crew aboard the enemy in that room on the first sim tick),
  `FTLPSP_SENSORS=n` (force the effective sensor level),
  `FTLPSP_TEXBUDGET_KB=n` (texture cache budget; 1024 under ASan = trim stress test),
  `FTLPSP_HANGAR=1` (boot into the hangar; `FTLPSP_SHIP` = ship shown),
  `FTLPSP_ADVANCED=0|1` (new runs without / with Advanced Edition content; default: the hangar setting),
  `FTLPSP_CREDITS=1|2` (menu / victory credits screen, `FTLPSP_CREDITS_AT=px` scrolls ahead; use >= 20 frames),
  `FTLPSP_ENV=PDS[:player|enemy|all]` (sandbox fight with that hazard; needs `FTLPSP_SANDBOX=1`),
  `FTLPSP_GAMEOVER=1|2` (end the first run at once: defeat / victory dialog, records it; victory rolls the credits first),
  `FTLPSP_LANG=de|es|fr|it|pl|pt|ru|ja|zh-Hans` (language for this run, overrides settings.ini),
  `FTLPSP_TEXTCHECK=1` (log `textcheck:` lines: text past the screen edge, missing glyphs, untranslated Latin text),
  `FTLPSP_STATS=1` (open the stats screen as from the main menu; use `FTLPSP_PROFILE=<scratch file>` for fake records),
  `FTLPSP_STORE=1|crew,systems,weapons,drones,augments` (run mode: open a fresh store at the start beacon, sections in
  that order or random with `1`; `FTLPSP_STORE_SCRAP=n` sets scrap, `FTLPSP_STORE_DAMAGE=n` damages the hull first)
- RAM profiling (`docs/memory.md`): every build logs `mem:` lines (boot stages, scene changes, peaks, per-scene
  peaks on exit). On PSP / PPSSPP the same `FTLPSP_*` variables come from `env.txt` next to the EBOOT (KEY=VALUE
  lines; `FTLPSP_FRAMES` quits after N frames). PSP-1000 in PPSSPP: `--appendconfig=<ini with [SystemParam]
  PSPModel = 0>`. On a 64 MB PSP: `-DFTLPSP_HEAP_LIMIT_KB=16384` build leaves a PSP-1000-sized heap.
- PSP emulator: build memstick dir `<scratch>/ms/PSP/GAME/FTLPSP/` with EBOOT + PAK, then
  `PPSSPPHeadless --memstick=<scratch>/ms --timeout-emulated=5 --press=SEC:PSPMASK:DUR,... --screenshot-at=SEC:<scratch>/p.png <scratch>/ms/PSP/GAME/FTLPSP/EBOOT.PBP`
  (PSP masks: 0x10 up, 0x40 down, 0x100 L, 0x200 R, 0x1000 △, 0x2000 ○, 0x4000 ✕, 0x8000 □)
- Converter tests run in ctest (`tests/test_img.py`, `tests/test_owner.py`, synthetic data only; `tests/test_ui_text.py`
  checks our own UI text translations in `tools/ui_text.py` against every `tl("...")` in `src/`). If `bin/` is a
  symlink (worktree), configure with `-DFTLPSP_PYTHON=<main repo>/bin/python` (a venv needs its own dir tree).
- Extract game data for inspection (gitignored): `./bin/python -I tools/ftldat.py extract "<ftl.dat>" extracted --filter 'data/*'`
- Assets: `./bin/python -I tools/convert.py --ftl-dat "<ftl.dat>" --out out/FTLPSP.PAK [--preview out/preview]
  [--audio-rate 22050|44100] [--no-music] [--game-exe PATH]` (~10 s, ~159 MB at 22 kHz, writes `out/FTLPSP_report.json`)
- Mods (`docs/formats/mods.md`): Slipstream `.ftl` / `.zip` / folders via `--mod FILE` (repeat, load order) or
  `--mods-dir DIR` (name order; the converter zip's `mods/` folder, the web page's mod list). `tools/mods.py` applies
  `.xml.append` (`mod:` find tags incl. Blizz's fork), `.rawappend`, `.rawclobber` and file replacements in
  the main process (workers only read replaced images / sounds); Hyperspace (`hyperspace.xml`, `.lua`) and
  ftlman Lua mods are refused with the reason. `tools/mods.py check|patch` checks mods / writes patched files.
  PAK gets `meta/mods.txt`. Tests: `tests/test_mods.py`; `make_fake_dat.py` also writes `fake_mod.ftl` (Pages CI
  compares native vs Pyodide with it). User mods are never committed (same rule as game assets).
- Browser converter (GitHub Pages, `web/`, details in `web/README.md`): the same `tools/*.py` under Pyodide in a
  Web Worker, the audio helper built with Emscripten (version must match Pyodide's) as a side module.
  `./bin/python -I web/build_site.py build/web [--pyodide-url ./pyodide/]` (needs `emcc` 5.0.3, emsdk in `~/emsdk`).
  `.github/workflows/pages.yml` checks that native and Pyodide (Node, `web/test_node.mjs`) give byte-identical PAKs
  on synthetic data (`tests/make_fake_dat.py`), then deploys. Keep converter code Pyodide-safe: no subprocesses
  or threads on the conversion path (`--jobs 1` = the in-process path the browser uses).
- `--game-exe`: the game executable of the same install (default: `FTLGame.exe` / `FTL` / `FTL.exe` next to
  `--ftl-dat`; error if none). Its name + SHA-256 go into the PAK (`meta/owner.txt`).
- Deploy to PSP: copy `EBOOT.PBP` + `out/FTLPSP.PAK` + the same game exe (`FTLGame.exe`, 5.5 MB, or the Linux / macOS
  `FTL` binary: the copy the PAK was converted from, same file name) to `ms0:/PSP/GAME/FTLPSP/`. The EBOOT hashes the exe at start (under the "Loading..." screen)
  and shows an error screen if it is missing or differs. Desktop reads the exe from the data dir too;
  dev/test bypass (desktop only): `FTLPSP_SKIP_OWNER_CHECK=1`. ctest does not need the exe.
- Releases: every push to `main` (except docs-only) runs `.github/workflows/release.yml`: desktop tests, PSP
  EBOOT (pspdev container), converter zip (`.github/release/package_converter.sh`, prebuilt audio helper for
  Linux + Windows via mingw), then GitHub release `v<VERSION>.<n>` (n = last tag + 1). Assets: psp zip, converter
  zip, EBOOT.PBP. Never a PAK. `web/**` changes don't trigger a release (only the Pages deploy).
  `.github/workflows/cleanup-branches.yml` (run by hand from the Actions tab) deletes `claude/*` branches fully merged into `main`. README screenshots: `docs/screenshots/` (made with the desktop build).
- XMB icon / background / hover music (optional, user's own files, never committed):
  `./bin/python -I tools/pbp_art.py --icon <logo> --background <art> --ftl-dat "<ftl.dat>"` writes
  `local/ICON0.PNG` (144x80), `local/PIC1.PNG` (480x272) and `local/SND0.AT3` (20 s of the title
  music, ATRAC3 LP2, ~325 KB, with the fact delay + smpl loop chunk the XMB needs; it stays silent over
  ~400 KB or without smpl); then delete `build/psp/ftlpsp` and rebuild (the PBP repack doesn't track the art). With
  `--ftl-dat` the clip is decoded by the audio helper (no ffmpeg); `--music FILE` needs ffmpeg. Encoder: atracdenc
  (LGPL-2.1, never vendored): `sh tools/native/at3/build.sh native|windows|wasm OUTDIR` builds it from upstream at a pinned
  commit (our `pcm_io_wav.cpp` replaces libsndfile; cmake + git; windows = mingw g++; wasm = emcmake). Found as
  `tools/atracdenc[.exe]`, on PATH or `~/src/atracdenc/build/src/atracdenc`.
  The XMB title ("FTL: Faster Than Light") is set in CMakeLists.txt.
  Release EBOOTs carry no art (CI has no `local/`). Players get it from the converter: `--eboot EBOOT.PBP`
  (default: `EBOOT.PBP` next to `tools/`, as in the converter zip, which bundles it) writes `EBOOT.PBP` next to
  the PAK with ICON0 (logo crop) / PIC1 from `img/main_menus/main_base2.png`, keeping sections the EBOOT already has;
  SND0 (20 s of the title theme with fades) is added by default when an encoder is found (converter zip: prebuilt
  Linux + Windows atracdenc in `tools/`; page: `web/at3.js` registers the wasm build as the Python module `ftl_at3`);
  `--no-xmb-music` leaves it out. `--xmb-icon` / `--xmb-background IMG` override the sources. The web converter uses the latest release's EBOOT (pages.yml
  copies it into the site and reruns after each release; the user may pick another) and fetches the Steam header (icon) and the FTL wiki title art (background) in the page (CORS ok,
  re-encoded to PNG by the browser), falling back to ftl.dat's art.
  `tools/pbp.py info|set` reads / replaces PBP sections.

## Code conventions

- C++17, `-fno-exceptions -fno-rtti`, no iostream, minimal STL in hot paths (no per-frame heap allocs).
- All platform calls behind `src/platform/` interfaces; game code never includes `pspsdk` headers.
- PSP FPU traps on divide-by-zero / invalid ops (crash with no log). Desktop enables the same traps
  (`feenableexcept`, disable with `FTLPSP_FPE=0`), so any FPE reproduces under ASan on desktop. Guard every
  division by data-derived values (sheet frame counts etc.). Release builds may disable traps later.
- Deterministic sim: fixed timestep, own seeded RNG, no `rand()`, no float time from wall clock in sim.
- Game coordinates in original 1280x720 space; conversion to screen happens in renderer only.
- Memory: every subsystem declares a budget; log peak usage. Heap ~48 MB on HW (viewer FREE readout);
  kernel partition outside the heap only ~764 KB (thread stacks, audio) — keep `PSP_HEAP_SIZE_KB` in mind.
- Textures: power-of-two, ≤512x512, formats chosen by converter, not runtime. Colors are premultiplied alpha
  everywhere (textures, quads, tints).
- Python tools: stdlib + Pillow (+ numpy if needed), Python 3.10+. Converter must be deterministic.
  Exception (user-approved): audio decoding uses a small C helper via ctypes (`tools/native/ftlaudio.c`,
  stb_vorbis), built on first use with the system C compiler; a packaged converter ships it prebuilt.
- Keep data-driven: content from XML; engine only implements rules.

## Workflow

- Desktop build + tests must pass before PSP testing.
- Add a mechanics note in `docs/mechanics/` when implementing a game rule (source of the rule + confidence).
- Update this file's Build section when commands change.
