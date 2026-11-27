"""Image conversion: downscale, pick PSP texture format, pad to pow2, swizzle.

Output payload layout: docs/formats/pak.md ("TEX entry"). Pixels are stored
PREMULTIPLIED alpha; renderer blends with (1, 1-srcA).
"""
from __future__ import annotations

import io
import struct

import numpy as np
from PIL import Image

# sceGu pixel formats
PSM_5650 = 0
PSM_5551 = 1
PSM_4444 = 2
PSM_8888 = 3
PSM_T8 = 5

PSM_NAMES = {PSM_5650: "5650", PSM_5551: "5551", PSM_4444: "4444", PSM_8888: "8888", PSM_T8: "T8"}

TEX_HDR_FMT = "<2sBBHHHHHHHHH10x"  # magic, psm, flags, w, h, tw, th, origW, origH, clutCount, bufW, bufH
TEX_HDR_SIZE = struct.calcsize(TEX_HDR_FMT)  # 32
TEX_FLAG_SWIZZLED = 1

MAX_TEX = 512
T8_PSNR_MIN = 34.0  # dB; below this, fall back to 16-bit format


def _ceil(n: int, m: int) -> int:
    return (n + m - 1) // m * m


def _pow2(n: int, lo: int) -> int:
    p = lo
    while p < n:
        p <<= 1
    return p


def load_rgba(data: bytes) -> Image.Image:
    im = Image.open(io.BytesIO(data))
    im.load()
    return im.convert("RGBA")


def _resize_premul(im: Image.Image, size: tuple[int, int]) -> np.ndarray:
    """Resize RGBA image; returns premultiplied uint8 HxWx4."""
    pm = im.convert("RGBa")
    if pm.size != size:
        fx, fy = pm.size[0] / size[0], pm.size[1] / size[1]
        if fx == fy and fx.is_integer() and fx > 1:
            # Exact integer reduction: box filter keeps pixel art crisp (icons at 0.5).
            pm = pm.reduce(int(fx))
        else:
            pm = pm.resize(size, Image.Resampling.LANCZOS, reducing_gap=3.0)
    a = np.asarray(pm, dtype=np.uint8).copy()
    # Lanczos ringing leaves alpha 1-3 over large empty areas (seen on hardware as a faint
    # lighter rectangle around ships): snap it to fully transparent.
    a[a[..., 3] <= 3] = 0
    # RGBa mode is premultiplied; ensure rgb <= a after filtering
    a[..., :3] = np.minimum(a[..., :3], a[..., 3:4])
    return a


def scale_to(im: Image.Image, size: tuple[int, int]) -> np.ndarray:
    """Scale to an exact size (non-uniform allowed)."""
    return _resize_premul(im, size)


def _half_pixelart(im: Image.Image) -> np.ndarray:
    """2:1 box reduction for pixel art; odd sizes are padded with 1 transparent px first."""
    w, h = im.size
    if w % 2 or h % 2:
        padded = Image.new("RGBA", (w + w % 2, h + h % 2), (0, 0, 0, 0))
        padded.paste(im, (0, 0))
        im = padded
    return _resize_premul(im, (im.size[0] // 2, im.size[1] // 2))


def scale_image(im: Image.Image, scale: float, grid: tuple[int, int] | None = None) -> np.ndarray:
    """Scale to `scale`. With grid=(fw,fh) every animation frame is scaled to an
    integral size independently so frames stay on an exact grid without bleeding."""
    w, h = im.size
    if scale == 1.0:
        return _resize_premul(im, (w, h))
    half = scale == 0.5
    if grid:
        fw, fh = grid
        cols, rows = max(1, w // fw), max(1, h // fh)
        if half:
            nfw, nfh = (fw + 1) // 2, (fh + 1) // 2
        else:
            nfw, nfh = max(1, round(fw * scale)), max(1, round(fh * scale))
        out = np.zeros((rows * nfh, cols * nfw, 4), np.uint8)
        for r in range(rows):
            for c in range(cols):
                fr = im.crop((c * fw, r * fh, c * fw + fw, r * fh + fh))
                out[r * nfh:(r + 1) * nfh, c * nfw:(c + 1) * nfw] = (
                    _half_pixelart(fr) if half else _resize_premul(fr, (nfw, nfh)))
        return out
    if half:
        return _half_pixelart(im)
    return _resize_premul(im, (max(1, round(w * scale)), max(1, round(h * scale))))


def _psnr(a: np.ndarray, b: np.ndarray) -> float:
    mse = np.mean((a.astype(np.float32) - b.astype(np.float32)) ** 2)
    return 99.0 if mse == 0 else float(10 * np.log10(255.0 ** 2 / mse))


_BAYER4 = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) + 0.5) / 16.0


def _q(x: np.ndarray, bits: int, dither: np.ndarray | None = None) -> np.ndarray:
    m = (1 << bits) - 1
    if dither is None:
        return (x.astype(np.uint32) * m + 127) // 255
    v = x.astype(np.float32) * m / 255.0 + (dither - 0.5)
    return np.clip(np.rint(v), 0, m).astype(np.uint32)


def _pack16(px: np.ndarray, psm: int, dither: bool = False) -> np.ndarray:
    d = None
    if dither:
        h, w = px.shape[:2]
        d = np.tile(_BAYER4, ((h + 3) // 4, (w + 3) // 4))[:h, :w]
    r, g, b, a = (px[..., i] for i in range(4))
    if psm == PSM_5650 and d is not None:
        return (_q(r, 5, d) | (_q(g, 6, d) << 5) | (_q(b, 5, d) << 11)).astype("<u2")
    if psm == PSM_5650:
        v = _q(r, 5) | (_q(g, 6) << 5) | (_q(b, 5) << 11)
    elif psm == PSM_5551:
        v = _q(r, 5) | (_q(g, 5) << 5) | (_q(b, 5) << 10) | ((a >= 128).astype(np.uint32) << 15)
    elif psm == PSM_4444:
        v = _q(r, 4) | (_q(g, 4) << 4) | (_q(b, 4) << 8) | (_q(a, 4) << 12)
    else:
        raise ValueError(psm)
    return v.astype("<u2")


def _try_t8(px: np.ndarray):
    """Return (indices HxW uint8, palette Nx4 uint8 incl. a fully transparent entry, psnr, pad_index) or None.

    A transparent palette entry is guaranteed so pow2 padding samples as
    transparent under bilinear filtering."""
    flat = px.reshape(-1, 4)
    packed = np.ascontiguousarray(flat).view(np.uint32).reshape(-1)
    uniq, inv = np.unique(packed, return_inverse=True)
    if len(uniq) <= 255 or (len(uniq) == 256 and uniq[0] == 0):
        pal = uniq.view(np.uint8).reshape(-1, 4)
        idx = inv.astype(np.uint8).reshape(px.shape[:2])
        psnr = 99.0
    else:
        # Lossy: quantize premultiplied pixels (treated as plain RGBA by the quantizer).
        im = Image.fromarray(np.ascontiguousarray(px), "RGBA")
        q = im.quantize(255, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
        pal = np.array(q.getpalette(rawmode="RGBA"), np.uint8).reshape(-1, 4)[:255]
        idx = np.asarray(q, np.uint8)
        psnr = _psnr(pal[idx], px)
    zero = np.where(np.all(pal == 0, axis=1))[0]
    if len(zero):
        pad = int(zero[0])
    else:
        pal = np.vstack([pal, np.zeros((1, 4), np.uint8)])
        pad = len(pal) - 1
    # The quantizer may map fully transparent pixels to a near-transparent color (alpha 1-2),
    # which shows as a faint rectangle over the whole image on screen. Force them to the
    # exactly transparent entry.
    idx = idx.copy()
    idx[px[..., 3] == 0] = pad
    if psnr < 99.0:
        psnr = _psnr(pal[idx], px)
    return idx, pal, psnr, pad


def _replicate_edge(buf: np.ndarray, w: int, h: int) -> None:
    """Copy last column/row into the 1-px border. The GE's bilinear filter reaches one
    texel past the content at the right/bottom edge (verified on PSP-E1000: a
    transparent border showed as a see-through line under full-screen backgrounds)."""
    bh, bw = buf.shape[:2]
    if bw > w:
        buf[:h, w] = buf[:h, w - 1]
    if bh > h:
        buf[h, : min(bw, w + 1)] = buf[h - 1, : min(bw, w + 1)]


def _swizzle(buf: np.ndarray, width_bytes: int, height: int) -> bytes:
    a = np.frombuffer(buf.tobytes(), np.uint8).reshape(height // 8, 8, width_bytes // 16, 16)
    return a.transpose(0, 2, 1, 3).tobytes()


def encode_texture(px: np.ndarray, orig_size: tuple[int, int], force_psm: int | None = None) -> tuple[bytes, dict]:
    """px: premultiplied HxWx4 uint8. Returns (payload, info)."""
    h, w = px.shape[:2]
    if w > MAX_TEX or h > MAX_TEX:
        raise ValueError(f"texture {w}x{h} exceeds {MAX_TEX}")
    alpha = px[..., 3]
    opaque = bool(np.all(alpha == 255))
    binary_alpha = bool(np.all((alpha == 0) | (alpha == 255)))

    psm = force_psm
    t8 = None
    if psm is None or psm == PSM_T8:
        t8 = _try_t8(px)
        exact = t8[2] >= 99.0
        # Opaque art with smooth gradients (backgrounds) bands badly in 256 colors: use dithered 5650.
        if psm is None and not exact and (opaque or t8[2] < T8_PSNR_MIN):
            t8 = None
            psm = PSM_5650 if opaque else PSM_5551 if binary_alpha else PSM_4444
        else:
            psm = PSM_T8

    bpp = 1 if psm == PSM_T8 else 4 if psm == PSM_8888 else 2
    tw = _pow2(w, 16 if bpp == 1 else 8 if bpp == 2 else 4)
    th = _pow2(h, 8)
    # Stored buffer is smaller than tw x th: stride rounded to 16 bytes, rows to 8 (swizzle
    # block). Keep >=1 transparent column/row past the content unless it fills the pow2
    # size, so bilinear sampling at the right/bottom edge never reads the next row.
    px_per_16 = 16 // bpp
    bw = _ceil(w + (1 if w < tw else 0), px_per_16)
    bh = _ceil(h + (1 if h < th else 0), 8)
    bw, bh = min(bw, max(tw, px_per_16)), min(bh, th)
    clut = b""
    if psm == PSM_T8:
        idx, pal, psnr, pad_index = t8
        buf = np.full((bh, bw), pad_index, np.uint8)
        buf[:h, :w] = idx
        _replicate_edge(buf, w, h)
        pal_full = np.zeros((256, 4), np.uint8)
        pal_full[: len(pal)] = pal
        clut = pal_full.tobytes()  # 8888 ABGR in memory = RGBA byte order
        clut_count = 256
    else:
        psnr = None
        clut_count = 0
        full = np.zeros((bh, bw, 4), np.uint8)
        full[:h, :w] = px
        _replicate_edge(full, w, h)
        buf = full if psm == PSM_8888 else _pack16(full, psm, dither=(psm == PSM_5650))
    pixels = _swizzle(buf, bw * bpp, bh)
    hdr = struct.pack(TEX_HDR_FMT, b"TX", psm, TEX_FLAG_SWIZZLED, w, h, tw, th, orig_size[0], orig_size[1], clut_count, bw, bh)
    payload = hdr + clut + pixels
    info = {"psm": PSM_NAMES[psm], "w": w, "h": h, "tw": tw, "th": th, "bw": bw, "bh": bh, "bytes": len(payload), "psnr": psnr}
    return payload, info


def decode_texture(payload: bytes) -> np.ndarray:
    """Inverse of encode_texture (for tests/preview). Returns premultiplied HxWx4."""
    magic, psm, flags, w, h, tw, th, ow, oh, cc, bw, bh = struct.unpack_from(TEX_HDR_FMT, payload)
    assert magic == b"TX"
    off = TEX_HDR_SIZE
    pal = None
    if cc:
        pal = np.frombuffer(payload, np.uint8, cc * 4, off).reshape(cc, 4)
        off += cc * 4
    bpp = 1 if psm == PSM_T8 else 4 if psm == PSM_8888 else 2
    wb = bw * bpp
    raw = np.frombuffer(payload, np.uint8, wb * bh, off)
    if flags & TEX_FLAG_SWIZZLED:
        raw = raw.reshape(bh // 8, wb // 16, 8, 16).transpose(0, 2, 1, 3).reshape(-1)
    if psm == PSM_T8:
        out = pal[raw.reshape(bh, bw)]
    elif psm == PSM_8888:
        out = raw.reshape(bh, bw, 4)
    else:
        v = raw.view("<u2").reshape(bh, bw).astype(np.uint32)

        def ex(x, bits):
            return ((x * 255 + ((1 << bits) - 1) // 2) // ((1 << bits) - 1)).astype(np.uint8)

        if psm == PSM_5650:
            out = np.stack([ex(v & 31, 5), ex((v >> 5) & 63, 6), ex((v >> 11) & 31, 5), np.full_like(v, 255, np.uint8)], -1)
        elif psm == PSM_5551:
            out = np.stack([ex(v & 31, 5), ex((v >> 5) & 31, 5), ex((v >> 10) & 31, 5), ((v >> 15) * 255).astype(np.uint8)], -1)
        else:
            out = np.stack([ex(v & 15, 4), ex((v >> 4) & 15, 4), ex((v >> 8) & 15, 4), ex((v >> 12) & 15, 4)], -1)
    return np.ascontiguousarray(out[:h, :w])
