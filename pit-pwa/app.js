// ============================================================================
// KV-40 Pit Monitor PWA (純粋解析・横スクロール同期グラフ・地図スクラブ・格納式遠隔OTA)
// ============================================================================

const CSV_COLS = [
  "rx_ms", "run_id", "vehicle", "ts", "vb", "ib", "vm", "im", "duty", "pwr",
  "wh", "ah", "soc", "spd", "dist", "tf", "flt", "lat", "lon", "gspd",
  "sat", "ax", "ay", "az", "thr", "mode",
];

// システム効率 η_sys 算出用 (Leafbike 14" 48V 1000W 実測定数)
const SYS_EFF_KT = 0.53844;
const SYS_EFF_WHEEL_M = 1.115;
const SYS_EFF_IRON_C1 = 2.008;
const SYS_EFF_IRON_C2 = 0.0395;

let rpackOhm = parseFloat(localStorage.getItem("kv40_rpack_ohm") || "1.30");
if (!Number.isFinite(rpackOhm) || rpackOhm < 0.05 || rpackOhm > 10) rpackOhm = 1.30;
const rpackInputEl = document.getElementById("rpackInput");
if (rpackInputEl) {
  rpackInputEl.value = rpackOhm.toFixed(2);
  rpackInputEl.addEventListener("change", () => {
    const v = parseFloat(rpackInputEl.value);
    if (Number.isFinite(v) && v >= 0.05 && v <= 10) {
      rpackOhm = v;
      localStorage.setItem("kv40_rpack_ohm", rpackOhm.toFixed(2));
      recomputeDerivedSeries();
      renderCharts();
      refreshActiveDisplay();
    } else {
      rpackInputEl.value = rpackOhm.toFixed(2);
    }
  });
}

function calcSystemEfficiency(f) {
  const spd = Number(f.spd || 0);
  const im = Math.abs(Number(f.im || 0));
  const ib = Number(f.ib || 0);
  const vb = Number(f.vb || 0);
  const omega = (2 * Math.PI * (spd / 3.6)) / SYS_EFF_WHEEL_M;
  const vRef = omega * (SYS_EFF_WHEEL_M / (2 * Math.PI));
  const pMech = Math.max(0, SYS_EFF_KT * im * omega - (SYS_EFF_IRON_C1 * vRef + SYS_EFF_IRON_C2 * vRef * vRef));
  if (ib >= 1.5 && im > 0.2 && vb >= 5.0 && vRef >= 0.3) {
    const pEsc = vb * ib;
    const pChem = (vb + ib * rpackOhm) * ib;
    return {
      pMech,
      emEff: pEsc > 1 ? Math.min(99.9, Math.max(0, (100 * pMech) / pEsc)) : null,
      sysEff: pChem > 1 ? Math.min(99.9, Math.max(0, (100 * pMech) / pChem)) : null,
    };
  }
  return { pMech, emEff: null, sysEff: null };
}

// --- 三菱 CP30-BA 5A (CURVE M) 超過バケツ解析モデル ---
let pitBrkCfg = { holdA: 5.0, tauS: 20.0, trip: 760.0 };
try {
  const saved = JSON.parse(localStorage.getItem("kv40_pit_brk") || "null");
  if (saved && typeof saved === "object") {
    pitBrkCfg = {
      holdA: Math.max(2, Math.min(15, Number(saved.holdA) || 5.0)),
      tauS: Math.max(3, Math.min(180, Number(saved.tauS) || 20.0)),
      trip: Math.max(50, Math.min(5000, Number(saved.trip) || 760.0)),
    };
  }
} catch {}

let pitBrkLearnCache = null;

function stepBreakerTheta(theta, iBat, dtSec, holdA = pitBrkCfg.holdA, tauS = pitBrkCfg.tauS, trip = pitBrkCfg.trip) {
  const dt = Math.max(0.02, Math.min(2.0, Number(dtSec) || 0.22));
  const ib = Math.max(0, Number(iBat) || 0);
  let next = Number(theta) || 0;
  if (ib > holdA) next += (ib * ib - holdA * holdA) * dt;
  else {
    const cool = Math.max(0, 1 - (ib / holdA) * (ib / holdA));
    next *= Math.exp((-dt * cool) / Math.max(2, tauS));
  }
  return Math.max(0, Math.min(trip * 1.5, next));
}

function renderPitBrkPreview() {
  const { holdA, tauS, trip } = pitBrkCfg;
  const items = [6, 8, 12, 15, 20].map((I) => {
    const den = I * I - holdA * holdA;
    return den > 0.1 ? `${I}A:${(trip / den).toFixed(1)}s` : `${I}A:∞`;
  });
  const sumEl = document.getElementById("pitBrkSummary");
  if (sumEl) sumEl.textContent = `モデル基準: I_hold=${holdA.toFixed(1)}A / τ=${Math.round(tauS)}s / θ_trip=${Math.round(trip)} A²s`;
  const preEl = document.getElementById("pitBrkPreview");
  if (preEl) preEl.textContent = `冷間遮断目安: ${items.join(" | ")}`;
  const refEl = document.getElementById("cBrkRef");
  if (refEl) refEl.textContent = String(Math.round(trip));
}

function copyBreakerCoefficients() {
  const txt = `I_hold=${pitBrkCfg.holdA.toFixed(1)}A, tau=${Math.round(pitBrkCfg.tauS)}s, theta_trip=${Math.round(pitBrkCfg.trip)}A2s, R_pack=${rpackOhm.toFixed(2)}Ohm`;
  if (navigator.clipboard) {
    navigator.clipboard.writeText(txt).then(() => {
      const st = document.getElementById("pitBrkStatus");
      if (st) { st.style.color = "var(--ok)"; st.textContent = `コピーしました: ${txt}`; }
    }).catch(() => prompt("以下の係数をコピーしてください:", txt));
  } else {
    prompt("以下の係数をコピーしてください:", txt);
  }
}

function parseCsvToRows(txt) {
  const lines = String(txt || "").trim().split(/\r?\n/);
  if (lines.length < 2) return [];
  const hdr = lines[0].split(",").map((s) => s.trim());
  const idx = {};
  CSV_COLS.forEach((c) => { idx[c] = hdr.indexOf(c); });
  if (idx.ts < 0 || idx.vb < 0 || idx.ib < 0) return [];
  const out = [];
  for (let i = 1; i < lines.length; i++) {
    const c = lines[i].split(",");
    if (c.length < 6) continue;
    const f = {};
    for (const k of CSV_COLS) {
      if (idx[k] < 0 || idx[k] >= c.length) continue;
      if (k === "run_id" || k === "vehicle") f[k] = c[idx[k]];
      else f[k] = parseFloat(c[idx[k]]) || 0;
    }
    out.push(f);
  }
  return out;
}

function extractBreakerTripsFromRuns(runs) {
  const trips = [];
  const rSamples = [];
  runs.forEach((run, rIdx) => {
    const rows = run.rows || [];
    let inTrip = false;
    for (let i = 1; i < rows.length; i++) {
      const prev = rows[i - 1], cur = rows[i];
      const di = (Number(cur.ib) || 0) - (Number(prev.ib) || 0);
      const dv = (Number(prev.vb) || 0) - (Number(cur.vb) || 0);
      if (Math.abs(di) >= 2.5 && cur.vb > 20 && prev.vb > 20 && (Number(cur.duty) || 0) < 0.9) {
        const r = dv / di;
        if (r > 0.2 && r < 5.0) rSamples.push(r);
      }
      if (i >= 2 && i < rows.length - 1) {
        const r0 = rows[i], r1 = rows[i + 1];
        const op0 = r0.ib <= 0.5 && r0.vb < 33 && (r0.duty >= 0.85 || r0.vb < 12);
        const op1 = r1.ib <= 0.5 && r1.vb < 33 && (r1.duty >= 0.85 || r1.vb < 12);
        if (op0 && op1 && !inTrip) {
          let pmax = 0;
          for (let j = Math.max(0, i - 6); j < i; j++) pmax = Math.max(pmax, Number(rows[j].ib) || 0);
          if (pmax >= 4.0) {
            trips.push({
              id: `${rIdx}:${i}`, rIdx, idx: i, runName: run.name,
              tsSec: (Number(r0.ts) || 0) / 1000, peakIb: pmax, enabled: true,
            });
            inTrip = true;
          }
        } else if (r0.vb > 38) {
          inTrip = false;
        }
      }
    }
  });
  let rMed = null;
  if (rSamples.length) {
    rSamples.sort((a, b) => a - b);
    rMed = rSamples[Math.floor(rSamples.length / 2)];
  }
  return { trips, rMed, rCount: rSamples.length };
}

function fitPitBreakerCache() {
  if (!pitBrkLearnCache) return;
  const { runs, trips, rMed } = pitBrkLearnCache;
  const hold = pitBrkCfg.holdA;
  const activeTrips = trips.filter((t) => t.enabled);
  const stEl = document.getElementById("pitBrkStatus");

  if (rMed !== null && Number.isFinite(rMed)) {
    rpackOhm = Number(rMed.toFixed(2));
    localStorage.setItem("kv40_rpack_ohm", rpackOhm.toFixed(2));
    if (rpackInputEl) rpackInputEl.value = rpackOhm.toFixed(2);
  }
  if (activeTrips.length === 0) {
    if (stEl) {
      stEl.style.color = "var(--warn)";
      stEl.textContent = `有効な遮断イベント0件 (${runs.length}ラン解析 / 推定R_pack=${rMed ? rMed.toFixed(2) + "Ω" : "--"})`;
    }
    return;
  }

  const evalTau = (tau) => {
    const vals = [];
    let maxSurv = 0;
    runs.forEach((run, rIdx) => {
      const tset = new Set(activeTrips.filter((t) => t.rIdx === rIdx).map((t) => t.idx));
      let th = 0, cool = false;
      const rows = run.rows;
      for (let i = 0; i < rows.length; i++) {
        const r = rows[i];
        let dt = i > 0 ? ((Number(r.ts) || 0) - (Number(rows[i - 1].ts) || 0)) / 1000 : 0.22;
        if (dt <= 0 || dt > 10) {
          if (dt > 10) th *= Math.exp(-dt / tau);
          dt = 0.22;
        }
        const ib = Math.max(0, Number(r.ib) || 0);
        if (ib > hold) th += (ib * ib - hold * hold) * dt;
        else th *= Math.exp((-dt * Math.max(0, 1 - (ib / hold) * (ib / hold))) / tau);

        if (tset.has(i + 1)) { vals.push(th); cool = true; }
        else if (tset.has(i)) { cool = true; }
        else {
          if (cool && r.vb > 38 && ib > 0.5) cool = false;
          if (!cool) {
            let near = false;
            tset.forEach((ti) => { if (ti - i > 0 && ti - i <= 7) near = true; });
            if (!near && th > maxSurv) maxSurv = th;
          }
        }
      }
    });
    const mean = vals.reduce((a, b) => a + b, 0) / vals.length;
    const std = Math.sqrt(vals.reduce((a, b) => a + (b - mean) * (b - mean), 0) / vals.length);
    const cv = mean > 0 ? (std / mean) * 100 : 999;
    const mn = Math.min(...vals);
    const gap = mn > 0 ? ((mn - maxSurv) / mn) * 100 : -99;
    return { tau, mean, cv, mn, maxSurv, gap };
  };

  let best = null;
  if (activeTrips.length >= 2) {
    for (let tau = 5; tau <= 80; tau++) {
      const res = evalTau(tau);
      const score = res.cv - (res.gap > 0 ? Math.min(20, res.gap) * 0.15 : res.gap * 0.8);
      if (!best || score < best.score) best = { ...res, score };
    }
  } else {
    best = evalTau(pitBrkCfg.tauS);
  }

  pitBrkCfg.tauS = Math.round(best.tau);
  pitBrkCfg.trip = Math.round(best.mean);
  localStorage.setItem("kv40_pit_brk", JSON.stringify(pitBrkCfg));
  renderPitBrkPreview();
  recomputeDerivedSeries();
  renderCharts();
  refreshActiveDisplay();
  if (stEl) {
    stEl.style.color = "var(--ok)";
    stEl.textContent = `同定完了 (${runs.length}ラン / 遮断${activeTrips.length}件): τ=${best.tau}s, θ_trip=${Math.round(best.mean)} (CV ${best.cv.toFixed(1)}%, 生存最大 ${Math.round(best.maxSurv)}, 分離 ${best.gap.toFixed(1)}%)${rMed ? ` | R_pack=${rMed.toFixed(2)}Ω` : ""}`;
  }
}

function renderPitBrkTripChips() {
  const box = document.getElementById("pitBrkTrips");
  if (!box || !pitBrkLearnCache) return;
  const trips = pitBrkLearnCache.trips || [];
  if (!trips.length) { box.innerHTML = ""; return; }
  box.innerHTML = trips.map((t, i) => `
    <label class="brk-chip" title="チェックを外すとこのイベントを学習から除外">
      <input type="checkbox" ${t.enabled ? "checked" : ""} onchange="togglePitBrkTrip(${i}, this.checked)">
      <span onclick="event.preventDefault();jumpToFrameIdx(${t.idx})">${escHtml(t.runName)} @${t.tsSec.toFixed(0)}s (${t.peakIb.toFixed(1)}A)</span>
    </label>
  `).join("");
}

function togglePitBrkTrip(idx, checked) {
  if (!pitBrkLearnCache?.trips?.[idx]) return;
  pitBrkLearnCache.trips[idx].enabled = Boolean(checked);
  fitPitBreakerCache();
}

async function runPitBreakerLearn(scope) {
  const stEl = document.getElementById("pitBrkStatus");
  if (stEl) { stEl.style.color = "var(--warn)"; stEl.textContent = "走行データを解析中..."; }
  const runs = [];
  if (scope === "current") {
    if (viewFrames.length >= 10) runs.push({ name: activeRunLabel || "表示中ラン", rows: viewFrames });
  } else {
    const base = urlInput.value.trim().replace(/\/+$/, "");
    let cloudList = lastCloudRuns || [];
    if (base && !cloudList.length) {
      try {
        const r = await fetch(base + "/api/runs");
        if (r.ok) cloudList = (await r.json()).runs || [];
      } catch {}
    }
    const seen = new Set();
    for (const c of cloudList) {
      seen.add(c.run_id);
      try {
        const r = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(c.run_id)}`);
        if (r.ok) {
          const rows = parseCsvToRows(await r.text());
          if (rows.length >= 10) runs.push({ name: c.run_id, rows });
        }
      } catch {}
    }
    const localRuns = await listLocalRuns();
    for (const lr of localRuns) {
      if (seen.has(lr.run_id)) continue;
      const rows = await readLocalFrames(lr.run_id);
      if (rows.length >= 10) runs.push({ name: lr.run_id, rows });
    }
  }
  if (!runs.length) {
    if (stEl) { stEl.style.color = "var(--err)"; stEl.textContent = "解析対象の走行データがありません"; }
    return;
  }
  const { trips, rMed } = extractBreakerTripsFromRuns(runs);
  pitBrkLearnCache = { runs, trips, rMed };
  renderPitBrkTripChips();
  fitPitBreakerCache();
}

async function runPitBreakerLearnCsv(files) {
  if (!files || !files.length) return;
  const stEl = document.getElementById("pitBrkStatus");
  if (stEl) { stEl.style.color = "var(--warn)"; stEl.textContent = "CSV解析中..."; }
  const runs = [];
  for (const f of files) {
    const rows = parseCsvToRows(await f.text());
    if (rows.length >= 10) runs.push({ name: f.name.replace(/\.csv$/i, ""), rows });
  }
  const { trips, rMed } = extractBreakerTripsFromRuns(runs);
  pitBrkLearnCache = { runs, trips, rMed };
  renderPitBrkTripChips();
  fitPitBreakerCache();
}

renderPitBrkPreview();

// ============================================================================
// URLハッシュ (#worker=...&key=...) 共有リンク取込 & モーダル操作
// ============================================================================
(function applyShareLinkParams() {
  const hash = location.hash ? location.hash.slice(1) : "";
  const search = location.search ? location.search.slice(1) : "";
  const params = new URLSearchParams(hash || search);
  const w = (params.get("worker") || "").trim().replace(/\/+$/, "");
  const k = (params.get("key") || "").trim();
  let consumed = false;
  if (w && /^https?:\/\//i.test(w)) { localStorage.setItem("kv40_worker_url", w); consumed = true; }
  if (k) { localStorage.setItem("kv40_ingest_key", k); consumed = true; }
  if (consumed && history.replaceState) history.replaceState(null, "", location.pathname);
})();

const urlInput = document.getElementById("workerUrl");
let savedWorkerUrl = localStorage.getItem("kv40_worker_url") || "";
if (location.protocol === "https:" && /^http:\/\/(localhost|127\.0\.0\.1)/i.test(savedWorkerUrl)) {
  savedWorkerUrl = "";
  localStorage.setItem("kv40_worker_url", "");
}
if (urlInput) urlInput.value = savedWorkerUrl;

function openModal(id) {
  const el = document.getElementById(id);
  if (!el) return;
  el.classList.add("open");
  if (id === "otaModal") { fetchCloudDevices(); fetchGithubReleases(); }
  else if (id === "connModal") { updateDeviceUiLinks(); fetchCloudDevices(); }
}
function closeModal(id) {
  const el = document.getElementById(id);
  if (el) el.classList.remove("open");
}
function switchSubTab(id) {
  document.querySelectorAll(".sub-tabs button").forEach((b) => b.classList.toggle("active", b.dataset.sub === id));
  document.querySelectorAll(".sub-pane").forEach((p) => p.classList.toggle("active", p.id === "sub-" + id));
}
function escHtml(s) {
  return String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}

// --- 分かりやすい日時先頭ファイル名生成 ---
function formatStamp(ms) {
  const d = ms > 0 ? new Date(ms) : new Date();
  const pad = (n) => String(n).padStart(2, "0");
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}_${pad(d.getHours())}${pad(d.getMinutes())}`;
}
function formatShortDateTime(ms) {
  if (!ms) return "--/-- --:--";
  const d = new Date(ms);
  const pad = (n) => String(n).padStart(2, "0");
  return `${pad(d.getMonth() + 1)}/${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
}
function formatRunFileName(runId, startMs, memo = "", vehicle = "") {
  const stamp = formatStamp(startMs);
  const cleanMemo = String(memo || "").trim().replace(/[\\/:*?"<>|\s]+/g, "_").slice(0, 32);
  let idPart = String(runId || "").trim();
  if (vehicle && idPart.startsWith(vehicle + "-")) {
    idPart = `${vehicle}_${idPart.slice(vehicle.length + 1)}`;
  } else if (!idPart) {
    idPart = vehicle || "KV40";
  }
  idPart = idPart.replace(/[^a-zA-Z0-9._-]/g, "_");
  return cleanMemo ? `${stamp}_${idPart}_${cleanMemo}.csv` : `${stamp}_${idPart}.csv`;
}

// ============================================================================
// 状態変数・機体一覧・格納式遠隔OTA
// ============================================================================
const MAX_ALL_FRAMES = 18000;
let ws = null, wsReconnectTimer = null, wsPingTimer = null, wsManualClose = false, wsHadError = false;
let cloudDevices = [], cachedReleases = [], lastCloudRuns = [];
let selectedVehicle = localStorage.getItem("kv40_selected_vehicle") || "";
let otaTargetMac = "";
let cloudPersistMode = "auto";
let refreshRunsInFlight = false;
const knownRuns = new Set();

// 表示中データセット（ライブ蓄積 または 選択した過去ラン全区間）
let liveFrames = [];
let viewMode = "live"; // "live" | "run" | "csv"
let activeRunId = "";
let activeRunLabel = "LIVE";
let viewFrames = [];
let derived = [];      // { tSec, sysEff, emEff, pMech, brkTheta, brkPct }
let viewTrips = [];    // [{ idx, tsSec, peakIb }]
let viewEvents = [];   // [{ idx, tStr, level, code, detail }]
let scrubIdx = -1;     // -1 = 最新 / 0..viewFrames.length-1 = スクラブ固定
let lapMarks = [];
let lapStartMs = null;

function setOtaStatus(msg, color = "") {
  const el = document.getElementById("otaRemoteStatus");
  if (!el) return;
  el.textContent = msg;
  el.style.color = color || "var(--muted)";
}
function toggleOtaAdvanced() {
  const adv = document.getElementById("otaAdvanced");
  const btn = document.getElementById("btnOtaAdv");
  if (!adv) return;
  const open = adv.style.display === "none";
  adv.style.display = open ? "flex" : "none";
  if (btn) btn.textContent = open ? "詳細 ▴" : "詳細 ▾";
  if (open && !cachedReleases.length) fetchGithubReleases();
}
function onSelectOtaRelease(url) {
  const inp = document.getElementById("otaBinUrl");
  if (inp && url) inp.value = url;
}
function selectOtaDevice(mac) {
  otaTargetMac = String(mac || "").toUpperCase();
  renderOtaDevices();
}
function resolveOtaTargetDevice() {
  if (otaTargetMac) {
    const found = cloudDevices.find((d) => String(d.mac || "").toUpperCase() === otaTargetMac);
    if (found) return found;
  }
  const online = cloudDevices.find((d) => d.online && d.mac);
  return online || cloudDevices[0] || null;
}
function renderVehicleFilter() {
  const sel = document.getElementById("vehicleFilter");
  if (!sel) return;
  const vehs = new Set();
  cloudDevices.forEach((d) => { if (d.vehicle) vehs.add(d.vehicle); });
  lastCloudRuns.forEach((r) => { if (r.vehicle) vehs.add(r.vehicle); });
  if (selectedVehicle) vehs.add(selectedVehicle);
  sel.innerHTML = `<option value="">全機体</option>`;
  for (const v of [...vehs].sort()) {
    const o = document.createElement("option");
    o.value = v; o.textContent = v;
    if (v === selectedVehicle) o.selected = true;
    sel.appendChild(o);
  }
}
function normalizeDeviceHost(raw) {
  return String(raw || "").trim().replace(/^https?:\/\//i, "").replace(/\/.*$/, "").trim();
}
function resolveActiveDeviceHost() {
  if (selectedVehicle) {
    const matched = cloudDevices.find((d) => d.online && d.ip && String(d.vehicle || "") === selectedVehicle)
      || cloudDevices.find((d) => d.ip && String(d.vehicle || "") === selectedVehicle);
    if (matched?.ip) return normalizeDeviceHost(matched.ip);
  }
  const active = resolveOtaTargetDevice();
  if (active?.online && active?.ip) return normalizeDeviceHost(active.ip);
  const onlineIp = cloudDevices.find((d) => d.online && d.ip);
  if (onlineIp?.ip) return normalizeDeviceHost(onlineIp.ip);
  if (active?.ip) return normalizeDeviceHost(active.ip);
  const anyIp = cloudDevices.find((d) => d.ip);
  if (anyIp?.ip) return normalizeDeviceHost(anyIp.ip);
  return normalizeDeviceHost(localStorage.getItem("kv40_rider_ip") || "");
}
function updateDeviceUiLinks() {
  const host = resolveActiveDeviceHost();
  const riderHref = host ? `http://${host}/rider` : "http://192.168.4.1/";
  const devHref = host ? `http://${host}/dev` : "http://kv40.local/dev";
  const rEl = document.getElementById("hdrRiderLink");
  const dEl = document.getElementById("hdrDevLink");
  if (rEl) { rEl.href = riderHref; rEl.title = `ライダーPWAを開く (${riderHref})`; }
  if (dEl) { dEl.href = devHref; dEl.title = `開発PWAを開く (${devHref})`; }
  const hostInp = document.getElementById("manualDeviceHost");
  if (hostInp && !hostInp.value.trim()) {
    const saved = normalizeDeviceHost(localStorage.getItem("kv40_rider_ip") || "");
    if (saved) hostInp.value = saved;
    else if (host) hostInp.placeholder = `例: ${host}`;
  }
  const connLinks = document.getElementById("connDeviceLinks");
  if (connLinks) {
    const withIp = cloudDevices.filter((d) => d.ip);
    if (!withIp.length) {
      connLinks.innerHTML = `<span class="mono" style="font-size:11px;color:var(--muted);">オンライン機体のLAN IPは自動検出時にここへ表示されます</span>`;
    } else {
      connLinks.innerHTML = withIp.map((d) => {
        const ip = normalizeDeviceHost(d.ip);
        const name = escHtml(d.vehicle || "KV40");
        const st = d.online ? "ONLINE" : `${d.age_sec ?? 0}s前`;
        return `<span class="mono" style="font-size:11px;color:var(--muted);align-self:center;">${name} (${escHtml(ip)} / ${st}):</span>`
          + `<a class="rider" href="http://${escHtml(ip)}/rider" target="_blank" rel="noopener">ライダーUI</a>`
          + `<a href="http://${escHtml(ip)}/dev" target="_blank" rel="noopener">開発UI</a>`;
      }).join("");
    }
  }
}
function openManualDeviceUi(path) {
  const inp = document.getElementById("manualDeviceHost");
  const host = normalizeDeviceHost(inp?.value || localStorage.getItem("kv40_rider_ip") || "");
  if (!host) { alert("機体のIPアドレスまたはホスト名を入力してください（例: 192.168.1.50 または kv40.local）"); return; }
  localStorage.setItem("kv40_rider_ip", host);
  if (inp) inp.value = host;
  updateDeviceUiLinks();
  window.open(`http://${host}${path}`, "_blank", "noopener");
}
function renderOtaDevices() {
  renderVehicleFilter();
  updateDeviceUiLinks();
  const box = document.getElementById("otaDeviceList");
  const badge = document.getElementById("otaSelectedBadge");
  const hdrBtn = document.getElementById("btnOpenOta");
  const active = resolveOtaTargetDevice();
  if (active && !otaTargetMac) otaTargetMac = String(active.mac || "").toUpperCase();

  const hasPending = cloudDevices.some((d) => d.ota && (d.ota.status === "pending" || d.ota.status === "downloading"));
  if (hdrBtn) hdrBtn.className = hasPending ? "warn-btn" : "";

  if (badge) {
    if (active) {
      const macTail = String(active.mac || "").replace(/:/g, "").slice(-4);
      badge.textContent = `${active.vehicle || "KV40"} [${macTail}] FW:${active.fw || "<=v1.6.0"}`;
      badge.style.color = active.online ? "var(--ok)" : "var(--warn)";
    } else {
      badge.textContent = "オンライン機体なし";
      badge.style.color = "var(--muted)";
    }
  }
  if (!box) return;
  if (!cloudDevices.length) {
    box.innerHTML = `<span class="mono" style="color:var(--muted);font-size:11px;">オンライン機体がありません（Worker接続後に自動表示）</span>`;
    return;
  }
  box.innerHTML = cloudDevices.map((d) => {
    const mac = String(d.mac || "").toUpperCase();
    const sel = active && String(active.mac || "").toUpperCase() === mac ? " selected" : "";
    const dot = d.online ? "ok" : "err";
    const ip = normalizeDeviceHost(d.ip);
    const uiLinks = ip
      ? `<div class="dev-links" onclick="event.stopPropagation()">`
        + `<a class="rider" href="http://${escHtml(ip)}/rider" target="_blank" rel="noopener">ライダーUI</a>`
        + `<a href="http://${escHtml(ip)}/dev" target="_blank" rel="noopener">開発UI</a>`
        + `</div>`
      : "";
    const otaLine = d.ota
      ? `<div style="color:${d.ota.status === "ok" ? "var(--ok)" : d.ota.status === "error" ? "var(--err)" : "var(--warn)"};font-size:10px;">OTA[${escHtml(d.ota.version)}]: ${escHtml(d.ota.msg || d.ota.status)}</div>`
      : "";
    return `
      <div class="dev-card${sel}" onclick="selectOtaDevice('${escHtml(mac)}')">
        <div style="display:flex;align-items:center;gap:5px;font-weight:800;"><i class="dot ${dot}"></i>${escHtml(d.vehicle || "KV40")} <span style="color:var(--muted);font-weight:400;">[${escHtml(mac.slice(-5))}]</span></div>
        <div style="display:flex;flex-wrap:wrap;gap:3px;">
          <span class="chk ${d.fw ? "ok" : ""}">FW:${escHtml(d.fw || "<=v1.6.0")}</span>
          <span class="chk ${d.vesc ? "ok" : "err"}">VESC</span>
          <span class="chk ${d.gps ? "ok" : "warn"}">GPS:${d.sat || 0}</span>
          <span class="chk">${Number(d.vb || 0).toFixed(1)}V</span>
        </div>
        <div style="color:var(--muted);font-size:10px;">${escHtml(ip || "--")} / ${d.age_sec ?? 0}s前</div>
        ${uiLinks}
        ${otaLine}
      </div>`;
  }).join("");
}

const GITHUB_RELEASES_API = "https://api.github.com/repos/kuronos357/kv40-vesc-telemetry/releases?per_page=10";
async function fetchGithubReleases(forceRefresh = false) {
  const sel = document.getElementById("otaReleaseSelect");
  if (!sel) return cachedReleases;
  let items = [];
  try {
    const r = await fetch(GITHUB_RELEASES_API, {
      headers: { Accept: "application/vnd.github+json" },
      cache: forceRefresh ? "no-store" : "default",
    });
    if (r.ok) {
      const raw = await r.json();
      for (const rel of raw || []) {
        const bin = (rel.assets || []).find((a) => String(a.name || "").endsWith(".bin"));
        if (!bin?.browser_download_url) continue;
        items.push({
          tag: rel.tag_name || "", name: rel.name || rel.tag_name || "",
          published_at: rel.published_at || "", bin_name: bin.name || "firmware.bin",
          bin_url: bin.browser_download_url, size: Number(bin.size || 0),
        });
      }
    }
  } catch {}
  if (!items.length) {
    const base = urlInput.value.trim().replace(/\/+$/, "");
    if (base) {
      try {
        const r = await fetch(base + "/api/releases" + (forceRefresh ? "?refresh=1" : ""));
        if (r.ok) items = (await r.json()).releases || [];
      } catch {}
    }
  }
  if (items.length || !cachedReleases.length) cachedReleases = items;
  sel.innerHTML = `<option value="">GitHub Release 選択 (${cachedReleases.length}件)</option>`;
  for (const rel of cachedReleases) {
    const o = document.createElement("option");
    o.value = rel.bin_url; o.dataset.ver = rel.tag || rel.name || "release";
    o.textContent = `${rel.tag || rel.name} (${Math.round((rel.size || 0) / 1024)}KB)`;
    sel.appendChild(o);
  }
  return cachedReleases;
}
function compareSemver(a, b) {
  const pa = String(a || "").replace(/^v/i, "").split(".").map((n) => parseInt(n, 10) || 0);
  const pb = String(b || "").replace(/^v/i, "").split(".").map((n) => parseInt(n, 10) || 0);
  for (let i = 0; i < Math.max(pa.length, pb.length, 3); i++) {
    if ((pa[i] || 0) !== (pb[i] || 0)) return (pa[i] || 0) > (pb[i] || 0) ? 1 : -1;
  }
  return 0;
}
async function postWorkerAuthed(path, payload) {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) throw new Error("Worker URL を設定してください");
  let key = localStorage.getItem("kv40_ingest_key") || "";
  for (let attempt = 0; attempt < 2; attempt++) {
    const r = await fetch(base + path, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-KV40-Key": key },
      body: JSON.stringify(payload),
    });
    if (r.status === 401 && attempt === 0) {
      const entered = prompt("Worker 認証キー (X-KV40-Key) を入力してください:");
      if (!entered) throw new Error("認証キャンセル");
      key = entered.trim();
      localStorage.setItem("kv40_ingest_key", key);
      continue;
    }
    const data = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(data.error || `HTTP ${r.status}`);
    return data;
  }
  throw new Error("認証失敗");
}
async function checkAndPromptFirmwareUpdate() {
  const dev = resolveOtaTargetDevice();
  if (!dev?.mac) { alert("対象機体を選択してください"); return; }
  const label = `${dev.vehicle || "KV40"} [${dev.mac.replace(/:/g, "").slice(-4)}]`;
  setOtaStatus(`${label}: GitHub Releases 確認中...`, "var(--warn)");
  const rels = await fetchGithubReleases(true);
  if (!rels.length) { setOtaStatus("Releaseに firmware.bin が見つかりません", "var(--err)"); return; }
  const latest = rels[0];
  const curFw = String(dev.fw || "").trim();
  if (curFw && compareSemver(latest.tag, curFw) <= 0) {
    setOtaStatus(`${label} は最新です (${curFw})`, "var(--ok)");
    return;
  }
  const msg = `${label}\n現在: ${curFw || "不明"} → 最新: ${latest.tag} (${Math.round((latest.size || 0) / 1024)} KB)\n\n遠隔OTAを開始しますか？（停車中のみ自動書込・失敗時自動ロールバック）`;
  if (!confirm(msg)) { setOtaStatus("ユーザー取消"); return; }
  try {
    await postWorkerAuthed("/api/ota_cmd", { mac: dev.mac, url: latest.bin_url, version: latest.tag });
    setOtaStatus(`${label} へ ${latest.tag} を予約完了（最大60秒以内に自動開始）`, "var(--ok)");
    fetchCloudDevices();
  } catch (e) { setOtaStatus(`送信失敗: ${e.message}`, "var(--err)"); }
}
async function sendRemoteOta() {
  const dev = resolveOtaTargetDevice();
  const url = (document.getElementById("otaBinUrl")?.value || "").trim();
  if (!dev?.mac || !url) { alert("機体とURLを指定してください"); return; }
  const sel = document.getElementById("otaReleaseSelect");
  const ver = sel?.selectedOptions?.[0]?.dataset?.ver || "custom";
  if (!confirm(`${dev.vehicle} へ ${ver} を遠隔OTA送信しますか？`)) return;
  try {
    await postWorkerAuthed("/api/ota_cmd", { mac: dev.mac, url, version: ver });
    setOtaStatus(`${dev.vehicle} へ ${ver} 予約完了`, "var(--ok)");
    fetchCloudDevices();
  } catch (e) { setOtaStatus(`送信失敗: ${e.message}`, "var(--err)"); }
}
async function uploadDirectRemoteOta() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const dev = resolveOtaTargetDevice();
  const file = document.getElementById("otaBinFile")?.files?.[0];
  if (!base || !dev?.mac || !file) { alert("Worker URL・機体・.binファイルを確認してください"); return; }
  const kb = Math.round(file.size / 1024);
  if (!confirm(`${dev.vehicle} へ ${file.name} (${kb}KB) を直接アップロードして遠隔OTAしますか？`)) return;
  let key = localStorage.getItem("kv40_ingest_key") || "";
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const qs = `?mac=${encodeURIComponent(dev.mac)}&version=${encodeURIComponent(file.name.slice(0, 28))}`;
      setOtaStatus(`アップロード中: 0% (${kb}KB)...`, "var(--warn)");
      const res = await new Promise((resolve, reject) => {
        const xhr = new XMLHttpRequest();
        xhr.open("POST", base + "/api/ota_upload" + qs, true);
        xhr.setRequestHeader("Content-Type", "application/octet-stream");
        xhr.setRequestHeader("X-KV40-Key", key);
        xhr.upload.onprogress = (e) => {
          if (e.lengthComputable) setOtaStatus(`アップロード中: ${Math.round((e.loaded * 100) / e.total)}%`, "var(--warn)");
        };
        xhr.onload = () => resolve({ status: xhr.status, text: xhr.responseText });
        xhr.onerror = () => reject(new Error("通信エラー"));
        xhr.send(file);
      });
      if (res.status === 401 && attempt === 0) {
        const entered = prompt("Worker 認証キー (X-KV40-Key) を入力してください:");
        if (!entered) { setOtaStatus("認証キャンセル"); return; }
        key = entered.trim();
        localStorage.setItem("kv40_ingest_key", key);
        continue;
      }
      const data = JSON.parse(res.text || "{}");
      if (res.status < 200 || res.status >= 300 || !data.ok) throw new Error(data.error || `HTTP ${res.status}`);
      setOtaStatus(`${dev.vehicle} へ直送信予約完了（最大60秒以内に開始）`, "var(--ok)");
      fetchCloudDevices();
      return;
    } catch (e) { setOtaStatus(`直送信失敗: ${e.message}`, "var(--err)"); return; }
  }
}
async function cancelRemoteOta() {
  const dev = resolveOtaTargetDevice();
  if (!dev?.mac) { alert("対象機体を選択してください"); return; }
  try {
    await postWorkerAuthed("/api/ota_cmd", { mac: dev.mac, cancel: true });
    setOtaStatus("遠隔OTA予約を取り消しました");
    fetchCloudDevices();
  } catch (e) { setOtaStatus(`取消失敗: ${e.message}`, "var(--err)"); }
}
async function fetchCloudDevices() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) { renderOtaDevices(); return; }
  try {
    const r = await fetch(base + "/api/devices");
    if (r.ok) {
      const data = await r.json();
      if (Array.isArray(data.devices)) cloudDevices = data.devices;
    }
  } catch {}
  renderOtaDevices();
}

function copyShareLink() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) { alert("先に Worker URL を入力してください"); return; }
  let key = localStorage.getItem("kv40_ingest_key") || "";
  if (!key) {
    const entered = prompt("共有リンクに認証キーも埋め込みますか？（空欄で閲覧専用）:");
    if (entered === null) return;
    key = entered.trim();
    if (key) localStorage.setItem("kv40_ingest_key", key);
  }
  const q = new URLSearchParams({ worker: base });
  if (key) q.set("key", key);
  const link = `${location.origin}${location.pathname}#${q.toString()}`;
  if (navigator.clipboard) navigator.clipboard.writeText(link).then(() => alert("共有リンクをコピーしました")).catch(() => prompt("共有リンク:", link));
  else prompt("共有リンク:", link);
}

// ============================================================================
// IndexedDB ローカル保存 & 自動CSV追記 & Google Drive 差分同期
// ============================================================================
let idb = null, localCount = 0;
function openLocalDb() {
  return new Promise((resolve) => {
    const req = indexedDB.open("kv40_telemetry_db", 1);
    req.onupgradeneeded = (e) => {
      const db = e.target.result;
      if (!db.objectStoreNames.contains("frames")) {
        const store = db.createObjectStore("frames", { keyPath: "id", autoIncrement: true });
        store.createIndex("run_id", "run_id", { unique: false });
      }
    };
    req.onsuccess = (e) => { idb = e.target.result; updateLocalBadge(); resolve(idb); };
    req.onerror = () => resolve(null);
  });
}
function updateLocalBadge() {
  if (!idb) return;
  const req = idb.transaction("frames", "readonly").objectStore("frames").count();
  req.onsuccess = () => {
    localCount = req.result || 0;
    const el = document.getElementById("localBadge");
    if (el) el.textContent = `LOCAL DB: ${localCount}`;
  };
}
function saveFramesToIdb(frames, onDone) {
  if (!idb || !frames.length) return;
  const tx = idb.transaction("frames", "readwrite");
  const st = tx.objectStore("frames");
  for (const f of frames) st.add(f);
  tx.oncomplete = () => { updateLocalBadge(); if (onDone) onDone(); };
}
function listLocalRuns() {
  return new Promise((resolve) => {
    if (!idb) return resolve([]);
    const map = new Map();
    const req = idb.transaction("frames", "readonly").objectStore("frames").openCursor();
    req.onsuccess = (e) => {
      const cur = e.target.result;
      if (cur) {
        const f = cur.value;
        const rid = f.run_id || "local";
        const rx = Number(f.rx_ms || 0);
        const rec = map.get(rid) || { run_id: rid, vehicle: f.vehicle || "KV40-01", count: 0, start_ms: rx, end_ms: rx };
        rec.count++;
        if (rx > 0 && (rec.start_ms === 0 || rx < rec.start_ms)) rec.start_ms = rx;
        if (rx > rec.end_ms) rec.end_ms = rx;
        map.set(rid, rec);
        cur.continue();
      } else {
        resolve([...map.values()].sort((a, b) => (b.end_ms || 0) - (a.end_ms || 0)));
      }
    };
    req.onerror = () => resolve([]);
  });
}
function readLocalFrames(runIdFilter) {
  return new Promise((resolve) => {
    if (!idb) return resolve([]);
    const st = idb.transaction("frames", "readonly").objectStore("frames");
    const req = runIdFilter ? st.index("run_id").getAll(runIdFilter) : st.getAll();
    req.onsuccess = () => resolve(req.result || []);
    req.onerror = () => resolve([]);
  });
}

let autoFileHandle = null, autoFileQueue = Promise.resolve();
if ("showSaveFilePicker" in window) {
  const b = document.getElementById("btnAutoFile");
  if (b) b.style.display = "inline-flex";
}
async function toggleAutoFile() {
  const btn = document.getElementById("btnAutoFile");
  if (autoFileHandle) {
    autoFileHandle = null;
    btn.textContent = "実CSV自動追記: OFF";
    btn.classList.remove("primary");
    return;
  }
  try {
    const memo = document.getElementById("exportMemo")?.value || "live";
    autoFileHandle = await window.showSaveFilePicker({
      suggestedName: formatRunFileName("", Date.now(), memo, selectedVehicle || "KV40-01"),
      types: [{ description: "CSV", accept: { "text/csv": [".csv"] } }],
    });
    const w = await autoFileHandle.createWritable();
    await w.write(CSV_COLS.join(",") + "\n");
    await w.close();
    btn.textContent = `実CSV自動追記: ON (${autoFileHandle.name})`;
    btn.classList.add("primary");
  } catch {}
}
function appendFramesToAutoFile(frames) {
  if (!autoFileHandle || !frames.length) return;
  const chunk = frames.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(",")).join("\n") + "\n";
  autoFileQueue = autoFileQueue.then(async () => {
    if (!autoFileHandle) return;
    try {
      const file = await autoFileHandle.getFile();
      const w = await autoFileHandle.createWritable({ keepExistingData: true });
      await w.seek(file.size);
      await w.write(chunk);
      await w.close();
    } catch {}
  });
}

// Google Drive 差分同期
const GDRIVE_SCOPE = "https://www.googleapis.com/auth/drive.file";
const GDRIVE_FOLDER_NAME = "KV40_Telemetry";
const gdriveClientIdInput = document.getElementById("gdriveClientId");
if (gdriveClientIdInput) {
  gdriveClientIdInput.value = localStorage.getItem("kv40_gdrive_client_id") || "";
  gdriveClientIdInput.addEventListener("change", () => {
    localStorage.setItem("kv40_gdrive_client_id", gdriveClientIdInput.value.trim());
    gdriveTokenClient = null;
  });
}
const gdriveOriginHint = document.getElementById("gdriveOriginHint");
if (gdriveOriginHint) gdriveOriginHint.textContent = location.origin || "https://kv40-pit-monitor.pages.dev";
let gdriveTokenClient = null, gdriveAccessToken = "", gdriveTokenExpiresAt = 0, gdriveUserLabel = "", gdriveFolderId = "", gdriveSyncInFlight = false;
const gdriveSyncedMap = new Map();

function setDriveStatus(msg, color = "") {
  const el = document.getElementById("gdriveStatus");
  if (el) { el.textContent = msg; el.style.color = color || "var(--muted)"; }
}
function updateDriveFolderLink(folderId) {
  const a = document.getElementById("gdriveFolderLink");
  if (!a) return;
  if (folderId) { a.href = `https://drive.google.com/drive/folders/${folderId}`; a.style.display = "inline"; }
  else a.style.display = "none";
}
function updateDriveButtons() {
  const ok = Boolean(gdriveAccessToken && Date.now() < gdriveTokenExpiresAt - 15000);
  const bAuth = document.getElementById("btnGdriveAuth");
  const bOut = document.getElementById("btnGdriveSignOut");
  const bSync = document.getElementById("btnGdriveSync");
  if (bAuth) bAuth.textContent = ok ? "再認証" : "Google連携";
  if (bOut) bOut.style.display = ok ? "inline-flex" : "none";
  if (bSync) bSync.disabled = !ok || gdriveSyncInFlight;
}
function toggleDriveHelp(force) {
  const el = document.getElementById("gdriveHelp");
  if (el) el.style.display = typeof force === "boolean" ? (force ? "block" : "none") : (el.style.display === "block" ? "none" : "block");
}
function requestGoogleToken(promptMode = "") {
  return new Promise((resolve, reject) => {
    const cid = (gdriveClientIdInput?.value || "").trim();
    if (!cid) { toggleDriveHelp(true); gdriveClientIdInput?.focus(); return reject(new Error("OAuth Client ID を入力してください")); }
    localStorage.setItem("kv40_gdrive_client_id", cid);
    if (!window.google?.accounts?.oauth2) return reject(new Error("Google認証スクリプト読込中またはオフライン"));
    gdriveTokenClient = google.accounts.oauth2.initTokenClient({
      client_id: cid, scope: GDRIVE_SCOPE,
      callback: (resp) => {
        if (resp.error) return reject(new Error(resp.error_description || resp.error));
        gdriveAccessToken = resp.access_token;
        gdriveTokenExpiresAt = Date.now() + Math.max(60, Number(resp.expires_in || 3600)) * 1000;
        resolve(gdriveAccessToken);
      },
      error_callback: (err) => reject(new Error(err?.message || err?.type || "認証キャンセル")),
    });
    gdriveTokenClient.requestAccessToken({ prompt: promptMode });
  });
}
async function gdriveFetch(url, options = {}) {
  if (!gdriveAccessToken || Date.now() >= gdriveTokenExpiresAt - 15000) throw new Error("トークン期限切れ。再認証してください");
  const headers = new Headers(options.headers || {});
  headers.set("Authorization", `Bearer ${gdriveAccessToken}`);
  const res = await fetch(url, { ...options, headers });
  if (res.status === 401) { gdriveAccessToken = ""; gdriveTokenExpiresAt = 0; updateDriveButtons(); throw new Error("Google認証失効"); }
  if (!res.ok) throw new Error(`Drive API HTTP ${res.status}`);
  return res;
}
async function ensureDriveFolder() {
  if (gdriveFolderId) return gdriveFolderId;
  const q = encodeURIComponent(`name='${GDRIVE_FOLDER_NAME}' and mimeType='application/vnd.google-apps.folder' and trashed=false`);
  const data = await (await gdriveFetch(`https://www.googleapis.com/drive/v3/files?q=${q}&fields=files(id,name)&pageSize=5`)).json();
  if (data.files?.length) { gdriveFolderId = data.files[0].id; updateDriveFolderLink(gdriveFolderId); return gdriveFolderId; }
  const created = await (await gdriveFetch("https://www.googleapis.com/drive/v3/files?fields=id,name", {
    method: "POST", headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ name: GDRIVE_FOLDER_NAME, mimeType: "application/vnd.google-apps.folder" }),
  })).json();
  gdriveFolderId = created.id; updateDriveFolderLink(gdriveFolderId);
  return gdriveFolderId;
}
async function refreshDriveInventory() {
  const folderId = await ensureDriveFolder();
  gdriveSyncedMap.clear();
  let pageToken = "";
  do {
    const q = encodeURIComponent(`'${folderId}' in parents and trashed=false`);
    const pt = pageToken ? `&pageToken=${encodeURIComponent(pageToken)}` : "";
    const data = await (await gdriveFetch(`https://www.googleapis.com/drive/v3/files?q=${q}&pageSize=1000&fields=nextPageToken,files(id,name,appProperties)${pt}`)).json();
    for (const f of data.files || []) {
      const p = f.appProperties || {};
      if (!p.kv40_run_id) continue;
      gdriveSyncedMap.set(p.kv40_run_id, {
        fileId: f.id, name: f.name,
        batches: Number(p.kv40_batches || 0), localCount: Number(p.kv40_local_count || 0), endMs: Number(p.kv40_end_ms || 0),
      });
    }
    pageToken = data.nextPageToken || "";
  } while (pageToken);
}
async function connectGoogleDrive() {
  try {
    setDriveStatus("Google認証中...", "var(--warn)");
    await requestGoogleToken(gdriveAccessToken ? "" : "select_account");
    const about = await (await gdriveFetch("https://www.googleapis.com/drive/v3/about?fields=user(displayName,emailAddress)")).json();
    gdriveUserLabel = about?.user?.emailAddress || about?.user?.displayName || "連携済";
    gdriveFolderId = "";
    await refreshDriveInventory();
    updateDriveButtons();
    setDriveStatus(`連携済: ${gdriveUserLabel} (Drive保存済: ${gdriveSyncedMap.size}件)`, "var(--ok)");
    refreshRuns();
  } catch (e) { updateDriveButtons(); setDriveStatus(`エラー: ${e.message}`, "var(--err)"); }
}
function disconnectGoogleDrive() {
  const tok = gdriveAccessToken;
  gdriveAccessToken = ""; gdriveTokenExpiresAt = 0; gdriveUserLabel = ""; gdriveFolderId = "";
  gdriveSyncedMap.clear(); updateDriveFolderLink(""); updateDriveButtons();
  setDriveStatus("連携解除しました");
  refreshRuns();
  if (tok && window.google?.accounts?.oauth2?.revoke) try { google.accounts.oauth2.revoke(tok, () => {}); } catch {}
}
async function uploadCsvToDrive({ fileId, folderId, fileName, csvText, appProperties }) {
  const boundary = `kv40_${Date.now().toString(36)}`;
  const metadata = fileId ? { name: fileName, appProperties } : { name: fileName, parents: [folderId], mimeType: "text/csv", appProperties };
  const body = `--${boundary}\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n${JSON.stringify(metadata)}\r\n--${boundary}\r\nContent-Type: text/csv; charset=UTF-8\r\n\r\n${csvText}\r\n--${boundary}--`;
  const url = fileId
    ? `https://www.googleapis.com/upload/drive/v3/files/${encodeURIComponent(fileId)}?uploadType=multipart&fields=id,name,appProperties`
    : `https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id,name,appProperties`;
  return (await gdriveFetch(url, { method: fileId ? "PATCH" : "POST", headers: { "Content-Type": `multipart/related; boundary=${boundary}` }, body })).json();
}
async function syncSessionsToDrive() {
  if (gdriveSyncInFlight) return;
  if (!gdriveAccessToken || Date.now() >= gdriveTokenExpiresAt - 15000) { await connectGoogleDrive(); if (!gdriveAccessToken) return; }
  gdriveSyncInFlight = true; updateDriveButtons();
  try {
    setDriveStatus("差分照合中...", "var(--warn)");
    const folderId = await ensureDriveFolder();
    await refreshDriveInventory();
    const base = urlInput.value.trim().replace(/\/+$/, "");
    let cloudRuns = [];
    if (base) {
      try { const r = await fetch(base + "/api/runs"); if (r.ok) { cloudRuns = (await r.json()).runs || []; lastCloudRuns = cloudRuns; } } catch {}
    }
    const cloudIds = new Set(cloudRuns.map((x) => x.run_id));
    const localRuns = (await listLocalRuns()).filter((lr) => !cloudIds.has(lr.run_id));
    const tasks = [];
    let skipped = 0;
    for (const run of cloudRuns) {
      const ex = gdriveSyncedMap.get(run.run_id);
      if (ex && ex.batches >= Number(run.batches || 0)) skipped++;
      else tasks.push({ kind: "cloud", run, existing: ex });
    }
    for (const lr of localRuns) {
      const ex = gdriveSyncedMap.get(lr.run_id);
      if (ex && ex.localCount >= Number(lr.count || 0)) skipped++;
      else tasks.push({ kind: "local", run: lr, existing: ex });
    }
    if (!tasks.length) { setDriveStatus(`すべて最新 (変更なし ${skipped}件)`, "var(--ok)"); return; }
    let created = 0, updated = 0;
    for (let i = 0; i < tasks.length; i++) {
      const t = tasks[i], rid = t.run.run_id;
      setDriveStatus(`Drive保存中 (${i + 1}/${tasks.length}): ${rid}`, "var(--accent)");
      let csvText = "", props = {};
      if (t.kind === "cloud") {
        const res = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(rid)}`);
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        csvText = await res.text();
        props = { kv40_run_id: rid, kv40_batches: String(t.run.batches || 0), kv40_end_ms: String(t.run.end_ms || 0), kv40_source: "cloud" };
      } else {
        const rows = await readLocalFrames(rid);
        csvText = [CSV_COLS.join(","), ...rows.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(","))].join("\n");
        props = { kv40_run_id: rid, kv40_batches: "0", kv40_local_count: String(rows.length), kv40_end_ms: String(t.run.end_ms || 0), kv40_source: "local" };
      }
      const fileName = formatRunFileName(rid, t.run.start_ms || 0, "", t.run.vehicle || "");
      const saved = await uploadCsvToDrive({ fileId: t.existing?.fileId || "", folderId, fileName, csvText, appProperties: props });
      gdriveSyncedMap.set(rid, { fileId: saved.id, name: saved.name || fileName, batches: Number(props.kv40_batches || 0), localCount: Number(props.kv40_local_count || 0), endMs: Number(props.kv40_end_ms || 0) });
      if (t.existing?.fileId) updated++; else created++;
    }
    setDriveStatus(`同期完了 (新規 ${created} / 更新 ${updated} / 済 ${skipped})`, "var(--ok)");
    refreshRuns();
  } catch (e) { setDriveStatus(`エラー: ${e.message}`, "var(--err)"); }
  finally { gdriveSyncInFlight = false; updateDriveButtons(); }
}

async function deleteSelectedCloudRun() {
  const runId = document.getElementById("runSelect").value;
  if (!runId) { alert("削除する過去セッションをプルダウンから選択してください"); return; }
  const cloudMeta = lastCloudRuns.find((r) => r.run_id === runId);
  const driveMeta = gdriveSyncedMap.get(runId);
  const backed = Boolean(driveMeta && cloudMeta && driveMeta.batches >= Number(cloudMeta.batches || 0));
  if (!confirm(`セッション「${runId}」を Cloudflare DB から削除しますか？\n${backed ? `Drive保存済 (${driveMeta.name})` : "警告: Drive退避未確認"}`)) return;
  try {
    const res = await postWorkerAuthed("/api/delete_run", { run_id: runId });
    updateCloudConfigUI(res);
    document.getElementById("runSelect").value = "";
    onSelectRun("");
    await refreshRuns();
    setDriveStatus(`Cloud削除完了: ${runId} (${res.deleted_batches || 0}B)`, "var(--warn)");
  } catch (e) {
    if (e.message !== "認証キャンセル") alert(`削除失敗: ${e.message}`);
  }
}

// ============================================================================
// Leaflet 地図（軌跡 + 現在/スクラブマーカー + 遮断赤丸マーカー）
// ============================================================================
let map = null, trackLine = null, vehMarker = null, tripLayer = null;
if (window.L) {
  map = L.map("map", { zoomControl: true }).setView([34.8431, 136.541], 15);
  L.tileLayer("https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png", { maxZoom: 19, attribution: "&copy; OpenStreetMap" }).addTo(map);
  trackLine = L.polyline([], { color: "#38bdf8", weight: 4 }).addTo(map);
  vehMarker = L.circleMarker([34.8431, 136.541], { radius: 7, color: "#fff", weight: 2, fillColor: "#ff9800", fillOpacity: 1 }).addTo(map);
  tripLayer = L.layerGroup().addTo(map);
}

function rebuildMapFromView() {
  if (!map || !trackLine || !tripLayer) return;
  const pts = [];
  for (const f of viewFrames) {
    if (f.lat && f.lon && Math.abs(f.lat) > 0.1) pts.push([f.lat, f.lon]);
  }
  trackLine.setLatLngs(pts);
  tripLayer.clearLayers();
  for (let i = 0; i < viewTrips.length; i++) {
    const t = viewTrips[i];
    const f = viewFrames[t.idx];
    if (f && f.lat && f.lon && Math.abs(f.lat) > 0.1) {
      L.circleMarker([f.lat, f.lon], { radius: 6, color: "#fff", weight: 1.5, fillColor: "#ef4444", fillOpacity: 0.95 })
        .bindTooltip(`遮断#${i + 1} (${t.peakIb.toFixed(1)}A)`)
        .on("click", () => jumpToFrameIdx(t.idx))
        .addTo(tripLayer);
    }
  }
  if (pts.length > 0) {
    vehMarker.setLatLng(pts[pts.length - 1]);
    if (viewMode !== "live") {
      try { map.fitBounds(trackLine.getBounds(), { padding: [24, 24], maxZoom: 18 }); } catch {}
    } else if (document.getElementById("chkFollow")?.checked) {
      map.panTo(pts[pts.length - 1], { animate: false });
    }
  }
}

// ============================================================================
// 派生系列・集計・イベント・遮断マーカー算出
// ============================================================================
const VESC_FAULT_NAMES = {
  0: "NONE", 1: "OVER_VOLTAGE", 2: "UNDER_VOLTAGE", 3: "DRV", 4: "ABS_OVER_CURRENT",
  5: "OVER_TEMP_FET", 6: "OVER_TEMP_MOTOR", 7: "GATE_DRV_OV", 8: "GATE_DRV_UV",
  9: "MCU_UV", 10: "WATCHDOG_RST", 16: "HIGH_OFFSET_CS1", 17: "HIGH_OFFSET_CS2", 18: "HIGH_OFFSET_CS3",
};
function vescFaultName(code) { return VESC_FAULT_NAMES[Number(code)] || "UNKNOWN"; }

function recomputeDerivedSeries() {
  derived = [];
  viewEvents = [];
  const n = viewFrames.length;
  if (!n) {
    viewTrips = [];
    updateSummaryBar(null);
    renderTripJumpBar();
    renderEventList();
    return;
  }

  let th = 0;
  let t0 = (Number(viewFrames[0].ts) || 0) / 1000;
  let prevTs = t0;
  let prevFlt = 0, prevOv = false, prevLv = false, prevOt = false;
  let maxSpd = 0, maxGspd = 0, minWh = Infinity, maxWh = -Infinity, minDist = Infinity, maxDist = -Infinity;
  const sysEtas = [];

  for (let i = 0; i < n; i++) {
    const f = viewFrames[i];
    const tsS = (Number(f.ts) || 0) / 1000;
    let dt = i > 0 ? tsS - prevTs : 0.22;
    if (dt <= 0 || dt > 10) {
      if (dt > 10) th *= Math.exp(-dt / Math.max(2, pitBrkCfg.tauS));
      dt = 0.22;
    }
    prevTs = tsS;
    th = stepBreakerTheta(th, f.ib, dt);
    const brkPct = Math.min(150, (100 * th) / Math.max(50, pitBrkCfg.trip));
    const eff = calcSystemEfficiency(f);
    derived.push({ tSec: tsS - t0, sysEff: eff.sysEff, emEff: eff.emEff, pMech: eff.pMech, brkTheta: th, brkPct });

    if (eff.sysEff !== null) sysEtas.push(eff.sysEff);
    if (f.spd > maxSpd) maxSpd = f.spd;
    if ((f.gspd || 0) > maxGspd) maxGspd = f.gspd || 0;
    if (f.wh < minWh) minWh = f.wh;
    if (f.wh > maxWh) maxWh = f.wh;
    if (f.dist < minDist) minDist = f.dist;
    if (f.dist > maxDist) maxDist = f.dist;

    const flt = Number(f.flt || 0);
    const ov = Number(f.vb || 0) > 56.5;
    const lv = Number(f.vb || 0) > 5 && Number(f.vb || 0) < 35.0;
    const ot = Number(f.tf || 0) > 70.0;
    const tStr = f.rx_ms ? new Date(f.rx_ms).toTimeString().slice(0, 8) : `${(tsS - t0).toFixed(1)}s`;
    if (flt > 0 && flt !== prevFlt) viewEvents.push({ idx: i, tStr, level: "err", code: "FAULT", detail: `#${flt} (${vescFaultName(flt)}) Vb=${Number(f.vb).toFixed(1)}V` });
    if (ov && !prevOv) viewEvents.push({ idx: i, tStr, level: "err", code: "OVER_V", detail: `${Number(f.vb).toFixed(1)}V` });
    if (lv && !prevLv) viewEvents.push({ idx: i, tStr, level: "warn", code: "LOW_V", detail: `${Number(f.vb).toFixed(1)}V Ib=${Number(f.ib).toFixed(1)}A` });
    if (ot && !prevOt) viewEvents.push({ idx: i, tStr, level: "err", code: "OVER_T", detail: `${Number(f.tf).toFixed(1)}℃` });
    prevFlt = flt; prevOv = ov; prevLv = lv; prevOt = ot;
  }

  const ext = extractBreakerTripsFromRuns([{ name: activeRunLabel, rows: viewFrames }]);
  viewTrips = ext.trips;
  for (let k = 0; k < viewTrips.length; k++) {
    const t = viewTrips[k];
    const f = viewFrames[t.idx];
    const tStr = f?.rx_ms ? new Date(f.rx_ms).toTimeString().slice(0, 8) : `${t.tsSec.toFixed(1)}s`;
    viewEvents.push({ idx: t.idx, tStr, level: "err", code: `TRIP#${k + 1}`, detail: `遮断検知 (直前最大 ${t.peakIb.toFixed(1)}A, θ=${Math.round(derived[Math.max(0, t.idx - 1)]?.brkTheta || 0)})` });
  }
  viewEvents.sort((a, b) => b.idx - a.idx);

  let medEta = null;
  if (sysEtas.length) {
    sysEtas.sort((a, b) => a - b);
    medEta = sysEtas[Math.floor(sysEtas.length / 2)];
  }
  updateSummaryBar({
    count: n,
    dist: Math.max(0, maxDist - minDist),
    wh: Math.max(0, maxWh - minWh),
    maxSpd, maxGspd, medEta,
    rMed: ext.rMed,
    trips: viewTrips.length,
  });
  renderTripJumpBar();
  renderEventList();
  rebuildMapFromView();
}

function updateSummaryBar(s) {
  document.getElementById("sCount").textContent = s ? String(s.count) : "0";
  document.getElementById("sDist").textContent = s ? s.dist.toFixed(2) : "0.00";
  document.getElementById("sWh").textContent = s ? s.wh.toFixed(2) : "0.00";
  document.getElementById("sEff").textContent = s && s.dist > 0.05 ? (s.wh / s.dist).toFixed(1) : "--";
  document.getElementById("sMaxSpd").textContent = s ? s.maxSpd.toFixed(1) : "0.0";
  document.getElementById("sMaxGspd").textContent = s ? s.maxGspd.toFixed(1) : "0.0";
  document.getElementById("sMedEta").textContent = s && s.medEta !== null ? s.medEta.toFixed(1) : "--";
  const rEl = document.getElementById("sRpackEst");
  if (rEl) rEl.textContent = s && s.rMed !== null ? `(推定${s.rMed.toFixed(2)}Ω)` : "";
  const tEl = document.getElementById("sTrips");
  if (tEl) {
    tEl.textContent = s ? String(s.trips) : "0";
    tEl.style.color = s && s.trips > 0 ? "var(--err)" : "var(--ok)";
  }
}

function renderTripJumpBar() {
  const bar = document.getElementById("tripJumpBar");
  if (!bar) return;
  if (!viewTrips.length) { bar.style.display = "none"; bar.innerHTML = ""; return; }
  bar.style.display = "flex";
  bar.innerHTML = `<span style="color:var(--muted);">遮断ジャンプ:</span>` + viewTrips.map((t, i) => {
    const f = viewFrames[t.idx];
    const lbl = f?.rx_ms ? new Date(f.rx_ms).toTimeString().slice(0, 8) : `${t.tsSec.toFixed(0)}s`;
    return `<button type="button" class="jump-chip" onclick="jumpToFrameIdx(${t.idx})">#${i + 1} ${lbl} (${t.peakIb.toFixed(1)}A)</button>`;
  }).join("");
}

function renderEventList() {
  const box = document.getElementById("pitErrLog");
  if (!box) return;
  if (!viewEvents.length) {
    box.innerHTML = `<span style="color:var(--muted);">異常・警告イベントはまだありません</span>`;
    return;
  }
  box.innerHTML = viewEvents.slice(0, 120).map((e) => `
    <div class="err-log-row ${e.level}" onclick="jumpToFrameIdx(${e.idx})">
      <span style="color:var(--muted);">${escHtml(e.tStr)}</span>
      <span style="font-weight:800;color:${e.level === "err" ? "var(--err)" : "var(--warn)"};">[${escHtml(e.code)}]</span>
      <span>${escHtml(e.detail)}</span>
    </div>`).join("");
}
function clearPitAlertHistory() { viewEvents = []; renderEventList(); }

// ============================================================================
// 横スクロール＆ズーム 同期2段 Canvas 2D グラフ + 地図スクラブ連動
// ============================================================================
const seriesVis = { spd: true, vb: true, ib: true, im: true, sysEff: true, emEff: true, brk: true, tf: false };
let chartWinSec = 120;   // 0 = 全区間, それ以外は表示ウィンドウ幅 [s]
let viewStartIdx = 0;    // 表示開始インデックス
let viewEndIdx = 0;      // 表示終了インデックス
let syncingScroll = false;

function toggleSeries(key, checked) {
  seriesVis[key] = Boolean(checked);
  renderCharts();
}

function setChartWindowSec(sec) {
  chartWinSec = sec;
  [30, 120, 600, 0].forEach((v) => {
    const b = document.getElementById("win" + v);
    if (b) b.classList.toggle("active", v === sec);
  });
  syncScrollerWidth(true);
  renderCharts();
}

function zoomChart(factor) {
  const n = viewFrames.length;
  if (n < 10) return;
  const totalSec = Math.max(10, (derived[n - 1]?.tSec || n * 0.2));
  const curSec = chartWinSec === 0 ? totalSec : chartWinSec;
  const nextSec = Math.max(10, Math.min(totalSec, Math.round(curSec * factor)));
  chartWinSec = nextSec >= totalSec * 0.98 ? 0 : nextSec;
  [30, 120, 600, 0].forEach((v) => {
    const b = document.getElementById("win" + v);
    if (b) b.classList.toggle("active", v === chartWinSec);
  });
  syncScrollerWidth(false);
  renderCharts();
}

function getWindowSampleCount() {
  const n = viewFrames.length;
  if (n <= 2) return n;
  if (chartWinSec === 0) return n;
  const totalSec = Math.max(1, derived[n - 1]?.tSec || n * 0.22);
  const hz = Math.max(1, n / totalSec);
  return Math.max(20, Math.min(n, Math.round(chartWinSec * hz)));
}

function syncScrollerWidth(snapEnd) {
  const sc = document.getElementById("chartScroller");
  const inner = document.getElementById("chartScrollerInner");
  if (!sc || !inner) return;
  const n = viewFrames.length;
  const winN = getWindowSampleCount();
  const baseW = sc.clientWidth || 600;
  const ratio = n > winN && winN > 0 ? n / winN : 1;
  syncingScroll = true;
  inner.style.width = `${Math.max(baseW, Math.round(baseW * ratio))}px`;
  if (snapEnd || (viewMode === "live" && document.getElementById("chkLiveTail")?.checked)) {
    sc.scrollLeft = sc.scrollWidth;
  }
  syncingScroll = false;
  updateWindowFromScroller();
}

function updateWindowFromScroller() {
  const sc = document.getElementById("chartScroller");
  const n = viewFrames.length;
  if (!sc || n === 0) { viewStartIdx = 0; viewEndIdx = 0; return; }
  const winN = getWindowSampleCount();
  const maxScroll = Math.max(0, sc.scrollWidth - sc.clientWidth);
  const frac = maxScroll > 0 ? Math.max(0, Math.min(1, sc.scrollLeft / maxScroll)) : 1;
  viewStartIdx = Math.round(frac * Math.max(0, n - winN));
  viewEndIdx = Math.min(n - 1, viewStartIdx + winN - 1);
}

const scrollerEl = document.getElementById("chartScroller");
if (scrollerEl) {
  scrollerEl.addEventListener("scroll", () => {
    if (syncingScroll) return;
    const maxScroll = Math.max(0, scrollerEl.scrollWidth - scrollerEl.clientWidth);
    const tail = document.getElementById("chkLiveTail");
    if (tail && maxScroll > 20 && scrollerEl.scrollLeft < maxScroll - 24) {
      tail.checked = false;
    }
    updateWindowFromScroller();
    renderCharts();
  });
}

function jumpToFrameIdx(idx) {
  const n = viewFrames.length;
  if (!n) return;
  idx = Math.max(0, Math.min(n - 1, idx));
  const tail = document.getElementById("chkLiveTail");
  if (tail) tail.checked = false;
  if (chartWinSec === 0 && n > 600) {
    chartWinSec = 120;
    [30, 120, 600, 0].forEach((v) => document.getElementById("win" + v)?.classList.toggle("active", v === 120));
    syncScrollerWidth(false);
  }
  const winN = getWindowSampleCount();
  const targetStart = Math.max(0, Math.min(n - winN, idx - Math.floor(winN / 2)));
  const sc = document.getElementById("chartScroller");
  if (sc && n > winN) {
    const maxScroll = Math.max(0, sc.scrollWidth - sc.clientWidth);
    syncingScroll = true;
    sc.scrollLeft = Math.round((targetStart / Math.max(1, n - winN)) * maxScroll);
    syncingScroll = false;
  }
  updateWindowFromScroller();
  setScrubIdx(idx);
  renderCharts();
}

function setScrubIdx(idx) {
  if (idx < 0 || idx >= viewFrames.length) { clearScrub(); return; }
  scrubIdx = idx;
  const f = viewFrames[idx];
  const d = derived[idx];
  const ban = document.getElementById("scrubBanner");
  const lbl = document.getElementById("scrubLabel");
  if (ban) ban.classList.add("on");
  if (lbl) {
    const tsStr = f.rx_ms ? new Date(f.rx_ms).toTimeString().slice(0, 8) : `${(d?.tSec || 0).toFixed(1)}s`;
    lbl.textContent = `📌 ${tsStr} (t=${(d?.tSec || 0).toFixed(1)}s)`;
  }
  updateCardsAt(idx);
  if (map && vehMarker && f.lat && f.lon && Math.abs(f.lat) > 0.1) {
    vehMarker.setLatLng([f.lat, f.lon]);
    map.panTo([f.lat, f.lon], { animate: false });
  }
}

function clearScrub() {
  scrubIdx = -1;
  const ban = document.getElementById("scrubBanner");
  if (ban) ban.classList.remove("on");
  const tip = document.getElementById("chartTip");
  if (tip) tip.style.display = "none";
  refreshActiveDisplay();
  renderCharts();
}

function drawCanvasChart(canvasId, seriesList, padL, padR) {
  const cv = document.getElementById(canvasId);
  if (!cv) return;
  const rect = cv.getBoundingClientRect();
  if (rect.width < 20 || rect.height < 20) return;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const W = Math.round(rect.width * dpr), H = Math.round(rect.height * dpr);
  if (cv.width !== W || cv.height !== H) { cv.width = W; cv.height = H; }
  const ctx = cv.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  const cw = rect.width, ch = rect.height;
  ctx.clearRect(0, 0, cw, ch);

  const padT = 10, padB = 22;
  const pw = Math.max(10, cw - padL - padR), ph = Math.max(10, ch - padT - padB);

  // グリッド + 目盛
  ctx.strokeStyle = "#1b2636";
  ctx.lineWidth = 1;
  ctx.fillStyle = "#64748b";
  ctx.font = "10px monospace";
  for (let i = 0; i <= 4; i++) {
    const y = padT + (ph * i) / 4;
    ctx.beginPath(); ctx.moveTo(padL, y + 0.5); ctx.lineTo(padL + pw, y + 0.5); ctx.stroke();
    const frac = 1 - i / 4;
    if (seriesList[0]) {
      const lv = seriesList[0].min + frac * (seriesList[0].max - seriesList[0].min);
      ctx.fillText(String(Math.round(lv)), 4, y + 3);
    }
  }

  const n = viewFrames.length;
  if (n < 2) {
    ctx.fillStyle = "#64748b"; ctx.font = "12px monospace";
    ctx.fillText("走行データ待機中（上のプルダウンから過去ランを選択、またはCSV読込）", padL + 10, ch / 2);
    return;
  }
  const sIdx = Math.max(0, Math.min(n - 2, viewStartIdx));
  const eIdx = Math.max(sIdx + 1, Math.min(n - 1, viewEndIdx));
  const spanN = eIdx - sIdx;
  const xOf = (idx) => padL + ((idx - sIdx) / spanN) * pw;

  // X軸時間目盛 (6分割)
  for (let k = 0; k <= 5; k++) {
    const idx = Math.round(sIdx + (spanN * k) / 5);
    const x = xOf(idx);
    ctx.strokeStyle = "#141d2b";
    ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
    const f = viewFrames[idx];
    const lbl = f?.rx_ms ? new Date(f.rx_ms).toTimeString().slice(0, 8) : `${(derived[idx]?.tSec || 0).toFixed(0)}s`;
    ctx.fillStyle = "#7f93ad";
    ctx.fillText(lbl, Math.min(cw - 52, Math.max(padL, x - 20)), ch - 6);
  }

  // 遮断イベント赤破線
  ctx.save();
  ctx.setLineDash([4, 3]);
  ctx.strokeStyle = "rgba(239,68,68,0.85)";
  ctx.lineWidth = 1.5;
  for (const t of viewTrips) {
    if (t.idx >= sIdx && t.idx <= eIdx) {
      const x = xOf(t.idx);
      ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
    }
  }
  ctx.restore();

  // 系列描画 (大量サンプル時は最大描画点数へ間引きつつピーク保持)
  const step = Math.max(1, Math.floor(spanN / Math.max(300, Math.floor(pw))));
  for (const ser of seriesList) {
    if (!ser.visible) continue;
    ctx.strokeStyle = ser.color;
    ctx.lineWidth = 1.7;
    ctx.beginPath();
    let started = false;
    const range = Math.max(0.001, ser.max - ser.min);
    for (let i = sIdx; i <= eIdx; i += step) {
      const val = ser.get(i);
      if (val === null || val === undefined || !Number.isFinite(val)) { started = false; continue; }
      const x = xOf(i);
      const y = padT + ph * (1 - Math.max(0, Math.min(1, (val - ser.min) / range)));
      if (!started) { ctx.moveTo(x, y); started = true; } else { ctx.lineTo(x, y); }
    }
    ctx.stroke();
  }

  // スクラブ白縦線
  if (scrubIdx >= sIdx && scrubIdx <= eIdx) {
    const x = xOf(scrubIdx);
    ctx.strokeStyle = "#e6edf5";
    ctx.lineWidth = 1.3;
    ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
  }
}

function renderCharts() {
  updateWindowFromScroller();
  const padL = 42, padR = 14;
  drawCanvasChart("chPower", [
    { visible: seriesVis.spd, color: "#38bdf8", min: 0, max: 50, get: (i) => viewFrames[i].spd },
    { visible: seriesVis.vb,  color: "#f59e0b", min: 0, max: 60, get: (i) => viewFrames[i].vb },
    { visible: seriesVis.ib,  color: "#22c55e", min: 0, max: 25, get: (i) => viewFrames[i].ib },
    { visible: seriesVis.im,  color: "#a78bfa", min: 0, max: 45, get: (i) => viewFrames[i].im },
  ], padL, padR);
  drawCanvasChart("chEff", [
    { visible: seriesVis.sysEff, color: "#a78bfa", min: 0, max: 100, get: (i) => derived[i]?.sysEff },
    { visible: seriesVis.emEff,  color: "#22c55e", min: 0, max: 100, get: (i) => derived[i]?.emEff },
    { visible: seriesVis.brk,    color: "#ef4444", min: 0, max: 120, get: (i) => derived[i]?.brkPct },
    { visible: seriesVis.tf,     color: "#f97316", min: 10, max: 85, get: (i) => viewFrames[i].tf },
  ], padL, padR);

  const lbl = document.getElementById("cRangeLabel");
  if (lbl) {
    const n = viewFrames.length;
    if (n >= 2) {
      const tA = derived[viewStartIdx]?.tSec || 0;
      const tB = derived[viewEndIdx]?.tSec || 0;
      lbl.textContent = `表示: ${tA.toFixed(0)}s〜${tB.toFixed(0)}s (${viewEndIdx - viewStartIdx + 1}/${n}点)`;
    } else {
      lbl.textContent = "0点";
    }
  }
}

// グラフ上のクリック／ドラッグでスクラブ、横ホイールで横スクロール
(function bindChartInteraction() {
  const stage = document.getElementById("chartStage");
  const tip = document.getElementById("chartTip");
  if (!stage) return;
  let scrubbing = false;
  const pickIdx = (clientX) => {
    const rect = stage.getBoundingClientRect();
    const padL = 42, padR = 14;
    const frac = Math.max(0, Math.min(1, (clientX - rect.left - padL) / Math.max(10, rect.width - padL - padR)));
    return Math.round(viewStartIdx + frac * Math.max(0, viewEndIdx - viewStartIdx));
  };
  const showAt = (clientX) => {
    if (viewFrames.length < 2) return;
    const idx = pickIdx(clientX);
    setScrubIdx(idx);
    renderCharts();
    const f = viewFrames[idx], d = derived[idx];
    if (tip && f && d) {
      tip.style.display = "block";
      tip.textContent = `t=${d.tSec.toFixed(1)}s | Spd ${Number(f.spd).toFixed(1)}km/h | Vb ${Number(f.vb).toFixed(1)}V | Ib ${Number(f.ib).toFixed(1)}A | Im ${Number(f.im).toFixed(1)}A | Eff ${d.sysEff !== null ? d.sysEff.toFixed(0) : "--"}% | BRK ${Math.round(d.brkPct)}%`;
    }
  };
  stage.addEventListener("pointerdown", (e) => { scrubbing = true; try { stage.setPointerCapture(e.pointerId); } catch {} showAt(e.clientX); });
  stage.addEventListener("pointermove", (e) => { if (scrubbing) showAt(e.clientX); });
  stage.addEventListener("pointerup", () => { scrubbing = false; });
  stage.addEventListener("pointercancel", () => { scrubbing = false; });
  stage.addEventListener("wheel", (e) => {
    const sc = document.getElementById("chartScroller");
    if (!sc || sc.scrollWidth <= sc.clientWidth) return;
    if (Math.abs(e.deltaX) > 0 || e.shiftKey) {
      e.preventDefault();
      sc.scrollLeft += (Math.abs(e.deltaX) > Math.abs(e.deltaY) ? e.deltaX : e.deltaY);
    }
  }, { passive: false });
})();
window.addEventListener("resize", () => { syncScrollerWidth(false); renderCharts(); });

// ============================================================================
// KPIカード更新・ラップ計測
// ============================================================================
function updateCardsAt(idx) {
  const f = viewFrames[idx], d = derived[idx];
  if (!f) return;
  document.getElementById("cSpd").textContent = Number(f.spd || 0).toFixed(1);
  document.getElementById("cGspd").textContent = Number(f.gspd || 0).toFixed(1);
  document.getElementById("cSat").textContent = f.sat || 0;
  document.getElementById("cVb").textContent = Number(f.vb || 0).toFixed(2);
  document.getElementById("cSoc").textContent = Math.round(f.soc || 0);
  document.getElementById("cIb").textContent = Number(f.ib || 0).toFixed(2);
  document.getElementById("cPwr").textContent = Math.round(f.pwr || 0);
  document.getElementById("cIm").textContent = Number(f.im || 0).toFixed(1);
  document.getElementById("cVm").textContent = Number(f.vm || 0).toFixed(1);
  document.getElementById("cDuty").textContent = Math.round((f.duty || 0) * 100);
  const cSys = document.getElementById("cSysEff");
  if (d && d.sysEff !== null) {
    cSys.textContent = d.sysEff.toFixed(1);
    cSys.style.color = d.sysEff >= 65 ? "var(--ok)" : d.sysEff >= 50 ? "var(--warn)" : "var(--err)";
  } else {
    cSys.textContent = "--";
    cSys.style.color = "var(--muted)";
  }
  document.getElementById("cEmEff").textContent = d && d.emEff !== null ? d.emEff.toFixed(1) : "--";
  document.getElementById("cPmech").textContent = Math.round(d?.pMech || 0);
  document.getElementById("cWh").textContent = Number(f.wh || 0).toFixed(2);
  document.getElementById("cDist").textContent = Number(f.dist || 0).toFixed(2);
  document.getElementById("cAh").textContent = Number(f.ah || 0).toFixed(3);
  document.getElementById("cTf").textContent = Number(f.tf || 0).toFixed(1);
  document.getElementById("cFlt").textContent = f.flt || 0;
  document.getElementById("cThr").textContent = Math.round((f.thr || 0) * 100);
  const brkEl = document.getElementById("cBrk");
  const bp = Math.round(d?.brkPct || 0);
  brkEl.textContent = String(bp);
  brkEl.style.color = bp >= 95 ? "var(--err)" : bp >= 75 ? "var(--warn)" : "var(--ok)";
  document.getElementById("cBrkT").textContent = Math.round(d?.brkTheta || 0);

  const alerts = [];
  if (f.vb > 56.5) alerts.push(`過電圧: ${Number(f.vb).toFixed(1)}V`);
  if (f.tf > 70) alerts.push(`ESC過熱: ${Number(f.tf).toFixed(1)}℃`);
  if (f.flt > 0) alerts.push(`VESC FAULT #${f.flt} (${vescFaultName(f.flt)})`);
  const box = document.getElementById("alertBox");
  box.style.display = alerts.length ? "block" : "none";
  box.textContent = alerts.join(" / ");
}

function refreshActiveDisplay() {
  if (!viewFrames.length) return;
  const idx = scrubIdx >= 0 && scrubIdx < viewFrames.length ? scrubIdx : viewFrames.length - 1;
  updateCardsAt(idx);
}

function fmtTime(ms) {
  const s = ms / 1000;
  return `${String(Math.floor(s / 60)).padStart(2, "0")}:${(s % 60).toFixed(2).padStart(5, "0")}`;
}
function markLap() {
  const now = Date.now();
  if (lapStartMs === null) { lapStartMs = now; renderLaps(); return; }
  lapMarks.push({ ms: now - lapStartMs, idx: Math.max(0, viewFrames.length - 1) });
  lapStartMs = now;
  renderLaps();
}
function clearLaps() { lapMarks = []; lapStartMs = null; renderLaps(); }
function renderLaps() {
  const list = document.getElementById("lapList");
  list.innerHTML = lapMarks.map((l, i) => `<span class="lap-chip" onclick="jumpToFrameIdx(${l.idx})">L${i + 1}: ${fmtTime(l.ms)}</span>`).join("");
  if (lapMarks.length) {
    const msArr = lapMarks.map((x) => x.ms);
    document.getElementById("lapBest").textContent = fmtTime(Math.min(...msArr));
    document.getElementById("lapAvg").textContent = fmtTime(msArr.reduce((a, b) => a + b, 0) / msArr.length);
  } else {
    document.getElementById("lapBest").textContent = "--:--.--";
    document.getElementById("lapAvg").textContent = "--:--.--";
  }
}

// ============================================================================
// ライブ受信・過去セッション全区間ロード・CSV読込＆日時命名保存
// ============================================================================
function matchesVehicle(f) {
  return !selectedVehicle || String(f.vehicle || "KV40-01") === selectedVehicle;
}

function onVehicleFilterChange(veh) {
  selectedVehicle = veh || "";
  localStorage.setItem("kv40_selected_vehicle", selectedVehicle);
  updateDeviceUiLinks();
  if (viewMode === "live") {
    viewFrames = liveFrames.filter(matchesVehicle);
    scrubIdx = -1;
    recomputeDerivedSeries();
    syncScrollerWidth(true);
    renderCharts();
    refreshActiveDisplay();
  }
}

function ingestFrames(frames, persist = true) {
  if (!frames?.length) return;
  let hasNewRun = false;
  for (const f of frames) {
    if (f.run_id && !knownRuns.has(f.run_id)) { knownRuns.add(f.run_id); hasNewRun = true; }
    liveFrames.push(f);
    if (liveFrames.length > MAX_ALL_FRAMES) liveFrames.shift();
  }
  if (persist) {
    saveFramesToIdb(frames, hasNewRun ? () => refreshRuns() : null);
    appendFramesToAutoFile(frames);
  } else if (hasNewRun) {
    refreshRuns();
  }

  if (viewMode === "live") {
    viewFrames = liveFrames.filter(matchesVehicle);
    recomputeDerivedSeries();
    syncScrollerWidth(false);
    renderCharts();
    if (scrubIdx < 0) refreshActiveDisplay();
  }
}

async function onSelectRun(runId) {
  scrubIdx = -1;
  document.getElementById("scrubBanner")?.classList.remove("on");
  if (!runId) {
    viewMode = "live";
    activeRunId = "";
    activeRunLabel = "LIVE";
    document.getElementById("vehName").textContent = selectedVehicle ? `${selectedVehicle} LIVE` : "LIVE";
    viewFrames = liveFrames.filter(matchesVehicle);
    recomputeDerivedSeries();
    syncScrollerWidth(true);
    renderCharts();
    refreshActiveDisplay();
    return;
  }

  viewMode = "run";
  activeRunId = runId;
  activeRunLabel = runId;
  document.getElementById("vehName").textContent = `読込中: ${runId}`;
  let rows = [];
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (base) {
    try {
      const r = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(runId)}`);
      if (r.ok) rows = parseCsvToRows(await r.text());
    } catch {}
  }
  if (!rows.length) rows = await readLocalFrames(runId);

  viewFrames = rows;
  const meta = lastCloudRuns.find((x) => x.run_id === runId);
  document.getElementById("vehName").textContent = meta ? `${formatShortDateTime(meta.start_ms)} ${meta.vehicle}` : runId;
  chartWinSec = 0;
  [30, 120, 600, 0].forEach((v) => document.getElementById("win" + v)?.classList.toggle("active", v === 0));
  recomputeDerivedSeries();
  syncScrollerWidth(false);
  renderCharts();
  refreshActiveDisplay();
}

async function openLocalCsvForAnalysis(files) {
  const f = files?.[0];
  if (!f) return;
  const rows = parseCsvToRows(await f.text());
  if (!rows.length) { alert("有効なKV-40テレメトリCSVではありません"); return; }
  viewMode = "csv";
  activeRunId = "";
  activeRunLabel = f.name.replace(/\.csv$/i, "");
  document.getElementById("runSelect").value = "";
  document.getElementById("vehName").textContent = `CSV: ${activeRunLabel}`;
  viewFrames = rows;
  scrubIdx = -1;
  chartWinSec = 0;
  [30, 120, 600, 0].forEach((v) => document.getElementById("win" + v)?.classList.toggle("active", v === 0));
  recomputeDerivedSeries();
  syncScrollerWidth(false);
  renderCharts();
  refreshActiveDisplay();
}

async function exportCsv() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const runId = document.getElementById("runSelect").value;
  const memo = document.getElementById("exportMemo")?.value || "";
  let csvText = "";
  let startMs = Date.now();
  let vehicle = selectedVehicle || "KV40-01";

  if (runId) {
    const meta = lastCloudRuns.find((r) => r.run_id === runId);
    if (meta) { startMs = Number(meta.start_ms || Date.now()); vehicle = meta.vehicle || vehicle; }
    if (base) {
      try {
        const r = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(runId)}`);
        if (r.ok) csvText = await r.text();
      } catch {}
    }
    if (!csvText) {
      const rows = viewFrames.length && activeRunId === runId ? viewFrames : await readLocalFrames(runId);
      if (rows.length) {
        if (!meta && rows[0].rx_ms) startMs = Number(rows[0].rx_ms);
        csvText = [CSV_COLS.join(","), ...rows.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(","))].join("\n");
      }
    }
  } else {
    const rows = viewFrames.length ? viewFrames : await readLocalFrames("");
    if (rows.length) {
      if (rows[0].rx_ms) startMs = Number(rows[0].rx_ms);
      if (rows[0].vehicle) vehicle = rows[0].vehicle;
      csvText = [CSV_COLS.join(","), ...rows.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(","))].join("\n");
    }
  }

  if (!csvText || csvText.split("\n").length < 2) { alert("保存できる走行データがありません"); return; }
  const fileName = formatRunFileName(runId || (viewMode === "csv" ? activeRunLabel : "live"), startMs, memo, vehicle);
  const blob = new Blob([csvText], { type: "text/csv;charset=utf-8;" });
  const a = document.createElement("a");
  const url = URL.createObjectURL(blob);
  a.href = url; a.download = fileName;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 5000);
}

// ============================================================================
// Worker WebSocket 接続・セッション一覧・DB設定
// ============================================================================
function setWsDot(cls) { document.getElementById("wsDot").className = "dot " + cls; }
function updateCloudConfigUI(cfg) {
  if (!cfg) return;
  if (cfg.persist_mode) {
    cloudPersistMode = cfg.persist_mode;
    const sel = document.getElementById("persistModeSelect");
    if (sel) sel.value = cfg.persist_mode;
  }
  const badge = document.getElementById("cloudQuotaBadge");
  if (badge && typeof cfg.daily_writes === "number") {
    const kUsed = (cfg.daily_writes / 1000).toFixed(1);
    const kLim = Math.round((cfg.daily_limit || 80000) / 1000);
    badge.textContent = `DB: ${kUsed}k/${kLim}k`;
    badge.style.color = cfg.limit_reached ? "var(--err)" : "var(--accent)";
  }
}
async function changePersistMode(mode) {
  if (!urlInput.value.trim()) return;
  try { updateCloudConfigUI(await postWorkerAuthed("/api/config", { persist_mode: mode })); }
  catch (e) {
    if (e.message !== "認証キャンセル") alert(`切替失敗: ${e.message}`);
    document.getElementById("persistModeSelect").value = cloudPersistMode;
  }
}

async function refreshRuns() {
  if (refreshRunsInFlight) return;
  refreshRunsInFlight = true;
  try {
    const sel = document.getElementById("runSelect");
    const prev = sel.value;
    const merged = new Map();
    const base = urlInput.value.trim().replace(/\/+$/, "");
    if (base) {
      try {
        const r = await fetch(base + "/api/runs");
        if (r.ok) {
          const runs = (await r.json()).runs || [];
          lastCloudRuns = runs;
          for (const x of runs) {
            merged.set(x.run_id, {
              run_id: x.run_id, vehicle: x.vehicle || "KV40-01",
              start_ms: Number(x.start_ms || 0), end_ms: Number(x.end_ms || 0),
              batches: Number(x.batches || 0), src: "Cloud",
            });
          }
        }
      } catch {}
    }
    const localRuns = await listLocalRuns();
    for (const lr of localRuns) {
      if (!merged.has(lr.run_id)) {
        merged.set(lr.run_id, {
          run_id: lr.run_id, vehicle: lr.vehicle || "KV40-01",
          start_ms: Number(lr.start_ms || 0), end_ms: Number(lr.end_ms || 0),
          batches: 0, count: lr.count, src: "Local",
        });
      }
    }
    const sorted = [...merged.values()].sort((a, b) => (b.end_ms || 0) - (a.end_ms || 0));
    sel.innerHTML = `<option value="">📡 ライブ監視 (リアルタイム)</option>`;
    for (const r of sorted) {
      knownRuns.add(r.run_id);
      const durMin = r.end_ms > r.start_ms ? Math.max(1, Math.round((r.end_ms - r.start_ms) / 60000)) : 0;
      const driveMark = gdriveSyncedMap.has(r.run_id) ? " ✓Drive" : "";
      const info = r.batches ? `${r.batches}B` : `${r.count || 0}pt`;
      const opt = document.createElement("option");
      opt.value = r.run_id;
      opt.textContent = `${formatShortDateTime(r.start_ms)} (${durMin}m/${info}) ${r.vehicle} [${r.run_id.slice(-6)}]${driveMark}`;
      if (r.run_id === prev) opt.selected = true;
      sel.appendChild(opt);
    }
    renderVehicleFilter();
  } finally {
    refreshRunsInFlight = false;
  }
}

function cleanupWs() {
  if (wsReconnectTimer) { clearTimeout(wsReconnectTimer); wsReconnectTimer = null; }
  if (wsPingTimer) { clearInterval(wsPingTimer); wsPingTimer = null; }
  if (ws) { ws.onopen = ws.onmessage = ws.onerror = ws.onclose = null; try { ws.close(); } catch {} ws = null; }
}

function connectWorker() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) { openModal("connModal"); return; }
  localStorage.setItem("kv40_worker_url", base);
  wsManualClose = false; wsHadError = false;
  cleanupWs();
  setWsDot("warn");
  ws = new WebSocket(base.replace(/^http/, "ws") + "/api/ws");
  ws.onopen = () => {
    setWsDot("ok");
    refreshRuns();
    fetchCloudDevices();
    wsPingTimer = setInterval(() => { if (ws?.readyState === 1) ws.send("ping"); }, 25000);
  };
  ws.onmessage = (ev) => {
    if (ev.data === "pong") return;
    try {
      const msg = JSON.parse(ev.data);
      if (msg.type === "config") updateCloudConfigUI(msg);
      else if (msg.type === "devices" && Array.isArray(msg.devices)) { cloudDevices = msg.devices; renderOtaDevices(); }
      else if (msg.type === "history" && Array.isArray(msg.frames)) ingestFrames(msg.frames, false);
      else if (msg.type === "batch" && Array.isArray(msg.frames)) {
        if (typeof msg.daily_writes === "number") updateCloudConfigUI({ daily_writes: msg.daily_writes, daily_limit: msg.daily_limit });
        ingestFrames(msg.frames, true);
      }
    } catch {}
  };
  ws.onerror = () => { wsHadError = true; setWsDot("err"); };
  ws.onclose = () => {
    if (wsPingTimer) { clearInterval(wsPingTimer); wsPingTimer = null; }
    setWsDot("err");
    if (!wsManualClose) wsReconnectTimer = setTimeout(connectWorker, wsHadError ? 5000 : 2500);
  };
}

if ("serviceWorker" in navigator) navigator.serviceWorker.register("./sw.js").catch(() => {});
updateDeviceUiLinks();
openLocalDb().then(() => {
  refreshRuns();
  if (urlInput.value.trim()) connectWorker();
});
