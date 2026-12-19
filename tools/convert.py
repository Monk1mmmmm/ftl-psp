#!/usr/bin/env python3
"""Convert the user's own FTL `ftl.dat` into FTLPSP.PAK for the PSP build.

Usage:
  convert.py --ftl-dat <path/to/ftl.dat> --out out/FTLPSP.PAK [--jobs N] [--preview DIR] [--only GLOB]
             [--eboot EBOOT.PBP [--no-xmb-music]] [--mod MOD.ftl ...]

--mod applies Slipstream-style mods (.ftl / .zip, or an unpacked folder) in the order given, as the
Slipstream mod manager would (tools/mods.py, docs/formats/mods.md). Hyperspace mods (Multiverse and
others) are refused with the reason.

With an EBOOT.PBP (--eboot, or EBOOT.PBP next to the tools/ folder as in the converter zip), also writes
EBOOT.PBP next to the PAK with the XMB icon and background (ICON0 / PIC1) made from the title screen art,
and the XMB hover music (SND0, 20 s of the title theme; needs the atracdenc encoder: prebuilt in the
converter zip, in the browser the page's; --no-xmb-music leaves it out).
Sections the EBOOT already has are kept.

Nothing from the game is bundled with this tool; everything comes from the
user's installed copy at conversion time.
"""
from __future__ import annotations

import argparse
import fnmatch
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import font  # noqa: E402
import img  # noqa: E402
import menu_art  # noqa: E402
import mods  # noqa: E402
import owner  # noqa: E402
import pak  # noqa: E402
import pbp  # noqa: E402
import pbp_art  # noqa: E402
import ui_text  # noqa: E402
from ftldat import FtlDat  # noqa: E402

BASE_SCALE = 0.375  # 1280x720 -> 480x270

# Paths excluded from the pack (no touch UI). The CJK fonts are handled by _cjk_fonts.
EXCLUDE = [
    "img/ipad/*",
    "img/loc-*/ipad/*",
    "fonts/ja/*",
    "fonts/zh-Hans/*",
]
# Languages of the game's translations (data/text-<lang>.xml, img/loc-<lang>/). English is the base.
# Japanese and Chinese need glyphs the game's pixel fonts lack: fallback fonts made from the game's
# own CJK fonts, cut down to the characters the translation uses (docs/formats/font.md).
# (out name, source, TTF pixel size or 0 for a .font)
CJK_FONTS = {
    "ja": [("fonts/ja/misaki_gothic.font", "fonts/ja/misaki_gothic.font", 0),
           ("fonts/ja/mplus10.font", "fonts/ja/mplus10.font", 0),
           ("fonts/ja/mplus12.font", "fonts/ja/mplus12.font", 0)],
    "zh-Hans": [("fonts/zh-Hans/black10.font", "fonts/zh-Hans/black.ttf", 10),
                ("fonts/zh-Hans/black11.font", "fonts/zh-Hans/black.ttf", 11),
                ("fonts/zh-Hans/black12.font", "fonts/zh-Hans/black.ttf", 12)],
}
# Sprite sheets not declared via animSheet but drawn frame-by-frame by the engine.
EXTRA_GRIDS = {
    "img/effects/door_sheet.png": (35, 35),
}
# Per-path scale overrides, first match wins. (Filled as UI work decides.)
# UI art is pixel art and unreadable at 0.375. It is drawn by the PSP-native UI
# (not in world space), so convert it at 0.5: exact 2:1 box reduction keeps it crisp.
# See docs/PROJECT_OUTLINE.md section 5.1.
UI_SCALE = 0.5
UI_DIRS = [
    "img/icons/*", "img/buttons/*", "img/systemUI/*", "img/statusUI/*", "img/combatUI/*",
    "img/upgradeUI/*", "img/customizeUI/*", "img/storeUI/*", "img/optionsUI/*", "img/scoreUI/*",
    "img/achievements/*", "img/warnings/*", "img/numbers/*", "img/mouse/*", "img/ui_icons/*",
    "img/wireUI/*", "img/tutorial/*", "img/map/*",
    # Small detailed world sprites: drawn at native stored size by the renderer
    # (slightly larger than world-proportional; legibility over exact scale).
    "img/people/*", "img/effects/*", "img/weapons/*",
]
# Loading screen: full resolution (small art, drawn 1:1 at its original size: crisp).
# Placed-target reticles (img/misc/crosshairs_placed<N>.png, the weapon number drawn in): drawn 1:1 by
# the combat UI, so 0.5 like the UI art (0.375 + the renderer's downscale made them blurry).
UI_FILES = ["img/misc/crosshairs*"]
SCALE_OVERRIDES: list[tuple[str, float]] = [("img/main_menus/Loading_*", 1.0)] + [
    (p, UI_SCALE) for p in UI_DIRS + UI_FILES]

_worker_dat: FtlDat | None = None


def _excluded(name: str) -> bool:
    return any(fnmatch.fnmatch(name, p) for p in EXCLUDE)


def _scale_for(name: str) -> float:
    m = re.match(r"img/loc-[^/]+/", name)
    if m:  # a translated image is drawn in place of the English one: same scale
        name = "img/" + name[m.end():]
    for pat, s in SCALE_OVERRIDES:
        if fnmatch.fnmatch(name, pat):
            return s
    return BASE_SCALE


# The language menu names Japanese and Chinese in their own script whatever the current language:
# a tiny font of just those characters (Japanese font for the first, Chinese for the second).
LANG_NAMES_FONT = "fonts/lang_names.font"
LANG_NAMES = (("fonts/ja/mplus12.font", 0, "日本語"), ("fonts/zh-Hans/black.ttf", 12, "简体中文"))


def _cjk_fonts(dat: FtlDat, w, report: dict) -> None:
    cells, line_h, baseline = [], 14, 12
    try:
        for src, px, chars in LANG_NAMES:
            if src in dat.by_name:
                keep = {ord(c) for c in chars} - {c[0] for c in cells}
                got = font.ttf_cells(dat.read(src), px, keep) if px else font.font_cells(dat.read(src), keep)
                cells += got[0]
        if cells:
            cells.sort(key=lambda c: c[0])
            fnt, pages = font._pack(cells, line_h, baseline)
            w.add(LANG_NAMES_FONT, pak.TYPE_FONT, fnt, compress=True)
            for i, tex in enumerate(pages):
                w.add(f"{LANG_NAMES_FONT}#{i}", pak.TYPE_TEX, tex, compress=True)
    except Exception as ex:  # noqa: BLE001
        report["errors"].append({"name": LANG_NAMES_FONT, "error": f"{type(ex).__name__}: {ex}"})
    for lang, fonts in CJK_FONTS.items():
        text_name = f"data/text-{lang}.xml"
        if text_name not in dat.by_name:
            continue
        keep = {ord(c) for c in dat.read(text_name).decode("utf-8", "replace") if ord(c) >= 0x80}
        if "data/names.xml" in dat.by_name:  # crew names of that language
            keep |= {ord(c) for c in dat.read("data/names.xml").decode("utf-8", "replace") if ord(c) >= 0x80}
        keep |= {ord(c) for c in ui_text.chars(lang) if ord(c) >= 0x80}  # our own labels (tools/ui_text.py)
        for out, src, px in fonts:
            if src not in dat.by_name:
                continue
            try:
                data = dat.read(src)
                fnt, pages = font.ttf_font(data, px, keep) if px else font.subset_font(data, keep)
            except Exception as ex:  # noqa: BLE001
                report["errors"].append({"name": out, "error": f"{type(ex).__name__}: {ex}"})
                continue
            w.add(out, pak.TYPE_FONT, fnt, compress=True)
            for i, tex in enumerate(pages):
                w.add(f"{out}#{i}", pak.TYPE_TEX, tex, compress=True)


def load_anim_grids(dat: FtlDat) -> dict[str, tuple[int, int]]:
    """Map 'img/<path>' -> (frameW, frameH) from animSheet declarations."""
    grids: dict[str, tuple[int, int]] = {}
    rx = re.compile(r'<animSheet\b([^>]*)>\s*([^<]+?)\s*</animSheet>')
    for xml in ("data/animations.xml", "data/dlcAnimations.xml"):
        if xml not in dat.by_name:
            continue
        text = dat.read(xml).decode("utf-8", "replace")
        for attrs, path in rx.findall(text):
            fw = re.search(r'\bfw="(\d+)"', attrs)
            fh = re.search(r'\bfh="(\d+)"', attrs)
            if fw and fh:
                grids["img/" + path] = (int(fw.group(1)), int(fh.group(1)))
    for k, v in EXTRA_GRIDS.items():
        grids.setdefault(k, v)
    return grids


_SYNTHETIC = set(menu_art.synthetic_names())


def _init_worker(dat_path: str, mod_paths: tuple[str, ...] = (), dat=None) -> None:
    """dat: the main process's (modded) archive, reused when converting in-process."""
    global _worker_dat
    if dat is not None:
        _worker_dat = dat
    elif mod_paths:  # only plain file replacements are read here (images, sounds): no XML patching
        _worker_dat = mods.ModdedDat(FtlDat(dat_path), [mods.load_mod(p) for p in mod_paths], patch_xml=False)
    else:
        _worker_dat = FtlDat(dat_path)


# Full-resolution copies of the crew sheets for the menus (crew cards, store, hangar), which draw
# crew at 1x original size: the 0.5 world copy (img/people/) blown up 2x looks blocky.
UI_FULL_PREFIX = "img/people_ui/"


def _ui_full_source(name: str) -> str | None:
    """img/people_ui/x_base.png -> img/people/x_base.png (the art it is converted from)."""
    return "img/people/" + name[len(UI_FULL_PREFIX):] if name.startswith(UI_FULL_PREFIX) else None


class _SerialExecutor:
    """In-process stand-in for ProcessPoolExecutor (--jobs 1, and the browser build: no processes)."""

    def __init__(self, initializer, initargs) -> None:
        initializer(*initargs)

    def __enter__(self):
        return self

    def __exit__(self, *exc) -> None:
        return None

    def map(self, fn, items, chunksize: int = 1):
        return map(fn, items)


def _executor(jobs: int, dat_path: str, mod_paths: tuple[str, ...] = (), dat=None):
    if jobs <= 1 or sys.platform == "emscripten":
        return _SerialExecutor(_init_worker, (dat_path, mod_paths, dat))
    from concurrent.futures import ProcessPoolExecutor
    return ProcessPoolExecutor(max_workers=jobs, initializer=_init_worker, initargs=(dat_path, mod_paths))


def _convert_image(job: tuple[str, float, tuple[int, int] | None, str | None]):
    name, scale, grid, preview_dir = job
    try:
        if name in _SYNTHETIC:  # our own art made from the game's (tools/menu_art.py)
            im = menu_art.compose(_worker_dat, name)
        else:
            im = img.load_rgba(_worker_dat.read(_ui_full_source(name) or name))
        ow, oh = im.size
        if (ow, oh) == (1280, 720) and grid is None and scale == BASE_SCALE:
            # Full-screen art: fill the PSP screen exactly (480x272, y scale 0.3778).
            px = img.scale_to(im, (480, 272))
        else:
            px = img.scale_image(im, scale, grid)
        h, w = px.shape[:2]
        if w > img.MAX_TEX or h > img.MAX_TEX:
            # Too big even after scaling: shrink to fit (records warning).
            fit = min(img.MAX_TEX / ow, img.MAX_TEX / oh) * 0.999
            px = img.scale_image(im, fit, grid)
            warn = f"shrunk to fit 512 (scale {fit:.3f})"
        else:
            warn = None
        payload, info = img.encode_texture(px, (ow, oh))
        info.update(name=name, orig_w=ow, orig_h=oh, grid=grid, warn=warn)
        if preview_dir:
            from PIL import Image
            dec = img.decode_texture(payload)
            out = os.path.join(preview_dir, name)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            Image.fromarray(dec, "RGBa").convert("RGBA").save(out)
        return name, payload, info, None
    except Exception as e:  # report, don't abort whole run
        return name, None, None, f"{type(e).__name__}: {e}"


def _convert_audio(job: tuple[str, int, int]):
    """(name, mode, rate) -> (name, payload, seconds, error). mode: audio.SOUND / audio.MUSIC."""
    name, mode, rate = job
    try:
        import audio
        payload = audio.convert(_worker_dat.read(name), name.endswith(".wav"), rate, mode)
        frames = int.from_bytes(payload[12:16], "little")
        return name, payload, frames / rate, None
    except Exception as e:  # noqa: BLE001
        return name, None, 0.0, f"{type(e).__name__}: {e}"


def _default_eboot() -> str | None:
    p = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "EBOOT.PBP")
    return p if os.path.isfile(p) else None


def _read_opt(path: str | None) -> bytes | None:
    if not path:
        return None
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError as e:
        print(f"  {path}: {e}, using the title screen art")
        return None


def _write_eboot(dat, src: str, dst: str, music: bool, icon: bytes | None = None,
                 background: bytes | None = None) -> dict:
    """Copy of the EBOOT with the XMB art filled in where it has none. The release EBOOT carries no
    art (it is made from game assets), so this is how players get it."""
    try:
        with open(src, "rb") as f:
            data = f.read()
        have = pbp.read(data)
        new = {k: v for k, v in pbp_art.art_from_dat(dat, icon, background).items() if not have[k + ".PNG"]}
        if music and not have["SND0.AT3"]:
            if pbp_art.have_encoder():
                try:
                    new["SND0"] = pbp_art.snd0_from_dat(dat)
                except (Exception, SystemExit) as e:  # noqa: BLE001 - icon and background still go in
                    print(f"  EBOOT.PBP: no XMB music ({e})")
            else:
                print("  EBOOT.PBP: no XMB music (atracdenc encoder not found)")
        out = pbp.replace(data, **new)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            f.write(out)
    except (Exception, SystemExit) as e:  # noqa: BLE001 - the PAK is still good without it
        print(f"  EBOOT.PBP: not written ({e})")
        return {"error": f"{type(e).__name__}: {e}"}
    added = sorted(new)
    print(f"  EBOOT.PBP: wrote {dst}" + (f" (added {', '.join(added)})" if added else " (art already there)"))
    return {"added": added, "bytes": len(out)}


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ftl-dat", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--preview", help="write decoded textures as PNG here for inspection")
    ap.add_argument("--only", help="glob: only include matching entries (debug)")
    ap.add_argument("--game-exe", help="the game executable of the same install (FTLGame.exe on Windows, "
                    "the FTL binary on Linux / macOS); the EBOOT only runs if this exact file, under the same "
                    "name, sits next to the PAK. Default: FTLGame.exe, FTL or FTL.exe next to --ftl-dat")
    ap.add_argument("--no-music", action="store_true", help="leave out the music")
    ap.add_argument("--audio-rate", type=int, default=22050,
                    help="sample rate for music and sounds (default 22050; 44100 = full quality, "
                         "about twice the PAK size for music)")
    ap.add_argument("--eboot", help="EBOOT.PBP to copy next to the PAK with the XMB icon and background added "
                    "(default: EBOOT.PBP next to the tools folder, if there)")
    ap.add_argument("--xmb-icon", help="image for the XMB icon instead of the logo from the title screen")
    ap.add_argument("--xmb-background", help="image for the XMB background instead of the title screen")
    ap.add_argument("--no-xmb-music", dest="xmb_music", action="store_false",
                    help="leave the XMB hover music (the title theme, needs the atracdenc encoder, which "
                         "the converter zip and the web page bring) out of that EBOOT")
    ap.add_argument("--xmb-music", dest="xmb_music", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--mod", action="append", default=[], metavar="MOD",
                    help="apply this Slipstream mod (.ftl / .zip file or unpacked folder); repeat for more, "
                         "in load order. Hyperspace mods such as Multiverse are not supported")
    ap.add_argument("--mods-dir", metavar="DIR",
                    help="apply every mod in this folder (.ftl / .zip files and unpacked mod folders), in file "
                         "name order, after any --mod")
    a = ap.parse_args(argv)

    t0 = time.time()
    exe = a.game_exe or owner.find_game_exe(a.ftl_dat)
    if not exe or not os.path.isfile(exe):
        print("error: game executable not found" + (f": {exe}" if exe else f" next to {a.ftl_dat}") +
              "\n  The EBOOT only runs with your own copy of the game executable next to the PAK"
              "\n  (FTLGame.exe on Windows, the FTL binary on Linux / macOS; any platform's works)."
              "\n  Pass it with --game-exe PATH (use the same install as --ftl-dat; on macOS it is"
              "\n  FTL.app/Contents/MacOS/FTL).", file=sys.stderr)
        return 2
    owner_blob = owner.owner_meta(exe)
    dat = FtlDat(a.ftl_dat)
    if a.mods_dir:
        a.mod += mods.find_mods(a.mods_dir)
    mod_list = [mods.load_mod(p) for p in a.mod]
    if mod_list:
        print(f"mods ({len(mod_list)}, in load order):")
        for m in mod_list:
            print("  " + mods.describe(m).replace("\n", "\n  "))
        bad = [m for m in mod_list if not m.supported]
        if bad:
            print(f"error: {len(bad)} mod(s) can't be used: " + ", ".join(m.label() for m in bad) +
                  ". Leave them out and convert again.", file=sys.stderr)
            return 2
        try:
            dat = mods.ModdedDat(dat, mod_list)
        except mods.ModError as e:
            print(f"error: a mod could not be applied: {e}", file=sys.stderr)
            return 2
        print(f"  {len(dat.files)} game files added or changed by mods")
    grids = load_anim_grids(dat)
    entries = [e for e in dat.entries if not _excluded(e.name)]
    if a.only:
        entries = [e for e in entries if fnmatch.fnmatch(e.name, a.only)]

    w = pak.PakWriter()
    w.add(owner.META_NAME, pak.TYPE_DATA, owner_blob)
    report = {"textures": [], "errors": [], "skipped": []}
    if mod_list:
        w.add("meta/mods.txt", pak.TYPE_DATA, mods.meta_text(mod_list))
        report["mods"] = {"applied": dat.summary(), "changed_files": dat.changed}

    img_jobs = []
    audio_jobs: list[tuple[str, int, int]] = []
    for e in entries:
        n = e.name
        if n.startswith("img/") and n.endswith(".png"):
            img_jobs.append((n, _scale_for(n), grids.get(n), a.preview))
            if n.startswith("img/people/") and n.endswith("_base.png"):  # crew sheets: + full-res menu copy
                img_jobs.append((UI_FULL_PREFIX + n[len("img/people/"):], 1.0, grids.get(n), a.preview))
        elif n.startswith("data/") and (n.endswith(".xml") or n.endswith(".txt")):
            w.add(n, pak.TYPE_DATA, dat.read(e), compress=True)
        elif n.startswith("fonts/") and n.endswith(".font"):
            try:
                fnt, pages = font.convert_font(dat.read(e))
            except Exception as ex:  # noqa: BLE001
                report["errors"].append({"name": n, "error": f"{type(ex).__name__}: {ex}"})
                continue
            w.add(n, pak.TYPE_FONT, fnt, compress=True)
            for i, tex in enumerate(pages):
                w.add(f"{n}#{i}", pak.TYPE_TEX, tex, compress=True)
        elif n.startswith("audio/waves/") and (n.endswith(".ogg") or n.endswith(".wav")):
            audio_jobs.append((n, 0, a.audio_rate))  # sound effect: mono PCM16 (zlib)
        elif n.startswith("audio/music/") and n.endswith(".ogg") and not a.no_music:
            audio_jobs.append((n, 1, a.audio_rate))  # music: stereo IMA ADPCM (stored, streamed)
        else:
            report["skipped"].append(n)
    if not a.only or fnmatch.fnmatch("fonts/ja/x.font", a.only):
        _cjk_fonts(dat, w, report)
    for lang in ui_text.LANGS:  # our own UI labels, translated (only for languages the game ships)
        n = f"data/ui_text-{lang}.txt"
        if f"data/text-{lang}.xml" in dat.by_name and (not a.only or fnmatch.fnmatch(n, a.only)):
            w.add(n, pak.TYPE_DATA, ui_text.ui_text_file(lang), compress=True)
    for n in sorted(menu_art.synthetic_names(dat)):  # translations: only languages whose buttons the game has
        if not a.only or fnmatch.fnmatch(n, a.only):
            img_jobs.append((n, _scale_for(n), None, a.preview))

    with _executor(a.jobs, a.ftl_dat, tuple(a.mod), dat if mod_list else None) as ex:
        for i, (name, payload, info, err) in enumerate(ex.map(_convert_image, img_jobs, chunksize=8)):
            if err:
                report["errors"].append({"name": name, "error": err})
                continue
            w.add(name, pak.TYPE_TEX, payload, compress=True)
            report["textures"].append(info)
            if (i + 1) % 250 == 0 or i + 1 == len(img_jobs):
                print(f"  images {i + 1}/{len(img_jobs)}", flush=True)
        if audio_jobs:
            import audio
            audio.lib()  # build the helper once, before the workers need it
            # Long music first so the pool stays busy.
            audio_jobs.sort(key=lambda j: (-j[1], j[0]))
            secs = [0.0, 0.0]
            for i, (name, payload, s, err) in enumerate(ex.map(_convert_audio, audio_jobs)):
                if (i + 1) % 25 == 0 or i + 1 == len(audio_jobs):
                    print(f"  audio {i + 1}/{len(audio_jobs)}", flush=True)
                if err:
                    report["errors"].append({"name": name, "error": err})
                    continue
                music = name.startswith("audio/music/")
                w.add(name, pak.TYPE_MUSIC if music else pak.TYPE_SOUND, payload, compress=not music)
                secs[1 if music else 0] += s
            report["audio"] = {"rate": a.audio_rate, "sound_seconds": round(secs[0], 1), "music_seconds": round(secs[1], 1)}
            print(f"  audio {len(audio_jobs)} files at {a.audio_rate} Hz: sounds {secs[0]:.0f} s, music {secs[1]:.0f} s",
                  flush=True)

    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    stats = w.write(a.out)

    by_psm: dict[str, list[int]] = {}
    for t in report["textures"]:
        c = by_psm.setdefault(t["psm"], [0, 0])
        c[0] += 1
        c[1] += t["bytes"]
    report["summary"] = {
        "pak_bytes": stats["bytes"],
        "entries": stats["entries"],
        "textures_by_psm": {k: {"count": v[0], "kb": v[1] // 1024} for k, v in sorted(by_psm.items())},
        "texture_kb_total": sum(t["bytes"] for t in report["textures"]) // 1024,
        "seconds": round(time.time() - t0, 1),
    }
    eboot_in = a.eboot or _default_eboot()
    if eboot_in:
        report["eboot"] = _write_eboot(dat, eboot_in, os.path.join(os.path.dirname(os.path.abspath(a.out)),
                                                                   "EBOOT.PBP"), a.xmb_music,
                                       _read_opt(a.xmb_icon), _read_opt(a.xmb_background))
        if report["eboot"].get("error"):
            report["errors"].append({"name": "EBOOT.PBP", "error": report["eboot"]["error"]})
    rep_path = os.path.splitext(a.out)[0] + "_report.json"
    with open(rep_path, "w") as f:
        json.dump(report, f, indent=1, sort_keys=True)

    s = report["summary"]
    print(f"wrote {a.out}: {s['entries']} entries, {s['pak_bytes'] / 1048576:.1f} MB in {s['seconds']} s")
    for k, v in s["textures_by_psm"].items():
        print(f"  {k:5s} {v['count']:5d} textures {v['kb']:7d} KB (uncompressed)")
    print(f"  skipped {len(report['skipped'])}, errors {len(report['errors'])}")
    for e in report["errors"][:20]:
        print(f"  ERROR {e['name']}: {e['error']}")
    print(f"report: {rep_path}")
    return 1 if report["errors"] else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
