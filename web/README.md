# Browser asset converter (GitHub Pages)

A static page that runs the asset converter (`tools/convert.py`) in the user's browser with
[Pyodide](https://pyodide.org) (CPython, numpy and Pillow compiled to WebAssembly). The user picks their own
`ftl.dat` and game executable. Both are mounted read-only in a Web Worker (WORKERFS reads them in pieces and
copies nothing whole), converted, and the PAK is offered as a download. **Nothing is uploaded and the site holds
no game data.** It targets desktop browsers; phones lack the memory.

Live at https://monk1mmmmm.github.io/ftl-psp/ once Pages is enabled (Settings → Pages → Source: GitHub Actions).

## Pieces

| File | Role |
|---|---|
| `index.html`, `app.js`, `style.css` | page: file pickers, options, progress (parses the converter's `images i/N` / `audio i/N` lines), download |
| `worker.js` | module worker: loads Pyodide + numpy + Pillow, fetches `converter/`, mounts the files, runs `convert.main()`, returns the PAK as a Blob |
| `build_site.py` | assembles the site: page files, `config.js` (Pyodide URL), `converter/` = `tools/*.py` + `libftlaudio.so` + `manifest.json` |
| `test_node.mjs` | runs the site's `converter/` under Pyodide in Node (tests, CI) |

The Python is **the same `tools/` code as the desktop converter**. The differences:

- No processes in the browser, so `convert.py` runs in one process (`_SerialExecutor`, also used for `--jobs 1`).
- The audio helper `tools/native/ftlaudio.c` is built with Emscripten as a Pyodide **side module**
  (`-sSIDE_MODULE=1`). `tools/audio.py` loads it through ctypes as on desktop, since a prebuilt
  `libftlaudio.so` next to it takes precedence. The side module needs the **same Emscripten version Pyodide was built
  with**. `build_site.py` checks it (`PYODIDE_VERSION` / `EMSCRIPTEN_VERSION`; Pyodide's `pyodide-lock.json`
  `info.platform` names it).

The browser and desktop converters produce **byte-identical PAKs**. CI checks this on synthetic data before
every deploy (`.github/workflows/pages.yml`). It pins the native numpy and Pillow to the versions in that
Pyodide release.

Speed: Pyodide runs at about 1.6× the native single-process time, measured on synthetic data. A full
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
