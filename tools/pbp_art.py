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
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image

TITLE_TRACK = "audio/music/bp_MUS_TitleScreen.ogg"
# The title screen art (1280x720: planet, ships, "FTL" logo top right), source of the converter's XMB art.
TITLE_ART = "img/main_menus/main_base2.png"
# ICON0 crop of it in 1280x720 coordinates: the white logo on the starfield (~144:80).
ICON_BOX = (760, 0, 1280, 289)
# The XMB loads SND0 into a small buffer. Reported limits (psp-game-preview-crop, MIT): a 25 s /
# ~414 KB clip did not play, 16 s / ~265 KB did; keep it under ~400 KB. ATRAC3 LP2 is
# 132 kbit/s = 16.5 KB/s, so 20 s ~ 330 KB.
MUSIC_SECONDS = 20.0
MAX_KB = 400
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


def png_bytes(im: Image.Image) -> bytes:
    """8-bit RGB, non-interlaced PNG: the form the XMB (PSP and Adrenaline) shows."""
    b = io.BytesIO()
    im.convert("RGB").save(b, "PNG", optimize=True)
    return b.getvalue()


def art_from_dat(dat) -> dict[str, bytes]:
    """XMB icon (the logo) + background (the whole screen) made from the title screen art of the user's ftl.dat (no subprocesses,
    Pyodide-safe). Keys as tools/pbp.py replace() takes them; empty if the art is missing."""
    try:
        im = Image.open(io.BytesIO(dat.read(TITLE_ART)))
        im.load()
    except Exception:  # noqa: BLE001 - not in this ftl.dat / unreadable: no art
        return {}
    if im.mode in ("RGBA", "LA", "P"):
        bg = Image.new("RGBA", im.size, (0, 0, 0, 255))
        im = Image.alpha_composite(bg, im.convert("RGBA"))
    sx, sy = im.width / 1280, im.height / 720
    box = (round(ICON_BOX[0] * sx), round(ICON_BOX[1] * sy), round(ICON_BOX[2] * sx), round(ICON_BOX[3] * sy))
    return {"ICON0": png_bytes(fit(im.crop(box), 144, 80)), "PIC1": png_bytes(fit(im, 480, 272))}


def find_atracdenc(given: str | None) -> str:
    for c in (given, shutil.which("atracdenc"), os.path.expanduser("~/src/atracdenc/build/src/atracdenc")):
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return c
    raise SystemExit("atracdenc not found (build https://github.com/dcherednik/atracdenc, or pass --atracdenc)")


def _riff_chunks(b: bytes) -> dict[bytes, tuple[int, int]]:
    """RIFF/WAVE chunk id -> (payload offset, size)."""
    if len(b) < 12 or b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        raise SystemExit("encoder output is not RIFF/WAVE")
    out, o = {}, 12
    while o + 8 <= len(b):
        key, n = bytes(b[o:o + 4]), struct.unpack_from("<I", b, o + 4)[0]
        out[key] = (o + 8, n)
        o += 8 + n + (n & 1)
    return out


def finish_snd0(data: bytes) -> bytes:
    """Make atracdenc's RIFF look like what the XMB plays: fact = (samples, encoder delay >= 2048)
    and a standard WAV 'smpl' chunk with one loop over the whole clip (the XMB stays silent
    without it). Layout per the psp-game-preview-crop notes (MIT), smpl fields per the WAV spec."""
    b = bytearray(data)
    c = _riff_chunks(b)
    if not {b"fmt ", b"fact", b"data"} <= c.keys():
        raise SystemExit("ATRAC3 RIFF lacks fmt/fact/data")
    fo, fl = c[b"fact"]
    fmt = c[b"fmt "][0]
    tag, ch, rate = struct.unpack_from("<HHI", b, fmt)
    align = struct.unpack_from("<H", b, fmt + 12)[0]
    if (tag, ch, rate, align) != (0x270, 2, 44100, 384) or fl < 8:
        raise SystemExit(f"expected ATRAC3 LP2 stereo 44.1 kHz, got tag {tag:#x} ch {ch} {rate} Hz align {align}")
    if b"smpl" in c:
        return bytes(b)
    delay = max(2048, struct.unpack_from("<I", b, fo + 4)[0])
    total = c[b"data"][1] // align * 1024 - delay - 69  # 1024 samples per LP2 frame
    struct.pack_into("<II", b, fo, total, delay)
    # smpl: manufacturer, product, sample period (ns), MIDI note, pitch fraction, SMPTE format,
    # SMPTE offset, loop count, sampler data; loop: id, type (forward), start, end, fraction, play count (inf)
    body = struct.pack("<15I", 0, 0, 22676, 60, 0, 0, 0, 1, 24, 0, 0, delay, total + delay - 1, 0, 0)
    at = fo + fl + (fl & 1)
    b[at:at] = b"smpl" + struct.pack("<I", len(body)) + body
    struct.pack_into("<I", b, 4, len(b) - 8)
    return bytes(b)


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
    with open(out_path, "rb") as f:
        data = finish_snd0(f.read())
    with open(out_path, "wb") as f:
        f.write(data)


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
        if size > MAX_KB * 1024:
            print(f"warning: over {MAX_KB} KB, the XMB may not play it; use a shorter --music-seconds")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
