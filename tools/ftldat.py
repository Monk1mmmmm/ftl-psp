#!/usr/bin/env python3
"""Reader for FTL 1.6.x `ftl.dat` (PKG archive). See docs/formats/ftl-dat.md.

Usage:
  ftldat.py list    <ftl.dat> [--filter GLOB]
  ftldat.py extract <ftl.dat> <outdir> [--filter GLOB]
"""
from __future__ import annotations

import argparse
import fnmatch
import os
import struct
import sys
import zlib
from dataclasses import dataclass

MAGIC = b"PKG\n"
FLAG_DEFLATED = 1


@dataclass(frozen=True)
class Entry:
    name: str
    hash: int
    flags: int
    offset: int
    size: int
    unpacked_size: int


class FtlDat:
    def __init__(self, path: str):
        self.path = path
        self._f = open(path, "rb")
        hdr = self._f.read(16)
        magic, hdr_size, entry_size, count, names_size = struct.unpack(">4sHHII", hdr)
        if magic != MAGIC:
            raise ValueError(f"{path}: not a PKG archive (magic {magic!r})")
        if hdr_size != 16 or entry_size < 20:
            raise ValueError(f"{path}: unexpected header/entry size {hdr_size}/{entry_size}")
        raw = [self._f.read(entry_size) for _ in range(count)]
        names = self._f.read(names_size)
        self.entries: list[Entry] = []
        self.by_name: dict[str, Entry] = {}
        for r in raw:
            h, flags_name, off, size, usize = struct.unpack(">IIIII", r[:20])
            name_off = flags_name & 0xFFFFFF
            end = names.index(b"\0", name_off)
            e = Entry(names[name_off:end].decode("utf-8"), h, flags_name >> 24, off, size, usize)
            self.entries.append(e)
            self.by_name[e.name] = e

    def read(self, name_or_entry: str | Entry) -> bytes:
        e = self.by_name[name_or_entry] if isinstance(name_or_entry, str) else name_or_entry
        self._f.seek(e.offset)
        data = self._f.read(e.size)
        if e.flags & FLAG_DEFLATED:
            data = zlib.decompress(data)
        if len(data) != e.unpacked_size:
            raise ValueError(f"{e.name}: size mismatch {len(data)} != {e.unpacked_size}")
        return data

    def match(self, pattern: str | None) -> list[Entry]:
        if not pattern:
            return list(self.entries)
        return [e for e in self.entries if fnmatch.fnmatch(e.name, pattern)]

    def close(self) -> None:
        self._f.close()


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p_list = sub.add_parser("list")
    p_list.add_argument("dat")
    p_list.add_argument("--filter")
    p_ex = sub.add_parser("extract")
    p_ex.add_argument("dat")
    p_ex.add_argument("outdir")
    p_ex.add_argument("--filter")
    a = ap.parse_args(argv)

    dat = FtlDat(a.dat)
    if a.cmd == "list":
        for e in dat.match(a.filter):
            print(f"{e.unpacked_size:10d}  {e.name}")
    elif a.cmd == "extract":
        root = os.path.realpath(a.outdir)
        n = 0
        for e in dat.match(a.filter):
            dst = os.path.realpath(os.path.join(root, e.name))
            if not dst.startswith(root + os.sep):
                print(f"skip unsafe path: {e.name}", file=sys.stderr)
                continue
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as f:
                f.write(dat.read(e))
            n += 1
        print(f"extracted {n} files to {root}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
