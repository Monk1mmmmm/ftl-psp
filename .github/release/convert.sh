#!/bin/sh
# Makes FTLPSP.PAK from your own FTL install. Usage: ./convert.sh /path/to/ftl.dat [--game-exe PATH]
# Needs Python 3.10+. Output: output/FTLPSP.PAK, a copy of the game exe, and (with EBOOT.PBP in this
# folder, as in the release zip) output/EBOOT.PBP with the XMB icon and background.
set -eu
cd "$(dirname "$0")"
[ $# -ge 1 ] || { echo "Usage: $0 /path/to/ftl.dat [--game-exe PATH]"; exit 1; }
dat="$1"; shift
[ -x .venv/bin/python ] || python3 -m venv .venv
.venv/bin/python -m pip install -q -r requirements.txt
mkdir -p output
# Mods: every .ftl / .zip in the mods folder, in file name order (see mods/README.txt).
if [ -d mods ]; then set -- --mods-dir mods "$@"; fi
.venv/bin/python -I tools/convert.py --ftl-dat "$dat" --out output/FTLPSP.PAK "$@"
exe=""; prev=""
for a in "$@"; do [ "$prev" = "--game-exe" ] && exe="$a"; case "$a" in --game-exe=*) exe="${a#--game-exe=}";; esac; prev="$a"; done
if [ -z "$exe" ]; then
  gd=$(dirname "$dat")
  for e in FTLGame.exe FTL FTL.exe; do [ -f "$gd/$e" ] && { exe="$gd/$e"; break; }; done
fi
[ -n "$exe" ] && cp "$exe" output/
if [ -f output/EBOOT.PBP ]; then
  echo "Done. Copy everything in output/ (EBOOT.PBP, FTLPSP.PAK, the game exe) to ms0:/PSP/GAME/FTLPSP/."
else
  echo "Done. Copy output/FTLPSP.PAK and the game exe to ms0:/PSP/GAME/FTLPSP/ next to EBOOT.PBP."
fi
