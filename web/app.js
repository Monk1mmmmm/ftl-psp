// Page logic: file pickers, runs the converter worker, offers the PAK for download.
const $ = (id) => document.getElementById(id);
const dat = $("dat"), exe = $("exe"), go = $("go"), status = $("status"), bar = $("bar"), log = $("log");
let worker = null, busy = false, urls = [];

function setStatus(text, cls) {
  status.textContent = text;
  status.className = "status" + (cls ? " " + cls : "");
}

function refresh() {
  go.disabled = busy || !dat.files.length || !exe.files.length;
}
dat.addEventListener("change", refresh);
exe.addEventListener("change", refresh);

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

go.addEventListener("click", async () => {
  const d = dat.files[0], e = exe.files[0], eb = $("eboot").files[0] || null;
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
  worker = worker || new Worker("worker.js", { type: "module" });
  worker.onmessage = (ev) => {
    const m = ev.data;
    if (m.type === "log") onLog(m.text);
    else if (m.type === "stage") setStatus(m.text);
    else if (m.type === "error") finish(`Failed: ${m.text}`, "err");
    else if (m.type === "done") {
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
      if (m.rc === 0) finish(`Done in ${secs} s.`, "ok");
      else if (m.pak) finish(`Done in ${secs} s, with errors (see the log). The PAK may be incomplete.`, "warn");
      else finish("Conversion failed, see the log.", "err");
      bar.value = 1;
    }
  };
  worker.onerror = (ev) => finish(`Worker error: ${ev.message || ev}`, "err");
  worker.postMessage({ cmd: "convert", dat: d, exe: e, eboot: eb, rate: +$("rate").value, music: $("music").checked });
});

function finish(text, cls) {
  setStatus(text, cls);
  if (cls === "err") {
    bar.hidden = true;
    // A crashed Python (e.g. out of memory) can't be reused: start a fresh worker next time.
    if (worker) worker.terminate();
    worker = null;
  }
  busy = false;
  refresh();
}
