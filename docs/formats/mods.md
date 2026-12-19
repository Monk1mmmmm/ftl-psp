# Mods (Slipstream `.ftl`)

The converter can build Slipstream-style mods into `FTLPSP.PAK`. The engine reads the game's XML at
start, so a mod that only changes data (events, ships, weapons, text, images, sounds) needs no engine
change: the converter applies the mod to the game files, as the Slipstream Mod Manager does on PC, then
converts the result. Code: `tools/mods.py`; tests: `tests/test_mods.py` (synthetic mods only).

Rules source: the public modder notes of Slipstream Mod Manager
(`skel_common/readme_modders.txt` in https://github.com/Vhati/Slipstream-Mod-Manager) and of Blizz's fork
(https://github.com/blizzarchon/Slipstream-Mod-Manager), which ftlman also follows. Behaviour is written
from those notes; no Slipstream code is used.

## Using mods

| Converter | How |
|---|---|
| Offline (`tools/convert.py`) | `--mod FILE` (repeat, in load order) and/or `--mods-dir DIR` (every `.ftl` / `.zip` / folder in DIR, in file name order) |
| Converter zip | put the mods in its `mods/` folder (file name order) and run `convert.bat` / `convert.sh` |
| Browser page | section 2, "Mods (optional)": each mod is checked when added; ↑ / ↓ set the order |

`tools/mods.py check MOD...` says for each mod whether it is supported, without converting.
`tools/mods.py patch <ftl.dat> MOD... --out DIR` writes the patched files, for looking at a mod's result.

The PAK records the mods it was made with in `meta/mods.txt` (`mod=<title version>\tsha256=<hash>` per
line, in load order; the hash covers the mod's file names and contents). The report JSON has
`mods.applied` and `mods.changed_files`.

## What a mod may contain

An `.ftl` file is a zip with `data/`, `audio/`, `fonts/`, `img/` and optionally `mod-appendix/` at the top.
A zip that has one extra folder level around them is accepted with a note. `__MACOSX/`, `.DS_Store`,
`Thumbs.db` are dropped; other files outside those folders are ignored with a note.
`mod-appendix/metadata.xml` gives the mod's `<title>` and `<version>`, used in messages.

| Mod file | Effect |
|---|---|
| `data/x.xml.append` (or `x.append.xml`) | parsed; `mod:` tags edit `data/x.xml`, other tags are appended at its end (inside `<FTL>` if the file has it) |
| `data/x.xml.rawappend` (or `x.rawappend.xml`) | text appended without parsing; `<?xml?>` and the `<FTL>` root tags are moved out of the way |
| `data/x.xml.rawclobber` (or `x.rawclobber.xml`) | replaces `data/x.xml` |
| any other file | added, or replaces the game's file of the same path |

Mods apply in order: each edits the result of the ones before. A file the game doesn't have is appended
to as an empty file. Text is read as UTF-8 (BOM optional), UTF-16 with BOM, else Windows-1252, and
written as UTF-8. Files only change when a mod touches them; other XML stays byte for byte.

### `mod:` tags

Find tags select children of the context (the file's top level, or the tag a surrounding find matched)
and run their commands on each match. Common arguments: `reverse`, `start`, `limit`, `panic`, `regex`
(Blizz's fork: type, name, attribute and value criteria as regular expressions, full match).
Defaults: forward, start 0, no limit, no panic; `findName` defaults to `reverse="true" limit="1"` (the
last tag with that name, which is the one the game uses).

| Tag | Matches |
|---|---|
| `<mod:findName type="t" name="n">` | tags (of type t) with `name="n"` |
| `<mod:findLike type="t"><mod:selector a="1">v</mod:selector>` | tags with all those attributes and that text value |
| `<mod:findWithChildLike type="t" child-type="c"><mod:selector .../>` | tags with a child like the selector |
| `<mod:findComposite><mod:par op="AND\|OR\|NAND\|NOR">finds or pars</mod:par>` | set logic over finds (NAND / NOR: complement within the context's children) |

Commands inside a find, run in order: nested finds, `<mod:setValue>`, `<mod:setAttributes a="1"/>`,
`<mod:removeAttributes a=""/>`, `<mod:removeTag/>`, `<mod-append:X>` (new child at the end),
`<mod-prepend:X>` (at the start, Blizz's fork), `<mod-overwrite:X>` (replaces the first X child, else
appends), and `<mod:insertByFind addAnyway="true">` (Blizz's fork: one find plus `<mod-before:X>` /
`<mod-after:X>` tags, placed as one block before the first match / after the last; with no match, at the
start / end unless `addAnyway="false"`). `insertByFind` also works at the top level.

A find with `panic="true"` that matches nothing, an unknown `mod:` / `mod-` tag, or a command at the top
level stops the conversion with the mod, file and tag named.

XML is parsed as leniently as the engine's own parser (`src/core/xml.cpp`): several top-level tags,
comments anywhere, stray end tags, unquoted attribute values. Text and attribute values keep their
original escaping. Checked on real data: all 119 XML files of FTL 1.6.14 parse and re-serialize to the same
tree (73 of them byte for byte; the rest differ only in quoting and `<x></x>` written as `<x/>`).

## Not supported

| Kind | Why | Detected by |
|---|---|---|
| Hyperspace mods: Multiverse, Fishier Than Light, Forgemaster, Insurrection+ for Hyperspace, Multiverse add-ons | Hyperspace patches the PC game program (new races, systems, Lua scripting against the game's internals). The port would have to reimplement it, and its source comes from reverse engineering the exe, which the clean-room rule rules out as a reference. | `data/hyperspace.xml*` or any `.lua` file |
| ftlman Lua patches | ftlman-only patch language | `*.append.lua` |
| Mods for other games / not zips | | not a zip, or no game folders at the top |

Supported is about the file format. The engine plays mods with its own rules, so content that uses a game
feature the port doesn't implement yet does nothing (the same as unknown tags in vanilla FTL), and the
port has the same limits as vanilla FTL 1.6 (for example 10 ship types with layouts A / B / C in the
hangar). Big mods also cost RAM: events and text stay loaded (`docs/memory.md`: vanilla events take about
1.1 MB). Watch the `mem:` lines when trying a large mod, above all on a PSP-1000.

## Which mods work

UNVERIFIED for real mods: so far only synthetic test mods and one hand-made mod on real game data
(text edits through `mod:findName` and a replaced hull image, checked in the desktop build). Plain
Slipstream mods should convert: Captain's Edition, Arsenal+, Vicious Vessels, The Renegade Collection and
smaller ship / weapon / event packs. Add a row here when a mod is tried on the port.

| Mod | Version | Converts | Plays (desktop / PSP) | Notes |
|---|---|---|---|---|
