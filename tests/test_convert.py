"""End-to-end converter test on a synthetic ftl.dat (tests/make_fake_dat.py, no game data):
no errors, expected entries, owner metadata, and the in-process path (--jobs 1, what the browser
converter runs) gives the same bytes as the process pool.

Run: ./bin/python -I tests/test_convert.py
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "tools")
sys.path.insert(0, TOOLS)
sys.path.insert(0, HERE)
import make_fake_dat  # noqa: E402
import pak  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


with tempfile.TemporaryDirectory() as d:
    make_fake_dat.main([d])
    dat, exe = os.path.join(d, "ftl.dat"), os.path.join(d, "FTLGame.exe")
    paks = {}
    for jobs in (1, 2):
        out = os.path.join(d, f"j{jobs}", "FTLPSP.PAK")
        r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat,
                            "--game-exe", exe, "--out", out, "--jobs", str(jobs)], capture_output=True, text=True)
        check(r.returncode == 0, f"--jobs {jobs}: rc {r.returncode}\n{r.stdout}{r.stderr}")
        with open(out, "rb") as f:
            paks[jobs] = f.read()
    check(paks[1] == paks[2], "--jobs 1 and --jobs 2 give different PAKs")

    rd = pak.PakReader(os.path.join(d, "j1", "FTLPSP.PAK"))
    names = set(rd.entries)
    for n in ("meta/owner.txt", "data/blueprints.xml", "img/ship/test_base.png", "img/people_ui/human_base.png",
              "img/main_menus/load_on.png", "fonts/test.font", "fonts/test.font#0", "audio/waves/ui/click.wav"):
        check(n in names, f"missing entry {n}")
    for n in ("data/text-de.xml", "img/loc-de/x.png", "readme.txt"):
        check(n not in names, f"excluded entry {n} present")
    check(rd.read("data/text_misc.xml") == "<text name=\"x\">café</text>\n".encode(), "data XML not verbatim")
    check(b"name=FTLGame.exe\n" in rd.read("meta/owner.txt"), "owner metadata")
    rd.f.close()

    # --eboot: a copy next to the PAK with ICON0 / PIC1 from the title art, other sections untouched.
    import io
    import pbp
    from PIL import Image
    sfo, prx = b"\0PSF" + bytes(36), bytes(range(256)) * 40
    src = os.path.join(d, "in", "EBOOT.PBP")
    os.makedirs(os.path.dirname(src))
    with open(src, "wb") as f:
        f.write(pbp.write({"PARAM.SFO": sfo, "DATA.PSP": prx}))
    out = os.path.join(d, "eb", "FTLPSP.PAK")
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                        "--out", out, "--jobs", "1", "--only", "data/*", "--eboot", src],
                       capture_output=True, text=True)
    check(r.returncode == 0, f"--eboot: rc {r.returncode}\n{r.stdout}{r.stderr}")
    with open(os.path.join(d, "eb", "EBOOT.PBP"), "rb") as f:
        sec = pbp.read(f.read())
    check(sec["PARAM.SFO"] == sfo and sec["DATA.PSP"] == prx, "--eboot changed SFO / PRX")
    for n, size in (("ICON0.PNG", (144, 80)), ("PIC1.PNG", (480, 272))):
        im = Image.open(io.BytesIO(sec[n])) if sec[n] else None
        check(im is not None and im.size == size and im.mode == "RGB" and not im.info.get("interlace"),
              f"--eboot {n}: {im and (im.size, im.mode)}")
    check(not sec["SND0.AT3"], "--eboot added SND0 without --xmb-music")
    # Art already in the EBOOT is kept.
    with open(src, "wb") as f:
        f.write(pbp.write({"PARAM.SFO": sfo, "ICON0.PNG": b"mine", "DATA.PSP": prx}))
    subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                    "--out", out, "--jobs", "1", "--only", "data/*", "--eboot", src], capture_output=True)
    with open(os.path.join(d, "eb", "EBOOT.PBP"), "rb") as f:
        sec = pbp.read(f.read())
    check(sec["ICON0.PNG"] == b"mine" and sec["PIC1.PNG"], "--eboot replaced existing ICON0")

print("convert tests:", "OK" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
