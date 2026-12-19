// Page logic: file pickers, runs the converter worker, offers the PAK for download.
import { makeZip } from "./zip.js";
const $ = (id) => document.getElementById(id);
const dat = $("dat"), exe = $("exe"), go = $("go"), status = $("status"), bar = $("bar"), log = $("log");
let worker = null, busy = false, urls = [];

function setStatus(text, cls) {
  status.textContent = text;
  status.className = "status" + (cls ? " " + cls : "");
}

function refresh() {
  go.disabled = busy || !dat.files.length || !exe.files.length || mods.some((m) => m.state !== "ok");
  $("mods").disabled = busy;
  $("modnote").textContent = mods.some((m) => m.state === "bad")
    ? "Remove the unsupported mods (✕) to convert." : "";
}
dat.addEventListener("change", refresh);
exe.addEventListener("change", refresh);

// One worker for the mod checks and the conversion. `job` gets the conversion's messages.
let job = null;
function getWorker() {
  if (!worker) {
    worker = new Worker("worker.js", { type: "module" });
    worker.onmessage = (ev) => {
      if (ev.data.type === "mods") onModsChecked(ev.data);
      else if (job) job(ev.data);
    };
    worker.onerror = (ev) => {
      const text = `Worker error: ${ev.message || ev}`;
      if (job) job({ type: "error", text });
      else onModsChecked({ id: -1, error: text });
    };
  }
  return worker;
}

// Mods: Slipstream .ftl / .zip files, applied in list order. Each is checked by tools/mods.py in the
// worker when added (Hyperspace and Lua mods are refused there, with the reason).
const mods = [];  // {file, state: "checking" | "ok" | "bad", label, problems, notes}
let modCheckId = 0;
const modChecks = new Map();  // id -> entries waiting for that check

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function renderMods() {
  const ol = $("modlist");
  ol.textContent = "";
  mods.forEach((m, i) => {
    const li = el("li");
    li.append(el("span", "name", m.label || m.file.name), " ");
    if (m.state === "checking") li.append(el("span", "note", "checking..."));
    else if (m.state === "ok") li.append(el("span", "ok", "supported"));
    else li.append(el("span", "bad", "not supported: " + m.problems.join("; ")));
    const btn = (label, title, fn, off) => {
      const b = el("button", "small", label);
      b.type = "button";
      b.title = title;
      b.disabled = off || busy;
      b.addEventListener("click", () => { fn(); renderMods(); refresh(); });
      li.append(b);
    };
    btn("↑", "Load earlier", () => mods.splice(i - 1, 0, mods.splice(i, 1)[0]), i === 0);
    btn("↓", "Load later", () => mods.splice(i + 1, 0, mods.splice(i, 1)[0]), i === mods.length - 1);
    btn("✕", "Remove", () => mods.splice(i, 1));
    for (const n of m.notes || []) li.append(el("div", "note", n));
    ol.append(li);
  });
}

function onModsChecked(m) {
  const batch = m.id >= 0 ? modChecks.get(m.id) : [...modChecks.values()].flat();
  if (m.id >= 0) modChecks.delete(m.id);
  else modChecks.clear();
  (batch || []).forEach((entry, i) => {
    const r = m.results && m.results[i];
    if (r) Object.assign(entry, { state: r.supported ? "ok" : "bad", label: r.label, problems: r.problems,
      notes: r.notes });
    else Object.assign(entry, { state: "bad", problems: [`couldn't be checked (${m.error || "no answer"})`] });
  });
  renderMods();
  refresh();
}

$("mods").addEventListener("change", (e) => {
  const added = [];
  for (const f of e.target.files) {
    if (mods.some((m) => m.file.name === f.name)) continue;  // same name: the same mod picked twice
    const entry = { file: f, state: "checking", problems: [], notes: [] };
    mods.push(entry);
    added.push(entry);
  }
  e.target.value = "";
  renderMods();
  refresh();
  if (!added.length) return;
  const id = ++modCheckId;
  modChecks.set(id, added);
  getWorker().postMessage({ cmd: "checkMods", id, mods: added.map((m) => m.file) });
});

// XMB art the EBOOT gets when these can be fetched (Steam store header for the icon, the FTL wiki's
// title art for the background); otherwise the converter uses the title screen from ftl.dat.
const XMB_ART = {
  // This exact version: the plain header.jpg now carries a "Now in 9 languages!" banner.
  icon: "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/212680/f21426ac9ad51338fa33becce88984758e07c38b/header.jpg?t=1748969356",
  background: "https://static.wikia.nocookie.net/ftl/images/c/c6/FTL.png/revision/latest?path-prefix=ru",
};

// Icon crop: the Steam banner keeps its right side (the logo); own pictures are centred.
const STEAM_ICON_ANCHOR = 1.0;

async function fetchBlob(url) {
  try {
    const ctl = new AbortController();
    const timer = setTimeout(() => ctl.abort(), 15000);
    const r = await fetch(url, { mode: "cors", signal: ctl.signal });
    clearTimeout(timer);
    return r.ok ? await r.blob() : null;
  } catch (_) {
    return null;
  }
}

// Crops an image to the w:h aspect at its own resolution (anchorX: share of the spare width cut on the
// left, height centred) and re-encodes it as PNG, so Pillow needn't decode JPEG / WebP; the converter
// scales it to the XMB size. Draws the scaled result into `canvas` as the preview. null if unreadable.
async function cropPng(blob, w, h, anchorX, canvas) {
  const bm = await createImageBitmap(blob);
  let sx = 0, sy = 0, sw = bm.width, sh = bm.height;
  if (sw / sh > w / h) {
    sw = Math.round(sh * w / h);
    sx = Math.round((bm.width - sw) * anchorX);
  } else {
    sh = Math.round(sw * h / w);
    sy = Math.floor((bm.height - sh) / 2);
  }
  const c = new OffscreenCanvas(sw, sh);
  c.getContext("2d").drawImage(bm, sx, sy, sw, sh, 0, 0, sw, sh);
  const g = canvas.getContext("2d");
  g.imageSmoothingQuality = "high";
  g.clearRect(0, 0, canvas.width, canvas.height);
  g.drawImage(c, 0, 0, canvas.width, canvas.height);
  return await c.convertToBlob({ type: "image/png" });
}

function placeholder(canvas, text) {
  const g = canvas.getContext("2d");
  g.fillStyle = "#000";
  g.fillRect(0, 0, canvas.width, canvas.height);
  g.fillStyle = "#9aa0aa";
  g.font = "12px system-ui, sans-serif";
  g.textAlign = "center";
  g.fillText(text, canvas.width / 2, canvas.height / 2 + 4);
}

// The pictures the EBOOT gets: PNG blobs, or null for "cut from the title screen in ftl.dat".
const art = { icon: null, background: null };
const fetched = { icon: null, background: null };  // the store / wiki originals, for "Back to default"

async function showDefaults() {
  const parts = [["icon", $("icon0"), 144, 80, STEAM_ICON_ANCHOR], ["background", $("pic1"), 480, 272, 0.5]];
  const missed = [];
  for (const [key, canvas, w, h, anchor] of parts) {
    art[key] = null;
    if (fetched[key]) art[key] = await cropPng(fetched[key], w, h, anchor, canvas).catch(() => null);
    if (!art[key]) {
      placeholder(canvas, "from your title screen");
      missed.push(key);
    }
  }
  $("artnote").textContent = missed.length
    ? `The ${missed.join(" and the ")} couldn't be fetched, so ${missed.length > 1 ? "they" : "it"} will be cut ` +
      "from your game's title screen."
    : "";
}

placeholder($("icon0"), "fetching...");
placeholder($("pic1"), "fetching...");
Promise.all([fetchBlob(XMB_ART.icon), fetchBlob(XMB_ART.background)]).then(([i, b]) => {
  fetched.icon = i;
  fetched.background = b;
  return showDefaults();
});
$("myicon").addEventListener("change", async (e) => {
  const f = e.target.files[0];
  if (f) art.icon = await cropPng(f, 144, 80, 0.5, $("icon0")).catch(() => art.icon);
});
$("mypic").addEventListener("change", async (e) => {
  const f = e.target.files[0];
  if (f) art.background = await cropPng(f, 480, 272, 0.5, $("pic1")).catch(() => art.background);
});
$("artreset").addEventListener("click", () => {
  $("myicon").value = "";
  $("mypic").value = "";
  showDefaults();
});

// Quick sanity checks before spending minutes on a conversion.
async function checkInputs(d, e, eb) {
  const magic = new Uint8Array(await d.slice(0, 4).arrayBuffer());
  if (String.fromCharCode(...magic) !== "PKG\n") {
    return `"${d.name}" is not FTL's ftl.dat (FTL 1.6.x is needed; older versions stored data differently).`;
  }
  if (e.size < 1 << 20) return `"${e.name}" is too small to be the game executable.`;
  if (eb) {
    const m = new Uint8Array(await eb.slice(0, 4).arrayBuffer());
    if (m[0] !== 0 || String.fromCharCode(m[1], m[2], m[3]) !== "PBP") return `"${eb.name}" is not an EBOOT.PBP.`;
  }
  return null;
}

// Progress lines from tools/convert.py: "  images 250/3100", "  audio 25/170".
const PHASES = { images: [0.02, 0.6], audio: [0.6, 0.97] };
function onLog(text) {
  log.textContent += text + "\n";
  const m = /^\s*(images|audio) (\d+)\/(\d+)/.exec(text);
  if (m) {
    const [a, b] = PHASES[m[1]];
    bar.value = a + (b - a) * (+m[2] / +m[3]);
    setStatus(`Converting ${m[1]}: ${m[2]} / ${m[3]}`);
  }
}

// The latest release's EBOOT.PBP, copied next to this page by the Pages deploy (eboot.json: {tag}).
// Used when none is picked; without it the page still makes the PAK.
async function fetchReleaseEboot() {
  try {
    const r = await fetch("EBOOT.PBP", { cache: "no-cache" });
    if (!r.ok) return null;
    const b = await r.blob();
    const head = new Uint8Array(await b.slice(0, 4).arrayBuffer());
    if (head[0] !== 0 || String.fromCharCode(head[1], head[2], head[3]) !== "PBP") return null;
    return new File([b], "EBOOT.PBP");
  } catch (_) {
    return null;
  }
}
fetch("eboot.json", { cache: "no-cache" }).then((r) => r.ok ? r.json() : null).then((j) => {
  if (j && j.tag) $("ebootver").textContent = ` (${j.tag})`;
}).catch(() => {});

go.addEventListener("click", async () => {
  const d = dat.files[0], e = exe.files[0];
  let eb = $("eboot").files[0] || null;
  const problem = await checkInputs(d, e, eb);
  if (problem) {
    setStatus(problem, "err");
    return;
  }
  busy = true;
  refresh();
  setStatus("Starting...");
  urls.forEach(URL.revokeObjectURL);
  urls = [];
  $("result").hidden = true;
  log.textContent = "";
  bar.hidden = false;
  bar.value = 0;
  const t0 = performance.now();
  renderMods();  // reorder / remove buttons off while converting
  job = (m) => {
    if (m.type === "log") onLog(m.text);
    else if (m.type === "stage") setStatus(m.text);
    else if (m.type === "error") finish(`Failed: ${m.text}`, "err");
    else if (m.type === "done") onDone(m, d, e);
  };
  async function onDone(m, d, e) {
    {
      const secs = Math.round((performance.now() - t0) / 1000);
      if (m.pak) {
        const u = URL.createObjectURL(m.pak);
        urls.push(u);
        $("dl").href = u;
        $("dl").textContent = `Download FTLPSP.PAK (${(m.pak.size / 1048576).toFixed(1)} MB)`;
        $("result").hidden = false;
      }
      $("dleboot").hidden = !m.eboot;
      if (m.eboot) {
        const u = URL.createObjectURL(m.eboot);
        urls.push(u);
        $("dleboot").href = u;
      }
      if (m.report) {
        const u = URL.createObjectURL(m.report);
        urls.push(u);
        $("dlrep").href = u;
      }
      $("dlrep").hidden = !m.report;
      $("dlzip").hidden = true;
      if (m.pak) {
        // Everything for the memory stick in one download: PSP/GAME/FTLPSP/ with the EBOOT (if one was
        // picked), the PAK and the very game executable the PAK was made from, under its own name.
        setStatus("Packing the zip...");
        try {
          const dir = "PSP/GAME/FTLPSP/";
          const files = [];
          if (m.eboot) files.push({ name: dir + "EBOOT.PBP", data: m.eboot });
          files.push({ name: dir + "FTLPSP.PAK", data: m.pak }, { name: dir + e.name, data: e });
          const zip = await makeZip(files);
          const u = URL.createObjectURL(zip);
          urls.push(u);
          $("dlzip").href = u;
          $("dlzip").textContent = `Download FTLPSP.zip (${(zip.size / 1048576).toFixed(1)} MB)`;
          $("dlzip").hidden = false;
        } catch (err) {
          onLog(`zip: ${err && err.message || err}`);
        }
      }
      if (m.rc === 0) finish(`Done in ${secs} s.`, "ok");
      else if (m.pak) finish(`Done in ${secs} s, with errors (see the log). The PAK may be incomplete.`, "warn");
      else finish("Conversion failed, see the log.", "err");
      bar.value = 1;
    }
  }
  if (!eb) {
    setStatus("Fetching the latest EBOOT.PBP...");
    eb = await fetchReleaseEboot();
    if (!eb) onLog("No release EBOOT.PBP on this site: making the PAK only.");
  }
  getWorker().postMessage({ cmd: "convert", dat: d, exe: e, eboot: eb, art: { ...art }, rate: +$("rate").value,
    music: $("music").checked, xmbMusic: $("xmbmusic").checked, mods: mods.map((m) => m.file) });
});

function finish(text, cls) {
  setStatus(text, cls);
  if (cls === "err") {
    bar.hidden = true;
    // A crashed Python (e.g. out of memory) can't be reused: start a fresh worker next time.
    if (worker) worker.terminate();
    worker = null;
  }
  job = null;
  busy = false;
  renderMods();
  refresh();
}
