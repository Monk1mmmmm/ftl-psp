#!/usr/bin/env python3
"""Make the XMB art and hover music for EBOOT.PBP from the user's own files.

Usage:
  pbp_art.py [--icon <logo image>] [--background <image>]
             [--music <audio file> | --ftl-dat <ftl.dat>] [--out local]

Writes into <out>/ (gitignored: the art and music belong to their owners, never committed):
  ICON0.PNG  144x80, the game's tile in the XMB
  PIC1.PNG   480x272, shown behind the XMB while the game is highlighted
  SND0.AT3   ATRAC3 clip the XMB plays while the game is highlighted. --ftl-dat takes the
             game's title music (audio/music/bp_MUS_TitleScreen.ogg); --music any file ffmpeg
             reads. Needs ffmpeg and the open-source atracdenc encoder (--atracdenc, or found
             on PATH / ~/src/atracdenc/build/src/atracdenc).
CMake packs whichever files exist (re-run the PSP configure after adding one).
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image

TITLE_TRACK = "audio/music/bp_MUS_TitleScreen.ogg"
# The XMB loads SND0 into a small buffer: keep the clip under ~500 KB. ATRAC3 LP2 is
# 132 kbit/s = 16.5 KB/s, so ~28 s.
MUSIC_SECONDS = 28.0
FADE_SECONDS = 3.0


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


def find_atracdenc(given: str | None) -> str:
    for c in (given, shutil.which("atracdenc"), os.path.expanduser("~/src/atracdenc/build/src/atracdenc")):
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return c
    raise SystemExit("atracdenc not found (build https://github.com/dcherednik/atracdenc, or pass --atracdenc)")


def make_snd0(src_path: str, out_path: str, encoder: str, start: float, seconds: float) -> None:
    """Any audio -> 44.1 kHz stereo WAV clip with a fade-out -> ATRAC3 (LP2) in a RIFF container."""
    if not shutil.which("ffmpeg"):
        raise SystemExit("ffmpeg not found")
    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, "clip.wav")
        fade_at = max(0.0, seconds - FADE_SECONDS)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", f"{start}", "-t", f"{seconds}", "-i", src_path,
                        "-af", f"afade=t=in:d=0.3,afade=t=out:st={fade_at}:d={FADE_SECONDS}",
                        "-ar", "44100", "-ac", "2", "-c:a", "pcm_s16le", wav], check=True)
        subprocess.run([encoder, "-e", "atrac3", "--container", "riff", "-i", wav, "-o", out_path], check=True,
                       stdout=subprocess.DEVNULL)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--icon", help="logo image -> ICON0.PNG (144x80)")
    ap.add_argument("--icon-anchor", type=float, default=1.0,
                    help="horizontal crop anchor for a wide logo, 0 = keep left, 1 = keep right (default 1)")
    ap.add_argument("--background", help="background image -> PIC1.PNG (480x272)")
    ap.add_argument("--music", help="audio file -> SND0.AT3")
    ap.add_argument("--ftl-dat", help="take the title music from this ftl.dat -> SND0.AT3")
    ap.add_argument("--music-start", type=float, default=0.0, help="clip start in seconds (default 0)")
    ap.add_argument("--music-seconds", type=float, default=MUSIC_SECONDS)
    ap.add_argument("--atracdenc", help="path to the atracdenc encoder")
    ap.add_argument("--out", default="local")
    a = ap.parse_args(argv)
    if not (a.icon or a.background or a.music or a.ftl_dat):
        ap.error("nothing to do: give --icon, --background, --music or --ftl-dat")
    os.makedirs(a.out, exist_ok=True)
    if a.icon:
        fit(Image.open(a.icon), 144, 80, a.icon_anchor).save(os.path.join(a.out, "ICON0.PNG"))
        print("wrote", os.path.join(a.out, "ICON0.PNG"))
    if a.background:
        fit(Image.open(a.background), 480, 272).save(os.path.join(a.out, "PIC1.PNG"))
        print("wrote", os.path.join(a.out, "PIC1.PNG"))
    if a.music or a.ftl_dat:
        enc = find_atracdenc(a.atracdenc)
        out = os.path.join(a.out, "SND0.AT3")
        if a.music:
            make_snd0(a.music, out, enc, a.music_start, a.music_seconds)
        else:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            from ftldat import FtlDat
            with tempfile.TemporaryDirectory() as tmp:
                src = os.path.join(tmp, "title.ogg")
                with open(src, "wb") as f:
                    f.write(FtlDat(a.ftl_dat).read(TITLE_TRACK))
                make_snd0(src, out, enc, a.music_start, a.music_seconds)
        size = os.path.getsize(out)
        print(f"wrote {out} ({size // 1024} KB)")
        if size > 500 * 1024:
            print("warning: over 500 KB, the XMB may not play it; use a shorter --music-seconds")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
