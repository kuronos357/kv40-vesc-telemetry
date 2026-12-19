# KV-40 VESC (Flipsky FSESC 4.12) ＋ 40S1P 安全立ち上げ手順書

## 対象ハードウェア
- **ESC**: Flipsky FSESC 4.12（DRV8302搭載 / 絶対最大定格 60V / 連続50A）
- **モーター**: Leafbike 14インチ 48V/52V 1000W ダイレクトドライブハブモーター（3相＋5線ホールセンサー）
- **主電源**: 単3ニッケル水素乾電池 40S1P（公称48V / 満充電無負荷 58〜60V）
- **制御・テレメトリ**: M5AtomS3R M12 ＋ Atomic GPS Base v2.0（5Vモバイルバッテリー独立給電）

---

## 1. 電源投入前の必須防護（破損防止）
FSESC 4.12は60Vを超えると即座にDRV8302が焼損する。以下3点を必ず守ること。

1. **充電直後の表面電荷抜き（プリディスチャージ）**
   充電直後の40S1Pは開放電圧が58〜60Vに達する。接続前にダミー負荷（抵抗・電球等）で数秒〜十数秒放電し、**テスター実測 55.0V以下（1.375V/セル以下）** にしてからVESCへ接続する。
2. **プリチャージ（突入電流＆LCリンギング防止）**
   55VをVESCの低ESR入力コンデンサへ直結すると、配線インダクタンスとの共振で瞬間的に60Vを超過する。メインスイッチ並列に **100Ω〜470Ω（1W以上）のプリチャージ抵抗＋モーメンタリスイッチ** を設け、2秒間押してコンデンサを充電してからメインスイッチを投入する（または市販のアンチスパークスイッチを使用）。
3. **別電源UART配線の禁止事項**
   M5AtomS3R M12のGroveポート（GPIO1/GPIO2）とFSESC 4.12のUARTポートを繋ぐ際、**5V線は絶対に切断・未接続** とし、**TX・RX・GND の3線のみ** 接続する。
   - AtomS3R `G1 (TX)` → VESC `RX`
   - AtomS3R `G2 (RX)` → VESC `TX`
   - AtomS3R `GND` → VESC `GND`

---

## 2. VESC Tool 初期設定チェックリスト（Step 1: 最低ライン走行達成）

### 2.1 モーター検出（FOC ＋ ホールセンサー）
1. 後輪を完全に浮かせた状態にする。
2. VESC Tool をUSB接続し、`Motor Settings` → `FOC` → `Setup Motors FOC` を実行。
3. モータータイプは **Large Outrunner / Hub Motor (1000W相当)** を選択。
4. ホールセンサー5線（5V, GND, H1, H2, H3）を接続した状態で検出を走らせ、`Sensor Mode: Hall Sensors` かつ **Hall Tableが有効値（255以外）** で検出されたことを確認する。
5. 検出完了後、**`Motor Settings` → `General` → `Current`** で以下を設定し必ず **Write Motor Configuration (M↓)** を押す。

### 2.2 40S1P・回生禁止の必須安全パラメータ
| 項目 | 推奨設定値 | 理由 |
| :--- | :--- | :--- |
| `Motor Current Max` | `30.0 A`（慣らし時 `15.0 A`） | 起動トルクと銅損のバランス（実走で調整） |
| `Motor Current Max Brake` | **`0.0 A`** | **回生完全禁止（レギュレーション＋過電圧防止）** |
| `Absolute Maximum Current` | `60.0 A` | ハードウェア保護 |
| `Battery Current Max` | `15.0 A`（慣らし時 `8.0 A`） | 単3 NiMHの内部抵抗発熱・電圧降下防止 |
| `Battery Current Max Regen` | **`0.0 A`** | **回生完全禁止** |
| `Battery Voltage Cutoff Start` | `40.0 V`（1.0V/セル） | 過放電・転極防止 |
| `Battery Voltage Cutoff End` | `36.0 V`（0.9V/セル） | 強制カットオフ |
| `Max Absolute Voltage`（Limits） | `57.5 V` | DRV8302 60V定格に対する保護上限 |

### 2.3 App Settings（UART ＋ スロットル設定）
1. **フェーズ1（最低ライン：スロットルVESC直結＋マイコン監視）**
   - `App Settings` → `General` → `App to Use` を **`ADC and UART`** に設定。
   - `App Settings` → `UART` → `Baudrate`: **`115200`**。
   - `App Settings` → `ADC` → `Control Type`: **`Current No Reverse`**（ブレーキ・回生なし）。
   - `ADC` → `Mapping` でスロットル最小/最大電圧をキャリブレーションし、`Deadband` を `10%` 程度に設定。
   - **Write App Configuration (A↓)** を押す。

2. **フェーズ2（マイコン全権限化：AtomS3R M12からスロットル制御）**
   - スロットル信号線をAtomS3Rの `GPIO 7 (ADC)` へ移し、`config.h` の `THROTTLE_MODE` を `1` に変更。
   - VESC側は `App to Use` を **`UART`**（または `ADC and UART` のまま、ADC線を抜く）にし、AtomS3Rから `COMM_SET_CURRENT`（5Hz以上・タイムアウト1000ms）で制御する。
   - `App Settings` → `General` → `Timeout`: **`500 ms`**、`Timeout Brake Current`: **`0.0 A`**（通信途絶時はフリーホイールで安全停止）。
