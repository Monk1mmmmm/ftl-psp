#!/usr/bin/env python3
"""Read and rewrite the sections of a PSP EBOOT.PBP (stdlib only, Pyodide-safe).

Layout (public format, e.g. psdevwiki "EBOOT.PBP"): magic "\\0PBP", version 0x00010000, then eight
little-endian u32 offsets of PARAM.SFO, ICON0.PNG, ICON1.PMF, PIC0.PNG, PIC1.PNG, SND0.AT3,
DATA.PSP, DATA.PSAR. A section runs from its offset to the next one; an empty section has size 0.

Usage:
  pbp.py info EBOOT.PBP
  pbp.py set EBOOT.PBP OUT.PBP [--icon0 F] [--pic1 F] [--snd0 F] ...  (an empty file removes one)
"""
from __future__ import annotations

import argparse
import struct
import sys

MAGIC = b"\0PBP"
VERSION = 0x00010000
NAMES = ("PARAM.SFO", "ICON0.PNG", "ICON1.PMF", "PIC0.PNG", "PIC1.PNG", "SND0.AT3", "DATA.PSP", "DATA.PSAR")
HEADER = 8 + 4 * len(NAMES)


def read(data: bytes) -> dict[str, bytes]:
    if len(data) < HEADER or data[:4] != MAGIC:
        raise ValueError("not an EBOOT.PBP")
    offs = list(struct.unpack_from("<8I", data, 8)) + [len(data)]
    if offs[0] < HEADER or any(b < a for a, b in zip(offs, offs[1:])):
        raise ValueError("EBOOT.PBP: bad section offsets")
    return {n: bytes(data[offs[i]:offs[i + 1]]) for i, n in enumerate(NAMES)}


def write(sections: dict[str, bytes]) -> bytes:
    """Sections back to back in the fixed order, no padding (like pspsdk's pack-pbp)."""
    out = bytearray(HEADER)
    offs = []
    for n in NAMES:
        offs.append(len(out))
        out += sections.get(n, b"")
    out[:HEADER] = MAGIC + struct.pack("<I8I", VERSION, *offs)
    return bytes(out)


def replace(data: bytes, **new: bytes) -> bytes:
    """EBOOT with some sections replaced, e.g. replace(eboot, ICON0=png, PIC1=png)."""
    s = read(data)
    for key, val in new.items():
        name = next((n for n in NAMES if n.split(".")[0] == key.upper()), None)
        if name is None or name in ("PARAM.SFO", "DATA.PSP", "DATA.PSAR"):
            raise ValueError(f"cannot replace {key}")
        s[name] = val
    return write(s)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info").add_argument("pbp")
    p = sub.add_parser("set")
    p.add_argument("pbp")
    p.add_argument("out")
    for k in ("icon0", "icon1", "pic0", "pic1", "snd0"):
        p.add_argument(f"--{k}")
    a = ap.parse_args(argv)
    with open(a.pbp, "rb") as f:
        data = f.read()
    if a.cmd == "info":
        for n, b in read(data).items():
            print(f"{n:10} {len(b):9} bytes")
        return 0
    new = {}
    for k in ("icon0", "icon1", "pic0", "pic1", "snd0"):
        path = getattr(a, k)
        if path:
            with open(path, "rb") as f:
                new[k] = f.read()
    with open(a.out, "wb") as f:
        f.write(replace(data, **new))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
