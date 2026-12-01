"""Owner-check metadata (tools/owner.py, convert.py --game-exe) with a synthetic fake exe.

Run: ./bin/python -I tests/test_owner.py
"""
import hashlib
import io
import os
import sys
import tempfile
from contextlib import redirect_stderr

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import convert  # noqa: E402
import owner  # noqa: E402
import pak  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


with tempfile.TemporaryDirectory() as d:
    blob = bytes(range(256)) * 1000 + b"tail"
    exe = os.path.join(d, "FTLGame.exe")
    with open(exe, "wb") as f:
        f.write(blob)
    dat = os.path.join(d, "ftl.dat")
    open(dat, "wb").close()

    check(owner.find_game_exe(dat) == exe, "auto-detect exe next to ftl.dat")
    os.rename(exe, os.path.join(d, "FTL"))
    check(owner.find_game_exe(dat) == os.path.join(d, "FTL"), "auto-detect Linux/Mac name")
    os.remove(os.path.join(d, "FTL"))
    check(owner.find_game_exe(dat) is None, "no exe -> None")
    with open(exe, "wb") as f:
        f.write(blob)

    m = owner.owner_meta(exe)
    want = hashlib.sha256(blob).hexdigest()
    check(m == f"ftlpsp-owner 1\nname=FTLGame.exe\nsha256={want}\n".encode(), "meta text")
    check(owner.owner_meta(exe) == m, "meta deterministic")

    # PAK round trip of the metadata entry.
    w = pak.PakWriter()
    w.add(owner.META_NAME, pak.TYPE_DATA, m)
    p = os.path.join(d, "t.pak")
    w.write(p)
    check(pak.PakReader(p).read(owner.META_NAME) == m, "meta in pak")

    # convert.py without an exe: clear error, exit code 2, nothing written.
    out = os.path.join(d, "out", "x.pak")
    os.remove(exe)
    err = io.StringIO()
    with redirect_stderr(err):
        rc = convert.main(["--ftl-dat", dat, "--out", out])
    check(rc == 2 and "--game-exe" in err.getvalue() and not os.path.exists(out), "convert errors without exe")
    err = io.StringIO()
    with redirect_stderr(err):
        rc = convert.main(["--ftl-dat", dat, "--out", out, "--game-exe", os.path.join(d, "nope.exe")])
    check(rc == 2, "convert errors with missing --game-exe")

print("owner tests:", "FAIL" if fails else "ok")
sys.exit(1 if fails else 0)
