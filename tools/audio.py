"""Audio conversion for the PAK (docs/formats/pak.md "Sound / music payload").

The decoding / resampling / ADPCM encoding is done by a small C helper (tools/native/ftlaudio.c,
built from the stb_vorbis decoder in src/third_party). Python has no Vorbis decoder in its
standard library, and a pure-Python one would take hours for the ~2 h of music.

The helper is compiled on first use with the system C compiler (cc / gcc / clang) into
tools/native/build/; a packaged converter ships it prebuilt next to this file.
"""
from __future__ import annotations

import ctypes
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "native", "ftlaudio.c")
DEPS = [SRC, os.path.join(HERE, "..", "src", "third_party", "stb_vorbis.c"),
        os.path.join(HERE, "..", "src", "audio", "ima_adpcm.h")]
LIBNAME = "ftlaudio.dll" if sys.platform == "win32" else "libftlaudio.so"

SOUND, MUSIC = 0, 1
BLOCK_FRAMES = 2049

_lib = None


def _lib_path() -> str:
    pre = os.path.join(HERE, LIBNAME)  # prebuilt (packaged converter)
    if os.path.exists(pre):
        return pre
    out = os.path.join(HERE, "native", "build", LIBNAME)
    newest = max(os.path.getmtime(p) for p in DEPS if os.path.exists(p))
    if os.path.exists(out) and os.path.getmtime(out) >= newest:
        return out
    cc = os.environ.get("CC") or next((c for c in ("cc", "gcc", "clang") if shutil.which(c)), None)
    if not cc:
        raise RuntimeError("audio: no C compiler found to build the audio helper (set CC)")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    cmd = [cc, "-O2", "-shared", "-o", out, SRC, "-lm"]
    if sys.platform != "win32":
        cmd[3:3] = ["-fPIC", "-fvisibility=hidden"]
    subprocess.run(cmd, check=True, stderr=subprocess.PIPE)
    return out


def lib():
    global _lib
    if _lib is None:
        _lib = ctypes.CDLL(_lib_path())
        _lib.fa_convert.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                    ctypes.POINTER(ctypes.POINTER(ctypes.c_uint8))]
        _lib.fa_convert.restype = ctypes.c_int
        _lib.fa_free.argtypes = [ctypes.c_void_p]
        _lib.fa_decode_block.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_int16)]
    return _lib


def convert(data: bytes, is_wav: bool, rate: int, mode: int) -> bytes:
    """Ogg / WAV bytes -> payload. mode SOUND: mono PCM16; MUSIC: stereo IMA ADPCM."""
    out = ctypes.POINTER(ctypes.c_uint8)()
    n = lib().fa_convert(data, len(data), 1 if is_wav else 0, rate, mode, ctypes.byref(out))
    if n <= 0:
        raise ValueError(f"audio: decode failed ({n})")
    try:
        return ctypes.string_at(out, n)
    finally:
        lib().fa_free(out)


def decode_block(block: bytes, channels: int, frames: int = BLOCK_FRAMES) -> list[int]:
    """Engine-side ADPCM block decoder (tests)."""
    buf = (ctypes.c_int16 * (frames * channels))()
    lib().fa_decode_block(block, channels, frames, buf)
    return list(buf)
