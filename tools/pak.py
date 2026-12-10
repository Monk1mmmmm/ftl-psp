"""FTLPSP.PAK writer/reader. Format: docs/formats/pak.md. All little-endian."""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass

MAGIC = b"FPAK"
VERSION = 1
HEADER_FMT = "<4sIIIIIII"  # magic, version, count, tocOff, namesOff, namesSize, flags, reserved
HEADER_SIZE = struct.calcsize(HEADER_FMT)  # 32
TOC_FMT = "<IIIIIHH"  # hash, nameOff, dataOff, size, rawSize, type, flags
TOC_SIZE = struct.calcsize(TOC_FMT)  # 24
ALIGN = 64

TYPE_RAW = 0
TYPE_TEX = 1
TYPE_DATA = 2  # text/xml
TYPE_FONT = 3
TYPE_SOUND = 4
TYPE_MUSIC = 5

FLAG_ZLIB = 1


def fnv1a32(s: str) -> int:
    h = 0x811C9DC5
    for b in s.encode("utf-8"):
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


@dataclass
class _Item:
    name: str
    type: int
    data: bytes
    raw_size: int
    flags: int


class PakWriter:
    def __init__(self) -> None:
        self.items: dict[str, _Item] = {}

    def add(self, name: str, type_: int, data: bytes, compress: bool = False) -> None:
        if name in self.items:
            raise ValueError(f"duplicate pak entry {name}")
        raw = len(data)
        flags = 0
        if compress:
            c = zlib.compress(data, 9)
            if len(c) < raw:
                data, flags = c, FLAG_ZLIB
        self.items[name] = _Item(name, type_, data, raw, flags)

    def write(self, path: str) -> dict:
        """Writes the PAK, streaming the entries (no second in-memory copy of the payloads)."""
        items = sorted(self.items.values(), key=lambda i: (fnv1a32(i.name), i.name))
        names = bytearray()
        name_offs = []
        for it in items:
            name_offs.append(len(names))
            names += it.name.encode("utf-8") + b"\0"
        toc_off = HEADER_SIZE
        names_off = toc_off + TOC_SIZE * len(items)
        data_off = _align(names_off + len(names))
        toc = bytearray()
        cur = data_off
        for it, noff in zip(items, name_offs):
            toc += struct.pack(TOC_FMT, fnv1a32(it.name), noff, cur, len(it.data), it.raw_size, it.type, it.flags)
            cur += _align(len(it.data))
        hdr = struct.pack(HEADER_FMT, MAGIC, VERSION, len(items), toc_off, names_off, len(names), 0, 0)
        with open(path, "wb") as f:
            f.write(hdr)
            f.write(toc)
            f.write(names)
            f.write(b"\0" * (data_off - names_off - len(names)))
            for it in items:
                f.write(it.data)
                f.write(b"\0" * (_align(len(it.data)) - len(it.data)))
        return {"entries": len(items), "bytes": cur}


def _align(n: int) -> int:
    return (n + ALIGN - 1) & ~(ALIGN - 1)


class PakReader:
    def __init__(self, path: str) -> None:
        self.f = open(path, "rb")
        magic, ver, count, toc_off, names_off, names_size, _, _ = struct.unpack(HEADER_FMT, self.f.read(HEADER_SIZE))
        if magic != MAGIC or ver != VERSION:
            raise ValueError("bad pak")
        self.f.seek(toc_off)
        toc = self.f.read(TOC_SIZE * count)
        self.f.seek(names_off)
        names = self.f.read(names_size)
        self.entries = {}
        for i in range(count):
            h, noff, off, size, raw, typ, flags = struct.unpack_from(TOC_FMT, toc, i * TOC_SIZE)
            name = names[noff:names.index(b"\0", noff)].decode()
            self.entries[name] = (off, size, raw, typ, flags)

    def read(self, name: str) -> bytes:
        off, size, raw, _, flags = self.entries[name]
        self.f.seek(off)
        d = self.f.read(size)
        return zlib.decompress(d) if flags & FLAG_ZLIB else d
