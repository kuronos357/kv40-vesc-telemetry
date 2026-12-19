#pragma once
#include <Arduino.h>

// ============================================================================
// KV-40 M5AtomS3R / M5AtomS3R M12 両対応 制御・テレメトリ設定ファイル (GPIO 8)
// ============================================================================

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

// VESC Tool 透過 TCP-UART ブリッジ ポート番号
static constexpr uint16_t VESC_TCP_PORT = 65102;

// スロットル過電圧異常カット既定値 [V] (GND断線暴走防止)
static constexpr float THROTTLE_CUT_VOLT_DEFAULT = 2.80f;

// 開発モード テスト駆動 (長押しデッドマン式) / 運搬用バック 安全上限 [A]
static constexpr float TEST_DRIVE_DEFAULT_A  = 3.0f;
static constexpr float TEST_DRIVE_MAX_A      = 8.0f;
static constexpr float REVERSE_MAX_CURRENT_A = 10.0f;

// --- Cloudflare Workers テレメトリ送信設定 ---
#ifndef FW_VERSION
#define FW_VERSION "v1.8.2"
#endif
static const char* VEHICLE_ID = "KV40-01";

// クラウド送信モード既定値 (0:AUTO / 1:ON / 2:OFF)
static constexpr uint8_t  DEFAULT_CLOUD_MODE     = 0;
static constexpr uint32_t CLOUD_AUTO_HOLD_MS     = 30000;
static constexpr float    CLOUD_ACTIVE_SPEED_KMH = 0.5f;
static constexpr float    CLOUD_ACTIVE_GPS_KMH   = 1.0f;
static constexpr float    CLOUD_ACTIVE_IBAT_A    = 0.5f;
static constexpr float    CLOUD_ACTIVE_IMOT_A    = 1.0f;
static constexpr float    CLOUD_ACTIVE_THR       = 0.03f;

// --- 車体・モーター・電池 諸元 (40S1P NiMH + Leafbike 14" 48V 1000W) ---
static constexpr float MOTOR_POLE_PAIRS       = 23.0f;     // 46マグネット = 23極対
static constexpr bool  DEFAULT_MOTOR_INVERT   = true;      // 現車体組付け正方向
static constexpr float WHEEL_CIRCUMFERENCE_M  = 1.115f;    // 外径355mm相当
static constexpr float BATTERY_CAPACITY_WH    = 96.0f;     // 1.2V x 2.0Ah x 40本
static constexpr float BATTERY_RPACK_OHM      = 1.30f;     // 40S1P 総内部抵抗初期値 [Ω]
static constexpr float MOTOR_KT_NM_PER_A      = 0.53844f;  // 1.5 * 23 * 0.015607 Wb
static constexpr float MOTOR_R_PHASE_OHM      = 0.047642f; // 実測相抵抗 [Ω]
static constexpr float MOTOR_IRON_REF_WHEEL_M = 1.115f;    // 無負荷損フィット基準外周 [m]
static constexpr float MOTOR_IRON_C1          = 2.008f;    // 回転損1次係数 [W/(m/s)]
static constexpr float MOTOR_IRON_C2          = 0.0395f;   // 回転損2次係数 [W/(m/s)^2]

// 三菱 CP30-BA 5A (CURVE M 流体電磁式) 超過バケツ保護アシスト既定値
static constexpr uint8_t DEFAULT_BRK_MODE   = 0;      // 0:OFF / 1:ON
static constexpr float   DEFAULT_BRK_HOLD_A = 5.0f;   // 連続不動作アンカー電流 [A]
static constexpr float   DEFAULT_BRK_TAU_S  = 20.0f;  // オイル戻り時定数 [s]
static constexpr float   DEFAULT_BRK_TRIP   = 760.0f; // 遮断超過エネルギー [A^2*s]
static constexpr float   DEFAULT_BRK_SAFETY = 0.95f;  // 制限発動位置 [0.50..1.25]

// 始動時の自動ホールセンサー同定 (VESC主電源24V以上確立・停車時に起動ごと1回自動実行)
static constexpr bool  DEFAULT_AUTO_HALL_DETECT = true;
static constexpr float HALL_DETECT_CURRENT_A    = 5.5f;
static constexpr float HALL_DETECT_MIN_VBAT_V   = 24.0f;

static constexpr float BATTERY_LOW_VOLT_WARN  = 42.0f; // 1.05V/cell 警告ライン
static constexpr float BATTERY_HIGH_VOLT_WARN = 56.5f; // FSESC 4.12 60V定格保護警告

// --- G8 スロットル・制御リミット設定 ---
static constexpr int   PIN_THROTTLE_ADC         = 8;     // 底面 GPIO 8 (ADC1_CH7)
static constexpr int   THROTTLE_ADC_MIN         = 1300;  // 約1.00V相当 (FS 3.16V基準)
static constexpr int   THROTTLE_ADC_MAX         = 2786;  // 約2.15V相当
static constexpr float THROTTLE_DEADBAND        = 0.05f; // 5%デッドバンド
static constexpr float THROTTLE_RISE_RATE_PER_S = 1.8f;  // 上昇スルーレート上限 (0->100% 約0.55s)
static constexpr float MODE_MAX_CURRENT_A[3]    = { 10.0f, 18.0f, 28.0f }; // ECO / NORMAL / FULL

// --- ピンアサイン (M5AtomS3R M12 公式ピンマップ準拠) ---
static constexpr int      PIN_VESC_TX = 1;
static constexpr int      PIN_VESC_RX = 2;
static constexpr uint32_t VESC_BAUD   = 115200;

static constexpr int      PIN_GPS_RX = 5;
static constexpr int      PIN_GPS_TX = 6;
static constexpr uint32_t GPS_BAUD   = 115200;

static constexpr int PIN_IMU_SDA = 45;
static constexpr int PIN_IMU_SCL = 0;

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
static constexpr uint32_t TELEMETRY_INTERVAL_MS = 200; // 5 Hz
static constexpr uint32_t CLOUD_BATCH_SIZE      = 5;   // 1.0秒ごとにバッチPOST
