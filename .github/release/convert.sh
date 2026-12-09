#!/bin/sh
# Makes FTLPSP.PAK from your own FTL install. Usage: ./convert.sh /path/to/ftl.dat [--game-exe PATH]
# Needs Python 3.10+. Output: output/FTLPSP.PAK + a copy of the game exe.
set -eu
cd "$(dirname "$0")"
[ $# -ge 1 ] || { echo "Usage: $0 /path/to/ftl.dat [--game-exe PATH]"; exit 1; }
dat="$1"; shift
[ -x .venv/bin/python ] || python3 -m venv .venv
.venv/bin/python -m pip install -q -r requirements.txt
mkdir -p output
.venv/bin/python -I tools/convert.py --ftl-dat "$dat" --out output/FTLPSP.PAK "$@"
gd=$(dirname "$dat")
for e in FTLGame.exe FTL.exe FTL; do [ -f "$gd/$e" ] && { cp "$gd/$e" output/; break; }; done
echo "Done. Copy output/FTLPSP.PAK and the game exe to ms0:/PSP/GAME/FTLPSP/ next to EBOOT.PBP."
