# FTL-PSP

A fan reimplementation of the *FTL: Faster Than Light* engine (1.6.x with Advanced Edition) for the
Sony PSP. It runs on real hardware with custom firmware.

**No game data is included.** You need your own copy of FTL. A converter turns its `ftl.dat` into the
PSP data pack (`FTLPSP.PAK`), and the game checks at start-up that you have the matching game executable.

| | |
|---|---|
| ![Title](docs/screenshots/title.png) | ![Hangar](docs/screenshots/hangar.png) |
| ![Combat](docs/screenshots/combat.png) | ![Store](docs/screenshots/store.png) |
| ![Ship upgrades](docs/screenshots/ship.png) | |

*Screenshots are from the desktop build at the PSP's native 480×272.*

## Requirements

- A PSP with custom firmware such as ARK. Developed on an E1000 (Street). The PSP-1000 (32 MB) uses smaller
  caches and fits in emulation (peak ~8 MB of ~18 MB heap) but is not yet tested on hardware.
- FTL: Faster Than Light 1.6.x (Steam/GOG/Humble), installed on a PC.
- A desktop browser (Chrome, Edge, Firefox) to run the converter, or Python 3.10 or newer for the offline one.

## Install in the browser (easiest)

Everything comes from one page; you don't need the releases.

1. Open the [converter page](https://monk1mmmmm.github.io/ftl-psp/) in a desktop browser.
2. Pick your `ftl.dat` and the game executable (`FTLGame.exe` on Windows, the `FTL` binary on Linux / macOS)
   from your FTL install, then press Convert. It takes a few minutes. Everything runs in the browser tab and
   nothing is uploaded ([web/README.md](web/README.md)).
3. Download `FTLPSP.zip` and unzip it to the root of the memory stick. It holds `PSP/GAME/FTLPSP/` with the
   game (the latest release's `EBOOT.PBP`, with the XMB icon, background and hover music added), `FTLPSP.PAK` and your
   game executable.
4. Start **FTL: Faster Than Light** from the XMB. The first start verifies the game files, which takes a few
   seconds.

The XMB icon is the Steam store banner and the background the FTL wiki's title art, both fetched by the page;
if they can't be fetched, both come from your game's title screen. The page shows a preview of both, and
under "Use your own pictures" you can pick others. The hover music is 20 s of the game's
title theme. To use another EBOOT than the latest release, pick it on the page.

## Mods

Slipstream mods (`.ftl` / `.zip`) can be built into the PAK: add them under "Mods" on the converter page,
put them in the converter zip's `mods/` folder, or pass `--mod FILE`. They apply in list / file name order.
Mods that need Hyperspace (Multiverse, Fishier Than Light and others) are not supported, and the converter
says so. Details and the list of mods tried: [docs/formats/mods.md](docs/formats/mods.md).

## Install with the offline converter (Python)

1. Download `FTLPSP-vX.Y.Z-converter.zip` from the latest [release](../../releases/latest) and unzip it. It
   includes the game's `EBOOT.PBP`.
2. Run it:
   - **Windows:** double-click `convert.bat`. It uses the default Steam install. For another location,
     run `convert.bat "D:\Games\FTL\ftl.dat"`.
   - **Linux/macOS:** run `./convert.sh "/path/to/ftl.dat"`.

   On first run the converter installs Pillow and numpy into a local `.venv`. It takes about 15–30 s and
   writes `output/FTLPSP.PAK` (~160 MB), a copy of the game executable, and `output/EBOOT.PBP` (the game, with
   the XMB icon and background made from the title screen and 20 s of the title theme as the hover music; the
   release's own EBOOT has none, since they are game art). If the converter can't find the executable next to `ftl.dat` (for example on macOS, where it is
   `FTL.app/Contents/MacOS/FTL`), add `--game-exe /path/to/it`. `--xmb-icon IMAGE` / `--xmb-background IMAGE`
   use other pictures, and `--no-xmb-music` leaves the music out. The music encoder (atracdenc) is included for
   Windows and Linux; on macOS put an [atracdenc](https://github.com/dcherednik/atracdenc) build on PATH.
3. Copy everything in `output/` to the memory stick:

   ```
   ms0:/PSP/GAME/FTLPSP/EBOOT.PBP
   ms0:/PSP/GAME/FTLPSP/FTLPSP.PAK
   ms0:/PSP/GAME/FTLPSP/FTLGame.exe   (or FTL on Linux / macOS: same install the PAK was made from, same file name)
   ```
4. Start **FTL: Faster Than Light** from the XMB.

Controls are listed in [docs/controls.md](docs/controls.md).

The game runs the PSP at its top speed, 333 MHz (if your firmware or a plugin has not already set it
higher). That costs some battery life. To keep the firmware's clock instead, create a text file `env.txt` next
to the EBOOT with the line `clock=keep`, or `clock=222` (also 266, 300, 333) for a fixed speed. See
[docs/performance.md](docs/performance.md). (Not yet tested on real hardware.)

## Releases

Every push to `main` that passes the tests is published automatically by
[.github/workflows/release.yml](.github/workflows/release.yml) as release `v<VERSION>.<n>`. The tag number
goes up by one each time. Edit [VERSION](VERSION) to start a new series, for example `0.2` gives `v0.2.0`.
Release notes list the commits since the previous tag. The browser converter is deployed to GitHub Pages
by [.github/workflows/pages.yml](.github/workflows/pages.yml) when `tools/` or `web/` change.

## Building from source

See [CLAUDE.md](CLAUDE.md#build) for the full build, test and asset commands. Short version:

```sh
# desktop (SDL2), with tests
cmake -S . -B build/desktop -G Ninja && cmake --build build/desktop && ctest --test-dir build/desktop
# PSP (pspdev toolchain)
cmake -S . -B build/psp -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PSPDEV/psp/share/pspdev.cmake && cmake --build build/psp
```

## Legal

This is a non-commercial fan project. It is not affiliated with or endorsed by Subset Games. FTL: Faster
Than Light and its art, music and text belong to Subset Games, and none of them are in this repository or
its releases. The engine is a clean-room reimplementation based on the game's data files, public
community documentation and observed behaviour; see [docs/CREDITS.md](docs/CREDITS.md).

## License

The source code in this repository is released under the [MIT License](LICENSE).

This license covers only the code written for this project. It does not cover
*FTL: Faster Than Light* or any of its assets (images, audio, text, data files),
which belong to their respective owners and are never part of this repository.
Third-party code keeps its own license (e.g. `stb_vorbis` is public domain).
