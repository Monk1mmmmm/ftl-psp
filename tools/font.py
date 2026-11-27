"""FTL `.font` bitmap fonts -> FTLPSP font entries. Format notes: docs/formats/font.md.

Fonts stay at 1:1 pixel size: the original pixel fonts are legible at PSP resolution,
which is how text stays readable despite world art being scaled to 0.375.
"""
from __future__ import annotations

import struct

import numpy as np

import img

REC_FMT = ">IHHBBbBbBbB"  # cp, x, y, w, h, bearingY, ?, leftPad, ?, rightPad, ?
FNT_HDR_FMT = "<2sBBHH8x"  # magic, lineHeight, baseline, glyphCount, pageCount
FNT_HDR_SIZE = struct.calcsize(FNT_HDR_FMT)  # 16
FNT_GLYPH_FMT = "<IHHBBbbbB2x"  # cp, x, y, w, h, bearingY, bearingX, advance, page, pad
FNT_GLYPH_SIZE = struct.calcsize(FNT_GLYPH_FMT)  # 16


def parse_font(data: bytes):
    if data[:4] != b"FONT":
        raise ValueError("not a FONT file")
    line_h, baseline = data[5], data[6]
    hdr_size = struct.unpack_from(">I", data, 8)[0]
    count, rec_size = struct.unpack_from(">HH", data, 12)
    glyphs = []
    for i in range(count):
        cp, x, y, w, h, by, _a, lpad, _b, rpad, _c = struct.unpack_from(REC_FMT, data, hdr_size + i * rec_size)
        glyphs.append({"cp": cp, "x": x, "y": y, "w": w, "h": h, "by": by, "lpad": lpad, "rpad": rpad})
    pages = []
    off = data.find(b"TEX\n", hdr_size + count * rec_size)
    while off >= 0:
        w, h = struct.unpack_from(">HH", data, off + 8)
        px_off = off + 32
        pages.append(np.frombuffer(data, np.uint8, w * h, px_off).reshape(h, w))
        off = data.find(b"TEX\n", px_off + w * h)
    return line_h, baseline, glyphs, pages


def convert_font(data: bytes) -> tuple[bytes, list[bytes]]:
    """Returns (FNT payload, [TEX payload per page])."""
    line_h, baseline, glyphs, pages = parse_font(data)
    glyphs.sort(key=lambda g: g["cp"])
    out = bytearray(struct.pack(FNT_HDR_FMT, b"FN", line_h, baseline, len(glyphs), len(pages)))
    for g in glyphs:
        # Advance = left pad + width + right pad (inferred from record bytes; see docs/formats/font.md).
        adv = max(0, min(127, g["lpad"] + g["w"] + g["rpad"]))
        out += struct.pack(FNT_GLYPH_FMT, g["cp"], g["x"], g["y"], g["w"], g["h"], g["by"], g["lpad"], adv, 0)
    texs = []
    for a in pages:
        # Alpha-only atlas -> premultiplied white. Crop to used area to save memory.
        used_h = max([g["y"] + g["h"] for g in glyphs] + [1])
        a = a[: min(a.shape[0], used_h + 1)]
        px = np.stack([a, a, a, a], -1)
        payload, _info = img.encode_texture(px, (a.shape[1], a.shape[0]))
        texs.append(payload)
    return bytes(out), texs
