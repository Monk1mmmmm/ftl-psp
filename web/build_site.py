#!/usr/bin/env python3
"""Assembles the browser converter (GitHub Pages site) into OUTDIR.

  build_site.py OUTDIR [--pyodide-url URL] [--audio-lib PATH]

The site is static: the page and worker (web/), the converter's Python sources (tools/) and the
audio helper (tools/native/ftlaudio.c) built as a Pyodide side module, so tools/audio.py loads it
through ctypes exactly as on desktop. Pyodide itself comes from its CDN (--pyodide-url overrides,
e.g. a local copy for offline tests). Contains no game data.

Building the helper needs emcc of the same Emscripten version as the Pyodide release
(EMSCRIPTEN_VERSION below); --audio-lib uses a prebuilt one instead.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys

PYODIDE_VERSION = "314.0.8"
EMSCRIPTEN_VERSION = "5.0.3"  # pyodide-lock.json "platform": emscripten_5_0_3
PYODIDE_CDN = f"https://cdn.jsdelivr.net/pyodide/v{PYODIDE_VERSION}/full/"

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(ROOT, "web")
TOOLS = ["convert.py", "audio.py", "font.py", "ftldat.py", "img.py", "menu_art.py", "mods.py", "owner.py", "pak.py", "pbp.py", "pbp_art.py", "ui_text.py"]
PAGE = ["index.html", "app.js", "worker.js", "zip.js", "at3.js", "style.css"]
AT3 = ["atracdenc.mjs", "atracdenc.wasm", "atracdenc-LICENSE.txt"]  # XMB music encoder (LGPL-2.1)


def build_audio_lib(out: str) -> None:
    emcc = shutil.which("emcc")
    if not emcc:
        sys.exit("build_site: emcc not found (Emscripten " + EMSCRIPTEN_VERSION + "), or pass --audio-lib")
    ver = subprocess.run([emcc, "--version"], capture_output=True, text=True, check=True).stdout
    m = re.search(r"\) (\d+\.\d+\.\d+)", ver)
    if not m or m.group(1) != EMSCRIPTEN_VERSION:
        sys.exit(f"build_site: emcc {m.group(1) if m else '?'} found, Pyodide {PYODIDE_VERSION} needs {EMSCRIPTEN_VERSION}")
    subprocess.run([emcc, "-O2", "-fPIC", "-sSIDE_MODULE=1", "-o", out,
                    os.path.join(ROOT, "tools", "native", "ftlaudio.c")], check=True)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("outdir")
    ap.add_argument("--pyodide-url", default=PYODIDE_CDN, help="Pyodide distribution URL (ends with /)")
    ap.add_argument("--audio-lib", help="prebuilt libftlaudio.so (Pyodide side module)")
    ap.add_argument("--at3-dir", help="prebuilt atracdenc.mjs / .wasm (tools/native/at3/build.sh wasm DIR)")
    a = ap.parse_args(argv)
    if not a.pyodide_url.endswith("/"):
        a.pyodide_url += "/"

    out = os.path.abspath(a.outdir)
    if os.path.exists(out):
        shutil.rmtree(out)
    conv = os.path.join(out, "converter")
    os.makedirs(conv)
    for f in PAGE:
        shutil.copy(os.path.join(WEB, f), os.path.join(out, f))
    with open(os.path.join(out, "config.js"), "w") as f:
        f.write(f"export const PYODIDE_URL = {json.dumps(a.pyodide_url)};\n")
    open(os.path.join(out, ".nojekyll"), "w").close()
    for f in TOOLS:
        shutil.copy(os.path.join(ROOT, "tools", f), os.path.join(conv, f))
    lib = os.path.join(conv, "libftlaudio.so")
    if a.audio_lib:
        shutil.copy(a.audio_lib, lib)
    else:
        build_audio_lib(lib)
    if a.at3_dir:
        for f in AT3:
            shutil.copy(os.path.join(a.at3_dir, f), os.path.join(conv, f))
    else:
        subprocess.run(["sh", os.path.join(ROOT, "tools", "native", "at3", "build.sh"), "wasm", conv], check=True)
    with open(os.path.join(ROOT, "VERSION")) as f:
        version = f.read().strip()
    with open(os.path.join(conv, "manifest.json"), "w") as f:
        json.dump({"version": version, "pyodide": PYODIDE_VERSION, "files": TOOLS + ["libftlaudio.so"]}, f, indent=1)
    print(f"site written to {out} (Pyodide {a.pyodide_url})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
