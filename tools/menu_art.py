"""Main-menu button art the original does not have, put together from its own buttons' letters.

The FTL main menu buttons (img/main_menus/<word>_<state>.png, translated ones in
img/loc-<lang>/main_menus/) are a pixel font with a glow. LOAD is spelled from letters of the other
buttons at full resolution, in each state (on / select2 / off), then converted like every other image.
Nothing is bundled: the letters come from the user's ftl.dat at conversion time.

- English: letters of TUTORIAL, OPTIONS, STATS and CREDITS.
- Latin-script translations and Russian: the translated word (tools/ui_text.py) from letters of that
  language's buttons, else of the other languages' buttons of the same script (all one pixel font).
- Japanese / Chinese (no button has the characters needed): the word drawn with the game's CJK font
  (fonts/ja/mplus10.font x3, fonts/zh-Hans/black.ttf) in the style measured on that language's
  CONTINUE button (outline colour, translucent inside, glow).
"""
from __future__ import annotations

import io

import numpy as np
from PIL import Image, ImageFilter

import font
import ui_text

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

# The words on each language's buttons, spaces left out (one bright column run per letter).
BUTTONS = {
    "en": {"continue": "CONTINUE", "start": "NEWGAME", "tutorial": "TUTORIAL", "stats": "STATS",
           "options": "OPTIONS", "credits": "CREDITS", "quit": "QUIT"},
    "de": {"continue": "FORTFAHREN", "start": "NEUESSPIEL", "tutorial": "TUTORIAL", "stats": "STATISTIK",
           "options": "OPTIONEN", "credits": "MITWIRKENDE", "quit": "BEENDEN"},
    "es": {"continue": "CONTINUAR", "start": "NUEVAPARTIDA", "tutorial": "TUTORIAL", "stats": "ESTADÍSTICAS",
           "options": "OPCIONES", "credits": "CRÉDITOS", "quit": "SALIR"},
    "fr": {"continue": "CONTINUER", "start": "NOUVELLEPARTIE", "tutorial": "TUTORIEL", "stats": "STATS",
           "options": "OPTIONS", "credits": "CRÉDITS", "quit": "QUITTER"},
    "it": {"continue": "CONTINUA", "start": "NUOVAPARTITA", "tutorial": "TUTORIAL", "stats": "STATISTICHE",
           "options": "OPZIONI", "credits": "RICONOSCIMENTI", "quit": "ESCI"},
    "pl": {"continue": "KONTYNUUJ", "start": "NOWAGRA", "tutorial": "SAMOUCZEK", "stats": "STATYSTYKI",
           "options": "OPCJE", "credits": "AUTORZY", "quit": "WYJŚCIE"},
    "pt": {"continue": "CONTINUAR", "start": "NOVOJOGO", "tutorial": "TUTORIAL", "stats": "ESTATÍSTICAS",
           "options": "OPÇÕES", "credits": "CRÉDITOS", "quit": "SAIR"},
    "ru": {"continue": "ПРОДОЛЖИТЬ", "start": "НОВАЯИГРА", "tutorial": "ОБУЧЕНИЕ", "stats": "СТАТИСТИКА",
           "options": "НАСТРОЙКИ", "credits": "СОЗДАТЕЛИ", "quit": "ВЫХОД"},
}
LATIN = ("de", "es", "fr", "it", "pl", "pt")
CJK = {"ja": ("fonts/ja/mplus10.font", 0, 3), "zh-Hans": ("fonts/zh-Hans/black.ttf", 48, 1)}  # font, ttf px, scale


def word_for(lang: str) -> str:
    return ui_text.table(lang).get("LOAD", "LOAD").upper()


def synthetic_names(dat=None) -> list[str]:
    """English LOAD art, plus each translation's when `dat` has that language's menu buttons."""
    names = [f"img/main_menus/{w}_{s}.png" for w in WORDS for s in STATES]
    for lang in ui_text.LANGS:
        if dat is None or f"img/loc-{lang}/main_menus/continue_on.png" in dat.by_name:
            names += [f"img/loc-{lang}/main_menus/load_{s}.png" for s in STATES]
    return names


def _open(dat, name: str) -> Image.Image:
    return Image.open(io.BytesIO(dat.read(name))).convert("RGBA")


def _load(dat, word: str, state: str) -> Image.Image:
    return _open(dat, f"img/main_menus/{word}_{state}.png")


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


def _spell(sources: list[tuple[str, int, int]], state: str, dat, left: str, right: str) -> Image.Image:
    """sources: (image name with {state}, core start, core end) per letter, in order."""
    pieces = []
    for i, (src, a, b) in enumerate(sources):
        # One seam column on the inner sides (two touching letters make the original 2-px seam).
        if i > 0:
            a -= 1
        if i < len(sources) - 1:
            b += 1
        im = _open(dat, src.format(state=state))
        pieces.append(im.crop((a, 0, b, im.size[1])))
    h = pieces[0].size[1]
    lim = _open(dat, left.format(state=state)).crop((0, 0, GLOW, h))  # the glow before a full-height stroke
    rim = _open(dat, right.format(state=state))
    rim = rim.crop((rim.size[0] - GLOW, 0, rim.size[0], h))
    out = Image.new("RGBA", (GLOW + sum(p.size[0] for p in pieces) + GLOW, h), (0, 0, 0, 0))
    x = 0
    for p in [lim] + pieces + [rim]:
        out.paste(p, (x, 0))
        x += p.size[0]
    return out


def _letter_pool(dat, langs: tuple[str, ...]) -> dict[str, tuple[str, int, int]]:
    """letter -> (image name pattern, core start, core end), first language first."""
    pool: dict[str, tuple[str, int, int]] = {}
    for lang in langs:
        folder = "img/main_menus" if lang == "en" else f"img/loc-{lang}/main_menus"
        for file, word in BUTTONS[lang].items():
            name = f"{folder}/{file}_{{state}}.png"
            if name.format(state="on") not in dat.by_name:
                continue
            cores = _letter_cores(_open(dat, name.format(state="on")))
            if len(cores) != len(word):  # a modded button: skip it
                continue
            for ch, (a, b) in zip(word, cores):
                pool.setdefault(ch, (name, a, b))
    return pool


def _compose_letters(dat, lang: str, state: str) -> Image.Image:
    order = (lang,) + (("en",) + tuple(x for x in LATIN if x != lang) if lang in LATIN else ())
    pool = _letter_pool(dat, order)
    word = word_for(lang)
    missing = [c for c in word if c not in pool]
    if missing:
        raise ValueError(f"LOAD ({lang}): no button has the letters {''.join(missing)}")
    folder = f"img/loc-{lang}/main_menus"
    return _spell([pool[c] for c in word], state, dat, f"{folder}/options_{{state}}.png",
                  f"{folder}/credits_{{state}}.png")


def _style(ref: Image.Image) -> dict:
    """Outline / inside / glow colours and the text box of a CJK button (its CONTINUE art)."""
    a = np.asarray(ref).astype(np.int32)
    al = a[..., 3]

    def mode(m):
        px = a[m].reshape(-1, 4)
        vals, cnt = np.unique(px, axis=0, return_counts=True)
        return tuple(int(v) for v in vals[np.argmax(cnt)])

    ring = al >= 250
    inside = (al >= 100) & (al < 240)
    glow = (al > 8) & (al < 60)
    ys, xs = np.where(ring)
    gl = a[glow]
    return {
        "ring": mode(ring),
        "inside": tuple(int(v) for v in np.median(a[inside].reshape(-1, 4), axis=0)) if inside.any() else mode(ring),
        "glow": tuple(int(v) for v in np.median(gl[:, :3], axis=0)) if len(gl) else (255, 255, 255),
        "glow_a": int(np.percentile(al[(al > 0) & (al < 100)], 95)) if ((al > 0) & (al < 100)).any() else 90,
        "top": int(ys.min()), "bottom": int(ys.max()) + 1, "left": int(xs.min()), "right": ref.size[0] - int(xs.max()) - 1,
        "size": ref.size,
    }


def _cjk_mask(dat, lang: str, word: str, height: int) -> np.ndarray:
    """The word as a 0..255 mask of its strokes, `height` px tall (the reference button's text height)."""
    src, px, scale = CJK[lang]
    if px:  # TTF: anti-aliased at the button's text size, outlined like the game's buttons
        from PIL import ImageDraw, ImageFont
        f = ImageFont.truetype(io.BytesIO(dat.read(src)), px)
        l, t, r, b = f.getbbox(word)
        im = Image.new("L", (r - l + 4, b - t + 4), 0)
        ImageDraw.Draw(im).text((2 - l, 2 - t), word, fill=255, font=f)
        bb = im.getbbox()
        im = im.crop(bb)
        im = im.resize((max(1, round(im.size[0] * height / im.size[1])), height), Image.LANCZOS)
        return np.asarray(im)
    cells, line_h, baseline = font.font_cells(dat.read(src), {ord(c) for c in word})
    by_cp = {c[0]: c for c in cells}
    missing = [c for c in word if ord(c) not in by_cp]
    if missing:
        raise ValueError(f"LOAD ({lang}): the font has no {''.join(missing)}")
    width = sum(by_cp[ord(c)][4] for c in word)
    m = np.zeros((line_h + 4, width), np.uint8)
    x = 0
    for c in word:
        _, g, by, lpad, adv = by_cp[ord(c)]
        y = max(0, baseline - by)
        h, w = g.shape
        m[y:y + h, x + lpad:x + lpad + w] = np.maximum(m[y:y + h, x + lpad:x + lpad + w], g)
        x += adv
    ys, xs = np.where(m > 0)
    m = np.where(m[ys.min():ys.max() + 1, xs.min():xs.max() + 1] > 127, 255, 0).astype(np.uint8)
    return np.kron(m, np.ones((scale, scale), np.uint8))


def _compose_cjk(dat, lang: str, state: str) -> Image.Image:
    st = _style(_open(dat, f"img/loc-{lang}/main_menus/continue_{state}.png"))
    _, px, scale = CJK[lang]
    ring_w = scale if not px else 2  # outline: one source pixel (bitmap font) / 2 px (TTF)
    box_h = st["bottom"] - st["top"]
    glyph = _cjk_mask(dat, lang, word_for(lang), box_h - 2 * ring_w)
    h, w = st["size"][1], st["left"] + glyph.shape[1] + 2 * ring_w + st["right"]
    m = np.zeros((h, w), np.uint8)
    y0 = st["top"] + ring_w + max(0, (box_h - glyph.shape[0] - 2 * ring_w) // 2)
    gh = min(glyph.shape[0], h - y0)
    m[y0:y0 + gh, st["left"] + ring_w:st["left"] + ring_w + glyph.shape[1]] = glyph[:gh]
    inside = m.astype(np.float32) / 255.0
    outer = np.asarray(Image.fromarray(m).filter(ImageFilter.MaxFilter(2 * ring_w + 1)), np.float32) / 255.0
    ring = np.clip(outer - inside, 0, 1)
    blur = np.asarray(Image.fromarray((outer * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2 * scale + 1)),
                      np.float32) / 255.0
    glow_a = np.clip(blur * st["glow_a"] * 1.2, 0, st["glow_a"]) * (1 - outer)
    # Straight-alpha "over" of ring, inside and glow layers.
    rgb = np.zeros((h, w, 3), np.float32)
    a = np.zeros((h, w), np.float32)
    for col, alpha in ((st["glow"], glow_a / 255.0), (st["inside"][:3], inside * st["inside"][3] / 255.0),
                       (st["ring"][:3], ring * st["ring"][3] / 255.0)):
        rgb = rgb * a[..., None] * (1 - alpha[..., None]) + np.array(col, np.float32) * alpha[..., None]
        a = a * (1 - alpha) + alpha
        rgb = np.where(a[..., None] > 0, rgb / np.maximum(a[..., None], 1e-6), 0)
    out = np.dstack([np.clip(rgb, 0, 255), np.clip(a * 255, 0, 255)]).round().astype(np.uint8)
    return Image.fromarray(out, "RGBA")


def compose(dat, name: str) -> Image.Image:
    """name: one of synthetic_names()."""
    base = name.rsplit("/", 1)[1][:-4]
    word, state = base.rsplit("_", 1)
    if name.startswith("img/loc-"):
        lang = name.split("/")[1][4:]
        return _compose_cjk(dat, lang, state) if lang in CJK else _compose_letters(dat, lang, state)
    text = WORDS[word]
    sources = []
    for ch in text:
        src, idx = LETTERS[ch]
        cores = _letter_cores(_load(dat, src, "on"))  # same layout in every state
        if len(cores) != len(src):
            raise ValueError(f"{src}: found {len(cores)} letters, expected {len(src)}")
        a, b = cores[idx]
        sources.append((f"img/main_menus/{src}_{{state}}.png", a, b))
    return _spell(sources, state, dat, "img/main_menus/options_{state}.png", "img/main_menus/credits_{state}.png")
