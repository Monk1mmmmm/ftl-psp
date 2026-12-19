"""Slipstream mod support (tools/mods.py) on synthetic files: the advanced XML tags, raw appends,
file replacement, load order, Hyperspace / Lua refusal, and a converter run with --mod (the mod's
XML and image end up in the PAK, and --jobs 1 gives the same bytes as the process pool).

Run: ./bin/python -I tests/test_mods.py
"""
import os
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "tools")
sys.path.insert(0, TOOLS)
sys.path.insert(0, HERE)
import mods  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


def patched(base, app):
    return mods.apply_append(base, app, "test")


def norm(s):
    return "".join(s.split())


BASE = """<?xml version="1.0" encoding="UTF-8"?>
<FTL>
<weaponBlueprint name="LASER_A"><damage>1</damage><cost>30</cost></weaponBlueprint>
<weaponBlueprint name="LASER_B" rarity="2"><damage>2</damage><title>Burst &amp; Co</title></weaponBlueprint>
<!-- a comment -->
<event name="E1"><text>Hello</text><choice><text>Ok</text></choice></event>
<event name="E1"><text>Second E1</text></event>
</FTL>
"""

# Plain append: new tags go at the end, inside <FTL>.
out = patched(BASE, '<FTL><event name="NEW"><text>Hi</text></event></FTL>')
check(out.rstrip().endswith('<event name="NEW"><text>Hi</text></event>\n</FTL>'), f"plain append:\n{out}")
check("<!-- a comment -->" in out and "Burst &amp; Co" in out, "untouched content kept verbatim")

# findName: last match by default (reverse=true, limit=1).
out = patched(BASE, '<mod:findName type="event" name="E1"><mod:setValue>x</mod:setValue></mod:findName>')
check('<event name="E1"><text>Hello</text>' in out and '<event name="E1">x</event>' in out, f"findName last:\n{out}")
out = patched(BASE, '<mod:findName name="E1" reverse="false" limit="-1"><mod:setAttributes unique="true"/></mod:findName>')
check(out.count('unique="true"') == 2, "findName all")

# Nested find + setValue / overwrite / append / prepend / removeTag / attributes.
out = patched(BASE, """
<mod:findName type="weaponBlueprint" name="LASER_A">
  <mod:findLike type="damage"><mod:setValue>5</mod:setValue></mod:findLike>
  <mod-overwrite:cost>99</mod-overwrite:cost>
  <mod-append:rarity>4</mod-append:rarity>
  <mod-prepend:title>Pre</mod-prepend:title>
  <mod:setAttributes name="LASER_A" extra="1"/>
</mod:findName>
<mod:findName name="LASER_B"><mod:removeAttributes rarity=""/><mod:findLike type="title"><mod:removeTag/></mod:findLike></mod:findName>
""")
check('<weaponBlueprint name="LASER_A" extra="1"><title>Pre</title><damage>5</damage><cost>99</cost><rarity>4</rarity>'
      '</weaponBlueprint>' in out, f"nested commands:\n{out}")
check('<weaponBlueprint name="LASER_B"><damage>2</damage></weaponBlueprint>' in out, f"remove tag / attribute:\n{out}")

# findLike with selector (attribute + value), findWithChildLike, regex.
out = patched(BASE, '<mod:findLike type="weaponBlueprint"><mod:selector rarity="2"/><mod:setAttributes hit="1"/></mod:findLike>')
check('name="LASER_B" rarity="2" hit="1"' in out, "findLike attribute selector")
out = patched(BASE, '<mod:findWithChildLike type="event" child-type="text"><mod:selector>Hello</mod:selector>'
              '<mod:setAttributes hit="1"/></mod:findWithChildLike>')
check(out.count('hit="1"') == 1 and '<event name="E1" hit="1"><text>Hello' in out, "findWithChildLike")
out = patched(BASE, '<mod:findName type="weaponBlueprint" name="LASER_.*" regex="true" limit="-1">'
              '<mod:setAttributes hit="1"/></mod:findName>')
check(out.count('hit="1"') == 2, "regex")

# findComposite AND / NAND.
comp = ('<mod:findComposite><mod:par op="{op}"><mod:findLike type="weaponBlueprint"/>'
        '<mod:findWithChildLike child-type="damage"><mod:selector>2</mod:selector></mod:findWithChildLike>'
        '</mod:par><mod:setAttributes hit="1"/></mod:findComposite>')
out = patched(BASE, comp.format(op="AND"))
check(out.count('hit="1"') == 1 and 'name="LASER_B" rarity="2" hit="1"' in out, "composite AND")
out = patched(BASE, comp.format(op="NAND"))
check(out.count('hit="1"') == 3, "composite NAND (everything but LASER_B)")

# insertByFind: before the first match, after the last.
out = patched(BASE, '<mod:insertByFind><mod:findName name="E1" reverse="false" limit="-1"/>'
              '<mod-before:event name="B"/><mod-after:event name="A"/></mod:insertByFind>')
i_b, i_e1, i_a = out.find('name="B"'), out.find('name="E1"'), out.find('name="A"')
check(0 < i_b < i_e1 < out.rfind('name="E1"') < i_a, f"insertByFind order:\n{out}")
out = patched(BASE, '<mod:insertByFind addAnyway="false"><mod:findName name="NOPE"/><mod-after:event name="A"/>'
              '</mod:insertByFind>')
check('name="A"' not in out, "insertByFind addAnyway=false")

# panic, unknown tags.
for bad, why in (('<mod:findName name="NOPE" panic="true"><mod:removeTag/></mod:findName>', "panic"),
                 ('<mod:findName name="E1"><mod:frobnicate/></mod:findName>', "unknown tag"),
                 ('<mod:setValue>x</mod:setValue>', "command at top level")):
    try:
        patched(BASE, bad)
        check(False, f"{why}: no error")
    except mods.ModError:
        pass

# File without <FTL> root; mod with its own <?xml?> and <FTL>; tolerant input (unquoted attribute, stray end tag).
out = patched('<text name="a">A</text>\n', '<?xml version="1.0"?><FTL><text name=b>B</text></stray></FTL>')
check(norm(out) == norm('<text name="a">A</text><text name="b">B</text>'), f"no root:\n{out}")

# rawappend
out = mods.raw_append(BASE, '<FTL><whatever  odd = "1">\n</FTL>')
check(out.rstrip().endswith('<whatever  odd = "1">\n</FTL>') and out.count("<FTL>") == 1, f"rawappend:\n{out}")

# Text decoding.
check(mods.decode_text("é".encode("cp1252")) == "é", "cp1252")
check(mods.decode_text(b"\xef\xbb\xbfx") == "x", "utf-8 BOM")
check(mods.decode_text("ü".encode("utf-16")) == "ü", "utf-16")


def make_zip(path, files):
    with zipfile.ZipFile(path, "w") as z:
        for k, v in files.items():
            z.writestr(k, v)
    return path


with tempfile.TemporaryDirectory() as d:
    # Refusals.
    hs = mods.load_mod(make_zip(os.path.join(d, "hs.ftl"), {"data/hyperspace.xml.append": "<x/>",
                                                             "data/events.xml.append": "<x/>"}))
    check(not hs.supported and "Hyperspace" in hs.problems[0], f"hyperspace: {hs.problems}")
    lua = mods.load_mod(make_zip(os.path.join(d, "lua.ftl"), {"data/scripts/a.lua": "x", "img/a.png": b""}))
    check(not lua.supported and "Hyperspace" in lua.problems[0], f"lua: {lua.problems}")
    fl = mods.load_mod(make_zip(os.path.join(d, "fl.ftl"), {"data/events.append.lua": "x"}))
    check(not fl.supported and "ftlman" in fl.problems[0], f"ftlman lua: {fl.problems}")
    nz = os.path.join(d, "notzip.ftl")
    with open(nz, "wb") as f:
        f.write(b"nope")
    check(not mods.load_mod(nz).supported, "not a zip")
    empty = mods.load_mod(make_zip(os.path.join(d, "empty.ftl"), {"readme.txt": "hi"}))
    check(not empty.supported, "no game folders")
    # Wrapped in a folder, metadata, junk.
    wr = mods.load_mod(make_zip(os.path.join(d, "wrapped.zip"), {
        "My Mod/data/blueprints.xml.append": "<x/>", "My Mod/mod-appendix/metadata.xml":
        "<metadata><title>My Mod</title><version>1.2</version></metadata>", "__MACOSX/My Mod/._x": "j"}))
    check(wr.supported and wr.title == "My Mod" and wr.version == "1.2" and "data/blueprints.xml.append" in wr.files,
          f"wrapped: {wr}")

    # --mods-dir order: file name order, mods only.
    md = os.path.join(d, "modsdir")
    os.makedirs(os.path.join(md, "c_folder"))
    for n in ("b.ftl", "A.zip", "readme.txt", ".hidden.ftl"):
        open(os.path.join(md, n), "w").close()
    check([os.path.basename(p) for p in mods.find_mods(md)] == ["A.zip", "b.ftl", "c_folder"], "find_mods order")

    # Converter run with two mods in order, on the synthetic ftl.dat.
    import make_fake_dat
    import pak
    make_fake_dat.main([d])
    dat, exe = os.path.join(d, "ftl.dat"), os.path.join(d, "FTLGame.exe")
    from PIL import Image
    import io
    png = io.BytesIO()
    Image.new("RGBA", (40, 20), (255, 0, 0, 255)).save(png, "PNG")
    m1 = make_zip(os.path.join(d, "one.ftl"), {
        "data/blueprints.xml.append": '<mod:findName type="shipBlueprint" name="TEST"><mod-append:mod1/>'
                                      '</mod:findName><shipBlueprint name="MOD_SHIP"/>',
        "data/text_misc.xml.rawappend": '<text name="y">raw</text>',
        "img/ship/mod_base.png": png.getvalue(),
        "readme.txt": "ignored",
    })
    m2 = os.path.join(d, "two")  # unpacked folder
    os.makedirs(os.path.join(m2, "data"))
    with open(os.path.join(m2, "data", "blueprints.xml.append"), "w") as f:
        f.write('<mod:findName name="MOD_SHIP" panic="true"><mod:setAttributes by="two"/></mod:findName>')
    paks = {}
    for jobs in (1, 2):
        out = os.path.join(d, f"j{jobs}", "FTLPSP.PAK")
        r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                            "--out", out, "--jobs", str(jobs), "--mod", m1, "--mod", m2], capture_output=True, text=True)
        check(r.returncode == 0, f"--jobs {jobs} with mods: rc {r.returncode}\n{r.stdout}{r.stderr}")
        with open(out, "rb") as f:
            paks[jobs] = f.read()
    check(paks[1] == paks[2], "--jobs 1 and --jobs 2 give different PAKs with mods")
    rd = pak.PakReader(os.path.join(d, "j1", "FTLPSP.PAK"))
    bp = rd.read("data/blueprints.xml").decode()
    check(bp.count("<mod1/>") == 1 and '<shipBlueprint name="MOD_SHIP" by="two"/>' in bp, f"blueprints:\n{bp[-300:]}")
    check(rd.read("data/text_misc.xml").decode().rstrip().endswith('<text name="y">raw</text>'), "rawappend in PAK")
    check("img/ship/mod_base.png" in rd.entries, "mod image converted")
    meta = rd.read("meta/mods.txt").decode()
    check(meta.startswith("ftlpsp-mods 1\nmod=one.ftl\tsha256=") and "mod=two\t" in meta, f"meta/mods.txt: {meta}")
    rd.f.close()

    # Load order matters: two before one finds no MOD_SHIP and panics -> clear error, no PAK.
    out = os.path.join(d, "bad", "FTLPSP.PAK")
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                        "--out", out, "--jobs", "1", "--mod", m2, "--mod", m1], capture_output=True, text=True)
    check(r.returncode == 2 and "could not be applied" in r.stderr and not os.path.exists(out),
          f"panic in wrong order: rc {r.returncode}\n{r.stderr}")
    # An unsupported mod stops the conversion before any work, naming the mod.
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "convert.py"), "--ftl-dat", dat, "--game-exe", exe,
                        "--out", out, "--jobs", "1", "--mod", os.path.join(d, "hs.ftl")], capture_output=True, text=True)
    check(r.returncode == 2 and "NOT SUPPORTED" in r.stdout and "hs.ftl" in r.stderr, f"hyperspace refused:\n{r.stdout}{r.stderr}")
    # mods.py check
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "mods.py"), "check", m1, os.path.join(d, "hs.ftl")],
                       capture_output=True, text=True)
    check(r.returncode == 1 and "OK       one.ftl" in r.stdout and "NOT SUPPORTED  hs.ftl" in r.stdout, r.stdout)

print("mods tests:", "FAIL" if fails else "OK")
sys.exit(1 if fails else 0)
