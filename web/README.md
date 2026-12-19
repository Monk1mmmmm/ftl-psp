# Browser asset converter (GitHub Pages)

A static page that runs the asset converter (`tools/convert.py`) in the user's browser with
[Pyodide](https://pyodide.org) (CPython, numpy and Pillow compiled to WebAssembly). The user picks their own
`ftl.dat` and game executable. Both are mounted read-only in a Web Worker (WORKERFS reads them in pieces and
copies nothing whole), converted, and the PAK is offered as a download, also as `FTLPSP.zip` (`zip.js`,
stored) with `PSP/GAME/FTLPSP/` holding the EBOOT (the one picked, else the latest release's, which the Pages
deploy copies next to the page as `EBOOT.PBP` + `eboot.json` and redeploys after every release: a copy with the XMB icon and background,
fetched from the Steam store and the FTL wiki by the page, else ftl.dat's title screen, and the XMB hover music
from ftl.dat's title theme), the PAK and the picked
game executable. **Nothing is uploaded and the site holds
no game data.** It targets desktop browsers; phones lack the memory.

Live at https://monk1mmmmm.github.io/ftl-psp/ once Pages is enabled (Settings, Pages, Source: GitHub Actions).

## Pieces

| File | Role |
|---|---|
| `index.html`, `app.js`, `style.css` | page: file pickers, XMB icon / background preview (fetched or own pictures, cropped to the XMB aspect in the page), options (XMB music, optional EBOOT), progress (parses the converter's `images i/N` / `audio i/N` lines), download |
| `worker.js` | module worker: loads Pyodide + numpy + Pillow, fetches `converter/`, mounts the files, runs `convert.main()`, returns the PAK as a Blob |
| `build_site.py` | assembles the site: page files, `config.js` (Pyodide URL), `converter/` = `tools/*.py` + `libftlaudio.so` + `atracdenc.mjs/.wasm` + `manifest.json` |
| mods | the page's mod list sends `checkMods` to the worker (`tools/mods.py load_mod` per file, mounted at `/mods`) and shows each verdict; Convert stays off while a mod is unsupported. The conversion passes them as `--mod /mods/<name>` in list order |
| `at3.js` | loads the ATRAC3 encoder (atracdenc, LGPL-2.1, built with Emscripten by `tools/native/at3/build.sh wasm`) and registers it as the Python module `ftl_at3`, which `tools/pbp_art.py` uses for the XMB music |
| `test_node.mjs` | runs the site's `converter/` under Pyodide in Node (tests, CI) |

The Python is **the same `tools/` code as the desktop converter**. The differences:

- No processes in the browser, so `convert.py` runs in one process (`_SerialExecutor`, also used for `--jobs 1`).
- The audio helper `tools/native/ftlaudio.c` is built with Emscripten as a Pyodide **side module**
  (`-sSIDE_MODULE=1`). `tools/audio.py` loads it through ctypes as on desktop, since a prebuilt
  `libftlaudio.so` next to it takes precedence. The side module needs the **same Emscripten version Pyodide was built
  with**. `build_site.py` checks it (`PYODIDE_VERSION` / `EMSCRIPTEN_VERSION`; Pyodide's `pyodide-lock.json`
  `info.platform` names it).
- The XMB music encoder runs as a program on desktop (`tools/atracdenc[.exe]`, PATH) and as a separate
  Emscripten ES module in the page (`at3.js`, a fresh instance per conversion). Its output differs from the
  native one in a few bytes (float math), so CI checks only that the browser EBOOT gets a SND0, not bytes.

The browser and desktop converters produce **byte-identical PAKs**. CI checks this on synthetic data before
every deploy (`.github/workflows/pages.yml`). It pins the native numpy and Pillow to the versions in that
Pyodide release.

Speed: Pyodide runs at about 1.6x the native single-process time, measured on synthetic data. A full
conversion is single-threaded and takes a few minutes. Memory: the converted entries (~160 MB) stay in the
WASM heap, and the PAK is written to the in-memory FS and handed to the page in 16 MB chunks.

## Build and test locally

```sh
# Emscripten 5.0.3 (matches Pyodide 314.0.8)
git clone --depth 1 https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install 5.0.3 && ~/emsdk/emsdk activate 5.0.3 && source ~/emsdk/emsdk_env.sh
./bin/python -I web/build_site.py build/web            # Pyodide from the jsDelivr CDN
cd build/web && python3 -m http.server 8000             # open http://localhost:8000/
```

Offline or CDN-less: unpack a Pyodide release (`pyodide-<ver>.tar.bz2` from its GitHub releases; only
the core files plus the numpy / Pillow wheels are needed) into `build/web/pyodide/`, then build with
`--pyodide-url ./pyodide/`.

Node check, native vs browser output:

```sh
./bin/python -I tests/make_fake_dat.py /tmp/fake
./bin/python -I tools/convert.py --ftl-dat /tmp/fake/ftl.dat --out /tmp/native/FTLPSP.PAK
node web/test_node.mjs build/web <pyodide dir> /tmp/fake/ftl.dat /tmp/fake/FTLGame.exe /tmp/web/FTLPSP.PAK
cmp /tmp/native/FTLPSP.PAK /tmp/web/FTLPSP.PAK
```

To update Pyodide, bump `PYODIDE_VERSION` / `EMSCRIPTEN_VERSION` in `build_site.py`, the same values plus
`NATIVE_PIP` (numpy and Pillow versions from `pyodide-lock.json`) in `pages.yml`.
