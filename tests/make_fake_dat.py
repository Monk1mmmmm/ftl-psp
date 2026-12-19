#!/usr/bin/env python3
"""Writes a small synthetic ftl.dat (PKG archive, docs/formats/ftl-dat.md) plus a fake game exe,
for converter tests that must run without the real game: every input kind the converter handles
(images incl. anim sheets, full-screen and UI art, the menu buttons tools/menu_art.py reads, data
XML, a bitmap font, WAV sounds, Ogg music if ffmpeg can encode Vorbis). No game data involved.

Usage: make_fake_dat.py OUTDIR   -> OUTDIR/ftl.dat, OUTDIR/FTLGame.exe
"""
from __future__ import annotations

import io
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zlib

import numpy as np
from PIL import Image


def _png(arr: np.ndarray) -> bytes:
    b = io.BytesIO()
    Image.fromarray(arr, "RGBA").save(b, "PNG")
    return b.getvalue()


def _noise_image(w: int, h: int, seed: int) -> bytes:
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w]
    a = np.zeros((h, w, 4), np.uint8)
    a[..., 0] = (x * 255 // max(1, w - 1)).astype(np.uint8)
    a[..., 1] = (y * 255 // max(1, h - 1)).astype(np.uint8)
    a[..., 2] = rng.integers(0, 256, (h, w), dtype=np.uint8)
    a[..., 3] = np.where((x // 7 + y // 5) % 3 == 0, 0, 255).astype(np.uint8)
    return _png(a)


def _flat_image(w: int, h: int, colors: int, seed: int) -> bytes:
    """Few colours: the converter's paletted (T8) path."""
    rng = np.random.default_rng(seed)
    pal = rng.integers(0, 256, (colors, 4), dtype=np.uint8)
    pal[:, 3] = 255
    pal[0] = 0
    idx = ((np.arange(w)[None, :] // 3 + np.arange(h)[:, None] // 4) % colors)
    return _png(pal[idx])


def _menu_word(word: str, state: str) -> bytes:
    """Main-menu button: GLOW margin, one bright block per letter, dark seams between them."""
    glow, lw, seam, h = 6, 9, 2, 20
    w = glow * 2 + len(word) * lw + (len(word) - 1) * seam
    a = np.zeros((h, w, 4), np.uint8)
    a[2:-2, :, :] = (40, 80, 120, 120)  # glow
    v = {"on": 255, "select2": 230, "off": 150}[state]
    for i in range(len(word)):
        x0 = glow + i * (lw + seam)
        a[3:-3, x0:x0 + lw] = (v, v, v, 255)
    return _png(a)


def _font() -> bytes:
    """Minimal FTL bitmap font (docs/formats/font.md): 3 glyphs, one 64x16 alpha page."""
    rec = ">IHHBBbBbBbB"
    glyphs = [(65, 0, 0, 7, 10, 9, 0, 1, 0, 1, 0), (66, 8, 0, 7, 10, 9, 0, 1, 0, 1, 0), (32, 16, 0, 3, 1, 0, 0, 0, 0, 1, 0)]
    hdr_size = 16
    head = b"FONT" + bytes([1, 12, 9, 0]) + struct.pack(">IHH", hdr_size, len(glyphs), struct.calcsize(rec))
    body = b"".join(struct.pack(rec, *g) for g in glyphs)
    w, h = 64, 16
    px = bytes((x * 7 + y * 13) & 0xFF for y in range(h) for x in range(w))
    tex = b"TEX\n" + b"\0" * 4 + struct.pack(">HH", w, h) + b"\0" * 20 + px
    return head + body + tex


def _wav(rate: int, channels: int, seconds: float, freq: float) -> bytes:
    n = int(rate * seconds)
    fr = bytearray()
    for i in range(n):
        v = int(9000 * math.sin(2 * math.pi * freq * i / rate))
        fr += struct.pack("<h", v) * channels
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(fr))
    return b.getvalue()


def _ogg(seconds: float, freq: float) -> bytes | None:
    """Ogg Vorbis via ffmpeg (None if it is missing or has no Vorbis encoder)."""
    ff = shutil.which("ffmpeg")
    if not ff:
        return None
    with tempfile.TemporaryDirectory() as d:
        src, dst = os.path.join(d, "a.wav"), os.path.join(d, "a.ogg")
        with open(src, "wb") as f:
            f.write(_wav(44100, 2, seconds, freq))
        for codec in ("libvorbis", "vorbis"):
            extra = ["-strict", "-2", "-ac", "2"] if codec == "vorbis" else []
            r = subprocess.run([ff, "-v", "error", "-y", "-i", src, "-c:a", codec, *extra, dst],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if r.returncode == 0 and os.path.exists(dst):
                with open(dst, "rb") as f:
                    return f.read()
    return None


def entries() -> list[tuple[str, bytes, bool]]:
    """(name, data, deflate) list."""
    e: list[tuple[str, bytes, bool]] = []
    e.append(("data/animations.xml", b'<animSheet name="fx" w="128" h="32" fw="32" fh="32">effects/fx_sheet.png</animSheet>\n'
              b'<animSheet name="cr" w="140" h="35" fw="35" fh="35">people/human_base.png</animSheet>\n', False))
    e.append(("data/blueprints.xml", b"<shipBlueprint name=\"TEST\"><class>Test</class></shipBlueprint>\n" * 50, True))
    e.append(("data/text_misc.xml", "<text name=\"x\">café</text>\n".encode(), False))
    e.append(("data/text-de.xml", b"<text/>", False))  # a translation
    e.append(("img/ship/test_base.png", _noise_image(300, 200, 1), False))
    e.append(("img/ship/test_big.png", _noise_image(1500, 700, 2), True))  # shrunk to fit
    e.append(("img/main_menus/main_base2.png", _noise_image(1280, 720, 3), False))  # full screen
    e.append(("img/main_menus/Loading_1.png", _flat_image(200, 40, 6, 4), False))
    e.append(("img/icons/s_test.png", _flat_image(32, 32, 5, 5), False))
    e.append(("img/effects/fx_sheet.png", _noise_image(128, 32, 6), False))
    e.append(("img/effects/door_sheet.png", _flat_image(175, 70, 8, 7), False))
    e.append(("img/people/human_base.png", _noise_image(140, 35, 8), False))
    e.append(("img/loc-de/x.png", _flat_image(8, 8, 2, 9), False))  # translated art
    for word in ("tutorial", "options", "stats", "credits"):
        for st in ("on", "select2", "off"):
            e.append((f"img/main_menus/{word}_{st}.png", _menu_word(word, st), False))
    e.append(("fonts/test.font", _font(), False))
    e.append(("audio/waves/ui/click.wav", _wav(44100, 2, 0.3, 880), False))
    e.append(("audio/waves/ui/beep.wav", _wav(22050, 1, 0.2, 440), False))
    ogg = _ogg(3.0, 220)
    if ogg:
        e.append(("audio/music/test_explore.ogg", ogg, False))
        e.append(("audio/waves/weapons/zap.ogg", _ogg(0.5, 660) or ogg, False))
        e.append(("audio/music/bp_MUS_TitleScreen.ogg", _ogg(3.0, 330) or ogg, False))  # XMB music
    e.append(("readme.txt", b"skipped", False))
    return e


def write_dat(path: str, items: list[tuple[str, bytes, bool]]) -> None:
    names = bytearray()
    name_offs = []
    for n, _, _ in items:
        name_offs.append(len(names))
        names += n.encode() + b"\0"
    data_off = 16 + 20 * len(items) + len(names)
    table = bytearray()
    blobs = bytearray()
    for (n, d, deflate), noff in zip(items, name_offs):
        stored = zlib.compress(d) if deflate else d
        table += struct.pack(">IIIII", zlib.crc32(n.encode()), (1 if deflate else 0) << 24 | noff,
                             data_off + len(blobs), len(stored), len(d))
        blobs += stored
    with open(path, "wb") as f:
        f.write(struct.pack(">4sHHII", b"PKG\n", 16, 20, len(items), len(names)))
        f.write(table)
        f.write(names)
        f.write(blobs)


def write_mod(path: str) -> None:
    """A small Slipstream mod for the converter's --mod (XML edits, a raw append, a new image)."""
    import zipfile
    files = {
        "data/blueprints.xml.append": '<mod:findName type="shipBlueprint" name="TEST"><mod-append:modded/>'
                                      '</mod:findName>\n<shipBlueprint name="FAKE_MOD_SHIP"/>\n',
        "data/text_misc.xml.rawappend": '<text name="fake_mod">modded</text>\n',
        "img/ship/fake_mod_base.png": _noise_image(48, 24, 7),
        "mod-appendix/metadata.xml": "<metadata><title>Fake mod</title><version>1.0</version></metadata>",
    }
    with zipfile.ZipFile(path, "w") as z:
        for k, v in files.items():
            info = zipfile.ZipInfo(k, date_time=(2020, 1, 1, 0, 0, 0))
            z.writestr(info, v)


def main(argv: list[str]) -> int:
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    os.makedirs(argv[0], exist_ok=True)
    items = entries()
    write_dat(os.path.join(argv[0], "ftl.dat"), items)
    with open(os.path.join(argv[0], "FTLGame.exe"), "wb") as f:
        f.write(b"MZ" + bytes(range(256)) * 64)
    write_mod(os.path.join(argv[0], "fake_mod.ftl"))
    print(f"wrote {argv[0]}/ftl.dat ({len(items)} entries, music {'yes' if any(n.startswith('audio/music') for n, _, _ in items) else 'no'})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
