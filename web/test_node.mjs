// Runs the browser converter's Python side (the site's converter/ files) under Pyodide in Node, for
// tests: same sources, same audio side module, same Pyodide as the page; only the file mount differs
// (NODEFS here, WORKERFS in the browser).
//   node web/test_node.mjs SITE_DIR PYODIDE_DIR FTL_DAT GAME_EXE OUT_PAK [extra convert.py args...]
// PYODIDE_DIR: an unpacked Pyodide distribution or node_modules/pyodide (packages then come from the CDN).
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";

const [site, pyodideDir, dat, exe, outPak, ...extra] = process.argv.slice(2);
if (!outPak) {
  console.error("usage: test_node.mjs SITE_DIR PYODIDE_DIR FTL_DAT GAME_EXE OUT_PAK [args...]");
  process.exit(2);
}
const { loadPyodide } = await import(pathToFileURL(path.resolve(pyodideDir, "pyodide.mjs")).href);
const t0 = Date.now();
const py = await loadPyodide();
await py.loadPackage(["numpy", "pillow"], { messageCallback: () => {} });
const conv = path.join(site, "converter");
const manifest = JSON.parse(fs.readFileSync(path.join(conv, "manifest.json"), "utf8"));
py.FS.mkdirTree("/tools");
for (const f of manifest.files) py.FS.writeFile("/tools/" + f, fs.readFileSync(path.join(conv, f)));
for (const [mnt, file] of [["/in_dat", dat], ["/in_exe", exe], ["/out", outPak]]) {
  fs.mkdirSync(path.dirname(path.resolve(file)), { recursive: true });
  py.FS.mkdirTree(mnt);
  py.FS.mount(py.FS.filesystems.NODEFS, { root: path.dirname(path.resolve(file)) }, mnt);
}
const args = ["--ftl-dat", "/in_dat/" + path.basename(dat), "--game-exe", "/in_exe/" + path.basename(exe),
  "--out", "/out/" + path.basename(outPak), ...extra];
py.globals.set("_args", py.toPy(args));
const rc = py.runPython(`
import sys
sys.path.insert(0, '/tools')
import convert
convert.main(list(_args))`);
console.log(`pyodide convert: rc ${rc}, ${((Date.now() - t0) / 1000).toFixed(1)} s`);
process.exit(rc);
