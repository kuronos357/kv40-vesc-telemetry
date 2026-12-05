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

const CSV_COLS: (keyof TelemetryFrame)[] = [
  "rx_ms", "run_id", "vehicle", ...ROW_KEYS,
];

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers": "Content-Type, X-KV40-Key",
};

type PersistMode = "auto" | "on" | "off";
const HUB_SESSION_NAME = "kv40-main-session-v2";
const DAILY_WRITE_LIMIT = 80000; // Free枠 100,000 rows_written/日 の80%で安全停止
const DEVICE_TTL_MS = 15 * 60 * 1000; // 15分無応答でメモリから自動削除
const DEVICE_ONLINE_MS = 150 * 1000;  // 2.5分以内をオンライン扱い

interface DevicePresence {
  mac: string;
  vehicle: string;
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

function isValidPersistMode(v: unknown): v is PersistMode {
  return v === "auto" || v === "on" || v === "off";
}

function getUtcDayInfo(nowMs: number): { day: string; startMs: number } {
  const d = new Date(nowMs);
  const startMs = Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate());
  const day = new Date(startMs).toISOString().slice(0, 10);
  return { day, startMs };
}

// AUTOモード時の保存対象判定: VESC接続/稼働またはGPS測位の有効データを含むバッチのみ保存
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
      vb > 1.0 ||
      tf > 0.5 ||
      Math.abs(ib) > 0.1 ||
      Math.abs(im) > 0.1 ||
      Math.abs(spd) > 0.1 ||
      Math.abs(thr) > 0.02 ||
      flt !== 0 ||
      (sat > 0 && (Math.abs(lat) > 0.01 || Math.abs(lon) > 0.01))
    ) {
      return true;
    }
  }
  return false;
}

function expandRow(row: number[], rxMs: number, runId: string, vehicle: string): TelemetryFrame {
  return {
    rx_ms: rxMs,
    run_id: runId,
    vehicle,
    ts: Number(row[0] ?? 0),
    vb: Number(row[1] ?? 0),
    ib: Number(row[2] ?? 0),
    vm: Number(row[3] ?? 0),
    im: Number(row[4] ?? 0),
    duty: Number(row[5] ?? 0),
    pwr: Number(row[6] ?? 0),
    wh: Number(row[7] ?? 0),
    ah: Number(row[8] ?? 0),
    soc: Number(row[9] ?? 0),
    spd: Number(row[10] ?? 0),
    dist: Number(row[11] ?? 0),
    tf: Number(row[12] ?? 0),
    flt: Number(row[13] ?? 0),
    lat: Number(row[14] ?? 0),
    lon: Number(row[15] ?? 0),
    gspd: Number(row[16] ?? 0),
    sat: Number(row[17] ?? 0),
    ax: Number(row[18] ?? 0),
    ay: Number(row[19] ?? 0),
    az: Number(row[20] ?? 0),
    thr: Number(row[21] ?? 0),
    mode: Number(row[22] ?? 0),
  };
}

function normalizeToRow(f: Partial<TelemetryFrame>): number[] {
  return ROW_KEYS.map((k) => Number(f[k] ?? 0));
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: CORS_HEADERS });
    }
    const url = new URL(request.url);

    if (
      (url.pathname === "/api/ingest" ||
        url.pathname === "/api/presence" ||
        url.pathname === "/api/clear" ||
        url.pathname === "/api/delete_run" ||
        url.pathname === "/api/config") &&
      request.method === "POST"
    ) {
      const key = request.headers.get("X-KV40-Key") || "";
      if (env.INGEST_KEY && key !== env.INGEST_KEY) {
        try {
          await request.arrayBuffer();
        } catch {
          // ストリーム読み捨て失敗は無視
        }
        return new Response("Unauthorized", { status: 401, headers: CORS_HEADERS });
      }
      const id = env.TELEMETRY_HUB.idFromName(HUB_SESSION_NAME);
      const stub = env.TELEMETRY_HUB.get(id);
      return stub.fetch(request);
    }

    const id = env.TELEMETRY_HUB.idFromName(HUB_SESSION_NAME);
    const stub = env.TELEMETRY_HUB.get(id);

    if (
      url.pathname === "/api/ws" ||
      url.pathname === "/api/export.csv" ||
      url.pathname === "/api/history" ||
      url.pathname === "/api/runs" ||
      url.pathname === "/api/stats" ||
      url.pathname === "/api/devices" ||
      url.pathname === "/api/config"
    ) {
      return stub.fetch(request);
    }

    return new Response(
      JSON.stringify({ service: "kv40-telemetry-worker", storage: "do-sqlite-v4-indexed", status: "ok" }),
      { headers: { "Content-Type": "application/json", ...CORS_HEADERS } }
    );
  },
};

export class TelemetryHub implements DurableObject {
  private state: DurableObjectState;
  private sql: SqlStorage;
  private persistMode: PersistMode = "auto";
  private dailyDay = "";
  private dailyWrites = 0;
  private devices = new Map<string, DevicePresence>();

  constructor(state: DurableObjectState) {
    this.state = state;
    this.sql = state.storage.sql;
    // Freeプラン10万rows_written/日 & 500万rows_read/日 両立設計:
    // 1. AUTOINCREMENTを使わず INTEGER PRIMARY KEY のみ
    // 2. (run_id, id) インデックスでセッション別エクスポート・削除のフルスキャンを排除
    // 3. runs_meta サマリテーブルで /api/runs や /api/stats の rows_read を全バッチ数 -> セッション数へ圧縮
    //    (1バッチ書込 = 本体1 + index1 + runs_meta1 = 3 rows_written。40分連続走行でも無料枠の2〜7%)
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

    // Hibernation復帰時に機体一覧を復元 (1行のみ読込)
    const savedDevs = [...this.sql.exec(`SELECT v FROM kv_settings WHERE k = 'devices_json'`)];
    if (savedDevs.length > 0) {
      try {
        const arr = JSON.parse(String(savedDevs[0].v)) as DevicePresence[];
        const nowInit = Date.now();
        if (Array.isArray(arr)) {
          for (const d of arr) {
            if (d && d.mac && nowInit - Number(d.last_seen_ms || 0) <= DEVICE_TTL_MS) {
              this.devices.set(String(d.mac), d);
            }
          }
        }
      } catch {
        // 破損時は空で継続
      }
    }

    // 既存データから runs_meta を初回のみバックフィル
    const migrated = [...this.sql.exec(`SELECT v FROM kv_settings WHERE k = 'runs_meta_v1'`)];
    if (migrated.length === 0) {
      this.sql.exec(`
        INSERT OR REPLACE INTO runs_meta (run_id, vehicle, batches, start_ms, end_ms)
        SELECT run_id, vehicle, COUNT(*), MIN(rx_ms), MAX(rx_ms)
        FROM run_batches_v2
        GROUP BY run_id, vehicle;
        INSERT INTO kv_settings (k, v) VALUES ('runs_meta_v1', '1')
        ON CONFLICT(k) DO UPDATE SET v = '1';
      `);
    }
  }

  private syncDailyWrites(nowMs: number): void {
    const { day, startMs } = getUtcDayInfo(nowMs);
    if (this.dailyDay === day) return;
    // 当日アクティブなセッションが runs_meta に無ければフルスキャンせず 0 確定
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
      if (nowMs - v.last_seen_ms > DEVICE_TTL_MS) {
        this.devices.delete(k);
      }
    }
    return [...this.devices.values()]
      .sort((a, b) => b.last_seen_ms - a.last_seen_ms)
      .map((d) => ({
        ...d,
        online: nowMs - d.last_seen_ms <= DEVICE_ONLINE_MS,
        age_sec: Math.max(0, Math.round((nowMs - d.last_seen_ms) / 1000)),
      }));
  }

  private broadcastDevices(nowMs: number): void {
    const sockets = this.state.getWebSockets();
    if (sockets.length === 0) return;
    const msg = JSON.stringify({
      type: "devices",
      now_ms: nowMs,
      devices: this.getDevicesPayload(nowMs),
    });
    for (const ws of sockets) {
      try {
        ws.send(msg);
      } catch {
        // 切断済みソケットは無視
      }
    }
  }

  private broadcastConfig(nowMs: number): void {
    const sockets = this.state.getWebSockets();
    if (sockets.length === 0) return;
    const msg = JSON.stringify({ type: "config", ...this.getConfigPayload(nowMs) });
    for (const ws of sockets) {
      try {
        ws.send(msg);
      } catch {
        // 切断済みソケットは無視
      }
    }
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
    const cursor = this.sql.exec(
      `SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 ORDER BY id DESC LIMIT ?`,
      maxBatches
    );
    const raw = [...cursor];
    raw.reverse();
    const out: TelemetryFrame[] = [];
    for (const r of raw) {
      out.push(...this.decodeBatchRow(r as Record<string, unknown>));
    }
    return out;
  }

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    const nowMs = Date.now();

    // WebSocket 接続 (ピットPC PWA)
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
      if (recent.length > 0) {
        server.send(JSON.stringify({ type: "history", frames: recent }));
      }
      return new Response(null, { status: 101, webSocket: client });
    }

    // ローカル機体プレゼンス登録 (SQLite書込ゼロ・DOメモリのみ)
    if (url.pathname === "/api/presence" && request.method === "POST") {
      let body: Record<string, unknown> = {};
      try {
        body = (await request.json()) as Record<string, unknown>;
      } catch {
        return new Response(JSON.stringify({ ok: false, error: "invalid_json" }), {
          status: 400,
          headers: { "Content-Type": "application/json", ...CORS_HEADERS },
        });
      }
      const mac = String(body.mac || "").trim().toUpperCase();
      if (!mac) {
        return new Response(JSON.stringify({ ok: false, error: "missing_mac" }), {
          status: 400,
          headers: { "Content-Type": "application/json", ...CORS_HEADERS },
        });
      }
      const vehicle = String(body.vehicle || "KV40-01").trim().slice(0, 24) || "KV40-01";
      const entry: DevicePresence = {
        mac,
        vehicle,
        ap_ssid: String(body.ap_ssid || `${vehicle}-HUD`).trim().slice(0, 32),
        ip: String(body.ip || "").trim().slice(0, 40),
        ssid: String(body.ssid || "").trim().slice(0, 32),
        rssi: Number(body.rssi ?? 0),
        vesc: Boolean(body.vesc),
        cam: Boolean(body.cam),
        imu: Boolean(body.imu),
        gps: Boolean(body.gps),
        sat: Number(body.sat ?? 0),
        heap: Number(body.heap ?? 0),
        vb: Number(body.vb ?? 0),
        last_seen_ms: nowMs,
      };
      const prev = this.devices.get(mac);
      const changed =
        !prev ||
        prev.vehicle !== entry.vehicle ||
        prev.ap_ssid !== entry.ap_ssid ||
        prev.ip !== entry.ip ||
        prev.ssid !== entry.ssid ||
        prev.vesc !== entry.vesc ||
        prev.cam !== entry.cam ||
        prev.imu !== entry.imu ||
        prev.gps !== entry.gps ||
        nowMs - prev.last_seen_ms > 5 * 60 * 1000;
      this.devices.set(mac, entry);
      if (changed) {
        this.sql.exec(
          `INSERT INTO kv_settings (k, v) VALUES ('devices_json', ?) ON CONFLICT(k) DO UPDATE SET v = excluded.v`,
          JSON.stringify([...this.devices.values()])
        );
      }
      this.broadcastDevices(nowMs);
      return new Response(JSON.stringify({ ok: true, count: this.devices.size }), {
        headers: { "Content-Type": "application/json", ...CORS_HEADERS },
      });
    }

    // オンライン機体一覧取得 (SQLite読込ゼロ)
    if (url.pathname === "/api/devices") {
      return new Response(
        JSON.stringify({ now_ms: nowMs, devices: this.getDevicesPayload(nowMs) }),
        { headers: { "Content-Type": "application/json", ...CORS_HEADERS } }
      );
    }

    // DB保存モード・日次消費量の取得 / 更新
    if (url.pathname === "/api/config") {
      if (request.method === "POST") {
        let body: { persist_mode?: unknown } = {};
        try {
          body = (await request.json()) as { persist_mode?: unknown };
        } catch {
          return new Response(JSON.stringify({ ok: false, error: "invalid_json" }), {
            status: 400,
            headers: { "Content-Type": "application/json", ...CORS_HEADERS },
          });
        }
        if (!isValidPersistMode(body.persist_mode)) {
          return new Response(JSON.stringify({ ok: false, error: "invalid_persist_mode" }), {
            status: 400,
            headers: { "Content-Type": "application/json", ...CORS_HEADERS },
          });
        }
        if (this.persistMode !== body.persist_mode) {
          this.persistMode = body.persist_mode;
          this.sql.exec(
            `INSERT INTO kv_settings (k, v) VALUES ('persist_mode', ?) ON CONFLICT(k) DO UPDATE SET v = excluded.v`,
            this.persistMode
          );
          this.broadcastConfig(nowMs);
        }
        return new Response(JSON.stringify({ ok: true, ...this.getConfigPayload(nowMs) }), {
          headers: { "Content-Type": "application/json", ...CORS_HEADERS },
        });
      }
      return new Response(JSON.stringify(this.getConfigPayload(nowMs)), {
        headers: { "Content-Type": "application/json", ...CORS_HEADERS },
      });
    }

    // テレメトリ受信 (コンパクト配列 v=2 および旧オブジェクト形式 frames 両対応)
    if (url.pathname === "/api/ingest" && request.method === "POST") {
      const body = (await request.json()) as {
        v?: number;
        vehicle?: string;
        run_id?: string;
        rows?: number[][];
        frames?: Partial<TelemetryFrame>[];
      };
      const vehicle = body.vehicle || "KV40-01";
      const runId = body.run_id || `${vehicle}-default`;
      const rxNow = Date.now();
      this.syncDailyWrites(rxNow);

      let compactRows: number[][] = [];
      if (Array.isArray(body.rows)) {
        compactRows = body.rows;
      } else if (Array.isArray(body.frames)) {
        compactRows = body.frames.map(normalizeToRow);
      }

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
            rxNow,
            runId,
            vehicle,
            JSON.stringify(compactRows)
          );
          this.sql.exec(
            `INSERT INTO runs_meta (run_id, vehicle, batches, start_ms, end_ms)
             VALUES (?, ?, 1, ?, ?)
             ON CONFLICT(run_id) DO UPDATE SET
               vehicle = excluded.vehicle,
               batches = runs_meta.batches + 1,
               start_ms = MIN(runs_meta.start_ms, excluded.start_ms),
               end_ms = MAX(runs_meta.end_ms, excluded.end_ms)`,
            runId,
            vehicle,
            rxNow,
            rxNow
          );
          this.dailyWrites += 3;
          persisted = true;
        }

        // ピットPWA接続中のみ WebSocket 配信 (rows_written = 0)
        const sockets = this.state.getWebSockets();
        if (sockets.length > 0) {
          const expanded = compactRows.map((r) => expandRow(r, rxNow, runId, vehicle));
          const msg = JSON.stringify({
            type: "batch",
            vehicle,
            run_id: runId,
            persisted,
            skip_reason: skipReason || undefined,
            daily_writes: this.dailyWrites,
            daily_limit: DAILY_WRITE_LIMIT,
            frames: expanded,
          });
          for (const ws of sockets) {
            try {
              ws.send(msg);
            } catch {
              // 切断済みソケットは無視
            }
          }
        }
      }
      return new Response(
        JSON.stringify({
          ok: true,
          count: compactRows.length,
          persisted,
          reason: skipReason || undefined,
          persist_mode: this.persistMode,
          daily_writes: this.dailyWrites,
          daily_limit: DAILY_WRITE_LIMIT,
        }),
        { headers: { "Content-Type": "application/json", ...CORS_HEADERS } }
      );
    }

    // 走行セッション(run_id)一覧 (runs_meta から高速取得: rows_read = セッション数のみ)
    if (url.pathname === "/api/runs") {
      const cursor = this.sql.exec(`
        SELECT run_id, vehicle, batches, start_ms, end_ms
        FROM runs_meta
        ORDER BY end_ms DESC
      `);
      return new Response(JSON.stringify({ runs: [...cursor] }), {
        headers: { "Content-Type": "application/json", ...CORS_HEADERS },
      });
    }

    // 保存統計情報 (runs_meta から集計: 全件スキャン回避)
    if (url.pathname === "/api/stats") {
      const row = this.sql
        .exec(`SELECT COALESCE(SUM(batches), 0) AS batches, COUNT(*) AS run_count, MIN(start_ms) AS first_ms, MAX(end_ms) AS last_ms FROM runs_meta`)
        .one();
      return new Response(
        JSON.stringify({
          ...row,
          storage: "do-sqlite-v4-indexed",
          ...this.getConfigPayload(nowMs),
        }),
        { headers: { "Content-Type": "application/json", ...CORS_HEADERS } }
      );
    }

    // JSON履歴取得
    if (url.pathname === "/api/history") {
      const limit = Math.min(1000, Math.max(1, Number(url.searchParams.get("batches") || 200)));
      return new Response(JSON.stringify({ frames: this.queryRecentFrames(limit) }), {
        headers: { "Content-Type": "application/json", ...CORS_HEADERS },
      });
    }

    // ML・事後解析用 CSVエクスポート (?run_id=... でセッション別抽出可)
    if (url.pathname === "/api/export.csv") {
      const runIdFilter = url.searchParams.get("run_id") || "";
      const sinceMs = Number(url.searchParams.get("since_ms") || 0);
      let cursor: SqlStorageCursor<Record<string, SqlStorageValue>>;
      if (runIdFilter) {
        cursor = this.sql.exec(
          `SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 WHERE run_id = ? ORDER BY id ASC`,
          runIdFilter
        );
      } else if (sinceMs > 0) {
        cursor = this.sql.exec(
          `SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 WHERE rx_ms >= ? ORDER BY id ASC`,
          sinceMs
        );
      } else {
        cursor = this.sql.exec(
          `SELECT rx_ms, run_id, vehicle, rows_json FROM run_batches_v2 ORDER BY id ASC`
        );
      }

      const lines = [CSV_COLS.join(",")];
      for (const row of cursor) {
        const frames = this.decodeBatchRow(row as Record<string, unknown>);
        for (const f of frames) {
          lines.push(CSV_COLS.map((c) => String(f[c] ?? "")).join(","));
        }
      }
      const fname = runIdFilter ? `kv40_${runIdFilter}.csv` : `kv40_all_${Date.now()}.csv`;
      return new Response(lines.join("\n"), {
        headers: {
          "Content-Type": "text/csv; charset=utf-8",
          "Content-Disposition": `attachment; filename="${fname}"`,
          ...CORS_HEADERS,
        },
      });
    }

    // 単一セッション個別削除 (X-KV40-Key必須: Google Drive退避確認後の不要セッション整理用)
    if (url.pathname === "/api/delete_run" && request.method === "POST") {
      let body: { run_id?: unknown } = {};
      try {
        body = (await request.json()) as { run_id?: unknown };
      } catch {
        return new Response(JSON.stringify({ ok: false, error: "invalid_json" }), {
          status: 400,
          headers: { "Content-Type": "application/json", ...CORS_HEADERS },
        });
      }
      const targetRunId = typeof body.run_id === "string" ? body.run_id.trim() : "";
      if (!targetRunId) {
        return new Response(JSON.stringify({ ok: false, error: "missing_run_id" }), {
          status: 400,
          headers: { "Content-Type": "application/json", ...CORS_HEADERS },
        });
      }
      const metaRows = [...this.sql.exec(`SELECT batches FROM runs_meta WHERE run_id = ?`, targetRunId)];
      const deletedBatches = metaRows.length > 0 ? Number(metaRows[0].batches ?? 0) : 0;
      this.sql.exec(`DELETE FROM run_batches_v2 WHERE run_id = ?`, targetRunId);
      this.sql.exec(`DELETE FROM runs_meta WHERE run_id = ?`, targetRunId);
      this.syncDailyWrites(nowMs);
      // 削除自体も SQLite rows_written を消費するため概算を加算して安全ガードに反映
      this.dailyWrites += deletedBatches * 2 + 1;
      this.broadcastConfig(nowMs);
      return new Response(
        JSON.stringify({
          ok: true,
          deleted_run_id: targetRunId,
          deleted_batches: deletedBatches,
          ...this.getConfigPayload(nowMs),
        }),
        { headers: { "Content-Type": "application/json", ...CORS_HEADERS } }
      );
    }

    // セッションログ明示削除 (X-KV40-Key必須)
    if (url.pathname === "/api/clear" && request.method === "POST") {
      try {
        await request.arrayBuffer();
      } catch {
        // 空/切断ボディ無視
      }
      this.sql.exec(`DELETE FROM run_batches_v2`);
      this.sql.exec(`DELETE FROM runs_meta`);
      this.dailyDay = "";
      this.syncDailyWrites(nowMs);
      this.broadcastConfig(nowMs);
      return new Response(JSON.stringify({ ok: true, ...this.getConfigPayload(nowMs) }), {
        headers: { "Content-Type": "application/json", ...CORS_HEADERS },
      });
    }

    return new Response("Not Found", { status: 404, headers: CORS_HEADERS });
  }

  async webSocketMessage(ws: WebSocket, message: string | ArrayBuffer): Promise<void> {
    if (typeof message === "string" && message === "ping") {
      try {
        ws.send("pong");
      } catch {
        // 送信失敗時は無視
      }
    }
  }

  async webSocketClose(ws: WebSocket): Promise<void> {
    try {
      ws.close();
    } catch {
      // 既にクローズ済みの場合は無視
    }
  }

  async webSocketError(ws: WebSocket): Promise<void> {
    try {
      ws.close();
    } catch {
      // クローズ失敗は無視
    }
  }
}
