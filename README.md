# kv40-vesc-telemetry

KV-40（単3 NiMH 40S1P 電動車両）向けの車載制御・テレメトリ・リアカメラ・HUD PWA・クラウドピット監視システム（ver1）です。

## システム構成

```mermaid
flowchart LR
  subgraph Power["駆動系"]
    BAT["40S1P 単3 NiMH<br/>(5A/本 レギュ)"]
    VESC["Flipsky FSESC 4.12<br/>FW 6.06 / FOC"]
    MOT["Leafbike 14inch<br/>1000W ハブモーター<br/>(23極対 / Hall)"]
    BAT --> VESC --> MOT
  end

  subgraph Edge["車載ハブ: M5AtomS3R M12 (ESP32-S3)"]
    CORE1["Core 1: ctrl_telem (5Hz)<br/>VESC UART2 (G1/G2)<br/>GPS UART1 (G5/G6)<br/>IMU I2C (G45/G0)"]
    CAM["内蔵カメラ GC0308<br/>(JPEG /jpg)"]
    SRV["HTTP :80 / WS :82<br/>TCP Bridge :65102<br/>NVS 設定・プリセット"]
    CORE0["Core 0: cloud_up<br/>1秒バッチ HTTPS POST<br/>(AUTO: 静止30秒で休止)"]
    CORE1 --> SRV
    CAM --> SRV
    CORE1 --> CORE0
  end

  subgraph Local["車載 / 手元 (テザリングLAN / SoftAP KV40-HUD)"]
    HUD["運転手スマホ HUD PWA"]
    DEV["開発PC / VESC Tool<br/>Python FOC同定 / 無線OTA"]
  end

  subgraph Cloud["Cloudflare"]
    WRK["Workers + Durable Objects<br/>telemetry-worker"]
    PIT["Pages: Pit Monitor PWA<br/>pit-pwa"]
    WRK --> PIT
  end

  VESC <-->|"UART 115200bps (TX/RX/GND)"| CORE1
  SRV <-->|"HTTP / WS :82"| HUD
  SRV <-->|"TCP :65102 / HTTP :80"| DEV
  CORE0 -->|"POST /api/ingest"| WRK
```

## ディレクトリ構成

| パス | 内容 |
|---|---|
| `firmware/` | M5AtomS3R M12 用 PlatformIO ファームウェア（VESC UART 制御・HUD PWA・リアカメラ・無線 OTA・TCP-UART ブリッジ） |
| `telemetry-worker/` | Cloudflare Workers + Durable Objects（SQLite）によるテレメトリ受信・蓄積・配信 API |
| `pit-pwa/` | Cloudflare Pages 向けピット監視 PWA（リアルタイム計器・グラフ・履歴・保存モード切替） |
| `tools/` | FSESC 4.12 向け低電流 FOC/Hall 同定スクリプト、VESC 設定復元スクリプト、Web Serial 初期書込ツール |
| `vesc_backups/` | Leafbike 14inch 実測 FOC/Hall パラメータ JSON と `mcconf` / `appconf` バイナリバックアップ |

## ハードウェア仕様・ピンアサイン

- **車載マイコン**: M5AtomS3R M12 (ESP32-S3) + Atomic GPS Base v2.0
- **ESC**: Flipsky FSESC 4.12 (`HW 410`, `FW 6.06 no_hw_limits`, `DRV8302`)
- **モーター**: Leafbike 14inch 48V 1000W ダイレクトドライブハブモーター（23 極対 / 46 ポール、タイヤ外周 `1.115 m`）
- **実測 FOC 定数**: `R = 47.642 mΩ`, `L = 84.31 μH`, `Ld-Lq = 20.28 μH`, `Flux = 15.607 mWb`, `Kp = 0.084311`, `Ki = 47.642`, `Observer Gain = 4.105e6`
- **バッテリー**: 単3 NiMH 40S1P（レギュレーション上限 `5.0 A/本`、回生 `0 A`）

| 接続先 | ピン | 備考 |
|---|---|---|
| VESC UART2 | `TX = G1`, `RX = G2` | 115200 bps。Grove の 5V 線は未接続（TX/RX/GND のみ） |
| Atomic GPS UART1 | `RX = G5`, `TX = G6` | 115200 bps |
| 内蔵 IMU (BMI270/BMM150) | `SDA = G45`, `SCL = G0` | I2C |
| 内蔵カメラ (GC0308) | `PWDN = -1`, `POWER = G18 (LOW=ON)` | 詳細は `firmware/include/config.h` 参照 |
| スロットル ADC (予備) | `GPIO 7` (`ADC1_CH6`) | `THROTTLE_MODE = 1` 時のみ使用 |

## 主な機能（ver1）

- **車載 HUD PWA (`http://<AtomS3R-IP>/`)**: 速度・電圧・電池/モーター電流・電力・温度・リアカメラ映像のリアルタイム表示、OS 依存なしの画面回転切替 (`AUTO / 0° / 90° / 180° / 270°`)、デッドマン式ソフトスロットル。
- **VESC 無線設定・保守**: 4 スロット出力プリセット（NVS 保存・再起動なしで VESC とマイコン設定を同時反映）、モーター回転方向切替、ワンタップ Hall センサー再同定 (`POST /api/vesc/detect_hall`)、VESC Tool 透過 TCP-UART ブリッジ (`:65102`)。
- **無線 OTA (`http://<AtomS3R-IP>/update`)**: ブラウザまたは `curl` からのファームウェア更新。
- **クラウド・ピット連携**: 5 Hz 計測データを 1 秒バッチで Cloudflare Workers へ送信（AUTO モード時は走行・電流検知で自動送信、静止 30 秒で休止）。

## セットアップ

### 1. ファームウェア (`firmware/`)

`firmware/include/secrets.example.h` を `firmware/include/secrets.h` にコピーして Wi-Fi・Cloudflare 送信先・`TELEMETRY_KEY` を記入し、PlatformIO でビルド・書き込みします。

```bash
cd firmware
cp include/secrets.example.h include/secrets.h
pio run
```

無線 OTA 書き込み例（車体搭載時の安定転送設定）:

```bash
curl --http1.0 --limit-rate 100k -F "firmware=@.pio/build/m5stack-atoms3r-m12/firmware.bin" http://<AtomS3R-IP>/update
```

### 2. Cloudflare Workers (`telemetry-worker/`)

```bash
cd telemetry-worker
npm install
npx wrangler secret put INGEST_KEY
npx wrangler deploy
```

### 3. ピット監視 PWA (`pit-pwa/`)

Cloudflare Pages へデプロイし、画面上部の Worker URL 欄に手順 2 で発行された Workers の URL を入力して接続します。

```bash
npx wrangler pages deploy pit-pwa --project-name kv40-pit-monitor
```

### 4. VESC FOC / Hall 同定 (`tools/`)

AtomS3R の TCP ブリッジ (`:65102`) 経由で、FSESC 4.12 に過電流をかけずに R/L・磁束鎖交数・Hall テーブルを同定できます。

```bash
python3 tools/vesc_foc_detect_412.py --host <AtomS3R-IP> --port 65102
```
