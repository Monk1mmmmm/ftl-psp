#!/usr/bin/env python3
"""Slipstream-style FTL mods (.ftl / .zip files or unpacked folders), applied at conversion time.

Usage:
  mods.py check MOD [MOD ...]     say for each mod whether the converter supports it, and why not
  mods.py patch <ftl.dat> MOD [MOD ...] --out DIR [--filter GLOB]
                                  write the patched game files (for inspecting a mod's result)

The rules follow Slipstream's public modder notes (readme_modders.txt of Slipstream Mod Manager and of
Blizz's fork, which ftlman also follows), see docs/formats/mods.md:
  data/x.xml.append        appended to data/x.xml; may hold <mod:find...> edits (applied in order)
  data/x.xml.rawappend     appended as text, no parsing
  data/x.xml.rawclobber    replaces data/x.xml
  any other file           added, or replaces the game's file of the same name
Mods apply in the order given; later mods edit in the wake of earlier ones.

Not supported, and reported as such: Hyperspace mods (hyperspace.xml, Lua scripts) such as Multiverse,
and ftlman's Lua patches (*.append.lua). Nothing here is bundled: the mods come from the user.
"""
from __future__ import annotations

import argparse
import copy
import fnmatch
import hashlib
import os
import re
import sys
import zipfile
from dataclasses import dataclass, field

TOP_DIRS = ("data/", "audio/", "fonts/", "img/")
APPENDIX = "mod-appendix/"


class ModError(Exception):
    """A mod the converter can't apply. The message says why, in words for the player."""


# ---------------------------------------------------------------------------------------------
# Text

def decode_text(b: bytes) -> str:
    """Mod text as Slipstream reads it: UTF-8 (BOM optional), UTF-16 with BOM, else Windows-1252."""
    if b.startswith(b"\xef\xbb\xbf"):
        return b[3:].decode("utf-8", "replace")
    if b.startswith((b"\xff\xfe", b"\xfe\xff")):
        return b.decode("utf-16", "replace")
    try:
        return b.decode("utf-8")
    except UnicodeDecodeError:
        return b.decode("cp1252", "replace")


_ENT = {"lt": "<", "gt": ">", "amp": "&", "quot": '"', "apos": "'"}


def unescape(s: str) -> str:
    def rep(m: re.Match) -> str:
        k = m.group(1)
        if k.startswith("#x") or k.startswith("#X"):
            try:
                return chr(int(k[2:], 16))
            except ValueError:
                return m.group(0)
        if k.startswith("#"):
            try:
                return chr(int(k[1:]))
            except ValueError:
                return m.group(0)
        return _ENT.get(k, m.group(0))
    return re.sub(r"&(#?[A-Za-z0-9]+);", rep, s)


# ---------------------------------------------------------------------------------------------
# Tolerant XML tree, with the same leniency as the engine's parser (src/core/xml.cpp): any number
# of top-level elements, comments anywhere, stray or mismatched end tags, unquoted attribute values.
# Text and attribute values stay as written (entities not decoded) so untouched content round-trips.

class Raw:
    """Comment, CDATA, <?..?> or <!..> kept verbatim."""
    __slots__ = ("text",)

    def __init__(self, text: str) -> None:
        self.text = text


class El:
    __slots__ = ("tag", "attrs", "children", "parent")

    def __init__(self, tag: str, attrs: list[list[str]] | None = None) -> None:
        self.tag = tag
        self.attrs: list[list[str]] = attrs or []  # [name, raw value]
        self.children: list = []  # El | Raw | str (raw text)
        self.parent: El | None = None

    def get(self, name: str) -> str | None:
        for k, v in self.attrs:
            if k == name:
                return unescape(v)
        return None

    def set(self, name: str, raw: str) -> None:
        for kv in self.attrs:
            if kv[0] == name:
                kv[1] = raw
                return
        self.attrs.append([name, raw])

    def elements(self) -> list["El"]:
        return [c for c in self.children if isinstance(c, El)]

    def text(self) -> str:
        """Direct text, entities decoded, trimmed (what a selector value is compared with)."""
        parts = []
        for c in self.children:
            if isinstance(c, str):
                parts.append(unescape(c))
            elif isinstance(c, Raw) and c.text.startswith("<![CDATA["):
                parts.append(c.text[9:-3])
        return "".join(parts).strip()

    def append(self, node) -> None:
        if isinstance(node, El):
            node.parent = self
        self.children.append(node)

    def insert(self, i: int, node) -> None:
        if isinstance(node, El):
            node.parent = self
        self.children.insert(i, node)


_NAME = re.compile(r"[^\s>/=<\"']+")
_SPACE = " \t\r\n"


def parse(text: str) -> El:
    """Parse into a synthetic root (tag "") whose children are the top-level nodes."""
    root = El("")
    cur = root
    p, n = 0, len(text)
    if text.startswith("\ufeff"):
        p = 1
    while p < n:
        if text[p] != "<":
            q = text.find("<", p)
            q = n if q < 0 else q
            cur.append(text[p:q])
            p = q
            continue
        if text.startswith("<!--", p):
            q = text.find("-->", p + 4)
            q = n if q < 0 else q + 3
            cur.append(Raw(text[p:q]))
            p = q
            continue
        if text.startswith("<![CDATA[", p):
            q = text.find("]]>", p + 9)
            q = n if q < 0 else q + 3
            cur.append(Raw(text[p:q]))
            p = q
            continue
        if p + 1 < n and text[p + 1] in "?!":
            q = text.find(">", p)
            q = n if q < 0 else q + 1
            cur.append(Raw(text[p:q]))
            p = q
            continue
        if p + 1 < n and text[p + 1] == "/":
            m = _NAME.match(text, p + 2)
            name = m.group(0) if m else ""
            q = text.find(">", p)
            p = n if q < 0 else q + 1
            e = cur
            while e is not root and e.tag != name:
                e = e.parent
            if e is not root:  # pop to the matching open tag; a stray end tag is ignored
                cur = e.parent
            continue
        m = _NAME.match(text, p + 1)
        if not m:  # lone '<'
            cur.append("&lt;")
            p += 1
            continue
        el = El(m.group(0))
        q = m.end()
        self_close = False
        while q < n:
            while q < n and text[q] in _SPACE:
                q += 1
            if q >= n:
                break
            c = text[q]
            if c == ">":
                q += 1
                break
            if c == "/" and text.startswith("/>", q):
                self_close = True
                q += 2
                break
            am = _NAME.match(text, q)
            if not am:
                q += 1
                continue
            an = am.group(0)
            q = am.end()
            while q < n and text[q] in _SPACE:
                q += 1
            val = ""
            if q < n and text[q] == "=":
                q += 1
                while q < n and text[q] in _SPACE:
                    q += 1
                if q < n and text[q] in "\"'":
                    quote = text[q]
                    e2 = text.find(quote, q + 1)
                    e2 = n if e2 < 0 else e2
                    val = text[q + 1:e2]
                    q = e2 + 1
                else:
                    vm = re.compile(r"[^\s>]*").match(text, q)
                    val = vm.group(0)
                    if val.endswith("/") and text.startswith(">", vm.end()):
                        val = val[:-1]
                        q = vm.end() - 1
                    else:
                        q = vm.end()
            el.attrs.append([an, val])
        p = q
        cur.append(el)
        if not self_close:
            cur = el
    return root


def _quote(raw: str) -> str:
    if '"' in raw:
        return "'" + raw.replace("'", "&apos;") + "'"
    return '"' + raw + '"'


def serialize(node, out: list[str]) -> None:
    if isinstance(node, str):
        out.append(node)
    elif isinstance(node, Raw):
        out.append(node.text)
    else:
        a = "".join(f" {k}={_quote(v)}" for k, v in node.attrs)
        if not node.children:
            out.append(f"<{node.tag}{a}/>")
            return
        out.append(f"<{node.tag}{a}>")
        for c in node.children:
            serialize(c, out)
        out.append(f"</{node.tag}>")


def to_text(root: El) -> str:
    out: list[str] = []
    for c in root.children:
        serialize(c, out)
    return "".join(out)


def ftl_root(root: El) -> El | None:
    for c in root.children:
        if isinstance(c, El) and c.tag == "FTL":
            return c
    return None


# ---------------------------------------------------------------------------------------------
# Slipstream's advanced XML tags

FIND_TAGS = ("mod:findName", "mod:findLike", "mod:findWithChildLike", "mod:findComposite")
ARG_TAGS = ("mod:selector", "mod:par", "mod:holderForExtraFindArgs")


class _Ctx:
    def __init__(self, where: str, global_panic: bool = False) -> None:
        self.where = where
        self.global_panic = global_panic


def _bool(s: str | None, default: bool) -> bool:
    if s is None:
        return default
    return s.strip().lower() in ("true", "1", "yes")


def _int(s: str | None, default: int, ctx: _Ctx, tag: str) -> int:
    if s is None or not s.strip():
        return default
    try:
        return int(s)
    except ValueError:
        raise ModError(f"{ctx.where}: <{tag}> has a bad number {s!r}") from None


def _same(want: str, have: str | None, regex: bool) -> bool:
    if have is None:
        return False
    if regex:
        try:
            return re.fullmatch(want, have) is not None
        except re.error:
            return False
    return want == have


def _selector(find: El) -> tuple[list[tuple[str, str]], str | None]:
    """(attributes, value) a <mod:selector> asks for. Value None = any."""
    for c in find.elements():
        if c.tag == "mod:selector":
            v = c.text()
            return [(k, unescape(x)) for k, x in c.attrs], (v if v else None)
    return [], None


def _like(el: El, attrs: list[tuple[str, str]], value: str | None, regex: bool) -> bool:
    if any(not _same(v, el.get(k), regex) for k, v in attrs):
        return False
    return value is None or _same(value, el.text(), regex)


def _criteria(find: El, cands: list[El], ctx: _Ctx) -> list[El]:
    """Candidates (children of the context tag, in document order) that the find's criteria accept."""
    regex = _bool(find.get("regex"), False)
    typ = find.get("type")

    def typed(e: El) -> bool:
        return not typ or _same(typ, e.tag, regex)

    if find.tag == "mod:findName":
        name = find.get("name")
        if name is None:
            raise ModError(f"{ctx.where}: <mod:findName> without a name")
        return [e for e in cands if typed(e) and _same(name, e.get("name"), regex)]
    if find.tag == "mod:findLike":
        attrs, value = _selector(find)
        return [e for e in cands if typed(e) and _like(e, attrs, value, regex)]
    if find.tag == "mod:findWithChildLike":
        ctyp = find.get("child-type")
        attrs, value = _selector(find)
        return [e for e in cands if typed(e) and any(
            (not ctyp or _same(ctyp, c.tag, regex)) and _like(c, attrs, value, regex) for c in e.elements())]
    if find.tag == "mod:findComposite":
        pars = [c for c in find.elements() if c.tag == "mod:par"]
        if len(pars) != 1:
            raise ModError(f"{ctx.where}: <mod:findComposite> needs exactly one <mod:par>")
        keep = _par(pars[0], cands, ctx)
        return [e for e in cands if id(e) in keep]
    raise ModError(f"{ctx.where}: unknown find tag <{find.tag}>")


def _par(par: El, cands: list[El], ctx: _Ctx) -> set[int]:
    op = (par.get("op") or "").strip().upper()
    sets: list[set[int]] = []
    for c in par.elements():
        if c.tag == "mod:par":
            sets.append(_par(c, cands, ctx))
        elif c.tag in FIND_TAGS:
            sets.append({id(e) for e in _select(c, cands, ctx, panic_ok=True)})
        else:
            raise ModError(f"{ctx.where}: <{c.tag}> inside <mod:par>")
    every = {id(e) for e in cands}
    if op in ("AND", "NAND"):
        r = set.intersection(*sets) if sets else set()
        return every - r if op == "NAND" else r
    if op in ("OR", "NOR"):
        r = set.union(*sets) if sets else set()
        return every - r if op == "NOR" else r
    raise ModError(f"{ctx.where}: <mod:par op={op!r}> (supported: AND, OR, NAND, NOR)")


def _select(find: El, cands: list[El], ctx: _Ctx, panic_ok: bool = False) -> list[El]:
    """Matches after reverse / start / limit, with panic checked."""
    by_name = find.tag == "mod:findName"
    reverse = _bool(find.get("reverse"), by_name)
    start = _int(find.get("start"), 0, ctx, find.tag)
    limit = _int(find.get("limit"), 1 if by_name else -1, ctx, find.tag)
    found = _criteria(find, cands, ctx)
    if reverse:
        found.reverse()
    found = found[start:] if limit < 0 else found[start:start + limit]
    if not found and not panic_ok and (_bool(find.get("panic"), False) or ctx.global_panic):
        desc = " ".join(f'{k}="{v}"' for k, v in find.attrs)
        raise ModError(f"{ctx.where}: <{find.tag} {desc}> found nothing (panic)")
    return found


def _new_child(cmd: El, prefix: str) -> El:
    el = El(cmd.tag[len(prefix):], [list(kv) for kv in cmd.attrs])
    for c in cmd.children:
        el.append(copy.deepcopy(c))
    return el


def _run_commands(find: El, target: El, ctx: _Ctx) -> None:
    for cmd in find.elements():
        t = cmd.tag
        if t in ARG_TAGS:
            continue
        if t in FIND_TAGS:
            for m in _select(cmd, target.elements(), ctx):
                _run_commands(cmd, m, ctx)
        elif t == "mod:insertByFind":
            _insert_by_find(cmd, target, ctx)
        elif t == "mod:setValue":
            target.children = [c for c in cmd.children if isinstance(c, str)]
            if not target.children:
                target.children = [""]
        elif t == "mod:setAttributes":
            for k, v in cmd.attrs:
                target.set(k, v)
        elif t == "mod:removeAttributes":
            names = {k for k, _ in cmd.attrs}
            target.attrs = [kv for kv in target.attrs if kv[0] not in names]
        elif t == "mod:removeTag":
            if target.parent is not None and target in target.parent.children:
                target.parent.children.remove(target)
            return
        elif t.startswith("mod-append:"):
            target.append(_new_child(cmd, "mod-append:"))
        elif t.startswith("mod-prepend:"):
            target.insert(0, _new_child(cmd, "mod-prepend:"))
        elif t.startswith("mod-overwrite:"):
            new = _new_child(cmd, "mod-overwrite:")
            for i, c in enumerate(target.children):
                if isinstance(c, El) and c.tag == new.tag:
                    target.children[i] = new
                    new.parent = target
                    c.parent = None
                    break
            else:
                target.append(new)
        elif t.startswith(("mod:", "mod-")):
            raise ModError(f"{ctx.where}: unsupported tag <{t}>")
        # plain tags inside a find are ignored, as in Slipstream


def _insert_by_find(cmd: El, target: El, ctx: _Ctx) -> None:
    finds = [c for c in cmd.elements() if c.tag in FIND_TAGS]
    if len(finds) != 1:
        raise ModError(f"{ctx.where}: <mod:insertByFind> needs exactly one <mod:find...>")
    before = [_new_child(c, "mod-before:") for c in cmd.elements() if c.tag.startswith("mod-before:")]
    after = [_new_child(c, "mod-after:") for c in cmd.elements() if c.tag.startswith("mod-after:")]
    if not before and not after:
        raise ModError(f"{ctx.where}: <mod:insertByFind> without <mod-before:...> or <mod-after:...>")
    found = _select(finds[0], target.elements(), ctx)
    if not found and not _bool(cmd.get("addAnyway"), True):
        return
    kids = target.children
    if found:
        idx = [i for i, c in enumerate(kids) if any(c is f for f in found)]
        lo, hi = min(idx), max(idx) + 1
    else:
        lo, hi = 0, len(kids)
    for e in before + after:
        e.parent = target
    target.children = kids[:lo] + before + kids[lo:hi] + after + kids[hi:]


def apply_append(base: str, append: str, where: str, global_panic: bool = False) -> str:
    """base file text + .xml.append text -> patched text (the <FTL> root kept if base has one)."""
    doc = parse(base)
    ctx = _Ctx(where, global_panic)
    ftl = ftl_root(doc)
    context = ftl or doc
    patch = parse(append)
    pf = ftl_root(patch)
    nodes = (pf or patch).children
    if ftl and context.children and not (isinstance(context.children[-1], str) and context.children[-1].endswith("\n")):
        context.append("\n")
    for node in nodes:
        if not isinstance(node, El):
            continue
        t = node.tag
        if t in FIND_TAGS:
            for m in _select(node, context.elements(), ctx):
                _run_commands(node, m, ctx)
        elif t == "mod:insertByFind":
            _insert_by_find(node, context, ctx)
        elif t.startswith(("mod:", "mod-")):
            raise ModError(f"{where}: <{t}> can't be used at the top level" if t in (
                "mod:setValue", "mod:setAttributes", "mod:removeAttributes", "mod:removeTag") or
                t.startswith(("mod-append:", "mod-prepend:", "mod-overwrite:"))
                else f"{where}: unsupported tag <{t}>")
        else:
            context.append(copy.deepcopy(node))
            context.append("\n")
    return to_text(doc)


_DECL = re.compile(r"^\s*<\?xml[^>]*\?>", re.S)


def raw_append(base: str, append: str) -> str:
    """.xml.rawappend: text tacked on, the <FTL> root tags of both moved out of the way."""
    app = _DECL.sub("", append.lstrip("\ufeff"))
    app = re.sub(r"<FTL\s*>", "", app, count=1)
    i = app.rfind("</FTL>")
    if i >= 0:
        app = app[:i] + app[i + 6:]
    j = base.rfind("</FTL>")
    if j >= 0:
        return base[:j].rstrip() + "\n" + app.strip() + "\n</FTL>\n"
    return base.rstrip() + "\n" + app.strip() + "\n"


# ---------------------------------------------------------------------------------------------
# Mod files

@dataclass
class Mod:
    path: str
    name: str
    files: dict[str, bytes]  # game path (or patch file path) -> bytes
    title: str = ""
    version: str = ""
    sha256: str = ""
    problems: list[str] = field(default_factory=list)  # why it can't be used
    notes: list[str] = field(default_factory=list)  # harmless things worth saying

    @property
    def supported(self) -> bool:
        return not self.problems

    def label(self) -> str:
        t = self.title or self.name
        return f"{t} {self.version}".strip()


def _norm(n: str) -> str:
    n = n.replace("\\", "/")
    while n.startswith("./"):
        n = n[2:]
    return n.lstrip("/")


def _read_files(path: str) -> dict[str, bytes]:
    files: dict[str, bytes] = {}
    if os.path.isdir(path):
        for d, _, fs in sorted(os.walk(path)):
            for f in sorted(fs):
                full = os.path.join(d, f)
                rel = _norm(os.path.relpath(full, path))
                with open(full, "rb") as fh:
                    files[rel] = fh.read()
        return files
    try:
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                if info.is_dir():
                    continue
                files[_norm(info.filename)] = z.read(info)
    except zipfile.BadZipFile:
        raise ModError(f"{os.path.basename(path)}: not a zip file (.ftl mods are zip files)") from None
    return files


def _metadata(text: str) -> tuple[str, str]:
    doc = parse(text)
    root = next((c for c in doc.elements() if c.tag == "metadata"), doc)
    def field_(tag: str) -> str:
        for c in root.elements():
            if c.tag == tag:
                return c.text()
        return ""
    return field_("title"), field_("version")


def load_mod(path: str) -> Mod:
    """Read a mod and check it. Never raises for a bad mod: the reasons go into Mod.problems."""
    name = os.path.basename(path.rstrip("/\\")) or path
    mod = Mod(path=path, name=name, files={})
    try:
        files = _read_files(path)
    except (OSError, ModError) as e:
        mod.problems.append(str(e))
        return mod
    h = hashlib.sha256()
    for k in sorted(files):
        h.update(k.encode("utf-8") + b"\0" + hashlib.sha256(files[k]).digest())
    mod.sha256 = h.hexdigest()

    junk = [k for k in files if k.startswith("__MACOSX/") or k.endswith(".DS_Store") or k.endswith("Thumbs.db")]
    for k in junk:
        del files[k]
    tops = {k.split("/", 1)[0] + "/" for k in files if "/" in k}
    if not tops & set(TOP_DIRS + (APPENDIX,)) and len(tops) == 1:
        # Zipped with its folder: one more level than Slipstream wants. Look inside it.
        (top,) = tops
        inner = {k[len(top):]: v for k, v in files.items() if k.startswith(top)}
        if {k.split("/", 1)[0] + "/" for k in inner if "/" in k} & set(TOP_DIRS):
            mod.notes.append(f"files are inside a '{top}' folder; used them from there")
            files = inner
    meta = files.get(APPENDIX + "metadata.xml")
    if meta:
        mod.title, mod.version = _metadata(decode_text(meta))

    hs = sorted(k for k in files if re.match(r"data/hyperspace\.xml", k, re.I))
    lua = sorted(k for k in files if k.lower().endswith(".lua"))
    if hs or (lua and not all(k.lower().endswith(".append.lua") for k in lua)):
        mod.problems.append("needs Hyperspace (" + ", ".join((hs + lua)[:3]) +
                            (", ..." if len(hs) + len(lua) > 3 else "") +
                            "): Hyperspace changes the game program itself, which the PSP port can't do")
    elif lua:
        mod.problems.append("uses ftlman's Lua patching (" + ", ".join(lua[:3]) +
                            "), which this converter doesn't support")

    kept: dict[str, bytes] = {}
    skipped = []
    for k, v in sorted(files.items()):
        if k.startswith(APPENDIX):
            continue
        if not k.startswith(TOP_DIRS):
            skipped.append(k)
            continue
        if k.lower().endswith(".lua"):
            continue
        kept[k] = v
    if skipped:
        mod.notes.append(f"ignored {len(skipped)} file(s) outside data/ audio/ fonts/ img/ "
                         f"(e.g. {skipped[0]})")
    if not kept and not mod.problems:
        mod.problems.append("has no data/, audio/, fonts/ or img/ files at the top of the zip")
    mod.files = kept
    return mod


def find_mods(folder: str) -> list[str]:
    """Mods in a folder, in file name order (prefix names with 01_, 02_... to set the load order)."""
    out = []
    for n in sorted(os.listdir(folder), key=str.lower):
        p = os.path.join(folder, n)
        if n.startswith("."):
            continue
        if os.path.isdir(p) or n.lower().endswith((".ftl", ".zip")):
            out.append(p)
    return out


def _kind(name: str) -> tuple[str, str]:
    """(operation, target file) for a mod file name."""
    low = name.lower()
    for suf, op in ((".xml.append", "append"), (".append.xml", "append"),
                    (".xml.rawappend", "rawappend"), (".rawappend.xml", "rawappend"),
                    (".xml.rawclobber", "clobber"), (".rawclobber.xml", "clobber")):
        if low.endswith(suf):
            return op, name[:-len(suf)] + ".xml"
    return "file", name


class ModdedDat:
    """ftl.dat with mods applied: the same read() / entries / by_name interface as FtlDat.

    XML patches are applied once here (main process). Workers (image / audio conversion) only need
    the plain file replacements, so they build this with patch_xml=False."""

    @dataclass(frozen=True)
    class Entry:
        name: str

    def __init__(self, dat, mods: list[Mod], patch_xml: bool = True, global_panic: bool = False) -> None:
        self.dat = dat
        self.path = getattr(dat, "path", "")
        self.mods = mods
        self.files: dict[str, bytes] = {}  # replaced or added files (final bytes)
        self.changed: dict[str, list[str]] = {}  # file -> mods that touched it
        texts: dict[str, str] = {}  # XML being patched, as text
        for mod in mods:
            if not mod.supported:
                raise ModError(f"{mod.label()}: " + "; ".join(mod.problems))
            for k, v in mod.files.items():
                op, target = _kind(k)
                if op == "file" or op == "clobber":
                    if target.endswith(".xml") and patch_xml:
                        texts[target] = decode_text(v)
                    self.files[target] = v
                elif not patch_xml:
                    continue
                else:
                    if target not in texts:
                        texts[target] = decode_text(self._base(target, mod, k))
                    if op == "append":
                        texts[target] = apply_append(texts[target], decode_text(v), f"{mod.label()}: {k}",
                                                     global_panic)
                    else:
                        texts[target] = raw_append(texts[target], decode_text(v))
                self.changed.setdefault(target, [])
                if mod.label() not in self.changed[target]:
                    self.changed[target].append(mod.label())
        for k, t in texts.items():
            self.files[k] = t.encode("utf-8")
        names = [e.name for e in dat.entries]
        known = set(names)
        names += sorted(k for k in self.files if k not in known)
        self.entries = [ModdedDat.Entry(n) for n in names]
        self.by_name = {e.name: e for e in self.entries}

    def _base(self, target: str, mod: Mod, k: str) -> bytes:
        if target in self.files:
            return self.files[target]
        if target in self.dat.by_name:
            return self.dat.read(target)
        # Slipstream appends to an empty file when the game has none.
        return b""

    def read(self, name_or_entry) -> bytes:
        n = name_or_entry if isinstance(name_or_entry, str) else name_or_entry.name
        if n in self.files:
            return self.files[n]
        return self.dat.read(n)

    def summary(self) -> list[dict]:
        return [{"name": m.name, "title": m.title, "version": m.version, "sha256": m.sha256,
                 "notes": m.notes} for m in self.mods]


def meta_text(mods: list[Mod]) -> bytes:
    """meta/mods.txt for the PAK: which mods it was made with, in order."""
    lines = ["ftlpsp-mods 1"]
    for m in mods:
        lines.append(f"mod={m.label()}\tsha256={m.sha256}")
    return ("\n".join(lines) + "\n").encode("utf-8")


def describe(mod: Mod) -> str:
    head = f"{mod.label()} ({mod.name})" if mod.title else mod.name
    if mod.supported:
        s = f"OK       {head}"
    else:
        s = f"NOT SUPPORTED  {head}: " + "; ".join(mod.problems)
    for n in mod.notes:
        s += f"\n           note: {n}"
    return s


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    pc = sub.add_parser("check", help="say which mods are supported")
    pc.add_argument("mods", nargs="+")
    pp = sub.add_parser("patch", help="write the patched game files")
    pp.add_argument("dat")
    pp.add_argument("mods", nargs="+")
    pp.add_argument("--out", required=True)
    pp.add_argument("--filter", help="only files matching this glob (default: the files mods change)")
    a = ap.parse_args(argv)

    mods = [load_mod(p) for p in a.mods]
    for m in mods:
        print(describe(m))
    if a.cmd == "check":
        return 0 if all(m.supported for m in mods) else 1
    if not all(m.supported for m in mods):
        return 1
    from ftldat import FtlDat
    try:
        md = ModdedDat(FtlDat(a.dat), mods, global_panic=False)
    except ModError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    root = os.path.realpath(a.out)
    names = [e.name for e in md.entries if fnmatch.fnmatch(e.name, a.filter)] if a.filter else sorted(md.files)
    for n in names:
        dst = os.path.realpath(os.path.join(root, n))
        if not dst.startswith(root + os.sep):
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            f.write(md.read(n))
    print(f"wrote {len(names)} files to {root}")
    return 0


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    sys.exit(main(sys.argv[1:]))
