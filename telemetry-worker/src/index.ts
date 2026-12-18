export interface Env {
  TELEMETRY_HUB: DurableObjectNamespace;
  INGEST_KEY: string;
}

interface TelemetryFrame {
  rx_ms: number;
  run_id: string;
  vehicle: string;
  ts: number;
  vb: number;
  ib: number;
  vm: number;
  im: number;
  duty: number;
  pwr: number;
  wh: number;
  ah: number;
  soc: number;
  spd: number;
  dist: number;
  tf: number;
  flt: number;
  lat: number;
  lon: number;
  gspd: number;
  sat: number;
  ax: number;
  ay: number;
  az: number;
  thr: number;
  mode: number;
}

// コンパクト配列ペイロード (v=2) のインデックス順 (23要素)
const ROW_KEYS = [
  "ts", "vb", "ib", "vm", "im", "duty", "pwr",
  "wh", "ah", "soc", "spd", "dist", "tf", "flt",
  "lat", "lon", "gspd", "sat", "ax", "ay", "az", "thr", "mode",
] as const;

const CSV_COLS: (keyof TelemetryFrame)[] = ["rx_ms", "run_id", "vehicle", ...ROW_KEYS];

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, X-KV40-Key",
};

type PersistMode = "auto" | "on" | "off";
const HUB_SESSION_NAME = "kv40-main-session-v2";
const DAILY_WRITE_LIMIT = 80000;
const DEVICE_TTL_MS = 15 * 60 * 1000;
const DEVICE_ONLINE_MS = 150 * 1000;
const OTA_CMD_TTL_MS = 30 * 60 * 1000;
const OTA_MAX_BYTES = 3300000;
const GITHUB_REPO = "kuronos357/kv40-vesc-telemetry";

const ALLOWED_OTA_HOSTS = new Set([
  "github.com",
  "objects.githubusercontent.com",
  "release-assets.githubusercontent.com",
  "raw.githubusercontent.com",
]);

const AUTH_POST_PATHS = new Set([
  "/api/ingest",
  "/api/presence",
  "/api/ota_cmd",
  "/api/ota_upload",
  "/api/ota_status",
  "/api/delete_run",
  "/api/config",
]);

const PUBLIC_PATHS = new Set([
  "/api/ws",
  "/api/export.csv",
  "/api/runs",
  "/api/devices",
  "/api/releases",
  "/api/config",
]);

interface OtaCommand {
  id: string;
  mac: string;
  url: string;
  version: string;
  created_ms: number;
  status: "pending" | "downloading" | "ok" | "error";
  msg?: string;
  updated_ms: number;
}

interface DevicePresence {
  mac: string;
  vehicle: string;
  fw?: string;
  ap_ssid: string;
  ip: string;
  ssid: string;
  rssi: number;
  vesc: boolean;
  cam: boolean;
  imu: boolean;
  gps: boolean;
  sat: number;
  heap: number;
  vb: number;
  last_seen_ms: number;
}

function jsonResp(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: { "Content-Type": "application/json", ...CORS_HEADERS },
  });
}

function errResp(error: string, status = 400): Response {
  return jsonResp({ ok: false, error }, status);
}

function isAllowedOtaUrl(raw: string): boolean {
  try {
    const u = new URL(raw);
    return u.protocol === "https:" && ALLOWED_OTA_HOSTS.has(u.hostname.toLowerCase());
  } catch {
    return false;
  }
}

function isValidPersistMode(v: unknown): v is PersistMode {
  return v === "auto" || v === "on" || v === "off";
}

function getUtcDayInfo(nowMs: number): { day: string; startMs: number } {
  const d = new Date(nowMs);
  const startMs = Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate());
  return { day: new Date(startMs).toISOString().slice(0, 10), startMs };
}

function hasMeaningfulData(rows: number[][]): boolean {
  for (const r of rows) {
    const vb = Number(r[1] ?? 0);
    const ib = Number(r[2] ?? 0);
    const im = Number(r[4] ?? 0);
    const spd = Number(r[10] ?? 0);
    const tf = Number(r[12] ?? 0);
    const flt = Number(r[13] ?? 0);
    const lat = Number(r[14] ?? 0);
    const lon = Number(r[15] ?? 0);
    const sat = Number(r[17] ?? 0);
    const thr = Number(r[21] ?? 0);
    if (
      vb > 1.0 || tf > 0.5 || Math.abs(ib) > 0.1 || Math.abs(im) > 0.1 ||
      Math.abs(spd) > 0.1 || Math.abs(thr) > 0.02 || flt !== 0 ||
      (sat > 0 && (Math.abs(lat) > 0.01 || Math.abs(lon) > 0.01))
    ) {
      return true;
    }
  }
  return false;
}

function expandRow(row: number[], rxMs: number, runId: string, vehicle: string): TelemetryFrame {
  return {
    rx_ms: rxMs, run_id: runId, vehicle,
    ts: Number(row[0] ?? 0), vb: Number(row[1] ?? 0), ib: Number(row[2] ?? 0),
    vm: Number(row[3] ?? 0), im: Number(row[4] ?? 0), duty: Number(row[5] ?? 0),
    pwr: Number(row[6] ?? 0), wh: Number(row[7] ?? 0), ah: Number(row[8] ?? 0),
    soc: Number(row[9] ?? 0), spd: Number(row[10] ?? 0), dist: Number(row[11] ?? 0),
    tf: Number(row[12] ?? 0), flt: Number(row[13] ?? 0), lat: Number(row[14] ?? 0),
    lon: Number(row[15] ?? 0), gspd: Number(row[16] ?? 0), sat: Number(row[17] ?? 0),
    ax: Number(row[18] ?? 0), ay: Number(row[19] ?? 0), az: Number(row[20] ?? 0),
    thr: Number(row[21] ?? 0), mode: Number(row[22] ?? 0),
  };
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: CORS_HEADERS });
    }
    const url = new URL(request.url);
    const needsAuth =
      (request.method === "POST" && AUTH_POST_PATHS.has(url.pathname)) ||
      (request.method === "GET" && url.pathname === "/api/ota_bin");

    if (needsAuth) {
      const key = request.headers.get("X-KV40-Key") || "";
      if (env.INGEST_KEY && key !== env.INGEST_KEY) {
        if (request.method === "POST") {
          try { await request.arrayBuffer(); } catch { /* ignore */ }
        }
        return new Response("Unauthorized", { status: 401, headers: CORS_HEADERS });
      }
      const stub = env.TELEMETRY_HUB.get(env.TELEMETRY_HUB.idFromName(HUB_SESSION_NAME));
      return stub.fetch(request);
    }

    if (PUBLIC_PATHS.has(url.pathname)) {
      const stub = env.TELEMETRY_HUB.get(env.TELEMETRY_HUB.idFromName(HUB_SESSION_NAME));
      return stub.fetch(request);
    }

    return jsonResp({ service: "kv40-telemetry-worker", storage: "do-sqlite-v4-indexed", status: "ok" });
  },
};

export class TelemetryHub implements DurableObject {
  private state: DurableObjectState;
  private sql: SqlStorage;
  private persistMode: PersistMode = "auto";
  private dailyDay = "";
  private dailyWrites = 0;
  private devices = new Map<string, DevicePresence>();
  private otaCmds = new Map<string, OtaCommand>();
  private otaBlobs = new Map<string, Uint8Array>();
  private releasesCache: { fetchedMs: number; items: unknown[] } = { fetchedMs: 0, items: [] };

  constructor(state: DurableObjectState) {
    this.state = state;
    this.sql = state.storage.sql;
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS run_batches_v2 (
        id INTEGER PRIMARY KEY,
        rx_ms INTEGER NOT NULL,
        run_id TEXT NOT NULL,
        vehicle TEXT NOT NULL,
        rows_json TEXT NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_batches_run_id ON run_batches_v2(run_id, id);
      CREATE TABLE IF NOT EXISTS runs_meta (
        run_id TEXT PRIMARY KEY,
        vehicle TEXT NOT NULL,
        batches INTEGER NOT NULL,
        start_ms INTEGER NOT NULL,
        end_ms INTEGER NOT NULL
      );
      CREATE TABLE IF NOT EXISTS kv_settings (
        k TEXT PRIMARY KEY,
        v TEXT NOT NULL
      );
    `);

    const saved = [...this.sql.exec(`SELECT v FROM kv_settings WHERE k = 'persist_mode'`)];
    if (saved.length > 0 && isValidPersistMode(saved[0].v)) {
      this.persistMode = saved[0].v;
    }

    const nowInit = Date.now();
    const savedDevs = [...this.sql.exec(`SELECT v FROM kv_settings WHERE k = 'devices_json'`)];
    if (savedDevs.length > 0) {
      try {
        const arr = JSON.parse(String(savedDevs[0].v)) as DevicePresence[];
        if (Array.isArray(arr)) {
          for (const d of arr) {
            if (d?.mac && nowInit - Number(d.last_seen_ms || 0) <= DEVICE_TTL_MS) {
              this.devices.set(String(d.mac), d);
            }
          }
        }
      } catch { /* ignore corrupted cache */ }
    }

    const savedOta = [...this.sql.exec(`SELECT v FROM kv_settings WHERE k = 'ota_cmds_json'`)];
    if (savedOta.length > 0) {
      try {
        const arr = JSON.parse(String(savedOta[0].v)) as OtaCommand[];
        if (Array.isArray(arr)) {
          for (const c of arr) {
            if (c?.mac && nowInit - Number(c.created_ms || 0) <= OTA_CMD_TTL_MS) {
              this.otaCmds.set(String(c.mac).toUpperCase(), c);
            }
          }
        }
      } catch { /* ignore corrupted cache */ }
    }
  }

  private setSetting(k: string, v: string): void {
    this.sql.exec(
      `INSERT INTO kv_settings (k, v) VALUES (?, ?) ON CONFLICT(k) DO UPDATE SET v = excluded.v`,
      k, v
    );
  }

  private syncDailyWrites(nowMs: number): void {
    const { day, startMs } = getUtcDayInfo(nowMs);
    if (this.dailyDay === day) return;
    const activeRuns = [...this.sql.exec(`SELECT run_id FROM runs_meta WHERE end_ms >= ?`, startMs)];
    let batchCount = 0;
    for (const ar of activeRuns) {
      const r = this.sql
        .exec(`SELECT COUNT(*) AS cnt FROM run_batches_v2 WHERE run_id = ? AND rx_ms >= ?`, String(ar.run_id), startMs)
        .one();
      batchCount += Number(r?.cnt ?? 0);
    }
    this.dailyDay = day;
    this.dailyWrites = batchCount * 3;
  }

  private getConfigPayload(nowMs: number) {
    this.syncDailyWrites(nowMs);
    return {
      persist_mode: this.persistMode,
      daily_writes: this.dailyWrites,
      daily_limit: DAILY_WRITE_LIMIT,
      daily_day: this.dailyDay,
      limit_reached: this.dailyWrites >= DAILY_WRITE_LIMIT,
      ws_clients: this.state.getWebSockets().length,
    };
  }

  private getDevicesPayload(nowMs: number) {
    for (const [k, v] of this.devices.entries()) {
      if (nowMs - v.last_seen_ms > DEVICE_TTL_MS) this.devices.delete(k);
    }
    for (const [k, c] of this.otaCmds.entries()) {
      if (nowMs - c.created_ms > OTA_CMD_TTL_MS) {
        this.otaBlobs.delete(c.id);
        this.otaCmds.delete(k);
      }
    }
    return [...this.devices.values()]
      .sort((a, b) => b.last_seen_ms - a.last_seen_ms)
      .map((d) => {
        const ota = this.otaCmds.get(d.mac.toUpperCase());
        return {
          ...d,
          online: nowMs - d.last_seen_ms <= DEVICE_ONLINE_MS,
          age_sec: Math.max(0, Math.round((nowMs - d.last_seen_ms) / 1000)),
          ota: ota
            ? { id: ota.id, version: ota.version, status: ota.status, msg: ota.msg || "", updated_ms: ota.updated_ms }
            : null,
        };
      });
  }

  private broadcastJson(payload: unknown): void {
    const sockets = this.state.getWebSockets();
    if (sockets.length === 0) return;
    const msg = JSON.stringify(payload);
    for (const ws of sockets) {
      try { ws.send(msg); } catch { /* ignore closed socket */ }
    }
  }

  private broadcastDevices(nowMs: number): void {
    this.broadcastJson({ type: "devices", now_ms: nowMs, devices: this.getDevicesPayload(nowMs) });
  }

  private broadcastConfig(nowMs: number): void {
    this.broadcastJson({ type: "config", ...this.getConfigPayload(nowMs) });
  }

  private decodeBatchRow(rec: Record<string, unknown>): TelemetryFrame[] {
    const rxMs = Number(rec.rx_ms ?? 0);
    const runId = String(rec.run_id ?? "default");
    const vehicle = String(rec.vehicle ?? "KV40-01");
    try {
      const rows = JSON.parse(String(rec.rows_json)) as number[][];
      return rows.map((r) => expandRow(r, rxMs, runId, vehicle));
    } catch {
      return [];
    }
  }

  private queryRecentFrames(maxBatches: number): TelemetryFrame[] {
    const raw = [
      ...this.sql.exec(`SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 ORDER BY id DESC LIMIT ?`, maxBatches),
    ];
    raw.reverse();
    const out: TelemetryFrame[] = [];
    for (const r of raw) out.push(...this.decodeBatchRow(r as Record<string, unknown>));
    return out;
  }

  private async readJsonBody(request: Request): Promise<Record<string, unknown> | null> {
    try {
      return (await request.json()) as Record<string, unknown>;
    } catch {
      return null;
    }
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    const nowMs = Date.now();

    if (url.pathname === "/api/ws") {
      if (request.headers.get("Upgrade") !== "websocket") {
        return new Response("Expected WebSocket", { status: 426 });
      }
      const pair = new WebSocketPair();
      const [client, server] = Object.values(pair);
      this.state.acceptWebSocket(server);

      server.send(JSON.stringify({ type: "config", ...this.getConfigPayload(nowMs) }));
      server.send(JSON.stringify({ type: "devices", now_ms: nowMs, devices: this.getDevicesPayload(nowMs) }));
      const recent = this.queryRecentFrames(60);
      if (recent.length > 0) server.send(JSON.stringify({ type: "history", frames: recent }));
      return new Response(null, { status: 101, webSocket: client });
    }

    // ローカル機体プレゼンス登録 (状態変化または5分経過時のみ kv_settings へ永続化)
    if (url.pathname === "/api/presence" && request.method === "POST") {
      const body = await this.readJsonBody(request);
      if (!body) return errResp("invalid_json");
      const mac = String(body.mac || "").trim().toUpperCase();
      if (!mac) return errResp("missing_mac");

      const vehicle = String(body.vehicle || "KV40-01").trim().slice(0, 24) || "KV40-01";
      const entry: DevicePresence = {
        mac, vehicle,
        fw: String(body.fw || "").trim().slice(0, 24),
        ap_ssid: String(body.ap_ssid || `${vehicle}-HUD`).trim().slice(0, 32),
        ip: String(body.ip || "").trim().slice(0, 40),
        ssid: String(body.ssid || "").trim().slice(0, 32),
        rssi: Number(body.rssi ?? 0),
        vesc: Boolean(body.vesc), cam: Boolean(body.cam),
        imu: Boolean(body.imu), gps: Boolean(body.gps),
        sat: Number(body.sat ?? 0), heap: Number(body.heap ?? 0),
        vb: Number(body.vb ?? 0), last_seen_ms: nowMs,
      };
      const prev = this.devices.get(mac);
      const changed =
        !prev || prev.vehicle !== entry.vehicle || (prev.fw || "") !== (entry.fw || "") ||
        prev.ap_ssid !== entry.ap_ssid || prev.ip !== entry.ip || prev.ssid !== entry.ssid ||
        prev.vesc !== entry.vesc || prev.cam !== entry.cam || prev.imu !== entry.imu ||
        prev.gps !== entry.gps || nowMs - prev.last_seen_ms > 5 * 60 * 1000;
      this.devices.set(mac, entry);
      if (changed) this.setSetting("devices_json", JSON.stringify([...this.devices.values()]));
      this.broadcastDevices(nowMs);

      const pendingOta = this.otaCmds.get(mac);
      const otaPayload =
        pendingOta && pendingOta.status === "pending" && nowMs - pendingOta.created_ms <= OTA_CMD_TTL_MS
          ? {
              id: pendingOta.id,
              version: pendingOta.version,
              proxy_path: `/api/ota_bin?mac=${encodeURIComponent(mac)}&id=${encodeURIComponent(pendingOta.id)}`,
            }
          : null;
      return jsonResp({ ok: true, count: this.devices.size, ota: otaPayload });
    }

    if (url.pathname === "/api/ota_cmd" && request.method === "POST") {
      const body = await this.readJsonBody(request);
      if (!body) return errResp("invalid_json");
      const mac = String(body.mac || "").trim().toUpperCase();
      if (!mac) return errResp("missing_mac");

      if (body.cancel) {
        const old = this.otaCmds.get(mac);
        if (old) this.otaBlobs.delete(old.id);
        this.otaCmds.delete(mac);
        this.setSetting("ota_cmds_json", JSON.stringify([...this.otaCmds.values()]));
        this.broadcastDevices(nowMs);
        return jsonResp({ ok: true, canceled: true });
      }
      const binUrl = String(body.url || "").trim();
      if (!isAllowedOtaUrl(binUrl)) return errResp("url_not_allowed (GitHub HTTPS URLのみ許可)");

      const cmd: OtaCommand = {
        id: `ota-${nowMs.toString(36)}`,
        mac,
        url: binUrl,
        version: String(body.version || "custom").trim().slice(0, 32),
        created_ms: nowMs,
        status: "pending",
        msg: "マイコンの次回チェック待ち(最大60秒)",
        updated_ms: nowMs,
      };
      this.otaCmds.set(mac, cmd);
      this.setSetting("ota_cmds_json", JSON.stringify([...this.otaCmds.values()]));
      this.broadcastDevices(nowMs);
      return jsonResp({ ok: true, ota: cmd });
    }

    if (url.pathname === "/api/ota_upload" && request.method === "POST") {
      const mac = (url.searchParams.get("mac") || "").trim().toUpperCase();
      if (!mac) return errResp("missing_mac");
      const version = (url.searchParams.get("version") || "direct-upload").trim().slice(0, 32);
      const ab = await request.arrayBuffer();
      if (ab.byteLength < 100000 || ab.byteLength > OTA_MAX_BYTES) {
        return errResp(`invalid_size (${ab.byteLength} bytes)`);
      }
      const prev = this.otaCmds.get(mac);
      if (prev) this.otaBlobs.delete(prev.id);
      const id = `ota-${nowMs.toString(36)}`;
      this.otaBlobs.set(id, new Uint8Array(ab));
      const cmd: OtaCommand = {
        id, mac, url: `mem://${id}`, version, created_ms: nowMs, status: "pending",
        msg: `直送信準備完了 (${Math.round(ab.byteLength / 1024)}KB / 最大60秒以内に開始)`,
        updated_ms: nowMs,
      };
      this.otaCmds.set(mac, cmd);
      this.setSetting("ota_cmds_json", JSON.stringify([...this.otaCmds.values()]));
      this.broadcastDevices(nowMs);
      return jsonResp({ ok: true, bytes: ab.byteLength, ota: cmd });
    }

    if (url.pathname === "/api/ota_status" && request.method === "POST") {
      const body = await this.readJsonBody(request);
      if (!body) return errResp("invalid_json");
      const mac = String(body.mac || "").trim().toUpperCase();
      const id = String(body.id || "").trim();
      const st = String(body.status || "").trim();
      const msg = String(body.msg || "").trim().slice(0, 120);
      const existing = this.otaCmds.get(mac);
      if (existing && (!id || existing.id === id)) {
        if (st === "pending" || st === "downloading" || st === "ok" || st === "error") existing.status = st;
        existing.msg = msg;
        existing.updated_ms = nowMs;
        if (st === "ok" || st === "error") this.otaBlobs.delete(existing.id);
        this.otaCmds.set(mac, existing);
        this.setSetting("ota_cmds_json", JSON.stringify([...this.otaCmds.values()]));
        this.broadcastDevices(nowMs);
      }
      return jsonResp({ ok: true });
    }

    if (url.pathname === "/api/ota_bin" && request.method === "GET") {
      const mac = (url.searchParams.get("mac") || "").trim().toUpperCase();
      const id = (url.searchParams.get("id") || "").trim();
      const cmd = this.otaCmds.get(mac);
      if (!cmd || cmd.id !== id) return new Response("OTA command not found", { status: 404, headers: CORS_HEADERS });

      if (cmd.url.startsWith("mem://")) {
        const blob = this.otaBlobs.get(cmd.id);
        if (!blob) {
          cmd.status = "error";
          cmd.msg = "一時メモリ期限切れ(再アップロードしてください)";
          cmd.updated_ms = nowMs;
          this.setSetting("ota_cmds_json", JSON.stringify([...this.otaCmds.values()]));
          this.broadcastDevices(nowMs);
          return new Response("Uploaded binary expired", { status: 410, headers: CORS_HEADERS });
        }
        return new Response(blob, {
          status: 200,
          headers: { "Content-Type": "application/octet-stream", "Content-Length": String(blob.byteLength), ...CORS_HEADERS },
        });
      }
      if (!isAllowedOtaUrl(cmd.url)) return new Response("OTA URL not allowed", { status: 403, headers: CORS_HEADERS });
      const upstream = await fetch(cmd.url, { redirect: "follow", headers: { "User-Agent": "kv40-telemetry-worker" } });
      if (!upstream.ok || !upstream.body) return new Response(`Upstream error ${upstream.status}`, { status: 502, headers: CORS_HEADERS });
      const outHeaders = new Headers(CORS_HEADERS);
      outHeaders.set("Content-Type", "application/octet-stream");
      const cl = upstream.headers.get("Content-Length");
      if (cl) outHeaders.set("Content-Length", cl);
      return new Response(upstream.body, { status: 200, headers: outHeaders });
    }

    if (url.pathname === "/api/releases") {
      const forceRefresh = url.searchParams.get("refresh") === "1";
      if (forceRefresh || nowMs - this.releasesCache.fetchedMs > 60000) {
        try {
          const r = await fetch(`https://api.github.com/repos/${GITHUB_REPO}/releases?per_page=10`, {
            headers: { "User-Agent": "kv40-telemetry-worker", Accept: "application/vnd.github+json" },
          });
          if (r.ok) {
            const raw = (await r.json()) as Array<{
              tag_name?: string; name?: string; published_at?: string;
              assets?: Array<{ name?: string; browser_download_url?: string; size?: number }>;
            }>;
            const items = [];
            for (const rel of raw || []) {
              const bin = (rel.assets || []).find((a) => String(a.name || "").endsWith(".bin"));
              if (!bin?.browser_download_url) continue;
              items.push({
                tag: rel.tag_name || "", name: rel.name || rel.tag_name || "",
                published_at: rel.published_at || "", bin_name: bin.name || "firmware.bin",
                bin_url: bin.browser_download_url, size: Number(bin.size || 0),
              });
            }
            this.releasesCache = { fetchedMs: nowMs, items };
          }
        } catch { /* fallback to cache */ }
      }
      return jsonResp({ repo: GITHUB_REPO, releases: this.releasesCache.items });
    }

    if (url.pathname === "/api/devices") {
      return jsonResp({ now_ms: nowMs, devices: this.getDevicesPayload(nowMs) });
    }

    if (url.pathname === "/api/config") {
      if (request.method === "POST") {
        const body = await this.readJsonBody(request);
        if (!body) return errResp("invalid_json");
        if (!isValidPersistMode(body.persist_mode)) return errResp("invalid_persist_mode");
        if (this.persistMode !== body.persist_mode) {
          this.persistMode = body.persist_mode;
          this.setSetting("persist_mode", this.persistMode);
          this.broadcastConfig(nowMs);
        }
        return jsonResp({ ok: true, ...this.getConfigPayload(nowMs) });
      }
      return jsonResp(this.getConfigPayload(nowMs));
    }

    // テレメトリ受信 (コンパクト配列 v=2)
    if (url.pathname === "/api/ingest" && request.method === "POST") {
      const body = await this.readJsonBody(request);
      if (!body) return errResp("invalid_json");
      const vehicle = String(body.vehicle || "KV40-01");
      const runId = String(body.run_id || `${vehicle}-default`);
      const rxNow = Date.now();
      this.syncDailyWrites(rxNow);

      const compactRows = Array.isArray(body.rows) ? (body.rows as number[][]) : [];
      let persisted = false;
      let skipReason = "";

      if (compactRows.length > 0) {
        if (this.persistMode === "off") {
          skipReason = "mode_off";
        } else if (this.dailyWrites >= DAILY_WRITE_LIMIT) {
          skipReason = "daily_limit";
        } else if (this.persistMode === "auto" && !hasMeaningfulData(compactRows)) {
          skipReason = "idle_unconnected";
        } else {
          this.sql.exec(
            `INSERT INTO run_batches_v2 (rx_ms, run_id, vehicle, rows_json) VALUES (?, ?, ?, ?)`,
            rxNow, runId, vehicle, JSON.stringify(compactRows)
          );
          this.sql.exec(
            `INSERT INTO runs_meta (run_id, vehicle, batches, start_ms, end_ms)
             VALUES (?, ?, 1, ?, ?)
             ON CONFLICT(run_id) DO UPDATE SET
               vehicle = excluded.vehicle,
               batches = runs_meta.batches + 1,
               start_ms = MIN(runs_meta.start_ms, excluded.start_ms),
               end_ms = MAX(runs_meta.end_ms, excluded.end_ms)`,
            runId, vehicle, rxNow, rxNow
          );
          this.dailyWrites += 3;
          persisted = true;
        }

        if (this.state.getWebSockets().length > 0) {
          this.broadcastJson({
            type: "batch", vehicle, run_id: runId, persisted,
            skip_reason: skipReason || undefined,
            daily_writes: this.dailyWrites, daily_limit: DAILY_WRITE_LIMIT,
            frames: compactRows.map((r) => expandRow(r, rxNow, runId, vehicle)),
          });
        }
      }
      return jsonResp({
        ok: true, count: compactRows.length, persisted,
        reason: skipReason || undefined, persist_mode: this.persistMode,
        daily_writes: this.dailyWrites, daily_limit: DAILY_WRITE_LIMIT,
      });
    }

    if (url.pathname === "/api/runs") {
      const cursor = this.sql.exec(`SELECT run_id, vehicle, batches, start_ms, end_ms FROM runs_meta ORDER BY end_ms DESC`);
      return jsonResp({ runs: [...cursor] });
    }

    if (url.pathname === "/api/export.csv") {
      const runIdFilter = url.searchParams.get("run_id") || "";
      const sinceMs = Number(url.searchParams.get("since_ms") || 0);
      const cursor = runIdFilter
        ? this.sql.exec(`SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 WHERE run_id = ? ORDER BY id ASC`, runIdFilter)
        : sinceMs > 0
          ? this.sql.exec(`SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 WHERE rx_ms >= ? ORDER BY id ASC`, sinceMs)
          : this.sql.exec(`SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 ORDER BY id ASC`);

      const lines = [CSV_COLS.join(",")];
      let firstRxMs = 0;
      for (const row of cursor) {
        if (!firstRxMs) firstRxMs = Number(row.rx_ms ?? 0);
        for (const f of this.decodeBatchRow(row as Record<string, unknown>)) {
          lines.push(CSV_COLS.map((c) => String(f[c] ?? "")).join(","));
        }
      }
      const jst = new Date((firstRxMs || Date.now()) + 9 * 3600 * 1000);
      const pad = (n: number) => String(n).padStart(2, "0");
      const stamp = `${jst.getUTCFullYear()}-${pad(jst.getUTCMonth() + 1)}-${pad(jst.getUTCDate())}_${pad(jst.getUTCHours())}${pad(jst.getUTCMinutes())}`;
      const safeId = runIdFilter ? runIdFilter.replace(/[^a-zA-Z0-9._-]/g, "_") : "all";
      const fname = `${stamp}_${safeId}.csv`;
      return new Response(lines.join("\n"), {
        headers: {
          "Content-Type": "text/csv; charset=utf-8",
          "Content-Disposition": `attachment; filename="${fname}"`,
          ...CORS_HEADERS,
        },
      });
    }

    if (url.pathname === "/api/delete_run" && request.method === "POST") {
      const body = await this.readJsonBody(request);
      if (!body) return errResp("invalid_json");
      const targetRunId = typeof body.run_id === "string" ? body.run_id.trim() : "";
      if (!targetRunId) return errResp("missing_run_id");
      const metaRows = [...this.sql.exec(`SELECT batches FROM runs_meta WHERE run_id = ?`, targetRunId)];
      const deletedBatches = metaRows.length > 0 ? Number(metaRows[0].batches ?? 0) : 0;
      this.sql.exec(`DELETE FROM run_batches_v2 WHERE run_id = ?`, targetRunId);
      this.sql.exec(`DELETE FROM runs_meta WHERE run_id = ?`, targetRunId);
      this.syncDailyWrites(nowMs);
      this.dailyWrites += deletedBatches * 2 + 1;
      this.broadcastConfig(nowMs);
      return jsonResp({ ok: true, deleted_run_id: targetRunId, deleted_batches: deletedBatches, ...this.getConfigPayload(nowMs) });
    }

    return new Response("Not Found", { status: 404, headers: CORS_HEADERS });
  }

  async webSocketMessage(ws: WebSocket, message: string | ArrayBuffer): Promise<void> {
    if (typeof message === "string" && message === "ping") {
      try { ws.send("pong"); } catch { /* ignore */ }
    }
  }

  async webSocketClose(ws: WebSocket): Promise<void> {
    try { ws.close(); } catch { /* ignore */ }
  }

  async webSocketError(ws: WebSocket): Promise<void> {
    try { ws.close(); } catch { /* ignore */ }
  }
}
