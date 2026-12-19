"""Our own UI text translations (tools/ui_text.py) against the C++ sources.

Checks: every tl("literal") in src/ has an entry; every entry has all languages; printf specifiers and
{ICON} tokens match English in each translation; nothing that would break data/ui_text-<lang>.txt.
Run: ./bin/python -I tests/test_ui_text.py
"""
import glob
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ui_text  # noqa: E402

fails = 0


def check(cond, msg):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", msg)


SPEC = re.compile(r"%[-+#0]*\d*(?:\.\d+)?[diucsfxX%]")
TOKEN = re.compile(r"\{[A-Z]+\}")

keys = [e[0] for e in ui_text.UI]
check(len(keys) == len(set(keys)), "duplicate English keys: %s" % sorted({k for k in keys if keys.count(k) > 1}))
for e in ui_text.UI:
    check(len(e) == 1 + len(ui_text.LANGS), f"{e[0]!r}: {len(e) - 1} translations, want {len(ui_text.LANGS)}")
    en = e[0]
    for lang, tr in zip(ui_text.LANGS, e[1:]):
        check(bool(tr.strip()) or not en.strip(), f"{en!r} [{lang}]: empty")
        check("\t" not in tr and "\\" not in tr and "\t" not in en and "\\" not in en, f"{en!r} [{lang}]: tab or backslash")
        check(SPEC.findall(tr) == SPEC.findall(en), f"{en!r} [{lang}]: specifiers {SPEC.findall(tr)} != {SPEC.findall(en)}")
        check(sorted(TOKEN.findall(tr)) == sorted(TOKEN.findall(en)), f"{en!r} [{lang}]: icon tokens differ")
        check(tr.count("\n") == en.count("\n") or not en.count("\n") == 1, f"{en!r} [{lang}]: line count")
        if lang not in ("ja", "zh-Hans"):  # the game's Latin/Cyrillic fonts have no dashes, quotes or soft hyphens
            bad = [c for c in tr if 0x2000 <= ord(c) <= 0x206F or ord(c) in (0xAD, 0xAB, 0xBB)]
            check(not bad, f"{en!r} [{lang}]: characters the game fonts lack: {bad}")

# Every tl("...") literal in the sources (adjacent literals joined) needs an entry.
lit = re.compile(r'"((?:[^"\\]|\\.)*)"')
call = re.compile(r'\btl\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\)')
have = set(keys)
for path in glob.glob(os.path.join(ROOT, "src", "**", "*.*"), recursive=True):
    if not path.endswith((".cpp", ".h")):
        continue
    with open(path, encoding="utf-8") as f:
        src = f.read()
    for m in call.finditer(src):
        s = "".join(json.loads('"' + x + '"') for x in lit.findall(m.group(1)))
        check(s in have, f"{os.path.relpath(path, ROOT)}: tl({s!r}) has no entry in tools/ui_text.py")

# The file format round-trips.
for lang in ui_text.LANGS:
    lines = ui_text.ui_text_file(lang).decode("utf-8").splitlines()
    check(len(lines) == len(keys), f"{lang}: {len(lines)} lines")
    back = dict(l.replace("\\n", "\n").split("\t") for l in lines)
    check(back == ui_text.table(lang), f"{lang}: file does not round-trip")
check(ui_text.table("en") == {}, "English has no table")

# The LOAD title button built for each language (tools/menu_art.py): its word is our LOAD translation, and
# the Latin / Cyrillic letters it is cut from are the language's own button words (7 buttons each).
import menu_art  # noqa: E402  (after the checks above: it needs Pillow / numpy)

names = set(menu_art.synthetic_names())
for lang in ui_text.LANGS:
    if lang == "en":
        continue
    w = menu_art.word_for(lang)
    check(w and w == w.upper(), f"{lang}: LOAD word {w!r}")
    check(f"img/loc-{lang}/main_menus/load_on.png" in names, f"{lang}: no LOAD art name")
    if lang not in menu_art.CJK:
        words = menu_art.BUTTONS.get(lang, {})
        check(len(words) == 7, f"{lang}: {len(words)} title button words")
        pool = set("".join(words.values()))
        for l in ("en",) + menu_art.LATIN:
            pool |= set("".join(menu_art.BUTTONS[l].values()))
        check(set(w) <= pool, f"{lang}: LOAD word {w!r} has letters no title button has")

print(f"ui_text: {len(keys)} entries x {len(ui_text.LANGS)} languages, {fails} failures")
sys.exit(1 if fails else 0)
