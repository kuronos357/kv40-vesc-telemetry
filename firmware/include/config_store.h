#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "config.h"

// ============================================================================
// ランタイム設定・40S1Pプリセット・NVS永続化 (単一バリデータ + ローカルPreferences)
// ============================================================================

struct RuntimeConfig {
    String   ssid         = WIFI_SSID;
    String   pass         = WIFI_PASSWORD;
    String   url          = TELEMETRY_URL;
    String   key          = TELEMETRY_KEY;
    String   veh          = VEHICLE_ID;
    float    wheelM       = WHEEL_CIRCUMFERENCE_M;
    float    polePairs    = MOTOR_POLE_PAIRS;
    float    capWh        = BATTERY_CAPACITY_WH;
    float    rpackOhm     = BATTERY_RPACK_OHM;
    uint8_t  brkMode      = DEFAULT_BRK_MODE; // 0:OFF, 1:ON
    float    brkHoldA     = DEFAULT_BRK_HOLD_A;
    float    brkTauS      = DEFAULT_BRK_TAU_S;
    float    brkTrip      = DEFAULT_BRK_TRIP;
    float    brkSafety    = DEFAULT_BRK_SAFETY;
    float    thrCutV      = THROTTLE_CUT_VOLT_DEFAULT;
    bool     camVflip     = true;
    bool     camHmirror   = false;
    uint8_t  camMode      = 0;  // 0:AUTO, 1:HIGH, 2:LITE
    uint8_t  camQuality   = 50; // 15..80
    uint16_t camDelayMs   = 55; // 20..120
    uint8_t  cloudMode    = DEFAULT_CLOUD_MODE; // 0:AUTO, 1:ON, 2:OFF
    uint16_t thrMin       = THROTTLE_ADC_MIN;
    uint16_t thrMax       = THROTTLE_ADC_MAX;
    float    lowVoltWarn  = BATTERY_LOW_VOLT_WARN;
    float    highVoltWarn = BATTERY_HIGH_VOLT_WARN;
    float    modeMaxA[3]  = { MODE_MAX_CURRENT_A[0], MODE_MAX_CURRENT_A[1], MODE_MAX_CURRENT_A[2] };
    float    thrDeadband  = THROTTLE_DEADBAND;
    float    testAmps     = TEST_DRIVE_DEFAULT_A;
    bool     motorInvert  = DEFAULT_MOTOR_INVERT;
    bool     autoHall     = DEFAULT_AUTO_HALL_DETECT;
    uint8_t  hudRot       = 0; // 0:AUTO(縦時90°), 1:0°, 2:90°, 3:180°, 4:270°
    uint8_t  activePreset = 0; // 0..PRESET_COUNT-1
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

static constexpr size_t PRESET_COUNT = 3;
static const PowerPreset DEFAULT_PRESETS[PRESET_COUNT] = {
    { "40S1P 鈴鹿本番", 30.0f, 15.0f, 35.0f, 31.0f, 36.0f, 10.0f, 18.0f, 28.0f },
    { "40S1P 標準練習", 30.0f, 15.0f, 40.0f, 36.0f, 42.0f, 10.0f, 18.0f, 28.0f },
    { "40S1P 登坂粘り", 42.0f, 18.0f, 33.0f, 29.0f, 32.0f, 12.0f, 24.0f, 40.0f },
};

static inline bool isPlaceholderWifi(const char* ssid) {
    if (!ssid || ssid[0] == '\0') return true;
    String s(ssid);
    return s.indexOf("<your-") >= 0 || s == "YOUR_WIFI_SSID";
}

static inline bool isPlaceholderUrl(const String& url) {
    if (url.length() <= 8) return true;
    return url.indexOf("<your-") >= 0 || url.indexOf("your-telemetry-worker") >= 0;
}

static inline String sanitizeUtf8(const String& s, size_t maxBytes) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s.c_str());
    size_t len = s.length(), i = 0, validEnd = 0;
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

static inline void sanitizeConfig(RuntimeConfig& c) {
    c.wheelM       = constrain(c.wheelM, 0.2f, 3.0f);
    c.polePairs    = constrain(c.polePairs, 1.0f, 60.0f);
    c.capWh        = constrain(c.capWh, 10.0f, 2000.0f);
    c.rpackOhm     = constrain(c.rpackOhm, 0.05f, 10.0f);
    c.brkMode      = (c.brkMode != 0) ? 1 : 0;
    c.brkHoldA     = constrain(c.brkHoldA, 2.0f, 15.0f);
    c.brkTauS      = constrain(c.brkTauS, 3.0f, 180.0f);
    c.brkTrip      = constrain(c.brkTrip, 50.0f, 5000.0f);
    c.brkSafety    = constrain(c.brkSafety, 0.50f, 1.25f);
    c.thrCutV      = constrain(c.thrCutV, 1.50f, 3.50f);
    c.camMode      = min<uint8_t>(2, c.camMode);
    c.camQuality   = constrain(c.camQuality, 15, 80);
    c.camDelayMs   = constrain(c.camDelayMs, 20, 120);
    c.cloudMode    = min<uint8_t>(2, c.cloudMode);
    c.thrMin       = constrain(c.thrMin, 0, 4095);
    c.thrMax       = constrain(c.thrMax, 0, 4095);
    c.lowVoltWarn  = constrain(c.lowVoltWarn, 24.0f, 60.0f);
    c.highVoltWarn = constrain(c.highVoltWarn, 30.0f, 62.0f);
    for (int i = 0; i < 3; ++i) c.modeMaxA[i] = constrain(c.modeMaxA[i], 1.0f, 60.0f);
    c.thrDeadband  = constrain(c.thrDeadband, 0.0f, 0.30f);
    c.testAmps     = constrain(c.testAmps, 0.5f, TEST_DRIVE_MAX_A);
    c.hudRot       = min<uint8_t>(4, c.hudRot);
    c.activePreset = min<uint8_t>(PRESET_COUNT - 1, c.activePreset);
}

static inline void sanitizePreset(PowerPreset& pr, const String& fallbackName) {
    String clean = sanitizeUtf8(pr.name, 30);
    pr.name        = (clean.length() != pr.name.length() || clean.isEmpty()) ? fallbackName : clean;
    pr.vescMotA    = constrain(pr.vescMotA, 5.0f, 55.0f);
    pr.vescBatA    = constrain(pr.vescBatA, 2.0f, 45.0f);
    pr.cutEndV     = constrain(pr.cutEndV, 24.0f, 54.0f);
    pr.cutStartV   = constrain(max(pr.cutStartV, pr.cutEndV + 0.5f), 25.0f, 56.0f);
    pr.lowVoltWarn = constrain(pr.lowVoltWarn, 24.0f, 60.0f);
    pr.ecoA        = constrain(pr.ecoA, 1.0f, 60.0f);
    pr.normA       = constrain(pr.normA, 1.0f, 60.0f);
    pr.fullA       = constrain(pr.fullA, 1.0f, 60.0f);
}

static inline void saveConfigNvs(const RuntimeConfig& raw) {
    RuntimeConfig c = raw;
    sanitizeConfig(c);
    Preferences p;
    p.begin("kv40", false);
    p.putString("def_ssid", WIFI_SSID);
    p.putString("ssid", c.ssid);
    p.putString("pass", c.pass);
    p.putString("url", c.url);
    p.putString("key", c.key);
    p.putString("veh", c.veh);
    p.putFloat("wheel", c.wheelM);
    p.putFloat("pole", c.polePairs);
    p.putFloat("cap", c.capWh);
    p.putFloat("rpack", c.rpackOhm);
    p.putUChar("bmode", c.brkMode);
    p.putFloat("bhold", c.brkHoldA);
    p.putFloat("btau", c.brkTauS);
    p.putFloat("btrip", c.brkTrip);
    p.putFloat("bsafe", c.brkSafety);
    p.putFloat("thrcut", c.thrCutV);
    p.putBool("cvf", c.camVflip);
    p.putBool("chm", c.camHmirror);
    p.putUChar("cm", c.camMode);
    p.putUChar("cq", c.camQuality);
    p.putUShort("cd", c.camDelayMs);
    p.putUChar("cmode", c.cloudMode);
    p.putUShort("tmin", c.thrMin);
    p.putUShort("tmax", c.thrMax);
    p.putFloat("lvw", c.lowVoltWarn);
    p.putFloat("hvw", c.highVoltWarn);
    p.putFloat("ma0", c.modeMaxA[0]);
    p.putFloat("ma1", c.modeMaxA[1]);
    p.putFloat("ma2", c.modeMaxA[2]);
    p.putFloat("tdb", c.thrDeadband);
    p.putFloat("tamp", c.testAmps);
    p.putBool("minv", c.motorInvert);
    p.putBool("ahall", c.autoHall);
    p.putUChar("hrot", c.hudRot);
    p.putUChar("apre", c.activePreset);
    p.end();
}

static inline void loadConfigNvs(RuntimeConfig& cfg) {
    Preferences p;
    p.begin("kv40", true);
    String savedDef   = p.getString("def_ssid", "");
    bool hasSavedSsid = p.isKey("ssid");
    bool placeholderW = isPlaceholderWifi(WIFI_SSID);

    cfg.ssid = p.getString("ssid", WIFI_SSID);
    cfg.pass = p.getString("pass", WIFI_PASSWORD);
    if (!placeholderW && savedDef != WIFI_SSID && (cfg.ssid.isEmpty() || cfg.ssid == savedDef)) {
        cfg.ssid = WIFI_SSID;
        cfg.pass = WIFI_PASSWORD;
    }
    cfg.url          = p.getString("url", TELEMETRY_URL);
    cfg.key          = p.getString("key", TELEMETRY_KEY);
    cfg.veh          = p.getString("veh", VEHICLE_ID);
    cfg.wheelM       = p.getFloat("wheel", WHEEL_CIRCUMFERENCE_M);
    cfg.polePairs    = p.getFloat("pole", MOTOR_POLE_PAIRS);
    cfg.capWh        = p.getFloat("cap", BATTERY_CAPACITY_WH);
    cfg.rpackOhm     = p.getFloat("rpack", BATTERY_RPACK_OHM);
    cfg.brkMode      = p.getUChar("bmode", DEFAULT_BRK_MODE);
    cfg.brkHoldA     = p.getFloat("bhold", DEFAULT_BRK_HOLD_A);
    cfg.brkTauS      = p.getFloat("btau", DEFAULT_BRK_TAU_S);
    cfg.brkTrip      = p.getFloat("btrip", DEFAULT_BRK_TRIP);
    cfg.brkSafety    = p.getFloat("bsafe", DEFAULT_BRK_SAFETY);
    cfg.thrCutV      = p.getFloat("thrcut", THROTTLE_CUT_VOLT_DEFAULT);
    cfg.camVflip     = p.getBool("cvf", true);
    cfg.camHmirror   = p.getBool("chm", false);
    cfg.camMode      = p.getUChar("cm", 0);
    cfg.camQuality   = p.getUChar("cq", 50);
    cfg.camDelayMs   = p.getUShort("cd", 55);
    cfg.cloudMode    = p.getUChar("cmode", DEFAULT_CLOUD_MODE);
    cfg.thrMin       = p.getUShort("tmin", THROTTLE_ADC_MIN);
    cfg.thrMax       = p.getUShort("tmax", THROTTLE_ADC_MAX);
    cfg.lowVoltWarn  = p.getFloat("lvw", BATTERY_LOW_VOLT_WARN);
    cfg.highVoltWarn = p.getFloat("hvw", BATTERY_HIGH_VOLT_WARN);
    cfg.modeMaxA[0]  = p.getFloat("ma0", MODE_MAX_CURRENT_A[0]);
    cfg.modeMaxA[1]  = p.getFloat("ma1", MODE_MAX_CURRENT_A[1]);
    cfg.modeMaxA[2]  = p.getFloat("ma2", MODE_MAX_CURRENT_A[2]);
    cfg.thrDeadband  = p.getFloat("tdb", THROTTLE_DEADBAND);
    cfg.testAmps     = p.getFloat("tamp", TEST_DRIVE_DEFAULT_A);
    cfg.motorInvert  = p.getBool("minv", DEFAULT_MOTOR_INVERT);
    cfg.autoHall     = p.getBool("ahall", DEFAULT_AUTO_HALL_DETECT);
    cfg.hudRot       = p.getUChar("hrot", 0);
    cfg.activePreset = p.getUChar("apre", 0);
    p.end();

    sanitizeConfig(cfg);
    // 初回起動時に有効な機密設定が焼き込まれていればNVSへ保存（汎用OTAバイナリ更新後も接続情報を維持）
    if (!hasSavedSsid && !placeholderW && !isPlaceholderUrl(cfg.url)) {
        saveConfigNvs(cfg);
    }
}

static inline bool hasSavedMotorInvertNvs() {
    Preferences p;
    p.begin("kv40", true);
    bool ex = p.isKey("minv");
    p.end();
    return ex;
}

static inline void saveNvsUChar(const char* key, uint8_t val) {
    Preferences p;
    p.begin("kv40", false);
    p.putUChar(key, val);
    p.end();
}

static inline void saveNvsBool(const char* key, bool val) {
    Preferences p;
    p.begin("kv40", false);
    p.putBool(key, val);
    p.end();
}

static inline void saveNvsFloat(const char* key, float val) {
    Preferences p;
    p.begin("kv40", false);
    p.putFloat(key, val);
    p.end();
}

static inline void clearAllConfigNvs() {
    Preferences p;
    p.begin("kv40", false);
    p.clear();
    p.end();
    Preferences pp;
    pp.begin("kv40_pre", false);
    pp.clear();
    pp.end();
}

static inline void loadPresetsNvs(PowerPreset out[PRESET_COUNT]) {
    Preferences p;
    p.begin("kv40_pre", true);
    for (size_t i = 0; i < PRESET_COUNT; ++i) {
        char k[16];
        const PowerPreset& d = DEFAULT_PRESETS[i];
        snprintf(k, sizeof(k), "p%u_nm", static_cast<unsigned>(i)); out[i].name        = p.getString(k, d.name);
        snprintf(k, sizeof(k), "p%u_vm", static_cast<unsigned>(i)); out[i].vescMotA    = p.getFloat(k, d.vescMotA);
        snprintf(k, sizeof(k), "p%u_vb", static_cast<unsigned>(i)); out[i].vescBatA    = p.getFloat(k, d.vescBatA);
        snprintf(k, sizeof(k), "p%u_ce", static_cast<unsigned>(i)); out[i].cutEndV     = p.getFloat(k, d.cutEndV);
        snprintf(k, sizeof(k), "p%u_cs", static_cast<unsigned>(i)); out[i].cutStartV   = p.getFloat(k, d.cutStartV);
        snprintf(k, sizeof(k), "p%u_lw", static_cast<unsigned>(i)); out[i].lowVoltWarn = p.getFloat(k, d.lowVoltWarn);
        snprintf(k, sizeof(k), "p%u_e",  static_cast<unsigned>(i)); out[i].ecoA        = p.getFloat(k, d.ecoA);
        snprintf(k, sizeof(k), "p%u_n",  static_cast<unsigned>(i)); out[i].normA       = p.getFloat(k, d.normA);
        snprintf(k, sizeof(k), "p%u_f",  static_cast<unsigned>(i)); out[i].fullA       = p.getFloat(k, d.fullA);
        sanitizePreset(out[i], d.name);
    }
    p.end();
}

static inline void savePresetSlotNvs(PowerPreset slots[PRESET_COUNT], size_t i, PowerPreset pr) {
    if (i >= PRESET_COUNT) return;
    sanitizePreset(pr, DEFAULT_PRESETS[i].name);
    slots[i] = pr;
    Preferences p;
    p.begin("kv40_pre", false);
    char k[16];
    snprintf(k, sizeof(k), "p%u_nm", static_cast<unsigned>(i)); p.putString(k, pr.name);
    snprintf(k, sizeof(k), "p%u_vm", static_cast<unsigned>(i)); p.putFloat(k, pr.vescMotA);
    snprintf(k, sizeof(k), "p%u_vb", static_cast<unsigned>(i)); p.putFloat(k, pr.vescBatA);
    snprintf(k, sizeof(k), "p%u_ce", static_cast<unsigned>(i)); p.putFloat(k, pr.cutEndV);
    snprintf(k, sizeof(k), "p%u_cs", static_cast<unsigned>(i)); p.putFloat(k, pr.cutStartV);
    snprintf(k, sizeof(k), "p%u_lw", static_cast<unsigned>(i)); p.putFloat(k, pr.lowVoltWarn);
    snprintf(k, sizeof(k), "p%u_e",  static_cast<unsigned>(i)); p.putFloat(k, pr.ecoA);
    snprintf(k, sizeof(k), "p%u_n",  static_cast<unsigned>(i)); p.putFloat(k, pr.normA);
    snprintf(k, sizeof(k), "p%u_f",  static_cast<unsigned>(i)); p.putFloat(k, pr.fullA);
    p.end();
}
