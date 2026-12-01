"""Owner check metadata: ties a converted PAK to the user's own game executable.

The PAK stores `meta/owner.txt` (docs/formats/pak.md). The EBOOT refuses to start unless an
executable with that name and SHA-256 sits next to the PAK.
"""
from __future__ import annotations

import hashlib
import os

META_NAME = "meta/owner.txt"
# Looked for next to ftl.dat when --game-exe is not given (Windows, Linux, macOS installs).
CANDIDATES = ("FTLGame.exe", "FTL", "FTL.exe")


def find_game_exe(ftl_dat: str) -> str | None:
    d = os.path.dirname(os.path.abspath(ftl_dat))
    for n in CANDIDATES:
        p = os.path.join(d, n)
        if os.path.isfile(p):
            return p
    return None


def file_sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def owner_meta(exe_path: str) -> bytes:
    """Deterministic metadata text for the PAK: format version, basename, full SHA-256."""
    name = os.path.basename(exe_path)
    if not name or any(c in name for c in "\r\n/\\") or len(name) > 63:
        raise ValueError(f"unusable game exe file name: {name!r}")
    return f"ftlpsp-owner 1\nname={name}\nsha256={file_sha256(exe_path)}\n".encode("utf-8")
