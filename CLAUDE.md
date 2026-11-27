# FTL-PSP

Fan reimplementation of the FTL: Faster Than Light (v1.6.x, incl. Advanced Edition) engine for Sony PSP.
Target hardware: PSP-E1000 (Street), ARK CFW, 32 MB RAM. Full plan: `docs/PROJECT_OUTLINE.md`.

## Hard rules

- **Never commit or distribute original game assets** (images, audio, XML, text, fonts) or anything
  derived from them (converted PAK, extracted files, screenshots for docs are OK only locally).
  `.gitignore` must cover `build/`, `extracted/`, `*.PAK`, `out/`.
- **Clean-room.** Do not disassemble/decompile `FTLGame.exe` or use code from decompiled/leaked sources.
  Allowed references: the game's own data files, public wiki/modding docs, observed behaviour.
  If a rule is unknown, document the assumption in `docs/mechanics/` and mark it `UNVERIFIED`.
- Game install (read-only, never write there):
  `/mnt/c/Program Files (x86)/Steam/steamapps/common/FTL Faster Than Light/ftl.dat`
  (Windows: `C:\Program Files (x86)\Steam\steamapps\common\FTL Faster Than Light`).
- Real hardware is the acceptance test. Emulator passing ≠ done. Mention when a change is untested on HW.

## Decisions

English only. Advanced Edition on. Binary-only release (EBOOT + packaged converter), repo private.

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
tests/             desktop unit + replay tests
docs/              outline, mechanics notes, format notes (formats/ftl-dat.md, formats/pak.md)
```

## Build

- Desktop: `cmake -S . -B build/desktop -G Ninja && cmake --build build/desktop && ctest --test-dir build/desktop --output-on-failure`
  (ASan+UBSan on by default; `-DFTLPSP_ASAN=OFF` to disable)
- PSP: `cmake -S . -B build/psp -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PSPDEV/psp/share/pspdev.cmake && cmake --build build/psp`
  → `build/psp/EBOOT.PBP`
- Desktop smoke: `FTLPSP_FRAMES=90 FTLPSP_SCREENSHOT=<scratch>/desk.bmp build/desktop/ftlpsp_desktop`
  (keys: arrows, Z=X, X=O, A=□, S=△, Q=L, W=R, Enter=Start, Backspace=Select, IJKL=nub)
- PSP smoke (emulator): `PPSSPPHeadless --timeout-emulated=3 --screenshot-at=2:<scratch>/psp.png "$PWD/build/psp/EBOOT.PBP"`
- Extract game data for inspection (gitignored): `./bin/python -I tools/ftldat.py extract "<ftl.dat>" extracted --filter 'data/*'`
- Assets (planned): `./bin/python -I tools/convert.py --ftl-dat "<ftl.dat>" --out out/FTLPSP.PAK`
- Deploy to PSP: copy `EBOOT.PBP` (+ `FTLPSP.PAK` once it exists) to `ms0:/PSP/GAME/FTLPSP/`

## Code conventions

- C++17, `-fno-exceptions -fno-rtti`, no iostream, minimal STL in hot paths (no per-frame heap allocs).
- All platform calls behind `src/platform/` interfaces; game code never includes `pspsdk` headers.
- Deterministic sim: fixed timestep, own seeded RNG, no `rand()`, no float time from wall clock in sim.
- Game coordinates in original 1280x720 space; conversion to screen happens in renderer only.
- Memory: every subsystem declares a budget; log peak usage. Assume ~24 MB usable total.
- Textures: power-of-two, ≤512x512, prefer CLUT8 / 4444; formats chosen by converter, not runtime.
- Python tools: stdlib + Pillow (+ numpy if needed), Python 3.10+. Converter must be deterministic.
- Keep data-driven: content from XML; engine only implements rules.

## Workflow

- Desktop build + tests must pass before PSP testing.
- Add a mechanics note in `docs/mechanics/` when implementing a game rule (source of the rule + confidence).
- Update this file's Build section when commands change.
