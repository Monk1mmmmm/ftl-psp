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

## Install

1. Download `FTLPSP-vX.Y.Z-psp.zip` from the latest [release](../../releases/latest). It contains the game
   (`PSP/GAME/FTLPSP/EBOOT.PBP`).
2. Make `FTLPSP.PAK` from your copy of FTL. Use either converter:
   - **In the browser:** open the [converter page](https://monk1mmmmm.github.io/ftl-psp/), pick your `ftl.dat`
     and the game executable (`FTLGame.exe` on Windows, the `FTL` binary on Linux / macOS), press Convert and download the PAK. Everything runs in the browser tab, and nothing
     is uploaded. It takes a few minutes ([web/README.md](web/README.md)). Also pick the release's `EBOOT.PBP`
     to download a copy with the XMB icon and background made from your game's title screen.
   - **Offline (Python):** unzip `FTLPSP-vX.Y.Z-converter.zip` from the release and run it:
     - **Windows:** double-click `convert.bat`. It uses the default Steam install. For another location,
       run `convert.bat "D:\Games\FTL\ftl.dat"`.
     - **Linux/macOS:** run `./convert.sh "/path/to/ftl.dat"`.

     On first run the converter installs Pillow and numpy into a local `.venv`. It takes about 15–30 s and
     writes `output/FTLPSP.PAK` (~160 MB), a copy of the game executable, and `output/EBOOT.PBP`.
     If the converter can't find the executable next to `ftl.dat` (for example on macOS, where it is
     `FTL.app/Contents/MacOS/FTL`), add `--game-exe /path/to/it`.
3. Copy everything to the memory stick:

   ```
   ms0:/PSP/GAME/FTLPSP/EBOOT.PBP     (from the converter: with the XMB icon and background; the psp zip's has none)
   ms0:/PSP/GAME/FTLPSP/FTLPSP.PAK    (from the converter)
   ms0:/PSP/GAME/FTLPSP/FTLGame.exe   (or FTL on Linux / macOS: same install the PAK was made from, same file name)
   ```
4. Start **FTL: Faster Than Light** from the XMB. The first start verifies the game files, which takes a few
   seconds.

Controls are listed in [docs/controls.md](docs/controls.md).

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
