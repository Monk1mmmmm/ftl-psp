// Converter worker: runs tools/convert.py under Pyodide on the user's own files.
// The files are mounted read-only (WORKERFS: read on demand, never copied whole into memory)
// and never leave the browser. Messages in:  {cmd: "convert", dat: File, exe: File, eboot: File|null,
//               art: {icon: Blob|null, background: Blob|null}, rate, music, xmbMusic, mods: File[]}
//               | {cmd: "checkMods", mods: File[], id}
// Messages out: {type: "log", text} | {type: "stage", text} | {type: "done", pak: Blob, eboot: Blob|null, report, rc}
//               | {type: "error", text} | {type: "mods", id, results: [{name, label, supported, problems, notes}]}
import { PYODIDE_URL } from "./config.js";
import { registerAt3 } from "./at3.js";

const post = (m, t) => self.postMessage(m, t || []);
let py = null;

async function boot() {
  if (py) return py;
  post({ type: "stage", text: "Loading Python (first time: ~30 MB download)..." });
  const { loadPyodide } = await import(PYODIDE_URL + "pyodide.mjs");
  py = await loadPyodide({ indexURL: PYODIDE_URL });
  py.setStdout({ batched: (text) => post({ type: "log", text }) });
  py.setStderr({ batched: (text) => post({ type: "log", text }) });
  post({ type: "stage", text: "Loading the converter..." });
  const manifest = await (await fetch("converter/manifest.json")).json();
  py.FS.mkdirTree("/tools");
  for (const f of manifest.files) {
    const r = await fetch("converter/" + f);
    if (!r.ok) throw new Error(`converter/${f}: HTTP ${r.status}`);
    py.FS.writeFile("/tools/" + f, new Uint8Array(await r.arrayBuffer()));
  }
  py.runPython("import sys; sys.path.insert(0, '/tools')");
  return py;
}

// numpy and Pillow: only the conversion needs them (the mod check is plain Python).
let pkgs = false;
async function loadPackages() {
  if (pkgs) return;
  post({ type: "stage", text: "Loading numpy and Pillow..." });
  await py.loadPackage(["numpy", "pillow"], { messageCallback: () => {} });
  pkgs = true;
}

// The EBOOT goes into its own folder: its name may equal neither of the others' but needn't be EBOOT.PBP.
function mountInputs(dat, exe, eboot, art) {
  if (dat.name === exe.name) throw new Error("ftl.dat and the game executable have the same file name");
  for (const d of ["/in", "/eb"]) {
    try { py.FS.unmount(d); } catch (_) { /* not mounted */ }
    py.FS.mkdirTree(d);
  }
  py.FS.mount(py.FS.filesystems.WORKERFS, { files: [dat, exe] }, "/in");
  if (eboot) {
    const blobs = [];
    if (art && art.icon) blobs.push({ name: "xmb_icon.png", data: art.icon });
    if (art && art.background) blobs.push({ name: "xmb_background.png", data: art.background });
    py.FS.mount(py.FS.filesystems.WORKERFS, { files: [eboot], blobs }, "/eb");
  }
}

// Mods (Slipstream .ftl / .zip files) go into /mods, in the order given (names are unique: the page checks).
function mountMods(mods) {
  try { py.FS.unmount("/mods"); } catch (_) { /* not mounted */ }
  py.FS.mkdirTree("/mods");
  if (mods && mods.length) py.FS.mount(py.FS.filesystems.WORKERFS, { files: mods }, "/mods");
  return (mods || []).map((f) => "/mods/" + f.name);
}

async function checkMods(m) {
  await boot();
  py.globals.set("_paths", py.toPy(mountMods(m.mods)));
  const json = py.runPython(`
import json, mods as _m
_r = []
for _p in _paths:
    _x = _m.load_mod(_p)
    _r.append({"name": _x.name, "label": _x.label(), "supported": _x.supported, "problems": _x.problems,
               "notes": _x.notes})
    del _x
json.dumps(_r)`);
  py.runPython("import gc; gc.collect()");
  post({ type: "mods", id: m.id, results: JSON.parse(json) });
}

// Reads a MEMFS file into a Blob in chunks (no single huge copy), then deletes it.
function takeFile(path, type) {
  const size = py.FS.stat(path).size;
  const parts = [];
  const s = py.FS.open(path, "r");
  const CHUNK = 16 << 20;
  for (let off = 0; off < size; off += CHUNK) {
    const buf = new Uint8Array(Math.min(CHUNK, size - off));
    py.FS.read(s, buf, 0, buf.length, off);
    parts.push(buf);
  }
  py.FS.close(s);
  py.FS.unlink(path);
  return new Blob(parts, { type });
}

self.onmessage = async (ev) => {
  const m = ev.data;
  if (m.cmd === "checkMods") {
    try {
      await checkMods(m);
    } catch (e) {
      post({ type: "mods", id: m.id, error: String(e && e.message || e) });
    }
    return;
  }
  if (m.cmd !== "convert") return;
  try {
    await boot();
    await loadPackages();
    mountInputs(m.dat, m.exe, m.eboot, m.art);
    py.FS.mkdirTree("/out");
    const args = ["--ftl-dat", "/in/" + m.dat.name, "--game-exe", "/in/" + m.exe.name,
      "--out", "/out/FTLPSP.PAK", "--audio-rate", String(m.rate)];
    if (!m.music) args.push("--no-music");
    for (const p of mountMods(m.mods)) args.push("--mod", p);
    if (m.eboot) {
      args.push("--eboot", "/eb/" + m.eboot.name);
      if (m.art && m.art.icon) args.push("--xmb-icon", "/eb/xmb_icon.png");
      if (m.art && m.art.background) args.push("--xmb-background", "/eb/xmb_background.png");
    }
    if (m.eboot && !m.xmbMusic) args.push("--no-xmb-music");
    if (m.eboot && m.xmbMusic && !(await registerAt3(py, new URL("converter/atracdenc.mjs", self.location.href).href))) {
      post({ type: "log", text: "XMB music encoder not available: the EBOOT gets no music." });
    }
    post({ type: "stage", text: "Converting..." });
    py.globals.set("_args", py.toPy(args));
    const rc = py.runPython(`
import convert
try:
    _rc = convert.main(list(_args))
except SystemExit as e:  # argparse / usage errors
    _rc = e.code if isinstance(e.code, int) else 2
_rc`);
    let pak = null, report = null, eboot = null;
    if (py.FS.analyzePath("/out/EBOOT.PBP").exists) eboot = takeFile("/out/EBOOT.PBP", "application/octet-stream");
    if (py.FS.analyzePath("/out/FTLPSP.PAK").exists) {
      post({ type: "stage", text: "Preparing the download..." });
      pak = takeFile("/out/FTLPSP.PAK", "application/octet-stream");
    }
    if (py.FS.analyzePath("/out/FTLPSP_report.json").exists) {
      report = takeFile("/out/FTLPSP_report.json", "application/json");
    }
    py.runPython("import gc; gc.collect()");
    py.FS.unmount("/in");
    if (m.eboot) py.FS.unmount("/eb");
    mountMods([]);
    post({ type: "done", pak, eboot, report, rc });
  } catch (e) {
    post({ type: "error", text: String(e && e.message || e) });
  }
};
