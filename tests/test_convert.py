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
    for n in ("data/text-de.xml", "img/loc-de/x.png"):  # translations (language switching)
        check(n in names, f"translation entry {n} missing")
    for n in ("readme.txt",):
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
    # XMB music (title theme) when the atracdenc encoder is there (converter zip, web page, or on PATH).
    import pbp_art
    with open(dat, "rb") as f:
        has_title = b"bp_MUS_TitleScreen.ogg" in f.read()
    if pbp_art.have_encoder() and has_title:
        snd = sec["SND0.AT3"]
        check(snd[:4] == b"RIFF" and b"smpl" in snd and b"fact" in snd and len(snd) < 400_000,
              f"--eboot SND0: {len(snd)} B {snd[:4]!r}")
        r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat,
                            "--game-exe", exe, "--out", out, "--jobs", "1", "--only", "data/*", "--eboot", src,
                            "--no-xmb-music"], capture_output=True, text=True)
        with open(os.path.join(d, "eb", "EBOOT.PBP"), "rb") as f:
            check(not pbp.read(f.read())["SND0.AT3"], "--no-xmb-music added SND0")
    else:
        check(not sec["SND0.AT3"], "SND0 without an encoder / title track")
    # Art already in the EBOOT is kept.
    with open(src, "wb") as f:
        f.write(pbp.write({"PARAM.SFO": sfo, "ICON0.PNG": b"mine", "DATA.PSP": prx}))
    subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                    "--out", out, "--jobs", "1", "--only", "data/*", "--eboot", src], capture_output=True)
    with open(os.path.join(d, "eb", "EBOOT.PBP"), "rb") as f:
        sec = pbp.read(f.read())
    check(sec["ICON0.PNG"] == b"mine" and sec["PIC1.PNG"], "--eboot replaced existing ICON0")
    # --xmb-icon / --xmb-background (what the web converter passes when it can fetch the art); a file that
    # isn't an image falls back to the title screen.
    with open(src, "wb") as f:
        f.write(pbp.write({"PARAM.SFO": sfo, "DATA.PSP": prx}))
    icon, bad = os.path.join(d, "icon.jpg"), os.path.join(d, "bad.png")
    Image.new("RGB", (460, 215), (200, 10, 10)).save(icon)
    with open(bad, "wb") as f:
        f.write(b"not an image")
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                        "--out", out, "--jobs", "1", "--only", "data/*", "--eboot", src,
                        "--xmb-icon", icon, "--xmb-background", bad], capture_output=True, text=True)
    check(r.returncode == 0, f"--xmb-icon: rc {r.returncode}\n{r.stdout}{r.stderr}")
    with open(os.path.join(d, "eb", "EBOOT.PBP"), "rb") as f:
        sec = pbp.read(f.read())
    im = Image.open(io.BytesIO(sec["ICON0.PNG"]))
    check(im.size == (144, 80) and abs(im.getpixel((70, 40))[0] - 200) < 8 and im.getpixel((70, 40))[1] < 20, "--xmb-icon not used")
    check(Image.open(io.BytesIO(sec["PIC1.PNG"])).size == (480, 272), "--xmb-background fallback")

# CJK fallback fonts (language switching): a .font cut down to the kept codepoints, repacked.
import struct  # noqa: E402

import font  # noqa: E402

fnt, pages = font.subset_font(make_fake_dat._font(), {66, 0x65E5})
cnt, npages = struct.unpack_from("<HH", fnt, 4)
cp, gx, gy, gw, gh = struct.unpack_from("<IHHBB", fnt, font.FNT_HDR_SIZE)
check(fnt[:2] == b"FN" and cnt == 1 and npages == 1 and len(pages) == 1, "subset_font: one glyph, one page")
check((cp, gx, gy, gw, gh) == (66, 0, 0, 7, 10), f"subset_font: glyph record {(cp, gx, gy, gw, gh)}")

print("convert tests:", "OK" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
