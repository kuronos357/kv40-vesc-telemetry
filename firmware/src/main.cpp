#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <Preferences.h>
#include <TinyGPSPlus.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_log.h>
#include "esp_camera.h"
#include "esp_http_server.h"

#include "config.h"
#include "vesc_uart.h"
#include "hud_html.h"
#include "dev_html.h"
#include "icons.h"

// ============================================================================
// ランタイム設定 (NVS保存・車載制御盤の⚙から現場変更可能)
// ============================================================================
struct RuntimeConfig {
    String ssid      = WIFI_SSID;
    String pass      = WIFI_PASSWORD;
    String url       = TELEMETRY_URL;
    String key       = TELEMETRY_KEY;
    String veh       = VEHICLE_ID;
    float  wheelM    = WHEEL_CIRCUMFERENCE_M;
    float  polePairs = MOTOR_POLE_PAIRS;
    float  capWh     = BATTERY_CAPACITY_WH;
    float  rpackOhm  = BATTERY_RPACK_OHM;
    uint8_t brkMode   = DEFAULT_BRK_MODE;
    float   brkHoldA  = DEFAULT_BRK_HOLD_A;
    float   brkTauS   = DEFAULT_BRK_TAU_S;
    float   brkTrip   = DEFAULT_BRK_TRIP;
    float   brkSafety = DEFAULT_BRK_SAFETY;
    bool   demoMode   = (DEMO_MODE == 1);
    bool   thrMcu     = (THROTTLE_MODE == 1);
    float  thrCutV    = THROTTLE_CUT_VOLT_DEFAULT;
    bool     camVflip   = true;
    bool     camHmirror = false;
    uint8_t  camMode    = 0;  // 0:AUTO, 1:HIGH, 2:LITE, 3:MANUAL
    uint8_t  camQuality = 50; // 15..80
    uint16_t camDelayMs = 55; // 20..120
    uint8_t  cloudMode  = DEFAULT_CLOUD_MODE; // 0:AUTO, 1:ON, 2:OFF
    uint16_t thrMin     = THROTTLE_ADC_MIN;
    uint16_t thrMax     = THROTTLE_ADC_MAX;
    float    lowVoltWarn  = BATTERY_LOW_VOLT_WARN;
    float    highVoltWarn = BATTERY_HIGH_VOLT_WARN;
    float    modeMaxA[3]  = { MODE_MAX_CURRENT_A[0], MODE_MAX_CURRENT_A[1], MODE_MAX_CURRENT_A[2] };
    float    thrDeadband  = THROTTLE_DEADBAND;
    float    testAmps     = TEST_DRIVE_DEFAULT_A;
    bool     motorInvert  = DEFAULT_MOTOR_INVERT;
    uint8_t  hudRot       = 0; // 0:AUTO(縦時90°), 1:0°, 2:90°, 3:180°, 4:270°
    uint8_t  activePreset = 0; // 0..3
};

struct PowerPreset {
    String name;
    float  vescMotA;
    float  vescBatA;
    float  cutStartV;
    float  cutEndV;
    float  lowVoltWarn;
    float  ecoA;
    float  normA;
    float  fullA;
};

static constexpr size_t PRESET_COUNT = 4;
static const PowerPreset DEFAULT_PRESETS[PRESET_COUNT] = {
    { "40S1P 標準",     30.0f, 15.0f, 40.0f, 36.0f, 42.0f, 10.0f, 18.0f, 28.0f },
    { "40S1P 登坂粘り", 42.0f, 18.0f, 33.0f, 29.0f, 32.0f, 12.0f, 24.0f, 40.0f },
    { "20S2P (24V系)",  42.0f, 30.0f, 18.0f, 15.0f, 17.5f, 12.0f, 24.0f, 40.0f },
    { "下限解放テスト", 45.0f, 30.0f,  8.5f,  8.0f,  7.5f, 15.0f, 30.0f, 45.0f },
};

static Preferences gPrefs;
static RuntimeConfig gCfg;
static PowerPreset gPresets[PRESET_COUNT];
static VescLimits gLiveVescLimits;
static volatile bool gVescLimitsRead = false;

static String sanitizeUtf8(const String& s, size_t maxBytes) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s.c_str());
    size_t len = s.length();
    size_t i = 0;
    size_t validEnd = 0;
    while (i < len && i < maxBytes) {
        uint8_t c = p[i];
        size_t need = 1;
        if ((c & 0x80) == 0x00)      need = 1;
        else if ((c & 0xE0) == 0xC0) need = 2;
        else if ((c & 0xF0) == 0xE0) need = 3;
        else if ((c & 0xF8) == 0xF0) need = 4;
        else break;
        if (i + need > len || i + need > maxBytes) break;
        bool ok = true;
        for (size_t k = 1; k < need; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) { ok = false; break; }
        }
        if (!ok) break;
        i += need;
        validEnd = i;
    }
    return s.substring(0, validEnd);
}

void loadPresets() {
    Preferences p;
    p.begin("kv40_pre", true);
    for (size_t i = 0; i < PRESET_COUNT; ++i) {
        char k[16];
        const PowerPreset& d = DEFAULT_PRESETS[i];
        snprintf(k, sizeof(k), "p%u_nm", static_cast<unsigned>(i));
        String rawNm = p.getString(k, d.name);
        String cleanNm = sanitizeUtf8(rawNm, 30);
        // 既存のUTF-8途中切断データが残っていた場合は既定名へ自動復元
        gPresets[i].name = (cleanNm.length() != rawNm.length() || cleanNm.isEmpty()) ? d.name : cleanNm;
        snprintf(k, sizeof(k), "p%u_vm", static_cast<unsigned>(i));
        gPresets[i].vescMotA    = constrain(p.getFloat(k, d.vescMotA), 5.0f, 55.0f);
        snprintf(k, sizeof(k), "p%u_vb", static_cast<unsigned>(i));
        gPresets[i].vescBatA    = constrain(p.getFloat(k, d.vescBatA), 2.0f, 45.0f);
        snprintf(k, sizeof(k), "p%u_ce", static_cast<unsigned>(i));
        gPresets[i].cutEndV     = constrain(p.getFloat(k, d.cutEndV), 8.0f, 54.0f);
        snprintf(k, sizeof(k), "p%u_cs", static_cast<unsigned>(i));
        gPresets[i].cutStartV   = constrain(max(p.getFloat(k, d.cutStartV), gPresets[i].cutEndV + 0.5f), 8.5f, 56.0f);
        snprintf(k, sizeof(k), "p%u_lw", static_cast<unsigned>(i));
        gPresets[i].lowVoltWarn = constrain(p.getFloat(k, d.lowVoltWarn), 5.0f, 60.0f);
        snprintf(k, sizeof(k), "p%u_e", static_cast<unsigned>(i));
        gPresets[i].ecoA        = constrain(p.getFloat(k, d.ecoA), 1.0f, 60.0f);
        snprintf(k, sizeof(k), "p%u_n", static_cast<unsigned>(i));
        gPresets[i].normA       = constrain(p.getFloat(k, d.normA), 1.0f, 60.0f);
        snprintf(k, sizeof(k), "p%u_f", static_cast<unsigned>(i));
        gPresets[i].fullA       = constrain(p.getFloat(k, d.fullA), 1.0f, 60.0f);
    }
    p.end();
}

void savePresetSlot(size_t i, const PowerPreset& pr) {
    if (i >= PRESET_COUNT) return;
    gPresets[i] = pr;
    Preferences p;
    p.begin("kv40_pre", false);
    char k[16];
    snprintf(k, sizeof(k), "p%u_nm", static_cast<unsigned>(i));
    p.putString(k, sanitizeUtf8(pr.name, 30));
    snprintf(k, sizeof(k), "p%u_vm", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.vescMotA, 5.0f, 55.0f));
    snprintf(k, sizeof(k), "p%u_vb", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.vescBatA, 2.0f, 45.0f));
    snprintf(k, sizeof(k), "p%u_ce", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.cutEndV, 8.0f, 54.0f));
    snprintf(k, sizeof(k), "p%u_cs", static_cast<unsigned>(i));
    p.putFloat(k, constrain(max(pr.cutStartV, pr.cutEndV + 0.5f), 8.5f, 56.0f));
    snprintf(k, sizeof(k), "p%u_lw", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.lowVoltWarn, 5.0f, 60.0f));
    snprintf(k, sizeof(k), "p%u_e", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.ecoA, 1.0f, 60.0f));
    snprintf(k, sizeof(k), "p%u_n", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.normA, 1.0f, 60.0f));
    snprintf(k, sizeof(k), "p%u_f", static_cast<unsigned>(i));
    p.putFloat(k, constrain(pr.fullA, 1.0f, 60.0f));
    p.end();
}

void saveConfig(const RuntimeConfig& c);

void loadConfig() {
    gPrefs.begin("kv40", true);
    String savedDef = gPrefs.getString("def_ssid", "");
    bool hasSavedSsid = gPrefs.isKey("ssid");
    bool isPlaceholderWifi = String(WIFI_SSID).indexOf("<your-") >= 0 || String(WIFI_SSID).isEmpty();
    gCfg.ssid       = gPrefs.getString("ssid", WIFI_SSID);
    gCfg.pass       = gPrefs.getString("pass", WIFI_PASSWORD);
    if (!isPlaceholderWifi && savedDef != WIFI_SSID && (gCfg.ssid.isEmpty() || gCfg.ssid == savedDef)) {
        gCfg.ssid = WIFI_SSID;
        gCfg.pass = WIFI_PASSWORD;
    }
    gCfg.url        = gPrefs.getString("url", TELEMETRY_URL);
    gCfg.key        = gPrefs.getString("key", TELEMETRY_KEY);
    if (!hasSavedSsid && !isPlaceholderWifi && String(TELEMETRY_URL).indexOf("<your-") < 0) {
        // 初回起動時に有効なWi-Fi/Cloudflare設定をNVSへ自動保存(機密ゼロ汎用バイナリの遠隔OTAでも設定保持)
        gPrefs.end();
        saveConfig(gCfg);
        gPrefs.begin("kv40", true);
    }
    gCfg.veh        = gPrefs.getString("veh", VEHICLE_ID);
    gCfg.wheelM     = gPrefs.getFloat("wheel", WHEEL_CIRCUMFERENCE_M);
    gCfg.polePairs  = gPrefs.getFloat("pole", MOTOR_POLE_PAIRS);
    gCfg.capWh      = gPrefs.getFloat("cap", BATTERY_CAPACITY_WH);
    gCfg.rpackOhm   = constrain(gPrefs.getFloat("rpack", BATTERY_RPACK_OHM), 0.05f, 10.0f);
    gCfg.brkMode    = (gPrefs.getUChar("bmode", DEFAULT_BRK_MODE) != 0) ? 1 : 0;
    gCfg.brkHoldA   = constrain(gPrefs.getFloat("bhold", DEFAULT_BRK_HOLD_A), 2.0f, 15.0f);
    gCfg.brkTauS    = constrain(gPrefs.getFloat("btau", DEFAULT_BRK_TAU_S), 3.0f, 180.0f);
    gCfg.brkTrip    = constrain(gPrefs.getFloat("btrip", DEFAULT_BRK_TRIP), 50.0f, 5000.0f);
    gCfg.brkSafety  = constrain(gPrefs.getFloat("bsafe", DEFAULT_BRK_SAFETY), 0.50f, 1.25f);
    gCfg.demoMode   = gPrefs.getBool("demo", DEMO_MODE == 1);
    gCfg.thrMcu     = gPrefs.getBool("thr", THROTTLE_MODE == 1);
    gCfg.thrCutV    = constrain(gPrefs.getFloat("thrcut", THROTTLE_CUT_VOLT_DEFAULT), 1.50f, 3.50f);
    gCfg.camVflip   = gPrefs.getBool("cvf", true);
    gCfg.camHmirror = gPrefs.getBool("chm", false);
    gCfg.camMode    = gPrefs.getUChar("cm", 0);
    gCfg.camQuality = constrain(gPrefs.getUChar("cq", 50), 15, 80);
    gCfg.camDelayMs = constrain(gPrefs.getUShort("cd", 55), 20, 120);
    gCfg.cloudMode  = min<uint8_t>(2, gPrefs.getUChar("cmode", DEFAULT_CLOUD_MODE));
    gCfg.thrMin     = constrain(gPrefs.getUShort("tmin", THROTTLE_ADC_MIN), 0, 4095);
    gCfg.thrMax     = constrain(gPrefs.getUShort("tmax", THROTTLE_ADC_MAX), 0, 4095);
    gCfg.lowVoltWarn  = constrain(gPrefs.getFloat("lvw", BATTERY_LOW_VOLT_WARN), 5.0f, 60.0f);
    gCfg.highVoltWarn = constrain(gPrefs.getFloat("hvw", BATTERY_HIGH_VOLT_WARN), 20.0f, 62.0f);
    gCfg.modeMaxA[0]  = constrain(gPrefs.getFloat("ma0", MODE_MAX_CURRENT_A[0]), 1.0f, 60.0f);
    gCfg.modeMaxA[1]  = constrain(gPrefs.getFloat("ma1", MODE_MAX_CURRENT_A[1]), 1.0f, 60.0f);
    gCfg.modeMaxA[2]  = constrain(gPrefs.getFloat("ma2", MODE_MAX_CURRENT_A[2]), 1.0f, 60.0f);
    gCfg.thrDeadband  = constrain(gPrefs.getFloat("tdb", THROTTLE_DEADBAND), 0.0f, 0.30f);
    gCfg.testAmps     = constrain(gPrefs.getFloat("tamp", TEST_DRIVE_DEFAULT_A), 0.5f, TEST_DRIVE_MAX_A);
    gCfg.motorInvert  = gPrefs.getBool("minv", DEFAULT_MOTOR_INVERT);
    gCfg.hudRot       = min<uint8_t>(4, gPrefs.getUChar("hrot", 0));
    gCfg.activePreset = min<uint8_t>(PRESET_COUNT - 1, gPrefs.getUChar("apre", 0));
    gPrefs.end();
}

static bool hasSavedMotorInvert() {
    gPrefs.begin("kv40", true);
    bool ex = gPrefs.isKey("minv");
    gPrefs.end();
    return ex;
}

void saveConfig(const RuntimeConfig& c) {
    gPrefs.begin("kv40", false);
    gPrefs.putString("def_ssid", WIFI_SSID);
    gPrefs.putString("ssid", c.ssid);
    gPrefs.putString("pass", c.pass);
    gPrefs.putString("url", c.url);
    gPrefs.putString("key", c.key);
    gPrefs.putString("veh", c.veh);
    gPrefs.putFloat("wheel", c.wheelM);
    gPrefs.putFloat("pole", c.polePairs);
    gPrefs.putFloat("cap", c.capWh);
    gPrefs.putFloat("rpack", constrain(c.rpackOhm, 0.05f, 10.0f));
    gPrefs.putUChar("bmode", (c.brkMode != 0) ? 1 : 0);
    gPrefs.putFloat("bhold", constrain(c.brkHoldA, 2.0f, 15.0f));
    gPrefs.putFloat("btau", constrain(c.brkTauS, 3.0f, 180.0f));
    gPrefs.putFloat("btrip", constrain(c.brkTrip, 50.0f, 5000.0f));
    gPrefs.putFloat("bsafe", constrain(c.brkSafety, 0.50f, 1.25f));
    gPrefs.putBool("demo", c.demoMode);
    gPrefs.putBool("thr", c.thrMcu);
    gPrefs.putFloat("thrcut", constrain(c.thrCutV, 1.50f, 3.50f));
    gPrefs.putBool("cvf", c.camVflip);
    gPrefs.putBool("chm", c.camHmirror);
    gPrefs.putUChar("cm", c.camMode);
    gPrefs.putUChar("cq", c.camQuality);
    gPrefs.putUShort("cd", c.camDelayMs);
    gPrefs.putUChar("cmode", min<uint8_t>(2, c.cloudMode));
    gPrefs.putUShort("tmin", constrain(c.thrMin, 0, 4095));
    gPrefs.putUShort("tmax", constrain(c.thrMax, 0, 4095));
    gPrefs.putFloat("lvw", constrain(c.lowVoltWarn, 5.0f, 60.0f));
    gPrefs.putFloat("hvw", constrain(c.highVoltWarn, 20.0f, 62.0f));
    gPrefs.putFloat("ma0", constrain(c.modeMaxA[0], 1.0f, 60.0f));
    gPrefs.putFloat("ma1", constrain(c.modeMaxA[1], 1.0f, 60.0f));
    gPrefs.putFloat("ma2", constrain(c.modeMaxA[2], 1.0f, 60.0f));
    gPrefs.putFloat("tdb", constrain(c.thrDeadband, 0.0f, 0.30f));
    gPrefs.putFloat("tamp", constrain(c.testAmps, 0.5f, TEST_DRIVE_MAX_A));
    gPrefs.putBool("minv", c.motorInvert);
    gPrefs.putUChar("hrot", min<uint8_t>(4, c.hudRot));
    gPrefs.putUChar("apre", min<uint8_t>(PRESET_COUNT - 1, c.activePreset));
    gPrefs.end();
}

// ============================================================================
// グローバル状態・ペリフェラル
// ============================================================================
HardwareSerial SerialGPS(1);
HardwareSerial SerialVesc(2);
TinyGPSPlus gps;
VescUart vesc;

WebServer httpServer(80);
WebSocketsServer wsServer(82);
WiFiServer vescTcpServer(VESC_TCP_PORT);
WiFiClient vescTcpClient;
httpd_handle_t streamHttpd = nullptr;

struct TelemetryFrame {
    uint32_t tsMs = 0;
    // VESC
    bool  vescOk = false;
    float vBat = 0.0f;
    float iBat = 0.0f;
    float vMot = 0.0f;
    float iMot = 0.0f;
    float duty = 0.0f;
    float powerW = 0.0f;
    float pMechW = 0.0f;
    float emEffPct = -1.0f;  // ESC+モーター効率 [%] (低負荷時は -1)
    float sysEffPct = -1.0f; // 電池発熱込みシステム効率 [%] (低負荷時は -1)
    float brkPct = 0.0f;     // ブレーカ遮断しきい値に対する負荷率 [0..150%]
    float brkTheta = 0.0f;   // 超過エネルギー積算値 [A^2*s]
    uint8_t brkMode = DEFAULT_BRK_MODE;
    bool brkGuardActive = false;
    float dPowerDt = 0.0f;
    float dIBatDt = 0.0f;
    float wh = 0.0f;
    float ah = 0.0f;
    float socPct = 100.0f;
    float speedKmh = 0.0f;
    float distKm = 0.0f;
    float tempFet = 0.0f;
    uint8_t fault = 0;
    // GPS
    bool  gpsFix = false;
    double lat = 0.0;
    double lon = 0.0;
    float gpsSpeedKmh = 0.0f;
    uint32_t sats = 0;
    // IMU (BMI270)
    float ax = 0.0f, ay = 0.0f, az = 0.0f;
    // Control
    float throttleNorm = 0.0f;
    float throttleVolt = 0.0f; // 現在有効なスロットルデータ線電位 [V]
    float vescAdcVolt  = 0.0f; // VESC ADC1 実測電位 [V]
    float vescAdc2Volt = 0.0f; // VESC ADC2 実測電位 [V]
    float vescAdcLevel = 0.0f; // VESC ADC1 デコード開度 [0.0..1.0]
    float mcuAdcVolt   = 0.0f; // AtomS3R G8 実測電位 [V]
    float cmdCurrentA = 0.0f;
    uint8_t driveMode = 0;
    bool softCut = false;
};

static SemaphoreHandle_t gStateMutex = nullptr;
static TelemetryFrame gLatest;
static float gWhOffset = 0.0f;
static float gAhOffset = 0.0f;
static int32_t gTachoOffset = 0;
static volatile uint8_t gDriveMode = 0;
static volatile bool gSoftCut = false;
static volatile bool gResetTripReq = false;
static float gBrkTheta = 0.0f;
static volatile uint8_t gBrkMode = DEFAULT_BRK_MODE;
static volatile bool gBrkGuardActive = false;

static volatile uint32_t gPitSentOk = 0;
static volatile uint32_t gPitTotal = 0;
static volatile bool gPitLastOk = false;
static volatile int gPitLastHttp = 0;
static volatile uint8_t gCloudMode = DEFAULT_CLOUD_MODE; // 0:AUTO, 1:ON, 2:OFF
static volatile bool gCloudActive = false;
static volatile bool gCloudServerHold = false;
static uint32_t gLastActivityMs = 0;
static bool gHasActivityEver = false;
static String gActiveSsid;
static String gActivePass;
static String gApSsid = FALLBACK_AP_SSID;
static String gMdnsHost = "kv40";

static String buildApSsid(const String& veh) {
    String v = veh;
    v.trim();
    if (v.isEmpty()) v = VEHICLE_ID;
    String s = v + "-HUD";
    if (s.length() > 31) s = s.substring(0, 31);
    return s;
}

static String buildMdnsHost(const String& veh) {
    String v = veh;
    v.trim();
    if (v.isEmpty() || v.equalsIgnoreCase("KV40-01")) return "kv40";
    String out;
    for (size_t i = 0; i < v.length() && out.length() < 24; ++i) {
        char c = v[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') out += c;
        else if (c >= 'A' && c <= 'Z') out += static_cast<char>(c - 'A' + 'a');
        else if (c == '_' || c == ' ') out += '-';
    }
    return out.isEmpty() ? String("kv40") : out;
}

static String buildWorkerOrigin(const String& ingestUrl) {
    if (ingestUrl.length() <= 8 || ingestUrl.indexOf("<your-subdomain>") >= 0) return "";
    int idx = ingestUrl.indexOf("/api/ingest");
    if (idx > 0) return ingestUrl.substring(0, idx);
    int slash = ingestUrl.indexOf('/', 8);
    if (slash > 0) return ingestUrl.substring(0, slash);
    return ingestUrl;
}

static String buildPresenceUrl(const String& ingestUrl) {
    String base = buildWorkerOrigin(ingestUrl);
    return base.isEmpty() ? String("") : (base + "/api/presence");
}
static volatile bool gApReady = false;
static volatile bool gNetReady = false;
static volatile bool gHttpReady = false;
static volatile bool gWifiScanInProgress = false;
static volatile bool gStaReconnectReq = false;
static volatile bool gPendingWifiConnect = false;
static uint32_t gPendingWifiAtMs = 0;
static uint32_t gManualConnectUntilMs = 0;
static String gPendingWifiSsid;
static String gPendingWifiPass;
static SemaphoreHandle_t gWifiMutex = nullptr;

struct CachedNet {
    String ssid;
    int32_t rssi;
    int32_t ch;
    bool enc;
};
static CachedNet gCachedNets[16];
static size_t gCachedNetCount = 0;

static void storeScanResults(int n) {
    if (n < 0) return;
    CachedNet tmp[24];
    size_t cnt = 0;
    for (int i = 0; i < n; ++i) {
        String s = WiFi.SSID(i);
        if (s.isEmpty()) continue;
        int32_t rssi = WiFi.RSSI(i);
        int32_t ch   = WiFi.channel(i);
        bool enc     = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        bool merged = false;
        for (size_t k = 0; k < cnt; ++k) {
            if (tmp[k].ssid == s) {
                if (rssi > tmp[k].rssi) {
                    tmp[k].rssi = rssi;
                    tmp[k].ch   = ch;
                    tmp[k].enc  = enc;
                }
                merged = true;
                break;
            }
        }
        if (!merged && cnt < 24) {
            tmp[cnt++] = { s, rssi, ch, enc };
        }
    }
    for (size_t i = 0; i < cnt; ++i) {
        for (size_t j = i + 1; j < cnt; ++j) {
            if (tmp[j].rssi > tmp[i].rssi) {
                CachedNet sw = tmp[i];
                tmp[i] = tmp[j];
                tmp[j] = sw;
            }
        }
    }
    gCachedNetCount = min<size_t>(cnt, 16);
    for (size_t i = 0; i < gCachedNetCount; ++i) {
        gCachedNets[i] = tmp[i];
    }
}
static SemaphoreHandle_t gVescUartMutex = nullptr;
static SemaphoreHandle_t gLogMutex = nullptr;
static volatile bool gOtaInProgress = false;
static volatile bool gHallDetectInProgress = false;
static volatile bool gVescBridgeActive = false;
static volatile float gTestAmps = 0.0f;
static volatile uint32_t gTestLastRxMs = 0;
static volatile float gSoftThrNorm = 0.0f;
static volatile uint32_t gSoftThrLastRxMs = 0;
static volatile uint16_t gLatestRawAdc = 0;
static volatile int8_t gVescMotorInvert = -1; // -1:未読, 0:標準, 1:反転
static volatile bool gMotorInvertChecked = false;
static uint32_t gOtaRebootAtMs = 0;
static String gOtaError;
static bool gOtaConfirmed = false;
static String gWebLog;
static String gLastDiagLine;

struct AppEventEntry {
    uint32_t tsMs = 0;
    uint8_t  level = 0; // 0:INFO, 1:WARN, 2:ERR
    char     code[24] = {0};
    char     detail[120] = {0};
};
static constexpr size_t APP_EVENT_CAP = 50;
static AppEventEntry gAppEvents[APP_EVENT_CAP];
static size_t gAppEventHead = 0;
static size_t gAppEventCount = 0;

static const char* vescFaultName(uint8_t code) {
    switch (code) {
        case 0:  return "NONE";
        case 1:  return "OVER_VOLTAGE";
        case 2:  return "UNDER_VOLTAGE";
        case 3:  return "DRV";
        case 4:  return "ABS_OVER_CURRENT";
        case 5:  return "OVER_TEMP_FET";
        case 6:  return "OVER_TEMP_MOTOR";
        case 7:  return "GATE_DRV_OV";
        case 8:  return "GATE_DRV_UV";
        case 9:  return "MCU_UV";
        case 10: return "WATCHDOG_RST";
        case 16: return "HIGH_OFFSET_CS1";
        case 17: return "HIGH_OFFSET_CS2";
        case 18: return "HIGH_OFFSET_CS3";
        default: return "UNKNOWN";
    }
}

static void appendWebLog(const String& line) {
    if (!gLogMutex) return;
    xSemaphoreTake(gLogMutex, portMAX_DELAY);
    gWebLog += line;
    gWebLog += '\n';
    if (gWebLog.length() > 3072) {
        gWebLog.remove(0, gWebLog.length() - 2560);
    }
    xSemaphoreGive(gLogMutex);
}

static void recordAppEvent(uint8_t level, const char* code, const String& detail, bool mirrorToWebLog = false) {
    if (!gLogMutex) return;
    uint32_t nowMs = millis();
    xSemaphoreTake(gLogMutex, portMAX_DELAY);
    AppEventEntry& e = gAppEvents[gAppEventHead];
    e.tsMs = nowMs;
    e.level = level;
    strncpy(e.code, code ? code : "EVENT", sizeof(e.code) - 1);
    e.code[sizeof(e.code) - 1] = '\0';
    strncpy(e.detail, detail.c_str(), sizeof(e.detail) - 1);
    e.detail[sizeof(e.detail) - 1] = '\0';
    gAppEventHead = (gAppEventHead + 1) % APP_EVENT_CAP;
    if (gAppEventCount < APP_EVENT_CAP) gAppEventCount++;
    xSemaphoreGive(gLogMutex);
    if (mirrorToWebLog) {
        const char* lv = (level >= 2) ? "ERR" : (level == 1 ? "WARN" : "INFO");
        appendWebLog(String("[") + lv + ":" + String(code) + "] " + detail);
    }
}

static const char OTA_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>KV-40 OTA Update</title>
<style>
body{background:#0b0f14;color:#e6edf5;font-family:-apple-system,sans-serif;padding:18px;max-width:460px;margin:0 auto;}
.card{background:#131a24;border:1px solid #233042;border-radius:12px;padding:16px;}
h2{margin:0 0 10px;color:#38bdf8;font-size:18px;}
p{font-size:13px;color:#94a3b8;line-height:1.5;}
input[type=file]{width:100%;margin:12px 0;padding:10px;background:#0b0f14;border:1px solid #233042;border-radius:8px;color:#e6edf5;}
button,a.btn{display:inline-block;padding:10px 14px;border-radius:8px;border:1px solid #38bdf8;background:#102536;color:#38bdf8;font-weight:700;text-decoration:none;cursor:pointer;font-size:14px;}
button:disabled{opacity:.5;cursor:not-allowed;}
.bar{height:14px;background:#0b0f14;border:1px solid #233042;border-radius:8px;overflow:hidden;margin:12px 0;}
.fill{height:100%;width:0;background:#22c55e;transition:width .1s;}
#st{font-family:monospace;font-size:13px;margin-top:8px;white-space:pre-wrap;}
</style>
</head>
<body>
<div class="card">
  <h2>KV-40 無線OTAファーム更新</h2>
  <p>PlatformIOでビルドした <code>firmware.bin</code> を選択して書き込みます。更新中はカメラ・VESC通信を一時停止し、完了後に自動再起動します。</p>
  <input id="f" type="file" accept=".bin,application/octet-stream">
  <div style="display:flex;gap:8px;align-items:center;">
    <button id="go" onclick="upload()">書き込み開始</button>
    <a class="btn" style="border-color:#233042;color:#e6edf5;background:#131a24;" href="/">HUDへ戻る</a>
  </div>
  <div class="bar"><div id="fill" class="fill"></div></div>
  <div id="st">待機中</div>
</div>
<script>
function upload(){
  const inp = document.getElementById('f');
  if(!inp.files || !inp.files.length){ alert('firmware.bin を選択してください'); return; }
  const btn = document.getElementById('go');
  const st = document.getElementById('st');
  const fill = document.getElementById('fill');
  btn.disabled = true;
  st.textContent = 'アップロード開始...';
  const fd = new FormData();
  fd.append('firmware', inp.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);
  xhr.upload.onprogress = (e) => {
    if(e.lengthComputable){
      const pct = Math.round(e.loaded * 100 / e.total);
      fill.style.width = pct + '%';
      st.textContent = '書き込み中: ' + pct + '% (' + Math.round(e.loaded/1024) + '/' + Math.round(e.total/1024) + ' KB)';
    }
  };
  xhr.onload = () => {
    if(xhr.status === 200){
      fill.style.width = '100%';
      st.textContent = '書き込み成功: ' + xhr.responseText + '\n再起動を待っています...';
      setTimeout(() => location.href = '/', 6000);
    } else {
      st.textContent = '失敗 (' + xhr.status + '): ' + xhr.responseText;
      btn.disabled = false;
    }
  };
  xhr.onerror = () => { st.textContent = '通信エラー'; btn.disabled = false; };
  xhr.send(fd);
}
</script>
</body>
</html>
)rawliteral";
static bool gImuReady = false;
static bool gCamReady = false;
static int  gCamErr   = -1;
static uint16_t gCamPid = 0;
static volatile uint8_t  gCamMode      = 0;  // 0:AUTO, 1:HIGH, 2:LITE, 3:MANUAL
static volatile uint8_t  gCamQuality   = 50;
static volatile uint16_t gCamDelayMs   = 55;
static volatile float    gCamFps       = 0.0f;
static volatile uint32_t gCamLastBytes = 0;

static void applyCamPreset(uint8_t mode) {
    gCamMode = mode % 4;
    if (gCamMode == 1) {
        gCamQuality = 65;
        gCamDelayMs = 50;
    } else if (gCamMode == 2) {
        gCamQuality = 28;
        gCamDelayMs = 40;
    } else if (gCamMode == 3) {
        gCamQuality = constrain(gCfg.camQuality, 15, 80);
        gCamDelayMs = constrain(gCfg.camDelayMs, 20, 120);
    }
}
static int gVescRxPin = PIN_VESC_RX;
static int gVescTxPin = PIN_VESC_TX;
static bool gVescLocked = false;

// 走行セッションID (起動時およびTRIP RST時に自動生成)
static String gRunId;
static void rotateRunId() {
    uint32_t rnd = esp_random() & 0xFFFFFF;
    char buf[40];
    snprintf(buf, sizeof(buf), "%s-%06lx", gCfg.veh.c_str(), static_cast<unsigned long>(rnd));
    gRunId = String(buf);
    Serial.printf("[RUN] New session: %s\n", gRunId.c_str());
}

// ============================================================================
// PSRAM 退避リングバッファ (最大18,000フレーム = 5Hz×60分 / 電波途絶時の欠損防止)
// ============================================================================
static constexpr size_t PSRAM_RING_CAP   = 18000;
static constexpr size_t RAM_FALLBACK_CAP = 120;
static constexpr size_t MAX_SEND_BATCH   = 25; // 電波復帰時は最大5秒分を1回で追いつき再送

static TelemetryFrame* gRingBuf = nullptr;
static size_t gRingCap   = 0;
static size_t gRingHead  = 0; // 書き込み位置
static size_t gRingTail  = 0; // 未送信読み出し位置
static size_t gRingCount = 0;
static SemaphoreHandle_t gRingMutex = nullptr;

static void initPsramRing() {
    gRingMutex = xSemaphoreCreateMutex();
    if (psramFound()) {
        gRingBuf = static_cast<TelemetryFrame*>(ps_malloc(sizeof(TelemetryFrame) * PSRAM_RING_CAP));
        if (gRingBuf) {
            gRingCap = PSRAM_RING_CAP;
            Serial.printf("[RING] Allocated %u frames in PSRAM (%.2f MB)\n",
                          static_cast<unsigned>(gRingCap),
                          (sizeof(TelemetryFrame) * gRingCap) / (1024.0f * 1024.0f));
            return;
        }
    }
    gRingBuf = static_cast<TelemetryFrame*>(malloc(sizeof(TelemetryFrame) * RAM_FALLBACK_CAP));
    gRingCap = gRingBuf ? RAM_FALLBACK_CAP : 0;
    Serial.printf("[RING] Fallback RAM buffer: %u frames\n", static_cast<unsigned>(gRingCap));
}

static void ringPush(const TelemetryFrame& f) {
    if (!gRingBuf || gRingCap == 0) return;
    xSemaphoreTake(gRingMutex, portMAX_DELAY);
    gRingBuf[gRingHead] = f;
    gRingHead = (gRingHead + 1) % gRingCap;
    if (gRingCount == gRingCap) {
        gRingTail = (gRingTail + 1) % gRingCap; // 満杯時のみ最古を上書き
    } else {
        gRingCount++;
    }
    xSemaphoreGive(gRingMutex);
}

static size_t ringGetCount() {
    if (!gRingMutex) return 0;
    xSemaphoreTake(gRingMutex, portMAX_DELAY);
    size_t c = gRingCount;
    xSemaphoreGive(gRingMutex);
    return c;
}

static size_t ringPeek(TelemetryFrame* dst, size_t maxCount) {
    if (!gRingBuf || !gRingMutex) return 0;
    xSemaphoreTake(gRingMutex, portMAX_DELAY);
    size_t n = min(maxCount, gRingCount);
    for (size_t i = 0; i < n; ++i) {
        dst[i] = gRingBuf[(gRingTail + i) % gRingCap];
    }
    xSemaphoreGive(gRingMutex);
    return n;
}

static void ringConsume(size_t n) {
    if (!gRingMutex) return;
    xSemaphoreTake(gRingMutex, portMAX_DELAY);
    size_t c = min(n, gRingCount);
    gRingTail = (gRingTail + c) % gRingCap;
    gRingCount -= c;
    xSemaphoreGive(gRingMutex);
}

static void ringClear() {
    if (!gRingMutex) return;
    xSemaphoreTake(gRingMutex, portMAX_DELAY);
    gRingHead = 0;
    gRingTail = 0;
    gRingCount = 0;
    xSemaphoreGive(gRingMutex);
}

// ============================================================================
// 内蔵 BMI270 (M5Unified 経由で 9軸IMU を正式初期化・読み取り)
// ============================================================================
void initM5Base() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 0;
    cfg.internal_spk    = false;
    cfg.internal_mic    = false;
    cfg.internal_imu    = false;
    cfg.external_rtc    = false;
    cfg.external_imu    = false;
    M5.begin(cfg);
    // esp32-camera (CONFIG_SCCB_HARDWARE_I2C_PORT1=1) は I2C_NUM_1 を固定使用するため事前解放する
    if (M5.In_I2C.isEnabled()) {
        M5.In_I2C.release();
        delay(20);
    }
}

void initImuOnI2c0() {
    // カメラが I2C_NUM_1 (SDA=12, SCL=9) を使用するため、BMI270 IMU (SDA=45, SCL=0) は空いている I2C_NUM_0 で独立稼働させる
    M5.In_I2C.begin(I2C_NUM_0, PIN_IMU_SDA, PIN_IMU_SCL);
    M5.Imu.begin(&M5.In_I2C, m5::board_t::board_M5AtomS3RCam);
    gImuReady = M5.Imu.isEnabled();
    Serial.printf("[IMU] BMI270 init (port=%d SDA=%d SCL=%d) -> %s\n",
                  static_cast<int>(M5.In_I2C.getPort()),
                  M5.In_I2C.getSDA(),
                  M5.In_I2C.getSCL(),
                  gImuReady ? "ONLINE" : "OFFLINE");
}

void readImuAccel(float& ax, float& ay, float& az) {
    if (!gImuReady) return;
    if (M5.Imu.update()) {
        auto d = M5.Imu.getImuData();
        ax = d.accel.x;
        ay = d.accel.y;
        az = d.accel.z;
    }
}

// ============================================================================
// 将来の機械学習・エネルギー最適制御ポリシーフック (Phase 2: gCfg.thrMcu)
// ============================================================================
float applyControlPolicy(float throttleNorm, const TelemetryFrame& state) {
    float db = constrain(gCfg.thrDeadband, 0.0f, 0.30f);
    if (gSoftCut || throttleNorm <= db) {
        return 0.0f;
    }
    float scaled = (throttleNorm - db) / max(0.05f, 1.0f - db);
    float maxA = gCfg.modeMaxA[gDriveMode % 3];
    float targetA = scaled * maxA;

    if (state.vescOk && state.vBat > 5.0f && state.vBat < gCfg.lowVoltWarn) {
        targetA = min(targetA, 5.0f);
    }

    // CP30-BA 流体電磁式ブレーカアシスト (ON時: 安全率到達まで介入せず、到達時のみ保持電流側へ抑える)
    if (gBrkMode != 0 && gBrkGuardActive && state.vescOk && state.vBat > 5.0f) {
        const float iHold  = max(1.0f, gCfg.brkHoldA);
        const float ibCap  = iHold * 0.90f; // 4.5A相当: 走り続けながら鉄芯が戻る最小介入
        const float wheelM = max(0.2f, gCfg.wheelM);
        const float omega  = (2.0f * 3.14159265f) * (state.speedKmh / 3.6f) / wheelM;
        const float pAvail = max(0.0f, state.vBat * ibCap * 0.94f - 2.0f);
        const float a      = 1.5f * MOTOR_R_PHASE_OHM;
        const float b      = MOTOR_KT_NM_PER_A * omega;
        float imCap        = (-b + sqrtf(b * b + 4.0f * a * pAvail)) / (2.0f * a);
        if (state.iBat > ibCap && state.iBat > 0.5f && fabsf(state.iMot) > 1.0f) {
            imCap = min(imCap, fabsf(state.iMot) * (ibCap / state.iBat));
        }
        targetA = min(targetA, max(2.0f, imCap));
    }
    return max(0.0f, targetA);
}

// ============================================================================
// OV3660 130° リアカメラ初期化 & MJPEG ストリームサーバー (Port 81)
// ============================================================================
static esp_err_t streamHandler(httpd_req_t* req) {
    static const char* STREAM_CT = "multipart/x-mixed-replace;boundary=kv40frame";
    static const char* PART_HDR  = "\r\n--kv40frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

    esp_err_t res = httpd_resp_set_type(req, STREAM_CT);
    if (res != ESP_OK) return res;
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    char hdrBuf[96];
    uint32_t lastFrameMs = millis();
    uint8_t  goodStreak  = 0;

    while (true) {
        if (gOtaInProgress) break;
        uint32_t tStart = millis();
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        uint8_t  q        = constrain(static_cast<int>(gCamQuality), 15, 80);
        uint8_t* jpgBuf   = fb->buf;
        size_t   jpgLen   = fb->len;
        bool     needFree = false;
        if (fb->format != PIXFORMAT_JPEG) {
            if (frame2jpg(fb, q, &jpgBuf, &jpgLen)) {
                needFree = true;
            } else {
                esp_camera_fb_return(fb);
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
        }
        int hlen = snprintf(hdrBuf, sizeof(hdrBuf), PART_HDR, static_cast<unsigned>(jpgLen));
        res = httpd_resp_send_chunk(req, hdrBuf, hlen);
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, reinterpret_cast<const char*>(jpgBuf), jpgLen);
        }
        if (needFree && jpgBuf) free(jpgBuf);
        esp_camera_fb_return(fb);

        uint32_t nowMs  = millis();
        uint32_t sendMs = nowMs - tStart;
        uint32_t dtMs   = nowMs - lastFrameMs;
        lastFrameMs     = nowMs;
        if (dtMs > 0) {
            float instFps = 1000.0f / static_cast<float>(dtMs);
            gCamFps = (gCamFps <= 0.1f) ? instFps : (gCamFps * 0.75f + instFps * 0.25f);
        }
        gCamLastBytes = static_cast<uint32_t>(jpgLen);

        // AUTOモード: 実測送信時間 sendMs に応じて JPEG品質(20..65)と間隔(25..90ms)を動的適応
        if (gCamMode == 0) {
            if (res != ESP_OK || sendMs > 45) {
                goodStreak = 0;
                gCamQuality = static_cast<uint8_t>(max(20, static_cast<int>(gCamQuality) - 8));
                gCamDelayMs = static_cast<uint16_t>(min(90, static_cast<int>(gCamDelayMs) + 10));
            } else if (sendMs < 25) {
                if (++goodStreak >= 6) {
                    goodStreak = 0;
                    if (gCamQuality < 65) {
                        gCamQuality = static_cast<uint8_t>(min(65, static_cast<int>(gCamQuality) + 2));
                    }
                    if (gCamDelayMs > 25) {
                        gCamDelayMs = static_cast<uint16_t>(max(25, static_cast<int>(gCamDelayMs) - 5));
                    }
                }
            } else {
                goodStreak = 0;
            }
        }

        if (res != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(constrain(static_cast<int>(gCamDelayMs), 20, 120)));
    }
    gCamFps = 0.0f;
    return res;
}

void initCameraOnly() {
    camera_config_t cfg = {};
    cfg.ledc_channel  = LEDC_CHANNEL_0;
    cfg.ledc_timer    = LEDC_TIMER_0;
    cfg.pin_d0        = CAM_PIN_Y2;
    cfg.pin_d1        = CAM_PIN_Y3;
    cfg.pin_d2        = CAM_PIN_Y4;
    cfg.pin_d3        = CAM_PIN_Y5;
    cfg.pin_d4        = CAM_PIN_Y6;
    cfg.pin_d5        = CAM_PIN_Y7;
    cfg.pin_d6        = CAM_PIN_Y8;
    cfg.pin_d7        = CAM_PIN_Y9;
    cfg.pin_xclk      = CAM_PIN_XCLK;
    cfg.pin_pclk      = CAM_PIN_PCLK;
    cfg.pin_vsync     = CAM_PIN_VSYNC;
    cfg.pin_href      = CAM_PIN_HREF;
    cfg.pin_sccb_sda  = CAM_PIN_SIOD;
    cfg.pin_sccb_scl  = CAM_PIN_SIOC;
    cfg.pin_pwdn      = CAM_PIN_PWDN;
    cfg.pin_reset     = CAM_PIN_RESET;
    cfg.xclk_freq_hz  = 20000000;
    cfg.pixel_format  = PIXFORMAT_RGB565; // GC0308 (PID=0x009b) および全センサー対応
    cfg.frame_size    = FRAMESIZE_QVGA;
    cfg.jpeg_quality  = 14;
    cfg.fb_count      = 2;
    cfg.fb_location   = CAMERA_FB_IN_PSRAM;
    cfg.grab_mode     = CAMERA_GRAB_LATEST;
    cfg.sccb_i2c_port = 1; // sdkconfig CONFIG_SCCB_HARDWARE_I2C_PORT1=1 に整合

    esp_err_t err = esp_camera_init(&cfg);
    gCamErr = static_cast<int>(err);

    if (err == ESP_OK) {
        sensor_t* s = esp_camera_sensor_get();
        if (s != nullptr) {
            gCamPid = s->id.PID;
            Serial.printf("[CAM] Sensor Online! PID=0x%04x fmt=%d vflip=%d hmirror=%d\n",
                          gCamPid, static_cast<int>(cfg.pixel_format),
                          gCfg.camVflip ? 1 : 0, gCfg.camHmirror ? 1 : 0);
            s->set_vflip(s, gCfg.camVflip ? 1 : 0);
            s->set_hmirror(s, gCfg.camHmirror ? 1 : 0);
        }
        gCamReady = true;
    } else {
        Serial.printf("[CAM] Init failed: 0x%x\n", err);
    }
}

void startCameraStreamServer() {
    if (!gCamReady) return;

    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port       = 81;
    hcfg.ctrl_port         = 32769;
    hcfg.core_id           = 1; // Core 0 (Wi-Fi / lwIP) への干渉を避けるため Core 1 で実行
    hcfg.task_priority     = 1; // loop() (WebSocket) と同等優先度にしてWS飢餓を防止
    hcfg.send_wait_timeout = 3;
    hcfg.recv_wait_timeout = 3;
    if (httpd_start(&streamHttpd, &hcfg) == ESP_OK) {
        httpd_uri_t uri = { "/stream", HTTP_GET, streamHandler, nullptr };
        httpd_register_uri_handler(streamHttpd, &uri);
        Serial.println("[CAM] MJPEG stream started on :81/stream");
    }
}

// ============================================================================
// JSON シリアライズ（車載スマホ制御盤 WebSocket用）
// ============================================================================
static inline float r1(float v) { return roundf(v * 10.0f) / 10.0f; }
static inline float r2(float v) { return roundf(v * 100.0f) / 100.0f; }
static inline float r3(float v) { return roundf(v * 1000.0f) / 1000.0f; }

String buildHudJson(const TelemetryFrame& f) {
    JsonDocument doc;
    doc["ts"]    = f.tsMs;
    doc["veh"]   = gCfg.veh;
    doc["vok"]   = f.vescOk ? 1 : 0;
    doc["vb"]    = r2(f.vBat);
    doc["ib"]    = r2(f.iBat);
    doc["vm"]    = r2(f.vMot);
    doc["im"]    = r2(f.iMot);
    doc["duty"]  = r3(f.duty);
    doc["pwr"]   = r1(f.powerW);
    doc["pmech"] = r1(f.pMechW);
    doc["eta"]   = (f.sysEffPct >= 0.0f) ? r1(f.sysEffPct) : -1.0f;
    doc["eeta"]  = (f.emEffPct >= 0.0f) ? r1(f.emEffPct) : -1.0f;
    doc["rpack"] = r2(gCfg.rpackOhm);
    doc["brk"]   = r1(f.brkPct);
    doc["brkt"]  = r1(f.brkTheta);
    doc["brkm"]  = f.brkMode;
    doc["brka"]  = f.brkGuardActive ? 1 : 0;
    doc["brks"]  = static_cast<int>(roundf(gCfg.brkSafety * 100.0f));
    doc["brkh"]  = r1(gCfg.brkHoldA);
    doc["dpwr"]  = r1(f.dPowerDt);
    doc["dib"]   = r2(f.dIBatDt);
    doc["wh"]    = r3(f.wh);
    doc["ah"]    = r3(f.ah);
    doc["soc"]   = r1(f.socPct);
    doc["spd"]   = r1(f.speedKmh);
    doc["dist"]  = r3(f.distKm);
    doc["tf"]    = r1(f.tempFet);
    doc["flt"]   = f.fault;
    doc["gfix"]  = f.gpsFix ? 1 : 0;
    doc["lat"]   = round(f.lat * 1e6) / 1e6;
    doc["lon"]   = round(f.lon * 1e6) / 1e6;
    doc["gspd"]  = r1(f.gpsSpeedKmh);
    doc["sat"]   = f.sats;
    doc["ax"]    = r2(f.ax);
    doc["ay"]    = r2(f.ay);
    doc["az"]    = r2(f.az);
    doc["thr"]   = r2(f.throttleNorm);
    doc["thrv"]  = r2(f.throttleVolt);
    doc["vadv"]  = r2(f.vescAdcVolt);
    doc["vad2v"] = r2(f.vescAdc2Volt);
    doc["vadl"]  = r2(f.vescAdcLevel);
    doc["madv"]  = r2(f.mcuAdcVolt);
    doc["cmda"]  = r1(f.cmdCurrentA);
    doc["adc"]   = gLatestRawAdc;
    doc["lvw"]   = r1(gCfg.lowVoltWarn);
    doc["hvw"]   = r1(gCfg.highVoltWarn);
    doc["tamp"]  = r1(gCfg.testAmps);
    doc["minv"]  = (gVescMotorInvert >= 0) ? gVescMotorInvert : (gCfg.motorInvert ? 1 : 0);
    doc["hrot"]  = gCfg.hudRot;
    bool staOk = (WiFi.status() == WL_CONNECTED);
    doc["ssid"]  = staOk ? WiFi.SSID() : gApSsid;
    doc["wst"]   = staOk ? 2 : (gApReady ? 1 : 0);
    doc["wssid"] = staOk ? WiFi.SSID() : String("");
    doc["wip"]   = staOk ? WiFi.localIP().toString() : String("");
    doc["wrssi"] = staOk ? WiFi.RSSI() : 0;
    doc["apn"]   = WiFi.softAPgetStationNum();
    doc["apssid"] = gApSsid;
    doc["brg"]   = gVescBridgeActive ? 1 : 0;
    doc["mode"]  = f.driveMode;
    doc["cut"]   = f.softCut ? 1 : 0;
    doc["pok"]   = gPitLastOk ? 1 : 0;
    doc["psent"] = gPitSentOk;
    doc["ptot"]  = gPitTotal;
    doc["pq"]    = static_cast<uint32_t>(ringGetCount());
    doc["upm"]   = gCloudMode;
    doc["upa"]   = gCloudActive ? 1 : 0;
    doc["uph"]   = gCloudServerHold ? 1 : 0;
    doc["cok"]   = gCamReady ? 1 : 0;
    doc["cerr"]  = gCamErr;
    doc["cm"]    = gCamMode;
    doc["cq"]    = gCamQuality;
    doc["cd"]    = gCamDelayMs;
    doc["cfps"]  = r1(gCamFps);
    doc["ckb"]   = r1(gCamLastBytes / 1024.0f);
    doc["heap"]  = static_cast<uint32_t>(ESP.getFreeHeap() / 1024);
    doc["mheap"] = static_cast<uint32_t>(ESP.getMinFreeHeap() / 1024);

    String out;
    serializeJson(doc, out);
    return out;
}

// ============================================================================
// Core 1 タスク: 5Hz センサー取得 ＋ 20Hz スロットル制御
// ============================================================================
void controlAndTelemetryTask(void* param) {
    uint32_t lastTelemMs = 0;
    uint32_t lastDiagMs  = 0;
    uint8_t vescFailStreak = 0;
    float prevPowerW = 0.0f;
    float prevIBat   = 0.0f;
    bool wasTestDriving = false;

    while (true) {
        if (gOtaInProgress) {
            if (wasTestDriving) {
                wasTestDriving = false;
                gTestAmps = 0.0f;
                if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    vesc.setCurrent(0.0f);
                    xSemaphoreGive(gVescUartMutex);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (gHallDetectInProgress) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        while (SerialGPS.available()) {
            gps.encode(SerialGPS.read());
        }

        uint32_t now = millis();
        // G8 スロットル 3段ノイズ・スパイク除去フィルタ:
        // 1) バースト5点中央値 (PWM/Wi-Fi高周波ノイズを遅延なしで除去)
        auto median5i = [](int a[5]) -> int {
            int b[5] = { a[0], a[1], a[2], a[3], a[4] };
            for (int i = 1; i < 5; ++i) {
                int k = b[i], j = i - 1;
                while (j >= 0 && b[j] > k) { b[j + 1] = b[j]; --j; }
                b[j + 1] = k;
            }
            return b[2];
        };
        int burstRaw[5], burstMv[5];
        for (int bi = 0; bi < 5; ++bi) {
            burstRaw[bi] = analogRead(PIN_THROTTLE_ADC);
            burstMv[bi]  = analogReadMilliVolts(PIN_THROTTLE_ADC);
        }
        int medBurstRaw = median5i(burstRaw);
        int medBurstMv  = median5i(burstMv);

        // 2) 時間方向5点中央値 (1〜2周期の接触不良・単発スパイクを除去)
        static int   histRaw[5] = { 0, 0, 0, 0, 0 };
        static int   histMv[5]  = { 0, 0, 0, 0, 0 };
        static uint8_t histIdx  = 0;
        static bool    histInit = false;
        if (!histInit) {
            for (int i = 0; i < 5; ++i) { histRaw[i] = medBurstRaw; histMv[i] = medBurstMv; }
            histInit = true;
        } else {
            histRaw[histIdx] = medBurstRaw;
            histMv[histIdx]  = medBurstMv;
            histIdx = (histIdx + 1) % 5;
        }
        int rawAdc = median5i(histRaw);
        float mcuAdcV = static_cast<float>(median5i(histMv)) / 1000.0f;
        gLatestRawAdc = static_cast<uint16_t>(constrain(rawAdc, 0, 4095));

        float thrNorm = 0.0f;
        float cmdA = 0.0f;
        bool testActive = (!gSoftCut && gTestAmps > 0.05f && (now - gTestLastRxMs <= 450));
        bool softThrActive = (!gSoftCut && fabsf(gSoftThrNorm) > 0.01f && (now - gSoftThrLastRxMs <= 450));
        if (gSoftCut) {
            gTestAmps = 0.0f;
            gSoftThrNorm = 0.0f;
            testActive = false;
            softThrActive = false;
        }

        // 3) 非対称スルーレート制限 (上昇側のみ丸めて衝撃を抑制、戻し側は即時0追従)
        static float    slewThrNorm   = 0.0f;
        static uint32_t lastSlewMs    = 0;
        if (gCfg.thrMcu) {
            float rawNorm = 0.0f;
            int32_t span = static_cast<int32_t>(gCfg.thrMax) - static_cast<int32_t>(gCfg.thrMin);
            if (abs(span) >= 50) {
                rawNorm = static_cast<float>(rawAdc - static_cast<int32_t>(gCfg.thrMin)) /
                          static_cast<float>(span);
                rawNorm = constrain(rawNorm, 0.0f, 1.0f);
            }
            if (mcuAdcV >= gCfg.thrCutV) {
                slewThrNorm = 0.0f;
            } else {
                float dtS = (lastSlewMs == 0) ? 0.02f : constrain((now - lastSlewMs) / 1000.0f, 0.005f, 0.25f);
                if (rawNorm > slewThrNorm) {
                    slewThrNorm = min(rawNorm, slewThrNorm + THROTTLE_RISE_RATE_PER_S * dtS);
                } else {
                    slewThrNorm = rawNorm; // 戻し・減速は遅れなしで即追従
                }
            }
            lastSlewMs = now;
            thrNorm = slewThrNorm;
        } else {
            slewThrNorm = 0.0f;
            lastSlewMs = now;
        }
        if (softThrActive) {
            thrNorm = constrain(gSoftThrNorm, -1.0f, 1.0f);
        }

        if (!gCfg.demoMode && !gVescBridgeActive && gVescUartMutex &&
            xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            if (gSoftCut) {
                wasTestDriving = false;
                vesc.setCurrent(0.0f);
            } else if (testActive) {
                cmdA = gTestAmps;
                wasTestDriving = true;
                vesc.setCurrent(cmdA);
            } else if (softThrActive) {
                TelemetryFrame snap;
                xSemaphoreTake(gStateMutex, portMAX_DELAY);
                snap = gLatest;
                xSemaphoreGive(gStateMutex);
                if (thrNorm < -0.01f) {
                    // 運搬用バック: 前進回転中(duty > +2%)は安全のためブロック
                    if (snap.vescOk && snap.duty > 0.02f) {
                        cmdA = 0.0f;
                    } else {
                        float db = constrain(gCfg.thrDeadband, 0.0f, 0.30f);
                        float mag = fabsf(thrNorm);
                        if (mag <= db) {
                            cmdA = 0.0f;
                        } else {
                            float scaled = (mag - db) / max(0.05f, 1.0f - db);
                            float revMax = min(REVERSE_MAX_CURRENT_A, gCfg.modeMaxA[gDriveMode % 3]);
                            float targetA = scaled * revMax;
                            if (snap.vescOk && snap.vBat > 5.0f && snap.vBat < gCfg.lowVoltWarn) {
                                targetA = min(targetA, 5.0f);
                            }
                            cmdA = -max(0.0f, targetA);
                        }
                    }
                    wasTestDriving = true;
                    vesc.setCurrentSigned(cmdA, -REVERSE_MAX_CURRENT_A);
                } else {
                    cmdA = applyControlPolicy(thrNorm, snap);
                    wasTestDriving = true;
                    vesc.setCurrent(cmdA);
                }
            } else if (wasTestDriving) {
                wasTestDriving = false;
                gTestAmps = 0.0f;
                gSoftThrNorm = 0.0f;
                vesc.setCurrent(0.0f);
            } else if (gCfg.thrMcu) {
                TelemetryFrame snap;
                xSemaphoreTake(gStateMutex, portMAX_DELAY);
                snap = gLatest;
                xSemaphoreGive(gStateMutex);
                if (mcuAdcV >= gCfg.thrCutV) {
                    cmdA = 0.0f;
                } else {
                    cmdA = applyControlPolicy(thrNorm, snap);
                }
                vesc.setCurrent(cmdA);
            } else {
                // Phase1 (VESC直結) でも過電圧異常(GND断線等)検知時はマイコン側から強制0Aカット
                float lastVescAdcV = 0.0f;
                xSemaphoreTake(gStateMutex, portMAX_DELAY);
                lastVescAdcV = gLatest.vescAdcVolt;
                xSemaphoreGive(gStateMutex);
                if (lastVescAdcV >= gCfg.thrCutV) {
                    cmdA = 0.0f;
                    vesc.setCurrent(0.0f);
                }
            }
            xSemaphoreGive(gVescUartMutex);
        }

        if (now - lastTelemMs >= TELEMETRY_INTERVAL_MS) {
            float dtSec = (lastTelemMs == 0) ? (TELEMETRY_INTERVAL_MS / 1000.0f)
                                             : ((now - lastTelemMs) / 1000.0f);
            lastTelemMs = now;

            TelemetryFrame f;
            f.tsMs = now;
            f.driveMode = gDriveMode;
            f.softCut = gSoftCut;
            f.throttleNorm = thrNorm;
            f.mcuAdcVolt = mcuAdcV;
            f.throttleVolt = gCfg.thrMcu ? mcuAdcV : 0.0f;
            f.cmdCurrentA = cmdA;

            if (gCfg.demoMode) {
                float t = now / 1000.0f;
                f.vescOk = true;
                f.vBat = 48.5f - (t * 0.002f) + 0.3f * sinf(t * 0.5f);
                f.iBat = 4.2f + 2.5f * (0.5f + 0.5f * sinf(t * 0.4f));
                f.duty = 0.52f + 0.15f * sinf(t * 0.4f);
                f.vMot = f.vBat * f.duty;
                f.iMot = f.iBat / max(0.15f, f.duty);
                f.powerW = f.vBat * f.iBat;
                f.wh = (t / 3600.0f) * 220.0f;
                f.ah = f.wh / 48.0f;
                f.speedKmh = 28.0f + 8.0f * sinf(t * 0.4f);
                f.distKm = (t / 3600.0f) * 28.0f;
                f.tempFet = 32.0f + 2.0f * sinf(t * 0.1f);
                f.throttleNorm = f.duty;
                f.vescAdcLevel = f.duty;
                f.vescAdcVolt  = 0.9f + f.duty * 2.1f;
                f.throttleVolt = f.vescAdcVolt;
                f.gpsFix = true;
                f.lat = 34.8431 + 0.0015 * sinf(t * 0.05f);
                f.lon = 136.5410 + 0.0020 * cosf(t * 0.05f);
                f.gpsSpeedKmh = f.speedKmh;
                f.sats = 11;
            } else {
                VescData vd;
                bool gotVesc = false;
                if (!gVescBridgeActive && gVescUartMutex &&
                    xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
                    gotVesc = vesc.getValues(vd, 60);
                    if (gotVesc) {
                        float adcLvl = 0.0f, adcV = 0.0f, adc2V = 0.0f;
                        if (vesc.getDecodedAdc(adcLvl, adcV, 35, &adc2V)) {
                            f.vescAdcLevel = constrain(adcLvl, 0.0f, 1.0f);
                            f.vescAdcVolt  = adcV;
                            f.vescAdc2Volt = adc2V;
                            if (!gCfg.thrMcu && !softThrActive) {
                                f.throttleNorm = f.vescAdcLevel;
                                f.throttleVolt = f.vescAdcVolt;
                            }
                        }
                        if (!gMotorInvertChecked && fabsf(vd.rpm) < 50.0f) {
                            bool liveInv = false;
                            if (vesc.getMotorInvert(liveInv, 250)) {
                                if (hasSavedMotorInvert() && liveInv != gCfg.motorInvert) {
                                    if (vesc.setMotorInvert(gCfg.motorInvert, 400)) {
                                        liveInv = gCfg.motorInvert;
                                        appendWebLog(String("[VESC] Synced m_invert_direction=") + (liveInv ? "1" : "0"));
                                    }
                                } else {
                                    gCfg.motorInvert = liveInv;
                                }
                                gVescMotorInvert = liveInv ? 1 : 0;
                                gMotorInvertChecked = true;
                            }
                        }
                        if (!gVescLimitsRead && fabsf(vd.rpm) < 50.0f) {
                            VescLimits vl;
                            if (vesc.getLimits(vl, 250)) {
                                gLiveVescLimits = vl;
                                gVescLimitsRead = true;
                            }
                        }
                        static bool gAdcCutSynced = false;
                        if (!gAdcCutSynced && fabsf(vd.rpm) < 50.0f) {
                            if (vesc.setAdcVoltageMax(gCfg.thrCutV, 450)) {
                                gAdcCutSynced = true;
                                char cb[64];
                                snprintf(cb, sizeof(cb), "[VESC] Synced adc.voltage_max=%.2fV", gCfg.thrCutV);
                                appendWebLog(cb);
                            }
                        }
                    }
                    xSemaphoreGive(gVescUartMutex);
                }
                if (gotVesc) {
                    gVescLocked = true;
                    vescFailStreak = 0;
                    if (gResetTripReq) {
                        gWhOffset = vd.wattHours;
                        gAhOffset = vd.ampHours;
                        gTachoOffset = vd.tachometerAbs;
                        rotateRunId();
                        gResetTripReq = false;
                    }
                    f.vescOk  = true;
                    f.vBat    = vd.inpVoltage;
                    f.iBat    = vd.avgInputCurrent;
                    f.iMot    = vd.avgMotorCurrent;
                    f.duty    = vd.dutyCycleNow;
                    f.vMot    = vd.inpVoltage * fabsf(vd.dutyCycleNow);
                    f.powerW  = vd.inpVoltage * vd.avgInputCurrent;
                    f.wh      = max(0.0f, vd.wattHours - gWhOffset);
                    f.ah      = max(0.0f, vd.ampHours - gAhOffset);
                    float mechRpm = fabsf(vd.rpm) / max(1.0f, gCfg.polePairs);
                    f.speedKmh = (mechRpm * gCfg.wheelM * 60.0f) / 1000.0f;
                    float wheelRevs = static_cast<float>(abs(vd.tachometerAbs - gTachoOffset)) / (6.0f * max(1.0f, gCfg.polePairs));
                    f.distKm  = (wheelRevs * gCfg.wheelM) / 1000.0f;
                    f.tempFet = vd.tempMosfet;
                    f.fault   = vd.faultCode;
                } else if (!gVescLocked && !gVescBridgeActive) {
                    // RX/TX逆配線対策: 連続10回(2秒)応答なしでG1/G2を自動トグル
                    if (++vescFailStreak >= 10) {
                        vescFailStreak = 0;
                        if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                            int tmp = gVescRxPin;
                            gVescRxPin = gVescTxPin;
                            gVescTxPin = tmp;
                            SerialVesc.end();
                            delay(10);
                            SerialVesc.setRxBufferSize(2048);
                            SerialVesc.setTxBufferSize(1024);
                            SerialVesc.begin(VESC_BAUD, SERIAL_8N1, gVescRxPin, gVescTxPin);
                            xSemaphoreGive(gVescUartMutex);
                            Serial.printf("[VESC] No response -> toggled UART pins to RX=%d, TX=%d\n", gVescRxPin, gVescTxPin);
                        }
                    }
                }
                if (gps.location.isValid() && gps.location.age() < 3000) {
                    f.gpsFix = true;
                    f.lat = gps.location.lat();
                    f.lon = gps.location.lng();
                    f.gpsSpeedKmh = gps.speed.isValid() ? static_cast<float>(gps.speed.kmph()) : 0.0f;
                }
                f.sats = gps.satellites.isValid() ? gps.satellites.value() : 0;
            }

            f.dPowerDt = (f.powerW - prevPowerW) / dtSec;
            f.dIBatDt  = (f.iBat - prevIBat) / dtSec;
            prevPowerW = f.powerW;
            prevIBat   = f.iBat;
            f.socPct   = constrain((1.0f - f.wh / max(1.0f, gCfg.capWh)) * 100.0f, 0.0f, 100.0f);

            // システム効率 η_sys (電池内部発熱込み) および ESC+モーター効率の算出
            {
                const float wheelM = max(0.2f, gCfg.wheelM);
                const float omega = (2.0f * 3.14159265f) * (f.speedKmh / 3.6f) / wheelM;
                const float vRef = omega * (MOTOR_IRON_REF_WHEEL_M / (2.0f * 3.14159265f));
                const float pEm = MOTOR_KT_NM_PER_A * fabsf(f.iMot) * omega;
                const float pIron = MOTOR_IRON_C1 * vRef + MOTOR_IRON_C2 * vRef * vRef;
                f.pMechW = max(0.0f, pEm - pIron);
                if (f.iBat >= 1.5f && fabsf(f.iMot) > 0.2f && f.vBat >= 5.0f && vRef >= 0.3f) {
                    const float pEsc = f.vBat * f.iBat;
                    const float pChem = (f.vBat + f.iBat * gCfg.rpackOhm) * f.iBat;
                    f.emEffPct = (pEsc > 1.0f) ? constrain(100.0f * f.pMechW / pEsc, 0.0f, 99.9f) : -1.0f;
                    f.sysEffPct = (pChem > 1.0f) ? constrain(100.0f * f.pMechW / pChem, 0.0f, 99.9f) : -1.0f;
                } else {
                    f.emEffPct = -1.0f;
                    f.sysEffPct = -1.0f;
                }
            }

            // 流体電磁式ブレーカ (CP30-BA) 5A固定・超過バケツモデルのリアルタイム更新
            {
                const float dtB    = constrain(dtSec, 0.02f, 2.0f);
                const float ibPos  = max(0.0f, f.iBat);
                const float iHold  = max(1.0f, gCfg.brkHoldA);
                const float tauC   = max(2.0f, gCfg.brkTauS);
                const float tripTh = max(50.0f, gCfg.brkTrip);
                const float safety = constrain(gCfg.brkSafety, 0.50f, 1.25f);

                if (ibPos > iHold) {
                    gBrkTheta += (ibPos * ibPos - iHold * iHold) * dtB;
                } else {
                    float ratio = ibPos / iHold;
                    float coolFrac = max(0.0f, 1.0f - ratio * ratio);
                    gBrkTheta *= expf(-dtB * coolFrac / tauC);
                }
                gBrkTheta = constrain(gBrkTheta, 0.0f, tripTh * 1.5f);

                const float blockTh   = tripTh * safety;
                const float releaseTh = blockTh * 0.90f;
                if (gBrkMode != 0) {
                    if (!gBrkGuardActive && gBrkTheta >= blockTh) {
                        gBrkGuardActive = true;
                        appendWebLog(String("[BRK] ASSIST LIMIT ON theta=") + String(gBrkTheta, 0) +
                                     " / " + String(blockTh, 0));
                    } else if (gBrkGuardActive && gBrkTheta <= releaseTh) {
                        gBrkGuardActive = false;
                        appendWebLog(String("[BRK] ASSIST LIMIT OFF theta=") + String(gBrkTheta, 0));
                    }
                } else {
                    gBrkGuardActive = false;
                }

                f.brkTheta       = gBrkTheta;
                f.brkPct         = constrain(100.0f * gBrkTheta / tripTh, 0.0f, 150.0f);
                f.brkMode        = gBrkMode;
                f.brkGuardActive = gBrkGuardActive;
            }

            readImuAccel(f.ax, f.ay, f.az);

            xSemaphoreTake(gStateMutex, portMAX_DELAY);
            gLatest = f;
            xSemaphoreGive(gStateMutex);

            // アプリ・エラー履歴の自動記録 (状態変化のエッジのみ記録し連打を防止)
            static bool evInit = false;
            static bool prevVescOk = false;
            static uint8_t prevFault = 0;
            static bool prevOverV = false;
            static bool prevLowV = false;
            static bool prevOverT = false;
            static bool prevCut = false;
            static bool prevThrOverV = false;
            bool curOverV = f.vescOk && (f.vBat > gCfg.highVoltWarn);
            bool curLowV  = f.vescOk && (f.vBat > 5.0f && f.vBat < gCfg.lowVoltWarn);
            bool curOverT = f.vescOk && (f.tempFet > 70.0f);
            bool curThrOverV = (f.throttleVolt >= gCfg.thrCutV);
            auto snapCtx = [&]() -> String {
                char b[96];
                snprintf(b, sizeof(b), "Vb=%.2fV Ib=%.1fA Im=%.1fA T=%.1fC Spd=%.1fkm/h",
                         f.vBat, f.iBat, f.iMot, f.tempFet, f.speedKmh);
                return String(b);
            };
            if (!evInit) {
                evInit = true;
                prevVescOk = f.vescOk;
                prevFault  = f.fault;
                prevOverV  = curOverV;
                prevLowV   = curLowV;
                prevOverT  = curOverT;
                prevCut    = f.softCut;
                prevThrOverV = curThrOverV;
            } else {
                if (f.vescOk != prevVescOk) {
                    recordAppEvent(f.vescOk ? 0 : 1, f.vescOk ? "VESC_ON" : "VESC_LOST",
                                   (f.vescOk ? "VESC通信復帰 | " : "VESC応答なし | ") + snapCtx(), true);
                    prevVescOk = f.vescOk;
                }
                if (f.fault != prevFault) {
                    if (f.fault > 0) {
                        recordAppEvent(2, "VESC_FAULT",
                                       String("FAULT #") + String(f.fault) + " (" + vescFaultName(f.fault) + ") | " + snapCtx(), true);
                    } else {
                        recordAppEvent(0, "FAULT_CLR",
                                       String("FAULT解除 (前:#") + String(prevFault) + ") | " + snapCtx(), true);
                    }
                    prevFault = f.fault;
                }
                if (curOverV != prevOverV) {
                    recordAppEvent(curOverV ? 2 : 0, curOverV ? "OVER_VOLT" : "VOLT_OK",
                                   (curOverV ? "過電圧警告(>上限) | " : "過電圧解除 | ") + snapCtx(), curOverV);
                    prevOverV = curOverV;
                }
                if (curLowV != prevLowV) {
                    recordAppEvent(curLowV ? 1 : 0, curLowV ? "LOW_VOLT" : "LOW_VOLT_OK",
                                   (curLowV ? "低電圧警告(<下限) | " : "低電圧復帰 | ") + snapCtx(), false);
                    prevLowV = curLowV;
                }
                if (curOverT != prevOverT) {
                    recordAppEvent(curOverT ? 2 : 0, curOverT ? "OVER_TEMP" : "TEMP_OK",
                                   (curOverT ? "ESC過熱(>70C) | " : "ESC温度復帰 | ") + snapCtx(), curOverT);
                    prevOverT = curOverT;
                }
                if (f.softCut != prevCut) {
                    recordAppEvent(f.softCut ? 1 : 0, f.softCut ? "SOFT_CUT_ON" : "SOFT_CUT_OFF",
                                   (f.softCut ? "ソフト緊急カットON | " : "ソフト緊急カット解除 | ") + snapCtx(), false);
                    prevCut = f.softCut;
                }
                if (curThrOverV != prevThrOverV) {
                    char tb[80];
                    snprintf(tb, sizeof(tb), "%s (%.2fV / 上限%.2fV) | ",
                             curThrOverV ? "スロットル過電圧カット" : "スロットル電圧復帰",
                             f.throttleVolt, gCfg.thrCutV);
                    recordAppEvent(curThrOverV ? 2 : 0, curThrOverV ? "THR_OVERVOLT" : "THR_VOLT_OK",
                                   String(tb) + snapCtx(), curThrOverV);
                    prevThrOverV = curThrOverV;
                }
            }

            bool movingOrActive = false;
            if (!gCfg.demoMode && f.vescOk) {
                if (f.speedKmh >= CLOUD_ACTIVE_SPEED_KMH ||
                    (f.gpsFix && f.gpsSpeedKmh >= CLOUD_ACTIVE_GPS_KMH) ||
                    fabsf(f.iBat) >= CLOUD_ACTIVE_IBAT_A ||
                    fabsf(f.iMot) >= CLOUD_ACTIVE_IMOT_A ||
                    f.throttleNorm >= CLOUD_ACTIVE_THR ||
                    f.fault != 0) {
                    movingOrActive = true;
                }
            }
            if (movingOrActive) {
                gLastActivityMs = now;
                gHasActivityEver = true;
            }

            uint8_t cm = gCloudMode;
            bool autoActive = gHasActivityEver && (now - gLastActivityMs <= CLOUD_AUTO_HOLD_MS);
            bool shouldQueue = false;
            if (ENABLE_CLOUD_UPLINK) {
                if (cm == 1) {
                    shouldQueue = true;
                } else if (cm == 0) {
                    shouldQueue = autoActive;
                }
            }
            gCloudActive = shouldQueue;
            if (shouldQueue) {
                ringPush(f);
            }

            if (now - lastDiagMs >= 1000) {
                lastDiagMs = now;
                bool staOk = (WiFi.status() == WL_CONNECTED);
                const char* wifiSt = staOk ? (gApReady ? "AP+STA" : "STA") : (gApReady ? "AP" : "DISC");
                const char* upSt   = (cm == 1) ? "ON" : (cm == 2 ? "OFF" : "AUTO");
                String staIp = staOk ? WiFi.localIP().toString() : String("0.0.0.0");
                String apIp  = gApReady ? WiFi.softAPIP().toString() : String("0.0.0.0");
                String curSsid = staOk ? WiFi.SSID() : gApSsid;
                char diagBuf[384];
                snprintf(
                    diagBuf, sizeof(diagBuf),
                    "[DIAG] VESC:%s(RX=%d/TX=%d brg=%d) Vbat=%.2fV Ibat=%.2fA Imot=%.2fA Temp=%.1fC Thr=%.0f%%(%.2fV vesc=%.2fV g8=%.2fV/%u) Flt=%u | CAM:%s(pid=0x%04x) | GPS:fix=%d sat=%u rx=%lu | IMU:ax=%.2f ay=%.2f az=%.2f | WiFi:%s(%s) IP=%s AP=%s(%u) RSSI=%d WS=%u UP=%s(%d) PIT=%lu/%lu(http=%d q=%u) HEAP=%u/%u",
                    f.vescOk ? "OK" : "NO", gVescRxPin, gVescTxPin, gVescBridgeActive ? 1 : 0,
                    f.vBat, f.iBat, f.iMot, f.tempFet, f.throttleNorm * 100.0f, f.throttleVolt, f.vescAdcVolt, f.mcuAdcVolt, static_cast<unsigned>(gLatestRawAdc), f.fault,
                    gCamReady ? "OK" : "ERR", gCamPid,
                    f.gpsFix ? 1 : 0, static_cast<unsigned>(f.sats), static_cast<unsigned long>(gps.charsProcessed()),
                    f.ax, f.ay, f.az,
                    wifiSt, curSsid.c_str(), staIp.c_str(), apIp.c_str(), static_cast<unsigned>(WiFi.softAPgetStationNum()), staOk ? WiFi.RSSI() : 0,
                    static_cast<unsigned>(wsServer.connectedClients()),
                    upSt, gCloudActive ? 1 : 0,
                    static_cast<unsigned long>(gPitSentOk), static_cast<unsigned long>(gPitTotal),
                    static_cast<int>(gPitLastHttp), static_cast<unsigned>(ringGetCount()),
                    static_cast<unsigned>(ESP.getFreeHeap() / 1024), static_cast<unsigned>(ESP.getMinFreeHeap() / 1024)
                );
                if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                    gLastDiagLine = diagBuf;
                    xSemaphoreGive(gLogMutex);
                }
                if (Serial.availableForWrite() >= 180) {
                    Serial.println(diagBuf);
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

// ============================================================================
// Core 0 タスク: Cloudflare Workers へコンパクト配列バッチ (v=2) 送信＋PSRAM自動再送
// ============================================================================
static void postRemoteOtaStatus(WiFiClientSecure& client, HTTPClient& http, const String& baseUrl,
                                const String& otaId, const char* status, const String& msg) {
    if (baseUrl.isEmpty()) return;
    JsonDocument doc;
    doc["mac"]    = WiFi.macAddress();
    doc["id"]     = otaId;
    doc["status"] = status;
    doc["msg"]    = msg;
    String body;
    serializeJson(doc, body);
    http.end();
    http.setTimeout(4000);
    if (http.begin(client, baseUrl + "/api/ota_status")) {
        http.addHeader("Content-Type", "application/json");
        http.addHeader("X-KV40-Key", gCfg.key);
        http.POST(body);
        http.end();
    }
}

static void executeRemoteOta(WiFiClientSecure& client, HTTPClient& http, const String& baseUrl,
                             const String& otaId, const String& proxyPath, const String& version) {
    gOtaInProgress = true;
    gTestAmps = 0.0f;
    gSoftThrNorm = 0.0f;
    if (vescTcpClient && vescTcpClient.connected()) {
        vescTcpClient.stop();
        gVescBridgeActive = false;
    }
    postRemoteOtaStatus(client, http, baseUrl, otaId, "downloading", "カメラ停止・ダウンロード開始 (" + version + ")");
    // フラッシュ書込中のcam_taskスタック溢れとヒープ不足を防止
    if (streamHttpd) {
        httpd_stop(streamHttpd);
        streamHttpd = nullptr;
    }
    if (gCamReady) {
        gCamReady = false;
        delay(80);
        esp_camera_deinit();
        digitalWrite(CAM_PIN_POWER, HIGH);
    }

    String binUrl = baseUrl + proxyPath;
    appendWebLog("[R-OTA] Start " + version + " <- " + binUrl);
    Serial.printf("[R-OTA] Downloading %s ...\n", binUrl.c_str());

    http.end();
    http.setReuse(false);
    http.setTimeout(20000);
    bool ok = false;
    String errMsg;

    if (http.begin(client, binUrl)) {
        http.addHeader("X-KV40-Key", gCfg.key);
        int code = http.GET();
        if (code == 200) {
            int total = http.getSize();
            if (Update.begin(total > 0 ? static_cast<size_t>(total) : UPDATE_SIZE_UNKNOWN, U_FLASH)) {
                WiFiClient* stream = http.getStreamPtr();
                uint8_t buf[2048];
                size_t written = 0;
                uint32_t lastRxMs = millis();
                while (http.connected() && (total <= 0 || written < static_cast<size_t>(total))) {
                    size_t avail = stream->available();
                    if (avail > 0) {
                        int n = stream->readBytes(buf, min(avail, sizeof(buf)));
                        if (n > 0) {
                            if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
                                errMsg = String("write: ") + Update.errorString();
                                break;
                            }
                            written += static_cast<size_t>(n);
                            lastRxMs = millis();
                        }
                    } else {
                        if (millis() - lastRxMs > 15000UL) {
                            errMsg = "stream timeout";
                            break;
                        }
                        vTaskDelay(pdMS_TO_TICKS(10));
                    }
                }
                if (errMsg.isEmpty() && written > 100000) {
                    if (Update.end(true)) {
                        ok = true;
                        Serial.printf("[R-OTA] Success: %u bytes\n", static_cast<unsigned>(written));
                    } else {
                        errMsg = String("end: ") + Update.errorString();
                    }
                } else if (errMsg.isEmpty()) {
                    errMsg = "incomplete binary (" + String(written) + "B)";
                }
                if (!ok) Update.abort();
            } else {
                errMsg = String("begin: ") + Update.errorString();
            }
        } else {
            errMsg = "HTTP " + String(code);
        }
        http.end();
    } else {
        errMsg = "http.begin failed";
    }
    http.setReuse(true);
    http.setTimeout(4000);

    if (ok) {
        postRemoteOtaStatus(client, http, baseUrl, otaId, "ok", "書込完了・自動再起動中 (" + version + ")");
        delay(500);
        ESP.restart();
    } else {
        Serial.printf("[R-OTA] Failed: %s\n", errMsg.c_str());
        appendWebLog("[R-OTA] Failed: " + errMsg);
        postRemoteOtaStatus(client, http, baseUrl, otaId, "error", "失敗: " + errMsg);
        gOtaInProgress = false;
    }
}

void cloudUplinkTask(void* param) {
    static TelemetryFrame batch[MAX_SEND_BATCH];
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(4000);
    bool httpReady = false;
    uint32_t lastReconnectTryMs = 0;
    uint32_t lastPresenceMs = 0;
    bool presenceSentOnce = false;
    String lastPresenceIp;
    uint8_t failStreak = 0;

    // ローカル機体プレゼンス送信 (起動3秒後 / IP変化時 / 60秒周期 / SQLite書込ゼロ)
    vTaskDelay(pdMS_TO_TICKS(3000));
    while (true) {
        if (gOtaInProgress) {
            if (httpReady) {
                http.end();
                httpReady = false;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        if (WiFi.status() != WL_CONNECTED) {
            if (httpReady) {
                http.end();
                httpReady = false;
            }
            presenceSentOnce = false;
            // APへ端末が接続中の間はバックグラウンド再スキャンを抑止しAPの途切れを防ぐ
            // 明示的な再接続要求(gStaReconnectReq)またはAP接続台数0のときのみ15秒周期で試行
            bool apBusy = (WiFi.softAPgetStationNum() > 0);
            bool manualReq = gStaReconnectReq;
            bool inManualGrace = (gManualConnectUntilMs > 0 && static_cast<int32_t>(gManualConnectUntilMs - millis()) > 0);
            if (!gWifiScanInProgress && !gPendingWifiConnect && !inManualGrace && gActiveSsid.length() > 0 &&
                (manualReq || (!apBusy && millis() - lastReconnectTryMs >= 15000))) {
                gStaReconnectReq = false;
                lastReconnectTryMs = millis();
                if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                    String targetSsid = gActiveSsid;
                    String targetPass = gActivePass;
                    Serial.printf("[WiFi] Reconnecting STA to %s...\n", targetSsid.c_str());
                    WiFi.disconnect(false);
                    WiFi.begin(targetSsid.c_str(), targetPass.c_str());
                    xSemaphoreGive(gWifiMutex);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        // ローカル機体プレゼンス送信 (起動直後 / IP変化時 / 60秒周期 / SQLite書込ゼロ)
        String curIp = WiFi.localIP().toString();
        uint32_t nowMs = millis();
        bool duePresence = !presenceSentOnce || (curIp != lastPresenceIp) || (nowMs - lastPresenceMs >= 60000UL);
        if (ENABLE_CLOUD_UPLINK && duePresence) {
            String pUrl = buildPresenceUrl(gCfg.url);
            if (pUrl.length() > 8) {
                TelemetryFrame snap;
                xSemaphoreTake(gStateMutex, portMAX_DELAY);
                snap = gLatest;
                xSemaphoreGive(gStateMutex);
                JsonDocument pdoc;
                pdoc["mac"]     = WiFi.macAddress();
                pdoc["vehicle"] = gCfg.veh;
                pdoc["fw"]      = FW_VERSION;
                pdoc["ap_ssid"] = gApSsid;
                pdoc["ip"]      = curIp;
                pdoc["ssid"]    = WiFi.SSID();
                pdoc["rssi"]    = WiFi.RSSI();
                pdoc["vesc"]    = snap.vescOk;
                pdoc["cam"]     = gCamReady;
                pdoc["imu"]     = gImuReady;
                pdoc["gps"]     = snap.gpsFix;
                pdoc["sat"]     = snap.sats;
                pdoc["heap"]    = static_cast<uint32_t>(ESP.getFreeHeap() / 1024);
                pdoc["vb"]      = r2(snap.vBat);
                String pBody;
                serializeJson(pdoc, pBody);

                if (httpReady) {
                    http.end();
                    httpReady = false;
                }
                int pCode = -1;
                String pResp;
                if (http.begin(client, pUrl)) {
                    http.addHeader("Content-Type", "application/json");
                    http.addHeader("X-KV40-Key", gCfg.key);
                    pCode = http.POST(pBody);
                    if (pCode >= 200 && pCode < 300) {
                        pResp = http.getString();
                    }
                    http.end();
                }
                if (pCode >= 200 && pCode < 300) {
                    presenceSentOnce = true;
                    lastPresenceIp = curIp;
                    lastPresenceMs = nowMs;
                    Serial.printf("[PRESENCE] OK (%d) %s -> %s\n", pCode, curIp.c_str(), gCfg.veh.c_str());

                    // 遠隔OTA指令チェック (停車中のみ実行)
                    if (pResp.indexOf("\"ota\"") >= 0 && pResp.indexOf("\"proxy_path\"") >= 0) {
                        JsonDocument rdoc;
                        if (deserializeJson(rdoc, pResp) == DeserializationError::Ok && rdoc["ota"].is<JsonObject>()) {
                            String otaId = rdoc["ota"]["id"] | "";
                            String pPath = rdoc["ota"]["proxy_path"] | "";
                            String otaVer = rdoc["ota"]["version"] | "remote";
                            String baseUrl = buildWorkerOrigin(gCfg.url);
                            if (otaId.length() > 0 && pPath.length() > 4 && baseUrl.length() > 8) {
                                bool moving = snap.vescOk &&
                                              (snap.speedKmh >= 0.5f || fabsf(snap.iMot) >= 1.0f || fabsf(snap.throttleNorm) >= 0.03f);
                                if (moving) {
                                    Serial.println("[R-OTA] Deferred: vehicle is moving");
                                    postRemoteOtaStatus(client, http, baseUrl, otaId, "pending", "走行中のため停車待ち");
                                } else {
                                    executeRemoteOta(client, http, baseUrl, otaId, pPath, otaVer);
                                }
                            }
                        }
                    }
                } else {
                    // 失敗時は15秒後に再試行
                    lastPresenceMs = (nowMs > 45000UL) ? (nowMs - 45000UL) : 0;
                    Serial.printf("[PRESENCE] Failed (%d)\n", pCode);
                }
            } else {
                presenceSentOnce = true;
                lastPresenceMs = nowMs;
            }
        }

        uint8_t cm = gCloudMode;
        if (!ENABLE_CLOUD_UPLINK || cm == 2) {
            if (httpReady) {
                http.end();
                httpReady = false;
            }
            gCloudServerHold = false;
            failStreak = 0;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        size_t queued = ringGetCount();
        bool canSend = WiFi.status() == WL_CONNECTED &&
                       gCfg.url.length() > 8 &&
                       gCfg.url.indexOf("<your-subdomain>") < 0;

        // 走行休止直前に残った1〜4フレームは最後までフラッシュしてから休止
        bool readyBatch = (queued >= CLOUD_BATCH_SIZE) || (!gCloudActive && queued > 0);
        if (!canSend || !readyBatch) {
            if (!gCloudActive && queued == 0 && httpReady) {
                http.end();
                httpReady = false;
            }
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }

        // 未送信が溜まっていれば最大25サンプル(5秒分)を1バッチで追いつき送信
        size_t n = ringPeek(batch, min(queued, MAX_SEND_BATCH));
        if (n == 0) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        JsonDocument doc;
        doc["v"]       = 2;
        doc["vehicle"] = gCfg.veh;
        doc["run_id"]  = gRunId;
        JsonArray rows = doc["rows"].to<JsonArray>();
        for (size_t i = 0; i < n; ++i) {
            JsonArray r = rows.add<JsonArray>();
            r.add(batch[i].tsMs);
            r.add(r2(batch[i].vBat));
            r.add(r2(batch[i].iBat));
            r.add(r2(batch[i].vMot));
            r.add(r2(batch[i].iMot));
            r.add(r3(batch[i].duty));
            r.add(r1(batch[i].powerW));
            r.add(r3(batch[i].wh));
            r.add(r3(batch[i].ah));
            r.add(r1(batch[i].socPct));
            r.add(r1(batch[i].speedKmh));
            r.add(r3(batch[i].distKm));
            r.add(r1(batch[i].tempFet));
            r.add(batch[i].fault);
            r.add(round(batch[i].lat * 1e6) / 1e6);
            r.add(round(batch[i].lon * 1e6) / 1e6);
            r.add(r1(batch[i].gpsSpeedKmh));
            r.add(batch[i].sats);
            r.add(r2(batch[i].ax));
            r.add(r2(batch[i].ay));
            r.add(r2(batch[i].az));
            r.add(r3(batch[i].throttleNorm));
            r.add(batch[i].driveMode);
        }
        String payload;
        serializeJson(doc, payload);

        bool ok = false;
        bool serverHold = false;
        int code = -1;
        if (!httpReady) {
            httpReady = http.begin(client, gCfg.url);
        }
        if (httpReady) {
            http.addHeader("Content-Type", "application/json");
            http.addHeader("X-KV40-Key", gCfg.key);
            code = http.POST(payload);
            ok = (code >= 200 && code < 300);
            if (ok) {
                String resp = http.getString();
                if (resp.indexOf("\"daily_limit\"") >= 0 || resp.indexOf("\"mode_off\"") >= 0) {
                    serverHold = true;
                }
            } else {
                http.end();
                httpReady = false;
            }
        }
        gPitLastHttp = code;
        gCloudServerHold = serverHold;

        gPitTotal++;
        if (ok) {
            gPitSentOk++;
            gPitLastOk = true;
            failStreak = 0;
            ringConsume(n); // 成功時のみPSRAMキューを消費
            vTaskDelay(pdMS_TO_TICKS(serverHold ? 5000 : 100));
        } else {
            gPitLastOk = false;
            if (failStreak < 5) failStreak++;
            uint32_t backoffMs = min<uint32_t>(30000UL, 2000UL << (failStreak - 1));
            // 失敗時はキューを消費せず温存し、指数バックオフ(2s..30s)で再送
            vTaskDelay(pdMS_TO_TICKS(backoffMs));
        }
    }
}

// ============================================================================
// WebSocket コマンド受信
// ============================================================================
void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    if (type != WStype_TEXT) return;
    JsonDocument doc;
    if (deserializeJson(doc, payload, length) != DeserializationError::Ok) return;
    const char* cmd = doc["cmd"] | "";
    if (strcmp(cmd, "mode") == 0) {
        gDriveMode = static_cast<uint8_t>(doc["val"] | 0) % 3;
    } else if (strcmp(cmd, "cut") == 0) {
        gSoftCut = (doc["val"] | 0) != 0;
        if (gSoftCut) {
            gTestAmps = 0.0f;
            if (!gVescBridgeActive && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
                vesc.setCurrent(0.0f);
                xSemaphoreGive(gVescUartMutex);
            }
        }
    } else if (strcmp(cmd, "test_drive") == 0) {
        if (!gSoftCut && !gOtaInProgress && !gVescBridgeActive) {
            float amps = doc["amps"] | gCfg.testAmps;
            gTestAmps = constrain(amps, 0.0f, TEST_DRIVE_MAX_A);
            gTestLastRxMs = millis();
        }
    } else if (strcmp(cmd, "test_stop") == 0) {
        gTestAmps = 0.0f;
        gSoftThrNorm = 0.0f;
        if (!gVescBridgeActive && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
            vesc.setCurrent(0.0f);
            xSemaphoreGive(gVescUartMutex);
        }
    } else if (strcmp(cmd, "soft_thr") == 0) {
        if (!gSoftCut && !gOtaInProgress && !gVescBridgeActive) {
            float v = doc["val"] | 0.0f;
            v = constrain(v, -1.0f, 1.0f);
            gSoftThrNorm = v;
            gSoftThrLastRxMs = millis();
            if (fabsf(v) <= 0.01f && gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
                vesc.setCurrent(0.0f);
                xSemaphoreGive(gVescUartMutex);
            }
        }
    } else if (strcmp(cmd, "reset_trip") == 0) {
        gResetTripReq = true;
        if (gCfg.demoMode) rotateRunId();
    } else if (strcmp(cmd, "cam_mode") == 0) {
        applyCamPreset(static_cast<uint8_t>(doc["val"] | 0));
    } else if (strcmp(cmd, "cam_tune") == 0) {
        if (doc["mode"].is<int>()) applyCamPreset(static_cast<uint8_t>(constrain(doc["mode"].as<int>(), 0, 3)));
        if (doc["q"].is<int>())    gCamQuality = static_cast<uint8_t>(constrain(doc["q"].as<int>(), 15, 80));
        if (doc["delay"].is<int>()) gCamDelayMs = static_cast<uint16_t>(constrain(doc["delay"].as<int>(), 20, 120));
    } else if (strcmp(cmd, "cloud_mode") == 0) {
        uint8_t nextMode = static_cast<uint8_t>(doc["val"] | 0) % 3;
        gCloudMode = nextMode;
        if (nextMode == 2) {
            gCloudActive = false;
            ringClear();
        }
        Serial.printf("[CLOUD] Mode switched to %u (0:AUTO 1:ON 2:OFF)\n", static_cast<unsigned>(nextMode));
    } else if (strcmp(cmd, "brk_mode") == 0) {
        uint8_t nextMode = ((doc["val"] | 0) != 0) ? 1 : 0;
        gBrkMode = nextMode;
        gCfg.brkMode = nextMode;
        if (nextMode == 0) gBrkGuardActive = false;
        gPrefs.begin("kv40", false);
        gPrefs.putUChar("bmode", nextMode);
        gPrefs.end();
        appendWebLog(String("[BRK] Assist ") + (nextMode ? "ON" : "OFF"));
    } else if (strcmp(cmd, "brk_safety") == 0) {
        float nextSafe = constrain(doc["val"] | gCfg.brkSafety, 0.50f, 1.25f);
        gCfg.brkSafety = nextSafe;
        gPrefs.begin("kv40", false);
        gPrefs.putFloat("bsafe", nextSafe);
        gPrefs.end();
        appendWebLog(String("[BRK] Safety=") + String(nextSafe * 100.0f, 0) + "%");
    } else if (strcmp(cmd, "brk_reset") == 0) {
        gBrkTheta = 0.0f;
        gBrkGuardActive = false;
    }
}

// ============================================================================
// Setup & Loop
// ============================================================================
void setup() {
    Serial.begin(115200);
    delay(300);
    // cam_task(Core 0)のスタック溢れ防止: EV-VSYNC-OVF等の高頻度ログを抑止
    esp_log_level_set("cam_hal", ESP_LOG_NONE);
    Serial.println("\n=== KV-40 VESC Telemetry & Control Boot ===");

    loadConfig();
    loadPresets();
    gCamQuality = gCfg.camQuality;
    gCamDelayMs = gCfg.camDelayMs;
    gCloudMode  = gCfg.cloudMode;
    gBrkMode    = gCfg.brkMode;
    applyCamPreset(gCfg.camMode);
    rotateRunId();
    gStateMutex    = xSemaphoreCreateMutex();
    gVescUartMutex = xSemaphoreCreateMutex();
    gLogMutex      = xSemaphoreCreateMutex();
    initPsramRing();
    appendWebLog("[BOOT] KV-40 firmware started");

    // カメラ・IMU共存起動シーケンス:
    // 1. カメラ電源投入 (GPIO 18 = LOW -> 500ms待機)
    // 2. initM5Base() で M5Unified 初期化後、I2C_NUM_1 を解放
    // 3. initCameraOnly() で I2C_NUM_1 (SDA=12/SCL=9) 上のカメラを初期化
    // 4. initImuOnI2c0() で空いている I2C_NUM_0 (SDA=45/SCL=0) 上の BMI270 を初期化
    // 5. その後に UART1 (GPS) と UART2 (VESC) を初期化してピン競合を排除
    pinMode(CAM_PIN_POWER, OUTPUT);
    digitalWrite(CAM_PIN_POWER, LOW);
    delay(500);
    initM5Base();
    initCameraOnly();
    delay(100);
    initImuOnI2c0();
    delay(100);

    SerialGPS.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    SerialVesc.setRxBufferSize(2048);
    SerialVesc.setTxBufferSize(1024);
    SerialVesc.begin(VESC_BAUD, SERIAL_8N1, PIN_VESC_RX, PIN_VESC_TX);
    vesc.begin(&SerialVesc);

    analogReadResolution(12);
    pinMode(PIN_THROTTLE_ADC, INPUT);

    gWifiMutex = xSemaphoreCreateMutex();
    // 常時 AP+STA 同時稼働 (SoftAPを常に維持しつつSTA自動接続・AP利用中の裏再スキャンを抑止)
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(false);

    // 周囲の2.4GHz SSIDをスキャンし、NVS優先SSID + 登録済み既知Wi-Fiリストから自動接続
    int nScan = WiFi.scanNetworks();
    storeScanResults(nScan);
    String scannedSsids[32];
    int scannedCount = min(max(nScan, 0), 32);
    Serial.printf("[WiFi] Scanned %d 2.4GHz networks:\n", nScan);
    for (int i = 0; i < scannedCount; ++i) {
        scannedSsids[i] = WiFi.SSID(i);
        Serial.printf("  - %s (%ddBm ch%d)\n", scannedSsids[i].c_str(), WiFi.RSSI(i), WiFi.channel(i));
    }
    WiFi.scanDelete();

    auto isScanned = [&](const String& target) -> bool {
        for (int i = 0; i < scannedCount; ++i) {
            if (scannedSsids[i] == target) return true;
        }
        return false;
    };

    String primarySsid = gCfg.ssid;
    if (!isScanned(primarySsid)) {
        String low = primarySsid;
        low.toLowerCase();
        String prefix = "";
        if (low.endsWith("-5g") || low.endsWith("_5g")) {
            prefix = primarySsid.substring(0, primarySsid.length() - 3);
        } else if (low.endsWith("-a") || low.endsWith("_a")) {
            prefix = primarySsid.substring(0, primarySsid.length() - 2);
        }
        if (prefix.length() >= 4) {
            for (int i = 0; i < scannedCount; ++i) {
                if (scannedSsids[i].startsWith(prefix)) {
                    primarySsid = scannedSsids[i];
                    break;
                }
            }
        }
    }

    String candSsid[KNOWN_WIFI_COUNT + 2];
    String candPass[KNOWN_WIFI_COUNT + 2];
    size_t candCount = 0;
    auto pushCand = [&](const String& s, const String& p) {
        if (s.isEmpty() || candCount >= KNOWN_WIFI_COUNT + 2) return;
        for (size_t k = 0; k < candCount; ++k) {
            if (candSsid[k] == s && candPass[k] == p) return;
        }
        candSsid[candCount] = s;
        candPass[candCount] = p;
        candCount++;
    };

    // スキャンで見つかった候補を優先順(NVS設定 -> KNOWN_WIFIS)に並べる
    if (isScanned(primarySsid)) pushCand(primarySsid, gCfg.pass);
    for (size_t i = 0; i < KNOWN_WIFI_COUNT; ++i) {
        if (isScanned(KNOWN_WIFIS[i].ssid)) {
            pushCand(KNOWN_WIFIS[i].ssid, KNOWN_WIFIS[i].pass);
        }
    }
    // どれもスキャンに引っかからなかった場合(ステルスSSID等)はNVS設定のみ1回試行
    if (candCount == 0 && !primarySsid.isEmpty()) {
        pushCand(primarySsid, gCfg.pass);
    }

    bool staConnected = false;
    for (size_t c = 0; c < candCount; ++c) {
        gActiveSsid = candSsid[c];
        gActivePass = candPass[c];
        WiFi.begin(gActiveSsid.c_str(), gActivePass.c_str());
        Serial.printf("[WiFi] Connecting to %s", gActiveSsid.c_str());
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) {
            delay(250);
            Serial.print(".");
        }
        if (WiFi.status() == WL_CONNECTED) {
            staConnected = true;
            break;
        }
        Serial.println(" failed");
        WiFi.disconnect(false);
        delay(150);
    }

    if (!staConnected) {
        // 未接続時の再接続先候補をNVS設定へ戻す
        gActiveSsid = gCfg.ssid;
        gActivePass = gCfg.pass;
    }

    // STA接続結果にかかわらず管理用 SoftAP (<機体ID>-HUD) を常時起動
    gApSsid   = buildApSsid(gCfg.veh);
    gMdnsHost = buildMdnsHost(gCfg.veh);
    gApReady  = WiFi.softAP(gApSsid.c_str(), FALLBACK_AP_PASS);
    WiFi.setTxPower(WIFI_POWER_15dBm); // AtomS3Rの瞬間電流スパイクによるWi-Fi切断を防止
    gNetReady = staConnected || gApReady;
    if (staConnected) {
        String msg = "[WiFi] STA Connected: " + gActiveSsid + " IP=" + WiFi.localIP().toString()
                   + " | AP=" + gApSsid + "(" + WiFi.softAPIP().toString() + ")";
        Serial.println("\n" + msg + " (http://" + gMdnsHost + ".local/)");
        appendWebLog(msg);
    } else {
        String msg = "[WiFi] STA Offline | AP Ready: " + gApSsid + " IP=" + WiFi.softAPIP().toString();
        Serial.println("\n" + msg);
        appendWebLog(msg);
    }
    if (MDNS.begin(gMdnsHost.c_str())) {
        MDNS.addService("http", "tcp", 80);
        MDNS.addService("vesc", "tcp", VESC_TCP_PORT);
        Serial.printf("[mDNS] Started: http://%s.local/\n", gMdnsHost.c_str());
    }

    // lwIP TCP/IPスタック起動完了後にPort 81 MJPEGストリームサーバーを起動
    startCameraStreamServer();

    auto isApClient = []() -> bool {
        return gApReady && (httpServer.client().localIP() == WiFi.softAPIP());
    };
    httpServer.on("/", HTTP_GET, [isApClient]() {
        httpServer.send_P(200, "text/html", isApClient() ? HUD_HTML : DEV_HTML);
    });
    httpServer.on("/rider", HTTP_GET, []() {
        httpServer.send_P(200, "text/html", HUD_HTML);
    });
    httpServer.on("/dev", HTTP_GET, []() {
        httpServer.send_P(200, "text/html", DEV_HTML);
    });
    httpServer.on("/icon-rider.png", HTTP_GET, []() {
        httpServer.sendHeader("Cache-Control", "public, max-age=86400");
        httpServer.send_P(200, "image/png", reinterpret_cast<const char*>(ICON_RIDER_PNG), ICON_RIDER_PNG_LEN);
    });
    httpServer.on("/icon-dev.png", HTTP_GET, []() {
        httpServer.sendHeader("Cache-Control", "public, max-age=86400");
        httpServer.send_P(200, "image/png", reinterpret_cast<const char*>(ICON_DEV_PNG), ICON_DEV_PNG_LEN);
    });
    httpServer.on("/manifest.json", HTTP_GET, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/manifest+json",
            "{\"name\":\"KV-40 RIDER HUD\",\"short_name\":\"KV-40 HUD\",\"start_url\":\"/\","
            "\"display\":\"standalone\",\"orientation\":\"landscape\","
            "\"background_color\":\"#0b0f14\",\"theme_color\":\"#0b0f14\","
            "\"icons\":[{\"src\":\"/icon-rider.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}]}");
    });
    httpServer.on("/manifest-dev.json", HTTP_GET, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        String m = String("{\"name\":\"") + gCfg.veh + " 開発者モード\",\"short_name\":\"" + gCfg.veh + " DEV\","
                   "\"start_url\":\"/\",\"display\":\"standalone\","
                   "\"background_color\":\"#0b0f14\",\"theme_color\":\"#0b0f14\","
                   "\"icons\":[{\"src\":\"/icon-dev.png\",\"sizes\":\"192x192\",\"type\":\"image/png\"}]}";
        httpServer.send(200, "application/manifest+json", m);
    });
    // Port 80 単一フレームJPEGエンドポイント (:81/stream がブロックされるスマホブラウザ用フォールバック)
    httpServer.on("/jpg", HTTP_GET, []() {
        if (!gCamReady) {
            httpServer.send(503, "text/plain", "Camera not ready");
            return;
        }
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            httpServer.send(500, "text/plain", "Capture failed");
            return;
        }
        uint8_t* jpgBuf = fb->buf;
        size_t   jpgLen = fb->len;
        bool     needFree = false;
        if (fb->format != PIXFORMAT_JPEG) {
            if (frame2jpg(fb, constrain(static_cast<int>(gCamQuality), 15, 80), &jpgBuf, &jpgLen)) {
                needFree = true;
            } else {
                esp_camera_fb_return(fb);
                httpServer.send(500, "text/plain", "JPEG encode failed");
                return;
            }
        }
        static uint32_t lastSnapMs = 0;
        uint32_t nowMs = millis();
        if (lastSnapMs > 0 && nowMs > lastSnapMs) {
            float instFps = 1000.0f / static_cast<float>(nowMs - lastSnapMs);
            gCamFps = (gCamFps <= 0.1f) ? instFps : (gCamFps * 0.75f + instFps * 0.25f);
        }
        lastSnapMs = nowMs;
        gCamLastBytes = static_cast<uint32_t>(jpgLen);

        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
        httpServer.send_P(200, "image/jpeg", reinterpret_cast<const char*>(jpgBuf), jpgLen);
        if (needFree && jpgBuf) free(jpgBuf);
        esp_camera_fb_return(fb);
    });
    httpServer.on("/api/state", HTTP_GET, []() {
        TelemetryFrame snap;
        xSemaphoreTake(gStateMutex, portMAX_DELAY);
        snap = gLatest;
        xSemaphoreGive(gStateMutex);
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/json", buildHudJson(snap));
    });
    httpServer.on("/api/config", HTTP_GET, []() {
        JsonDocument doc;
        doc["ssid"]    = gCfg.ssid;
        doc["pass"]    = gCfg.pass;
        doc["url"]     = gCfg.url;
        doc["key"]     = gCfg.key;
        doc["veh"]     = gCfg.veh;
        doc["wheel"]   = gCfg.wheelM;
        doc["pole"]    = gCfg.polePairs;
        doc["cap"]     = gCfg.capWh;
        doc["rpack"]   = r2(gCfg.rpackOhm);
        doc["brkMode"]   = gCfg.brkMode;
        doc["brkHoldA"]  = r2(gCfg.brkHoldA);
        doc["brkTauS"]   = r1(gCfg.brkTauS);
        doc["brkTrip"]   = r1(gCfg.brkTrip);
        doc["brkSafety"] = r2(gCfg.brkSafety);
        doc["demo"]       = gCfg.demoMode;
        doc["cloudMode"]  = gCfg.cloudMode;
        doc["camVflip"]   = gCfg.camVflip;
        doc["camHmirror"] = gCfg.camHmirror;
        doc["camMode"]    = gCfg.camMode;
        doc["camQ"]       = gCfg.camQuality;
        doc["camDelay"]   = gCfg.camDelayMs;
        doc["thrMode"]    = gCfg.thrMcu;
        doc["thrCutV"]    = r2(gCfg.thrCutV);
        doc["thrMin"]     = gCfg.thrMin;
        doc["thrMax"]     = gCfg.thrMax;
        doc["lowVoltWarn"]  = gCfg.lowVoltWarn;
        doc["highVoltWarn"] = gCfg.highVoltWarn;
        doc["ecoA"]       = gCfg.modeMaxA[0];
        doc["normA"]      = gCfg.modeMaxA[1];
        doc["fullA"]      = gCfg.modeMaxA[2];
        doc["thrDeadband"] = gCfg.thrDeadband;
        doc["testAmps"]   = gCfg.testAmps;
        doc["motorInvert"] = (gVescMotorInvert >= 0) ? (gVescMotorInvert != 0) : gCfg.motorInvert;
        doc["hudRot"]     = gCfg.hudRot;
        doc["activePreset"] = gCfg.activePreset;
        if (!gVescLimitsRead && !gCfg.demoMode && !gVescBridgeActive && gVescUartMutex &&
            xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(180)) == pdTRUE) {
            VescLimits vl;
            if (vesc.getLimits(vl, 250)) {
                gLiveVescLimits = vl;
                gVescLimitsRead = true;
            }
            xSemaphoreGive(gVescUartMutex);
        }
        doc["vescMotA"]     = r1(gLiveVescLimits.lCurrentMax);
        doc["vescBatA"]     = r1(gLiveVescLimits.lInCurrentMax);
        doc["vescCutStart"] = r1(gLiveVescLimits.cutStartV);
        doc["vescCutEnd"]   = r1(gLiveVescLimits.cutEndV);
        JsonArray parr = doc["presets"].to<JsonArray>();
        for (size_t i = 0; i < PRESET_COUNT; ++i) {
            JsonObject po = parr.add<JsonObject>();
            po["name"]        = gPresets[i].name;
            po["vescMotA"]    = r1(gPresets[i].vescMotA);
            po["vescBatA"]    = r1(gPresets[i].vescBatA);
            po["cutStartV"]   = r1(gPresets[i].cutStartV);
            po["cutEndV"]     = r1(gPresets[i].cutEndV);
            po["lowVoltWarn"] = r1(gPresets[i].lowVoltWarn);
            po["ecoA"]        = r1(gPresets[i].ecoA);
            po["normA"]       = r1(gPresets[i].normA);
            po["fullA"]       = r1(gPresets[i].fullA);
        }
        bool staOk = (WiFi.status() == WL_CONNECTED);
        doc["activeSsid"]   = staOk ? WiFi.SSID() : gApSsid;
        doc["ip"]           = staOk ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
        doc["staConnected"] = staOk;
        doc["staSsid"]      = staOk ? WiFi.SSID() : String("");
        doc["staIp"]        = staOk ? WiFi.localIP().toString() : String("");
        doc["staRssi"]      = staOk ? WiFi.RSSI() : 0;
        doc["apSsid"]       = gApSsid;
        doc["apIp"]         = WiFi.softAPIP().toString();
        doc["apClients"]    = WiFi.softAPgetStationNum();
        doc["mac"]          = WiFi.macAddress();
        doc["freeHeap"]     = ESP.getFreeHeap();
        doc["minFreeHeap"]  = ESP.getMinFreeHeap();
        doc["vescPort"]     = VESC_TCP_PORT;
        String out;
        serializeJson(doc, out);
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/wifi/scan", HTTP_GET, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        if (gOtaInProgress) {
            httpServer.send(409, "application/json", "{\"ok\":false,\"msg\":\"OTA中\"}");
            return;
        }
        bool cachedOnly = (httpServer.arg("cached") == "1");
        bool scanning = false;
        if (!cachedOnly) {
            int st = WiFi.scanComplete();
            if (st == WIFI_SCAN_RUNNING) {
                scanning = true;
            } else if (st >= 0) {
                storeScanResults(st);
                WiFi.scanDelete();
                gWifiScanInProgress = false;
                scanning = false;
            } else {
                // 非同期スキャンを開始して即応答（AP接続中のHTTPタイムアウトを防止）
                if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
                    gWifiScanInProgress = true;
                    WiFi.scanNetworks(true, false, false, 120);
                    xSemaphoreGive(gWifiMutex);
                    scanning = true;
                }
            }
        }
        JsonDocument doc;
        doc["ok"]       = true;
        doc["scanning"] = scanning;
        JsonArray arr = doc["nets"].to<JsonArray>();
        for (size_t i = 0; i < gCachedNetCount; ++i) {
            JsonObject o = arr.add<JsonObject>();
            o["ssid"] = gCachedNets[i].ssid;
            o["rssi"] = gCachedNets[i].rssi;
            o["ch"]   = gCachedNets[i].ch;
            o["enc"]  = gCachedNets[i].enc;
        }
        String out;
        serializeJson(doc, out);
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/wifi/connect", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        if (gOtaInProgress) {
            httpServer.send(409, "application/json", "{\"ok\":false,\"msg\":\"OTA中\"}");
            return;
        }
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        String ssid = doc["ssid"] | "";
        String pass = doc["pass"] | "";
        ssid.trim();
        if (ssid.isEmpty()) {
            httpServer.send(400, "application/json", "{\"ok\":false,\"msg\":\"SSIDが空です\"}");
            return;
        }
        gCfg.ssid = ssid;
        gCfg.pass = pass;
        saveConfig(gCfg);
        // AP接続中のスマホへ先に200 OKを返してから300ms後に非同期でSTA切替を実行
        gPendingWifiSsid      = ssid;
        gPendingWifiPass      = pass;
        gPendingWifiAtMs      = millis() + 300;
        gManualConnectUntilMs = millis() + 12000;
        gPendingWifiConnect   = true;
        appendWebLog("[WiFi] Queued STA connect: " + ssid);

        JsonDocument res;
        res["ok"]      = true;
        res["pending"] = true;
        res["ssid"]    = ssid;
        res["apIp"]    = WiFi.softAPIP().toString();
        res["msg"]     = "保存完了。STA切替を開始します...";
        String out;
        serializeJson(res, out);
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/config", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        RuntimeConfig nc = gCfg;
        if (doc["ssid"].is<const char*>())  nc.ssid       = doc["ssid"].as<String>();
        if (doc["pass"].is<const char*>())  nc.pass       = doc["pass"].as<String>();
        if (doc["url"].is<const char*>())   nc.url        = doc["url"].as<String>();
        if (doc["key"].is<const char*>())   nc.key        = doc["key"].as<String>();
        if (doc["veh"].is<const char*>())   nc.veh        = doc["veh"].as<String>();
        if (doc["wheel"].is<float>())       nc.wheelM     = doc["wheel"].as<float>();
        if (doc["pole"].is<float>())        nc.polePairs  = doc["pole"].as<float>();
        if (doc["cap"].is<float>())         nc.capWh      = doc["cap"].as<float>();
        if (doc["rpack"].is<float>())       nc.rpackOhm   = constrain(doc["rpack"].as<float>(), 0.05f, 10.0f);
        if (doc["brkMode"].is<int>())       nc.brkMode    = (doc["brkMode"].as<int>() != 0) ? 1 : 0;
        if (doc["brkHoldA"].is<float>())    nc.brkHoldA   = constrain(doc["brkHoldA"].as<float>(), 2.0f, 15.0f);
        if (doc["brkTauS"].is<float>())     nc.brkTauS    = constrain(doc["brkTauS"].as<float>(), 3.0f, 180.0f);
        if (doc["brkTrip"].is<float>())     nc.brkTrip    = constrain(doc["brkTrip"].as<float>(), 50.0f, 5000.0f);
        if (doc["brkSafety"].is<float>())   nc.brkSafety  = constrain(doc["brkSafety"].as<float>(), 0.50f, 1.25f);
        if (doc["demo"].is<bool>())         nc.demoMode   = doc["demo"].as<bool>();
        if (doc["cloudMode"].is<int>())     nc.cloudMode  = static_cast<uint8_t>(constrain(doc["cloudMode"].as<int>(), 0, 2));
        if (doc["camVflip"].is<bool>())     nc.camVflip   = doc["camVflip"].as<bool>();
        if (doc["camHmirror"].is<bool>())   nc.camHmirror = doc["camHmirror"].as<bool>();
        if (doc["camMode"].is<int>())       nc.camMode    = static_cast<uint8_t>(constrain(doc["camMode"].as<int>(), 0, 3));
        if (doc["camQ"].is<int>())          nc.camQuality = static_cast<uint8_t>(constrain(doc["camQ"].as<int>(), 15, 80));
        if (doc["camDelay"].is<int>())      nc.camDelayMs = static_cast<uint16_t>(constrain(doc["camDelay"].as<int>(), 20, 120));
        if (doc["thrMode"].is<bool>())      nc.thrMcu     = doc["thrMode"].as<bool>();
        if (doc["thrCutV"].is<float>())     nc.thrCutV    = constrain(doc["thrCutV"].as<float>(), 1.50f, 3.50f);
        if (doc["thrMin"].is<int>())        nc.thrMin     = static_cast<uint16_t>(constrain(doc["thrMin"].as<int>(), 0, 4095));
        if (doc["thrMax"].is<int>())        nc.thrMax     = static_cast<uint16_t>(constrain(doc["thrMax"].as<int>(), 0, 4095));
        if (doc["lowVoltWarn"].is<float>())  nc.lowVoltWarn  = constrain(doc["lowVoltWarn"].as<float>(), 5.0f, 60.0f);
        if (doc["highVoltWarn"].is<float>()) nc.highVoltWarn = constrain(doc["highVoltWarn"].as<float>(), 20.0f, 62.0f);
        if (doc["ecoA"].is<float>())        nc.modeMaxA[0] = constrain(doc["ecoA"].as<float>(), 1.0f, 60.0f);
        if (doc["normA"].is<float>())       nc.modeMaxA[1] = constrain(doc["normA"].as<float>(), 1.0f, 60.0f);
        if (doc["fullA"].is<float>())       nc.modeMaxA[2] = constrain(doc["fullA"].as<float>(), 1.0f, 60.0f);
        if (doc["thrDeadband"].is<float>()) nc.thrDeadband = constrain(doc["thrDeadband"].as<float>(), 0.0f, 0.30f);
        if (doc["testAmps"].is<float>())    nc.testAmps    = constrain(doc["testAmps"].as<float>(), 0.5f, TEST_DRIVE_MAX_A);
        if (doc["hudRot"].is<int>())        nc.hudRot      = static_cast<uint8_t>(constrain(doc["hudRot"].as<int>(), 0, 4));
        bool minvChanged = false;
        if (doc["motorInvert"].is<bool>()) {
            bool reqInv = doc["motorInvert"].as<bool>();
            minvChanged = (reqInv != nc.motorInvert) || (gVescMotorInvert >= 0 && (gVescMotorInvert != 0) != reqInv);
            nc.motorInvert = reqInv;
        }
        saveConfig(nc);
        bool vescMinvSynced = true;
        if (minvChanged && !nc.demoMode && !gVescBridgeActive && gVescUartMutex &&
            xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
            vescMinvSynced = vesc.setMotorInvert(nc.motorInvert, 450);
            if (vescMinvSynced) {
                gVescMotorInvert = nc.motorInvert ? 1 : 0;
            }
            xSemaphoreGive(gVescUartMutex);
        }
        httpServer.send(200, "application/json", vescMinvSynced ? "{\"ok\":true,\"vescSynced\":true}" : "{\"ok\":true,\"vescSynced\":false}");
        delay(400);
        ESP.restart();
    });
    httpServer.on("/api/config/reset", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        gPrefs.begin("kv40", false);
        gPrefs.clear();
        gPrefs.end();
        Preferences p;
        p.begin("kv40_pre", false);
        p.clear();
        p.end();
        httpServer.send(200, "application/json", "{\"ok\":true}");
        delay(400);
        ESP.restart();
    });
    httpServer.on("/api/breaker", HTTP_OPTIONS, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.sendHeader("Access-Control-Allow-Methods", "POST, OPTIONS");
        httpServer.sendHeader("Access-Control-Allow-Headers", "Content-Type");
        httpServer.send(204, "text/plain", "");
    });
    httpServer.on("/api/breaker", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        if (doc["brkMode"].is<int>())     gCfg.brkMode   = (doc["brkMode"].as<int>() != 0) ? 1 : 0;
        if (doc["brkHoldA"].is<float>())  gCfg.brkHoldA  = constrain(doc["brkHoldA"].as<float>(), 2.0f, 15.0f);
        if (doc["brkTauS"].is<float>())   gCfg.brkTauS   = constrain(doc["brkTauS"].as<float>(), 3.0f, 180.0f);
        if (doc["brkTrip"].is<float>())   gCfg.brkTrip   = constrain(doc["brkTrip"].as<float>(), 50.0f, 5000.0f);
        if (doc["brkSafety"].is<float>()) gCfg.brkSafety = constrain(doc["brkSafety"].as<float>(), 0.50f, 1.25f);
        if (doc["rpack"].is<float>())     gCfg.rpackOhm  = constrain(doc["rpack"].as<float>(), 0.05f, 10.0f);
        if (doc["resetTheta"].is<bool>() && doc["resetTheta"].as<bool>()) {
            gBrkTheta = 0.0f;
            gBrkGuardActive = false;
        }
        gBrkMode = gCfg.brkMode;
        if (gBrkMode == 0) gBrkGuardActive = false;
        saveConfig(gCfg);
        appendWebLog(String("[BRK] Applied live: mode=") + String(gCfg.brkMode) +
                     " hold=" + String(gCfg.brkHoldA, 1) + "A tau=" + String(gCfg.brkTauS, 1) +
                     "s trip=" + String(gCfg.brkTrip, 0) + " safe=" + String(gCfg.brkSafety * 100.0f, 0) +
                     "% rpack=" + String(gCfg.rpackOhm, 2));
        JsonDocument res;
        res["ok"]        = true;
        res["brkMode"]   = gCfg.brkMode;
        res["brkHoldA"]  = r2(gCfg.brkHoldA);
        res["brkTauS"]   = r1(gCfg.brkTauS);
        res["brkTrip"]   = r1(gCfg.brkTrip);
        res["brkSafety"] = r2(gCfg.brkSafety);
        res["rpack"]     = r2(gCfg.rpackOhm);
        String out;
        serializeJson(res, out);
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/preset/apply", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"ok\":false,\"msg\":\"Invalid JSON\"}");
            return;
        }
        TelemetryFrame snap;
        xSemaphoreTake(gStateMutex, portMAX_DELAY);
        snap = gLatest;
        xSemaphoreGive(gStateMutex);
        if (snap.vescOk && snap.speedKmh > 1.0f) {
            httpServer.send(409, "application/json", "{\"ok\":false,\"msg\":\"停車中に切り替えてください\"}");
            return;
        }

        size_t slot = constrain(doc["slot"] | 0, 0, static_cast<int>(PRESET_COUNT - 1));
        bool saveSlot = doc["saveSlot"] | false;
        PowerPreset pr = gPresets[slot];
        if (doc["name"].is<const char*>())  pr.name        = doc["name"].as<String>();
        if (doc["vescMotA"].is<float>())    pr.vescMotA    = constrain(doc["vescMotA"].as<float>(), 5.0f, 55.0f);
        if (doc["vescBatA"].is<float>())    pr.vescBatA    = constrain(doc["vescBatA"].as<float>(), 2.0f, 45.0f);
        if (doc["cutEndV"].is<float>())     pr.cutEndV     = constrain(doc["cutEndV"].as<float>(), 8.0f, 54.0f);
        if (doc["cutStartV"].is<float>())   pr.cutStartV   = constrain(max(doc["cutStartV"].as<float>(), pr.cutEndV + 0.5f), 8.5f, 56.0f);
        if (doc["lowVoltWarn"].is<float>()) pr.lowVoltWarn = constrain(doc["lowVoltWarn"].as<float>(), 5.0f, 60.0f);
        if (doc["ecoA"].is<float>())        pr.ecoA        = constrain(doc["ecoA"].as<float>(), 1.0f, 60.0f);
        if (doc["normA"].is<float>())       pr.normA       = constrain(doc["normA"].as<float>(), 1.0f, 60.0f);
        if (doc["fullA"].is<float>())       pr.fullA       = constrain(doc["fullA"].as<float>(), 1.0f, 60.0f);

        if (saveSlot) {
            savePresetSlot(slot, pr);
        }

        gCfg.activePreset  = static_cast<uint8_t>(slot);
        gCfg.lowVoltWarn   = pr.lowVoltWarn;
        gCfg.modeMaxA[0]   = pr.ecoA;
        gCfg.modeMaxA[1]   = pr.normA;
        gCfg.modeMaxA[2]   = pr.fullA;
        saveConfig(gCfg);

        VescLimits targetLim;
        targetLim.lCurrentMax   = pr.vescMotA;
        targetLim.lInCurrentMax = pr.vescBatA;
        targetLim.cutStartV     = pr.cutStartV;
        targetLim.cutEndV       = pr.cutEndV;

        bool vescOk = false;
        if (!gCfg.demoMode && !gVescBridgeActive && gVescUartMutex) {
            gTestAmps = 0.0f;
            gSoftThrNorm = 0.0f;
            if (xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
                vescOk = vesc.setLimits(targetLim, 500);
                if (vescOk) {
                    gLiveVescLimits = targetLim;
                    gVescLimitsRead = true;
                }
                xSemaphoreGive(gVescUartMutex);
            }
        } else if (gCfg.demoMode) {
            vescOk = true;
            gLiveVescLimits = targetLim;
        }

        JsonDocument res;
        res["ok"]         = true;
        res["vescSynced"] = vescOk;
        res["slot"]       = slot;
        res["name"]       = pr.name;
        String out;
        serializeJson(res, out);
        appendWebLog(String("[PRESET] Applied slot=") + String(slot) + " (" + pr.name + ") vesc=" + (vescOk ? "OK" : "NG"));
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/reboot", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/json", "{\"ok\":true}");
        delay(300);
        ESP.restart();
    });
    httpServer.on("/api/vesc/detect_hall", HTTP_POST, []() {
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        if (gCfg.demoMode || gVescBridgeActive || gOtaInProgress || gHallDetectInProgress) {
            httpServer.send(409, "application/json", "{\"ok\":false,\"msg\":\"VESC busy or demo mode\"}");
            return;
        }
        TelemetryFrame snap;
        xSemaphoreTake(gStateMutex, portMAX_DELAY);
        snap = gLatest;
        xSemaphoreGive(gStateMutex);
        if (!snap.vescOk) {
            httpServer.send(503, "application/json", "{\"ok\":false,\"msg\":\"VESC未接続(電源を確認してください)\"}");
            return;
        }
        if (snap.speedKmh > 1.0f) {
            httpServer.send(409, "application/json", "{\"ok\":false,\"msg\":\"車輪が停止してから実行してください\"}");
            return;
        }
        gTestAmps = 0.0f;
        gSoftThrNorm = 0.0f;
        gHallDetectInProgress = true;
        delay(80);

        uint8_t hallTab[8] = {0};
        uint8_t hallErr = 255;
        bool ok = false;
        if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
            ok = vesc.detectAndApplyHallFoc(5.5f, hallTab, hallErr, 22000);
            xSemaphoreGive(gVescUartMutex);
        }
        gHallDetectInProgress = false;

        JsonDocument resDoc;
        resDoc["ok"]  = ok;
        resDoc["err"] = hallErr;
        JsonArray arr = resDoc["hall"].to<JsonArray>();
        for (int i = 0; i < 8; ++i) arr.add(hallTab[i]);
        if (!ok) {
            resDoc["msg"] = (hallErr != 0 && hallErr != 255) ? "ホールセンサー検出エラー(配線確認)" : "VESC応答タイムアウト";
        }
        String out;
        serializeJson(resDoc, out);
        appendWebLog(String("[VESC] Hall FOC detect ok=") + (ok ? "1" : "0") + " err=" + String(hallErr));
        httpServer.send(ok ? 200 : 500, "application/json", out);
    });
    httpServer.on("/logs", HTTP_GET, []() {
        String out;
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            out = gWebLog;
            if (gLastDiagLine.length() > 0) {
                out += "\n--- LATEST DIAG ---\n" + gLastDiagLine + "\n";
            }
            xSemaphoreGive(gLogMutex);
        }
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "text/plain; charset=utf-8", out);
    });
    httpServer.on("/api/events", HTTP_GET, []() {
        JsonDocument doc;
        doc["nowMs"] = millis();
        JsonArray arr = doc["events"].to<JsonArray>();
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
            size_t start = (gAppEventHead + APP_EVENT_CAP - gAppEventCount) % APP_EVENT_CAP;
            for (size_t i = 0; i < gAppEventCount; ++i) {
                const AppEventEntry& e = gAppEvents[(start + i) % APP_EVENT_CAP];
                JsonObject o = arr.add<JsonObject>();
                o["ts"]  = e.tsMs;
                o["lv"]  = e.level;
                o["cd"]  = e.code;
                o["msg"] = e.detail;
            }
            xSemaphoreGive(gLogMutex);
        }
        String out;
        serializeJson(doc, out);
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/json", out);
    });
    httpServer.on("/api/events/clear", HTTP_POST, []() {
        if (gLogMutex && xSemaphoreTake(gLogMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
            gAppEventHead = 0;
            gAppEventCount = 0;
            xSemaphoreGive(gLogMutex);
        }
        httpServer.sendHeader("Access-Control-Allow-Origin", "*");
        httpServer.send(200, "application/json", "{\"ok\":true}");
    });
    httpServer.on("/update", HTTP_GET, []() {
        httpServer.send_P(200, "text/html", OTA_HTML);
    });
    httpServer.on(
        "/update", HTTP_POST,
        []() {
            bool ok = !Update.hasError() && gOtaError.isEmpty();
            httpServer.sendHeader("Connection", "close");
            if (ok) {
                httpServer.send(200, "text/plain; charset=utf-8", "OK! Rebooting...");
                gOtaRebootAtMs = millis() + 600;
            } else {
                String msg = gOtaError.length() > 0 ? gOtaError : String(Update.errorString());
                httpServer.send(500, "text/plain; charset=utf-8", "OTA Failed: " + msg);
                gOtaInProgress = false;
            }
        },
        []() {
            HTTPUpload& upload = httpServer.upload();
            if (upload.status == UPLOAD_FILE_START) {
                gOtaInProgress = true;
                gOtaError = "";
                gTestAmps = 0.0f;
                if (vescTcpClient && vescTcpClient.connected()) {
                    vescTcpClient.stop();
                    gVescBridgeActive = false;
                }
                // フラッシュ書込中のcam_taskスタック溢れ(EV-EOF-OVF)を防止するためカメラとストリームを停止
                if (streamHttpd) {
                    httpd_stop(streamHttpd);
                    streamHttpd = nullptr;
                }
                if (gCamReady) {
                    gCamReady = false;
                    delay(60);
                    esp_camera_deinit();
                    digitalWrite(CAM_PIN_POWER, HIGH);
                }
                appendWebLog("[OTA] Start: " + upload.filename);
                Serial.printf("[OTA] Start: %s\n", upload.filename.c_str());
                if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
                    gOtaError = Update.errorString();
                    Serial.printf("[OTA] begin failed: %s\n", gOtaError.c_str());
                }
            } else if (upload.status == UPLOAD_FILE_WRITE) {
                if (gOtaError.isEmpty() && Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                    gOtaError = Update.errorString();
                    Serial.printf("[OTA] write failed: %s\n", gOtaError.c_str());
                }
            } else if (upload.status == UPLOAD_FILE_END) {
                if (gOtaError.isEmpty()) {
                    if (Update.end(true)) {
                        Serial.printf("[OTA] Success: %u bytes\n", static_cast<unsigned>(upload.totalSize));
                        appendWebLog("[OTA] Success bytes=" + String(upload.totalSize));
                    } else {
                        gOtaError = Update.errorString();
                        Serial.printf("[OTA] end failed: %s\n", gOtaError.c_str());
                    }
                }
            } else if (upload.status == UPLOAD_FILE_ABORTED) {
                Update.abort();
                gOtaError = "aborted";
                gOtaInProgress = false;
                appendWebLog("[OTA] Aborted");
            }
        }
    );
    httpServer.begin();
    gHttpReady = true;

    wsServer.begin();
    wsServer.onEvent(onWsEvent);

    vescTcpServer.begin();
    vescTcpServer.setNoDelay(true);
    appendWebLog("[BRIDGE] VESC TCP server listening on :" + String(VESC_TCP_PORT));

    xTaskCreatePinnedToCore(controlAndTelemetryTask, "ctrl_telem", 8192,  nullptr, 3, nullptr, 1);
    xTaskCreatePinnedToCore(cloudUplinkTask,         "cloud_up",   12288, nullptr, 1, nullptr, 0);
}

void loop() {
    httpServer.handleClient();
    wsServer.loop();

    if (gOtaRebootAtMs > 0 && millis() >= gOtaRebootAtMs) {
        ESP.restart();
    }

    // 非同期Wi-Fi切替リクエストをHTTP応答完了後に実行
    if (gPendingWifiConnect && millis() >= gPendingWifiAtMs) {
        gPendingWifiConnect = false;
        if (gWifiMutex && xSemaphoreTake(gWifiMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
            gActiveSsid = gPendingWifiSsid;
            gActivePass = gPendingWifiPass;
            Serial.printf("[WiFi] Async switching STA to %s...\n", gActiveSsid.c_str());
            WiFi.disconnect(false);
            WiFi.begin(gActiveSsid.c_str(), gActivePass.c_str());
            xSemaphoreGive(gWifiMutex);
        }
    }

    if (!gOtaConfirmed && gNetReady && gHttpReady && millis() > 10000) {
        gOtaConfirmed = true;
        esp_ota_mark_app_valid_cancel_rollback();
        appendWebLog("[OTA] Firmware confirmed (net+http ok)");
    }

    // VESC Tool 用 透過 TCP <-> UART2 ブリッジ (Port 65102)
    bool bridgeBusy = false;
    if (!gOtaInProgress) {
        if (vescTcpServer.hasClient()) {
            if (vescTcpClient && vescTcpClient.connected()) {
                vescTcpClient.stop();
            }
            vescTcpClient = vescTcpServer.available();
            if (vescTcpClient) {
                vescTcpClient.setNoDelay(true);
                gVescBridgeActive = true;
                gTestAmps = 0.0f;
                appendWebLog("[BRIDGE] Client connected: " + vescTcpClient.remoteIP().toString());
                Serial.printf("[BRIDGE] VESC Tool connected from %s\n", vescTcpClient.remoteIP().toString().c_str());
            }
        }
        if (gVescBridgeActive) {
            if (!vescTcpClient || !vescTcpClient.connected()) {
                if (vescTcpClient) vescTcpClient.stop();
                gVescBridgeActive = false;
                appendWebLog("[BRIDGE] Client disconnected");
                Serial.println("[BRIDGE] VESC Tool disconnected");
            } else if (gVescUartMutex && xSemaphoreTake(gVescUartMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                uint8_t buf[512];
                for (int round = 0; round < 4; ++round) {
                    bool moved = false;
                    int nTcp = vescTcpClient.available();
                    if (nTcp > 0) {
                        int nRead = vescTcpClient.read(buf, min(nTcp, static_cast<int>(sizeof(buf))));
                        if (nRead > 0) {
                            SerialVesc.write(buf, nRead);
                            bridgeBusy = true;
                            moved = true;
                        }
                    }
                    int nUart = SerialVesc.available();
                    if (nUart > 0) {
                        int nRead = SerialVesc.readBytes(buf, min(nUart, static_cast<int>(sizeof(buf))));
                        if (nRead > 0) {
                            vescTcpClient.write(buf, nRead);
                            bridgeBusy = true;
                            moved = true;
                        }
                    }
                    if (!moved) break;
                }
                xSemaphoreGive(gVescUartMutex);
            }
        }
    }

    static uint32_t lastWsPush = 0;
    uint32_t now = millis();
    if (!gOtaInProgress && now - lastWsPush >= TELEMETRY_INTERVAL_MS) {
        lastWsPush = now;
        if (wsServer.connectedClients() > 0) {
            TelemetryFrame snap;
            xSemaphoreTake(gStateMutex, portMAX_DELAY);
            snap = gLatest;
            xSemaphoreGive(gStateMutex);
            String json = buildHudJson(snap);
            wsServer.broadcastTXT(json);
        }
    }
    if (!bridgeBusy) {
        delay(2);
    }
}
