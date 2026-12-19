# 帰宅後デスク検証チェックリスト（モーターなし状態で全系統を100%確認）

モーター本体が手元にない状態でも、**VESC通信・リアカメラ・GPS・IMU・車載HUD・Cloudflare・ピットPWAの全系統** を今夜中に完全検証できる。
※モーターを接続していない状態でのVESC通電自体は安全だが、`Setup Motors FOC`（モーター検出）だけは後日モーター接続時に実施すること。

---

## 1. AtomS3R M12 単体＋カメラ＋HUD＋Cloudflare 全通しテスト（所要15分）
1. AtomS3R M12（Atomic GPS Base v2.0を底面にスタック済）をPCへUSB-C接続。
2. 書き込み実行：
   ```powershell
   & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -d C:\workspace\0_Project\kv40-vesc-telemetry\firmware -t upload
   ```
3. シリアルモニター（115200bps）で起動ログを確認。初回はテザリング未設定のため、フォールバックAP `KV40-HUD`（PW: `kv401234`）が起動し `http://192.168.4.1/` が表示される。
4. スマホで `KV40-HUD` に接続し、ブラウザで `http://192.168.4.1/` を開く。
   - **130°リアカメラ映像** が表示され、左右反転ミラー表示になっていることを確認。
   - 右上の **⚙（設定）ボタン** を押し、以下を入力して「保存＆再起動」：
     - **Wi-Fi SSID / PW**: 車載スマホのテザリング情報
     - **Cloudflare URL**: デプロイした Worker の `https://.../api/ingest`
     - **DEMO MODE**: `ON`（VESC未接続でも模擬5Hzデータを生成）
5. スマホのテザリングをONにし、AtomS3Rがテザリングへ接続されたIPでHUDを開く。
6. ピットPCで `pit-pwa/index.html` を開き、Worker URLを入力して「接続」。**5Hzグラフ・GPS軌跡・CSVダウンロード** が動作すればクラウド〜PWA系統は完了。

---

## 2. FSESC 4.12 接続＋VESC Tool＋AtomS3R UART結合テスト（所要15分）
1. **安全な電源を用意**: 自宅のマキタ18V（18Vまたは2本直列36V）や12〜24V安定化電源をVESCへ接続（モーター3相線は未接続・ショートしないよう絶縁）。
2. PCとVESCをUSB接続し、VESC Tool で **`AutoConnect`**。
   - Firmwareバージョン警告が出たら `410_o_411_o_412` → `VESC_default.bin` を書き込み。
   - `App Settings` → `General` → `App to Use` = **`ADC and UART`**、`UART` → `Baudrate` = **`115200`** に設定し、**`A↓`（Write App Configuration）** を押す。
   - `Motor Settings` → `General` → `Current` で **`Motor Current Max Brake = 0A`**、**`Battery Current Max Regen = 0A`**、**`Max Absolute Voltage = 57.5V`** を先行設定し **`M↓`** を押す。
3. VESCとAtomS3R M12（Groveポート）を **3線のみ（TX・RX・GND、5V線は絶対に接続しない）** で接続：
   - AtomS3R `G1 (TX)` ↔ VESC `RX`
   - AtomS3R `G2 (RX)` ↔ VESC `TX`
   - AtomS3R `GND` ↔ VESC `GND`
4. HUDの⚙設定で **DEMO MODE を `OFF`** にして再起動。
5. HUD上で **`VESC` ランプが緑点灯** し、入力電源電圧（例: 18V/36V）とESC MOSFET温度がリアルタイム表示されれば、**ハード・ソフト結合は完了**。

---

## 3. 後日（車体・モーター合流後）にやること（所要10分）
1. 後輪を浮かせてモーター3相＋ホール5線をVESCへ接続。
2. VESC Toolで `Setup Motors FOC` を実行し、`Sensor Mode: Hall Sensors` を確認して `Apply`。
3. スロットルの `ADC Mapping` をキャリブレーションして **`A↓`** → 空転確認（**金曜最低ライン達成**）。
4. 40S1Pは必ず **接続前に55V以下へプリディスチャージ＋プリチャージ抵抗経由** で投入。
