# kv40-vesc-telemetry

VESC（FW 6.x）搭載の電動エコラン車両・小型 EV 向けに開発した、**M5AtomS3R M12（ESP32-S3）＋ Cloudflare Workers / Pages** ベースの車載制御・後方カメラ・テレメトリ・ピット監視システムです。

リファレンス車両は KV-40（単3 NiMH 40S1P / Flipsky FSESC 4.12 / 14 インチハブモーター）ですが、電池電圧・電流上限・タイヤ外周長・モーター極対数・出力プリセットはすべて Web UI から無線設定できるため、他の VESC ベース車両へそのまま転用できます。

## システム構成

電装は **動力系（VESC）**・**計器制御系（5V 独立給電）**・**ローカル接続（常時 AP+STA 自動分離）**・**Cloudflare ピット監視** の 4 層で構成されます。

```mermaid
flowchart TB
  subgraph Power["動力系 (VESC / モーター)"]
    direction LR
    BAT["駆動用バッテリー<br/>プリチャージ＋ブレーカ"]
    VESC["VESC (FW 6.x / FOC)<br/>回生・電流・電圧リミット"]
    MOT["ハブモーター<br/>3相 ＋ Hall センサー"]
    BAT --> VESC --> MOT
  end

  subgraph Edge["車載ハブ: M5AtomS3R M12 (USB 5V 独立給電)"]
    direction LR
    THR["アクセルレバー<br/>Phase1: VESC ADC1<br/>Phase2: MCU ADC"]
    CORE1["Core 1: 制御・計測 5Hz<br/>VESC / GPS / IMU / Camera"]
    SRV["HTTP :80 / WS :82<br/>MJPEG :81 / TCP :65102"]
    CORE0["Core 0: クラウド送信<br/>1秒バッチ ＋ 60秒生存報告"]
    THR --> CORE1
    CORE1 --> SRV
    CORE1 --> CORE0
  end

  subgraph Local["ローカル接続 (常時 AP+STA 自動分離)"]
    direction LR
    RIDER["SoftAP: &lt;機体ID&gt;-HUD<br/>192.168.4.1<br/>純粋ライダー用 HUD"]
    DEV["同一LAN: STA IP / mDNS<br/>開発者モード UI<br/>グラフ・設定・バック・OTA"]
  end

  subgraph Cloud["Cloudflare (Free 枠対応)"]
    direction LR
    WRK["Workers + Durable Objects<br/>telemetry-worker"]
    PIT["Pages: Pit Monitor PWA<br/>複数機体切替・ログ・Drive同期"]
    WRK --> PIT
  end

  VESC <-->|"UART 115200bps 3線のみ<br/>(TX/RX/GND・5V線未接続)"| CORE1
  SRV <-->|"SoftAP"| RIDER
  SRV <-->|"同一LAN"| DEV
  CORE0 -->|"HTTPS POST (2.4GHz)"| WRK
```

## 主な特徴と 3 つの UI（PWA）

マイコンは常時 `WIFI_AP_STA` で稼働し、アクセス元インターフェース（SoftAP `192.168.4.1` か同一 LAN 側 IP か）を自動判定して画面を振り分けます。ホーム画面追加時は役割ごとに 3 色のアイコン（緑 / シアン / 橙）で見分けられます。

| UI | 接続先 | 主な機能 |
| --- | --- | --- |
| **ライダー用 HUD**（緑） | 車載 SoftAP `<機体ID>-HUD`<br />`http://192.168.4.1/`（全機共通・オフライン完結） | 後方カメラ映像（90° 回転・画質切替）、速度・電圧・電流・電力・Wh・温度表示、OS 非依存の画面回転、`MODE` / `CUT` / `CAM` / `TRIP RST`。設定ボタンやテスト系を排し、下部 `NET` / SSID タップ時のみ接続先 Wi-Fi 設定を開けます。 |
| **開発者モード UI**（橙） | 同一 LAN<br />`http://<マイコンIP>/`・`http://kv40.local/` | 全センサー詳細監視、直近 2 分のオフラインライブグラフ、4 スロット出力プリセット（VESC + MCU 即時同期）、双方向デッドマン式ソフトスロットル（前進中インターロック付き運搬バック）、ワンタップ Hall 再同定、VESC Tool 透過 TCP ブリッジ（`:65102`）、診断ログ（`/logs`）、内蔵無線 OTA。 |
| **Pit Monitor PWA**（シアン） | インターネット経由<br />Cloudflare Pages | 複数機体の自動検出（MAC 識別・`VESC/CAM/IMU/GPS/HEAP` セルフチェック）とカードクリックによる監視対象切替、5 Hz ライブグラフ、GPS 軌跡マップ、ラップ計測、IndexedDB ローカル保全、CSV 出力、Google Drive 差分保存。 |

※明示 URL（`/rider`・`/dev`）による手動切替にも対応しています。

### 運用・無料枠保護の工夫

- **AP 映像途切れ防止**: SoftAP へスマホ接続中はバックグラウンドの自動 Wi-Fi 再スキャンを抑止します。
- **Cloudflare Free 枠対応**: 5 Hz × 1 秒（5 フレーム）をコンパクト配列 1 行へ圧縮し、`runs_meta` インデックスで全件スキャンを排除。既定 `AUTO` モードは静止 30 秒で送信休止し、電波断時は 8 MB PSRAM へ最大 60 分分（18,000 フレーム）を退避して復帰時に自動追いつき再送します。
- **OTA ロールバック保護**: OTA 開始時にカメラを自動停止（`esp_camera_deinit`）して安定書込し、起動後 10 秒間のネット＋HTTP 正常稼働を確認して初めて新スロットを確定します。

## ディレクトリ構成

| パス | 内容 |
| --- | --- |
| `firmware/` | M5AtomS3R M12 用 PlatformIO ファームウェア（VESC UART 制御・ライダーHUD・開発者モード UI・リアカメラ・無線 OTA・TCP ブリッジ） |
| `telemetry-worker/` | Cloudflare Workers + Durable Objects（SQLite）によるテレメトリ受信・蓄積・配信・オンライン機体レジストリ API |
| `pit-pwa/` | Cloudflare Pages 向けピット監視 PWA（複数機体スイッチャー・ライブグラフ・GPS マップ・CSV・Google Drive 差分同期） |
| `tools/` | FSESC 4.12 向け低電流 FOC / Hall 同定スクリプト、VESC 設定復元スクリプト |
| `vesc_backups/` | リファレンス車両（Leafbike 14inch）の実測 FOC / Hall パラメータ JSON と `mcconf` / `appconf` バックアップ |

## ハードウェア構成・ピンアサイン

### リファレンス車両諸元（KV-40）

- **車載マイコン**: M5AtomS3R M12（ESP32-S3 / 8 MB Flash / 8 MB OPI PSRAM / GC0308 カメラ / BMI270 IMU）＋ Atomic GPS Base v2.0
- **ESC**: Flipsky FSESC 4.12（`HW 410`, `FW 6.06 no_hw_limits`, `DRV8302` 絶対最大定格 60 V）
- **モーター**: Leafbike 14inch 48V 1000W ダイレクトドライブハブモーター（23 極対 / タイヤ外周 `1.115 m`）
- **バッテリー**: 単3 NiMH 40S1P（上限 `5.0 A/本`・回生 `0 A`）
- **計器系電源**: USB 5 V モバイルバッテリー独立給電（低電流オートパワーオフしない機種）

### ピンアサイン（M5AtomS3R M12）

| 接続先 | ピン | 備考 |
| --- | --- | --- |
| VESC UART2（Grove 4P） | `TX = G1`, `RX = G2`, `GND` | `115200 bps`。**5V 線は必ず物理的に未接続**（48V 系と 5V 系の電源干渉を防止） |
| Atomic GPS UART1 | `RX = G5`, `TX = G6` | `115200 bps`（底面スタック） |
| 内蔵 IMU（BMI270 / BMM150） | `SDA = G45`, `SCL = G0` | `I2C_NUM_0`（カメラ側 `I2C_NUM_1` と分離） |
| 内蔵カメラ（GC0308） | `POWER = G18 (LOW=ON)` 他 | 詳細は `firmware/include/config.h` 参照 |
| スロットル ADC（Phase 2） | `G8`（`GPIO 8` / `ADC1_CH7`） | `THROTTLE_MODE = 1` 時のみ使用（Phase 1 は VESC `ADC1` 直結） |

> **安全上の注意**: FSESC 4.12 の `DRV8302` は **60 V 超過で即焼損** します。高電圧パック使用時は接続前電圧確認（55 V 以下）、メインスイッチ投入前のプリチャージ（`100〜470 Ω` 経由で 2 秒）、および下り坂での逆起電力超過に注意してください。また、通電中の UART / ホールセンサーコネクタ抜き差しは避けてください。

## セットアップ手順（自チーム環境への構築）

### 1. ファームウェアのビルドと初回 USB 書込（`firmware/`）

`firmware/include/secrets.example.h` を `firmware/include/secrets.h` にコピーし、Wi-Fi 候補・SoftAP パスワード・Cloudflare Ingest URL・認証キー（`TELEMETRY_KEY`）を記入します（`secrets.h` は `.gitignore` 対象です）。車体諸元の既定値は `firmware/include/config.h` で変更できます。

```bash
cd firmware
cp include/secrets.example.h include/secrets.h
pio run
pio run -t upload
```

- 初回 USB 書込時に COM ポートが見えない場合は、AtomS3R 側面のリセットボタンを約 2 秒長押し（緑 LED 点灯）してから離すと ROM ダウンロードモードに入ります。
- 2 回目以降は同一 LAN から開発者モード UI の OTA タブ、または `curl` で無線更新できます。

```bash
curl --http1.0 --limit-rate 100k -F "firmware=@firmware/.pio/build/m5stack-atoms3r-m12/firmware.bin" http://<マイコンIP>/update
```

### 2. Cloudflare Workers デプロイ（`telemetry-worker/`）

```bash
cd telemetry-worker
npm install
npx wrangler secret put INGEST_KEY   # secrets.h の TELEMETRY_KEY と同じ値を設定
npx wrangler deploy
```

デプロイ後に発行される `https://<your-worker>.workers.dev/api/ingest` を `secrets.h`（または開発者モード UI のシステム設定）へ記入します。

### 3. ピット監視 PWA デプロイ（`pit-pwa/`）

```bash
npx wrangler pages deploy pit-pwa --project-name kv40-pit-monitor
```

発行された Pages の URL を開き、画面上部の Worker URL 欄へ手順 2 の Worker URL を入力して「接続」を押します。Google Drive 差分保存を使う場合は、Google Cloud Console で Google Drive API を有効化し、Web アプリ用 OAuth Client ID（承認済み JavaScript 生成元に Pages の URL を登録）を発行して設定してください。

### 4. VESC FOC / Hall 同定（`tools/`）

AtomS3R の TCP-UART ブリッジ（`:65102`）経由で、PC から VESC Tool 接続や低電流 FOC / Hall 同定スクリプトを実行できます。

```bash
python3 tools/vesc_foc_detect_412.py --host <マイコンIP> --port 65102
```

## ライセンス / 利用について

エコラン・電動車両チームの参考・流用を前提に公開しています。自車両へ適用する際は、使用するバッテリー構成・ESC 耐圧・大会レギュレーションに合わせて `config.h` および VESC リミット設定を必ず見直してください。
