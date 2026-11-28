#!/usr/bin/env python3
"""Make the XMB art for EBOOT.PBP from the user's own images.

Usage:
  pbp_art.py --icon <logo image> --background <background image> [--out local]

Writes <out>/ICON0.PNG (144x80, the game's tile in the XMB) and <out>/PIC1.PNG (480x272,
shown behind the XMB when the game is selected). The output directory is gitignored: the art
belongs to its owners and is never committed. CMake picks the files up when they exist.
"""
from __future__ import annotations

import argparse
import os
import sys

from PIL import Image


def fit(im: Image.Image, w: int, h: int, anchor_x: float = 0.5) -> Image.Image:
    """Crop to the target aspect (keeping `anchor_x` of the spare width on the left), then resize."""
    im = im.convert("RGB")
    sw, sh = im.size
    want = w / h
    if sw / sh > want:  # too wide: crop width
        cw = round(sh * want)
        x0 = round((sw - cw) * anchor_x)
        im = im.crop((x0, 0, x0 + cw, sh))
    else:  # too tall: crop height (centred)
        ch = round(sw / want)
        y0 = (sh - ch) // 2
        im = im.crop((0, y0, sw, y0 + ch))
    return im.resize((w, h), Image.LANCZOS)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--icon", help="logo image -> ICON0.PNG (144x80)")
    ap.add_argument("--icon-anchor", type=float, default=1.0,
                    help="horizontal crop anchor for a wide logo, 0 = keep left, 1 = keep right (default 1)")
    ap.add_argument("--background", help="background image -> PIC1.PNG (480x272)")
    ap.add_argument("--out", default="local")
    a = ap.parse_args(argv)
    if not a.icon and not a.background:
        ap.error("give --icon and/or --background")
    os.makedirs(a.out, exist_ok=True)
    if a.icon:
        fit(Image.open(a.icon), 144, 80, a.icon_anchor).save(os.path.join(a.out, "ICON0.PNG"))
        print("wrote", os.path.join(a.out, "ICON0.PNG"))
    if a.background:
        fit(Image.open(a.background), 480, 272).save(os.path.join(a.out, "PIC1.PNG"))
        print("wrote", os.path.join(a.out, "PIC1.PNG"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
