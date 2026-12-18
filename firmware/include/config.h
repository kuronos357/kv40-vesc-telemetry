#pragma once
#include <Arduino.h>

// ============================================================================
// KV-40 M5AtomS3R M12 制御・テレメトリ設定ファイル
// ============================================================================

// --- 動作モード ---
// 1 にすると実機VESC/GPS未接続でも模擬データを生成し、HUD・Cloudflare・PWAを全通しテスト可能
#define DEMO_MODE 0

// スロットル制御モード:
// 0 = VESC直結 (フェーズ1: 最低ライン走行確保 / AtomS3Rは監視＆緊急カット可能)
// 1 = マイコン全権限 (フェーズ2: GPIO 8でスロットルADCを読み、applyControlPolicy()経由でVESCへUART電流指令)
#define THROTTLE_MODE 0

// --- Wi-Fi・クラウド機密設定（secrets.h に分離、未作成時は secrets.example.h を使用） ---
struct WifiCred {
    const char* ssid;
    const char* pass;
};

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// VESC Tool 透過 TCP-UART ブリッジ ポート番号 (VESC Tool の TCP 接続で使用)
static constexpr uint16_t VESC_TCP_PORT = 65102;

// スロットル過電圧異常カット既定値 [V] (GND断線暴走防止 / VESC app_adc_conf.voltage_max と自動同期)
static constexpr float THROTTLE_CUT_VOLT_DEFAULT = 2.80f;

// HUD テスト駆動 (長押しデッドマン式) の既定電流・安全上限 [A]
static constexpr float TEST_DRIVE_DEFAULT_A  = 3.0f;
static constexpr float TEST_DRIVE_MAX_A      = 8.0f;
// 開発モード 運搬用バック (ソフトスロットル負側) の安全上限電流 [A]
static constexpr float REVERSE_MAX_CURRENT_A = 10.0f;

// --- Cloudflare Workers テレメトリ送信設定 ---
#ifndef FW_VERSION
#define FW_VERSION "v1.7.0"
#endif
static const char* VEHICLE_ID     = "KV40-01";
static const bool  ENABLE_CLOUD_UPLINK = true;

// クラウド送信モード既定値 (HUDからリアルタイム切替・NVS保存可):
// 0 = AUTO (VESC応答あり＋走行/電流/スロットル操作/異常時のみ自動送信、静止30秒で休止)
// 1 = ON   (常時強制送信: 停車中の疎通確認・デモ送信確認用)
// 2 = OFF  (完全停止: キュー蓄積・POSTともに実行しない)
static constexpr uint8_t  DEFAULT_CLOUD_MODE     = 0;
static constexpr uint32_t CLOUD_AUTO_HOLD_MS     = 30000;
static constexpr float    CLOUD_ACTIVE_SPEED_KMH = 0.5f;
static constexpr float    CLOUD_ACTIVE_GPS_KMH   = 1.0f;
static constexpr float    CLOUD_ACTIVE_IBAT_A    = 0.5f;
static constexpr float    CLOUD_ACTIVE_IMOT_A    = 1.0f;
static constexpr float    CLOUD_ACTIVE_THR       = 0.03f;

// --- 車体・モーター・電池 諸元（実機に合わせて調整） ---
// Leafbike 14" 48V 1000W ダイレクトドライブハブモーター
// 一般的なLeafbike 1000Wハブモーターは23極対 (46マグネット)。実測で速度がズレる場合はここを調整
static constexpr float MOTOR_POLE_PAIRS      = 23.0f;
// VESC m_invert_direction 既定値 (true = 現在の車体組付けにおける正方向)
static constexpr bool  DEFAULT_MOTOR_INVERT  = true;
// 14インチタイヤ外周長 [m] (例: 外径355mm -> pi * 0.355 = 1.115m。実測値で更新推奨)
static constexpr float WHEEL_CIRCUMFERENCE_M = 1.115f;
// 電池総定格エネルギー [Wh] (例: 単3 NiMH 1.2V × 2.0Ah × 40本 = 96.0 Wh)
static constexpr float BATTERY_CAPACITY_WH   = 96.0f;
// 40S1P 総内部抵抗初期値 [Ω] (実測後に開発UIからNVS変更可)
static constexpr float BATTERY_RPACK_OHM     = 1.30f;
// Leafbike 14" 48V 1000W FOC実測定数 (システム効率 η_sys およびブレーカ保護算出用)
static constexpr float MOTOR_KT_NM_PER_A      = 0.53844f;  // 1.5 * 23 * 0.015607 Wb
static constexpr float MOTOR_R_PHASE_OHM      = 0.047642f; // 実測相抵抗 [Ω]
static constexpr float MOTOR_IRON_REF_WHEEL_M = 1.115f;    // 無負荷損フィット基準外周 [m]
static constexpr float MOTOR_IRON_C1          = 2.008f;    // 回転損1次係数 [W/(m/s)]
static constexpr float MOTOR_IRON_C2          = 0.0395f;   // 回転損2次係数 [W/(m/s)^2]
// 三菱 CP30-BA 5A (CURVE M 流体電磁式) 超過バケツ保護アシスト既定値
// brkMode: 0=OFF(ゲージ表示・学習ログのみ), 1=ON(安全率到達で自動制限アシスト)
static constexpr uint8_t DEFAULT_BRK_MODE     = 0;
static constexpr float   DEFAULT_BRK_HOLD_A   = 5.0f;   // 連続不動作アンカー電流 [A]
static constexpr float   DEFAULT_BRK_TAU_S    = 20.0f;  // オイル戻り時定数 [s] (12/17実測フィット)
static constexpr float   DEFAULT_BRK_TRIP     = 760.0f; // 遮断超過エネルギー [A^2*s] (12/17実測フィット)
static constexpr float   DEFAULT_BRK_SAFETY   = 0.95f;  // 制限発動位置 [0.50..1.25] (既定95%、攻め側調整可)
static constexpr float BATTERY_LOW_VOLT_WARN = 42.0f; // 1.05V/cell 警告ライン
static constexpr float BATTERY_HIGH_VOLT_WARN = 56.5f; // FSESC 4.12 60V定格保護警告

// --- スロットル・制御リミット設定 (THROTTLE_MODE == 1 用) ---
static constexpr int   PIN_THROTTLE_ADC   = 8;      // 底面空きピン GPIO 8 (ADC1_CH7)
static constexpr int   THROTTLE_ADC_MIN   = 1300;   // 約1.00V相当 (戻り渋り・ノイズと操作感のバランス、FS 3.16V基準)
static constexpr int   THROTTLE_ADC_MAX   = 2786;   // 2.15V相当 (実測全開2.25V-余裕、FS 3.16V基準)
static constexpr float THROTTLE_DEADBAND  = 0.05f;  // 5%デッドバンド
// G8 スロットル非対称スルーレート上限 (上昇側のみ制限しパルス衝撃を抑制、戻し側は即時0追従)
static constexpr float THROTTLE_RISE_RATE_PER_S = 1.8f; // 0->100% 最短約0.55s
static constexpr float MODE_MAX_CURRENT_A[3] = {
    10.0f, // Mode 0: ECO
    18.0f, // Mode 1: NORMAL
    28.0f  // Mode 2: FULL
};

// --- ピンアサイン (M5AtomS3R M12 公式ピンマップ準拠・競合ゼロ) ---
// VESC UART (Grove HY2.0-4P: 5V線は必ず未接続・TX/RX/GNDのみ)
static constexpr int PIN_VESC_TX = 1;
static constexpr int PIN_VESC_RX = 2;
static constexpr uint32_t VESC_BAUD = 115200;

// Atomic GPS Base v2.0 (底面スタック)
static constexpr int PIN_GPS_RX = 5;
static constexpr int PIN_GPS_TX = 6;
static constexpr uint32_t GPS_BAUD = 115200;

// 内蔵9軸IMU (BMI270 + BMM150)
static constexpr int PIN_IMU_SDA = 45;
static constexpr int PIN_IMU_SCL = 0;

// 内蔵カメラ (GC0308 / OV3660 互換)
static constexpr int CAM_PIN_PWDN  = -1;
static constexpr int CAM_PIN_RESET = -1;
static constexpr int CAM_PIN_POWER = 18; // LOWでカメラ電源ON
static constexpr int CAM_PIN_XCLK  = 21;
static constexpr int CAM_PIN_SIOD  = 12;
static constexpr int CAM_PIN_SIOC  = 9;
static constexpr int CAM_PIN_Y9    = 13;
static constexpr int CAM_PIN_Y8    = 11;
static constexpr int CAM_PIN_Y7    = 17;
static constexpr int CAM_PIN_Y6    = 4;
static constexpr int CAM_PIN_Y5    = 48;
static constexpr int CAM_PIN_Y4    = 46;
static constexpr int CAM_PIN_Y3    = 42;
static constexpr int CAM_PIN_Y2    = 3;
static constexpr int CAM_PIN_VSYNC = 10;
static constexpr int CAM_PIN_HREF  = 14;
static constexpr int CAM_PIN_PCLK  = 40;

// --- サンプリング＆送信周期 ---
static constexpr uint32_t TELEMETRY_INTERVAL_MS = 200;  // 5 Hz (Notion設計準拠)
static constexpr uint32_t CLOUD_BATCH_SIZE      = 5;    // 5サンプル = 1.0秒ごとにバッチPOST
