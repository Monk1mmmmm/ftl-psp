"""Main-menu button art the original does not have, put together from its own buttons' letters.

The FTL main menu buttons (img/main_menus/<word>_<state>.png) are a pixel font with a glow.
LOAD is spelled from letters of TUTORIAL, OPTIONS, STATS and CREDITS at full resolution, in
each state (on / select2 / off), then converted like every other image. Nothing is bundled:
the letters come from the user's ftl.dat at conversion time.
"""
from __future__ import annotations

import io

from PIL import Image

STATES = ("on", "select2", "off")
# letter -> (source word, index of the letter in it)
LETTERS = {
    "L": ("tutorial", 7),
    "O": ("options", 0),
    "A": ("stats", 2),
    "D": ("credits", 3),
}
WORDS = {"load": "LOAD"}
GLOW = 6  # transparent-to-glow margin left and right of the text in the originals


def synthetic_names() -> list[str]:
    return [f"img/main_menus/{w}_{s}.png" for w in WORDS for s in STATES]


def _load(dat, word: str, state: str) -> Image.Image:
    return Image.open(io.BytesIO(dat.read(f"img/main_menus/{word}_{state}.png"))).convert("RGBA")


def _letter_cores(im: Image.Image) -> list[tuple[int, int]]:
    """Column runs of the white letter fill (the 'on' art); letters are split by darker seams."""
    w, h = im.size
    px = im.load()
    bright = [max(px[x, y][3] * max(px[x, y][:3]) // 255 for y in range(h)) > 200 for x in range(w)]
    runs, start = [], None
    for x, b in enumerate(bright + [False]):
        if b and start is None:
            start = x
        elif not b and start is not None:
            runs.append((start, x))
            start = None
    return runs


def compose(dat, name: str) -> Image.Image:
    """name: img/main_menus/<word>_<state>.png from synthetic_names()."""
    base = name.rsplit("/", 1)[1][:-4]
    word, state = base.rsplit("_", 1)
    text = WORDS[word]
    pieces = []
    for i, ch in enumerate(text):
        src, idx = LETTERS[ch]
        cores = _letter_cores(_load(dat, src, "on"))  # same layout in every state
        if len(cores) != len(src):
            raise ValueError(f"{src}: found {len(cores)} letters, expected {len(src)}")
        a, b = cores[idx]
        # One seam column on the inner sides (two touching letters make the original 2-px seam).
        if i > 0:
            a -= 1
        if i < len(text) - 1:
            b += 1
        im = _load(dat, src, state)
        pieces.append(im.crop((a, 0, b, im.size[1])))
    h = pieces[0].size[1]
    left = _load(dat, "options", state)  # its O: the glow before a full-height stroke
    left = left.crop((0, 0, GLOW, h))
    right = _load(dat, "credits", state)
    right = right.crop((right.size[0] - GLOW, 0, right.size[0], h))
    out = Image.new("RGBA", (GLOW + sum(p.size[0] for p in pieces) + GLOW, h), (0, 0, 0, 0))
    x = 0
    for p in [left] + pieces + [right]:
        out.paste(p, (x, 0))
        x += p.size[0]
    return out
