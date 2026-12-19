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


# ---- CJK fallback fonts (language switching, docs/formats/font.md "CJK fallback fonts") ----
# The game's Japanese fonts carry ~7000 glyphs on 1024-2048 px atlases and its Chinese font is a TTF.
# Only the characters the language's text file uses are kept, repacked onto <=512x512 pages.
PAGE = 512


def _pack(cells: list[tuple[int, np.ndarray, int, int, int]], line_h: int, baseline: int) -> tuple[bytes, list[bytes]]:
    """cells: (cp, alpha HxW, bearingY, bearingX, advance) sorted by cp -> (FNT payload, page TEX payloads)."""
    pages: list[np.ndarray] = []
    recs = []
    x = y = row_h = 0
    cur = None
    for cp, a, by, bx, adv in cells:
        h, w = a.shape
        if cur is None or x + w + 1 > PAGE:
            x, y, row_h = 0, y + row_h, 0
        if cur is None or y + h + 1 > PAGE:
            cur = np.zeros((PAGE, PAGE), np.uint8)
            pages.append(cur)
            x = y = row_h = 0
        cur[y:y + h, x:x + w] = a
        recs.append((cp, x, y, w, h, by, bx, adv, len(pages) - 1))
        x += w + 1
        row_h = max(row_h, h + 1)
    out = bytearray(struct.pack(FNT_HDR_FMT, b"FN", line_h, baseline, len(recs), len(pages)))
    for cp, gx, gy, w, h, by, bx, adv, page in recs:
        out += struct.pack(FNT_GLYPH_FMT, cp, gx, gy, w, h, by, bx, max(0, min(127, adv)), page)
    texs = []
    for i, a in enumerate(pages):
        used = [r[2] + r[4] for r in recs if r[8] == i]
        a = a[: min(PAGE, max(used + [1]) + 1)]
        payload, _info = img.encode_texture(np.stack([a, a, a, a], -1), (a.shape[1], a.shape[0]))
        texs.append(payload)
    return bytes(out), texs


def font_cells(data: bytes, keep: set[int]):
    """Glyph cells of an FTL .font for the codepoints in `keep` (that it has) -> (cells, lineH, baseline)."""
    line_h, baseline, glyphs, pages = parse_font(data)
    cells = []
    for g in sorted(glyphs, key=lambda g: g["cp"]):
        if g["cp"] not in keep or not pages:
            continue
        a = pages[0][g["y"]:g["y"] + g["h"], g["x"]:g["x"] + g["w"]]
        cells.append((g["cp"], np.ascontiguousarray(a), g["by"], g["lpad"], g["lpad"] + g["w"] + g["rpad"]))
    return cells, line_h, baseline


def ttf_cells(data: bytes, px: int, keep: set[int]):
    """A TTF rasterised at `px` pixels for the codepoints in `keep` (Pillow / FreeType) -> (cells, lineH,
    baseline). Without anti-aliasing: at 11-12 px grey edges blur the strokes; 1-bit matches the game's
    pixel fonts."""
    import io

    from PIL import Image, ImageDraw, ImageFont

    f = ImageFont.truetype(io.BytesIO(data), px)
    ascent, descent = f.getmetrics()
    cells = []
    for cp in sorted(keep):
        ch = chr(cp)
        if ch.isspace():
            continue
        l, t, r, b = f.getbbox(ch, mode="1")  # relative to the ascender line
        adv = int(round(f.getlength(ch)))
        if r <= l or b <= t:
            continue
        im = Image.new("L", (r - l, b - t), 0)
        draw = ImageDraw.Draw(im)
        draw.fontmode = "1"
        draw.text((-l, -t), ch, fill=255, font=f)
        cells.append((cp, np.asarray(im, np.uint8), ascent - t, l, adv))
    return cells, ascent + descent + 1, ascent


def subset_font(data: bytes, keep: set[int]) -> tuple[bytes, list[bytes]]:
    """An FTL .font cut down to the codepoints in `keep` (that it has), repacked for the PSP."""
    return _pack(*font_cells(data, keep))


def ttf_font(data: bytes, px: int, keep: set[int]) -> tuple[bytes, list[bytes]]:
    """A TTF rasterised at `px` pixels for the codepoints in `keep`, packed for the PSP."""
    return _pack(*ttf_cells(data, px, keep))
