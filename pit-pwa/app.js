if ("serviceWorker" in navigator) {
  navigator.serviceWorker.register("./sw.js").catch(() => {});
}

const CSV_COLS = [
  "rx_ms", "run_id", "vehicle", "ts", "vb", "ib", "vm", "im", "duty", "pwr",
  "wh", "ah", "soc", "spd", "dist", "tf", "flt",
  "lat", "lon", "gspd", "sat", "ax", "ay", "az", "thr", "mode",
];

// システム効率 η_sys (電池内部発熱込み) 算出定数: Leafbike 14" 48V 1000W FOC実測
const SYS_EFF_KT = 0.53844;
const SYS_EFF_REF_WHEEL_M = 1.115;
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
      if (typeof rebuildViewForVehicle === "function") rebuildViewForVehicle();
    } else {
      rpackInputEl.value = rpackOhm.toFixed(2);
    }
  });
}

function calcSystemEfficiency(f, rpack = rpackOhm) {
  const vb = Number(f.vb) || 0;
  const ib = Number(f.ib) || 0;
  const im = Math.abs(Number(f.im) || 0);
  const vRef = (Number(f.spd) || 0) / 3.6;
  const omega = (2 * Math.PI * vRef) / SYS_EFF_REF_WHEEL_M;
  const pEm = SYS_EFF_KT * im * omega;
  const pIron = SYS_EFF_IRON_C1 * vRef + SYS_EFF_IRON_C2 * vRef * vRef;
  const pMech = Math.max(0, pEm - pIron);
  if (ib >= 1.5 && im > 0.2 && vb >= 5.0 && vRef >= 0.3) {
    const pEsc = vb * ib;
    const pChem = (vb + ib * rpack) * ib;
    const emEff = pEsc > 1 ? Math.max(0, Math.min(99.9, (100 * pMech) / pEsc)) : null;
    const sysEff = pChem > 1 ? Math.max(0, Math.min(99.9, (100 * pMech) / pChem)) : null;
    return { sysEff, emEff, pMech };
  }
  return { sysEff: null, emEff: null, pMech };
}

// --- CP30-BA 流体電磁式ブレーカ 5A固定・超過モデル & 自動学習 ---
let pitBrkCfg = { mode: 0, holdA: 5.0, tauS: 20.0, trip: 760.0, safety: 0.95 };
try {
  const saved = JSON.parse(localStorage.getItem("kv40_pit_brk") || "null");
  if (saved && typeof saved === "object") {
    pitBrkCfg = {
      mode: Number(saved.mode) ? 1 : 0,
      holdA: Math.max(2, Math.min(15, Number(saved.holdA) || 5.0)),
      tauS: Math.max(3, Math.min(180, Number(saved.tauS) || 20.0)),
      trip: Math.max(50, Math.min(5000, Number(saved.trip) || 760.0)),
      safety: Math.max(0.5, Math.min(1.25, Number(saved.safety) || 0.95)),
    };
  }
} catch {}

let pitLiveBrkTheta = 0;
let pitLiveBrkLastTs = null;
let pitLearnCache = null;

function stepBreakerTheta(theta, ib, dt, cfg = pitBrkCfg) {
  const hold = Math.max(1.0, cfg.holdA);
  const tau = Math.max(2.0, cfg.tauS);
  const trip = Math.max(50.0, cfg.trip);
  const ibPos = Math.max(0, Number(ib) || 0);
  let next = theta;
  if (dt > 10) {
    next *= Math.exp(-dt / tau);
    dt = 0.22;
  }
  if (dt <= 0) dt = 0.22;
  if (ibPos > hold) {
    next += (ibPos * ibPos - hold * hold) * dt;
  } else {
    const r = ibPos / hold;
    next *= Math.exp((-dt * Math.max(0, 1 - r * r)) / tau);
  }
  return Math.max(0, Math.min(trip * 1.5, next));
}

function syncPitBrkInputs() {
  const setV = (id, v) => { const e = document.getElementById(id); if (e) e.value = v; };
  setV("pBrkMode", pitBrkCfg.mode ? "1" : "0");
  setV("pBrkSafe", String(Math.round(pitBrkCfg.safety * 100)));
  setV("pBrkHold", pitBrkCfg.holdA.toFixed(1));
  setV("pBrkTau", String(Math.round(pitBrkCfg.tauS)));
  setV("pBrkTrip", String(Math.round(pitBrkCfg.trip)));
  renderPitBrkPreview();
}

function renderPitBrkPreview() {
  const safePct = Math.round(pitBrkCfg.safety * 100);
  const effTrip = pitBrkCfg.trip;
  const blk = effTrip * pitBrkCfg.safety;
  const hold = pitBrkCfg.holdA;
  const lbl = document.getElementById("pBrkSafeLbl");
  if (lbl) lbl.textContent = String(safePct);
  const calcT = (I) => {
    const den = I * I - hold * hold;
    return den > 0.1 ? `${(blk / den).toFixed(1)}s` : "∞";
  };
  const sum = document.getElementById("pitBrkSummary");
  if (sum) sum.textContent = `τ=${Math.round(pitBrkCfg.tauS)}s / θ_trip=${Math.round(effTrip)} / 発動=${safePct}% (12A許容 ${calcT(12)})`;
  const prev = document.getElementById("pitBrkPreview");
  if (prev) prev.textContent = `制限発動 θ=${Math.round(blk)} / ${Math.round(effTrip)} A²s → 冷間許容: 6A:${calcT(6)} | 8A:${calcT(8)} | 10A:${calcT(10)} | 12A:${calcT(12)} | 15A:${calcT(15)} | 20A:${calcT(20)}`;
}

function toggleBrkPanel(forceOpen = null) {
  const p = document.getElementById("pitBrkPanel");
  if (!p) return;
  if (forceOpen === true) p.classList.add("open");
  else if (forceOpen === false) p.classList.remove("open");
  else p.classList.toggle("open");
}

function savePitBrkParams() {
  const num = (id, def) => { const v = parseFloat(document.getElementById(id)?.value); return Number.isFinite(v) ? v : def; };
  pitBrkCfg = {
    mode: Math.round(num("pBrkMode", 0)) ? 1 : 0,
    safety: Math.max(0.5, Math.min(1.25, num("pBrkSafe", 95) / 100)),
    holdA: Math.max(2, Math.min(15, num("pBrkHold", 5.0))),
    tauS: Math.max(3, Math.min(180, num("pBrkTau", 20))),
    trip: Math.max(50, Math.min(5000, num("pBrkTrip", 760))),
  };
  localStorage.setItem("kv40_pit_brk", JSON.stringify(pitBrkCfg));
  renderPitBrkPreview();
  if (typeof rebuildViewForVehicle === "function") rebuildViewForVehicle();
}

function parseCsvToRows(txt) {
  const lines = String(txt || "").trim().split(/\r?\n/);
  if (lines.length < 10) return [];
  const hdr = lines[0].split(",").map((s) => s.trim());
  const iTs = hdr.indexOf("ts"), iVb = hdr.indexOf("vb"), iIb = hdr.indexOf("ib"), iDu = hdr.indexOf("duty"), iSp = hdr.indexOf("spd");
  if (iTs < 0 || iVb < 0 || iIb < 0 || iDu < 0) return [];
  const rows = [];
  for (let k = 1; k < lines.length; k++) {
    const c = lines[k].split(",");
    if (c.length <= Math.max(iTs, iVb, iIb, iDu)) continue;
    rows.push({
      ts: parseFloat(c[iTs]) || 0,
      vb: parseFloat(c[iVb]) || 0,
      ib: parseFloat(c[iIb]) || 0,
      duty: parseFloat(c[iDu]) || 0,
      spd: iSp >= 0 ? (parseFloat(c[iSp]) || 0) : 0,
    });
  }
  return rows;
}

function extractBreakerTripsFromRuns(runs) {
  const trips = [];
  const rSamples = [];
  runs.forEach((run, rIdx) => {
    const rows = run.rows;
    let inTrip = false;
    for (let i = 1; i < rows.length; i++) {
      const di = rows[i].ib - rows[i - 1].ib;
      const dv = rows[i - 1].vb - rows[i].vb;
      if (Math.abs(di) >= 2.5 && rows[i].vb > 20 && rows[i - 1].vb > 20 && rows[i].duty < 0.90) {
        const r = dv / di;
        if (r > 0.2 && r < 5.0) rSamples.push(r);
      }
      if (i >= 2 && i < rows.length - 1) {
        const r0 = rows[i], r1 = rows[i + 1];
        const op0 = r0.ib <= 0.5 && r0.vb < 33 && (r0.duty >= 0.85 || r0.vb < 12);
        const op1 = r1.ib <= 0.5 && r1.vb < 33 && (r1.duty >= 0.85 || r1.vb < 12);
        if (op0 && op1 && !inTrip) {
          let pmax = 0;
          for (let j = Math.max(0, i - 6); j < i; j++) pmax = Math.max(pmax, rows[j].ib);
          if (pmax >= 4.0) {
            trips.push({ id: `${rIdx}:${i}`, rIdx, runName: run.name, idx: i, tsSec: rows[i].ts / 1000, peakIb: pmax, enabled: true });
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
  return { trips, rMed };
}

function fitPitBreakerCache() {
  const stEl = document.getElementById("pitBrkStatus");
  const listEl = document.getElementById("pitBrkTrips");
  if (!pitLearnCache) return;
  const { runs, trips, rMed } = pitLearnCache;
  const activeTrips = trips.filter((t) => t.enabled);
  const hold = pitBrkCfg.holdA;

  if (listEl) {
    listEl.innerHTML = trips.length
      ? trips.map((t, idx) => `<label class="brk-chip"><input type="checkbox" ${t.enabled ? "checked" : ""} onchange="togglePitTrip(${idx}, this.checked)">${escHtml(t.runName)} @${t.tsSec.toFixed(1)}s (pk ${t.peakIb.toFixed(1)}A)</label>`).join("")
      : `<span style="color:var(--muted)">検出された遮断イベント: 0件</span>`;
  }

  if (rMed !== null && Number.isFinite(rMed)) {
    rpackOhm = Number(rMed.toFixed(2));
    localStorage.setItem("kv40_rpack_ohm", rpackOhm.toFixed(2));
    if (rpackInputEl) rpackInputEl.value = rpackOhm.toFixed(2);
  }

  if (activeTrips.length === 0) {
    if (stEl) {
      stEl.style.color = "var(--warn)";
      stEl.textContent = `有効な遮断イベントが0件です（${runs.length}ラン解析済${rMed ? ` / R_pack=${rMed.toFixed(2)}Ω更新` : ""}）。試走で遮断データを含めて再実行してください。`;
    }
    return;
  }

  const evalTau = (tau) => {
    const vals = [];
    let maxSurv = 0;
    runs.forEach((run, rIdx) => {
      const tset = new Set(activeTrips.filter((t) => t.rIdx === rIdx).map((t) => t.idx));
      let th = 0, cool = false;
      for (let i = 0; i < run.rows.length; i++) {
        const r = run.rows[i];
        let dt = i > 0 ? (r.ts - run.rows[i - 1].ts) / 1000 : 0.22;
        if (dt <= 0 || dt > 10) {
          if (dt > 10) th *= Math.exp(-dt / tau);
          dt = 0.22;
        }
        const ib = Math.max(0, r.ib);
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
  syncPitBrkInputs();
  if (typeof rebuildViewForVehicle === "function") rebuildViewForVehicle();
  if (stEl) {
    stEl.style.color = "var(--ok)";
    stEl.textContent = `同定完了 (${runs.length}ラン / 遮断${activeTrips.length}件): τ=${best.tau}s, θ_trip=${Math.round(best.mean)} (CV ${best.cv.toFixed(1)}%, 生存最大 ${Math.round(best.maxSurv)}, 分離 ${best.gap.toFixed(1)}%)${rMed ? ` | R_pack=${rMed.toFixed(2)}Ω` : ""}`;
  }
}

function togglePitTrip(idx, checked) {
  if (!pitLearnCache || !pitLearnCache.trips[idx]) return;
  pitLearnCache.trips[idx].enabled = checked;
  fitPitBreakerCache();
}

async function runPitBreakerLearn(scope) {
  toggleBrkPanel(true);
  const stEl = document.getElementById("pitBrkStatus");
  if (stEl) { stEl.style.color = "var(--warn)"; stEl.textContent = "走行データを読み込み中..."; }
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const selRun = document.getElementById("runSelect")?.value || "";
  const runs = [];
  try {
    if (scope === "selected" && selRun) {
      let rows = [];
      if (base) {
        try {
          const r = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(selRun)}`);
          if (r.ok) rows = parseCsvToRows(await r.text());
        } catch {}
      }
      if (!rows.length) {
        const loc = await readLocalFrames(selRun);
        rows = loc.map((f) => ({ ts: Number(f.ts) || 0, vb: Number(f.vb) || 0, ib: Number(f.ib) || 0, duty: Number(f.duty) || 0, spd: Number(f.spd) || 0 }));
      }
      if (rows.length >= 10) runs.push({ name: selRun, rows });
    } else {
      const targetIds = [];
      if (base && lastCloudRuns.length) {
        for (const cr of lastCloudRuns.slice(0, 20)) targetIds.push(cr.run_id);
      }
      for (const rid of targetIds) {
        try {
          const r = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(rid)}`);
          if (r.ok) {
            const rows = parseCsvToRows(await r.text());
            if (rows.length >= 10) runs.push({ name: rid, rows });
          }
        } catch {}
      }
      if (!runs.length) {
        const localAll = await readLocalFrames("");
        const byRun = new Map();
        for (const f of localAll) {
          const rid = f.run_id || "local";
          if (!byRun.has(rid)) byRun.set(rid, []);
          byRun.get(rid).push({ ts: Number(f.ts) || 0, vb: Number(f.vb) || 0, ib: Number(f.ib) || 0, duty: Number(f.duty) || 0, spd: Number(f.spd) || 0 });
        }
        for (const [name, rows] of byRun.entries()) {
          if (rows.length >= 10) runs.push({ name, rows });
        }
      }
    }
    if (!runs.length) {
      if (stEl) { stEl.style.color = "var(--err)"; stEl.textContent = "解析できる走行データがありません（セッション選択またはCSV読込を使用してください）。"; }
      return;
    }
    const { trips, rMed } = extractBreakerTripsFromRuns(runs);
    pitLearnCache = { runs, trips, rMed };
    fitPitBreakerCache();
  } catch (e) {
    if (stEl) { stEl.style.color = "var(--err)"; stEl.textContent = `学習エラー: ${e.message}`; }
  }
}

async function runPitBreakerLearnCsv(files) {
  if (!files || !files.length) return;
  toggleBrkPanel(true);
  const runs = [];
  for (const f of files) {
    const rows = parseCsvToRows(await f.text());
    if (rows.length >= 10) runs.push({ name: f.name.replace(/\.csv$/i, ""), rows });
  }
  const { trips, rMed } = extractBreakerTripsFromRuns(runs);
  pitLearnCache = { runs, trips, rMed };
  fitPitBreakerCache();
}

async function pushBreakerToDevice() {
  const stEl = document.getElementById("pitBrkStatus");
  const host = normalizeHost(riderIpInput?.value || "");
  if (!host) {
    alert("反映先の機体を選択するか、上の欄にマイコンのLAN IPを入力してください。");
    return;
  }
  const body = {
    brkMode: pitBrkCfg.mode ? 1 : 0,
    brkHoldA: pitBrkCfg.holdA,
    brkTauS: pitBrkCfg.tauS,
    brkTrip: pitBrkCfg.trip,
    brkSafety: pitBrkCfg.safety,
    rpack: rpackOhm,
  };
  if (stEl) { stEl.style.color = "var(--warn)"; stEl.textContent = `http://${host}/api/breaker へ送信中...`; }
  try {
    const r = await fetch(`http://${host}/api/breaker`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    });
    const j = await r.json();
    if (!r.ok || !j.ok) throw new Error(j.msg || `HTTP ${r.status}`);
    if (stEl) {
      stEl.style.color = "var(--ok)";
      stEl.textContent = `機体 (${host}) へ即時反映＆NVS保存完了: mode=${j.brkMode}, τ=${j.brkTauS}s, θ=${Math.round(j.brkTrip)}, 安全率=${Math.round(j.brkSafety * 100)}%, R=${j.rpack}Ω`;
    }
  } catch (e) {
    if (stEl) {
      stEl.style.color = "var(--err)";
      stEl.textContent = `送信失敗 (${e.message}) — HTTPS画面からHTTPローカルIPがブロックされる場合は、機体の「開発UI」タブ2から適用してください。`;
    }
  }
}

syncPitBrkInputs();

// URLフラグメント (#worker=...&key=...) を自動取込してローカル保存し、URL欄から即消去
// (認証キーはサーバーログやRefererへ送られないよう # を優先しつつ、手入力の ? にも対応)
(function bootstrapFromUrlParams() {
  const hashRaw = location.hash ? location.hash.replace(/^#/, "") : "";
  const queryRaw = location.search ? location.search.replace(/^\?/, "") : "";
  const hp = new URLSearchParams(hashRaw);
  const qp = new URLSearchParams(queryRaw);
  const w = (hp.get("worker") || qp.get("worker") || "").trim().replace(/\/+$/, "");
  const k = (hp.get("key") || qp.get("key") || "").trim();
  let consumed = false;
  if (w && /^https?:\/\//i.test(w)) {
    localStorage.setItem("kv40_worker_url", w);
    consumed = true;
  }
  if (k) {
    localStorage.setItem("kv40_ingest_key", k);
    consumed = true;
  }
  if (consumed && history.replaceState) {
    history.replaceState(null, "", location.pathname);
  }
})();

const DEFAULT_WORKER_URL = "";
const urlInput = document.getElementById("workerUrl");
let savedWorkerUrl = localStorage.getItem("kv40_worker_url") || DEFAULT_WORKER_URL;
if (location.protocol === "https:" && /^http:\/\/(localhost|127\.0\.0\.1)/i.test(savedWorkerUrl)) {
  savedWorkerUrl = DEFAULT_WORKER_URL;
  localStorage.setItem("kv40_worker_url", savedWorkerUrl);
}
urlInput.value = savedWorkerUrl;

// --- 機体スイッチャー & ローカル接続 (カードクリックで監視対象を切替 + 開発UIへ遷移) ---
const riderIpInput = document.getElementById("riderIp");
const riderLabelInput = document.getElementById("riderLabel");
let cloudDevices = [];
let savedDevices = [];
let selectedVehicle = localStorage.getItem("kv40_selected_vehicle") || ""; // "" = 全機体
try {
  const raw = JSON.parse(localStorage.getItem("kv40_saved_devices") || "[]");
  if (Array.isArray(raw)) savedDevices = raw.filter((d) => d && d.host);
} catch {
  savedDevices = [];
}
if (riderIpInput) {
  riderIpInput.value = localStorage.getItem("kv40_rider_ip") || "";
  riderIpInput.addEventListener("change", () => {
    localStorage.setItem("kv40_rider_ip", riderIpInput.value.trim());
    renderDeviceList();
  });
}
function normalizeHost(raw) {
  return String(raw || "").trim().replace(/^https?:\/\//i, "").replace(/\/.*$/, "");
}
function openRiderIp(path = "/") {
  if (!riderIpInput) return;
  const host = normalizeHost(riderIpInput.value);
  if (!host) {
    alert("マイコンのLAN IPアドレス（例: 192.168.10.145）を入力または下のカードから選択してください");
    riderIpInput.focus();
    return;
  }
  localStorage.setItem("kv40_rider_ip", host);
  window.open(`http://${host}${path}`, "_blank", "noopener");
}
function saveCurrentDeviceBookmark() {
  if (!riderIpInput) return;
  const host = normalizeHost(riderIpInput.value);
  if (!host) {
    alert("保存するIPまたはホスト名を入力してください");
    riderIpInput.focus();
    return;
  }
  const label = (riderLabelInput?.value || "").trim() || host;
  const idx = savedDevices.findIndex((d) => d.host === host);
  if (idx >= 0) savedDevices[idx].label = label;
  else savedDevices.unshift({ label, host });
  localStorage.setItem("kv40_saved_devices", JSON.stringify(savedDevices));
  localStorage.setItem("kv40_rider_ip", host);
  renderDeviceList();
}
function removeSavedDevice(host, ev) {
  if (ev) ev.stopPropagation();
  savedDevices = savedDevices.filter((d) => d.host !== host);
  localStorage.setItem("kv40_saved_devices", JSON.stringify(savedDevices));
  renderDeviceList();
}
function selectMonitorVehicle(vehicle, host) {
  selectedVehicle = vehicle || "";
  localStorage.setItem("kv40_selected_vehicle", selectedVehicle);
  if (host && riderIpInput) {
    riderIpInput.value = host;
    localStorage.setItem("kv40_rider_ip", host);
  }
  if (riderLabelInput && vehicle) riderLabelInput.value = vehicle;
  renderDeviceList();
  if (typeof rebuildViewForVehicle === "function") rebuildViewForVehicle();
}
function escHtml(s) {
  return String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}
function renderDeviceList() {
  const box = document.getElementById("deviceList");
  if (!box) return;
  const parts = [];

  // 全機体監視チップ
  parts.push(`
    <div class="dev-card${selectedVehicle === "" ? " selected" : ""}" onclick="selectMonitorVehicle('','')">
      <div class="dev-meta">
        <div class="dev-head">全機体モニタ</div>
        <div class="dev-sub">受信データをまとめて表示</div>
      </div>
    </div>
  `);

  for (const d of cloudDevices) {
    const host = normalizeHost(d.ip);
    if (!host) continue;
    const veh = String(d.vehicle || "KV40-01");
    const macTail = String(d.mac || "").replace(/:/g, "").slice(-4) || "----";
    const ageSec = typeof d.age_sec === "number" ? d.age_sec : Math.max(0, Math.round((Date.now() - Number(d.last_seen_ms || 0)) / 1000));
    const online = d.online !== false && ageSec <= 150;
    const dotCls = online ? "ok" : "warn";
    const selCls = selectedVehicle === veh ? " selected" : "";
    const ageStr = ageSec < 60 ? `${ageSec}s前` : `${Math.floor(ageSec / 60)}m前`;
    const ota = d.ota;
    const otaCls = !ota ? "" : (ota.status === "ok" ? "ok" : (ota.status === "error" ? "err" : "warn"));
    const otaTag = ota ? `<span class="chk ${otaCls}" title="${escHtml(ota.msg || "")}">OTA:${escHtml(ota.status)}${ota.version ? "(" + escHtml(ota.version) + ")" : ""}</span>` : "";
    const chks = [
      `<span class="chk ${d.fw ? "ok" : ""}">FW:${escHtml(d.fw || "<=v1.6.0")}</span>`,
      `<span class="chk ${d.vesc ? "ok" : "warn"}">VESC:${d.vesc ? "OK" : "NO"}</span>`,
      `<span class="chk ${d.cam ? "ok" : "err"}">CAM:${d.cam ? "OK" : "ERR"}</span>`,
      `<span class="chk ${d.imu ? "ok" : "err"}">IMU:${d.imu ? "OK" : "ERR"}</span>`,
      `<span class="chk ${d.gps ? "ok" : ""}">GPS:${d.gps ? `FIX(${d.sat || 0})` : `0`}</span>`,
      d.heap ? `<span class="chk">HEAP:${d.heap}K</span>` : "",
      otaTag,
    ].join("");
    parts.push(`
      <div class="dev-card${selCls}" onclick="selectMonitorVehicle('${escHtml(veh)}','${escHtml(host)}')" title="クリックでピット監視対象を ${escHtml(veh)} に切替">
        <div class="dev-meta">
          <div class="dev-head"><i class="dot ${dotCls}"></i>${escHtml(veh)} [${escHtml(macTail)}] · ${escHtml(host)}</div>
          <div class="dev-sub">LAN:${escHtml(d.ssid || "--")} (${d.rssi ?? 0}dBm) | AP:${escHtml(d.ap_ssid || "--")} | ${ageStr}</div>
          <div class="dev-chk">${chks}</div>
        </div>
        <div class="dev-acts" onclick="event.stopPropagation()">
          <a href="http://${escHtml(host)}/" target="_blank" rel="noopener">開発UI</a>
        </div>
      </div>
    `);
  }

  for (const s of savedDevices) {
    const host = normalizeHost(s.host);
    if (!host) continue;
    const lbl = String(s.label || host);
    const selCls = selectedVehicle === lbl ? " selected" : "";
    parts.push(`
      <div class="dev-card${selCls}" onclick="selectMonitorVehicle('${escHtml(lbl)}','${escHtml(host)}')">
        <div class="dev-meta">
          <div class="dev-head">★ ${escHtml(lbl)}</div>
          <div class="dev-sub">${escHtml(host)} (手動保存)</div>
        </div>
        <div class="dev-acts" onclick="event.stopPropagation()">
          <a href="http://${escHtml(host)}/" target="_blank" rel="noopener">開発UI</a>
          <button class="del" onclick="removeSavedDevice('${escHtml(host)}', event)" title="削除">×</button>
        </div>
      </div>
    `);
  }

  box.innerHTML = parts.join("");
  syncOtaTargetSelect();
}

let cachedReleases = [];

function resolveOtaTargetDevice() {
  if (!Array.isArray(cloudDevices) || cloudDevices.length === 0) return null;
  if (selectedVehicle) {
    const byVeh = cloudDevices.find((d) => d.vehicle === selectedVehicle && d.mac);
    if (byVeh) return byVeh;
  }
  const onlineDevs = cloudDevices.filter((d) => d.online && d.mac);
  if (onlineDevs.length === 1) return onlineDevs[0];
  if (cloudDevices.length === 1 && cloudDevices[0].mac) return cloudDevices[0];
  return null;
}

function toggleOtaAdvanced() {
  const el = document.getElementById("otaAdvanced");
  const btn = document.getElementById("btnOtaAdv");
  if (!el) return;
  const open = el.style.display === "none";
  el.style.display = open ? "flex" : "none";
  if (btn) btn.textContent = open ? "詳細 ▴" : "詳細 ▾";
}

async function copyShareLink() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) {
    alert("先に Worker URL を入力してください");
    return;
  }
  let key = localStorage.getItem("kv40_ingest_key") || "";
  if (!key) {
    const entered = prompt("チーム共有リンクに埋め込む認証キー (X-KV40-Key) を入力してください:\n※空欄のままOKすると Worker URL のみ埋め込みます");
    if (entered === null) return;
    key = entered.trim();
    if (key) localStorage.setItem("kv40_ingest_key", key);
  }
  const params = new URLSearchParams();
  params.set("worker", base);
  if (key) params.set("key", key);
  const shareUrl = `${location.origin}${location.pathname}#${params.toString()}`;
  try {
    await navigator.clipboard.writeText(shareUrl);
    setOtaStatus("チーム専用リンク（#worker & #key）をコピーしました。ブックマークやQRで共有できます", "var(--ok)");
  } catch {
    prompt("以下のチーム専用リンクをコピーしてください:", shareUrl);
  }
}

function syncOtaTargetSelect() {
  const badge = document.getElementById("otaSelectedBadge");
  const active = resolveOtaTargetDevice();
  if (badge) {
    if (active) {
      const tail = String(active.mac).replace(/:/g, "").slice(-4);
      const fwStr = active.fw || "<=v1.6.0";
      badge.textContent = `${active.vehicle || "KV40"} [${tail}] · ${fwStr} (${active.online ? "ONLINE" : "OFFLINE"})`;
      badge.style.color = active.online ? "var(--ok)" : "var(--warn)";
    } else if (cloudDevices.length > 1) {
      badge.textContent = "上のカードで機体を選択";
      badge.style.color = "var(--warn)";
    } else {
      badge.textContent = "機体待機中";
      badge.style.color = "var(--muted)";
    }
  }

  const stEl = document.getElementById("otaRemoteStatus");
  if (stEl && active && active.ota) {
    stEl.textContent = `[${active.vehicle}] ${active.ota.version || ""} ${active.ota.status}: ${active.ota.msg || ""}`;
    stEl.style.color = active.ota.status === "ok" ? "var(--ok)" : (active.ota.status === "error" ? "var(--err)" : "var(--warn)");
  }
}

function setOtaStatus(msg, color = "") {
  const el = document.getElementById("otaRemoteStatus");
  if (!el) return;
  el.textContent = msg;
  el.style.color = color || "var(--muted)";
}

const GITHUB_RELEASES_API = "https://api.github.com/repos/kuronos357/kv40-vesc-telemetry/releases?per_page=10";

async function fetchGithubReleases(forceRefresh = false) {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const sel = document.getElementById("otaReleaseSelect");
  if (!sel) return [];
  let items = [];
  // 1. ブラウザから直接 GitHub Releases API を取得 (Worker共有IPのレート制限を回避)
  try {
    const r = await fetch(GITHUB_RELEASES_API, {
      headers: { Accept: "application/vnd.github+json" },
      cache: forceRefresh ? "no-store" : "default",
    });
    if (r.ok) {
      const raw = await r.json();
      for (const rel of raw || []) {
        if (rel.draft) continue;
        const bin = (rel.assets || []).find((a) => String(a.name || "").endsWith(".bin"));
        if (!bin || !bin.browser_download_url) continue;
        items.push({
          tag: rel.tag_name || "",
          name: rel.name || rel.tag_name || "",
          published_at: rel.published_at || "",
          bin_name: bin.name || "firmware.bin",
          bin_url: bin.browser_download_url,
          size: Number(bin.size || 0),
        });
      }
    }
  } catch {
    // Workerフォールバックへ
  }
  // 2. フォールバック: Worker /api/releases
  if (items.length === 0 && base) {
    try {
      const qs = forceRefresh ? "?refresh=1" : "";
      const r = await fetch(base + "/api/releases" + qs);
      if (r.ok) {
        const data = await r.json();
        if (Array.isArray(data.releases)) items = data.releases;
      }
    } catch {
      // 無視
    }
  }
  if (items.length > 0 || cachedReleases.length === 0) {
    cachedReleases = items;
  }
  sel.innerHTML = `<option value="">GitHub Release を選択 (${cachedReleases.length}件)</option>`;
  for (const rel of cachedReleases) {
    const opt = document.createElement("option");
    opt.value = rel.bin_url;
    const kb = rel.size ? ` (${Math.round(rel.size / 1024)}KB)` : "";
    opt.textContent = `${rel.tag || rel.name}${kb}`;
    opt.dataset.ver = rel.tag || rel.name || "release";
    sel.appendChild(opt);
  }
  return cachedReleases;
}

function compareSemver(a, b) {
  const pa = String(a || "").replace(/^v/i, "").split(".").map((n) => parseInt(n, 10) || 0);
  const pb = String(b || "").replace(/^v/i, "").split(".").map((n) => parseInt(n, 10) || 0);
  const len = Math.max(pa.length, pb.length, 3);
  for (let i = 0; i < len; i++) {
    const va = pa[i] || 0;
    const vb = pb[i] || 0;
    if (va !== vb) return va > vb ? 1 : -1;
  }
  return 0;
}

async function checkAndPromptFirmwareUpdate() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) { alert("Worker URL を設定してください"); return; }
  const dev = resolveOtaTargetDevice();
  if (!dev || !dev.mac) {
    alert("上のカードから更新対象の機体を選択してください");
    return;
  }
  const mac = dev.mac;
  const label = `${dev.vehicle || "KV40"} [${mac.replace(/:/g, "").slice(-4)}]`;
  setOtaStatus(`${label}: GitHub Releases の最新を確認中...`, "var(--warn)");

  const rels = await fetchGithubReleases(true);
  if (!rels || rels.length === 0) {
    setOtaStatus("GitHub Releases に firmware.bin が見つかりませんでした", "var(--err)");
    return;
  }
  const latest = rels[0];
  const latestTag = latest.tag || latest.name || "";
  const curFw = String(dev?.fw || "").trim();
  const isNewer = !curFw || compareSemver(latestTag, curFw) > 0;

  if (!isNewer) {
    setOtaStatus(`${label} は最新です (${curFw})`, "var(--ok)");
    return;
  }

  const kb = latest.size ? `${Math.round(latest.size / 1024)} KB` : "サイズ不明";
  const pub = latest.published_at ? new Date(latest.published_at).toLocaleString("ja-JP") : "";
  const curLabel = curFw || "v1.6.0以前 (バージョン未報告)";
  const msg =
    `新しいファームウェアが利用可能です。\n\n` +
    `対象機体: ${label}\n` +
    `現在バージョン: ${curLabel}\n` +
    `最新バージョン: ${latestTag} (${kb}${pub ? " / " + pub : ""})\n\n` +
    `このまま遠隔OTAアップデートを開始しますか？\n` +
    `※停車中のみ自動実行され、起動失敗時は旧ファームへ自動ロールバックされます。`;

  if (!confirm(msg)) {
    setOtaStatus(`更新あり (${curLabel} → ${latestTag}) / ユーザー取消`, "var(--muted)");
    return;
  }

  try {
    setOtaStatus(`${label} へ ${latestTag} の遠隔OTA指令を送信中...`, "var(--warn)");
    await postWorkerAuthed("/api/ota_cmd", { mac, url: latest.bin_url, version: latestTag });
    setOtaStatus(`${label} へ ${latestTag} を予約完了（最大60秒以内に自動書込開始）`, "var(--ok)");
    fetchCloudDevices();
  } catch (e) {
    setOtaStatus(`送信失敗: ${e.message}`, "var(--err)");
  }
}

function onSelectOtaRelease(url) {
  const inp = document.getElementById("otaBinUrl");
  if (inp && url) inp.value = url;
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

async function uploadDirectRemoteOta() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const dev = resolveOtaTargetDevice();
  const mac = dev?.mac || "";
  const fileInp = document.getElementById("otaBinFile");
  const file = fileInp?.files?.[0];
  if (!base) { alert("Worker URL を設定してください"); return; }
  if (!mac) { alert("上のカードから送信先の機体を選択してください"); return; }
  if (!file) { alert("アップロードする firmware.bin を選択してください"); fileInp?.focus(); return; }
  const label = dev ? `${dev.vehicle} [${mac.replace(/:/g, "").slice(-4)}]` : mac;
  const kb = Math.round(file.size / 1024);
  if (!confirm(`${label} へ ${file.name} (${kb} KB) を直接アップロードして遠隔OTAを実行しますか？\n※マイコンの書込完了までこの画面を開いたままにしてください。`)) return;

  let key = localStorage.getItem("kv40_ingest_key") || "";
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const qs = `?mac=${encodeURIComponent(mac)}&version=${encodeURIComponent(file.name.slice(0, 28))}`;
      setOtaStatus(`アップロード中: 0% (${kb} KB)...`, "var(--warn)");
      const res = await new Promise((resolve, reject) => {
        const xhr = new XMLHttpRequest();
        xhr.open("POST", base + "/api/ota_upload" + qs, true);
        xhr.setRequestHeader("Content-Type", "application/octet-stream");
        xhr.setRequestHeader("X-KV40-Key", key);
        xhr.upload.onprogress = (e) => {
          if (e.lengthComputable) {
            const pct = Math.round((e.loaded * 100) / e.total);
            setOtaStatus(`アップロード中: ${pct}% (${Math.round(e.loaded / 1024)}/${kb} KB)`, "var(--warn)");
          }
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
      if (res.status < 200 || res.status >= 300 || !data.ok) {
        throw new Error(data.error || `HTTP ${res.status}`);
      }
      setOtaStatus(`${label} へ直送信予約完了（最大60秒以内に自動書込開始）`, "var(--ok)");
      fetchCloudDevices();
      return;
    } catch (e) {
      setOtaStatus(`直送信失敗: ${e.message}`, "var(--err)");
      return;
    }
  }
}

async function sendRemoteOta() {
  const dev = resolveOtaTargetDevice();
  const mac = dev?.mac || "";
  const url = (document.getElementById("otaBinUrl")?.value || "").trim();
  if (!mac) { alert("上のカードから送信先の機体を選択してください"); return; }
  if (!url) { alert("GitHub Release を選択するか、GitHub の firmware.bin URL を入力してください"); return; }
  const sel = document.getElementById("otaReleaseSelect");
  const ver = sel?.selectedOptions?.[0]?.dataset?.ver || "custom";
  const label = dev ? `${dev.vehicle} [${mac.replace(/:/g, "").slice(-4)}]` : mac;
  if (!confirm(`${label} へインターネット経由で遠隔OTA（${ver}）を送信しますか？\n※停車中のみ自動実行され、失敗時は旧ファームへ自動ロールバックされます。`)) return;
  try {
    setOtaStatus("遠隔OTA指令を送信中...", "var(--warn)");
    await postWorkerAuthed("/api/ota_cmd", { mac, url, version: ver });
    setOtaStatus(`${label} へ予約完了（次回生存報告・最大60秒以内に自動開始）`, "var(--ok)");
    fetchCloudDevices();
  } catch (e) {
    setOtaStatus(`送信失敗: ${e.message}`, "var(--err)");
  }
}

async function cancelRemoteOta() {
  const dev = resolveOtaTargetDevice();
  const mac = dev?.mac || "";
  if (!mac) { alert("上のカードから対象機体を選択してください"); return; }
  try {
    await postWorkerAuthed("/api/ota_cmd", { mac, cancel: true });
    setOtaStatus("遠隔OTA指令を取り消しました");
    fetchCloudDevices();
  } catch (e) {
    setOtaStatus(`取消失敗: ${e.message}`, "var(--err)");
  }
}
async function fetchCloudDevices() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) {
    renderDeviceList();
    return;
  }
  try {
    const r = await fetch(base + "/api/devices");
    if (r.ok) {
      const data = await r.json();
      if (Array.isArray(data.devices)) {
        cloudDevices = data.devices;
        renderDeviceList();
      }
    }
  } catch {
    renderDeviceList();
  }
}
renderDeviceList();
setInterval(renderDeviceList, 15000);

let ws = null;
let wsReconnectTimer = null;
let wsPingTimer = null;
let wsManualClose = false;
let wsHadError = false;
let demoTimer = null;
let allFrames = [];
let lapMarks = [];
let lapStartMs = null;
let lastRxMs = 0;
let lowVoltWarn = 0;
let cloudPersistMode = "auto";
const knownRuns = new Set();
let refreshRunsInFlight = false;
let lastCloudRuns = [];

// --- Google Drive 長期保存 (GIS OAuth2 + drive.file 最小権限・セッション単位差分同期) ---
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
if (gdriveOriginHint) {
  gdriveOriginHint.textContent = location.origin || "https://kv40-pit-monitor.pages.dev";
}
let gdriveTokenClient = null;
let gdriveAccessToken = "";
let gdriveTokenExpiresAt = 0;
let gdriveUserLabel = "";
let gdriveFolderId = "";
let gdriveSyncInFlight = false;
const gdriveSyncedMap = new Map(); // run_id -> { fileId, name, batches, localCount, endMs }

function setDriveStatus(msg, color = "") {
  const el = document.getElementById("gdriveStatus");
  if (!el) return;
  el.textContent = msg;
  el.style.color = color || "var(--muted)";
}

function updateDriveFolderLink(folderId) {
  const a = document.getElementById("gdriveFolderLink");
  if (!a) return;
  if (folderId) {
    a.href = `https://drive.google.com/drive/folders/${folderId}`;
    a.style.display = "inline";
  } else {
    a.style.display = "none";
  }
}

function updateDriveButtons() {
  const connected = Boolean(gdriveAccessToken && Date.now() < gdriveTokenExpiresAt - 15000);
  const btnAuth = document.getElementById("btnGdriveAuth");
  const btnOut = document.getElementById("btnGdriveSignOut");
  const btnSync = document.getElementById("btnGdriveSync");
  if (btnAuth) btnAuth.textContent = connected ? "再認証" : "Google連携";
  if (btnOut) btnOut.style.display = connected ? "inline-block" : "none";
  if (btnSync) btnSync.disabled = !connected || gdriveSyncInFlight;
}

function toggleDriveHelp(forceOpen) {
  const el = document.getElementById("gdriveHelp");
  if (!el) return;
  if (typeof forceOpen === "boolean") {
    el.style.display = forceOpen ? "block" : "none";
  } else {
    el.style.display = el.style.display === "block" ? "none" : "block";
  }
}

function requestGoogleToken(promptMode = "") {
  return new Promise((resolve, reject) => {
    const cid = (gdriveClientIdInput?.value || "").trim();
    if (!cid) {
      toggleDriveHelp(true);
      gdriveClientIdInput?.focus();
      return reject(new Error("OAuth Client ID を入力してください"));
    }
    localStorage.setItem("kv40_gdrive_client_id", cid);
    if (!window.google || !google.accounts || !google.accounts.oauth2) {
      return reject(new Error("Google認証スクリプト読込中またはオフラインです"));
    }
    gdriveTokenClient = google.accounts.oauth2.initTokenClient({
      client_id: cid,
      scope: GDRIVE_SCOPE,
      callback: (resp) => {
        if (resp.error) {
          return reject(new Error(resp.error_description || resp.error));
        }
        gdriveAccessToken = resp.access_token;
        gdriveTokenExpiresAt = Date.now() + Math.max(60, Number(resp.expires_in || 3600)) * 1000;
        resolve(gdriveAccessToken);
      },
      error_callback: (err) => {
        reject(new Error(err?.message || err?.type || "Google認証がキャンセルされました"));
      },
    });
    gdriveTokenClient.requestAccessToken({ prompt: promptMode });
  });
}

async function gdriveFetch(url, options = {}) {
  if (!gdriveAccessToken || Date.now() >= gdriveTokenExpiresAt - 15000) {
    throw new Error("Googleアクセストークンの期限切れです。再認証してください");
  }
  const headers = new Headers(options.headers || {});
  headers.set("Authorization", `Bearer ${gdriveAccessToken}`);
  const res = await fetch(url, { ...options, headers });
  if (res.status === 401) {
    gdriveAccessToken = "";
    gdriveTokenExpiresAt = 0;
    updateDriveButtons();
    throw new Error("Google認証が失効しました。再度「Google連携」を押してください");
  }
  if (!res.ok) {
    const txt = await res.text().catch(() => "");
    throw new Error(`Drive API HTTP ${res.status}: ${txt.slice(0, 140)}`);
  }
  return res;
}

async function ensureDriveFolder() {
  if (gdriveFolderId) return gdriveFolderId;
  const q = encodeURIComponent(
    `name='${GDRIVE_FOLDER_NAME}' and mimeType='application/vnd.google-apps.folder' and trashed=false`
  );
  const res = await gdriveFetch(
    `https://www.googleapis.com/drive/v3/files?q=${q}&fields=files(id,name)&pageSize=5`
  );
  const data = await res.json();
  if (data.files && data.files.length > 0) {
    gdriveFolderId = data.files[0].id;
    updateDriveFolderLink(gdriveFolderId);
    return gdriveFolderId;
  }
  const createRes = await gdriveFetch("https://www.googleapis.com/drive/v3/files?fields=id,name", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      name: GDRIVE_FOLDER_NAME,
      mimeType: "application/vnd.google-apps.folder",
    }),
  });
  const created = await createRes.json();
  gdriveFolderId = created.id;
  updateDriveFolderLink(gdriveFolderId);
  return gdriveFolderId;
}

async function refreshDriveInventory() {
  const folderId = await ensureDriveFolder();
  gdriveSyncedMap.clear();
  let pageToken = "";
  do {
    const q = encodeURIComponent(`'${folderId}' in parents and trashed=false`);
    const pt = pageToken ? `&pageToken=${encodeURIComponent(pageToken)}` : "";
    const res = await gdriveFetch(
      `https://www.googleapis.com/drive/v3/files?q=${q}&pageSize=1000&fields=nextPageToken,files(id,name,size,appProperties,modifiedTime)${pt}`
    );
    const data = await res.json();
    for (const f of data.files || []) {
      const props = f.appProperties || {};
      const rid = props.kv40_run_id;
      if (!rid) continue;
      gdriveSyncedMap.set(rid, {
        fileId: f.id,
        name: f.name,
        batches: Number(props.kv40_batches || 0),
        localCount: Number(props.kv40_local_count || 0),
        endMs: Number(props.kv40_end_ms || 0),
      });
    }
    pageToken = data.nextPageToken || "";
  } while (pageToken);
}

async function connectGoogleDrive() {
  try {
    setDriveStatus("Googleアカウント認証中...", "var(--warn)");
    await requestGoogleToken(gdriveAccessToken ? "" : "select_account");
    const aboutRes = await gdriveFetch(
      "https://www.googleapis.com/drive/v3/about?fields=user(displayName,emailAddress)"
    );
    const about = await aboutRes.json();
    gdriveUserLabel = about?.user?.emailAddress || about?.user?.displayName || "Google連携済";
    gdriveFolderId = "";
    await refreshDriveInventory();
    updateDriveButtons();
    setDriveStatus(`連携済: ${gdriveUserLabel} (Drive保存済: ${gdriveSyncedMap.size}セッション)`, "var(--ok)");
    refreshRuns();
  } catch (err) {
    updateDriveButtons();
    setDriveStatus(`連携エラー: ${err.message}`, "var(--err)");
  }
}

function disconnectGoogleDrive() {
  const tok = gdriveAccessToken;
  gdriveAccessToken = "";
  gdriveTokenExpiresAt = 0;
  gdriveUserLabel = "";
  gdriveFolderId = "";
  gdriveSyncedMap.clear();
  updateDriveFolderLink("");
  updateDriveButtons();
  setDriveStatus("Google連携を解除しました");
  refreshRuns();
  if (tok && window.google?.accounts?.oauth2?.revoke) {
    try { google.accounts.oauth2.revoke(tok, () => {}); } catch {}
  }
}

function formatRunFileName(runId, startMs) {
  const d = startMs > 0 ? new Date(startMs) : new Date();
  const pad = (n) => String(n).padStart(2, "0");
  const stamp = `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}_${pad(d.getHours())}${pad(d.getMinutes())}`;
  const safeId = String(runId).replace(/[^a-zA-Z0-9._-]/g, "_");
  return `${stamp}_${safeId}.csv`;
}

async function uploadCsvToDrive({ fileId, folderId, fileName, csvText, appProperties }) {
  const boundary = `kv40_boundary_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 8)}`;
  const metadata = fileId
    ? { name: fileName, appProperties }
    : { name: fileName, parents: [folderId], mimeType: "text/csv", appProperties };
  const body =
    `--${boundary}\r\n` +
    `Content-Type: application/json; charset=UTF-8\r\n\r\n` +
    `${JSON.stringify(metadata)}\r\n` +
    `--${boundary}\r\n` +
    `Content-Type: text/csv; charset=UTF-8\r\n\r\n` +
    `${csvText}\r\n` +
    `--${boundary}--`;
  const url = fileId
    ? `https://www.googleapis.com/upload/drive/v3/files/${encodeURIComponent(fileId)}?uploadType=multipart&fields=id,name,appProperties`
    : `https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id,name,appProperties`;
  const res = await gdriveFetch(url, {
    method: fileId ? "PATCH" : "POST",
    headers: { "Content-Type": `multipart/related; boundary=${boundary}` },
    body,
  });
  return await res.json();
}

async function syncSessionsToDrive() {
  if (gdriveSyncInFlight) return;
  if (!gdriveAccessToken || Date.now() >= gdriveTokenExpiresAt - 15000) {
    await connectGoogleDrive();
    if (!gdriveAccessToken) return;
  }
  gdriveSyncInFlight = true;
  updateDriveButtons();
  try {
    setDriveStatus("Drive保存済みセッションと差分照合中...", "var(--warn)");
    const folderId = await ensureDriveFolder();
    await refreshDriveInventory();

    // 1. クラウド側セッション一覧 (runs_meta 経由で低 rows_read)
    const base = urlInput.value.trim().replace(/\/+$/, "");
    let cloudRuns = [];
    if (base) {
      try {
        const r = await fetch(base + "/api/runs");
        if (r.ok) {
          const data = await r.json();
          cloudRuns = data.runs || [];
          lastCloudRuns = cloudRuns;
        }
      } catch {
        // オフライン時はローカルのみ対象
      }
    }

    // 2. ローカル専用セッション一覧
    const cloudIdSet = new Set(cloudRuns.map((x) => x.run_id));
    const localRuns = (await listLocalRuns()).filter((lr) => !cloudIdSet.has(lr.run_id));

    const tasks = [];
    let skipped = 0;

    for (const run of cloudRuns) {
      const existing = gdriveSyncedMap.get(run.run_id);
      if (existing && existing.batches >= Number(run.batches || 0)) {
        skipped++;
      } else {
        tasks.push({ kind: "cloud", run, existing });
      }
    }
    for (const lr of localRuns) {
      const existing = gdriveSyncedMap.get(lr.run_id);
      if (existing && existing.localCount >= Number(lr.count || 0)) {
        skipped++;
      } else {
        tasks.push({ kind: "local", run: lr, existing });
      }
    }

    if (tasks.length === 0) {
      setDriveStatus(
        `${gdriveUserLabel}: すべて最新で保存済 (変更なし ${skipped}件 / 計 ${gdriveSyncedMap.size}件)`,
        "var(--ok)"
      );
      return;
    }

    let created = 0;
    let updated = 0;
    for (let i = 0; i < tasks.length; i++) {
      const t = tasks[i];
      const rid = t.run.run_id;
      setDriveStatus(`Drive差分保存中 (${i + 1}/${tasks.length}): ${rid} ...`, "var(--accent)");

      let csvText = "";
      let props = {};
      if (t.kind === "cloud") {
        const res = await fetch(`${base}/api/export.csv?run_id=${encodeURIComponent(rid)}`);
        if (!res.ok) throw new Error(`CSV取得失敗 (${rid}): HTTP ${res.status}`);
        csvText = await res.text();
        props = {
          kv40_run_id: rid,
          kv40_batches: String(t.run.batches || 0),
          kv40_end_ms: String(t.run.end_ms || 0),
          kv40_source: "cloud",
        };
      } else {
        const rows = await readLocalFrames(rid);
        csvText = [
          CSV_COLS.join(","),
          ...rows.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(",")),
        ].join("\n");
        props = {
          kv40_run_id: rid,
          kv40_batches: "0",
          kv40_local_count: String(t.run.count || rows.length),
          kv40_end_ms: String(t.run.end_ms || 0),
          kv40_source: "local",
        };
      }

      const fileName = formatRunFileName(rid, t.run.start_ms || 0);
      const saved = await uploadCsvToDrive({
        fileId: t.existing?.fileId || "",
        folderId,
        fileName,
        csvText,
        appProperties: props,
      });
      gdriveSyncedMap.set(rid, {
        fileId: saved.id,
        name: saved.name || fileName,
        batches: Number(props.kv40_batches || 0),
        localCount: Number(props.kv40_local_count || 0),
        endMs: Number(props.kv40_end_ms || 0),
      });
      if (t.existing?.fileId) updated++;
      else created++;
    }

    setDriveStatus(
      `${gdriveUserLabel}: 同期完了 (新規 ${created}件 / 更新 ${updated}件 / スキップ ${skipped}件)`,
      "var(--ok)"
    );
    refreshRuns();
  } catch (err) {
    setDriveStatus(`Drive同期エラー: ${err.message}`, "var(--err)");
  } finally {
    gdriveSyncInFlight = false;
    updateDriveButtons();
  }
}

async function deleteSelectedCloudRun() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const runId = document.getElementById("runSelect").value;
  if (!base) {
    alert("Worker URL を入力してください");
    return;
  }
  if (!runId) {
    alert("削除する個別セッションをドロップダウンから選択してください（全セッション選択状態では削除できません）");
    return;
  }
  const cloudMeta = lastCloudRuns.find((r) => r.run_id === runId);
  const driveMeta = gdriveSyncedMap.get(runId);
  const backedUp = Boolean(
    driveMeta && cloudMeta && driveMeta.batches >= Number(cloudMeta.batches || 0)
  );
  const warnText = backedUp
    ? `Google Drive に最新状態で保存済みです（${driveMeta.name}）。`
    : "警告: Google Drive への退避が未確認または最新ではありません。";
  if (!confirm(`セッション「${runId}」を Cloudflare DB から削除しますか？\n\n${warnText}\n※削除すると Cloudflare 上からは復元できません。`)) {
    return;
  }

  let key = localStorage.getItem("kv40_ingest_key") || "";
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const r = await fetch(base + "/api/delete_run", {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "X-KV40-Key": key,
        },
        body: JSON.stringify({ run_id: runId }),
      });
      if (r.status === 401 && attempt === 0) {
        const entered = prompt("Worker 認証キー (X-KV40-Key) を入力してください:");
        if (!entered) return;
        key = entered.trim();
        localStorage.setItem("kv40_ingest_key", key);
        continue;
      }
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      const resData = await r.json();
      updateCloudConfigUI(resData);
      document.getElementById("runSelect").value = "";
      await refreshRuns();
      setDriveStatus(
        `Cloud削除完了: ${runId} (${resData.deleted_batches || 0} batches 削除)`,
        "var(--warn)"
      );
      return;
    } catch (err) {
      alert(`Cloudセッション削除に失敗しました: ${err.message}`);
      return;
    }
  }
}

// --- IndexedDB (全端末・無操作でローカル自動永続保存) ---
let idb = null;
let localCount = 0;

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
    req.onsuccess = (e) => {
      idb = e.target.result;
      updateLocalStats();
      resolve(idb);
    };
    req.onerror = () => resolve(null);
  });
}

function saveFramesToIdb(frames, onSaved) {
  if (!idb || !frames || frames.length === 0) {
    if (onSaved) onSaved();
    return;
  }
  const tx = idb.transaction("frames", "readwrite");
  const store = tx.objectStore("frames");
  for (const f of frames) {
    store.add({ ...f, run_id: f.run_id || "local-session" });
  }
  tx.oncomplete = () => {
    localCount += frames.length;
    document.getElementById("localBadge").textContent = `LOCAL DB: ${localCount}`;
    if (onSaved) onSaved();
  };
  tx.onerror = () => {
    if (onSaved) onSaved();
  };
}

function updateLocalStats() {
  if (!idb) return;
  const tx = idb.transaction("frames", "readonly");
  const req = tx.objectStore("frames").count();
  req.onsuccess = () => {
    localCount = req.result;
    document.getElementById("localBadge").textContent = `LOCAL DB: ${localCount}`;
  };
}

function readLocalFrames(runIdFilter) {
  return new Promise((resolve) => {
    if (!idb) return resolve(allFrames);
    const tx = idb.transaction("frames", "readonly");
    const store = tx.objectStore("frames");
    const req = runIdFilter ? store.index("run_id").getAll(IDBKeyRange.only(runIdFilter)) : store.getAll();
    req.onsuccess = () => resolve(req.result || []);
    req.onerror = () => resolve(allFrames);
  });
}

function listLocalRuns() {
  return new Promise((resolve) => {
    if (!idb) return resolve([]);
    const tx = idb.transaction("frames", "readonly");
    const runs = new Map();
    const req = tx.objectStore("frames").openCursor();
    req.onsuccess = (e) => {
      const cur = e.target.result;
      if (!cur) {
        return resolve([...runs.values()].sort((a, b) => b.end_ms - a.end_ms));
      }
      const f = cur.value;
      const rid = f.run_id || "local-session";
      const rx = f.rx_ms || 0;
      if (!runs.has(rid)) {
        runs.set(rid, { run_id: rid, count: 0, start_ms: rx, end_ms: rx, source: "local" });
      }
      const entry = runs.get(rid);
      entry.count++;
      if (rx < entry.start_ms) entry.start_ms = rx;
      if (rx > entry.end_ms) entry.end_ms = rx;
      cur.continue();
    };
    req.onerror = () => resolve([]);
  });
}

// --- PC (Chrome/Edge) 向けオプション: File System Access API 自動CSV追記 ---
let autoFileHandle = null;
let autoFileSize = 0;
let autoWriteChain = Promise.resolve();

if (typeof window.showSaveFilePicker === "function") {
  document.getElementById("btnAutoFile").style.display = "inline-block";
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
    autoFileHandle = await window.showSaveFilePicker({
      suggestedName: `kv40_live_${Date.now()}.csv`,
      types: [{ description: "CSV", accept: { "text/csv": [".csv"] } }],
    });
    const writable = await autoFileHandle.createWritable();
    const header = CSV_COLS.join(",") + "\n";
    await writable.write(header);
    await writable.close();
    autoFileSize = new Blob([header]).size;
    btn.textContent = "実CSV自動追記: ON";
    btn.classList.add("primary");
  } catch {
    autoFileHandle = null;
  }
}

function appendFramesToAutoFile(frames) {
  if (!autoFileHandle || !frames || frames.length === 0) return;
  const chunk = frames.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(",")).join("\n") + "\n";
  autoWriteChain = autoWriteChain.then(async () => {
    if (!autoFileHandle) return;
    try {
      const writable = await autoFileHandle.createWritable({ keepExistingData: true });
      await writable.seek(autoFileSize);
      await writable.write(chunk);
      await writable.close();
      autoFileSize += new Blob([chunk]).size;
    } catch {
      // 権限喪失時はIndexedDB側へフォールバック継続
    }
  });
}

// --- Leaflet Map ---
const map = L.map("map").setView([34.8431, 136.5410], 15);
L.tileLayer("https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png", {
  maxZoom: 19,
  attribution: "&copy; OpenStreetMap",
}).addTo(map);
const trackLine = L.polyline([], { color: "#38bdf8", weight: 3 }).addTo(map);
const vehMarker = L.circleMarker([34.8431, 136.5410], {
  radius: 7,
  color: "#fff",
  fillColor: "#22c55e",
  fillOpacity: 1,
}).addTo(map);

// --- Chart.js ---
const MAX_POINTS = 150;
const chart = new Chart(document.getElementById("chart"), {
  type: "line",
  data: {
    labels: [],
    datasets: [
      { label: "速度 [km/h]", data: [], borderColor: "#38bdf8", borderWidth: 2, pointRadius: 0, yAxisID: "y" },
      { label: "電池電流 [A]", data: [], borderColor: "#22c55e", borderWidth: 2, pointRadius: 0, yAxisID: "y" },
      { label: "モーター電流 [A]", data: [], borderColor: "#f59e0b", borderWidth: 1.5, pointRadius: 0, yAxisID: "y" },
      { label: "電力 [W]", data: [], borderColor: "#f43f5e", borderWidth: 1.5, pointRadius: 0, yAxisID: "y1" },
    ],
  },
  options: {
    animation: false,
    responsive: true,
    maintainAspectRatio: false,
    interaction: { mode: "index", intersect: false },
    scales: {
      x: { ticks: { color: "#7f93ad", maxTicksLimit: 8 }, grid: { color: "#1c2635" } },
      y: { position: "left", ticks: { color: "#7f93ad" }, grid: { color: "#1c2635" }, title: { display: true, text: "km/h, A", color: "#7f93ad" } },
      y1: { position: "right", ticks: { color: "#f43f5e" }, grid: { drawOnChartArea: false }, title: { display: true, text: "W", color: "#f43f5e" } },
    },
    plugins: { legend: { labels: { color: "#e6edf5" } } },
  },
});

// --- 独立システム効率グラフ (システム効率 η_sys / ESC+モーター効率 η_em) ---
const effChart = new Chart(document.getElementById("effChart"), {
  type: "line",
  data: {
    labels: [],
    datasets: [
      { label: "システム効率 [%]", data: [], borderColor: "#a78bfa", borderWidth: 2, pointRadius: 0, spanGaps: false, yAxisID: "y" },
      { label: "ESC+M 効率 [%]", data: [], borderColor: "#22c55e", borderWidth: 1.5, borderDash: [5, 4], pointRadius: 0, spanGaps: false, yAxisID: "y" },
      { label: "ブレーカ負荷 [%]", data: [], borderColor: "#fb923c", borderWidth: 1.5, pointRadius: 0, yAxisID: "y" },
    ],
  },
  options: {
    animation: false,
    responsive: true,
    maintainAspectRatio: false,
    interaction: { mode: "index", intersect: false },
    scales: {
      x: { ticks: { color: "#7f93ad", maxTicksLimit: 8 }, grid: { color: "#1c2635" } },
      y: { position: "left", min: 0, max: 100, ticks: { color: "#a78bfa" }, grid: { color: "#1c2635" }, title: { display: true, text: "効率 [%]", color: "#a78bfa" } },
    },
    plugins: { legend: { labels: { color: "#e6edf5" } } },
  },
});

function matchesSelectedVehicle(f) {
  if (!selectedVehicle) return true;
  return String(f.vehicle || "KV40-01") === selectedVehicle;
}

function rebuildViewForVehicle() {
  const filtered = allFrames.filter(matchesSelectedVehicle);
  const recent = filtered.slice(-MAX_POINTS);
  chart.data.labels = [];
  for (const ds of chart.data.datasets) ds.data = [];
  effChart.data.labels = [];
  for (const ds of effChart.data.datasets) ds.data = [];
  const latlngs = [];
  pitLiveBrkTheta = 0;
  pitLiveBrkLastTs = null;
  const effTrip = Math.max(50, pitBrkCfg.trip);
  for (const f of recent) {
    const tl = new Date(f.rx_ms || Date.now()).toTimeString().slice(0, 8);
    chart.data.labels.push(tl);
    chart.data.datasets[0].data.push(f.spd);
    chart.data.datasets[1].data.push(f.ib);
    chart.data.datasets[2].data.push(f.im);
    chart.data.datasets[3].data.push(f.pwr);
    const eff = calcSystemEfficiency(f);
    effChart.data.labels.push(tl);
    effChart.data.datasets[0].data.push(eff.sysEff !== null ? Number(eff.sysEff.toFixed(1)) : null);
    effChart.data.datasets[1].data.push(eff.emEff !== null ? Number(eff.emEff.toFixed(1)) : null);
    const tsS = (Number(f.ts) || 0) / 1000;
    const dt = pitLiveBrkLastTs !== null ? (tsS - pitLiveBrkLastTs) : 0.22;
    pitLiveBrkLastTs = tsS;
    pitLiveBrkTheta = stepBreakerTheta(pitLiveBrkTheta, f.ib, dt);
    effChart.data.datasets[2].data.push(Number(Math.min(100, (100 * pitLiveBrkTheta) / effTrip).toFixed(1)));
    if (f.lat && f.lon && Math.abs(f.lat) > 0.1) latlngs.push([f.lat, f.lon]);
  }
  chart.update("none");
  effChart.update("none");
  trackLine.setLatLngs(latlngs);
  if (latlngs.length > 0) {
    const lastLl = latlngs[latlngs.length - 1];
    vehMarker.setLatLng(lastLl);
    if (document.getElementById("chkFollow").checked) map.panTo(lastLl, { animate: false });
  }
  if (filtered.length > 0) {
    updateCards(filtered[filtered.length - 1], false, "history");
  } else {
    document.getElementById("vehName").textContent = selectedVehicle
      ? `${selectedVehicle} 監視中 (走行データ待機中)`
      : "全機体モニタ (待機中)";
    document.getElementById("cCount").textContent = "0 samples";
  }
}

function ingestFrames(frames, persist = true, skipReason = "") {
  if (!frames || frames.length === 0) return;
  let hasNewRun = false;
  for (const f of frames) {
    const rid = f.run_id || "local-session";
    if (!knownRuns.has(rid)) {
      knownRuns.add(rid);
      hasNewRun = true;
    }
  }
  if (persist) {
    saveFramesToIdb(frames, hasNewRun ? () => refreshRuns() : null);
    appendFramesToAutoFile(frames);
  } else if (hasNewRun) {
    refreshRuns();
  }
  let lastMatched = null;
  for (const f of frames) {
    allFrames.push(f);
    if (!matchesSelectedVehicle(f)) continue;
    lastMatched = f;
    const tLabel = new Date(f.rx_ms || Date.now()).toTimeString().slice(0, 8);
    chart.data.labels.push(tLabel);
    chart.data.datasets[0].data.push(f.spd);
    chart.data.datasets[1].data.push(f.ib);
    chart.data.datasets[2].data.push(f.im);
    chart.data.datasets[3].data.push(f.pwr);
    if (chart.data.labels.length > MAX_POINTS) {
      chart.data.labels.shift();
      for (const ds of chart.data.datasets) ds.data.shift();
    }
    const eff = calcSystemEfficiency(f);
    effChart.data.labels.push(tLabel);
    effChart.data.datasets[0].data.push(eff.sysEff !== null ? Number(eff.sysEff.toFixed(1)) : null);
    effChart.data.datasets[1].data.push(eff.emEff !== null ? Number(eff.emEff.toFixed(1)) : null);
    const tsS = (Number(f.ts) || 0) / 1000;
    const dt = pitLiveBrkLastTs !== null ? (tsS - pitLiveBrkLastTs) : 0.22;
    pitLiveBrkLastTs = tsS;
    pitLiveBrkTheta = stepBreakerTheta(pitLiveBrkTheta, f.ib, dt);
    const effTrip = Math.max(50, pitBrkCfg.trip);
    effChart.data.datasets[2].data.push(Number(Math.min(100, (100 * pitLiveBrkTheta) / effTrip).toFixed(1)));
    if (effChart.data.labels.length > MAX_POINTS) {
      effChart.data.labels.shift();
      for (const ds of effChart.data.datasets) ds.data.shift();
    }
    if (f.lat && f.lon && Math.abs(f.lat) > 0.1) {
      const ll = [f.lat, f.lon];
      trackLine.addLatLng(ll);
      vehMarker.setLatLng(ll);
      if (document.getElementById("chkFollow").checked) {
        map.panTo(ll, { animate: false });
      }
    }
  }
  if (lastMatched) {
    chart.update("none");
    effChart.update("none");
    updateCards(lastMatched, persist, skipReason);
  }
}

function updateCards(f, persisted = true, skipReason = "") {
  lastRxMs = Date.now();
  const suffix = persisted
    ? "(LIVE)"
    : skipReason === "history"
      ? "(HISTORY)"
      : `(LIVE / DB停止:${skipReason || "skip"})`;
  document.getElementById("vehName").textContent = `${f.vehicle || "KV40-01"} ${suffix}`;
  document.getElementById("cSpd").textContent = Number(f.spd).toFixed(1);
  document.getElementById("cGspd").textContent = Number(f.gspd || 0).toFixed(1);
  document.getElementById("cVb").textContent = Number(f.vb).toFixed(2);
  document.getElementById("cSoc").textContent = Math.round(f.soc || 0);
  document.getElementById("cIb").textContent = Number(f.ib).toFixed(2);
  document.getElementById("cPwr").textContent = Math.round(f.pwr);
  document.getElementById("cIm").textContent = Number(f.im).toFixed(1);
  document.getElementById("cVm").textContent = Number(f.vm).toFixed(1);
  document.getElementById("cDuty").textContent = Math.round((f.duty || 0) * 100);
  const eff = calcSystemEfficiency(f);
  const cSysEl = document.getElementById("cSysEff");
  if (cSysEl) {
    if (eff.sysEff !== null) {
      cSysEl.textContent = eff.sysEff.toFixed(1);
      cSysEl.style.color = eff.sysEff >= 65 ? "var(--ok)" : (eff.sysEff >= 50 ? "var(--warn)" : "var(--err)");
    } else {
      cSysEl.textContent = "--";
      cSysEl.style.color = "var(--muted)";
    }
  }
  const cEmEl = document.getElementById("cEmEff");
  if (cEmEl) cEmEl.textContent = eff.emEff !== null ? eff.emEff.toFixed(1) : "--";
  const cPmEl = document.getElementById("cPmech");
  if (cPmEl) cPmEl.textContent = Math.round(eff.pMech);
  const etaEl = document.getElementById("cSysEta");
  if (etaEl) {
    const sStr = eff.sysEff !== null ? `${eff.sysEff.toFixed(1)}%` : "--%";
    const eStr = eff.emEff !== null ? `${eff.emEff.toFixed(1)}%` : "--%";
    etaEl.textContent = `SYS ${sStr} | ESC+M ${eStr}`;
  }
  document.getElementById("cWh").textContent = Number(f.wh).toFixed(2);
  document.getElementById("cAh").textContent = Number(f.ah).toFixed(3);
  document.getElementById("cDist").textContent = Number(f.dist).toFixed(2);
  document.getElementById("cEff").textContent = f.dist > 0.05 ? (f.wh / f.dist).toFixed(1) : "--";
  document.getElementById("cTf").textContent = Number(f.tf).toFixed(1);
  document.getElementById("cFlt").textContent = f.flt || 0;
  document.getElementById("cSat").textContent = f.sat || 0;
  const effTripNow = Math.max(50, pitBrkCfg.trip);
  const brkPctNow = Math.min(150, (100 * pitLiveBrkTheta) / effTripNow);
  const brkSafePct = Math.round(pitBrkCfg.safety * 100);
  const cBrkEl = document.getElementById("cBrk");
  if (cBrkEl) {
    cBrkEl.textContent = Math.round(brkPctNow);
    cBrkEl.style.color = brkPctNow >= brkSafePct ? "var(--err)" : (brkPctNow >= brkSafePct * 0.85 ? "var(--warn)" : "var(--ok)");
  }
  const cBrkSEl = document.getElementById("cBrkS");
  if (cBrkSEl) cBrkSEl.textContent = String(brkSafePct);
  const cBrkTEl = document.getElementById("cBrkT");
  if (cBrkTEl) cBrkTEl.textContent = Math.round(pitLiveBrkTheta);
  document.getElementById("cCount").textContent = allFrames.length + " samples";

  if (f.vb >= 45.0) lowVoltWarn = 41.5;
  const alerts = [];
  if (f.vb > 56.5) alerts.push(`過電圧危険: ${f.vb.toFixed(1)}V (FSESC 4.12 60V上限)`);
  if (lowVoltWarn > 0 && f.vb > 5 && f.vb < lowVoltWarn) alerts.push(`低電圧警告: ${f.vb.toFixed(1)}V`);
  if (f.tf > 70) alerts.push(`ESC過熱: ${f.tf.toFixed(1)}℃`);
  if (f.flt > 0) alerts.push(`VESC Fault Code: ${f.flt} (${vescFaultName(f.flt)})`);
  const box = document.getElementById("alertBox");
  box.style.display = alerts.length ? "block" : "none";
  box.textContent = alerts.join(" / ");
  trackPitAlertHistory(f);
}

const VESC_FAULT_NAMES = {
  0: "NONE", 1: "OVER_VOLTAGE", 2: "UNDER_VOLTAGE", 3: "DRV", 4: "ABS_OVER_CURRENT",
  5: "OVER_TEMP_FET", 6: "OVER_TEMP_MOTOR", 7: "GATE_DRV_OV", 8: "GATE_DRV_UV",
  9: "MCU_UV", 10: "WATCHDOG_RST", 16: "HIGH_OFFSET_CS1", 17: "HIGH_OFFSET_CS2", 18: "HIGH_OFFSET_CS3",
};
function vescFaultName(code) {
  return VESC_FAULT_NAMES[Number(code)] || "UNKNOWN";
}
const pitAlertHistory = [];
const pitAlertPrevState = new Map(); // vehicle -> { flt, ov, lv, ot }

function pushPitAlert(level, vehicle, code, detail, rxMs) {
  const tStr = new Date(rxMs || Date.now()).toTimeString().slice(0, 8);
  pitAlertHistory.unshift({ tStr, level, vehicle, code, detail });
  if (pitAlertHistory.length > 100) pitAlertHistory.pop();
  renderPitAlertHistory();
}

function renderPitAlertHistory() {
  const box = document.getElementById("pitErrLog");
  if (!box) return;
  if (!pitAlertHistory.length) {
    box.innerHTML = `<span style="color:var(--muted);">エラー・警告の発生履歴はまだありません</span>`;
    return;
  }
  box.innerHTML = pitAlertHistory.map((e) => {
    const cls = e.level === "err" ? "err" : (e.level === "warn" ? "warn" : "");
    const col = e.level === "err" ? "var(--err)" : (e.level === "warn" ? "var(--warn)" : "var(--accent)");
    return `<div class="err-log-row ${cls}"><span style="color:var(--muted)">${escHtml(e.tStr)}</span><span style="color:${col};font-weight:800">[${escHtml(e.vehicle)} / ${escHtml(e.code)}]</span><span>${escHtml(e.detail)}</span></div>`;
  }).join("");
}

function clearPitAlertHistory() {
  pitAlertHistory.length = 0;
  renderPitAlertHistory();
}

function trackPitAlertHistory(f) {
  const veh = String(f.vehicle || "KV40-01");
  const cur = {
    flt: Number(f.flt || 0),
    ov: Number(f.vb || 0) > 56.5,
    lv: lowVoltWarn > 0 && Number(f.vb || 0) > 5 && Number(f.vb || 0) < lowVoltWarn,
    ot: Number(f.tf || 0) > 70,
  };
  const ctx = `Vb=${Number(f.vb || 0).toFixed(2)}V Ib=${Number(f.ib || 0).toFixed(1)}A Im=${Number(f.im || 0).toFixed(1)}A T=${Number(f.tf || 0).toFixed(1)}℃ Spd=${Number(f.spd || 0).toFixed(1)}km/h`;
  const prev = pitAlertPrevState.get(veh);
  if (!prev) {
    pitAlertPrevState.set(veh, cur);
    if (cur.flt > 0) pushPitAlert("err", veh, `FAULT#${cur.flt}`, `${vescFaultName(cur.flt)} | ${ctx}`, f.rx_ms);
    if (cur.ov) pushPitAlert("err", veh, "OVER_VOLT", `過電圧警告 | ${ctx}`, f.rx_ms);
    if (cur.ot) pushPitAlert("err", veh, "OVER_TEMP", `ESC過熱 | ${ctx}`, f.rx_ms);
    return;
  }
  if (cur.flt !== prev.flt) {
    if (cur.flt > 0) pushPitAlert("err", veh, `FAULT#${cur.flt}`, `${vescFaultName(cur.flt)} | ${ctx}`, f.rx_ms);
    else pushPitAlert("info", veh, "FAULT_CLR", `Fault解除 (前:#${prev.flt}) | ${ctx}`, f.rx_ms);
  }
  if (cur.ov !== prev.ov) pushPitAlert(cur.ov ? "err" : "info", veh, cur.ov ? "OVER_VOLT" : "VOLT_OK", `${cur.ov ? "過電圧発生" : "過電圧解除"} | ${ctx}`, f.rx_ms);
  if (cur.lv !== prev.lv) pushPitAlert(cur.lv ? "warn" : "info", veh, cur.lv ? "LOW_VOLT" : "LOW_VOLT_OK", `${cur.lv ? "低電圧警告" : "低電圧復帰"} | ${ctx}`, f.rx_ms);
  if (cur.ot !== prev.ot) pushPitAlert(cur.ot ? "err" : "info", veh, cur.ot ? "OVER_TEMP" : "TEMP_OK", `${cur.ot ? "ESC過熱(>70℃)" : "ESC温度復帰"} | ${ctx}`, f.rx_ms);
  pitAlertPrevState.set(veh, cur);
}

function clearWsTimers() {
  if (wsReconnectTimer) {
    clearTimeout(wsReconnectTimer);
    wsReconnectTimer = null;
  }
  if (wsPingTimer) {
    clearInterval(wsPingTimer);
    wsPingTimer = null;
  }
}

function setWsDot(state) {
  document.getElementById("wsDot").className = state ? `dot ${state}` : "dot";
}

function scheduleReconnect() {
  if (wsReconnectTimer) clearTimeout(wsReconnectTimer);
  wsReconnectTimer = setTimeout(() => {
    wsReconnectTimer = null;
    connectWorker(true);
  }, 3000);
}

function connectWorker(isAutoRetry = false) {
  clearWsTimers();
  if (ws) {
    wsManualClose = true;
    ws.onopen = null;
    ws.onclose = null;
    ws.onerror = null;
    ws.onmessage = null;
    try { ws.close(); } catch {}
    ws = null;
  }
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) {
    setWsDot("err");
    return;
  }
  localStorage.setItem("kv40_worker_url", base);
  const wsUrl = base.replace(/^http/, "ws") + "/api/ws";
  wsManualClose = false;
  wsHadError = false;
  setWsDot("warn");
  ws = new WebSocket(wsUrl);
  ws.onopen = () => {
    wsHadError = false;
    setWsDot("ok");
    if (allFrames.length === 0) {
      document.getElementById("vehName").textContent = "Worker接続済・車体データ待機中";
    }
    refreshRuns();
    wsPingTimer = setInterval(() => {
      if (ws && ws.readyState === 1) {
        try { ws.send("ping"); } catch {}
      }
    }, 25000);
  };
  ws.onerror = () => {
    wsHadError = true;
    setWsDot("err");
  };
  ws.onclose = () => {
    clearWsTimers();
    if (!wsManualClose) {
      setWsDot(wsHadError ? "err" : "warn");
      scheduleReconnect();
    } else if (!isAutoRetry) {
      setWsDot("");
    }
  };
  ws.onmessage = (ev) => {
    if (ev.data === "pong") return;
    const msg = JSON.parse(ev.data);
    if (msg.type === "config") {
      updateCloudConfigUI(msg);
    } else if (msg.type === "devices" && Array.isArray(msg.devices)) {
      cloudDevices = msg.devices;
      renderDeviceList();
    } else if (msg.type === "history") {
      // 履歴リプレイは重複保存を防ぐため表示のみ
      ingestFrames(msg.frames, false, "history");
    } else if (msg.type === "batch") {
      if (typeof msg.daily_writes === "number") {
        updateCloudConfigUI({
          persist_mode: cloudPersistMode,
          daily_writes: msg.daily_writes,
          daily_limit: msg.daily_limit || 80000,
        });
      }
      const isPersisted = msg.persisted !== false;
      ingestFrames(msg.frames, isPersisted, msg.skip_reason || "");
    }
  };
}

function updateCloudConfigUI(cfg) {
  if (!cfg) return;
  if (cfg.persist_mode) {
    cloudPersistMode = cfg.persist_mode;
    const sel = document.getElementById("persistModeSelect");
    if (sel) sel.value = cfg.persist_mode;
  }
  if (typeof cfg.daily_writes === "number") {
    const limit = cfg.daily_limit || 80000;
    const badge = document.getElementById("cloudQuotaBadge");
    if (badge) {
      badge.textContent = `DB: ${cfg.daily_writes.toLocaleString()}/${Math.round(limit / 1000)}k`;
      badge.style.color =
        cfg.daily_writes >= limit
          ? "var(--err)"
          : cfg.daily_writes >= limit * 0.75
            ? "var(--warn)"
            : "var(--accent)";
    }
  }
}

async function fetchCloudConfig() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) return;
  try {
    const r = await fetch(base + "/api/config");
    if (r.ok) {
      updateCloudConfigUI(await r.json());
    }
  } catch {
    // オフライン時は無視
  }
}

async function changePersistMode(mode) {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  if (!base) return;
  let key = localStorage.getItem("kv40_ingest_key") || "";
  for (let attempt = 0; attempt < 2; attempt++) {
    try {
      const r = await fetch(base + "/api/config", {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "X-KV40-Key": key,
        },
        body: JSON.stringify({ persist_mode: mode }),
      });
      if (r.status === 401 && attempt === 0) {
        const entered = prompt("Worker 認証キー (X-KV40-Key) を入力してください:");
        if (!entered) {
          document.getElementById("persistModeSelect").value = cloudPersistMode;
          return;
        }
        key = entered.trim();
        localStorage.setItem("kv40_ingest_key", key);
        continue;
      }
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      updateCloudConfigUI(await r.json());
      return;
    } catch (err) {
      alert(`DB保存モードの切替に失敗しました: ${err.message}`);
      document.getElementById("persistModeSelect").value = cloudPersistMode;
      return;
    }
  }
}

async function refreshRuns() {
  if (refreshRunsInFlight) return;
  refreshRunsInFlight = true;
  try {
    const sel = document.getElementById("runSelect");
    const prev = sel.value;
    const merged = new Map();

    // 1. クラウド側セッション一覧
    const base = urlInput.value.trim().replace(/\/+$/, "");
    if (base) {
      try {
        const r = await fetch(base + "/api/runs");
        const data = await r.json();
        lastCloudRuns = data.runs || [];
        for (const run of lastCloudRuns) {
          const dm = gdriveSyncedMap.get(run.run_id);
          const dTag = gdriveAccessToken
            ? dm && dm.batches >= Number(run.batches || 0)
              ? " [Drive済]"
              : dm
                ? " [Drive更新要]"
                : " [未退避]"
            : "";
          merged.set(run.run_id, {
            run_id: run.run_id,
            label: `${run.run_id} [Cloud ${run.batches}b]${dTag}`,
          });
        }
      } catch {
        // オフライン時はローカルのみ表示
      }
    }

    // 2. 端末ローカルIndexedDBセッション一覧を統合
    const localRuns = await listLocalRuns();
    for (const lr of localRuns) {
      if (!merged.has(lr.run_id)) {
        const dm = gdriveSyncedMap.get(lr.run_id);
        const dTag = gdriveAccessToken
          ? dm && dm.localCount >= Number(lr.count || 0)
            ? " [Drive済]"
            : " [未退避]"
          : "";
        merged.set(lr.run_id, {
          run_id: lr.run_id,
          label: `${lr.run_id} [Local ${lr.count}pts]${dTag}`,
        });
      }
    }

    sel.innerHTML = `<option value="">全セッション</option>`;
    for (const item of merged.values()) {
      knownRuns.add(item.run_id);
      const opt = document.createElement("option");
      opt.value = item.run_id;
      opt.textContent = item.label;
      sel.appendChild(opt);
    }
    if (prev) sel.value = prev;
  } finally {
    refreshRunsInFlight = false;
  }
}

// モバイル(iOS/iPadOS/Android)＆PC全対応のCSVエクスポート
async function exportCsv() {
  const base = urlInput.value.trim().replace(/\/+$/, "");
  const runId = document.getElementById("runSelect").value;
  let csvText = "";
  const fileName = runId ? `kv40_${runId}.csv` : `kv40_log_${Date.now()}.csv`;

  // クラウド接続可能ならクラウドの完全SQLiteログを優先取得し、失敗・オフライン時は端末ローカルIndexedDBから生成
  if (base && ws && ws.readyState === 1) {
    try {
      const q = runId ? `?run_id=${encodeURIComponent(runId)}` : "";
      const res = await fetch(base + "/api/export.csv" + q);
      if (res.ok) {
        const txt = await res.text();
        if (txt.trim().split("\n").length > 1) csvText = txt;
      }
    } catch {
      // ローカルフォールバックへ
    }
  }
  if (!csvText) {
    const rows = await readLocalFrames(runId);
    if (!rows || rows.length === 0) {
      alert("出力可能なログデータがありません");
      return;
    }
    csvText = [
      CSV_COLS.join(","),
      ...rows.map((f) => CSV_COLS.map((c) => f[c] ?? "").join(",")),
    ].join("\n");
  }

  const blob = new Blob([csvText], { type: "text/csv;charset=utf-8" });
  const file = new File([blob], fileName, { type: "text/csv" });

  // モバイル(iOS/iPadOS Safari, Android Chrome)は標準共有シート(「ファイル」保存・AirDrop等)を利用
  if (navigator.canShare && navigator.canShare({ files: [file] })) {
    try {
      await navigator.share({ files: [file], title: fileName });
      return;
    } catch (e) {
      if (e && e.name === "AbortError") return;
    }
  }

  // PCおよび共有非対応ブラウザは通常の直接ダウンロード
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = fileName;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 5000);
}

function toggleDemo() {
  const btn = document.getElementById("btnDemo");
  if (demoTimer) {
    clearInterval(demoTimer);
    demoTimer = null;
    btn.textContent = "デモ再生";
    return;
  }
  btn.textContent = "デモ停止";
  let t = 0;
  const demoRunId = `DEMO-${Date.now().toString(36).slice(-4)}`;
  demoTimer = setInterval(() => {
    t += 0.2;
    const vb = 49.0 - t * 0.005 + 0.4 * Math.sin(t * 0.3);
    const ib = 4.0 + 3.0 * (0.5 + 0.5 * Math.sin(t * 0.4));
    const duty = 0.5 + 0.18 * Math.sin(t * 0.4);
    const pwr = vb * ib;
    const wh = (t / 3600) * 240;
    ingestFrames([{
      rx_ms: Date.now(), run_id: demoRunId, vehicle: "KV40-DEMO", ts: Math.round(t * 1000),
      vb, ib, vm: vb * duty, im: ib / Math.max(0.2, duty), duty, pwr,
      wh, ah: wh / 48, soc: Math.max(0, (1 - wh / 96) * 100),
      spd: 29 + 7 * Math.sin(t * 0.4), dist: (t / 3600) * 29,
      tf: 31 + 2 * Math.sin(t * 0.1), flt: 0,
      lat: 34.8431 + 0.0018 * Math.sin(t * 0.06),
      lon: 136.5410 + 0.0024 * Math.cos(t * 0.06),
      gspd: 29 + 7 * Math.sin(t * 0.4), sat: 12,
      ax: 0.05 * Math.cos(t * 0.4), ay: 0, az: 1.0, thr: duty, mode: 1,
    }], true);
  }, 200);
}

function fmtLap(ms) {
  const m = Math.floor(ms / 60000);
  const s = ((ms % 60000) / 1000).toFixed(2).padStart(5, "0");
  return `${String(m).padStart(2, "0")}:${s}`;
}

function markLap() {
  const now = Date.now();
  if (lapStartMs === null) {
    lapStartMs = now;
    document.getElementById("lapList").innerHTML = `<span class="lap-chip">計測開始</span>`;
    return;
  }
  const dt = now - lapStartMs;
  lapStartMs = now;
  lapMarks.push(dt);
  const best = Math.min(...lapMarks);
  const avg = lapMarks.reduce((a, b) => a + b, 0) / lapMarks.length;
  document.getElementById("lapBest").textContent = fmtLap(best);
  document.getElementById("lapAvg").textContent = fmtLap(avg);
  document.getElementById("lapList").innerHTML = lapMarks
    .map((x, i) => `<span class="lap-chip">L${i + 1}: ${fmtLap(x)}</span>`)
    .join("");
}

function clearLaps() {
  lapMarks = [];
  lapStartMs = null;
  document.getElementById("lapBest").textContent = "--:--.--";
  document.getElementById("lapAvg").textContent = "--:--.--";
  document.getElementById("lapList").innerHTML = "";
}

openLocalDb().then(() => {
  refreshRuns();
  fetchCloudConfig();
  fetchCloudDevices();
  fetchGithubReleases();
  if (urlInput.value.trim()) connectWorker();
});
